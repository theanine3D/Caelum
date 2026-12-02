/* host_audio.c - host sound for the recomp.
 *
 * The game's sound runs on two vendor libraries that are port-replace (pso_ep3_audio.md):
 *   - CRI ADXT: three stream players - two for the music (a crossfade pair) and one for long
 *     effects/voices. The game calls ~15 ADXT entry points.
 *   - MusyX: the sound effects - sndFXStartParaInfo / sndFXCtrl / sndFXKeyOff / sndFXCheck on
 *     the 21 groups of SOUND.BIN (an AFS of .proj/.pool/.sdir/.samp per group).
 * Their real bodies need the DSP, ARAM streaming and interrupt-driven servers the recomp does not
 * have (PSO_AUDIO_STUB=1 skips the game's audio init). This file serves both at their entry
 * points instead:
 *   - an ADX decoder streaming from the disc image (PSO_HOST_DISC) or from guest memory (ACX),
 *   - a small MusyX player: FX table -> SoundMacro -> DSP-ADPCM sample, with the macro commands
 *     this game's 690 macros actually use (StartSample, Wait, SetAdsr, KeyOff, StopSample,
 *     ScaleVolume, PitchWheelR, VolSelect; the rest are skipped),
 *   - a 48 kHz stereo mixer on a waveOut thread.
 * FX ids are unique across the 21 groups (0..696), so every group is loaded from the disc at start
 * and the game's group push/pop calls are ignored.
 *
 * Switches: PSO_AUDIO=1/0 forces it on/off (default: on with a render window, off headless -
 * player states feed back into the game, so headless runs stay deterministic without it);
 * PSO_AUDIO_LOG=1 logs the calls; PSO_AUDIO_WAV=<file> also writes the mix to a WAV file;
 * PSO_AUDIO_VOL=<percent> master volume (default 100).
 *
 * Not done: reverb/aux effects, surround, the MusyX volume curve (a square law is used), sample
 * accurate macro timing (commands run on 10 ms block boundaries), the AFS segment sequencer
 * (PSO3_BGM_AfsSegmentSequencer - nothing in this game switches it on).
 */
#include "host_audio.h"
#include "host_gfx.h"
#include "host_thread.h"   /* HT_LOAD_ACQ / HT_STORE_REL */

#include <math.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>

#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#endif

#define OUT_RATE 48000
#define BLK 480                 /* frames per block: 10 ms */
#define NBUF 6
#define PI_F 3.14159265358979f

/* the game's ADXT handles: DAT_80458CB8[0..1] = music pair, [2] = effect stream */
#define ADXT_HANDLES 0x80458CB8u
#define ADXT_TOKEN   0xAD0A0001u
#define R13          0x80581F20u

static int a_log;
/* Output mode chosen in Options > Sound, from sndOutputMode: 0 monaural, 1 stereo, 2 surround (Dolby
 * Pro Logic II). Mono is a downmix in render(); surround is not encoded yet (plays as stereo). */
static volatile int a_mode = 1;
extern void launcher_save_sound_mode(int stereo);    /* launcher_boot.c: [audio] sound_mode in caelum.ini */
/* PSO_AUDIO_SPANLOG=1: how often the game supplies a surround pan (span), to decide the Dolby work */
static int a_spanlog;
static u32 sp_stream_calls, sp_stream_nz, sp_fx_calls, sp_fx_para, sp_fx_para_nz, sp_ctrl_seen[256];
static float a_master = 1.0f;
static atomic_int a_live_volume = ATOMIC_VAR_INIT(-1);
static atomic_int a_skip_logo; /* game-thread option snapshot for the audio mixer */
void host_audio_set_volume(int percent) {
    atomic_store(&a_live_volume, percent < 0 ? 0 : percent > 100 ? 100 : percent);
}

/* ------------------------------------------------------------------ guest memory */
static u8* gptr(CPUState* ctx, u32 addr, u32 n) {
    if (addr < GC_RAM_BASE || (u64)(addr - GC_RAM_BASE) + n > ctx->ram_size) return NULL;
    return ctx->ram + (addr - GC_RAM_BASE);
}
static u32 g32(CPUState* ctx, u32 addr) {
    const u8* p = gptr(ctx, addr, 4);
    return p ? ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3] : 0;
}
static void gw32(CPUState* ctx, u32 addr, u32 v) {
    u8* p = gptr(ctx, addr, 4);
    if (p) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
}
static u32 rb32(const u8* p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }
static u32 rb16(const u8* p) { return ((u32)p[0] << 8) | p[1]; }
static u32 rl32(const u8* p) { return ((u32)p[3] << 24) | ((u32)p[2] << 16) | ((u32)p[1] << 8) | p[0]; }

/* ------------------------------------------------------------------ ADX stream players */
typedef struct {
    int stat;                   /* ADXT_GetStat: 0 stop, 3 playing, 5 play end */
    int paused;
    float gain;                 /* ADXT_SetOutVol (0.1 dB units) as a linear factor */
    float mvol, pan;            /* sndStreamMixParameterEx: volume factor, pan 0..1 */
    u8* mem; u32 mem_len;       /* in-memory source (owned copy), or ... */
    u64 base; u32 len;          /* ... a byte range of the disc image */
    u32 data_off, total, ls, le;
    int ch, rate, c1, c2, loop;
    u32 pos;                    /* next sample to decode */
    s32 h1[2], h2[2];
    s16 pcm[2][32]; int pn, pi;
    float cur[2], nxt[2]; double frac;
    u8 cache[0x4800]; u64 cache_pos; u32 cache_len;
    char name[64];
} Adx;

static Adx adx[4];                          /* 0-1 music pair, 2 effect stream, 3 movie sound track */
static int a_disc;                          /* 1 = a disc image is set (PSO_HOST_DISC) */

static bool adx_bytes(Adx* a, u32 off, u8* dst, u32 n) {
    if (a->mem) {
        if ((u64)off + n > a->mem_len) return false;
        memcpy(dst, a->mem + off, n);
        return true;
    }
    if ((u64)off + n > a->len || !a_disc) return false;
    if (off < a->cache_pos || (u64)off + n > a->cache_pos + a->cache_len) {
        u32 want = sizeof a->cache;
        if ((u64)off + want > a->len) want = a->len - off;
        if (!host_disc_read(a->base + off, a->cache, want)) return false;
        a->cache_len = want;
        a->cache_pos = off;
        if (n > a->cache_len) return false;
    }
    memcpy(dst, a->cache + (off - a->cache_pos), n);
    return true;
}

static void adx_free_src(Adx* a) {
    free(a->mem);
    a->mem = NULL; a->mem_len = 0; a->len = 0; a->cache_len = 0; a->cache_pos = 0;
}

