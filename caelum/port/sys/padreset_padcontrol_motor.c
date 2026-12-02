/* l4 - logic batch 4 (pso_ep3_hw_sdk_boundary.md step 3, 2026-11-22): the PAD library's channel reset and rumble
 * request as readable C. Both are bookkeeping around the serial interface: the SI calls (SIDisablePolling - host-native
 * since hw1 -, SIGetType / SIGetTypeAsync, SISetCommand, SITransferCommands) are still called as the originals call
 * them. PADControlMotor also drives the PC controller's rumble (hostgfx_rumble, 2026-11-23, pso_ep3_hw_sdk_boundary.md
 * section 17).
 *
 *   0x8032629C PADReset   0x80326A64 PADControlMotor
 */
#include "port.h"
#include "../../runtime/host_gfx.h"       /* hostgfx_rumble */

static const u32 G_ENABLED = SMALL_DATA_BELOW(14196), G_RESETTING = SMALL_DATA_BELOW(14192), G_RECALIBRATE = SMALL_DATA_BELOW(14188),
                 G_WAITING = SMALL_DATA_BELOW(14184), G_CHECKING = SMALL_DATA_BELOW(14180), G_PENDING = SMALL_DATA_BELOW(14176),
                 G_RESETTING_CHAN = SMALL_DATA_BELOW(25548), G_ANALOG_MODE = SMALL_DATA_BELOW(25540), G_SPEC = SMALL_DATA_BELOW(25536);
static const u32 PAD_ORIGIN = G_PAD_ORIGIN;          /* PADStatus Origin[4] (12 bytes each) */
enum { FN_SIDISABLEPOLLING = SDK_SIDisablePolling, FN_MEMSET = SDK_memset, FN_SIGETTYPEASYNC = 0x803E474Cu,
       FN_TYPE_STATUS_CB = 0x80325E3Cu, FN_SIGETTYPE = 0x803E4588u, FN_SISETCOMMAND = 0x803E3DC8u,
       FN_SITRANSFERCOMMANDS = 0x803E3DDCu };
enum { PAD_SPEC_4 = 4, PAD_MOTOR_STOP_HARD = 2, SI_WIRELESS_RECEIVED = 0x20000000 };
enum { MSR_EE = 0x8000, MSR_EE_SHIFT = 15 };         /* external-interrupt-enable bit of the MSR */
enum { PAD_ORIGIN_SIZE = 12, PAD_CHAN_NONE = 32 };   /* sizeof(PADStatus); "no channel" = cntlzw(0) */
enum { PAD_CHAN0_BIT = 0x80000000u };                /* channel n owns bit (0x80000000 >> n) in the channel masks */
enum { PAD_CMD_MOTOR_BASE = 0x00400000, PAD_CMD_MOTOR_MASK = 3 };   /* SI poll command: base | analog mode | motor */
/* stack slots: saved registers (r29 - r31) of each function */
enum { PADRESET_STK_S30 = 16, PADRESET_STK_S31 = 20 };
enum { MOTOR_STK_S29 = 28, MOTOR_STK_S30 = 32, MOTOR_STK_S31 = 36 };

static inline u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static inline void wr(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }
static inline u32 cntlzw(u32 x) { return x ? (u32)__builtin_clz(x) : 32u; }   /* PPC cntlzw: 32 for 0 */

/* OSDisableInterrupts inlined: clear MSR.EE, return the previous EE bit (r3). */
static u32 int_disable(CPUState* ctx) {
    const u32 msr = ctx->msr;
    ctx->gpr[4] = msr & ~(u32)MSR_EE;
    ctx->msr = ctx->gpr[4];
    return ctx->gpr[3] = (msr >> MSR_EE_SHIFT) & 1u;
}
/* OSRestoreInterrupts inlined: set MSR.EE back to `level`. */
static void int_restore(CPUState* ctx, u32 level) {
    const u32 msr = ctx->msr;
    ctx->gpr[4] = msr;
    ctx->gpr[5] = level ? (msr | MSR_EE) : (msr & ~(u32)MSR_EE);
    ctx->msr = ctx->gpr[5];
    ctx->gpr[3] = (msr >> MSR_EE_SHIFT) & 1u;
}

/** PADReset(mask) -> TRUE - reset the channels in `mask` (plus any pending): they leave the enabled set and polling,
 * join the resetting set, and if no reset is under way the first resetting channel starts one (its origin cleared, an
 * SIGetTypeAsync with the type-and-status callback). Original 0x8032629C (24-byte frame, r30 / r31 saved). */
