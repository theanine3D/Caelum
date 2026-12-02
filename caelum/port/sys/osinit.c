/* hw2b - boot-time OS / cache / audio-DSP initialisation of the Dolphin SDK (hardware batch hw2, 2026-11-23).
 *
 * Ported exactly as the recompiled code behaves on the host (temp/hw2/HW_RULES.md): every MMIO access is kept
 * through mem_read* / mem_write* in the original order and width, the special registers the recompiler does not
 * model read as 0 ("unsupported mfspr") and their writes do nothing, sync / isync are no-ops, and HID2 / MSR are the
 * ctx fields the chunk uses. Callees are called in the original order with the original arguments, the link register
 * is mirrored after every call, and the callee-saved registers hold what the original keeps in them while callees run.
 *
 *   0x803176BC OSInit                 0x80318CB0 __OSInitAudioSystem   0x80318F44 (HID0 |= 0x4000: DCEnable)
 *   0x8031903C ICInvalidateRange      0x80319070 ICFlashInvalidate     0x80319080 (HID0 |= 0x8000: ICEnable)
 *   0x80319094 (locked-cache enable core, LCEnable's body)
 *   0x803191C0 PSO3_PPC_ClearL2CR     0x803193B8 __OSCacheInit
 */
#include "port.h"

static const u32 G_OS_INITIALISED   = SMALL_DATA_BELOW(0x3940);  /* OSInit already ran */
static const u32 G_BOOT_TIME_HI     = SMALL_DATA_BELOW(0x3928);  /* __OSStartTime (system time at OSInit) */
static const u32 G_BOOT_TIME_LO     = SMALL_DATA_BELOW(0x3924);
static const u32 G_BI2_PTR          = SMALL_DATA_BELOW(0x395C);  /* pointer to the debugger / BI2 info (or the local copy below) */
static const u32 G_BI2_LOCAL        = SMALL_DATA_BELOW(0x3958);  /* local copy of the debug-monitor byte when no BI2 block */
static const u32 G_BOOT_INFO        = SMALL_DATA_BELOW(0x3960);  /* BootInfo pointer (0x80000000) */
static const u32 G_AREA_INITIALISED = SMALL_DATA_BELOW(0x383C);  /* set to 1 once the arena bounds are known */
static const u32 G_PAD_SPEC         = SMALL_DATA_BELOW(0x3754);  /* the BI2 pad-spec word */
static const u32 G_NO_DVD           = G_EXI_PROBE_ONLY_FLAG;  /* skip the DVD / interrupt-table init (__OSInIPL) */
static const u32 G_DVD_BOOTED_IPL   = SMALL_DATA_BELOW(0x3954);  /* set: write the IPL boot flag instead of a DVD inquiry */
static const u32 G_VERSION_STRING   = SMALL_DATA_BELOW(0x6458);  /* the OS version string pointer (OSRegisterVersion) */
static const u32 S_UNKNOWN_CONSOLE  = SMALL_DATA_BELOW(0x6454);  /* OSReport format for an unknown console type */

/* ---- low memory (BootInfo at 0x80000000) ---- */
enum { BI_ARENA_LO = 0x30, BI_ARENA_HI = 0x34, BI_MEM_SIZE = 0x28, BI_CONSOLE_TYPE = 0x2C, BI_BI2 = 0xF4 };
static const u32 LOWMEM            = 0x80000000u;
static const u32 LOWMEM_DEBUG_FLAG = 0x800030E8u;   /* byte: debug monitor present */
static const u32 LOWMEM_PAD_SPEC   = 0x800030E9u;   /* byte: pad spec */
static const u32 LOWMEM_BOOT_FLAG  = 0x800030E6u;   /* half: IPL boot flag (0x9000) */

/* ---- data addresses ---- */
static const u32 OS_STRINGS        = G_STR_BASE;   /* OSInit's report strings (r31) */
static const u32 CACHE_STRINGS     = G_CACHE_STRINGS;   /* the cache init's report strings */
static const u32 DVD_INQUIRY_BUF   = G_DVD_INQUIRY_BUF;   /* DVDDriveInfo buffer (32 bytes) + its command block */
static const u32 ARENA_LO_DEFAULT  = G_ARENA_LO_DEFAULT;   /* __ArenaLo (end of the DOL's bss) */
static const u32 ARENA_LO_DEBUG    = G_STACK_ADDR;   /* the alternate arena start, rounded up to 32 */
static const u32 ARENA_HI_DEFAULT  = G_ARENA_HI_DEFAULT;
static const u32 AUDIO_SAVE        = G_AUDIO_SAVE;   /* the 128 bytes of RAM the DSP init borrows */
static const u32 DSP_INIT_CODE     = G_DSP_INIT_CODE;   /* the DSP's 128-byte boot ucode */
static const u32 DSP_REGS          = 0xCC005000u;   /* DSP interface registers */
enum { DSP_MBOX_IN_HI = 0x0, DSP_MBOX_OUT_HI = 0x4, DSP_MBOX_OUT_LO = 0x6, DSP_CSR = 0xA, DSP_AR_SIZE = 0x12,
       DSP_DMA_MMADDR = 0x20, DSP_DMA_ARADDR = 0x24, DSP_DMA_CNT = 0x28 };

