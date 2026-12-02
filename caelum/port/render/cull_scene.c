/* cull_scene.c - readable ports of the scene's room / visibility culling and of TScene's render entry.
 *
 * HOW VISIBILITY IS DECIDED (game terms; read this before modding the camera or going widescreen)
 * ------------------------------------------------------------------------------------------------
 * The scene owns a list of "sections" (rooms / map pieces), reached through the pointer at r13-0x5394
 * (a record manager: s16 count at +8, array of 0x34-byte section records at +0x10).  Every frame
 * TScene_CullVisibleObjects decides, for each section, whether it is inside the camera's view and
 * writes the answer into the section's flag word (+0x30, bit 0x10000 = VISIBLE).  The renderer
 * later only draws sections whose VISIBLE bit is set.  The count of visible sections goes to this+0x1C.
 *
 * Inputs it reads
 *   camera object (pointer at r13-0x5DB8):
 *       +0x178 f32  camera world X          +0x180 f32  camera world Z   (Y is ignored: the test is 2-D, on the ground plane)
 *       +0x194 s32  camera yaw (Ninja angle, 0x10000 = 360 degrees): turns the reference vector (0,0,-1) into the camera forward vector
 *       +0x19C s32  the "side" angle of the view-cone test: the half-width of the view cone as a yaw offset.  The two cone
 *                   edges are the forward vector turned by +angle and by -angle.  A WIDESCREEN mod must grow this angle
 *                   (and the 0.5 dot-product threshold below) with the aspect ratio, or sections at the screen edge pop out.
 *   section record: +0x04 / +0x08 / +0x0C  centre X / Y / Z      +0x1C  bounding radius
 *                   +0x20 / +0x28  parts array (0x10-byte entries) and count
 *                   +0x24 / +0x2C  models array (0x20-byte entries) and count
 *   statics in r13 small data: near margin (r13-0x532C), far distance (r13-0x5324), extra margin (r13-0x531C, 80.0).
 *       Normal screen: near margin 600.0 and far distance = the section manager's +0x0C.  Split screen: 480.0 / 500.0.
 *       (Their first-call initial values 520.0 / 800.0 / 80.0 only matter until the first pass that has a scene.)
 *
 * Test for one section (in this order):
 *   1. a section with flag 0x80000 is not tested here: TScene_SceneObjList_UpdateVisibleFlags decides (it has its own list).
 *   2. d2 = (sec.X - cam.X)^2 + (sec.Z - cam.Z)^2 (ground plane) against the section radius:
 *        d2 <  radius^2                    -> INSIDE the bounding circle: visible
 *   3.   d2 >  farDistance^2               -> too far: NOT visible
 *   4. otherwise u = normalised (section - camera), dot = u . camForward:
 *        dot <  0.0                        -> behind the camera: NOT visible
 *        dot >= 0.5                        -> well inside the forward cone (about +-60 degrees): visible
 *        0.0 <= dot < 0.5                  -> near the cone edge: build camForward turned by +angle, and by -angle
 *                                             (angle = camera +0x19C) and ask TCamera_IsPointVisible whether the section
 *                                             centre with its radius lies on the visible side of either edge; visible if
 *                                             either edge says yes.
 *   Only bit 0x10000 of the section flags (+0x30) is set or cleared.
 *
 * Second pass: every section with flag 0x100000 ("parts are culled one by one") has each part (0x10-byte entry) and
 * each model (0x20-byte entry) tested: a world point = section centre + the entry's offset (a part additionally adds its
 * parent node's offset) is projected through the Ninja matrix by Nj_CalcPoint_Thunk3, which accepts it when it is in
 * front of the camera within (near margin + extra margin).  The answer sets/clears bit 0x10000 of the entry's flags
 * (+0x0C of a part, +0x1C of a model).
 */
#include "port.h"

