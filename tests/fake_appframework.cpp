// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_appframework.hpp"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

FakeState g_fake;

namespace bmw {
template <> BasicString<char>::BasicString(const char* s) : m_data(strdup(s)) {}
template <> BasicString<char>::BasicString(const BasicString& o) : m_data(strdup(o.m_data)) {}
template <> BasicString<char>::~BasicString() { free(m_data); }
template <> BasicString<unsigned short>::BasicString(const unsigned short* s) {
    size_t n = 0;
    while (s[n]) ++n;
    m_data = (unsigned short*)malloc((n + 1) * sizeof(unsigned short));
    memcpy(m_data, s, (n + 1) * sizeof(unsigned short));
}
template <> BasicString<unsigned short>::~BasicString() { free(m_data); }

ImageID::ImageID(unsigned id) : m_id(id), m_type(1) {}
TextID::TextID(unsigned id) : m_id(id), m_type(0) {}

void PluginApp::updateModel(unsigned id, const TextID& t) { g_fake.modelText[id] = t.m_id; }
void PluginApp::addHandler(unsigned id, const ActionDelegate& d) { g_fake.actions[id] = d; }

BufferStream::~BufferStream() { g_fake.bufferStreamsDestroyed++; }
Image::Image(const unsigned char* data, unsigned size) : name(NULL) { stream.data = data; stream.size = size; }

Runnable::~Runnable() {}

#define FAKE_SLOT_DEF(n) void PluginApp::s##n() { printf("FAKE slot %d\n", n); }
PluginApp::PluginApp(IDispatcher&, BasicString<char> n, unsigned, unsigned, RHMIInterfaceVersion, const Bundle&,
                     const Bundle&) {
    snprintf(name, sizeof(name), "%s", n.m_data);
}
PluginApp::~PluginApp() {}
FAKE_SLOT_DEF(2) FAKE_SLOT_DEF(3) FAKE_SLOT_DEF(4) FAKE_SLOT_DEF(5) FAKE_SLOT_DEF(6) FAKE_SLOT_DEF(7) FAKE_SLOT_DEF(8)
FAKE_SLOT_DEF(9) FAKE_SLOT_DEF(10) FAKE_SLOT_DEF(11) FAKE_SLOT_DEF(12) FAKE_SLOT_DEF(13) FAKE_SLOT_DEF(14)
FAKE_SLOT_DEF(15) FAKE_SLOT_DEF(16) FAKE_SLOT_DEF(17) FAKE_SLOT_DEF(18) FAKE_SLOT_DEF(19) FAKE_SLOT_DEF(20)
FAKE_SLOT_DEF(24) FAKE_SLOT_DEF(25) FAKE_SLOT_DEF(26) FAKE_SLOT_DEF(27) FAKE_SLOT_DEF(28) FAKE_SLOT_DEF(29)
FAKE_SLOT_DEF(30) FAKE_SLOT_DEF(31) FAKE_SLOT_DEF(32) FAKE_SLOT_DEF(33)
void PluginApp::onError(unsigned c, const BasicString<char>& t) { printf("FAKE base onError %u %s\n", c, t.m_data); }
bool PluginApp::onInit() { g_fake.baseOnInit++; return true; }
void PluginApp::onFinalize() { g_fake.baseOnFinalize++; }

void PluginApp::post(Runnable* r, unsigned ms) { g_fake.posted.push_back(std::make_pair(r, ms)); }

void PluginApp::updateModel(unsigned id, const ImageID& img) {
    g_fake.modelImage[id] = img.m_id;
    g_fake.modelWrites[id]++;
}

// Pictures of the test frame pack are the text "ID:<frame id>": recorded as that frame id.
void PluginApp::updateModel(unsigned id, const Image& img) {
    g_fake.modelImageBytes[id] = img.stream.size;
    g_fake.modelWrites[id]++;
    std::string s(reinterpret_cast<const char*>(img.stream.data), img.stream.size);
    if (s.compare(0, 3, "ID:") == 0) g_fake.modelImage[id] = (unsigned)strtoul(s.c_str() + 3, NULL, 10);
}

void PluginApp::cdsAddPropertyChangedEventHandler(BasicString<char>& n, unsigned, const CdsDelegate& d) {
    g_fake.cds[n.m_data] = d;
}
} // namespace bmw

