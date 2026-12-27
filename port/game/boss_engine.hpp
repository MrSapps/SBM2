// The boss engine. The first record is the boss (or what controls it), the rest are the parts, shots and flashes
// it makes, linked in the order they run; each does what its state says.
//
// Replaces CC:EAC4, EB31, EC05, EC40, EC7B, EB8F, EBCA, E70A, E2AF, A247, E3E1, E446, 2722.
#pragma once
#include <cstdint>

#include "wram.hpp"

namespace boss_shared { struct TileBlock; }

class BossEngine {
public:
    enum class Kind : uint8_t {
        Bouncer,  // C:B33F  the 3-8 boss
        Robot,    // C:BE05  the 4-8 arena
        Final,    // C:C63D  the 5-8 final boss
        Sun,      // C:97F0  the 1-8 sun
        Dropper,  // C:A9EE  the 2-8 boss
    };
    // C:EC05 / EC40 / EC7B / EB8F / EBCA
    static void start(Kind boss);
    // C:EB31  All records free; the list's two end records (they do nothing) linked.
    static void reset();
    static bool running() { return g_state->boss.records[0].state; }
    static void stop() { g_state->boss.records[0].state = nullptr; }

    // The first record that nothing uses, or kMostBossRecords; and into the list with one, by its priority.
    static uint16_t free_place();
    static void insert(uint16_t place);
    // C:E70A  Takes one out of the list.
    static void remove(uint16_t place);

    // C:EAC4  A frame of the boss and all it has made, one record after the other. A record may wait for frames (a
    // setup does): then the list goes on after it when it is done.
    static void run_frame();
    static void run_after(uint16_t place);
    // ... with the setup of a boss.
    static void go_on_setting_up(uint16_t place);

    // C:2722  The stage is over: player 1 gets back the hearts it had when the boss was beaten.
    static void end_invulnerability();

    // The picture behind the boss's sprites, 15 rows of 32 words of the third layer's map, cleared (C:A247)
    // and sent up in the NMI of every frame with a boss (C:E2AF).
    static void clear_picture();
    static void upload_picture();

    // C:E3E1  A block of 32 tiles to the video memory, at the end of the frame: this one waits for it.
    static void upload_tiles(const boss_shared::TileBlock &block);
    static void send_tiles(uint16_t video);

private:
    static bool begin_frame();
    static void end_frame();
    static void run(uint16_t place);
};
