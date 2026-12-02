/* Batch54: scene, area, stage-file, fog/light, collision and warp functions reached in the online_warps_teleporters,
 * language_switching and character_Creation recordings (pso_ep3_recordings_1108_unported.csv, pso_ep3_ports_batch54.md). */
#include "port.h"
#include "scene_buffer.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

#define SCENE_REQUEST_BLOCK G_CURRENT_SCENE   /* the scene-request block (r4 is left pointing at it) */
enum { SCENE_REQ_ID = 4, SCENE_REQ_PENDING = 0x10 };   /* u32 requested scene id; u32 flag: a request is waiting */

/** 8000EA98 PSO3_Scene_Request (6 instructions). Stores the requested scene id at 0x80496524 and sets the request flag at 0x80496530. */
void port_Scene_Request(CPUState* ctx) {
    const u32 scene = ctx->gpr[3];
    const u32 table = SCENE_REQUEST_BLOCK;
    ctx->gpr[4] = table;
    ctx->gpr[0] = 1;
    g_w32(ctx, table + SCENE_REQ_ID, scene);
    g_w32(ctx, table + SCENE_REQ_PENDING, 1);
}

/** 8001A258 PSO3_Scene_InitCameraAndLoader_Thunk (9 instructions). Calls PSO3_Scene_InitCameraAndLoader(0). */
void port_Scene_InitCameraAndLoader_Thunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* forward to the real initialiser with its only argument set to 0 */
    guest_call(ctx, PSO3_Scene_InitCameraAndLoader, 0);
    port_frame_leave(ctx, 0x10);
}

/** 800245C0 PSO3_TFollowCamera_PlaceBehindWithCollision (95 instructions). Places the camera behind the target by a rotated offset, then pulls it in along the collision hit. */
/* TFollowCamera fields (Phase 3 pilot: names only - the compiled code is unchanged) */
enum {
    FOLLOWCAM_YAW = 0x30,   /* u32 angle: behind the target (the target's yaw + half a turn) */
    FOLLOWCAM_EYE = 0x3C,   /* vec3: camera position */
    FOLLOWCAM_AT  = 0x48,   /* vec3: look-at point (the target's position, lifted) */
};
enum { TARGET_POS = 0x38, TARGET_YAW = 0x60 };   /* the followed object: vec3 position, u32 yaw */
enum { VEC_X = 0, VEC_Y = 4, VEC_Z = 8 };
enum { COLLISION_POINT = 4 };                    /* csnVector hit record: -> vec3 contact point */
#define CAM_BEHIND_OFFSET G_CAM_BEHIND_OFFSET            /* vec3 { 0, 0, 45.42 }: eye offset behind the target */
#define CAM_EYE_HEIGHT CONST_POOL_BELOW(0x7D70)  /* f32 19.8: look-at height above the target */
#define F32_ZERO CONST_POOL_BELOW(0x7D64)        /* f32 0.0 */
#define HALF_TURN 0x8000u                        /* 180 degrees in the game's 16-bit angle units */
enum { STK_EYE_DIR = 8, STK_EYE_OFFSET = 0x14 };    /* stack vec3s: eye minus look-at (normalised); the eye offset */

void port_TFollowCamera_PlaceBehindWithCollision(CPUState* ctx) {
    const u32 self = ctx->gpr[3], target = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = target;          /* the original keeps these two in r31 / r30 */
    ctx->gpr[30] = self;
    g_w32(ctx, sp + STK_EYE_OFFSET + VEC_X, g_u32(ctx, CAM_BEHIND_OFFSET + VEC_X));
    g_w32(ctx, sp + STK_EYE_OFFSET + VEC_Y, g_u32(ctx, CAM_BEHIND_OFFSET + VEC_Y));
    g_w32(ctx, sp + STK_EYE_OFFSET + VEC_Z, g_u32(ctx, CAM_BEHIND_OFFSET + VEC_Z));
    if (target != 0) {
        /* rotate the offset to point behind the target */
        g_w32(ctx, self + FOLLOWCAM_YAW, g_u32(ctx, target + TARGET_YAW) + HALF_TURN);
        guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, G_NJ_ENVMAP_MATRIX);
        guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, self + FOLLOWCAM_YAW));
        guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_EYE_OFFSET, sp + STK_EYE_OFFSET);
        guest_call(ctx, PSO3_Nj_PopMatrixN_80387EE0, 1);
        /* look at the target, lifted; the eye sits at look-at + offset */
        write_f32(ctx, self + FOLLOWCAM_AT + VEC_X, g_f32(ctx, target + TARGET_POS + VEC_X));
        write_f32(ctx, self + FOLLOWCAM_AT + VEC_Y, (float)(g_f32(ctx, CAM_EYE_HEIGHT) + g_f32(ctx, target + TARGET_POS + VEC_Y)));
        write_f32(ctx, self + FOLLOWCAM_AT + VEC_Z, g_f32(ctx, target + TARGET_POS + VEC_Z));
        write_f32(ctx, self + FOLLOWCAM_EYE + VEC_X, (float)(g_f32(ctx, self + FOLLOWCAM_AT + VEC_X) + g_f32(ctx, sp + STK_EYE_OFFSET + VEC_X)));
        write_f32(ctx, self + FOLLOWCAM_EYE + VEC_Y, (float)(g_f32(ctx, self + FOLLOWCAM_AT + VEC_Y) + g_f32(ctx, sp + STK_EYE_OFFSET + VEC_Y)));
        write_f32(ctx, self + FOLLOWCAM_EYE + VEC_Z, (float)(g_f32(ctx, self + FOLLOWCAM_AT + VEC_Z) + g_f32(ctx, sp + STK_EYE_OFFSET + VEC_Z)));
        /* a wall between the target and the eye: pull the eye in to just before the hit */
        const u32 hit = guest_call(ctx, PSO3_csnVector, self + FOLLOWCAM_AT, self + FOLLOWCAM_EYE, 0x100);
        ctx->gpr[31] = hit;
        if (hit != 0) {
            write_f32(ctx, sp + STK_EYE_DIR + VEC_X, (float)(g_f32(ctx, self + FOLLOWCAM_EYE + VEC_X) - g_f32(ctx, self + FOLLOWCAM_AT + VEC_X)));
            write_f32(ctx, sp + STK_EYE_DIR + VEC_Y, (float)(g_f32(ctx, self + FOLLOWCAM_EYE + VEC_Y) - g_f32(ctx, self + FOLLOWCAM_AT + VEC_Y)));
            write_f32(ctx, sp + STK_EYE_DIR + VEC_Z, (float)(g_f32(ctx, self + FOLLOWCAM_EYE + VEC_Z) - g_f32(ctx, self + FOLLOWCAM_AT + VEC_Z)));
            guest_call(ctx, PSO3_Nj_Vec3_LengthSq_80387384, sp + STK_EYE_DIR);
            const double zero = g_f32(ctx, F32_ZERO);
            const double length_sq = ctx->fpr[1];
            if (!(zero == length_sq)) guest_call(ctx, PSO3_Nj_Vec3_Normalize, sp + STK_EYE_DIR);   /* fcmpu + beq: NaN also normalizes */
            const u32 point = g_u32(ctx, hit + COLLISION_POINT);
            write_f32(ctx, self + FOLLOWCAM_EYE + VEC_X, (float)(g_f32(ctx, point + VEC_X) - g_f32(ctx, sp + STK_EYE_DIR + VEC_X)));
            const u32 point2 = g_u32(ctx, hit + COLLISION_POINT);   /* the original reloads the pointer each time */
            write_f32(ctx, self + FOLLOWCAM_EYE + VEC_Y, (float)(g_f32(ctx, point2 + VEC_Y) - g_f32(ctx, sp + STK_EYE_DIR + VEC_Y)));
            const u32 point3 = g_u32(ctx, hit + COLLISION_POINT);
            write_f32(ctx, self + FOLLOWCAM_EYE + VEC_Z, (float)(g_f32(ctx, point3 + VEC_Z) - g_f32(ctx, sp + STK_EYE_DIR + VEC_Z)));
        }
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* Collision data read by FloorProbe (triangle table of a collision group) */
#define COLL_HIT_FLAGS G_CSN_RESULT_OK                /* u32 hit flags (bit 0 = floor hit); +4 -> the hit records */
#define F32_NEG_10000 CONST_POOL_BELOW(0x7CE0)    /* f32 -10000.0: the probe point lies this far below the position */
#define F32_2_0 CONST_POOL_BELOW(0x7CE4)          /* f32 2.0: the start of the closest-hit search */
#define F32_1E_5 CONST_POOL_BELOW(0x7CDC)         /* f32 1e-5: the smallest usable normal Y */
#define F32_NEG_1E_4 CONST_POOL_BELOW(0x7CD8)     /* f32 -1e-4: the inside-triangle tolerance */
enum { COLL_HIT_RECORDS = 4 };
enum { COLLGRP_VERTS = 4, COLLGRP_COUNT = 8, COLLGRP_TRIS = 0xC };   /* group: -> vertices, s32 triangle count, -> triangles */
enum { COLL_VERTEX_SIZE = 0xC };                                      /* a vertex is a vec3 */
enum {                                                                /* triangle record, 0x24 bytes */
    COLLTRI_V0 = 0, COLLTRI_V1 = 2, COLLTRI_V2 = 4,                  /* u16 vertex indices */
    COLLTRI_FLAGS = 6,                                                /* u16 surface flags, tested against the mask */
    COLLTRI_NORMAL_X = 8, COLLTRI_NORMAL_Y = 0xC, COLLTRI_NORMAL_Z = 0x10,   /* f32 plane normal */
    COLLTRI_CENTER_X = 0x14, COLLTRI_CENTER_Z = 0x1C, COLLTRI_RADIUS = 0x20, /* f32 bounding circle */
    COLLTRI_SIZE = 0x24,
};
enum { COLLHIT_NORMAL = 0xC, COLLHIT_FLAGS = 0x18 };                  /* hit record: vec3 point, vec3 normal, u32 flags */
enum { STK_VEC_DELTA = 8 };                                           /* stack vec3 written by Vec3_Sub */

/** 80027480 PSO3_Collision_FloorProbe (241 instructions). Probes the floor/wall triangles of the collision groups in
 *  the list at r5 against the point r3 (mask r4), fills the hit records at [0x80496F5C] and returns bit 0 of the hit flags. */
