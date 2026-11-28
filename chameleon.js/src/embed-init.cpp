#include "embed-xul.h"
#include "nsUserIdleService.h"
#include "mozilla/GenericFactory.h"
#include "mozilla/ModuleUtils.h"
class GreDirProvider final : public nsIDirectoryServiceProvider2 {
 public:
  NS_DECL_ISUPPORTS
  GreDirProvider(const char* aGreDir, const char* aAppDir)
      : mGreDir(aGreDir), mAppDir(aAppDir) {}
  NS_IMETHOD GetFile(const char* aProp, bool* aPersistent,
                     nsIFile** aResult) override {
    if (!strcmp(aProp, NS_GRE_DIR) || !strcmp(aProp, NS_GRE_BIN_DIR)) {
      *aPersistent = true;
      return NS_NewNativeLocalFile(mGreDir, aResult);
    }
    return NS_ERROR_FAILURE;
  }
  NS_IMETHOD GetFiles(const char* aProp, nsISimpleEnumerator** aResult) override {
    if (!strcmp(aProp, NS_APP_PREFS_DEFAULTS_DIR_LIST)) {
      nsCOMPtr<nsIFile> prefDir;
      nsresult rv = NS_NewNativeLocalFile(mAppDir, getter_AddRefs(prefDir));
      NS_ENSURE_SUCCESS(rv, rv);
      prefDir->AppendNative("defaults"_ns);
      prefDir->AppendNative("preferences"_ns);
      nsCOMArray<nsIFile> dirs;
      dirs.AppendObject(prefDir);
      rv = NS_NewArrayEnumerator(aResult, dirs, NS_GET_IID(nsIFile));
      NS_ENSURE_SUCCESS(rv, rv);
      return NS_SUCCESS_AGGREGATE_RESULT;
    }
    return NS_ERROR_FAILURE;
  }

 private:
  ~GreDirProvider() = default;
  nsCString mGreDir;
  nsCString mAppDir;
};
NS_IMPL_ISUPPORTS(GreDirProvider, nsIDirectoryServiceProvider,
                  nsIDirectoryServiceProvider2)

class EmbedAppShell final : public nsBaseAppShell {
 public:
  EmbedAppShell() = default;
  nsresult InitShell() { return Init(); }

 protected:
  ~EmbedAppShell() override = default;
  void ScheduleNativeEventCallback() override {}
  bool ProcessNextNativeEvent(bool) override { return false; }
};

class EmbedAppShellFactory final : public nsIFactory {
 public:
  NS_DECL_ISUPPORTS
  explicit EmbedAppShellFactory(nsIAppShell* aShell) : mShell(aShell) {}
  NS_IMETHOD CreateInstance(const nsIID& aIID, void** aResult) override {
    return mShell->QueryInterface(aIID, aResult);
  }

 private:
  ~EmbedAppShellFactory() = default;
  nsCOMPtr<nsIAppShell> mShell;
};
NS_IMPL_ISUPPORTS(EmbedAppShellFactory, nsIFactory)

class EmbedUserIdleService final : public nsUserIdleService {
 public:
  EmbedUserIdleService() = default;

 protected:
  ~EmbedUserIdleService() override = default;
};
NS_GENERIC_FACTORY_CONSTRUCTOR(EmbedUserIdleService)
#define EMBED_USERIDLE_CID                           \
  {                                                  \
    0x6f3a1c84, 0x9b2d, 0x4e57, {                    \
      0xa1, 0x0c, 0x3d, 0x82, 0x6b, 0x4f, 0x91, 0xe3 \
    }                                                \
  }

extern "C" void WasmRegisterWidgetComponents();

