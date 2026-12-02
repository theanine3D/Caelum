/* hw2a - Dolphin SDK PPC special-register accessors (PPCArch.c) and OS boot initialisation (OS.c / OSExceptionInit),
 * ported exactly as the recompiled chunk (chunk_0195_text1_80316680.c) behaves on the host (temp/hw2/HW_RULES.md):
 *   - mfmsr / mtmsr use ctx->msr, mfhid2 / mthid2 ctx->hid2, mtgqr ctx->gqr[];
 *   - the recompiler does not model HID0, L2CR, DEC, MMCR0/1, PMC1-4, WPAR or the DI config path: an "unsupported mfspr"
 *     reads 0, an "unsupported mtspr" does nothing - the ports do the same;
 *   - sync is a no-op (comment only).
 *
 *   0x80317208 PSO3_Msr_Read     0x80317210 PSO3_Msr_Write    0x80317218 PPCMfhid0    0x80317220 PPCMthid0
 *   0x80317228 PPCMfl2cr         0x80317230 PPCMtl2cr         0x80317238 PPCMtdec     0x8031725C PPCMtmmcr0
 *   0x80317264 PPCMtmmcr1        0x8031726C PPCMtpmc1         0x80317274 PPCMtpmc2    0x8031727C PPCMtpmc3
 *   0x80317284 PPCMtpmc4         0x803172D4 PPCMfhid2         0x803172DC PPCMthid2    0x803172E4 PPCMtwpar
 *   0x80317408 __OSPSInit        0x80317A94 OSExceptionInit   0x80317E60 (GQR / HID2 init)
 *   0x80317EB4 __OSGetDIConfig
 */
#include <string.h>
#include "port.h"

static inline u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static inline void wr(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }
static inline f64 f64_from_bits(u64 bits) { f64 v; memcpy(&v, &bits, sizeof v); return v; }
static inline u64 f64_to_bits(f64 v) { u64 b; memcpy(&b, &v, sizeof b); return b; }

/* ======================================================================================================================
 * PPCArch accessors. Each original is two instructions (the access + blr).
 * ==================================================================================================================== */

/** PPCMfmsr() -> the machine state register. Original 0x80317208 PSO3_Msr_Read, 2 instructions. */
void port_Msr_Read(CPUState* ctx) { ctx->gpr[3] = ctx->msr; }

/** PPCMtmsr(value): sets the machine state register (r3 is left as the argument). Original 0x80317210 PSO3_Msr_Write,
 * 2 instructions. */
void port_Msr_Write(CPUState* ctx) { ctx->msr = ctx->gpr[3]; }

/** PPCMfhid0() -> HID0. The recompiler does not model HID0 ("unsupported mfspr 1008"): reads 0. Original 0x80317218
 * PPCMfhid0, 2 instructions. */
void port_PPCMfhid0(CPUState* ctx) { ctx->gpr[3] = 0; }

/** PPCMthid0(value): HID0 write - unsupported mtspr 1008 in the recompiled code, nothing happens. Original 0x80317220
 * PPCMthid0, 2 instructions. */
void port_PPCMthid0(CPUState* ctx) { (void)ctx; /* mtspr 1008 (HID0): unsupported on the host */ }

/** PPCMfl2cr() -> L2CR. Unsupported mfspr 1017: reads 0. Original 0x80317228 PPCMfl2cr, 2 instructions. */
void port_PPCMfl2cr(CPUState* ctx) { ctx->gpr[3] = 0; }

/** PPCMtl2cr(value): L2 cache control write - unsupported mtspr 1017, nothing happens. Original 0x80317230 PPCMtl2cr,
 * 2 instructions. */
void port_PPCMtl2cr(CPUState* ctx) { (void)ctx; /* mtspr 1017 (L2CR): unsupported on the host */ }

/** PPCMtdec(value): decrementer write - unsupported mtspr 22, nothing happens. Original 0x80317238 PPCMtdec,
 * 2 instructions. */
