/* l6f - logic batch L6 (vendor / SDK code, 2026-11-22): a network-settings string setter, the EXI library's interrupt
 * mask and device-ID query, and the SI library's timed transfer and controller-type queries, as readable C.
 *
 * All hardware access of these functions happens in their callees (EXISelect / EXIImm / __SITransfer ...), which are
 * still called as the originals call them; what is here is the SDK's bookkeeping in guest RAM (the EXI control blocks,
 * the SI packet / type / alarm tables) and its interrupt critical sections, mirrored inline with the registers that
 * OSDisableInterrupts / OSRestoreInterrupts leave (they only flip MSR[EE]).
 *
 *   0x803E0AA4 ntUtl_SetString     0x803E10D0 SetExiInterruptMask   0x803E26FC EXIGetID
 *   0x803E4184 SITransfer (timed)  0x803E4588 SIGetType             0x803E474C SIGetTypeAsync
 */
#include "port.h"

static const u32 G_NTUTL_READY = SMALL_DATA_BELOW(0x2C40);       /* nonzero once ntUtl_Init has run */
static const u32 NTUTL_STRINGS_PTR = SMALL_DATA_BELOW(0x2C30);     /* pointer: block whose +0x8C holds 5 strings of 256 bytes */
enum { NTUTL_STR_BASE = 0x8C, NTUTL_STR_SIZE = 0x100, NTUTL_STR_COUNT = 5 };

/* EXIBios.c */
static const u32 ECB = G_EXI_CB;                 /* EXIControl Ecb[3], 0x40 bytes each */
static const u32 G_ID_SERIAL_PORT1 = G_EXI_ID_DEV2_BUF;   /* cached ID of the device on channel 0, device 2 */
static const u32 PROBE_START_TIME = 0x800030C0u;    /* lowmem __EXIProbeStartTime[2] */
enum { EXI_CALLBACK = 0x00, EXI_EXT_CALLBACK = 0x08, EXI_STATE = 0x0C, EXI_DEV = 0x18, EXI_ID = 0x1C,
       EXI_ID_TIME = 0x20, EXI_ITEMS = 0x24, EXI_QUEUE = 0x28 /* {dev, callback} x 3 */, EXI_BYTES = 0x40 };
enum { EXI_STATE_ATTACHED = 0x08, EXI_STATE_LOCKED = 0x10 };
enum { EXI_READ = 0, EXI_WRITE = 1, EXI_FREQ_1M = 0, EXI_MAX_CHAN = 2, INTR_EXI_2_EXI = 25 };

/* SIBios.c */
static const u32 SI_STATE = G_SI_STATE_80495EB4;            /* Si: +0 chan (busy channel or -1), +4 poll mask */
static const u32 SI_TYPE = G_SI_TYPE;             /* Si.type[4] (the u32 Type[] the type query fills) */
static const u32 SI_PACKET = G_SI_PACKET;           /* SIPacket Packet[4], 0x20 bytes each */
static const u32 SI_ALARM = G_SI_ALARM;            /* OSAlarm Alarm[4], 0x28 bytes each */
static const u32 SI_TYPE_TIME = G_SI_TYPE_TIME;        /* OSTime TypeTime[4] */
static const u32 SI_XFER_TIME = G_SI_XFER_TIME;        /* OSTime XferTime[4] */
static const u32 SI_TYPE_CALLBACK = G_SI_TYPE_CALLBACK;    /* SITypeAndStatusCallback TypeCallback[4][4] */
static const u32 SI_CMD_TYPE_AND_STATUS = SMALL_DATA_BELOW(0x2BFC); /* static u32 cmdTypeAndStatus (0x00 = "type and status") */
enum { PKT_CHAN = 0x00, PKT_OUTPUT = 0x04, PKT_OUT_BYTES = 0x08, PKT_INPUT = 0x0C, PKT_IN_BYTES = 0x10,
       PKT_CALLBACK = 0x14, PKT_FIRE_HI = 0x18, PKT_FIRE_LO = 0x1C };
enum { SI_ERROR_NO_RESPONSE = 0x08, SI_ERROR_BUSY = 0x80 };
static const u32 BUS_CLOCK = 0x800000F8u;           /* OSBusClock (lowmem) */

