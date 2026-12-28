// The emulated Portal of Power (portal.cpp): which figures stand on it. Any thread.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "tag.h"

namespace ss { struct Writer; struct Reader; }

namespace portal {
enum Kind : uint8_t { kTop, kBottom, kCharacter, kItem, kMini, kPack, kTrap };
struct Figure {
    uint16_t id;
    uint16_t variant;
    Kind kind;
    const char* name;  // also the tag image's file name; halves: without "(Top)" / "(Bottom)"
    const char* label = nullptr;  // another edition of a figure: which one ("LightCore"); packs: what they do
};
// Several entries can have one id: they differ in the variant. The plain figure comes before its variants.
const std::vector<Figure>& catalog();
// the entry of a tag; the plain figure if this variant is not in the catalog; nullptr: unknown id
const Figure* find(uint16_t id, uint16_t variant);
inline uint32_t key(uint16_t id, uint16_t variant) { return (uint32_t)id << 16 | variant; }
inline uint32_t key(const Figure& f) { return key(f.id, f.variant); }

// Three kinds of places: characters (minis are characters in this game), one trap, one magic item or adventure
// pack. What is put on takes the place of its own kind only.
enum Place : uint8_t { kPlayers, kTrapPlace, kItemPlace };
inline Place place_of(uint16_t id) {
    if (tag::is_trap(id)) return kTrapPlace;
    return (id >= 200 && id < 400) || (id >= 3200 && id < 3400) ? kItemPlace : kPlayers;
}
inline bool is_accessory(uint16_t id) { return place_of(id) != kPlayers; }  // stands beside a character

struct Placed {
    int slot;
    uint16_t id;
    uint16_t variant;  // as in the catalog (see find)
    std::string name;
};
std::vector<Placed> placed();
// Puts figures on the portal; they keep their progress in <save dir>/portal. replace: every character
// that stands there is taken off first. A new trap or item always replaces the previous one, and only that.
// False: a file is damaged or cannot be written; then nothing has changed.
// keep: key() of figures that stay all the same (the other player's).
bool place(const std::vector<const Figure*>& figures, bool replace, const std::vector<uint32_t>& keep = {});
void remove(int slot);  // it leaves once the game has finished writing to it
std::string file_of(const Figure& f);  // its tag image in the save folder

struct VillainName {
    uint16_t id;       // 1001..1046, as in the names of the content's files
    const char* name;  // the German version of the game has the English names too
    uint16_t trap;     // the trap of its element: 210..220
};
const std::vector<VillainName>& villains();
const VillainName* villain(uint16_t id);  // nullptr: none
// What is in a trap, whether it stands on the portal or not. False: it was never used, or its file is damaged.
bool trap_info(const Figure& trap, tag::TrapInfo& info);
// Puts a villain (0: none) into a trap; the previous one stays among its others. A trap that stands on the portal
// is taken off, written and put on again: this takes about a second. False: no trap, or its data are damaged.
bool set_villain(const Figure& trap, uint16_t villain, bool evolved = false);

// The data of a figure that is no trap, with the changes that are still under way. False: it was never placed, its data
// are damaged, or the game's key is not there yet (before the start).
bool figure_info(const Figure& f, tag::FigureInfo& info);
// Changes a figure's data as set_villain does: one that stands on the portal is taken off, written and put on again.
// The change is applied to what the game wrote last. False: it cannot be read.
bool edit_figure(const Figure& f, std::function<void(tag::FigureInfo&)> change);

bool writing();  // the game is in the middle of saving to a tag, or a figure is about to be taken off or changed
void ss_save(ss::Writer& w);  // save states (swap_state.cpp)
void ss_load(ss::Reader& r);
}  // namespace portal
