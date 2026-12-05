import { open, readdir, stat } from 'node:fs/promises';
import { basename, join, resolve } from 'node:path';
import { StringDecoder } from 'node:string_decoder';

const INITIAL_BYTES = 32 * 1024;
const MAX_LINES = 200;

export class PsplinkLog {
  constructor(directory, existingFile) {
    this.directory = directory;
    this.existingFile = existingFile ? resolve(existingFile) : null;
    this.source = null;
    this.lines = [];
    this.lastLineAt = null;
    this.decoder = new StringDecoder('utf8');
    this.partial = '';
  }

  async latest() {
    if (this.existingFile) {
      try {
        const info = await stat(this.existingFile);
        if (info.isFile()) return { name: basename(this.existingFile) };
      } catch (error) {
        if (error.code !== 'ENOENT') throw error;
      }
      return null;
    }
    const entries = await readdir(this.directory, { withFileTypes: true });
    const files = await Promise.all(entries
      .filter(entry => entry.isFile() && /^PROX-USB-[\w-]+\.txt$/.test(entry.name))
      .map(async ({ name }) => {
        const info = await stat(join(this.directory, name)).catch(error => {
          if (error.code !== 'ENOENT') throw error;
        });
        return info && { name, size: info.size, modified: info.mtimeMs };
      }));
    return files.filter(file => file?.size).sort((a, b) => b.modified - a.modified)[0];
  }

  reset(name, info, offset) {
    this.source = { name, inode: info.ino, offset };
    this.lines = [];
    this.lastLineAt = null;
    this.decoder = new StringDecoder('utf8');
    this.partial = '';
  }

  async read(name, preview, capture) {
    const file = await open(this.existingFile || join(this.directory, name)).catch(error => {
      if (error.code !== 'ENOENT') throw error;
    });
    if (!file) return;
    try {
      const info = await file.stat();
      if (name !== this.source?.name || info.ino !== this.source.inode || info.size < this.source.offset) {
        this.reset(name, info, preview ? Math.max(0, info.size - INITIAL_BYTES) : 0);
      }
      let skipFirstLine = preview && this.source.offset > 0;
      while (this.source.offset < info.size) {
        const buffer = Buffer.alloc(Math.min(64 * 1024, info.size - this.source.offset));
        const { bytesRead } = await file.read(buffer, 0, buffer.length, this.source.offset);
        if (!bytesRead) break;
        const chunk = buffer.subarray(0, bytesRead);
        if (!preview) await capture(name, chunk);
        this.source.offset += bytesRead;
        const lines = (this.partial + this.decoder.write(chunk)).split('\n');
        this.partial = lines.pop();
        if (skipFirstLine && lines.length) {
          lines.shift();
          skipFirstLine = false;
        }
        if (lines.length) {
          this.lines = [...this.lines, ...lines.map(line => line.replace(/\r$/, ''))].slice(-MAX_LINES);
          this.lastLineAt = info.mtime.toISOString();
        }
      }
    } finally {
      await file.close();
    }
  }

  async refresh(capture, preview = false) {
    const newest = await this.latest();
    if (this.source && newest?.name !== this.source.name) {
      await this.read(this.source.name, false, capture);
    }
    if (newest) await this.read(newest.name, preview, capture);
  }

  snapshot() {
    return { source: this.source?.name ?? null, lines: this.lines, lastLineAt: this.lastLineAt };
  }
}
