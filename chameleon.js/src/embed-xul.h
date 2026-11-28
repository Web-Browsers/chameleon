#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <string>
#include <unordered_map>
#include <unistd.h>
#include <sys/stat.h>
#include <pthread.h>
#include <emscripten.h>
#include <emscripten/wasmfs.h>

extern "C" backend_t wasmfs_create_provider_backend(int mountId);

#include "nsXPCOM.h"
#include "nsCOMPtr.h"
#include "nsIFile.h"
#include "nsIServiceManager.h"
#include "nsICategoryManager.h"
#include "nsIComponentRegistrar.h"
#include "nsComponentManagerUtils.h"
#include "nsCategoryManagerUtils.h"
#include "nsIDirectoryService.h"
#include "nsAppDirectoryServiceDefs.h"
#include "nsArrayEnumerator.h"
#include "nsCOMArray.h"
#include "nsISimpleEnumerator.h"
#include "nsIObserverService.h"
#include "nsIObserver.h"
#include "nsIClassInfo.h"
#include "nsIProperties.h"
#include "nsDirectoryServiceDefs.h"
#include "nsDirectoryServiceUtils.h"
#include "nsStringFwd.h"
#include "nsString.h"
#include "mozilla/Preferences.h"
#include "mozilla/AutoSQLiteLifetime.h"
#include "mozilla/XREAppData.h"

extern const mozilla::XREAppData* gAppData;

#include "nsIAppShellService.h"
#include "nsIWindowlessBrowser.h"
#include "nsIAppWindow.h"
#include "nsIWebBrowserChrome.h"
#include "nsIBaseWindow.h"
#include "nsBaseAppShell.h"
#include "nsWidgetsCID.h"
#include "nsIFactory.h"
#include "mozilla/StartupTimeline.h"
#include "mozilla/TimeStamp.h"
#include "nsDocShell.h"
#include "nsDocShellLoadState.h"
#include "nsIDocShellTreeItem.h"
#include "nsPIDOMWindow.h"
#include "nsIGlobalObject.h"
#include "nsILoadContext.h"
#include "mozilla/dom/ScriptSettings.h"
#include "js/CompilationAndEvaluation.h"
#include "js/CompileOptions.h"
#include "js/SourceText.h"
#include "mozilla/Utf8.h"
#include "jsapi.h"
#include "nsIDocShell.h"
#include "mozilla/dom/BrowsingContext.h"
#include "nsIWebNavigation.h"
#include "nsNetUtil.h"
#include "nsContentUtils.h"
#include "mozilla/NullPrincipal.h"
#include "mozilla/ErrorResult.h"
#include "mozilla/dom/Document.h"
#include "mozilla/dom/Element.h"
#include "imgITools.h"
#include "imgIRequest.h"
#include "imgIContainer.h"
#include "nsIImageLoadingContent.h"
#include "mozilla/dom/NodeList.h"
#include "mozilla/dom/HTMLCanvasElement.h"
#include "mozilla/dom/ShadowRoot.h"
#include "nsGkAtoms.h"
#include "nsIPrincipal.h"
#include "mozilla/StyleSheet.h"
#include "mozilla/ServoCSSRuleList.h"
#include "mozilla/css/Rule.h"
#include "gfxUtils.h"
#include "mozilla/gfx/2D.h"
#include "mozilla/Base64.h"
#include "nsIURI.h"
#include "nsNameSpaceManager.h"
#include "nsGenericHTMLElement.h"
#include "mozilla/dom/LoadURIOptionsBinding.h"
#include "mozilla/PresShell.h"
#include "nsIFrame.h"
#include "nsPresContext.h"
#include "nsThreadUtils.h"
#include "mozilla/SpinEventLoopUntil.h"
#include "nsServiceManagerUtils.h"
#include "nsIClipboard.h"
#include "nsITransferable.h"
#include "nsISupportsPrimitives.h"
#include "gfxContext.h"
#include "nsRect.h"
#include "nsIWebProgress.h"
#include "nsIWebProgressListener.h"
#include "nsIRequest.h"
#include "nsIChannel.h"
#include "nsIHttpProtocolHandler.h"
#include "nsWeakReference.h"
#include "nsIWidget.h"
#include "nsIFocusManager.h"
#include "nsFocusManager.h"
#include "mozIDOMWindow.h"
#include "nsIInterfaceRequestorUtils.h"
#include "mozilla/MouseEvents.h"
#include "mozilla/TextEvents.h"
#include "mozilla/BasicEvents.h"
#include "mozilla/dom/WindowBinding.h"
#include "mozilla/dom/FunctionBinding.h"
#include "mozilla/ScrollContainerFrame.h"
#include "mozilla/ServoStyleConsts.h"
#include "nsLayoutUtils.h"
#include "nsXULPopupManager.h"
#include "nsMenuPopupFrame.h"
#include "mozilla/widget/ScreenManager.h"
#include "mozilla/widget/Screen.h"
#include "Units.h"

struct XulCmd {
  volatile int32_t state;
  int32_t width;
  int32_t height;
  uint8_t* result;
  int32_t resultLen;
  char url[8192];
  int32_t op;
  int32_t evType;
  int32_t ex;
  int32_t ey;
  int32_t button;
  int32_t buttons;
  int32_t clickCount;
  int32_t modifiers;
  int32_t keyCode;
  int32_t charCode;
  int32_t deltaX;
  int32_t deltaY;
  char keyValue[64];
  int32_t cursor;
};

extern XulCmd* g_cmd;
extern nsCOMPtr<nsIDocShell> g_docShell;
extern bool g_gpu;
extern bool g_mirror;

extern "C" int xul_init(const char* greDir);

bool xul_load(const char* url, int width, int height);
void EnsureSize(int width, int height);
bool RunChromeScript(const nsACString& aScript, char** aOutResult = nullptr);

uint8_t* xul_paint(int width, int height);
void gpu_ensure_active(int width, int height);
uint8_t* paint_popup_overlay(int width, int height);
void PumpEvents();

void do_mouse(int evType, int x, int y, int button, int clickCount,
              int buttons, int modifiers);
void do_wheel(int x, int y, double dx, double dy, int modifiers);
void do_key(int evType, const char* keyUtf8, int keyCode, int charCode,
            int modifiers);
bool set_clipboard_text(const char* utf8);

char* mirror_collect_images();
char* mirror_collect_css();
char* mirror_collect_canvases();
void mirror_clear_caches();
