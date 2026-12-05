/**
 * @file Shareable `#...` URL permalink encoder/decoder and safe `localStorage` preference adapter.
 * @module url-state
 */

import { err, ok, parseJsonSafe } from './error.js';
import type { Result } from './error.js';
import type {
  GuestInputMode,
  HostBackendId,
  MobilePaneTab,
  ShareableUrlState,
  ThemeMode,
  UiPreferences,
} from './types.js';

/** Maximum inline guest text byte length encoded into `window.location.hash` (8 KiB). */
export const MAX_URL_SOURCE_BYTES = 8192;

/** Storage key used for persisted UI preferences in `localStorage`. */
export const PREFS_STORAGE_KEY = 'latimer.workbench.prefs.v1';

/** Minimal key-value storage contract allowing safe in-memory testing and sandbox fallback. */
export interface StorageLike {
  /**
   * Read the stored string associated with `key`, or `null` if absent.
   *
   * @param key Storage lookup key.
   * @returns Stored string value or `null`.
   */
  getItem(key: string): string | null;
  /**
   * Persist `value` under `key`.
   *
   * @param key Storage lookup key.
   * @param value Serialized string payload.
   */
  setItem(key: string, value: string): void;
}

/** Default UI preferences when `localStorage` is empty or unavailable. */
export const DEFAULT_PREFERENCES: UiPreferences = {
  theme: 'auto',
  fontScalePercent: 100,
  autoTranslate: true,
  tabIndentMode: false,
  guestSplitPercent: 33,
  irSplitPercent: 34,
  runnerHeightPercent: 34,
};

/** Default shareable URL state before user customization. */
export const DEFAULT_URL_STATE: ShareableUrlState = {
  sampleId: 'tri_vadd.ptx',
  inlineSource: '',
  mode: 'auto',
  host: 'x86-64',
  compareHost: '',
  optSpec: '0',
  lanes: 64,
  theme: 'auto',
  activeTab: 'guest',
};

/** Allowed `GuestInputMode` literals accepted when decoding URL hashes. */
const VALID_MODES: readonly GuestInputMode[] = ['auto', 'ptx', 'sass-asm', 'gcn-asm', 'ttx-hex'];
/** Allowed `HostBackendId` literals accepted when decoding URL hashes. */
const VALID_HOSTS: readonly HostBackendId[] = [
  'x86-64',
  'aarch64',
  'rv64',
  'z',
  'spv',
  'amd',
  'nv',
  'sfpu',
];
/** Allowed `ThemeMode` literals accepted when decoding URL hashes and preferences. */
const VALID_THEMES: readonly ThemeMode[] = ['auto', 'dark', 'light', 'high-contrast'];
/** Allowed `MobilePaneTab` literals accepted when decoding URL hashes. */
const VALID_TABS: readonly MobilePaneTab[] = ['guest', 'ir', 'host', 'run', 'why'];

/**
 * Encode UTF-8 text into URL-safe Base64 (`base64url`) without padding.
 *
 * @param text UTF-8 string to encode.
 * @returns URL-safe Base64 string.
 */
export function encodeBase64Url(text: string): string {
  const bytes = new TextEncoder().encode(text);
  const alphabet = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_';
  let out = '';
  let i = 0;
  while (i + 2 < bytes.length) {
    const b0 = bytes[i] as number;
    const b1 = bytes[i + 1] as number;
    const b2 = bytes[i + 2] as number;
    const n = (b0 << 16) | (b1 << 8) | b2;
    out += alphabet[(n >> 18) & 63];
    out += alphabet[(n >> 12) & 63];
    out += alphabet[(n >> 6) & 63];
    out += alphabet[n & 63];
    i += 3;
  }
  const rem = bytes.length - i;
  if (rem === 1) {
    const b0 = bytes[i] as number;
    out += alphabet[(b0 >> 2) & 63];
    out += alphabet[(b0 & 3) << 4];
  } else if (rem === 2) {
    const b0 = bytes[i] as number;
    const b1 = bytes[i + 1] as number;
    const n = (b0 << 8) | b1;
    out += alphabet[(n >> 10) & 63];
    out += alphabet[(n >> 4) & 63];
    out += alphabet[(n & 15) << 2];
  }
  return out;
}

/**
 * Decode a URL-safe Base64 (`base64url`) string back into UTF-8 text.
 *
 * @param encoded Base64url string without `=` padding.
 * @returns Decoded UTF-8 string or `UrlStateDecodeError`.
 */
