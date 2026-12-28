#include "script.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

#include "../runtime.h"

namespace {
constexpr uint32_t kContext = 0x101820A4, kBootstrap = 0x101820A8, kGlobal = 0x101820B4;  // tfbGame: g_ctxt, bootstrapStream, globalStream
constexpr uint32_t kMessage = 0x1015B8F0, kLoadingFile = 0x1015A980;  // SwitchLevelMessage, loadContext::_loadingFileName
constexpr uint32_t kAssign = 0x021F82CC;       // igSmartPointerAssign(old, new)
constexpr uint32_t kFloatMeta = 0x101C3AF0;    // tfbScript::FloatMeasurement::_Meta
constexpr uint32_t kSetVector = 0xDC;          // vtable of a placement: setVector(this, const igVec3f&)

enum Kind : uint8_t { kUnknown, kOther, kNumber, kReference, kStructure, kSet, kString, kActor };

Cpu* g_cpu = nullptr;
uint32_t g_generation = 1, g_last_request = 0, g_last_file = 0;
std::unordered_map<uint32_t, Kind> g_kinds;            // by vtable
std::unordered_map<std::string, uint32_t> g_globals;   // name -> object
std::unordered_map<std::string, uint32_t> g_loaded;    // the same for g_loaded_of
std::unordered_map<std::string, std::vector<uint32_t>> g_actors;
std::unordered_map<std::string, uint32_t> g_index;     // definition + field name -> place in the list
uint32_t g_loaded_of = 0, g_actors_of = 0;

bool ok(uint32_t p) { return p >= mem::kMem2Start && p < mem::kMem2End - 0x400 && !(p & 3); }
uint32_t rd(uint32_t p) { return ok(p) ? ld32(p) : 0; }

const char* cstr(uint32_t s) {  // names carry a flag in bit 0
    s &= ~1u;
    return s >= mem::kMem2Start && s < mem::kMem2End - 0x400 ? (const char*)mem::ptr(s) : "";
}
const char* raw_name(uint32_t o) { return ok(o) ? cstr(ld32(o + 8)) : ""; }

uint32_t call(uint32_t fn, std::initializer_list<uint32_t> args) {  // leaves the registers as they were
    const Cpu saved = *g_cpu;
    const uint32_t r = guest_call(g_cpu, fn, args), core = g_cpu->core;
    *g_cpu = saved;
    g_cpu->core = core;
    return r;
}

Kind kind(uint32_t o) {
    if (!g_cpu || !ok(o)) return kUnknown;
    const uint32_t vtable = ld32(o);
    if (!ok(vtable) || vtable >= 0x1021F000) return kUnknown;  // vtables lie in the program's data
    const auto it = g_kinds.find(vtable);
    if (it != g_kinds.end()) return it->second;
    const uint32_t fn = ld32(vtable + 0xC);  // getMeta()
    if (fn < 0x02000000 || fn >= 0x02850000 || (fn & 3)) return kUnknown;
    const std::string n = raw_name(call(fn, {o}));
    const auto ends = [&](const char* s) { const size_t l = strlen(s); return n.size() >= l && !n.compare(n.size() - l, l, s); };
    const Kind k = n == "ValueInfo" ? kNumber : n == "ScriptStructure" ? kStructure : n == "ScriptSet" ? kSet : n == "StringInfo" ? kString :
                   n == "tfbActorInfo" ? kActor : n == "ScriptReference" || ends("Reference") ? kReference : kOther;
    g_kinds[vtable] = k;
    return k;
}

struct List { uint32_t n = 0, at = 0; };
List list(uint32_t l) {
    List r;
    if (!ok(l)) return r;
    r.n = ld32(l + 8);
    r.at = ld32(l + 0x14);
    if (!ok(r.at) || r.n > 200000 || r.at + 4 * r.n >= mem::kMem2End) r.n = 0;
    return r;
}

// the parts of a stream hang together at +C8; each has its objects in a list
template <class F> bool each_in(uint32_t dir, F f) {  // f returns true to stop
    for (int part = 0; ok(dir) && part < 32; part++, dir = rd(dir + 0xC8)) {
        const List l = list(rd(rd(dir + 0xC0) + 0x14));
        for (uint32_t i = 0; i < l.n; i++) {
            const uint32_t o = ld32(l.at + 4 * i);
            if (ok(o) && f(o)) return true;
        }
    }
    return false;
}
template <class F> bool each_stream(F f) {
    const uint32_t ctx = rd(kContext), slots = rd(ctx + 0x10), at = rd(ctx + 0x18);
    for (uint32_t i = 0; ok(at) && i < slots && i < 64; i++)
        if (each_in(rd(at + 12 * i), f)) return true;
    return false;
}
}  // namespace

