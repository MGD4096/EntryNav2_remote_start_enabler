// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Host test: loads a host build of libRemoteStart.so like ManagedPluginApp (dlsym "pluginAppInfo") and drives the
// screen against the fake framework: the status line follows IHKA's remote start setting, and the un-grey line flips
// the policy-8 byte in the fake HMI code (and refuses when the bytes around the site do not match).
//   app_host_test <libRemoteStart.so> <data dir the library was built with>
#include <dlfcn.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <string>
#include "fake_appframework.hpp"
#include "enabler_ids.hpp"

using namespace rse::ids;

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++g_fail; } } while (0)

struct Info {
    uint16_t a, b;
    const char* name;
    const char* vendor;
    uint32_t rhmi;
    bmw::PluginApp* (*create)(bmw::IDispatcher&, const char*, const bmw::Bundle&, const bmw::Bundle&);
    void (*destroy)(void*);
};

extern "C" unsigned char* fakeHmiAcHandler();

static int runPosted() {
    std::vector<std::pair<bmw::Runnable*, unsigned> > now;
    now.swap(g_fake.posted);
    for (size_t i = 0; i < now.size(); ++i) {
        void** vptr = *(void***)now[i].first;
        ((void (*)(void*))vptr[2])(now[i].first);
    }
    return (int)now.size();
}

static unsigned text(int line) { return g_fake.modelText[kLineModel + (unsigned)line]; }

static void makeHmiWritable(unsigned char* hmi) {
    long pg = sysconf(_SC_PAGESIZE);
    if (pg <= 0) pg = 4096;
    uintptr_t base = reinterpret_cast<uintptr_t>(hmi) & ~static_cast<uintptr_t>(pg - 1);
    mprotect(reinterpret_cast<void*>(base), (size_t)(2 * pg), PROT_READ | PROT_WRITE | PROT_EXEC);
}

static char g_dummy[64];
static bmw::PluginApp* start(Info* info) {
    bmw::PluginApp* app = info->create(*(bmw::IDispatcher*)g_dummy, "RemoteStart", *(bmw::Bundle*)g_dummy,
                                       *(bmw::Bundle*)g_dummy);
    if (app) { void** v = *(void***)app; ((bool (*)(void*))v[22])(app); }
    return app;
}
static void stop(Info* info, bmw::PluginApp* app) {
    void** v = *(void***)app;
    ((void (*)(void*))v[23])(app);
    info->destroy(app);
}

int main(int argc, char** argv) {
    if (argc < 3) { printf("usage: app_host_test <lib> <data dir>\n"); return 2; }
    std::string dir = argv[2];
    mkdir(dir.c_str(), 0755);
    void* h = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);
    if (!h) { printf("dlopen: %s\n", dlerror()); return 2; }
    Info* info = (Info*)dlsym(h, "pluginAppInfo");
    CHECK(info && strcmp(info->name, "REMOTE START") == 0);
    if (!info) return 1;
    unsigned char* hmi = fakeHmiAcHandler();

    // 1. status line follows IHKA's remote start setting; the three handlers are registered
    makeHmiWritable(hmi);
    hmi[0xA0] = 0xFA;
    hmi[0xAA] = 0x01;
    unlink((dir + "/app-guard").c_str());
    g_fake = FakeState();
    g_fake.climateRemoteRaw = 1;
    bmw::PluginApp* app = start(info);
    CHECK(app != NULL);
    if (!app) return 1;
    CHECK((int)g_fake.actions.size() == kLineCount);
    CHECK(text(kLineStatus) == (unsigned)(kTextStatus + kStatReading));
    CHECK(text(kLineUngrey) == (unsigned)(kTextUngrey + kUngreyReady));
    CHECK(text(kLineHint) == (unsigned)kTextHint);
    CHECK(g_fake.posted.size() == 1 && g_fake.posted[0].second == 1500);
    runPosted();                                               // first read
    CHECK(text(kLineStatus) == (unsigned)(kTextStatus + kStatOff));
    CHECK(g_fake.posted.size() == 1 && g_fake.posted[0].second == 2000);

    g_fake.climateRemoteRaw = 2;                               // on
    runPosted();
    CHECK(text(kLineStatus) == (unsigned)(kTextStatus + kStatOn));

    // 2. press the un-grey line: the policy-8 byte is flipped and the line reports done
    g_fake.actions[kLineAction + kLineUngrey].stub(app, bmw::Parcel());
    CHECK(hmi[0xAA] == 0x00);
    CHECK(text(kLineUngrey) == (unsigned)(kTextUngrey + kUngreyDone));
    CHECK(access((dir + "/ungrey.started").c_str(), F_OK) != 0);   // marker removed after the patch

    // 3. press the status line: re-reads; "none" when IHKA has no setting
    g_fake.climateRemoteRaw = 3;
    g_fake.actions[kLineAction + kLineStatus].stub(app, bmw::Parcel());
    CHECK(text(kLineStatus) == (unsigned)(kTextStatus + kStatNone));
    stop(info, app);

    // 4. a build whose bytes around the site do not match is never patched
    makeHmiWritable(hmi);
    hmi[0xA0] = 0xFF;                                          // corrupt the window
    hmi[0xAA] = 0x01;
    unlink((dir + "/app-guard").c_str());
    g_fake = FakeState();
    g_fake.climateRemoteRaw = 1;
    app = start(info);
    CHECK(app != NULL);
    if (app) {
        g_fake.actions[kLineAction + kLineUngrey].stub(app, bmw::Parcel());
        CHECK(text(kLineUngrey) == (unsigned)(kTextUngrey + kUngreyMismatch));
        CHECK(hmi[0xAA] == 0x01);
        stop(info, app);
    }
    makeHmiWritable(hmi);
    hmi[0xA0] = 0xFA;

    if (g_fail) { printf("%d failures\n", g_fail); return 1; }
    printf("app_host_test OK (%s)\n", argv[1]);
    return 0;
}
