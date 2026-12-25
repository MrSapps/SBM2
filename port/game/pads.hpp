// The control pads (docs/restructure-plan.md, "Core module plan"): five pads (two ports, a multitap
// on the second), read once a frame, and what each player gets of its pad.
//
// Replaces C0:1602 with C0:1797, C0:1862, CC:96BB, C0:1625, C0:167C, C0:16D3 and C0:172A.
#pragma once
#include <cstdint>

namespace core {

class Pads {
public:
    // C0:1602  Reads the pads and hands them to the players.
    static void update();

private:
    static void read();
    static void look_for_multitap();
    static void apply_script();
    static void give_to_player(int n);
};

}  // namespace core
