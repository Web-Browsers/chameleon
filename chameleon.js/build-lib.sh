#!/usr/bin/env bash
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
PKG="$HERE"
ROOT="$(cd "$PKG/.." && pwd)"
SRC="$HERE/src"
LIB="$HERE/lib"
BUILD="$HERE/build"
mkdir -p "$BUILD"
OBJ="$ROOT/obj-full-emscripten"
[ "${CHAMELEON_RELEASE:-}" = "1" ] && OBJ="$ROOT/obj-full-emscripten-release"
INC="$OBJ/dist/include"
DISTBIN="$OBJ/dist/bin"
OUT="$PKG/wasm/chameleon.js"
export EM_CONFIG="$ROOT/em_config"
if [ -z "${EMSDK:-}" ] && [ -d "$ROOT/emsdk/upstream/emscripten" ]; then
  export EMSDK="$ROOT/emsdk"
fi
EMXX="${EMSDK:+$EMSDK/upstream/emscripten/}em++"
mkdir -p "$PKG/wasm"

if [ "${CHAMELEON_RELEASE:-}" = "1" ]; then EMBED_OPT=(-O3); LINK_OPT=-O0; else EMBED_OPT=(-O0 -g0); LINK_OPT=-O0; fi
[ "${NO_WASM_OPT:-}" = "1" ] && LINK_OPT=-O0

echo ">> staging engine libs from $DISTBIN"
for lib in libxul libnss3 libgkcodecs; do
  [ -e "$DISTBIN/$lib.so" ] || { echo "!! missing $DISTBIN/$lib.so -- run 'make build' first"; exit 1; }
  cp "$DISTBIN/$lib.so" "$BUILD/$lib.stripped.so"
done
ln -sf libxul.stripped.so "$BUILD/libxul.o"

bash "$HERE/stage-gre-min.sh" || exit 1

CXXFLAGS=(
  -std=gnu++20 -fno-exceptions -fno-rtti -fno-sized-deallocation -fno-aligned-new
  -DMOZILLA_INTERNAL_API -DMOZ_HAS_MOZGLUE -DNDEBUG=1
  -isystem "$INC" -isystem "$INC/nspr" -isystem "$ROOT/firefox/nsprpub/pr/include"
  -pthread "${EMBED_OPT[@]}"
)
echo ">> compiling embedder (embed-*.cpp)"
EMBED_OBJS=()
for src in embed-xul embed-init embed-browser embed-paint embed-input embed-mirror; do
  "$EMXX" "${CXXFLAGS[@]}" -c "$SRC/$src.cpp" -o "$BUILD/$src.o" || exit 1
  EMBED_OBJS+=( "$BUILD/$src.o" )
done

