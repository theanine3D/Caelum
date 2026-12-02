/* cull_helpers.c - readable ports of the helpers of the scene's room / section culling.
 *
 * Terminology as in render/cull_scene.c.  The scene owns a section list manager (pointer at r13-0x5394):
 * s16 section count at +8, array of 0x34-byte section records at +0x10.  A section record holds
 *   +0x00 s32 key (room id, < 0 = unused slot)   +0x04/+0x08/+0x0C f32 centre X/Y/Z   +0x1C f32 bounding radius
 *   +0x20/+0x28 parts array (0x10 bytes each) and count   +0x24/+0x2C models array (0x20 bytes each) and count
 *   +0x30 flag word (0x10000 = VISIBLE).
 * Functions here:
 *   - the "own list" section test (SceneObjList_UpdateVisibleFlags) with its per-entry sphere test,
 *   - a camera-distance only visibility pass over all sections (DistXZSq_b_Thunk),
 *   - room lookups: by key, nearest room to a point, nearest room to a player.
 */
#include "port.h"

/* ---- addresses ---- */
static const u32 K_R2 = G_QOPC_R2;                          /* r2: float constant pool */
static const u32 K_SceneRecords = 0x80581F20u - 0x5394u;      /* r13-0x5394: u32 -> section list manager (0 = no scene) */
static const u32 K_Camera       = 0x80581F20u - 0x5DB8u;      /* r13-0x5DB8: u32 -> camera object */
static const u32 K_FarMargin    = 0x80581F20u - 0x537Cu;      /* r13-0x537C: f32 extra distance added to the manager's far distance */

static const u32 K_Vec3_DistXZSq_b     = PSO3_Vec3_DistXZSq_b;
static const u32 K_Vec3_DistSq         = PSO3_Vec3_DistSq;
static const u32 K_CalcPoint_Thunk3    = PSO3_Nj_CalcPoint_Thunk3;
static const u32 K_GetPtrOrDoubleDeref = PSO3_GetPtrOrDoubleDeref_8011B92C;
static const u32 K_Object_GetIndirect  = PSO3_Object_GetIndirect_8011B90C;
static const u32 K_DistXZSqFromCalcPoint = PSO3_Vec3_DistXZSqFromCalcPoint;
static const u32 K_FindNearestRoom     = PSO3_RoomCull_FindNearestRoom;
static const u32 K_TObjPlayer_GetBySlot = PSO3_TObjPlayer_GetBySlot_800D7910;

/* section list manager */
enum { REC_COUNT = 0x08, REC_ARRAY = 0x10, REC_FARDIST = 0x0C };
/* section record */
enum { SEC_KEY = 0x00, SEC_X = 0x04, SEC_Z = 0x0C, SEC_RADIUS = 0x1C,
       SEC_PARTS = 0x20, SEC_MODELS = 0x24, SEC_PARTS_N = 0x28, SEC_MODELS_N = 0x2C,
       SEC_FLAGS = 0x30, SEC_STRIDE = 0x34 };
enum { SECF_VISIBLE = 0x00010000 };
/* part (0x10 bytes) / model (0x20 bytes) entries: +0 node reference, flags */
enum { PART_FLAGS = 0x0C, PART_STRIDE = 0x10, MODEL_FLAGS = 0x1C, MODEL_STRIDE = 0x20 };
enum { ENTRY_IS_DOUBLE_REF = 0x200 };    /* flag bit: the node reference is a pointer to a pointer */
/* a node as seen by the sphere test: +4 -> a record whose +0x20 is the bounding radius, +8 / +0x10 = X / Z */
enum { NODE_BOUNDS = 0x04, NODE_POS = 0x08, BOUNDS_RADIUS = 0x20 };
/* camera object */
enum { CAM_POS = 0x178 };                /* f32 x, y, z of the camera (Y not used by the XZ tests) */
/* player object */
enum { PLAYER_POS = 0x38 };              /* Vec3 world position */
/* float constant pool entries, as offsets below r2 */
enum {
    POOL_F32_BEST_START = 0x6658,        /* f32 1000000000.0: initial "best" squared distance (1e9) */
    POOL_F32_NEAR_MARGIN = 0x664C,       /* f32 10000.0: first margin handed to the projection test (f1) */
    POOL_F32_FAR_MARGIN = 0x6648         /* f32 100.0: second margin handed to the projection test (f2) */
};
/* stack slots of UpdateByCameraDistance */
enum { STK_CAM_VEC = 8 };                /* Vec3 copy of the camera position (x at +8, y at +12, z at +16) */

