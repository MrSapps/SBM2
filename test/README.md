# Recorded games and what they should give

| File | What |
|---|---|
| `game/whole_game.txt` | a game of the bot's from the title to the end of the ending; the game is held to it, so it stays |
| `bot/whole_game.txt` | the game the bot plays now; a bot that decides otherwise needs a new one (`bot --record`) |
| `bot/` | the tests of the bot's parts, and the worlds they use |
| `battle/`, `menus/`, `pause/` | battles (one in each of the 12 arenas), menus and pauses, made by hand or by `gen.py` |
| `golden.md5` | checksums of the references `tools/golden.sh` compares the pictures and sounds with |
| `views.md5` | checksum of what the bot sees in the whole game (`bot --views 11`) |
| `sounds.txt` | what every tune and effect sounds like, in numbers (source/audio/test.cpp) |
| `scenarios/` | moments where the bot once went wrong, as tests; see below |

A recording is text: `<frame> <buttons>` where the buttons change (source/app/recording.hpp).

## Scenarios

Moments from earlier playthroughs where the bot went wrong or got stuck. The bot plays on from there and has to get to a
later stage without a death. `tools/scenarios.sh` plays them (part of `tools/check.sh`), `tools/scenarios.sh all` the slow
ones too, `tools/scenarios.sh 4-2 world3` those with that in their name; `build/bin/bot assets --scenario FILE` plays one
and shows what the bot thinks.

    # what went wrong (then: the notes are about the bot of that time)
    stage 4-2
    carries speeds 5, bombs 9, flames 9, remote_bombs 2, hearts 4      what the player brings along
    places remote       its bombs: plain (if left out), remote, pierce, power, jelly
    lives 4
    random 1561         the random numbers' seed: where the items are, and what the enemies do
    until 4-3           or "ending"
    within 21600        frames for the bot (a stage's clock is about 15,700)
    lost                it does not get through; the three that say so can't be won
    slow                only played with "all": more than about 5 seconds
    late 4386           this frame was on the screen for two (the old machine was busy), which bombs count
    pads                what was pressed since the stage began, as in a recording; the bot goes on from its end
    0 none
    17 a

They were made from the old bot's runs. Where these could be played again (152 moments), the scenario leads to the very same
moment: player, enemies, field and random numbers; in five of them something small differs.
