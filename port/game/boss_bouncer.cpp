// The 3-8 boss: see boss_bouncer.hpp.
#include "boss_bouncer.hpp"
#include "palette.hpp"

#include "boss.hpp"
#include "boss_blast.hpp"
#include "boss_engine.hpp"
#include "boss_shared.hpp"
#include "scene_random.hpp"
#include "sound.hpp"
#include "wram.hpp"
#include "data.hpp"

namespace {
using namespace boss_shared;

constexpr uint16_t kBouncerFirstPosition[2] = {0x0080, 0xFFC0};   // above the screen
constexpr uint16_t kBouncerHitPoints = 0x0B;
constexpr uint8_t kBouncerChildPriority = 0x60;
// Its picture: the maps (of bytes, each the index of a word of the table) for the plain body, the
// lowered one at the end of the descent, the ones it lets the ring / a seeker out with, the hurt
// one; the animation it plays while it chases.
constexpr data::Ref kBouncerWords = data::Name::BossBouncerWords;
constexpr data::Ref kBouncerPlain = data::Name::BossBouncerPlain, kBouncerLowered = data::Name::BossBouncerLowered, kBouncerRingMouth = data::Name::BossBouncerRingMouth,
                   kBouncerSeekerMouth = data::Name::BossBouncerSeekerMouth, kBouncerHurtFace = data::Name::BossBouncerHurtFace;
constexpr data::Ref kBouncerChaseScene = data::Name::BossBouncerChaseScene;
// The descent: it moves down at 0.5 px/frame while its timer is at $80 or more, lowers its face 7
// frames before the end.
constexpr uint16_t kBouncerDescentFrames = 0x180, kBouncerDescentMoveFrom = 0x80, kBouncerLowerAt = 7;
constexpr uint16_t kBouncerSpeed = 0x0080;     // 0.5 px/frame on each axis
constexpr uint16_t kBouncerBounceFrames = 0xC0, kBouncerHoldFrames = 0x80;
// The arena: it turns back when x is below $30 or from $D1 on, y below $30 or from $C1 on.
constexpr uint16_t kArenaLeft = 0x30, kArenaRight = 0xD1, kArenaTop = 0x30, kArenaBottom = 0xC1;
constexpr uint8_t kFacingLeft = 0x80, kFacingUp = 0x40;
// What it does when a bounce ends: one of these, picked by a random number.
constexpr BossRecord::State kSeeker = Boss::state<&Bouncer::let_out_seeker>, kRing = Boss::state<&Bouncer::let_out_ring>;
constexpr BossRecord::State kStops[8] = {kSeeker, kRing, kRing, kSeeker, kRing, kSeeker, kRing, kSeeker};
// The ring: 8 shots, each with its speed (x, y words) from this table of 8-byte entries.
constexpr data::Ref kRingSpeeds = data::Name::BossBouncerRingSpeeds;
constexpr uint16_t kRingShots = 8, kRingSpeedStride = 8;
// The chase (a seeker sets its timer to $180): it shows its chase animation from $20 on, moves
// while the timer is between $40 and $FF, turning one step towards the player every 16 frames, at
// the speed of its heading (16 headings, x and y words).
constexpr uint16_t kChaseShowFrom = 0x20, kChaseMoveFrom = 0x40, kChaseMoveBelow = 0x100;
// Contact and senses: the body's box, the box thrown bombs hit it in, the flame points (the sun's).
constexpr data::Ref kBouncerBox = data::Name::BossBouncerBox, kBouncerThrownBombBox = data::Name::BossBouncerThrownBombBox, kBouncerSensePoints = data::Name::BossBouncerSensePoints;
constexpr data::Ref kBouncerHurtFlashTable = data::Name::BossBouncerHurtFlashTable, kBouncerHurtFlashRepeat = data::Name::BossBouncerHurtFlashRepeat;
// After a hurt flash the bounce lasts $C0 frames plus what is left of the stop.
constexpr data::Ref kBouncerExplosionArea = data::Name::BossBouncerExplosionArea;
constexpr uint16_t kBouncerBlastFrames = 0x140, kBouncerBlinkBelow = 0x40, kBouncerFadeFrames = 0x140;
constexpr uint16_t kBouncerDeathScore = 400;     // in hundreds, as C:96AF counts
// The setup: its colours, the picture, five palettes and six tile blocks.
constexpr Colours kBouncerSetupColours[] = {{data::Name::BossBouncerSetupColours, 2}};
constexpr Colours kBouncerSceneColours[] = {{data::Name::BossBouncerColours1, 10}, {data::Name::BossBouncerColours2, 11}, {data::Name::BossBouncerColours3, 12},
                                            {data::Name::BossBlastColours, 14}, {data::Name::BossBouncerColours4, 13}};
constexpr TileBlock kBouncerTileUploads[Bouncer::kTileBlocks] = {
    {data::Name::BossBouncerTiles1, 0x7000}, {data::Name::BossBouncerTiles2, 0x7200}, {data::Name::BossBouncerTiles3, 0x7400},
    {data::Name::BossBlastTilesUpper, 0x6C00}, {data::Name::BossBlastTilesLower, 0x6E00}, {data::Name::BossBouncerTiles4, 0x7E00}};
}  // namespace

