/* online6.c - online/lobby ports, batch 6: lobby motion set, login/confirm screens, lobby butterfly,
 * lobby main object (sign, attached objects), lobby mode tracker, lobby pumpkin (Kabocha).
 * See port.h for the rules of a port. Skipped: 0x801CFACC PSO3_TObjButterflyLobby_Update (603 instructions). */

#include "port.h"

#include <stdio.h>

#define LISADDI(hi, lo) ((((u32)(hi) & 0xFFFFu) << 16) + (u32)(s32)(lo))
void port_PlyMotionSet_Lobby_Dtor(CPUState* ctx);
void port_PlyMotionSet_Lobby_Ctor(CPUState* ctx);
void port_TAdEnterBaseGC_SaveLoginFields(CPUState* ctx);
void port_TAdExNetConfirmGC_Dtor(CPUState* ctx);
void port_TAdExNetConfirmGC_Ctor(CPUState* ctx);
void port_TObjButterflyLobby_InitFlight(CPUState* ctx);
void port_TObjButterflyLobby_UpdateVisibility(CPUState* ctx);
void port_TObjButterflyLobby_Dtor(CPUState* ctx);
void port_TObjButterflyLobby_Ctor(CPUState* ctx);
void port_TObjButterflyLobby_Create(CPUState* ctx);
void port_Lobby_GetValidMode598C_Thunk3(CPUState* ctx);
void port_TLobbyModeTracker_Update(CPUState* ctx);
void port_TLobbyModeTracker_Dtor(CPUState* ctx);
void port_TObjLobby_BaseCtorFromMode(CPUState* ctx);
void port_LoadObjLobbyMainGvm(CPUState* ctx);
void port_TObjLobbyMain_GetLobbyMode(CPUState* ctx);
void port_TObjLobbyMain_ApplyModeVariant(CPUState* ctx);
void port_TObjLobbyMain_SetVariantFromIndex(CPUState* ctx);
void port_TObjLobbyMain_PlaceAttachedObjects(CPUState* ctx);
void port_TObjLobbyMain_UpdateAttachedVisibility(CPUState* ctx);
void port_TObjLobbyMain_ScrollSignTexture(CPUState* ctx);
void port_TObjLobbyMain_AdvanceSignAnim(CPUState* ctx);
void port_TObjLobbyMain_StateIdle(CPUState* ctx);
void port_TObjLobbyMain_Update(CPUState* ctx);
void port_TObjLobbyMain_New(CPUState* ctx);
void port_TObjLobbyMain_ReleaseModel(CPUState* ctx);
void port_TObjLobbyMain_LoadModel(CPUState* ctx);
void port_TObjLobbyMain_Dtor(CPUState* ctx);
void port_TObjLobbyMain_Ctor(CPUState* ctx);
void port_TObjKabochaLobby_Update(CPUState* ctx);
void port_TObjKabochaLobby_Create(CPUState* ctx);
void port_TObjKabochaLobby_ReleaseModel(CPUState* ctx);
void port_TObjKabochaLobby_LoadModel(CPUState* ctx);

/* ---- called functions ---- */
static const u32 K_Heap_Free_Thunk        = PSO3_Heap_Free;   /* free an object (this) */
static const u32 K_Heap_Alloc             = PSO3_Heap_Alloc_80134514;   /* alloc (size) */
static const u32 K_Obj_Release            = PSO3_UIObject_MarkForDelete_80017B74;
static const u32 K_Lobby_GetMode          = PSO3_Lobby_GetValidMode598C;   /* current lobby mode */
static const u32 K_Lobby_ModeTail         = PSO3_TLobbyModeTracker_EmptyStub;
static const u32 K_Lobby_Stub0C18         = PSO3_TObjLobbyMain_Nop_1d0c18;   /* a bare blr (virtual stub) */
static const u32 K_Nj_PushMatrix          = PSO3_Nj_PushMatrix_803881B4;
static const u32 K_Nj_PopMatrix           = PSO3_Nj_PopMatrix_80388200;
static const u32 K_Nj_UnitMatrix          = PSO3_Nj_UnitMatrix_80387358;
static const u32 K_Nj_Translate           = PSO3_Nj_Translate_80388288;
static const u32 K_Nj_RotateY             = PSO3_Nj_RotateY_80387898;
static const u32 K_Nj_CalcPoint           = PSO3_Nj_CalcPoint_80386F90;
static const u32 K_Res_Init               = PSO3_TBinModel_LoadByName_8001C990;
static const u32 K_Res_Free               = PSO3_TBinModel_Release;
static const u32 K_Res_Alloc              = PSO3_SysAlloc_8002C654;
static const u32 K_BinModel_GetMotion     = PSO3_BinModel_GetEntry_8001B6B0;

static inline void o6_wf32(CPUState* ctx, u32 a, float v) { union { float f; u32 u; } x; x.f = v; g_w32(ctx, a, x.u); }
static inline double o6_f64(CPUState* ctx, u32 a) { union { u64 u; double d; } x; x.u = ((u64)g_u32(ctx, a) << 32) | g_u32(ctx, a + 4); return x.d; }

