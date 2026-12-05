#!/usr/bin/env node
/**
 * @file Zero-dependency local HTTP development server for `web/dist/`.
 *
 * Serves WebAssembly (`application/wasm`), ES2022 modules (`text/javascript`),
 * stylesheets (`text/css`), HTML (`text/html`), JSON, and binary artefacts on
 * `http://127.0.0.1:<port>` with `Cache-Control: no-store`.
 */

import * as fs from 'node:fs';
import * as http from 'node:http';
import * as path from 'node:path';
import { fileURLToPath } from 'node:url';

/** MIME lookup table keyed by lowercase file extension. */
const MIME_BY_EXT = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.map': 'application/json; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.wasm': 'application/wasm',
  '.png': 'image/png',
  '.svg': 'image/svg+xml',
  '.ptx': 'text/plain; charset=utf-8',
  '.s': 'text/plain; charset=utf-8',
  '.sass': 'text/plain; charset=utf-8',
  '.mlc': 'text/plain; charset=utf-8',
  '.cubin': 'application/octet-stream',
  '.hsaco': 'application/octet-stream',
  '.spv': 'application/octet-stream',
  '.bin': 'application/octet-stream',
};

/**
 * Resolve a request pathname safely inside `rootDir`, preventing traversal.
 *
 * @param {string} rootDir Absolute directory root being served.
 * @param {string} urlPath Raw URL path from the HTTP request.
 * @returns {string | null} Resolved file path or `null` if outside `rootDir`.
 */
function resolveSafePath(rootDir, urlPath) {
  const clean = decodeURIComponent((urlPath.split('?')[0] ?? '/').split('#')[0] ?? '/');
  const rel = clean === '/' ? 'index.html' : clean.replace(/^\/+/, '');
  const full = path.resolve(rootDir, rel);
  const relBack = path.relative(rootDir, full);
  if (relBack.startsWith('..') || path.isAbsolute(relBack)) {
    return null;
  }
  return full;
}

/**
 * Start the HTTP static server for `web/dist/`.
 *
 * @param {number} port TCP port on `127.0.0.1`.
 * @param {string} rootDir Root directory to serve.
 */
function serve(port, rootDir) {
  const server = http.createServer((req, res) => {
    const target = resolveSafePath(rootDir, req.url ?? '/');
    res.setHeader('Cache-Control', 'no-store');
    res.setHeader('X-Content-Type-Options', 'nosniff');
    if (target === null) {
      res.writeHead(403, { 'Content-Type': 'text/plain; charset=utf-8' });
      res.end('Forbidden\n');
      return;
    }
    fs.stat(target, (err, st) => {
      if (err || !st.isFile()) {
        res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
        res.end('Not found\n');
        return;
      }
      const ext = path.extname(target).toLowerCase();
      const mime = MIME_BY_EXT[ext] ?? 'application/octet-stream';
      res.writeHead(200, {
        'Content-Type': mime,
        'Content-Length': st.size,
      });
      if (req.method === 'HEAD') {
        res.end();
        return;
      }
      fs.createReadStream(target).pipe(res);
    });
  });

  server.listen(port, '127.0.0.1', () => {
    process.stdout.write(`Latimer workbench serving ${rootDir} at http://127.0.0.1:${port}/\n`);
  });
}

const scriptDir = path.dirname(fileURLToPath(import.meta.url));
const defaultRoot = path.resolve(scriptDir, '..', 'web', 'dist');
const portArg = Number.parseInt(process.argv[2] ?? process.env['WEB_PORT'] ?? '8080', 10);
const rootArg = process.argv[3] ? path.resolve(process.argv[3]) : defaultRoot;
serve(Number.isFinite(portArg) && portArg > 0 ? portArg : 8080, rootArg);
