/* online4.c - online batch 4: the chat window / chat symbol window classes, the chat log block
 * accessors and the chat balloon (speech bubble) layout code.
 *
 * Background: a chat balloon (TChatBalloon) follows its speaker on screen: every tick it works out where
 * the speaker is (GetSpeakerScreenPos), whether the speaker has left the screen (IsSpeakerOffscreen), and
 * moves towards a free spot that does not overlap other balloons (FindFreeSpotAround, UpdatePositionAvoid,
 * SmoothMove). The chat log keeps small 0x1C-byte blocks per chat line slot (GetBlock) with float fields
 * used for the backdrop layout. All floats are single precision; the helpers below mirror what the
 * recompiled code does for fadds/fsubs/fmuls/fdivs (round to single) and fmadds/fnmsubs/fmsubs (ppc_fma).
 *
 * Every function here is a port of recompiled PowerPC code; see port.h for the rules of a port. All
 * callees go through guest_call (ported or not). */

#include "port.h"

#include "layout.h"

void port_TWindowChat_Dtor(CPUState* ctx);
void port_TWindowChat_Ctor(CPUState* ctx);
void port_TWindowPart_ClearLineTaskAndSetRect(CPUState* ctx);
void port_TWindowPart_ClearLineTaskAndSetRect_Thunk(CPUState* ctx);
void port_TWindowChatSymbol_Render(CPUState* ctx);
void port_TWindowChatSymbol_Update(CPUState* ctx);
void port_TWindowChatSymbol_Dtor(CPUState* ctx);
void port_TWindowChatSymbol_Ctor(CPUState* ctx);
void port_TWindowChatSymbol_BuildMenu(CPUState* ctx);
void port_TChatBalloon_OverlapsOtherBalloon(CPUState* ctx);
void port_TAdDrawLineTask_ClearFlag10_Thunk3(CPUState* ctx);
void port_TChatBalloon_ClaimShortcutAnchor(CPUState* ctx);
void port_ChatLog_Post(CPUState* ctx);
void port_ChatLog_Post_Thunk(CPUState* ctx);
void port_ChatLog_GetBlock_ThunkE(CPUState* ctx);
void port_ChatLog_GetBlock_ThunkD(CPUState* ctx);
void port_ChatLog_GetBlock_ThunkC(CPUState* ctx);
void port_ChatLog_GetBlock_ThunkB(CPUState* ctx);
void port_ChatLog_GetBlockViaThunkA(CPUState* ctx);
void port_ChatLog_GetBlockViaThunkB(CPUState* ctx);
void port_ChatLog_GetBlock(CPUState* ctx);
void port_Chat_ResolveSenderId(CPUState* ctx);
void port_ChatLog_GetFirstField_Thunk(CPUState* ctx);
void port_TWindowCtrlScreen_DrawChatLogBackdrop(CPUState* ctx);
void port_TChatBalloon_GetContentSize(CPUState* ctx);
void port_TChatBalloon_StepScaleTo(CPUState* ctx);
void port_TChatBalloon_UpdatePositionSimple(CPUState* ctx);
void port_TChatBalloon_FindFreeSpotAround(CPUState* ctx);
void port_TChatBalloon_FollowSpeaker(CPUState* ctx);
void port_TChatBalloon_UpdatePositionAvoid(CPUState* ctx);
void port_TChatBalloon_GetSpeakerScreenPos(CPUState* ctx);
void port_TChatBalloon_IsSpeakerOffscreen(CPUState* ctx);
void port_TChatBalloon_SmoothMove(CPUState* ctx);
void port_TChatBalloon_TickTimer(CPUState* ctx);

/* ---- callees ---- */
static const u32 K_ChatBase_Ctor            = PSO3_TObject_Ctor_80134A60;
static const u32 K_ChatBase_Dtor            = PSO3_TObject_Dtor;
static const u32 K_Free_Thunk               = PSO3_Heap_Free;
static const u32 K_Alloc                    = PSO3_Heap_Alloc_80134514;
static const u32 K_Window_Close             = PSO3_Window_Close;
static const u32 K_UIObject_MarkForDelete   = PSO3_UIObject_MarkForDelete_80017B74;
static const u32 K_8014ED4C                 = PSO3_TWindow_BuildDrawParams_Thunk;
static const u32 K_8014ED84                 = PSO3_TWindowBase_SetPriorityAndReinsert;
static const u32 K_8014EE60                 = PSO3_TWindow_CheckIdleAndFlag4;
static const u32 K_8014EF70                 = PSO3_Object_Get30Bit9;
static const u32 K_8014E94C                 = PSO3_Vec2_Copy_Thunk8;
static const u32 K_80151B8C                 = PSO3_TWindowChat_IsLobbyChat;
static const u32 K_80151550                 = PSO3_TWindowBase_GetEntry;
static const u32 K_80151138                 = PSO3_TWindowEntryBase_Ctor;
static const u32 K_801510A4                 = PSO3_TWindow_Thunk150ebc;
static const u32 K_801510CC                 = PSO3_TWindowEntryBase_Dtor;
static const u32 K_80150CB0                 = PSO3_Window_AnimateRectStep;
static const u32 K_8015022C                 = PSO3_WinBar_DrawFrame;
static const u32 K_80152408                 = PSO3_TWindowChat_CreateInputWidget;
static const u32 K_80152DC4                 = PSO3_Math_Store2ConstFloats;
static const u32 K_80152DD8                 = PSO3_TWindowPart_SetRectAndFlag;
static const u32 K_8015335C                 = PSO3_Object_Set74Bit2000;
static const u32 K_8015336C                 = PSO3_Object_Set74Bit100;
static const u32 K_ChatSymbol_Ctor          = PSO3_TWindowChatSymbol_Ctor;
static const u32 K_80155054                 = PSO3_Window_CloseIfAlive_Thunk2;
static const u32 K_80155510                 = PSO3_Window_ApplyPreset_ThunkD;
static const u32 K_80155A0C                 = PSO3_ShortCut_GetWidgetPos;
static const u32 K_80155AB8                 = PSO3_TChatBalloon_ReleaseShortcutAnchor;
static const u32 K_80155C50                 = PSO3_Object_GetSignedHalf20;
static const u32 K_80155C58                 = PSO3_Object_Get78Bit0B;
static const u32 K_8015ED7C                 = PSO3_WinParts_UpdateAll;
static const u32 K_8015EDF4                 = PSO3_WinParts_DrawAll;
static const u32 K_8015B4B4                 = PSO3_TWindowFukidasi_RebuildText;
static const u32 K_80170BF4                 = PSO3_MsgLog_PushPendingLine;
static const u32 K_80163DB8                 = PSO3_TWindowChat_InitInputLine;
static const u32 K_80165A6C                 = PSO3_TWindowKeyBoardBase_Ctor;
static const u32 K_801673D8                 = PSO3_TWindowKeyBoardHard_Ctor;
static const u32 K_8016C7E0                 = PSO3_TWindowMenu_Create4;
static const u32 K_8016C62C                 = PSO3_TWindow_AddItem;
static const u32 K_8016C4BC                 = PSO3_TWindow_AddItemDisabled;
static const u32 K_8016BF1C                 = PSO3_TWindow_SetScrollBottom;
static const u32 K_8016BD60                 = PSO3_TWindow_LayoutEntriesScroll;
static const u32 K_800B9AC8                 = PSO3_TWindowBase_SetFlag10;
static const u32 K_800B0D30                 = PSO3_FieldObj_FindById_800B0D30;
static const u32 K_800C64F0                 = PSO3_SplitScreen_IsActive_800C64F0;
static const u32 K_800C8ABC                 = PSO3_GetCurrentGameData_Thunk;
static const u32 K_800D7910                 = PSO3_TObjPlayer_GetBySlot_800D7910;
static const u32 K_8012D6FC                 = PSO3_Lobby_IsCounterFree;
static const u32 K_80025C6C                 = PSO3_GameData_GetEntry58;
static const u32 K_80025BCC                 = PSO3_Text_GetGroup2_Thunk;
static const u32 K_80025C50                 = PSO3_Object_GetStateBits;
static const u32 K_8002565C                 = PSO3_Object_GetAt1cB;
static const u32 K_80018538                 = PSO3_UIObject_SetFlag0x10_80018538;
static const u32 K_80018220                 = PSO3_TAdDrawLineTask_ClearFlag10_80018220;
static const u32 K_ChatLog_GetBlock         = PSO3_ChatLog_GetBlock;
static const u32 K_ChatLog_GetFirstField    = PSO3_ChatLog_GetFirstField;
static const u32 K_8000E9C8                 = PSO3_Scene_GetCurrent_8000E9C8;
static const u32 K_801576F4                 = PSO3_UiLayout_GetFlag1;
static const u32 K_8015761C                 = PSO3_Table_GetPointer4;
static const u32 K_Scene_IsInBattleStage    = PSO3_Scene_IsInBattleStage_8022CDD4;
static const u32 K_801EC080                 = PSO3_Battle_GetPlayerObj_801EC080;
static const u32 K_800FC024                 = PSO3_Gfx_DrawColoredStrip2D_800FC024;
static const u32 K_Fabs                     = PSO3_fabsf_80013FE8;
static const u32 K_Sqrt                     = PSO3_sqrtf_80015100;
static const u32 K_Atan2                    = PSO3_atan2f_8001594C;
static const u32 K_Sin                      = PSO3_Nj_Sin_80384780;
static const u32 K_Cos                      = PSO3_Nj_Cos_8038479C;
static const u32 K_rand                     = SDK_rand;
static const u32 K_803906A8                 = PSO3_Nj_Vec3_Distance_803906A8;
static const u32 K_80387044                 = PSO3_Nj_Vec3_Dot_80387044;
static const u32 K_80387438                 = PSO3_Nj_CalcVector_80387438;
static const u32 K_80387898                 = PSO3_Nj_RotateY_80387898;
static const u32 K_80387D2C                 = PSO3_Nj_RotateX_80387D2C;
static const u32 K_80387E78                 = PSO3_Nj_PushMatrixFrom_80387E78;
static const u32 K_80387920                 = PSO3_Nj_RotateZ_80387920;
static const u32 K_803873A0                 = PSO3_Nj_ProjectToScreen_803873A0;
static const u32 K_803881B4                 = PSO3_Nj_PushMatrix_803881B4;
static const u32 K_80388200                 = PSO3_Nj_PopMatrix_80388200;
static const u32 K_Balloon_ThunkE           = PSO3_ChatLog_GetBlock_ThunkE;
static const u32 K_Balloon_ThunkD           = PSO3_ChatLog_GetBlock_ThunkD;
static const u32 K_Balloon_ThunkC           = PSO3_ChatLog_GetBlock_ThunkC;
static const u32 K_Balloon_ThunkB           = PSO3_ChatLog_GetBlock_ThunkB;
static const u32 K_Balloon_GetSpeakerPos    = PSO3_TChatBalloon_GetSpeakerScreenPos;
static const u32 K_Balloon_IsOffscreen      = PSO3_TChatBalloon_IsSpeakerOffscreen;
static const u32 K_Balloon_Follow           = PSO3_TChatBalloon_FollowSpeaker;
static const u32 K_Balloon_FindFreeSpot     = PSO3_TChatBalloon_FindFreeSpotAround;
static const u32 K_Balloon_Overlaps         = PSO3_TChatBalloon_OverlapsOtherBalloon;
static const u32 K_Balloon_Claim            = PSO3_TChatBalloon_ClaimShortcutAnchor;
static const u32 K_8015A03C                 = PSO3_TChatBalloon_PlaceAroundSpeaker;
static const u32 K_80159F14                 = PSO3_TChatBalloon_FindFreePosition;
static const u32 K_80159F04                 = PSO3_TChatBalloon_SetAnchored;
static const u32 K_80159EF4                 = PSO3_TChatBalloon_SetFlag30_200;
static const u32 K_80159EE4                 = PSO3_TChatBalloon_ClearAnchored;
static const u32 K_80159ED4                 = PSO3_TChatBalloon_ClearFlag30_200;
static const u32 K_80159DB4                 = PSO3_Object_Set74IfFlag;
static const u32 K_8015B114                 = PSO3_TChatBalloon_IsTimerRunning;
static const u32 K_8015B120                 = PSO3_TChatBalloon_EllipseEdgePoint;
static const u32 K_8015B2DC                 = PSO3_TChatBalloon_ClampToScreen;
static const u32 K_8015AE7C                 = PSO3_Object_Clear78Bits;
static const u32 K_8015AE70                 = PSO3_TChatBalloon_IsAnchored;
static const u32 K_8015AE60                 = PSO3_Object_Set78Bit5;
static const u32 K_8015422C                 = PSO3_Object_Clear30Bits;
static const u32 K_80110FBC                 = PSO3_TAdDrawLineTask_ClearFlag10_Thunk;

