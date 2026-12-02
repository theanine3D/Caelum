/* Caelum voice chat: the game-side adapter (pso_ep3_caelum_voice_chat.md). Included once by host.c.
 *
 * The voice engine lives in the window DLL (caelum/gfx/voice). This file only moves its small server messages:
 * - in:  the server's F2 commands with flags 0x10 (config), 0x12 (room roster) and 0x13 (relayed signal) reach
 *        PSO3_TProtocol_DispatchServerCmd 0x800F8070; they are handed to the DLL and never seen by the game
 *        (Teaserv sends them only to Caelum clients, src/CaelumVoice.hh).
 * - out: once per frame, PSO3_TProtocol_Update 0x800F8F10 (the protocol object in r3) sends what the DLL queued, through
 *        the protocol's own send (vtable +0x28, the path the modpack handshake uses), then the original runs. Every
 *        register the guest calls touch is restored first (hook rule: a hook that calls the guest and then lets the
 *        original run must leave the registers as they were).
 * - positions: the local player and the camera's right direction (lobby / city distance fading), and every slot's
 *        player position: TObjPlayer table 0x804A2D78 (12 slots, PSO3_TObjPlayer_GetBySlot 0x800D7910), local slot
 *        r13-0x5BB8, position at object +0x38 (PSO3_TObjFieldBase_GetPosPtr 0x8001DB54), view matrix 0x80496650
 *        (PSO3_Camera_GetViewMatrixForLocalPlayer 0x8001E898, single screen).
 *        Names: object +0x85C (PSO3_TObjPlayer_GetDisplayName 0x80052EA0), shown in the Voice Chat panel.
 * - PSO3_TProtocol_Dtor 0x800F8FB0: leaving the server ends every voice connection.
 * Voice is paused while Record is on or a recording is replayed: its packets would change the recorded traffic. */
#ifndef PSO_VOICE_HOST_H
#define PSO_VOICE_HOST_H

int hostgfx_voice_available(void);
void hostgfx_voice_server(unsigned flag, const void* data, unsigned size);
unsigned hostgfx_voice_take(unsigned* flag, void* out, unsigned cap);
void hostgfx_voice_online(int online);
void hostgfx_voice_positions(const float* listener6, const unsigned* ids, const float* xyz, const char* names24,
                             unsigned count, int valid);
int hostgfx_tape_replaying(void);
int host_clip_recording(void);

static int voice_paused(void) { return hostgfx_tape_replaying() || host_clip_recording(); }

static float voice_f32(CPUState* ctx, u32 a) {
    u32 w = g_u32(ctx, a);
    float f;
    memcpy(&f, &w, 4);
    return f;
}

static void voice_positions(CPUState* ctx) {
    const u32 table = 0x804A2D78u;
    const u32 local_slot = g_u32(ctx, 0x80581F20u - 0x5BB8u)   /* r13 small data */;
    float listener[6] = {0, 0, 0, 1, 0, 0};
    unsigned ids[12];
    float xyz[36];
    char names[12 * 24];
    unsigned n = 0;
    int valid = 0;
    if (local_slot < 12) {
        const u32 me = g_u32(ctx, table + 4 * local_slot);
        if (me >= GC_RAM_BASE && (u64)me + 0x44 <= GC_RAM_BASE + ctx->ram_size) {
            for (int i = 0; i < 3; i++) listener[i] = voice_f32(ctx, me + 0x38 + 4 * i);
            /* the view matrix's first row is the camera's right direction in the world */
            for (int i = 0; i < 3; i++) listener[3 + i] = voice_f32(ctx, 0x80496650u + 4 * i);
            valid = 1;
        }
    }
    for (u32 slot = 0; slot < 12 && valid; slot++) {
        const u32 obj = g_u32(ctx, table + 4 * slot);
        if (obj < GC_RAM_BASE || (u64)obj + 0x44 > GC_RAM_BASE + ctx->ram_size) continue;
        ids[n] = slot;
        for (int i = 0; i < 3; i++) xyz[3 * n + i] = voice_f32(ctx, obj + 0x38 + 4 * i);
        /* the character name (PSO3_TObjPlayer_GetDisplayName 0x80052EA0: object +0x85C) for the Voice Chat panel */
        for (int i = 0; i < 23; i++) names[24 * n + i] = (char)g_u8(ctx, obj + 0x85C + i);
        names[24 * n + 23] = 0;
        n++;
    }
    hostgfx_voice_positions(listener, ids, xyz, names, n, valid);
}