// Stand-in for HmiMain3D's variant server, laid out like the car's: get<IHmiVariantServer>() returns a cache entry
// pointer (server at +8), CPluginInstanceCacheUsage::get() const reads it, the server's vtable slot 3 answers an id.
// Coded in the fake: 0xC7CC and 0xC7CE; everything else not.
// Exported under the car's mangled names, so the app's dladdr check of the vtable slots sees what it expects.
extern "C" unsigned fakeIsCoded(void*, unsigned id) __asm__("_ZN17CHmiVariantServer12isVariantSetEj");
extern "C" unsigned fakeIsCoded(void*, unsigned id) {
    g_fake.variantQueries.push_back(id);
    return id == 0xC7CC || id == 0xC7CE;
}
namespace {
void* fakeServerVtbl[4] = { 0, 0, 0, (void*)&fakeIsCoded };
struct FakeServer { void** vptr; } fakeServer = { fakeServerVtbl };
struct FakeEntry { void* a; void* b; void* server; } fakeEntry = { 0, 0, &fakeServer };
}
extern "C" void* fakeVariantGet() __asm__("_ZN9hmiplugin3getI17IHmiVariantServerEENS_25CPluginInstanceCacheUsageIT_EEv");
extern "C" void* fakeVariantGet() { return &fakeEntry; }
extern "C" void* fakeUsageGet(void* const* usage) __asm__("_ZNK9hmiplugin25CPluginInstanceCacheUsageI17IHmiVariantServerE3getEv");
extern "C" void* fakeUsageGet(void* const* usage) {
    FakeEntry* e = static_cast<FakeEntry*>(*usage);
    return e ? e->server : 0;
}

// Stand-in for the HMI's climate device behind hmiplugin::getInstanceCacheByIdentifier("IDevCarClimate"): the cache's
// slot 2 returns an entry that is empty until request<IDevCarClimate>() fills it; the device's vtable slots are named
// like the car's IDevCarClimate-in-CDevCarClimate thunks.
__attribute__((used)) extern const char kFakeClimateId[] = "\0IDevCarClimate";   // as the string sits in HmiMain3D
#define FAKE_GETTER(fn, sym, expr) \
    extern "C" unsigned fn(void*) __asm__(sym); \
    extern "C" unsigned fn(void*) { return (expr); }
FAKE_GETTER(fakeRemote, "_ZThn24_NK14CDevCarClimate19getRemotEngineStartEv", g_fake.climateRemoteStart)
FAKE_GETTER(fakeParkedAuto, "_ZThn24_NK14CDevCarClimate20getParkedClimateAutoEv", 0)
FAKE_GETTER(fakeHeating, "_ZThn24_NK14CDevCarClimate10getHeatingEv", 0)
FAKE_GETTER(fakeVentilation, "_ZThn24_NK14CDevCarClimate14getVentilationEv", 1)
FAKE_GETTER(fakeParkCooling, "_ZThn24_NK14CDevCarClimate14getParkCoolingEv", 0)
FAKE_GETTER(fakeSoc, "_ZThn24_NK14CDevCarClimate40isCurrentSOCSufficientForCarConditioningEv", 1)
extern "C" unsigned fakePolicy(void*, int k) __asm__("_ZThn24_NK14CDevCarClimate14isPolicyActiveEN7climate11EViewPolicyE");
extern "C" unsigned fakePolicy(void*, int k) {
    if (k == 8) g_fake.climateReads++;
    return (g_fake.climatePolicies >> k) & 1u;
}
extern "C" unsigned fakeToggle(void*, int) __asm__("_ZThn24_N14CDevCarClimate23toggleRemoteEngineStartEv");
extern "C" unsigned fakeToggle(void*, int) {      // the climate ECU takes the setting when climateAccepts
    g_fake.climateToggles++;
    if (g_fake.climateAccepts) g_fake.climateRemoteRaw = g_fake.climateRemoteRaw == 2 ? 1 : 2;
    return 0;
}
// The raw IHKA values: CDevCarClimate (the interface - 24) +0xbc -> proxies; the handlers carry the car build's code
// bytes (data symbols under the handlers' names) so the app accepts the layout. onACFront is a page-aligned writable
// buffer with the prologue at 0 (checked by the raw reader) and the policy-8 window at +0xA0 (checked and patched by
// un-grey); the app patches the byte at +0xAA here just as it would in HMI RAM.
__attribute__((aligned(4096))) unsigned char fakeOnACFront[8192] __asm__("_ZN14CDevCarClimate30onACFrontAvailabilityAndStatesEP17CSvcFunctionProxy");
extern "C" unsigned char* fakeHmiAcHandler() { return fakeOnACFront; }
namespace {
__attribute__((constructor)) void fillFakeHmi() {
    static const unsigned char prologue[] = { 0xB0, 0xB5, 0x82, 0xB0, 0x05, 0x46, 0xD0, 0xF8, 0xBC, 0x00, 0x00, 0xAF,
                                              0xB9, 0x1D, 0x00, 0xF5, 0xDE, 0x50, 0x14, 0x30 };
    static const unsigned char window[] = { 0xFA, 0x88, 0x20, 0x46, 0x08, 0x21, 0x00, 0x32, 0x18, 0xBF, 0x01, 0x22,
                                            0xFF, 0xF7 };
    memcpy(fakeOnACFront, prologue, sizeof(prologue));
    memcpy(fakeOnACFront + 0xA0, window, sizeof(window));
}
}
extern const unsigned char fakeOnRemote[] __asm__("_ZN14CDevCarClimate19onStatusRemoteStartEP17CSvcFunctionProxy");
__attribute__((used)) extern const unsigned char fakeOnRemote[] = { 0x90, 0xB5, 0x83, 0xB0, 0x04, 0x46, 0xD0, 0xF8,
    0xBC, 0x00, 0x00, 0xAF, 0x00, 0x23, 0x7B, 0x60, 0xA0, 0xB1, 0x00, 0xF5, 0xD5, 0x50, 0, 0 };
