/* host_movie.c - host movie player for the recomp.
 *
 * The game's movies are Sofdec .sfd files: an MPEG program stream with MPEG-1 video (640x448,
 * 30 fps) in stream 0xE0 and an ADX sound track in stream 0xC0. The game plays them with
 * movie.rel, an executable module the static recomp cannot run (PSO_SKIP_MOVIE_REL=1 makes
 * PSO3_TMovie_Ctor fail, so every movie used to be skipped).
 *
 * host.c calls host_movie_play from that skip hook: the movie is played here, blocking, exactly
 * where the game would have blocked in PSO3_TMovie_Update, and then the game carries on down its
 * own "movie object failed" path as before. Video: pl_mpeg (pl_mpeg.h, MIT, Dominic Szablewski)
 * -> RGBA -> hostgfx_movie_frame (a textured full-screen quad in the render window). Sound: the
 * ADX stream is pulled out of the program stream and handed to host_audio's movie player.
 * Start or A skips (the pad bits PSO3_TMovie_PollAbortInput tests).
 *
 * Needs the render window (PSO_GFX); headless runs skip movies as before. PSO_MOVIE=0 skips them
 * in the window too.
 */
#include "host_movie.h"
#include "host_audio.h"
#include "host_gfx.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PL_MPEG_IMPLEMENTATION
#include "pl_mpeg.h"

#ifdef _WIN32
#include <windows.h>
static double now_s(void) {
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
}
static void sleep_ms(int ms) { Sleep((DWORD)ms); }
#else
#include <time.h>
/* wall-clock seconds (clock() would be CPU time) and a real sleep: movie frames are paced by these */
static double now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + ts.tv_nsec * 1e-9;
}
static void sleep_ms(int ms) {
    struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
    if (ms > 0) nanosleep(&ts, NULL);
}
#endif

/* collect the payload of every packet of one stream id from an MPEG-1 program stream */
static u8* demux_stream(const u8* d, size_t n, u8 id, size_t* out_len) {
    u8* out = (u8*)malloc(n / 4 + 0x10000);
    size_t cap = n / 4 + 0x10000, len = 0;
    if (!out) return NULL;
    for (size_t i = 0; i + 6 <= n; ) {
        if (d[i] != 0 || d[i + 1] != 0 || d[i + 2] != 1) { i++; continue; }
        u8 sid = d[i + 3];
        if (sid == 0xBA) { i += 12; continue; }                 /* pack header (MPEG-1) */
        if (sid < 0xBB) { i += 4; continue; }
        size_t plen = ((size_t)d[i + 4] << 8) | d[i + 5], p = i + 6, end = p + plen;
        if (end > n) break;
        if (sid == id) {
            while (p < end && d[p] == 0xFF) p++;                /* stuffing */
            if (p < end && (d[p] & 0xC0) == 0x40) p += 2;       /* STD buffer size */
            if (p < end) {
                if ((d[p] & 0xF0) == 0x20) p += 5;              /* PTS */
                else if ((d[p] & 0xF0) == 0x30) p += 10;        /* PTS + DTS */
                else p += 1;                                    /* 0x0F: none */
            }
            if (p < end) {
                if (len + (end - p) > cap) {
                    cap = (len + (end - p)) * 2;
                    u8* t = (u8*)realloc(out, cap);
                    if (!t) { free(out); return NULL; }
                    out = t;
                }
                memcpy(out + len, d + p, end - p);
                len += end - p;
            }
        }
        i = end;
    }
    *out_len = len;
    return out;
}

