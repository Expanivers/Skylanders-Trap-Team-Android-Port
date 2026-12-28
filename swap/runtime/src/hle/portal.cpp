// nsyshid with one device: an emulated Portal of Power (USB 1430:0150).
//
// Figures are 1 KiB tag images in <save dir>/portal/*.sky; the game's changes (experience, money) are
// written back. active.txt there names those standing on the portal; without it the first character and the
// first trap (by name) do. If the folder does not exist, it is created with Snap Shot and a water trap, blank,
// as in the starter pack. The figure menu places others (portal.h).
// WWHD_TEST_PORTAL=<TV frame>:<name>[%...] places a character then (halves: "Top name/Bottom name"). Traps, magic
// items and packs join the character: "600:Dark Spyro%1200:Tidal Tiki"; "=Threatpack" puts that villain into the
// trap on the portal, "" takes the characters off, "-Tidal Tiki" a certain figure.
//
// Protocol (docs/PORTAL.md): the game sends 32-byte reports starting with a command letter (HIDSetReport) and
// polls 32-byte reports (HIDRead): answers to its commands, otherwise the status 'S' of the 16 slots.
// WWHD_NO_PORTAL=1: no portal is connected.
#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "../platform/host.h"
#include "../runtime.h"
#include "../savestate.h"
#include "../sfx.h"
#include "portal.h"

namespace render { uint64_t frame_count(); }

