# The asset files

The game needs no ROM to run: it plays from a folder of files, made from the ROM once.

    make build/port/assets build/port/sbm2
    build/port/assets baserom.sfc assets       # 0.3 seconds
    build/port/sbm2                            # plays from ./assets (or name another folder)

The folder holds the original's pictures and sounds, so it is not in git (`/assets/` is ignored, and `tools/publish.sh`
refuses it). Edit a file, start the game again, and it is in. The game prints which files are edited; one it
can't use stops it with the file's name and the reason.

## What is in it

| Folder | Files | Edit with |
|---|---|---|
| `gfx/` | tiles as indexed PNG, 16 tiles a row: `stages/`, `battle/` (arenas), `objects/` (enemies and things, by tile set), `bosses/`, `scenes/` (menus, title, story, ending), `players.png` | a picture editor that keeps the palette (GIMP in indexed mode, Aseprite) |
| `colours/` | JASC palettes, rows of 16 colours | a text editor, Aseprite, GIMP |
| `maps/` | CSV: `*_field.csv` a stage's 64 x 64 pieces, `*_pieces.csv` the tile word of each piece, `*_types.csv` what it is (a tile code, docs/mechanics.md); the scenes' maps likewise | a spreadsheet or text editor |
| `music/` | the 22 tunes as MIDI, each with a CSV of its instruments and drums | a sequencer, a spreadsheet |
| `sound/` | `samples/sample_NN.wav` the instruments, 32 kHz mono (`samples_champion/` for the champion and lottery screens); `effects.txt` the sound effects as short scripts; `driver.bin` the sound chip's program | a sound editor, a text editor |
| `tables/` | CSV: enemies, animations, sprite layouts (`sprites/`), what stands in a stage, menus, the bosses' and players' numbers | a spreadsheet or text editor |
| `credits.txt` | the credits' text, not longer than it was | a text editor |
| `data/` | what is left, by its address: 47 KB of which a whole game reads some 300 bytes; most of it is what is left of the original's own program, which nothing runs | |

`index.txt` says where each file goes; the game reads only what it lists.

Things to know:

* **Pictures keep their size and stay indexed.** What counts is the colour *number*: a tile has 16 colours, and the
  number's last four bits are used. The palette in a PNG is there for the eye (each tile is shown in the colours the game gives it,
  as far as the maps tell); to change colours in the game, edit `colours/`.
* **A tile block may take more room than before.** The original leaves out tiles of one colour; if you paint those, the
  block moves behind the rest of the data by itself. The same goes for maps.
* **A few blocks end early.** The original reads past them into what comes next, so their PNG has fewer than 256 tiles.
* **A tune is a MIDI file with a track per voice**, eight at most. A track is the voice its name says (`voice 3`), or that of its channel, or the
  next free one. The program number is the row of the instrument in the CSV, not General MIDI, so another player will pick the
  wrong sounds; the notes are right. Drums are on channel 10 from key 36.
* **A voice plays one note at a time.** Two at once, or one held under others, are refused with the place. A note that lasts a little into the
  next slurs into it.
* **`loopStart` and `loopEnd` are where a tune goes round**: markers in each voice, or once in a track without notes, for all.
  What comes after `loopEnd` is not played. The game says so when a tune that looped does not any more.
* **The other markers** (`repeat`, `part`, ...) say which bars the original stores once; without them the tune takes more room. All tunes
  the game loads together share 10.5 KB of the sound chip's memory; the loader says when they don't fit. `stage_start` and `stage_clear`
  belong to every world.
* The driver's own commands are controllers (`song_controllers.hpp`). One with several numbers keeps those that are not given.
* **`effects.txt` needs all its effects**: the game plays them by number, and stops at one that is not there.
* **A row of a table says what it is, where it is, and its values.** Values can change; rows can't move, come or go.
  A comment above a row says what it is for and which file in `port/game` uses it, where the code tells. `#` lines are ignored.
* **A spreadsheet** may save semicolons, quotes and empty cells. Open a table with its columns as text, though: anything that looks like a
  number may come back as another one.
* **Samples keep their length**: a shorter WAV ends in silence, a longer one is cut. An untouched sample stays bit for
  bit; an edited one is packed again as BRR. A sample's loop point stays.
* The player of the normal game is `colours/players/normal_game.pal`; `character_NN` are the ones to choose in a battle.

To listen to a tune as the game plays it, `build/port/extract` renders `.spc` and WAV from the ROM.

## How it works

`port/assets/`:

* `catalogue` knows what is where: it follows the same tables in the ROM as the game (`stage_setup.cpp`, `palette.cpp`,
  the scenes' lists), so it finds every block, not only those a playthrough shows. What is neither known nor code (`code_ranges.hpp`,
  from the disassembly) comes out as tables, or as plain bytes, so nothing is missing.
* `pack` writes the files, and makes an image of the data from them. The game's code names its data by the original's
  addresses, so the image has everything at its old address; a block that has outgrown its place is found through
  `port/game/moved_data.hpp`.
* `table_finder` finds the tables: those the code names (`tables.cpp`), what they point to, and the animations and sprite
  scripts by walking them as the game does. `listing` is their CSV format.
* `csv` reads the cells of all tables.
* `song_code` reads and writes the sound driver's own notes, `song_play` plays them out into steps, `song_fold` finds the
  repeats again, `song_midi` turns steps into MIDI, `song_from_midi` back (`song_controllers.hpp`: which controller is which command);
  `song_instruments` is the table next to it. `effects` does the sound effects, `sound_parts` puts together what
  the chip gets at once.
* `png`, `tiles`, `samples`, `midi` are the formats.

Of the original's code the game needs only the frame waits (eight bytes, `lda $36 / cmp $36 / beq`): the machine's frame
clock looks for them. They are written by the loader, from the list in `index.txt`.

## How it is checked

* Extracting loads the folder again and compares every byte that is not code with the ROM.
* `build/port/assets_test FOLDER` edits files like a person would: every tile block repainted, a map, colours, samples, a note of
  every tune, every tune without its markers, tunes the way other programs write them, an effect, an enemy, the credits, and mistakes.
  `pictures` or `sounds` behind the folder does half; `move` leaves the tunes without markers.
* `tools/check_step.sh` does both and replays a battle (`full`: a whole game, 1-1 to the end of the credits) from the folder;
  every frame has to be as from the ROM. It also plays a battle with tunes that have outgrown their place.
* `build/port/romuse ROM OUT RUN` lists the bytes of the ROM a run reads and what reads them. Over a whole game, the battles and
  the menus, none of them is code but the frame waits.
