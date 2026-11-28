#include "embed-xul.h"
#include "js/Conversions.h"
#include "js/Exception.h"
#include "js/PropertyAndElement.h"

static nsCOMPtr<nsIWindowlessBrowser> g_wb;
static nsCOMPtr<nsIAppWindow> g_appWin;
nsCOMPtr<nsIDocShell> g_docShell;
static bool g_isChrome = false;
static const char* kBrowserChromeURL = "chrome://browser/content/browser.xhtml";
static int g_lastW = 0, g_lastH = 0;
class RenderLoadListener final : public nsIWebProgressListener,
                                 public nsSupportsWeakReference {
 public:
  NS_DECL_ISUPPORTS
  NS_DECL_NSIWEBPROGRESSLISTENER
 private:
  ~RenderLoadListener() = default;
};
NS_IMPL_ISUPPORTS(RenderLoadListener, nsIWebProgressListener,
                  nsISupportsWeakReference)
NS_IMETHODIMP RenderLoadListener::OnStateChange(nsIWebProgress*, nsIRequest* aReq,
                                                uint32_t aFlags,
                                                nsresult aStatus) {
  nsAutoCString name;
  if (aReq) aReq->GetName(name);
  uint32_t blockReason = 0;
  nsCOMPtr<nsIChannel> chan = do_QueryInterface(aReq);
  if (chan) {
    nsCOMPtr<nsILoadInfo> li = chan->LoadInfo();
    if (li) li->GetRequestBlockingReason(&blockReason);
  }
  const bool overallStop = (aFlags & nsIWebProgressListener::STATE_STOP) &&
                           (aFlags & nsIWebProgressListener::STATE_IS_NETWORK);
  if (overallStop || NS_FAILED(aStatus)) {
    printf("xul_render: load %s status=0x%08x blockReason=%u req=%.60s\n",
           NS_FAILED(aStatus) ? "FAILED" : "stop", (unsigned)aStatus, blockReason,
           name.get());
    fflush(stdout);
  }
  return NS_OK;
}
NS_IMETHODIMP RenderLoadListener::OnProgressChange(nsIWebProgress*, nsIRequest*,
                                                   int32_t, int32_t, int32_t,
                                                   int32_t) { return NS_OK; }
NS_IMETHODIMP RenderLoadListener::OnLocationChange(nsIWebProgress*, nsIRequest*,
                                                   nsIURI*, uint32_t) { return NS_OK; }
NS_IMETHODIMP RenderLoadListener::OnStatusChange(nsIWebProgress*, nsIRequest*,
                                                 nsresult, const char16_t*) { return NS_OK; }
NS_IMETHODIMP RenderLoadListener::OnSecurityChange(nsIWebProgress*, nsIRequest*,
                                                   uint32_t) { return NS_OK; }
NS_IMETHODIMP RenderLoadListener::OnContentBlockingEvent(nsIWebProgress*,
                                                         nsIRequest*, uint32_t) { return NS_OK; }

static void RefreshScreen(int width, int height) {
  using namespace mozilla;
  using namespace mozilla::widget;
  LayoutDeviceIntRect r(0, 0, width, height);
  nsTArray<RefPtr<Screen>> screens;
  screens.AppendElement(MakeRefPtr<Screen>(
      r, r, 24, 24, 0, DesktopToLayoutDeviceScale(), CSSToLayoutDeviceScale(),
      96.0f, Screen::IsPseudoDisplay::No, Screen::IsHDR::No));
  ScreenManager::Refresh(std::move(screens));
}

void EnsureSize(int width, int height) {
  using namespace mozilla;
  if (!g_docShell) return;
  bool needResize = (width != g_lastW || height != g_lastH);
  if (!needResize) {
    if (PresShell* ps = g_docShell->GetPresShell()) {
      if (nsPresContext* pc = ps->GetPresContext()) {
        int32_t app = pc->AppUnitsPerDevPixel();
        nsSize vis = pc->GetVisibleArea().Size();
        if (app <= 0 || vis.width / app != width || vis.height / app != height) {
          needResize = true;
        }
      }
    }
  }
  if (!needResize) return;
  g_lastW = width;
  g_lastH = height;
  nsCOMPtr<nsIBaseWindow> bw;
  if (g_appWin) bw = do_QueryInterface(g_appWin);
  if (!bw) bw = do_QueryInterface(g_docShell);
  if (bw) bw->SetPositionAndSize(0, 0, width, height, nsIBaseWindow::eRepaint);
  RefreshScreen(width, height);
}

