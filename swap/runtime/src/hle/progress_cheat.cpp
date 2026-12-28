// The progress of the loaded save slot, changed in the game's own save values (docs/GAME.md, 7).
//
// The game keeps a slot as 250 numbers of 32 bits, the set 'SaveGame', and what all slots share as 94 numbers, the set
// 'SaveGame_Header'. Its scripts see them as one row of bits each; 'console save params' says for every parameter where
// it begins, how many bits a field has and how many fields there are. The same is done here, so nothing but those bits
// is touched, and the game goes on with the new values and saves them itself from then on.
//
// What follows from other values is worked out as the scripts do it:
//   stars (180)  4 per chapter: finished; no life lost, areas, enemies, villains, gates; everything collected; the dares
//                (time, quests, no change of figure; only once Kaos has been caught). 12 for the end of the story, 30 for
//                the arenas, 50 for the Kaos mode.
//   per cent     the stars of the chapters and of the end of the story, 100 together
//   rank         by the number of stars; every rank reached leaves a reward to be fetched in the academy
// Per cent and the number of stars of each slot are in the header: the screen with the slots shows them.
//
// Tests: WWHD_TEST_PROGRESS=<frame>:<command>%<command>...   group=all, group=none, group=<id>,<value>, all=100;
// frames count from the moment the slot is valid.
#include "progress_cheat.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <map>
#include <mutex>

#include "../runtime.h"
#include "script.h"

using namespace progress_cheat;
using lang::Text;
using lang::tr;
namespace fs = std::filesystem;

namespace {
using Clock = std::chrono::steady_clock;
constexpr uint32_t kSaveState = 0x101C42CC, kSaveName = 0x101C42D0, kSaveValues = 0x101C42D8;  // System::_saveGameMirror, _saveName, _saveObject
constexpr uint32_t kAssign = 0x021F82CC;  // igSmartPointerAssign(old, new)
constexpr int kChapters = 22, kStory = 18, kEnd = 17, kStars = 180, kRanks = 40, kKaos = 10;

constexpr Text say(const char* de, const char* en) { return {de, en}; }

// ---------------------------------------------------------------- the chapters
// From the call of 'Level - _Level Defintion' in each level's scripts. Villains are storage ids (1 to 46), figures toy ids.
struct Chapter {
    uint8_t areas, tasks, gates;
    uint8_t villains[3], quests[3];
    uint16_t gems[3];
    uint8_t hats[4];
    uint16_t seconds;
};
constexpr Chapter kChapter[kChapters] = {
    {17, 2, 4, {9, 20}, {}, {453, 470, 483}, {202, 180, 215, 158}, 690},
    {11, 2, 3, {35, 12, 32}, {35, 9}, {476, 485}, {243, 196, 193}, 560},
    {20, 3, 2, {1, 30, 23}, {30, 19, 20}, {450, 474, 454}, {213, 176, 184}, 1230},
    {18, 2, 2, {11, 19, 21}, {11, 12, 32}, {462, 481}, {169, 160, 185}, 1195},
    {19, 2, 3, {4, 17}, {1, 23}, {472}, {164, 204, 177}, 1195},
    {20, 1, 2, {16, 31, 18}, {42, 31, 4}, {463, 468}, {161, 192, 197}, 1170},
    {20, 3, 2, {42, 46, 22}, {46, 27}, {456, 478}, {170, 221, 162}, 1425},
    {24, 1, 3, {8, 29, 40}, {16, 18}, {458, 480}, {191, 186, 206}, 1075},
    {19, 3, 2, {33, 13}, {21, 17}, {464, 473, 461}, {205, 174, 181}, 745},
    {19, 2, 2, {24, 27}, {22, 40}, {465, 477}, {190, 194, 201}, 1170},
    {19, 1, 2, {2, 34}, {13, 34, 8}, {452, 455}, {163, 172}, 990},
    {19, 1, 1, {14}, {14, 2}, {451, 457}, {211, 195}, 710},
    {13, 3, 2, {3, 38}, {3, 24}, {471, 460}, {203, 178, 223}, 760},
    {17, 3, 2, {44, 36}, {33, 15}, {467, 469}, {199, 167, 165, 182}, 675},
    {12, 2, 2, {39}, {44, 36}, {466}, {188, 207}, 1230},
    {11, 2, 2, {43, 15}, {38, 39}, {475}, {212}, 950},
    {13, 1, 2, {7, 37}, {37, 43}, {479}, {155, 189, 187}, 820},
    {11, 2, 2, {41, 10}, {7, 41}, {459}, {156, 157}, 1795},
    {17, 1, 2, {5}, {5}, {484}, {218, 217, 220}, 615},
    {18, 2, 2, {6}, {6}, {482}, {235, 219, 222}, 770},
    {24, 3, 2, {28, 25}, {28, 25}, {}, {171, 179, 168, 247}, 710},
    {18, 3, 2, {45, 26}, {45, 26}, {}, {246, 166, 175}, 535},
};
// the bits of a field of 'level flags'
enum { kDone = 0, kChest1 = 1, kSafe = 4, kGate1 = 9, kAllAreas = 14, kTime = 15, kNoLoss = 16, kNoChange = 17, kEnemies = 18, kAllFound = 19 };

constexpr uint8_t kArenaHat[6] = {233, 224, 234, 236, 228, 230};
constexpr uint8_t kKaosStar[10] = {130, 133, 136, 140, 145, 150, 155, 162, 170, 180};  // the first of each level
// 'village generic vars' that are 1 in a slot with the finished story: rooms that have been shown, crystals, hints
constexpr uint8_t kVillage[] = {0, 1, 2, 3, 6, 8, 10, 11, 12, 17, 18, 42, 43, 44, 45, 46, 50, 51, 52, 53, 54, 55, 56, 62, 63};
constexpr uint8_t kPlayer[] = {6, 8, 9};  // flags - player: hint of the card game seen, card game open, first arena open (bought in the shop)
constexpr int kIceCream = 34;  // flags - global: the food of the heroic challenges

// ---------------------------------------------------------------- the values
struct Param { uint32_t bit = 0, bits = 0, fields = 0, limit = 0; bool header = false; };
struct World {
    std::vector<uint32_t> words[2];  // the ValueInfo objects: the slot's, the header's
    std::map<std::string, Param> params;
    int slot = 0;
    script::Obj chapter[kChapters] = {}, monster[47] = {};
    int quest[47];                   // index of the quest of villain 1 to 46, -1: none
    std::map<int, int> gem;          // toy id -> index of the upgrade token
    std::map<int, std::string> figure;

