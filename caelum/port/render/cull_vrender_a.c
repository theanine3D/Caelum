/* cull_vrender_a.c - draft ports of two methods that ask the object "are you on screen?"
 * through VIRTUAL SLOT 10 of its vtable.
 *
 * The slot-10 call, as the original makes it:
 *     lwz r12,0x18(obj)      ; vtable pointer of the object (obj+0x18)
 *     lwz r12,0x28(r12)      ; slot 10 = vtable + 0x28
 *     mtctr r12 ; bctrl      ; r3 = obj, f1 and f2 = two floats, result in r3 (non-zero = on screen)
 * For most objects this is the game's on-screen test (TItem_IsSphereOnScreen family): the object's
 * centre is moved into view space; it is rejected when it is behind the camera plane or farther than
 * f1 in front of it; otherwise a point shifted sideways by f2 world units is projected to the 640 x 480
 * screen and rejected when it falls off the left / right edge.  So:
 *     f1 = depth range (view distance up to which the object counts as visible)
 *     f2 = sideways half-extent in world units (margin at the screen edge)
 * Classes may override slot 10; the port reads the slot from guest memory like the original, so an
 * override keeps working. */

#include "port.h"

#define R2F(off) g_f32(ctx, GUEST_R2 + (u32)(s32)(off))  /* float constant pool: `off(r2)` */

enum {
    SD_RENDER_FLAGS   = -0x3194,   /* Ninja render-mode flag word */
    SD_SAVED_FLAGS    = -0x58A8,   /* scratch: render flags saved during a draw */
    SD_COLOR_A        = -0x319C,   /* colour word A (saved/restored around the draw) */
    SD_COLOR_B        = -0x31A0,   /* colour word B */
    SD_SAVED_COLOR_A  = -0x58A4,   /* scratch copy of colour word A */
    SD_SAVED_COLOR_B  = -0x58A0,   /* scratch copy of colour word B */
    SD_FOG_VOLUME_OBJ = -0x7FA8    /* Ninja object (sphere) used for the debug volume */
};

/* Fog-collision debug volume: three 16-byte colour records in the data section, and the flag/attr words. */
#define FOGVOL_COLOR_REC_A   G_FOGVOL_COLOR_REC_A   /* record copied to sp+0x28, used for type 0 */
#define FOGVOL_COLOR_REC_B   G_FOGVOL_COLOR_REC_B   /* record copied to sp+0x18, used for type 3 */
#define FOGVOL_COLOR_REC_C   G_FOGVOL_COLOR_REC_C   /* record copied to sp+8, used for types 1/2/4/5 */
#define NJ_FLAGS_DEBUG_DRAW  0x810u        /* render-flag bits ORed in while the volume is drawn */
#define NJ_CONST_ATTR_AND    0xFF00u       /* SetConstantAttr: first argument */
#define NJ_CONST_ATTR_OR     0x800u        /* SetConstantAttr: second argument */
#define FOG_TYPE_RED_SET     3             /* type value that selects record B (type 0 selects A) */
#define FOG_TYPE_MAX         6             /* types 1..5 (except 3) select record C */

enum { OBJ_POS = 0x38, OBJ_VTABLE = 0x18, VSLOT_ON_SCREEN = 0x28 };

static const u32 K_Nj_PushMatrix          = PSO3_Nj_PushMatrix_803881B4;
static const u32 K_Nj_PopMatrix           = PSO3_Nj_PopMatrix_80388200;
static const u32 K_Nj_Translate           = PSO3_Nj_Translate_80388288;
static const u32 K_Nj_Scale               = PSO3_Nj_Scale_803871E0;
static const u32 K_Nj_DrawObjectEnvMap    = PSO3_Nj_DrawObjectEnvMap_80393ADC;
static const u32 K_Nj_SetConstantMaterial = PSO3_Nj_SetConstantMaterial_8038D528;
static const u32 K_Nj_SetConstantAttr     = PSO3_Nj_SetConstantAttr_8038D51C;
static const u32 K_TParticleCtrl_CopyRgba = PSO3_TParticleCtrl_CopyRgba_80035654;