/* parse the header of the source set in a->mem or a->base/len; false = not a playable ADX */
static bool adx_open(Adx* a) {
    u8 h[0x40];
    memset(h, 0, sizeof h);
    if (!adx_bytes(a, 0, h, 0x14) || h[0] != 0x80 || h[1] != 0x00) return false;
    u32 copyr = rb16(h + 2);
    a->data_off = copyr + 4;
    if (h[4] != 3 || h[5] != 18 || h[6] != 4) return false;     /* standard ADX: 18-byte blocks, 4 bit */
    a->ch = h[7];
    a->rate = (int)rb32(h + 8);
    a->total = rb32(h + 0xC);
    if (a->ch < 1 || a->ch > 2 || a->rate < 4000 || a->rate > 96000) return false;
    u32 hp = rb16(h + 0x10), ver = h[0x12];
    a->loop = 0;
    u32 hl = a->data_off < sizeof h ? a->data_off : (u32)sizeof h;
    if (hl > 0x14) adx_bytes(a, 0x14, h + 0x14, hl - 0x14);
    if (ver == 3 && a->data_off >= 0x2C) {
        if (rb32(h + 0x18)) { a->loop = 1; a->ls = rb32(h + 0x1C); a->le = rb32(h + 0x24); }
    } else if (ver == 4 && a->data_off >= 0x38) {
        if (rb32(h + 0x24)) { a->loop = 1; a->ls = rb32(h + 0x28); a->le = rb32(h + 0x30); }
    }
    if (a->mem) {                               /* a muxed movie track may carry no usable length */
        u32 avail = a->mem_len > a->data_off ? (a->mem_len - a->data_off) / (18u * (u32)a->ch) * 32u : 0;
        if (a->total == 0 || a->total > avail) a->total = avail;
    }
    if (a->loop && (a->le <= a->ls || a->le > a->total)) a->loop = 0;
    double z = cos(2.0 * 3.14159265358979 * (double)hp / (double)a->rate);
    double aa = 1.41421356237 - z, bb = 1.41421356237 - 1.0;
    double c = (aa - sqrt((aa + bb) * (aa - bb))) / bb;
    a->c1 = (int)floor(c * 8192.0);
    a->c2 = (int)floor(c * c * -4096.0);
    a->pos = 0; a->pn = a->pi = 0; a->frac = 1.0;
    memset(a->h1, 0, sizeof a->h1); memset(a->h2, 0, sizeof a->h2);
    a->cur[0] = a->cur[1] = a->nxt[0] = a->nxt[1] = 0;
    return true;
}

/* decode the block holding sample a->pos; false at the end of the stream */
static bool adx_block(Adx* a) {
    if (a->loop && a->pos >= a->le) a->pos = a->ls;
    if (a->pos >= a->total) return false;
    u32 f = a->pos / 32;
    u8 b[36];
    if (!adx_bytes(a, a->data_off + f * 18u * (u32)a->ch, b, 18u * (u32)a->ch)) return false;
    for (int c = 0; c < a->ch; c++) {
        const u8* p = b + 18 * c;
        u32 sw = rb16(p);
        if (sw == 0x8001) return false;                         /* end-of-stream marker block */
        s32 scale = (s32)(sw & 0x1FFF) + 1, h1 = a->h1[c], h2 = a->h2[c];
        for (int i = 0; i < 32; i++) {
            s32 nib = (i & 1) ? (p[2 + i / 2] & 0xF) : (p[2 + i / 2] >> 4);
            if (nib & 8) nib -= 16;
            s32 s = nib * scale + ((a->c1 * h1 + a->c2 * h2) >> 12);
            if (s > 32767) s = 32767; else if (s < -32768) s = -32768;
            a->pcm[c][i] = (s16)s;
            h2 = h1; h1 = s;
        }
        a->h1[c] = h1; a->h2[c] = h2;
    }
    u32 end = f * 32 + 32;
    if (a->loop && end > a->le) end = a->le;
    if (end > a->total) end = a->total;
    a->pi = (int)(a->pos - f * 32);
    a->pn = (int)(end - f * 32);
    a->pos = end;
    return a->pi < a->pn;
}

static void adx_pull(Adx* a, float out[2]) {
    if (a->pi >= a->pn && !adx_block(a)) {
        out[0] = out[1] = 0;
        if (a->stat == 3) a->stat = 5;
        return;
    }
    out[0] = a->pcm[0][a->pi];
    out[1] = a->ch == 2 ? a->pcm[1][a->pi] : out[0];
    a->pi++;
}

static void adx_mix(Adx* a, float* acc) {
    if (a->stat != 3 || a->paused) return;
    double step = (double)a->rate / OUT_RATE;
    float g = a->gain * a->mvol * a_master;
    /* Skip Opening Intro silences only this file, never another stream or SE.
     * Keep decoding so ADXT status, fades and deterministic timing are unchanged. */
    if (atomic_load(&a_skip_logo) && !a->mem && !strcmp(a->name, "logo_2.adx")) g = 0.f;
    float gl = g, gr = g;
    if (a->pan < 0.5f) gr *= a->pan * 2.0f; else gl *= (1.0f - a->pan) * 2.0f;
    for (int i = 0; i < BLK; i++) {
        while (a->frac >= 1.0) {
            a->cur[0] = a->nxt[0]; a->cur[1] = a->nxt[1];
            adx_pull(a, a->nxt);
            a->frac -= 1.0;
        }
        float f = (float)a->frac;
        acc[2 * i]     += (a->cur[0] + (a->nxt[0] - a->cur[0]) * f) * gl;
        acc[2 * i + 1] += (a->cur[1] + (a->nxt[1] - a->cur[1]) * f) * gr;
        a->frac += step;
        if (a->stat != 3) break;
    }
}

/* ------------------------------------------------------------------ MusyX data */
typedef struct { u16 id; u8 key; u32 rate, n, ls, ll; const u8* data; u32 data_len; s16 coef[16]; s16* pcm; } Samp;
typedef struct { u16 id; const u8* body; u32 len; } Macro;
typedef struct { u16 id; u16 att, dec, sus, rel; } AdsrTab;
typedef struct { u16 macro; u8 vol, pan, key, grp, used; } Fx;
typedef struct { Samp* samp; int nsamp; Macro* mac; int nmac; AdsrTab* adsr; int nadsr; } Group;

#define MAX_GROUPS 32
#define MAX_FX 1024
static u32 snd_bin_size;
static u8* snd_bin;
static Group grp[MAX_GROUPS];
static int ngrp;
static Fx fxtab[MAX_FX];

static void snd_load_group(const u8* proj, u32 pl, const u8* pool, u32 ol, const u8* sdir, u32 dl,
                           const u8* samp, u32 sl) {
    if (ngrp >= MAX_GROUPS || pl < 0x28 || ol < 0x10) return;
    Group* g = &grp[ngrp];
    /* .proj: one group header; SFX table = u16 count, u16 pad, 10-byte entries */
    u32 pt = rb32(proj + 0x1C);
    if (rb16(proj + 6) == 1 && pt + 4 <= pl) {
        u32 cnt = rb16(proj + pt);
        for (u32 i = 0; i < cnt && pt + 4 + 10 * i + 10 <= pl; i++) {
            const u8* e = proj + pt + 4 + 10 * i;
            u32 id = rb16(e);
            if (id >= MAX_FX) continue;
            fxtab[id].macro = (u16)rb16(e + 2);
            fxtab[id].vol = e[6]; fxtab[id].pan = e[7]; fxtab[id].key = e[8];
            fxtab[id].grp = (u8)ngrp; fxtab[id].used = 1;
        }
    }
    /* .pool: macros and tables are lists of { u32 size, u16 id, u16 pad, data }, end 0xFFFFFFFF */
    for (int pass = 0; pass < 2; pass++) {
        u32 start = rb32(pool + 4 * pass), n = 0;
        if (!start) continue;
        for (u32 o = start; o + 8 <= ol; ) {
            u32 size = rb32(pool + o);
            if (size == 0xFFFFFFFFu || size < 8 || o + size > ol) break;
            n++; o += size;
        }
        if (pass == 0) g->mac = (Macro*)calloc(n ? n : 1, sizeof(Macro));
        else g->adsr = (AdsrTab*)calloc(n ? n : 1, sizeof(AdsrTab));
        u32 k = 0;
        for (u32 o = start; o + 8 <= ol && k < n; k++) {
            u32 size = rb32(pool + o);
            const u8* d = pool + o + 8;
            if (pass == 0) {
                g->mac[k].id = (u16)rb16(pool + o + 4); g->mac[k].body = d; g->mac[k].len = (size - 8) / 8;
            } else if (size >= 16) {        /* ADSR: attack, decay (ms), sustain (/4096), release (ms), LE */
                g->adsr[k].id = (u16)rb16(pool + o + 4);
                g->adsr[k].att = (u16)(d[0] | (d[1] << 8)); g->adsr[k].dec = (u16)(d[2] | (d[3] << 8));
                g->adsr[k].sus = (u16)(d[4] | (d[5] << 8)); g->adsr[k].rel = (u16)(d[6] | (d[7] << 8));
            }
            o += size;
        }
        if (pass == 0) g->nmac = (int)n; else g->nadsr = (int)n;
    }
    /* .sdir: 32-byte entries, end 0xFFFFFFFF; then the DSP-ADPCM parameter blocks */
    u32 n = 0;
    while (32 * n + 4 <= dl && rb32(sdir + 32 * n) != 0xFFFFFFFFu) n++;
    g->samp = (Samp*)calloc(n ? n : 1, sizeof(Samp));
    g->nsamp = (int)n;
    for (u32 i = 0; i < n; i++) {
        const u8* e = sdir + 32 * i;
        Samp* s = &g->samp[i];
        u32 off = rb32(e + 4), ap = rb32(e + 0x1C);
        s->id = (u16)rb16(e); s->key = e[0xC]; s->rate = rb16(e + 0xE);
        s->n = rb32(e + 0x10) & 0xFFFFFFu; s->ls = rb32(e + 0x14); s->ll = rb32(e + 0x18);
        if (off >= sl || ap + 8 + 32 > dl) { s->n = 0; continue; }
        s->data = samp + off; s->data_len = sl - off;
        for (int c = 0; c < 16; c++) s->coef[c] = (s16)rb16(sdir + ap + 8 + 2 * c);   /* after u16 bytes/frame, ps, lps, hist2, hist1 */
        if (s->ls + s->ll > s->n) s->ll = 0;
    }
    ngrp++;
}

