/* effects_drwb.c - render: 15 port(s), split out of hand_drwb.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

/* `lis rX, hi` followed by `addi rY, rX, lo` (both as the disassembly prints them: signed) */
#define LISADDI(hi, lo) ((((u32)(hi) & 0xFFFFu) << 16) + (u32)(s32)(lo))

   /* (0, f1 x, f2 y, f3 z) */

/* ---- shared item-draw state (small data, r13-relative) ---- */
#define ITEM_COLOR_FLAGS  G_NJ_RENDER_MODE   /* current Nj color flags word (bit 0x10 = constant material) */

#define ITEM_COLOR_B      G_NJ_CONST_ATTR_A

#define ITEM_COLOR_C      G_NJ_CONST_ATTR_B

#define ITEM_SAVE_FLAGS   G_GAME_SAVED_RENDER_MODE   /* saved copies of the three words above */

#define ITEM_SAVE_B       G_ITEM_SAVE_B

#define ITEM_SAVE_C       G_ITEM_SAVE_C

#define NJ_RGBA_CUR       LISADDI(-0x7fac, -0x2c90)     /* the current material colour (4 floats) */

#define NJ_RGBA_SAVE      LISADDI(-0x7fb6, 0x660)       /* the buffer the originals save it into */

/* ---- constant-pool offsets (r2 - off) ---- */
#define CP_F32_0_0     0x7690   /* f32 0.0 */
#define CP_F32_640_0   0x768c   /* f32 640.0: screen width */
#define CP_F32_480_0   0x7688   /* f32 480.0: screen height */
#define CP_F32_NEG10_0 0x7684   /* f32 -10.0: depth passed to the strip draw in f1 */
#define CP_F32_10_0    0x7200   /* f32 10.0: node float +0x20 while the model draws */
#define CP_F32_1_0     0x71fc   /* f32 1.0: node float +0x20 after the draw */

/* ---- r13-relative globals (small data) ---- */
#define MAG_GROW_PHASE   SMALL_DATA(-0x5a8c)   /* phase counter the grow effect steps through */
#define MAG_GROW_CURRENT SMALL_DATA(-0x5a90)   /* the current TItemMagGrowEff, or 0 */

/* ---- field offsets ---- */
/* TDrawLineStepB (full-screen fade) */
enum { FADE_ALPHA_F = 0x1c, FADE_COLOR = 0x20, FADE_ALPHA_BYTE = 0x23 };
/* TItemMagGrowEff */
enum { MAGGROW_RECORDS = 0xcc, MAGGROW_STEP = 0x6c, MAGGROW_PHASES = 0x70, MAGGROW_MATERIAL = 0xb8,
       MAGGROW_RECORD_SIZE = 8, MAGGROW_FLAG_ACTIVE = 0x20, NJ_FLAG_CONST_MATERIAL = 0x10 };
/* TItemEquip / TItemDualTrail: owner and its flag word (tested through TestFlags1C0) */
enum { EQUIP_OWNER = 0xf0, EQUIP_VT_DRAW_PREP = 0xdc };
/* TShootModelRenderer A/B */
enum { SHOOT_POS = 0x1c, SHOOT_ROT_X = 0x28, SHOOT_ROT_Y = 0x2c, SHOOT_MODEL = 0x58, SHOOT_TEXLIST = 0x5c,
       SHOOT_MODEL_CHILD = 0x2c, SHOOT_NODE_PTR = 0x30, SHOOT_NODE_FLOAT = 0x20, SHOOT_PITCH_BIAS = 0x4000 };
/* vtable slot of TTaskBase-derived objects, and of TEnvMap draws */
enum { OBJ_VTABLE = 0x18, ENVMAP_VTABLE = 4 };

/* ---- callee addresses ---- */
static const u32 K_Heap_Free            = PSO3_Heap_Free;

static const u32 K_TTaskBase_Dtor       = PSO3_TTaskBase_Dtor;

   /* (this, flag) */
static const u32 K_Gx_ResetFullScreenView = PSO3_Gx_ResetFullScreenView_8001E7A8;

