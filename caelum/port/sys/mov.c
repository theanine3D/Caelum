/* mov.c - host-movie hooks for the staff-roll (credits) movie.
 *
 * The staff roll (TCardStaffRoll) puts a TMovieCard on screen: a TMovie (the Sofdec player of movie.rel, which the
 * static recomp cannot run) whose per-frame loop (TMovieCard_Update) decodes a picture, updates the card's children
 * (the credits text and emblem objects the staff roll creates after the card), draws the picture and renders the
 * children over it. Until now the host played the whole movie blocking inside the movie.rel loader hook and let the
 * TMovie object fail and delete itself - so the credits text never ran, and F5 saves were refused all along.
 *
 * Now the loader hook (host.c) hands the TMovie a non-empty fake handle for the credits movies, and these functions
 * stand in for the movie.rel-backed methods of that one object (its 0xD0-byte player block carries MV_MAGIC at
 * +0xC8, so a block restored from a save state is recognised too):
 *   TMovie_Init               - make the player block (the decoder itself lives on the host, host_movie.c)
 *   TMovie_DecodeNextFrame    - decode the picture that is due and queue it UNDER the next game frame
 *   TMovie_IsPlaybackFinished - the movie ended, or A / Start was pressed
 *   TMovie_StopAndFree / TMovie_CloseStreamAndFree - release
 * (TMovieCard_DrawFrame is switched off in host.c: it is a generated leaf port already; SetOutputBuffers is a
 * harmless leaf.) The game's loop (TMovieCard_Update) then runs unchanged, credits text and all. Every function
 * falls back to the original body for any other object. A save state taken inside the movie resumes with no host
 * decoder: the movie is reopened at the frame it was at (silent); where that is impossible (no window) it counts
 * as finished and the staff roll goes on from there.
 */
#include "port.h"

extern int host_movie_coop_next(CPUState* ctx);
extern int host_movie_coop_resume(CPUState* ctx, const char* name, unsigned frames);
extern int host_movie_coop_done(void);
extern int host_movie_coop_active(void);
extern void host_movie_coop_close(void);

#define MV_MAGIC 0x484D4F56u    /* 'HMOV' */

/* field offsets of the 0xD0-byte TMovie player block (the host-driven credits movie only) */
enum {
    MOVIE_STATUS = 0x58,        /* decoder status: 2 = running, 3 = over */
    MOVIE_NAME = 0x80,          /* file name, 0x20 bytes, kept so a state resumed inside the movie can reopen it */
    MOVIE_PLAYING = 0x9C,       /* 1 = playing (0 once the host cannot resume it) */
    MOVIE_NAME_TERM = 0x9F,     /* last byte of the name: always 0 */
    MOVIE_FRAMES = 0xC4,        /* frames decoded so far (the resume point) */
    MOVIE_MAGIC = 0xC8,         /* MV_MAGIC while the host owns this block */
    MOVIE_FLAG = 0xCC,          /* the flag argument of TMovie_Init */
    MOVIE_SIZE = 0xD0,          /* size of the block */
    MOVIE_NAME_LEN = 0x20,      /* bytes of the name field */
    MOVIECARD_PLAYER = 0x20     /* TMovieCard: pointer to its TMovie player block */
};

#define GUEST_RAM_LO 0x80000000u    /* guest main-RAM pointer range check: [0x80000000, 0x81800000) */
#define GUEST_RAM_HI G_GUEST_RAM_HI

u32 g_mv_handle;    /* the fake movie.rel handle (8 bytes: stream, field 0), 0 = none */

static const u32 K_SysFree = PSO3_SysFree_8002C634;

/* called by host.c (recomp_host_call / pso_port_entry): these five are always hooked; each port falls back to the
 * original for an object that is not the credits movie */
int movie_hook_active(u32 address) {
    switch (address) {
    case PSO3_TMovie_Init: case PSO3_TMovie_DecodeNextFrame: case PSO3_TMovie_IsPlaybackFinished: case PSO3_TMovie_StopAndFree: case PSO3_TMovie_CloseStreamAndFree:
        return 1;
    default:
        return 0;
    }
}

/* host.c: is this TMovieCard's player block the host-driven one? */
int movie_card_is_hosted(CPUState* ctx, u32 card) {
    const u32 inst = g_u32(ctx, card + MOVIECARD_PLAYER);
    return inst >= GUEST_RAM_LO && inst < GUEST_RAM_HI && g_u32(ctx, inst + MOVIE_MAGIC) == MV_MAGIC;
}

static int hosted(CPUState* ctx, u32 inst) {
    return inst >= GUEST_RAM_LO && inst < GUEST_RAM_HI && g_u32(ctx, inst + MOVIE_MAGIC) == MV_MAGIC;
}

/* a save state taken inside the movie: the host decoder is gone - reopen the file at the frame it was at (once;
 * if that is not possible the movie counts as over). The card's loop asks IsPlaybackFinished first. */
