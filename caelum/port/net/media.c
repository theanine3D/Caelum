/* media.c - net: lobby media downloads (server command B9: lobby banners, models, animations), with the
 * GameCube's size limits raised for the PC (pso_ep3_lobby_media.md).
 *
 * The chain: TProtocol_DispatchServerCmd -> B9 handler 0x800F09D4 (copies the packet, swaps the header) ->
 * Net_Cmd_RelayPacket 0x800920D0 (nkcmd1.c) -> CardTexAram_LoadSlotTex 0x80309650 (stores the PRS data in an
 * ARAM slot) -> DlAsset_LoadSlot 0x80309A6C (decompresses it and builds the texture set / model / motion).
 * Two limits of the original are lifted here; everything inside the original limits takes the original path:
 *   - the B9 handler copied a fixed 0x3810 bytes (16-byte header + 0x3800 data) onto its stack: data beyond 14 KB
 *     was cut off. Bigger media (up to what one packet holds, about 31 KB) are copied whole into a heap buffer.
 *   - DlAsset_LoadSlot decompressed into the shared 0x37000-byte temp buffer and dropped anything that did not
 *     fit (220 KB). Bigger media are decompressed into a heap buffer of their real size (up to MEDIA_MAX_OUT). */
#include "../port.h"
#include "../../runtime/pso_mod_api.h"

#include <stdio.h>
#include <stdlib.h>


static const u32 K_ByteSwapB9Header      = PSO3_ByteSwap16And32At2Alt4; /* PSO3_ByteSwap16And32At2Alt4 (the B9 header) */
static const u32 K_SysAlloc2             = PSO3_SysAlloc2_8002C6BC;
static const u32 K_SysFreeIfNotNull      = PSO3_SysFreeIfNotNull_8002C674;
static const u32 K_memmove               = SDK_memmove;
static const u32 K_ReleaseMedia          = PSO3_Nj_ReleaseTexture_Thunk3; /* PSO3_Nj_ReleaseTexture_Thunk3 (type 4: delete all) */
static const u32 K_CardTexAram_Find      = PSO3_CardTexAram_Find_ThunkA; /* (kind, slot, &size, 0) */
static const u32 K_CardTexAram_Read      = PSO3_File_ReadBlockToAram_ThunkA; /* PSO3_File_ReadBlockToAram_ThunkA (kind, slot, dst, len, &locations) */
static const u32 K_OperatorNew           = PSO3_OperatorNew_800A5494;
static const u32 K_OperatorDelete        = PSO3_OperatorDelete_800A546C;
static const u32 K_TmpBuf_Alloc          = PSO3_TmpBuf_Alloc; /* (key) -> the shared temp buffer or 0 */
static const u32 K_TmpBuf_ReleaseByKey   = PSO3_TmpBuf_ReleaseByKey;
static const u32 K_PRS_DecompressBounded = PSO3_PRS_DecompressBounded; /* (src, dst, max) -> output size */
static const u32 K_Gvr_UploadToGX        = PSO3_Gvr_UploadToGX_8038C7E0; /* (data, texlist slot) -> 1 ok */
static const u32 K_NjChunk_CreateModel   = PSO3_NjChunk_CreateAlt; /* PSO3_NjChunk_CreateAlt (data, size) -> model copy */
static const u32 K_NjChunk_CreateMotion  = PSO3_NjChunk_Create; /* PSO3_NjChunk_Create (data, size) -> motion copy */
static const u32 K_TmpBufKey             = G_TMP_BUF_KEY; /* "SinBoadLoad" (12 bytes, copied onto the stack) */
static const u32 K_MediaTables           = G_MEDIA_TABLES; /* +0x60 texture lists (8 bytes a slot), +0xA0 models,
                                                           +0xC0 motions, +0xE0/+0x100/+0x120 location -> slot bytes */
