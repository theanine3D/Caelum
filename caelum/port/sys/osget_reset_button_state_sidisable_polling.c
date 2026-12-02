/* hw1 - the per-frame hardware entry points of the Dolphin SDK, host-native (pso_ep3_hw_sdk_boundary.md step 1,
 * the user's "middle ground", 2026-11-22).
 *
 * These SDK functions run every frame and read or write hardware registers that the PC does not have (the runtime's
 * MMIO reads return 0, writes are dropped - host.c recomp_external_read / _write). Each is written here with the
 * HOST's answer where it reads a register, without the register writes, and with the SDK's guest-RAM bookkeeping kept
 * exactly (the game reads those globals):
 *   - SIDisablePolling: the poll mask is kept in the SI state, no SIPOLL register to program;
 *   - OSGetResetButtonState: the switch reads as held, as the emulated register always did (save states and
 *     recordings carry that state; "released" would reset the game) - PSO_RESET_BUTTON=released for the true answer.
 * The interrupt disable / restore pairs are the SDK's critical sections; they only flip MSR[EE] (no interrupts are
 * delivered on the host) and are mirrored inline with the registers they leave.
 *
 *   0x8031C5F0 OSGetResetButtonState   0x803E3EF4 SIDisablePolling
 * (DVDGetDriveStatus / DVDCheckDisk need no port: the launcher sets PSO_DVD_READY=1 by default, so the host hook
 * in host.c already answers them - an idle drive with the disc in.)
 */
#include <stdlib.h>
#include <string.h>
#include "port.h"

static const u32 FN_OSGETSYSTEMTIME = SDK___OSGetSystemTime, FN_DIV2I = SDK___div2i;
static const u32 BUS_CLOCK = 0x800000F8u;          /* OSBusClock (lowmem) */
static const u32 GAME_CHOICE = 0x800030E3u;        /* lowmem byte: forced-reset countdown (low 6 bits, seconds/60) */
/* OSReset.c / OSResetSW.c state */
static const u32 G_RESET_DOWN = SMALL_DATA_BELOW(14540), G_RESET_LAST = SMALL_DATA_BELOW(14536), G_HOLDUP_HI = SMALL_DATA_BELOW(14528),
                 G_HOLDUP_LO = SMALL_DATA_BELOW(14524), G_HOLDDOWN_LO = SMALL_DATA_BELOW(14516), G_HOLDDOWN_HI = SMALL_DATA_BELOW(14520),
                 G_RESET_TIME_HI = SMALL_DATA_BELOW(14632), G_RESET_TIME_LO = SMALL_DATA_BELOW(14628);
static const u32 SI_STATE = G_SI_STATE_80495EB4;           /* Si: +4 poll mask */

#define MSR_EE 0x8000u                                  /* MSR bit: external interrupts enabled */
enum { SI_POLL_MASK = 4 };                              /* SI state: poll enable mask */
enum { STK_SAVED_R31 = 20, STK_SAVED_R30 = 16, STK_SAVED_R29 = 12 };   /* callee-saved register slots in the 24-byte frame */

static inline u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static inline void wr(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }

/* OSDisableInterrupts / OSRestoreInterrupts as the originals (0x8031A420 / 0x8031A448) leave r3 / r4 / r5 */
static u32 int_disable(CPUState* ctx) {
    const u32 msr = ctx->msr;
    ctx->gpr[4] = msr & ~MSR_EE;
    ctx->msr = ctx->gpr[4];
    return ctx->gpr[3] = (msr >> 15) & 1u;
}
static void int_restore(CPUState* ctx, u32 level) {
    const u32 msr = ctx->msr;
    ctx->gpr[4] = msr;
    ctx->gpr[5] = level ? (msr | MSR_EE) : (msr & ~MSR_EE);
    ctx->msr = ctx->gpr[5];
    ctx->gpr[3] = (msr >> 15) & 1u;
}

/** SIDisablePolling(mask) -> the new poll mask (or the current one for mask 0). The channels' enable bits
 * (mask >> 24 & 0xF0 ... rotated as the SDK does) are cleared in the SI state; there is no SIPOLL register to write
 * on the host. Original 0x803E3EF4 (24-byte frame). */
void port_SIDisablePolling(CPUState* ctx)
{
    const u32 mask = ctx->gpr[3], lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 24);
    wr(ctx, sp + STK_SAVED_R31, s31);
    if (mask == 0) {
        ctx->gpr[3] = rd(ctx, SI_STATE + SI_POLL_MASK);
    } else {
        const u32 level = int_disable(ctx);
        const u32 bits = ((mask << 8) | (mask >> 24)) & 0xF0u;
        const u32 poll = rd(ctx, SI_STATE + SI_POLL_MASK) & ~bits;
        wr(ctx, SI_STATE + SI_POLL_MASK, poll);
        int_restore(ctx, level);
        ctx->gpr[3] = poll;
    }
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0;
    port_frame_leave(ctx, 24);
}

/* The reset switch. The host has no reset button, but the emulated PI register has always read 0, which the SDK takes
 * as "held down": every save state and recording carries that held state (Down = 1), and the SDK resets the console
 * when the button is RELEASED - answering "released" (the truth) resets the game on the first call (tested
 * 2026-11-22: the charsave replay ended at frame 1588). So the switch reads as held, exactly as before; set
 * PSO_RESET_BUTTON=released for the true host answer (only with save states / recordings made that way). */
