/* hw2d - Dolphin SDK video-interface initialisation (VI.c) and two EXI transfer starters (EXIBios.c), ported exactly
 * as the recompiled code behaves on the host (temp/hw2/HW_RULES.md): every hardware-register access (0xCC002000 VI,
 * 0xCC006800 EXI) is kept as a mem_read / mem_write in the original's order, width and value. On the PC the runtime
 * answers those reads with 0 and drops the writes, but the ports do not assume that.
 *
 *   0x8032426C __VIInit     0x8032446C VIInit     0x803E11C4 EXIImm     0x803E14C0 EXIDma
 *
 * The interrupt disable / restore pairs (OSDisableInterrupts 0x8031A420 / OSRestoreInterrupts 0x8031A448) are mirrored
 * inline with the registers they leave, as in the l4 PAD ports.
 */
#include "port.h"

static inline u32 read_u8(CPUState* ctx, u32 a)  { return mem_read8(ctx, a); }
static inline u32 read_u16(CPUState* ctx, u32 a) { return mem_read16(ctx, a); }
static inline u32 read_u32(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static inline void write_u8(CPUState* ctx, u32 a, u32 v)  { mem_write8(ctx, a, (u8)v); }
static inline void write_u16(CPUState* ctx, u32 a, u32 v) { mem_write16(ctx, a, (u16)v); }
static inline void write_u32(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }

/* PPC slw / srw: the shift count is the low 6 bits, 32..63 give 0 */
static inline u32 ppc_slw(u32 v, u32 sh) { sh &= 0x3Fu; return sh > 31 ? 0u : v << sh; }
static inline u32 ppc_srw(u32 v, u32 sh) { sh &= 0x3Fu; return sh > 31 ? 0u : v >> sh; }

#define MSR_EE 0x8000u              /* PPC MSR external-interrupt-enable bit (bit 16 from the LSB) */
#define OS_TV_FORMAT_ADDR 0x800000CCu   /* lowmem: OS TV format (0 NTSC, 1 PAL, 2 MPAL, 5 EURGB60) */
#define EXI_TC_INT_MASK 0x00200000u     /* __OSUnmaskInterrupts bit of channel 0 transfer-complete; >> chan * 3 */
#define EXI_DMA_ADDR_MASK 0x03FFFFE0u   /* DMA address is 32-byte aligned, 26 bits */
#define VI_WAIT_LIMIT 1000u             /* __VIInit reset busy-wait end value */
#define VI_WAIT_STEP 8u                 /* ... counted in steps of 8 */

/* OSDisableInterrupts / OSRestoreInterrupts as the originals leave r3 / r4 / r5 */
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

/* ---- callees ---- */
static const u32 FN_OSREGISTERVERSION = SDK_OSRegisterVersion, FN_OSSETINTERRUPTHANDLER = SDK___OSSetInterruptHandler,
                 FN_OSUNMASKINTERRUPTS = SDK___OSUnmaskInterrupts, FN_OSLOCKSRAM = SDK___OSLockSram, FN_OSUNLOCKSRAM = SDK___OSUnlockSram,
                 FN_OSINITTHREADQUEUE = SDK_OSInitThreadQueue, FN_VI_GETTIMING = SDK_VI_getTiming, FN_VIINIT_HW = SDK___VIInit,
                 FN_EXICLEARINTERRUPTS = 0x803E17F8u;
static const u32 FN_VI_RETRACEHANDLER = 0x80323F14u;   /* __VIRetraceHandler, installed for interrupt 24 (PI VI) */

/* ---- VI hardware registers (16-bit, 0xCC002000 + offset) ---- */
static const u32 VI_REGS = 0xCC002000u;
enum {
    VI_VTR = 0x00,        /* vertical timing (equ lines / acv) */
    VI_DCR = 0x02,        /* display configuration: 1 enable, 2 reset, 4 interlace off, 8.. format */
    VI_HTR0 = 0x04, VI_HTR0_LO = 0x06, VI_HTR1 = 0x08, VI_HTR1_LO = 0x0A,
    VI_VTO = 0x0C, VI_VTO_LO = 0x0E, VI_VTE = 0x10, VI_VTE_LO = 0x12,
    VI_BBEI = 0x14, VI_BBEI_LO = 0x16, VI_BBOI = 0x18, VI_BBOI_LO = 0x1A,
    VI_DI0 = 0x30, VI_DI0_LO = 0x32, VI_DI1 = 0x34, VI_DI1_LO = 0x36,
    VI_HSW = 0x48,        /* horizontal scaling width */
    VI_FCT = 0x4C,        /* filter coefficient table, 0x4C..0x67 */
    VI_VICLK = 0x6C,      /* video clock select */
    VI_HBE656 = 0x70,     /* (written 640: the 656 horizontal width) */
};

/* ---- the VI timing record returned by VI_getTiming (guest RAM) ---- */
enum {
    TM_EQU = 0, TM_ACV = 2, TM_PRB_ODD = 4, TM_PRB_EVEN = 6, TM_PSB_ODD = 8, TM_PSB_EVEN = 10,
    TM_BS1 = 12, TM_BS2 = 13, TM_BS3 = 14, TM_BS4 = 15, TM_BE1 = 16, TM_BE2 = 18, TM_BE3 = 20, TM_BE4 = 22,
    TM_NHLINES = 24, TM_HLW = 26, TM_HSY = 28, TM_HCS = 29, TM_HCE = 30, TM_HBE640 = 31, TM_HBS640 = 32,
};

enum {                                    /* __VIInit stack frame (48 bytes) */
    STK_VI0_WAIT = 28, STK_VI0_SAVE_R29 = 36, STK_VI0_SAVE_R30 = 40, STK_VI0_SAVE_R31 = 44,
};

/** __VIInit(mode) - program the video interface for a TV mode (VI_TVMODE_*: format * 4 + interlace bits): stores
 * mode >> 2 as the OS TV format (lowmem 0x800000CC), resets the VI (DCR = 2, a 1000-step busy wait on a stack word,
 * DCR = 0), writes the timing registers from VI_getTiming(mode), then enables the display (DCR = format << 8 | 1 |
 * (mode & 2) << 2 and VICLK = 0) or, for the progressive / EURGB60-progressive modes 2, 3 and 26, DCR = format << 8 |
 * 5 and VICLK = 1 (54 MHz). r3 on return: the DCR value written (normal modes) or 0xCC000000 (the progressive ones).
 * Original 0x8032426C __VIInit, 128 instructions, 48-byte frame (r29-r31 saved). */
void port_VIInit_8032426C(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 mode = ctx->gpr[3];
    const u32 format = mode >> 2;                       /* rlwinm r31,r3,30,2,31 */
    const u32 ilace_bit = mode & 2u;                    /* rlwinm r30,r29,0,30,30 */
    const u32 sp = port_frame_enter(ctx, 48);
    write_u32(ctx, sp + STK_VI0_SAVE_R31, s31);
    write_u32(ctx, sp + STK_VI0_SAVE_R30, s30);
    write_u32(ctx, sp + STK_VI0_SAVE_R29, s29);
    ctx->gpr[31] = format; ctx->gpr[30] = ilace_bit; ctx->gpr[29] = mode;
    write_u32(ctx, OS_TV_FORMAT_ADDR, format);                     /* OS TV format */

    const u32 tm = guest_call(ctx, FN_VI_GETTIMING, mode);
    ctx->lr = SDK___VIInit + 0x34;

    /* reset the VI, then a short busy wait counted in a volatile stack word (0, 8, ... 1000) */
    write_u16(ctx, VI_REGS + VI_DCR, 2);
    write_u32(ctx, sp + STK_VI0_WAIT, 0);
    while (read_u32(ctx, sp + STK_VI0_WAIT) < VI_WAIT_LIMIT)
        write_u32(ctx, sp + STK_VI0_WAIT, read_u32(ctx, sp + STK_VI0_WAIT) + VI_WAIT_STEP);
    write_u16(ctx, VI_REGS + VI_DCR, 0);

    /* timing registers, in the original's order */
    write_u16(ctx, VI_REGS + VI_HTR0_LO, read_u16(ctx, tm + TM_HLW));
    write_u16(ctx, VI_REGS + VI_HTR0, read_u8(ctx, tm + TM_HCE) | (read_u8(ctx, tm + TM_HCS) << 8));
    write_u16(ctx, VI_REGS + VI_HTR1_LO, read_u8(ctx, tm + TM_HSY) | ((read_u8(ctx, tm + TM_HBE640) << 7) & 0xFFFFFF80u));
    write_u16(ctx, VI_REGS + VI_HTR1, (read_u16(ctx, tm + TM_HBS640) << 1) & 0xFFFEu);
    {
        const u32 acv2 = ((read_u16(ctx, tm + TM_ACV) << 1) & 0xFFFFFFFEu) - 2u;
        const u32 equ = read_u8(ctx, tm + TM_EQU);
        const u32 prb_odd = read_u16(ctx, tm + TM_PRB_ODD);
        write_u16(ctx, VI_REGS + VI_VTR, equ);
        write_u16(ctx, VI_REGS + VI_VTO_LO, prb_odd + acv2);
    }
    write_u16(ctx, VI_REGS + VI_VTO, read_u16(ctx, tm + TM_PSB_ODD) + 2u);
    {
        const u32 acv2 = ((read_u16(ctx, tm + TM_ACV) << 1) & 0xFFFFFFFEu) - 2u;
        write_u16(ctx, VI_REGS + VI_VTE_LO, read_u16(ctx, tm + TM_PRB_EVEN) + acv2);
    }
    write_u16(ctx, VI_REGS + VI_VTE, read_u16(ctx, tm + TM_PSB_EVEN) + 2u);
    write_u16(ctx, VI_REGS + VI_BBEI_LO, read_u8(ctx, tm + TM_BS1) | ((read_u16(ctx, tm + TM_BE1) << 5) & 0xFFFFFFE0u));
    write_u16(ctx, VI_REGS + VI_BBEI,    read_u8(ctx, tm + TM_BS3) | ((read_u16(ctx, tm + TM_BE3) << 5) & 0xFFFFFFE0u));
    write_u16(ctx, VI_REGS + VI_BBOI_LO, read_u8(ctx, tm + TM_BS2) | ((read_u16(ctx, tm + TM_BE2) << 5) & 0xFFFFFFE0u));
    write_u16(ctx, VI_REGS + VI_BBOI,    read_u8(ctx, tm + TM_BS4) | ((read_u16(ctx, tm + TM_BE4) << 5) & 0xFFFFFFE0u));
    write_u16(ctx, VI_REGS + VI_HSW, 0x2828u);
    write_u16(ctx, VI_REGS + VI_DI1_LO, 1);
    write_u16(ctx, VI_REGS + VI_DI1, 0x1001u);
    {
        const s32 nhlines = (s32)read_u16(ctx, tm + TM_NHLINES);
        const u32 hlw = read_u16(ctx, tm + TM_HLW);
        write_u16(ctx, VI_REGS + VI_DI0_LO, hlw + 1u);
        write_u16(ctx, VI_REGS + VI_DI0, ((u32)(nhlines / 2) + 1u) | 0x1000u);
    }

    if (mode == 2 || mode == 3 || mode == 26) {         /* progressive: 54 MHz clock */
        write_u16(ctx, VI_REGS + VI_DCR, ((format << 8) & 0xFFFFFF00u) | 5u);
        write_u16(ctx, VI_REGS + VI_VICLK, 1);
        ctx->gpr[3] = 0xCC000000u;
    } else {
        const u32 dcr = (((ilace_bit << 2) & 0xFFFFFFFCu) | 1u) | ((format << 8) & 0xFFFFFF00u);
        write_u16(ctx, VI_REGS + VI_DCR, dcr);
        write_u16(ctx, VI_REGS + VI_VICLK, 0);
        ctx->gpr[3] = dcr;
    }

    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 48);
}