/* ---- names of the objects' fields (offsets from the object pointer) and of the constants they use ---- */
/* every lobby object: +0 = the r13-slot class word, +0x18 = the vtable */
enum {
    LOBBYOBJ_VTABLE = 0x18,
    PLYMOTIONSET_VTABLE = 0x8,   /* TPlyMotionSet iface: vtable at +8 */
    NJ_OBJ_CHILD   = 0x2C,       /* NJS_OBJECT-style node: first child */
    NJ_OBJ_SIBLING = 0x30,       /* next sibling */
};
/* TObjButterflyLobby (0xCC bytes): a butterfly that flies around the lobby, fading in and out with the lobby mode */
enum {
    BFLY_POS          = 0x38,   /* vec3 position (copied from the parent record) */
    BFLY_FADE_STATE   = 0x90,   /* 0 hidden, 2 fading in, 3 fully visible, 1 fading out */
    BFLY_FADE         = 0x94,   /* f32 fade value 0.0 .. 1.0 */
    BFLY_FLIGHT_ORIGIN = 0x98,  /* vec3 copy of the start position (InitFlight) */
    BFLY_FLIGHT_A4    = 0xA4,   /* three f32, zeroed by InitFlight */
    BFLY_FLIGHT_A8    = 0xA8,
    BFLY_FLIGHT_AC    = 0xAC,
    BFLY_FLIGHT_B0    = 0xB0,   /* f32 random value in [-0.25, 0.25) set by InitFlight */
    BFLY_FLIGHT_B8    = 0xB8,   /* f32, zero */
    BFLY_FLIGHT_BC    = 0xBC,   /* s16, 30 */
    BFLY_FLIGHT_BE    = 0xBE,   /* s16, 0 */
    BFLY_FLIGHT_C0    = 0xC0,   /* u8 flags, 0 */
    BFLY_FLIGHT_C1    = 0xC1,
    BFLY_MODEL_PIECE  = 0xC4,   /* model entry (BinModel_GetEntry) */
    BFLY_MODEL_PIECE_AUX = 0xC8, /* model entry aux (BinModel_GetEntryAux0C) */
};
enum {                          /* the parent record the butterfly is created from */
    BFLYPAR_POS     = 0x0C,     /* vec3 */
    BFLYPAR_VEC_18  = 0x18,     /* 12 bytes */
    BFLYPAR_VEC_24  = 0x24,     /* vec3, copied to +0x68 */
    BFLYPAR_VARIANT = 0x30,     /* s32: < 1 picks model entry 0, else 1 */
};
enum {
    BFLY_SIZEOF = 0xCC,
    BFLY_COPY_VEC18_DST = 0x5C,
    BFLY_COPY_VEC24_DST = 0x68,
};
/* TLobbyModeTracker: remembers the lobby mode and flags what changed this frame */
enum {
    TRACKER_FLAGS = 0x1C,       /* low three bits: see TRACKER_FLAG_* */
    TRACKER_MODE  = 0x20,       /* s32 last seen lobby mode */
};
#define TRACKER_FLAG_CHANGED       1u   /* the mode changed */
#define TRACKER_FLAG_LEFT_MODE0    2u   /* ... and the old mode was 0 */
#define TRACKER_FLAG_ENTERED_MODE0 4u   /* ... and the new mode is 0 (old one was not) */
#define TRACKER_FLAG_MASK          7u
/* TObjLobbyMain (0xE0 bytes): the lobby's main building with the animated sign and two attached objects */
enum {
    LOBBYMAIN_POS        = 0x38,   /* vec3 position */
    LOBBYMAIN_ROT_Y      = 0x60,   /* Y rotation */
    LOBBYMAIN_INDEX      = 0x84,   /* word: 1..10 selects the default variant */
    LOBBYMAIN_SIGN_TIME  = 0xB0,   /* f32 sign animation time */
    LOBBYMAIN_STATE      = 0xC8,   /* 0 fade out, 1 fade in, 2 initial, anything else idle */
    LOBBYMAIN_MODE       = 0xCC,   /* the lobby mode this object was last set up for */
    LOBBYMAIN_VARIANT    = 0xD0,   /* s16 which variant (and sign animation) is shown */
    LOBBYMAIN_DEFAULT_VARIANT = 0xD2, /* s16 from SetVariantFromIndex */
    LOBBYMAIN_D4         = 0xD4,   /* f32, set to 1.0 */
    LOBBYMAIN_ATTACHED_A = 0xD8,   /* attached particle object (or 0) */
    LOBBYMAIN_ATTACHED_B = 0xDC,
    LOBBYMAIN_C4         = 0xC4,   /* f32 120.0 */
};
enum {
    LOBBYMAIN_SIZEOF   = 0xE0,
    LOBBYMAIN_VTABLE_SLOT_INIT = 0x1C,   /* virtual slot called by the ctor with (obj, parent) */
    ATTACHED_PARTICLE_ID = 0x222,        /* particle kind of the attached objects */
    ATTACHED_FLAGS_2C    = 0x40,         /* bits or-ed into the attached object's flag word +0x2C */
    LOBBY_MODE_BEFORE_REMAP_A = 13,      /* GetLobbyMode: 13 -> 8 */
    LOBBY_MODE_BEFORE_REMAP_B = 12,      /* GetLobbyMode: 12 -> 0 */
    LOBBYMAIN_STATE_MODEL_ENTRY_NONE = 6, /* sign animation table entry 6 = no animation */
};
#define MAGIC_DOUBLE_HI 0x43300000u   /* high word of the int-to-double magic number (0x4330000080000000) */
enum { STK_MAGIC_HI = 0x8, STK_MAGIC_LO = 0xC };   /* the int-to-float conversion double on the stack */
enum {                          /* PlaceAttachedObjects: two 3-float points */
    STK_POINT_A_X = 0x14, STK_POINT_A_Y = 0x18, STK_POINT_A_Z = 0x1C,
    STK_POINT_B_X = 0x8,  STK_POINT_B_Y = 0xC,  STK_POINT_B_Z = 0x10,
};
/* TObjKabochaLobby (0xD0 bytes): the lobby pumpkin, visible while the lobby mode is 5 */
enum {
    KABOCHA_STATE   = 0xC8,     /* 0 hidden, 2 fading in, 3 fully visible, 1 fading out */
    KABOCHA_FADE    = 0xCC,     /* f32 fade value */
    KABOCHA_SIZEOF  = 0xD0,
    KABOCHA_MODE    = 5,        /* lobby mode in which it shows */
    LOBBY_MODEL_RES_SIZEOF = 0x444,   /* size of the model resource block */
    LOBBY_MODEL_RES_KIND   = 5,
};
/* tables and strings in the game's data */
#define TBL_BFLY_MAGIC_DOUBLE   LISADDI(-0x7fbf, 0x3BD0)   /* f64 magic number 0x4330000080000000 (4.503599627370496e15 + 2^31) */
#define STR_LOBBYMAIN_GVM       LISADDI(-0x7fbf, 0x3BD8)   /* the lobby main archive name */
#define TBL_ATTACHED_A_POS      LISADDI(-0x7fbf, 0x3EB4)   /* f32 (0, 0, 18) offset of attached object A */
#define TBL_ATTACHED_B_POS      LISADDI(-0x7fbf, 0x3EC0)   /* f32 (0, 0, -18) offset of attached object B */
#define TBL_SIGN_ANIM_ENTRY     LISADDI(-0x7fbf, 0x3E58)   /* s32 per variant: which motion animates the sign (6 = none) */
#define TBL_SIGN_MAGIC_DOUBLE   LISADDI(-0x7fbf, 0x3ED0)   /* f64 magic number, as above */
/* r13 globals (offsets from r13) */
#define SD_BFLY_MODEL           (-0x49C0)   /* the lobby butterfly model */
#define SD_TRACKER_PTR          (-0x49B8)   /* the mode tracker object */
#define SD_LOBBYMAIN_GVM        (-0x49B4)   /* archive loaded by LoadObjLobbyMainGvm */
#define SD_LOBBYMAIN_MODEL      (-0x49B0)   /* the lobby main model resource */
#define SD_LOBBYMAIN_GLOBAL     (-0x49AC)   /* value of PSO3_Global_Get49b4 */
#define SD_SIGN_TEXTURE_A       (-0x49A8)   /* scrolled sign texture vertices, first strip */
#define SD_SIGN_TEXTURE_B       (-0x49A4)   /* second strip */
#define SD_SIGN_LAST_TICK       (-0x49A0)   /* the figure tick the signs were last scrolled for */
#define SD_KABOCHA_MODEL        (-0x4998)
#define SD_KABOCHA_GLOBAL       (-0x4994)
/* constant pool (offsets from r2) */
#define POOL_BFLY_ZERO          (-0x4B70)   /* f32 0.0 */
#define POOL_BFLY_HALF          (-0x4B6C)   /* f32 0.5 */
#define POOL_BFLY_RAND_SCALE    (-0x4B68)   /* f32 3.0517578125e-05 (2^-15) */
#define POOL_BFLY_FADE_STEP     (-0x4B5C)   /* f32 0.1: fade per frame */
#define POOL_BFLY_FADE_FULL     (-0x4B58)   /* f32 1.0 */
#define POOL_LOBBYMAIN_ONE      (-0x4AE0)   /* f32 1.0 (also the sign animation step) */
#define POOL_LOBBYMAIN_C4       (-0x4AD4)   /* f32 120.0 */
#define POOL_LOBBYMAIN_B0       (-0x4AD8)   /* f32 0.0 */
#define POOL_KABOCHA_STEP       (-0x4AC4)   /* f32 0.1: fade per frame */
#define POOL_KABOCHA_FULL       (-0x4AC8)   /* f32 1.0 */
#define POOL_KABOCHA_ZERO       (-0x4AC0)   /* f32 0.0 */

/* =====================================================================================
 * 0x801B53E0  PSO3_PlyMotionSet_Lobby_Dtor  (22 instructions)
 * Destructor. r3 = object (may be 0), r4 = flags. Installs the class vtable at +8, runs the base
 * destructor (flags 0) and frees the object when flags > 0. Returns r3 = object.
 * ===================================================================================== */
void port_PlyMotionSet_Lobby_Dtor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + PLYMOTIONSET_VTABLE, LISADDI(-0x7fb9, -0x69c8));
        guest_call(ctx, PSO3_TPlyMotionSetIface_Dtor, self, 0u);
        if ((s16)flags > 0)
            guest_call(ctx, PSO3_TPlyOnCountOver_FreeToGameHeap, self);
    }
    ctx->gpr[3] = self;
}

/* =====================================================================================
 * 0x801B5438  PSO3_PlyMotionSet_Lobby_Ctor  (15 instructions)
 * Constructor: runs the base constructor, installs the vtable at +8. Returns r3 = object.
 * ===================================================================================== */
