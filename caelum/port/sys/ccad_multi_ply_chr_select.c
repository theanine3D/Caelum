/* Hot-function batch127 (2026-11-27 recordings audit): next 50 functions of the list (earlier-audit leftovers first, by calls) (pso_ep3_ports_batch127.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* Names for the game objects and data handled here (Phase 3: names only - the compiled code is unchanged). */
enum { OBJ_VTABLE = 0x18 };     /* every TObject: -> its vtable */
enum { LAYER_ELEM = 0x1C };     /* a TAeLayer: its layout element starts here */

/* TAdChrSelPlyPlateGC (0x538 bytes): the character-select plate; 4 plate slots on a 2-D grid of cells */
enum {
    PLATE_POS        = 0x4A4,   /* vec2: screen position (copied from the ctor argument) */
    PLATE_CELLS      = 0x4AC,   /* u32[4][3] (+ i*0xC + j*4): per plate slot, the selected cell column + 1 */
    PLATE_SEL_COL    = 0x4EC,   /* u32: selected column (stored from the grid row found by FindFirstFreeCell) */
    PLATE_FRAME_COUNTER = 0x1C, /* u32: frames since the plate opened (-1 = not started) */
    PLATE_COUNT      = 0x20,    /* u32: number of active plates */
    PLATE_CHANNELS   = 0x444,   /* 4 plates x 3 u32 fade channels */
    PLATE_COLORS     = 0x474,   /* 4 x 3 colour words */
    PLATE_ACTIVE_CELLS = 0x4DC, /* [slot] u32, non-zero when the grid slot is active */
    PLATE_LOCKED     = 0x4F8,   /* u32: 1 once the plate is locked by a button press */
    PLATE_UNLOCK_REQ = 0x4FC,   /* u32: set to clear the lock */
    PLATE_PAD0_ACTIVE = 0x534,  /* u32: pad 0 active */
    PLATE_SEL_WORDS  = 0x500,   /* u32[4][3]: per plate, its selection words */
    PLATE_CELL_A     = 0x24,    /* f32 x4 in each 0x20-byte cell record: the cell rectangle ... */
    PLATE_CELL_B     = 0x28,
    PLATE_CELL_C     = 0x2C,
    PLATE_CELL_D     = 0x30,
    PLATE_SLOT_RECT0 = 0x1A4,   /* f32 x8 in each 0x60-byte slot record: the slot's screen rectangle */
    PLATE_SLOT_RECT1 = 0x1A8,
    PLATE_SLOT_RECT2 = 0x1AC,
    PLATE_SLOT_RECT3 = 0x1B0,
    PLATE_SLOT_RECT4 = 0x1B4,
    PLATE_SLOT_RECT5 = 0x1B8,
    PLATE_SLOT_RECT6 = 0x1BC,
    PLATE_SLOT_RECT7 = 0x1C0,
};
enum { PLATE_STK_REM = 8, PLATE_STK_QUO = 0x0C };   /* stack: DivMod4 results (slot % 4, slot / 4) */
enum { PLATE_STK_FREE_COL = 0x10, PLATE_STK_FREE_ROW = 0x14 };   /* stack: FindFirstFreeCell outputs */
enum { PLATE_STK_MAGIC_A = 0x18, PLATE_STK_MAGIC_B = 0x20 };     /* stack: two int-to-float magic doubles (hi, lo) */
#define PLATE_INSTANCE        SMALL_DATA(-0x4D64)   /* u32 global: the plate singleton */
#define PLATE_FIRST_FREE_SLOT G_PLATE_SEL_SLOT_ADDR   /* u32 global: first free plate slot */
#define PLATE_VTABLE          G_PLATE_VTABLE           /* TAdChrSelPlyPlateGC vtable */
#define PLATE_CONSTS          G_PLATE_CONSTS           /* f32[2]: 180.0, 38.0 */
#define PLATE_INT_MAGIC       G_PLATE_INT_MAGIC           /* f64 int-to-float magic (0x4330000080000000) */
#define PLATE_SLOT_USED       G_CHRSEL_SELECTIONS           /* u32[4]: per plate slot "in use" word */
#define PLATE_GRID            G_PLATE_GRID_TABLE           /* grid map: rows of 0x14 bytes, -1 = cell taken */
#define F32_1_256        CONST_POOL_BELOW(0x51B4)   /* f32 1/256 */
#define F32_ZERO_51CC    CONST_POOL_BELOW(0x51CC)   /* f32 0.0 */
enum { MFX_ACTIVE = 0x20 };   /* TAdChrMoveEffectGC: s32, the effect is running */
#define MOVEEFFECT_INSTANCE SMALL_DATA(-0x4A00)     /* u32 global: the TAdChrMoveEffectGC singleton */
#define ANIMCTRL_INSTANCE   SMALL_DATA(-0x4990)     /* u32 global: the TAdPlyPltAnimCtrlGC singleton */

/* TCCAdMultiPlyChrSelect (0xAC bytes): the multi-player character-select menu */
enum {
    MPCS_STATE_ENTERED = 0x1C,  /* u32: cleared on reset (state-entered flag, as CHRSEL_STATE_ENTERED in sys/obj_rain.c) */
    MPCS_STATE        = 0x20,   /* u32: menu sequence state */
    MPCS_LOCKED       = 0x40,   /* s32: the selection is locked in (as CHRSEL_LOCKED in sys/obj_rain.c) */
    MPCS_MODE         = 0x48,   /* u32: 0/2 = file select, 1 = move file */
    MPCS_SELECTED     = 0x4C,   /* u32: the clamped selected slot */
    MPCS_PLATE        = 0x5C,   /* -> TAdChrSelPlyPlateGC */
    MPCS_STATUS_PANEL = 0x60,   /* -> the status panel (AdStatusPanel) */
    MPCS_A_SLOT       = 0x68,   /* -> TAdChrSelASlot */
    MPCS_B_SLOT       = 0x6C,   /* -> TAdChrSelBSlotGC (mode 1) */
    MPCS_SELECT_CUR   = 0x70,   /* -> TAdSelectCurGC (mode 1) */
    MPCS_FILE_SELECT  = 0xA0,   /* -> TCCAdAeMultiPlyFileSelect (modes 0, 2) */
    MPCS_MOVE_FILE    = 0xA4,   /* -> TCCAdAeMultiPlyMoveFile (mode 1) */
    MPCS_EVENT_FLAG   = 0xA8,   /* u32: set to 1 once a sub-menu event moved the selection */
};
#define MPCS_INSTANCE    SMALL_DATA(-0x4178)   /* u32 global: the menu singleton */
#define MPCS_ACTIVE_FLAG G_MPCS_ACTIVE_FLAG   /* u8 global: cleared when the menu is built / destroyed */

/* TCCAdAeMultiPlyFileSelect: the file-select layout */
enum {
    FILESEL_STATE       = 0x34,  /* s32: 1 = full layout, 2 = narrow layout */
    FILESEL_AE_PARENT   = 0x60,  /* the object the AE layers are created under */
    FILESEL_LAYER_A     = 0x64,  /* -> TAeLayer 0xA7 */
    FILESEL_LAYER_B     = 0x68,  /* -> TAeLayer 0xA5 (draws the character model) */
    FILESEL_LAYER_C     = 0x6C,  /* -> TAeLayer 0x23 (the texts and slot icons) */
    FILESEL_SLOT_PARENT = 0x70,  /* the object the four player-slot layers are created under */
    FILESEL_SRC_LAYER   = 0x78,  /* -> layer whose element is the icon source */
    FILESEL_SELECTED    = 0x290, /* s8: selected icon index (0..9, 0xFF = none); indexes FILESEL_TEXT_IDS */
    FILESEL_BOX_88      = 0x294, /* 16-byte text record shown boxed in element 0x88 */
    FILESEL_BOX_89      = 0x2A4, /* 16-byte text record shown boxed in element 0x89 */
    FILESEL_BOX_87      = 0x2B4, /* 16-byte text record shown boxed in element 0x87 (optional) */
    FILESEL_BOX_86      = 0x2C4, /* 16-byte text record shown boxed in element 0x86 (optional) */
    FILESEL_CURSOR_COL  = 0x258, /* u32: cursor column, passed to MoveCursorTo */
    FILESEL_CURSOR_ROW  = 0x25C, /* u32: cursor row, passed to MoveCursorTo */
};
#define FILESEL_ICON_TABLE   G_FILESEL_ICON_TABLE   /* u32[2][4]-ish element ids: (i & 3) * 8 + (i >> 2) * 4; +0x20 = alternate set */
#define FILESEL_SLOT_ICONS   G_LAYOUT_ELEM_IDS   /* element ids of the player-slot icons, same indexing */
#define FILESEL_TEXT_IDS     G_FILESEL_TEXT_IDS   /* u32[10]: string ids */
#define FILESEL_SLOT_LAYERS  G_FILESEL_SLOT_LAYERS   /* u32[4]: AE layer ids of the four player slots (2, 6, 10, 14) */
#define FILESEL_SLOT_ENTRIES G_MPCS_SLOT_TABLE   /* {state, icon index} x4; state -1 = unused */
#define FILESEL_SLOT_LAYER_PTRS G_FILESEL_SLOT_LAYER_PTRS   /* u32[4]: one layer pointer per player slot */

/* TCCAdAeMultiPlyMoveFile: the move-file window */
enum {
    MOVEFILE_MODE   = 0x34,   /* s32: 1 or 2 */
    MOVEFILE_WINDOW = 0x6C,   /* -> the layer holding the cursor element */
    MOVEFILE_CURSOR_COL = 0x254,   /* u32: cursor column (0..1) */
    MOVEFILE_CURSOR_ROW = 0x258,   /* u32: cursor row (0..3) */
    MOVEFILE_ICON_SRC   = 0x474,   /* -> layer whose element is the cursor icon source */
};
#define MOVEFILE_CURSOR_TABLE G_MOVEFILE_CURSOR_TABLE   /* element ids: row * 8 + col * 4; +0x20 for mode 2 */

/* TAITalkCtx */
enum { TALK_TABLE_A = 0x70, TALK_HELPER = 0x90 };   /* four zeroed words at +0x70; the helper object (deleted via its vtable) */
#define TALKCTX_INSTANCE G_TALKCTX_INSTANCE   /* u32 global: the active talk context */
#define TALKCTX_VTABLE   G_TALKCTX_VTABLE

/* GameData flag thunks: TestFlags10(self, mask) */
enum { GAMEDATA_FLAG_10 = 0x10, GAMEDATA_FLAG_20 = 0x20, GAMEDATA_FLAG_40 = 0x40, GAMEDATA_FLAG_80 = 0x80 };

/* TCryptBase / TV3Crypt: the vtable pointer sits at offset 0 of these objects */
enum { CRYPT_STATE = 4, CRYPT_STATE_SIZE = 0x828, CRYPT_CURSOR19 = 0x82C, CRYPT_END19 = 0x830 };   /* TV3Crypt: cipher state starts at +4, 0x828 bytes */
#define CRYPT_BASE_VTABLE G_CRYPT_BASE_VTABLE   /* TCryptBase vtable */
#define CRYPT_V3_VTABLE   G_VT8046CA58_VTABLE   /* TV3Crypt vtable */