void port_Collision_FloorProbe(CPUState* ctx) {
    const u32 pos = ctx->gpr[3], mask = ctx->gpr[4];
    u32 list = ctx->gpr[5];
    u32 saved[14];
    for (u32 i = 0; i < 14; i++) saved[i] = ctx->gpr[18 + i];
    f64 sv0[4], sv1[4];
    for (u32 i = 0; i < 4; i++) { sv0[i] = ctx->fpr[28 + i]; sv1[i] = ctx->ps1[28 + i]; }
    const u32 sp = port_frame_enter(ctx, 0x90);
    port_save_fpr(ctx, sp + 0x80, 31);
    port_save_fpr(ctx, sp + 0x70, 30);
    port_save_fpr(ctx, sp + 0x60, 29);
    port_save_fpr(ctx, sp + 0x50, 28);
    for (u32 i = 0; i < 14; i++) g_w32(ctx, sp + 0x18 + 4 * i, saved[i]);   /* stmw r18 */

    const u32 flagsAddr = COLL_HIT_FLAGS;                  /* r20 */
    g_w32(ctx, flagsAddr, 0);
    const u32 r22 = g_u32(ctx, flagsAddr + COLL_HIT_RECORDS);          /* the hit-record block */
    const u32 probe = G_COLL_HIT_POINT;                      /* r6 */
    const f64 K = g_f32(ctx, F32_NEG_10000);
    f64 f0 = g_f32(ctx, pos);
    write_f32(ctx, probe, f0);
    f64 f31 = g_f32(ctx, F32_2_0);
    set_fpr(ctx, 31, f31);
    f0 = (float)(K + g_f32(ctx, pos + VEC_Y));
    write_f32(ctx, probe + VEC_Y, f0);
    f0 = g_f32(ctx, pos + VEC_Z);
    write_f32(ctx, probe + VEC_Z, f0);
    ctx->gpr[18] = mask; ctx->gpr[19] = list; ctx->gpr[20] = flagsAddr; ctx->gpr[22] = r22; ctx->gpr[23] = pos;
    set_fpr(ctx, 1, K);                                    /* f1 = K (lfs -0x7CE0) across Vec3_Sub */
    guest_call(ctx, PSO3_Vec3_Sub_8009FA50, pos, probe, sp + STK_VEC_DELTA);

    const f64 f30 = g_f32(ctx, pos);        set_fpr(ctx, 30, f30);
    const f64 f29 = g_f32(ctx, pos + VEC_Y);    set_fpr(ctx, 29, f29);
    const f64 f28 = g_f32(ctx, pos + VEC_Z);    set_fpr(ctx, 28, f28);
    const u32 r31 = mask & 0x10, r30 = mask & 0x04, r29 = mask & 0x02, r28 = mask & 0x08, r27 = mask & 0xFFFFFFE1u;
    u32 r21 = saved[3];
    const u32 req[4] = { r31, r30, r29, r28 };
    const u32 bit[4] = { 0x10, 0x04, 0x02, 0x08 };
    const u32 off[4] = { 0x1C, 0x38, 0x54, 0x70 };

    while (g_u32(ctx, list) != 0) {
        const u32 grp = g_u32(ctx, g_u32(ctx, list));
        const s32 count = (s32)g_u32(ctx, grp + COLLGRP_COUNT);
        u32 e = g_u32(ctx, grp + COLLGRP_TRIS);                  /* r23 */
        const u32 verts = g_u32(ctx, grp + COLLGRP_VERTS);          /* r24 */
        for (s32 idx = 0; idx < count; idx++, e += COLLTRI_SIZE) {
            const u32 r5 = g_u16(ctx, e + COLLTRI_FLAGS);
            if ((r5 & mask) == 0) continue;
            f64 d0 = g_f32(ctx, e + COLLTRI_CENTER_Z), d1 = g_f32(ctx, e + COLLTRI_CENTER_X), d2 = g_f32(ctx, e + COLLTRI_RADIUS);
            d0 = (float)(d0 - f28);
            d1 = (float)(d1 - f30);
            set_fpr(ctx, 1, d1);                           /* register f1 (volatile leftovers kept as in the original) */
            d2 = (float)(d2 * d2);
            d0 = (float)(d0 * d0);
            { f64 t; if (ppc_fma(ctx, d1, d1, d0, true, false, false, &t)) d0 = t; }
            if (d0 > d2) continue;
            f0 = g_f32(ctx, e + COLLTRI_NORMAL_Y);
            set_fpr(ctx, 1, g_f32(ctx, F32_1E_5));
            if (f0 < ctx->fpr[1]) continue;
            const u32 v0 = verts + g_u16(ctx, e + COLLTRI_V0) * COLL_VERTEX_SIZE;
            const u32 v1 = verts + g_u16(ctx, e + COLLTRI_V1) * 0xC;
            const u32 v2 = verts + g_u16(ctx, e + COLLTRI_V2) * COLL_VERTEX_SIZE;
            const f64 f4y = g_f32(ctx, v0 + VEC_Y);
            if (f4y > f29) {
                set_fpr(ctx, 1, g_f32(ctx, v1 + VEC_Y));
                if (ctx->fpr[1] > f29) { set_fpr(ctx, 1, g_f32(ctx, v2 + VEC_Y)); if (ctx->fpr[1] > f29) continue; }
            }
            const f64 f6 = (float)(g_f32(ctx, v0) - f30);
            const f64 f8 = (float)(g_f32(ctx, v1 + VEC_Z) - f28);
            const f64 f7 = (float)(g_f32(ctx, v0 + VEC_Z) - f28);
            const f64 eps = g_f32(ctx, F32_NEG_1E_4);
            const f64 f5 = (float)(g_f32(ctx, v1) - f30);
            f64 f1 = (float)(f6 * f8), t;
            if (ppc_fma(ctx, f7, f5, f1, true, true, false, &t)) f1 = t;     /* fmsubs */
            set_fpr(ctx, 1, f1);
            if (f1 < eps) continue;
            const f64 f9 = (float)(g_f32(ctx, v2 + VEC_Z) - f28);
            const f64 f2 = (float)(g_f32(ctx, v2) - f30);
            f1 = (float)(f5 * f9);
            if (ppc_fma(ctx, f8, f2, f1, true, true, false, &t)) f1 = t;
            set_fpr(ctx, 1, f1);
            if (f1 < eps) continue;
            f1 = (float)(f2 * f7);
            if (ppc_fma(ctx, f9, f6, f1, true, true, false, &t)) f1 = t;
            set_fpr(ctx, 1, f1);
            if (f1 < eps) continue;

            f64 f3 = (float)(f4y - f29);
            const f64 f4 = g_f32(ctx, e + COLLTRI_NORMAL_X), f5n = g_f32(ctx, e + COLLTRI_NORMAL_Z);
            f1 = (float)(K * f0);
            f3 = (float)(f3 * f0);
            if (ppc_fma(ctx, f6, f4, f3, true, false, false, &t)) f3 = t;
            if (ppc_fma(ctx, f7, f5n, f3, true, false, true, &t)) f3 = t;   /* fnmadds */
            f1 = (float)(f3 / f1);
            set_fpr(ctx, 1, f1);
            f3 = -f1;

            for (u32 k = 0; k < 5; k++) {
                u32 base;
                if (k < 4) {
                    if (req[k] == 0) continue;
                    if (((k == 0 ? r5 : g_u16(ctx, e + COLLTRI_FLAGS)) & bit[k]) == 0) continue;
                    base = r22 + off[k];
                    g_w32(ctx, flagsAddr, g_u32(ctx, flagsAddr) | bit[k]);
                } else {
                    if ((g_u16(ctx, e + COLLTRI_FLAGS) & r27) == 0) continue;
                    if (!(f3 < f31)) continue;
                    f31 = f3;
                    set_fpr(ctx, 31, f31);
                    base = r22;
                    g_w32(ctx, flagsAddr, g_u32(ctx, flagsAddr) | 1);
                }
                r21 = base;
                f64 y = f29;
                if (ppc_fma(ctx, K, f3, f29, true, false, false, &t)) y = t;
                set_fpr(ctx, 1, y);
                write_f32(ctx, base, f30);
                write_f32(ctx, base + VEC_Y, y);
                write_f32(ctx, base + VEC_Z, f28);
                write_f32(ctx, base + COLLHIT_NORMAL + VEC_X, f4);
                write_f32(ctx, base + COLLHIT_NORMAL + VEC_Y, f0);
                write_f32(ctx, base + COLLHIT_NORMAL + VEC_Z, f5n);
                g_w32(ctx, base + COLLHIT_FLAGS, g_u16(ctx, e + COLLTRI_FLAGS));
            }
            ctx->gpr[19] = list; ctx->gpr[21] = r21; ctx->gpr[23] = e; ctx->gpr[24] = verts; ctx->gpr[25] = (u32)count;
            ctx->gpr[26] = (u32)idx; ctx->gpr[27] = r27; ctx->gpr[28] = r28; ctx->gpr[29] = r29; ctx->gpr[30] = r30; ctx->gpr[31] = r31;
            guest_call(ctx, PSO3_Stub_Nop_FR, flagsAddr);
            guest_call(ctx, PSO3_Stub_Nop_FS, r21, 0x80446E60u);
        }
        list += 4;
    }
    const u32 result = g_u32(ctx, flagsAddr) & 1;
    for (u32 i = 0; i < 4; i++) { ctx->fpr[28 + i] = sv0[i]; ctx->ps1[28 + i] = (f64)(f32)sv1[i]; }
    for (u32 i = 0; i < 14; i++) ctx->gpr[18 + i] = saved[i];
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x90);
}

#define COLL_RAY_TRI_LIST G_COLL_RAY_TRI_LIST   /* r13-0x5D54: -> the ray-test triangle list (ends at a zero flag) */
enum { RAYTRI_FLAG = 0x24, RAYTRI_SIZE = 0x28 };   /* list entry: u32 flag at +0x24, 0x28 bytes each */