int host_movie_play(CPUState* ctx, const char* name) {
    const char* e = getenv("PSO_MOVIE");
    if (!hostgfx_movie_supported() || (e && atoi(e) == 0) || !name || !name[0]) return 0;
    const char* disc = getenv("PSO_HOST_DISC");
    u32 off = 0, len = 0;
    if (!disc || !host_disc_lookup(ctx, name, &off, &len) || len < 0x1000) {
        printf("  [movie] \"%s\": not found on the disc - skipped\n", name);
        return 0;
    }
    u8* data = (u8*)malloc(len);
    if (!data || !host_disc_read(off, data, len)) {
        printf("  [movie] \"%s\": cannot read %u bytes - skipped\n", name, len);
        free(data);
        return 0;
    }

    plm_t* plm = plm_create_with_memory(data, len, 0);
    /* a Sofdec system header declares no video stream: look for the packets themselves */
    if (plm && !plm_get_num_video_streams(plm)) plm_probe(plm, 8 * 1024 * 1024);
    if (!plm || !plm_get_num_video_streams(plm)) {
        printf("  [movie] \"%s\": no MPEG-1 video stream - skipped\n", name);
        if (plm) plm_destroy(plm);
        free(data);
        return 0;
    }
    plm_set_audio_enabled(plm, 0);              /* the sound track is ADX, not MP2: host_audio plays it */
    int w = plm_get_width(plm), h = plm_get_height(plm);
    u8* rgba = (u8*)malloc((size_t)w * h * 4);
    size_t alen = 0;
    u8* adx = demux_stream(data, len, 0xC0, &alen);
    printf("  [movie] \"%s\": %dx%d, %.2f fps, sound track %u bytes - Start or A skips\n", name, w, h,
           plm_get_framerate(plm), (unsigned)alen);
    fflush(stdout);

    int played = 0, armed = 0, skipped = 0, closed = 0, shown = 0, dropped = 0;
    double t0 = 0;
    plm_frame_t* fr;
    while (rgba && (fr = plm_decode_video(plm)) != NULL) {
        if (!played) {                          /* the clock and the sound start with the first picture */
            played = 1;
            if (adx && alen > 0x100) host_audio_movie_start(ctx, adx, (u32)alen);   /* takes a copy */
            t0 = now_s() - fr->time;
        }
        double due = t0 + fr->time, t = now_s();
        if (t > due + 0.10) { dropped++; }      /* far behind: decode on, do not draw this one */
        else {
            while ((t = now_s()) < due) sleep_ms(due - t > 0.003 ? 1 : 0);
            plm_frame_to_rgba(fr, rgba, w * 4);
            for (int i = 3; i < w * h * 4; i += 4) rgba[i] = 0xFF;
            if (!hostgfx_movie_frame(ctx->ram, (unsigned)ctx->ram_size, rgba, (unsigned)w, (unsigned)h)) { closed = 1; break; }
            shown++;
            if (getenv("PSO_MOVIE_LOG") && shown % 90 == 1) {
                unsigned long long sum = 0;
                for (int i = 0; i < w * h * 4; i += 64) sum += rgba[i] + rgba[i + 1] + rgba[i + 2];
                printf("  [movie] frame %d at %.2f s: mean level %.1f\n", shown, fr->time, (double)sum / (w * h * 3 / 16.0));
                fflush(stdout);
            }
        }
        unsigned char pad[12];
        if (hostgfx_pad(pad)) {                 /* A = 0x0100, Start = 0x1000; released first, then pressed */
            unsigned b = ((unsigned)pad[0] << 8 | pad[1]) & 0x1100u;
            if (!b) armed = 1;
            else if (armed) { skipped = 1; break; }
        }
    }
    host_audio_movie_stop();
    hostgfx_movie_end();
    printf("  [movie] \"%s\": %s after %d frames (%d not drawn)\n", name,
           closed ? "window closed" : skipped ? "skipped" : "finished", shown + dropped, dropped);
    fflush(stdout);
    plm_destroy(plm);
    free(rgba);
    free(adx);
    free(data);
    return closed ? -1 : 1;
}

/* ---- cooperative playback: the credits movie ----------------------------------------------
 * The game's TMovieCard (the staff roll: ending_hunters.sfd / ending_arkz.sfd) runs the movie from its own
 * per-frame loop and draws its credits text and emblem as children over the picture. host.c hooks the
 * TMovie_* methods of that card onto these four calls, so the loop keeps running as the game wrote it
 * (and F5 saves work in it); the picture goes under each game frame (hostgfx_movie_bg). */
static struct {
    int active, played, finished, skipped, armed;
    plm_t* plm;
    u8 *data, *rgba, *adx;
    size_t alen;
    int w, h;
    double t0;
} co;

