/**
 * @file Lightweight, zero-dependency DOM & HTML5 parser harness for deterministic Node.js tests.
 * @module tests/dom-harness
 *
 * Parses `web/index.html` into an interactive tree implementing `Document`, `HTMLElement`,
 * `DocumentFragment`, `Text`, `Event`, `KeyboardEvent`, `DragEvent`, `getElementById`,
 * `querySelector`, `querySelectorAll`, `closest`, `replaceChildren`, `style`, and events.
 */

interface ListenerFn {
  (event: FakeEvent): void;
}

/** Minimal DOM `Event` / `KeyboardEvent` / `DragEvent` compatible object. */
export class FakeEvent {
  public readonly type: string;
  public readonly bubbles: boolean;
  public defaultPrevented: boolean;
  public target: FakeNode | null;
  public key: string;
  public ctrlKey: boolean;
  public metaKey: boolean;
  public shiftKey: boolean;
  public dataTransfer: { readonly files?: readonly File[] } | undefined;

  public constructor(
    type: string,
    init: {
      readonly bubbles?: boolean;
      readonly key?: string;
      readonly ctrlKey?: boolean;
      readonly metaKey?: boolean;
      readonly shiftKey?: boolean;
      readonly dataTransfer?: { readonly files?: readonly File[] };
    } = {},
  ) {
    this.type = type;
    this.bubbles = init.bubbles ?? true;
    this.defaultPrevented = false;
    this.target = null;
    this.key = init.key ?? '';
    this.ctrlKey = init.ctrlKey ?? false;
    this.metaKey = init.metaKey ?? false;
    this.shiftKey = init.shiftKey ?? false;
    this.dataTransfer = init.dataTransfer;
  }

  public preventDefault(): void {
    this.defaultPrevented = true;
  }
}

/** Base node class for `FakeElement`, `FakeText`, and `FakeFragment`. */
export class FakeNode {
  public parentNode: FakeElement | FakeFragment | null = null;
  public childNodes: FakeNode[] = [];
  public ownerDocument: FakeDocument | null = null;

  public get textContent(): string {
    return this.childNodes.map((c) => c.textContent).join('');
  }

  public set textContent(val: string) {
    this.childNodes = [];
    if (val !== '' && this.ownerDocument !== null) {
      const tn = new FakeText(val);
      tn.ownerDocument = this.ownerDocument;
      tn.parentNode = this as unknown as FakeElement;
      this.childNodes.push(tn);
    }
  }
}

/** Minimal `Text` node implementation. */
export class FakeText extends FakeNode {
  private data: string;

  public constructor(data: string) {
    super();
    this.data = data;
  }

  public override get textContent(): string {
    return this.data;
  }

  public override set textContent(val: string) {
    this.data = val;
  }
}

/** Minimal `DocumentFragment` implementation. */
export class FakeFragment extends FakeNode {
  public appendChild<T extends FakeNode>(child: T): T {
    if (child instanceof FakeFragment) {
      for (const grand of [...child.childNodes]) {
        this.appendChild(grand);
      }
      return child;
    }
    if (child.parentNode !== null) {
      const idx = child.parentNode.childNodes.indexOf(child);
      if (idx >= 0) child.parentNode.childNodes.splice(idx, 1);
    }
    child.parentNode = this;
    this.childNodes.push(child);
    return child;
  }
}

/** Minimal `CSSStyleDeclaration` map supporting `setProperty` / `getPropertyValue`. */
export class FakeStyle {
  private readonly props = new Map<string, string>();

  public setProperty(name: string, value: string): void {
    this.props.set(name, value);
  }

  public getPropertyValue(name: string): string {
    return this.props.get(name) ?? '';
  }
}

/** Interactive `HTMLElement` / `HTMLInputElement` / `HTMLSelectElement` / `HTMLDialogElement` implementation. */
export class FakeElement extends FakeNode {
  public readonly tagName: string;
  public readonly style: FakeStyle = new FakeStyle();
  public readonly attributes = new Map<string, string>();
  private readonly listeners = new Map<string, ListenerFn[]>();

  public checked: boolean = false;
  public readOnly: boolean = false;
  public open: boolean = false;
  public selected: boolean = false;
  public scrollTop: number = 0;
  public scrollLeft: number = 0;
  public selectionStart: number = 0;
  public selectionEnd: number = 0;
  public files: File[] | null = null;
  public href: string = '';
  public download: string = '';
  private internalValue: string | null = null;