/* ---- VI.c state ---- */
static const u32 VI_SHDW = G_VI_SHDW;   /* r30: the VI register shadows (u16 [..]) followed by HorVer */
static const u32 VI_TAPS = G_VI_TAPS;   /* r29: VI.c constant tables; +448 the 25 default filter taps (u16) */
enum {                                    /* offsets from VI_SHDW */
    SH_DCR = 2,                           /* shadow of the display configuration register */
    HV_DISP_POS_X = 240, HV_DISP_POS_Y = 242, HV_DISP_SIZE_X = 244, HV_DISP_SIZE_Y = 246,
    HV_ADJ_DISP_POS_X = 248, HV_ADJ_DISP_POS_Y = 250, HV_ADJ_DISP_SIZE_Y = 252,
    HV_ADJ_PAN_POS_Y = 254, HV_ADJ_PAN_SIZE_Y = 256,
    HV_FB_SIZE_X = 258, HV_FB_SIZE_Y = 260, HV_PAN_POS_X = 262, HV_PAN_POS_Y = 264,
    HV_PAN_SIZE_X = 266, HV_PAN_SIZE_Y = 268, HV_FB_MODE = 272, HV_NON_INTER = 276, HV_TV = 280,
    HV_WORD_PER_LINE = 284, HV_STD = 285, HV_WPL = 286, HV_BLACK = 300, HV_THREE_D = 304, HV_RBUF = 308,
    HV_TIMING = 324,
};
static const u32 G_VI_VERSION_STR = SMALL_DATA_BELOW(25568);   /* __VIVersion (string pointer) */
static const u32 G_IS_INITIALIZED = SMALL_DATA_BELOW(14288), G_ENCODER_TYPE = SMALL_DATA_BELOW(14260), G_RETRACE_COUNT = SMALL_DATA_BELOW(14284),
                 G_RETRACE_QUEUE = SMALL_DATA_BELOW(14276), G_PRE_CB = SMALL_DATA_BELOW(14268), G_POST_CB = SMALL_DATA_BELOW(14264),
                 G_DISP_OFFSET_H = SMALL_DATA_BELOW(14256), G_DISP_OFFSET_V = SMALL_DATA_BELOW(14254),
                 G_CURR_TIMING = SMALL_DATA_BELOW(14224), G_CURR_TV_MODE = SMALL_DATA_BELOW(14220);
