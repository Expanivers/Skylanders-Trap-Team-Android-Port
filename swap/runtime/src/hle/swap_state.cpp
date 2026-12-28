// Save states for Trap Team. Freezing and the thread / heap / file / audio / GX2 sections are those of the
// Wind Waker runtime (threads.cpp, savestate.cpp: read the comment there); this file replaces its slots.
//
// A state also fits a later run: the level it was made in is loaded first ("Change Level", docs/GAME.md chapter 3),
// then the state takes its place. The host call stacks of the guest threads are not saved: for every thread of the
// state there must be one that waits at the same place, reached over the same calls (threads_ss_check). Otherwise
// loading is refused, and a refused load has changed nothing.
//
// Never while a level is released or loaded, a film plays, the game writes its save, or a tag is written (zone, calm).
//
// Guest memory (1 GB) is compressed straight from the frozen game, without a copy: a phone kills apps that
// suddenly need a second gigabyte. Loading reads and verifies the whole file before anything is touched, and
// first copies the game's save files and the figures to <states>/swap/backup (the last five are kept): the
// portal's figures go back to what they were in the state, and the game's next save overwrites a newer one.
//
// Tests: WWHD_STATE_SAVE_AT=<TV frame>:<slot>[,...]   WWHD_STATE_LOAD_AT=<TV frame>:<slot>[,...]
//        WWHD_STATE_PROBE=<n>  every n game frames: can the game be frozen, and which threads prevent it
//        WWHD_STATE_DIR=<folder>
#include "swap_state.h"

#include <lz4.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <thread>
#include <unordered_map>
#include <vector>

#include "../overlay/lang.h"
#include "../platform/host.h"
#include "../rumble.h"
#include "../runtime.h"
#include "../savestate.h"
#include "portal.h"
#include "quick_start.h"
#include "dialog_skip.h"
#include "script.h"
#include "villain_cheat.h"
#include "../input.h"
#ifdef __ANDROID__
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace render { uint64_t frame_count(); }
namespace ss { extern uint32_t (*snap_reader)(uint32_t); }  // savestate.cpp: memory of the state being checked

bool threads_ss_save(ss::Writer& w, std::string& why);
bool threads_ss_check(ss::Reader r, std::string& why);
void threads_ss_load(ss::Reader& r);
void threads_ss_targets(ss::Reader r);
bool swap_go_to_level(Cpu* c, const std::string& map);  // swap_levels.cpp
bool swap_threads_idle(std::string& why, bool drained);  // threads.cpp, our additions
void swap_threads_save(ss::Writer& w);
void swap_threads_load(ss::Reader& r);
void mem_ss_save(ss::Writer& w);
bool mem_ss_check(ss::Reader r, std::string& why);
void mem_ss_load(ss::Reader& r);
void fs_ss_save(ss::Writer& w);
void fs_ss_load(ss::Reader& r);
bool swap_fs_writing();  // fs.cpp: a file is open for writing
void ax_ss_save(ss::Writer& w);
bool ax_ss_check(ss::Reader r, std::string& why);
void ax_ss_load(ss::Reader& r);
void gx2_ss_drain();
void gx2_ss_save(ss::Writer& w);
bool gx2_ss_check(ss::Reader r, std::string& why);
void gx2_ss_load(ss::Reader& r);
void swap_gx2_save(ss::Writer& w);  // gx2_core.cpp: display lists being recorded
bool swap_gx2_check(ss::Reader r, std::string& why);
void swap_gx2_load(ss::Reader& r);

