/* Always-on PC asset allocation hooks. SDK allocation/free ABI: 803186CC /
 * 803187C8; Ninja system interface: 8038CF94 / 8038CFEC. */
#ifndef CAELUM_ASSET_MEMORY_HOOKS_H
#define CAELUM_ASSET_MEMORY_HOOKS_H
#include "core/asset_memory.h"
/* While > 0, every system and Ninja allocation goes to the PC arena, small ones and the Ninja system heap too
 * (8057EDAC; its calloc 8038D0B0 and alloc 8038D060 both end in OSAllocFromHeap). Set by caelum_scene.h around
 * one extension object's load, so server-placed models never take the original 24 MiB heaps. Frees are routed by
 * address, as always; a block of the system heap is owned as CAELUM_ASSET_SYSTEM whichever free entry gives it
 * back (SysFree 8038CFEC or OSFreeToHeap 803187C8). When the arena is full the original heap is used instead. */
static int asset_memory_force;
static u32 asset_memory_forced;   /* blocks placed by the force (trace) */
static bool asset_memory_call(CPUState* c, u32 address) {
    if (!asset_memory_available(c)) return false;
    const u32 ret = c->lr & ~3u;
    if (address == 0x803367A4u) { /* GXInitTlutObj: all 24 BP address bits are live on PC. */
        const u32 obj = c->gpr[3];
        /* The SDK preserves uninitialized bits 21..23 here. They were outside
         * GameCube RAM, but become real addresses in the expanded PC arena. */
        mem_write32(c, obj, c->gpr[5] << 10);
        mem_write32(c, obj + 4, 0x64000000u | ((c->gpr[4] & 0x1FFFFFFFu) >> 5));
        mem_write16(c, obj + 8, (u16)c->gpr[6]);
        c->pc = ret; return true;
    }
    u32 bytes = 0, owner = CAELUM_ASSET_SYSTEM, ptr = 0;
    if (address == 0x8002C654u || address == 0x8002C6BCu || address == 0x8038CF94u) {
        bytes = c->gpr[3];
        if (bytes < 0x20000u && !asset_memory_force) return false; /* small game objects keep original addresses */
    } else if (address == 0x803186CCu) {
        owner = c->gpr[3]; bytes = c->gpr[4];
        if (owner > 31) return false;
        if (asset_memory_force && owner == mem_read32(c, 0x8057EDACu)) owner = CAELUM_ASSET_SYSTEM;
        else if (owner != mem_read32(c, 0x8057ED54u) || owner == mem_read32(c, 0x8057EDACu)) return false;
    } else if (address == 0x8002C674u || address == 0x8038CFECu || address == 0x803187C8u) {
        if (address == 0x803187C8u) {
            ptr = c->gpr[4]; owner = c->gpr[3];
            if (owner == mem_read32(c, 0x8057EDACu)) owner = CAELUM_ASSET_SYSTEM;   /* see asset_memory_force */
        }
        else ptr = c->gpr[3];
        if (!asset_memory_contains(c, ptr)) return false;
        /* Never pass an invalid extended pointer to an SDK heap. */
        asset_memory_free(c, ptr, owner);
        c->pc = ret; return true;
    } else return false;
    const u32 got = asset_memory_alloc(c, bytes, owner);
    if (!got && asset_memory_force && (bytes < 0x20000u || address == 0x803186CCu)) return false;   /* arena full: original heap */
    if (got && asset_memory_force) asset_memory_forced++;
    c->gpr[3] = got;
    c->pc = ret; return true;
}
#endif
