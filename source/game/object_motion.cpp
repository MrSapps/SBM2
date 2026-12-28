// What every object does in a frame: moving, wrapping round the stage, blinking, animating (objects.hpp).
#include "objects.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "state.hpp"
#include "data.hpp"
#include "shared_constants.hpp"

namespace {

// Object fields.

// Object::State
constexpr uint16_t kLive = 0x8000, kOffScreen = 0x2000, kOnScreen = 0x1000;
// Object::Flags
constexpr uint16_t kFlashing = 0x0020, kKept = 0x0400, kOnMap = 0x0800;
// kPictureFlags
constexpr uint16_t kNewPicture = 0x0001, kWalks = 0x1000, kTurned = 0x2000, kStands = 0x4000;
// kBlockedAxes
constexpr uint16_t kAcrossBlocked = 0x0100, kDownBlocked = 0x0200;

constexpr uint16_t kAway = 0x8000;                    // `mode` of a player: it rides or flies
constexpr uint16_t kWhitePalette = 7;
constexpr uint8_t kFlashesForever = 0xFF;
constexpr uint16_t kTurningStage = 2;                 // CurrentStage: the players turn by kBlockedAxes
constexpr uint16_t kItemKind = 0x0040;                // Object::Kind: not an enemy that walks
constexpr uint16_t kFirstWalkingAnimation = 8, kLastWalkingAnimation = 0x0F;

// How far the stage scrolled this frame, and which way.

// A step of an animation script: the command in the top four bits of a word.
enum class Step : uint16_t { Skip = 0, Wait = 1, Jump = 4, Picture = 6 };
constexpr uint16_t kStepValue = 0x0FFF;

uint32_t fixed(uint16_t whole, uint16_t fraction) { return uint32_t(whole) << 16 | fraction; }
void set_fixed(uint16_t &whole, uint16_t &fraction, uint32_t v) {
    whole = uint16_t(v >> 16);
    fraction = uint16_t(v);
}

bool on_screen(uint16_t x, uint16_t y) {
    const bool x_shows = x < 0x110 || (x >= 0x1E8 && x < 0x200);
    const bool y_shows = y < 0xF0 || (y >= 0x1F8 && y < 0x200);
    return x_shows && y_shows;
}

}  // namespace

void Object::move() const {
    auto step = [](uint16_t &whole, uint16_t &fraction, uint32_t speed, bool back) {
        const uint32_t at = fixed(whole, fraction);
        if (speed) set_fixed(whole, fraction, back ? at - speed : at + speed);
    };
    step(r_->x, r_->x_fraction, fixed(r_->x_speed, r_->x_speed_fraction), r_->state & RunsLeft);
    step(r_->y, r_->y_fraction, fixed(r_->y_speed, r_->y_speed_fraction), r_->state & RunsUp);
}

void Object::drift() const {
    if (!(r_->flags & kOnMap)) return;
    const uint16_t scrolled = g_state->scroll.moved;
    const uint32_t x = fixed(r_->x, r_->x_fraction), dx = fixed(g_state->scroll.step_x, g_state->scroll.step_x_fraction);
    if (scrolled & heading::Right) set_fixed(r_->x, r_->x_fraction, x - dx);
    else if (scrolled & heading::Left) set_fixed(r_->x, r_->x_fraction, x + dx);
    const uint32_t y = fixed(r_->y, r_->y_fraction), dy = fixed(g_state->scroll.step_y, g_state->scroll.step_y_fraction);
    if (scrolled & heading::Down) set_fixed(r_->y, r_->y_fraction, y - dy);
    else if (scrolled & heading::Up) set_fixed(r_->y, r_->y_fraction, y + dy);
}

void Object::flash() const {
    if (!(r_->flags & kFlashing)) return;
    const uint8_t left = r_->flash_time;
    if (left != kFlashesForever) {
        if (left == 1) {
            r_->palette = r_->own_palette;
            r_->flags &= uint16_t(~kFlashing);
            return;
        }
        r_->flash_time = uint8_t(left - 1);
    }
    if (g_state->frame.shown & 1) return;
    r_->palette = r_->palette == kWhitePalette ? r_->own_palette : kWhitePalette;
}

void Object::wrap() const { wrap(g_state->stage.x_mask, g_state->stage.y_mask); }
void Object::wrap_on_screen() const { wrap(0xFF, 0xFF); }