namespace {
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
double ms_since(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }

constexpr uint32_t kFrameFn = 0x02006C28;  // tfbCafeApplication::frame (main thread); swap_levels.cpp has it already, we come before it
constexpr uint32_t kSwitcher = 0x1015B8F0, kLoadingFile = 0x1015A980;  // SwitchLevelMessage, loadContext::_loadingFileName
constexpr uint32_t kSaveItem = 0x101C440C;  // tickSaveGame's file job, 0: none
constexpr uint32_t kBlock = 1u << 20, kPage = 4096;
constexpr int kAttempts = 90;  // one per frame

struct Header {
    char magic[8];  // "TRAPSTA1"
    uint32_t size, blocks;
    uint64_t session, sections, sections_hash, table_hash;
    int64_t when;
    char level[64];
};
struct BlockRec {
    uint32_t addr, raw, packed, pad;  // packed: 0 all zero, == raw stored
    uint64_t hash;
};
struct Block {
    BlockRec r{};
    std::unique_ptr<uint8_t[]> data;
};
enum Section { kThreads, kThreadsSwap, kHeaps, kFiles, kAudio, kGx2, kGx2Swap, kPortal, kSections };
struct Image {
    Header h{};
    std::vector<uint8_t> sections;  // kSections times {u64 size, bytes}
    std::vector<Block> blocks;      // by address
    std::vector<size_t> loose;      // blocks only copied while the game stood still: pack_loose() before writing
    int slot = 0;
    size_t bytes() const {
        size_t n = sizeof h + sections.size() + blocks.size() * sizeof(BlockRec);
        for (const Block& b : blocks) n += b.r.packed;
        return n;
    }
    ss::Reader section(int k) const {
        ss::Reader r(sections.data(), sections.size());
        for (int i = 0;; i++) {
            const uint64_t n = r.u64();
            if (!r.ok || (uint64_t)(r.e - r.p) < n) return ss::Reader(nullptr, 0);
            if (i == k) return ss::Reader(r.p, (size_t)n);
            r.p += n;
        }
    }
};

// What a state must have in common with the running app. The game starts its lasting threads and allocates in the same
// order at every start, so that a state fits a later run too (threads_ss_check makes sure of the threads).
// Count this up when something changes what the sections contain or what the runtime allocates for the game.
constexpr uint64_t kFormat = 3;
uint64_t g_session = 0;  // swap_state_init
uint64_t make_session() {
#ifdef __ANDROID__
    const uint64_t platform = 1;
#else
    const uint64_t platform = 0;
#endif
    return kFormat << 16 | (uint64_t)quick_start::language() << 8 | platform;  // the language's texts lie in the memory too
}

std::mutex g_m;  // the following
swap_state::Info g_info[swap_state::kAuto + 1];
std::string g_message;
Clock::time_point g_message_time;
std::shared_ptr<Image> g_ready;  // read and verified, waits for the frame boundary

std::atomic<bool> g_enabled{false}, g_busy{false};
std::atomic<int> g_save{0};
int g_attempts = 0;  // main guest thread
std::string g_why;     // main guest thread: why the last attempt failed
std::atomic<int> g_auto_minutes{0};     // 0: no automatic saves
std::atomic<int64_t> g_played_ms{0};    // in levels and in the town, since the last state was saved or loaded
std::atomic<bool> g_skip_films{false}, g_movie{false};
bool is_menu(const std::string& level) { return level.empty() || level == "level/Title" || level == "Title_Load" || level == "Credits_Load"; }
double g_frozen_ms = 0;
PpcFunc g_next = nullptr;

void say(const std::string& s, bool log = true) {
    if (log) LOG("[state] %s", s.c_str());
    std::lock_guard<std::mutex> lk(g_m);
    g_message = s;
    g_message_time = Clock::now();
}
std::string slot_name(int slot) { return slot == swap_state::kAuto ? lang::tr("Automatisch", "Automatic") : lang::tr("Platz ", "Slot ") + std::to_string(slot); }
std::atomic<bool> g_auto_run{false};  // the save being made was not asked for: only its success is shown
void drop_prepared();
void finish(const std::string& s, bool good = false) {
    drop_prepared();
    if (g_auto_run.exchange(false) && !good) LOG("[state] %s", s.c_str());
    else say(s);
    g_attempts = 0;
    g_busy = false;
}

std::string dir() { return ss::states_dir() + "/swap"; }
std::string slot_path(int slot) { return dir() + "/slot" + std::to_string(slot) + ".sfs"; }

uint64_t hash(const void* data, size_t n) {
    const uint8_t* p = (const uint8_t*)data;
    uint64_t h = 0x9E3779B97F4A7C15ull ^ n;
    auto mix = [&](uint64_t v) { h = (h ^ v) * 0xFF51AFD7ED558CCDull; h ^= h >> 32; };
    for (; n >= 8; p += 8, n -= 8) { uint64_t v; memcpy(&v, p, 8); mix(v); }
    uint64_t v = 0;
    memcpy(&v, p, n);
    mix(v);
    return h;
}
bool all_zero(const uint8_t* p, size_t n) {  // n: a multiple of 8
    for (size_t i = 0; i < n; i += 8) { uint64_t v; memcpy(&v, p + i, 8); if (v) return false; }
    return true;
}

// fn(index) for 0..n-1 on several host threads; false if one failed
bool parallel(size_t n, const std::function<bool(size_t, std::vector<uint8_t>&)>& fn, unsigned threads = 8, bool background = false) {
    std::atomic<size_t> next{0};
    std::atomic<bool> ok{true};
    auto work = [&] {
#ifdef __ANDROID__
        if (background) setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);
#endif
        try {
            std::vector<uint8_t> scratch(LZ4_COMPRESSBOUND(kBlock));
            for (size_t i; ok && (i = next++) < n;)
                if (!fn(i, scratch)) ok = false;
        } catch (const std::exception&) { ok = false; }
    };
    std::vector<std::thread> pool;
    try {
        for (unsigned t = std::clamp(std::thread::hardware_concurrency(), 1u, threads); t > 1; t--) pool.emplace_back(work);
    } catch (const std::exception&) {}
    work();
    for (std::thread& t : pool) t.join();
    return ok;
}

uint64_t available_memory() {
#ifdef _WIN32
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof m;
    return GlobalMemoryStatusEx(&m) ? m.ullAvailPhys : ~0ull;
#else
    uint64_t kb = 0;
    if (FILE* f = fopen("/proc/meminfo", "r")) {
        char line[128];
        unsigned long long v;
        while (fgets(line, sizeof line, f))
            if (sscanf(line, "MemAvailable: %llu", &v) == 1) kb = v;
        fclose(f);
    }
    return kb ? kb << 10 : ~0ull;
#endif
}

// ---------------------------------------------------------------- the level (zone) being played
struct Zone {
    bool loaded = false;  // nothing is being loaded or released, and no film plays
    bool title = false;   // the title screen is there (not the legal text and the films before it)
    bool movie = false;
    bool scene = false;   // a cutscene or a conversation
    std::string name;     // as "Change Level" wants it; empty: the game is not that far yet
};
struct Scripts {  // the script variables may be looked at
    Scripts(Cpu* c) { script::begin(c); }
    ~Scripts() { script::end(); }
};
Zone zone(Cpu* c) {
    Zone z;
    const uint32_t switcher = ld32(kSwitcher), request = switcher ? ld32(switcher + 8) : 0;
    const Scripts guard(c);
    if (script::purging() || !script::ready()) return z;
    const script::Obj level = script::follow(script::path("level progression data.current level load request"));
    if (!level) return z;
    z.name = script::name(level).substr(0, 60);
    z.movie = script::number("UI Systems.movie playing") > 0;
    z.loaded = !request && !ld32(kLoadingFile) && !z.movie && !script::number("Loading Level") && !script::follow(script::path("Change Level"));
    z.scene = script::number("Cutscene State") > 0 || script::follow(script::path("UI Systems.current dialogue ui"));
    if (z.loaded && is_menu(z.name)) {
        z.title = script::count(script::path("menu control data.current menus")) > 0;
        for (script::Obj a : script::actors("Title_Mein.ai")) z.title |= script::follow(script::local(a, "title_actor")) != 0;
    }
    return z;
}