enum { FN_MEMSET = SDK_memset, FN_STRNCPY = SDK_strncpy, FN_STRLEN = SDK_strlen, FN_MEMCPY = SDK_memcpy,
       FN_OSMASKINTERRUPTS = SDK___OSMaskInterrupts, FN_OSUNMASKINTERRUPTS = SDK___OSUnmaskInterrupts, FN_OSGETINTERRUPTHANDLER = SDK___OSGetInterruptHandler,
       FN_OSGETSYSTEMTIME = SDK___OSGetSystemTime, FN_OSSETALARM = SDK_OSSetAlarm,
       FN_SETEXIINTERRUPTMASK = 0x803E10D0u, FN_EXIIMM = 0x803E11C4u, FN_EXISYNC = 0x803E15ACu,
       FN_EXICLEARINTERRUPTS = 0x803E17F8u, FN_EXIPROBE = 0x803E18BCu, FN_EXISELECT = 0x803E1D2Cu,
       FN_EXIDESELECT = 0x803E1E58u, FN_EXILOCK = 0x803E24ECu, FN_EXI_UNLOCKED_HANDLER = 0x803E26D4u,
       FN_SITRANSFER_NOW = SDK_SITransfer /* __SITransfer */, FN_SI_ALARM_HANDLER = 0x803E40F8u,
       FN_SI_TRANSFER = 0x803E4184u, FN_SI_GETTYPE_CALLBACK = 0x803E42F0u, FN_SIGETTYPE = 0x803E4588u };
/* OS interrupt mask bits (__OSMaskInterrupts): EXI channel 0/1/2 "EXI" interrupt and the per-channel EXT / EXI pairs */
enum { INT_EXI0_EXI_AND_EXI2_EXI = 0x00410000u, INT_EXI1_EXI = 0x00080000u, INT_EXI2_EXI = 0x00000040u,
       INT_EXI0_EXT = 0x00100000u, INT_EXI0_EXT_AND_EXI = 0x00500000u };

#define MSR_EE 0x8000u    /* MSR[EE]: external interrupts enabled (what OSDisableInterrupts clears) */
static inline u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static inline void wr(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }
/* PPC srw / sraw of a positive value: a shift count with bit 5 set gives 0 */
static inline u32 ppc_srw(u32 x, u32 n) { return (n & 32u) ? 0u : x >> (n & 31u); }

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
/* a call from the original: its r3, with LR left at the original's return address `ret` */
#define CALL(ret, ...) ({ const u32 r_ = guest_call(ctx, __VA_ARGS__); ctx->lr = (ret); r_; })

/* ------------------------------------------------------------------------------------------------------------------ */

/** ntUtl_SetString(index, str) -> 0, -1 when ntUtl is not initialised, -2 for an index outside 0..4 or a string of
 * 256 characters or more (it is still stored, cut to 255). Clears string slot `index` of the shared settings block and
 * copies `str` into it. Original 0x803E0AA4 (45 instructions, 32-byte frame, r29-r31 saved). Name is descriptive. */
void port_ntUtl_SetString(CPUState* ctx)
{
    const u32 index = ctx->gpr[3], str = ctx->gpr[4], lr0 = ctx->lr;
    const u32 s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    wr(ctx, sp + 0x1C, s31); wr(ctx, sp + 0x18, s30); wr(ctx, sp + 0x14, s29);
    ctx->gpr[30] = 0;
    ctx->gpr[29] = str;
    u32 ret;
    if (rd(ctx, G_NTUTL_READY) == 0) ret = (u32)-1;
    else if ((s32)index < 0 || (s32)index > NTUTL_STR_COUNT - 1) ret = (u32)-2;
    else {
        const u32 slot = index << 8;                        /* index * NTUTL_STR_SIZE */
        ctx->gpr[31] = slot;
        CALL(0x803E0B0Cu, FN_MEMSET, rd(ctx, NTUTL_STRINGS_PTR) + (slot + NTUTL_STR_BASE), 0, NTUTL_STR_SIZE);
        CALL(0x803E0B24u, FN_STRNCPY, rd(ctx, NTUTL_STRINGS_PTR) + (slot + NTUTL_STR_BASE), str, NTUTL_STR_SIZE - 1);
        const u32 len = CALL(0x803E0B2Cu, FN_STRLEN, str);
        ret = len >= NTUTL_STR_SIZE ? (u32)-2 : 0u;
    }
    ctx->gpr[3] = ret;
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x20);
}