/* ---- float helpers (the recompiled code keeps singles as doubles in the fpr, rounding after each op) ---- */
static inline double S(double v) { return (double)(float)v; }
static inline double LFS(CPUState* ctx, u32 a) { return (double)g_f32(ctx, a); }
static inline double KC(CPUState* ctx, s32 off) { return LFS(ctx, GUEST_R2 + (u32)off); }   /* lfs rX, off(r2) */
static inline double LFD(CPUState* ctx, u32 a) {
    union { u64 u; double d; } x;
    x.u = ((u64)g_u32(ctx, a) << 32) | g_u32(ctx, a + 4);
    return x.d;
}
static inline void STFS(CPUState* ctx, u32 a, double v) { union { float f; u32 u; } x; x.f = (float)v; g_w32(ctx, a, x.u); }
static inline void SETF(CPUState* ctx, int n, double v) { ctx->fpr[n] = v; ctx->ps1[n] = v; }
static inline double FMADDS(CPUState* ctx, double a, double c, double b) {
    double r = 0.0; ppc_fma(ctx, a, c, b, true, false, false, &r); return r;
}
static inline double FNMSUBS(CPUState* ctx, double a, double c, double b) {
    double r = 0.0; ppc_fma(ctx, a, c, b, true, true, true, &r); return r;
}
static inline double FMSUBS(CPUState* ctx, double a, double c, double b) {
    double r = 0.0; ppc_fma(ctx, a, c, b, true, true, false, &r); return r;
}
/* `fctiwz f0, f0` + `stfd f0, at` : the 64-bit result lands in the guest stack temp; the low word is read back */
static inline void FCTIWZ_ST(CPUState* ctx, double v, u32 at) {
    u64 r;
    if (!ppc_fctiw(ctx, v, true, &r)) { union { double d; u64 u; } x; x.d = v; r = x.u; }
    g_w32(ctx, at, (u32)(r >> 32));
    g_w32(ctx, at + 4, (u32)r);
}
#define RET3(v) (ctx->gpr[3] = (v))
#define HI3F 0x803F0000u

/* ---- single-precision constants in the constant pool (r2 = small-data base 2), as r2 offsets ---- */
#define F32_7_5            (-0x617C)   /* f32 7.5: divisor for the symbol window scale */
#define F32_136_0          (-0x6184)   /* f32 136.0: symbol window x origin */
#define F32_90_0           (-0x6180)   /* f32 90.0: symbol window y origin */
#define F32_HALF_STEP      (-0x619C)   /* f32 0.5: shift factor of the symbol window */
#define F32_220_0          (-0x6178)   /* f32 220.0: symbol menu x position */
#define F32_120_0          (-0x6174)   /* f32 120.0: symbol menu y position */
#define F32_20200_0        (-0x6170)   /* f32 20200.0: symbol menu priority */
#define F32_HALF_ANCHOR    (-0x6130)   /* f32 0.5: centre of a balloon (half its size) for the anchor choice */
#define F32_1E6            (-0x6134)   /* f32 1000000.0: "no anchor found yet" squared distance */
#define F32_BACKDROP_X1    (-0x60F4)   /* f32 640.0: backdrop right edge */
#define F32_BACKDROP_Y1    (-0x60F0)   /* f32 480.0: backdrop bottom edge */
#define F32_BACKDROP_Z     (-0x60E0)   /* f32 -10.0: backdrop depth passed in f1 */
#define F32_BACKDROP_X0    (-0x60F8)   /* f32 0.0: backdrop left/top edge */
#define F32_BALLOON_PAD_X  (-0x6060)   /* f32 8.0: balloon content padding x */
#define F32_BALLOON_PAD_Y  (-0x605C)   /* f32 20.0: balloon content padding y */
#define F32_BALLOON_MARGIN (-0x6064)   /* f32 0.1: padding added to the content size / snap threshold */
#define F32_SCALE_RATE     (-0x6058)   /* f32 0.47: fraction of the scale error covered per tick */
#define F32_SCALE_EPS      (-0x6054)   /* f32 0.011: below this step the scale snaps to its target */
#define F32_HALF           (-0x604C)   /* f32 0.5: half of a balloon size (centre offset) */
#define F32_ONE            (-0x6070)   /* f32 1.0 */
#define F32_1000_0         (-0x6050)   /* f32 1000.0: numerator of the search step length */
#define F32_MIN_DIST       (-0x6030)   /* f32 3.0: closer than this the balloon is treated as on top of the speaker */
#define F32_14_0           (-0x6040)   /* f32 14.0: added to the balloon width before dividing */
#define F32_10_0           (-0x603C)   /* f32 10.0: added to the balloon height / distance tolerance */
#define F32_RAND_SCALE     (-0x6044)   /* f32 2^-15: scales rand() into 0..1 */
#define F32_32768_0        (-0x6038)   /* f32 32768.0: angle spread (half turn in angle units) */
#define F32_16384_0        (-0x6034)   /* f32 16384.0: angle offset (quarter turn) */
#define F32_65536_0        (-0x602C)   /* f32 65536.0: a full turn in angle units */
#define F32_SMOOTH_RATE    (-0x6010)   /* f32 0.21: fraction of the way the smoothed centre moves per tick */
#define F32_ZERO           (-0x6028)   /* f32 0.0: screen margin for a balloon off the screen limits */
#define F32_MARGIN_ANCHORED (-0x601C)  /* f32 -50.0: screen margin when the balloon is anchored */
#define F32_62500_0        (-0x6018)   /* f32 62500.0: squared view distance (250) base */
#define F32_40_0           (-0x6014)   /* f32 40.0: multiplier on the margin for the view distance */
#define F32_SCREEN_CX      (-0x6024)   /* f32 320.0: screen centre x */
#define F32_SCREEN_CY      (-0x6020)   /* f32 240.0: screen centre y */

/* ---- chat log block (0x1C bytes per slot, base 0x804AC9B0) ---- */
enum {
    CHATBLK_TEXTURE = 0x04,     /* texture/handle of the backdrop; 0 = no backdrop */
    CHATBLK_MIN_X   = 0x0C,     /* f32 lower x limit of the speaker's screen area */
    CHATBLK_MIN_Y   = 0x10,     /* f32 lower y limit */
    CHATBLK_MAX_X   = 0x14,     /* f32 upper x limit */
    CHATBLK_MAX_Y   = 0x18,     /* f32 upper y limit */
    CHATBLK_SIZE    = 0x1C
};

/* ---- TChatBalloon fields ---- */
enum {
    BALLOON_SLOT          = 0x20,   /* s16 chat log slot / player slot */
    BALLOON_FLAGS         = 0x30,   /* word of flag bits (TickTimer) */
    BALLOON_TARGET_X      = 0x34,   /* f32 wanted top-left corner */
    BALLOON_TARGET_Y      = 0x38,
    BALLOON_SIZE_W        = 0x3C,   /* f32 balloon size */
    BALLOON_SIZE_H        = 0x40,
    BALLOON_POS_X         = 0x44,   /* f32 current top-left corner */
    BALLOON_POS_Y         = 0x48,
    BALLOON_EASED_W       = 0x4C,   /* f32 size eased towards SIZE_W/H */
    BALLOON_EASED_H       = 0x50,
    BALLOON_EASE_STEPS    = 0x54,   /* word: remaining easing steps */
    BALLOON_TIMER         = 0x60,   /* word: display timer */
    BALLOON_MODE          = 0x75,   /* byte: 0 = text window, 1 = symbol window */
    BALLOON_ANCHOR_SLOT   = 0x76,   /* byte: shortcut anchor slot, 0xFF = none */
    BALLOON_FLAGS78       = 0x78,   /* halfword flags; 0x40 = centre jumps to target */
    BALLOON_SPEAKER_ID    = 0x7C,   /* halfword: speaker object id, 0xFFFF = none */
    BALLOON_HEAD_OFFSET_Y = 0x84,   /* f32 height added above the speaker's position */
    BALLOON_SCALE         = 0x88,   /* f32 current scale */
    BALLOON_SMOOTH_X      = 0x90,   /* f32 smoothed centre */
    BALLOON_SMOOTH_Y      = 0x94,
    BALLOON_SPEAKER_X     = 0x98,   /* f32 speaker position on screen */
    BALLOON_SPEAKER_Y     = 0x9C
};

/* ---- more TChatBalloon / window base fields (names as in net/window_chat_chat_balloon.c) ---- */
enum { BALLOON_PARTS = 0x24 };      /* window parts block, embedded in the window object */
/* ---- field object (speaker) position, camera object eye / angles (names as in render/gx.c, render/camera.c) ---- */
enum { FIELDOBJ_POS_X = 0x38, FIELDOBJ_POS_Y = 0x3C, FIELDOBJ_POS_Z = 0x40 };
enum { GCAM_EYE = 0x178, GCAM_EYE_Y = 0x17C, GCAM_EYE_Z = 0x180,
       CAMCTRL_PITCH = 0x190, CAMCTRL_YAW = 0x194, CAMCTRL_ROLL = 0x198 };

/* ---- fields shared by the window objects (TWindowChat, TWindowChatSymbol, symbol menu) ---- */
enum {
    WIN_CLASS_ID    = 0x00,     /* word: class id copied from the small-data area */
    WIN_VTABLE      = 0x18,     /* -> the vtable */
    WIN_BYTE_1C     = 0x1C,     /* byte, cleared by the chat window constructor */
    WIN_STATE_FLAGS = 0x1E      /* halfword; chat window: 2 = already unlinked from the chat system */
};

/* ---- TWindowChat fields ---- */
enum {
    CHATWIN_CHILD_20      = 0x20,   /* child object, cleared on destruction (MarkForDelete) */
    CHATWIN_INPUT_LINE    = 0x24,   /* -> 0xBC-byte keyboard base object (the chat input line) */
    CHATWIN_CHILD_28      = 0x28,   /* child window, closed on destruction */
    CHATWIN_KEYBOARD_HARD = 0x2C,   /* -> 0x78-byte TWindowKeyBoardHard (hardware keyboard window) */
    CHATWIN_CHILD_30      = 0x30,   /* child object (MarkForDelete) */
    CHATWIN_CHILD_34      = 0x34,   /* child object (MarkForDelete) */
    CHATWIN_CHILD_38      = 0x38,   /* child window, closed on destruction */
    CHATWIN_PARAM         = 0x3C    /* word: constructor argument r5 */
};

/* ---- TWindowChatSymbol fields (the symbol window) ---- */
enum {
    SYMWIN_ENTRY = 0x64,            /* -> game data entry of the shown symbol; a change redoes the rect */
    SYMWIN_FLAG  = 0x68             /* word: nonzero forces the "rect" path */
};

/* ---- symbol menu object (TWindowChatSymbol_BuildMenu) ---- */
enum {
    SYMMENU_MENU          = 0x1C,   /* -> the 12-entry menu window */
    SYMMENU_SYMBOL_WINDOW = 0x20    /* -> the 0x6C-byte symbol window */
};
enum {
    SYMMENU_ITEM_COUNT   = 0xC,     /* one entry per symbol */
    SYMMENU_ITEM_ENABLED = 0x66,    /* item type when the entry data says it is usable */
    SYMMENU_ITEM_DISABLED = 0x46    /* item type of an unusable entry (AddItemDisabled) */
};

/* ---- chat sender ids (ResolveSenderId) ---- */
enum {
    SENDER_REMOTE_BASE = 0x80,      /* ids >= 0x80 are remote ones: id - 0x80 */
    SENDER_LOCAL_COUNT = 4,         /* ids 4..0x7F map to 0 */
    SCENE_NO_SENDER    = 0xF        /* scene answer: no sender */
};
enum { SENDER_VT_RESOLVE = 0x44 };  /* player object vtable slot that returns the sender id */

/* ---- ChatLog_Post flags ---- */
enum { CHATPOST_PUSH_LINE = 0x40 }; /* also push the line to the pending message log */

