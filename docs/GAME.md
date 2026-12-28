# Skylanders Trap Team (EU v16): how the game works inside

For the cheat modules of the port. Addresses are those of `tfbGame_cafe.rpx`; names come from `gen/symbols.txt`.
Confidence: **proven** (seen in a run, or the code allows no other reading), **likely**, **guess**.
Tools: `tools/an_game.py` (names, callers, data, strings), `tools/an_dc.py` (rough decompiler), both read `gen/`.

## 1. Per-frame function (main thread)
| What | Address | Confidence |
|---|---|---|
| `tfbGame::tfbCafeApplication::frame()` | **02006C28** | proven (static) |

- `main` (020035AC): `tfbGameMain` once, then `do tfbGameUpdate() while (app[+14] == 0)`, then `tfbGameShutdown`.
- `tfbGameUpdate` (02003258): level switching (chapter 3), then `tfbGame::frameAdvance` (0200376C), which calls
  `app->vtable[+9C]`. The vtable (10002054 + ...) holds 02006C28; nothing calls it directly.
- Hook: `dispatch::set(0x02006C28, frame)`, original `f_02006C28`. r3 = the application, no result used.
- Attention: `streamContext::purgePreviousStream` (02000E50, start of every stream load) also calls `frameAdvance` (12 calls
  seen for a load), inside `tfbGameUpdate`, while the old objects are being released. `[101820A4]` is NOT a loading flag: it
  is the pointer to the `loadContext` object and never 0 after the start. The state is in two words:
  `request = [[1015B8F0] + 8]` (SwitchLevelMessage: 0 none, -1 finished, else the UTF-16 name of the wanted stream) and
  `file = [1015A980]` (`loadContext::_loadingFileName`: not 0 while the load thread works).
  **Purging = request != 0 && request != -1 && file == 0** at the start of the frame function. Proven in runs (log of
  hle/probe.cpp: each load is "PURGING" for 12 calls, then the file name appears).
- The hook as such is proven: probe.cpp and swap_levels.cpp use it.

## 2. The script system
Nearly all game logic is script data in `global.bld` and the level files, **with all original names**. Read it as text:

    python tools/an_script.py permanent/global.bld all C:\\TrapPort\\run\\global.txt      (114,000 lines; 86 scripts)
    python tools/an_script.py permanent/global.bld macro "Villain - Timer"           (one definition)
    python tools/an_script.py misc/Sky_Player_Traps_Sequence.bld grep "elements.first"
    python tools/an_igz.py permanent/global.bld show "trap object controls" 2        (raw objects)
    python tools/an_meta.py ScriptStructure tfbActorInfo                              (class layouts)

`->N` behind a line: last line of its block. A condition that fails goes on behind N; `AbstractFlow` is "else".
`'name'` is a global object, `g'name'` one of global.bld seen from another file, `$name` a field or local variable.

### Layouts (proven: static metadata of the executable, `an_meta.py`, and read this way in runs)
All objects: +0 vtable, +4 reference count; vtable +C `getMeta()`, meta object +8 name. Named objects: +8 name (char*, bit 0 may be set).
| Class | Fields |
|---|---|
| all script objects (`tfbScriptObject`) | +8 name, +C getter `(ScriptVariant&)`, +10 setter `(const ScriptVariant&, ScriptVariant&)`, +14 resetter |
| `ValueInfo` (numbers) | +1C type (meta: `[101C3AE0]` Int, `[101C3AF0]` Float), **+20 value** (int or float after the type), +18 reset value |
| `ScriptReference`, `PlacementReference`, `ScriptSetReference` | +18 type, **+1C object** (counted reference) |
| `ScriptStructure` | **+18 list of fields** (0 until first used), +1C definition |
| `ScriptSet` | +18 list |
| lists (`igObjectList` and all others) | +8 count, +C capacity, +14 pointer to the elements |
| `StringInfo` | +18 UTF-16 text in the chosen language |
| `tfbActorInfo` (placed things) | +20 id, +3C position (3 floats), +54 state (0 player, 1 active, 2 inactive, 3 removed, 5 template), +58 clones, +A8 script (`tfbScriptInfo`), +B0 local variables (list) |

