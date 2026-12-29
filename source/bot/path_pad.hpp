/* P1's closed-loop path controller: which way to press now to walk a path. */
#pragma once
#include <cstdint>
#include <cstdlib>

#include "readings.hpp"

namespace sbm2 {

enum { PP_UP = 0x0800, PP_DOWN = 0x0400, PP_LEFT = 0x0200, PP_RIGHT = 0x0100 };
/* A waypoint's x may carry PP_HOLD (planner kJumpHold): the jump's flight
 * there keeps the way held (it lands 4 cells on, not 3). */
enum { PP_HOLD = 0x4000 };
/* PP_RIDE (planner kRideEnd): where a ride lets P1 off. Riding
 * (docs/mechanics.md 5b) nothing is pressed (a press steps off) and the
 * path skips to that waypoint; with none ahead the path is over (the ride
 * goes where it goes: the agent learns where). */
enum { PP_RIDE = 0x2000, PP_ON = 0x0800 };  /* PP_ON with it (kRideOn): the path goes on at once */
/* PP_LANE (planner kLaneEnd): the far end of a world 4 platform lane
 * (docs/mechanics.md 7). Held toward it from the near end, P1 boards the
 * platform when it waits there, rides it (back and forth) and steps off
 * when it waits by the far end: press only that way, by the lane and on
 * the platform, never the other axis. */
enum { PP_LANE = 0x1000 };
#define PP_X(wp, i) ((wp)[2 * (i)] & ~(PP_HOLD | PP_RIDE | PP_ON | PP_LANE))

/* P1 on a spring pad: held there it is not dead (docs/mechanics.md 5). */
inline bool onSpringPad(const GameState &g)
{
    constexpr uint8_t kSpringPad = 0x4C;
    const Pixels at = playerAt(g);
    const int c = uint16_t(at.x) / 16, r = uint16_t(at.y) / 16;
    return c < kFieldSize && r < kFieldSize && tileAt(g, c, r) == kSpringPad;
}

/* The path controller (waypoints are
 * world pixels, cell * 16 + 8, so a scrolling stage doesn't move them): skip
 * waypoints reached (within 1 px), then press toward the next one along
 * the axis with the larger distance (Down/Up on a tie); 0 once at the end.
 * No closer to the waypoint for 12 frames: within 4 px it counts as
 * reached, else the other axis for a while. (1-2, off the stairs: P1 rests
 * at y 86 in (6,5), centre (104,88); Down slides it left onto the stairs,
 * Right brings it back, forever. Up, to the next waypoint, goes.) */
inline uint16_t pathPad(const GameState &g, const int16_t *wp, int n, int *at, int *mem)
{
    const ObjectRecord &p1 = playerOne(g);
    const int x = uint16_t(playerAt(g).x), y = uint16_t(playerAt(g).y);
    /* The start cell's centre is only there to line P1 up for its turn: if
     * the first leg runs along the axis P1 is already lined up on, go
     * straight (back to the centre first is a step the wrong way when P1
     * sits off it toward the next cell: 2-8, a drop dodge walked up into
     * the blast's row). */
    if (*at == 0 && n >= 2 && ((PP_X(wp, 1) == PP_X(wp, 0) && abs(x - PP_X(wp, 0)) <= 1 && wp[3] != wp[1]) ||
                               (wp[3] == wp[1] && abs(y - wp[1]) <= 1 && PP_X(wp, 1) != PP_X(wp, 0))))
        *at = 1;
    const int lock = p1.status;
    int air = (lock & 0xF801) == 0x1801;
    /* (in a jump's flight, passing a waypoint is no arrival: 3-6, the arc
     * from (5,24) crossed the (5,21) pad's centre, the next jump's hold
     * started early and carried P1 on into the water) */
    while (!air && *at < n && abs(PP_X(wp, *at) - x) <= 1 && abs(wp[2 * *at + 1] - y) <= 1) (*at)++;
    if (*at >= n) return 0;
    /* (a jump pad object's throw sets the bit too, but locks P1: not a ride) */
    /* (and just off one: the bit is still set on the far end's cell, 4-2:
     * stood on (16,9) for 4000 frames, the path read as over) */
    int lane = (wp[2 * *at] & PP_LANE) != 0 || (*at > 0 && (wp[2 * (*at - 1)] & PP_LANE));
    /* (let off a ride the bit is set a while longer: the path goes on. 3-5:
     * read as over, the bomb for the panel went down where the ride ended) */
    const int landed = *at > 0 && (wp[2 * (*at - 1)] & PP_ON);
    if ((p1.mode & 0x8000) && !(lock & 1) && !lane && !landed) {
        int k = *at;
        while (k < n && !(wp[2 * k] & PP_RIDE)) k++;
        *at = k;
        if (mem) mem[1] = 0, mem[2] = -1;
        return 0;
    }
    /* thrown by a spring pad (status 0x1801 in the air): let go, so it lands
     * 3 cells on (docs/mechanics.md 5), unless the waypoint says hold (4) */
    if (air && !(wp[2 * *at] & PP_HOLD)) return 0;
    /* held by a pad (0x0801): P1 can't move, and the way held when it lets
     * go is the jump: aim past waypoints in P1's own cell (3-2: landed on
     * the (13,7) pad 2 px below its centre, Down to line up was the jump) */
    int held = (lock & 0xF801) == 0x0801;
    if (held)
        while (*at + 1 < n && PP_X(wp, *at) / 16 == x / 16 && wp[2 * *at + 1] / 16 == y / 16) (*at)++;
    int dx = PP_X(wp, *at) - x, dy = wp[2 * *at + 1] - y;
    if (lane && (abs(dx) <= 4 || abs(dy) <= 4)) {
        if (mem) mem[1] = 0, mem[2] = -1;
        if (abs(dx) > abs(dy)) return dx > 0 ? PP_RIGHT : PP_LEFT;
        return dy > 0 ? PP_DOWN : PP_UP;
    }
    if (mem) {  /* mem: best distance, frames since it got better, waypoint index */
        int d = abs(dx) + abs(dy);
        /* (held, no progress is no sign of being stuck: the other axis
         * there would be the jump, 3-2's (13,7) pad went Down) */
        if (mem[2] != *at || d < mem[0] || held || air) mem[0] = d, mem[1] = 0, mem[2] = *at;
        else mem[1]++;
        if (mem[1] >= 12 && abs(dx) <= 4 && abs(dy) <= 4 && *at + 1 < n) {
            (*at)++;
            dx = PP_X(wp, *at) - x, dy = wp[2 * *at + 1] - y;
            mem[0] = abs(dx) + abs(dy), mem[1] = 0, mem[2] = *at;
        }
    }
    int horiz = abs(dx) > abs(dy);
    if (mem && mem[1] >= 12 && (horiz ? dy : dx) != 0 && (mem[1] / 12) % 2 == 1) horiz = !horiz;
    if (horiz) return dx > 0 ? PP_RIGHT : PP_LEFT;
    return dy > 0 ? PP_DOWN : PP_UP;
}

}  // namespace sbm2
