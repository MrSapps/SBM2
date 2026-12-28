// The password screen: see password_screen.hpp.
#include "password_screen.hpp"
#include "screens.hpp"

#include <algorithm>

#include "tile_memory.hpp"
#include "menu_input.hpp"
#include "scene.hpp"
#include "scene_screen.hpp"
#include "sound.hpp"
#include "state.hpp"
#include "scene_tasks.hpp"
#include "data.hpp"
#include "menu_tables.hpp"

namespace password_screen {
namespace {

using scene::Task;

// The steps that others go on to.
void begin(Task t), accepted(Task t), secret(Task t), leave(Task t), enter(Task t), run_sign(Task t);
void run_right(Task t), run_wrong(Task t);

template <unsigned n> void place_sign(Task t);
constexpr Task::State kSigns[] = {place_sign<1>, place_sign<2>, place_sign<3>, place_sign<4>};
constexpr sound::Music kSongs = sound::Music::Menus;
constexpr int kTune = 2;
constexpr scene::Graphics kGraphics = {data::Name::SceneBanksPassword, data::Name::ScenePalettesPassword, data::Name::SceneBlocksPassword};

enum Result : uint16_t { NotYet = 0, Right = 1, Wrong = 2 };
struct Entry {
    uint16_t digits[kDigits];
    uint16_t result;
    uint16_t place;                    // the digit the cursor is on
    uint16_t repeat_wait;
};
Entry &own(Task t) { return t.own<Entry>(); }
constexpr uint16_t kFirstRepeat = 0x24, kNextRepeat = 8;

constexpr uint16_t kSecretPassword = 10;               // the last one: battles close their arena further
constexpr uint16_t kAcceptedFrames = 0xC0, kFadeAt = 0x40, kDarkFrames = 0x10;

void draw_tile(uint16_t place, uint16_t tile) {
    core::TileMemory::seek(place);
    core::TileMemory::put(tile);
}

void draw_entry(Task t) { draw_digits(own(t).digits, menu_tables::all().password_digit_places, menu_tables::all().password_digits); }

// Under the digits; the one the cursor is on moves.
void draw_cursor(uint16_t at) {
    constexpr uint16_t kPictures = 4, kAtRest = 4;
    const menu_tables::Tables &tables = menu_tables::all();
    for (unsigned place = 0; place < kDigits; place++)
        draw_tile(tables.password_cursor_places[place], tables.password_cursor[place == at ? scene::frame_count() / 8 % kPictures : kAtRest]);
}

// Up and down change the digit under the cursor.
void step_digit(Task t) {
    using scenes::Pad;
    using Poll = scenes::RepeatingPad::Poll;
    const Poll input = scenes::RepeatingPad({own(t).repeat_wait, kFirstRepeat, kNextRepeat}).poll(Pad::Up | Pad::Down, uint16_t(Pad::Down)).poll;
    if (input == Poll::Waiting || input == Poll::Idle) return;
    uint16_t &d = own(t).digits[own(t).place];
    if (input == Poll::Higher) d = d < 9 ? uint16_t(d + 1) : uint16_t(0);
    else d = d ? uint16_t(d - 1) : uint16_t(9);
    sound::play(sound::Effect::MenuMove);
    draw_entry(t);
}

// True when the digits are a password.
bool check(Task t) {
    const auto &passwords = menu_tables::all().passwords;
    for (size_t n = 0; n < passwords.size(); n++) {
        if (!std::equal(passwords[n].digits.begin(), passwords[n].digits.end(), own(t).digits)) continue;
        g_state->password.index = uint16_t(n);
        sound::play(sound::Effect::MenuConfirm);
        return true;
    }
    sound::play(sound::Effect::PasswordRejected);
    for (unsigned place = 0; place < kDigits; place++) own(t).digits[place] = g_state->password.last_entered[place] = 0;
    draw_entry(t);
    return false;
}

void start_fade_out(Task t) {
    t.start(scene::fade_out);
    sound::fade_out_music();
}

// ---- the screen ----

void open(Task t) {
    scene::play_music(kSongs, kTune);
    scene_screen::turn_off();
    scene::load_graphics(kGraphics);
    for (unsigned place = 0; place < kDigits; place++) own(t).digits[place] = g_state->password.last_entered[place];
    scenes::MenuCursor::set_limits(0, kDigits - 1);
    for (const Task::State sign : kSigns) t.start(sign);
    t.start(scene::fade_in);
    draw_entry(t);
    t.go_on(begin);
}

void accept(Task t) {
    t->wait = kAcceptedFrames;
    if (g_state->password.index != kSecretPassword) return t.go_on(accepted);
    g_state->password.secret_found = 0xFFFF;
    t.go_on(secret);
}

void go_back(Task t) {
    t->wait = kFadeAt;
    start_fade_out(t);
    t.go_on(leave);
}

void enter(Task t) {
    if (scene::fading()) return;
    if (scene::confirmed()) {
        const bool right = check(t);
        own(t).result = right ? Right : Wrong;
        if (right) return accept(t);
        return t.go_on(begin);
    }
    if (scenes::pressed(scenes::Pad::B)) return go_back(t);
    scenes::MenuCursor(own(t).place).run(scenes::MenuCursor::Axis::Horizontal, draw_cursor);
    step_digit(t);
}

void begin(Task t) {
    own(t).result = NotYet;
    t.go_on(enter);
    enter(t);
}

// The signs move for a while; then it gets dark.
bool shown(Task t) {
    if (t->wait == kFadeAt) start_fade_out(t);
    return t.waited();
}

void accepted(Task t) {
    if (!shown(t)) return;
    g_state->stage.number = menu_tables::all().passwords.at(g_state->password.index).stage;
    t.leave_for(scene::Next::NewGame);
}

void secret(Task t) {
    if (!shown(t)) return;
    t->wait = kDarkFrames;
    t.go_on(leave);
}

void leave(Task t) {
    if (!t.waited()) return;
    scene_task::TaskList::clear();
    t.go_on(screens::title);
}

// ---- the signs ----

namespace script {
constexpr data::Ref kIdle = data::Name::PasswordIdle, kWrong = data::Name::PasswordWrong, kRight = data::Name::PasswordRight, kGlad = data::Name::PasswordGlad;
}

void wait_for_result(Task t) {
    t.show(script::kIdle);
    t.go_on(run_sign);
}

template <unsigned n> void place_sign(Task t) {
    constexpr uint16_t kFirstX = 0x38, kApart = 0x30, kY = 0xC8;
    constexpr uint8_t kFirstFlags = 0x31;              // each has its own palette
    t.place(kFirstX + (n - 1) * kApart, kY);
    t->look = kFirstFlags + 2 * (n - 1);
    wait_for_result(t);
}

void run_sign(Task t) {
    t.draw();
    const uint16_t result = own(scene::screen_task()).result;
    if (result == NotYet) return;
    t.show(result == Right ? script::kRight : script::kWrong);
    t.go_on(result == Right ? run_right : run_wrong);
}

void run_wrong(Task t) {
    if (t.draw()) wait_for_result(t);
}

void run_right(Task t) {
    if (!t.draw()) return;
    t.show(script::kGlad);
    t.go_on(scene::show);
}

}  // namespace

void draw_digits(const uint16_t (&digits)[kDigits], const std::array<uint16_t, kDigits> &places, const std::array<uint16_t, 10> &tiles) {
    for (unsigned place = 0; place < kDigits; place++) draw_tile(places[place], tiles.at(digits[place]));
}

}  // namespace password_screen

void screens::password(Task t) { password_screen::open(t); }
