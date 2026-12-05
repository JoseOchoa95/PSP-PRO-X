import { spawn } from 'node:child_process';
import { createServer } from 'node:http';
import { mkdir, readFile } from 'node:fs/promises';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { diagnostics, json } from './controllers/diagnostics.js';
import { PsplinkLog } from './models/psplink.js';
import { Sessions } from './models/sessions.js';

const ROOT = fileURLToPath(new URL('.', import.meta.url));
const PORT = Number(process.env.PROX_WEB_PORT || 1717);
const URL_BASE = 'http://127.0.0.1:' + PORT;
const local = join(ROOT, '.local');
const logDirectory = join(local, 'logs');
const sessionDirectory = join(local, 'sessions');
const assets = new Map([
  ['/', ['views/index.html', 'text/html']],
  ['/app.js', ['public/app.js', 'text/javascript']],
  ['/styles.css', ['public/styles.css', 'text/css']],
]);
await Promise.all([mkdir(logDirectory, { recursive: true }), mkdir(sessionDirectory, { recursive: true })]);

const existingLog = process.env.PROX_PSP_LINK_LOG;
const log = new PsplinkLog(logDirectory, existingLog);
const sessions = new Sessions(sessionDirectory);
let logError = '';
async function flush(preview = false) {
  try {
    await log.refresh((name, chunk) => sessions.recordLog(name, chunk), preview);
    logError = '';
  } catch (error) {
    if (!logError) console.error('PSPLink log:', error.message);
    logError = 'No se puede leer el log de PSPLink. Revisa la consola.';
  }
}
let queue = Promise.resolve();
const run = operation => {
  const pending = queue.then(operation);
  queue = pending.catch(() => {});
  return pending;
};
await flush(true);

let receiver = existingLog ? 'Leyendo el archivo del CMD de PSPLink.' : 'La captura automática está desactivada.';
let child;
const route = diagnostics({ log, sessions, flush, run, receiver: () => logError || receiver });
const loopback = new Set(['127.0.0.1:' + PORT, 'localhost:' + PORT]);
const server = createServer(async (request, response) => {
  response.setHeader('Cache-Control', 'no-store');
  response.setHeader('X-Content-Type-Options', 'nosniff');
  response.setHeader('Content-Security-Policy', "default-src 'self'; media-src 'self' blob:; frame-ancestors 'none'");
  if (!loopback.has(request.headers.host) ||
      (request.headers.origin && request.headers.origin !== 'http://' + request.headers.host) ||
      request.headers['sec-fetch-site'] === 'cross-site') {
    return json(response, 403, { error: 'Acceso local requerido.' });
  }
  try {
    const { pathname } = new URL(request.url, URL_BASE);
    if (pathname.startsWith('/api/')) return await route(request, response, pathname);
    const asset = request.method === 'GET' && assets.get(pathname);
    if (asset) {
      const [path, type] = asset;
      const content = await readFile(join(ROOT, path));
      response.writeHead(200, { 'Content-Type': type + '; charset=utf-8' });
      return response.end(content);
    }
    return json(response, 404, { error: 'Ruta desconocida.' });
  } catch (error) {
    if (!error.status) console.error(error);
    if (!response.headersSent && !response.destroyed) {
      json(response, error.status || 500, { error: error.status ? error.message : 'Error local. Revisa la consola.' });
    }
  }
});

function startCapture() {
  if (existingLog || process.env.PROX_WEB_ONLY === '1' || process.platform !== 'win32') return;
  receiver = 'Iniciando PSPLink…';
  const args = ['-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', join(ROOT, 'PSPLink/capture.ps1'),
    '-ParentProcessId', String(process.pid)];
  if (process.env.PROX_PSP_LINK_PORT) args.push('-BasePort', process.env.PROX_PSP_LINK_PORT);
  if (process.env.PROX_PSP_LINK_LISTEN_ONLY === '1') args.push('-ListenOnly');
  child = spawn('powershell.exe', args, { windowsHide: true, stdio: ['ignore', 'pipe', 'pipe'] });
  child.stdout.setEncoding('utf8');
  child.stdout.on('data', output => {
    process.stdout.write(output);
    if (output.includes('Capturing PSPLink')) receiver = 'Esperando líneas de PSPLink.';
  });
  child.stderr.setEncoding('utf8');
  child.stderr.on('data', output => process.stderr.write(output));
  child.on('error', error => { receiver = 'PSPLink: ' + error.message; });
  child.on('exit', code => { receiver = 'PSPLink detenido (' + (code ?? 'interrumpido') + '). Revisa la consola.'; });
}

async function poll() {
  await run(() => flush());
  setTimeout(poll, 700).unref();
}

server.listen(PORT, '127.0.0.1', () => {
  console.log('PRO-X Web Debug: ' + URL_BASE);
  startCapture();
  void poll();
});

function stop() {
  if (child) child.stdout?.pause();
  server.close(() => process.exit(0));
}
process.on('SIGINT', stop);
process.on('SIGTERM', stop);