export function decodeBase64Url(encoded: string): Result<string> {
  if (encoded.length % 4 === 1) {
    return err({ kind: 'UrlStateDecodeError', detail: 'truncated base64url payload' });
  }
  const alphabet = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_';
  const out: number[] = [];
  let acc = 0;
  let bits = 0;
  for (let i = 0; i < encoded.length; i++) {
    const ch = encoded[i] as string;
    const val = alphabet.indexOf(ch);
    if (val < 0) {
      return err({ kind: 'UrlStateDecodeError', detail: `invalid base64url character "${ch}"` });
    }
    acc = (acc << 6) | val;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out.push((acc >> bits) & 0xff);
    }
  }
  return ok(new TextDecoder('utf-8', { fatal: false }).decode(new Uint8Array(out)));
}

/**
 * Serialize `ShareableUrlState` into a compact `#...` hash fragment.
 *
 * Inline source snippets exceeding `MAX_URL_SOURCE_BYTES` are omitted so URLs
 * remain bounded and browser-safe without third-party shorteners.
 *
 * @param state Shareable workbench state snapshot.
 * @returns Hash string starting with `#` (e.g. `#s=tri_vadd.ptx&h=x86-64...`).
 */
export function encodeUrlState(state: ShareableUrlState): string {
  const params = new URLSearchParams();
  if (state.inlineSource !== '') {
    const utf8Len = new TextEncoder().encode(state.inlineSource).byteLength;
    if (utf8Len <= MAX_URL_SOURCE_BYTES) {
      params.set('src', encodeBase64Url(state.inlineSource));
    } else if (state.sampleId !== '') {
      params.set('s', state.sampleId);
    }
  } else if (state.sampleId !== '') {
    params.set('s', state.sampleId);
  }
  params.set('m', state.mode);
  params.set('h', state.host);
  if (state.compareHost !== '') {
    params.set('c', state.compareHost);
  }
  params.set('o', state.optSpec);
  params.set('l', String(state.lanes));
  params.set('t', state.theme);
  params.set('tab', state.activeTab);
  return `#${params.toString()}`;
}

/**
 * Check whether `value` belongs to a readonly string literal array.
 *
 * @param list Allowed literal values.
 * @param value Candidate string.
 * @returns `true` if `value` is in `list`.
 */
function isOneOf<T extends string>(list: readonly T[], value: string): value is T {
  return (list as readonly string[]).includes(value);
}

/**
 * Parse and validate a `window.location.hash` string into `ShareableUrlState`.
 *
 * @param hash Raw location hash (with or without leading `#`).
 * @returns Validated `ShareableUrlState` or `UrlStateDecodeError`.
 */
export function decodeUrlState(hash: string): Result<ShareableUrlState> {
  const raw = hash.startsWith('#') ? hash.slice(1) : hash;
  if (raw.trim() === '') {
    return ok(DEFAULT_URL_STATE);
  }
  const params = new URLSearchParams(raw);
  if (!params.has('s') && !params.has('src') && !params.has('h') && !params.has('m')) {
    return err({ kind: 'UrlStateDecodeError', detail: 'unrecognized hash parameters' });
  }
  let inlineSource = '';
  const srcParam = params.get('src');
  if (srcParam !== null && srcParam !== '') {
    const dec = decodeBase64Url(srcParam);
    if (!dec.ok) {
      return dec;
    }
    const byteLen = new TextEncoder().encode(dec.value).byteLength;
    if (byteLen > MAX_URL_SOURCE_BYTES) {
      return err({ kind: 'UrlStateDecodeError', detail: 'inline source exceeds 8 KiB limit' });
    }
    inlineSource = dec.value;
  }

  const modeRaw = params.get('m') ?? DEFAULT_URL_STATE.mode;
  const hostRaw = params.get('h') ?? DEFAULT_URL_STATE.host;
  const cmpRaw = params.get('c') ?? '';
  const themeRaw = params.get('t') ?? DEFAULT_URL_STATE.theme;
  const tabRaw = params.get('tab') ?? DEFAULT_URL_STATE.activeTab;
  const lanesNum = Number.parseInt(params.get('l') ?? '64', 10);

  if (!isOneOf(VALID_MODES, modeRaw)) {
    return err({ kind: 'UrlStateDecodeError', detail: `unsupported input mode "${modeRaw}"` });
  }
  if (!isOneOf(VALID_HOSTS, hostRaw)) {
    return err({ kind: 'UrlStateDecodeError', detail: `unsupported host "${hostRaw}"` });
  }
  if (cmpRaw !== '' && !isOneOf(VALID_HOSTS, cmpRaw)) {
    return err({ kind: 'UrlStateDecodeError', detail: `unsupported compare host "${cmpRaw}"` });
  }
  if (!isOneOf(VALID_THEMES, themeRaw)) {
    return err({ kind: 'UrlStateDecodeError', detail: `unsupported theme "${themeRaw}"` });
  }
  if (!isOneOf(VALID_TABS, tabRaw)) {
    return err({ kind: 'UrlStateDecodeError', detail: `unsupported tab "${tabRaw}"` });
  }
  if (!Number.isFinite(lanesNum) || lanesNum < 1 || lanesNum > 1024) {
    return err({ kind: 'UrlStateDecodeError', detail: 'lane count must be between 1 and 1024' });
  }

  return ok({
    sampleId: params.get('s') ?? (inlineSource !== '' ? '' : DEFAULT_URL_STATE.sampleId),
    inlineSource,
    mode: modeRaw,
    host: hostRaw,
    compareHost: cmpRaw,
    optSpec: params.get('o') ?? DEFAULT_URL_STATE.optSpec,
    lanes: lanesNum,
    theme: themeRaw,
    activeTab: tabRaw,
  });
}

