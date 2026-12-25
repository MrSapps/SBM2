// The ending (CC:37B5-41D4): see the comment below. The scenes' other screens are in scenes.cpp.
#include "core.hpp"
#include "menu.hpp"
#include "scene_graphics.hpp"
#include "scene_screen.hpp"
#include "scene_tasks.hpp"
#include "sound.hpp"
#include "wram.hpp"

extern "C" {
#include "hook.h"
}

namespace {

constexpr uint32_t kTaskBase = 0x7F0000;
constexpr uint8_t kCodeBank = 0xCC;
constexpr uint32_t kFrame = 0x7F4006, kFadeBusy = 0x7F4004;
constexpr uint32_t kLayerScrollX = 0x7F4022, kLayerScrollY = 0x7F4024;
constexpr uint32_t kMode7A = 0x7F4012, kMode7B = 0x7F4014, kMode7C = 0x7F4016, kMode7D = 0x7F4018;
constexpr uint32_t kMode7CentreX = 0x7F400C, kMode7CentreY = 0x7F400E, kMode7Scale = 0x7F4010;
constexpr uint32_t kObjectSelectReg = 0x2101, kBgModeReg = 0x2105, kSubscreenReg = 0x2130,
                   kColourMathReg = 0x2131, kSubscreenDesignateReg = 0x212D;
constexpr uint8_t kBannerBgMode = 7;
constexpr uint16_t kFullTurn = 0x0169;
// The routines of the CC bank not converted (or shared with the other screens).
constexpr uint32_t kScreenOff = 0xCC7235, kFadeSlotSetup = 0xCCE998, kSetWheel = 0xCC7F0B,
                   kDeleteTask = 0xCC78B5, kFadeTask = 0xCC724F, kScriptDefaultRecord = 0xCC7290,
                   kSongPackUpload = 0xC3A385, kSoundCmdRaw = 0xCC814E, kCheerRandom = 0xCC5A92;

// The three-byte argument the helpers take at $6A (M8 afterwards, A = its high word's low byte).
void pass_pointer(uint32_t pointer, uint8_t dp = 0x6A) {
    SetM8(0);
    wram::u16(dp) = uint16_t(pointer);
    SetM8(1);
    wram::u8(dp + 2) = uint8_t(pointer >> 16);
    g_cpu->a = uint16_t(pointer & 0xFF00) | uint8_t(pointer >> 16);
    SetNZ8(uint8_t(pointer >> 16));
}

uint8_t load_a8(uint32_t address) {
    SetM8(1);
    const uint8_t v = wram::u8(address);
    g_cpu->a = (g_cpu->a & 0xFF00) | v;
    SetNZ8(v);
    return v;
}

// `dec` on a word counter: true when it reached zero.
bool ticked_out(wram::Ref<uint16_t> counter) {
    SetM8(0);
    const uint16_t left = uint16_t(counter - 1);
    counter = left;
    g_cpu->a = left;
    SetNZ16(left);
    return left == 0;
}

bool fading() { return load_a8(kFadeBusy) != 0; }

uint16_t and16(uint16_t v, uint16_t mask) {
    SetM8(0);
    const uint16_t r = v & mask;
    g_cpu->a = r;
    SetNZ16(r);
    return r;
}

uint16_t random_word() {
    CallLong(kCheerRandom);
    return g_cpu->a;
}

// The task records, animations and graphics loaders, with the registers the originals leave.
void draw_frame() { scene_task::leave_frame(scene_task::Animation(g_cpu->x).draw_frame(), g_cpu->a); }
void anim_start() {
    const uint32_t script = wram::ptr24(0x6A);
    scene_task::Animation(g_cpu->x).start(script);
    scene_task::leave_start(script, g_cpu->x);
}
void insert_default_task() {
    wram::u8(0x40) = scene_task::TaskList::kDefaultPriority;   // (the priority comes in $40)
    scene_task::leave_inserted(scene_task::TaskList::insert(wram::ptr24(0x6A), g_cpu->x));
}
void insert_task(uint32_t code) {
    pass_pointer(code);
    insert_default_task();
}
void insert_fade_task() { insert_task(kScriptDefaultRecord); }
void clear_tasks() {
    scene_task::TaskList::clear();
    scene_task::leave_cleared(g_cpu->x);
}
void load_banks() { scene_graphics::Loader::load_banks(); scene_graphics::leave_banks(); }
void load_palettes() { scene_graphics::leave_palettes(scene_graphics::Loader::load_palettes()); }
void clear_scroll() { scene_graphics::Loader::clear_scroll(); scene_graphics::leave_scroll(); }
void write_registers() { scene_graphics::leave_registers(scene_graphics::Loader::write_registers()); }
void unpack_nibbles() { scene_graphics::leave_nibbles(scene_graphics::Loader::unpack_nibbles(wram::ptr24(0x6A))); }
void copy_rows() { scene_graphics::Loader::copy_rows(wram::ptr24(0x6A)); scene_graphics::leave_rows(); }
void draw_block_list(uint32_t list) {
    if (menu::TileBlocks::draw_list_plain(list)) menu::leave_blocks_drawn();
    SetM8(0);
}
void load_scene_graphics(const uint32_t (&g)[3]) {
    pass_pointer(g[0], 0x70);
    load_banks();
    pass_pointer(g[1], 0x70);
    load_palettes();
    draw_block_list(g[2]);
    clear_scroll();
}
void play_music(uint32_t song_pack, uint8_t music) {
    pass_pointer(song_pack, 0x70);
    CallLong(kSongPackUpload);
    SetM8(1);
    g_cpu->a = (g_cpu->a & 0xFF00) | music;
    SetNZ8(music);
    CallLong(kSoundCmdRaw);
}

}  // namespace