void Bouncer::show_picture(uint32_t map) const { expand_scene_map(map, kBouncerWords); }

void Bouncer::prepare() const {
    g_state->player.held = 0xFFFF;
    r_->x = kBouncerFirstPosition[0];
    r_->y = kBouncerFirstPosition[1];
    for (const Colours &c : kBouncerSetupColours) core::Palette::set_row(c.row, c.from);
    show_picture(kBouncerPlain);
    anchor_sprites();
    for (const Colours &c : kBouncerSceneColours) core::Palette::set_row(c.row, c.from);
}

boss_shared::TileBlock Bouncer::tile_block(unsigned i) { return kBouncerTileUploads[i]; }

void Bouncer::begin() const {
    spawn_child(state<&BouncerEye::appear>);
    r_->hit_points = kBouncerHitPoints;
    r_->hold_timer = 0;
    r_->bounce_timer = kBouncerDescentFrames;
    enter(state<&Bouncer::descend>);
}

void Bouncer::move_along_vertical_facing(uint16_t speed) const {
    if (r_->facing & kFacingUp) speed = uint16_t(-speed);
    move_vertically(speed);
}

void Bouncer::descend() const {
    if (r_->bounce_timer >= kBouncerDescentMoveFrom) move_vertically(kBouncerSpeed);
    anchor_sprites();
    if (r_->bounce_timer == kBouncerLowerAt) show_picture(kBouncerLowered);
    if (--r_->bounce_timer != 0) return;
    r_->bounce_timer = kBouncerBounceFrames;
    g_state->player.held = 0;
    enter(state<&Bouncer::bounce>);
}

void Bouncer::checks() const {
    anchor_sprites();
    sense_thrown_bombs(kBouncerThrownBombBox);
    sense_flames(kBouncerSensePoints);
    touch_player(kBouncerBox);
}

// At an edge it turns back and makes the step it made once more the other way.
void Bouncer::keep_inside_arena() const {
    if (r_->x < kArenaLeft) {
        r_->facing &= uint8_t(~kFacingLeft);
        move_along_facing(kBouncerSpeed);
    } else if (r_->x >= kArenaRight) {
        r_->facing |= kFacingLeft;
        move_along_facing(kBouncerSpeed);
    }
    if (r_->y < kArenaTop) {
        r_->facing &= uint8_t(~kFacingUp);
        move_along_vertical_facing(kBouncerSpeed);
    } else if (r_->y >= kArenaBottom) {
        r_->facing |= kFacingUp;
        move_along_vertical_facing(kBouncerSpeed);
    }
}

void Bouncer::bounce() const {
    show_picture(kBouncerPlain);
    move_along_facing(kBouncerSpeed);
    move_along_vertical_facing(kBouncerSpeed);
    checks();
    keep_inside_arena();
    if (r_->chase_timer) return start_chase();
    if (r_->hit) return take_hit();
    if (r_->bounce_timer) {
        --r_->bounce_timer;
        return;
    }
    enter(kStops[scene_random::next() >> 1 & 7]);
}

