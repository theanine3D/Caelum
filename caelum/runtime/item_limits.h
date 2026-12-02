/* item_limits.h - larger item models for mods (included by host.c after card_art.h and figure_skin.h).
 *
 * The item loader (PAL code, pso_ep3_caelum_item_limits.md) gives every equipped item model:
 *   - the 0x6000-byte model cache (PSO3_TItemLoad_AllocModelCache 8006B10C, r13-0x5AB4): the packed ItemModel.afs /
 *     ItemTexture.afs member is read there whole, in 0x800-byte sectors (PSO3_Bits32_SetAndTest2 8006AF3C ->
 *     PSO3_ADXF_ReadNw_Thunk 8006B254, no size check);
 *   - the shared 0x37000-byte temporary buffer (8001C20C, r13-0x5DE4) it is PRS-decoded into
 *     (PSO3_TNjModelLoader_LoadModelChunks 8006A978, PSO3_TGvrTextureLoader_UploadTexture 8006ABD4, no size check);
 *   - one 0x2C00-byte slot of the 0x21000-byte item buffer (PSO3_TItemLoad_AllocTexCaches 8006A88C, r13-0x5AA4; 12
 *     slots), slot address buffer + slot * 0x2C00 (PSO3_TCardTexLoadTask_Update 8006A430, the only user of the
 *     stride), where NjChunk_LoadAndRelocate 800FC31C copies each chunk 32-byte aligned (no size check).
 * Item system init/term run per scene (SysInit_ItemSystem_Init 8005E85C / _Term from the scene tables), so the
 * buffers live only while a scene with items runs.
 *
 * Always-on host hooks (they work with readable ports off too):
 *   - Big mode: when a mod pack replaces ItemModel.afs or ItemTexture.afs, or caelum_card_skin.txt gives item skins,
 *     and the system heap (OS heap r13-0x3174, OSCheckHeap) keeps ITEM_HEAP_MARGIN free afterwards, the cache and
 *     the slots are allocated larger (tiers below). The item buffer then starts with a 0x20-byte header (magic,
 *     slot stride, cache bytes, check word) and the slots follow it. The header lives in guest memory, so a save
 *     state carries its own layout; a buffer without the header is the stock layout. Without item mods, or when the
 *     heap is short, nothing changes: the original code (or its port) runs.
 *   - Guards in every mode: a member larger than the cache, a decoded file larger than the temporary buffer, or a
 *     model whose chunks need more than its slot is refused (the loader closes as finished with no data: the item
 *     is not drawn, or keeps the placeholder texture), with one log line. Stock files never trip them.
 */
#ifndef ITEM_LIMITS_H
#define ITEM_LIMITS_H

#include "../core/pso_prs.h"

#define ITEM_SD(off) (0x80581F20u - (off))
#define ITEM_STOCK_SLOT 0x2C00u
#define ITEM_STOCK_BUFFER 0x21000u
#define ITEM_STOCK_CACHE 0x6000u
#define ITEM_TMP_BYTES 0x37000u                 /* 8001C20C: lis r3, 3; addi r3, r3, 0x7000 */
#define ITEM_HEADER 0x20u
#define ITEM_MAGIC0 0x4341454Cu                 /* "CAEL" */
#define ITEM_MAGIC1 0x49424947u                 /* "IBIG" */
#define ITEM_HEAP_MARGIN 0x140000u              /* system heap left for the scene's own loads (card art keeps 1 MB) */
#define ITEM_SYS_HEAP 0x8057EDACu               /* r13-0x3174: the OS heap handle OperatorNew allocates from */

typedef struct { u32 slot, cache; } ItemTier;
static const ItemTier item_tiers[] = {
    { 0x10000u, 0x38000u },                     /* 64 KB per item, cache holds any member the temp buffer decodes */
    { 0x8000u, 0x20000u },
};
static u32 item_pending_slot, item_pending_cache;   /* AllocModelCache's choice for the AllocTexCaches call after it */

static int item_mods_active(void) {
    static int known = -1;
    if (known >= 0) return known;
    u32 off = 0, len = 0;
    figure_skin_rule(0);                        /* reads caelum_card_skin.txt once (item_skin_count) */
    known = item_skin_count > 0 || modpack_find("ItemModel.afs", &off, &len) || modpack_find("ItemTexture.afs", &off, &len);
    return known;
}