static void snd_load(CPUState* ctx) {
    u32 off, len;
    if (!a_disc || !host_disc_lookup(ctx, "SOUND.BIN", &off, &len)) {
        printf("  [audio] SOUND.BIN not found on the disc: no sound effects\n");
        return;
    }
    snd_bin = (u8*)malloc(len);
    if (!snd_bin || !host_disc_read(off, snd_bin, len) ||
        memcmp(snd_bin, "AFS", 3) != 0) {
        printf("  [audio] SOUND.BIN unreadable: no sound effects\n");
        return;
    }
    snd_bin_size=len;
    u32 count = rl32(snd_bin + 4);
    for (u32 i = 0; i + 3 < count; i += 4) {
        const u8* f[4]; u32 l[4]; bool ok = true;
        for (int k = 0; k < 4; k++) {
            u32 o = rl32(snd_bin + 8 + 8 * (i + k));
            l[k] = rl32(snd_bin + 12 + 8 * (i + k));
            if ((u64)o + l[k] > len) ok = false;
            f[k] = snd_bin + o;
        }
        if (ok) snd_load_group(f[0], l[0], f[1], l[1], f[2], l[2], f[3], l[3]);
    }
    int nfx = 0, nsm = 0;
    for (int i = 0; i < MAX_FX; i++) nfx += fxtab[i].used;
    for (int i = 0; i < ngrp; i++) nsm += grp[i].nsamp;
    printf("  [audio] SOUND.BIN: %d groups, %d effects, %d samples\n", ngrp, nfx, nsm);
}

/* decode a whole DSP-ADPCM sample to PCM on first use */
static void samp_decode(Samp* s) {
    if (s->pcm || !s->n) return;
    u32 frames = (s->n + 13) / 14;
    if ((u64)frames * 8 > s->data_len) { frames = s->data_len / 8; if (s->n > frames * 14) s->n = frames * 14; }
    s->pcm = (s16*)calloc(s->n + 1, sizeof(s16));
    if (!s->pcm) { s->n = 0; return; }
    s32 h1 = 0, h2 = 0;
    u32 k = 0;
    for (u32 f = 0; f < frames && k < s->n; f++) {
        const u8* p = s->data + 8 * f;
        s32 c1 = s->coef[2 * (p[0] >> 4 & 7)], c2 = s->coef[2 * (p[0] >> 4 & 7) + 1], sc = p[0] & 0xF;
        for (int i = 0; i < 14 && k < s->n; i++) {
            s32 nib = (i & 1) ? (p[1 + i / 2] & 0xF) : (p[1 + i / 2] >> 4);
            if (nib & 8) nib -= 16;
            s32 v = ((nib << sc) * 2048 + 1024 + c1 * h1 + c2 * h2) >> 11;
            if (v > 32767) v = 32767; else if (v < -32768) v = -32768;
            s->pcm[k++] = (s16)v;
            h2 = h1; h1 = v;
        }
    }
}

/* ------------------------------------------------------------------ MusyX voices */
enum { ENV_ATT, ENV_DEC, ENV_SUS, ENV_REL };
typedef struct {
    int on; u32 vid; u16 fid; Group* g;
    const u8* mac; u32 mlen, mpc;
    int waiting, w_keyoff, w_sampend; double w_ms;
    Samp* s; double pos; int samp_on;
    float vol7, pan, volsel, scale, bend;
    int key, pb_up, pb_down;
    int have_adsr, env_ph; float att, dec, sus, rel, env, rel_from; double env_t;
    int keyoff;
    float last_l, last_r;       /* gains at the end of the previous block (ramped) */
} Voice;

#define MAX_VOICES 64
static Voice voice[MAX_VOICES];
static u32 next_vid = 1;
static float snd_master = 1.0f;
static volatile int se_muted;           /* Sound Balance SE slider at its minimum: silent, as on the console */

static void voice_keyoff(Voice* v) {
    if (v->keyoff) return;
    v->keyoff = 1;
    if (!v->w_keyoff || !v->waiting) {          /* no macro waiting for it: release and die */
        v->env_ph = ENV_REL; v->env_t = 0; v->rel_from = v->env;
        if (!v->have_adsr || v->rel < 1.0f) v->rel = 40.0f;
    }
}

static void voice_start_sample(Voice* v, u32 id) {
    v->s = NULL; v->samp_on = 0;
    for (int i = 0; i < v->g->nsamp; i++)
        if (v->g->samp[i].id == id) { v->s = &v->g->samp[i]; break; }
    if (!v->s) return;
    samp_decode(v->s);
    if (!v->s->n) { v->s = NULL; return; }
    v->pos = 0; v->samp_on = 1;
    if (v->env_ph != ENV_REL) { v->env_ph = ENV_ATT; v->env_t = 0; }
}

/* run macro commands until a wait or the end. Command bytes: the file stores two byte-swapped
 * words, so c[0] (the opcode) is body[3], c[1] body[2], ... c[4] body[7] ... c[7] body[4]. */
static void voice_macro(Voice* v, double dt_ms) {
    if (v->waiting) {
        bool done = false;
        if (v->w_ms >= 0) { v->w_ms -= dt_ms; if (v->w_ms <= 0) done = true; }
        if (v->w_keyoff && v->keyoff) done = true;
        if (v->w_sampend && !v->samp_on) done = true;
        if (!done) return;
        v->waiting = 0;
    }
    for (int guard = 0; guard < 64; guard++) {
        if (v->mpc >= v->mlen) { v->on = 0; return; }
        const u8* b = v->mac + 8 * v->mpc++;
        u8 c[8] = { b[3], b[2], b[1], b[0], b[7], b[6], b[5], b[4] };
        switch (c[0]) {
        case 0x00: case 0x01:                       /* End / Stop */
            v->on = 0;
            return;
        case 0x07: {                                /* WaitMs: keyOff, random, sampleEnd, abs, ms, time */
            u32 t = c[6] | (c[7] << 8);
            v->w_keyoff = c[1]; v->w_sampend = c[3];
            v->w_ms = t == 0xFFFF ? -1.0 : (double)t;
            if (v->w_keyoff && v->keyoff) break;
            if (v->w_sampend && !v->samp_on) break;
            if (t == 0) break;
            v->waiting = 1;
            return;
        }
        case 0x0C: {                                /* SetAdsr: table id */
            u32 id = c[1] | (c[2] << 8);
            for (int i = 0; i < v->g->nadsr; i++)
                if (v->g->adsr[i].id == id) {
                    v->have_adsr = 1;
                    v->att = v->g->adsr[i].att; v->dec = v->g->adsr[i].dec;
                    v->sus = v->g->adsr[i].sus / 4096.0f; v->rel = v->g->adsr[i].rel;
                    if (v->sus > 1.0f) v->sus = 1.0f;
                    break;
                }
            break;
        }
        case 0x0D:                                  /* ScaleVolume: scale /127, add */
            v->scale = v->scale * (c[1] / 127.0f) + c[2] / 127.0f;
            break;
        case 0x10:                                  /* StartSample: sample id */
            voice_start_sample(v, c[1] | (c[2] << 8));
            break;
        case 0x11:                                  /* StopSample */
            v->samp_on = 0;
            break;
        case 0x12:                                  /* KeyOff */
            v->env_ph = ENV_REL; v->env_t = 0; v->rel_from = v->env;
            if (!v->have_adsr || v->rel < 1.0f) v->rel = 40.0f;
            break;
        case 0x33:                                  /* PitchWheelR: range up, down (semitones) */
            v->pb_up = c[1]; v->pb_down = c[2];
            break;
        case 0x40:                                  /* VolSelect: controller 7 scaled by percent */
            v->volsel = c[2] / 100.0f;
            break;
        default:                                    /* age/priority bookkeeping etc. */
            break;
        }
    }
}

