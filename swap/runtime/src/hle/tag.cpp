// Reading and writing the data areas of a tag image, from the game's own code: DecryptTagBlock 020404A0,
// computeChecksum 02047D88, prepareDataAreaHeader 020484B0, prepareRegion 02048A00, processRegionHeader1 0204CFF8.
//
// Data lie twice on a tag, from block 08 and from block 24; a save goes to the older copy with the next sequence
// number. Every 4th block holds access bits and is skipped. Figures have a second region (block 11 / 2D) with
// a sequence of its own, traps one long region. Fields: public notes of the Runes project (docs/PORTAL.md).
#include "tag.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace tag {
namespace {
uint8_t g_salt[kSaltSize];
bool g_have_salt = false;

uint32_t rol(uint32_t v, int n) { return v << n | v >> (32 - n); }

std::array<uint8_t, 16> md5(const uint8_t* p, size_t n) {
    static constexpr int kShift[4][4] = {{7, 12, 17, 22}, {5, 9, 14, 20}, {4, 11, 16, 23}, {6, 10, 15, 21}};
    static constexpr uint32_t kSine[64] = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501, 0x698098d8, 0x8b44f7af, 0xffff5bb1,
        0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821, 0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453,
        0xd8a1e681, 0xe7d3fbc8, 0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a, 0xfffa3942,
        0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70, 0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05,
        0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665, 0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d,
        0x85845dd1, 0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
    std::vector<uint8_t> m(p, p + n);
    m.push_back(0x80);
    while (m.size() % 64 != 56) m.push_back(0);
    for (int i = 0; i < 8; i++) m.push_back((uint8_t)((uint64_t)n * 8 >> (8 * i)));
    uint32_t h[4] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
    for (size_t at = 0; at < m.size(); at += 64) {
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
        for (int i = 0; i < 64; i++) {
            uint32_t f;
            int g;
            switch (i / 16) {
                case 0: f = (b & c) | (~b & d); g = i; break;
                case 1: f = (d & b) | (~d & c); g = (5 * i + 1) % 16; break;
                case 2: f = b ^ c ^ d; g = (3 * i + 5) % 16; break;
                default: f = c ^ (b | ~d); g = 7 * i % 16;
            }
            const uint8_t* w = &m[at + 4 * (size_t)g];
            f += a + kSine[i] + (w[0] | w[1] << 8 | w[2] << 16 | (uint32_t)w[3] << 24);
            a = d; d = c; c = b;
            b += rol(f, kShift[i / 16][i % 4]);
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
    }
    std::array<uint8_t, 16> out;
    for (int i = 0; i < 16; i++) out[(size_t)i] = (uint8_t)(h[i / 4] >> (8 * (i % 4)));
    return out;
}

// AES-128, one block
uint8_t times(uint8_t a, uint8_t b) {
    uint8_t r = 0;
    for (; b; b >>= 1, a = (uint8_t)(a << 1 ^ (a & 0x80 ? 0x1B : 0))) if (b & 1) r ^= a;
    return r;
}
struct Sbox {
    uint8_t to[256], from[256];
    Sbox() {
        uint8_t p = 1, q = 1;  // q = 1 / p
        do {
            p = times(p, 3);
            q = times(q, 0xF6);
            auto r = [&](int n) { return (uint8_t)(q << n | q >> (8 - n)); };
            to[p] = (uint8_t)(q ^ r(1) ^ r(2) ^ r(3) ^ r(4) ^ 0x63);
        } while (p != 1);
        to[0] = 0x63;
        for (int i = 0; i < 256; i++) from[to[i]] = (uint8_t)i;
    }
};
void aes(uint8_t* s, const std::array<uint8_t, 16>& key, bool encrypt) {
    static const Sbox box;
    uint8_t k[176];
    memcpy(k, key.data(), 16);
    for (int i = 16, rc = 1; i < 176; i += 4) {
        uint8_t t[4];
        memcpy(t, k + i - 4, 4);
        if (i % 16 == 0) {
            const uint8_t first = t[0];
            t[0] = box.to[t[1]] ^ (uint8_t)rc; t[1] = box.to[t[2]]; t[2] = box.to[t[3]]; t[3] = box.to[first];
            rc = times((uint8_t)rc, 2);
        }
        for (int j = 0; j < 4; j++) k[i + j] = k[i - 16 + j] ^ t[j];
    }
    auto add = [&](int round) { for (int i = 0; i < 16; i++) s[i] ^= k[round * 16 + i]; };
    auto mix = [&](uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
        for (int i = 0; i < 16; i += 4) {
            uint8_t v[4];
            memcpy(v, s + i, 4);
            for (int j = 0; j < 4; j++)
                s[i + j] = times(v[j], a) ^ times(v[(j + 1) % 4], b) ^ times(v[(j + 2) % 4], c) ^ times(v[(j + 3) % 4], d);
        }
    };
    uint8_t t[16];
    if (encrypt) {
        add(0);
        for (int r = 1; r <= 10; r++) {
            for (int i = 0; i < 16; i++) t[i] = box.to[s[(i + 4 * (i % 4)) % 16]];
            memcpy(s, t, 16);
            if (r < 10) mix(2, 3, 1, 1);
            add(r);
        }
    } else {
        for (int r = 10; r >= 1; r--) {
            add(r);
            if (r < 10) mix(14, 11, 13, 9);
            for (int i = 0; i < 16; i++) t[(i + 4 * (i % 4)) % 16] = box.from[s[i]];
            memcpy(s, t, 16);
        }
        add(0);
    }
}

std::array<uint8_t, 16> key(const Image& t, int block) {
    uint8_t m[0x56];
    memcpy(m, t.data(), 0x20);
    m[0x20] = (uint8_t)block;
    memcpy(m + 0x21, g_salt, kSaltSize);
    return md5(m, sizeof m);
}

uint32_t get(const uint8_t* p, int n) {
    uint32_t v = 0;
    for (int i = 0; i < n; i++) v |= (uint32_t)p[i] << (8 * i);
    return v;
}
void set(uint8_t* p, int n, uint32_t v) { for (int i = 0; i < n; i++) p[i] = (uint8_t)(v >> (8 * i)); }

using Data = std::vector<uint8_t>;  // a region without its access blocks
constexpr size_t kFigureMain = 0x70, kFigureMore = 0x40, kTrap = 0x150;
constexpr int kAreas[2] = {0x08, 0x24};

struct Region {
    int first;    // its block within an area
    size_t size;  // of the data in it
    bool main;    // with the area header; otherwise a checksum and a sequence before the data
};
constexpr Region kRegionMain = {0, kFigureMain, true}, kRegionMore = {9, kFigureMore, false}, kRegionTrap = {0, kTrap, true};

// false: an untouched block, which the game takes for zeros
bool block_used(const Image& t, int b) {
    const uint8_t* p = &t[(size_t)b * 16];
    return std::any_of(p, p + 16, [](uint8_t v) { return v != 0; });
}

Data load(const Image& t, const Region& r, int area) {
    Data d;
    for (int b = kAreas[area] + r.first; d.size() < r.size; b++) {
        if (b % 4 == 3) continue;
        uint8_t s[16];
        memcpy(s, &t[(size_t)b * 16], 16);
        if (block_used(t, b)) aes(s, key(t, b), false);
        d.insert(d.end(), s, s + 16);
    }
    return d;
}
void store(Image& t, const Region& r, int area, const Data& d) {
    size_t at = 0;
    for (int b = kAreas[area] + r.first; at < r.size; b++) {
        if (b % 4 == 3) continue;
        memcpy(&t[(size_t)b * 16], &d[at], 16);
        aes(&t[(size_t)b * 16], key(t, b), true);
        at += 16;
    }
}

struct Sums { uint16_t rest, near, head; };
// main: over the data from 0x40 (figures: as if 0x110 bytes long), over 0x10..0x3F, over the header (that one last)
Sums sums(const Region& r, const Data& d) {
    Sums s{};
    if (!r.main) {
        static constexpr uint8_t kPrefix[2] = {6, 1};
        s.head = crc16(&d[2], d.size() - 2, crc16(kPrefix, 2));
        return s;
    }
    static constexpr uint8_t kZeros[0x110] = {}, kSuffix[2] = {5, 0};
    s.rest = crc16(kZeros, 0x110 - (d.size() - 0x40), crc16(&d[0x40], d.size() - 0x40));
    s.near = crc16(&d[0x10], 0x30);
    s.head = crc16(kSuffix, 2, crc16(d.data(), 14));
    return s;
}
bool valid(const Region& r, const Data& d) {
    const Sums s = sums(r, d);
    if (!r.main) return get(&d[0], 2) == s.head;
    return get(&d[0xA], 2) == s.rest && get(&d[0xC], 2) == s.near && get(&d[0xE], 2) == s.head;
}

// The newest valid copy of a region, zeros if it was never written. False: both copies are broken.
// other: the copy to take if both are valid but their numbers do not follow each other
bool current(const Image& t, const Region& r, Data& d, int& area, int other = 0) {
    const size_t at = r.main ? 9 : 2;
    Data copy[2];
    bool good[2], blank[2];
    for (int a = 0; a < 2; a++) {
        copy[a] = load(t, r, a);
        blank[a] = !block_used(t, kAreas[a] + r.first);
        good[a] = !blank[a] && valid(r, copy[a]);
    }
    if (!good[0] && !good[1]) {
        if (!blank[0] && !blank[1]) return false;
        d.assign(r.size, 0);
        area = 0;  // the game's first save goes to the second area
        return true;
    }
    if (!good[0] || !good[1]) area = good[1];
    else if (copy[1][at] == (uint8_t)(copy[0][at] + 1)) area = 1;
    else if (copy[0][at] == (uint8_t)(copy[1][at] + 1)) area = 0;
    else area = other;
    d = copy[area];
    return true;
}
void save(Image& t, const Region& r, Data d, int area) {
    d[r.main ? 9 : 2]++;
    if (r.main) {
        const Sums s = sums(r, d);
        set(&d[0xA], 2, s.rest);
        set(&d[0xC], 2, s.near);
        set(&d[0xE], 2, sums(r, d).head);
    } else {
        set(&d[0], 2, sums(r, d).head);
    }
    store(t, r, 1 - area, d);
}

std::u16string text(const uint8_t* p, size_t n) {
    std::u16string s;
    for (size_t i = 0; i < n; i++) {
        const auto c = (char16_t)get(p + 2 * i, 2);
        if (!c) break;
        s += c;
    }
    return s;
}
void set_text(uint8_t* p, size_t n, const std::u16string& s) {
    for (size_t i = 0; i < n; i++) set(p + 2 * i, 2, i < s.size() ? s[i] : 0);
}
constexpr size_t villain_at(size_t i) { return 0x10 + 0x30 * i; }

bool usable(const Image& t) { return g_have_salt && get(&t[0x1E], 2) == crc16(t.data(), 0x1E); }
}  // namespace

void set_salt(const uint8_t* salt) {
    memcpy(g_salt, salt, kSaltSize);
    g_have_salt = true;
}

uint16_t crc16(const uint8_t* p, size_t n, uint16_t crc) {
    for (size_t i = 0; i < n; i++) {
        crc ^= (uint16_t)(p[i] << 8);
        for (int b = 0; b < 8; b++) crc = (crc & 0x8000) ? (uint16_t)(crc << 1 ^ 0x1021) : (uint16_t)(crc << 1);
    }
    return crc;
}

bool read_trap(const Image& t, TrapInfo& info) {
    Data d;
    int area;
    info = {};
    if (!is_trap(id(t)) || !usable(t) || !current(t, kRegionTrap, d, area)) return false;
    auto villain = [](uint8_t v) { return (uint16_t)(v >= 1 && v <= 46 ? 1000 + v : 0); };
    info.pretrapped = d[0] != 0;
    info.captured = d[1];
    info.special = villain(d[7]);
    for (size_t i = 0; i < info.villains.size(); i++) {
        const uint8_t* p = &d[villain_at(i)];
        info.villains[i] = {villain(p[0]), p[1] != 0, p[2], p[3], text(p + 4, 16)};
    }
    return true;
}
bool write_trap(Image& t, const TrapInfo& info) {
    Data d;
    int area;
    if (!is_trap(id(t)) || !usable(t) || !current(t, kRegionTrap, d, area)) return false;
    auto number = [](uint16_t v) { return (uint8_t)(v ? v - 1000 : 0); };
    d[0] = info.pretrapped;
    d[1] = info.captured;
    d[7] = number(info.special);
    for (size_t i = 0; i < info.villains.size(); i++) {
        const Villain& v = info.villains[i];
        uint8_t* p = &d[villain_at(i)];
        p[0] = number(v.id);
        p[1] = v.evolved;
        p[2] = v.hat;
        p[3] = v.trinket;
        set_text(p + 4, 16, v.nickname);
    }
    save(t, kRegionTrap, d, area);
    return true;
}
void put_villain(TrapInfo& info, uint16_t villain, bool evolved) {
    auto& v = info.villains;
    if (v[0].id == villain) {
        v[0].evolved = villain && (v[0].evolved || evolved);
        return;
    }
    size_t at = 1;
    while (villain && at < v.size() && v[at].id != villain) at++;
    Villain in;
    if (villain && at < v.size()) in = v[at];
    else for (at = 1; at + 1 < v.size() && v[at].id; at++) {}  // the first free place; if there is none the oldest goes
    if (v[0].id) std::move_backward(v.begin(), v.begin() + (long)at, v.begin() + (long)at + 1);
    else if (in.id) { std::move(v.begin() + (long)at + 1, v.end(), v.begin() + (long)at); v.back() = {}; }  // close the gap
    in.id = villain;
    in.evolved |= villain && evolved;
    v[0] = in;
    info.captured = std::max<uint8_t>(info.captured, (uint8_t)std::count_if(v.begin(), v.end(), [](const Villain& x) { return x.id != 0; }));
}

uint32_t max_experience(uint16_t id) { return id < 116 ? 199535 : 197500; }
bool read_figure(const Image& t, FigureInfo& info) {
    Data d, more;
    int area, area2;
    info = {};
    if (is_trap(id(t)) || !usable(t) || !current(t, kRegionMain, d, area) || !current(t, kRegionMore, more, area2, area)) return false;
    info.experience = get(&d[0], 3) + get(&more[3], 2) + get(&more[8], 4);
    info.money = (uint16_t)get(&d[3], 2);
    info.seconds = get(&d[5], 4);
    // the game takes the hat of 2011, then that of 2013/14, then that of 2012 (portal script)
    info.hat = d[0x14] ? d[0x14] : more[0xC] ? more[0xC] : more[5];
    info.trinket = more[0xD];
    info.upgrades = (uint16_t)((get(&d[0x10], 3) & 0x3FF) | (get(&more[6], 2) & 0xF) << 10);
    info.nickname = text(&d[0x20], 15);
    return true;
}
bool write_figure(Image& t, const FigureInfo& info) {
    Data d, more;
    int area, area2;
    if (is_trap(id(t)) || !usable(t) || !current(t, kRegionMain, d, area) || !current(t, kRegionMore, more, area2, area)) return false;
    // each game's counter is full before the next one counts
    uint32_t left = std::min(info.experience, max_experience(id(t)));
    const uint32_t first = std::min(left, 33000u), second = std::min(left -= first, max_experience(id(t)) - 33000 - 101000);
    set(&d[0], 3, first);
    set(&more[3], 2, second);
    set(&more[8], 4, left - second);
    set(&d[3], 2, info.money);
    set(&d[5], 4, info.seconds);
    set(&d[0x14], 2, 0);
    more[5] = 0;
    more[0xC] = info.hat;
    more[0xD] = info.trinket;
    set(&d[0x10], 3, (get(&d[0x10], 3) & ~0x3FFu) | (info.upgrades & 0x3FF));
    set(&more[6], 2, (get(&more[6], 2) & ~0xFu) | (info.upgrades >> 10 & 0xF));
    d[0x16] |= 1;  // "both regions are there" (prepareDataAreaHeader)
    set_text(&d[0x20], 16, info.nickname.substr(0, 15));
    save(t, kRegionMain, d, area);
    save(t, kRegionMore, more, area2);
    return true;
}
}  // namespace tag
