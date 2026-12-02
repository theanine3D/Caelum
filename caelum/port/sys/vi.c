/* l7c - logic batch 7c (2026-11-23): boot-time Dolphin SDK functions of the VI driver, the PAD library and the ARQ
 * (ARAM request queue) as readable C. All of them only touch the drivers' RAM state (the VI register shadow and its
 * "changed" mask, the PAD channel sets, the ARQ request lists); none of them accesses a hardware register directly. The
 * SI / OS calls (OSRegisterVersion, OSGetTime, SIDisablePolling, ...) are still called as the originals call them.
 *
 *   0x80324144 VISetPreRetraceCallback   0x803241CC VI getTiming          0x80324C44 setVerticalRegs
 *   0x803257A8 VISetBlack                0x803264A0 PADInit               0x80326B08 PADSetSpec
 *   0x80329C50 ARQRemoveRequest
 */
#include "port.h"

static const u32 VI = G_VI_SHDW;                 /* regs[] (u16 shadow of the VI registers) +0, HorVer +0xF0 */
enum { VI_REG_CLKSEL = 54,                          /* regs[54]: VI clock select, bit 0 = 54 MHz (progressive) */
       VI_HV_DISPSIZEY = 0xF6,                      /* HorVer +6: display height (lines) */
       VI_HV_DISPPOSY = 0xFA,                       /* HorVer +10: adjusted display start line */
       VI_HV_BLACK = 0x130,                         /* HorVer +0x40: "black" (show a black screen) */
       VI_HV_TIMING = 0x144 };                      /* HorVer +0x54: the current timing record */
/* the timing record (VITiming) fields read here */
enum { TM_EQU = 0, TM_ACV = 2, TM_PRB_ODD = 4, TM_PRB_EVEN = 6, TM_PSB_ODD = 8, TM_PSB_EVEN = 10 };
static const u32 G_PRERETRACE_CB = SMALL_DATA_BELOW(0x37BC),     /* the pre-retrace callback */
                 G_CHANGED_HI = G_CHANGED_HI_8057E778,        /* the 64-bit "changed" register mask, high word */
                 G_CHANGED_LO = G_VI_CHANGED_LO;        /*                                     low word  */
static const u32 VI_TIMING_TABLE = G_VI_TAPS;     /* the VITiming records (38 bytes each) */
static const u32 FN_SET_VERTICAL_REGS = 0x80324C44u;

/* ---- PAD library ---- */
static const u32 G_PAD_INITIALIZED = SMALL_DATA_BELOW(0x3778), G_ENABLED = SMALL_DATA_BELOW(0x3774), G_RESETTING = SMALL_DATA_BELOW(0x3770),
                 G_RECALIBRATE = SMALL_DATA_BELOW(0x376C), G_WAITING = SMALL_DATA_BELOW(0x3768), G_CHECKING = SMALL_DATA_BELOW(0x3764),
                 G_PENDING = SMALL_DATA_BELOW(0x3760), G_SPEC_REQUESTED = SMALL_DATA_BELOW(0x3754),  /* PADSetSpec's argument kept for PADInit */
                 G_PAD_VERSION = SMALL_DATA_BELOW(0x63D0), G_RESETTING_CHAN = SMALL_DATA_BELOW(0x63CC), G_SPEC = SMALL_DATA_BELOW(0x63C0),
                 G_MAKE_STATUS = SMALL_DATA_BELOW(0x63BC),        /* the spec's PADStatus converter */
                 G_SI_INITIALIZED = SMALL_DATA_BELOW(0x2BF8);     /* nonzero once the boot ROM / OS set up the SI */
static const u32 PAD_BASE = G_PAD_BASE;            /* +0x10 Origin[4] (12 bytes each), +0x40 the 4 type/status commands */
static const u32 PAD_SN = 0x800030E0u;              /* the low-memory pad serial number (u16, 14 bits used) */
static const u32 PAD_RESET_INFO = G_PAD_RESET_INFO;      /* the PAD's OSResetFunctionInfo */
enum { FN_OSREGISTERVERSION = SDK_OSRegisterVersion, FN_PADSETSPEC = 0x80326B08u, FN_OSGETTIME = SDK_OSGetTime,
       FN_SHR2I = SDK___shr2i, FN_SI_SET_SAMPLING = 0x803E4ADCu, FN_OSREGISTERRESETFUNCTION = SDK_OSRegisterResetFunction,
       FN_SIDISABLEPOLLING = SDK_SIDisablePolling, FN_MEMSET = SDK_memset, FN_SIGETTYPEASYNC = 0x803E474Cu,
       FN_TYPE_STATUS_CB = 0x80325E3Cu };