/* ---- DrawChatLogBackdrop stack slots (a 4-vertex quad description) ---- */
enum {
    STK_QUAD_INDICES = 0x08,        /* 4 words: the texture handle once per vertex */
    STK_QUAD_DESC    = 0x18,        /* quad description: +0 -> vertex data, +4 -> indices, +8 / +0xC counts */
    STK_QUAD_DESC_INDICES = 0x1C,   /* desc.indices */
    STK_QUAD_DESC_NUM_A = 0x20,     /* desc count, 0 */
    STK_QUAD_DESC_NUM_B = 0x24,     /* desc count, 4 vertices */
    STK_QUAD_VERTS   = 0x28,        /* vertex data: 4 corners of (x, y) singles */
    STK_QUAD_V0_Y    = 0x2C
};

#define VTABLE_CHATWIN        (G_SYSFREE_ARG_BLOCK - 0x57C0u)
#define VTABLE_CHATSYMBOL     (G_SYSFREE_ARG_BLOCK - 0x52DCu)
#define SDA_CHAT_LOG_OBJ      (-0x4FC8)    /* r13-0x4FC8: the chat log object */

/* ---- FindFreeSpotAround stack slots ---- */
enum {
    FFS_STK_OFFSET_X = 0x8,         /* f32 offset from the speaker (x) */
    FFS_STK_OFFSET_Y = 0xC          /* f32 offset from the speaker (y) */
};

/* =====================================================================================
 * 0x801526AC  PSO3_TWindowChat_Dtor  (80 instructions)
 * Destructor of the chat window. r3 = this, r4 = delete flag. If this != 0: sets the vtable word, and if
 * the chat system object exists and the window has not been unlinked (flag 2 of the halfword at +0x1E),
 * lets the window unlink itself (80151B8C) and releases it from the chat system. Then closes/frees the
 * child objects at +0x38,+0x30,+0x34,+0x20,+0x28,+0x2C,+0x24 (each cleared), runs the base destructor, and
 * frees the memory when the flag is positive. Returns this.
 * ===================================================================================== */
void port_TWindowChat_Dtor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const s32 flag = (s16)ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + WIN_VTABLE, VTABLE_CHATWIN);
        const u32 sys = guest_call(ctx, PSO3_PlayerBattleCtx_GetIfNotInBattle, g_u32(ctx, G_GAME_HUD_SEAT));
        if (sys != 0 && (g_u16(ctx, self + WIN_STATE_FLAGS) & 2) == 0) {
            if (guest_call(ctx, K_80151B8C, self) != 0) {
                guest_call(ctx, PSO3_TObjPlayer_GetBySlot_Thunk2, sys);
                guest_call(ctx, K_80155510, g_u32(ctx, G_GAME_HUD_SEAT));
            }
        }
        static const struct { u32 off; int close; } F[] = {
            {CHATWIN_CHILD_38, 1}, {CHATWIN_CHILD_30, 0}, {CHATWIN_CHILD_34, 0}, {CHATWIN_CHILD_20, 0},
            {CHATWIN_CHILD_28, 1}, {CHATWIN_KEYBOARD_HARD, 1}, {CHATWIN_INPUT_LINE, 1},
        };
        for (int i = 0; i < 7; i++) {
            const u32 v = g_u32(ctx, self + F[i].off);
            if (v != 0) {
                guest_call(ctx, F[i].close ? K_Window_Close : K_UIObject_MarkForDelete, v);
                g_w32(ctx, self + F[i].off, 0);
            }
        }
        guest_call(ctx, K_ChatBase_Dtor, self, 0);
        if (flag > 0) guest_call(ctx, K_Free_Thunk, self);
    }
    RET3(self);
}

/* =====================================================================================
 * 0x801527EC  PSO3_TWindowChat_Ctor  (52 instructions)
 * Constructor of the chat window. r3 = this, r5 = value kept at +0x3C. Runs the base constructor, sets the
 * vtable (0x80460000-0x57C0), +0 = word at r13-0x77B0, byte +0x1C = 0, halfword +0x1E = 2; allocates and
 * builds the 0xBC-byte object (+0x24) and sets it up (0xC8, 2), then the 0x78-byte object (+0x2C); clears
 * +0x28,+0x20,+0x34,+0x38,+0x30; then calls 80152408(this). Returns this.
 * ===================================================================================== */
void port_TWindowChat_Ctor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 arg5 = ctx->gpr[5];
    /* base constructor, then vtable, class id and the window state */
    guest_call(ctx, K_ChatBase_Ctor, self);
    g_w32(ctx, self + WIN_VTABLE, VTABLE_CHATWIN);
    g_w32(ctx, self + WIN_CLASS_ID, g_u32(ctx, G_TWINDOWCHAT_CLASS_NAME_PTR));
    g_w8(ctx, self + WIN_BYTE_1C, 0);
    g_w16(ctx, self + WIN_STATE_FLAGS, 2);
    /* allocate and build the chat input line (0xBC bytes) and set it up */
    u32 a = guest_call(ctx, K_Alloc, 0xBC);
    u32 r0 = a;
    if (a != 0) r0 = guest_call(ctx, K_80165A6C, a, g_u32(ctx, G_GAME_HUD_SEAT));
    g_w32(ctx, self + CHATWIN_INPUT_LINE, r0);
    guest_call(ctx, K_80163DB8, g_u32(ctx, self + CHATWIN_INPUT_LINE), 0xC8, 2);
    /* allocate and build the hardware keyboard window (0x78 bytes) on top of the input line */
    a = guest_call(ctx, K_Alloc, 0x78);
    r0 = a;
    if (a != 0) r0 = guest_call(ctx, K_801673D8, a, g_u32(ctx, self + CHATWIN_INPUT_LINE), g_u32(ctx, G_GAME_HUD_SEAT));
    g_w32(ctx, self + CHATWIN_KEYBOARD_HARD, r0);
    /* clear the child slots, keep the argument, then create the input widget */
    g_w32(ctx, self + CHATWIN_CHILD_28, 0);
    g_w32(ctx, self + CHATWIN_CHILD_20, 0);
    g_w32(ctx, self + CHATWIN_CHILD_34, 0);
    g_w32(ctx, self + CHATWIN_CHILD_38, 0);
    g_w32(ctx, self + CHATWIN_CHILD_30, 0);
    g_w32(ctx, self + CHATWIN_PARAM, arg5);
    guest_call(ctx, K_80152408, self);
    RET3(self);
}

/* =====================================================================================
 * 0x80152E94  PSO3_TWindowPart_ClearLineTaskAndSetRect  (29 instructions)
 * r3 = this. If +0x68 is 0 and (+0x64 is 0 or 80025C50(+0x64) returns 0): calls 80018538(this). Otherwise
 * calls 80018220(this), takes the result of 8002565C(+0x64) and passes it to 80152DD8(this+0x24, result).
 * ===================================================================================== */
void port_TWindowPart_ClearLineTaskAndSetRect(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    /* "plain" = nothing special to show: no flag and no entry (or the entry has no state bits) */
    int plain = 0;
    if (g_s32(ctx, self + SYMWIN_FLAG) == 0) {
        const u32 p = g_u32(ctx, self + SYMWIN_ENTRY);
        if (p == 0) plain = 1;
        else if (guest_call(ctx, K_80025C50, p) == 0) plain = 1;
    }
    u32 r;
    /* plain: just flag the object; else clear the flag and fit the rect to the entry */
    if (plain) {
        r = guest_call(ctx, K_80018538, self);
    } else {
        guest_call(ctx, K_80018220, self);
        const u32 q = guest_call(ctx, K_8002565C, g_u32(ctx, self + SYMWIN_ENTRY));
        r = guest_call(ctx, K_80152DD8, self + BALLOON_PARTS, q);
    }
    RET3(r);
}

/* =====================================================================================
 * 0x80152F08  PSO3_TWindowPart_ClearLineTaskAndSetRect_Thunk  (12 instructions)
 * r3 = this, r4 = new value of +0x64. If it differs from the current one: stores it and calls 80152E94(this).
 * ===================================================================================== */
void port_TWindowPart_ClearLineTaskAndSetRect_Thunk(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 entry = ctx->gpr[4];
    /* only a changed entry is stored and re-fitted */
    if (g_u32(ctx, self + SYMWIN_ENTRY) != entry) {
        g_w32(ctx, self + SYMWIN_ENTRY, entry);
        const u32 r = guest_call(ctx, PSO3_TWindowPart_ClearLineTaskAndSetRect, self);
        RET3(r);
    }
}

/* WindowDrawParams fields (named in readability round 3). */
enum {
    WINDRAW_FLAGS = 0x30,   /* u32 flag word of the draw-params record; sign bit = timer-driven scale */
    WINDRAW_SCALE_X = 0x28,   /* f32 x scale of the draw-params record */
    WINDRAW_SCALE_Y = 0x2C,   /* f32 y scale of the draw-params record */
    WINDRAW_OFFSET_X = 0x10,   /* f32 x draw offset of the draw-params record */
    WINDRAW_OFFSET_Y = 0x14,   /* f32 y draw offset of the draw-params record */
};

/* =====================================================================================
 * 0x80152F78  PSO3_TWindowChatSymbol_Render  (49 instructions)
 * r3 = this. Gets the draw record (8014ED4C(this)); when its signed word +0x30 is negative, converts the
 * integer at this+0x60 to a float (via the int-to-double trick on the stack at sp+8), divides it by the
 * constant at r2-0x617C and stores it at record+0x28 and +0x2C. Then calls 8015022C(this, rec), shifts the
 * record's +0x10/+0x14 by constant*(this+0x4C/0x50 - constants) and calls 8015ED7C(this, this+0x24, rec).
 * ===================================================================================== */
void port_TWindowChatSymbol_Render(CPUState* ctx)
{
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 self = ctx->gpr[3];
    const u32 rec = guest_call(ctx, K_8014ED4C, self);
    if (g_s32(ctx, rec + WINDRAW_FLAGS) < 0) {
        const u32 r4 = g_u32(ctx, self + BALLOON_TIMER);
        g_w32(ctx, sp + 8, 0x43300000u);
        g_w32(ctx, sp + 0xC, r4 ^ 0x80000000u);
        const double f2 = LFD(ctx, HI3F + 0x2BD0u);
        double f1 = S(LFD(ctx, sp + 8) - f2);
        double f0 = KC(ctx, F32_7_5);
        f0 = S(f1 / f0);
        STFS(ctx, rec + WINDRAW_SCALE_X, f0);
        f0 = LFS(ctx, rec + WINDRAW_SCALE_X);
        STFS(ctx, rec + WINDRAW_SCALE_Y, f0);
    }
    guest_call(ctx, K_8015022C, self, rec);
    double f1 = LFS(ctx, self + BALLOON_EASED_W);
    double f0 = KC(ctx, F32_136_0);
    const double f3 = KC(ctx, F32_HALF_STEP);
    double f2 = S(f1 - f0);
    f0 = LFS(ctx, rec + WINDRAW_OFFSET_X);
    f1 = KC(ctx, F32_90_0);
    f0 = FMADDS(ctx, f3, f2, f0);
    STFS(ctx, rec + WINDRAW_OFFSET_X, f0);
    f2 = LFS(ctx, self + BALLOON_EASED_H);
    f0 = LFS(ctx, rec + WINDRAW_OFFSET_Y);
    f1 = S(f2 - f1);
    f0 = FMADDS(ctx, f3, f1, f0);
    STFS(ctx, rec + WINDRAW_OFFSET_Y, f0);
    SETF(ctx, 0, f0); SETF(ctx, 1, f1); SETF(ctx, 2, f2); SETF(ctx, 3, f3);
    const u32 r = guest_call(ctx, K_8015ED7C, self, self + BALLOON_PARTS, rec);
    port_frame_leave(ctx, 0x20);
    RET3(r);
}

/* =====================================================================================
 * 0x8015303C  PSO3_TWindowChatSymbol_Update  (16 instructions)
 * r3 = this. Calls 801510A4(this), 80150CB0(this), then 8015EDF4(this, this+0x24).
 * ===================================================================================== */
void port_TWindowChatSymbol_Update(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_801510A4, self);
    guest_call(ctx, K_80150CB0, self);
    const u32 r = guest_call(ctx, K_8015EDF4, self, self + BALLOON_PARTS);
    RET3(r);
}

/* =====================================================================================
 * 0x8015307C  PSO3_TWindowChatSymbol_Dtor  (22 instructions)
 * r3 = this, r4 = delete flag. If this != 0: vtable word = 0x80460000-0x52DC, calls 801510CC(this, 0), and
 * frees the memory when the (signed 16-bit) flag is positive. Returns this.
 * ===================================================================================== */
