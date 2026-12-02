#include "dol_image.h"
#include "pso_build.h"
#include "canonical_data.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static u32 be32(const u8* p) {
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | (u32)p[3];
}

static void load_section(CPUState* ctx, const u8* file, long fsize,
                         u32 off, u32 addr, u32 size) {
    if (!size || !addr || addr < GC_RAM_BASE)
        return;
    if ((long)off + size > fsize)
        return;
    if ((u64)(addr - GC_RAM_BASE) + size > ctx->ram_size)
        return;
    memcpy(ctx->ram + (addr - GC_RAM_BASE), file + off, size);
}

u32 dol_load(CPUState* ctx, const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "dol_load: cannot open %s\n", path);
        return 0;
    }
    fseek(f, 0, SEEK_END);
    long fsize = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fsize < 0x100) {
        fclose(f);
        return 0;
    }
    u8* file = (u8*)malloc((size_t)fsize);
    if (!file || fread(file, 1, (size_t)fsize, f) != (size_t)fsize) {
        fprintf(stderr, "dol_load: failed to read %s\n", path);
        free(file);
        fclose(f);
        return 0;
    }
    fclose(f);
    u32 entry = dol_load_mem(ctx, file, (size_t)fsize);
    free(file);
    return entry;
}

u32 dol_load_mem(CPUState* ctx, const u8* file, size_t fsize) {
    if (!ctx || !ctx->ram || !file || fsize < 0x100) return 0;
    /* Validate every section before the first guest-memory write. */
    for (int i = 0; i < 18; i++) {
        u32 off = be32(file + i * 4), addr = be32(file + 0x48 + i * 4);
        u32 bytes = be32(file + 0x90 + i * 4);
        if (bytes && (off < 0x100 || (u64)off + bytes > fsize || addr < GC_RAM_BASE ||
                      (u64)(addr - GC_RAM_BASE) + bytes > ctx->ram_size)) return 0;
    }
    u32 bss_addr = be32(file + 0xD8), bss_size = be32(file + 0xDC);
    if (bss_size && (bss_addr < GC_RAM_BASE ||
        (u64)(bss_addr - GC_RAM_BASE) + bss_size > ctx->ram_size)) return 0;
    int source_region = pso_build_from_dol(file, fsize);
    if (PSO_THIS_BUILD == PSO_BUILD_PAL && (source_region == PSO_BUILD_NTSC || source_region == PSO_BUILD_JPN)) {
        const char* enabled = getenv("PSO_CANONICAL_DATA");
        if (enabled && strcmp(enabled, "1") == 0) return pso_canonical_load(ctx, file, fsize);
    }
    /* the recompiled code only fits the build it was generated from (PSO_ALLOW_ANY_DOL=1 skips the check, for experiments) */
    if (!getenv("PSO_ALLOW_ANY_DOL") && pso_build_from_dol(file, fsize) != PSO_THIS_BUILD) {
        fprintf(stderr, "dol_load: this PsoV3.dol is %s; this exe is the %s build\n",
                pso_build_name(pso_build_from_dol(file, fsize)), pso_build_name(PSO_THIS_BUILD));
        return 0;
    }
    pso_canonical_reset();
    if (bss_size) memset(ctx->ram + (bss_addr - GC_RAM_BASE), 0, bss_size);
    for (int i = 0; i < 7; i++)
        load_section(ctx, file, fsize, be32(file + 0x00 + i * 4),
                     be32(file + 0x48 + i * 4), be32(file + 0x90 + i * 4));
    for (int i = 0; i < 11; i++)
        load_section(ctx, file, fsize, be32(file + 0x1C + i * 4),
                     be32(file + 0x64 + i * 4), be32(file + 0xAC + i * 4));

    return be32(file + 0xE0);
}