// ---------------------------------------------------------------- memory
std::vector<Block> layout() {
    const uint32_t top = (mem::runtime_top() + 0xFFFF) & ~0xFFFFu;
    const std::pair<uint32_t, uint32_t> regions[] = {{mem::kMem2Start, mem::kMem2End - mem::kMem2Start},
                                                     {mem::kRuntimeStart, top - mem::kRuntimeStart},
                                                     {mem::kFixedStart, mem::kFixedSize},
                                                     {mem::kFgBucket, mem::kFgBucketSize},
                                                     {mem::kMem1, mem::kMem1Size}};
    std::vector<Block> v;
    for (auto [base, size] : regions)
        for (uint32_t off = 0; off < size; off += kBlock) {
            Block b;
            b.r.addr = base + off;
            b.r.raw = std::min(kBlock, size - off);
            v.push_back(std::move(b));
        }
    std::sort(v.begin(), v.end(), [](const Block& a, const Block& b) { return a.r.addr < b.r.addr; });
    return v;
}

void pack(Block& b, const uint8_t* p, std::vector<uint8_t>& scratch) {
    const int n = LZ4_compress_default((const char*)p, (char*)scratch.data(), (int)b.r.raw, (int)scratch.size());
    const bool stored = n <= 0 || (uint32_t)n >= b.r.raw;
    b.r.packed = stored ? b.r.raw : (uint32_t)n;
    b.data.reset(new uint8_t[b.r.packed]);
    memcpy(b.data.get(), stored ? p : scratch.data(), b.r.packed);
    b.r.hash = hash(b.data.get(), b.r.packed);
}

// Automatic states: the memory is packed while the game goes on. Then the game only has to stop for comparing it and
// for packing what has changed since. Every block is copied first: its fingerprint is that of the bytes packed.
struct Prepared {
    std::unordered_map<uint32_t, std::pair<uint64_t, Block>> blocks;  // by address: fingerprint of the raw bytes, block
};
std::shared_ptr<Prepared> g_prepared;        // main guest thread takes it when g_preparing is 2
Clock::time_point g_prepared_at{};
std::atomic<int> g_preparing{0};             // 0 no, 1 at work, 2 done
size_t g_reused = 0, g_packed_now = 0;       // of the last capture, for the log

uint64_t fingerprint(const uint8_t* p, size_t n) {  // n: a multiple of 32
    uint64_t h[4] = {0x9E3779B97F4A7C15ull, 0xC2B2AE3D27D4EB4Full, 0x165667B19E3779F9ull, 0xD6E8FEB86659FD93ull};
    for (size_t i = 0; i < n; i += 32) {
        uint64_t v[4];
        memcpy(v, p + i, 32);
        for (int k = 0; k < 4; k++) { h[k] = (h[k] ^ v[k]) * 0xFF51AFD7ED558CCDull; h[k] ^= h[k] >> 32; }
    }
    return hash(h, sizeof h);
}

// finish() runs on the writing thread after a save that worked, and on the main guest thread otherwise; g_save is 0 by then
void drop_prepared() {
    if (g_preparing != 2) return;
    g_prepared.reset();
    g_preparing = 0;
}

void prepare() {
    g_preparing = 1;
    std::thread([] {
        const auto t = Clock::now();
        auto pre = std::make_shared<Prepared>();
        std::vector<Block> v = layout();
        std::vector<uint64_t> prints(v.size());
        const bool ok = parallel(v.size(), [&](size_t i, std::vector<uint8_t>& scratch) {
            thread_local std::vector<uint8_t> copy;
            copy.resize(kBlock);
            memcpy(copy.data(), mem::ptr(v[i].r.addr), v[i].r.raw);
            if (all_zero(copy.data(), v[i].r.raw)) return true;
            prints[i] = fingerprint(copy.data(), v[i].r.raw);
            pack(v[i], copy.data(), scratch);
            return true;
        }, 3, true);
        if (ok)
            for (size_t i = 0; i < v.size(); i++)
                if (v[i].r.packed) pre->blocks.emplace(v[i].r.addr, std::make_pair(prints[i], std::move(v[i])));
        LOG("[state] prepared %zu blocks in %.0f ms", pre->blocks.size(), ms_since(t));
        g_prepared = std::move(pre);
        g_prepared_at = t;
        g_preparing = 2;
    }).detach();
}

constexpr size_t kLoose = 160;  // MB at most that wait unpacked for the writing thread
bool pack_loose(Image& im) {
    return parallel(im.loose.size(), [&](size_t i, std::vector<uint8_t>& scratch) {
        Block& b = im.blocks[im.loose[i]];
        const std::unique_ptr<uint8_t[]> raw = std::move(b.data);
        pack(b, raw.get(), scratch);
        return true;
    }, 3, true);
}

