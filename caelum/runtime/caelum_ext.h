/* Caelum extension channel: the game-side adapter (pso_ep3_teaserv_lua_ideas_plan.md section 6.1; wire format in
 * shared/caelum_ext.h, the same file as Teaserv's src/CaelumExt.h). Included once by host.c.
 *
 * A Teaserv Lua extension can place objects and music in a Caelum-only lobby. This file moves the messages:
 * - out: right after the modpack handshake's "ready" (F2 flag 2, mods_answer) the client sends HELLO (flag 0x20) with
 *        the things it can show. A server without the channel ignores it; a server with it answers WELCOME (0x21) and
 *        from then on sends this client the SNAPSHOT (0x22) of every room it enters and of every change. Sent from
 *        PSO3_TProtocol_Update 0x800F8F10 through the protocol's own send (vtable +0x28), like voice_host.h, with
 *        every register restored.
 * - in:  PSO3_TProtocol_DispatchServerCmd 0x800F8070: F2 flags 0x20-0x2F are taken here and never reach the game or
 *        the modpack code (whose rule for an unknown F2 flag is to end the session). A snapshot that does not parse
 *        is dropped and the previous room state stays.
 * - PSO3_TProtocol_Dtor 0x800F8FB0: leaving the server empties the room.
 * The state kept here (cext_room) is what the scene layer draws and what the music code plays; cext_generation
 * changes whenever it does. Server times are Unix milliseconds on the server's clock: cext_server_now_ms() converts
 * with the offset measured when a snapshot arrives (network delay is not corrected; it is far below what an
 * animation or song start needs).
 * Nothing is sent while Record is on or a recording is replayed (the same rule as voice chat).
 *
 * Capabilities: HELLO lists models and music (caelum_scene.h shows them). PSO_CEXT_CAPS (bits of CEXT_CAP_*)
 * overrides the list for tests; 0 keeps the channel silent. */
#ifndef PSO_CAELUM_EXT_H
#define PSO_CAELUM_EXT_H

#include <time.h>
#include "../shared/caelum_ext.h"

#ifndef CEXT_CLIENT_CAPS
#define CEXT_CLIENT_CAPS (CEXT_CAP_MODEL | CEXT_CAP_MUSIC | CEXT_CAP_ATTACH)   /* caelum_scene.h: models, music, attached */
#endif

static CextSnapshot cext_state;          /* the current room; count 0 and no music when empty */
static CextSnapshot cext_incoming;       /* parse target (too large for the stack of a hook) */
static unsigned cext_generation;         /* +1 on every change of cext_state */
static long long cext_clock_offset_ms;   /* server clock - local clock */
static int cext_hello_pending;           /* the handshake finished: send HELLO at the next update */
static unsigned cext_server_caps;        /* from WELCOME; 0 until then */
static char cext_reports[8][CEXT_MAX_ID + 24];
static unsigned cext_report_count;