/** SetExiInterruptMask(chan, exi) - mask the channel's EXI interrupt while nothing listens (no EXI callback - for
 * channel 0 none on channel 2 either; for channel 2 no OS handler for interrupt 25) or the channel is locked, unmask
 * it otherwise. Leaves r3 = the result of __OSMaskInterrupts / __OSUnmaskInterrupts, or `chan` for a channel outside
 * 0..2. Original 0x803E10D0 (61 instructions, 24-byte frame, r31 saved). */
void port_SetExiInterruptMask(CPUState* ctx)
{
    const u32 chan = ctx->gpr[3], exi = ctx->gpr[4], lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x18);
    wr(ctx, sp + 0x14, s31);
    ctx->gpr[31] = exi;
    const u32 exi2 = ECB + 2 * EXI_BYTES;
    u32 ret = chan;
    switch ((s32)chan) {
    case 0: {
        const bool mask = (rd(ctx, exi + EXI_CALLBACK) == 0 && rd(ctx, exi2 + EXI_CALLBACK) == 0) ||
                          (rd(ctx, exi + EXI_STATE) & EXI_STATE_LOCKED);
        ret = mask ? CALL(0x803E1140u, FN_OSMASKINTERRUPTS, INT_EXI0_EXI_AND_EXI2_EXI)
                   : CALL(0x803E114Cu, FN_OSUNMASKINTERRUPTS, INT_EXI0_EXI_AND_EXI2_EXI);
        break;
    }
    case 1: {
        const bool mask = rd(ctx, exi + EXI_CALLBACK) == 0 || (rd(ctx, exi + EXI_STATE) & EXI_STATE_LOCKED);
        ret = mask ? CALL(0x803E1170u, FN_OSMASKINTERRUPTS, INT_EXI1_EXI)
                   : CALL(0x803E117Cu, FN_OSUNMASKINTERRUPTS, INT_EXI1_EXI);
        break;
    }
    case 2: {
        const bool mask = CALL(0x803E1188u, FN_OSGETINTERRUPTHANDLER, INTR_EXI_2_EXI) == 0 ||
                          (rd(ctx, exi + EXI_STATE) & EXI_STATE_LOCKED);
        ret = mask ? CALL(0x803E11A4u, FN_OSMASKINTERRUPTS, INT_EXI2_EXI)
                   : CALL(0x803E11B0u, FN_OSUNMASKINTERRUPTS, INT_EXI2_EXI);
        break;
    }
    default: break;
    }
    ctx->gpr[3] = ret;
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x18);
}

/* EXIUnlock(chan), inlined in EXIGetID: drop the lock, update the interrupt mask, and run the first queued lock
 * request's callback (the queue moves up one). */
static void exi_unlock_inline(CPUState* ctx, u32 chan, u32 exi)
{
    const u32 level = int_disable(ctx);
    ctx->gpr[23] = level;
    if (rd(ctx, exi + EXI_STATE) & EXI_STATE_LOCKED) {
        wr(ctx, exi + EXI_STATE, rd(ctx, exi + EXI_STATE) & ~(u32)EXI_STATE_LOCKED);
        CALL(0x803E2968u, FN_SETEXIINTERRUPTMASK, chan, exi);
        const s32 items = (s32)rd(ctx, exi + EXI_ITEMS);
        if (items > 0) {
            const u32 cb = rd(ctx, exi + EXI_QUEUE + 4);        /* queue[0].callback */
            ctx->gpr[24] = cb;
            wr(ctx, exi + EXI_ITEMS, (u32)(items - 1));
            if (items - 1 > 0)
                CALL(0x803E2998u, FN_MEMCPY, exi + EXI_QUEUE, exi + EXI_QUEUE + 8, rd(ctx, exi + EXI_ITEMS) << 3);
            ctx->gpr[12] = cb;
            CALL(0x803E29ACu, cb, chan, 0);
        }
    }
    int_restore(ctx, level);
}