static void voice_mix(Voice* v, float* acc) {
    const double dt = 1000.0 * BLK / OUT_RATE;
    voice_macro(v, dt);
    if (!v->on) return;
    /* envelope, once per block */
    v->env_t += dt;
    switch (v->env_ph) {
    case ENV_ATT:
        if (!v->have_adsr || v->att < 1.0f || v->env_t >= v->att) { v->env = 1.0f; v->env_ph = v->have_adsr ? ENV_DEC : ENV_SUS; v->env_t = 0; }
        else v->env = (float)(v->env_t / v->att);
        break;
    case ENV_DEC:
        if (v->dec < 1.0f || v->env_t >= v->dec) { v->env = v->sus; v->env_ph = ENV_SUS; }
        else v->env = 1.0f + (v->sus - 1.0f) * (float)(v->env_t / v->dec);
        break;
    case ENV_SUS:
        break;
    case ENV_REL:
        if (v->env_t >= v->rel) { v->on = 0; return; }
        v->env = v->rel_from * (1.0f - (float)(v->env_t / v->rel));
        break;
    }
    float vol = (v->vol7 / 127.0f) * v->volsel * v->scale;
    float g = se_muted ? 0.f : v->env * vol * vol * snd_master * a_master;
    float th = (v->pan / 127.0f) * (PI_F / 2.0f);
    float gl = g * cosf(th) * 1.41421356f, gr = g * sinf(th) * 1.41421356f;
    if (v->s && v->samp_on) {
        Samp* s = v->s;
        double semis = (double)(v->key - s->key) + v->bend;
        double step = (double)s->rate * pow(2.0, semis / 12.0) / OUT_RATE;
        double end = s->ll ? (double)(s->ls + s->ll) : (double)s->n;
        float l0 = v->last_l, r0 = v->last_r, dl = (gl - l0) / BLK, dr = (gr - r0) / BLK;
        for (int i = 0; i < BLK; i++) {
            if (v->pos >= end) {
                if (s->ll) v->pos -= (double)s->ll;
                else { v->samp_on = 0; break; }
            }
            u32 ip = (u32)v->pos;
            float fr = (float)(v->pos - ip);
            u32 ip1 = ip + 1;
            if (ip1 >= (u32)end) ip1 = s->ll ? s->ls : ip;
            float smp = s->pcm[ip] + (s->pcm[ip1] - s->pcm[ip]) * fr;
            l0 += dl; r0 += dr;
            acc[2 * i] += smp * l0;
            acc[2 * i + 1] += smp * r0;
            v->pos += step;
        }
    }
    v->last_l = gl; v->last_r = gr;
}

static Voice* voice_find(u32 vid) {
    if (vid == 0xFFFFFFFFu) return NULL;
    for (int i = 0; i < MAX_VOICES; i++)
        if (voice[i].on && voice[i].vid == vid) return &voice[i];
    return NULL;
}

static u32 fx_start(u32 fid, u32 vol, u32 pan) {
    if (fid >= MAX_FX || !fxtab[fid].used) return 0xFFFFFFFFu;
    Fx* fx = &fxtab[fid];
    Group* g = &grp[fx->grp];
    const Macro* m = NULL;
    for (int i = 0; i < g->nmac; i++)
        if (g->mac[i].id == (fx->macro & 0x3FFF)) { m = &g->mac[i]; break; }
    if (!m) return 0xFFFFFFFFu;
    Voice* v = NULL;
    for (int i = 0; i < MAX_VOICES; i++)
        if (!voice[i].on) { v = &voice[i]; break; }
    if (!v) return 0xFFFFFFFFu;
    memset(v, 0, sizeof *v);
    v->on = 1; v->fid = (u16)fid; v->g = g;
    v->vid = next_vid++;
    if (next_vid >= 0xFFFFFFF0u) next_vid = 1;
    v->mac = m->body; v->mlen = m->len;
    v->vol7 = (float)(vol > 127 ? 127 : vol) * fx->vol / 127.0f;
    v->pan = (float)(pan > 127 ? fx->pan : pan);
    v->key = fx->key;
    v->volsel = 1.0f; v->scale = 1.0f; v->env = 1.0f; v->env_ph = ENV_ATT;
    v->pb_up = v->pb_down = 2;
    v->last_l = v->last_r = 0;
    return v->vid;
}

/* ------------------------------------------------------------------ mixer + output */
#ifdef _WIN32
static CRITICAL_SECTION a_cs;
static HWAVEOUT a_wo;
static WAVEHDR a_hdr[NBUF];
static s16 a_buf[NBUF][BLK * 2];
static HANDLE a_ev, a_thread;
static volatile LONG a_quit;
#define LOCK() EnterCriticalSection(&a_cs)
#define UNLOCK() LeaveCriticalSection(&a_cs)
#else
/* Linux: the mixer thread pushes 10 ms blocks into the window DLL's SDL3 audio stream (hostgfx_audio_push), keeping
 * about NBUF blocks queued - the same latency as the Windows waveOut ring */
#include "host_thread.h"
static CRITICAL_SECTION a_cs;
static ht_thread a_thread;
static int a_thread_on, a_sink;
static volatile LONG a_quit;
#define LOCK() EnterCriticalSection(&a_cs)
#define UNLOCK() LeaveCriticalSection(&a_cs)
#endif
static FILE* a_wav;
static u32 a_wav_bytes;
static int a_started;

static atomic_int a_muted;

void host_audio_set_muted(int muted) { atomic_store(&a_muted, muted != 0); }

/* ------------------------------------------------------------------ custom one-shot sounds
 * Modpack sounds a card plays in place of one of its figure's sounds (caelum_card_sound.txt, figure_skin.h): 16-bit
 * PCM at its own rate, mixed like a sound effect (SE volume, muted with the SE slider at its minimum). */
typedef struct { const s16* pcm; u32 frames; int ch, rate, on; double pos; } Custom;
#define MAX_CUSTOM 16
static Custom custom[MAX_CUSTOM];

int host_audio_custom_play(const s16* pcm, u32 frames, int channels, int rate) {
    if (!pcm || !frames || (channels != 1 && channels != 2) || rate < 4000 || rate > 96000) return 0;
    LOCK();
    Custom* c = NULL;
    for (int i = 0; i < MAX_CUSTOM && !c; i++) if (!custom[i].on) c = &custom[i];
    if (!c) {                                   /* all busy: take the one nearest its end */
        c = &custom[0];
        for (int i = 1; i < MAX_CUSTOM; i++)
            if (custom[i].frames - custom[i].pos < c->frames - c->pos) c = &custom[i];
    }
    c->pcm = pcm; c->frames = frames; c->ch = channels; c->rate = rate; c->pos = 0; c->on = 1;
    UNLOCK();
    return 1;
}