/* ---- addresses ---- */
static const u32 K_R2 = G_QOPC_R2;                          /* float constant pool (r2) */
static const u32 K_SceneRecords    = 0x80581F20u - 0x5394u;   /* r13-0x5394: u32 -> section list manager (0 = no scene) */
static const u32 K_Camera          = 0x80581F20u - 0x5DB8u;   /* r13-0x5DB8: u32 -> camera object */
static const u32 K_NearMargin      = 0x80581F20u - 0x532Cu;   /* r13-0x532C: f32 near visibility distance (600.0 / split screen 480.0) */
static const u32 K_NearMarginInit  = 0x80581F20u - 0x5328u;   /* r13-0x5328: s8  "static initialised" flag of K_NearMargin */
static const u32 K_FarDist         = 0x80581F20u - 0x5324u;   /* r13-0x5324: f32 far cull distance (manager +0x0C / split screen 500.0) */
static const u32 K_FarDistInit     = 0x80581F20u - 0x5320u;   /* r13-0x5320: s8  flag of K_FarDist */
static const u32 K_ExtraMargin     = 0x80581F20u - 0x531Cu;   /* r13-0x531C: f32 extra margin added to the near distance (80.0) */
static const u32 K_ExtraMarginInit = 0x80581F20u - 0x5318u;   /* r13-0x5318: s8  flag of K_ExtraMargin */
static const u32 K_RefVector       = G_REF_VECTOR;             /* 3 x f32 reference direction (0, 0, -1) */
static const u32 K_NjMatrixSrc     = G_NJ_ENVMAP_MATRIX;             /* matrix given to PushMatrixFrom (lis -0x7fac; addi -0x2cc0) */

static const u32 K_SplitScreen_IsActive            = PSO3_SplitScreen_IsActive_800C64F0;
static const u32 K_Nj_PushMatrixFrom               = PSO3_Nj_PushMatrixFrom_80387E78;
static const u32 K_Nj_RotateY                      = PSO3_Nj_RotateY_80387898;
static const u32 K_Nj_CalcVector                   = PSO3_Nj_CalcVector_80387438;
static const u32 K_Nj_Vec3_Normalize               = PSO3_Nj_Vec3_Normalize;
static const u32 K_Nj_PopMatrix                    = PSO3_Nj_PopMatrix_80388200;
static const u32 K_Nj_PopMatrixN                   = PSO3_Nj_PopMatrixN_80387EE0;
static const u32 K_Nj_Vec3_Dot                     = PSO3_Nj_Vec3_Dot_80387044;
static const u32 K_SceneObjList_UpdateVisibleFlags = PSO3_SceneObjList_UpdateVisibleFlags;
static const u32 K_Camera_IsPointVisible           = PSO3_Camera_IsPointVisible;
static const u32 K_GetPtrOrDoubleDeref             = PSO3_GetPtrOrDoubleDeref_8011B92C;
static const u32 K_Object_GetIndirect              = PSO3_Object_GetIndirect_8011B90C;
static const u32 K_Nj_CalcPoint_Thunk3             = PSO3_Nj_CalcPoint_Thunk3;

/* ---- section list manager (r13-0x5394) ---- */
enum { REC_COUNT = 0x08,     /* s16: number of section records */
       REC_ARRAY = 0x10,     /* u32: -> array of section records */
       REC_FARDIST = 0x0C }; /* f32: far cull distance of the normal-screen view */
/* ---- one section record (0x34 bytes) ---- */
enum { SEC_X = 0x04, SEC_Y = 0x08, SEC_Z = 0x0C,   /* f32 centre */
       SEC_RADIUS = 0x1C,                          /* f32 bounding radius */
       SEC_PARTS = 0x20,   SEC_PARTS_N = 0x28,     /* u32 -> parts (0x10 bytes each); s32 count */
       SEC_MODELS = 0x24,  SEC_MODELS_N = 0x2C,    /* u32 -> models (0x20 bytes each); s32 count */
       SEC_FLAGS = 0x30,                           /* u32 flag word */
       SEC_STRIDE = 0x34 };
enum { SECF_VISIBLE = 0x00010000,        /* set = drawn this frame (also used in part / model flags) */
       SECF_OWN_LIST = 0x00080000,       /* visibility comes from TScene_SceneObjList_UpdateVisibleFlags */
       SECF_PARTS_TESTED = 0x00100000 }; /* parts / models are culled one by one (second pass) */
enum { PART_FLAGS = 0x0C, PART_STRIDE = 0x10,        /* part entry: +0 node reference, +0x0C flags */
       MODEL_FLAGS = 0x1C, MODEL_STRIDE = 0x20 };    /* model entry: +0 node reference, +0x1C flags */