bool capture(Image& im) {
    im.blocks = layout();
    std::atomic<size_t> reused{0}, packed{0};
    std::array<size_t, kLoose> loose{};
    Prepared* pre = g_prepared.get();
    const bool ok = parallel(im.blocks.size(), [&](size_t i, std::vector<uint8_t>& scratch) {
        Block& b = im.blocks[i];
        const uint8_t* p = mem::ptr(b.r.addr);
        if (all_zero(p, b.r.raw)) return true;
        if (pre)
            if (auto it = pre->blocks.find(b.r.addr); it != pre->blocks.end() && it->second.second.r.raw == b.r.raw &&
                it->second.first == fingerprint(p, b.r.raw)) {
                b = std::move(it->second.second);
                reused++;
                return true;
            }
        const size_t k = packed++;
        if (pre && k < kLoose) {  // a copy is enough for now, the game goes on sooner
            b.data.reset(new uint8_t[b.r.raw]);
            memcpy(b.data.get(), p, b.r.raw);
            b.r.packed = b.r.raw;
            loose[k] = i;
        } else {
            pack(b, p, scratch);
        }
        return true;
    });
    if (pre) im.loose.assign(loose.begin(), loose.begin() + std::min<size_t>(packed, kLoose));
    g_reused = reused;
    g_packed_now = packed;
    return ok;
}

bool unpack(const Block& b, uint8_t* out) {
    if (!b.r.packed) { memset(out, 0, b.r.raw); return true; }
    if (b.r.packed == b.r.raw) { memcpy(out, b.data.get(), b.r.raw); return true; }
    return LZ4_decompress_safe((const char*)b.data.get(), (char*)out, (int)b.r.packed, (int)b.r.raw) == (int)b.r.raw;
}

// only pages that differ are written: texture pages are write-protected (write_watch.h), each costs a fault
bool restore(const Image& im) {
    return parallel(im.blocks.size(), [&](size_t i, std::vector<uint8_t>& scratch) {
        const Block& b = im.blocks[i];
        uint8_t* p = mem::ptr(b.r.addr);
        if (!b.r.packed && all_zero(p, b.r.raw)) return true;
        if (!unpack(b, scratch.data())) return false;
        for (uint32_t o = 0; o < b.r.raw; o += kPage)
            if (memcmp(p + o, scratch.data() + o, kPage)) memcpy(p + o, scratch.data() + o, kPage);
        return true;
    });
}

// words of the state's memory while it is compared with the running game (the threads' stacks)
const Image* g_check = nullptr;
std::map<const Block*, std::vector<uint8_t>> g_check_blocks;
uint32_t state_word(uint32_t ea) {
    auto it = std::upper_bound(g_check->blocks.begin(), g_check->blocks.end(), ea, [](uint32_t a, const Block& b) { return a < b.r.addr; });
    if (it == g_check->blocks.begin()) return ld32(ea);
    const Block& b = *--it;
    if (ea - b.r.addr > b.r.raw - 4) return ld32(ea);  // not part of the state
    std::vector<uint8_t>& v = g_check_blocks[&b];
    if (v.empty()) {
        v.resize(b.r.raw);
        if (!unpack(b, v.data())) memset(v.data(), 0xFF, v.size());
    }
    uint32_t w;
    memcpy(&w, &v[ea - b.r.addr], 4);
    return __builtin_bswap32(w);
}

// ---------------------------------------------------------------- files
bool write_image(const Image& im, std::string& why) {
    std::error_code ec;
    fs::create_directories(dir(), ec);
    const fs::space_info space = fs::space(dir(), ec);
    if (!ec && space.available < im.bytes() + (256u << 20)) { why = lang::tr("zu wenig Speicherplatz", "not enough storage space"); return false; }
    why = lang::tr("die Datei l\xC3\xA4sst sich nicht schreiben", "the file cannot be written");
    const std::string tmp = slot_path(im.slot) + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    std::vector<BlockRec> table;
    for (const Block& b : im.blocks) table.push_back(b.r);
    Header h = im.h;
    h.table_hash = hash(table.data(), table.size() * sizeof(BlockRec));
    bool ok = fwrite(&h, sizeof h, 1, f) == 1 && fwrite(im.sections.data(), 1, im.sections.size(), f) == im.sections.size() &&
              fwrite(table.data(), sizeof(BlockRec), table.size(), f) == table.size();
    for (const Block& b : im.blocks)
        if (ok && b.r.packed) ok = fwrite(b.data.get(), 1, b.r.packed, f) == b.r.packed;
    ok = fclose(f) == 0 && ok;
    if (ok) ok = host::replace_file(tmp, slot_path(im.slot));
    if (!ok) remove(tmp.c_str());
    return ok;
}

bool read_header(FILE* f, Header& h) {
    return fread(&h, sizeof h, 1, f) == 1 && !memcmp(h.magic, "TRAPSTA1", 8) && h.size == sizeof h;
}

std::shared_ptr<Image> read_image(int slot, std::string& why) {
    const std::unique_ptr<FILE, int (*)(FILE*)> f(fopen(slot_path(slot).c_str(), "rb"), fclose);
    why = lang::tr("leer", "empty");
    if (!f) return nullptr;
    auto im = std::make_shared<Image>();
    im->slot = slot;
    why = lang::tr("die Datei ist besch\xC3\xA4" "digt", "the file is damaged");
    if (!read_header(f.get(), im->h)) return nullptr;
    if (im->h.session != g_session) {
        why = lang::tr("der Stand stammt von einer anderen Version der App und passt nicht mehr", "the state is from another version of the app and no longer fits");
        return nullptr;
    }
    std::error_code ec;
    const uint64_t size = fs::file_size(slot_path(slot), ec);
    if (ec || im->h.sections > size || im->h.blocks > 4096) return nullptr;
    if (available_memory() < size + (300u << 20)) { why = lang::tr("zu wenig Arbeitsspeicher frei", "not enough free memory"); return nullptr; }
    im->sections.resize((size_t)im->h.sections);
    std::vector<BlockRec> table(im->h.blocks);
    if (fread(im->sections.data(), 1, im->sections.size(), f.get()) != im->sections.size() ||
        fread(table.data(), sizeof(BlockRec), table.size(), f.get()) != table.size() ||
        hash(im->sections.data(), im->sections.size()) != im->h.sections_hash ||
        hash(table.data(), table.size() * sizeof(BlockRec)) != im->h.table_hash)
        return nullptr;
    im->blocks.resize(table.size());
    for (size_t i = 0; i < table.size(); i++) {
        Block& b = im->blocks[i];
        b.r = table[i];
        if (!b.r.packed) continue;
        b.data.reset(new uint8_t[b.r.packed]);
        if (fread(b.data.get(), 1, b.r.packed, f.get()) != b.r.packed) return nullptr;
    }
    // every block is unpacked once here, so that nothing can fail half way through the restore
    if (!parallel(im->blocks.size(), [&](size_t i, std::vector<uint8_t>& scratch) {
            const Block& b = im->blocks[i];
            return !b.r.packed || (hash(b.data.get(), b.r.packed) == b.r.hash && unpack(b, scratch.data()));
        }))
        return nullptr;
    return im;
}

