// The game's sounds and music: what is to be played waits in a queue, and the player (audio/player.hpp) gets one thing
// a frame.
#pragma once
#include <cstdint>

#include "audio/player.hpp"

namespace sound {

// By their numbers in the effects' file.
enum class Effect : uint8_t {
    Silence = 0,             // when the game starts and returns to the title
    BombExplodes = 1,
    BombThrown = 2,
    BombKicked = 3,
    BombLands = 4,
    PlayerKnockedDown = 6,
    BombPlaced = 7,
    BombLifted = 7,
    PlayersPush = 8,         // arena 2: a player pushes others
    HeadBeam = 9,            // the final boss's fallen head flashes
    ExitUnlocked = 10,       // the last enemy that counts is gone and the panels are done
    ItemPicked = 11,
    SwitchPressed = 11,      // in worlds 2 and 4
    CueRecordStart = 11,
    ExtraLife = 12,
    ExtraStagesOpened = 12,  // the title's secret code worked
    PauseToggled = 12,
    HurryUp = 13,
    BossBlast = 14,
    BossHurt = 15,
    MenuMove = 16,
    MenuConfirm = 17,
    CueCountdown = 18,       // every frame of a countdown
    SpringLaunch = 19,
    SkullPicked = 20,
    FallsIntoHole = 21,
    BossBombLaunch = 24,     // the 2-8 boss throws a bomb
    BlastCrackle = 25,       // a spark of a boss's blast
    PasswordRejected = 26,
    PasswordChecked = 27,
    CuePasswordIdle = 28,    // the password screen, every 128 frames
    PipeEntered = 29,
    CueEndingPicture = 29,   // the last picture of the story is over
    ItemLands = 30,
    BonusPicked = 32,        // (and a kick)
    SunSwing = 35,           // the sun's hands start to strike
    RobotStep = 37,          // a foot of the 4-8 robot lands
    HazardHit = 39,          // a player flies into a deadly cell
    LiftArrives = 40,
    Stage5Note = 41,         // a flame crosses a note cell
    FuseLit = 41,            // world 2: the fuse cells burn
    JumpPadLaunch = 44,
    CueAccepted = 46,
    CueCountdownEnd = 47,
    ExitOpened = 48,
    SunFlare = 48,           // the sun's flare bursts
    BlockFalls = 49,         // into the closing arena
};

// The tunes that are loaded together, in the order of sound/music.csv.
enum class Music : uint8_t {
    None, Title, Menus, World1, World2, World3, World4, Intro, World5, Battle1, Battle2, Battle3, MiniBoss, Boss, Prizes,
};

// Who plays it all from now on; null: nobody.
void use(audio::Player *player);

// These go on the queue.
void play(Effect effect);
void play_tune(int tune);              // of the music that is loaded, from 0
void fade_out_music();
void stop_effects();
// The number an enemy's kind has for the sound of its end: an effect or a tune, by their place in the queue.
void play_code(uint8_t code);

// These are done at once, and the queue is empty after them.
void reset();
// Unless it is there already.
void load_music(Music music);
// Once a frame: the player gets the next thing from the queue.
void send_next();

}  // namespace sound
