/**
 * @file Unit tests achieving 100% line, function, and branch coverage on `error.ts`,
 * `url-state.ts`, and `state.ts`.
 * @module tests/error.test
 */

import assert from 'node:assert/strict';
import test from 'node:test';
import {
  andThenResult,
  err,
  errorDetailFromUnknown,
  formatLatimerError,
  mapResult,
  ok,
  parseJsonSafe,
} from '../dist/error.js';
import type { LatimerWebError } from '../dist/error.js';
import { WorkbenchStore, createInitialState } from '../dist/state.js';
import { HOST_ORDINAL } from '../dist/types.js';
import type { WhyRecord } from '../dist/types.js';
import {
  DEFAULT_PREFERENCES,
  DEFAULT_URL_STATE,
  MAX_URL_SOURCE_BYTES,
  decodeBase64Url,
  decodeUrlState,
  encodeBase64Url,
  encodeUrlState,
  loadPreferences,
  savePreferences,
} from '../dist/url-state.js';
import type { StorageLike } from '../dist/url-state.js';

const SAMPLE_WHY: WhyRecord = {
  code: 12,
  name: 'W_NODECODE',
  stage: 'fe',
  abdName: 'ABD_FE',
  text: 'instruction word did not match any table entry',
  res: -5,
  at: 32,
  a: 1,
  b: 2,
  what: 'bad_op',
};

test('Result combinators and parseJsonSafe handle ok and err paths', () => {
  assert.equal(HOST_ORDINAL['x86-64'], 0);
  assert.equal(HOST_ORDINAL.sfpu, 7);

  const good = ok(21);
  const mapped = mapResult(good, (x) => x * 2);
  assert.deepEqual(mapped, { ok: true, value: 42 });

  const bad = err<LatimerWebError>({ kind: 'DomMountError', selector: '#missing' });
  const mappedBad = mapResult(bad, (x: number) => x * 2);
  assert.equal(mappedBad.ok, false);

  const chainedOk = andThenResult(good, (x) => ok(`v=${x}`));
  assert.deepEqual(chainedOk, { ok: true, value: 'v=21' });
  const chainedErr = andThenResult(bad, () => ok('unreachable'));
  assert.equal(chainedErr.ok, false);

  assert.equal(errorDetailFromUnknown(new Error('err-msg')), 'err-msg');
  assert.equal(errorDetailFromUnknown('raw-str'), 'raw-str');

  const parsedOk = parseJsonSafe('{"hello":123}');
  assert.equal(parsedOk.ok, true);

  const parsedBad = parseJsonSafe('{unclosed');
  assert.equal(parsedBad.ok, false);
  if (!parsedBad.ok) {
    assert.equal(parsedBad.error.kind, 'WorkerProtocolError');
  }
});

test('formatLatimerError covers every LatimerWebError variant and branch', () => {
  const cases: readonly LatimerWebError[] = [
    { kind: 'WasmLoadError', stage: 'fetch', detail: '404' },
    { kind: 'WasmTrapError', panicMessage: 'assert(x) at f.c:1', detail: 'unreachable' },
    { kind: 'WasmTrapError', panicMessage: '', detail: 'unreachable' },
    { kind: 'ArenaCapacityError', byteLength: 999, maxCapacity: 100 },
    { kind: 'ContainerDecodeError', rc: -1, why: [SAMPLE_WHY], detail: 'elf' },
    { kind: 'ContainerDecodeError', rc: -1, why: [], detail: 'bad magic' },
    { kind: 'TranslationRefusedError', stage: 'lower', rc: -5, why: [SAMPLE_WHY], abendDump: 'ABD' },
    { kind: 'TranslationRefusedError', stage: 'emit', rc: -5, why: [], abendDump: '' },
    { kind: 'AssemblerSyntaxError', isa: 'sass', line: 4, source: 'BAD R0', why: [] },
    { kind: 'ExecutionError', rc: -1, wildFence: true, lane: 3, op: 9, why: [], abendDump: '' },
    { kind: 'ExecutionError', rc: -1, wildFence: false, lane: 0, op: 2, why: [], abendDump: '' },
    { kind: 'WorkerProtocolError', requestId: 7, reason: 'cancelled', detail: 'aborted' },
    { kind: 'DomMountError', selector: '#app' },
    { kind: 'UrlStateDecodeError', detail: 'bad hash' },
    { kind: 'FileReadError', fileName: 'k.cubin', detail: 'io error' },
  ];

  for (const c of cases) {
    const formatted = formatLatimerError(c);
    assert.ok(formatted.length > 5);
  }
});

