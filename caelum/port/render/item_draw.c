/* item_draw.c - render: 14 port(s), split out of render_draw.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

#include <stdlib.h>

#include <stdio.h>

/* register-level float ops, lanes as the recompiler sets them (single ops: both; fmr / fneg: ps0) */
#define R_LFS(d, a)        set_both(ctx, d, (f64)g_f32(ctx, a))

#define R_STFS(s, a)       st_f32(ctx, a, (f32)ctx->fpr[s])

#define R_FMR(d, s)        (ctx->fpr[d] = ctx->fpr[s])

#define R_FSUBS(d, a, b)   set_both(ctx, d, (f64)fs(ctx->fpr[a], ctx->fpr[b]))

#define R_FMADDS(d, a, c, b) set_both(ctx, d, fmadds_x(ctx, ctx->fpr[a], ctx->fpr[c], ctx->fpr[b]))

static u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }

/* open a 0x10 frame saving r31 at +0xC; r31 = v while the callees run */
static u32 frame31(CPUState* ctx, u32 v) {
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + 0xC, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = v;
    return s31;
}

static void leave31(CPUState* ctx, u32 s31) { ctx->gpr[31] = s31; port_frame_leave(ctx, 0x10); }

/* ---- full-screen overlays, the flipped sprite quad, the scissor from a
 * rectangle, the RGBA colour strip, the frame copy, the Ninja state record ---- */

static f32 pool(CPUState* ctx, u32 off) { return g_f32(ctx, GUEST_R2 - off); }

static void set_both(CPUState* ctx, u32 r, f64 v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }

static void st_f32(CPUState* ctx, u32 a, f32 v) { union { f32 f; u32 u; } x = { v }; mem_write32(ctx, a, x.u); }

/* stmw rN..r31 at `at` - the saves, and the values the callees see set by the caller */
static void stmw(CPUState* ctx, u32 at, u32 lo, u32* s) { for (u32 r = lo; r <= 31; r++) { mem_write32(ctx, at + (r - lo) * 4, ctx->gpr[r]); s[r - lo] = ctx->gpr[r]; } }

static void lmw(CPUState* ctx, u32 lo, const u32* s) { for (u32 r = lo; r <= 31; r++) ctx->gpr[r] = s[r - lo]; }

/* the fsubs / fmuls / fadds of the recompiler: the double result rounded to single */
static f32 fs(f64 a, f64 b) { return (f32)(a - b); }

/* ---- the animation-element tracks and transform, element lookups, the colour lerp ---- */

/* fmadds through the recompiler's own fused multiply-add (single rounding, as the original) */
static f64 fmadds_x(CPUState* ctx, f64 a, f64 c, f64 b) {
    f64 r = 0;
    if (!ppc_fma(ctx, a, c, b, true, false, false, &r)) r = (f64)(f32)(a * c + b);
    return r;
}

/* ---- field offsets of the item object (TItem / TItemEquip), its vtable and the Ninja node ---- */
enum {
    ITEM_VTABLE          = 0x18,   /* vtable pointer */
    ITEM_TEXLIST         = 0x24,   /* texture list set while drawing */
    ITEM_NODE_HOOK_FN    = 0xE0,   /* per-node hook for the node-tree draw */
    ITEM_OWNER           = 0xF0,   /* owning player object */
    ITEM_NODE_TREE       = 0xF4,   /* Ninja object (node tree) */
    ITEM_BONE_CAPTURE    = 0xF8,   /* bone-capture argument 1 (pointer) */
    ITEM_BONE_CAPTURE_ID = 0xFC,   /* bone-capture argument 2 (s16) */
    ITEM_MOTION          = 0x184,  /* motion data; 0 = static tree */
    ITEM_TRAIL_FX        = 0x194,  /* trail effect pointers, one per slot */
    ITEM_TRAIL_NODE_A    = 0x1A4,  /* s8 model node of a trail's first end, per slot */
    ITEM_TRAIL_NODE_B    = 0x1A8,  /* s8 model node of a trail's second end, per slot */
    ITEM_FLAGS           = 0x1C0,  /* flag word tested by TItemEffCane_TestFlags1C0 */
    ITEM_PHOTON_MIX      = 0x1D0,  /* f32 blend factor between two photon colours */
    ITEM_NODE_S16        = 0x1D4,  /* s16 copied to GAME_ITEM_S16 while drawn */
    ITEM_MOTION_FRAME    = 0x1E0,  /* f32 motion frame */
    ITEM_COLOUR_REC      = 0x1E4,  /* pointer to a record holding colour bytes +0x21..+0x23 */
    ITEM_PHOTON_ID       = 0x1F0,  /* s16 photon colour index, -1 = default */
    ITEM_SHADOW          = 0x200,  /* shadow object, 0 = none */
    ITEM_VT_VISIBLE      = 0x28,   /* vtable: is-visible virtual */
    ITEM_VT_END_DRAW     = 0xF4,   /* vtable: end-of-node virtual */
    COLOUR_REC_RGB       = 0x21,   /* colour record (ITEM_COLOUR_REC): first of 3 colour bytes */
    PHOTON_ENTRY_BLEND   = 1,      /* photon entry kind (+0) that mixes two colours */
    PHOTON_ENTRY_COL_A   = 4,      /* photon entry: first colour (RGBA) */
    PHOTON_ENTRY_COL_B   = 0x14,   /* photon entry: second colour (RGBA) */
    OWNER_MODEL_LIST     = 0xDB4,  /* owner's model list passed to the tree draw */
    NJNODE_MODEL         = 4,      /* Ninja node: model */
    NJNODE_POS           = 8,      /* position */
    NJNODE_ANGLES        = 0x14,   /* angles */
    NJNODE_SCALE         = 0x20,   /* scale */
    NJNODE_CHILD         = 0x2C,   /* first child */
    NJNODE_SIBLING       = 0x30,   /* next sibling */
};