static const u32 K_Gx_ApplyScreenShift  = PSO3_Gx_ApplyScreenShift_8001E674;

static const u32 K_Nj_ColorBlendingMode = PSO3_Nj_ColorBlendingMode_8038B390;

   /* (which, mode) */
static const u32 K_Gfx_DrawColoredStrip2D = PSO3_Gfx_DrawColoredStrip2D_800FC024;

static const u32 K_Nj_PushMatrix        = PSO3_Nj_PushMatrix_803881B4;

static const u32 K_Nj_PopMatrix         = PSO3_Nj_PopMatrix_80388200;

static const u32 K_Nj_RotateX           = PSO3_Nj_RotateX_80387D2C;

   /* (0, angle) */
static const u32 K_Nj_RotateY           = PSO3_Nj_RotateY_80387898;

static const u32 K_Nj_RotateZ           = PSO3_Nj_RotateZ_80387920;

 /* (id, &entry, &aux) */
static const u32 K_TParticleCtrl_CopyRgba = PSO3_TParticleCtrl_CopyRgba_80035654;

static const u32 K_Fog_Disable          = PSO3_Fog_Disable_800FB938;

static const u32 K_Fog_Enable           = PSO3_Fog_Enable_800FB95C;

static const u32 K_Nj_SetTexListIfNotNull = PSO3_Nj_SetTexListIfNotNull_80149E50;

static const u32 K_Nj_Translate         = PSO3_Nj_Translate_80388288;

   /* (vec3*) */
static const u32 K_Nj_SetConstantMaterial = PSO3_Nj_SetConstantMaterial_8038D528;

static const u32 K_Nj_DrawObject        = PSO3_Nj_DrawObject_80389B50;

static const u32 K_Nj_RotateXYZ = PSO3_Nj_RotateXYZ_80388080;

static const u32 K_TItemMag_TestFlags64        = PSO3_TItemMag_TestFlags64;

   /* (obj, mask) */
static const u32 K_TItemMag_OrFlags64          = PSO3_TItemMag_OrFlags64;

static const u32 K_TItemMagGrowEff_ClearFlags64 = PSO3_TItemMagGrowEff_ClearFlags64;

static const u32 K_Record_CheckTopBitsE0  = PSO3_Record_CheckTopBitsE0;

static const u32 K_Object_Mask0_7         = PSO3_Object_Mask0_7;

static const u32 K_Object_GetByte0Bit4    = PSO3_Object_GetByte0Bit4;

static const u32 K_Object_GetByte0Bit5    = PSO3_Object_GetByte0Bit5;

static const u32 K_Object_GetByte0Bit6    = PSO3_Object_GetByte0Bit6;

static const u32 K_Object_GetScaledShort  = PSO3_Object_GetScaledShort;

static const u32 K_Nj_DrawMotionEnvMap = PSO3_Nj_DrawMotionEnvMap_80393F14;

    /* (obj, anim, f1 frame) */
static const u32 K_Nj_Func8038AFC8 = 0x8038AFC8u;

static const u32 K_TItemShootModel_IsValid = PSO3_TItemShootModel_IsValid;

/* =====================================================================================
 *  Weapon / equipment item draws (TItemEquip family)
 * ===================================================================================== */

static const u32 K_TItemEquip_DrawModel      = PSO3_TItemEquip_DrawModel_8007B67C;

 /* (this, out3*) */
static const u32 K_TItemEquip_CallWithSlot   = PSO3_TItemEquip_CallWithSlot_8007B970;

   /* (this, slot) */
static const u32 K_TItemEffCane_TestFlags1C0 = PSO3_TItemEffCane_TestFlags1C0_80063BCC;

   /* (this, node, out3*) -> found */
static const u32 K_TItemShootModel_Dtor      = PSO3_TItemShootModel_Dtor;

static const u32 K_Nj_DrawObjectEnvMap = PSO3_Nj_DrawObjectEnvMap_80393ADC;

static const u32 K_SysFree = PSO3_SysFree_8002C634;

static const u32 K_TEnvMapObjectDraw_Dtor = PSO3_TEnvMapObjectDraw_Dtor;