namespace {
constexpr int kSlots = 16, kTagSize = 0x400, kBlocks = kTagSize / 16;
constexpr uint32_t kHandle = 0x11;
constexpr int kSpeaker = 1430;   // its stream in sfx.h
constexpr uint32_t kPause = 25;  // reports between two figures, about half a second
using Report = std::array<uint8_t, 32>;
using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;

enum : uint8_t { kAbsent = 0, kPresent = 1, kRemoved = 2, kAdded = 3 };
struct Slot {
    std::string path;
    std::array<uint8_t, kTagSize> tag{};
    bool used = false;
    uint8_t status = kAbsent;
    std::deque<uint8_t> queued;  // status changes, each reported once
    uint32_t wait = 0;           // reports until it is put down: the game sees the previous figure leave first
    // It is to be taken off, but the game may be writing to it: that ends first (see settle).
    bool leaving = false, back = false;  // back: it is put on again afterwards
    bool edit = false, evolved = false;  // the villain to put into the trap when it is off
    uint16_t villain = 0;
    std::vector<std::function<void(tag::FigureInfo&)>> changes;  // edit_figure: the same for a figure that is no trap
    Clock::time_point written{}, leave_since{};
    // A save is 7 to 11 blocks and ends with the header of its area (08 or 24). open: blocks have come, their header not
    bool open = false;
    bool visible() const { return used && !wait; }  // the game knows it
};

std::mutex g_m;
Slot g_slot[kSlots];
std::deque<Report> g_answers;
bool g_active = false;
int g_last_slot = -1;  // figures take turns through the slots, as hands do
uint8_t g_counter = 0;

void le16(uint8_t* p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
void le32(uint8_t* p, uint32_t v) { le16(p, (uint16_t)v); le16(p + 2, (uint16_t)(v >> 16)); }

// a tag that has never been played with
std::array<uint8_t, kTagSize> blank_tag(uint16_t id, uint16_t variant) {
    std::array<uint8_t, kTagSize> t{};
    le32(&t[0x36], 0x690F0F0F);  // sector access bits
    for (int s = 1; s < 16; s++) le32(&t[s * 0x40 + 0x36], 0x69080F7F);
    std::random_device rd;
    for (int i = 0; i < 4; i++) t[i] = (uint8_t)rd();
    t[4] = t[0] ^ t[1] ^ t[2] ^ t[3];
    t[5] = 0x81; t[6] = 0x01; t[7] = 0x0F;
    le16(&t[0x10], id);
    le16(&t[0x1C], variant);
    le16(&t[0x1E], tag::crc16(t.data(), 0x1E));
    return t;
}

std::unordered_map<std::string, std::pair<bool, tag::TrapInfo>> g_traps;  // trap_info(), until the file changes

// A new file takes the place of the old one at once: whatever happens, there is a whole tag.
bool write_tag(const std::string& path, const std::array<uint8_t, kTagSize>& t) {
    g_traps.erase(path);
    const std::string part = path + ".tmp";
    FILE* f = fopen(part.c_str(), "wb");
    bool ok = f && fwrite(t.data(), 1, t.size(), f) == t.size();
    if (f) ok = fclose(f) == 0 && ok;
    std::error_code ec;
    if (ok) std::filesystem::rename(part, path, ec);
    if (!ok || ec) LOG("[portal] cannot write %s", path.c_str());
    return ok && !ec;
}
bool read_tag(const std::string& path, std::array<uint8_t, kTagSize>& t) {
    std::error_code ec;
    FILE* f = std::filesystem::file_size(path, ec) == kTagSize && !ec ? fopen(path.c_str(), "rb") : nullptr;
    const bool ok = f && fread(t.data(), 1, kTagSize, f) == kTagSize;
    if (f) fclose(f);
    if (!ok) LOG("[portal] %s is missing or not a 1 KiB tag image", path.c_str());
    return ok;
}

// Not damaged, and a figure this game knows: with any other the game stops and wants it taken off the portal.
bool usable(const std::array<uint8_t, kTagSize>& t) {
    const uint16_t id = tag::id(t);
    if (tag::crc16(t.data(), 0x1E) != (t[0x1E] | t[0x1F] << 8) || !portal::find(id, tag::variant(t))) return false;
    tag::TrapInfo trap;
    tag::FigureInfo figure;
    const portal::Place at = portal::place_of(id);
    return at == portal::kTrapPlace ? tag::read_trap(t, trap) : at == portal::kItemPlace || tag::read_figure(t, figure);
}

// "" for a name that cannot be written in the system's code page (Windows): string() throws there
std::string file_name(const std::filesystem::path& p) {
    try { return p.filename().string(); } catch (const std::exception&) { return ""; }
}

std::string folder() { return config::save_dir + "/portal"; }
std::string tag_path(const portal::Figure& f) {
    return folder() + "/" + f.name + (f.kind == portal::kTop ? " (Top)" : f.kind == portal::kBottom ? " (Bottom)" : "") + ".sky";
}

void save_active() {  // g_m held
    const std::string path = folder() + "/active.txt", part = path + ".tmp";
    FILE* f = fopen(part.c_str(), "wb");
    if (!f) return;
    bool ok = true;
    for (Slot& s : g_slot)
        if (s.used && (!s.leaving || s.back)) ok &= fprintf(f, "%s\n", file_name(s.path).c_str()) > 0;
    ok &= fclose(f) == 0;
    std::error_code ec;
    if (ok) std::filesystem::rename(part, path, ec);
    if (!ok || ec) LOG("[portal] cannot write active.txt");
}

// g_m held. delay: status reports to wait first
bool put(const std::string& path, uint32_t delay) {
    for (Slot& s : g_slot)
        if (s.used && s.path == path) {
            if (s.leaving && !s.edit) s.leaving = false;  // it was still there
            else if (s.leaving) s.back = true;
            return true;
        }
    std::array<uint8_t, kTagSize> image;
    if (!read_tag(path, image)) return false;
    for (int k = 1; k <= kSlots; k++) {
        const int n = (g_last_slot + k) % kSlots;
        Slot& s = g_slot[n];
        if (s.used || s.status != kAbsent || !s.queued.empty()) continue;
        s = {};
        s.tag = image;
        s.path = path;
        s.used = true;
        s.wait = delay;
        s.queued = {kAdded, kPresent};
        g_last_slot = n;
        LOG("[portal] slot %d: figure %u variant %04X", n, tag::id(image), tag::variant(image));
        return true;
    }
    LOG("[portal] no free slot");
    return false;
}

bool edit_trap(std::array<uint8_t, kTagSize>& image, uint16_t villain, bool evolved) {
    tag::TrapInfo info;
    if (!tag::read_trap(image, info)) return false;
    tag::put_villain(info, villain, evolved);
    return tag::write_trap(image, info);
}

bool change_figure(std::array<uint8_t, kTagSize>& image, const std::vector<std::function<void(tag::FigureInfo&)>>& changes) {
    tag::FigureInfo info;
    if (!tag::read_figure(image, info)) return false;
    for (const auto& c : changes) c(info);
    return tag::write_figure(image, info);
}

void take(int n, bool back = false) {  // g_m held
    Slot& s = g_slot[n];
    if (!s.used) return;
    s.back = back;
    if (s.leaving) return;
    if (!s.visible() && !back) { s = {}; return; }  // the game has not seen it yet
    s.leaving = true;
    s.leave_since = Clock::now();
}
// g_m held. A figure that is to leave goes when the game has finished a save (see Slot::open) and written nothing
// more for a while: a save may follow another. The time alone says nothing, a picture can take a second while a
// level loads. If the header never comes, the game has given the save up.
constexpr milliseconds kSaveLost(8000);
void settle() {
    for (int n = 0; n < kSlots; n++) {
        Slot& s = g_slot[n];
        if (!s.used || !s.leaving) continue;
        const auto now = Clock::now();
        if (s.open ? now - s.written < kSaveLost : now - s.written < milliseconds(400) && now - s.leave_since < milliseconds(15000)) continue;
        const bool back = s.back;
        if (!s.changes.empty()) {
            const bool ok = change_figure(s.tag, s.changes) && write_tag(s.path, s.tag);
            LOG("[portal] slot %d: %zu changes %s", n, s.changes.size(), ok ? "written" : "NOT written");
        } else if (s.edit) {
            const bool ok = edit_trap(s.tag, s.villain, s.evolved) && write_tag(s.path, s.tag);
            LOG("[portal] slot %d: villain %u %s", n, s.villain, ok ? "put into the trap" : "NOT put into the trap");
        }
        const std::string path = s.path;
        const uint8_t status = s.status;
        s = {};
        s.status = status;
        s.queued = {kRemoved, kAbsent};
        LOG("[portal] slot %d: removed", n);
        if (back) put(path, kPause);
    }
}

void load_figures() {
    namespace fs = std::filesystem;
    const std::string dir = folder();
    std::error_code ec;
    if (!fs::exists(dir, ec)) {
        fs::create_directories(dir, ec);
        for (const char* name : {"Snap Shot", "Tidal Tiki"})
            for (const portal::Figure& f : portal::catalog())
                if (!strcmp(f.name, name)) write_tag(tag_path(f), blank_tag(f.id, f.variant));
    }
    // Files copied here by hand may have any name; the menu finds a figure by the name of the catalog.
    std::unordered_map<std::string, std::string> renamed;
    std::vector<fs::path> there;
    for (auto& e : fs::directory_iterator(dir, ec)) if (e.is_regular_file(ec) && e.path().extension() == ".sky") there.push_back(e.path());
    std::sort(there.begin(), there.end());
    for (const fs::path& from : there) {
        const std::string name = file_name(from), path = dir + "/" + name;
        std::array<uint8_t, kTagSize> t;
        if (name.empty() || !read_tag(path, t) || !usable(t)) continue;
        const std::string to = tag_path(*portal::find(tag::id(t), tag::variant(t)));
        if (to == path || fs::exists(to, ec)) continue;
        fs::rename(path, to, ec);
        if (ec) continue;
        renamed[path] = to;
        LOG("[portal] %s is now %s", name.c_str(), file_name(to).c_str());
    }
    std::vector<std::string> files;
    if (FILE* f = fopen((dir + "/active.txt").c_str(), "rb")) {
        char line[256];
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            if (!*line) continue;
            const std::string path = dir + "/" + line;
            files.push_back(renamed.count(path) ? renamed[path] : path);
        }
        fclose(f);
    } else {
        std::vector<std::string> all;
        for (auto& e : fs::directory_iterator(dir, ec))
            if (e.is_regular_file(ec) && e.path().extension() == ".sky" && !file_name(e.path()).empty())
                all.push_back(dir + "/" + file_name(e.path()));
        std::sort(all.begin(), all.end());
        int characters = 0, traps = 0;
        for (const std::string& p : all) {
            std::array<uint8_t, kTagSize> t;
            if (!read_tag(p, t) || !usable(t)) continue;
            const uint16_t id = tag::id(t);
            const portal::Place at = portal::place_of(id);
            if (at == portal::kTrapPlace && !traps++) files.push_back(p);
            // a SWAP Force figure is two tags, whose names follow each other
            if (at == portal::kPlayers && (!characters || (characters == 1000 && id >= 2000 && id < 2016))) {
                files.push_back(p);
                characters = id >= 1000 && id < 1016 ? 1000 : 1;
            }
        }
    }
    bool taken[3] = {};  // one trap and one item at a time, whatever the file says
    for (auto& p : files) {
        std::array<uint8_t, kTagSize> t;
        if (!read_tag(p, t)) continue;
        if (!usable(t)) { LOG("[portal] %s is damaged or not of this game: left off", p.c_str()); continue; }
        const portal::Place at = portal::place_of(tag::id(t));
        if (at != portal::kPlayers && taken[at]) continue;
        taken[at] = put(p, 0);
    }
    save_active();
}

void test_place() {
    static const char* e = getenv("WWHD_TEST_PORTAL");
    if (!e) return;
    const unsigned long long at = strtoull(e, (char**)&e, 10);
    static unsigned long long due = at;
    static std::string rest = e;
    (void)at;
    e = nullptr;
    static bool run = true;
    if (run) {
        run = false;
        std::thread([] {
            std::string s = rest;
            unsigned long long frame = due;
            while (!s.empty() && s[0] == ':') {
                const size_t end = s.find('%');
                std::string what = s.substr(1, end == std::string::npos ? std::string::npos : end - 1);
                while (render::frame_count() < frame) std::this_thread::sleep_for(std::chrono::milliseconds(20));
                std::vector<const portal::Figure*> v;
                const size_t slash = what.find('/');
                const char first = what.empty() ? 0 : what[0];
                if (first == '=' || first == '-') {
                    uint16_t villain = 0;
                    for (const portal::VillainName& n : portal::villains()) if (what.substr(1) == n.name) villain = n.id;
                    for (const portal::Placed& p : portal::placed()) {
                        const portal::Figure* f = portal::find(p.id, p.variant);
                        if (first == '-' && f && what.substr(1) == f->name) portal::remove(p.slot);
                        if (first == '=' && f && f->kind == portal::kTrap)
                            LOG("[portal] test at frame %llu: villain %u into %s: %d", frame, villain, f->name, portal::set_villain(*f, villain));
                    }
                }
                for (const portal::Figure& f : portal::catalog()) {
                    if (slash == std::string::npos ? f.kind >= portal::kCharacter && what == f.name
                                                   : (f.kind == portal::kTop && what.substr(0, slash) == f.name) ||
                                                         (f.kind == portal::kBottom && what.substr(slash + 1) == f.name))
                        v.push_back(&f);
                }
                LOG("[portal] test at frame %llu: %s (%zu figures)", frame, what.c_str(), v.size());
                if (!v.empty() || what.empty()) portal::place(v, true);
                if (end == std::string::npos) break;
                s = s.substr(end + 1);
                char* p;
                frame = strtoull(s.c_str(), &p, 10);
                s = p;
            }
        }).detach();
    }
}

Report status_report() {  // g_m held
    uint32_t bits = 0;
    settle();
    bool leaving = false;
    for (const Slot& s : g_slot) leaving |= s.leaving;
    for (int i = kSlots - 1; i >= 0; i--) {
        Slot& s = g_slot[i];
        if (s.wait) s.wait -= !leaving;  // counts from the moment the previous figure has left
        else if (!s.queued.empty()) { s.status = s.queued.front(); s.queued.pop_front(); }
        bits = bits << 2 | s.status;
    }
    Report r{};
    r[0] = 'S';
    le32(&r[1], bits);
    r[5] = g_counter++;
    r[6] = 1;
    return r;
}

void command(const uint8_t* data, uint32_t n) {  // g_m held; commands are as short as 1 byte
    if (!n) return;
    uint8_t d[32] = {};
    memcpy(d, data, std::min<uint32_t>(n, 32));
    Report r{};
    r[0] = d[0];
    switch (d[0]) {
    case 'A': {  // activate; figures are announced once
        const bool was = g_active;
        g_active = d[1] != 0;
        r[1] = d[1]; r[2] = 0xFF; r[3] = 0x77;
        if (g_active && !was)
            for (Slot& s : g_slot) {
                s.status = kAbsent;
                s.queued.clear();
                s.wait = 0;
                if (s.used) s.queued = {kAdded, kPresent};
            }
        break;
    }
    case 'J': break;                                    // fade a side light: empty answer
    // speaker on or off. The game repeats it until the answer agrees (0204374C); whether there is one tells
    // the USB descriptor.
    case 'M': r[1] = d[1]; r[2] = 0; r[3] = 0x19; break;
    // firmware 2.27: below 1.31 the game refuses the portal, below 2.5 it talks the old way, below 2.24 without 'M'
    case 'R': r[1] = 0x02; r[2] = 0x1B; break;
    case 'Q': case 'W': {
        const int i = d[1] & 0xF, b = d[2];
        Slot& s = g_slot[i];
        const bool ok = s.visible() && b < kBlocks;
        r[1] = (uint8_t)(ok ? 0x10 | i : i);
        r[2] = (uint8_t)b;
        if (ok && d[0] == 'Q') memcpy(&r[3], &s.tag[b * 16], 16);
        if (ok && d[0] == 'W' && n >= 19) {
            memcpy(&s.tag[b * 16], d + 3, 16);
            s.written = Clock::now();
            if (b >= 0x08) s.open = b != 0x08 && b != 0x24;  // 06 may follow the header (first save of a new tag)
            write_tag(s.path, s.tag);
        }
        break;
    }
    default: return;  // 'C', 'L' (lights), 'S', 'V': no answer
    }
    g_answers.push_back(r);
}

// WWHD_TRACE_PORTAL=1 logs the reports
bool tracing() { static const bool on = getenv("WWHD_TRACE_PORTAL") != nullptr; return on; }
void trace_report(const char* dir, const uint8_t* d, uint32_t n) {
    char s[100];
    int k = 0;
    for (uint32_t i = 1; i < n && i < 20; i++) k += snprintf(s + k, sizeof s - k, " %02X", d[i]);
    LOG("[portal] %s %c%s", dir, d[0] >= 32 && d[0] < 127 ? d[0] : '?', s);
}

bool enabled() { return getenv("WWHD_NO_PORTAL") == nullptr; }
uint32_t g_client = 0, g_callback = 0;

// Transfers with a callback run on the USB thread, never inside the call: the game's read callback asks for
// the next report itself (updateGet, 0203C0C0) and would never come back. Save states keep the open ones.
// kind: 0 something that is done at once, 1 a read, 2 sound for the speaker
struct Transfer { uint32_t kind, handle, buf, n, cb, user; };
constexpr int kSpeakerRate = 8500;
Clock::time_point g_sound_due;  // when the speaker has played what it got: the game sends more then
std::deque<Transfer> g_transfers;
std::condition_variable g_wake;
Clock::time_point g_last_report;

void queue(const Transfer& t) {
    { std::lock_guard<std::mutex> lk(g_m); g_transfers.push_back(t); }
    g_wake.notify_one();
}
// g_m held. The next transfer that is due, otherwise g_transfers.end() and when to look again. The portal
// reports its status about every 20 ms, an answer at once.
std::deque<Transfer>::iterator next_transfer(Clock::time_point& again) {
    const auto now = Clock::now();
    again = now + milliseconds(500);
    for (auto it = g_transfers.begin(); it != g_transfers.end(); ++it) {
        if (!it->kind) return it;
        if (it->kind == 2) {
            if (g_sound_due <= now) return it;
            again = std::min(again, g_sound_due);
            continue;
        }
        const auto due = g_last_report + milliseconds(g_answers.empty() ? 20 : 2);
        if (due <= now) return it;
        again = std::min(again, due);
    }
    return g_transfers.end();
}
Report next_report() {  // g_m held
    Report r;
    if (g_answers.empty()) r = status_report();
    else { r = g_answers.front(); g_answers.pop_front(); }
    g_last_report = Clock::now();
    if (tracing()) {  // the status only when it changes
        static uint32_t last = 0xFFFFFFFFu;
        uint32_t bits;
        memcpy(&bits, &r[1], 4);
        if (r[0] != 'S' || bits != last) trace_report("->", r.data(), 32);
        if (r[0] == 'S') last = bits;
    }
    return r;
}

// HIDDevice: +0 handle, +4 instance, +8 vendor, +A product (little endian), +C interface, +D subclass,
// +E protocol, +10 max input report, +12 max output report. The game keeps the pointer, so the address is
// the same in every session (save states).
constexpr uint32_t kDevice = mem::kFixedStart + 0x800;

// the USB driver's thread: tells the game about the portal, then runs its transfers
void usb_thread() {
    Cpu* c = threads::make_service_cpu("USB HID");
    host::set_thread_name("USB HID");
    std::this_thread::sleep_for(milliseconds(200));
    threads::service_begin();
    memset(mem::ptr(kDevice), 0, 0x20);
    st32(kDevice, kHandle);
    st32(kDevice + 4, 1);
    st16(kDevice + 8, __builtin_bswap16(0x1430));
    st16(kDevice + 0xA, __builtin_bswap16(0x0150));
    st16(kDevice + 0x10, 0x20);
    st16(kDevice + 0x12, 0x20);
    bool took = threads::ensure_core();
    const uint32_t kept = guest_call(c, g_callback, {g_client, kDevice, 1});
    if (took) threads::release_core();
    threads::service_end();
    LOG("[portal] attached (accepted: %u)", kept);
    std::unique_lock<std::mutex> lk(g_m);
    for (;;) {
        Clock::time_point again;
        if (next_transfer(again) == g_transfers.end()) { g_wake.wait_until(lk, again); continue; }
        lk.unlock();
        threads::service_begin();  // waits while a save state is made or loaded: look again after it
        lk.lock();
        auto it = next_transfer(again);
        if (it != g_transfers.end()) {
            const Transfer t = *it;
            g_transfers.erase(it);
            if (t.kind == 1) memcpy(mem::ptr(t.buf), next_report().data(), t.n);
            if (t.kind == 2) g_sound_due = std::max(g_sound_due, Clock::now() - milliseconds(40)) + std::chrono::microseconds(t.n / 2 * 1000000ull / kSpeakerRate);
            lk.unlock();
            // The sound does not wait for its turn on a core (up to some ms each time): the game sends the next 3.8 ms only
            // from this callback, and the voices came in too slowly. FMOD's mixer runs beside its core as well.
            if (t.kind != 2) threads::ensure_core();
            guest_call(c, t.cb, {t.handle, 0, t.buf, t.n, t.user});
            // Always: a callback that had to wait for something comes back with a core. Kept, the game's main thread never ran again.
            threads::release_core();
            lk.lock();
        }
        lk.unlock();
        threads::service_end();
        lk.lock();
    }
}
}  // namespace

