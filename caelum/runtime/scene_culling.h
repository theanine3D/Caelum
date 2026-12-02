/* Opt-in 3-D scenery rejection immediately before DrawMapSections (8011DD08).
 * Metadata is carried by the loaded REL, including in save states; no name,
 * scene-number whitelist or host cache can leak settings onto another scene.
 * Native order/transforms are retained. Distant static entries have their
 * object reference zeroed only during this draw, then restored. Both dispatch
 * paths use it. Coarse section bounds are expanded by the opt-in pack builder.
 */
#ifndef CAELUM_SCENE_CULLING_H
#define CAELUM_SCENE_CULLING_H
static int scene_cull_range(CPUState* c, u32 p, u32 n) {
    return p >= GC_RAM_BASE && (u64)p + n <= (u64)GC_RAM_BASE + c->ram_size;
}
static int scene_culling_inside;
static bool scene_culling_apply(CPUState* ctx, u32 address);
/* Every hooked call asks this; the 36 KB of work arrays live in scene_culling_apply (noinline), so the check itself
 * needs no ___chkstk_ms (pso_ep3_perf_profile.md rank 1). */
static inline bool scene_culling_call(CPUState* ctx, u32 address) {
    if (scene_culling_inside || address != 0x8011DD08u) return false;
    return scene_culling_apply(ctx, address);
}
static __attribute__((noinline)) bool scene_culling_apply(CPUState* ctx, u32 address) {
    int* const inside_flag = &scene_culling_inside;
    const u32 header = gc_read_u32(ctx,0x8057CB8Cu);
    if (header < GC_RAM_BASE+32 || !scene_cull_range(ctx,header-32,56) ||
        memcmp(ctx->ram+header-32-GC_RAM_BASE,"CAELUM_SCENE_3D\0",16) ||
        gc_read_u32(ctx,header-16) != 1 || gc_read_u32(ctx,header-4) != 0) return false;
    const u32 camera = gc_read_u32(ctx,0x8057C168u);
    const u32 count = gc_read_u32(ctx,header-12), entries = gc_read_u32(ctx,header-8);
    const u32 sections = gc_read_u32(ctx,header+16);
    const u32 n = gc_read_u32(ctx,header+8)>>16;
    if (!count || count>4096 || !n || n>4096 ||
        !scene_cull_range(ctx,entries,count*32) || !scene_cull_range(ctx,sections,n*0x34) ||
        !scene_cull_range(ctx,camera,0x184)) return false;
    double cam[3];
    for (int k=0;k<3;k++) {
        cam[k]=gc_read_f32(ctx,camera+0x178+4*k);
        if (!isfinite(cam[k])) return false;
    }
    u32 at[4096], old[4096];unsigned char hide[4096];
    u64 previous=0;
    for (u32 i=0;i<count;i++) {
        const u32 e=entries+32*i, index=gc_read_u32(ctx,e), ordinal=gc_read_u32(ctx,e+4);
        const u64 key=((u64)index<<32)|ordinal;
        if (index>=n || (i && key<=previous) || gc_read_u32(ctx,e+28)) return false;
        previous=key;
        const u32 section=sections+index*0x34, parts=gc_read_u32(ctx,section+32);
        const u32 total=gc_read_u32(ctx,section+40);
        if (total>65536 || ordinal>=total || !scene_cull_range(ctx,parts,total*16) ||
            (gc_read_u32(ctx,section+48)&0x180000u)) return false;
        at[i]=parts+ordinal*16;old[i]=gc_read_u32(ctx,at[i]);
        if (!scene_cull_range(ctx,old[i],0x34) || (gc_read_u32(ctx,at[i]+12)&0x200)) return false;
        double d2=0;
        for (int k=0;k<3;k++) {
            const double v=gc_read_f32(ctx,e+8+4*k);
            if (!isfinite(v) || fabs(v)>1000000) return false;
            const double delta=v-cam[k];d2+=delta*delta;
        }
        const double radius=gc_read_f32(ctx,e+20), distance=gc_read_f32(ctx,e+24);
        if (!isfinite(radius) || radius<0 || radius>1000000 ||
            !isfinite(distance) || distance<1 || distance>100000) return false;
        // Sphere edge, including height; a camera inside the sphere always survives.
        hide[i]=(d2>(radius+distance)*(radius+distance));
    }
    const u32 ret=ctx->lr&~3u, self=ctx->gpr[3];
    for (u32 i=0;i<count;i++) if (hide[i]) gc_write_u32(ctx,at[i],0);
    *inside_flag=1;
    host_guest_call(ctx,address,1,&self);
    *inside_flag=0;
    for (u32 i=0;i<count;i++) gc_write_u32(ctx,at[i],old[i]);
    ctx->pc=ret;
    return true;
}
#endif