/** 80027844 PSO3_Collision_RayTriangleFromVec3Alt (34 instructions). Subtracts two points, then ray-tests every triangle of the list at SD(-0x5D54); returns 1 if any hit. */
void port_Collision_RayTriangleFromVec3Alt(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[28] = arg5;
    ctx->gpr[27] = self;
    ctx->gpr[29] = arg6;
    u32 tri = g_u32(ctx, COLL_RAY_TRI_LIST);
    ctx->gpr[30] = tri;
    guest_call(ctx, PSO3_Vec3_Sub_8009FA50, self, arg4, sp + STK_VEC_DELTA);
    set_fpr(ctx, 0, g_f32(ctx, F32_2_0));
    u32 hit = 0;
    ctx->gpr[31] = 0;
    g_w32(ctx, G_COLL_RESULT_PTR, arg6);
    write_f32(ctx, G_COLL_CLOSEST_T, ctx->fpr[0]);
    for (;;) {
        const u32 flag = g_u32(ctx, tri + RAYTRI_FLAG);
        ctx->gpr[7] = flag;
        if (flag == 0) break;
        if (guest_call(ctx, PSO3_Collision_RayTriangle, self, sp + STK_VEC_DELTA, arg5, tri, flag, 3)) { hit = 1; ctx->gpr[31] = 1; }
        tri += RAYTRI_SIZE;
        ctx->gpr[30] = tri;
    }
    ctx->gpr[3] = hit;
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* scene ids (the value PSO3_Scene_GetCurrentSub returns) and init tables used by SceneSys_InitAll */
enum { SCENE_SUB_LOBBY = 0xF, SCENE_SUB_18 = 0x12 };
#define INIT_TABLE_COMMON G_INIT_TABLE_COMMON   /* table of 0xF0 init entries run for every scene */
#define INIT_TABLE_INGAME G_INIT_TABLE_INGAME   /* table of 0x18 init entries run only outside scenes 0, 0xF and 0x12 */
enum { INIT_TABLE_COMMON_COUNT = 0xF0, INIT_TABLE_INGAME_COUNT = 0x18 };

/** 80029DB8 PSO3_SceneSys_InitAll (37 instructions). Loads the lobby/enemy/title assets for scene 0xF, then runs the init tables; returns 1 on success. */
void port_SceneSys_InitAll(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* the lobby scene needs its own assets loaded first */
    if ((s32)guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == SCENE_SUB_LOBBY) {
        guest_call(ctx, PSO3_LoadObjLobbyMainGvm);
        guest_call(ctx, PSO3_EnemyBall_LoadModels);
        guest_call(ctx, PSO3_SysInit_AdTitleTexGC_Init);
    }
    /* run the common init table; a zero result is returned as is */
    u32 result = guest_call(ctx, PSO3_InitTable_RunForward, INIT_TABLE_COMMON, INIT_TABLE_COMMON_COUNT);
    if (result != 0) {
        /* scenes 0, 0xF and 0x12 skip the second table; all others run it */
        s32 sub = (s32)guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
        if (sub != 0) {
            sub = (s32)guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
            if (sub != SCENE_SUB_LOBBY) {
                sub = (s32)guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
                if (sub != SCENE_SUB_18) {
                    result = guest_call(ctx, PSO3_InitTable_RunForward, INIT_TABLE_INGAME, INIT_TABLE_INGAME_COUNT);
                    ctx->gpr[3] = result != 0 ? 1 : result;
                    port_frame_leave(ctx, 0x10);
                    return;
                }
            }
        }
        ctx->gpr[3] = 1;
    } else {
        ctx->gpr[3] = result;
    }
    port_frame_leave(ctx, 0x10);
}

/** 8004AEB4 PSO3_Scene_CurrentSub_Call4adbc (9 instructions). Passes the current scene sub-object to the list-destroy routine. */
void port_Scene_CurrentSub_Call4adbc(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* r3 = current scene sub-object; the destroy routine's result is returned */
    const u32 sub = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
    ctx->gpr[3] = guest_call(ctx, PSO3_List_DestroyChainAlt, sub);
    port_frame_leave(ctx, 0x10);
}

/** 8004AED8 PSO3_Scene_CurrentSub_Call4ae38 (9 instructions). Calls the 8004AE38 check with the current scene sub-state. */
void port_Scene_CurrentSub_Call4ae38(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* r3 = current scene sub-state; the check's result is returned */
    const u32 sub = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
    ctx->gpr[3] = guest_call(ctx, PSO3_SceneInit_IsAborted_Thunk3, sub);
    port_frame_leave(ctx, 0x10);
}

/* TFogCtrl / fog entry layout (names by role; the first three values are copied from the entry, then wobbled) */
#define F32_640_0 CONST_POOL_BELOW(0x762C)           /* f32 640.0: the default for value 3 */
#define F32_0_0 CONST_POOL_BELOW(0x7630)             /* f32 0.0: a wobble amplitude of 0 means "no wobble" */
#define F32_ANGLE_PER_DEGREE CONST_POOL_BELOW(0x7624) /* f32 182.0444: 65536 / 360, degrees to the game's angle units */
#define F64_MAGIC_SIGNED G_F64_MAGIC_SIGNED                 /* f64 2^52 + 2^31: int-to-double conversion constant (signed) */
#define F64_MAGIC_UNSIGNED G_F64_MAGIC_UNSIGNED               /* f64 2^52: int-to-double conversion constant (unsigned) */
enum {
    FOGCTRL_FLAGS = 0x1C,        /* u32; bit 0 = the values changed */
    FOGCTRL_ENTRIES = 0x174,     /* -> fog entries, one per index */
    FOGCTRL_VALUE0 = 0x188,      /* u32 copied from entry +4 */
    FOGCTRL_VALUE1 = 0x18C,      /* f32 copied from entry +8, plus wobble 1 */
    FOGCTRL_VALUE2 = 0x190,      /* f32 copied from entry +0xC, plus wobble 2 */
    FOGCTRL_VALUE3 = 0x194,      /* f32: default 640.0, or the entry's wobble 3 value */
    FOGCTRL_SLOT = 0x1C4,        /* s32 index in the 4-entry fog slot table */
};
enum {
    FOGENTRY_VALUE0 = 4, FOGENTRY_VALUE1 = 8, FOGENTRY_VALUE2 = 0xC,
    FOGENTRY_SPEED = 0x18,       /* f32 wobble speed (degrees per game tick) */
    FOGENTRY_WOBBLE1 = 0x20, FOGENTRY_WOBBLE2 = 0x28, FOGENTRY_WOBBLE3 = 0x30,   /* f32 wobble amplitudes */
    FOGENTRY_PHASE1 = 0x3A, FOGENTRY_PHASE2 = 0x3C, FOGENTRY_PHASE3 = 0x3E,      /* u8 wobble phase offsets */
    FOGENTRY_ROW = 0x40,         /* u32 id of the table row the entry was copied from */
    FOGENTRY_FIELD_44 = 0x44,    /* f32, reset to 0.0 */
    FOGENTRY_TAIL = 0x48,        /* three u32, cleared */
};

/** 8004EB88 PSO3_TFogCtrl_ApplyAnimatedEntry (122 instructions). Copies a fog entry's values into the controller and adds a sine wobble to each channel. */
void port_TFogCtrl_ApplyAnimatedEntry(CPUState* ctx) {
    const u32 self = ctx->gpr[3], index = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    set_fpr(ctx, 0, g_f32(ctx, F32_640_0));
    set_fpr(ctx, 1, g_f32(ctx, F32_0_0));
    ctx->gpr[30] = self;
    const u32 entry = g_u32(ctx, self + (index << 2) + FOGCTRL_ENTRIES);
    ctx->gpr[31] = entry;
    g_w32(ctx, self + FOGCTRL_VALUE0, g_u32(ctx, entry + FOGENTRY_VALUE0));
    set_fpr(ctx, 2, g_f32(ctx, entry + FOGENTRY_VALUE1));  write_f32(ctx, self + FOGCTRL_VALUE1, ctx->fpr[2]);
    set_fpr(ctx, 2, g_f32(ctx, entry + FOGENTRY_VALUE2)); write_f32(ctx, self + FOGCTRL_VALUE2, ctx->fpr[2]);
    write_f32(ctx, self + FOGCTRL_VALUE3, ctx->fpr[0]);
    set_fpr(ctx, 0, g_f32(ctx, entry + FOGENTRY_WOBBLE1));
    if (ctx->fpr[1] != ctx->fpr[0]) {
        u32 r3 = g_u32(ctx, G_GAME_FIGURE_TICK);
        const u32 r0 = g_u8(ctx, entry + FOGENTRY_PHASE1);
        const u32 r4 = 0x43300000u;
        const u32 r5 = r3 ^ 0x80000000u;
        g_w32(ctx, sp + 0xC, r5);
        ctx->fpr[2] = read_f64(ctx, F64_MAGIC_SIGNED);
        g_w32(ctx, sp + 8, r4);
        ctx->fpr[1] = read_f64(ctx, F64_MAGIC_UNSIGNED);
        ctx->fpr[0] = read_f64(ctx, sp + 8);
        g_w32(ctx, sp + 0x14, r0);
        set_fpr(ctx, 3, (float)(ctx->fpr[0] - ctx->fpr[2]));
        set_fpr(ctx, 2, g_f32(ctx, entry + FOGENTRY_SPEED));
        g_w32(ctx, sp + 0x10, r4);
        set_fpr(ctx, 4, g_f32(ctx, F32_ANGLE_PER_DEGREE));
        ctx->fpr[0] = read_f64(ctx, sp + 0x10);
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
        fmadds_to_fpr(ctx, 0, 3, 2, 0);
        set_fpr(ctx, 0, (float)(ctx->fpr[4] * ctx->fpr[0]));
        u64 converted;
        if (ppc_fctiw(ctx, ctx->fpr[0], true, &converted)) {
            union {u64 u; double d;} value = {converted}; ctx->fpr[0] = value.d;
        }
        union {double d; u64 u;} bits = {ctx->fpr[0]};
        g_w32(ctx, sp + 0x18, (u32)(bits.u >> 32)); g_w32(ctx, sp + 0x1C, (u32)bits.u);
        r3 = g_u32(ctx, sp + 0x1C);
        guest_call(ctx, PSO3_Nj_Sin_80384780, r3);
        set_fpr(ctx, 2, g_f32(ctx, entry + FOGENTRY_WOBBLE1));
        set_fpr(ctx, 0, g_f32(ctx, self + FOGCTRL_VALUE1));
        set_fpr(ctx, 1, (float)(ctx->fpr[2] * ctx->fpr[1]));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] + ctx->fpr[1]));
        write_f32(ctx, self + FOGCTRL_VALUE1, ctx->fpr[0]);
    }
    set_fpr(ctx, 1, g_f32(ctx, F32_0_0));
    set_fpr(ctx, 0, g_f32(ctx, entry + FOGENTRY_WOBBLE2));
    if (ctx->fpr[1] != ctx->fpr[0]) {
        u32 r3 = g_u32(ctx, G_GAME_FIGURE_TICK);
        const u32 r0 = g_u8(ctx, entry + FOGENTRY_PHASE2);
        const u32 r4 = 0x43300000u;
        const u32 r5 = r3 ^ 0x80000000u;
        g_w32(ctx, sp + 0x1C, r5);
        ctx->fpr[2] = read_f64(ctx, F64_MAGIC_SIGNED);
        g_w32(ctx, sp + 0x18, r4);
        ctx->fpr[1] = read_f64(ctx, F64_MAGIC_UNSIGNED);
        ctx->fpr[0] = read_f64(ctx, sp + 0x18);
        g_w32(ctx, sp + 0x14, r0);
        set_fpr(ctx, 3, (float)(ctx->fpr[0] - ctx->fpr[2]));
        set_fpr(ctx, 2, g_f32(ctx, entry + FOGENTRY_SPEED));
        g_w32(ctx, sp + 0x10, r4);
        set_fpr(ctx, 4, g_f32(ctx, F32_ANGLE_PER_DEGREE));
        ctx->fpr[0] = read_f64(ctx, sp + 0x10);
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
        fmadds_to_fpr(ctx, 0, 3, 2, 0);
        set_fpr(ctx, 0, (float)(ctx->fpr[4] * ctx->fpr[0]));
        u64 converted;
        if (ppc_fctiw(ctx, ctx->fpr[0], true, &converted)) {
            union {u64 u; double d;} value = {converted}; ctx->fpr[0] = value.d;
        }
        union {double d; u64 u;} bits = {ctx->fpr[0]};
        g_w32(ctx, sp + 8, (u32)(bits.u >> 32)); g_w32(ctx, sp + 0xC, (u32)bits.u);
        r3 = g_u32(ctx, sp + 0xC);
        guest_call(ctx, PSO3_Nj_Sin_80384780, r3);
        set_fpr(ctx, 2, g_f32(ctx, entry + FOGENTRY_WOBBLE2));
        set_fpr(ctx, 0, g_f32(ctx, self + FOGCTRL_VALUE2));
        set_fpr(ctx, 1, (float)(ctx->fpr[2] * ctx->fpr[1]));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] + ctx->fpr[1]));
        write_f32(ctx, self + FOGCTRL_VALUE2, ctx->fpr[0]);
    }
    set_fpr(ctx, 1, g_f32(ctx, F32_0_0));
    set_fpr(ctx, 0, g_f32(ctx, entry + FOGENTRY_WOBBLE3));
    if (ctx->fpr[1] != ctx->fpr[0]) {
        const u32 r4 = g_u32(ctx, G_GAME_FIGURE_TICK);
        u32 r0 = 0x43300000u;
        g_w32(ctx, sp + 0x18, r0);
        r0 = r4 ^ 0x80000000u;
        ctx->fpr[2] = read_f64(ctx, F64_MAGIC_SIGNED);
        g_w32(ctx, sp + 0x1C, r0);
        set_fpr(ctx, 0, g_f32(ctx, entry + FOGENTRY_SPEED));
        ctx->fpr[1] = read_f64(ctx, sp + 0x18);
        set_fpr(ctx, 3, g_f32(ctx, F32_ANGLE_PER_DEGREE));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[2]));
        set_fpr(ctx, 0, (float)(ctx->fpr[1] * ctx->fpr[0]));
        set_fpr(ctx, 0, (float)(ctx->fpr[3] * ctx->fpr[0]));
        u64 converted;
        if (ppc_fctiw(ctx, ctx->fpr[0], true, &converted)) {
            union {u64 u; double d;} value = {converted}; ctx->fpr[0] = value.d;
        }
        union {double d; u64 u;} bits = {ctx->fpr[0]};
        g_w32(ctx, sp + 0x10, (u32)(bits.u >> 32)); g_w32(ctx, sp + 0x14, (u32)bits.u);
        const u32 angle = g_u32(ctx, sp + 0x14);
        guest_call(ctx, PSO3_Nj_Sin_80384780, angle);
        const u32 byte = g_u8(ctx, entry + FOGENTRY_PHASE3);
        ctx->gpr[3] = 0x803F0000u;                      /* lis r3, -0x7fc1 (left in r3 at exit) */
        g_w32(ctx, sp + 8, 0x43300000u);
        ctx->fpr[3] = read_f64(ctx, F64_MAGIC_UNSIGNED);
        g_w32(ctx, sp + 0xC, byte);
        set_fpr(ctx, 0, g_f32(ctx, entry + FOGENTRY_WOBBLE3));
        ctx->fpr[2] = read_f64(ctx, sp + 8);
        set_fpr(ctx, 2, (float)(ctx->fpr[2] - ctx->fpr[3]));
        fmadds_to_fpr(ctx, 0, 2, 1, 0);
        write_f32(ctx, self + FOGCTRL_VALUE3, ctx->fpr[0]);
    }
    g_w32(ctx, self + FOGCTRL_FLAGS, g_u32(ctx, self + FOGCTRL_FLAGS) | 1);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 8004EE78 PSO3_FogEntry_Copy_Thunk (28 instructions). Selects the fog entry at self[idx], stores the row id, copies row data into it and clears its trailing fields. */