void port_PPCMtdec(CPUState* ctx) { (void)ctx; /* mtspr 22 (DEC): unsupported on the host */ }

/** PPCMtmmcr0(value): performance monitor control 0 - unsupported mtspr 952. Original 0x8031725C, 2 instructions. */
void port_PPCMtmmcr0(CPUState* ctx) { (void)ctx; /* mtspr 952 (MMCR0): unsupported on the host */ }

/** PPCMtmmcr1(value): performance monitor control 1 - unsupported mtspr 956. Original 0x80317264, 2 instructions. */
void port_PPCMtmmcr1(CPUState* ctx) { (void)ctx; /* mtspr 956 (MMCR1): unsupported on the host */ }

/** PPCMtpmc1(value): performance counter 1 - unsupported mtspr 953. Original 0x8031726C, 2 instructions. */
void port_PPCMtpmc1(CPUState* ctx) { (void)ctx; /* mtspr 953 (PMC1): unsupported on the host */ }

/** PPCMtpmc2(value): performance counter 2 - unsupported mtspr 954. Original 0x80317274, 2 instructions. */
void port_PPCMtpmc2(CPUState* ctx) { (void)ctx; /* mtspr 954 (PMC2): unsupported on the host */ }

/** PPCMtpmc3(value): performance counter 3 - unsupported mtspr 957. Original 0x8031727C, 2 instructions. */
void port_PPCMtpmc3(CPUState* ctx) { (void)ctx; /* mtspr 957 (PMC3): unsupported on the host */ }

/** PPCMtpmc4(value): performance counter 4 - unsupported mtspr 958. Original 0x80317284, 2 instructions. */
void port_PPCMtpmc4(CPUState* ctx) { (void)ctx; /* mtspr 958 (PMC4): unsupported on the host */ }

/** PPCMfhid2() -> HID2 (paired-single / locked-cache / write-gather enables). Original 0x803172D4 PPCMfhid2,
 * 2 instructions. */
void port_PPCMfhid2(CPUState* ctx) { ctx->gpr[3] = ctx->hid2; }

/** PPCMthid2(value): sets HID2 (r3 left as the argument). Original 0x803172DC PPCMthid2, 2 instructions. */
void port_PPCMthid2(CPUState* ctx) { ctx->hid2 = ctx->gpr[3]; }

/** PPCMtwpar(addr): write-gather pipe address - unsupported mtspr 921, nothing happens. Original 0x803172E4 PPCMtwpar,
 * 2 instructions. */
void port_PPCMtwpar(CPUState* ctx) { (void)ctx; /* mtspr 921 (WPAR): unsupported on the host */ }

/* ======================================================================================================================
 * __OSPSInit - the FPU register initialisation at boot (the SDK's __OSFPRInit body under this symbol)
 * ==================================================================================================================== */

static const u32 HID2_PSE_SHIFT = 29;               /* HID2 bit 2 (0x20000000): paired singles enabled */
static const u32 MSR_FP = 0x2000u;                  /* MSR[FP]: floating point available */
static const u32 PS_ZERO_PAIR = G_PS_ZERO_PAIR;        /* SMALL_DATA_BELOW: the paired-single pair loaded into every FPR (psq_l, GQR0) */
static const u32 FPR_INIT_DOUBLE = SMALL_DATA_BELOW(14672);      /* SMALL_DATA_BELOW 0x8057E5D0: the double loaded into every FPR and FPSCR */

/** __OSPSInit(): enables the FPU (MSR[FP]); if paired singles are enabled in HID2, loads the pair at 0x8057E5D8 with
 * psq_l (GQR 0) into f0 and copies both lanes into f1..f31; then loads the double at 0x8057E5D0 into f0 and copies it
 * (lane 0 only, fmr) into f1..f31, and finally writes FPSCR from it (mtfsf 0xFF). Overwrites f0..f31 including the
 * callee-saved f14..f31, as the original does (boot only). r3 = the HID2 PSE bit (0 or 1). Original 0x80317408
 * __OSPSInit, 74 instructions. */
