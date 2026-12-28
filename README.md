# Skylanders Trap Team – Android port

A native Android (arm64, Vulkan) and Windows port of the Wii U version of Skylanders Trap Team (EU, v16), made by static
recompilation. It is the sister of the
[SWAP Force port](https://github.com/Expanivers/Skylanders-Swap-Force-Android-Port) and based on
[wwhd-recomp-mods](https://github.com/asadsi/wwhd-recomp-mods) and
[ZeldaWWHDRecomp](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDRecomp).

**There is no game in this repository**: no game files, no recompiled game code, no pictures, no APK. You need your own
copy of the game, and everything made from it (generated code, pictures, the APK) must stay with you.

## Features

**Skylanders and traps without a portal**
- An emulated Traptanium Portal: a character, a trap and an item stand on it together, chosen from a menu with pictures,
  filtered by element and series. SWAP Force figures can be mixed, top and bottom half on their own.
- Villains are captured into the trap on the portal and stay in it. A villain can also be put into a trap of its element
  from the menu.
- The villains' voices from the portal's speaker are played with the game's sound.
- Figures keep their level, gold and upgrades.
- Editor for the figure on the portal: hat, trinket, gold, level, abilities and upgrade path. After a new level the figure
  comes back with full health.

**Saving**
- Save states: four slots that keep exactly this moment and still load after the app was closed, and automatic ones in a slot
  of their own.
- Export and import of saved games and figures as one ZIP. Saved games and figure dumps of Cemu can be imported as well.
- Save game editor: chapters, villains, villain quests, hats, trinkets, arenas and Kaos mode one by one, or everything to 100 %.
  A backup is made before the 100 %.

**Less waiting**
- Quick start past the logos and films, with the language already chosen.
- Skip button for dialogues, cutscenes and films, or skipping by itself.
- Straight to Skylanders Academy, past the tutorial.

**Cheats** (all off by default)
- Invincible: your Skylanders lose no health.
- Revive all Skylanders that are exhausted.
- Elemental gates open for any Skylander.
- Villain time never runs out.
- The right trap steps in: when you capture a villain, a trap of its element comes onto the portal, afterwards yours comes back.
- The villain for a quest steps in: the same for the villain quests, if he has been caught before.

**Picture and battery**
- 576p (the original), 1152p, 1728p or 2304p; 30 or 60 frames per second; even frame pacing.
- Smart upscaling (edge-adaptive, after AMD FSR 1) for 576p: close to 1152p at far less power. Measured on one phone in one
  place of the game: about 650 mA instead of 1065 mA, display included ([docs/POWER.md](docs/POWER.md)).
- Anti-aliasing, 16x anisotropic filtering, original 16:9 or stretched to the whole display.
- The GamePad screen in a corner, on its own or off; display of frame rate, temperature and load; other Adreno drivers can be
  installed.

**Controls, setup and languages**
- Touch buttons with adjustable size and visibility; Bluetooth and USB controllers with free button mapping and vibration.
- Guided setup on the first start. It takes the game from a folder or unpacks a `.wua` of Cemu by itself.
- Menus and setup in German, English, French, Italian, Spanish, Dutch, Danish, Finnish, Norwegian and Swedish; the game's
  own language is chosen separately.

### Limits

- Only the EU version with update 16. Android: arm64, Android 13 or newer, Vulkan 1.3. Tested on one phone, a Galaxy S26 Ultra.
- **The game has not been played through.** The levels load on the PC, but only parts of a few have really been played, so expect
  faults. Bosses and captures with the light, dark and Kaos traps have not been tested.
- The cheat for villain quests has been tested with one quest of 48, on the PC.
- One player only. 60 frames per second has hardly been tested. Heroic challenges are missing in the save game editor.
- The translations apart from German and English have not been proofread. Corrections are welcome (`swap/translations/`).

## What is in it

- `swap/` – the runtime (Cafe OS layer, GX2 on Vulkan, menus, cheats) and the Android app; the name comes from the SWAP Force port
- `tools/` – the recompiler setup (`gen_trap.py`), readers for the game's archives and scripts (`iga.py`, `an_*.py`), pictures for
  the menus, test and build scripts
- `docs/` – what was found out about the game: [scripts and addresses](docs/GAME.md), [archives](docs/IGA.md),
  [portal, figures and traps](docs/PORTAL.md), [power](docs/POWER.md)
- `wwhd/` – the original project's sources, unchanged: `gen_trap.py` uses its recompiler
- `swap/third_party_src/` – the source archives of the libraries

No other source repository is needed.

## Building (Windows)

The scripts expect everything in `C:\TrapPort`, the Android SDK in `C:\Android\Sdk`, and put the APK into
`C:\Cemu\Games\trapteam-android` (see `tools\phone_build.ps1`; make the folder first).

1. `git clone` this repository to `C:\TrapPort`
2. Put your extracted game into `C:\TrapPort\game`: `code`, `content`, `meta` and `update\content`
3. Generate the game's code: `python tools\gen_trap.py C:/TrapPort/game/code/tfbGame_cafe.rpx C:/TrapPort/gen`, and the
   menu pictures with `tools\portraits.py` and `tools\hat_pictures.py`
4. Needed: Visual Studio 2022 build tools, LLVM, CMake, Ninja, Python 3, JDK 17, Android SDK 36 with NDK 30.0.16248370
5. `tools\phone_build.ps1 -NoInstall` builds the APK (Gradle fetches the Android build tools from Google)
6. For the PC version: the Vulkan headers (from `swap/third_party_src/vulkan`) and a `vulkan-1.lib` in `C:\TrapPort\vulkan`, then `tools\build_pc.ps1` and `tools\run_pc.ps1`

Optional: `tools\profile_build.ps1` and `tools\profile_run.ps1` play some levels on the PC and make a profile that lets the compiler
optimize the phone version. On the first start the app guides through its setup.

## Licence

MPL-2.0 ([LICENSE](LICENSE)), as in the original project; see [NOTICE](NOTICE) and [CREDITS.md](CREDITS.md) for
third-party parts. Developed with AI assistance (Claude).

An unofficial fan project, not affiliated with or endorsed by Activision or Nintendo. All names belong to their owners.