/* the body of EXIGetID (registers r23-r31 as the original keeps them; the caller saves / restores them) */
static u32 exi_get_id(CPUState* ctx, u32 sp, u32 chan, u32 dev, u32 idp, u32 exi)
{
    if (chan == 0 && dev == 2) {                           /* the cached serial-port-1 ID */
        const u32 id = rd(ctx, G_ID_SERIAL_PORT1);
        if (id != 0) { wr(ctx, idp, id); return 1; }
    }
    const bool probe_dev = (s32)chan < EXI_MAX_CHAN && dev == 0;
    u32 start = ctx->gpr[29];                              /* only meaningful on the probe_dev path */
    if (probe_dev) {
        if (CALL(0x803E2764u, FN_EXIPROBE, chan) == 0) return 0;
        const u32 start_at = PROBE_START_TIME + (chan << 2);
        ctx->gpr[30] = start_at;
        if (rd(ctx, exi + EXI_ID_TIME) == rd(ctx, start_at)) {   /* ID already read since the card went in */
            wr(ctx, idp, rd(ctx, exi + EXI_ID));
            return rd(ctx, exi + EXI_ID_TIME);
        }
        /* EXIAttach(chan, NULL), inlined */
        const u32 level = int_disable(ctx);
        ctx->gpr[28] = level;
        bool attached = false;
        if (!(rd(ctx, exi + EXI_STATE) & EXI_STATE_ATTACHED) && CALL(0x803E27C0u, FN_EXIPROBE, chan) != 0) {
            CALL(0x803E27ECu, FN_EXICLEARINTERRUPTS, chan, 1, 0, 0);
            wr(ctx, exi + EXI_EXT_CALLBACK, 0);
            CALL(0x803E2804u, FN_OSUNMASKINTERRUPTS, ppc_srw(INT_EXI0_EXT, chan * 3u));
            wr(ctx, exi + EXI_STATE, rd(ctx, exi + EXI_STATE) | EXI_STATE_ATTACHED);
            attached = true;
        }
        int_restore(ctx, level);
        if (!attached) return 0;
        start = rd(ctx, start_at);
        ctx->gpr[29] = start;
    }

    const u32 level = int_disable(ctx);
    ctx->gpr[28] = level;
    u32 err = CALL(0x803E2874u, FN_EXILOCK, chan, dev, probe_dev ? FN_EXI_UNLOCKED_HANDLER : 0u) == 0;
    ctx->gpr[30] = err;
    if (!err) {
        err = CALL(0x803E2894u, FN_EXISELECT, chan, dev, EXI_FREQ_1M) == 0;
        ctx->gpr[30] = err;
        if (!err) {                                        /* command 0x0000 out, the 4-byte ID in */
            const u32 cmd = sp + 0x1C;
            wr(ctx, cmd, 0);
            err |= CALL(0x803E28C4u, FN_EXIIMM, chan, cmd, 2, EXI_WRITE, 0) == 0;  ctx->gpr[30] = err;
            err |= CALL(0x803E28D8u, FN_EXISYNC, chan) == 0;                       ctx->gpr[30] = err;
            err |= CALL(0x803E28FCu, FN_EXIIMM, chan, idp, 4, EXI_READ, 0) == 0;   ctx->gpr[30] = err;
            err |= CALL(0x803E2910u, FN_EXISYNC, chan) == 0;                       ctx->gpr[30] = err;
            err |= CALL(0x803E2924u, FN_EXIDESELECT, chan) == 0;                   ctx->gpr[30] = err;
        }
        exi_unlock_inline(ctx, chan, exi);
    }
    int_restore(ctx, level);
    if (!probe_dev) return err ? 0u : 1u;

    /* EXIDetach(chan), inlined: not while a lock is held for device 0 */
    const u32 level2 = int_disable(ctx);
    ctx->gpr[23] = level2;
    if ((rd(ctx, exi + EXI_STATE) & EXI_STATE_ATTACHED) &&
        !((rd(ctx, exi + EXI_STATE) & EXI_STATE_LOCKED) && rd(ctx, exi + EXI_DEV) == 0)) {
        wr(ctx, exi + EXI_STATE, rd(ctx, exi + EXI_STATE) & ~(u32)EXI_STATE_ATTACHED);
        CALL(0x803E2A2Cu, FN_OSMASKINTERRUPTS, ppc_srw(INT_EXI0_EXT_AND_EXI, chan * 3u));
    }
    int_restore(ctx, level2);

    const u32 level3 = int_disable(ctx);                   /* kept only in r3, as the original */
    err |= rd(ctx, PROBE_START_TIME + (chan << 2)) != start;   /* the card changed meanwhile */
    ctx->gpr[30] = err;
    if (!err) {
        wr(ctx, exi + EXI_ID, rd(ctx, idp));
        wr(ctx, exi + EXI_ID_TIME, start);
    }
    int_restore(ctx, level3);
    return err ? 0u : rd(ctx, exi + EXI_ID_TIME);
}