/* ---- callees ---- */
enum {
    FN_OSGETSYSTEMTIME = SDK___OSGetSystemTime, FN_MTMMCR0 = SDK_PPCMtmmcr0, FN_MTMMCR1 = SDK_PPCMtmmcr1, FN_MTPMC1 = SDK_PPCMtpmc1,
    FN_MTPMC2 = SDK_PPCMtpmc2, FN_MTPMC3 = SDK_PPCMtpmc3, FN_MTPMC4 = SDK_PPCMtpmc4, FN_HID0_BIT200 = PSO3_PPC_EnableHid0Bit200,
    FN_FPU_SETEXC = PSO3_Fpu_SetExceptionBit, FN_SETARENALO = 0x80318CA8u, FN_SETARENAHI = 0x80318CA0u,
    FN_OSEXCEPTIONINIT = SDK_OSExceptionInit, FN_8031D340 = 0x8031D340u, FN_OSINITALARM = SDK___OSInitAlarm,
    FN_8031B660 = 0x8031B660u, FN_OSINTERRUPTINIT = SDK___OSInterruptInit, FN_OSSETINTERRUPTHANDLER = SDK___OSSetInterruptHandler,
    FN_OSFPRINIT = SDK___OSFPRInit, FN_OSCACHEINIT = SDK___OSCacheInit, FN_EXIINIT = SDK_EXIInit, FN_SIINIT = SDK_SIInit,
    FN_OSINITRTC = SDK___OSInitRTC, FN_OSTHREADINIT = SDK___OSThreadInit, FN_OSINITAUDIO = SDK___OSInitAudioSystem,
    FN_MFHID2 = SDK_PPCMfhid2, FN_MTHID2 = SDK_PPCMthid2, FN_8031BA48 = 0x8031BA48u, FN_OSREPORT = SDK_OSReport,
    FN_OSGETARENAHI = SDK_OSGetArenaHi, FN_OSGETARENALO = SDK_OSGetArenaLo, FN_OSREGISTERVERSION = SDK_OSRegisterVersion,
    FN_8033F6B0 = 0x8033F6B0u, FN_CLEARARENA = SDK_ClearArena, FN_DVDINIT = SDK_DVDInit,
    FN_DCINVALIDATERANGE = SDK_DCInvalidateRange, FN_DVDINQUIRY = SDK_DVDInquiry, FN_MEMMOVE = SDK_memmove,
    FN_DCFLUSHRANGE = SDK_DCFlushRange, FN_OSGETTICK = SDK_OSGetTick, FN_MFL2CR = SDK_PPCMfl2cr, FN_MTL2CR = SDK_PPCMtl2cr,
    FN_EMPTYSTUB = PSO3_EmptyStub_803173b8, FN_MFHID0 = SDK_PPCMfhid0, FN_ICENABLE = 0x80319080u, FN_DCENABLE = 0x80318F44u,
    FN_MSR_READ = PSO3_Msr_Read, FN_MSR_WRITE = PSO3_Msr_Write, FN_CLEARL2CR = PSO3_PPC_ClearL2CR,
    FN_OSSETERRORHANDLER = SDK_OSSetErrorHandler,
};
static const u32 IRQ_HANDLER_8031C4FC = 0x8031C4FCu;     /* interrupt 0x16 handler (PI reset switch) */
static const u32 MACHINE_CHECK_HANDLER = SDK___OSMachineCheckHandler;
static const u32 DVD_INQUIRY_CALLBACK = PSO3_InitLowMemBootFlag;

enum { L2CR_L2E = 0x80000000u, L2CR_L2I = 0x00200000u, L2CR_L2IP = 1u, HID2_LOCKED_CACHE = 0x100F0000u };

/* ---- constants and stack slots ---- */
#define IRQ_PI_RESET_SWITCH 0x16u        /* interrupt number 0x16 (PI reset switch) */
#define IPL_BOOT_FLAG_VALUE 0x9000u      /* value of the IPL boot flag half */
#define OS_LIS_LEFTOVER     G_OS_LIS_LEFTOVER  /* r3 leftover of the original's lis, returned on the already-initialised path */
#define AUDIO_SAVE_SIZE     0x80u        /* bytes of RAM the DSP init borrows */
#define DSP_CSR_INIT        0x8AC        /* CSR value written before the DSP reset */
#define DSP_CSR_RESET       1            /* CSR bit 0: DSP reset (clears when done) */
#define DSP_CSR_ARINT       0x20         /* CSR bit 5: ARAM DMA interrupt */
#define DSP_CSR_HALT        0x800u       /* CSR bit 11: DSP halt */
#define DSP_WAIT_TICKS      0x892        /* time-base ticks to wait after the first DMA */
#define DSP_DMA_RAM_ADDR    0x01000000u  /* DMA source: RAM address of the ucode (physical) */
#define DSP_DMA_LEN         0x20         /* DMA length: 32 bytes */
enum { OSINIT_STK_R31 = 0x14, OSINIT_STK_R30 = 0x10, OSINIT_STK_R29 = 0x0C,   /* OSInit: saved r29-r31 */
       AUDIO_STK_SAVED_GPRS = 0x14,                                           /* __OSInitAudioSystem: stmw r25 */
       CACHE_STK_R31 = 0xC, CACHE_STK_R30 = 0x8 };                            /* ClearL2CR / __OSCacheInit saves */

static inline u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static inline void wr(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }
static inline u32 read_u16(CPUState* ctx, u32 a) { return mem_read16(ctx, a); }
static inline void write_u16(CPUState* ctx, u32 a, u32 v) { mem_write16(ctx, a, (u16)v); }

/* OSDisableInterrupts / OSEnableInterrupts inline (0x8031A420 / 0x8031A434), leaving r3 / r4 as the originals */
static u32 int_disable(CPUState* ctx) {
    const u32 msr = ctx->msr;
    ctx->gpr[4] = msr & ~0x8000u;
    ctx->msr = ctx->gpr[4];
    return ctx->gpr[3] = (msr >> 15) & 1u;
}
static u32 int_enable(CPUState* ctx) {
    const u32 msr = ctx->msr;
    ctx->gpr[4] = msr | 0x8000u;
    ctx->msr = ctx->gpr[4];
    return ctx->gpr[3] = (msr >> 15) & 1u;
}

