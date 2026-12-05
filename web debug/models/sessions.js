import { randomUUID } from 'node:crypto';
import { createWriteStream } from 'node:fs';
import { appendFile, mkdir, readFile, rename, rm, writeFile } from 'node:fs/promises';
import { join } from 'node:path';
import { Transform } from 'node:stream';
import { pipeline } from 'node:stream/promises';

export const audioTypes = new Map([
  ['audio/webm', 'webm'], ['audio/ogg', 'ogg'], ['audio/mp4', 'm4a'], ['audio/wav', 'wav'],
]);
const MAX_AUDIO_BYTES = 256 * 1024 * 1024;

export class Sessions {
  constructor(directory) {
    this.directory = directory;
    this.active = new Map();
    this.uploading = new Set();
  }

  folder(id) {
    return join(this.directory, id);
  }

  async save(session) {
    const folder = this.folder(session.id);
    const temp = join(folder, 'session.tmp');
    await writeFile(temp, JSON.stringify(session, null, 2) + '\n');
    await rename(temp, join(folder, 'session.json'));
  }

  async writeAudioLog(session, samples = []) {
    const audioStart = session.events.find(event => event.kind === 'audio-start');
    const anchor = Date.parse(audioStart?.browserAt ?? session.startedAt);
    const timeline = session.events.map(({ kind, ...details }) => ({ event: kind, ...details }));
    for (const [offsetMs, rmsDbfs, peakDbfs, dominantHz] of samples) {
      timeline.push({
        event: 'audio-sample', browserAt: new Date(anchor + offsetMs).toISOString(),
        offsetMs, rmsDbfs, peakDbfs, dominantHz,
      });
    }
    if (session.stoppedAt) {
      timeline.push({
        event: 'audio-stop', browserAt: session.audioStoppedAt, serverAt: session.stoppedAt,
        offsetMs: session.durationMs, ...session.audioSummary,
      });
    }
    timeline.sort((a, b) => a.offsetMs - b.offsetMs);
    timeline.unshift({
      event: 'capture-requested', serverAt: session.startedAt, input: session.input,
      processingRequested: session.processing,
    });
    if (session.audio) timeline.push({ event: 'audio-saved', ...session.audio });
    const folder = this.folder(session.id);
    const temp = join(folder, 'audio.log.tmp');
    await writeFile(temp, timeline.map(record => JSON.stringify(record)).join('\n') + '\n');
    await rename(temp, join(folder, 'audio.log'));
  }

  async start(input, processing, psplink) {
    const session = {
      id: randomUUID(), input, processing, psplink, startedAt: new Date().toISOString(),
      stoppedAt: null, audio: null, audioLog: input !== null, events: [], logSources: [],
    };
    const folder = this.folder(session.id);
    await mkdir(folder);
    if (psplink) await writeFile(join(folder, 'psplink.log'), '');
    if (session.audioLog) await this.writeAudioLog(session);
    await this.save(session);
    this.active.set(session.id, session);
    return session;
  }

  async get(id) {
    if (this.active.has(id)) return this.active.get(id);
    try {
      return JSON.parse(await readFile(join(this.folder(id), 'session.json'), 'utf8'));
    } catch (error) {
      if (error.code !== 'ENOENT') throw error;
      return null;
    }
  }

  async recordLog(source, chunk) {
    for (const session of this.active.values()) {
      if (!session.psplink) continue;
      await appendFile(join(this.folder(session.id), 'psplink.log'), chunk);
      if (session.logSources.at(-1)?.file !== source) {
        session.logSources.push({ file: source, readAt: new Date().toISOString() });
        await this.save(session);
      }
    }
  }

  async mark(id, kind, browserAt, offsetMs) {
    const session = this.active.get(id);
    if (!session) return null;
    const event = { kind, browserAt, offsetMs, serverAt: new Date().toISOString() };
    const updated = { ...session, events: [...session.events, event] };
    await this.save(updated);
    this.active.set(id, updated);
    return event;
  }

  async stop(id, browserAt, durationMs, audioSummary) {
    const session = await this.get(id);
    if (!session || session.stoppedAt) return session;
    const stopped = { ...session, stoppedAt: new Date().toISOString(), browserStoppedAt: browserAt, durationMs };
    if (session.input) {
      stopped.audioStoppedAt = audioSummary?.browserAt ?? browserAt;
      stopped.audioSummary = audioSummary;
    }
    if (stopped.audioLog) await this.writeAudioLog(stopped);
    await this.save(stopped);
    this.active.delete(id);
    return stopped;
  }

  async upload(session, type, input) {
    const { id } = session;
    if (this.uploading.has(id)) return null;
    if (session.audio) return session;
    this.uploading.add(id);
    const folder = this.folder(id);
    const temp = join(folder, 'audio.part');
    const filename = 'audio.' + audioTypes.get(type);
    let bytes = 0;
    const limit = new Transform({
      transform(chunk, _encoding, callback) {
        bytes += chunk.length;
        if (bytes > MAX_AUDIO_BYTES) {
          callback(Object.assign(new Error('El audio excede 256 MB.'), { status: 413 }));
        } else {
          callback(null, chunk);
        }
      },
    });
    try {
      await pipeline(input, limit, createWriteStream(temp));
      if (!bytes) throw Object.assign(new Error('No se recibió audio.'), { status: 400 });
      await rename(temp, join(folder, filename));
      session.audio = { filename, type, bytes, savedAt: new Date().toISOString() };
      await this.save(session);
      return session;
    } finally {
      this.uploading.delete(id);
      await rm(temp, { force: true });
    }
  }
}
