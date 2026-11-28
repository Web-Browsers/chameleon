
mergeInto(LibraryManager.library, {
  $chameleonProv: (mountId) => (typeof Module !== 'undefined' && Module.chameleonProviders) ? Module.chameleonProviders[mountId] : undefined,

  provider_stat__deps: ['emscripten_proxy_finish', '$UTF8ToString', '$chameleonProv'],
  provider_stat: async function (ctx, mountId, pathPtr, outExists, outIsDir, outSize) {
    let exists = 0, isDir = 0, size = 0;
    try {
      const st = await chameleonProv(mountId).stat(UTF8ToString(pathPtr));
      if (st) { exists = 1; isDir = st.isDir ? 1 : 0; size = st.size || 0; }
    } catch (e) {}
    HEAP32[outExists >> 2] = exists;
    HEAP32[outIsDir >> 2] = isDir;
    HEAPU32[outSize >> 2] = size >>> 0;
    HEAPU32[(outSize >> 2) + 1] = Math.floor(size / 4294967296);
    _emscripten_proxy_finish(ctx);
  },

  provider_read__deps: ['emscripten_proxy_finish', '$UTF8ToString', '$chameleonProv', 'malloc'],
  provider_read: async function (ctx, mountId, pathPtr, outPtr, outLen, outErr) {
    let p = 0, n = 0, err = 0;
    try {
      const data = await chameleonProv(mountId).readFile(UTF8ToString(pathPtr));
      n = data.length;
      if (n > 0) { p = _malloc(n); HEAPU8.set(data, p); }
    } catch (e) { err = 1; }
    HEAPU32[outPtr >> 2] = p;
    HEAP32[outLen >> 2] = n;
    HEAP32[outErr >> 2] = err;
    _emscripten_proxy_finish(ctx);
  },

  provider_write__deps: ['emscripten_proxy_finish', '$UTF8ToString', '$chameleonProv'],
  provider_write: async function (ctx, mountId, pathPtr, dataPtr, len, outErr) {
    let err = 0;
    try {
      await chameleonProv(mountId).writeFile(UTF8ToString(pathPtr), HEAPU8.slice(dataPtr, dataPtr + len));
    } catch (e) { err = 1; }
    HEAP32[outErr >> 2] = err;
    _emscripten_proxy_finish(ctx);
  },

  provider_readdir__deps: ['emscripten_proxy_finish', '$UTF8ToString', '$stringToUTF8OnStack', '$stackSave', '$stackRestore', '$chameleonProv'],
  provider_readdir: async function (ctx, mountId, pathPtr, entriesVec, outErr) {
    let err = 0;
    try {
      const prov = chameleonProv(mountId);
      const dir = UTF8ToString(pathPtr);
      const names = await prov.readdir(dir);
      for (const name of names) {
        let isDir = 0;
        try { const st = await prov.stat(dir ? dir + '/' + name : name); if (st && st.isDir) isDir = 1; } catch (e) {}
        const sp = stackSave();
        _provider_record_entry(entriesVec, stringToUTF8OnStack(name), isDir);
        stackRestore(sp);
      }
    } catch (e) { err = 1; }
    HEAP32[outErr >> 2] = err;
    _emscripten_proxy_finish(ctx);
  },

  provider_mkdir__deps: ['emscripten_proxy_finish', '$UTF8ToString', '$chameleonProv'],
  provider_mkdir: async function (ctx, mountId, pathPtr, outErr) {
    let err = 0;
    try { await chameleonProv(mountId).mkdir(UTF8ToString(pathPtr)); } catch (e) { err = 1; }
    HEAP32[outErr >> 2] = err;
    _emscripten_proxy_finish(ctx);
  },

  provider_unlink__deps: ['emscripten_proxy_finish', '$UTF8ToString', '$chameleonProv'],
  provider_unlink: async function (ctx, mountId, pathPtr, outErr) {
    let err = 0;
    try { await chameleonProv(mountId).unlink(UTF8ToString(pathPtr)); } catch (e) { err = 1; }
    HEAP32[outErr >> 2] = err;
    _emscripten_proxy_finish(ctx);
  },

  provider_rename__deps: ['emscripten_proxy_finish', '$UTF8ToString', '$chameleonProv'],
  provider_rename: async function (ctx, mountId, fromPtr, toPtr, outErr) {
    let err = 0;
    try { await chameleonProv(mountId).rename(UTF8ToString(fromPtr), UTF8ToString(toPtr)); } catch (e) { err = 1; }
    HEAP32[outErr >> 2] = err;
    _emscripten_proxy_finish(ctx);
  },
});
