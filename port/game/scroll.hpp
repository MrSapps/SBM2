// The stage's camera: it follows player 1 across the screen, a stage of world 5 drifts, and the sub-pixel
// offset follows the steps taken (docs/restructure-plan.md, batch C).
//
// Replaces C1:368C (ScrollUpdate), 36A3 (x), 3733 (y), 37EF (ScrollDrift) and 3830 (ScrollSubPixel).
#pragma once

namespace stage {

class Camera {
public:
    // C1:368C  Both axes follow player 1, unless the camera is frozen ($7E5DE8).
    static void follow();
    // C1:36A3 / 3733  One axis: when the player has gone past the inner part of the screen (x or y of $A1 and
    // more, or below $60) the stage origin moves with it, as far as its limits allow, and the player is put back.
    static void follow_x();
    static void follow_y();
    // C1:37EF  The stages of world 5 (but the last) push the sub-pixel offset on by half a pixel a frame.
    static void drift();
    // C1:3830  The sub-pixel offset moves by the step this frame's following took, in its direction.
    static void apply_step();
};

}  // namespace stage

// Hook-table adapters (game.c).
extern "C" {
void Camera_Follow(void);
void Camera_FollowX(void);
void Camera_FollowY(void);
void Camera_Drift(void);
void Camera_ApplyStep(void);
}