enum { MAKE_STATUS_SPEC0 = 0x80326B68u, MAKE_STATUS_SPEC1 = 0x80326CDCu, MAKE_STATUS_SPEC2 = 0x80326E50u };
enum { PAD_SPEC_4 = 4, PAD_CHAN_NONE = 32 };
#define PAD_ALL_CHANS 0xF0000000u                  /* channel bit mask, channel 0 = bit 31: all 4 channels */
#define MSR_EE 0x8000u                             /* PowerPC MSR external-interrupt-enable bit */
#define VI_TIMING_JUMP_TABLE G_VI_TIMING_JUMP_TABLE           /* getTiming's switch jump table */
enum { PAD_ORIGIN = 0x10, PAD_ORIGIN_SIZE = 12,    /* PAD_BASE + 0x10: Origin[4], 12 bytes each */
       PAD_TYPE_CMD = 0x40 };                      /* PAD_BASE + 0x40: the 4 type/status commands (u32 each) */
/* stack slots of the frames (offsets from the callee's sp) */
enum { STK_PADINIT_SAVED_R25 = 0x1C,               /* r25..r31 stored by stmw */
       STK_VISETBLACK_ARG9 = 8, STK_VISETBLACK_R30 = 24, STK_VISETBLACK_R31 = 28,
       STK_VERTREGS_R29 = 28, STK_VERTREGS_R30 = 32, STK_VERTREGS_R31 = 36,   /* leaf frame, below the caller's sp */
       STK_VERTREGS_ARG9 = 8,                      /* the 9th argument, at caller sp + 8 */
       STK_SMALL_R30 = 16, STK_SMALL_R31 = 20 };   /* saved r30 / r31 of the 24-byte frames */

/* ---- ARQ ---- */
static const u32 G_ARQ_HI_HEAD = SMALL_DATA_BELOW(0x36F0), G_ARQ_HI_TAIL = SMALL_DATA_BELOW(0x36EC),   /* the high-priority request list */
                 G_ARQ_LO_HEAD = SMALL_DATA_BELOW(0x36E8), G_ARQ_LO_TAIL = SMALL_DATA_BELOW(0x36E4),   /* the low-priority request list */
                 G_ARQ_NEW_HEAD = SMALL_DATA_BELOW(0x36E0), G_ARQ_NEW_TAIL = SMALL_DATA_BELOW(0x36DC); /* scratch list while rebuilding */

static inline u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static inline void wr(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }
static inline u32 cntlzw(u32 x) { return x ? (u32)__builtin_clz(x) : 32u; }   /* PPC cntlzw: 32 for 0 */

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

/** VISetPreRetraceCallback(cb) -> the previous callback: installs the function the retrace interrupt calls before it
 * programs the VI. Original 0x80324144 (17 instructions, 24-byte frame, r30 / r31 saved). */
void port_VISetPreRetraceCallback(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 24);
    wr(ctx, sp + STK_SMALL_R31, s31);
    wr(ctx, sp + STK_SMALL_R30, s30);
    const u32 cb = ctx->gpr[3];
    const u32 old = rd(ctx, G_PRERETRACE_CB);
    const u32 level = int_disable(ctx);
    wr(ctx, G_PRERETRACE_CB, cb);
    int_restore(ctx, level);
    ctx->gpr[3] = old;
    ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 24);
}

/** getTiming(mode) -> the VITiming record of a VI TV mode (0..26), or NULL for a mode without one. The original is a
 * jump table (0x8048C5E4); ctr is left holding the case address it jumped to. Original 0x803241CC (40 instructions,
 * leaf, no frame). */
