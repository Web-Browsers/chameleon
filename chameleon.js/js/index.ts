
import chameleonSource from '../wasm/chameleon.js?source';
import { ZSTDDecoder } from 'zstddec';
import chameleonDataZst from '../wasm/chameleon.data.zst?inline';
import assets from '../wasm/chameleon-assets.json';
import { client as wispClient } from '@mercuryworkshop/wisp-js/client';


export interface FsStat {
  size: number;
  isDir: boolean;
  mtime?: number;
}

export interface FsProvider {
  stat(path: string): Promise<FsStat | null>;
  readdir(path: string): Promise<string[]>;
  readFile(path: string): Promise<Uint8Array>;
}

export interface ProfileProvider extends FsProvider {
  writeFile(path: string, data: Uint8Array): Promise<void>;
  unlink(path: string): Promise<void>;
  mkdir(path: string): Promise<void>;
  rename(from: string, to: string): Promise<void>;
}

const DEFAULT_PROFILE_PATH = 'chameleon-profile';

const PROFILE_MOUNT = 1;
const GRE_MOUNT = 0;

const opfsAbs = (p: string) => '/opfs/' + p.replace(/^\/+|\/+$/g, '');

export interface ChameleonOptions {
  canvas: HTMLCanvasElement;
  width?: number;
  height?: number;
  env?: Record<string, string>;
  wispUrl?: string;
  fs?: FsProvider | string;
  profile?: ProfileProvider | string;
  wasm: { url: string; compressed?: boolean };
  locateFile?: (file: string) => string;
  print?: (s: string) => void;
  printErr?: (s: string) => void;
  forwardInput?: boolean;
}

const ST = 0, W = 4, H = 8, RES = 12, LEN = 16, URLOFF = 20;
const OP = URLOFF + 8192,
  EVTYPE = OP + 4, EX = OP + 8, EY = OP + 12, BTN = OP + 16, BTNS = OP + 20,
  CLICKS = OP + 24, MODS = OP + 28, KEYCODE = OP + 32, CHARCODE = OP + 36,
  DX = OP + 40, DY = OP + 44, KEYVAL = OP + 48, CURSOR = KEYVAL + 64;

const OP_LOAD = 0, OP_MOUSE = 1, OP_KEY = 2, OP_WHEEL = 3, OP_PAINT = 4, OP_EVAL = 5;
const OP_CLIP_SET = 9;
const MOD_ALT = 0x1, MOD_CTRL = 0x2, MOD_SHIFT = 0x4, MOD_META = 0x8;

const CURSORS = ['none', 'default', 'pointer', 'context-menu', 'help', 'progress',
  'wait', 'cell', 'crosshair', 'text', 'vertical-text', 'alias', 'copy', 'move',
  'no-drop', 'not-allowed', 'grab', 'grabbing', 'e-resize', 'n-resize', 'ne-resize',
  'nw-resize', 's-resize', 'se-resize', 'sw-resize', 'w-resize', 'ew-resize',
  'ns-resize', 'nesw-resize', 'nwse-resize', 'col-resize', 'row-resize',
  'all-scroll', 'zoom-in', 'zoom-out', 'auto'];

interface ChameleonModule {
  HEAPU8: Uint8Array;
  HEAP32: Int32Array;
  ENV: Record<string, string>;
  FS: any;
  _xul_cmd_ptr(): number;
  addRunDependency(id: string): void;
  removeRunDependency(id: string): void;
}
type ChameleonFactory = (opts: Record<string, unknown>) => Promise<ChameleonModule>;

const toBlobUrl = (src: string) => URL.createObjectURL(new Blob([src], { type: 'text/javascript' }));
let _chameleonUrl: string | undefined;
const chameleonBlobUrl = () => (_chameleonUrl ??= toBlobUrl(chameleonSource));