int host_movie_coop_open(CPUState* ctx, const char* name) {
    const char* e = getenv("PSO_MOVIE");
    if (co.active || !hostgfx_movie_supported() || (e && atoi(e) == 0) || !name || !name[0]) return 0;
    const char* disc = getenv("PSO_HOST_DISC");
    u32 off = 0, len = 0;
    if (!disc || !host_disc_lookup(ctx, name, &off, &len) || len < 0x1000) return 0;
    memset(&co, 0, sizeof co);
    co.data = (u8*)malloc(len);
    if (!co.data || !host_disc_read(off, co.data, len)) { free(co.data); memset(&co, 0, sizeof co); return 0; }
    co.plm = plm_create_with_memory(co.data, len, 0);
    if (co.plm && !plm_get_num_video_streams(co.plm)) plm_probe(co.plm, 8 * 1024 * 1024);
    if (!co.plm || !plm_get_num_video_streams(co.plm)) {
        if (co.plm) plm_destroy(co.plm);
        free(co.data);
        memset(&co, 0, sizeof co);
        return 0;
    }
    plm_set_audio_enabled(co.plm, 0);
    co.w = plm_get_width(co.plm);
    co.h = plm_get_height(co.plm);
    co.rgba = (u8*)malloc((size_t)co.w * co.h * 4);
    co.adx = demux_stream(co.data, len, 0xC0, &co.alen);
    co.active = co.rgba != NULL;
    printf("  [movie] \"%s\": %dx%d, %.2f fps (played inside the game's own loop, so its overlay shows)\n", name,
           co.w, co.h, plm_get_framerate(co.plm));
    fflush(stdout);
    return co.active;
}

/* one game frame of movie: decode the picture that is due and hand it to the renderer; 0 = the movie is over */
int host_movie_coop_next(CPUState* ctx) {
    plm_frame_t* fr = NULL;
    if (!co.active || co.finished) return 0;
    for (int tries = 0; tries < 8; tries++) {
        fr = plm_decode_video(co.plm);
        if (!fr) { co.finished = 1; return 0; }
        if (!co.played) {
            co.played = 1;
            if (co.adx && co.alen > 0x100) host_audio_movie_start(ctx, co.adx, (u32)co.alen);
            co.t0 = now_s() - fr->time;
        }
        double due = co.t0 + fr->time, t = now_s();
        if (t > due + 0.10) continue;                       /* far behind: decode on without drawing */
        while ((t = now_s()) < due) sleep_ms(due - t > 0.003 ? 1 : 0);
        break;
    }
    if (!fr) return 1;
    plm_frame_to_rgba(fr, co.rgba, co.w * 4);
    for (int i = 3; i < co.w * co.h * 4; i += 4) co.rgba[i] = 0xFF;
    hostgfx_movie_bg(co.rgba, (unsigned)co.w, (unsigned)co.h);
    return 1;
}

/* finished, or the player pressed A / Start (released first, then pressed - as host_movie_play) */
int host_movie_coop_done(void) {
    if (!co.active) return 1;
    if (co.finished || co.skipped) return 1;
    unsigned char pad[12];
    if (hostgfx_pad(pad)) {
        unsigned b = ((unsigned)pad[0] << 8 | pad[1]) & 0x1100u;
        if (!b) co.armed = 1;
        else if (co.armed) co.skipped = 1;
    }
    return co.skipped;
}

int host_movie_coop_active(void) { return co.active; }

void host_movie_coop_close(void) {
    if (!co.active) return;
    host_audio_movie_stop();
    hostgfx_movie_end();
    if (co.plm) plm_destroy(co.plm);
    free(co.rgba);
    free(co.adx);
    free(co.data);
    printf("  [movie] finished (%s)\n", co.skipped ? "skipped" : "played out");
    fflush(stdout);
    memset(&co, 0, sizeof co);
}

/* a save state taken inside the movie: reopen it and decode up to the frame the state was at (no picture drawn
 * on the way, no sound - the ADX track is not re-synchronised). 1 = playing again, 0 = could not (finished). */
int host_movie_coop_resume(CPUState* ctx, const char* name, unsigned frames) {
    if (co.active) return 1;
    if (!host_movie_coop_open(ctx, name)) return 0;
    double last = 0;
    for (unsigned i = 0; i < frames; i++) {
        plm_frame_t* fr = plm_decode_video(co.plm);
        if (!fr) { co.finished = 1; break; }
        last = fr->time;
    }
    co.played = 1;                              /* no sound start; the clock continues from here */
    co.t0 = now_s() - last;
    printf("  [movie] \"%s\": resumed at frame %u (silent)\n", name, frames);
    fflush(stdout);
    return 1;
}
