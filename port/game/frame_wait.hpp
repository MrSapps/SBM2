// Waiting for the next frame in the middle of a routine.
//
// The machine is copied at every frame boundary (the bot looks ahead by running copies), so a
// routine must hold no C++ state while it waits: it returns, and its hook runs again at the exit of
// the wait. The original's wait is a loop on NmiCount,
//
//     phx, pha, ldx #1, [loop:] lda NmiCount, [compare:] cmp NmiCount, beq compare, [exit:] dex, ...
//
// of which loop, compare and beq are left to the frame driver (a frame's NMI can come at either of the
// first two, and a pad log says at which). A routine that waits is written as
//
//     switch (g_entry_pc) {
//     default:       ...  begin_frame_wait(loop);  return;
//     case exit:     end_frame_wait();  ...
//     }
//
// with a hook row at its entry and at each exit. Between the two, A and X are on the game's stack
// like the original's.
#pragma once
#include "wram.hpp"

namespace core {

inline void push16(uint16_t v) { Push8(uint8_t(v >> 8)); Push8(uint8_t(v)); }
inline uint16_t pull16() { const uint8_t low = Pull8(); return uint16_t(low | Pull8() << 8); }

inline void begin_frame_wait(uint32_t loop) {
    SetM8(0);
    SetX8(0);
    push16(g_cpu->x);
    push16(g_cpu->a);
    g_cpu->x = 1;
    SetNZ16(g_cpu->x);
    JumpLong(loop);
}

inline void end_frame_wait() {
    g_cpu->a = pull16();
    g_cpu->x = pull16();
    SetNZ16(g_cpu->x);
}

// Logic that takes longer than a frame has the vertical blank come in between (nmi.cpp: it then repeats the
// picture, or while loading only counts). A step written in C++ runs in one go, so it says where: when it has
// changed what the vertical blank looks at (LogicDone, NmiOff), and after the pads are read.
inline void take_interrupts() {
    constexpr uint32_t kDoNothing = 0xC100BD, kBack = 0x7FFFFF;   // (a routine that only returns; no code is at kBack)
    CallLongC(kDoNothing, kBack);
}

}  // namespace core