namespace { char fakeProxies[0x2000]; }
extern "C" bool fakeAvail(const void* obj, unsigned short& v) __asm__("_ZNK11CPxyClimate29CACFrontAvailabilityAndStates33statusClimateFunctionAvailabilityERt");
extern "C" bool fakeAvail(const void* obj, unsigned short& v) {
    if (obj != fakeProxies + 0x1bd4) return false;
    v = (unsigned short)g_fake.climateAvailability;
    return true;
}
extern "C" bool fakeRemoteRaw(const void* obj, int& v) __asm__("_ZNK11CPxyClimate18CStatusRemoteStart28statusStatusSetupRemoteStartERNS_12ERemoteStartE");
extern "C" bool fakeRemoteRaw(const void* obj, int& v) {
    if (obj != fakeProxies + 0x1aa0) return false;
    v = (int)g_fake.climateRemoteRaw;
    return true;
}
namespace {
void* fakeClimateVtbl[64];
union FakeCarClimate { char bytes[0x200]; void* align; } fakeCarClimate;   // the interface sits at +24
void* const fakeClimate = fakeCarClimate.bytes + 24;
FakeEntry climateEntry = { 0, 0, 0 };
void* fakeCacheSlot2(void*) { return &climateEntry; }
void* fakeCacheVtbl[3] = { 0, 0, (void*)&fakeCacheSlot2 };
struct FakeCache { void** vptr; } fakeCache = { fakeCacheVtbl };
}
extern "C" void* fakeGetCache(const char* id) __asm__("_ZN9hmiplugin28getInstanceCacheByIdentifierEPKc");
extern "C" void* fakeGetCache(const char* id) {
    g_fake.climateCacheId = id;
    fakeClimateVtbl[0x9c / 4] = (void*)&fakeRemote;
    fakeClimateVtbl[0x34 / 4] = (void*)&fakeParkedAuto;
    fakeClimateVtbl[0x3c / 4] = (void*)&fakeHeating;
    fakeClimateVtbl[0x44 / 4] = (void*)&fakeVentilation;
    fakeClimateVtbl[0x78 / 4] = (void*)&fakeParkCooling;
    fakeClimateVtbl[0x68 / 4] = (void*)&fakeSoc;
    fakeClimateVtbl[0x6c / 4] = g_fake.climateBadSlot ? (void*)&fakeToggle : (void*)&fakePolicy;
    fakeClimateVtbl[0xa0 / 4] = (void*)&fakeToggle;
    void** vptrSlot = reinterpret_cast<void**>(fakeCarClimate.bytes + 24);
    *vptrSlot = fakeClimateVtbl;
    char* proxies = fakeProxies;
    memcpy(fakeCarClimate.bytes + 0xbc, &proxies, sizeof(proxies));
    climateEntry.server = 0;
    return &fakeCache;
}
extern "C" void fakeClimRequest() __asm__("_ZN9hmiplugin23CPluginInstanceCacheTLS7requestI14IDevCarClimateEEvv");
extern "C" void fakeClimRequest() { g_fake.climateRequests++; climateEntry.server = fakeClimate; }
extern "C" void* fakeClimUsageGet(void* const* usage) __asm__("_ZNK9hmiplugin25CPluginInstanceCacheUsageI14IDevCarClimateE3getEv");
extern "C" void* fakeClimUsageGet(void* const* usage) {
    FakeEntry* e = static_cast<FakeEntry*>(*usage);
    return e ? e->server : 0;
}