static f32 r2f(CPUState* ctx, u32 off_neg) { return g_f32(ctx, K_R2 - off_neg); }
static void setf(CPUState* ctx, int r, f64 v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }
static f64 fmadds(CPUState* ctx, f64 a, f64 m, f64 b) {      /* a * m + b, one rounding to single */
    f64 r = 0;
    if (!ppc_fma(ctx, a, m, b, true, false, false, &r)) r = (f64)(f32)(a * m + b);
    return r;
}
static void set_visible(CPUState* ctx, u32 addr, int visible) {
    const u32 f = g_u32(ctx, addr);
    g_w32(ctx, addr, visible ? (f | SECF_VISIBLE) : (f & ~(u32)SECF_VISIBLE));
}

/* ------------------------------------------------------------------------------------------------
 * 0x8008C188 PSO3_Vec3_DistXZSq_b (9 instr)
 * Squared ground-plane (X/Z) distance of two Vec3 (Y ignored): r3 = a, r4 = b.  Result f1 (single):
 *   dz = a.z - b.z, dx = a.x - b.x, result = fma(dx, dx, dz*dz) (dz*dz rounded to single, the add fused).
 * Pure leaf, no side effects.
 * ------------------------------------------------------------------------------------------------ */
void port_Vec3_DistXZSq_b(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    const f32 dz = (f32)(g_f32(ctx, a + 8) - g_f32(ctx, b + 8));
    const f32 dx = (f32)(g_f32(ctx, a + 0) - g_f32(ctx, b + 0));
    const f32 dz2 = (f32)(dz * dz);
    setf(ctx, 1, fmadds(ctx, dx, dx, dz2));
}

/* ------------------------------------------------------------------------------------------------
 * 0x8011B92C PSO3_GetPtrOrDoubleDeref (8 instr) - better name: PSO3_SectionPart_GetNode
 * r3 = scene (unused), r4 = a part entry.  Returns the node of the part: *(part+0), or **(part+0) when
 * the part's flag 0x200 (at +0xC) says the reference is indirect.
 * ------------------------------------------------------------------------------------------------ */
void port_GetPtrOrDoubleDeref(CPUState* ctx) {
    const u32 part = ctx->gpr[4];
    u32 node = g_u32(ctx, part);
    if (g_u32(ctx, part + PART_FLAGS) & ENTRY_IS_DOUBLE_REF) node = g_u32(ctx, node);
    ctx->gpr[3] = node;
}

/* ------------------------------------------------------------------------------------------------
 * 0x8011B90C PSO3_Object_GetIndirect (8 instr) - better name: PSO3_SectionModel_GetNode
 * Same as above for a model entry (0x20 bytes, flags at +0x1C): r4 = model entry; returns the node,
 * dereferenced twice when flag 0x200 is set.
 * ------------------------------------------------------------------------------------------------ */
void port_Object_GetIndirect(CPUState* ctx) {
    const u32 model = ctx->gpr[4];
    u32 node = g_u32(ctx, model);
    if (g_u32(ctx, model + MODEL_FLAGS) & ENTRY_IS_DOUBLE_REF) node = g_u32(ctx, node);
    ctx->gpr[3] = node;
}

/* ------------------------------------------------------------------------------------------------
 * 0x8011C718 PSO3_Vec3_DistXZSqFromCalcPoint (45 instr) - better name: PSO3_SceneNode_IsVisible
 * Visibility test of one section sub-entry (part / model) node.  r3 = scene, r4 = node, f1/f2 = the margin
 * arguments handed on to Nj_CalcPoint_Thunk3.  Returns r3 = 1 visible, 0 not.
 *   - node has no bounds record (+4 == 0) or there is no camera: 0.
 *   - camera ground distance^2 to the node (+8) < (bounds radius)^2: 1 (inside the bounding circle).
 *   - otherwise the Ninja projection test Nj_CalcPoint_Thunk3(scene, node+8, f1, f2).
 * Host-side effects: none beyond the callee.
 * ------------------------------------------------------------------------------------------------ */