namespace script {
Cpu* cpu() { return g_cpu; }
uint32_t generation() { return g_generation; }
void forget() { g_generation++; }

bool purging() {
    const uint32_t m = rd(kMessage), request = m ? rd(m + 8) : 0;
    return request && request != 0xFFFFFFFFu && !ld32(kLoadingFile);
}
bool ready() { return g_cpu && rd(kGlobal); }

void begin(Cpu* c) {
    g_cpu = c;
    const uint32_t m = rd(kMessage), request = m ? rd(m + 8) : 0, file = ld32(kLoadingFile);
    if (request != g_last_request || file != g_last_file) g_generation++;
    g_last_request = request;
    g_last_file = file;
}
void end() {
    g_cpu = nullptr;
}

void invalidate() { g_generation++; }

Obj global(const char* name) {
    if (!ready()) return 0;
    const auto it = g_globals.find(name);
    if (it != g_globals.end() && !strcmp(raw_name(it->second), name)) return it->second;
    uint32_t hit = 0;
    const auto look = [&](uint32_t o) { return !strcmp(raw_name(o), name) && (hit = o); };
    if (!each_in(rd(kGlobal), look)) each_in(rd(kBootstrap), look);
    if (hit) g_globals[name] = hit;
    return hit;
}

Obj loaded(const char* name) {
    if (const Obj o = global(name)) return o;
    if (!ready()) return 0;
    if (g_loaded_of != g_generation) {
        g_loaded.clear();
        g_loaded_of = g_generation;
    }
    const auto it = g_loaded.find(name);
    if (it != g_loaded.end()) return it->second;
    uint32_t hit = 0;
    each_stream([&](uint32_t o) { return !strcmp(raw_name(o), name) && (hit = o); });
    return g_loaded[name] = hit;
}

Obj follow(Obj o) {
    for (int i = 0; i < 6 && kind(o) == kReference; i++) o = rd(o + 0x1C);
    return ok(o) ? o : 0;
}

Obj field(Obj o, const char* name) {
    o = follow(o);
    if (kind(o) != kStructure) return 0;
    const List l = list(ld32(o + 0x18));
    char key[128];
    snprintf(key, sizeof key, "%08X%s", ld32(o + 0x1C), name);
    const auto it = g_index.find(key);
    if (it != g_index.end() && it->second < l.n) {
        const uint32_t f = ld32(l.at + 4 * it->second);
        if (!strcmp(raw_name(f), name)) return f;
    }
    for (uint32_t i = 0; i < l.n; i++) {
        const uint32_t f = ld32(l.at + 4 * i);
        if (ok(f) && !strcmp(raw_name(f), name)) {
            g_index[key] = i;
            return f;
        }
    }
    return 0;
}

static List set_list(Obj s) {
    s = follow(s);
    return kind(s) == kSet ? list(ld32(s + 0x18)) : List{};
}
int count(Obj s) { return (int)set_list(s).n; }
Obj item(Obj s, int i) {
    const List l = set_list(s);
    if (i < 0) i = (int)l.n - 1;
    const uint32_t o = i >= 0 && (uint32_t)i < l.n ? ld32(l.at + 4 * i) : 0;
    return ok(o) ? o : 0;
}

Obj path(Obj o, const std::string& p) {
    for (size_t at = 0; o && at <= p.size();) {
        const size_t e = std::min(p.find('.', at), p.size());
        const std::string f = p.substr(at, e - at);
        at = e + 1;
        const Obj s = follow(o);
        if (kind(s) == kSet) o = item(s, f == "last" ? -1 : atoi(f.c_str()));
        else o = field(s, f.c_str());
    }
    return o;
}
Obj path(const std::string& p) {
    const size_t e = p.find('.');
    const Obj o = loaded(p.substr(0, e).c_str());
    return e == std::string::npos ? o : path(o, p.substr(e + 1));
}

bool is_number(Obj o) { return kind(follow(o)) == kNumber; }
double number(Obj o, double otherwise) {
    o = follow(o);
    if (kind(o) != kNumber) return otherwise;
    return ld32(o + 0x1C) == ld32(kFloatMeta) ? (double)ldf32(o + 0x20) : (double)(int32_t)ld32(o + 0x20);
}
double number(const std::string& p, double otherwise) { return number(path(p), otherwise); }
bool set_number(Obj o, double v) {
    o = follow(o);
    if (kind(o) != kNumber) return false;
    if (ld32(o + 0x1C) == ld32(kFloatMeta)) stf32(o + 0x20, (float)v);
    else st32(o + 0x20, (uint32_t)(int32_t)std::lround(v));
    return true;
}
bool set_number(const std::string& p, double v) { return set_number(path(p), v); }

bool set_reference(Obj r, Obj to) {
    if (kind(r) != kReference || (to && !ok(to))) return false;
    const uint32_t old = ld32(r + 0x1C);
    if (old == to) return true;
    st32(r + 0x1C, to);
    call(kAssign, {old, to});
    return true;
}

std::string name(Obj o) { return raw_name(o); }
std::string text(Obj s) {
    s = follow(s);
    std::string r;
    if (kind(s) != kString) return r;
    for (uint32_t p = ld32(s + 0x18); p >= mem::kMem2Start && p < mem::kMem2End - 2 && r.size() < 400; p += 2) {
        const uint32_t ch = ld16(p);
        if (!ch) break;
        if (ch < 0x80) r += (char)ch;
        else if (ch < 0x800) (r += (char)(0xC0 | ch >> 6)) += (char)(0x80 | (ch & 63));
        else ((r += (char)(0xE0 | ch >> 12)) += (char)(0x80 | (ch >> 6 & 63))) += (char)(0x80 | (ch & 63));
    }
    return r;
}

int state(Obj a) { return kind(a) == kActor ? (int)ld32(a + 0x54) : -1; }
int id(Obj a) { return kind(a) == kActor ? (int)ld32(a + 0x20) : -1; }
bool position(Obj a, float out[3]) {
    if (kind(a) != kActor) return false;
    for (int i = 0; i < 3; i++) out[i] = ldf32(a + 0x3C + 4 * i);
    return std::isfinite(out[0] + out[1] + out[2]);
}
bool set_position(Obj a, const float in[3]) {
    if (kind(a) != kActor) return false;
    const Cpu saved = *g_cpu;
    const uint32_t v = (g_cpu->r[1] - 0x40) & ~0xFu;  // on the guest's stack
    g_cpu->r[1] = v - 0x20;
    for (int i = 0; i < 3; i++) stf32(v + 4 * i, in[i]);
    guest_call(g_cpu, ld32(ld32(a) + kSetVector), {a, v});
    const uint32_t core = g_cpu->core;
    *g_cpu = saved;
    g_cpu->core = core;
    return true;
}
std::string script_name(Obj a) {
    if (kind(a) != kActor) return "";
    const std::string s = raw_name(rd(a + 0xA8));
    return s.substr(s.find_last_of("/\\") + 1);
}
Obj local(Obj a, const char* name) {
    if (kind(a) != kActor) return 0;
    const List l = list(ld32(a + 0xB0));
    for (uint32_t i = 0; i < l.n; i++) {
        const uint32_t v = ld32(l.at + 4 * i);
        if (ok(v) && !strcmp(raw_name(v), name)) return v;
    }
    return 0;
}

const std::vector<Obj>& actors(const std::string& file) {
    if (g_actors_of != g_generation) {
        g_actors.clear();
        g_actors_of = g_generation;
    }
    const auto it = g_actors.find(file);
    if (it != g_actors.end()) return it->second;
    std::vector<Obj>& v = g_actors[file];
    if (ready())
        each_stream([&](uint32_t o) {
            if (kind(o) != kActor) return false;
            const auto add = [&](uint32_t a) { if (state(a) >= 0 && state(a) != kTemplate && script_name(a) == file) v.push_back(a); };
            add(o);
            const List clones = list(ld32(o + 0x58));
            for (uint32_t i = 0; i < clones.n; i++) add(ld32(clones.at + 4 * i));
            return false;
        });
    return v;
}

int players() { return count(path("portal player interface.players playing")); }
Obj player(int i) { return follow(item(path("portal player interface.players playing"), i)); }
Obj player_actor(int i) { return follow(path(player(i), "minion data.creature info.creature")); }
bool cutscene() { return number(global("Cutscene State")) > 0 || number("UI Systems.movie playing") > 0; }
}  // namespace script
