# Portal of Power, figures and traps in Trap Team

Addresses: `tfbGame_cafe.rpx`, EU v16. **Code** = read in the translated code; **run** = seen in the game's traffic
(`WWHD_TRACE_PORTAL=1`) or in tags it has written; **public** = notes of the Runes project
(NefariousTechSupport/Runes, Docs/SkylanderFormat.md), compared with the code as far as stated.

## USB (class tfbCafeHidManager)
| Fact | Where | Proof |
|---|---|---|
| Device 1430:0150, both numbers are swapped by the game itself | 0203D3E0, 0203E534 | code, run |
| `HIDDevice` stays in use: its address must not change | 0203D178 | code |
| Start: `HIDGetDescriptor` type 2 (first 10 bytes, then all), `HIDSetIdle`, `HIDSetProtocol`. The game waits for the callbacks of the last two | 0203CFE4, 0203D734 | code, run |
| The total length in the descriptor is read big-endian; then the walk to the first output endpoint | 0203D090 | code |
| Output endpoint 2 = portal with a speaker (`audioSupported`). Ours has it | 0203D120, 0203DF08 | code |
| Sounds for the portal are stopped if it has no speaker, not moved to the TV; `hle/portal.cpp` mixes them into the game's sound | 020717AC, 02072970 | code |
| The read callback asks for the next report itself: callbacks must not run inside `HIDRead` | 0203BF98, 0203C0C0 | code |
| Commands go through `HIDSetReport`; `HIDWrite` carries only sound (64 bytes at a time, 8500 Hz, 16 bit) | 0203E42C, 0203C3F0 | code, run |
| At most one command per 50 ms (16 ms while the portal's speaker is on) | 0203C454 | code |

## Commands (tfbPortalDriver_V2)
| Command | Meaning, answer | Where |
|---|---|---|
| `R 00` | `R major minor`. Below 1.31 (011F) the portal is refused, below 2.5 (0205) the old way of colours, from 2.24 (0218) on the game sends `M`. We say 2.27 (021B) | 0204351C, 02044F44, data 1015AB44/48 |
| `A 0/1` | `A on battery 77`. Battery above 61 (hex) is good, up to 52 too low | 0204371C |
| `S` | status: 32 bits (2 per slot: bit 0 there, bit 1 changed), then a counter, then 1. Taken only while active | 02043218-020433A4 |
| `Q slot+n*10 block` | n (1 to 15) = blocks it would like. Answer `Q 10+slot block data16`; it takes min(n of the answer, what fits in the report) = 1 and asks for the rest | 02043EB0, 020439C8 |
| `W 10+slot block data16` | answer `W 10+slot block`; every block is read back and compared | 02043B28 |
| `M on` | speaker. Repeated until the answer has the same value | 02044EC0, 02043C88 |
| `J side r g b ms` | fade a light; the answer is ignored | 020433D0 |
| `L`, `C`, `V` | lights and vibration, no answer | 020451D0 |

**The trap's place.** The driver treats all 16 slots alike (one loop, 020432F0). What a figure is follows from its id
alone: `getToyClass` 0204ACC4 gives 210 (D2) for ids 210 to 220, and only this makes a trap (`processTagHeader` 0204CAD8).
Which slot number a trap gets does not matter. Other classes: 0 characters, 200 items (200-209, 230-233, 3200-3204),
300 packs (300-308, 3300-3303), 400 legendary (404, 416, 419, 430), 500 minis (502-505, 514, 519, 526, 540-543). Ids 506 to 510
have no class (-1), but their models exist and the tag code treats them as figures.

## Tag
1 KiB = 64 blocks of 16 bytes. Header 00-1F: serial number, id at 10 (24 bits), variant at 1C, crc over 00-1D at 1E.
Blocks from 08 on are encrypted, except every 4th (access bits): AES-128 ECB, key = MD5 of the header (20 hex bytes) +
block number + 35 (hex) bytes of text at 1000E800 (020404A0). The runtime takes that text from the game's memory.
A block of zeros was never written and counts as zeros. All crc: CCITT, start FFFF, little endian. **run**: tags written by
this game, and 6 regions of a played dump, have the right sums in `hle/tag.cpp`.

Data lie twice, from block 08 and from block 24. A save goes to the older copy with sequence + 1; both valid copies must be
neighbours in number (0204CFF8). Sizes come from the table 10011584 (0204ECA0):

| | first region | second region |
|---|---|---|
| figure | 08-10 (70 bytes) | 11-15 (40 bytes), own sequence |
| trap | 08-22 (150 bytes) | none |

**run**: traps saved by the game itself have exactly these sums; a save is 20 blocks, then the header (08 or 24), then block 06.

First region: 09 sequence, 0A crc of the data from 40 on (figures: with zeros up to 110 bytes; 020481B8), 0C crc of 10-3F,
0E crc of 00-0D + `05 00`. Second region: 00 crc of `06 01` + its bytes from 02 on, 02 sequence.

**Trap** (offsets in the region; public; usage at 130 agrees with `loadCompleted` 02037754):
00 sold with a villain, 01 number of villains caught, 07 that villain; then six records of 30 (hex) bytes from 10 on:
villain, evolved, hat, trinket, nickname (16 characters). The first is inside, the other five were there before;
130 usage. Villain numbers are 1 to 46 = file names 1001 to 1046 without the 1000 (both lists have the same order).

**Figure** (public; experience, gold and time agree with played dumps):
00 experience of 2011 (24 bits, to 33000), 03 gold, 05 seconds, 10 upgrades, 14 hat of 2011, 16 bit 0 "second region is
valid", 20 nickname. Second region: 03 experience of 2012, 05 hat, 06 more upgrades, 08 experience of 2013, 0C hat, 0D trinket.
Trap Team shows the hat of 2011, without one that of 2013/14, then that of 2012 (portal script, read, not run).

## Traps in the content
`character/Crystal_<id>_<n>.bld`: n is the low byte of the variant (52 of 59 traps of the figure collection agree; the other
seven leave exactly one file per element and were given its number, see `trap_variant` in portal.cpp: an inference).
Two files belong to no trap that is known: 211_04 and 217_02.

## Villains
Names, elements: `portal::villains()`. Element: trap 210 magic, 211 water, 212 air, 213 undead, 214 tech, 215 fire, 216 earth,
217 life, 218 dark, 219 light, 220 Kaos (first from public lists; the running game has the same, GAME.md chapter 5). The German texts of the game use the English names (Dr. Krankcase,
Broccoli Guy, Cross Crow, Golden Queen ...).

## Rules of the emulated portal
- Three places: characters, one trap, one item or pack. A new one replaces only its own kind.
- Taking off waits until 0.4 s have passed since the last `W` (at most 5 s); the next figure comes 25 reports later.
- Every write goes to a new file that then replaces the old one.
- `set_villain` on a trap that stands there: off, written, on again.
- **run** (level 302, `WWHD_TEST_PORTAL`): Threatpack put into Tidal Tiki from outside, called with ZL; an item beside it; Food Fight for Snap
  Shot; Flood Flask with Chill Bill instead of the first trap, called; the first trap back while Chill Bill was out: Threatpack is active
  again; Bop (mini) as character. Taken off in the middle of a save: the removal waited for all 22 blocks. After killing the program and
  a new start the villain is in the trap.