/** EXIGetID(chan, dev, id) -> nonzero with the device ID in *id, 0 on failure. Channel 0 device 2 answers from the
 * cached serial-port-1 ID; for device 0 of channels 0/1 (the memory card slots) the card must be present (EXIProbe),
 * an ID read since its insertion is reused, otherwise the channel is attached, the ID read (command 0x0000, 4 bytes)
 * under the EXI lock, the channel detached, and the ID cached with the insertion time, which is also the result.
 * Other devices: 1 on success. Original 0x803E26FC (236 instructions, 72-byte frame, r23-r31 saved; the command word
 * is at frame +0x1C). */
void port_EXIGetID(CPUState* ctx)
{
    const u32 chan = ctx->gpr[3], dev = ctx->gpr[4], idp = ctx->gpr[5], lr0 = ctx->lr;
    u32 save[9];
    for (u32 r = 23; r <= 31; r++) save[r - 23] = ctx->gpr[r];
    const u32 sp = port_frame_enter(ctx, 0x48);
    for (u32 r = 23; r <= 31; r++) wr(ctx, sp + 0x24 + 4 * (r - 23), save[r - 23]);
    const u32 exi = ECB + (chan << 6);
    ctx->gpr[25] = chan; ctx->gpr[26] = dev; ctx->gpr[27] = idp; ctx->gpr[31] = exi;
    const u32 ret = exi_get_id(ctx, sp, chan, dev, idp, exi);
    ctx->gpr[3] = ret;
    for (u32 r = 23; r <= 31; r++) ctx->gpr[r] = save[r - 23];
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x48);
}

/** SITransfer(chan, output, outputBytes, input, inputBytes, callback, time) -> TRUE if the transfer was started or
 * queued, FALSE while the channel's packet slot is taken or the channel is mid-transfer. `time` (64-bit, r9:r10) is a
 * delay after the channel's last transfer (XferTime); 0 means now. Not yet due: an alarm is set for the rest of the
 * delay. Due: __SITransfer is tried at once. Unless that started it, the request is parked in Packet[chan] with its
 * fire time. The SDK's public SITransfer (0x803E3B40, named "SITransfer" in the project, is its __SITransfer).
 * Original 0x803E4184 (91 instructions, 96-byte frame, r19-r31 saved). */