/* TCFigureShark (0x54C bytes): the shark card figure */
enum {
    SHARK_MOTION_ID = 0xB8,    /* s16: current motion id */
    SHARK_MODEL_A   = 0x34,    /* copy of word +8 of the model record of this shark type */
    SHARK_MODEL_B   = 0xFC,    /* copy of word +0xC of the model record of this shark type */
    SHARK_TYPE      = 0x540,   /* u32: shark type 0..5 */
    SHARK_TRACE_A   = 0x544,   /* -> first attack trace */
    SHARK_TRACE_B   = 0x548,   /* -> second attack trace */
    SHARK_SIZE      = 0x54C,   /* allocation size */
    SHARK_WORD_538  = 0x538,   /* u32 type word (13), as RIRI_TYPE_WORD in sys/cfigure_claw.c */
    SHARK_FLOAT_53C = 0x53C,   /* f32, set to 0.0 */
    FIG_EXTENT_A    = 0x208,   /* s16 size/extent of the creature figure */
    FIG_EXTENT_B    = 0x20A,   /* s16 size/extent of the creature figure */
    FIG_REACH       = 0x210,   /* s16 reach of the creature figure */
    SHARK_REC_MODEL = 0x430,   /* offset inside a model-table record: the model data pointer */
};
#define SHARK_MOTION_D8     G_SHARK_MOTION_D8   /* motion data passed to TObjMotion_Set_D8 */
#define SHARK_MODEL_TABLE   G_SHARK_MODEL_TABLE   /* u32[6]: per shark type, a record pointer */
#define SHARK_TYPE_COUNTERS G_SHARK_TYPE_COUNTERS   /* u32[6]: live instances per shark type */
#define SHARK_COLOR_TYPE0   0xFF0000FFu   /* trail colour of types 0 and 3 */
#define SHARK_COLOR_TYPE1   0xFFFF0000u   /* trail colour of types 1 and 4 */
#define SHARK_COLOR_TYPE2   0xFFFFFF00u   /* trail colour of types 2 and 5 */
#define SHARK_TRACE_PARAM   0xA0303030u   /* first argument of TAttackTrace8_New */
#define F32_ZERO_44EC       (GUEST_R2 - 0x44EC)   /* f32 0.0 */

/* Network send thunks: a 0xBA record on the stack */
enum { NETSEND_STK_RECORD = 8, NETSEND_STK_KIND = 0xC, NETSEND_KIND_BASE = 3 };   /* record at sp+8, its u16 kind at sp+0xC */

/* TWindowTradeCtrl: owner of the card-help and message windows */
enum {
    TRADECTRL_MY_WINDOW      = 0x3C,   /* trade list window of my side */
    TRADECTRL_PARTNER_WINDOW = 0x40,   /* trade list window of the partner side */
    TRADEPLAYER_CTRL     = 0x2C,   /* TTradeCardPlayer: -> the trade control window */
    TRADEPLAYER_SUB_30   = 0x30,   /* TTradeCardPlayer: -> a second trade window */
    TRADECTRL_OWNER      = 0x24,   /* -> the owner object passed on to the window constructors */
    TRADECTRL_HELP_STATE = 0x1E,   /* s16: set to -1 once the card-help window exists */
    TRADECTRL_HELP_SIZE  = 0x34,   /* size of the card-help window object */
    UIWIDGET_CARD_HELP   = 2,      /* UiLayout widget id: card-help window position */
    UIWIDGET_MESSAGE     = 0x66,   /* UiLayout widget id: message window position */
};
#define F32_282_0 (GUEST_R2 - 0x3A48)   /* f32 282.0: message window width */

/* Menu-sequence record handled by TCCMenuSeqBase_ApplyPlayerSlotFlags (signed bytes) */
enum {
    MENUREC_KIND = 8, MENUREC_SUB = 9, MENUREC_PLAYER = 0xA, MENUREC_STATE = 0xB, MENUREC_SLOT = 0xC,
    MENUREC_KIND_SEND = 0, MENUREC_KIND_SLOT_FLAGS = 1,
    MENUREC_SUB_FLAG_A = 0, MENUREC_SUB_FLAG_B = 1, MENUREC_SUB_ALL_B = 2, MENUREC_SUB_STATE_ONLY = 3,
    MENUSEQ_FLAG_A = 4, MENUSEQ_FLAG_B = 0x10,   /* slot flag values set by SetPlayerSlotFlags */
    MENUSEQ_STK_PACKET = 8, MENUSEQ_STK_PACKET_FLAG = 0x10,   /* stack: the 0x10-byte packet and its flag byte */
};
#define MENUSEQ_OWNER_TABLE G_MENUSEQ_OWNER_TABLE   /* u32[]: per record slot, the owner object */

/* Generic {entries, count} list: entries are 8-byte (key, value) pairs */
enum { LIST_ENTRIES = 0, LIST_COUNT = 4, LIST_ENTRY_SIZE = 8, LIST_ENTRY_VALUE = 4, LIST_MAX_VALUE = 99 };

/* AeAnimPlayer owner object */
enum {
    ANIMPLAYER_PLAYER   = 0x4C,   /* -> the animation player; its clip slot is at +0x1C */
    ANIMPLAYER_CLIP_OFF = 0x1C,
    ANIMPLAYER_FLOAT_A  = 0xE0,   /* f32 */
    ANIMPLAYER_FLOAT_B  = 0xE4,   /* f32 */
    ANIMPLAYER_CLIP_SEL = 0xE8,   /* s32: nonzero = clip 0xD2, zero = clip 0xD4 */
    ANIMPLAYER_STARTED  = 0xEC,   /* u32: set to 1 once a clip was started */
    ANIMPLAYER_TIMER    = 0xF0,   /* u32: reset to 0 */
    ANIMPLAYER_FIELD_A8 = 0xA8,   /* u32: cleared when clip 0xD2 starts */
    ANIMPLAYER_CLIP_A   = 0xD2,
    ANIMPLAYER_CLIP_B   = 0xD4,
};
#define F32_70_0     (GUEST_R2 - 0x3760)   /* f32 70.0 */
#define F32_ZERO_379C (GUEST_R2 - 0x379C)  /* f32 0.0 */


/** 80163CF4 PSO3_GameData_TestFlags10_ThunkD (9 instructions). Tests flag mask 0x80 in the current game data; tail-style thunk, returns the test result. */
void port_GameData_TestFlags10_ThunkD(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* tail-style thunk: the callee result stays in r3 */
    guest_call(ctx, PSO3_GameData_TestFlags10, self, GAMEDATA_FLAG_80);   /* PSO3_GameData_TestFlags10(self, 0x80) */
    port_frame_leave(ctx, 0x10);
}

/** 80163D18 PSO3_GameData_TestFlags10_ThunkC (9 instructions). Thunk: GameData_TestFlags10(r3 passed through, 0x40); returns its result. */
void port_GameData_TestFlags10_ThunkC(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* tail-style thunk: the callee result stays in r3 */
    guest_call(ctx, PSO3_GameData_TestFlags10, self, GAMEDATA_FLAG_40);
    port_frame_leave(ctx, 0x10);
}

/** 80163D3C PSO3_GameData_TestFlags10_ThunkB (9 instructions). Tests the game-data flag mask 0x20: tail-style call of TestFlags10(self, 0x20), returns its result. */
void port_GameData_TestFlags10_ThunkB(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[4] = GAMEDATA_FLAG_20;
    /* tail-style thunk: the callee result stays in r3 */
    guest_call(ctx, PSO3_GameData_TestFlags10, self, GAMEDATA_FLAG_20);
    port_frame_leave(ctx, 0x10);
}

/** 80163D60 PSO3_GameData_TestFlags10_ThunkA (9 instructions). Thunk: calls PSO3_GameData_TestFlags10(r3, 0x10), i.e. tests flag bit 0x10 of the current game data. Returns the callee's r3. */
void port_GameData_TestFlags10_ThunkA(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* tail-style thunk: the callee result stays in r3 */
    guest_call(ctx, PSO3_GameData_TestFlags10, self, GAMEDATA_FLAG_10);
    port_frame_leave(ctx, 0x10);
}

/** 8019F670 PSO3_TAdChrSelPlyPlateGC_FindFreeSlotOrCell (122 instructions). For each of the 4 plate slots that is in use,
 *  marks it, computes its screen rectangle from the grid cell (row/column from DivMod4) and clears the grid cell; then
 *  picks the first free plate slot (stored at r13-0x4d70) and the first free cell (stored in the plate object). */