/* constant pool values (r2 - x) */
#define POOL_VISIBLE_F1    0x7290u  /* f32 400.0: range passed to the visibility virtual (f1) */
#define POOL_VISIBLE_F2    0x728Cu  /* f32 20.0: range passed to the visibility virtual (f2) */
#define POOL_MIN_FADE      0x72A4u  /* f32 0.1: minimum owner fade for an item to be drawn */
#define POOL_FADE_LIMIT    0x49A0u  /* f32 1.0: ItemMag_SetFade threshold */
#define POOL_ONE           0x729Cu  /* f32 1.0: default photon colour first channel */
#define POOL_ZERO          0x72A0u  /* f32 0.0: default photon colour other channels */

/* ---- the item draw closers, frame-item renders, quad-sprite batches, the fade render ---- */

/* an item-draw closer: when `bit` of GAME_ITEM_BITS is set, the call(s) that end that state,
 * then the bit cleared */
static void item_end_state(CPUState* ctx, u32 bit, bool indirect) {
    const u32 item = ctx->gpr[3];
    const u32 s31 = frame31(ctx, item);
    if ((s32)guest_call(ctx, PSO3_Bits32_Test, GAME_ITEM_BITS, bit) != 0) {
        guest_call(ctx, PSO3_Stub_Return0_Thunk);
        if (indirect) guest_call(ctx, PSO3_Gx_DisableIndirect, 1);
        guest_call(ctx, PSO3_Nj_SetTexListIfNotNull, rd(ctx, item + ITEM_TEXLIST));
        guest_call(ctx, PSO3_Flags_AndNot, GAME_ITEM_BITS, bit);
    }
    leave31(ctx, s31);
}

/* the drawn item's photon colour (16 bytes at `tmp`), copied to `at` and set as the constant
 * material */
static void item_photon_material(CPUState* ctx, u32 tmp, u32 at) {
    guest_call(ctx, PSO3_TItemEquip_GetPhotonColor, tmp, rd(ctx, GAME_ITEM_DRAWING));
    for (u32 i = 0; i < 0x10; i += 4) mem_write32(ctx, at + i, rd(ctx, tmp + i));
    guest_call(ctx, PSO3_TItem_BeginConstMaterial10, at);
}

/* a CodeWarrior pointer-to-member call (__ptmf_test / __ptmf_scall): nothing for an empty one; else
 * `obj` + delta (+0) gets the function at +8, or - for a virtual one (+4 >= 0) - entry +4 of the
 * vtable whose pointer sits at that object + (+8) */
static void ptmf_call(CPUState* ctx, u32 obj, u32 pm) {
    const u32 d = rd(ctx, pm), v = rd(ctx, pm + 4), fn = rd(ctx, pm + 8);
    if (d == 0 && v == 0 && fn == 0) return;
    const u32 self = obj + d;
    ctx->gpr[12] = (s32)v < 0 ? fn : rd(ctx, rd(ctx, self + fn) + v);
    guest_call(ctx, ctx->gpr[12], self);
}

