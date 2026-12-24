#!/usr/bin/env node
// Local verification server for the bare-stellar Protocol 30 tweet-token browser verifier.
// Serves static files from site/public/ and exposes the local Protocol 30 hostcheck endpoint.

import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';
import crypto from 'node:crypto';
import { spawn } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import worker from './worker.mjs';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const REPO = path.resolve(__dirname, '..');
const PUBLIC = path.join(__dirname, 'public');
const CONTRACTS = path.join(PUBLIC, 'contracts'); // build-static.mjs fills it
const PORT = Number(process.env.PORT || 4173);

function findBinary(candidates) {
  for (const p of candidates) {
    if (p && fs.existsSync(p)) return p;
  }
  return null;
}

function getToolPaths() {
  return {
    hostcheck: findBinary([
      path.join(REPO, 'tests/hostcheck/target/release/hostcheck'),
    ]),
  };
}

function sha256(buf) {
  return crypto.createHash('sha256').update(buf).digest('hex');
}

const loadToken = () => JSON.parse(fs.readFileSync(path.join(PUBLIC, 'manifest.json'), 'utf8')).token; // build-static.mjs writes it

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'application/javascript; charset=utf-8',
  '.mjs': 'application/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.wasm': 'application/wasm',
  '.txt': 'text/plain; charset=utf-8',
  '.wat': 'text/plain; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.png': 'image/png',
};

function sendJson(res, status, obj) {
  const body = JSON.stringify(obj);
  res.writeHead(status, {
    'content-type': 'application/json; charset=utf-8',
    'content-length': Buffer.byteLength(body),
    'cache-control': 'no-store',
  });
  res.end(body);
}

function readBody(req, limit = 1024 * 1024) {
  return new Promise((resolve, reject) => {
    const chunks = [];
    let total = 0;
    req.on('data', (c) => {
      total += c.length;
      if (total > limit) {
        reject(new Error('Request too large'));
        req.destroy();
        return;
      }
      chunks.push(c);
    });
    req.on('end', () => resolve(Buffer.concat(chunks).toString('utf8')));
    req.on('error', reject);
  });
}

function runCommand(cmd, args, opts = {}) {
  return new Promise((resolve) => {
    const t0 = Date.now();
    const child = spawn(cmd, args, {
      cwd: opts.cwd || REPO,
      env: opts.env || process.env,
    });
    let stdout = '';
    let stderr = '';
    child.stdout.on('data', (d) => { stdout += d.toString(); });
    child.stderr.on('data', (d) => { stderr += d.toString(); });
    child.on('error', (err) => {
      resolve({ code: -1, stdout, stderr: String(err), ms: Date.now() - t0 });
    });
    child.on('close', (code) => {
      resolve({ code: code ?? -1, stdout, stderr, ms: Date.now() - t0 });
    });
  });
}

const server = http.createServer(async (req, res) => {
  try {
    const url = new URL(req.url || '/', `http://${req.headers.host || 'localhost'}`);

    if (req.method === 'GET' && url.pathname === '/api/tweet') {
      const answer = await worker.fetch(new Request(url), {}); // as on the public site
      return sendJson(res, answer.status, await answer.json());
    }

    if (req.method === 'GET' && url.pathname === '/api/status') {
      const tools = getToolPaths();
      return sendJson(res, 200, {
        ok: true,
        tools: { hostcheck: Boolean(tools.hostcheck) },
        token: loadToken(),
      });
    }

    if (req.method === 'POST' && url.pathname === '/api/hostcheck') {
      const body = JSON.parse(await readBody(req));
      const wasmBuf = Buffer.from(String(body.wasmBase64 || ''), 'base64');
      if (wasmBuf.length < 8 || wasmBuf.length > 65536) {
        return sendJson(res, 400, { ok: false, error: 'Invalid WASM payload size' });
      }
      const tools = getToolPaths();
      if (!tools.hostcheck) {
        return sendJson(res, 503, { ok: false, error: 'tests/hostcheck binary not built yet' });
      }
      const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), 'tweet-token-'));
      const wasmPath = path.join(tmpDir, 'decoded.wasm');
      fs.writeFileSync(wasmPath, wasmBuf);
      try {
        const r = await runCommand(tools.hostcheck, [wasmPath, '--ctor', 'source', 'decimals']);
        return sendJson(res, 200, {
          ok: r.code === 0,
          exitCode: r.code,
          ms: r.ms,
          sha256: sha256(wasmBuf),
          stdout: r.stdout,
          stderr: r.stderr,
        });
      } finally {
        fs.rmSync(tmpDir, { recursive: true, force: true });
      }
    }

    let filePath;
    if (url.pathname.startsWith('/contracts/')) {
      const rel = path.basename(url.pathname);
      filePath = path.join(CONTRACTS, rel);
    } else {
      const rel = url.pathname === '/' ? 'index.html' : url.pathname.replace(/^\/+/, '');
      filePath = path.resolve(PUBLIC, rel);
      if (!filePath.startsWith(PUBLIC)) {
        res.writeHead(403);
        return res.end('Forbidden');
      }
    }

    if (!fs.existsSync(filePath) || fs.statSync(filePath).isDirectory()) {
      res.writeHead(404);
      return res.end('Not found');
    }

    const ext = path.extname(filePath);
    res.writeHead(200, {
      'content-type': MIME[ext] || 'application/octet-stream',
      'cache-control': 'no-store',
    });
    fs.createReadStream(filePath).pipe(res);
  } catch (err) {
    sendJson(res, 500, { ok: false, error: String(err.message || err) });
  }
});

server.listen(PORT, '127.0.0.1', () => {
  const tools = getToolPaths();
  console.log(`bare-stellar tweet-token verifier listening on http://127.0.0.1:${PORT}`);
  console.log('Local Protocol 30 hostcheck:', Boolean(tools.hostcheck));
});
