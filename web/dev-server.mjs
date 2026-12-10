#!/usr/bin/env node
// Lightweight zero-dependency Node dev server for Port Carverton Sessions (WASM/WebGL2).
// Serves web/ + build-web/ (with cached gzip compression for .wasm/.data/.js/.html)
// on http://localhost:8080, watches src/, CMakeLists.txt, web/, and assets/ for
// debounced incremental Emscripten+Ninja rebuilds, and pushes SSE live-reload events.

import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import { spawn } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const REPO_ROOT = path.resolve(__dirname, '..');
const WEB_DIR = path.join(REPO_ROOT, 'web');
const BUILD_DIR = path.join(REPO_ROOT, 'build-web');
const SRC_DIR = path.join(REPO_ROOT, 'src');
const ASSETS_TEX_DIR = path.join(REPO_ROOT, 'assets', 'textures');
const ASSETS_FONT_DIR = path.join(REPO_ROOT, 'assets', 'fonts');
const CMAKE_FILE = path.join(REPO_ROOT, 'CMakeLists.txt');

const PORT = Number(process.env.PORT || 8080);
const HOST = process.env.HOST || '0.0.0.0';
const NO_WATCH = process.argv.includes('--no-watch');
const EMSDK_DIR = process.env.EMSDK || '/home/antigravity/emsdk';

const MIME_TYPES = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'application/javascript; charset=utf-8',
  '.mjs': 'application/javascript; charset=utf-8',
  '.wasm': 'application/wasm',
  '.data': 'application/octet-stream',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.map': 'application/json; charset=utf-8',
  '.png': 'image/png',
  '.jpg': 'image/jpeg',
  '.svg': 'image/svg+xml',
  '.ico': 'image/x-icon',
  '.ttf': 'font/ttf',
  '.otf': 'font/otf',
};

const COMPRESSIBLE_EXTS = new Set(['.wasm', '.data', '.js', '.mjs', '.html', '.css', '.json', '.svg']);

// In-memory mtime-keyed gzip cache (3.5x faster transfer for skategame.wasm & skategame.data!)
const gzipCache = new Map();

// Build Emscripten environment cleanly even if emsdk_env.sh wasn't sourced
function emsdkEnv() {
  const env = { ...process.env };
  const emUpstream = path.join(EMSDK_DIR, 'upstream', 'emscripten');
  const emBin = path.join(EMSDK_DIR, 'upstream', 'bin');
  const prepend = [EMSDK_DIR, emUpstream, emBin].filter((p) => fs.existsSync(p));
  if (prepend.length > 0) {
    env.EMSDK = EMSDK_DIR;
    const cfg = path.join(EMSDK_DIR, '.emscripten');
    if (fs.existsSync(cfg)) env.EM_CONFIG = cfg;
    env.PATH = `${prepend.join(':')}:${env.PATH || ''}`;
  }
  return env;
}

// SSE client registry
const sseClients = new Set();

function broadcastSSE(event, payload = {}) {
  const msg = `event: ${event}\ndata: ${JSON.stringify(payload)}\n\n`;
  for (const res of sseClients) {
    try {
      res.write(msg);
    } catch {
      sseClients.delete(res);
    }
  }
}

// Debounced incremental Ninja WASM build queue
let building = false;
let pendingRebuild = false;
let pendingConfigure = false;
let pendingReason = '';
let debounceTimer = null;
let lastBuild = {
  ok: fs.existsSync(path.join(BUILD_DIR, 'skategame.wasm')),
  durationMs: 0,
  error: null,
  time: null,
};

function runCmd(cmd, args, env) {
  return new Promise((resolve) => {
    const child = spawn(cmd, args, {
      cwd: REPO_ROOT,
      env,
      stdio: ['ignore', 'pipe', 'pipe'],
    });
    let out = '';
    let err = '';
    child.stdout.on('data', (d) => { out += d.toString(); });
    child.stderr.on('data', (d) => { err += d.toString(); });
    child.on('error', (e) => resolve({ code: 1, out, err: `${err}\n${e.message}` }));
    child.on('close', (code) => resolve({ code: code ?? 1, out, err }));
  });
}

