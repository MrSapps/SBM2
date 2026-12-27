// The stage's camera: it follows player 1 across the screen, a stage of world 5 drifts, and the sub-pixel
// offset follows the steps taken (docs/restructure-plan.md, batch C).
#pragma once

namespace stage {

class Camera {
public:
    // Both axes follow player 1, unless the camera is frozen.
    static void follow();
    // One axis: when the player has gone past the inner part of the screen (x or y of 0xA1 and
    // more, or below 0x60) the stage origin moves with it, as far as its limits allow, and the player is put back.
    static void follow_x();
    static void follow_y();
    // The stages of world 5 (but the last) push the sub-pixel offset on by half a pixel a frame.
    static void drift();
    // The sub-pixel offset moves by the step this frame's following took, in its direction.
    static void apply_step();
};

}  // namespace stage
