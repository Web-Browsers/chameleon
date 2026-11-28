mergeInto(LibraryManager.library, {
  emaudio_get_rate__proxy: 'sync',
  emaudio_get_rate: function () {
    try {
      var A = globalThis.__emAudio || (globalThis.__emAudio = {});
      if (!A.ctx) {
        var AC = globalThis.AudioContext || globalThis.webkitAudioContext;
        if (!AC) return 0;
        A.ctx = new AC();
        var src = [
          'class ChameleonOut extends AudioWorkletProcessor {',
          '  constructor() {',
          '    super();',
          '    this.i32 = null;',
          '    this.port.onmessage = (e) => {',
          '      const d = e.data;',
          '      if (d.stop) { this.i32 = null; return; }',
          '      this.i32 = new Int32Array(d.sab);',
          '      this.f32 = new Float32Array(d.sab);',
          '      this.wIdx = d.ring >> 2;',
          '      this.rIdx = (d.ring + 4) >> 2;',
          '      this.dataF = (d.ring + 8) >> 2;',
          '      this.cap = d.cap;',
          '      this.ch = d.channels;',
          '    };',
          '  }',
          '  process(inputs, outputs) {',
          '    const out = outputs[0];',
          '    const frames = out[0].length;',
          '    if (!this.i32) { for (let c = 0; c < out.length; c++) out[c].fill(0); return true; }',
          '    const w = Atomics.load(this.i32, this.wIdx);',
          '    const r = Atomics.load(this.i32, this.rIdx);',
          '    const avail = (w - r) >>> 0;',
          '    const n = avail < frames ? avail : frames;',
          '    const ch = this.ch, cap = this.cap, dataF = this.dataF, f32 = this.f32;',
          '    for (let i = 0; i < n; i++) {',
          '      const pos = dataF + (((r + i) & (cap - 1)) * ch);',
          '      for (let c = 0; c < out.length; c++) out[c][i] = f32[pos + (c < ch ? c : ch - 1)];',
          '    }',
          '    for (let i = n; i < frames; i++) { for (let c = 0; c < out.length; c++) out[c][i] = 0; }',
          '    Atomics.store(this.i32, this.rIdx, (r + n) >>> 0);',
          '    return true;',
          '  }',
          '}',
          'registerProcessor("chameleon-out", ChameleonOut);',
        ].join('\n');
        var url = URL.createObjectURL(new Blob([src], { type: 'text/javascript' }));
        A.ctx.audioWorklet.addModule(url).then(function () {
          A.node = new AudioWorkletNode(A.ctx, 'chameleon-out', {
            numberOfInputs: 0, numberOfOutputs: 1, outputChannelCount: [2],
          });
          A.node.connect(A.ctx.destination);
          A.ready = true;
          if (A.pending) A.node.port.postMessage(A.pending);
        }).catch(function (e) {
          console.error('[emaudio] worklet addModule failed:', e && e.message ? e.message : e);
        });
        var resume = function () { if (A.ctx && A.ctx.state !== 'running') A.ctx.resume(); };
        ['pointerdown', 'keydown', 'touchstart'].forEach(function (ev) {
          addEventListener(ev, resume, { capture: true });
        });
      }
      return A.ctx.sampleRate | 0;
    } catch (e) {
      console.error('[emaudio] get_rate failed:', e && e.message ? e.message : e);
      return 0;
    }
  },

  emaudio_start__proxy: 'sync',
  emaudio_start: function (ring, capFrames, channels, rate) {
    try {
      var A = globalThis.__emAudio;
      if (!A || !A.ctx) return -1;
      var msg = { sab: wasmMemory.buffer, ring: ring, cap: capFrames, channels: channels };
      A.pending = msg;
      if (A.ready && A.node) A.node.port.postMessage(msg);
      if (A.ctx.state !== 'running') A.ctx.resume();
      return 0;
    } catch (e) {
      console.error('[emaudio] start failed:', e && e.message ? e.message : e);
      return -1;
    }
  },

  emaudio_stop__proxy: 'sync',
  emaudio_stop: function () {
    try {
      var A = globalThis.__emAudio;
      if (A && A.node) A.node.port.postMessage({ stop: true });
      if (A) A.pending = null;
    } catch (e) {}
  },
});