HLE(nsyshid, HIDAddClient) {
    g_client = arg(c, 0);
    g_callback = arg(c, 1);
    static bool started = false;
    if (enabled() && !started) {
        started = true;
        {
            std::lock_guard<std::mutex> lk(g_m);
            tag::set_salt(mem::ptr(tag::kSaltAddress));
            g_traps.clear();  // the menu may have asked before anything could be read
            load_figures();
        }
        test_place();
        std::thread(usb_thread).detach();
    }
    ret(c, 0);
}
HLE(nsyshid, HIDDelClient) { ret(c, 0); }
HLE(nsyshid, HIDDecodeError) {  // (error, category*, code*)
    if (arg(c, 1)) st32(arg(c, 1), 0);
    if (arg(c, 2)) st32(arg(c, 2), 0);
    ret(c, 0);
}

// with a callback the result goes to it: (handle, error, buffer, bytes, user)
static void finish(Cpu* c, uint32_t handle, uint32_t buf, uint32_t n, uint32_t cb, uint32_t user, uint32_t kind = 0) {
    if (cb) queue({kind, handle, buf, n, cb, user});
    ret(c, cb ? 0 : n);
}
// The game waits for both callbacks before it uses the portal (updateDevices, 0203D734).
HLE(nsyshid, HIDSetIdle) { finish(c, arg(c, 0), 0, 0, arg(c, 4), arg(c, 5)); }      // (handle, interface, id, duration, callback, user)
HLE(nsyshid, HIDSetProtocol) { finish(c, arg(c, 0), 0, 0, arg(c, 3), arg(c, 4)); }  // (handle, interface, protocol, callback, user)
HLE(nsyshid, HIDGetDescriptor) {  // (handle, type, index, language, buffer, length, callback, user)
    // finalizeDevice (0203CFE4) reads the configuration: the total length as a big-endian number, then it walks
    // the descriptors up to the first output endpoint. Endpoint 2 means a portal with a speaker. Without one the
    // villains in the traps would be mute: their voices are only played there (updateSettings, 02072970).
    static constexpr uint8_t kConfiguration[] = {
        9, 2, 0, 41, 1, 1, 0, 0x80, 0x96,  // configuration: 41 bytes, 1 interface, 300 mA
        9, 4, 0, 0, 2, 3, 0, 0, 0,         // interface: HID, 2 endpoints
        9, 0x21, 0x11, 1, 0, 1, 0x22, 0x1D, 0,  // HID 1.11, report descriptor of 29 bytes
        7, 5, 0x81, 3, 0x20, 0, 1,         // in, interrupt, 32 bytes
        7, 5, 0x02, 3, 0x40, 0, 1};        // out: sound
    const uint32_t buf = arg(c, 4);
    const uint32_t n = (arg(c, 1) & 0xFF) == 2 ? std::min<uint32_t>(arg(c, 5), sizeof kConfiguration) : 0;
    if (n) memcpy(mem::ptr(buf), kConfiguration, n);
    else LOG("[portal] descriptor %u is not known", arg(c, 1));
    finish(c, arg(c, 0), buf, n, arg(c, 6), arg(c, 7));
}
HLE(nsyshid, HIDSetReport) {  // (handle, type, id, data, length, callback, user)
    const uint32_t handle = arg(c, 0), data = arg(c, 3), n = arg(c, 4), cb = arg(c, 5), user = arg(c, 6);
    {
        std::lock_guard<std::mutex> lk(g_m);
        if (tracing()) trace_report("<-", mem::ptr(data), n);
        command(mem::ptr(data), n);
    }
    finish(c, handle, data, n, cb, user);
}
// (handle, buffer, length, callback, user): only sound for the portal's speaker, 8500 Hz, 16 bit, little endian
// (beginOutput, 0203C3F0). It is mixed into the game's own. The commands go through HIDSetReport
// (getSetReportPipeType, 0203E42C, is 0).
HLE(nsyshid, HIDWrite) {
    int16_t pcm[32] = {};
    const uint32_t n = std::min<uint32_t>(arg(c, 2), sizeof pcm);
    memcpy(pcm, mem::ptr(arg(c, 1)), n);
    for (int16_t& v : pcm) v = (int16_t)std::clamp(v * 2, -32768, 32767);  // the game stays below 8192: the speaker was loud
    sfx::stream(kSpeaker, pcm, (int)(n / 2), kSpeakerRate, 0, 0, 0);
    if (static const bool log = getenv("WWHD_TRACE_SPEAKER") != nullptr; log) {  // how much sound comes in a second
        static uint32_t got = 0;
        static Clock::time_point since = Clock::now();
        got += n / 2;
        const double s = std::chrono::duration<double>(Clock::now() - since).count();
        if (s >= 1) { LOG("[portal] speaker: %.0f samples a second (%d wanted)", got / s, kSpeakerRate); got = 0; since = Clock::now(); }
    }
    if (tracing()) {
        static uint32_t blocks = 0, loudest = 0;
        for (uint32_t i = 0; i < n / 2; i++) loudest = std::max<uint32_t>(loudest, (uint32_t)std::abs((int)pcm[i]));
        if (++blocks % 256 == 0) { LOG("[portal] speaker: %u blocks, loudest %u", blocks, loudest); loudest = 0; }
    }
    finish(c, arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), 2);
}
HLE(nsyshid, HIDRead) {  // (handle, buffer, length, callback, user)
    const uint32_t handle = arg(c, 0), buf = arg(c, 1), n = std::min<uint32_t>(arg(c, 2), 32), cb = arg(c, 3), user = arg(c, 4);
    if (cb) {
        queue({1, handle, buf, n, cb, user});
        ret(c, 0);
        return;
    }
    threads::park_sleep_until(Clock::now() + milliseconds(20));
    std::lock_guard<std::mutex> lk(g_m);
    memcpy(mem::ptr(arg(c, 1)), next_report().data(), n);  // the registers anew: a save state may have been loaded
    ret(c, n);
}