void port_PADReset(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 24);
    /* prologue: save r31 / r30 in the frame */
    wr(ctx, sp + PADRESET_STK_S31, s31);
    wr(ctx, sp + PADRESET_STK_S30, s30);
    u32 mask = ctx->gpr[3];                                  /* channels to reset */
    const u32 level = int_disable(ctx);
    ctx->gpr[31] = level;
    /* add the channels queued earlier, drop those still waiting / being type-checked */
    mask |= rd(ctx, G_PENDING);
    mask &= ~(rd(ctx, G_WAITING) | rd(ctx, G_CHECKING));
    /* move the channels from the enabled set to the resetting set */
    const u32 enabled = rd(ctx, G_ENABLED);
    wr(ctx, G_PENDING, 0);
    wr(ctx, G_RESETTING, rd(ctx, G_RESETTING) | mask);
    wr(ctx, G_ENABLED, enabled & ~mask);
    const u32 disable = rd(ctx, G_RESETTING) & enabled;      /* channels whose polling must stop */
    if (rd(ctx, G_SPEC) == PAD_SPEC_4) wr(ctx, G_RECALIBRATE, rd(ctx, G_RECALIBRATE) | mask);
    ctx->gpr[30] = mask;
    guest_call(ctx, FN_SIDISABLEPOLLING, disable);           /* stop SI polling of those channels */
    ctx->lr = SDK_PADReset + 0x7C;
    if ((s32)rd(ctx, G_RESETTING_CHAN) == PAD_CHAN_NONE) {  /* no reset under way: start the next one */
        const u32 resetting = rd(ctx, G_RESETTING);
        wr(ctx, G_RESETTING_CHAN, cntlzw(resetting));        /* stored even when it is 32 (none), as the original */
        const u32 chan = rd(ctx, G_RESETTING_CHAN);
        if (chan != PAD_CHAN_NONE) {
            wr(ctx, G_RESETTING, resetting & ~(PAD_CHAN0_BIT >> chan));
            guest_call(ctx, FN_MEMSET, PAD_ORIGIN + chan * PAD_ORIGIN_SIZE, 0, PAD_ORIGIN_SIZE);   /* clear its Origin */
            ctx->lr = SDK_PADReset + 0xCC;
            /* ask the controller type; the callback continues the reset */
            guest_call(ctx, FN_SIGETTYPEASYNC, rd(ctx, G_RESETTING_CHAN), FN_TYPE_STATUS_CB);
            ctx->lr = SDK_PADReset + 0xDC;
        }
    }
    int_restore(ctx, level);
    ctx->gpr[3] = 1;                                         /* returns TRUE */
    ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 24);
}

/** PADControlMotor(chan, cmd) - rumble: for an enabled, wired channel send the motor command (0 stop, 1 rumble,
 * 2 hard stop - a soft stop on old PAD specs) with the analog mode as the next SI poll command and transfer it.
 * Original 0x80326A64 (40-byte frame, r29-r31 saved). */
void port_PADControlMotor(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 40);
    /* prologue: save r31 / r30 / r29 in the frame */
    wr(ctx, sp + MOTOR_STK_S31, s31); wr(ctx, sp + MOTOR_STK_S30, s30); wr(ctx, sp + MOTOR_STK_S29, s29);
    const u32 chan = ctx->gpr[3];
    u32 cmd = ctx->gpr[4];
    /* HOST EFFECT: the PC controller's rumble (host_gfx.c hostgfx_rumble -> pso_gfx_rumble -> SDL). The game asks every
     * frame; the DLL only passes changes on. No guest state is touched, so recordings and checks are unaffected. */
    hostgfx_rumble(chan, cmd);
    ctx->gpr[30] = cmd; ctx->gpr[29] = chan;
    const u32 level = int_disable(ctx);
    ctx->gpr[31] = level;
    /* only an enabled channel gets a command; read its SI type to rule out a wireless pad */
    if (rd(ctx, G_ENABLED) & (PAD_CHAN0_BIT >> chan)) {
        const u32 type = guest_call(ctx, FN_SIGETTYPE, chan);
        ctx->lr = SDK_PADControlMotor + 0x44;
        if (!(type & SI_WIRELESS_RECEIVED)) {
            /* old PAD specs have no hard stop: use the plain stop */
            if (rd(ctx, G_SPEC) < 2 && cmd == PAD_MOTOR_STOP_HARD) cmd = 0;
            ctx->gpr[30] = cmd;
            /* next poll command = base | analog mode | motor bits, then send it */
            guest_call(ctx, FN_SISETCOMMAND, chan, rd(ctx, G_ANALOG_MODE) | PAD_CMD_MOTOR_BASE | (cmd & PAD_CMD_MOTOR_MASK));
            ctx->lr = SDK_PADControlMotor + 0x7C;
            guest_call(ctx, FN_SITRANSFERCOMMANDS);
            ctx->lr = SDK_PADControlMotor + 0x80;
        }
    }
    int_restore(ctx, level);
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 40);
}