void port_PlyMotionSet_Lobby_Ctor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_Vt804863c0_Ctor, self);
    g_w32(ctx, self + PLYMOTIONSET_VTABLE, LISADDI(-0x7fb9, -0x69c8));
    ctx->gpr[3] = self;
}

/* =====================================================================================
 * 0x801B634C  PSO3_TAdEnterBaseGC_SaveLoginFields  (33 instructions)
 * r3, r4, r5 = three strings. Gets the login record (0x8011B62C); if there is one, copies up to
 * 15 characters of the first string to rec+0x20000-0x6C10 and of the second to rec+0x20000-0x6C00
 * (0x8034791C), then, when 0x801B626C says so, the third to rec+0x20000-0x6BF0.
 * ===================================================================================== */
void port_TAdEnterBaseGC_SaveLoginFields(CPUState* ctx)
{
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5];
    const u32 rec = guest_call(ctx, PSO3_SaveImage_GetBase);
    if (rec == 0) { ctx->gpr[3] = rec; return; }
    guest_call(ctx, SDK_strncpy, rec + 0x20000u - 0x6C10u, a, 0xFu);
    guest_call(ctx, SDK_strncpy, rec + 0x20000u - 0x6C00u, b, 0xFu);
    if ((s32)guest_call(ctx, PSO3_TAdEnterBaseGC_IsPasswordFieldEnabled) != 0)
        guest_call(ctx, SDK_strncpy, rec + 0x20000u - 0x6BF0u, c, 0xFu);
}

/* =====================================================================================
 * 0x801B77AC  PSO3_TAdExNetConfirmGC_Dtor  (22 instructions)
 * Destructor. r3 = object (may be 0), r4 = flags. Vtable at +0x18, base destructor 0x801B853C(obj, 0),
 * frees the object when flags > 0. Returns r3 = object.
 * ===================================================================================== */
void port_TAdExNetConfirmGC_Dtor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + LOBBYOBJ_VTABLE, LISADDI(-0x7fb9, -0x66C8));
        guest_call(ctx, PSO3_TAdWarningBaseGC_Dtor, self, 0u);
        if ((s16)flags > 0)
            guest_call(ctx, K_Heap_Free_Thunk, self);
    }
    ctx->gpr[3] = self;
}

/* =====================================================================================
 * 0x801B7804  PSO3_TAdExNetConfirmGC_Ctor  (40 instructions)
 * Constructor. Base ctor 0x801B85B0, vtable at +0x18, the r13-0x72B8 word at +0. When
 * 0x800A3724(1) or 0x800A3724(4) is non-zero: if 0x800A33F0() is non-zero call 0x800A5388(),
 * else 0x8000EA98(0x13); then release the object (0x80017B74). Then call 0x8014A780 when the byte
 * at r13-0x43D0 is non-zero, else 0x8014A6FC. Returns r3 = object.
 * ===================================================================================== */
void port_TAdExNetConfirmGC_Ctor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TAdWarningBaseGC_Ctor, self, ctx->gpr[4]);
    g_w32(ctx, self + LOBBYOBJ_VTABLE, LISADDI(-0x7fb9, -0x66C8));
    g_w32(ctx, self + 0, g_u32(ctx, G_CLASSDESC_TADEXNETCONFIRMGC));
    int go = guest_call(ctx, PSO3_Net_IsLinkStateUsable, 1u) != 0;
    if (!go) go = guest_call(ctx, PSO3_Net_IsLinkStateUsable, 4u) != 0;
    if (go) {
        if (guest_call(ctx, PSO3_Net_LoadSettingsFromCard) != 0)
            guest_call(ctx, PSO3_NetConfig_ResetAll);
        else
            guest_call(ctx, PSO3_Scene_Request_8000EA98, 0x13u);
        guest_call(ctx, K_Obj_Release, self);
        if ((s8)g_u8(ctx, SMALL_DATA(-0x43D0)) != 0)
            guest_call(ctx, PSO3_Scene_Request_Thunk);
        else
            guest_call(ctx, PSO3_Copy77E0To77DC_C);
    }
    ctx->gpr[3] = self;
}

/* =====================================================================================
 * 0x801CF8EC  PSO3_TObjButterflyLobby_InitFlight  (39 instructions, frame 0x20)
 * r3 = butterfly. Copies the vector at +0x38 to +0x98 (0x8000EF4C), zeroes +0xA4/+0xA8/+0xAC (the
 * r2-0x4B70 constant), draws a random integer (0x80346500), converts it to float
 * ((r ^ 0x80000000 as the low word of a 0x43300000 double, minus the magic double at 0x80413BD0) in
 * single precision) and stores c(-0x4B6C) * (c(-0x4B68) * value) at +0xB0, the zero constant at +0xB8,
 * bytes +0xC0/+0xC1 = 0, halfword +0xBC = 30, +0xBE = 0.
 * ===================================================================================== */
void port_TObjButterflyLobby_InitFlight(CPUState* ctx)
{
    const u32 FRAME = 0x20;
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + BFLY_FLIGHT_ORIGIN, self + BFLY_POS);
    /* copy the start position, then zero the three flight values */
    const u32 zero_bits = g_u32(ctx, CONST_POOL(POOL_BFLY_ZERO));
    g_w32(ctx, self + BFLY_FLIGHT_A4, zero_bits);
    g_w32(ctx, self + BFLY_FLIGHT_A8, zero_bits);
    g_w32(ctx, self + BFLY_FLIGHT_AC, zero_bits);
    /* random value: rand() as a float, scaled by 2^-15 and 0.5 (about [-0.25, 0.25)) */
    const u32 rnd = guest_call(ctx, SDK_rand);
    g_w32(ctx, sp + STK_MAGIC_LO, rnd ^ 0x80000000u);
    g_w32(ctx, sp + STK_MAGIC_HI, MAGIC_DOUBLE_HI);
    const double magic = o6_f64(ctx, TBL_BFLY_MAGIC_DOUBLE);
    const float f3 = (float)(o6_f64(ctx, sp + STK_MAGIC_HI) - magic);
    const float f2 = g_f32(ctx, CONST_POOL(POOL_BFLY_RAND_SCALE)) * f3;
    const float f1 = g_f32(ctx, CONST_POOL(POOL_BFLY_HALF)) * f2;
    o6_wf32(ctx, self + BFLY_FLIGHT_B0, f1);
    /* the remaining flight fields start at their defaults */
    g_w32(ctx, self + BFLY_FLIGHT_B8, g_u32(ctx, CONST_POOL(POOL_BFLY_ZERO)));
    g_w8(ctx, self + BFLY_FLIGHT_C0, 0);
    g_w8(ctx, self + BFLY_FLIGHT_C1, 0);
    g_w16(ctx, self + BFLY_FLIGHT_BC, 0x1E);
    g_w16(ctx, self + BFLY_FLIGHT_BE, 0);
    ctx->gpr[3] = 0;
    port_frame_leave(ctx, FRAME);
}

/* =====================================================================================
 * 0x801CF9EC  PSO3_TObjButterflyLobby_UpdateVisibility  (56 instructions)
 * r3 = butterfly; state word +0x90, fade value (float) +0x94.
 *   0: if 0x801D09A4(obj) is non-zero -> state 2.
 *   2: +0x94 += c(-0x4B5C); when >= c(-0x4B58): +0x94 = that limit, state 3.
 *   1: +0x94 -= c(-0x4B5C); when <= c(-0x4B70): +0x94 = that value, state 0.
 *   anything else: if 0x801D09C4(obj) is non-zero -> state 1.
 * ===================================================================================== */
