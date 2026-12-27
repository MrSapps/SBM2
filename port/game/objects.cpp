#include "objects.hpp"

#include "wram.hpp"
#include "stage.hpp"
#include "tiles.hpp"
#include "data.hpp"

// The tables in the ROM that only this file reads.
namespace rom {
// An object's animation number: the table of frame pointers it plays from, and the table of
// offsets into it per animation set.
inline uint32_t animation_frames(uint16_t anim) { return wram::rom24(data::at(data::Name::ObjectsAnimationFrames) + anim * 4u); }
inline uint32_t animation_sets(uint16_t anim) { return wram::rom24(data::at(data::Name::ObjectsAnimationSets) + anim * 4u); }
}  // namespace rom

namespace {
constexpr uint16_t kFirstSpawnSlot = 0x8500;
constexpr int kSpawnSlots = 0x1B;
constexpr data::Ref kDefaultAnimation = data::Name::ObjectDefaultAnimation;   // the per-frame code of a fresh object
}  // namespace

std::optional<Object> Object::allocate() {
    for (int i = 0; i < kSpawnSlots; i++) {
        Object o(uint16_t(kFirstSpawnSlot + i * 0x100));
        if (!(o->state & 0x8000)) {
            return o;
        }
    }
    return std::nullopt;
}

namespace {
constexpr uint16_t kFirstEffectSlot = 0x8400;
constexpr int kEffectSlots = 28;
constexpr uint16_t kDirectionBits = 0x0F00;
constexpr uint16_t kNextSetStep = 0x20;               // the table entry of the direction variant
}  // namespace

std::optional<Object> Object::spawn_slot() {
    for (int i = 0; i < kEffectSlots; i++) {
        Object o(uint16_t(kFirstEffectSlot + i * 0x100));
        if (!(o->state & 0x8000)) {
            o->cell &= 0xFF00;
            o->place &= 0xFF00;
            return o;
        }
    }
    return std::nullopt;
}

std::optional<Object> Object::spawn_from(uint32_t record) {
    auto o = spawn_slot();
    if (o) o->start_from(record);
    return o;
}

void Object::start_from(uint32_t record) const {
    auto word = [record](int i) { return wram::rom16(record + 2 * i); };
    r_->state = word(0);
    r_->flags = word(1);
    r_->x = word(2);
    r_->y = word(3);
    r_->kind = word(4);
    r_->palette = r_->own_palette = word(5);
    r_->animation = word(6);
    r_->timer = r_->picture_flags = r_->status = 0;
    r_->shown_direction = r_->pad = 0;
    start_animation();
}

void Object::start_animation() const {
    uint16_t anim = r_->animation;
    uint32_t frames = rom::animation_frames(anim);
    uint32_t sets = rom::animation_sets(anim);
    r_->frames = frames;
    uint16_t at = r_->animation_set;
    uint16_t step = wram::rom16(sets + at);
    if (r_->pad & kDirectionBits) step = wram::rom16(sets + uint16_t(at + kNextSetStep));
    uint32_t code = (frames & 0xFF0000u) | uint16_t(uint16_t(frames) + step);
    r_->script = (sets & 0xFF0000u) | wram::rom16(code);
    r_->timer = 0;
    // The original works the frame out in the word where the enemies keep the cell they looked at last,
    // and an enemy that picks a new direction reads it from there (C1:64D6).
    g_state->objects.last_cell_tested = step;
}

void Object::clear() const {
    *r_ = {};
}

void Object::init_fields() const {
    r_->started = 0;
    r_->palette = r_->own_palette = 0;
    r_->timer = r_->picture_flags = r_->status = 0;
    r_->x_speed = r_->x_speed_fraction = r_->y_speed_fraction = 0;
    r_->animation = r_->animation_flags = r_->animation_number = r_->base_tile = 0;
    use_default_animation();
    r_->clear(&ObjectRecord::move, &ObjectRecord::held_frames);
}