void port_SITransferDelayed(CPUState* ctx)
{
    const u32 chan = ctx->gpr[3], out = ctx->gpr[4], out_bytes = ctx->gpr[5], in = ctx->gpr[6], in_bytes = ctx->gpr[7],
              callback = ctx->gpr[8], time_hi = ctx->gpr[9], time_lo = ctx->gpr[10], lr0 = ctx->lr;
    u32 save[13];
    for (u32 r = 19; r <= 31; r++) save[r - 19] = ctx->gpr[r];
    const u32 sp = port_frame_enter(ctx, 0x60);
    for (u32 r = 19; r <= 31; r++) wr(ctx, sp + 0x2C + 4 * (r - 19), save[r - 19]);
    const u32 pkt = SI_PACKET + (chan << 5);
    ctx->gpr[24] = chan; ctx->gpr[23] = SI_PACKET; ctx->gpr[25] = out; ctx->gpr[26] = out_bytes; ctx->gpr[27] = in;
    ctx->gpr[28] = in_bytes; ctx->gpr[29] = callback; ctx->gpr[31] = time_hi; ctx->gpr[30] = time_lo;
    ctx->gpr[22] = pkt;
    const u32 level = int_disable(ctx);
    ctx->gpr[21] = level;
    u32 ret;
    if ((s32)rd(ctx, pkt + PKT_CHAN) != -1 || rd(ctx, SI_STATE) == chan) {
        int_restore(ctx, level);
        ret = 0;
    } else {
        CALL(0x803E41FCu, FN_OSGETSYSTEMTIME);
        const u64 now = ((u64)ctx->gpr[3] << 32) | ctx->gpr[4];
        u64 fire = now;
        if ((time_hi | time_lo) != 0) {
            const u32 xt = SI_XFER_TIME + (chan << 3);
            fire = (((u64)time_hi << 32) | time_lo) + (((u64)rd(ctx, xt) << 32) | rd(ctx, xt + 4));
        }
        const u32 fire_hi = (u32)(fire >> 32), fire_lo = (u32)fire;
        ctx->gpr[19] = fire_lo; ctx->gpr[20] = fire_hi;
        bool park = true;
        if ((s64)now < (s64)fire) {                        /* not due yet: alarm for the rest */
            const u64 delay = fire - now;
            ctx->gpr[30] = (u32)delay; ctx->gpr[31] = (u32)(delay >> 32);
            CALL(0x803E4278u, FN_OSSETALARM, SI_ALARM + chan * 0x28u, 0x803E0000u, (u32)(delay >> 32), (u32)delay,
                 FN_SI_ALARM_HANDLER);
        } else if (CALL(0x803E4298u, FN_SITRANSFER_NOW, chan, out, out_bytes, in, in_bytes, callback) != 0) {
            park = false;                                  /* started at once */
        }
        if (park) {
            wr(ctx, pkt + PKT_CHAN, chan);
            wr(ctx, pkt + PKT_OUTPUT, out);
            wr(ctx, pkt + PKT_OUT_BYTES, out_bytes);
            wr(ctx, pkt + PKT_INPUT, in);
            wr(ctx, pkt + PKT_IN_BYTES, in_bytes);
            wr(ctx, pkt + PKT_CALLBACK, callback);
            wr(ctx, pkt + PKT_FIRE_LO, fire_lo);
            wr(ctx, pkt + PKT_FIRE_HI, fire_hi);
        }
        int_restore(ctx, level);
        ret = 1;
    }
    ctx->gpr[3] = ret;
    for (u32 r = 19; r <= 31; r++) ctx->gpr[r] = save[r - 19];
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x60);
}

/* OSMillisecondsToTicks(1) / OSMicrosecondsToTicks as the SDK's inline arithmetic computes them */
static u32 ticks_per_ms(CPUState* ctx) {
    return (u32)(((u64)0x10624DD3u * (rd(ctx, BUS_CLOCK) >> 2)) >> 32) >> 6;
}
static u32 us_to_ticks(CPUState* ctx, u32 us) {
    return (((u32)(((u64)0x431BDE83u * (rd(ctx, BUS_CLOCK) >> 2)) >> 32) >> 15) * us) >> 3;
}

/** SIGetType(chan) -> the device type of a controller port (SI_ERROR_BUSY 0x80 while a fresh query is under way).
 * While the channel is polled the stored type is the answer (an SI_ERROR_NO_RESPONSE one triggers a new query);
 * otherwise a type younger than 50 ms is reused, and else a new "type and status" query (1 byte out, 3 in, 65 us after
 * the last transfer) is sent with SITransfer, the stored type marked busy (the busy value is also returned once the
 * old one is older than 75 ms). Original 0x803E4588 (113 instructions, 40-byte frame, r27-r31 saved). */