void port_FogEntry_Copy_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], idx = ctx->gpr[4], row = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 entry = g_u32(ctx, self + idx * 4 + FOGCTRL_ENTRIES);
    ctx->gpr[31] = entry;
    g_w32(ctx, entry + FOGENTRY_ROW, row);
    const u32 rowptr = guest_call(ctx, PSO3_Global_GetRow64, row);
    guest_call(ctx, PSO3_FogEntry_Copy, entry, rowptr);
    write_f32(ctx, entry + FOGENTRY_FIELD_44, g_f32(ctx, F32_0_0));
    u32 off = 0;
    for (int i = 0; i < 3; i++) {
        g_w32(ctx, entry + FOGENTRY_TAIL + off, 0);
        off += 4;
    }
    ctx->gpr[3] = off;   /* the loop counter is left in r3 */
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum { OBJ_VTABLE = 0x18 };   /* every game object: -> its vtable */

/** 8004F360 PSO3_TFogCtrl_Dtor (35 instructions). Resets the vtable, releases the fog slot and calls the base destructor; frees the object when arg4 > 0. */
void port_TFogCtrl_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TFogCtrl);
        const u32 r = guest_call(ctx, 0x803912D8u, 0x80440000u);
        guest_call(ctx, PSO3_Fog_Enable_800FB95C, r);
        const s32 slot = g_s32(ctx, self + FOGCTRL_SLOT);
        if (slot >= 0 && slot < 4) g_w32(ctx, G_FOG_SLOTS + ((u32)slot << 2), 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8004F518 PSO3_Fog_FreeTable (21 instructions). Runs PSO3_Fog_NopA on each non-null entry of the 4-entry table at 0x80497930. */
void port_Fog_FreeTable(CPUState* ctx) {
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = G_FOG_SLOTS;
    /* walk the 4 fog slots; the guest registers mirror the original loop counters */
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[29] = i;
        ctx->gpr[31] = i * 4;
        const u32 entry = g_u32(ctx, G_FOG_SLOTS + i * 4);
        ctx->gpr[3] = entry;
        /* empty slots are skipped */
        if (entry != 0) ctx->gpr[3] = guest_call(ctx, PSO3_Fog_NopA, entry);
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8007598C PSO3_Scene_GetCurrentSub_Thunk8 (28 instructions). If the current scene sub is not 0xF and the index is in range and not below the table limit, calls PSO3_Global_SetIndexed(index + 1, index >> 21 & 0xFFFF). */
void port_Scene_GetCurrentSub_Thunk8(CPUState* ctx) {
    const u32 value = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = value;
    ctx->gpr[3] = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
    /* only outside the lobby, and only for ids in the valid range (0x10000 .. 0x2010000 exclusive) */
    if (ctx->gpr[3] != SCENE_SUB_LOBBY && (s32)0x10000 < (s32)value && (s32)value < (s32)0x2010000) {
        /* hi = the table index stored in the top bits of the id */
        const u32 hi = (u32)((s32)value >> 21);
        const u32 table = g_u32(ctx, G_STATS_TABLE_DEFAULT_8057C4C0);
        ctx->gpr[3] = table;
        /* the table's limit for this index; ids below the limit are ignored */
        const u32 limit = g_u32(ctx, table + ((hi << 2) & 0x0003FFFCu));
        if (!((s32)limit > (s32)value))
            /* record id + 1 under table index hi */
            ctx->gpr[3] = guest_call(ctx, PSO3_Global_SetIndexed, value + 1, hi & 0xFFFF);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8008E138 PSO3_Object_CtorWithAmbientLight (33 instructions). Constructs the base object, sets its vtable and the global instance, sets the ambient light and clears a 3-word table. */
void port_Object_CtorWithAmbientLight(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Object_CtorThunk15, self);
    g_w32(ctx, self + OBJ_VTABLE, G_VTABLE_OBJECT_WITH_AMBIENT_LIGHT);
    g_w32(ctx, G_AMBIENT_LIGHT_OBJECT, self);
    g_w32(ctx, G_AMBIENT_LIGHT_OBJECT_EXISTS, 1);
    guest_call(ctx, PSO3_Nj_SetLightAmbient_Thunk, self);
    guest_call(ctx, PSO3_Stub_Nop_EP, self);
    guest_call(ctx, PSO3_Stub_Nop_EQ, self);
    for (u32 off = 0; off < 12; off += 4)
        g_w32(ctx, G_GAME_LIGHT_EXTRA_VEC + off, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8008E84C PSO3_LightEntry_ByteSwap (43 instructions). Byte-swaps the 17 words of a light entry in place. */
void port_LightEntry_ByteSwap(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* swap each of the 17 words (offsets 0 .. 0x40) */
    for (u32 off = 0; off <= 0x40; off += 4)
        guest_call(ctx, PSO3_ByteSwap32InPlace, self + off);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8008EAF8 PSO3_TLightObjectBase_Dtor (22 instructions). Sets the vtable, runs the TObject destructor and frees the object when the delete flag (signed 16 bit) is positive; returns this. */
void port_TLightObjectBase_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, G_VTBL_TLIGHT15);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0)
            guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8008F508 PSO3_TLightObject_Dtor (22 instructions). Sets the vtable, calls the base destructor; frees the object when arg4 > 0. */
void port_TLightObject_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, G_VTABLE_TLIGHTOBJECT);
        guest_call(ctx, PSO3_TLightObjectBase_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define FOGMGR_TABLE G_FOGMGR_TABLE   /* u32[]: the TObjFogCollision_Manager instances by index */
enum { FOGMGR_INDEX = 0x28 };      /* u32: this manager's index in the table */

/** 800AF9F4 PSO3_TObjFogCollision_Manager_Dtor (28 instructions). Sets the vtable, clears its table slot, calls the base destructor; frees when arg4 > 0. */
void port_TObjFogCollision_Manager_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjFogCollision_Manager);
        g_w32(ctx, FOGMGR_TABLE + (g_u32(ctx, self + FOGMGR_INDEX) << 2), 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TObjFogCollision_Manager fields (named in readability round 3). */
enum {
    FOGMGR_REQUEST_COUNT = 0x1C,   /* s32 requests pushed this frame */
    FOGMGR_PRIORITY = 0x20,   /* s32 highest request priority this frame */
    FOGMGR_REQUEST_ARG = 0x24,   /* s32 argument of the winning request (0 or not 0) */
    FOGMGR_STATE = 0x2C,   /* s32 state (1 idle, 0 active) */
};

/** 800AFA64 PSO3_TObjFogCollision_Manager_Ctor (30 instructions). Base-constructs the object, sets its vtable and index, registers it in the table at 0x804A1CD0 and defaults its fields. */
void port_TObjFogCollision_Manager_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjFogCollision_Manager);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TOBJFOGCOLLISION_MANAGER));
    g_w32(ctx, self + FOGMGR_INDEX, arg5);
    g_w32(ctx, FOGMGR_TABLE + (g_u32(ctx, self + FOGMGR_INDEX) << 2), self);
    g_w32(ctx, self + FOGMGR_REQUEST_COUNT, 0);
    g_w32(ctx, self + FOGMGR_PRIORITY, 0);
    g_w32(ctx, self + FOGMGR_REQUEST_ARG, 1);
    g_w32(ctx, self + FOGMGR_STATE, 1);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define F32_0_0_BOX CONST_POOL_BELOW(0x6CF0)   /* f32 0.0: the centre's Y offset */
#define F32_50_0 CONST_POOL_BELOW(0x6CE8)      /* f32 50.0: the box half-height */
enum { BOX_CENTER = 0x1C };                    /* collision box: vec3 centre */
enum { STK_BOX_CENTER = 8, STK_BOX_CORNERS = 0x14 };   /* stack: vec3 centre; 8 vec3 corners (0x60 bytes) */

/** 800B0F70 PSO3_CollisionPart_BuildBoxCorners (76 instructions). Builds the 8 corners of a collision box, rotates them about Y and offsets by the box centre; copies them to out if given. */
void port_CollisionPart_BuildBoxCorners(CPUState* ctx) {
    const u32 box = ctx->gpr[5], angle = ctx->gpr[4], out = ctx->gpr[6];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x90);
    ctx->gpr[29] = box;
    ctx->gpr[30] = angle;
    ctx->gpr[28] = out;
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_BOX_CENTER, box + BOX_CENTER);
    const double f1 = g_f32(ctx, F32_0_0_BOX);
    const double f0 = g_f32(ctx, F32_50_0);
    write_f32(ctx, sp + STK_BOX_CENTER + VEC_Y, f1);
    const double f3 = -f0;
    const double f4 = g_f32(ctx, box + 0x10);
    const double f5 = g_f32(ctx, box + 0x0C);
    const double nf4 = -f4;   /* f1 */
    set_fpr(ctx, 1, nf4);                                  /* fneg f1, f4: left in f1 (callees below keep it) */
    const double nf5 = -f5;   /* f2 */
    write_f32(ctx, sp + 0x18, f0);
    write_f32(ctx, sp + 0x14, nf4);
    write_f32(ctx, sp + 0x1C, f5);
    write_f32(ctx, sp + 0x20, nf4);
    write_f32(ctx, sp + 0x24, f0);
    write_f32(ctx, sp + 0x28, nf5);
    write_f32(ctx, sp + 0x2C, f4);
    write_f32(ctx, sp + 0x30, f0);
    write_f32(ctx, sp + 0x34, nf5);
    write_f32(ctx, sp + 0x38, f4);
    write_f32(ctx, sp + 0x3C, f0);
    write_f32(ctx, sp + 0x40, f5);
    write_f32(ctx, sp + 0x44, nf4);
    write_f32(ctx, sp + 0x48, f3);
    write_f32(ctx, sp + 0x4C, f5);
    write_f32(ctx, sp + 0x50, nf4);
    write_f32(ctx, sp + 0x54, f3);
    write_f32(ctx, sp + 0x58, nf5);
    write_f32(ctx, sp + 0x5C, f4);
    write_f32(ctx, sp + 0x60, f3);
    write_f32(ctx, sp + 0x64, nf5);
    write_f32(ctx, sp + 0x68, f4);
    write_f32(ctx, sp + 0x6C, f3);
    write_f32(ctx, sp + 0x70, f5);
    guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, G_NJ_ENVMAP_MATRIX);
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, angle);
    ctx->gpr[29] = 0;
    ctx->gpr[31] = 0;
    while ((s32)ctx->gpr[29] < 8) {
        const u32 p = sp + STK_BOX_CORNERS + ctx->gpr[31];
        ctx->gpr[30] = p;
        guest_call(ctx, PSO3_Nj_CalcVectorCur_80388018, p, p);
        guest_call(ctx, PSO3_Nj_Vec3_Add_80386F6C, p, sp + STK_BOX_CENTER);
        ctx->gpr[29]++;
        ctx->gpr[31] += 0xC;
    }
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    if (out != 0) {
        guest_call(ctx, PSO3_Struct60_CopyRows, out, sp + STK_BOX_CORNERS);
        ctx->gpr[3] = 1;
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x90);
}

