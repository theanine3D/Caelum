/* l1 - logic batch 1 (pso_ep3_hw_sdk_boundary.md step 3, 2026-11-22): the Ninja library's per-frame peripheral update
 * and the C library / OS time functions, as readable C. Pure logic: PADRead (host-native already) and OSGetTime (the
 * host clock) are still called as the originals call them.
 *
 *   0x8038D1BC Nj_UpdatePeripherals   0x8038D36C Nj_MapPadButtons   0x8038D3B4 Nj_ScaleStick   0x8038D3E0 Nj_ClampStick
 *   0x8031EB94 __get_time             0x80349330 time               0x80349368 difftime        0x80317030 (empty stub)
 *   0x8031E7F4 GetDates               0x8031E990 OSTicksToCalendarTime (the inventory's "__OSTimeToCalendar")
 */
#include "port.h"

enum { FN_PADREAD = SDK_PADRead, FN_PADRESET = SDK_PADReset, FN_MEMCPY = SDK_memcpy, FN_OSGETTIME = SDK_OSGetTime,
       FN_GET_TIME = 0x8031EB94u };
static const u32 BUS_CLOCK = 0x800000F8u;          /* OSBusClock; the timer runs at a quarter of it */
static inline u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static inline void wr(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }
static inline void write_u16(CPUState* ctx, u32 a, u32 v) { mem_write16(ctx, a, (u16)v); }
static inline s32 rds8(CPUState* ctx, u32 a) { return (s8)mem_read8(ctx, a); }
static inline u32 timer_clock(CPUState* ctx) { return rd(ctx, BUS_CLOCK) >> 2; }   /* OS_TIMER_CLOCK */

/* ---- the Ninja peripheral layer ---- */
static const u32 PAD_NOW = G_PAD_NOW, PAD_PREV = 0x8053D770u;   /* PADStatus[4] this frame / last frame */
static const u32 NJ_PERI = G_NJ_PERI;                           /* NJS_PERIPHERAL[4], 52 bytes each */
static const u32 PAD_MAP = 0x804947BCu, G_PAD_MAP_N = SMALL_DATA_BELOW(25128);  /* { PAD button mask, Ninja bits } x n */
enum { PERI_ON = 8, PERI_OFF = 12, PERI_PRESS = 16, PERI_RELEASE = 20, PERI_R = 24, PERI_L = 26, PERI_X1 = 28,
       PERI_Y1 = 30, PERI_X2 = 32, PERI_Y2 = 34, PERI_INFO = 48, PERI_BYTES = 52 };
/* PADStatus (12 bytes): buttons u16, main stick x / y s8, C stick x / y s8, triggers L / R u8, analog A / B, error s8 */
enum { PADST_BUTTONS = 0, PADST_STICK_X = 2, PADST_STICK_Y = 3, PADST_CSTICK_X = 4, PADST_CSTICK_Y = 5,
       PADST_TRIG_L = 6, PADST_TRIG_R = 7, PADST_ERR = 10, PADST_BYTES = 12 };
enum { PAD_COUNT = 4, PAD_STATUS_TOTAL = 48 /* 4 * 12 */, STICK_MAX = 89 /* PAD library stick range */,
       NJ_STICK_MAX = 128 /* Ninja stick range */, PERI_CONNECTED = 0x101 /* "pad present" info word */ };
/* stack slots of the small leaf-ish functions (below) */
enum { STK_SAVED_R31 = 12, STK_DIFF_NEG = 16, STK_DIFF_POS = 8 };
/* time constants */
enum { SECS_PER_DAY = 86400, DAYS_0000_TO_2000 = 730485 };
#define SECS_1900_TO_2000 0xBC17C200u                       /* 3155673600 s between the 1900 and 2000 epochs */
#define F64_2P52_BIAS_POOL (GUEST_R2 - 10504u)              /* f64 4503601774854144.0 (0x4330000080000000): int -> double bias */
#define INT_TO_F64_HI 0x43300000u                           /* high word of the 2^52 magic */