void port_OSPSInit(CPUState* ctx)
{
    ctx->msr |= MSR_FP;
    const u32 pse = (ctx->hid2 >> HID2_PSE_SHIFT) & 1u;     /* rlwinm. r3, hid2, 3, 31, 31 */
    ctx->gpr[3] = pse;
    if (pse != 0) {
        ctx->gpr[3] = PS_ZERO_PAIR;
        ppc_psq_load(ctx, 0u, PS_ZERO_PAIR, false, 0u, false, 0x80317428u);
        for (u32 f = 1; f < 32; f++) {                       /* ps_mr fN, f0 */
            ctx->fpr[f] = ctx->fpr[0];
            ctx->ps1[f] = ctx->ps1[0];
        }
    }
    ctx->fpr[0] = f64_from_bits(mem_read64(ctx, FPR_INIT_DOUBLE));
    for (u32 f = 1; f < 32; f++) ctx->fpr[f] = ctx->fpr[0];  /* fmr fN, f0 (lane 1 untouched) */
    /* mtfsf 0xFF, f0: all eight FPSCR fields from the low word of f0 */
    ctx->fpscr = (u32)f64_to_bits(ctx->fpr[0]);
    ppc_fpscr_updated(ctx);
}

/* ======================================================================================================================
 * OSExceptionInit
 * ==================================================================================================================== */

static const u32 FN_OSREPORT_STUB = PSO3_EmptyStub_803173b8;     /* PSO3_EmptyStub_803173b8: OSReport, compiled out (spills args) */
static const u32 FN_DB_IS_MARKED = PSO3_Bits_TestGlobalBit;      /* PSO3_Bits_TestGlobalBit: __DBIsExceptionMarked(n) */
static const u32 FN_MEMMOVE = SDK_memmove;           /* memmove(dst, src, n) */
static const u32 FN_DCFLUSH_NOSYNC = SDK_DCFlushRangeNoSync;    /* DCFlushRangeNoSync(addr, len) */
static const u32 FN_ICINVALIDATE = SDK_ICInvalidateRange;      /* ICInvalidateRange(addr, len) */
static const u32 FN_SET_EXC_HANDLER = SDK___OSSetExceptionHandler;   /* __OSSetExceptionHandler(n, handler) */

static const u32 LOWMEM_DB_INTEGRATOR = 0x80000060u; /* the debugger hook vector in low memory */
static const u32 OS_DB_INTEGRATOR = 0x80317D14u;     /* __OSDBIntegrator code ... */
static const u32 OS_DB_JUMP = 0x80317D38u;           /* ... up to __OSDBJump (one `bla 0x60` instruction) */
static const u32 OS_DB_JUMP_END = SDK___OSSetExceptionHandler;
static const u32 OS_EV_START = 0x80317D6Cu;          /* __OSEVStart: the exception vector template ... */
static const u32 OS_EV_END = 0x80317E04u;            /* ... __OSEVEnd */
static const u32 OS_EV_SETNUMBER = 0x80317DD4u;      /* the template's `li r3, <exception number>` instruction */
static const u32 OS_DB_JUMP_POINT = 0x80317DC4u;     /* the template slot that gets __OSDBJump or a nop */
static const u32 OS_DEFAULT_HANDLER = 0x80317E08u;   /* the default exception handler installed for all 15 */
static const u32 PPC_NOP = 0x60000000u;              /* `ori r0, r0, 0` */
static const u32 EXC_TABLE_ADDR = 0x80003000u;       /* OSExceptionTable in low memory */
static const u32 G_EXC_TABLE = SMALL_DATA_BELOW(14652);           /* SMALL_DATA_BELOW 0x8057E5E4: OSExceptionTable pointer */
static const u32 G_DB_INTERFACE = SMALL_DATA_BELOW(14684);        /* SMALL_DATA_BELOW 0x8057E5C4: __DBInterface (DBInterface*), +0 = debugger state (>= 2: exceptions may be marked) */
static const u32 STR_BASE = G_STR_BASE;             /* OSExceptionInit's string / table block */
static const u32 STR_INSTALL_DBINT = STR_BASE + 352; /* "Installing OSDBIntegrator\n" */
static const u32 STR_DB_EXC = STR_BASE + 380;        /* ">>> OSINIT: exception %d commandeered by TRK\n" */
static const u32 STR_DB_JUMP = STR_BASE + 428;       /* ">>> OSINIT: exception %d vectored to debugger\n" */
static const u32 STR_DONE = STR_BASE + 476;          /* "Exceptions initialized...\n" */
static const u32 EXC_VECTOR_OFFSETS = STR_BASE + 292; /* u32[15] low-memory offsets of the exception vectors (0x100 ... 0x1700) */
static const u32 OS_EXCEPTION_COUNT = 15;