  public constructor(tagName: string, owner: FakeDocument) {
    super();
    this.tagName = tagName.toUpperCase();
    this.ownerDocument = owner;
  }

  public get id(): string {
    return this.attributes.get('id') ?? '';
  }

  public set id(val: string) {
    this.setAttribute('id', val);
  }

  public get className(): string {
    return this.attributes.get('class') ?? '';
  }

  public set className(val: string) {
    this.setAttribute('class', val);
  }

  public get type(): string {
    return this.attributes.get('type') ?? '';
  }

  public set type(val: string) {
    this.setAttribute('type', val);
  }

  public get htmlFor(): string {
    return this.attributes.get('for') ?? '';
  }

  public set htmlFor(val: string) {
    this.setAttribute('for', val);
  }

  public get label(): string {
    return this.attributes.get('label') ?? '';
  }

  public set label(val: string) {
    this.setAttribute('label', val);
  }

  public get value(): string {
    if (this.internalValue !== null) {
      return this.internalValue;
    }
    if (this.tagName === 'SELECT') {
      const opts = this.querySelectorAll('option');
      const sel = opts.find((o) => o.selected || o.hasAttribute('selected')) ?? opts[0];
      return sel !== undefined ? sel.value : '';
    }
    if (this.tagName === 'OPTION') {
      return this.attributes.get('value') ?? this.textContent;
    }
    if (this.tagName === 'TEXTAREA') {
      return this.textContent;
    }
    return this.attributes.get('value') ?? '';
  }

  public set value(val: string) {
    this.internalValue = val;
    if (this.tagName === 'SELECT') {
      for (const opt of this.querySelectorAll('option')) {
        opt.selected = opt.value === val;
      }
    }
  }

  public setAttribute(name: string, value: string): void {
    const key = name.toLowerCase();
    this.attributes.set(key, value);
    if (key === 'checked') this.checked = true;
    if (key === 'selected') this.selected = true;
    if (key === 'open') this.open = true;
  }

  public getAttribute(name: string): string | null {
    return this.attributes.get(name.toLowerCase()) ?? null;
  }

  public hasAttribute(name: string): boolean {
    return this.attributes.has(name.toLowerCase());
  }

  public removeAttribute(name: string): void {
    const key = name.toLowerCase();
    this.attributes.delete(key);
    if (key === 'open') this.open = false;
  }

  public appendChild<T extends FakeNode>(child: T): T {
    if (child instanceof FakeFragment) {
      for (const grand of [...child.childNodes]) {
        this.appendChild(grand);
      }
      child.childNodes = [];
      return child;
    }
    if (child.parentNode !== null) {
      const idx = child.parentNode.childNodes.indexOf(child);
      if (idx >= 0) child.parentNode.childNodes.splice(idx, 1);
    }
    child.parentNode = this;
    this.childNodes.push(child);
    return child;
  }

  public replaceChildren(...nodes: FakeNode[]): void {
    this.childNodes = [];
    this.internalValue = this.tagName === 'SELECT' ? null : this.internalValue;
    for (const n of nodes) {
      this.appendChild(n);
    }
  }

  public remove(): void {
    if (this.parentNode !== null) {
      const idx = this.parentNode.childNodes.indexOf(this);
      if (idx >= 0) this.parentNode.childNodes.splice(idx, 1);
      this.parentNode = null;
    }
  }

  public focus(): void {
    if (this.ownerDocument !== null) {
      this.ownerDocument.activeElement = this;
    }
  }

  public click(): void {
    this.dispatchEvent(new FakeEvent('click', { bubbles: true }));
  }

  public setSelectionRange(start: number, end: number): void {
    this.selectionStart = start;
    this.selectionEnd = end;
  }

  public showModal(): void {
    this.setAttribute('open', '');
  }

  public close(): void {
    this.removeAttribute('open');
  }

  public addEventListener(type: string, fn: ListenerFn): void {
    let arr = this.listeners.get(type);
    if (arr === undefined) {
      arr = [];
      this.listeners.set(type, arr);
    }
    arr.push(fn);
  }

  public dispatchEvent(ev: FakeEvent): boolean {
    if (ev.target === null) {
      ev.target = this;
    }
    let cur: FakeNode | null = this;
    while (cur !== null) {
      if (cur instanceof FakeElement) {
        const list = cur.listeners.get(ev.type);
        if (list !== undefined) {
          for (const fn of [...list]) {
            fn(ev);
          }
        }
      }
      if (!ev.bubbles) break;
      cur = cur.parentNode;
    }
    return !ev.defaultPrevented;
  }