static long long cext_local_ms(void) {
    struct timespec ts;
    if (timespec_get(&ts, TIME_UTC) != TIME_UTC) return (long long)time(NULL) * 1000;
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static unsigned cext_client_caps(void) {
    const char* e = getenv("PSO_CEXT_CAPS");
    return e && *e ? (unsigned)strtoul(e, NULL, 0) & (CEXT_CAP_MODEL | CEXT_CAP_MUSIC) : CEXT_CLIENT_CAPS;
}

/* The room's extension objects and music, as last sent by the server. Never NULL. */
__attribute__((unused)) static const CextSnapshot* cext_room(void) { return &cext_state; }
/* The server's clock now, in Unix milliseconds (compare with CextObject.start_ms). */
__attribute__((unused)) static long long cext_server_now_ms(void) { return cext_local_ms() + cext_clock_offset_ms; }
__attribute__((unused)) static int cext_active(void) { return cext_server_caps != 0; }

static void cext_clear(const char* why) {
    if (cext_state.count || cext_state.has_music || cext_state.room[0]) {
        memset(&cext_state, 0, sizeof cext_state);
        cext_generation++;
        printf("  [ext] room emptied (%s)\n", why);
        fflush(stdout);
    }
}

/* mods_answer sent "ready": the server now accepts Caelum commands from this client. */
static void cext_mods_ready(void) { cext_hello_pending = 1; }

/* Queue a report for the server's log: an object's files loaded (ok 1) or could not be loaded (ok 0). */
__attribute__((unused)) static void cext_report_asset(const char* id, int ok) {
    if (!cext_active() || cext_report_count >= 8 || !cext_state.room[0]) return;
    snprintf(cext_reports[cext_report_count++], sizeof cext_reports[0], "asset %s ok=%d", id, ok ? 1 : 0);
}

static void cext_server_message(unsigned flag, const char* body, unsigned size) {
    if (flag == CEXT_FLAG_WELCOME) {
        cext_server_caps = cext_parse_caps(body, size) & cext_client_caps();
        printf("  [ext] server extension channel: %s%s%s\n", cext_server_caps ? "on" : "nothing in common",
               (cext_server_caps & CEXT_CAP_MODEL) ? ", models" : "", (cext_server_caps & CEXT_CAP_MUSIC) ? ", music" : "");
    } else if (flag == CEXT_FLAG_SNAPSHOT) {
        if (!cext_parse_snapshot(body, size, &cext_incoming)) {
            printf("  [ext] snapshot refused (%u bytes): not a valid version 1 room\n", size);
        } else {
            cext_clock_offset_ms = cext_incoming.now_ms - cext_local_ms();
            cext_state = cext_incoming;
            cext_generation++;
            printf("  [ext] room %s: %u object%s%s%s\n", cext_state.room, cext_state.count, cext_state.count == 1 ? "" : "s",
                   cext_state.has_music ? ", music " : "", cext_state.has_music ? cext_state.music : "");
            for (unsigned i = 0; i < cext_state.count; i++) {
                const CextObject* o = &cext_state.objects[i];
                printf("  [ext]   %s model %s%s%s at %.2f %.2f %.2f%s\n", o->id, o->model, o->motion[0] ? " motion " : "",
                       o->motion, o->x, o->y, o->z, o->show ? "" : " (load only)");
            }
        }
    }
    /* 0x23 and the other flags of the range belong to later versions: taken and ignored */
    fflush(stdout);
}

static void cext_send(CPUState* ctx, u32 self, unsigned flag, const char* text) {
    if (self < GC_RAM_BASE || (u64)self + 0x40 > GC_RAM_BASE + ctx->ram_size) return;
    const u32 vtable = g_u32(ctx, self + 0x18);
    if (vtable < GC_RAM_BASE || (u64)vtable + 0x2C > GC_RAM_BASE + ctx->ram_size) return;
    const unsigned n = (unsigned)strlen(text);
    const unsigned size = (4 + n + 3) & ~3u;
    if (n > CEXT_MAX_CLIENT_BODY) return;
    const u32 sp = port_frame_enter(ctx, CEXT_MAX_CLIENT_BODY + 0x20), out = sp + 8;
    g_w8(ctx, out, 0xF2);
    g_w8(ctx, out + 1, (u8)flag);
    g_w8(ctx, out + 2, size & 0xFF);
    g_w8(ctx, out + 3, size >> 8);
    for (unsigned i = 0; i < size - 4; ++i) g_w8(ctx, out + 4 + i, i < n ? (u8)text[i] : 0);
    guest_call(ctx, g_u32(ctx, vtable + 0x28), self, out, size);
    port_frame_leave(ctx, CEXT_MAX_CLIENT_BODY + 0x20);
}

/* true: handled (the call returns to its caller); false: the original function runs. */
static bool cext_protocol_call(CPUState* ctx, u32 address) {
    if (address == 0x800F8070u) {
        const u32 pkt = ctx->gpr[4];
        if (pkt < GC_RAM_BASE || (u64)pkt + 4 > GC_RAM_BASE + ctx->ram_size || g_u8(ctx, pkt) != 0xF2) return false;
        const unsigned flag = g_u8(ctx, pkt + 1);
        if (flag < CEXT_FLAG_FIRST || flag > CEXT_FLAG_LAST) return false;
        const unsigned len = g_u8(ctx, pkt + 2) | (g_u8(ctx, pkt + 3) << 8);
        if (len >= 4 && len <= 4 + CEXT_MAX_SNAPSHOT && (u64)pkt + len <= GC_RAM_BASE + ctx->ram_size)
            cext_server_message(flag, (const char*)(ctx->ram + pkt + 4 - GC_RAM_BASE), len - 4);
        ctx->gpr[3] = 0;
        ctx->pc = ctx->lr & ~3u;
        return true;
    }
    if (address == 0x800F8FB0u) {   /* the protocol object goes away: offline */
        cext_clear("left the server");
        cext_hello_pending = 0;
        cext_server_caps = 0;
        cext_report_count = 0;
        return false;
    }
    if (address == 0x800F8F10u && (cext_hello_pending || cext_report_count)) {   /* once per frame while connected */
        if (voice_paused()) {   /* recordings keep their exact traffic */
            cext_hello_pending = 0;
            cext_report_count = 0;
            return false;
        }
        u32 gpr[32];
        f64 fpr[32], ps1[32];
        const u32 lr = ctx->lr, ctr = ctx->ctr, cr = ctx->cr, xer = ctx->xer, fpscr = ctx->fpscr;
        const u32 self = ctx->gpr[3];
        memcpy(gpr, ctx->gpr, sizeof gpr);
        memcpy(fpr, ctx->fpr, sizeof fpr);
        memcpy(ps1, ctx->ps1, sizeof ps1);
        if (cext_hello_pending) {
            char text[128], names[64] = "";
            const unsigned caps = cext_client_caps();
            static const char* const cap_names[3] = { "scene.model", "audio.music", "scene.attach" };
            for (unsigned b = 0; b < 3; b++)
                if (caps & (1u << b)) snprintf(names + strlen(names), sizeof names - strlen(names), "%s%s", names[0] ? "," : "", cap_names[b]);
            snprintf(text, sizeof text, "v=1\ncaps=%s\nobjects=%d\n", names, CEXT_MAX_OBJECTS);
            cext_hello_pending = 0;
            cext_send(ctx, self, CEXT_FLAG_HELLO, text);
            printf("  [ext] told the server what this client can show (%s)\n", caps ? "models and/or music" : "nothing yet");
            fflush(stdout);
        }
        for (unsigned i = 0; i < cext_report_count; i++) {
            char text[CEXT_MAX_ID + 80];
            snprintf(text, sizeof text, "v=1\nroom=%s\n%s\n", cext_state.room, cext_reports[i]);
            cext_send(ctx, self, CEXT_FLAG_EVENT, text);
        }
        cext_report_count = 0;
        memcpy(ctx->gpr, gpr, sizeof gpr);
        memcpy(ctx->fpr, fpr, sizeof fpr);
        memcpy(ctx->ps1, ps1, sizeof ps1);
        ctx->lr = lr;
        ctx->ctr = ctr;
        ctx->cr = cr;
        ctx->xer = xer;
        ctx->fpscr = fpscr;
        return false;
    }
    return false;
}

#endif
