/* l5 - logic batch 5 (pso_ep3_hw_sdk_boundary.md step 3, 2026-11-22): the JoyBus link layer the game polls every frame
 * for each controller port (the GBA / keyboard-style link library at 0x803A0xxx), as readable C. Logic around the
 * serial interface: the SI calls (SIGetTypeAsync, the channel-busy test, SIGetStatus, SIGetResponse, SIDisablePolling)
 * and the library's own transfer callbacks are still called as the original calls them.
 *
 * On the PC no link device answers - the SI transfers never complete - so every poll takes the "no device" exit; the
 * device paths (response checksum, the key queue) are written from the code and only that exit is exercised by runs.
 *
 *   0x803A02B0 Link_GetStatusAsync   0x803A05BC Link_Transfer   0x803A074C Link_UpdateKeys   0x803A0A24 Link_Poll
 */
#include "port.h"

static const u32 LINK = G_LINK;              /* per channel, 104 bytes */
enum { LK_STATE = 0, LK_OUT3 = 3, LK_RESP = 7, LK_W1 = 16, LK_W2 = 20, LK_CALLBACK = 24, LK_STATUS = 28, LK_PROC = 48,
       LK_PREV_KEYS = 52, LK_KEYS = 56, LK_QUEUE = 60, LK_QCOUNT = 92, LK_QHEAD = 96, LK_BYTES = 104 };
static const u32 G_LINK_ENABLED = SMALL_DATA_BELOW(12260);     /* channel bits with link polling on */
enum { FN_DEFAULT_CB = 0x803A02ACu, FN_STATUS_PROC = 0x803A0194u, FN_TYPE_CB = 0x803A049Cu, FN_KEYS_IN = 0x803A0630u,
       FN_SIGETTYPEASYNC = 0x803E474Cu, FN_SIBUSY = 0x803E31B8u, FN_SIGETSTATUS = 0x803E3D4Cu,
       FN_SIGETRESPONSE = SDK_SIGetResponse, FN_SIDISABLEPOLLING = SDK_SIDisablePolling, FN_MEMSET = SDK_memset,
       FN_MEMMOVE = SDK_memmove, FN_MEMCPY = SDK_memcpy, FN_UPDATE_KEYS = 0x803A074Cu, FN_TRANSFER = 0x803A05BCu };
enum { LINK_BUSY = -2, LINK_QUEUE_FULL = -4 };
enum { LINK_QUEUE_SIZE = 32 };         /* key queue entries (ring buffer at LK_QUEUE) */
enum { KEY_RELEASED = 0x80 };          /* bit 7 of a queued key code: the key went up */
enum { LINK_NUM_KEYS = 4 };            /* key bytes per poll (LK_KEYS / LK_PREV_KEYS) */
enum { MSR_EE = 0x8000 };              /* PowerPC MSR external-interrupt-enable bit */
/* stack slots (offsets from the frame pointer), per function */
enum { XFER_FRAME = 48, XFER_SAVED_R27 = 28 };
enum { STATUS_FRAME = 40, STATUS_SAVED_R29 = 28, STATUS_SAVED_R30 = 32, STATUS_SAVED_R31 = 36 };
enum { KEYS_FRAME = 24, KEYS_SAVED_R31 = 20 };
enum { POLL_FRAME = 56, POLL_RESPONSE = 20, POLL_SAVED_R27 = 36 };
/* response word 0 flags of Link_Poll (from the device) */
enum { RESP_VALID = 0x80000000u, RESP_RESET_REQUEST = 0x20000000u, RESP_ERROR = 0x10000000u };
enum { SI_STATUS_DEVICE_GONE = 8 };    /* SIGetStatus bit: the device went away */

static inline u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static inline void wr(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }
static inline u32 link(u32 chan) { return LINK + chan * LK_BYTES; }

