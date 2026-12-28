// The encrypted data on a figure's or trap's tag image (tag.cpp; the layout: docs/PORTAL.md). It knows nothing
// about the portal or the game's memory: portal.cpp and tests/tag_test.cpp use it alike.
#pragma once
#include <array>
#include <cstdint>
#include <string>

namespace tag {
using Image = std::array<uint8_t, 1024>;
constexpr uint32_t kSaltAddress = 0x1000E800, kSaltSize = 0x35;
// The 0x35 bytes at kSaltAddress in the game's memory: a part of every key. Nothing can be read before.
void set_salt(const uint8_t* salt);

inline uint16_t id(const Image& t) { return (uint16_t)(t[0x10] | t[0x11] << 8); }
inline uint16_t variant(const Image& t) { return (uint16_t)(t[0x1C] | t[0x1D] << 8); }
inline bool is_trap(uint16_t id) { return id >= 210 && id <= 220; }  // getToyClass, 0204ACC4
uint16_t crc16(const uint8_t* p, size_t n, uint16_t crc = 0xFFFF);   // CCITT

struct Villain {
    uint16_t id = 0;  // 1001..1046 as in the content's file names (on the tag: without the 1000); 0: none
    bool evolved = false;
    uint8_t hat = 0, trinket = 0;
    std::u16string nickname;  // up to 16 characters
};
struct TrapInfo {
    bool pretrapped = false;          // sold with a villain inside
    uint8_t captured = 0;             // how many different villains it has held
    uint16_t special = 0;             // the villain it was sold with
    std::array<Villain, 6> villains;  // [0] is inside, the others were there before and keep their state
};
// False: the tag is no trap or its data are broken. A trap that was never used reads as an empty one.
bool read_trap(const Image& t, TrapInfo& info);
// The older of the two copies gets the data, as when the game saves; the header and everything else stay.
bool write_trap(Image& t, const TrapInfo& info);
// Puts a villain inside; the previous one becomes the first of the others. One that was there before keeps its
// state. 0 empties the trap.
void put_villain(TrapInfo& info, uint16_t villain, bool evolved = false);

struct FigureInfo {
    uint32_t experience = 0;  // the sum of the three counters
    uint16_t money = 0;
    uint32_t seconds = 0;     // time played
    uint8_t hat = 0, trinket = 0;
    uint16_t upgrades = 0;    // bit 0 path chosen, 1 the second path, 2..5 upgrades, 6..8 of the path, 9 soul gem, 10 wow pow
    std::u16string nickname;  // up to 15 characters
};
bool read_figure(const Image& t, FigureInfo& info);  // not for traps
bool write_figure(Image& t, const FigureInfo& info);
uint32_t max_experience(uint16_t id);  // level 20
}  // namespace tag
