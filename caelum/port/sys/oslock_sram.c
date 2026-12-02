/* l2 - logic batch 2 (pso_ep3_hw_sdk_boundary.md step 3, 2026-11-22): the Dolphin OS SRAM settings module (OSRtc.c)
 * as readable C. The SDK keeps a RAM copy of the console's battery-backed SRAM (sound mode, language, PAL 60 Hz, the
 * wireless controller IDs) in its control block; reading a setting locks that copy, reads it and unlocks it without a
 * write-back. Writing a setting unlocks with "commit", which recomputes the checksum and writes the SRAM over EXI -
 * that hardware path stays the original (UnlockSram with commit != 0 runs the recompiled body). OSGetEuRgb60Mode
 * alone runs every frame (the PAL frame-step code asks it).
 *
 *   0x8031CB34 __OSLockSram       0x8031CB90 __OSLockSramEx      0x8031CBEC UnlockSram        0x8031CEF4 __OSUnlockSram
 *   0x8031CF18 __OSUnlockSramEx   0x8031CF3C __OSSyncSram        0x8031CF4C OSGetSoundMode    0x8031CFCC OSSetSoundMode
 *   0x8031D070 OSGetLanguage      0x8031D0DC OSGetEuRgb60Mode    0x8031D14C OSSetEuRgb60Mode  0x8031D1F0 OSGetWirelessID
 *   0x8031D274 OSSetWirelessID
 */
#include "port.h"

static const u32 SCB = G_RTC_SRAM_CB;               /* SramControlBlock: sram[20] +0, sramEx +20, enabled +68, locked +72, sync +76 */
enum { SRAM_EX = 20, SCB_ENABLED = 68, SCB_LOCKED = 72, SCB_SYNC = 76 };
enum { SRAM_NTD = 17, SRAM_LANGUAGE = 18, SRAM_FLAGS = 19, SRAMEX_WIRELESS_ID = 28 };
static const u32 FN_UNLOCKSRAM = 0x8031CBECu;

#define MSR_EE 0x8000u              /* PowerPC MSR external-interrupt-enable bit (bit 15 from the LSB) */
#define SRAM_FLAG_STEREO 4u         /* SRAM flags byte, bit 2: 1 = stereo sound, 0 = mono */
#define SRAM_NTD_EURGB60 0x40u      /* SRAM byte 17, bit 6: PAL 60 Hz (EuRGB60) chosen */
#define SRAM_NTD_EURGB60_SHIFT 6
#define SOUND_MODE_SHIFT 2          /* sound-mode argument -> bit 2 of the flags byte */

static inline u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static inline void wr(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }

/* OSDisableInterrupts / OSRestoreInterrupts (0x8031A420 / 0x8031A448) and the registers they leave */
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

/* LockSram(offset): the RAM copy (+ offset), or 0 when it is already locked (interrupts restored then) */
static u32 lock_sram(CPUState* ctx, u32 offset) {
    const u32 level = int_disable(ctx);                     /* interrupts off while the control block is touched */
    ctx->gpr[4] = SCB + SCB_LOCKED;
    if (rd(ctx, SCB + SCB_LOCKED) != 0) {
        int_restore(ctx, level);
        return 0;
    }
    wr(ctx, SCB + SCB_ENABLED, level);                       /* remember the interrupt state for the unlock */
    ctx->gpr[0] = 1;
    wr(ctx, SCB + SCB_LOCKED, 1);
    return SCB + offset;
}
/* UnlockSram(commit, offset) through its port (so a commit reaches the original's EXI write-back) -> sync */
static u32 unlock_sram(CPUState* ctx, u32 commit, u32 offset, u32 ret) {
    const u32 r = guest_call(ctx, FN_UNLOCKSRAM, commit, offset);
    ctx->lr = ret;
    return r;
}

/* a small frame with saved callee-saved registers, as the originals' prologues write them */
typedef struct { u32 sp, lr0, saved[3]; int n; } Frame;
static Frame frame_open(CPUState* ctx, u32 size, int nsave) {
    Frame f = { 0, ctx->lr, { ctx->gpr[31], ctx->gpr[30], ctx->gpr[29] }, nsave };
    f.sp = port_frame_enter(ctx, size);
    for (int i = 0; i < nsave; i++) wr(ctx, f.sp + size - 4 - 4 * (u32)i, f.saved[i]);
    return f;
}
static void frame_close(CPUState* ctx, const Frame* f, u32 size) {
    for (int i = 0; i < f->n; i++) ctx->gpr[31 - i] = f->saved[i];
    ctx->gpr[0] = f->lr0; ctx->lr = f->lr0;
    port_frame_leave(ctx, size);
}

