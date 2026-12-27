# Super Bomberman 2 for the PC

The whole game in C++, with SDL2 for the window, the sound and the controllers, and a bot that plays it through. It
plays frame for frame like the original.

The game's pictures, maps, tables and music are not in this repository. They are made once from a ROM you own, as
files you can edit, and the game plays from those.

## Build and play

Needs a C++17 compiler, make, zlib and the SDL2 development files.

    make                                    # the game, the bot and the program that makes the asset files
    build/port/assets baserom.sfc assets    # once; the USA version, SHA-1 14e4d0b3d00fd04f996eea86daa485a35e501853
    build/port/sbm2                         # plays from ./assets, or name another folder

| Key | Button |
|---|---|
| arrows, or the pad or left stick | move |
| Z, X, A, S | B, A, Y, X |
| Q, W | L, R |
| Enter, right Shift | Start, Select |
| Tab | 8 times as fast while held |
| F11, Esc | full screen, quit |

Game controllers are players 1 to 5; the keyboard is player 1 too. `sbm2 --replay FILE` shows a recorded game, for
example `bot/test/game/whole_game.txt`. port/sdl_main.cpp lists the other options.

## Change the game

`assets/` holds indexed PNGs, palettes, CSV tables and maps, MIDI music and WAV samples. Change a file and start the
game again. docs/assets.md says what is where.

## The bot

    build/port/bot assets --after bot/test/game/whole_game.txt --take 1928 --until 58 --frames 400000

It takes over where the recorded menus end and plays from 1-1 to the ending. It looks at the game's state, plans
what to do in the stage (planner/goap.hpp), and tries each move on a copy of the game before it makes it
(planner/play/run_ahead.hpp). Without arguments it lists its options.

## Where things are

| Folder | What |
|---|---|
| `port/game/` | the rules: players, bombs, enemies, bosses, stages, menus, scenes. All state is in one `GameState` (state.hpp) |
| `port/video/`, `port/audio/` | the picture and the sound |
| `port/assets/` | the asset files: made from the ROM, and loaded |
| `port/sdl_main.cpp` | the window, the keyboard, the controllers |
| `planner/` | the bot, its tests in `planner/test/` |
| `bot/test/` | recorded games, and what they should look and sound like |
| `docs/` | how the game works (mechanics.md, enemies.md), the asset files, the bot's view of the world |

## Tests

    make test               # the bot's unit tests
    tools/check.sh quick    # everything but the bot's whole game
    tools/check.sh          # everything, about ten minutes

The check replays the recorded games and compares every frame's picture and sound with references, makes and edits the
asset files, plays all tunes, and has the bot play the game through: it must press the same buttons as when it was
recorded. It needs the ROM as `baserom.sfc`. The references of `tools/golden.sh` are made on your machine with
`tools/golden.sh record`; `bot/test/golden.md5` has their checksums.