/* PSO3_TItemEquip_DrawModel(item) (original: 0x8007B67C): nothing without the owner (+0xF0) or the
 * object tree (+0xF4). Visible = flag 0x400 at +4, else the item's own virtual (vtable +0x28, f1 / f2
 * the pool's range). Texture list +0x24, the matrix of the owner's attach point (TObjPlayer_GetEntry30
 * with Object_GetSigned179) pushed, bone capture (TCFigure_BeginBoneCapture(+0xF8, (s16)+0xFC)) and
 * the card-figure overlay state around everything. A visible item that is not hidden (flag 0x40) and
 * whose owner's fade (GetOwnerF608) is above the pool's minimum is drawn: GAME_ITEM_DRAWING = item,
 * GAME_ITEM_S16 = +0x1D4, GAME_ITEM_RGB = the colour bytes +0x21..+0x23 of +0x1E4; the node callback
 * 0x8007AE9C (through Object_SetE0 for a static tree, as the motion callback with a motion +0x184);
 * the particle colour saved, render mode bit 0x10 cleared, ItemMag_SetFade(fade). Flag 0x400: render
 * mode |= 0x8011, Nj_SetAltBlend(1, 4, 5, 0), Nj_SetWhiteMaterial, then the env-mapped object
 * (TItemEffCane_TestFlags1C0 0x800000) or the tree with models (0), or the motion (env-mapped, alt.
 * interpolation, frame +0x1E0); render mode &= 0xFFFF7FEE. Otherwise the tree variant by flags
 * (0x40: _b, 0x800000: env-mapped object, else with models; the model list = owner +0xDB4) or the
 * motion. Then the TItem end-states, the particle colours back, the callback cleared and the bits
 * at GAME_ITEM_BITS cleared. Not visible / hidden / faded: TItem_DrawTreeNoModels. */