/* the other flags VIInit clears (changed / changeMode / shadow counterparts / flushFlag ...), in store order */
static const u32 G_CLEAR[7] = { G_VI_CHANGED_LO, G_CHANGED_HI_8057E778, G_VI_SHDW_CHANGED_LO, G_SHDW_CHANGED_HI_8057E788, G_CHANGEMODE_8057E774, G_VI_SHDW_CHANGE_MODE, G_FLUSHFLAG_8057E758 };

enum {                                    /* VIInit stack frame (24 bytes): saved r28..r31 */
    STK_VI1_SAVE_R28 = 8, STK_VI1_SAVE_R29 = 12, STK_VI1_SAVE_R30 = 16, STK_VI1_SAVE_R31 = 20,
};

/** VIInit() - once: register the VI version, initialise the VI (calls __VIInit(0) if the display is not already
 * enabled), clear the retrace state, load the default filter taps into the VI coefficient registers, take the
 * horizontal display offset from SRAM, read the TV format / interlace from the display configuration register (the
 * lowmem TV format 1 = PAL with format 0 becomes 5 = EURGB60; format 3 maps to 0 for the timing lookup), fill the
 * register shadow and HorVer (display/pan/frame-buffer geometry centred in 720 pixels, adjusted for the SRAM offsets),
 * init the retrace thread queue, clear the display-interrupt enables (DI0 / DI1 bit 15), and install the retrace
 * handler on interrupt 24 and unmask it (0x80 = PI VI). r3 on return: __OSUnmaskInterrupts' result, or 0x804F0000 when
 * already initialised. Original 0x8032446C VIInit, 300 instructions, 24-byte frame (r28-r31 saved). */
