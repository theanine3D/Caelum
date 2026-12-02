/* Always-on scene loader fixes. Use the same readers in dispatch and at the
 * generated entry labels: lobby switches contain same-chunk calls, and player
 * builds must support larger mod files with PSO_PORT=0 as well as PSO_PORT=1. */
#ifndef CAELUM_SCENE_BUFFERS_H
#define CAELUM_SCENE_BUFFERS_H
#include "../port/scene_buffer.h"
void port_StageSub_LoadNRel(CPUState*);
void port_MapInd0_Load(CPUState*);
void port_TScene_LoadCollision2(CPUState*);
void port_Stage_LoadTam(CPUState*);
void port_Stage_LoadBBin(CPUState*);
void port_Stage_LoadNRel(CPUState*);
void port_Asset_LoadTamFile(CPUState*);
void port_TScene_LoadCollision(CPUState*);
void port_Stage_LoadTRel(CPUState*);
static bool scene_buffers_call(CPUState* ctx, u32 address) {
    if (address == 0x8002C674u) {
        const u32 ptr = ctx->gpr[3], ret = ctx->lr & ~3u;
        static const s32 owned[] = {-0x5364,-0x5360,-0x535C,-0x5358,-0x5340,-0x5338};
        if (!ptr) return false;
        if (asset_memory_contains(ctx, ptr)) {
            asset_memory_free(ctx, ptr, CAELUM_ASSET_SYSTEM); ctx->pc = ret; return true;
        }
        for (unsigned i = 0; i < sizeof owned / sizeof *owned; ++i) {
            if (ptr == g_u32(ctx, 0x80581F20u + (u32)owned[i]) && scene_buffer_spill_free(ctx, ptr)) {
                ctx->pc = ret;
                return true;
            }
        }
        return false;
    }
    void (*load)(CPUState*) = 0;
    switch (address) {
    case 0x8011F474u: load = port_StageSub_LoadNRel; break;
    case 0x8011F144u: load = port_MapInd0_Load; break;
    case 0x8011F5DCu: load = port_TScene_LoadCollision2; break;
    case 0x8011F2F4u: load = port_Stage_LoadTam; break;
    case 0x8011F208u: load = port_Stage_LoadBBin; break;
    case 0x8011ED78u: load = port_Stage_LoadNRel; break;
    case 0x8011ED14u: load = port_Asset_LoadTamFile; break;
    case 0x8011EE38u: load = port_TScene_LoadCollision; break;
    case 0x8011ECACu: load = port_Stage_LoadTRel; break;
    default: return false;
    }
    const u32 ret = ctx->lr & ~3u;
    load(ctx);
    ctx->pc = ret;
    return true;
}
#endif