void port_VI_getTiming(CPUState* ctx)
{
    /* per mode: offset of its record in VI_TIMING_TABLE (-1 = none), and the case address of the jump table */
    static const s16 rec[27] = {
        0x44, 0x6A, 0x128, 0x14E, 0x90, 0xB6, -1, -1, 0xDC, 0x102, -1, -1, -1, -1, -1, -1,
        0x90, 0xB6, -1, -1, 0x44, 0x6A, -1, -1, 0x174, -1, 0x19A };
    static const u32 cases[27] = {
        0x803241F4u, 0x803241FCu, 0x80324234u, 0x8032423Cu, 0x80324204u, 0x8032420Cu, 0x80324264u, 0x80324264u,
        0x80324224u, 0x8032422Cu, 0x80324264u, 0x80324264u, 0x80324264u, 0x80324264u, 0x80324264u, 0x80324264u,
        0x80324244u, 0x8032424Cu, 0x80324264u, 0x80324264u, 0x80324214u, 0x8032421Cu, 0x80324264u, 0x80324264u,
        0x80324254u, 0x80324264u, 0x8032425Cu };
    const u32 mode = ctx->gpr[3];
    ctx->gpr[5] = VI_TIMING_TABLE;
    if (mode > 26) { ctx->gpr[3] = 0; return; }
    ctx->gpr[4] = VI_TIMING_JUMP_TABLE;                       /* the jump table */
    ctx->gpr[0] = cases[mode];
    ctx->ctr = cases[mode];
    ctx->gpr[3] = rec[mode] < 0 ? 0 : VI_TIMING_TABLE + (u32)rec[mode];
}

/* mark VI register `reg` (0..31) changed: the original reloads both mask words and stores the low word back first */
static u32 mark_changed(CPUState* ctx, u32 reg) {
    const u32 hi = rd(ctx, G_CHANGED_HI), lo = rd(ctx, G_CHANGED_LO);
    wr(ctx, G_CHANGED_LO, lo);
    wr(ctx, G_CHANGED_HI, hi | (0x80000000u >> reg));
    return lo;
}

/** setVerticalRegs(dispPosY, dispSizeY, equ, acv, prbOdd, prbEven, psbOdd, psbEven, black): the vertical timing VI
 * registers - regs[0] (equalisation pulses | active lines << 4), regs[7]/[6] (odd field pre/post blanking),
 * regs[9]/[8] (even field) - from the display window and the TV mode's timing; with the 54 MHz clock the line
 * counts are not halved. The fields swap on an odd start line; "black" turns the active lines into blanking. Each
 * register is marked changed. Returns (r3) the low word of the changed mask. The 9th argument is on the stack
 * (caller's r1 + 8). Original 0x80324C44 (104 instructions, leaf, 40-byte frame with r29-r31 saved). */