void port_TItemEquip_DrawModel(CPUState* ctx) {
    const u32 it = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    stmw(ctx, f + 8, 30, s);
    ctx->gpr[31] = it;
    if (mem_read32(ctx, it + ITEM_OWNER) && mem_read32(ctx, it + ITEM_NODE_TREE)) {
        guest_call(ctx, PSO3_Global_Clear5b60);
        u32 vis;
        if (guest_call(ctx, PSO3_TItem_TestFlag400At4, it) != 0) vis = 1;
        else {
            set_both(ctx, 1, pool(ctx, POOL_VISIBLE_F1)); set_both(ctx, 2, pool(ctx, POOL_VISIBLE_F2));
            ctx->gpr[12] = mem_read32(ctx, mem_read32(ctx, it + ITEM_VTABLE) + ITEM_VT_VISIBLE);
            vis = guest_call(ctx, ctx->gpr[12], it);
        }
        ctx->gpr[30] = vis;
        guest_call(ctx, PSO3_Nj_SetTexListIfNotNull, mem_read32(ctx, it + ITEM_TEXLIST));
        const u32 sel = guest_call(ctx, PSO3_Object_GetSigned179, it);
        const u32 m = guest_call(ctx, PSO3_TObjPlayer_GetEntry30, mem_read32(ctx, it + ITEM_OWNER), (u32)(s32)(int8_t)sel);
        guest_call(ctx, PSO3_Nj_PushMatrixFrom, m);
        guest_call(ctx, PSO3_TCFigure_BeginBoneCapture, mem_read32(ctx, it + ITEM_BONE_CAPTURE), (u32)(s32)(s16)mem_read32(ctx, it + ITEM_BONE_CAPTURE_ID));
        guest_call(ctx, PSO3_CardFigure_BeginOverlayDraw);
        bool draw = vis != 0 && guest_call(ctx, PSO3_TItem_TestFlag40, it) == 0;
        if (draw) {
            guest_call(ctx, PSO3_TItemEquipBase_GetOwnerF608, it);
            draw = ctx->fpr[1] > (f64)pool(ctx, POOL_MIN_FADE);
        }
        if (draw) {
            const bool still = mem_read32(ctx, it + ITEM_MOTION) == 0;
            mem_write32(ctx, GAME_ITEM_DRAWING, it);
            mem_write16(ctx, GAME_ITEM_S16, mem_read16(ctx, it + ITEM_NODE_S16));
            const u32 c = mem_read32(ctx, it + ITEM_COLOUR_REC);
            for (u32 k = 0; k < 3; k++) mem_write16(ctx, GAME_ITEM_RGB + 2 * k, mem_read8(ctx, c + COLOUR_REC_RGB + k));
            if (still) guest_call(ctx, PSO3_Object_SetE0, it, GAME_FN_ITEM_NODE_CB);
            else guest_call(ctx, PSO3_Nj_SetMotionCallback, GAME_FN_ITEM_NODE_CB);
            guest_call(ctx, PSO3_ParticleCtrl_CopyRgba_Thunk3);
            ctx->gpr[0] = mem_read32(ctx, NJ_RENDER_MODE) & ~0x10u;
            mem_write32(ctx, NJ_RENDER_MODE, ctx->gpr[0]);
            guest_call(ctx, PSO3_TItemEquipBase_GetOwnerF608, it);
            guest_call(ctx, PSO3_ItemMag_SetFade);                        /* f1 = the fade */
            const u32 tree = mem_read32(ctx, it + ITEM_NODE_TREE);
            if (guest_call(ctx, PSO3_TItem_TestFlag400At4, it) != 0) {
                ctx->gpr[0] = mem_read32(ctx, NJ_RENDER_MODE) | 0x8011;
                mem_write32(ctx, NJ_RENDER_MODE, ctx->gpr[0]);
                guest_call(ctx, NJ_FN_SET_ALT_BLEND, 1, 4, 5, 0);
                guest_call(ctx, PSO3_Nj_SetWhiteMaterial);
                if (still) {
                    if (guest_call(ctx, PSO3_TItemEffCane_TestFlags1C0, it, 0x800000) != 0) guest_call(ctx, PSO3_Nj_DrawObjectEnvMap, mem_read32(ctx, it + ITEM_NODE_TREE));
                    else guest_call(ctx, PSO3_TItem_DrawTreeWithModels, it, 0);
                } else {
                    guest_call(ctx, PSO3_Nj_MotionRotAltInterpOn);
                    set_both(ctx, 1, g_f32(ctx, it + ITEM_MOTION_FRAME));
                    guest_call(ctx, PSO3_Nj_DrawMotionEnvMap, mem_read32(ctx, it + ITEM_NODE_TREE), mem_read32(ctx, it + ITEM_MOTION));
                    guest_call(ctx, PSO3_Nj_MotionRotAltInterpOff);
                }
                ctx->gpr[4] = mem_read32(ctx, NJ_RENDER_MODE);
                ctx->gpr[0] = ctx->gpr[4] & 0xFFFF7FEEu;
                mem_write32(ctx, NJ_RENDER_MODE, ctx->gpr[0]);
            } else if (still) {
                if (guest_call(ctx, PSO3_TItemEffCane_TestFlags1C0, it, 0x40) != 0)
                    guest_call(ctx, PSO3_TItem_DrawTreeWithModels_b, it, mem_read32(ctx, mem_read32(ctx, it + ITEM_OWNER) + OWNER_MODEL_LIST));
                else if (guest_call(ctx, PSO3_TItemEffCane_TestFlags1C0, it, 0x800000) != 0)
                    guest_call(ctx, PSO3_Nj_DrawObjectEnvMap, mem_read32(ctx, it + ITEM_NODE_TREE));
                else
                    guest_call(ctx, PSO3_TItem_DrawTreeWithModels, it, mem_read32(ctx, mem_read32(ctx, it + ITEM_OWNER) + OWNER_MODEL_LIST));
            } else {
                guest_call(ctx, PSO3_Nj_MotionRotAltInterpOn);
                set_both(ctx, 1, g_f32(ctx, it + ITEM_MOTION_FRAME));
                guest_call(ctx, PSO3_Nj_DrawMotionEnvMap, mem_read32(ctx, it + ITEM_NODE_TREE), mem_read32(ctx, it + ITEM_MOTION));
                guest_call(ctx, PSO3_Nj_MotionRotAltInterpOff);
            }
            (void)tree;
            guest_call(ctx, PSO3_TItem_EndConstMaterial);
            guest_call(ctx, PSO3_TItem_EndNoFog);
            guest_call(ctx, PSO3_TItem_EndShadowDraw, it);
            guest_call(ctx, PSO3_TItem_EndIndirectDraw, it);
            guest_call(ctx, PSO3_TParticleCtrl_CopyRgbaViaThunk4);
            guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_Thunk2);
            if (mem_read32(ctx, it + ITEM_MOTION) == 0) guest_call(ctx, PSO3_Object_SetE0, it, 0);
            else guest_call(ctx, PSO3_Nj_SetMotionCallback, 0);
            guest_call(ctx, PSO3_Bits32_Clear, GAME_ITEM_BITS);
        } else {
            guest_call(ctx, PSO3_TItem_DrawTreeNoModels, it, mem_read32(ctx, mem_read32(ctx, it + ITEM_OWNER) + OWNER_MODEL_LIST));
        }
        guest_call(ctx, PSO3_CardFigure_EndOverlayDraw);
        guest_call(ctx, PSO3_Nj_PopMatrix);
        guest_call(ctx, PSO3_Global_Clear5b60);
    }
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TItem_EndIndirectDraw(item) (original: 0x8005C6FC): bit 0x10 - indirect texturing off,
 * the item's texture list back */