void port_TAdChrSelPlyPlateGC_FindFreeSlotOrCell(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    const u32 k_consts = PLATE_CONSTS;    /* lis -0x7fbf; addi 0x2218 : float constants */
    const u32 k_bias = PLATE_INT_MAGIC;   /* lis -0x7fbf; addi 0x2238 : int-to-float magic double */
    const u32 k_used = PLATE_SLOT_USED;   /* lis -0x7fba; addi 0x6bd0 : per-slot "in use" words */
    const u32 k_grid = PLATE_GRID;        /* lis -0x7fba; addi 0x6b58 : grid map (rows of 0x14 bytes) */
    /* the original keeps self / the constants / three loop counters in r29 / r31 / r30, r28, r27 */
    ctx->gpr[29] = self;
    ctx->gpr[31] = k_consts;
    ctx->gpr[30] = 0;
    ctx->gpr[28] = 0;
    ctx->gpr[27] = 0;
    do {
        const u32 slot = ctx->gpr[30];
        ctx->gpr[3] = slot;
        if (guest_call(ctx, PSO3_Table80466b38_IsNotMinusOne, slot)) {
            g_w32(ctx, k_used + ctx->gpr[27], 1);
            guest_call(ctx, PSO3_TableScale_DivMod4, slot, sp + PLATE_STK_QUO, sp + PLATE_STK_REM);
            /* the slot's grid cell: column = slot % 4, row = slot / 4 */
            const u32 rem = g_u32(ctx, sp + PLATE_STK_REM);          /* column index  A */
            const u32 quo = g_u32(ctx, sp + PLATE_STK_QUO);       /* row index     B */
            const u32 cell = rem * 0x60 + (quo << 5);    /* offset of the cell record inside the plate object */
            const u32 magic = slot ^ 0x80000000u;
            const u32 rec = self + ctx->gpr[28];         /* the slot's rectangle record */
            g_w32(ctx, sp + PLATE_STK_MAGIC_A + 4, magic);
            set_fpr(ctx, 4, g_f32(ctx, k_consts + 4));
            set_fpr(ctx, 0, g_f32(ctx, self + cell + PLATE_CELL_A));
            g_w32(ctx, sp + PLATE_STK_MAGIC_A, 0x43300000u);   /* hi word of the f64 magic 2^52 */
            write_f32(ctx, rec + PLATE_SLOT_RECT0, ctx->fpr[0]);
            set_fpr(ctx, 5, read_f64(ctx, k_bias));
            g_w32(ctx, sp + PLATE_STK_MAGIC_B + 4, magic);
            set_fpr(ctx, 0, read_f64(ctx, sp + PLATE_STK_MAGIC_A));
            set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[5]));
            set_fpr(ctx, 3, g_f32(ctx, F32_1_256));
            g_w32(ctx, sp + PLATE_STK_MAGIC_B, 0x43300000u);
            set_fpr(ctx, 1, (float)(ctx->fpr[0] * ctx->fpr[4]));
            set_fpr(ctx, 2, g_f32(ctx, self + cell + PLATE_CELL_C));
            write_f32(ctx, rec + PLATE_SLOT_RECT2, ctx->fpr[2]);
            set_fpr(ctx, 0, read_f64(ctx, sp + PLATE_STK_MAGIC_B));
            set_fpr(ctx, 2, (float)(ctx->fpr[1] * ctx->fpr[3]));
            set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[5]));
            set_fpr(ctx, 1, g_f32(ctx, k_consts));
            set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[3]));
            fmadds_to_fpr(ctx, 0, 0, 4, 4);                      /* f0 = f0 * f4 + f4 */
            set_fpr(ctx, 4, g_f32(ctx, F32_ZERO_51CC));
            set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[3]));
            set_fpr(ctx, 3, g_f32(ctx, self + cell + PLATE_CELL_B));
            write_f32(ctx, rec + PLATE_SLOT_RECT1, ctx->fpr[3]);
            set_fpr(ctx, 3, g_f32(ctx, self + cell + PLATE_CELL_D));
            write_f32(ctx, rec + PLATE_SLOT_RECT3, ctx->fpr[3]);
            write_f32(ctx, rec + PLATE_SLOT_RECT4, ctx->fpr[4]);
            write_f32(ctx, rec + PLATE_SLOT_RECT5, ctx->fpr[2]);
            write_f32(ctx, rec + PLATE_SLOT_RECT6, ctx->fpr[1]);
            write_f32(ctx, rec + PLATE_SLOT_RECT7, ctx->fpr[0]);
            g_w32(ctx, k_grid + (rem + 1) * 0x14 + ((quo + 1) << 2), 0xFFFFFFFFu);   /* grid cell taken */
        }
        ctx->gpr[30]++;
        ctx->gpr[27] += 4;
        ctx->gpr[28] += 0x60;
    } while (ctx->gpr[30] < 4);
    /* pick the first free plate slot and the first free grid cell and remember them in the plate */
    g_w32(ctx, PLATE_FIRST_FREE_SLOT, guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_FindFirstFreePlateSlot, self));
    guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_FindFirstFreeCell, self, sp + PLATE_STK_FREE_COL);
    g_w32(ctx, self + PLATE_SEL_COL, g_u32(ctx, sp + PLATE_STK_FREE_ROW) - 1);
    const u32 base = self + g_u32(ctx, PLATE_FIRST_FREE_SLOT) * 0xC + (g_u32(ctx, self + PLATE_SEL_COL) << 2);
    g_w32(ctx, base + PLATE_CELLS, g_u32(ctx, sp + PLATE_STK_FREE_COL) - 1);
    ctx->gpr[3] = base;
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 8019FCFC PSO3_TAdChrSelPlyPlateGC_Dtor (28 instructions). Destructor: sets the vtable, clears the global instance pointer (r13-0x4D64), runs TObject_Dtor, frees the object when flag (s16) > 0. Returns self. */
void port_TAdChrSelPlyPlateGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, PLATE_VTABLE /* lis -0x7fba; addi 0x6c00 */);
        if (g_u32(ctx, PLATE_INSTANCE)) g_w32(ctx, PLATE_INSTANCE, 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8019FD6C PSO3_TAdChrSelPlyPlateGC_Ctor (83 instructions). Constructs the character-select plate object: base object
 *  ctor, vtable, plate globals, zeroed slot/cell tables, grid map reset and the plate animation controller. Returns self. */
void port_TAdChrSelPlyPlateGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r26 = ctx->gpr[26];
    const u32 saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    const u32 k_tab = G_CHRSEL_SLOTS_A;        /* lis -0x7fba; addi 0x6b38 */
    ctx->gpr[31] = self;
    ctx->gpr[26] = arg5;
    ctx->gpr[27] = k_tab;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);
    g_w32(ctx, self + OBJ_VTABLE, k_tab + 0xC8);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TADCHRSELPLYPLATEGC));
    g_w32(ctx, G_CHRSEL_PLATE_TEXLIST_UI, guest_call(ctx, PSO3_Global_Get4e18));
    g_w32(ctx, G_CHRSEL_PLATE_TEXLIST_PLATE, guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_GetPlateInstance));
    g_w32(ctx, G_PLATE_MODE_ADDR, 0);
    guest_call(ctx, PSO3_Vec2_Copy_8002AE98, self + PLATE_POS, arg5);
    g_w32(ctx, self + PLATE_FRAME_COUNTER, 0xFFFFFFFFu);
    g_w32(ctx, self + 0x4E8, 0);
    g_w32(ctx, G_STATE_VALUE, 0);
    g_w32(ctx, PLATE_FIRST_FREE_SLOT, 0);
    g_w32(ctx, self + PLATE_SEL_COL, 0);
    g_w32(ctx, self + 0x4F0, 0);
    g_w32(ctx, self + 0x4F4, 0);
    g_w32(ctx, self + PLATE_LOCKED, 0);
    g_w32(ctx, self + PLATE_UNLOCK_REQ, 0);
    g_w32(ctx, self + PLATE_COUNT, g_u32(ctx, PLATE_FIRST_FREE_SLOT));
    g_w32(ctx, self + PLATE_PAD0_ACTIVE, 1);
    guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_LayoutSlotQuads, self);
    set_fpr(ctx, 0, g_f32(ctx, F32_ZERO_51CC));
    /* zero the per-slot selection tables and the global slot arrays */
    for (u32 i = 0; i < 4; i++) {
        for (u32 j = 0; j < 3; j++) {                       /* 3 columns of this row */
            const u32 off = j * 4, row = i * 0xC;
            g_w32(ctx, self + off + PLATE_COLORS + row, 0);
            g_w32(ctx, self + off + PLATE_CHANNELS + row, 0);
            g_w32(ctx, self + off + PLATE_SEL_WORDS + row, 0);
            g_w32(ctx, self + off + PLATE_CELLS + row, 0);
            g_w32(ctx, self + off + PLATE_ACTIVE_CELLS, 0);
        }
        g_w32(ctx, k_tab + 0x98 + i * 4, 0);
        write_f32(ctx, k_tab + 0xA8 + i * 4, ctx->fpr[0]);
    }
    guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_ResetGridMap);
    guest_call(ctx, PSO3_TAdPlyPltAnimCtrlGC_Create, g_u32(ctx, G_PARTICLE_PARENT_ALT));
    ctx->gpr[3] = self;
    ctx->gpr[26] = saved_r26;
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8019FEC8 PSO3_TAdChrSelPlyPlateGC_Create (26 instructions). Singleton factory: if the instance pointer at r13-0x4D64 is
 *  empty, allocate 0x538 bytes, construct the plate (arg3, arg4) and store it there. Returns the new instance, or 0 if one
 *  already exists. */
void port_TAdChrSelPlyPlateGC_Create(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    if (g_u32(ctx, PLATE_INSTANCE) != 0) {
        ctx->gpr[3] = 0;
    } else {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x538);
        if (obj) obj = guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_Ctor, obj, arg3, arg4);
        g_w32(ctx, PLATE_INSTANCE, obj);
        ctx->gpr[0] = obj;
        ctx->gpr[3] = obj;
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801CAA64 PSO3_TAdChrMoveEffectGC_Dtor (28 instructions). Destructor: sets the vtable, clears the global instance pointer, runs the TObject destructor and frees the object when arg4 (s16) > 0. Returns self. */
void port_TAdChrMoveEffectGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        ctx->gpr[3] = 0x80470000u;                                  /* lis -0x7fb9 */
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdChrMoveEffectGC);   /* vtable */
        if (g_u32(ctx, MOVEEFFECT_INSTANCE) != 0) g_w32(ctx, MOVEEFFECT_INSTANCE, 0);       /* global instance pointer */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);                      /* PSO3_TObject_Dtor(self, 0) */
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);     /* PSO3_Heap_Free(self) */
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801CAAD4 PSO3_TAdChrMoveEffectGC_Ctor (19 instructions). Base TObject ctor, then vtable (0x8046A948) at +0x18, the
 *  global at r13-0x7230 into +0, and +0x20 = 0. Returns self. */
void port_TAdChrMoveEffectGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdChrMoveEffectGC);
    g_w32(ctx, self, g_u32(ctx, G_CLASSDESC_TADCHRMOVEEFFECTGC));
    g_w32(ctx, self + MFX_ACTIVE, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801CAB20 PSO3_TAdChrMoveEffectGC_Create (22 instructions). Creates the singleton (r13-0x4A00) once: Heap_Alloc(0x3A4) + Ctor(obj, arg). Returns the singleton pointer. */
void port_TAdChrMoveEffectGC_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = arg;
    if (g_u32(ctx, MOVEEFFECT_INSTANCE) == 0) {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x3A4);
        if (obj) obj = guest_call(ctx, PSO3_TAdChrMoveEffectGC_Ctor, obj, arg);
        g_w32(ctx, MOVEEFFECT_INSTANCE, obj);
    }
    ctx->gpr[3] = g_u32(ctx, MOVEEFFECT_INSTANCE);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801D26E0 PSO3_TAdPlyPltAnimCtrlGC_Create (22 instructions). Lazily creates the singleton (0x2C bytes) and returns it. */
void port_TAdPlyPltAnimCtrlGC_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (g_u32(ctx, ANIMCTRL_INSTANCE) == 0) {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x2C);
        if (obj) obj = guest_call(ctx, PSO3_TAdPlyPltAnimCtrlGC_Ctor, obj, self);   /* Ctor(obj, self) */
        g_w32(ctx, ANIMCTRL_INSTANCE, obj);
    }
    ctx->gpr[3] = g_u32(ctx, ANIMCTRL_INSTANCE);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801D94EC PSO3_TCryptBase_Dtor (18 instructions). Destructor: sets the vtable; frees the object (SysFree) when flag (s16) > 0. Returns self. */
