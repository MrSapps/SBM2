// An enemy that is stunned, and the partner it was linked to (docs/restructure-plan.md, batch C).
//
// Replaces C1:29E0 and 29EF (the stun) and C1:2A3F (the partner struck down).
#pragma once

namespace enemy {

class Stun {
public:
    // C1:29EF  The current object ([$6A]) flashes for a while, stands in its stunned animation, and is
    // given no animation time.
    static void begin();
    // C1:29E0  The same, and the bit that says it has a partner is cleared.
    static void begin_and_unlink();
    // C1:2A3F  The partner (the object the word at +$62 points to) stops, dies and is left as a downed mount.
    static void strike_partner();
};

}  // namespace enemy

// Hook-table adapters (game.c).
extern "C" {
void EnemyStun_Begin(void);
void EnemyStun_BeginUnlink(void);
void EnemyStun_StrikePartner(void);
}