void port_TItem_EndIndirectDraw(CPUState* ctx) { item_end_state(ctx, 0x10, true); }

/* PSO3_TItem_EndShadowDraw(item) (original: 0x8005C77C): bit 8 - the item's texture list back */
void port_TItem_EndShadowDraw(CPUState* ctx) { item_end_state(ctx, 8, false); }

/* PSO3_TItem_EndNoFog() (original: 0x8005C82C): bit 2 - fog back on */
void port_TItem_EndNoFog(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    if ((s32)guest_call(ctx, PSO3_Bits32_Test, GAME_ITEM_BITS, 2) != 0) {
        guest_call(ctx, PSO3_Fog_Enable);
        guest_call(ctx, PSO3_Flags_AndNot, GAME_ITEM_BITS, 2);
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TItem_EndRenderStates() (original: 0x8007AE9C; the item node callback): the state closers
 * for the drawn item (GAME_ITEM_DRAWING), its vtable +0xF4, then - for the node counted by
 * Item_GetGlobal5B60 - the photon-colour material when it is GAME_ITEM_S16's node, no fog (and the
 * photon material under bit 4) when it is one of GAME_ITEM_RGB's three s16 node numbers; the node
 * count advanced (Global_Inc5b60). (FLAGGED: GAME_ITEM_RGB's existing description as colour
 * bytes looks wrong - here it is compared with the node count.) */
void port_TItem_EndRenderStates(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x50);
    mem_write32(ctx, f + 0x4C, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    const s32 node = (s32)guest_call(ctx, PSO3_Item_GetGlobal5B60);
    ctx->gpr[31] = (u32)node;
    guest_call(ctx, PSO3_TItem_EndConstMaterial, (u32)node);
    guest_call(ctx, PSO3_TItem_EndNoFog);
    guest_call(ctx, PSO3_TItem_EndShadowDraw, rd(ctx, GAME_ITEM_DRAWING));
    guest_call(ctx, PSO3_TItem_EndIndirectDraw, rd(ctx, GAME_ITEM_DRAWING));
    {
        const u32 it = rd(ctx, GAME_ITEM_DRAWING);
        ctx->gpr[12] = rd(ctx, rd(ctx, it + ITEM_VTABLE) + ITEM_VT_END_DRAW);
        guest_call(ctx, ctx->gpr[12], it);
    }
    if (node == (s32)(s16)mem_read16(ctx, GAME_ITEM_S16)) item_photon_material(ctx, f + 0x18, f + 0x38);
    if (node == (s32)(s16)mem_read16(ctx, GAME_ITEM_RGB) || node == (s32)(s16)mem_read16(ctx, GAME_ITEM_RGB + 2) ||
        node == (s32)(s16)mem_read16(ctx, GAME_ITEM_RGB + 4)) {
        guest_call(ctx, PSO3_TItem_BeginNoFog);
        if ((s32)guest_call(ctx, PSO3_Bits32_Test, GAME_ITEM_BITS, 4) != 0) item_photon_material(ctx, f + 8, f + 0x28);
    }
    guest_call(ctx, PSO3_Global_Inc5b60);
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x50);
}

/* PSO3_TItemType02_ApplyDrawTransform(item) (original: 0x80089F30): for an item with a shadow
 * (+0x200) on the first draw node (Item_GetGlobal5B60 == 1): the shadow draw begun and
 * TItem_Call318a4(item, 0) */
void port_TItemType02_ApplyDrawTransform(CPUState* ctx) {
    const u32 it = ctx->gpr[3];
    const u32 s31 = frame31(ctx, it);
    if (rd(ctx, it + ITEM_SHADOW) != 0 && (s32)guest_call(ctx, PSO3_Item_GetGlobal5B60) == 1) {
        guest_call(ctx, PSO3_TItem_BeginShadowDraw, it);
        guest_call(ctx, PSO3_TItem_Call318a4, it, 0);
    }
    leave31(ctx, s31);
}

/* PSO3_TItem_DrawNodeTree(node) (original: 0x8005CFA0): a Ninja object tree ({+0 eval flags, +4 model,
 * +8 position, +0x14 angles, +0x20 scale, +0x2C child, +0x30 sibling}) walked with the item draw
 * hooks: per node the matrix pushed and - unless eval flags 1 / 2 / 4 say none - translated, rotated
 * (flag 0x20: ZXY order) and scaled; the node hook (GAME_ITEM_NODE_HOOK, the node) and the matrix
 * captured into GAME_ITEM_MATRIX_OUT (advancing 0x30) - capture first when all three are absent -;
 * the model drawn by GAME_ITEM_MODEL_HOOK unless flag 8; the children unless flag 0x10; popped. */