swap_state::Info describe(const Header& h, uint64_t bytes) {
    swap_state::Info i;
    i.used = true;
    i.usable = h.session == g_session && !is_menu(std::string(h.level, strnlen(h.level, sizeof h.level)));
    i.level.assign(h.level, strnlen(h.level, sizeof h.level));
    i.mb = bytes / 1048576.0;
    i.time = h.when;
    const time_t t = (time_t)h.when;
    struct tm tmv{};
#ifdef _WIN32
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
    char buf[32];
    strftime(buf, sizeof buf, "%d.%m. %H:%M", &tmv);
    i.when = buf;
    return i;
}

// states of an earlier run: only their header stays (for the menu), the rest is some hundred MB of no use
void scan_old() {
    for (int s = 1; s <= swap_state::kAuto; s++) {
        std::error_code ec;
        fs::remove(slot_path(s) + ".tmp", ec);
        FILE* f = fopen(slot_path(s).c_str(), "rb");
        if (!f) continue;
        Header h{};
        const bool ok = read_header(f, h);
        fclose(f);
        if (!ok) continue;
        const uint64_t bytes = fs::file_size(slot_path(s), ec);
        if (h.session >> 16 != kFormat) fs::resize_file(slot_path(s), sizeof h, ec);
        std::lock_guard<std::mutex> lk(g_m);
        g_info[s] = describe(h, h.session >> 16 == kFormat ? bytes : sizeof h);
    }
}