enum {
    SD_TEX_LOADED = -0x3ABC, SD_MODEL_LOADED = -0x3AB8, SD_MOTION_LOADED = -0x3AB4,   /* slot bit masks */
    SD_TEX_PLACES = -0x3AAC, SD_MODEL_PLACES = -0x3AA8, SD_MOTION_PLACES = -0x3AA4,   /* location bit masks */
    B9_COPY = 0x3810,                     /* the original handler's copy: 16-byte header + 0x3800 bytes of data */
    B9_FRAME = 0x3820,
    TMPBUF_SIZE = 0x37000,                /* the original bound of the decompressed data */
    LOAD_FRAME = 0x40
};
enum {
    /* B9 packet (little endian) and the B9 handler's frame */
    PKT_LENGTH = 2,                       /* u16 packet length */
    PKT_DATA_SIZE = 0xC,                  /* u16 size of the data after the header */
    PKT_HEADER_SIZE = 0x10,               /* header bytes before the data */
    TPROTO_MEDIA_CALLBACK = 0xDCFC,       /* TProtocol: media callback (Net_Cmd_RelayPacket) */
    PKT_LOGIN_MARKER_A = 0x1A,            /* login packet: unused byte, E3 = client takes large B9 media */
    PKT_LOGIN_MARKER_B = 0x1B,            /* login packet: unused byte, 01 (02 with a mod manifest) */
    B9_STK_COPY = 8,                      /* stack: the copied packet */
    /* DlAsset_LoadSlot frame */
    STK_PLACES = 8,                       /* location mask read back with the ARAM data */
    STK_DATA_SIZE = 0xC,                  /* size of the PRS data in ARAM */
    STK_TMPBUF_KEY = 0x10,                /* the 12-byte "SinBoadLoad" key copy */
    /* G_MEDIA_TABLES offsets */
    MT_TEXLISTS = 0x60, MT_MODELS = 0xA0, MT_MOTIONS = 0xC0,
    MT_TEX_PLACE_SLOT = 0xE0, MT_MODEL_PLACE_SLOT = 0x100, MT_MOTION_PLACE_SLOT = 0x120
};
#define MEDIA_MAX_OUT (16u << 20)         /* PC bound of one decompressed media file (the guest heap holds it) */

/* =====================================================================================
 * 0x800F09D4  B9 handler (Ghidra: PSO3_ByteSwap16And32At2Alt4_Thunk, 28 instructions)
 * r3 = TProtocol, r4 = the packet: {u8 cmd, u8 flag, u16 length, u32 type, u32 location flags, u16 data size,
 * u16 unused, data} (little endian). The packet is copied (the header is byte-swapped in the copy) and the copy
 * is handed to the media callback at TProtocol +0xDCFC (Net_Cmd_RelayPacket), which also answers with B9.
 * Original: always 0x3810 bytes onto its stack. PC: a packet whose header + data is bigger goes whole into a heap
 * buffer instead, so the callback sees all of the data.
 * ===================================================================================== */
void port_NetRcv_B9_LobbyMedia(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 data_size = g_u8(ctx, pkt + PKT_DATA_SIZE) | (g_u8(ctx, pkt + PKT_DATA_SIZE + 1) << 8);
    const u32 pkt_len = g_u8(ctx, pkt + PKT_LENGTH) | (g_u8(ctx, pkt + PKT_LENGTH + 1) << 8);
    const u32 cb = g_u32(ctx, self + TPROTO_MEDIA_CALLBACK);
    if (PKT_HEADER_SIZE + data_size <= B9_COPY) {   /* the original path */
        const u32 sp = port_frame_enter(ctx, B9_FRAME);
        for (u32 i = 0; i < B9_COPY; i += 4) g_w32(ctx, sp + B9_STK_COPY + i, g_u32(ctx, pkt + i));
        guest_call(ctx, K_ByteSwapB9Header, sp + B9_STK_COPY);
        if (cb) guest_call(ctx, cb, sp + B9_STK_COPY);
        port_frame_leave(ctx, B9_FRAME);
        return;
    }
    u32 len = PKT_HEADER_SIZE + data_size;
    if (pkt_len >= PKT_HEADER_SIZE && len > pkt_len) len = pkt_len;   /* never read past the packet */
    const u32 buf = guest_call(ctx, K_SysAlloc2, (len + 0x1F) & ~0x1Fu);
    if (!buf) {
        printf("pso_recomp: lobby media: no heap for a %u-byte B9 packet\n", len);
        return;
    }
    guest_call(ctx, K_memmove, buf, pkt, len);
    if (len < PKT_HEADER_SIZE + data_size) {        /* a short packet: tell the callback only what arrived */
        const u32 have = len - PKT_HEADER_SIZE;
        g_w8(ctx, buf + PKT_DATA_SIZE, have & 0xFF);
        g_w8(ctx, buf + PKT_DATA_SIZE + 1, have >> 8);
    }
    guest_call(ctx, K_ByteSwapB9Header, buf);
    if (cb) guest_call(ctx, cb, buf);
    guest_call(ctx, K_SysFreeIfNotNull, buf);
}