let _engine: Promise<ChameleonFactory> | undefined;
function loadEngine(): Promise<ChameleonFactory> {
  return (_engine ??= new Promise<ChameleonFactory>((resolve, reject) => {
    const have = (globalThis as Record<string, unknown>).createChameleon as ChameleonFactory | undefined;
    if (have) return resolve(have);
    const s = document.createElement('script');
    s.src = chameleonBlobUrl(); s.async = true;
    s.onload = () => {
      const f = (globalThis as Record<string, unknown>).createChameleon as ChameleonFactory | undefined;
      f ? resolve(f) : reject(new Error('chameleon.js: engine evaluated but createChameleon is missing'));
    };
    s.onerror = () => reject(new Error('chameleon.js: failed to evaluate the bundled engine'));
    document.head.appendChild(s);
  }));
}

interface Cmd {
  op: number; evType?: number; x?: number; y?: number; button?: number;
  buttons?: number; clickCount?: number; modifiers?: number; keyCode?: number;
  charCode?: number; deltaX?: number; deltaY?: number; key?: string; url?: string;
  resolve?: (v: number | string | null) => void;
}

export class Chameleon {
  private opts: ChameleonOptions;
  private canvas: HTMLCanvasElement;
  private ctx: CanvasRenderingContext2D | null = null;
  private gpu = false;
  private W: number;
  private H: number;
  private mod: ChameleonModule | null = null;
  private cmd = 0;
  private queue: Cmd[] = [];
  private running = false;
  private painting = false;
  private enc = new TextEncoder();
  private dec = new TextDecoder();
  private blitImg: ImageData | null = null;
  private blitDst32: Uint32Array | null = null;
  private popupCtx: CanvasRenderingContext2D | null = null;
  private popupImg: ImageData | null = null;
  private popupDst32: Uint32Array | null = null;
  private popupShown = false;
  private detach: Array<() => void> = [];

  constructor(opts: ChameleonOptions) {
    this.opts = opts;
    this.canvas = opts.canvas;
    this.W = opts.width ?? this.canvas.width ?? 800;
    this.H = opts.height ?? this.canvas.height ?? 600;
    this.canvas.width = this.W;
    this.canvas.height = this.H;
    this.gpu = !!this.opts.env?.CHAMELEON_GPU;
    if (this.gpu) {
      if (this.canvas.id !== 'screen') this.canvas.id = 'screen';
    } else {
      const ctx = this.canvas.getContext('2d');
      if (!ctx) throw new Error('chameleon.js: canvas already has a non-2d context');
      this.ctx = ctx;
    }
  }

