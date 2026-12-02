/* PC loader buffers. Original reader/callback/chunk registration stays in the
 * game. These helpers only reserve storage before those readers can write.
 * Guest metadata survives saves; no host pointer ownership registry. */
#ifndef CAELUM_ASSET_LOADER_BUFFERS_H
#define CAELUM_ASSET_LOADER_BUFFERS_H
#include <string.h>
#include "core/asset_memory.h"
#include "../core/pso_prs.h"
#define ASSET_FILE_LIMIT 0x10000000u
#define ASSET_SD(n) (0x80581F20u - (n))
static int asset_loader_range(CPUState* c,u32 ptr,u32 n) {
    return ptr>=GC_RAM_BASE && (u64)(ptr-GC_RAM_BASE)+n<=c->ram_size;
}
/* Replace only after success. Preserve scratch bytes because another view may
 * still refer to their contents (Ninja's shared vertex scratch in particular). */
static u32 asset_loader_grow(CPUState* c,u32 word,u32 bytes,u32 legacy_capacity) {
    if (!bytes || bytes>ASSET_FILE_LIMIT) return 0;
    const u32 old=mem_read32(c,word);
    u32 capacity=asset_memory_capacity(c,old);
    if (!capacity && asset_loader_range(c,old,legacy_capacity)) capacity=legacy_capacity;
    if (capacity>=bytes) return old;
    /* Do not move the shared read workspace while an async reader owns it. */
    if (word==ASSET_SD(0x5DE4) && old && mem_read32(c,ASSET_SD(0x5DDC))!=1) return 0;
    const u32 next=asset_memory_alloc(c,bytes,CAELUM_ASSET_SYSTEM);
    if (!next) return 0;
    if (capacity) memcpy(c->ram+next-GC_RAM_BASE,c->ram+old-GC_RAM_BASE,capacity);
    mem_write32(c,word,next);
    if (old==mem_read32(c,ASSET_SD(0x3120))) {
        /* 80393D4C: the BML decode buffer is ALSO Ninja's vertex scratch. */
        mem_write32(c,ASSET_SD(0x3120),next);mem_write32(c,ASSET_SD(0x3128),0);
    }
    if (asset_memory_contains(c,old)) asset_memory_free(c,old,CAELUM_ASSET_SYSTEM);
    else if (old) {const u32 a[]={old};host_guest_call(c,0x8002C674u,1,a);}
    if (getenv("PSO_LOG_ASSET")) fprintf(stderr,"  [asset] buffer %08X: %u -> %u bytes at %08X\n",word,capacity,bytes,next);
    return next;
}
/* Metadata root in a reserved word of the arena header. */
static u32 asset_loader_table(CPUState* c,u32 offset,u32 bytes) {
    if (!asset_memory_top(c)) {
        u32 seed=asset_memory_alloc(c,32,CAELUM_ASSET_SYSTEM);
        if (!seed) return 0;
        asset_memory_free(c,seed,CAELUM_ASSET_SYSTEM);
    }
    u32 p=mem_read32(c,CAELUM_ASSET_BASE+offset);
    if (p) return asset_memory_capacity(c,p)>=bytes?p:0;
    p=asset_memory_alloc(c,bytes,CAELUM_ASSET_SYSTEM);
    if (p) {memset(c->ram+p-GC_RAM_BASE,0,bytes);mem_write32(c,CAELUM_ASSET_BASE+offset,p);}
    return p;
}
#endif