/* cr6 cleared before every call of the varargs OSReport stub (crxor 6,6,6: "no float arguments") */
static inline void clear_cr6(CPUState* ctx) { ctx->cr &= ~0x02000000u; }

/* copy code to `dst`, then make it visible to instruction fetch: memmove, DCFlushRangeNoSync, sync, ICInvalidateRange
 * (the three calls with their return addresses `ret` = address after each bl) */
static void install_code(CPUState* ctx, u32 dst, u32 src, u32 len, u32 ret_copy, u32 ret_flush, u32 ret_inval)
{
    guest_call(ctx, FN_MEMMOVE, dst, src, len);
    ctx->lr = ret_copy;
    guest_call(ctx, FN_DCFLUSH_NOSYNC, dst, len);
    ctx->lr = ret_flush;
    /* sync: no-op */
    guest_call(ctx, FN_ICINVALIDATE, dst, len);
    ctx->lr = ret_inval;
}

/** OSExceptionInit(): installs the 15 PowerPC exception vectors in low memory.
 *  1. If the debugger hook word at 0x80000060 is 0, reports and copies __OSDBIntegrator (0x24 bytes) there (copy,
 *     flush, invalidate).
 *  2. For each exception n = 0..14: if a debugger interface exists (__DBInterface && its +0 >= 2) and the debugger
 *     has marked n, it only reports that n is commandeered. Otherwise it patches the template's `li r3, n`
 *     (OS_EV_SETNUMBER = original word | n), and either copies __OSDBJump into the template slot (n marked, with a
 *     report) or fills that slot with nops; then copies the template (0x98 bytes) to 0x80000000 + offset[n] and
 *     flushes / invalidates it.
 *  3. Sets OSExceptionTable = 0x80003000, installs the default handler for all 15 exceptions, restores the template
 *     word and reports "initialized".
 * Callee-saved r20..r31 hold the original's values across every call and are restored at the end. r3 = the last
 * report's string (the OSReport stub leaves it). Original 0x80317A94 OSExceptionInit, 170 instructions
 * (56-byte frame, stmw r20). */