  async init(): Promise<void> {
    if (this.gpu) this.setupGpuPresent();
    const print = this.opts.print ?? ((s) => console.log(s));
    const printErr = this.opts.printErr ?? ((s) => console.warn(s));

    if (!this.opts.wasm?.url) {
      throw new Error(
        "chameleon.js: the `wasm` option is required — set it to where you serve the engine wasm, " +
        "e.g. { url: '/chameleon.wasm' } (or { url: '/chameleon.wasm.zst', compressed: true }).");
    }
    const wasmUrl = this.opts.wasm.url;
    const wasmCompressed = this.opts.wasm.compressed ?? false;

    const createChameleon = await loadEngine();

    let resolveReady!: () => void;
    const ready = new Promise<void>((r) => (resolveReady = r));

    let profOpfsPath: string | undefined;
    let profProv: ProfileProvider | undefined;
    if (typeof this.opts.profile === 'string') profOpfsPath = this.opts.profile;
    else if (this.opts.profile) profProv = this.opts.profile;
    else profOpfsPath = DEFAULT_PROFILE_PATH;

    let greOpfsPath: string | undefined;
    let greProv: FsProvider | undefined;
    if (typeof this.opts.fs === 'string') greOpfsPath = this.opts.fs;
    else if (this.opts.fs) greProv = this.opts.fs;

    const moduleOpts: Record<string, unknown> = {
      print: (t: string) => {
        if (typeof t === 'string' && t.includes('READY cmd=')) resolveReady();
        print(t);
      },
      printErr,
      onAbort: (w: unknown) => printErr('[libxul] abort: ' + w),
      preRun: [(m: ChameleonModule) => {
        if (greOpfsPath || profOpfsPath) m.ENV['CHAMELEON_OPFS_MOUNT'] = '1';
        m.ENV['GRE_DIR'] = greOpfsPath ? opfsAbs(greOpfsPath) : greProv ? '/gre' : '/gre-baked';
        if (profOpfsPath) m.ENV['PROFILE_DIR'] = opfsAbs(profOpfsPath);
        m.ENV['MOZ_FORCE_DISABLE_E10S'] = '1';
        const hostMatchMedia = (globalThis as { matchMedia?: (q: string) => { matches: boolean } }).matchMedia;
        m.ENV['CHAMELEON_DARK'] = hostMatchMedia && hostMatchMedia('(prefers-color-scheme: dark)').matches ? '1' : '0';
        for (const [k, v] of Object.entries(this.opts.env ?? {})) m.ENV[k] = v;
        (m as unknown as { WispClientConnection: unknown }).WispClientConnection = wispClient.ClientConnection;
        if (this.opts.wispUrl) (m as unknown as { wispUrl: string }).wispUrl = this.opts.wispUrl;

        const mm = m as unknown as { chameleonProviders: Record<number, unknown> };
        mm.chameleonProviders = {};
        if (profProv) { mm.chameleonProviders[PROFILE_MOUNT] = profProv; m.ENV['CHAMELEON_PROFILE_PROVIDER'] = '1'; }
        if (greProv) { mm.chameleonProviders[GRE_MOUNT] = greProv; m.ENV['CHAMELEON_GRE_PROVIDER'] = '1'; }
      }],
    };
    moduleOpts.mainScriptUrlOrBlob = chameleonBlobUrl();
    if (this.opts.locateFile) moduleOpts.locateFile = this.opts.locateFile;

    {
      const decoder = new ZSTDDecoder();
      await decoder.init();
      const dataZst = new Uint8Array(await (await fetch(chameleonDataZst)).arrayBuffer());
      moduleOpts.getPreloadedPackage = (_name: string, size: number): ArrayBuffer => {
        const u = decoder.decode(dataZst, size);
        return u.byteLength === u.buffer.byteLength
          ? (u.buffer as ArrayBuffer)
          : (u.slice().buffer as ArrayBuffer);
      };
      moduleOpts.instantiateWasm = (imports: any, success: any) => {
        (async () => {
          let r: WebAssembly.WebAssemblyInstantiatedSource;
          if (wasmCompressed) {
            const zst = new Uint8Array(await (await fetch(wasmUrl)).arrayBuffer());
            const bytes = decoder.decode(zst, assets.wasmSize);
            r = await WebAssembly.instantiate(bytes as BufferSource, imports);
          } else {
            try {
              r = await WebAssembly.instantiateStreaming(fetch(wasmUrl), imports);
            } catch {
              const bytes = await (await fetch(wasmUrl)).arrayBuffer();
              r = await WebAssembly.instantiate(bytes, imports);
            }
          }
          success(r.instance, r.module);
        })().catch((e) => printErr('[libxul] wasm instantiate failed: ' + e));
        return {};
      };
    }

    this.mod = await createChameleon(moduleOpts);
    await ready;
    this.cmd = this.mod._xul_cmd_ptr();

    if (this.opts.forwardInput !== false) this.attachInput();
    this.startPaintLoop();
  }

  async load(url: string): Promise<void> {
    await this.run({ op: OP_LOAD, url });
  }

  async resize(width: number, height: number): Promise<void> {
    this.W = Math.max(1, Math.round(width));
    this.H = Math.max(1, Math.round(height));
    if (this.gpu) {
      this.syncGpuSize();
    } else {
      this.canvas.width = this.W;
      this.canvas.height = this.H;
      this.blitImg = null;
      this.blitDst32 = null;
    }
    await this.run({ op: OP_PAINT });
  }