/* float argument register as lfs leaves it (both lanes) */
static void set_f(CPUState* ctx, int n, f32 v) { ctx->fpr[n] = (f64)v; ctx->ps1[n] = (f64)v; }

/* Virtual slot 10 of `obj` with r3 = obj, f1 = range, f2 = half-extent; non-zero = on screen. */
static u32 call_on_screen_slot10(CPUState* ctx, u32 obj, f32 f1, f32 f2) {
    set_f(ctx, 1, f1);
    set_f(ctx, 2, f2);
    const u32 fn = g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + VSLOT_ON_SCREEN);
    ctx->gpr[12] = fn;
    return guest_call(ctx, fn, obj);
}

/* PSO3_TObjFogCollision_DrawDebugVolume(this) (original: 0x800AFB84, 114 ins): draws the debug
 * volume of a fog-collision object: a sphere (Ninja object at r13-0x7FA8) at +0x38, env-mapped, in
 * a colour chosen by the type word (+0x90).
 * CULLING: slot 10 with f1 = 150.0 (r2-0x6D04, depth range) and f2 = the float at +0x68 (the
 * volume's radius, used as sideways half-extent); nothing happens when it fails.
 * DRAWS (when visible): copies three 16-byte colour records from 0x803EBDAC / BDBC / BDCC into the
 * frame (sp+0x28 / +0x18 / +8); saves the render flags (r13-0x58A8); CopyRgba(0x804A0660,
 * 0x8053D370); saves colour words A/B and sets render flags |= 0x810; SetConstantAttr(0xFF00,
 * 0x800); constant material by type: 0 -> sp+0x28, 3 -> sp+0x18, 1/2/4/5 -> sp+8, other none;
 * matrix push, translate +0x38, Scale(0, s, 3.0, s) with s = 0.5 * radius, DrawObjectEnvMap(sphere),
 * pop; colour words and particle colours (CopyRgba(0x8053D370, 0x804A0660)) and flags restored.
 * f31 (s) of the original is a C local here.  Host-side effect: draws. */