/* a node (what GetPtrOrDoubleDeref / GetIndirect return) */
enum { NODE_OFFS_X = 0x08, NODE_OFFS_Y = 0x0C, NODE_OFFS_Z = 0x10,   /* f32 offset from the section centre */
       NODE_PARENT = 0x04 };                                         /* u32 -> parent whose f32 +0x14/+0x18/+0x1C are added (parts only) */
enum { PARENT_X = 0x14, PARENT_Y = 0x18, PARENT_Z = 0x1C };
/* camera object */
enum { CAM_X = 0x178, CAM_Z = 0x180, CAM_YAW = 0x194, CAM_SIDE_ANGLE = 0x19C };
/* the scene object (r3 = this): +0x1C = number of visible sections this frame */
enum { SCENE_VISIBLE_COUNT = 0x1C };

/* float constant pool offsets (r2 - offset) used here */
enum { POOL_NEAR_INIT = 0x6640,     /* f32 520.0: first-call value of the near margin */
       POOL_FAR_INIT = 0x663C,      /* f32 800.0: first-call value of the far distance */
       POOL_EXTRA_INIT = 0x6638,    /* f32 80.0: extra margin (also its first-call value) */
       POOL_NEAR_SPLIT = 0x6634,    /* f32 480.0: near margin in split screen */
       POOL_FAR_SPLIT = 0x6630,     /* f32 500.0: far distance in split screen */
       POOL_NEAR_NORMAL = 0x662C,   /* f32 600.0: near margin on a normal screen */
       POOL_CONE_DOT = 0x6628,      /* f32 0.5: dot product above which a section is surely inside the cone */
       POOL_ZERO = 0x6650,          /* f32 0.0 */
       POOL_CALC_ARG2 = 0x6648 };   /* f32 100.0: second float argument of Nj_CalcPoint_Thunk3 */

static f32 r2f(CPUState* ctx, u32 off_neg) { return g_f32(ctx, K_R2 - off_neg); }   /* the constant at r2 - off_neg */
static void wf32(CPUState* ctx, u32 a, f32 v) { union { f32 f; u32 u; } x; x.f = v; g_w32(ctx, a, x.u); }
static void setf(CPUState* ctx, int r, f32 v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }

/* a side vector for the cone-edge test: `in` (the camera forward vector) turned by `angle`, normalised, into `out` */
static void turned_vector(CPUState* ctx, u32 angle, u32 in, u32 out) {
    guest_call(ctx, K_Nj_PushMatrixFrom, K_NjMatrixSrc);
    guest_call(ctx, K_Nj_RotateY, 0, angle);
    guest_call(ctx, K_Nj_CalcVector, 0, in, out);
    guest_call(ctx, K_Nj_Vec3_Normalize, out);
    guest_call(ctx, K_Nj_PopMatrixN, 1);
}

/* set or clear the VISIBLE bit of the flag word at `addr` */
static void set_visible(CPUState* ctx, u32 addr, int visible) {
    const u32 f = g_u32(ctx, addr);
    g_w32(ctx, addr, visible ? (f | SECF_VISIBLE) : (f & ~(u32)SECF_VISIBLE));
}

/* ------------------------------------------------------------------------------------------------
 * 0x8011CCCC PSO3_TScene_CullVisibleObjects (316 instr)
 * Marks which scene sections (and, for sections flagged 0x100000, which of their parts / models) are
 * visible this frame - see the file header.  r3 = TScene this (this+0x1C receives the visible-section
 * count).  No return value.  Host-side effects: none (Ninja matrix stack push/pop only).
 * ------------------------------------------------------------------------------------------------ */