void port_TWindowChatSymbol_Dtor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const s32 flag = (s16)ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + WIN_VTABLE, VTABLE_CHATSYMBOL);
        /* base window destructor, then free when called with a positive delete flag */
        guest_call(ctx, K_801510CC, self, 0);
        if (flag > 0) guest_call(ctx, K_Free_Thunk, self);
    }
    RET3(self);
}

/* =====================================================================================
 * 0x801530D4  PSO3_TWindowChatSymbol_Ctor  (29 instructions)
 * r3 = this, r4 = a, r5 = b. Calls 80151138(this, 0x80460000-0x52F0, 4, a), sets the vtable word
 * (0x80460000-0x52DC), +0 = word at r13-0x77A8, calls 8014E94C(this, b), clears +0x64 and +0x68.
 * Returns this.
 * ===================================================================================== */
void port_TWindowChatSymbol_Ctor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 a = ctx->gpr[4];
    const u32 b = ctx->gpr[5];
    /* base window constructor, then the symbol window vtable and class id */
    guest_call(ctx, K_80151138, self, G_SYSFREE_ARG_BLOCK - 0x52F0u, 4, a);
    g_w32(ctx, self + WIN_VTABLE, VTABLE_CHATSYMBOL);
    g_w32(ctx, self + WIN_CLASS_ID, g_u32(ctx, G_TWINDOWCHATSYMBOL_CLASS_NAME_PTR));
    guest_call(ctx, K_8014E94C, self, b);
    /* no symbol entry yet */
    g_w32(ctx, self + SYMWIN_ENTRY, 0);
    g_w32(ctx, self + SYMWIN_FLAG, 0);
    RET3(self);
}

/* =====================================================================================
 * 0x80153240  PSO3_TWindowChatSymbol_BuildMenu  (71 instructions)
 * r3 = this. Base constructor, vtable word (0x80460000-0x52C0), builds the symbol-menu object at +0x1C
 * (8016C7E0(0x803F2BD8, 0xC)), fills its 12 entries (type 0x66 or 0x46 depending on 80025C50 of the entry
 * data), sets its position/priority, then allocates the 0x6C-byte symbol window (+0x20) with
 * ChatSymbol_Ctor(0x803F2BE0, 0x803F2BE8). Returns this.
 * ===================================================================================== */
void port_TWindowChatSymbol_BuildMenu(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    /* base constructor and vtable */
    guest_call(ctx, K_ChatBase_Ctor, self);
    g_w32(ctx, self + WIN_VTABLE, G_SYSFREE_ARG_BLOCK - 0x52C0u);
    u32 r3 = guest_call(ctx, K_8016C7E0, HI3F + 0x2BD8u, SYMMENU_ITEM_COUNT);
    g_w32(ctx, self + SYMMENU_MENU, r3);
    guest_call(ctx, K_8015336C, g_u32(ctx, self + SYMMENU_MENU));
    /* one menu item per symbol: enabled (0x66) when its entry data has state bits, else disabled (0x46) */
    for (u32 i = 0; (s32)i < SYMMENU_ITEM_COUNT; i++) {
        const u32 e = guest_call(ctx, K_80025C6C, i);
        const u32 e2 = guest_call(ctx, K_80025BCC, e);
        if (guest_call(ctx, K_80025C50, e) != 0)
            guest_call(ctx, K_8016C62C, g_u32(ctx, self + SYMMENU_MENU), e2, SYMMENU_ITEM_ENABLED, i);
        else
            guest_call(ctx, K_8016C4BC, g_u32(ctx, self + SYMMENU_MENU), e2, SYMMENU_ITEM_DISABLED, i);
    }
    /* position (220, 120), scroll to the bottom, layout, priority 20200 */
    guest_call(ctx, K_800B9AC8, g_u32(ctx, self + SYMMENU_MENU));
    SETF(ctx, 1, KC(ctx, F32_220_0)); SETF(ctx, 2, KC(ctx, F32_120_0));
    guest_call(ctx, K_8016BF1C, g_u32(ctx, self + SYMMENU_MENU));
    guest_call(ctx, K_8016BD60, g_u32(ctx, self + SYMMENU_MENU));
    SETF(ctx, 1, KC(ctx, F32_20200_0));
    guest_call(ctx, K_8014ED84, g_u32(ctx, self + SYMMENU_MENU));
    guest_call(ctx, K_8015335C, g_u32(ctx, self + SYMMENU_MENU));
    /* the symbol window itself (0x6C bytes) */
    const u32 a = guest_call(ctx, K_Alloc, 0x6C);
    u32 r0 = a;
    if (a != 0) r0 = guest_call(ctx, K_ChatSymbol_Ctor, a, HI3F + 0x2BE0u, HI3F + 0x2BE8u);
    g_w32(ctx, self + SYMMENU_SYMBOL_WINDOW, r0);
    RET3(self);
}

/* =====================================================================================
 * 0x801540B0  PSO3_TChatBalloon_OverlapsOtherBalloon  (20 instructions)
 * r3 = balloon, r4 = x/y pair pointer, r5 = size pointer, r6 = chat log index. Takes the first field of the
 * log block (801577A0(r6)), reads its word +0x14 and returns 8014EE60(r3, r4, r5, that word).
 * ===================================================================================== */
void port_TChatBalloon_OverlapsOtherBalloon(CPUState* ctx)
{
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5], d = ctx->gpr[6];
    const u32 blk = guest_call(ctx, K_ChatLog_GetFirstField, d);
    const u32 w = g_u32(ctx, blk + CHATBLK_MAX_X);
    const u32 r = guest_call(ctx, K_8014EE60, a, b, c, w);
    RET3(r);
}

/* =====================================================================================
 * 0x80155770  PSO3_TAdDrawLineTask_ClearFlag10_Thunk3  (11 instructions)
 * r3 = object. Clears bit 0 of the halfword at +0x1C (keeps bits 1..15), then calls 80110FBC(r3).
 * ===================================================================================== */
void port_TAdDrawLineTask_ClearFlag10_Thunk3(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    g_w16(ctx, self + 0x1C, g_u16(ctx, self + 0x1C) & 0xFFFEu);
    const u32 r = guest_call(ctx, K_80110FBC, self);
    RET3(r);
}

/* chat log object (r13-0x4FC8) fields (named in readability round 3). */
enum {
    CHATLOG_ANCHOR_MASK = 0x1C,   /* u16 bitmask of claimed shortcut anchor slots (0x80<<slot) */
};

/* =====================================================================================
 * 0x80155AFC  PSO3_TChatBalloon_ClaimShortcutAnchor  (85 instructions)
 * r3 = balloon. Picks one of three shortcut anchor slots (bit 0x80<<i in the halfword at +0x1C of the
 * object at r13-0x4FC8) closest to the balloon's centre. Returns 0 when there is no such object, 3 when
 * 80155C58(balloon) is true (and sets 0x400), else the chosen slot (marking it used; 3 if none was free).
 * ===================================================================================== */
void port_TChatBalloon_ClaimShortcutAnchor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    if (g_u32(ctx, G_WINCTRL_INSTANCE) == 0) { RET3(0); return; }
    if (guest_call(ctx, K_80155C58, self) != 0) {
        const u32 o = g_u32(ctx, G_WINCTRL_INSTANCE);
        g_w16(ctx, o + CHATLOG_ANCHOR_MASK, g_u16(ctx, o + CHATLOG_ANCHOR_MASK) | 0x400);
        RET3(3);
        return;
    }
    const double f4 = KC(ctx, F32_HALF_ANCHOR);
    const double f3 = LFS(ctx, self + BALLOON_EASED_W);
    const double f2 = LFS(ctx, self + BALLOON_POS_X);
    const double f1 = LFS(ctx, self + BALLOON_EASED_H);
    double f0 = LFS(ctx, self + BALLOON_POS_Y);
    const double f31 = FMADDS(ctx, f4, f3, f2);
    double f29 = KC(ctx, F32_1E6);
    const double f30 = FMADDS(ctx, f4, f1, f0);
    u32 mask = 0x80;
    u32 best = 0xFFFFFFFFu;
    for (u32 i = 0; (s32)i < 3; i++) {
        const u32 o = g_u32(ctx, G_WINCTRL_INSTANCE);
        if ((g_u16(ctx, o + CHATLOG_ANCHOR_MASK) & mask) == 0) {
            const u32 t = guest_call(ctx, K_80155C50, self);
            const u32 p = guest_call(ctx, K_80155A0C, (u32)(s32)(s8)i, (u32)(s32)(s16)t);
            if (p != 0) {
                f0 = LFS(ctx, p + 4);
                const double g1 = S(f31 - LFS(ctx, p + 0));
                f0 = S(f30 - f0);
                f0 = S(f0 * f0);
                f0 = FMADDS(ctx, g1, g1, f0);
                if (!(f29 < f0) && !(f29 == f0)) {      /* i.e. not (f29 <= f0); also taken when unordered */
                    best = (u32)(s32)(s8)i;
                    f29 = f0;
                }
            }
        }
        mask = (mask << 1) & 0xFFFFFFFEu;
    }
    if ((s8)best == -1) best = 3;
    const u32 o = g_u32(ctx, G_WINCTRL_INSTANCE);
    const u32 sh = (u32)(s32)(s8)best;
    const u32 bit = (sh & 0x20u) ? 0u : (0x80u << (sh & 0x1Fu));
    g_w16(ctx, o + CHATLOG_ANCHOR_MASK, g_u16(ctx, o + CHATLOG_ANCHOR_MASK) | bit);
    RET3(best);
}

/* =====================================================================================
 * 0x80155F40  PSO3_ChatLog_Post  (34 instructions)
 * r3 = a, r4 = b, r5 = flags. Returns 0 if there is no chat log object (r13-0x4FC8). If flags has 0x40
 * calls 80170BF4(). Then r31 = 80155054(logobj, a, flags, b, r13-0x5BB8 word); 0 -> return 0; otherwise
 * calls 8015B4B4(r31, b, flags) and returns r31.
 * ===================================================================================== */
void port_ChatLog_Post(CPUState* ctx)
{
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], flags = ctx->gpr[5];
    /* no chat log object: nothing to post to */
    if (g_u32(ctx, SMALL_DATA(SDA_CHAT_LOG_OBJ)) == 0) { RET3(0); return; }
    if (flags & CHATPOST_PUSH_LINE) guest_call(ctx, K_80170BF4);
    /* add the message to the log; on success rebuild its balloon text */
    const u32 r = guest_call(ctx, K_80155054, g_u32(ctx, SMALL_DATA(SDA_CHAT_LOG_OBJ)), a, flags, b, g_u32(ctx, G_GAME_HUD_SEAT));
    if (r == 0) { RET3(0); return; }
    guest_call(ctx, K_8015B4B4, r, b, flags);
    RET3(r);
}

/* =====================================================================================
 * 0x80155FC8  PSO3_ChatLog_Post_Thunk  (9 instructions)
 * Calls ChatLog_Post(r3, r4, 0xF) and returns its result.
 * ===================================================================================== */
void port_ChatLog_Post_Thunk(CPUState* ctx)
{
    const u32 r = guest_call(ctx, PSO3_ChatLog_Post, ctx->gpr[3], ctx->gpr[4], 0xF);
    RET3(r);
}

/* =====================================================================================
 * 0x801573D8 / 0x801573FC / 0x80157420 / 0x80157444  PSO3_ChatLog_GetBlock_ThunkE/D/C/B  (9 instr each)
 * r3 = chat log slot index. Gets the block (ChatLog_GetBlock) and returns the single at block +0x18 / +0x14 /
 * +0x10 / +0x0C in f1 (r3 = block).
 * ===================================================================================== */
static void getblock_float(CPUState* ctx, u32 off)
{
    const u32 blk = guest_call(ctx, K_ChatLog_GetBlock, ctx->gpr[3]);
    SETF(ctx, 1, LFS(ctx, blk + off));
    RET3(blk);
}
void port_ChatLog_GetBlock_ThunkE(CPUState* ctx) { getblock_float(ctx, CHATBLK_MAX_Y); }
void port_ChatLog_GetBlock_ThunkD(CPUState* ctx) { getblock_float(ctx, CHATBLK_MAX_X); }
void port_ChatLog_GetBlock_ThunkC(CPUState* ctx) { getblock_float(ctx, CHATBLK_MIN_Y); }
void port_ChatLog_GetBlock_ThunkB(CPUState* ctx) { getblock_float(ctx, CHATBLK_MIN_X); }