// ---------------------------------------------------------------- placing figures (portal.h)
namespace portal {
const std::vector<Figure>& catalog() {
    static const std::vector<Figure> v = {
        // Trap Team. Year 3 (2014) in the variant, as on the real tags; figure collections for emulators have 0 there
        {450, 0x3000, kCharacter, "Gusto"},
        {451, 0x3000, kCharacter, "Thunderbolt"},
        {452, 0x3000, kCharacter, "Fling Kong"},
        {453, 0x3000, kCharacter, "Blades"},
        {454, 0x3000, kCharacter, "Wallop"},
        {455, 0x3000, kCharacter, "Head Rush"},
        {456, 0x3000, kCharacter, "Fist Bump"},
        {457, 0x3000, kCharacter, "Rocky Roll"},
        {458, 0x3000, kCharacter, "Wildfire"},
        {459, 0x3000, kCharacter, "Ka-Boom"},
        {460, 0x3000, kCharacter, "Trail Blazer"},
        {461, 0x3000, kCharacter, "Torch"},
        {462, 0x3000, kCharacter, "Snap Shot"},
        {463, 0x3000, kCharacter, "Lob-Star"},
        {464, 0x3000, kCharacter, "Flip Wreck"},
        {465, 0x3000, kCharacter, "Echo"},
        {466, 0x3000, kCharacter, "Blastermind"},
        {467, 0x3000, kCharacter, "Enigma"},
        {468, 0x3000, kCharacter, "Deja Vu"},
        {469, 0x3000, kCharacter, "Cobra Cadabra"},
        {470, 0x3000, kCharacter, "Jawbreaker"},
        {471, 0x3000, kCharacter, "Gearshift"},
        {472, 0x3000, kCharacter, "Chopper"},
        {473, 0x3000, kCharacter, "Tread Head"},
        {474, 0x3000, kCharacter, "Bushwhack"},
        {475, 0x3000, kCharacter, "Tuff Luck"},
        {476, 0x3000, kCharacter, "Food Fight"},
        {477, 0x3000, kCharacter, "High Five"},
        {478, 0x3000, kCharacter, "Krypt King"},
        {479, 0x3000, kCharacter, "Short Cut"},
        {480, 0x3000, kCharacter, "Bat Spin"},
        {481, 0x3000, kCharacter, "Funny Bone"},
        {482, 0x3000, kCharacter, "Knight Light"},
        {483, 0x3000, kCharacter, "Spotlight"},
        {484, 0x3000, kCharacter, "Knight Mare"},
        {485, 0x3000, kCharacter, "Blackout"},
        {210, 0x3002, kTrap, "Biter's Bane"},
        {210, 0x3008, kTrap, "Sorcerous Skull"},
        {210, 0x300B, kTrap, "Axe of Illusion"},
        {210, 0x300E, kTrap, "Arcane Hourglass"},
        {210, 0x3012, kTrap, "Spell Slapper"},
        {210, 0x3015, kTrap, "Rune Rocket"},
        {211, 0x3001, kTrap, "Tidal Tiki"},
        {211, 0x3002, kTrap, "Wet Walter"},
        {211, 0x3006, kTrap, "Flood Flask"},
        {211, 0x3406, kTrap, "Legendary Flood Flask", "Legend\xC3\xA4r"},
        {211, 0x3007, kTrap, "Soaking Staff"},
        {211, 0x300B, kTrap, "Aqua Axe"},
        {211, 0x3016, kTrap, "Frost Helm"},
        {212, 0x3003, kTrap, "Breezy Bird"},
        {212, 0x3006, kTrap, "Drafty Decanter"},
        {212, 0x300E, kTrap, "Tempest Timer"},
        {212, 0x3010, kTrap, "Cloudy Cobra"},
        {212, 0x3011, kTrap, "Storm Warning"},
        {212, 0x3018, kTrap, "Cyclone Saber"},
        {213, 0x3004, kTrap, "Spirit Sphere"},
        {213, 0x3404, kTrap, "Legendary Spirit Sphere", "Legend\xC3\xA4r"},
        {213, 0x3008, kTrap, "Spectral Skull"},
        {213, 0x3408, kTrap, "Legendary Spectral Skull", "Legend\xC3\xA4r"},
        {213, 0x300B, kTrap, "Haunted Hatchet"},
        {213, 0x300C, kTrap, "Grim Gripper"},
        {213, 0x3010, kTrap, "Spooky Snake"},
        {213, 0x3017, kTrap, "Dream Piercer"},
        {214, 0x3001, kTrap, "Tech Totem"},
        {214, 0x3007, kTrap, "Automatic Angel"},
        {214, 0x3009, kTrap, "Factory Flower"},
        {214, 0x300C, kTrap, "Grabbing Gadget"},
        {214, 0x3016, kTrap, "Maker's Mana"},
        {214, 0x301A, kTrap, "Topsy Techy"},
        {215, 0x3005, kTrap, "Eternal Flame"},
        {215, 0x3009, kTrap, "Fire Flower"},
        {215, 0x3011, kTrap, "Scorching Stopper"},
        {215, 0x3012, kTrap, "Searing Spinner"},
        {215, 0x3017, kTrap, "Spark Spear"},
        {215, 0x301B, kTrap, "Blazing Belch"},
        {216, 0x3004, kTrap, "Banded Boulder"},
        {216, 0x3003, kTrap, "Rock Hawk"},
        {216, 0x300A, kTrap, "Slag Hammer"},
        {216, 0x300E, kTrap, "Dust of Time"},
        {216, 0x3012, kTrap, "Spinning Sandstorm"},
        {216, 0x301A, kTrap, "Rubble Trouble"},
        {217, 0x3003, kTrap, "Oak Eagle"},
        {217, 0x3005, kTrap, "Emerald Energy"},
        {217, 0x300A, kTrap, "Weed Whacker"},
        {217, 0x3010, kTrap, "Seed Serpent"},
        {217, 0x3018, kTrap, "Jade Blade"},
        {217, 0x301B, kTrap, "Shrub Shrieker"},
        {218, 0x3018, kTrap, "Dark Dagger"},
        {218, 0x3014, kTrap, "Shadow Spider"},
        {218, 0x301A, kTrap, "Ghastly Grimace"},
        {219, 0x3015, kTrap, "Shining Ship"},
        {219, 0x300F, kTrap, "Heavenly Hawk"},
        {219, 0x301B, kTrap, "Beam Scream"},
        {220, 0x301E, kTrap, "Kaos Trap"},
        {220, 0x351F, kTrap, "Ultimate Kaos Trap"},
        {502, 0x3000, kMini, "Bop"},
        {503, 0x3000, kMini, "Spry"},
        {504, 0x3000, kMini, "Hijinx"},
        {506, 0x3000, kMini, "Breeze"},
        {507, 0x3000, kMini, "Weeruptor"},
        {508, 0x3000, kMini, "Pet Vac"},
        {509, 0x3000, kMini, "Small Fry"},
        {510, 0x3000, kMini, "Drobit"},
        {230, 0x3000, kItem, "Hand of Fate"},
        {231, 0x3000, kItem, "Piggy Bank"},
        {232, 0x3000, kItem, "Rocket Ram"},
        {233, 0x3000, kItem, "Tiki Speaky"},
        {305, 0x3000, kPack, "Mirror of Mystery", "schaltet Level frei"},
        {306, 0x3000, kPack, "Nightmare Express", "schaltet Level frei"},
        {307, 0x3000, kPack, "Sunscraper Spire", "schaltet Level frei"},
        {308, 0x3000, kPack, "Midnight Museum", "schaltet Level frei"},
        {2000, 0x2000, kTop, "Boom Jet"},
        {2001, 0x2000, kTop, "Free Ranger"},
        {2002, 0x2000, kTop, "Rubble Rouser"},
        {2003, 0x2000, kTop, "Doom Stone"},
        {2004, 0x2000, kTop, "Blast Zone"},
        {2005, 0x2000, kTop, "Fire Kraken"},
        {2006, 0x2000, kTop, "Stink Bomb"},
        {2007, 0x2000, kTop, "Grilla Drilla"},
        {2008, 0x2000, kTop, "Hoot Loop"},
        {2009, 0x2000, kTop, "Trap Shadow"},
        {2010, 0x2000, kTop, "Magna Charge"},
        {2011, 0x2000, kTop, "Spy Rise"},
        {2012, 0x2000, kTop, "Night Shift"},
        {2013, 0x2000, kTop, "Rattle Shake"},
        {2014, 0x2000, kTop, "Freeze Blade"},
        {2015, 0x2000, kTop, "Wash Buckler"},
        {1000, 0x2000, kBottom, "Boom Jet"},
        {1001, 0x2000, kBottom, "Free Ranger"},
        {1002, 0x2000, kBottom, "Rubble Rouser"},
        {1003, 0x2000, kBottom, "Doom Stone"},
        {1004, 0x2000, kBottom, "Blast Zone"},
        {1005, 0x2000, kBottom, "Fire Kraken"},
        {1006, 0x2000, kBottom, "Stink Bomb"},
        {1007, 0x2000, kBottom, "Grilla Drilla"},
        {1008, 0x2000, kBottom, "Hoot Loop"},
        {1009, 0x2000, kBottom, "Trap Shadow"},
        {1010, 0x2000, kBottom, "Magna Charge"},
        {1011, 0x2000, kBottom, "Spy Rise"},
        {1012, 0x2000, kBottom, "Night Shift"},
        {1013, 0x2000, kBottom, "Rattle Shake"},
        {1014, 0x2000, kBottom, "Freeze Blade"},
        {1015, 0x2000, kBottom, "Wash Buckler"},
        {3000, 0x2000, kCharacter, "Scratch"},
        {3001, 0x2000, kCharacter, "Pop Thorn"},
        {3002, 0x2000, kCharacter, "Slobber Tooth"},
        {3003, 0x2000, kCharacter, "Scorp"},
        {3004, 0x2000, kCharacter, "Fryno"},
        {3005, 0x2000, kCharacter, "Smolderdash"},
        {3006, 0x2000, kCharacter, "Bumble Blast"},
        {3007, 0x2000, kCharacter, "Zoo Lou"},
        {3008, 0x2000, kCharacter, "Dune Bug"},
        {3009, 0x2000, kCharacter, "Star Strike"},
        {3010, 0x2000, kCharacter, "Countdown"},
        {3011, 0x2000, kCharacter, "Wind-Up"},
        {3012, 0x2000, kCharacter, "Roller Brawl"},
        {3013, 0x2000, kCharacter, "Grim Creeper"},
        {3014, 0x2000, kCharacter, "Rip Tide"},
        {3015, 0x2000, kCharacter, "Punk Shock"},
        {100, 0x0000, kCharacter, "Jet Vac"},
        {101, 0x0000, kCharacter, "Swarm"},
        {102, 0x0000, kCharacter, "Crusher"},
        {103, 0x0000, kCharacter, "Flashwing"},
        {104, 0x0000, kCharacter, "Hot Head"},
        {105, 0x0000, kCharacter, "Hot Dog"},
        {106, 0x0000, kCharacter, "Chill"},
        {107, 0x0000, kCharacter, "Thumpback"},
        {108, 0x0000, kCharacter, "Pop Fizz"},
        {109, 0x0000, kCharacter, "Ninjini"},
        {110, 0x0000, kCharacter, "Bouncer"},
        {111, 0x0000, kCharacter, "Sprocket"},
        {112, 0x0000, kCharacter, "Tree Rex"},
        {113, 0x0000, kCharacter, "Shroomboom"},
        {114, 0x0000, kCharacter, "Eye Brawl"},
        {115, 0x0000, kCharacter, "Fright Rider"},
        {0, 0x0000, kCharacter, "Whirlwind"},
        {1, 0x0000, kCharacter, "Sonic Boom"},
        {2, 0x0000, kCharacter, "Warnado"},
        {3, 0x0000, kCharacter, "Lightning Rod"},
        {4, 0x0000, kCharacter, "Bash"},
        {5, 0x0000, kCharacter, "Terrafin"},
        {6, 0x0000, kCharacter, "Dino Rang"},
        {7, 0x0000, kCharacter, "Prism Break"},
        {8, 0x0000, kCharacter, "Sunburn"},
        {9, 0x0000, kCharacter, "Eruptor"},
        {10, 0x0000, kCharacter, "Ignitor"},
        {11, 0x0000, kCharacter, "Flameslinger"},
        {12, 0x0000, kCharacter, "Zap"},
        {13, 0x0000, kCharacter, "Wham Shell"},
        {14, 0x0000, kCharacter, "Gill Grunt"},
        {15, 0x0000, kCharacter, "Slam Bam"},
        {16, 0x0000, kCharacter, "Spyro"},
        {17, 0x0000, kCharacter, "Voodood"},
        {18, 0x0000, kCharacter, "Double Trouble"},
        {19, 0x0000, kCharacter, "Trigger Happy"},
        {20, 0x0000, kCharacter, "Drobot"},
        {21, 0x0000, kCharacter, "Drill Sergeant"},
        {22, 0x0000, kCharacter, "Boomer"},
        {23, 0x0000, kCharacter, "Wrecking Ball"},
        {24, 0x0000, kCharacter, "Camo"},
        {25, 0x0000, kCharacter, "Zook"},
        {26, 0x0000, kCharacter, "Stealth Elf"},
        {27, 0x0000, kCharacter, "Stump Smash"},
        {28, 0x0000, kCharacter, "Dark Spyro"},
        {29, 0x0000, kCharacter, "Hex"},
        {30, 0x0000, kCharacter, "Chop Chop"},
        {31, 0x0000, kCharacter, "Ghost Roaster"},
        {32, 0x0000, kCharacter, "Cynder"},
        {200, 0x0000, kItem, "Anvil Rain"},
        {201, 0x0000, kItem, "Hidden Treasure"},
        {202, 0x0000, kItem, "Healing Elixir"},
        {203, 0x0000, kItem, "Ghost Pirate Swords"},
        {204, 0x0000, kItem, "Time Twist Hourglass"},
        {205, 0x0000, kItem, "Sky Iron Shield"},
        {206, 0x0000, kItem, "Winged Boots"},
        {207, 0x0000, kItem, "Sparx the Dragonfly"},
        {208, 0x0000, kItem, "Dragonfire Cannon"},
        {209, 0x0000, kItem, "Scorpion Striker"},
        {404, 0x0000, kCharacter, "Legendary Bash", "Legend\xC3\xA4r"},  // the game itself gives these four their deco
        {416, 0x0000, kCharacter, "Legendary Spyro", "Legend\xC3\xA4r"},
        {419, 0x0000, kCharacter, "Legendary Trigger Happy", "Legend\xC3\xA4r"},
        {430, 0x0000, kCharacter, "Legendary Chop Chop", "Legend\xC3\xA4r"},
        {505, 0x0000, kMini, "Terrabite"},
        {514, 0x0000, kMini, "Gill Runt"},
        {519, 0x0000, kMini, "Trigger Snappy"},
        {526, 0x0000, kMini, "Whisper Elf"},
        {540, 0x0000, kMini, "Barkley"},
        {541, 0x0000, kMini, "Thumpling"},
        {542, 0x0000, kMini, "Mini-Jini"},
        {543, 0x0000, kMini, "Eye Small"},
        {3200, 0x2000, kItem, "Battle Hammer"},
        {3201, 0x2000, kItem, "Sky Diamond"},
        {3202, 0x2000, kItem, "Platinum Sheep"},
        {3203, 0x2000, kItem, "Groove Machine"},
        {3204, 0x2000, kItem, "UFO Hat"},
        // the packs of the games before: a magic effect each
        {3300, 0x2000, kPack, "Sheep Wreck Island", "magischer Effekt"},
        {3301, 0x2000, kPack, "Tower of Time", "magischer Effekt"},
        {3302, 0x2000, kPack, "Fiery Forge", "magischer Effekt"},
        {3303, 0x2000, kPack, "Arkeyan Crossbow", "magischer Effekt"},
        {300, 0x0000, kPack, "Dragons Peak", "magischer Effekt"},
        {301, 0x0000, kPack, "Empire of Ice", "magischer Effekt"},
        {302, 0x0000, kPack, "Pirate Seas", "magischer Effekt"},
        {303, 0x0000, kPack, "Darklight Crypt", "magischer Effekt"},
        {304, 0x0000, kPack, "Volcanic Vault", "magischer Effekt"},
        // Variants: year << 12 (0: 2011, 1: 2012, 2: 2013, 3: 2014) | 0x800 wow pow |
        // 0x400 other deco | 0x200 LightCore | EDecoID
        {2001, 0x2403, kTop, "Legendary Free Ranger", "Legend\xC3\xA4r"},
        {2004, 0x2402, kTop, "Dark Blast Zone", "Dunkel"},
        {2005, 0x2402, kTop, "Jade Fire Kraken", "Spezial"},
        {2008, 0x2402, kTop, "Enchanted Hoot Loop", "Spezial"},
        {2010, 0x2402, kTop, "Nitro Magna Charge", "Spezial"},
        {2012, 0x2403, kTop, "Legendary Night Shift", "Legend\xC3\xA4r"},
        {2013, 0x2402, kTop, "Quick Draw Rattle Shake", "Spezial"},
        {2014, 0x2402, kTop, "Nitro Freeze Blade", "Spezial"},
        {2015, 0x2402, kTop, "Dark Wash Buckler", "Dunkel"},
        {1001, 0x2403, kBottom, "Legendary Free Ranger", "Legend\xC3\xA4r"},
        {1004, 0x2402, kBottom, "Dark Blast Zone", "Dunkel"},
        {1005, 0x2402, kBottom, "Jade Fire Kraken", "Spezial"},
        {1008, 0x2402, kBottom, "Enchanted Hoot Loop", "Spezial"},
        {1010, 0x2402, kBottom, "Nitro Magna Charge", "Spezial"},
        {1012, 0x2403, kBottom, "Legendary Night Shift", "Legend\xC3\xA4r"},
        {1013, 0x2402, kBottom, "Quick Draw Rattle Shake", "Spezial"},
        {1014, 0x2402, kBottom, "Nitro Freeze Blade", "Spezial"},
        {1015, 0x2402, kBottom, "Dark Wash Buckler", "Dunkel"},
        {3002, 0x2402, kCharacter, "Dark Slobber Tooth", "Dunkel"},
        {3005, 0x2206, kCharacter, "LightCore Smolderdash", "LightCore"},
        {3006, 0x2206, kCharacter, "LightCore Bumble Blast", "LightCore"},
        {3006, 0x2402, kCharacter, "Jolly Bumble Blast", "Spezial"},
        {3007, 0x2403, kCharacter, "Legendary Zoo Lou", "Legend\xC3\xA4r"},
        {3009, 0x2206, kCharacter, "LightCore Star Strike", "LightCore"},
        {3009, 0x2602, kCharacter, "Enchanted Star Strike", "Spezial"},
        {3010, 0x2206, kCharacter, "LightCore Countdown", "LightCore"},
        {3010, 0x2402, kCharacter, "Kickoff Countdown", "Spezial"},
        {3011, 0x2404, kCharacter, "Gear Head Wind-Up", "VV"},
        {3013, 0x2206, kCharacter, "LightCore Grim Creeper", "LightCore"},
        {3013, 0x2603, kCharacter, "Legendary Grim Creeper", "Legend\xC3\xA4r"},
        {100, 0x1206, kCharacter, "LightCore Jet Vac", "LightCore"},
        {100, 0x1403, kCharacter, "Legendary Jet Vac", "Legend\xC3\xA4r"},
        {100, 0x2805, kCharacter, "Turbo Jet Vac", "Serie 2"},
        {102, 0x1602, kCharacter, "Granite Crusher", "Spezial"},
        {103, 0x1402, kCharacter, "Jade Flashwing", "Spezial"},
        {103, 0x2206, kCharacter, "LightCore Flashwing", "LightCore"},
        {104, 0x1213, kCharacter, "Sparkle Hot Head", "Selten"},
        {105, 0x1015, kCharacter, "Color Change Hot Dog", "Selten"},
        {105, 0x1402, kCharacter, "Molten Hot Dog", "Spezial"},
        {105, 0x2805, kCharacter, "Fire Bone Hot Dog", "Serie 2"},
        {106, 0x1206, kCharacter, "LightCore Chill", "LightCore"},
        {106, 0x1603, kCharacter, "Legendary Chill", "Legend\xC3\xA4r"},
        {106, 0x2805, kCharacter, "Blizzard Chill", "Serie 2"},
        {108, 0x1206, kCharacter, "LightCore Pop Fizz", "LightCore"},
        {108, 0x1402, kCharacter, "Punch Pop Fizz", "Spezial"},
        {108, 0x2805, kCharacter, "Super Gulp Pop Fizz", "Serie 2"},
        {109, 0x1602, kCharacter, "Scarlet Ninjini", "Spezial"},
        {110, 0x1603, kCharacter, "Legendary Bouncer", "Legend\xC3\xA4r"},
        {111, 0x1013, kCharacter, "Sparkle Sprocket", "Selten"},
        {111, 0x2805, kCharacter, "Heavy Duty Sprocket", "Serie 2"},
        {112, 0x1602, kCharacter, "Gnarly Tree Rex", "Spezial"},
        {113, 0x1206, kCharacter, "LightCore Shroomboom", "LightCore"},
        {114, 0x1214, kCharacter, "Iridescent Eye Brawl", "Selten"},
        {115, 0x1011, kCharacter, "Glow in the Dark Fright Rider", "Selten"},
        {0, 0x1801, kCharacter, "Series 2 Whirlwind", "Serie 2"},
        {0, 0x1812, kCharacter, "Stone Whirlwind", "Selten"},
        {0, 0x1C02, kCharacter, "Polar Whirlwind", "Spezial"},
        {0, 0x2805, kCharacter, "Horn Blast Whirlwind", "Serie 3"},
        {1, 0x1801, kCharacter, "Series 2 Sonic Boom", "Serie 2"},
        {1, 0x1811, kCharacter, "Glow in the Dark Sonic Boom", "Selten"},
        {1, 0x1813, kCharacter, "Sparkle Sonic Boom", "Selten"},
        {2, 0x2206, kCharacter, "LightCore Warnado", "LightCore"},
        {3, 0x1801, kCharacter, "Series 2 Lightning Rod", "Serie 2"},
        {3, 0x1814, kCharacter, "Iridescent Lightning Rod", "Selten"},
        {4, 0x1801, kCharacter, "Series 2 Bash", "Serie 2"},
        {5, 0x1801, kCharacter, "Series 2 Terrafin", "Serie 2"},
        {5, 0x2805, kCharacter, "Knockout Terrafin", "Serie 3"},
        {7, 0x1206, kCharacter, "LightCore Prism Break", "LightCore"},
        {7, 0x1214, kCharacter, "Flocked Prism Break", "Selten"},
        {7, 0x1801, kCharacter, "Series 2 Prism Break", "Serie 2"},
        {7, 0x2805, kCharacter, "Hyper Beam Prism Break", "Serie 3"},
        {9, 0x1206, kCharacter, "LightCore Eruptor", "LightCore"},
        {9, 0x1801, kCharacter, "Series 2 Eruptor", "Serie 2"},
        {9, 0x1814, kCharacter, "Flocked Eruptor", "Selten"},
        {9, 0x2805, kCharacter, "Lava Barf Eruptor", "Serie 3"},
        {9, 0x2C02, kCharacter, "Volcanic Eruptor", "Spezial"},
        {10, 0x1801, kCharacter, "Series 2 Ignitor", "Serie 2"},
        {10, 0x1C03, kCharacter, "Legendary Ignitor", "Legend\xC3\xA4r"},
        {11, 0x1002, kCharacter, "Special Flameslinger", "Spezial"},
        {11, 0x1801, kCharacter, "Series 2 Flameslinger", "Serie 2"},
        {12, 0x1801, kCharacter, "Series 2 Zap", "Serie 2"},
        {13, 0x2206, kCharacter, "LightCore Wham Shell", "LightCore"},
        {14, 0x1801, kCharacter, "Series 2 Gill Grunt", "Serie 2"},
        {14, 0x2805, kCharacter, "Anchors Away Gill Grunt", "Serie 3"},
        {15, 0x1801, kCharacter, "Series 2 Slam Bam", "Serie 2"},
        {15, 0x1C03, kCharacter, "Legendary Slam Bam", "Legend\xC3\xA4r"},
        {16, 0x1801, kCharacter, "Series 2 Spyro", "Serie 2"},
        {16, 0x2805, kCharacter, "Mega Ram Spyro", "Serie 3"},
        {16, 0x2C02, kCharacter, "Dark Mega Ram Spyro", "Dunkel"},
        {18, 0x1801, kCharacter, "Series 2 Double Trouble", "Serie 2"},
        {18, 0x1C02, kCharacter, "Royal Double Trouble", "Spezial"},
        {19, 0x1801, kCharacter, "Series 2 Trigger Happy", "Serie 2"},
        {19, 0x2805, kCharacter, "Big Bang Trigger Happy", "Serie 3"},
        {19, 0x2C02, kCharacter, "Springtime Trigger Happy", "Spezial"},
        {20, 0x1206, kCharacter, "LightCore Drobot", "LightCore"},
        {20, 0x1801, kCharacter, "Series 2 Drobot", "Serie 2"},
        {21, 0x1801, kCharacter, "Series 2 Drill Sergeant", "Serie 2"},
        {23, 0x1801, kCharacter, "Series 2 Wrecking Ball", "Serie 2"},
        {23, 0x1814, kCharacter, "Iridescent Wrecking Ball", "Selten"},
        {24, 0x2805, kCharacter, "Thorn Horn Camo", "Serie 2"},
        {25, 0x1801, kCharacter, "Series 2 Zook", "Serie 2"},
        {25, 0x1812, kCharacter, "Stone Zook", "Selten"},
        {26, 0x1801, kCharacter, "Series 2 Stealth Elf", "Serie 2"},
        {26, 0x1C03, kCharacter, "Legendary Stealth Elf", "Legend\xC3\xA4r"},
        {26, 0x2805, kCharacter, "Ninja Stealth Elf", "Serie 3"},
        {26, 0x2C02, kCharacter, "Dark Stealth Elf", "Dunkel"},
        {27, 0x1801, kCharacter, "Series 2 Stump Smash", "Serie 2"},
        {27, 0x1814, kCharacter, "Flocked Stump Smash", "Selten"},
        {29, 0x1206, kCharacter, "LightCore Hex", "LightCore"},
        {29, 0x1801, kCharacter, "Series 2 Hex", "Serie 2"},
        {30, 0x1801, kCharacter, "Series 2 Chop Chop", "Serie 2"},
        {30, 0x1804, kCharacter, "Pearl Chop Chop", "Selten"},
        {30, 0x2805, kCharacter, "Twin Blade Chop Chop", "Serie 3"},
        {32, 0x1801, kCharacter, "Series 2 Cynder", "Serie 2"},
        {32, 0x1811, kCharacter, "Glow in the Dark Cynder", "Selten"},
        {32, 0x2805, kCharacter, "Phantom Cynder", "Serie 3"},
        // Trap Team's variants (year 3)
        {453, 0x3403, kCharacter, "Legendary Blades", "Legend\xC3\xA4r"},
        {455, 0x3402, kCharacter, "Nitro Head Rush", "Spezial"},
        {458, 0x3402, kCharacter, "Dark Wildfire", "Dunkel"},
        {462, 0x3402, kCharacter, "Dark Snap Shot", "Dunkel"},
        {463, 0x3402, kCharacter, "Winterfest Lob-Star", "Spezial"},
        {468, 0x3403, kCharacter, "Legendary Deja Vu", "Legend\xC3\xA4r"},
        {469, 0x3402, kCharacter, "King Cobra Cadabra", "Spezial"},
        {470, 0x3403, kCharacter, "Legendary Jawbreaker", "Legend\xC3\xA4r"},
        {474, 0x3403, kCharacter, "Legendary Bushwhack", "Legend\xC3\xA4r"},
        {476, 0x3402, kCharacter, "Dark Food Fight", "Dunkel"},
        {478, 0x3402, kCharacter, "Nitro Krypt King", "Spezial"},
        {507, 0x3402, kMini, "Eggcellent Weeruptor", "Spezial"},
        {508, 0x3402, kMini, "Power Punch Pet Vac", "Spezial"},
        {540, 0x3402, kMini, "Gnarly Barkley", "Spezial"},
        {0, 0x3810, kCharacter, "Eon's Elite Whirlwind", "Elite"},
        {5, 0x3810, kCharacter, "Eon's Elite Terrafin", "Elite"},
        {9, 0x3810, kCharacter, "Eon's Elite Eruptor", "Elite"},
        {14, 0x3810, kCharacter, "Eon's Elite Gill Grunt", "Elite"},
        {16, 0x3810, kCharacter, "Eon's Elite Spyro", "Elite"},
        {19, 0x3810, kCharacter, "Eon's Elite Trigger Happy", "Elite"},
        {26, 0x3810, kCharacter, "Eon's Elite Stealth Elf", "Elite"},
        {30, 0x3810, kCharacter, "Eon's Elite Chop Chop", "Elite"},
        {14, 0x3805, kCharacter, "Tidal Wave Gill Grunt", "Serie 4"},
        {100, 0x3805, kCharacter, "Full Blast Jet Vac", "Serie 3"},
        {108, 0x3805, kCharacter, "Fizzy Frenzy Pop Fizz", "Serie 3"},
        {113, 0x3805, kCharacter, "Sure Shot Shroomboom", "Serie 2"},
        {3004, 0x3805, kCharacter, "Hog Wild Fryno", "Serie 2"},
        {108, 0x3C02, kCharacter, "Love Potion Pop Fizz", "Spezial"},
        {230, 0x3403, kItem, "Legendary Hand of Fate", "Legend\xC3\xA4r"},
        {201, 0x0002, kItem, "Platinum Hidden Treasure", "Platin"},
        {208, 0x1602, kItem, "Golden Dragonfire Cannon", "Gold"},
    };
    return v;
}
const std::vector<VillainName>& villains() {
    static const std::vector<VillainName> v = {
        {1001, "Chompy Mage", 217}, {1002, "Dr. Krankcase", 214}, {1003, "Wolfgang", 213}, {1004, "Chef Pepper Jack", 215},
        {1005, "Nightshade", 218}, {1006, "Luminous", 219}, {1007, "Golden Queen", 216}, {1008, "Dreamcatcher", 212},
        {1009, "Gulper", 211}, {1010, "Kaos", 220}, {1011, "Cuckoo Clocker", 217}, {1012, "Buzzer Beak", 212},
        {1013, "Shield Shredder", 217}, {1014, "Cross Crow", 211}, {1015, "Bone Chompy", 213}, {1016, "Brawl & Chain", 211},
        {1017, "Bomb Shell", 210}, {1018, "Masker Mind", 213}, {1019, "Chill Bill", 211}, {1020, "Sheep Creep", 217},
        {1021, "Shrednaught", 214}, {1022, "Chomp Chest", 216}, {1023, "Broccoli Guy", 217}, {1024, "Rage Mage", 210},
        {1025, "Lob Goblin", 219}, {1026, "Chompy", 217}, {1027, "Fisticuffs", 218}, {1028, "Trolling Thunder", 214},
        {1029, "Hood Sickle", 213}, {1030, "Bruiser Cruiser", 214}, {1031, "Brawlrus", 214}, {1032, "Tussle Sprout", 216},
        {1033, "Krankenstein", 212}, {1034, "Scrap Shooter", 215}, {1035, "Slobber Trap", 211}, {1036, "Grinnade", 215},
        {1037, "Bad Juju", 212}, {1038, "Blaster-Tron", 219}, {1039, "Tae Kwon Crow", 218}, {1040, "Pain-Yatta", 210},
        {1041, "Smoke Scream", 215}, {1042, "Eye Five", 219}, {1043, "Grave Clobber", 216}, {1044, "Threatpack", 211},
        {1045, "Mab Lobs", 214}, {1046, "Eye Scream", 218},
    };
    return v;
}
const VillainName* villain(uint16_t id) { return id > 1000 && id <= 1000 + villains().size() ? &villains()[id - 1001u] : nullptr; }

std::string file_of(const Figure& f) { return tag_path(f); }

// The catalog has the designs by the numbers of the game's own files (Crystal_212_14 is 212, 0x300E). Seven traps
// of the figure collections for emulators carry another one.
static uint16_t trap_variant(uint16_t id, uint16_t variant) {
    static constexpr uint16_t kOther[][3] = {{210, 0x3014, 0x3015}, {212, 0x300D, 0x300E}, {214, 0x3000, 0x3001}, {216, 0x3000, 0x3004},
                                             {216, 0x3013, 0x3012}, {218, 0x3000, 0x3018}, {219, 0x3000, 0x3015}};
    for (const auto& o : kOther) if (o[0] == id && o[1] == variant) return o[2];
    return variant;
}
const Figure* find(uint16_t id, uint16_t variant) {
    if (tag::is_trap(id)) variant = trap_variant(id, variant);
    const Figure* plain = nullptr;
    for (const Figure& f : catalog()) {
        if (f.id != id) continue;
        if (f.variant == variant) return &f;
        if (!plain) plain = &f;
    }
    return plain;
}
static uint32_t slot_key(const Slot& s) {
    const Figure* f = find(tag::id(s.tag), tag::variant(s.tag));
    return f ? key(*f) : key(tag::id(s.tag), tag::variant(s.tag));
}

// the slot with this figure; its file may have another name than ours (copied there by hand)
static Slot* slot_of(const Figure& f) {
    for (Slot& s : g_slot) if (s.used && (s.path == tag_path(f) || slot_key(s) == key(f))) return &s;
    return nullptr;
}
static std::string path_of(const Figure& f) { const Slot* s = slot_of(f); return s ? s->path : tag_path(f); }

std::vector<Placed> placed() {
    std::lock_guard<std::mutex> lk(g_m);
    std::vector<Placed> v;
    for (int i = 0; i < kSlots; i++) {
        const Slot& s = g_slot[i];
        if (s.used && (!s.leaving || s.back))
            v.push_back({i, tag::id(s.tag), (uint16_t)slot_key(s), std::filesystem::path(s.path).stem().string()});
    }
    return v;
}
bool place(const std::vector<const Figure*>& figures, bool replace, const std::vector<uint32_t>& keep) {
    std::lock_guard<std::mutex> lk(g_m);
    std::vector<std::string> paths;
    for (const Figure* f : figures) {  // before anything is taken off
        const std::string path = path_of(*f);
        std::error_code ec;
        std::array<uint8_t, kTagSize> t;
        if (slot_of(*f)) {}
        else if (!std::filesystem::exists(path, ec)) { if (!write_tag(path, blank_tag(f->id, f->variant))) return false; }
        else if (!read_tag(path, t) || !usable(t)) { LOG("[portal] %s cannot be used", path.c_str()); return false; }
        paths.push_back(path);
    }
    bool comes[3] = {figures.empty(), false, false}, took = false;
    for (const Figure* f : figures) comes[place_of(f->id)] = true;
    comes[kPlayers] &= replace;
    for (int i = 0; i < kSlots; i++) {
        Slot& s = g_slot[i];
        if (!s.used || !comes[place_of(tag::id(s.tag))]) continue;
        if (std::find(keep.begin(), keep.end(), slot_key(s)) != keep.end()) continue;
        // a half that stays (only the other one is swapped) is not lifted
        bool stays = false;
        for (const std::string& path : paths) stays |= s.path == path;
        if (!stays) { took |= s.visible(); take(i); }
    }
    bool all = true;
    for (const std::string& path : paths) all &= put(path, took ? kPause : 0);
    save_active();
    return all;
}
void remove(int slot) {
    if (slot < 0 || slot >= kSlots) return;
    std::lock_guard<std::mutex> lk(g_m);
    take(slot);
    save_active();
}

bool trap_info(const Figure& trap, tag::TrapInfo& info) {
    std::lock_guard<std::mutex> lk(g_m);
    const std::string path = path_of(trap);
    auto it = g_traps.find(path);
    if (it == g_traps.end()) {  // the file is as new as the tag on the portal
        std::array<uint8_t, kTagSize> image;
        std::error_code ec;
        std::pair<bool, tag::TrapInfo> e{};
        e.first = std::filesystem::exists(path, ec) && read_tag(path, image) && tag::read_trap(image, e.second);
        it = g_traps.emplace(path, std::move(e)).first;
    }
    info = it->second.second;
    for (const Slot& s : g_slot)
        if (s.used && s.edit && s.path == path) tag::put_villain(info, s.villain, s.evolved);
    return it->second.first;
}
bool set_villain(const Figure& trap, uint16_t villain, bool evolved) {
    if (trap.kind != kTrap || (villain && !portal::villain(villain))) return false;
    std::lock_guard<std::mutex> lk(g_m);
    const std::string path = path_of(trap);
    for (int i = 0; i < kSlots; i++) {
        Slot& s = g_slot[i];
        if (!s.used || s.path != path) continue;
        if (s.visible()) {
            tag::TrapInfo info;
            if (!tag::read_trap(s.tag, info)) return false;
            s.edit = true;
            s.villain = villain;
            s.evolved = evolved;
            take(i, !s.leaving || s.back);
            return true;
        }
        if (!edit_trap(s.tag, villain, evolved)) return false;
        return write_tag(path, s.tag);
    }
    std::array<uint8_t, kTagSize> image;
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) image = blank_tag(trap.id, trap.variant);
    else if (!read_tag(path, image)) return false;
    if (!edit_trap(image, villain, evolved)) return false;
    return write_tag(path, image);
}