/* Sends every queued voice message through the protocol object `self`. */
static void voice_flush(CPUState* ctx, u32 self) {
    if (self < GC_RAM_BASE || (u64)self + 0x40 > GC_RAM_BASE + ctx->ram_size) return;
    const u32 vtable = g_u32(ctx, self + 0x18);
    if (vtable < GC_RAM_BASE || (u64)vtable + 0x2C > GC_RAM_BASE + ctx->ram_size) return;
    const u32 send = g_u32(ctx, vtable + 0x28);
    unsigned char payload[2104];
    unsigned flag = 0, n, sent = 0;
    while (sent < 32 && (n = hostgfx_voice_take(&flag, payload, sizeof payload)) != 0) {
        const unsigned size = (4 + n + 3) & ~3u;
        if (size > 0x900) continue;
        const u32 sp = port_frame_enter(ctx, 0x900 + 0x10), out = sp + 8;
        g_w8(ctx, out, 0xF2);
        g_w8(ctx, out + 1, (u8)flag);
        g_w8(ctx, out + 2, size & 0xFF);
        g_w8(ctx, out + 3, size >> 8);
        for (unsigned i = 0; i < size - 4; ++i) g_w8(ctx, out + 4 + i, i < n ? payload[i] : 0);
        guest_call(ctx, send, self, out, size);
        port_frame_leave(ctx, 0x900 + 0x10);
        sent++;
    }
}

/* true: handled (the call returns to its caller); false: the original function runs. */
static bool voice_protocol_call(CPUState* ctx, u32 address) {
    if (address == 0x800F8070u) {   /* a server command: voice F2 flags go to the DLL */
        const u32 pkt = ctx->gpr[4];
        if (pkt < GC_RAM_BASE || (u64)pkt + 4 > GC_RAM_BASE + ctx->ram_size || g_u8(ctx, pkt) != 0xF2) return false;
        const unsigned flag = g_u8(ctx, pkt + 1);
        if (flag < 0x10 || flag > 0x13) return false;
        const unsigned len = g_u8(ctx, pkt + 2) | (g_u8(ctx, pkt + 3) << 8);
        if (len >= 4 && len <= 0x1000 && (u64)pkt + len <= GC_RAM_BASE + ctx->ram_size && !voice_paused())
            hostgfx_voice_server(flag, ctx->ram + pkt + 4 - GC_RAM_BASE, len - 4);
        ctx->gpr[3] = 0;
        ctx->pc = ctx->lr & ~3u;
        return true;
    }
    if (address == 0x800F8FB0u) {   /* the protocol object goes away: offline */
        hostgfx_voice_online(0);
        return false;
    }
    if (address == 0x800F8F10u && hostgfx_voice_available()) {   /* once per frame while connected */
        if (voice_paused()) {
            hostgfx_voice_online(0);
            return false;
        }
        u32 gpr[32];
        f64 fpr[32], ps1[32];
        const u32 lr = ctx->lr, ctr = ctx->ctr, cr = ctx->cr, xer = ctx->xer, fpscr = ctx->fpscr;
        memcpy(gpr, ctx->gpr, sizeof gpr);
        memcpy(fpr, ctx->fpr, sizeof fpr);
        memcpy(ps1, ctx->ps1, sizeof ps1);
        voice_flush(ctx, ctx->gpr[3]);
        memcpy(ctx->gpr, gpr, sizeof gpr);
        memcpy(ctx->fpr, fpr, sizeof fpr);
        memcpy(ctx->ps1, ps1, sizeof ps1);
        ctx->lr = lr;
        ctx->ctr = ctr;
        ctx->cr = cr;
        ctx->xer = xer;
        ctx->fpscr = fpscr;
        voice_positions(ctx);
        return false;
    }
    return false;
}

#endif