void Object::use_default_animation() const { set_animation(kDefaultAnimation); }

void Object::set_animation(uint32_t script) const {
    r_->animations[0] = script;
}

void Object::stop_x() const {
    r_->x_speed = r_->x_speed_fraction = 0;
    r_->x_acceleration = r_->x_acceleration_fraction = 0;
}

void Object::stop_y() const {
    r_->y_speed = r_->y_speed_fraction = 0;
    r_->y_acceleration = r_->y_acceleration_fraction = 0;
}

namespace {
constexpr uint16_t kXBrakes = 0x0004, kYBrakes = 0x0008;
constexpr uint16_t kXLimited = 0x0040, kYLimited = 0x0080;
}  // namespace

void Object::accelerate() const {
    auto axis = [this](uint16_t &speed, uint16_t &fraction, uint32_t change, uint16_t brakes, uint16_t back) {
        if (!change) return;
        uint32_t now = uint32_t(speed) << 16 | fraction;
        bool turns = false;
        if (!(r_->state & brakes)) now += change;
        else if (now >= change) now -= change;
        else now = 0, turns = true;
        speed = uint16_t(now >> 16);
        fraction = uint16_t(now);
        if (turns) r_->state ^= brakes | back;
    };
    axis(r_->x_speed, r_->x_speed_fraction, uint32_t(r_->x_acceleration) << 16 | r_->x_acceleration_fraction, kXBrakes, RunsLeft);
    axis(r_->y_speed, r_->y_speed_fraction, uint32_t(r_->y_acceleration) << 16 | r_->y_acceleration_fraction, kYBrakes, RunsUp);
}

void Object::limit_speed() const {
    auto axis = [this](uint16_t speed, uint16_t fraction, uint16_t limit, uint16_t limit_fraction, uint16_t limited, uint16_t brakes) {
        if (!(r_->state & limited)) return;
        // (With the fraction reached only the same whole speed counts, not a higher one.)
        const bool reached = fraction >= limit_fraction ? speed == limit : speed > limit;
        if (reached) r_->state = uint16_t((r_->state ^ brakes) & ~limited);
    };
    axis(r_->x_speed, r_->x_speed_fraction, r_->x_limit, r_->x_limit_fraction, kXLimited, kXBrakes);
    axis(r_->y_speed, r_->y_speed_fraction, r_->y_limit, r_->y_limit_fraction, kYLimited, kYBrakes);
}

void Object::clear_fractions() const {
    r_->x_fraction = 0;
    r_->y_fraction = 0;
}

void Object::stop_at_cell_centre() const {
    stage::CellCentre at = stage::Map::centre(r_->cell);
    r_->x = at.x;
    r_->y = at.y;
    stop_y();
    stop_x();
    clear_fractions();
}

bool Object::near_cell_centre(uint16_t tolerance) const {
    stage::CellCentre at = stage::Map::centre(r_->cell);
    auto distance = [](uint16_t a, uint16_t b) {
        uint16_t d = uint16_t(a - b);
        return (d & 0x8000) ? uint16_t(-d) : d;
    };
    return distance(r_->x, at.x) < tolerance && distance(r_->y, at.y) < tolerance;
}

namespace {
constexpr uint16_t kSoftBlock = 0xC2;         // a soft block as the map holds it
constexpr uint16_t kSoftBlockOpened = 0x40;   // what it reads as once opened
constexpr uint16_t kBossTouchTile = 0x41;     // every cell reads as this while the boss touches
}  // namespace

uint16_t Object::update_tile() const {
    uint16_t cell = stage::Map::cell_at(r_->x, r_->y);
    uint16_t tile = cells::tile(cell);
    if (tile == kSoftBlock && r_->kit.block_pass) tile = kSoftBlockOpened;
    r_->tile = uint8_t(tile);
    if (g_state->boss.touches_player) r_->tile = kBossTouchTile;
    if (cell != r_->cell) r_->previous_cell = r_->cell;
    r_->cell = cell;
    return cell;
}
