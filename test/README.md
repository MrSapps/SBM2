# Recorded games and what they should give

| File | What |
|---|---|
| `game/whole_game.txt` | the bot's game from the title to the end of the ending |
| `battle/`, `menus/`, `pause/` | battles (one in each of the 12 arenas), menus and pauses, made by hand or by `gen.py` |
| `golden.md5` | checksums of the references `tools/golden.sh` compares the pictures and sounds with |
| `views.md5` | checksum of what the bot sees in the whole game (`bot --views 11`) |
| `sounds.txt` | what every tune and effect sounds like, in numbers (source/audio/test.cpp) |
| `scenarios/` | moments where the bot once went wrong; see below |

A recording is text: `<frame> <buttons>` where the buttons change (source/app/recording.hpp).

## Scenarios

Each file is a moment from an earlier playthrough: a comment that says what went wrong, where it starts, for some the
buttons up to the moment, how many frames the bot gets, and what its log has to say for a pass or a failure. They were
made for the bot's first version and nothing runs them now; they are kept so that they can become tests of this one.
