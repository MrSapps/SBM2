# From a port to a PC game

The goal: a repository of plain C++ that reads as if it had been written for the PC today. The ROM is needed once,
to extract the game's data to files that can be edited (docs/assets.md). No emulated memory, processor, video or
sound chip, no ROM addresses. The game plays exactly as before, and so does the bot.

## What is still in the way (2026-12-28)

| What | Where |
| --- | --- |
| Animations, sprites and a few start records are read as numbers from one block of bytes (`data::words`, `data::Reader`) instead of as typed records; the tables of players, bombs, flames, enemies, bosses, stages, arenas and menus are done (`*_tables.hpp`), but for pictures, tiles, colours and scripts, which are found by name | source/game/data.hpp |
| A few fields of an object's record have a name for each kind of object that uses them | source/game/object_record.hpp |
| Flags without a name: plain numbers such as `state = 0x9000` | source/game |

Done: all state is `GameState`, the code knows its tables by name (source/game/data.hpp), only source/assets says where
they are in the ROM, the bot reads `GameState` and plays from the asset files, and the documents describe this code.

## The referee

`tools/golden.sh` replays the recorded runs and compares, frame by frame, a hash of the picture and a hash of the
sound commands with references made by the last build that still had the emulated machine (tag `emulated-machine`).
It knows nothing of how the program is built inside. `tools/check.sh` runs everything.

The references of the 12 arenas, the continue screen, the team battle and the champion were made later, by c82a2a6, and
compared with a78d011, which still had the emulated machine: the sounds and what the rules decide are the same in every
frame, and so is the picture but for its lowest line, where the original shows a line of sprites it does not use.
They found two tables that were cut short when the files stopped having addresses: the way back in a pipe, and the
word after the empty picture.

The bot's own game (`test/bot/whole_game.txt`, 204,003 frames) was played on the original's code too, by the last build
that could run it: the sounds and what the rules decide are the same in every frame, and so is the picture, drawn every
13th. All that differs is what the original leaves in the bomb list and does not read: remains of a scene's tiles while
one is loaded or shown, and in a bomb's list of flames before it goes off. A new recording of the bot's needs this again.

## Stages

Each one is a series of small steps; a step is merged when the referee and the bot's checks are green.

- **A. Referee.** (Done.) The references above, for all recorded runs.
- **B. Control flow.** (Done.) A game step is a C++ function call. Routines that wait for a frame (fades, pause, the stage
  introduction, tile uploads) are steps on a small stack of plain ids inside the game state, so that a copy of the
  state is still a complete save, which the bot's look-ahead needs. Scene tasks and boss states are looked up in a
  table of functions. The adapters, the hook table and the processor go.
- **C. Picture.** (Done.) The game fills a description of the picture (layers, sprites, palettes, scroll and window per
  line, rotation); a renderer draws it. Registers, DMA and video memory ports go.
- **D. Sound.** (Done.) A sequencer and mixer in C++ play the songs, instruments and effects from their files, compared
  with the sound chip's output. The chip and its driver go. Done: source/audio. Each tune (60 s) and effect was
  compared with the chip note by note: same notes, samples, volumes and pitches, up to 20 ms apart (up to 50 ms in a
  few tunes), and within 1 % as loud. Where an effect takes a voice within milliseconds of a note of the music, one of
  the two can be missing or extra, in about 1 note of 1,000. test/sounds.txt keeps what it sounds like now.
- **E. State and data.** Memory becomes plain structs in one copyable `GameState`; tables become typed data loaded
  from the asset files by name. The addresses go, from the asset index too. What is left of it, in this order:
  1. (Done.) Rows of the CSV files get a label where something refers to them, and references are written as `label` or
     `label+offset`. The game's names are labels. The extractor makes them; the ROM's addresses stay in it.
  2. (Done.) Loading lays the files out one after another in groups and then resolves the references, so a file may grow or
     shrink. References within a group are offsets from its start. An untouched folder gives the layout the original
     had, which keeps the referee exact. A test that shifts every group finds references that nobody marked.
  3. (Done.) The index has no addresses, checksums, fillers or left-over code. The list of moved files goes.
  4. The readers in source/game become typed tables, file by file. (Done: by number or one after the other, no offsets.)
- **F. Bot and clean-up.** (Done.) The bot reads `GameState`. The interpreter, comparison tools,
  old Lua bot and disassembly tools are removed, the directories are laid out as a game's, and the documents are rewritten.

## Rules

- Nothing may block or keep state outside `GameState` across a frame: the bot runs thousands of copies.
- Same frames, same pictures, same sound commands. A difference is a bug, also when it looks better.
- Extracted files, the ROM and anything generated from it stay out of the repository.
