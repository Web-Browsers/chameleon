#!/usr/bin/env bash
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
OBJ="$ROOT/obj-full-emscripten"
[ "${CHAMELEON_RELEASE:-}" = "1" ] && OBJ="$ROOT/obj-full-emscripten-release"
SRC="$OBJ/dist/bin"
DST="$HERE/build/gre-stage"

rm -rf "$DST"; mkdir -p "$DST"
pruned=$(find "$SRC" -xtype l -print -delete 2>/dev/null || true)
[ -n "$pruned" ] && echo "stage-gre-min: pruned dangling symlink(s) from dist/bin" >&2

rsync -aL \
  --exclude='*.so' --exclude='*.wasm' --exclude='*.a' --exclude='*.data' \
  --exclude='*.dbg' --exclude='*.symbols' \
  --exclude='firefox' --exclude='firefox-bin' --exclude='pingsender' \
  --exclude='nsinstall' --exclude='nsinstall_real' \
  --exclude='browser' \
  --exclude='hyphenation' \
  --exclude='dictionaries' \
  --exclude='gmp-clearkey' --exclude='gmp-fake' --exclude='gmp-fakeopenh264' \
  --exclude='/chrome/pdfjs' --exclude='/chrome/pdfjs.manifest' \
  --exclude='/chrome/remote' --exclude='/chrome/remote.manifest' \
  --exclude='/chrome/pippki' --exclude='/chrome/pippki.manifest' \
  --exclude='/chrome/toolkit/content/global/ml' \
  --exclude='/chrome/toolkit/content/global/translations' \
  --exclude='/chrome/toolkit/content/global/vendor' \
  --exclude='/chrome/toolkit/content/global/certviewer' \
  --exclude='/chrome/toolkit/content/global/license.html' \
  --exclude='/chrome/toolkit/content/global/aboutwebrtc' \
  --exclude='/chrome/toolkit/content/global/aboutLogging' \
  --exclude='/chrome/toolkit/content/global/megalist' \
  --exclude='/chrome/toolkit/content/global/usercharacteristics' \
  --exclude='/chrome/toolkit/content/global/aboutMemory.js' \
  --exclude='/chrome/toolkit/content/global/aboutTelemetry.js' \
  --exclude='/chrome/toolkit/content/global/aboutSupport.js' \
  --exclude='/chrome/toolkit/content/global/aboutProcesses.js' \
  --exclude='/ScalarArtifactDefinitions.json' \
  --exclude='/EventArtifactDefinitions.json' \
  --exclude='/chrome/toolkit/res/nimbus' \
  --exclude='/chrome/toolkit/res/normandy' \
  --exclude='/chrome/toolkit/res/messaging-system' \
  --exclude='/chrome/toolkit/res/autofill' \
  --exclude='/moz-src/toolkit/components/ipprotection' \
  --exclude='/moz-src/toolkit/components/doh' \
  --exclude='/moz-src/toolkit/components/search' \
  --exclude='/moz-src/toolkit/components/reader' \
  "$SRC/" "$DST/"

if [ -e "$DST/chrome.manifest" ]; then
  sed -i -E '/^manifest chrome\/(pdfjs|remote|pippki)\.manifest$/d' "$DST/chrome.manifest"
fi

if [ -d "$DST/modules" ]; then
  rm -rf "$DST/modules/addons" "$DST/modules/services-sync" \
         "$DST/modules/services-common" "$DST/modules/services-settings" \
         "$DST/modules/shared" "$DST/modules/translations"
  find "$DST/modules" -maxdepth 1 -type f \( \
    -name 'Extension*' -o -name 'AddonManager.sys.mjs' -o -name 'Schemas.sys.mjs' \
    -o -name 'FxAccounts*' -o -name 'Download*' -o -name 'Telemetry*' \) -delete
fi

FONTSRC="$ROOT/firefox/toolkit/components/pdfjs/content/web/standard_fonts"
mkdir -p "$DST/fonts"
cp "$FONTSRC"/*.ttf "$DST/fonts/" 2>/dev/null || true
if [ -z "$(ls -A "$DST/fonts" 2>/dev/null)" ]; then
  echo "!! no .ttf at $FONTSRC -- headless build would crash 'No font files found'" >&2
  exit 1
fi

echo "staged minimal GRE -> $DST ($(du -sh "$DST" | cut -f1)); greprefs.js: $([ -e "$DST/greprefs.js" ] && echo yes || echo NO)"