void port_TObjButterflyLobby_UpdateVisibility(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const s32 st = g_s32(ctx, self + BFLY_FADE_STATE);
    if (st == 2) {            /* fading in: fade up by 0.1 per frame, stop at 1.0 */
        o6_wf32(ctx, self + BFLY_FADE, g_f32(ctx, self + BFLY_FADE) + g_f32(ctx, CONST_POOL(POOL_BFLY_FADE_STEP)));
        const float f1 = g_f32(ctx, self + BFLY_FADE), lim = g_f32(ctx, CONST_POOL(POOL_BFLY_FADE_FULL));
        if (f1 >= lim) {
            o6_wf32(ctx, self + BFLY_FADE, lim);
            g_w32(ctx, self + BFLY_FADE_STATE, 3);
        }
    } else if (st == 1) {     /* fading out: fade down by 0.1 per frame, stop at 0.0 */
        o6_wf32(ctx, self + BFLY_FADE, g_f32(ctx, self + BFLY_FADE) - g_f32(ctx, CONST_POOL(POOL_BFLY_FADE_STEP)));
        const float f1 = g_f32(ctx, self + BFLY_FADE), lim = g_f32(ctx, CONST_POOL(POOL_BFLY_ZERO));
        if (f1 <= lim) {
            o6_wf32(ctx, self + BFLY_FADE, lim);
            g_w32(ctx, self + BFLY_FADE_STATE, 0);
        }
    } else if (st == 0) {     /* hidden: start fading in when the object says so */
        if ((s32)guest_call(ctx, PSO3_Object_GetBit1c2, self) != 0)
            g_w32(ctx, self + BFLY_FADE_STATE, 2);
    } else {                  /* fully visible: start fading out when the object says so */
        if ((s32)guest_call(ctx, PSO3_Object_GetBit1c, self) != 0)
            g_w32(ctx, self + BFLY_FADE_STATE, 1);
    }
}

/* =====================================================================================
 * 0x801D0438  PSO3_TObjButterflyLobby_Dtor  (22 instructions)
 * r3 = object (may be 0), r4 = flags. Vtable (0x8046B6D4) at +0x18, base destructor 0x800C6134(obj, 0),
 * frees the object when flags > 0. Returns r3 = object.
 * ===================================================================================== */
void port_TObjButterflyLobby_Dtor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + LOBBYOBJ_VTABLE, LISADDI(-0x7fb9, -0x492C));
        guest_call(ctx, PSO3_TObjRootBase_Dtor, self, 0u);
        if ((s16)flags > 0)
            guest_call(ctx, K_Heap_Free_Thunk, self);
    }
    ctx->gpr[3] = self;
}

/* =====================================================================================
 * 0x801D0490  PSO3_TObjButterflyLobby_Ctor  (59 instructions)
 * r3 = object, r4 passed to the base ctor, r5 = parent record. Base ctor 0x800C61C0, vtable at +0x18,
 * the r13-0x7208 word at +0; copies the vector at parent+0xC to +0x38 (0x8000EF4C), the one at
 * parent+0x18 to +0x5C (0x8001D2A0), parent+0x24 to +0x68 (0x8000EF4C). State +0x90 = 0 when
 * 0x801D0978() is non-zero, else 3; fade +0x94 = c(-0x4B58). Gets two model pieces from the
 * r13-0x49C0 object (0x8001B6B0 / 0x8001B69C) with index 0 if parent+0x30 < 1 else 1, stores them at
 * +0xC4 / +0xC8, runs InitFlight. Returns r3 = object.
 * ===================================================================================== */
void port_TObjButterflyLobby_Ctor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], r4 = ctx->gpr[4], par = ctx->gpr[5];
    /* base ctor, vtable, class word, then take position and vectors from the parent record */
    guest_call(ctx, PSO3_TObjRootBase_Ctor, self, r4);
    g_w32(ctx, self + LOBBYOBJ_VTABLE, LISADDI(-0x7fb9, -0x492C));
    g_w32(ctx, self + 0, g_u32(ctx, G_CLASSDESC_TOBJBUTTERFLYLOBBY));
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + BFLY_POS, par + BFLYPAR_POS);
    guest_call(ctx, PSO3_Copy12Bytes, self + BFLY_COPY_VEC18_DST, par + BFLYPAR_VEC_18);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + BFLY_COPY_VEC24_DST, par + BFLYPAR_VEC_24);
    /* start hidden (0) when the lobby mode is non-zero, else fully visible (3) */
    if ((s32)guest_call(ctx, PSO3_Lobby_GetValidMode598C_Thunk3) != 0)
        g_w32(ctx, self + BFLY_FADE_STATE, 0);
    else
        g_w32(ctx, self + BFLY_FADE_STATE, 3);
    g_w32(ctx, self + BFLY_FADE, g_u32(ctx, CONST_POOL(POOL_BFLY_FADE_FULL)));
    /* model pieces for the variant, then set up the flight */
    const u32 idx = (g_s32(ctx, par + BFLYPAR_VARIANT) < 1) ? 0u : 1u;
    g_w32(ctx, self + BFLY_MODEL_PIECE, guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, SMALL_DATA(SD_BFLY_MODEL)), idx));
    g_w32(ctx, self + BFLY_MODEL_PIECE_AUX, guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, SMALL_DATA(SD_BFLY_MODEL)), idx));
    guest_call(ctx, PSO3_TObjButterflyLobby_InitFlight, self);
    ctx->gpr[3] = self;
}

/* =====================================================================================
 * 0x801D057C  PSO3_TObjButterflyLobby_Create  (19 instructions)
 * r3 = parent record. Allocates 0xCC bytes (0x80134514); when that worked, constructs the butterfly
 * with (mem, [r13-0x5054], parent). Returns the object or 0.
 * ===================================================================================== */
void port_TObjButterflyLobby_Create(CPUState* ctx)
{
    const u32 par = ctx->gpr[3];
    u32 r = guest_call(ctx, K_Heap_Alloc, BFLY_SIZEOF);
    if (r != 0)
        r = guest_call(ctx, PSO3_TObjButterflyLobby_Ctor, r, g_u32(ctx, G_WEIGHT_OWNER_PTR), par);
    ctx->gpr[3] = r;
}

/* =====================================================================================
 * 0x801D0978  PSO3_Lobby_GetValidMode598C_Thunk3  (11 instructions)
 * Returns 1 when 0x801D093C() is non-zero, else 0.
 * ===================================================================================== */
void port_Lobby_GetValidMode598C_Thunk3(CPUState* ctx)
{
    const u32 r = guest_call(ctx, K_Lobby_GetMode);
    ctx->gpr[3] = (r != 0) ? 1u : 0u;
}

/* =====================================================================================
 * 0x801D09EC  PSO3_TLobbyModeTracker_Update  (36 instructions)
 * r3 = tracker. Reads the current mode (0x801D093C). Clears the low three flag bits at +0x1C; when
 * the mode differs from the stored one at +0x20: flag 1 set; flag 2 set when the old mode was 0,
 * else flag 4 set when the new mode is 0; stores the new mode. Then calls 0x801D0938(tracker).
 * ===================================================================================== */
void port_TLobbyModeTracker_Update(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    /* clear the per-frame change flags, then set them when the lobby mode changed */
    const u32 mode = guest_call(ctx, K_Lobby_GetMode);
    g_w32(ctx, self + TRACKER_FLAGS, g_u32(ctx, self + TRACKER_FLAGS) & ~TRACKER_FLAG_MASK);
    if (g_s32(ctx, self + TRACKER_MODE) != (s32)mode) {
        g_w32(ctx, self + TRACKER_FLAGS, g_u32(ctx, self + TRACKER_FLAGS) | TRACKER_FLAG_CHANGED);
        if (g_s32(ctx, self + TRACKER_MODE) == 0)
            g_w32(ctx, self + TRACKER_FLAGS, g_u32(ctx, self + TRACKER_FLAGS) | TRACKER_FLAG_LEFT_MODE0);
        else if ((s32)mode == 0)
            g_w32(ctx, self + TRACKER_FLAGS, g_u32(ctx, self + TRACKER_FLAGS) | TRACKER_FLAG_ENTERED_MODE0);
        g_w32(ctx, self + TRACKER_MODE, mode);
    }
    guest_call(ctx, K_Lobby_ModeTail, self);
}