void port_TCryptBase_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if (self) {
        /* reset the vtable to the base class, then free the object when the delete flag is positive */
        g_w32(ctx, self, CRYPT_BASE_VTABLE);
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self, flag, 0x80470000u);
    }
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801D975C PSO3_TV3Crypt_Dtor (30 instructions). Resets the vtable and clears the crypt state, runs the base dtor, frees if flagged. */
void port_TV3Crypt_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        /* reset the vtable, wipe the cipher state and its two trailing fields */
        g_w32(ctx, self, CRYPT_V3_VTABLE);
        guest_call(ctx, SDK_memset, self + CRYPT_STATE, 0, CRYPT_STATE_SIZE);
        g_w32(ctx, self + CRYPT_CURSOR19, 0);
        g_w32(ctx, self + CRYPT_END19, 0);
        /* run the base-class destructor (without freeing), then free here if flagged */
        guest_call(ctx, PSO3_TCryptBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801F76EC FUN_801f76ec (21 instructions). Clears two globals and a 64-byte table at 0x804D66A0, then a third global. */
void port_h127_801F76EC(CPUState* ctx) {
    const u32 table = 0x804D66A0u;      /* lis -0x7fb3; addi 0x66a0: 64-byte table, zero-initialised data */
    /* clear the two globals in front of the table */
    g_w32(ctx, G_TCFIGURE_CANADIN_MODEL, 0);
    g_w32(ctx, SMALL_DATA(-0x4864), 0);
    /* clear the table */
    for (u32 i = 0; i < 4; i++) {       /* four rows of 16 bytes, cleared word by word */
        g_w32(ctx, table + 0x00 + i * 4, 0);
        g_w32(ctx, table + 0x10 + i * 4, 0);
        g_w32(ctx, table + 0x20 + i * 4, 0);
        g_w32(ctx, table + 0x30 + i * 4, 0);
    }
    /* then the global behind it */
    g_w32(ctx, G_NJ_VIEWXF_COUNTER, 0);
    ctx->gpr[3] = 16;                   /* the loop's final r3 (index register) */
}

/** 801FD154 FUN_801fd154 (29 instructions). Clears two globals and a 0x90-byte table at 0x804D6930 (two passes of 6 words per row). */
void port_h127_801FD154(CPUState* ctx) {
    const u32 table = 0x804D6930u;      /* lis -0x7fb3; addi 0x6930: 0x90-byte table, zero-initialised data */
    /* clear the two globals in front of the table */
    g_w32(ctx, G_TCFIGURE_DIMEDIAN_MODEL, 0);
    g_w32(ctx, SMALL_DATA(-0x4744), 0);
    /* first pass: the rows at +0x00, +0x18, +0x60, +0x78 */
    for (u32 i = 0; i < 6; i++) {
        g_w32(ctx, table + 0x00 + i * 4, 0);
        g_w32(ctx, table + 0x18 + i * 4, 0);
        g_w32(ctx, table + 0x60 + i * 4, 0);
        g_w32(ctx, table + 0x78 + i * 4, 0);
    }
    /* second pass: the rows at +0x30 and +0x48 */
    for (u32 i = 0; i < 6; i++) {
        g_w32(ctx, table + 0x30 + i * 4, 0);
        g_w32(ctx, table + 0x48 + i * 4, 0);
    }
    ctx->gpr[3] = 24;                   /* the second loop's final r3 */
}

/** 80205CC0 PSO3_TCFigureShark_Create (20 instructions). Allocates 0x54C bytes and constructs the shark figure with
 *  (arg3, arg4); returns the object, or 0 if the allocation failed. */
void port_TCFigureShark_Create(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    /* allocate and construct; a failed allocation returns 0 */
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, SHARK_SIZE);
    if (obj) obj = guest_call(ctx, PSO3_TCFigureShark_Ctor, obj, arg3, arg4);
    ctx->gpr[0] = obj;
    ctx->gpr[3] = obj;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TCFigureShark fields (named in readability round 3). */
enum {
    SHARK_MODEL_BIND_TABLE = 0x434,   /* word of the shared TBinModel: bind table */
};

/** 802062A4 PSO3_TCFigureShark_InitModel (39 instructions). Sets motion fields (D8 = 0x804723D4, DC = model data), resets motion to 0, then copies two words of the model record of this shark's type (table 0x804D6AE0, index at +0x540) into +0x34 and +0xFC. */
void port_TCFigureShark_InitModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* motion data and model data */
    guest_call(ctx, PSO3_TObjMotion_Set_D8, self, SHARK_MOTION_D8);
    const u32 model = g_u32(ctx, g_u32(ctx, G_SHARK_SHARED_MODEL) + SHARK_MODEL_BIND_TABLE);   /* word +0x434 of the object in the global at r13-0x45D0 */
    guest_call(ctx, PSO3_TObjMotion_Set_DC, self, model);
    /* reset the motion to id 0 */
    g_w16(ctx, self + SHARK_MOTION_ID, 0);
    guest_call(ctx, PSO3_TObjMotion_SetMotionImmediate, self, (u32)g_s16(ctx, self + SHARK_MOTION_ID));
    guest_call(ctx, PSO3_TObjMotion_Set16_B8, self, (u32)g_s16(ctx, self + SHARK_MOTION_ID));
    /* copy two words of the model record of this shark type */
    const u32 table = SHARK_MODEL_TABLE; /* lis -0x7fb3; addi 0x6ae0 */
    u32 rec = g_u32(ctx, table + g_u32(ctx, self + SHARK_TYPE) * 4);
    rec = g_u32(ctx, rec + SHARK_REC_MODEL);
    g_w32(ctx, self + SHARK_MODEL_A, g_u32(ctx, rec + 8));
    rec = g_u32(ctx, table + g_u32(ctx, self + SHARK_TYPE) * 4);
    rec = g_u32(ctx, rec + SHARK_REC_MODEL);
    g_w32(ctx, self + SHARK_MODEL_B, g_u32(ctx, rec + 0xC));
    ctx->gpr[3] = rec;
    ctx->gpr[4] = table;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8020657C PSO3_TCFigureShark_Ctor (111 instructions). Constructs the shark figure: base ctor, vtable, fields, then picks shark type 0..5 and trail colour from the card id (s16 at card slot +0xD8+6: 0x62/0x63/0x1D1/0x1D2/0x1D3, else 0), counts the instance and creates two attack traces. Returns self. */
void port_TCFigureShark_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* base constructor, then the shark vtable and fields */
    guest_call(ctx, PSO3_TCFigureCreatureBase_Ctor, self, arg4, arg5);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCFigureShark);
    const double f0 = g_f32(ctx, F32_ZERO_44EC);
    set_fpr(ctx, 0, f0);
    g_w32(ctx, self, g_u32(ctx, G_VTABLE_PTR_TCFIGURE_SHARK));
    g_w16(ctx, self + FIG_EXTENT_A, 0x12);
    g_w16(ctx, self + FIG_EXTENT_B, 0x28);
    g_w32(ctx, self + SHARK_WORD_538, 0x0D);
    write_f32(ctx, self + SHARK_FLOAT_53C, f0);
    g_w16(ctx, self + FIG_REACH, 0x14);
    g_w32(ctx, self + SHARK_TRACE_A, 0);
    g_w32(ctx, self + SHARK_TRACE_B, 0);
    /* pick the shark type, trail colour and parameter from the card id of the creature's card slot */
    const u32 slot = guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC, self, 0xFFFFFFFFu);
    const u32 sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, slot);
    const s32 card = g_s16(ctx, sub + 6);
    u32 type, color, param;
    switch (card) {
        case 0x1D1: type = 3; color = SHARK_COLOR_TYPE0; param = 0x10; break; /* lis -0x100; addi 0xff */
        case 0x1D2: type = 4; color = SHARK_COLOR_TYPE1; param = 0x11; break; /* lis -1 */
        case 0x1D3: type = 5; color = SHARK_COLOR_TYPE2; param = 0x12; break; /* li -0x100 */
        case 0x63:  type = 2; color = SHARK_COLOR_TYPE2; param = 0x12; break;
        case 0x62:  type = 1; color = SHARK_COLOR_TYPE1; param = 0x11; break;
        default:    type = 0; color = SHARK_COLOR_TYPE0; param = 0x10; break;
    }
    /* store the type; count this instance (global total and per type) */
    g_w32(ctx, self + SHARK_TYPE, type);
    ctx->gpr[30] = color;
    guest_call(ctx, PSO3_TCFigureCreatureBase_Set_1EC, self, param);
    g_w32(ctx, G_GLOBAL_SHARK_45CC, g_u32(ctx, G_GLOBAL_SHARK_45CC) + 1);
    const u32 counter = SHARK_TYPE_COUNTERS /* lis -0x7fb3; addi 0x6af8 */ + g_u32(ctx, self + SHARK_TYPE) * 4;
    g_w32(ctx, counter, g_u32(ctx, counter) + 1);
    /* create the two attack traces */
    g_w32(ctx, self + SHARK_TRACE_A, guest_call(ctx, PSO3_TAttackTrace8_New, SHARK_TRACE_PARAM /* lis -0x5fd0; addi 0x3030 */, color));
    g_w32(ctx, self + SHARK_TRACE_B, guest_call(ctx, PSO3_TAttackTrace8_New, SHARK_TRACE_PARAM, color));
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022EA50 PSO3_ByteSwap16At2And16Alt17_Send (13 instructions). Byte-swaps the packet fields, then sends it. */
void port_ByteSwap16At2And16Alt17_Send(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16At2And16Alt17, self);
    guest_call(ctx, PSO3_Packet_Send, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8026B33C PSO3_SysFreeIfNotNullViaThunk6 (13 instructions). Frees the block held in the global at -0x42e8(r13) (if any) and clears the global. */
void port_SysFreeIfNotNullViaThunk6(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 block = g_u32(ctx, G_WEIGHT_LIST_HEAD);
    ctx->gpr[3] = block;
    if (block != 0) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, block);
        g_w32(ctx, G_WEIGHT_LIST_HEAD, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8026C508 PSO3_TAIManager_Dtor (29 instructions). Destructor: resets the vtable, clears the global instance pointer,
 *  frees the thunk-6 buffer, runs the base dtor and frees the object when the delete flag (arg4 > 0) is set. Returns self. */
void port_TAIManager_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self) {
        /* reset the vtable, drop the global instance, free the thunk-6 buffer, run the base dtor */
        g_w32(ctx, self + OBJ_VTABLE, G_WEIGHT_HANDLE_VTBL);        /* lis -0x7fb8; addi -0x1ea8 */
        if (g_u32(ctx, G_WEIGHT_HANDLE_SET)) g_w32(ctx, G_WEIGHT_HANDLE_SET, 0);
        guest_call(ctx, PSO3_SysFreeIfNotNullViaThunk6);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        /* delete flag set: free the object itself */
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8026C660 PSO3_Object_FreeAndMarkForDelete_Thunk (20 instructions). Frees the object pools, then destroys the global
 *  instance (virtual dtor slot 2 with flag 1) and clears its pointer. */
void port_Object_FreeAndMarkForDelete_Thunk(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Object_FreeAndMarkForDelete);
    guest_call(ctx, PSO3_UIObject_MarkForDeleteViaThunk22);
    const u32 inst = g_u32(ctx, G_WEIGHT_HANDLE_SET);
    ctx->gpr[3] = inst;
    if (inst) {
        const u32 method = g_u32(ctx, g_u32(ctx, inst + OBJ_VTABLE) + 8);
        ctx->gpr[4] = 1;
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, inst, 1);
        g_w32(ctx, G_WEIGHT_HANDLE_SET, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8029A6EC PSO3_Net_SendToPlayerOrLoopbackThunk2 (28 instructions). Maps arg4 (0,1,2,3) to a packet kind (3,4,5,6) and
 *  calls SendToPlayerOrLoopbackThunk(arg3, kind); any other arg4 sends nothing (r3 stays arg3). */
void port_Net_SendToPlayerOrLoopbackThunk2_h127(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3];
    const s32 mode = (s32)ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* arg4 0..3 -> packet kind 3..6; anything else sends nothing */
    if (mode >= 0 && mode <= 3) {
        ctx->gpr[4] = (u32)(mode + NETSEND_KIND_BASE);
        guest_call(ctx, PSO3_Net_SendToPlayerOrLoopbackThunk, arg3, (u32)(mode + NETSEND_KIND_BASE));         /* host effect: network send */
    }
    port_frame_leave(ctx, 0x10);
}

/** 8029AAA8 PSO3_Net_SendToPlayerOrLoopbackThunk (23 instructions). Builds a 0xBA record (byte at +4 of the record = arg4 as u16 at +0xC) and sends it when the scene is not scene 15. */
void port_Net_SendToPlayerOrLoopbackThunk_h127(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    /* build an empty 0xBA record on the stack */
    guest_call(ctx, PSO3_Record_InitKindBA, sp + NETSEND_STK_RECORD);                       /* PSO3_Record_InitKindBA(record) */
    if (guest_call(ctx, PSO3_Scene_IsOnlineOrOffline) == 0) {
        /* fill in the kind and send it to the owner of the trade list */
        g_w16(ctx, sp + NETSEND_STK_KIND, arg4 & 0xFF);
        const u32 owner = guest_call(ctx, PSO3_CardTradeList_GetOwnerGameData_ThunkA, arg3);   /* GetOwnerGameData_ThunkA */
        guest_call(ctx, PSO3_Net_SendToPlayerOrLoopback_Thunk2, sp + NETSEND_STK_RECORD, owner);            /* Net_SendToPlayerOrLoopback_Thunk2 */
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8029E91C PSO3_Object_ProcessSub40 (12 instructions). If the sub-object at +0x40 exists, calls SetField8cAndTimer(sub, (s16)arg4). */
void port_Object_ProcessSub40(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    const u32 sub = g_u32(ctx, self + TRADECTRL_PARTNER_WINDOW);
    ctx->gpr[3] = sub;
    if (sub) {
        ctx->gpr[4] = (u32)(s32)(s16)arg4;
        guest_call(ctx, PSO3_Object_SetField8cAndTimer, sub, ctx->gpr[4]);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8029E94C PSO3_Object_ProcessSub3c (12 instructions). If the sub-object at +0x3C exists, calls SetField8cAndTimer(sub, (s16)arg). Returns the sub-object pointer (callee r3). */
void port_Object_ProcessSub3c(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 sub = g_u32(ctx, self + TRADECTRL_MY_WINDOW);
    ctx->gpr[3] = sub;
    if (sub) guest_call(ctx, PSO3_Object_SetField8cAndTimer, sub, (u32)(s32)(s16)arg);
    port_frame_leave(ctx, 0x10);
}

/** 8029EA74 PSO3_TWindowTradeCtrl_CreateCardHelp (32 instructions). Unless the flag at r13-0x440C is 1, allocate the
 *  0x34-byte card-help window (position from UiLayout_GetWidgetPos(2), parent = arg3, arg3+0x24), run the nop hook on it
 *  and set the parent's halfword +0x1E to -1. Returns the window (0 if the flag is set). */
void port_TWindowTradeCtrl_CreateCardHelp(CPUState* ctx) {
    const u32 parent = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = parent;
    /* nothing to create when the story-mode word is 1 */
    if (g_s32(ctx, G_STORY_MODE_WORD_EZ) == 1) {
        ctx->gpr[3] = 0;
    } else {
        /* allocate and construct the help window at the widget position */
        u32 win = guest_call(ctx, PSO3_Heap_Alloc_80134514, TRADECTRL_HELP_SIZE);
        ctx->gpr[31] = win;
        if (win) {
            const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, UIWIDGET_CARD_HELP);
            const u32 extra = g_u32(ctx, parent + TRADECTRL_OWNER);
            win = guest_call(ctx, PSO3_TWindowHelpCard_Ctor, win, parent, pos, extra);
            ctx->gpr[31] = win;
        }
        /* nop hook, then mark the parent as having its help window */
        guest_call(ctx, PSO3_TWindowTradeCtrl_Nop_2a00d0, win);
        g_w16(ctx, parent + TRADECTRL_HELP_STATE, 0xFFFF);
        ctx->gpr[3] = win;
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029EE4C PSO3_TWindowTradeCtrl_ShowMessage (24 instructions). Creates a YesNo message window from this->+0x24, makes sure it has its single-item menu (text arg, widget pos 0x66, float constant), frees its two sub-windows. Returns the window. */
void port_TWindowTradeCtrl_ShowMessage(CPUState* ctx) {
    const u32 self = ctx->gpr[3], text = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = text;
    /* create the yes/no message window */
    const u32 win = guest_call(ctx, PSO3_TWindowMessageYesNo_Create, self, g_u32(ctx, self + TRADECTRL_OWNER));
    ctx->gpr[31] = win;
    /* give it a single-item menu with the text, at the message widget position */
    const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, UIWIDGET_MESSAGE);
    set_fpr(ctx, 1, g_f32(ctx, F32_282_0));
    guest_call(ctx, PSO3_TWindowSub_EnsureSingleItemMenu, win, text, pos);
    /* free its two sub-windows */
    guest_call(ctx, PSO3_Object_FreeTwo, win);
    ctx->gpr[3] = win;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802A96D8 PSO3_TCCMenuSeqBase_ApplyPlayerSlotFlags (132 instructions). Applies a menu-sequence record (arg3: +8 kind,
 *  +9 sub-kind, +0xA player, +0xB state; all signed bytes) after validating it. Kind 0 (only when the local-index check,
 *  state 5 and the field-34 tests allow) sends the record as a 0x10-byte packet (type 0x31, size 4, flag byte 1); kind 1
 *  sets slot flags (sub 0: player |4, sub 1: player 0x10, sub 2: all four players 0x10) and, if the owner object looked up
 *  in the table at 0x804F25D0 exists, calls SetState on it with +0xB; sub 3 only the SetState. */
void port_TCCMenuSeqBase_ApplyPlayerSlotFlags(CPUState* ctx) {
    const u32 rec = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = rec;
    guest_call(ctx, PSO3_ByteSwap16At2_Thunk50, rec);
    /* the owner object of this record's slot */
    const s32 slot = g_s8(ctx, rec + MENUREC_SLOT);
    u32 owner = g_u32(ctx, MENUSEQ_OWNER_TABLE /* lis -0x7fb1; addi 0x25d0 */ + (u32)(slot * 4));
    ctx->gpr[30] = owner;
    /* validate the record; any failed check leaves without doing anything */
    do {
        if (guest_call(ctx, PSO3_Record_ValidateRangesAlt, rec) == 0) break;
        if (guest_call(ctx, PSO3_RuleFlags_Test_Thunk3, rec) == 0) break;
        const s32 kind = g_s8(ctx, rec + MENUREC_KIND);
        if (kind == MENUREC_KIND_SEND) {
            if (guest_call(ctx, PSO3_Battle_IsLocalIdxEq5BAC) == 0) break;
            if (guest_call(ctx, PSO3_State_CompareCurrent, 5) != 0) {
                owner = guest_call(ctx, PSO3_Table_GetPointer, 5);
                ctx->gpr[30] = owner;
                if (guest_call(ctx, PSO3_Field34_Equals, owner, 0xA) != 0) break;
                if (guest_call(ctx, PSO3_Field34_Equals, owner, 0xB) != 0) break;
                if (guest_call(ctx, PSO3_Field34_Equals, owner, 0xF) != 0) break;
            }
            /* kind 0: copy the record into a 0x10-byte packet and send it */
            guest_call(ctx, PSO3_GetGlobalByte6CC8_ThunkC, sp + MENUSEQ_STK_PACKET);
            guest_call(ctx, SDK_memmove, sp + MENUSEQ_STK_PACKET, rec, 0x10);
            g_w8(ctx, sp + MENUSEQ_STK_PACKET_FLAG, 1);
            guest_call(ctx, PSO3_Net_SendPacketTraced_Thunk2, sp + MENUSEQ_STK_PACKET);                    /* PSO3_Net_SendPacketTraced_Thunk2: host effect, network send */
        } else if (kind == MENUREC_KIND_SLOT_FLAGS) {
            /* kind 1: set the slot flags, then the owner state */
            const s32 localPlayer = (s16)guest_call(ctx, PSO3_Battle_GetLocalPlayerIndex);
            ctx->gpr[29] = (u32)localPlayer;
            const s32 sub = g_s8(ctx, rec + MENUREC_SUB);
            if (sub == MENUREC_SUB_FLAG_A || sub == MENUREC_SUB_FLAG_B) {
                const s32 player = g_s8(ctx, rec + MENUREC_PLAYER);
                guest_call(ctx, PSO3_TCCMenuSeqBase_SetPlayerSlotFlags, (u32)player, sub == MENUREC_SUB_FLAG_A ? MENUSEQ_FLAG_A : MENUSEQ_FLAG_B);
                if (g_s8(ctx, rec + MENUREC_PLAYER) == localPlayer && owner != 0)
                    guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, owner, (u32)g_s8(ctx, rec + MENUREC_STATE));
            } else if (sub == MENUREC_SUB_ALL_B) {
                for (u32 i = 0; i < 4; i++) {
                    ctx->gpr[29] = i;
                    guest_call(ctx, PSO3_TCCMenuSeqBase_SetPlayerSlotFlags, i, MENUSEQ_FLAG_B);
                }
                ctx->gpr[29] = 4;
                if (owner != 0) guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, owner, (u32)g_s8(ctx, rec + MENUREC_STATE));
            } else if (sub == MENUREC_SUB_STATE_ONLY) {
                if (owner != 0) guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, owner, (u32)g_s8(ctx, rec + MENUREC_STATE));
            }
        }
    } while (0);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 802AAF60 PSO3_GetGlobalByte6CC8_ThunkC (16 instructions). Initialises a record (via PSO3_GetGlobalByte6CC8) and stamps +4 = 0x31, +1 = 4. Returns the record. */
void port_GetGlobalByte6CC8_ThunkC(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_GetGlobalByte6CC8, self);
    g_w8(ctx, self + 4, 0x31);
    g_w8(ctx, self + 1, 4);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802AFDC4 PSO3_AdSelectMenu_HandleAddPlayer (113 instructions). Add-player state of the multi-player character select menu. */
void port_AdSelectMenu_HandleAddPlayer(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCCAdObjChrPlayer_SetPoseByMode_Thunk, g_u32(ctx, self + MPCS_STATUS_PANEL), 0);   /* SetPoseByMode_Thunk */
    if (guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_MAIN /* lis -0x7fb6; addi 0x2ac8; addi 0x20 */, 2) != 0
        && guest_call(ctx, PSO3_Global_Get4d08) == 0
        && (s32)guest_call(ctx, PSO3_Pad_CountAssigned) < 1) {
        guest_call(ctx, PSO3_SE_Play_80130608, 0x51426u /* lis 5; addi 0x1426 */, 0, 0, 0);
        g_w32(ctx, self + MPCS_STATE, 0x1B);
    } else if (guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, g_u32(ctx, self + MPCS_A_SLOT)) == 1) {
        guest_call(ctx, PSO3_ChrSelPlate_ResetSlots);   /* ResetSlots */
        guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_ReleaseAllSlots);   /* ReleaseAllSlots */
        g_w32(ctx, self + MPCS_STATE, 0);
    } else {
        const u32 tabA = G_CHRSEL_SLOT_POS_TABLE;   /* lis -0x7fbe; addi -0xb58 */
        const u32 tabB = 0x8041F4C8u;   /* lis -0x7fbe; addi -0xb38 */
        guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_ResetSelections, g_u32(ctx, self + MPCS_PLATE));   /* ResetSelections */
        guest_call(ctx, PSO3_AdSelectMenu_AddPlayerButton, g_u32(ctx, self + MPCS_PLATE), tabA + 0x00, 0);
        guest_call(ctx, PSO3_AdSelectMenu_AddPlayerButton, g_u32(ctx, self + MPCS_PLATE), tabA + 0x08, 0);
        guest_call(ctx, PSO3_AdSelectMenu_AddPlayerButton, g_u32(ctx, self + MPCS_PLATE), tabA + 0x10, 0);
        guest_call(ctx, PSO3_AdSelectMenu_AddPlayerButton, g_u32(ctx, self + MPCS_PLATE), tabA + 0x18, 0);
        guest_call(ctx, PSO3_AdSelectMenu_AddPlayerButton, g_u32(ctx, self + MPCS_PLATE), tabB + 0x00, 1);
        guest_call(ctx, PSO3_AdSelectMenu_AddPlayerButton, g_u32(ctx, self + MPCS_PLATE), tabB + 0x08, 1);
        guest_call(ctx, PSO3_AdSelectMenu_AddPlayerButton, g_u32(ctx, self + MPCS_PLATE), tabB + 0x10, 1);
        guest_call(ctx, PSO3_Object_Set4f0, g_u32(ctx, self + MPCS_PLATE), 0, 1);   /* Object_Set4f0 */
        for (u32 slot = 0; slot < 4; slot++) {
            ctx->gpr[30] = slot;
            if (guest_call(ctx, PSO3_Table80466b38_IsNotMinusOne, slot) != 0) {   /* Table80466b38_IsNotMinusOne */
                const u32 clamped = guest_call(ctx, PSO3_Table80466b38_GetClamped, slot);
                if (guest_call(ctx, PSO3_SaveSlot_IsUsed_Thunk3, clamped) == 0) {   /* SaveSlot_IsUsed_Thunk3 */
                    guest_call(ctx, PSO3_ChrSelPlate_ResetSlots);
                    guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_ReleaseAllSlots);
                }
            }
        }
        guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_FindFreeSlotOrCell, g_u32(ctx, self + MPCS_PLATE));   /* FindFreeSlotOrCell */
        const u32 elem = g_u32(ctx, self + MPCS_FILE_SELECT);
        ctx->gpr[3] = elem;
        if (elem) guest_call(ctx, PSO3_LayoutElem_SyncKind4, elem);   /* LayoutElem_SyncKind4 */
        g_w32(ctx, self + MPCS_STATE, 3);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802B0958 PSO3_TCCAdMultiPlyChrSelect_CreatePanels (97 instructions). Creates the sub-panels depending on the mode at +0x48. */