/* OSReport-style varargs call: crclr cr1eq (no float arguments) before the bl */
static inline void no_float_varargs(CPUState* ctx) { ctx->cr &= ~0x02000000u; }

/* ----------------------------------------------------------------------------------------------------------------- */

/* OSInit fields (named in readability round 3). */
enum {
    BI2_DEBUG_FLAG = 0xC,   /* u32 debug-monitor flag inside the BI2 block */
    BI2_PAD_SPEC = 0x24,   /* u32 pad spec word of the BI2 block */
};

/** OSInit() - the OS boot initialisation, run once (the flag at r13-0x3940 makes later calls return at once). Records
 * the boot time, disables interrupts, clears the performance monitor, sets up the arena bounds from the BootInfo /
 * BI2 debugger block, initialises exceptions, alarms, interrupts (installs the 0x16 handler), FPRs, caches, EXI, SI,
 * RTC, threads and the audio DSP, clears HID2 bit 0x40000000, prints the banner (console type, memory size, arena),
 * registers the OS version, clears the arena, enables interrupts and, unless booted from the IPL, starts the DVD
 * driver with a drive inquiry. r3 on return: DVDInquiry's result on the full path; 0x80000000 on the IPL-boot path;
 * OSEnableInterrupts' result when __OSInIPL is set; 0x80490000 on the already-initialised path.
 * Original 0x803176BC OSInit (24-byte frame, r29-r31 saved), 246 instr. */
