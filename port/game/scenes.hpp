// The scenes (title, menus, password, battle setup; the CC bank) as classes over their WRAM state
// (docs/restructure-plan.md). The menus' input is in menu_input.hpp.
#pragma once
#include <cstdint>

// Hook adapters.
extern "C" {
void Scenes_StageSelectOpen(void), Scenes_StageSelectChoose(void), Scenes_StageSelectConfirm(void);
void Scenes_StageSelectFlash(void), Scenes_StageSelectLeave(void), Scenes_StageSelectArrowsAppear(void);
void Scenes_StageSelectArrows(void), Scenes_DrawAnimFrame(void), Scenes_Return(void);
void Scenes_ArrowAStart(void), Scenes_ArrowAShown(void), Scenes_ArrowBStart(void), Scenes_ArrowBShown(void);        // CC:1926, the result goes to $7F0030 + X
}