static nsIDocShell* EnsureBrowser(int width, int height) {
  using namespace mozilla;
  if (g_docShell) {
    EnsureSize(width, height);
    return g_docShell;
  }
  nsCOMPtr<nsIAppShellService> appShell =
      do_GetService("@mozilla.org/appshell/appShellService;1");
  if (!appShell) {
    printf("EnsureBrowser: no appShellService\n");
    return nullptr;
  }
  g_isChrome = getenv("CHAMELEON_CHROME") != nullptr;

  if (g_isChrome) {
    nsCOMPtr<nsIURI> chromeURI;
    nsresult rv = NS_NewURI(getter_AddRefs(chromeURI),
                            nsDependentCString(kBrowserChromeURL));
    if (NS_FAILED(rv)) {
      printf("EnsureBrowser: bad chrome URI 0x%08x\n", (unsigned)rv);
      return nullptr;
    }
    rv = appShell->CreateTopLevelWindow(
        nullptr, chromeURI, nsIWebBrowserChrome::CHROME_ALL, width, height,
        getter_AddRefs(g_appWin));
    if (NS_FAILED(rv) || !g_appWin) {
      printf("EnsureBrowser: CreateTopLevelWindow failed 0x%08x\n", (unsigned)rv);
      return nullptr;
    }
    g_appWin->GetDocShell(getter_AddRefs(g_docShell));
    nsCOMPtr<nsIBaseWindow> baseWin = do_QueryInterface(g_appWin);
    if (baseWin) {
      baseWin->SetPositionAndSize(0, 0, width, height, nsIBaseWindow::eRepaint);
      baseWin->SetVisibility(true);
    }
    g_lastW = width;
    g_lastH = height;
    RefreshScreen(width, height);
    printf("EnsureBrowser: created top-level chrome window %dx%d\n", width, height);
    fflush(stdout);
    return g_docShell;
  }

  nsresult rv = appShell->CreateWindowlessBrowser(false, 0, getter_AddRefs(g_wb));
  if (NS_FAILED(rv) || !g_wb) {
    printf("EnsureBrowser: CreateWindowlessBrowser failed 0x%08x\n", (unsigned)rv);
    return nullptr;
  }
  g_wb->GetDocShell(getter_AddRefs(g_docShell));
  nsCOMPtr<nsIBaseWindow> baseWin = do_QueryInterface(g_docShell);
  if (baseWin) {
    baseWin->SetPositionAndSize(0, 0, width, height, nsIBaseWindow::eRepaint);
    baseWin->SetVisibility(true);
  }
  g_lastW = width;
  g_lastH = height;
  RefreshScreen(width, height);
  nsCOMPtr<nsIWebProgress> webProgress = do_QueryInterface(g_docShell);
  if (webProgress) {
    RenderLoadListener* listener = new RenderLoadListener();
    NS_ADDREF(listener);
    webProgress->AddProgressListener(listener,
                                     nsIWebProgress::NOTIFY_STATE_ALL |
                                         nsIWebProgress::NOTIFY_LOCATION);
  }
  printf("EnsureBrowser: created windowless browser %dx%d\n", width, height);
  fflush(stdout);
  return g_docShell;
}