static const u32 K_Object_GetFloatC = PSO3_Object_GetFloatC;

static const u32 K_TEnvMapMotionDraw_GetField8 = PSO3_TEnvMapMotionDraw_GetField8;

static const u32 K_TEnvMapObjectDraw_GetField0 = PSO3_TEnvMapObjectDraw_GetField0;

/* ---- SKIPPED (not ported) ----
 * 0x8007F018 PSO3_TItemSwingHelperWeapon_ApplyDrawTransform (33 ins): a computed branch (bctr) through
 * the 7-entry jump table at LISADDI(-0x7fbc, 0x1810) indexed by the item phase; the table contents are
 * not readable from the code (the five targets are RotateY(+0x208), BeginNoFog, RotateY(-(+0x208)),
 * BeginNoFog, BeginNoFog in address order, but the index -> target mapping is unverified).
 */

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 pl(CPUState* c, u32 off) { return (f64)g_f32(c, GUEST_R2 - off); }

       /* lfs fD, -off(r2) */
static f64 lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

static void setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

/* an unsigned int through 2^52 (words 0x43300000, v) */
static f64 bias_u(CPUState* c, u32 at, u32 v) {
    g_w32(c, at, 0x43300000u); g_w32(c, at + 4, v);
    return (f64)(f32)(f64)v;
}

/* fctiwz f, v then stfd f, at(r1): the 64-bit result goes to `at`; returns its low word */
static u32 ctiwz(CPUState* c, f64 v, u32 at) {
    u64 r = 0;
    if (!ppc_fctiw(c, v, true, &r)) port_branch("drwb: float conversion refused");
    g_w32(c, at, (u32)(r >> 32)); g_w32(c, at + 4, (u32)r);
    return (u32)r;
}

/* a virtual call `lwz r12,0x18(this); lwz r12,off(r12); mtctr; bctrl` on the object's vtable (+0x18) */
static u32 vcall18(CPUState* ctx, u32 obj, u32 off) {
    const u32 fn = g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + off);
    ctx->gpr[12] = fn;
    return guest_call(ctx, fn, obj);
}

/* save / restore the three item colour words, as the item draws do around a model draw */
static void item_colors_save(CPUState* ctx) {
    g_w32(ctx, ITEM_SAVE_FLAGS, g_u32(ctx, ITEM_COLOR_FLAGS));
    g_w32(ctx, ITEM_SAVE_B, g_u32(ctx, ITEM_COLOR_B));
    g_w32(ctx, ITEM_SAVE_C, g_u32(ctx, ITEM_COLOR_C));
}

static void item_colors_restore(CPUState* ctx) {
    g_w32(ctx, ITEM_COLOR_B, g_u32(ctx, ITEM_SAVE_B));
    g_w32(ctx, ITEM_COLOR_C, g_u32(ctx, ITEM_SAVE_C));
    g_w32(ctx, ITEM_COLOR_FLAGS, g_u32(ctx, ITEM_SAVE_FLAGS));
}

static void clr_word(CPUState* ctx, u32 p, u32 bits) { g_w32(ctx, p, g_u32(ctx, p) & ~bits); }

/* the shoot-model renderer destructors: set the vtable (+0x18), run the TItemShootModel destructor
 * (flag 0), free when (s16)flag > 0; return this */
static void shoot_renderer_dtor(CPUState* ctx, u32 vtable) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, vtable);
        guest_call(ctx, K_TItemShootModel_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, K_Heap_Free, self);
    }
    ctx->gpr[3] = self;
}

/* =====================================================================================
 *  Line step, disc error sprite, small-font name tags
 * ===================================================================================== */

/* PSO3_TDrawLineStepC_Dtor(this, flag) (original: 0x8004BCD4, 22 ins): destructor.  For a non-null
 * object sets its vtable (+0x18) to the TDrawLineStepC one, runs the TTaskBase destructor
 * (flag 0) and, when (s16)flag > 0, frees the object.  Returns `this`. */
