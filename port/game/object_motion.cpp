// What every object does in a frame: moving, wrapping round the stage, blinking, animating (objects.hpp).
#include "dead_scratch.h"
#include "objects.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "wram.hpp"

namespace {

namespace addr = wram::addr;

// Object fields.
constexpr uint16_t kMode = 0x02;                      // bit 15: something else moves the player
constexpr uint16_t kPalette = 0x06, kOwnPalette = 0x2A;
constexpr uint16_t kPictureFlags = 0x0E;
constexpr uint16_t kDirection = 0x6C;                 // the direction it is animated for
constexpr uint16_t kHeld = 0x6E;                      // the direction held
constexpr uint16_t kScript = 0x70;                    // 24-bit pointer to the animation's next step
constexpr uint16_t kPicture = 0x79;                   // 24-bit pointer to the picture's pieces
constexpr uint16_t kAnimationLists = 0x90;            // 24-bit pointers, by Anim
constexpr uint16_t kGfxCell = 0xAA;
constexpr uint16_t kFlashFrames = 0xB9;
constexpr uint16_t kBlockedAxes = 0xCA;               // the unused stage 1-3: an axis the player may not turn on

// Object::State
constexpr uint16_t kLive = 0x8000, kOffScreen = 0x2000, kOnScreen = 0x1000;
// Object::Flags
constexpr uint16_t kFlashing = 0x0020, kKept = 0x0400, kOnMap = 0x0800;
// kPictureFlags
constexpr uint16_t kNewPicture = 0x0001, kWalks = 0x1000, kTurned = 0x2000, kStands = 0x4000;
// kBlockedAxes
constexpr uint16_t kAcrossBlocked = 0x0100, kDownBlocked = 0x0200;

constexpr uint16_t kWhitePalette = 7;
constexpr uint8_t kFlashesForever = 0xFF;
constexpr uint16_t kAnimationOver = 0x0FFF;           // Object::Timer
constexpr uint16_t kTurningStage = 2;                 // CurrentStage: the players turn by kBlockedAxes
constexpr uint16_t kItemKind = 0x0040;                // Object::Kind: not an enemy that walks
constexpr uint16_t kFirstWalkingAnimation = 8, kLastWalkingAnimation = 0x0F;

// How far the stage scrolled this frame, and which way.
constexpr uint32_t kScrollDirection = 0x7E5D2A;
constexpr uint32_t kScrollX = 0x7E5D26, kScrollXFraction = 0x7E5D28;
constexpr uint32_t kScrollY = 0x7E5D22, kScrollYFraction = 0x7E5D24;
constexpr uint32_t kXMask = 0x7E5D3E, kYMask = 0x7E5D3C;
constexpr uint32_t kHeading = 0x7E5BFC;               // the heading asked for last

// A step of an animation script: the command in the top four bits of a word.
enum class Step : uint16_t { Skip = 0, Wait = 1, Jump = 4, Picture = 6 };
constexpr uint16_t kStepValue = 0x0FFF;

uint32_t fixed(const Object &o, uint16_t whole, uint16_t fraction) {
    return uint32_t(o.u16(whole)) << 16 | o.u16(fraction);
}
uint32_t fixed(uint32_t whole, uint32_t fraction) { return uint32_t(wram::u16(whole)) << 16 | wram::u16(fraction); }
void set_fixed(const Object &o, uint16_t whole, uint16_t fraction, uint32_t v) {
    o.u16(whole) = uint16_t(v >> 16);
    o.u16(fraction) = uint16_t(v);
}

void set_pointer(const Object &o, uint16_t field, uint32_t to) {
    o.u16(field) = uint16_t(to);
    o.u8(field + 2) = uint8_t(to >> 16);
}

bool on_screen(uint16_t x, uint16_t y) {
    const bool x_shows = x < 0x110 || (x >= 0x1E8 && x < 0x200);
    const bool y_shows = y < 0xF0 || (y >= 0x1F8 && y < 0x200);
    return x_shows && y_shows;
}

}  // namespace

void Object::move() const {
    auto step = [this](uint16_t whole, uint16_t fraction, uint32_t speed, bool back) {
        const uint32_t at = fixed(*this, whole, fraction);
        if (speed) set_fixed(*this, whole, fraction, back ? at - speed : at + speed);
    };
    step(X, XFrac, fixed(*this, XSpeed, XSpeedFrac), u16(State) & RunsLeft);
    step(Y, YFrac, fixed(*this, YSpeed, YSpeedFrac), u16(State) & RunsUp);
}