void port_TObjFogCollision_DrawDebugVolume(CPUState* ctx) {
    enum { FRAME = 0x60, FOG_RADIUS = 0x68, FOG_TYPE = 0x90, REC_A = 0x28, REC_B = 0x18, REC_C = 8 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    /* culling: only draw when the object passes its slot-10 on-screen test */
    if (call_on_screen_slot10(ctx, self, R2F(-0x6D04) /* 150.0 */, g_f32(ctx, self + FOG_RADIUS)) != 0) {
        /* visible: remember the render flags, then copy the three colour records into the frame */
        const u32 flags = g_u32(ctx, SMALL_DATA(SD_RENDER_FLAGS));
        const u32 col_a = FOGVOL_COLOR_REC_A, col_b = FOGVOL_COLOR_REC_B, col_c = FOGVOL_COLOR_REC_C;
        for (u32 i = 0; i < 4; i++) g_w32(ctx, sp + REC_A + i * 4, g_u32(ctx, col_a + i * 4));
        for (u32 i = 0; i < 4; i++) g_w32(ctx, sp + REC_B + i * 4, g_u32(ctx, col_b + i * 4));
        for (u32 i = 0; i < 4; i++) g_w32(ctx, sp + REC_C + i * 4, g_u32(ctx, col_c + i * 4));
        /* save state and switch to the debug-draw render mode */
        g_w32(ctx, SMALL_DATA(SD_SAVED_FLAGS), flags);
        guest_call(ctx, K_TParticleCtrl_CopyRgba, G_GAME_RSTATE_BASE, G_NJ_ENV_VALUE);
        g_w32(ctx, SMALL_DATA(SD_SAVED_COLOR_A), g_u32(ctx, SMALL_DATA(SD_COLOR_A)));
        g_w32(ctx, SMALL_DATA(SD_SAVED_COLOR_B), g_u32(ctx, SMALL_DATA(SD_COLOR_B)));
        g_w32(ctx, SMALL_DATA(SD_RENDER_FLAGS), g_u32(ctx, SMALL_DATA(SD_RENDER_FLAGS)) | NJ_FLAGS_DEBUG_DRAW);
        guest_call(ctx, K_Nj_SetConstantAttr, NJ_CONST_ATTR_AND, NJ_CONST_ATTR_OR);
        /* pick the constant material by the volume's type word */
        const s32 type = g_s32(ctx, self + FOG_TYPE);
        if (type == FOG_TYPE_RED_SET)                   guest_call(ctx, K_Nj_SetConstantMaterial, sp + REC_B);
        else if (type == 0)              guest_call(ctx, K_Nj_SetConstantMaterial, sp + REC_A);
        else if (type > 0 && type < FOG_TYPE_MAX)   guest_call(ctx, K_Nj_SetConstantMaterial, sp + REC_C);
        /* draw the sphere at the object position, scaled by half the radius */
        guest_call(ctx, K_Nj_PushMatrix);
        const f32 half_radius = R2F(-0x6D00) /* 0.5 */ * g_f32(ctx, self + FOG_RADIUS);   /* f31 */
        guest_call(ctx, K_Nj_Translate, self + OBJ_POS);
        ctx->fpr[1] = (f64)half_radius;                  /* fmr f1,f31: lane 0 only */
        ctx->ps1[1] = (f64)R2F(-0x6D00);                 /* lane 1 keeps the lfs of 0.5 */
        set_f(ctx, 2, R2F(-0x6D08) /* 3.0 */);
        ctx->fpr[3] = (f64)half_radius;                  /* fmr f3,f31 */
        guest_call(ctx, K_Nj_Scale, 0);
        guest_call(ctx, K_Nj_DrawObjectEnvMap, g_u32(ctx, SMALL_DATA(SD_FOG_VOLUME_OBJ)));
        guest_call(ctx, K_Nj_PopMatrix);
        /* restore colour words, particle colours and render flags */
        g_w32(ctx, SMALL_DATA(SD_COLOR_A), g_u32(ctx, SMALL_DATA(SD_SAVED_COLOR_A)));
        g_w32(ctx, SMALL_DATA(SD_COLOR_B), g_u32(ctx, SMALL_DATA(SD_SAVED_COLOR_B)));
        guest_call(ctx, K_TParticleCtrl_CopyRgba, G_NJ_ENV_VALUE, G_GAME_RSTATE_BASE);
        g_w32(ctx, SMALL_DATA(SD_RENDER_FLAGS), g_u32(ctx, SMALL_DATA(SD_SAVED_FLAGS)));
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TObjCardCityDoor_CheckRangeViaSlot10(this) (original: 0x800B9174, 14 ins): the card-city
 * door's on-screen / range test: returns the slot-10 result for this door with f1 = float +0x14
 * (depth range) and f2 = float +0x18 (sideways half-extent) of the door's parameter record
 * (pointer at +0xB8).  r3 = non-zero when on screen.  Draws nothing itself. */
void port_TObjCardCityDoor_CheckRangeViaSlot10(CPUState* ctx) {
    enum { FRAME = 0x10, DOOR_PARAMS = 0xB8, PARAM_RANGE = 0x14, PARAM_EXTENT = 0x18 };
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, FRAME);
    /* range and extent come from the door's parameter record; the slot-10 result is the return value */
    const u32 params = g_u32(ctx, self + DOOR_PARAMS);
    ctx->gpr[3] = call_on_screen_slot10(ctx, self, g_f32(ctx, params + PARAM_RANGE), g_f32(ctx, params + PARAM_EXTENT));
    port_frame_leave(ctx, FRAME);
}
