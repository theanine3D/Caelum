/* Presentation enhancement for the game's kind-2 (64x64) card portraits.
 * Use the normal kind-1 artwork streamer, preserving the caller's layout size
 * and overlay/tint metadata. No fixed heap texture addresses or bundled art.
 * Included after host_guest_call and the GC memory helpers in host.c.
 *
 * Two cases (launcher Options "Higher-Quality Card Thumbnails", [video] hd_card_art):
 * - enlarged previews (> 80x64 logical: deck editor, View Card, opponent previews) draw the whole
 *   full-art picture (its own UVs);
 * - small thumbnails (battle field slots 58x43 / selected 70x52, status rows: 2026-11-10,
 *   play_1110_140856.q1) draw the part of the full art the thumbnail shows (card_art_window below),
 *   so the picture keeps the thumbnail's crop, only sharper. They ask the streamer for new full art
 *   only while it has loader slots and heap to spare (card_art_budget); otherwise the thumbnail stays. */
#ifndef PSO_CARD_ART_H
#define PSO_CARD_ART_H

/* Where the 58x43 thumbnail (kind 2, cardtex_full.afs member 0x106A + card - 1, texels (0,0)-(58,43) of 64x64)
 * sits in the full art (kind 1, member 0xD5A + card - 1, texels (0,0)-(183,144) of 256x256): x, y, width in
 * half texels of the full art; the height is width * 43 / 58. Fitted on the PAL disc by
 * temp/card_thumb_1110/fit_all.py (mean absolute RGB error of the scaled window against the thumbnail).
 * Story Character cards have hand-made close-up thumbnails (the face), one window per card; every other
 * card's thumbnail is the whole picture with the top and bottom trimmed (CARD_ART_WINDOW_DEFAULT).
 * CARD_ART_SKIP: cards whose full art is the "C.A.R.D Revolution" placeholder while the thumbnail has
 * a picture: their small thumbnails stay. */
typedef struct { unsigned short card, x2, y2, w2; } CardArtWindow;
#include "card_art_windows.inc"

static bool card_art_window(u32 card, CardArtWindow* out) {
    for (unsigned i = 0; i < sizeof CARD_ART_SKIP / sizeof CARD_ART_SKIP[0]; i++)
        if (CARD_ART_SKIP[i] == card) return false;
    CardArtWindow w = CARD_ART_WINDOW_DEFAULT;
    for (unsigned i = 0; i < sizeof CARD_ART_WINDOWS / sizeof CARD_ART_WINDOWS[0]; i++)
        if (CARD_ART_WINDOWS[i].card == card) { w = CARD_ART_WINDOWS[i]; break; }
    if (out) *out = w;
    return true;
}

/* scratch call of a guest function from inside a hook: registers kept, the stack well below the caller's frame */
static u32 card_art_scratch_call(CPUState* ctx, u32 fn, unsigned n, const u32* args) {
    u32 gpr[32]; f64 fpr[32], ps1[32]; const u32 lr = ctx->lr, ctr = ctx->ctr, cr = ctx->cr, xer = ctx->xer;
    memcpy(gpr, ctx->gpr, sizeof gpr); memcpy(fpr, ctx->fpr, sizeof fpr); memcpy(ps1, ctx->ps1, sizeof ps1);
    const u32 r = host_guest_call(ctx, fn, n, args);
    memcpy(ctx->gpr, gpr, sizeof gpr); memcpy(ctx->fpr, fpr, sizeof fpr); memcpy(ctx->ps1, ps1, sizeof ps1);
    ctx->lr = lr; ctx->ctr = ctr; ctx->cr = cr; ctx->xer = xer;
    return r;
}