void Object::drift() const {
    if (!(u16(Flags) & kOnMap)) return;
    const uint16_t scrolled = wram::u16(kScrollDirection);
    const uint32_t x = fixed(*this, X, XFrac), dx = fixed(kScrollX, kScrollXFraction);
    if (scrolled & heading::Right) set_fixed(*this, X, XFrac, x - dx);
    else if (scrolled & heading::Left) set_fixed(*this, X, XFrac, x + dx);
    const uint32_t y = fixed(*this, Y, YFrac), dy = fixed(kScrollY, kScrollYFraction);
    if (scrolled & heading::Down) set_fixed(*this, Y, YFrac, y - dy);
    else if (scrolled & heading::Up) set_fixed(*this, Y, YFrac, y + dy);
}

void Object::flash() const {
    if (!(u16(Flags) & kFlashing)) return;
    const uint8_t left = u8(kFlashFrames);
    if (left != kFlashesForever) {
        if (left == 1) {
            u16(kPalette) = u16(kOwnPalette);
            u16(Flags) &= uint16_t(~kFlashing);
            return;
        }
        u8(kFlashFrames) = uint8_t(left - 1);
    }
    if (wram::u16(addr::NmiFrames) & 1) return;
    u16(kPalette) = u16(kPalette) == kWhitePalette ? uint16_t(u16(kOwnPalette)) : kWhitePalette;
}

void Object::wrap() const { wrap(wram::u16(kXMask), wram::u16(kYMask)); }
void Object::wrap_on_screen() const { wrap(0xFF, 0xFF); }

void Object::wrap(uint16_t x_mask, uint16_t y_mask) const {
    if (!(u16(State) & kLive)) return;
    u16(X) &= x_mask;
    u16(Y) &= y_mask;
    const bool shows = on_screen(u16(X), u16(Y)), showed = u16(State) & kOnScreen;
    if (shows == showed) return;
    if (shows) u16(State) = uint16_t((u16(State) | kOnScreen) & ~kOffScreen);
    else if (u16(Flags) & kKept) u16(State) = uint16_t((u16(State) | kOffScreen) & ~kOnScreen);
    else clear();
}

uint16_t Object::heading() const {
    uint16_t to = 0;
    if (fixed(*this, XSpeed, XSpeedFrac)) to |= u16(State) & RunsLeft ? heading::Left : heading::Right;
    if (fixed(*this, YSpeed, YSpeedFrac)) to |= u16(State) & RunsUp ? heading::Up : heading::Down;
    if (!to) to = u16(kHeld) & heading::Any;
    wram::u16(kHeading) = to;
    return to;
}

void Object::update_cell() const {
    const uint16_t gfx = stage::Map::gfx_index_at(u16(X), u16(Y));
    u16(kGfxCell) = gfx;
    wram::u16(addr::LastCellTested) = gfx;      // (left there for the enemies: see start_animation)
    update_tile();
}

// The state's sign bit of one axis follows the direction held.
void Object::head(uint16_t direction, uint16_t forth, uint16_t back, uint16_t runs_back) const {
    if (direction & forth) u16(State) &= uint16_t(~runs_back);
    else if (direction & back) u16(State) |= runs_back;
}

void Object::track_direction() const {
    if (!(u16(State) & kLive)) return;
    const uint16_t held = u16(kHeld) & heading::Any;
    uint16_t flags = u16(kPictureFlags) & uint16_t(~(kWalks | kTurned));
    if (held) flags = uint16_t((flags | kWalks) & ~kStands);
    if (u16(kDirection) != held) {
        u16(kDirection) = held;
        flags |= kTurned;
    }
    u16(kPictureFlags) = flags;

    // (The original means to test the status' lock here, but reads these flags again.)
    if (flags & kNewPicture) return;
    const bool battle = wram::u16(addr::GameModeFlags) & game_mode::Battle;
    if (!battle && (u16(kMode) & 0x8000)) return;
    const uint16_t blocked = wram::u16(addr::CurrentStage) == kTurningStage ? u16(kBlockedAxes) : 0;
    if (!(blocked & kAcrossBlocked)) head(held, heading::Right, heading::Left, RunsLeft);
    if (!(blocked & kDownBlocked)) head(held, heading::Down, heading::Up, RunsUp);
}