void port_TScene_CullVisibleObjects_cull_scene(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x60);
    /* frame: sp+8 world point (3 f32); sp+0x14 section position (x, 0, z); sp+0x20 side / reference vector;
     * sp+0x2C section-minus-camera vector; sp+0x38 camera forward vector */
    enum { L_POINT = 0x08, L_POS = 0x14, L_SIDE = 0x20, L_DELTA = 0x2C, L_FWD = 0x38 };

    /* one-time initialisation of the original's function-local statics */
    if ((s32)(s8)g_u8(ctx, K_NearMarginInit) == 0)  { wf32(ctx, K_NearMargin, r2f(ctx, POOL_NEAR_INIT));  g_w8(ctx, K_NearMarginInit, 1); }   /* 520.0 */
    if ((s32)(s8)g_u8(ctx, K_FarDistInit) == 0)     { wf32(ctx, K_FarDist, r2f(ctx, POOL_FAR_INIT));     g_w8(ctx, K_FarDistInit, 1); }      /* 800.0 */
    if ((s32)(s8)g_u8(ctx, K_ExtraMarginInit) == 0) { wf32(ctx, K_ExtraMargin, r2f(ctx, POOL_EXTRA_INIT)); g_w8(ctx, K_ExtraMarginInit, 1); }  /* 80.0 */

    /* copy the reference vector (0,0,-1) into the side-vector slot */
    g_w32(ctx, sp + L_SIDE,     g_u32(ctx, K_RefVector));
    g_w32(ctx, sp + L_SIDE + 4, g_u32(ctx, K_RefVector + 4));
    g_w32(ctx, sp + L_SIDE + 8, g_u32(ctx, K_RefVector + 8));

    if (g_u32(ctx, K_SceneRecords) != 0) {
        /* near / far distances: split screen uses fixed small values, normal screen the manager's far distance */
        if (guest_call(ctx, K_SplitScreen_IsActive) != 0) {
            wf32(ctx, K_NearMargin, r2f(ctx, POOL_NEAR_SPLIT));   /* 480.0 */
            wf32(ctx, K_FarDist,    r2f(ctx, POOL_FAR_SPLIT));   /* 500.0 */
        } else {
            wf32(ctx, K_NearMargin, r2f(ctx, POOL_NEAR_NORMAL));   /* 600.0 */
            wf32(ctx, K_FarDist, g_f32(ctx, g_u32(ctx, K_SceneRecords) + REC_FARDIST));
        }
        g_w32(ctx, self + SCENE_VISIBLE_COUNT, 0);

        /* camera forward vector = reference vector turned by the camera yaw, normalised -> sp+0x38 */
        guest_call(ctx, K_Nj_PushMatrixFrom, K_NjMatrixSrc);
        guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, g_u32(ctx, K_Camera) + CAM_YAW));
        guest_call(ctx, K_Nj_CalcVector, 0, sp + L_SIDE, sp + L_FWD);
        guest_call(ctx, K_Nj_Vec3_Normalize, sp + L_FWD);
        guest_call(ctx, K_Nj_PopMatrix);

        /* ---- pass 1: sections (flags +0x30 get the VISIBLE bit; visible ones are counted in this+0x1C) ---- */
        u32 sec = g_u32(ctx, g_u32(ctx, K_SceneRecords) + REC_ARRAY);
        for (s32 i = 0; i < g_s16(ctx, g_u32(ctx, K_SceneRecords) + REC_COUNT); i++, sec += SEC_STRIDE) {
            const u32 flags = g_u32(ctx, sec + SEC_FLAGS);
            if (flags & SECF_OWN_LIST) {
                guest_call(ctx, K_SceneObjList_UpdateVisibleFlags, self, sec);
                continue;
            }
            const f32 zero = r2f(ctx, POOL_ZERO);                                   /* 0.0 */
            const f32 secx = g_f32(ctx, sec + SEC_X), secz = g_f32(ctx, sec + SEC_Z);
            wf32(ctx, sp + L_POS, secx); wf32(ctx, sp + L_POS + 4, zero); wf32(ctx, sp + L_POS + 8, secz);
            const u32 cam = g_u32(ctx, K_Camera);
            const f32 dy2 = (f32)(zero * zero);
            const f32 dx = (f32)(secx - g_f32(ctx, cam + CAM_X));
            wf32(ctx, sp + L_DELTA + 4, zero);
            wf32(ctx, sp + L_DELTA, dx);
            const f32 dx2 = (f32)(dx * dx);
            const f32 dz = (f32)(secz - g_f32(ctx, cam + CAM_Z));
            wf32(ctx, sp + L_DELTA + 8, dz);
            const f32 dz2 = (f32)(dz * dz);
            const f32 radius = g_f32(ctx, sec + SEC_RADIUS);
            const f32 d2 = (f32)(dz2 + (f32)(dx2 + dy2));                        /* squared ground distance */
            if (d2 < (f32)(radius * radius)) {                                   /* inside the bounding circle: visible */
                g_w32(ctx, sec + SEC_FLAGS, flags | SECF_VISIBLE);
                g_w32(ctx, self + SCENE_VISIBLE_COUNT, g_u32(ctx, self + SCENE_VISIBLE_COUNT) + 1);
                continue;
            }
            const f32 far_d = g_f32(ctx, K_FarDist);
            if (d2 > (f32)(far_d * far_d)) {                                     /* beyond the far distance */
                g_w32(ctx, sec + SEC_FLAGS, flags & ~(u32)SECF_VISIBLE);
                continue;
            }
            guest_call(ctx, K_Nj_Vec3_Normalize, sp + L_DELTA);
            guest_call(ctx, K_Nj_Vec3_Dot, sp + L_FWD, sp + L_DELTA);
            const f32 dot = (f32)ctx->fpr[1];
            if (dot < zero) {                                                    /* behind the camera */
                set_visible(ctx, sec + SEC_FLAGS, 0);
                continue;
            }
            /* dot >= 0 here (a NaN dot also lands in the "visible" branch, as in the original) */
            if (!(dot >= zero) || !(dot < r2f(ctx, POOL_CONE_DOT))) {                   /* dot >= 0.5: well inside the cone */
                set_visible(ctx, sec + SEC_FLAGS, 1);
                g_w32(ctx, self + SCENE_VISIBLE_COUNT, g_u32(ctx, self + SCENE_VISIBLE_COUNT) + 1);
                continue;
            }
            /* near the cone edge: the +angle edge, then the -angle edge */
            int vis;
            turned_vector(ctx, g_u32(ctx, g_u32(ctx, K_Camera) + CAM_SIDE_ANGLE), sp + L_FWD, sp + L_SIDE);
            setf(ctx, 1, g_f32(ctx, sec + SEC_RADIUS));
            vis = guest_call(ctx, K_Camera_IsPointVisible, self, sp + L_POS, sp + L_DELTA, sp + L_SIDE) != 0;
            if (!vis) {
                turned_vector(ctx, 0u - g_u32(ctx, g_u32(ctx, K_Camera) + CAM_SIDE_ANGLE), sp + L_FWD, sp + L_SIDE);
                setf(ctx, 1, g_f32(ctx, sec + SEC_RADIUS));
                vis = guest_call(ctx, K_Camera_IsPointVisible, self, sp + L_POS, sp + L_DELTA, sp + L_SIDE) != 0;
            }
            set_visible(ctx, sec + SEC_FLAGS, vis);
            if (vis) g_w32(ctx, self + SCENE_VISIBLE_COUNT, g_u32(ctx, self + SCENE_VISIBLE_COUNT) + 1);
        }

        /* ---- pass 2: parts and models of the sections flagged 0x100000 ---- */
        sec = g_u32(ctx, g_u32(ctx, K_SceneRecords) + REC_ARRAY);
        for (s32 i = 0; i < g_s16(ctx, g_u32(ctx, K_SceneRecords) + REC_COUNT); i++, sec += SEC_STRIDE) {
            if (!(g_u32(ctx, sec + SEC_FLAGS) & SECF_PARTS_TESTED)) continue;
            u32 part = g_u32(ctx, sec + SEC_PARTS);
            for (s32 j = 0; j < g_s32(ctx, sec + SEC_PARTS_N); j++, part += PART_STRIDE) {
                /* world point of the part = section centre + node offset + parent node offset */
                const u32 node = guest_call(ctx, K_GetPtrOrDoubleDeref, self, part);
                const u32 parent = g_u32(ctx, node + NODE_PARENT);
                const f32 sx = (f32)(g_f32(ctx, sec + SEC_X) + g_f32(ctx, node + NODE_OFFS_X));
                const f32 near_m = g_f32(ctx, K_NearMargin);
                const f32 px = (f32)(g_f32(ctx, parent + PARENT_X) + sx);
                const f32 extra = g_f32(ctx, K_ExtraMargin);
                const f32 calc_arg2 = r2f(ctx, POOL_CALC_ARG2);                              /* f32 100.0 (second float arg) */
                wf32(ctx, sp + L_POINT, px);
                const f32 sy = (f32)(g_f32(ctx, sec + SEC_Y) + g_f32(ctx, node + NODE_OFFS_Y));
                wf32(ctx, sp + L_POINT + 4, (f32)(g_f32(ctx, parent + PARENT_Y) + sy));
                const f32 sz = (f32)(g_f32(ctx, sec + SEC_Z) + g_f32(ctx, node + NODE_OFFS_Z));
                wf32(ctx, sp + L_POINT + 8, (f32)(g_f32(ctx, parent + PARENT_Z) + sz));
                setf(ctx, 1, (f32)(near_m + extra));
                setf(ctx, 2, calc_arg2);
                set_visible(ctx, part + PART_FLAGS,
                            guest_call(ctx, K_Nj_CalcPoint_Thunk3, self, sp + L_POINT) != 0);
            }
            u32 model = g_u32(ctx, sec + SEC_MODELS);
            for (s32 k = 0; k < g_s32(ctx, sec + SEC_MODELS_N); k++, model += MODEL_STRIDE) {
                /* world point of the model = section centre + node offset; test it against near + extra margin */
                const u32 node = guest_call(ctx, K_Object_GetIndirect, self, model);
                wf32(ctx, sp + L_POINT,     (f32)(g_f32(ctx, sec + SEC_X) + g_f32(ctx, node + NODE_OFFS_X)));
                const f32 margin = (f32)(g_f32(ctx, K_NearMargin) + g_f32(ctx, K_ExtraMargin));
                wf32(ctx, sp + L_POINT + 4, (f32)(g_f32(ctx, sec + SEC_Y) + g_f32(ctx, node + NODE_OFFS_Y)));
                wf32(ctx, sp + L_POINT + 8, (f32)(g_f32(ctx, sec + SEC_Z) + g_f32(ctx, node + NODE_OFFS_Z)));
                setf(ctx, 1, margin);
                setf(ctx, 2, r2f(ctx, POOL_CALC_ARG2));                                  /* 100.0 */
                set_visible(ctx, model + MODEL_FLAGS,
                            guest_call(ctx, K_Nj_CalcPoint_Thunk3, self, sp + L_POINT) != 0);
            }
        }
    }
    port_frame_leave(ctx, 0x60);
}

