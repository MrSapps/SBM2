// The 3-8 boss: see boss_bouncer.hpp.
#include "boss_bouncer.hpp"

#include "boss.hpp"
#include "boss_blast.hpp"
#include "boss_engine.hpp"
#include "boss_shared.hpp"
#include "scene_random.hpp"
#include "sound.hpp"
#include "wram.hpp"

extern "C" {
#include "hook.h"
}

namespace {
using namespace boss_shared;

constexpr uint16_t kBouncerState[] = {0xB4E9, 0xB549, 0xB6A4, 0xB6EF, 0xB76D, 0xB7E9, 0xB940, 0xBA1C, 0xBA83};
constexpr uint16_t kBouncerFirstPosition[2] = {0x0080, 0xFFC0};   // above the screen
constexpr uint16_t kBouncerHitPoints = 0x0B;
constexpr uint16_t kBouncerEyeFirst = 0xBCB6, kBouncerSeekerFirst = 0xBB15, kBouncerShotFirst = 0xBC29;
constexpr uint8_t kBouncerChildPriority = 0x60;
// Its picture: the maps (of bytes, each the index of a word of the table) for the plain body, the
// lowered one at the end of the descent, the ones it lets the ring / a seeker out with, the hurt
// one; the animation it plays while it chases.
constexpr uint32_t kBouncerWords = 0xCAF532;
constexpr uint32_t kBouncerPlain = 0xCAF0B2, kBouncerLowered = 0xCAF4B2, kBouncerRingMouth = 0xCAF132,
                   kBouncerSeekerMouth = 0xCAF1B2, kBouncerHurtFace = 0xCAF232;
constexpr uint16_t kBouncerChaseScene = 0xB8E4;
// The descent: it moves down at 0.5 px/frame while its timer is at $80 or more, lowers its face 7
// frames before the end.
constexpr uint16_t kBouncerDescentFrames = 0x180, kBouncerDescentMoveFrom = 0x80, kBouncerLowerAt = 7;
constexpr uint16_t kBouncerSpeed = 0x0080;     // 0.5 px/frame on each axis
constexpr uint16_t kBouncerBounceFrames = 0xC0, kBouncerHoldFrames = 0x80;
// The arena: it turns back when x is below $30 or from $D1 on, y below $30 or from $C1 on.
constexpr uint16_t kArenaLeft = 0x30, kArenaRight = 0xD1, kArenaTop = 0x30, kArenaBottom = 0xC1;
constexpr uint8_t kFacingLeft = 0x80, kFacingUp = 0x40;
// What it does when a bounce ends: 8 entries of 24-bit state pointers (the seeker or the ring),
// one picked by a random number.
constexpr uint16_t kBouncerStops = 0xB674;
constexpr uint16_t kRandomStopMask = 0x000E;
// The ring: 8 shots, each with its speed (x, y words) from this table of 8-byte entries.
constexpr uint16_t kRingShots = 8, kRingSpeeds = 0xE0EF, kRingSpeedStride = 8;
// The chase (a seeker sets its timer to $180): it shows its chase animation from $20 on, moves
// while the timer is between $40 and $FF, turning one step towards the player every 16 frames, at
// the speed of its heading (16 headings, x and y words).
constexpr uint16_t kChaseShowFrom = 0x20, kChaseMoveFrom = 0x40, kChaseMoveBelow = 0x100;
// Contact and senses: the body's box, the box thrown bombs hit it in, the flame points (the sun's).
constexpr uint16_t kBouncerBox = 0xB66C, kBouncerThrownBombBox = 0x97D0, kBouncerSensePoints = 0xA31E;
constexpr uint16_t kBouncerHurtFlashTable = 0xA801, kBouncerHurtFlashRepeat = 0xA80D;
// After a hurt flash the bounce lasts $C0 frames plus what is left of the stop; the original skips
// that when the saved state is C:B567, a point inside the bounce that is never a state.
constexpr uint16_t kNeverSavedState = 0xB567;
constexpr uint16_t kBouncerExplosionArea = 0xA8DB;
constexpr uint16_t kBouncerBlastFrames = 0x140, kBouncerBlinkBelow = 0x40, kBouncerFadeFrames = 0x140;
constexpr uint16_t kBouncerDeathScore = 400;     // in hundreds, as C:96AF counts
// The setup: its colours, the picture, five palettes and six tile blocks.
constexpr Colours kBouncerSetupColours[] = {{0xC7C41A, 0x2460}};
constexpr Colours kBouncerSceneColours[] = {{0xC9FBE2, 0x2560}, {0xC9FC02, 0x2580}, {0xC9FC22, 0x25A0},
                                            {0xCAE454, 0x25E0}, {0xC1F65C, 0x25C0}};
constexpr TileBlock kBouncerTileUploads[Bouncer::kTileBlocks] = {
    {0xCA99DA, 0x7000}, {0xCA9C54, 0x7200}, {0xCAA056, 0x7400},
    {0xCAD2F3, 0x6C00}, {0xCAD6F5, 0x6E00}, {0xC770A4, 0x7E00}};
constexpr uint32_t kBouncerUploadReturn[Bouncer::kTileBlocks] = {0xCCB442, 0xCCB45A, 0xCCB472, 0xCCB48A, 0xCCB4A2, 0xCCB4BA};
}  // namespace