void port_VIInit_8032446C(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s28 = ctx->gpr[28], s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 R = VI_SHDW;
    const u32 sp = port_frame_enter(ctx, 24);
    write_u32(ctx, sp + STK_VI1_SAVE_R31, s31);
    write_u32(ctx, sp + STK_VI1_SAVE_R30, s30);
    write_u32(ctx, sp + STK_VI1_SAVE_R29, s29);
    write_u32(ctx, sp + STK_VI1_SAVE_R28, s28);
    ctx->gpr[30] = R; ctx->gpr[29] = VI_TAPS;

    if (read_u32(ctx, G_IS_INITIALIZED) != 0) {
        ctx->gpr[3] = 0x804F0000u;                      /* lis r3 left over */
    } else {
        guest_call(ctx, FN_OSREGISTERVERSION, read_u32(ctx, G_VI_VERSION_STR));
        ctx->lr = SDK_VIInit + 0x40;
        write_u32(ctx, G_IS_INITIALIZED, 1);
        write_u32(ctx, G_ENCODER_TYPE, 1);
        ctx->gpr[28] = VI_REGS + VI_DCR;
        if (!(read_u16(ctx, VI_REGS + VI_DCR) & 1u)) {      /* display not enabled: set up NTSC interlaced */
            guest_call(ctx, FN_VIINIT_HW, 0u);
            ctx->lr = SDK_VIInit + 0x68;
        }
        ctx->gpr[31] = 0;
        write_u32(ctx, G_RETRACE_COUNT, 0);
        for (int i = 0; i < 7; i++) write_u32(ctx, G_CLEAR[i], 0);

        /* default filter taps -> VI_FCT0..6 (two 16-bit halves each), in the original's store order */
        const u32 T = VI_TAPS + 448;
        #define TAP(n) read_u16(ctx, T + 2u * (n))
        write_u16(ctx, VI_REGS + 78, TAP(0) | ((TAP(1) << 10) & 0xFC00u));
        write_u16(ctx, VI_REGS + 76, (TAP(1) >> 6) | ((TAP(2) << 4) & 0xFFFFFFF0u));
        write_u16(ctx, VI_REGS + 82, TAP(3) | ((TAP(4) << 10) & 0xFC00u));
        write_u16(ctx, VI_REGS + 80, (TAP(4) >> 6) | ((TAP(5) << 4) & 0xFFFFFFF0u));
        write_u16(ctx, VI_REGS + 86, TAP(6) | ((TAP(7) << 10) & 0xFC00u));
        write_u16(ctx, VI_REGS + 84, (TAP(7) >> 6) | ((TAP(8) << 4) & 0xFFFFFFF0u));
        write_u16(ctx, VI_REGS + 90, TAP(9)  | ((TAP(10) << 8) & 0xFFFFFF00u));
        write_u16(ctx, VI_REGS + 88, TAP(11) | ((TAP(12) << 8) & 0xFFFFFF00u));
        write_u16(ctx, VI_REGS + 94, TAP(13) | ((TAP(14) << 8) & 0xFFFFFF00u));
        write_u16(ctx, VI_REGS + 92, TAP(15) | ((TAP(16) << 8) & 0xFFFFFF00u));
        write_u16(ctx, VI_REGS + 98, TAP(17) | ((TAP(18) << 8) & 0xFFFFFF00u));
        write_u16(ctx, VI_REGS + 96, TAP(19) | ((TAP(20) << 8) & 0xFFFFFF00u));
        write_u16(ctx, VI_REGS + 102, TAP(21) | ((TAP(22) << 8) & 0xFFFFFF00u));
        write_u16(ctx, VI_REGS + 100, TAP(23) | ((TAP(24) << 8) & 0xFFFFFF00u));
        #undef TAP
        write_u16(ctx, VI_REGS + VI_HBE656, 640);

        /* ImportAdjustingValues: horizontal offset from SRAM byte 16 (signed), vertical offset 0 */
        const u32 sram = guest_call(ctx, FN_OSLOCKSRAM, VI_REGS);  /* r3 = 0xCC002000 left over, unused */
        ctx->lr = SDK_VIInit + 0x1C4;
        const u32 offh = (u32)(s32)(s8)read_u8(ctx, sram + 16);
        write_u16(ctx, G_DISP_OFFSET_V, 0);
        write_u16(ctx, G_DISP_OFFSET_H, offh);
        guest_call(ctx, FN_OSUNLOCKSRAM, 0u);
        ctx->lr = SDK_VIInit + 0x1DC;

        /* TV format and interlace from the display configuration */
        const u32 dcr = read_u16(ctx, VI_REGS + VI_DCR);
        ctx->gpr[29] = dcr;
        const u32 os_tv = read_u32(ctx, OS_TV_FORMAT_ADDR);
        write_u32(ctx, R + HV_NON_INTER, (dcr >> 2) & 1u);
        write_u32(ctx, R + HV_TV, (dcr >> 8) & 3u);
        ctx->gpr[28] = R + HV_TV;
        if (os_tv == 1 && read_u32(ctx, R + HV_TV) == 0) write_u32(ctx, R + HV_TV, 5);
        u32 tv = read_u32(ctx, R + HV_TV);
        if (tv == 3) tv = 0;
        const u32 timing = guest_call(ctx, FN_VI_GETTIMING, (tv << 2) + read_u32(ctx, R + HV_NON_INTER));
        ctx->lr = SDK_VIInit + 0x23C;
        write_u32(ctx, R + HV_TIMING, timing);
        write_u16(ctx, R + SH_DCR, dcr);
        write_u32(ctx, G_CURR_TIMING, read_u32(ctx, R + HV_TIMING));
        write_u32(ctx, G_CURR_TV_MODE, read_u32(ctx, R + HV_TV));
        write_u16(ctx, R + HV_DISP_SIZE_X, 640);
        const u32 acv_p = read_u32(ctx, G_CURR_TIMING) + TM_ACV;
        write_u16(ctx, R + HV_DISP_SIZE_Y, (read_u16(ctx, acv_p) << 1) & 0xFFFEu);
        write_u16(ctx, R + HV_DISP_POS_X, (u32)((s32)(720u - read_u16(ctx, R + HV_DISP_SIZE_X)) / 2));
        write_u16(ctx, R + HV_DISP_POS_Y, 0);

        /* AdjustedDispPosX = clamp(DispPosX + offsetH, 0, 720 - DispSizeX) */
        u32 acv;
        {
            const s32 limit = (s32)(720u - read_u16(ctx, R + HV_DISP_SIZE_X));
            const s32 posx = (s32)(s16)read_u16(ctx, R + HV_DISP_POS_X);
            const s32 oh = (s32)(s16)read_u16(ctx, G_DISP_OFFSET_H);
            acv = read_u16(ctx, acv_p);                     /* timing->acv, read here as the original does */
            const s32 x = (s32)((u32)posx + (u32)oh);
            write_u16(ctx, R + HV_ADJ_DISP_POS_X, (u32)(x > limit ? limit : (x < 0 ? 0 : x)));
        }
        const s32 div = read_u32(ctx, R + HV_FB_MODE) == 0 ? 2 : 1;   /* field mode halves the vertical pan */
        const u32 posy_u = read_u16(ctx, R + HV_DISP_POS_Y);
        const s32 ov = (s32)(s16)read_u16(ctx, G_DISP_OFFSET_V);
        const u32 odd = posy_u & 1u;
        {
            const s32 y = (s32)((u32)(s32)(s16)posy_u + (u32)ov);
            write_u16(ctx, R + HV_ADJ_DISP_POS_Y, (u32)(y > (s32)odd ? y : (s32)odd));
        }
        const u32 lim = (((u32)(s32)(s16)acv) << 1) - odd;          /* r12 */
        u32 dispsizey = read_u16(ctx, R + HV_DISP_SIZE_Y);               /* r28 */
        ctx->gpr[28] = dispsizey;
        {   /* AdjustedDispSizeY = DispSizeY + min(PosY + ov - odd, 0) - max(PosY + SizeY + ov - lim, 0) */
            const u32 posy = (u32)(s32)(s16)read_u16(ctx, R + HV_DISP_POS_Y);
            u32 bottom = posy + ((u32)(s32)(s16)dispsizey + (u32)ov);
            bottom = (s32)(bottom - lim) > 0 ? bottom - lim : 0u;
            const u32 top = posy + (u32)ov;
            const u32 over_top = (s32)(top - odd) < 0 ? top - odd : 0u;
            write_u16(ctx, R + HV_ADJ_DISP_SIZE_Y, dispsizey + over_top - bottom);
        }
        {   /* AdjustedPanPosY = PanPosY - min(PosY + ov - odd, 0) / div */
            const u32 top = (u32)(s32)(s16)read_u16(ctx, R + HV_DISP_POS_Y) + (u32)ov;
            const s32 over_top = (s32)(top - odd) < 0 ? (s32)(top - odd) : 0;
            write_u16(ctx, R + HV_ADJ_PAN_POS_Y, read_u16(ctx, R + HV_PAN_POS_Y) - (u32)(over_top / div));
        }
        {   /* AdjustedPanSizeY = PanSizeY + min(..., 0) / div - max(..., 0) / div */
            const u32 sizey = (u32)(s32)(s16)read_u16(ctx, R + HV_DISP_SIZE_Y);
            const u32 posy = (u32)(s32)(s16)read_u16(ctx, R + HV_DISP_POS_Y);
            u32 bottom = posy + (sizey + (u32)ov);
            const s32 over_bottom = (s32)(bottom - lim) > 0 ? (s32)(bottom - lim) : 0;
            const u32 top = posy + (u32)ov;
            const s32 over_top = (s32)(top - odd) < 0 ? (s32)(top - odd) : 0;
            const u32 v = read_u16(ctx, R + HV_PAN_SIZE_Y) + (u32)(over_top / div);
            write_u16(ctx, R + HV_ADJ_PAN_SIZE_Y, v - (u32)(over_bottom / div));
        }
        ctx->gpr[28] = 0;
        write_u16(ctx, R + HV_FB_SIZE_X, 640);
        write_u16(ctx, R + HV_FB_SIZE_Y, (read_u16(ctx, acv_p) << 1) & 0xFFFEu);
        write_u16(ctx, R + HV_PAN_POS_X, 0);
        write_u16(ctx, R + HV_PAN_POS_Y, 0);
        write_u16(ctx, R + HV_PAN_SIZE_X, 640);
        write_u16(ctx, R + HV_PAN_SIZE_Y, (read_u16(ctx, acv_p) << 1) & 0xFFFEu);
        write_u32(ctx, R + HV_FB_MODE, 0);
        write_u8(ctx, R + HV_WORD_PER_LINE, 40);
        write_u8(ctx, R + HV_STD, 40);
        write_u8(ctx, R + HV_WPL, 40);
        write_u8(ctx, R + HV_BLACK, 0);
        write_u32(ctx, R + HV_THREE_D, 1);
        write_u32(ctx, R + HV_RBUF, 0);

        guest_call(ctx, FN_OSINITTHREADQUEUE, G_RETRACE_QUEUE);
        ctx->lr = SDK_VIInit + 0x44C;
        write_u16(ctx, VI_REGS + VI_DI0, read_u16(ctx, VI_REGS + VI_DI0) & 0x7FFFu);   /* display interrupt 0 off */
        write_u16(ctx, VI_REGS + VI_DI1, read_u16(ctx, VI_REGS + VI_DI1) & 0x7FFFu);   /* display interrupt 1 off */
        write_u32(ctx, G_PRE_CB, 0);
        write_u32(ctx, G_POST_CB, 0);
        guest_call(ctx, FN_OSSETINTERRUPTHANDLER, 24u, FN_VI_RETRACEHANDLER);
        ctx->lr = SDK_VIInit + 0x488;
        guest_call(ctx, FN_OSUNMASKINTERRUPTS, 128u);
        ctx->lr = SDK_VIInit + 0x490;
    }

    ctx->gpr[28] = s28; ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 24);
}

