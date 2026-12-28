# The game's containers (`.bld`, `.arc`) and `tools/iga.py`

Both extensions are the same format: `IGA\x1A`, version 11, **little endian** (the files inside are big endian).

    python -I tools/iga.py list    C:\TrapPort\game\content\misc\UI_LevelSelect.bld
    python -I tools/iga.py extract C:\TrapPort\game\content\misc\UI_LevelSelect.bld C:\TrapPort\run\x "*.pak"

    sys.path.insert(0, "C:/TrapPort/tools"); import iga
    files = iga.load(path)                 # name -> bytes; load(path, "level.bld") reads only matching names
    a = iga.Archive(path); a.names(); a.entries[name]  # (offset, size, mode)
    a.read(name); a.read(name, 65536)      # the second only the beginning (whole 32 KiB blocks)

Names are stored in full, nothing has to be recovered. Checked over all 1926 containers of game and update: every
table can be read; about 69,500 of the 182,000 entries were unpacked with the right size.

## What is inside
| container | entries |
|---|---|
| `X.bld` | `level.bld`: one IGZ file with all objects (scripts, scene, small textures); often one `LANGUAGE.pak` per language: IGZ with the texts |
| `X.arc` | the big parts loaded one by one: textures `C:/tfb/build/wiiu/<source path>.png/0x<hash>.png.igb.tex.igz`, sounds `.enc` |

`game/update/content` holds newer versions of a few files, with the same relative path; it goes before `game/content`.

## Layout
| offset | type | meaning |
|---|---|---|
| 0x00 | 4s, u32 | `IGA\x1A`, version 11 |
| 0x08 | u32 | size of the tables behind the header |
| 0x0C | u32 | number of files n |
| 0x10 | u32 | sector size (0x800) |
| 0x14 | u32, u32 | hash search divider and slop (not needed for reading) |
| 0x1C | 3 x u32 | number of entries in the large, medium and small block table |
| 0x28 | u64, u32 | position and size of the name table |
| 0x34 | u32 | flags |
| 0x38 | n x u32 | hashes of the names, ascending |
| | n x 16 | u40 position, u24 order, u32 size (unpacked), u32 mode |
| | | large table u32, medium table u16, small table u8 |

Mode `FFFFFFFF`: stored, `size` bytes at the position. Otherwise the top 4 bits are the packing (2 = LZMA; 1 = deflate
never occurs in this game) and the lower 28 bits the index of the file's first entry in its block table. Table: size > 0x7FFF sectors:
large; size > 0x7F sectors: medium; else small. There is one entry per 32 KiB of unpacked data: the block's first
sector relative to the file's position, the top bit (0x80000000, 0x8000, 0x80) says that the block is packed.
A packed block: u16 length, 5 bytes LZMA properties (lc/lp/pb byte, u32 dictionary), then raw LZMA of that length.
Name table: n x u32 offset, then per file: name, 0, second name (empty), 0, u32 time.

## The object files inside (`IGZ\x01`, version 8, big endian), as far as `tools/portraits.py` reads them
Header: 0x10 number of fixups, from 0x14 on sections of 4 x u32 (name offset from 0x224, position, size, alignment) until
the position is 0. The first section holds the fixups (tag stored backwards, count, size, header size): `TMET` type names,
`RVTB` places of all objects (nibbles: 3 bits value, 4th bit "goes on"; place += value * 4 + 4), `EXID` pairs of FNV-1a hashes
of names outside of the file, `TMHN` memory blocks (size & 0x7FFFFFF, pointer).
Pointer: section << 27 | offset, sections counted without the fixup section. An object starts with its type index.

`igImage2`: +30 u16 width, u16 height, +36 u16 number of mipmaps, +3C index into `EXID` = pixel format
(98CB2A65 `dxt5_tile_cafe`, 61455AC9 `dxt1_tile_cafe`, 6BA271A2 `dxn_tile_cafe`), +48 index into `TMHN`.
Texels are GX2 tiled (2D_TILED_THIN1 from 32 x 16 blocks on if the size allows, else 1D), bottom line first, no swizzle.
`class Igz` and `picture()` in `tools/portraits.py` do this.

## Where the pictures are (all in `misc`)
| pictures | place |
|---|---|
| figures, items, location packs | `UI_Collection_Champions.arc`: `<id>_<variant>_<name>.png`, both decimal |
| traps | `ui_collection_traps.arc`: `<id>_<variant>.png` |
| villains | `ui_villainvault_stream.arc`: `<id>_villaincaptured.png`, `<id>_villainescaped.png` |
| hats | `StoreItem_Hat_<number>`: 36 good pictures; the others only as models in `outfit/Hat_<number>.bld` |
