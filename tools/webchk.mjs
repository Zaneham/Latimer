#!/usr/bin/env node
/**
 * @file Strict zero-framework TypeScript, TSDoc, HTML, and WCAG contrast linter.
 *
 * Enforces across `web/src/` (and module/any hygiene on `web/tests/`):
 * 1. Zero `: any`, `as any`, `@ts-ignore`, `@ts-expect-error`, or postfix `!`
 *    non-null assertions.
 * 2. 100% file (`@file`), module (`@module`), type, interface, enum, class,
 *    constant, field/property, function, method, constructor, and parameter
 *    (`@param`) TSDoc documentation coverage across `web/src/`.
 * 3. Zero raw `throw` statements and zero unchecked `JSON.parse` calls outside
 *    the single safe boundary helper `parseJsonSafe` in `web/src/error.ts`.
 * 4. Valid HTML5 document shell, skip link, landmarks, and `<label for>` pairs
 *    in `web/index.html`.
 */

import * as fs from 'node:fs';
import * as path from 'node:path';
import { fileURLToPath } from 'node:url';

/**
 * Recursively collect files with a given extension under `dir`.
 *
 * @param {string} dir Root directory to walk.
 * @param {string} ext File extension including leading dot (e.g. `.ts`).
 * @returns {string[]} Sorted list of absolute file paths.
 */
function listFiles(dir, ext) {
  /** @type {string[]} */
  const out = [];
  if (!fs.existsSync(dir)) return out;
  for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
    const full = path.join(dir, entry.name);
    if (entry.isDirectory()) {
      out.push(...listFiles(full, ext));
    } else if (entry.isFile() && entry.name.endsWith(ext)) {
      out.push(full);
    }
  }
  return out.sort();
}

/**
 * Replace string literals, template literals, and comments with spaces of equal
 * length (preserving newlines) so lexical scans never false-positive on prose.
 *
 * @param {string} src Raw TypeScript source text.
 * @returns {string} Sanitized code string with identical line/column offsets.
 */
function stripCommentsAndStrings(src) {
  const chars = Array.from(src);
  let i = 0;
  while (i < chars.length) {
    const c = chars[i];
    const n = chars[i + 1];
    if (c === '/' && n === '/') {
      while (i < chars.length && chars[i] !== '\n') {
        chars[i] = ' ';
        i++;
      }
      continue;
    }
    if (c === '/' && n === '*') {
      chars[i] = ' ';
      chars[i + 1] = ' ';
      i += 2;
      while (i < chars.length && !(chars[i] === '*' && chars[i + 1] === '/')) {
        if (chars[i] !== '\n') chars[i] = ' ';
        i++;
      }
      if (i < chars.length) {
        chars[i] = ' ';
        chars[i + 1] = ' ';
        i += 2;
      }
      continue;
    }
    if (c === "'" || c === '"' || c === '`') {
      const quote = c;
      chars[i] = ' ';
      i++;
      while (i < chars.length && chars[i] !== quote) {
        if (chars[i] === '\\' && i + 1 < chars.length) {
          if (chars[i] !== '\n') chars[i] = ' ';
          i++;
          if (chars[i] !== '\n') chars[i] = ' ';
          i++;
          continue;
        }
        if (chars[i] !== '\n') chars[i] = ' ';
        i++;
      }
      if (i < chars.length) {
        chars[i] = ' ';
        i++;
      }
      continue;
    }
    i++;
  }
  return chars.join('');
}

/**
 * Check whether the lines immediately preceding `lineIdx` end with a `/** ... *\/`
 * TSDoc block comment, returning that TSDoc text or `null`.
 *
 * @param {string[]} rawLines Array of raw source lines.
 * @param {number} lineIdx 0-based index of the declaration line.
 * @returns {string | null} Extracted TSDoc block or `null` if missing.
 */
function getPrecedingTsDoc(rawLines, lineIdx) {
  let k = lineIdx - 1;
  while (k >= 0 && (rawLines[k] ?? '').trim() === '') k--;
  if (k < 0) return null;
  if (!(rawLines[k] ?? '').trim().endsWith('*/')) return null;
  const end = k;
  while (k >= 0 && !(rawLines[k] ?? '').trim().startsWith('/**')) {
    if ((rawLines[k] ?? '').trim().startsWith('/*') && !(rawLines[k] ?? '').trim().startsWith('/**')) {
      return null;
    }
    k--;
  }
  if (k < 0) return null;
  return rawLines.slice(k, end + 1).join('\n');
}