/* ---- EXI ---- */
static const u32 EXI_CB = G_EXI_CB;    /* per-channel EXI control blocks, 64 bytes each */
enum { EXC_CALLBACK_TC = 4, EXC_STATE = 12, EXC_IMM_LEN = 16, EXC_IMM_BUF = 20 };
enum { EXI_STATE_DMA = 1, EXI_STATE_IMM = 2, EXI_STATE_BUSY = 3, EXI_STATE_SELECTED = 4 };
static const u32 EXI_REGS = 0xCC006800u;  /* per channel 20 bytes: +4 DMA address, +8 DMA length, +12 control, +16 data */
enum { EXI_STK_SAVE_R25 = 36 };   /* stmw r25 area of the 64-byte EXIImm / EXIDma frame (r25..r31) */
enum { EXIR_MAR = 4, EXIR_LEN = 8, EXIR_CR = 12, EXIR_DATA = 16 };

/** EXIImm(chan, buf, len, type, callback) -> TRUE when an immediate transfer of len (1..4) bytes was started. Fails
 * (FALSE) unless the channel is selected and idle. With a callback the transfer-complete interrupt is cleared
 * (EXIClearInterrupts(chan, 0, 1, 0)) and unmasked (0x200000 >> chan * 3). For writes (type != 0) the bytes are packed
 * big-endian into the data register (as the original's loop does, bytes past the fourth only land again every 8 bytes:
 * the shift is (3 - i) * 8 taken mod 64); the buffer and the read length (0 for type 1 = write) are kept for the
 * completion; then the control register starts it: type << 2 | 1 | (len - 1) << 4. Original 0x803E11C4 (EXIImm),
 * 151 instructions, 64-byte frame (stmw r25). */
