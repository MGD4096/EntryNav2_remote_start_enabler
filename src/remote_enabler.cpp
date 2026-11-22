// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// libRemoteStart.so - a small native iDrive PluginApp for BMW EntryNav2 (EntryEVO) that un-greys the "remote engine
// start" item in the iDrive climate menu, so it can be clicked on a car where the setting is coded but the item stays
// greyed.
//
// Why it is needed: on EntryNav2 the heating / ventilation menu greys out "remote start" whenever the climate ECU
// (IHKA) reports a non-zero ClimateFunctionAvailability - which on an F-series it almost always does (it carries climate
// states, not just availability). The item is driven by:
//     CDevCarClimate::onACFrontAvailabilityAndStates(): for view policy 8 it does "movne r2,#1" (set policy 8 when the
//     availability word != 0); the menu disables the item while policy 8 is set.
// Changing that one byte 0x01 -> 0x00 (movne r2,#0) makes policy 8 never set, so the item is clickable. The click is
// then handled by the HMI on its own thread (a plugin calling toggleRemoteEngineStart() directly crashed the HMI).
// Every other policy is untouched. The change is written only into this process's private copy of the code in RAM
// (mprotect + store + i-cache flush); the file on disk is never touched and a restart undoes it. It is applied only
// when the bytes around the site match this HMI build exactly (verified byte for byte), so a different firmware is
// never patched. The remote start setting itself lives in IHKA and persists; this only lets you reach the menu item.
//
// Diagnostic read: the app also reads (read only) IHKA's remote start setting (1 off / 2 on / 0,3 none) to show on the
// status line, using the same const getter path the menu uses, every slot checked by name with dladdr.
//
// Built from one source for both head units; the un-grey is EntryNav2 only (on NBT Evo it reports "not supported").
#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <new>
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <dlfcn.h>
#ifndef __QNX__
#include <link.h>
#include <sys/mman.h>
#endif
#ifndef RTLD_DEFAULT
#define RTLD_DEFAULT ((void*)-2)
#endif
#include <pthread.h>
#ifdef __QNX__
#include <sys/slog.h>
#include <sys/slogcodes.h>
#endif
#include "enabler_ids.hpp"

#ifdef GAUGE_ENTRYNAV2
#define RSE_TARGET "EntryNav2"
#else
#define RSE_TARGET "NBT Evo"
#endif
#define RSE_VERSION "remote-start-enabler-1.0.0 " RSE_TARGET " (" __DATE__ " " __TIME__ ")"

// ---- minimal RHMI framework declarations (as in GaugeApp / CdsScan; all exported by both head units) ----------------
namespace bmw {
class IDispatcher;
class Bundle;
class Runnable;
class Parcel;
enum RHMIInterfaceVersion { RHMI_INTERFACE_VERSION_1 = 1 };

template <typename T> class BasicString {
public:
    BasicString(const T* s);
    BasicString(const BasicString& other);
    ~BasicString();
    const T* raw() const { return m_data; }
private:
    T* m_data;
};
class TextID {
public:
    explicit TextID(unsigned id);
private:
    unsigned m_id, m_type;
};
template <typename R, typename A1, typename A2, typename A3, typename A4> struct Delegate {
    void* object;
    R (*stub)(void* object, A1 a1);
};
typedef Delegate<bool, const Parcel&, void, void, void> ActionDelegate;
const size_t kPluginAppStorage = 0x200;
class PluginApp {
public:
    PluginApp(IDispatcher& dispatcher, BasicString<char> name, unsigned major, unsigned minor,
              RHMIInterfaceVersion rhmi, const Bundle& params, const Bundle& config);
    void post(Runnable* runnable, unsigned delayMs);
    void updateModel(unsigned modelId, const TextID& text);
    void addHandler(unsigned actionId, const ActionDelegate& handler);
    bool onInit();
    void onFinalize();
private:
    unsigned char m_storage[kPluginAppStorage];
};
} // namespace bmw