void port_TCCAdMultiPlyChrSelect_CreatePanels(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* modes 0 and 2 build the file-select layout, mode 1 the move-file layout */
    const s32 mode = g_s32(ctx, self + MPCS_MODE);
    if (mode == 0 || mode == 2) {
        g_w32(ctx, self + MPCS_FILE_SELECT, guest_call(ctx, PSO3_TCCAdAeMultiPlyFileSelect_Create, self));
        g_w32(ctx, self + MPCS_A_SLOT, guest_call(ctx, PSO3_TAdChrSelASlot_GetOrCreate, self, 1));
        g_w32(ctx, self + MPCS_STATUS_PANEL, guest_call(ctx, PSO3_AdStatusPanel_GetOrCreate, self, 1, 1, 0, 0, 0));
        guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, g_u32(ctx, self + MPCS_STATUS_PANEL));   /* UIObject_SetFlag0x10 */
    } else if (mode == 1) {
        g_w32(ctx, self + MPCS_MOVE_FILE, guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_Create));
        guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_SetSubMenuStateOne, g_u32(ctx, self + MPCS_MOVE_FILE));
        g_w8(ctx, MPCS_ACTIVE_FLAG, 0);
        g_w32(ctx, self + MPCS_A_SLOT, guest_call(ctx, PSO3_TAdChrSelASlot_GetOrCreate, self, 2));
        g_w32(ctx, self + MPCS_B_SLOT, guest_call(ctx, PSO3_TAdChrSelBSlotGC_Create, self));
        const u32 src = 0x8041F520u;   /* lis -0x7fbe; addi -0xae0 */
        g_w32(ctx, sp + 0x10, g_u32(ctx, src));
        g_w32(ctx, sp + 0x14, g_u32(ctx, src + 4));
        u32 cur = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x708);   /* Heap_Alloc */
        if (cur) cur = guest_call(ctx, PSO3_TAdSelectCurGC_Ctor, cur, self, sp + 0x10, G_CC_MULTI_PLY_CHR_SELECT_PANEL_CTOR_POS /* lis -0x7fbe; addi -0xb00 */);
        g_w32(ctx, self + MPCS_SELECT_CUR, cur);
        g_w32(ctx, self + MPCS_STATUS_PANEL, guest_call(ctx, PSO3_AdStatusPanel_GetOrCreate, self, 2, 1, 0, 0, 0));
        guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, g_u32(ctx, self + MPCS_STATUS_PANEL));
    }
    /* the plate's screen position, copied through a stack vec2 (floats from the table at 0x8041F498) */
    const u32 v0 = g_u32(ctx, G_CC_MULTI_PLY_CHR_SELECT_PANEL_ZERO_PAIR /* lis -0x7fbe; addi -0xad8 */);
    const u32 v1 = g_u32(ctx, G_CC_MULTI_PLY_CHR_SELECT_PANEL_ZERO_PAIR + 4);
    g_w32(ctx, sp + 8, v0);
    g_w32(ctx, sp + 0xC, v1);
    set_fpr(ctx, 1, g_f32(ctx, G_CC_MULTI_PLY_CHR_SELECT_PANEL_POS /* lis -0x7fbe; addi -0xb68 */));
    set_fpr(ctx, 0, g_f32(ctx, G_CC_MULTI_PLY_CHR_SELECT_PANEL_POS + 4));
    write_f32(ctx, sp + 8, ctx->fpr[1]);
    write_f32(ctx, sp + 0xC, ctx->fpr[0]);
    g_w32(ctx, self + MPCS_PLATE, guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_Create, g_u32(ctx, G_SD_TASK_PARENT_5068), sp + 8));
    guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, g_u32(ctx, self + MPCS_PLATE));
    guest_call(ctx, PSO3_TAdChrMoveEffectGC_Create, g_u32(ctx, G_PARTICLE_PARENT_ALT));
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802B0ADC PSO3_TCCAdMultiPlyChrSelect_OnSubMenuEvent (57 instructions). Handles sub-menu events: 0 releases all slots,
 *  7 and 0xD move the selection to the current valid slot (event 7 only when that save slot is unused); finally asks the
 *  menu (+0xA0) to enter state 1. */