async function runBuild(reason, forceConfigure = false) {
  if (building) {
    pendingRebuild = true;
    if (forceConfigure) pendingConfigure = true;
    pendingReason = reason;
    return;
  }

  building = true;
  const started = Date.now();
  const env = emsdkEnv();
  const emcmake = path.join(EMSDK_DIR, 'upstream', 'emscripten', 'emcmake');
  const needsConfigure = forceConfigure || !fs.existsSync(path.join(BUILD_DIR, 'build.ninja'));

  console.log(`[dev-server] Building WASM (${reason})...`);
  broadcastSSE('building', { reason });

  let result = { code: 0, out: '', err: '' };
  if (needsConfigure) {
    if (!fs.existsSync(emcmake)) {
      result = { code: 1, out: '', err: `emcmake not found at ${emcmake}` };
    } else {
      result = await runCmd(
        emcmake,
        ['cmake', '-S', REPO_ROOT, '-B', BUILD_DIR, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release'],
        env
      );
    }
  }

  if (result.code === 0) {
    result = await runCmd('cmake', ['--build', BUILD_DIR], env);
  }

  const durationMs = Date.now() - started;
  building = false;
  gzipCache.clear();

  if (result.code === 0) {
    lastBuild = { ok: true, durationMs, error: null, time: new Date().toISOString() };
    console.log(`[dev-server] WASM build succeeded in ${durationMs}ms`);
    broadcastSSE('reload', { durationMs });
  } else {
    const combined = `${result.err}\n${result.out}`.trim();
    const snippet = combined.split('\n').slice(-25).join('\n');
    lastBuild = { ok: false, durationMs, error: snippet, time: new Date().toISOString() };
    console.error(`[dev-server] WASM build failed (${durationMs}ms):\n${snippet}`);
    broadcastSSE('error-build', { error: snippet });
  }

  if (pendingRebuild) {
    const nextReason = pendingReason || 'queued change';
    const nextCfg = pendingConfigure;
    pendingRebuild = false;
    pendingConfigure = false;
    pendingReason = '';
    runBuild(nextReason, nextCfg);
  }
}

function scheduleRebuild(reason, forceConfigure = false) {
  if (forceConfigure) pendingConfigure = true;
  pendingReason = reason;
  clearTimeout(debounceTimer);
  debounceTimer = setTimeout(() => {
    const cfg = pendingConfigure;
    pendingConfigure = false;
    runBuild(pendingReason || reason, cfg);
  }, 300);
}

// File watchers
function setupWatchers() {
  if (NO_WATCH) return;

  if (fs.existsSync(SRC_DIR)) {
    fs.watch(SRC_DIR, { recursive: true }, (_ev, filename) => {
      if (!filename) return;
      if (/\.(cpp|cc|cxx|c|h|hpp|glsl)$/i.test(filename)) {
        scheduleRebuild(`src/${filename}`, false);
      }
    });
  }

  if (fs.existsSync(CMAKE_FILE)) {
    fs.watch(CMAKE_FILE, () => {
      scheduleRebuild('CMakeLists.txt', true);
    });
  }

  if (fs.existsSync(WEB_DIR)) {
    fs.watch(WEB_DIR, (_ev, filename) => {
      if (filename && filename.endsWith('.html')) {
        gzipCache.clear();
        console.log(`[dev-server] web/${filename} changed -> reload`);
        broadcastSSE('reload', { reason: `web/${filename}` });
      }
    });
  }

  for (const [dir, label] of [[ASSETS_TEX_DIR, 'assets/textures'], [ASSETS_FONT_DIR, 'assets/fonts']]) {
    if (fs.existsSync(dir)) {
      fs.watch(dir, (_ev, filename) => {
        if (filename && /\.(png|jpg|jpeg|ttf|otf)$/i.test(filename)) {
          scheduleRebuild(`${label}/${filename}`, false);
        }
      });
    }
  }
}

// Safe path resolution inside a root directory
function resolveSafe(rootDir, reqPath) {
  const clean = reqPath.replace(/^\/+/, '');
  const full = path.resolve(rootDir, clean);
  if (!full.startsWith(rootDir + path.sep) && full !== rootDir) return null;
  return full;
}

function serveFile(req, res, filePath, isHead) {
  const ext = path.extname(filePath).toLowerCase();
  const mime = MIME_TYPES[ext] || 'application/octet-stream';
  const acceptGzip = /\bgzip\b/i.test(String(req.headers['accept-encoding'] || ''));
  const wantGzip = acceptGzip && COMPRESSIBLE_EXTS.has(ext);

  fs.stat(filePath, (err, stat) => {
    if (err || !stat.isFile()) {
      res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
      res.end('Not found');
      return;
    }

    if (wantGzip && stat.size >= 1024) {
      const cacheKey = `${filePath}:${stat.mtimeMs}:${stat.size}`;
      const cached = gzipCache.get(cacheKey);
      if (cached) {
        res.writeHead(200, {
          'Content-Type': mime,
          'Content-Encoding': 'gzip',
          'Content-Length': cached.length,
          'Vary': 'Accept-Encoding',
          'Cache-Control': 'no-store, must-revalidate',
        });
        res.end(isHead ? undefined : cached);
        return;
      }
      fs.readFile(filePath, (rErr, raw) => {
        if (rErr) {
          res.writeHead(500, { 'Content-Type': 'text/plain; charset=utf-8' });
          res.end('Read error');
          return;
        }
        zlib.gzip(raw, { level: 6 }, (zErr, gz) => {
          if (zErr) {
            res.writeHead(200, {
              'Content-Type': mime,
              'Content-Length': raw.length,
              'Cache-Control': 'no-store, must-revalidate',
            });
            res.end(isHead ? undefined : raw);
            return;
          }
          if (gzipCache.size > 16) gzipCache.clear();
          gzipCache.set(cacheKey, gz);
          res.writeHead(200, {
            'Content-Type': mime,
            'Content-Encoding': 'gzip',
            'Content-Length': gz.length,
            'Vary': 'Accept-Encoding',
            'Cache-Control': 'no-store, must-revalidate',
          });
          res.end(isHead ? undefined : gz);
        });
      });
      return;
    }

    res.writeHead(200, {
      'Content-Type': mime,
      'Content-Length': stat.size,
      'Cache-Control': 'no-store, must-revalidate',
    });
    if (isHead) {
      res.end();
      return;
    }
    fs.createReadStream(filePath).pipe(res);
  });
}

const server = http.createServer((req, res) => {
  const urlObj = new URL(req.url || '/', `http://${req.headers.host || 'localhost'}`);
  const pathname = decodeURIComponent(urlObj.pathname);

  // Health & build status endpoint
  if (pathname === '/health') {
    const wasmReady =
      fs.existsSync(path.join(BUILD_DIR, 'skategame.js')) &&
      fs.existsSync(path.join(BUILD_DIR, 'skategame.wasm'));
    res.writeHead(200, {
      'Content-Type': 'application/json; charset=utf-8',
      'Cache-Control': 'no-store',
    });
    res.end(JSON.stringify({ ok: true, wasmReady, building, lastBuild }));
    return;
  }

  // SSE live-reload endpoint
  if (pathname === '/events') {
    res.writeHead(200, {
      'Content-Type': 'text/event-stream; charset=utf-8',
      'Cache-Control': 'no-cache, no-transform',
      Connection: 'keep-alive',
    });
    res.write(': connected\n\n');
    sseClients.add(res);
    req.on('close', () => sseClients.delete(res));
    return;
  }

  // Manual rebuild endpoint
  if (pathname === '/rebuild' && req.method === 'POST') {
    runBuild('manual trigger', false);
    res.writeHead(202, { 'Content-Type': 'application/json' });
    res.end(JSON.stringify({ triggered: true }));
    return;
  }

  if (req.method !== 'GET' && req.method !== 'HEAD') {
    res.writeHead(405, { 'Content-Type': 'text/plain' });
    res.end('Method not allowed');
    return;
  }

  const isHead = req.method === 'HEAD';

  // Root -> web/index.html
  if (pathname === '/' || pathname === '/index.html') {
    serveFile(req, res, path.join(WEB_DIR, 'index.html'), isHead);
    return;
  }

  // Check build-web/ first (skategame.js, skategame.wasm, skategame.data), then web/
  const fromBuild = resolveSafe(BUILD_DIR, pathname);
  if (fromBuild && fs.existsSync(fromBuild) && fs.statSync(fromBuild).isFile()) {
    serveFile(req, res, fromBuild, isHead);
    return;
  }

  const fromWeb = resolveSafe(WEB_DIR, pathname);
  if (fromWeb && fs.existsSync(fromWeb) && fs.statSync(fromWeb).isFile()) {
    serveFile(req, res, fromWeb, isHead);
    return;
  }

  res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
  res.end('Not found');
});

// Keepalive pings for SSE
setInterval(() => {
  for (const res of sseClients) {
    try {
      res.write(': ping\n\n');
    } catch {
      sseClients.delete(res);
    }
  }
}, 20000).unref();

server.listen(PORT, HOST, () => {
  console.log(`[dev-server] Port Carverton Sessions running at http://localhost:${PORT}`);
  setupWatchers();
  const hasWasm =
    fs.existsSync(path.join(BUILD_DIR, 'skategame.js')) &&
    fs.existsSync(path.join(BUILD_DIR, 'skategame.wasm'));
  if (!hasWasm && !NO_WATCH) {
    runBuild('initial startup', true);
  }
});