/* ------------------------------------------------------------------------------------------------
 * 0x8011DF64 PSO3_TScene_Render (107 instr)
 * The scene's draw entry.  r3 = TScene this.  No return value.
 *  - first call only: copies four 12-byte pointer-to-member records (the draw-pass callbacks, words
 *    0x78..0xA4 of the table at 0x80455540) to 0x80455540+0xA8.. and sets the "copied" byte r13-0x532E.
 *    The second record (table +0x84) holds TScene_CullVisibleObjects as its function word (+0x8C,
 *    a DATA reference); copying the words keeps that exact.
 *  - in a battle stage: turns back-face culling on (GXSetCullMode 2) when the stage table's cull flags
 *    ask for it (flag 2 if the Ninja draw mode r13-0x3214 has bit 2, else flag 1) and turns it off again at the end.
 *  - if the scene is enabled (byte r13-0x538C) and has a section list: with no TAdDrawLineCtrl instance
 *    it clears the VISIBLE bit of every section, then runs the draw-pass callback selected by
 *    TScene_GetDrawPassMode (a __ptmf_scall of record [mode] at table+0xA8; the callback is normally
 *    the cull routine) and always draws the map sections and stores 0xBF in r13-0x6238.
 * Host-side effects: draws through the GX pipe (via the callees), GXSetCullMode.
 * ------------------------------------------------------------------------------------------------ */
