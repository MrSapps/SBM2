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
| `sound/` | `samples_*/sample_NN.wav` the instruments, 32 kHz mono; `*.bin` the sound driver and the songs' notes | a sound editor |
| `data/` | everything else by its address: tables, animations, sprite layouts, texts | a hex editor |

`index.txt` says where each file goes; the game reads only what it lists.

Things to know:

* **Pictures keep their size and stay indexed.** What counts is the colour *number*: a tile has 16 colours, and the
  number's last four bits are used. The palette in a PNG is there for the eye (each tile is shown in the colours the game gives it,
  as far as the maps tell); to change colours in the game, edit `colours/`.
* **A tile block may take more room than before.** The original leaves out tiles of one colour; if you paint those, the
  block moves behind the rest of the data by itself. The same goes for maps.
* **A few blocks end early.** The original reads past them into what comes next, so their PNG has fewer than 256 tiles.
* **Samples keep their length**: a shorter WAV ends in silence, a longer one is cut. An untouched sample stays bit for
  bit; an edited one is packed again as BRR. A sample's loop point stays.
* The player of the normal game is `colours/players/normal_game.pal`; `character_NN` are the ones to choose in a battle.

**Not there yet:** songs are the driver's own note data (`.bin`), not something a music program opens. For listening,
`build/port/extract` renders them to `.spc` and WAV, and takes screenshots of whole screens. The tables in `data/`
could get names and formats of their own one by one (`port/assets/catalogue.cpp`).

## How it works

`port/assets/`:

* `catalogue` knows what is where: it follows the same tables in the ROM as the game (`stage_setup.cpp`, `palette.cpp`,
  the scenes' lists), so it finds every block, not only those a playthrough shows. What is neither known nor code (`code_ranges.hpp`,
  from the disassembly) comes out as plain bytes, so nothing is missing.
* `pack` writes the files, and makes an image of the data from them. The game's code names its data by the original's
  addresses, so the image has everything at its old address; a block that has outgrown its place is found through
  `port/game/moved_data.hpp`.
* `png`, `tiles`, `samples` are the formats.

Of the original's code only the frame waits are in the image (eight bytes, `lda $36 / cmp $36 / beq`): the machine's frame
clock looks for them. They are written by the loader, from the list in `index.txt`.

## How it is checked

* Extracting loads the folder again and compares every byte that is not code with the ROM.
* `build/port/assets_test FOLDER` edits files like a person would: every tile block repainted, a map, colours, samples,
  and mistakes.
* `tools/check_step.sh` does both and replays a battle (`full`: a whole game, 1-1 to the end of the credits) from the folder;
  every frame has to be as from the ROM.
* `build/port/romuse ROM OUT RUN` lists the bytes of the ROM a run reads and what reads them. Over a whole game, the battles and
  the menus, none of them is code but the frame waits.