static void custom_mix(Custom* c, float* acc) {
    const double step = (double)c->rate / OUT_RATE;
    const float g = se_muted ? 0.f : snd_master * a_master;
    for (int i = 0; i < BLK; i++) {
        if (c->pos >= c->frames) { c->on = 0; break; }
        const u32 ip = (u32)c->pos, ip1 = ip + 1 < c->frames ? ip + 1 : ip;
        const float fr = (float)(c->pos - ip);
        for (int k = 0; k < 2; k++) {
            const int ch = c->ch == 2 ? k : 0;
            const float a = c->pcm[ip * c->ch + ch], b = c->pcm[ip1 * c->ch + ch];
            acc[2 * i + k] += (a + (b - a) * fr) * g;
        }
        c->pos += step;
    }
}

static void render(s16* out,int device) {
    static float acc[BLK * 2];
    memset(acc, 0, sizeof acc);
    LOCK();
    const int live_volume = atomic_load(&a_live_volume);
    if (live_volume >= 0) a_master = live_volume / 100.0f;
    if(device && hostgfx_det_clock()) { UNLOCK(); memset(out,0,BLK*4);return; }
    for (int i = 0; i < 4; i++) adx_mix(&adx[i], acc);
    for (int i = 0; i < MAX_VOICES; i++)
        if (voice[i].on) voice_mix(&voice[i], acc);
    for (int i = 0; i < MAX_CUSTOM; i++)
        if (custom[i].on) custom_mix(&custom[i], acc);
    UNLOCK();
    if (a_mode == 0)                            /* monaural: both channels carry (L+R)/2 */
        for (int i = 0; i < BLK; i++) {
            float m = (acc[2 * i] + acc[2 * i + 1]) * 0.5f;
            acc[2 * i] = acc[2 * i + 1] = m;
        }
    const int muted = atomic_load(&a_muted);
    for (int i = 0; i < BLK * 2; i++) {
        float s = acc[i];
        out[i] = muted ? 0 : (s16)(s > 32767.0f ? 32767 : s < -32768.0f ? -32768 : (int)s);
    }
    if (a_wav) { fwrite(out, 2, BLK * 2, a_wav); a_wav_bytes += BLK * 4; }
}

/* deterministic clock (hostgfx_det_clock: PSO_PAD_RECORD / PSO_DET_CLOCK): the players advance on the GAME thread,
 * a fixed OUT_RATE / 59.94 samples per pad frame (det_audio_frame), so an ADX stream ends (ADXT_GetStat 5) and a
 * sound effect stops (sndFXCheck -1) on the same pad frame in a recording and in its headless replay. The device
 * thread only plays the blocks made there (single producer / single consumer ring; silence when it runs dry,
 * the oldest blocks dropped when the game runs ahead, e.g. Tab fast-forward). */
#define DET_RING 32
static s16 det_ring[DET_RING][BLK * 2];
static volatile s32 det_head, det_tail;        /* written by the game thread / the device thread */
static double owed;
static void det_audio_frame(void) {
    owed += (double)OUT_RATE / 59.94;
    while (owed >= BLK) {
        owed -= BLK;
        if (det_head - HT_LOAD_ACQ(&det_tail) >= DET_RING) HT_STORE_REL(&det_tail, det_head - DET_RING + 1);   /* full: drop the oldest */
        render(det_ring[det_head % DET_RING],0);
        HT_STORE_REL(&det_head, det_head + 1);   /* after the block: the device thread reads it */
    }
}
static void det_audio_pop(s16* out) {
    const s32 tail = HT_LOAD_ACQ(&det_tail);
    if (tail < HT_LOAD_ACQ(&det_head)) { memcpy(out, det_ring[tail % DET_RING], sizeof det_ring[0]); HT_STORE_REL(&det_tail, tail + 1); }
    else memset(out, 0, sizeof det_ring[0]);
}

static void fill(s16* out) {
    if (hostgfx_det_clock()) det_audio_pop(out);
    else render(out,1);
    hostgfx_voice_played(out, BLK);   /* voice chat echo cancellation: what the speakers are about to play */
}
#ifndef _WIN32
static int mix_thread(void* arg) {
    s16 tmp[BLK * 2];
    (void)arg;
    while (!HT_LOAD_ACQ(&a_quit)) {
        if (!a_sink) {                          /* no device: keep the players running in real time */
            if (!hostgfx_det_clock()) render(tmp,1);
            ht_sleep_ms(10);
        } else if (hostgfx_audio_queued() < NBUF * BLK) {
            fill(tmp);
            hostgfx_audio_push(tmp, BLK);
        } else ht_sleep_ms(2);
    }
    return 0;
}
#else
static DWORD WINAPI mix_thread(LPVOID arg) {
    (void)arg;
    if (!a_wo) {                                /* no device: keep the players running in real time */
        s16 tmp[BLK * 2];
        while (!a_quit) { if (!hostgfx_det_clock()) render(tmp,1); Sleep(10); }
        return 0;
    }
    for (int i = 0; i < NBUF; i++) {
        a_hdr[i].lpData = (LPSTR)a_buf[i];
        a_hdr[i].dwBufferLength = sizeof a_buf[i];
        waveOutPrepareHeader(a_wo, &a_hdr[i], sizeof(WAVEHDR));
        fill(a_buf[i]);
        waveOutWrite(a_wo, &a_hdr[i], sizeof(WAVEHDR));
    }
    while (!a_quit) {
        WaitForSingleObject(a_ev, 20);
        for (int i = 0; i < NBUF && !a_quit; i++)
            if (a_hdr[i].dwFlags & WHDR_DONE) {
                fill(a_buf[i]);
                waveOutWrite(a_wo, &a_hdr[i], sizeof(WAVEHDR));
            }
    }
    return 0;
}
#endif

static void wav_header(FILE* f, u32 bytes) {
    u8 h[44] = { 'R','I','F','F', 0,0,0,0, 'W','A','V','E', 'f','m','t',' ', 16,0,0,0, 1,0, 2,0,
                 0,0,0,0, 0,0,0,0, 4,0, 16,0, 'd','a','t','a', 0,0,0,0 };
    u32 riff = bytes + 36, rate = OUT_RATE, br = OUT_RATE * 4;
    memcpy(h + 4, &riff, 4); memcpy(h + 24, &rate, 4); memcpy(h + 28, &br, 4); memcpy(h + 40, &bytes, 4);
    fseek(f, 0, SEEK_SET);
    fwrite(h, 1, 44, f);
}

extern int launcher_sound_mode(void);                 /* launcher_boot.c: [audio] sound_mode, -1 = unset */

void host_sound_init_sram(CPUState* ctx) {
    static int done;
    u8* fl = gptr(ctx, 0x804F7233u, 1);                /* SRAM image 0x804F7220: byte 0x13 bit 2 = stereo */
    const u8* chk = gptr(ctx, 0x804F7222u, 2);         /* inverse checksum: zero until OSSetSoundMode writes it */
    if (done || !fl || !chk) return;
    done = 1;
    const int saved = launcher_sound_mode();
    if (saved >= 0) *fl = saved ? (u8)(*fl | 4) : (u8)(*fl & ~4);
    else if (chk[0] == 0 && chk[1] == 0 && (*fl & 4) == 0) *fl |= 4;
    printf("  [sound] SRAM sound flag at first read: %s (ini %d)\n", (*fl & 4) ? "stereo" : "mono", saved);
    fflush(stdout);
}