  async evalChrome(js: string): Promise<string> {
    const r = await this.run({ op: OP_EVAL, url: js });
    return typeof r === 'string' ? r : '';
  }

  destroy(): void {
    this.running = false;
    for (const d of this.detach) d();
    this.detach = [];
  }


  private run(item: Cmd): Promise<number | string | null> {
    return new Promise((resolve) => {
      item.resolve = resolve;
      const last = this.queue[this.queue.length - 1];
      if (item.op === OP_MOUSE && item.evType === 0 && last &&
          last.op === OP_MOUSE && last.evType === 0) {
        this.queue[this.queue.length - 1] = item;
      } else {
        this.queue.push(item);
      }
      this.pump();
    });
  }

  private async pump(): Promise<void> {
    if (this.running) return;
    this.running = true;
    while (this.queue.length) {
      const item = this.queue.shift()!;
      const r = await this.runCmd(item);
      item.resolve?.(r);
    }
    this.running = false;
  }

  private async runCmd(item: Cmd): Promise<number | string | null> {
    const m = this.mod!;
    const i32 = () => m.HEAP32, u8 = () => m.HEAPU8;
    const set = (off: number, v: number) => { i32()[(this.cmd + off) >> 2] = v | 0; };
    set(W, this.W); set(H, this.H);
    set(OP, item.op);
    set(EVTYPE, item.evType || 0);
    set(EX, item.x || 0); set(EY, item.y || 0);
    set(BTN, item.button || 0);
    set(BTNS, item.buttons == null ? -1 : item.buttons);
    set(CLICKS, item.clickCount || 0);
    set(MODS, item.modifiers || 0);
    set(KEYCODE, item.keyCode || 0);
    set(CHARCODE, item.charCode || 0);
    set(DX, item.deltaX || 0); set(DY, item.deltaY || 0);
    if (item.op === OP_LOAD || item.op === OP_EVAL || item.op === OP_CLIP_SET) {
      const bytes = this.enc.encode(item.url || '');
      if (bytes.length >= 8190) return null;
      u8().set(bytes, this.cmd + URLOFF); u8()[this.cmd + URLOFF + bytes.length] = 0;
    }
    if (item.op === OP_KEY) {
      const kb = this.enc.encode(item.key || '');
      const n = Math.min(kb.length, 63);
      u8().set(kb.subarray(0, n), this.cmd + KEYVAL); u8()[this.cmd + KEYVAL + n] = 0;
    }
    Atomics.store(i32(), (this.cmd + ST) >> 2, 1);
    Atomics.notify(i32(), (this.cmd + ST) >> 2, 1);
    const start = performance.now();
    let st = 1;
    while (performance.now() - start < 120000) {
      st = Atomics.load(i32(), (this.cmd + ST) >> 2);
      if (st === 3 || st === -1) break;
      await new Promise((r) => setTimeout(r, item.op === OP_LOAD ? 20 : 4));
    }
    if (st !== 3) return null;
    if (item.op >= 5 && item.op <= 8) {
      const resPtr = i32()[(this.cmd + RES) >> 2], len = i32()[(this.cmd + LEN) >> 2];
      return (resPtr && len)
        ? this.dec.decode(new Uint8Array(u8().subarray(resPtr, resPtr + len)))
        : '';
    }
    const n = this.blit();
    if (item.op === OP_MOUSE) {
      const ck = i32()[(this.cmd + CURSOR) >> 2];
      this.canvas.style.cursor = CURSORS[ck] || 'auto';
    }
    return n;
  }