LOOSE=()
for d in mfbt mozglue/misc mozglue/baseprofiler mozglue/build memory/build memory/mozalloc third_party/fmt; do
  for f in "$OBJ/$d"/*.o; do [ -e "$f" ] && LOOSE+=("$f"); done
done
EXTRA=( "$BUILD/libnss3.stripped.so" "$BUILD/libgkcodecs.stripped.so" )

EMSETTINGS=(
  "$LINK_OPT" --profiling-funcs
  --minify 0
  -sASSERTIONS=1 -sSTACK_OVERFLOW_CHECK=1 -sERROR_ON_UNDEFINED_SYMBOLS=0
  -sMALLOC=mimalloc
  -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=536870912 -sMAXIMUM_MEMORY=4294967296
  -sSTACK_SIZE=67108864 -sEXIT_RUNTIME=0
  -pthread -sPTHREAD_POOL_SIZE=20 -sPTHREAD_POOL_SIZE_STRICT=0
  -sMODULARIZE=1 -sEXPORT_NAME=createChameleon
  -sEXPORTED_FUNCTIONS=_main,_xul_init,_free,_malloc,_WasmXPTCStubDispatch,_xul_cmd_ptr,_wisp_wakeword,_wisp_deliver,_wisp_set_connected,_wisp_set_eof,_wisp_set_error,_wasmfs_create_provider_backend,_provider_record_entry,_wasmhost_invoke_import,_wjhelp,_wasmjit_invoke,_WJTraceRoots,_InterpTraceRoots,_b_help,_hostimg_renderer_tid,_gecko_coarse_now_ptr
  -sEXPORTED_RUNTIME_METHODS=ccall,cwrap,FS,addFunction,removeFunction,ENV,addRunDependency,removeRunDependency,HEAPU8,HEAP32,HEAPF32,UTF8ToString
  -sWASMFS=1 -sALLOW_TABLE_GROWTH=1 -sWASM_BIGINT=1
  --js-library "$LIB/wisp-net.js"
  --js-library "$LIB/provider-fs.js"
  --js-library "$LIB/wasm-host-bridge.js"
  --js-library "$LIB/audio-out.js"
  --js-library "$LIB/gl-present.js"
  --js-library "$LIB/coarse-clock.js"
  --js-library "$LIB/webcodecs-bridge.js"
  --js-library "$LIB/hostimg-bridge.js"
  -sPROXY_TO_PTHREAD=1
  -sMAX_WEBGL_VERSION=2 -sMIN_WEBGL_VERSION=1 -sFULL_ES3
  -sOFFSCREEN_FRAMEBUFFER=1 -sGL_SUPPORT_EXPLICIT_SWAP_CONTROL=1 -sGL_ENABLE_GET_PROC_ADDRESS=1
  -sOFFSCREENCANVAS_SUPPORT=1 -sOFFSCREENCANVASES_TO_PTHREAD=
  -sENVIRONMENT=web,worker
  --preload-file "$BUILD/gre-stage@/gre-baked"
)
if [ "${DEBUG:-0}" = "1" ]; then
  EMSETTINGS+=( -g -gseparate-dwarf="$PKG/wasm/chameleon.debug.wasm" )
else
  EMSETTINGS+=( -Wl,--strip-debug )
fi

ulimit -s unlimited 2>/dev/null || ulimit -s 524288 2>/dev/null || true
echo ">> linking embed-xul + libxul + glue -> $OUT (slow)"
"$EMXX" "${EMBED_OBJS[@]}" "$BUILD/libxul.o" "${LOOSE[@]}" "${EXTRA[@]}" \
  "${EMSETTINGS[@]}" -o "$OUT" 2> "$BUILD/link.err"
rc=$?
echo ">> link rc=$rc"
ls -la "$PKG"/wasm/chameleon.js "$PKG"/wasm/chameleon.wasm "$PKG"/wasm/chameleon.data "$PKG"/wasm/chameleon.worker.js 2>/dev/null | awk '{print $5,$9}'
[ "$rc" = 0 ] || { echo "=== link.err tail ==="; tail -25 "$BUILD/link.err"; exit "$rc"; }

if [ "${CHAMELEON_RELEASE:-}" = "1" ] && [ "${NO_WASM_OPT:-}" != "1" ]; then
  WASMOPT="${EMSDK:+$EMSDK/upstream/bin/}wasm-opt"
  WASMOPT_FLAGS="${CHAMELEON_WASMOPT_FLAGS:--all -O4 -O3}"
  echo ">> wasm-opt $WASMOPT_FLAGS  (release, on chameleon.wasm)"
  # shellcheck disable=SC2086 -- intentional word-splitting of the flag string
  "$WASMOPT" $WASMOPT_FLAGS "$PKG/wasm/chameleon.wasm" -o "$PKG/wasm/chameleon.wasm.opt" \
    && mv -f "$PKG/wasm/chameleon.wasm.opt" "$PKG/wasm/chameleon.wasm" \
    || { echo "!! wasm-opt failed"; rm -f "$PKG/wasm/chameleon.wasm.opt"; exit 1; }
fi

echo ">> patching chameleon.js (WebRender shader hoist for host WebGL)"
node "$HERE/patch-chameleon-shaderfix.mjs" "$OUT" || { echo "!! chameleon.js shader patch failed"; exit 1; }

command -v zstd >/dev/null || { echo "!! zstd not found -- install zstd"; exit 1; }
DATA_LVL="${CHAMELEON_DATA_ZSTD_LEVEL:-19}"
echo ">> zstd -$DATA_LVL chameleon.data (always)"
zstd -q -f "-$DATA_LVL" "$PKG/wasm/chameleon.data" -o "$PKG/wasm/chameleon.data.zst" || { echo "!! zstd chameleon.data failed"; exit 1; }
WASM_COMPRESSED=false
if [ "${CHAMELEON_RELEASE:-}" = "1" ]; then
  echo ">> zstd --ultra -22 chameleon.wasm (release)"
  zstd -q -f --ultra -22 "$PKG/wasm/chameleon.wasm" -o "$PKG/wasm/chameleon.wasm.zst" || { echo "!! zstd chameleon.wasm failed"; exit 1; }
  WASM_COMPRESSED=true
else
  rm -f "$PKG/wasm/chameleon.wasm.zst"
fi
printf '{"dataCompressed":true,"dataSize":%s,"wasmCompressed":%s,"wasmSize":%s}\n' \
  "$(stat -c%s "$PKG/wasm/chameleon.data")" "$WASM_COMPRESSED" "$(stat -c%s "$PKG/wasm/chameleon.wasm")" \
  > "$PKG/wasm/chameleon-assets.json"
echo ">> assets: chameleon.data.zst $(du -h "$PKG/wasm/chameleon.data.zst" | cut -f1)$([ "$WASM_COMPRESSED" = true ] && echo " + chameleon.wasm.zst $(du -h "$PKG/wasm/chameleon.wasm.zst" | cut -f1)")  (wasmCompressed=$WASM_COMPRESSED)"
exit "$rc"
