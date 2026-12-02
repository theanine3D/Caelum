/* mng.c - readable ports of PSO Ep.III story-cutscene message-window functions
 *
 * Areas covered:
 *   - TMessageText, the message window of the story cutscenes: the text-stream interpreter
 *     (ConsumeTextStream), the per-frame Update state machine, the "waiting for a button" prompt
 *     (InputAdvanceAtEnd, PromptShow, LayoutAndDraw, GetBoxOrigin), background drawing and the
 *     line-pointer lookup;
 *   - Text_MeasureWidth (pixel width of one text line);
 *   - small AE-layer helpers: TAeLayer_Update, TAeObjLayer_Update, TWaitThenFlag_Update,
 *     CardObj_SyncPositionFlag;
 *   - Cutscene_BeginShot (0x80253800): the camera-shot / panel switcher of the battle cut-in
 *     layer, ported with both of its jump tables verified against pso_ep3_jump_tables.txt.
 *
 * Everything is written against guest memory (big-endian, by guest address); rules are in port.h.
 * Addressing: r13 = 0x80581F20 (small data) -> SMALL_DATA(off); r2 = 0x80587340 (float pool) -> CONST_POOL(off).
 */
#include "port.h"
#include "layout.h"

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }
static f64 lfd(CPUState* c, u32 a) {                        /* lfd: a 64-bit double at a */
    union { u64 u; f64 f; } x; x.u = ((u64)g_u32(c, a) << 32) | g_u32(c, a + 4); return x.f;
}
static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }
static void setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }       /* a single argument */
static f64 fadds(f64 a, f64 b) { return (f64)(f32)(a + b); }
static f64 fsubs(f64 a, f64 b) { return (f64)(f32)(a - b); }
static f64 fmuls(f64 a, f64 b) { return (f64)(f32)(a * b); }
static f64 fmadds(CPUState* c, f64 a, f64 m, f64 b) {          /* a * m + b, one rounding */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, false, false, &r)) r = (f64)(f32)(a * m + b);
    return r;
}
/* fctiwz f, v then stfd f, at(r1): the 64-bit result goes to `at`; returns its low word */
static u32 ctiwz(CPUState* c, f64 v, u32 at) {
    u64 r = 0;
    if (!ppc_fctiw(c, v, true, &r)) port_branch("mng: float conversion refused");
    g_w32(c, at, (u32)(r >> 32)); g_w32(c, at + 4, (u32)r);
    return (u32)r;
}

/* ---- callee addresses ---- */
static const u32 K_Text_IsSjisLead       = PSO3_Text_IsSjisLead;   /* (byte) -> 1 for a Shift-JIS lead byte */
static const u32 K_SJIS_ToGlyphIndex     = PSO3_SJIS_ToGlyphIndex_800A2700;   /* (sjis code) -> glyph index */
static const u32 K_Text_GetCharWidthClass = PSO3_Text_GetCharWidthClass_800A2678;  /* (glyph index) -> width in the low byte */
static const u32 K_Object_IncIndex20     = PSO3_Object_IncIndex20;   /* (counter*) */
static const u32 K_Object_TestXor        = PSO3_Object_TestXor;   /* (counter*) */
static const u32 K_ParticleCtrl_CopyRgba_Thunk7 = PSO3_ParticleCtrl_CopyRgba_Thunk7;   /* (src*, dst rgba*) */
static const u32 K_AeObj_UpdateParticleCtrl34 = PSO3_AeObj_UpdateParticleCtrl34_8024F2A0;     /* (obj, rgba*) */
static const u32 K_UIObject_MarkForDelete = PSO3_UIObject_MarkForDelete_80017B74;  /* (obj) */
static const u32 K_CardObj_SetXY18       = PSO3_CardObj_SetXY18_8024F2E0;   /* (obj, f1 = x, f2 = y) */
static const u32 K_AeFlags4_ClearE0      = PSO3_AeFlags4_ClearE0;
static const u32 K_TAeAnimClipPlayer_Create_Thunk = PSO3_TAeAnimClipPlayer_Create_Thunk;  /* (kind) -> player */
static const u32 K_CardObjFlags_Test80   = PSO3_CardObjFlags_Test80;
static const u32 K_Pad_IsPressed         = PSO3_Pad_IsPressed;   /* (pad record*, button mask) */
static const u32 K_SE_Play               = PSO3_SE_Play_80130608;   /* (sound id, 0, 0, 0) */
static const u32 K_TMsg_SetWaitPrompt    = PSO3_TMessageText_SetWaitPrompt;   /* (this, on) */
static const u32 K_TMsg_SetFlag58_4      = PSO3_TMessageText_SetFlag58_4;
static const u32 K_TMsg_HasOwner         = PSO3_TMessageText_HasOwner;
static const u32 K_TMsg_ScrollOneLine    = PSO3_TMessageText_ScrollOneLine;
static const u32 K_TMsg_AdvanceTypewriter = PSO3_TMessageText_AdvanceTypewriter;
static const u32 K_TMsg_InputAdvanceAtEnd = PSO3_TMessageText_InputAdvanceAtEnd;
static const u32 K_TMsg_ConsumeTextStream = PSO3_TMessageText_ConsumeTextStream;
static const u32 K_TMsg_DrawBackground   = PSO3_TMessageText_DrawBackground;
static const u32 K_TMsg_PromptShow       = PSO3_TMessageText_PromptShow;
static const u32 K_TMsg_LayoutAndDraw    = PSO3_TMessageText_LayoutAndDraw;
static const u32 K_TMsg_GetBoxOrigin     = PSO3_TMessageText_GetBoxOrigin;
static const u32 K_TMsg_WrapLineIndex    = PSO3_TMessageText_WrapLineIndex;   /* (this, line) -> ring slot */
static const u32 K_TMsg_GetLinePtr       = PSO3_TMessageText_GetLinePtr;   /* (table*, index) -> string or 0 */
static const u32 K_Text_MeasureWidth     = PSO3_Text_MeasureWidth;
static const u32 K_CardObj_SyncPositionFlag = PSO3_CardObj_SyncPositionFlag;
static const u32 K_Anim_AdvanceFade      = PSO3_Anim_AdvanceFade;
static const u32 K_TAeLayer_DrawTransformed = PSO3_TAeLayer_DrawTransformed_8024ED4C; /* (layer, 0x38, out vec2*) */
static const u32 K_TAeLayer_Update       = PSO3_TAeLayer_Update;
static const u32 K_Table_IsIndexValid    = PSO3_Table_IsIndexValid;
static const u32 K_Table_GetEntryByIndex = PSO3_Table_GetEntryByIndex;
static const u32 K_TMsg_GetLinePtr_Thunk = PSO3_TMessageText_GetLinePtr_Thunk;   /* (table*, index, src*, count): append bytes */
static const u32 K_TMsg_MapTypeCode      = PSO3_Msg_MapTypeCode;   /* (this, r4 = code byte) -> 0..4 */
static const u32 K_TMsg_MeasureLine      = PSO3_TMessageText_MeasureLine;   /* (this) -> 1 when the next char fits */
static const u32 K_RingBuffer_GetByteWrapped = PSO3_RingBuffer_GetByteWrapped; /* (ring*, index) -> byte or 0 */
static const u32 K_RingBuffer_ReadByte   = PSO3_RingBuffer_ReadByte;   /* (ring*) -> byte (consumes) */
static const u32 K_RingBuffer_Get10      = PSO3_Object_Get10;   /* (ring*) -> number of bytes left */
static const u32 K_TMsg_SetFastForward   = PSO3_TMessageText_SetFastForward;   /* (this, on) */
static const u32 K_TMsg_MeasureAndWrap   = PSO3_TMessageText_MeasureAndWrap;
static const u32 K_TMsg_GetWrapLineIndex_Thunk = PSO3_TMessageText_GetWrapLineIndex_Thunk;
static const u32 K_TMsg_SetFastForward_Thunk = PSO3_TMessageText_SetFastForward_Thunk;
static const u32 K_Object_ProcessBit0    = PSO3_Object_ProcessBit0;
static const u32 K_sprintf               = SDK_sprintf;

/* Cutscene_BeginShot callees */
static const u32 K_Window_IsValidSize    = PSO3_Window_IsValidSize;   /* (this, r4 = shot) */
static const u32 K_Scene_GetCurrentId    = PSO3_Scene_GetCurrentId_802304C4;
static const u32 K_Table_GetPtrByIndex   = PSO3_Table_GetPtrByIndex;   /* (index) -> entry* or 0 */
static const u32 K_AeObj_AttachToMatrix  = PSO3_AeObj_AttachToMatrix;   /* (obj, r4 matrix src, r5 vec3*, r6 vec3*, f1, f2) */
static const u32 K_BattleHud_ClosePanel  = PSO3_BattleHud_ClosePanel;   /* (this, shot, keepFlag) -> 1 ok / 0 busy */
static const u32 K_Flags4_ClearBit1      = PSO3_Flags4_ClearBit1;
static const u32 K_TFieldOccupancy_RequestRefresh = PSO3_TFieldOccupancy_RequestRefresh;
static const u32 K_Vec3_Copy_ThunkT      = PSO3_Vec3_Copy_ThunkT;   /* (this, a*, b*, out*) */
static const u32 K_Float_InOpenRange     = PSO3_Float_InOpenRange;   /* (f1) -> 1 when inside the open range */
static const u32 K_atan2f                = PSO3_atan2f_8001594C;   /* (f1 = y, f2 = x) */
static const u32 K_sqrtf                 = PSO3_sqrtf_80015100;   /* (f1) */
static const u32 K_Heap_Alloc            = PSO3_Heap_Alloc_80134514;   /* (size) */
static const u32 K_TBattleCamera_CreateWithVec3 = PSO3_TBattleCamera_CreateWithVec3; /* (mem, this, owner, vec3*) */
static const u32 K_Object_SetTwoFloats   = PSO3_Object_SetTwoFloats;   /* (obj, f1, f2) */
static const u32 K_CamCard_SetMoveTarget = PSO3_CamCard_SetMoveTarget;   /* (cam, from*, to*, mode, frames) */
static const u32 K_Vec3_Copy_ThunkA      = PSO3_Vec3_Copy_ThunkA;   /* (cam, a*, b*, f1, f2) */
static const u32 K_TCamCard_PreAttack_Ctor = PSO3_TCamCard_PreAttack_Ctor; /* (mem, this, owner, params*) */
static const u32 K_TCamCardAutoElliLink_Ctor = PSO3_TCamCardAutoElliLink_Ctor; /* (mem, this, index, params*) */
static const u32 K_AiObj_CreateWithRandomVecAlt4 = PSO3_AiObj_CreateWithRandomVecAlt4; /* (this, owner, vec3*, f1) */
static const u32 K_AiObj_CreateWithRandomVecAlt3 = PSO3_AiObj_CreateWithRandomVecAlt3; /* (this, owner, code, vec3*, f1) */
static const u32 K_AiObj_CreateWithRandomVec = PSO3_AiObj_CreateWithRandomVec;     /* (this, owner, vec3*, code, f1) */
static const u32 K_AiObj_CreateWithRandomVecAlt = PSO3_AiObj_CreateWithRandomVecAlt;  /* (this, owner, vec3*, code, f1) */
static const u32 K_AiObj_CreateWithRandomVecAlt2 = PSO3_AiObj_CreateWithRandomVecAlt2; /* (this, owner, vec3*, f1) */
static const u32 K_Object_SetB4Bit3      = PSO3_Object_SetB4Bit3;
static const u32 K_Vec3_Copy_ThunkL      = PSO3_Vec3_Copy_ThunkL;   /* (cam, vec3*) */
static const u32 K_ActionPool_CheckFlag  = PSO3_ActionPool_CheckFlag;
static const u32 K_Table_MapFlag         = PSO3_Table_MapFlag;   /* (this, shot) -> 0 / 1 */
static const u32 K_Window_ApplyPreset8045af18 = PSO3_Window_ApplyPreset8045af18_8015536C; /* (slot) */
static const u32 K_Window_ApplyPreset_b  = PSO3_Window_ApplyPreset_b;      /* (slot) */