/** __OSLockSram() -> the SRAM copy, or 0 if locked. Original 0x8031CB34 (16-byte frame). */
void port_OSLockSram(CPUState* ctx) {
    Frame f = frame_open(ctx, 16, 1);
    ctx->gpr[31] = SCB;
    const u32 p = lock_sram(ctx, 0);
    ctx->gpr[3] = p;
    frame_close(ctx, &f, 16);
}
/** __OSLockSramEx() -> the extended SRAM copy (+20), or 0 if locked. Original 0x8031CB90 (16-byte frame). */
void port_OSLockSramEx(CPUState* ctx) {
    Frame f = frame_open(ctx, 16, 1);
    ctx->gpr[31] = SCB;
    const u32 p = lock_sram(ctx, SRAM_EX);
    ctx->gpr[3] = p;
    frame_close(ctx, &f, 16);
}

/** UnlockSram(commit, offset) -> the sync flag. Without commit: unlock and restore interrupts. With commit the
 * original runs (checksums, then the EXI write-back of the bytes from `offset`). Original 0x8031CBEC (48-byte frame). */
void port_UnlockSram(CPUState* ctx) {
    if (ctx->gpr[3] != 0) {                                  /* commit: the hardware path */
        guest_call_original(ctx, FN_UNLOCKSRAM, ctx->gpr[3], ctx->gpr[4]);
        return;
    }
    const u32 lr0 = ctx->lr;
    const u32 sp = port_frame_enter(ctx, 48);
    for (u32 r = 27; r <= 31; r++) wr(ctx, sp + 28 + 4 * (r - 27), ctx->gpr[r]);   /* stmw r27 */
    ctx->gpr[0] = 0;
    wr(ctx, SCB + SCB_LOCKED, 0);
    int_restore(ctx, rd(ctx, SCB + SCB_ENABLED));
    ctx->gpr[3] = rd(ctx, SCB + SCB_SYNC);
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 48);
}

/** __OSUnlockSram(commit) = UnlockSram(commit, 0). Original 0x8031CEF4 (8-byte frame). */
void port_OSUnlockSram(CPUState* ctx) {
    Frame f = frame_open(ctx, 8, 0);
    unlock_sram(ctx, ctx->gpr[3], 0, 0x8031CF08u);
    frame_close(ctx, &f, 8);
}
/** __OSUnlockSramEx(commit) = UnlockSram(commit, 20). Original 0x8031CF18 (8-byte frame). */
void port_OSUnlockSramEx(CPUState* ctx) {
    Frame f = frame_open(ctx, 8, 0);
    unlock_sram(ctx, ctx->gpr[3], SRAM_EX, 0x8031CF2Cu);
    frame_close(ctx, &f, 8);
}
/** __OSSyncSram() -> the sync flag. Original 0x8031CF3C. */
void port_OSSyncSram(CPUState* ctx) { ctx->gpr[3] = rd(ctx, SCB + SCB_SYNC); }