void port_OSInit(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x18);
    wr(ctx, sp + OSINIT_STK_R31, s31);
    wr(ctx, sp + OSINIT_STK_R30, s30);
    wr(ctx, sp + OSINIT_STK_R29, s29);
    const u32 done = rd(ctx, G_OS_INITIALISED);
    ctx->gpr[30] = DVD_INQUIRY_BUF;
    ctx->gpr[31] = OS_STRINGS;
    ctx->gpr[3] = OS_LIS_LEFTOVER;                  /* lis leftover */
    ctx->gpr[0] = done;
    if (done == 0) {
        u32 r3, r4;
        ctx->gpr[0] = 1;
        wr(ctx, G_OS_INITIALISED, 1);
        guest_call(ctx, FN_OSGETSYSTEMTIME);
        ctx->lr = SDK_OSInit + 0x40;
        wr(ctx, G_BOOT_TIME_LO, ctx->gpr[4]);
        wr(ctx, G_BOOT_TIME_HI, ctx->gpr[3]);
        int_disable(ctx);
        ctx->lr = SDK_OSInit + 0x4C;

        /* turn the performance monitor off (MMCR0/1, PMC1-4 = 0) and set the HID0 / FPU exception bits */
        guest_call(ctx, FN_MTMMCR0, 0u); ctx->lr = SDK_OSInit + 0x54;
        guest_call(ctx, FN_MTMMCR1, 0u); ctx->lr = SDK_OSInit + 0x5C;
        guest_call(ctx, FN_MTPMC1, 0u);  ctx->lr = SDK_OSInit + 0x64;
        guest_call(ctx, FN_MTPMC2, 0u);  ctx->lr = SDK_OSInit + 0x6C;
        guest_call(ctx, FN_MTPMC3, 0u);  ctx->lr = SDK_OSInit + 0x74;
        guest_call(ctx, FN_MTPMC4, 0u);  ctx->lr = SDK_OSInit + 0x7C;
        guest_call(ctx, FN_HID0_BIT200); ctx->lr = SDK_OSInit + 0x80;
        guest_call(ctx, FN_FPU_SETEXC);  ctx->lr = SDK_OSInit + 0x84;

        /* the BI2 / debugger block */
        ctx->gpr[0] = 0;
        ctx->gpr[4] = LOWMEM;
        wr(ctx, G_BI2_PTR, 0);
        wr(ctx, G_BOOT_INFO, LOWMEM);
        wr(ctx, G_AREA_INITIALISED, 0);
        r3 = rd(ctx, LOWMEM + BI_BI2);
        ctx->gpr[3] = r3;
        if (r3 != 0) {
            wr(ctx, G_BI2_PTR, r3 + BI2_DEBUG_FLAG);
            const u32 padspec = rd(ctx, r3 + BI2_PAD_SPEC);
            const u32 bi2 = rd(ctx, G_BI2_PTR);
            wr(ctx, G_PAD_SPEC, padspec);
            mem_write8(ctx, LOWMEM_DEBUG_FLAG, (u8)rd(ctx, bi2));
            ctx->gpr[0] = rd(ctx, G_PAD_SPEC) & 0xFFu;
            mem_write8(ctx, LOWMEM_PAD_SPEC, (u8)ctx->gpr[0]);
            ctx->gpr[3] = bi2;
        } else {
            ctx->gpr[0] = rd(ctx, LOWMEM + 0x34);
            if (ctx->gpr[0] != 0) {
                const u32 dbg = mem_read8(ctx, LOWMEM_DEBUG_FLAG);
                wr(ctx, G_BI2_LOCAL, dbg);
                wr(ctx, G_BI2_PTR, G_BI2_LOCAL);
                ctx->gpr[0] = mem_read8(ctx, LOWMEM_PAD_SPEC);
                wr(ctx, G_PAD_SPEC, ctx->gpr[0]);
                ctx->gpr[3] = dbg;
            }
        }

        /* arena bounds */
        ctx->gpr[0] = 1;
        r3 = rd(ctx, G_BOOT_INFO);
        wr(ctx, G_AREA_INITIALISED, 1);
        r3 = rd(ctx, r3 + BI_ARENA_LO);
        if (r3 == 0) r3 = ARENA_LO_DEFAULT;
        guest_call(ctx, FN_SETARENALO, r3);
        ctx->lr = SDK_OSInit + 0x120;
        r3 = rd(ctx, G_BOOT_INFO);
        ctx->gpr[3] = r3;
        ctx->gpr[0] = rd(ctx, r3 + BI_ARENA_LO);
        if (ctx->gpr[0] == 0) {
            r3 = rd(ctx, G_BI2_PTR);
            ctx->gpr[3] = r3;
            if (r3 != 0) {
                ctx->gpr[0] = rd(ctx, r3);
                if (ctx->gpr[0] < 2) {               /* debug monitor < 2: arena starts at the rounded alternate */
                    ctx->gpr[0] = ARENA_LO_DEBUG + 0x1F;
                    guest_call(ctx, FN_SETARENALO, ctx->gpr[0] & ~0x1Fu);
                    ctx->lr = SDK_OSInit + 0x15C;
                }
            }
        }
        r3 = rd(ctx, G_BOOT_INFO);
        r3 = rd(ctx, r3 + BI_ARENA_HI);
        if (r3 == 0) r3 = ARENA_HI_DEFAULT;
        guest_call(ctx, FN_SETARENAHI, r3);
        ctx->lr = SDK_OSInit + 0x17C;

        /* initialise the OS subsystems in the original order (exceptions, alarms, interrupts, FPRs, caches, EXI, SI, RTC, threads, audio) */
        guest_call(ctx, FN_OSEXCEPTIONINIT); ctx->lr = SDK_OSInit + 0x180;
        guest_call(ctx, FN_8031D340);        ctx->lr = SDK_OSInit + 0x184;
        guest_call(ctx, FN_OSINITALARM);     ctx->lr = SDK_OSInit + 0x188;
        guest_call(ctx, FN_8031B660);        ctx->lr = SDK_OSInit + 0x18C;
        guest_call(ctx, FN_OSINTERRUPTINIT); ctx->lr = SDK_OSInit + 0x190;
        guest_call(ctx, FN_OSSETINTERRUPTHANDLER, IRQ_PI_RESET_SWITCH, IRQ_HANDLER_8031C4FC);
        ctx->lr = SDK_OSInit + 0x1A0;
        guest_call(ctx, FN_OSFPRINIT);       ctx->lr = SDK_OSInit + 0x1A4;
        guest_call(ctx, FN_OSCACHEINIT);     ctx->lr = SDK_OSInit + 0x1A8;
        guest_call(ctx, FN_EXIINIT);         ctx->lr = SDK_OSInit + 0x1AC;
        guest_call(ctx, FN_SIINIT);          ctx->lr = SDK_OSInit + 0x1B0;
        guest_call(ctx, FN_OSINITRTC);       ctx->lr = SDK_OSInit + 0x1B4;
        guest_call(ctx, FN_OSTHREADINIT);    ctx->lr = SDK_OSInit + 0x1B8;
        guest_call(ctx, FN_OSINITAUDIO);     ctx->lr = SDK_OSInit + 0x1BC;
        const u32 hid2 = guest_call(ctx, FN_MFHID2);
        ctx->lr = SDK_OSInit + 0x1C0;
        guest_call(ctx, FN_MTHID2, hid2 & ~0x40000000u);   /* rlwinm r3,r3,0,2,0 */
        ctx->lr = SDK_OSInit + 0x1C8;
        ctx->gpr[0] = rd(ctx, G_NO_DVD);
        if (ctx->gpr[0] == 0) {
            guest_call(ctx, FN_8031BA48);
            ctx->lr = SDK_OSInit + 0x1D8;
        }

        /* print the OS banner (three report lines) */
        no_float_varargs(ctx);
        guest_call(ctx, FN_OSREPORT, OS_STRINGS + 0x44);
        ctx->lr = SDK_OSInit + 0x1E4;
        no_float_varargs(ctx);
        guest_call(ctx, FN_OSREPORT, OS_STRINGS + 0x54, OS_STRINGS + 0x6C, OS_STRINGS + 0x78);
        ctx->lr = SDK_OSInit + 0x1F8;
        no_float_varargs(ctx);
        guest_call(ctx, FN_OSREPORT, OS_STRINGS + 0x84);
        ctx->lr = SDK_OSInit + 0x204;

        /* console type */
        r3 = rd(ctx, G_BOOT_INFO);
        r4 = 0;
        if (r3 != 0) r4 = rd(ctx, r3 + BI_CONSOLE_TYPE);
        if (r3 == 0 || r4 == 0) { r3 = 0x10000000u; r4 = 0x10000002u; }
        ctx->gpr[4] = r4;
        r3 = r4 & 0xF0000000u;
        ctx->gpr[3] = r3;
        ctx->gpr[0] = 0x10000000u;
        u32 fmt = 0;                                   /* 0: the generic "unknown" report below */
        int dev_kit = 0;
        if (r3 == 0x10000000u) dev_kit = 1;
        else if ((s32)r3 > 0x10000000) { ctx->gpr[0] = 0x20000000u; dev_kit = (r3 == 0x20000000u); }
        else if (r3 == 0) fmt = OS_STRINGS + 0x94;     /* retail console */
        if (fmt != 0) {
            no_float_varargs(ctx);
            guest_call(ctx, FN_OSREPORT, fmt);
            ctx->lr = SDK_OSInit + 0x264;
        } else if (dev_kit) {
            /* r5 = the low 28 bits: the original compares it against 0x10000000 / 0x10000002 / 0x10000004 (never
             * equal for a 28-bit value, so the generic dev-kit line always prints - written out as the original) */
            const u32 kind = r4 & 0x0FFFFFFFu;
            ctx->gpr[3] = 0x10000000u;
            ctx->gpr[5] = kind;
            ctx->gpr[0] = 0x10000002u;
            u32 lr_after = 0;
            fmt = 0;
            if ((s32)kind == 0x10000002) { fmt = OS_STRINGS + 0xC0; lr_after = 0x80317988u; }
            else if ((s32)kind > 0x10000002) {
                ctx->gpr[0] = 0x10000004u;
                if ((s32)kind < 0x10000004) { fmt = OS_STRINGS + 0xD0; lr_after = 0x80317998u; }
            } else if ((s32)kind == 0x10000000) { fmt = OS_STRINGS + 0xA0; lr_after = 0x80317968u; }
            else if ((s32)kind > 0x10000000) { fmt = OS_STRINGS + 0xB0; lr_after = 0x80317978u; }
            if (fmt != 0) {
                no_float_varargs(ctx);
                guest_call(ctx, FN_OSREPORT, fmt);
                ctx->lr = lr_after;
            } else {
                no_float_varargs(ctx);
                ctx->gpr[6] = kind;
                guest_call(ctx, FN_OSREPORT, OS_STRINGS + 0xE0, kind - 3, r4, kind);
                ctx->lr = SDK_OSInit + 0x2F8;
            }
        } else {
            no_float_varargs(ctx);
            guest_call(ctx, FN_OSREPORT, S_UNKNOWN_CONSOLE, r4);   /* r4 = the console type */
            ctx->lr = SDK_OSInit + 0x308;
        }

        /* memory size and arena */
        r4 = rd(ctx, G_BOOT_INFO);
        no_float_varargs(ctx);
        ctx->gpr[0] = rd(ctx, r4 + BI_MEM_SIZE);
        guest_call(ctx, FN_OSREPORT, OS_STRINGS + 0xFC, ctx->gpr[0] >> 20);   /* MB */
        ctx->lr = SDK_OSInit + 0x320;
        const u32 arena_hi = guest_call(ctx, FN_OSGETARENAHI);
        ctx->lr = SDK_OSInit + 0x324;
        ctx->gpr[29] = arena_hi;
        const u32 arena_lo = guest_call(ctx, FN_OSGETARENALO);
        ctx->lr = SDK_OSInit + 0x32C;
        no_float_varargs(ctx);
        guest_call(ctx, FN_OSREPORT, OS_STRINGS + 0x10C, arena_lo, arena_hi);
        ctx->lr = SDK_OSInit + 0x340;
        guest_call(ctx, FN_OSREGISTERVERSION, rd(ctx, G_VERSION_STRING));
        ctx->lr = SDK_OSInit + 0x348;

        r3 = rd(ctx, G_BI2_PTR);
        ctx->gpr[3] = r3;
        if (r3 != 0) {
            ctx->gpr[0] = rd(ctx, r3);
            if (ctx->gpr[0] >= 2) {
                guest_call(ctx, FN_8033F6B0, r3);
                ctx->lr = SDK_OSInit + 0x364;
            }
        }
        guest_call(ctx, FN_CLEARARENA);
        ctx->lr = SDK_OSInit + 0x368;
        int_enable(ctx);
        ctx->lr = SDK_OSInit + 0x36C;

        ctx->gpr[0] = rd(ctx, G_NO_DVD);
        if (ctx->gpr[0] == 0) {
            guest_call(ctx, FN_DVDINIT);
            ctx->lr = SDK_OSInit + 0x37C;
            ctx->gpr[0] = rd(ctx, G_DVD_BOOTED_IPL);
            if (ctx->gpr[0] != 0) {
                ctx->gpr[0] = IPL_BOOT_FLAG_VALUE;
                ctx->gpr[3] = LOWMEM;
                write_u16(ctx, LOWMEM_BOOT_FLAG, IPL_BOOT_FLAG_VALUE);
            } else {
                guest_call(ctx, FN_DCINVALIDATERANGE, DVD_INQUIRY_BUF, 0x20u);
                ctx->lr = SDK_OSInit + 0x3A8;
                guest_call(ctx, FN_DVDINQUIRY, DVD_INQUIRY_BUF + 0x20, DVD_INQUIRY_BUF, DVD_INQUIRY_CALLBACK);
                ctx->lr = SDK_OSInit + 0x3BC;
            }
        }
    }
    ctx->gpr[29] = s29;
    ctx->gpr[30] = s30;
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0;
    ctx->lr = lr0;
    port_frame_leave(ctx, 0x18);
}