// --- the ending (CC:37B5-41D4) -------------------------------------------------------------------------
//
// After the last world the game shows the ending: the last story picture with its colours shimmering, a
// wheel (mode 7) that turns and zooms in, the credits typed line by line on a mode 7 plane that zooms in
// again, a shower of sprites, a last picture, and an epilogue picture that scrolls away. The screen is a
// chain of tasks, each leaving its record's code at the next. Names, from the asm:
//   CC:37CB EndingOpen          the story picture's tasks (CC:307D), graphics and a fade in
//   CC:3843 EndingPictureHold   when the fade is over and 64 frames have run: a colour fade starts
//   CC:388F EndingPictureShimmer  160 frames later: another colour fade, a fade task
//   CC:38E3 EndingWheelOpen     the picture is gone: the wheel's graphics, mode 7 set-up, its sprite task
//   CC:39E3 / 3A0D EndingEmblemOpen / EndingEmblem  the sprite in the middle (its script restarts every frame)
//   CC:3AAA EndingWheelSpin     the wheel turns and zooms in (CC:3A23); when it is near, a fade out
//   CC:3AF3 EndingWheelFade     the same until the fade ends: the records are cleared
//   CC:3B1F EndingCreditsOpen   the credits' graphics, the music, the mode 7 plane, the text pointer
//   CC:3C32 EndingCreditsWait   64 frames, then a fade task
//   CC:3C63 EndingCreditsType   every 8 scroll steps (every second frame) a line of the text is written
//   CC:3D86 EndingCreditsZoom   the plane zooms in (faster at first), a fade task at the end
//   CC:3E05 EndingCreditsFade   it keeps zooming for 32 frames; then the records are cleared
//   CC:3E7A / 3E94 EndingCastOpen / EndingCast  48 frames, a sprite task (CC:3F17) every frame
//   CC:3F17 / 3FAA EndingCastLaunch / EndingCastFly  a sprite flies out of the middle; off screen: a new one
//   CC:400C EndingPhotoOpen     the last picture's graphics, a fade in, a sprite (CC:4181)
//   CC:408C / 40CF EndingPhotoHold / EndingPhotoFade  256 frames, a fade out, 32 frames, the records cleared
//   CC:40F3 EndingEpilogueOpen  the epilogue picture
//   CC:4165 EndingEpilogue      the picture scrolls on for 256 frames
//   CC:4181 / 41BC EndingMarkOpen / EndingMark  the sprite that sinks a pixel every fourth frame
// The tasks are run only by the scene's dispatcher (CC:0054), which reloads A and reads only X (and starts
// with `rep #$20`), so the rows ignore A, Y and the flags; the widths are the originals'.

