# From a port to a PC game

The goal: a repository of plain C++ that reads as if it had been written for the PC today. The ROM is needed once,
to extract the game's data to files that can be edited (docs/assets.md). No emulated memory, processor, video or
sound chip, no ROM addresses. The game plays exactly as before, and so does the bot.

## What is still in the way (2026-12-27, after stage D)

| What | Where | How much |
| --- | --- | --- |
| Emulated memory: `wram::u8/u16`, `Object`/`Player` views with byte offsets | port/game, planner, port/snes.c, port/bus.c | about 2,900 uses in 141 files |
| ROM addresses for tables | port/game | about 600 in 73 files |
| The asset index still names files by their address in the ROM | port/assets | |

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
  from the asset files by name. The addresses go, from the asset index too.
- **F. Bot and clean-up.** The planner reads `GameState`. Then the interpreter, comparison tools, old Lua bot and
  disassembly notes are removed, the directories are laid out as a game's, and the documents are rewritten.

## Rules

- Nothing may block or keep state outside `GameState` across a frame: the bot runs thousands of copies.
- Same frames, same pictures, same sound commands. A difference is a bug, also when it looks better.
- Extracted files, the ROM and anything generated from it stay out of the repository.