namespace {
using namespace rse::ids;

const unsigned kTickMs = 2000;               // status re-read period
const unsigned kFirstTickMs = 1500;          // first read after onInit (like the car's own delayed subscribe)
#ifndef RSE_DATA_DIR
#ifdef GAUGE_ENTRYNAV2
#define RSE_DATA_DIR "/var/local/data/RemoteStart"
#else
#define RSE_DATA_DIR "/var/opt/remotestart"
#endif
#endif
#ifndef RSE_PLUGIN_DIR
#ifdef GAUGE_ENTRYNAV2
#define RSE_PLUGIN_DIR "/opt/hmi/data/ro/Plugins/RemoteStart"
#else
#define RSE_PLUGIN_DIR "/opt/hmi/ID5/data/ro/Plugins/RemoteStart"
#endif
#endif
const char* const kDataDir = RSE_DATA_DIR;
const char* const kDisableA = RSE_DATA_DIR "/app.disable";
const char* const kDisableB = RSE_PLUGIN_DIR "/app.disable";
const char* const kUngreyMarker = RSE_DATA_DIR "/ungrey.started";
#ifdef GAUGE_ENTRYNAV2
const char* const kAppLog = RSE_DATA_DIR "/remote-start.log";
const char* const kAppLogOld = RSE_DATA_DIR "/remote-start.old.log";
const long        kAppLogMaxBytes = 512L * 1024L;
const char* const kAppGuard = RSE_DATA_DIR "/app-guard";
const int         kCrashGuardMax = 3;
const long        kStableAfterS = 120;
#endif
const char* const kUsbLogName = "remote-start.log";
const long        kUsbLogMaxBytes = 4L * 1024L * 1024L;
enum { kSlotOnError = 21, kSlotOnInit = 22, kSlotOnFinalize = 23, kVtblSlots = 34 };

struct UsbRoot { const char* dir; const char* prefix; };
#ifdef GAUGE_ENTRYNAV2
const UsbRoot kUsbRoots[] = { { "/media", "" }, { "/mnt", "" }, { "/run/media", "" } };
#else
const UsbRoot kUsbRoots[] = { { "/fs", "usb" }, { "/mnt", "umass" } };
#endif

// ---- logging ---------------------------------------------------------------------------------------------------
pthread_mutex_t g_logMutex = PTHREAD_MUTEX_INITIALIZER;
char   g_usbLog[320] = "";
time_t g_usbLogChecked = 0;

bool fileExists(const char* p) { struct stat st; return stat(p, &st) == 0; }

void appendTo(const char* path, const char* line, int n, int flags) {
    int fd = open(path, O_WRONLY | O_APPEND | flags, 0644);
    if (fd < 0) return;
    ssize_t w = write(fd, line, (size_t)n);
    (void)w;
    close(fd);
}

void findUsbLog() {
    g_usbLog[0] = 0;
    for (size_t r = 0; r < sizeof(kUsbRoots) / sizeof(kUsbRoots[0]) && !g_usbLog[0]; ++r) {
        DIR* d = opendir(kUsbRoots[r].dir);
        if (!d) continue;
        size_t plen = strlen(kUsbRoots[r].prefix);
        struct dirent* e;
        while ((e = readdir(d)) != NULL) {
            if (e->d_name[0] == '.' || strncmp(e->d_name, kUsbRoots[r].prefix, plen) != 0) continue;
            char p[320];
            snprintf(p, sizeof(p), "%s/%.200s/%s", kUsbRoots[r].dir, e->d_name, kUsbLogName);
            struct stat st;
            if (stat(p, &st) == 0 && (long)st.st_size < kUsbLogMaxBytes && access(p, W_OK) == 0) {
                snprintf(g_usbLog, sizeof(g_usbLog), "%s", p);
                break;
            }
        }
        closedir(d);
    }
}

void elog(const char* fmt, ...) {
    char msg[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    char line[480];
    int n = snprintf(line, sizeof(line), "[%5ld.%03ld] [RemoteStart] %s\n", (long)ts.tv_sec,
                     (long)(ts.tv_nsec / 1000000), msg);
    if (n < 0) return;
    if (n >= (int)sizeof(line)) n = (int)sizeof(line) - 1;
    pthread_mutex_lock(&g_logMutex);
    time_t now = time(NULL);
    if (!g_usbLogChecked || now - g_usbLogChecked >= 5 || now < g_usbLogChecked) { g_usbLogChecked = now; findUsbLog(); }
    if (g_usbLog[0]) appendTo(g_usbLog, line, n, 0);
#ifdef GAUGE_ENTRYNAV2
    struct stat st;
    if (stat(kAppLog, &st) == 0 && (long)st.st_size > kAppLogMaxBytes) rename(kAppLog, kAppLogOld);
    appendTo(kAppLog, line, n, O_CREAT);
#endif
    pthread_mutex_unlock(&g_logMutex);
#ifdef __QNX__
    slogf(_SLOG_SETCODE(0x4e49, 1), _SLOG_INFO, "[RemoteStart] %s", msg);
#else
    fputs(line, stderr);
#endif
}

long monoMs() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)ts.tv_sec * 1000L + (long)(ts.tv_nsec / 1000000);
}