void port_VI_setVerticalRegs(CPUState* ctx)
{
    const u32 r1 = ctx->gpr[1], sp = r1 - 40;
    wr(ctx, sp, r1);                                 /* the leaf's frame: back chain, saved r31 / r30 / r29 */
    wr(ctx, sp + STK_VERTREGS_R31, ctx->gpr[31]);
    const u32 black = rd(ctx, r1 + STK_VERTREGS_ARG9);
    wr(ctx, sp + STK_VERTREGS_R30, ctx->gpr[30]);
    wr(ctx, sp + STK_VERTREGS_R29, ctx->gpr[29]);

    const u32 pos_y = ctx->gpr[3] & 0xFFFFu, size_y = ctx->gpr[4] & 0xFFFFu, equ = ctx->gpr[5] & 0xFFu;
    const u32 acv = ctx->gpr[6] & 0xFFFFu;
    const u32 prb_odd = ctx->gpr[7], prb_even = ctx->gpr[8], psb_odd = ctx->gpr[9], psb_even = ctx->gpr[10];
    const bool clk54 = (mem_read16(ctx, VI + 2 * VI_REG_CLKSEL) & 1u) != 0;
    const u32 div = clk54 ? 1u : 2u;                 /* lines per field unit */
    const u32 mul = clk54 ? 2u : 1u;
    const u32 pre = mul * pos_y;                                 /* extra blanking before the window */
    const u32 post = mul * (div * acv - size_y - pos_y);         /* and after it */
    u32 prb_a, psb_a, prb_b, psb_b;                  /* a -> regs[7]/[6], b -> regs[9]/[8] */
    if ((pos_y & 1u) == 0) {
        prb_a = prb_odd + pre;  psb_a = psb_odd + post;  prb_b = prb_even + pre; psb_b = psb_even + post;
    } else {
        prb_a = prb_even + pre; psb_a = psb_even + post; prb_b = prb_odd + pre;  psb_b = psb_odd + post;
    }
    u32 lines = (size_y / div) & 0xFFFFu;
    if (black != 0) {
        const u32 extra = lines * 2u - 2u;
        prb_a += extra; prb_b += extra;
        lines = 0;
        psb_a += 2; psb_b += 2;
    }
    mem_write16(ctx, VI + 2 * 0, (u16)(equ | ((lines << 4) & 0x000FFFF0u)));
    mark_changed(ctx, 0);
    mem_write16(ctx, VI + 2 * 7, (u16)prb_a);
    mark_changed(ctx, 7);
    mem_write16(ctx, VI + 2 * 6, (u16)psb_a);
    mark_changed(ctx, 6);
    mem_write16(ctx, VI + 2 * 9, (u16)prb_b);
    mark_changed(ctx, 9);
    mem_write16(ctx, VI + 2 * 8, (u16)psb_b);
    ctx->gpr[3] = mark_changed(ctx, 8);
}

/** VISetBlack(black) - show a black screen (or the picture again): records the flag in HorVer and reprograms the
 * vertical registers (setVerticalRegs with the current display window and timing) with interrupts off.
 * Original 0x803257A8 (31 instructions, 32-byte frame, r30 / r31 saved; the 9th argument at sp + 8). */
void port_VISetBlack(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 black = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 32);
    wr(ctx, sp + STK_VISETBLACK_R31, s31);
    ctx->gpr[31] = VI;
    wr(ctx, sp + STK_VISETBLACK_R30, s30);
    const u32 level = int_disable(ctx);
    wr(ctx, VI + VI_HV_BLACK, black);
    ctx->gpr[30] = level;
    const u32 tm = rd(ctx, VI + VI_HV_TIMING);
    wr(ctx, sp + STK_VISETBLACK_ARG9, rd(ctx, VI + VI_HV_BLACK));      /* the 9th argument */
    const u32 a3 = mem_read16(ctx, VI + VI_HV_DISPPOSY), a4 = mem_read16(ctx, VI + VI_HV_DISPSIZEY);
    const u32 a5 = mem_read8(ctx, tm + TM_EQU), a6 = mem_read16(ctx, tm + TM_ACV);
    const u32 a7 = mem_read16(ctx, tm + TM_PRB_ODD), a8 = mem_read16(ctx, tm + TM_PRB_EVEN);
    const u32 a9 = mem_read16(ctx, tm + TM_PSB_ODD), a10 = mem_read16(ctx, tm + TM_PSB_EVEN);
    guest_call(ctx, FN_SET_VERTICAL_REGS, a3, a4, a5, a6, a7, a8, a9, a10);
    ctx->lr = SDK_VISetBlack + 0x5C;
    int_restore(ctx, level);
    ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 32);
}

/** PADInit() -> TRUE - once: registers the library version, applies a PADSetSpec made before init, derives the pad
 * serial number from the time base if the SI is up (all 4 channels then need recalibration), builds the 4 channels'
 * type/status commands from it, sets the SI sampling rate, registers the reset function, and resets all 4 channels
 * (as PADReset(0xF0000000): leave the enabled set and polling, the first one starts its type query).
 * Original 0x803264A0 (134 instructions, 56-byte frame, r25-r31 saved with stmw). */