/** OSGetSoundMode() -> 1 stereo / 0 mono (SRAM flags bit 2). Original 0x8031CF4C (32-byte frame). */
void port_OSGetSoundMode(CPUState* ctx) {
    Frame f = frame_open(ctx, 32, 1);
    const u32 p = lock_sram(ctx, 0);
    ctx->gpr[31] = p;
    const u32 v = (mem_read8(ctx, p + SRAM_FLAGS) & SRAM_FLAG_STEREO) ? 1u : 0u;
    ctx->gpr[31] = v;
    unlock_sram(ctx, 0, 0, 0x8031CFB4u);
    ctx->gpr[3] = v;
    frame_close(ctx, &f, 32);
}
/** OSSetSoundMode(mode) - flags bit 2; committed only when it changes. Original 0x8031CFCC (32-byte frame). */
void port_OSSetSoundMode(CPUState* ctx) {
    const u32 bit = (ctx->gpr[3] << SOUND_MODE_SHIFT) & SRAM_FLAG_STEREO;
    Frame f = frame_open(ctx, 32, 2);
    ctx->gpr[30] = bit;
    const u32 p = lock_sram(ctx, 0);
    ctx->gpr[31] = p;
    const u32 flags = mem_read8(ctx, p + SRAM_FLAGS);
    if (bit == (flags & SRAM_FLAG_STEREO)) unlock_sram(ctx, 0, 0, 0x8031D034u);
    else {
        mem_write8(ctx, p + SRAM_FLAGS, (u8)(flags & ~SRAM_FLAG_STEREO));
        mem_write8(ctx, p + SRAM_FLAGS, (u8)(mem_read8(ctx, p + SRAM_FLAGS) | bit));
        unlock_sram(ctx, 1, 0, 0x8031D058u);
    }
    frame_close(ctx, &f, 32);
}
/** OSGetLanguage() -> the SRAM language byte. Original 0x8031D070 (24-byte frame). */
void port_OSGetLanguage(CPUState* ctx) {
    Frame f = frame_open(ctx, 24, 1);
    const u32 p = lock_sram(ctx, 0);
    const u32 v = mem_read8(ctx, p + SRAM_LANGUAGE);
    ctx->gpr[31] = v;
    unlock_sram(ctx, 0, 0, 0x8031D0C4u);
    ctx->gpr[3] = v;
    frame_close(ctx, &f, 24);
}
/** OSGetEuRgb60Mode() -> 1 when PAL 60 Hz is chosen (SRAM byte 17, bit 6). Original 0x8031D0DC (24-byte frame). */
void port_OSGetEuRgb60Mode(CPUState* ctx) {
    Frame f = frame_open(ctx, 24, 1);
    const u32 p = lock_sram(ctx, 0);
    const u32 v = (mem_read8(ctx, p + SRAM_NTD) >> SRAM_NTD_EURGB60_SHIFT) & 1u;
    ctx->gpr[31] = v;
    unlock_sram(ctx, 0, 0, 0x8031D134u);
    ctx->gpr[3] = v;
    frame_close(ctx, &f, 24);
}
/** OSSetEuRgb60Mode(on) - byte 17 bit 6; committed only when it changes. Original 0x8031D14C (32-byte frame). */
void port_OSSetEuRgb60Mode(CPUState* ctx) {
    const u32 bit = (ctx->gpr[3] << SRAM_NTD_EURGB60_SHIFT) & SRAM_NTD_EURGB60;
    Frame f = frame_open(ctx, 32, 2);
    ctx->gpr[30] = bit;
    const u32 p = lock_sram(ctx, 0);
    ctx->gpr[31] = p;
    const u32 ntd = mem_read8(ctx, p + SRAM_NTD);
    if (bit == (ntd & SRAM_NTD_EURGB60)) unlock_sram(ctx, 0, 0, 0x8031D1B4u);
    else {
        mem_write8(ctx, p + SRAM_NTD, (u8)(ntd & ~SRAM_NTD_EURGB60));
        mem_write8(ctx, p + SRAM_NTD, (u8)(mem_read8(ctx, p + SRAM_NTD) | bit));
        unlock_sram(ctx, 1, 0, 0x8031D1D8u);
    }
    frame_close(ctx, &f, 32);
}
/** OSGetWirelessID(chan) -> the u16 ID of a WaveBird channel (extended SRAM). Original 0x8031D1F0 (32-byte frame). */
void port_OSGetWirelessID(CPUState* ctx) {
    const u32 chan = ctx->gpr[3];
    Frame f = frame_open(ctx, 32, 2);
    ctx->gpr[30] = chan;
    const u32 p = lock_sram(ctx, SRAM_EX);
    const u32 v = mem_read16(ctx, p + chan * 2u + SRAMEX_WIRELESS_ID);
    ctx->gpr[31] = v;
    unlock_sram(ctx, 0, SRAM_EX, 0x8031D258u);
    ctx->gpr[3] = v;
    frame_close(ctx, &f, 32);
}
/** OSSetWirelessID(chan, id) - committed only when it changes. Original 0x8031D274 (40-byte frame). */
void port_OSSetWirelessID(CPUState* ctx) {
    const u32 chan = ctx->gpr[3], id = ctx->gpr[4];
    Frame f = frame_open(ctx, 40, 3);
    ctx->gpr[30] = id; ctx->gpr[29] = chan;
    const u32 p = lock_sram(ctx, SRAM_EX);
    const u32 at = p + chan * 2u + SRAMEX_WIRELESS_ID;
    if (mem_read16(ctx, at) == (id & 0xFFFFu)) unlock_sram(ctx, 0, SRAM_EX, 0x8031D304u);
    else {
        mem_write16(ctx, at, (u16)id);
        unlock_sram(ctx, 1, SRAM_EX, 0x8031D2F4u);
    }
    frame_close(ctx, &f, 40);
}