- Every field of a structure is an object of its own with its name at +8, so `object.field.field` can be walked by name.
- `ScriptVariant` is one word (value or object) plus one spare word; the type is the function result (meta object).
- To set a reference: write +1C, then call `igSmartPointerAssign` 021F82CC (old, new), which moves the counts.
- Engine values such as "Load Level" or "Pause State" are interface objects with getter and setter:
  `System::constructInterface` 020ED03C lists them all with their functions.

### Finding a global object at run time (proven)
`dir = [101820B4]` (global.bld; `[101820A8]` is bootstrap.bld), next part `[dir + C8]`. `list = [[dir + C0] + 14]`; elements at
`[list + 14] + 4 * i`, count `[list + 8]`; compare the name. Level and character streams: `ctx = [101820A4]`, `[ctx + 10]` slots
of 12 bytes at `[ctx + 18]`, first word = dir. Slots seen: 0 the level, 1 to 4 characters and villains, 8 misc, 10 items.
global.bld stays loaded for good and its objects keep their addresses during a run; look them up once after the start.
Objects inside level streams die with the level. Working code for all of this: **`hle/probe.cpp`** (`find_object`, `resolve`, `show`).

### Trying things out
`WWHD_PROBE='1500:get trap object controls;1500:watch Cutscene State;1600:hold <path>=1'`, commands at the head of probe.cpp; runs with
`tools/an_probe.ps1` (own folders `build/probe`). Frames there are calls of the frame function (about TV frame + 1).

## 3. Levels
| What | Where | Confidence |
|---|---|---|
| start a level | reference **`Change Level`** := a `StringInfo` of global.bld | **proven** (Level_302 from the game mode menu) |
| level title now | reference `Current Adventure Title` -> StringInfo `Level_302_ChompyWurm(1)`; null in the hub and title | proven |
| loaded level's file | `level progression data.current level load request` -> StringInfo, text = file name | likely (script LevelSwitch 2293) |
| loading | `Loading Level` = 1 from the request until the level runs | proven (frames 1063 to 1309) |
| save slot in use | `Current_SaveGame_Slot`: 0 to 3; also 0 before a choice, so it does not tell whether one was made | proven (slot 1: 0) |

- Path: `PauseController.ai` 1078 sees `Change Level` and loads `item/Sky_Systems_LevelSwitch`; that script closes menus and cutscenes, shows
  the loading picture, picks the hub's stage, and sets the engine value "Load Level". It clears `Change Level` itself.
  The game's own macro is `Level - Load - Load to Level` (Spyro_AdventureData.ai 233); it also sets, before,
  `level progression data.level end seq` = 0, `.level end preloaded` = 0, `.previous level load request` and `.current level load request`.
- `999_Level_Village` is the academy; the script finds the right hub level (`Level_Hub_2014_01..03`) from the save.
- Do not do it while a film plays (`UI Systems.movie playing` > 0): the request then waits until the film is over (seen).
  Set during the legal text it crashed in our renderer, `gfxvk::bind_stage` (exception, reproducible twice at frames 420 and 600 of an uncapped run).
- `hle/swap_levels.cpp` does it (`swap_go_to_level`, `WWHD_TEST_LEVELS`). Proven in one run: level 313, 314, academy, 300. A level that is only just beginning must
  be left alone: asked for in the start of another one, the game then wanted a Skylander on the portal for ever (seen once).
- Native level below it: `[101C3968]` `_levelLoadRequest` (StringInfo) is read by `tfbScriptUpdateGame::update` 02023998. Do not use it alone: no cleanup.
- Debug menu: `DEBUG_CHEATS_ENABLED` is 1 in the file but `PauseController.ai` sets it to 0 for the finished game; the menu itself
  (`Pause Menu - Show Debug Menu`) and the level list are cut out of the content (guess: no script defines their contents). `alchemy.xml startLevel` works for any
  `level/*` name (tfbGameMain 020028D0) but runs without a save slot (likely).