/** 800B96B8 PSO3_TObjCardCityDoor_Dtor (22 instructions). If non-null: set vtable, run the base destroy, free the object when arg4 > 0; returns self. */
void port_TObjCardCityDoor_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjCardCityDoor);
        guest_call(ctx, PSO3_TObjCardCityDoor_DestroyBase, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define SE_CITY_WARP 0x40001E05u              /* the warp sound id */
#define CITY_WARP_FLAG G_CITY_WARP_FLAG    /* r13-0x55F0: u16 flag, 1 = a warp was executed */

/** 800B9AD8 PSO3_TObjCityAreaWarp_ExecuteWarp (15 instructions). Plays the warp sound (0x40001E05) and sets the u16 flag at r13-0x55F0 to 1. */
void port_TObjCityAreaWarp_ExecuteWarp(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_SE_Play_80130608, SE_CITY_WARP, 0, 0, 0);
    g_w16(ctx, CITY_WARP_FLAG, 1);
    port_frame_leave(ctx, 0x10);
}

enum { WARP_CONFIRM_WINDOW = 0xB0, WARP_CONFIRM_ARG = 0xB8 };   /* TObjCityAreaWarp: -> the confirm menu window; u16 arg */

/** 800B9CCC PSO3_TObjCityAreaWarp_OpenConfirmWindow (38 instructions). If no window exists yet, builds the one-entry confirm menu window and stores its pointer at +0xB0 and arg4 at +0xB8. */
void port_TObjCityAreaWarp_OpenConfirmWindow(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (g_u32(ctx, self + WARP_CONFIRM_WINDOW) == 0) {
        const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, 0x34);
        g_w32(ctx, self + WARP_CONFIRM_WINDOW, guest_call(ctx, PSO3_TWindowMenu_Create, pos, 1, arg4));
        const u32 text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 1, 0x24);
        guest_call(ctx, PSO3_TWindow_AddItemImpl, g_u32(ctx, self + WARP_CONFIRM_WINDOW), text, 0x0A, 0, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_TWindowBase_SetFlag10, g_u32(ctx, self + WARP_CONFIRM_WINDOW));
        guest_call(ctx, PSO3_TWindowBase_SetFlag40, g_u32(ctx, self + WARP_CONFIRM_WINDOW));
        guest_call(ctx, PSO3_TWindowMenu_FitToEntries, g_u32(ctx, self + WARP_CONFIRM_WINDOW));
        ctx->gpr[3] = guest_call(ctx, PSO3_TWindow_LayoutEntriesScroll, g_u32(ctx, self + WARP_CONFIRM_WINDOW));
        g_w16(ctx, self + WARP_CONFIRM_ARG, arg4);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800BD7A8 PSO3_TObjLight_Dtor (25 instructions). If non-null: set vtable, clear flag bits, run the root-base dtor, free the object when arg4 > 0; returns self. */
void port_TObjLight_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjLight);
        guest_call(ctx, PSO3_Record_AndFlag2, self, 0xFFFFFFFDu);
        guest_call(ctx, PSO3_TObjRootBase_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum { PAD_RECORD_SIZE = 0x50, PAD_BUTTONS = 0x20, PAD_BUTTON_A = 4 };   /* per-slot pad record: the button state at +0x20; button 4 = A */

/** 800C445C PSO3_TObjMapWarp_IsAPressedBySlot (14 instructions). Tests pad button 4 of the 0x50-byte pad record for slot arg4 at 0x804A2918 + slot*0x50 + 0x20. */
void port_TObjMapWarp_IsAPressedBySlot(CPUState* ctx) {
    const u32 self = ctx->gpr[3], slot = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[0] = G_BATTLE_CARD_TABLE;
    ctx->gpr[3] = guest_call(ctx, PSO3_Pad_IsPressed, G_BATTLE_CARD_TABLE + slot * PAD_RECORD_SIZE + PAD_BUTTONS, PAD_BUTTON_A);
    port_frame_leave(ctx, 0x10);
}

#define F32_0_0_PLAYER CONST_POOL_BELOW(0x69B8)   /* f32 0.0 */
#define F32_5_0 CONST_POOL_BELOW(0x6980)          /* f32 5.0 */
enum {                                            /* TObjPlayer */
    PLAYER_STATE = 0x324,        /* s16 state: 1..2 and 3 pick the collision flags, 6 a special case */
    PLAYER_POS = 0x38,           /* vec3 position (copied into the volume) */
    PLAYER_COLL_VOLUME = 0x680,  /* the collision volume block (0x2C bytes) the shared volume is registered from */
    PLAYER_COLL_FLAGS = 0x698,   /* u32 collision flags, chosen by state */
    PLAYER_ENTRY828 = 0x828,     /* entry tested by Get0 (picks the flag variant) */
};

/** 800D9450 PSO3_TObjPlayer_SetupCollisionBody (63 instructions). Fills the collision volume block and picks the collision flags by state, then registers the shared volume. */
void port_TObjPlayer_SetupCollisionBody(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    set_fpr(ctx, 1, g_f32(ctx, F32_0_0_PLAYER));
    set_fpr(ctx, 0, g_f32(ctx, F32_5_0));
    ctx->gpr[31] = self;
    write_f32(ctx, self + PLAYER_COLL_VOLUME, ctx->fpr[1]);
    write_f32(ctx, self + PLAYER_COLL_VOLUME + 4, ctx->fpr[1]);
    write_f32(ctx, self + PLAYER_COLL_VOLUME + 8, ctx->fpr[1]);
    write_f32(ctx, self + PLAYER_COLL_VOLUME + 0xC, ctx->fpr[0]);
    write_f32(ctx, self + PLAYER_COLL_VOLUME + 0x10, ctx->fpr[0]);
    g_w32(ctx, self + PLAYER_COLL_VOLUME + 0x14, 0);
    const s32 state = g_s16(ctx, self + PLAYER_STATE);
    if (state == 3) {
        g_w32(ctx, self + PLAYER_COLL_FLAGS, guest_call(ctx, PSO3_Get0_800121c4, self + PLAYER_ENTRY828) == 0 ? 0x604B : 0x6043);
    } else if (state > 3) {
        if (state == 6) g_w32(ctx, self + PLAYER_COLL_FLAGS, 0x16043);
    } else if (state >= 1) {
        g_w32(ctx, self + PLAYER_COLL_FLAGS, guest_call(ctx, PSO3_Get0_800121c4, self + PLAYER_ENTRY828) == 0 ? 0x200B : 0x2003);
    }
    set_fpr(ctx, 1, g_f32(ctx, self + PLAYER_POS + VEC_X));
    set_fpr(ctx, 0, g_f32(ctx, F32_0_0_PLAYER));
    write_f32(ctx, self + PLAYER_COLL_VOLUME + 0x1C, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, self + PLAYER_POS + VEC_Y));
    write_f32(ctx, self + PLAYER_COLL_VOLUME + 0x20, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, self + PLAYER_POS + VEC_Z));
    write_f32(ctx, self + PLAYER_COLL_VOLUME + 0x24, ctx->fpr[1]);
    write_f32(ctx, self + 0x6A8, ctx->fpr[0]);
    ctx->gpr[3] = guest_call(ctx, PSO3_TObjFieldBase_UseSharedVolume, self, self + PLAYER_COLL_VOLUME);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define CARD_COLLECTION G_CARD_COLL_BUFFER     /* the player's card collection */
enum { CARD_COLLECTION_SIZE = 0x400 };  /* bytes */
enum { GAMEDATA_CARD_COLLECTION = 0x44 };   /* game data: its copy of the collection */

/** 8010C0FC PSO3_CardColl_LoadToGD (20 instructions). Spawns the quest thread if the 54A8 global is set, then copies 0x400 bytes of card collection data into the current game data. */
void port_CardColl_LoadToGD(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    if (guest_call(ctx, PSO3_GetGlobal54A8_8001FAA0) != 0) guest_call(ctx, PSO3_QuestThread_SpawnForTrigger_Thunk);
    const u32 gd = guest_call(ctx, PSO3_GetCurrentGameData, 0);
    if (gd != 0) guest_call(ctx, SDK_memmove, gd + GAMEDATA_CARD_COLLECTION, CARD_COLLECTION, CARD_COLLECTION_SIZE);
    port_frame_leave(ctx, 0x10);
}