void port_SIGetType(CPUState* ctx)
{
    const u32 chan = ctx->gpr[3], lr0 = ctx->lr;
    u32 save[5];
    for (u32 r = 27; r <= 31; r++) save[r - 27] = ctx->gpr[r];
    const u32 sp = port_frame_enter(ctx, 0x28);
    for (u32 r = 27; r <= 31; r++) wr(ctx, sp + 0x14 + 4 * (r - 27), save[r - 27]);
    ctx->gpr[27] = chan;
    const u32 level = int_disable(ctx);
    const u32 type_at = SI_TYPE + (chan << 2);
    ctx->gpr[30] = type_at;
    u32 type = rd(ctx, type_at);
    ctx->gpr[28] = type; ctx->gpr[29] = level;
    CALL(0x803E45BCu, FN_OSGETSYSTEMTIME);
    const u64 now = ((u64)ctx->gpr[3] << 32) | ctx->gpr[4];
    const u32 tt = SI_TYPE_TIME + (chan << 3);
    ctx->gpr[31] = tt;
    const s64 diff = (s64)(now - (((u64)rd(ctx, tt) << 32) | rd(ctx, tt + 4)));
    bool query = true;
    if (rd(ctx, SI_STATE + 4) & ppc_srw(0x80u, chan)) {   /* polled */
        if (type != SI_ERROR_NO_RESPONSE) {
            CALL(0x803E4604u, FN_OSGETSYSTEMTIME);
            wr(ctx, tt + 4, ctx->gpr[4]);
            wr(ctx, tt, ctx->gpr[3]);
            query = false;
        } else {
            wr(ctx, type_at, SI_ERROR_BUSY);
            type = SI_ERROR_BUSY;
        }
    } else if (diff <= (s64)(u64)(ticks_per_ms(ctx) * 50u) && type != SI_ERROR_NO_RESPONSE) {
        query = false;                                     /* fresh enough */
    } else if (diff <= (s64)(u64)(ticks_per_ms(ctx) * 75u)) {
        wr(ctx, type_at, SI_ERROR_BUSY);
    } else {
        wr(ctx, type_at, SI_ERROR_BUSY);
        type = SI_ERROR_BUSY;
    }
    ctx->gpr[28] = type;
    if (query) {
        CALL(0x803E46DCu, FN_OSGETSYSTEMTIME);
        wr(ctx, tt + 4, ctx->gpr[4]);
        wr(ctx, tt, ctx->gpr[3]);
        CALL(0x803E472Cu, FN_SI_TRANSFER, chan, SI_CMD_TYPE_AND_STATUS, 1, type_at, 3, FN_SI_GETTYPE_CALLBACK,
             0, us_to_ticks(ctx, 65));
    }
    int_restore(ctx, level);
    ctx->gpr[3] = type;
    for (u32 r = 27; r <= 31; r++) ctx->gpr[r] = save[r - 27];
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x28);
}

/** SIGetTypeAsync(chan, callback) -> SIGetType(chan). If that started a query (the stored type is busy) the callback
 * joins the channel's four-slot list (unless already in it; dropped when the list is full) to be called when the
 * answer arrives; otherwise it is called at once with (chan, type). Original 0x803E474C (79 instructions, 32-byte
 * frame, r28-r31 saved). */
void port_SIGetTypeAsync(CPUState* ctx)
{
    const u32 chan = ctx->gpr[3], callback = ctx->gpr[4], lr0 = ctx->lr;
    const u32 s28 = ctx->gpr[28], s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    wr(ctx, sp + 0x1C, s31); wr(ctx, sp + 0x18, s30); wr(ctx, sp + 0x14, s29); wr(ctx, sp + 0x10, s28);
    ctx->gpr[31] = callback; ctx->gpr[28] = chan;
    const u32 level = int_disable(ctx);
    ctx->gpr[30] = level;
    const u32 type = CALL(0x803E4780u, FN_SIGETTYPE, chan);
    ctx->gpr[29] = type;
    if (rd(ctx, SI_TYPE + (chan << 2)) & SI_ERROR_BUSY) {  /* query running: wait for its answer */
        const u32 list = SI_TYPE_CALLBACK + (chan << 4);
        for (u32 i = 0; i < 4; i++) {
            const u32 cb = rd(ctx, list + 4 * i);
            if (cb == callback) break;
            if (cb == 0) { wr(ctx, list + 4 * i, callback); break; }
        }
    } else {
        ctx->gpr[12] = callback;
        CALL(0x803E485Cu, callback, chan, type);
    }
    int_restore(ctx, level);
    ctx->gpr[3] = type;
    ctx->gpr[28] = s28; ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 0x20);
}