static const u32 K_RenderTable      = G_RENDER_TABLE;                    /* lis -0x7fbb; addi 0x5540 */
enum { RT_SRC = 0x78, RT_DST = 0xA8, RT_WORDS = 12, RT_ENTRY = 12 };  /* ptmf records: {delta, vtable offset, function} */
static const u32 K_RenderCopied     = 0x80581F20u - 0x532Eu;          /* r13-0x532E: s8  table copied */
static const u32 K_DrawMode         = 0x80581F20u - 0x3214u;          /* r13-0x3214: u32 Ninja draw mode (bit 2 = translucent pass) */
static const u32 K_SceneEnabled     = 0x80581F20u - 0x538Cu;          /* r13-0x538C: s8  scene drawing enabled */
static const u32 K_DrawLineCtrlGet  = PSO3_TAdDrawLineCtrl_GetInstance;                    /* TAdDrawLineCtrl_GetInstance */
static const u32 K_GetDrawPassMode  = PSO3_TScene_GetDrawPassMode;
static const u32 K_DrawMapSections  = PSO3_TScene_DrawMapSections;
static const u32 K_IsInBattleStage  = PSO3_Scene_IsInBattleStage_8022CDD4;
static const u32 K_GetSceneCullFlags = PSO3_StageTable_GetSceneCullFlags;
static const u32 K_CullBackOn       = PSO3_Render_CullBackOn_8009EC04;
static const u32 K_CullOff          = PSO3_Render_CullOff_8009EBBC;
static const u32 K_SetStageValue    = 0x8038B504u;                    /* stw r3,-0x6238(r13): leaf, stores the pass value */