test('URL base64url and ShareableUrlState round-trip all lengths and reject invalid payloads', () => {
  for (const s of ['', 'a', 'ab', 'abc', 'abcd', '.version 8.0\n.target sm_89\n']) {
    const enc = encodeBase64Url(s);
    const dec = decodeBase64Url(enc);
    assert.deepEqual(dec, { ok: true, value: s });
  }

  assert.equal(decodeBase64Url('a').ok, false);
  assert.equal(decodeBase64Url('ab*d').ok, false);

  assert.deepEqual(decodeUrlState(''), { ok: true, value: DEFAULT_URL_STATE });
  assert.deepEqual(decodeUrlState('#   '), { ok: true, value: DEFAULT_URL_STATE });
  assert.equal(decodeUrlState('#foo=bar').ok, false);

  const sampleOnlyHash = encodeUrlState({
    ...DEFAULT_URL_STATE,
    sampleId: 'tri_vadd.ptx',
    inlineSource: '',
  });
  assert.ok(sampleOnlyHash.includes('s=tri_vadd.ptx'));
  assert.equal(decodeUrlState('#s=tri_vadd.ptx').ok, true);

  const inlineState = {
    ...DEFAULT_URL_STATE,
    sampleId: '',
    inlineSource: 'ret;',
    compareHost: 'amd' as const,
  };
  const hash1 = encodeUrlState(inlineState);
  const decoded1 = decodeUrlState(hash1);
  assert.deepEqual(decoded1, { ok: true, value: inlineState });

  // Oversized inline source falls back to sampleId when encoding, and rejects if forced in hash
  const huge = 'x'.repeat(MAX_URL_SOURCE_BYTES + 10);
  const hashHugeWithSample = encodeUrlState({
    ...DEFAULT_URL_STATE,
    sampleId: 'tri_vadd.ptx',
    inlineSource: huge,
  });
  assert.ok(hashHugeWithSample.includes('s=tri_vadd.ptx'));

  const hashHugeNoSample = encodeUrlState({
    ...DEFAULT_URL_STATE,
    sampleId: '',
    inlineSource: huge,
  });
  assert.ok(!hashHugeNoSample.includes('src='));

  const forcedHugeHash = `#src=${encodeBase64Url(huge)}&m=ptx`;
  assert.equal(decodeUrlState(forcedHugeHash).ok, false);
  assert.equal(decodeUrlState('#src=a&m=ptx').ok, false);
  assert.equal(decodeUrlState('#m=badmode').ok, false);
  assert.equal(decodeUrlState('#m=ptx&h=badhost').ok, false);
  assert.equal(decodeUrlState('#m=ptx&h=x86-64&c=badcmp').ok, false);
  assert.equal(decodeUrlState('#m=ptx&h=x86-64&t=badtheme').ok, false);
  assert.equal(decodeUrlState('#m=ptx&h=x86-64&tab=badtab').ok, false);
  assert.equal(decodeUrlState('#m=ptx&h=x86-64&l=0').ok, false);
  assert.equal(decodeUrlState('#m=ptx&h=x86-64&l=9999').ok, false);

  const minimalValid = decodeUrlState('m=ptx');
  assert.equal(minimalValid.ok, true);
});

test('loadPreferences and savePreferences handle valid, partial, malformed, and throwing storage', () => {
  assert.deepEqual(loadPreferences(null), DEFAULT_PREFERENCES);
  assert.equal(savePreferences(null, DEFAULT_PREFERENCES), false);

  const map = new Map<string, string>();
  const memStorage: StorageLike = {
    getItem: (k) => map.get(k) ?? null,
    setItem: (k, v) => {
      map.set(k, v);
    },
  };

  assert.deepEqual(loadPreferences(memStorage), DEFAULT_PREFERENCES);

  const custom = {
    theme: 'high-contrast' as const,
    fontScalePercent: 130,
    autoTranslate: false,
    tabIndentMode: true,
    guestSplitPercent: 25,
    irSplitPercent: 35,
    runnerHeightPercent: 40,
  };
  assert.equal(savePreferences(memStorage, custom), true);
  assert.deepEqual(loadPreferences(memStorage), custom);

  memStorage.setItem('latimer.workbench.prefs.v1', '{bad json');
  assert.deepEqual(loadPreferences(memStorage), DEFAULT_PREFERENCES);
  memStorage.setItem('latimer.workbench.prefs.v1', 'null');
  assert.deepEqual(loadPreferences(memStorage), DEFAULT_PREFERENCES);

  memStorage.setItem(
    'latimer.workbench.prefs.v1',
    JSON.stringify({ theme: 'invalid', fontScalePercent: 'nan' }),
  );
  assert.deepEqual(loadPreferences(memStorage), DEFAULT_PREFERENCES);

  const throwingStorage: StorageLike = {
    getItem: () => {
      throw new Error('sandboxed');
    },
    setItem: () => {
      throw new Error('quota');
    },
  };
  assert.deepEqual(loadPreferences(throwingStorage), DEFAULT_PREFERENCES);
  assert.equal(savePreferences(throwingStorage, custom), false);
});

test('WorkbenchStore notifies subscribers on patch and supports clean unsubscribe', () => {
  const store = new WorkbenchStore(createInitialState());
  let seen = 0;
  const unsub = store.subscribe((st) => {
    if (st.busy) seen++;
  });
  store.patch({ busy: true });
  assert.equal(seen, 1);
  assert.equal(store.getState().busy, true);
  unsub();
  store.patch({ busy: false });
  assert.equal(seen, 1);
});