bool figure_info(const Figure& f, tag::FigureInfo& info) {
    std::lock_guard<std::mutex> lk(g_m);
    const std::string path = path_of(f);
    for (const Slot& s : g_slot) {
        if (!s.used || s.path != path) continue;
        if (!tag::read_figure(s.tag, info)) return false;
        for (const auto& c : s.changes) c(info);
        return true;
    }
    std::array<uint8_t, kTagSize> image;
    std::error_code ec;
    return std::filesystem::exists(path, ec) && read_tag(path, image) && tag::read_figure(image, info);
}
bool edit_figure(const Figure& f, std::function<void(tag::FigureInfo&)> change) {
    if (f.kind == kTrap) return false;
    std::lock_guard<std::mutex> lk(g_m);
    const std::string path = path_of(f);
    for (int i = 0; i < kSlots; i++) {
        Slot& s = g_slot[i];
        if (!s.used || s.path != path) continue;
        tag::FigureInfo info;
        if (!tag::read_figure(s.tag, info)) return false;
        if (s.visible()) {
            s.edit = true;  // put() then lets it come back instead of staying
            s.changes.push_back(std::move(change));
            take(i, !s.leaving || s.back);
            return true;
        }
        if (!change_figure(s.tag, {change})) return false;
        return write_tag(path, s.tag);
    }
    std::array<uint8_t, kTagSize> image;
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) image = blank_tag(f.id, f.variant);
    else if (!read_tag(path, image)) return false;
    if (!change_figure(image, {change})) return false;
    return write_tag(path, image);
}