/* ----------------------------------------------------------------------------------------------------------------- */

/** __OSInitAudioSystem() - boot the audio DSP: save the 128 bytes at 0x81000000 at the top of the arena, copy the
 * DSP's boot ucode there and flush it, reset the DSP (CSR 0x8AC | 1, wait for the reset bit to clear), wait for the
 * mailbox, DMA the ucode to ARAM and wait ~0x892 ticks, redo the DMA, run the halt / reset handshake on the CSR and
 * the outgoing mailbox, reset the DSP again, and copy the saved 128 bytes back. Every DSP register access is kept as
 * the original (16-bit CSR / mailbox, 32-bit DMA registers). The polling loops spin on what the host's MMIO answers.
 * r3 = memmove's result (0x81000000). Original 0x80318CB0 (48-byte frame, r25-r31 saved), 111 instr. */
void port_OSInitAudioSystem(CPUState* ctx)
{
    const u32 lr0 = ctx->lr;
    u32 saved[7];
    for (int i = 0; i < 7; i++) saved[i] = ctx->gpr[25 + i];
    const u32 sp = port_frame_enter(ctx, 0x30);
    for (int i = 0; i < 7; i++) wr(ctx, sp + AUDIO_STK_SAVED_GPRS + 4u * (u32)i, saved[i]);   /* stmw r25,0x14(r1) */

    const u32 hi = guest_call(ctx, FN_OSGETARENAHI);
    ctx->lr = SDK___OSInitAudioSystem + 0x14;
    guest_call(ctx, FN_MEMMOVE, hi - AUDIO_SAVE_SIZE, AUDIO_SAVE, AUDIO_SAVE_SIZE);
    ctx->lr = SDK___OSInitAudioSystem + 0x24;
    guest_call(ctx, FN_MEMMOVE, AUDIO_SAVE, DSP_INIT_CODE, AUDIO_SAVE_SIZE);
    ctx->lr = SDK___OSInitAudioSystem + 0x38;
    guest_call(ctx, FN_DCFLUSHRANGE, AUDIO_SAVE, AUDIO_SAVE_SIZE);
    ctx->lr = SDK___OSInitAudioSystem + 0x44;

    const u32 csr = DSP_REGS + DSP_CSR;
    u32 v;
    write_u16(ctx, DSP_REGS + DSP_AR_SIZE, 0x43);
    ctx->gpr[31] = csr;
    write_u16(ctx, csr, DSP_CSR_INIT);
    write_u16(ctx, csr, read_u16(ctx, csr) | DSP_CSR_RESET);                       /* DSP reset */
    while (read_u16(ctx, csr) & DSP_CSR_RESET) { }
    write_u16(ctx, DSP_REGS + DSP_MBOX_IN_HI, 0);
    ctx->gpr[4] = 0xCC000000u;
    for (;;) {                                                /* wait for the DSP's outgoing mailbox */
        ctx->gpr[30] = DSP_REGS + DSP_MBOX_OUT_HI;
        const u32 mhi = read_u16(ctx, DSP_REGS + DSP_MBOX_OUT_HI);
        ctx->gpr[29] = DSP_REGS + DSP_MBOX_OUT_LO;
        const u32 mlo = read_u16(ctx, DSP_REGS + DSP_MBOX_OUT_LO);
        ctx->gpr[3] = mhi;
        ctx->gpr[0] = (mhi << 16) | mlo;
        if (!(ctx->gpr[0] & 0x80000000u)) break;
    }
    ctx->gpr[27] = DSP_REGS + DSP_DMA_MMADDR;                 /* the DMA: RAM 0x01000000 -> ARAM 0, 32 bytes */
    wr(ctx, DSP_REGS + DSP_DMA_MMADDR, DSP_DMA_RAM_ADDR);
    ctx->gpr[26] = DSP_REGS + DSP_DMA_ARADDR;
    wr(ctx, DSP_REGS + DSP_DMA_ARADDR, 0);
    ctx->gpr[25] = DSP_REGS + DSP_DMA_CNT;
    wr(ctx, DSP_REGS + DSP_DMA_CNT, DSP_DMA_LEN);
    do { v = read_u16(ctx, csr); } while (!(v & DSP_CSR_ARINT));           /* wait for the ARAM DMA interrupt */
    write_u16(ctx, csr, v);
    const u32 t0 = guest_call(ctx, FN_OSGETTICK);
    ctx->lr = SDK___OSInitAudioSystem + 0xE4;
    ctx->gpr[28] = t0;
    for (;;) {
        const u32 t = guest_call(ctx, FN_OSGETTICK);
        ctx->lr = SDK___OSInitAudioSystem + 0xEC;
        ctx->gpr[0] = t - t0;
        if ((s32)ctx->gpr[0] >= DSP_WAIT_TICKS) break;
    }
    wr(ctx, DSP_REGS + DSP_DMA_MMADDR, DSP_DMA_RAM_ADDR);
    ctx->gpr[3] = 0;
    wr(ctx, DSP_REGS + DSP_DMA_ARADDR, 0);
    wr(ctx, DSP_REGS + DSP_DMA_CNT, DSP_DMA_LEN);
    do { v = read_u16(ctx, csr); } while (!(v & DSP_CSR_ARINT));
    write_u16(ctx, csr, v);
    write_u16(ctx, csr, read_u16(ctx, csr) & ~DSP_CSR_HALT);                 /* release the DSP halt */
    while (read_u16(ctx, csr) & 0x400) { }
    write_u16(ctx, csr, read_u16(ctx, csr) & ~0x4u);
    do { v = read_u16(ctx, DSP_REGS + DSP_MBOX_OUT_HI); } while (!(v & 0x8000));   /* the DSP's answer */
    ctx->gpr[5] = v & 0xFFFF;
    v = read_u16(ctx, csr);
    ctx->gpr[4] = read_u16(ctx, DSP_REGS + DSP_MBOX_OUT_LO);
    write_u16(ctx, csr, v | 4);
    write_u16(ctx, csr, DSP_CSR_INIT);
    write_u16(ctx, csr, read_u16(ctx, csr) | DSP_CSR_RESET);                       /* reset again */
    while (read_u16(ctx, csr) & DSP_CSR_RESET) { }
    ctx->gpr[0] = 0;

    const u32 hi2 = guest_call(ctx, FN_OSGETARENAHI);
    ctx->lr = SDK___OSInitAudioSystem + 0x198;
    guest_call(ctx, FN_MEMMOVE, AUDIO_SAVE, hi2 - AUDIO_SAVE_SIZE, AUDIO_SAVE_SIZE);   /* r3 = memmove's result */
    ctx->lr = SDK___OSInitAudioSystem + 0x1A8;

    for (int i = 0; i < 7; i++) ctx->gpr[25 + i] = saved[i];
    ctx->gpr[0] = lr0;
    ctx->lr = lr0;
    port_frame_leave(ctx, 0x30);
}