/* =====================================================================================
 * 0x801D0AB4  PSO3_TLobbyModeTracker_Dtor  (26 instructions)
 * r3 = tracker (may be 0), r4 = flags. Vtable (0x8046B708) at +0x18, releases (0x80017B74), clears the
 * r13-0x49B8 word, base destructor 0x80134944(obj, 0), frees when flags > 0. Returns r3 = object.
 * ===================================================================================== */
void port_TLobbyModeTracker_Dtor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + LOBBYOBJ_VTABLE, LISADDI(-0x7fb9, -0x48F8));
        guest_call(ctx, K_Obj_Release, self);
        g_w32(ctx, SMALL_DATA(SD_TRACKER_PTR), 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0u);
        if ((s16)flags > 0)
            guest_call(ctx, K_Heap_Free_Thunk, self);
    }
    ctx->gpr[3] = self;
}

/* =====================================================================================
 * 0x801D0B1C  PSO3_TObjLobby_BaseCtorFromMode  (20 instructions)
 * r3 = object. Base ctor 0x80134A60(obj, [r13-0x5074]); vtable (0x8046B708) at +0x18; +0x20 = current
 * mode (0x801D093C); +0x1C = 0. Returns r3 = object.
 * ===================================================================================== */
void port_TObjLobby_BaseCtorFromMode(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, g_u32(ctx, G_WINDOWCTRL_OWNER));
    g_w32(ctx, self + LOBBYOBJ_VTABLE, LISADDI(-0x7fb9, -0x48F8));
    g_w32(ctx, self + TRACKER_MODE, guest_call(ctx, K_Lobby_GetMode));
    g_w32(ctx, self + TRACKER_FLAGS, 0);
    ctx->gpr[3] = self;
}

/* =====================================================================================
 * 0x801D0BA8  PSO3_LoadObjLobbyMainGvm  (11 instructions)
 * Loads the archive whose name is at 0x80413BD8 (0x800FD360) and stores the result at r13-0x49B4.
 * ===================================================================================== */
void port_LoadObjLobbyMainGvm(CPUState* ctx)
{
    const u32 r = guest_call(ctx, PSO3_LoadPvmFileTls, LISADDI(-0x7fbf, 0x3BD8));
    g_w32(ctx, SMALL_DATA(SD_LOBBYMAIN_GVM), r);
}

/* =====================================================================================
 * 0x801D0BD4  PSO3_TObjLobbyMain_GetLobbyMode  (17 instructions)
 * Returns the current lobby mode (0x801D093C), remapped: 13 -> 8, 12 -> 0, anything else unchanged.
 * ===================================================================================== */
void port_TObjLobbyMain_GetLobbyMode(CPUState* ctx)
{
    s32 m = (s32)guest_call(ctx, K_Lobby_GetMode);
    if (m == LOBBY_MODE_BEFORE_REMAP_A) m = 8;
    else if (m == LOBBY_MODE_BEFORE_REMAP_B) m = 0;
    ctx->gpr[3] = (u32)m;
}

/* =====================================================================================
 * 0x801D0C1C  PSO3_TObjLobbyMain_ApplyModeVariant  (50 instructions)
 * r3 = lobby main object. +0xCC = lobby mode (0x801D0BD4). Picks the halfword +0xD0 from the mode:
 * 1 -> 13, 3 -> 17, 4 -> 15, 5 -> 16, 7 -> 11, 8 -> 12, 9 -> 18, 10 -> 1, 11 -> 14, any other
 * mode (0, 2, 6, > 11) -> the halfword at +0xD2. (Jump table at 0x8046B800 as Ghidra resolves it.)
 * ===================================================================================== */
void port_TObjLobbyMain_ApplyModeVariant(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    /* remember the mode, then pick the variant (building look) it maps to */
    const u32 mode = guest_call(ctx, PSO3_TObjLobbyMain_GetLobbyMode);
    g_w32(ctx, self + LOBBYMAIN_MODE, mode);
    const u32 m = g_u32(ctx, self + LOBBYMAIN_MODE);
    s32 v;
    switch (m) {
    case 1:  v = 0xD;  break;
    case 3:  v = 0x11; break;
    case 4:  v = 0xF;  break;
    case 5:  v = 0x10; break;
    case 7:  v = 0xB;  break;
    case 8:  v = 0xC;  break;
    case 9:  v = 0x12; break;
    case 10: v = 1;    break;
    case 11: v = 0xE;  break;
    default: v = g_s16(ctx, self + LOBBYMAIN_DEFAULT_VARIANT); break;
    }
    g_w16(ctx, self + LOBBYMAIN_VARIANT, (u32)v);
    ctx->gpr[3] = self;
}

/* =====================================================================================
 * 0x801D0CE4  PSO3_TObjLobbyMain_SetVariantFromIndex  (42 instructions)
 * r3 = lobby main object. Halfword +0xD2 = the word at +0x84 when that is 1..10, else 0.
 * ===================================================================================== */
void port_TObjLobbyMain_SetVariantFromIndex(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 i = g_u32(ctx, self + LOBBYMAIN_INDEX);
    g_w16(ctx, self + LOBBYMAIN_DEFAULT_VARIANT, (i >= 1 && i <= 10) ? i : 0u);
}

/* =====================================================================================
 * 0x801D0D8C  PSO3_TObjLobbyMain_PlaceAttachedObjects  (72 instructions, frame 0x30)
 * r3 = lobby main object. Only when the halfword +0xD0 is 3: for each of the attached objects at +0xD8
 * (table 0x80413EB4 -> sp+0x14) and +0xDC (table 0x80413EC0 -> sp+8), when present: set it up
 * (0x80034B34(obj, 0x222)), push a matrix, unit matrix, translate by obj+0x38, rotate Y by +0x60,
 * transform the 3-float point from the table (0x80386F90), hand it to 0x80034BD4(obj, point), pop.
 * ===================================================================================== */
void port_TObjLobbyMain_PlaceAttachedObjects(CPUState* ctx)
{
    const u32 FRAME = 0x30;
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 self = ctx->gpr[3];
    /* only variant 3 has attached objects: stand each at its table offset, rotated with the building */
    if (g_s16(ctx, self + LOBBYMAIN_VARIANT) == 3) {
        u32 obj = g_u32(ctx, self + LOBBYMAIN_ATTACHED_A);
        if (obj != 0) {
            const u32 t = TBL_ATTACHED_A_POS;
            const u32 w0 = g_u32(ctx, t), w1 = g_u32(ctx, t + 4), w2 = g_u32(ctx, t + 8);
            g_w32(ctx, sp + STK_POINT_A_X, w0);
            g_w32(ctx, sp + STK_POINT_A_Y, w1);
            g_w32(ctx, sp + STK_POINT_A_Z, w2);
            guest_call(ctx, PSO3_Particle_GetDefPtr, obj, ATTACHED_PARTICLE_ID);
            guest_call(ctx, K_Nj_PushMatrix);
            guest_call(ctx, K_Nj_UnitMatrix, 0u);
            guest_call(ctx, K_Nj_Translate, self + LOBBYMAIN_POS);
            guest_call(ctx, K_Nj_RotateY, 0u, g_u32(ctx, self + LOBBYMAIN_ROT_Y));
            guest_call(ctx, K_Nj_CalcPoint, 0u, sp + STK_POINT_A_X, sp + STK_POINT_A_X);
            guest_call(ctx, PSO3_TObj_SetPos70, g_u32(ctx, self + LOBBYMAIN_ATTACHED_A), sp + STK_POINT_A_X);
            guest_call(ctx, K_Nj_PopMatrix);
        }
        /* same for the second attached object */
        obj = g_u32(ctx, self + LOBBYMAIN_ATTACHED_B);
        if (obj != 0) {
            const u32 t = TBL_ATTACHED_B_POS;
            const u32 w0 = g_u32(ctx, t), w1 = g_u32(ctx, t + 4), w2 = g_u32(ctx, t + 8);
            g_w32(ctx, sp + STK_POINT_B_X, w0);
            g_w32(ctx, sp + STK_POINT_B_Y, w1);
            g_w32(ctx, sp + STK_POINT_B_Z, w2);
            guest_call(ctx, PSO3_Particle_GetDefPtr, obj, ATTACHED_PARTICLE_ID);
            guest_call(ctx, K_Nj_PushMatrix);
            guest_call(ctx, K_Nj_UnitMatrix, 0u);
            guest_call(ctx, K_Nj_Translate, self + LOBBYMAIN_POS);
            guest_call(ctx, K_Nj_RotateY, 0u, g_u32(ctx, self + LOBBYMAIN_ROT_Y));
            guest_call(ctx, K_Nj_CalcPoint, 0u, sp + STK_POINT_B_X, sp + STK_POINT_B_X);
            guest_call(ctx, PSO3_TObj_SetPos70, g_u32(ctx, self + LOBBYMAIN_ATTACHED_B), sp + STK_POINT_B_X);
            guest_call(ctx, K_Nj_PopMatrix);
        } else {
            ctx->gpr[3] = 0;
        }
    } else {
        ctx->gpr[3] = self;
    }
    port_frame_leave(ctx, FRAME);
}