static u32 int_disable(CPUState* ctx) {
    const u32 msr = ctx->msr;
    ctx->gpr[4] = msr & ~(u32)MSR_EE;
    ctx->msr = ctx->gpr[4];
    return ctx->gpr[3] = (msr >> 15) & 1u;
}
static void int_restore(CPUState* ctx, u32 level) {
    const u32 msr = ctx->msr;
    ctx->gpr[4] = msr;
    ctx->gpr[5] = level ? (msr | (u32)MSR_EE) : (msr & ~(u32)MSR_EE);
    ctx->msr = ctx->gpr[5];
    ctx->gpr[3] = (msr >> 15) & 1u;
}
static u32 call(CPUState* ctx, u32 fn, u32 ret, int n, u32 a, u32 b, u32 c, u32 d) {
    u32 r;
    if (n == 0) r = guest_call(ctx, fn, ctx->gpr[3]);
    else if (n == 1) r = guest_call(ctx, fn, a);
    else if (n == 2) r = guest_call(ctx, fn, a, b);
    else if (n == 3) r = guest_call(ctx, fn, a, b, c);
    else r = guest_call(ctx, fn, a, b, c, d);
    ctx->lr = ret;
    return r;
}

/** Link_Transfer(chan, w1, w2, proc) -> 0 - set up a transfer (output / input lengths, the completion proc) and start it
 * with SIGetTypeAsync. Original 0x803A05BC (48-byte frame, r27-r31 saved). */
void port_Link_Transfer(CPUState* ctx)
{
    const u32 chan = ctx->gpr[3], w1 = ctx->gpr[4], w2 = ctx->gpr[5], proc = ctx->gpr[6], lr0 = ctx->lr;
    u32 save[5];
    for (u32 r = 27; r <= 31; r++) save[r - 27] = ctx->gpr[r];
    const u32 sp = port_frame_enter(ctx, XFER_FRAME);
    for (u32 r = 27; r <= 31; r++) wr(ctx, sp + XFER_SAVED_R27 + 4 * (r - 27), ctx->gpr[r]);
    /* the channel's link record, then mask interrupts while it is modified */
    const u32 lk = link(chan);
    ctx->gpr[27] = chan; ctx->gpr[28] = w1; ctx->gpr[29] = w2; ctx->gpr[30] = lk;
    const u32 level = int_disable(ctx);
    /* remember the completion proc and transfer lengths, then start the transfer by asking the SI for the device type */
    wr(ctx, lk + LK_PROC, proc);
    ctx->gpr[31] = level;
    wr(ctx, lk + LK_W1, w1);
    wr(ctx, lk + LK_W2, w2);
    call(ctx, FN_SIGETTYPEASYNC, 0x803A0610u, 2, chan, FN_TYPE_CB, 0, 0);
    /* unmask interrupts, restore r27-r31 and return 0 */
    int_restore(ctx, level);
    for (u32 r = 27; r <= 31; r++) ctx->gpr[r] = save[r - 27];
    ctx->gpr[3] = 0;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, XFER_FRAME);
}

/** Link_GetStatusAsync(chan, callback or 0) -> 0, or -2 while a request is outstanding: claim the channel's callback
 * slot, mark the output byte and start a status transfer (1 byte out, 3 in). Original 0x803A02B0 (40-byte frame). */
void port_Link_GetStatusAsync(CPUState* ctx)
{
    const u32 chan = ctx->gpr[3], cb = ctx->gpr[4], lr0 = ctx->lr;
    const u32 s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, STATUS_FRAME);
    wr(ctx, sp + STATUS_SAVED_R31, s31); wr(ctx, sp + STATUS_SAVED_R30, s30); wr(ctx, sp + STATUS_SAVED_R29, s29);
    const u32 lk = link(chan);
    ctx->gpr[29] = chan; ctx->gpr[30] = lk;
    /* claim the callback slot (the default callback when none is given); -2 if it is taken */
    u32 ret = cb != 0 ? cb : FN_DEFAULT_CB;
    const u32 level = int_disable(ctx);
    if (rd(ctx, lk + LK_CALLBACK) != 0) ret = (u32)LINK_BUSY;
    else { wr(ctx, lk + LK_CALLBACK, ret); ret = 0; }
    int_restore(ctx, level);
    ctx->gpr[31] = ret;
    /* slot claimed: mark the output byte and start the 1-byte-out / 3-bytes-in transfer */
    if (ret == 0) {
        mem_write8(ctx, lk + LK_OUT3, 0xFF);
        ret = call(ctx, FN_TRANSFER, 0x803A0348u, 4, chan, 1, 3, FN_STATUS_PROC);
    }
    ctx->gpr[3] = ret;
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, STATUS_FRAME);
}