/* ----------------------------------------------------------------------------------------------------------------- */

/** DCEnable-style helper: sync, HID0 |= 0x4000 (data cache enable). HID0 is not modelled by the recompiler: the read
 * gives 0 and the write does nothing, so r3 = 0x4000. Original 0x80318F44, 5 instr. */
void port_DCEnable_80318F44(CPUState* ctx)
{
    /* sync: no-op */
    ctx->gpr[3] = 0 | 0x4000u;          /* mfspr r3,HID0 (unsupported: 0); ori 0x4000; mtspr HID0 (unsupported) */
}

/** ICInvalidateRange(addr, n) - invalidate the instruction-cache lines covering [addr, addr + n). icbi is a no-op in
 * the recompiled code; what stays is the register state: nothing for n == 0, else r5 = addr & 31, r4 = the line
 * count, r3 = addr + 32 * count, ctr = 0 (a count of 0 from a wrapped n loops 2^32 times and leaves r3 unchanged,
 * which the formula also gives). Original 0x8031903C ICInvalidateRange, 13 instr. */
void port_ICInvalidateRange(CPUState* ctx)
{
    if (ctx->gpr[4] == 0) return;
    ctx->gpr[5] = ctx->gpr[3] & 31u;
    ctx->gpr[4] = (ctx->gpr[4] + ctx->gpr[5] + 31u) >> 5;
    /* the icbi loop: icbi is a no-op here */
    ctx->gpr[3] += 32u * ctx->gpr[4];
    ctx->ctr = 0;
    /* sync; isync: no-ops */
}