static void audio_start(CPUState* ctx) {
    atomic_store(&a_skip_logo, hostgfx_skip_intro());
    if (a_started) return;
    a_started = 1;
    a_log = getenv("PSO_AUDIO_LOG") && atoi(getenv("PSO_AUDIO_LOG"));
    a_spanlog = getenv("PSO_AUDIO_SPANLOG") && atoi(getenv("PSO_AUDIO_SPANLOG"));
    if (getenv("PSO_AUDIO_VOL")) a_master = (float)atoi(getenv("PSO_AUDIO_VOL")) / 100.0f;
    const char* d = getenv("PSO_HOST_DISC");
    a_disc = d && d[0];
    if (!a_disc) printf("  [audio] no disc image (PSO_HOST_DISC): music and effects cannot load\n");
    for (int i = 0; i < 4; i++) { adx[i].gain = 1.0f; adx[i].mvol = 1.0f; adx[i].pan = 0.5f; }
    snd_load(ctx);
    const char* w = getenv("PSO_AUDIO_WAV");
    if (w && w[0] && (a_wav = fopen(w, "wb")) != NULL) wav_header(a_wav, 0);
#ifdef _WIN32
    InitializeCriticalSection(&a_cs);
    WAVEFORMATEX wf;
    memset(&wf, 0, sizeof wf);
    wf.wFormatTag = WAVE_FORMAT_PCM; wf.nChannels = 2; wf.nSamplesPerSec = OUT_RATE;
    wf.wBitsPerSample = 16; wf.nBlockAlign = 4; wf.nAvgBytesPerSec = OUT_RATE * 4;
    a_ev = CreateEvent(NULL, FALSE, FALSE, NULL);
    if (hostgfx_det_clock() && (!hostgfx_enabled() || hostgfx_tape_replaying())) {   /* a replay: mixed, not heard */
        a_wo = NULL;
    } else if (waveOutOpen(&a_wo, WAVE_MAPPER, &wf, (DWORD_PTR)a_ev, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
        a_wo = NULL;
        printf("  [audio] no output device: playing silently\n");
    }
    a_thread = CreateThread(NULL, 0, mix_thread, NULL, 0, NULL);
#else
    InitializeCriticalSection(&a_cs);
    if (hostgfx_det_clock() && (!hostgfx_enabled() || hostgfx_tape_replaying())) a_sink = 0;   /* a replay: mixed, not heard */
    else if (!(a_sink = hostgfx_audio_open(OUT_RATE))) printf("  [audio] no output device: playing silently\n");
    a_thread_on = ht_thread_start(&a_thread, mix_thread, NULL, 256 * 1024);
#endif
    printf("  [audio] host audio on (48 kHz stereo%s)\n", a_wav ? ", WAV capture" : "");
    fflush(stdout);
}

void host_audio_shutdown(void) {
    if (!a_started) return;
    if (a_spanlog)
        printf("  [span] summary: stream mix calls %u (nonzero span %u); fx starts %u, with para %u\n",
               sp_stream_calls, sp_stream_nz, sp_fx_calls, sp_fx_para);
#ifdef _WIN32
    a_quit = 1;
    if (a_thread) { SetEvent(a_ev); WaitForSingleObject(a_thread, 500); }
    if (a_wo) { waveOutReset(a_wo); waveOutClose(a_wo); a_wo = NULL; }
#else
    HT_STORE_REL(&a_quit, 1);
    if (a_thread_on) { ht_thread_join(&a_thread); a_thread_on = 0; }
    if (a_sink) { hostgfx_audio_close(); a_sink = 0; }
#endif
    if (a_wav) { wav_header(a_wav, a_wav_bytes); fclose(a_wav); a_wav = NULL; }
}

int host_audio_on(void) {
    static int v = -1;
    if (v < 0) {
        const char* e = getenv("PSO_AUDIO");
        const char* nd = getenv("PSO_NO_DRAW");   /* a no-draw replay mixes as a drawn one does */
        v = (e && e[0]) ? (atoi(e) != 0) : (hostgfx_enabled() || (nd && nd[0] == '1'));
    }
    return v;
}

/* ------------------------------------------------------------------ the game's calls */
static const char* gstr(CPUState* ctx, u32 addr) {
    static char buf[128];
    size_t i = 0;
    for (; i < sizeof buf - 1; i++) {
        const u8* p = gptr(ctx, addr + (u32)i, 1);
        if (!p || !*p) break;
        buf[i] = (char)*p;
    }
    buf[i] = 0;
    return buf;
}

static Adx* adx_from(u32 h) { return (h >= ADXT_TOKEN && h < ADXT_TOKEN + 3) ? &adx[h - ADXT_TOKEN] : NULL; }

static char seek_name[64];
static double seek_seconds;
void host_audio_seek_next(const char* name, double seconds) {
    snprintf(seek_name, sizeof seek_name, "%s", name);
    seek_seconds = seconds > 0 ? seconds : 0;
}
/* the pending seek applies to this start? (names compare without case; the game may pass a folder) */
static int seek_matches(const char* name) {
    if (!seek_name[0]) return 0;
    const char* base = name;
    for (const char* p = name; *p; p++) if (*p == '/' || *p == '\\') base = p + 1;
    const char* s = seek_name;
    for (; *base && *s; base++, s++)
        if (tolower((unsigned char)*base) != tolower((unsigned char)*s)) return 0;
    return !*base && !*s;
}

static void adx_start_file(CPUState* ctx, Adx* a, const char* name) {
    u32 off = 0, len = 0;
    bool found = a_disc && host_disc_lookup(ctx, name, &off, &len);
    LOCK();
    a->stat = 0;
    adx_free_src(a);
    if (found) {
        a->base = off; a->len = len;
        if (adx_open(a)) {
            a->stat = 3; a->paused = 0;
            if (seek_matches(name)) {   /* server extension music: join at the server's position */
                u64 at = (u64)(seek_seconds * (double)a->rate);
                if (a->loop && at >= a->le && a->le > a->ls) at = a->ls + (at - a->ls) % (a->le - a->ls);
                if (at >= a->total) at = a->total;   /* over: adx_block ends the stream at once */
                a->pos = (u32)at & ~31u;             /* whole ADX blocks (32 samples); the predictor settles in a few samples */
                seek_name[0] = 0;
            }
        }
    }
    snprintf(a->name, sizeof a->name, "%s", name);
    UNLOCK();
    printf("  [audio] ADXT %d: \"%s\" -> %s", (int)(a - adx), name, a->stat == 3 ? "playing" : found ? "NOT ADX" : "MISSING");
    if (a->stat == 3 && a->pos) printf(" from %.1f s", (double)a->pos / a->rate);
    if (a->stat == 3) printf(" (%d Hz, %d ch, %.1f s%s)", a->rate, a->ch, (double)a->total / a->rate, a->loop ? ", looped" : "");
    printf("\n");
}

static float db10_gain(s32 v) { return v <= -960 ? 0.0f : v >= 0 ? 1.0f : powf(10.0f, (float)v / 200.0f); }

/* PSO3_Jingle_PlayAcx: table of the four jingle names, and the return address of its ADXT_StartMemIdx call. */
#define JINGLE_NAMES 0x80458CC4u
#define JINGLE_START_RETURN 0x80130CC0u
/* ADXT_StartMemIdx(adxt, acx, index): ACX = u32 0, u32 count, {offset, size}[]. The player runs with the game's
 * audio init skipped, so the jingle's guest load buffer is never allocated and acx is null: read the named file
 * here instead (host_disc_lookup also finds mod overrides). */
static int jingle_start_noted;
void host_audio_note_jingle_start(void) { jingle_start_noted = 1; }

static void acx_start(CPUState* ctx, Adx* a, u32 ptr, u32 index) {
    const int from_jingle = ctx->lr == JINGLE_START_RETURN || jingle_start_noted;
    jingle_start_noted = 0;
    u32 size = 0, cnt = 0, off = 0, len = 0, disc = 0;
    const char* name = "";
    int disk_source = 0;
    const u8* src = NULL;
    if (ptr) {
        const u8* hd = gptr(ctx, ptr, 8);
        if (hd) {
            cnt = rb32(hd + 4);
            const u64 table = 8ull + 8ull * cnt;
            if (index < cnt && ptr >= GC_RAM_BASE &&
                (u64)(ptr - GC_RAM_BASE) + table <= ctx->ram_size) {
                const u8* e = hd + 8ull + 8ull * index;
                off = rb32(e); len = rb32(e + 4);
                if (off >= table && (u64)(ptr - GC_RAM_BASE) + off + len <= ctx->ram_size)
                    src = hd + off;
            }
        }
    } else if (from_jingle && ctx->gpr[30] < 4) {
        const u8* entry = gptr(ctx, JINGLE_NAMES + 4 * ctx->gpr[30], 4);
        u8 head[8], row[8];
        if (entry) name = gstr(ctx, rb32(entry));
        /* Named ACX files stream the selected entry just like scene music.
         * No whole-bank copy or console-sized jingle allocation is needed. */
        if (a_disc && host_disc_lookup(ctx, name, &disc, &size) && size >= 16 &&
            host_disc_read(disc, head, sizeof head)) {
            cnt = rb32(head + 4);
            const u64 table = 8ull + 8ull * cnt;
            if (index < cnt && table <= size &&
                host_disc_read((u64)disc + 8 + 8ull * index, row, sizeof row)) {
                off = rb32(row); len = rb32(row + 4);
                disk_source = len && off >= table && (u64)off + len <= size;
            }
        }
    }
    LOCK();
    a->stat = 0;
    adx_free_src(a);
    if (disk_source) {
        a->base = (u64)disc + off; a->len = len;
        if (adx_open(a)) { a->stat = 3; a->paused = 0; }
    } else if (src && len && (a->mem = (u8*)malloc(len)) != NULL) {
        memcpy(a->mem, src, len);
        a->mem_len = len;
        if (adx_open(a)) { a->stat = 3; a->paused = 0; }
    }
    UNLOCK();
    printf("  [audio] ADXT %d: ACX %s entry %u/%u (%u bytes) -> %s\n", (int)(a - adx), name, index, cnt, len,
           a->stat == 3 ? "playing" : "FAILED");
}

bool host_audio_call(CPUState* ctx, u32 address) {
    if (!host_audio_on()) return false;
    if (address < 0x803549CCu || address > 0x80379F5Cu) return false;
    audio_start(ctx);                           /* a resumed state can call in before the first pad frame: the lock must exist */
    u32 r3 = ctx->gpr[3], r4 = ctx->gpr[4], r5 = ctx->gpr[5], r6 = ctx->gpr[6], r7 = ctx->gpr[7];
    Adx* a;
    Voice* v;
    switch (address) {
    /* ---- CRI ADXT ---- */
    case 0x80378774u:                           /* ADXT_StartFname(adxt, name) */
        audio_start(ctx);
        if ((a = adx_from(r3)) != NULL) adx_start_file(ctx, a, gstr(ctx, r4));
        break;
    case 0x803786A0u: {                         /* ADXT_StartMemIdx(adxt, acx, index): ACX = u32 0, u32 count, {off, size}[] */
        audio_start(ctx);
        if ((a = adx_from(r3)) == NULL) break;
        acx_start(ctx, a, r4, r5);
        break;
    }
    case 0x80377AE4u:                           /* ADXT_Stop(adxt) */
        if ((a = adx_from(r3)) != NULL) {
            LOCK(); a->stat = 0; UNLOCK();
            if (a_log) printf("  [audio] ADXT %d stop\n", (int)(a - adx));
        }
        break;
    case 0x80377120u:                           /* ADXT_Pause(adxt, sw) */
        if ((a = adx_from(r3)) != NULL) { LOCK(); a->paused = r4 != 0; UNLOCK(); }
        break;
    case 0x80377AA4u:                           /* ADXT_GetStat(adxt) */
        a = adx_from(r3);
        ctx->gpr[3] = a ? (u32)a->stat : 0;
        break;
    case 0x803773A0u:                           /* ADXT_SetOutVol(adxt, 0.1 dB) */
        if ((a = adx_from(r3)) != NULL) {
            a->gain = db10_gain((s32)r4);
            if (a_log > 1) printf("  [audio] ADXT %d vol %d\n", (int)(a - adx), (s32)r4);
        }
        break;
    case 0x8037753Cu:                           /* ADXT_GetNumSmpl(adxt) */
        a = adx_from(r3);
        ctx->gpr[3] = a ? a->total : 0;
        break;
    case 0x80373550u:                           /* ADXT_GetNumFiles(adxt): seamless queue, unused */
        ctx->gpr[3] = 0;
        break;
    case 0x80373590u:                           /* ADXT_EntryAfs: the segment sequencer (never enabled) */
        printf("  [audio] ADXT_EntryAfs(ptid %u, file %u): not implemented\n", r4, r5);
        break;
    case 0x80378034u:                           /* ADXT_Destroy */
    case 0x80373160u:                           /* ADXT_Finish (FLAGGED name) */
    case 0x80376D38u:                           /* CRI output mode (0 stereo, 1 mono); the mix follows sndOutputMode */
    case 0x80379ED8u:                           /* CRI per-frame server call, from PSO3_Frame_UpdateInputAndAudio */
    case 0x80379914u:                           /* CRI server call in the load-screen loops */
        break;
    case 0x80379F5Cu:                           /* ADXT -> its MusyX stream id (for the call below) */
        break;                                  /* r3 stays the handle */
    case 0x8035656Cu:                           /* sndStreamMixParameterEx(stream, vol, pan, span, fxvol) */
        if ((a = adx_from(r3)) != NULL) {
            float vv = (float)(r4 > 127 ? 127 : r4) / 127.0f;
            a->mvol = vv * vv;
            a->pan = (float)(r5 > 127 ? 64 : r5) / 127.0f;
            if (a_spanlog) {
                sp_stream_calls++;
                if ((r6 & 0xFF) != 0 && sp_stream_nz++ < 8) printf("  [span] stream %u span %u pan %u\n", r3, r6 & 0xFF, r5 & 0xFF);
            }
        }
        break;
    /* ---- MusyX ---- */
    case 0x80354ACCu: {                         /* sndFXStartParaInfo(fid, vol, pan, studio, para) -> voice id */
        audio_start(ctx);
        LOCK();
        u32 vid = fx_start(r3 & 0xFFFF, r4 & 0xFF, r5 & 0xFF);
        UNLOCK();
        if (a_spanlog) {
            sp_fx_calls++;
            if (r7 != 0) {                      /* para: an SND_PARAMETER_INFO list - log the first few */
                sp_fx_para++;
                const u8* pi = gptr(ctx, r7, 16);
                if (pi && sp_fx_para <= 12) printf("  [span] fx %u para@%08X: %08X %08X %08X %08X\n", r3 & 0xFFFF, r7,
                                                   rb32(pi), rb32(pi + 4), rb32(pi + 8), rb32(pi + 12));
            }
        }
        if (a_log) printf("  [audio] fx %u vol %u pan %u -> %s\n", r3 & 0xFFFF, r4 & 0xFF, r5 & 0xFF,
                          vid == 0xFFFFFFFFu ? "FAILED" : "ok");
        ctx->gpr[3] = vid;
        break;
    }
    case 0x80354BACu:                           /* sndFXCheck(vid) -> vid, or -1 when it ended */
        LOCK(); v = voice_find(r3); UNLOCK();
        ctx->gpr[3] = v ? r3 : 0xFFFFFFFFu;
        break;
    case 0x80354A8Cu:                           /* sndFXKeyOff(vid) */
        LOCK();
        if ((v = voice_find(r3)) != NULL) voice_keyoff(v);
        UNLOCK();
        ctx->gpr[3] = v ? 1 : 0;
        break;
    case 0x803549CCu:                           /* sndFXCtrl(vid, ctrl, value) */
        LOCK();
        if ((v = voice_find(r3)) != NULL) {
            if (a_spanlog && (r4 & 0xFF) == r4 && !sp_ctrl_seen[r4]++) printf("  [span] sndFXCtrl ctrl %u (value %u) first seen\n", r4, r5);
            if (r4 == 7) v->vol7 = (float)(r5 & 0x7F);
            else if (r4 == 10) v->pan = (float)(r5 & 0x7F);
        }
        UNLOCK();
        ctx->gpr[3] = v ? 1 : 0;
        break;
    case 0x80354A2Cu:                           /* sndFXCtrl14(vid, ctrl, value): 0x80 = pitch bend, centre 0x2000 */
        LOCK();
        if ((v = voice_find(r3)) != NULL && r4 == 0x80) {
            float x = ((float)(r5 & 0x3FFF) - 8192.0f) / 8192.0f;
            v->bend = x >= 0 ? x * v->pb_up : x * v->pb_down;
        }
        UNLOCK();
        ctx->gpr[3] = v ? 1 : 0;
        break;
    case 0x80354BECu: {                         /* sndVolume(vol, time, group) - named sndFXStart in the name list (wrong) */
        float x = (float)(r3 > 127 ? 127 : r3) / 127.0f;
        snd_master = x * x;
        break;
    }
    case 0x80354C4Cu:                           /* sndOutputMode(0 mono, 1 stereo, 2 surround) */
        if (r3 <= 2) {
            a_mode = (int)r3;
            launcher_save_sound_mode(r3 != 0);        /* surround is stereo plus the card's Dolby flag */
            printf("  [audio] output mode -> %s\n", r3 == 0 ? "monaural" : r3 == 1 ? "stereo" : "surround (plays as stereo)");
            fflush(stdout);
        }
        break;
    case 0x80354D38u:                           /* sndSetAuxProcessingCallbacks */
    case 0x80362234u:                           /* sndPushGroup (every group is loaded from the disc here) */
    case 0x80362560u:                           /* sndPopGroup */
    case 0x8036BEB4u:                           /* reverb/aux set-up, from PSO3_SE_SystemInit */
    case 0x8036D1BCu:
        break;
    default:
        return false;
    }
    ctx->pc = ctx->lr & ~3u;
    return true;
}

/* host_movie.c: the ADX sound track of a movie (copied), on its own stream */
void host_audio_movie_start(CPUState* ctx, const u8* data, u32 len) {
    if (!host_audio_on()) return;
    audio_start(ctx);
    Adx* a = &adx[3];
    LOCK();
    a->stat = 0;
    adx_free_src(a);
    if ((a->mem = (u8*)malloc(len)) != NULL) {
        memcpy(a->mem, data, len);
        a->mem_len = len;
        if (adx_open(a)) { a->stat = 3; a->paused = 0; }
    }
    UNLOCK();
    if (a->stat == 3) printf("  [audio] movie sound track: %d Hz, %d ch, %.1f s\n", a->rate, a->ch, (double)a->total / a->rate);
    else printf("  [audio] movie sound track: not ADX - silent\n");
}

void host_audio_movie_stop(void) {
    if (!a_started) return;
    LOCK();
    adx[3].stat = 0;
    adx_free_src(&adx[3]);
    UNLOCK();
}

void host_audio_frame(CPUState* ctx) {
    atomic_store(&a_skip_logo, hostgfx_skip_intro());
    /* The host skips PSO3_SE_SystemInit (0x8014BEE4), which gives each of the 40 SE voice slots (0x804AA56C, 0xA0 each) its
     * owner, the SE object 0x804A92E4. Without an owner PSO3_EnvSound_ComputeLevels reads the Sound Balance SE level
     * (owner +0x280, -100..0) from address 0x280, so the slider had no effect. Each frame: save states made before this
     * fix hold null owners too. */
    if (g32(ctx, 0x804AA56Cu) == 0)
        for (u32 i = 0; i < 40; i++) gw32(ctx, 0x804AA56Cu + i * 0xA0u, 0x804A92E4u);
    se_muted = (s32)g32(ctx, 0x804A92E4u + 0x280u) <= -100;
    u32 h0 = g32(ctx, ADXT_HANDLES);
    if (!host_audio_on()) {
        /* a save state written with host audio carries the tokens: the real CRI code must not see them */
        if (h0 == ADXT_TOKEN)
            for (u32 i = 0; i < 3; i++) gw32(ctx, ADXT_HANDLES + 4 * i, 0);
        return;
    }
    if (h0 == ADXT_TOKEN) {
        if (hostgfx_det_clock()) det_audio_frame();
        return;
    }
    /* first frame, or a save state from a run without host audio (PSO3_Audio_Init is skipped, so
     * the handles are 0): hand out the tokens, and restart the music the game believes is playing
     * (r13-0x50D4 playing flag, r13-0x50D0 active player, its file name at 0x804A9080 + 0x20 * n) */
    audio_start(ctx);
    for (u32 i = 0; i < 3; i++) gw32(ctx, ADXT_HANDLES + 4 * i, ADXT_TOKEN + i);
    u32 active = g32(ctx, R13 - 0x50D0u);
    if (g32(ctx, R13 - 0x50D4u) == 1 && active < 2) {
        const char* nm = gstr(ctx, 0x804A9080u + 0x20u * active);
        if (nm[0]) adx_start_file(ctx, &adx[active], nm);
    }
}

#include "clip.h"
#include "clip_io.h"
void host_audio_clip_clock(void) {
    if(a_started) LOCK();
    hostgfx_clip_clock();
    if(a_started) UNLOCK();
}
/* Voice pointers are serialized as group/sample indices and SOUND.BIN offsets. */
static int audio_clip_data(FILE* f,int reading) {
    int enabled=host_audio_on();
    if(!clip_section(f,reading,"UCL1",sizeof(Adx)+sizeof(Voice))) return 0;
    CLIP_IO(enabled);
    if(enabled!=host_audio_on()) return 0;
    if(!enabled) return 1;
    int mode=a_mode; CLIP_IO(mode); if(reading) a_mode=mode;
    CLIP_IO(owed); CLIP_IO(next_vid); CLIP_IO(snd_master); CLIP_IO(a_master);
    for(int i=0;i<4;i++) {
        Adx a=adx[i]; a.mem=NULL; CLIP_IO(a);
        if(a.mem_len>64*1024*1024) return 0;
        if(reading) { free(adx[i].mem); adx[i]=a; adx[i].mem=a.mem_len ? malloc(a.mem_len) : NULL; }
        if(a.mem_len && (!adx[i].mem || !clip_bytes(f,reading,adx[i].mem,a.mem_len))) return 0;
    }
    for(int i=0;i<MAX_VOICES;i++) {
        Voice v=voice[i]; int gi=-1,si=-1; u32 mo=~0u;
        if(!reading) {
            for(int j=0;j<ngrp;j++) if(v.g==&grp[j]) gi=j;
            if(gi>=0) for(int j=0;j<grp[gi].nsamp;j++) if(v.s==&grp[gi].samp[j]) si=j;
            if(v.mac && snd_bin && v.mac>=snd_bin && v.mac<snd_bin+snd_bin_size) mo=(u32)(v.mac-snd_bin);
        }
        v.g=NULL;v.s=NULL;v.mac=NULL;
        CLIP_IO(v); CLIP_IO(gi); CLIP_IO(si); CLIP_IO(mo);
        if(reading) {
            if(gi < -1 || gi>=ngrp || si < -1 || (si>=0 && (gi<0 || si>=grp[gi].nsamp)) ||
               (mo!=~0u && (mo>=snd_bin_size || v.mlen>snd_bin_size-mo))) return 0;
            v.g=gi<0 ? NULL : &grp[gi]; v.s=si<0 ? NULL : &grp[gi].samp[si];
            v.mac=mo==~0u ? NULL : snd_bin+mo;
            if(v.s) samp_decode(v.s);
            voice[i]=v;
        }
    }
    return 1;
}
int host_audio_clip_state(FILE* f,int reading,CPUState* ctx) {
    if(host_audio_on()) audio_start(ctx);
    if(a_started) LOCK();
    int ok=audio_clip_data(f,reading);
    if(a_started) UNLOCK();
    return ok;
}