/** 8010C3BC PSO3_CardColl_Clear (13 instructions). Zeroes the 0x400-byte card collection at 0x804A6A10, then runs the card remove/return thunk. */
void port_CardColl_Clear(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 r = guest_call(ctx, SDK_memset, CARD_COLLECTION, 0, CARD_COLLECTION_SIZE);
    ctx->gpr[3] = guest_call(ctx, PSO3_Card_RemoveOrReturnByKind_Thunk, r);
    port_frame_leave(ctx, 0x10);
}

#define RADAR_CORE_INSTANCE G_SD_RADAR_TASK   /* r13-0x5438: -> the TRaderMapCore instance (cleared on destruction) */

/** 80112FC8 PSO3_TRaderMapCore_Dtor (24 instructions). Resets the vtable and the global pointer, runs the base dtor and frees the object if the delete flag is positive; returns self. */
void port_TRaderMapCore_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TRaderMapCore);
        g_w32(ctx, RADAR_CORE_INSTANCE, 0);
        guest_call(ctx, PSO3_TObjRootBase_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define RADAR_MODEL SMALL_DATA(-0x5430)           /* r13-0x5430: the radar map model (TBinModel) */

/** 80113240 PSO3_TRaderMapCore_GetMapModel (9 instructions). Returns the BinModel entry for the id stored at SD(-0x5430). */
void port_TRaderMapCore_GetMapModel(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = g_u32(ctx, RADAR_MODEL);
    ctx->gpr[3] = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, ctx->gpr[3]);
    port_frame_leave(ctx, 0x10);
}

#define RADAR_RECORD SMALL_DATA(-0x5450)          /* r13-0x5450: -> the scene-related asset record */
#define RADAR_FIELD_5434 SMALL_DATA(-0x5434)      /* r13-0x5434: cleared on termination */

/** 801132D8 PSO3_SysInit_SceneRel_Term (31 instructions). Releases the scene-related asset record (table entry, radar map, texture, file cache) and clears its globals. */
void port_SysInit_SceneRel_Term(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 r3 = ctx->gpr[3];
    const u32 record = g_u32(ctx, RADAR_RECORD);
    ctx->gpr[31] = record;
    if (record) {
        r3 = guest_call(ctx, PSO3_Scene_GetCurrentSceneObj);
        r3 = guest_call(ctx, PSO3_Table_CopyEntryField, r3, record);
    }
    r3 = guest_call(ctx, PSO3_RadarMap_FreeAssets, r3);
    r3 = g_u32(ctx, RADAR_RECORD);
    if (r3) {
        r3 = g_u32(ctx, r3 + 4);
        if (r3) r3 = guest_call(ctx, PSO3_Nj_ReleaseTexture_803887F4, r3);
    }
    r3 = g_u32(ctx, RADAR_RECORD);
    if (r3) {
        r3 = guest_call(ctx, PSO3_FileCache_ReleaseByOwner, r3);
        g_w32(ctx, RADAR_RECORD, 0);
    }
    g_w32(ctx, RADAR_FIELD_5434, 0);
    ctx->gpr[3] = r3;
    ctx->gpr[0] = 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define RADAR_PVM SMALL_DATA(-0x542C)             /* r13-0x542C: the radar map frame texture file */
#define RADAR_MODEL_NAME G_RADAR_MODEL_NAME              /* the radar model's file name */
#define RADAR_PVM_NAME G_RADAR_PVM_NAME                /* "RaderMapFrame.gvm" */
enum { RADAR_MODEL_SIZE = 0x444 };                /* bytes of the TBinModel */

/** 801134C0 PSO3_RadarMap_LoadAssets (25 instructions). Allocates 0x444 bytes and loads the radar model into it (r13-0x5430), then loads the PVM file (r13-0x542C). */
void port_RadarMap_LoadAssets(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 mem = guest_call(ctx, PSO3_SysAlloc_8002C654, RADAR_MODEL_SIZE);
    u32 model = mem;
    if (mem != 0) model = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, mem, 5, RADAR_MODEL_NAME, 0, 0, 0, 0);
    g_w32(ctx, RADAR_MODEL, model);
    ctx->gpr[3] = guest_call(ctx, PSO3_LoadPvmFileTls, RADAR_PVM_NAME);
    g_w32(ctx, RADAR_PVM, ctx->gpr[3]);
    port_frame_leave(ctx, 0x10);
}

#define SCENE_ID_LIST G_SCENE_ID_LIST   /* u32[8] scene ids 0x17..0x1B, 0x22, 0x23, then -1 */
enum { STK_SCENE_IDS = 8 };         /* stack copy of the id list */

/** 8011B964 PSO3_Scene_GetCurrentSub_Thunk6 (32 instructions). Copies a 32 byte id list from 0x803F0344 to the stack and returns 1 when the current scene sub is in it (list ends at -1), else 0. */
void port_Scene_GetCurrentSub_Thunk6(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* copy the id list (0x17-0x1B, 0x22, 0x23, -1) onto the stack, like the original does */
    for (u32 i = 0; i < 32; i += 4)
        g_w32(ctx, sp + STK_SCENE_IDS + i, g_u32(ctx, SCENE_ID_LIST + i));
    const u32 sub = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
    u32 result = 0;
    /* search the list for the current scene sub; -1 ends it */
    for (u32 off = 0;; off += 4) {
        const u32 entry = g_u32(ctx, sp + STK_SCENE_IDS + off);
        if (entry == 0xFFFFFFFFu) break;
        if (sub == entry) { result = 1; break; }
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x30);
}

/* Map section layout (the anim-script manager bank): sections hold two entry tables */
enum {
    ANIMBANK_SECTIONS = 0x10,        /* -> the first map section */
    ANIMBANK_SECTION_COUNT = 8,      /* s16 */
    MAPSEC_TABLE1 = 0x20, MAPSEC_TABLE2 = 0x24,   /* -> entry tables (0x10 / 0x20 byte entries) */
    MAPSEC_COUNT1 = 0x28, MAPSEC_COUNT2 = 0x2C,   /* s32 entry counts */
    MAPSEC_SIZE = 0x34,
    MAPENT1_SIZE = 0x10, MAPENT1_MESH = 4, MAPENT1_ANIM = 8, MAPENT1_FLAGS = 0xC,       /* first-table entry */
    MAPENT2_SIZE = 0x20, MAPENT2_MESH = 0x14, MAPENT2_ANIM = 0x18, MAPENT2_FLAGS = 0x1C, /* second-table entry */
    MAPENT_FLAG_MESH = 0x20,         /* an IndexedMesh must be built for the entry */
    MAPENT_FLAG_ANIM = 0x40,         /* the entry's anim script frames must be found */
    MESH_OBJECT = 0x14,              /* mesh record: -> the IndexedMesh object built from it */
};

/** 8011E714 PSO3_MapSection_CreateIndexedMesh (152 instructions). For every map section, resolves and allocates an IndexedMesh for each flagged (0x20) entry of both entry tables and clears flags 0x20/0x40 whose lookups fail. */
void port_MapSection_CreateIndexedMesh(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    ctx->gpr[27] = self;
    if (g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR_ON) != 0) {
        u32 bank = g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR);
        ctx->gpr[3] = bank;
        if (bank != 0) {
            u32 section = g_u32(ctx, bank + ANIMBANK_SECTIONS);
            ctx->gpr[31] = section;
            ctx->gpr[30] = 0;
            for (;;) {
                bank = g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR);
                if (!((s32)ctx->gpr[30] < g_s16(ctx, bank + ANIMBANK_SECTION_COUNT))) break;
                /* first table: 0x10-byte entries */
                u32 entry = g_u32(ctx, section + MAPSEC_TABLE1);
                ctx->gpr[29] = entry;
                for (ctx->gpr[28] = 0; (s32)ctx->gpr[28] < g_s32(ctx, section + MAPSEC_COUNT1); ctx->gpr[28]++, entry += MAPENT1_SIZE, ctx->gpr[29] = entry) {
                    if (g_u32(ctx, entry + MAPENT1_FLAGS) & MAPENT_FLAG_MESH) {
                        const u32 mesh = g_u32(ctx, entry + MAPENT1_MESH);
                        ctx->gpr[26] = mesh;
                        if (g_u32(ctx, mesh + MESH_OBJECT) != 0) continue;
                        g_w16(ctx, sp + 0x1C, g_u16(ctx, mesh));
                        if (guest_call(ctx, PSO3_MapSection_FindById, self, sp + 0x1C) == 1) {
                            g_w16(ctx, mesh, g_u16(ctx, sp + 0x1C));
                            g_w16(ctx, mesh + 2, g_u16(ctx, sp + 0x1E));
                            write_f32(ctx, mesh + 4, g_f32(ctx, sp + 0x20));
                            write_f32(ctx, mesh + 8, g_f32(ctx, sp + 0x24));
                            write_f32(ctx, mesh + 0x0C, g_f32(ctx, sp + 0x28));
                            write_f32(ctx, mesh + 0x10, g_f32(ctx, sp + 0x2C));
                            const u32 src = guest_call(ctx, PSO3_GetPtrOrDoubleDeref_8011B92C, self, entry);
                            ctx->gpr[25] = src;
                            u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x14);
                            if (obj) obj = guest_call(ctx, PSO3_IndexedMesh_Ctor, obj, src, g_u16(ctx, mesh + 2));
                            g_w32(ctx, mesh + MESH_OBJECT, obj);
                        } else {
                            g_w32(ctx, entry + MAPENT1_FLAGS, g_u32(ctx, entry + MAPENT1_FLAGS) & ~MAPENT_FLAG_MESH);
                        }
                    }
                    if (g_u32(ctx, entry + MAPENT1_FLAGS) & MAPENT_FLAG_ANIM) {
                        if (guest_call(ctx, PSO3_AnimScript_FindFrames_8011E3E0, self, g_u32(ctx, entry + MAPENT1_ANIM)) == 0)
                            g_w32(ctx, entry + MAPENT1_FLAGS, g_u32(ctx, entry + MAPENT1_FLAGS) & ~MAPENT_FLAG_ANIM);
                    }
                }
                /* second table: 0x20-byte entries */
                entry = g_u32(ctx, section + MAPSEC_TABLE2);
                ctx->gpr[28] = entry;
                for (ctx->gpr[29] = 0; (s32)ctx->gpr[29] < g_s32(ctx, section + MAPSEC_COUNT2); ctx->gpr[29]++, entry += MAPENT2_SIZE, ctx->gpr[28] = entry) {
                    if (g_u32(ctx, entry + MAPENT2_FLAGS) & MAPENT_FLAG_MESH) {
                        const u32 mesh = g_u32(ctx, entry + MAPENT2_MESH);
                        ctx->gpr[25] = mesh;
                        if (g_u32(ctx, mesh + MESH_OBJECT) != 0) continue;
                        g_w16(ctx, sp + 8, g_u16(ctx, mesh));
                        if (guest_call(ctx, PSO3_MapSection_FindById, self, sp + 8) == 1) {
                            g_w16(ctx, mesh, g_u16(ctx, sp + 8));
                            g_w16(ctx, mesh + 2, g_u16(ctx, sp + 0x0A));
                            write_f32(ctx, mesh + 4, g_f32(ctx, sp + 0x0C));
                            write_f32(ctx, mesh + 8, g_f32(ctx, sp + 0x10));
                            write_f32(ctx, mesh + 0x0C, g_f32(ctx, sp + 0x14));
                            write_f32(ctx, mesh + 0x10, g_f32(ctx, sp + 0x18));
                            const u32 src = guest_call(ctx, PSO3_Object_GetIndirect_8011B90C, self, entry);
                            ctx->gpr[26] = src;
                            u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x14);
                            if (obj) obj = guest_call(ctx, PSO3_IndexedMesh_Ctor, obj, src, g_u16(ctx, mesh + 2));
                            g_w32(ctx, mesh + MESH_OBJECT, obj);
                        } else {
                            g_w32(ctx, entry + MAPENT2_FLAGS, g_u32(ctx, entry + MAPENT2_FLAGS) & ~MAPENT_FLAG_MESH);
                        }
                    }
                    if (g_u32(ctx, entry + MAPENT2_FLAGS) & MAPENT_FLAG_ANIM) {
                        if (guest_call(ctx, PSO3_AnimScript_FindFrames_8011E3E0, self, g_u32(ctx, entry + MAPENT2_ANIM)) == 0)
                            g_w32(ctx, entry + MAPENT2_FLAGS, g_u32(ctx, entry + MAPENT2_FLAGS) & ~MAPENT_FLAG_ANIM);
                    }
                }
                ctx->gpr[30]++;
                section += MAPSEC_SIZE;
                ctx->gpr[31] = section;
            }
            ctx->gpr[3] = bank;
        }
    } else {
        ctx->gpr[3] = self;
    }
    ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x50);
}