  private blit(): number {
    const m = this.mod!;
    const i32 = m.HEAP32, u8 = m.HEAPU8;
    const resPtr = i32[(this.cmd + RES) >> 2], len = i32[(this.cmd + LEN) >> 2];
    if (this.gpu) { this.drawPopupOverlay(resPtr, len); return 0; }
    if (!this.ctx) return 0;
    if (!resPtr || !len) return 0;
    if (!this.blitImg) {
      this.blitImg = this.ctx.createImageData(this.W, this.H);
      this.blitDst32 = new Uint32Array(this.blitImg.data.buffer);
    }
    const n = len >>> 2;
    if ((resPtr & 3) || resPtr + len > u8.buffer.byteLength) return 0;
    const src32 = new Uint32Array(u8.buffer, resPtr, n);
    const dst = this.blitDst32!;
    let nonWhite = 0;
    for (let i = 0; i < n; i++) {
      const p = src32[i];
      dst[i] = ((p >>> 16) & 0xFF) | (p & 0x0000FF00) | ((p & 0xFF) << 16) | 0xFF000000;
      if ((p & 0x00FFFFFF) !== 0x00FFFFFF) nonWhite++;
    }
    this.ctx.putImageData(this.blitImg, 0, 0);
    return nonWhite;
  }

  private drawPopupOverlay(resPtr: number, len: number): void {
    const octx = this.popupCtx;
    if (!octx) return;
    if (!resPtr || !len) {
      if (this.popupShown) { octx.clearRect(0, 0, this.W, this.H); this.popupShown = false; }
      return;
    }
    if (!this.popupImg || this.popupImg.width !== this.W || this.popupImg.height !== this.H) {
      this.popupImg = octx.createImageData(this.W, this.H);
      this.popupDst32 = new Uint32Array(this.popupImg.data.buffer);
    }
    const buf = this.mod!.HEAPU8.buffer;
    const n = len >>> 2;
    if ((resPtr & 3) || resPtr + len > buf.byteLength) return;
    const src32 = new Uint32Array(buf, resPtr, n);
    const dst = this.popupDst32!;
    for (let i = 0; i < n; i++) {
      const p = src32[i];
      dst[i] = ((p >>> 16) & 0xFF) | (p & 0x0000FF00) | ((p & 0xFF) << 16) | (p & 0xFF000000);
    }
    octx.putImageData(this.popupImg, 0, 0);
    this.popupShown = true;
  }

  private startPaintLoop(): void {
    if (!this.gpu) {
      const tick = async () => {
        if (!this.mod) return;
        await this.run({ op: OP_PAINT });
        if (this.mod) requestAnimationFrame(tick);
      };
      requestAnimationFrame(tick);
      return;
    }
    const IDLE_POLL_MS = 250;
    let lastPull = 0;
    const tick = async (now: number) => {
      if (!this.mod) return;
      const interval = this.popupShown ? 0 : IDLE_POLL_MS;
      if (now - lastPull >= interval) {
        lastPull = now;
        await this.run({ op: OP_PAINT });
      }
      if (this.mod) requestAnimationFrame(tick);
    };
    requestAnimationFrame(tick);
  }


  private setupGpuPresent(): void {
    const c = this.canvas;
    let wrap = c.parentElement;
    if (!wrap || wrap.dataset.libxulGlwrap !== '1') {
      wrap = document.createElement('div');
      wrap.dataset.libxulGlwrap = '1';
      c.parentNode!.insertBefore(wrap, c);
      wrap.appendChild(c);
    }
    wrap.style.position = 'relative';
    wrap.style.display = 'inline-block';
    wrap.style.lineHeight = '0';
    c.style.display = 'block';
    let ov = document.getElementById('popup-overlay') as HTMLCanvasElement | null;
    if (!ov) {
      ov = document.createElement('canvas');
      ov.id = 'popup-overlay';
      ov.style.position = 'absolute';
      ov.style.left = '0';
      ov.style.top = '0';
      ov.style.zIndex = '2';
      ov.style.pointerEvents = 'none';
      wrap.appendChild(ov);
    }
    this.popupCtx = ov.getContext('2d');
    this.syncGpuSize();
  }

