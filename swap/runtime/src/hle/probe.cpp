// Research aid, off unless WWHD_PROBE is set: looks at the game's script variables by name while it runs.
// WWHD_PROBE='<frame>:<command>;...'  (frame: calls of the game's frame function; +<n>: n frames after the first level's
// play begins)   commands:
//   get PATH            prints a variable; PATH = object[.field|.N|.last|.*]...  (names may contain blanks, no dots)
//   deep PATH           the same with everything below it
//   watch PATH          from now on: a line whenever its text changes
//   set PATH=NUMBER     a whole number or float, as the variable's own type demands
//   hold PATH=NUMBER    the same in every frame
//   release             ends all holds
//   ref PATH=OBJECT     lets a reference point to a named object (or 'null')
//   warp REGEX/x,y,z    player 1 to an actor (plus an offset)
//   scripts, locals, local, each, pools: see run()
//   names REGEX         named objects of all loaded streams
//   pools               the engine's memory pools
//   streams             loaded streams and the request/loading words
// Layouts: docs/GAME.md, chapter 2.
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <regex>
#include <string>
#include <vector>

#include "../runtime.h"
#include "gate_cheat.h"
#include "life_cheat.h"
#include "villain_cheat.h"

namespace render { uint64_t frame_count(); }

namespace {
constexpr uint32_t kFrame = 0x02006C28, kContext = 0x101820A4, kBootstrap = 0x101820A8, kGlobal = 0x101820B4;
constexpr uint32_t kMessage = 0x1015B8F0, kLoadingFile = 0x1015A980, kAssign = 0x021F82CC;
constexpr uint32_t kFloatMeta = 0x101C3AF0, kStringInfoMeta = 0x101C4208;

PpcFunc g_next = nullptr;
bool ok(uint32_t p) { return p >= 0x10000000 && p < 0x4FFFFF00 && !(p & 3); }
uint32_t rd(uint32_t p) { return ok(p) ? ld32(p) : 0; }
std::string name_of(uint32_t p) {
    const uint32_t s = p & ~1u;
    return s >= 0x10000000 && s < 0x4FFFFF00 ? mem::read_cstr(s).substr(0, 120) : "";
}
// class name: object -> vtable -> +C getMeta(); the meta object is an igNamedObject
std::string class_of(Cpu* c, uint32_t o) {
    if (!ok(o) || !ok(rd(o))) return "?";
    const uint32_t fn = rd(rd(o) + 0x0C + 0);
    if (fn < 0x02000000 || fn >= 0x03000000) return "?";
    const uint32_t meta = guest_call(c, fn, {o});
    return ok(meta) ? name_of(rd(meta + 8)) : "?";
}
std::vector<uint32_t> items(uint32_t list) {
    std::vector<uint32_t> v;
    const uint32_t n = rd(list + 8), d = rd(list + 0x14);
    if (ok(d) && n < 200000)
        for (uint32_t i = 0; i < n; i++) v.push_back(rd(d + 4 * i));
    return v;
}
// all loaded streams: bootstrap, global, and the slots of the load context; each may have a chain of parts (+C8)
std::vector<uint32_t> directories() {
    std::vector<uint32_t> v;
    auto chain = [&](uint32_t d) { for (int i = 0; ok(d) && i < 32; i++, d = rd(d + 0xC8)) v.push_back(d); };
    chain(rd(kBootstrap));
    chain(rd(kGlobal));
    const uint32_t ctx = rd(kContext);
    if (ok(ctx))
        for (uint32_t i = 0; i < rd(ctx + 0x10) && i < 64; i++) chain(rd(rd(ctx + 0x18) + 12 * i));
    return v;
}
std::vector<uint32_t> roots(uint32_t dir) { return items(rd(rd(dir + 0xC0) + 0x14)); }
uint32_t find_object(const std::string& n) {
    for (uint32_t d : directories())
        for (uint32_t o : roots(d))
            if (ok(o) && name_of(rd(o + 8)) == n) return o;
    return 0;
}
std::string text16(uint32_t p) {
    std::string s;
    for (; p >= 0x10000000 && p < 0x4FFFFF00 && s.size() < 80; p += 2) {
        const uint16_t ch = ld16(p);
        if (!ch) break;
        s += ch < 128 ? (char)ch : '?';
    }
    return s;
}
struct Var { uint32_t o = 0; std::string cls; };
std::string show(Cpu* c, uint32_t o, int depth) {
    if (!o) return "null";
    const std::string cls = class_of(c, o);
    char b[96];
    if (cls == "ValueInfo") {
        const uint32_t v = rd(o + 0x20);
        float f;
        memcpy(&f, &v, 4);
        if (rd(o + 0x1C) == ld32(kFloatMeta)) snprintf(b, sizeof b, "%g", f);
        else snprintf(b, sizeof b, "%d", (int)v);
        return b;
    }
    if (cls == "StringInfo") return "'" + name_of(rd(o + 8)) + "' \"" + text16(rd(o + 0x18)) + "\"";
    if (cls == "ScriptReference" || cls == "PlacementReference" || cls == "ScriptSetReference" || cls == "AttachNodeReference") return "-> " + show(c, rd(o + 0x1C), depth - 1);
    snprintf(b, sizeof b, "%s@%08X '", cls.c_str(), o);
    std::string s = b + name_of(rd(o + 8)) + "'";
    if (cls == "ScriptSet") {
        const auto v = items(rd(o + 0x18));
        s += " set of " + std::to_string(v.size());
        if (depth > 0)
            for (size_t i = 0; i < v.size() && i < 24; i++) s += (i ? ", " : ": ") + show(c, v[i], 0);
    } else if (cls == "ScriptStructure" && depth > 0) {
        for (uint32_t f : items(rd(o + 0x18))) s += "\n[probe]     ." + name_of(rd(f + 8)) + " = " + show(c, f, depth - 1);
    }
    return s;
}
uint32_t resolve(Cpu* c, const std::string& path) {
    size_t at = path.find('.');
    uint32_t o = find_object(path.substr(0, at));
    while (o && at != std::string::npos) {
        const size_t e = path.find('.', at + 1);
        const std::string f = path.substr(at + 1, e == std::string::npos ? e : e - at - 1);
        at = e;
        std::string cls = class_of(c, o);
        for (int i = 0; i < 4 && cls.size() > 9 && cls.substr(cls.size() - 9) == "Reference"; i++) o = rd(o + 0x1C), cls = o ? class_of(c, o) : "";
        if (!o) return 0;
        const auto v = items(rd(o + 0x18));
        uint32_t hit = 0;
        if (cls == "ScriptSet") {
            if (f == "last" && !v.empty()) hit = v.back();
            else if ((size_t)atoi(f.c_str()) < v.size()) hit = v[atoi(f.c_str())];
        } else {
            for (uint32_t x : v)
                if (ok(x) && name_of(rd(x + 8)) == f) { hit = x; break; }
        }
        o = hit;
    }
    return o;
}
void put(uint32_t o, double x) {
    if (!o) return;
    if (rd(o + 0x1C) == ld32(kFloatMeta)) stf32(o + 0x20, (float)x);
    else st32(o + 0x20, (uint32_t)(int32_t)x);
}

// placed actors (and their clones) that run a script whose name matches
std::vector<uint32_t> actors(Cpu* c, const std::string& pattern) {
    const std::regex re(pattern, std::regex::icase);
    std::vector<uint32_t> v;
    for (uint32_t d : directories())
        for (uint32_t o : roots(d)) {
            if (!ok(o) || class_of(c, o) != "tfbActorInfo") continue;
            std::vector<uint32_t> all = items(rd(o + 0x58));
            all.insert(all.begin(), o);
            for (uint32_t a : all)
                if (ok(a) && rd(a + 0xA8) && std::regex_search(name_of(rd(rd(a + 0xA8) + 8)), re)) v.push_back(a);
        }
    return v;
}
uint32_t local_var(uint32_t actor, const std::string& n) {
    for (uint32_t x : items(rd(actor + 0xB0)))
        if (ok(x) && name_of(rd(x + 8)) == n) return x;
    return 0;
}

struct Step { uint64_t at; std::string cmd; };
std::vector<Step> g_later;  // "+n:command": n frames after a figure can be moved in the first level
uint64_t g_start = 0;
std::vector<Step> g_steps;
struct Watch { std::string path, last; };
std::vector<Watch> g_watch;
struct Hold { std::string path; double v; };
std::vector<Hold> g_hold;
uint64_t g_frame = 0;

void run(Cpu* c, const std::string& cmd) {
    const size_t sp = cmd.find(' ');
    const std::string op = cmd.substr(0, sp), arg = sp == std::string::npos ? "" : cmd.substr(sp + 1);
    const size_t eq = arg.rfind('=');
    const std::string left = arg.substr(0, eq), right = eq == std::string::npos ? "" : arg.substr(eq + 1);
    if (op == "get") LOG("[probe] %llu %s = %s", (unsigned long long)g_frame, arg.c_str(), show(c, resolve(c, arg), 2).c_str());
    else if (op == "deep") LOG("[probe] %llu %s = %s", (unsigned long long)g_frame, arg.c_str(), show(c, resolve(c, arg), 4).c_str());
    else if (op == "watch") g_watch.push_back({arg, "\1"});
    else if (op == "set") put(resolve(c, left), atof(right.c_str())), LOG("[probe] %llu set %s: %s", (unsigned long long)g_frame, left.c_str(), show(c, resolve(c, left), 0).c_str());
    else if (op == "hold") g_hold.push_back({left, atof(right.c_str())});
    else if (op == "release") g_hold.clear();
    else if (op == "revive") life_cheat::revive_all();
    else if (op == "cheat") {  // cheat life|gate|time|trap|quest=0|1
        const bool on = right == "1";
        if (left == "life") life_cheat::set_invincible(on);
        if (left == "gate") gate_cheat::set_enabled(on);
        if (left == "time") villain_cheat::set_time_enabled(on);
        if (left == "trap") villain_cheat::set_trap_enabled(on);
        if (left == "quest") villain_cheat::set_quest_enabled(on);
        LOG("[probe] %llu tv %llu cheat %s %d", (unsigned long long)g_frame, (unsigned long long)render::frame_count(), left.c_str(), on);
    }
    else if (op == "ref") {
        const uint32_t o = resolve(c, left), t = right == "null" ? 0 : find_object(right);
        if (o && (t || right == "null")) {
            const uint32_t old = rd(o + 0x1C);
            st32(o + 0x1C, t);
            guest_call(c, kAssign, {old, t});
        }
        LOG("[probe] %llu ref %s (%08X): %s", (unsigned long long)g_frame, left.c_str(), o, show(c, o, 0).c_str());
    } else if (op == "names") {
        const std::regex re(arg, std::regex::icase);
        int n = 0;
        for (uint32_t d : directories())
            for (uint32_t o : roots(d))
                if (ok(o) && std::regex_search(name_of(rd(o + 8)), re) && n++ < 200) LOG("[probe]   %08X %s '%s'", o, class_of(c, o).c_str(), name_of(rd(o + 8)).c_str());
    } else if (op == "warp") {  // warp REGEX/dx,dy,dz: player 1 to the first active actor whose name matches (setVector, vtable +DC)
        const size_t slash = arg.rfind('/');
        const std::regex re(arg.substr(0, slash), std::regex::icase);
        float d[3] = {};
        sscanf(arg.c_str() + slash + 1, "%f,%f,%f", &d[0], &d[1], &d[2]);
        const uint32_t player = rd(resolve(c, "portal player interface.players playing.0.minion data.creature info.creature") + 0x1C);
        uint32_t to = 0;
        for (uint32_t a : actors(c, "."))
            if (std::regex_search(name_of(rd(a + 8)), re) && rd(a + 0x54) != 5) { to = a; break; }
        LOG("[probe] %llu warp %08X to %08X '%s'", (unsigned long long)g_frame, player, to, name_of(rd(to + 8)).c_str());
        if (player && to) {
            c->r[1] -= 0x40;
            const uint32_t v = (c->r[1] + 0x20) & ~0xFu;
            for (int i = 0; i < 3; i++) stf32(v + 4 * i, ldf32(to + 0x3C + 4 * i) + d[i]);
            guest_call(c, rd(rd(player) + 0xDC), {player, v});
        }
    } else if (op == "hpof") {  // hpof REGEX=n: the health of the creatures whose actor has such a name; without =n only shown
        const std::regex re(left, std::regex::icase);
        const auto v = items(rd(rd(resolve(c, "ALL Target Infos") + 0x1C) + 0x18));
        for (uint32_t o : v) {
            uint32_t hp = 0, who = 0;
            for (uint32_t f : items(rd(o + 0x18))) {
                const std::string n = name_of(rd(f + 8));
                if (n == "hp") hp = f;
                if (n == "creature") who = rd(f + 0x1C);
            }
            if (!hp || !who || !std::regex_search(name_of(rd(who + 8)), re)) continue;
            LOG("[probe] %llu '%s' at %.1f %.1f %.1f state %u health %s", (unsigned long long)g_frame, name_of(rd(who + 8)).c_str(), ldf32(who + 0x3C), ldf32(who + 0x40), ldf32(who + 0x44), rd(who + 0x54), show(c, hp, 0).c_str());
            if (!right.empty()) put(hp, atof(right.c_str()));
        }
    } else if (op == "wake") {  // wake REGEX: they become active when the player is near (activation range, deactivation buffer)
        const std::regex re(arg, std::regex::icase);
        for (uint32_t a : actors(c, "."))
            if (rd(a + 0x54) == 2 && std::regex_search(name_of(rd(a + 8)), re)) {
                LOG("[probe] %llu wake '%s'", (unsigned long long)g_frame, name_of(rd(a + 8)).c_str());
                stf32(a + 0xD0, 350);
                stf32(a + 0xD4, 75);
            }
    } else if (op == "actors") {  // actors REGEX: placed actors by name
        const std::regex re(arg, std::regex::icase);
        for (uint32_t a : actors(c, "."))
            if (rd(a + 0x54) != 5 && std::regex_search(name_of(rd(a + 8)), re))
                LOG("[probe] %llu %08X '%s' id %d state %u at %.1f %.1f %.1f script %s", (unsigned long long)g_frame, a, name_of(rd(a + 8)).c_str(), (int)rd(a + 0x20), rd(a + 0x54),
                    ldf32(a + 0x3C), ldf32(a + 0x40), ldf32(a + 0x44), name_of(rd(rd(a + 0xA8) + 8)).substr(name_of(rd(rd(a + 0xA8) + 8)).find_last_of('/') + 1).c_str());
    } else if (op == "each") {  // each PATH/field/field...
        std::vector<std::string> f;
        for (size_t at = 0; at <= arg.size();) {
            const size_t e = std::min(arg.find('/', at), arg.size());
            f.push_back(arg.substr(at, e - at));
            at = e + 1;
        }
        const size_t n = items(rd(resolve(c, f[0]) + 0x18)).size();
        for (size_t i = 0; i < n; i++) {
            std::string l;
            for (size_t k = 1; k < f.size(); k++) l += (k > 1 ? " | " : "") + show(c, resolve(c, f[0] + "." + std::to_string(i) + "." + f[k]), 0);
            LOG("[probe]   %zu: %s", i, l.c_str());
        }
    } else if (op == "scripts" || op == "locals" || op == "local") {  // local REGEX/variable=number
        const size_t slash = left.rfind('/');
        for (uint32_t a : actors(c, op == "local" ? left.substr(0, slash) : arg)) {
            if (rd(a + 0x54) == 5) continue;  // a template
            LOG("[probe] %llu %08X '%s' script '%s' id %d state %u at %.1f %.1f %.1f locals %u", (unsigned long long)g_frame, a, name_of(rd(a + 8)).c_str(),
                name_of(rd(rd(a + 0xA8) + 8)).c_str(), (int)rd(a + 0x20), rd(a + 0x54), ldf32(a + 0x3C), ldf32(a + 0x40), ldf32(a + 0x44), rd(rd(a + 0xB0) + 8));
            if (op == "locals")
                for (uint32_t x : items(rd(a + 0xB0))) LOG("[probe]     $%s = %s", name_of(rd(x + 8)).c_str(), show(c, x, 0).c_str());
            if (op == "local") put(local_var(a, left.substr(slash + 1)), atof(right.c_str()));
        }
    } else if (op == "pools") {
        for (uint32_t i = 0, p; i < 64; i++)
            if ((p = guest_call(c, 0x0221E3D0, {i})), true)  // igGetMemoryPool(index)
            if (ok(p)) LOG("[probe] %llu pool %2u %-28s size %9u used %9u peak %9u smallest rest %u", (unsigned long long)g_frame, rd(p + 0xC),
                           name_of(rd(p + 0x48)).c_str(), rd(p + 0x14), rd(p + 0x3C), rd(p + 0x40), rd(p + 0x50));
    } else if (op == "streams") {
        const uint32_t ctx = rd(kContext), m = rd(kMessage);
        LOG("[probe] %llu request %08X \"%s\" loading %08X", (unsigned long long)g_frame, rd(m + 8), text16(rd(m + 8)).c_str(), ld32(kLoadingFile));
        for (uint32_t i = 0; ok(ctx) && i < rd(ctx + 0x10) && i < 64; i++) {
            const uint32_t s = rd(ctx + 0x18) + 12 * i, d = rd(s);
            if (d) LOG("[probe]   slot %u dir %08X, first word names '%s' '%s', %u objects", i, d, name_of(rd(d + 8)).c_str(), name_of(rd(rd(d + 0xC0) + 8)).c_str(), (unsigned)roots(d).size());
        }
    }
}

void frame(Cpu* c) {
    g_frame++;
    const uint32_t m = rd(kMessage), req = m ? rd(m + 8) : 0, file = ld32(kLoadingFile);
    static uint32_t last_req = 0, last_file = 0;
    static int purge = 0;
    const bool purging = req && req != 0xFFFFFFFF && !file;
    if (req != last_req || file != last_file) {
        LOG("[probe] %llu tv %llu request %08X \"%s\" loading \"%s\"%s", (unsigned long long)g_frame, (unsigned long long)render::frame_count(), req,
            req + 1 > 1 ? text16(req).c_str() : "", file ? mem::read_cstr(file).substr(0, 80).c_str() : "", purging ? " PURGING" : "");
        last_req = req;
        last_file = file;
    }
    if (purging) purge++;
    else if (purge) LOG("[probe] %llu purge took %d calls", (unsigned long long)g_frame, purge), purge = 0;
    if (!purging && rd(kGlobal)) {
        const Cpu saved = *c;
        static int calm = 0;
        if (!g_start && !g_later.empty() && g_frame > 1060) {
            const bool there = rd(resolve(c, "portal player interface.players playing.0.minion data.creature info.creature") + 0x1C) != 0;
            calm = there && !rd(resolve(c, "Cutscene State") + 0x20) && !rd(resolve(c, "Loading Level") + 0x20) ? calm + 1 : 0;
            if (calm >= 60) {
                g_start = g_frame;
                LOG("[probe] %llu tv %llu play begins", (unsigned long long)g_frame, (unsigned long long)render::frame_count());
                for (auto& l : g_later) g_steps.push_back({l.at + g_frame, l.cmd});
                std::stable_sort(g_steps.begin(), g_steps.end(), [](const Step& a, const Step& b) { return a.at < b.at; });
                g_later.clear();
            }
        }
        while (!g_steps.empty() && g_steps.front().at <= g_frame) {
            const std::string cmd = g_steps.front().cmd;
            g_steps.erase(g_steps.begin());
            run(c, cmd);
        }
        for (auto& h : g_hold) put(resolve(c, h.path), h.v);
        for (auto& w : g_watch) {
            const std::string s = show(c, resolve(c, w.path), 1);
            if (s != w.last) LOG("[probe] %llu %s: %s", (unsigned long long)g_frame, w.path.c_str(), s.c_str()), w.last = s;
        }
        const uint32_t core = c->core;
        *c = saved;
        c->core = core;
    }
    g_next(c);
}

// WWHD_PROBE_LANGUAGE=<id>: the language is there before the game asks whether it has to show the choice
PpcFunc g_start_frames = nullptr;
void start_frames(Cpu* c) {
    const uint32_t app = c->r[3];
    LOG("[probe] startFrames: root language %d -> %s", (int)ld32(app + 0xC), getenv("WWHD_PROBE_LANGUAGE"));
    st32(app + 0xC, atoi(getenv("WWHD_PROBE_LANGUAGE")));
    g_start_frames(c);
}
}  // namespace

void probe_init() {  // main.cpp, after the other modules
    if (getenv("WWHD_PROBE_LANGUAGE")) {
        g_start_frames = dispatch::lookup(0x02006BA8);
        dispatch::set(0x02006BA8, start_frames);
    }
    const char* e = getenv("WWHD_PROBE");
    if (!e || !*e) return;
    const std::string s = e;
    for (size_t at = 0; at < s.size();) {
        size_t end = s.find(';', at);
        if (end == std::string::npos) end = s.size();
        const size_t colon = s.find(':', at);
        if (colon < end) (s[at] == '+' ? g_later : g_steps).push_back({strtoull(s.c_str() + at + (s[at] == '+'), nullptr, 10), s.substr(colon + 1, end - colon - 1)});
        at = end + 1;
    }
    std::stable_sort(g_steps.begin(), g_steps.end(), [](const Step& a, const Step& b) { return a.at < b.at; });
    g_next = dispatch::lookup(kFrame);
    dispatch::set(kFrame, frame);
}
