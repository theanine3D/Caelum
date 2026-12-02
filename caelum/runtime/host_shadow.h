/* host_shadow - the readable core checked against the running game (PSO_SHADOW=1); see host_shadow.c. */
#ifndef HOST_SHADOW_H
#define HOST_SHADOW_H

#include "core/cpu.h"

int host_shadow_on(void);
/* a cross-chunk call the shadow checks watch (the real body runs afterwards as usual) */
void host_shadow_call(CPUState* ctx, u32 address, unsigned long long frame);
/* once per pad frame: settle the predictions made during the frame */
void host_shadow_frame(CPUState* ctx);
/* end of the run: totals */
void host_shadow_report(void);

#endif
