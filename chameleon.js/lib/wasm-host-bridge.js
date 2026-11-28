
mergeInto(LibraryManager.library, {
  wasmhost_compile: function (ptr, len) {
    try {
      if (typeof WebAssembly === 'undefined') return -1;
      var bytes = HEAPU8.slice(ptr, ptr + len);
      var mod = new WebAssembly.Module(bytes);
      var reg = globalThis.__whReg || (globalThis.__whReg = []);
      var h = reg.length;
      reg.push({
        mod: mod, inst: null,
        imports: WebAssembly.Module.imports(mod),
        exps: WebAssembly.Module.exports(mod),
        fns: null, memObjId: -1,
      });
      return h;
    } catch (e) {
      console.error('[wasm-host] compile failed:', e && e.message ? e.message : e);
      return -1;
    }
  },

  wasmhost_import_count: function (h) {
    var r = globalThis.__whReg && globalThis.__whReg[h];
    return r ? r.imports.length : 0;
  },
  wasmhost_import_kind: function (h, i) {
    var r = globalThis.__whReg && globalThis.__whReg[h];
    if (!r) return -1;
    var k = r.imports[i].kind;
    return k === 'function' ? 0 : k === 'table' ? 1 : k === 'memory' ? 2 : 3;
  },
  wasmhost_import_module__deps: ['$stringToUTF8', '$lengthBytesUTF8'],
  wasmhost_import_module: function (h, i, buf, buflen) {
    var r = globalThis.__whReg && globalThis.__whReg[h];
    if (!r) return 0;
    var s = r.imports[i].module, need = lengthBytesUTF8(s);
    stringToUTF8(s, buf, buflen);
    return need < buflen ? need : buflen - 1;
  },
  wasmhost_import_name__deps: ['$stringToUTF8', '$lengthBytesUTF8'],
  wasmhost_import_name: function (h, i, buf, buflen) {
    var r = globalThis.__whReg && globalThis.__whReg[h];
    if (!r) return 0;
    var s = r.imports[i].name, need = lengthBytesUTF8(s);
    stringToUTF8(s, buf, buflen);
    return need < buflen ? need : buflen - 1;
  },

  $whSyncMem: function (h, dir) {
    var r = globalThis.__whReg[h];
    if (!r || r.memObjId < 0) return;
    var mem = globalThis.__whObj[r.memObjId];
    var mir = globalThis.__whObjMirror && globalThis.__whObjMirror[r.memObjId];
    if (!mem || !mir) return;
    var hb = new Uint8Array(mem.buffer);
    var n = mir.len < hb.length ? mir.len : hb.length;
    if (dir === 0) hb.set(HEAPU8.subarray(mir.ptr, mir.ptr + n));
    else HEAPU8.set(hb.subarray(0, n), mir.ptr);
  },

  wasmhost_instantiate__deps: ['$whSyncMem'],
  wasmhost_instantiate: function (h, callbackIdsPtr, importCount) {
    try {
      var r = globalThis.__whReg && globalThis.__whReg[h];
      if (!r) return -1;

      function shimFor(cbid, hh) {
        return function () {
          whSyncMem(hh, 1);
          var argc = arguments.length;
          if (argc > 64) argc = 64;
          var scratch = globalThis.__whScratch;
          if (!scratch) scratch = globalThis.__whScratch = Module._malloc(64 * 8);
          var base = scratch >> 3;
          for (var i = 0; i < argc; i++) {
            var a = arguments[i];
            HEAPF64[base + i] = typeof a === 'bigint' ? Number(a) : a;
          }
          var ret = Module._wasmhost_invoke_import(cbid, scratch, argc);
          whSyncMem(hh, 0);
          return ret;
        };
      }

      var hostImports = {};
      var __uptr = callbackIdsPtr >>> 0;
      var __mem = (typeof wasmMemory !== 'undefined' && wasmMemory) ? wasmMemory
                : (typeof Module !== 'undefined' && Module.wasmMemory) ? Module.wasmMemory : null;
      var __ids = (__mem && (__uptr + importCount * 4) <= __mem.buffer.byteLength)
                ? new Int32Array(__mem.buffer, __uptr, importCount)
                : null;
      for (var i = 0; i < importCount; i++) {
        var imp = r.imports[i];
        if (!hostImports[imp.module]) hostImports[imp.module] = {};
        var id = __ids ? __ids[i] : HEAP32[(__uptr >>> 2) + i];
        if (id === -2) {
          hostImports[imp.module][imp.name] = function (site, argc) {
            return Module._wasmjit_invoke(site, argc);
          };
          continue;
        }
        if (id === -3) {
          hostImports[imp.module][imp.name] = function (kind, site) {
            return Module._wjhelp(kind, site);
          };
          continue;
        }
        if (id === -10) {
          hostImports[imp.module][imp.name] = function (kind, a, b, c) {
            return Module._b_help(kind, a, b, c);
          };
          continue;
        }
        if (id < 0) continue;
        if (imp.kind === 'function') {
          hostImports[imp.module][imp.name] = shimFor(id, h);
        } else {
          hostImports[imp.module][imp.name] = globalThis.__whObj[id];
          if (imp.kind === 'memory') r.memObjId = id;
        }
      }

      var inst = new WebAssembly.Instance(r.mod, hostImports);
      r.inst = inst;
      var fns = [];
      for (var j = 0; j < r.exps.length; j++) {
        fns.push(r.exps[j].kind === 'function' ? inst.exports[r.exps[j].name] : null);
      }
      r.fns = fns;
      return 0;
    } catch (e) {
      console.error('[wasm-host] instantiate failed:', e && e.message ? e.message : e);
      return -1;
    }
  },

  wasmhost_export_count: function (h) {
    var r = globalThis.__whReg && globalThis.__whReg[h];
    return r ? r.exps.length : 0;
  },
  wasmhost_export_kind: function (h, i) {
    var r = globalThis.__whReg && globalThis.__whReg[h];
    if (!r) return -1;
    var k = r.exps[i].kind;
    return k === 'function' ? 0 : k === 'table' ? 1 : k === 'memory' ? 2 : 3;
  },
  wasmhost_export_name__deps: ['$stringToUTF8', '$lengthBytesUTF8'],
  wasmhost_export_name: function (h, i, buf, buflen) {
    var r = globalThis.__whReg && globalThis.__whReg[h];
    if (!r) return 0;
    var s = r.exps[i].name, need = lengthBytesUTF8(s);
    stringToUTF8(s, buf, buflen);
    return need < buflen ? need : buflen - 1;
  },

  wasmhost_export_register_mem: function (h, idx) {
    var r = globalThis.__whReg && globalThis.__whReg[h];
    if (!r || !r.inst) return -1;
    var mem = r.inst.exports[r.exps[idx].name];
    if (!(mem instanceof WebAssembly.Memory)) return -1;
    var reg = globalThis.__whObj || (globalThis.__whObj = []);
    var id = reg.length; reg.push(mem);
    r.memObjId = id;
    return id;
  },
  wasmhost_export_register_obj: function (h, idx) {
    var r = globalThis.__whReg && globalThis.__whReg[h];
    if (!r || !r.inst) return -1;
    var obj = r.inst.exports[r.exps[idx].name];
    if (obj == null) return -1;
    var reg = globalThis.__whObj || (globalThis.__whObj = []);
    var id = reg.length; reg.push(obj);
    (globalThis.__whObjOwner || (globalThis.__whObjOwner = {}))[id] = h;
    return id;
  },

  wasmhost_table_length: function (id) {
    var t = globalThis.__whObj && globalThis.__whObj[id];
    return t && typeof t.length === 'number' ? t.length : -1;
  },
  wasmhost_table_grow: function (id, delta) {
    var t = globalThis.__whObj && globalThis.__whObj[id];
    if (!t) return -1;
    try { return t.grow(delta); } catch (e) { return -1; }
  },
  wasmhost_table_call__deps: ['$whSyncMem'],
  wasmhost_table_call: function (id, idx, argsptr, argc) {
    var t = globalThis.__whObj && globalThis.__whObj[id];
    if (!t) return 0;
    var fn; try { fn = t.get(idx); } catch (e) { return 0; }
    if (typeof fn !== 'function') return 0;
    var owner = globalThis.__whObjOwner && globalThis.__whObjOwner[id];
    if (owner !== undefined) whSyncMem(owner, 0);
    var base = argsptr >> 3;
    var args = new Array(argc);
    for (var i = 0; i < argc; i++) args[i] = HEAPF64[base + i];
    var v = fn.apply(null, args);
    if (owner !== undefined) whSyncMem(owner, 1);
    return typeof v === 'number' ? v : (typeof v === 'bigint' ? Number(v) : 0);
  },
  wasmhost_table_set_null: function (id, idx) {
    var t = globalThis.__whObj && globalThis.__whObj[id];
    if (!t) return -1;
    try { t.set(idx, null); return 0; } catch (e) { return -1; }
  },
  wasmhost_table_set_hostfn: function (tableId, idx, srcHandle, srcIdx) {
    var t = globalThis.__whObj && globalThis.__whObj[tableId];
    var r = globalThis.__whReg && globalThis.__whReg[srcHandle];
    if (!t || !r || !r.fns) return -1;
    var fn = r.fns[srcIdx];
    if (typeof fn !== 'function') return -1;
    try { t.set(idx, fn); return 0; } catch (e) { return -1; }
  },

  wasmhost_global_get: function (id) {
    var g = globalThis.__whObj && globalThis.__whObj[id];
    if (!g) return 0;
    var v = g.value;
    return typeof v === 'bigint' ? Number(v) : (typeof v === 'number' ? v : 0);
  },
  wasmhost_global_set: function (id, val) {
    var g = globalThis.__whObj && globalThis.__whObj[id];
    if (!g) return -1;
    try { g.value = val; return 0; } catch (e) { return -1; }
  },

  wasmhost_call__deps: ['$whSyncMem', '$addFunction'],
  wasmhost_call: function (h, idx, argsptr, argc) {
    var r = globalThis.__whReg && globalThis.__whReg[h];
    if (!r || !r.fns) return 0;
    if (idx === -1) {
      if (r.directIdx === undefined) {
        var f0 = r.fns[0];
        try { r.directIdx = (typeof f0 === 'function') ? addFunction(f0, 'dd') : 0; }
        catch (e) { r.directIdx = 0; }
      }
      return r.directIdx;
    }
    var fn = r.fns[idx];
    if (typeof fn !== 'function') return 0;
    var base = argsptr >> 3;
    var args = new Array(argc);
    for (var i = 0; i < argc; i++) args[i] = HEAPF64[base + i];
    whSyncMem(h, 0);
    var v = fn.apply(null, args);
    whSyncMem(h, 1);
    return typeof v === 'number' ? v : (typeof v === 'bigint' ? Number(v) : 0);
  },

  wasmhost_mem_new: function (initialPages, maxPages, shared) {
    try {
      var desc = { initial: initialPages };
      if (maxPages >= 0) desc.maximum = maxPages;
      else if (shared) desc.maximum = initialPages;
      if (shared) desc.shared = true;
      var mem = new WebAssembly.Memory(desc);
      var reg = globalThis.__whObj || (globalThis.__whObj = []);
      var id = reg.length; reg.push(mem); return id;
    } catch (e) {
      console.error('[wasm-host] mem_new failed:', e && e.message ? e.message : e);
      return -1;
    }
  },
  wasmhost_table_new: function (initial, maxN, isExternref) {
    try {
      var desc = { initial: initial, element: isExternref ? 'externref' : 'anyfunc' };
      if (maxN >= 0) desc.maximum = maxN;
      var t = new WebAssembly.Table(desc);
      var reg = globalThis.__whObj || (globalThis.__whObj = []);
      var id = reg.length; reg.push(t); return id;
    } catch (e) {
      console.error('[wasm-host] table_new failed:', e && e.message ? e.message : e);
      return -1;
    }
  },
  wasmhost_global_new: function (val, kind, mut) {
    try {
      var type = kind === 0 ? 'i32' : kind === 1 ? 'i64' : kind === 2 ? 'f32' : 'f64';
      var g = new WebAssembly.Global({ value: type, mutable: !!mut },
                                     kind === 1 ? BigInt(Math.trunc(val)) : val);
      var reg = globalThis.__whObj || (globalThis.__whObj = []);
      var id = reg.length; reg.push(g); return id;
    } catch (e) {
      console.error('[wasm-host] global_new failed:', e && e.message ? e.message : e);
      return -1;
    }
  },
  wasmhost_mem_bytelength: function (id) {
    var m = globalThis.__whObj && globalThis.__whObj[id];
    return m && m.buffer ? m.buffer.byteLength : 0;
  },
  wasmhost_mem_is_shared: function (id) {
    var m = globalThis.__whObj && globalThis.__whObj[id];
    return m && m.buffer && (typeof SharedArrayBuffer !== 'undefined') &&
           (m.buffer instanceof SharedArrayBuffer) ? 1 : 0;
  },
  wasmhost_obj_set_mirror: function (id, ptr, len) {
    var reg = globalThis.__whObjMirror || (globalThis.__whObjMirror = {});
    reg[id] = { ptr: ptr, len: len };
    var mem = globalThis.__whObj && globalThis.__whObj[id];
    if (mem && mem.buffer) {
      var hb = new Uint8Array(mem.buffer);
      HEAPU8.set(hb.subarray(0, len < hb.length ? len : hb.length), ptr);
    }
  },

  wasmhost_guest_mem_objid: function () {
    if (globalThis.__whGuestMemId !== undefined) return globalThis.__whGuestMemId;
    var mem = (typeof wasmMemory !== 'undefined' && wasmMemory) ? wasmMemory
            : (typeof Module !== 'undefined' && Module.wasmMemory) ? Module.wasmMemory
            : null;
    if (!mem || !mem.buffer) { globalThis.__whGuestMemId = -1; return -1; }
    var reg = globalThis.__whObj || (globalThis.__whObj = []);
    var id = reg.length; reg.push(mem);
    globalThis.__whGuestMemId = id;
    return id;
  },
  wasmhost_jit_table: function () {
    if (globalThis.__whJitTableId !== undefined) return globalThis.__whJitTableId;
    try {
      var t = new WebAssembly.Table({ element: 'anyfunc', initial: 4096 });
      var reg = globalThis.__whObj || (globalThis.__whObj = []);
      var id = reg.length; reg.push(t);
      globalThis.__whJitTableId = id;
      return id;
    } catch (e) {
      console.error('[wasm-host] jit_table failed:', e && e.message ? e.message : e);
      globalThis.__whJitTableId = -1; return -1;
    }
  },
  wasmhost_jit_table_set: function (h, idx) {
    var tid = globalThis.__whJitTableId;
    if (tid === undefined || tid < 0) return -1;
    var t = globalThis.__whObj[tid];
    var r = globalThis.__whReg && globalThis.__whReg[h];
    if (!t || !r || !r.fns) return -1;
    var fn = null;
    for (var i = 0; i < r.exps.length; i++) {
      if (r.exps[i].name === 'm') { fn = r.fns[i]; break; }
    }
    if (!fn) fn = r.fns[0];
    if (typeof fn !== 'function') return -1;
    try { t.set(idx, fn); return 0; } catch (e) { return -1; }
  },

  wasmhost_guest_mem_shared: function () {
    var mem = (typeof wasmMemory !== 'undefined' && wasmMemory) ? wasmMemory
            : (typeof Module !== 'undefined' && Module.wasmMemory) ? Module.wasmMemory
            : null;
    return (mem && mem.buffer && typeof SharedArrayBuffer !== 'undefined' &&
            (mem.buffer instanceof SharedArrayBuffer)) ? 1 : 0;
  },
});
