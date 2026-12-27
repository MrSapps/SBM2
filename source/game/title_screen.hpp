// The title screen: its own task (opening, settling, the menu, the choice) and, in title_sprites.cpp, the tasks of
// its logo, background and cursor.
#pragma once
#include <cstdint>

#include "scene_record.hpp"

namespace title_screen {

using scene::Task;

enum Row : uint16_t { NormalGame = 0, Battle = 1, Password = 2 };

// What the screen's own task does a frame after the title has opened, and after it has settled.
void opened(uint16_t task);
void credits_shown(uint16_t task);

bool menu_is_open();
// The row the cursor is on.
uint16_t row();

// ---- its sprites ----

constexpr unsigned kSprites = 8;
extern const TaskRecord::State kStartSprites[kSprites];
// The cursor: it waits for the menu, comes, follows the row, and flashes once a row is chosen.
void cursor_waits(Task t), cursor_comes(Task t), cursor_follows(Task t), cursor_flashes(Task t);

}  // namespace title_screen
