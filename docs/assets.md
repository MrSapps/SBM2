# The asset files

The game needs no ROM to run: it plays from a folder of files, made from the ROM once.

    cmake -B build && cmake --build build
    build/bin/assets baserom.sfc assets       # 0.3 seconds
    build/bin/sbm2                            # plays from ./assets (or name another folder)

The folder holds the original's pictures and sounds, so it is not in git (`/assets/` is ignored, and `tools/publish.sh`
refuses it). Edit a file, start the game again, and it is in. A file it can't
use stops it with the file's name and the reason.

## What is in it

| Folder | Files | Edit with |
|---|---|---|
| `gfx/` | tiles as indexed PNG, 16 tiles a row: `stages/`, `battle/` (arenas), `objects/` (enemies and things, by tile set), `bosses/`, `scenes/` (menus, title, story, ending), `players.png` | a picture editor that keeps the palette (GIMP in indexed mode, Aseprite) |
| `colours/` | JASC palettes, rows of 16 colours | a text editor, Aseprite, GIMP |
| `maps/` | CSV: `*_field.csv` a stage's 64 x 64 pieces, `*_pieces.csv` the tile word of each piece, `*_types.csv` what it is (a tile code, docs/mechanics.md); the scenes' maps likewise | a spreadsheet or text editor |
| `music/` | the 22 tunes as MIDI, each with a CSV of its instruments and drums | a sequencer, a spreadsheet |
| `sound/` | `music.csv` which samples, effects and tunes are loaded together; `samples.csv` the instruments' samples with their loops and tuning, `samples/` the WAV files (32 kHz mono); `effects.txt` the sound effects as short scripts; `echo_filters.csv`; the `_prizes` ones are for the champion and lottery screens | a sound editor, a text editor |
| `tables/` | CSV: enemies, animations, sprite layouts (`sprites/`), what stands in a stage, menus, the bosses' and players' numbers | a spreadsheet or text editor |
| `credits.txt` | the credits' text | a text editor |

`index.txt` lists the files, with the sizes the game counts on; the game reads only what it lists, and the sounds that
`sound/music.csv` names. `group` starts files that have to fit in 64 KB together, because some tables refer to others in 16 bits.

Things to know:

* **Pictures keep their size and stay indexed.** What counts is the colour *number*: a tile has 16 colours, and the
  number's last four bits are used. The palette in a PNG is there for the eye (each tile is shown in the colours the game gives it,
  as far as the maps tell); to change colours in the game, edit `colours/`.
* **Files may grow or shrink**: things are found by name. Pictures and palettes keep their size.
* **The last tiles of a few pictures are rubbish.** The original unpacks those blocks past their end, into whatever comes next. Nothing shows them.
* **A tune is a MIDI file with a track per voice**, eight at most. A track is the voice its name says (`voice 3`), or that of its channel, or the
  next free one. The program number is the row of the instrument in the CSV, not General MIDI, so another player will pick the
  wrong sounds; the notes are right. Drums are on channel 10 from key 36.
* **A voice plays one note at a time.** Two at once, or one held under others, are refused with the place. A note that lasts a little into the
  next slurs into it.
* **`loopStart` and `loopEnd` are where a tune goes round**: markers in each voice, or once in a track without notes, for all.
  What comes after `loopEnd` is not played. The game says so when a tune that looped does not any more.
* **The other markers** (`repeat`, `part`, ...) say which bars the original stores once; a tune sounds the same without them.
  `stage_start` and `stage_clear` belong to every world.
* The original's own commands are controllers (`song_controllers.hpp`). One with several numbers keeps those that are not given.
* **`effects.txt` needs all its effects**: the game plays them by number, and one that is missing is refused.
* **A row of a table says what it is, its label, and its values.** Only rows that something refers to have a label. A reference is a
  label (`maps_1_4`, or `maps_1_4+12`: that many bytes further), or a whole file without its ending (`gfx/objects/set_01`); `0` is none.
  Labels that begin with a capital are those the code uses (`source/game/data_names.def`); they have to be somewhere.
  Rows can come and go, but many tables are read by number: put new rows at the end, or where a label starts something new.
  A comment above a row says what it is for and which file in `source/game` uses it, where the code tells. `#` lines are ignored.