  public matches(selector: string): boolean {
    return selector
      .split(',')
      .map((s) => s.trim())
      .some((sel) => matchesSingleSelector(this, sel));
  }

  public closest(selector: string): FakeElement | null {
    let cur: FakeNode | null = this;
    while (cur !== null) {
      if (cur instanceof FakeElement && cur.matches(selector)) {
        return cur;
      }
      cur = cur.parentNode;
    }
    return null;
  }

  public querySelector(selector: string): FakeElement | null {
    return this.querySelectorAll(selector)[0] ?? null;
  }

  public querySelectorAll(selector: string): FakeElement[] {
    const out: FakeElement[] = [];
    const walk = (node: FakeNode): void => {
      for (const child of node.childNodes) {
        if (child instanceof FakeElement) {
          if (child.matches(selector)) {
            out.push(child);
          }
          walk(child);
        }
      }
    };
    walk(this);
    return out;
  }
}

/** Match simple compound CSS selectors (`tag`, `#id`, `.cls`, `[attr="val"]`, `[attr]`). */
function matchesSingleSelector(el: FakeElement, sel: string): boolean {
  if (sel === '') return false;
  let rest = sel;

  const tagMatch = /^[A-Za-z][A-Za-z0-9-]*/.exec(rest);
  if (tagMatch !== null) {
    if (el.tagName !== tagMatch[0].toUpperCase()) return false;
    rest = rest.slice(tagMatch[0].length);
  }

  while (rest.length > 0) {
    if (rest.startsWith('#')) {
      const m = /^#([A-Za-z0-9_-]+)/.exec(rest);
      if (m === null || el.id !== m[1]) return false;
      rest = rest.slice(m[0].length);
      continue;
    }
    if (rest.startsWith('.')) {
      const m = /^\.([A-Za-z0-9_-]+)/.exec(rest);
      const classes = el.className.split(/\s+/);
      if (m === null || !classes.includes(m[1] as string)) return false;
      rest = rest.slice(m[0].length);
      continue;
    }
    if (rest.startsWith('[')) {
      const close = rest.indexOf(']');
      if (close < 0) return false;
      const body = rest.slice(1, close);
      const eq = body.indexOf('=');
      if (eq < 0) {
        if (!el.hasAttribute(body.trim())) return false;
      } else {
        const attrName = body.slice(0, eq).trim();
        const attrVal = body.slice(eq + 1).trim().replace(/^["']|["']$/g, '');
        if (el.getAttribute(attrName) !== attrVal) return false;
      }
      rest = rest.slice(close + 1);
      continue;
    }
    return false;
  }
  return true;
}

/** Minimal `Document` implementation backing `createMinimalDocument` and `parseHtmlToDocument`. */
export class FakeDocument {
  public readonly documentElement: FakeElement;
  public readonly head: FakeElement;
  public readonly body: FakeElement;
  public activeElement: FakeElement | null = null;

  public constructor() {
    this.documentElement = new FakeElement('html', this);
    this.head = new FakeElement('head', this);
    this.body = new FakeElement('body', this);
    this.documentElement.appendChild(this.head);
    this.documentElement.appendChild(this.body);
  }

  public createElement(tag: string): FakeElement {
    return new FakeElement(tag, this);
  }

  public createTextNode(data: string): FakeText {
    const t = new FakeText(data);
    t.ownerDocument = this;
    return t;
  }

  public createDocumentFragment(): FakeFragment {
    const f = new FakeFragment();
    f.ownerDocument = this;
    return f;
  }

  public getElementById(id: string): FakeElement | null {
    return this.documentElement.querySelector(`#${id}`);
  }

  public querySelector(selector: string): FakeElement | null {
    if (this.documentElement.matches(selector)) return this.documentElement;
    return this.documentElement.querySelector(selector);
  }

  public querySelectorAll(selector: string): FakeElement[] {
    const res = this.documentElement.querySelectorAll(selector);
    return this.documentElement.matches(selector) ? [this.documentElement, ...res] : res;
  }
}

const VOID_TAGS: ReadonlySet<string> = new Set([
  'META',
  'LINK',
  'IMG',
  'INPUT',
  'BR',
  'HR',
  'SOURCE',
]);

/** Decode basic HTML character entities (`&amp;`, `&lt;`, `&gt;`, `&quot;`, `&mdash;`). */
function decodeEntities(raw: string): string {
  return raw
    .replace(/&amp;/g, '&')
    .replace(/&lt;/g, '<')
    .replace(/&gt;/g, '>')
    .replace(/&quot;/g, '"')
    .replace(/&#39;/g, "'");
}

/** Create an empty `Document` cast cleanly for TypeScript DOM consumers. */
export function createMinimalDocument(): Document {
  return new FakeDocument() as unknown as Document;
}

/** Parse a well-formed HTML5 document (`web/index.html`) into a `Document`. */
export function parseHtmlToDocument(html: string): Document {
  const doc = new FakeDocument();
  const stripped = html.replace(/<!--[\s\S]*?-->/g, '').replace(/<!DOCTYPE[^>]*>/i, '');

  const tagRe = /<\/?([A-Za-z][A-Za-z0-9-]*)([^>]*)>|([^<]+)/g;
  const stack: FakeElement[] = [doc.documentElement];
  let m: RegExpExecArray | null;

  while ((m = tagRe.exec(stripped)) !== null) {
    const full = m[0];
    const tagName = m[1];
    const attrStr = m[2] ?? '';
    const textChunk = m[3];

    if (textChunk !== undefined) {
      if (textChunk.trim() !== '') {
        const top = stack[stack.length - 1];
        if (top !== undefined) {
          top.appendChild(doc.createTextNode(decodeEntities(textChunk)));
        }
      }
      continue;
    }

    if (tagName === undefined) continue;
    const upper = tagName.toUpperCase();

    if (full.startsWith('</')) {
      if (stack.length > 1 && stack[stack.length - 1]?.tagName === upper) {
        stack.pop();
      }
      continue;
    }

    let el: FakeElement;
    if (upper === 'HTML') {
      el = doc.documentElement;
    } else if (upper === 'HEAD') {
      el = doc.head;
    } else if (upper === 'BODY') {
      el = doc.body;
    } else {
      el = doc.createElement(upper);
      stack[stack.length - 1]?.appendChild(el);
    }

    const attrRe = /([A-Za-z_:][A-Za-z0-9_.:-]*)(?:\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s>]+)))?/g;
    let am: RegExpExecArray | null;
    while ((am = attrRe.exec(attrStr)) !== null) {
      const aName = am[1];
      if (aName === undefined || aName === '/') continue;
      const aVal = am[2] ?? am[3] ?? am[4] ?? '';
      el.setAttribute(aName, decodeEntities(aVal));
    }

    const selfClosing = attrStr.trimEnd().endsWith('/') || VOID_TAGS.has(upper);
    if (!selfClosing && upper !== 'HTML') {
      stack.push(el);
    }
  }

  return doc as unknown as Document;
}

