# From a port to a PC game

The goal: a repository of plain C++ that reads as if it had been written for the PC today. The ROM is needed once,
to extract the game's data to files that can be edited (docs/assets.md). No emulated memory, processor, video or
sound chip, no ROM addresses. The game plays exactly as before, and so does the bot.

## What is still in the way (2026-12-27)

| What | Where |
| --- | --- |
| The bot reads the game through a copy in the original's memory layout | port/old_layout, planner |
| Tables are read as bytes and words at an offset (`wram::rom16`) instead of as typed records | about 340 lines in port/game |
| The asset files say where they lay in the ROM, and refer to each other by address | port/assets, docs/assets.md |

Done in stage E so far: all state is `GameState`, and the code knows its tables by name (port/game/data.hpp). Only
port/assets/addresses.cpp says where they are in the ROM.

## The referee

`tools/golden.sh` replays the recorded runs and compares, frame by frame, a hash of the picture and a hash of the
sound commands with references made by the last build that still had the emulated machine (tag `emulated-machine`).
It knows nothing of the memory layout, so it holds for every stage below. While the layout is unchanged,
`MEMORY=1 tools/golden.sh` (the hash of all memory) stays the stricter check. `tools/check.sh` runs everything.

## Stages

Each one is a series of small steps; a step is merged when the referee and the bot's checks are green.

- **A. Referee.** (Done.) The references above, for all recorded runs.
- **B. Control flow.** (Done.) A game step is a C++ function call. Routines that wait for a frame (fades, pause, the stage
  introduction, tile uploads) are steps on a small stack of plain ids inside the game state, so that a copy of the
  state is still a complete save, which the bot's look-ahead needs. Scene tasks and boss states are looked up in a
  table of functions. The adapters, the hook table and the processor go.
- **C. Picture.** (Done.) The game fills a description of the picture (layers, sprites, palettes, scroll and window per
  line, rotation); a renderer draws it. Registers, DMA and video memory ports go.
- **D. Sound.** A sequencer and mixer in C++ play the songs, instruments and effects from their files, compared
  with the sound chip's output. The chip and its driver go. Done: port/audio. Each tune (60 s) and effect was
  compared with the chip note by note: same notes, samples, volumes and pitches, up to 20 ms apart (up to 50 ms in a
  few tunes), and within 1 % as loud. Where an effect takes a voice within milliseconds of a note of the music, one of
  the two can be missing or extra, in about 1 note of 1,000. bot/test/sounds.txt keeps what it sounds like now.
- **E. State and data.** Memory becomes plain structs in one copyable `GameState`; tables become typed data loaded
  from the asset files by name. The addresses go, from the asset index too. What is left of it, in this order:
  1. Rows of the CSV files get a label where something refers to them, and references are written as `label` or
     `label+offset`. The game's names are labels. The extractor makes them; the ROM's addresses stay in it.
  2. Loading lays the files out one after another in groups and then resolves the references, so a file may grow or
     shrink. References within a group are offsets from its start. An untouched folder gives the layout the original
     had, which keeps the referee exact. A test that shifts every group finds references that nobody marked.
  3. The index has no addresses, checksums, fillers or left-over code. The list of moved files goes.
  4. The readers in port/game become typed tables, file by file.
- **F. Bot and clean-up.** The planner reads `GameState`. Then the interpreter, comparison tools, old Lua bot and
  disassembly notes are removed, the directories are laid out as a game's, and the documents are rewritten.

## Rules

- Nothing may block or keep state outside `GameState` across a frame: the bot runs thousands of copies.
- Same frames, same pictures, same sound commands. A difference is a bug, also when it looks better.
- Extracted files, the ROM and anything generated from it stay out of the repository.