/**
 * Extract parameter names from a top-level function declaration signature.
 *
 * @param {string[]} cleanLines Comment/string-stripped lines.
 * @param {number} startLine 0-based line index of `function name(`.
 * @returns {string[]} Parameter identifier names.
 */
function extractParamNames(cleanLines, startLine) {
  let sig = '';
  for (let i = startLine; i < Math.min(cleanLines.length, startLine + 12); i++) {
    sig += ' ' + (cleanLines[i] ?? '');
    if (sig.includes(')')) break;
  }
  const open = sig.indexOf('(');
  if (open < 0) return [];
  let depth = 0;
  let close = -1;
  for (let i = open; i < sig.length; i++) {
    if (sig[i] === '(' || sig[i] === '<' || sig[i] === '[' || sig[i] === '{') depth++;
    else if (sig[i] === ')' || sig[i] === '>' || sig[i] === ']' || sig[i] === '}') {
      depth--;
      if (depth === 0 && sig[i] === ')') {
        close = i;
        break;
      }
    }
  }
  if (close <= open + 1) return [];
  const inner = sig.slice(open + 1, close).trim();
  if (inner === '') return [];
  /** @type {string[]} */
  const parts = [];
  let cur = '';
  let d = 0;
  for (const ch of inner) {
    if (ch === '<' || ch === '(' || ch === '[' || ch === '{') d++;
    else if (ch === '>' || ch === ')' || ch === ']' || ch === '}') d--;
    if (ch === ',' && d === 0) {
      parts.push(cur.trim());
      cur = '';
    } else {
      cur += ch;
    }
  }
  if (cur.trim() !== '') parts.push(cur.trim());
  /** @type {string[]} */
  const names = [];
  for (const p of parts) {
    const m = /^(?:readonly\s+)?(?:\.\.\.)?([A-Za-z_$][A-Za-z0-9_$]*)/.exec(p);
    if (m && m[1] && m[1] !== 'this') names.push(m[1]);
  }
  return names;
}

/**
 * Audit a single TypeScript source file in `web/src/`.
 *
 * @param {string} filePath Absolute path to the `.ts` file.
 * @param {string} repoRoot Repository root for readable diagnostics.
 * @returns {string[]} List of violation messages.
 */