  private syncGpuSize(): void {
    const c = this.canvas;
    const wrap = c.parentElement;
    if (wrap && wrap.dataset.libxulGlwrap === '1') {
      wrap.style.width = this.W + 'px';
      wrap.style.height = this.H + 'px';
    }
    c.style.width = this.W + 'px';
    c.style.height = this.H + 'px';
    const el = document.getElementById('popup-overlay') as HTMLCanvasElement | null;
    if (el) {
      el.width = this.W;
      el.height = this.H;
      el.style.width = this.W + 'px';
      el.style.height = this.H + 'px';
    }
    this.popupImg = null;
    this.popupShown = false;
  }

  private mods(e: MouseEvent | KeyboardEvent | WheelEvent): number {
    return (e.altKey ? MOD_ALT : 0) | (e.ctrlKey ? MOD_CTRL : 0) |
           (e.shiftKey ? MOD_SHIFT : 0) | (e.metaKey ? MOD_META : 0);
  }

  private xy(e: MouseEvent | WheelEvent): { x: number; y: number } {
    const r = this.canvas.getBoundingClientRect();
    return {
      x: Math.round((e.clientX - r.left) * (this.W / r.width)),
      y: Math.round((e.clientY - r.top) * (this.H / r.height)),
    };
  }

  private attachInput(): void {
    const c = this.canvas;
    const on = <K extends keyof HTMLElementEventMap>(t: K, h: (e: HTMLElementEventMap[K]) => void) => {
      c.addEventListener(t, h as EventListener);
      this.detach.push(() => c.removeEventListener(t, h as EventListener));
    };
    on('mousemove', (e) => { const p = this.xy(e); this.run({ op: OP_MOUSE, evType: 0, x: p.x, y: p.y, buttons: e.buttons, modifiers: this.mods(e) }); });
    on('mousedown', (e) => { c.focus(); const p = this.xy(e); this.run({ op: OP_MOUSE, evType: 1, x: p.x, y: p.y, button: e.button, buttons: e.buttons, clickCount: e.detail, modifiers: this.mods(e) }); });
    on('mouseup', (e) => { const p = this.xy(e); this.run({ op: OP_MOUSE, evType: 2, x: p.x, y: p.y, button: e.button, buttons: e.buttons, clickCount: e.detail, modifiers: this.mods(e) }); });
    on('contextmenu', (e) => { e.preventDefault(); const p = this.xy(e); this.run({ op: OP_MOUSE, evType: 3, x: p.x, y: p.y, button: 2, buttons: e.buttons, modifiers: this.mods(e) }); });
    on('wheel', (e) => { const p = this.xy(e); this.run({ op: OP_WHEEL, x: p.x, y: p.y, deltaX: e.deltaX, deltaY: e.deltaY, modifiers: this.mods(e) }); e.preventDefault(); });
    const keyItem = (e: KeyboardEvent, evType: number): Cmd => ({
      op: OP_KEY, evType, key: e.key, keyCode: e.keyCode,
      charCode: e.key.length === 1 ? e.key.codePointAt(0)! : 0,
      modifiers: this.mods(e),
    });
    on('keydown', (e) => {
      if ((e.ctrlKey || e.metaKey) && !e.altKey && !e.shiftKey &&
          (e.key === 'v' || e.key === 'V')) {
        e.preventDefault();
        void this.pasteThenKey(keyItem(e, 0));
        return;
      }
      this.run(keyItem(e, 0));
      e.preventDefault();
    });
    on('keyup', (e) => { this.run(keyItem(e, 1)); e.preventDefault(); });
    if (!c.hasAttribute('tabindex')) c.setAttribute('tabindex', '0');
  }

  private async pasteThenKey(key: Cmd): Promise<void> {
    try {
      const text = navigator.clipboard?.readText ? await navigator.clipboard.readText() : '';
      if (text) await this.run({ op: OP_CLIP_SET, url: text });
    } catch (e) {
      (this.opts.printErr ?? ((s: string) => console.warn(s)))(
        '[libxul] clipboard read: ' + (e instanceof Error ? e.message : String(e)));
    }
    this.run(key);
  }
}

export default Chameleon;
