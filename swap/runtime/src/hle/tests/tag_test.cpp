// Stand-alone test of ../tag.cpp:
//   clang++ -std=c++20 tag_test.cpp ../tag.cpp -o tag_test.exe
//   tag_test SALT [DUMP...]     SALT: a file with the 0x35 bytes at tag::kSaltAddress of the game's executable;
//                               DUMP: tag images (only read): prints what is on them and repeats the tests with a copy
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "../tag.h"

static int g_failed = 0;
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); g_failed++; } } while (0)

static bool read_file(const char* path, void* to, size_t n) {
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    const bool ok = fread(to, 1, n, f) == n;
    fclose(f);
    return ok;
}
static tag::Image blank(uint16_t id, uint16_t variant) {
    tag::Image t{};
    for (int i = 0; i < 4; i++) t[(size_t)i] = (uint8_t)(0x11 * (i + 1));
    t[0x10] = (uint8_t)id; t[0x11] = (uint8_t)(id >> 8);
    t[0x1C] = (uint8_t)variant; t[0x1D] = (uint8_t)(variant >> 8);
    const uint16_t c = tag::crc16(t.data(), 0x1E);
    t[0x1E] = (uint8_t)c; t[0x1F] = (uint8_t)(c >> 8);
    return t;
}
static bool same(const tag::Villain& a, const tag::Villain& b) {
    return a.id == b.id && a.evolved == b.evolved && a.hat == b.hat && a.trinket == b.trinket && a.nickname == b.nickname;
}

static void villain_test() {  // those that were inside come back with their state, none is lost while there is room
    tag::TrapInfo c;
    auto is = [&](std::initializer_list<uint16_t> ids) {
        size_t k = 0;
        for (uint16_t id : ids) if (c.villains[k++].id != id) return false;
        for (; k < 6; k++) if (c.villains[k].id) return false;
        return true;
    };
    tag::put_villain(c, 1011, true);
    tag::put_villain(c, 1013);
    tag::put_villain(c, 1015);
    CHECK(is({1015, 1013, 1011}) && c.captured == 3);
    tag::put_villain(c, 1011);
    CHECK(is({1011, 1015, 1013}) && c.villains[0].evolved && !c.villains[1].evolved);
    tag::put_villain(c, 0);
    CHECK(is({0, 1011, 1015, 1013}) && c.villains[1].evolved);
    tag::put_villain(c, 1015);
    CHECK(is({1015, 1011, 1013}) && c.captured == 3);
    for (uint16_t id = 1020; id < 1024; id++) tag::put_villain(c, id);
    CHECK(is({1023, 1022, 1021, 1020, 1015, 1011}) && c.captured == 6);  // 1013 was the oldest
}
static void trap_test(tag::Image t) {
    const tag::Image before = t;
    tag::TrapInfo a, b;
    CHECK(tag::read_trap(t, a));
    for (int i = 0; i < 300; i++) {  // more saves than the sequence number has values
        tag::put_villain(a, (uint16_t)(1001 + i % 46), i % 3 == 0);
        a.villains[0].hat = (uint8_t)i;
        a.villains[0].nickname = u"Nummer " + std::u16string(1, (char16_t)(u'A' + i % 26));
        CHECK(tag::write_trap(t, a));
        CHECK(tag::read_trap(t, b));
        CHECK(a.captured == b.captured);
        for (size_t k = 0; k < 6; k++) CHECK(same(a.villains[k], b.villains[k]));
    }
    CHECK(!memcmp(before.data(), t.data(), 0x80));  // the header
    for (size_t s = 0; s < 16; s++) CHECK(!memcmp(&before[s * 64 + 48], &t[s * 64 + 48], 16));  // the access blocks
    tag::Image broken = t;  // one broken copy: the other one counts; two: refused
    broken[0x8 * 16 + 3] ^= 1;
    CHECK(tag::read_trap(broken, b));
    broken[0x24 * 16 + 3] ^= 1;
    CHECK(!tag::read_trap(broken, b));
}
static void figure_test(tag::Image t) {
    const tag::Image before = t;
    tag::FigureInfo a, b;
    CHECK(tag::read_figure(t, a));
    for (uint32_t i = 0; i < 300; i++) {
        a.experience = i * 700 > tag::max_experience(tag::id(t)) ? tag::max_experience(tag::id(t)) : i * 700;
        a.money = (uint16_t)(i * 217);
        a.hat = (uint8_t)i;
        a.trinket = (uint8_t)(i % 34);
        a.upgrades = (uint16_t)(i * 37 & 0x3FFF);
        a.nickname = u"Stra\u00DFe";
        CHECK(tag::write_figure(t, a));
        CHECK(tag::read_figure(t, b));
        CHECK(a.experience == b.experience && a.money == b.money && a.seconds == b.seconds && a.hat == b.hat && a.trinket == b.trinket &&
              a.upgrades == b.upgrades && a.nickname == b.nickname);
    }
    for (size_t s = 0; s < 16; s++) CHECK(!memcmp(&before[s * 64 + 48], &t[s * 64 + 48], 16));
}
static std::string plain(const std::u16string& s) {
    std::string r;
    for (char16_t c : s) r += c < 127 ? (char)c : '?';
    return r;
}

int main(int argc, char** argv) {
    uint8_t salt[tag::kSaltSize];
    tag::TrapInfo trap;
    CHECK(tag::crc16((const uint8_t*)"123456789", 9) == 0x29B1);
    CHECK(!tag::read_trap(blank(211, 0x3001), trap));  // no salt yet
    if (argc < 2 || !read_file(argv[1], salt, sizeof salt)) { printf("usage: tag_test SALT [DUMP...]\n"); return 2; }
    tag::set_salt(salt);
    villain_test();
    for (uint16_t id = 210; id <= 220; id++) trap_test(blank(id, 0x3001));
    for (uint16_t id : {16, 114, 462, 505, 1015, 2015, 3000}) figure_test(blank(id, 0));
    CHECK(!tag::read_trap(blank(462, 0), trap));
    for (int i = 2; i < argc; i++) {
        tag::Image t;
        if (!read_file(argv[i], t.data(), t.size())) { printf("cannot read %s\n", argv[i]); g_failed++; continue; }
        tag::FigureInfo f;
        const char* name = strrchr(argv[i], '/') ? strrchr(argv[i], '/') + 1 : argv[i];
        if (tag::is_trap(tag::id(t))) {
            if (!tag::read_trap(t, trap)) { printf("%-32s broken\n", name); g_failed++; continue; }
            printf("%-32s trap %u/%04X inside %u%s \"%s\", captured %u\n", name, tag::id(t), tag::variant(t), trap.villains[0].id,
                   trap.villains[0].evolved ? " evolved" : "", plain(trap.villains[0].nickname).c_str(), trap.captured);
            trap_test(t);
        } else {
            if (!tag::read_figure(t, f)) { printf("%-32s broken\n", name); g_failed++; continue; }
            printf("%-32s figure %u/%04X xp %u money %u time %u hat %u trinket %u upgrades %04X \"%s\"\n", name, tag::id(t), tag::variant(t),
                   f.experience, f.money, f.seconds, f.hat, f.trinket, f.upgrades, plain(f.nickname).c_str());
            figure_test(t);
        }
    }
    printf(g_failed ? "%d checks failed\n" : "all passed\n", g_failed);
    return g_failed != 0;
}