StringInfo to set (left) and title (`<name>(1)`), in the order of the save data (index 0 to 21, proven):
Level_313_Tutorial, Level_314_Tutorial2, Level_316_PirateFortress, Level_300_BirdCage, Level_306_Copter, Level_304_WaterWave,
Level_311_Arkeyan_Mechanism, Level_310_EvilTwins, Level_318_DOTAFortress, Level_309_Sewer, Level_305_ToyFactory, Level_307_Clockworks,
Level_326_SciFi, Level_303_DOTA, Level_312_AirPirates, Level_302_ChompyWurm, Level_319_Pyramid, Level_301_TheMachine,
Level_308_NiteLite, Level_320_Light_Exp, Level_325_FlynnXP, Level_327_Kaos_Exp. Others: 999_Level_Village, Title_Load, Credits_Load.

## 4. Health
`P = portal player interface.players playing.N` (set; empty outside levels).
| What | Path | Confidence |
|---|---|---|
| health now, most | `P.minion data.creature info.hp`, `P.minion data.creature info.character parameters.hp max` | proven to read (290 of 290) |
| cannot be hurt | `P.minion data.creature info.invulnerable` > 0 | **proven** (Combat.ai 622: no damage is taken off; the game itself uses it in cutscenes and while a figure swaps) |
| element of the figure | `...character parameters.elemental type` | proven (Snap Shot: 1) |
| used figures | `portal tag interface.tag stored data` (set): `prodid`, `rfid`, `data` = health, `data max` | proven to read (462, 290, 290) |
| exhausted figures | the same with `data` = 0, and the set `portal tag interface.defeated` | likely (Portal_PlayerInterface.ai 676 to 808) |

- Damage: Combat.ai 619 to 629 `hp = hp - damage`; no native function writes it. All kinds end there; bottomless pits are a separate path.
- **Invincible** (`hle/life_cheat.cpp`): each frame set `invulnerable` = 1 for every player playing. The scripts set it back to 0 (seen after a swap), so
  repeat it; when the cheat is switched off, set 0 once, but not while `Cutscene State` > 0. It applies to a played villain too:
  `minion data` then belongs to the villain (seen: 1019_StunGun, hp 100000; hits cost him time instead, whatever `invulnerable` says).
- **Revive all** (same file): exhausted figures are taken off the portal, then `data` = `data max` for all, `defeated` emptied, and they are put back.
- Proven with an enemy that goes on hitting: 290 -> 188 without; 980 frames unchanged with it; 117, 44, exhausted after switching off.
- When an exhausted figure leaves the portal its health (below 0) is written into its record again, unless it stands in `defeated`
  (PortalObject_Minion.ai 1693): fill the record only after it has left.

## 5. Traps and villains
Trap id = 210 + element: 0 magic, 1 water, 2 air, 3 undead, 4 tech, 5 fire, 6 earth, 7 life, 8 dark, 9 light, 10 Kaos (proven).
Villain id on the tag = 1 to 46 = file number - 1000 (`monster data.monster definitions`: `storage id`, `element`, `name`,
`savegame index` = id - 1, `ally stream`); all 46 were read from the running game and agree with `portal::villains()`.

`trap object controls` (T) holds everything:
| What | Path | Confidence |
|---|---|---|
| trap on the portal | `T.trap toy data` (`toy id`, `toy subtype`, `elements`), `T.trap tag data`; null: none | proven (211, 12289 = 3001h) |
| villain inside | `T.active monster def` | proven (Chill Bill after `set_villain`) |
| playing time left, most | `T.timer control.timer value` (s), `T.cur villain def.timer - base amount` (45), `... tag-in threshold` (15) | proven |
| state | `T.timer control.timer depleting`: 1 being played, 0 / -1 not | proven |
| **time stands still** | **`T.timer control.timer update disabled` = 1** | **proven**: 1 s per second before, unchanged for 1500 frames after |

- The game's own switch is the macro `Villain - Timer - Set Timer Unlimited Mode` (Sky_Allies.ai 1273). It is set back at a level change
  (LevelSwitch 2012), so write it every frame. Hits still cost time (PortalObject_SoulCage.ai 534, 5 s per 100 damage): also write
  `timer value` = `timer - base amount` while `timer depleting` > 0. A challenge level flag exists too: `level control data.ally - unlimited timer`.
- `hle/villain_cheat.cpp` only refills `timer value`: 850 frames at 45 s while the enemy goes on hitting (a hit takes about 4 s, given back 1 to 2 frames
  later); switched off, the time runs down to 0 and the figure comes back (proven). `update disabled` is left alone.