/* the stick clamp: both main-stick axes (offsets 2 and 3) into [-89, 89] (the PAD library's range) */
static void clamp_stick(CPUState* ctx, u32 st) {
    for (u32 axis = PADST_STICK_X; axis <= PADST_STICK_Y; axis++) {
        const s32 v = rds8(ctx, st + axis);
        ctx->gpr[0] = (u32)v;
        if (v > STICK_MAX) { ctx->gpr[0] = STICK_MAX; mem_write8(ctx, st + axis, STICK_MAX); }
        else if (v < -STICK_MAX) { ctx->gpr[0] = (u32)-STICK_MAX; mem_write8(ctx, st + axis, (u8)-STICK_MAX); }
    }
}
/* PAD buttons -> Ninja button bits through the game's mapping table */
static u32 map_buttons(CPUState* ctx, u32 buttons) {
    buttons &= 0xFFFFu;
    const u32 n = rd(ctx, G_PAD_MAP_N);
    u32 out = 0, e = PAD_MAP;
    for (u32 i = 0; i < n; i++, e += 8)
        if (buttons & rd(ctx, e)) out |= rd(ctx, e + 4);
    ctx->gpr[4] = e;
    ctx->ctr = 0;
    return out;
}
/* a clamped stick value (-89..89) -> the Ninja range (-128..128) */
static s32 scale_stick(s32 v) { return (s16)(((s32)(s16)v * NJ_STICK_MAX) / STICK_MAX); }

/** Nj_ClampStick(PADStatus*) - clamp the main stick. Original 0x8038D3E0. */
void port_Nj_ClampStick(CPUState* ctx) { clamp_stick(ctx, ctx->gpr[3]); }
/** Nj_MapPadButtons(buttons) -> Ninja bits. Original 0x8038D36C. */
void port_Nj_MapPadButtons(CPUState* ctx) { ctx->gpr[5] = map_buttons(ctx, ctx->gpr[3]); ctx->gpr[3] = ctx->gpr[5]; }
/** Nj_ScaleStick(v) -> v * 128 / 89 (truncated). Original 0x8038D3B4. */
void port_Nj_ScaleStick(CPUState* ctx) {
    const s32 r = scale_stick((s32)ctx->gpr[3]);
    ctx->gpr[0] = (u32)r;
    ctx->gpr[3] = (u32)r;
}

/** Nj_UpdatePeripherals() - once per frame: keep last frame's PADStatus, read the pads (PADRead: the host input), and
 * for each of the 4 ports fill the Ninja peripheral: held / not-held / pressed / released buttons (mapped), the main
 * stick scaled (Y inverted), the C stick and the triggers, and the "connected" info word (0x101); a missing pad gets
 * info 0 and a PADReset. Original 0x8038D1BC (48-byte frame, r25-r31 saved by _savegpr_25). */
void port_Nj_UpdatePeripherals(CPUState* ctx)
{
    u32 save[7];
    for (u32 r = 25; r <= 31; r++) save[r - 25] = ctx->gpr[r];
    const u32 lr0 = ctx->lr;
    const u32 sp = port_frame_enter(ctx, 48);
    for (u32 r = 25; r <= 31; r++) wr(ctx, sp + 48 - 4 * (32 - r), ctx->gpr[r]);   /* _savegpr_25 */
    guest_call(ctx, FN_MEMCPY, PAD_PREV, PAD_NOW, PAD_STATUS_TOTAL);   /* last frame = this frame */
    guest_call(ctx, FN_PADREAD, PAD_NOW);                          /* read the pads (host input) */
    u32 now = PAD_NOW, prev = PAD_PREV, peri = NJ_PERI;
    for (u32 ch = 0; ch < PAD_COUNT; ch++, now += PADST_BYTES, prev += PADST_BYTES, peri += PERI_BYTES) {
        ctx->gpr[28] = ch; ctx->gpr[29] = peri; ctx->gpr[30] = prev; ctx->gpr[31] = now;
        if (rds8(ctx, now + PADST_ERR) != 0) {                      /* PAD_ERR_*: no controller */
            wr(ctx, rd(ctx, peri + PERI_INFO), 0);
            guest_call(ctx, FN_PADRESET, 0x80000000u >> ch);
            continue;
        }
        clamp_stick(ctx, now);
        /* held / changed / released button masks from the last and this frame */
        const u32 last = mem_read16(ctx, prev + PADST_BUTTONS), held = mem_read16(ctx, now + PADST_BUTTONS);
        const u32 changed = last ^ held;
        const u32 released = (last & changed) & 0xFFFFu;
        ctx->gpr[25] = released; ctx->gpr[26] = held; ctx->gpr[27] = changed;
        /* held, not-held, newly pressed and newly released buttons, mapped to Ninja bits */
        wr(ctx, peri + PERI_ON, map_buttons(ctx, held));
        wr(ctx, peri + PERI_OFF, ~rd(ctx, peri + PERI_ON));
        wr(ctx, peri + PERI_PRESS, map_buttons(ctx, (held & changed) & 0xFFFFu));
        wr(ctx, peri + PERI_RELEASE, map_buttons(ctx, released));
        /* main stick scaled (Y inverted), C stick raw, triggers */
        write_u16(ctx, peri + PERI_X1, (u32)scale_stick(rds8(ctx, now + PADST_STICK_X)));
        write_u16(ctx, peri + PERI_Y1, (u32)(s16)-scale_stick(rds8(ctx, now + PADST_STICK_Y)));
        write_u16(ctx, peri + PERI_X2, (u32)rds8(ctx, now + PADST_CSTICK_X));
        write_u16(ctx, peri + PERI_Y2, (u32)rds8(ctx, now + PADST_CSTICK_Y));
        write_u16(ctx, peri + PERI_L, mem_read8(ctx, now + PADST_TRIG_L));
        write_u16(ctx, peri + PERI_R, mem_read8(ctx, now + PADST_TRIG_R));
        wr(ctx, rd(ctx, peri + PERI_INFO), PERI_CONNECTED);   /* pad present */
    }
    for (u32 r = 25; r <= 31; r++) ctx->gpr[r] = save[r - 25];
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 48);
}