void port_TDrawLineStepC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, LISADDI(-0x7fbc, -0x7068));
        guest_call(ctx, K_TTaskBase_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, K_Heap_Free, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TDrawLineStepB_Render(this) (original: 0x8004BD8C, 77 ins): draws a full-screen fade as a
 * 2D strip.  The byte at +0x23 = trunc(float +0x1C); the strip is built in the frame (a descriptor
 * { verts*, colors*, 0, 4 } at +0x18, the colors at +8, the four x/y vertices at +0x28) and drawn
 * (Gfx_DrawColoredStrip2D) only when that byte is not 0.0.  Draws. */
void port_TDrawLineStepB_Render(CPUState* ctx) {
    enum { FRAME = 0x60, DESC = 0x18, COLORS = 8, VERTS = 0x28, STK_CONV = 0x48, STK_BIAS = 0x50 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Gx_ResetFullScreenView);
    guest_call(ctx, K_Nj_ColorBlendingMode, 0, 8);
    guest_call(ctx, K_Nj_ColorBlendingMode, 1, 6);
    g_w32(ctx, sp + DESC + 0, sp + VERTS);
    g_w32(ctx, sp + DESC + 4, sp + COLORS);
    g_w32(ctx, sp + DESC + 8, 0);
    g_w32(ctx, sp + DESC + 12, 4);
    /* f3 = 0.0, f2 = 640.0 (width), f0 = 480.0 (height): the screen corners */
    const f64 f3 = pl(ctx, CP_F32_0_0), f2 = pl(ctx, CP_F32_640_0), f0 = pl(ctx, CP_F32_480_0);
    /* the 2^52 bias word for the int<->float conversions */
    g_w32(ctx, sp + STK_BIAS, 0x43300000u);
    const u32 amount = ctiwz(ctx, lfs(ctx, self + FADE_ALPHA_F), sp + STK_CONV);
    g_w8(ctx, self + FADE_ALPHA_BYTE, amount);
    const u32 color = g_u32(ctx, self + FADE_COLOR);
    /* the four corners (0,0) (640,0) (640,480) (0,480), all one colour */
    stfs(ctx, sp + VERTS + 0x00, f3); stfs(ctx, sp + VERTS + 0x04, f3); g_w32(ctx, sp + COLORS + 0, color);
    stfs(ctx, sp + VERTS + 0x08, f2); stfs(ctx, sp + VERTS + 0x0c, f3); g_w32(ctx, sp + COLORS + 4, color);
    stfs(ctx, sp + VERTS + 0x10, f2); stfs(ctx, sp + VERTS + 0x14, f0); g_w32(ctx, sp + COLORS + 8, color);
    stfs(ctx, sp + VERTS + 0x18, f3); stfs(ctx, sp + VERTS + 0x1c, f0); g_w32(ctx, sp + COLORS + 12, color);
    const f64 cur = bias_u(ctx, sp + STK_BIAS, g_u8(ctx, self + FADE_ALPHA_BYTE));
    if (!(f3 == cur)) {
        setf(ctx, 1, pl(ctx, CP_F32_NEG10_0));
        /* draw only when the alpha byte is not 0.0 */
        guest_call(ctx, K_Gfx_DrawColoredStrip2D, sp + DESC, 4, 0x16);
    }
    guest_call(ctx, K_Gx_ApplyScreenShift);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TItemMagGrowEff_Draw(this) (original: 0x8006FD6C, 99 ins): the mag grow effect.  For its two
 * 8-byte records at +0xCC / +0xD4 that are not "top bits E0" and whose phase (low 3 bits) equals the
 * global phase r13-0x5A8C: rotates by the scaled short about X (bit 4), else Y (bit 5), else Z
 * (bit 6).  Then, when the global phase equals the frame table word +0x70 + 4*(+0x6C): the first time
 * (flag 0x20 clear) sets the constant-material flag, material +0xB8, fog off and flag 0x20; and steps
 * the +0x6C index up to 2.  Otherwise, when flag 0x20 is set: fog on, colour state restored and the
 * flag cleared.  Draws. */
void port_TItemMagGrowEff_Draw(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    for (u32 i = 0; i < 2; i++) {
        /* the two phase records */
        const u32 rec = self + MAGGROW_RECORDS + i * MAGGROW_RECORD_SIZE;
        if (guest_call(ctx, K_Record_CheckTopBitsE0, rec) != 0) continue;
        const u32 phase = guest_call(ctx, K_Object_Mask0_7, rec);
        if (g_u32(ctx, MAG_GROW_PHASE) != phase) continue;
        if (guest_call(ctx, K_Object_GetByte0Bit4, rec) != 0) {
            guest_call(ctx, K_Nj_RotateX, 0, guest_call(ctx, K_Object_GetScaledShort, rec));
        } else if (guest_call(ctx, K_Object_GetByte0Bit5, rec) != 0) {
            guest_call(ctx, K_Nj_RotateY, 0, guest_call(ctx, K_Object_GetScaledShort, rec));
        } else if (guest_call(ctx, K_Object_GetByte0Bit6, rec) != 0) {
            guest_call(ctx, K_Nj_RotateZ, 0, guest_call(ctx, K_Object_GetScaledShort, rec));
        }
    }
    /* the frame table: the effect acts when the global phase reaches its current step */
    const u32 index = g_u32(ctx, self + MAGGROW_STEP);
    const u32 want = g_u32(ctx, self + index * 4 + MAGGROW_PHASES);
    if (g_u32(ctx, MAG_GROW_PHASE) == want) {
        if (guest_call(ctx, K_TItemMag_TestFlags64, self, MAGGROW_FLAG_ACTIVE) == 0) {
            /* first time: constant material on, fog off, mark active */
            g_w32(ctx, ITEM_COLOR_FLAGS, g_u32(ctx, ITEM_COLOR_FLAGS) | NJ_FLAG_CONST_MATERIAL);
            guest_call(ctx, K_Nj_SetConstantMaterial, self + MAGGROW_MATERIAL);
            guest_call(ctx, K_Fog_Disable);
            guest_call(ctx, K_TItemMag_OrFlags64, self, MAGGROW_FLAG_ACTIVE);
        }
        /* step the index up to 2 */
        const u32 cur = g_u32(ctx, self + MAGGROW_STEP);
        if (cur != 2) g_w32(ctx, self + MAGGROW_STEP, cur + 1);
    } else if (guest_call(ctx, K_TItemMag_TestFlags64, self, MAGGROW_FLAG_ACTIVE) != 0) {
        /* phase passed while active: fog on, restore the colour state, clear the flag */
        guest_call(ctx, K_Fog_Enable);
        guest_call(ctx, K_TParticleCtrl_CopyRgba, NJ_RGBA_CUR, NJ_RGBA_SAVE);
        g_w32(ctx, ITEM_COLOR_FLAGS, g_u32(ctx, ITEM_SAVE_FLAGS));
        guest_call(ctx, K_TItemMagGrowEff_ClearFlags64, self, MAGGROW_FLAG_ACTIVE);
    }
}

/* PSO3_TItemMagGrowEff_Draw_Thunk(arg) (original: 0x8006FF6C, 16 ins): when the current grow effect
 * (r13-0x5A90) is set, draws it (Draw(effect, arg)) and advances the phase counter r13-0x5A8C. */
void port_TItemMagGrowEff_Draw_Thunk(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    ctx->gpr[4] = arg;
    const u32 eff = g_u32(ctx, MAG_GROW_CURRENT);
    if (eff != 0) {
        guest_call(ctx, PSO3_TItemMagGrowEff_Draw, eff, arg);
        g_w32(ctx, MAG_GROW_PHASE, g_u32(ctx, MAG_GROW_PHASE) + 1);
    }
}

/* PSO3_TItemDualTrail_RenderModelPass2(this) (original: 0x8007A9D0, 51 ins): with an owner (+0xF0)
 * whose flag word (+0x1C0) has both bits 0xC set and neither 0x80 nor 0x1000: virtual +0xDC, then
 * with flag 0x400 draws slots 0x30 and 0x23, else DrawModel unless flag 1.  Draws. */
void port_TItemDualTrail_RenderModelPass2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (g_u32(ctx, self + EQUIP_OWNER) == 0) return;
    if (guest_call(ctx, K_TItemEffCane_TestFlags1C0, self, 0xc) != 0xc) return;
    if (guest_call(ctx, K_TItemEffCane_TestFlags1C0, self, 0x80) != 0) return;
    if (guest_call(ctx, K_TItemEffCane_TestFlags1C0, self, 0x1000) != 0) return;
    vcall18(ctx, self, EQUIP_VT_DRAW_PREP);
    if (guest_call(ctx, K_TItemEffCane_TestFlags1C0, self, 0x400) != 0) {
        guest_call(ctx, K_TItemEquip_CallWithSlot, self, 0x30);
        guest_call(ctx, K_TItemEquip_CallWithSlot, self, 0x23);
    } else if (guest_call(ctx, K_TItemEffCane_TestFlags1C0, self, 1) == 0) {
        guest_call(ctx, K_TItemEquip_DrawModel, self);
    }
}

/* PSO3_TShootModelRendererA_Dtor(this, flag) (original: 0x8007C238, 22 ins): see shoot_renderer_dtor. */
void port_TShootModelRendererA_Dtor(CPUState* ctx) { shoot_renderer_dtor(ctx, LISADDI(-0x7fbc, 0x1e0)); }

/* PSO3_TShootModelRendererA_Render(this) (original: 0x8007C290, 36 ins): valid, with model (+0x58) and
 * texture list (+0x5C): matrix, fog off, texture list, translate +0x1C, XYZ rotation +0x28, draw,
 * fog on, pop.  Draws. */
void port_TShootModelRendererA_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_TItemShootModel_IsValid, self) == 0) return;
    if (g_u32(ctx, self + SHOOT_MODEL) == 0) return;
    if (g_u32(ctx, self + SHOOT_TEXLIST) == 0) return;
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Fog_Disable);
    guest_call(ctx, K_Nj_SetTexListIfNotNull, g_u32(ctx, self + SHOOT_TEXLIST));
    guest_call(ctx, K_Nj_Translate, self + SHOOT_POS);
    guest_call(ctx, K_Nj_RotateXYZ, self + SHOOT_ROT_X, 1);
    guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, self + SHOOT_MODEL));
    guest_call(ctx, K_Fog_Enable);
    guest_call(ctx, K_Nj_PopMatrix);
}

