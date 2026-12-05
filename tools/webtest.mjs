#!/usr/bin/env node
/**
 * @file Automated test & 100% coverage runner for `web/dist/` and `latimer.wasm`.
 *
 * Runs every `web/tests/*.test.ts` suite under `node --test` with
 * `--experimental-test-coverage` scoped to compiled `web/dist/` `.js` modules
 * and enforces 100% line, function, and branch coverage.
 */

import { spawnSync } from 'node:child_process';
import * as fs from 'node:fs';
import * as path from 'node:path';
import { fileURLToPath } from 'node:url';

/**
 * Collect files matching `suffix` recursively under `dir`.
 *
 * @param {string} dir Directory to traverse.
 * @param {string} suffix Filename suffix to match.
 * @returns {string[]} Sorted absolute file paths.
 */
function collect(dir, suffix) {
  /** @type {string[]} */
  const out = [];
  if (!fs.existsSync(dir)) return out;
  for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
    const full = path.join(dir, entry.name);
    if (entry.isDirectory()) {
      if (entry.name === 'samples' || entry.name === 'assets' || entry.name === 'styles') {
        continue;
      }
      out.push(...collect(full, suffix));
    } else if (entry.isFile() && entry.name.endsWith(suffix)) {
      out.push(full);
    }
  }
  return out.sort();
}

const scriptDir = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.resolve(scriptDir, '..');
const testFiles = collect(path.join(repoRoot, 'web', 'tests'), '.test.ts');
const distJsFiles = collect(path.join(repoRoot, 'web', 'dist'), '.js');

if (testFiles.length === 0) {
  process.stderr.write('webtest: no .test.ts files found in web/tests/\n');
  process.exit(1);
}
if (distJsFiles.length === 0) {
  process.stderr.write('webtest: no compiled .js files found in web/dist/\n');
  process.exit(1);
}

const args = [
  '--test',
  '--experimental-test-coverage',
  '--test-coverage-include=web/dist/**/*.js',
  '--test-coverage-lines=100',
  '--test-coverage-functions=100',
  '--test-coverage-branches=100',
  ...testFiles,
];

const res = spawnSync(process.execPath, args, {
  cwd: repoRoot,
  stdio: 'inherit',
});

if (res.status !== 0) {
  process.exit(res.status ?? 1);
}
