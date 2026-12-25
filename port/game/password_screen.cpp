// The password screen: see password_screen.hpp.
#include "password_screen.hpp"

#include "core.hpp"
#include "menu_input.hpp"
#include "scene.hpp"
#include "scene_screen.hpp"
#include "sound.hpp"

namespace password_screen {
namespace {

using scene::Task;
namespace addr = wram::addr;

namespace code {
constexpr uint16_t kBegin = 0x174D, kEnter = 0x1767, kAccepted = 0x17FC, kSecret = 0x188B, kLeave = 0x1902;
constexpr uint16_t kSigns[] = {0x1C53, 0x1C6D, 0x1C87, 0x1CA1};
constexpr uint16_t kSign = 0x1CDC, kSignWrong = 0x1D34, kSignRight = 0x1D3F, kSignStays = 0x1D69;
constexpr uint16_t kTitle = 0x0C0C, kPlay = 0x02B0;
}  // namespace code

constexpr uint32_t kSongs = 0xC3A267;
constexpr uint8_t kTune = 3;
constexpr scene::Graphics kGraphics = {0xCC6FC0, 0xCC6F90, 0xCC6F80};

// The screen's task: the digits, a word each, what came of them, the digit the cursor is on.
constexpr uint32_t kDigitWords = addr::PasswordDigits, kLastEntered = 0x001C60;
constexpr uint16_t kResult = 0x30, kPlace = 0x32;
enum Result : uint16_t { NotYet = 0, Right = 1, Wrong = 2 };
constexpr uint32_t kDigitTimer = 0x7F0024;
constexpr uint16_t kFirstRepeat = 0x24, kNextRepeat = 8;

constexpr uint16_t kSecretPassword = 10;               // the last one: battles close their arena further
constexpr uint32_t kSecretFound = 0x001C68;
constexpr uint16_t kAcceptedFrames = 0xC0, kFadeAt = 0x40, kDarkFrames = 0x10;

namespace rom {
constexpr unsigned kPasswordCount = 11;
constexpr uint32_t kStages = 0xCC19BE;                 // a word a password
constexpr uint32_t kDigitCells = 0xCC1B2A, kDigitTiles = 0xCC1B3A;
constexpr uint32_t kCursorCells = 0xCC1C43, kCursorTiles = 0xCC1C4B;
constexpr uint32_t kTiles = 0xC7C89A;                  // the map words of the screen's tiles
}  // namespace rom

wram::Ref<uint16_t> digit(unsigned place) { return wram::u16(kDigitWords + 2 * place); }
wram::Ref<uint16_t> last_entered(unsigned place) { return wram::u16(kLastEntered + 2 * place); }

void draw_cell(uint32_t cells, unsigned place, uint32_t picture) {
    core::Vram::seek(wram::rom16(cells + 2 * place));
    core::Vram::write_word(wram::rom16(rom::kTiles + 2u * wram::rom8(picture)));
}

void draw_entry() { draw_digits(rom::kDigitCells, rom::kDigitTiles); }

// CC:1BD7  Under the digits; the one the cursor is on moves.
void draw_cursor(uint16_t at) {
    constexpr uint16_t kPictures = 4, kAtRest = 4;
    core::Vram::set_word_increment();
    for (unsigned place = 0; place < kDigits; place++)
        draw_cell(rom::kCursorCells, place, rom::kCursorTiles + (place == at ? scene::frame_count() / 8 % kPictures : kAtRest));
}

// CC:19E0  Up and down change the digit under the cursor.
void step_digit(uint16_t place) {
    using scenes::Pad;
    using Poll = scenes::RepeatingPad::Poll;
    const Poll input = scenes::RepeatingPad({kDigitTimer, kFirstRepeat, kNextRepeat}).poll(Pad::Up | Pad::Down, uint16_t(Pad::Down)).poll;
    if (input == Poll::Waiting || input == Poll::Idle) return;
    auto d = digit(place % kDigits);
    if (input == Poll::Higher) d = d < 9 ? uint16_t(d + 1) : uint16_t(0);
    else d = d ? uint16_t(d - 1) : uint16_t(9);
    sound::send_effect(sound::Effect::MenuMove);
    draw_entry();
}

// CC:1926  True when the digits are a password (PasswordIndex says which).
bool check() {
    for (unsigned n = 0; n < rom::kPasswordCount; n++) {
        unsigned right = 0;
        while (right < kDigits && wram::rom8(kPasswords + n * kDigits + right) == wram::u8(kDigitWords + 2 * right)) right++;
        if (right < kDigits) continue;
        wram::u16(addr::PasswordIndex) = uint16_t(n);
        sound::send_effect(sound::Effect::MenuConfirm);
        return true;
    }
    sound::send_effect(sound::Effect::PasswordRejected);
    for (unsigned place = 0; place < kDigits; place++) digit(place) = last_entered(place) = 0;
    draw_entry();
    return false;
}

void start_fade_out(Task t) {
    t.start(scene::kFadeOut);
    sound::send_volume();
}

// ---- the screen ----

void open(Task t) {
    scene::play_music(kSongs, kTune);
    scene_screen::turn_off();
    scene::load_graphics(kGraphics);
    for (unsigned place = 0; place < kDigits; place++) digit(place) = uint16_t(last_entered(place));
    scenes::MenuCursor::set_limits(0, kDigits - 1);
    for (const uint16_t sign : code::kSigns) t.start(sign);
    t.start(scene::kFadeIn);
    draw_entry();
    t.go_on_at(code::kBegin);
}

void accept(Task t) {
    t.u16(Task::Wait) = kAcceptedFrames;
    if (wram::u16(addr::PasswordIndex) != kSecretPassword) return t.go_on_at(code::kAccepted);
    wram::u16(kSecretFound) = 0xFFFF;
    t.go_on_at(code::kSecret);
}

void go_back(Task t) {
    t.u16(Task::Wait) = kFadeAt;
    start_fade_out(t);
    t.go_on_at(code::kLeave);
}

void enter(Task t) {
    if (scene::fading()) return;
    if (scene::confirmed()) {
        const bool right = check();
        t.u16(kResult) = right ? Right : Wrong;
        if (right) return accept(t);
        return t.go_on_at(code::kBegin);
    }
    if (scenes::pressed(scenes::Pad::B)) return go_back(t);
    scenes::MenuCursor(0x7F0000 + t.record() + kPlace).run(scenes::MenuCursor::Axis::Horizontal, draw_cursor);
    step_digit(t.u16(kPlace));
}

void begin(Task t) {
    t.u16(kResult) = NotYet;
    t.go_on_at(code::kEnter);
    enter(t);
}

// The signs move for a while; then it gets dark.
bool shown(Task t) {
    if (t.u16(Task::Wait) == kFadeAt) start_fade_out(t);
    return t.waited();
}

void accepted(Task t) {
    if (!shown(t)) return;
    wram::u16(addr::CurrentStage) = wram::rom16(rom::kStages + 2u * (wram::u16(addr::PasswordIndex) & 0x0F));
    t.leave_for(code::kPlay);
}

void secret(Task t) {
    if (!shown(t)) return;
    t.u16(Task::Wait) = kDarkFrames;
    t.go_on_at(code::kLeave);
}

void leave(Task t) {
    if (!t.waited()) return;
    scene_task::TaskList::clear();
    t.go_on_at(code::kTitle);
}

// ---- the signs ----

namespace script {
constexpr uint32_t kIdle = 0xC77CCE, kWrong = 0xC77D73, kRight = 0xC77D6E, kGlad = 0xC77D35;
}

void idle(Task t) {
    t.show(script::kIdle);
    t.go_on_at(code::kSign);
}

template <unsigned n> void place_sign(Task t) {
    constexpr uint16_t kFirstX = 0x38, kApart = 0x30, kY = 0xC8;
    constexpr uint8_t kFirstFlags = 0x31;              // each has its own palette
    t.place(kFirstX + (n - 1) * kApart, kY);
    t.u8(Task::Flags) = kFirstFlags + 2 * (n - 1);
    idle(t);
}

void run_sign(Task t) {
    t.draw();
    const uint16_t result = wram::u16(addr::PasswordResult);
    if (result == NotYet) return;
    t.show(result == Right ? script::kRight : script::kWrong);
    t.go_on_at(result == Right ? code::kSignRight : code::kSignWrong);
}

void run_wrong(Task t) {
    if (t.draw()) idle(t);
}

void run_right(Task t) {
    if (!t.draw()) return;
    t.show(script::kGlad);
    t.go_on_at(code::kSignStays);
}

void stay(Task t) { t.draw(); }

}  // namespace

void draw_digits(uint32_t cells, uint32_t tiles) {
    core::Vram::set_word_increment();
    for (unsigned place = 0; place < kDigits; place++) draw_cell(cells, place, tiles + (digit(place) & 0x0F));
}

}  // namespace password_screen

extern "C" {
using namespace password_screen;
void Password_Open(void) { scene::run(password_screen::open); }
void Password_Begin(void) { scene::run(begin); }
void Password_Enter(void) { scene::run(enter); }
void Password_Accepted(void) { scene::run(accepted); }
void Password_Secret(void) { scene::run(secret); }
void Password_Leave(void) { scene::run(leave); }
void Password_Sign1(void) { scene::run(place_sign<1>); }
void Password_Sign2(void) { scene::run(place_sign<2>); }
void Password_Sign3(void) { scene::run(place_sign<3>); }
void Password_Sign4(void) { scene::run(place_sign<4>); }
void Password_Sign(void) { scene::run(run_sign); }
void Password_SignWrong(void) { scene::run(run_wrong); }
void Password_SignRight(void) { scene::run(run_right); }
void Password_SignStays(void) { scene::run(stay); }
}