/* PSO3_TShootModelRendererB_Dtor(this, flag) (original: 0x8007F368, 22 ins): see shoot_renderer_dtor. */
void port_TShootModelRendererB_Dtor(CPUState* ctx) { shoot_renderer_dtor(ctx, LISADDI(-0x7fbc, 0x1928)); }

/* PSO3_TShootModelRendererB_Render(this) (original: 0x8007F3C0, 44 ins): valid, with model and
 * texture list: clears flag 4 in the model's child node word and sets the float +0x20 there to one
 * constant, draws the model translated (+0x1C), yawed (+0x2C) and pitched (+0x28 - 0x4000), then
 * sets that float to a second constant.  Draws. */
void port_TShootModelRendererB_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_TItemShootModel_IsValid, self) == 0) return;
    const u32 model = g_u32(ctx, self + SHOOT_MODEL);
    if (model == 0) return;
    if (g_u32(ctx, self + SHOOT_TEXLIST) == 0) return;
    /* the model's child node word block */
    const u32 node = g_u32(ctx, g_u32(ctx, model + SHOOT_MODEL_CHILD) + SHOOT_NODE_PTR);
    const f64 c0 = pl(ctx, CP_F32_10_0);
    /* clear flag 4 there and set its float to 10.0 for the draw */
    clr_word(ctx, node, 4);
    stfs(ctx, node + SHOOT_NODE_FLOAT, c0);
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_SetTexListIfNotNull, g_u32(ctx, self + SHOOT_TEXLIST));
    guest_call(ctx, K_Nj_Translate, self + SHOOT_POS);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, self + SHOOT_ROT_Y));
    guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, self + SHOOT_ROT_X) - SHOOT_PITCH_BIAS);
    guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, self + SHOOT_MODEL));
    guest_call(ctx, K_Nj_PopMatrix);
    /* back to 1.0 */
    stfs(ctx, node + SHOOT_NODE_FLOAT, pl(ctx, CP_F32_1_0));
}