/** ICFlashInvalidate() - HID0 |= 0x800 (flash-invalidate the instruction cache). HID0 reads 0 and ignores writes in
 * the recompiled code, so r3 = 0x800. Original 0x80319070 ICFlashInvalidate, 4 instr. */
void port_ICFlashInvalidate(CPUState* ctx)
{
    ctx->gpr[3] = 0 | 0x800u;           /* mfspr HID0 (unsupported: 0); ori; mtspr (unsupported) */
}

/** ICEnable-style helper: isync, HID0 |= 0x8000 (instruction cache enable). r3 = 0x8000 (HID0 unmodelled, reads 0).
 * Original 0x80319080, 5 instr. */
void port_ICEnable_80319080(CPUState* ctx)
{
    /* isync: no-op */
    ctx->gpr[3] = 0 | 0x8000u;          /* mfspr HID0 (unsupported: 0); ori; mtspr (unsupported) */
}

/** The locked-cache enable core (called by LCEnable with interrupts off): MSR |= 0x1000 (ME), store the first 32 KB of
 * RAM out of the data cache (dcbt / dcbst: no-ops in the recompiled code, the loop only counts), HID2 |= 0x100F0000
 * (locked cache on, DMA queue length, error enables), map DBAT3 to 0xE0000000 (unsupported mtspr: nothing), then
 * dcbz_l the 512 lines of the 16 KB scratchpad (the runtime's ppc_dcbz_l: marks the line valid and zeroes it). If a
 * dcbz_l raises an exception the original returns at once (as the chunk does). Registers left: r3 = 0xE0004000,
 * r4 = the new HID2, r5 = the new MSR, r6 = 0, ctr = 0. Original 0x80319094 (no frame), 51 instr. */
void port_LCEnableCore_80319094(CPUState* ctx)
{
    /* step 1: set MSR bit 0x1000 */
    ctx->gpr[5] = ctx->msr | 0x1000u;
    ctx->msr = ctx->gpr[5];
    /* dcbt / dcbst over 0x80000000 .. +0x8000: no-ops, the loop leaves r3 = 0x80008000, ctr = 0 */
    ctx->gpr[3] = 0x80000000u + 0x400u * 32u;
    ctx->gpr[4] = 0x400;
    ctx->ctr = 0;
    ctx->gpr[4] = ctx->hid2 | HID2_LOCKED_CACHE;
    ctx->hid2 = ctx->gpr[4];
    /* nops; DBAT3L = 0xE0000002, DBAT3U = 0xE00001FE (unsupported mtspr: nothing); isync: no-op */
    ctx->gpr[3] = 0xE0000002u | 0x1FEu;
    ctx->gpr[3] = 0xE0000000u;
    ctx->gpr[6] = 512;
    ctx->ctr = 512;
    ctx->gpr[6] = 0;
    do {
        ppc_dcbz_l(ctx, ctx->gpr[6] + ctx->gpr[3], 0x80319120u);
        if (ctx->exception) return;
        ctx->gpr[3] += 32u;
    } while (--ctx->ctr != 0);
    /* nops */
}

/* ----------------------------------------------------------------------------------------------------------------- */

/** ClearL2CR() - invalidate the L2 cache: disable it (L2CR &= ~L2E), start a global invalidate (L2CR |= L2I), wait
 * while L2IP (bit 0x1) reads set, clear L2I, then report (empty stub, message at 0x8048B838) for as long as L2IP stays
 * set. r3 = the last PPCMfl2cr value. Original 0x803191C0 PSO3_PPC_ClearL2CR (16-byte frame, r31 saved), 38 instr. */