* **An enemy is a row of `tables/enemies.csv`**: hit points, speed in pixels a frame (`0.5`; it is rounded to a 256th), score and so on. The
  `bomber` row below a mini boss is what it bombs with. Its label is the name of its kind, and `object` rows in
  `tables/stage_objects_and_windows.csv` put enemies into a stage by that name: `object,,80,160,dasher`. The names are in
  `source/assets/tables.cpp`. A kind only looks right where its pictures fit into the memory for a stage's tiles.
* **The bosses' numbers are in `tables/boss_*.csv`**: `box` rows say where one hurts or is hurt (edges in pixels from its place), `speed` rows how
  fast it goes (pixels a frame, right and down), `point` rows the places it goes to and where it feels flames. Hit points and
  timers are constants in `source/game/boss_*.cpp`.
* **A stage** has a `window` row (the player's first cell and the part that is shown) above its `object` rows, and an `items` row in
  `tables/stage_item_lists.csv` with what its blocks hide, by name: `items,...,speed,bomb,flame,end`. Its clock is in `tables/stage_rules.csv`.
  What an arena hides is a `counts` row in `tables/items_and_arena_item_counts.csv`, 63 items at most. The passwords are in
  `tables/passwords.csv`, the stages they start at (`3-1`) in `tables/password_stages.csv`.
* **The players' numbers** are in `tables/player_speeds_and_flights.csv` (`player_speed` rows, one a speed level, in pixels a frame) and
  `tables/player_items_and_poses.csv` (what a skull gives, by name; what a dead player loses and in which order; `presses` rows with
  the rhythm in which a disease drops bombs: `hold 3,rest 6`). The computer's are in `tables/computer_player.csv` and
  `tables/computer_player_walks.csv`, a value for each level, the best first.
* **A thrown bomb** follows the rows of `tables/flight_paths.csv`: a `flights` row for each distance, there a flight for each way
  (`flights_by_way`), and there a `flight` row a frame. Rows that end in `by_way` have values for right, left, down and up, in this order;
  some start with one for no way at all. `cells` rows name cells of a stage by column and row, from 0: `c4r6`.
* **The game reads the tables once, when it starts,** and refuses a folder that makes no sense with a message that says where.
* **A spreadsheet** may save semicolons, quotes and empty cells. Open a table with its columns as text, though: anything that looks like a
  number may come back as another one.
* **Samples and tunes may be as long as you like.** Where a sample loops is in `samples.csv`.
* The player of the normal game is `colours/players/normal_game.pal`; `character_NN` are the ones to choose in a battle.

## How it works

`source/assets/`:

* `catalogue` knows what is where in the ROM: it follows the same tables as the game (`stage_setup.cpp`, `palette.cpp`,
  the scenes' lists), so it finds every block, not only those a playthrough shows. What is neither known nor code (`code_ranges.hpp`)
  is tables. `addresses` says where the tables are that the game knows by name.
* `labels` gives the rows their labels and leaves out what nothing refers to.
* `pack` writes the files and reads them; `layout` puts what they become one after another in memory and fills in the references.
* `table_finder` finds the tables: those the code names (`tables.cpp`), what they point to, and the animations and sprite
  scripts by walking them as the game does. `listing` is their CSV format: what kinds of rows there are; `cell` is how a value is written in one.
* `csv` reads the cells of all tables.
* `sound_book` is all that is played, by name: `sound_rom` takes it from the ROM, `sound_files` writes it to files and reads them.
* `song_code` reads the original's notes, `song_play` plays them out into steps, `song_fold` finds the repeats again,
  `song_midi` turns steps into MIDI, `song_from_midi` back (`song_controllers.hpp`: which controller is which command);
  `song_instruments` is the table next to it. `effects` does the sound effects.
* `png`, `tiles`, `samples`, `midi`, `formats` are the formats.

## How it is checked

* Extracting loads the folder again and compares it with the ROM: every value, every reference, every tile. The sounds are read back
  and have to make the same files again.
* `build/bin/assets_test FOLDER` edits files like a person would: every tile block repainted, a map, colours, samples, a note of
  every tune, every tune without its markers, tunes the way other programs write them, an effect, an enemy, the credits, and mistakes.
  `pictures` or `sounds` behind the folder does half; `grow` leaves a row more in every table.
* `tools/check.sh` does both, plays every tune and effect from the folder (`test/sounds.txt` has what they sound like), and
  replays the recorded games from it; every frame has to be as from the ROM. It replays them once more
  with a row more in every table: a reference that nobody marked, or a table cut in two, would then show.