static void ensure_resumed(CPUState* ctx, u32 inst) {
    if (host_movie_coop_active() || g_u32(ctx, inst + MOVIE_PLAYING) == 0) return;
    char nm[MOVIE_NAME_LEN + 1];
    for (u32 i = 0; i < MOVIE_NAME_LEN; i++) nm[i] = (char)g_u8(ctx, inst + MOVIE_NAME + i);
    nm[MOVIE_NAME_LEN] = 0;
    if (!nm[0]) {
        /* a state from before the name was kept: the staff roll picks its movie from this table by r13-0x4104 */
        const u32 idx = g_u32(ctx, 0x80581F20u - 0x4104u);
        const u32 s = idx < 4 ? g_u32(ctx, G_NJ_LIGHT_TABLE + 4 * idx) : 0;
        for (u32 i = 0; s >= GUEST_RAM_LO && s < GUEST_RAM_HI && i < MOVIE_NAME_LEN; i++) {
            nm[i] = (char)g_u8(ctx, s + i);
            nm[i + 1] = 0;
            if (!nm[i]) break;
        }
    }
    if (!host_movie_coop_resume(ctx, nm, g_u32(ctx, inst + MOVIE_FRAMES))) g_w32(ctx, inst + MOVIE_PLAYING, 0);
}

/* PSO3_TMovie_Init(this, name, flag, a, b): the original sets +0xCC, +0, then sets the decoder up in movie.rel */
void port_TMovie_Init(CPUState* ctx) {
    const u32 inst = ctx->gpr[3];
    if (!g_mv_handle) {
        ctx->gpr[3] = guest_call_original(ctx, PSO3_TMovie_Init, inst, ctx->gpr[4], ctx->gpr[5], ctx->gpr[6], ctx->gpr[7]);
        return;
    }
    for (u32 i = 0; i < MOVIE_SIZE; i += 4) g_w32(ctx, inst + i, 0);
    g_w32(ctx, inst + MOVIE_FLAG, ctx->gpr[5]);
    g_w32(ctx, inst + MOVIE_PLAYING, 1);                 /* playing */
    g_w32(ctx, inst + MOVIE_MAGIC, MV_MAGIC);
    for (u32 i = 0; i < MOVIE_NAME_LEN; i++) {            /* the file name (+0x80) and a frame counter (+0xC4), for a state resumed here */
        const u8 c = g_u8(ctx, ctx->gpr[4] + i);
        g_w8(ctx, inst + MOVIE_NAME + i, c);
        if (!c) break;
    }
    g_w8(ctx, inst + MOVIE_NAME_TERM, 0);
    ctx->gpr[3] = inst;
}

/* PSO3_TMovie_DecodeNextFrame(player): 1 = a picture was decoded; +0x58 = the decoder status (3 = over) */
void port_TMovie_DecodeNextFrame(CPUState* ctx) {
    const u32 inst = ctx->gpr[3];
    if (!hosted(ctx, inst)) {
        ctx->gpr[3] = guest_call_original(ctx, PSO3_TMovie_DecodeNextFrame, inst);
        return;
    }
    ensure_resumed(ctx, inst);
    const int more = host_movie_coop_active() && host_movie_coop_next(ctx);
    if (more) g_w32(ctx, inst + MOVIE_FRAMES, g_u32(ctx, inst + MOVIE_FRAMES) + 1);
    g_w32(ctx, inst + MOVIE_STATUS, more ? 2u : 3u);
    ctx->gpr[3] = more ? 1u : 0u;
}

/* PSO3_TMovie_IsPlaybackFinished(player) */
void port_TMovie_IsPlaybackFinished(CPUState* ctx) {
    const u32 inst = ctx->gpr[3];
    if (!hosted(ctx, inst)) {
        ctx->gpr[3] = guest_call_original(ctx, PSO3_TMovie_IsPlaybackFinished, inst);
        return;
    }
    ensure_resumed(ctx, inst);
    ctx->gpr[3] = (!host_movie_coop_active() || host_movie_coop_done()) ? 1u : 0u;
}

/* PSO3_TMovie_StopAndFree(player, flag): release the decoder, free the block when flag > 0 */
void port_TMovie_StopAndFree(CPUState* ctx) {
    const u32 inst = ctx->gpr[3];
    if (!hosted(ctx, inst)) {
        ctx->gpr[3] = guest_call_original(ctx, PSO3_TMovie_StopAndFree, inst, ctx->gpr[4]);
        return;
    }
    host_movie_coop_close();
    g_w32(ctx, inst + MOVIE_MAGIC, 0);
    if ((s16)ctx->gpr[4] > 0) guest_call(ctx, K_SysFree, inst);
    ctx->gpr[3] = inst;
}

/* PSO3_TMovie_CloseStreamAndFree(handle, flag): the fake handle is just two words (stream = field 0 = 1) */
void port_TMovie_CloseStreamAndFree(CPUState* ctx) {
    const u32 h = ctx->gpr[3];
    const int fake = h >= GUEST_RAM_LO && h < GUEST_RAM_HI && (h == g_mv_handle ||
                     (g_u32(ctx, h) == 1u && g_u32(ctx, h + 4) == 1u));
    if (!fake) {
        ctx->gpr[3] = guest_call_original(ctx, PSO3_TMovie_CloseStreamAndFree, h, ctx->gpr[4]);
        return;
    }
    if (h == g_mv_handle) g_mv_handle = 0;
    if ((s16)ctx->gpr[4] > 0) guest_call(ctx, K_SysFree, h);
    ctx->gpr[3] = h;
}
