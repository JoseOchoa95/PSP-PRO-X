import { createReadStream } from 'node:fs';
import { stat } from 'node:fs/promises';
import { join } from 'node:path';
import { pipeline } from 'node:stream/promises';
import { audioTypes } from '../models/sessions.js';

const ID = '[a-f0-9]{8}-(?:[a-f0-9]{4}-){3}[a-f0-9]{12}';
const SESSION_ROUTE = new RegExp('^/api/sessions/(' + ID + ')/(mark|stop|audio|audio-log|log|metadata)$');

export function json(response, status, data) {
  response.writeHead(status, { 'Content-Type': 'application/json; charset=utf-8' });
  response.end(JSON.stringify(data));
}

async function body(request, limit = 8192) {
  if (request.headers['content-type']?.split(';')[0] !== 'application/json') {
    throw Object.assign(new Error('Se esperaba JSON.'), { status: 415 });
  }
  const chunks = [];
  let size = 0;
  for await (const chunk of request) {
    size += chunk.length;
    if (size > limit) throw Object.assign(new Error('Datos demasiado grandes.'), { status: 413 });
    chunks.push(chunk);
  }
  try {
    const data = JSON.parse(Buffer.concat(chunks));
    if (!data || typeof data !== 'object' || Array.isArray(data)) throw new Error();
    return data;
  } catch {
    throw Object.assign(new Error('JSON inválido.'), { status: 400 });
  }
}

const validTime = value => typeof value === 'string' && Number.isFinite(Date.parse(value));
const validOffset = value => Number.isSafeInteger(value) && value >= 0;
const validLevel = value => Number.isFinite(value) && value >= -90 && value <= 0;

function audioSummary(data) {
  if (!data || !['stopped', 'input-ended', 'recorder-error'].includes(data.reason) ||
      !validTime(data.browserAt) || !validOffset(data.offsetMs)) return null;
  const { reason, browserAt, offsetMs } = data;
  return { reason, browserAt, offsetMs };
}

function validSamples(samples, durationMs) {
  if (!Array.isArray(samples)) return false;
  let previous = -1;
  for (const row of samples) {
    if (!Array.isArray(row) || row.length !== 4) return false;
    const [offset, rms, peak, hz] = row;
    if (!validOffset(offset) || offset <= previous || offset > durationMs ||
        !validLevel(rms) || !validLevel(peak) ||
        (hz !== null && (!Number.isInteger(hz) || hz < 60 || hz > 5000))) return false;
    previous = offset;
  }
  return true;
}

async function file(response, path, name, type, inline) {
  const info = await stat(path);
  response.writeHead(200, {
    'Content-Type': type,
    'Content-Length': info.size,
    'Content-Disposition': (inline ? 'inline' : 'attachment') + '; filename="' + name + '"',
  });
  await pipeline(createReadStream(path), response);
}

export function diagnostics({ log, sessions, flush, run, receiver }) {
  return async (request, response, pathname) => {
    if (request.method === 'GET' && pathname === '/api/log') {
      return json(response, 200, { ...log.snapshot(), receiver: receiver() });
    }
    if (request.method === 'POST' && pathname === '/api/sessions') {
      const data = await body(request);
      const psplink = data.psplink ?? true;
      const input = data.input ?? null;
      if (typeof psplink !== 'boolean' || typeof data.processing !== 'boolean' ||
          (input !== null && (typeof input !== 'string' || !input.trim() || input.length > 200)) ||
          (input === null && !psplink)) {
        return json(response, 400, { error: 'Selecciona audio, PSPLink o ambos.' });
      }
      const session = await run(async () => {
        if (psplink) await flush();
        return sessions.start(input, input !== null && data.processing, psplink);
      });
      return json(response, 201, session);
    }

    const match = SESSION_ROUTE.exec(pathname);
    if (!match) return json(response, 404, { error: 'Ruta desconocida.' });
    const [, id, action] = match;
    if (request.method === 'POST' && action === 'mark') {
      const { kind, browserAt, offsetMs } = await body(request);
      if (!['audio-start', 'x'].includes(kind) || !validTime(browserAt) || !validOffset(offsetMs)) {
        return json(response, 400, { error: 'Marca inválida.' });
      }
      const event = await run(() => sessions.mark(id, kind, browserAt, offsetMs));
      return event ? json(response, 201, event) : json(response, 409, { error: 'Sesión inactiva.' });
    }
    if (request.method === 'POST' && action === 'stop') {
      const { browserAt, durationMs, audio } = await body(request);
      if (!validTime(browserAt) || !validOffset(durationMs)) {
        return json(response, 400, { error: 'Hora de cierre inválida.' });
      }
      const summary = audioSummary(audio);
      if (audio != null && (!summary || summary.offsetMs > durationMs)) {
        return json(response, 400, { error: 'Resumen de audio inválido.' });
      }
      const session = await run(async () => {
        const current = await sessions.get(id);
        if (current?.psplink && !current.stoppedAt) await flush();
        return sessions.stop(id, browserAt, durationMs, summary);
      });
      return session ? json(response, 200, session) : json(response, 404, { error: 'Sesión desconocida.' });
    }
    const session = await sessions.get(id);
    if (!session) return json(response, 404, { error: 'Sesión desconocida.' });
    if (request.method === 'PUT' && action === 'audio-log') {
      if (!session.stoppedAt || !session.audioLog) {
        return json(response, 409, { error: 'El log de audio no está listo.' });
      }
      const { samples } = await body(request, 16 * 1024 * 1024);
      if (!validSamples(samples, session.audioSummary?.offsetMs ?? session.durationMs)) {
        return json(response, 400, { error: 'Muestras de audio inválidas.' });
      }
      await run(() => sessions.writeAudioLog(session, samples));
      return json(response, 200, { samples: samples.length });
    }
    if (request.method === 'PUT' && action === 'audio') {
      const mime = request.headers['content-type']?.split(';')[0].trim().toLowerCase();
      if (!audioTypes.has(mime)) return json(response, 415, { error: 'Formato de audio no compatible.' });
      if (!session.stoppedAt || !session.input) return json(response, 409, { error: 'No hay audio listo para guardar.' });
      const completed = await sessions.upload(session, mime, request);
      return completed
        ? json(response, 200, completed)
        : json(response, 409, { error: 'Ya se está guardando el audio.' });
    }
    if (request.method === 'GET') {
      const folder = sessions.folder(id);
      if (action === 'log' && session.psplink !== false) {
        return file(response, join(folder, 'psplink.log'), 'psplink.log', 'text/plain', false);
      }
      if (action === 'audio-log' && session.audioLog) {
        return file(response, join(folder, 'audio.log'), 'audio.log', 'text/plain; charset=utf-8', false);
      }
      if (action === 'metadata') {
        return file(response, join(folder, 'session.json'), 'session.json', 'application/json', false);
      }
      if (action === 'audio' && session.audio && audioTypes.has(session.audio.type)) {
        const name = 'audio.' + audioTypes.get(session.audio.type);
        return file(response, join(folder, name), name, session.audio.type, true);
      }
    }
    return json(response, 404, { error: 'Archivo o acción desconocidos.' });
  };
}