namespace {

constexpr uint32_t kEndingPictureTask = 0xCC307D;              // the story picture's sprite task
constexpr uint32_t kEndingEmblemScript = 0xC7FA07;
constexpr uint32_t kEndingMarkScript = 0xC77892;
constexpr uint32_t kEndingCastTask = 0xCC3F17;
constexpr uint32_t kEndingCastMarkTask = 0xCC4181;
constexpr uint32_t kEndingCastTable = 0xCC3EB7;                // 16 entries: the sprite's script, its speeds' table
constexpr unsigned kEndingCastEntries = 16, kEndingCastEntryBytes = 6;
constexpr uint32_t kEndingShimmerA = 0xCCCCBE, kEndingShimmerB = 0xC2F12F;
constexpr uint32_t kEndingPictureGraphics[3] = { 0xCC70FD, 0xCC7069, 0xCC7024 };   // the story's own
constexpr uint32_t kEndingWheelBanks = 0xCC7099, kEndingWheelPalettes = 0xCC7171;
constexpr uint32_t kEndingCreditsBanks = 0xCC70AB, kEndingCreditsPalettes = 0xCC70BD, kEndingCreditsBlocks = 0xCC70ED;
constexpr uint32_t kEndingCreditsSongPack = 0xC3A25B, kEndingCreditsText = 0xCC81E4;
constexpr uint32_t kEndingLastBanks = 0xCC7223, kEndingLastPalettes = 0xCC71F3, kEndingLastBlocks = 0xCC71E3;
constexpr uint32_t kEndingEpilogueBanks = 0xCC6F2C, kEndingEpiloguePalettes = 0xCC6EFC, kEndingEpilogueBlocks = 0xCC48DF;
constexpr uint32_t kEndingTiles = 0xC7D906, kEndingCreditsMap = 0xCD6E7E, kEndingWheelMap = 0xCD731E;

constexpr uint16_t kEndingHoldCode = 0x3843, kEndingShimmerCode = 0x388F, kEndingWheelCode = 0x38E3,
                   kEndingEmblemCode = 0x39E3, kEndingEmblemRunCode = 0x3A0D, kEndingSpinCode = 0x3AAA,
                   kEndingSpinFadeCode = 0x3AF3, kEndingCreditsCode = 0x3B1F, kEndingCreditsWaitCode = 0x3C32,
                   kEndingTypeCode = 0x3C63, kEndingZoomCode = 0x3D86, kEndingZoomFadeCode = 0x3E05,
                   kEndingCastCode = 0x3E7A, kEndingCastRunCode = 0x3E94, kEndingFlyCode = 0x3FAA,
                   kEndingPhotoCode = 0x400C, kEndingPhotoHoldCode = 0x408C, kEndingPhotoFadeCode = 0x40CF,
                   kEndingEpilogueCode = 0x40F3, kEndingScrollCode = 0x4165, kEndingMarkCode = 0x4181,
                   kEndingMarkRunCode = 0x41BC;

constexpr uint16_t kEndingHoldFrames = 0x40, kEndingShimmerFrames = 0xA0, kEndingFadeFrames = 0x20,
                   kEndingCreditsWaitFrames = 0x40, kEndingCreditsZoomFrames = 0x1A0, kEndingCastFrames = 0x30,
                   kEndingPhotoFrames = 0x100, kEndingEpilogueScroll = 0x100, kEndingEpilogueSecond = 0x200;
constexpr uint8_t kEndingShimmerSlot = 5;
constexpr uint16_t kEndingShimmerAFade = 7, kEndingShimmerBFade = 4;
constexpr uint8_t kEndingCreditsMusic = 3;
constexpr uint8_t kEndingObjectsBig = 0x63, kEndingObjectsSmall = 0x03;

// The wheel (CC:3A23): the mode 7 scale it starts at and the zoom (the scale) at which it is near.
constexpr uint16_t kEndingWheelScale = 0x1000, kEndingWheelNear = 0x40;
constexpr uint16_t kEndingSlowZoom = 0x100, kEndingFastZoom = 0x800, kEndingScrollPeriodMask = 3;
// The angle turns by 8 and the carry the zoom's subtraction leaves (it never borrows): 9 a frame.
constexpr uint16_t kEndingTurnStep = 9;

constexpr uint16_t kEndingCentre = 0x80, kEndingWheelCentreX = 0x7C, kEndingWheelCentreY = 0x84,
                   kEndingWheelScaleReg = 0xC0, kEndingCreditsCentre = 0x80;
constexpr uint16_t kEndingCreditsScroll = 0x0200, kEndingCreditsFirstZoom = 0x0100;
constexpr uint16_t kEndingPlaneZoom = 0x2000, kEndingPlaneCentreY = 0x74, kEndingPlaneScale = 0xC0,
                   kEndingPlaneScrollY = 4;

// The credits' text: bytes are the characters (the font's tiles), $0A ends a line, $FF the text. The text
// layer's rows are 32 words ($40 bytes) apart; a line is cleared after it has gone by.
constexpr uint8_t kEndingNewline = 0x0A, kEndingTextEnd = 0xFF, kEndingSpace = 0x20;
constexpr uint8_t kEndingBlankTile = 0x8F, kEndingFirstLetter = 0x40, kEndingDigitShift = 0x50, kEndingTileShift = 0x40;
constexpr uint16_t kEndingTextVram = 0x1047, kEndingRowStep = 0x80, kEndingRowMask = 0x3FC0,
                   kEndingClearAhead = 0x2F80, kEndingClearBytes = 0x40, kEndingVramMask = 0x3FFF;
constexpr uint16_t kEndingTypePeriod = 8;

// The shower: a sprite starts in the middle, flies by its speeds, and starts again once it has left.
constexpr uint16_t kEndingCastX = 0x80, kEndingCastY = 0x70, kEndingCastCounter = 0x20,
                   kEndingSpeedPick = 0x3C, kEndingSpreadMask = 0x7F, kEndingSpreadCentre = 0x40;
constexpr uint16_t kEndingOffsetBias = 0x1000, kEndingOffLow = 0x0FF0, kEndingOffHigh = 0x1110;
constexpr uint16_t kEndingMarkX = 0x80, kEndingMarkY = 0x20, kEndingMarkPeriodMask = 3;
constexpr uint8_t kEndingMarkLook = 0x20;

// The fields the ending's tasks keep in their records.
class EndingTask {
public:
    explicit EndingTask(uint16_t x) : x_(x) {}
    // Where this task continues next frame (the address with M16, the bank with M8).
    void set_code(uint16_t address) const {
        SetM8(0);
        wram::u16(kTaskBase + x_) = address;
        SetM8(1);
        wram::u8(kTaskBase + x_ + 2) = kCodeBank;
        g_cpu->a = uint16_t(address & 0xFF00) | kCodeBank;
        SetNZ8(kCodeBank);
    }
    wram::Ref<uint8_t> sprite_flags() const { return wram::u8(kTaskBase + x_ + 0x0E); }
    wram::Ref<uint16_t> sprite_x() const { return wram::u16(kTaskBase + x_ + 0x11); }
    wram::Ref<uint16_t> sprite_y() const { return wram::u16(kTaskBase + x_ + 0x14); }
    wram::Ref<uint16_t> wait() const { return wram::u16(kTaskBase + x_ + 0x20); }          // frames to wait
    wram::Ref<uint16_t> timer() const { return wram::u16(kTaskBase + x_ + 0x22); }         // a second wait
    wram::Ref<uint16_t> scroll() const { return wram::u16(kTaskBase + x_ + 0x14); }        // the wheel's scroll (the sprite y)
    wram::Ref<uint16_t> zoom() const { return wram::u16(kTaskBase + x_ + 0x30); }          // the mode 7 scale
    wram::Ref<uint16_t> angle() const { return wram::u16(kTaskBase + x_ + 0x32); }
    wram::Ref<uint16_t> text() const { return wram::u16(kTaskBase + x_ + 0x30); }          // the credits' text pointer
    wram::Ref<uint8_t> text_bank() const { return wram::u8(kTaskBase + x_ + 0x32); }
    wram::Ref<uint16_t> line() const { return wram::u16(kTaskBase + x_ + 0x34); }          // the VRAM word its line starts at
    wram::Ref<uint16_t> cursor() const { return wram::u16(kTaskBase + x_ + 0x36); }        // and where the next tile goes
    wram::Ref<uint16_t> speed_x() const { return wram::u16(kTaskBase + x_ + 0x22); }
    wram::Ref<uint16_t> speed_y() const { return wram::u16(kTaskBase + x_ + 0x24); }
    wram::Ref<uint16_t> flight_wait() const { return wram::u16(kTaskBase + x_ + 0x30); }
    wram::Ref<uint16_t> scroll_left() const { return wram::u16(kTaskBase + x_ + 0x24); }   // the epilogue's steps
    wram::Ref<uint16_t> unused_wait() const { return wram::u16(kTaskBase + x_ + 0x26); }
    wram::Ref<uint16_t> field(uint16_t offset) const { return wram::u16(kTaskBase + x_ + offset); }

private:
    uint16_t x_;
};

// CC:37B5  The backdrop of a story picture scrolls one line on every second frame ($7F4006 bit 0).
void backdrop_scroll() {
    SetM8(0);
    const uint16_t odd = wram::u16(kFrame) & 1;
    g_cpu->a = odd;
    SetNZ16(odd);
    if (!odd) return;
    const uint16_t y = uint16_t(wram::u16(kLayerScrollY) + 1);
    wram::u16(kLayerScrollY) = y;
    g_cpu->a = y;
    SetNZ16(y);
}

// A colour fade of the palette (CC:E998): the script's pointer, the fade's slot and its length.
void start_colour_fade(uint32_t script, uint8_t slot, uint16_t length) {
    pass_pointer(script);
    g_cpu->a = (g_cpu->a & 0xFF00) | slot;
    g_cpu->y = length;
    CallLong(kFadeSlotSetup);
}

void mode7_registers() {
    SetM8(1);
    WriteLong8(kBgModeReg, kBannerBgMode);
    WriteLong8(kColourMathReg, 0);
    WriteLong8(kSubscreenReg, 0);
    WriteLong8(kSubscreenDesignateReg, 0);
}

void set_mode7(uint16_t scale, uint16_t centre_x, uint16_t centre_y) {
    SetM8(0);
    wram::u16(kMode7B) = 0;
    wram::u16(kMode7C) = 0;
    wram::u16(kMode7A) = scale;
    wram::u16(kMode7D) = scale;
    wram::u16(kMode7CentreX) = centre_x;
    wram::u16(kMode7CentreY) = centre_y;
}

void show_zoom(uint16_t zoom) {
    wram::u16(kMode7A) = zoom;
    wram::u16(kMode7D) = zoom;
}

void ending_open() {
    const EndingTask t(g_cpu->x);
    insert_task(kEndingPictureTask);
    CallLong(kScreenOff);
    load_scene_graphics(kEndingPictureGraphics);
    insert_task(kFadeTask);
    SetM8(0);
    t.wait() = kEndingHoldFrames;
    t.set_code(kEndingHoldCode);
}

void ending_picture_hold() {
    const EndingTask t(g_cpu->x);
    backdrop_scroll();
    if (fading()) return;
    if (!ticked_out(t.wait())) return;
    start_colour_fade(kEndingShimmerA, kEndingShimmerSlot, kEndingShimmerAFade);
    SetM8(0);
    t.wait() = kEndingShimmerFrames;
    t.set_code(kEndingShimmerCode);
}

void ending_picture_shimmer() {
    const EndingTask t(g_cpu->x);
    backdrop_scroll();
    if (!ticked_out(t.wait())) return;
    start_colour_fade(kEndingShimmerB, kEndingShimmerSlot, kEndingShimmerBFade);
    SetM8(0);
    t.timer() = kEndingFadeFrames;
    insert_fade_task();
    t.set_code(kEndingWheelCode);
}

void ending_wheel_open() {
    const EndingTask t(g_cpu->x);
    if (!ticked_out(t.timer())) return;
    CallLong(kScreenOff);
    SetM8(1);
    WriteLong8(kObjectSelectReg, kEndingObjectsBig);
    pass_pointer(kEndingWheelBanks, 0x70);
    load_banks();
    pass_pointer(kEndingTiles);
    unpack_nibbles();
    pass_pointer(kEndingWheelMap);
    copy_rows();
    pass_pointer(kEndingWheelPalettes, 0x70);
    load_palettes();
    clear_scroll();
    insert_task(0xCC0000u | kEndingEmblemCode);
    insert_task(kFadeTask);
    sound::send_effect(sound::Effect::CueEndingPicture);
    mode7_registers();
    SetM8(0);
    set_mode7(kEndingWheelScale, kEndingWheelCentreX, kEndingWheelCentreY);
    wram::u16(kMode7Scale) = kEndingWheelScaleReg;
    t.zoom() = kEndingWheelScale;
    t.field(0x2C) = 2;
    t.field(0x2E) = 0;
    t.scroll() = 0;
    t.set_code(kEndingSpinCode);
}

void ending_emblem_open() {
    const EndingTask t(g_cpu->x);
    SetM8(0);
    t.sprite_x() = kEndingCentre;
    t.sprite_y() = kEndingCentre;
    SetM8(1);
    t.sprite_flags() = 0;
    t.set_code(kEndingEmblemRunCode);
}

void ending_emblem() {
    pass_pointer(kEndingEmblemScript);
    anim_start();
    draw_frame();
}

// CC:3A23  The wheel's turn: the layer scrolls (the faster the nearer it is), the matrix is set for the zoom
// and the angle, the zoom shrinks by a fraction of itself and the angle moves on.
void ending_wheel_turn(const EndingTask &t) {
    SetM8(0);
    const uint16_t zoom = t.zoom();
    if (zoom < kEndingFastZoom) {
        uint16_t step = 2;
        bool scrolls = true;
        if (zoom >= kEndingSlowZoom) {
            scrolls = !(zoom & kEndingScrollPeriodMask);
            step = 1;
        }
        if (scrolls) {
            const uint16_t y = uint16_t(t.scroll() + step);
            t.scroll() = y;
            wram::u16(kLayerScrollX) = y;
            wram::u16(kLayerScrollY) = y;
        }
    }
    wram::u16(0x40) = zoom;
    wram::u16(0x42) = t.angle();
    scene_screen::turn_plane(wram::u16(0x40), wram::u16(0x42));
    SetM8(0);
    // slower the further it is: zoom / 8 below $100, / 16 below $200, / 32 below $400, else / 64
    unsigned shifts = 3;
    if (zoom >= 0x100) shifts++;
    if (zoom >= 0x200) shifts++;
    if (zoom >= 0x400) shifts++;
    const uint16_t shrunk = uint16_t(zoom - (zoom >> shifts));
    if (!(shrunk & 0x8000)) t.zoom() = shrunk;
    uint16_t angle = uint16_t(t.angle() + kEndingTurnStep);
    if (angle >= kFullTurn) angle = uint16_t(angle - kFullTurn);
    t.angle() = angle;
}

void ending_wheel_spin() {
    const EndingTask t(g_cpu->x);
    ending_wheel_turn(t);
    if (fading()) return;
    SetM8(0);
    if (t.zoom() >= kEndingWheelNear) return;
    t.timer() = kEndingFadeFrames;
    insert_fade_task();
    sound::send_volume();
    t.set_code(kEndingSpinFadeCode);
}

void ending_wheel_fade() {
    const EndingTask t(g_cpu->x);
    ending_wheel_turn(t);
    if (!ticked_out(t.timer())) return;
    clear_tasks();
    write_registers();
    t.set_code(kEndingCreditsCode);
}

void ending_credits_open() {
    const EndingTask t(g_cpu->x);
    CallLong(kScreenOff);
    play_music(kEndingCreditsSongPack, kEndingCreditsMusic);
    pass_pointer(kEndingCreditsBanks, 0x70);
    load_banks();
    pass_pointer(kEndingCreditsPalettes, 0x70);
    load_palettes();
    draw_block_list(kEndingCreditsBlocks);
    pass_pointer(kEndingTiles);
    unpack_nibbles();
    pass_pointer(kEndingCreditsMap);
    copy_rows();
    mode7_registers();
    SetM8(1);
    WriteLong8(kObjectSelectReg, kEndingObjectsSmall);
    wram::u8(kMode7Scale) = 0;
    set_mode7(kEndingCreditsFirstZoom, kEndingCreditsCentre, kEndingCreditsCentre);
    clear_scroll();
    SetM8(0);
    wram::u16(kLayerScrollX) = kEndingCreditsScroll;
    t.text() = uint16_t(kEndingCreditsText);
    SetM8(1);
    t.text_bank() = uint8_t(kEndingCreditsText >> 16);
    SetM8(0);
    t.line() = kEndingTextVram;
    t.cursor() = kEndingTextVram;
    insert_task(0xCC0000u | kEndingCastCode);
    SetM8(0);
    t.timer() = kEndingCreditsWaitFrames;
    t.set_code(kEndingCreditsWaitCode);
}

void ending_credits_wait() {
    const EndingTask t(g_cpu->x);
    if (!ticked_out(t.timer())) return;
    insert_task(kFadeTask);
    t.set_code(kEndingTypeCode);
}

// One line of the credits is written into the text layer, a tile at a time; after it, the row two lines on and
// the row at the other end of the layer are wiped. The end of the text starts the zoom.
void ending_credits_type() {
    const EndingTask t(g_cpu->x);
    SetM8(0);
    if (wram::u16(kFrame) & 1) return;
    const uint16_t step = wram::u16(kLayerScrollY);
    wram::u16(kLayerScrollY) = uint16_t(step + 1);
    if (!((step ^ uint16_t(step + 1)) & kEndingTypePeriod)) return;
    core::Vram::set_byte_increment();
    for (;;) {
        const uint8_t c = PeekLong8(uint32_t(t.text_bank()) << 16 | t.text());
        if (c == kEndingNewline) {
            core::Vram::clear_low_bytes(uint16_t((t.cursor() + kEndingRowStep) & kEndingRowMask), kEndingClearBytes);
            core::Vram::clear_low_bytes(uint16_t((t.cursor() + kEndingClearAhead) & kEndingRowMask), kEndingClearBytes);
            SetM8(0);
            const uint16_t next = uint16_t(t.line() + kEndingRowStep);
            t.line() = next;
            t.cursor() = next;
            t.text() = uint16_t(t.text() + 1);
            return;
        }
        if (c == kEndingTextEnd) break;
        uint8_t tile = c == kEndingSpace ? kEndingBlankTile : c;
        if (tile < kEndingFirstLetter) tile = uint8_t(tile + kEndingDigitShift);
        tile = uint8_t(tile + kEndingTileShift);
        core::Vram::seek(uint16_t(t.cursor() & kEndingVramMask));
        core::Vram::write_low_byte(tile);
        t.cursor() = uint16_t(t.cursor() + 1);
        t.text() = uint16_t(t.text() + 1);
    }
    SetM8(0);
    set_mode7(kEndingPlaneZoom, kEndingCentre, kEndingPlaneCentreY);
    wram::u16(kMode7Scale) = kEndingPlaneScale;
    t.zoom() = kEndingPlaneZoom;
    clear_scroll();
    SetM8(0);
    wram::u16(kLayerScrollY) = kEndingPlaneScrollY;
    t.timer() = kEndingCreditsZoomFrames;
    t.set_code(kEndingZoomCode);
}

// The plane zooms in by a step that shrinks as it gets near: 5, 6 below $1E0... of the original's chain.
uint16_t ending_zoom_step(uint16_t zoom) {
    uint16_t z = uint16_t(zoom - 5);
    if (z < 0x1E0) return z;
    z = uint16_t(z - 1);
    if (z < 0x240) return z;
    z = uint16_t(z - 2);
    if (z < 0x2A0) return z;
    z = uint16_t(z - 3);
    if (z < 0x300) return z;
    return uint16_t(z - 0x0C);
}

void ending_credits_zoom() {
    const EndingTask t(g_cpu->x);
    SetM8(0);
    show_zoom(t.zoom());
    t.zoom() = ending_zoom_step(t.zoom());
    if (fading()) return;
    if (!ticked_out(t.timer())) return;
    t.wait() = 0x80;
    t.timer() = kEndingFadeFrames;
    insert_fade_task();
    t.set_code(kEndingZoomFadeCode);
}

void ending_credits_fade() {
    const EndingTask t(g_cpu->x);
    SetM8(0);
    show_zoom(t.zoom());
    t.zoom() = uint16_t(t.zoom() - 4);
    if (!ticked_out(t.timer())) return;
    clear_tasks();
    write_registers();
    t.set_code(kEndingPhotoCode);
}

// Every frame a new sprite; after 48 frames the task is deleted (true: it jumped to the delete).
bool ending_cast_run() {
    const EndingTask t(g_cpu->x);
    insert_task(kEndingCastTask);
    if (!ticked_out(t.wait())) return false;
    scene_task::TaskList::remove(g_cpu->x);
    Ret_RTL();
    return true;
}

// (the first frame's work follows on from the set-up)
bool ending_cast_open() {
    const EndingTask t(g_cpu->x);
    SetM8(0);
    t.wait() = kEndingCastFrames;
    t.set_code(kEndingCastRunCode);
    return ending_cast_run();
}

// A sprite of the shower starts in the middle: a script and a table of speeds picked from the cast, a speed
// picked from the table, a little spread added to the y speed.
void ending_cast_launch() {
    const EndingTask t(g_cpu->x);
    SetM8(0);
    t.sprite_x() = kEndingCastX;
    t.sprite_y() = kEndingCastY;
    const uint32_t entry = kEndingCastTable + kEndingCastEntryBytes * (random_word() & (kEndingCastEntries - 1));
    pass_pointer(wram::rom24(entry));
    anim_start();
    const uint32_t speeds = wram::rom24(entry + 3);
    const uint16_t pick = and16(random_word(), kEndingSpeedPick);
    SetM8(0);
    t.speed_x() = PeekLong16(speeds + pick);
    t.speed_y() = PeekLong16(speeds + pick + 2);
    const uint16_t spread = uint16_t(and16(random_word(), kEndingSpreadMask) - kEndingSpreadCentre);
    t.speed_y() = uint16_t(spread + t.speed_y());
    t.flight_wait() = kEndingCastCounter;
    t.set_code(kEndingFlyCode);
}

bool ending_on_screen(uint16_t at) {
    const uint16_t shifted = uint16_t(at + kEndingOffsetBias);
    return shifted >= kEndingOffLow && shifted < kEndingOffHigh;
}

void ending_cast_fly() {
    const EndingTask t(g_cpu->x);
    SetM8(0);
    menu::TaskPosition(g_cpu->x).move_x(t.speed_x());
    SetM8(0);
    menu::TaskPosition(g_cpu->x).move_y(t.speed_y());
    SetM8(0);
    const uint16_t wait = t.flight_wait();
    if (wait) t.flight_wait() = uint16_t(wait - 1);
    else draw_frame();
    SetM8(0);
    if (!ending_on_screen(t.sprite_x()) || !ending_on_screen(t.sprite_y())) ending_cast_launch();
}

void ending_photo_open() {
    const EndingTask t(g_cpu->x);
    CallLong(kScreenOff);
    SetM8(1);
    WriteLong8(kObjectSelectReg, kEndingObjectsBig);
    pass_pointer(kEndingLastBanks, 0x70);
    load_banks();
    pass_pointer(kEndingLastPalettes, 0x70);
    load_palettes();
    draw_block_list(kEndingLastBlocks);
    clear_scroll();
    insert_task(kFadeTask);
    SetM8(0);
    t.wait() = kEndingPhotoFrames;
    insert_task(kEndingCastMarkTask);
    t.set_code(kEndingPhotoHoldCode);
}

void ending_photo_hold() {
    const EndingTask t(g_cpu->x);
    if (fading()) return;
    if (!ticked_out(t.wait())) return;
    t.wait() = kEndingFadeFrames;
    insert_fade_task();
    t.set_code(kEndingPhotoFadeCode);
}

void ending_photo_fade() {
    const EndingTask t(g_cpu->x);
    if (!ticked_out(t.wait())) return;
    clear_tasks();
    t.set_code(kEndingEpilogueCode);
}

void ending_epilogue_open() {
    const EndingTask t(g_cpu->x);
    CallLong(kScreenOff);
    write_registers();
    pass_pointer(kEndingEpilogueBanks, 0x70);
    load_banks();
    pass_pointer(kEndingEpiloguePalettes, 0x70);
    load_palettes();
    draw_block_list(kEndingEpilogueBlocks);
    clear_scroll();
    insert_task(kFadeTask);
    SetM8(0);
    t.scroll_left() = kEndingEpilogueScroll;
    t.unused_wait() = kEndingEpilogueSecond;
    t.set_code(kEndingScrollCode);
}

void ending_epilogue() {
    const EndingTask t(g_cpu->x);
    SetM8(0);
    const uint16_t left = t.scroll_left();
    if (!left) return;
    wram::u16(kLayerScrollY) = uint16_t(wram::u16(kLayerScrollY) + 1);
    t.scroll_left() = uint16_t(left - 1);
}

void ending_mark_open() {
    const EndingTask t(g_cpu->x);
    pass_pointer(kEndingMarkScript);
    anim_start();
    SetM8(0);
    t.sprite_x() = kEndingMarkX;
    t.sprite_y() = kEndingMarkY;
    SetM8(1);
    t.sprite_flags() = kEndingMarkLook;
    t.set_code(kEndingMarkRunCode);
}

void ending_mark() {
    const EndingTask t(g_cpu->x);
    SetM8(0);
    if (!(wram::u16(kFrame) & kEndingMarkPeriodMask)) t.sprite_y() = uint16_t(t.sprite_y() + 1);
    draw_frame();
}

}  // namespace