void Object::choose_animation() const {
    if (!(u16(State) & kLive)) return;
    const uint16_t flags = u16(kPictureFlags);
    if (flags & kWalks) {
        if ((flags & kTurned) || u16(Timer) == kAnimationOver) start_animation();
    } else if (flags & kStands) {
        u16(kPictureFlags) = flags & uint16_t(~kTurned);
    } else {
        u16(kPictureFlags) = flags | kTurned | kStands;
        start_animation();
        u16(kDirection) = 0;
    }
}

// Runs steps up to the next wait.
void Object::run_script() const {
    uint32_t at = wram::ptr24(base() + kScript);
    auto next = [&at](uint16_t bytes) { at = (at & 0xFF0000) | uint16_t(at + bytes); };
    for (;;) {
        const uint16_t step = wram::rom16(at);
        switch (Step(step >> 12)) {
        case Step::Wait:
            u16(Timer) = step & kStepValue;
            next(2);
            set_pointer(*this, kScript, at);
            return;
        case Step::Picture:
            set_pointer(*this, kPicture, (at & 0xFF0000) | wram::rom16(at + 2));
            next(4);
            break;
        case Step::Jump:                              // (its other uses, and the other commands, are in no script)
            at = wram::rom24(at + 2);
            break;
        case Step::Skip:
            next(2);
            break;
        default:
            return;
        }
    }
}

void Object::animate() const {
    if (!(u16(State) & kLive)) return;
    auto timer = u16(Timer);
    if (timer == kAnimationOver || (timer != 0 && --timer != 0)) return;
    u16(kPictureFlags) |= kNewPicture;
    run_script();
}

void Object::restart_own_animation() const {
    auto flags = u16(AnimFlags);
    if (flags & 0x8000) return;
    const uint32_t list = wram::ptr24(base() + uint16_t(kAnimationLists + 3 * u16(Anim)));
    set_pointer(*this, kScript, (list & 0xFF0000) | wram::rom16(list + u16(AnimNumber)));
    u16(Timer) = 0;
    flags |= 0x8000;
}

void Object::animate_own() const {
    auto timer = u16(Timer);
    if (timer == kAnimationOver) {
        const uint16_t n = u16(AnimNumber);
        const bool walking = n >= kFirstWalkingAnimation && n <= kLastWalkingAnimation;
        if (!(u16(Kind) & kItemKind) && walking) u16(AnimFlags) &= uint16_t(~0x8000);
        return;
    }
    if (timer == 0 || --timer == 0) run_script();
}

// ---- hook adapters: the object is in [$6A]; the callers read none of the registers ----

namespace {
Object current() { return Object(wram::u16(0x6A)); }
void leave(int owner) {
    dead_scratch_poison(owner);
    SetM8(0);
    Ret_RTL();
}
void leave() { SetM8(0); Ret_RTL(); }
}  // namespace

extern "C" void Object_Move(void) { current().move(); leave(); }                      // C0:A380
extern "C" void Object_Drift(void) { current().drift(); leave(); }                    // C1:5643
extern "C" void Object_Flash(void) { current().flash(); leave(); }                    // C0:A570
extern "C" void Object_Wrap(void) { current().wrap(); leave(); }                      // C0:A146
extern "C" void Object_WrapOnScreen(void) { current().wrap_on_screen(); leave(); }    // C1:3F90
extern "C" void Object_Heading(void) { current().heading(); leave(DEAD_HEADING); }    // C0:A8D3
extern "C" void Object_UpdateCell(void) { current().update_cell(); leave(DEAD_OBJECT_CELL); }              // C0:A4F7
extern "C" void Object_TrackDirection(void) { current().track_direction(); leave(DEAD_ANIMATION); }        // C0:22E2
extern "C" void Object_ChooseAnimation(void) { current().choose_animation(); leave(DEAD_ANIMATION); }      // C0:224A
extern "C" void Object_Animate(void) { current().animate(); leave(DEAD_ANIMATION); }                       // C0:A120
extern "C" void Object_RestartOwnAnimation(void) { current().restart_own_animation(); leave(DEAD_ANIMATION); }   // C1:4E82
extern "C" void Object_AnimateOwn(void) { current().animate_own(); leave(DEAD_ANIMATION); }                // C1:53D4