/* =====================================================================================
 * 0x801D0EAC  PSO3_TObjLobbyMain_UpdateAttachedVisibility  (43 instructions)
 * r3 = lobby main object. When the word +0xC8 is 2 and the halfword +0xD0 is 3, the attached objects
 * +0xD8 / +0xDC (when present) get 0x80035684, otherwise (any other case) 0x80035694.
 * ===================================================================================== */
void port_TObjLobbyMain_UpdateAttachedVisibility(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 fn = (g_s32(ctx, self + LOBBYMAIN_STATE) == 2 && g_s16(ctx, self + LOBBYMAIN_VARIANT) == 3) ? PSO3_TObjFlags2C_Clear1 : PSO3_Flags2C_Set1;
    u32 o = g_u32(ctx, self + LOBBYMAIN_ATTACHED_A);
    if (o != 0) guest_call(ctx, fn, o);
    o = g_u32(ctx, self + LOBBYMAIN_ATTACHED_B);
    if (o != 0) guest_call(ctx, fn, o);
    else ctx->gpr[3] = 0;
}

/* =====================================================================================
 * 0x801D1044  PSO3_TObjLobbyMain_ScrollSignTexture  (25 instructions)
 * When the word at r13-0x49A0 differs from the one at r13-0x5BB4: store it there, then two texture
 * scroll calls 0x80149798([r13-0x49A8], 1, 1, 10, 1) and ([r13-0x49A4], 0, -20, 26, 1), then 0x80317240().
 * ===================================================================================== */
void port_TObjLobbyMain_ScrollSignTexture(CPUState* ctx)
{
    /* scroll the two sign textures once per new figure tick */
    const u32 cur = g_u32(ctx, SMALL_DATA(SD_SIGN_LAST_TICK)), now = g_u32(ctx, G_GAME_FIGURE_TICK);
    ctx->gpr[3] = now;
    if ((s32)cur != (s32)now) {
        g_w32(ctx, SMALL_DATA(SD_SIGN_LAST_TICK), now);
        guest_call(ctx, PSO3_Ui2D_ShiftVertices_80149798, g_u32(ctx, SMALL_DATA(SD_SIGN_TEXTURE_A)), 1u, 1u, 10u, 1u);
        guest_call(ctx, PSO3_Ui2D_ShiftVertices_80149798, g_u32(ctx, SMALL_DATA(SD_SIGN_TEXTURE_B)), 0u, 0xFFFFFFECu, 0x1Au, 1u);
        guest_call(ctx, SDK_PPCSync);
    }
}

/* =====================================================================================
 * 0x801D10A8  PSO3_TObjLobbyMain_AdvanceSignAnim  (37 instructions, frame 0x20)
 * r3 = lobby main object. Looks up the word of the table at 0x80413E58 indexed by the halfword +0xD0;
 * unless it is 6: gets the motion record (0x8001B688([r13-0x49B0], that entry)), its length word (+4) as a float
 * (magic-double conversion, single precision), adds c(-0x4AE0) to the float at +0xB0 and, when
 * (length - c(-0x4AE0)) < that, subtracts (length - c(-0x4AE0)) from it.
 * ===================================================================================== */
void port_TObjLobbyMain_AdvanceSignAnim(CPUState* ctx)
{
    const u32 FRAME = 0x20;
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 self = ctx->gpr[3];
    /* advance the sign animation time by one step and wrap it at the motion length */
    const s32 idx = g_s16(ctx, self + LOBBYMAIN_VARIANT);
    const s32 entry = g_s32(ctx, TBL_SIGN_ANIM_ENTRY + ((u32)idx << 2));
    if (entry != LOBBYMAIN_STATE_MODEL_ENTRY_NONE) {
        /* the lwzx left the entry in r4: it is the callee's second argument (which motion) */
        const u32 rec = guest_call(ctx, PSO3_BinModel_GetMotion, g_u32(ctx, SMALL_DATA(SD_LOBBYMAIN_MODEL)), (u32)entry);
        const u32 len = g_u32(ctx, rec + 4);
        g_w32(ctx, sp + STK_MAGIC_HI, MAGIC_DOUBLE_HI);
        g_w32(ctx, sp + STK_MAGIC_LO, len);
        const float c = g_f32(ctx, CONST_POOL(POOL_LOBBYMAIN_ONE));
        float f0 = g_f32(ctx, self + LOBBYMAIN_SIGN_TIME);
        const double magic = o6_f64(ctx, TBL_SIGN_MAGIC_DOUBLE);
        f0 = f0 + c;
        o6_wf32(ctx, self + LOBBYMAIN_SIGN_TIME, f0);
        const float f2 = (float)(o6_f64(ctx, sp + STK_MAGIC_HI) - magic);
        const float f1 = f2 - c;
        f0 = g_f32(ctx, self + LOBBYMAIN_SIGN_TIME);
        if (f1 < f0)                                        /* bge skips on unordered too (LT clear) */
            o6_wf32(ctx, self + LOBBYMAIN_SIGN_TIME, f0 - f1);
    }
    port_frame_leave(ctx, FRAME);
}

/* =====================================================================================
 * 0x801D11DC  PSO3_TObjLobbyMain_StateIdle  (18 instructions)
 * r3 = lobby main object. When the stored mode +0xCC differs from the current lobby mode
 * (0x801D0BD4): state +0xC8 = 0 and the float +0xD4 = c(-0x4AE0).
 * ===================================================================================== */
void port_TObjLobbyMain_StateIdle(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    /* idle: when the lobby mode changed, go back to state 0 (fade out) */
    const u32 m = guest_call(ctx, PSO3_TObjLobbyMain_GetLobbyMode);
    if (g_s32(ctx, self + LOBBYMAIN_MODE) != (s32)m) {
        g_w32(ctx, self + LOBBYMAIN_STATE, 0);
        g_w32(ctx, self + LOBBYMAIN_D4, g_u32(ctx, CONST_POOL(POOL_LOBBYMAIN_ONE)));
    }
}

/* =====================================================================================
 * 0x801D1224  PSO3_TObjLobbyMain_Update  (37 instructions)
 * r3 = lobby main object. When 0x8002E728() == 1: 0x801D0C18(obj) (a bare blr). Then by the state word
 * +0xC8: 0 -> 0x801D1170(obj), 1 -> 0x801D113C(obj), anything else -> StateIdle. Then
 * ScrollSignTexture, AdvanceSignAnim, UpdateAttachedVisibility.
 * ===================================================================================== */