bool RunChromeScript(const nsACString& aScript,
                            char** aOutResult) {
  if (aOutResult) *aOutResult = nullptr;
  nsCOMPtr<mozIDOMWindowProxy> winProxy = do_GetInterface(g_docShell);
  nsPIDOMWindowOuter* outer =
      winProxy ? nsPIDOMWindowOuter::From(winProxy) : nullptr;
  nsPIDOMWindowInner* inner = outer ? outer->GetCurrentInnerWindow() : nullptr;
  nsIGlobalObject* glob = inner ? inner->AsGlobal() : nullptr;
  JSObject* globalObj = glob ? glob->GetGlobalJSObject() : nullptr;
  if (!globalObj) {
    printf("RunChromeScript: no chrome global\n");
    fflush(stdout);
    return false;
  }
  mozilla::dom::AutoEntryScript aes(glob, "embed-chrome-eval");
  JSContext* cx = aes.cx();
  JS::Rooted<JSObject*> global(cx, globalObj);
  JSAutoRealm ar(cx, global);
  JS::CompileOptions options(cx);
  options.setFileAndLine("embed-chrome", 1);
  JS::SourceText<mozilla::Utf8Unit> srcBuf;
  if (!srcBuf.init(cx, aScript.BeginReading(), aScript.Length(),
                   JS::SourceOwnership::Borrowed)) {
    return false;
  }
  JS::Rooted<JS::Value> rval(cx);
  if (!JS::Evaluate(cx, options, srcBuf, &rval)) {
    nsAutoCString desc("EvalThrew: ");
    JS::Rooted<JS::Value> exn(cx);
    if (JS_GetPendingException(cx, &exn)) {
      JS_ClearPendingException(cx);
      JS::Rooted<JSString*> str(cx, JS::ToString(cx, exn));
      if (JS::UniqueChars msg = str ? JS_EncodeStringToUTF8(cx, str) : nullptr) {
        desc.Append(msg.get());
      } else {
        JS_ClearPendingException(cx);
        desc.AppendLiteral("<unstringifiable exception>");
      }
      if (exn.isObject()) {
        JS::Rooted<JSObject*> obj(cx, &exn.toObject());
        JS::Rooted<JS::Value> stackVal(cx);
        if (JS_GetProperty(cx, obj, "stack", &stackVal) &&
            stackVal.isString()) {
          JS::Rooted<JSString*> stackStr(cx, stackVal.toString());
          if (JS::UniqueChars stack = JS_EncodeStringToUTF8(cx, stackStr)) {
            desc.AppendLiteral("\n");
            desc.Append(stack.get());
          }
        }
        JS_ClearPendingException(cx);
      }
    } else {
      desc.AppendLiteral("<uncatchable / no pending exception>");
    }
    printf("RunChromeScript: %s\n", desc.get());
    fflush(stdout);
    if (aOutResult) *aOutResult = strdup(desc.get());
    return false;
  }
  if (aOutResult && !rval.isNullOrUndefined()) {
    JS::Rooted<JSString*> str(cx, JS::ToString(cx, rval));
    if (str) {
      JS::UniqueChars utf8 = JS_EncodeStringToUTF8(cx, str);
      if (utf8) *aOutResult = strdup(utf8.get());
    } else {
      JS_ClearPendingException(cx);
    }
  }
  return true;
}

class TabLoadObserver final : public nsIObserver {
 public:
  NS_DECL_ISUPPORTS
  bool mDone = false;
  NS_IMETHOD Observe(nsISupports*, const char*, const char16_t*) override {
    mDone = true;
    return NS_OK;
  }

 private:
  ~TabLoadObserver() = default;
};
NS_IMPL_ISUPPORTS(TabLoadObserver, nsIObserver)