/* ---- time ---- */

/** (empty stub: blr) Original 0x80317030. */
void port_Stub_80317030(CPUState* ctx) { (void)ctx; }

/** __get_time() -> seconds since 1900 (MSL's time_t): OSGetTime() / the timer clock + the seconds from 1900 to 2000.
 * Original 0x8031EB94 (16-byte frame). */
void port_get_time(CPUState* ctx)
{
    const u32 lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 16);
    wr(ctx, sp + STK_SAVED_R31, s31);
    const u32 tick = timer_clock(ctx);
    ctx->gpr[31] = tick;
    guest_call(ctx, FN_OSGETTIME);                           /* the host clock (advances the timebase) */
    ctx->lr = 0x8031EBB4u;
    const s64 t = (s64)(((u64)ctx->gpr[3] << 32) | ctx->gpr[4]);
    const s64 secs = t / (s64)tick;
    ctx->gpr[4] = (u32)secs;
    ctx->gpr[3] = (u32)secs + SECS_1900_TO_2000;            /* 1900 -> 2000 */
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 16);
}

/** time(time_t* t) -> __get_time(), also stored at *t when t is not 0. Original 0x80349330 (16-byte frame). */
void port_time(CPUState* ctx)
{
    const u32 t = ctx->gpr[3], lr0 = ctx->lr, s31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 16);
    wr(ctx, sp + STK_SAVED_R31, s31);
    ctx->gpr[31] = t;
    const u32 now = guest_call(ctx, FN_GET_TIME);
    if (t != 0) wr(ctx, t, now);
    ctx->gpr[31] = s31;
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 16);
}

/** difftime(t1, t0) -> (double)(t1 - t0), computed as the signed difference of the larger minus the smaller and
 * negated when t1 < t0 (the CodeWarrior int -> double conversion through the 0x43300000 words on its frame).
 * Original 0x80349368 (leaf, 32-byte frame). */
void port_difftime(CPUState* ctx)
{
    const s32 t1 = (s32)ctx->gpr[3], t0 = (s32)ctx->gpr[4];
    const u32 sp = ctx->gpr[1] - 32;
    wr(ctx, sp, ctx->gpr[1]);
    const u32 at = t1 < t0 ? sp + STK_DIFF_NEG : sp + STK_DIFF_POS;
    const u32 d = t1 < t0 ? (u32)t0 - (u32)t1 : (u32)t1 - (u32)t0;
    ctx->gpr[0] = INT_TO_F64_HI;
    ctx->gpr[3] = d ^ 0x80000000u;
    wr(ctx, at, INT_TO_F64_HI);
    wr(ctx, at + 4, ctx->gpr[3]);
    union { u64 u; f64 f; } w = { ((u64)rd(ctx, at) << 32) | rd(ctx, at + 4) };
    union { u64 u; f64 f; } k = { ((u64)rd(ctx, F64_2P52_BIAS_POOL) << 32) | rd(ctx, F64_2P52_BIAS_POOL + 4) };
    const f64 v = w.f - k.f;
    if (t1 < t0) {                                           /* fsub f0 = w - k; fneg f1 = -f0 */
        union { f64 f; u64 u; } n = { v };
        n.u ^= 0x8000000000000000ull;
        ctx->fpr[0] = v;
        ctx->fpr[1] = n.f;
    } else {                                                 /* fsub f1 = w - k (f0 keeps the loaded word) */
        ctx->fpr[0] = w.f;
        ctx->fpr[1] = v;
    }
}