/* ---- fixed guest addresses ---- */
static const u32 K_BiasPlain   = G_BIAS_PLAIN;   /* pool double 2^52 (int-to-float bias, unsigned form) */
static const u32 K_BiasSigned  = G_BIAS_SIGNED;   /* pool double 2^52 + 2^31 (signed form: word ^ 0x80000000) */
static const u32 K_FadeColorFmt = G_FADE_COLOR_FMT;  /* sprintf format of the "C<digit>" colour escape line (see ConsumeTextStream) */
static const u32 K_PadRecords  = G_BATTLE_SEAT_TABLE;   /* array of 0x50-byte pad records; +0x20 is the pressed-state block */
static const u32 K_ShotTbl     = G_DIRECTOR_BASE;   /* r29 of BeginShot: base of the shot parameter tables */

/* ---- named constants ---- */
#define F64_HI_WORD     0x43300000u   /* high word of the int-to-float bias double 2^52 (low word holds the integer) */
#define SIGN_FLIP       0x80000000u   /* xor turns a signed word into the biased (unsigned) form of the 2^52 + 2^31 bias */
#define VT_DELETE       0x08          /* vtable slot 2: (obj, 1) delete */
#define VT_UPDATE       0x0C          /* vtable slot 3: (obj) update / draw */
#define SJIS_SPACE_WIDTH 9            /* pixel width of an ASCII space */
#define TEXT_ESC_TAB    9             /* start of the colour escape "\t C <digit>" */
#define TEXT_ESC_C      0x43          /* 'C' of the colour escape */
#define SE_CONFIRM      0x52D00u      /* sound id of the confirm click */
#define PAD_BTN_CONFIRM 4             /* pad button mask of the confirm button */
#define CARD_FLAG_FINISHED_BIT 8      /* bit 8 of a card object's +4 word: finished */

/* TAeLayer / TAeObjLayer / TWaitThenFlag fields */
enum {
    AELAYER_CARD     = 0x1C,   /* embedded card object (also the particle control of TAeObjLayer) */
    AELAYER_FLAGS    = 0x20,   /* bit 3 (0x8): delete the layer once the card has finished */
    AEOBJ_FADE       = 0xA4,   /* TAeObjLayer fade counter */
    WAITFLAG_DONE    = 0x20,   /* TWaitThenFlag: done flag */
    WAITFLAG_COUNTER = 0x24    /* TWaitThenFlag: counter */
};

/* TMessageText fields (flags at +0x58: 0x1 hold, 0x2 fast-forward, 0x4 hidden, 0x10 card
 * background, 0x20 button-advance armed) */
enum {
    MSG_POS_X       = 0x24,   /* integer x of the window */
    MSG_POS_Y       = 0x28,   /* integer y of the window */
    MSG_CUR_LINE    = 0x38,   /* current line */
    MSG_COLOR       = 0x3C,   /* colour index set by the "\t C <digit>" escape */
    MSG_STATE       = 0x40,   /* 0 reading text, 1 typewriter, 2 scrolling, 3 waiting for a button, 4/5 waiting for the owner */
    MSG_FLAGS       = 0x58,
    MSG_PAD_INDEX   = 0x64,   /* pad record index */
    MSG_BG_CARD     = 0x80,   /* background card object */
    MSG_BG_REQUEST  = 0x84,   /* pending request for the background card (1 = recreate, 2 = remove) */
    MSG_ARROW       = 0x88,   /* prompt arrow object */
    MSG_TEXT_SRC    = 0x8C,   /* text source (0 = none) */
    MSG_RING        = 0x90,   /* text ring buffer */
    MSG_LINES       = 0xA4    /* line table */
};
enum {
    MSG_FLAG_HOLD       = 0x1,
    MSG_FLAG_HIDDEN     = 0x4,
    MSG_FLAG_CARD_BG    = 0x10,
    MSG_FLAG_ADVANCE    = 0x20
};
enum { MSG_ST_READING = 0, MSG_ST_TYPEWRITER = 1, MSG_ST_SCROLL = 2, MSG_ST_WAIT_BUTTON = 3,
       MSG_ST_WAIT_OWNER = 4, MSG_ST_WAIT_OWNER_HIDE = 5 };

/* Cutscene_BeginShot (battle cut-in layer) fields */
enum {
    CAMDIR_STATE        = 0x20,   /* current shot */
    CAMDIR_MODE       = 0x24,   /* previous shot */
    CAMDIR_SHOT    = 0x1C,   /* set to -1 when a shot starts */
    CAMDIR_TARGET_OBJ     = 0x44,   /* camera / card object */
    CAMDIR_SEAT = 0x48,   /* character index */
    SHOT_STAGE      = 0x50,   /* stage index */
    SHOT_SLOT_AUTOELLI_A = 0xA0,   /* auto-elli link (shot 5) */
    SHOT_SLOT_PANEL = 0xA4,   /* panel closed by shot 1 */
    SHOT_SLOT_AUTOELLI_B = 0xA8,   /* auto-elli link (shots 13/14) */
    SHOT_SLOT_AI    = 0xAC,   /* AI object (shots 6..9, 12) */
    SHOT_SLOT_CAM_B = 0xB0,   /* camera shot 3 */
    SHOT_SLOT_CAM_A = 0xB4,   /* camera shot 2 */
    SHOT_SLOT_PREATTACK = 0xBC,   /* pre-attack card (shot 4) */
    SHOT_EFFECT_STARTED = 0xC8
};

/* TCardCameraDirector fields (same names as ui/btl.c; the "shot" state of this class) */
enum {
    CAMDIR_NEW_SHOT        = 0x6C,   /* shot id chosen for the current event */
    CAMDIR_EVENT_ID        = 0x74,   /* battle event id */
    CAMDIR_SAVED_EVENT_ID  = 0xC0,   /* event id saved when a camera shot starts */
    CAMDIR_SAVED_FIELD_6C  = 0xC4    /* CAMDIR_NEW_SHOT saved when a camera shot starts */
};

/* camera-director data block (G_DIRECTOR_BASE) offsets; the first three are named as in battle/card_req_8a.c */
enum {
    DIRECTOR_KINDS            = 0x5A98,   /* u16 kind per slot */
    DIRECTOR_POSITIONS        = 0x5AA0,   /* vec3 (12 bytes) per slot */
    DIRECTOR_SCALARS          = 0x5AD0,   /* f32 per slot */
    DIRECTOR_SEAT_OFFSETS     = 0x5A38,   /* per seat (0xC bytes): x offset at +0, z offset at +8, added to shot 3 (event 0xE) */
    DIRECTOR_PREATTACK_PARAMS = 0x5AE0,   /* shot 4 parameter record per seat (0x2C bytes) */
    DIRECTOR_SHOT3_STAGES     = 0x5BA0,   /* shot 3 keyframe table per stage (0x48 bytes) */
    DIRECTOR_SHOT3_STAGES_E   = 0x5C30,   /* the same for event 0xE */
    DIRECTOR_SHOT2_STAGES     = 0x5CC0,   /* shot 2 keyframe table per stage (0x48 bytes) */
    DIRECTOR_SEAT_ANCHORS     = 0x7700,   /* vec3 per seat: AE attach position */
    DIRECTOR_SEAT_HEIGHTS     = 0x7730,   /* f32 per seat: AE attach scale */
    DIRECTOR_SEAT_CODES       = 0x7740,   /* s16 per seat: character code */
    DIRECTOR_AUTOELLI_PARAMS  = 0x7748    /* auto-elli link parameter record per seat (0x58 bytes) */
};