/* The current layout from guest memory: slot stride, first slot address, cache bytes. */
static void item_layout(CPUState* ctx, u32* stride, u32* base, u32* cache) {
    const u32 buf = gc_read_u32(ctx, ITEM_SD(0x5AA4));
    *stride = ITEM_STOCK_SLOT; *base = buf; *cache = ITEM_STOCK_CACHE;
    if (buf < 0x80000000u || (u64)(buf - GC_RAM_BASE) + ITEM_HEADER > ctx->ram_size) return;
    const u32 m0 = gc_read_u32(ctx, buf), m1 = gc_read_u32(ctx, buf + 4), s = gc_read_u32(ctx, buf + 8),
              c = gc_read_u32(ctx, buf + 12), check = gc_read_u32(ctx, buf + 16);
    if (m0 != ITEM_MAGIC0 || m1 != ITEM_MAGIC1 || check != (m0 ^ m1 ^ s ^ c ^ 0x5A5A5A5Au)) return;
    if (s < ITEM_STOCK_SLOT || s > ITEM_TMP_BYTES || (s & 0x1F) || c < ITEM_STOCK_CACHE || c > 0x40000u) return;
    *stride = s; *base = buf + ITEM_HEADER; *cache = c;
}

static void item_refuse(const char* what, u32 member, u32 need, u32 have) {
    static u32 last_member = 0xFFFFFFFFu, last_need;
    if (member == last_member && need == last_need) return;
    last_member = member; last_need = need;
    printf("  [mods] item model: member %u refused: %s needs %u bytes, the game has %u (pso_ep3_caelum_item_limits.md)\n",
           member, what, need, have);
    fflush(stdout);
}

/* Decoded size of the packed member in the cache (bounded by the temporary buffer), or -1 when it does not fit. */
static int item_decoded_size(CPUState* ctx, u32 cache_bytes, u8** out) {
    static u8* scratch;
    if (!scratch) scratch = (u8*)malloc(ITEM_TMP_BYTES);
    const u32 cache = gc_read_u32(ctx, ITEM_SD(0x5AB4));
    if (!scratch || cache < 0x80000000u || (u64)(cache - GC_RAM_BASE) + cache_bytes > ctx->ram_size) return -1;
    if (out) *out = scratch;
    return pso_prs_decompress(ctx->ram + (cache - GC_RAM_BASE), cache_bytes, scratch, ITEM_TMP_BYTES, NULL);
}

/* Bytes the model's chunks take in its slot, as LoadModelChunks places them (NjChunk_LoadAndRelocate 800FC31C:
 * tag, little-endian size, payload, then a POF0 chunk that is consumed with it, or 4 bytes when there is none;
 * each chunk 32-byte aligned in the slot). -1 for an unknown tag or a chunk past the end. */
static s64 item_slot_bytes(const u8* d, u32 n) {
    static const char* const tags[] = { "NJCA","GJTL","NJTL","GMDM","NMDM","GLIM","GSSM","NSSM","GJBM","NJBM","GCAM",
                                        "NCAM","GJCM","NJCM","NJIN","NJLI" };
    s64 total = 0;
    u32 p = 0;
    while (p < n) {
        if (p + 8u > n) return -1;
        int known = 0;
        for (size_t k = 0; k < sizeof tags / sizeof *tags; k++) known |= !memcmp(d + p, tags[k], 4);
        if (!known) return -1;
        const u32 size = (u32)d[p + 4] | ((u32)d[p + 5] << 8) | ((u32)d[p + 6] << 16) | ((u32)d[p + 7] << 24);
        if (size > n || p + 8u + size > n) return -1;
        total += (size + 0x20u) & ~0x1Fu;
        p += 8u + size;
        if (p + 8u <= n && !memcmp(d + p, "POF0", 4)) {
            const u32 pof = (u32)d[p + 4] | ((u32)d[p + 5] << 8) | ((u32)d[p + 6] << 16) | ((u32)d[p + 7] << 24);
            if (pof > n || p + 8u + pof > n) return -1;
            p += 8u + pof;
        } else p += 4u;
    }
    return total;
}

static void item_fail_loader(CPUState* ctx, u32 loader) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, loader + 0x24, 0);
    guest_call(ctx, 0x8006ADFCu, loader);       /* PSO3_TAdxFileHandle_CloseAndClearBits: done, lock released, state 0 */
    port_frame_leave(ctx, 0x10);
}