/* queue a key code (bit 7 set: released) if there is room; false when the 32-entry queue is full */
static bool queue_key(CPUState* ctx, u32 lk, u32 code) {
    const u32 n = rd(ctx, lk + LK_QCOUNT);
    if (n >= LINK_QUEUE_SIZE) return false;
    mem_write8(ctx, lk + LK_QUEUE + ((rd(ctx, lk + LK_QHEAD) + n) & (LINK_QUEUE_SIZE - 1u)), (u8)code);
    wr(ctx, lk + LK_QCOUNT, rd(ctx, lk + LK_QCOUNT) + 1);
    return true;
}
/* the index of `code` among the four bytes at `at`, or 4 */
static u32 find_key(CPUState* ctx, u32 at, u32 code) {
    u32 i = 0;
    while (i < 4 && mem_read8(ctx, at + i) != code) i++;
    return i;
}

/** Link_UpdateKeys(chan) - after a poll: on an error status the key sets are cleared; for a connected device (state 1
 * or 2) the new key bytes come in (0x803A0630) and the keys that went up (code | 0x80) and down are queued; a full
 * queue sets status -4. Original 0x803A074C (24-byte frame). */
void port_Link_UpdateKeys(CPUState* ctx)
{
    const u32 lk = link(ctx->gpr[3]), lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, KEYS_FRAME);
    wr(ctx, sp + KEYS_SAVED_R31, s31);
    ctx->gpr[31] = lk;
    if ((s32)rd(ctx, lk + LK_STATUS) == -1) {
        call(ctx, FN_MEMSET, 0x803A078Cu, 3, lk + LK_PREV_KEYS, 0, 4, 0);
        call(ctx, FN_MEMSET, 0x803A079Cu, 3, lk + LK_KEYS, 0, 4, 0);
    }
    const u32 state = mem_read8(ctx, lk + LK_STATE);
    if (rd(ctx, lk + LK_STATUS) == 0 && state < 3 && state >= 1) {
        call(ctx, FN_KEYS_IN, 0x803A07C8u, 1, lk, 0, 0, 0);
        for (u32 i = 0; i < LINK_NUM_KEYS && rd(ctx, lk + LK_QCOUNT) < LINK_QUEUE_SIZE; i++) {   /* keys released since the last poll */
            const u32 code = mem_read8(ctx, lk + LK_PREV_KEYS + i);
            if (code != 0 && find_key(ctx, lk + LK_KEYS, code) == 4 && !queue_key(ctx, lk, code | KEY_RELEASED)) {
                wr(ctx, lk + LK_STATUS, (u32)LINK_QUEUE_FULL);
                goto done;
            }
        }
        ctx->ctr = 4;
        for (u32 i = 0; i < 4; i++, ctx->ctr--) {                      /* keys newly down */
            const u32 code = mem_read8(ctx, lk + LK_KEYS + i);
            if (code != 0 && find_key(ctx, lk + LK_PREV_KEYS, code) == 4 && !queue_key(ctx, lk, code)) {
                wr(ctx, lk + LK_STATUS, (u32)LINK_QUEUE_FULL);
                goto done;
            }
        }
    }
done:
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, KEYS_FRAME);
}

/** Link_Poll(chan, keys out or 0) -> the channel status: 0 a valid response (stored at +7), -1 no device / not
 * enabled / gone (polling stopped), -2 channel busy, -3 bad or missing response, -128 the device asked to be reset
 * (polling stopped); then Link_UpdateKeys and the four current key bytes to `out`. Original 0x803A0A24 (56-byte
 * frame, r27-r31 saved; the response lands on the frame at +20). */