bool backup_saves() {
    char name[32];
    const time_t t = time(nullptr);
    struct tm tmv{};
#ifdef _WIN32
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
    strftime(name, sizeof name, "%Y%m%d-%H%M%S", &tmv);
    const fs::path root = fs::path(dir()) / "backup";
    std::error_code ec;
    fs::create_directories(root / name, ec);
    if (ec) return false;
    for (const char* d : {"user", "common", "portal"}) {
        const fs::path from = fs::path(config::save_dir) / d;
        if (!fs::exists(from, ec)) continue;
        fs::copy(from, root / name / d, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
        if (ec) return false;
    }
    std::vector<fs::path> all;
    for (auto& e : fs::directory_iterator(root, ec)) all.push_back(e.path());
    std::sort(all.begin(), all.end());
    for (size_t i = 0; i + 5 < all.size(); i++) fs::remove_all(all[i], ec);
    return true;
}

// ---------------------------------------------------------------- at the frame boundary
struct Freeze {  // every way out lets the game continue
    bool ok;
    std::string busy;
    Clock::time_point t0 = Clock::now();
    Freeze(int entry_mode, int entry_after_ms) { ok = threads::quiesce(60, busy, entry_mode, entry_after_ms); }
    ~Freeze() { threads::thaw(); g_frozen_ms = ms_since(t0); }
};

// Something is on its way to a file. The state itself would be whole, but loading it would open, close or overwrite
// files in the middle, and what is left behind would be half a save or half a tag.
bool writing(std::string& why) {
    if (swap_fs_writing()) { why = "a file is being written"; return true; }
    if (ld32(kSaveItem)) { why = "the game saves"; return true; }
    if (portal::writing()) { why = "a figure's tag is being written"; return true; }
    return false;
}

// can this moment be saved / left? (frozen)
bool quiet(std::string& why, bool drained = false) {
    if (writing(why)) return false;
    return swap_threads_idle(why, drained);
}

std::shared_ptr<Image> try_save(int slot, const Zone& z, std::string& why, bool& give_up) {
    Freeze fr(1, 8);
    if (!fr.ok) { why = "busy:" + fr.busy; return nullptr; }
    if (!quiet(why, g_attempts < (slot == swap_state::kAuto ? 3 : 20))) return nullptr;
    gx2_ss_drain();
    ss::Writer w[kSections];
    if (!threads_ss_save(w[kThreads], why)) return nullptr;
    swap_threads_save(w[kThreadsSwap]);
    mem_ss_save(w[kHeaps]);
    fs_ss_save(w[kFiles]);
    ax_ss_save(w[kAudio]);
    gx2_ss_save(w[kGx2]);
    swap_gx2_save(w[kGx2Swap]);
    portal::ss_save(w[kPortal]);
    villain_cheat::ss_save(w[kPortal]);
    auto im = std::make_shared<Image>();
    im->slot = slot;
    ss::Writer all;
    for (ss::Writer& s : w) { all.u64(s.b.size()); all.bytes(s.b.data(), s.b.size()); }
    im->sections = std::move(all.b);
    if (!capture(*im)) { why = "out of memory"; give_up = true; return nullptr; }
    Header& h = im->h;
    memcpy(h.magic, "TRAPSTA1", 8);
    h.size = sizeof h;
    h.blocks = (uint32_t)im->blocks.size();
    h.session = g_session;
    h.sections = im->sections.size();
    h.sections_hash = hash(im->sections.data(), im->sections.size());
    h.when = (int64_t)time(nullptr);
    snprintf(h.level, sizeof h.level, "%s", z.name.c_str());
    return im;
}

void do_save(Cpu* c, int slot) {
    if (slot == swap_state::kAuto && g_preparing == 1) return;  // before every way out: finish() drops what was prepared
    const Zone z = zone(c);
    // A figure or a villain that is being loaded takes a second or two: wait for it. A film or a level takes longer.
    static Clock::time_point loading_since{};
    if (z.loaded) loading_since = {};
    else if (loading_since == Clock::time_point{}) loading_since = Clock::now();
    if (!z.loaded && !z.movie && ms_since(loading_since) < 5000) return;
    loading_since = {};
    if (!z.loaded) { g_save = 0; finish(slot_name(slot) + lang::tr(": w\xC3\xA4hrend des Ladens nicht m\xC3\xB6glich", ": not possible while loading")); return; }
    if (is_menu(z.name)) { g_save = 0; finish(slot_name(slot) + lang::tr(": geht nur in einem Level oder in der Stadt", ": only possible in a level or in the town")); return; }
    if (g_attempts == 0 && available_memory() < (900ull << 20)) {
        g_save = 0;
        finish(slot_name(slot) + lang::tr(": zu wenig Arbeitsspeicher frei", ": not enough free memory"));
        return;
    }
    // Every try stops the game for some milliseconds. While the game saves itself (up to some seconds) none can work, so
    // nothing is tried; and an automatic state, which nobody waits for, makes a pause after a few tries.
    const bool automatic = slot == swap_state::kAuto;
    static int waited = 0, pause = 0;
    std::string why;
    if (writing(why) && ++waited < 600) return;
    if (automatic && g_preparing == 0) { prepare(); return; }
    if (automatic && pause > 0) { pause--; return; }
    if (automatic && ms_since(g_prepared_at) > 3000) { drop_prepared(); prepare(); return; }  // too much has changed since
    bool give_up = false;
    std::shared_ptr<Image> im;
    // the main thread stays here meanwhile, so that the others finish what they were given (as in do_load)
    for (int i = 0; i < (automatic ? 8 : 12) && !im && !give_up; i++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
        why.clear();
        im = try_save(slot, z, why, give_up);
    }
    if (!im) {
        if (g_attempts % 10 == 0) LOG("[state] slot %d, attempt %d: %s", slot, g_attempts + 1, why.c_str());
        // the game is saving itself: that ends, wait up to about 20 s
        if (!give_up && ++g_attempts < (automatic ? 12 : kAttempts)) { pause = automatic ? 25 : 0; return; }
        waited = pause = 0;
        LOG("[state] slot %d not saved: %s", slot, why.c_str());
        g_save = 0;
        finish(slot_name(slot) + lang::tr(": nicht gespeichert, das Spiel war gerade besch\xC3\xA4" "ftigt", ": not saved, the game was busy"));
        return;
    }
    waited = pause = 0;
    LOG("[state] slot %d: %s, %.0f MB, game stopped for %.0f ms, attempt %d, %zu blocks prepared, %zu new", slot, z.name.c_str(),
        im->bytes() / 1048576.0, g_frozen_ms, g_attempts + 1, g_reused, g_packed_now);
    g_save = 0;
    std::thread([im] {  // g_busy stays set until the file is there
        const auto t = Clock::now();
        std::string why;
        const bool ok = (pack_loose(*im) || (why = "out of memory", false)) && write_image(*im, why);
        if (ok) {
            std::lock_guard<std::mutex> lk(g_m);
            g_info[im->slot] = describe(im->h, im->bytes());
        }
        LOG("[state] slot %d: file %s in %.0f ms", im->slot, ok ? "written" : "NOT written", ms_since(t));
        finish(ok ? slot_name(im->slot) + lang::tr(" gespeichert", " saved") : slot_name(im->slot) + lang::tr(": nicht gespeichert, ", ": not saved, ") + why, ok);
        if (ok) g_played_ms = 0;
    }).detach();
}

// true: loaded. False with final: no use trying again
bool try_load(const Image& im, std::string& why, bool& final) {
    threads_ss_targets(im.section(kThreads));
    Freeze fr(2, 0);
    if (!fr.ok) { why = "busy:" + fr.busy; return false; }
    if (!quiet(why)) return false;
    gx2_ss_drain();
    g_check = &im;
    ss::snap_reader = state_word;
    const bool fits = mem_ss_check(im.section(kHeaps), why) && ax_ss_check(im.section(kAudio), why) && gx2_ss_check(im.section(kGx2), why) &&
                      threads_ss_check(im.section(kThreads), why) && swap_gx2_check(im.section(kGx2Swap), why);
    ss::snap_reader = nullptr;
    g_check = nullptr;
    g_check_blocks.clear();
    if (!fits) return false;
    if (!backup_saves()) { why = "backup"; final = true; return false; }
    // nothing has been changed up to here; from here on nothing may fail
    if (!restore(im)) fatal("[state] slot %d: restoring the memory failed half way", im.slot);
    ss::Reader r = im.section(kHeaps);
    mem_ss_load(r);
    r = im.section(kFiles);
    fs_ss_load(r);
    r = im.section(kAudio);
    ax_ss_load(r);
    r = im.section(kGx2);
    gx2_ss_load(r);
    r = im.section(kGx2Swap);
    swap_gx2_load(r);
    r = im.section(kPortal);
    portal::ss_load(r);
    if (r.ok && !r.at_end()) villain_cheat::ss_load(r);
    else villain_cheat::ss_reset();
    rumble::reset();
    r = im.section(kThreads);
    threads_ss_load(r);
    r = im.section(kThreadsSwap);
    swap_threads_load(r);  // last: wakes the waiting threads, which look at their conditions again after the thaw
    return true;
}

void do_load(Cpu* c, const std::shared_ptr<Image>& im) {
    // The level has to be there first: after a new start, or when another one was loaded since. The state then
    // replaces it. The level is loaded anew too if the threads of this visit do not fit.
    static bool traveled = false, arrived = false, waiting = false;
    static int settled = 0;
    static Clock::time_point since;
    const std::string level(im->h.level, strnlen(im->h.level, sizeof im->h.level));
    const Zone z = zone(c);
    auto travel = [&] {
        traveled = swap_go_to_level(c, level);
        arrived = false;
        settled = 0;
        since = Clock::now();
        g_attempts = 0;
        return traveled;
    };
    if (g_attempts == 0 && !traveled && (!z.loaded || z.name != level)) {
        // the start's legal text and films, or another level on its way: they end first
        if (!waiting) {
            waiting = true;
            since = Clock::now();
            say(slot_name(im->slot) + lang::tr(": Level wird geladen \xE2\x80\xA6", ": loading the level \xE2\x80\xA6"));
        }
        g_skip_films = true;
        const bool can = z.loaded && (!is_menu(z.name) || z.title);  // during the legal text the renderer would crash
        if (!can && ms_since(since) < 120000) return;
        if (!can || !travel()) {
            waiting = g_skip_films = false;
            {
                std::lock_guard<std::mutex> lk(g_m);
                g_ready.reset();
            }
            finish(slot_name(im->slot) + lang::tr(": das Level l\xC3\xA4sst sich gerade nicht laden", ": the level cannot be loaded right now"));
            return;
        }
    }
    waiting = false;
    if (traveled) {
        say(slot_name(im->slot) + lang::tr(": Level wird geladen \xE2\x80\xA6", ": loading the level \xE2\x80\xA6"), false);
        // first the old level is still there; then the new one needs a moment
        settled = z.loaded && z.name == level ? settled + 1 : 0;
        if (!z.loaded || z.name != level) arrived = true;
        static const int wait = getenv("WWHD_STATE_WAIT") ? atoi(getenv("WWHD_STATE_WAIT")) : 60;
        if ((!arrived || settled < wait) && ms_since(since) < 120000) return;
        if (settled > wait && settled % 4 == 0) return;  // let the game itself go on as well
    }
    std::string why;
    bool final = false;
    // The main thread stays here, so that the threads it gave work to finish and wait for the next picture, always at
    // the same place.
    static std::map<std::string, int> reasons;
    bool ok = false;
    const auto began = Clock::now();
    if (!z.loaded) why = "a level is being loaded";
    else if (writing(why)) {}
    else
        for (int i = 0; i < 40 && !ok && !final && ms_since(began) < 120; i++) {
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
            why.clear();
            ok = try_load(*im, why, final);
            if (ok) break;
            reasons[why.substr(0, 200)]++;
            if (i > 8 && why.find(" now") != std::string::npos && why.find("waits on") != std::string::npos) break;  // the other of two pictures
        }
    if (ok || final || g_attempts % 60 == 59) {
        for (auto& [w, n] : reasons) LOG("[state]   %d x %s", n, w.c_str());
        reasons.clear();
    }
    if (!ok && !final && ++g_attempts < (traveled ? 240 : 40)) { g_why = why; return; }
    if (!ok && !final && !traveled && z.loaded && travel()) return;
    traveled = false;
    g_skip_films = false;
    if (ok) {
        script::forget();
        g_played_ms = 0;
        LOG("[state] slot %d loaded, game stopped for %.0f ms, attempt %d", im->slot, g_frozen_ms, g_attempts + 1);
    } else {
        LOG("[state] slot %d not loaded: %s", im->slot, why.c_str());
    }
    {
        std::lock_guard<std::mutex> lk(g_m);
        g_ready.reset();
    }
    // threads_ss_check: a thread of the state is gone, or there is a new one
    const bool other_threads = why.find("does not exist") != std::string::npos || why.find("was created after") != std::string::npos ||
                               why.find("in the save, exited now") != std::string::npos || why.find("exited in the save") != std::string::npos ||
                               why.find("not started") != std::string::npos;
    finish(ok              ? slot_name(im->slot) + lang::tr(" geladen", " loaded")
           : final         ? slot_name(im->slot) + lang::tr(": nicht geladen, die Spielst\xC3\xA4nde lie\xC3\x9F" "en sich nicht sichern", ": not loaded, the saved games could not be backed up")
           : why.find("the game saves") != std::string::npos || why.find("being written") != std::string::npos ? slot_name(im->slot) + lang::tr(": das Spiel speichert gerade selbst, bitte gleich noch einmal", ": the game itself is saving, please try again in a moment")
           : other_threads ? slot_name(im->slot) + lang::tr(": passt nicht mehr (seitdem wurde ein Level geladen)", ": no longer fits (a level has been loaded since)")
                           : slot_name(im->slot) + lang::tr(": im Moment nicht m\xC3\xB6glich, bitte noch einmal versuchen", ": not possible right now, please try again"));
}

void probe(Cpu* c) {
    static const int every = getenv("WWHD_STATE_PROBE") ? std::max(1, atoi(getenv("WWHD_STATE_PROBE"))) : 0;
    static int n = 0, tries = 0, good = 0;
    if (!every || ++n % every) return;
    const Zone z = zone(c);
    std::string why;
    {
        Freeze fr(1, 8);
        if (!fr.ok) why = "busy:" + fr.busy;
        else if (quiet(why)) { ss::Writer w; threads_ss_save(w, why); }
    }
    ++tries;
    good += why.empty();
    LOG("[state] probe %d/%d (%s%s, %.1f ms): %s", good, tries, z.name.c_str(), z.loaded ? "" : ", loading", g_frozen_ms,
        why.empty() ? "ok" : why.c_str());
}

struct Timed { unsigned long long frame; int slot; };
std::vector<Timed> timed(const char* var) {
    std::vector<Timed> v;
    Timed t;
    int n;
    for (const char* e = getenv(var); e && sscanf(e, "%llu:%d%n", &t.frame, &t.slot, &n) == 2;) {
        v.push_back(t);
        e += n;
        if (*e++ != ',') break;
    }
    return v;
}
void run_tests() {
    static std::vector<Timed> saves = timed("WWHD_STATE_SAVE_AT"), loads = timed("WWHD_STATE_LOAD_AT");
    if (saves.empty() && loads.empty()) return;
    const uint64_t f = render::frame_count();
    auto due = [&](std::vector<Timed>& v, void (*fn)(int)) {
        if (v.empty() || v.front().frame > f || g_busy) return;
        const int slot = v.front().slot;
        v.erase(v.begin());
        fn(slot);
    };
    due(saves, swap_state::save);
    due(loads, swap_state::load);
}

std::atomic<bool> g_main_menu{false};
bool g_playing = false, g_scene = false;  // main guest thread: in a level or in the academy; a cutscene or conversation

// The automatic state: only time that is really played counts, and it waits for the end of a film or a dialogue.
void auto_save() {
    static const int test = getenv("WWHD_AUTO_STATE_SECONDS") ? atoi(getenv("WWHD_AUTO_STATE_SECONDS")) : 0;
    static Clock::time_point last{};
    const Clock::time_point now = Clock::now();
    const double ms = std::min(std::chrono::duration<double, std::milli>(now - last).count(), 200.0);
    last = now;
    const int64_t every = test ? test * 1000ll : g_auto_minutes.load(std::memory_order_relaxed) * 60000ll;
    if (!every || !g_playing || g_busy) return;
    static double part = 0;
    part += ms;
    g_played_ms += (int64_t)part;
    part -= (int64_t)part;
    if (g_played_ms < every || g_scene || dialog_skip::active()) return;
    g_played_ms = every - std::min<int64_t>(every, 60000);  // if it does not work now, again in a minute
    if (g_busy.exchange(true)) return;
    g_auto_run = true;
    g_save = swap_state::kAuto;
}

std::atomic<Clock::rep> g_frame_at{0};  // the last call
void frame(Cpu* c) {
    static int n = 0;
    g_frame_at = Clock::now().time_since_epoch().count();
    if (n++ % 10 == 0) {
        const Zone z = zone(c);
        g_main_menu = z.loaded && z.title;
        g_playing = z.loaded && !is_menu(z.name);
        g_scene = z.scene;
        g_movie = z.movie;
    }
    run_tests();
    probe(c);
    auto_save();
    if (const int slot = g_save.load()) {
        do_save(c, slot);
    } else if (g_busy) {
        std::shared_ptr<Image> im;
        {
            std::lock_guard<std::mutex> lk(g_m);
            im = g_ready;
        }
        if (im) do_load(c, im);
    }
    g_next(c);  // after a load: with the registers of the state
}
}  // namespace