/* =====================================================================================
 * 0x80157468 / 0x80157498  PSO3_ChatLog_GetBlockViaThunkA / B  (12 instructions each)
 * r3 = chat log slot index, f1 = value. Gets the block and stores f1 as a single at block +0x18 / +0x0C.
 * Returns the block in r3.
 * ===================================================================================== */
static void setblock_float(CPUState* ctx, u32 off)
{
    const double f31 = ctx->fpr[1];
    const u32 blk = guest_call(ctx, K_ChatLog_GetBlock, ctx->gpr[3]);
    STFS(ctx, blk + off, f31);
    RET3(blk);
}
void port_ChatLog_GetBlockViaThunkA(CPUState* ctx) { setblock_float(ctx, CHATBLK_MAX_Y); }
void port_ChatLog_GetBlockViaThunkB(CPUState* ctx) { setblock_float(ctx, CHATBLK_MIN_X); }

/* =====================================================================================
 * 0x801574C8  PSO3_ChatLog_GetBlock  (20 instructions)
 * r3 = slot index. When 800C64F0(index) is nonzero returns 0x804AC9B0 + index*0x1C, else 0x804AC9B0.
 * ===================================================================================== */
void port_ChatLog_GetBlock(CPUState* ctx)
{
    const u32 idx = ctx->gpr[3];
    u32 r = 0x804B0000u - 0x3650u;
    if (guest_call(ctx, K_800C64F0, idx) != 0) r += idx * CHATBLK_SIZE;
    RET3(r);
}

/* =====================================================================================
 * 0x80157630  PSO3_Chat_ResolveSenderId  (44 instructions)
 * r3 = sender id (signed). >= 0x80 -> id-0x80. >= 4 -> 0. Else asks 8000E9C8(id); 0xF -> 0; then
 * 801576F4(that) nonzero -> 8015761C(id); otherwise, in a battle stage (8022CDD4), looks up the player
 * object 801EC080(id) and calls its virtual method at vtable+0x44 - 0 when there is none.
 * ===================================================================================== */
void port_Chat_ResolveSenderId(CPUState* ctx)
{
    const u32 id = ctx->gpr[3];
    if ((s32)id >= SENDER_REMOTE_BASE) { RET3(id - SENDER_REMOTE_BASE); return; }
    if ((s32)id >= SENDER_LOCAL_COUNT) { RET3(0); return; }
    /* the scene decides which kind of sender this is */
    const u32 r = guest_call(ctx, K_8000E9C8, id);
    if ((s32)r == SCENE_NO_SENDER) { RET3(0); return; }
    if (guest_call(ctx, K_801576F4, r) != 0) {
        RET3(guest_call(ctx, K_8015761C, id));
        return;
    }
    /* in a battle stage ask the player object itself through its vtable */
    if (guest_call(ctx, K_Scene_IsInBattleStage) != 0) {
        const u32 obj = guest_call(ctx, K_801EC080, id);
        if (obj == 0) { RET3(0); return; }
        const u32 fn = g_u32(ctx, g_u32(ctx, obj + 8) + SENDER_VT_RESOLVE);
        RET3(guest_call(ctx, fn, obj));
        return;
    }
    RET3(0);
}

/* =====================================================================================
 * 0x80157780  PSO3_ChatLog_GetFirstField_Thunk  (8 instructions)
 * Calls 801577A0 with the same r3 and returns its result.
 * ===================================================================================== */
void port_ChatLog_GetFirstField_Thunk(CPUState* ctx)
{
    const u32 r = guest_call(ctx, K_ChatLog_GetFirstField, ctx->gpr[3]);
    RET3(r);
}

/* =====================================================================================
 * 0x8015783C  PSO3_TWindowCtrlScreen_DrawChatLogBackdrop  (49 instructions)
 * r3 = slot index. Gets the block; if its word +4 (a texture/handle) is nonzero builds a quad description
 * on the stack (sp+0x18: vertex data pointer sp+0x28 / index list sp+8, counts 0 and 4; texture word
 * repeated four times; four constant (x,y) corners) and calls 800FC024(sp+0x18, 4, 0x16) with f1 =
 * constant r2-0x60E0.
 * ===================================================================================== */
static double bits2f(u32 b) { union { u32 u; float f; } x; x.u = b; return (double)x.f; }
void port_TWindowCtrlScreen_DrawChatLogBackdrop(CPUState* ctx)
{
    const u32 sp = port_frame_enter(ctx, 0x50);
    const u32 blk = guest_call(ctx, K_ChatLog_GetBlock, ctx->gpr[3]);
    const u32 r8 = g_u32(ctx, blk + 4);
    u32 r3 = blk;
    if (r8 != 0) {
        /* the four corner coordinates as raw single bits */
        const u32 f3 = g_u32(ctx, GUEST_R2 + (u32)(s32)F32_BACKDROP_X0);
        const u32 f2 = g_u32(ctx, GUEST_R2 + (u32)(s32)F32_BACKDROP_X1);
        const u32 f0 = g_u32(ctx, GUEST_R2 + (u32)(s32)F32_BACKDROP_Y1);
        const u32 f1 = g_u32(ctx, GUEST_R2 + (u32)(s32)F32_BACKDROP_Z);
        /* fill the quad description: vertex data, index list, counts and the four corners */
        g_w32(ctx, sp + STK_QUAD_DESC, sp + STK_QUAD_VERTS);
        g_w32(ctx, sp + STK_QUAD_DESC_INDICES, sp + STK_QUAD_INDICES);
        g_w32(ctx, sp + STK_QUAD_DESC_NUM_A, 0);
        g_w32(ctx, sp + STK_QUAD_DESC_NUM_B, 4);
        g_w32(ctx, sp + STK_QUAD_VERTS, f3);
        g_w32(ctx, sp + STK_QUAD_V0_Y, f3);
        g_w32(ctx, g_u32(ctx, sp + STK_QUAD_DESC_INDICES) + 0x0, r8);
        g_w32(ctx, g_u32(ctx, sp + STK_QUAD_DESC) + 0x8, f2);
        g_w32(ctx, g_u32(ctx, sp + STK_QUAD_DESC) + 0xC, f3);
        g_w32(ctx, g_u32(ctx, sp + STK_QUAD_DESC_INDICES) + 0x4, r8);
        g_w32(ctx, g_u32(ctx, sp + STK_QUAD_DESC) + 0x10, f2);
        g_w32(ctx, g_u32(ctx, sp + STK_QUAD_DESC) + 0x14, f0);
        g_w32(ctx, g_u32(ctx, sp + STK_QUAD_DESC_INDICES) + 0x8, r8);
        g_w32(ctx, g_u32(ctx, sp + STK_QUAD_DESC) + 0x18, f3);
        g_w32(ctx, g_u32(ctx, sp + STK_QUAD_DESC) + 0x1C, f0);
        g_w32(ctx, g_u32(ctx, sp + STK_QUAD_DESC_INDICES) + 0xC, r8);
        /* leave the constants in the float registers as the game does, then draw */
        SETF(ctx, 0, bits2f(f0)); SETF(ctx, 1, bits2f(f1)); SETF(ctx, 2, bits2f(f2)); SETF(ctx, 3, bits2f(f3));
        r3 = guest_call(ctx, K_800FC024, sp + STK_QUAD_DESC, 4, 0x16);
    }
    port_frame_leave(ctx, 0x50);
    RET3(r3);
}

/* TWindowPart fields (named in readability round 3). */
enum {
    WENTRY_WIDTH = 0x14,   /* f32 width of window entry 0 (text content width) */
    WENTRY_HEIGHT = 0x18,   /* f32 height of window entry 0 (text content height) */
};

/* =====================================================================================
 * 0x80159C8C  PSO3_TChatBalloon_GetContentSize  (34 instructions)
 * r3 = balloon, r4 = out (2 floats). By the mode byte at +0x75: 0 -> gets 80151550(balloon, 0) and writes
 * its +0x14/+0x18 floats plus constants (r2-0x6060 + r2-0x6064, r2-0x605C + r2-0x6064) to out[0], out[1];
 * 1 -> calls 80152DC4(balloon+0x24, out); other -> nothing.
 * ===================================================================================== */
void port_TChatBalloon_GetContentSize(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 out = ctx->gpr[4];
    const u32 mode = g_u8(ctx, self + BALLOON_MODE);
    if (mode == 1) {
        RET3(guest_call(ctx, K_80152DC4, self + BALLOON_PARTS, out));
    } else if (mode == 0) {
        const u32 p = guest_call(ctx, K_80151550, self, 0);
        double f1 = KC(ctx, F32_BALLOON_PAD_X);
        double f0 = LFS(ctx, p + WENTRY_WIDTH);
        const double f2 = KC(ctx, F32_BALLOON_MARGIN);
        f0 = S(f1 + f0);
        f1 = KC(ctx, F32_BALLOON_PAD_Y);
        f0 = S(f2 + f0);
        STFS(ctx, out + 0, f0);
        f0 = LFS(ctx, p + WENTRY_HEIGHT);
        f0 = S(f1 + f0);
        f0 = S(f2 + f0);
        STFS(ctx, out + 4, f0);
        RET3(p);
    }
}

/* =====================================================================================
 * 0x80159D28  PSO3_TChatBalloon_StepScaleTo  (35 instructions)
 * r3 = balloon, f1 = target scale. Step = constant(r2-0x6058) * (target - current(+0x88)). If |step| (80013FE8)
 * is below the constant at r2-0x6054 the scale snaps to the target and 1 is returned; otherwise the step is
 * added to +0x88 and 0 is returned.
 * ===================================================================================== */
void port_TChatBalloon_StepScaleTo(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const double f30 = ctx->fpr[1];
    double f0 = LFS(ctx, self + BALLOON_SCALE);
    double f1 = KC(ctx, F32_SCALE_RATE);
    f0 = S(f30 - f0);
    const double f31 = S(f1 * f0);
    SETF(ctx, 1, f31);
    guest_call(ctx, K_Fabs);
    f1 = ctx->fpr[1];
    f0 = KC(ctx, F32_SCALE_EPS);
    if (!(f1 >= f0)) {
        STFS(ctx, self + BALLOON_SCALE, f30);
        RET3(1);
    } else {
        f0 = LFS(ctx, self + BALLOON_SCALE);
        f0 = S(f0 + f31);
        STFS(ctx, self + BALLOON_SCALE, f0);
        RET3(0);
    }
}

/* =====================================================================================
 * 0x80159DCC  PSO3_TChatBalloon_UpdatePositionSimple  (66 instructions)
 * r3 = balloon. If the speaker is offscreen (8015AC4C): makes sure the anchor slot byte (+0x76) is chosen
 * (80159F04, 80159EF4, ClaimShortcutAnchor), looks up that anchor's position (80155A0C(slot, short +0x20))
 * and, if found, sets +0x34/+0x38 = anchor - constant * size (+0x3C/+0x40) and calls 8015B2DC.
 * Otherwise releases the anchor (80159EE4, 80159ED4, 80155AB8(+0x76)) and puts the balloon at the speaker's
 * screen position (8015AB40) minus the same offset.
 * ===================================================================================== */
void port_TChatBalloon_UpdatePositionSimple(CPUState* ctx)
{
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_Balloon_IsOffscreen, self) != 0) {
        if ((s8)g_u8(ctx, self + BALLOON_ANCHOR_SLOT) == -1) {
            guest_call(ctx, K_80159F04, self);
            guest_call(ctx, K_80159EF4, self);
            const u32 r = guest_call(ctx, K_Balloon_Claim, self);
            g_w8(ctx, self + BALLOON_ANCHOR_SLOT, r);
        }
        const u32 p = guest_call(ctx, K_80155A0C, g_u8(ctx, self + BALLOON_ANCHOR_SLOT), (u32)g_s16(ctx, self + BALLOON_SLOT));
        if (p != 0) {
            const double f3 = KC(ctx, F32_HALF);
            double f2 = LFS(ctx, self + BALLOON_SIZE_W);
            double f0 = LFS(ctx, p + 0);
            const double f1 = KC(ctx, F32_ONE);
            f0 = FNMSUBS(ctx, f3, f2, f0);
            STFS(ctx, self + BALLOON_TARGET_X, f0);
            f0 = LFS(ctx, p + 4);
            f2 = LFS(ctx, self + BALLOON_SIZE_H);
            f0 = FNMSUBS(ctx, f3, f2, f0);
            STFS(ctx, self + BALLOON_TARGET_Y, f0);
            SETF(ctx, 0, f0); SETF(ctx, 1, f1); SETF(ctx, 2, f2); SETF(ctx, 3, f3);
            guest_call(ctx, K_8015B2DC, self, self + BALLOON_TARGET_X);
        }
    } else {
        if ((s8)g_u8(ctx, self + BALLOON_ANCHOR_SLOT) != -1) {
            guest_call(ctx, K_80159EE4, self);
            guest_call(ctx, K_80159ED4, self);
            guest_call(ctx, K_80155AB8, self + BALLOON_ANCHOR_SLOT);
        }
        guest_call(ctx, K_Balloon_GetSpeakerPos, self, 0, sp + 8);
        const double f2 = KC(ctx, F32_HALF);
        double f1 = LFS(ctx, self + BALLOON_SIZE_W);
        double f0 = LFS(ctx, sp + 8);
        f0 = FNMSUBS(ctx, f2, f1, f0);
        STFS(ctx, self + BALLOON_TARGET_X, f0);
        f1 = LFS(ctx, self + BALLOON_SIZE_H);
        f0 = LFS(ctx, sp + 0xC);
        f0 = FNMSUBS(ctx, f2, f1, f0);
        STFS(ctx, self + BALLOON_TARGET_Y, f0);
    }
    port_frame_leave(ctx, 0x20);
}