void port_TItem_DrawNodeTree(CPUState* ctx) {
    u32 n = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    u32 s[2];
    stmw(ctx, f + 8, 30, s);
    do {
        ctx->gpr[31] = n;
        const u32 fl = rd(ctx, n);
        ctx->gpr[30] = fl;
        guest_call(ctx, PSO3_Nj_PushMatrix);
        const bool none = (fl & 7) == 7;
        if (!none) {
            if (!(fl & 1)) guest_call(ctx, PSO3_Nj_Translate, n + NJNODE_POS);
            if (!(fl & 2)) guest_call(ctx, PSO3_Nj_RotateXYZ, n + NJNODE_ANGLES, fl & 0x20);
            if (!(fl & 4)) guest_call(ctx, PSO3_Nj_ScaleV, n + NJNODE_SCALE);
        }
        for (u32 step = 0; step < 2; step++) {
            const bool capture = none ? step == 0 : step == 1;
            if (capture) {
                const u32 m = rd(ctx, GAME_ITEM_MATRIX_OUT);
                if (m) {
                    guest_call(ctx, PSO3_Nj_GetMatrix, m);
                    mem_write32(ctx, GAME_ITEM_MATRIX_OUT, rd(ctx, GAME_ITEM_MATRIX_OUT) + 0x30);
                }
            } else {
                const u32 hook = rd(ctx, GAME_ITEM_NODE_HOOK);
                if (hook) { ctx->gpr[12] = hook; guest_call(ctx, hook, n); }
            }
        }
        if (!(fl & 8)) {
            const u32 hook = rd(ctx, GAME_ITEM_MODEL_HOOK);
            if (hook) { ctx->gpr[12] = hook; guest_call(ctx, hook, rd(ctx, n + NJNODE_MODEL)); }
        }
        if (!(fl & 0x10)) guest_call(ctx, PSO3_TItem_DrawNodeTree, rd(ctx, n + NJNODE_CHILD));
        guest_call(ctx, PSO3_Nj_PopMatrix);
        n = rd(ctx, n + NJNODE_SIBLING);
    } while (n);
    lmw(ctx, 30, s);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TItemEffCane_TestFlags1C0(item, mask) (original: 0x80063BCC): +0x1C0 & mask */
void port_TItemEffCane_TestFlags1C0(CPUState* ctx) { ctx->gpr[0] = rd(ctx, ctx->gpr[3] + ITEM_FLAGS); ctx->gpr[3] = ctx->gpr[0] & ctx->gpr[4]; }

/* PSO3_TItem_DrawTreeWithModels(item, out) (original: 0x8005D164): the node tree (+0xF4) drawn with the
 * item's node hook (+0xE0), the matrix output `out` and Nj_DrawModel as the model hook, the hooks
 * cleared after, then the blend back to source alpha */
void port_TItem_DrawTreeWithModels(CPUState* ctx) {
    const u32 it = ctx->gpr[3], out = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    mem_write32(ctx, GAME_ITEM_NODE_HOOK, rd(ctx, it + ITEM_NODE_HOOK_FN));
    mem_write32(ctx, GAME_ITEM_MATRIX_OUT, out);
    mem_write32(ctx, GAME_ITEM_MODEL_HOOK, PSO3_Nj_DrawModel);
    guest_call(ctx, PSO3_TItem_DrawNodeTree, rd(ctx, it + ITEM_NODE_TREE));
    mem_write32(ctx, GAME_ITEM_MODEL_HOOK, 0);
    mem_write32(ctx, GAME_ITEM_MATRIX_OUT, 0);
    mem_write32(ctx, GAME_ITEM_NODE_HOOK, 0);
    guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_ItemMag_SetFade(f1 fade) (original: 0x801D70B8): below r2-0x49A0, render-mode bits 0x24, the
 * constant attribute 0x800, the env-map command 0x2500 and the colour GAME_MAG_FADE_COLOUR with its
 * first channel = fade - r2-0x49A0 put in (the old one saved); the fade stored at the state's +0x2C */
void port_ItemMag_SetFade(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x30);
    port_save_fpr(ctx, f + 0x20, 31);
    const f64 s31f = ctx->fpr[31];
    R_FMR(31, 1);
    R_LFS(0, GUEST_R2 - POOL_FADE_LIMIT);
    if (ctx->fpr[31] < ctx->fpr[0]) {
        mem_write32(ctx, NJ_RENDER_MODE, rd(ctx, NJ_RENDER_MODE) | 0x24);
        guest_call(ctx, PSO3_Nj_SetConstantAttr, (u32)-1, 0x800);
        guest_call(ctx, NJ_FN_ENVMAP_CMD_A, 0x2500);
        R_LFS(0, GUEST_R2 - POOL_FADE_LIMIT);
        for (u32 i = 0; i < 0x10; i += 4) mem_write32(ctx, f + 8 + i, rd(ctx, GAME_MAG_FADE_COLOUR + i));
        R_FSUBS(0, 31, 0);
        R_STFS(0, f + 8);
        guest_call(ctx, PSO3_ParticleCtrl_CopyRgba_Thunk4, f + 8);
    }
    R_STFS(31, rd(ctx, GAME_MAG_FADE_STATE) + 0x2C);
    ctx->ps1[31] = g_f32(ctx, f + 0x2C); ctx->fpr[31] = s31f;
    port_frame_leave(ctx, 0x30);
}

/* PSO3_TItemWeapon_UpdateTrailEffect(item, i) (original: 0x800794B8): for a locally acting item without
 * flag 0x400 whose holder (+0xF0) is in state 2 and not flagged, outside special-camera bits 0x78, with
 * a trail effect i (+0x194): a segment added from model node +0x1A4[i] to node +0x1A8[i] */
void port_TItemWeapon_UpdateTrailEffect(CPUState* ctx) {
    const u32 it = ctx->gpr[3], i = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x30);
    u32 s[3];
    stmw(ctx, f + 0x24, 29, s);
    ctx->gpr[29] = it; ctx->gpr[30] = i;
    if (guest_call(ctx, PSO3_TItem_CanActLocally, it) == 0) goto out;
    if (guest_call(ctx, PSO3_TItem_TestFlag400At4, it) != 0) goto out;
    if ((s16)guest_call(ctx, PSO3_Object_GetSignedHalfB8, rd(ctx, it + ITEM_OWNER)) != 2) goto out;
    if (guest_call(ctx, PSO3_TObjPlayer_TestFlagB0_4, rd(ctx, it + ITEM_OWNER)) != 0) goto out;
    if ((guest_call(ctx, PSO3_Obj_Get1C, GAME_SPECIALCAM_OBJ) & 0x78) != 0) goto out;
    {
        const u32 slot = it + 4 * i;
        ctx->gpr[31] = slot;
        if (rd(ctx, slot + ITEM_TRAIL_FX) == 0) goto out;
        guest_call(ctx, PSO3_TObj_GetModelNodePos, it, (u32)(s32)(int8_t)mem_read8(ctx, it + i + ITEM_TRAIL_NODE_A), f + 0x14);
        guest_call(ctx, PSO3_TObj_GetModelNodePos, it, (u32)(s32)(int8_t)mem_read8(ctx, it + i + ITEM_TRAIL_NODE_B), f + 8);
        guest_call(ctx, PSO3_TItemEffectWeapon_AddTrailSegment, rd(ctx, slot + ITEM_TRAIL_FX), f + 0x14, f + 8);
    }
out:
    lmw(ctx, 29, s);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_TItem_Render(item) (original: 0x8005E338): for a live item (TObject_IsAliveChain), the draw
 * member for its equip state (TItem_GetEquipState, s8) from GAME_ITEM_RENDER_PTMFS (filled once, guard
 * GAME_ITEM_RENDER_INIT, from GAME_ITEM_RENDER_PTMF_SRC and GAME_ITEM_RENDER_PTMF_LAST) called */
void port_TItem_Render(CPUState* ctx) {
    const u32 it = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x30);
    u32 s[3];
    stmw(ctx, f + 0x24, 29, s);
    ctx->gpr[30] = it; ctx->gpr[31] = GAME_ITEM_RENDER_PTMF_SRC;
    if (guest_call(ctx, PSO3_TObject_IsAliveChain, it) != 0) {
        if ((int8_t)mem_read8(ctx, GAME_ITEM_RENDER_INIT) == 0) {
            for (u32 i = 0; i < 0x24; i += 4) mem_write32(ctx, GAME_ITEM_RENDER_PTMFS + i, rd(ctx, GAME_ITEM_RENDER_PTMF_SRC + 0xC0 + i));
            for (u32 i = 0; i < 0xC; i += 4) mem_write32(ctx, GAME_ITEM_RENDER_PTMFS + 0x24 + i, rd(ctx, GAME_ITEM_RENDER_PTMF_LAST + i));
            mem_write8(ctx, GAME_ITEM_RENDER_INIT, 1);
        }
        const s32 k = (int8_t)guest_call(ctx, PSO3_TItem_GetEquipState, it);
        const u32 pm = GAME_ITEM_RENDER_PTMFS + (u32)(k * 0xC);
        for (u32 i = 0; i < 0xC; i += 4) mem_write32(ctx, f + 8 + i, rd(ctx, pm + i));
        ptmf_call(ctx, it, f + 8);
    }
    lmw(ctx, 29, s);
    port_frame_leave(ctx, 0x30);
}