/* the size a PRS stream in guest memory decompresses to, or -1 (malformed, or bigger than max) */
static s32 prs_out_size(CPUState* ctx, u32 src, u32 src_len, u32 max)
{
    u32 i = 0, out = 0, bits = 0, nb = 0;
#define BYTE() (i < src_len ? g_u8(ctx, src + i++) : (ok = 0, 0u))
#define BIT() (nb == 0 ? (bits = BYTE(), nb = 8) : 0, b = bits & 1u, bits >>= 1, nb--, b)
    int ok = 1;
    u32 b;
    for (;;) {
        if (!ok || out > max) return -1;
        if (BIT()) { BYTE(); out++; continue; }
        u32 len;
        s32 off;
        if (BIT()) {
            const u32 lo = BYTE(), hi = BYTE();
            const u32 w = lo | (hi << 8);
            if (!ok) return -1;
            if (w == 0) break;
            off = (s32)(w >> 3) - 0x2000;
            len = w & 7u;
            len = len ? len + 2 : BYTE() + 1;
        } else {
            const u32 l1 = BIT(), l2 = BIT();
            len = ((l1 << 1) | l2) + 2;
            off = (s32)BYTE() - 0x100;
        }
        if (!ok || (u32)-off > out) return -1;
        out += len;
    }
#undef BIT
#undef BYTE
    return out <= max ? (s32)out : -1;
}

/* the original's success branches: hand the decompressed data to its builder and record the slot */
static void media_build(CPUState* ctx, u32 type, u32 slot, u32 data, u32 size, u32 places)
{
    u32 obj = 0, places_sd, loaded_sd, map;
    if (type == 1) {
        const u32 ok = guest_call(ctx, K_Gvr_UploadToGX, data, K_MediaTables + MT_TEXLISTS + slot * 8);
        if (getenv("PSO_MEDIA_LOG")) printf("pso_recomp: lobby media:   texture upload -> %u\n", ok);
        if (ok != 1) return;
        places_sd = SD_TEX_PLACES; loaded_sd = SD_TEX_LOADED; map = K_MediaTables + MT_TEX_PLACE_SLOT;
    } else if (type == 2) {
        if ((obj = guest_call(ctx, K_NjChunk_CreateModel, data, size)) == 0) return;
        places_sd = SD_MODEL_PLACES; loaded_sd = SD_MODEL_LOADED; map = K_MediaTables + MT_MODEL_PLACE_SLOT;
    } else {
        if ((obj = guest_call(ctx, K_NjChunk_CreateMotion, data, size)) == 0) return;
        places_sd = SD_MOTION_PLACES; loaded_sd = SD_MOTION_LOADED; map = K_MediaTables + MT_MOTION_PLACE_SLOT;
    }
    g_w32(ctx, SMALL_DATA(places_sd), g_u32(ctx, SMALL_DATA(places_sd)) | places);
    for (u32 bit = 0; bit < 32; bit++)
        if (places & (1u << bit)) g_w8(ctx, map + bit, slot);   /* this location shows this slot */
    if (type == 2) g_w32(ctx, K_MediaTables + MT_MODELS + slot * 4, obj);
    if (type == 3) g_w32(ctx, K_MediaTables + MT_MOTIONS + slot * 4, obj);
    g_w32(ctx, SMALL_DATA(loaded_sd), g_u32(ctx, SMALL_DATA(loaded_sd)) | (1u << slot));
}

/* =====================================================================================
 * 0x80309A6C  PSO3_DlAsset_LoadSlot  (196 instructions)
 * r3 = type (1 texture set, 2 model, 3 motion, 4 delete all), r4 = slot 0..7. A slot already loaded is left as
 * it is. The slot's PRS data is read back from ARAM (CardTexAram kind type + 2) with its location mask, then
 * decompressed and built (media_build). Original: into the shared temp buffer ("SinBoadLoad"), bound 0x37000.
 * PC: when the data decompresses to 0x37000 bytes or more, into a heap buffer of its real size instead.
 * ===================================================================================== */