/* the calendar */
static const u32 YEAR_DAYS = 0x8048BFF0u, LEAP_YEAR_DAYS = 0x8048C020u;   /* day of the year each month starts */
enum { CAL_SEC = 0, CAL_MIN = 4, CAL_HOUR = 8, CAL_MDAY = 12, CAL_MON = 16, CAL_YEAR = 20, CAL_WDAY = 24, CAL_YDAY = 28,
       CAL_MSEC = 32, CAL_USEC = 36 };

/* GetDates(days since 2000-01-01 + the bias, OSCalendarTime*): weekday, year, day of the year, month, day of the month */
static void get_dates(CPUState* ctx, s32 days, u32 td)
{
    wr(ctx, td + CAL_WDAY, (u32)((days + 6) % 7));
    s32 year = days / 365, base = year * 365, n;
    for (;;) {                                               /* days before 1 Jan of `year` (year 0 = 1 BC) */
        n = year < 1 ? 0 : (year + 3) / 4 - (year - 1) / 100 + (year - 1) / 400;
        n += base;
        if (!(days < n)) break;
        base -= 365;
        year--;
    }
    wr(ctx, td + CAL_YEAR, (u32)year);
    const s32 yday = days - n;
    wr(ctx, td + CAL_YDAY, (u32)yday);
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    const u32 table = leap ? LEAP_YEAR_DAYS : YEAR_DAYS;
    s32 mon = 12;
    u32 start;
    do { mon--; start = rd(ctx, table + 4u * (u32)mon); } while (yday < (s32)start);
    wr(ctx, td + CAL_MON, (u32)mon);
    ctx->gpr[3] = (u32)(yday - (s32)start);
    ctx->gpr[0] = ctx->gpr[3] + 1u;
    wr(ctx, td + CAL_MDAY, ctx->gpr[0]);
}

/** GetDates(days, td). Original 0x8031E7F4. */
void port_GetDates(CPUState* ctx) { get_dates(ctx, (s32)ctx->gpr[3], ctx->gpr[4]); }

/** OSTicksToCalendarTime(OSTime ticks, OSCalendarTime* td) - the sub-second part (usec, msec), then days and seconds
 * of the day (days counted from 0000-01-01: 2000-01-01 + 730 485), GetDates, and hour / minute / second.
 * Original 0x8031E990 (56-byte frame, r25-r31 saved; its 64-bit divisions are __div2i / __mod2i, by the timer clock
 * and constants - never by zero, so C's truncating 64-bit / and % are the same). */
void port_OSTicksToCalendarTime(CPUState* ctx)
{
    const s64 ticks0 = (s64)(((u64)ctx->gpr[3] << 32) | ctx->gpr[4]);
    const u32 td = ctx->gpr[5], lr0 = ctx->lr;
    const u32 sp = port_frame_enter(ctx, 56);
    for (u32 r = 25; r <= 31; r++) wr(ctx, sp + 28 + 4 * (r - 25), ctx->gpr[r]);   /* stmw r25 */
    const s64 tick = (s64)timer_clock(ctx);
    s64 d = ticks0 % tick;
    if (d < 0) d += tick;
    const s64 per_us = (s64)((u32)(((u64)timer_clock(ctx) * 0x431BDE83u) >> 32) >> 15);   /* ticks per 8 us */
    const s64 per_ms = (s64)((u32)(((u64)timer_clock(ctx) * 0x10624DD3u) >> 32) >> 6);    /* ticks per ms */
    wr(ctx, td + CAL_USEC, (u32)(((d * 8) / per_us) % 1000));
    wr(ctx, td + CAL_MSEC, (u32)((d / per_ms) % 1000));
    const s64 ticks = ticks0 - d;
    s32 days = (s32)((u32)((ticks / tick) / SECS_PER_DAY) + DAYS_0000_TO_2000);
    s32 secs = (s32)((ticks / tick) % SECS_PER_DAY);
    if (secs < 0) { days -= 1; secs += SECS_PER_DAY; }
    get_dates(ctx, days, td);
    const s32 mins = secs / 60;
    wr(ctx, td + CAL_HOUR, (u32)(mins / 60));
    ctx->gpr[3] = (u32)(mins - (mins / 60) * 60);
    wr(ctx, td + CAL_MIN, ctx->gpr[3]);
    wr(ctx, td + CAL_SEC, (u32)(secs - mins * 60));
    ctx->gpr[0] = lr0; ctx->lr = lr0;
    port_frame_leave(ctx, 56);
}