/* ItemPMT fields (named in readability round 3). */
enum {
    PMT_PHOTON_COLOR_TABLE = 0x18,   /* ptr photon colour table, 0x24-byte entries */
};

/* PSO3_ItemPMT_GetPhotonColor(i) (original: 0x80077DE4): photon colour entry i (0x24 bytes) of the
 * item parameter table (GAME_ITEM_PMT +0x18), 0 for i >= 0x20 */
void port_ItemPMT_GetPhotonColor(CPUState* ctx) {
    const s32 i = (s32)ctx->gpr[3];
    if (i >= 0x20) { ctx->gpr[3] = 0; return; }
    ctx->gpr[4] = rd(ctx, GAME_ITEM_PMT);
    ctx->gpr[0] = (u32)(i * 0x24);
    ctx->gpr[3] = rd(ctx, ctx->gpr[4] + PMT_PHOTON_COLOR_TABLE) + ctx->gpr[0];
}

/* PSO3_TItemEquip_GetPhotonColor(out, item) (original: 0x8007B068): the item's photon colour (+0x1F0;
 * -1: r2-0x729C, r2-0x72A0 x3). A blended entry (+0 = 1) mixes its two colours (+4, +0x14) by the
 * item's +0x1D0, its first channel replaced by TItemEquipBase_GetOwnerF608 unless that is r2-0x729C;
 * else the entry's first colour */
