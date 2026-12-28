// System functions Skylanders Trap Team uses beyond those the Wind Waker runtime implements.
// Online services report "unavailable"; atomics, MCP and small odds and ends are implemented.
#include <algorithm>
#include <cstring>
#include <mutex>
#include <string>

#include "../runtime.h"

static constexpr uint32_t kFail = 0xA0000000;  // nn::Result with the failure bit

// ---------------------------------------------------------------- coreinit
template <class Op>
static uint64_t atomic64(uint32_t ea, Op op) {
    auto* p = (uint64_t*)mem::ptr(ea);
    uint64_t raw = __atomic_load_n(p, __ATOMIC_SEQ_CST);
    for (;;) {
        const uint64_t old = __builtin_bswap64(raw);
        if (__atomic_compare_exchange_n(p, &raw, __builtin_bswap64(op(old)), false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) return old;
    }
}
// (uint64* r3, uint64 r5:r6)
HLE(coreinit, OSAddAtomic64) { const uint64_t v = arg64(c, 5); ret64(c, atomic64(arg(c, 0), [&](uint64_t o) { return o + v; })); }
HLE(coreinit, OSAndAtomic64) { const uint64_t v = arg64(c, 5); ret64(c, atomic64(arg(c, 0), [&](uint64_t o) { return o & v; })); }
HLE(coreinit, OSOrAtomic64) { const uint64_t v = arg64(c, 5); ret64(c, atomic64(arg(c, 0), [&](uint64_t o) { return o | v; })); }
HLE(coreinit, OSCompareAndSwapAtomic64) {  // (uint64* r3, compare r5:r6, value r7:r8) -> bool
    uint64_t expected = __builtin_bswap64(arg64(c, 5));
    const uint64_t desired = __builtin_bswap64(arg64(c, 7));
    ret(c, __atomic_compare_exchange_n((uint64_t*)mem::ptr(arg(c, 0)), &expected, desired, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST));
}

HLE(coreinit, __gh_errno_ptr) {
    static thread_local uint32_t slot = 0;
    if (!slot) slot = mem::runtime_alloc(8);
    ret(c, slot);
}
HLE(coreinit, OSGetConsoleType) { ret(c, 0x03000050); }  // retail
HLE(coreinit, OSEnableForegroundExit) {}
HLE(coreinit, OSSendAppSwitchRequest) { ret(c, 0); }

HLE(coreinit, MCP_Open) { ret(c, 1); }
HLE(coreinit, MCP_Close) { ret(c, 0); }
HLE(coreinit, MCP_GetSysProdSettings) {
    // MCPSysProdSettings: +0 product_area, +4 eeprom_version, +8 game_region, +10 ntsc_pal[5], ...
    const uint32_t o = arg(c, 1);
    memset(mem::ptr(o), 0, 0x46);
    st32(o, 4);      // Europe
    st32(o + 8, 4);
    mem::write_cstr(o + 0x10, "PAL", 5);
    ret(c, 0);
}

// ---------------------------------------------------------------- accounts, friends, network: offline
HLE(nn_act, AcquireIndependentServiceToken__Q2_2nn3actFPcPCc) { ret(c, kFail); }
HLE(nn_act, GetAccountId__Q2_2nn3actFPc) { if (arg(c, 0)) st8(arg(c, 0), 0); ret(c, 0); }
HLE(nn_act, GetErrorCode__Q2_2nn3actFRCQ2_2nn6Result) { ret(c, 0); }
HLE(nn_act, GetMii__Q2_2nn3actFP12FFLStoreData) { if (arg(c, 0)) memset(mem::ptr(arg(c, 0)), 0, 0x60); ret(c, 0); }
HLE(nn_act, GetTransferableIdEx__Q2_2nn3actFPULUiUc) { if (arg(c, 0)) st64(arg(c, 0), 1); ret(c, 0); }
HLE(nn_act, IsNetworkAccount__Q2_2nn3actFv) { ret(c, 0); }

HLE(nn_ac, ACInitialize) { ret(c, 0); }
HLE(nn_ac, ACFinalize) { ret(c, 0); }
HLE(nn_ac, ACConnect) { ret(c, kFail); }
HLE(nn_ac, ACIsFailure) { ret(c, ld32(arg(c, 0)) >> 31); }  // (Result*)
HLE(nn_ac, ACGetAssignedAddress) { if (arg(c, 0)) st32(arg(c, 0), 0); ret(c, kFail); }
HLE(nn_ac, ACGetStatus) { if (arg(c, 0)) st32(arg(c, 0), 0xFFFFFFFFu); ret(c, 0); }
HLE(nn_ac, GetConnectResult__Q2_2nn2acFPQ2_2nn6Result) { if (arg(c, 0)) st32(arg(c, 0), kFail); ret(c, 0); }
HLE(nn_ac, IsApplicationConnected__Q2_2nn2acFPb) { if (arg(c, 0)) st8(arg(c, 0), 0); ret(c, 0); }

HLE(nn_ac, ACConnectAsync) { ret(c, kFail); }
HLE(nn_ac, ACGetConnectStatus) { if (arg(c, 0)) st32(arg(c, 0), 0xFFFFFFFFu); ret(c, kFail); }
HLE(nn_ac, ACIsApplicationConnected) { if (arg(c, 0)) st32(arg(c, 0), 0); ret(c, kFail); }
HLE(nn_act, GetUuidEx__Q2_2nn3actFP7ACTUuidUc) {  // a fixed id: the same console and account every time
    static constexpr uint8_t kUuid[16] = {0x54, 0x72, 0x61, 0x70, 0x54, 0x65, 0x61, 0x6D, 0x50, 0x6F, 0x72, 0x74, 0, 0, 0, 1};
    if (arg(c, 0)) memcpy(mem::ptr(arg(c, 0)), kUuid, 16);
    ret(c, 0);
}
HLE(nn_fp, GetMyScreenName__Q2_2nn2fpFPw) { if (arg(c, 0)) memset(mem::ptr(arg(c, 0)), 0, 22); ret(c, 0); }
HLE(coreinit, OSIsHomeButtonMenuEnabled) { ret(c, 1); }
HLE(proc_ui, ProcUIRegisterCallbackCore) {}
HLE(proc_ui, ProcUIRegisterBackgroundCallback) {}

HLE(nn_fp, Initialize__Q2_2nn2fpFv) { ret(c, 0); }
HLE(nn_fp, Finalize__Q2_2nn2fpFv) { ret(c, 0); }
HLE(nn_fp, IsInitialized__Q2_2nn2fpFv) { ret(c, 1); }
HLE(nn_fp, HasLoggedIn__Q2_2nn2fpFv) { ret(c, 0); }
HLE(nn_fp, LoginAsync__Q2_2nn2fpFPFQ2_2nn6ResultPv_vPv) { ret(c, kFail); }
HLE(nn_fp, Logout__Q2_2nn2fpFv) { ret(c, 0); }
HLE(nn_fp, GetFriendList__Q2_2nn2fpFPUiT1UiT3) { if (arg(c, 1)) st32(arg(c, 1), 0); ret(c, 0); }
HLE(nn_fp, GetFriendAccountId__Q2_2nn2fpFPA17_cPCUiUi) { ret(c, kFail); }
HLE(nn_fp, GetFriendMii__Q2_2nn2fpFP12FFLStoreDataPCUiUi) { ret(c, kFail); }
HLE(nn_fp, GetFriendPresence__Q2_2nn2fpFPQ3_2nn2fp14FriendPresencePCUiUi) { ret(c, kFail); }
HLE(nn_fp, ResultToErrorCode__Q2_2nn2fpFQ2_2nn6Result) { ret(c, 0); }
HLE(nn_fp, SetNotificationHandler__Q2_2nn2fpFUiPFQ3_2nn2fp16NotificationTypeUiPv_vPv) { ret(c, 0); }

HLE(sysapp, _SYSGetSystemApplicationTitleId) { ret64(c, 0); }

// sockets: byte order helpers are real, everything that needs a network fails
HLE(nsysnet, ntohl) {}  // the guest is big-endian
HLE(nsysnet, ntohs) { ret(c, arg(c, 0) & 0xFFFF); }
HLE(nsysnet, socket) { ret(c, (uint32_t)-1); }
HLE(nsysnet, socketclose) { ret(c, 0); }
HLE(nsysnet, socketlasterr) { ret(c, 6); }
HLE(nsysnet, accept) { ret(c, (uint32_t)-1); }
HLE(nsysnet, bind) { ret(c, (uint32_t)-1); }
HLE(nsysnet, connect) { ret(c, (uint32_t)-1); }
HLE(nsysnet, listen) { ret(c, (uint32_t)-1); }
HLE(nsysnet, recv) { ret(c, (uint32_t)-1); }
HLE(nsysnet, recvfrom) { ret(c, (uint32_t)-1); }
HLE(nsysnet, send) { ret(c, (uint32_t)-1); }
HLE(nsysnet, sendto) { ret(c, (uint32_t)-1); }
HLE(nsysnet, select) { ret(c, 0); }
HLE(nsysnet, setsockopt) { ret(c, (uint32_t)-1); }
HLE(nsysnet, getsockopt) { ret(c, (uint32_t)-1); }
HLE(nsysnet, gethostbyname) { ret(c, 0); }
HLE(nsysnet, inet_aton) { ret(c, 0); }
HLE(nsysnet, inet_ntoa) {
    static uint32_t buf = 0;
    if (!buf) { buf = mem::runtime_alloc(16); mem::write_cstr(buf, "0.0.0.0", 16); }
    ret(c, buf);
}
HLE(nsysnet, set_resolver_allocator) { ret(c, 0); }
HLE(nsysnet, NSSLCreateContext) { ret(c, (uint32_t)-1); }
HLE(nsysnet, NSSLDestroyContext) { ret(c, 0); }
HLE(nsysnet, NSSLAddServerPKIGroups) { ret(c, (uint32_t)-1); }

HLE(nlibcurl, curl_easy_init) { ret(c, 0); }
HLE(nlibcurl, curl_easy_cleanup) {}
HLE(nlibcurl, curl_easy_setopt) { ret(c, 2); }      // CURLE_FAILED_INIT
HLE(nlibcurl, curl_easy_getinfo) { ret(c, 2); }
HLE(nlibcurl, curl_easy_strerror) {
    static uint32_t s = 0;
    if (!s) { s = mem::runtime_alloc(16); mem::write_cstr(s, "offline", 16); }
    ret(c, s);
}
// a multi handle that never has any transfer
HLE(nlibcurl, curl_multi_init) { static uint32_t h = mem::runtime_alloc(16); ret(c, h); }
HLE(nlibcurl, curl_multi_cleanup) { ret(c, 0); }
HLE(nlibcurl, curl_multi_add_handle) { ret(c, 2); }  // CURLM_BAD_EASY_HANDLE
HLE(nlibcurl, curl_multi_remove_handle) { ret(c, 0); }
HLE(nlibcurl, curl_multi_perform) { if (arg(c, 1)) st32(arg(c, 1), 0); ret(c, 0); }
HLE(nlibcurl, curl_multi_info_read) { if (arg(c, 1)) st32(arg(c, 1), 0); ret(c, 0); }
HLE(nlibcurl, curl_slist_append) { ret(c, 0); }
HLE(nlibcurl, curl_slist_free_all) {}
HLE(nlibcurl, curl_version_info) { static uint32_t v = mem::runtime_alloc(0x40); ret(c, v); }

// ---------------------------------------------------------------- controllers
HLE(vpad, VPADSetAccParam) {}
HLE(padscore, KPADInit) {}
extern "C" void imp_padscore_KPADReadEx(Cpu* c);
HLE(padscore, KPADRead) {  // (chan, buf, count): KPADReadEx without the error result
    c->r[6] = 0;
    imp_padscore_KPADReadEx(c);
}
HLE(padscore, KPADDisableDPD) {}
HLE(padscore, KPADEnableDPD) {}
HLE(padscore, KPADSetAccParam) {}
HLE(padscore, KPADSetConnectCallback) { ret(c, 0); }

// ---------------------------------------------------------------- AXFX: reverb without a host effect
HLE(snd_user, AXFXSetHooks) {}
HLE(snd_user, AXFXMultiChReverbShutdown) {}