// ---- state ----------------------------------------------------------------------------------------------------
bmw::PluginApp* g_app = NULL;
void* g_climate = NULL;                      // IDevCarClimate pointer (lazy)
char  g_slotName[200] = "";
int   g_statState = kStatReading;
int   g_ungreyState = kUngreyReady;
int   g_shownStat = -1, g_shownUngrey = -1;
long  g_initMs = -1;

void writeMarker(const char* path) {
    FILE* m = fopen(path, "w");
    if (m) { fputs("started\n", m); fflush(m); fsync(fileno(m)); fclose(m); }
}

// The function in vtable slot `slot` of a C++ object, only if its exported symbol name contains `expect` (dladdr).
void* slotNamed(void* obj, int slot, const char* expect) {
    if (!obj) return NULL;
    void** vt = *reinterpret_cast<void***>(obj);
    if (!vt) return NULL;
    void* fn = vt[slot];
    Dl_info info;
    memset(&info, 0, sizeof(info));
    if (!fn || !dladdr(fn, &info) || !info.dli_sname) {
        snprintf(g_slotName, sizeof(g_slotName), "%p (no symbol)", fn);
        return NULL;
    }
    snprintf(g_slotName, sizeof(g_slotName), "%.190s", info.dli_sname);
    return strstr(info.dli_sname, expect) ? fn : NULL;
}

// ---- the climate device (IDevCarClimate), fetched like hmiplugin::get<IDevCarClimate>() in HmiMain3D -----------------
const int         kPolicySlot = 0x6c / 4;
const char* const kPolicyExpect = "14isPolicyActiveEN7climate11EViewPolicyE";
const char* const kGetCacheSym = "_ZN9hmiplugin28getInstanceCacheByIdentifierEPKc";
const char* const kRequestSym = "_ZN9hmiplugin23CPluginInstanceCacheTLS7requestI14IDevCarClimateEEvv";
const char* const kUsageGetSym = "_ZNK9hmiplugin25CPluginInstanceCacheUsageI14IDevCarClimateE3getEv";
// CStatusRemoteStart::statusStatusSetupRemoteStart, reached via CDevCarClimate(+0xbc) -> proxies -> +0x1aa0, the way
// onStatusRemoteStart reads it. The handler's first bytes gate the layout to this HMI build.
const char* const kOnStatusSym = "_ZN14CDevCarClimate19onStatusRemoteStartEP17CSvcFunctionProxy";
const char* const kStatusSym = "_ZNK11CPxyClimate18CStatusRemoteStart28statusStatusSetupRemoteStartERNS_12ERemoteStartE";
const unsigned char kOnStatusCode[] = { 0x90, 0xB5, 0x83, 0xB0, 0x04, 0x46, 0xD0, 0xF8, 0xBC, 0x00, 0x00, 0xAF, 0x00,
    0x23, 0x7B, 0x60, 0xA0, 0xB1, 0x00, 0xF5, 0xD5, 0x50 };
const unsigned kProxyOff = 0x1aa0;

#ifndef __QNX__
struct IdSearch { const char* found; };
int findIdInMain(struct dl_phdr_info* info, size_t, void* data) {
    static const char pat[] = "\0IDevCarClimate";
    IdSearch* s = static_cast<IdSearch*>(data);
    for (int i = 0; i < info->dlpi_phnum; ++i) {
        const ElfW(Phdr)& p = info->dlpi_phdr[i];
        if (p.p_type != PT_LOAD || (p.p_flags & PF_W)) continue;
        const char* base = reinterpret_cast<const char*>(info->dlpi_addr + p.p_vaddr);
        const char* hit = static_cast<const char*>(memmem(base, p.p_memsz, pat, sizeof(pat)));
        if (hit) { s->found = hit + 1; break; }
    }
    return 1;
}
#endif

bool climateIsCarClimate() {
    return slotNamed(g_climate, kPolicySlot, kPolicyExpect) && strncmp(g_slotName, "_ZThn24_", 8) == 0;
}