/* =====================================================================================
 * 0x8015A378  PSO3_TChatBalloon_FindFreeSpotAround  (339 instructions)
 * r3 = balloon, r4 = wanted centre (2 floats), r5 = out position (2 floats). Works out the offset (dx, dy)
 * between the wanted centre and the balloon's current centre (+0x98), turns it into an angle (atan2), places
 * the balloon (8015B120(balloon, angle, sp+8)), steps along that direction by a distance derived from the
 * balloon's scale, and checks the spot with 8015B2DC (clamp) and OverlapsOtherBalloon. If it overlaps it
 * tries up to three more spots with random jitter (rand) and angle. Returns 1 when a free spot was written
 * to out, 0 when none was found.
 * ===================================================================================== */
/* atan2(f1, f2) -> the angle: fctiwz(constant(0x803F2DD0) * result) stored at tmp, low word returned */
static u32 fa_angle(CPUState* ctx, double f1, double f2, u32 tmp)
{
    SETF(ctx, 1, f1); SETF(ctx, 2, f2);
    guest_call(ctx, K_Atan2);
    const double f0 = LFD(ctx, HI3F + 0x2DD0u) * ctx->fpr[1];
    FCTIWZ_ST(ctx, f0, tmp);
    return g_u32(ctx, tmp + 4);
}
/* (sp+8, sp+0xC) += f28 * (cos angle, sin angle) */
static void fa_advance(CPUState* ctx, u32 sp, double f28, u32 ang)
{
    guest_call(ctx, K_Cos, ang);
    double f0 = LFS(ctx, sp + FFS_STK_OFFSET_X);
    f0 = FMADDS(ctx, f28, ctx->fpr[1], f0);
    STFS(ctx, sp + FFS_STK_OFFSET_X, f0);
    guest_call(ctx, K_Sin, ang);
    f0 = LFS(ctx, sp + FFS_STK_OFFSET_Y);
    const double f2 = FMADDS(ctx, f28, ctx->fpr[1], f0);
    STFS(ctx, sp + FFS_STK_OFFSET_Y, f2);
}
/* out = (+0x98/+0x9C) + (sp+8, sp+0xC) - c * size(+0x3C/+0x40) */
static void fa_place(CPUState* ctx, u32 self, u32 sp, u32 out)
{
    const double f4 = KC(ctx, F32_HALF);
    double f1 = LFS(ctx, self + BALLOON_SPEAKER_X);
    double f0 = LFS(ctx, sp + FFS_STK_OFFSET_X);
    f0 = S(f1 + f0);
    double f2 = LFS(ctx, self + BALLOON_SIZE_W);
    f0 = FNMSUBS(ctx, f4, f2, f0);
    STFS(ctx, out + 0, f0);
    f2 = LFS(ctx, self + BALLOON_SPEAKER_Y);
    f0 = LFS(ctx, sp + FFS_STK_OFFSET_Y);
    const double f3 = LFS(ctx, self + BALLOON_SIZE_H);
    f0 = S(f2 + f0);
    f0 = FNMSUBS(ctx, f4, f3, f0);
    STFS(ctx, out + 4, f0);
}
void port_TChatBalloon_FindFreeSpotAround(CPUState* ctx)
{
    const u32 sp = port_frame_enter(ctx, 0x90);
    const u32 self = ctx->gpr[3], wanted = ctx->gpr[4], out = ctx->gpr[5];
    guest_call(ctx, K_Balloon_GetSpeakerPos, self, sp + 0x10, 0);
    guest_call(ctx, K_803906A8, g_u32(ctx, G_GAME_CAMERA_OBJ) + GCAM_EYE, sp + 0x10);
    double f0 = KC(ctx, F32_1000_0);
    const double f5 = KC(ctx, F32_HALF);
    const double f28 = S(f0 / ctx->fpr[1]);
    double f2 = LFS(ctx, self + BALLOON_EASED_H);
    double f1 = LFS(ctx, wanted + 4);
    double f4 = LFS(ctx, self + BALLOON_EASED_W);
    double f3 = LFS(ctx, wanted + 0);
    f0 = LFS(ctx, self + BALLOON_SPEAKER_Y);
    f1 = FMADDS(ctx, f5, f2, f1);
    f2 = LFS(ctx, self + BALLOON_SPEAKER_X);
    f3 = FMADDS(ctx, f5, f4, f3);
    const double f29 = S(f1 - f0);
    const double f30 = S(f3 - f2);
    f0 = S(f29 * f29);
    f1 = FMADDS(ctx, f30, f30, f0);
    SETF(ctx, 1, f1);
    guest_call(ctx, K_Sqrt);
    const double f31 = ctx->fpr[1];
    f0 = KC(ctx, F32_MIN_DIST);
    u32 ang;                                /* r4 of the first 8015B120 call */
    u32 a29 = 0;                            /* r29: the angle of the second atan2 (kept for the later tries) */
    if (!(f31 >= f0)) {
        ang = 0x10000u - 0x2C00u;
    } else {
        a29 = fa_angle(ctx, f29, f30, sp + 0x20);
        guest_call(ctx, K_Cos, a29);
        f0 = FNMSUBS(ctx, f28, ctx->fpr[1], f30);
        STFS(ctx, sp + FFS_STK_OFFSET_X, f0);
        guest_call(ctx, K_Sin, a29);
        f4 = FNMSUBS(ctx, f28, ctx->fpr[1], f29);
        f2 = KC(ctx, F32_14_0);
        f3 = LFS(ctx, sp + FFS_STK_OFFSET_X);
        f1 = KC(ctx, F32_10_0);
        STFS(ctx, sp + FFS_STK_OFFSET_Y, f4);
        f0 = LFS(ctx, self + BALLOON_EASED_W);
        f0 = S(f2 + f0);
        f2 = S(f3 / f0);
        STFS(ctx, sp + FFS_STK_OFFSET_X, f2);
        f0 = LFS(ctx, self + BALLOON_EASED_H);
        f0 = S(f1 + f0);
        f1 = S(f4 / f0);
        STFS(ctx, sp + FFS_STK_OFFSET_Y, f1);
        ang = fa_angle(ctx, f1, f2, sp + 0x28);
    }
    /* place the balloon on the ellipse around the speaker, then step away along that direction */
    guest_call(ctx, K_8015B120, self, ang, sp + FFS_STK_OFFSET_X);
    a29 = fa_angle(ctx, LFS(ctx, sp + FFS_STK_OFFSET_Y), LFS(ctx, sp + FFS_STK_OFFSET_X), sp + 0x28);
    fa_advance(ctx, sp, f28, a29);
    f3 = LFS(ctx, sp + FFS_STK_OFFSET_X);
    f2 = LFS(ctx, sp + FFS_STK_OFFSET_Y);
    f1 = S(f3 * f3);
    f0 = S(f2 * f2);
    f1 = S(f1 + f0);
    SETF(ctx, 1, f1);
    guest_call(ctx, K_Sqrt);
    f1 = S(f31 - ctx->fpr[1]);
    SETF(ctx, 1, f1);
    guest_call(ctx, K_Fabs);
    f1 = ctx->fpr[1];
    f0 = KC(ctx, F32_10_0);
    if (!(f1 >= f0)) { port_frame_leave(ctx, 0x90); RET3(0); return; }

    fa_place(ctx, self, sp, out);
    SETF(ctx, 1, KC(ctx, F32_ONE));
    if (guest_call(ctx, K_8015B2DC, self, out) != 0) { port_frame_leave(ctx, 0x90); RET3(0); return; }
    if (guest_call(ctx, K_Balloon_Overlaps, self, out, self + BALLOON_SIZE_W, 4) == 0) {
        port_frame_leave(ctx, 0x90); RET3(1); return;
    }

    /* spot 1 overlaps another balloon: try 1: jitter the offset by a random fraction of (dx, dy) */
    {
        const u32 r = guest_call(ctx, K_rand);
        g_w32(ctx, sp + 0x2C, r ^ 0x80000000u);
        g_w32(ctx, sp + 0x28, 0x43300000u);
        f3 = LFD(ctx, HI3F + 0x2DD8u);
        f4 = LFS(ctx, sp + FFS_STK_OFFSET_X);
        f0 = LFD(ctx, sp + 0x28);
        f1 = LFS(ctx, sp + FFS_STK_OFFSET_Y);
        f2 = S(f30 - f4);
        const double f6 = S(f0 - f3);
        const double c5 = KC(ctx, F32_RAND_SCALE);
        f0 = S(f29 - f1);
        f3 = KC(ctx, F32_HALF);
        const double g5 = S(c5 * f6);
        f2 = FMADDS(ctx, g5, f2, f4);
        f0 = FMADDS(ctx, g5, f0, f1);
        STFS(ctx, sp + FFS_STK_OFFSET_X, f2);
        STFS(ctx, sp + FFS_STK_OFFSET_Y, f0);
        f0 = LFS(ctx, self + BALLOON_SPEAKER_X);
        f1 = LFS(ctx, self + BALLOON_SIZE_W);
        f0 = S(f0 + f2);
        f0 = FNMSUBS(ctx, f3, f1, f0);
        STFS(ctx, out + 0, f0);
        f1 = LFS(ctx, self + BALLOON_SPEAKER_Y);
        f0 = LFS(ctx, sp + FFS_STK_OFFSET_Y);
        f2 = LFS(ctx, self + BALLOON_SIZE_H);
        f0 = S(f1 + f0);
        f0 = FNMSUBS(ctx, f3, f2, f0);
        STFS(ctx, out + 4, f0);
    }
    if (guest_call(ctx, K_Balloon_Overlaps, self, out, self + BALLOON_SIZE_W, 4) == 0) {
        port_frame_leave(ctx, 0x90); RET3(1); return;
    }

    /* try 2: a random angle around the earlier angle */
    {
        const u32 r = guest_call(ctx, K_rand);
        g_w32(ctx, sp + 0x2C, r ^ 0x80000000u);
        const double f4b = LFD(ctx, HI3F + 0x2DD8u);
        g_w32(ctx, sp + 0x28, 0x43300000u);
        g_w32(ctx, sp + 0x24, a29 ^ 0x80000000u);
        g_w32(ctx, sp + 0x20, 0x43300000u);
        f1 = LFD(ctx, sp + 0x28);
        f0 = KC(ctx, F32_RAND_SCALE);
        f1 = S(f1 - f4b);
        f2 = KC(ctx, F32_32768_0);
        f3 = S(f0 * f1);
        f1 = KC(ctx, F32_16384_0);
        f0 = LFD(ctx, sp + 0x20);
        f1 = FMSUBS(ctx, f2, f3, f1);
        f0 = S(f0 - f4b);
        f0 = S(f0 + f1);
        FCTIWZ_ST(ctx, f0, sp + 0x30);
        guest_call(ctx, K_8015B120, self, g_u32(ctx, sp + 0x34), sp + FFS_STK_OFFSET_X);
        a29 = fa_angle(ctx, LFS(ctx, sp + FFS_STK_OFFSET_Y), LFS(ctx, sp + FFS_STK_OFFSET_X), sp + 0x38);
        fa_advance(ctx, sp, f28, a29);
        fa_place(ctx, self, sp, out);
        SETF(ctx, 1, KC(ctx, F32_ONE));
    }
    if (guest_call(ctx, K_8015B2DC, self, out) != 0) { port_frame_leave(ctx, 0x90); RET3(0); return; }
    if (guest_call(ctx, K_Balloon_Overlaps, self, out, self + BALLOON_SIZE_W, 4) == 0) {
        port_frame_leave(ctx, 0x90); RET3(1); return;
    }

    /* try 3: a random angle */
    {
        const u32 r = guest_call(ctx, K_rand);
        g_w32(ctx, sp + 0x3C, r ^ 0x80000000u);
        f3 = LFD(ctx, HI3F + 0x2DD8u);
        g_w32(ctx, sp + 0x38, 0x43300000u);
        f1 = KC(ctx, F32_RAND_SCALE);
        f2 = LFD(ctx, sp + 0x38);
        f0 = KC(ctx, F32_65536_0);
        f2 = S(f2 - f3);
        f1 = S(f1 * f2);
        f0 = S(f0 * f1);
        FCTIWZ_ST(ctx, f0, sp + 0x30);
        guest_call(ctx, K_8015B120, self, g_u32(ctx, sp + 0x34), sp + FFS_STK_OFFSET_X);
        a29 = fa_angle(ctx, LFS(ctx, sp + FFS_STK_OFFSET_Y), LFS(ctx, sp + FFS_STK_OFFSET_X), sp + 0x28);
        fa_advance(ctx, sp, f28, a29);
        fa_place(ctx, self, sp, out);
        SETF(ctx, 1, KC(ctx, F32_ONE));
    }
    if (guest_call(ctx, K_8015B2DC, self, out) != 0) { port_frame_leave(ctx, 0x90); RET3(0); return; }
    const u32 ov = guest_call(ctx, K_Balloon_Overlaps, self, out, self + BALLOON_SIZE_W, 4);
    port_frame_leave(ctx, 0x90);
    RET3(ov == 0 ? 1u : 0u);
}