/* float pool constants (r2-relative) and data addresses */
#define POOL_ZERO        CONST_POOL(-0x3F60)   /* f32 0.0 */
#define POOL_ONE         CONST_POOL(-0x3F54)   /* f32 1.0 */
#define POOL_SHOT_SPEED  CONST_POOL(-0x3F50)   /* f32 0.18: camera move factor passed as both floats to Vec3_Copy_ThunkA */
#define POOL_LIFT_Y      CONST_POOL(-0x3F4C)   /* f32 10.0: height added to the AI-object start position */
#define POOL_BOX_ORIGIN_INIT CONST_POOL(-0x3AE8) /* f32 0.0: initial box origin */
#define POOL_PROMPT_LINE_STEP CONST_POOL(-0x3AF0) /* f32 21.0: pixel height of one text line */
#define ANGLE_SCALE_ADDR G_AIM_UNITS_PER_RAD   /* f64 10430.38 = 65536 / (2 pi): radians -> 16-bit angle units */
#define ANGLE_BIAS_ADDR  G_AIM_I2F_BIAS   /* f64 2^52 + 2^31: int-to-float bias (signed form) */
#define ANGLE_TO_DEG_ADDR G_AIM_ANGLE_UNIT  /* f64 0.0054931640625 = 360 / 65536: angle units -> degrees */
#define SHOT_CAM_TEMPLATE_A G_SHOT_CAM_TEMPLATE_A /* 12 words copied into the shot-2 camera parameter block (all zero) */
#define SHOT_CAM_TEMPLATE_B G_SHOT_CAM_TEMPLATE_B /* 12 words copied into the shot-3 camera parameter block (all zero) */
#define SHOT_VEC3_MINUS1_1_MINUS1 G_SHOT_VEC3_MINUS1_1_MINUS1 /* vec3 (-1.0, 1.0, -1.0) given to Vec3_Copy_ThunkL */

/* =====================================================================================
 *  Text measuring
 * ===================================================================================== */

/* PSO3_Text_MeasureWidth(str) (original: 0x80293A18, 54 ins): the pixel width of a Shift-JIS
 * line.  A space adds 9; the colour escape "\t C <digit>" (tab, 'C', '0'..'9') is skipped; every
 * other character adds its glyph width class (low byte of GetCharWidthClass(SJIS_ToGlyphIndex(code))).
 * Unlike the wrapped-height measurer a newline is not special.  A null string gives 0. */
void port_Text_MeasureWidth(CPUState* ctx) {
    u32 p = ctx->gpr[3];
    if (p == 0) { ctx->gpr[3] = 0; return; }

    u32 width = 0;
    while (g_u8(ctx, p) != 0) {
        u32 hi = g_u8(ctx, p);
        p++;
        if (hi == TEXT_ESC_TAB && g_u8(ctx, p) == TEXT_ESC_C && g_u8(ctx, p + 1) >= 0x30 && g_u8(ctx, p + 1) <= 0x39) {
            p += 2;
            continue;
        }
        if (hi == 0x20) { width += SJIS_SPACE_WIDTH; continue; }
        u32 lo;
        if (guest_call(ctx, K_Text_IsSjisLead, hi) != 0) {
            lo = g_u8(ctx, p);
            p++;
        } else {
            lo = hi;
            hi = 0;
        }
        const u32 code = (lo & 0xFFu) | ((hi << 8) & 0xFF00u);
        const u32 glyph = guest_call(ctx, K_SJIS_ToGlyphIndex, code);
        width += guest_call(ctx, K_Text_GetCharWidthClass, glyph) & 0xFFu;
    }
    ctx->gpr[3] = width;
}

/* =====================================================================================
 *  AE layers
 * ===================================================================================== */

/* PSO3_TAeLayer_Update(this) (original: 0x8024EA80, 24 ins): runs the embedded card object's
 * virtual update (vtable slot 3 of the object at +0x1C); when that object's "finished" flag
 * (bit 8 of its +4 word) is set and this layer's flags (+0x20) have bit 3 (0x8), marks the layer
 * for deletion. */
void port_TAeLayer_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 card = self + AELAYER_CARD;
    const u32 vtable = g_u32(ctx, card);
    guest_call(ctx, g_u32(ctx, vtable + 0x0C), card);
    const u32 finished = (g_u32(ctx, card + 4) >> CARD_FLAG_FINISHED_BIT) & 1u;      /* CardObjFlags_Test80 */
    if (finished != 0 && (g_u32(ctx, self + AELAYER_FLAGS) & 0x8u) != 0)
        guest_call(ctx, K_UIObject_MarkForDelete, self);
}

/* PSO3_TAeObjLayer_Update(this) (original: 0x8029243C, 20 ins): advances the fade counter at
 * +0xA4, interpolates its RGBA (a 16-byte colour on the stack), hands that colour to the embedded
 * particle control at +0x1C, then runs TAeLayer_Update. */
void port_TAeObjLayer_Update(CPUState* ctx) {
    enum { FRAME = 0x20, RGBA = 0x08 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_Object_IncIndex20, self + AEOBJ_FADE);
    guest_call(ctx, K_ParticleCtrl_CopyRgba_Thunk7, self + AEOBJ_FADE, sp + RGBA);
    guest_call(ctx, K_AeObj_UpdateParticleCtrl34, self + AELAYER_CARD, sp + RGBA);
    guest_call(ctx, K_TAeLayer_Update, self);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TWaitThenFlag_Update(this) (original: 0x80295194, 21 ins): while the done flag (+0x20) is
 * clear, steps the counter at +0x24; when the counter test comes out 0 (finished) sets the flag. */
void port_TWaitThenFlag_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (g_s32(ctx, self + WAITFLAG_DONE) != 0) return;
    guest_call(ctx, K_Object_IncIndex20, self + WAITFLAG_COUNTER);
    if (guest_call(ctx, K_Object_TestXor, self + WAITFLAG_COUNTER) == 0)
        g_w32(ctx, self + WAITFLAG_DONE, 1);
}

/* PSO3_CardObj_SyncPositionFlag(this) (original: 0x80295998, 70 ins): the background card object
 * of a message window (at +0x80): places it at the integer position (+0x24, +0x28) of the window,
 * runs its virtual update (vtable slot 3) and, once its finished flag is set, applies the pending
 * request at +0x84: 1 = delete the card and create a fresh clip player of kind 1 (stored at
 * +0x80, request cleared); 2 = delete the card and clear both. */
