/* Native frame driver, see native.c. */
#ifndef NATIVE_H
#define NATIVE_H
#include "snes.h"

/* Runs s to the exit of its next NMI wait loop, calling hooks directly. 0 on success, -1 if the
 * frame never ended. */
int native_run_frame(Snes *s);

#endif
