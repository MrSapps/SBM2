// How the menus of the scenes are worked: see menu_input.hpp.
#include "menu_input.hpp"

#include "sound.hpp"
#include "state.hpp"
#include "shared_constants.hpp"

namespace scenes {
namespace {

constexpr uint16_t kFirstRepeat = 0x24, kNextRepeat = 0x20;
constexpr uint16_t kPointerPeriod = 8;
constexpr uint16_t kCharacters = 15;

namespace tables {
}  // namespace tables

bool pad_plugged_in(uint16_t row) {
    return g_state->pads.plugged[row & 3];
}

}  // namespace

bool pressed(Pad button) { return g_state->scene.pressed & uint16_t(button); }

RepeatingPad RepeatingPad::of_menus() { return RepeatingPad({g_state->scene.repeat_wait, kFirstRepeat, kNextRepeat}); }

RepeatingPad::Result RepeatingPad::poll(uint16_t both, uint16_t lower) const {
    const uint16_t pressed = g_state->scene.pressed;
    uint16_t &timer = timing_.timer;
    if (pressed & both) {
        timer = timing_.first;
        return {pressed & lower ? Poll::Lower : Poll::Higher, pressed};
    }
    if (timer) return {Poll::Waiting, --timer};
    const uint16_t held = g_state->scene.pads[0].held;
    if (!(held & both)) return {Poll::Idle, held};
    timer = timing_.next;
    return {held & lower ? Poll::Lower : Poll::Higher, held};
}

void MenuCursor::set_limits(uint16_t first, uint16_t last) {
    g_state->scene.first = first;
    g_state->scene.last = last;
}

MenuCursor::Step MenuCursor::step(Axis axis) const {
    using Poll = RepeatingPad::Poll;
    const bool vertical = axis == Axis::Vertical;
    const RepeatingPad::Result input = RepeatingPad::of_menus().poll(
        vertical ? Pad::Up | Pad::Down : Pad::Left | Pad::Right, uint16_t(vertical ? Pad::Up : Pad::Left));
    if (input.poll == Poll::Waiting) return {Step::Kind::Repeating, input.value};
    if (input.poll == Poll::Idle) return {Step::Kind::Idle, input.value};
    const bool lower = input.poll == Poll::Lower;
    uint16_t &at = cursor_;
    if (at == (lower ? g_state->scene.first : g_state->scene.last)) return {Step::Kind::AtLimit, at};
    if (lower) --at;
    else ++at;
    return {Step::Kind::Moved, at};
}

void MenuCursor::run(Axis axis, void (*redraw)(uint16_t at)) const {
    const Step::Kind kind = step(axis).kind;
    if (kind == Step::Kind::AtLimit) return;
    const bool moved = kind == Step::Kind::Moved;
    if (redraw && (moved || g_state->scene.frame % kPointerPeriod == 0)) redraw(cursor_);
    if (moved) sound::play(sound::Effect::MenuMove);
}

void MenuCursor::run_rows(menu::PointerColumn::Where where, uint16_t offset) const {
    const Step::Kind kind = step(Axis::Vertical).kind;
    if (kind == Step::Kind::AtLimit) return;
    const bool moved = kind == Step::Kind::Moved;
    if (moved || g_state->scene.frame % kPointerPeriod == 0) menu::PointerColumn::draw(where, offset, cursor_);
    if (moved) sound::play(sound::Effect::MenuMove);
}

bool OptionRows::step() const {
    using Poll = RepeatingPad::Poll;
    const Poll input = RepeatingPad::of_menus().poll(Pad::Left | Pad::Right, uint16_t(Pad::Left)).poll;
    if (input == Poll::Waiting || input == Poll::Idle) return false;

    const uint16_t highest = rows_.highest(row_);
    uint16_t &value = rows_.value(row_);
    const auto lowest = [&] { return uint16_t(rule_ == Rule::PersonNeedsPad && !pad_plugged_in(row_) ? 1 : 0); };
    if (input == Poll::Higher) value = value == highest ? lowest() : uint16_t(value + 1);
    else if (value == 0) value = highest;
    else value = value == 1 && lowest() ? highest : uint16_t(value - 1);
    return true;
}

void OptionRows::run(menu::OptionPictures::Where where, uint16_t offset) const {
    if (!step()) return;
    menu::OptionPictures::draw(where, rows_, offset);
    sound::play(sound::Effect::MenuMove);
}

void pick_next_character(unsigned player) {
    uint16_t &mine = g_state->menu.picks[player];
    unsigned players;
    do {
        mine = mine + 1 < kCharacters ? uint16_t(mine + 1) : uint16_t(0);
        players = 0;
        for (unsigned n = 0; n < kPlayers; n++) players += g_state->menu.picks[n] == mine;
    } while (players > 1);
}

}  // namespace scenes