void port_EXIImm(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    u32 saved[7];
    for (int i = 0; i < 7; i++) saved[i] = ctx->gpr[25 + i];
    const u32 chan = ctx->gpr[3], buf = ctx->gpr[4], len = ctx->gpr[5], type = ctx->gpr[6], cb = ctx->gpr[7];
    const u32 exi = EXI_CB + ((chan << 6) & 0xFFFFFFC0u);
    const u32 sp = port_frame_enter(ctx, 64);
    for (int i = 0; i < 7; i++) write_u32(ctx, sp + EXI_STK_SAVE_R25 + 4u * i, saved[i]);
    ctx->gpr[25] = cb; ctx->gpr[26] = chan; ctx->gpr[27] = buf; ctx->gpr[28] = len; ctx->gpr[29] = type;
    ctx->gpr[31] = exi;
    /* interrupts off while the channel state is inspected and the transfer started */
    const u32 level = int_disable(ctx);
    ctx->gpr[30] = level;

    /* refuse if a transfer is running or the device is not selected */
    if ((read_u32(ctx, exi + EXC_STATE) & (EXI_STATE_DMA | EXI_STATE_IMM)) != 0 ||
        (read_u32(ctx, exi + EXC_STATE) & EXI_STATE_SELECTED) == 0) {
        int_restore(ctx, level);
        ctx->gpr[3] = 0;
    } else {
        write_u32(ctx, exi + EXC_CALLBACK_TC, cb);
        if (read_u32(ctx, exi + EXC_CALLBACK_TC) != 0) {
            guest_call(ctx, FN_EXICLEARINTERRUPTS, chan, 0u, 1u, 0u);
            ctx->lr = 0x803E124Cu;
            guest_call(ctx, FN_OSUNMASKINTERRUPTS, ppc_srw(EXI_TC_INT_MASK, chan * 3u));
            ctx->lr = 0x803E125Cu;
        }
        write_u32(ctx, exi + EXC_STATE, read_u32(ctx, exi + EXC_STATE) | EXI_STATE_IMM);
        if (type != 0) {                                /* not a read: pack the bytes to send */
            u32 data = 0;
            if ((s32)len > 0) {
                for (s32 i = 0; i < (s32)len; i++)
                    data |= ppc_slw(read_u8(ctx, buf + (u32)i), ((3u - (u32)i) << 3) & 0xFFFFFFF8u);
                ctx->ctr = 0;                           /* the original's bdnz loops run out */
            }
            write_u32(ctx, EXI_REGS + chan * 20u + EXIR_DATA, data);
        }
        write_u32(ctx, exi + EXC_IMM_BUF, buf);
        write_u32(ctx, exi + EXC_IMM_LEN, type == 1 ? 0u : len);
        write_u32(ctx, EXI_REGS + chan * 20u + EXIR_CR,
             (((type << 2) & 0xFFFFFFFCu) | 1u) | (((len - 1u) << 4) & 0xFFFFFFF0u));
        int_restore(ctx, level);
        ctx->gpr[3] = 1;
    }

    for (int i = 0; i < 7; i++) ctx->gpr[25 + i] = saved[i];
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 64);
}