static bool item_limits_call(CPUState* ctx, u32 address) {
    if (asset_memory_available(ctx)) return false; /* dynamic asset_loaders.h replaces the old fixed tiers */
    switch (address) {
    case 0x8006B10Cu: {   /* PSO3_TItemLoad_AllocModelCache: pick the layout for this scene */
        item_pending_slot = item_pending_cache = 0;
        if (!item_mods_active()) return false;
        const s32 free_sys = card_art_free_heap(ctx, ITEM_SYS_HEAP);
        const ItemTier* tier = NULL;
        for (size_t k = 0; k < sizeof item_tiers / sizeof *item_tiers && !tier; k++) {
            const u64 need = (u64)item_tiers[k].cache + ITEM_HEADER + 12u * (u64)item_tiers[k].slot -
                             ITEM_STOCK_CACHE - ITEM_STOCK_BUFFER;
            if (free_sys > 0 && (u64)free_sys >= need + ITEM_HEAP_MARGIN) tier = &item_tiers[k];
        }
        if (!tier) {
            printf("  [mods] item model limits: stock (system heap %d bytes free)\n", (int)free_sys);
            fflush(stdout);
            return false;
        }
        const u32 sp = port_frame_enter(ctx, 0x10);
        u32 block = guest_call(ctx, 0x800A5494u, tier->cache);   /* PSO3_OperatorNew */
        if (block) { item_pending_slot = tier->slot; item_pending_cache = tier->cache; }
        else block = guest_call(ctx, 0x800A5494u, ITEM_STOCK_CACHE);
        gc_write_u32(ctx, ITEM_SD(0x5AB4), block);
        gc_write_u32(ctx, ITEM_SD(0x5AB0), 0);
        port_frame_leave(ctx, 0x10);
        ctx->pc = ctx->lr & ~3u;
        return true;
    }
    case 0x8006A88Cu: {   /* PSO3_TItemLoad_AllocTexCaches: the two loaders, then the item buffer in the chosen layout */
        const u32 slot = item_pending_slot, cache = item_pending_cache;
        item_pending_slot = item_pending_cache = 0;
        if (!slot) return false;
        const u32 sp = port_frame_enter(ctx, 0x10);
        u32 obj = guest_call(ctx, 0x8002C654u, 0x28);   /* PSO3_SysAlloc + texture loader (partition 0xB5) */
        if (obj) obj = guest_call(ctx, 0x8006AC94u, obj, gc_read_u32(ctx, ITEM_SD(0x7DD8)), 0xB5, 0x144);
        gc_write_u32(ctx, ITEM_SD(0x5AAC), obj);
        obj = guest_call(ctx, 0x8002C654u, 0x40);       /* model loader (partition 0xB4) */
        if (obj) obj = guest_call(ctx, 0x8006AB24u, obj, gc_read_u32(ctx, ITEM_SD(0x7DD4)), 0xB4, 0x12F);
        gc_write_u32(ctx, ITEM_SD(0x5AA8), obj);
        u32 buf = guest_call(ctx, 0x800A5494u, ITEM_HEADER + 12u * slot);
        if (buf) {
            gc_write_u32(ctx, buf, ITEM_MAGIC0); gc_write_u32(ctx, buf + 4, ITEM_MAGIC1);
            gc_write_u32(ctx, buf + 8, slot); gc_write_u32(ctx, buf + 12, cache);
            gc_write_u32(ctx, buf + 16, ITEM_MAGIC0 ^ ITEM_MAGIC1 ^ slot ^ cache ^ 0x5A5A5A5Au);
            gc_write_u32(ctx, buf + 20, 0); gc_write_u32(ctx, buf + 24, 0); gc_write_u32(ctx, buf + 28, 0);
            printf("  [mods] item model limits: %u-byte slots, %u-byte cache (system heap %d bytes free before)\n",
                   slot, cache, (int)card_art_free_heap(ctx, ITEM_SYS_HEAP) + (int)(ITEM_HEADER + 12u * slot + cache));
        } else {
            buf = guest_call(ctx, 0x800A5494u, ITEM_STOCK_BUFFER);   /* stock layout; the larger cache stays, unused */
            printf("  [mods] item model limits: stock (the larger item buffer could not be allocated)\n");
        }
        fflush(stdout);
        gc_write_u32(ctx, ITEM_SD(0x5AA4), buf);
        port_frame_leave(ctx, 0x10);
        ctx->pc = ctx->lr & ~3u;
        return true;
    }
    case 0x8006A430u: {   /* PSO3_TCardTexLoadTask_Update: state 1 places the model in its slot */
        u32 stride, base, cache;
        item_layout(ctx, &stride, &base, &cache);
        if (stride == ITEM_STOCK_SLOT) return false;              /* stock layout: the original */
        const u32 task = ctx->gpr[3];
        if (gc_read_u32(ctx, task + 0x20) != 1) return false;     /* every other state is the original's */
        const u32 model = gc_read_u32(ctx, ITEM_SD(0x5AA8));
        if (model && gc_read_u32(ctx, ITEM_SD(0x5AAC))) {
            const u32 sp = port_frame_enter(ctx, 0x20);
            guest_call(ctx, 0x8006A908u, model, base + gc_read_u32(ctx, task + 0x1C) * stride, gc_read_u32(ctx, task + 0x24));
            gc_write_u32(ctx, task + 0x20, 2);
            port_frame_leave(ctx, 0x20);
        }
        ctx->pc = ctx->lr & ~3u;
        return true;
    }
    case 0x8006AF3Cu: {   /* PSO3_Bits32_SetAndTest2: open the member and read it into the cache */
        u32 stride, base, cache;
        item_layout(ctx, &stride, &base, &cache);
        const u32 loader = ctx->gpr[3];
        const u32 sp = port_frame_enter(ctx, 0x20);
        if (!guest_call(ctx, 0x8001968Cu, loader + 0x1C, 4)) {    /* take the shared read lock */
            if ((s32)gc_read_u32(ctx, ITEM_SD(0x5AB0)) == 1) { port_frame_leave(ctx, 0x20); ctx->pc = ctx->lr & ~3u; return true; }
            gc_write_u32(ctx, ITEM_SD(0x5AB0), 1);
            guest_call(ctx, 0x8001966Cu, loader + 0x1C, 4);
        }
        if (guest_call(ctx, 0x8006B2C8u, loader, gc_read_u32(ctx, loader + 0x20))) {   /* OpenAfsGetSize */
            const u32 sectors = gc_read_u32(ctx, loader + 0xC);
            if ((u64)sectors * 0x800u > cache) {
                item_refuse("the packed file", gc_read_u32(ctx, loader + 0x20), sectors * 0x800u, cache);
                port_frame_leave(ctx, 0x20);
                item_fail_loader(ctx, loader);
                ctx->pc = ctx->lr & ~3u;
                return true;
            }
            guest_call(ctx, 0x8006AFC8u, loader);
            guest_call(ctx, 0x8006B254u, loader, gc_read_u32(ctx, ITEM_SD(0x5AB4)));   /* ADXF_ReadNw into the cache */
            gc_write_u32(ctx, loader + 0x18, 2);
        }
        port_frame_leave(ctx, 0x20);
        ctx->pc = ctx->lr & ~3u;
        return true;
    }
    case 0x8006A978u:     /* PSO3_TNjModelLoader_LoadModelChunks: the decoded model must fit the temp buffer and its slot */
    case 0x8006ABD4u: {   /* PSO3_TGvrTextureLoader_UploadTexture: the decoded GVM must fit the temp buffer */
        const u32 loader = ctx->gpr[3];
        if (gc_read_u32(ctx, ITEM_SD(0x5DDC)) != 1) return false;   /* temp buffer busy: the original waits */
        u32 stride, base, cache;
        item_layout(ctx, &stride, &base, &cache);
        u8* data = NULL;
        const int n = item_decoded_size(ctx, cache, &data);
        const u32 member = gc_read_u32(ctx, loader + 0x20);
        if (n < 0) {
            item_refuse(address == 0x8006A978u ? "the decoded model" : "the decoded texture file", member, ITEM_TMP_BYTES + 1u, ITEM_TMP_BYTES);
            item_fail_loader(ctx, loader);
            ctx->pc = ctx->lr & ~3u;
            return true;
        }
        if (address == 0x8006A978u) {
            const s64 need = item_slot_bytes(data, (u32)n);
            if (need < 0 || need > (s64)stride) {
                item_refuse(need < 0 ? "an unreadable model" : "the model's chunks", member, need < 0 ? 0u : (u32)need, stride);
                item_fail_loader(ctx, loader);
                ctx->pc = ctx->lr & ~3u;
                return true;
            }
        }
        return false;     /* fits: the original (or its port) loads it */
    }
    default:
        return false;
    }
}

#endif
