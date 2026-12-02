#ifndef PSO_RECOMP_HOST_CARD_H
#define PSO_RECOMP_HOST_CARD_H

#include "core/cpu.h"

/* opt-in host memory card (PSO_HOST_CARD=<dir>); returns true when the call
 * at `address` (a CARD SDK entry point) was satisfied in C */
bool host_card_call(CPUState* ctx, u32 address);

/* Converts a card folder of the earlier layout (index.txt + <name>.dat + <name>.stat) to .gci files (Dolphin's card
 * format), in place; the old files go to <dir>/legacy_format. disc_id = the disc's six-character id (e.g. GPSE8P;
 * NULL = from PSO_DISC_ID / the disc image). Returns the number of files converted (0 when there was nothing). */
int host_card_convert_legacy(const char* dir, const char* disc_id);

/* copy the host card directory (every .gci file) to `dst` (created); called when a
 * save state is written, so <snapshot>.card matches the snapshot RAM (a copy taken when the
 * run ends may hold later saves: session 27, Hero ch.16) - returns false if no card */
bool host_card_snapshot_copy(const char* dst);

#endif