void* climateObject() {
#ifdef __QNX__
    return NULL;
#else
    typedef void* (*GetCacheFn)(const char*);
    typedef void (*RequestFn)();
    typedef void* (*UsageGetFn)(void* const*);
    GetCacheFn getCache = reinterpret_cast<GetCacheFn>(dlsym(RTLD_DEFAULT, kGetCacheSym));
    RequestFn request = reinterpret_cast<RequestFn>(dlsym(RTLD_DEFAULT, kRequestSym));
    UsageGetFn usageGet = reinterpret_cast<UsageGetFn>(dlsym(RTLD_DEFAULT, kUsageGetSym));
    if (!getCache || !request || !usageGet) return NULL;
    IdSearch s = { NULL };
    dl_iterate_phdr(&findIdInMain, &s);
    if (!s.found) return NULL;
    void* cache = getCache(s.found);
    if (!cache) return NULL;
    void* entry = reinterpret_cast<void* (*)(void*)>((*reinterpret_cast<void***>(cache))[2])(cache);
    if (entry && !reinterpret_cast<void**>(entry)[2]) request();
    void* usage = entry;
    return entry ? usageGet(&usage) : NULL;
#endif
}

// IHKA's remote start setting: 1 off, 2 on, -1 none/unreadable (reason logged).
int readRemoteSetting() {
#ifdef __QNX__
    return -1;
#else
    if (!g_climate) g_climate = climateObject();
    if (!g_climate || !climateIsCarClimate()) return -1;
    const char* base = static_cast<const char*>(g_climate) - 24;
    const char* proxies = *reinterpret_cast<const char* const*>(base + 0xbc);
    const unsigned char* code = reinterpret_cast<const unsigned char*>(
        reinterpret_cast<uintptr_t>(dlsym(RTLD_DEFAULT, kOnStatusSym)) & ~static_cast<uintptr_t>(1));
    void* status = dlsym(RTLD_DEFAULT, kStatusSym);
    if (!code || !status || !proxies || memcmp(code, kOnStatusCode, sizeof(kOnStatusCode)) != 0) return -1;
    int e = 0x7EEE;
    bool ok = reinterpret_cast<bool (*)(const void*, int&)>(status)(proxies + kProxyOff, e);
    if (!ok || e == 0 || e == 3) return 0;   // 0 = none
    return e;
#endif
}

// ---- the un-grey patch (EntryNav2) --------------------------------------------------------------------------------
const char* const kUngreySym = "_ZN14CDevCarClimate30onACFrontAvailabilityAndStatesEP17CSvcFunctionProxy";
const unsigned    kUngreyOffset = 0xAA;      // the policy-8 "movne r2,#1" byte (site)
const unsigned    kUngreyWinBefore = 0x0A;
const unsigned char kUngreyWindow[] = { 0xFA, 0x88, 0x20, 0x46, 0x08, 0x21, 0x00, 0x32, 0x18, 0xBF, 0x01, 0x22, 0xFF,
    0xF7 };
const unsigned char kUngreyOld = 0x01, kUngreyNew = 0x00;