/* =====================================================================================
 * 0x8015A8C4  PSO3_TChatBalloon_FollowSpeaker  (46 instructions)
 * r3 = balloon, r4 = delta pointer (2 floats), r5 = out (2 floats). Remembers the balloon's old centre
 * (+0x98/+0x9C), refreshes it from the speaker's screen position (8015AB40(balloon, 0, balloon+0x98)), and
 * writes out = delta + (new centre - old centre). Clamps it (8015B2DC) and returns 1 when the result does
 * not overlap another balloon (801540B0 == 0), else 0.
 * ===================================================================================== */
void port_TChatBalloon_FollowSpeaker(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], delta = ctx->gpr[4], out = ctx->gpr[5];
    /* remember the old speaker position, refresh it, and move the candidate by the speaker's movement */
    const double f31 = LFS(ctx, self + BALLOON_SPEAKER_X);
    const double f30 = LFS(ctx, self + BALLOON_SPEAKER_Y);
    guest_call(ctx, K_Balloon_GetSpeakerPos, self, 0, self + BALLOON_SPEAKER_X);
    double f0 = LFS(ctx, self + BALLOON_SPEAKER_X);
    double f2 = LFS(ctx, delta + 0);
    f0 = S(f0 - f31);
    const double f1 = KC(ctx, F32_ONE);
    f0 = S(f2 + f0);
    STFS(ctx, out + 0, f0);
    f0 = LFS(ctx, self + BALLOON_SPEAKER_Y);
    f2 = LFS(ctx, delta + 4);
    f0 = S(f0 - f30);
    f0 = S(f2 + f0);
    STFS(ctx, out + 4, f0);
    SETF(ctx, 0, f0); SETF(ctx, 1, f1); SETF(ctx, 2, f2);
    guest_call(ctx, K_8015B2DC, self, out);
    const u32 r = guest_call(ctx, K_Balloon_Overlaps, self, out, self + BALLOON_SIZE_W, 4);
    RET3(r == 0 ? 1u : 0u);
}

/* =====================================================================================
 * 0x8015A97C  PSO3_TChatBalloon_UpdatePositionAvoid  (113 instructions)
 * r3 = balloon. Like UpdatePositionSimple when the speaker is offscreen (anchor slot, +0x34/+0x38 from the
 * anchor). Otherwise releases the anchor and chooses a free spot: if 8014EF70(balloon) is 0, FollowSpeaker
 * then FindFreeSpotAround; if nonzero (8015422C first) FollowSpeaker, 8015A03C and FindFreeSpotAround, then
 * 80159F14 as the last resort. The chosen candidate (sp+0x20/0x10/0x18/8) is copied to +0x34/+0x38.
 * ===================================================================================== */
void port_TChatBalloon_UpdatePositionAvoid(CPUState* ctx)
{
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_Balloon_IsOffscreen, self) != 0) {
        if ((s8)g_u8(ctx, self + BALLOON_ANCHOR_SLOT) == -1) {
            guest_call(ctx, K_80159F04, self);
            guest_call(ctx, K_80159EF4, self);
            const u32 r = guest_call(ctx, K_Balloon_Claim, self);
            g_w8(ctx, self + BALLOON_ANCHOR_SLOT, r);
        }
        const u32 p = guest_call(ctx, K_80155A0C, g_u8(ctx, self + BALLOON_ANCHOR_SLOT), (u32)g_s16(ctx, self + BALLOON_SLOT));
        if (p != 0) {
            const double f3 = KC(ctx, F32_HALF);
            double f2 = LFS(ctx, self + BALLOON_SIZE_W);
            double f0 = LFS(ctx, p + 0);
            const double f1 = KC(ctx, F32_ONE);
            f0 = FNMSUBS(ctx, f3, f2, f0);
            STFS(ctx, self + BALLOON_TARGET_X, f0);
            f0 = LFS(ctx, p + 4);
            f2 = LFS(ctx, self + BALLOON_SIZE_H);
            f0 = FNMSUBS(ctx, f3, f2, f0);
            STFS(ctx, self + BALLOON_TARGET_Y, f0);
            SETF(ctx, 0, f0); SETF(ctx, 1, f1); SETF(ctx, 2, f2); SETF(ctx, 3, f3);
            guest_call(ctx, K_8015B2DC, self, self + BALLOON_TARGET_X);
        }
    } else {
        if ((s8)g_u8(ctx, self + BALLOON_ANCHOR_SLOT) != -1) {
            guest_call(ctx, K_80159EE4, self);
            guest_call(ctx, K_80159ED4, self);
            guest_call(ctx, K_80155AB8, self + BALLOON_ANCHOR_SLOT);
        }
        u32 cand = 0;                       /* r31 */
        if (guest_call(ctx, K_8014EF70, self) == 0) {
            if (guest_call(ctx, K_Balloon_Follow, self, self + BALLOON_TARGET_X, sp + 0x20) != 0) cand = sp + 0x20;
            if (guest_call(ctx, K_Balloon_FindFreeSpot, self, sp + 0x20, sp + 0x18) != 0) cand = sp + 0x18;
        } else {
            guest_call(ctx, K_8015422C, self);
            if (guest_call(ctx, K_Balloon_Follow, self, self + BALLOON_TARGET_X, sp + 0x20) != 0) cand = sp + 0x20;
            if (guest_call(ctx, K_8015A03C, self, sp + 0x20, sp + 0x10) != 0) cand = sp + 0x10;
            if (cand != sp + 0x10) {
                if (guest_call(ctx, K_Balloon_FindFreeSpot, self, sp + 0x10, sp + 0x18) != 0) cand = sp + 0x18;
            }
            if (cand == 0) {
                if (guest_call(ctx, K_80159F14, self, self + BALLOON_TARGET_X, sp + 8) != 0) cand = sp + 8;
            }
        }
        if (cand != 0) {
            STFS(ctx, self + BALLOON_TARGET_X, LFS(ctx, cand + 0));
            STFS(ctx, self + BALLOON_TARGET_Y, LFS(ctx, cand + 4));
        }
    }
    port_frame_leave(ctx, 0x30);
}

/* GAME_VIEW fields (named in readability round 3). */
enum {
    GAMEVIEW_CENTER_Y = 0xC,   /* f32 screen centre y of the game view block */
};

/* =====================================================================================
 * 0x8015AB40  PSO3_TChatBalloon_GetSpeakerScreenPos  (67 instructions)
 * r3 = balloon, r4 = out (3 floats, or the local sp+8 when 0), r5 = optional screen-space result (2 floats).
 * Looks up the speaker object (halfword +0x7C; 0xFFFF -> return 0; 800B0D30 / 800D7910 / 8012D6FC checks,
 * hidden speaker -> 0). Writes the world position (speaker +0x38, +0x3C + balloon +0x84, +0x40) to out. With
 * no r5 returns 1. Otherwise projects the point through a temporary matrix (803881B4, 803873A0, 80388200)
 * into r5 and shifts it by the screen constants at 0x804965B4+8/+0xC. Returns 1.
 * ===================================================================================== */
void port_TChatBalloon_GetSpeakerScreenPos(CPUState* ctx)
{
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 self = ctx->gpr[3];
    u32 out = ctx->gpr[4];
    const u32 scr = ctx->gpr[5];
    const u32 id = g_u16(ctx, self + BALLOON_SPEAKER_ID);
    if (id == 0xFFFFu) { port_frame_leave(ctx, 0x30); RET3(0); return; }
    const u32 spk = guest_call(ctx, K_800B0D30, id);
    if (spk == 0) { port_frame_leave(ctx, 0x30); RET3(0); return; }
    const u32 obj = guest_call(ctx, K_800D7910, g_u16(ctx, self + BALLOON_SPEAKER_ID));
    if (obj != 0) {
        if (guest_call(ctx, K_8012D6FC, obj) != 0) { port_frame_leave(ctx, 0x30); RET3(0); return; }
    }
    if (out == 0) out = sp + 8;
    double f0 = LFS(ctx, spk + FIELDOBJ_POS_X);
    STFS(ctx, out + 0, f0);
    double f1 = LFS(ctx, spk + FIELDOBJ_POS_Y);
    f0 = LFS(ctx, self + BALLOON_HEAD_OFFSET_Y);
    f0 = S(f1 + f0);
    STFS(ctx, out + 4, f0);
    f0 = LFS(ctx, spk + FIELDOBJ_POS_Z);
    STFS(ctx, out + 8, f0);
    if (scr == 0) { port_frame_leave(ctx, 0x30); RET3(1); return; }
    guest_call(ctx, K_803881B4);
    guest_call(ctx, K_803873A0, 0, out, scr);
    guest_call(ctx, K_80388200);
    const u32 r4 = G_OS_LIS_LEFTOVER + 0x65B4u;
    f1 = KC(ctx, F32_SCREEN_CX);
    const double f3 = LFS(ctx, scr + 0);
    double f2 = LFS(ctx, r4 + 8);
    f0 = KC(ctx, F32_SCREEN_CY);
    f1 = S(f2 - f1);
    f1 = S(f3 + f1);
    STFS(ctx, scr + 0, f1);
    f1 = LFS(ctx, r4 + GAMEVIEW_CENTER_Y);
    f2 = LFS(ctx, scr + 4);
    f0 = S(f1 - f0);
    f0 = S(f2 + f0);
    STFS(ctx, scr + 4, f0);
    port_frame_leave(ctx, 0x30);
    RET3(1);
}

/* =====================================================================================
 * 0x8015AC4C  PSO3_TChatBalloon_IsSpeakerOffscreen  (133 instructions)
 * r3 = balloon. Calls 8015AE7C(balloon), gets the speaker's screen position (8015AB40(balloon, sp+0x28,
 * sp+8)); no speaker -> returns 1. Then compares the screen position against the chat log block's four
 * float limits (ThunkB/C = lower bounds minus a margin, ThunkD/E = upper bounds plus the margin; the margin
 * constant depends on 8015AE70): outside -> 1. Finally transforms the speaker position with the camera
 * (matrix push, rotations from the camera object at r13-0x5DB8) and compares its squared distance with a
 * limit; too far -> 1; behind the camera (distance <= constant) -> 1. Otherwise calls 8015AE60(balloon) and
 * returns (80155C58(balloon) != 0).
 * ===================================================================================== */
