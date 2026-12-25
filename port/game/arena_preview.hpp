// The arena select's picture of the arena, which changes with the count (CC:6295-6489).
#pragma once
#include <cstdint>

namespace arena_preview {

constexpr uint16_t kChange = 0x6295;   // the code that starts the change

// Where the preview's scroll goes for arena `arena`: its place in the table (CC:6523) and `base` more (the select's
// own look is $3E0, the change's $3E8).
void aim_scroll(uint16_t arena, uint16_t base);

}  // namespace arena_preview

// The tasks (scene.hpp).
extern "C" {
void Scenes_PreviewChange(void);      // CC:6295
void Scenes_PreviewBlur(void);        // CC:62BF
void Scenes_PreviewUpload(void);      // CC:6360, and CC:637C where its wait ends
void Scenes_PreviewPalette(void);     // CC:63C9
void Scenes_PreviewScroll(void);      // CC:6401
void Scenes_PreviewSharpen(void);     // CC:6449
}
