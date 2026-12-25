// The vertical blank: what the game sends to the picture chip between two frames.
//
// Replaces 00:FD84 (the NMI handler) with C0:FE20 (the uploads of a stage) and C0:FDEF (of a battle), and
// 00:FD83, the return of the interrupts the game does not use.
#pragma once

namespace core {

class VerticalBlank {
public:
    // Turns the screen off, sends what the frame's logic made ready, turns the screen back on and feeds the
    // sound chip. While the game loads (NmiOff) the screen stays off and nothing is sent. Counts the frame.
    static void run();

private:
    // The logic is done: sprites, colours, then the uploads of a stage or a battle.
    static void send_frame();
    // The logic needs another frame: a scene still gets its colours, the play field keeps its picture.
    static void repeat_frame();
    static void upload_stage();
    static void upload_battle();
};

}  // namespace core

extern "C" {
void Nmi_Handler(void);        // 00:FD84
void Nmi_UnusedVector(void);   // 00:FD83
}