void port_OSExceptionInit(CPUState* ctx)
{
    enum { FRAME = 56, STK_SAVED_R20 = 8 };              /* STK_SAVED_R20: stmw r20..r31 area in the frame */
    const u32 lr0 = ctx->lr;
    u32 saved_r20_r31[12];
    for (u32 r = 0; r < 12; r++) saved_r20_r31[r] = ctx->gpr[20 + r];
    const u32 sp = port_frame_enter(ctx, FRAME);
    for (u32 r = 0; r < 12; r++) wr(ctx, sp + STK_SAVED_R20 + 4 * r, saved_r20_r31[r]);   /* stmw r20, 8(r1) */

    /* load the debugger hook word and the template's `li r3` word; park the constants in the callee-saved registers
     * the original uses (r20..r30) */
    const u32 db_hook = rd(ctx, LOWMEM_DB_INTEGRATOR);
    const u32 template_word = rd(ctx, OS_EV_SETNUMBER);
    const u32 template_len = OS_EV_END - OS_EV_START;
    ctx->gpr[30] = OS_EV_SETNUMBER;
    ctx->gpr[25] = template_word;
    ctx->gpr[24] = OS_EV_START;
    ctx->gpr[29] = STR_BASE;
    ctx->gpr[23] = template_len;
    ctx->gpr[20] = LOWMEM_DB_INTEGRATOR;

    /* 1. the debugger integrator hook */
    if (db_hook == 0) {
        clear_cr6(ctx);
        guest_call(ctx, FN_OSREPORT_STUB, STR_INSTALL_DBINT, OS_EV_END, OS_EV_START);
        ctx->lr = SDK_OSExceptionInit + 0x5C;
        const u32 len = OS_DB_JUMP - OS_DB_INTEGRATOR;
        ctx->gpr[21] = len;
        install_code(ctx, LOWMEM_DB_INTEGRATOR, OS_DB_INTEGRATOR, len, 0x80317B10u, 0x80317B1Cu, 0x80317B2Cu);
    }

    /* 2. the vectors: one copy of the template per exception, each with its own exception number patched in */
    const u32 jump_len = OS_DB_JUMP_END - OS_DB_JUMP;
    ctx->gpr[31] = OS_DB_JUMP;
    ctx->gpr[28] = EXC_VECTOR_OFFSETS;
    ctx->gpr[27] = jump_len;
    ctx->gpr[21] = OS_DB_JUMP_POINT;
    ctx->gpr[22] = PPC_NOP;
    for (u32 n = 0; (n & 0xFFu) < OS_EXCEPTION_COUNT; n++) {
        ctx->gpr[26] = n;
        ctx->gpr[28] = EXC_VECTOR_OFFSETS + 4 * n;
        const u32 dbi = rd(ctx, G_DB_INTERFACE);
        if (dbi != 0 && rd(ctx, dbi) >= 2) {
            if (guest_call(ctx, FN_DB_IS_MARKED, n) != 0) {      /* the debugger owns this exception */
                ctx->lr = SDK_OSExceptionInit + 0xEC;
                clear_cr6(ctx);
                guest_call(ctx, FN_OSREPORT_STUB, STR_DB_EXC, n & 0xFFu);
                ctx->lr = SDK_OSExceptionInit + 0x104;
                continue;
            }
            ctx->lr = SDK_OSExceptionInit + 0xEC;
        }
        const u32 num = n & 0xFFu;
        ctx->gpr[20] = num;
        wr(ctx, OS_EV_SETNUMBER, template_word | num);          /* li r3, n */
        const u32 marked = guest_call(ctx, FN_DB_IS_MARKED, n);
        ctx->lr = SDK_OSExceptionInit + 0x11C;
        if (marked != 0) {                                       /* vector it to the debugger */
            clear_cr6(ctx);
            guest_call(ctx, FN_OSREPORT_STUB, STR_DB_JUMP, num);
            ctx->lr = SDK_OSExceptionInit + 0x134;
            guest_call(ctx, FN_MEMMOVE, OS_DB_JUMP_POINT, OS_DB_JUMP, jump_len);
            ctx->lr = SDK_OSExceptionInit + 0x144;
        } else if (jump_len > 0) {                               /* nop out the debugger jump slot */
            const u32 words = (jump_len + 3) >> 2;
            for (u32 i = 0; i < words; i++) wr(ctx, OS_DB_JUMP_POINT + 4 * i, PPC_NOP);
            ctx->ctr = 0;                                        /* the bdnz loops run out */
        }
        const u32 dst = rd(ctx, EXC_VECTOR_OFFSETS + 4 * n) + 0x80000000u;
        ctx->gpr[20] = dst;
        install_code(ctx, dst, OS_EV_START, template_len, 0x80317C80u, 0x80317C8Cu, 0x80317C9Cu);
    }
    ctx->gpr[26] = OS_EXCEPTION_COUNT;
    ctx->gpr[28] = EXC_VECTOR_OFFSETS + 4 * OS_EXCEPTION_COUNT;

    /* 3. the handler table: point OSExceptionTable at 0x80003000 and install the default handler for every exception */
    wr(ctx, G_EXC_TABLE, EXC_TABLE_ADDR);
    ctx->gpr[23] = OS_DEFAULT_HANDLER;
    for (u32 n = 0; n < OS_EXCEPTION_COUNT; n++) {
        ctx->gpr[20] = n;
        guest_call(ctx, FN_SET_EXC_HANDLER, n, OS_DEFAULT_HANDLER);
        ctx->lr = SDK_OSExceptionInit + 0x24C;
    }
    ctx->gpr[20] = OS_EXCEPTION_COUNT;
    wr(ctx, OS_EV_SETNUMBER, template_word);                    /* restore the template */
    clear_cr6(ctx);
    guest_call(ctx, FN_OSREPORT_STUB, STR_DONE);
    ctx->lr = SDK_OSExceptionInit + 0x26C;

    for (u32 r = 0; r < 12; r++) ctx->gpr[20 + r] = saved_r20_r31[r];   /* lmw r20, 8(r1) */
    port_frame_leave(ctx, FRAME);
    ctx->lr = ctx->gpr[0] = lr0;
}

