
ROOT        := $(CURDIR)
FIREFOX_URL := https://github.com/Web-Browsers/firefox.git
FIREFOX_REF := 2e1e835a5da5907e5ceef19aade58a7493f1e34d

EMSDK          ?= $(ROOT)/emsdk
EMSDK_VERSION  ?= 6.0.1
EMSDK_STAMP    := $(EMSDK)/.wisp-patched
WISP_PATCH_SRC := chameleon.js/patch-emsdk-wasmfs.mjs chameleon.js/emsdk-patches/wisp_socket.h

EM_CONFIG           ?= $(ROOT)/em_config
MOZCONFIG           ?= $(ROOT)/mozconfig.full.emscripten
MOZBUILD_STATE_PATH ?= $(HOME)/.mozbuild
RELEASE             ?=
LTO                 ?=
export EM_CONFIG MOZCONFIG MOZBUILD_STATE_PATH EMSDK
export CHAMELEON_RELEASE := $(RELEASE)
export CHAMELEON_LTO := $(LTO)
export MOZ_BUILD_DATE := $(shell date +%Y%m%d%H%M%S)

OBJDIR := $(ROOT)/obj-full-emscripten$(if $(RELEASE),-release)
LIBXUL := $(OBJDIR)/dist/bin/libxul.so

CONFIGURE_INPUTS := $(MOZCONFIG) $(EM_CONFIG)

.PHONY: all release firefox vendor configure build web run clean distclean \
        libxul embed-demo chrome-demo chrome-assets emsdk

all: libxul

emsdk: $(EMSDK_STAMP)
$(EMSDK_STAMP): $(WISP_PATCH_SRC)
	@if [ ! -x "$(EMSDK)/emsdk" ]; then \
	  echo ">> cloning emsdk -> $(EMSDK)"; \
	  git clone https://github.com/emscripten-core/emsdk.git "$(EMSDK)"; \
	fi
	cd "$(EMSDK)" && ./emsdk install $(EMSDK_VERSION) && ./emsdk activate $(EMSDK_VERSION)
	node chameleon.js/patch-emsdk-wasmfs.mjs
	@touch "$@"

release:
	$(MAKE) all RELEASE=1

firefox: firefox/.git
firefox/.git:
	git init -q firefox
	git -C firefox remote add origin $(FIREFOX_URL) 2>/dev/null || true
	git -C firefox fetch --depth 1 origin $(FIREFOX_REF)
	git -C firefox checkout -q --detach FETCH_HEAD
	@echo ">> firefox at $$(git -C firefox rev-parse --short HEAD)"

vendor: firefox
	python3 vendor-std-deps.py

build: firefox vendor $(EMSDK_STAMP)
	@if [ -f "$(OBJDIR)/config.status" ]; then \
	  changed=$$(find $(CONFIGURE_INPUTS) -newer "$(OBJDIR)/config.status" 2>/dev/null); \
	  if [ -n "$$changed" ]; then \
	    echo ">> config input changed, mach will reconfigure:"; echo "$$changed"; \
	  else \
	    touch "$(OBJDIR)/config.status"; \
	  fi; \
	fi
	cd firefox && ./mach build || true
	bash chameleon.js/relink-engine-r.sh
	cd firefox && ./mach build

configure: firefox vendor $(EMSDK_STAMP)
	cd firefox && ./mach configure

web: libxul

run: embed-demo

libxul: $(EMSDK_STAMP)
	@test -e "$(LIBXUL)" || $(MAKE) build
	pnpm install
	pnpm --filter chameleon.js run build

CHROME_OBJDIR   := $(or $(CHAMELEON_OBJDIR),$(OBJDIR))
CHROME_GRE_SRC  := $(CHROME_OBJDIR)/dist/bin
CHROME_FONT_SRC := $(ROOT)/firefox/toolkit/components/pdfjs/content/web/standard_fonts
CHROME_PUBLIC   := demo/chrome/public
CHROME_ARCHIVE  := $(CHROME_PUBLIC)/chrome-assets.tar.zst
CHROME_MANIFEST := $(CHROME_PUBLIC)/chrome-assets.json

