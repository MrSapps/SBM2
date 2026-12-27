// The frame's uploads: what the game sends to the picture chip between two frames.
#pragma once

namespace core {

class VerticalBlank {
public:
    // Turns the screen off, sends what the frame's logic made ready, turns the screen back on and feeds the
    // sound chip. While the game loads the screen stays off and nothing is sent. Counts the frame.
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