- ZL swaps between figure and villain (seen: button 0080).
- `pokePlatformUsageForTrap` 020378E4 only marks the platform on the tag (bytes 130h, 135h, 13Ah). `getToyClass` 0204ACC4 sorts the ids
  (210 to 220: D2h). Tag layout: docs/PORTAL.md.

### Quests ("Verstärkung") - proven in a run, Slobber Trap at Gumbus in Level_314
- Every villain has one quest (`monster definition.quest`: `index`, `title`, `description`). 48 scripts give them, all alike; the table with script, villain and range is in
  `hle/villain_cheat.cpp`. The place is the actor that runs the script (Level_312 Tessa: its local variable `Tessa`).
- The player answers the prompt with ZR within its `active range`, standing on the ground (Dialogue_UI.ai 175 to 350). The script calls `Villain - Quest - Check State`:
  not begun: `Initiate Quest` (bit in `quest - ally quest - quest status`) and a talk; begun: is the villain in the trap on the portal (`return - in crystal`)? Played or not
  does not matter: `Villain - Force Player to be Ally` (Sky_Allies.ai 113) brings him in itself and sets `portal player interface.operation params.lock ally tagged in or out` = 1 until the end.
- End: `Villain - Quest - Complete`: bit `collection - criminals - quests completed`, and "evolved" on the tag of the trap that is on the portal then.
- So the cheat only changes the trap. A trap that comes onto the portal always sends its villain into the game at once.
- **Distances in the scripts are in feet**, positions (+3C) in metres: range 35 works at 10.2 and not at 11.4 (`script::kFoot`). The gates' 20 are 6.1 metres.

### Health of a figure that was away
- `portal tag interface.tag stored data` keeps `data` and `data max` for each figure; on entering (PortalObject_Minion.ai 1262 to 1316) it gets `data`, whatever its maximum is by then.
  After a new level in the editor `hle/figure_edit.cpp` writes 1000000 into `data` while the figure is away; the game cuts it to the new maximum. The bar on screen is only drawn anew on entering, hits and level-ups, so `hp` set later does not show (seen: 410 of 1275).

### Capture (`CaptureSequence.ai` in the stream misc/Sky_Player_Traps_Sequence) - proven in a run, Sheep Creep in Level_313
- A villain in a level is an ordinary enemy with a "criminal" record; its script starts the capture as soon as its `hp` is <= 0 (Sky_Traps.ai 181).
- `trapping data.defeat data.defeated actor` != null: the sequence runs. Its state: `capture sequence controls.capture sequence data.state`
  (`capture sequence controls` is an object of that stream). Seen: 1 to 5 (beaten, wanted poster), **6 waits for a trap or "don't trap"**, 7 to 11 (capture,
  trap scene "A Weiter"). `....capturable data.monster definition` has `element`, `storage id`, `name` of the villain.
- **The only test** is line 891: `trap object controls.trap toy data.elements.first` == the villain's element. A trap that is put on the emulated portal
  during state 6 is taken about 45 frames later. `trapping data.last defeat result`: 1 trapped, 2 sent to the vault.
- Afterwards `trapping data.villain just captured data` stays set until the trap scene has been left with A, then `defeated actor` goes to null.
- The cheat "right trap steps in" (`hle/villain_cheat.cpp`) does nothing but change the trap on the portal at state 6.
- Trap taken off before state 6 is over: the sequence ends only if one was on it at the start (line 202).
- Test without playing: `tools/an_probe.ps1`, Level_313: `+10:warp Sheep_Villain/6,6,3;+12:set Sheep_Creep_Active=1;+14:wake Sheep_V|Setup_Sheep_C;+110:hpof Sheep_Villain=0`.

## 6. Gates, dialogues, films, language
**Elemental gates** (script `Elemental_Gate_Base_2014.ai` in each level): the gate is a `tfbActorInfo` whose id (+20) is its element. Once
a second it looks for a player's figure that has this element *and is a Trap Master* and writes the distance to its local variable `ELEMENTAL RANGE`
(1000: none). In the state "1- Inactive Wait for approach" it opens at `ELEMENTAL RANGE` <= 20 (line 315) by itself, plays its effects and saves.
- **Proven** (`hle/gate_cheat.cpp`): the life gate of Level_313 stays shut for a water figure 10 units away, and opens with its effect as soon as the distance is written
  into `ELEMENTAL RANGE`. Gates have state 2 until the player is near, 3 while their part of the level does not exist.