/* PSO3_TEnvMapMotionDraw_Dtor(this, flag) (original: 0x8009FD3C, 22 ins): vtable (+4) =
 * LISADDI(-0x7fbc,0x6E70), base destructor TEnvMapObjectDraw_Dtor(this, 0), SysFree when
 * (s16)flag > 0; returns this. */
void port_TEnvMapMotionDraw_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + ENVMAP_VTABLE, LISADDI(-0x7fbc, 0x6e70));
        guest_call(ctx, K_TEnvMapObjectDraw_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, K_SysFree, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TEnvMapObjectDraw_Dtor(this, flag) (original: 0x8009FD94, 18 ins): vtable (+4) =
 * LISADDI(-0x7fbc,0x6E80); SysFree(this) when (s16)flag > 0; returns this. */
void port_TEnvMapObjectDraw_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + ENVMAP_VTABLE, LISADDI(-0x7fbc, 0x6e80));
        if ((s16)flag > 0) guest_call(ctx, K_SysFree, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TEnvMapMotionDraw_DrawMotionEnvMap(this) (original: 0x8009FDFC, 22 ins): Nj_DrawMotionEnvMap(
 * GetField0(this), GetField8(this), f1 = Object_GetFloatC(this)).  Draws. */
void port_TEnvMapMotionDraw_DrawMotionEnvMap(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_Object_GetFloatC, self);
    const f64 frame = ctx->fpr[1];
    const u32 motion = guest_call(ctx, K_TEnvMapMotionDraw_GetField8, self);
    const u32 obj = guest_call(ctx, K_TEnvMapObjectDraw_GetField0, self);
    setf(ctx, 1, frame);
    ctx->gpr[3] = guest_call(ctx, K_Nj_DrawMotionEnvMap, obj, motion);
}