static bool xul_chrome_load_content(const char* url, int width, int height) {
  using namespace mozilla;
  if (!g_appWin) {
    printf("xul_chrome_load_content: no chrome window\n");
    return false;
  }
  nsAutoCString safe(url);
  safe.ReplaceSubstring("\\", "\\\\");
  safe.ReplaceSubstring("\"", "\\\"");
  nsAutoCString js;
  js.AppendLiteral(
      "setTimeout(function(){try{"
      "var sp=Services.scriptSecurityManager.getSystemPrincipal();"
      "var t=gBrowser.addTab(\"");
  js.Append(safe);
  js.AppendLiteral(
      "\",{triggeringPrincipal:sp,forceNotRemote:true,inBackground:false});"
      "gBrowser.selectedTab=t;"
      "var L={QueryInterface:ChromeUtils.generateQI("
      "['nsIWebProgressListener','nsISupportsWeakReference']),"
      "onStateChange:function(wp,req,f,s){"
      "if(wp&&wp.isTopLevel&&(f&Ci.nsIWebProgressListener.STATE_STOP)&&"
      "(f&Ci.nsIWebProgressListener.STATE_IS_NETWORK)){"
      "try{gBrowser.removeProgressListener(L);}catch(e){}"
      "Services.obs.notifyObservers(null,'embed-tab-loaded','');}},"
      "onProgressChange:function(){},onLocationChange:function(){},"
      "onStatusChange:function(){},onSecurityChange:function(){},"
      "onContentBlockingEvent:function(){}};"
      "gBrowser.addProgressListener(L);"
      "void t.linkedBrowser.docShell;"
      "}catch(e){console.error(\"embed load error\",e);"
      "Services.obs.notifyObservers(null,'embed-tab-loaded','');}},0);");
  printf("xul_chrome_load_content: opening tab for %.80s\n", url);
  fflush(stdout);

  RefPtr<TabLoadObserver> obs = new TabLoadObserver();
  nsCOMPtr<nsIObserverService> os =
      do_GetService("@mozilla.org/observer-service;1");
  if (os) os->AddObserver(obs, "embed-tab-loaded", false);

  if (!RunChromeScript(js)) {
    if (os) os->RemoveObserver(obs, "embed-tab-loaded");
    return false;
  }

  TimeStamp deadline = TimeStamp::Now() + TimeDuration::FromSeconds(30);
  uint32_t spins = 0;
  SpinEventLoopUntil("xul_chrome_load"_ns, [&]() -> bool {
    ++spins;
    return obs->mDone || TimeStamp::Now() >= deadline;
  });
  if (os) os->RemoveObserver(obs, "embed-tab-loaded");
  printf("xul_chrome_load_content: %s after %u spins\n",
         obs->mDone ? "loaded" : "timed out", spins);
  fflush(stdout);
  return true;
}

