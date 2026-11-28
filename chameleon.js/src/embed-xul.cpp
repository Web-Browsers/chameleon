#include "embed-xul.h"
#include <emscripten/threading.h>

namespace js {
namespace wasm {
void WasmJitDrainDeferred();
}
}
extern "C" int pthread_setname_np(pthread_t, const char*) { return 0; }

int g_gl_passthrough = 0;
extern "C" int gecko_gl_passthrough_enabled() { return g_gl_passthrough; }

int g_coarse_clock = 0;
extern "C" int gecko_coarse_clock_enabled() { return g_coarse_clock; }
__attribute__((aligned(8))) int64_t g_coarse_now_ns = 0;
extern "C" EMSCRIPTEN_KEEPALIVE int64_t* gecko_coarse_now_ptr() {
  return &g_coarse_now_ns;
}
extern "C" void gecko_coarse_clock_start();

extern "C" int chameleon_gl_passthrough_enabled() { return g_gl_passthrough; }
extern "C" int chameleon_coarse_clock_enabled() { return g_coarse_clock; }
extern "C" void chameleon_coarse_clock_start();
    chameleon_coarse_clock_start();
namespace mozilla {
nsresult GetCpuTimeSinceProcessStartInMs(uint64_t* aResult) {
  *aResult = 0;
  return NS_ERROR_NOT_IMPLEMENTED;
}
nsresult GetGpuTimeSinceProcessStartInMs(uint64_t* aResult) {
  *aResult = 0;
  return NS_ERROR_NOT_IMPLEMENTED;
}
nsresult GetCurrentProcessMemoryUsage(uint64_t* aResult) {
  *aResult = 0;
  return NS_ERROR_NOT_IMPLEMENTED;
}
}

XulCmd* g_cmd = nullptr;
extern "C" EMSCRIPTEN_KEEPALIVE void* xul_cmd_ptr() { return g_cmd; }
bool g_gpu = false;
bool g_mirror = false;
static char* g_evalResult = nullptr;
int main() {
  printf("embed-xul: main() on the app pthread (PROXY_TO_PTHREAD)\n");
  fflush(stdout);

  g_cmd = (XulCmd*)calloc(1, sizeof(XulCmd));

  g_gpu = getenv("CHAMELEON_GPU") != nullptr;
  g_mirror = getenv("CHAMELEON_MIRROR") != nullptr;
  extern int g_gl_passthrough;
  g_gl_passthrough = getenv("CHAMELEON_GL_PASSTHROUGH") != nullptr;
  printf("embed-xul: CHAMELEON_GL_PASSTHROUGH=%d\n", g_gl_passthrough);
  fflush(stdout);
  extern int g_coarse_clock;
  const char* coarseEnv = getenv("CHAMELEON_COARSE_CLOCK");
  g_coarse_clock = !(coarseEnv && strcmp(coarseEnv, "0") == 0);
  printf("embed-xul: CHAMELEON_COARSE_CLOCK=%d\n", g_coarse_clock);
  fflush(stdout);
  if (g_coarse_clock) {
    gecko_coarse_clock_start();
  }
  printf("embed-xul: CHAMELEON_GPU=%d (%s rendering)\n", (int)g_gpu,
         g_gpu ? "GPU/WebRender->canvas" : "software RenderDocument+blit");
  fflush(stdout);

  const char* gre = getenv("GRE_DIR");
  if (!gre || !*gre) {
    gre = "/gre-baked";
  }
  int rv = xul_init(gre);
  if (rv != 0) {
    printf("embed-xul: xul_init FAILED rv=0x%08x\n", (unsigned)rv);
    fflush(stdout);
    g_cmd->state = -2;
    return rv;
  }

  g_cmd->state = 10;
  printf("embed-xul: READY cmd=%p (state@0,w@4,h@8,result@12,len@16,url@20)\n",
         (void*)g_cmd);
  fflush(stdout);

  constexpr double kCmdPumpMs = 4.0;
  for (;;) {
    int32_t s = g_cmd->state;
    if (s != 1) {
      NS_ProcessPendingEvents(nullptr, 0);
      js::wasm::WasmJitDrainDeferred();
      emscripten_futex_wait((void*)&g_cmd->state, (uint32_t)s, kCmdPumpMs);
      continue;
    }
    {
      g_cmd->state = 2;
      if (g_cmd->result) {
        free(g_cmd->result);
        g_cmd->result = nullptr;
      }
      uint8_t* buf = nullptr;
      bool ok = true;
      switch (g_cmd->op) {
        case 0:
          ok = xul_load(g_cmd->url, g_cmd->width, g_cmd->height);
          break;
        case 1:
          do_mouse(g_cmd->evType, g_cmd->ex, g_cmd->ey, g_cmd->button,
                   g_cmd->clickCount, g_cmd->buttons, g_cmd->modifiers);
          PumpEvents();
          break;
        case 2:
          do_key(g_cmd->evType, g_cmd->keyValue, g_cmd->keyCode, g_cmd->charCode,
                 g_cmd->modifiers);
          PumpEvents();
          break;
        case 3:
          do_wheel(g_cmd->ex, g_cmd->ey, (double)g_cmd->deltaX,
                   (double)g_cmd->deltaY, g_cmd->modifiers);
          PumpEvents();
          break;
        case 4:
          break;
        case 5: {
          char* res = nullptr;
          ok = RunChromeScript(nsDependentCString(g_cmd->url), &res);
          g_evalResult = res;
          PumpEvents();
          break;
        }
        case 6:
          g_evalResult = mirror_collect_images();
          PumpEvents();
          break;
        case 7:
          g_evalResult = mirror_collect_css();
          PumpEvents();
          break;
        case 8:
          g_evalResult = mirror_collect_canvases();
          PumpEvents();
          break;
        case 9:
          ok = set_clipboard_text(g_cmd->url);
          break;
      }
      if (g_cmd->op >= 5 && g_cmd->op <= 8) {
        buf = (uint8_t*)g_evalResult;
        g_evalResult = nullptr;
        g_cmd->result = buf;
        g_cmd->resultLen = buf ? (uint32_t)strlen((char*)buf) : 0;
        g_cmd->state = ok ? 3 : -1;
      } else if (g_cmd->op == 9 || g_mirror) {
        g_cmd->result = nullptr;
        g_cmd->resultLen = 0;
        g_cmd->state = ok ? 3 : -1;
      } else {
        if (g_gpu) {
          if (ok) {
            gpu_ensure_active(g_cmd->width, g_cmd->height);
            buf = paint_popup_overlay(g_cmd->width, g_cmd->height);
          }
        } else if (ok) {
          buf = xul_paint(g_cmd->width, g_cmd->height);
        }
        g_cmd->result = buf;
        g_cmd->resultLen = buf ? g_cmd->width * g_cmd->height * 4 : 0;
        g_cmd->state = (g_gpu ? ok : (buf != nullptr)) ? 3 : -1;
      }
    }
  }
  return 0;
}