void port_TObjLobbyMain_Update(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    if ((s32)guest_call(ctx, PSO3_Global5CF4_ActiveAndModeNot2or4) == 1)
        guest_call(ctx, K_Lobby_Stub0C18, self);
    /* run the state handler, then the sign and attached object upkeep */
    const s32 st = g_s32(ctx, self + LOBBYMAIN_STATE);
    if (st == 1)      guest_call(ctx, PSO3_TObjLobbyMain_StateFadeIn, self);
    else if (st == 0) guest_call(ctx, PSO3_TObjLobbyMain_StateFadeOut, self);
    else              guest_call(ctx, PSO3_TObjLobbyMain_StateIdle, self);
    guest_call(ctx, PSO3_TObjLobbyMain_ScrollSignTexture, self);
    guest_call(ctx, PSO3_TObjLobbyMain_AdvanceSignAnim, self);
    guest_call(ctx, PSO3_TObjLobbyMain_UpdateAttachedVisibility, self);
}

/* =====================================================================================
 * 0x801D12B8  PSO3_TObjLobbyMain_New  (19 instructions)
 * r3 = parent record. Allocates 0xE0 bytes; when that worked, constructs the object with
 * (mem, [r13-0x5054], parent). Returns the object or 0.
 * ===================================================================================== */
void port_TObjLobbyMain_New(CPUState* ctx)
{
    const u32 par = ctx->gpr[3];
    u32 r = guest_call(ctx, K_Heap_Alloc, LOBBYMAIN_SIZEOF);
    if (r != 0)
        r = guest_call(ctx, PSO3_TObjLobbyMain_Ctor, r, g_u32(ctx, G_WEIGHT_OWNER_PTR), par);
    ctx->gpr[3] = r;
}

/* =====================================================================================
 * 0x801D1304  PSO3_TObjLobbyMain_ReleaseModel  (14 instructions)
 * When the model pointer at r13-0x49B0 is set: free it (0x8001C7F8(model, 1)) and clear the pointer.
 * ===================================================================================== */
void port_TObjLobbyMain_ReleaseModel(CPUState* ctx)
{
    const u32 m = g_u32(ctx, SMALL_DATA(SD_LOBBYMAIN_MODEL));
    ctx->gpr[3] = m;
    if (m != 0) {
        guest_call(ctx, K_Res_Free, m, 1u);
        g_w32(ctx, SMALL_DATA(SD_LOBBYMAIN_MODEL), 0);
    }
}

/* =====================================================================================
 * 0x801D133C  PSO3_TObjLobbyMain_LoadModel  (46 instructions)
 * Allocates 0x444 bytes (0x8002C654); when that worked, initialises the model resource with
 * 0x8001C990(mem, 5, 0x8046B78C, 0, 0, 0, 0). Stores the result at r13-0x49B0, the value of
 * 0x801D09E4() at r13-0x49AC; then follows the chains of two model pieces (0x8001B6B0(model, 6): +0x2C,
 * six times +0x30, +4 -> r13-0x49A8; 0x8001B6B0(model, 2): +0x2C, three times +0x30, +4 -> r13-0x49A4)
 * and clears r13-0x49A0.
 * ===================================================================================== */
void port_TObjLobbyMain_LoadModel(CPUState* ctx)
{
    u32 r = guest_call(ctx, K_Res_Alloc, LOBBY_MODEL_RES_SIZEOF);
    if (r != 0)
        r = guest_call(ctx, K_Res_Init, r, LOBBY_MODEL_RES_KIND, LISADDI(-0x7fb9, -0x4874), 0u, 0u, 0u, 0u);
    g_w32(ctx, SMALL_DATA(SD_LOBBYMAIN_MODEL), r);
    g_w32(ctx, SMALL_DATA(SD_LOBBYMAIN_GLOBAL), guest_call(ctx, PSO3_Global_Get49b4));
    u32 p = guest_call(ctx, K_BinModel_GetMotion, g_u32(ctx, SMALL_DATA(SD_LOBBYMAIN_MODEL)), 6u);
    u32 q = g_u32(ctx, p + NJ_OBJ_CHILD);
    for (int i = 0; i < 6; i++) q = g_u32(ctx, q + NJ_OBJ_SIBLING);
    g_w32(ctx, SMALL_DATA(SD_SIGN_TEXTURE_A), g_u32(ctx, q + 4));
    p = guest_call(ctx, K_BinModel_GetMotion, g_u32(ctx, SMALL_DATA(SD_LOBBYMAIN_MODEL)), 2u);
    q = g_u32(ctx, p + NJ_OBJ_CHILD);
    for (int i = 0; i < 3; i++) q = g_u32(ctx, q + NJ_OBJ_SIBLING);
    const u32 v = g_u32(ctx, q + 4);
    ctx->gpr[3] = v;
    g_w32(ctx, SMALL_DATA(SD_SIGN_TEXTURE_B), v);
    g_w32(ctx, SMALL_DATA(SD_SIGN_LAST_TICK), 0);
}

/* =====================================================================================
 * 0x801D13F4  PSO3_TObjLobbyMain_Dtor  (39 instructions)
 * r3 = object (may be 0), r4 = flags. Vtable (0x8046B7C8) at +0x18; releases and clears the attached
 * objects at +0xD8 and +0xDC (0x80017B74); base teardown 0x800B0A7C(obj), 0x800B26F4(obj),
 * 0x800B2FC4(obj, 0); frees when flags > 0. Returns r3 = object.
 * ===================================================================================== */
void port_TObjLobbyMain_Dtor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + LOBBYOBJ_VTABLE, LISADDI(-0x7fb9, -0x4838));
        if (g_u32(ctx, self + LOBBYMAIN_ATTACHED_A) != 0) {
            guest_call(ctx, K_Obj_Release, g_u32(ctx, self + LOBBYMAIN_ATTACHED_A));
            g_w32(ctx, self + LOBBYMAIN_ATTACHED_A, 0);
        }
        if (g_u32(ctx, self + LOBBYMAIN_ATTACHED_B) != 0) {
            guest_call(ctx, K_Obj_Release, g_u32(ctx, self + LOBBYMAIN_ATTACHED_B));
            g_w32(ctx, self + LOBBYMAIN_ATTACHED_B, 0);
        }
        guest_call(ctx, PSO3_TObjFieldBase_Unregister, self);
        guest_call(ctx, PSO3_TObj_FreeBuffers9C, self);
        guest_call(ctx, PSO3_TObjFlyerBase_Dtor, self, 0u);
        if ((s16)flags > 0)
            guest_call(ctx, K_Heap_Free_Thunk, self);
    }
    ctx->gpr[3] = self;
}

/* =====================================================================================
 * 0x801D1490  PSO3_TObjLobbyMain_Ctor  (69 instructions)
 * r3 = object, r4 = (passed on), r5 = parent record. Base ctor 0x800B301C(obj, r4); vtable at +0x18; the
 * r13-0x7200 word at +0; calls virtual slot 0x1C of the vtable with (obj, parent). Creates the two
 * attached objects +0xD8 / +0xDC with 0x80034A68(obj+0x38, 0x222); each, when created, gets
 * 0x80034B9C(o, 0x40) and 0x80035694(o). Then SetVariantFromIndex, ApplyModeVariant,
 * PlaceAttachedObjects; +0xD4 = c(-0x4AE0), +0xC8 = 2, +0xC4 = c(-0x4AD4), +0xB0 = c(-0x4AD8);
 * 0x800B2754(obj, 0x8046B79C, 1), 0x800B0EB4(obj), 0x800B0BA4(obj). Returns r3 = object.
 * ===================================================================================== */