void port_TCCAdMultiPlyChrSelect_OnSubMenuEvent(CPUState* ctx) {
    const u32 self = ctx->gpr[3], event = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    if (event == 0xD) {
        const u32 v = guest_call(ctx, PSO3_Table4_GetValidValue);
        guest_call(ctx, PSO3_TableScale_DivMod4, v, sp + 0x14, sp + 0x10);
        guest_call(ctx, PSO3_MultiPlyChrSelect_ReleaseSlot_Thunk2);
        guest_call(ctx, PSO3_Object_Set4ec, g_u32(ctx, self + MPCS_PLATE), g_u32(ctx, sp + 0x14));
        guest_call(ctx, PSO3_Table4ac_Set2D, g_u32(ctx, self + MPCS_PLATE), g_u32(ctx, sp + 0x10));
        g_w32(ctx, self + MPCS_EVENT_FLAG, 1);
    } else if (event == 7) {
        const u32 v = guest_call(ctx, PSO3_Table4_GetValidValue);
        const u32 clamped = guest_call(ctx, PSO3_Table80466b38_GetClamped, v);
        if (!guest_call(ctx, PSO3_SaveSlot_IsUsed_Thunk3, clamped)) {
            const u32 w = guest_call(ctx, PSO3_Table4_GetValidValue);
            guest_call(ctx, PSO3_TableScale_DivMod4, w, sp + 0x0C, sp + 8);
            guest_call(ctx, PSO3_MultiPlyChrSelect_ReleaseSlot_Thunk2);
            guest_call(ctx, PSO3_Object_Set4ec, g_u32(ctx, self + MPCS_PLATE), g_u32(ctx, sp + 0x0C));
            guest_call(ctx, PSO3_Table4ac_Set2D, g_u32(ctx, self + MPCS_PLATE), g_u32(ctx, sp + 8));
        }
        g_w32(ctx, self + MPCS_EVENT_FLAG, 1);
    } else if (event == 0) {
        guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_ReleaseAllSlots);
    }
    ctx->gpr[3] = g_u32(ctx, self + MPCS_FILE_SELECT);
    if (ctx->gpr[3]) guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_RequestStateOne, ctx->gpr[3]);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TCCAdMultiPlyChrSelect fields (named in readability round 3). */
enum {
    CHRSEL_SCREEN_STATE = 0x34,   /* s32 screen state, reset to -1 */
};

/** 802B0BC0 PSO3_TCCAdMultiPlyChrSelect_InitFields (56 instructions). Resets all fields; arg4 is the mode stored at +0x48. */
void port_TCCAdMultiPlyChrSelect_InitFields(CPUState* ctx) {
    const u32 self = ctx->gpr[3], mode = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = mode;
    g_w32(ctx, self + MPCS_STATE_ENTERED, 0);
    g_w32(ctx, self + 0x30, 0xFFFFFFFFu);
    g_w32(ctx, self + CHRSEL_SCREEN_STATE, 0xFFFFFFFFu);
    g_w32(ctx, self + 0x44, 2);
    g_w32(ctx, self + 0x38, 0);
    g_w32(ctx, self + 0x58, 0);
    g_w32(ctx, self + MPCS_SELECTED, guest_call(ctx, PSO3_ChrSel_ClampSelectedSlot, 0xFFFFFFFFu, mode, 0));   /* ChrSel_ClampSelectedSlot */
    g_w32(ctx, self + 0x2C, 2);
    g_w32(ctx, self + MPCS_MODE, mode);
    static const u32 zero_offs[] = { 0x74, 0x64 };
    for (int i = 0; i < 2; i++) g_w32(ctx, self + zero_offs[i], 0);
    g_w32(ctx, SMALL_DATA(-0x4180), 0);
    g_w32(ctx, self + 0x50, 0);
    g_w32(ctx, self + 0x54, 1);
    static const u32 clear_offs[] = { MPCS_A_SLOT, MPCS_STATUS_PANEL, MPCS_PLATE, 0x78, MPCS_SELECT_CUR, 0x7C, 0x80, 0x84, 0x88, MPCS_FILE_SELECT, MPCS_MOVE_FILE,
                                      0x8C, 0x90, 0x94, 0x98, 0x9C, 0x3C, MPCS_LOCKED, MPCS_EVENT_FLAG };
    for (int i = 0; i < 19; i++) g_w32(ctx, self + clear_offs[i], 0);
    const u32 state = g_u32(ctx, self + MPCS_MODE) == 1 ? 0x1D : 0;
    g_w32(ctx, self + MPCS_STATE, state);
    ctx->gpr[3] = state;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802B0CA0 PSO3_TCCAdMultiPlyChrSelect_Dtor (100 instructions). Destructor: vtable, marks the global object (r13-0x4A00) and 11 child UI objects (+0x5C,0x78,0x8C,0x90,0x94,0x98,0x9C,0x7C,0x80,0x84,0x88) for deletion (zeroing each field), clears globals r13-0x4178 / byte r13-0x4FE4, TObject_Dtor, frees when flag (s16) > 0. Returns self. */
void port_TCCAdMultiPlyChrSelect_Dtor(CPUState* ctx) {
    static const u16 fields[11] = { MPCS_PLATE, 0x78, 0x8C, 0x90, 0x94, 0x98, 0x9C, 0x7C, 0x80, 0x84, 0x88 };
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCCAdMultiPlyChrSelect);
        const u32 global = guest_call(ctx, PSO3_Global_Get4a00);
        if (global) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, global);
        for (int i = 0; i < 11; i++) {
            const u32 child = g_u32(ctx, self + fields[i]);
            if (child) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child);
                g_w32(ctx, self + fields[i], 0);
            }
        }
        if (g_u32(ctx, MPCS_INSTANCE)) g_w32(ctx, MPCS_INSTANCE, 0);
        g_w8(ctx, MPCS_ACTIVE_FLAG, 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802B0E30 PSO3_TCCAdMultiPlyChrSelect_Ctor (29 instructions). Constructs the menu: base ctor, vtable, fields, panels, sub-menu event. */
void port_TCCAdMultiPlyChrSelect_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], mode = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = mode;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4, mode);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCCAdMultiPlyChrSelect);
    g_w32(ctx, self, g_u32(ctx, G_TCCADMULTIPLYCHRSELECT_CLASS_PTR));
    guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_InitFields, self, mode);   /* InitFields */
    guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_CreatePanels, self);   /* CreatePanels */
    const u32 ev = guest_call(ctx, PSO3_Global_Get77dc);   /* Global_Get77dc */
    guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_OnSubMenuEvent, self, ev);   /* OnSubMenuEvent */
    g_w8(ctx, MPCS_ACTIVE_FLAG, 0);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802B0EA4 PSO3_TCCAdMultiPlyChrSelect_Create (26 instructions). Singleton creator: returns the instance at r13-0x4178,
 *  allocating 0xAC bytes and running the ctor(arg3, arg4) on first use. */