bool writing() {
    std::lock_guard<std::mutex> lk(g_m);
    for (const Slot& s : g_slot)
        if (s.used && (s.leaving || s.edit || (s.written != Clock::time_point{} && Clock::now() - s.written < (s.open ? kSaveLost : milliseconds(500))))) return true;
    return false;
}

// ---- save states: the game remembers what it has read from the figures and which it has announced, so the
// portal goes back with it; the figures' files too (swap_state.cpp has copied them before)
void ss_save(ss::Writer& w) {
    std::lock_guard<std::mutex> lk(g_m);
    w.u8(g_active);
    w.u8(g_counter);
    w.u32((uint32_t)g_last_slot);
    w.u32((uint32_t)g_answers.size());
    for (const Report& r : g_answers) w.pod(r);
    for (const Slot& s : g_slot) {
        w.str(s.path);
        w.pod(s.tag);
        w.u8(s.used);
        w.u8(s.status);
        w.str(std::string(s.queued.begin(), s.queued.end()));
        w.u32(s.wait);
        w.u8((uint8_t)(s.leaving | s.back << 1 | s.edit << 2 | s.evolved << 3));
        w.u32(s.villain);
    }
    w.u32((uint32_t)g_transfers.size());  // the game waits for their callbacks
    for (const Transfer& t : g_transfers) w.pod(t);
}
void ss_load(ss::Reader& r) {
    std::lock_guard<std::mutex> lk(g_m);
    g_active = r.u8() != 0;
    g_counter = r.u8();
    g_last_slot = (int)r.u32();
    g_answers.clear();
    for (uint32_t n = r.u32(); n && r.ok; n--) g_answers.push_back(r.pod<Report>());
    for (Slot& s : g_slot) {
        s.path = r.str();
        if (!s.path.empty()) s.path = folder() + "/" + std::filesystem::path(s.path).filename().string();  // the folder may have moved
        s.tag = r.pod<std::array<uint8_t, kTagSize>>();
        s.used = r.u8() != 0;
        s.status = r.u8();
        const std::string q = r.str();
        s.queued.assign(q.begin(), q.end());
        s.wait = r.u32();
        const uint8_t flags = r.u8();
        s.leaving = flags & 1; s.back = flags & 2; s.edit = flags & 4; s.evolved = flags & 8;
        s.villain = (uint16_t)r.u32();
        s.written = s.leave_since = {};
        s.open = false;
        s.changes.clear();  // none are open when a state is made
        if (!s.used || !r.ok) continue;
        write_tag(s.path, s.tag);
        tag::TrapInfo info;
        if (tag::is_trap(tag::id(s.tag)) && tag::read_trap(s.tag, info))
            LOG("[state] %s with villain %u is back", std::filesystem::path(s.path).stem().string().c_str(), info.villains[0].id);
    }
    g_transfers.clear();
    for (uint32_t n = r.u32(); n && r.ok; n--) g_transfers.push_back(r.pod<Transfer>());
    g_wake.notify_one();
    save_active();
}
}  // namespace portal
