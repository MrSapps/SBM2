// The ending's pictures (CC:37B5-38E2, CC:400C-41D4). The last story picture with its colours shimmering, and after the
// credits a last picture (the photo) and an epilogue picture that scrolls away.
//   CC:37CB open  CC:3843 hold  CC:388F shimmer           the story picture
//   CC:400C photo open  CC:408C hold  CC:40CF fade         the photo, 256 frames
//   CC:40F3 epilogue open  CC:4165 epilogue                the epilogue picture, scrolling for 256 frames
//   CC:4181 mark open  CC:41BC mark                        the sprite that sinks a pixel every fourth frame
#include "ending_codes.hpp"
#include "palette_fades.hpp"
#include "scene.hpp"
#include "scene_graphics.hpp"
#include "scene_plane.hpp"
#include "scene_screen.hpp"
#include "scene_tasks.hpp"
#include "story_map.hpp"

namespace {

using scene::Task;

namespace code {
constexpr uint16_t kHold = 0x3843, kShimmer = 0x388F, kPhotoHold = 0x408C, kPhotoFade = 0x40CF, kEpilogue = 0x40F3,
                   kScroll = 0x4165, kMark = 0x4181, kMarkRun = 0x41BC;
}  // namespace code

constexpr scene::Graphics kStoryPicture = {0xCC70FD, 0xCC7069, 0xCC7024};
constexpr scene::Graphics kPhoto = {0xCC7223, 0xCC71F3, 0xCC71E3};
constexpr scene::Graphics kEpilogue = {0xCC6F2C, 0xCC6EFC, 0xCC48DF};
constexpr uint32_t kLayerScrollY = 0x7F4024;

// The picture's colours fade to a second set and back, in the palette slot 5.
constexpr uint8_t kShimmerSlot = 5;
constexpr uint32_t kShimmerTo = 0xCCCCBE, kShimmerBack = 0xC2F12F;
constexpr uint8_t kShimmerSpeed = 7, kShimmerBackSpeed = 4;
constexpr uint16_t kHoldFrames = 0x40, kShimmerFrames = 0xA0, kFadeFrames = 0x20;
constexpr uint16_t kFadeTimer = 0x22;     // (a second wait of the screen's task)

void open(Task t) {
    t.start(ending::code::kPicture);
    scene_screen::turn_off();
    scene::load_graphics(kStoryPicture);
    t.start(scene::kFadeIn);
    t.u16(Task::Wait) = kHoldFrames;
    t.go_on_at(code::kHold);
}

void hold(Task t) {
    story_map::scroll_sky();
    if (scene::fading() || !t.waited()) return;
    palette_fades::start(kShimmerSlot, kShimmerTo, kShimmerSpeed);
    t.u16(Task::Wait) = kShimmerFrames;
    t.go_on_at(code::kShimmer);
}

void shimmer(Task t) {
    story_map::scroll_sky();
    if (!t.waited()) return;
    palette_fades::start(kShimmerSlot, kShimmerBack, kShimmerBackSpeed);
    t.u16(kFadeTimer) = kFadeFrames;
    t.start(scene::kFadeOut);
    t.go_on_at(ending::code::kWheel);
}

// ---- after the credits ----

constexpr uint16_t kPhotoFrames = 0x100;

void photo_open(Task t) {
    scene_screen::turn_off();
    scene_plane::set_sprite_sizes(ending::kBigObjects);
    scene::load_graphics(kPhoto);
    t.start(scene::kFadeIn);
    t.u16(Task::Wait) = kPhotoFrames;
    t.start(code::kMark);
    t.go_on_at(code::kPhotoHold);
}

void photo_hold(Task t) {
    if (scene::fading() || !t.waited()) return;
    t.u16(Task::Wait) = kFadeFrames;
    t.start(scene::kFadeOut);
    t.go_on_at(code::kPhotoFade);
}

void photo_fade(Task t) {
    if (!t.waited()) return;
    scene_task::TaskList::clear();
    t.go_on_at(code::kEpilogue);
}

// The epilogue scrolls a line a frame for 256 frames (the record also keeps 512, which nothing reads).
constexpr uint16_t kScrollSteps = 0x24, kUnread = 0x26, kScrollLength = 0x100, kUnreadLength = 0x200;

void epilogue_open(Task t) {
    scene_screen::turn_off();
    scene_graphics::Loader::write_registers();
    scene::load_graphics(kEpilogue);
    t.start(scene::kFadeIn);
    t.u16(kScrollSteps) = kScrollLength;
    t.u16(kUnread) = kUnreadLength;
    t.go_on_at(code::kScroll);
}

void epilogue(Task t) {
    if (!t.u16(kScrollSteps)) return;
    wram::u16(kLayerScrollY) += 1;
    t.u16(kScrollSteps) -= 1;
}

// ---- the mark ----

constexpr uint32_t kMarkScript = 0xC77892;
constexpr uint16_t kMarkX = 0x80, kMarkY = 0x20, kSinkPeriodMask = 3;
constexpr uint8_t kMarkLook = 0x20;

void mark_open(Task t) {
    t.show(kMarkScript);
    t.place(kMarkX, kMarkY);
    t.u8(Task::Flags) = kMarkLook;
    t.go_on_at(code::kMarkRun);
}

void mark(Task t) {
    if (!(scene::frame_count() & kSinkPeriodMask)) t.u16(Task::Y) += 1;
    t.draw();
}

}  // namespace

extern "C" {
void Scenes_BackdropScroll(void) { scene::run([](Task) { story_map::scroll_sky(); }); }
void Scenes_EndingOpen(void) { scene::run(open); }
void Scenes_EndingPictureHold(void) { scene::run(hold); }
void Scenes_EndingPictureShimmer(void) { scene::run(shimmer); }
void Scenes_EndingPhotoOpen(void) { scene::run(photo_open); }
void Scenes_EndingPhotoHold(void) { scene::run(photo_hold); }
void Scenes_EndingPhotoFade(void) { scene::run(photo_fade); }
void Scenes_EndingEpilogueOpen(void) { scene::run(epilogue_open); }
void Scenes_EndingEpilogue(void) { scene::run(epilogue); }
void Scenes_EndingMarkOpen(void) { scene::run(mark_open); }
void Scenes_EndingMark(void) { scene::run(mark); }
}