void port_TCCAdMultiPlyChrSelect_Create(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    u32 inst = g_u32(ctx, MPCS_INSTANCE);
    if (inst) {
        ctx->gpr[3] = inst;
    } else {
        inst = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xAC);
        if (inst) inst = guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_Ctor, inst, arg3, arg4);
        g_w32(ctx, MPCS_INSTANCE, inst);
        ctx->gpr[3] = inst;
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802B0F0C PSO3_TCCAdMultiPlyChrSelect_RequestStateOne (9 instructions). Sets the sequence state to 1. */
void port_TCCAdMultiPlyChrSelect_RequestStateOne(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 1);   /* TCCMenuSeqBase_SetState */
    port_frame_leave(ctx, 0x10);
}

/** 802B1290 PSO3_LayoutElem_SyncKind4 (69 instructions). When field34 is 1 or 2 and the object (arg3) has layout elements
 *  at +0x6C and +0x78, walks 7 save slots: slots with char info get LayoutElem_SetKind4 (element at +0x1C of +0x6C,
 *  table entry at 0x8041F690 (+0x20 if field34 != 1) [(i&3)*8 + (i>>2)*4], source +0x78 + 0x1C), others LayoutElem_Clear. */
void port_LayoutElem_SyncKind4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[30] = self;
    do {
        if (guest_call(ctx, PSO3_Field34_Equals, self, 1) == 0 && guest_call(ctx, PSO3_Field34_Equals, self, 2) == 0) break;
        if (g_u32(ctx, self + FILESEL_LAYER_C) == 0) break;
        if (g_u32(ctx, self + FILESEL_SRC_LAYER) == 0) break;
        const u32 table = FILESEL_ICON_TABLE /* lis -0x7fbe; addi -0x970 */ + (g_u32(ctx, self + FILESEL_STATE) != 1 ? 0x20u : 0u);
        ctx->gpr[29] = table;
        for (u32 i = 0; i < 7; i++) {
            const u32 col = i & 3, row = i >> 2;
            ctx->gpr[31] = i; ctx->gpr[27] = col; ctx->gpr[28] = row;
            const u32 entry = table + col * 8 + row * 4;
            if (guest_call(ctx, PSO3_SaveSlot_GetCharInfo_ThunkB, i) != 0) {
                u32 src = g_u32(ctx, self + FILESEL_SRC_LAYER);
                if (src) src += LAYER_ELEM;
                const u32 elem = g_u32(ctx, self + FILESEL_LAYER_C) + LAYER_ELEM;
                guest_call(ctx, PSO3_LayoutElem_SetKind4, elem, g_u32(ctx, entry), src, 0);
            } else {
                const u32 elem = g_u32(ctx, self + FILESEL_LAYER_C) + LAYER_ELEM;
                guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, elem, g_u32(ctx, entry));
            }
        }
    } while (0);
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802B2178 PSO3_TCCAdAeMultiPlyFileSelect_BuildLayout_Narrow (231 instructions). When state (+0x34) == 1: rebuilds the three AE layers (+0x64/+0x68/+0x6c), fills texts, then places the slot icons. */
static u32 h127_g1_elem(u32 layer) { return layer ? layer + LAYER_ELEM : 0; }   /* layer -> its layout element */

void port_TCCAdAeMultiPlyFileSelect_BuildLayout_Narrow(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 saved[7];
    for (int i = 0; i < 7; i++) saved[i] = ctx->gpr[25 + i];
    const u32 sp = port_frame_enter(ctx, 0x30);
    (void)sp;
    ctx->gpr[29] = self;
    if (g_u32(ctx, self + FILESEL_STATE) == 1) {
        /* release the old layers */
        if (g_u32(ctx, self + FILESEL_LAYER_A)) { guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, g_u32(ctx, self + FILESEL_LAYER_A)); g_w32(ctx, self + FILESEL_LAYER_A, 0); }
        if (g_u32(ctx, self + FILESEL_LAYER_B)) { guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, g_u32(ctx, self + FILESEL_LAYER_B)); g_w32(ctx, self + FILESEL_LAYER_B, 0); }
        if (g_u32(ctx, self + FILESEL_LAYER_C)) { guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, g_u32(ctx, self + FILESEL_LAYER_C)); g_w32(ctx, self + FILESEL_LAYER_C, 0); }
        /* create the new ones */
        g_w32(ctx, self + FILESEL_LAYER_A, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + FILESEL_AE_PARENT), 0xA7, 0x10));
        g_w32(ctx, self + FILESEL_LAYER_B, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + FILESEL_AE_PARENT), 0xA5, 0x10));
        g_w32(ctx, self + FILESEL_LAYER_C, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + FILESEL_AE_PARENT), 0x23, 0x10));
        if (guest_call(ctx, PSO3_TCCAdAeMultiPlyFileSelect_AreLayersMissing, self) == 0) {              /* AreLayersMissing */
            /* three right-aligned texts */
            static const u32 k_text[3][2] = { {3, 0x81}, {7, 0x80}, {2, 0x82} };   /* {string index, element id} */
            for (int i = 0; i < 3; i++) {
                const u32 elem = h127_g1_elem(g_u32(ctx, self + FILESEL_LAYER_C));
                ctx->gpr[26] = elem;
                const u32 text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x26, k_text[i][0]);
                guest_call(ctx, PSO3_LayoutElem_SetTextRightAligned, elem, k_text[i][1], text);              /* SetTextRightAligned */
            }
            /* boxed texts */
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, h127_g1_elem(g_u32(ctx, self + FILESEL_LAYER_C)), 0x89, self + FILESEL_BOX_89);
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, h127_g1_elem(g_u32(ctx, self + FILESEL_LAYER_C)), 0x88, self + FILESEL_BOX_88);
            if (g_u32(ctx, self + FILESEL_BOX_87))
                guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, h127_g1_elem(g_u32(ctx, self + FILESEL_LAYER_C)), 0x87, self + FILESEL_BOX_87);
            if (g_u32(ctx, self + FILESEL_BOX_86))
                guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, h127_g1_elem(g_u32(ctx, self + FILESEL_LAYER_C)), 0x86, self + FILESEL_BOX_86);
            guest_call(ctx, PSO3_TCCAdAeMultiPlyFileSelect_RefreshSlotTexts, self);                     /* RefreshSlotTexts */
            const s32 idx = g_s8(ctx, self + FILESEL_SELECTED);
            if (idx >= 0 && idx < 10) {
                const u32 r6 = g_u32(ctx, self + FILESEL_LAYER_C);
                const u32 str = g_u32(ctx, FILESEL_TEXT_IDS /* lis -0x7fbe; addi -0x920 */ + (u32)idx * 4);
                guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, r6 + LAYER_ELEM, 0x8B, str);  /* SetTextByIndex */
            }
            guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, g_u32(ctx, self + FILESEL_LAYER_B) + LAYER_ELEM, 0xA5,
                       PSO3_TMenuCharModel_DrawAtCopiedPosAlt /* lis -0x7fd6; addi 0x59b0 */, 0);   /* SetDrawCallback */
            guest_call(ctx, PSO3_TCCAdAeMultiPlyFileSelect_MoveCursorTo, self, g_u32(ctx, self + FILESEL_CURSOR_COL), g_u32(ctx, self + FILESEL_CURSOR_ROW));   /* MoveCursorTo */

            /* the four player slots: create each slot's layer once and put its icon on the layout */
            const u32 entries = FILESEL_SLOT_ENTRIES;    /* lis -0x7fb1; addi 0x26c8: {state, icon index} pairs */
            const u32 layers = FILESEL_SLOT_LAYER_PTRS;     /* lis -0x7fb1; addi 0x26e8: one layer pointer per slot */
            ctx->gpr[31] = entries;
            for (u32 i = 0; i < 4; i++) {
                const u32 entry = entries + i * 8;
                const u32 slot = layers + i * 4;
                if ((s32)g_u32(ctx, entry) == -1) continue;
                if (g_u32(ctx, slot) == 0) {
                    const u32 id = g_u32(ctx, FILESEL_SLOT_LAYERS /* lis -0x7fbe; addi -0x8f8 */ + i * 4);
                    g_w32(ctx, slot, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + FILESEL_SLOT_PARENT), id, 0x10));
                    if (g_u32(ctx, slot) == 0) {
                        g_w32(ctx, entry, 0xFFFFFFFFu);
                        ctx->gpr[3] = 0;
                        goto done;
                    }
                    guest_call(ctx, PSO3_CardObjFlags_Set80, g_u32(ctx, slot) + LAYER_ELEM);   /* CardObjFlags_Set80 */
                    g_w32(ctx, entry, 0);
                }
                const u32 elem = h127_g1_elem(g_u32(ctx, slot));
                const s32 x = (s32)g_u32(ctx, entry + 4);
                const u32 icon = g_u32(ctx, FILESEL_SLOT_ICONS /* lis -0x7fbe; addi -0x9f0 */ + (u32)(x % 4) * 8 + (u32)(x / 4) * 4);
                guest_call(ctx, PSO3_LayoutElem_SetKind4, g_u32(ctx, self + FILESEL_LAYER_C) + LAYER_ELEM, icon, elem, 0);   /* SetKind4 */
            }
            /* the seven character icons, one per save slot that has a character */
            for (u32 n = 0; n < 7; n++) {
                ctx->gpr[25] = n;
                if (guest_call(ctx, PSO3_SaveSlot_GetCharInfo_ThunkB, n) == 0) continue;   /* SaveSlot_GetCharInfo_ThunkB */
                const u32 elem = h127_g1_elem(g_u32(ctx, self + FILESEL_SRC_LAYER));
                const s32 x = (s32)n;
                const u32 icon = g_u32(ctx, FILESEL_ICON_TABLE /* lis -0x7fbe; addi -0x970 */ + (u32)(x % 4) * 8 + (u32)(x / 4) * 4);
                guest_call(ctx, PSO3_LayoutElem_SetKind4, g_u32(ctx, self + FILESEL_LAYER_C) + LAYER_ELEM, icon, elem, 0);   /* SetKind4 */
            }
        }
    }