void port_PPC_ClearL2CR(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    wr(ctx, sp + CACHE_STK_R31, s31);
    u32 l2cr;
    /* step 1: disable the L2 cache */
    /* sync: no-op */
    l2cr = guest_call(ctx, FN_MFL2CR);   ctx->lr = PSO3_PPC_ClearL2CR + 0x18;
    guest_call(ctx, FN_MTL2CR, l2cr & ~L2CR_L2E);
    ctx->lr = PSO3_PPC_ClearL2CR + 0x20;
    /* sync: no-op */
    l2cr = guest_call(ctx, FN_MFL2CR);   ctx->lr = PSO3_PPC_ClearL2CR + 0x28;
    guest_call(ctx, FN_MTL2CR, l2cr | L2CR_L2I);
    ctx->lr = PSO3_PPC_ClearL2CR + 0x30;
    /* step 2: wait for the invalidate-in-progress bit to drop */
    do {
        l2cr = guest_call(ctx, FN_MFL2CR);
        ctx->lr = PSO3_PPC_ClearL2CR + 0x3C;
        ctx->gpr[0] = l2cr & L2CR_L2IP;
    } while (ctx->gpr[0] != 0);
    l2cr = guest_call(ctx, FN_MFL2CR);   ctx->lr = PSO3_PPC_ClearL2CR + 0x4C;
    guest_call(ctx, FN_MTL2CR, l2cr & ~L2CR_L2I);   /* rlwinm r3,r3,0,11,9 */
    ctx->lr = PSO3_PPC_ClearL2CR + 0x54;
    /* step 3: clear the invalidate bit, then report while L2IP is still set */
    ctx->gpr[31] = CACHE_STRINGS;
    for (;;) {
        l2cr = guest_call(ctx, FN_MFL2CR);
        ctx->lr = PSO3_PPC_ClearL2CR + 0x78;
        ctx->gpr[0] = l2cr & L2CR_L2IP;
        if (ctx->gpr[0] == 0) break;
        no_float_varargs(ctx);
        guest_call(ctx, FN_EMPTYSTUB, CACHE_STRINGS);
        ctx->lr = PSO3_PPC_ClearL2CR + 0x74;
    }
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0;
    ctx->lr = lr0;
    port_frame_leave(ctx, 0x10);
}

/** __OSCacheInit() - enable the instruction cache if HID0 bit 0x8000 is clear and the data cache if bit 0x4000 is
 * clear (each with a report through the empty stub); if the L2 cache is off (L2CR bit 0x80000000 clear): with
 * MSR = 0x30, disable and invalidate it (ClearL2CR), restore the MSR, then enable it (L2E set, L2I clear) and report;
 * finally install __OSMachineCheckHandler as error handler 1 (machine check) and report. r3 = the empty stub's result.
 * Original 0x803193B8 __OSCacheInit (16-byte frame, r30/r31 saved), 61 instr. */
void port_OSCacheInit(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    wr(ctx, sp + CACHE_STK_R31, s31);
    wr(ctx, sp + CACHE_STK_R30, s30);
    ctx->gpr[31] = CACHE_STRINGS;
    u32 v;

    v = guest_call(ctx, FN_MFHID0);
    ctx->lr = SDK___OSCacheInit + 0x20;
    ctx->gpr[0] = v & 0x8000u;
    if (ctx->gpr[0] == 0) {                                   /* instruction cache off: enable it */
        guest_call(ctx, FN_ICENABLE);
        ctx->lr = SDK___OSCacheInit + 0x30;
        no_float_varargs(ctx);
        guest_call(ctx, FN_EMPTYSTUB, CACHE_STRINGS + 0x1AC);
        ctx->lr = SDK___OSCacheInit + 0x3C;
    }
    v = guest_call(ctx, FN_MFHID0);
    ctx->lr = SDK___OSCacheInit + 0x40;
    ctx->gpr[0] = v & 0x4000u;
    if (ctx->gpr[0] == 0) {                                   /* data cache off: enable it */
        guest_call(ctx, FN_DCENABLE);
        ctx->lr = SDK___OSCacheInit + 0x50;
        no_float_varargs(ctx);
        guest_call(ctx, FN_EMPTYSTUB, CACHE_STRINGS + 0x1C8);
        ctx->lr = SDK___OSCacheInit + 0x5C;
    }
    v = guest_call(ctx, FN_MFL2CR);
    ctx->lr = SDK___OSCacheInit + 0x60;
    ctx->gpr[0] = v & L2CR_L2E;
    if (ctx->gpr[0] == 0) {                                   /* L2 off: invalidate and enable it */
        const u32 msr = guest_call(ctx, FN_MSR_READ);
        ctx->lr = SDK___OSCacheInit + 0x70;
        ctx->gpr[30] = msr;
        /* sync: no-op */
        guest_call(ctx, FN_MSR_WRITE, 0x30u);
        ctx->lr = SDK___OSCacheInit + 0x80;
        /* sync; sync: no-ops */
        v = guest_call(ctx, FN_MFL2CR);
        ctx->lr = SDK___OSCacheInit + 0x8C;
        guest_call(ctx, FN_MTL2CR, v & ~L2CR_L2E);
        ctx->lr = SDK___OSCacheInit + 0x94;
        /* sync: no-op */
        guest_call(ctx, FN_CLEARL2CR);
        ctx->lr = SDK___OSCacheInit + 0x9C;
        guest_call(ctx, FN_MSR_WRITE, msr);
        ctx->lr = SDK___OSCacheInit + 0xA4;
        v = guest_call(ctx, FN_MFL2CR);
        ctx->lr = SDK___OSCacheInit + 0xA8;
        ctx->gpr[0] = v | L2CR_L2E;
        guest_call(ctx, FN_MTL2CR, ctx->gpr[0] & ~L2CR_L2I);
        ctx->lr = SDK___OSCacheInit + 0xB4;
        no_float_varargs(ctx);
        guest_call(ctx, FN_EMPTYSTUB, CACHE_STRINGS + 0x1E4);
        ctx->lr = SDK___OSCacheInit + 0xC0;
    }
    guest_call(ctx, FN_OSSETERRORHANDLER, 1u, MACHINE_CHECK_HANDLER);
    ctx->lr = SDK___OSCacheInit + 0xD0;
    no_float_varargs(ctx);
    guest_call(ctx, FN_EMPTYSTUB, CACHE_STRINGS + 0x1FC);
    ctx->lr = SDK___OSCacheInit + 0xDC;

    ctx->gpr[30] = s30;
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0;
    ctx->lr = lr0;
    port_frame_leave(ctx, 0x10);
}