    const Param* param(const std::string& name) {
        auto i = params.find(name);
        if (i == params.end()) {
            Param p;
            const script::Obj o = script::field(script::global("console save params"), name.c_str());
            if (o) {
                p.bit = (uint32_t)script::number(script::field(o, "bit index"));
                p.bits = (uint32_t)script::number(script::field(o, "num bits"));
                p.fields = (uint32_t)script::number(script::field(o, "fields total"));
                p.limit = (uint32_t)script::number(script::field(o, "limit to val"));
                p.header = script::number(script::field(o, "header param")) == 1;
            }
            if (p.bits < 1 || p.bits > 32 || p.bit + p.bits * p.fields > words[p.header].size() * 32) p = {};
            i = params.emplace(name, p).first;
        }
        return i->second.fields ? &i->second : nullptr;
    }
    uint32_t get(const std::string& name, int i = 0) {
        const Param* p = param(name);
        if (!p || i < 0 || (uint32_t)i >= p->fields) return 0;
        uint32_t v = 0, at = p->bit + p->bits * (uint32_t)i;
        for (uint32_t k = 0; k < p->bits; k++, at++) v |= (ld32(words[p->header][at / 32] + 0x20) >> (at % 32) & 1) << k;
        return v;
    }
    bool put(const std::string& name, int i, uint32_t v) {
        const Param* p = param(name);
        if (!p || i < 0 || (uint32_t)i >= p->fields || get(name, i) == v) return false;
        if (p->limit && v > p->limit) v = p->limit;
        uint32_t at = p->bit + p->bits * (uint32_t)i;
        for (uint32_t k = 0; k < p->bits; k++, at++) {
            const uint32_t o = words[p->header][at / 32] + 0x20, m = 1u << (at % 32);
            st32(o, v >> k & 1 ? ld32(o) | m : ld32(o) & ~m);
        }
        return true;
    }
    bool flag(int ch, int bit) { return get("level flags", ch) >> bit & 1; }
    void flag(int ch, int bit, bool on) {
        const uint32_t v = get("level flags", ch);
        put("level flags", ch, on ? v | 1u << bit : v & ~(1u << bit));
    }
};

bool no(int why) {  // for the log of a test only
    static int last = 0;
    if (why != last && getenv("WWHD_TEST_PROGRESS")) LOG("[progress] no slot: %d", why);
    last = why;
    return false;
}
bool find_world(World& w) {
    if (!script::player_actor(0) || script::number(script::global("Loading Level")) > 0) return no(1);
    const script::Obj control = script::path("savegame control data");
    if (!control || script::number(script::field(control, "activated")) <= 0) return no(2);
    for (int h = 0; h < 2; h++) {
        const script::Obj set = script::follow(script::path(h ? "console save params.header save val set" : "console save params.save val set"));
        const int n = script::count(set);
        if (n != (h ? 94 : 250)) return no(3);
        for (int i = 0; i < n; i++) {
            const script::Obj o = script::item(set, i);
            if (!script::is_number(o)) return no(4);
            w.words[h].push_back(o);
        }
    }
    w.slot = (int)script::number("Current_SaveGame_Slot", -1);
    if (w.slot < 0 || w.slot > 3 || w.get("header - slot complete pct", w.slot) == 0xFF) return no(5);  // -1: an empty slot
    const script::Obj levels = script::path("level progression data.adventure data");
    if (script::count(levels) != kChapters) return no(6);
    for (int i = 0; i < kChapters; i++) w.chapter[i] = script::follow(script::item(levels, i));
    std::fill(std::begin(w.quest), std::end(w.quest), -1);
    const script::Obj monsters = script::path("monster data.monster definitions");
    for (int i = 0; i < script::count(monsters); i++) {
        const script::Obj m = script::follow(script::item(monsters, i));
        const int id = (int)script::number(script::field(m, "storage id"));
        if (id < 1 || id > 46) continue;
        w.monster[id] = m;
        if (const script::Obj q = script::follow(script::field(m, "quest"))) w.quest[id] = (int)script::number(script::field(q, "index"), -1);
    }
    const script::Obj figures = script::path("toy data.sky4 character loads");
    for (int i = 0; i < script::count(figures); i++) {
        const script::Obj f = script::follow(script::item(figures, i));
        const int id = (int)script::number(script::field(f, "item code"));
        w.gem[id] = i;
        w.figure[id] = script::text(script::field(f, "name"));
    }
    return true;
}

// ---------------------------------------------------------------- single things
// a villain: 0 never met, 1 beaten, 2 also caught. The traps themselves are left alone.
int villain(World& w, int id) {
    const int i = (int)script::number(script::field(w.monster[id], "savegame index"), -1);
    return w.get("collection - criminals - trapped", i) ? 2 : (int)w.get("collection - criminals", i);
}
void villain(World& w, int id, int v) {
    const int i = (int)script::number(script::field(w.monster[id], "savegame index"), -1);
    w.put("collection - criminals", i, v > 0);
    w.put("collection - criminals - trapped", i, v > 1);
    w.put("collection - cards", (int)script::number(script::field(w.monster[id], "card id"), -1), v > 0);
}
bool quest(World& w, int id) { return w.quest[id] >= 0 && w.get("collection - criminals - quests completed", w.quest[id]); }
void quest(World& w, int id, bool on) {
    if (w.quest[id] < 0) return;
    w.put("collection - criminals - quests completed", w.quest[id], on);
    if (on) w.put("quest - ally quest - quest status", w.quest[id], 0);  // as when it is finished: no longer running
}
int treasure(World& w, int ch) { return (int)script::number(script::field(w.chapter[ch], "id"), ch); }
bool gem(World& w, int toy) { return w.gem.count(toy) && w.get("collection - upgrade tokens", w.gem[toy]); }

int bits_on(uint32_t v) { int n = 0; for (; v; v &= v - 1) n++; return n; }
bool areas_done(World& w, int ch) { return bits_on(w.get("level flags - areas", ch)) >= kChapter[ch].areas; }
int gates(World& w, int ch) { return bits_on(w.get("level flags", ch) >> kGate1 & 15); }
int chests(World& w, int ch) { return bits_on(w.get("level flags", ch) >> kChest1 & 7); }

bool star_due(World& w, int ch, int star) {
    const Chapter& k = kChapter[ch];
    if (star == 0) return w.flag(ch, kDone);
    if (star == 1) {
        for (int v : k.villains) if (v && !villain(w, v)) return false;
        return w.flag(ch, kNoLoss) && w.flag(ch, kEnemies) && areas_done(w, ch) && gates(w, ch) >= k.gates;
    }
    if (star == 2) {
        for (int g : k.gems) if (g && !gem(w, g)) return false;
        for (int h : k.hats) if (h && !w.get("collection - hats", h)) return false;
        return w.get("collection - story tablets", ch) && chests(w, ch) == 3 && w.flag(ch, kSafe) && w.get("collection - fairy tokens", ch) &&
               (ch == 0 || w.get("collection - legendary treasure", treasure(w, ch)));  // the first chapter has none
    }
    for (int q : k.quests) if (q && !quest(w, q)) return false;
    return w.flag(ch, kTime) && w.flag(ch, kNoChange) && villain(w, kKaos);
}
using Due = std::array<std::array<bool, 4>, kChapters>;
Due stars_due(World& w) {
    Due d;
    for (int c = 0; c < kChapters; c++) for (int s = 0; s < 4; s++) d[c][s] = star_due(w, c, s);
    return d;
}

// 'Stars Required for Rank'
int stars_for(int rank) {
    if (rank <= 1) return 0;
    if (rank < 7) return (rank - 1) * 2;
    if (rank < 11) return 10 + (rank - 6) * 3;
    if (rank < 19) return 22 + (rank - 10) * 4;
    if (rank < 25) return 54 + (rank - 18) * 5;
    if (rank < 40) return 84 + (rank - 24) * 6;
    return kStars;
}
int rank_for(int stars) {
    int r = 1;
    while (r < kRanks && stars_for(r + 1) <= stars) r++;
    return r;
}

// What follows from the values that were changed; before: the stars that were due then. A star can be due and not there: the
// game gives it at the next end of the level. all: such ones too.
void derive(World& w, const Due& before, bool all) {
    const Due now = stars_due(w);
    for (int c = 0; c < kChapters; c++)
        for (int s = 0; s < 4; s++)
            if (now[c][s] != before[c][s] || (all && now[c][s])) {
                w.put("portalmaster - stars", c * 4 + s, now[c][s]);
                if (s == 2) w.flag(c, kAllFound, now[c][s]);
            }
    int stars = 0, percent = 0;
    for (int i = 0; i < kStars; i++) {
        const int on = (int)w.get("portalmaster - stars", i);
        stars += on;
        if (i < 100) percent += on;
    }
    w.put("portalmaster - total stars collected", w.slot, (uint32_t)stars);
    w.put("header - slot complete pct", w.slot, (uint32_t)percent);
    const int rank = rank_for(stars);
    if ((int)w.get("portalmaster - rank") != rank) w.put("portalmaster - rank", 0, (uint32_t)rank);
    for (int r = 2; r < kRanks; r++) {
        const uint32_t reward = w.get("portalmaster - rewards", r);  // 1: waits in the academy, 2: fetched
        if (r <= rank && !reward) w.put("portalmaster - rewards", r, 1);
        if (r > rank && reward) w.put("portalmaster - rewards", r, 0);
    }
    for (int c = 0; c < kChapters; c++) {  // what the level select looks at; read from the bits only at the start
        const bool done = w.flag(c, kDone);
        if ((script::number(script::field(w.chapter[c], "complete")) > 0) != done) script::set_number(script::field(w.chapter[c], "complete"), done);
        if (done) script::set_number(script::field(w.chapter[c], "unlocked"), 1);
    }
}

void finish_chapter(World& w, int ch, bool on) {
    w.flag(ch, kDone, on);
    w.put("level flags - objectives", ch, on ? (1u << kChapter[ch].tasks) - 1 : 0);
    if (ch == kEnd) {  // the end of the story: Phase401.ai, 'Global - Game Completed Set Save Flags'
        for (int i = 88; i < 100; i++) w.put("portalmaster - stars", i, on);
        if (on) for (uint32_t i = 0; i <= w.get("option - difficulty"); i++) w.put("header - options flags", 3 + (int)i, 1);
    }
    if (on && ch >= kStory) {  // a chapter that a figure of its own opens
        const script::Obj defs = script::path("level progression data.location unlock definitions");
        for (int i = 0; i < script::count(defs); i++) {
            const script::Obj d = script::follow(script::item(defs, i));
            if (script::follow(script::field(d, "unlocks adventure")) != w.chapter[ch]) continue;
            const int id = (int)script::number(script::field(d, "id"), -1);
            w.put("expansion unlocks", id, 1);
            w.put("header - expansion unlocks", id, 1);
        }
    }
}
void arena(World& w, int track, int v) {
    w.put("arena progress", track, (uint32_t)v);
    for (int i = 0; i < 5; i++) w.put("portalmaster - stars", 100 + track * 5 + i, v > std::min(i, 3));  // the last one gives two
    if (v == 4) w.put("collection - hats", kArenaHat[track], 1);
    if (v) w.put("flags - player", 9, 1);
}
void kaos_level(World& w, int v) {
    w.put("horde mode - level progress", 0, (uint32_t)v);
    for (int i = kKaosStar[0]; i < kKaosStar[9]; i++) w.put("portalmaster - stars", i, i < kKaosStar[v]);
}

// ---------------------------------------------------------------- the groups
constexpr Text kLevels[] = {say("Leicht", "Easy"), say("Mittel", "Medium"), say("Schwer", "Hard"), say("Albtraum", "Nightmare")};
constexpr Text kVillain[] = {say("Nie", "Never"), say("Besiegt", "Beaten"), say("Gefangen", "Caught")};
enum Id { kIdDone, kIdNoLoss, kIdAreas, kIdEnemies, kIdGates, kIdScroll, kIdChests, kIdSafe, kIdSapphire, kIdTreasure, kIdTime, kIdNoChange,
          kIdVillain = 100, kIdQuest = 200, kIdGem = 1000, kIdHat = 2000 };

std::string global_text(const char* name) { return script::text(script::global(name)); }

std::vector<Group> snapshot(World& w, Status& s) {
    s.valid = true;
    s.levels = kChapters;
    s.stars = (int)w.get("portalmaster - total stars collected", w.slot);
    s.percent = (int)(int8_t)w.get("header - slot complete pct", w.slot);
    s.rank = (int)w.get("portalmaster - rank");
    std::vector<Group> out;
    auto group = [&](const std::string& id, Text label) -> Group& {
        out.emplace_back();
        out.back().id = id;
        out.back().label = label;
        return out.back();
    };
    auto add = [](Group& g, int id, const std::string& name, int value, int max = 1) -> Item& {
        g.items.emplace_back();
        Item& i = g.items.back();
        i.id = id;
        i.name = name;
        i.value = value;
        i.max = max;
        return i;
    };
    const script::Obj hats = script::global("HatsUI_Names");
    const auto hat_name = [&](int h) { return script::text(script::item(hats, h)); };
    const auto name_of = [&](int v) { return script::text(script::field(w.monster[v], "name")); };
    const auto quest_name = [&](int v) { return script::text(script::field(script::follow(script::field(w.monster[v], "quest")), "title")); };

    group("chapters", say("Kapitel", "Chapters")).folder = true;
    for (int c = 0; c < kChapters; c++) {
        const Chapter& k = kChapter[c];
        Group& g = group("ch" + std::to_string(c), {nullptr, nullptr});
        g.parent = "chapters";
        g.name = script::text(script::field(w.chapter[c], "title"));
        s.levels_done += w.flag(c, kDone);
        add(g, kIdDone, "", w.flag(c, kDone)).label = say("Kapitel abgeschlossen", "Chapter finished");
        add(g, kIdNoLoss, global_text("2_No_Lives_Lost"), w.flag(c, kNoLoss));
        add(g, kIdAreas, global_text("3_Areas_Found"), areas_done(w, c));
        add(g, kIdEnemies, global_text("1_Enemies_Defeated"), w.flag(c, kEnemies));
        add(g, kIdGates, global_text("ObjComplete_ElementalGates"), std::min<int>(gates(w, c), k.gates), k.gates);
        for (int v : k.villains) if (v) add(g, kIdVillain + v, name_of(v), villain(w, v), 2).choices = kVillain;
        add(g, kIdScroll, global_text("ObjComplete_StoryTablet"), (int)w.get("collection - story tablets", c));
        add(g, kIdChests, "", chests(w, c), 3).label = say("Schatzkisten", "Treasure chests");
        add(g, kIdSafe, global_text("ObjComplete_VillainSafe"), w.flag(c, kSafe));
        add(g, kIdSapphire, global_text("ObjComplete_FairyToken"), (int)w.get("collection - fairy tokens", c));
        if (c) add(g, kIdTreasure, global_text("ObjComplete_LegTreasure"), (int)w.get("collection - legendary treasure", treasure(w, c)));
        for (int t : k.gems) if (t && w.gem.count(t)) add(g, kIdGem + t, w.figure[t], gem(w, t)).note = global_text("ObjComplete_SoulGems");
        for (int h : k.hats) if (h) add(g, kIdHat + h, hat_name(h), (int)w.get("collection - hats", h)).note = global_text("ObjComplete_Hats");
        std::string time = global_text("Cleared_Time_Objective");
        if (const size_t at = time.find('@'); at != std::string::npos) {
            char t[16];
            snprintf(t, sizeof t, "%d:%02d", k.seconds / 60, k.seconds % 60);
            time.replace(at, 1, k.seconds ? t : "\xE2\x80\xA6");
        }
        add(g, kIdTime, time, w.flag(c, kTime));
        add(g, kIdNoChange, global_text("ObjComplete_DidntSwitch"), w.flag(c, kNoChange));
        for (int q : k.quests) if (q && w.quest[q] >= 0) add(g, kIdQuest + q, name_of(q) + ": " + quest_name(q), quest(w, q)).note = global_text("ObjComplete_VillainQuests");
    }
    Group& v = group("villains", say("Schurken", "Villains"));
    for (int i = 1; i <= 46; i++) if (w.monster[i]) add(v, i, name_of(i), villain(w, i), 2).choices = kVillain;
    Group& q = group("quests", say("Schurken-Quests", "Villain quests"));
    for (int i = 1; i <= 46; i++) if (w.quest[i] >= 0) add(q, i, name_of(i) + ": " + quest_name(i), quest(w, i));
    Group& h = group("hats", say("H\xC3\xBCte", "Hats"));
    // 'hat indices collectible' lacks 152 to 154, which a real slot has; the other list names those that do not exist
    std::array<bool, 256> never{};
    const script::Obj none = script::path("level progression data.hat indices never collectible");
    for (int i = 0; i < script::count(none); i++) never[(size_t)script::number(script::item(none, i)) & 255] = true;
    for (int i = 0; i < script::count(hats) && i < 256; i++) {
        const std::string n = hat_name(i);
        if (!never[(size_t)i] && !n.empty()) add(h, i, n, (int)w.get("collection - hats", i));
    }
    Group& b = group("trinkets", say("Schmuckst\xC3\xBC""cke", "Trinkets"));
    const script::Obj trinkets = script::global("BaublesUI_Names");
    for (int i = 0; i < script::count(trinkets); i++) add(b, i, script::text(script::item(trinkets, i)), (int)w.get("collection - baubles", i));
    Group& a = group("arenas", say("Arenen", "Arenas"));
    const script::Obj arenas = script::global("Arena_Names");
    for (int i = 0; i < 6; i++) add(a, i, script::text(script::item(arenas, i)), (int)w.get("arena progress", i), 4).note = hat_name(kArenaHat[i]);
    Group& k = group("kaos", say("Kaos-Modus", "Kaos mode"));
    add(k, 0, "", (int)w.get("horde mode - level progress"), 9).label = say("Geschaffte Level", "Levels finished");
    Item& wave = add(k, 1, "", std::min(100, (int)w.get("horde mode - highest endless wave cleared")), 100);
    wave.label = say("H\xC3\xB6""chste Welle", "Highest wave");
    wave.leap = 10;
    Item& killed = add(k, 2, "", (int)w.get("horde mode - enemies killed"), 500);
    killed.label = say("Besiegte Gegner", "Enemies beaten");
    killed.step = 10;
    killed.leap = 100;
    Group& d = group("difficulty", say("Schwierigkeit", "Difficulty"));
    d.all = false;
    Item& level = add(d, 0, "", (int)w.get("option - difficulty"), 3);
    level.label = say("Schwierigkeit", "Difficulty");
    level.choices = kLevels;
    Group& r = group("rank", say("Portalmeister-Rang", "Portal master rank"));
    r.locked = true;
    r.all = false;
    add(r, 0, "", s.rank, kRanks).label = say("Portalmeister-Rang", "Portal master rank");
    add(r, 1, "", s.stars, kStars).label = say("Portalmeister-Sterne", "Portal master stars");
    return out;
}

// false: no such thing
bool change(World& w, const std::string& group, int id, int v) {
    if (group.rfind("ch", 0) == 0 && group.size() > 2 && isdigit((unsigned char)group[2])) {
        const int c = atoi(group.c_str() + 2);
        if (c >= kChapters) return false;
        const Chapter& k = kChapter[c];
        switch (id) {
        case kIdDone: finish_chapter(w, c, v); return true;
        case kIdNoLoss: w.flag(c, kNoLoss, v); return true;
        case kIdAreas: w.put("level flags - areas", c, v ? (1u << k.areas) - 1 : 0); w.flag(c, kAllAreas, v); return true;
        case kIdEnemies: w.flag(c, kEnemies, v); return true;
        case kIdGates: for (int i = 0; i < 4; i++) w.flag(c, kGate1 + i, i < v); return true;
        case kIdScroll: w.put("collection - story tablets", c, v); return true;
        case kIdChests: for (int i = 0; i < 3; i++) w.flag(c, kChest1 + i, i < v); return true;
        case kIdSafe: w.flag(c, kSafe, v); return true;
        case kIdSapphire: w.put("collection - fairy tokens", c, v); return true;
        case kIdTreasure:
            w.put("collection - legendary treasure", treasure(w, c), v);
            if (!v) w.put("collection - legendary treasure equipped", treasure(w, c), 0);
            return true;
        case kIdTime: w.flag(c, kTime, v); return true;
        case kIdNoChange: w.flag(c, kNoChange, v); return true;
        }
        if (id > kIdHat) { w.put("collection - hats", id - kIdHat, v); return true; }
        if (id > kIdGem) { if (w.gem.count(id - kIdGem)) w.put("collection - upgrade tokens", w.gem[id - kIdGem], v); return true; }
        if (id > kIdQuest && id <= kIdQuest + 46) { quest(w, id - kIdQuest, v); return true; }
        if (id > kIdVillain && id <= kIdVillain + 46) { villain(w, id - kIdVillain, v); return true; }
        return false;
    }
    if (group == "villains" && id >= 1 && id <= 46) { villain(w, id, v); return true; }
    if (group == "quests" && id >= 1 && id <= 46) { quest(w, id, v); return true; }
    if (group == "hats") { w.put("collection - hats", id, v); return true; }
    if (group == "trinkets") { w.put("collection - baubles", id, v); return true; }
    if (group == "arenas" && id >= 0 && id < 6) { arena(w, id, v); return true; }
    if (group == "kaos") {
        if (id == 0) kaos_level(w, v);
        else w.put(id == 1 ? "horde mode - highest endless wave cleared" : "horde mode - enemies killed", 0, (uint32_t)v);
        return true;
    }
    if (group == "difficulty") { w.put("option - difficulty", 0, (uint32_t)v); return true; }
    return false;
}

// ---------------------------------------------------------------- the files
bool backup(std::string& where) {
    char name[32];
    const time_t t = time(nullptr);
    struct tm tmv{};
#ifdef _WIN32
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
    strftime(name, sizeof name, "%Y%m%d-%H%M%S", &tmv);
    std::error_code ec;
    const fs::path from = fs::path(config::save_dir) / "user", to = fs::path(config::save_dir) / "backup-before-100" / name / "user";
    if (!fs::is_directory(from, ec)) return false;
    fs::create_directories(to, ec);
    if (ec) return false;
    fs::copy(from, to, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
    if (ec) return false;
    int files = 0;  // compare: a full disk must not go unnoticed
    for (fs::recursive_directory_iterator i(to, ec), end; !ec && i != end; i.increment(ec)) {
        std::error_code e;
        if (!i->is_regular_file(e)) continue;
        const uintmax_t size = i->file_size(e);
        if (e || size != fs::file_size(from / fs::relative(i->path(), to, e), e) || e) return false;
        files++;
    }
    where = std::string("backup-before-100/") + name;
    return !ec && files > 0;
}

// The file holds the values as they are in the memory now.
bool on_disk(World& w, bool header) {
    const fs::path p = fs::path(config::save_dir) / "user" / (header ? std::string("Save_Header") : "Save_Slot_" + std::to_string(w.slot + 1));
    FILE* f = fopen(p.string().c_str(), "rb");
    if (!f) return false;
    std::vector<uint8_t> d(w.words[header].size() * 4 + 4);
    const bool all = fread(d.data(), 1, d.size(), f) == d.size();
    fclose(f);
    if (!all) return false;
    for (size_t i = 0; i < w.words[header].size(); i++)
        if (((uint32_t)d[i * 4] << 24 | d[i * 4 + 1] << 16 | d[i * 4 + 2] << 8 | d[i * 4 + 3]) != ld32(w.words[header][i] + 0x20)) return false;
    return true;
}

// Saving goes the way the scripts go ('System - Save - Run Savegame'): name and values, then 'save state' = 2, which is 0
// again when the file is written; 3 at the end. A request of the game's own may come in between: then once more.
struct Saver {
    int step = 0, tries = 0;  // 1 slot, 2 header, 3 finish
    bool running = false;
    Clock::time_point since, retry;
} g_saver;
void say_result(Text t);

bool game_saves() {
    const script::Obj control = script::path("savegame control data");
    return ld32(kSaveState) || script::follow(script::field(control, "processing request")) || script::count(script::field(control, "save requests")) ||
           script::number(script::field(control, "disabled")) > 0;
}
void assign(uint32_t at, uint32_t to) {
    const uint32_t old = ld32(at);
    if (old == to) return;
    st32(at, to);
    guest_call(script::cpu(), kAssign, {old, to});
}
void work_on_saves() {
    Saver& s = g_saver;
    if (!s.step) return;
    const auto now = Clock::now();
    if (!s.running) {
        if (now < s.retry || game_saves()) {
            if (now - s.since > std::chrono::seconds(20)) {
                s.step = 0;
                say_result(say("Ge\xC3\xA4ndert, aber noch nicht gespeichert. Das Spiel holt es beim n\xC3\xA4""chsten Speichern nach.",
                               "Changed, but not saved yet. The game does it with its next save."));
            }
            return;
        }
        if (s.step < 3) {
            const bool header = s.step == 2;
            const script::Obj name = header ? script::global("SaveName_Header") : script::item(script::global("SaveNames_Slots"), (int)script::number("Current_SaveGame_Slot"));
            const script::Obj set = script::follow(script::path(header ? "console save params.header save val set" : "console save params.save val set"));
            const uint32_t list = set ? ld32(set + 0x18) : 0;
            if (!script::follow(name) || !list) { s.step = 0; return; }
            assign(kSaveName, script::follow(name));
            assign(kSaveValues, list);
        }
        st32(kSaveState, s.step < 3 ? 2 : 3);
        s.running = true;
        return;
    }
    if (const uint32_t state = ld32(kSaveState); state && state <= 5) return;
    else if (state) {
        LOG("[progress] saving: state %u", state);
        st32(kSaveState, 0);
    }
    s.running = false;
    if (s.step < 3) { s.step++; return; }
    World w;
    if (find_world(w) && on_disk(w, false) && on_disk(w, true)) {
        s.step = 0;
        say_result(say("Ge\xC3\xA4ndert und gespeichert.", "Changed and saved."));
    } else {
        s.step = 1;
        s.retry = now + std::chrono::milliseconds(500);
        s.tries++;
    }
}
void save_now() {
    g_saver = {};
    g_saver.step = 1;
    g_saver.since = Clock::now();
}

// ---------------------------------------------------------------- the queue
struct Command { enum Kind { kSet, kGroup, kAll } kind; std::string group; int id, value; };
std::mutex g_m;  // the variables up to the blank line
Status g_status;
std::vector<Group> g_groups;
std::vector<Command> g_queue;
bool g_on = false;
Clock::time_point g_until;
Text g_message{"", ""};

std::atomic<bool> g_wake{getenv("WWHD_TEST_PROGRESS") != nullptr};  // nothing to do otherwise

void say_result(Text t) {
    LOG("[progress] %s", t.en);
    std::lock_guard<std::mutex> lock(g_m);
    g_message = t;
}

bool run(World& w, const std::vector<Command>& commands, bool new_session) {
    bool safe = !new_session;
    for (const Command& m : commands) safe &= m.kind != Command::kAll;
    if (!safe) {
        std::string where;
        if (!backup(where)) {
            say_result(say("Die Sicherungskopie des Spielstands ist fehlgeschlagen. Es wurde nichts ge\xC3\xA4ndert.",
                           "The backup of the save game failed. Nothing was changed."));
            return false;
        }
        LOG("[progress] backup in %s", where.c_str());
    }
    const auto words = [&] {
        std::vector<uint32_t> v;
        for (const auto& l : w.words) for (uint32_t o : l) v.push_back(ld32(o + 0x20));
        return v;
    };
    const std::vector<uint32_t> old = words();
    Status s;
    const std::vector<Group> groups = snapshot(w, s);
    for (const Command& m : commands) {
        const Due before = stars_due(w);
        if (m.kind == Command::kSet) {
            for (const Group& g : groups) if (g.id == m.group && !g.locked)
                for (const Item& i : g.items) if (i.id == m.id) change(w, g.id, i.id, std::clamp(m.value, 0, i.max));
        } else {
            for (const Group& g : groups)
                if (!g.locked && g.all && (m.kind == Command::kAll || g.id == m.group || g.parent == m.group))
                    for (const Item& i : g.items) change(w, g.id, i.id, m.value ? i.max : 0);
        }
        if (m.kind == Command::kAll) {
            for (int i : kVillage) w.put("village generic vars", i, 1);
            for (int i : kPlayer) w.put("flags - player", i, 1);
            w.put("flags - global", kIceCream, 1);
        }
        derive(w, before, m.kind != Command::kSet && m.value);
        LOG("[progress] %s %s %d = %d", m.kind == Command::kSet ? "set" : m.kind == Command::kGroup ? "group" : "everything", m.group.c_str(), m.id, m.value);
    }
    if (words() != old) w.put("flags - player", 0, 1);  // the slot has been begun: without it the title does not count anew
    if (words() == old) say_result(say("Es gab nichts zu \xC3\xA4ndern.", "There was nothing to change."));
    else {
        say_result(say("Ge\xC3\xA4ndert, das Spiel speichert \xE2\x80\xA6", "Changed, the game is saving \xE2\x80\xA6"));
        save_now();
    }
    return true;
}

void log_state(const char* when, const Status& s, const std::vector<Group>& groups) {
    LOG("[progress] %s: %d of %d chapters, %d %%, %d stars, rank %d", when, s.levels_done, s.levels, s.percent, s.stars, s.rank);
    std::string line;
    for (const Group& g : groups) {
        int full = 0;
        for (const Item& i : g.items) full += i.value >= i.max;
        if (!g.folder) line += " " + g.id + " " + std::to_string(full) + "/" + std::to_string(g.items.size());
    }
    LOG("[progress]  %s", line.c_str());
}

void test_queue(const std::string& s) {
    for (size_t at = 0; at < s.size();) {
        const size_t end = std::min(s.find('%', at), s.size());
        const std::string m = s.substr(at, end - at);
        at = end + 1;
        const size_t eq = m.find('=');
        if (eq == std::string::npos) continue;
        const std::string group = m.substr(0, eq), what = m.substr(eq + 1);
        const size_t comma = what.find(',');
        if (group == "all") complete_all();
        else if (what == "all" || what == "none") set_group(group, what == "all");
        else if (comma != std::string::npos) set(group, atoi(what.c_str()), atoi(what.c_str() + comma + 1));
    }
}

void step() {
    work_on_saves();
    static Clock::time_point last;
    static bool was_on = false, session_new = true;
    static int test = getenv("WWHD_TEST_PROGRESS") ? 0 : 3, valid = 0;
    static const std::string test_text = getenv("WWHD_TEST_PROGRESS") ? getenv("WWHD_TEST_PROGRESS") : "";
    const auto now = Clock::now();
    bool on, any;
    {
        std::lock_guard<std::mutex> lock(g_m);
        if (g_on && now > g_until) g_on = false;  // the menu was closed
        on = g_on;
        any = !g_queue.empty();
        if (!on && was_on && !any) g_status = Status(), g_groups.clear();
        if (!on && !any && test == 3 && !g_saver.step) g_wake = false;
    }
    if (on && !was_on) session_new = true;
    const bool due = (on && !was_on) || (on && now - last >= std::chrono::milliseconds(500));
    was_on = on;
    const bool ask = test == 0 || test == 1 ? now - last >= std::chrono::milliseconds(15) : false;
    if (!any && !due && !ask) return;
    if (any && (g_saver.step || ld32(kSaveState))) return;  // a file that is being written gets no changes in between
    last = now;

    std::vector<Command> commands;
    {
        std::lock_guard<std::mutex> lock(g_m);
        commands.swap(g_queue);
    }
    World w;
    Status s;
    std::vector<Group> groups;
    if (find_world(w)) {
        valid++;
        if (!commands.empty() && run(w, commands, session_new)) session_new = false;
        if (on || !commands.empty() || test == 1 || (test == 0 && valid >= atoi(test_text.c_str()))) groups = snapshot(w, s);
    } else if (!commands.empty()) {
        say_result(say("Daf\xC3\xBCr muss ein Spielstand geladen und eine Figur im Spiel sein. Es wurde nichts ge\xC3\xA4ndert.",
                       "This needs a loaded save game and a figure in the game. Nothing was changed."));
    }
    {
        std::lock_guard<std::mutex> lock(g_m);
        g_status = s;
        g_groups = groups;
    }
    if (test == 0 && s.valid) {
        log_state("before", s, groups);
        if (const size_t colon = test_text.find(':'); colon != std::string::npos) test_queue(test_text.substr(colon + 1));
        test = 1;
    } else if (test == 1 && s.valid && !g_saver.step) {
        log_state("after", s, groups);
        test = 3;
    }
}

void queue(Command m) {
    std::lock_guard<std::mutex> lock(g_m);
    if (g_queue.size() < 512) g_queue.push_back(std::move(m));
    g_wake = true;
}
}  // namespace

namespace progress_cheat {
Status status() {
    std::lock_guard<std::mutex> lock(g_m);
    return g_status;
}
std::vector<Group> groups() {
    std::lock_guard<std::mutex> lock(g_m);
    return g_groups;
}
void request(bool on) {
    std::lock_guard<std::mutex> lock(g_m);
    g_on = on;
    g_until = Clock::now() + std::chrono::milliseconds(1500);
    g_wake = true;
}
std::string message() {
    std::lock_guard<std::mutex> lock(g_m);
    return *g_message.en ? tr(g_message) : "";
}
void set(const std::string& group, int id, int value) { queue({Command::kSet, group, id, value}); }
void set_group(const std::string& group, bool complete) { queue({Command::kGroup, group, 0, complete}); }
void complete_all() { queue({Command::kAll, "", 0, 1}); }
}  // namespace progress_cheat

void progress_cheat_init() {}

void progress_cheat_frame(Cpu*) {
    if (g_wake.load(std::memory_order_relaxed)) step();
}