namespace swap_state {
bool supported() { return g_enabled; }
int auto_minutes() { return g_auto_minutes; }
void set_auto_minutes(int m) { g_auto_minutes = std::clamp(m, 0, 60); }
bool busy() { return g_busy; }
uint32_t buttons() {  // X, once a second, only while a film plays: in the menus X means something else
    if (!g_skip_films.load(std::memory_order_relaxed) || !film()) return 0;
    return Clock::now().time_since_epoch() / std::chrono::milliseconds(1) % 1000 < 130 ? input::kX : 0;
}
bool film() { return g_movie.load(std::memory_order_relaxed); }
bool in_main_menu() { return g_main_menu.load(std::memory_order_relaxed); }
int resume_slot() {
    if (!g_enabled || g_busy || !g_main_menu) return 0;
    if (Clock::now().time_since_epoch() - Clock::duration(g_frame_at.load()) > std::chrono::milliseconds(500)) return 0;
    std::lock_guard<std::mutex> lk(g_m);
    int best = 0;
    for (int i = 1; i <= kAuto; i++) if (g_info[i].usable && (!best || g_info[i].time > g_info[best].time)) best = i;
    return best;
}
Info info(int slot) {
    if (slot < 1 || slot > kAuto) return {};
    std::lock_guard<std::mutex> lk(g_m);
    return g_info[slot];
}
std::string message() {
    std::lock_guard<std::mutex> lk(g_m);
    return g_message.empty() || Clock::now() - g_message_time > std::chrono::seconds(6) ? "" : g_message;
}
void save(int slot) {
    if (!g_enabled || slot < 1 || slot > kAuto || g_busy.exchange(true)) return;
    g_save = slot;
}
void load(int slot) {
    if (!g_enabled || slot < 1 || slot > kAuto || g_busy.exchange(true)) return;
    std::thread([slot] {
        std::string why;
        std::shared_ptr<Image> im;
        try {
            im = read_image(slot, why);
        } catch (const std::exception&) { why = lang::tr("zu wenig Arbeitsspeicher", "not enough memory"); }
        if (!im) { finish(slot_name(slot) + ": " + why); return; }
        std::lock_guard<std::mutex> lk(g_m);
        g_ready = im;
    }).detach();
}
}  // namespace swap_state

void swap_state_init() {
    if (getenv("WWHD_NO_STATES")) return;
    g_next = dispatch::lookup(kFrameFn);
    if (!g_next) return;
    dispatch::set(kFrameFn, frame);
    g_session = make_session();
    scan_old();
    g_enabled = true;
}