done:
    for (int i = 0; i < 7; i++) ctx->gpr[25 + i] = saved[i];
    port_frame_leave(ctx, 0x30);
}

/** 802B5E48 PSO3_List_CheckThreshold (18 instructions). list = {entries, count}, entries are (key, value) pairs of 8 bytes;
 *  returns 1 when an entry with key == arg4 has value + arg5 > 99, else 0. */
void port_List_CheckThreshold(CPUState* ctx) {
    const u32 list = ctx->gpr[3], key = ctx->gpr[4], add = ctx->gpr[5];
    const s32 count = g_s32(ctx, list + LIST_COUNT);
    u32 entry = g_u32(ctx, list + LIST_ENTRIES);
    /* any entry with the key whose value plus the addend exceeds 99 -> 1 */
    if (count > 0) {
        for (s32 n = count; n != 0; n--, entry += LIST_ENTRY_SIZE) {
            if (g_u32(ctx, entry) == key && (s32)(add + g_u32(ctx, entry + LIST_ENTRY_VALUE)) > LIST_MAX_VALUE) {
                ctx->gpr[3] = 1;
                return;
            }
        }
    }
    ctx->gpr[3] = 0;
}

/** 802B5E90 PSO3_List_FindValidEntry (40 instructions). Scans the {id, count} list for the first entry (id != -1, count > 0) accepted by CheckThreshold; stores its id in *out and returns 1. Returns 2 when no entry was even tested, else 0. */
void port_List_FindValidEntry(CPUState* ctx) {
    const u32 owner = ctx->gpr[3], list = ctx->gpr[4], out = ctx->gpr[5];
    u32 saved[7];
    for (int i = 0; i < 7; i++) saved[i] = ctx->gpr[25 + i];
    const u32 sp = port_frame_enter(ctx, 0x30);
    (void)sp;
    u32 untested = 1;
    u32 entry = g_u32(ctx, list + LIST_ENTRIES);
    for (s32 i = 0; i < g_s32(ctx, list + LIST_COUNT); i++, entry += LIST_ENTRY_SIZE) {
        const u32 id = g_u32(ctx, entry);
        const u32 count = g_u32(ctx, entry + LIST_ENTRY_VALUE);
        /* skip unused entries (id -1) and empty ones */
        if (id == 0xFFFFFFFFu || (s32)count <= 0) continue;
        untested = 0;
        if (guest_call(ctx, PSO3_List_CheckThreshold, owner, id, count)) {
            g_w32(ctx, out, id);
            goto done;                                          /* r3 = 1 from the callee */
        }
    }
    ctx->gpr[3] = untested ? 2 : 0;
done:
    for (int i = 0; i < 7; i++) ctx->gpr[25 + i] = saved[i];
    port_frame_leave(ctx, 0x30);
}

/** 802B64C8 PSO3_TTradeCardPlayer_NotifyListA (11 instructions). If the list object at +0x2C exists, calls
 *  Object_ProcessSub3c on it; returns that result (0 if no list). */
void port_TTradeCardPlayer_NotifyListA(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 list = g_u32(ctx, self + TRADEPLAYER_CTRL);
    ctx->gpr[3] = list;
    if (list) guest_call(ctx, PSO3_Object_ProcessSub3c, list);
    port_frame_leave(ctx, 0x10);
}

/** 802B64F4 PSO3_TTradeCardPlayer_NotifyListB (11 instructions). Forwards to Object_ProcessSub40 on the object at +0x2C if present. */
void port_TTradeCardPlayer_NotifyListB(CPUState* ctx) {
    const u32 sub = g_u32(ctx, ctx->gpr[3] + TRADEPLAYER_CTRL);
    port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = sub;
    if (sub) guest_call(ctx, PSO3_Object_ProcessSub40, sub);
    port_frame_leave(ctx, 0x10);
}

/** 802B6838 PSO3_Trade_GetPartnerName_Thunk (13 instructions). Returns the partner name of the object at +0x30, or 0. */
void port_Trade_GetPartnerName_Thunk(CPUState* ctx) {
    const u32 sub = g_u32(ctx, ctx->gpr[3] + TRADEPLAYER_SUB_30);
    port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = sub;
    if (sub) guest_call(ctx, PSO3_Trade_GetPartnerName, sub);
    else ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}

/** 802BA310 PSO3_AeAnimPlayer_SetClipViaThunk (34 instructions). Starts clip 0xD2 (when +0xE8 is set; clears +0xA8) or
 *  clip 0xD4 (after loading the two floats at +0xE0/+0xE4) on the animation player at +0x4C+0x1C; sets +0xEC=1, +0xF0=0; returns 1. */
void port_AeAnimPlayer_SetClipViaThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* selector set: start clip 0xD2 */
    if (g_s32(ctx, self + ANIMPLAYER_CLIP_SEL) != 0) {
        g_w32(ctx, self + ANIMPLAYER_FIELD_A8, 0);
        guest_call(ctx, PSO3_AeAnimPlayer_SetClip_Thunk, g_u32(ctx, self + ANIMPLAYER_PLAYER) + ANIMPLAYER_CLIP_OFF, ANIMPLAYER_CLIP_A, 0x10);
    } else {
        /* otherwise load the two floats (70.0, 0.0) and start clip 0xD4 */
        set_fpr(ctx, 1, g_f32(ctx, F32_70_0));
        set_fpr(ctx, 0, g_f32(ctx, F32_ZERO_379C));
        write_f32(ctx, self + ANIMPLAYER_FLOAT_A, ctx->fpr[1]);
        write_f32(ctx, self + ANIMPLAYER_FLOAT_B, ctx->fpr[0]);
        guest_call(ctx, PSO3_AeAnimPlayer_SetClip_Thunk, g_u32(ctx, self + ANIMPLAYER_PLAYER) + ANIMPLAYER_CLIP_OFF, ANIMPLAYER_CLIP_B, 0x10);
    }
    /* mark started, reset the timer, return 1 */
    ctx->gpr[3] = 1;
    g_w32(ctx, self + ANIMPLAYER_STARTED, 1);
    g_w32(ctx, self + ANIMPLAYER_TIMER, 0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802DDDD4 PSO3_TCCAdAeMultiPlyMoveFile_MoveCursorTo (64 instructions). Moves the cursor of the move-file window
 *  (arg3) to column arg4 (0..1), row arg5 (0..3) when the mode at +0x34 is 1 or 2: clears the element at the old position
 *  (+0x254 / +0x258) and sets the new one with LayoutElem_SetKind4, table 0x80423C30 (+0x20 if mode != 1). Stores the new
 *  position. */
void port_TCCAdAeMultiPlyMoveFile_MoveCursorTo(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 col = (s32)ctx->gpr[4], row = (s32)ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self; ctx->gpr[30] = (u32)col; ctx->gpr[31] = (u32)row;
    do {
        if (col < 0 || col >= 2) break;
        if (row < 0 || row >= 4) break;
        const s32 mode = g_s32(ctx, self + MOVEFILE_MODE);
        if (mode != 1 && mode != 2) break;
        const u32 tableSel = (mode != 1) ? 1u : 0u;
        ctx->gpr[28] = tableSel;
        const u32 table = MOVEFILE_CURSOR_TABLE /* lis -0x7fbe; addi 0x3c30 */ + (tableSel << 5);
        ctx->gpr[3] = (u32)(1 - mode);
        u32 win = g_u32(ctx, self + MOVEFILE_WINDOW);
        if (win) {
            const u32 oldRow = g_u32(ctx, self + MOVEFILE_CURSOR_ROW), oldCol = g_u32(ctx, self + MOVEFILE_CURSOR_COL);
            const u32 entry = table + oldRow * 8 + oldCol * 4;
            guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, win + LAYER_ELEM, g_u32(ctx, entry));
        }
        win = g_u32(ctx, self + MOVEFILE_WINDOW);
        if (win) {
            u32 src = g_u32(ctx, self + MOVEFILE_ICON_SRC);
            if (src) src += LAYER_ELEM;
            const u32 entry = table + (u32)row * 8 + (u32)col * 4;
            guest_call(ctx, PSO3_LayoutElem_SetKind4, win + LAYER_ELEM, g_u32(ctx, entry), src, 0);
        }
        g_w32(ctx, self + MOVEFILE_CURSOR_COL, (u32)col);
        g_w32(ctx, self + MOVEFILE_CURSOR_ROW, (u32)row);
    } while (0);
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802F1B00 PSO3_TAITalkCtx_Dtor (47 instructions). Destructor: vtable, clears global r13-0x3BA4 if it is this object, zeroes the four words at +0x70..+0x7C, deletes the object at +0x90 through its vtable slot 0xC (arg 1) and zeroes the field, TObject_Dtor, frees when flag (s16) > 0. Returns self. */
void port_TAITalkCtx_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, TALKCTX_VTABLE /* lis -0x7fb8; addi 0x60f0 */);
        if (g_u32(ctx, TALKCTX_INSTANCE) == self) g_w32(ctx, TALKCTX_INSTANCE, 0);
        for (u32 i = 0; i < 4; i++) g_w32(ctx, self + TALK_TABLE_A + i * 4, 0);
        const u32 child = g_u32(ctx, self + TALK_HELPER);
        if (child) {
            const u32 method = g_u32(ctx, g_u32(ctx, child) + 0xC);
            ctx->gpr[12] = method;
            ctx->ctr = method;
            guest_call(ctx, method, child, 1);
            g_w32(ctx, self + TALK_HELPER, 0);
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802F1E48 PSO3_Object_FreeAndMarkForDelete (25 instructions). Frees two global buffers and marks a global UI object for deletion, clearing each slot. */
void port_Object_FreeAndMarkForDelete(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    u32 p = g_u32(ctx, G_AITALK_BASE_DATA);
    ctx->gpr[3] = p;
    if (p) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, p);   /* SysFreeIfNotNull */
        g_w32(ctx, G_AITALK_BASE_DATA, 0);
    }
    p = g_u32(ctx, G_AITALK_SCENARIO_DATA);
    ctx->gpr[3] = p;
    if (p) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, p);
        g_w32(ctx, G_AITALK_SCENARIO_DATA, 0);
    }
    p = g_u32(ctx, TALKCTX_INSTANCE);
    ctx->gpr[3] = p;
    if (p) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, p);   /* UIObject_MarkForDelete */
        g_w32(ctx, TALKCTX_INSTANCE, 0);
    }
    port_frame_leave(ctx, 0x10);
}