/**
 * Clamp a numeric field into `[min, max]`, falling back to `fallback` when non-numeric.
 *
 * @param val Candidate unknown value.
 * @param min Inclusive lower bound.
 * @param max Inclusive upper bound.
 * @param fallback Default value when `val` is not a finite number.
 * @returns Clamped number.
 */
function clampNum(val: unknown, min: number, max: number, fallback: number): number {
  if (typeof val !== 'number' || !Number.isFinite(val)) {
    return fallback;
  }
  return Math.min(max, Math.max(min, Math.round(val)));
}

/**
 * Safely read persisted `UiPreferences` from `storage` (degrading gracefully to
 * `DEFAULT_PREFERENCES` when `storage` is `null` or contains invalid JSON).
 *
 * @param storage Storage adapter (e.g. `window.localStorage` or `null`).
 * @returns Validated `UiPreferences`.
 */
export function loadPreferences(storage: StorageLike | null): UiPreferences {
  if (storage === null) {
    return DEFAULT_PREFERENCES;
  }
  let raw: string | null = null;
  try {
    raw = storage.getItem(PREFS_STORAGE_KEY);
  } catch {
    return DEFAULT_PREFERENCES;
  }
  if (raw === null || raw === '') {
    return DEFAULT_PREFERENCES;
  }
  const parsed = parseJsonSafe(raw);
  if (!parsed.ok || typeof parsed.value !== 'object' || parsed.value === null) {
    return DEFAULT_PREFERENCES;
  }
  const rec = parsed.value as Record<string, unknown>;
  const themeVal = rec['theme'];
  const theme: ThemeMode =
    typeof themeVal === 'string' && isOneOf(VALID_THEMES, themeVal)
      ? themeVal
      : DEFAULT_PREFERENCES.theme;

  return {
    theme,
    fontScalePercent: clampNum(rec['fontScalePercent'], 85, 150, DEFAULT_PREFERENCES.fontScalePercent),
    autoTranslate:
      typeof rec['autoTranslate'] === 'boolean'
        ? rec['autoTranslate']
        : DEFAULT_PREFERENCES.autoTranslate,
    tabIndentMode:
      typeof rec['tabIndentMode'] === 'boolean'
        ? rec['tabIndentMode']
        : DEFAULT_PREFERENCES.tabIndentMode,
    guestSplitPercent: clampNum(rec['guestSplitPercent'], 15, 70, DEFAULT_PREFERENCES.guestSplitPercent),
    irSplitPercent: clampNum(rec['irSplitPercent'], 15, 70, DEFAULT_PREFERENCES.irSplitPercent),
    runnerHeightPercent: clampNum(
      rec['runnerHeightPercent'],
      18,
      75,
      DEFAULT_PREFERENCES.runnerHeightPercent,
    ),
  };
}

/**
 * Safely persist `UiPreferences` into `storage`, returning `false` if storage
 * access is blocked in sandboxed/private browsing contexts.
 *
 * @param storage Storage adapter or `null`.
 * @param prefs Preferences snapshot to persist.
 * @returns `true` if persisted, `false` if unavailable or quota-blocked.
 */
export function savePreferences(storage: StorageLike | null, prefs: UiPreferences): boolean {
  if (storage === null) {
    return false;
  }
  try {
    storage.setItem(PREFS_STORAGE_KEY, JSON.stringify(prefs));
    return true;
  } catch {
    return false;
  }
}