#define MAPIND_BUFFER SMALL_DATA(-0x5338)   /* r13-0x5338: -> the map-index file buffer */
#define MAPIND_SIZE SMALL_DATA(-0x5334)     /* r13-0x5334: its size */
#define SUFFIX_MAPIND G_SUFFIX_MAPIND           /* "i.bin": appended to the stage name */
enum { MAPIND_SCENE_F_MIN = 0x100 };        /* buffer size cap in scene 0xF */

/** 8011F144 PSO3_MapInd0_Load (49 instructions). Loads the map-index file into a freshly allocated buffer (capped at 0x100 bytes in scene 0xF) and records buffer and size in small data. */
void port_MapInd0_Load(CPUState* ctx) {
    const u32 name = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    g_w32(ctx, MAPIND_BUFFER, 0);
    g_w32(ctx, MAPIND_SIZE, 0);
    guest_call(ctx, PSO3_BuildAssetFileName, sp + 8, name, SUFFIX_MAPIND);
    const u32 size = guest_call(ctx, PSO3_File_GetSize_8004D4B4, sp + 8);
    ctx->gpr[31] = size;
    const u32 minimum = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0xF ? MAPIND_SCENE_F_MIN : 0;
    const u32 want = scene_buffer_want(ctx, (s32)size, minimum);
    if (want) {
        const u32 buf = scene_buffer_alloc(ctx, want);
        g_w32(ctx, MAPIND_BUFFER, buf);
        if (buf != 0) {
            guest_call(ctx, PSO3_File_Read_8004D528, sp + 8, buf);
            g_w32(ctx, MAPIND_SIZE, want);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

#define TREL_DATA SMALL_DATA(-0x5390)       /* r13-0x5390: the loaded t.rel data */
#define TREL_BUFFER SMALL_DATA(-0x5358)     /* r13-0x5358: its buffer */
#define TREL_SIZE SMALL_DATA(-0x5344)       /* r13-0x5344: its size */
#define SUFFIX_TREL G_SUFFIX_T_REL             /* "t.rel" */

/** 8011F3F8 PSO3_StageSub_LoadTRel (31 instructions). Builds the asset file name (r3 = name), and when the file has a size allocates a buffer and loads it into the r13 globals (-0x5390 data, -0x5358 buffer, -0x5344 size). */
void port_StageSub_LoadTRel(CPUState* ctx) {
    const u32 name = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    g_w32(ctx, TREL_DATA, 0);
    g_w32(ctx, TREL_BUFFER, 0);
    g_w32(ctx, TREL_SIZE, 0);
    guest_call(ctx, PSO3_BuildAssetFileName, sp + 8, name, SUFFIX_TREL);
    const u32 size = guest_call(ctx, PSO3_File_GetSize_8004D4B4, sp + 8);
    ctx->gpr[31] = size;
    ctx->gpr[3] = size;
    if ((s32)size > 0) {
        const u32 buf = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, size);
        ctx->gpr[3] = buf;
        g_w32(ctx, TREL_BUFFER, buf);
        if (buf != 0) {
            ctx->gpr[3] = guest_call(ctx, PSO3_File_LoadCached, sp + 8, buf);
            g_w32(ctx, TREL_DATA, ctx->gpr[3]);
            g_w32(ctx, TREL_SIZE, size);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

#define NREL_BUFFER SMALL_DATA(-0x5364)     /* r13-0x5364: the .nrel buffer */
#define NREL_SIZE SMALL_DATA(-0x5350)       /* r13-0x5350: its size */
#define NREL_TYPE SMALL_DATA(-0x5378)       /* r13-0x5378: the type looked up from the file's 4-char tag (-1 none) */
#define SUFFIX_NMREL G_SUFFIX_NMREL            /* "nm.rel": tried first when the mode flag is set */
#define SUFFIX_NREL G_SUFFIX_N_REL             /* "n.rel" */
enum { NREL_SCENE_F_MIN = 0x80000 };        /* minimum buffer size in scene 0xF */

/** 8011F474 PSO3_StageSub_LoadNRel (90 instructions). Resets the stage .nrel globals, builds the asset file name, loads the file into a SysAlloc2 buffer and looks up its 4 character tag in the table at 0x80455540 to set the type global. */
void port_StageSub_LoadNRel(CPUState* ctx) {
    const u32 stage = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[29] = stage;
    const u32 sub = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
    g_w32(ctx, G_GAME_ANIM_SCRIPT_MGR, 0);
    ctx->gpr[31] = sub;
    s32 size = 0;
    ctx->gpr[30] = 0;
    g_w32(ctx, NREL_BUFFER, 0);
    g_w32(ctx, NREL_SIZE, 0);
    g_w32(ctx, NREL_TYPE, 0xFFFFFFFFu);
    if (guest_call(ctx, PSO3_Mode_StubbedModeFlag) == 1) {
        guest_call(ctx, PSO3_BuildAssetFileName, sp + 8, stage, SUFFIX_NMREL);
        size = (s32)guest_call(ctx, PSO3_File_GetSize_8004D4B4, sp + 8);
        ctx->gpr[30] = (u32)size;
    }
    if (size <= 0) {
        guest_call(ctx, PSO3_BuildAssetFileName, sp + 8, stage, SUFFIX_NREL);
        size = (s32)guest_call(ctx, PSO3_File_GetSize_8004D4B4, sp + 8);
        ctx->gpr[30] = (u32)size;
    }
    const u32 want = scene_buffer_want(ctx, size, sub == 0xF ? NREL_SCENE_F_MIN : 0);
    if (want) {
        const u32 buf = scene_buffer_alloc(ctx, want);
        g_w32(ctx, NREL_BUFFER, buf);
        if (buf) {
            const u32 data = guest_call(ctx, PSO3_File_LoadCached, sp + 8, buf);
            g_w32(ctx, G_GAME_ANIM_SCRIPT_MGR, data);
            g_w32(ctx, NREL_SIZE, want);
        }
    }
    if (g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR) != 0) {
        u32 entry = G_RENDER_TABLE;
        ctx->gpr[30] = entry;
        for (;;) {
            const u32 name = g_u32(ctx, entry);
            if (name == 0) break;
            if (guest_call(ctx, SDK_strncmp, g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR), name, 4) == 0) {
                g_w32(ctx, NREL_TYPE, g_u32(ctx, entry + 4));
                break;
            }
            entry += 8;
            ctx->gpr[30] = entry;
        }
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

#define MOTION_MODEL G_MOTION_MODEL       /* r13-0x530C: -> the scene motion TBinModel */
#define MOTION_DONE G_MOTION_DONE        /* r13-0x79B0: set to 1 on termination */
#define MOTION_FIELD_5310 SMALL_DATA(-0x5310)  /* r13-0x5310: cleared on termination */

/** 8011FB3C PSO3_SysInit_SceneMotion_Term (18 instructions). Sets a done flag, releases the TBinModel in the motion global (if any) and clears the motion globals. */
void port_SysInit_SceneMotion_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 model = g_u32(ctx, MOTION_MODEL);
    g_w32(ctx, MOTION_DONE, 1);
    ctx->gpr[3] = model;
    if (model) {
        guest_call(ctx, PSO3_TBinModel_Release, model, 1);
        g_w32(ctx, MOTION_MODEL, 0);
    }
    g_w32(ctx, MOTION_FIELD_5310, 0);
    port_frame_leave(ctx, 0x10);
}

#define AREA_PENDING SMALL_DATA(-0x79A8)   /* r13-0x79A8: s32 the pending area id (-1 = none) */

/** 8011FE74 PSO3_Area_SetCurrent_Thunk (13 instructions). If a pending area id (not -1) is stored, applies it with PSO3_Area_SetCurrent and resets the pending id to -1. */
void port_Area_SetCurrent_Thunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 pending = g_u32(ctx, AREA_PENDING);
    ctx->gpr[3] = pending;
    if ((s32)pending != -1) {
        guest_call(ctx, PSO3_Area_SetCurrent, pending);
        g_w32(ctx, AREA_PENDING, 0xFFFFFFFFu);
    }
    port_frame_leave(ctx, 0x10);
}

#define AREA_CURRENT SMALL_DATA(-0x52F8)       /* r13-0x52F8: the current area id */
#define AREA_STATE_BLOCK G_AREA_STATE_BLOCK           /* the area-state block, rebuilt on every area change */
#define AREA_STATE_TEMPLATE G_AREA_STATE_TEMPLATE        /* its template: 0x12 words copied to every 0xC bytes */
enum { AREA_STATE_SIZE = 0xD8, AREA_STATE_STRIDE = 0xC };
enum {
    AREASTATE_MODE = 4,          /* 0/1/2 from the story side word */
    AREASTATE_SCENE_F = 8,       /* 1 when the current scene is 0xF */
    AREASTATE_BATTLE = 0xC,      /* 1 */
    AREASTATE_STAGE = 0x10,      /* battle stage: the current scene id + 1 */
    AREASTATE_FIELD_14 = 0x14,   /* cleared in a battle stage */
};

/** 8011FEC8 PSO3_Area_SetCurrent (88 instructions). Stores the area id, rebuilds the 0xD8 byte area-state block at 0x804A7D38 from a template at 0x803F0764 and sets its mode/scene/battle fields. */
void port_Area_SetCurrent(CPUState* ctx) {
    const u32 area = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x50);
    const u32 base = AREA_STATE_BLOCK;
    g_w32(ctx, AREA_CURRENT, area);
    for (u32 i = 0; i < 72; i += 4)
        g_w32(ctx, sp + 8 + i, g_u32(ctx, AREA_STATE_TEMPLATE + i));
    guest_call(ctx, SDK_memset, base, 0, AREA_STATE_SIZE);
    for (u32 i = 0; i < 0x12; i++)
        g_w32(ctx, base + i * AREA_STATE_STRIDE, g_u32(ctx, sp + 8 + i * 4));
    const s32 mode = (s32)g_u32(ctx, G_STORY_SIDE_WORD);
    if (mode == 1) g_w32(ctx, base + AREASTATE_MODE, 1);
    else if (mode > 1) g_w32(ctx, base + AREASTATE_MODE, 2);
    else if (mode >= 0) g_w32(ctx, base + AREASTATE_MODE, 0);
    else g_w32(ctx, base + AREASTATE_MODE, 2);
    if (guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8) == 0xF) g_w32(ctx, base + AREASTATE_SCENE_F, 1);
    else g_w32(ctx, base + AREASTATE_SCENE_F, 0);
    if (guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4) != 0) {
        g_w32(ctx, base + AREASTATE_BATTLE, 1);
        const u32 id = guest_call(ctx, PSO3_Scene_GetCurrentId_802304C4);
        g_w32(ctx, base + AREASTATE_STAGE, id + 1);
        g_w32(ctx, base + AREASTATE_FIELD_14, 0);
    } else {
        g_w32(ctx, base + AREASTATE_BATTLE, 1);
    }
    ctx->gpr[3] = base;                                 /* both paths leave r3 = 0x804A7D38 */
    port_frame_leave(ctx, 0x50);
}