/** EXIDma(chan, buf, len, type, callback) -> TRUE when a DMA transfer was started. Fails (FALSE) unless the channel
 * is selected and idle. With a callback the transfer-complete interrupt is cleared and unmasked as in EXIImm; the
 * state gets the DMA bit, then the DMA address (buf & 0x03FFFFE0), length and control (type << 2 | 3) registers are
 * written. Original 0x803E14C0 (EXIDma), 59 instructions, 64-byte frame (stmw r25). */
void port_EXIDma(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    u32 saved[7];
    for (int i = 0; i < 7; i++) saved[i] = ctx->gpr[25 + i];
    const u32 chan = ctx->gpr[3], buf = ctx->gpr[4], len = ctx->gpr[5], type = ctx->gpr[6], cb = ctx->gpr[7];
    const u32 exi = EXI_CB + ((chan << 6) & 0xFFFFFFC0u);
    const u32 sp = port_frame_enter(ctx, 64);
    for (int i = 0; i < 7; i++) write_u32(ctx, sp + EXI_STK_SAVE_R25 + 4u * i, saved[i]);
    ctx->gpr[25] = cb; ctx->gpr[26] = exi; ctx->gpr[27] = chan; ctx->gpr[28] = buf; ctx->gpr[29] = len;
    ctx->gpr[30] = type;
    /* interrupts off while the channel state is inspected and the transfer started */
    const u32 level = int_disable(ctx);
    ctx->gpr[31] = level;

    /* refuse if a transfer is running or the device is not selected */
    if ((read_u32(ctx, exi + EXC_STATE) & (EXI_STATE_DMA | EXI_STATE_IMM)) != 0 ||
        (read_u32(ctx, exi + EXC_STATE) & EXI_STATE_SELECTED) == 0) {
        int_restore(ctx, level);
        ctx->gpr[3] = 0;
    } else {
        write_u32(ctx, exi + EXC_CALLBACK_TC, cb);
        if (read_u32(ctx, exi + EXC_CALLBACK_TC) != 0) {
            guest_call(ctx, FN_EXICLEARINTERRUPTS, chan, 0u, 1u, 0u);
            ctx->lr = 0x803E1548u;
            guest_call(ctx, FN_OSUNMASKINTERRUPTS, ppc_srw(EXI_TC_INT_MASK, chan * 3u));
            ctx->lr = 0x803E1558u;
        }
        write_u32(ctx, exi + EXC_STATE, read_u32(ctx, exi + EXC_STATE) | EXI_STATE_DMA);
        const u32 regs = EXI_REGS + chan * 20u;
        write_u32(ctx, regs + EXIR_MAR, buf & EXI_DMA_ADDR_MASK);
        write_u32(ctx, regs + EXIR_LEN, len);
        write_u32(ctx, regs + EXIR_CR, ((type << 2) & 0xFFFFFFFCu) | 3u);
        int_restore(ctx, level);
        ctx->gpr[3] = 1;
    }

    for (int i = 0; i < 7; i++) ctx->gpr[25 + i] = saved[i];
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 64);
}
