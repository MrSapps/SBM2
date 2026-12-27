// The ending's pictures. The last story picture with its colours shimmering, and after the credits a last picture
// (the photo) and an epilogue picture that scrolls away.
#include "ending.hpp"
#include "screens.hpp"
#include "palette_fades.hpp"
#include "scene.hpp"
#include "scene_graphics.hpp"
#include "screen.hpp"
#include "scene_plane.hpp"
#include "scene_screen.hpp"
#include "scene_tasks.hpp"
#include "story_map.hpp"
#include "data.hpp"

namespace {

using scene::Task;

// The steps that others go on to.
void hold(Task t), shimmer(Task t), mark_open(Task t), photo_hold(Task t), photo_fade(Task t);
void epilogue_open(Task t), epilogue(Task t), mark(Task t);

constexpr scene::Graphics kStoryPicture = {data::Name::SceneBanksStory, data::Name::ScenePalettesStory, data::Name::SceneBlocksStory};
constexpr scene::Graphics kPhoto = {data::Name::SceneBanksPhoto, data::Name::ScenePalettesPhoto, data::Name::SceneBlocksPhoto};
constexpr scene::Graphics kEpilogue = {data::Name::SceneBanksTie, data::Name::ScenePalettesTie, data::Name::SceneBlocksEpilogue};

// The picture's colours fade to a second set and back, in the palette slot 5.
constexpr uint8_t kShimmerSlot = 5;
constexpr data::Ref kShimmerTo = data::Name::DarkColours, kShimmerBack = data::Name::EndingPicturesShimmerBack;
constexpr uint8_t kShimmerSpeed = 7, kShimmerBackSpeed = 4;
constexpr uint16_t kHoldFrames = 0x40, kShimmerFrames = 0xA0, kFadeFrames = 0x20;

void open(Task t) {
    t.start(story_map::last_castle_burns);
    scene_screen::turn_off();
    scene::load_graphics(kStoryPicture);
    t.start(scene::fade_in);
    t->wait = kHoldFrames;
    t.go_on(hold);
}

void hold(Task t) {
    story_map::scroll_sky();
    if (scene::fading() || !t.waited()) return;
    palette_fades::start(kShimmerSlot, kShimmerTo, kShimmerSpeed);
    t->wait = kShimmerFrames;
    t.go_on(shimmer);
}

void shimmer(Task t) {
    story_map::scroll_sky();
    if (!t.waited()) return;
    palette_fades::start(kShimmerSlot, kShimmerBack, kShimmerBackSpeed);
    t->wait = kFadeFrames;
    t.start(scene::fade_out);
    t.go_on(screens::ending_wheel);
}

// ---- after the credits ----

constexpr uint16_t kPhotoFrames = 0x100;

void photo_open(Task t) {
    scene_screen::turn_off();
    scene_plane::set_sprites(true);
    scene::load_graphics(kPhoto);
    t.start(scene::fade_in);
    t->wait = kPhotoFrames;
    t.start(mark_open);
    t.go_on(photo_hold);
}

void photo_hold(Task t) {
    if (scene::fading() || !t.waited()) return;
    t->wait = kFadeFrames;
    t.start(scene::fade_out);
    t.go_on(photo_fade);
}

void photo_fade(Task t) {
    if (!t.waited()) return;
    scene_task::TaskList::clear();
    t.go_on(epilogue_open);
}

// The epilogue scrolls a line a frame for 256 frames.
constexpr uint16_t kScrollLength = 0x100;

void epilogue_open(Task t) {
    scene_screen::turn_off();
    core::Screen::set_up_scene();
    scene::load_graphics(kEpilogue);
    t.start(scene::fade_in);
    t->wait = kScrollLength;
    t.go_on(epilogue);
}

void epilogue(Task t) {
    if (!t->wait) return;
    g_state->scene.scroll1_y += 1;
    --t->wait;
}

// ---- the mark ----

constexpr data::Ref kMarkScript = data::Name::EndingPicturesMarkScript;
constexpr uint16_t kMarkX = 0x80, kMarkY = 0x20, kSinkPeriodMask = 3;
constexpr uint8_t kMarkLook = 0x20;

void mark_open(Task t) {
    t.show(kMarkScript);
    t.place(kMarkX, kMarkY);
    t->look = kMarkLook;
    t.go_on(mark);
}

void mark(Task t) {
    if (!(scene::frame_count() & kSinkPeriodMask)) t->y += 1;
    t.draw();
}

}  // namespace

void screens::ending(Task t) { open(t); }
void screens::ending_photo(Task t) { photo_open(t); }