/**
 * Build a valid uncompressed NVIDIA fatbin archive wrapping `payload` (`kind`: 1=PTX, 2=cubin).
 *
 * @param payload Embedded PTX or cubin bytes.
 * @param kind Fatbin member kind (`1` = PTX, `2` = cubin).
 * @param arch SM target architecture number (e.g. `89`).
 * @returns Complete fatbin binary buffer with magic `0xba55ed50`.
 */
export function buildUncompressedFatbin(
  payload: Uint8Array,
  kind: 1 | 2 = 2,
  arch: number = 89,
): Uint8Array {
  const pad = (payload.byteLength + 7) & ~7;
  const fsz = 64 + pad;
  const total = 16 + fsz;
  const out = new Uint8Array(total);
  const dv = new DataView(out.buffer);
  dv.setUint32(0, 0xba55ed50, true);
  dv.setUint16(4, 1, true);
  dv.setUint16(6, 16, true);
  dv.setBigUint64(8, BigInt(fsz), true);
  dv.setUint16(16 + 0, kind, true);
  dv.setUint32(16 + 4, 64, true);
  dv.setBigUint64(16 + 8, BigInt(pad), true);
  dv.setUint32(16 + 16, payload.byteLength, true);
  dv.setUint16(16 + 24, 0, true);
  dv.setUint16(16 + 26, 1, true);
  dv.setUint32(16 + 28, arch, true);
  dv.setBigUint64(16 + 56, BigInt(payload.byteLength), true);
  out.set(payload, 16 + 64);
  return out;
}
