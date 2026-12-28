// Editor for the figure on the portal (figure_edit.cpp): money, level, abilities, upgrade path, hat, trinket.
// Any thread. A change takes the figure off the portal for about a second. Traps have no such data.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Cpu;

namespace figure_edit {
constexpr int kMaxMoney = 65535, kMaxLevel = 20;

struct Ability {
    std::string name, description;  // in the game's language, UTF-8; empty until the figure has been in the game
    int price = 0;
    bool owned = false;
    int path = 0;  // 0 base, 1 path A, 2 path B, 3 soul gem, 4 wow pow
    int bit = 0;   // in tag::FigureInfo::upgrades
    int part = 0;  // index into State::parts
};
struct Part {  // a whole figure is one part; SWAP Force figures are top (0) and bottom (1)
    std::string name;
    uint32_t key = 0;  // portal::key
    int path = 0;      // chosen upgrade path: 0 none yet, 1, 2
    bool named = false;  // the game's texts are there
    std::string path_name[2], path_text[2];
};
struct Hat {
    int id = 0;               // the number on the figure
    std::string name, bonus;  // "+10 Elementarkraft"; trinkets have none
};
struct State {
    bool valid = false;    // a character is on the portal
    bool damaged = false;  // its data cannot be read
    std::string name;      // "Snap Shot" or "Magna Charge / Boom Jet"
    int money = 0, level = 0;
    uint32_t xp = 0;
    int hat = 0, trinket = 0;  // 0: none
    std::vector<Part> parts;
    std::vector<Ability> abilities;  // those of the path that is not chosen are left out
};

State state();
void request(bool on);         // the editor is open: the names are read from the game
std::vector<Hat> hats();       // every hat of the game, by id, with the names in the game's language; empty before the start
std::vector<Hat> trinkets();

// Of a SWAP Force figure, money, level, hat and trinket are those of the top half: the game uses only these.
void set_money(int money);
void set_level(int level);  // the experience becomes that of the start of the level
void set_hat(int id);       // an id of hats(), or 0. The player need not own it, and does not get it
void set_trinket(int id);
void set_ability(const State& s, int index, bool owned);  // index into s.abilities
void unlock_all();          // the abilities, soul gem and wow pow; path A where none is chosen
void choose_path(const Part& part, int path);  // 1 or 2; what was bought of one path counts for the other
}  // namespace figure_edit

void figure_edit_frame(Cpu* c);  // main guest thread, once per frame