void port_CardObj_SyncPositionFlag(CPUState* ctx) {
    enum { FRAME = 0x20, CVT_A = 0x08, CVT_B = 0x10 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    u32 card = g_u32(ctx, self + MSG_BG_CARD);
    if (card == 0) { port_frame_leave(ctx, FRAME); return; }

    /* place the background card at the window position (int -> float) */
    const u32 px = g_u32(ctx, self + MSG_POS_X);
    const u32 py = g_u32(ctx, self + MSG_POS_Y);
    const f64 bias = lfd(ctx, K_BiasSigned);
    g_w32(ctx, sp + CVT_A, F64_HI_WORD);
    g_w32(ctx, sp + CVT_A + 4, px ^ SIGN_FLIP);
    g_w32(ctx, sp + CVT_B, F64_HI_WORD);
    g_w32(ctx, sp + CVT_B + 4, py ^ SIGN_FLIP);
    const f64 x = fsubs(lfd(ctx, sp + CVT_A), bias);
    const f64 y = fsubs(lfd(ctx, sp + CVT_B), bias);
    setf(ctx, 1, x); setf(ctx, 2, y);
    guest_call(ctx, K_CardObj_SetXY18, card);

    /* update the card, then apply the pending request once it has finished */
    card = g_u32(ctx, self + MSG_BG_CARD);
    guest_call(ctx, g_u32(ctx, g_u32(ctx, card) + VT_UPDATE), card);          /* virtual update */

    if (((g_u32(ctx, g_u32(ctx, self + MSG_BG_CARD) + 4) >> CARD_FLAG_FINISHED_BIT) & 1u) != 0) {       /* CardObjFlags_Test80 */
        const u32 request = g_u32(ctx, self + MSG_BG_REQUEST);
        if (request == 1) {
            card = g_u32(ctx, self + MSG_BG_CARD);
            if (card != 0) guest_call(ctx, g_u32(ctx, g_u32(ctx, card) + VT_DELETE), card, 1);  /* delete */
            g_w32(ctx, self + MSG_BG_CARD, 0);
            g_w32(ctx, self + MSG_BG_CARD, guest_call(ctx, K_TAeAnimClipPlayer_Create_Thunk, 1));
            g_w32(ctx, self + MSG_BG_REQUEST, 0);
        } else if (request == 2) {
            card = g_u32(ctx, self + MSG_BG_CARD);
            if (card != 0) guest_call(ctx, g_u32(ctx, g_u32(ctx, card) + VT_DELETE), card, 1);  /* delete */
            g_w32(ctx, self + MSG_BG_CARD, 0);
            g_w32(ctx, self + MSG_BG_REQUEST, 0);
        }
    }
    port_frame_leave(ctx, FRAME);
}

/* =====================================================================================
 *  TMessageText: the cutscene message window.
 *  Fields used: +0x20 line count, +0x34 first visible ring slot, +0x38 current line, +0x3C
 *  colour index, +0x40 state (0 reading text, 1 typewriter, 2 scrolling, 3 waiting for a button,
 *  4/5 waiting for the owner), +0x44 current line width (float), +0x58 flags (0x1 hold,
 *  0x2 fast-forward, 0x4 hidden, 0x10 card background, 0x20 button-advance armed), +0x64 pad index,
 *  +0x80 background card, +0x84 owner/request, +0x88 prompt arrow, +0x8C text source,
 *  +0x90 text ring buffer, +0xA4 line table.
 * ===================================================================================== */

/* PSO3_TMessageText_GetLinePtr(table, index) (original: 0x80294CF0, 19 ins): the string pointer
 * of line `index` of a line table (table+8 holds the pointer array); 0 when the table has no
 * array or the index is out of range. */
void port_TMessageText_GetLinePtr(CPUState* ctx) {
    const u32 table = ctx->gpr[3];
    const u32 index = ctx->gpr[4];
    if (guest_call(ctx, K_Table_IsIndexValid, table, index) != 0)
        ctx->gpr[3] = g_u32(ctx, g_u32(ctx, table + 8) + (index << 2));
    else
        ctx->gpr[3] = 0;
}

/* PSO3_TMessageText_InputAdvanceAtEnd(this) (original: 0x802937B4, 35 ins): in the "waiting for a
 * button" state (+0x40 == 3), when button-advance is armed (flags & 0x20) and the owner pad's
 * confirm button (mask 4) is pressed: plays the confirm sound and clears the wait prompt.
 * Host-side effect: plays a sound. */
void port_TMessageText_InputAdvanceAtEnd(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (g_u32(ctx, self + MSG_STATE) != MSG_ST_WAIT_BUTTON) return;
    if ((g_u32(ctx, self + MSG_FLAGS) & MSG_FLAG_ADVANCE) == 0) return;
    const u32 pad = K_PadRecords + g_u32(ctx, self + MSG_PAD_INDEX) * 0x50u + 0x20u;
    if (guest_call(ctx, K_Pad_IsPressed, pad, PAD_BTN_CONFIRM) == 0) return;
    guest_call(ctx, K_SE_Play, SE_CONFIRM, 0, 0, 0);
    guest_call(ctx, K_TMsg_SetWaitPrompt, self, 0);
}

/* PSO3_TMessageText_PromptShow(this) (original: 0x802957B0, 11 ins): while waiting for a button
 * (+0x40 == 3) lays out and draws the prompt arrow. */
void port_TMessageText_PromptShow(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (g_s32(ctx, self + MSG_STATE) == MSG_ST_WAIT_BUTTON)
        guest_call(ctx, K_TMsg_LayoutAndDraw, self);
}

/* PSO3_TMessageText_GetBoxOrigin(this, float* outX, float* outY) (original: 0x802958D4, 45 ins):
 * the top-left of the text area.  Both outputs start at the pool constant r2-0x3AE8; with the
 * card-background flag (0x10) the origin is read from the background card via
 * TAeLayer_DrawTransformed(card, 0x38, &tmp); otherwise it is the integer position (+0x24, +0x28)
 * converted to float. */
void port_TMessageText_GetBoxOrigin(CPUState* ctx) {
    enum { FRAME = 0x50, TMP = 0x08, CVT_A = 0x38, CVT_B = 0x40 };
    const u32 self = ctx->gpr[3];
    const u32 outX = ctx->gpr[4];
    const u32 outY = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, FRAME);

    const f64 init = lfs(ctx, POOL_BOX_ORIGIN_INIT);
    stfs(ctx, outX, init);
    stfs(ctx, outY, init);
    if ((g_u32(ctx, self + MSG_FLAGS) & MSG_FLAG_CARD_BG) != 0) {
        const u32 card = g_u32(ctx, self + MSG_BG_CARD);
        if (card != 0) {
            guest_call(ctx, K_TAeLayer_DrawTransformed, card, 0x38, sp + TMP);
            stfs(ctx, outX, lfs(ctx, sp + TMP));
            stfs(ctx, outY, lfs(ctx, sp + TMP + 4));
        }
    } else {
        const f64 bias = lfd(ctx, K_BiasSigned);
        g_w32(ctx, sp + CVT_A, F64_HI_WORD);
        g_w32(ctx, sp + CVT_A + 4, g_u32(ctx, self + MSG_POS_X) ^ SIGN_FLIP);
        stfs(ctx, outX, fsubs(lfd(ctx, sp + CVT_A), bias));
        g_w32(ctx, sp + CVT_B, F64_HI_WORD);
        g_w32(ctx, sp + CVT_B + 4, g_u32(ctx, self + MSG_POS_Y) ^ SIGN_FLIP);
        stfs(ctx, outY, fsubs(lfd(ctx, sp + CVT_B), bias));
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TMessageText_LayoutAndDraw(this) (original: 0x802956CC, 57 ins): positions the prompt
 * arrow (object at +0x88): x = box origin x + pixel width of the current wrapped line,
 * y = box origin y + 0.5-ish line step (pool r2-0x3AF0) * current line number (+0x38); then
 * clears the arrow's flag bits 0x1F, sets its XY and calls its virtual draw (vtable slot 3). */
void port_TMessageText_LayoutAndDraw(CPUState* ctx) {
    enum { FRAME = 0x30, Y = 0x08, X = 0x0C, CVT_W = 0x10, CVT_L = 0x18 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    if (g_u32(ctx, self + MSG_ARROW) == 0) { port_frame_leave(ctx, FRAME); return; }

    /* box origin, then the pixel width of the current wrapped line */
    guest_call(ctx, K_TMsg_GetBoxOrigin, self, sp + X, sp + Y);
    const u32 slot = guest_call(ctx, K_TMsg_WrapLineIndex, self, g_u32(ctx, self + MSG_CUR_LINE));
    const u32 line = guest_call(ctx, K_TMsg_GetLinePtr, self + MSG_LINES, slot);
    const u32 width = guest_call(ctx, K_Text_MeasureWidth, line);

    /* x += width, y += line step * line number (int-to-float via the 2^52 bias trick) */
    g_w32(ctx, sp + CVT_W + 4, width);
    g_w32(ctx, sp + CVT_W, F64_HI_WORD);
    const f64 step = lfs(ctx, POOL_PROMPT_LINE_STEP);
    const f64 y0 = lfs(ctx, sp + Y);
    const f64 widthF = fsubs(lfd(ctx, sp + CVT_W), lfd(ctx, K_BiasPlain));
    stfs(ctx, sp + X, fadds(lfs(ctx, sp + X), widthF));
    g_w32(ctx, sp + CVT_L, F64_HI_WORD);
    g_w32(ctx, sp + CVT_L + 4, g_u32(ctx, self + MSG_CUR_LINE) ^ SIGN_FLIP);
    const f64 lineF = fsubs(lfd(ctx, sp + CVT_L), lfd(ctx, K_BiasSigned));
    stfs(ctx, sp + Y, fmadds(ctx, step, lineF, y0));

    /* place the arrow and draw it */
    const u32 arrow = g_u32(ctx, self + MSG_ARROW);
    guest_call(ctx, K_AeFlags4_ClearE0, arrow);
    const u32 arrow2 = g_u32(ctx, self + MSG_ARROW);
    setf(ctx, 1, lfs(ctx, sp + X));
    setf(ctx, 2, lfs(ctx, sp + Y));
    guest_call(ctx, K_CardObj_SetXY18, arrow2);
    const u32 arrow3 = g_u32(ctx, self + MSG_ARROW);
    guest_call(ctx, g_u32(ctx, g_u32(ctx, arrow3) + VT_UPDATE), arrow3);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TMessageText_DrawBackground(this) (original: 0x80295B2C, 13 ins): with the card-background
 * flag (0x10) syncs/updates the background card, otherwise advances the plain fade animation. */
void port_TMessageText_DrawBackground(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if ((g_u32(ctx, self + MSG_FLAGS) & MSG_FLAG_CARD_BG) != 0)
        guest_call(ctx, K_CardObj_SyncPositionFlag, self);
    else
        guest_call(ctx, K_Anim_AdvanceFade, self);
}

/* PSO3_TMessageText_Update(this) (original: 0x802944B4, 68 ins): per-frame tick.  Does nothing
 * without a text source (+0x8C) or when hidden (flags & 4).  Otherwise draws the background and
 * the prompt, then runs the state machine on +0x40:
 *   0 ConsumeTextStream   1 AdvanceTypewriter (finished -> state 0)
 *   2 ScrollOneLine (done -> state 0)   3 InputAdvanceAtEnd
 *   4 / 5 wait until the owner (+0x84) is gone -> state 0 (5 additionally sets flag 4). */
void port_TMessageText_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (g_u32(ctx, self + MSG_TEXT_SRC) == 0) return;
    if ((g_u32(ctx, self + MSG_FLAGS) & MSG_FLAG_HIDDEN) != 0) return;

    guest_call(ctx, K_TMsg_DrawBackground, self);
    guest_call(ctx, K_TMsg_PromptShow, self);
    switch (g_s32(ctx, self + MSG_STATE)) {
    case MSG_ST_READING:
        guest_call(ctx, K_TMsg_ConsumeTextStream, self);
        break;
    case MSG_ST_TYPEWRITER:
        if (guest_call(ctx, K_TMsg_AdvanceTypewriter, self) != 0) g_w32(ctx, self + MSG_STATE, 0);
        break;
    case MSG_ST_SCROLL:
        if (guest_call(ctx, K_TMsg_ScrollOneLine, self) != 0) g_w32(ctx, self + MSG_STATE, 0);
        break;
    case MSG_ST_WAIT_BUTTON:
        guest_call(ctx, K_TMsg_InputAdvanceAtEnd, self);
        break;
    case MSG_ST_WAIT_OWNER:
        if (guest_call(ctx, K_TMsg_HasOwner, self) == 0) g_w32(ctx, self + MSG_STATE, 0);
        break;
    case MSG_ST_WAIT_OWNER_HIDE:
        if (guest_call(ctx, K_TMsg_HasOwner, self) == 0) {
            g_w32(ctx, self + MSG_STATE, 0);
            guest_call(ctx, K_TMsg_SetFlag58_4, self);
        }
        break;
    default:
        break;
    }
}

/* PSO3_TMessageText_ConsumeTextStream(this) (original: 0x80294148, 219 ins): drains the text
 * ring buffer at +0x90 into the line table at +0xA4 until something needs a frame boundary.
 * Each round peeks the next byte and picks an action (r26 in the original):
 *   0 skip n bytes            1 append n bytes (n = 1 or 2 for a double-byte char) to the current
 *                             line, writing the "colour" line first when the line has no entry yet
 *   2 end of stream: clear fast-forward, stop
 *   3 line break (MeasureAndWrap)     4 next line (GetWrapLineIndex thunk)
 *   5 clear text (SetFastForward thunk)   6 wait-for-button prompt   7 consume + ProcessBit0, stop
 * Byte classes: 0 = end; 9 followed by 'C' + digit = colour escape (colour index at +0x3C, 3 bytes
 * skipped); other control bytes <= 0x1F go through MapTypeCode (0x0A -> 0 newline-like etc).
 * `counted` (r30) / `pending` (r29) track characters appended since the last break so a following
 * break knows whether the line is empty. */
void port_TMessageText_ConsumeTextStream(CPUState* ctx) {
    enum { FRAME = 0x30, BYTE = 0x08, LINEBUF = 0x0C };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 ring = self + MSG_RING;
    const u32 lines = self + MSG_LINES;

    if ((s32)guest_call(ctx, K_RingBuffer_Get10, ring) <= 0) { port_frame_leave(ctx, FRAME); return; }

    s32 pending = 0;                     /* r29 */
    bool more = true;                    /* r31 */
    while (more) {
        const u32 first = guest_call(ctx, K_RingBuffer_GetByteWrapped, ring, 0);
        const u32 code = first & 0xFFu;
        g_w8(ctx, sp + BYTE, first);
        s32 count = 0;                   /* r27: bytes this action consumes */
        bool counted = false;            /* r30 */
        s32 action = 8;                  /* r26 */

        if (code == 0) {
            action = (pending > 0) ? 3 : 2;
        } else {
            const u32 type = guest_call(ctx, K_TMsg_MapTypeCode, self, code);
            if (type == 4) {
                const u32 b = g_u8(ctx, sp + BYTE);
                if (b == TEXT_ESC_TAB) {
                    const u32 c1 = guest_call(ctx, K_RingBuffer_GetByteWrapped, ring, 1) & 0xFFu;
                    const u32 c2 = guest_call(ctx, K_RingBuffer_GetByteWrapped, ring, 2) & 0xFFu;
                    if (c1 == TEXT_ESC_C && c2 >= 0x30 && c2 <= 0x39) {
                        g_w32(ctx, self + MSG_COLOR, c2 - 0x30);
                        action = 1;
                        count = 3;
                    } else {
                        action = 0;
                        count = 1;
                    }
                } else if (b <= 0x1F) {
                    action = 0;
                    count = 1;
                } else if (guest_call(ctx, K_TMsg_MeasureLine, self) != 0) {
                    action = 1;
                    const u32 lead = guest_call(ctx, K_Text_IsSjisLead, g_u8(ctx, sp + BYTE));
                    counted = true;
                    count = (lead != 0) ? 2 : 1;
                } else {
                    action = (pending > 0) ? 3 : 4;
                }
            } else if (pending > 0) {
                action = 3;
            } else {
                switch (type) {
                case 0: action = 4; break;
                case 1: action = 5; break;
                case 2: action = 6; break;
                case 3: action = 7; break;
                default: break;
                }
                count = 1;
            }
        }

        switch (action) {
        case 2:                                              /* end of stream */
            guest_call(ctx, K_TMsg_SetFastForward, self, 0);
            more = false;
            break;
        case 0:                                              /* skip */
            for (s32 i = 0; i < count; i++) guest_call(ctx, K_RingBuffer_ReadByte, ring);
            break;
        case 1: {                                            /* append to the current line */
            u32 slot = guest_call(ctx, K_TMsg_WrapLineIndex, self, g_u32(ctx, self + MSG_CUR_LINE));
            if (guest_call(ctx, K_Table_GetEntryByIndex, lines, slot) == 0) {
                guest_call(ctx, K_sprintf, sp + LINEBUF, K_FadeColorFmt, g_u32(ctx, self + MSG_COLOR));
                slot = guest_call(ctx, K_TMsg_WrapLineIndex, self, g_u32(ctx, self + MSG_CUR_LINE));
                guest_call(ctx, K_TMsg_GetLinePtr_Thunk, lines, slot, sp + LINEBUF, 3);
            }
            if (counted) pending += count;
            for (s32 i = 0; i < count; i++) {
                const u32 b = guest_call(ctx, K_RingBuffer_ReadByte, ring);
                g_w8(ctx, sp + BYTE, b);
                slot = guest_call(ctx, K_TMsg_WrapLineIndex, self, g_u32(ctx, self + MSG_CUR_LINE));
                guest_call(ctx, K_TMsg_GetLinePtr_Thunk, lines, slot, sp + BYTE, 1);
            }
            break;
        }
        case 7:
            for (s32 i = 0; i < count; i++) guest_call(ctx, K_RingBuffer_ReadByte, ring);
            guest_call(ctx, K_Object_ProcessBit0, self);
            more = false;
            break;
        case 3: case 4: case 5: case 6:
            for (s32 i = 0; i < count; i++) guest_call(ctx, K_RingBuffer_ReadByte, ring);
            if (action == 3) guest_call(ctx, K_TMsg_MeasureAndWrap, self);
            else if (action == 4) guest_call(ctx, K_TMsg_GetWrapLineIndex_Thunk, self);
            else if (action == 5) guest_call(ctx, K_TMsg_SetFastForward_Thunk, self);
            else guest_call(ctx, K_TMsg_SetWaitPrompt, self, 1);
            if ((g_u32(ctx, self + MSG_FLAGS) & MSG_FLAG_HOLD) != 0) pending = 0;
            else more = false;
            break;
        default:
            break;
        }
    }
    port_frame_leave(ctx, FRAME);
}

/* =====================================================================================
 *  Cutscene_BeginShot
 * ===================================================================================== */

/* angle = atan2f(x, z) converted to the game's integer angle units and back to float, the
 * recompiler's double-precision idiom: (f32)(k * (double)(s32)ctiwz(c * atan)).  `hiSlot` is the
 * stack slot whose high word holds 0x43300000 and low word the biased integer; `ctSlot` receives
 * the fctiwz result.  The two slots swap between the shot cases (same stack bytes). */
static f64 shot_angle(CPUState* ctx, u32 sp, f64 x, f64 z, u32 hiSlot, u32 ctSlot) {
    /* atan2f(x, z), scaled to angle units, truncated, then scaled to degrees */
    setf(ctx, 1, x); setf(ctx, 2, z);
    guest_call(ctx, K_atan2f);
    const f64 a = ctx->fpr[1];
    g_w32(ctx, sp + hiSlot, 0x43300000u);
    const f64 scale = lfd(ctx, ANGLE_SCALE_ADDR);
    const f64 bias = lfd(ctx, ANGLE_BIAS_ADDR);
    const f64 k = lfd(ctx, ANGLE_TO_DEG_ADDR);
    const u32 low = ctiwz(ctx, scale * a, sp + ctSlot);
    g_w32(ctx, sp + hiSlot + 4, low ^ 0x80000000u);
    const f64 n = lfd(ctx, sp + hiSlot) - bias;
    return (f64)(f32)(k * n);
}

/* Copy `words` guest words. */
static void copy_words(CPUState* ctx, u32 dst, u32 src, u32 words) {
    for (u32 i = 0; i < words; i++) g_w32(ctx, dst + 4 * i, g_u32(ctx, src + 4 * i));
}

/* sqrt(dx*dx + dz*dz), single precision as the original: dz*dz rounded, then one fused
 * multiply-add with dx.  Returns the sqrtf result (f1). */
static f64 shot_length(CPUState* ctx, f64 dx, f64 dz) {
    const f64 sq = fmuls(dz, dz);
    setf(ctx, 1, fmadds(ctx, dx, dx, sq));
    guest_call(ctx, K_sqrtf);
    return ctx->fpr[1];
}

/* The shared tail of every successful shot: the previous shot id is kept at +0x24, +0x20 takes
 * the new one, +0x1C = -1; then, if the action pool flag is set, applies one of two window
 * presets to the four windows depending on whether the shot maps to a flag. */
static void shot_finish(CPUState* ctx, u32 self, u32 shot) {
    g_w32(ctx, self + CAMDIR_MODE, g_u32(ctx, self + CAMDIR_STATE));
    g_w32(ctx, self + CAMDIR_STATE, shot);
    g_w32(ctx, self + CAMDIR_SHOT, 0xFFFFFFFFu);
    if (guest_call(ctx, K_ActionPool_CheckFlag) == 0) return;
    if (guest_call(ctx, K_Table_MapFlag, self, shot) != 0) {
        for (u32 i = 0; i < 4; i++) guest_call(ctx, K_Window_ApplyPreset8045af18, i);
    } else {
        for (u32 i = 0; i < 4; i++) guest_call(ctx, K_Window_ApplyPreset_b, i);
    }
}

/* ShotStage fields (named in readability round 3). */
enum {
    SHOTSTAGE_CAM_TO_X = 0x24,   /* f32 x of camera look-at point */
    SHOTSTAGE_CAM_FROM_X = 0x30,   /* f32 x of camera start point */
    SHOTSTAGE_CAM_TO_Y = 0x28,   /* f32 y of camera look-at point */
    SHOTSTAGE_CAM_FROM_Y = 0x34,   /* f32 y of camera start point */
    SHOTSTAGE_CAM_TO_Z = 0x2C,   /* f32 z of camera look-at point */
    SHOTSTAGE_CAM_FROM_Z = 0x38,   /* f32 z of camera start point */
    SHOTSTAGE_MOVE_B_X = 0xC,   /* f32 x of second CamCard_SetMoveTarget vector */
    SHOTSTAGE_MOVE_B_Y = 0x10,   /* f32 y of second CamCard_SetMoveTarget vector */
    SHOTSTAGE_MOVE_B_Z = 0x14,   /* f32 z of second CamCard_SetMoveTarget vector */
    SHOTSTAGE_CAM_FLOAT_B = 0x18,   /* f32 second arg of Object_SetTwoFloats on the camera */
    SHOTSTAGE_CAM_FLOAT_A = 0x1C,   /* f32 first arg of Object_SetTwoFloats on the camera */
    SHOTSTAGE_CAM_TEMPLATE_F1 = 0x20,   /* f32 stored at camera template word 1 */
};

/* AutoElliParams fields (named in readability round 3). */
enum {
    AUTOELLI_PARAMS_AI_Y = 0xC,   /* f32 y of the AI object spawn vector (lifted) */
    AUTOELLI_PARAMS_AI_Z = 0x10,   /* f32 z of the AI object spawn vector */
    AUTOELLI_PARAMS_AI_FLOAT = 0x20,   /* f32 float argument of AiObj_CreateWithRandomVecAlt2 */
};

/* PSO3_Cutscene_BeginShot(this, shot) (original: 0x80253800, 877 ins): switches the battle
 * cut-in layer to camera shot / effect `shot` (0..14).  Returns 1 when the shot was started and
 * 0 when it was refused (shot -1, a size that is not valid for re-entering the current shot,
 * a previous panel still busy, a slot already occupied, or shot > 14).  Fields: +0x20 current
 * shot, +0x24 previous, +0x44 camera/card object, +0x48 character index, +0x50 stage index,
 * +0xA0/+0xA4/+0xA8/+0xAC/+0xB0/+0xB4/+0xB8/+0xBC panel/camera object slots, +0xC8 "effect started".
 *
 * Both jump tables verified against pso_ep3_jump_tables.txt:
 *   shot switch   (0x80253894, table 0x8047D44C, 15): 0 AE attach for the scene, 1 close the panel
 *       at +0xA4, 2/3 camera shots with two keyframe tables (slots +0xB4/+0xB0), 4 pre-attack card
 *       (+0xBC), 5 auto-elli link (+0xA0), 6..9 AI-object shots (+0xAC), 10/11 AE attach with a
 *       lookup, 12 auto-elli link variant (+0xAC), 13/14 auto-elli link at +0xA8.
 *   scene map     (0x802538BC, table 0x8047D400, 19): scene id -> attach index (only shot 0).
 * Host-side effects: allocates from the game heap, constructs objects that draw/animate later;
 * consumes rand() inside the AI-object constructors. */
void port_Cutscene_BeginShot(CPUState* ctx) {
    enum { FRAME = 0x1C0 };
    const u32 self = ctx->gpr[3];
    const u32 shot = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 tbl = K_ShotTbl;
    u32 result = 0;                                    /* r3 on return */

    if (shot == 0xFFFFFFFFu) goto out;
    if (g_u32(ctx, self + CAMDIR_STATE) == shot) {
        if (guest_call(ctx, K_Window_IsValidSize, self, shot) == 0) goto out;
    }
    g_w32(ctx, self + SHOT_EFFECT_STARTED, 0);
    if (shot > 0xE) goto out;

    switch (shot) {
    case 0: {                                           /* attach to the scene's matrix */
        const u32 scene = guest_call(ctx, K_Scene_GetCurrentId);
        static const u8 kSceneMap[19] = { 0, 1, 3, 4, 7, 2, 5, 6, 9, 8, 0, 0xB, 0xA, 0xF, 0xE, 0x10, 0, 0xD, 0xC };
        const u32 index = (scene > 0x12) ? 0 : kSceneMap[scene];
        const u32 p = guest_call(ctx, K_Table_GetPtrByIndex, index);
        if (p != 0) {
            setf(ctx, 1, lfs(ctx, POOL_ZERO));
            setf(ctx, 2, lfs(ctx, POOL_ONE));
            guest_call(ctx, K_AeObj_AttachToMatrix, g_u32(ctx, self + CAMDIR_TARGET_OBJ), g_u32(ctx, p + 4), 0, 0);
        }
        break;
    }
    case 1: {                                           /* close the +0xA4 panel */
        const u32 panel = g_u32(ctx, self + SHOT_SLOT_PANEL);
        if (panel == 0 || (g_u16(ctx, panel + 4) & 0x4u) == 0) goto out;
        const u32 r28 = (g_u32(ctx, self + CAMDIR_STATE) == 2) ? 1 : 0;
        if (guest_call(ctx, K_BattleHud_ClosePanel, self, g_u32(ctx, self + CAMDIR_STATE), r28) == 0) goto out;
        guest_call(ctx, K_Flags4_ClearBit1, g_u32(ctx, self + SHOT_SLOT_PANEL));
        if (r28 != 0) guest_call(ctx, K_TFieldOccupancy_RequestRefresh, g_u32(ctx, self + SHOT_SLOT_PANEL));
        break;
    }
    case 2: {                                           /* camera shot, slot +0xB4 (shot 2) / +0xB0 */
        enum { V_ANG = 0xB0, V_OUT = 0xBC, V_FROM = 0xC8, V_C = 0xD4, V_MOVE_A = 0xEC, V_MOVE_B = 0xE0,
               V_CAM = 0x128 };
        const u32 slot = self + ((shot == 2) ? SHOT_SLOT_CAM_A : SHOT_SLOT_CAM_B);
        if (g_u32(ctx, slot) != 0) goto out;
        if (guest_call(ctx, K_BattleHud_ClosePanel, self, g_u32(ctx, self + CAMDIR_STATE), 1) == 0) goto out;
        g_w32(ctx, self + CAMDIR_SAVED_FIELD_6C, g_u32(ctx, self + CAMDIR_NEW_SHOT));
        g_w32(ctx, self + CAMDIR_SAVED_EVENT_ID, g_u32(ctx, self + CAMDIR_EVENT_ID));
        const u32 r7 = tbl + DIRECTOR_SHOT2_STAGES + g_u32(ctx, self + SHOT_STAGE) * 0x48u;
        const f64 f8 = lfs(ctx, r7 + SHOTSTAGE_CAM_TO_X), f5 = lfs(ctx, r7 + SHOTSTAGE_CAM_FROM_X);
        const f64 f7 = lfs(ctx, r7 + SHOTSTAGE_CAM_TO_Y), f4 = lfs(ctx, r7 + SHOTSTAGE_CAM_FROM_Y);
        const f64 f6 = lfs(ctx, r7 + SHOTSTAGE_CAM_TO_Z), f3 = lfs(ctx, r7 + SHOTSTAGE_CAM_FROM_Z);
        const f64 f2 = fsubs(f8, f5), f1 = fsubs(f7, f4), f0 = fsubs(f6, f3);
        stfs(ctx, sp + 0xEC, lfs(ctx, r7 + 0));  stfs(ctx, sp + 0xF0, lfs(ctx, r7 + 4));
        stfs(ctx, sp + 0xF4, lfs(ctx, r7 + 8));
        stfs(ctx, sp + 0xE0, lfs(ctx, r7 + SHOTSTAGE_MOVE_B_X)); stfs(ctx, sp + 0xE4, lfs(ctx, r7 + SHOTSTAGE_MOVE_B_Y));
        stfs(ctx, sp + 0xE8, lfs(ctx, r7 + SHOTSTAGE_MOVE_B_Z));
        const f64 f31 = lfs(ctx, r7 + SHOTSTAGE_CAM_FLOAT_B), f30 = lfs(ctx, r7 + SHOTSTAGE_CAM_FLOAT_A), f29 = lfs(ctx, r7 + SHOTSTAGE_CAM_TEMPLATE_F1);
        stfs(ctx, sp + 0xD4, f8); stfs(ctx, sp + 0xD8, f7); stfs(ctx, sp + 0xDC, f6);
        stfs(ctx, sp + 0xC8, f5); stfs(ctx, sp + 0xCC, f4); stfs(ctx, sp + 0xD0, f3);
        stfs(ctx, sp + 0xB0, f2); stfs(ctx, sp + 0xB4, f1); stfs(ctx, sp + 0xB8, f0);
        guest_call(ctx, K_Vec3_Copy_ThunkT, self, sp + 0xB0, sp + 0xC8, sp + 0xBC);

        f64 f28;
        setf(ctx, 1, lfs(ctx, sp + 0xB0));
        if (guest_call(ctx, K_Float_InOpenRange) != 0 &&
            (setf(ctx, 1, lfs(ctx, sp + 0xB8)), guest_call(ctx, K_Float_InOpenRange) != 0)) {
            f28 = lfs(ctx, POOL_ZERO);
        } else {
            f28 = shot_angle(ctx, sp, lfs(ctx, sp + 0xB0), lfs(ctx, sp + 0xB8), 0x160, 0x158);
        }
        const f64 dz = fsubs(lfs(ctx, sp + 0xDC), lfs(ctx, sp + 0xC4));
        const f64 dx = fsubs(lfs(ctx, sp + 0xD4), lfs(ctx, sp + 0xBC));
        const f64 len = shot_length(ctx, dx, dz);
        copy_words(ctx, sp + 0x128, SHOT_CAM_TEMPLATE_A, 12);
        const u32 w5 = g_u32(ctx, sp + 0xBC), w4 = g_u32(ctx, sp + 0xC0), w0 = g_u32(ctx, sp + 0xC4);
        const f64 f0b = lfs(ctx, sp + 0xD8);
        stfs(ctx, sp + 0x128, len);
        stfs(ctx, sp + 0x12C, f29);
        g_w32(ctx, sp + 0x14, w5); g_w32(ctx, sp + 0x18, w4); g_w32(ctx, sp + 0x1C, w0);
        g_w32(ctx, sp + 0x130, w5); g_w32(ctx, sp + 0x134, w4); g_w32(ctx, sp + 0x138, w0);
        stfs(ctx, sp + 0x140, f28);
        stfs(ctx, sp + 0x148, f0b);
        g_w32(ctx, sp + 0x14C, w5); g_w32(ctx, sp + 0x150, w4); g_w32(ctx, sp + 0x154, w0);
        u32 obj = guest_call(ctx, K_Heap_Alloc, 0xC4);
        if (obj != 0)
            obj = guest_call(ctx, K_TBattleCamera_CreateWithVec3, obj, self, g_u32(ctx, self + CAMDIR_TARGET_OBJ), sp + V_CAM);
        g_w32(ctx, slot, obj);
        setf(ctx, 1, f30); setf(ctx, 2, f31);
        guest_call(ctx, K_Object_SetTwoFloats, g_u32(ctx, slot));
        guest_call(ctx, K_CamCard_SetMoveTarget, g_u32(ctx, self + CAMDIR_TARGET_OBJ), sp + V_MOVE_A, sp + V_MOVE_B, 0, 0xA);
        const f64 kf = lfs(ctx, POOL_SHOT_SPEED);
        setf(ctx, 1, kf); setf(ctx, 2, kf);
        guest_call(ctx, K_Vec3_Copy_ThunkA, g_u32(ctx, self + CAMDIR_TARGET_OBJ), sp + V_C, sp + V_FROM);
        (void)V_ANG; (void)V_OUT;
        break;
    }
    case 3: {                                           /* second camera shot, slot +0xB0 */
        if (g_u32(ctx, self + SHOT_SLOT_CAM_B) != 0) goto out;
        if (guest_call(ctx, K_BattleHud_ClosePanel, self, g_u32(ctx, self + CAMDIR_STATE), 1) == 0) goto out;
        g_w32(ctx, self + CAMDIR_SAVED_FIELD_6C, g_u32(ctx, self + CAMDIR_NEW_SHOT));
        g_w32(ctx, self + CAMDIR_SAVED_EVENT_ID, g_u32(ctx, self + CAMDIR_EVENT_ID));
        const u32 r3 = ((g_s32(ctx, self + 0x7C) == 0xE) ? tbl + DIRECTOR_SHOT3_STAGES_E : tbl + DIRECTOR_SHOT3_STAGES)
                       + g_u32(ctx, self + SHOT_STAGE) * 0x48u;
        f64 f10 = lfs(ctx, r3 + 0), f0a = lfs(ctx, r3 + 4), f9 = lfs(ctx, r3 + 8);
        f64 f5 = lfs(ctx, r3 + SHOTSTAGE_MOVE_B_X), f0b = lfs(ctx, r3 + SHOTSTAGE_MOVE_B_Y), f4 = lfs(ctx, r3 + SHOTSTAGE_MOVE_B_Z);
        f64 f3 = lfs(ctx, r3 + SHOTSTAGE_CAM_TO_X), f0c = lfs(ctx, r3 + SHOTSTAGE_CAM_TO_Y), f8 = lfs(ctx, r3 + SHOTSTAGE_CAM_TO_Z);
        f64 f7 = lfs(ctx, r3 + SHOTSTAGE_CAM_FROM_X), f0d = lfs(ctx, r3 + SHOTSTAGE_CAM_FROM_Y), f6 = lfs(ctx, r3 + SHOTSTAGE_CAM_FROM_Z);
        (void)f0a; (void)f0b; (void)f0c; (void)f0d;
        /* sp+0xA4/0xA8/0xAC = A, 0x98/0x9C/0xA0 = B, 0x8C/0x90/0x94 = C, 0x80/0x84/0x88 = D */
        stfs(ctx, sp + 0xA4, f10); stfs(ctx, sp + 0xA8, lfs(ctx, r3 + 4)); stfs(ctx, sp + 0xAC, f9);
        stfs(ctx, sp + 0x98, f5);  stfs(ctx, sp + 0x9C, lfs(ctx, r3 + SHOTSTAGE_MOVE_B_Y)); stfs(ctx, sp + 0xA0, f4);
        stfs(ctx, sp + 0x8C, f3);  stfs(ctx, sp + 0x90, lfs(ctx, r3 + SHOTSTAGE_CAM_TO_Y)); stfs(ctx, sp + 0x94, f8);
        stfs(ctx, sp + 0x80, f7);  stfs(ctx, sp + 0x84, lfs(ctx, r3 + SHOTSTAGE_CAM_FROM_Y)); stfs(ctx, sp + 0x88, f6);
        const f64 f29 = lfs(ctx, r3 + SHOTSTAGE_CAM_FLOAT_B), f30 = lfs(ctx, r3 + SHOTSTAGE_CAM_FLOAT_A), f31 = lfs(ctx, r3 + SHOTSTAGE_CAM_TEMPLATE_F1);
        if (g_s32(ctx, self + 0x7C) == 0xE) {
            const u32 t = tbl + DIRECTOR_SEAT_OFFSETS + g_u32(ctx, self + CAMDIR_SEAT) * 0xC;
            const f64 zero = lfs(ctx, POOL_ZERO);
            const f64 f11 = fsubs(lfs(ctx, t + 0), zero);
            const f64 f12 = fsubs(lfs(ctx, t + 8), zero);
            stfs(ctx, sp + 0xA4, fadds(f10, f11));
            stfs(ctx, sp + 0xAC, fadds(f9, f12));
            stfs(ctx, sp + 0x98, fadds(f5, f11));
            stfs(ctx, sp + 0xA0, fadds(f4, f12));
            stfs(ctx, sp + 0x8C, fadds(f3, f11));
            stfs(ctx, sp + 0x94, fadds(f8, f12));
            stfs(ctx, sp + 0x80, fadds(f7, f11));
            stfs(ctx, sp + 0x88, fadds(f6, f12));
        }
        stfs(ctx, sp + 0x68, fsubs(lfs(ctx, sp + 0x8C), lfs(ctx, sp + 0x80)));
        stfs(ctx, sp + 0x6C, fsubs(lfs(ctx, sp + 0x90), lfs(ctx, sp + 0x84)));
        stfs(ctx, sp + 0x70, fsubs(lfs(ctx, sp + 0x94), lfs(ctx, sp + 0x88)));
        guest_call(ctx, K_Vec3_Copy_ThunkT, self, sp + 0x68, sp + 0x80, sp + 0x74);

        f64 f28;
        setf(ctx, 1, lfs(ctx, sp + 0x68));
        if (guest_call(ctx, K_Float_InOpenRange) != 0 &&
            (setf(ctx, 1, lfs(ctx, sp + 0x70)), guest_call(ctx, K_Float_InOpenRange) != 0)) {
            f28 = lfs(ctx, POOL_ZERO);
        } else {
            f28 = shot_angle(ctx, sp, lfs(ctx, sp + 0x68), lfs(ctx, sp + 0x70), 0x158, 0x160);
        }
        const f64 dz = fsubs(lfs(ctx, sp + 0x94), lfs(ctx, sp + 0x7C));
        const f64 dx = fsubs(lfs(ctx, sp + 0x8C), lfs(ctx, sp + 0x74));
        const f64 len = shot_length(ctx, dx, dz);
        copy_words(ctx, sp + 0xF8, SHOT_CAM_TEMPLATE_B, 12);
        const u32 w5 = g_u32(ctx, sp + 0x74), w4 = g_u32(ctx, sp + 0x78), w0 = g_u32(ctx, sp + 0x7C);
        const f64 f0e = lfs(ctx, sp + 0x90);
        stfs(ctx, sp + 0xF8, len);
        stfs(ctx, sp + 0xFC, f31);
        g_w32(ctx, sp + 0x08, w5); g_w32(ctx, sp + 0x0C, w4); g_w32(ctx, sp + 0x10, w0);
        g_w32(ctx, sp + 0x100, w5); g_w32(ctx, sp + 0x104, w4); g_w32(ctx, sp + 0x108, w0);
        stfs(ctx, sp + 0x110, f28);
        stfs(ctx, sp + 0x118, f0e);
        g_w32(ctx, sp + 0x11C, w5); g_w32(ctx, sp + 0x120, w4); g_w32(ctx, sp + 0x124, w0);
        u32 obj = guest_call(ctx, K_Heap_Alloc, 0xC4);
        if (obj != 0)
            obj = guest_call(ctx, K_TBattleCamera_CreateWithVec3, obj, self, g_u32(ctx, self + CAMDIR_TARGET_OBJ), sp + 0xF8);
        g_w32(ctx, self + SHOT_SLOT_CAM_B, obj);
        setf(ctx, 1, f30); setf(ctx, 2, f29);
        guest_call(ctx, K_Object_SetTwoFloats, g_u32(ctx, self + SHOT_SLOT_CAM_B));
        guest_call(ctx, K_CamCard_SetMoveTarget, g_u32(ctx, self + CAMDIR_TARGET_OBJ), sp + 0xA4, sp + 0x98, 0, 0xA);
        const f64 kf = lfs(ctx, POOL_SHOT_SPEED);
        setf(ctx, 1, kf); setf(ctx, 2, kf);
        guest_call(ctx, K_Vec3_Copy_ThunkA, g_u32(ctx, self + CAMDIR_TARGET_OBJ), sp + 0x8C, sp + 0x80);
        break;
    }
    case 4: {                                           /* pre-attack card at +0xBC */
        if (guest_call(ctx, K_BattleHud_ClosePanel, self, g_u32(ctx, self + CAMDIR_STATE), 0) == 0) goto out;
        if (g_u32(ctx, self + SHOT_SLOT_PREATTACK) != 0) goto out;
        u32 obj = guest_call(ctx, K_Heap_Alloc, 0x4C);
        if (obj != 0)
            obj = guest_call(ctx, K_TCamCard_PreAttack_Ctor, obj, self, g_u32(ctx, self + CAMDIR_TARGET_OBJ),
                             tbl + DIRECTOR_PREATTACK_PARAMS + g_u32(ctx, self + CAMDIR_SEAT) * 0x2C);
        g_w32(ctx, self + SHOT_SLOT_PREATTACK, obj);
        break;
    }
    case 5: {                                           /* auto-elli link at +0xA0 */
        if (guest_call(ctx, K_BattleHud_ClosePanel, self, g_u32(ctx, self + CAMDIR_STATE), 0) == 0) goto out;
        if (g_u32(ctx, self + SHOT_SLOT_AUTOELLI_A) != 0) goto out;
        const u32 index = g_u32(ctx, self + CAMDIR_SEAT);
        u32 obj = guest_call(ctx, K_Heap_Alloc, 0x94);
        if (obj != 0)
            obj = guest_call(ctx, K_TCamCardAutoElliLink_Ctor, obj, self, index, tbl + DIRECTOR_AUTOELLI_PARAMS + index * 0x58);
        g_w32(ctx, self + SHOT_SLOT_AUTOELLI_A, obj);
        break;
    }
    case 13: case 14: {                                 /* auto-elli link at +0xA8 (panel result ignored) */
        guest_call(ctx, K_BattleHud_ClosePanel, self, g_u32(ctx, self + CAMDIR_STATE), 1);
        if (g_u32(ctx, self + SHOT_SLOT_AUTOELLI_B) != 0) goto out;
        const u32 index = g_u32(ctx, self + CAMDIR_SEAT);
        u32 obj = guest_call(ctx, K_Heap_Alloc, 0x94);
        if (obj != 0)
            obj = guest_call(ctx, K_TCamCardAutoElliLink_Ctor, obj, self, index, tbl + DIRECTOR_AUTOELLI_PARAMS + index * 0x58);
        g_w32(ctx, self + SHOT_SLOT_AUTOELLI_B, obj);
        break;
    }
    case 6: {                                           /* AI object, variant 4 */
        enum { V = 0x5C };
        const u32 r28 = (g_u32(ctx, self + CAMDIR_STATE) == 6) ? 1 : 0;
        if (guest_call(ctx, K_BattleHud_ClosePanel, self, g_u32(ctx, self + CAMDIR_STATE), r28) == 0) goto out;
        const u32 i = g_u32(ctx, self + CAMDIR_SEAT);
        const u32 src = tbl + DIRECTOR_POSITIONS + i * 0xC;
        const f64 lift = lfs(ctx, POOL_LIFT_Y);
        const f64 f1 = lfs(ctx, tbl + DIRECTOR_SCALARS + i * 4);
        g_w32(ctx, sp + V + 4, g_u32(ctx, src + 4));
        g_w32(ctx, sp + V, g_u32(ctx, src));
        const f64 y = fadds(lfs(ctx, sp + V + 4), lift);
        g_w32(ctx, sp + V + 8, g_u32(ctx, src + 8));
        stfs(ctx, sp + V + 4, y);
        setf(ctx, 1, f1);
        const u32 obj = guest_call(ctx, K_AiObj_CreateWithRandomVecAlt4, self, g_u32(ctx, self + CAMDIR_TARGET_OBJ), sp + V);
        g_w32(ctx, self + SHOT_SLOT_AI, obj);
        const u32 cur = g_u32(ctx, self + SHOT_SLOT_AI);
        if (cur != 0) {
            guest_call(ctx, K_Object_SetB4Bit3, cur);
            if (r28 != 0) guest_call(ctx, K_TFieldOccupancy_RequestRefresh, g_u32(ctx, self + SHOT_SLOT_AI));
        }
        g_w32(ctx, self + SHOT_EFFECT_STARTED, 1);
        break;
    }
    case 7: {                                           /* AI object, variant 3 */
        enum { V = 0x50 };
        const u32 r5 = (g_u32(ctx, self + CAMDIR_MODE) == 7) ? 1 : 0;
        if (guest_call(ctx, K_BattleHud_ClosePanel, self, g_u32(ctx, self + CAMDIR_STATE), r5) == 0) goto out;
        const u32 i = g_u32(ctx, self + CAMDIR_SEAT);
        const u32 src = tbl + DIRECTOR_POSITIONS + i * 0xC;
        const f64 lift = lfs(ctx, POOL_LIFT_Y);
        const u32 code = (u32)(s32)g_s16(ctx, tbl + DIRECTOR_KINDS + i * 2);
        g_w32(ctx, sp + V + 4, g_u32(ctx, src + 4));
        g_w32(ctx, sp + V, g_u32(ctx, src));
        const f64 y = fadds(lfs(ctx, sp + V + 4), lift);
        const f64 f1 = lfs(ctx, tbl + DIRECTOR_SCALARS + i * 4);
        g_w32(ctx, sp + V + 8, g_u32(ctx, src + 8));
        stfs(ctx, sp + V + 4, y);
        setf(ctx, 1, f1);
        const u32 obj = guest_call(ctx, K_AiObj_CreateWithRandomVecAlt3, self, g_u32(ctx, self + CAMDIR_TARGET_OBJ), code, sp + V);
        g_w32(ctx, self + SHOT_SLOT_AI, obj);
        const u32 cur = g_u32(ctx, self + SHOT_SLOT_AI);
        if (cur != 0) guest_call(ctx, K_Object_SetB4Bit3, cur);
        g_w32(ctx, self + SHOT_EFFECT_STARTED, 1);
        break;
    }
    case 8: {                                           /* AI object, plain variant */
        enum { V = 0x44 };
        const u32 r28 = (g_u32(ctx, self + CAMDIR_STATE) == 8) ? 1 : 0;
        if (guest_call(ctx, K_BattleHud_ClosePanel, self, g_u32(ctx, self + CAMDIR_STATE), r28) == 0) goto out;
        const u32 i = g_u32(ctx, self + CAMDIR_SEAT);
        const u32 src = tbl + DIRECTOR_POSITIONS + i * 0xC;
        const f64 lift = lfs(ctx, POOL_LIFT_Y);
        const f64 f1 = lfs(ctx, tbl + DIRECTOR_SCALARS + i * 4);
        g_w32(ctx, sp + V + 4, g_u32(ctx, src + 4));
        g_w32(ctx, sp + V, g_u32(ctx, src));
        const f64 y = fadds(lfs(ctx, sp + V + 4), lift);
        const u32 code = (u32)(s32)g_s16(ctx, tbl + DIRECTOR_KINDS + i * 2);
        g_w32(ctx, sp + V + 8, g_u32(ctx, src + 8));
        stfs(ctx, sp + V + 4, y);
        setf(ctx, 1, f1);
        const u32 obj = guest_call(ctx, K_AiObj_CreateWithRandomVec, self, g_u32(ctx, self + CAMDIR_TARGET_OBJ), sp + V, code);
        g_w32(ctx, self + SHOT_SLOT_AI, obj);
        if (g_u32(ctx, self + SHOT_SLOT_AI) != 0 && r28 != 0)
            guest_call(ctx, K_TFieldOccupancy_RequestRefresh, g_u32(ctx, self + SHOT_SLOT_AI));
        g_w32(ctx, self + SHOT_EFFECT_STARTED, 1);
        break;
    }
    case 9: {                                           /* AI object, alt variant */
        enum { V = 0x38 };
        if (guest_call(ctx, K_BattleHud_ClosePanel, self, g_u32(ctx, self + CAMDIR_STATE), 1) == 0) goto out;
        const u32 i = g_u32(ctx, self + CAMDIR_SEAT);
        const u32 src = tbl + DIRECTOR_POSITIONS + i * 0xC;
        const f64 lift = lfs(ctx, POOL_LIFT_Y);
        const f64 f1 = lfs(ctx, tbl + DIRECTOR_SCALARS + i * 4);
        g_w32(ctx, sp + V + 4, g_u32(ctx, src + 4));
        g_w32(ctx, sp + V, g_u32(ctx, src));
        const f64 y = fadds(lfs(ctx, sp + V + 4), lift);
        const u32 code = (u32)(s32)g_s16(ctx, tbl + DIRECTOR_KINDS + i * 2);
        g_w32(ctx, sp + V + 8, g_u32(ctx, src + 8));
        stfs(ctx, sp + V + 4, y);
        setf(ctx, 1, f1);
        const u32 obj = guest_call(ctx, K_AiObj_CreateWithRandomVecAlt, self, g_u32(ctx, self + CAMDIR_TARGET_OBJ), sp + V, code);
        g_w32(ctx, self + SHOT_SLOT_AI, obj);
        const u32 cur = g_u32(ctx, self + SHOT_SLOT_AI);
        if (cur != 0) {
            guest_call(ctx, K_Object_SetB4Bit3, cur);
            guest_call(ctx, K_TFieldOccupancy_RequestRefresh, g_u32(ctx, self + SHOT_SLOT_AI));
        }
        g_w32(ctx, self + SHOT_EFFECT_STARTED, 1);
        break;
    }
    case 10: case 11: {                                 /* AE attach looked up from a character-code table */
        if (guest_call(ctx, K_BattleHud_ClosePanel, self, g_u32(ctx, self + CAMDIR_STATE), 1) == 0) goto out;
        u32 r28 = 0;
        u32 entry;
        const s32 key = g_s16(ctx, tbl + DIRECTOR_SEAT_CODES + g_u32(ctx, self + CAMDIR_SEAT) * 2);
        if (shot == 0xB) {
            entry = 0x11;
            for (u32 k = 0; k < 0x24; k++) {
                if (key == g_s16(ctx, G_CUTSCENE_SHOT_KEY_LIST + 2 * k)) { r28 = 1; break; }
            }
        } else {
            entry = 0x12;
            for (u32 k = 0; k < 0x1A; k++) {
                if (key == g_s16(ctx, G_CUTSCENE_SHOT_TABLE + 8 * k)) { entry = g_u32(ctx, G_CUTSCENE_SHOT_TABLE + 8 * k + 4); break; }
            }
        }
        const u32 p = guest_call(ctx, K_Table_GetPtrByIndex, entry);
        const u32 i = g_u32(ctx, self + CAMDIR_SEAT);
        setf(ctx, 1, fadds(lfs(ctx, POOL_ZERO), lfs(ctx, tbl + DIRECTOR_SEAT_HEIGHTS + i * 4)));
        setf(ctx, 2, lfs(ctx, POOL_ONE));
        guest_call(ctx, K_AeObj_AttachToMatrix, g_u32(ctx, self + CAMDIR_TARGET_OBJ), g_u32(ctx, p + 4),
                   tbl + DIRECTOR_SEAT_ANCHORS + i * 0xC, 0);
        if (r28 != 0) {
            const u32 src = SHOT_VEC3_MINUS1_1_MINUS1;
            const u32 a = g_u32(ctx, src), b = g_u32(ctx, src + 4), c = g_u32(ctx, src + 8);
            g_w32(ctx, sp + 0x2C, a); g_w32(ctx, sp + 0x30, b); g_w32(ctx, sp + 0x34, c);
            guest_call(ctx, K_Vec3_Copy_ThunkL, g_u32(ctx, self + CAMDIR_TARGET_OBJ), sp + 0x2C);
        }
        break;
    }
    case 12: {                                          /* AI object, alt2 variant */
        enum { V = 0x20 };
        if (guest_call(ctx, K_BattleHud_ClosePanel, self, g_u32(ctx, self + CAMDIR_STATE), 0) == 0) goto out;
        const u32 src = tbl + DIRECTOR_AUTOELLI_PARAMS + g_u32(ctx, self + CAMDIR_SEAT) * 0x58;
        const f64 lift = lfs(ctx, POOL_LIFT_Y);
        g_w32(ctx, sp + V + 4, g_u32(ctx, src + AUTOELLI_PARAMS_AI_Y));
        g_w32(ctx, sp + V, g_u32(ctx, src + 8));
        const f64 y = fadds(lfs(ctx, sp + V + 4), lift);
        g_w32(ctx, sp + V + 8, g_u32(ctx, src + AUTOELLI_PARAMS_AI_Z));
        const f64 f1 = lfs(ctx, src + AUTOELLI_PARAMS_AI_FLOAT);
        stfs(ctx, sp + V + 4, y);
        setf(ctx, 1, f1);
        const u32 obj = guest_call(ctx, K_AiObj_CreateWithRandomVecAlt2, self, g_u32(ctx, self + CAMDIR_TARGET_OBJ), sp + V);
        g_w32(ctx, self + SHOT_SLOT_AI, obj);
        break;
    }
    }

    shot_finish(ctx, self, shot);
    result = 1;
out:
    ctx->gpr[3] = result;
    port_frame_leave(ctx, FRAME);
}