void Bouncer::let_out_seeker() const {
    show_picture(kBouncerSeekerMouth);
    insert_child(state<&BouncerSeeker::appear>, kBouncerChildPriority);
    r_->hold_timer = kBouncerHoldFrames;
    enter(state<&Bouncer::hold>);
    hold();
}

// The stop's timer counts the shots made.
void Bouncer::let_out_ring() const {
    show_picture(kBouncerRingMouth);
    r_->hold_timer = 0;
    do {
        BossRecord &shot = insert_child(state<&BouncerShot::appear>, kBouncerChildPriority);
        uint32_t speed = kRingSpeeds + uint16_t((r_->hold_timer & (kRingShots - 1)) * kRingSpeedStride);
        shot.speed_x = wram::rom16(speed);
        shot.speed_y = wram::rom16(speed + 2);
        ++r_->hold_timer;
    } while (r_->hold_timer < kRingShots);
    r_->hold_timer = kBouncerHoldFrames;
    enter(state<&Bouncer::hold>);
    hold();
}

void Bouncer::hold() const {
    checks();
    if (r_->chase_timer) return start_chase();
    if (r_->hit) return take_hit();
    if (--r_->hold_timer != 0) return;
    r_->bounce_timer = kBouncerBounceFrames;
    enter(state<&Bouncer::bounce>);
}

void Bouncer::start_chase() const {
    r_->turn_timer = 1;
    r_->scene_step = 0;
    r_->scene_delay = 0;
    enter(state<&Bouncer::chase>);
}

void Bouncer::head_for_player() const { turn_towards(direction_to_player()); }

void Bouncer::chase() const {
    if (r_->chase_timer >= kChaseShowFrom) animate_scene(kBouncerChaseScene, kBouncerWords);
    checks();
    if (r_->chase_timer < kChaseMoveBelow) {
        if (r_->chase_timer == kChaseShowFrom) show_picture(kBouncerPlain);
        if (r_->chase_timer >= kChaseMoveFrom) {
            if (--r_->turn_timer == 0) {
                r_->turn_timer = kChaseTurnFrames;
                head_for_player();
            }
            uint32_t speed = kHeadingSpeeds + uint16_t((r_->heading & 0xF) * 4);
            move_horizontally(wram::rom16(speed));
            move_vertically(wram::rom16(speed + 2));
        }
    }
    if (r_->hit) return take_hit();
    if (--r_->chase_timer != 0) return;
    r_->bounce_timer = kBouncerBounceFrames;
    enter(state<&Bouncer::bounce>);
}

void Bouncer::take_hit() const {
    save_state();
    if (r_->interrupted != state<&Bouncer::chase>) show_picture(kBouncerHurtFace);
    enter(state<&Bouncer::hurt>);
}

void Bouncer::hurt() const {
    if (r_->interrupted == state<&Bouncer::chase>) animate_scene(kBouncerChaseScene, kBouncerWords);
    anchor_sprites();
    hurt_tick({kBouncerHurtFlashTable, kBouncerHurtFlashRepeat});
    touch_player(kBouncerBox);
    keep_alive_while_player_dies();
    if (!r_->hit_points) {
        begin_dying(kBouncerExplosionArea, kBouncerBlastFrames);
        enter(state<&Bouncer::dying>);
        return;
    }
    if (r_->hurt_timer) return;
    if (r_->chase_timer) return start_chase();
    r_->bounce_timer = uint16_t(kBouncerBounceFrames + r_->hold_timer);
    enter(state<&Bouncer::bounce>);
}

void Bouncer::dying() const {
    dying_blink(kBouncerBlinkBelow);
    anchor_sprites();
    if (--r_->countdown != 0) return;
    add_score(kBouncerDeathScore);
    spawn_child(state<&DeathFlash::appear>).look = &kBouncerFlashLook;
    BossEngine::clear_picture();
    sound::fade_out_music();
    r_->countdown = kBouncerFadeFrames;
    enter(state<&Bouncer::fading>);
}

void Bouncer::fading() const {
    if (--r_->countdown != 0) return;
    end_stage();
}