/* Room for one more full-art load for a small thumbnail: the streamer (TCardModTex_Update 8022588C) has 0x50
 * loader slots (ids r13-0x448C, objects r13-0x4490; FindLoaderSlot 8022766C: free = id < 0 and no object) shared
 * with the thumbnails themselves. A loader borrows a 0x9800-byte buffer from the system heap (OS heap
 * r13-0x3174, TCardTexLoad_Ctor 80228170) while it reads, and the decoded texture (a full art about 32 KB)
 * stays in the texture heap (OS heap r13-0x31CC; play_1110_140856.q1: the 64x64 thumbnails 80C4ED00 / 80C515A0
 * lie in it, 1.38 MB free, system heap 2.69 MB). Keep CARD_ART_FREE_SLOTS slots and CARD_ART_FREE_HEAP bytes
 * of both heaps (OSCheckHeap 80318930 = free bytes) for the game's own loads. */
#define CARD_ART_FREE_SLOTS 24
#define CARD_ART_FREE_HEAP (1u << 20)
static int card_art_free_slots(CPUState* ctx) {
    const u32 ids = gc_read_u32(ctx, 0x8057DA94u), objs = gc_read_u32(ctx, 0x8057DA90u);
    if (!ids || !objs) return 0;
    int free_slots = 0;
    for (u32 i = 0; i < 0x50; i++)
        if ((s32)gc_read_u32(ctx, ids + i * 4) < 0 && !gc_read_u32(ctx, objs + i * 4)) free_slots++;
    return free_slots;
}
static s32 card_art_free_heap(CPUState* ctx, u32 handle_at) {   /* OSCheckHeap(*handle_at); -1 = no heap */
    const u32 sp = ctx->gpr[1];
    ctx->gpr[1] = ((sp - 0x400u) & ~7u) - 0x100u;   /* scratch stack below the caller's frame */
    const u32 a[1] = {gc_read_u32(ctx, handle_at)};
    const s32 r = (s32)card_art_scratch_call(ctx, 0x80318930u, 1, a);
    ctx->gpr[1] = sp;
    return r;
}
static bool card_art_budget(CPUState* ctx) {
    if (card_art_free_slots(ctx) < CARD_ART_FREE_SLOTS) return false;
    const s32 sys = card_art_free_heap(ctx, 0x8057EDACu), tex = card_art_free_heap(ctx, 0x8057ED54u);
    return sys > 0 && (u32)sys >= CARD_ART_FREE_HEAP && tex > 0 && (u32)tex >= CARD_ART_FREE_HEAP;
}

static int card_art_mode;   /* while card_art_call redraws: 1 enlarged preview, 2 small thumbnail */