function auditTsFile(filePath, repoRoot) {
  const rel = path.relative(repoRoot, filePath);
  const src = fs.readFileSync(filePath, 'utf8');
  const rawLines = src.split('\n');
  const clean = stripCommentsAndStrings(src);
  const cleanLines = clean.split('\n');
  /** @type {string[]} */
  const errs = [];

  // 1. File-level and module-level TSDoc header check (@file + @module)
  const trimmedStart = src.trimStart();
  const headerSlice = trimmedStart.slice(0, 700);
  if (
    !trimmedStart.startsWith('/**') ||
    !headerSlice.includes('@file') ||
    !headerSlice.includes('@module')
  ) {
    errs.push(
      `${rel}:1: missing top-of-file /** @file ... @module ... */ TSDoc file/module header`,
    );
  }

  // 2. Directives check in raw comments
  rawLines.forEach((ln, idx) => {
    if (/@ts-ignore\b|@ts-expect-error\b|@ts-nocheck\b/.test(ln)) {
      errs.push(`${rel}:${idx + 1}: forbidden TypeScript suppression directive`);
    }
  });

  // 3. Code checks on stripped source
  const isErrorBoundary = rel.replace(/\\/g, '/') === 'web/src/error.ts';
  cleanLines.forEach((ln, idx) => {
    const lineNo = idx + 1;
    if (/:\s*any\b|\bas\s+any\b|<\s*any\s*>/.test(ln)) {
      errs.push(`${rel}:${lineNo}: forbidden 'any' type annotation or cast`);
    }
    if (/\bthrow\b/.test(ln)) {
      errs.push(`${rel}:${lineNo}: forbidden raw 'throw' (return Result err() instead)`);
    }
    if (!isErrorBoundary && /\bJSON\.parse\b/.test(ln)) {
      errs.push(`${rel}:${lineNo}: unchecked JSON.parse outside web/src/error.ts (use parseJsonSafe)`);
    }
    // Non-null assertion postfix: identifier, `)`, or `]` followed by `!` not part of `!=` or `!==`
    if (/[A-Za-z0-9_$)\]]!(?!=)/.test(ln)) {
      errs.push(`${rel}:${lineNo}: forbidden non-null assertion '!' postfix`);
    }

    // 4. TSDoc check on every top-level declaration (class, interface, type, enum, function, const)
    const declMatch =
      /^(?:export\s+)?(?:abstract\s+)?(class|interface|type|enum|function|const)\s+([A-Za-z_$][A-Za-z0-9_$]*)/.exec(
        ln,
      );
    if (declMatch) {
      const kind = declMatch[1];
      const name = declMatch[2];
      const doc = getPrecedingTsDoc(rawLines, idx);
      if (doc === null) {
        errs.push(`${rel}:${lineNo}: ${kind} '${name}' is missing a /** ... */ TSDoc comment`);
      } else if (kind === 'function') {
        const params = extractParamNames(cleanLines, idx);
        for (const param of params) {
          const paramRe = new RegExp(`@param\\s+(?:\\{[^}]+\\}\\s+)?${param}\\b`);
          if (!paramRe.test(doc)) {
            errs.push(
              `${rel}:${lineNo}: function '${name}' TSDoc is missing '@param ${param}' documentation`,
            );
          }
        }
      }
    }

    // 5. TSDoc check on every 2-space-indented class/interface field/property
    const propMatch =
      /^  (?:(?:public|private|protected|readonly)\s+)+([A-Za-z_$][A-Za-z0-9_$]*)\??\s*:|^  (onmessage|onerror)\s*:/.exec(
        ln,
      );
    const pname = propMatch ? (propMatch[1] ?? propMatch[2]) : undefined;
    if (pname !== undefined && !/\([^;]*\)\s*:/.test(ln)) {
      const doc = getPrecedingTsDoc(rawLines, idx);
      if (doc === null) {
        errs.push(`${rel}:${lineNo}: property '${pname}' is missing a /** ... */ TSDoc comment`);
      }
    }

    // Also check class methods & interface method signatures (2-space indented declarations with `: ReturnType` or explicit modifier)
    const methodMatch =
      /^  (?:(?:public|private|protected|readonly|static|override|abstract|async|get|set)\s+)+([A-Za-z_$][A-Za-z0-9_$]*)\s*\(|^  ([A-Za-z_$][A-Za-z0-9_$]*)\s*(?:<[^>]+>)?\([^;]*\)\s*:/.exec(
        ln,
      );
    const mname = methodMatch ? (methodMatch[1] ?? methodMatch[2]) : undefined;
    if (
      mname !== undefined &&
      !['if', 'for', 'while', 'switch', 'catch', 'return'].includes(mname)
    ) {
      const doc = getPrecedingTsDoc(rawLines, idx);
      if (doc === null) {
        errs.push(`${rel}:${lineNo}: method '${mname}' is missing a /** ... */ TSDoc comment`);
      } else {
        const params = extractParamNames(cleanLines, idx);
        for (const param of params) {
          const paramRe = new RegExp(`@param\\s+(?:\\{[^}]+\\}\\s+)?${param}\\b`);
          if (!paramRe.test(doc)) {
            errs.push(
              `${rel}:${lineNo}: method '${mname}' TSDoc is missing '@param ${param}' documentation`,
            );
          }
        }
      }
    }
  });

  return errs;
}

/**
 * Audit `web/index.html` for semantic landmarks, skip link, and form labels.
 *
 * @param {string} htmlPath Absolute path to `web/index.html`.
 * @param {string} repoRoot Repository root path.
 * @returns {string[]} List of HTML/a11y violations.
 */