void Object::wrap(uint16_t x_mask, uint16_t y_mask) const {
    if (!(r_->state & kLive)) return;
    r_->x &= x_mask;
    r_->y &= y_mask;
    const bool shows = on_screen(r_->x, r_->y), showed = r_->state & kOnScreen;
    if (shows == showed) return;
    if (shows) r_->state = uint16_t((r_->state | kOnScreen) & ~kOffScreen);
    else if (r_->flags & kKept) r_->state = uint16_t((r_->state | kOffScreen) & ~kOnScreen);
    else clear();
}

uint16_t Object::heading() const {
    uint16_t to = 0;
    if (fixed(r_->x_speed, r_->x_speed_fraction)) to |= r_->state & RunsLeft ? heading::Left : heading::Right;
    if (fixed(r_->y_speed, r_->y_speed_fraction)) to |= r_->state & RunsUp ? heading::Up : heading::Down;
    if (!to) to = r_->pad & heading::Any;
    g_state->enemies.last_heading = to;
    return to;
}

void Object::update_cell() const {
    const uint16_t gfx = stage::Map::gfx_index_at(r_->x, r_->y);
    r_->place = gfx;
    g_state->objects.last_cell_tested = gfx;      // (left there for the enemies: see start_animation)
    update_tile();
}

// The state's sign bit of one axis follows the direction held.
void Object::head(uint16_t direction, uint16_t forth, uint16_t back, uint16_t runs_back) const {
    if (direction & forth) r_->state &= uint16_t(~runs_back);
    else if (direction & back) r_->state |= runs_back;
}

void Object::track_direction() const {
    if (!(r_->state & kLive)) return;
    const uint16_t held = r_->pad & heading::Any;
    uint16_t flags = r_->picture_flags & uint16_t(~(kWalks | kTurned));
    if (held) flags = uint16_t((flags | kWalks) & ~kStands);
    if (r_->shown_direction != held) {
        r_->shown_direction = held;
        flags |= kTurned;
    }
    r_->picture_flags = flags;

    // (The original means to test the status' lock here, but reads these flags again.)
    if (flags & kNewPicture) return;
    const bool battle = g_state->mode.flags & game_mode::Battle;
    if (!battle && (r_->mode & kAway)) return;
    const uint16_t blocked = g_state->stage.number == kTurningStage ? r_->blocked_axes : 0;
    if (!(blocked & kAcrossBlocked)) head(held, heading::Right, heading::Left, RunsLeft);
    if (!(blocked & kDownBlocked)) head(held, heading::Down, heading::Up, RunsUp);
}

void Object::choose_animation() const {
    if (!(r_->state & kLive)) return;
    const uint16_t flags = r_->picture_flags;
    if (flags & kWalks) {
        if ((flags & kTurned) || r_->timer == kAnimationOver) start_animation();
    } else if (flags & kStands) {
        r_->picture_flags = flags & uint16_t(~kTurned);
    } else {
        r_->picture_flags = flags | kTurned | kStands;
        start_animation();
        r_->shown_direction = 0;
    }
}

// Runs steps up to the next wait.
void Object::run_script() const {
    data::Reader script(r_->script);
    for (;;) {
        const uint16_t step = script.word();
        switch (Step(step >> 12)) {
        case Step::Wait:
            r_->timer = step & kStepValue;
            r_->script = script.at();
            return;
        case Step::Picture: {
            const uint32_t here = script.at();
            r_->picture = data::beside(here, script.word());
            break;
        }
        case Step::Jump:                              // (its other uses, and the other commands, are in no script)
            script = data::Reader(script.place());
            break;
        case Step::Skip:
            break;
        default:
            return;
        }
    }
}

void Object::animate() const {
    if (!(r_->state & kLive)) return;
    uint16_t &timer = r_->timer;
    if (timer == kAnimationOver || (timer != 0 && --timer != 0)) return;
    r_->picture_flags |= kNewPicture;
    run_script();
}

void Object::restart_own_animation() const {
    uint16_t &flags = r_->animation_flags;
    if (flags & AnimationRuns) return;
    const uint32_t list = r_->animations[r_->animation];
    r_->script = data::beside(list, data::word(list + r_->animation_number));
    r_->timer = 0;
    flags |= AnimationRuns;
}

void Object::animate_own() const {
    uint16_t &timer = r_->timer;
    if (timer == kAnimationOver) {
        const uint16_t n = r_->animation_number;
        const bool walking = n >= kFirstWalkingAnimation && n <= kLastWalkingAnimation;
        if (!(r_->kind & kItemKind) && walking) r_->animation_flags &= uint16_t(~AnimationRuns);
        return;
    }
    if (timer == 0 || --timer == 0) run_script();
}
