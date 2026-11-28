mergeInto(LibraryManager.library, {
  gecko_coarse_clock_start__proxy: 'sync',
  gecko_coarse_clock_start: function () {
    try {
      if (globalThis.__chameleonCoarseClock) return;
      if (typeof _gecko_coarse_now_ptr !== 'function') return;
      var ptr = _gecko_coarse_now_ptr();
      if (!ptr) return;
      globalThis.__chameleonCoarseClock = true;
      var view = null;
      var current = function () {
        if (!view || view.buffer !== wasmMemory.buffer) {
          view = new BigInt64Array(wasmMemory.buffer, ptr, 1);
        }
        return view;
      };
      var nowMs = (typeof _emscripten_get_now === 'function')
        ? function () { return _emscripten_get_now(); }
        : function () { return performance.timeOrigin + performance.now(); };
      var tick = function () {
        Atomics.store(current(), 0, BigInt(Math.round(nowMs() * 1e6)));
      };
      tick();
      setInterval(tick, 1);
    } catch (e) {}
  },
});
