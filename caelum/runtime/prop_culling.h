/* Native visibility policy for nearby lobby scenery. Shared by dispatched and same-chunk calls,
 * readable ports ON/OFF. PAL TObjLobbyMain_Render (801D0F58) supplies its authored radius (+C4)
 * to TCFigureCreatureBase_IsOnScreen (800C5EA0), which rejects the origin at camera Z > 0 before
 * using that radius. Large props then disappear while the camera is still inside their footprint.
 * Match the camera-inside-XZ-circle policy already used by TObjLaboDesignBase_IsOnScreen (801D7F0C).
 * Outside this circle the original distance, side, cached-pass and model tests remain in charge. */
#ifndef PSO_PROP_CULLING_H
#define PSO_PROP_CULLING_H
#include "../port/port.h"
#include <math.h>
static bool pso_prop_span(const CPUState* ctx,u32 a,u32 n) {
    return a>=GC_RAM_BASE&&a-GC_RAM_BASE<=ctx->ram_size&&n<=ctx->ram_size-(a-GC_RAM_BASE);
}
static bool pso_near_lobby_prop(CPUState* ctx) {
    const u32 obj=ctx->gpr[3];
    if(!pso_prop_span(ctx,obj,0x44))return false;
    const u32 vt=g_u32(ctx,obj+0x18);
    if(!pso_prop_span(ctx,vt,0x14)||g_u32(ctx,vt+0x10)!=0x801D0F58u)return false;
    if(g_u16(ctx,obj+4)&0x400u)return false; // preserve the original explicit distance-only mode
    const float radius=(float)ctx->fpr[2];
    if(!isfinite(radius)||radius<=0||!pso_prop_span(ctx,0x8057C168u,4))return false;
    const u32 cam=g_u32(ctx,0x8057C168u);
    if(!pso_prop_span(ctx,cam,0x184))return false;
    const double dx=(double)g_f32(ctx,obj+0x38)-g_f32(ctx,cam+0x178);
    const double dz=(double)g_f32(ctx,obj+0x40)-g_f32(ctx,cam+0x180);
    if(!isfinite(dx)||!isfinite(dz)||dx*dx+dz*dz>=(double)radius*radius)return false;
    g_w16(ctx,obj+0x1E,1); // both render passes consume this cached visibility state
    ctx->gpr[3]=1;ctx->pc=ctx->lr&~3u;
    return true;
}
#endif