void port_PADInit(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    u32 saved[7];                                    /* r25..r31 */
    for (int i = 0; i < 7; i++) saved[i] = ctx->gpr[25 + i];
    const u32 sp = port_frame_enter(ctx, 56);
    for (int i = 0; i < 7; i++) wr(ctx, sp + STK_PADINIT_SAVED_R25 + 4u * (u32)i, saved[i]);
    ctx->gpr[31] = PAD_BASE;

    if (rd(ctx, G_PAD_INITIALIZED) == 0) {
        guest_call(ctx, FN_OSREGISTERVERSION, rd(ctx, G_PAD_VERSION));
        ctx->lr = SDK_PADInit + 0x34;
        const u32 spec = rd(ctx, G_SPEC_REQUESTED);
        if (spec != 0) {
            guest_call(ctx, FN_PADSETSPEC, spec);
            ctx->lr = SDK_PADInit + 0x44;
        }
        const u32 si_up = rd(ctx, G_SI_INITIALIZED);
        wr(ctx, G_PAD_INITIALIZED, 1);
        ctx->gpr[3] = 1;
        if (si_up != 0) {
            /* serial number = the four 16-bit pieces of the time base added, 14 bits kept */
            const u32 hi = guest_call(ctx, FN_OSGETTIME), lo = ctx->gpr[4];
            ctx->lr = SDK_PADInit + 0x5C;
            ctx->gpr[25] = lo; ctx->gpr[26] = hi;
            guest_call(ctx, FN_SHR2I, hi, lo, 16);
            ctx->lr = SDK_PADInit + 0x6C;
            u32 sum = (lo & 0xFFFFu) + (ctx->gpr[4] & 0xFFFFu);
            ctx->gpr[27] = 0xFFFFu; ctx->gpr[28] = 0; ctx->gpr[29] = sum; ctx->gpr[30] = 0;
            guest_call(ctx, FN_SHR2I, hi, lo, 32);
            ctx->lr = SDK_PADInit + 0xA0;
            sum += ctx->gpr[4] & 0xFFFFu;
            ctx->gpr[29] = sum;
            guest_call(ctx, FN_SHR2I, hi, lo, 48);
            ctx->lr = SDK_PADInit + 0xC0;
            sum += ctx->gpr[4] & 0xFFFFu;
            wr(ctx, G_RECALIBRATE, PAD_ALL_CHANS);
            mem_write16(ctx, PAD_SN, (u16)(sum & 0x3FFFu));
        }
        /* the type/status command of each channel: 0x4D | channel << 6, the serial number in bits 8..21 */
        static const u32 cmd_hi[4] = { 0x4D000000u, 0x4D400000u, 0x4D800000u, 0x4DC00000u };
        for (u32 ch = 0; ch < 4; ch++)
            wr(ctx, PAD_BASE + PAD_TYPE_CMD + 4 * ch, ((mem_read16(ctx, PAD_SN) << 8) & 0x003FFF00u) | cmd_hi[ch]);
        guest_call(ctx, FN_SI_SET_SAMPLING, 0x80000000u);
        ctx->lr = SDK_PADInit + 0x128;
        guest_call(ctx, FN_OSREGISTERRESETFUNCTION, PAD_RESET_INFO);
        ctx->lr = SDK_PADInit + 0x134;

        /* PADReset(0xF0000000), inline */
        const u32 level = int_disable(ctx);
        ctx->gpr[27] = level;
        u32 mask = PAD_ALL_CHANS | rd(ctx, G_PENDING);
        mask &= ~(rd(ctx, G_WAITING) | rd(ctx, G_CHECKING));
        const u32 resetting = rd(ctx, G_RESETTING);
        const u32 spec_now = rd(ctx, G_SPEC);
        const u32 enabled = rd(ctx, G_ENABLED);
        wr(ctx, G_PENDING, 0);
        wr(ctx, G_RESETTING, resetting | mask);
        const u32 disable = rd(ctx, G_RESETTING) & enabled;
        wr(ctx, G_ENABLED, enabled & ~mask);
        if (spec_now == PAD_SPEC_4) wr(ctx, G_RECALIBRATE, rd(ctx, G_RECALIBRATE) | mask);
        ctx->gpr[28] = mask;
        guest_call(ctx, FN_SIDISABLEPOLLING, disable);
        ctx->lr = SDK_PADInit + 0x19C;
        if ((s32)rd(ctx, G_RESETTING_CHAN) == PAD_CHAN_NONE) {   /* no reset under way: start the next one */
            const u32 rs = rd(ctx, G_RESETTING);
            wr(ctx, G_RESETTING_CHAN, cntlzw(rs));                /* stored even when it is 32 (none) */
            const u32 chan = rd(ctx, G_RESETTING_CHAN);
            if ((s32)chan != PAD_CHAN_NONE) {
                wr(ctx, G_RESETTING, rs & ~(0x80000000u >> chan));
                guest_call(ctx, FN_MEMSET, PAD_BASE + chan * PAD_ORIGIN_SIZE + PAD_ORIGIN, 0, PAD_ORIGIN_SIZE);   /* the channel's origin */
                ctx->lr = SDK_PADInit + 0x1E8;
                guest_call(ctx, FN_SIGETTYPEASYNC, rd(ctx, G_RESETTING_CHAN), FN_TYPE_STATUS_CB);
                ctx->lr = SDK_PADInit + 0x1F8;
            }
        }
        int_restore(ctx, level);
    }
    ctx->gpr[3] = 1;
    for (int i = 0; i < 7; i++) ctx->gpr[25 + i] = saved[i];
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 56);
}