void port_Link_Poll(CPUState* ctx)
{
    const u32 chan = ctx->gpr[3], out = ctx->gpr[4], lr0 = ctx->lr;
    u32 save[5];
    for (u32 r = 27; r <= 31; r++) save[r - 27] = ctx->gpr[r];
    const u32 sp = port_frame_enter(ctx, POLL_FRAME);
    for (u32 r = 27; r <= 31; r++) wr(ctx, sp + POLL_SAVED_R27 + 4 * (r - 27), ctx->gpr[r]);
    ctx->gpr[27] = chan; ctx->gpr[28] = out;
    const u32 level = int_disable(ctx);
    const u32 lk = link(chan), bit = 0x80000000u >> chan;
    ctx->gpr[29] = level; ctx->gpr[30] = bit; ctx->gpr[31] = lk;
    /* pick the channel status: not connected, busy, polling off, device gone, or the response's validity */
    const u32 state = mem_read8(ctx, lk + LK_STATE);
    const u32 resp = sp + POLL_RESPONSE;
    if (state != 1 && state != 2) wr(ctx, lk + LK_STATUS, (u32)-1);
    else if (call(ctx, FN_SIBUSY, 0x803A0A84u, 1, chan, 0, 0, 0) != 0) wr(ctx, lk + LK_STATUS, (u32)-2);
    else if (!(rd(ctx, G_LINK_ENABLED) & bit)) wr(ctx, lk + LK_STATUS, (u32)-1);
    else if (call(ctx, FN_SIGETSTATUS, 0x803A0AB8u, 1, chan, 0, 0, 0) & SI_STATUS_DEVICE_GONE) {   /* the device went away */
        call(ctx, FN_SIGETRESPONSE, 0x803A0ACCu, 2, chan, resp, 0, 0);
        call(ctx, FN_SIDISABLEPOLLING, 0x803A0AD4u, 1, bit, 0, 0, 0);
        wr(ctx, G_LINK_ENABLED, rd(ctx, G_LINK_ENABLED) & ~bit);
        mem_write8(ctx, lk + LK_STATE, 0);
        wr(ctx, lk + LK_STATUS, (u32)-1);
    } else {
        const u32 got = call(ctx, FN_SIGETRESPONSE, 0x803A0B00u, 2, chan, resp, 0, 0);
        const u32 r0 = rd(ctx, resp);
        s32 st;
        if (got == 0 || !(r0 & RESP_VALID)) st = -3;
        else if (r0 & RESP_RESET_REQUEST) st = -128;
        else if (r0 & RESP_ERROR) st = -3;
        else {                                               /* the response's check byte: XOR of the 7 others */
            const u32 r1 = rd(ctx, resp + 4);
            const u32 x = (r0 >> 24) ^ ((r0 >> 16) & 0xFFu) ^ ((r0 >> 8) & 0xFFu) ^ (r0 & 0xFFu) ^ (r1 >> 24) ^
                          ((r1 >> 16) & 0xFFu) ^ ((r1 >> 8) & 0xFFu);
            st = x == (r1 & 0xFFu) ? 0 : -3;
        }
        wr(ctx, lk + LK_STATUS, (u32)st);
        if (st == 0) call(ctx, FN_MEMMOVE, 0x803A0BE0u, 3, lk + LK_RESP, resp, 8, 0);
        else if (st == -128) {                               /* reset request: stop polling the channel */
            call(ctx, FN_SIDISABLEPOLLING, 0x803A0BB8u, 1, bit, 0, 0, 0);
            wr(ctx, G_LINK_ENABLED, rd(ctx, G_LINK_ENABLED) & ~bit);
            mem_write8(ctx, lk + LK_STATE, 0);
        }
    }
    /* turn the new status into key events, and hand the current key bytes to the caller */
    call(ctx, FN_UPDATE_KEYS, 0x803A0BE8u, 1, chan, 0, 0, 0);
    if (out != 0) call(ctx, FN_MEMCPY, 0x803A0C00u, 3, out, lk + LK_KEYS, 4, 0);
    const u32 status = rd(ctx, lk + LK_STATUS);
    ctx->gpr[27] = status;
    int_restore(ctx, level);
    ctx->gpr[3] = status;
    for (u32 r = 27; r <= 31; r++) ctx->gpr[r] = save[r - 27];
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, POLL_FRAME);
}