void Bouncer::enter(Phase p) const { set_state_address(kBouncerState[uint8_t(p)]); }

void Bouncer::show_picture(uint32_t map) const { expand_scene_map(map, kBouncerWords, kSceneBuffer); }

void Bouncer::prepare() const {
    wram::u16(wram::addr::PlayerCutsceneLock) = 0xFFFF;
    x() = kBouncerFirstPosition[0];
    y() = kBouncerFirstPosition[1];
    for (const Colours &c : kBouncerSetupColours) copy_colours(0x7E0000 | c.to, c.from);
    show_picture(kBouncerPlain);
    anchor_sprites();
    for (const Colours &c : kBouncerSceneColours) copy_colours(0x7E0000 | c.to, c.from);
}

uint32_t Bouncer::upload_return(unsigned i) { return kBouncerUploadReturn[i]; }

void Bouncer::queue_tile_block(unsigned i) const {
    wram::u16(0x6D) = uint16_t(kBouncerTileUploads[i].from);
    wram::u8(0x6F) = uint8_t(kBouncerTileUploads[i].from >> 16);
    wram::u16(0x73) = kBouncerTileUploads[i].video;
}

Boss::Child Bouncer::begin() const {
    Child eye = spawn_child(rom(kBouncerEyeFirst));
    hit_points() = kBouncerHitPoints;
    hold_timer() = 0;
    bounce_timer() = kBouncerDescentFrames;
    u16(0x32) = 0;
    enter(Phase::Descend);
    return eye;
}

void Bouncer::move_along_vertical_facing(uint16_t speed) const {
    if (u8(0x0F) & kFacingUp) speed = uint16_t(-speed);
    move_vertically(speed);
}

void Bouncer::descend() const {
    if (bounce_timer() >= kBouncerDescentMoveFrom) move_vertically(kBouncerSpeed);
    anchor_sprites();
    if (bounce_timer() == kBouncerLowerAt) show_picture(kBouncerLowered);
    if (--bounce_timer() != 0) return;
    bounce_timer() = kBouncerBounceFrames;
    wram::u16(wram::addr::PlayerCutsceneLock) = 0;
    enter(Phase::Bounce);
}

void Bouncer::checks() const {
    anchor_sprites();
    sense_thrown_bombs(rom(kBouncerThrownBombBox));
    sense_flames(rom(kBouncerSensePoints));
    touch_player(rom(kBouncerBox));
}

// At an edge it turns back and makes the step it made once more the other way.
void Bouncer::keep_inside_arena() const {
    if (x() < kArenaLeft) {
        u8(0x0F) &= uint8_t(~kFacingLeft);
        move_along_facing(kBouncerSpeed);
    } else if (x() >= kArenaRight) {
        u8(0x0F) |= kFacingLeft;
        move_along_facing(kBouncerSpeed);
    }
    if (y() < kArenaTop) {
        u8(0x0F) &= uint8_t(~kFacingUp);
        move_along_vertical_facing(kBouncerSpeed);
    } else if (y() >= kArenaBottom) {
        u8(0x0F) |= kFacingUp;
        move_along_vertical_facing(kBouncerSpeed);
    }
}

void Bouncer::bounce() const {
    show_picture(kBouncerPlain);
    move_along_facing(kBouncerSpeed);
    move_along_vertical_facing(kBouncerSpeed);
    checks();
    keep_inside_arena();
    if (chase_timer()) return start_chase();
    if (hit()) return take_hit();
    if (bounce_timer()) {
        --bounce_timer();
        return;
    }
    // The stop is picked at random; the pointer is copied as two overlapping words (+0..1, +1..2).
    uint16_t pick = scene_random::next() & kRandomStopMask;
    uint32_t entry = rom(kBouncerStops) + uint16_t(pick + (pick >> 1));
    u16(0) = wram::rom16(entry);
    u16(1) = wram::rom16(entry + 1);
}

