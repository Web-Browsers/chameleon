#!/usr/bin/env bash
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
OBJ="$ROOT/obj-full-emscripten"
[ "${CHAMELEON_RELEASE:-}" = "1" ] && OBJ="$ROOT/obj-full-emscripten-release"
DISTBIN="$OBJ/dist/bin"

relink() {
  local dir="$OBJ/$1" lib="$2" dropso="$3"
  local so="$DISTBIN/$lib.so"
  [ -d "$dir" ] || { echo "!! relink-engine-r: $dir missing -- run 'mach build' first"; return 1; }
  local bak=""
  [ -e "$so" ] && { bak="${so}.relink-bak"; mv -f "$so" "$bak"; }
  local cmd
  cmd=$(make -C "$dir" -n V=1 target 2>/dev/null \
        | grep -E "em(cc|\+\+) .* -o +\S*${lib}\.so" | head -1 | sed 's#^/usr/bin/sccache ##')
  [ -n "$bak" ] && mv -f "$bak" "$so"
  [ -n "$cmd" ] || { echo "!! relink-engine-r: could not derive link recipe for $lib"; return 1; }
  cmd=$(printf '%s' "$cmd" \
        | sed -e 's/ -shared / -r /' -e 's/-Wl,-z,[a-z]*//g' -e 's#-Wl,--version-script,[^ ]*##')
  if [ "$dropso" = 1 ]; then
    cmd=$(printf '%s' "$cmd" \
          | sed -E 's#[^ ]*/dist/bin/lib(nss3|gkcodecs|lgpllibs|freebl3|mozsqlite3|mozavcodec|mozavutil|smime3|ssl3|nssutil3)\.so##g')
  fi
  echo ">> relink-engine-r: relinking $lib.so as -r"
  ( cd "$dir" && { ulimit -s unlimited 2>/dev/null || true; }; eval "$cmd" ) \
    || { echo "!! relink-engine-r: $lib -r relink failed"; return 1; }
}

relink toolkit/library/build libxul 1 || exit 1
relink security             libnss3 0 || exit 1
relink config/external/gkcodecs libgkcodecs 0 || exit 1
echo ">> relink-engine-r: libxul/libnss3/libgkcodecs are now relocatable (-r) objects"