/* PSO3_TEnvMapObjectDraw_DrawObjectEnvMap(this) (original: 0x8009FFB0, 9 ins): Nj_DrawObjectEnvMap(
 * GetField0(this)).  Draws. */
void port_TEnvMapObjectDraw_DrawObjectEnvMap(CPUState* ctx) {
    const u32 obj = guest_call(ctx, K_TEnvMapObjectDraw_GetField0, ctx->gpr[3]);
    ctx->gpr[3] = guest_call(ctx, K_Nj_DrawObjectEnvMap, obj);
}

/* PSO3_TScreenFade_EndDraw_RestoreState() (original: 0x800B2BC0, 18 ins): restores the Nj colour
 * (CopyRgba(current, saved)) and the three saved colour words. */
void port_TScreenFade_EndDraw_RestoreState(CPUState* ctx) {
    guest_call(ctx, K_TParticleCtrl_CopyRgba, NJ_RGBA_CUR, NJ_RGBA_SAVE);
    item_colors_restore(ctx);
}

/* PSO3_TScreenFade_BeginDraw_ConstMaterial(material) (original: 0x800B2C08, 32 ins): saves the three
 * colour words and the Nj colour, sets colour flags |= 0x8021, the constant material `material`
 * and Nj func 0x8038AFC8(1, 4, 5, 0). */
void port_TScreenFade_BeginDraw_ConstMaterial(CPUState* ctx) {
    const u32 mat = ctx->gpr[3];
    item_colors_save(ctx);
    guest_call(ctx, K_TParticleCtrl_CopyRgba, NJ_RGBA_SAVE, NJ_RGBA_CUR);
    g_w32(ctx, ITEM_COLOR_FLAGS, g_u32(ctx, ITEM_COLOR_FLAGS) | 0x8021);
    guest_call(ctx, K_Nj_SetConstantMaterial, mat);
    ctx->gpr[3] = guest_call(ctx, K_Nj_Func8038AFC8, 1, 4, 5, 0);
}