- There is no second kind of gate for Trap Masters. Light and dark gates are the same script with ids 8 and 9; they show "unknown" until a light or dark
  figure was used once (`$Light/Dark  Locked Out`, two blanks).
  **Proven:** with the cheat the light gate of Level_313 opens for the same water figure although it is still "unknown".
- An opened gate is saved by the game (`SAVE STATE OPEN`, line 322): it stays open after the cheat was switched off.

**Conversations**: `UI Systems.current dialogue ui` (reference; null: none). The player skips with **X** if `.text data.skippable` is not 0 and `.state` < 10
(Dialogue_UI.ai 1135). **Cutscenes**: `Cutscene State` > 0; two systems: the old one skips on X when
`cs control data.cs state data.skip state` == 0 (setting it to 1 is the skip itself, CutsceneSystem.ai 462), the new one skips
`cs control data.current cs` on X after 1 s if its definition is `skippable`.
Setting `cs control data.DEBUG - allow all cutscenes to skip` = 1 and `DEBUG_RunningBuildAndLaunch` = 1 makes all of them skippable (likely; the second has other effects).
Seen: the talk with Cali in the academy (ZR starts it) has `skippable` = 0; its pages go on by themselves; according to the script X has no effect then (not pressed in the run). No skippable
conversation has been seen in a run yet.
**Films**: `UI Systems.movie playing`; X or + skips (proven for the logo films and Eon's intro when the picture is there).
- `hle/dialog_skip.cpp` presses X for the player, only while one of these can be skipped and `menu control data.current menus` is empty. The game's own code then does the rest; choices need A and are not touched.
  Proven: the intro of Level_302 ended early with X every 40 frames.
- `Cutscene State` stays at 1 if a hook freezes: never write it.

**Language**: `tfbGameMain` shows `bootstrap_lang` (language choice and legal pictures) if `[app + C]` (root language) is -1, checked at 02002C64.
Just before it calls `startFrames` 02006BA8 through the vtable (+94). **Hook proposal:** `dispatch::set(0x02006BA8, ...)`: write `[r3 + C]` = language id, then the
original. Ids (same as the old port): 4 Danish, 5 Dutch, 6 English, 7 Finnish, 8 French, 9 German, 14 Italian, 17 Norwegian, 21 Spanish, 23 Swedish.
**Proven** (`WWHD_PROBE_LANGUAGE=8`): no choice screen, the title is there at frame 37 instead of 224 (with key presses), level names are French.
`bootstrap_lang` is not loaded at all then, so its legal pictures are gone too; the copyright page (`item/legal`) stays.

## 7. Save data
- Files `user/Save_Header` (380 bytes) and `user/Save_Slot_1..4` (1004 bytes): 94 and 250 numbers of 32 bits, **big endian**, then a checksum, also
  big endian: FNV-1a (start 811C9DC5, factor 01000193) of all bytes before it. **Proven** with a real save: all five checksums are right, and the slot
  gives criminals = {20}, trapped = {20}, what the player had really caught. Written by `System::tickSaveGame` 020EE9FC. `savegame version` is 0.
- In memory: `console save params.save val set` and `.header save val set` (sets of ValueInfo, one per number): change them there and let the game save.
- The numbers are one bit field: field i of a parameter begins at bit `bit index + i * num bits`, word = bit / 32, bit 0 is the lowest bit of the word (proven with the same save). The table below was read from the running game (`console save params`): the last bit used in a slot is 7999 = 250 * 32: **proven**.

| file | parameter | first bit | bits | fields | limit |
|---|---|---|---|---|---|
| header | savegame version | 0 | 8 | 1 |  |
| header | expansion unlocks | 8 | 1 | 4 |  |
| header | options sound vols | 12 | 8 | 4 |  |
| header | options flags | 44 | 1 | 8 |  |
| header | portalmaster ID | 52 | 32 | 2 |  |
| header | slot level IDs | 116 | 8 | 4 |  |
| header | slot minions collected | 148 | 9 | 1 |  |
| header | slot complete pct (signed) | 157 | 8 | 4 |  |
| header | slot time played | 189 | 32 | 4 |  |
| header | completion flags | 605 | 1 | 2 |  |
| header | portalmaster - total stars collected | 317 | 8 | 4 |  |
| header | collection - toys | 607 | 1 | 1936 |  |
| header | collection - toys - items | 2543 | 1 | 192 |  |
| header | collection - toys - swapper tops | 2735 | 1 | 64 |  |
| header | collection - toys - traps | 2799 | 1 | 116 |  |
| header | collection - toy element counts | 2915 | 8 | 10 |  |
| slot | quest - ally quest - quest status | 0 | 1 | 48 |  |
| slot | collection - legendary treasure | 56 | 1 | 22 |  |
| slot | collection - legendary treasure equipped | 78 | 1 | 22 |  |
| slot | collection - story tablets | 100 | 1 | 22 |  |
| slot | collection - upgrade tokens | 122 | 1 | 36 |  |
| slot | collection - cards | 158 | 1 | 46 |  |
| slot | collection - hats | 204 | 1 | 254 |  |
| slot | collection - level up tokens | 458 | 1 | 10 |  |
| slot | collection - baubles | 468 | 1 | 40 |  |
| slot | collection - fairy tokens | 508 | 1 | 22 |  |
| slot | collection - charms | 530 | 1 | 8 |  |
| slot | arena progress | 538 | 4 | 6 |  |
| slot | arena - last track | 562 | 4 | 1 |  |
| slot | arena - last arena per track | 566 | 2 | 6 |  |
| slot | card game - last hand | 578 | 8 | 6 |  |
| slot | expansion unlocks | 626 | 1 | 4 |  |
| slot | enemy intros complete | 630 | 32 | 60 |  |
| slot | flags - global | 2550 | 1 | 35 |  |
| slot | flags - player | 2585 | 1 | 32 |  |
| slot | heroic challenges purchased | 2617 | 1 | 10 |  |
| slot | items - card game skip | 2627 | 8 | 1 |  |
| slot | items - lockpuzzle skip | 2635 | 8 | 1 |  |
| slot | option - difficulty | 2643 | 4 | 1 |  |
| slot | difficulty tracking | 2647 | 8 | 66 |  |
| slot | level flags | 3175 | 20 | 22 |  |
| slot | level flags - objectives | 3615 | 4 | 22 |  |
| slot | level flags - areas | 3703 | 30 | 22 |  |
| slot | portalmaster - stars | 4363 | 1 | 180 |  |
| slot | portalmaster - rewards | 4543 | 2 | 40 |  |
| slot | portalmaster - rank | 4623 | 6 | 1 | 40 |
| slot | village generic vars | 4629 | 32 | 100 |  |
| slot | collection count - toys | 7829 | 9 | 1 |  |
| slot | horde mode - level progress | 7838 | 4 | 1 |  |
| slot | horde mode - highest endless wave cleared | 7842 | 10 | 1 | 1000 |
| slot | horde mode - enemies killed | 7852 | 9 | 1 | 500 |
| slot | collection - criminals | 7861 | 1 | 46 |  |
| slot | collection - criminals - trapped | 7907 | 1 | 46 |  |
| slot | collection - criminals - quests completed | 7953 | 1 | 46 |  |

- Not filled at the title screen (0 bits there): elemental gates, minions; unused or defined later.
**What the values mean** (scripts of all levels read; the rules agree with a finished-story slot in all 22 chapters, and the game shows an edited slot as intended: **proven**)
- `level flags`, one field of 20 bits per chapter (index as in chapter 3), bit 0 upwards: finished, chest 1 to 3, villain safe, level up token 1 to 4 (unused),
  elemental gate 1 to 4, scroll hint, all areas, target time, no life lost, no change of figure, enemy goal, everything collected (SaveGame_Init.ai 627).
  `- areas`: one bit per area, `- objectives`: one per task of the story. How many a chapter has, its villains, quests, figures and hats stand in the call of
  `Level - _Level Defintion` in its scripts; the table is in `hle/progress_cheat.cpp`.
- `portalmaster - stars`: 0 to 87 four per chapter, 88 to 99 end of the story (all twelve at once, Phase401.ai), 100 to 129 arenas (5 per arena: 1, 1, 1, 2),
  130 to 179 Kaos mode (levels 1 to 9: 3, 3, 4, 5, 5, 5, 7, 8, 10). A chapter's four (ObjectivesScreen.ai 371 to 860):
  1 finished; 2 no life lost, all areas, enemy goal, villains beaten, gates; 3 scroll, 3 chests and safe, soul gems, winged sapphire, legendary treasure (not in the
  first chapter), hats; 4 time, quests, no change of figure, only once Kaos has been beaten.
- Header: `slot complete pct` = stars 0 to 99 that are there (-1: empty slot), `total stars collected` = all of them. The screens with the slots read these two.
- `rank` follows from the stars: ranks 2 to 6 cost 2 each, to 10: 3, to 18: 4, to 24: 5, to 39: 6; 40 at 180. `rewards`, index = rank: 1 waits, 2 fetched.
- Indices: scrolls, sapphires = chapter; legendary treasures = the chapter's `id`; `upgrade tokens` (soul gems) = place in `toy data.sky4 character loads`;
  criminals, trapped = `savegame index` (storage id - 1); quests = `quest.index` of the villain; cards = `card id`; hats, baubles = id (names: `HatsUI_Names`,
  `BaublesUI_Names`; hats 46, 53, 59, 62, 68, 70, 75, 96, 231 are never given).
- `arena progress`: finished stages of each arena, 0 to 4; the fourth gives hat 233, 224, 234, 236, 228, 230. `horde mode - level progress`: finished levels, 0 to 9.
- `flags - player` 0: the slot has been begun, 6: hint of the card game seen, 8: card game open, 9: first arena open (the shop sells it). `options flags` 3 upwards: story finished on difficulty 0, 1, ... (4: Nightmare is announced as unlocked).
  `flags - global` 34: food of the heroic challenges. `village generic vars`: rooms and talks of the academy; 29 to 40 are chosen by chance by the game.
- `expansion unlocks`: the four chapters that a figure of its own opens (18 to 21), in the slot and in the header.

**Saving from outside** (`hle/progress_cheat.cpp`, proven): when `[101C42CC]` (`save state`) is 0 and `savegame control data` has no request: `[101C42D0]` =
name (`SaveNames_Slots.N`, `SaveName_Header`), `[101C42D8]` = the list (+18) of the set `SaveGame` or `SaveGame_Header`, both with igSmartPointerAssign, then
`[101C42CC]` = 2; it is 0 again when the file is written. At the end 3. The game computes the checksum.
`level progression data.adventure data.N.complete` / `.unlocked` are read from the bits only at the title: set them too.
Test: `WWHD_TEST_PROGRESS=60:all=100`, `60:ch1=2,1%arenas=2,4%hats=none`.

The "complete save files" from the net are not complete: slot 1 has the story finished (33 %, 34 stars), slot 2 only the Kaos mode, 3 and 4 are empty.

## 8. Portal thread, memory
- Portal thread: "Portal IO thread" (`deviceIOThreadFunction` 0203CC30) calls `updateIo` and sleeps: 20 ms after a round without work (return
  address 0203CCE0), 2 ms after one with work (0203CCC8). It starts the transfers (`updateGet` 0203C0C0: `HIDRead` with a callback; `beginOutput` 0203C3F0: `HIDWrite`).
  The same instructions follow both, so for save states they are one place (`same_place` in threads.cpp). During a capture it hardly ever sleeps 20 ms (run).
- Threads: the same 24 from the title screen on, in every level; a level load starts and ends none (proven, states load after a restart).
- `[101C440C]` != 0: `tickSaveGame` works on a save file (static).
- Pools: `igGetMemoryPool(index)` 0221E3D0; `igMemoryPool` +14 size, +3C used, +40 peak, +48 name, +C index (the same as in the old game).
  In Level_302: String 4 MB, **used 78 KB** (the old leak is not here so far), Default 322 MB with 173 MB used, VramB 350 MB with 317 MB used (peak 319), Static 16 MB with 7.7,
  Bootstrap 4 MB with 1.2, MEM1 full on purpose. Proven for one level; not measured over many loads.