void Bouncer::let_out_seeker() const {
    show_picture(kBouncerSeekerMouth);
    insert_child(rom(kBouncerSeekerFirst), kBouncerChildPriority);
    hold_timer() = kBouncerHoldFrames;
    enter(Phase::Hold);
    hold();
}

// The stop's timer counts the shots made.
void Bouncer::let_out_ring() const {
    show_picture(kBouncerRingMouth);
    hold_timer() = 0;
    do {
        Child shot = insert_child(rom(kBouncerShotFirst), kBouncerChildPriority);
        uint32_t speed = rom(kRingSpeeds) + uint16_t((hold_timer() & (kRingShots - 1)) * kRingSpeedStride);
        wram::u16(shot.record + 0x34) = wram::rom16(speed);
        wram::u16(shot.record + 0x36) = wram::rom16(speed + 2);
        ++hold_timer();
    } while (hold_timer() < kRingShots);
    hold_timer() = kBouncerHoldFrames;
    enter(Phase::Hold);
    hold();
}

void Bouncer::hold() const {
    checks();
    if (chase_timer()) return start_chase();
    if (hit()) return take_hit();
    if (--hold_timer() != 0) return;
    bounce_timer() = kBouncerBounceFrames;
    enter(Phase::Bounce);
}

void Bouncer::start_chase() const {
    turn_timer() = 1;
    scene_step() = 0;
    scene_delay() = 0;
    enter(Phase::Chase);
}

void Bouncer::head_for_player() const { turn_towards(direction_to_player()); }

void Bouncer::chase() const {
    if (chase_timer() >= kChaseShowFrom) animate_scene(rom(kBouncerChaseScene), kBouncerWords);
    checks();
    if (chase_timer() < kChaseMoveBelow) {
        if (chase_timer() == kChaseShowFrom) show_picture(kBouncerPlain);
        if (chase_timer() >= kChaseMoveFrom) {
            if (--turn_timer() == 0) {
                turn_timer() = kChaseTurnFrames;
                head_for_player();
            }
            uint32_t speed = rom(kHeadingSpeeds) + uint16_t((u8(0x2F) & 0xF) * 4);
            move_horizontally(wram::rom16(speed));
            move_vertically(wram::rom16(speed + 2));
        }
    }
    if (hit()) return take_hit();
    if (--chase_timer() != 0) return;
    bounce_timer() = kBouncerBounceFrames;
    enter(Phase::Bounce);
}

void Bouncer::take_hit() const {
    save_state();
    if (u16(3) != kBouncerState[uint8_t(Phase::Chase)]) show_picture(kBouncerHurtFace);
    enter(Phase::Hurt);
}

void Bouncer::hurt() const {
    if (u16(3) == kBouncerState[uint8_t(Phase::Chase)]) animate_scene(rom(kBouncerChaseScene), kBouncerWords);
    anchor_sprites();
    hurt_tick({rom(kBouncerHurtFlashTable), rom(kBouncerHurtFlashRepeat)});
    touch_player(rom(kBouncerBox));
    keep_alive_while_player_dies();
    if (!hit_points()) {
        begin_dying(kBouncerExplosionArea, kBouncerBlastFrames);
        enter(Phase::Dying);
        return;
    }
    if (hurt_timer()) return;
    if (chase_timer()) return start_chase();
    if (u16(3) != kNeverSavedState) bounce_timer() = uint16_t(kBouncerBounceFrames + hold_timer());
    enter(Phase::Bounce);
}

void Bouncer::dying() const {
    dying_blink(kBouncerBlinkBelow);
    anchor_sprites();
    if (--countdown() != 0) return;
    add_score(kBouncerDeathScore);
    spawn_child(rom(kBouncerFlashLook.states[uint8_t(DeathFlash::Phase::Appear)]));
    BossEngine::clear_picture();
    sound::send_volume();
    countdown() = kBouncerFadeFrames;
    enter(Phase::Fading);
}

void Bouncer::fading() const {
    if (--countdown() != 0) return;
    end_stage();
}

bool Bouncer::in_phase(Phase p) const { return state_address() == kBouncerState[uint8_t(p)]; }