static int reset_switch_down(void) {
    static int v = -1;
    if (v < 0) { const char* e = getenv("PSO_RESET_BUTTON"); v = !(e && strcmp(e, "released") == 0); }
    return v;
}

/** OSGetResetButtonState() -> TRUE while the reset button counts as pressed: held for more than ~100 ms (or within
 * 40 ms of a release - the SDK's debounce), with the GameChoice forced reset (lowmem 0x800030E3: once its countdown
 * since the reset time has run out, the button "blinks") as the SDK has it. The switch itself is the host's answer
 * (reset_switch_down). The system-time call stays: it advances the timebase as the original does. Original
 * 0x8031C5F0 (24-byte frame). */
void port_OSGetResetButtonState(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 24);
    wr(ctx, sp + STK_SAVED_R31, s31);
    wr(ctx, sp + STK_SAVED_R30, s30);
    wr(ctx, sp + STK_SAVED_R29, s29);
    /* enter the critical section; the SDK keeps the old level in r30 */
    const u32 level = int_disable(ctx);
    ctx->gpr[30] = level;
    guest_call(ctx, FN_OSGETSYSTEMTIME);
    ctx->lr = SDK_OSGetResetButtonState + 0x24;
    const u32 now_hi = ctx->gpr[3], now_lo = ctx->gpr[4];
    const s64 now = (s64)(((u64)now_hi << 32) | now_lo);
    ctx->gpr[5] = 0xCC000000u;
    u32 state;
    if (reset_switch_down()) {                               /* the switch reads as down (see reset_switch_down) */
        const u32 hu_hi = rd(ctx, G_HOLDUP_HI), hu_lo = rd(ctx, G_HOLDUP_LO);
        if (rd(ctx, G_RESET_DOWN) == 0) {                    /* it just went down: remember when */
            wr(ctx, G_RESET_DOWN, 1);
            state = (hu_hi | hu_lo) != 0 ? 1u : 0u;
            wr(ctx, G_HOLDDOWN_LO, now_lo);
            wr(ctx, G_HOLDDOWN_HI, now_hi);
        } else {                                             /* held: "pressed" once held longer than ~100 ms */
            state = 1;
            if ((hu_hi | hu_lo) == 0) {
                const u32 hd_lo = rd(ctx, G_HOLDDOWN_LO), hd_hi = rd(ctx, G_HOLDDOWN_HI);
                const u32 t = (((u32)(((u64)(rd(ctx, BUS_CLOCK) >> 2) * 0x431BDE83u) >> 32) >> 15) * 100u) >> 3;
                const s64 held = now - (s64)(((u64)hd_hi << 32) | hd_lo);
                state = (s64)t < held ? 1u : 0u;
            }
        }
    } else if (rd(ctx, G_RESET_DOWN) != 0) {                 /* the button was down: this is its release */
        wr(ctx, G_RESET_DOWN, 0);
        state = rd(ctx, G_RESET_LAST);
        if (state != 0) { wr(ctx, G_HOLDUP_LO, now_lo); wr(ctx, G_HOLDUP_HI, now_hi); }
        else { wr(ctx, G_HOLDUP_LO, 0); wr(ctx, G_HOLDUP_HI, 0); }
    } else {
        const u32 hu_hi = rd(ctx, G_HOLDUP_HI), hu_lo = rd(ctx, G_HOLDUP_LO);
        state = 0;
        if ((hu_hi | hu_lo) != 0) {                          /* "pressed" for 40 ms after the release */
            const u32 ticks_per_ms = (u32)(((u64)(rd(ctx, BUS_CLOCK) >> 2) * 0x10624DD3u) >> 32) >> 6;
            const s64 t40 = (s64)(ticks_per_ms * 40u);
            const s64 held = now - (s64)(((u64)hu_hi << 32) | hu_lo);
            if (held < t40) state = 1;
        }
        if (state == 0) { wr(ctx, G_HOLDUP_LO, 0); wr(ctx, G_HOLDUP_HI, 0); }
    }
    /* remember this answer for the next call's release handling */
    wr(ctx, G_RESET_LAST, state);
    ctx->gpr[29] = state;
    /* GameChoice: optional forced-reset countdown */
    const u32 choice = mem_read8(ctx, GAME_CHOICE) & 0x3Fu;
    if (choice != 0) {                                       /* forced reset: blink once the countdown ran out */
        ctx->gpr[31] = 0;
        const u64 tick = rd(ctx, BUS_CLOCK) >> 2;
        const s64 deadline = (s64)((((u64)rd(ctx, G_RESET_TIME_HI) << 32) | rd(ctx, G_RESET_TIME_LO)) + (u64)(choice * 60u) * tick);
        if (deadline < now) {
            const u64 over = (u64)(now - deadline);
            guest_call(ctx, FN_DIV2I, (u32)(over >> 32), (u32)over, 0, (u32)tick);   /* seconds over */
            ctx->lr = SDK_OSGetResetButtonState + 0x23C;
            guest_call(ctx, FN_DIV2I, ctx->gpr[3], ctx->gpr[4], 0, 2);              /* halves: blink */
            ctx->lr = SDK_OSGetResetButtonState + 0x248;
            state = (ctx->gpr[4] & 1u) == 0 ? 1u : 0u;
            ctx->gpr[29] = state;
        }
    }
    /* leave the critical section, return the state, restore the callee-saved registers */
    int_restore(ctx, level);
    ctx->gpr[3] = state;
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 24);
}