void port_Vec3_DistXZSqFromCalcPoint(CPUState* ctx) {
    const u32 scene = ctx->gpr[3], node = ctx->gpr[4];
    const f64 margin1 = ctx->fpr[1], margin2 = ctx->fpr[2];
    u32 result = 0;
    const u32 cam = g_u32(ctx, K_Camera);
    if (g_u32(ctx, node + NODE_BOUNDS) != 0 && cam != 0) {
        guest_call(ctx, K_Vec3_DistXZSq_b, cam + CAM_POS, node + NODE_POS);
        const f32 d2 = (f32)ctx->fpr[1];
        const f32 radius = g_f32(ctx, g_u32(ctx, node + NODE_BOUNDS) + BOUNDS_RADIUS);
        const f32 radius2 = (f32)(radius * radius);
        if (d2 < radius2) {
            result = 1;
        } else {
            setf(ctx, 1, margin1);
            setf(ctx, 2, margin2);
            result = guest_call(ctx, K_CalcPoint_Thunk3, scene, node + NODE_POS);
        }
    }
    ctx->gpr[3] = result;
}

/* ------------------------------------------------------------------------------------------------
 * 0x8011C838 PSO3_SceneObjList_UpdateVisibleFlags (70 instr)
 * Visibility of a section that carries its own part / model list (section flag 0x80000; called by
 * TScene_CullVisibleObjects).  r3 = scene, r4 = section record.  Marks the section VISIBLE first, then for every
 * part (0x10-byte entries, count at +0x28) and every model (0x20-byte, count at +0x2C) with a non-zero node
 * reference: node = GetNode(entry), visible = SceneNode_IsVisible(scene, node, f1 = r2[-0x664C], f2 = 100.0),
 * and sets / clears bit 0x10000 of the entry's flags (+0xC part, +0x1C model).  No return value.
 * ------------------------------------------------------------------------------------------------ */
void port_SceneObjList_UpdateVisibleFlags(CPUState* ctx) {
    const u32 scene = ctx->gpr[3], sec = ctx->gpr[4];
    /* the section itself is always marked visible first */
    set_visible(ctx, sec + SEC_FLAGS, 1);

    /* parts: resolve the node and test it against the camera */
    u32 part = g_u32(ctx, sec + SEC_PARTS);
    for (s32 i = 0; i < g_s32(ctx, sec + SEC_PARTS_N); i++, part += PART_STRIDE) {
        if (g_u32(ctx, part) == 0) continue;
        const u32 node = guest_call(ctx, K_GetPtrOrDoubleDeref, scene, part);
        setf(ctx, 1, r2f(ctx, POOL_F32_NEAR_MARGIN));
        setf(ctx, 2, r2f(ctx, POOL_F32_FAR_MARGIN));                       /* f32 100.0 */
        set_visible(ctx, part + PART_FLAGS, guest_call(ctx, K_DistXZSqFromCalcPoint, scene, node) != 0);
    }
    /* models: same test, 0x20-byte entries */
    u32 model = g_u32(ctx, sec + SEC_MODELS);
    for (s32 i = 0; i < g_s32(ctx, sec + SEC_MODELS_N); i++, model += MODEL_STRIDE) {
        if (g_u32(ctx, model) == 0) continue;
        const u32 node = guest_call(ctx, K_Object_GetIndirect, scene, model);
        setf(ctx, 1, r2f(ctx, POOL_F32_NEAR_MARGIN));
        setf(ctx, 2, r2f(ctx, POOL_F32_FAR_MARGIN));
        set_visible(ctx, model + MODEL_FLAGS, guest_call(ctx, K_DistXZSqFromCalcPoint, scene, node) != 0);
    }
}

/* ------------------------------------------------------------------------------------------------
 * 0x8011BC44 PSO3_Table5394_FindRecordByKey (16 instr) - better name: PSO3_RoomCull_FindSectionByKey
 * r3 = key.  Linear search of the section list manager (r13-0x5394, no null check) for the record whose
 * s32 key (+0) equals r3 (signed compare).  Returns the record address, or 0 when none.
 * ------------------------------------------------------------------------------------------------ */
void port_Table5394_FindRecordByKey(CPUState* ctx) {
    const s32 key = (s32)ctx->gpr[3];
    const u32 mgr = g_u32(ctx, K_SceneRecords);
    const s32 count = g_s16(ctx, mgr + REC_COUNT);
    u32 result = 0;
    for (s32 i = 0; i < count; i++) {
        const u32 rec = g_u32(ctx, mgr + REC_ARRAY) + (u32)i * SEC_STRIDE;
        if (key == (s32)g_u32(ctx, rec + SEC_KEY)) { result = rec; break; }
    }
    ctx->gpr[3] = result;
}