void port_TItemEquip_GetPhotonColor(CPUState* ctx) {
    const u32 out = ctx->gpr[3], it = ctx->gpr[4];
    const u32 f = port_frame_enter(ctx, 0x50);
    u32 s[3];
    stmw(ctx, f + 0x44, 29, s);
    ctx->gpr[29] = out; ctx->gpr[30] = it;
    const s32 h = (s16)mem_read16(ctx, it + ITEM_PHOTON_ID);
    if (h == -1) {
        R_LFS(1, GUEST_R2 - POOL_ONE); R_LFS(0, GUEST_R2 - POOL_ZERO);
        R_STFS(1, f + 8); R_STFS(0, f + 0xC); R_STFS(0, f + 0x10); R_STFS(0, f + 0x14);
        for (u32 i = 0; i < 0x10; i += 4) mem_write32(ctx, out + i, rd(ctx, f + 8 + i));
    } else {
        const u32 e = guest_call(ctx, PSO3_ItemPMT_GetPhotonColor, (u32)h);
        ctx->gpr[31] = e;
        if (rd(ctx, e) == PHOTON_ENTRY_BLEND) {
            guest_call(ctx, PSO3_TParticleCtrl_CopyRgba, f + 0x28, e + PHOTON_ENTRY_COL_A);
            guest_call(ctx, PSO3_TParticleCtrl_CopyRgba, f + 0x18, e + PHOTON_ENTRY_COL_B);
            R_LFS(1, f + 0x18); R_LFS(4, f + 0x28); R_LFS(6, f + 0x2C); R_LFS(0, f + 0x1C);
            R_FSUBS(3, 1, 4); R_LFS(5, it + ITEM_PHOTON_MIX); R_FSUBS(2, 0, 6);
            R_LFS(7, f + 0x30); R_LFS(1, f + 0x20);
            R_FMADDS(3, 5, 3, 4);
            R_LFS(4, f + 0x34); R_LFS(0, f + 0x24);
            R_FSUBS(1, 1, 7); R_STFS(3, f + 0x28); R_FSUBS(0, 0, 4);
            R_FMADDS(2, 5, 2, 6); R_FMADDS(1, 5, 1, 7); R_FMADDS(0, 5, 0, 4);
            R_STFS(2, f + 0x2C); R_STFS(1, f + 0x30); R_STFS(0, f + 0x34);
            guest_call(ctx, PSO3_TItemEquipBase_GetOwnerF608, it);
            R_LFS(0, GUEST_R2 - POOL_ONE);
            if (!(ctx->fpr[0] == ctx->fpr[1])) R_STFS(1, f + 0x28);
            for (u32 i = 0; i < 0x10; i += 4) mem_write32(ctx, out + i, rd(ctx, f + 0x28 + i));
        } else {
            for (u32 i = 0; i < 0x10; i += 4) mem_write32(ctx, out + i, rd(ctx, e + PHOTON_ENTRY_COL_A + i));
        }
    }
    lmw(ctx, 29, s);
    port_frame_leave(ctx, 0x50);
}