bool xul_load(const char* url, int width, int height) {
  using namespace mozilla;
  using mozilla::dom::Document;
  printf("xul_load: %dx%d url=%.60s\n", width, height, url);
  fflush(stdout);

  nsIDocShell* ds = EnsureBrowser(width, height);
  if (!ds) return false;

  if (g_isChrome && strncmp(url, "chrome:", 7) != 0 &&
      strncmp(url, "about:", 6) != 0) {
    return xul_chrome_load_content(url, width, height);
  }

  nsCOMPtr<nsIURI> uri;
  if (NS_FAILED(NS_NewURI(getter_AddRefs(uri), nsDependentCString(url)))) {
    printf("xul_load: NS_NewURI failed\n");
    return false;
  }
  RefPtr<Document> oldDoc;
  if (PresShell* p0 = ds->GetPresShell()) oldDoc = p0->GetDocument();

  if (g_isChrome) {
    printf("xul_load: chrome window, waiting for browser.xhtml\n");
    fflush(stdout);
  } else {
    dom::LoadURIOptions opts;
    opts.mTriggeringPrincipal = nsContentUtils::GetSystemPrincipal();
    nsresult rv = g_wb->LoadURI(uri, opts);
    printf("xul_load: LoadURI rv=0x%08x\n", (unsigned)rv);
    fflush(stdout);
  }

  uint32_t spins = 0;
  SpinEventLoopUntil("xul_load"_ns, [&]() -> bool {
    PresShell* p = ds->GetPresShell();
    Document* d = p ? p->GetDocument() : nullptr;
    int st = d ? (int)d->GetReadyStateEnum() : -1;
    bool isNew = d && d != oldDoc;
    return (isNew && st >= (int)Document::READYSTATE_INTERACTIVE) ||
           (++spins > 500000);
  });
  printf("xul_load: spun %u, ready\n", spins);
  fflush(stdout);

  nsCOMPtr<nsIFocusManager> fm =
      do_GetService("@mozilla.org/focus-manager;1");
  nsCOMPtr<mozIDOMWindowProxy> win = do_GetInterface(ds);
  if (fm && win) {
    nsresult frv = fm->SetFocusedWindow(win);
    printf("xul_load: SetFocusedWindow rv=0x%08x\n", (unsigned)frv);
    fflush(stdout);
  }
  if (nsFocusManager* fmc = nsFocusManager::GetFocusManager()) {
    if (win) {
      fmc->WindowRaised(win, nsFocusManager::GenerateFocusActionId());
      printf("xul_load: WindowRaised (activated)\n");
      fflush(stdout);
    }
  }

  if (g_isChrome) {
    static bool s_actorsRegistered = false;
    if (!s_actorsRegistered) {
      s_actorsRegistered = true;
      RunChromeScript(
          "try{ChromeUtils.importESModule('moz-src:///browser/components/"
          "DesktopActorRegistry.sys.mjs').DesktopActorRegistry.init();}"
          "catch(e){console.error('DesktopActorRegistry.init: '+e);}"
          "try{ChromeUtils.importESModule('resource:///modules/"
          "AboutNewTabResourceMapping.sys.mjs').AboutNewTabResourceMapping.init();}"
          "catch(e){console.error('AboutNewTabResourceMapping.init: '+e);}"
          "try{ChromeUtils.importESModule('resource:///modules/"
          "ExtensionsUI.sys.mjs').ExtensionsUI.init();}"
          "catch(e){console.error('ExtensionsUI.init: '+e);}"
          "try{ChromeUtils.importESModule('moz-src:///browser/components/places/"
          "PlacesUIUtils.sys.mjs').PlacesUIUtils.unblockToolbars();}"
          "catch(e){console.error('unblockToolbars: '+e);}"
          "try{ChromeUtils.importESModule('resource:///modules/"
          "PageActions.sys.mjs').PageActions.init();}"
          "catch(e){console.error('PageActions.init: '+e);}"
          "try{var s=Cc['@mozilla.org/content/style-sheet-service;1']"
          ".getService(Ci.nsIStyleSheetService);"
          "var u=Services.io.newURI('data:text/css;charset=utf-8,'+encodeURIComponent("
          "'menupopup,panel,.menupopup-arrowscrollbox{border-radius:8px !important}'));"
          "if(!s.sheetRegistered(u,s.AGENT_SHEET))s.loadAndRegisterSheet(u,s.AGENT_SHEET);}"
          "catch(e){console.error('round css: '+e);}"_ns);
      printf("xul_load: registered desktop JSWindowActors + rounded-popup sheet\n");
      fflush(stdout);

      if (!getenv("CHAMELEON_NO_EXT_BG_STARTUP")) {
        RunChromeScript(
            "(function(){var fired=false;"
            "var go=function(tag){if(fired)return;fired=true;"
            "try{Services.obs.notifyObservers(null,'extensions-late-startup');}catch(e){}"
            "(async function(){try{var m=ChromeUtils.importESModule("
            "'resource://gre/modules/AddonManager.sys.mjs');"
            "var addons=await m.AddonManager.getAddonsByTypes(['extension']);"
            "for(var a of addons){if(a&&a.isActive&&!a.isSystem){"
            "try{await a.reload();console.error('ext-bg-startup: reloaded '+a.id);}"
            "catch(e){console.error('ext-bg-startup reload '+a.id+': '+e);}}}}"
            "catch(e){console.error('ext-bg-startup reload-all: '+e);}})();"
            "console.error('ext-bg-startup: fired+reload ('+tag+')');};"
            "try{var o={observe:function(){try{Services.obs.removeObserver(o,"
            "'browser-delayed-startup-finished');}catch(e){}"
            "setTimeout(function(){go('delayed-startup');},1500);}};"
            "Services.obs.addObserver(o,'browser-delayed-startup-finished');}catch(e){}"
            "setTimeout(function(){go('timeout');},10000);})();"_ns);
        fflush(stdout);
      }
    }
  }

  if (g_mirror) {
    mirror_clear_caches();
    if (PresShell* ps = ds->GetPresShell()) {
      ps->SetNeverPainting(true);
      printf("xul_load: mirror mode -> SetNeverPainting(true)\n");
      fflush(stdout);
    }
  }
  return true;
}
