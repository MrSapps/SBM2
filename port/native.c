/* Native frame driver (docs/native-plan.md, "Native mode").
 *
 * One logic frame = run from the exit of one NMI wait loop to the exit of the next. Hooks at the
 * current PC are called directly (hook_exec); the wait loop's own instructions, the NMI entry and
 * anything not hooked go through snes_step, so that the frame-step NMI/pad bookkeeping of snes.c
 * stays the single place that decides where a frame ends. With hook_strict() on, every
 * instruction that reaches the interpreter outside a wait loop is counted (or aborts the run),
 * which is the measure of how far the game is from running without the interpreter. */
#include <stdio.h>
#include "hook.h"
#include "native.h"

int native_run_frame(Snes *s)
{
    long n = 0;
    do {
        if (!hook_exec(s)) snes_step(s);
        if (++n > 50000000) return -1;
        uint32_t pc = (uint32_t)s->cpu.pb << 16 | s->cpu.pc;
        if (s->wait_at[pc & 0xFFFF] && snes_wait_point(s, pc) == WAIT_EXIT) return 0;
    } while (1);
}
