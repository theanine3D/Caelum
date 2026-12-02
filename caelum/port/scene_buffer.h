/* Scene file buffers: the original lobby capacities are minimum allocations,
 * not file-size limits. Ownership stays in the existing r13 pointer/size pairs,
 * so SysInit_MapGvm_Term (8011F040) and save states need no host-side bookkeeping.
 * PC builds use the separate asset arena; legacy 24 MiB test contexts retain
 * their original allocation policy. Never pass corrupt/signed sizes
 * or requests larger than guest RAM to its alignment/size arithmetic. */
#ifndef PSO_SCENE_BUFFER_H
#define PSO_SCENE_BUFFER_H
#include "core/asset_memory.h"
static inline u32 scene_buffer_want(const CPUState* ctx, s32 bytes, u32 minimum) {
    if (bytes <= 0 || ctx->ram_size <= 32 || (u32)bytes > ctx->ram_size - 32) return 0;
    const u32 want = (u32)bytes > minimum ? (u32)bytes : minimum;
    return want <= ctx->ram_size - 32 ? want : 0;
}
/* Stock online memory is split between the system and texture OS heaps. A large
 * render can narrowly exceed the system heap's largest block even with several
 * MiB unused in the texture heap. Borrow only when at least 512 KiB remains.
 * A 32-byte guest header records the allocating heap across saves and switches.
 * OS allocator contracts: 803186CC allocate, 803187C8 free, 80318930 check heap;
 * Ninja texture heap handle: 8057ED54 (80388E74 / 80389894). */
static inline u32 scene_buffer_alloc(CPUState* ctx, u32 size) {
    if (asset_memory_available(ctx)) return asset_memory_alloc(ctx, size, CAELUM_ASSET_SYSTEM);
    u32 block = guest_call(ctx, 0x8002C6BCu, size);
    if (block) return block;
    const u32 heap = g_u32(ctx, 0x8057ED54u);
    if (heap > 31 || heap == g_u32(ctx, 0x8057EDACu)) return 0;
    const s32 available = (s32)guest_call(ctx, 0x80318930u, heap);
    if (available <= 0 || (u32)available < size + 32u + 0x80000u) return 0;
    block = guest_call(ctx, 0x803186CCu, heap, size + 32u);
    if (!block) return 0;
    g_w32(ctx, block, 0x4341454Cu); g_w32(ctx, block + 4, 0x53434E42u); /* CAEL SCNB */
    g_w32(ctx, block + 8, heap); g_w32(ctx, block + 12, size);
    g_w32(ctx, block + 16, block ^ heap ^ size ^ 0x53434E42u);
    return block + 32u;
}
static inline int scene_buffer_spill_free(CPUState* ctx, u32 ptr) {
    if (ptr < 0x80000020u || (u64)ptr - 0x80000000u >= ctx->ram_size || (ptr & 31u)) return 0;
    const u32 block = ptr - 32u;
    if (g_u32(ctx, block) != 0x4341454Cu || g_u32(ctx, block + 4) != 0x53434E42u) return 0;
    const u32 heap = g_u32(ctx, block + 8), size = g_u32(ctx, block + 12);
    if (heap > 31 || !size || (u64)ptr - 0x80000000u + size > ctx->ram_size ||
        g_u32(ctx, block + 16) != (block ^ heap ^ size ^ 0x53434E42u)) return 0;
    guest_call(ctx, 0x803187C8u, heap, block);
    return 1;
}
#endif
