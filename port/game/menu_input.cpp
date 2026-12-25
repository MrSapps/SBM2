// How the menus of the scenes are worked: see menu_input.hpp.
#include "menu_input.hpp"

#include "battle_settings.hpp"
#include "sound.hpp"
#include "wram.hpp"

namespace scenes {
namespace {

constexpr uint32_t kPressed = 0x7F402E, kHeld = 0x7F4034, kRepeatTimer = 0x7F404E;
constexpr uint16_t kFirstRepeat = 0x24, kNextRepeat = 0x20;
constexpr uint32_t kFirst = 0x7F4020, kLast = 0x7F401E;
constexpr uint32_t kFrameCount = 0x7F4006;
constexpr uint16_t kPointerPeriod = 8;
constexpr uint16_t kCharacters = 15;

namespace rom {
constexpr uint32_t kPads = 0xCC680A;                   // 3 bytes a row: where the kind of the player's pad is
}  // namespace rom

bool pad_plugged_in(uint16_t row) {
    constexpr uint16_t kKind = 0x1F, kStandardPad = 1;
    return (wram::u16(wram::rom24(rom::kPads + 3u * (row & 3))) & kKind) == kStandardPad;
}

}  // namespace

bool pressed(Pad button) { return wram::u16(kPressed) & uint16_t(button); }

RepeatingPad RepeatingPad::of_menus() { return RepeatingPad({kRepeatTimer, kFirstRepeat, kNextRepeat}); }

RepeatingPad::Result RepeatingPad::poll(uint16_t both, uint16_t lower) const {
    const uint16_t pressed = wram::u16(kPressed);
    auto timer = wram::u16(timing_.timer);
    if (pressed & both) {
        timer = timing_.first;
        return {pressed & lower ? Poll::Lower : Poll::Higher, pressed};
    }
    if (timer) return {Poll::Waiting, --timer};
    const uint16_t held = wram::u16(kHeld);
    if (!(held & both)) return {Poll::Idle, held};
    timer = timing_.next;
    return {held & lower ? Poll::Lower : Poll::Higher, held};
}

void MenuCursor::set_limits(uint16_t first, uint16_t last) {
    wram::u16(kFirst) = first;
    wram::u16(kLast) = last;
}

MenuCursor::Step MenuCursor::step(Axis axis) const {
    using Poll = RepeatingPad::Poll;
    const bool vertical = axis == Axis::Vertical;
    const RepeatingPad::Result input = RepeatingPad::of_menus().poll(
        vertical ? Pad::Up | Pad::Down : Pad::Left | Pad::Right, uint16_t(vertical ? Pad::Up : Pad::Left));
    if (input.poll == Poll::Waiting) return {Step::Kind::Repeating, input.value};
    if (input.poll == Poll::Idle) return {Step::Kind::Idle, input.value};
    const bool lower = input.poll == Poll::Lower;
    auto at = wram::u16(cursor_);
    if (at == wram::u16(lower ? kFirst : kLast)) return {Step::Kind::AtLimit, at};
    if (lower) --at;
    else ++at;
    return {Step::Kind::Moved, at};
}

void MenuCursor::run(Axis axis, void (*redraw)(uint16_t at)) const {
    const Step::Kind kind = step(axis).kind;
    if (kind == Step::Kind::AtLimit) return;
    const bool moved = kind == Step::Kind::Moved;
    if (redraw && (moved || wram::u16(kFrameCount) % kPointerPeriod == 0)) redraw(wram::u16(cursor_));
    if (moved) sound::send_effect(sound::Effect::MenuMove);
}

void MenuCursor::run_rows(menu::PointerColumn::Where where, uint16_t offset) const {
    const Step::Kind kind = step(Axis::Vertical).kind;
    if (kind == Step::Kind::AtLimit) return;
    const bool moved = kind == Step::Kind::Moved;
    if (moved || wram::u16(kFrameCount) % kPointerPeriod == 0) menu::PointerColumn::draw(where, offset, wram::u16(cursor_));
    if (moved) sound::send_effect(sound::Effect::MenuMove);
}

bool OptionRows::step() const {
    using Poll = RepeatingPad::Poll;
    const Poll input = RepeatingPad::of_menus().poll(Pad::Left | Pad::Right, uint16_t(Pad::Left)).poll;
    if (input == Poll::Waiting || input == Poll::Idle) return false;

    const uint16_t row = wram::u16(cursor_);
    const uint16_t highest = wram::rom8(wram::rom24(lists_.highest + 3u * row));
    auto value = wram::u16(wram::rom24(lists_.values + 3u * row));
    const auto lowest = [&] { return uint16_t(rule_ == Rule::PersonNeedsPad && !pad_plugged_in(row) ? 1 : 0); };
    if (input == Poll::Higher) value = value == highest ? lowest() : uint16_t(value + 1);
    else if (value == 0) value = highest;
    else value = value == 1 && lowest() ? highest : uint16_t(value - 1);
    return true;
}

void OptionRows::run(menu::OptionPictures::Where where, uint16_t offset) const {
    if (!step()) return;
    menu::OptionPictures::draw(where, {lists_.highest, lists_.values}, offset);
    sound::send_effect(sound::Effect::MenuMove);
}

void pick_next_character(uint32_t pick) {
    namespace settings = battle_settings;
    auto mine = wram::u16(pick);
    unsigned players;
    do {
        mine = mine + 1 < kCharacters ? uint16_t(mine + 1) : uint16_t(0);
        players = 0;
        for (unsigned n = 0; n < settings::kPlayers; n++) players += settings::of_player(settings::menu::kPicks, n) == mine;
    } while (players > 1);
}

}  // namespace scenes