void port_DlAsset_LoadSlot(CPUState* ctx)
{
    const s32 type = (s32)ctx->gpr[3], slot = (s32)ctx->gpr[4];
    if (type < 1 || type > 4 || slot < 0 || slot > 7) return;
    if (type == 4) { guest_call(ctx, K_ReleaseMedia, 1); return; }   /* delete all */
    const s32 loaded_sd = type == 1 ? SD_TEX_LOADED : type == 2 ? SD_MODEL_LOADED : SD_MOTION_LOADED;
    if (g_u32(ctx, SMALL_DATA(loaded_sd)) & (1u << slot)) return;

    const u32 sp = port_frame_enter(ctx, LOAD_FRAME);
    const u32 kind = (u32)(s32)(s16)(type + 2);
    static int log = -1;   /* PSO_MEDIA_LOG=1: one line per load */
    if (log < 0) log = getenv("PSO_MEDIA_LOG") != NULL;
    /* is the slot's PRS data in ARAM? (its size comes back in the frame) */
    const u32 found = guest_call(ctx, K_CardTexAram_Find, kind, (u32)slot & 0xFFFFu, sp + STK_DATA_SIZE, 0);
    if (log) printf("pso_recomp: lobby media: load type %d slot %d: in ARAM %s, %u bytes\n", type, slot,
                    found ? "yes" : "no", found ? g_u32(ctx, sp + STK_DATA_SIZE) : 0u);
    if (found != 0) {
        const u32 csize = g_u32(ctx, sp + STK_DATA_SIZE);
        const u32 src = guest_call(ctx, K_OperatorNew, csize + 0x20);
        if (src) {
            for (u32 k = 0; k < 12; k += 4) g_w32(ctx, sp + STK_TMPBUF_KEY + k, g_u32(ctx, K_TmpBufKey + k));
            /* take the shared temp buffer under the key "SinBoadLoad" */
            const u32 tmp = guest_call(ctx, K_TmpBuf_Alloc, sp + STK_TMPBUF_KEY);
            if (tmp) {
                if (guest_call(ctx, K_CardTexAram_Read, kind, (u32)slot & 0xFFFFu, src, csize + 0x20, sp + STK_PLACES) != 0) {
                    const u32 places = g_u32(ctx, sp + STK_PLACES);
                    const s32 big = prs_out_size(ctx, src, csize + 0x20, MEDIA_MAX_OUT);
                    if (log) printf("pso_recomp: lobby media:   decompresses to %d bytes, places %08X\n", big, places);
                    if (big < (s32)TMPBUF_SIZE) {   /* the original path (also for data the PC check cannot read) */
                        const s32 n = (s32)guest_call(ctx, K_PRS_DecompressBounded, src, tmp, (u32)TMPBUF_SIZE);
                        if (n < (s32)TMPBUF_SIZE) media_build(ctx, (u32)type, (u32)slot, tmp, (u32)n, places);
                    } else {                         /* PC: too big for the temp buffer - a buffer of its size */
                        const u32 out = guest_call(ctx, K_OperatorNew, (u32)big + 0x20);
                        if (out) {
                            const s32 n = (s32)guest_call(ctx, K_PRS_DecompressBounded, src, out, (u32)big + 1);
                            if (log) printf("pso_recomp: lobby media:   heap buffer %08X: decompressed %d of %d\n", out, n,
                                            big);
                            if (n == big) media_build(ctx, (u32)type, (u32)slot, out, (u32)n, places);
                            guest_call(ctx, K_OperatorDelete, out);
                        } else {
                            printf("pso_recomp: lobby media: no heap for %d decompressed bytes (type %d slot %d)\n",
                                   big, type, slot);
                        }
                    }
                }
                guest_call(ctx, K_TmpBuf_ReleaseByKey, sp + STK_TMPBUF_KEY);
            }
            guest_call(ctx, K_OperatorDelete, src);
        }
    }
    port_frame_leave(ctx, LOAD_FRAME);
}

/* Client capability marker (profile E3/01, see NEWSERV_LOBBY_MEDIA_HANDOFF.md and Teaserv's
 * EP3-CLIENT-CAPABILITY-HANDOFF.md): the two unused login bytes at packet +0x1A/+0x1B tell the server this
 * client takes B9 media up to 0x7C00 packet bytes / 16 MB decompressed (the heap paths above). Original
 * servers ignore them. Written after the byte swap so they go out exactly as E3 01. PSO_MEDIA_MARKER=0 sends
 * 00 00 instead. */
void media_login_marker(CPUState* ctx, u32 pkt)
{
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("PSO_MEDIA_MARKER");
        on = !(e && e[0] == '0');
        if (getenv("PSO_MEDIA_LOG")) printf("pso_recomp: lobby media: login marker %s\n", on ? "E3 01" : "off");
    }
    g_w8(ctx, pkt + PKT_LOGIN_MARKER_A, on ? 0xE3 : 0x00);
    g_w8(ctx, pkt + PKT_LOGIN_MARKER_B, on ? (g_pso_mod_api.manifest ? 0x02 : 0x01) : 0x00);
}