void port_TChatBalloon_IsSpeakerOffscreen(CPUState* ctx)
{
    const u32 sp = port_frame_enter(ctx, 0x50);
    const u32 self = ctx->gpr[3];
    /* no speaker position means the balloon counts as offscreen */
    guest_call(ctx, K_8015AE7C, self);
    if (guest_call(ctx, K_Balloon_GetSpeakerPos, self, sp + 0x28, sp + 8) == 0) {
        port_frame_leave(ctx, 0x50); RET3(1); return;
    }
    double f31;
    if (guest_call(ctx, K_8015AE70, self) != 0) f31 = KC(ctx, F32_MARGIN_ANCHORED);
    else f31 = KC(ctx, F32_ZERO);
    const u32 idx = (u32)g_s16(ctx, self + BALLOON_SLOT);
    double f1, f0;
    guest_call(ctx, K_Balloon_ThunkB, idx);
    f1 = S(ctx->fpr[1] - f31);
    f0 = LFS(ctx, sp + 8);
    if (!(f0 >= f1)) { port_frame_leave(ctx, 0x50); RET3(1); return; }
    guest_call(ctx, K_Balloon_ThunkC, (u32)g_s16(ctx, self + BALLOON_SLOT));
    f1 = S(ctx->fpr[1] - f31);
    f0 = LFS(ctx, sp + 0xC);
    if (!(f0 >= f1)) { port_frame_leave(ctx, 0x50); RET3(1); return; }
    guest_call(ctx, K_Balloon_ThunkD, (u32)g_s16(ctx, self + BALLOON_SLOT));
    f1 = S(f31 + ctx->fpr[1]);
    f0 = LFS(ctx, sp + 8);
    if (!(f0 <= f1)) { port_frame_leave(ctx, 0x50); RET3(1); return; }
    guest_call(ctx, K_Balloon_ThunkE, (u32)g_s16(ctx, self + BALLOON_SLOT));
    f1 = S(f31 + ctx->fpr[1]);
    f0 = LFS(ctx, sp + 0xC);
    if (!(f0 <= f1)) { port_frame_leave(ctx, 0x50); RET3(1); return; }

    /* screen limits passed; now check the speaker's distance in camera space */
    const u32 r6 = HI3F + 0x2DB8u;
    const u32 w0 = g_u32(ctx, r6 + 0), w1 = g_u32(ctx, r6 + 4), w2 = g_u32(ctx, r6 + 8);
    g_w32(ctx, sp + 0x1C, w0);
    g_w32(ctx, sp + 0x20, w1);
    g_w32(ctx, sp + 0x24, w2);
    guest_call(ctx, K_80387E78, 0x80540000u - 0x2CC0u);
    guest_call(ctx, K_80387898, 0, g_u32(ctx, g_u32(ctx, G_GAME_CAMERA_OBJ) + CAMCTRL_YAW));
    guest_call(ctx, K_80387D2C, 0, g_u32(ctx, g_u32(ctx, G_GAME_CAMERA_OBJ) + CAMCTRL_PITCH));
    guest_call(ctx, K_80387920, 0, g_u32(ctx, g_u32(ctx, G_GAME_CAMERA_OBJ) + CAMCTRL_ROLL));
    guest_call(ctx, K_80387438, 0, sp + 0x1C, sp + 0x1C);
    guest_call(ctx, K_80388200);
    const u32 cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
    f1 = LFS(ctx, sp + 0x28);
    f0 = LFS(ctx, cam + GCAM_EYE);
    double f2 = LFS(ctx, sp + 0x2C);
    f0 = S(f1 - f0);
    f1 = LFS(ctx, sp + 0x30);
    STFS(ctx, sp + 0x10, f0);
    f0 = LFS(ctx, cam + GCAM_EYE_Y);
    f0 = S(f2 - f0);
    STFS(ctx, sp + 0x14, f0);
    f0 = LFS(ctx, cam + GCAM_EYE_Z);
    f0 = S(f1 - f0);
    STFS(ctx, sp + 0x18, f0);
    guest_call(ctx, K_80387044, sp + 0x1C, sp + 0x10);
    f1 = ctx->fpr[1];
    f0 = KC(ctx, F32_ZERO);
    if (f1 < f0 || f1 == f0) { port_frame_leave(ctx, 0x50); RET3(1); return; }
    f1 = LFS(ctx, sp + 0x10);
    f0 = LFS(ctx, sp + 0x14);
    const double f3 = S(f1 * f1);
    double f4 = LFS(ctx, sp + 0x18);
    f2 = S(f0 * f0);
    f1 = KC(ctx, F32_40_0);
    f0 = KC(ctx, F32_62500_0);
    f4 = S(f4 * f4);
    f2 = S(f3 + f2);
    f0 = FMADDS(ctx, f1, f31, f0);
    f1 = S(f4 + f2);
    if (!(f1 <= f0)) { port_frame_leave(ctx, 0x50); RET3(1); return; }
    guest_call(ctx, K_8015AE60, self);
    const u32 r = guest_call(ctx, K_80155C58, self);
    port_frame_leave(ctx, 0x50);
    RET3(r != 0 ? 1u : 0u);
}

/* =====================================================================================
 * 0x8015AE8C  PSO3_TChatBalloon_SmoothMove  (127 instructions)
 * r3 = balloon. Target centre = centre of the balloon rectangle (+0x34/+0x38 plus half the size +0x3C/+0x40).
 * With flag 0x40 of the halfword at +0x78 the smoothed centre (+0x90/+0x94) jumps to the target; else it
 * moves 1/8-ish (constant r2-0x6010) of the way each axis (snapping when the step is below r2-0x6064).
 * The step counter at +0x54 eases the velocity (+0x4C/+0x50) to the size over that many steps (counts down).
 * Then +0x44/+0x48 = centre - c*velocity, clamps with 8015B2DC (f1 = +0x88), and +0x90/+0x94 = +0x44/+0x48 +
 * c*velocity, and finally refreshes the speaker position 8015AB40(balloon, 0, balloon+0x98).
 * ===================================================================================== */
void port_TChatBalloon_SmoothMove(CPUState* ctx)
{
    const u32 sp = port_frame_enter(ctx, 0x60);
    const u32 self = ctx->gpr[3];
    const double f4 = KC(ctx, F32_HALF);
    double f3 = LFS(ctx, self + BALLOON_SIZE_W);
    double f2 = LFS(ctx, self + BALLOON_TARGET_X);
    double f1 = LFS(ctx, self + BALLOON_SIZE_H);
    double f0 = LFS(ctx, self + BALLOON_TARGET_Y);
    const u32 flags = g_u16(ctx, self + BALLOON_FLAGS78);
    const double f31 = FMADDS(ctx, f4, f3, f2);
    const double f30 = FMADDS(ctx, f4, f1, f0);
    if (flags & 0x40) {
        STFS(ctx, self + BALLOON_SMOOTH_X, f31);
        STFS(ctx, self + BALLOON_SMOOTH_Y, f30);
    } else {
        f1 = LFS(ctx, self + BALLOON_SMOOTH_X);
        f0 = LFS(ctx, self + BALLOON_SMOOTH_Y);
        f1 = S(f31 - f1);
        f2 = KC(ctx, F32_SMOOTH_RATE);
        f0 = S(f30 - f0);
        const double f29 = S(f2 * f1);
        const double f28 = S(f2 * f0);
        SETF(ctx, 1, f29);
        guest_call(ctx, K_Fabs);
        f0 = KC(ctx, F32_BALLOON_MARGIN);
        if (!(ctx->fpr[1] >= f0)) {
            STFS(ctx, self + BALLOON_SMOOTH_X, f31);
        } else {
            f0 = LFS(ctx, self + BALLOON_SMOOTH_X);
            f0 = S(f0 + f29);
            STFS(ctx, self + BALLOON_SMOOTH_X, f0);
        }
        SETF(ctx, 1, f28);
        guest_call(ctx, K_Fabs);
        f0 = KC(ctx, F32_BALLOON_MARGIN);
        if (!(ctx->fpr[1] >= f0)) {
            STFS(ctx, self + BALLOON_SMOOTH_Y, f30);
        } else {
            f0 = LFS(ctx, self + BALLOON_SMOOTH_Y);
            f0 = S(f0 + f28);
            STFS(ctx, self + BALLOON_SMOOTH_Y, f0);
        }
    }
    /* ease the displayed size towards the wanted size over the remaining steps */
    const u32 steps = g_u32(ctx, self + BALLOON_EASE_STEPS);
    if (steps == 0) {
        STFS(ctx, self + BALLOON_EASED_W, LFS(ctx, self + BALLOON_SIZE_W));
        STFS(ctx, self + BALLOON_EASED_H, LFS(ctx, self + BALLOON_SIZE_H));
    } else {
        g_w32(ctx, sp + 0xC, steps);
        f2 = LFS(ctx, self + BALLOON_EASED_W);
        g_w32(ctx, sp + 8, 0x43300000u);
        f1 = LFS(ctx, self + BALLOON_SIZE_W);
        f3 = LFD(ctx, HI3F + 0x2DC8u);
        f0 = LFD(ctx, sp + 8);
        f1 = S(f1 - f2);
        g_w32(ctx, sp + 0x10, 0x43300000u);
        f0 = S(f0 - f3);
        f0 = S(f1 / f0);
        f0 = S(f2 + f0);
        STFS(ctx, self + BALLOON_EASED_W, f0);
        const u32 r0 = g_u32(ctx, self + BALLOON_EASE_STEPS);
        f2 = LFS(ctx, self + BALLOON_EASED_H);
        g_w32(ctx, sp + 0x14, r0);
        f1 = LFS(ctx, self + BALLOON_SIZE_H);
        f0 = LFD(ctx, sp + 0x10);
        f1 = S(f1 - f2);
        f0 = S(f0 - f3);
        f0 = S(f1 / f0);
        f0 = S(f2 + f0);
        STFS(ctx, self + BALLOON_EASED_H, f0);
        g_w32(ctx, self + BALLOON_EASE_STEPS, g_u32(ctx, self + BALLOON_EASE_STEPS) - 1);
    }
    f2 = KC(ctx, F32_HALF);
    f1 = LFS(ctx, self + BALLOON_EASED_W);
    f0 = LFS(ctx, self + BALLOON_SMOOTH_X);
    f0 = FNMSUBS(ctx, f2, f1, f0);
    STFS(ctx, self + BALLOON_POS_X, f0);
    f1 = LFS(ctx, self + BALLOON_EASED_H);
    f0 = LFS(ctx, self + BALLOON_SMOOTH_Y);
    f0 = FNMSUBS(ctx, f2, f1, f0);
    STFS(ctx, self + BALLOON_POS_Y, f0);
    SETF(ctx, 1, LFS(ctx, self + BALLOON_SCALE));
    guest_call(ctx, K_8015B2DC, self, self + BALLOON_POS_X);
    f2 = KC(ctx, F32_HALF);
    f1 = LFS(ctx, self + BALLOON_EASED_W);
    f0 = LFS(ctx, self + BALLOON_POS_X);
    f0 = FMADDS(ctx, f2, f1, f0);
    STFS(ctx, self + BALLOON_SMOOTH_X, f0);
    f1 = LFS(ctx, self + BALLOON_EASED_H);
    f0 = LFS(ctx, self + BALLOON_POS_Y);
    f0 = FMADDS(ctx, f2, f1, f0);
    STFS(ctx, self + BALLOON_SMOOTH_Y, f0);
    const u32 r = guest_call(ctx, K_Balloon_GetSpeakerPos, self, 0, self + BALLOON_SPEAKER_X);
    port_frame_leave(ctx, 0x60);
    RET3(r);
}

/* =====================================================================================
 * 0x8015B088  PSO3_TChatBalloon_TickTimer  (35 instructions)
 * r3 = balloon. When 8015B114(balloon) is nonzero and the word +0x60 is below 0x1000000, adds
 * 800C8ABC(short +0x20) + 1 to it. Then if flag word +0x30 has bit 2 and (bit 1 clear or bit 4 set) it clears
 * bit 4 and calls 80159DB4(balloon).
 * ===================================================================================== */
void port_TChatBalloon_TickTimer(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_8015B114, self) != 0) {
        if (g_s32(ctx, self + BALLOON_TIMER) < 0x1000000) {
            const u32 d = guest_call(ctx, K_800C8ABC, (u32)g_s16(ctx, self + BALLOON_SLOT));
            g_w32(ctx, self + BALLOON_TIMER, d + g_u32(ctx, self + BALLOON_TIMER) + 1);
        }
    }
    const u32 fl = g_u32(ctx, self + BALLOON_FLAGS);
    if ((fl & 2) == 0) { RET3(fl); return; }
    if ((fl & 1) == 0 || (fl & 4) != 0) {
        g_w32(ctx, self + BALLOON_FLAGS, g_u32(ctx, self + BALLOON_FLAGS) & ~4u);
        const u32 r = guest_call(ctx, K_80159DB4, self);
        RET3(r);
        return;
    }
    RET3(fl);
}
