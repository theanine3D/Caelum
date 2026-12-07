#include "host.h"
#include "core/asset_memory.h"
#include "ui_palette_compat.h"

#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "game_symbols.h"
#include "host_card.h"
#include "host_gfx.h"
#include "host_audio.h"
#include "host_movie.h"
#include "host_shadow.h"
#include "launcher_boot.h"
#include "pso_mod_api.h"
#include "canonical_data.h"
#include "canonical_card.h"
#include "story_debug.h"
#include "../port/net/net_host.h"
#include "../port/ui/pc_prompts.h"
#include "../port/port.h"

static int hostgfx_on = -1;                 /* PSO_GFX live renderer (host_gfx.c), checked once */

/* ---------------------------------------------------------------- addresses --
 * Vendor-band entry points we currently satisfy in C. These are the Ghidra
 * names from ghidra_scripts/ApplyPsoNames.txt:
 *   OSReport         0x80319D1C
 *   OSGetTime        0x8031E718
 *   OSGetTick        0x8031E730
 *   VIGetRetraceCount 0x80325824
 * Everything else (including OSInit 0x803176BC) runs its recompiled body. */
#define ADDR_OSREPORT      0x80319D1Cu
#define ADDR_OSGETTIME     0x8031E718u
#define ADDR_OSGETTICK     0x8031E730u
#define ADDR_VIGETRETRACE  0x80325824u
#define ADDR_VICONFIGURE   0x80324DE4u
#define ADDR_VIWAITRETRACE 0x8032491Cu
#define ADDR_GXGETYSCALE   0x80335064u
#define ADDR_GXDRAWDONE    0x8033445Cu
#define ADDR_MTXINVERSE    0x8031EDF4u
#define ADDR_PADREAD       0x803266B8u
#define ADDR_ADXMINIT      0x80379950u
#define ADDR_AIINIT        0x80327908u
#define ADDR_PSO3_AUDIO_INIT 0x801315B0u
#define ADDR_DVDGETDRIVESTATUS 0x803231A8u
#define ADDR_DVDCHECKDISK  0x80323608u
#define ADDR_SE_INIT_AND_WAIT 0x80131F90u
#define ADDR_ARQPOSTREQUEST 0x80329AF4u
#define ADDR_CARDPROBEEX   0x8032E7BCu
#define ADDR_CARDPROBE     0x8032E784u

static unsigned mmio_writes_logged = 0;
static unsigned mmio_reads_logged = 0;
static unsigned long long mmio_writes_total = 0;
static unsigned long long mmio_reads_total = 0;
static unsigned vi_retrace = 0;
static unsigned long long frame = 0;      /* PADRead calls (pad-script clock) */

/* Minimal DSP/ARAM bus model. __OSInitAudioSystem (0x80318D80) performs the
 * SDK's ARAM-DMA / DSP-reset handshake against the DSP CSR (0xCC00500A) and the
 * ARAM DMA status (0xCC005004) and cannot be host-patched (its caller OSInit is
 * in the same 0x4000-byte chunk, so the recompiler inlines the call as a goto -
 * the host-call hook only sees cross-chunk calls). We therefore satisfy the
 * handshake at the register level: the DSP CSR always reads "ready, no mail"
 * (0x20) and an ARAM DMA request (write to 0xCC005028) completes instantly. */
static int dsp_aram_done = 0;

/* MMIO regions, for the per-region access census at exit. */
enum { R_GX, R_VI, R_PI, R_MI, R_DSP, R_DI, R_SI, R_EXI, R_CP, R_OTHER, R_N };
static const char* const region_names[R_N] = {
    "GX-FIFO", "VI", "PI", "MI", "DSP", "DI/DVD", "SI", "EXI", "CP/PE/BP", "MMIO?"
};
static unsigned long long region_reads[R_N];
static unsigned long long region_writes[R_N];

static int region_index(u32 ea) {
    /* the whole 0xCC008xxx page is the write-gather pipe (Dolphin: (addr & ~0xFFF) == 0x0C008000):
     * a psq_st pair writes ps0 to 0xCC008000 and ps1 to 0xCC008004 */
    if ((ea & ~0xFFFu) == 0xCC008000u) return R_GX;
    if (ea >= 0xCC002000u && ea < 0xCC003000u) return R_VI;
    if (ea >= 0xCC003000u && ea < 0xCC004000u) return R_PI;
    if (ea >= 0xCC004000u && ea < 0xCC005000u) return R_MI;
    if (ea >= 0xCC005000u && ea < 0xCC006000u) return R_DSP;
    if (ea >= 0xCC006000u && ea < 0xCC006800u) return R_DI;
    if (ea >= 0xCC006800u && ea < 0xCC006C00u) return R_SI;
    if (ea >= 0xCC006C00u && ea < 0xCC007000u) return R_EXI;
    if (ea >= 0xCC000000u && ea < 0xCC008000u) return R_CP;
    return R_OTHER;
}

static const char* region_name(u32 ea) { return region_names[region_index(ea)]; }

/* census of unmapped (non-hardware) accesses by top byte, and the first PCs */
static unsigned long long other_by_top[256];
static u32 other_first_ea[256], other_first_pc[256];
static void note_other(CPUState* ctx, u32 ea) {
    u32 top = ea >> 24;
    if (!other_by_top[top]) { other_first_ea[top] = ea; other_first_pc[top] = ctx->pc; }
    other_by_top[top]++;
}

/* Gekko locked L1 cache used as a 16 KB scratchpad at 0xE0000000 (the SDK's
 * LCEnable + dcbz_l). DolRecomp's RAM model maps only MEM1 (0x80/0xC0), so every
 * access here used to be dropped (reads 0) - 53M accesses by the time scene 5
 * (character model skinning) runs. Back it with host memory, big-endian. The
 * locked-cache DMA (DMA_U/DMA_L, SPR 922/923) is not used by the game: its only
 * mtspr site (0x8033F8EC) is a context save/restore. */
#define LC_BASE 0xE0000000u
#define LC_SIZE 0x4000u
static u8 locked_cache[LC_SIZE];
#define ARAM_SIZE (16u << 20)
static u8* host_aram;                       /* ARAM backing store (ARQPostRequest) */
static int snapshot_request;                /* set by a pad-file SNAP event */
static char snapshot_tag[24];               /* its optional tag ("" = none) */
static unsigned long long lc_accesses;

/* the scratchpad for the inline access path (cpu.h lc_mem; those accesses are not counted in lc_accesses) */
u8* host_locked_cache(void) { return locked_cache; }

static bool lc_hit(u32 ea, u8 size) { return ea >= LC_BASE && ea - LC_BASE + size <= LC_SIZE; }

static u64 lc_read(u32 ea, u8 size) {
    const u8* p = locked_cache + (ea - LC_BASE);
    u64 v = 0;
    for (u8 i = 0; i < size; i++) v = (v << 8) | p[i];
    lc_accesses++;
    return v;
}

static void lc_write(u32 ea, u64 value, u8 size) {
    u8* p = locked_cache + (ea - LC_BASE);
    for (int i = size - 1; i >= 0; i--) { p[i] = (u8)value; value >>= 8; }
    lc_accesses++;
}

/* PSO_GXDUMP=<prefix> (rendering bring-up): capture the raw GX FIFO stream the
 * game writes to the write-gather pipe (0xCC008000) for the pad frames PSO_GXDUMP_FRAMES =
 * "<from>:<count>" (counted from this process's first PADRead, default 600:3):
 *   <prefix>.fifo  the bytes, big-endian as the GPU sees them
 *   <prefix>.idx   "frame <n> offset <fifo offset>" at each frame start
 *   <prefix>.ram   guest RAM (base 0x80000000, BE) after the last frame - display lists
 *                  (CALL_DL), vertex arrays (CP 0xA0..) and textures (BP 0x94..) point there
 * Decoded offline by tools/gxfifo.py; the input to the Aurora translation layer. */
static FILE *gxd_fifo, *gxd_idx;
static int gxd_state = -1;                  /* -1 unread, 0 off, 1 capturing/waiting, 2 done */
static unsigned long long gxd_seen, gxd_from = 600, gxd_to = 603, gxd_bytes;
static char gxd_prefix[512];

static void gxdump_init(void) {
    const char* p = getenv("PSO_GXDUMP");
    gxd_state = 0;
    if (!p || !p[0]) return;
    const char* r = getenv("PSO_GXDUMP_FRAMES");
    if (r && r[0]) {
        unsigned long long a = 0, n = 1;
        if (sscanf(r, "%llu:%llu", &a, &n) >= 1) { gxd_from = a; gxd_to = a + (n ? n : 1); }
    }
    snprintf(gxd_prefix, sizeof gxd_prefix, "%s", p);
    char path[600];
    snprintf(path, sizeof path, "%s.fifo", gxd_prefix);
    gxd_fifo = fopen(path, "wb");
    snprintf(path, sizeof path, "%s.idx", gxd_prefix);
    gxd_idx = fopen(path, "w");
    if (!gxd_fifo || !gxd_idx) { printf("pso_recomp: PSO_GXDUMP: cannot open %s.*\n", gxd_prefix); return; }
    gxd_state = 1;
    printf("pso_recomp: PSO_GXDUMP: frames %llu..%llu -> %s.fifo/.idx/.ram\n", gxd_from, gxd_to - 1, gxd_prefix);
}

static void gxdump_write_slow(u64 value, u8 size);
/* every GPU FIFO write passes here: decided inline while no dump runs (2026-11-26: the call itself was ~3% of the
 * game thread in the city's inner view) */
static inline void gxdump_write(u64 value, u8 size) {
    if (__builtin_expect(gxd_state == 0 || gxd_state == 2, 1)) return;
    gxdump_write_slow(value, size);
}
static void gxdump_write_slow(u64 value, u8 size) {
    if (gxd_state < 0) gxdump_init();
    if (gxd_state != 1 || gxd_seen < gxd_from || gxd_seen >= gxd_to) return;
    u8 b[8];
    for (int i = size - 1; i >= 0; i--) { b[i] = (u8)value; value >>= 8; }
    fwrite(b, 1, size, gxd_fifo);
    gxd_bytes += size;
}

/* called once per pad frame (PADRead) */
static void gxdump_frame(CPUState* ctx) {
    if (gxd_state < 0) gxdump_init();
    if (gxd_state != 1) return;
    gxd_seen++;
    if (gxd_seen >= gxd_from && gxd_seen < gxd_to)
        fprintf(gxd_idx, "frame %llu offset %llu\n", gxd_seen, gxd_bytes);
    if (gxd_seen == gxd_to) {
        char path[600];
        snprintf(path, sizeof path, "%s.ram", gxd_prefix);
        FILE* f = fopen(path, "wb");
        if (f) { fwrite(ctx->ram, 1, asset_memory_copy_size(ctx->ram, ctx->ram_size), f); fclose(f); }
        fprintf(gxd_idx, "end offset %llu\n", gxd_bytes);
        fclose(gxd_fifo); fclose(gxd_idx);
        gxd_state = 2;
        printf("pso_recomp: PSO_GXDUMP: %llu FIFO bytes, RAM written (%s.*)\n", gxd_bytes, gxd_prefix);
    }
}

u64 recomp_external_read(CPUState* ctx, u32 ea, u8 size) {
    if (lc_hit(ea, size))
        return lc_read(ea, size);
    mmio_reads_total++;
    region_reads[region_index(ea)]++;
    if (region_index(ea) == R_OTHER) note_other(ctx, ea);
    if (mmio_reads_logged < 60) {
        /* ctx->pc is the last dispatched address (the current top-level
         * function), so the MMIO log says which named code touches hardware. */
        printf("  [mmio r] %-7s 0x%08X  <- %s\n", region_name(ea), ea,
               pso_sym_describe(ctx->pc));
        mmio_reads_logged++;
    }
    if (ea == 0xCC00500Au)
        return 0x20u;                       /* DSP CSR: ready, no pending mail */
    if (ea == 0xCC005016u)
        return 1u;                          /* ARAM mode/info: bit0 = ARAM ready
                                             * (the AR-init probe spins until set) */
    if (ea == 0xCC005004u)
        return dsp_aram_done ? 0x8000u : 0u; /* ARAM DMA busy bit */
    /* TODO(VI/GX): the boot currently panics in the SDK VI driver (vi.c:1884)
     * once it reaches GX/VI init, because the VI and GX register blocks are not
     * modelled. This is where Aurora's aurora::vi / aurora::gx take over. */
    return 0;
}

/* PSO_GX_WRITERS=1: count the GX FIFO writes per writing function (the nearest symbol at or below
 * ctx->pc - the instruction for recompiled code, the port's own address for a port) and print the
 * busiest at the end of the run. A guide to the next rendering targets. */
static struct { u32 base; unsigned long long n; } gx_writers[4096];
static int gx_writers_on(void) {
    static int v = -1;
    if (v < 0) { const char* e = getenv("PSO_GX_WRITERS"); v = e && atoi(e); }
    return v;
}
static void gx_writers_note(u32 pc) {
    unsigned int base = 0;
    pso_sym_nearest(pc, &base);
    for (u32 h = (base * 2654435761u) >> 20, k = 0; k < 4096; k++, h = (h + 1) & 4095) {
        if (gx_writers[h].base == base && gx_writers[h].n) { gx_writers[h].n++; return; }
        if (!gx_writers[h].n) { gx_writers[h].base = base; gx_writers[h].n = 1; return; }
    }
}
static void gx_writers_report(void) {
    if (!gx_writers_on()) return;
    for (int shown = 0; shown < 60; shown++) {
        int best = -1;
        for (int i = 0; i < 4096; i++)
            if (gx_writers[i].n && (best < 0 || gx_writers[i].n > gx_writers[best].n)) best = i;
        if (best < 0) break;
        printf("pso_recomp: GX writer: %08X %-48s %llu\n", gx_writers[best].base,
               pso_sym_describe(gx_writers[best].base), gx_writers[best].n);
        gx_writers[best].n = 0;
    }
}

void recomp_external_write(CPUState* ctx, u32 ea, u64 value, u8 size) {
    /* fast path for the GPU's write-gather pipe (vertex data: thousands of writes per frame) - the same work as
     * below without the other regions' checks, once the first writes have been logged */
    static int gx_slow = -1;   /* PSO_GX_SLOWPATH=1: the general path for every write (A/B check) */
    if (gx_slow < 0) gx_slow = getenv("PSO_GX_SLOWPATH") != NULL;
    if (!gx_slow && (ea & ~0xFFFu) == 0xCC008000u && mmio_writes_logged >= 80 && !gx_writers_on()) {
        mmio_writes_total++;
        region_writes[R_GX]++;
        gxdump_write(value, size);
        hostgfx_write(ctx->ram, (unsigned)ctx->ram_size, value, size);
        return;
    }
    if (region_index(ea) == R_GX && gx_writers_on()) gx_writers_note(ctx->pc);
    if (lc_hit(ea, size)) {
        lc_write(ea, value, size);
        return;
    }
    mmio_writes_total++;
    region_writes[region_index(ea)]++;
    if (region_index(ea) == R_GX) {
        gxdump_write(value, size);
        /* always: host_gfx.c tracks the GPU state for save states, and renders if PSO_GFX is set */
        hostgfx_write(ctx->ram, (unsigned)ctx->ram_size, value, size);
    }
    if (region_index(ea) == R_OTHER) note_other(ctx, ea);
    if (mmio_writes_logged < 80) {
        printf("  [mmio w] %-7s 0x%08X = 0x%08X  <- %s\n", region_name(ea), ea,
               (u32)value, pso_sym_describe(ctx->pc));
        mmio_writes_logged++;
    }
    if (ea == 0xCC005028u)
        dsp_aram_done = 1;                  /* ARAM DMA length write -> complete instantly */
}

static u32 gc_read_u32(CPUState* ctx, u32 addr) {
    if (addr < GC_RAM_BASE || (u64)(addr - GC_RAM_BASE) + 4u > ctx->ram_size)
        return 0;
    const u8* p = ctx->ram + (addr - GC_RAM_BASE);
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
}

static void gc_write_u32(CPUState* ctx, u32 addr, u32 v) {
    if (addr < GC_RAM_BASE || (u64)(addr - GC_RAM_BASE) + 4u > ctx->ram_size)
        return;
    u8* p = ctx->ram + (addr - GC_RAM_BASE);
    p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v;
}

/* opt-in bring-up aid: PSO_PAD_SCRIPT=1 injects a Start/A button script */
static int pad_script_enabled(void) {
    static int v = -1;
    if (v < 0) {
        const char* e = getenv("PSO_PAD_SCRIPT");
        v = (e && e[0] && e[0] != '0') ? 1 : 0;
    }
    return v;
}

static int pad_script_mode(void) {
    const char* e = getenv("PSO_PAD_SCRIPT");
    return e ? atoi(e) : 0;
}

/* PSO_PAD_FILE=<file>: scene-relative pad events that take over from the
 * PSO_PAD_SCRIPT output once their scene is entered. One event per line:
 *   <scene> <frame offset> <PADStatus button mask, hex> [hold frames, default 6]
 *   [main stick x y, signed decimal -128..127, held for the same frames]
 * The offset counts pad frames from the first frame the scene global
 * (0x80496520) holds <scene>. '#' starts a comment. Once the first listed
 * scene is reached the file owns the pad (idle frames report no buttons and a
 * centred stick). */
/* Go-to events:  <scene> <frame offset> G <x> <z> <max frames>
 * steer the local player to world (x, z): each frame the host reads the player
 * position (player table 0x804A2D78, pos at +0x38/+0x40) and the camera yaw
 * (camera object r13-0x5DB8 = [0x8057C168], s32 Ninja angle at +0x94) and sets
 * the main stick so that PSO3_Pad_Update's angle = yaw + atan2(x, -y) points at
 * the target (the player moves by (sin a, cos a) in (x, z)). The event ends when
 * the player is within 8 units or after max frames.
 * Chained go-to:  <scene> + G <x> <z> <max frames>  starts on the frame the
 * previous event (in file order) finishes, so a waypoint list runs back to back
 * (tools/collision.py --path prints such waypoints).
 * A go-to whose player is completely frozen (movement disabled by a conversation)
 * taps A every 30 frames while a quest message waits (TQuestThread state 4), and time held by a message does not count toward its max frames (up to 300 taps).
 * Chained buttons:  <scene> + <buttons hex> [hold] [stickX stickY [cstickX cstickY]]  likewise
 * start when the previous event finishes (buttons 0 = a pure delay), so a talk
 * (go-to an NPC, A, then A taps through the messages) needs no frame arithmetic.
 * Wait:  <scene> + W <addr hex> <value hex> <max frames> [buttons hex] [mask hex]  finishes when
 * the u32 at addr equals value (under the optional mask; or after max frames, logged as TIMED OUT), tapping
 * the optional buttons every 60 frames meanwhile - e.g. drive a menu by its state.
 * Auto-battle:  <scene> + AB <card client addr hex> <max frames>  plays a card battle
 * from the local client's phase word until the game end (phase 10) - see below; until a
 * card client (TCardPlayerSub vtable 0x8046DC18 at +0x2C) exists there it only taps A;
 * address 0 finds the seat-0 client by a heap scan. */
#define PADFILE_MAX 8192   /* was 512 - a 150-round battle script was cut off silently */
#define PADFILE_UNSET 0xFFFFFFFFu
static struct {
    u32 scene, off, btn, hold; int sx, sy, csx, csy;   /* csx/csy: C-stick (optional, after the main stick) */
    int go; float gx, gz;                    /* go-to target */
    float cx, cz; int stuck, detour_left;    /* go-to progress / detour state */
    int frozen_taps;                         /* A taps issued while movement was disabled */
    int wait; u32 waddr, wval, wmask;        /* wait-for-value event (W); wmask 0 = all bits */
    int wsym;                                /* W: 1 = PREP (dispatch-menu state), 2 = PCUR (its cursor),
                                                3 = @vtable+off (a heap object's word) */
    u32 wvt, woff, woff2;                    /* W @vtable+off[/off2] (off2: follow the pointer at +off) */
    int until;                               /* 1 = UNTIL @vtable+off value, 2 = ENDUNTIL */
    int snap; char snap_tag[24];             /* request a save state (SNAP [tag]) */
    int ab; u32 ab_last, ab_found, ab_server; long long ab_since; /* auto-battle (AB): client addr in waddr (0 = find) */
    int ab_mvx, ab_mvy, ab_lastdir, ab_known, ab_map[4][2];     /* AB: MOVE start pos, last stick dir, learned stick->board steps */
    int ab_ai;                                                  /* ABAI: hand our seat to the game's COM AI */
    long long ab_tl_f0;                                         /* AB: pad frame the battle clock was tied to */
    unsigned ab_giveup;                                         /* ABAI: frames to wait for a client (0 = max) */
    u32 ab_stale;                                               /* AB: a finished battle's client to skip */
    int ab_manual;                                              /* ABAI stall: 1 seat off, 2 re-handed */
    int chain, done;                         /* chained start / finished */
} padfile_ev[PADFILE_MAX];
static int padfile_n = -1;
static int padfile_until = -1;              /* the armed UNTIL event, -1 = none */
static u32 abai_seats;                      /* ABAI: seats handed to the COM AI (bit per seat) */
static unsigned abai_fixes;                 /* PSO3_BattleHud_Update pre-hook: byte +7 re-set count */
static long long padfile_enter[64];         /* pad frame a scene was first seen */
/* after PSO_RESUME: every scene entered before the snapshot counts as entered at
 * the resume frame, so a new pad file's offsets are relative to the resume point */
static int resume_active;
static long long resume_frame;
static unsigned char resume_entered[64];
static int padfile_csx, padfile_csy;        /* C-stick for the current frame */
static int padfile_sx, padfile_sy;          /* main stick for the current frame */

/* "@<vtable>+<off>" or "@<vtable>+<off>/<off2>" (hex) -> 1; off2 = 0xFFFFFFFF when absent */
static int vt_token(const char* t, u32* vt, u32* off, u32* off2) {
    *off2 = 0xFFFFFFFFu;
    if (t[0] != '@') return 0;
    int n = sscanf(t + 1, "%x+%x/%x", vt, off, off2);
    if (n < 3) *off2 = 0xFFFFFFFFu;
    return n >= 2;
}

static void padfile_load(void) {
    padfile_n = 0;
    for (int i = 0; i < 64; i++)
        padfile_enter[i] = (resume_active && resume_entered[i]) ? resume_frame : -1;
    const char* path = getenv("PSO_PAD_FILE");
    if (!path || !path[0]) return;
    FILE* f = fopen(path, "r");
    if (!f) { fprintf(stderr, "pso_recomp: PSO_PAD_FILE %s not readable\n", path); return; }
    char line[256];
    while (padfile_n < PADFILE_MAX && fgets(line, sizeof line, f)) {
        char* h = strchr(line, '#');
        if (h) *h = 0;
        unsigned s, o, b, d = 6;
        int sx = 0, sy = 0;
        float gx, gz;
        int chained = sscanf(line, "%u + G %f %f %u", &s, &gx, &gz, &d) == 4;
        if (chained) o = PADFILE_UNSET;
        if ((chained || sscanf(line, "%u %u G %f %f %u", &s, &o, &gx, &gz, &d) == 5) && s < 64) {
            memset(&padfile_ev[padfile_n], 0, sizeof(padfile_ev[0]));
            padfile_ev[padfile_n].chain = chained;
            padfile_ev[padfile_n].scene = s; padfile_ev[padfile_n].off = o;
            padfile_ev[padfile_n].hold = d; padfile_ev[padfile_n].go = 1;
            padfile_ev[padfile_n].gx = gx; padfile_ev[padfile_n].gz = gz;
            padfile_n++;
            continue;
        }
        u32 wa, wv;
        b = 0;
        char kw[8] = {0}, tag[24] = {0};
        u32 uvt = 0, uoff = 0, uoff2 = 0xFFFFFFFFu, uval = 0;
        char ukw[12] = {0}, utok[32] = {0};
        int isu = sscanf(line, "%u + UNTIL %31s %x", &s, utok, &uval) == 3 && vt_token(utok, &uvt, &uoff, &uoff2);
        int ise = !isu && sscanf(line, "%u + %11s", &s, ukw) == 2 && strcmp(ukw, "ENDUNTIL") == 0;
        if ((isu || ise) && s < 64) {
            memset(&padfile_ev[padfile_n], 0, sizeof(padfile_ev[0]));
            padfile_ev[padfile_n].chain = 1;
            padfile_ev[padfile_n].scene = s; padfile_ev[padfile_n].off = PADFILE_UNSET;
            padfile_ev[padfile_n].hold = 1;
            padfile_ev[padfile_n].until = uvt ? 1 : 2;
            padfile_ev[padfile_n].wvt = uvt; padfile_ev[padfile_n].woff = uoff; padfile_ev[padfile_n].woff2 = uoff2;
            padfile_ev[padfile_n].wval = uval;
            padfile_n++;
            continue;
        }
        if (sscanf(line, "%u + %7s %23s", &s, kw, tag) >= 2 && strcmp(kw, "SNAP") == 0 && s < 64) {
            memset(&padfile_ev[padfile_n], 0, sizeof(padfile_ev[0]));
            padfile_ev[padfile_n].chain = 1;
            padfile_ev[padfile_n].scene = s; padfile_ev[padfile_n].off = PADFILE_UNSET;
            padfile_ev[padfile_n].hold = 1; padfile_ev[padfile_n].snap = 1;
            memcpy(padfile_ev[padfile_n].snap_tag, tag, sizeof tag);
            padfile_n++;
            continue;
        }
        unsigned giveup = 0;
        int ai = sscanf(line, "%u + ABAI %x %u %u", &s, &wa, &d, &giveup) >= 3;
        if ((ai || sscanf(line, "%u + AB %x %u", &s, &wa, &d) == 3) && s < 64) {
            memset(&padfile_ev[padfile_n], 0, sizeof(padfile_ev[0]));
            padfile_ev[padfile_n].ab_ai = ai;
            padfile_ev[padfile_n].ab_giveup = ai ? giveup : 0;
            padfile_ev[padfile_n].chain = 1;
            padfile_ev[padfile_n].scene = s; padfile_ev[padfile_n].off = PADFILE_UNSET;
            padfile_ev[padfile_n].hold = d; padfile_ev[padfile_n].ab = 1;
            padfile_ev[padfile_n].waddr = wa; padfile_ev[padfile_n].ab_last = 0xFFFFFFFFu;
            padfile_ev[padfile_n].ab_mvx = -1; padfile_ev[padfile_n].ab_lastdir = -1;
            padfile_n++;
            continue;
        }
        char wtok[24] = {0};
        int wsym = 0;
        u32 wvt = 0, woff = 0, woff2 = 0xFFFFFFFFu;
        u32 wm = 0;
        if (sscanf(line, "%u + W %23s %x %u %x %x", &s, wtok, &wv, &d, &b, &wm) >= 4) {
            wsym = strcmp(wtok, "PREP") == 0 ? 1 : strcmp(wtok, "PCUR") == 0 ? 2 : 0;
            if (vt_token(wtok, &wvt, &woff, &woff2)) wsym = 3;
        }
        if ((wsym || sscanf(line, "%u + W %x %x %u %x %x", &s, &wa, &wv, &d, &b, &wm) >= 4) && s < 64) {
            if (wsym) wa = 0;
            memset(&padfile_ev[padfile_n], 0, sizeof(padfile_ev[0]));
            padfile_ev[padfile_n].wsym = wsym;
            padfile_ev[padfile_n].wvt = wvt; padfile_ev[padfile_n].woff = woff; padfile_ev[padfile_n].woff2 = woff2;
            padfile_ev[padfile_n].chain = 1;
            padfile_ev[padfile_n].scene = s; padfile_ev[padfile_n].off = PADFILE_UNSET;
            padfile_ev[padfile_n].hold = d; padfile_ev[padfile_n].wait = 1;
            padfile_ev[padfile_n].waddr = wa; padfile_ev[padfile_n].wval = wv;
            padfile_ev[padfile_n].btn = b;
            padfile_ev[padfile_n].wmask = wm;
            padfile_n++;
            continue;
        }
        int csx = 0, csy = 0;
        int k = sscanf(line, "%u + %x %u %d %d %d %d", &s, &b, &d, &sx, &sy, &csx, &csy);
        if (k >= 2) {
            o = PADFILE_UNSET;                     /* chained button event */
            k++;
        } else {
            d = 6; sx = sy = 0; csx = csy = 0;
            k = sscanf(line, "%u %u %x %u %d %d %d %d", &s, &o, &b, &d, &sx, &sy, &csx, &csy);
        }
        if (k >= 3 && s < 64) {
            memset(&padfile_ev[padfile_n], 0, sizeof(padfile_ev[0]));
            padfile_ev[padfile_n].chain = o == PADFILE_UNSET;
            padfile_ev[padfile_n].go = 0;
            padfile_ev[padfile_n].scene = s; padfile_ev[padfile_n].off = o;
            padfile_ev[padfile_n].btn = b; padfile_ev[padfile_n].hold = d;
            padfile_ev[padfile_n].sx = sx < -128 ? -128 : sx > 127 ? 127 : sx;
            padfile_ev[padfile_n].sy = sy < -128 ? -128 : sy > 127 ? 127 : sy;
            padfile_ev[padfile_n].csx = csx < -128 ? -128 : csx > 127 ? 127 : csx;
            padfile_ev[padfile_n].csy = csy < -128 ? -128 : csy > 127 ? 127 : csy;
            padfile_n++;
        }
    }
    if (padfile_n == PADFILE_MAX && fgets(line, sizeof line, f))
        fprintf(stderr, "pso_recomp: WARNING: PSO_PAD_FILE has more than %d events - the rest is ignored\n",
                PADFILE_MAX);
    fclose(f);
    fprintf(stderr, "pso_recomp: PSO_PAD_FILE %s: %d events\n", path, padfile_n);
}

/* 1 when some TQuestThread (vtable 0x80454FFC at +0x18) is in state 4 at +0x190,
 * i.e. a quest message is shown and waits for A (tools/ramdump.py threads). The
 * threads live on the game heap; the scan runs only for a stationary go-to. */
static int quest_message_waiting(CPUState* ctx) {
    for (u32 a = 0x80500000u; a < 0x81700000u; a += 4)
        if (gc_read_u32(ctx, a + 0x18) == 0x80454FFCu && gc_read_u32(ctx, a + 0x190) == 4)
            return 1;
    return 0;
}

/* auto-battle helper: the two story characters on the card board. TCardServer (vtable
 * 0x8047B208 at +0x18; heap scan at most every 60 pad frames, cached per event), players at
 * +0xE00.. (index 0 = our seat, the first other one = the opponent - FLAGGED for 2v2), SC card
 * = player +0x1C, HP = card +0x20 (PSO3_Card_GetHP), board x/y = bytes card +0x54/+0x55 (the
 * position matched the ch.1 grid cursor and the ch.6 map's start tiles). */
static unsigned long long ab_scan_frame;
static u32 fz_sc, fz_hp;                    /* PSO_FREEZE_HP: our SC card object and its held HP */

/* PSO_FREEZE_HP, team part: also hold the HP of every other Story Character on seat 0's TEAM (a
 * 2-on-2: Arkz ch.16's second battle - a timed-out battle is decided by "fewer SCs lost" first, so
 * a dead partner loses the tiebreak however much HP we hold). Team = card[+0x2C][+0x48]
 * (PSO3_Card_ApplyOneHit's pool index). Each seat is held at the highest HP seen in this battle. */
/* PSO_BATTLE_QUICKWIN=1 (user decision: the COM AI needs ~an hour per battle even when it
 * cannot lose): implies the HP lock, and in each battle sets every opposing SC's HP to 1 and raises
 * the server's "time expired" word (+0xDCC, read by PSO3_Battle_AdvanceTurn at every full round,
 * whatever the map's time limit) - the game then ends the battle at the end of the first round
 * through its own PSO3_Battle_DetermineWinner tiebreak (fewer SCs lost, then more SC HP: ours). */
/* Debug window Story tab, "Easy battle wins" (2026-10-21): the same HP lock + opponents at 1 HP (mode 2: no timer
 * change), but only while (a) the checkbox is ticked, (b) the game is in OFFLINE story mode (0x8057DB14 == 2) and
 * (c) that story session was entered by the tab itself (a chapter jump or the battle launcher, story_service). (c)
 * is cleared the moment story mode ends (title, online lobby, ...), so it never applies online. */
#define STORY_MODE_WORD_EZ 0x8057DB14u
static int easy_wins_session;           /* set by story_service, cleared when story mode ends */
static int easy_wins_live;              /* refreshed once per pad frame (easy_wins_update) */
static int easy_wins_test2 = -1;        /* PSO_EASY_WINS_TEST=2: test aid (easy_wins_update) */
/* Episode III quest downloads (A6 type 3: one .bin, no .dat). The game's download object (TQuestVmDownLoadServer,
 * pointer at r13-0x5454, vtable 0x804550B4 at +0x18) writes the .bin in states 8-0x0A and then moves to state 0x0B,
 * which builds the .dat and - finding none - shows the card prompt again (AllocFail), although the save worked.
 * Checked once per pad frame, between the game's updates: in state 0x0B of a type-3 download the object goes to
 * state 0x0E instead, as after a second file (with WaitWrite2's window flag clear), and state 0x0E shows the game's
 * own "Download complete" and the quit prompt. Host-level so it holds with readable_ports off too. */
static void quest_download_ep3_update(CPUState* ctx) {
    const u32 obj = gc_read_u32(ctx, 0x8057CACCu);                /* r13-0x5454 */
    if (obj < 0x80000000u || obj >= (GC_RAM_BASE + ctx->ram_size) || gc_read_u32(ctx, obj + 0x18) != 0x804550B4u) return;
    if (gc_read_u32(ctx, obj + 0x2a0) != 0xbu || (gc_read_u32(ctx, 0x8057CAB8u) >> 24) != 3u) return;   /* r13-0x5468 */
    const u32 win = gc_read_u32(ctx, obj + 0x28c);
    if (win) host_guest_call(ctx, 0x8010E728u, 1, &win);          /* PSO3_TWindowBase_ClearFlag2 */
    gc_write_u32(ctx, obj + 0x2a0, 0xeu);
    gc_write_u32(ctx, 0x80581F20u - 0x5ecc, 0);
    printf("pso_recomp: quest download: Episode III map saved (.bin only) - finishing with the saved message\n");
}

extern void hostgfx_tape_extra(char,void*,int);
static void easy_wins_update(CPUState* ctx) {
    const bool story = gc_read_u32(ctx, STORY_MODE_WORD_EZ) == 2u;
    if (!story) easy_wins_session = 0;
    {   /* PSO_EASY_WINS_TEST=2 (test aid): also count this story session as one the tab started */
        if (easy_wins_test2 < 0) { const char* e = getenv("PSO_EASY_WINS_TEST"); easy_wins_test2 = e && atoi(e) == 2; }
        const int test2 = easy_wins_test2;
        if (test2 && story) easy_wins_session = 1;
        static unsigned long long shown;
        if (test2 && frame >= shown) { shown = frame + 600; printf("pso_recomp: easy wins test: story word %u session %d\n", gc_read_u32(ctx, STORY_MODE_WORD_EZ), easy_wins_session); }
    }
    int on = story && easy_wins_session && (hostgfx_story_easy() || getenv("PSO_EASY_WINS_TEST"));
    hostgfx_tape_extra('E',&on,sizeof on);
    if (on != easy_wins_live) {
        printf("pso_recomp: Story tab: easy battle wins %s\n", on ? "ON" : "off");
        fflush(stdout);
    }
    easy_wins_live = on;
}
static int quickwin_env(void) {
    static int on = -1;
    if (on < 0) { const char* e = getenv("PSO_BATTLE_QUICKWIN"); on = e ? atoi(e) : 0; }   /* 0 off, 1, 2 */
    return on;
}
static int quickwin_on(void) { return quickwin_env() ? quickwin_env() : easy_wins_live ? 2 : 0; }
static int freeze_on(void) {
    static int on = -1;
    if (on < 0) { const char* e = getenv("PSO_FREEZE_HP"); on = (e && atoi(e)) || quickwin_env(); }
    return on || easy_wins_live;
}

static void freeze_team(CPUState* ctx, u32 srv, unsigned long long pf) {
    static u32 t_srv, t_sc[4], t_hp[4], q_srv;
    u32 sc[4], team[4];
    for (int k = 0; k < 4; k++) {
        u32 pk = gc_read_u32(ctx, srv + 0xE00 + 4 * k);
        sc[k] = pk >= 0x80000000u && pk < (GC_RAM_BASE + ctx->ram_size) ? gc_read_u32(ctx, pk + 0x1C) : 0;
        if (sc[k] < 0x80000000u || sc[k] >= (GC_RAM_BASE + ctx->ram_size)) sc[k] = 0;
        u32 own = sc[k] ? gc_read_u32(ctx, sc[k] + 0x2C) : 0;
        u32 v = own >= 0x80000000u && own < (GC_RAM_BASE + ctx->ram_size) ? gc_read_u32(ctx, own + 0x48) : 0xFFFFFFFFu;
        team[k] = v <= 1 ? v : v >> 24;             /* a 0/1 word, or a byte at the front */
    }
    if (!sc[0]) return;
    if (t_srv != srv) { t_srv = srv; memset(t_sc, 0, sizeof t_sc); }
    if (quickwin_on()) {
        int foes = 0;
        for (int k = 1; k < 4; k++) {
            if (!sc[k] || team[k] == team[0] || team[k] > 1) continue;
            foes++;
            if ((s32)gc_read_u32(ctx, sc[k] + 0x20) > 1) gc_write_u32(ctx, sc[k] + 0x20, 1);
        }
        /* mode 2 (PSO_BATTLE_QUICKWIN=2): no timer change - the COM AI has to land the hits */
        if (foes && quickwin_on() == 1 && gc_read_u32(ctx, srv + 0xDCC) != 1) gc_write_u32(ctx, srv + 0xDCC, 1);
        if (foes && q_srv != srv) {
            q_srv = srv;
            fprintf(stderr, "  [padfile] frame %llu: PSO_BATTLE_QUICKWIN: %d opposing SC(s) set to 1 HP, mode %d (1 = time-expired flag raised) (server 0x%08X)\n",
                    pf, foes, quickwin_on(), srv);
        }
    }
    for (int k = 1; k < 4; k++) {
        if (!sc[k] || team[k] != team[0]) continue;
        u32 hp = gc_read_u32(ctx, sc[k] + 0x20);
        if (t_sc[k] != sc[k]) {
            t_sc[k] = sc[k]; t_hp[k] = hp;
            fprintf(stderr, "  [padfile] frame %llu: PSO_FREEZE_HP: seat %d is on our team (%u): its SC HP is held too (%d)\n",
                    pf, k, team[0], (s32)hp);
        } else if ((s32)hp > (s32)t_hp[k]) {
            t_hp[k] = hp;
        } else if ((s32)hp < (s32)t_hp[k]) {
            gc_write_u32(ctx, sc[k] + 0x20, t_hp[k]);
        }
    }
}
/* The offline battle server (TCardServer, vtable 0x8047B208 at +0x18): r13-0x4158 (0x8057DDC8) -> wrapper,
 * +0x44 -> server (pso_ep3_debug_battle_maps.md). 2026-11-29: the heap scans below (0x80500000-0x81700000) no longer
 * found it - with the 512 MB guest RAM the server lives above that range, so "Easy battle wins" (freeze_live) never
 * locked anything. 0: no offline server. */
static u32 card_server_offline(CPUState* ctx) {
    const u32 end = GC_RAM_BASE + (u32)ctx->ram_size;
    const u32 w = gc_read_u32(ctx, 0x8057DDC8u);
    if (w < 0x80000000u || w >= end) return 0;
    const u32 srv = gc_read_u32(ctx, w + 0x44);
    return srv >= 0x80000000u && srv < end && gc_read_u32(ctx, srv + 0x18) == 0x8047B208u ? srv : 0;
}
static int ab_sc_pos(CPUState* ctx, int i, int* sc) {
    u32 srv = padfile_ev[i].ab_server;
    if (!srv || gc_read_u32(ctx, srv + 0x18) != 0x8047B208u) {
        srv = card_server_offline(ctx);
        if (!srv && frame >= ab_scan_frame) {
            ab_scan_frame = frame + 60;
            for (u32 a = 0x80500000u; a < 0x81700000u && !srv; a += 4)
                if (gc_read_u32(ctx, a + 0x18) == 0x8047B208u) srv = a;
        }
        padfile_ev[i].ab_server = srv;
        if (!srv) return 0;
    }
    u32 p0 = gc_read_u32(ctx, srv + 0xE00), p1 = 0;
    for (int k = 1; k < 4 && !p1; k++) p1 = gc_read_u32(ctx, srv + 0xE00 + 4 * k);
    u32 s0 = p0 >= 0x80000000u ? gc_read_u32(ctx, p0 + 0x1C) : 0;
    u32 s1 = p1 >= 0x80000000u ? gc_read_u32(ctx, p1 + 0x1C) : 0;
    if (s0 < 0x80000000u || s1 < 0x80000000u) return 0;
    u32 w0 = gc_read_u32(ctx, s0 + 0x54), w1 = gc_read_u32(ctx, s1 + 0x54);
    sc[0] = (int)gc_read_u32(ctx, s0 + 0x20); sc[1] = (int)(w0 >> 24); sc[2] = (int)((w0 >> 16) & 0xFF);
    sc[3] = (int)(w1 >> 24); sc[4] = (int)((w1 >> 16) & 0xFF); sc[5] = (int)gc_read_u32(ctx, s1 + 0x20);
    return 1;
}

/* W PREP / W PCUR: the Entry Counter dispatch menu found on the heap instead of a probed
 * address (its heap place moved between a probe and the real run in Hero ch.12, session 27):
 * TCCBattlePrepMenu = vtable 0x8047FA18 at +0x18; PREP = its state word (+0x34), PCUR = the
 * main window's cursor word ([+0x64] + 0x7C). Scanned at most every 30 pad frames while not
 * found; 0 = no menu yet. */
static u32 prep_menu_base;
static unsigned long long prep_scan_frame;
static u32 prep_menu_addr(CPUState* ctx, int which) {
    u32 b = prep_menu_base;
    if (!b || gc_read_u32(ctx, b + 0x18) != 0x8047FA18u) {
        b = 0;
        if (frame >= prep_scan_frame) {
            prep_scan_frame = frame + 30;
            for (u32 a = 0x80500000u; a < 0x81700000u && !b; a += 4)
                if (gc_read_u32(ctx, a + 0x18) == 0x8047FA18u) {
                    u32 win = gc_read_u32(ctx, a + 0x64);
                    if (win > 0x80000000u && win < (GC_RAM_BASE + ctx->ram_size)) b = a;
                }
            if (b && b != prep_menu_base)
                fprintf(stderr, "  [padfile] dispatch menu (TCCBattlePrepMenu) at 0x%08X\n", b);
        }
        prep_menu_base = b;
        if (!b) return 0;
    }
    if (which == 1) return b + 0x34;
    u32 win = gc_read_u32(ctx, b + 0x64);
    return (win > 0x80000000u && win < (GC_RAM_BASE + ctx->ram_size)) ? win + 0x7C : 0;
}

/* W @<vtable>+<off>: the word at +off of the heap object whose vtable sits at +0x18 (the
 * TObject layout) - e.g. the deck editor's sub-menus (session 27, Hero ch.12). Cached; the heap
 * is rescanned at most every 30 pad frames while the object is missing; 0 = not found. */
static u32 vt_obj_base, vt_obj_vt;
static unsigned long long vt_scan_frame;
static u32 vt_object_addr(CPUState* ctx, u32 vt, u32 off, u32 off2) {
    u32 b = vt_obj_vt == vt ? vt_obj_base : 0;
    if (!b || gc_read_u32(ctx, b + 0x18) != vt) {
        b = 0;
        if (frame >= vt_scan_frame || vt_obj_vt != vt) {
            vt_scan_frame = frame + 30;
            for (u32 a = 0x80500000u; a < 0x81700000u && !b; a += 4)
                if (gc_read_u32(ctx, a + 0x18) == vt) b = a;
            if (b && b != vt_obj_base)
                fprintf(stderr, "  [padfile] object with vtable 0x%08X at 0x%08X\n", vt, b);
        }
        vt_obj_base = b; vt_obj_vt = vt;
        if (!b) return 0;
    }
    if (off2 != 0xFFFFFFFFu) {                   /* @vt+off/off2: follow the pointer at +off */
        u32 q = gc_read_u32(ctx, b + off);
        return (q > 0x80000000u && q < (GC_RAM_BASE + ctx->ram_size)) ? q + off2 : 0;
    }
    return b + off;
}

/* while a W event runs: log the player select ("Team selection", TCardEntryMenu = vtable
 * 0x8047F018 at +0x18, state word +0x34 - pso_ep3_quest.md 6b) state changes with the seat-0
 * record (0x804F19E0), to see where a dispatch sequence stops (Hero ch.12, session 27) */
static u32 entry_menu_base, entry_menu_last = 0xFFFFFFFFu, entry_rec_last;
static unsigned long long entry_scan_frame;
static void entry_menu_trace(CPUState* ctx, unsigned long long pf) {
    u32 b = entry_menu_base;
    if (!b || gc_read_u32(ctx, b + 0x18) != 0x8047F018u) {
        b = 0;
        if (frame >= entry_scan_frame) {
            entry_scan_frame = frame + 30;
            for (u32 a = 0x80500000u; a < 0x81700000u && !b; a += 4)
                if (gc_read_u32(ctx, a + 0x18) == 0x8047F018u) b = a;
        }
        if (!b && entry_menu_base) {
            fprintf(stderr, "  [padfile] frame %llu: player select closed\n", pf);
            entry_menu_last = 0xFFFFFFFFu;
        }
        entry_menu_base = b;
        if (!b) return;
    }
    u32 st = gc_read_u32(ctx, b + 0x34), rec = gc_read_u32(ctx, 0x804F19E0u);
    if (st != entry_menu_last || rec != entry_rec_last)
        fprintf(stderr, "  [padfile] frame %llu: player select at 0x%08X state 0x%X, seat-0 record 0x%08X\n",
                pf, b, st, rec);
    entry_menu_last = st; entry_rec_last = rec;
}

/* PSO_CARDLOG=<file> (session 27): a per-pad-frame log of the card battle for checking the
 * readable core against the game (tools/cardlog.py). Finds the card server (TCardServer,
 * vtable 0x8047B208 at +0x18) and, every frame, each player's SC (+0x1C) and 8 board cards
 * (+0x20.., PSO3_Session_GetCardAt); writes a line only for what changed since the last frame:
 *   S <frame> <server> <turn +0x28> <phase +0x2C> <team +0x34> <state byte +0x38>
 *   P <frame> <player> <flags +0x248> <team +0x48>
 *   C <frame> <player> <slot 0=SC,1..8> <card addr> <0x200 bytes of the live card, hex>
 *   X <frame> <player> <slot>                       (the slot emptied)
 * The server resolves at most one attack per step, so a frame's HP changes belong to one
 * attack (pso_ep3_battle_flow.md section 10). */
#define CARDLOG_BYTES 0x200u
static FILE* cardlog_f;
static int cardlog_on = -1;
static u32 cardlog_srv, cardlog_hdr[4], cardlog_pl[4][2], cardlog_addr[4][9];
static unsigned long long cardlog_scan;
static u8 cardlog_last[4][9][CARDLOG_BYTES];
static int16_t cardlog_deck[4][31];
static void cardlog_frame(CPUState* ctx, unsigned long long pf) {
    if (cardlog_on < 0) {
        const char* path = getenv("PSO_CARDLOG");
        cardlog_f = path && *path ? fopen(path, "w") : NULL;
        cardlog_on = cardlog_f != NULL;
        if (path && *path && !cardlog_f) fprintf(stderr, "  [cardlog] cannot write %s\n", path);
        if (cardlog_f) fprintf(cardlog_f, "V 2\n");      /* 2 = M/E/T hit lines (tools/cardlog.py) */
    }
    if (!cardlog_on) return;
    if (!cardlog_srv || gc_read_u32(ctx, cardlog_srv + 0x18) != 0x8047B208u) {
        u32 b = card_server_offline(ctx);            /* the server pointer first (512 MB RAM: above the scan) */
        if (!b) {
            if (pf < cardlog_scan) return;
            cardlog_scan = pf + 60;                  /* heap scan at most once a second */
            for (u32 a = 0x80500000u; a < 0x81700000u && !b; a += 4)
                if (gc_read_u32(ctx, a + 0x18) == 0x8047B208u) b = a;
        }
        if (!b) { cardlog_srv = 0; return; }
        cardlog_srv = b;
        memset(cardlog_hdr, 0xFF, sizeof cardlog_hdr);
        memset(cardlog_pl, 0xFF, sizeof cardlog_pl);
        memset(cardlog_addr, 0, sizeof cardlog_addr);
        memset(cardlog_deck, 0x7F, sizeof cardlog_deck);   /* log every deck again */
    }
    int wrote = 0;
    u32 s = cardlog_srv;
    u32 hdr[4] = { gc_read_u32(ctx, s + 0x28), gc_read_u32(ctx, s + 0x2C), gc_read_u32(ctx, s + 0x34),
                   gc_read_u32(ctx, s + 0x38) >> 24 };
    if (memcmp(hdr, cardlog_hdr, sizeof hdr)) {
        fprintf(cardlog_f, "S %llu %08X %u %u %u %u\n", pf, s, hdr[0], hdr[1], hdr[2], hdr[3]);
        memcpy(cardlog_hdr, hdr, sizeof hdr);
        wrote = 1;
    }
    for (int p = 0; p < 4; p++) {
        u32 pl = gc_read_u32(ctx, s + 0xE00 + 4 * p);
        if (pl < GC_RAM_BASE) continue;
        u32 pv[2] = { gc_read_u32(ctx, pl + 0x248), gc_read_u32(ctx, pl + 0x48) };
        if (memcmp(pv, cardlog_pl[p], sizeof pv)) {
            fprintf(cardlog_f, "P %llu %d %X %u\n", pf, p, pv[0], pv[1]);
            memcpy(cardlog_pl[p], pv, sizeof pv);
            wrote = 1;
        }
        /* D <frame> <player> <31 card ids>: the deck (PSO3_Player_GetDeck = player +0x84; the id of
         * handle (player << 8 | slot) is the s16 at deck + slot*8 + 0x14 - PSO3_Player_GetCardIdByHandle).
         * Linked/attached cards (card +0x64) are handles, resolved through this. */
        u32 dk = gc_read_u32(ctx, pl + 0x84);
        if (dk >= GC_RAM_BASE) {
            int16_t ids[31];
            for (int k = 0; k < 31; k++) ids[k] = (int16_t)(gc_read_u32(ctx, dk + 0x14 + 8 * k) >> 16);
            if (memcmp(ids, cardlog_deck[p], sizeof ids)) {
                fprintf(cardlog_f, "D %llu %d", pf, p);
                for (int k = 0; k < 31; k++) fprintf(cardlog_f, " %d", ids[k]);
                fputc('\n', cardlog_f);
                memcpy(cardlog_deck[p], ids, sizeof ids);
                wrote = 1;
            }
        }
        for (int k = 0; k < 9; k++) {
            u32 c = gc_read_u32(ctx, pl + (k ? 0x20 + 4 * (k - 1) : 0x1C));
            if (c < GC_RAM_BASE || (u64)(c - GC_RAM_BASE) + CARDLOG_BYTES > ctx->ram_size) {
                if (cardlog_addr[p][k]) { fprintf(cardlog_f, "X %llu %d %d\n", pf, p, k); wrote = 1; }
                cardlog_addr[p][k] = 0;
                continue;
            }
            const u8* m = ctx->ram + (c - GC_RAM_BASE);
            if (c == cardlog_addr[p][k] && !memcmp(m, cardlog_last[p][k], CARDLOG_BYTES)) continue;
            fprintf(cardlog_f, "C %llu %d %d %08X ", pf, p, k, c);
            for (u32 i = 0; i < CARDLOG_BYTES; i++) fprintf(cardlog_f, "%02X", m[i]);
            fputc('\n', cardlog_f);
            memcpy(cardlog_last[p][k], m, CARDLOG_BYTES);
            cardlog_addr[p][k] = c;
            wrote = 1;
        }
    }
    if (wrote) fflush(cardlog_f);
}

/* returns -1 when the file does not own the pad yet, else the button mask */
static int padfile_buttons(CPUState* ctx, unsigned long long pf) {
    if (padfile_n < 0) padfile_load();
    if (padfile_n == 0) return -1;
    cardlog_frame(ctx, pf);
    u32 scene = gc_read_u32(ctx, 0x80496520u);
    if (scene < 64 && padfile_enter[scene] < 0) {
        padfile_enter[scene] = (long long)pf;
        fprintf(stderr, "  [padfile] scene %u entered at pad frame %llu\n", scene, pf);
    }
    if (padfile_enter[padfile_ev[0].scene] < 0) return -1;
    int btn = 0;
    padfile_sx = padfile_sy = 0;
    padfile_csx = padfile_csy = 0;
    /* UNTIL @vt+off value ... ENDUNTIL: once the word matches, every event of the block that
     * has not finished is cut short (unstarted ones get hold 0 and no input) - a bounded loop,
     * e.g. "add cards until the deck count is 31" in the deck editor (session 27) */
    if (padfile_until >= 0) {
        u32 ua = vt_object_addr(ctx, padfile_ev[padfile_until].wvt, padfile_ev[padfile_until].woff,
                                padfile_ev[padfile_until].woff2);
        if (ua && gc_read_u32(ctx, ua) == padfile_ev[padfile_until].wval) {
            int j = padfile_until + 1;
            for (; j < padfile_n && padfile_ev[j].until != 2; j++) {
                long long tj = padfile_enter[padfile_ev[j].scene];
                if (padfile_ev[j].off == PADFILE_UNSET || tj < 0) padfile_ev[j].hold = 0;
                else {
                    long long r = (long long)pf - tj - (long long)padfile_ev[j].off;
                    if (r < (long long)padfile_ev[j].hold) padfile_ev[j].hold = (u32)(r > 0 ? r : 0);
                }
                padfile_ev[j].btn = 0; padfile_ev[j].go = 0; padfile_ev[j].wait = 0;
                padfile_ev[j].snap = 0; padfile_ev[j].sx = padfile_ev[j].sy = 0;
            }
            fprintf(stderr, "  [padfile] frame %llu: UNTIL [%08X] == 0x%X met - skipping to event %d\n",
                    pf, ua, padfile_ev[padfile_until].wval, j);
            padfile_until = -1;
        }
    }
    for (int i = 0; i < padfile_n; i++) {
        long long t0 = padfile_enter[padfile_ev[i].scene];
        if (t0 < 0) continue;
        if (padfile_ev[i].off == PADFILE_UNSET) {           /* chained: wait for the previous event */
            if (i == 0) continue;
            long long tp = padfile_enter[padfile_ev[i - 1].scene];
            if (tp < 0 || padfile_ev[i - 1].off == PADFILE_UNSET ||
                (long long)pf - tp - (long long)padfile_ev[i - 1].off < (long long)padfile_ev[i - 1].hold)
                continue;
            padfile_ev[i].off = (u32)((long long)pf - t0);
            if (padfile_ev[i].go)
                fprintf(stderr, "  [padfile] frame %llu: chained go-to (%.0f, %.0f) starts\n",
                        pf, padfile_ev[i].gx, padfile_ev[i].gz);
        }
        long long rel = (long long)pf - t0 - (long long)padfile_ev[i].off;
        if (rel == 0)
            fprintf(stderr, "  [padfile] frame %llu: scene %u +%u buttons 0x%04X stick %d,%d x%u\n",
                    pf, padfile_ev[i].scene, padfile_ev[i].off, padfile_ev[i].btn,
                    padfile_ev[i].sx, padfile_ev[i].sy, padfile_ev[i].hold);
        if (padfile_ev[i].until && rel == 0) {
            padfile_until = padfile_ev[i].until == 1 ? i : -1;
            if (padfile_ev[i].until == 1)
                fprintf(stderr, "  [padfile] frame %llu: UNTIL @%08X+%X == 0x%X armed\n", pf,
                        padfile_ev[i].wvt, padfile_ev[i].woff, padfile_ev[i].wval);
            continue;
        }
        if (padfile_ev[i].snap && rel == 0) {
            fprintf(stderr, "  [padfile] frame %llu: SNAP %s requested\n", pf, padfile_ev[i].snap_tag);
            snapshot_request = 1;
            memcpy(snapshot_tag, padfile_ev[i].snap_tag, sizeof snapshot_tag);
            continue;
        }
        if (padfile_ev[i].wait && rel >= 0 && rel < (long long)padfile_ev[i].hold) {
            entry_menu_trace(ctx, pf);
            if (padfile_ev[i].wsym == 3) padfile_ev[i].waddr = vt_object_addr(ctx, padfile_ev[i].wvt, padfile_ev[i].woff,
                                                                           padfile_ev[i].woff2);
            else if (padfile_ev[i].wsym) padfile_ev[i].waddr = prep_menu_addr(ctx, padfile_ev[i].wsym);
            u32 v = padfile_ev[i].waddr ? gc_read_u32(ctx, padfile_ev[i].waddr) : 0xFFFFFFFFu;
            /* optional 6th field: a mask - Hero ch.20's name keyboard had 0x78 in the byte after
             * the cursor bytes (+0x6B), 0 in ch.12, so the exact cursor wait never met */
            u32 wm = padfile_ev[i].wmask ? padfile_ev[i].wmask : 0xFFFFFFFFu;
            if ((v & wm) == (padfile_ev[i].wval & wm)) {
                fprintf(stderr, "  [padfile] frame %llu: wait [%08X] == 0x%X met after %lld frames\n",
                        pf, padfile_ev[i].waddr, v, rel);
                padfile_ev[i].hold = (u32)rel;
                continue;
            }
            if (rel + 1 == (long long)padfile_ev[i].hold)
                fprintf(stderr, "  [padfile] frame %llu: wait [%08X] == 0x%X TIMED OUT (value 0x%X)\n",
                        pf, padfile_ev[i].waddr, padfile_ev[i].wval, v);
            if (padfile_ev[i].btn && rel % 60 >= 30 && rel % 60 < 36)
                btn |= (int)padfile_ev[i].btn;           /* optional tap while waiting */
            continue;
        }
        if (padfile_ev[i].ab && rel >= 0 && rel < (long long)padfile_ev[i].hold) {
            /* auto-battle (pso_ep3_battle_flow.md section 10): the local card client's
             * phase (+0x38) and own-turn flag (+0x34) pick the input. A drives every
             * phase except MOVE, whose grid cursor starts on the own cell and only
             * follows the stick; a phase unchanged for 900 frames also gets stick
             * pushes, after 1800 frames B + stick right (towards NEXT) + A. */
            u32 cl = padfile_ev[i].ab_found ? padfile_ev[i].ab_found : padfile_ev[i].waddr;
            if (!cl || gc_read_u32(ctx, cl + 0x2C) != 0x8046DC18u) {   /* no card client there yet */
                /* address 0 = find it: the TCGame child whose TCardPlayerSub vtable
                 * 0x8046DC18 sits at +0x2C and whose seat (s16 +0x5C) is 0 (the local
                 * player in the offline story battles seen so far - FLAGGED) */
                if (!padfile_ev[i].waddr && rel % 60 == 0)
                    for (u32 a = 0x80500000u; a < 0x81700000u; a += 4)
                        if (gc_read_u32(ctx, a + 0x2C) == 0x8046DC18u && a != padfile_ev[i].ab_stale &&
                            (gc_read_u32(ctx, a + 0x5C) >> 16) == 0) {
                            padfile_ev[i].ab_found = a;
                            fprintf(stderr, "  [padfile] frame %llu: auto-battle client (seat 0) at 0x%08X\n",
                                    pf, a);
                            break;
                        }
                if (padfile_ev[i].ab_giveup && rel >= padfile_ev[i].ab_giveup) {
                    /* ABAI <addr> <max> <give-up>: no battle client within <give-up> frames - no
                     * (further) battle; used for a possible chained second battle (Hero ch.16) */
                    fprintf(stderr, "  [padfile] frame %llu: auto-battle: no battle client after %lld frames - skipped\n",
                            pf, rel);
                    padfile_ev[i].hold = (u32)rel;
                    continue;
                }
                if (rel % 60 >= 30 && rel % 60 < 36) btn |= 0x0100;  /* A through the intro */
                continue;
            }
            u32 ph = gc_read_u32(ctx, cl + 0x38), turn = gc_read_u32(ctx, cl + 0x34);
            {
                /* keep byte +7 set from inside the battle tick too (recomp_host_call's pre-hook on
                 * PSO3_BattleHud_Update): the once-per-pad-frame re-set below lost a race in Hero
                 * ch.19 - the state sync cleared the byte, a SET phase started in that tick, the
                 * client created the HUMAN action (table 0x8046D9A0) and the seat's AI context
                 * (+0x28 = 8, no action) never ended the phase */
                u32 sb = 1u << ((gc_read_u32(ctx, cl + 0x5C) >> 16) & 3);
                if (padfile_ev[i].ab_ai && padfile_ev[i].ab_manual != 1 && ph != 10) abai_seats |= sb;
                else abai_seats &= ~sb;
            }
            if (ph == 10 && padfile_ev[i].ab_last == 0xFFFFFFFFu) {
                /* a finished battle's client still on the heap (the event started after its game
                 * end): ignore it and keep looking for a new one */
                padfile_ev[i].ab_stale = cl;
                padfile_ev[i].ab_found = 0;
                if (rel % 60 >= 30 && rel % 60 < 36) btn |= 0x0100;
                if (padfile_ev[i].ab_giveup && rel >= padfile_ev[i].ab_giveup) {
                    fprintf(stderr, "  [padfile] frame %llu: auto-battle: no new battle after %lld frames - skipped\n",
                            pf, rel);
                    padfile_ev[i].hold = (u32)rel;
                }
                continue;
            }
            if (padfile_ev[i].ab_ai && ph == 10) {
                /* give the seat back at the game end: with the AI byte still set the end
                 * sequence stalled after ----CreateGameEnd---- (no InGameEnd/DestGameEnd, run
                 * ch6ai2) */
                u32 seat = gc_read_u32(ctx, cl + 0x5C) >> 16, po = gc_read_u32(ctx, 0x804D6C30u + 4 * (seat & 3));
                if (po >= 0x80000000u && (gc_read_u32(ctx, po + 0x3C) & 0xFF)) {
                    gc_write_u32(ctx, po + 0x3C, gc_read_u32(ctx, po + 0x3C) & ~0xFFu);
                    fprintf(stderr, "  [padfile] frame %llu: auto-battle: seat %u returned to the player\n", pf, seat);
                }
            } else if (padfile_ev[i].ab_ai && padfile_ev[i].ab_manual != 1 && !(gc_read_u32(ctx, cl + 0x78) & 1)) {
                /* ABAI: client +0x78 bit 0 selects PSO3_Battle_ClientTick's COM table
                 * 0x8046D9D4 (every phase -> 0x8025B2F4, the AI task on the seat's context
                 * from PSO3_AI_CreateWeightHandle, which builds one for ALL 4 seats) instead of
                 * the human UI table 0x8046D9A0. PSO3_BattleHud_Update recomputes the bit every
                 * frame from byte +7 of the seat's player block (PSO3_Battle_GetPlayerBlock38 =
                 * [0x804D6C30 + 4*seat] + 0x38) and calls PSO3_AI_NotifySeat when it turns on -
                 * so set that byte (+0x3F of the object = low byte of the u32 at +0x3C). */
                u32 seat = gc_read_u32(ctx, cl + 0x5C) >> 16, po = gc_read_u32(ctx, 0x804D6C30u + 4 * (seat & 3));
                if (po >= 0x80000000u && !(gc_read_u32(ctx, po + 0x3C) & 0xFF)) {
                    gc_write_u32(ctx, po + 0x3C, (gc_read_u32(ctx, po + 0x3C) & ~0xFFu) | 1);
                    fprintf(stderr, "  [padfile] frame %llu: auto-battle: seat %u handed to the COM AI (player block 0x%08X byte +7 = 1)\n",
                            pf, seat, po + 0x38);
                }
            }
            if (getenv("PSO_BATTLE_RESEED")) {
                /* PSO_BATTLE_RESEED=<seed>: re-seed the battle server's random stream (server
                 * +0xCE0: u32 index, then the V2 words W[1..55] at +4+4n) as PSO3_V2Crypt_Init
                 * (0x8002A7E8) would. PSO3_TCardServer_StartBattle seeds it from OSGetTime, so a
                 * save state made after the battle started has its luck fixed - start delays
                 * then change nothing (ch.14 from the user's quick saves). This is
                 * "the battle started at another moment", not a rule change. Once per battle. */
                static u32 rs_srv;
                int scx[6];
                if (ab_sc_pos(ctx, i, scx) && rs_srv != padfile_ev[i].ab_server) {
                    u32 srv = rs_srv = padfile_ev[i].ab_server, seed = (u32)strtoul(getenv("PSO_BATTLE_RESEED"), NULL, 0);
                    u32 W[56] = { 0 }, k = 1, j = seed;
                    W[55] = seed;
                    for (int n = 1; n <= 54; n++) { int x = (21 * n) % 55; W[x] = k; k = j - k; j = W[x]; }
                    for (int t = 0; t < 4; t++) {
                        for (int x = 1; x <= 24; x++) W[x] -= W[x + 31];
                        for (int x = 25; x <= 55; x++) W[x] -= W[x - 24];
                    }
                    gc_write_u32(ctx, srv + 0xCE0, 55);
                    for (int x = 0; x < 56; x++) gc_write_u32(ctx, srv + 0xCE0 + 4 + 4 * x, W[x]);
                    fprintf(stderr, "  [padfile] frame %llu: PSO_BATTLE_RESEED: battle server 0x%08X random stream re-seeded with 0x%08X\n",
                            pf, srv, seed);
                }
            }
            if (freeze_on()) {
                /* LAST-RESORT CHEAT (user-approved for a story battle the COM AI kept
                 * losing, PSO_FREEZE_HP=1): hold seat 0's Story Character HP (the server's SC
                 * object, [server +0xE00] -> +0x1C -> +0x20, as ab_sc_pos reads it) at the value
                 * first seen in this battle. Never on by default. */
                static u32 fz_srv;
                int scx[6];
                if (ab_sc_pos(ctx, i, scx)) {
                    u32 srv = padfile_ev[i].ab_server, p0 = gc_read_u32(ctx, srv + 0xE00);
                    u32 s0 = p0 >= 0x80000000u ? gc_read_u32(ctx, p0 + 0x1C) : 0;
                    if (s0 >= 0x80000000u) {
                        u32 hp = gc_read_u32(ctx, s0 + 0x20);
                        fz_sc = s0;
                        if (fz_srv != srv) {
                            fz_srv = srv; fz_hp = hp;
                            fprintf(stderr, "  [padfile] frame %llu: PSO_FREEZE_HP: seat 0 SC HP held at %u (0x%08X)\n",
                                    pf, hp, s0 + 0x20);
                        } else if ((int)hp < (int)fz_hp) {
                            gc_write_u32(ctx, s0 + 0x20, fz_hp);
                        }
                        freeze_team(ctx, srv, pf);
                    }
                }
            }
            {
                /* timed battles: PSO3_Battle_AdvanceTurn ends the game when the seconds since the
                 * battle start (server +0xDD0, OSGetTime / (bus clock / 4) - 0x43E83E00) reach the
                 * rules' limit (byte [server +0xDDC] + 0x144, x 300 s). The recomp's timebase moves
                 * one frame of ticks per BATCH (~155 batches per game frame), so Hero ch.16's
                 * 30-minute limit expired after one round and the HP tally lost the game. Harness
                 * correction (FLAGGED - the timebase itself is unchanged): keep the battle clock
                 * at pad frames / 60 by moving the start second forward each frame. */
                int scx[6];
                if (!padfile_ev[i].ab_server) ab_sc_pos(ctx, i, scx);
                u32 srv = padfile_ev[i].ab_server, rp = srv ? gc_read_u32(ctx, srv + 0xDDC) : 0;
                u32 bus = gc_read_u32(ctx, 0x800000F8u) >> 2;
                if (srv && gc_read_u32(ctx, srv + 0x18) == 0x8047B208u && rp > 0x80000000u && rp < (GC_RAM_BASE + ctx->ram_size) &&
                    (signed char)(gc_read_u32(ctx, rp + 0x144) >> 24) > 0 && bus) {
                    /* One clock per BATTLE, not per ABAI event: a battle longer than one event's
                     * frame cap continues in the next ABAI event, which used to restart the clock -
                     * a 30-minute limit then never expired (Arkz ch.16's second battle ran 80k+
                     * frames). Same battle = same server whose start second is still
                     * the one written here last frame (StartBattle writes a fresh one). */
                    static u32 tl_srv, tl_written;
                    static long long tl_f0;
                    static int tl_fps;
                    if (!tl_fps) {
                        /* the game runs 30 pad frames per second (its flip interval is 2
                         * retraces); PSO_AB_FPS overrides (60 = the old, twice too lenient clock) */
                        const char* e = getenv("PSO_AB_FPS");
                        tl_fps = e && atoi(e) > 0 ? atoi(e) : 30;
                    }
                    if (!padfile_ev[i].ab_tl_f0) {
                        if (tl_srv == srv && tl_f0 && gc_read_u32(ctx, srv + 0xDD0) == tl_written) {
                            padfile_ev[i].ab_tl_f0 = tl_f0;
                            fprintf(stderr, "  [padfile] frame %llu: auto-battle: the battle clock continues (%lld s of %d x 300 s used)\n",
                                    pf, ((long long)pf - tl_f0) / tl_fps, (signed char)(gc_read_u32(ctx, rp + 0x144) >> 24));
                        } else {
                            padfile_ev[i].ab_tl_f0 = tl_f0 = (long long)pf;
                            tl_srv = srv;
                            fprintf(stderr, "  [padfile] frame %llu: auto-battle: time limit %d x 300 s - battle clock tied to pad frames (%d per second)\n",
                                    pf, (signed char)(gc_read_u32(ctx, rp + 0x144) >> 24), tl_fps);
                        }
                    }
                    u32 now = (u32)(ctx->timebase / bus) - 0x43E83E00u;
                    tl_written = now - (u32)(((long long)pf - padfile_ev[i].ab_tl_f0) / tl_fps);
                    gc_write_u32(ctx, srv + 0xDD0, tl_written);
                }
            }
            if (ph == 10) {
                fprintf(stderr, "  [padfile] frame %llu: auto-battle: game end (phase 10) after %lld frames\n",
                        pf, rel);
                padfile_ev[i].hold = (u32)rel;
                continue;
            }
            static const int dir[4][2] = { { -110, 0 }, { 110, 0 }, { 0, 110 }, { 0, -110 } };
            int sc[6];                                   /* own hp, own x, own y, enemy x, enemy y, enemy hp */
            if (ph != padfile_ev[i].ab_last) {
                /* learn what the last confirmed MOVE stick direction did on the board */
                if (padfile_ev[i].ab_last == 5 && padfile_ev[i].ab_mvx >= 0 && ab_sc_pos(ctx, i, sc)) {
                    int mx = sc[1] - padfile_ev[i].ab_mvx, my = sc[2] - padfile_ev[i].ab_mvy, k = padfile_ev[i].ab_lastdir;
                    if ((mx || my) && k >= 0) {
                        padfile_ev[i].ab_map[k][0] = mx > 0 ? 1 : mx < 0 ? -1 : 0;
                        padfile_ev[i].ab_map[k][1] = my > 0 ? 1 : my < 0 ? -1 : 0;
                        padfile_ev[i].ab_known |= 1 << k;
                        fprintf(stderr, "  [padfile] frame %llu: auto-battle learned: stick %d,%d moved (%+d,%+d)\n",
                                pf, dir[k][0], dir[k][1], mx, my);
                    }
                }
                padfile_ev[i].ab_mvx = -1;
                if (padfile_ev[i].ab_manual) {             /* the stalled phase is over */
                    padfile_ev[i].ab_manual = 0;
                    fprintf(stderr, "  [padfile] frame %llu: auto-battle: the stalled phase ended\n", pf);
                }
                {
                    int hx[6];                          /* SC HP: seat 0 / the first other seat */
                    if (ab_sc_pos(ctx, i, hx)) {
                        /* every seat's SC HP (a 1-on-2 battle went on long after "vs 0": the HP
                         * pair above is seat 0 and the FIRST other seat only); -1 = no seat */
                        int sh[4], tm[4];
                        for (int k = 0; k < 4; k++) {
                            u32 pk = gc_read_u32(ctx, padfile_ev[i].ab_server + 0xE00 + 4 * k);
                            u32 sk = pk >= 0x80000000u ? gc_read_u32(ctx, pk + 0x1C) : 0;
                            sh[k] = sk >= 0x80000000u ? (int)gc_read_u32(ctx, sk + 0x20) : -1;
                            u32 own = sk >= 0x80000000u ? gc_read_u32(ctx, sk + 0x2C) : 0;
                            u32 v = own >= 0x80000000u && own < (GC_RAM_BASE + ctx->ram_size) ? gc_read_u32(ctx, own + 0x48) : 0xFFFFFFFFu;
                            tm[k] = sk >= 0x80000000u ? (int)(v <= 1 ? v : v >> 24) : -1;
                        }
                        fprintf(stderr, "  [padfile] frame %llu: auto-battle phase %u -> %u (own turn %u) hp %d vs %d seats %d/%d/%d/%d teams %d/%d/%d/%d\n",
                                pf, padfile_ev[i].ab_last, ph, turn, hx[0], hx[5], sh[0], sh[1], sh[2], sh[3], tm[0], tm[1], tm[2], tm[3]);
                    }
                    else
                        fprintf(stderr, "  [padfile] frame %llu: auto-battle phase %u -> %u (own turn %u)\n",
                                pf, padfile_ev[i].ab_last, ph, turn);
                }
                padfile_ev[i].ab_last = ph;
                padfile_ev[i].ab_since = rel;
            }
            long long stuck = rel - padfile_ev[i].ab_since;
            int c = (int)(rel % 60), d = (int)((rel / 60) % 4);
            if (padfile_ev[i].ab_ai && padfile_ev[i].ab_manual != 1 && stuck >= 3000 && turn == 1) {
                /* the COM AI stalled on our own turn (Hero ch.19, a 2-on-2: seat 0 never sent
                 * EndPhaseSet while PSO3_AI_Sim_SnapshotBattleState kept running, and the teammate
                 * waited on its own EndPhaseSet reply for 53,000 frames; A/B/Start and a switch to
                 * the scripted human input mid-phase changed nothing). First stall in a phase: take
                 * the seat away for 60 frames (byte +7 = 0) and hand it back, which calls
                 * PSO3_AI_NotifySeat again. Second stall: give up the event (the chapter driver
                 * retries the chapter with another start delay) */
                u32 seat = gc_read_u32(ctx, cl + 0x5C) >> 16, po = gc_read_u32(ctx, 0x804D6C30u + 4 * (seat & 3));
                if (padfile_ev[i].ab_manual == 2) {
                    fprintf(stderr, "  [padfile] frame %llu: auto-battle: COM AI stalled for good in phase %u - giving up\n",
                            pf, ph);
                    padfile_ev[i].ab_stale = cl;
                    padfile_ev[i].hold = (u32)rel;
                    continue;
                }
                if (po >= 0x80000000u)
                    gc_write_u32(ctx, po + 0x3C, gc_read_u32(ctx, po + 0x3C) & ~0xFFu);
                padfile_ev[i].ab_manual = 1;
                padfile_ev[i].ab_since = rel; stuck = 0;
                fprintf(stderr, "  [padfile] frame %llu: auto-battle: COM AI stalled in phase %u - seat %u taken away for 60 frames\n",
                        pf, ph, seat);
            }
            if (padfile_ev[i].ab_manual == 1) {           /* seat off: no input; re-hand after 60 frames */
                if (stuck >= 60) {
                    padfile_ev[i].ab_manual = 2;
                    padfile_ev[i].ab_since = rel;
                }
                continue;
            }
            if (padfile_ev[i].ab_ai) {                  /* the AI plays: no input, except A on a long stall */
                if (stuck >= 1800 && c >= 30 && c < 36) btn |= 0x0100;
                continue;
            }
            if (ph == 5 && turn == 1 && stuck < 900) {
                /* MOVE towards the enemy story character (session 27: in Hero ch.6 the fixed
                 * direction cycle never closed a 4-row gap, so attacks only ever hit summoned
                 * creatures - a 28-round stalemate). The grid maps stick directions to board
                 * directions through the camera yaw (PSO3_Battle_GetCameraFacingPreset,
                 * 4 quadrants), so the mapping is LEARNED from each confirmed move: prefer a
                 * known direction that shortens the Manhattan distance, then untried ones. */
                c = (int)(stuck % 60);
                int ord[4] = { 0, 1, 2, 3 }, n = 0;
                if (ab_sc_pos(ctx, i, sc)) {
                    int dist = abs(sc[3] - sc[1]) + abs(sc[4] - sc[2]);
                    if (stuck == 0) {
                        padfile_ev[i].ab_mvx = sc[1]; padfile_ev[i].ab_mvy = sc[2];
                        fprintf(stderr, "  [padfile] frame %llu: auto-battle MOVE: own SC (%d,%d) hp %d, enemy SC (%d,%d) hp %d, known dirs 0x%X\n",
                                pf, sc[1], sc[2], sc[0], sc[3], sc[4], sc[5], (unsigned)padfile_ev[i].ab_known);
                    }
                    for (int k = 0; k < 4; k++)                           /* known, closer */
                        if ((padfile_ev[i].ab_known >> k & 1) &&
                            abs(sc[3] - sc[1] - padfile_ev[i].ab_map[k][0]) +
                            abs(sc[4] - sc[2] - padfile_ev[i].ab_map[k][1]) < dist) ord[n++] = k;
                    for (int k = 0; k < 4; k++)                           /* untried */
                        if (!(padfile_ev[i].ab_known >> k & 1)) ord[n++] = k;
                    for (int k = 0; k < 4 && n < 4; k++) {                /* the rest */
                        int seen = 0;
                        for (int j = 0; j < n; j++) seen |= ord[j] == k;
                        if (!seen) ord[n++] = k;
                    }
                }
                /* the first 60 frames only open the grid (A at c 5): a stick push in that
                 * cycle arrives before the grid is ready and was lost, so the first-choice
                 * direction was never tried (runs ch6v2-v4) */
                d = ord[(int)(((stuck < 60 ? 0 : stuck - 60) / 60) % 4)];
                if (stuck < 60) { if (c >= 5 && c < 11) btn |= 0x0100; continue; }
                if (c == 20) padfile_ev[i].ab_lastdir = d;
            }
            if (stuck >= 1800) {
                if (c >= 5 && c < 11) btn |= 0x0200;                 /* B */
                if (c >= 20 && c < 32) padfile_sx = 110;              /* stick right */
                if (c >= 45 && c < 51) btn |= 0x0100;                 /* A */
            } else if ((ph == 5 && turn == 1) || stuck >= 900) {
                if (c >= 5 && c < 11) btn |= 0x0100;                  /* A: open the grid */
                if (c >= 20 && c < 32) { padfile_sx = dir[d][0]; padfile_sy = dir[d][1]; }
                if (c >= 45 && c < 51) btn |= 0x0100;                 /* A: confirm the cell */
            } else if (c >= 30 && c < 36) {
                btn |= 0x0100;
            }
            continue;
        }
        if (padfile_ev[i].go && rel >= 0 && rel < (long long)padfile_ev[i].hold) {
            u32 pl = gc_read_u32(ctx, 0x804A2D78u);
            if (!pl) continue;
            u32 bx = gc_read_u32(ctx, pl + 0x38), bz = gc_read_u32(ctx, pl + 0x40);
            float px, pz;
            memcpy(&px, &bx, 4); memcpy(&pz, &bz, 4);
            float dx = padfile_ev[i].gx - px, dz = padfile_ev[i].gz - pz;
            if (dx * dx + dz * dz < 64.0f) {       /* arrived: finish this event */
                fprintf(stderr, "  [padfile] frame %llu: go-to (%.0f, %.0f) reached at (%.1f, %.1f)\n",
                        pf, padfile_ev[i].gx, padfile_ev[i].gz, px, pz);
                padfile_ev[i].hold = (u32)rel;
                continue;
            }
            /* obstacle handling (no map knowledge): every 30 frames check the
             * progress; when stuck, walk a detour heading for 120 frames,
             * alternating +45, -45, +90, -90, ... degrees off the direct line */
            if (rel % 30 == 0) {
                float mdx = px - padfile_ev[i].cx, mdz = pz - padfile_ev[i].cz;
                /* stationary (< 0.25 units in 30 frames): if a quest message is waiting
                 * for A (a TQuestThread in state 4), the player is held by a running
                 * conversation - tap A instead of detouring. Otherwise it may be a wall
                 * (detour below) or a timed cutscene; either way the stationary time
                 * does not count toward max frames (capped). Session 27: the chief's
                 * talk outlasted its fixed taps; a blind "stationary -> A" rule looped
                 * by re-talking to an NPC the player was pressed against. */
                if (rel > 0 && mdx * mdx + mdz * mdz < 0.0625f && padfile_ev[i].frozen_taps < 300 &&
                    quest_message_waiting(ctx)) {
                    padfile_ev[i].frozen_taps++;
                    padfile_ev[i].hold += 30;          /* time held by a message does not count */
                    fprintf(stderr, "  [padfile] frame %llu: go-to held by a message at (%.1f, %.1f), tap A #%d\n",
                            pf, px, pz, padfile_ev[i].frozen_taps);
                    padfile_ev[i].cx = px; padfile_ev[i].cz = pz;
                    btn |= 0x0100;
                    continue;
                }
                if (rel > 0 && padfile_ev[i].detour_left <= 0 && mdx * mdx + mdz * mdz < 9.0f) {
                    padfile_ev[i].stuck++;
                    padfile_ev[i].detour_left = 120;
                    fprintf(stderr, "  [padfile] frame %llu: go-to stuck at (%.1f, %.1f), detour #%d\n",
                            pf, px, pz, padfile_ev[i].stuck);
                }
                padfile_ev[i].cx = px; padfile_ev[i].cz = pz;
            }
            u32 cam = gc_read_u32(ctx, 0x8057C168u);
            s32 yaw = cam ? (s32)gc_read_u32(ctx, cam + 0x94) : 0;
            double want = atan2((double)dx, (double)dz);                  /* world angle */
            if (padfile_ev[i].detour_left > 0) {
                int k = padfile_ev[i].stuck;              /* 1,2,3,4,... -> +45,-45,+90,-90,... */
                int mag = (k + 1) / 2 > 4 ? 4 : (k + 1) / 2;
                want += (k & 1 ? 1.0 : -1.0) * mag * 0.7853981633974483;
                padfile_ev[i].detour_left--;
            }
            double s_ang = want - (double)yaw * (6.283185307179586 / 65536.0);
            padfile_sx = (int)lrint(127.0 * sin(s_ang));
            padfile_sy = (int)lrint(-127.0 * cos(s_ang));    /* y is negated by the pad layer */
            if (rel % 60 == 0)
                fprintf(stderr, "  [padfile] frame %llu: go-to (%.0f, %.0f) from (%.1f, %.1f) yaw 0x%04X stick %d,%d\n",
                        pf, padfile_ev[i].gx, padfile_ev[i].gz, px, pz, (unsigned)yaw & 0xFFFF,
                        padfile_sx, padfile_sy);
            continue;
        }
        if (rel >= 0 && rel < (long long)padfile_ev[i].hold) {
            btn |= (int)padfile_ev[i].btn;
            if (padfile_ev[i].sx || padfile_ev[i].sy) {
                padfile_sx = padfile_ev[i].sx;
                padfile_sy = padfile_ev[i].sy;
            }
            if (padfile_ev[i].csx || padfile_ev[i].csy) {
                padfile_csx = padfile_ev[i].csx;
                padfile_csy = padfile_ev[i].csy;
            }
        }
    }
    return btn;
}

/* opt-in bring-up aid: PSO_AUDIO_STUB=1 skips the game's audio init entirely */
static int audio_stub_enabled(void) {
    static int v = -1;
    if (v < 0) {
        const char* e = getenv("PSO_AUDIO_STUB");
        v = (e && e[0] && e[0] != '0') ? 1 : 0;
    }
    return v;
}

/* opt-in bring-up aid: PSO_DVD_READY=1 reports an idle, error-free DVD drive */
static int dvd_ready_enabled(void) {
    static int v = -1;
    if (v < 0) {
        const char* e = getenv("PSO_DVD_READY");
        v = (e && e[0] && e[0] != '0') ? 1 : 0;
    }
    return v;
}

static const char* gc_str(CPUState* ctx, u32 addr) {
    static char buf[256];
    if (addr < GC_RAM_BASE || (u64)(addr - GC_RAM_BASE) >= ctx->ram_size)
        return "<bad string ptr>";
    const u8* p = ctx->ram + (addr - GC_RAM_BASE);
    size_t i = 0;
    while (i < sizeof(buf) - 1 && (u64)(addr - GC_RAM_BASE) + i < ctx->ram_size && p[i])
        buf[i] = (char)p[i], i++;
    buf[i] = 0;
    return buf;
}

/* ---- opt-in host ADXF (PSO_HOST_FILES=<dir>) --------------------------------
 * CRI ADXF is the game's file API (the game-side file server
 * PSO3_FileServer_AsyncReadUpdate 0x8004DBB0 and PSO3_ADXF_RegisterFile
 * 0x8004DAD4 sit on it). CRI is port-replace, so serve its entry points from a
 * host directory of extracted disc files: reads complete instantly.
 * Handles are real slots of CRI's own ADXF handle pool (0x80530588, 16 x 0x38
 * bytes), not opaque tokens: CRI code reads handle fields directly - e.g.
 * ADXF_GetPtStat polls the status byte at handle+1 while a partition (AFS
 * header) loads, and a token there read 0 forever, which left the one
 * in-flight partition load stuck and refused every later one ("multi load
 * partition"). adxf_mirror() keeps the fields CRI reads in guest memory:
 * +0 in use, +1 status, +0xC size in sectors, +0x10 size in bytes. */
#define ADXF_MAX 16
#define ADXF_POOL 0x80530588u
#define ADXF_SLOT 0x38u
#define ADXF_STAT_STOP 1u
#define ADXF_STAT_READEND 3u
typedef struct { FILE* f; u32 base; u32 size; u32 pos_sct; u32 stat; } HostAdxf;
static HostAdxf host_adxf[ADXF_MAX];

static void adxf_mirror(CPUState* ctx, u32 i) {
    u8* p = ctx->ram + (ADXF_POOL + i * ADXF_SLOT - GC_RAM_BASE);
    HostAdxf* a = &host_adxf[i];
    if (!a->f) { memset(p, 0, ADXF_SLOT); return; }
    u32 nsct = (a->size + 0x7FFu) >> 11, nbyte = a->size;
    p[0] = 1;
    p[1] = (u8)a->stat;
    p[0xC] = (u8)(nsct >> 24); p[0xD] = (u8)(nsct >> 16); p[0xE] = (u8)(nsct >> 8); p[0xF] = (u8)nsct;
    p[0x10] = (u8)(nbyte >> 24); p[0x11] = (u8)(nbyte >> 16); p[0x12] = (u8)(nbyte >> 8); p[0x13] = (u8)nbyte;
}

/* PSO_HOST_DISC=<PSO_EP3.gcm> serves files straight from the player's own disc
 * image through its FST (no extraction, no shipped assets); PSO_HOST_FILES=<dir>
 * serves them from a directory of extracted files instead. */
static FILE* host_disc;
static void* host_nod_disc;                 /* libnod handle (player build), see launcher_boot.h */
bool host_disc_read(u64 off, void* dst, size_t n);
static void mods_load(void);                /* the mod overlay, below */
static u8* host_fst;
static u32 host_fst_n;

static u32 be32(const u8* p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }

static const char* host_files_dir(void) {
    static const char* v = (const char*)1;
    if (v == (const char*)1) {
        const char* e = getenv("PSO_HOST_FILES");
        v = (e && e[0]) ? e : NULL;
        const char* d = getenv("PSO_HOST_DISC");
        if (d && d[0]) {
            u8 hdr[8];
            int ok = 0;
            if (getenv("PSO_DISC_NOD") && g_pso_disc_api.open) {
                /* player build: libnod reads the image (any container format); host_disc is only a non-NULL
                 * sentinel - every disc byte goes through host_disc_read */
                host_nod_disc = g_pso_disc_api.open(d);
#ifdef _WIN32
                if (host_nod_disc) host_disc = fopen("NUL", "rb");
#else
                if (host_nod_disc) host_disc = fopen("/dev/null", "rb");   /* Linux has no NUL device: that left it NULL */
#endif
                ok = host_nod_disc && g_pso_disc_api.read(host_nod_disc, 0x424, hdr, 8);
            } else {
                host_disc = fopen(d, "rb");
                ok = host_disc && fseek(host_disc, 0x424, SEEK_SET) == 0 && fread(hdr, 1, 8, host_disc) == 8;
            }
            if (ok) {
                u32 fo = be32(hdr), fs = be32(hdr + 4);
                host_fst = (u8*)malloc(fs);
                if (host_fst && host_disc_read(fo, host_fst, fs)) {
                    host_fst_n = be32(host_fst + 8);
                    printf("  [file] disc %s: FST %u entries\n", d, host_fst_n);
                    if (!v) v = d;
                    mods_load();
                }
            } else printf("  [file] cannot open disc %s\n", d);
        }
    }
    return v;
}

/* ---- verified ZIP mod overlay -----------------------------------------------
 * pso_gfx.dll verifies the catalog and serves enabled packs through pso_mod_api_v1.
 * ZIPs are ordered by filename; later packs win basename matches. Loose directory
 * overlays are retired. See launcher/MODPACKS.md for metadata and online policy.
 * Every reader (CRI ADXF, the AFS partitions, music, SOUND.BIN, movies) finds
 * files through host_fst_find and reads through host_disc_read, so overlay files are given
 * "virtual" disc offsets above the image (MOD_VBASE) and need no other special case.
 * Save states keep open file handles by offset: resume one with the same mods it was made with. */
#define MOD_VBASE 0x60000000u               /* the disc image is 0x57058000 bytes */
typedef struct { char rel[200]; char path[400]; u32 voff, len; FILE* f; u8* mem; unsigned pack_id; int local; } ModFile;   /* mem: built in memory (canonical rewrite) */
static ModFile* mod_files;
static u32 mod_count, mod_cap, mod_seen, mod_next = MOD_VBASE;
#ifdef _WIN32
#include <windows.h>
#endif
/* (on Linux runtime/host_posix.h supplies CRITICAL_SECTION, _stricmp and InterlockedOr: the overlay is shared code) */
static CRITICAL_SECTION disc_cs;            /* host_disc_read is also called from the audio thread */
static int disc_cs_ready;

static void mod_add(const char* rel, const char* path, u32 len) {
    ModFile* m = NULL;
    mod_seen++;
    for (u32 i = 0; i < mod_count; i++)
        if (_stricmp(mod_files[i].rel, rel) == 0) { m = &mod_files[i]; break; }   /* a later mod wins */
    if ((u64)mod_next + len + 0x800u > 0xFFFFFFFFull) {
        printf("  [mods] %s: no room left in the overlay address space - ignored\n", path);
        return;
    }
    if (!m) {
        if (mod_count == mod_cap) {
            mod_cap = mod_cap ? mod_cap * 2 : 64;
            mod_files = (ModFile*)realloc(mod_files, mod_cap * sizeof(ModFile));
        }
        m = &mod_files[mod_count++];
    }
    memset(m, 0, sizeof *m);
    snprintf(m->rel, sizeof m->rel, "%s", rel);
    snprintf(m->path, sizeof m->path, "%s", path);
    m->voff = mod_next;
    m->len = len;
    mod_next = (mod_next + len + 0x7FFu) & ~0x7FFu;
}

static int mods_online, mods_clean_boot, mods_restart, mods_wait_manifest, mods_wait_keys;
static unsigned long long mods_manifest_hash;
static volatile LONG mods_dirty;
int host_mods_restart_requested(void) { return mods_restart; }
static void mods_load(void) {
    InitializeCriticalSection(&disc_cs);disc_cs_ready=1;
    const char* id=getenv("PSO_DISC_ID");
    const char* clean=getenv("PSO_MODS_CLEAN_BOOT");mods_clean_boot=clean && clean[0]=='1';mods_online=mods_clean_boot;
    /* test aid: a replay resumes from a save state, after the boot-time reads that mark gameplay mod data as used */
    if(getenv("PSO_TEST_MODS_DIRTY") && !mods_clean_boot)mods_dirty=1;
    if(g_pso_mod_api.init)g_pso_mod_api.init(id && strlen(id)>=4 ? (id[3]=='P'?"pal":id[3]=='E'?"usa":"japan") : "pal");
}
static void mods_set_online(int value) {
    mods_online=value;
    if(g_pso_mod_api.online)g_pso_mod_api.online(value);
}
int host_mods_online_connect(void) {
    if(mods_dirty & 1){printf("  [mods] offline file data was used; restarting in clean online mode\n");mods_restart=2;return 0;}
    mods_set_online(1);
    return 1;
}
/* 1 when going online needs Caelum's clean online restart: gameplay mod data was read offline */
static int mods_online_needs_restart(void) { return !mods_online && mods_dirty != 0; }
static void mods_request_clean_restart(void) { mods_restart = 2; }
/* going online while no gameplay mod data has been read yet: online mode at once, so the online scene loads the disc's
 * own files (the card table, for one, is first read there) and no restart is needed */
static void mods_online_before_load(void) {
    if (mods_online || mods_dirty) return;
    printf("  [mods] online requested before any gameplay mod data was read: online mode now, no restart needed\n");
    mods_set_online(1);
}
/* The title has no gameplay consumers. Keep the current gameplay-data context there instead of cold-booting.
 * Scene 18 still saves/tears down the online scene, so leave its pack files available until scene 2. At the title,
 * online(2) ends the grant and wipes encrypted keys while keeping offline gameplay packs excluded. Retain dirty
 * bits: entering offline play or changing server gameplay data still needs the existing clean-context safeguard
 * (figure/card alias rules, among others, are process-lifetime caches). Do not clear them merely to suppress a reset.
 */
static void mods_scene_poll(u32 scene) {
    static u32 previous = ~0u;
    if (scene == 15 && !mods_online) {
        /* test aid: PSO_TEST_MODS_OFFLINE=1 keeps local gameplay packs in use in the online scene (a save state of an
         * online menu, run with no server: the deck editor's list of all 24 characters, story_char.h) */
        if (getenv("PSO_TEST_MODS_OFFLINE")) { previous = scene; return; }
        if (mods_dirty) mods_restart = 2;
        else mods_set_online(1);
    } else if (scene == 14) {
        if (mods_clean_boot || (mods_dirty & 2)) mods_restart = 1;
        else mods_set_online(0);
    } else if (scene == 2 && previous != scene) {
        mods_wait_manifest = mods_wait_keys = 0;
        if (mods_online || mods_clean_boot || (mods_dirty & 2)) {
            if (g_pso_mod_api.online) g_pso_mod_api.online(2);
        } else mods_set_online(0);
    }
    previous = scene;
}
static int modpack_find(const char* name,u32* off,u32* len) {
    unsigned id=0,size=0;
    if(!g_pso_mod_api.lookup || !g_pso_mod_api.lookup(name,&id,&size))return 0;
    EnterCriticalSection(&disc_cs);
    for(u32 i=0;i<mod_count;++i)if(mod_files[i].pack_id==id){*off=mod_files[i].voff;*len=size;LeaveCriticalSection(&disc_cs);return 1;}
    if((u64)mod_next+size+0x800u>0xFFFFFFFFull){LeaveCriticalSection(&disc_cs);return 0;}
    if(mod_count==mod_cap){unsigned cap=mod_cap?mod_cap*2:64;ModFile* p=(ModFile*)realloc(mod_files,cap*sizeof(ModFile));if(!p){LeaveCriticalSection(&disc_cs);return 0;}mod_files=p;mod_cap=cap;}
    ModFile* m=&mod_files[mod_count++];memset(m,0,sizeof *m);m->pack_id=id;m->local=1;
    snprintf(m->rel,sizeof m->rel,"%s",name);m->voff=mod_next;m->len=size;
    mod_next=(mod_next+size+0x7ffu)&~0x7ffu;
    printf("  [mods] %s <- verified ZIP file %u (%u bytes)\n",name,id,size);
    *off=m->voff;*len=size;LeaveCriticalSection(&disc_cs);return 1;
}

/* Mod Testing mode (launcher Mods > Testing..., ini [mods] testing=1; launcher_boot.c sets PSO_MOD_TESTING=1 and points
 * the memory cards at a throwaway copy): no network at all (net_socket.c / net_dns.c ask this), and every card in the
 * collection the first time the player is in the offline story city (story_service). */
int host_mod_testing(void) {
    static int on = -1;
    if (on < 0) { const char* e = getenv("PSO_MOD_TESTING"); on = e && e[0] == '1'; }
    return on;
}

/* The way online: the connection agreement's OK (scene 10) calls PSO3_Scene_Request(15) (TAdConnectAgreementGC_OnAccept
 * 802FBD58, seen on the online_mod_test recording). When gameplay mods were used offline (Caelum then restarts in its
 * clean online mode) or Mod Testing is on, that request is dropped and the agreement is declined instead, the game's
 * own way back (TAdConnectAgreementGC_OnDecline 802FBD38 = PSO3_Scene_SetSubMode0B 8014A69C), and the overlay asks
 * (pso_overlay.cpp notice): 1 = online needs the restart (OK restarts, Cancel stays offline where Decline leads), 2 =
 * online is off in Mod Testing mode (OK). Without a renderer DLL that has the notice, the old behaviour stands (scene
 * 15, then straight to the restart). Returns true when Scene_Request is skipped: the caller's volatile registers may
 * change as for any call, LR is kept for the return. */
static int online_notice;   /* the notice on screen: 0 none, 1 restart, 2 testing */
static bool online_request_hook(CPUState* ctx) {
    if (ctx->gpr[3] != 0xFu) return false;
    const int kind = host_mod_testing() ? 2 : mods_online_needs_restart() ? 1 : 0;
    if (!kind) {   /* no gameplay mod data used yet: online now, before the online scene reads any file */
        mods_online_before_load();
        return false;
    }
    if (online_notice || !hostgfx_notice(kind)) return false;
    online_notice = kind;
    const u32 lr = ctx->lr;
    host_guest_call(ctx, 0x8014A69Cu, 0, NULL);   /* PSO3_Scene_SetSubMode0B: the agreement's Decline */
    ctx->lr = lr;
    printf("  [mods] online requested: %s; declined the agreement, asking first\n",
           kind == 2 ? "Mod Testing mode is on" : "gameplay mods were used offline");
    fflush(stdout);
    return true;
}
static void online_notice_poll(void) {
    if (!online_notice) return;
    const int answer = hostgfx_notice_result();
    if (answer < 0) return;
    if (online_notice == 1 && answer == 1) {
        printf("  [mods] OK: restarting in clean online mode\n");
        mods_request_clean_restart();
    } else {
        printf("  [mods] %s: staying on the title\n", online_notice == 2 ? "Mod Testing mode" : "Cancel");
    }
    fflush(stdout);
    online_notice = 0;
}

/* The overlay menu's Quit Game saves first (user 2026-11-18). The game's own quit is the main menu's quit window,
 * PSO3_TWindowSubGameEnd (Update 0x801793A8): its Yes (state 1) creates the task TTask80438f98 (Ctor 0x8004BD2C,
 * parent r13-0x5074, callback PSO3_TWindowSubGameEnd_DoQuitGame 0x80179040), applies the window preset for the player
 * (PSO3_Window_ApplyPreset_ThunkK 0x801552C4), disconnects (PSO3_Net_Snd05_Disconnect_Thunk 0x80098958, nothing
 * offline) and sets its once-guard r13-0x4F60. DoQuitGame runs PSO3_Save_WriteAll 0x80117670 (builds the save file),
 * sets the exit reason (0x1A online, 9 offline) and requests scene 18, whose tick (0x801BED84) runs the memory card
 * writes (PSO3_MemCard_OpStateMachine 0x8011A13C) and then leaves for the title. Here the same four steps run when
 * the player could reach that window right now: the main menu would open on Start (the checks of
 * PSO3_TWindowMainMenu_SelectEntryForBattle 0x80158074 for the local player's TWindowCtrlPlayer, r13-0x4FC8 +0x4C +
 * slot*4) and no menu window of it is open. Otherwise the overlay says why the game cannot save now and offers to quit
 * without saving. The overlay closes Caelum once the game has left scene 18 (saving done). Called at every PADRead
 * (game thread, start of a scene tick); every register is kept, as PADRead goes on with its own arguments. */
static int quit_save_state;   /* 0 idle, 1 saving (waiting for scene 18 to start and end), 2 saved */
static int quit_save_seen18;
static char quit_save_why[160];   /* the window state the check saw (log) */
static int quit_save_check(CPUState* ctx) {
    enum { R13 = 0x80581F20u };
    const u32 scene = gc_read_u32(ctx, 0x80496520u);
    const u32 requested = gc_read_u32(ctx, 0x80496524u), pending = gc_read_u32(ctx, 0x80496530u);
    snprintf(quit_save_why, sizeof quit_save_why, "session mode %u, save buffers %08X %08X %08X",
             gc_read_u32(ctx, 0x8057A740u), gc_read_u32(ctx, R13 - 0x5410u), gc_read_u32(ctx, R13 - 0x540Cu),
             gc_read_u32(ctx, R13 - 0x5418u));
    if (scene == 18 || (pending && requested == 18)) return HOSTGFX_QUIT_SAVING;   /* the game's own quit is saving */
    if (host_mod_testing()) return HOSTGFX_QUIT_NOW;          /* saves go to a throwaway card copy (launcher_boot.c) */
    if (hostgfx_tape_recording() || hostgfx_tape_replaying()) return HOSTGFX_QUIT_NOW;   /* no unrecorded game calls */
    if (scene <= 3) return HOSTGFX_QUIT_NOW;                   /* logo, title, language load: nothing to save yet */
    if ((scene == 9 || scene == 10) && !gc_read_u32(ctx, 0x8057A740u))
        return HOSTGFX_QUIT_NOW;   /* the title's own screens (Press Start, the demo loop; session mode 0), also where
                                      the game's own quit leads; its Options and other menus (modes 3, 9) ask first */
    if (scene != 14 && scene != 15) return HOSTGFX_QUIT_NO_PLACE;
    if (pending) return HOSTGFX_QUIT_NO_BUSY;                  /* a scene change is under way */
    if (host_guest_call(ctx, 0x8022CDD4u, 0, NULL)) return HOSTGFX_QUIT_NO_BATTLE;   /* PSO3_Scene_IsInBattleStage */
    if (host_guest_call(ctx, 0x8022B308u, 0, NULL)) return HOSTGFX_QUIT_NOW;   /* PSO3_Battle_IsScene0EAnd440CIs1:
                                                     the game's quit reloads the save there (DoQuitGame), keeps nothing */
    if (!gc_read_u32(ctx, R13 - 0x5410u) || !gc_read_u32(ctx, R13 - 0x540Cu) || !gc_read_u32(ctx, R13 - 0x5418u))
        return HOSTGFX_QUIT_NO_PLACE;                          /* Save_WriteAll would write nothing */
    const u32 slot = gc_read_u32(ctx, R13 - 0x5BB8u), wctrl = gc_read_u32(ctx, R13 - 0x4FC8u);
    const u32 cp = wctrl && slot < 12 ? gc_read_u32(ctx, wctrl + 0x4C + slot * 4) : 0;
    const u32 menu = cp ? gc_read_u32(ctx, cp + 0x24) : 0;
    if (!menu) return HOSTGFX_QUIT_NO_PLACE;
    const u32 ctrl_flags = (gc_read_u32(ctx, cp + 0x1C) >> 16);
    snprintf(quit_save_why, sizeof quit_save_why, "player %u flags %X, menu flags %X page %u window %08X, window ctrl flags %X",
             slot, ctrl_flags, gc_read_u32(ctx, menu + 0x58), gc_read_u32(ctx, menu + 0x5C) >> 16,
             gc_read_u32(ctx, menu + 0x20),
             gc_read_u32(ctx, wctrl + 0x1C) >> 16);
    if (ctrl_flags & 3) return HOSTGFX_QUIT_NO_MENU;           /* SelectEntryForBattle: Start closes, never opens */
    if (!host_guest_call(ctx, 0x802EA3A4u, 1, &slot)) return HOSTGFX_QUIT_NO_BUSY;   /* GetIfNotInBattle: no player
                                                     object yet (joining a lobby, loading); battles were caught above */
    if (gc_read_u32(ctx, menu + 0x20)) return HOSTGFX_QUIT_NO_MENU;   /* one of its windows is open (options, ...) */
    if ((gc_read_u32(ctx, menu + 0x58) & 1) && (gc_read_u32(ctx, menu + 0x5C) >> 16))
        return HOSTGFX_QUIT_NO_MENU;   /* open on one of its inner pages (Chat, ...): +0x5C, 0 = the first page
                                          (PSO3_TWindowMainMenu_BuildMenuWithCursor 0x80169B18), which has Quit Game */
    if (!(gc_read_u32(ctx, menu + 0x58) & 1) && ((gc_read_u32(ctx, wctrl + 0x1C) >> 16) & 0x20))
        return HOSTGFX_QUIT_NO_MENU;                           /* closed, and PSO3_Object_GetBit1cC keeps it closed */
    return -1;                                                 /* the game's quit window is reachable: save */
}
static void quit_save_poll(CPUState* ctx) {
    if (quit_save_state == 1) {
        const u32 scene = gc_read_u32(ctx, 0x80496520u);
        if (scene == 18) quit_save_seen18 = 1;
        else if (quit_save_seen18 && !gc_read_u32(ctx, 0x80581F20u - 0x53F8u)) {   /* MemCard_OpStateMachine idle */
            quit_save_state = 2;
            printf("  [quit] the game has saved (scene 18 ended, now scene %u): closing\n", scene);
            fflush(stdout);
            hostgfx_quit_answer(HOSTGFX_QUIT_SAVED);
        }
        return;
    }
    if (quit_save_state || !hostgfx_quit_poll()) return;
    u32 gpr[32]; f64 fpr[32], ps1[32];
    const u32 lr = ctx->lr, ctr = ctx->ctr, cr = ctx->cr, xer = ctx->xer;
    memcpy(gpr, ctx->gpr, sizeof gpr); memcpy(fpr, ctx->fpr, sizeof fpr); memcpy(ps1, ctx->ps1, sizeof ps1);
    quit_save_why[0] = 0;
    int answer = quit_save_check(ctx);
    if (answer < 0) {
        enum { R13 = 0x80581F20u };
        const u32 slot = gc_read_u32(ctx, R13 - 0x5BB8u);
        const u32 size = 0x28;
        const u32 task = host_guest_call(ctx, 0x80134514u, 1, &size);   /* PSO3_Heap_Alloc */
        if (task) {
            const u32 args[3] = { task, gc_read_u32(ctx, R13 - 0x5074u), 0x80179040u };
            host_guest_call(ctx, 0x8004BD2Cu, 3, args);        /* TTask80438f98_Ctor(task, parent, DoQuitGame) */
            host_guest_call(ctx, 0x801552C4u, 1, &slot);       /* PSO3_Window_ApplyPreset_ThunkK(player) */
            host_guest_call(ctx, 0x80098958u, 0, NULL);        /* PSO3_Net_Snd05_Disconnect_Thunk */
            gc_write_u32(ctx, R13 - 0x4F60u, 1);
            answer = HOSTGFX_QUIT_SAVING;
        } else {
            answer = HOSTGFX_QUIT_NO_BUSY;
        }
    }
    memcpy(ctx->gpr, gpr, sizeof gpr); memcpy(ctx->fpr, fpr, sizeof fpr); memcpy(ctx->ps1, ps1, sizeof ps1);
    ctx->lr = lr; ctx->ctr = ctr; ctx->cr = cr; ctx->xer = xer;
    if (answer == HOSTGFX_QUIT_SAVING) { quit_save_state = 1; quit_save_seen18 = gc_read_u32(ctx, 0x80496520u) == 18; }
    printf("  [quit] overlay Quit Game: %s (scene %u)\n",
           answer == HOSTGFX_QUIT_NOW ? "nothing to save, quitting" : answer == HOSTGFX_QUIT_SAVING ? "the game saves first" :
           answer == HOSTGFX_QUIT_NO_BATTLE ? "cannot save during a battle" : answer == HOSTGFX_QUIT_NO_MENU ?
           "cannot save while a game menu or message is open" : answer == HOSTGFX_QUIT_NO_BUSY ? "cannot save while loading" :
           "cannot save here", gc_read_u32(ctx, 0x80496520u));
    if (quit_save_why[0]) printf("  [quit] %s\n", quit_save_why);
    fflush(stdout);
    hostgfx_quit_answer(answer);
}

/* Handle the negotiated extension before the guest's unknown-command table. */
void port_Net_Snd9E_LoginWithName(CPUState* ctx);
void port_NetRcv_02_ServerInitAndLogin(CPUState* ctx);
static bool voice_protocol_call(CPUState* ctx, u32 address);   /* voice_host.h: Caelum voice chat */
static bool cext_protocol_call(CPUState* ctx, u32 address);    /* caelum_ext.h: server extension channel */
static void cext_mods_ready(void);
static bool cscene_call(CPUState* ctx, u32 address);           /* caelum_scene.h: extension objects and music */
static void cscene_tick(CPUState* ctx);
/* The client's answer to the server's mod list (manifest) or keys (flag 5): ok 2 (manifest only) sends the key request
 * (F2 flag 4); 1 sends "ready" (flag 2); anything else "refused" (flag 3) and leaves online the game's way. self: the
 * protocol object. Shared by the F2 handler and the in-game dialog's poll (mods_async_*). */
static void mods_answer(CPUState* ctx,u32 self,int ok,int from_manifest) {
    /* server modpacks (pso_ep3_server_modpacks.md): send the key request as F2 flag 4, answer comes as flag 5 */
    if(from_manifest && ok==2) {
        unsigned char request[640];
        const unsigned n=g_pso_mod_api.key_request?g_pso_mod_api.key_request(request,sizeof request):0;
        if(n) {
            const unsigned size=(4+n+3)&~3u;
            const u32 sp=port_frame_enter(ctx,0x300),out=sp+8;
            g_w8(ctx,out,0xF2);g_w8(ctx,out+1,4);g_w8(ctx,out+2,size&0xFF);g_w8(ctx,out+3,size>>8);
            for(unsigned i=0;i<size-4;++i)g_w8(ctx,out+4+i,i<n?request[i]:0);
            guest_call(ctx,g_u32(ctx,g_u32(ctx,self+0x18)+0x28),self,out,size);
            port_frame_leave(ctx,0x300);
            mods_wait_manifest=0;mods_wait_keys=1;
            printf("  [mods] server modpacks: asked the server for their keys\n");fflush(stdout);
            return;
        }
        ok=0;
    }
    if(ok!=1)ok=0;
    mods_wait_manifest=0;mods_wait_keys=0;
    if(ok)cext_mods_ready();   /* the server takes Caelum commands from now on: HELLO goes out at the next update */
    const u32 sp=port_frame_enter(ctx,0x20),out=sp+8;
    g_w8(ctx,out,0xF2);g_w8(ctx,out+1,ok?2:3);g_w8(ctx,out+2,4);g_w8(ctx,out+3,0);
    guest_call(ctx,g_u32(ctx,g_u32(ctx,self+0x18)+0x28),self,out,4);
    port_frame_leave(ctx,0x20);
    if(!ok) {
        guest_call(ctx,g_u32(ctx,g_u32(ctx,self+0x18)+0x1C),self);
        mods_set_online(0);
        /* leave online the game's way (port/net/online2.c): scene 18 saves and then starts the scene named by the
           exit reason (PSO3_Global_Reset66520 copies 0x80496528 into the next scene). Going online set it to 15, so
           scene 18 alone reconnected and the server asked again; 2 is the title, as the game's own exit sets. */
        guest_call(ctx,0x8000E9E8u,2);  /* PSO3_ExitReason_Set */
        guest_call(ctx,0x8000EA98u,18); /* PSO3_Scene_Request */
    }
}
/* The in-game modpack dialog (pso_mod_api.h g_pso_mod_manifest_poll; user 2026-11-17): the mod list's answer waits
 * for the player. Meanwhile the protocol's per-frame update is held, so no further server data is handled (the server
 * sends nothing until it gets the answer) while the game and the menu box keep running. */
static int mods_async_pending;
static unsigned long long mods_async_hash;
static bool mods_protocol_call(CPUState* ctx,u32 address) {
    if(address==0x800F8FB0u && mods_async_pending) mods_async_pending=0;   /* the connection went away meanwhile */
    if(address==0x800F8F10u && mods_async_pending && g_pso_mod_manifest_poll) {   /* PSO3_TProtocol_Update, per frame */
        const int r=g_pso_mod_manifest_poll();
        if(r!=3) {
            mods_async_pending=0;
            if(r==1 || r==2)mods_manifest_hash=mods_async_hash;
            printf("  [mods] server modpack question answered: %s\n",r==1?"ready":r==2?"keys needed":"refused");fflush(stdout);
            mods_answer(ctx,ctx->gpr[3],r,1);
        }
        ctx->pc=ctx->lr&~3u;return true;   /* this frame's update waits; the next one runs as usual */
    }
    if(cext_protocol_call(ctx,address)) return true;   /* F2 flags 0x20-0x2F never reach the catch-all below */
    if(voice_protocol_call(ctx,address)) return true;
    if(address==0x800F8070u) {
        const u32 pkt=ctx->gpr[4],self=ctx->gpr[3];
        if(mods_wait_manifest && (mods_dirty & 2) && pkt>=GC_RAM_BASE && (u64)pkt+4<=GC_RAM_BASE+ctx->ram_size && g_u8(ctx,pkt)!=0xF2) {
            mods_restart=2;ctx->gpr[3]=0;ctx->pc=ctx->lr&~3u;return true;
        }
        if(pkt<GC_RAM_BASE || (u64)pkt+4>GC_RAM_BASE+ctx->ram_size || g_u8(ctx,pkt)!=0xF2)return false;
        unsigned len=g_u8(ctx,pkt+2)|(g_u8(ctx,pkt+3)<<8);
        int ok=0;
        const unsigned flag=g_u8(ctx,pkt+1);
        const int len_ok=len>=4 && len<=30004 && (u64)pkt+len<=GC_RAM_BASE+ctx->ram_size;
        mods_set_online(1);
        if(flag==1 && len>=10 && len_ok && g_pso_mod_api.manifest) {
            unsigned long long hash=14695981039346656037ull;
            for(unsigned n=4;n<len;++n){hash^=g_u8(ctx,pkt+n);hash*=1099511628211ull;}
            if((mods_dirty & 2) && hash!=mods_manifest_hash)mods_restart=2;
            else {
                ok=g_pso_mod_api.manifest(ctx->ram+pkt+4-GC_RAM_BASE,len-4);
                if(ok==3 && g_pso_mod_manifest_poll) {   /* the player is asked in the game's menu box: answer later */
                    mods_async_pending=1;mods_async_hash=hash;
                    printf("  [mods] server modpacks: asking the player in the game\n");fflush(stdout);
                    ctx->gpr[3]=0;ctx->pc=ctx->lr&~3u;return true;
                }
                if(ok==1 || ok==2)mods_manifest_hash=hash;
            }
            mods_answer(ctx,self,ok,1);
            ctx->gpr[3]=0;ctx->pc=ctx->lr&~3u;return true;
        } else if(flag==5 && mods_wait_keys && len_ok && g_pso_mod_api.server_keys) {
            ok=g_pso_mod_api.server_keys(ctx->ram+pkt+4-GC_RAM_BASE,len-4)==1;
            printf("  [mods] server modpacks: %s\n",ok?"unlocked":"refused");fflush(stdout);
        }
        mods_answer(ctx,self,ok,0);
        ctx->gpr[3]=0;ctx->pc=ctx->lr&~3u;return true;
    }
    // These two login senders are host protocol adapters even with readable ports disabled.
    if(g_pso_mod_api.manifest && (address==0x800F3700u || address==0x800F39D8u)) {
        mods_wait_manifest=1;
        if(address==0x800F3700u)port_Net_Snd9E_LoginWithName(ctx);else port_NetRcv_02_ServerInitAndLogin(ctx);
        ctx->pc=ctx->lr&~3u;return true;
    }
    return false;
}

/* read n bytes at a disc offset (host_fst_find's) - the image, or an overlay file. Thread safe. */
bool host_disc_read(u64 off, void* dst, size_t n) {
    bool ok = false;
    if (disc_cs_ready) EnterCriticalSection(&disc_cs);
    if (off >= MOD_VBASE) {
        for (u32 i = 0; i < mod_count; i++) {
            ModFile* m = &mod_files[i];
            if (off < m->voff || off >= (u64)m->voff + m->len) continue;
            u64 rel = off - m->voff, avail = m->len - rel;
            size_t take = n < avail ? n : (size_t)avail;
            if (m->pack_id) {
                ok = g_pso_mod_api.read && g_pso_mod_api.read(m->pack_id,(unsigned)rel,dst,(unsigned)take);
                /* a gameplay file read offline forces the clean online restart; cosmetic files stay in use online
                   (pso_mod_cosmetic_file), so reading them marks nothing */
                if(ok){if(!pso_mod_cosmetic_file(m->rel))InterlockedOr(&mods_dirty,mods_online?2:1);memset((u8*)dst+take,0,n-take);}
                break;
            }
            if (m->local && mods_online) break;
            if (m->mem) {
                memcpy(dst, m->mem + rel, take);
                memset((u8*)dst + take, 0, n - take);
                ok = true;
                break;
            }
            if (!m->f) m->f = fopen(m->path, "rb");
            if (m->f && _fseeki64(m->f, (long long)rel, SEEK_SET) == 0 && fread(dst, 1, take, m->f) == take) {
                memset((u8*)dst + take, 0, n - take);       /* past the end (sector padding): zeros */
                ok = true;
            }
            break;
        }
    } else if (host_nod_disc)
        ok = g_pso_disc_api.read(host_nod_disc, off, dst, (unsigned)n) != 0;
    else if (host_disc && _fseeki64(host_disc, (long long)off, SEEK_SET) == 0)
        ok = fread(dst, 1, n, host_disc) == n;
    if (disc_cs_ready) LeaveCriticalSection(&disc_cs);
    return ok;
}

/* look a root-relative path up: the mod overlay first, then the FST (case-insensitive, '/' separated) */
static bool host_fst_find_exact(const char* name, u32* off, u32* len) {
    if(modpack_find(name,off,len))return true;
    for (u32 i = 0; i < mod_count; i++)
        if (!mod_files[i].pack_id && !(mod_files[i].local && mods_online) && _stricmp(mod_files[i].rel, name) == 0) { *off = mod_files[i].voff; *len = mod_files[i].len; return true; }
    if (!host_fst) return false;
    const char* strtab = (const char*)host_fst + host_fst_n * 12;
    u32 dir_end = host_fst_n, i = 1;
    const char* p = name;
    while (i < dir_end) {
        const char* seg_end = strchr(p, '/');
        size_t seg = seg_end ? (size_t)(seg_end - p) : strlen(p);
        bool found = false;
        while (i < dir_end) {
            const u8* e = host_fst + i * 12;
            const char* nm = strtab + (be32(e) & 0xFFFFFFu);
            bool is_dir = e[0] != 0;
            if (strlen(nm) == seg && _strnicmp(nm, p, seg) == 0 && is_dir == (seg_end != NULL)) {
                if (!is_dir) { *off = be32(e + 4); *len = be32(e + 8); return true; }
                dir_end = be32(e + 8); i++; p = seg_end + 1; found = true;
                break;
            }
            i = is_dir ? be32(e + 8) : i + 1;
        }
        if (!found) return false;
    }
    return false;
}

/* a source package in an older layout: rebuilt once in PAL's layout and served from memory as an overlay file under
 * the requested name (later lookups find it first; the rebuild checks the exact source bytes, so the overlay itself,
 * or a mod's own copy, is never rebuilt again) */
static void host_canonical_overlay(const char* name, u32* off, u32* len) {
    int local_source = *off >= MOD_VBASE;
    u8* src = (u8*)malloc(*len ? *len : 1);
    u32 out_len = 0;
    u8* out = src && host_disc_read(*off, src, *len) ? pso_canonical_asset_rewrite(name, src, *len, &out_len) : NULL;
    free(src);
    if (!out) return;
    if (disc_cs_ready) EnterCriticalSection(&disc_cs);
    const u32 before = mod_count;
    mod_add(name, "(canonical rewrite)", out_len);
    if (mod_count > before) {
        mod_files[mod_count - 1].mem = out;
        mod_files[mod_count - 1].local = local_source;
        *off = mod_files[mod_count - 1].voff;
        *len = out_len;
        printf("  [file] canonical %s rebuilt in the PAL layout (%u bytes)\n", name, out_len);
    } else free(out);
    if (disc_cs_ready) LeaveCriticalSection(&disc_cs);
}

static bool host_fst_find(const char* name, u32* off, u32* len) {
    if (host_fst_find_exact(name, off, len)) {
        /* Japan's results packages carry PAL's names but an older element layout (2026-11-29) */
        if (pso_canonical_relayout_wanted(name)) host_canonical_overlay(name, off, len);
        return true;
    }
    const char* alias = pso_canonical_asset_alias(name);
    if (alias && host_fst_find_exact(alias, off, len)) {
        printf("  [file] canonical %s <- %s\n", name, alias);
        host_canonical_overlay(name, off, len);
        return true;
    }
    return false;
}

/* Modpack card aliases (pso_ep3_new_cards.md): a new card made from a stock one borrows that card's battle figure,
 * equip visual and assist effect, which the game keys by card id in DOL tables a modpack cannot change. The file
 * caelum_card_alias.txt in an active modpack has one "<new card id> <stock card id>" pair per line ('#' comments).
 * Read once (Caelum restarts when the active modpacks change); local mods are not served online, so online play
 * sees no aliases. Used by the ports of PSO3_TableC34_LookupPair 801E9A58 and PSO3_AssistCodeForCard 802691FC.
 * A new Story Character card of caelum_story_chars.txt (no line here) stands for its base= character
 * (story_char.h story_char_base_of): its figure class and equip visual. */
int story_char_base_of(int card);   /* story_char.h */
int host_card_alias(int card) {
    static int loaded;
    static s16 alias[1000];
    if (!loaded) {
        loaded = 1;
        u32 off = 0, len = 0;
        if (host_fst_find_exact("caelum_card_alias.txt", &off, &len) && len && len <= 65536) {
            char* text = (char*)malloc(len + 1);
            if (text && host_disc_read(off, text, len)) {
                text[len] = 0;
                int pairs = 0;
                for (char* line = strtok(text, "\r\n"); line; line = strtok(NULL, "\r\n")) {
                    int from = 0, to = 0;
                    if (line[0] == '#' || sscanf(line, "%d %d", &from, &to) != 2) continue;
                    if (from > 0 && from < 1000 && to > 0 && to < 1000 && from != to) { alias[from] = (s16)to; pairs++; }
                }
                printf("  [mods] caelum_card_alias.txt: %d card alias(es)\n", pairs);
                fflush(stdout);
            }
            free(text);
        }
    }
    if (card <= 0 || card >= 1000) return 0;
    return alias[card] ? alias[card] : story_char_base_of(card);
}

static u32 adxf_index(u32 h) {
    if (h < ADXF_POOL || h >= ADXF_POOL + ADXF_MAX * ADXF_SLOT || (h - ADXF_POOL) % ADXF_SLOT)
        return ADXF_MAX;
    return (h - ADXF_POOL) / ADXF_SLOT;
}

static HostAdxf* adxf_from(u32 h) {
    u32 i = adxf_index(h);
    if (i >= ADXF_MAX) return NULL;
    HostAdxf* a = &host_adxf[i];
    return a->f ? a : NULL;
}

/* allocate a host ADXF handle over [base, base+size) of f; 0 when none free */
static int item_skin_file(int ptid, int flid, u32* off, u32* len);   /* figure_skin.h: item card skins */

/* Card art of one member of cardtex_full.afs from a modpack: "caelum_cardtex_<member>.gvm", the member's own format
 * (a PRS-compressed GVM within the loader's 0x9800-byte buffer, TCardTexLoad_Ctor 80228170). PSO3_TCardTexLoad_Request
 * 80227D94 (port ui48.c) opens member `id` of partition 0xB3 with ADXF_OpenAfs after its ARAM copy check
 * (802E5624); the ARAM copy is made from what this read returned (DecodeAndUpload 80227C04 -> 802E5914), so serving
 * the file here covers both. Texture packs match card art by texture content, and many slots hold the same texture
 * (the free card numbers new cards use share the "C.A.R.D Revolution" placeholder with 100 full-art slots), so the
 * Caelum Modkit ships a member file for such a slot: the card gets its own texture, and a texture-pack PNG made for
 * that texture's content can make it sharper. Cosmetic online (.gvm, pso_mod_cosmetic_file). */
#define CARDTEX_PTID 0xB3
#define CARDTEX_MEMBERS 0x137A
#define CARDTEX_BUFFER 0x9800u
static int cardtex_member_file(CPUState* ctx, int ptid, int flid, u32* off, u32* len) {
    if (ptid != CARDTEX_PTID || flid < 0 || flid >= CARDTEX_MEMBERS) return 0;
    const u32 P = gc_read_u32(ctx, 0x80530188u + 4u * (u32)ptid);
    if (!P) return 0;
    const char* archive = gc_str(ctx, P + 0x10);   /* the partition's archive name, maybe with a folder */
    const char* base = strrchr(archive, '/');
    if (!base) base = strrchr(archive, '\\');
    if (_stricmp(base ? base + 1 : archive, "cardtex_full.afs") != 0) return 0;
    char name[40];
    snprintf(name, sizeof name, "caelum_cardtex_%04d.gvm", flid);
    if (!host_fst_find_exact(name, off, len) || !*len) return 0;
    if (*len > CARDTEX_BUFFER) {
        static int warned;
        if (!warned++) printf("  [mods] %s: %u bytes, above the card texture loader's %u; the disc's art is used\n",
                              name, *len, CARDTEX_BUFFER);
        return 0;
    }
    return 1;
}
static u32 adxf_alloc(CPUState* ctx, FILE* f, u32 base, u32 size) {
    for (u32 i = 0; i < ADXF_MAX; i++) {
        if (!host_adxf[i].f) {
            host_adxf[i].base = base;
            host_adxf[i].size = size;
            host_adxf[i].f = f;
            host_adxf[i].pos_sct = 0;
            host_adxf[i].stat = ADXF_STAT_STOP;
            adxf_mirror(ctx, i);
            return ADXF_POOL + i * ADXF_SLOT;
        }
    }
    return 0;
}

/* resolve a CRI file name like ADXF_Open does (cwd first, '\' -> '/', root fallback) */
static bool adxf_find_on_disc(CPUState* ctx, const char* raw, u32* doff, u32* dlen) {
    char nb[256], rel[512], cwd[17] = {0};
    snprintf(nb, sizeof(nb), "%s", raw);
    for (char* c = nb; *c; c++) if (*c == '\\') *c = '/';
    const char* name = nb;
    while (*name == '/') name++;
    for (int k = 0; k < 16; k++) {
        char ch = (char)(ctx->ram[0x804978D8u + (u32)k - GC_RAM_BASE]);
        if (!ch) break;
        cwd[k] = ch == '\\' ? '/' : ch;
    }
    const char* cw = cwd;
    while (*cw == '/') cw++;
    size_t cl = strlen(cw);
    while (cl && cw[cl - 1] == '/') cl--;
    if (nb[0] != '/' && cl) {
        snprintf(rel, sizeof(rel), "%.*s/%s", (int)cl, cw, name);
        if (host_fst_find(rel, doff, dlen)) return true;
    }
    return host_fst_find(name, doff, dlen);
}

/* host_audio.c: find a file on the disc image by its CRI name */
bool host_disc_lookup(CPUState* ctx, const char* name, u32* off, u32* len) {
    host_files_dir();
    return host_fst != NULL && adxf_find_on_disc(ctx, name, off, len);
}

/* Worst complete player-part combination in the current disc + pack view.
 * Files remain independent; a late larger import never relocates a live slot. */
u32 host_asset_player_budget(CPUState* ctx,u32 selected_class) {
    host_files_dir();
    u32 sizes[26][4]={{0}};
    if (host_fst) {
        const char* strings=(const char*)host_fst+host_fst_n*12;
        for (u32 i=1;i<host_fst_n;i++) {
            const u8* entry=host_fst+i*12;
            if (entry[0]) continue;
            const char* name=strings+(be32(entry)&0xFFFFFFu);
            if (strlen(name)!=11 || name[0]!='p' || name[1]!='l' || name[2]<'A' || name[2]>'Z' || _stricmp(name+8,".nj")) continue;
            int part=!strncmp(name+3,"bdy",3)?0:!strncmp(name+3,"hed",3)?1:!strncmp(name+3,"hai",3)?2:!strncmp(name+3,"cap",3)?3:-1;
            u32 off=0,n=0;
            if (part>=0 && host_disc_lookup(ctx,name,&off,&n)) {
                if (n>0x10000000u) return 0;
                n=(n+31)&~31u;
                if (sizes[name[2]-'A'][part]<n) sizes[name[2]-'A'][part]=n;
            }
        }
    }
    u32 worst=0xA000;
    for (u32 cls=0;cls<26;cls++) {
        if (selected_class<26 && cls!=selected_class) continue;
        u64 sum=128;
        for (u32 part=0;part<4;part++) sum+=sizes[cls][part];
        if (sum>0x10000000u) return 0;
        if (sum>worst) worst=(u32)sum;
    }
    return worst;
}

static bool host_adxf_call(CPUState* ctx, u32 address) {
    HostAdxf* a;
    switch (address) {
    case 0x8037C41Cu: { /* adxf_ChkPrmPt = ADXF_LoadPartition(ptid, fname, dir, ptinfo) */
        /* The real one opens the AFS with ADXF_Open from inside its own
         * recompiled chunk (an inlined goto, so our ADXF_Open hook never runs
         * and CRI's unserved stream layer is used instead) and completes the
         * table in ADXF_GetPtStat. Build the partition info from the disc's AFS
         * header here, laid out exactly as GetPtStat would: +0 next = 0,
         * +4 size, +8 count, +0xC u16 count, +0xE = 0, +0x10 name, +0x110 dir,
         * +0x114 u16 first start sector, +0x116 u16 nsct[count]. */
        s32 ptid = (s32)ctx->gpr[3];
        u32 fname = ctx->gpr[4], dir = ctx->gpr[5], info = ctx->gpr[6];
        char nm[257];
        snprintf(nm, sizeof(nm), "%s", gc_str(ctx, fname));
        u32 doff = 0, dlen = 0, count = 0;
        s32 r = -3;
        u8 hdr[8];
        if (ptid >= 0 && ptid < 256 && info >= GC_RAM_BASE && host_disc &&
            adxf_find_on_disc(ctx, nm, &doff, &dlen) &&
            host_disc_read(doff, hdr, 8) &&
            memcmp(hdr, "AFS", 3) == 0) {
            count = hdr[4] | (hdr[5] << 8) | ((u32)hdr[6] << 16) | ((u32)hdr[7] << 24);
            u64 need = 0x116u + 2u * (u64)count;
            if (count <= 0x10000 && (u64)(info - GC_RAM_BASE) + need <= ctx->ram_size) {
                u8* p = ctx->ram + (info - GC_RAM_BASE);
                u8* toc = (u8*)malloc(8u * count);
                if (toc && host_disc_read((u64)doff + 8, toc, 8u * count)) {
                    memset(p, 0, 0x118);
                    u32 sz = ((count + 1) * 2 + 0x116u) & ~3u;
                    p[4] = (u8)(sz >> 24); p[5] = (u8)(sz >> 16); p[6] = (u8)(sz >> 8); p[7] = (u8)sz;
                    p[8] = (u8)(count >> 24); p[9] = (u8)(count >> 16); p[10] = (u8)(count >> 8); p[11] = (u8)count;
                    p[0xC] = (u8)(count >> 8); p[0xD] = (u8)count;
                    snprintf((char*)p + 0x10, 0x100, "%s", nm);
                    p[0x110] = (u8)(dir >> 24); p[0x111] = (u8)(dir >> 16); p[0x112] = (u8)(dir >> 8); p[0x113] = (u8)dir;
                    for (u32 i = 0; i < count; i++) {
                        const u8* e = toc + 8 * i;
                        u32 off = e[0] | (e[1] << 8) | ((u32)e[2] << 16) | ((u32)e[3] << 24);
                        u32 len = e[4] | (e[5] << 8) | ((u32)e[6] << 16) | ((u32)e[7] << 24);
                        if (i == 0) { u32 s0 = (off + 0x7FFu) >> 11; p[0x114] = (u8)(s0 >> 8); p[0x115] = (u8)s0; }
                        u32 ns = (len + 0x7FFu) >> 11;
                        p[0x116 + 2 * i] = (u8)(ns >> 8); p[0x117 + 2 * i] = (u8)ns;
                    }
                    u8* t = ctx->ram + (0x80530188u + 4u * (u32)ptid - GC_RAM_BASE);
                    t[0] = (u8)(info >> 24); t[1] = (u8)(info >> 16); t[2] = (u8)(info >> 8); t[3] = (u8)info;
                    r = 0;
                }
                free(toc);
            }
        }
        printf("  [file] ADXF_LoadPartition(ptid=%d, \"%s\") -> %s (%u files)\n",
               ptid, nm, r == 0 ? "ok" : "FAILED", count);
        ctx->gpr[3] = (u32)r;
        break;
    }
    case 0x8037C1A0u: { /* ADXF_GetPtStat(ptid): 3 = loaded (host loads synchronously) */
        s32 ptid = (s32)ctx->gpr[3];
        u32 P = (ptid >= 0 && ptid < 256) ? gc_read_u32(ctx, 0x80530188u + 4u * (u32)ptid) : 0;
        ctx->gpr[3] = P ? 3u : 4u;              /* 4 = error */
        break;
    }
    case 0x8037BD40u: { /* ADXF_OpenAfs(ptid, flid) -> handle */
        {   /* one member of cardtex_full.afs from a modpack (cardtex_member_file) */
            u32 coff = 0, clen = 0;
            if (cardtex_member_file(ctx, (s32)ctx->gpr[3], (s32)ctx->gpr[4], &coff, &clen)) {
                const u32 ch = host_disc ? adxf_alloc(ctx, host_disc, coff, clen) : 0;
                printf("  [file] ADXF_OpenAfs(ptid=%d, flid=%d) -> %s (caelum_cardtex_%04d.gvm, %u bytes)\n",
                       (s32)ctx->gpr[3], (s32)ctx->gpr[4], ch ? "ok" : "FAILED", (s32)ctx->gpr[4], clen);
                ctx->gpr[3] = ch;
                break;
            }
        }
        {   /* a virtual ItemModel.afs / ItemTexture.afs member of an item card skin: the pack's file (figure_skin.h) */
            u32 ioff = 0, ilen = 0;
            if (item_skin_file((s32)ctx->gpr[3], (s32)ctx->gpr[4], &ioff, &ilen)) {
                const u32 ih = host_disc ? adxf_alloc(ctx, host_disc, ioff, ilen) : 0;
                printf("  [file] ADXF_OpenAfs(ptid=%d, flid=%d) -> %s (item skin, %u bytes)\n", (s32)ctx->gpr[3],
                       (s32)ctx->gpr[4], ih ? "ok" : "FAILED", ilen);
                ctx->gpr[3] = ih;
                break;
            }
        }
        /* The real one asks ADXF_CheckPtidFlid for the archive name and the
         * entry's sector range and opens a CRI stream (ADXSTM), whose handle our
         * ReadNw/Seek hooks do not know. Serve it from the same partition table:
         * 0x80530188[ptid] -> P; P+0 = chain of override lists (entries
         * {u16 flid, u16 nsct, u32 start_sct} at +0x114, count u16 at +0xC);
         * base list: P+8 file count, P+0x10 archive name (0x100), P+0x114 u16
         * first start sector, P+0x116 u16 nsct[] per file. */
        s32 ptid = (s32)ctx->gpr[3], flid = (s32)ctx->gpr[4];
        u32 h = 0, start = 0, nsct = 0, doff = 0, dlen = 0;
        char aname[257] = {0};
        u32 P = (ptid >= 0 && ptid < 256) ? gc_read_u32(ctx, 0x80530188u + 4u * (u32)ptid) : 0;
        bool found = false;
        if (P && flid >= 0 && flid < (s32)gc_read_u32(ctx, P + 8)) {
            /* An archive served from a modpack may have members of other sizes than the disc's (Caelum Modkit:
             * rebuilt character proportion shapes, plZsmpnj.afs). The partition table was built from the AFS
             * header when the partition loaded - possibly the disc's, e.g. when a save state from before the pack
             * was resumed. Refresh the base list from the served file's own header when its members follow CRI's
             * cumulative-sector layout, so every reader of the table agrees with the data it gets. */
            u32 moff = 0, mlen = 0;
            char mname[257];
            snprintf(mname, sizeof(mname), "%s", gc_str(ctx, P + 0x10));
            if (adxf_find_on_disc(ctx, mname, &moff, &mlen) && moff >= MOD_VBASE) {
                u32 count = gc_read_u32(ctx, P + 8);
                u8 hdr[8];
                u8* toc = count && count <= 0x10000 ? (u8*)malloc(8u * count) : NULL;
                if (toc && host_disc_read(moff, hdr, 8) && memcmp(hdr, "AFS", 3) == 0 &&
                    (u32)(hdr[4] | (hdr[5] << 8) | ((u32)hdr[6] << 16) | ((u32)hdr[7] << 24)) == count &&
                    host_disc_read((u64)moff + 8, toc, 8u * count)) {
                    u32 first = 0, next = 0;
                    bool cumulative = true;
                    for (u32 i = 0; i < count && cumulative; i++) {
                        const u8* e = toc + 8 * i;
                        u32 off = e[0] | (e[1] << 8) | ((u32)e[2] << 16) | ((u32)e[3] << 24);
                        u32 len = e[4] | (e[5] << 8) | ((u32)e[6] << 16) | ((u32)e[7] << 24);
                        if (off & 0x7FFu) cumulative = false;
                        else if (i == 0) { first = off >> 11; next = first + ((len + 0x7FFu) >> 11); }
                        else if ((off >> 11) != next) cumulative = false;
                        else next += (len + 0x7FFu) >> 11;
                    }
                    if (cumulative && first <= 0xFFFFu && next <= 0xFFFFFFu) {
                        u8* p = ctx->ram + (P - GC_RAM_BASE);
                        p[0x114] = (u8)(first >> 8); p[0x115] = (u8)first;
                        for (u32 i = 0; i < count; i++) {
                            const u8* e = toc + 8 * i;
                            u32 len = e[4] | (e[5] << 8) | ((u32)e[6] << 16) | ((u32)e[7] << 24);
                            u32 ns = (len + 0x7FFu) >> 11;
                            p[0x116 + 2 * i] = (u8)(ns >> 8); p[0x117 + 2 * i] = (u8)ns;
                        }
                    }
                }
                free(toc);
            }
            u32 node = P;
            while (!found && gc_read_u32(ctx, node) != 0) {   /* override lists */
                u32 n = gc_read_u32(ctx, node + 0xC) >> 16;
                for (u32 e = 0; e < n; e++) {
                    u32 w0 = gc_read_u32(ctx, node + 0x114 + 8 * e);
                    if ((s32)(w0 >> 16) == flid) {
                        nsct = w0 & 0xFFFF;
                        start = gc_read_u32(ctx, node + 0x118 + 8 * e);
                        found = true;
                        break;
                    }
                }
                if (!found) node = gc_read_u32(ctx, node);
            }
            if (!found) {                                     /* base list */
                start = gc_read_u32(ctx, node + 0x114) >> 16;
                for (s32 i = 0; i < flid; i++) {
                    u32 aoff = node + 0x116 + 2u * (u32)i;
                    start += (gc_read_u32(ctx, aoff & ~3u) >> ((aoff & 2) ? 0 : 16)) & 0xFFFF;
                }
                u32 aoff = node + 0x116 + 2u * (u32)flid;
                nsct = (gc_read_u32(ctx, aoff & ~3u) >> ((aoff & 2) ? 0 : 16)) & 0xFFFF;
                found = true;
            }
            snprintf(aname, sizeof(aname), "%s", gc_str(ctx, node + 0x10));
            if (found && adxf_find_on_disc(ctx, aname, &doff, &dlen) &&
                (u64)start * 0x800u + (u64)nsct * 0x800u <= (u64)dlen + 0x800u)
                h = adxf_alloc(ctx, host_disc, doff + start * 0x800u, nsct * 0x800u);
        }
        if (getenv("PSO_LOG_AFS") || !h)
            printf("  [file] ADXF_OpenAfs(ptid=%d, flid=%d) -> %s  (P=0x%08X \"%s\" sct %u+%u)\n",
                   ptid, flid, h ? "ok" : "FAILED", P, aname, start, nsct);
        ctx->gpr[3] = h;
        break;
    }
    case 0x8037BF80u: { /* ADXF_Open(const char* name, void* dir) -> handle */
        const char* raw = gc_str(ctx, ctx->gpr[3]);
        char path[512], nb[256], rel[512];
        /* CRI paths may use '\' (e.g. "scenario\snr_hero_01\hero_01.bin"); the
         * DVD FST parser only knows '/' */
        snprintf(nb, sizeof(nb), "%s", raw);
        for (char* c = nb; *c; c++) if (*c == '\\') *c = '/';
        bool absolute = nb[0] == '/';
        const char* name = nb;
        while (*name == '/') name++;
        snprintf(path, sizeof(path), "%s/%s", host_files_dir(), name);
        u32 h = 0, doff = 0, dlen = 0;
        FILE* f = NULL;
        /* bare names resolve against the game's DVD current directory: the
         * set-directory function at 0x8004BF14 keeps the name it passes to
         * DVDChangeDir at 0x804978D8 (16 bytes) */
        char cwd[17] = {0};
        for (int k = 0; k < 16; k++) {
            u32 a = 0x804978D8u + (u32)k;
            char ch = (char)(ctx->ram[a - GC_RAM_BASE]);
            if (!ch) break;
            cwd[k] = ch == '\\' ? '/' : ch;
        }
        const char* cw = cwd;
        while (*cw == '/') cw++;
        size_t cl = strlen(cw);
        while (cl && cw[cl - 1] == '/') cl--;
        bool used_cwd = false, root_fallback = false;
        if (!absolute && cl) {
            snprintf(rel, sizeof(rel), "%.*s/%s", (int)cl, cw, name);
            if (host_fst_find(rel, &doff, &dlen)) { f = host_disc; used_cwd = true; }
        }
        if (!f && host_fst_find(name, &doff, &dlen)) { f = host_disc; root_fallback = !absolute && cl; }
        if (!f && !host_fst) f = fopen(path, "rb");
        if (f) {
            if (f != host_disc) { fseek(f, 0, SEEK_END); dlen = (u32)ftell(f); doff = 0; }
            h = adxf_alloc(ctx, f, doff, dlen);
            if (!h && f != host_disc) fclose(f);
        }
        printf("  [file] ADXF_Open(\"%s\") -> %s%s%s%s\n", raw, h ? "ok" : "MISSING",
               used_cwd ? " (in " : "", used_cwd ? cwd : "", used_cwd ? ")" :
               root_fallback ? " (root fallback, cwd ignored)" : (!h && cl) ? " [cwd set]" : "");
        if (!h && cl) printf("  [file]   cwd=\"%s\"\n", cwd);
        ctx->gpr[3] = h;
        break;
    }
    case 0x8037BA70u: /* ADXF_Close(h) */
        if ((a = adxf_from(ctx->gpr[3])) != NULL) {
            if (a->f != host_disc) fclose(a->f);
            a->f = NULL;
            adxf_mirror(ctx, adxf_index(ctx->gpr[3]));
        }
        break;
    case 0x8037AE84u: /* ADXF_GetStat(h) */
        a = adxf_from(ctx->gpr[3]);
        ctx->gpr[3] = a ? a->stat : 0u;
        break;
    case 0x8037AEC4u: /* ADXF_GetFsizeByte(h) */
        a = adxf_from(ctx->gpr[3]);
        ctx->gpr[3] = a ? a->size : 0u;
        break;
    case 0x8037AF00u: /* ADXF_GetFsizeSct(h) */
        a = adxf_from(ctx->gpr[3]);
        ctx->gpr[3] = a ? (a->size + 0x7FFu) >> 11 : 0u;
        break;
    case 0x8037AF3Cu: /* ADXF_Seek(h, pos_sct, type 0=set 1=cur 2=end) */
        if ((a = adxf_from(ctx->gpr[3])) != NULL) {
            s32 off = (s32)ctx->gpr[4];
            u32 end = (a->size + 0x7FFu) >> 11;
            s32 base = ctx->gpr[5] == 1 ? (s32)a->pos_sct : ctx->gpr[5] == 2 ? (s32)end : 0;
            s32 p = base + off;
            a->pos_sct = p < 0 ? 0u : (u32)p;
            ctx->gpr[3] = a->pos_sct;
        } else ctx->gpr[3] = 0;
        break;
    case 0x8037B71Cu: /* ADXF_ReadNw(h, nsct, buf) -> sectors requested */
    case 0x8037B758u: /* ADXF_ReadNw32 */
        if ((a = adxf_from(ctx->gpr[3])) != NULL) {
            u32 n = ctx->gpr[4], buf = ctx->gpr[5];
            u64 want = (u64)n << 11, off = (u64)a->pos_sct << 11;
            if (buf >= GC_RAM_BASE && (u64)(buf - GC_RAM_BASE) + want <= ctx->ram_size) {
                u8* dst = ctx->ram + (buf - GC_RAM_BASE);
                size_t got = 0;
                if (off < a->size) {
                    u64 n_avail = a->size - off;
                    size_t take = (size_t)(want < n_avail ? want : n_avail);
                    if (a->f == host_disc) got = host_disc_read((u64)a->base + off, dst, take) ? take : 0;
                    else {
                        fseek(a->f, (long)(a->base + off), SEEK_SET);
                        got = fread(dst, 1, take, a->f);
                    }
                }
                memset(dst + got, 0, (size_t)(want - got));
            }
            a->pos_sct += n;
            a->stat = ADXF_STAT_READEND;
            adxf_mirror(ctx, adxf_index(ctx->gpr[3]));
            ctx->gpr[3] = n;
        } else ctx->gpr[3] = (u32)-1;
        break;
    case 0x8037B3D0u: /* ADXF_StopNw(h) */
    case 0x8037B540u: /* ADXF_Stop(h) */
        if ((a = adxf_from(ctx->gpr[3])) != NULL) {
            a->stat = ADXF_STAT_STOP;
            adxf_mirror(ctx, adxf_index(ctx->gpr[3]));
        }
        break;
    default:
        return false;
    }
    ctx->pc = ctx->lr & ~3u;
    return true;
}

/* PSO_FREEZE_HP in the play window (no pad script, so no ABAI event to carry the lock): find the
 * battle server on the heap (vtable 0x8047B208 at +0x18, as ab_sc_pos) and hold seat 0's Story
 * Character HP at the highest value seen in that battle. Called once per pad frame. */
static void freeze_live(CPUState* ctx) {
    static u32 srv, held_srv;
    static unsigned long long next_scan;
    if (!srv || gc_read_u32(ctx, srv + 0x18) != 0x8047B208u) {
        srv = card_server_offline(ctx);
        if (!srv && frame >= next_scan) {
            next_scan = frame + 60;
            for (u32 a = 0x80500000u; a < 0x81700000u && !srv; a += 4)
                if (gc_read_u32(ctx, a + 0x18) == 0x8047B208u) srv = a;
        }
        if (!srv) return;
    }
    u32 p0 = gc_read_u32(ctx, srv + 0xE00);
    u32 s0 = p0 >= 0x80000000u && p0 < (GC_RAM_BASE + ctx->ram_size) ? gc_read_u32(ctx, p0 + 0x1C) : 0;
    if (s0 < 0x80000000u || s0 >= (GC_RAM_BASE + ctx->ram_size)) return;
    u32 hp = gc_read_u32(ctx, s0 + 0x20);
    if (held_srv != srv || fz_sc != s0) {
        held_srv = srv; fz_sc = s0; fz_hp = hp;
        printf("  [freeze] pad frame %llu: battle server 0x%08X, seat 0 SC 0x%08X: HP lock on (%d)%c", frame, srv, s0, (s32)hp, 10);
    } else if ((s32)hp > (s32)fz_hp) {
        fz_hp = hp;                                 /* set up / healed: hold the new value */
    } else if ((s32)hp < (s32)fz_hp) {
        gc_write_u32(ctx, s0 + 0x20, fz_hp);
    }
    freeze_team(ctx, srv, frame);
}

/* ---- nested guest calls + ported functions (caelum/port) -------------------
 * host_guest_call runs one game function to its return from inside a host hook: the link
 * register is pointed at an address no code lives at, and blocks are dispatched until the
 * function returns there. The callee's host hooks apply (ports, card log, shadow). guest_bypass
 * (set by host_guest_call_original: a port's fallback wants the ORIGINAL behind its own port)
 * skips the port once. Not for functions that can block or switch threads. */
unsigned long long host_tb_per_pad(void) {
    static long long v = -1;
    if (v < 0) {
        const char* e = getenv("PSO_TB_PER_PAD");
        v = e ? (long long)strtoull(e, NULL, 10) : 0;
        if (v) printf("pso_recomp: PSO_TB_PER_PAD: the guest clock moves %lld frame(s) of ticks per pad read\n", v);
    }
    return (unsigned long long)v;
}

/* non-debug builds: tools/strip_ported.py left the recompiled body of ported functions out; nothing should get there */
void pso_stripped_trap(CPUState* ctx) {
    fprintf(stderr, "pso_recomp: FATAL: no code at 0x%08X (removed recompiled body or bad jump), lr=0x%08X\n", ctx->pc, ctx->lr);
    printf("pso_recomp: FATAL: no code at 0x%08X (removed recompiled body or bad jump), lr=0x%08X\n", ctx->pc, ctx->lr);
    fflush(NULL);
    exit(70);
}

#define GUEST_SENTINEL 0x80003000u
int pso_dispatch(CPUState* ctx, u32 address);       /* main.c */
static u32 guest_bypass;
static bool recomp_host_call_inner(CPUState* ctx, u32 address);
static bool recomp_host_call_tail(CPUState* ctx, u32 address);
static void gx_entry_hook(CPUState* ctx, u32 address);

/* PSO_PORT_FUZZ (port/port.c): while host_guest_trap is set, a guest call that fails to dispatch or
 * runs more than host_guest_budget dispatches jumps back to the fuzzer instead of exiting. */
jmp_buf* host_guest_trap;
unsigned long long host_guest_budget;
void host_guest_trap_reset(void) { guest_bypass = 0; }

/* port.c: the invocation records of the port wrapper (see port.h) */
extern int port_wf_depth;
extern u32 port_wf_caller[32], port_wf_size[32];
extern unsigned char port_wf_made[32], port_wf_used[32];

/* host_guest_unbounded (2026-11-22): while > 0, nested guest calls have no 200,000,000-dispatch hang guard. For ports of
 * top-level code whose original runs unnested and so without any limit: PSO3_GameInit's port (port/sys/..._p2a_boot.c)
 * runs the whole boot as nested calls, and with frame pacing on (a real-time clock) a boot wait (Ime_LoadDictionary)
 * outlasts the guard - Caelum then exited with "did not return" on every normal launch. */
int host_guest_unbounded;
u32 host_guest_call(CPUState* ctx, u32 addr, int nargs, const u32* args) {
    const u32 saved_lr = ctx->lr, saved_pc = ctx->pc, saved_r1 = ctx->gpr[1];
    /* a port whose original has a stack frame (generated/ports_frames.inc) but has not moved r1 itself runs its
     * callees with r1 where the original's frame would put it, so their frames - and the stack
     * words they leave behind - land at the original's addresses */
    if (port_wf_depth > 0) {
        const int k = port_wf_depth - 1;
        if (port_wf_made[k] && !port_wf_used[k] && port_wf_caller[k] == ctx->gpr[1])
            ctx->gpr[1] = port_wf_caller[k] - port_wf_size[k];
    }
    for (int i = 0; i < nargs && i < 8; i++) ctx->gpr[3 + i] = args[i];
    const u32 ui_sp=ctx->gpr[1];
    ctx->lr = GUEST_SENTINEL;
    ctx->pc = addr;
    for (unsigned long long n = 0; ctx->pc != GUEST_SENTINEL; n++) {
        /* Initialization can spend seconds inside a nested guest call, before
         * returning to main.c or producing the first frame. */
        if ((n & 2047u) == 2047u) hostgfx_poll_events();
        const bool ok = pso_dispatch(ctx, ctx->pc);
        if (ctx->exception & PPC_EXC_SYSTEM_CALL) {
            /* the cache barriers' `sc` (DCFlushRange etc.): resumed after it, as the main loop does
             * (main.c) - a game hook a port calls can flush the data cache */
            ctx->exception = 0;
            ctx->pc = ctx->srr0;
            continue;
        }
        if (host_guest_trap && (!ok || n > host_guest_budget)) longjmp(*host_guest_trap, 1);
        if (!ok || (n > 200000000ull && !host_guest_unbounded)) {
            printf("pso_recomp: host_guest_call(0x%08X %s): %s at pc 0x%08X\n", addr, pso_sym_describe(addr),
                   n > 200000000ull ? "did not return" : "dispatch failed", ctx->pc);
            fflush(stdout);
            exit(4);
        }
    }
    if((addr>=0x8014E000u&&addr<0x80184000u)||addr==0x800A2C18u)hostgfx_ui_return(ui_sp,addr);
    ctx->lr = saved_lr;
    ctx->pc = saved_pc;
    ctx->gpr[1] = saved_r1;
    return ctx->gpr[3];
}

/* run the ORIGINAL body of a ported function (its port's fallback): the bypass is consumed by the
 * entry check at the function's label (pso_port_entry), which every call reaches */
u32 host_guest_call_original(CPUState* ctx, u32 addr, int nargs, const u32* args) {
    guest_bypass = addr;
    u32 r = host_guest_call(ctx, addr, nargs, args);
    guest_bypass = 0;
    return r;
}

#include "card_art.h"
#include "figure_skin.h"   /* caelum_card_skin.txt: per-card creature models (pso_ep3_caelum_figure_skins.md) */
#include "story_char.h"    /* caelum_story_chars.txt: single-model Story Characters (pso_ep3_single_model_story_chars_plan.md) */
#include "lobby_ext.h"     /* caelum_lobbies.txt: extra online lobbies (pso_ep3_caelum_data_file_extensions.md) */
#include "city_ext.h"      /* caelum_cities.txt: a chapter's offline city from new scene files */
#include "music_ext.h"     /* caelum_music.txt: jukebox price and songs, new music tracks (pso_ep3_caelum_jukebox.md) */
#include "com_deck_ext.h"  /* caelum_com_decks.txt: COM decks changed, hidden and added (pso_ep3_caelum_com_decks_plan.md) */
#include "game_rules_ext.h" /* caelum_game_rules.txt: pack sizes, starter cards, deck checks, card order, chat sounds (Plus) */
#include "card_merge.h"    /* caelum_cards.bin: new cards, stock card fields and card text merged into any region's files */
#include "sc_weapons.h"    /* caelum_sc_weapons.txt: Story Characters' default weapons (pso_ep3_caelum_sc_weapons.md) */
#include "lobby_light.h"   /* caelum_lobby_lights.bin: a lobby's own light and fog (pso_ep3_caelum_modkit_lighting.md) */
#include "lobby_warps.h"
#include "voice_host.h"     /* Caelum voice chat: server messages to/from the window DLL (pso_ep3_caelum_voice_chat.md) */ /* Map Force Warp support in stock and custom lobbies */
#include "caelum_ext.h"    /* server extension channel: lobby objects and music from Teaserv Lua extensions */
#include "caelum_scene.h"  /* draws those objects (models that no SET file places) and plays that music */
#include "item_limits.h"
#include "asset_loaders.h"
/* Expanded loader entry points (also used by gen_fast_dispatch.py):
 * 0x8001C990 0x8001BA20 0x8001CF94 0x8001B90C 0x8001C70C 0x8001C630
 * 0x80185F64 0x80185F40 0x80185E54 0x8006A908 0x8006B254 0x8006A978 0x8006ABD4. */   /* larger item models for mods + loader size guards (pso_ep3_caelum_item_limits.md) */
#include "asset_memory.h"
#include "scene_buffers.h" /* dynamic lobby model/collision/animation file buffers */
/* item_limits_call addresses, listed for tools/gen_fast_dispatch.py (it scans host*.c): 0x8006B10Cu AllocModelCache,
 * 0x8006A88Cu AllocTexCaches, 0x8006A430u TCardTexLoadTask_Update, 0x8006AF3Cu SetAndTest2,
 * 0x8006A978u LoadModelChunks, 0x8006ABD4u UploadTexture */

/* Depth of field in battles (pso_ep3 DoF): TBattleCamera_Update (802681C4) sets +0x94 to 1 on every frame it runs the
 * free orbit camera - the overview the player can turn with the C-stick - and 0 while another camera shows an action.
 * In the overview the whole grid must stay sharp: focus on the orbit's look-at point (+0x64) from its eye (+0x58),
 * with a sharp zone sized from that distance (hostgfx_dof_battle). Other cameras keep the screen-spot focus. Read only. */
static float gc_read_f32(CPUState* ctx, u32 a);   /* defined below */
static bool battle_dof_call(CPUState* ctx, u32 address) {
    static int inside;
    if (address != 0x802681C4u || inside) return false;
    const u32 cam = ctx->gpr[3], ret = ctx->lr & ~3u;
    inside = 1;
    host_guest_call(ctx, address, 1, &cam);
    inside = 0;
    const int orbit = gc_read_u32(ctx, cam + 0x54u) != 0 && gc_read_u32(ctx, cam + 0x94u) == 1;
    float d2 = 0.f;
    for (u32 i = 0; i < 3; i++) {
        /* the orbit's look-at point: its offset (+0x48) from the smoothed centre (+0x70); +0x64 is only a unit step */
        const float d = gc_read_f32(ctx, cam + 0x48u + 4u * i) + gc_read_f32(ctx, cam + 0x70u + 4u * i) - gc_read_f32(ctx, cam + 0x58u + 4u * i);
        d2 += d * d;
    }
    if (orbit) hostgfx_dof_battle(sqrtf(d2));
    if (getenv("PSO_BATTLE_CAM_LOG")) {   /* test aid: one line per 30 updates */
        static unsigned n;
        if (n++ % 30 == 0) { printf("  [battlecam] orbit %d flags %08X distance %.1f\n", orbit, gc_read_u32(ctx, cam + 0xB4u), sqrtf(d2)); fflush(stdout); }
    }
    ctx->pc = ret;
    return true;
}

/* credits movie (port/sys/mov.c): the TMovie_* methods are hooked only while one is open */
extern int movie_hook_active(u32 address);
extern int movie_card_is_hosted(CPUState* ctx, u32 card);
extern u32 g_mv_handle;
/* the TMovie object whose movie.rel the ported PSO3_TMovie_Ctor (port/sys/sound.c) is loading: the port calls
 * the REL loader through guest_call, so neither the return address nor r31 names the object as in the original */
u32 g_movie_ctor_obj;

/* --- widescreen culling. The game's on-screen tests for items (TItem_IsSphereOnScreen 0x8005C1E8), map objects
 * such as doors (TObjChip_IsPointOnScreen 0x800B869C), weapon trails (TItemDualTrail_GetVisibilityLOD 0x800C5C8C)
 * and figures / NPCs (TCFigureCreatureBase_IsOnScreen 0x800C5EA0) project an object's left / right edge with
 * PSO3_Nj_ProjectToScreen and cull it when X is past 0 or 640 - the edges of the 4:3 picture. With widescreen on
 * the window shows more to the sides, so those objects vanished while still visible. While one of these tests runs,
 * the projected X is squeezed toward the centre by the widescreen factor, so 0..640 spans the whole window.
 * A test is recognised two ways, so it works whether the test runs recompiled or as a readable port, and whether
 * it was reached through the dispatcher or by a same-chunk jump: its entry is hooked (widescreen_cull_test, also
 * from pso_port_entry) and runs inside a "cull test" window, and the projection's return address is matched
 * against the recompiled call sites. Other users of Nj_ProjectToScreen (particles, text, chat balloons, lens flare)
 * are untouched; 4:3 is unchanged (factor 1). PC-only behaviour, so it lives here and not in the ports. --- */
static int widescreen_cull_depth;      /* > 0 while an on-screen test runs */
static u32 widescreen_cull_entered;    /* the test whose body is being run by widescreen_cull_test */

#include "prop_culling.h"

static bool widescreen_cull_test(CPUState* ctx, u32 address) {
    /* Camera-inside-prop safety is independent of widescreen and the debug side-culling factor. */
    if (address == 0x800C5EA0u && pso_near_lobby_prop(ctx)) return true;
    /* already inside this test (the dispatcher, then the entry check at its label, both land here): run its body.
     * The mark stays until the outer call returns - the tests do not call themselves. */
    if (address == widescreen_cull_entered) return false;
    if (hostgfx_wide_factor() >= 1.f) return false;
    const u32 ret = ctx->lr & ~3u, saved = widescreen_cull_entered;
    const u32 args[3] = { ctx->gpr[3], ctx->gpr[4], ctx->gpr[5] };
    widescreen_cull_depth++;
    widescreen_cull_entered = address;
    host_guest_call(ctx, address, 3, args);   /* float arguments stay in ctx->fpr */
    widescreen_cull_entered = saved;
    widescreen_cull_depth--;
    ctx->pc = ret;
    return true;
}

/* --- widescreen room culling. Map sections (city doors, walls, props drawn by TScene_DrawStaticModels /
 * DrawAnimatedModels) are switched on and off per frame by RoomCull_UpdateVisibility (0x8011D3C0),
 * RoomCull_UpdateAllAndVisibility (0x8011CA10) or TScene_CullVisibleObjects (0x8011CCCC): a section is kept when
 * its bounding circle touches the cone between two rays at +/- the camera's half-angle (Ninja angle at camera
 * +0x19C, camera = *(r13-0x5DB8)) - the 4:3 picture's sides. While one of them runs the half-angle is widened to
 * atan(tan(a) / factor) (factor = widescreen x debug cull strength, see hostgfx_wide_factor; 0 = 90 degrees),
 * then put back. --- */
/* --- C-stick camera (PC feature, on by default; launcher Controller Setup, ini [input] cstick_camera=0 turns it
 * off -> env PSO_CSTICK_CAMERA=0). The original game only uses the C-stick in menus. In the field the follow camera
 * (TFollowCamera, yaw = Ninja angle at camera +0x30) now turns with the C-stick X axis, like modern 3D games.
 * Hooked at TFollowCamera_UpdateEyePosition (0x80024250), which TFollowCamera_Update calls only in its normal
 * follow branch (not during a camera override = cutscene), after the auto-follow / stick-turn yaw step, so the
 * eye position is built from the turned yaw this frame. Skipped while the player is locked:
 *   player +0x334 bit 0x100 - set while the Start menu (and other menus) hold the player; the game itself gates
 *     the camera-reset button on it (TObj_HasFlag334_100 in TFollowCamera_Update; seen set with the Start menu
 *     open, clear while walking, 2026-10-20)
 *   player +0x30 bits 0x100000 / 0x20 - the states in which TFollowCamera_Update skips its own yaw logic
 *   player +0x30 bit 0x10000 - a counter's menu holds the player (see cstick_camera)
 * C-stick X = the processed pad state 0x804A2938 (port 0) +0x18, s16 (high half; Y = low half), deadzoned by
 * the game. --- */
/* one turn per call: the dispatcher applies it (recomp_host_call); with PSO_PORT off the call then continues into
 * the recompiled body, whose entry check (pso_port_entry) must not turn again. A same-chunk jump reaches only the
 * entry check, which turns then. */
static int cstick_camera_dispatched;
static bool cstick_camera_on(void) {
    return hostgfx_cstick_camera() != 0;
}
/* C-stick Y zooms (2026-10-21): the eye is player position + the offset vector at camera +0xDC/+0xE0/+0xE4
 * turned by the yaw (UpdateEyePosition). The game sets that vector in TFollowCamera_ResetBehindPlayer and
 * rewrites the height +0xE0 every frame in the city, so the zoom keeps the game's own value of each component
 * (base) and writes base x zoom; a component the game changed since our last write becomes the new base.
 * Up = closer, down = farther (zoom 0.45 .. 1.8). The game's camera-reset button (TFollowCamera_Update: mask
 * from TFollowCamera_GetCameraResetButtonMask, 0x20000 or 0x10000, pressed bits at pad +0x4C) puts the yaw
 * behind the player before this hook runs; a press of either bit with the yaw exactly behind also resets the
 * zoom to 1. */
static u32 cstick_cam;                  /* the camera object the bases belong to */
static float cstick_zoom = 1.0f;
static float cstick_base[3], cstick_wrote[3];
static float gc_read_f32(CPUState* ctx, u32 a) { const u32 v = gc_read_u32(ctx, a); float f; memcpy(&f, &v, 4); return f; }
static void gc_write_f32(CPUState* ctx, u32 a, float f) { u32 v; memcpy(&v, &f, 4); gc_write_u32(ctx, a, v); }
#include "scene_culling.h"
/* the zoom of the follow camera while it runs, else 1 (port_Shadow_SetupProjectionAndLight: the shadow texture follows the unzoomed eye) */
static int cstick_zoom_live;
float host_cstick_zoom(void) {
    if (cstick_zoom_live <= 0) return 1.0f;
    cstick_zoom_live--;
    return cstick_zoom;
}
static void cstick_camera_zoom_apply(CPUState* ctx, u32 camera) {
    cstick_zoom_live = 2;
    if (camera != cstick_cam) {         /* a new camera (scene change): take its vector as it is */
        cstick_cam = camera;
        cstick_zoom = 1.0f;
        for (int i = 0; i < 3; i++) cstick_base[i] = cstick_wrote[i] = gc_read_f32(ctx, camera + 0xDCu + 4u * (u32)i);
    }
    for (int i = 0; i < 3; i++) {
        const u32 a = camera + 0xDCu + 4u * (u32)i;
        const float cur = gc_read_f32(ctx, a);
        if (cur != cstick_wrote[i]) cstick_base[i] = cur;   /* the game set it: its new value is the base */
        cstick_wrote[i] = cstick_base[i] * cstick_zoom;
        gc_write_f32(ctx, a, cstick_wrote[i]);
    }
}
/* --- First-person view (PC feature, 2026-11-20; pso_ep3_first_person_view.md). The launcher's Controller Setup has
 * an input "1st Person View" (default Tab, and the gamepad's right stick pressed in); each press switches the view
 * (hostgfx_fpv_take). It works only where the C-stick camera works: the option on, the follow camera running (not a
 * cutscene's camera override) and the player not held by a menu - cstick_camera() below marks each such frame
 * (fpv_avail). Elsewhere the game's own view shows, and the first-person view comes back by itself afterwards.
 *
 * The game keeps running its follow camera (zoom, collision). The picture's camera is replaced, as the debug free
 * camera does it: after
 * TCameraCtrl_Update (0x800203F4) the camera globals get our eye and look vector (0x80496568, 0x80496574), the game's
 * own ApplyLookAt makes them the current view, and the camera-to-world matrix 0x80496650 is rebuilt with the game's own
 * PSO3_Nj_InvertAndGetMatrix; at TCameraCtrl_Render (0x800202D0, which calls ApplyLookAt unless the update set the
 * controller's byte +0x1C - cleared here) they are written again.
 *   eye  = player position (+0x38) + the head's offset, measured at each draw of the player and smoothed (the walk
 *          animation bobs the head): the head node's matrix
 *          in the player's node matrix pool (+0xE0, 0x30 bytes a node, view space - what
 *          PSO3_TObjPlayer_GetNodeWorldPos 0x800D6C10 reads) times the view matrix that draw used
 *   look = the follow camera's own yaw (+0x30, turned half round), so the C-stick X turns the view through the
 *          game's yaw and it stops the moment the stick is let go; C-stick Y looks up and down (instead of zooming)
 *          by fpv_pitch. The yaw is held against the camera's own turning while the player walks (cstick_camera),
 *          and the camera block is given a camera straight behind the view, so the stick walks where the view looks
 *          (fpv_place).
 * The view is inside the player's own model, so that model is not shown: its two render passes (0x800D84D8,
 * 0x800D8808) run between the in-band markers 9 and 10, and the renderer drops the draws between them
 * (command_processor.cpp sPsoHideOwn; with Contact Shadows on they still reach the caster map, so the player keeps a
 * shadow). The passes still run, which keeps the node matrices fresh. Other players, NPCs and the player's own
 * drop shadow are untouched.
 * Not part of an input tape: ignored while a tape is replayed. Test aids: PSO_FPV_TEST="<pad frame>[ <pitch>[ <pad
 * frame>]]" switches it on at the first pad frame (and off at the second), PSO_FPV_LOG=1 prints the eye every 30
 * frames (=2: every frame) and, twice, every node's offset,
 * PSO_FPV_NODE=<n> picks another node. --- */
#define FPV_HEAD_NODE 58   /* the head (64-node player skeleton; 55 / 56 the neck, 57 the top of the head) */
#define FPV_EYE_UP 0.6f        /* the eyes above the head joint, and ahead of it along the view (a character is about 15 units tall) */
#define FPV_EYE_FORWARD 0.5f
#define FPV_BLOCK_BACK 40.0f    /* the camera the game is told about sits this far behind the eye (see fpv_place) */
unsigned long long host_pad_frame(void);
static int fpv_on;              /* the player's switch */
static int fpv_avail;           /* 2 right after the follow camera ran unlocked; counted down at each camera update */
static int fpv_view;            /* this frame's picture is first person */
static float fpv_pitch;         /* radians, up positive */
static float fpv_yaw;           /* heading of the view, atan2(x, z) */
/* head - player position, smoothed: the walk animation moves the head up and down by 0.65 units every 8 or 9 frames
 * (and a third of a unit sideways), and the view bobbed with it. Two equal low-pass steps in a row leave under 1% of
 * that and follow a lasting change (another pose) in about half a second. fpv_head_snap: take the next measure as it
 * is (the view was just switched on). */
static float fpv_head[3] = {0.f, 13.8f, 0.f}, fpv_head_mid[3] = {0.f, 13.8f, 0.f};
static int fpv_head_snap = 1;
#define FPV_HEAD_FOLLOW 0.06f
static u32 fpv_player;          /* the follow camera's player */
static u32 fpv_cam;             /* the follow camera (its yaw is the Ninja angle at +0x30) */
static u32 fpv_hold_cam, fpv_hold_yaw;   /* first person: the yaw that camera had after the last C-stick turn */
static u32 fpv_ctrl;            /* the camera controller (TCameraCtrl_Update's object) */
static int fpv_wrap_update, fpv_wrap_render;
static int fpv_node(void) {
    static int node = -1;
    if (node < 0) { const char* e = getenv("PSO_FPV_NODE"); node = e ? atoi(e) & 63 : FPV_HEAD_NODE; }
    return node;
}
static int fpv_ptr_ok(CPUState* ctx, u32 a, u32 size) { return a >= 0x80000000u && a + size <= GC_RAM_BASE + ctx->ram_size; }
/* once per camera update, before the game's own update: the input, and the test aid */
static void fpv_measure_head(CPUState* ctx, u32 player);
static void fpv_service(CPUState* ctx) {
    fpv_view = 0;
    if (fpv_avail > 0) fpv_avail--;
    if (!fpv_on) fpv_hold_cam = 0;
    int press = hostgfx_fpv_take() && !hostgfx_tape_replaying();
    float pitch = 0.f;
    {
        static int state;   /* 0 unread, 1 waiting to switch on, 2 done, 3 waiting to switch off */
        static unsigned long long at, off_at;
        static float test_pitch;
        if (state == 0) {
            state = 2;
            const char* e = getenv("PSO_FPV_TEST");
            if (e) {
                double p = 0.0;
                unsigned long long a = 0, b = 0;
                const int n = sscanf(e, "%llu %lf %llu", &a, &p, &b);
                if (n >= 1) { at = a; test_pitch = (float)p; off_at = n >= 3 ? b : 0; state = 1; }
            }
        }
        if (state == 1 && host_pad_frame() >= at && fpv_avail > 0) { state = off_at ? 3 : 2; press = !fpv_on; pitch = test_pitch; }
        else if (state == 3 && host_pad_frame() >= off_at && fpv_avail > 0) { state = 2; press = fpv_on; }
    }
    if (press && fpv_avail > 0) {
        fpv_on = !fpv_on;
        fpv_pitch = pitch;
        if (fpv_on) {   /* where the head is now: the node matrices and the view matrix of the last draw still go together */
            const u32 slot = gc_read_u32(ctx, 0x8057C368u);
            fpv_head_snap = 1;
            if (slot < 12 && fpv_player && gc_read_u32(ctx, 0x804A2D78u + 4u * slot) == fpv_player && fpv_ptr_ok(ctx, fpv_player, 0x100))
                fpv_measure_head(ctx, fpv_player);
        }
        printf("pso_recomp: first-person view %s\n", fpv_on ? "on" : "off"); fflush(stdout);
    }
}
/* the picture's camera: our eye and look vector into the camera globals; matrix: also rebuild the view matrix */
static int fpv_place(CPUState* ctx, int matrix) {
    const u32 p = fpv_player;
    const u32 slot = gc_read_u32(ctx, 0x8057C368u);
    if (slot >= 12 || !p || gc_read_u32(ctx, 0x804A2D78u + 4u * slot) != p || !fpv_ptr_ok(ctx, p, 0x100)) return 0;
    if (matrix && fpv_ptr_ok(ctx, fpv_cam, 0x40)) {
        /* The heading: the follow camera's yaw (+0x30, a Ninja angle: where the camera sits around the player, so the
         * view looks the opposite way). Not the direction from the camera's eye to its target: the game eases the eye
         * toward its place, and the view went on turning for about 20 frames after the C-stick was let go. */
        const u32 yaw = gc_read_u32(ctx, fpv_cam + 0x30u);
        fpv_yaw = (float)(s16)(u16)(yaw + 0x8000u) * (6.2831853f / 65536.0f);
    }
    float eye[3];
    for (u32 i = 0; i < 3; i++) eye[i] = gc_read_f32(ctx, p + 0x38u + 4u * i) + fpv_head[i];
    eye[0] += sinf(fpv_yaw) * FPV_EYE_FORWARD;   /* from the head joint to about where the eyes are */
    eye[1] += FPV_EYE_UP;
    eye[2] += cosf(fpv_yaw) * FPV_EYE_FORWARD;
    if (!(eye[0] == eye[0] && eye[1] == eye[1] && eye[2] == eye[2])) return 0;
    const float d[3] = {sinf(fpv_yaw) * cosf(fpv_pitch), sinf(fpv_pitch), cosf(fpv_yaw) * cosf(fpv_pitch)};
    for (u32 i = 0; i < 3; i++) { gc_write_f32(ctx, 0x80496568u + 4u * i, eye[i]); gc_write_f32(ctx, 0x80496574u + 4u * i, d[i]); }
    if (matrix) {
        /* The game takes "stick up" from the follow camera's own eye and target (the camera block at r13-0x5DB8: eye
         * +0x178, target +0x184) - an eased third-person eye that collision moves about, so its direction is not the
         * view's (6 degrees off at rest in play_1119_222018.q3) and the walk left the view's centre. The block gets a
         * camera straight behind the view instead: its eye FPV_BLOCK_BACK behind ours and level with it, ours as its
         * target. Room culling and the shadow texture, which read the block, keep a third-person eye as before. */
        const u32 block = gc_read_u32(ctx, ctx->gpr[13] - 0x5DB8u);
        if (fpv_ptr_ok(ctx, block, 0x190)) {
            const float back[3] = {eye[0] - sinf(fpv_yaw) * FPV_BLOCK_BACK, eye[1], eye[2] - cosf(fpv_yaw) * FPV_BLOCK_BACK};
            for (u32 i = 0; i < 3; i++) { gc_write_f32(ctx, block + 0x178u + 4u * i, back[i]); gc_write_f32(ctx, block + 0x184u + 4u * i, eye[i]); }
        }
    }
    if (matrix) {
        u32 gpr[32], lr = ctx->lr, ctr = ctx->ctr, cr = ctx->cr, xer = ctx->xer, fpscr = ctx->fpscr, pc = ctx->pc, gqr[8];
        f64 fpr[32], ps1[32];
        memcpy(gpr, ctx->gpr, sizeof gpr); memcpy(fpr, ctx->fpr, sizeof fpr); memcpy(ps1, ctx->ps1, sizeof ps1); memcpy(gqr, ctx->gqr, sizeof gqr);
        /* The follow camera has set the game's current view matrix itself. PSO3_TCameraCtrl_ApplyLookAt(controller, 0)
         * (0x80020684) sets it again from the camera globals - ours now - and PSO3_Nj_InvertAndGetMatrix (0x8002C440)
         * stores the inverse of the current view as the camera-to-world matrix 0x80496650, as the update itself did. */
        const u32 look[2] = {fpv_ctrl, 0};
        host_guest_call(ctx, 0x80020684u, 2, look);
        const u32 a[2] = {0x80496568u, 0x80496650u};
        host_guest_call(ctx, 0x8002C440u, 2, a);
        memcpy(ctx->gpr, gpr, sizeof gpr); memcpy(ctx->fpr, fpr, sizeof fpr); memcpy(ctx->ps1, ps1, sizeof ps1); memcpy(ctx->gqr, gqr, sizeof gqr);
        ctx->lr = lr; ctx->ctr = ctr; ctx->cr = cr; ctx->xer = xer; ctx->fpscr = fpscr; ctx->pc = pc;
        if (getenv("PSO_FPV_LOG")) {
            static unsigned n;
            if (n++ % (getenv("PSO_FPV_LOG")[0] == '2' ? 1u : 30u) == 0) { printf("  [fpv] eye %.2f %.2f %.2f head offset %.2f %.2f %.2f yaw %.3f pitch %.3f\n", eye[0], eye[1], eye[2], fpv_head[0], fpv_head[1], fpv_head[2], fpv_yaw, fpv_pitch); fflush(stdout); }
        }
    }
    return 1;
}
/* TCameraCtrl_Update while the switch is on: the game's update, then our camera. true = handled. */
static bool fpv_camera_update(CPUState* ctx) {
    if (!fpv_on || fpv_wrap_update) return false;
    const u32 ret = ctx->lr & ~3u;
    const u32 args[4] = { ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], ctx->gpr[6] };
    fpv_wrap_update = 1;
    host_guest_call(ctx, 0x800203F4u, 4, args);   /* through the dispatcher: its own hooks run (fpv_service among them) */
    fpv_wrap_update = 0;
    fpv_ctrl = args[0];
    fpv_view = fpv_avail == 2 && fpv_ptr_ok(ctx, fpv_ctrl, 0x1A0) && fpv_place(ctx, 1);
    /* The update set the controller's byte +0x1C, which makes TCameraCtrl_Render skip ApplyLookAt this frame (the
     * follow camera has set the view itself). Cleared, Render builds the view from the camera globals: ours. */
    if (fpv_view) mem_write8(ctx, fpv_ctrl + 0x1Cu, 0);
    ctx->pc = ret;
    return true;
}
/* after a draw of the player: where its head is, relative to its position */
static void fpv_measure_head(CPUState* ctx, u32 player) {
    const u32 pool = gc_read_u32(ctx, player + 0xE0u);
    if (!fpv_ptr_ok(ctx, pool, 64u * 0x30u)) return;
    float cam[12], pos[3];
    for (u32 i = 0; i < 12; i++) cam[i] = gc_read_f32(ctx, 0x80496650u + 4u * i);
    for (u32 i = 0; i < 3; i++) pos[i] = gc_read_f32(ctx, player + 0x38u + 4u * i);
    const int log_all = getenv("PSO_FPV_LOG") != NULL;
    static int logged;
    for (int n = log_all && logged < 2 ? 0 : fpv_node(); n < 64; n++) {
        const u32 m = pool + (u32)n * 0x30u;
        const float v[3] = { gc_read_f32(ctx, m + 0x0Cu), gc_read_f32(ctx, m + 0x1Cu), gc_read_f32(ctx, m + 0x2Cu) };
        float off[3];
        for (int i = 0; i < 3; i++) off[i] = cam[i * 4] * v[0] + cam[i * 4 + 1] * v[1] + cam[i * 4 + 2] * v[2] + cam[i * 4 + 3] - pos[i];
        if (log_all && logged < 2) printf("  [fpv] node %2d offset %8.2f %8.2f %8.2f\n", n, off[0], off[1], off[2]);
        if (n == fpv_node() && off[0] == off[0] && off[1] == off[1] && off[2] == off[2] && off[1] > 1.f && off[1] < 40.f &&
            off[0] * off[0] + off[2] * off[2] < 15.f * 15.f) {
            for (int i = 0; i < 3; i++) {
                if (fpv_head_snap) fpv_head[i] = fpv_head_mid[i] = off[i];
                else {
                    fpv_head_mid[i] += (off[i] - fpv_head_mid[i]) * FPV_HEAD_FOLLOW;
                    fpv_head[i] += (fpv_head_mid[i] - fpv_head[i]) * FPV_HEAD_FOLLOW;
                }
            }
            fpv_head_snap = 0;
        }
        if (!(log_all && logged < 2)) break;
    }
    if (log_all && logged < 2) { logged++; fflush(stdout); }
}
/* the local player's render passes while the picture is first person: not shown (markers 9 / 10). true = handled. */
static bool fpv_render(CPUState* ctx, u32 address) {
    if (!fpv_view || fpv_wrap_render || ctx->gpr[3] != fpv_player) return false;
    const u32 self = ctx->gpr[3], ret = ctx->lr & ~3u;
    const u32 a[1] = { self };
    fpv_wrap_render = 1;
    hostgfx_shadow_marker(ctx->ram, ctx->ram_size, 9);
    host_guest_call(ctx, address, 1, a);
    hostgfx_shadow_marker(ctx->ram, ctx->ram_size, 10);
    fpv_wrap_render = 0;
    if (address == 0x800D84D8u) fpv_measure_head(ctx, self);
    ctx->pc = ret;
    return true;
}

static void cstick_camera(CPUState* ctx) {
    if (!cstick_camera_on()) return;
    const u32 camera = ctx->gpr[3];
    if (!camera) return;
    const u32 player = gc_read_u32(ctx, camera + 0x1Cu);
    if (!player) return;
    /* 0x10000 of +0x30 (2026-11-20): set while a counter's menu holds the player (the lobby's Information Counter:
     * from the A press that opens it until B closes it; recording 1stperson_menu_test). The menu reads the C-stick
     * itself, and until then the stick turned and zoomed the camera behind it as well. */
    const bool locked = (gc_read_u32(ctx, player + 0x334u) & 0x100u) ||          /* Start menu / menu holds the player */
                        (gc_read_u32(ctx, player + 0x30u) & (0x100000u | 0x10000u | 0x20u));
    if (!locked) {
        fpv_avail = 2;                                                   /* first-person view may show this frame */
        fpv_player = player;
        fpv_cam = camera;
        const u32 stick = gc_read_u32(ctx, 0x804A2938u + 0x18u);
        const s16 cx = (s16)(stick >> 16), cy = (s16)stick;
        const bool reset_pressed = (gc_read_u32(ctx, 0x804A2938u + 0x4Cu) & 0x30000u) != 0;
        /* First person: the view turns only with the C-stick. The follow camera also turns its yaw by itself while the
         * player walks (toward behind the player's facing: the view swung by up to 9 degrees when a walk began, and
         * along walls), so the yaw of the last frame is put back first. The camera-reset button keeps the game's. */
        if (fpv_on && fpv_hold_cam == camera && !reset_pressed) gc_write_u32(ctx, camera + 0x30u, fpv_hold_yaw);
        if (cx <= -16 || cx >= 16) {                                     /* small deflections: none */
            const s32 turn = (s32)cx * 6;                                /* full tilt ~ 0x220 (3 deg) per frame */
            const u32 yaw = (gc_read_u32(ctx, camera + 0x30u) - (u32)turn) & 0xFFFFu;
            gc_write_u32(ctx, camera + 0x30u, yaw);
        }
        if (fpv_on) { fpv_hold_cam = camera; fpv_hold_yaw = gc_read_u32(ctx, camera + 0x30u); }
        static int zoom_on = -1;   /* PSO_CSTICK_ZOOM=0: turn only (replays of sessions recorded before the zoom) */
        if (zoom_on < 0) { const char* e = getenv("PSO_CSTICK_ZOOM"); zoom_on = !(e && e[0] == '0'); }
        if (fpv_on && (cy <= -16 || cy >= 16)) {                         /* first person: look up / down, ~2 deg per frame */
            fpv_pitch -= (float)cy * (0.035f / 90.0f);                   /* processed Y: up is negative */
            if (fpv_pitch > 1.25f) fpv_pitch = 1.25f;
            if (fpv_pitch < -1.25f) fpv_pitch = -1.25f;
        }
        if (zoom_on && !fpv_on && (cy <= -16 || cy >= 16)) {             /* full tilt ~ 2 % per frame */
            cstick_zoom *= 1.0f + (float)cy * (0.02f / 127.0f);   /* processed Y: up is negative */
            if (cstick_zoom < 0.45f) cstick_zoom = 0.45f;
            if (cstick_zoom > 1.8f) cstick_zoom = 1.8f;
        }
        const u32 behind = (gc_read_u32(ctx, player + 0x60u) + 0x8000u) & 0xFFFFu;
        if (reset_pressed && (gc_read_u32(ctx, camera + 0x30u) & 0xFFFFu) == behind)
            { cstick_zoom = 1.0f; fpv_pitch = 0.0f; }                    /* the game's camera reset: zoom and pitch too */
    }
    cstick_camera_zoom_apply(ctx, camera);
    if (getenv("PSO_CSTICK_LOG")) {   /* test aid: one line per 30 calls */
        static unsigned n;
        if (n++ % 30 == 0)
            printf("  [cstick] stick %08X zoom %.3f offset %.1f %.1f %.1f yaw %04X\n", gc_read_u32(ctx, 0x804A2938u + 0x18u),
                   cstick_zoom, cstick_wrote[0], cstick_wrote[1], cstick_wrote[2], gc_read_u32(ctx, camera + 0x30u) & 0xFFFFu);
    }
}

/* Depth of field focuses on the player while the follow camera runs: the live eye (+0x178) and target (+0x184) of the
 * camera block at r13-0x5DB8 already include zoom and collision. Read only. */
static void dof_publish_camera(CPUState* ctx) {
    const u32 block = gc_read_u32(ctx, ctx->gpr[13] - 0x5DB8u);
    if (!block) return;
    float sum = 0.f;
    for (u32 i = 0; i < 3; i++) {
        const float d = gc_read_f32(ctx, block + 0x184u + 4u * i) - gc_read_f32(ctx, block + 0x178u + 4u * i);
        sum += d * d;
    }
    hostgfx_dof_camera(sqrtf(sum));
}

/* --- debug window "Story" tab (pso_ep3_story_tab_plan.md). PC/debug feature, so it lives here. Requests come from
 * pso_gfx.dll (pso_gfx_story_poll; for headless tests also PSO_STORY_TEST=<call count>:<request hex>):
 *   0x01SSCCCC  chapter jump: side SS (0 Hunters, 1 Arkz), chapter index CCCC (0 = chapter 1)
 *   0x02000000  open the retail debug battle launcher (TCard00_Select, card mode 0x1A)
 * They run at the entry of TCameraCtrl_Update (0x800203F4, once per frame in the story city / battle), on the game
 * thread, and only while allowed: story mode (r13-0x440C = 0x8057DB14 == 2), scene 0x0E, sub-scene 0 (the city).
 * The chapter jump is the retail scenario debugger's own sequence (TCCScenarioDebug_Page10_JumpToBattleInput
 * 0x802E3054, "CHANGE CHAPTER", R+A):
 *   1. Scenario_GetCurrent (0x802CBF58): delete its UI object at +0x84 (UIObject_MarkForDelete 0x80017B74)
 *   2. GlobalFlag_AssignForCurrentGameData (0x802D3048): clear the story flags (fresh chapter state)
 *   3. DeckID_Set(0x2E Hunters / 0x2F Arkz, chapter) (0x80296C98): the side's chapter counter
 *   4. story side word r13-0x4408 (0x8057DB18)
 *   5. CardMode_ExitCardGame (0x80230380): leave and reload the city of the new chapter
 * The battle launcher is CardMode_Change(0x1A) (0x8023046C: remembers the mode to return to, sets the next card mode
 * r13-0x43E8 and switches the area), the game's own way into a card mode. --- */
#define STORY_MODE_WORD 0x8057DB14u
#define STORY_SIDE_WORD 0x8057DB18u
static u32 story_calls;
extern int debug_teleported;   /* set by a debug teleport (defined with the noclip code) */
static void noclip_place(CPUState* ctx, u32 player);   /* debug Misc tab noclip (defined with the hide-player hook) */
static int debug_side_restore, debug_side_wait;   /* story side word + 1 to put back after a debug city teleport */
static int story_dispatched;   /* as cstick_camera_dispatched: one service per call */
static bool story_allowed(CPUState* ctx) {
    return gc_read_u32(ctx, STORY_MODE_WORD) == 2u && gc_read_u32(ctx, 0x80496520u) == 0x0Eu &&
           gc_read_u32(ctx, 0x8057CB84u) == 0u;
}
static void story_service_body(CPUState* ctx, int test_req, bool wanted);
/* request 0x03000000 / 0x03000001: "unlock all story characters" cheat on / off. Story characters are cards (Guykild =
 * card 5); the 24 ids (12 Hunters, 12 Arkz) are the u16 table at 0x804245F0 the Deck Edit character list reads.
 * On: every one the player owns 0 of gets one copy, the way give_or_take_card does it (GetBattleStats 0x802A25A4,
 * Stats_Unscramble 0x802A1FB4, CardCount_Add 0x802A21A4, Stats_Scramble 0x802A2004; count byte = stats + 4 + id).
 * Off: removes only the copies this cheat added in this run (CardCount_Remove 0x802A2108). A memory-card save keeps
 * them like any other card. */
/* request 0x07CCIIII: give the local player CC copies (1..99) of card IIII, the way story_unlock_characters does
 * (GetBattleStats, Unscramble, CardCount_Add per copy - it stops at the rarity's limit - Scramble, then resync the
 * player's card slots). Debug Battle tab "Give card"; for testing new cards from a modpack (they need to be owned to
 * go into a deck). A memory-card save keeps them. */
static void debug_give_card(CPUState* ctx, u32 card, u32 copies) {
    const u32 stats = host_guest_call(ctx, 0x802A25A4u, 0, NULL);
    const u32 a1[1] = {card};
    const u32 rec = card && card <= 0x2EFu ? host_guest_call(ctx, 0x8023D5C8u, 1, a1) : 0;   /* GetRecordById */
    if (!stats || rec < GC_RAM_BASE || rec >= GC_RAM_BASE + ctx->ram_size) {
        printf("pso_recomp: debug: give card %u refused (no save data or no such card)\n", card); return;
    }
    const u32 s[1] = {stats};
    host_guest_call(ctx, 0x802A1FB4u, 1, s);
    int added = 0;
    for (u32 i = 0; i < copies && i < 99; i++) {
        const u32 a[2] = {stats, card};
        if (!host_guest_call(ctx, 0x802A21A4u, 2, a)) break;
        added++;
    }
    const u32 cb = stats + 4u + card;
    const u32 owned = (gc_read_u32(ctx, cb & ~3u) >> (8u * (3u - (cb & 3u)))) & 0xFFu;
    host_guest_call(ctx, 0x802A2004u, 1, s);
    const u32 p[1] = {gc_read_u32(ctx, 0x8057C368u)};
    host_guest_call(ctx, 0x802999A0u, 1, p);
    printf("pso_recomp: debug: give card %u x%u -> owned %u\n", card, copies, owned);
    (void)added;
}
/* Mod Testing mode: every card of the loaded table (modpack new cards included, ids 1..0x2EF, the save's collection
 * range) as many times as the game allows, the way debug_give_card adds one card: GetBattleStats, Unscramble,
 * CardCount_Add until it refuses (the rarity's limit), Scramble, resync the player's card slots. The memory cards are a
 * throwaway copy in this mode (launcher_boot.c), so nothing of it reaches the real save. */
static void testing_give_all_cards(CPUState* ctx) {
    const u32 stats = host_guest_call(ctx, 0x802A25A4u, 0, NULL);
    if (!stats) { printf("pso_recomp: mod testing: no save data, cards not added\n"); return; }
    const u32 s[1] = {stats};
    host_guest_call(ctx, 0x802A1FB4u, 1, s);
    int cards = 0, copies = 0;
    for (u32 id = 1; id <= 0x2EFu; id++) {
        const u32 a1[1] = {id};
        const u32 rec = host_guest_call(ctx, 0x8023D5C8u, 1, a1);   /* GetRecordById */
        if (rec < GC_RAM_BASE || rec >= GC_RAM_BASE + ctx->ram_size) continue;
        int added = 0;
        for (int i = 0; i < 99; i++) {
            const u32 a[2] = {stats, id};
            if (!host_guest_call(ctx, 0x802A21A4u, 2, a)) break;
            added++;
        }
        if (added) { cards++; copies += added; }
    }
    host_guest_call(ctx, 0x802A2004u, 1, s);
    const u32 p[1] = {gc_read_u32(ctx, 0x8057C368u)};
    host_guest_call(ctx, 0x802999A0u, 1, p);
    printf("pso_recomp: mod testing: added %d copies of %d cards (every card, up to its limit)\n", copies, cards);
}
static u16 story_unlocked[24];
static int story_unlocked_n;
static void story_unlock_characters(CPUState* ctx, bool undo) {
    const u32 stats = host_guest_call(ctx, 0x802A25A4u, 0, NULL);
    if (!stats) return;
    const u32 s[1] = {stats};
    host_guest_call(ctx, 0x802A1FB4u, 1, s);
    int n = 0;
    if (undo) {
        for (int i = 0; i < story_unlocked_n; i++) {
            const u32 a[2] = {stats, story_unlocked[i]};
            host_guest_call(ctx, 0x802A2108u, 2, a);
        }
        n = story_unlocked_n;
        story_unlocked_n = 0;
        const u32 p[1] = {gc_read_u32(ctx, 0x8057C368u)};   /* as give_or_take_card: resync the local player's slots */
        host_guest_call(ctx, 0x802999A0u, 1, p);
    } else {
        for (u32 i = 0; i < 24; i++) {
            const u32 at = 0x804245F0u + i * 2u;
            const u16 id = (u16)(gc_read_u32(ctx, at & ~3u) >> ((at & 2u) ? 0 : 16));
            if (id == 0 || id > 0x2F0u) continue;
            const u32 cb = stats + 4u + id;
            if ((gc_read_u32(ctx, cb & ~3u) >> (8u * (3u - (cb & 3u)))) & 0xFFu) continue;   /* owned already */
            const u32 a[2] = {stats, id};
            if (host_guest_call(ctx, 0x802A21A4u, 2, a) && story_unlocked_n < 24) story_unlocked[story_unlocked_n++] = id;
            n++;
        }
    }
    host_guest_call(ctx, 0x802A2004u, 1, s);
    printf("pso_recomp: story: %s %d story character card(s)\n", undo ? "removed" : "unlocked", n);
}
/* nothing at all happens unless the debug window's Story tab is on screen (pso_gfx_story_wanted) or a headless
 * test request is due: no guest calls, no register save. Runs BEFORE the original TCameraCtrl_Update, so every register the guest calls below change (r3 = the
 * function's camera object, ...) must be put back: a status read every 16th frame once left r3 = 0x2F and
 * the 3D camera flickered (2026-10-20) */
unsigned long long host_pad_frame(void);   /* clip.h */
/* PSO_ITEM_LOAD_TRACE=1 (test aid): changes of the item model / texture loading state, once per frame: the load tasks
 * under r13-0x5AC4 (TCardTexLoadTask: +0x1C slot, +0x20 state, +0x24 model member, +0x28 texture member, +0x3C
 * texture list), the model / texture handles r13-0x5AA8 / -0x5AAC (+0x18 state, +0x20 member, +0x1C bits) and the
 * read lock r13-0x5AB0 */
static void item_load_trace(CPUState* ctx) {
    static int on = -1;
    if (on < 0) on = getenv("PSO_ITEM_LOAD_TRACE") != NULL;
    if (!on) return;
    char line[512];
    int n = 0;
    const u32 parent = gc_read_u32(ctx, 0x80581F20u - 0x5AC4u);
    const u32 mh = gc_read_u32(ctx, 0x80581F20u - 0x5AA8u), th = gc_read_u32(ctx, 0x80581F20u - 0x5AACu);
    n += snprintf(line + n, sizeof line - (size_t)n, "lock %u model h %u/%d/%X tex h %u/%d/%X tasks:", gc_read_u32(ctx, 0x80581F20u - 0x5AB0u),
                  mh ? gc_read_u32(ctx, mh + 0x18) : 99, mh ? (s32)gc_read_u32(ctx, mh + 0x20) : -1, mh ? gc_read_u32(ctx, mh + 0x1C) : 0,
                  th ? gc_read_u32(ctx, th + 0x18) : 99, th ? (s32)gc_read_u32(ctx, th + 0x20) : -1, th ? gc_read_u32(ctx, th + 0x1C) : 0);
    if (parent >= 0x80000000u && parent < (GC_RAM_BASE + ctx->ram_size)) {
        u32 t = gc_read_u32(ctx, parent + 0x14);
        for (int i = 0; i < 12 && t >= 0x80000000u && t < (GC_RAM_BASE + ctx->ram_size) && n < 440; i++) {
            n += snprintf(line + n, sizeof line - (size_t)n, " [slot %u st %u m %d t %d cm %X tl %X]", gc_read_u32(ctx, t + 0x1C),
                          gc_read_u32(ctx, t + 0x20), (s32)gc_read_u32(ctx, t + 0x24), (s32)gc_read_u32(ctx, t + 0x28),
                          gc_read_u32(ctx, t + 0x2C), gc_read_u32(ctx, t + 0x3C));
            t = gc_read_u32(ctx, t + 0x0C);   /* next sibling (TObject +0x0C) */
        }
    }
    if (item_skin_last_item)   /* the last TItem LookupEffectId saw: +0xF4 model (Item_ApplyDefFromId), +0x17A slot */
        n += snprintf(line + n, sizeof line - (size_t)n, " item %08X f4 %X slot %d tl %X", item_skin_last_item,
                      gc_read_u32(ctx, item_skin_last_item + 0xF4), (s16)(gc_read_u32(ctx, item_skin_last_item + 0x178) & 0xFFFF),
                      gc_read_u32(ctx, item_skin_last_item + 0x24));
    const u32 done = gc_read_u32(ctx, 0x80581F20u - 0x5AC0u);   /* finished tasks: what the item drawer reads */
    if (done >= 0x80000000u && done < (GC_RAM_BASE + ctx->ram_size)) {
        n += snprintf(line + n, sizeof line - (size_t)n, " done:");
        u32 t = gc_read_u32(ctx, done + 0x14);
        for (int i = 0; i < 12 && t >= 0x80000000u && t < (GC_RAM_BASE + ctx->ram_size) && n < 480; i++) {
            const u32 slot = gc_read_u32(ctx, t + 0x1C), buf = gc_read_u32(ctx, 0x80581F20u - 0x5AA4u) + slot * 0x2C00u;
            u32 sum = 2166136261u;   /* FNV-1a of the slot's decoded model (0x2C00 bytes) */
            if (slot < 12 && buf >= 0x80000000u && buf + 0x2C00u <= (GC_RAM_BASE + ctx->ram_size))
                for (u32 k = 0; k < 0x2C00u; k++) sum = (sum ^ ctx->ram[buf + k - GC_RAM_BASE]) * 16777619u;
            n += snprintf(line + n, sizeof line - (size_t)n, " [%u m %d cm %X tl %X sum %08X]", slot,
                          (s32)gc_read_u32(ctx, t + 0x24), gc_read_u32(ctx, t + 0x2C), gc_read_u32(ctx, t + 0x3C), sum);
            t = gc_read_u32(ctx, t + 0x0C);
        }
    }
    static char last[512];
    if (strcmp(line, last)) {
        snprintf(last, sizeof last, "%s", line);
        printf("  [itemload] pad %llu %s\n", host_pad_frame(), line);
        fflush(stdout);
    }
}
static void card_test_log(CPUState* ctx);   /* card test harness (defined with the Battle tab requests) */
static void story_service(CPUState* ctx) {
    story_calls++;
    item_load_trace(ctx);
    noclip_place(ctx, 0);
    int test_req = 0;
    {   /* headless test: PSO_STORY_TEST=<call count>:<request hex>[,<call count>:<request hex>...] (up to 8) */
        static int tests = -1;
        static u32 at[8], code[8];
        if (tests < 0) {
            const char* e = getenv("PSO_STORY_TEST");
            tests = 0;
            while (e && tests < 8 && sscanf(e, "%u:%x", &at[tests], &code[tests]) == 2) {
                tests++;
                e = strchr(e, ',');
                if (e) e++;
            }
        }
        for (int i = 0; i < tests; i++) if (story_calls == at[i]) test_req = (int)code[i];
    }
    {   /* PSO_DEBUG_REQUEST_AT=<pad frame>:<request hex>[,...] (test aid): the same requests by pad frame (PADRead calls
         * since the start of the run), e.g. 0x04000000 | seat << 20 | hand slot (0-5) << 16 | card = the Battle tab's
         * hand override after a replayed recording ends */
        static char spec[256];
        static int init;
        if (!init) { init = 1; const char* e = getenv("PSO_DEBUG_REQUEST_AT"); snprintf(spec, sizeof spec, "%s", e ? e : ""); }
        if (!test_req && spec[0]) {
            const unsigned long long at = strtoull(spec, NULL, 0);
            const char* colon = strchr(spec, ':');
            if (colon && at && host_pad_frame() >= at) {
                test_req = (int)strtoul(colon + 1, NULL, 16);
                printf("pso_recomp: debug: request %08X at pad frame %llu (PSO_DEBUG_REQUEST_AT)\n", (unsigned)test_req, host_pad_frame());
                const char* next = strchr(spec, ',');
                memmove(spec, next ? next + 1 : spec + strlen(spec), strlen(next ? next + 1 : "") + 1);
            }
        }
    }
    if (debug_side_restore && ++debug_side_wait > 2) {   /* a city teleport's load has run: story side back */
        gc_write_u32(ctx, STORY_SIDE_WORD, (u32)(debug_side_restore - 1));
        debug_side_restore = 0; debug_side_wait = 0;
    }
    {   /* Mod Testing mode: every card, once per boot, the first time the player is in the offline story city */
        static int given;
        if (!given && !test_req && host_mod_testing() && story_allowed(ctx)) { given = 1; test_req = 0x08000000; }
    }
    card_test_log(ctx);
    const bool wanted = hostgfx_story_wanted() != 0;
    if (!wanted && !test_req) return;
    u32 gpr[32], lr = ctx->lr, ctr = ctx->ctr, cr = ctx->cr, xer = ctx->xer, fpscr = ctx->fpscr, pc = ctx->pc, gqr[8];
    f64 fpr[32], ps1[32];
    memcpy(gpr, ctx->gpr, sizeof gpr); memcpy(fpr, ctx->fpr, sizeof fpr); memcpy(ps1, ctx->ps1, sizeof ps1);
    memcpy(gqr, ctx->gqr, sizeof gqr);
    story_service_body(ctx, test_req, wanted);
    memcpy(ctx->gpr, gpr, sizeof gpr); memcpy(ctx->fpr, fpr, sizeof fpr); memcpy(ctx->ps1, ps1, sizeof ps1);
    memcpy(ctx->gqr, gqr, sizeof gqr);
    ctx->lr = lr; ctx->ctr = ctr; ctx->cr = cr; ctx->xer = xer; ctx->fpscr = fpscr; ctx->pc = pc;
}
/* --- debug window "Battle" tab (hand override) and Misc "Map teleport" (pso_ep3_debug_battle_maps.md). Requests share
 * the Story channel (pso_gfx_story_poll) and run in story_service on the game thread:
 *   0x04 S I CCCC  hand override: seat S (bits 20-21), hand slot I (bits 16-18), card id CCCC; offline battles only
 *   0x05 AA VVVV   teleport: area AA (0 city, 1 battle stage, 15 lobby), variant VVVV
 *   0x06 00 SSSS   next battle stage override: SSSS = stage + 1 (0 = off); applied in CardMode_SetNext
 * Offline battle server: r13-0x4158 (0x8057DDC8) -> wrapper, +0x44 -> TCardServer (vtable 0x8047B208 at +0x18); seat
 * session = server+0xE00+4*seat; hand handles s16[6] at session+0x62; deck = session+0x84; deck slot s: card id
 * s16 at deck+0x14+8s, state u32 at deck+0x18+8s (0 draw pile, 2 hand, 4 discard); draw order s16 handles at
 * deck+0x10C, still to draw [deck+0x14C .. deck+0x10); handle = deck slot | deck+4 (seat << 8). The display side
 * keeps its own copy of the deck's card ids: [0x804D6C30 + 4*seat] + 0x18C + 0x14 + 2s (PSO3_CardRef_ToDeckCardId
 * 0x8022C7E0). The hand display builds a card's look when a NEW handle enters the hand, so an override swaps in a
 * draw-pile slot carrying the new card (the old card goes back to the draw pile in that slot's place) and publishes
 * the hand (PSO3_Player_PublishState 0x8023BD98, PSO3_Player_PublishCardTable 0x8023BBD8). --- */
static u16 gc_read_u16(CPUState* ctx, u32 a) { return (u16)((ctx->ram[a - GC_RAM_BASE] << 8) | ctx->ram[a - GC_RAM_BASE + 1]); }
static void gc_write_u16(CPUState* ctx, u32 a, u16 v) { ctx->ram[a - GC_RAM_BASE] = (u8)(v >> 8); ctx->ram[a - GC_RAM_BASE + 1] = (u8)v; }
static bool guest_ptr(CPUState* ctx, u32 p) { return p >= 0x80000000u && p < (GC_RAM_BASE + ctx->ram_size); }
static u32 debug_battle_server(CPUState* ctx) {
    if (gc_read_u32(ctx, 0x80496520u) != 0x0Eu || gc_read_u32(ctx, 0x8057B4F0u) != 0) return 0;   /* offline battle */
    const u32 w = gc_read_u32(ctx, 0x8057DDC8u);
    if (!guest_ptr(ctx, w)) return 0;
    const u32 s = gc_read_u32(ctx, w + 0x44u);
    return guest_ptr(ctx, s) && gc_read_u32(ctx, s + 0x18u) == 0x8047B208u ? s : 0;
}
static int debug_stage_override;   /* stage + 1, 0 = off */
static void debug_status(CPUState* ctx) {
    int st[32];
    for (int i = 0; i < 32; i++) st[i] = -1;
    const u32 srv = debug_battle_server(ctx);
    st[0] = srv != 0;
    st[1] = (int)gc_read_u32(ctx, 0x80496520u);                     /* scene */
    st[2] = (int)gc_read_u32(ctx, 0x8057CC28u);                     /* area (r13-0x52F8) */
    st[3] = (int)(signed char)ctx->ram[0x8057DB39u - GC_RAM_BASE];  /* card mode (r13-0x43E7) */
    st[4] = debug_stage_override;
    st[5] = story_allowed(ctx);
    for (u32 seat = 0; srv && seat < 4; seat++) {
        const u32 ses = gc_read_u32(ctx, srv + 0xE00u + 4u * seat);
        if (!guest_ptr(ctx, ses)) continue;
        const u32 deck = gc_read_u32(ctx, ses + 0x84u);
        if (!guest_ptr(ctx, deck)) continue;
        for (u32 k = 0; k < 6; k++) {
            const s16 h = (s16)gc_read_u16(ctx, ses + 0x62u + 2u * k);
            st[8 + seat * 6 + k] = h < 0 || (h & 0xFF) >= 31 ? -2 : (s16)gc_read_u16(ctx, deck + 0x14u + 8u * (u32)(h & 0xFF));
        }
    }
    hostgfx_battle_status(st, 32);
    static int names_sent;   /* card names once the card table is loaded */
    if (!names_sent) {
        static char text[0x2F1 * 32];
        size_t n = 0;
        int found = 0;
        for (u32 id = 1; id < 0x2F1; id++) {
            const u32 a[1] = {id};
            const u32 rec = host_guest_call(ctx, 0x8023D5C8u, 1, a);      /* PSO3_CardTable_GetRecordById */
            if (!guest_ptr(ctx, rec)) continue;
            const u32 type = ctx->ram[rec + 0x44u - GC_RAM_BASE];
            if (type < 2 || type > 5) continue;                           /* hand cards only: no story characters */
            char name[21] = {0};
            for (int i = 0; i < 20; i++) {
                const u8 c = ctx->ram[rec + 0xA0u + (u32)i - GC_RAM_BASE];
                if (!c) break;
                name[i] = c >= 32 && c < 127 ? (char)c : '?';
            }
            n += (size_t)snprintf(text + n, sizeof text - n, "%u\t%u\t%s\n", id, type, name);
            found++;
        }
        if (found > 50) { hostgfx_card_names(text); names_sent = 1; printf("pso_recomp: debug: %d card names for the Battle tab\n", found); }
    }
}
/* A creature card put into a hand or deck by the debug overrides: its figure class must be loaded (see the comment) */
static void debug_load_figure_class(CPUState* ctx, u32 card) {
    /* A creature's figure class is loaded once per battle for the cards in the decks
     * (PSO3_SysInit_DeckCardModules_Init 80212334: rows {ClassInit, release, Create, card id, use count, module} at
     * 0x80473134, found by PSO3_ModuleTable_FindById 80212574 through the card aliases). A creature put into the hand
     * here was not in a deck then: load its class now, unless a row sharing that ClassInit is already in use. */
    const u32 fa[2] = {0x80473134u, card};
    const u32 row = host_guest_call(ctx, 0x80212574u, 2, fa);
    const int alias = host_card_alias((int)card);
    const u32 row_card = guest_ptr(ctx, row) ? gc_read_u32(ctx, row + 0xCu) : 0;
    if (guest_ptr(ctx, row) && (row_card == card || (alias > 0 && row_card == (u32)alias)) && gc_read_u32(ctx, row + 0x10u) == 0) {
        const u32 init = gc_read_u32(ctx, row);
        bool loaded = false;
        for (u32 r = 0x80473134u; gc_read_u32(ctx, r + 8u) != 0 && !loaded; r += 0x18u)
            loaded = gc_read_u32(ctx, r) == init && (s32)gc_read_u32(ctx, r + 0x10u) > 0;
        gc_write_u32(ctx, row + 0x10u, 1);
        if (!loaded && init) host_guest_call(ctx, init, 0, NULL);
        printf("pso_recomp: debug: figure class of card %u %s\n", card, loaded ? "already loaded" : "loaded");
    }
}
static void debug_hand_override(CPUState* ctx, u32 seat, u32 k, u32 card) {
    const u32 srv = debug_battle_server(ctx);
    if (!srv) { printf("pso_recomp: debug: hand override refused (not in an offline battle)\n"); return; }
    const u32 ses = gc_read_u32(ctx, srv + 0xE00u + 4u * seat);
    const u32 deck = guest_ptr(ctx, ses) ? gc_read_u32(ctx, ses + 0x84u) : 0;
    const u32 view = gc_read_u32(ctx, 0x804D6C30u + 4u * seat);
    const u32 a1[1] = {card};
    const u32 rec = host_guest_call(ctx, 0x8023D5C8u, 1, a1);
    if (!guest_ptr(ctx, deck) || k >= 6 || !guest_ptr(ctx, rec)) { printf("pso_recomp: debug: hand override refused (seat %u slot %u card %u)\n", seat, k + 1, card); return; }
    const s16 h = (s16)gc_read_u16(ctx, ses + 0x62u + 2u * k);
    if (h < 0 || (h & 0xFF) >= 31) { printf("pso_recomp: debug: hand slot %u of seat %u is empty\n", k + 1, seat); return; }
    const u32 old = (u32)h & 0xFFu, n = gc_read_u32(ctx, deck + 0x10u), at = gc_read_u32(ctx, deck + 0x14Cu);
    int pick = -1, order = -1;
    for (u32 i = at; i < n && i < 32 && pick < 0; i++) {   /* a draw-pile slot still waiting to be drawn */
        const u32 s = gc_read_u16(ctx, deck + 0x10Cu + 2u * i) & 0xFFu;
        if (s != old && s < 31 && gc_read_u32(ctx, deck + 0x18u + 8u * s) == 0) { pick = (int)s; order = (int)i; }
    }
    for (u32 s = 0; s < 31 && pick < 0; s++)                 /* else a discarded one */
        if (s != old && gc_read_u32(ctx, deck + 0x18u + 8u * s) == 4) pick = (int)s;
    const u32 base = gc_read_u32(ctx, deck + 4u);
    if (pick < 0) {   /* nothing to swap in: change the card in place (its look updates when the hand is rebuilt) */
        gc_write_u16(ctx, deck + 0x14u + 8u * old, (u16)card);
        if (guest_ptr(ctx, view)) gc_write_u16(ctx, view + 0x18Cu + 0x14u + 2u * old, (u16)card);
        printf("pso_recomp: debug: seat %u hand slot %u -> card %u (in place)\n", seat, k + 1, card);
    } else {
        const u32 s = (u32)pick;
        gc_write_u16(ctx, deck + 0x14u + 8u * s, (u16)card);
        if (guest_ptr(ctx, view)) gc_write_u16(ctx, view + 0x18Cu + 0x14u + 2u * s, (u16)card);
        gc_write_u32(ctx, deck + 0x18u + 8u * old, order >= 0 ? 0u : 4u);
        gc_write_u32(ctx, deck + 0x18u + 8u * s, 2u);
        if (order >= 0) gc_write_u16(ctx, deck + 0x10Cu + 2u * (u32)order, (u16)(base | old));
        gc_write_u16(ctx, ses + 0x62u + 2u * k, (u16)(base | s));
        printf("pso_recomp: debug: seat %u hand slot %u -> card %u (deck slot %u replaces %u)\n", seat, k + 1, card, s, old);
    }
    const u32 p0[2] = {ses, 1};
    host_guest_call(ctx, 0x8023BD98u, 2, p0);   /* PSO3_Player_PublishState */
    host_guest_call(ctx, 0x8023BBD8u, 2, p0);   /* PSO3_Player_PublishCardTable (forced) */
    debug_load_figure_class(ctx, card);
}
/* stages 10 (MapMan) and 16 (n_map_13): their files are not on the disc and loading them crashes the game, unless a
 * modpack supplies the scene (a Caelum Modkit New Scene, pso_ep3_new_scenes.md) */
static bool debug_stage_ok(u32 stage) {
    u32 off, len;
    if (stage == 10u) return host_fst_find_exact("Scene/MapMann.rel", &off, &len) || host_fst_find_exact("MapMann.rel", &off, &len);
    if (stage == 16u) return host_fst_find_exact("Scene/n_map_13n.rel", &off, &len) || host_fst_find_exact("n_map_13n.rel", &off, &len);
    return stage <= 0x12u;
}
static void debug_teleport(CPUState* ctx, u32 area, u32 variant) {
    const u32 scene = gc_read_u32(ctx, 0x80496520u);
    if ((area == 1 && (!variant || !debug_stage_ok(variant - 1))) || (area != 0 && area != 1 && area != 15)) {
        printf("pso_recomp: debug: teleport refused (area %u variant %u)\n", area, variant); return;
    }
    if (scene != 0x0Eu) { printf("pso_recomp: debug: teleport refused (scene %u, offline play only)\n", scene); return; }
    if (area == 1) {                               /* battle stage: the game's own way into a card mode */
        const u32 m[1] = {variant ? variant - 1 : 0};
        host_guest_call(ctx, 0x8023046Cu, 1, m);   /* CardMode_Change(stage) */
    } else {
        if (area == 0 && variant <= 2) {   /* the city follows the story side word (PSO3_Area_SetCurrent): set it for
                                              this load only, put back on the next frame (debug_side_restore) */
            debug_side_restore = (int)gc_read_u32(ctx, STORY_SIDE_WORD) + 1;
            gc_write_u32(ctx, STORY_SIDE_WORD, variant);
        }
        const u32 a[2] = {0x804A9F20u, area};
        host_guest_call(ctx, 0x8013240Cu, 2, a);   /* AreaRef_SetArea */
        gc_write_u32(ctx, 0x804A7D38u + 12u * area + 4u, variant);
        gc_write_u32(ctx, 0x8057C058u, 1u);        /* r13-0x5EC8: area change request (PSO3_Global_Set5ec8One) */
    }
    debug_teleported = 1;
    printf("pso_recomp: debug: teleport area %u variant %u\n", area, variant);
}
/* CardMode_SetNext(mode): with a stage override set, a battle stage mode (0..0x12) becomes the chosen stage */
static int stage_dispatched;
static void debug_stage_hook(CPUState* ctx) {
    if (debug_stage_override > 0 && ctx->gpr[3] <= 0x12u && ctx->gpr[3] != (u32)(debug_stage_override - 1)) {
        printf("pso_recomp: debug: battle stage %u -> %d (override)\n", ctx->gpr[3], debug_stage_override - 1);
        fflush(stdout);
        ctx->gpr[3] = (u32)(debug_stage_override - 1);
    }
}
/* request 0x0A (card test harness, tools/card_test): bits 23-22 seat, bits 21-16 count, bits 15-0 card - the first `count`
 * deck slots still waiting in the draw pile (draw order from deck+0x14C, the layout above) become that card, in the server's
 * deck and the display's copy, so the seat keeps drawing it (the deck editor's 3-copies rule is not a battle rule). Cards
 * in the hand, on the board or discarded are left alone. Offline battles only. */
static void debug_deck_override(CPUState* ctx, u32 seat, u32 count, u32 card) {
    const u32 srv = debug_battle_server(ctx);
    const u32 ses = srv ? gc_read_u32(ctx, srv + 0xE00u + 4u * seat) : 0;
    const u32 deck = guest_ptr(ctx, ses) ? gc_read_u32(ctx, ses + 0x84u) : 0;
    const u32 view = gc_read_u32(ctx, 0x804D6C30u + 4u * seat);
    const u32 a1[1] = {card};
    if (!guest_ptr(ctx, deck) || !guest_ptr(ctx, host_guest_call(ctx, 0x8023D5C8u, 1, a1))) {
        printf("pso_recomp: debug: deck override refused (seat %u card %u)\n", seat, card); return;
    }
    const u32 n = gc_read_u32(ctx, deck + 0x10u), at = gc_read_u32(ctx, deck + 0x14Cu);
    u32 done = 0;
    for (u32 i = at; i < n && i < 32 && done < count; i++) {
        const u32 slot = gc_read_u16(ctx, deck + 0x10Cu + 2u * i) & 0xFFu;
        if (slot >= 31 || gc_read_u32(ctx, deck + 0x18u + 8u * slot) != 0) continue;
        gc_write_u16(ctx, deck + 0x14u + 8u * slot, (u16)card);
        if (guest_ptr(ctx, view)) gc_write_u16(ctx, view + 0x18Cu + 0x14u + 2u * slot, (u16)card);
        done++;
    }
    debug_load_figure_class(ctx, card);
    printf("pso_recomp: debug: seat %u deck: %u draw-pile slots -> card %u\n", seat, done, card);
}
/* request 0x0900MMNN (card test harness, tools/card_test): the battle rules' dice range - minimum MM, maximum NN (rules =
 * [session + 0x1ED8], bytes +0x147 / +0x148, read by PSO3_Player_RollTurnDice 0x8023B874; 0 = the default 1 / 6). MM = NN = 6
 * gives the highest roll every turn, so every card's cost can be paid. Offline battles only. */
static void debug_dice_range(CPUState* ctx, u32 lo, u32 hi) {
    const u32 srv = debug_battle_server(ctx);
    const u32 ses = srv ? gc_read_u32(ctx, srv + 0xE00u) : 0;
    const u32 rules = guest_ptr(ctx, ses) ? gc_read_u32(ctx, ses + 0x1ED8u) : 0;
    if (!guest_ptr(ctx, rules)) { printf("pso_recomp: debug: dice range refused (not in an offline battle)\n"); return; }
    ctx->ram[rules + 0x147u - GC_RAM_BASE] = (u8)lo;
    ctx->ram[rules + 0x148u - GC_RAM_BASE] = (u8)hi;
    printf("pso_recomp: debug: dice range %u..%u\n", lo, hi);
}
/* request 0x0C (card test harness, hand-made setups): bits 21-20 seat, 15-8 ATK points, 7-0 DEF points. Writes the
 * session's s16 pools (PSO3_Session_GetPool2 0x8023CBA8 reads +0x4C; PSO3_Session_SpendPool2 0x8023B5A8 keeps +0x50 =
 * min(+0x4C, cap +0x52)): +0x4C ATK, +0x4E DEF, the cap raised to ATK if lower, +0x50 = ATK; then publishes the player
 * state. Also prints every seat's hand (hand slot, deck slot, card id) so a test can find the highlighted card.
 * Offline battles only. */
static void debug_points(CPUState* ctx, u32 seat, u32 atk, u32 def) {
    const u32 srv = debug_battle_server(ctx);
    const u32 ses = srv ? gc_read_u32(ctx, srv + 0xE00u + 4u * seat) : 0;
    if (!guest_ptr(ctx, ses)) { printf("pso_recomp: debug: points refused (seat %u, not in an offline battle)\n", seat); return; }
    gc_write_u16(ctx, ses + 0x4Cu, (u16)atk);
    gc_write_u16(ctx, ses + 0x4Eu, (u16)def);
    if ((s16)gc_read_u16(ctx, ses + 0x52u) < (s16)atk) gc_write_u16(ctx, ses + 0x52u, (u16)atk);
    gc_write_u16(ctx, ses + 0x50u, (u16)atk);
    const u32 p0[2] = {ses, 1};
    host_guest_call(ctx, 0x8023BD98u, 2, p0);   /* PSO3_Player_PublishState */
    printf("pso_recomp: debug: seat %u ATK %u DEF %u\n", seat, atk, def);
    for (u32 s = 0; s < 4; s++) {
        const u32 ss = gc_read_u32(ctx, srv + 0xE00u + 4u * s);
        const u32 deck = guest_ptr(ctx, ss) ? gc_read_u32(ctx, ss + 0x84u) : 0;
        if (!guest_ptr(ctx, deck)) continue;
        printf("pso_recomp: debug: seat %u team %u hand:", s, gc_read_u32(ctx, ss + 0x48u));   /* +0x48 team (RollTurnDice bonus index) */
        for (u32 k = 0; k < 6; k++) {
            const s16 h = (s16)gc_read_u16(ctx, ss + 0x62u + 2u * k);
            if (h < 0 || (h & 0xFF) >= 31) { printf(" -"); continue; }
            printf(" %u:%u=%u", k, (u32)h & 0xFFu, gc_read_u16(ctx, deck + 0x14u + 8u * ((u32)h & 0xFFu)));
        }
        printf("  in play:");
        for (u32 sl = 0; sl < 31; sl++) {
            const u32 st = gc_read_u32(ctx, deck + 0x18u + 8u * sl);
            if (st != 0 && st != 2 && st != 4) printf(" %u=%u(st %u)", sl, gc_read_u16(ctx, deck + 0x14u + 8u * sl), st);
        }
        printf("\n");
    }
}
/* request 0x0D (card test harness, hand-made setups): bits 22-21 seat, 20-16 deck slot, 15-0 card - that deck slot's
 * card id changes in place (server deck + 0x14 + 8 * slot and the display's copy, as debug_hand_override's in-place
 * branch), whatever the slot's state; then the card table is published and a creature's figure class loaded.
 * Offline battles only. */
static void debug_slot_card(CPUState* ctx, u32 seat, u32 slot, u32 card) {
    const u32 srv = debug_battle_server(ctx);
    const u32 ses = srv ? gc_read_u32(ctx, srv + 0xE00u + 4u * seat) : 0;
    const u32 deck = guest_ptr(ctx, ses) ? gc_read_u32(ctx, ses + 0x84u) : 0;
    const u32 view = gc_read_u32(ctx, 0x804D6C30u + 4u * seat);
    const u32 a1[1] = {card};
    if (!guest_ptr(ctx, deck) || slot >= 31 || !guest_ptr(ctx, host_guest_call(ctx, 0x8023D5C8u, 1, a1))) {
        printf("pso_recomp: debug: slot card refused (seat %u slot %u card %u)\n", seat, slot, card); return;
    }
    const u32 old = gc_read_u16(ctx, deck + 0x14u + 8u * slot);
    gc_write_u16(ctx, deck + 0x14u + 8u * slot, (u16)card);
    if (guest_ptr(ctx, view)) gc_write_u16(ctx, view + 0x18Cu + 0x14u + 2u * slot, (u16)card);
    const u32 p0[2] = {ses, 1};
    host_guest_call(ctx, 0x8023BD98u, 2, p0);   /* PSO3_Player_PublishState */
    host_guest_call(ctx, 0x8023BBD8u, 2, p0);   /* PSO3_Player_PublishCardTable (forced) */
    debug_load_figure_class(ctx, card);
    printf("pso_recomp: debug: seat %u deck slot %u (state %u): card %u -> %u\n", seat, slot,
           gc_read_u32(ctx, deck + 0x18u + 8u * slot), old, card);
}
/* PSO_CARD_TEST_LOG=1 (card test harness): in an offline battle, every change of a deck slot's state (0 draw pile,
 * 2 hand, 4 discard, other values = on the board / in use) or card id, per seat, once per frame:
 *   [cardtest] frame F seat S slot N card C state A->B
 * so a driver can tell whether a card put into the hand was played. */
static void card_test_log(CPUState* ctx) {
    static int on = -1;
    if (on < 0) { const char* e = getenv("PSO_CARD_TEST_LOG"); on = e && e[0] == '1'; }
    if (!on) return;
    static u32 last_srv;
    static u16 card_of[4][31];
    static u8 state_of[4][31];
    const u32 srv = debug_battle_server(ctx);
    if (!srv) return;
    const int fresh = srv != last_srv;
    last_srv = srv;
    for (u32 seat = 0; seat < 4; seat++) {
        const u32 ses = gc_read_u32(ctx, srv + 0xE00u + 4u * seat);
        const u32 deck = guest_ptr(ctx, ses) ? gc_read_u32(ctx, ses + 0x84u) : 0;
        if (!guest_ptr(ctx, deck)) continue;
        for (u32 s = 0; s < 31; s++) {
            const u16 c = gc_read_u16(ctx, deck + 0x14u + 8u * s);
            const u8 st = (u8)gc_read_u32(ctx, deck + 0x18u + 8u * s);
            if (!fresh && (c != card_of[seat][s] || st != state_of[seat][s]))
                printf("  [cardtest] frame %llu seat %u slot %u card %u state %u->%u\n", host_pad_frame(), seat, s, c,
                       state_of[seat][s], st);
            card_of[seat][s] = c;
            state_of[seat][s] = st;
        }
    }
}
static bool debug_request(CPUState* ctx, int req) {
    const u32 kind = (u32)req >> 24;
    if (kind == 10) { debug_deck_override(ctx, ((u32)req >> 22) & 3u, ((u32)req >> 16) & 0x3Fu, (u32)req & 0xFFFFu); fflush(stdout); return true; }
    if (kind == 13) { debug_slot_card(ctx, ((u32)req >> 21) & 3u, ((u32)req >> 16) & 0x1Fu, (u32)req & 0xFFFFu); fflush(stdout); return true; }
    if (kind == 12) { debug_points(ctx, ((u32)req >> 20) & 3u, ((u32)req >> 8) & 0xFFu, (u32)req & 0xFFu); fflush(stdout); return true; }
    if (kind == 9) { debug_dice_range(ctx, ((u32)req >> 8) & 0xFFu, (u32)req & 0xFFu); fflush(stdout); return true; }
    if (kind == 4) debug_hand_override(ctx, ((u32)req >> 20) & 3u, ((u32)req >> 16) & 7u, (u32)req & 0xFFFFu);
    else if (kind == 5) debug_teleport(ctx, ((u32)req >> 16) & 0xFFu, (u32)req & 0xFFFFu);
    else if (kind == 7) {
        if (story_allowed(ctx)) debug_give_card(ctx, (u32)req & 0xFFFFu, ((u32)req >> 16) & 0xFFu);
        else printf("pso_recomp: debug: give card refused (offline play only)\n");
    }
    else if (kind == 8) {   /* Mod Testing mode (story_service): every card */
        if (story_allowed(ctx) && host_mod_testing()) testing_give_all_cards(ctx);
        else printf("pso_recomp: mod testing: all cards refused (offline story city, Mod Testing mode only)\n");
    }
    else if (kind == 6) { debug_stage_override = (int)((u32)req & 0xFFFFu);
        if (debug_stage_override && !debug_stage_ok((u32)debug_stage_override - 1)) debug_stage_override = 0; printf("pso_recomp: debug: next battle stage override %d\n", debug_stage_override - 1); }
    else if (kind == 11) {   /* test aid, PSO_DEBUG_REQUEST_AT runs only: load the card definitions again
                              * (PSO3_CardTable_Init 8023D6B0), so a save state made without a modpack gets the pack's
                              * new cards. Objects that kept an old record pointer are not fixed: use it in a menu. */
        if (getenv("PSO_DEBUG_REQUEST_AT")) {
            host_guest_call(ctx, 0x8023D6B0u, 0, NULL);
            printf("pso_recomp: debug: card definitions loaded again\n");
        }
    }
    else return false;
    fflush(stdout);
    return true;
}
static void story_service_body(CPUState* ctx, int test_req, bool wanted) {
    const int req = test_req ? test_req : hostgfx_story_poll();
    const bool allowed = story_allowed(ctx);
    if (wanted && (story_calls & 15u) == 8) debug_status(ctx);   /* Battle tab / Misc teleport status */
    if (req && debug_request(ctx, req)) return;
    if (wanted && (story_calls & 15u) == 0) {   /* status for the tab, a few times a second */
        const u32 a0[1] = {0x2Eu}, a1[1] = {0x2Fu};
        const int hero = (int)host_guest_call(ctx, 0x80296C3Cu, 1, a0);   /* DeckID_Get */
        const int arkz = (int)host_guest_call(ctx, 0x80296C3Cu, 1, a1);
        hostgfx_story_status(allowed, (int)gc_read_u32(ctx, STORY_SIDE_WORD), hero, arkz);
    }
    if (!req) return;
    if (!allowed) {
        printf("pso_recomp: story request %08X refused (not in the story city)\n", (unsigned)req);
        fflush(stdout);
        return;
    }
    const u32 kind = (u32)req >> 24;
    if (kind == 1) {
        const u32 side = ((u32)req >> 16) & 0xFFu, chapter = (u32)req & 0xFFFFu;
        if (side > 1 || chapter >= pso_story_chapter_count(side)) {
            printf("pso_recomp: story jump refused: invalid side %u chapter %u\n", side, chapter + 1);
            fflush(stdout); return;
        }
        const int true_final = pso_story_true_final(side, chapter);
        const u32 sc = host_guest_call(ctx, 0x802CBF58u, 0, NULL);          /* Scenario_GetCurrent */
        if (sc) {
            const u32 ui = gc_read_u32(ctx, sc + 0x84u);
            if (ui) {
                const u32 a[1] = {ui};
                host_guest_call(ctx, 0x80017B74u, 1, a);                     /* UIObject_MarkForDelete */
                gc_write_u32(ctx, sc + 0x84u, 0);
            }
        }
        host_guest_call(ctx, 0x802D3048u, 0, NULL);                           /* GlobalFlag_AssignForCurrentGameData */
        if (true_final) {
            /* Retail scenario debugger's second-story variant (802E2F74).
             * Hunters22 city label C1C tests8001 and offers quest2222. */
            const u32 hunters_clear[2] = {8000, 1}, arkz_clear[2] = {8001, 1};
            host_guest_call(ctx, 0x80296E08u, 2, hunters_clear);
            host_guest_call(ctx, 0x80296E08u, 2, arkz_clear);
        }
        const u32 d[2] = {side ? 0x2Fu : 0x2Eu, pso_story_retail_chapter(side, chapter)};
        host_guest_call(ctx, 0x80296C98u, 2, d);                              /* DeckID_Set */
        gc_write_u32(ctx, STORY_SIDE_WORD, side ? 1u : 0u);
        host_guest_call(ctx, 0x80230380u, 0, NULL);                           /* CardMode_ExitCardGame */
        easy_wins_session = 1;   /* "Easy battle wins" may apply to this story session */
        printf("pso_recomp: story jump: %s chapter %u%s\n", side ? "Arkz" : "Hunters", (unsigned)chapter + 1,
               true_final ? " (Great Ambition 2; retail chapter22, both story-clear flags)" : "");
    } else if (kind == 2) {
        const u32 m[1] = {0x1Au};
        host_guest_call(ctx, 0x8023046Cu, 1, m);                              /* CardMode_Change(0x1A) */
        easy_wins_session = 1;
        printf("pso_recomp: story: debug battle launcher (card mode 0x1A)\n");
    } else if (kind == 3) {
        story_unlock_characters(ctx, (req & 1) != 0);
    }
    fflush(stdout);
}

/* --- pad record / replay (with PSO_NET_RECORD / PSO_NET_REPLAY: a whole online session, played back headless
 * with no server so the network ports can be A/B-tested; pso_ep3_network_port_plan.md "Session recording").
 *   PSO_PAD_RECORD=<file>  every PADRead's final PADStatus[4] (48 bytes: what the game got, live input and
 *                          scripts included) goes to the input tape (host_gfx.c hostgfx_tape), with the other
 *                          window inputs. Turns on PSO_DET_CLOCK (host_gfx.c): the game clock is the headless
 *                          one, the audio players advance per pad frame and movies are skipped, so the replay
 *                          sees the same timing.
 *   PSO_PAD_REPLAY=<file>  PADRead returns the recorded frames in order (live input and pad scripts are ignored);
 *                          after the last one, no buttons. Run it with PSO_DET_CLOCK=1 PSO_AUDIO=1.
 * Start both runs from a fresh boot with the same memory card contents (play_netrec.bat keeps a copy of the card
 * folder from before the session). --- */
static bool padrec_replaying(void) { return hostgfx_tape_replaying() != 0; }
/* st = the guest PADStatus[4] the game is about to get */
static void padrec_frame(u8* st) {
    if (hostgfx_tape_replaying()) {
        u8 live[48];
        memcpy(live, st, sizeof live);
        if (hostgfx_tape('P', st, 48) != 48) {
            /* PSO_CLIP_LOOSE=1 (test aid): past the end of the recording the pad script / pad file keeps the pad,
             * so a run can go on playing from where a recording stops */
            static int loose = -1;
            if (loose < 0) { const char* e = getenv("PSO_CLIP_LOOSE"); loose = e && e[0] == '1'; }
            if (loose) { memcpy(st, live, sizeof live); return; }
            for (int ch = 0; ch < 4; ch++) { memset(st + ch * 12, 0, 10); st[ch * 12 + 0x0A] = (u8)(ch < 2 ? 0 : 0xFF); }
        }
    } else if (hostgfx_tape_recording()) {
        hostgfx_tape('P', st, 48);
    }
}

/* --- PSO_MEDIA_TEST=<pad frame>:<type>:<location flags hex>:<PRS file>[,...] (test aid, pso_ep3_lobby_media.md):
 * at that pad frame of the run (counted from its start; in the CARD lobby) a B9 lobby-media packet with the file's bytes is built in guest memory and
 * handed to the game's B9 handler (0x800F09D4 - the port when PSO_PORT=1), as if the server had sent it; then the
 * loaded-slot masks are printed. The TProtocol object is found by its media callback (+0xDCFC = 0x800920D0). */
static void media_test(CPUState* ctx) {
    static int init, count;
    static struct { unsigned long long at; unsigned type, flags; char path[400]; } items[8];
    if (!init) {
        init = 1;
        static char spec[2048];
        const char* e = getenv("PSO_MEDIA_TEST");
        snprintf(spec, sizeof spec, "%s", e ? e : "");
        for (char* item = spec; item && *item && count < 8;) {
            char* next = strchr(item, ',');
            if (next) *next++ = 0;
            if (sscanf(item, "%llu:%u:%x:%399s", &items[count].at, &items[count].type, &items[count].flags,
                       items[count].path) == 4) count++;
            item = next;
        }
    }
    static unsigned long long calls;   /* pad frames of this run (a resumed state keeps its own frame count) */
    calls++;
    for (int k = 0; k < count; k++) {
        const unsigned long long at = items[k].at;
        const unsigned type = items[k].type, flags = items[k].flags;
        const char* path = items[k].path;
        if (calls == at) {
            FILE* f = fopen(path, "rb");
            static u8 data[0x10000];
            const size_t n = f ? fread(data, 1, sizeof data, f) : 0;
            if (f) fclose(f);
            u32 proto = 0;
            for (u32 a = 0x80400000u; a < 0x81700000u && !proto; a += 4)
                if (gc_read_u32(ctx, a) == 0x800920D0u && a - 0xDCFCu >= 0x80400000u) proto = a - 0xDCFCu;
            const u32 len = 0x10u + (u32)n;
            const u32 a1[1] = {(len + 0x3Fu) & ~0x1Fu};
            const CPUState saved = *ctx;
            const u32 pkt = proto && n ? host_guest_call(ctx, 0x8002C6BCu, 1, a1) : 0;   /* SysAlloc2 */
            if (!pkt) printf("pso_recomp: PSO_MEDIA_TEST: no packet buffer (%u bytes)\n", a1[0]);
            if (pkt) {
                u8* p = ctx->ram + (pkt - GC_RAM_BASE);
                memset(p, 0, 0x10);
                p[0] = 0xB9; p[2] = (u8)len; p[3] = (u8)(len >> 8);
                p[4] = (u8)type; p[8] = (u8)flags; p[9] = (u8)(flags >> 8); p[10] = (u8)(flags >> 16); p[11] = (u8)(flags >> 24);
                p[12] = (u8)n; p[13] = (u8)(n >> 8);
                memcpy(p + 0x10, data, n);
                const u32 a2[2] = {proto, pkt};
                host_guest_call(ctx, 0x800F09D4u, 2, a2);
                const u32 a3[1] = {pkt};
                host_guest_call(ctx, 0x8002C674u, 1, a3);   /* SysFreeIfNotNull */
            }
            const u64 tb = ctx->timebase;
            *ctx = saved;
            if (tb > ctx->timebase) ctx->timebase = tb;
            printf("pso_recomp: PSO_MEDIA_TEST: frame %llu type %u flags %08X, %u bytes from %s (protocol %08X): "
                   "loaded masks tex %02X model %02X motion %02X, places tex %08X model %08X motion %08X\n",
                   at, type, flags, (unsigned)n, path, proto, gc_read_u32(ctx, 0x80581F20u - 0x3ABCu),
                   gc_read_u32(ctx, 0x80581F20u - 0x3AB8u), gc_read_u32(ctx, 0x80581F20u - 0x3AB4u),
                   gc_read_u32(ctx, 0x80581F20u - 0x3AACu), gc_read_u32(ctx, 0x80581F20u - 0x3AA8u),
                   gc_read_u32(ctx, 0x80581F20u - 0x3AA4u));
            fflush(stdout);
        }
    }
}

/* Debug-only loading inspection. Host ADXF reads are synchronous, so merely
 * throttling storage would freeze the CPU instead of animating the retail UI.
 * Delay the scene loader teardown (or boot loading package release), once per lifetime.
 * Keep guest frames/events/audio flowing and leave the actual file API alone. */
/* Local avatar only: the canonical global holds a SLOT, not a pointer.
 * Match GetBySlot's 12-entry table, not slot0 (online clients can occupy any slot).
 * Suppress the two render passes before matrix/fog/material changes. Updates,
 * networking, collision and all other players/NPCs continue normally. */
/* --- debug Misc tab: noclip (pso_ep3_debug_battle_maps.md). While the checkbox is ticked (pso_gfx_noclip; headless
 * PSO_NOCLIP_TEST=1) the local player (0x804A2D78[r13-0x5BB8], position floats at +0x38, previous at +0x44, facing
 * angle at +0x60, 0x10000 = a full turn) keeps a position of our own: each pad frame the stick moves it along the
 * facing angle (the game turns the player toward the stick, camera-relative, even where a wall stops it), Y rises,
 * X sinks, R triples the speed; Y and X are taken away from the game meanwhile. The position is written back at the
 * camera update (story_service) and right before the player draws (the hide-player hook), so whatever the game's
 * own update did - collision, gravity, floor snapping - is not seen. --- */
static int noclip_on;
/* After a debug teleport the player table 0x804A2D78 stays empty (normal areas have their quest script register the
 * players; a teleported-to area has none), so the camera, the game and noclip lose the player although it still exists
 * in the field-object registry (0x804A1D00[r13-0x56DC], PSO3_FieldObjRegistry_At 0x800106B8, carried over by
 * PSO3_Scene_SwitchFieldAndArea). While in offline play after a teleport, an empty local slot gets the registry's first
 * TObjPlayer (vtable 0x8045087C). */
int debug_teleported;
static void debug_fix_player_table(CPUState* ctx) {
    if (!debug_teleported) return;
    if (gc_read_u32(ctx, 0x80496520u) != 0x0Eu) { debug_teleported = 0; return; }
    const u32 slot = gc_read_u32(ctx, 0x8057C368u);
    if (slot >= 12 || gc_read_u32(ctx, 0x804A2D78u + 4u * slot)) return;
    const u32 n = gc_read_u32(ctx, 0x8057C844u);
    for (u32 i = 0; i < n && i < 64; i++) {
        const u32 o = gc_read_u32(ctx, 0x804A1D00u + 4u * i);
        if (o >= 0x80000000u && o < (GC_RAM_BASE + ctx->ram_size) && gc_read_u32(ctx, o + 0x18u) == 0x8045087Cu) {
            gc_write_u32(ctx, 0x804A2D78u + 4u * slot, o);
            printf("pso_recomp: debug: player %08X put back in slot %u after the teleport\n", o, slot); fflush(stdout);
            return;
        }
    }
    if (getenv("PSO_NOCLIP_TEST")) {   /* diagnostics for the headless test: what the registry holds */
        static unsigned shown;
        if (shown++ < 3) {
            printf("pso_recomp: debug: registry count %u:", n);
            for (u32 i = 0; i < 16; i++) { const u32 o = gc_read_u32(ctx, 0x804A1D00u + 4u * i); printf(" %08X/%08X", o, o >= 0x80000000u && o < (GC_RAM_BASE + ctx->ram_size) ? gc_read_u32(ctx, o + 0x18u) : 0); }
            printf("\n"); fflush(stdout);
        }
    }
}
static float noclip_pos[3];
static u32 noclip_player;
static u32 noclip_local_player(CPUState* ctx) {
    const u32 slot = gc_read_u32(ctx, 0x8057C368u);
    if (slot >= 12) return 0;
    const u32 p = gc_read_u32(ctx, 0x804A2D78u + 4u * slot);
    return p >= 0x80000000u && p < (GC_RAM_BASE + ctx->ram_size) ? p : 0;
}
static float noclip_f32(CPUState* ctx, u32 a) { const u32 v = gc_read_u32(ctx, a); float f; memcpy(&f, &v, 4); return f; }
static void noclip_wf32(CPUState* ctx, u32 a, float f) { u32 v; memcpy(&v, &f, 4); gc_write_u32(ctx, a, v); }
/* No player at all (a teleported-to area creates none): noclip flies the camera instead. The view is built each
 * frame by PSO3_TCameraCtrl_ApplyLookAt (0x80020684, from TCameraCtrl_Render) out of the camera globals: eye floats
 * at 0x80496568, look vector at 0x80496574 (target = eye + vector). The free camera writes both at that function's
 * entry. Left stick: forward / strafe along the view; C-stick: turn / look up and down; Y up, X down, R 3x. */
static int freecam_on;
static int freecam_forced;   /* a camera bookmark: free camera even where a player exists */
static unsigned freecam_lookats;   /* PSO3_TCameraCtrl_ApplyLookAt calls (headless diagnostics) */
static float freecam_eye[3], freecam_yaw, freecam_pitch;
static void freecam_frame(CPUState* ctx, const u8* st) {
    if (!freecam_on) {
        for (int i = 0; i < 3; i++) freecam_eye[i] = noclip_f32(ctx, 0x80496568u + 4u * i);
        const float dx = noclip_f32(ctx, 0x80496574u), dy = noclip_f32(ctx, 0x80496578u), dz = noclip_f32(ctx, 0x8049657Cu);
        if (getenv("PSO_NOCLIP_TEST")) {   /* diagnostics for the headless test */
            static unsigned shown;
            if ((shown++ % 60) == 0) { printf("pso_recomp: noclip: camera eye %.1f %.1f %.1f look %.2f %.2f %.2f, look-at calls %u\n", freecam_eye[0], freecam_eye[1], freecam_eye[2], dx, dy, dz, freecam_lookats); fflush(stdout); }
        }
        if (dx * dx + dy * dy + dz * dz < 1e-6f) return;   /* the area's camera is not set up yet (loading) */
        freecam_yaw = atan2f(dx, dz);
        freecam_pitch = atan2f(dy, sqrtf(dx * dx + dz * dz));
        freecam_on = 1;
        printf("pso_recomp: noclip: no player here - free camera from %.1f %.1f %.1f\n", freecam_eye[0], freecam_eye[1], freecam_eye[2]); fflush(stdout);
    }
    const u16 btn = (u16)((st[0] << 8) | st[1]);
    const int sx = (s8)st[2], sy = (s8)st[3], cx = (s8)st[4], cy = (s8)st[5];
    const float speed = (btn & 0x0020) ? 9.0f : 3.0f;
    if (abs(cx) > 16) freecam_yaw -= (float)cx / 72.0f * 0.04f;
    if (abs(cy) > 16) freecam_pitch += (float)cy / 72.0f * 0.03f;
    if (freecam_pitch > 1.45f) freecam_pitch = 1.45f;
    if (freecam_pitch < -1.45f) freecam_pitch = -1.45f;
    const float fx = sinf(freecam_yaw) * cosf(freecam_pitch), fy = sinf(freecam_pitch), fz = cosf(freecam_yaw) * cosf(freecam_pitch);
    const float rx = cosf(freecam_yaw), rz = -sinf(freecam_yaw);   /* right, horizontal */
    const float f = abs(sy) > 16 ? (float)sy / 72.0f * speed : 0.f, r = abs(sx) > 16 ? (float)sx / 72.0f * speed : 0.f;
    freecam_eye[0] += fx * f - rx * r;
    freecam_eye[1] += fy * f;
    freecam_eye[2] += fz * f - rz * r;
    if (btn & 0x0800) freecam_eye[1] += speed;
    if (btn & 0x0400) freecam_eye[1] -= speed;
}
static int freecam_dispatched;
static void freecam_place(CPUState* ctx) {   /* at TCameraCtrl_Render's entry (it calls ApplyLookAt next) */
    freecam_lookats++;
    if (!freecam_on) { if (fpv_view) fpv_place(ctx, 0); return; }   /* first-person view: its camera, for ApplyLookAt */
    const float d[3] = {sinf(freecam_yaw) * cosf(freecam_pitch), sinf(freecam_pitch), cosf(freecam_yaw) * cosf(freecam_pitch)};
    for (int i = 0; i < 3; i++) { noclip_wf32(ctx, 0x80496568u + 4u * i, freecam_eye[i]); noclip_wf32(ctx, 0x80496574u + 4u * i, d[i]); }
}
/* The view matrix 0x80496650 is built by PSO3_TCameraCtrl_Update (0x800203F4) at its end with
 * PSO3_Nj_InvertAndGetMatrix(camera 0x80496568 {eye, look vector, ...}, 0x80496650), from the controller's own eye. The
 * free camera writes its eye and look vector there and makes the matrix itself with the same function, once per pad
 * frame (a teleported-to area may run no camera update at all) and in place of TCameraCtrl_Update while it is on
 * (that update would put the controller's eye back). CPU state is saved around the guest call as in story_service. */
static void freecam_apply(CPUState* ctx) {
    if (!freecam_on) return;
    freecam_place(ctx);
    freecam_lookats--;
    u32 gpr[32], lr = ctx->lr, ctr = ctx->ctr, cr = ctx->cr, xer = ctx->xer, fpscr = ctx->fpscr, pc = ctx->pc, gqr[8];
    f64 fpr[32], ps1[32];
    memcpy(gpr, ctx->gpr, sizeof gpr); memcpy(fpr, ctx->fpr, sizeof fpr); memcpy(ps1, ctx->ps1, sizeof ps1); memcpy(gqr, ctx->gqr, sizeof gqr);
    const u32 a[2] = {0x80496568u, 0x80496650u};
    host_guest_call(ctx, 0x8002C440u, 2, a);   /* PSO3_Nj_InvertAndGetMatrix(camera, view matrix) */
    memcpy(ctx->gpr, gpr, sizeof gpr); memcpy(ctx->fpr, fpr, sizeof fpr); memcpy(ctx->ps1, ps1, sizeof ps1); memcpy(ctx->gqr, gqr, sizeof gqr);
    ctx->lr = lr; ctx->ctr = ctr; ctx->cr = cr; ctx->xer = xer; ctx->fpscr = fpscr; ctx->pc = pc;
}
/* Test aid PSO_SKY_RELOAD_TEST="<frames>|<scene stem>": that many pad frames after start (or resume) a sky model is
 * built the way PSO3_Stage_LoadSceneMotion (0x8011FB84) builds it: SysAlloc(0x444), then
 * PSO3_TBinModel_CtorLoadLists(obj, 1, {"scene/<stem>s.gj"}, {"scene/<stem>s.njm"}) - the new object is printed and
 * left alone (the scene keeps its own). Printed: texture slot flags (1 loaded, 2 failed) and how many texture list
 * entries got a texture. Names go to the Caelum guest reserve (0x817FD400, after the PSO_D5_TEST text). */
static void sky_test_frame(CPUState* ctx) {
    static int state;   /* 0 unread, 1 waiting, 2 done */
    static unsigned long long at;
    static char stem[64];
    if (state == 0) {
        state = 2;
        const char* e = getenv("PSO_SKY_RELOAD_TEST");
        const char* bar = e ? strchr(e, '|') : NULL;
        if (!bar || strlen(bar + 1) >= 40) return;
        at = host_pad_frame() + strtoull(e, NULL, 0);
        snprintf(stem, sizeof stem, "%s", bar + 1);
        state = 1;
    }
    if (state != 1 || host_pad_frame() < at) return;
    state = 2;
    const u32 R = 0x817FD400u;
    u8* r = ctx->ram + (R - GC_RAM_BASE);
    memset(r, 0, 0x100);
    snprintf((char*)r + 0x40, 0x40, "scene/%ss.gj", stem);
    snprintf((char*)r + 0x80, 0x40, "scene/%ss.njm", stem);
    gc_write_u32(ctx, R, R + 0x40); gc_write_u32(ctx, R + 8, R + 0x80);
    u32 gpr[32], lr = ctx->lr, ctr = ctx->ctr, cr = ctx->cr, xer = ctx->xer, fpscr = ctx->fpscr, pc = ctx->pc, gqr[8];
    f64 fpr[32], ps1[32];
    memcpy(gpr, ctx->gpr, sizeof gpr); memcpy(fpr, ctx->fpr, sizeof fpr); memcpy(ps1, ctx->ps1, sizeof ps1); memcpy(gqr, ctx->gqr, sizeof gqr);
    const u32 size[1] = {0x444};
    u32 sky = host_guest_call(ctx, 0x8002C654u, 1, size);   /* PSO3_SysAlloc */
    if (sky) {
        const u32 a[7] = {sky, 1, R, R + 8, 0, 0, 0};
        sky = host_guest_call(ctx, 0x8001CF94u, 7, a);       /* PSO3_TBinModel_CtorLoadLists */
    }
    memcpy(ctx->gpr, gpr, sizeof gpr); memcpy(ctx->fpr, fpr, sizeof fpr); memcpy(ctx->ps1, ps1, sizeof ps1); memcpy(ctx->gqr, gqr, sizeof gqr);
    ctx->lr = lr; ctx->ctr = ctr; ctx->cr = cr; ctx->xer = xer; ctx->fpscr = fpscr; ctx->pc = pc;
    const u32 slots = sky ? gc_read_u32(ctx, sky + 0x430) : 0;
    const u32 list = slots ? gc_read_u32(ctx, slots + 12) : 0;
    const u32 n = list ? gc_read_u32(ctx, list + 4) : 0, textures = list ? gc_read_u32(ctx, list) : 0;
    u32 bound = 0;
    for (u32 i = 0; i < n && i < 256; i++) if (gc_read_u32(ctx, textures + 12 * i + 8)) bound++;
    printf("pso_recomp: PSO_SKY_RELOAD_TEST: sky %08X slot flags %X, %u of %u textures bound\n", sky,
           slots ? gc_read_u32(ctx, slots) : 0u, bound, n);
    fflush(stdout);
}

/* Test aid PSO_D5_TEST="<pad frame>|<text>": at that pad frame the game's own 0xD5 message box (the server welcome
 * message's window, PSO3_Net_Cmd_ShowMessage_0xd5 0x80095294) shows <text>; "\n" in the variable is a line break,
 * "\t" the colour escape. Text goes to the Caelum guest reserve (0x817FD000, lobby_ext.h). */
static void d5_test_frame(CPUState* ctx) {
    static int state;   /* 0 unread, 1 waiting, 2 done */
    static unsigned long long at;
    static char text[1024];
    if (state == 0) {
        state = 2;
        const char* e = getenv("PSO_D5_TEST");
        const char* bar = e ? strchr(e, '|') : NULL;
        if (!bar) return;
        at = strtoull(e, NULL, 0);
        size_t n = 0;
        for (const char* s = bar + 1; *s && n + 1 < sizeof text; s++) {
            if (s[0] == '\\' && s[1] == 'n') { text[n++] = '\n'; s++; }
            else if (s[0] == '\\' && s[1] == 't') { text[n++] = '\t'; s++; }
            else text[n++] = *s;
        }
        text[n] = 0;
        state = 1;
    }
    if (state != 1 || host_pad_frame() < at) return;
    state = 2;
    const u32 dst = 0x817FD000u;
    memcpy(ctx->ram + (dst - GC_RAM_BASE), text, strlen(text) + 1);
    u32 gpr[32], lr = ctx->lr, ctr = ctx->ctr, cr = ctx->cr, xer = ctx->xer, fpscr = ctx->fpscr, pc = ctx->pc, gqr[8];
    f64 fpr[32], ps1[32];
    memcpy(gpr, ctx->gpr, sizeof gpr); memcpy(fpr, ctx->fpr, sizeof fpr); memcpy(ps1, ctx->ps1, sizeof ps1); memcpy(gqr, ctx->gqr, sizeof gqr);
    const u32 a[1] = {dst};
    host_guest_call(ctx, 0x80095294u, 1, a);   /* PSO3_Net_Cmd_ShowMessage_0xd5(text) */
    memcpy(ctx->gpr, gpr, sizeof gpr); memcpy(ctx->fpr, fpr, sizeof fpr); memcpy(ctx->ps1, ps1, sizeof ps1); memcpy(ctx->gqr, gqr, sizeof gqr);
    ctx->lr = lr; ctx->ctr = ctr; ctx->cr = cr; ctx->xer = xer; ctx->fpscr = fpscr; ctx->pc = pc;
    printf("pso_recomp: PSO_D5_TEST: message box shown at pad frame %llu\n", host_pad_frame()); fflush(stdout);
}
static void noclip_frame(CPUState* ctx, u8* st) {
    debug_fix_player_table(ctx);
    const bool want = hostgfx_noclip() != 0 && gc_read_u32(ctx, 0x80496520u) == 0x0Eu;   /* offline play */
    u32 p = want ? noclip_local_player(ctx) : 0;
    {   /* debug Render tab camera bookmark (pso_gfx_freecam_take): the free camera takes the saved view, also where a
           player exists (freecam_forced, until noclip is unticked). Headless: PSO_FREECAM_TEST="x y z yaw pitch". */
        float pose[5];
        int have = want && hostgfx_freecam_take(pose);
        static int test_done;
        const char* e = want && !have && !test_done ? getenv("PSO_FREECAM_TEST") : NULL;
        if (e && sscanf(e, "%f %f %f %f %f", &pose[0], &pose[1], &pose[2], &pose[3], &pose[4]) == 5) { have = 1; test_done = 1; }
        if (have) {
            for (int i = 0; i < 3; i++) freecam_eye[i] = pose[i];
            freecam_yaw = pose[3]; freecam_pitch = pose[4];
            freecam_on = 1; freecam_forced = 1;
            printf("pso_recomp: noclip: free camera to bookmark %.1f %.1f %.1f yaw %.3f pitch %.3f\n", pose[0], pose[1], pose[2], pose[3], pose[4]); fflush(stdout);
        }
        if (!want) freecam_forced = 0;
        if (freecam_forced && p) { p = 0; st[2] = st[3] = 0; }   /* the hidden player stands still meanwhile */
    }
    if (!p && getenv("PSO_NOCLIP_TEST")) {   /* diagnostics for the headless test */
        static unsigned n;
        if ((n++ % 120) == 0) { printf("pso_recomp: noclip: no player (want %d, scene %u, slot %u, table %08X %08X)\n", want, gc_read_u32(ctx, 0x80496520u), gc_read_u32(ctx, 0x8057C368u), gc_read_u32(ctx, 0x804A2D78u), gc_read_u32(ctx, 0x804A2D7Cu)); fflush(stdout); }
    }
    if (!p) {
        if (noclip_on) { noclip_on = 0; printf("pso_recomp: noclip off\n"); fflush(stdout); }
        if (want) { freecam_frame(ctx, st); freecam_apply(ctx); const u16 b = (u16)(((st[0] << 8) | st[1]) & ~0x0C00u); st[0] = (u8)(b >> 8); st[1] = (u8)b; }
        else freecam_on = 0;
        return;
    }
    freecam_on = 0;
    if (!noclip_on || p != noclip_player) {   /* start from where the player is */
        for (int i = 0; i < 3; i++) noclip_pos[i] = noclip_f32(ctx, p + 0x38u + 4u * i);
        noclip_player = p; noclip_on = 1;
        printf("pso_recomp: noclip on at %.1f %.1f %.1f\n", noclip_pos[0], noclip_pos[1], noclip_pos[2]); fflush(stdout);
    }
    const u16 btn = (u16)((st[0] << 8) | st[1]);
    const int sx = (s8)st[2], sy = (s8)st[3];
    const float speed = (btn & 0x0020) ? 9.0f : 3.0f;   /* R: faster */
    const float mag = sqrtf((float)(sx * sx + sy * sy)) / 72.0f;
    if (mag > 0.25f) {
        const float a = (float)(gc_read_u32(ctx, p + 0x60u) & 0xFFFFu) * (6.2831853f / 65536.0f);
        const float m = (mag > 1.0f ? 1.0f : mag) * speed;
        noclip_pos[0] += sinf(a) * m;
        noclip_pos[2] += cosf(a) * m;
    }
    if (btn & 0x0800) noclip_pos[1] += speed;   /* Y: up */
    if (btn & 0x0400) noclip_pos[1] -= speed;   /* X: down */
    {   /* Y and X are the noclip keys: the game does not see them */
        const u16 kept = (u16)(btn & ~0x0C00u);
        st[0] = (u8)(kept >> 8); st[1] = (u8)kept;
    }
}
/* player = the object about to draw (0: the camera update, the local player) */
static void noclip_place(CPUState* ctx, u32 player) {
    if (!noclip_on) return;
    if (player && player != noclip_player) return;
    const u32 p = noclip_player;
    if (p != noclip_local_player(ctx)) return;
    for (int i = 0; i < 3; i++) {
        noclip_wf32(ctx, p + 0x38u + 4u * i, noclip_pos[i]);
        noclip_wf32(ctx, p + 0x44u + 4u * i, noclip_pos[i]);
    }
}
/* PSO_CARD_ANY=1 (card test aid, tools/card_test hand-made setups; off by default): "use any card, equip anything".
 * - PSO3_Card_AttrCompatible 0x80230940 returns 1: the attribute match (card +0x58..+0x5F needs, the attacker's or the
 *   previous chained card's +0x60..+0x67 gives) behind both the hand UI (PSO3_CardSlot_CanEquipAction 0x801E33E0) and
 *   the server's attack check (PSO3_Battle_ValidateAttack 0x80273710), so any action card can be used and chained.
 * - while PSO3_Battle_ValidateAttack or PSO3_Card_ValidateSet 0x802747FC runs, PSO3_StatusSlot_EvalConditionByHandles
 *   0x802788F0 returns 1 (the card's own usable-by condition against the story character: -0x6A / -0x75), and
 *   ValidateSet's 8-point item limit (-0x77) is waived. The condition function also drives card effects, so it is
 *   forced only inside those two checks.
 * - 2026-11-22, defense cards: PSO3_CardReq_Defense_CanUseDefense 0x801E6704 (the defense hand UI) and
 *   PSO3_Action_CheckLegal 0x80273ADC (its server check) are wrapped the same way, and inside any wrapped check
 *   PSO3_Card_CheckAbilityLegality 0x80278164 returns 1 too (the guard cards' "attacker / target is species X" rule,
 *   ability codes 0x31-0x37), and PSO3_AbilityCtx_GetCardLiveState 0x80272FD8 returns 1 (a 0/1 test, despite the name:
 *   the defense card must share an ability colour with the defender's story character or equipped cards,
 *   PSO3_Card_HasAnySharedAbility; Cancel and AgsGrd failed it).
 * Every caller (recompiled or ported) reaches these through the dispatcher, so ports ON and OFF see the same rules. */
static u32 card_any_entered;
static int card_any_on(void) {
    static int on = -1;
    if (on < 0) { const char* e = getenv("PSO_CARD_ANY"); on = e && e[0] == '1'; if (on) printf("pso_recomp: PSO_CARD_ANY: any card usable (test aid)\n"); }
    return on;
}
static bool card_any_call(CPUState* ctx, u32 address) {
    if (address != 0x80230940u && address != 0x802788F0u && address != 0x80273710u && address != 0x802747FCu &&
        address != 0x801E6704u && address != 0x80273ADCu && address != 0x80278164u && address != 0x80272FD8u) return false;
    if (!card_any_on()) return false;
    if (address == 0x80230940u) { ctx->gpr[3] = 1; ctx->pc = ctx->lr & ~3u; return true; }
    if (address == 0x802788F0u || address == 0x80278164u || address == 0x80272FD8u) {
        if (!card_any_entered) return false;
        ctx->gpr[3] = 1; ctx->pc = ctx->lr & ~3u; return true;
    }
    if (address == card_any_entered) return false;   /* the entry check inside the body we are running: run it */
    const u32 ret = ctx->lr & ~3u, saved = card_any_entered;
    const u32 args[8] = { ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], ctx->gpr[6], ctx->gpr[7], ctx->gpr[8], ctx->gpr[9],
                          ctx->gpr[10] };
    card_any_entered = address;
    u32 r = host_guest_call(ctx, address, address == 0x801E6704u ? 8 : address == 0x802747FCu ? 5 : 2, args);
    card_any_entered = saved;
    {   /* PSO_CARD_ANY_LOG=1: each wrapped check's result (and the rules' error word +0x90 for the controller checks) */
        static int lg = -1;
        if (lg < 0) { const char* e = getenv("PSO_CARD_ANY_LOG"); lg = e && e[0] == '1'; }
        if (lg) printf("  [cardany] %08X(%08X %08X %08X %08X) -> %d err %d\n", address, args[0], args[1], args[2], args[3],
                       (int)r, (address == 0x80273ADCu || address == 0x80273710u) && guest_ptr(ctx, args[0]) ?
                       (int)gc_read_u32(ctx, args[0] + 0x90u) : 0);
    }
    if (address == 0x802747FCu && (s32)r == -0x77) r = 0;
    ctx->gpr[3] = r;
    ctx->pc = ret;
    return true;
}
static bool debug_hide_player_call(CPUState* ctx, u32 address) {
    if ((address == 0x800D84D8u || address == 0x800D8808u)) noclip_place(ctx, ctx->gpr[3]);   /* before it draws */
    if (address != 0x800D84D8u && address != 0x800D8808u) return false;
    if (fpv_render(ctx, address)) return true;   /* first-person view: the own model runs but is not shown */
    if (!hostgfx_hide_player()) return false;
    const u32 slot = gc_read_u32(ctx, 0x8057C368u);
    if (slot >= 12) return false;
    const u32 player = gc_read_u32(ctx, 0x804A2D78u + 4*slot);
    if (!player || ctx->gpr[3] != player) return false;
    ctx->pc = ctx->lr & ~3u;
    return true;
}
/* Title menu 5th entry ("Official Website", game-mode selection 7): the retail game loads
 * scene 19 and boots Sega's web browser (switcher.dol), which no longer exists and closes
 * Caelum. PC replacement, always on (ports ON or OFF), every language/region:
 *  - its label is text group 0x2A entry 7 (PSO3_Text_GetString_Thunk2; the menu is font text,
 *    not a texture). Text_GetString is a leaf compiled into its callers, so instead the loaded
 *    text table entry itself is overwritten with "GitHub" once per pad frame; a language change
 *    reloads the table and the next frame re-applies it.
 *  - its handler (801BAFC4, Scene_Request(19)) instead opens the project page in the OS
 *    browser and re-requests the current title scene.
 * The label is not changed during input tape recording/replay, so recorded title screens stay exact. The handler
 * stays on during tapes (2026-11-22: with it suspended, choosing the entry while recording ran the original - it loaded
 * switcher.dol and asked for a console reset, which ended Caelum and left the recording without its manifest); a
 * replay does not open the browser. */
#ifdef _WIN32
#include <shellapi.h>
#else
#include <spawn.h>
extern char** environ;
#endif
#define TITLE_GITHUB_URL "https://www.github.com/theanine3d/caelum"
/* open a web page in the system browser (Windows: the shell; Linux: xdg-open, not waited for) */
static void host_open_url(const char* url) {
#ifdef _WIN32
    ShellExecuteA(NULL, "open", url, NULL, NULL, SW_SHOWNORMAL);
#else
    char* argv[] = { (char*)"xdg-open", (char*)url, NULL };
    pid_t pid;
    if (posix_spawnp(&pid, "xdg-open", NULL, NULL, argv, environ) != 0)
        printf("  [title] cannot start xdg-open for %s\n", url);
#endif
}
static int title_github_enabled(void) {
    return !hostgfx_tape_recording() && !hostgfx_tape_replaying();
}
static int in_ram(CPUState* ctx, u32 a) { return a >= 0x80000000u && a < (GC_RAM_BASE + ctx->ram_size); }
static void title_github_text(CPUState* ctx) {
    static const char label[] = "GitHub";
    if (!title_github_enabled()) return;
    const u32 groups = gc_read_u32(ctx, 0x80581F20u - 0x5A0Cu);   /* r13-0x5A0C: text group table */
    if (!in_ram(ctx, groups)) return;
    const u32 entries = gc_read_u32(ctx, groups + 0x2Au * 4);
    if (!in_ram(ctx, entries)) return;
    const u32 text = gc_read_u32(ctx, entries + 7 * 4);
    if (!in_ram(ctx, text)) return;
    u32 length = 0;
    while (length < 64 && mem_read8(ctx, text + length)) length++;
    if (length < sizeof label - 1 || length >= 64) return;
    int same = length == sizeof label - 1;
    for (u32 i = 0; same && i < length; i++) same = mem_read8(ctx, text + i) == (u8)label[i];
    if (same) return;
    for (u32 i = 0; i < sizeof label; i++) mem_write8(ctx, text + i, (u8)label[i]);
}
static bool title_github_call(CPUState* ctx, u32 address) {
    /* TGameModeSelect_StartExitTransition(select) runs once the menu decided, before the exit
     * fade. For entry 7: open the page, rebuild the choice window the way the game's own cancel
     * does (TChoiceMenu_UpdateChoice), keep the cursor on the entry and report "not finished"
     * (r3 = 0) so TGameModeSelect_ConfirmSelection does nothing. The title never leaves. */
    if (address == 0x801BAD70u) {
        const u32 select = ctx->gpr[3];
        if (!in_ram(ctx, select) || gc_read_u32(ctx, select + 0x18) != 0x80469CDCu ||
            (gc_read_u32(ctx, select + 0x3C) & 2u)) return false;
        const u32 choice = gc_read_u32(ctx, select + 0x24);
        if (!in_ram(ctx, choice) || gc_read_u32(ctx, choice + 0x24) != 2u || gc_read_u32(ctx, choice + 0x20) != 7u)
            return false;
        printf("[title] GitHub: opening the project page in the default browser\n");
        fflush(stdout);
        if (!hostgfx_tape_replaying()) host_open_url(TITLE_GITHUB_URL);
        const u32 lr = ctx->lr;
        u32 args[2] = { gc_read_u32(ctx, choice + 0x40), 0 };
        if (in_ram(ctx, args[0])) host_guest_call(ctx, 0x80017B74u, 1, args);         /* PSO3_UIObject_MarkForDelete */
        args[0] = choice; args[1] = 0;
        const u32 window = host_guest_call(ctx, 0x801B9E8Cu, 2, args);         /* PSO3_TChoiceMenu_CreateChoiceMenu */
        gc_write_u32(ctx, choice + 0x40, window);
        gc_write_u32(ctx, choice + 0x20, 0);
        gc_write_u32(ctx, choice + 0x24, 1);                                   /* choosing again */
        if (in_ram(ctx, window)) {                                                  /* cursor stays on the entry */
            const u32 at = window + 0x40 + 2;
            mem_write8(ctx, at, 0); mem_write8(ctx, at + 1, 4);
        }
        ctx->gpr[3] = 0;
        ctx->lr = lr;
        ctx->pc = lr & ~3u;
        return true;
    }
    /* the handler is reached through __ptmf_scall (no hook there); its cross-chunk
     * Scene_Request(19) call from 801BAFE0 is. Redirect it to the current title scene. */
    if (address == 0x8000EA98u && ctx->gpr[3] == 0x13u && (ctx->lr & ~3u) == 0x801BAFE0u) {
        printf("[title] GitHub: opening the project page in the default browser\n");
        fflush(stdout);
        if (!hostgfx_tape_replaying()) host_open_url(TITLE_GITHUB_URL);
        ctx->gpr[3] = gc_read_u32(ctx, 0x80496520u);            /* stay on the title instead of scene 19 */
        return false;                                            /* Scene_Request itself runs as usual */
    }
    return false;
}

static int slow_loading_depth;
static int slow_loading_enabled(void) {
#ifndef PSO_DEBUG_BUILD
    return 0;
#endif
    if (hostgfx_tape_recording() || hostgfx_tape_replaying()) return 0;
    const char* test = getenv("PSO_FORCE_SLOW_LOADING");
    return (test && test[0] && test[0] != '0') || hostgfx_slow_loading();
}
static bool slow_loading_call(CPUState* ctx, u32 address) {
    if ((address != 0x801BC160u && address != 0x8001A060u) || slow_loading_depth || !slow_loading_enabled()) return false;
    const int scene_loading = address == 0x8001A060u;
    const u32 controller = scene_loading ? gc_read_u32(ctx, 0x8057C0F0u) : 0;
    /* Mode2 deliberately has no loading animation. Preserve that retail policy. */
    if (scene_loading && gc_read_u32(ctx,0x8057C0F4u) == 2) return false;
    if (scene_loading ? !controller :
        (!(gc_read_u32(ctx, 0x8057D3F0u) & 2u) || !gc_read_u32(ctx, 0x8057D3FCu) ||
         !gc_read_u32(ctx, 0x8057D400u))) return false;
    u32 gpr[32], gqr[8], lr=ctx->lr, ctr=ctx->ctr, cr=ctx->cr, xer=ctx->xer, fpscr=ctx->fpscr, pc=ctx->pc;
    f64 fpr[32], ps1[32];
    memcpy(gpr,ctx->gpr,sizeof gpr);memcpy(gqr,ctx->gqr,sizeof gqr);
    memcpy(fpr,ctx->fpr,sizeof fpr);memcpy(ps1,ctx->ps1,sizeof ps1);
    slow_loading_depth=1;
    const ULONGLONG start=GetTickCount64();
    unsigned frames=0;
    printf("[slow loading] holding %s loading screen for 4 seconds\n",scene_loading ? "scene" : "boot");fflush(stdout);
    while (slow_loading_enabled() && GetTickCount64()-start < 4000) {
        if (scene_loading) {
            if (gc_read_u32(ctx,0x8057C0F0u) != controller) break;
            host_guest_call(ctx,0x8004D54Cu,0,NULL); /* normal loading object trees/frame */
        } else {
            host_guest_call(ctx,0x801BC094u,0,NULL); /* boot animation update/render */
            host_guest_call(ctx,0x800FC81Cu,0,NULL); /* normal present/input/audio */
        }
        ++frames;
    }
    printf("[slow loading] released after %llu ms, %u frames\n",(unsigned long long)(GetTickCount64()-start),frames);
    fflush(stdout);
    memcpy(ctx->gpr,gpr,sizeof gpr);memcpy(ctx->gqr,gqr,sizeof gqr);
    memcpy(ctx->fpr,fpr,sizeof fpr);memcpy(ctx->ps1,ps1,sizeof ps1);
    ctx->lr=lr;ctx->ctr=ctr;ctx->cr=cr;ctx->xer=xer;ctx->fpscr=fpscr;ctx->pc=pc;
    host_guest_call(ctx,address,0,NULL); /* same original/ported release, recursion guarded */
    slow_loading_depth=0;
    ctx->pc=lr&~3u;
    return true;
}

static int widescreen_room_cull_depth;

static bool widescreen_room_cull(CPUState* ctx, u32 address) {
    if (widescreen_room_cull_depth) return false;            /* nested (or our own call): run the body */
    const float f = hostgfx_wide_factor();
    if (f >= 1.f) return false;
    const u32 camera = gc_read_u32(ctx, ctx->gpr[13] - 0x5DB8u);
    if (!camera) return false;
    const u32 at = camera + 0x19Cu, old = gc_read_u32(ctx, at);
    const double a = (double)(s32)old * (6.283185307179586 / 65536.0);
    s32 wide = 0x3FFF;                                       /* 90 degrees: only "behind the camera" culls */
    if (f > 0.f && a > 0.0 && a < 1.5707963)
        wide = (s32)(atan(tan(a) / f) * (65536.0 / 6.283185307179586));
    if (wide > 0x3FFF) wide = 0x3FFF;
    const u32 ret = ctx->lr & ~3u;
    const u32 args[3] = { ctx->gpr[3], ctx->gpr[4], ctx->gpr[5] };
    gc_write_u32(ctx, at, (u32)wide);
    widescreen_room_cull_depth++;
    host_guest_call(ctx, address, 3, args);
    widescreen_room_cull_depth--;
    gc_write_u32(ctx, at, old);
    ctx->pc = ret;
    return true;
}

/* --- near-camera model pop-in (2026-10-29, 4:3 and widescreen; PSO_NEAR_MODEL_HIDE=1 restores the original).
 * Battle stage scenery drawn through PSO3_Nj_DrawModelAtTransform_Thunk (0x80317034, a stage draw callback)
 * walks its object tree with PSO3_Nj_DrawModelAtTransform (0x80316D9C): a node whose bounding sphere holds the
 * camera (view-space distance to its centre < radius) takes a "near" branch that the thunk disables (flag 2), so
 * the model vanished while the camera was inside its sphere and popped back on leaving (final battle fly-in,
 * play_1029_153628.q1: display list 813402A0, radius ~109, hidden 14 frames). The near branch is skipped when
 * radius <= the double at 0x8042E8A0 (0.0001, "tiny model"); while the thunk runs, that threshold is raised so
 * every node takes the normal draw path, then restored. Both the recompiled body and the port (nj_rndb.c) read
 * the constant from memory. --- */
static bool near_model_draw(CPUState* ctx, u32 address) {
    static int keep = -1;
    if (keep < 0) { const char* e = getenv("PSO_NEAR_MODEL_HIDE"); keep = e && e[0] == '1'; }
    static int inside;
    if (keep || inside) return false;
    const u32 at = 0x8042E8A0u, hi = gc_read_u32(ctx, at), lo = gc_read_u32(ctx, at + 4u);
    const u32 ret = ctx->lr & ~3u;
    const u32 args[3] = { ctx->gpr[3], ctx->gpr[4], ctx->gpr[5] };
    gc_write_u32(ctx, at, 0x7FEFFFFFu);                  /* DBL_MAX */
    gc_write_u32(ctx, at + 4u, 0xFFFFFFFFu);
    inside = 1;
    host_guest_call(ctx, address, 3, args);
    inside = 0;
    gc_write_u32(ctx, at, hi);
    gc_write_u32(ctx, at + 4u, lo);
    ctx->pc = ret;
    return true;
}

static bool widescreen_cull_project(CPUState* ctx) {
    static int inside;
    if (inside) return false;
    bool test = widescreen_cull_depth > 0;
    switch (ctx->lr & ~3u) {                   /* the recompiled tests' own call sites */
    case 0x8005C298u: case 0x8005C2F4u: case 0x800B8754u: case 0x800B87B4u:
    case 0x800C5DBCu: case 0x800C5E24u: case 0x800C5FBCu: case 0x800C6024u:
        test = true;
        break;
    default:
        break;
    }
    if (!test) return false;
    const float f = hostgfx_wide_factor();
    if (f >= 1.f) return false;
    const u32 ret = ctx->lr & ~3u, out = ctx->gpr[5];
    const u32 args[3] = { ctx->gpr[3], ctx->gpr[4], out };
    inside = 1;
    host_guest_call(ctx, 0x803873A0u, 3, args);
    inside = 0;
    u32 bits = gc_read_u32(ctx, out);
    float x;
    memcpy(&x, &bits, 4);
    x = 320.f + (x - 320.f) * f;
    memcpy(&bits, &x, 4);
    gc_write_u32(ctx, out, bits);
    ctx->pc = ret;
    return true;
}

/* Faster COM Opponents (launcher Enhance tab, ini [gameplay] faster_com -> PSO_FASTER_COM / live value,
 * hostgfx_faster_com; pso_ep3_fast_com.md). Removes the COM AI's own waits in OFFLINE battles. The AI context
 * (vtable 0x8047D970) runs one handler per phase from PSO3_AI_PhaseDriver 0x8025AF90; +0x34 = new-phase flag
 * (first tick only). The waits:
 *   0x8025AD98 / 0x8025AD74  redraw prompt / dice: fixed 60-tick countdown at +0x44 (via 0x8025ADBC)
 *   0x8025FFEC               set / move / act: plan one step per tick (PSO3_AI_PlanDriver 0x80270860),
 *                            then hold until the 10-tick countdown at +0x48 runs out; state at +0x4C
 *   0x8026E0EC               defense: 30-tick countdown at +0x48 (150 if a human teammate attacks)
 *   0x8025C6F0               draw-phase discards: 20 ticks first, then 20 per discarded card (+0x48)
 * Only those countdowns change (and planning finishes in one tick); every decision is the game's own. The
 * AI runs only for COM seats (client +0x78 bit 0), so human seats are never affected. Never active online:
 * the game mode word r13-0x440C (0x8057DB14) must not be 3 (online: set when Online is chosen, recording
 * online_mod_test) or 4 (spectator), and no game socket may be open (nets_open_count, live / recorded /
 * replayed). Online battles do run COM seats locally (online_mod_test seat 1), so both guards matter. Called before the body runs, from recomp_host_call
 * (dispatched calls) and pso_port_entry (same-chunk calls), so ports OFF behaves the same; never handles the
 * call. PSO_FAST_COM_LOG=1 (test aid) logs phase starts, command sends and game-mode changes with pad frames
 * (temp/fastcom_1112/analyze.py). */
extern int nets_open_count(void);
#define FAST_COM_MODE_WORD 0x8057DB14u          /* r13-0x440C: 0 title/offline, 2 story, 3 online, 4 spectator */
static int fast_com_log(void) {
    static int m = -1;
    if (m < 0) { const char* e = getenv("PSO_FAST_COM_LOG"); m = e && e[0] == '1'; }
    return m;
}
static int fast_com_active(CPUState* ctx) {
    if (!hostgfx_faster_com()) return 0;
    const u32 mode = gc_read_u32(ctx, FAST_COM_MODE_WORD);
    return mode != 3 && mode != 4 && nets_open_count() == 0;
}
/* once per pad frame, log only: game mode word and open sockets when either changes */
static void fast_com_frame_log(CPUState* ctx) {
    static u32 last_mode = 0xFFFFFFFFu; static int last_socks = -1;
    if (!fast_com_log()) return;
    const u32 mode = gc_read_u32(ctx, FAST_COM_MODE_WORD);
    const int socks = nets_open_count();
    if (mode == last_mode && socks == last_socks) return;
    last_mode = mode; last_socks = socks;
    printf("  [fastcom] f=%llu game mode %u, %d socket(s) open -> %s\n", frame, mode, socks,
           fast_com_active(ctx) ? "active" : hostgfx_faster_com() ? "inactive (online)" : "inactive (option off)");
}
static void fast_com_call(CPUState* ctx, u32 address) {
    if (address - 0x8025AD74u > 0x8026E0ECu - 0x8025AD74u) return;
    const char* h;
    switch (address) {
    case 0x8025AD98u: h = "redraw"; break;
    case 0x8025AD74u: h = "dice"; break;
    case 0x8025FFECu: h = "think"; break;
    case 0x8026E0ECu: h = "defense"; break;
    case 0x8025C6F0u: h = "discard"; break;
    default: return;
    }
    const int log = fast_com_log();
    const int on = fast_com_active(ctx);
    if (!on && !log) return;
    const u32 ai = ctx->gpr[3];
    if (ai < 0x80000000u || ai >= (GC_RAM_BASE + ctx->ram_size)) return;
    const int seat = (int)(short)(gc_read_u32(ctx, ai + 0x1C) >> 16);
    if (gc_read_u32(ctx, ai + 0x34)) {          /* first tick of the phase: the body sets the countdowns */
        if (log) printf("  [fastcom] f=%llu seat=%d start %s%s\n", frame, seat, h, on ? " (fast)" : "");
        return;
    }
    if (address == 0x8025FFECu) {
        if (on && gc_read_u32(ctx, ai + 0x4C) == 1) {
            /* finish the plan now; the body runs after this hook returns: keep every register it may read */
            u32 sg[32]; f64 sf[32], sp1[32];
            const u32 sctr = ctx->ctr, scr = ctx->cr, sxer = ctx->xer, sfpscr = ctx->fpscr;
            memcpy(sg, ctx->gpr, sizeof sg); memcpy(sf, ctx->fpr, sizeof sf); memcpy(sp1, ctx->ps1, sizeof sp1);
            u32 args[2] = { ai, 1 };
            int n = 0;
            while (n < 64 && host_guest_call(ctx, 0x80270860u, 2, args) == 0) n++;
            memcpy(ctx->gpr, sg, sizeof sg); memcpy(ctx->fpr, sf, sizeof sf); memcpy(ctx->ps1, sp1, sizeof sp1);
            ctx->ctr = sctr; ctx->cr = scr; ctx->xer = sxer; ctx->fpscr = sfpscr;
            if (n < 64) gc_write_u32(ctx, ai + 0x4C, 2);   /* PlanDriver reported done (its state is now 2) */
        }
        if (on && gc_read_u32(ctx, ai + 0x4C) == 2) gc_write_u32(ctx, ai + 0x48, 0);
        if (log && gc_read_u32(ctx, ai + 0x4C) == 2 && (int)gc_read_u32(ctx, ai + 0x48) <= 1)
            printf("  [fastcom] f=%llu seat=%d send\n", frame, seat);
        return;
    }
    if (!on) return;
    if (address == 0x8025AD98u || address == 0x8025AD74u) gc_write_u32(ctx, ai + 0x44, 0);
    else if (address == 0x8026E0ECu) gc_write_u32(ctx, ai + 0x48, 1);
    else if (address == 0x8025C6F0u) gc_write_u32(ctx, ai + 0x48, 0);
}

/* Skip Opening Intro (launcher Enhance tab, ini [gameplay] skip_intro -> PSO_SKIP_INTRO / live value,
 * hostgfx_skip_intro; pso_ep3_skip_intro.md). Boot shows TLogo (scene 1: the SEGA / Sonic Team card, then the
 * middleware card), then the title (scene 10, PSO3_Title_Setup 0x801BB610) opens with a narrative ("Seekers of
 * light...") before the logo, copyright and PRESS START. Both are skipped with the game's own paths:
 *   PSO3_TLogo_Update 0x8009D990: state +0x20 = 4 / 5 waits for logo card +0x2c (TCardLogo 0 / 1) to finish.
 *     The card is deleted (PSO3_UIObject_MarkForDelete 0x80017B74, what states 4 / 5 do themselves) and the state
 *     becomes 7, which requests scene 10. The progressive-scan prompt (states 0-3) is left alone.
 *   PSO3_TCardAeFrameAnim_Update 0x801BB920 (the title animation): in state +0x40 = 0 it skips to the logo screen
 *     (clip 0x1A9, logo layer shown, state 1) when Start is pressed, the narrative ends, or the word r13-0x4B40
 *     (0x8057D3E0) is set - a request the game reads and clears but never sets. Setting it gives that branch
 *     without a press (no fade or sound; Start then opens the menu as usual).
 * Called before the body from recomp_host_call / pso_port_entry like fast_com_call; never handles the call. */
#define SKIP_INTRO_REQUEST 0x8057D3E0u          /* r13-0x4B40 */
static void skip_intro_apply(CPUState* ctx, u32 address);
/* asked on every hooked call: the address test is inline, the rest is not (pso_ep3_perf_profile.md rank 3) */
static inline void skip_intro_call(CPUState* ctx, u32 address) {
    if (address != 0x8009D990u && address != 0x801BB920u) return;
    skip_intro_apply(ctx, address);
}
static __attribute__((noinline)) void skip_intro_apply(CPUState* ctx, u32 address) {
    if (!hostgfx_skip_intro()) return;
    const u32 obj = ctx->gpr[3];
    if (obj < 0x80000000u || obj >= (GC_RAM_BASE + ctx->ram_size)) return;
    if (address == 0x801BB920u) {
        if (gc_read_u32(ctx, obj + 0x40) == 0 && !gc_read_u32(ctx, SKIP_INTRO_REQUEST)) {
            gc_write_u32(ctx, SKIP_INTRO_REQUEST, 1);
            printf("  [skip intro] pad frame %llu: title narrative skipped\n", frame);
        }
        return;
    }
    const u32 state = gc_read_u32(ctx, obj + 0x20), card = gc_read_u32(ctx, obj + 0x2C);
    if ((state != 4 && state != 5) || card < 0x80000000u || card >= (GC_RAM_BASE + ctx->ram_size)) return;
    /* the body runs after this hook returns: keep every register it may read */
    u32 sg[32]; f64 sf[32], sp1[32];
    const u32 sctr = ctx->ctr, scr = ctx->cr, sxer = ctx->xer, sfpscr = ctx->fpscr;
    memcpy(sg, ctx->gpr, sizeof sg); memcpy(sf, ctx->fpr, sizeof sf); memcpy(sp1, ctx->ps1, sizeof sp1);
    host_guest_call(ctx, 0x80017B74u, 1, &card);           /* PSO3_UIObject_MarkForDelete */
    memcpy(ctx->gpr, sg, sizeof sg); memcpy(ctx->fpr, sf, sizeof sf); memcpy(ctx->ps1, sp1, sizeof sp1);
    ctx->ctr = sctr; ctx->cr = scr; ctx->xer = sxer; ctx->fpscr = sfpscr;
    gc_write_u32(ctx, obj + 0x2C, 0);
    gc_write_u32(ctx, obj + 0x20, 7);
    printf("  [skip intro] pad frame %llu: logo cards skipped (state %u)\n", frame, state);
}

/* Optional PAL adaptations of FuzziqerSoftware's USA Action Replay codes.
 * LR filters reproduce the original patch sites in generated callers. Readable callers
 * that replace LR with the host-call sentinel use the shared policies explicitly.
 * PAL sites: 800F32C4, 800F009C, 800F06B8, 801A1C84, 8020018C,
 * 802001A0, 802A5EEC, 80201124, 8012FD44. */
#include "enhance_ar_hooks.h"

/* for the readable ports of TScene_Render / TSceneSora_Render (port/render/cull_scene.c, port/battle/battle1.c):
 * a draw-scope marker for the lighting debug tools, written only while the renderer asks (hostgfx_scope_marker).
 * With ports OFF the generated bodies run and no marker is written: the tools then report scope 0. */
void host_light_scope(CPUState* ctx, unsigned kind) { hostgfx_scope_marker(ctx->ram, ctx->ram_size, kind); }

/* The same markers with readable ports OFF (the generated bodies of PSO3_TScene_Render 0x8011DF64 and
 * PSO3_TSceneSora_Render 0x8011F870 run then, and they write none): while the renderer asks for markers, the call is
 * wrapped - begin marker, the original body, end marker. With ports ON the ports write the markers themselves and
 * this does nothing. Contact shadows and the scene bounce light need the scenery markers (the launcher options
 * would otherwise do nothing with ports OFF). */
/* Battle-opening cinematics (TScreenFlashEffect, 0x802CF114 Update, ported or not): the clip's event list shows the
 * opponent's figure with a type-7 event, and the cinematic camera changes shot one frame after it. On the frame the
 * show event is reached the figure was drawn with the previous shot's camera: one frame of Pollux in the middle of
 * the field before the cut (play_1124_082401.q1, clip t195; 2026-11-24). The game re-applies every reached event each
 * frame, so leaving the show flag (+0x28) off on the event's own frame makes the figure appear one frame later,
 * together with the new shot. Hide events (type 8) are untouched. */
/* Scripted cutscene cameras (TScriptedCamera, mode 3: 0x802522E4 follows a keyframed motion path; ported or not).
 * A camera cut inside a path is two keys one frame apart, so the frame sampled between them is a pose between the two
 * shots: one tick of an in-between view before the new shot (Molae Venti scenic, recording molaeventi, path frames
 * 176 / 177 / 178: eye steps 1.4, 178.8, 53.9, then 1.6; 2026-11-28). After the game samples tick f, the next frame
 * is sampled too (the camera's state saved and put back; no other effect). When both steps are jumps - more than 20
 * units and more than 8 times the step before - tick f is such an in-between sample, and its picture is not shown:
 * the old shot's last picture stays one tick (hostgfx_hold_tick) and the new shot follows cleanly. The camera itself
 * is not changed: the game's later random shot choices depend on where it was (a changed pose at tick 79 changed
 * the shot at tick 476), and replays / online play must see the original state. PSO_SCRIPTED_PATH_FIX=0: off. */
/* Stage light after a camera cut (2026-11-28, recording molaeventi; every stage). The stage's light object
 * (TLightObject_Render 0x8008E1BC, a scene object) turns the world light direction (0x8049AAC0) into view space with
 * the matrix current when it is drawn, into 0x8049AACC; characters, figures and props light themselves from that.
 * Whatever is drawn before the light object in a frame used the previous tick's camera: unseen while the camera moves
 * a little, but on the first tick after a cut half the scene was lit from the old shot's side (the cliffs and the
 * airship of Molae Venti dark for one tick). When the frame's camera is set (MTXLookAt 0x8031F22C) and the light
 * object was drawn in the last frames, the view-space direction is made from the new camera at once - the same sum
 * the light object does (rotation x world direction, normalised). Only the light direction changes; game logic never
 * reads it. PSO_STAGE_LIGHT_FIX=0: off. */
static unsigned stage_light_seen;   /* frames since TLightObject_Render last ran (0 = never) */
static bool stage_light_call(CPUState* ctx, u32 address) {
    static int inside, off = -1;
    if (off < 0) { const char* e = getenv("PSO_STAGE_LIGHT_FIX"); off = e && e[0] == '0'; }
    if (off) return false;
    if (address == 0x8008E1BCu) { stage_light_seen = 1; if (getenv("PSO_STAGE_LIGHT_TRACE")) { fprintf(stdout, "  [stagelight] light object\n"); fflush(stdout); } return false; }   /* the light object: noted, then it runs */
    if (address != 0x8031F22Cu || inside) return false;
    const u32 mtx = ctx->gpr[3], ret = ctx->lr & ~3u;
    const u32 a[4] = { ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], ctx->gpr[6] };
    inside = 1;
    host_guest_call(ctx, address, 4, a);
    inside = 0;
    if (stage_light_seen && stage_light_seen < 4) {
        union { u32 u; float f; } v;
        float m[9], w[3], o[3];
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) {   /* the camera matrix is usually in the locked-cache scratchpad */
                const u32 at = mtx + (u32)(i * 16 + j * 4);
                v.u = lc_hit(at, 4) ? (u32)lc_read(at, 4) : gc_read_u32(ctx, at);
                m[i * 3 + j] = v.f;
            }
        for (int i = 0; i < 3; i++) { v.u = gc_read_u32(ctx, 0x8049AAC0u + 4u * (u32)i); w[i] = v.f; }
        for (int i = 0; i < 3; i++) o[i] = m[i * 3] * w[0] + m[i * 3 + 1] * w[1] + m[i * 3 + 2] * w[2];
        const float len = sqrtf(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]);
        if (len > 1e-6f && isfinite(len)) {
            if (getenv("PSO_STAGE_LIGHT_TRACE")) {   /* the light object's result of the last frame against ours */
                float old[3];
                for (int i = 0; i < 3; i++) { v.u = gc_read_u32(ctx, 0x8049AACCu + 4u * (u32)i); old[i] = v.f; }
                fprintf(stdout, "  [stagelight] was (%.3f %.3f %.3f) now (%.3f %.3f %.3f)\n", old[0], old[1], old[2],
                        o[0] / len, o[1] / len, o[2] / len);
                fflush(stdout);
            }
            for (int i = 0; i < 3; i++) { v.f = o[i] / len; gc_write_u32(ctx, 0x8049AACCu + 4u * (u32)i, v.u); }
        }
    }
    if (stage_light_seen) stage_light_seen++;   /* reset to 1 each time the light object runs */
    ctx->pc = ret;
    return true;
}

static bool scripted_path_call(CPUState* ctx, u32 address) {
    static int inside;
    static u32 hist_obj, hist_n;
    static float hist[2][6];   /* [0] the last tick's eye + target, [1] the one before */
    if (address != 0x802522E4u || inside) return false;
    { static int off = -1; if (off < 0) { const char* e = getenv("PSO_SCRIPTED_PATH_FIX"); off = e && e[0] == '0'; } if (off) return false; }   /* test switch */
    const u32 obj = ctx->gpr[3], ret = ctx->lr & ~3u;
    union { u32 u; float f; } v;
    const u32 frame_before = gc_read_u32(ctx, obj + 0xEC);
    const u32 a[1] = { obj };
    inside = 1;
    const u32 result = host_guest_call(ctx, address, 1, a);
    float now[6];
    for (int i = 0; i < 6; i++) { v.u = gc_read_u32(ctx, obj + 0xCC + 4 * i); now[i] = v.f; }   /* eye +0xCC, target +0xD8 */
    if (obj != hist_obj) { hist_obj = obj; hist_n = 0; }
    if (result == 0 && hist_n >= 2) {
        /* the next frame: the camera's fields put back afterwards (the call samples +0xEC, which now holds f + 1) */
        enum { SAVE_FROM = 0x50, SAVE_LEN = 0x158 };
        u8 save[SAVE_LEN];
        for (u32 i = 0; i < SAVE_LEN; i++) save[i] = ctx->ram[obj + SAVE_FROM + i - GC_RAM_BASE];
        const u32 r1 = host_guest_call(ctx, address, 1, a);
        float next[6];
        for (int i = 0; i < 6; i++) { v.u = gc_read_u32(ctx, obj + 0xCC + 4 * i); next[i] = v.f; }
        for (u32 i = 0; i < SAVE_LEN; i++) ctx->ram[obj + SAVE_FROM + i - GC_RAM_BASE] = save[i];
        if (r1 == 0) {
            const float* e1 = hist[0];
            const float* e2 = hist[1];
            const float before = sqrtf((e1[0] - e2[0]) * (e1[0] - e2[0]) + (e1[1] - e2[1]) * (e1[1] - e2[1]) + (e1[2] - e2[2]) * (e1[2] - e2[2]));
            const float d1 = sqrtf((now[0] - e1[0]) * (now[0] - e1[0]) + (now[1] - e1[1]) * (now[1] - e1[1]) + (now[2] - e1[2]) * (now[2] - e1[2]));
            const float d2 = sqrtf((next[0] - now[0]) * (next[0] - now[0]) + (next[1] - now[1]) * (next[1] - now[1]) + (next[2] - now[2]) * (next[2] - now[2]));
            const float jump = before * 8.f > 20.f ? before * 8.f : 20.f;
            if (d1 > jump && d2 > jump) {
                if (getenv("PSO_CAM_CUT_TRACE")) {
                    fprintf(stdout, "  [camcut] path frame %.0f: in-between sample (steps %.1f / %.1f / %.1f) - its picture is not shown\n",
                            (double)((union { u32 u; float f; }){ .u = frame_before }).f, before, d1, d2);
                    fflush(stdout);
                }
                hostgfx_hold_tick();
            }
        }
    }
    inside = 0;
    if (result == 0) {
        for (int i = 0; i < 6; i++) { hist[1][i] = hist[0][i]; hist[0][i] = now[i]; }
        if (hist_n < 2) hist_n++;
    } else hist_n = 0;
    ctx->gpr[3] = result;
    ctx->pc = ret;
    return true;
}

static bool cine_show_call(CPUState* ctx, u32 address) {
    static int inside;
    if (address != 0x802CF114u || inside) return false;
    const u32 self = ctx->gpr[3], ret = ctx->lr & ~3u;
    const u32 before = gc_read_u32(ctx, self + 0x28);
    const s32 frame = (s32)gc_read_u32(ctx, self + 0x1C);
    int show_now = 0;   /* a show event starts exactly on this frame */
    const u32 script = gc_read_u32(ctx, self + 0x20);
    if (script >= GC_RAM_BASE && script - GC_RAM_BASE + 0x20u <= ctx->ram_size) {
        u32 e = gc_read_u32(ctx, script + 0x1C);
        s32 t = 0;
        for (int k = 0; k < 256 && e >= GC_RAM_BASE && e - GC_RAM_BASE + 12u <= ctx->ram_size; k++, e += 12) {
            const s32 kind = (s16)(gc_read_u32(ctx, e) >> 16), dur = (s16)(gc_read_u32(ctx, e) & 0xFFFFu);
            if (kind >= 0xE || t > frame) break;
            if (kind == 7 && t == frame) show_now = 1;
            t += dur;
        }
    }
    const u32 a[1] = { self };
    inside = 1;
    host_guest_call(ctx, address, 1, a);   /* the port when ports are on, the original otherwise */
    inside = 0;
    if (show_now && before == 0) gc_write_u32(ctx, self + 0x28, 0);
    ctx->pc = ret;
    return true;
}

static bool light_scope_call(CPUState* ctx, u32 address) {
    static int inside;
    /* PSO3_StageComp_UnguisLapisProp_Render 0x802331AC: Unguis Lapis draws its whole stage (tree, ground, plants) as a
     * stage component, after the (empty) scene sections. Wrapped as scenery too, ports ON or OFF (it has no port), so
     * the bounce light and the scenery mesh see it (pso_ep3_modern_lighting_plan.md section 18). */
    const int stage_prop = address == 0x802331ACu;
    if ((address != 0x8011DF64u && address != 0x8011F870u && !stage_prop) || inside || (!stage_prop && port_on()) ||
        !hostgfx_scope_wanted()) return false;
    const u32 self = ctx->gpr[3], ret = ctx->lr & ~3u;
    const unsigned begin = address == 0x8011F870u ? 5 : stage_prop ? 7 : 3;   /* 7 / 8: scenery, not for the mesh */
    inside = 1;
    hostgfx_scope_marker(ctx->ram, ctx->ram_size, begin);
    const u32 a[1] = { self };
    /* the stage prop: through the dispatcher, so its readable port runs when active (`inside` stops the recursion);
     * the scene renders: the generated body (with ports ON their ports write the markers themselves) */
    if (stage_prop) host_guest_call(ctx, address, 1, a);
    else host_guest_call_original(ctx, address, 1, a);
    hostgfx_scope_marker(ctx->ram, ctx->ram_size, begin + 1);
    inside = 0;
    ctx->pc = ret;
    return true;
}

static u32 ui_entry_dispatched;
static void ui_entry(CPUState* ctx,u32 address){
    hostgfx_track_call(ctx->gpr[1], address, ctx->gpr[3]);   /* owner tags: which function each caller frame called last */
    if (address == 0x80031E4Cu || address == 0x80031C80u)
        hostgfx_shadow_marker(ctx->ram, ctx->ram_size, address == 0x80031E4Cu ? 1 : 2);
    if((address>=0x8014E000u&&address<0x80184000u)||address==0x800A2C18u||address==0x800A2700u||address==0x80052624u)
        hostgfx_ui_call(ctx->ram,ctx->ram_size,ctx->gpr[1],ctx->lr,address,ctx->gpr[3],ctx->gpr[4]);
}
/* Port-only addresses (pso_ep3_perf_profile.md rank 2): fast_chain.h, generated by tools/gen_fast_chain.py on every
 * build, lists the hooked addresses that no host hook can match. For them the hook chain (recomp_host_call_inner and
 * the same checks in pso_port_entry) is skipped; everything around it - guest bypass, Faster COM, Skip Intro,
 * ui_entry (widescreen UI tracking), ui_entry_dispatched and the port dispatch - runs exactly as before.
 * PSO_HOOK_CHAIN=full turns the skip off (A/B checks). */
#if defined(__has_include)
#if __has_include("fast_chain.h")
#include "fast_chain.h"
#endif
#endif
#ifdef FAST_CHAIN_H
static unsigned char chain_skip_bits[(FAST_CHAIN_HI - FAST_CHAIN_LO) / 4 / 8 + 1];
static int chain_skip_state;                            /* 0 = not set up yet, 1 = on, -1 = off */
static void chain_skip_init(void) {
    const char* e = getenv("PSO_HOOK_CHAIN");
    if (e && !strcmp(e, "full")) { chain_skip_state = -1; return; }
    for (size_t k = 0; k < sizeof fast_chain_skip_addr / sizeof fast_chain_skip_addr[0]; k++) {
        const u32 i = (fast_chain_skip_addr[k] - FAST_CHAIN_LO) >> 2;
        chain_skip_bits[i >> 3] |= (unsigned char)(1u << (i & 7));
    }
    chain_skip_state = 1;
}
static inline bool chain_skippable(u32 address) {
    if (chain_skip_state <= 0) {
        if (chain_skip_state < 0) return false;
        chain_skip_init();
        if (chain_skip_state < 0) return false;
    }
    const u32 off = address - FAST_CHAIN_LO;
    if (off >= FAST_CHAIN_HI - FAST_CHAIN_LO || (address & 3u)) return false;
    const u32 i = off >> 2;
    return (chain_skip_bits[i >> 3] >> (i & 7)) & 1u;
}
#else
static inline bool chain_skippable(u32 address) { (void)address; return false; }
#endif

/* GXBegin / GXCallDisplayList: widescreen UI draw tracking, and the debug Inspect tag of the draw that follows. They run
 * thousands of times a frame (a battle-opening entrance: ~7,000 GXBegin per frame), and no other hook matches them
 * (tools/gen_fast_chain.py refuses to build when another hook source mentions them), so they are handled here, before
 * the hook chain, and skip it (2026-11-24 slowdown). The hook never handles the call: the port / original runs after. */
static void gx_entry_hook(CPUState* ctx, u32 address) {
    hostgfx_owner_tag(ctx->ram, ctx->ram_size, ctx->gpr[1], ctx->lr, address == 0x803348F4u ? 1u : 3u);
    if (address == 0x803348F4u) hostgfx_ui_draw(ctx->ram, ctx->ram_size, ctx->gpr[1]);
    if (hostgfx_inspect_on())
        hostgfx_inspect_tag(ctx->ram, ctx->ram_size, ctx->gpr[1], ctx->lr, ctx->gpr[3], address);
}
static inline bool recomp_host_call_impl(CPUState* ctx, u32 address, bool chain) {
    if (address == guest_bypass) return false;          /* run the original body (see above) */
    fast_com_call(ctx, address);                        /* Faster COM Opponents; never handles the call */
    skip_intro_call(ctx, address);                      /* Skip Opening Intro; never handles the call */
    ui_entry(ctx,address);ui_entry_dispatched=address;
    if (address == 0x803348F4u || address == 0x80338378u) { gx_entry_hook(ctx, address); chain = false; }
    /* Nj_DrawSpriteQuad writes its quad without GXBegin: its owner tag (battle widescreen by owner) */
    if (address == 0x8038D670u) hostgfx_owner_tag(ctx->ram, ctx->ram_size, ctx->gpr[1], ctx->lr, 2u);
    if (chain && recomp_host_call_inner(ctx, address)) {ui_entry_dispatched=0;return true;}
    /* PSO_PORT=1: a readable replacement stands in for the recompiled function */
    if (address >= 0x8000C000u && address < 0x80317000u && (port_on() || movie_hook_active(address)) &&
        port_dispatch(ctx, address)) {
        ctx->pc = ctx->lr & ~3u;
        cstick_camera_dispatched = 0;   /* the port ran: no entry check follows */
        story_dispatched = 0;
        ui_entry_dispatched=0;
        return true;
    }
    return false;
}
/* the full path: every caller outside main.c's fast dispatch (cpu.host_call, PSO_DISPATCH=slow/check) */
bool recomp_host_call(CPUState* ctx, u32 address) { return recomp_host_call_impl(ctx, address, true); }
/* main.c fast_call, for an address in fast_hook_addr: skips the hook chain for port-only addresses */
bool recomp_host_call_fast(CPUState* ctx, u32 address) {
    return recomp_host_call_impl(ctx, address, !chain_skippable(address));
}

/* the entry check tools/port_entries.py puts at a ported function's label in its generated
 * chunk: callers in the same chunk reach the function with a goto, past the dispatcher. Only the
 * port table is asked here (see that script). */
bool pso_port_entry(CPUState* ctx, u32 address) {
    if (address == guest_bypass) { guest_bypass = 0; return false; }   /* host_guest_call_original */
    if (ui_entry_dispatched != address) fast_com_call(ctx, address);   /* same-chunk calls (Faster COM) */
    if (ui_entry_dispatched != address) skip_intro_call(ctx, address); /* same-chunk calls (Skip Intro) */
    if(ui_entry_dispatched!=address)ui_entry(ctx,address);
    ui_entry_dispatched=0;
    if (chain_skippable(address)) goto port;              /* no hook below can match it (fast_chain.h) */
    if (enhance_ar_call(ctx,address)) return true;
    if (mods_protocol_call(ctx,address)) return true;
    if (cscene_call(ctx,address)) return true;
    if (card_art_call(ctx,address)) return true;
    if (lobby_ext_call(ctx,address)) return true;
    if (asset_loaders_call(ctx,address)) return true; /* 0x80185A60 class-specific player slot preparation */
    if (asset_memory_call(ctx,address)) return true;
    if (scene_buffers_call(ctx,address)) return true;
    if (city_ext_call(ctx,address)) return true;
    if (light_scope_call(ctx,address)) return true;   /* ports OFF: scenery / sky markers for the lighting options */
    if (cine_show_call(ctx,address)) return true;     /* battle-opening cinematic: figure shown with the new shot */
    if (scripted_path_call(ctx,address)) return true; /* scripted camera: no in-between pose at a cut in its path */
    if (stage_light_call(ctx,address)) return true;   /* stage light: from this frame's camera, not the last */
    if (music_ext_call(ctx,address)) return true;
    if (comdeck_ext_call(ctx,address)) return true;   /* ported: RuleMenu_OpenAlt, RuleText_Open, GetRecordPtr, ... */
    if (card_merge_call(ctx,address)) return true;    /* ported: TCardPsoText2_SplitLines (card text of caelum_cards.bin) */
    if (sc_weapons_call(ctx,address)) return true;    /* ported: SetEquipVisualForCard 801FFD2C */
    if (sc_holo_call(ctx,address)) return true;       /* trace: CardSlot_GetSubD8 inside CardFigure_BeginOverlayDraw */
    if (lobby_warps_call(ctx,address)) return true;
    if (lobby_light_call(ctx,address)) return true;   /* caelum_lobby_lights.bin: ported Light_ApplySceneEntry, Global_GetRow64 */
    if (scene_culling_call(ctx,address)) return true;
    if (item_skin_call(ctx,address)) return true;   /* LookupEffectId is ported: same-chunk calls reach it here */
    if (story_char_call(ctx,address)) return true;  /* ported: GetAppearanceForCard, ResolveVariant, DrawAttachedParts */
    if (item_limits_call(ctx,address)) return true; /* item loader functions, several ported */
    if (battle_dof_call(ctx,address)) return true;
    if (address == 0x80344114u) {   /* PSO_MEMCPY_DST=<hex>: debug aid, who copies into that address */
        static long dst = -2;
        if (dst == -2) { const char* e = getenv("PSO_MEMCPY_DST"); dst = e ? (long)strtoul(e, NULL, 16) : -1; }
        if (dst >= 0 && ctx->gpr[3] <= (u32)dst && ctx->gpr[3] + ctx->gpr[5] > (u32)dst) {
            printf("  [memcpy] dst %08X src %08X size %X lr %08X chain", ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], ctx->lr);
            u32 sp = ctx->gpr[1];
            for (int k = 0; k < 12 && sp >= 0x80000000u && sp < (GC_RAM_BASE + ctx->ram_size); k++) { sp = gc_read_u32(ctx, sp); if (sp < 0x80000000u || sp >= (GC_RAM_BASE + ctx->ram_size)) break; printf(" %08X", gc_read_u32(ctx, sp + 4)); }
            printf("\n"); fflush(stdout);
        }
    }
    if (card_any_call(ctx, address)) return true;
    if (debug_hide_player_call(ctx,address)) return true;
    if (slow_loading_call(ctx,address)) return true;
    if (title_github_call(ctx,address)) return true;
    if ((address == 0x8005C1E8u || address == 0x800B869Cu || address == 0x800C5C8Cu || address == 0x800C5EA0u) &&
        widescreen_cull_test(ctx, address))   /* a same-chunk jump to a ported on-screen test */
        return true;
    if (address == 0x800202D0u) {   /* TCameraCtrl_Render (calls ApplyLookAt): debug free camera (dispatcher already, or same-chunk) */
        if (freecam_dispatched) freecam_dispatched = 0;
        else freecam_place(ctx);
    }
    if (address == 0x802304F8u) {   /* CardMode_SetNext: debug stage override (dispatcher already, or same-chunk) */
        if (stage_dispatched) stage_dispatched = 0;
        else debug_stage_hook(ctx);
    }
    if (address == 0x800203F4u) {   /* debug Story tab: serviced by the dispatcher already, or a same-chunk jump */
        if (story_dispatched) story_dispatched = 0;
        else {
            if (fpv_camera_update(ctx)) return true;   /* first-person view: the update, then its camera */
            story_service(ctx);
            fpv_service(ctx);
            if (freecam_on) { freecam_apply(ctx); ctx->pc = ctx->lr & ~3u; return true; }   /* debug free camera */
        }
    }
    if (address == 0x80024250u) {   /* C-stick camera: turned already by the dispatcher, or a same-chunk jump */
        if (cstick_camera_dispatched) cstick_camera_dispatched = 0;
        else cstick_camera(ctx);
    }
    if ((address == 0x8011D3C0u || address == 0x8011CA10u || address == 0x8011CCCCu) &&
        widescreen_room_cull(ctx, address))   /* a same-chunk jump to a ported room-cull pass */
        return true;
    if ((address == 0x8004D104u || address == 0x8004B1CCu || address == 0x8008DB80u || address == 0x8008DA90u ||
         address == 0x80153508u || address == 0x8016C62Cu || address == 0x8024FE0Cu || address == 0x8024F890u) && pso_canonical_call(ctx, address)) return true;
port:
    if ((!port_on() && !movie_hook_active(address)) || !port_dispatch(ctx, address)) return false;
    ctx->pc = ctx->lr & ~3u;
    return true;
}

static bool recomp_host_call_inner(CPUState* ctx, u32 address) {
    if (enhance_ar_call(ctx,address)) return true;
    if (mods_protocol_call(ctx,address)) return true;
    if (cscene_call(ctx,address)) return true;
    if (card_art_call(ctx,address)) return true;
    if (figure_skin_call(ctx,address)) return true;
    if (story_char_call(ctx,address)) return true;
    if (figure_sound_call(ctx,address)) return true;
    if (item_skin_call(ctx,address)) return true;
    if (item_limits_call(ctx,address)) return true;
    if (lobby_ext_call(ctx,address)) return true;
    if (asset_loaders_call(ctx,address)) return true; /* 0x80185A60 class-specific player slot preparation */
    if (asset_memory_call(ctx,address)) return true;
    if (scene_buffers_call(ctx,address)) return true;
    if (city_ext_call(ctx,address)) return true;
    if (light_scope_call(ctx,address)) return true;
    if (cine_show_call(ctx,address)) return true;
    if (scripted_path_call(ctx,address)) return true;
    if (stage_light_call(ctx,address)) return true;
    if (music_ext_call(ctx,address)) return true;
    if (comdeck_ext_call(ctx,address)) return true;   /* ResetAndRank 8028C640 is called through a vtable */
    if (card_merge_call(ctx,address)) return true;    /* TCardPsoText2_SplitLines from another chunk */
    if (sc_weapons_call(ctx,address)) return true;    /* Set / GetEquipVisualForCard through their vtable */
    if (sc_holo_call(ctx,address)) return true;
    if (lobby_warps_call(ctx,address)) return true;
    if (lobby_light_call(ctx,address)) return true;   /* caelum_lobby_lights.bin: ported Light_ApplySceneEntry, Global_GetRow64 */
    if (scene_culling_call(ctx,address)) return true;
    if (battle_dof_call(ctx,address)) return true;
    return recomp_host_call_tail(ctx, address);
}

/* The rest of the hook chain, unchanged and in the same order. It is a separate noinline function because its
 * rarely used blocks (path and line buffers, debug printing, the OS/SDK switch) need a 6.5 KB stack frame: inlined,
 * every hooked call paid ___chkstk_ms and the register saves for it (about 7% of a battle frame,
 * pso_ep3_perf_profile.md rank 1). */
static __attribute__((noinline)) bool recomp_host_call_tail(CPUState* ctx, u32 address) {
    if (address == 0x80344114u) {   /* PSO_MEMCPY_DST=<hex>: debug aid, who copies into that address */
        static long dst = -2;
        if (dst == -2) { const char* e = getenv("PSO_MEMCPY_DST"); dst = e ? (long)strtoul(e, NULL, 16) : -1; }
        if (dst >= 0 && ctx->gpr[3] <= (u32)dst && ctx->gpr[3] + ctx->gpr[5] > (u32)dst) {
            printf("  [memcpy] dst %08X src %08X size %X lr %08X chain", ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], ctx->lr);
            u32 sp = ctx->gpr[1];
            for (int k = 0; k < 12 && sp >= 0x80000000u && sp < (GC_RAM_BASE + ctx->ram_size); k++) { sp = gc_read_u32(ctx, sp); if (sp < 0x80000000u || sp >= (GC_RAM_BASE + ctx->ram_size)) break; printf(" %08X", gc_read_u32(ctx, sp + 4)); }
            printf("\n"); fflush(stdout);
        }
    }
    if (card_any_call(ctx, address)) return true;
    if (debug_hide_player_call(ctx,address)) return true;
    if (slow_loading_call(ctx,address)) return true;
    if (title_github_call(ctx,address)) return true;
    if (address == 0x8023D51Cu && pso_canonical_active()) {
        /* The only static caller is in another chunk (0x802854B8). Normalize
         * before the shared loader copies/unpacks records. Whole-file mods
         * use the canonical schema and must never be converted a second time. */
        u32 offset = 0, length = 0;
        host_files_dir();
        int override = !host_fst ||
            (host_fst_find_exact("PsoCardDataTbl_Base.prs", &offset, &length) && offset >= MOD_VBASE);
        if (!pso_canonical_card_rules(ctx, ctx->gpr[3], pso_canonical_profile()->region, override)) {
            ctx->exception |= PPC_EXC_PROGRAM;
            return true;
        }
    }
    /* caelum_cards.bin (card_merge.h): after the canonical conversion, merge the pack's cards into a copy of the
     * loaded table and let the loader read the copy (r3) */
    if (address == CARDMERGE_FN_LOAD) cardmerge_table(ctx);
    if ((address == 0x8004D104u || address == 0x8004B1CCu || address == 0x8008DB80u || address == 0x8008DA90u ||
         address == 0x80153508u || address == 0x8016C62Cu || address == 0x8024FE0Cu || address == 0x8024F890u) && pso_canonical_call(ctx, address)) return true;
    /* credits movie: PSO3_TMovieCard_DrawFrame draws the picture from the decoder's buffers - the host draws it */
    if (address == 0x802BE5E0u && movie_card_is_hosted(ctx, ctx->gpr[3])) {
        ctx->pc = ctx->lr & ~3u;
        return true;
    }
    /* PSO_FREEZE_HP: PSO3_Card_SetHP(card, hp, ...) on our Story Character with a lower value
     * keeps the held HP (its defeat check runs inside the same call, before the per-frame
     * restore could); cross-chunk calls only */
    if (address == 0x80236A64u && fz_sc && ctx->gpr[3] == fz_sc && (s32)ctx->gpr[4] < (s32)fz_hp) {
        static unsigned fz_hits;
        if (++fz_hits <= 20)
            printf("  [freeze] PSO3_Card_SetHP(SC 0x%08X, %d) -> %u (from %s)\n", fz_sc, (s32)ctx->gpr[4], fz_hp,
                   pso_sym_describe(ctx->lr));
        ctx->gpr[4] = fz_hp;
        return false;
    }
    if (host_files_dir() && address >= 0x8037A000u && address < 0x8037D000u && host_adxf_call(ctx, address))
        return true;
    /* the game's TCP/IP stack (AVE-TCP) and link layer: host sockets (port/net/net_ave.c) */
    if (((address >= 0x803BAB30u && address <= 0x803BADB0u) || (address >= 0x803D1E8Cu && address <= 0x803D38E4u) ||
         address == 0x800A4134u || address == 0x800A33F0u || address == 0x803E0B58u || address == 0x80091F44u || address == 0x800A4278u || address == 0x800A4328u || address == 0x800A4348u) &&
        net_host_call(ctx, address))
        return true;
    /* console-only online prompts answered for the player (port/ui/pc_prompts.c) */
    if ((address == 0x801B5BE4u || address == 0x802FBDBCu || address == 0x8016C62Cu || address == 0x8016968Cu || address == 0x800CA65Cu || address == 0x8008D354u || address == 0x8015261Cu || address == 0x8008C910u ||
         address == 0x800F7D54u || address == 0x80155134u || address == 0x80155F40u) && pc_prompts_call(ctx, address))
        return true;
    if (host_card_call(ctx, address))
        return true;
    /* host sound: the CRI ADXT and MusyX entry points the game calls (host_audio.c) */
    if (address >= 0x80354000u && address < 0x8037A000u && host_audio_call(ctx, address))
        return true;
    /* PSO_LOG_CRYPT=1: log V2 cipher keys (PSO3_V2Crypt_Init(ctx, key)) set from
     * the save-crypt range, for checking tools/lfg.py against real saves */
    if (address == 0x8002A7E8u && getenv("PSO_LOG_CRYPT") &&
        ctx->lr >= 0x80118000u && ctx->lr < 0x8011C000u)
        printf("  [crypt] V2Crypt_Init(ctx=0x%08X, key=0x%08X) from %s\n",
               ctx->gpr[3], ctx->gpr[4], pso_sym_describe(ctx->lr));
    /* PSO_SKIP_MOVIE_REL=1: PSO3_Rel_LoadAndLink 0x801B0DB4(handle[2], name) is the
     * only loader of executable code outside the DOL - movie.rel (the Sofdec/THP
     * movie player, 0x5321C code bytes) is OSLink'ed into the heap and entered via
     * its prolog, which the static recomp cannot run. Return an empty handle
     * ({0,0}); PSO3_TMovie_Ctor then deletes itself (its own failure path). */
    if (address == 0x801B0DB4u && getenv("PSO_SKIP_MOVIE_REL")) {
        u32 h = ctx->gpr[3];
        /* the caller is PSO3_TMovie_Ctor: r31 = the movie object, its file name at +0x24 (the port names the
         * object in g_movie_ctor_obj). Play it on the host now (host_movie.c: blocking, like
         * PSO3_TMovie_Update), then let the object fail and delete itself as before */
        const u32 mobj = g_movie_ctor_obj ? g_movie_ctor_obj
                         : (ctx->lr >= 0x800A1E44u && ctx->lr < 0x800A1F40u) ? ctx->gpr[31] : 0;
        char rel_name[40];   /* gc_str returns one shared buffer */
        snprintf(rel_name, sizeof rel_name, "%s", gc_str(ctx, ctx->gpr[4]));
        printf("  [rel] skipping %s (executable REL; movies are port-replace)%s%s\n", rel_name,
               mobj ? ", movie " : "", mobj ? gc_str(ctx, mobj + 0x24) : "");
        if (mobj) {
            char mv[40];
            snprintf(mv, sizeof mv, "%s", gc_str(ctx, mobj + 0x24));
            /* the staff-roll movies (ending_*.sfd): played inside the game's own TMovieCard loop, so the credits
             * text objects it updates and renders over the picture run (port/sys/mov.c, host_movie.c). The
             * loader returns a non-empty handle; TMovie_Ctor then goes on to build its player block. */
            if ((mv[0] | 0x20) == 'e' && (mv[1] | 0x20) == 'n' && (mv[2] | 0x20) == 'd' && (mv[3] | 0x20) == 'i' &&
                (mv[4] | 0x20) == 'n' && (mv[5] | 0x20) == 'g' && !g_mv_handle &&
                h >= GC_RAM_BASE && (u64)(h - GC_RAM_BASE) + 8u <= ctx->ram_size &&
                host_movie_coop_open(ctx, mv)) {
                gc_write_u32(ctx, h, 1);
                gc_write_u32(ctx, h + 4, 1);
                g_mv_handle = h;
                ctx->gpr[3] = h;
                ctx->pc = ctx->lr & ~3u;
                return true;
            }
            if (host_movie_play(ctx, mv) < 0) {
                printf("pso_recomp: PSO_GFX: window closed - exiting\n");
                fflush(stdout);
                host_audio_shutdown();
                hostgfx_shutdown();
                exit(0);
            }
        }
        if (h >= GC_RAM_BASE && (u64)(h - GC_RAM_BASE) + 8u <= ctx->ram_size)
            memset(ctx->ram + (h - GC_RAM_BASE), 0, 8);
        ctx->gpr[3] = h;
        ctx->pc = ctx->lr & ~3u;
        return true;
    }
    /* ABAI: PSO3_BattleHud_Update(client) recomputes the client's AI bit (+0x78 bit 0) from byte
     * +7 of the seat's player block; set the byte first for a seat handed to the COM AI, then run
     * the real body (cross-chunk callers only - PSO3_Battle_ClientTick is one) */
    /* PSO_COM_SEATS=<mask> (test aid, tools/card_test): these seats are played by the computer player too, e.g. 15 = all
     * four seats of a free battle whose seats belong to the two controllers */
    static int com_seats = -1;
    if (com_seats < 0) { const char* e = getenv("PSO_COM_SEATS"); com_seats = e ? (int)(strtoul(e, NULL, 0) & 15u) : 0; }
    if (address == 0x801ED300u && (abai_seats | (u32)com_seats)) {
        u32 seat = (gc_read_u32(ctx, ctx->gpr[3] + 0x5C) >> 16) & 3;
        u32 po = gc_read_u32(ctx, 0x804D6C30u + 4 * seat);
        if (((abai_seats | (u32)com_seats) >> seat & 1) && po >= 0x80000000u && po < (GC_RAM_BASE + ctx->ram_size) &&
            !(gc_read_u32(ctx, po + 0x3C) & 0xFF)) {
            gc_write_u32(ctx, po + 0x3C, (gc_read_u32(ctx, po + 0x3C) & ~0xFFu) | 1);
            if (++abai_fixes <= 20 || abai_fixes % 100 == 0)
                printf("  [abai] pad frame %llu: byte +7 of seat %u re-set before PSO3_BattleHud_Update (#%u)\n",
                       frame, seat, abai_fixes);
        }
        return false;
    }
    /* PSO_CARDLOG: the hit path (cross-chunk calls from PSO3_Card_ApplyOneHit 0x8023792C, the
     * body then runs as usual) - see cardlog_frame and tools/cardlog.py:
     *   M <frame> <target card> <raw damage> <attacker instance> <server> <team pools +0x1B68/+0x1B6C>
     *     <0x200 bytes of the target, hex>   PSO3_Combat_ApplyDamageModifiers(ctx, card, &dmg, inst)
     *   E <frame> <0x20 bytes of the packet>  PSO3_Battle_SendEventPacket(server, packet)
     *   T <frame> <team>                      PSO3_Battle_ComputeTeamCounter(server, team) - in
     *     ApplyOneHit only when the target's assists include effect 0x2D (the team pool absorbs) */
    /* PSO_CARDLOG, the assists (session 27): PSO3_AssistList_Rebuild(list, player) runs many times
     * a frame (a first R/A version logged ~4.6 M lines per battle). Each call finishes the PREVIOUS
     * call's list, so the host reads that one (count +0x70, codes +0x50..) and logs it only when
     * it differs from the last list logged for that player (empty lists included):
     *   L <frame> <player> <count> <codes..>    - the assists PSO3_Card_ComputeAttackPower and
     *   PSO3_Card_ApplyOneHit read for that player (cross-chunk calls from both) */
    if (cardlog_on > 0 && address == 0x802695A4u) {
        static u32 prev_list, last[4][9];
        static int prev_player = -1, seeded;
        if (!seeded) { memset(last, 0xFF, sizeof last); seeded = 1; }
        if (prev_player >= 0 && prev_player < 4 && prev_list >= GC_RAM_BASE) {
            u32 cur[9] = { gc_read_u32(ctx, prev_list + 0x70) };
            for (u32 i = 0; i < cur[0] && i < 8; i++) cur[1 + i] = gc_read_u32(ctx, prev_list + 0x50 + 4 * i);
            if (memcmp(cur, last[prev_player], sizeof cur)) {
                fprintf(cardlog_f, "L %llu %d %u", frame, prev_player, cur[0]);
                for (u32 i = 0; i < cur[0] && i < 8; i++) fprintf(cardlog_f, " %u", cur[1 + i]);
                fputc('\n', cardlog_f);
                memcpy(last[prev_player], cur, sizeof cur);
            }
        }
        prev_list = ctx->gpr[3];
        prev_player = (int16_t)ctx->gpr[4];
        return false;
    }
    /* PSO_SHADOW: the readable core predicts the hit the game is about to apply (host_shadow.c) */
    if ((address == 0x8024A940u || address == 0x8023E3C0u) && host_shadow_on())
        host_shadow_call(ctx, address, frame);
    if (cardlog_on > 0 && address == 0x8023E3C0u) {
        fprintf(cardlog_f, "T %llu %d\n", frame, (int)ctx->gpr[4]);
        return false;
    }
    if (cardlog_on > 0 && (address == 0x8024A940u || address == 0x8023E6B0u)) {
        if (address == 0x8024A940u) {
            u32 c = ctx->gpr[4], srv = gc_read_u32(ctx, c + 0x1D0);
            if (c >= GC_RAM_BASE && (u64)(c - GC_RAM_BASE) + CARDLOG_BYTES <= ctx->ram_size) {
                fprintf(cardlog_f, "M %llu %08X %d %04X %08X %d %d ", frame, c, (int)gc_read_u32(ctx, ctx->gpr[5]),
                        ctx->gpr[6] & 0xFFFF, srv, (int)gc_read_u32(ctx, srv + 0x1B68),
                        (int)gc_read_u32(ctx, srv + 0x1B6C));
                for (u32 i = 0; i < CARDLOG_BYTES; i++) fprintf(cardlog_f, "%02X", ctx->ram[c - GC_RAM_BASE + i]);
                fputc('\n', cardlog_f);
            }
        } else if (ctx->gpr[4] >= GC_RAM_BASE && (u64)(ctx->gpr[4] - GC_RAM_BASE) + 0x20u <= ctx->ram_size) {
            if (getenv("PSO_CARDLOG_CALLERS")) {    /* debug aid: who sent it - the return addresses up the stack */
                fprintf(cardlog_f, "K %08X", ctx->lr);
                for (u32 sp = ctx->gpr[1], n = 0; n < 10 && sp >= GC_RAM_BASE && sp - GC_RAM_BASE + 8 <= ctx->ram_size; n++) {
                    sp = gc_read_u32(ctx, sp);
                    if (sp < GC_RAM_BASE || sp - GC_RAM_BASE + 8 > ctx->ram_size) break;
                    fprintf(cardlog_f, " %08X", gc_read_u32(ctx, sp + 4));
                }
                fputc('\n', cardlog_f);
            }
            fprintf(cardlog_f, "E %llu ", frame);
            /* the whole packet: byte 1 is its length in words (0x20 bytes if that is not sane) */
            u32 esize = (u32)ctx->ram[ctx->gpr[4] - GC_RAM_BASE + 1] * 4u;
            if (esize < 8u || (u64)(ctx->gpr[4] - GC_RAM_BASE) + esize > ctx->ram_size) esize = 0x20u;
            for (u32 i = 0; i < esize; i++) fprintf(cardlog_f, "%02X", ctx->ram[ctx->gpr[4] - GC_RAM_BASE + i]);
            fputc('\n', cardlog_f);
        }
        return false;
    }
    /* log scene changes (cross-chunk callers only), then run the real body */
    if (address == 0x8000EA98u && online_request_hook(ctx)) {   /* going online: ask first (see there) */
        ctx->pc = ctx->lr & ~3u;
        return true;
    }
    if (address == 0x8000EA98u || address == 0x8000EAB0u) {
        printf("  [scene] pad frame %llu: %s(%d) from lr=0x%08X (%s)\n", frame,
               address == 0x8000EA98u ? "PSO3_Scene_Request" : "PSO3_Scene_ResetToBoot",
               (int)ctx->gpr[3], ctx->lr, pso_sym_describe(ctx->lr));
        return false;
    }
    switch (address) {
    case ADDR_OSREPORT: {
        /* OSReport is variadic: r3 = format, GPRs r4.. = integer/pointer args.
         * This is a small formatter (enough for boot tracing), not the full MSL. */
        const char* fmt = gc_str(ctx, ctx->gpr[3]);
        int gi = 4;
        for (const char* p = fmt; *p; p++) {
            if (*p == '%' && p[1]) {
                char c = p[1];
                if (c == 's') { fputs(gc_str(ctx, ctx->gpr[gi++]), stdout); p++; continue; }
                if (c == 'd' || c == 'i') { printf("%d", (int)ctx->gpr[gi++]); p++; continue; }
                if (c == 'u') { printf("%u", ctx->gpr[gi++]); p++; continue; }
                if (c == 'x') { printf("%x", ctx->gpr[gi++]); p++; continue; }
                if (c == 'X') { printf("%X", ctx->gpr[gi++]); p++; continue; }
                if (c == 'c') { putchar((int)ctx->gpr[gi++]); p++; continue; }
                if (c == '%') { putchar('%'); p++; continue; }
            }
            putchar(*p);
        }
        fflush(stdout);
        ctx->pc = ctx->lr & ~3u;
        return true;
    }
    case ADDR_OSGETTIME:
        /* Hardware reads do not advance the RTC. Sample elapsed host time here
         * too, so busy polling progresses without adding read-count-dependent
         * drift. Only deterministic headless execution needs synthetic steps. */
        if (hostgfx_live_clock()) ctx->timebase = hostgfx_timebase(ctx->timebase, 0);
        else ctx->timebase += 1000;
        ctx->gpr[3] = (u32)(ctx->timebase >> 32);
        ctx->gpr[4] = (u32)ctx->timebase;
        ctx->pc = ctx->lr & ~3u;
        return true;
    case ADDR_OSGETTICK:
        if (hostgfx_live_clock()) ctx->timebase = hostgfx_timebase(ctx->timebase, 0);
        else ctx->timebase += 1000;
        ctx->gpr[3] = (u32)ctx->timebase;
        ctx->pc = ctx->lr & ~3u;
        return true;
    case ADDR_VIGETRETRACE:
        /* live window: a real 59.94 Hz count (host_gfx.c frame pacing); headless: +1 per call */
        vi_retrace = hostgfx_live_clock() ? hostgfx_vi_count(vi_retrace, 0) : vi_retrace + 1;
        ctx->gpr[3] = vi_retrace;
        ctx->pc = ctx->lr & ~3u;
        return true;

    /* --- VI: the SDK VI driver's VIConfigure() asserts (vi.c:1884) when the
     * requested TV format's PAL/NTSC class differs from the "current" mode at
     * 0x800000CC. On real hardware the IPL seeds that mode; we have none, so the
     * game's first VIConfigure panics. Capture the requested GXRenderModeObj
     * (r3) and accept it - the real VI programming is Aurora's job. --- */
    case ADDR_VICONFIGURE: {
        u32 tv = gc_read_u32(ctx, ctx->gpr[3]);
        printf("  [vi] VIConfigure mode=0x%08X (fmt=%u interlace=%u) current_fmt=%u\n",
               tv, tv >> 2, (tv >> 1) & 1u, gc_read_u32(ctx, 0x800000CCu));
        ctx->pc = ctx->lr & ~3u;
        return true;
    }

    /* --- VI retrace: VIWaitForRetrace() sleeps the calling thread until the VI
     * retrace interrupt fires. We deliver no interrupts, so the thread would
     * block forever in __OSReschedule. Advance the retrace count and return. --- */
    case ADDR_VIWAITRETRACE:
        vi_retrace = hostgfx_live_clock() ? hostgfx_vi_count(vi_retrace, 1) : vi_retrace + 1;
        ctx->pc = ctx->lr & ~3u;
        return true;

    /* --- CRI audio: ADXM_Init spawns the ADX multi-stream server threads. One
     * of them (FUN_80379C0C) is a `while (running) { VIWaitForRetrace();
     * LSC_ExecServer(); }` loop that, with our instantaneous retrace hook, never
     * yields and starves the game's main thread. CRI audio is a port-replace
     * subsystem, so skip the server's thread startup for a headless boot. --- */
    case ADDR_ADXMINIT:
        printf("  [audio] ADXM_Init disabled (CRI audio server threads not started)\n");
        ctx->pc = ctx->lr & ~3u;
        return true;

    /* AIInit() calibrates the audio-interface clock by toggling EXI and timing
     * it with OSGetTime; the EXI data register never changes on our stub, so
     * that loop spins. Audio is a port-replace subsystem - skip it. */
    case ADDR_AIINIT:
        printf("  [audio] AIInit disabled (AI/EXI sample-rate calibration skipped)\n");
        ctx->gpr[3] = 1;                    /* BOOL TRUE */
        ctx->pc = ctx->lr & ~3u;
        return true;

    /* opt-in: skip the game's audio init (ADXT players + the MusyX/CRI cascade)
     * at the subsystem boundary. With it the boot runs through file loading and
     * menu construction (see pso_ep3_boot_symbols.txt); without it the real audio
     * hardware waits stop it. Audio is port-replace, so a real port replaces this. */
    case ADDR_PSO3_AUDIO_INIT:
        if (!audio_stub_enabled())
            return false;                   /* run the real recompiled body */
        printf("  [audio] PSO3_Audio_Init skipped (PSO_AUDIO_STUB=1)\n");
        ctx->pc = ctx->lr & ~3u;
        return true;

    /* opt-in (same flag): PSO3_GameInit calls 0x80131F90, which runs
     * PSO3_SE_SystemInit (opens the SOUND.BIN ADXF partition and reads 0x26 AFS
     * sound banks) and then loops drawing the load screen until the SE object's
     * +0x298 "banks loaded" flag is 1. Without disc reads the init bails early,
     * the flag never sets, and this is the "steady frame loop" earlier sessions
     * saw. Skip it with the rest of audio. */
    case ADDR_SE_INIT_AND_WAIT:
        if (!audio_stub_enabled())
            return false;
        printf("  [audio] SE bank load + wait (0x80131F90) skipped (PSO_AUDIO_STUB=1)\n");
        /* mark the SE object (0x804A92E4) "banks loaded" (+0x298 = 1): the same flag
         * is polled by PSO3_Movie_PlayBlocking (Session_CommonEnter) and others */
        if ((u64)(0x804A92E4u + 0x298u - GC_RAM_BASE) + 4u <= ctx->ram_size) {
            u8* f = ctx->ram + (0x804A92E4u + 0x298u - GC_RAM_BASE);
            f[0] = f[1] = f[2] = 0; f[3] = 1;
        }
        ctx->pc = ctx->lr & ~3u;
        return true;



    /* opt-in: PSO_DVD_READY=1 reports a healthy idle drive. Without a DI model the
     * SDK drive state is an error (not 0/1), so PSO3_Loader_WaitIdleFrames spins in
     * PSO3_Disc_DrawStatusScreen 0x8004C470 (the "disc error" screen, which only
     * returns 1 for drive status 0/1/other-non-error). Real reads are still the
     * job of the aurora_dvd mount; this only lets the scene flow proceed. */
    case ADDR_DVDGETDRIVESTATUS:
        if (!dvd_ready_enabled())
            return false;
        ctx->gpr[3] = 0;                        /* DVD_STATE_END (idle, no error) */
        ctx->pc = ctx->lr & ~3u;
        return true;
    case ADDR_DVDCHECKDISK:
        if (!dvd_ready_enabled())
            return false;
        ctx->gpr[3] = 1;                        /* disc present */
        ctx->pc = ctx->lr & ~3u;
        return true;

    /* ARQPostRequest(req, owner, type, prio, src, dst, len, cb): the ARAM DMA queue.
     * With no ARAM/DSP DMA model the request never completes, so e.g. the ASK-IME
     * dictionary reader ASKDIC_DmaTimeout (0x8039FED8) times out on every chunk.
     * Back ARAM with a 16 MB host buffer, copy immediately, then tail-call the
     * completion callback (r3 = req) so it returns straight to our caller. */
    case ADDR_ARQPOSTREQUEST: {
        u8* aram;
        u32 req = ctx->gpr[3], type = ctx->gpr[5], src = ctx->gpr[7], dst = ctx->gpr[8],
            len = ctx->gpr[9], cb = ctx->gpr[10];
        if (!host_aram) host_aram = (u8*)calloc(ARAM_SIZE, 1);
        aram = host_aram;
        u32 mram = type == 0 ? src : dst, ar = type == 0 ? dst : src;
        if (aram && mram >= GC_RAM_BASE && (u64)(mram - GC_RAM_BASE) + len <= ctx->ram_size &&
            (u64)ar + len <= ARAM_SIZE) {
            u8* m = ctx->ram + (mram - GC_RAM_BASE);
            if (type == 0) memcpy(aram + ar, m, len);
            else memcpy(m, aram + ar, len);
        } else {
            printf("  [aram] ARQPostRequest out of range type=%u src=%08X dst=%08X len=%X\n",
                   type, src, dst, len);
        }
        if (cb) {
            ctx->gpr[3] = req;
            ctx->pc = cb;                       /* callback's blr returns to our caller */
        } else {
            ctx->pc = ctx->lr & ~3u;
        }
        return true;
    }

    /* opt-in: PSO_NO_CARD=1 reports empty memory-card slots. PSO3_MemCard_Probe
     * 0x800FA6B0 loops while CARDProbeEx returns -1 (BUSY), which it does forever
     * without an EXI model; scene 10 (TAdTrialAgreementGC_CheckSystemFile) probes
     * slot A first. Real saves are aurora::card's job. */
    case ADDR_CARDPROBEEX:
        if (!getenv("PSO_NO_CARD"))
            return false;
        ctx->gpr[3] = (u32)-3;                  /* CARD_RESULT_NOCARD */
        ctx->pc = ctx->lr & ~3u;
        return true;
    case ADDR_CARDPROBE:                        /* CARDProbe(chan) -> BOOL */
        if (!getenv("PSO_NO_CARD"))
            return false;
        ctx->gpr[3] = 0;
        ctx->pc = ctx->lr & ~3u;
        return true;

    /* PADRead(PADStatus[4]) - two logical controllers are always inserted.
     * PSO_PAD_SCRIPT drives channel 0 (P2 remains independently live), to see if the game is live
     * at a menu. PADStatus is 12 bytes: +0 button (BE), +2..5 sticks (s8, center 0),
     * +6/+7 triggers, +8/+9 analog, +0x0A err (0 = present, -1 = none). */
    case ADDR_PADREAD:
        online_notice_poll();
        quit_save_poll(ctx);
        lobby_warps_tick(ctx);   /* Card City warp pads in a lobby: their archive on demand (lobby_warps.h) */
        cscene_tick(ctx);   /* extension objects: load / free / music, registers kept */
        mods_scene_poll(gc_read_u32(ctx,0x80496520u));
        if (hostgfx_on < 0) hostgfx_on = hostgfx_enabled();
        if (host_tb_per_pad() && !hostgfx_live_clock())
            ctx->timebase += host_tb_per_pad() * (u64)(40500000.0 / 60.0);
        net_pump(ctx);
        title_github_text(ctx);
        media_test(ctx);
        host_audio_frame(ctx);
        if (host_shadow_on()) host_shadow_frame(ctx);
        {   /* PSO_RAMPATCH=<file>: lines "<hex guest address> <hex bytes>", written into guest
             * memory once, at the first pad frame (a test aid: tools/cardmod.py gives cards of a
             * saved battle other abilities so the port proof reaches more code paths).
             * PSO_RAMPATCH_FRAME=N waits until this process's N-th pad frame instead (tools/gx_ab.py's
             * sensitivity check: change a texture byte just before the frame that draws it) */
            static int rp_done;
            static unsigned long long rp_frames;
            const char* rpf = getenv("PSO_RAMPATCH_FRAME");
            if (!rp_done && rpf && rp_frames++ < strtoull(rpf, NULL, 10)) goto rampatch_wait;
            const char* rp = rp_done ? NULL : getenv("PSO_RAMPATCH");
            rp_done = 1;
            FILE* rf = rp ? fopen(rp, "r") : NULL;
            if (rf) {
                char line[1024];
                int n = 0;
                while (fgets(line, sizeof line, rf)) {
                    char* end;
                    u32 a = (u32)strtoul(line, &end, 16);
                    if (end == line || a < GC_RAM_BASE) continue;
                    while (*end == ' ') end++;
                    for (unsigned b; sscanf(end, "%2x", &b) == 1 && a - GC_RAM_BASE < ctx->ram_size; end += 2, a++, n++)
                        ctx->ram[a - GC_RAM_BASE] = (u8)b;
                }
                fclose(rf);
                printf("pso_recomp: PSO_RAMPATCH: %d byte(s) from %s\n", n, rp);
            }
        }
        rampatch_wait:;
        {   /* PSO_MOVIE_TEST=<file.sfd>: play that movie once, at the 30th pad frame (a test aid) */
            static int mt_done;
            const char* mt = mt_done ? NULL : getenv("PSO_MOVIE_TEST");
            if (mt && mt[0] && frame >= 30) { mt_done = 1; host_movie_play(ctx, mt); }
        }
        if (pad_script_enabled() || hostgfx_on || padrec_replaying()) {
            u32 base = ctx->gpr[3];
            if (base >= GC_RAM_BASE && (u64)(base - GC_RAM_BASE) + 48u <= ctx->ram_size) {
                u8* st = ctx->ram + (base - GC_RAM_BASE);
                u8 live_pads[48];
                int have_live = hostgfx_on &&
                    !(getenv("PSO_LIVE_PAD") && atoi(getenv("PSO_LIVE_PAD")) == 0) &&
                    hostgfx_pads(live_pads);
                for (int ch = 0; ch < 4; ch++) {
                    u8* p = st + ch * 12;
                    memset(p, 0, 10);
                    p[0x0A] = (u8)(ch < 2 ? 0 : 0xFF);
                    if(ch==1 && have_live) memcpy(p,live_pads+12,10);
                    if (ch == 0) {
                        u16 btn = 0;
                        if (pad_script_enabled()) {
                        /* PSO_PAD_SCRIPT=4: no Start; tap Down then A (picks
                         * choice index 1 of a 2-way selector, e.g. "agree") */
                        /* PSO_PAD_SCRIPT=5: like 4, but Down only in the first
                         * cycle (accepts the agreement), then A only, so later
                         * menus keep their default (index 0) choice */
                        /* PSO_PAD_SCRIPT=6: as 5, plus a Start tap each cycle
                         * after PSO_PAD_DOWN_FRAMES (title "press Start") */
                        if (pad_script_mode() == 6 && frame >= 480 && (frame % 240) < 6) {
                            const char* e = getenv("PSO_PAD_DOWN_FRAMES");
                            if ((long long)frame >= (e ? atoll(e) : 0)) btn |= 0x1000;
                        }
                        /* PSO_PAD_UP_FROM=F (mode 6): an Up tap at frame 80 of each cycle
                         * from pad frame F (moves a Yes/No popup from No to Yes) */
                        if (pad_script_mode() == 6 && getenv("PSO_PAD_UP_FROM") &&
                            (long long)frame >= atoll(getenv("PSO_PAD_UP_FROM")) &&
                            (frame % 240) >= 80 && (frame % 240) < 86) btn |= 0x0008;
                        /* PSO_TITLE_DOWNS=N (mode 6): N Down taps (frames 40,60,..)
                         * after the Start, before the A at frame 120 of the cycle */
                        if (pad_script_mode() == 6 && (long long)frame >= (getenv("PSO_TITLE_FROM") ? atoll(getenv("PSO_TITLE_FROM")) : 480)) {
                            const char* e = getenv("PSO_TITLE_DOWNS");
                            unsigned long long f = frame % 240, nd = e ? strtoull(e, NULL, 0) : 0;
                            const char* u = getenv("PSO_TITLE_UNTIL");
                            if ((!u || (long long)frame < atoll(u)) &&
                                f >= 40 && f < 40 + 20 * nd && ((f - 40) % 20) < 6) btn |= 0x0004;
                        }
                        if (pad_script_mode() == 4 || pad_script_mode() == 5 || pad_script_mode() == 6) {
                            unsigned long long f = frame % 240;
                            static long long down_until = -1;
                            if (down_until < 0) {
                                const char* e = getenv("PSO_PAD_DOWN_FRAMES");
                                down_until = e ? atoll(e) : 0;
                            }
                            bool down_ok = pad_script_mode() == 4 || (long long)frame < down_until;
                            if (down_ok && f >= 60 && f < 66) btn |= 0x0004; /* Down */
                            else if (f >= 120 && f < 126) btn |= 0x0100; /* A */
                        }
                        else if ((frame % 240) < 12) btn |= 0x1000;      /* Start */
                        else if ((frame % 240) < 24) btn |= 0x0100; /* A */
                        /* PSO_PAD_SCRIPT=2: also hold D-pad down between presses
                         * (scrolls the scene-10 agreement text to its end) */
                        else if (pad_script_mode() == 2 && (frame % 240) >= 36) btn |= 0x0004;
                        /* PSO_PAD_SCRIPT=3: tap D-pad right / down once per cycle
                         * before the Start/A presses (moves a 2-choice cursor) */
                        else if (pad_script_mode() == 3 && (frame % 240) >= 120 && (frame % 240) < 126) btn |= 0x0002;
                        else if (pad_script_mode() == 3 && (frame % 240) >= 180 && (frame % 240) < 186) btn |= 0x0004;
                        }
                        int fb = padfile_buttons(ctx, frame);
                        if (fb >= 0) btn = (u16)fb;
                        p[0] = (u8)(btn >> 8);
                        p[1] = (u8)btn;
                        /* sticks are s8 in PADStatus: centre is 0 (0x80 would be
                         * -128, a full left/down deflection that auto-repeats
                         * menu cursors). +2/+3 = main stick x/y (y up = +). */
                        p[2] = p[3] = p[4] = p[5] = 0;
                        if (fb >= 0) { p[2] = (u8)(s8)padfile_sx; p[3] = (u8)(s8)padfile_sy; p[4] = (u8)(s8)padfile_csx; p[5] = (u8)(s8)padfile_csy; }
                        /* L / R (0x40 / 0x20) also press the analog trigger, as on a real pad (the game reads it) */
                        if (fb >= 0 && (fb & 0x40)) p[6] = 0xC8;
                        if (fb >= 0 && (fb & 0x20)) p[7] = 0xC8;
                        /* pad-file C stick (+4/+5 substick x/y): button bits above 16,
                         * 0x10000 up, 0x20000 down, 0x40000 left, 0x80000 right (the deck
                         * editor adds/removes cards with C up/down - session 27) */
                        if (fb > 0xFFFF) {
                            p[4] = (u8)(s8)((fb & 0x80000) ? 110 : (fb & 0x40000) ? -110 : 0);
                            p[5] = (u8)(s8)((fb & 0x10000) ? 110 : (fb & 0x20000) ? -110 : 0);
                        }
                        /* live input from the PSO_GFX window (rendering phase step 2): the
                         * first controller/keyboard drives channel 0 when no pad script runs; with
                         * a script, any live button or stick deflection takes over for that
                         * frame (to step in). PSO_LIVE_PAD=0 ignores the window's input. */
                        if (hostgfx_on && !(getenv("PSO_LIVE_PAD") && atoi(getenv("PSO_LIVE_PAD")) == 0)) {
                            const u8* lp = live_pads;
                            int have = have_live;
                            bool active = have && (lp[0] || lp[1] || lp[6] > 40 || lp[7] > 40 ||
                                                   abs((s8)lp[2]) > 20 || abs((s8)lp[3]) > 20 ||
                                                   abs((s8)lp[4]) > 20 || abs((s8)lp[5]) > 20);
                            if (!pad_script_enabled() || active) {
                                memset(p, 0, 10);
                                if (have) memcpy(p, lp, 10);
                            }
                        }
                    }
                }
                {   /* PSO_PAD_FILE_PORTS=<mask> (test aid, tools/card_test hand-made setups): 1 = port 0 (default),
                     * 2 = port 1 only, 3 = both get channel 0's input - two local players in one battle */
                    static int ports = -1;
                    if (ports < 0) { const char* e = getenv("PSO_PAD_FILE_PORTS"); ports = e ? (int)(strtoul(e, NULL, 0) & 3u) : 1; }
                    if (ports & 2) memcpy(st + 12, st, 10);
                    if (!(ports & 1)) { memset(st, 0, 10); }
                }
                padrec_frame(st);   /* PSO_PAD_RECORD / PSO_PAD_REPLAY */
                noclip_frame(ctx, st);   /* debug Misc tab: fly (after the recording sees the real input) */
                d5_test_frame(ctx);      /* PSO_D5_TEST: the 0xD5 message box with a given text */
                sky_test_frame(ctx);     /* PSO_SKY_RELOAD_TEST: load the scene's sky model again */
                if (padrec_replaying()) cardlog_frame(ctx, frame);   /* PSO_CARDLOG also covers tape replays */
            }
            hostgfx_input_sampled();
            frame++;
            {   /* PSO_EXIT_FRAME=N: end the run at pad frame N with the usual end report (port call counts) -
                 * tools/netrec_replay.py --frames, for A/B replays of a recorded session */
                static long long exit_at = -1, run_frames;   /* counted from this run's start (a resumed state
                                                                keeps its own frame count) */
                if (exit_at < 0) { const char* e = getenv("PSO_EXIT_FRAME"); exit_at = e ? atoll(e) : 0; }
                if (exit_at > 0 && ++run_frames >= exit_at) {
                    printf("pso_recomp: PSO_EXIT_FRAME: stopping at pad frame %llu\n", frame);
                    { extern void recomp_fn_count_dump(void); recomp_fn_count_dump(); }
                    recomp_host_stats();
                    fflush(stdout);
                    hostgfx_shutdown();
                    exit(0);
                }
            }
            gxdump_frame(ctx);
            quest_download_ep3_update(ctx);
            easy_wins_update(ctx);
            fast_com_frame_log(ctx);   /* PSO_FAST_COM_LOG */
            if (!freeze_on()) fz_sc = 0;   /* the lock (also its Card_SetHP hook) ends with the cheat */
            if ((!pad_script_enabled() || easy_wins_test2 == 1) && freeze_on())   /* the test aid runs the live lock under a pad file too */
                freeze_live(ctx);
            if (getenv("PSO_FRAMESTAT") && frame % 300 == 0) {
                static unsigned long long l_vi, l_xfb, l_tb;
                unsigned long long x = hostgfx_xfb_copies();
                printf("  [framestat] pad frame %llu: per 300 PADReads: %llu VI retraces, %llu display copies, %.1f guest frames of timebase\n",
                       frame, vi_retrace - l_vi, x - l_xfb, (double)(ctx->timebase - l_tb) / (40500000.0 / 60.0));
                l_vi = vi_retrace; l_xfb = x; l_tb = ctx->timebase;
            }
            if (!hostgfx_frame(ctx->ram, (unsigned)ctx->ram_size)) {
                printf("pso_recomp: PSO_GFX: window closed - exiting\n");
                fflush(stdout);
                host_audio_shutdown();
                hostgfx_shutdown();
                exit(0);
            }
            hostgfx_tape_frame();               /* PSO_PAD_RECORD / _REPLAY: this frame's cull factor */
            ctx->gpr[3] = 0;                    /* return: rumble support mask, not connection status */
            ctx->pc = ctx->lr & ~3u;
            return true;
        }
        return false;                           /* run the real SI-backed body */

    /* GXDrawDone() waits (OSSleepThread) for the CP draw-done interrupt, which
     * our discarded FIFO never raises, so the whole game blocks. GX is
     * port-replace: treat the GPU as immediately done. */
    /* PSO_MTXINV_ZEROFILL=1 (tools/gx_ab.py sets it): MTXInverse's output is zeroed
     * before the original runs. A regular inverse overwrites all 12 values; a SINGULAR one returns
     * 0 and writes nothing, and the game then goes on with whatever the buffer held - stack
     * leftovers, which ported functions change (dd5 frames 19355-19391, dd10 frames 243-1091). With
     * this both runs of an A/B proof see zeros there. It changes only that undefined case. */
    case ADDR_MTXINVERSE: {
        static int on = -1;
        if (on < 0) on = getenv("PSO_MTXINV_ZEROFILL") && atoi(getenv("PSO_MTXINV_ZEROFILL")) != 0;
        if (on && ctx->gpr[4] >= 0x80000000u && ctx->gpr[4] < (GC_RAM_BASE + ctx->ram_size))
            for (u32 i = 0; i < 12; i++) gc_write_u32(ctx, ctx->gpr[4] + 4 * i, 0);
        return false;                           /* the original body runs */
    }

    case ADDR_GXDRAWDONE:
        ctx->pc = ctx->lr & ~3u;
        return true;

    /* --- GX: GXGetYScaleFactor() divides by the EFB:VI height ratio and loops
     * until it brackets the target. If the render-mode object's heights are 0
     * (the pointer at r13-0x31EC is not populated yet) the division is by zero
     * and the loop never ends - only then return an unscaled 1.0. Otherwise the
     * original (the gx.c port) runs, as on the console: about 1.196 for this
     * game's 480 -> 574 PAL copy (user decision). PSO_GX_YSCALE_STUB=1
     * restores the old always-1.0 stub for comparison. --- */
    case ADDR_GXGETYSCALE: {
        static unsigned gx_logged = 0;
        static int stub = -1;
        if (stub < 0) stub = getenv("PSO_GX_YSCALE_STUB") && atoi(getenv("PSO_GX_YSCALE_STUB")) != 0;
        const u32 efbh = ctx->gpr[3] & 0xffffu, xfbh = ctx->gpr[4] & 0xffffu;
        if (gx_logged < 8) {
            printf("  [gx] GXGetYScaleFactor(efbHeight=%u, xfbHeight=%u)%s\n", efbh, xfbh,
                   stub || !efbh || !xfbh ? " -> stub 1.0" : "");
            gx_logged++;
        }
        if (!stub && efbh && xfbh) return false;   /* the original body runs */
        ctx->fpr[1] = 1.0;
        ctx->pc = ctx->lr & ~3u;
        return true;
    }

    /* --- the boot's "Please set the date and time correctly ... return to the Calendar Screen?"
     * prompt (TAdTimeSetGC state 16; this is its per-frame poll, 0x801A7048): YES ends the game
     * and resets the console into the GameCube's calendar (IPL), which a PC does not have. The
     * port answers NO on the prompt's first frame, exactly as the game's own NO does: state 12
     * (user decision; the game clock is the PC's clock instead - main.c). The prompt
     * window is up for that one frame. PSO_CALENDAR_PROMPT=1 keeps the original prompt. --- */
    case 0x801A7048u: { /* TAdTimeSetGC state 16 update (the calendar prompt's YES / NO) */
        static int keep = -1;
        if (keep < 0) keep = getenv("PSO_CALENDAR_PROMPT") && atoi(getenv("PSO_CALENDAR_PROMPT")) != 0;
        if (keep) return false;                 /* the original prompt */
        static int logged = 0;
        if (!logged++) printf("pso_recomp: the calendar prompt is answered NO (PSO_CALENDAR_PROMPT=1 shows it)\n");
        const u32 args[2] = { ctx->gpr[3], 0xC };
        host_guest_call(ctx, 0x801A67A4u, 2, args);   /* TAdTimeSetGC_SetState(this, 12) - the NO branch */
        ctx->pc = ctx->lr & ~3u;
        return true;
    }

    /* --- OSResetSystem(reset, code, force_menu): the game asks for a console reset. The host
     * cannot reset (its __OSStopAudioSystem waits for a DSP mailbox that never clears - a silent
     * endless loop, seen in live play after the calendar screen). Report who asked
     * (the caller chain and the game's reset flags), then end the run cleanly. --- */
    /* --- widescreen culling: see widescreen_cull_* above recomp_host_call --- */
    case 0x8005C1E8u: case 0x800B869Cu: case 0x800C5C8Cu: case 0x800C5EA0u:   /* the on-screen tests */
        return widescreen_cull_test(ctx, address);
    case 0x800202D0u:   /* TCameraCtrl_Render (calls ApplyLookAt): debug free camera, then the original */
        freecam_place(ctx);
        freecam_dispatched = 1;
        return false;
    case 0x802304F8u:   /* CardMode_SetNext: debug next-battle stage override, then the original */
        debug_stage_hook(ctx);
        stage_dispatched = 1;
        return false;
    case 0x800203F4u:   /* TCameraCtrl_Update: debug Story tab requests, then the original */
        if (fpv_camera_update(ctx)) return true;   /* first-person view: the update, then its camera */
        story_service(ctx);
        fpv_service(ctx);
        if (freecam_on) { freecam_apply(ctx); ctx->pc = ctx->lr & ~3u; return true; }   /* debug free camera */
        story_dispatched = 1;
        return false;
    case 0x80024250u:   /* TFollowCamera_UpdateEyePosition: C-stick camera turn, then the original */
        cstick_camera(ctx);
        dof_publish_camera(ctx);
        cstick_camera_dispatched = 1;
        return false;
    case 0x8011D3C0u: case 0x8011CA10u: case 0x8011CCCCu:   /* room / section culling */
        return widescreen_room_cull(ctx, address);
    case 0x80317034u:   /* stage scenery draw callback: no near-camera hiding (see near_model_draw) */
        return near_model_draw(ctx, address);
    case 0x803873A0u:   /* PSO3_Nj_ProjectToScreen */
        return widescreen_cull_project(ctx);
    case 0x80032174u: /* full-screen captured-frame zoom / motion blur */
        hostgfx_temporal_screen_draw();
        return false;
    case 0x8024F3C0u: /* TAeLayer_DrawFrame: stable UI layer provenance */
    case 0x8024ED4Cu: /* TAeLayer_DrawTransformed */
        hostgfx_ui_layer(ctx->ram,ctx->ram_size,ctx->gpr[1],ctx->lr,ctx->gpr[3],address==0x8024F3C0u?0x80:0x90);
        return false;
    case 0x80250864u: /* AeAnim_BuildElementXform: stable node index before sprite emission */
        hostgfx_ui_node(ctx->ram,ctx->ram_size,ctx->gpr[3],ctx->gpr[4]);
        return false;
    case 0x80251894u: /* AeSprite_DrawQuad: bind the following draw to its live layer */
        hostgfx_ui_sprite(ctx->ram,ctx->ram_size,ctx->gpr[1],ctx->gpr[3]);
        return false;
    case 0x803348F4u: /* GXBegin */
    case 0x80338378u: /* GXCallDisplayList: normally handled before the chain (gx_entry_hook); kept for the full path */
        gx_entry_hook(ctx, address);
        return false;
    case 0x8031CF4Cu: /* OSGetSoundMode: set the SRAM sound flag once (ini choice or stereo), then run the real body */
        host_sound_init_sram(ctx);
        return false;
    case 0x8031C244u: { /* OSResetSystem */
        printf("pso_recomp: OSResetSystem(reset=%u, code=0x%08X, menu=%u) requested by the game - "
               "the host cannot reset the console; ending the run\n",
               ctx->gpr[3], ctx->gpr[4], ctx->gpr[5]);
        printf("  caller chain: 0x%08X %s\n", ctx->lr, pso_sym_describe(ctx->lr));
        u32 sp = ctx->gpr[1];
        for (int i = 0; i < 12 && sp >= 0x80000000u && sp < (GC_RAM_BASE + ctx->ram_size); i++) {
            const u32 back = gc_read_u32(ctx, sp);
            if (back < 0x80000000u || back >= (GC_RAM_BASE + ctx->ram_size) || back <= sp) break;
            const u32 ret = gc_read_u32(ctx, back + 4);
            printf("                0x%08X %s\n", ret, pso_sym_describe(ret));
            sp = back;
        }
        printf("  reset flags: r13-0x5C0C = 0x%08X, r13-0x5ECC = 0x%08X, r13-0x5460 = 0x%08X\n",
               gc_read_u32(ctx, 0x8057C314u), gc_read_u32(ctx, 0x8057C054u), gc_read_u32(ctx, 0x8057CAC0u));
        fflush(stdout);
        host_audio_shutdown();
        hostgfx_shutdown();
        exit(5);
    }

    /* --- audio / DSP: stub the ARAM-DMA handshakes the host cannot emulate ---
     * __OSInitAudioSystem waits on the DSP CSR and ARAM DMA registers in a way
     * that needs a real DSP; for a headless boot we skip it. */
    case 0x80318D80u: /* __OSInitAudioSystem */
        ctx->pc = ctx->lr & ~3u;
        return true;
    case 0x80329D84u: /* DSPInit -> BOOL */
        ctx->gpr[3] = 1;
        ctx->pc = ctx->lr & ~3u;
        return true;
    case 0x80329E48u: /* DSPAddTask - MusyX's task callback never runs without a
                       * real DSP microcode, so its init waits (FUN_8036BBAC). */
        ctx->pc = ctx->lr & ~3u;
        return true;

    default:
        return false;
    }
}

void recomp_host_stats(void) {
    host_audio_shutdown();                  /* end of the run: stop the mixer, finish a WAV capture */
    host_shadow_report();
    port_report();
    gx_writers_report();
    printf("pso_recomp: MMIO writes=%llu reads=%llu (first %u/%u logged)\n",
           mmio_writes_total, mmio_reads_total, mmio_writes_logged, mmio_reads_logged);
    printf("pso_recomp: MMIO by region (reads/writes):");
    for (int i = 0; i < R_N; i++) {
        if (region_reads[i] || region_writes[i])
            printf(" %s=%llu/%llu", region_names[i], region_reads[i], region_writes[i]);
    }
    printf("\n");
    printf("pso_recomp: locked-cache scratchpad (0xE0000000) accesses outside the inline path: %llu\n", lc_accesses);
    for (int i = 0; i < 256; i++)
        if (other_by_top[i])
            printf("pso_recomp: unmapped 0x%02Xxxxxxx: %llu accesses (first ea=0x%08X from %s)\n",
                   i, other_by_top[i], other_first_ea[i], pso_sym_describe(other_first_pc[i]));
}

/* ---------------------------------------------------------------- save states --
 * Host part of a snapshot (main.c writes the header, CPU state and RAM first).
 * Layout: tag "HOST", then vi_retrace, frame, dsp_aram_done, the locked cache,
 * an ARAM-present flag + 16 MB, the scene-entry frames, and the CRI ADXF slots
 * ({open, on_disc, base, size, pos_sct, stat}; a slot on a host file opened via
 * PSO_HOST_FILES cannot be re-opened and is reported). */
typedef struct { u32 open, on_disc, base, size, pos_sct, stat; } SnapAdxf;

int host_snapshot_requested(const char** tag) {
#ifndef PSO_SAVESTATES
    snapshot_request = 0;                       /* save states are compiled out (F5 and SNAP events do nothing) */
    if (tag) *tag = "";
    return 0;
#endif
    int r = snapshot_request;
    snapshot_request = 0;
    /* F5 in the PSO_GFX window: quick save <PSO_SNAPSHOT>.q<n> (n counts up per run) */
    if (!r && hostgfx_quicksave_requested()) {
        static unsigned quick;
        snprintf(snapshot_tag, sizeof snapshot_tag, "q%u", ++quick);
        printf("pso_recomp: F5: quick save .%s (pad frame %llu)\n", snapshot_tag, frame);
        hostgfx_quicksave_done();
        r = 1;
    }
    if (tag) *tag = snapshot_tag;
    return r;
}

bool host_snapshot_write(FILE* f) {
    u64 v[3] = { vi_retrace, frame, (u64)dsp_aram_done };
    u32 has_aram = host_aram != NULL;
    long long enter[64];
    SnapAdxf ax[ADXF_MAX];
    for (int i = 0; i < 64; i++) enter[i] = padfile_enter[i];
    for (int i = 0; i < ADXF_MAX; i++) {
        ax[i].open = host_adxf[i].f != NULL;
        ax[i].on_disc = host_adxf[i].f != NULL && host_adxf[i].f == host_disc;
        ax[i].base = host_adxf[i].base; ax[i].size = host_adxf[i].size;
        ax[i].pos_sct = host_adxf[i].pos_sct; ax[i].stat = host_adxf[i].stat;
        if (ax[i].open && !ax[i].on_disc)
            fprintf(stderr, "pso_recomp: snapshot: ADXF slot %d is a host file (not restorable)\n", i);
    }
    return fwrite("HOST", 1, 4, f) == 4 &&
           fwrite(v, sizeof v, 1, f) == 1 &&
           fwrite(locked_cache, LC_SIZE, 1, f) == 1 &&
           fwrite(&has_aram, 4, 1, f) == 1 &&
           (!has_aram || fwrite(host_aram, ARAM_SIZE, 1, f) == 1) &&
           fwrite(enter, sizeof enter, 1, f) == 1 &&
           fwrite(ax, sizeof ax, 1, f) == 1 &&
           hostgfx_state_write(f);             /* GPU state (host_gfx.c "GFX1" block) */
}

static unsigned host_palette_read(const char* name, void* out, unsigned capacity) {
    u32 off, len;
    /* Use the current mod overlay and regional file adapter, just like loading
     * the palette in game; never substitute colors from another save state. */
    if (!host_fst_find(name,&off,&len) || len > capacity || !host_disc_read(off,out,len)) return 0;
    return len;
}

bool host_snapshot_read(FILE* f, CPUState* ctx) {
    char tag[4];
    u64 v[3];
    u32 has_aram;
    long long enter[64];
    SnapAdxf ax[ADXF_MAX];
    (void)ctx;
    if (fread(tag, 1, 4, f) != 4 || memcmp(tag, "HOST", 4) != 0) return false;
    if (fread(v, sizeof v, 1, f) != 1 || fread(locked_cache, LC_SIZE, 1, f) != 1 ||
        fread(&has_aram, 4, 1, f) != 1) return false;
    if (has_aram) {
        if (!host_aram) host_aram = (u8*)calloc(ARAM_SIZE, 1);
        if (!host_aram || fread(host_aram, ARAM_SIZE, 1, f) != 1) return false;
    }
    if (fread(enter, sizeof enter, 1, f) != 1 || fread(ax, sizeof ax, 1, f) != 1) return false;
    vi_retrace = (unsigned)v[0];
    frame = v[1];
    dsp_aram_done = (int)v[2];
    resume_active = 1;
    resume_frame = (long long)frame;
    for (int i = 0; i < 64; i++) resume_entered[i] = enter[i] >= 0;
    padfile_n = -1;                         /* the (new) pad file loads on the next PADRead */
    host_files_dir();                       /* opens PSO_HOST_DISC */
    for (int i = 0; i < ADXF_MAX; i++) {
        memset(&host_adxf[i], 0, sizeof host_adxf[i]);
        if (!ax[i].open) continue;
        if (!ax[i].on_disc || !host_disc) {
            fprintf(stderr, "pso_recomp: resume: ADXF slot %d cannot be re-opened\n", i);
            continue;
        }
        host_adxf[i].f = host_disc;
        host_adxf[i].base = ax[i].base; host_adxf[i].size = ax[i].size;
        host_adxf[i].pos_sct = ax[i].pos_sct; host_adxf[i].stat = ax[i].stat;
    }
    hostgfx_state_read(f);                  /* optional GPU state block (newer states only) */
    const unsigned palettes = pso_ui_palette_recover(ctx,host_palette_read,hostgfx_restore_empty_palette);
    if (palettes) printf("pso_recomp: resume: repaired %u UI palettes affected by legacy PC TLUT addresses\n",palettes);
    return true;
}

#include "clip.h"
#include "clip_io.h"
unsigned long long host_pad_frame(void) { return frame; }
int host_clip_state(FILE* f,int reading,CPUState* ctx) {
    (void)ctx;
    if (!clip_section(f,reading,"HCL1",sizeof(cstick_base))) return 0;
    /* Virtual mod offsets and bytes must refer to the same assets on restore. */
    u32 count=mod_count;CLIP_IO(count);
    if(reading && count!=mod_count && getenv("PSO_CLIP_IGNORE_MODS")) {
        /* test aid: the recording's mod files are not loaded in this run (a server's modpacks, granted before the
         * recording began). Its records are skipped; whatever those files changed is not there in the replay. */
        printf("pso_recomp: [recording] PSO_CLIP_IGNORE_MODS: %u mod file(s) of the recording are not loaded (now %u)\n",count,mod_count);fflush(stdout);
        for(u32 i=0;i<count;i++) { char rel[200];u32 off,len;u64 hash;CLIP_IO(rel);CLIP_IO(off);CLIP_IO(len);CLIP_IO(hash); }
        count=0;
    }
    if(count!=mod_count && !(reading && getenv("PSO_CLIP_IGNORE_MODS"))) {
        printf("pso_recomp: [recording] host state: %u overlay file(s) recorded, %u now\n",count,mod_count);
        return 0;
    }
    for(u32 i=0;i<count;i++) {
        char rel[200]={0};snprintf(rel,sizeof rel,"%s",mod_files[i].rel);
        u32 off=mod_files[i].voff,len=mod_files[i].len;
        u64 hash=14695981039346656037ull;
        u8 chunk[8192];
        for(u32 pos=0;pos<len;) {
            u32 n=len-pos;if(n>sizeof chunk) n=sizeof chunk;
            if(!host_disc_read((u64)off+pos,chunk,n)) return 0;
            for(u32 k=0;k<n;k++) hash=(hash^chunk[k])*1099511628211ull;
            pos+=n;
        }
        u64 expected=hash;CLIP_IO(rel);CLIP_IO(off);CLIP_IO(len);CLIP_IO(hash);
        if(!memchr(rel,0,sizeof rel) || strcmp(rel,mod_files[i].rel) || off!=mod_files[i].voff ||
           len!=mod_files[i].len || hash!=expected) {
            printf("pso_recomp: [recording] host state: overlay file %u differs: recorded '%.60s' %08X+%u hash %016llX, "
                   "now '%s' %08X+%u hash %016llX\n",i,memchr(rel,0,sizeof rel)?rel:"?",off,len,(unsigned long long)hash,
                   mod_files[i].rel,mod_files[i].voff,mod_files[i].len,(unsigned long long)expected);
            return 0;
        }
    }
    CLIP_IO(easy_wins_session); CLIP_IO(easy_wins_live);
    CLIP_IO(abai_seats); CLIP_IO(fz_sc); CLIP_IO(fz_hp);
    CLIP_IO(cstick_cam); CLIP_IO(cstick_zoom); CLIP_IO(cstick_base); CLIP_IO(cstick_wrote);
    CLIP_IO(story_unlocked); CLIP_IO(story_unlocked_n); CLIP_IO(story_calls);
    if (reading) { prep_scan_frame=0; vt_scan_frame=0; }
    return 1;
}