/* a CodeWarrior pointer-to-member call (__ptmf_scall): object + delta, function word at +8 (virtual: via the vtable) */
static u32 ptmf_call(CPUState* ctx, u32 obj, u32 pm) {
    const u32 d = g_u32(ctx, pm), v = g_u32(ctx, pm + 4), fn = g_u32(ctx, pm + 8);
    const u32 self = obj + d;
    ctx->gpr[12] = (s32)v < 0 ? fn : g_u32(ctx, g_u32(ctx, self + fn) + v);
    return guest_call(ctx, ctx->gpr[12], self);
}

/* the GXSetCullMode pairing used before and after the scene draw */
static void cull_back_on(CPUState* ctx) {
    if (!guest_call(ctx, K_IsInBattleStage)) return;
    if (g_u32(ctx, K_DrawMode) & 2) {
        if (guest_call(ctx, K_GetSceneCullFlags) & 2) guest_call(ctx, K_CullBackOn);
    } else {
        if (guest_call(ctx, K_GetSceneCullFlags) & 1) guest_call(ctx, K_CullBackOn);
    }
}
static void cull_off(CPUState* ctx) {
    if (!guest_call(ctx, K_IsInBattleStage)) return;
    if (g_u32(ctx, K_DrawMode) & 2) {
        if (guest_call(ctx, K_GetSceneCullFlags) & 2) guest_call(ctx, K_CullOff);
    } else {
        if (guest_call(ctx, K_GetSceneCullFlags) & 1) guest_call(ctx, K_CullOff);
    }
}

void port_TScene_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];

    /* first call only: copy the four draw-pass callback records (see header) */
    if ((s32)(s8)g_u8(ctx, K_RenderCopied) == 0) {
        u32 w[RT_WORDS];
        for (int k = 0; k < RT_WORDS; k++) w[k] = g_u32(ctx, K_RenderTable + RT_SRC + 4 * k);
        for (int k = 0; k < RT_WORDS; k++) g_w32(ctx, K_RenderTable + RT_DST + 4 * k, w[k]);
        g_w8(ctx, K_RenderCopied, 1);
    }

    /* battle stage: back-face culling on if the stage asks for it */
    cull_back_on(ctx);

    /* PC: draw-scope markers around the scenery for the lighting debug tools (host.c host_light_scope; nothing is
     * written unless the debug window asks) */
    extern void host_light_scope(CPUState* ctx, unsigned kind);
    host_light_scope(ctx, 3);
    if ((s32)(s8)g_u8(ctx, K_SceneEnabled) != 0 && g_u32(ctx, K_SceneRecords) != 0) {
        /* no draw-line controller: clear every section VISIBLE bit, then run the draw-pass callback (the cull routine) */
        if (guest_call(ctx, K_DrawLineCtrlGet) == 0) {
            for (s32 i = 0; i < g_s16(ctx, g_u32(ctx, K_SceneRecords) + REC_COUNT); i++) {
                const u32 a = g_u32(ctx, g_u32(ctx, K_SceneRecords) + REC_ARRAY) + (u32)i * SEC_STRIDE + SEC_FLAGS;
                g_w32(ctx, a, g_u32(ctx, a) & ~(u32)SECF_VISIBLE);
            }
            const u32 mode = guest_call(ctx, K_GetDrawPassMode, self);
            ptmf_call(ctx, self, K_RenderTable + RT_DST + mode * RT_ENTRY);
        }
        /* always draw the map sections that came out visible */
        guest_call(ctx, K_DrawMapSections, self);
        guest_call(ctx, K_SetStageValue, 0xBF);
    }
    host_light_scope(ctx, 4);

    /* back-face culling off again */
    cull_off(ctx);
}
