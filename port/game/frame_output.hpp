// The end of a frame: what the logic made ready goes into the picture, and the next sound starts.
#pragma once

namespace core {

class FrameOutput {
public:
    // Turns the screen off, sends what the frame's logic made ready, turns the screen back on and starts the
    // next sound. While the game loads the screen stays off and nothing is sent. Counts the frame.
    static void run();

private:
    // The logic is done: sprites, colours, then the tiles and texts of a stage or a battle.
    static void send_frame();
    // The logic needs another frame: a scene still gets its colours, the play field keeps its picture.
    static void repeat_frame();
    static void upload_stage();
    static void upload_battle();
};

}  // namespace core