extern "C" void Scenes_BackdropScroll(void) { backdrop_scroll(); Ret_RTL(); }
#define ENDING_TASK(name, fn) extern "C" void name(void) { fn(); Ret_RTL(); }
ENDING_TASK(Scenes_EndingOpen, ending_open)
ENDING_TASK(Scenes_EndingPictureHold, ending_picture_hold)
ENDING_TASK(Scenes_EndingPictureShimmer, ending_picture_shimmer)
ENDING_TASK(Scenes_EndingWheelOpen, ending_wheel_open)
ENDING_TASK(Scenes_EndingEmblemOpen, ending_emblem_open)
ENDING_TASK(Scenes_EndingEmblem, ending_emblem)
ENDING_TASK(Scenes_EndingWheelSpin, ending_wheel_spin)
ENDING_TASK(Scenes_EndingWheelFade, ending_wheel_fade)
ENDING_TASK(Scenes_EndingCreditsOpen, ending_credits_open)
ENDING_TASK(Scenes_EndingCreditsWait, ending_credits_wait)
ENDING_TASK(Scenes_EndingCreditsType, ending_credits_type)
ENDING_TASK(Scenes_EndingCreditsZoom, ending_credits_zoom)
ENDING_TASK(Scenes_EndingCreditsFade, ending_credits_fade)
extern "C" void Scenes_EndingCastOpen(void) { if (!ending_cast_open()) Ret_RTL(); }
extern "C" void Scenes_EndingCast(void) { if (!ending_cast_run()) Ret_RTL(); }
ENDING_TASK(Scenes_EndingCastLaunch, ending_cast_launch)
ENDING_TASK(Scenes_EndingCastFly, ending_cast_fly)
ENDING_TASK(Scenes_EndingPhotoOpen, ending_photo_open)
ENDING_TASK(Scenes_EndingPhotoHold, ending_photo_hold)
ENDING_TASK(Scenes_EndingPhotoFade, ending_photo_fade)
ENDING_TASK(Scenes_EndingEpilogueOpen, ending_epilogue_open)
ENDING_TASK(Scenes_EndingEpilogue, ending_epilogue)
ENDING_TASK(Scenes_EndingMarkOpen, ending_mark_open)
ENDING_TASK(Scenes_EndingMark, ending_mark)