extern "C" EMSCRIPTEN_KEEPALIVE int xul_init(const char* greDir) {
  printf("xul_init: GRE dir = %s\n", greDir);
  fflush(stdout);

  if (getenv("CHAMELEON_OPFS_MOUNT") && !getenv("CHAMELEON_SKIP_OPFS")) {
    backend_t ob = wasmfs_create_opfs_backend();
    int orv = wasmfs_create_directory("/opfs", 0777, ob);
    printf("xul_init: mounted /opfs (native OPFS backend) rv=%d\n", orv);
    fflush(stdout);
  } else {
    printf("xul_init: OPFS mount skipped (CHAMELEON_SKIP_OPFS or no mount)\n");
    fflush(stdout);
  }

  if (getenv("CHAMELEON_GRE_PROVIDER")) {
    backend_t gb = wasmfs_create_provider_backend(            0);
    int grv = wasmfs_create_directory(greDir, 0555, gb);
    printf("xul_init: mounted %s (GRE provider backend) rv=%d\n", greDir, grv);
    fflush(stdout);
  }
  bool chrome = getenv("CHAMELEON_CHROME") != nullptr;
  if (chrome) setenv("MOZ_HEADLESS", "1", 1);

  setenv("MOZ_FORCE_DISABLE_E10S", "1", 1);

  printf("xul_init: DBG post-mounts chrome=%d, making binDir\n", chrome);
  fflush(stdout);
  nsAutoCString binPath(greDir);
  if (chrome) binPath.AppendLiteral("/browser");
  nsCOMPtr<nsIFile> binDir;
  nsresult rv = NS_NewNativeLocalFile(binPath, getter_AddRefs(binDir));
  printf("xul_init: DBG NS_NewNativeLocalFile rv=0x%08x\n", (unsigned)rv);
  fflush(stdout);
  if (NS_FAILED(rv)) {
    printf("xul_init: NS_NewNativeLocalFile FAILED rv=0x%08x\n", (unsigned)rv);
    fflush(stdout);
    return (int)rv;
  }

  printf("xul_init: calling NS_InitXPCOM (binDir=%s)...\n", binPath.get());
  fflush(stdout);
  nsCOMPtr<nsIServiceManager> servMan;
  nsCOMPtr<nsIDirectoryServiceProvider> provider;
  if (chrome) provider = new GreDirProvider(greDir, binPath.get());
  rv = NS_InitXPCOM(getter_AddRefs(servMan), binDir, provider);
  printf("xul_init: NS_InitXPCOM returned rv=0x%08x (%s)\n", (unsigned)rv,
         NS_SUCCEEDED(rv) ? "SUCCESS" : "FAIL");
  fflush(stdout);

  if (NS_SUCCEEDED(rv)) {
    WasmRegisterWidgetComponents();

    {
      nsCOMPtr<nsIComponentRegistrar> ireg;
      NS_GetComponentRegistrar(getter_AddRefs(ireg));
      bool idlePresent = false;
      if (ireg &&
          !(NS_SUCCEEDED(ireg->IsContractIDRegistered(
                "@mozilla.org/widget/useridleservice;1", &idlePresent)) &&
            idlePresent)) {
        static NS_DEFINE_CID(kIdleCID, EMBED_USERIDLE_CID);
        RefPtr<mozilla::GenericFactory> ifac =
            new mozilla::GenericFactory(EmbedUserIdleServiceConstructor);
        nsresult irv =
            ireg->RegisterFactory(kIdleCID, "UserIdleService",
                                  "@mozilla.org/widget/useridleservice;1", ifac);
        printf("xul_init: registered headless user-idle service rv=0x%08x\n",
               (unsigned)irv);
        fflush(stdout);
      }
    }

    static const char* const kAppVersion = "153.0a1";
    static const mozilla::StaticXREAppData kStaticAppData = {
        .vendor = "Mozilla",
        .name = "Firefox",
        .remotingName = "firefox",
        .version = kAppVersion,
        .buildID = "20990101000000",
        .ID = "{ec8030f7-c20a-464f-9b0e-13a3a9e97384}",
    };
    static mozilla::XREAppData sAppData(kStaticAppData);
    gAppData = &sAppData;
    printf("xul_init: set gAppData (appinfo version=%s)\n", kAppVersion);
    fflush(stdout);

    new mozilla::AutoSQLiteLifetime();
    printf("xul_init: AutoSQLiteLifetime initialized, getInitResult=%d\n",
           mozilla::AutoSQLiteLifetime::getInitResult());
    fflush(stdout);

    if (chrome) {
      nsCOMPtr<nsIComponentRegistrar> reg;
      NS_GetComponentRegistrar(getter_AddRefs(reg));
      if (reg) {
        RefPtr<EmbedAppShell> shell = new EmbedAppShell();
        nsresult srv = shell->InitShell();
        static NS_DEFINE_CID(kAppShellCID, NS_APPSHELL_CID);
        RefPtr<EmbedAppShellFactory> fac = new EmbedAppShellFactory(shell);
        nsresult rrv = reg->RegisterFactory(
            kAppShellCID, "EmbedAppShell",
            "@mozilla.org/widget/appshell/headless;1", fac);
        printf("xul_init: registered headless appshell init=0x%08x reg=0x%08x\n",
               (unsigned)srv, (unsigned)rrv);
        fflush(stdout);
      }

      mozilla::TimeStamp now = mozilla::TimeStamp::Now();
      mozilla::StartupTimeline::Record(
          mozilla::StartupTimeline::PROCESS_CREATION, now);
      mozilla::StartupTimeline::Record(mozilla::StartupTimeline::START, now);
      mozilla::StartupTimeline::Record(mozilla::StartupTimeline::MAIN, now);
      printf("xul_init: recorded startup timeline\n");
      fflush(stdout);

      mozilla::Preferences::SetBool("browser.tabs.remote.autostart", false);
      mozilla::Preferences::SetBool("fission.autostart", false);
      mozilla::Preferences::SetBool("browser.tabs.remote.force-enable", false);
      mozilla::Preferences::SetBool("extensions.webextensions.remote", false);
      mozilla::Preferences::SetBool("extensions.checkCompatibility.nightly", false);
      mozilla::Preferences::SetBool("xpinstall.signatures.required", false);
      mozilla::Preferences::SetBool("extensions.getAddons.cache.enabled", false);
      printf("xul_init: forced non-remote tabs + extensions (single process)\n");
      fflush(stdout);
    }

    mozilla::Preferences::SetBool("network.process.enabled", false);
    mozilla::Preferences::SetBool(
        "network.http.network_access_on_socket_process.enabled", false);
    printf("xul_init: disabled socket/network process (single process)\n");
    fflush(stdout);

    int styloThreads = 1;
    if (const char* st = getenv("CHAMELEON_STYLO_THREADS")) { int v = atoi(st); if (v != 0) styloThreads = v; }
    mozilla::Preferences::SetInt("layout.css.stylo-threads", styloThreads);
    printf("xul_init: set layout.css.stylo-threads=%d\n", styloThreads);

    mozilla::Preferences::SetBool("layout.css.shared-memory-ua-sheets.enabled", false);
    printf("xul_init: disabled shared-memory UA sheets (single-process)\n");

    mozilla::Preferences::SetBool("layout.testing.top-level-always-active", true);

    mozilla::Preferences::SetBool("media.block-autoplay-until-in-foreground", false);
    mozilla::Preferences::SetInt("media.autoplay.default", 0              );
    mozilla::Preferences::SetBool("media.suspend-background-video.enabled", false);
    printf("xul_init: enabled media autoplay (no foreground-delay/suspend)\n");

    if (const char* d = getenv("CHAMELEON_DARK")) {
      mozilla::Preferences::SetInt("ui.systemUsesDarkTheme", atoi(d) ? 1 : 0);
      printf("xul_init: ui.systemUsesDarkTheme=%d (from host prefers-color-scheme)\n",
             atoi(d) ? 1 : 0);
    }

    if (getenv("CHAMELEON_GPU")) {
      mozilla::Preferences::SetBool("gfx.webrender.all", true);
      mozilla::Preferences::SetBool("gfx.webrender.software", false);
      mozilla::Preferences::SetBool("layers.acceleration.force-enabled", true);
      mozilla::Preferences::SetBool("layers.gpu-process.enabled", false);
      mozilla::Preferences::SetBool("gfx.webrender.pbo-uploads", false);
      mozilla::Preferences::SetBool("gfx.webrender.panic-on-gl-error", false);
      if (getenv("CHAMELEON_APZ")) {
        mozilla::Preferences::SetBool("layers.async-pan-zoom.enabled", true);
        printf("xul_init: CHAMELEON_APZ -> async pan/zoom enabled\n");
      }
      printf("xul_init: CHAMELEON_GPU -> forced hardware WebRender prefs\n");
      fflush(stdout);
    } else {
      mozilla::Preferences::SetBool("gfx.webrender.software", true);
      printf("xul_init: no CHAMELEON_GPU -> forced software WebRender (SWGL)\n");
      fflush(stdout);
    }

    mozilla::Preferences::SetBool("general.smoothScroll", true);
    mozilla::Preferences::SetInt("ui.caretBlinkTime", 0);
    mozilla::Preferences::SetInt("dom.max_script_run_time", 0);
    mozilla::Preferences::SetInt("dom.max_ext_content_script_run_time", 0);
    if (getenv("CHAMELEON_CONTENT_CONSOLE")) {
      mozilla::Preferences::SetBool("devtools.console.stdout.content", true);
      printf("xul_init: devtools.console.stdout.content=true (diagnostic)\n");
      fflush(stdout);
    }
    mozilla::Preferences::SetBool(
        "security.data_uri.block_toplevel_data_uri_navigations", false);
    printf("xul_init: allowed top-level data: navigations\n");

    mozilla::Preferences::SetBool("network.dns.disableIPv6", true);
    printf("xul_init: disabled IPv6 (SOCKFS ws:// url can't encode IPv6 literals)\n");

    static const char* kDisableBool[] = {
        "browser.safebrowsing.malware.enabled",
        "browser.safebrowsing.phishing.enabled",
        "browser.safebrowsing.blockedURIs.enabled",
        "browser.safebrowsing.downloads.enabled",
        "privacy.trackingprotection.enabled",
        "privacy.trackingprotection.pbmode.enabled",
        "privacy.trackingprotection.annotate_channels",
        "privacy.trackingprotection.antifraud.annotate_channels",
        "privacy.trackingprotection.consentmanager.annotate_channels",
        "privacy.trackingprotection.emailtracking.enabled",
        "privacy.trackingprotection.cryptomining.enabled",
        "privacy.trackingprotection.fingerprinting.enabled",
        "network.predictor.enabled",
        "network.captive-portal-service.enabled",
    };
    for (auto* p : kDisableBool) mozilla::Preferences::SetBool(p, false);
    printf("xul_init: disabled safe-browsing / tracking-protection / predictor\n");

    if (!getenv("CHAMELEON_DISK_CACHE")) {
      mozilla::Preferences::SetBool("browser.cache.disk.enable", false);
      printf("xul_init: disabled HTTP disk cache (set CHAMELEON_DISK_CACHE=1 to persist)\n");
    }

    {
      nsCOMPtr<nsIHttpProtocolHandler> http =
          do_GetService("@mozilla.org/network/protocol;1?name=http");
      if (http) {
        nsAutoCString ua;
        http->GetUserAgent(ua);
        printf("xul_init: default UA = %s\n", ua.get());
        fflush(stdout);
      }
      mozilla::Preferences::SetCString(
          "general.useragent.override",
          "Mozilla/5.0 (X11; Linux x86_64; rv:153.0) Gecko/20100101 "
          "Firefox/153.0");
      printf("xul_init: set general.useragent.override (desktop Firefox 153)\n");
      fflush(stdout);
    }

    {
      const char* profPath = getenv("PROFILE_DIR");
      if (!profPath || !*profPath) profPath = "/profile";
      if (getenv("CHAMELEON_PROFILE_PROVIDER")) {
        backend_t pb = wasmfs_create_provider_backend(            1);
        int mrv = wasmfs_create_directory(profPath, 0777, pb);
        printf("xul_init: mounted persistent %s (provider backend) rv=%d\n", profPath, mrv);
        fflush(stdout);
      }
      nsCOMPtr<nsIFile> profDir;
      if (NS_SUCCEEDED(NS_NewNativeLocalFile(nsDependentCString(profPath),
                                             getter_AddRefs(profDir)))) {
        profDir->Create(nsIFile::DIRECTORY_TYPE, 0755);
        nsCOMPtr<nsIProperties> dirSvc =
            do_GetService("@mozilla.org/file/directory_service;1");
        if (dirSvc) {
          dirSvc->Set(NS_APP_USER_PROFILE_50_DIR, profDir);
          dirSvc->Set(NS_APP_USER_PROFILE_LOCAL_50_DIR, profDir);
          printf("xul_init: profile dir = %s\n", profPath);
        }
      }
    }

    nsCOMPtr<nsICategoryManager> catMan =
        do_GetService("@mozilla.org/categorymanager;1");
    if (catMan) {
      catMan->DeleteCategoryEntry("net-content-sniffers", "JSONView"_ns, false);
      printf("xul_init: removed JSONView content sniffer\n");
    }

    {
      nsCOMPtr<nsISupports> storageSvc =
          do_GetService("@mozilla.org/storage/service;1");
      printf("xul_init: storage service = %p\n", (void*)storageSvc.get());
      fflush(stdout);
    }

    if (getenv("CHAMELEON_CHROME")) {
      nsCOMPtr<nsIComponentRegistrar> reg;
      NS_GetComponentRegistrar(getter_AddRefs(reg));
      nsAutoCString manifestPath(greDir);
      manifestPath.AppendLiteral("/browser/chrome.manifest");
      nsCOMPtr<nsIFile> manifest;
      if (reg && NS_SUCCEEDED(NS_NewNativeLocalFile(manifestPath,
                                                    getter_AddRefs(manifest)))) {
        nsresult mrv = reg->AutoRegister(manifest);
        printf("xul_init: registered browser chrome.manifest %s rv=0x%08x\n",
               manifestPath.get(), (unsigned)mrv);
        fflush(stdout);
      } else {
        printf("xul_init: could NOT register browser chrome.manifest at %s\n",
               manifestPath.get());
        fflush(stdout);
      }
      NS_CreateServicesFromCategory("app-startup", nullptr, "app-startup",
                                    nullptr);
      printf("xul_init: ran app-startup category\n");
      fflush(stdout);
    }

    {
      nsCOMPtr<nsIObserverService> obs =
          do_GetService("@mozilla.org/observer-service;1");
      if (obs) {
        printf("xul_init: firing profile-do-change...\n");
        fflush(stdout);
        obs->NotifyObservers(nullptr, "profile-do-change", u"startup");
        printf("xul_init: profile-do-change done\n");
        fflush(stdout);
        printf("xul_init: firing profile-after-change...\n");
        fflush(stdout);
        obs->NotifyObservers(nullptr, "profile-after-change", u"startup");
        printf("xul_init: profile-after-change done\n");
        fflush(stdout);
      }
    }

    if (chrome) {
      nsCOMPtr<nsIObserver> em =
          do_GetService("@mozilla.org/addons/integration;1");
      if (em) {
        em->Observe(nullptr, "addons-startup", nullptr);
        printf("xul_init: started Add-on Manager (addons-startup)\n");
      } else {
        printf("xul_init: addon integration service unavailable\n");
      }
      fflush(stdout);
    }
    printf("xul_init: *** XPCOM INITIALIZED *** (runtime kept alive)\n");
    fflush(stdout);
  }
  return (int)rv;
}