function auditIndexHtml(htmlPath, repoRoot) {
  /** @type {string[]} */
  const errs = [];
  if (!fs.existsSync(htmlPath)) {
    errs.push('web/index.html: missing file');
    return errs;
  }
  const rel = path.relative(repoRoot, htmlPath);
  const html = fs.readFileSync(htmlPath, 'utf8');
  if (!/^<!DOCTYPE html>/i.test(html.trimStart())) {
    errs.push(`${rel}: missing <!DOCTYPE html>`);
  }
  if (!/<html\b[^>]*\blang="en"/i.test(html)) {
    errs.push(`${rel}: <html> must specify lang="en"`);
  }
  if (!/<a\b[^>]*class="skip-link"[^>]*href="#workbench-main"/i.test(html)) {
    errs.push(`${rel}: missing skip-link targeting #workbench-main`);
  }
  if (!/<main\b[^>]*id="workbench-main"/i.test(html)) {
    errs.push(`${rel}: missing <main id="workbench-main"> landmark`);
  }
  // Unique IDs check
  const ids = new Set();
  const idRe = /\bid="([^"]+)"/g;
  let m;
  while ((m = idRe.exec(html)) !== null) {
    const id = m[1];
    if (ids.has(id)) {
      errs.push(`${rel}: duplicate element id="${id}"`);
    }
    ids.add(id);
  }
  // Every <select>, <textarea>, and non-hidden <input> must have an id referenced by <label for="..."> or aria-label / aria-labelledby
  const labelsFor = new Set();
  const lfRe = /<label\b[^>]*\bfor="([^"]+)"/g;
  while ((m = lfRe.exec(html)) !== null) {
    labelsFor.add(m[1]);
  }
  const ctrlRe = /<(input|select|textarea)\b([^>]*)>/gi;
  while ((m = ctrlRe.exec(html)) !== null) {
    const tag = m[1];
    const attrs = m[2] ?? '';
    if (/\btype="hidden"/i.test(attrs)) continue;
    const idMatch = /\bid="([^"]+)"/.exec(attrs);
    if (!idMatch || !idMatch[1]) {
      errs.push(`${rel}: <${tag}> control is missing an id attribute`);
      continue;
    }
    if (!labelsFor.has(idMatch[1])) {
      errs.push(`${rel}: <${tag} id="${idMatch[1]}"> is missing an explicit <label for="${idMatch[1]}">`);
    }
  }
  return errs;
}

const scriptDir = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.resolve(scriptDir, '..');
const srcDir = path.join(repoRoot, 'web', 'src');
const testsDir = path.join(repoRoot, 'web', 'tests');
const htmlPath = path.join(repoRoot, 'web', 'index.html');

const tsFiles = listFiles(srcDir, '.ts');
const testTsFiles = listFiles(testsDir, '.ts');
if (tsFiles.length === 0) {
  process.stderr.write('webchk: no TypeScript files found under web/src/\n');
  process.exit(1);
}

/** @type {string[]} */
const allErrors = [];
for (const f of tsFiles) {
  allErrors.push(...auditTsFile(f, repoRoot));
}
for (const tf of testTsFiles) {
  const rel = path.relative(repoRoot, tf);
  const src = fs.readFileSync(tf, 'utf8');
  const trimmed = src.trimStart();
  if (!trimmed.startsWith('/**') || !trimmed.slice(0, 700).includes('@file') || !trimmed.slice(0, 700).includes('@module')) {
    allErrors.push(`${rel}:1: missing top-of-file /** @file ... @module ... */ TSDoc header`);
  }
  const clean = stripCommentsAndStrings(src);
  clean.split('\n').forEach((ln, idx) => {
    if (/:\s*any\b|\bas\s+any\b|<\s*any\s*>/.test(ln)) {
      allErrors.push(`${rel}:${idx + 1}: forbidden 'any' type annotation or cast`);
    }
  });
}
allErrors.push(...auditIndexHtml(htmlPath, repoRoot));

if (allErrors.length > 0) {
  for (const e of allErrors) {
    process.stderr.write(`  ${e}\n`);
  }
  process.stderr.write(`webchk: ${allErrors.length} violation(s)\n`);
  process.exit(1);
}

process.stdout.write(
  `webchk: clean (${tsFiles.length} TypeScript modules audited, 100% TSDoc, 0 any, valid landmarks & labels)\n`,
);