void port_TObjLobbyMain_Ctor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], r4 = ctx->gpr[4], par = ctx->gpr[5];
    /* base ctor, vtable, class word, virtual init, then the two attached objects */
    guest_call(ctx, PSO3_TObjFlyerBase_Ctor, self, r4);
    g_w32(ctx, self + LOBBYOBJ_VTABLE, LISADDI(-0x7fb9, -0x4838));
    g_w32(ctx, self + 0, g_u32(ctx, G_CLASSDESC_TOBJLOBBYMAIN));
    guest_call(ctx, g_u32(ctx, g_u32(ctx, self + LOBBYOBJ_VTABLE) + LOBBYMAIN_VTABLE_SLOT_INIT), self, par);
    g_w32(ctx, self + LOBBYMAIN_ATTACHED_A, guest_call(ctx, PSO3_Particle_CreateFlag0, self + LOBBYMAIN_POS, ATTACHED_PARTICLE_ID));
    if (g_u32(ctx, self + LOBBYMAIN_ATTACHED_A) != 0) {
        guest_call(ctx, PSO3_Object_Or2c, g_u32(ctx, self + LOBBYMAIN_ATTACHED_A), ATTACHED_FLAGS_2C);
        guest_call(ctx, PSO3_Flags2C_Set1, g_u32(ctx, self + LOBBYMAIN_ATTACHED_A));
    }
    g_w32(ctx, self + LOBBYMAIN_ATTACHED_B, guest_call(ctx, PSO3_Particle_CreateFlag0, self + LOBBYMAIN_POS, ATTACHED_PARTICLE_ID));
    if (g_u32(ctx, self + LOBBYMAIN_ATTACHED_B) != 0) {
        guest_call(ctx, PSO3_Object_Or2c, g_u32(ctx, self + LOBBYMAIN_ATTACHED_B), ATTACHED_FLAGS_2C);
        guest_call(ctx, PSO3_Flags2C_Set1, g_u32(ctx, self + LOBBYMAIN_ATTACHED_B));
    }
    /* pick and place the variant, then set the starting animation values and register the object */
    guest_call(ctx, PSO3_TObjLobbyMain_SetVariantFromIndex, self);
    guest_call(ctx, PSO3_TObjLobbyMain_ApplyModeVariant, self);
    guest_call(ctx, PSO3_TObjLobbyMain_PlaceAttachedObjects, self);
    g_w32(ctx, self + LOBBYMAIN_D4, g_u32(ctx, CONST_POOL(POOL_LOBBYMAIN_ONE)));
    g_w32(ctx, self + LOBBYMAIN_STATE, 2);
    g_w32(ctx, self + LOBBYMAIN_C4, g_u32(ctx, CONST_POOL(POOL_LOBBYMAIN_C4)));
    g_w32(ctx, self + LOBBYMAIN_SIGN_TIME, g_u32(ctx, CONST_POOL(POOL_LOBBYMAIN_B0)));
    guest_call(ctx, PSO3_TObjFieldBase_AllocVolumes, self, LISADDI(-0x7fb9, -0x4864), 1u);
    guest_call(ctx, PSO3_TObjFieldBase_UpdateVolumeWorldPos, self);
    guest_call(ctx, PSO3_TObjFieldBase_AssignIdAndRegister, self);
    ctx->gpr[3] = self;
}

/* =====================================================================================
 * 0x801D1C10  PSO3_TObjKabochaLobby_Update  (56 instructions)
 * r3 = pumpkin. State word +0xC8, float +0xCC.
 *   0: when 0x801D093C() == 5 -> state 2.
 *   2: +0xCC += c(-0x4AC4); when >= c(-0x4AC8): +0xCC = that, state 3.
 *   1: +0xCC -= c(-0x4AC4); when <= c(-0x4AC0): +0xCC = that, state 0.
 *   anything else: when 0x801D093C() != 5 -> state 1.
 * ===================================================================================== */
void port_TObjKabochaLobby_Update(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const s32 st = g_s32(ctx, self + KABOCHA_STATE);
    if (st == 2) {            /* fading in: up by 0.1 per frame, stop at 1.0 */
        o6_wf32(ctx, self + KABOCHA_FADE, g_f32(ctx, self + KABOCHA_FADE) + g_f32(ctx, CONST_POOL(POOL_KABOCHA_STEP)));
        const float f1 = g_f32(ctx, self + KABOCHA_FADE), lim = g_f32(ctx, CONST_POOL(POOL_KABOCHA_FULL));
        if (f1 >= lim) {
            o6_wf32(ctx, self + KABOCHA_FADE, lim);
            g_w32(ctx, self + KABOCHA_STATE, 3);
        }
    } else if (st == 1) {     /* fading out: down by 0.1 per frame, stop at 0.0 */
        o6_wf32(ctx, self + KABOCHA_FADE, g_f32(ctx, self + KABOCHA_FADE) - g_f32(ctx, CONST_POOL(POOL_KABOCHA_STEP)));
        const float f1 = g_f32(ctx, self + KABOCHA_FADE), lim = g_f32(ctx, CONST_POOL(POOL_KABOCHA_ZERO));
        if (f1 <= lim) {
            o6_wf32(ctx, self + KABOCHA_FADE, lim);
            g_w32(ctx, self + KABOCHA_STATE, 0);
        }
    } else if (st == 0) {     /* hidden: show when the lobby mode becomes 5 */
        if ((s32)guest_call(ctx, K_Lobby_GetMode) == KABOCHA_MODE)
            g_w32(ctx, self + KABOCHA_STATE, 2);
    } else {                  /* visible: hide when the lobby mode is no longer 5 */
        if ((s32)guest_call(ctx, K_Lobby_GetMode) != KABOCHA_MODE)
            g_w32(ctx, self + KABOCHA_STATE, 1);
    }
}

/* =====================================================================================
 * 0x801D1CF0  PSO3_TObjKabochaLobby_Create  (19 instructions)
 * r3 = parent record. Allocates 0xD0 bytes; when that worked, constructs with 0x801D1E28(mem,
 * [r13-0x5054], parent). Returns the object or 0.
 * ===================================================================================== */
void port_TObjKabochaLobby_Create(CPUState* ctx)
{
    const u32 par = ctx->gpr[3];
    u32 r = guest_call(ctx, K_Heap_Alloc, KABOCHA_SIZEOF);
    if (r != 0)
        r = guest_call(ctx, PSO3_TObjKabochaLobby_Ctor, r, g_u32(ctx, G_WEIGHT_OWNER_PTR), par);
    ctx->gpr[3] = r;
}

/* =====================================================================================
 * 0x801D1D3C  PSO3_TObjKabochaLobby_ReleaseModel  (14 instructions)
 * When the model pointer at r13-0x4998 is set: free it (0x8001C7F8(model, 1)) and clear the pointer.
 * ===================================================================================== */
void port_TObjKabochaLobby_ReleaseModel(CPUState* ctx)
{
    const u32 m = g_u32(ctx, SMALL_DATA(SD_KABOCHA_MODEL));
    ctx->gpr[3] = m;
    if (m != 0) {
        guest_call(ctx, K_Res_Free, m, 1u);
        g_w32(ctx, SMALL_DATA(SD_KABOCHA_MODEL), 0);
    }
}

/* =====================================================================================
 * 0x801D1D74  PSO3_TObjKabochaLobby_LoadModel  (23 instructions)
 * Allocates 0x444 bytes (0x8002C654); when that worked, 0x8001C990(mem, 5, 0x8046BA40, 0, 0, 0, 0).
 * Stores the result at r13-0x4998 and the value of 0x801D09E4() at r13-0x4994.
 * ===================================================================================== */
void port_TObjKabochaLobby_LoadModel(CPUState* ctx)
{
    u32 r = guest_call(ctx, K_Res_Alloc, LOBBY_MODEL_RES_SIZEOF);
    if (r != 0)
        r = guest_call(ctx, K_Res_Init, r, LOBBY_MODEL_RES_KIND, LISADDI(-0x7fb9, -0x45C0), 0u, 0u, 0u, 0u);
    g_w32(ctx, SMALL_DATA(SD_KABOCHA_MODEL), r);
    g_w32(ctx, SMALL_DATA(SD_KABOCHA_GLOBAL), guest_call(ctx, PSO3_Global_Get49b4));
}