CHROME_EXCLUDES := \
  '*.so' \
  '*.wasm' \
  '*.a' \
  '*.data' \
  '*.dbg' \
  '*.symbols' \
  '/firefox' \
  '/firefox-bin' \
  '/pingsender' \
  '/nsinstall' \
  '/nsinstall_real'

ifeq ($(CHROME_FULL),)
CHROME_EXCLUDES += \
  '/chrome/pdfjs/content/web' \
  '/chrome/pdfjs/content/build' \
  '/hyphenation' \
  '/dictionaries'
endif

chrome-assets:
	@if [ ! -d "$(CHROME_GRE_SRC)" ]; then \
	  echo "chrome-assets: missing $(CHROME_GRE_SRC); build the engine first (make build)" >&2; exit 1; fi
	@if [ ! -d "$(CHROME_FONT_SRC)" ]; then \
	  echo "chrome-assets: missing $(CHROME_FONT_SRC); the firefox/ source checkout is required for bundled fonts" >&2; exit 1; fi
	@if [ -f "$(CHROME_ARCHIVE)" ] && [ -f "$(CHROME_MANIFEST)" ] && \
	  [ -z "$$(find "$(CHROME_GRE_SRC)" "$(CHROME_FONT_SRC)" -newer "$(CHROME_ARCHIVE)" -print -quit)" ] && \
	  [ -z "$$(find "$(CHROME_GRE_SRC)" "$(CHROME_FONT_SRC)" -newer "$(CHROME_MANIFEST)" -print -quit)" ]; then \
	  echo ">> $(CHROME_ARCHIVE) up to date"; exit 0; \
	fi; \
	set -e; \
	stage=$$(mktemp -d); tarfile=$$(mktemp); \
	trap 'rm -rf "$$stage" "$$tarfile" "$(CHROME_ARCHIVE).tmp"' EXIT; \
	rsync -aL $(patsubst %,--exclude=%,$(CHROME_EXCLUDES)) "$(CHROME_GRE_SRC)/" "$$stage/"; \
	for dest in fonts browser/fonts; do \
	  mkdir -p "$$stage/$$dest"; \
	  cp "$(CHROME_FONT_SRC)"/*.ttf "$$stage/$$dest/"; \
	done; \
	tar -cf "$$tarfile" -C "$$stage" .; \
	size=$$(stat -c%s "$$tarfile"); \
	mkdir -p "$(CHROME_PUBLIC)"; \
	zstd -q -f -19 "$$tarfile" -o "$(CHROME_ARCHIVE).tmp"; \
	chmod 644 "$(CHROME_ARCHIVE).tmp"; \
	printf '{"uncompressedSize":%s}\n' "$$size" > "$(CHROME_MANIFEST)"; \
	mv "$(CHROME_ARCHIVE).tmp" "$(CHROME_ARCHIVE)"; \
	echo ">> wrote $(CHROME_ARCHIVE) ($$size bytes uncompressed)"

embed-demo: libxul
	pnpm --filter embed-demo dev
chrome-demo: libxul chrome-assets
	pnpm --filter chrome-demo dev

clean:
	rm -f  chameleon.js/wasm/chameleon.js chameleon.js/wasm/chameleon.wasm chameleon.js/wasm/chameleon.data \
	       chameleon.js/wasm/chameleon.worker.js chameleon.js/wasm/chameleon.debug.wasm \
	       chameleon.js/wasm/chameleon.wasm.zst chameleon.js/wasm/chameleon.data.zst \
	       chameleon.js/wasm/chameleon-assets.json \
	       chameleon.js/build/*.stripped.so chameleon.js/build/*.o chameleon.js/build/link.err
	rm -rf chameleon.js/build/gre-stage chameleon.js/dist

distclean: clean
	rm -rf obj-full-emscripten obj-full-emscripten-release firefox