/** PADSetSpec(spec) - choose the controller protocol spec: clears the pending-spec word, picks the PADStatus
 * converter for specs 0, 1 and 2..5 (other values keep the current one) and stores the spec. r3 stays `spec`.
 * Original 0x80326B08 (24 instructions, leaf, no frame). */
void port_PADSetSpec(CPUState* ctx)
{
    const s32 spec = (s32)ctx->gpr[3];
    ctx->gpr[0] = 0;
    wr(ctx, G_SPEC_REQUESTED, 0);
    u32 conv = 0;
    if (spec == 0) conv = MAKE_STATUS_SPEC0;
    else if (spec == 1) conv = MAKE_STATUS_SPEC1;
    else if (spec >= 2 && spec < 6) conv = MAKE_STATUS_SPEC2;
    if (conv) {
        ctx->gpr[4] = 0x80320000u;
        ctx->gpr[0] = conv;
        wr(ctx, G_MAKE_STATUS, conv);
    }
    wr(ctx, G_SPEC, (u32)spec);
}

/* rebuild one request list without `req`: the kept requests are relinked in order through the scratch head/tail
 * (the last kept request's next pointer is left as it was, as the original does) */
static void arq_filter(CPUState* ctx, u32 node, u32 req) {
    wr(ctx, G_ARQ_NEW_HEAD, 0);
    wr(ctx, G_ARQ_NEW_TAIL, 0);
    for (; node != 0; node = rd(ctx, node)) {        /* +0: next request */
        if (node == req) continue;
        if (rd(ctx, G_ARQ_NEW_HEAD) == 0) {
            wr(ctx, G_ARQ_NEW_HEAD, node);
            wr(ctx, G_ARQ_NEW_TAIL, node);
        } else {
            wr(ctx, rd(ctx, G_ARQ_NEW_TAIL), node);
            wr(ctx, G_ARQ_NEW_TAIL, node);
        }
    }
}

/** ARQRemoveRequest(req) - take an ARAM request out of both the high- and the low-priority queue (interrupts off).
 * Original 0x80329C50 (58 instructions, 24-byte frame, r31 saved). */
void port_ARQRemoveRequest(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 24);
    wr(ctx, sp + STK_SMALL_R31, s31);
    const u32 req = ctx->gpr[3];
    ctx->gpr[31] = req;
    const u32 level = int_disable(ctx);
    arq_filter(ctx, rd(ctx, G_ARQ_HI_HEAD), req);
    wr(ctx, G_ARQ_HI_HEAD, rd(ctx, G_ARQ_NEW_HEAD));
    const u32 lo_head = rd(ctx, G_ARQ_LO_HEAD);
    wr(ctx, G_ARQ_HI_TAIL, rd(ctx, G_ARQ_NEW_TAIL));
    arq_filter(ctx, lo_head, req);
    wr(ctx, G_ARQ_LO_HEAD, rd(ctx, G_ARQ_NEW_HEAD));
    wr(ctx, G_ARQ_LO_TAIL, rd(ctx, G_ARQ_NEW_TAIL));
    int_restore(ctx, level);
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 24);
}