// Returns kUngrey* for the status line. Only reads / writes memory - no HMI code is called, so any thread is fine.
int ungreyRemoteStart() {
#ifdef __QNX__
    elog("un-grey: not supported on NBT Evo");
    return kUngreyFailed;
#else
    void* fn = dlsym(RTLD_DEFAULT, kUngreySym);
    if (!fn) { elog("un-grey: %s not found in the HMI", kUngreySym); return kUngreyFailed; }
    unsigned char* code = reinterpret_cast<unsigned char*>(reinterpret_cast<uintptr_t>(fn) & ~static_cast<uintptr_t>(1));
    unsigned char* site = code + kUngreyOffset;
    unsigned char* win = site - kUngreyWinBefore;
    if (memcmp(win, kUngreyWindow, sizeof(kUngreyWindow)) != 0) {
        elog("un-grey: code around the site does not match this HMI build - NOT patched");
        return kUngreyMismatch;
    }
    if (*site == kUngreyNew) { elog("un-grey: already done (byte already 0x%02X)", kUngreyNew); return kUngreyDone; }
    if (*site != kUngreyOld) { elog("un-grey: byte is 0x%02X, not 0x%02X - NOT patched", *site, kUngreyOld); return kUngreyMismatch; }
    if (fileExists(kUngreyMarker)) {
        elog("un-grey: NOT retried - the last attempt did not finish (the HMI went down); delete %s to allow it",
             kUngreyMarker);
        return kUngreyHeld;
    }
    long pg = sysconf(_SC_PAGESIZE);
    if (pg <= 0) pg = 4096;
    uintptr_t start = reinterpret_cast<uintptr_t>(site) & ~static_cast<uintptr_t>(pg - 1);
    uintptr_t end = (reinterpret_cast<uintptr_t>(site) + 2 + (uintptr_t)pg - 1) & ~static_cast<uintptr_t>(pg - 1);
    writeMarker(kUngreyMarker);
    int result = kUngreyFailed;
    if (mprotect(reinterpret_cast<void*>(start), (size_t)(end - start), PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        elog("un-grey: mprotect failed (%s) - NOT patched", strerror(errno));
    } else {
        *site = kUngreyNew;
        __builtin___clear_cache(reinterpret_cast<char*>(site), reinterpret_cast<char*>(site) + 2);
        mprotect(reinterpret_cast<void*>(start), (size_t)(end - start), PROT_READ | PROT_EXEC);
        elog("un-grey: policy-8 greying disabled in HMI RAM (byte 0x%02X -> 0x%02X at %s+0x%X). Toggle AC/defrost, "
             "then open the heating menu and click remote start.", kUngreyOld, kUngreyNew, kUngreySym, kUngreyOffset);
        result = kUngreyDone;
    }
    unlink(kUngreyMarker);
    return result;
#endif
}

// ---- crash guard (EntryNav2) ---------------------------------------------------------------------------------------
#ifdef GAUGE_ENTRYNAV2
bool g_stableMarked = false;
bool crashGuardAllows() {
    int lines = 0;
    FILE* f = fopen(kAppGuard, "r");
    if (f) { char b[64]; while (fgets(b, sizeof(b), f)) ++lines; fclose(f); }
    if (lines >= kCrashGuardMax) {
        elog("crash guard: the HMI restarted %d times shortly after loading this app: app turned off. Remove %s to "
             "re-enable.", lines, kAppGuard);
        return false;
    }
    f = fopen(kAppGuard, "a");
    if (f) { fprintf(f, "%ld\n", (long)time(NULL)); fflush(f); fsync(fileno(f)); fclose(f); }
    return true;
}
void markStableWhenDue() {
    if (g_stableMarked || g_initMs < 0 || monoMs() - g_initMs < kStableAfterS * 1000L) return;
    g_stableMarked = true;
    unlink(kAppGuard);
    elog("stable for %ld s: crash guard reset", kStableAfterS);
}
#else
bool crashGuardAllows() { return true; }
void markStableWhenDue() {}
#endif

// ---- Runnable stand-in (as GaugeApp / CdsScan) ---------------------------------------------------------------------
struct StandInRunnable { void** vptr; };
void runnableNoop(void*) {}
void initRunnable(StandInRunnable& r, void** vtbl, void (*run)(void*)) {
    void** base = reinterpret_cast<void**>(dlsym(RTLD_DEFAULT, "_ZTVN3bmw8RunnableE"));
    if (base) memcpy(vtbl, base, 5 * sizeof(void*));
    else { vtbl[0] = NULL; vtbl[1] = NULL; }
    vtbl[2] = reinterpret_cast<void*>(&runnableNoop);
    vtbl[3] = reinterpret_cast<void*>(&runnableNoop);
    vtbl[4] = reinterpret_cast<void*>(run);
    r.vptr = vtbl + 2;
}
StandInRunnable g_tickRunnable;
void* g_tickVtbl[5];

// ---- the screen ---------------------------------------------------------------------------------------------------
void setLine(bmw::PluginApp* app, int line, unsigned textId) {
    bmw::TextID t(textId);
    app->updateModel(kLineModel + (unsigned)line, t);
}

void showLines(bmw::PluginApp* app, bool force) {
    if (force || g_statState != g_shownStat) {
        setLine(app, kLineStatus, kTextStatus + (unsigned)g_statState);
        g_shownStat = g_statState;
    }
    if (force || g_ungreyState != g_shownUngrey) {
        setLine(app, kLineUngrey, kTextUngrey + (unsigned)g_ungreyState);
        g_shownUngrey = g_ungreyState;
    }
    if (force) setLine(app, kLineHint, kTextHint);
}

void refreshStatus() {
    int s = readRemoteSetting();
    g_statState = s == 2 ? kStatOn : (s == 1 ? kStatOff : (s == 0 ? kStatNone : kStatUnavail));
}

void tickRun(void*) {
    bmw::PluginApp* app = g_app;
    if (!app) return;
    refreshStatus();
    showLines(app, false);
    markStableWhenDue();
    app->post(reinterpret_cast<bmw::Runnable*>(&g_tickRunnable), kTickMs);
}

// ---- actions -------------------------------------------------------------------------------------------------------
bool onStatusAction(void* app, const bmw::Parcel&) {       // press line 0: re-read now
    refreshStatus();
    showLines(static_cast<bmw::PluginApp*>(app), false);
    return true;
}
bool onUngreyAction(void* app, const bmw::Parcel&) {       // press line 1: un-grey the menu item
    g_ungreyState = ungreyRemoteStart();
    refreshStatus();
    showLines(static_cast<bmw::PluginApp*>(app), false);
    return true;
}
bool onHintAction(void* /*app*/, const bmw::Parcel&) { return true; }

typedef bool (*ActionStub)(void*, const bmw::Parcel&);
const ActionStub kLineStubs[kLineCount] = { &onStatusAction, &onUngreyAction, &onHintAction };

// ---- the app object ---------------------------------------------------------------------------------------------
void* g_vtbl[2 + kVtblSlots];

bool appOnInit(bmw::PluginApp* self) {
    for (int i = 0; i < kLineCount; ++i) {
        bmw::ActionDelegate d;
        d.object = self;
        d.stub = kLineStubs[i];
        self->addHandler(kLineAction + (unsigned)i, d);
    }
    bool ok = self->onInit();
    g_initMs = monoMs();
    g_climate = NULL;
    g_statState = kStatReading;
    g_ungreyState = kUngreyReady;
    g_shownStat = g_shownUngrey = -1;
    showLines(self, true);
    initRunnable(g_tickRunnable, g_tickVtbl, &tickRun);
    self->post(reinterpret_cast<bmw::Runnable*>(&g_tickRunnable), kFirstTickMs);
    elog("onInit: base onInit -> %d, first read in %u ms", (int)ok, kFirstTickMs);
    return ok;
}

void appOnError(bmw::PluginApp* /*self*/, unsigned code, const bmw::BasicString<char>& text) {
    const char* s = text.raw();
    elog("onError %u: %s", code, s ? s : "(null)");
}

void appOnFinalize(bmw::PluginApp* self) {
    elog("onFinalize");
    g_app = NULL;
    self->onFinalize();
}

bmw::PluginApp* createApp(bmw::IDispatcher& dispatcher, const char* name, const bmw::Bundle& params,
                          const bmw::Bundle& config) {
    mkdir(kDataDir, 0755);
    elog("create(name=%s) %s", name ? name : "(null)", RSE_VERSION);
    if (fileExists(kDisableA) || fileExists(kDisableB)) { elog("disabled by app.disable"); return NULL; }
    if (g_app) { elog("create: already created"); return NULL; }
    if (!crashGuardAllows()) return NULL;

    void* mem = ::operator new(bmw::kPluginAppStorage);
    memset(mem, 0, bmw::kPluginAppStorage);
    bmw::PluginApp* app = new (mem) bmw::PluginApp(dispatcher, bmw::BasicString<char>(name ? name : "RemoteStart"), 1,
                                                   0, bmw::RHMI_INTERFACE_VERSION_1, params, config);
    void** base = *reinterpret_cast<void***>(app);
    memcpy(g_vtbl, base - 2, sizeof(g_vtbl));
    g_vtbl[2 + kSlotOnInit]     = reinterpret_cast<void*>(&appOnInit);
    g_vtbl[2 + kSlotOnError]    = reinterpret_cast<void*>(&appOnError);
    g_vtbl[2 + kSlotOnFinalize] = reinterpret_cast<void*>(&appOnFinalize);
    *reinterpret_cast<void***>(app) = g_vtbl + 2;
    g_app = app;
    elog("create: app %p", (void*)app);
    return app;
}

void destroyApp(void* app) {
    elog("destroy(%p)", app);
    if (!app) return;
    if (app == g_app) g_app = NULL;
    void** vt = *reinterpret_cast<void***>(app);
    reinterpret_cast<void (*)(void*)>(vt[1])(app);
}

__attribute__((constructor)) void libraryLoaded() {
    mkdir(kDataDir, 0755);
    elog("library loaded into pid %d, %s", (int)getpid(), RSE_VERSION);
}

} // namespace

extern "C" {
struct RsePluginAppInfo {
    uint16_t versionMajor;
    uint16_t versionMinor;
    const char* name;
    const char* vendor;
    uint32_t rhmiInterfaceVersion;
    bmw::PluginApp* (*create)(bmw::IDispatcher&, const char*, const bmw::Bundle&, const bmw::Bundle&);
    void (*destroy)(void*);
};
__attribute__((visibility("default"))) RsePluginAppInfo pluginAppInfo = {
    1, 0, "REMOTE START", "HU-TOOLS", 1, &createApp, &destroyApp
};
}