/* ------------------------------------------------------------------------------------------------
 * 0x8011C950 PSO3_Vec3_DistXZSq_b_Thunk (48 instr) - better name: PSO3_RoomCull_UpdateByCameraDistance
 * Simple distance-only visibility pass: for every section, VISIBLE (0x10000) is set when the squared ground
 * distance camera -> section centre is below (manager far distance + r13-0x537C)^2, else cleared.  No cone test,
 * no radius.  No arguments, no return value.  The camera X / Y(+0x17C) / Z words are copied into the local
 * vector at sp+8 (only X/Z are read by the callee).
 * ------------------------------------------------------------------------------------------------ */
void port_Vec3_DistXZSq_b_Thunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x40);
    /* copy the camera position to a stack Vec3 (the distance helper takes pointers) */
    const u32 cam = g_u32(ctx, K_Camera);
    g_w32(ctx, sp + STK_CAM_VEC,  g_u32(ctx, cam + CAM_POS));
    g_w32(ctx, sp + STK_CAM_VEC + 4, g_u32(ctx, cam + CAM_POS + 4));
    g_w32(ctx, sp + STK_CAM_VEC + 8, g_u32(ctx, cam + CAM_POS + 8));
    /* squared far distance = (manager far distance + margin)^2 */
    const f32 far_d = (f32)(g_f32(ctx, g_u32(ctx, K_SceneRecords) + REC_FARDIST) + g_f32(ctx, K_FarMargin));
    const f32 far2 = (f32)(far_d * far_d);
    for (s32 i = 0; i < g_s16(ctx, g_u32(ctx, K_SceneRecords) + REC_COUNT); i++) {
        const u32 sec = g_u32(ctx, g_u32(ctx, K_SceneRecords) + REC_ARRAY) + (u32)i * SEC_STRIDE;
        guest_call(ctx, K_Vec3_DistXZSq_b, sp + STK_CAM_VEC, sec + SEC_X);
        const f32 d2 = (f32)ctx->fpr[1];
        set_visible(ctx, sec + SEC_FLAGS, d2 < far2);
    }
    port_frame_leave(ctx, 0x40);
}

/* ------------------------------------------------------------------------------------------------
 * 0x8011BB2C PSO3_RoomCull_FindNearestRoom (45 instr)
 * r3 = pointer to a Vec3 position.  Returns (r3) the key of the room whose centre is nearest to the point among
 * the rooms (key >= 0) that contain it (distance^2 not greater than radius^2), or -1 when there is no scene or
 * no room contains the point.  Distances are full 3-D (Vec3_DistSq).  Initial "best" is the float r2[-0x6658].
 * ------------------------------------------------------------------------------------------------ */
void port_RoomCull_FindNearestRoom(CPUState* ctx) {
    const u32 pos = ctx->gpr[3];
    const u32 mgr = g_u32(ctx, K_SceneRecords);
    s32 best_key = -1;
    if (mgr == 0) { ctx->gpr[3] = (u32)-1; return; }
    f32 best = r2f(ctx, POOL_F32_BEST_START);
    u32 rec = g_u32(ctx, mgr + REC_ARRAY);                 /* read once, as the original */
    for (s32 i = 0; i < g_s16(ctx, g_u32(ctx, K_SceneRecords) + REC_COUNT); i++, rec += SEC_STRIDE) {
        if ((s32)g_u32(ctx, rec + SEC_KEY) < 0) continue;
        guest_call(ctx, K_Vec3_DistSq, pos, rec + SEC_X);
        const f32 d2 = (f32)ctx->fpr[1];
        const f32 radius = g_f32(ctx, rec + SEC_RADIUS);
        const f32 radius2 = (f32)(radius * radius);
        /* skip if d2 > radius2 or d2 >= best; an unordered (NaN) compare does not skip */
        if (d2 > radius2) continue;
        if (d2 >= best) continue;
        best = d2;
        best_key = (s32)g_u32(ctx, rec + SEC_KEY);
    }
    ctx->gpr[3] = (u32)best_key;
}

/* ------------------------------------------------------------------------------------------------
 * 0x8011BBE0 PSO3_RoomCull_FindNearestForPlayer (15 instr)
 * r3 = player slot (low 16 bits used).  Returns the room key (FindNearestRoom) for the player's position
 * (player object +0x38), or -1 when the slot has no player object.
 * ------------------------------------------------------------------------------------------------ */
void port_RoomCull_FindNearestForPlayer(CPUState* ctx) {
    const u32 slot = ctx->gpr[3] & 0xFFFFu;
    const u32 player = guest_call(ctx, K_TObjPlayer_GetBySlot, slot);
    u32 result = (u32)-1;
    if (player != 0) result = guest_call(ctx, K_FindNearestRoom, player + PLAYER_POS);
    ctx->gpr[3] = result;
}
