// The game's script variables by name (layouts and names: docs/GAME.md, chapter 2). Nearly all game logic is script
// data, and every object, structure field and local variable has kept its name.
//
//   script::Obj timer = script::path("trap object controls.timer control.timer value");
//   if (timer) script::set_number(timer, 45);
//
// Only inside the frame functions that swap_levels.cpp calls (main guest thread, not while a level is being released):
// everywhere else ready() is false and nothing is found. Never keep an Obj from one frame to the next, except global()
// ones; look it up again, that is cheap. 0 is "not there": before the start, between levels, a null reference.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Cpu;

namespace script {
using Obj = uint32_t;  // guest address of an object

bool ready();            // the global scripts are loaded and may be looked at now
bool purging();          // the game is releasing a stream: nothing may touch its objects
uint32_t generation();   // changes whenever a stream (level, figure, menu) was loaded or released

// ---- finding ----
Obj global(const char* name);  // an object of global.bld or bootstrap.bld; they stay where they are for the whole run
Obj loaded(const char* name);  // also in the streams that are loaded now (level, capture sequence, ...)
Obj follow(Obj o);             // the object behind a reference, through several; anything else is returned as it is
Obj field(Obj structure, const char* name);  // follows a reference first
Obj item(Obj set, int i);      // -1: the last one
int count(Obj set);            // 0 also for null
// "object.field.field"; a number picks the element of a set, "last" its last one. Follows references on the way, not at the end.
Obj path(const std::string& p);
Obj path(Obj from, const std::string& p);

// ---- reading and writing ----
bool is_number(Obj o);
double number(Obj o, double otherwise = 0);         // also through a reference to a number
double number(const std::string& p, double otherwise = 0);
bool set_number(Obj o, double v);                   // as the variable's own type; false: no number
bool set_number(const std::string& p, double v);
bool set_reference(Obj reference, Obj to);          // to may be 0; the counts are kept right
std::string name(Obj o);
std::string text(Obj string);                       // of a StringInfo or a reference to one, UTF-8, in the game's language

// ---- things in the world ----
enum State { kPlayer = 0, kActive = 1, kInactive = 2, kRemoved = 3, kTemplate = 5 };
int state(Obj actor);
int id(Obj actor);
constexpr float kFoot = 0.3048f;  // distances in the scripts are in feet, positions in metres (measured at a prompt: 35 is 10.7)
bool position(Obj actor, float out[3]);
bool set_position(Obj actor, const float in[3]);    // with everything that is fastened to it
std::string script_name(Obj actor);                 // the file name of its script, "Chest.ai"
Obj local(Obj actor, const char* name);             // a local variable of its script; 0 while the script does not run
// the placed actors of all streams, with clones and without templates, that run this script; remembered per generation
const std::vector<Obj>& actors(const std::string& script_file);

// ---- the players ----
int players();         // how many play now
Obj player(int i);     // 'Portal - Player Data'
Obj player_actor(int i);  // the figure or the villain that is being played
bool cutscene();       // also while a film plays

void begin(Cpu* c);    // swap_levels.cpp, around the frame functions; calls restore the registers themselves
void end();
void invalidate();         // the memory is another one now (a save state was loaded)
void forget();         // a save state was loaded: every object may lie elsewhere
Cpu* cpu();            // of the running frame function
}  // namespace script
