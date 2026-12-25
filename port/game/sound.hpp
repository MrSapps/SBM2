// Sound: the command queue the game feeds and the upload of the sound program to the SPC700
// (docs/restructure-plan.md, module `sound`).
//
// The sound chip is a separate computer behind four ports ($2140-$2143). The game talks to it in
// two ways:
//  * play commands: a 4-byte command is put on a ring in WRAM (`Queue`); once per frame the pump
//    hands the oldest one to the chip when the chip has taken the previous one (it echoes the
//    last command back with bit 7 flipped);
//  * the program upload: at boot, and whenever a stage's music pack changes, the chip is
//    restarted and loaded with blocks of code and data through a counter handshake (`Upload`).
// Replaces C3:A4B5 (push), A436 (pump), A303 (boot upload), A385 (music pack), and their helpers
// A516, A533, A550, A575, A5AE, A5CE, A647.
#pragma once
#include <cstdint>

#include "wram.hpp"

namespace sound {

// Port 0 commands: the sound effects (the game's own numbering; docs/mechanics.md).
enum class Effect : uint8_t {
    Silence = 0x41,        // power-on and the return to the title (C0:0D34)
    BombExplodes = 0x42,
    BombThrown = 0x43,
    BombKicked = 0x44,
    BombLands = 0x45,
    PlayerKnockedDown = 0x47,
    ItemLands = 0x5F,
    HazardHit = 0x68,      // a player flies into a deadly cell
    ItemPicked = 0x4C,
    SwitchPressed = 0x4C,  // a switch of world 2 or 4 went down
    SpringLaunch = 0x54,
    PipeEntered = 0x5E,
    PlayersPush = 0x49,    // arena 2: a player pushes others
    FallsIntoHole = 0x56,
    StageCleared = 0x02,   // (a tune) the player is in the exit
    SkullPicked = 0x55,
    BonusPicked = 0x61,    // (and a kick)
    BombPlaced = 0x48,
    BombLifted = 0x48,   // the same chime as placing
    Stage5Note = 0x6A,
    FuseLit = 0x6A,        // world 2: the fuse cells burn
    ExtraLife = 0x4D,      // the player caught an extra life
    PauseToggled = 0x4D,
    LiftArrives = 0x69,    // a lift-off ($DE) has reached its cell
    ExitUnlocked = 0x4B,   // the last enemy that counts is gone and the panels are done: the exit opens
    BlockFalls = 0x72,     // a block falls into the closing arena
    ExitOpened = 0x71,     // ... its count ran out (not worlds 1 and 3)
    JumpPadLaunch = 0x6D,  // a jump pad throws the player   // the chime of a flame crossing a note cell in stage 5
    // The scenes' sounds (CC:8193-81DB add $40 to their id; where each is played is noted).
    MenuMove = 0x51,         // the cursor stepped
    MenuConfirm = 0x52,      // an item was chosen
    PasswordRejected = 0x5B, // the password screen found the code invalid
    PasswordChecked = 0x5C,  // after the password screen scored the code
    CueRecordStart = 0x4C,   // played with the animation that starts at CC:7D0B
    CuePasswordIdle = 0x5D,  // the password screen, every 128 frames
    CueAccepted = 0x6F,      // a record is queued with its countdown (CC:5xxx)
    CueCountdownEnd = 0x70,  // that countdown ran out
    CueCountdown = 0x53,     // and every frame of it
    CueEndingPicture = 0x5E, // the ending: the last story picture is done, the wheel scene starts (CC:815D with $1E)
    BossBlast = 0x4F,    // a boss's death blast (CC:815D with 15)
    BossHurt = 0x50,     // a boss is hit (CC:815D with 16)
    SunFlare = 0x71,     // the sun's flare bursts (CC:815D with $31)
    BlastCrackle = 0x5A, // a spark of a boss's death blast (CC:815D with $1A), every 16 frames
    BossBombLaunch = 0x59,   // the 2-8 boss throws a bomb (CC:815D with $19)
    SunSwing = 0x64,     // the sun's hands start to strike (CC:815D with $24)
    RobotStep = 0x66,    // a foot of the 4-8 robot lands (CC:815D with $26)
    HeadBeam = 0x4A,     // the 5-8 boss's fallen head flashes (CC:815D with $0A)
};

// What a queue entry says. A command is either an effect on port 0, or (port 0 = 0) a command on
// port 1 with two argument bytes on ports 2 and 3 (volume, fade).
struct Command {
    uint8_t port0 = 0, port1 = 0, port2 = 0, port3 = 0;
    static Command effect(Effect e) { return Command{uint8_t(e), 0, 0, 0}; }
    static Command volume() { return Command{0, 0x18, 0x7E, 0}; }
    static Command fade() { return Command{0, 0x12, 0, 0}; }
};

// The four ports of the sound chip, as the main CPU sees them.
enum class Port : uint8_t { Command = 0, Data = 1, ArgLow = 2, ArgHigh = 3 };

// The command ring in WRAM ($0900, 16 entries of 4 bytes) and its bookkeeping.
class Queue {
public:
    // Puts a command on the ring. A command equal to the last one of its kind goes out with bit 7
    // flipped (the chip tells a repeat from "nothing new" by the change); `c` is updated to what
    // was queued. Returns false when the ring is full and the command is dropped.
    static bool push(Command &c);
    // Once per frame: sends the oldest queued command if the chip has echoed the previous one.
    static void pump();
    // Ring positions (byte indices, multiples of 4): where the next command goes / is read from.
    static uint16_t tail();
    static uint16_t head();
};

// Queue one effect (what the game calls to make a sound).
void play(Effect e);

// C3:A303  Boots the sound chip with the program list at C3:A24F. Leaves the queue empty.
void upload_boot();
// C3:A385  Loads the music pack at `pack` (a list of 24-bit pointers to code blocks) unless it is
// the pack already loaded. Returns false when it was already loaded.
bool upload_music_pack(uint32_t pack);

// CC:815D  The scenes' sound calls (CC:814E-CC:81DB): fill the command bytes [$40..$43] and push,
// leaving the registers the asm routines leave (the callers read none that matter, the shadow
// check compares them).
void send_effect(Effect e);
void send_raw(uint8_t command);   // CC:814E
void push_scratch_command();      // C3:A4B5 on the command bytes in [$40..$43] (the registers a caller may read)
void send_volume();               // CC:816F  (0, $18, $7E, 0)
void send_fade();                 // CC:8182  (0, $12, 0, 0)

}  // namespace sound

// Hook adapters (hook table entries; they keep the original registers where a caller reads them).
extern "C" {
void Sound_QueuePush(void);     // C3:A4B5, command in [$40..$43]
void Sound_QueuePump(void);     // C3:A436, called by the NMI body
void Sound_UploadBoot(void);    // C3:A303
void Sound_UploadPack(void);    // C3:A385, pack pointer in [$70..$72]
void Sound_Cmd(void);           // CC:815D, A = effect
void Sound_CmdRaw(void);        // CC:814E, A = command
void Sound_CmdVolume(void);     // CC:816F
void Sound_CmdFade(void);       // CC:8182
void Sound_MenuMove(void);      // CC:819C and the other CC:8193-81DB one-effect entries
void Sound_MenuConfirm(void);
void Sound_PasswordRejected(void);
void Sound_PasswordChecked(void);
void Sound_CueRecordStart(void);
void Sound_CuePasswordIdle(void);
void Sound_CueAccepted(void);
void Sound_CueCountdownEnd(void);
void Sound_CueCountdown(void);
}