static bool card_art_uv(CPUState* ctx, u32 address) {
    static int inside;
    if (address != 0x80226004u || inside || ctx->gpr[3] != 2 ||
        !(ctx->gpr[4] & 0x07FFFFFFu) || (ctx->gpr[4] & 0x07FFFFFFu) > 0x30Cu)
        return false;
    const u32 card = ctx->gpr[4] & 0x07FFFFFFu;
    CardArtWindow window;
    if (card_art_mode == 2 && !card_art_window(card, &window)) return false;
    const u32 ret = ctx->lr & ~3u;
    u32 args[8];
    for (unsigned i = 0; i < 8; ++i) args[i] = ctx->gpr[3 + i];
    const u32 ph = gc_read_u32(ctx, ctx->gpr[1] + 8),
              ptime = gc_read_u32(ctx, ctx->gpr[1] + 0x10);
    inside = 1;
    const u32 low = host_guest_call(ctx, address, 8, args);
    u32 result = low, high = 0;
    if (low) {
        const u32 width = gc_read_u32(ctx, args[7]), height = gc_read_u32(ctx, ph),
                  index = gc_read_u32(ctx, args[2]), time = ptime ? gc_read_u32(ctx, ptime) : 0;
        /* Mark even during the first draw: the regular per-frame streamer
         * loads missing artwork and keeps it alive while this card is visible.
         * A pending/missing high-resolution texture leaves the thumbnail intact.
         * Small thumbnails first look without marking: a loaded full art is kept (marked), a missing
         * one is requested only within card_art_budget. */
        u32 request[4] = {0, card - 1, card_art_mode == 2 ? 0u : 1u, 0};
        high = host_guest_call(ctx, 0x802272B0u, 4, request);
        if (card_art_mode == 2 && (high || card_art_budget(ctx))) {
            request[2] = 1;
            high = host_guest_call(ctx, 0x802272B0u, 4, request);
        }
        if (high) {
            args[0] = 1;
            result = host_guest_call(ctx, address, 8, args);
            gc_write_u32(ctx, args[7], width);
            gc_write_u32(ctx, ph, height);
            gc_write_u32(ctx, args[2], index);
            if (ptime) gc_write_u32(ctx, ptime, time);
            if (card_art_mode == 2) {
                /* The thumbnail shows texels 0.25..57.75 x 0.25..42.75 of its 58x43 (the draw's inset
                 * r2-0x41D8 = 1/256 on 64 texels); show the same part of the window: u, v in the full art's
                 * texture size (its sprite record GAME_CARD_TEX_TABLE[1] +0x14), widened by that inset again
                 * since the draw takes it off these UVs too. Id bits 31 / 30 swap u / v as the game does. */
                union { u32 u; float f; } size = {gc_read_u32(ctx, gc_read_u32(ctx, 0x80477620u + 4) + 0x14)}, inset = {gc_read_u32(ctx, 0x80587340u - 0x41D8u)};
                if (size.f > 0.f) {
                    const double x0 = window.x2 * 0.5, y0 = window.y2 * 0.5, w = window.w2 * 0.5, h = w * 43.0 / 58.0;
                    const double sx = w / 58.0, sy = h / 43.0;
                    union { u32 u; float f; } u0 = {0}, u1 = {0}, v0 = {0}, v1 = {0};
                    u0.f = (float)((x0 + 0.25 * sx) / size.f - inset.f);
                    u1.f = (float)((x0 + 57.75 * sx) / size.f + inset.f);
                    v0.f = (float)((y0 + 0.25 * sy) / size.f - inset.f);
                    v1.f = (float)((y0 + 42.75 * sy) / size.f + inset.f);
                    const int su = (args[1] & 0x80000000u) != 0, sv = (args[1] & 0x40000000u) != 0;
                    gc_write_u32(ctx, su ? args[5] : args[3], u0.u); gc_write_u32(ctx, su ? args[3] : args[5], u1.u);
                    gc_write_u32(ctx, sv ? args[6] : args[4], v0.u); gc_write_u32(ctx, sv ? args[4] : args[6], v1.u);
                }
            }
        }
        /* Opt-in bounded trace for actual texture-list/UV verification. */
        static FILE* log;
        static int log_open;
        static unsigned lines;
        if (!log_open) { const char* e = getenv("PSO_CARD_ART_LOG"); log = e ? fopen(e, "w") : NULL; log_open = 1; }
        if (log && lines++ < 4096) {
            fprintf(log, "card %u mode %d low %08X high %08X result %08X width %08X height %08X free_slots %d sys_heap %d tex_heap %d\n",
                    request[1], card_art_mode, low, high, result, width, height, card_art_free_slots(ctx),
                    (int)card_art_free_heap(ctx, 0x8057EDACu), (int)card_art_free_heap(ctx, 0x8057ED54u));
            fflush(log);
        }
    }
    inside = 0;
    ctx->gpr[3] = result;
    ctx->pc = ret;
    return true;
}