/* ======================================================================================================================
 * GQR / HID2 init and __OSGetDIConfig
 * ==================================================================================================================== */

static const u32 FN_PPC_MFHID2 = SDK_PPCMfhid2, FN_PPC_MTHID2 = SDK_PPCMthid2, FN_IC_FLASH_INVALIDATE = SDK_ICFlashInvalidate;
static const u32 HID2_PSE_LSQE = 0xA0000000u;        /* HID2: paired singles enable + quantized load/store enable */

/** Enables paired singles and quantized load/store in HID2 (PPCMthid2(PPCMfhid2() | 0xA0000000)), flash-invalidates
 * the instruction cache (ICFlashInvalidate), and zeroes all eight graphics quantization registers GQR0..7.
 * r3 = 0. Original 0x80317E60 (unnamed, boot-time paired-single setup), 21 instructions, 8-byte frame. */
void port_OS_InitPairedSingleGqr(CPUState* ctx)
{
    enum { FRAME = 8 };
    const u32 lr0 = ctx->lr;
    port_frame_enter(ctx, FRAME);
    const u32 hid2 = guest_call(ctx, FN_PPC_MFHID2);
    ctx->lr = 0x80317E70u;
    guest_call(ctx, FN_PPC_MTHID2, hid2 | HID2_PSE_LSQE);
    ctx->lr = 0x80317E78u;
    guest_call(ctx, FN_IC_FLASH_INVALIDATE);
    ctx->lr = 0x80317E7Cu;
    /* sync: no-op */
    ctx->gpr[3] = 0;                                          /* value written to every GQR */
    for (u32 i = 0; i < 8; i++) ctx->gqr[i] = 0;              /* mtgqr0..7 r3 */
    port_frame_leave(ctx, FRAME);
    ctx->lr = ctx->gpr[0] = lr0;
}

static const u32 DI_CONFIG_REG = 0xCC006024u;        /* DI register 9 (DICFG): drive configuration */

/** __OSGetDIConfig() -> the low byte of the DVD interface config register (0xCC006024, MMIO read). Original
 * 0x80317EB4 __OSGetDIConfig, 5 instructions. */
void port_OSGetDIConfig(CPUState* ctx)
{
    /* read the DI config register; r0 keeps the whole word, r3 returns only the low byte */
    const u32 cfg = mem_read32(ctx, DI_CONFIG_REG);
    ctx->gpr[0] = cfg;
    ctx->gpr[3] = cfg & 0xFFu;
}