/** 80120028 PSO3_Area_ResetToDefault (11 instructions). Sets the current area to 0 and resets the saved area index to -1. */
void port_Area_ResetToDefault(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Area_SetCurrent, 0);
    g_w32(ctx, AREA_PENDING, 0xFFFFFFFFu);
    port_frame_leave(ctx, 0x10);
}

/** 80120150 PSO3_Area_ResetToDefault_ThunkB (8 instructions). Tail-forwards to PSO3_Area_ResetToDefault. */
void port_Area_ResetToDefault_ThunkB(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Area_ResetToDefault, arg3);
    port_frame_leave(ctx, 0x10);
}

/** 8012025C PSO3_Scene_GetCurrentSub_Thunk12 (9 instructions). Calls PSO3_List_DestroyChain with the current scene sub. */
void port_Scene_GetCurrentSub_Thunk12(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 sub = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
    guest_call(ctx, PSO3_List_DestroyChain, sub);
    port_frame_leave(ctx, 0x10);
}

/** 801202FC PSO3_Scene_GetCurrentSub_Thunk11 (9 instructions). Passes the current scene sub-id to the init-aborted check and returns its result. */
void port_Scene_GetCurrentSub_Thunk11(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 sub = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
    ctx->gpr[3] = guest_call(ctx, PSO3_SceneInit_IsAborted_Thunk2, sub);
    port_frame_leave(ctx, 0x10);
}

enum { AREATRANS_TO = 4, AREATRANS_FLAGS = 0x20 };   /* area transition: u32 from area at +0, to area, flags (bit 0 set = direction 2) */

/** 80132444 PSO3_AreaTransition_GetDirection (47 instructions). Returns 4 when from-area > 0x11, 2 when flag bit 0 at +0x20 is set, special-cases area 0xD to 1/0, else 1 if to >= from, otherwise 0. */
void port_AreaTransition_GetDirection(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 result;
    if ((s32)g_u32(ctx, self) > 0x11) {
        result = 4;
    } else if (g_u32(ctx, self + AREATRANS_FLAGS) & 1) {
        result = 2;
    } else {
        bool generic = true;
        if (guest_call(ctx, PSO3_Area_GetCurrent) == 0) {
            if ((s32)guest_call(ctx, PSO3_Area_Lookup, g_u32(ctx, self)) == 0xD) {
                const s32 to = (s32)guest_call(ctx, PSO3_Area_Lookup, g_u32(ctx, self + AREATRANS_TO));
                result = (to < 0xB && to >= 8) ? 1 : 0;
                generic = false;
            }
        }
        if (generic) {
            const s32 from = (s32)g_u32(ctx, self);
            const s32 diff = (s32)g_u32(ctx, self + AREATRANS_TO) - from;
            result = diff >= 0 ? 1 : 0;
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define F32_NEG_1_0 CONST_POOL_BELOW(0x57A0)   /* f32 -1.0 */
enum { CHARAMAKE_LIGHT_ANGLE_A = 0x1C, CHARAMAKE_LIGHT_ANGLE_B = 0x20 };   /* TCharaMaking: the two light angles */

/** 8018703C PSO3_TCharaMaking_UpdateLightDir (35 instructions). Computes the light direction (sin/cos of the two angles at +0x1C / +0x20) into the scene light direction at 0x8049AAC0. */
void port_TCharaMaking_UpdateLightDir(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const f64 s0 = ctx->fpr[31], s1 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 vec = G_GAME_LIGHT_PARAMS;                                   /* lis -0x7fb6; addi -0x5540: the scene light */
    port_save_fpr(ctx, sp + 0x10, 31);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Nj_Sin_80384780, g_u32(ctx, self + CHARAMAKE_LIGHT_ANGLE_A));              /* Nj_Sin */
    write_f32(ctx, vec + VEC_Y, (float)(g_f32(ctx, F32_NEG_1_0) * ctx->fpr[1]));
    guest_call(ctx, PSO3_Nj_Cos_8038479C, g_u32(ctx, self + CHARAMAKE_LIGHT_ANGLE_A));              /* Nj_Cos */
    set_fpr(ctx, 31, ctx->fpr[1]);
    const f64 cosA = ctx->fpr[31];
    guest_call(ctx, PSO3_Nj_Sin_80384780, g_u32(ctx, self + CHARAMAKE_LIGHT_ANGLE_B));
    write_f32(ctx, vec, (float)(cosA * ctx->fpr[1]));
    guest_call(ctx, PSO3_Nj_Cos_8038479C, g_u32(ctx, self + CHARAMAKE_LIGHT_ANGLE_B));
    write_f32(ctx, vec + VEC_Z, (float)(cosA * ctx->fpr[1]));
    ctx->gpr[3] = vec;
    ctx->fpr[31] = s0; ctx->ps1[31] = (f64)(f32)s1;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80189524 PSO3_Scene05_CharacterLoad_Tick (36 instructions). Per-frame tick: viewport, pad/input, object list update/draw/present, file server, sound, memcard, disc error check (returns to saved scene), loader idle check (requests scene 0), frame end. */
void port_Scene05_CharacterLoad_Tick(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* viewport, then input */
    guest_call(ctx, PSO3_Nj_ApplyViewport_8038B558);
    guest_call(ctx, PSO3_Pad_Update_800C97E8);
    guest_call(ctx, PSO3_Input_UpdateFrame_800C9790);
    /* object list: pre-update, update, draw, present */
    guest_call(ctx, PSO3_ObjList_PreUpdate_Stub_80133498, G_GAME_SPECIALCAM_OBJ);
    guest_call(ctx, PSO3_Task_UpdateWithLayerMask_80133E70, G_GAME_SPECIALCAM_OBJ);
    guest_call(ctx, PSO3_ObjList_Draw_80133834, G_GAME_SPECIALCAM_OBJ);
    guest_call(ctx, PSO3_ObjList_Present_80133440, G_GAME_SPECIALCAM_OBJ);
    /* background services: file server, sound, memory card */
    guest_call(ctx, PSO3_FileServer_AsyncReadUpdate_8004DBB0);
    guest_call(ctx, PSO3_Sound_FrameUpdate_80130860);
    guest_call(ctx, PSO3_MemCard_OpStateMachine_8011A13C);
    guest_call(ctx, PSO3_Stub_Nop_AV_801BE3E0);
    /* a disc error sends the game back to the saved scene */
    if ((s8)guest_call(ctx, PSO3_Disc_PollError_800C96DC) != 0)
        guest_call(ctx, PSO3_Scene_ReturnToSaved);
    /* once the loader is idle, request scene 0 */
    if (guest_call(ctx, PSO3_Loader_WaitIdleThenIsReady_8004D418) != 0)
        guest_call(ctx, PSO3_Scene_Request_8000EA98, 0);
    /* end of frame */
    guest_call(ctx, PSO3_Frame_End_800FC81C);
    port_frame_leave(ctx, 0x10);
}

/** 80191C70 PSO3_Scene_IsSpecialCameraArea (52 instructions). True when the scene sub is 0x1C/0x1D/0x20/0x1F, or in a battle stage with sub 1 and area state 8, 0xB or 0xC. */
void port_Scene_IsSpecialCameraArea(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 result = 0;
    /* scenes 0x1C, 0x1D, 0x20 and 0x1F always use the special camera */
    if (guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0x1C) result = 1;
    else if (guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0x1D) result = 1;
    else if (guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0x20) result = 1;
    else if (guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0x1F) result = 1;
    /* in a battle stage with scene sub 1, area state 8, 0xB or 0xC */
    else if (guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4) && guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 1 &&
             guest_call(ctx, PSO3_AreaState_Get0, 1) == 8) result = 1;
    else if (guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4) && guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 1 &&
             guest_call(ctx, PSO3_AreaState_Get0, 1) == 0x0B) result = 1;
    else if (guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4) && guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 1 &&
             guest_call(ctx, PSO3_AreaState_Get0, 1) == 0x0C) result = 1;
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x10);
}

/** 802860CC PSO3_TCardMapData_SubDtorThunk (2 instructions). Tail-calls TCardMapData_Dtor with this - 0x5A18. */
void port_TCardMapData_SubDtorThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    /* this points at a secondary base inside the object: step back 0x5A18 to the TCardMapData start */
    ctx->gpr[3] = guest_call(ctx, PSO3_TCardMapData_Dtor, self - 0x5A18u, arg4);
}

enum { FIELD28_INNER = 0x1C };   /* -> the inner object whose Field28 bit 1 is tested */

/** 802FB73C PSO3_Field28_Bit1_Thunk4 (16 instructions). Returns 1 when the object at +0x1C exists and its Field28_Bit1 test is nonzero, else 0. */
void port_Field28_Bit1_Thunk4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 inner = g_u32(ctx, self + FIELD28_INNER);
    /* 1 only if the inner object exists and its bit test is nonzero */
    ctx->gpr[3] = inner && guest_call(ctx, PSO3_Field28_Bit1_8024F884, inner) ? 1 : 0;
    port_frame_leave(ctx, 0x10);
}