static bool card_art_call(CPUState* ctx, u32 address) {
    if (address != 0x80226418u && address != 0x80226004u) return false;
    if (!card_art_mode && !hostgfx_card_art_highres()) return false;   /* launcher Options; PSO_CARD_ART_HIGHRES=0 */
    if (address == 0x80226004u) return card_art_mode && card_art_uv(ctx, address);
    {   /* PSO_CARD_ART_TRACE: every sprite draw (kind, card, logical size, caller) */
        static FILE* trace; static int trace_open; static unsigned n;
        if (!trace_open) { const char* e = getenv("PSO_CARD_ART_TRACE"); trace = e ? fopen(e, "w") : NULL; trace_open = 1; }
        if (trace && n++ < 20000) {
            fprintf(trace, "draw kind %u card %08X f1 %.3f f2 %.3f given %u lr %08X\n", ctx->gpr[5], ctx->gpr[6],
                    ctx->fpr[1], ctx->fpr[2], gc_read_u32(ctx, ctx->gpr[1] + 0x10), ctx->lr);
            fflush(trace);
        }
    }
    if (card_art_mode || ctx->gpr[5] != 2) return false;
    /* Enlarged previews (> 80x64) take the whole full-art picture; smaller draws (the 59x44 logical
     * thumbnail = 58x43 texels plus the game's one-unit inset; selected field slots reach 70x52) take the
     * thumbnail's crop of it (card_art_window). The reported previews are 102x81.
     * The draw's project flag also transforms ordinary 2D layout callbacks. */
    const int given = gc_read_u32(ctx, ctx->gpr[1] + 0x10) != 0;
    double width = ctx->fpr[1] * (given ? 1.0 : 59.0),
           height = ctx->fpr[2] * (given ? 1.0 : 44.0);
    /* r8 set: the draw sends its corners through the current matrix (Nj_CalcPoint, 80386F90), which is how the
     * deck editor and View Card enlarge a 58x43 thumbnail to about 100x74 (play_1104_171434.q2/q3). Measure the
     * size the same way: three corners through the same call, in scratch stack space below the caller's frame. */
    if (ctx->gpr[8] && width > 0 && height > 0) {
        const u32 v = (ctx->gpr[1] - 0x400u) & ~7u;
        const float corner[3][2] = {{0.f, 0.f}, {(float)width, 0.f}, {0.f, (float)height}};
        float out[3][2];
        u32 gpr[32]; f64 fpr[32], ps1[32]; const u32 lr = ctx->lr, ctr = ctx->ctr, cr = ctx->cr, xer = ctx->xer;
        memcpy(gpr, ctx->gpr, sizeof gpr); memcpy(fpr, ctx->fpr, sizeof fpr); memcpy(ps1, ctx->ps1, sizeof ps1);
        ctx->gpr[1] = v - 0x100u;
        for (int k = 0; k < 3; k++) {
            union { float f; u32 u; } x = {corner[k][0]}, y = {corner[k][1]}, z = {0.f};
            gc_write_u32(ctx, v, x.u); gc_write_u32(ctx, v + 4, y.u); gc_write_u32(ctx, v + 8, z.u);
            const u32 a[3] = {0, v, v};
            host_guest_call(ctx, 0x80386F90u, 3, a);
            x.u = gc_read_u32(ctx, v); y.u = gc_read_u32(ctx, v + 4);
            out[k][0] = x.f; out[k][1] = y.f;
        }
        memcpy(ctx->gpr, gpr, sizeof gpr); memcpy(ctx->fpr, fpr, sizeof fpr); memcpy(ctx->ps1, ps1, sizeof ps1);
        ctx->lr = lr; ctx->ctr = ctr; ctx->cr = cr; ctx->xer = xer;   /* the draw runs next with the caller's registers */
        width = hypot(out[1][0] - out[0][0], out[1][1] - out[0][1]);
        height = hypot(out[2][0] - out[0][0], out[2][1] - out[0][1]);
    }
    int mode;
    if (width > 80.0 && height > 64.0) mode = 1;
    else if (width >= 40.0 && height >= 30.0 && card_art_window(ctx->gpr[6] & 0x07FFFFFFu, NULL)) mode = 2;
    else return false;   /* tiny icons keep the thumbnail (no mipmaps in the full art) */
    u32 args[8];for (unsigned i = 0; i < 8; ++i) args[i] = ctx->gpr[3 + i];
    const u32 ret = ctx->lr & ~3u;
    card_art_mode = mode;
    const u32 result = host_guest_call(ctx, address, 8, args);
    card_art_mode = 0;
    ctx->gpr[3] = result;
    ctx->pc = ret;
    return true;
}
#endif
