/* Hot-function batch125 (2026-11-27 recordings audit): next 50 functions of the list (earlier-audit leftovers first, by calls) (pso_ep3_ports_batch125.md). */
#include "port.h"
#include "layout.h"

/* ---- names of object fields, stack slots and constants used below (see caelum/port/README.md, "Names") ---- */
enum {
    OBJ_VTABLE          = 0x18,     /* every game object: -> its vtable */

    EFFHIT_POS          = 0x20,     /* TEffHit: Vec3 position */
    EFFHIT_FIELD70      = 0x70,     /* TEffHit: cleared by the constructor */

    /* TTecFoieZondeBase (Foie / Zonde technique effect) */
    TEC_TARGET          = 0x1C,     /* -> the casting object */
    TEC_POS            = 0x20,     /* Vec3 start position (+0x20 x, +0x24 y, +0x28 z) */
    FOIE_FLOATS_2C      = 0x2C,     /* four f32 (+0x2C..+0x38), all set to 1.0 */
    FOIE_FLOATS_3C      = 0x3C,     /* three f32 (+0x3C..+0x44), all set to 1.0 */
    FOIE_DIR            = 0x48,     /* Vec3 direction: (sin yaw, 0, cos yaw), then normalised */
    FOIE_ANGLE_54       = 0x54,     /* angle written by Vec3_ToAngles (cleared first) */
    FOIE_YAW            = 0x58,     /* the angle argument of the constructor */
    FOIE_ANGLE_5C       = 0x5C,     /* second angle written by Vec3_ToAngles */
    TTEC_PARAM_64       = 0x64,     /* f32 3.0 */
    TTEC_PARAM_70       = 0x70,     /* f32 30.0 */
    FOIE_FLOAT_74       = 0x74,     /* f32 0.0 */
    FOIE_SUBOBJ         = 0x84,     /* embedded sub-object, initialised by Object_ProcessI */
    TTEC_TECH_LEVEL          = 0xC4,     /* s16 technique level, clamped to 0..30 */
    TEC_KIND           = 0xC6,     /* s16 tier computed from the level */
    TEC_TARGET_ID        = 0xC8,     /* u16, set to 0xFFFF */
    FOIE_HIT_VEC        = 0xFC,     /* Vec3 handed to the hit-volume helper */
    FOIE_FLOAT_108      = 0x108,    /* f32 5.0 */
    FOIE_FLOAT_10C      = 0x10C,    /* f32 1.0 */
    FOIE_WORD_110       = 0x110,    /* u32, set to 1 */
    FOIE_FLAGS_114      = 0x114,    /* u32 flag word of the hit volume */
    FOIE_HELPER         = 0x128,    /* -> the TObjFieldBase hit-volume helper (0xAC bytes) */
    FOIE_FLOAT_12C      = 0x12C,    /* f32 4.0 */
    FOIE_HELPER_SIZE    = 0xAC,

    /* TWindowSubGameEnd */
    GAMEEND_STATE       = 0x1C,     /* 0 = none, 1 = plain yes/no popup, 2 = side menu (battle) */
    GAMEEND_ARG5        = 0x20,     /* constructor argument 5 (parent for the prompt windows) */
    GAMEEND_ARG4        = 0x24,     /* constructor argument 4 */
    GAMEEND_PROMPT      = 0x28,     /* -> the open quit-prompt window (0 = none) */

    /* player session (the object the battle functions take as `self`) */
    SESSION_CARD_SLOTS  = 0x20,     /* u32[8] (slots 7..14): -> live card object per field slot */
    SESSION_PLAYER_ID   = 0x40,     /* s16 */
    SESSION_HAND        = 0x62,     /* s16[6]: card ids in the hand (-1 = empty) */
    SESSION_SLOT_CARDS  = 0x72,     /* s16[8]: card id placed in each field slot */
    SESSION_CARD_HANDLES = 0x84,    /* -> card handle table (GetSlotIndex) */
    SESSION_SERVER      = 0x1ED4,   /* -> the battle server */
    SESSION_BOARD       = 0x1ED8,   /* -> the board (squares at +0x20) */
    SESSION_CARDS_PLAYED = 0x1EE6,  /* u16 statistics: cards put into play */
    SESSION_SET_CARDS   = 0x1EE8,   /* u16 statistics: creature / item cards set */
    SESSION_ASSISTS_SET = 0x1EEE,   /* u16 statistics: assist cards set */

    /* battle server */
    SRV_RULES    = 0xDDC,    /* -> the battle setup record (rules, card records) */
    SERVER_FIRST_TEAM   = 0x30,     /* s32 team that moves first (-1 = undecided) */
    SERVER_ASSIST_SERIAL = 0x1B40,  /* u16 counter handed to each assist card as it is set */
    SERVER_TEAM_COUNT_1 = 0x1B7C,   /* second team's count (SERVER_TEAM_COUNT is the first) */
    DECK_RULES_RESULT     = 0x88,     /* condition context: error code of a failed card set */
    CONDCTX_ERR_MOVE    = 0x8C,     /* condition context: error code of a failed move */
    ERR_BAD_PLAYER      = -0x78,    /* EndPhaseAndSweep: no such player */

};

/* ---- pass 2 names: object fields, stack slots and constants of the remaining functions ---- */
enum {
    /* Record_ClearBlock */
    RECBLK_SIZE         = 0x270,    /* size of the record block that is cleared */
    STK_RECBLK_TMP20    = 8,        /* local 0x20-byte scratch area */
    STK_RECBLK_TMP40    = 0x28,     /* local 0x40-byte scratch area */
    SD_RECORD_FLAGS     = -0x5814,  /* r13 global u16; bit 0 = initialise the sub-arrays */

    /* Sub6x2C_TalkToNpc: local 0x2C record on the stack */
    NPC_SUBOBJ          = 0x730,    /* TObjPlayer: embedded sub-object that receives the values */
    STK_TALK_REC        = 8,        /* start of the local record */
    STK_TALK_SLOT       = 0xA,      /* u16: player slot */
    STK_TALK_HALF_C     = 0xC,      /* s16 value 1 */
    STK_TALK_HALF_E     = 0xE,      /* s16 value 2 */
    STK_TALK_F10        = 0x10,     /* f32 */
    STK_TALK_F14        = 0x14,     /* f32 */
    STK_TALK_F18        = 0x18,     /* f32 */

    FLAGOBJ_TARGET      = 0x424,    /* -> object whose flags are cleared */
    FLAGOBJ_FLAGS       = 0x1C,     /* flag word */
    PKT_WORD_4          = 4,        /* packet: 32-bit field at +4 */

    SD_NOTIFY_OWNER     = -0x5518,  /* r13 global: last object passed to SetStateAndNotify */
    SD_NOTIFY_ACTIVE    = -0x551C,  /* r13 global: set to 1 */
    SD_NOTIFY_CLEARED   = -0x5520,  /* r13 global: cleared */
    SD_NOTIFY_LISTENER  = -0x5514,  /* r13 global: -> object notified through vtable method 3 */
    VTBL_NOTIFY         = 0xC,      /* vtable +0xC: virtual method 3 */

    WIDGET_CHILD        = 0x84,     /* -> child widget refreshed by the thunk */

    /* TWindowSubSymbolChat */
    SYMCHAT_PARTS       = 0x50,     /* -> parts object */
    PARTS_HALF_6E       = 0x6E,     /* parts object: s16 */
    PARTS_HALF_70       = 0x70,     /* parts object: s16 */
    SYMCHAT_ARG_28      = 0x28,     /* first argument of PlayerSlot_SetPackedFlags */
    SYMCHAT_HALF_1E     = 0x1E,     /* s16: second argument */
    SD_SYMCHAT_BYTE     = -0x4F4C,  /* r13 global s8 */
    SD_SYMCHAT_WORD_A   = -0x4F48,  /* r13 global u32 */
    SD_SYMCHAT_WORD_B   = -0x4F44,  /* r13 global u32 */

    /* Window_SetModeC0 */
    WIN_ARG_7C          = 0x7C,
    WIN_MODE_7A         = 0x7A,
    WIN_MODE_C0         = 0xC0,
    WIN_BYTE_75         = 0x75,

    /* TWindowSubSymbolChatPartsSet */
    PREVIEW_VALUE_78    = 0x78,     /* cleared */
    PREVIEW_ARG_74      = 0x74,     /* the argument of the thunk */
    PREVIEW_DIRTY_6D    = 0x6D,     /* dirty byte */

    FREETWO_FIRST       = 0x20,     /* -> first object to release */
    FREETWO_SECOND      = 0x24,     /* -> second object to release */

    /* TOBiwaMushi_Ctor */
    SD_BIN_MODEL        = -0x4DC0,  /* r13 global: -> BinModel */
    VTBL_BIWA_INIT      = 0x1C,     /* vtable +0x1C: virtual method 7 (init) */
    BIWA_ENTRY_AUX      = 0x24,     /* model entry aux value */
    BIWA_ENTRY          = 0x34,     /* -> model entry */
    BIWA_INT_84         = 0x84,     /* s32 read by the timing code */
    BIWA_INT_88         = 0x88,     /* s32 read by the timing code */
    BIWA_WORD_AC        = 0xAC,     /* cleared */
    BIWA_FLOAT_B4       = 0xB4,
    BIWA_FLOAT_B8       = 0xB8,
    BIWA_MOTION         = 0xBC,     /* -> motion */
    BIWA_FLOAT_C0       = 0xC0,
    BIWA_FLOAT_C4       = 0xC4,
    BIWA_FLOAT_EC       = 0xEC,
    BIWA_FLOAT_F0       = 0xF0,
    BIWA_FLOAT_F4       = 0xF4,
    BIWA_WORD_F8        = 0xF8,
    BIWA_WORD_FC        = 0xFC,     /* random angle */
    STK_I2F_A           = 8,        /* int -> double conversion scratch (hi word, lo word at +4) */
    STK_I2F_B           = 0x10,
    STK_F2I_A           = 0x18,     /* double -> int (fctiwz) scratch */
    STK_I2F_C           = 0x20,
    STK_F2I_B           = 0x28,
    STK_I2F_D           = 0x30,

    /* TAdChrSelPlyPlateGC_MoveGridCursor */
    PLATE_SEL_COL        = 0x4EC,    /* selected column */
    PLATE_CELLS     = 0x4AC,    /* selected row per column (per slot, 0xC bytes per slot) */
    SD_PLATE_SLOT       = -0x4D70,  /* r13 global: current slot */
    GRID_ROW_BYTES      = 0x14,     /* grid table: 5 words per row */
    NEIGHBOR_ROW_BYTES  = 0x50,
    NEIGHBOR_CELL_BYTES = 16,
    STK_NEIGHBOR        = 8,        /* local copy of one 4-word neighbour record */
    SE_PLATE_CURSOR     = 0x00051433,

    /* Window_Close_Thunk7 */
    SD_CLOSE_ARG        = -0x4AC8,  /* r13 global: last argument */
    WINDOW_CHILD        = 0x6C,     /* -> child window */

    /* TAdChrSelBSlotGC_ShowMsg15 */
    BSLOT_STATE         = 0x1C,
    BSLOT_TOP_WINDOW    = 0x40,
    BSLOT_COUNTER       = 0x24,
    BSLOT_MSG_WINDOW    = 0x68,
    BSLOT_STEP_LATE     = 0x17,     /* transition step above which the message window closes */
    BSLOT_STEP_EARLY    = 0xC,      /* transition step below which the top window closes */
    BSLOT_COUNTER_MIN   = 0xA,
    BSLOT_MSG_ID        = 0x15,

    STK_RULES_COPY      = 8,        /* local copy of the 5-word rules record */
    RULES_WORDS         = 5,

    /* battle event packets */
    SRV_SPOT_PICK = 0x1BAC,   /* s32[5]: per-player entry index */
    SRV_SPOT_LIST     = 0x1BC0,   /* u8 of a (u8, s8) pair, 0x10 bytes per player, 2 per entry */
    BATTLE_ENTRY_HI     = 0x1BC1,   /* s8 of the pair */
    STK_EVT_PKT         = 8,        /* local event packet */
    SETUP_EVENT_RECS    = 0x401,    /* setup record: four 0x14-byte records */
    SERVER_STARTED      = 0x24,     /* 1 = battle started */
    SRV_STARTED      = 0x38,
    SRV_PHASE     = 0x3C,
    LOBBY_DEMO_RECORD          = 0x20,     /* setup record: 0x138-byte block of card data */
    SETUP_DATA_SIZE     = 0x138,
    LOBBY_PLAYER_COUNT      = 0x130,    /* s8 */
    SETUP_BYTE_133      = 0x133,    /* s8 */
    SETUP_CHECKED_RULES = 0x144,    /* rules record checked by Rules_CheckInvalid */
    SETUP_CARDS_B       = 0x158,
    LOBBY_SLOT_RECORDS       = 0x290,    /* four board squares */
    LOBBY_SLOT_RECORD_SIZE   = 0x58,
    SETUP_STRUCTS3      = 0x3F4,    /* four 3-byte structs */
    SETUP_RULES         = 0x464,
    PKT_RECORDS         = 0x10,     /* request packet: card records */
    PKT_RULES           = 0x148,    /* request packet: rules */
    STK_STATUS_BYTE0    = 0x10,
    STK_STATUS_DATA     = 0x14,

    PKT_CMD             = 1,        /* packet header: command byte */
    PKT_SIZE            = 4,        /* packet header: size byte */
    PKT_BODY            = 8,        /* packet body */

    /* AbilityCtx_ResolveForPlayerSlot */
    ABCTX_SLOTS         = 0x2C,     /* per-player pointers (4 bytes each) to the slot structures */
    ABCTX_CARD_STATUS   = 0xE4,
    SLOTREC_FIRST       = 0x10,     /* slot structure: first of six 0x10-byte records */
    SLOTREC_SIZE        = 0x10,
    SLOT_BOARD_RECORD   = 0xE0,
    SLOT_TARGET_RECORD  = 0xF0,
    RECORD_SQUARE_X     = 8,
    RECORD_SQUARE_Y     = 9,
    INFO_TYPE           = 0x44,     /* ability info: record type */
    INFO_TYPE_TARGETED  = 5,

    /* AiObj_CreateWithRandomVecAlt3 */
    AIREC_SIZE        = 0x1C,
    STK_AI_PARAMS           = 8,        /* 12-word setup block (0x8..0x34) */
    STK_AI_CONV_HI        = 0x38,
    STK_AI_FCTIW_HI        = 0x40,

    RULEMENU_OPTIONS    = 0x2E8,    /* u32[13]: option per row */
    RULEMENU_ROWS       = 0xD,

    /* RatingDelta_Calculate */
    STK_RATING_TOTALS   = 0x18,     /* s32[2] per-team totals */
    STK_RATING_COUNTS   = 0x10,     /* s32[2] per-team counts */
    STK_RATING_FALLBACK = 8,        /* s32[2] per-team fallback values */
    CCLIENT_TEAM        = 0x10,
    CCLIENT_RATING      = 0x54,     /* s16 */
    PLAYER_BLOCK_FLAGS  = 8,
    PLAYER_BLOCK_IS_CPU = 0x1B7B,   /* s8 */

    CHRPLAYER_MODE      = 0x104,
    OBJ_SUB30           = 0x30,     /* -> sub-object */
    TRADE_PARTNER_ID    = 0x20,
    IDENTITY_NAME       = 0x370,
    VTBL_GET_NAME       = 0x30,
    FILELIST_CURSOR     = 0x2C,

    MATRIXR_BUFFER      = 0x1C,
    SD_MATRIXR_INSTANCE = -0x400C,
    CAE_ENTRIES         = 0x20,     /* -> array of 6 entry objects */
    CAE_ENTRY_COUNT     = 6,
    VTBL_DELETER        = 8,        /* vtable +8: deleting destructor */
    SD_CAE_INSTANCE     = -0x3B60,
};
/* ---- round 2 names: raw offsets named; same spelling / value as the other port files where they name the field ---- */
enum {
    /* Record_ClearBlock: sub-arrays of the 0x270-byte block */
    RECBLK_ARR_04 = 0x04, RECBLK_ARR_84 = 0x84, RECBLK_ARR_A4 = 0xA4, RECBLK_ARR_E4 = 0xE4, RECBLK_ARR_124 = 0x124,
    RECBLK_ARR_164 = 0x164, RECBLK_ARR_168 = 0x168, RECBLK_ARR_16C = 0x16C, RECBLK_ARR_18C = 0x18C,
    RECBLK_ARR_1CC = 0x1CC, RECBLK_ARR_20C = 0x20C, RECBLK_ARR_22C = 0x22C,
    /* TObjPlayer */
    PLAYER_ENTRY828 = 0x828,        /* entry tested by Get0 (picks the flag variant) */
    /* player session (TObjPlayerSession) */
    SESSION_CONTROLLED_CARD = 0x1C, /* -> the player's live card (0 = none) */
    SESSION_TURN_TIMER = 0xC8,      /* s8: turns the controlled card stays */
    SESSION_SKIP_TURNS = 0x24C,     /* s8: turns still to skip */
    H136_G1_ST_BASECARD = 0x6E,     /* s16 card id of the assist slot */
    H136_G1_ST_OTHERCARD = 0x70,    /* s16 other card (the previous assist card is stored here) */
    H136_G1_ST_CA = 0xCA,           /* s16 (here: assist serial number) */
    BOARD_SQUARES = 0x20,           /* board: the squares (first arg of Board_IsSquareFree) */
    LIVECARD_POS_X = 0x54,          /* u8 board square x of an item card (copied from the position bytes) */
    LIVECARD_POS_Y = 0x55,          /* u8 board square y */
    SLOT_FIELD_FIRST = 7,           /* field slots 7..14 hold creature / item cards */
    SLOT_FIELD_COUNT = 8,
    SLOT_ASSIST = 0xF,              /* slot 15: the assist card */
    SLOT_ASSIST_COUNT = 1,
    /* placement error codes of Board_ValidateCardPlacement */
    ERR_NOT_IN_HAND = -0x7F,
    ERR_BAD_CARD_TYPE = -0x7D,
    ERR_BAD_SLOT = -0x7E,
    ERR_SQUARE_TAKEN = -0x7A,
    /* card record */
    RECORD_ASSIST_TURNS = 0x8D,     /* u8: how long the assist card stays (copied to SESSION_TURN_TIMER) */
    /* event packet written by Session_PlayCard: header at STK_EVT_PKT, body at +8 */
    STK_EVT_PLAYER = 0x10, STK_EVT_FLAG = 0x11, STK_EVT_SERVER_VAL = 0x12, STK_EVT_CARD = 0x14,
    EVT_REC_SIZE = 0x14,            /* one of the four records in the event packet / setup record */
    /* TCardServer / lobby record */
    LOBBY_EMPTY_COUNT = 0x134,      /* s8: empty deck slots expected */
    STK_FIRST_TOTAL0 = 8,           /* DetermineFirstPlayer: s32[2] per-team totals */
    STK_FIRST_TOTAL1 = 0xC,
    /* character-select plate grid */
    GRID_ORIGIN_OFFSET = 0x18,      /* grid table: offset of cell (1,1) (row 1, column 1 after the border) */
    CHRSEL_PLATE_STRIDE = 0xC,      /* bytes between the cell words of two plates */
    /* AiObjVec record (0x1C bytes) and parameter block */
    AIREC_F0 = 0x00, AIREC_F4 = 0x04, AIREC_F8 = 0x08, AIREC_FC = 0x0C,
    AIREC_F10 = 0x10, AIREC_F14 = 0x14, AIREC_F18 = 0x18,
    STK_AIP_REC4 = 0x08, STK_AIP_RECFC = 0x0C, STK_AIP_POS_X = 0x10, STK_AIP_REC0_BIASED = 0x14,
    STK_AIP_POS_Z = 0x18, STK_AIP_ARG_F1 = 0x1C, STK_AIP_REC10 = 0x20,
    STK_AIP_POS_X2 = 0x2C, STK_AIP_REC18_BIASED = 0x30, STK_AIP_POS_Z2 = 0x34,
    STK_AI_SAVED_F31 = 0x60,
    AIOBJ_SIZE = 0xCC,              /* bytes allocated for the AiObjVec */
    /* Shark tables: four 6-word tables */
    SHARK_TABLE_0 = 0x00, SHARK_TABLE_1 = 0x18, SHARK_TABLE_2 = 0x30, SHARK_TABLE_3 = 0x48,
    /* Table_MapIndex2x4 */
    MAPINDEX_ENTRY_SIZE = 8,        /* valid word, key word */
    MAPINDEX_KEY = 4,
};
#define F64_I2F_UNSIGNED     G_F64_I2F_UNSIGNED   /* f64 2^52: int -> double bias (unsigned) */
#define F64_I2F_SIGNED       G_F64_I2F_SIGNED   /* f64 2^52 + 2^31: int -> double bias (signed) */
#define F64_I2F_SIGNED_ALT   G_AIOBJ_INT_BIAS   /* the same value, other copy */
#define F64_HI_2_52          0x43300000u   /* high word of the f64 2^52 */
#define PLATE_GRID_TABLE     G_PLATE_GRID_TABLE
#define PLATE_NEIGHBOR_TABLE G_PLATE_NEIGHBOR_TABLE
#define AI_ENTRY_TABLE       G_AI_ENTRY_TABLE
#define AI_ENTRY_TABLE_ALT   G_AI_ENTRY_TABLE_ALT
#define AI_SETUP_TEMPLATE    G_AI_SETUP_TEMPLATE
#define RATING_INIT_TOTALS   G_RATING_INIT_TOTALS
#define RATING_INIT_COUNTS   G_RATING_INIT_COUNTS
#define RATING_INIT_FALLBACK G_RATING_INIT_FALLBACK
#define MAPINDEX_TABLE       G_MPCS_SLOT_TABLE
#define MATRIXR_VTABLE       G_NEWOBJ_VTABLE
#define POOL_F32_1_0_B       (GUEST_R2 - 0x5320)   /* f32 1.0 */
#define POOL_F32_1_1         (GUEST_R2 - 0x531C)   /* f32 1.1 */
#define POOL_F32_500_0       (GUEST_R2 - 0x5318)   /* f32 500.0 */
#define POOL_F32_0_1         (GUEST_R2 - 0x5314)   /* f32 0.1 */
#define POOL_F32_ANGLE_PER_DEG (GUEST_R2 - 0x5310) /* f32 182.0444: 65536 / 360 */
#define POOL_F32_360_0       (GUEST_R2 - 0x530C)   /* f32 360.0 */
#define POOL_F32_30_0_B      (GUEST_R2 - 0x5308)   /* f32 30.0 */
#define POOL_F32_1_OVER_32768 (GUEST_R2 - 0x5304)  /* f32 3.0517578125e-05 */
#define POOL_F32_1_OVER_32768_C (GUEST_R2 - 0x3D10) /* f32 3.0517578125e-05: scales rand() */
#define POOL_F32_3_0_C       (GUEST_R2 - 0x3D14)   /* f32 3.0: table size */
#define POOL_F32_0_0_C       (GUEST_R2 - 0x3D18)   /* f32 0.0 */

/* float constants of the game's constant pool (r2 - x); values read with tools/port_peek.py */
#define POOL_F32_1_0   (GUEST_R2 - 0x6378)   /* f32 1.0 */
#define POOL_F32_0_0   (GUEST_R2 - 0x6374)   /* f32 0.0 */
#define POOL_F32_4_0   (GUEST_R2 - 0x637C)   /* f32 4.0 */
#define POOL_F32_3_0   (GUEST_R2 - 0x6370)   /* f32 3.0 */
#define POOL_F32_30_0  (GUEST_R2 - 0x636C)   /* f32 30.0 */
#define POOL_F32_M10_0 (GUEST_R2 - 0x6368)   /* f32 -10.0 */
#define POOL_F32_5_0   (GUEST_R2 - 0x6384)   /* f32 5.0 */
#define QUIT_PROMPT_Y  (GUEST_R2 - 0x59C0)   /* f32 469.0: prompt position / size argument (f1) */
#define QUIT_MENU_PRIO (GUEST_R2 - 0x59BC)   /* f32 30300.0: window priority of the side menu (f1) */

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }


/** 80032AEC PSO3_TEffHit_Dtor (22 instructions). Destructor: r3 = object (may be 0), r4 = flags (>0: free the memory).
 * Sets the vtable at +0x18, runs TEffect_Dtor(self, 0) and frees the object when the flags are positive. Returns self. */
void port_TEffHit_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];  /* callee-saved r30 / r31 */
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TEffHit);
        guest_call(ctx, PSO3_TEffect_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80032B44 PSO3_TEffHit_Ctor (23 instructions). Constructs a hit effect: base TEffect constructor, vtable fields, copies the
 *  position vector (r4) to +0x20 and clears +0x70. r3 = self, r4 = pointer to a Vec3. Returns self. */
void port_TEffHit_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pos = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = pos;
    guest_call(ctx, PSO3_TEffect_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TEffHit);
    g_w32(ctx, self, g_u32(ctx, G_VTBL_PTR_TEFFHIT));
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + EFFHIT_POS, pos);
    g_w32(ctx, self + EFFHIT_FIELD70, 0);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8005A4C0 PSO3_TObjEZBoneRotBase_Dtor (22 instructions). Destructor: when self is non-null set the vtable (+0x18) to the
 * base class table, run PSO3_TObject_Dtor(self, 0) and free self when the delete flag (arg4 as s16) is > 0. Returns self. */
void port_TObjEZBoneRotBase_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjEZBoneRotBase);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0)
            guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800A39B8 PSO3_Record_ClearBlock (68 instructions). Zeroes the 0x270-byte record block `block` (arg r4; r3 is
 *  ignored), then, when bit 0 of the u16 at r13-0x5814 is set, initialises each sub-array of the block through the
 *  SDK helpers (0x803A4738 ...) and the three 0x40-byte tables. Returns 0. */
void port_Record_ClearBlock(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    const u32 block = ctx->gpr[4];
    ctx->gpr[31] = block;
    /* clear the whole block */
    guest_call(ctx, SDK_memset, block, 0, RECBLK_SIZE);         /* memset(block, 0, 0x270) */
    /* bit 0 of the global flags clear: nothing else to do */
    if (!(g_u16(ctx, SMALL_DATA(SD_RECORD_FLAGS)) & 1)) {
        ctx->gpr[3] = 0;
    } else {
        /* initialise each sub-array through the SDK helpers, then the three 0x40-byte tables */
        guest_call(ctx, 0x803A4738u, block + RECBLK_ARR_04, 0x80);
        guest_call(ctx, 0x803A4870u, block + RECBLK_ARR_84, 0x20);
        guest_call(ctx, 0x803A49A8u, block + RECBLK_ARR_164);
        guest_call(ctx, 0x803A4A6Cu, block + RECBLK_ARR_168);
        guest_call(ctx, 0x803A560Cu, block + RECBLK_ARR_16C, 0x20);
        guest_call(ctx, 0x803A5744u, block + RECBLK_ARR_18C, 0x40);
        guest_call(ctx, 0x803A587Cu, block + RECBLK_ARR_1CC, 0x40);
        guest_call(ctx, 0x803A59B4u, block + RECBLK_ARR_20C, 0x20);
        guest_call(ctx, 0x803A5AECu, block + RECBLK_ARR_22C, 0x20);
        guest_call(ctx, SDK_memset, sp + STK_RECBLK_TMP20, 0, 0x20);           /* memset(local 0x20 bytes) */
        guest_call(ctx, SDK_memset, sp + STK_RECBLK_TMP40, 0, 0x40);        /* memset(local 0x40 bytes) */
        guest_call(ctx, 0x803A4C00u, sp + STK_RECBLK_TMP20, 0x20);
        guest_call(ctx, 0x803A4D54u, 0, block + RECBLK_ARR_A4, 0x40);
        guest_call(ctx, 0x803A4D54u, 1, block + RECBLK_ARR_E4, 0x40);
        guest_call(ctx, 0x803A4D54u, 2, block + RECBLK_ARR_124, 0x40);
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x70);
}

/** 800D2018 PSO3_Sub6x2C_TalkToNpc (53 instructions). Handles the 0x6x 0x2C "talk to NPC" subcommand: builds a default 0x2C
 *  record, fills it from the packet (r3), byte-swaps it, validates it, then stores the two shorts / two floats / one float
 *  into the target player's sub-object (+0x730), sets flag 1 and, when the player is in the current scene and flag 4 is
 *  clear, spawns the hold-effect object. */
void port_Sub6x2C_TalkToNpc(CPUState* ctx) {
    const u32 packet = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 rec = sp + STK_TALK_REC;                                  /* local 0x2C record */
    ctx->gpr[31] = packet;
    /* build the default record, fill it from the packet, byte-swap it and validate it */
    guest_call(ctx, PSO3_Record_SetDefaults2c, rec);
    guest_call(ctx, PSO3_TObjPlayer_CopySubHeaderRet_Thunk, rec, packet);
    guest_call(ctx, PSO3_ByteSwapVec2AndHeader, rec);
    if (guest_call(ctx, PSO3_SubCmd_ValidateFieldObjTargetAndCamera, rec) != 0) {
        /* store the values in the target player's sub-object */
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u16(ctx, sp + STK_TALK_SLOT)); /* PSO3_TObjPlayer_GetBySlot(slot) */
        ctx->gpr[31] = player;
        if (player != 0) {
            guest_call(ctx, PSO3_Object_SetHalf2B, player + NPC_SUBOBJ, (u32)g_s16(ctx, sp + STK_TALK_HALF_E));  /* SetHalf2B */
            guest_call(ctx, PSO3_Object_SetHalf0E, player + NPC_SUBOBJ, (u32)g_s16(ctx, sp + STK_TALK_HALF_C));  /* SetHalf0E */
            set_fpr(ctx, 1, g_f32(ctx, sp + STK_TALK_F10));
            set_fpr(ctx, 2, g_f32(ctx, sp + STK_TALK_F14));
            guest_call(ctx, PSO3_Object_StoreVec2AtC, player + NPC_SUBOBJ);    /* StoreVec2AtC (f1, f2) */
            set_fpr(ctx, 1, g_f32(ctx, sp + STK_TALK_F18));
            guest_call(ctx, PSO3_Object_SetFloat8C, player + NPC_SUBOBJ);    /* SetFloat8C (f1) */
            guest_call(ctx, PSO3_TObjPlayer_OrFlags334, player, 1);
            if (guest_call(ctx, PSO3_TObjPlayer_TestFlag334_4, player) == 0) { /* TestFlag334_4 */
                if (guest_call(ctx, PSO3_TObjPlayer_IsInCurrentSceneObj, player) != 0) {  /* IsInCurrentSceneObj */
                    guest_call(ctx, PSO3_TObjEneHoldEffect_Spawn, player, (u32)g_s16(ctx, sp + STK_TALK_HALF_E), (u32)g_s16(ctx, sp + STK_TALK_HALF_C)); /* HoldEffect_Spawn */
                }
            }
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 800D26C0 PSO3_Flags_AndNotViaThunk8 (11 instructions). Loads the pointer at +0x424 of r3; when it is not 0 calls
 * PSO3_Flags_AndNot_Thunk8 with it. Returns that call's r3 (or 0). */
void port_Flags_AndNotViaThunk8(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    (void)port_frame_enter(ctx, 0x10);
    const u32 target = g_u32(ctx, self + FLAGOBJ_TARGET);
    ctx->gpr[3] = target;
    if (target != 0) guest_call(ctx, PSO3_Flags_AndNot_Thunk8, target);
    port_frame_leave(ctx, 0x10);
}

/** 800D26EC PSO3_Flags_AndNot_Thunk8 (10 instructions). Tail-style thunk: PSO3_Flags_AndNot(self + 0x1C, 1); returns its r3. */
void port_Flags_AndNot_Thunk8(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[3] = guest_call(ctx, PSO3_Flags_AndNot_8001967C, self + FLAGOBJ_FLAGS, 1);
    port_frame_leave(ctx, 0x10);
}

/** 800DE290 PSO3_ByteSwap16At2And32Alt31 (13 instructions). Byte-swaps the 16-bit value at +2 and the 32-bit value at +4
 * of the record in r3 (through the two callees). Returns the second callee's r3. */
void port_ByteSwap16At2And32Alt31(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* byte-swap the 16-bit field at +2, then the 32-bit field at +4 */
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + PKT_WORD_4);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800FEE94 PSO3_Object_SetStateAndNotify (20 instructions). Stores self in the global at r13-0x5518, clears r13-0x5520,
 * sets r13-0x551C to 1, then calls virtual method 3 (vtable +0xC) of the object held in r13-0x5514 (if any). */
void port_Object_SetStateAndNotify(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 listener = g_u32(ctx, SMALL_DATA(SD_NOTIFY_LISTENER));
    g_w32(ctx, SMALL_DATA(SD_NOTIFY_OWNER), self);
    g_w32(ctx, SMALL_DATA(SD_NOTIFY_CLEARED), 0);
    g_w32(ctx, SMALL_DATA(SD_NOTIFY_ACTIVE), 1);
    ctx->gpr[4] = 0;
    ctx->gpr[0] = 1;
    ctx->gpr[5] = listener;
    /* notify the listener: virtual method 3 */
    if (listener != 0) {
        const u32 vtable = g_u32(ctx, listener + OBJ_VTABLE);
        const u32 method = g_u32(ctx, vtable + VTBL_NOTIFY);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        ctx->gpr[3] = listener;
        ctx->gpr[3] = guest_call(ctx, method, listener);
    }
    port_frame_leave(ctx, 0x10);
}

/** 80145BC0 PSO3_TTecFoieZondeBase_Dtor (29 instructions). Destructor: when self is non-null set the vtable (+0x18), free the
 * buffer at +0x128 (PSO3_TObj_FreeBuffers9C, then clear the field), run PSO3_TEffect_Dtor(self, 0) and free self when the
 * delete flag (arg4 as s16) is > 0. Returns self. */
void port_TTecFoieZondeBase_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, G_TTECFOIEZONDEBASE_VTABLE /* lis -0x7fba; addi -0x6490 */);
        const u32 buffer = g_u32(ctx, self + FOIE_HELPER);
        if (buffer != 0) {
            guest_call(ctx, PSO3_TObj_FreeBuffers9C, buffer);
            g_w32(ctx, self + FOIE_HELPER, 0);
        }
        guest_call(ctx, PSO3_TEffect_Dtor, self, 0);
        if ((s16)flags > 0)
            guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80145ECC PSO3_TTecFoieZondeBase_Ctor (142 instructions). Constructs the Foie/Zonde technique effect: r3 = self, r4 = owner
 *  object (+0x1C), r5 = pointer to the start position Vec3, r6 = yaw angle (+0x58), r7 = technique level (clamped 0..30).
 *  Builds the direction vector from sin/cos of the angle, its pitch/yaw angles, and allocates the hit-volume helper. Returns self. */
void port_TTecFoieZondeBase_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], owner = ctx->gpr[4], posPtr = ctx->gpr[5], angle = ctx->gpr[6], level = ctx->gpr[7];
    /* callee-saved registers r27..r31 are used by the original, so they are saved and restored */
    const u32 old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    ctx->gpr[27] = owner;
    ctx->gpr[28] = posPtr;
    ctx->gpr[29] = angle;
    ctx->gpr[30] = level;
    guest_call(ctx, PSO3_TEffect_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, G_TTECFOIEZONDEBASE_VTABLE /* lis -0x7fba; addi -0x6490 */);
    guest_call(ctx, PSO3_Object_ProcessI, self + FOIE_SUBOBJ);
    g_w16(ctx, self + TEC_TARGET_ID, 0xFFFFu);
    write_f32(ctx, self + TEC_POS, g_f32(ctx, posPtr));
    write_f32(ctx, self + TEC_POS + 4, g_f32(ctx, posPtr + 4));
    write_f32(ctx, self + TEC_POS + 8, g_f32(ctx, posPtr + 8));
    write_f32(ctx, self + FOIE_FLOATS_3C, g_f32(ctx, POOL_F32_1_0));
    write_f32(ctx, self + FOIE_FLOATS_3C + 4, g_f32(ctx, POOL_F32_1_0));
    write_f32(ctx, self + FOIE_FLOATS_3C + 8, g_f32(ctx, POOL_F32_1_0));
    write_f32(ctx, self + FOIE_FLOAT_74, g_f32(ctx, POOL_F32_0_0));
    g_w32(ctx, self + TEC_TARGET, owner);
    if ((s32)level < 0) g_w16(ctx, self + TTEC_TECH_LEVEL, 0);
    else if ((s32)level >= 0x1E) g_w16(ctx, self + TTEC_TECH_LEVEL, 0x1E);
    else g_w16(ctx, self + TTEC_TECH_LEVEL, level);
    guest_call(ctx, PSO3_Tech_LevelToTier, (u32)g_s16(ctx, self + TTEC_TECH_LEVEL));
    g_w16(ctx, self + TEC_KIND, ctx->gpr[3]);
    const float one = g_f32(ctx, POOL_F32_1_0);   /* f32 1.0 */
    write_f32(ctx, self + FOIE_FLOATS_2C, one);
    write_f32(ctx, self + FOIE_FLOATS_2C + 4, one);
    write_f32(ctx, self + FOIE_FLOATS_2C + 8, one);
    write_f32(ctx, self + FOIE_FLOATS_2C + 12, one);
    g_w32(ctx, self + FOIE_ANGLE_54, 0);
    g_w32(ctx, self + FOIE_YAW, angle);
    g_w32(ctx, self + FOIE_ANGLE_54, 0);
    write_f32(ctx, self + FOIE_FLOAT_12C, g_f32(ctx, POOL_F32_4_0));
    write_f32(ctx, self + TTEC_PARAM_64, g_f32(ctx, POOL_F32_3_0));
    write_f32(ctx, self + TTEC_PARAM_70, g_f32(ctx, POOL_F32_30_0));
    /* direction = (sin yaw, 0, cos yaw) */
    guest_call(ctx, PSO3_Nj_Sin_80384780, g_u32(ctx, self + FOIE_YAW));         /* PSO3_Nj_Sin -> f1 */
    write_f32(ctx, self + FOIE_DIR, ctx->fpr[1]);
    write_f32(ctx, self + FOIE_DIR + 4, g_f32(ctx, POOL_F32_0_0));
    guest_call(ctx, PSO3_Nj_Cos_8038479C, g_u32(ctx, self + FOIE_YAW));         /* PSO3_Nj_Cos -> f1 */
    write_f32(ctx, self + FOIE_DIR + 8, ctx->fpr[1]);
    guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, self + FOIE_DIR);                     /* PSO3_Nj_Vec3_Length -> f1 */
    {
        const double expect = g_f32(ctx, POOL_F32_0_0);   /* NOTE: compares the length with 0.0 (as the original does) */
        if (!(expect == ctx->fpr[1])) guest_call(ctx, PSO3_Nj_Vec3_Normalize, self + FOIE_DIR);
    }
    guest_call(ctx, PSO3_Vec3_ToAngles_8009F874, self + FOIE_DIR, self + FOIE_ANGLE_54, self + FOIE_ANGLE_5C);
    write_f32(ctx, self + FOIE_HIT_VEC, g_f32(ctx, POOL_F32_0_0));
    write_f32(ctx, self + FOIE_HIT_VEC + 4, g_f32(ctx, POOL_F32_0_0));
    write_f32(ctx, self + FOIE_HIT_VEC + 8, g_f32(ctx, POOL_F32_0_0));
    if ((guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, g_u32(ctx, self + TEC_TARGET)) & 0xFFFFu) < 4) {
        if (guest_call(ctx, PSO3_Get0_800121c4, g_u32(ctx, self + TEC_TARGET) + PLAYER_ENTRY828) != 0)
            write_f32(ctx, self + FOIE_HIT_VEC + 8, g_f32(ctx, POOL_F32_M10_0));
    }
    write_f32(ctx, self + FOIE_FLOAT_108, g_f32(ctx, POOL_F32_5_0));
    write_f32(ctx, self + FOIE_FLOAT_10C, g_f32(ctx, POOL_F32_1_0));
    set_fpr(ctx, 1, g_f32(ctx, POOL_F32_5_0));
    g_w32(ctx, self + FOIE_WORD_110, 1);
    if ((guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, g_u32(ctx, self + TEC_TARGET)) & 0xFFFFu) < 4) {
        if (guest_call(ctx, PSO3_Get0_800121c4, g_u32(ctx, self + TEC_TARGET) + PLAYER_ENTRY828) != 0)
            g_w32(ctx, self + FOIE_FLAGS_114, 0x00040007u);
        else
            g_w32(ctx, self + FOIE_FLAGS_114, 0x00040107u);
    } else {
        g_w32(ctx, self + FOIE_FLAGS_114, 0x00040007u);
    }
    u32 helper = guest_call(ctx, PSO3_Heap_Alloc_80134514, FOIE_HELPER_SIZE);
    if (helper) helper = guest_call(ctx, PSO3_TObjFieldBase_Ctor, helper, self);
    g_w32(ctx, self + FOIE_HELPER, helper);
    helper = g_u32(ctx, self + FOIE_HELPER);
    ctx->gpr[3] = helper;
    if (helper) guest_call(ctx, PSO3_TObjFieldBase_AllocVolumes, helper, self + FOIE_HIT_VEC, 1);
    ctx->gpr[3] = self;
    ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8016D09C PSO3_Widget_SetByte18AndRefresh_Thunk (18 instructions). Sets the 0x40 and 0x80 bits of the halfword at +0x74 and,
 *  if the child widget at +0x84 exists, clears its byte 0x18 and refreshes it. r3 = self. */
void port_Widget_SetByte18AndRefresh_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Object_Set74Bit40B, self);
    guest_call(ctx, PSO3_Object_Set74Bit80B, self);
    ctx->gpr[3] = g_u32(ctx, self + WIDGET_CHILD);
    if (ctx->gpr[3] != 0)
        guest_call(ctx, PSO3_Widget_SetByte18AndRefresh, ctx->gpr[3], 0);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801791F8 PSO3_TWindowSubGameEnd_ShowQuitPrompt (107 instructions). Deletes the old prompt window (+0x28), picks the quit
 *  prompt text (scene 0xF: battle variants, else default) and creates a yes/no prompt; in the battle cases it builds a
 *  two-entry side menu (state 2), otherwise a plain popup with the cursor on "no" (state 1). r3 = self. */
void port_TWindowSubGameEnd_ShowQuitPrompt(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 text, menuMode;
    ctx->gpr[29] = self;
    if (g_u32(ctx, self + GAMEEND_PROMPT) != 0) {
        guest_call(ctx, PSO3_UIObject_DeleteWrap, g_u32(ctx, self + GAMEEND_PROMPT));
        g_w32(ctx, self + GAMEEND_PROMPT, 0);
    }
    menuMode = 0;
    if (guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8) == 0xF) {
        if (g_s32(ctx, G_STORY_MODE_WORD_EZ) == 4) {
            text = guest_call(ctx, PSO3_Text_GetGroup2, 0x6C);
            menuMode = 1;
        } else if (guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4) != 0) {
            text = guest_call(ctx, PSO3_Text_GetGroup2, 0x6B);
            menuMode = 1;
        } else {
            text = guest_call(ctx, PSO3_Text_GetGroup2, 0x6A);
        }
    } else {
        text = guest_call(ctx, PSO3_Text_GetGroup2, 0x69);
    }
    ctx->gpr[31] = text;
    ctx->gpr[30] = menuMode;
    g_w32(ctx, self + GAMEEND_PROMPT, guest_call(ctx, PSO3_TWindowMessageYesNo_Create, self, g_u32(ctx, self + GAMEEND_ARG5)));
    if (menuMode) {
        u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, 0x17);
        set_fpr(ctx, 1, g_f32(ctx, QUIT_PROMPT_Y));
        guest_call(ctx, PSO3_TWindowSub_EnsureSingleItemMenu, g_u32(ctx, self + GAMEEND_PROMPT), text, pos);
        const u32 menu = guest_call(ctx, PSO3_TWindowMenu_Create, 0, 2, g_u32(ctx, self + GAMEEND_ARG5));
        ctx->gpr[30] = menu;
        u32 s = guest_call(ctx, PSO3_Text_GetGroup2, 0x6E);
        guest_call(ctx, PSO3_TWindow_AddItem, menu, s, 6, 5);
        s = guest_call(ctx, PSO3_Text_GetGroup2, 0x6D);
        guest_call(ctx, PSO3_TWindow_AddItem, menu, s, 6, 3);
        guest_call(ctx, PSO3_TWindowMenu_FitToEntries, menu);
        guest_call(ctx, PSO3_TWindow_LayoutEntriesScroll, menu);
        guest_call(ctx, PSO3_TWindow_SetFlag74Bit0, menu);
        set_fpr(ctx, 1, g_f32(ctx, QUIT_MENU_PRIO));
        guest_call(ctx, PSO3_TWindowBase_SetPriorityAndReinsert, menu);
        guest_call(ctx, PSO3_Vec2_Copy_Thunk7_Thunk, g_u32(ctx, self + GAMEEND_PROMPT), menu);
        g_w32(ctx, self + GAMEEND_STATE, 2);
    } else {
        u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, 0x17);
        set_fpr(ctx, 1, g_f32(ctx, QUIT_PROMPT_Y));
        guest_call(ctx, PSO3_Popup_CreateYesNo0, g_u32(ctx, self + GAMEEND_PROMPT), text, pos);
        guest_call(ctx, PSO3_TWindowSub_SetMenuCursor, g_u32(ctx, self + GAMEEND_PROMPT), 1);
        g_w32(ctx, self + GAMEEND_STATE, 1);
    }
    guest_call(ctx, PSO3_WindowRef_SetFlag10, g_u32(ctx, self + GAMEEND_PROMPT));
    guest_call(ctx, PSO3_TWindowSub_SetBothFlag19, g_u32(ctx, self + GAMEEND_PROMPT));
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8017960C PSO3_TWindowSubGameEnd_Ctor (24 instructions). Constructs the window: base ctor, vtable pointers, stores the two
 *  ctor arguments at +0x24 / +0x20 and clears +0x28 / +0x1C. Returns self. */
void port_TWindowSubGameEnd_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self; ctx->gpr[30] = arg4; ctx->gpr[31] = arg5;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4, arg5);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowSubGameEnd);
    g_w32(ctx, self, g_u32(ctx, G_TWINDOWSUBGAMEEND_CLASS_NAME_PTR));
    g_w32(ctx, self + GAMEEND_ARG4, arg4);
    g_w32(ctx, self + GAMEEND_ARG5, arg5);
    g_w32(ctx, self + GAMEEND_PROMPT, 0);
    g_w32(ctx, self + GAMEEND_STATE, 0);
    ctx->gpr[3] = self;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8017D698 PSO3_TWindowSubSymbolChat_ApplyPartsSetCorner (25 instructions). Reads two signed halfwords from the parts object
 *  (+0x50: +0x6E, +0x70) and forwards the window's flags to PSO3_PlayerSlot_SetPackedFlags. r3 = self. */
void port_TWindowSubSymbolChat_ApplyPartsSetCorner(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    const u32 a = (u32)g_s16(ctx, g_u32(ctx, self + SYMCHAT_PARTS) + PARTS_HALF_6E);   /* PSO3_Object_GetSignedHalf6e */
    ctx->gpr[31] = a;
    const u32 b = (u32)g_s16(ctx, g_u32(ctx, self + SYMCHAT_PARTS) + PARTS_HALF_70);   /* PSO3_Object_GetSignedHalf70 */
    ctx->gpr[3] = b;
    const u32 r5 = (u32)g_s8(ctx, SMALL_DATA(SD_SYMCHAT_BYTE));
    const u32 r3 = g_u32(ctx, self + SYMCHAT_ARG_28);
    const u32 r4 = (u32)g_s16(ctx, self + SYMCHAT_HALF_1E);
    const u32 r7 = g_u32(ctx, SMALL_DATA(SD_SYMCHAT_WORD_A));
    const u32 r6 = a + (b << 1);
    const u32 r8 = g_u32(ctx, SMALL_DATA(SD_SYMCHAT_WORD_B));
    guest_call(ctx, PSO3_PlayerSlot_SetPackedFlags, r3, r4, r5, r6, r7, r8);
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80181418 PSO3_Window_SetModeC0 (16 instructions). Window `self` (r3): stores `arg4` (r4) at +0x7C, mode 0xC0 at
 *  +0x7A, recomputes the +0x78 value (Compute78From7a) and sets byte +0x75 to 1. */
void port_Window_SetModeC0(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    g_w32(ctx, self + WIN_ARG_7C, arg4);
    g_w16(ctx, self + WIN_MODE_7A, WIN_MODE_C0);
    guest_call(ctx, PSO3_Window_Compute78From7a, self);
    g_w8(ctx, self + WIN_BYTE_75, 1);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80181A30 PSO3_TWindowSubSymbolChatPartsSet_UpdatePreview_Thunk (13 instructions). Stores arg (+0x74), 0 (+0x78), sets the
 *  dirty byte +0x6D = 1 and calls UpdatePreviewParts(self, arg, 0). */
void port_TWindowSubSymbolChatPartsSet_UpdatePreview_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, self + PREVIEW_VALUE_78, 0);
    g_w32(ctx, self + PREVIEW_ARG_74, arg4);
    g_w8(ctx, self + PREVIEW_DIRTY_6D, 1);
    guest_call(ctx, PSO3_TWindowSubSymbolChatPartsSet_UpdatePreviewParts, self, arg4, 0);
    port_frame_leave(ctx, 0x10);
}

/** 8019456C PSO3_Object_FreeTwo (18 instructions). Calls PSO3_Object_Set30Bit8000 on the pointers at +0x20 and +0x24 of
 * r3 when they are not 0. Returns the last callee's r3, or 0 when the +0x24 pointer is 0. */
void port_Object_FreeTwo(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 first = g_u32(ctx, self + FREETWO_FIRST);
    ctx->gpr[3] = first;
    if (first != 0) guest_call(ctx, PSO3_Object_Set30Bit8000, first);
    const u32 second = g_u32(ctx, self + FREETWO_SECOND);
    ctx->gpr[3] = second;
    if (second != 0) guest_call(ctx, PSO3_Object_Set30Bit8000, second);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801986C0 PSO3_TOBiwaMushi_Create (18 instructions). Allocates 0x100 bytes and constructs a TOBiwaMushi with
 *  `arg` (r3) in it; returns the object, or 0 when the allocation failed. */
void port_TOBiwaMushi_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x100);
    if (obj) obj = guest_call(ctx, PSO3_TOBiwaMushi_Ctor, obj, arg);
    ctx->gpr[3] = obj;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8019884C PSO3_TOBiwaMushi_Ctor (114 instructions). Constructs the dragonfly-derived object `self` (r3) with
 *  argument `arg` (r4): sets vtable 0x804667F8, runs virtual method +0x1C, loads the model entry / motion from the
 *  BinModel at r13-0x4DC0 and derives the animation timing fields (+0xB4..+0xC4, +0xEC..+0xFC) from the motion
 *  and two random numbers. Returns self. Host effect: consumes one rand(). */
void port_TOBiwaMushi_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[31] = self;
    ctx->gpr[30] = arg;
    guest_call(ctx, PSO3_TODragonfly_Ctor, self, arg);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TOBiwaMushi);
    g_w32(ctx, self + 0, g_u32(ctx, G_CLASSNAME_TOBIWAMUSHI));
    {
        const u32 vtable = g_u32(ctx, self + OBJ_VTABLE);
        const u32 method = g_u32(ctx, vtable + VTBL_BIWA_INIT);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, self, arg);
    }
    /* look up the model entry, aux value and motion in the BinModel */
    u32 bin = g_u32(ctx, SMALL_DATA(SD_BIN_MODEL));
    g_w32(ctx, self + BIWA_ENTRY, guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, bin, 0));
    bin = g_u32(ctx, SMALL_DATA(SD_BIN_MODEL));
    g_w32(ctx, self + BIWA_ENTRY_AUX, guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, bin, 0));
    bin = g_u32(ctx, SMALL_DATA(SD_BIN_MODEL));
    g_w32(ctx, self + BIWA_MOTION, guest_call(ctx, PSO3_BinModel_GetMotion, bin, 0));

    /* animation timing from the motion length (int -> float conversions as the game does them) */
    const double bias1 = read_f64(ctx, F64_I2F_UNSIGNED);
    const double bias2 = read_f64(ctx, F64_I2F_SIGNED);
    const u32 motion = g_u32(ctx, self + BIWA_MOTION);
    g_w32(ctx, sp + STK_I2F_A, F64_HI_2_52);
    g_w32(ctx, sp + STK_I2F_A + 4, g_u32(ctx, motion + 4));
    const double f7 = g_f32(ctx, POOL_F32_1_0_B);
    const double f6 = g_f32(ctx, POOL_F32_1_1);
    const double f0a = g_f32(ctx, POOL_F32_500_0);
    const double f5 = g_f32(ctx, POOL_F32_0_1);
    const double f1c = g_f32(ctx, POOL_F32_30_0_B);
    const double f2c = g_f32(ctx, POOL_F32_360_0);
    const double f3c = g_f32(ctx, POOL_F32_ANGLE_PER_DEG);
    double v = (float)(read_f64(ctx, sp + STK_I2F_A) - bias1);
    v = (float)(v - f7);
    write_f32(ctx, self + BIWA_FLOAT_B4, v);
    write_f32(ctx, self + BIWA_FLOAT_B8, f6);
    write_f32(ctx, self + BIWA_FLOAT_C0, f0a);
    g_w32(ctx, sp + STK_I2F_B, F64_HI_2_52);
    {
        const u32 entry = g_u32(ctx, g_u32(ctx, self + BIWA_ENTRY) + 4);
        write_f32(ctx, self + BIWA_FLOAT_C4, g_f32(ctx, entry + 0x14));
    }
    g_w32(ctx, self + BIWA_WORD_AC, 0);
    g_w32(ctx, sp + STK_I2F_B + 4, g_u32(ctx, self + BIWA_INT_84) ^ 0x80000000u);
    double t = (float)(read_f64(ctx, sp + STK_I2F_B) - bias2);
    double r;
    if (!ppc_fma(ctx, f5, t, f7, true, false, false, &r)) r = 0;  /* fmadds f0 = f5*f0 + f7 */
    write_f32(ctx, self + BIWA_FLOAT_F4, r);
    t = g_f32(ctx, self + BIWA_FLOAT_F4);
    t = (float)(f1c / t);
    t = (float)(f2c / t);
    t = (float)(f3c * t);
    {   /* fctiwz f0; stfd f0, 0x18(r1); lwz r0, 0x1c(r1) */
        u64 bits;
        if (ppc_fctiw(ctx, t, true, &bits)) {
            g_w32(ctx, sp + STK_F2I_A, (u32)(bits >> 32));
            g_w32(ctx, sp + STK_F2I_A + 4, (u32)bits);
        } else {
            union { double d; u64 u; } x = { t };
            g_w32(ctx, sp + STK_F2I_A, (u32)(x.u >> 32));
            g_w32(ctx, sp + STK_F2I_A + 4, (u32)x.u);
        }
    }
    g_w32(ctx, self + BIWA_WORD_F8, g_u32(ctx, sp + STK_F2I_A + 4));

    /* random angle (+0xFC) and the speed / offset derived from it */
    const u32 rnd = guest_call(ctx, SDK_rand);                 /* rand() */
    g_w32(ctx, sp + STK_I2F_C + 4, rnd ^ 0x80000000u);
    g_w32(ctx, sp + STK_I2F_C, F64_HI_2_52);
    const double g0 = g_f32(ctx, POOL_F32_1_OVER_32768);
    const double g3 = g_f32(ctx, POOL_F32_360_0);
    const double g1 = g_f32(ctx, POOL_F32_ANGLE_PER_DEG);
    const double g2 = g_f32(ctx, POOL_F32_0_1);
    const double g0b = g_f32(ctx, POOL_F32_1_0_B);
    double u = (float)(read_f64(ctx, sp + STK_I2F_C) - bias2);
    g_w32(ctx, sp + STK_I2F_D, F64_HI_2_52);
    u = (float)(g0 * u);
    u = (float)(g3 * u);
    u = (float)(g1 * u);
    {   /* fctiwz f1; stfd f1, 0x28(r1); lwz r0, 0x2c(r1) */
        u64 bits;
        if (ppc_fctiw(ctx, u, true, &bits)) {
            g_w32(ctx, sp + STK_F2I_B, (u32)(bits >> 32));
            g_w32(ctx, sp + STK_F2I_B + 4, (u32)bits);
        } else {
            union { double d; u64 x; } x = { u };
            g_w32(ctx, sp + STK_F2I_B, (u32)(x.x >> 32));
            g_w32(ctx, sp + STK_F2I_B + 4, (u32)x.x);
        }
    }
    g_w32(ctx, self + BIWA_WORD_FC, g_u32(ctx, sp + STK_F2I_B + 4));
    g_w32(ctx, sp + STK_I2F_D + 4, g_u32(ctx, self + BIWA_INT_88) ^ 0x80000000u);
    const double w = (float)(read_f64(ctx, sp + STK_I2F_D) - bias2);
    if (!ppc_fma(ctx, g2, w, g0b, true, false, false, &r)) r = 0; /* fmadds f0 = f2*f1 + f0 */
    write_f32(ctx, self + BIWA_FLOAT_EC, r);
    guest_call(ctx, PSO3_Nj_Sin_80384780, g_u32(ctx, self + BIWA_WORD_FC));       /* PSO3_Nj_Sin: result in f1 */
    const double s = (float)(g_f32(ctx, self + BIWA_FLOAT_EC) * ctx->fpr[1]);
    write_f32(ctx, self + BIWA_FLOAT_F0, s);
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x40);
}

/** 8019ED0C PSO3_TAdChrSelPlyPlateGC_MoveGridCursor (166 instructions). Character-select plate grid cursor (cells in a 5x? table
 * at 0x80466B58, 0x14 bytes per row, border of 1): arg4 = column, arg5 = row, arg6 = column step, arg7 = row step, arg8 = depth.
 * Cell value 1: play the cursor SE and store the new column (self+0x4EC) and row (self+0x4AC table). Cell 0: step again
 * through the neighbour table at 0x80412038 (recursion, depth-1). Cell -1: wrap/search for a usable cell (recursion with depth 4). */
void port_TAdChrSelPlyPlateGC_MoveGridCursor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], col = ctx->gpr[4], row = ctx->gpr[5], dcol = ctx->gpr[6], drow = ctx->gpr[7], depth = ctx->gpr[8];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    u32 dir = ctx->gpr[12];                         /* r12: only set when a step is +-1; otherwise the caller's leftover */
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 table = PLATE_GRID_TABLE;                  /* lis -0x7fba; addi 0x6b58 */
    const u32 col1 = col + 1, row1 = row + 1;
    ctx->gpr[29] = self;
    ctx->gpr[31] = col1;
    ctx->gpr[30] = row1;
    if ((s32)drow == -1) dir = 0;
    if ((s32)drow == 1) dir = 1;
    if ((s32)dcol == -1) dir = 2;
    if ((s32)dcol == 1) dir = 3;
    const u32 nrow = row1 + drow, ncol = col1 + dcol;
    const u32 cell = g_u32(ctx, table + nrow * GRID_ROW_BYTES + ncol * 4);
    /* cell 1: free target, move the cursor there */
    if (cell == 1) {
        ctx->gpr[31] = ncol;
        ctx->gpr[30] = nrow;
        guest_call(ctx, PSO3_SE_Play_80130608, SE_PLATE_CURSOR, 0, 0, 0);
        g_w32(ctx, self + PLATE_SEL_COL, ncol - 1);
        const u32 slot = g_u32(ctx, SMALL_DATA(SD_PLATE_SLOT));
        const u32 addr = self + slot * CHRSEL_PLATE_STRIDE + g_u32(ctx, self + PLATE_SEL_COL) * 4;
        g_w32(ctx, addr + PLATE_CELLS, nrow - 1);
        ctx->gpr[3] = addr;
    } else if (cell == 0) {
        /* cell 0: blocked, follow the neighbour table and try again one level deeper */
        const u32 rec = PLATE_NEIGHBOR_TABLE + nrow * NEIGHBOR_ROW_BYTES + ncol * NEIGHBOR_CELL_BYTES;
        u32 newcol = ncol, newrow = nrow;
        for (u32 i = 0; i < 4; i++)
            g_w32(ctx, sp + STK_NEIGHBOR + i * 4, g_u32(ctx, rec + i * 4));
        if ((s32)dir >= 2) {
            if ((s32)dir < 4)
                newcol += g_u32(ctx, sp + STK_NEIGHBOR + dir * 4);
        } else if ((s32)dir >= 0) {
            newrow += g_u32(ctx, sp + STK_NEIGHBOR + dir * 4);
        }
        newrow -= drow;
        newcol -= dcol;
        ctx->gpr[12] = dir;
        ctx->gpr[3] = guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_MoveGridCursor, self, newcol - 1, newrow - 1, dcol, drow, depth - 1);
    } else if (cell == 0xFFFFFFFFu) {
        /* cell -1: off the grid, search for a usable cell on the other side */
        if (drow != 0) {
            u32 empty = 0;
            for (u32 i = 0; i < 4; i++) {
                const u32 sel = g_u32(ctx, self + PLATE_SEL_COL);
                if (g_u32(ctx, table + sel * 4 + i * GRID_ROW_BYTES + GRID_ORIGIN_OFFSET) == 0xFFFFFFFFu)
                    empty++;
            }
            ctx->gpr[3] = 0x50;
            ctx->gpr[12] = dir;
            if (empty == 4)
                ctx->gpr[3] = guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_MoveGridCursor, self, (3 - col1) - 1, row1 - 1, dcol, drow, 4);
            else
                ctx->gpr[3] = guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_MoveGridCursor, self, ncol - 1, nrow - 1, dcol, drow, 4);
        } else {
            u32 empty = 0;
            const u32 colbase = table + ncol * 4;
            for (u32 i = 0; i < 4; i++) {
                if (g_u32(ctx, colbase + i * GRID_ROW_BYTES + GRID_ROW_BYTES) == 0xFFFFFFFFu)
                    empty++;
            }
            ctx->gpr[3] = 0x50;
            if (empty != 4) {
                u32 newcol;
                u32 newrow, stepcol = 0, steprow;
                if ((s32)col1 == 3) newcol = 2;
                else if ((s32)col1 > 3) newcol = 3 - col1;
                else if ((s32)col1 == 0) newcol = 1;
                else newcol = 3 - col1;
                if ((s32)row1 >= 3) { newrow = 5; steprow = (u32)-1; }
                else { newrow = 0; steprow = 1; }
                ctx->gpr[12] = dir;
                ctx->gpr[3] = guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_MoveGridCursor, self, newcol - 1, newrow - 1, stepcol, steprow, 4);
            }
        }
    } else {
        ctx->gpr[3] = table + nrow * GRID_ROW_BYTES;
    }
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 801A5A94 PSO3_Window_Close_Thunk7 (17 instructions). Stores arg4 in small data -0x4AC8, and if the window has a child
 *  (+0x6C) closes it and clears the pointer. r3 = the child pointer (0) or Window_Close's result. */
void port_Window_Close_Thunk7(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    g_w32(ctx, SMALL_DATA(SD_CLOSE_ARG), arg4);
    const u32 child = g_u32(ctx, self + WINDOW_CHILD);
    ctx->gpr[3] = child;
    if (child != 0) {
        guest_call(ctx, PSO3_Window_Close, child, arg4);
        g_w32(ctx, self + WINDOW_CHILD, 0);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801AEDF8 PSO3_TAdChrSelBSlotGC_ShowMsg15 (51 instructions). Drives the message windows of the character-select
 *  B slot `self` (r3) by the transition step (global r13-0x4CE0): step > 0x17 closes window +0x68 and sets state
 *  +0x1C = 0x11; step < 0xC closes window +0x40 and sets state 1; otherwise, when +0x24 > 10 and no window +0x68
 *  exists, creates the message window 0x15 in the parent scene (creating slot scene 2 when missing). */
void port_TAdChrSelBSlotGC_ShowMsg15(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    s32 step = (s32)guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetTransitionStep);                 /* GetTransitionStep */
    /* late in the transition: close the message window */
    if (step > BSLOT_STEP_LATE) {
        u32 win = g_u32(ctx, self + BSLOT_MSG_WINDOW);
        ctx->gpr[3] = win;
        if (win) {
            guest_call(ctx, PSO3_Window_Close, win);
            g_w32(ctx, self + BSLOT_MSG_WINDOW, 0);
        }
        g_w32(ctx, self + BSLOT_STATE, 0x11);
    } else {
        step = (s32)guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetTransitionStep, self);
        /* early in the transition: close the top window */
        if (step < BSLOT_STEP_EARLY) {
            u32 win = g_u32(ctx, self + BSLOT_TOP_WINDOW);
            ctx->gpr[3] = win;
            if (win) {
                guest_call(ctx, PSO3_Window_Close, win);
                g_w32(ctx, self + BSLOT_TOP_WINDOW, 0);
            }
            g_w32(ctx, self + BSLOT_STATE, 1);
        } else if ((s32)g_u32(ctx, self + BSLOT_COUNTER) > BSLOT_COUNTER_MIN && g_u32(ctx, self + BSLOT_MSG_WINDOW) == 0) {
            if (guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetParentScene) == 0)                /* GetParentScene */
                guest_call(ctx, PSO3_TAdChrSelASlot_GetOrCreateAndMark, 2);
            const u32 parent = guest_call(ctx, PSO3_TAdChrSelBSlotGC_GetParentScene);
            const u32 win = guest_call(ctx, PSO3_TAdChrSelASlotGC_CreateMessageWindow, parent, 1, BSLOT_MSG_ID);   /* CreateMessageWindow */
            g_w32(ctx, self + BSLOT_MSG_WINDOW, win);
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801B9CD8 PSO3_TAdTrialAgreementGC_Dtor (22 instructions). If self != 0: set the vtable at +0x18, run the base dtor
 *  (self, 0) and free self when the delete flag (arg4, signed 16 bit) is positive. Returns self. */
void port_TAdTrialAgreementGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self; ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdTrialAgreementGC);
        guest_call(ctx, PSO3_TAdAgreementBaseGC_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802015D4 (15 instructions). Clears the globals at r13-0x46B0 / r13-0x46AC and two 10-word tables at 0x804D69F8 and
 * 0x804D6A20 (stored alternately). Leaves r3 = 0x28. */
void port_h125_802015D4(CPUState* ctx) {
    g_w32(ctx, G_GLOBAL_LAPPY_MODEL, 0);
    g_w32(ctx, G_GLOBAL_LAPPY_46AC, 0);
    for (u32 i = 0; i < 10; i++) {
        g_w32(ctx, G_LAPPY_MODEL_TABLE /* lis -0x7fb3; addi 0x69f8 */ + i * 4, 0);
        g_w32(ctx, G_LAPPY_CLEAR_TABLE /* lis -0x7fb3; addi 0x6a20 */ + i * 4, 0);
    }
    ctx->gpr[3] = 40;
}

/** 80205F68 FUN_80205f68 (19 instructions). Clears the two small-data words r13-0x45D0 / r13-0x45CC and four
 *  6-word tables at 0x804D6AB0 + 0x00 / 0x18 / 0x30 / 0x48. Leaf; leaves r3 = 24. */
void port_h125_80205F68(CPUState* ctx) {
    const u32 base = G_SHARK_TABLES /* lis -0x7fb3; addi 0x6ab0 */;
    g_w32(ctx, G_SHARK_SHARED_MODEL, 0);
    g_w32(ctx, G_GLOBAL_SHARK_45CC, 0);
    for (u32 i = 0; i < 24; i += 4) {
        g_w32(ctx, base + SHARK_TABLE_2 + i, 0);
        g_w32(ctx, base + SHARK_TABLE_3 + i, 0);
        g_w32(ctx, base + SHARK_TABLE_0 + i, 0);
        g_w32(ctx, base + SHARK_TABLE_1 + i, 0);
    }
    ctx->gpr[0] = 6;
    ctx->gpr[3] = 24;
    ctx->gpr[4] = base + SHARK_TABLE_1;
    ctx->gpr[5] = base;
    ctx->gpr[6] = base + SHARK_TABLE_3;
    ctx->gpr[7] = base + SHARK_TABLE_2;
    ctx->gpr[8] = 0;
    ctx->ctr = 0;
}

/** 8022E8B8 PSO3_ByteSwap16At2And16Alt36_Send (13 instructions). Byte-swaps the packet fields, then sends the packet. r3 = packet. */
void port_ByteSwap16At2And16Alt36_Send(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = pkt;
    guest_call(ctx, PSO3_ByteSwap16At2And16Alt36, pkt);
    guest_call(ctx, PSO3_Packet_Send, pkt);                  /* PSO3_Packet_Send (network send) */
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80235630 PSO3_Rules_CheckInvalid (20 instructions). Copies the 5-word record at r3 into the stack (sp+8..sp+0x18) and
 * calls PSO3_Rules_CheckAndResetInvalid with the copy. Returns its r3. */
void port_Rules_CheckInvalid(CPUState* ctx) {
    const u32 src = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* copy the rules record to the stack, then check it */
    for (u32 i = 0; i < RULES_WORDS; i++) g_w32(ctx, sp + STK_RULES_COPY + 4 * i, g_u32(ctx, src + 4 * i));
    guest_call(ctx, PSO3_Rules_CheckAndResetInvalid, sp + STK_RULES_COPY);
    port_frame_leave(ctx, 0x20);
}

/** 8023B758 PSO3_Battle_EndPhaseAndSweep (69 instructions). Picks the player (arg4: 0 = +0x1C, 7..14 = table at +4+4*arg4),
 *  checks the move with CanMoveWithReachCopy, sends the 0x2C cost command, republishes the player state / card table and
 *  sweeps lapsed effects. Returns 1 on success, 0 on failure (error code stored at session +0x8C: -0x78 or the check's code). */
void port_Battle_EndPhaseAndSweep(CPUState* ctx) {
    const u32 self = ctx->gpr[3], which = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 player = 0;
    int ok = 1;
    ctx->gpr[29] = self; ctx->gpr[30] = arg5;
    if (which == 0) {
        player = g_u32(ctx, self + SESSION_CONTROLLED_CARD);
    } else if ((s32)which >= SLOT_FIELD_FIRST && (s32)which < SLOT_ASSIST) {
        player = g_u32(ctx, self + (which << 2) + 4);
    } else {
        ok = 0;
    }
    if (ok) ctx->gpr[31] = player;
    if (!ok || player == 0) {
        g_w32(ctx, g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + SERVER_COND_CTX) + CONDCTX_ERR_MOVE, (u32)ERR_BAD_PLAYER);
        ctx->gpr[3] = 0;
    } else {
        const u32 err = guest_call(ctx, PSO3_Card_CanMoveWithReachCopy_80238C40, player, arg5);
        if (err != 0) {
            g_w32(ctx, g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + SERVER_COND_CTX) + CONDCTX_ERR_MOVE, err);
            ctx->gpr[3] = 0;
        } else {
            guest_call(ctx, PSO3_Stub_Nop_T, self);
            guest_call(ctx, PSO3_Battle_SendCmd2CWithCost, player, arg5);            /* PSO3_Battle_SendCmd2CWithCost (host: network send) */
            guest_call(ctx, PSO3_Stub_Nop_U, self);
            guest_call(ctx, PSO3_Player_PublishState_8023BD98, self, 0);
            guest_call(ctx, PSO3_Player_PublishCardTable, self, 0);
            guest_call(ctx, PSO3_Battle_SendDemoCmd05, g_u32(ctx, self + SESSION_SERVER));
            guest_call(ctx, PSO3_Battle_SendAllPlayerSummaries_8023E610, g_u32(ctx, self + SESSION_SERVER));
            guest_call(ctx, PSO3_Battle_SweepAllLapsedEffects, g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + SERVER_RULES), player); /* SweepAllLapsedEffects */
            ctx->gpr[3] = 1;
        }
    }
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8023C044 PSO3_Player_SetCardFromHand (211 instructions). Puts card `card` from the hand into slot `slot`:
 *  arg r3 = player, r4 = card id, r5 = slot (7..14 = field/creature slots, 15 = assist), r6 = position bytes ptr,
 *  r7 = player index for the assist slot, r8 = skip-validation flag. Returns 1 on success, 0 on failure. */
void port_Player_SetCardFromHand(CPUState* ctx) {
    const u32 self = ctx->gpr[3], card = ctx->gpr[4], slot = ctx->gpr[5], posPtr = ctx->gpr[6];
    const u32 arg7 = ctx->gpr[7], skip = ctx->gpr[8];
    const u32 old25 = ctx->gpr[25], old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    u32 rec = 0;
    ctx->gpr[25] = slot; ctx->gpr[26] = skip; ctx->gpr[27] = arg7; ctx->gpr[28] = self;
    ctx->gpr[29] = card; ctx->gpr[30] = posPtr;
    if (skip == 0) {
        const u32 err = guest_call(ctx, PSO3_Board_ValidateCardPlacement, self, card, slot, posPtr);
        if (err != 0) {
            g_w32(ctx, g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + SERVER_COND_CTX) + DECK_RULES_RESULT, err);
            guest_call(ctx, PSO3_Player_PublishState_8023BD98, self, 0);
            ctx->gpr[3] = 0;
            goto out;
        }
    }
    {
        const s32 idx = (s32)guest_call(ctx, PSO3_List_FindShort6, self, card);
        if (idx >= 0) {
            g_w16(ctx, self + (u32)(idx << 1) + SESSION_HAND, 0xFFFF);
            guest_call(ctx, PSO3_CardList6_Compact, self);
        }
    }
    if (skip == 0) {
        const u32 sess = g_u32(ctx, self + SESSION_SERVER);
        const u32 cost = guest_call(ctx, PSO3_Card_ComputeSetCost, g_u32(ctx, sess + SERVER_COND_CTX), (u32)g_s16(ctx, self + SESSION_PLAYER_ID), card); /* ComputeSetCost */
        guest_call(ctx, PSO3_Session_SpendPool2_8023B5A8, self, cost);
    }
    guest_call(ctx, PSO3_CardHandle_GetSlotIndex_Thunk2, g_u32(ctx, self + SESSION_CARD_HANDLES), card);
    rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved_8023FB58, g_u32(ctx, self + SESSION_SERVER), card);
    ctx->gpr[31] = rec;
    {
        const s32 type = (s8)g_u8(ctx, rec + RECORD_TYPE);
        if (type == 4 || type < 2 || type >= 6) {
            /* nothing slot specific */
        } else if (type < 4) {                                 /* types 2, 3: creature / item card in slots 7..14 */
            const s32 n = (s32)slot - SLOT_FIELD_FIRST;
            if (n < 0 || n >= SLOT_FIELD_COUNT) { ctx->gpr[3] = 0; goto out; }
            const u32 holder = self + ((u32)n << 2);           /* r27 = player + n*4 */
            ctx->gpr[27] = holder;
            g_w16(ctx, self + ((u32)n << 1) + SESSION_SLOT_CARDS, card);
            const u32 old = g_u32(ctx, holder + SESSION_CARD_SLOTS);
            if (old != 0) {
                const u32 method = g_u32(ctx, g_u32(ctx, old + OBJ_VTABLE) + VTBL_DELETER);   /* virtual destructor (delete flag 1) */
                ctx->gpr[12] = method; ctx->ctr = method;
                guest_call(ctx, method, old, 1);
                g_w32(ctx, holder + SESSION_CARD_SLOTS, 0);
            }
            const u32 live = guest_call(ctx, PSO3_LiveCard_CreateResolved, self, card);
            g_w32(ctx, holder + SESSION_CARD_SLOTS, live);
            if (g_u8(ctx, rec + RECORD_TYPE) == 3) {
                g_w8(ctx, g_u32(ctx, holder + SESSION_CARD_SLOTS) + LIVECARD_POS_X, g_u8(ctx, posPtr));
                g_w8(ctx, g_u32(ctx, holder + SESSION_CARD_SLOTS) + LIVECARD_POS_Y, g_u8(ctx, posPtr + 1));
            }
            g_w16(ctx, self + SESSION_SET_CARDS, g_u16(ctx, self + SESSION_SET_CARDS) + 1);
        } else {                                               /* type 5: assist card, slot 15 only */
            const s32 n = (s32)slot - SLOT_ASSIST;
            if (n < 0 || n >= SLOT_ASSIST_COUNT) { ctx->gpr[3] = 0; goto out; }
            const u32 target = g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + SERVER_SESSIONS + ((u32)(s32)(s16)arg7 << 2));
            ctx->gpr[30] = target;
            if (target != 0) {
                const u32 field = target + ((u32)n << 1);      /* n == 0 */
                ctx->gpr[27] = field;
                const s32 prev = g_s16(ctx, field + H136_G1_ST_BASECARD);
                ctx->gpr[26] = (u32)prev;
                guest_call(ctx, PSO3_Player_ReleaseControlledCard, target);
                g_w16(ctx, field + H136_G1_ST_BASECARD, card);
                g_w16(ctx, target + H136_G1_ST_OTHERCARD, (u32)prev);
                const u32 crec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved_8023FB58, g_u32(ctx, self + SESSION_SERVER), card);
                if (crec != 0) g_w8(ctx, target + SESSION_TURN_TIMER, g_u8(ctx, crec + RECORD_ASSIST_TURNS));
                g_w8(ctx, target + SESSION_SKIP_TURNS, 0);
                const u32 s1 = g_u32(ctx, self + SESSION_SERVER);
                g_w16(ctx, target + H136_G1_ST_CA, g_u16(ctx, s1 + SERVER_ASSIST_SERIAL));
                const u32 s2 = g_u32(ctx, self + SESSION_SERVER);
                g_w16(ctx, s2 + SERVER_ASSIST_SERIAL, g_u16(ctx, s2 + SERVER_ASSIST_SERIAL) + 1);
                guest_call(ctx, PSO3_Player_PublishState_8023BD98, self, 0);
                guest_call(ctx, PSO3_Assist_ApplyImmediateEffect, target, self);
                guest_call(ctx, PSO3_Player_PublishState_8023BD98, target, 0);
                guest_call(ctx, PSO3_AssistMgr_RefreshCodes_802696F4, g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + SERVER_ASSISTS));   /* AssistMgr_RefreshCodes */
                for (u32 p = 0; p < 4; p++) {
                    ctx->gpr[26] = p;
                    const u32 sess = guest_call(ctx, PSO3_Ctx_GetPlayerSession_80240D4C, g_u32(ctx, self + SESSION_SERVER), p);  /* Ctx_GetPlayerSession */
                    ctx->gpr[27] = sess;
                    if (sess != 0) {
                        const u32 before = g_u32(ctx, sess + SESSION_STATE_FLAGS);
                        ctx->gpr[30] = before;
                        guest_call(ctx, PSO3_Player_RecomputeAssistFlags, sess);
                        if ((s32)before != g_s32(ctx, sess + SESSION_STATE_FLAGS)) guest_call(ctx, PSO3_Player_PublishState_8023BD98, sess, 0);
                    }
                }
            }
            g_w16(ctx, self + SESSION_ASSISTS_SET, g_u16(ctx, self + SESSION_ASSISTS_SET) + 1);
        }
    }
    g_w16(ctx, self + SESSION_CARDS_PLAYED, g_u16(ctx, self + SESSION_CARDS_PLAYED) + 1);
    guest_call(ctx, PSO3_Player_SumBoardCost, self);
    guest_call(ctx, PSO3_CardAbility_ApplyToStoryCharacter, g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + SERVER_RULES), self, card);  /* CardAbility_ApplyToStoryCharacter */
    if (g_u8(ctx, rec + RECORD_TYPE) == 5) guest_call(ctx, PSO3_CardSet_RemoveDestroyedAndSend, g_u32(ctx, self + SESSION_SERVER));   /* CardSet_RemoveDestroyedAndSend */
    guest_call(ctx, PSO3_Player_PublishState_8023BD98, self, 0);
    guest_call(ctx, PSO3_Battle_SendDemoCmd05, g_u32(ctx, self + SESSION_SERVER));
    guest_call(ctx, PSO3_GetGlobalByte6CCC_Thunk, sp + 8);                      /* PSO3_GetGlobalByte6CCC_Thunk (init event packet) */
    g_w8(ctx, sp + STK_EVT_PLAYER, g_u16(ctx, self + SESSION_PLAYER_ID));
    g_w8(ctx, sp + STK_EVT_FLAG, 1);
    g_w16(ctx, sp + STK_EVT_SERVER_VAL, guest_call(ctx, PSO3_Object_Get28B_80242B04, g_u32(ctx, self + SESSION_SERVER)));
    g_w16(ctx, sp + STK_EVT_CARD, card);
    guest_call(ctx, PSO3_ByteSwap16At2And16Alt10, sp + 8);
    guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, g_u32(ctx, self + SESSION_SERVER), sp + 8);   /* PSO3_Battle_SendEventPacket (host: network send) */
    ctx->gpr[3] = 1;
out:
    ctx->gpr[25] = old25; ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x50);
}

/** 8023C390 PSO3_Board_ValidateCardPlacement (88 instructions). Checks whether card arg4 may be placed at slot arg5
 * (arg6 = 2 position bytes). Returns 0 when valid, otherwise an error code (a ValidateSet error, -0x7F, -0x7D, -0x7E, -0x7A). */
void port_Board_ValidateCardPlacement(CPUState* ctx) {
    const u32 self = ctx->gpr[3], card = ctx->gpr[4], slot = ctx->gpr[5], pos = ctx->gpr[6];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[28] = self; ctx->gpr[29] = card; ctx->gpr[30] = slot; ctx->gpr[31] = pos;
    u32 result;
    u32 r3 = guest_call(ctx, PSO3_Card_ValidateSet, g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + SERVER_COND_CTX), (u32)g_s16(ctx, self + SESSION_PLAYER_ID), card);
    if (r3 != 0) {
        result = r3;
    } else if ((s32)guest_call(ctx, PSO3_List_FindShort6, self, card) < 0) {
        result = (u32)ERR_NOT_IN_HAND;
    } else if (guest_call(ctx, PSO3_CardHandle_GetSlotIndex_ThunkA, g_u32(ctx, self + SESSION_CARD_HANDLES), card) != 2) {
        result = (u32)ERR_BAD_CARD_TYPE;
    } else {
        const u32 rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved_8023FB58, g_u32(ctx, self + SESSION_SERVER), card);
        if (rec == 0) {
            result = (u32)ERR_BAD_CARD_TYPE;
        } else {
            const s32 kind = g_s8(ctx, rec + RECORD_TYPE);
            if (kind == 4 || kind < 2 || kind >= 6) {
                result = (u32)ERR_BAD_CARD_TYPE;
            } else if (kind == 5) {
                result = (slot - SLOT_ASSIST) == 0 ? 0 : (u32)ERR_BAD_SLOT;
            } else {                                /* kind 2 or 3 */
                const u32 idx = slot - SLOT_FIELD_FIRST;
                if ((s32)idx < 0 || (s32)idx >= SLOT_FIELD_COUNT) {
                    result = (u32)ERR_BAD_SLOT;
                } else if (g_s16(ctx, self + idx * 2 + SESSION_SLOT_CARDS) != -1) {
                    result = (u32)ERR_BAD_SLOT;
                } else if (kind == 3) {
                    const s32 px = g_s8(ctx, pos), py = g_s8(ctx, pos + 1);
                    const u32 free = guest_call(ctx, PSO3_Board_IsSquareFree, g_u32(ctx, self + SESSION_BOARD) + BOARD_SQUARES, (u32)px, (u32)py);
                    result = free != 0 ? 0 : (u32)ERR_SQUARE_TAKEN;
                } else {
                    result = 0;
                }
            }
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8023DAD8 PSO3_Battle_SendEventPacket_Thunk2 (40 instructions). Builds a packet (cmd 0x50, sub 5) holding the 5 players'
 *  (byte, signed byte) pairs from the battle object and sends it. r3 = battle object. */
void port_Battle_SendEventPacket_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_GetGlobalByte6CCC_Thunk15, sp + STK_EVT_PKT);               /* PSO3_GetGlobalByte6CCC_Thunk15: init packet */
    /* one (byte, signed byte) pair per player */
    u32 pktOff = 0, rowOff = 0, idxOff = 0;
    for (int i = 0; i < 5; i++) {
        const s32 entry = g_s32(ctx, self + idxOff + SRV_SPOT_PICK);
        if (entry >= 0) {
            const u32 e = self + rowOff + ((u32)entry << 1);
            const u32 hi = (u32)g_s8(ctx, e + BATTLE_ENTRY_HI);
            const u32 lo = g_u8(ctx, e + SRV_SPOT_LIST);
            g_w8(ctx, sp + STK_EVT_PKT + pktOff, lo);
            g_w8(ctx, sp + STK_EVT_PKT + 1 + pktOff, hi);
        }
        pktOff += 2; rowOff += 0x10; idxOff += 4;
    }
    guest_call(ctx, PSO3_ByteSwap16At2_Thunk32, sp + STK_EVT_PKT);
    guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, self, sp + STK_EVT_PKT);         /* PSO3_Battle_SendEventPacket (network send) */
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/* Battle fields (named in readability round 3). */
enum {
    SIDE_FLAG = 0x34,   /* s32 side whose turn it is; set from the first team */
    CARDSRV_NEXT_PLAYER = 0x44,   /* s32 next player/team, copy of SIDE_FLAG */
};

/** 8023EC80 PSO3_Battle_DetermineFirstPlayer (66 instructions). r3 = battle context. Computes two multipliers from the
 * s8 values at +0x134 / +0x130 of the record at +0xDDC (+0x1B78 = first, +0x1B7C = second - first), then rolls dice for
 * each of the 4 slot objects (+0xE00 + 4*i, when not 0) and adds the roll to the team's total (team = Session_GetTeamIndex).
 * The totals are weighted (total0 * [0x1B7C], total1 * [0x1B78]); the larger weighted total gives +0x30 = 0, the smaller
 * +0x30 = 1; a tie repeats everything. The result is stored at +0x30, +0x34 and +0x44. Returns the last total1 loaded. */
void port_Battle_DetermineFirstPlayer(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 old[6];
    for (int k = 0; k < 6; k++) old[k] = ctx->gpr[26 + k];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self;
    ctx->gpr[30] = sp + STK_FIRST_TOTAL0;
    const u32 rec = g_u32(ctx, self + SRV_RULES);
    g_w32(ctx, self + SERVER_TEAM_COUNT, (u32)g_s8(ctx, rec + LOBBY_EMPTY_COUNT));
    const u32 rec2 = g_u32(ctx, self + SRV_RULES);
    g_w32(ctx, self + SERVER_TEAM_COUNT_1, (u32)g_s8(ctx, rec2 + LOBBY_PLAYER_COUNT) - g_u32(ctx, self + SERVER_TEAM_COUNT));
    u32 total1 = 0;
    for (;;) {
        g_w32(ctx, self + SERVER_FIRST_TEAM, 0xFFFFFFFFu);
        g_w32(ctx, sp + STK_FIRST_TOTAL1, 0);
        g_w32(ctx, sp + STK_FIRST_TOTAL0, 0);
        for (u32 i = 0; i < 4; i++) {
            const u32 slot = self + SERVER_SESSIONS + 4 * i;
            if (g_u32(ctx, slot) != 0) {
                const u32 roll = guest_call(ctx, PSO3_Dice_Roll, g_u32(ctx, slot), 1);
                ctx->gpr[29] = roll;
                const u32 team = guest_call(ctx, PSO3_Session_GetTeamIndex_80239FEC, g_u32(ctx, slot));
                const u32 addr = sp + STK_FIRST_TOTAL0 + (team << 2);
                g_w32(ctx, addr, g_u32(ctx, addr) + roll);
            }
        }
        const u32 weight1 = g_u32(ctx, self + SERVER_TEAM_COUNT_1);
        total1 = g_u32(ctx, sp + STK_FIRST_TOTAL1);
        const u32 weighted0 = g_u32(ctx, sp + STK_FIRST_TOTAL0) * weight1;
        const u32 weighted1 = total1 * g_u32(ctx, self + SERVER_TEAM_COUNT);
        g_w32(ctx, sp + STK_FIRST_TOTAL0, weighted0);
        g_w32(ctx, sp + STK_FIRST_TOTAL1, weighted1);
        if ((s32)weighted0 > (s32)weighted1) g_w32(ctx, self + SERVER_FIRST_TEAM, 0);
        else if ((s32)weighted0 < (s32)weighted1) g_w32(ctx, self + SERVER_FIRST_TEAM, 1);
        if (g_u32(ctx, self + SERVER_FIRST_TEAM) != 0xFFFFFFFFu) break;
    }
    const u32 winner = g_u32(ctx, self + SERVER_FIRST_TEAM);
    g_w32(ctx, self + SIDE_FLAG, winner);
    g_w32(ctx, self + CARDSRV_NEXT_PLAYER, g_u32(ctx, self + SIDE_FLAG));
    ctx->gpr[3] = total1;
    for (int k = 0; k < 6; k++) ctx->gpr[26 + k] = old[k];
    port_frame_leave(ctx, 0x30);
}

/** 8023FF64 PSO3_Battle_StartWhenAllReady (64 instructions). If the local machine controls the battle and it is not started yet
 *  (+0x24 == 0): when every player is ready, starts the battle (+0x24 = 1); otherwise sends a 0x138-byte status packet
 *  (cmd 0x53/0x51) and resets the four board squares and their 3-byte structs. r3 = server object, r4 = request packet. */
void port_Battle_StartWhenAllReady(CPUState* ctx) {
    const u32 self = ctx->gpr[3], req = ctx->gpr[4];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x160);
    ctx->gpr[28] = self;
    ctx->gpr[29] = req;
    const u32 can = guest_call(ctx, PSO3_Battle_CanLocalControl);
    if (can != 0 && g_u32(ctx, self + SERVER_STARTED) == 0) {
        guest_call(ctx, PSO3_ByteSwap16At2_Thunk47, req);
        /* everybody ready: start the battle */
        if (guest_call(ctx, PSO3_TCardServer_CheckAllReady, self) != 0) {
            guest_call(ctx, PSO3_Stub_Nop_Q, self);                  /* PSO3_Stub_Nop_Q (blr) */
            guest_call(ctx, PSO3_TCardServer_StartBattle, self);
            g_w32(ctx, self + SERVER_STARTED, 1);
        } else {
            /* not ready: send the status packet, then reset the board squares and their structs */
            guest_call(ctx, PSO3_GetGlobalByte6CCC_Thunk7, sp + STK_EVT_PKT);                /* PSO3_GetGlobalByte6CCC_Thunk7: init packet */
            g_w8(ctx, sp + STK_STATUS_BYTE0, g_u8(ctx, self + SRV_STARTED));
            g_w8(ctx, sp + STK_STATUS_BYTE0 + 1, g_u32(ctx, self + SRV_PHASE));
            guest_call(ctx, SDK_memmove, sp + STK_STATUS_DATA, g_u32(ctx, self + SRV_RULES) + LOBBY_DEMO_RECORD, SETUP_DATA_SIZE);
            guest_call(ctx, PSO3_ByteSwap16At2And16Alt40, sp + STK_EVT_PKT);
            guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, self, sp + STK_EVT_PKT);          /* PSO3_Battle_SendEventPacket (network send) */
            u32 i = 0, bytes3 = 0, sq = 0;
            ctx->gpr[29] = 0; ctx->gpr[31] = 0; ctx->gpr[30] = 0;
            do {
                guest_call(ctx, PSO3_BoardSquare_Clear, g_u32(ctx, self + SRV_RULES) + sq + LOBBY_SLOT_RECORDS);
                guest_call(ctx, PSO3_Struct_Clear3Bytes, g_u32(ctx, self + SRV_RULES) + bytes3 + SETUP_STRUCTS3);
                i++; sq += LOBBY_SLOT_RECORD_SIZE; bytes3 += 3;
                ctx->gpr[29] = i; ctx->gpr[30] = sq; ctx->gpr[31] = bytes3;
            } while ((s32)i < 4);
            g_w32(ctx, self + SERVER_STARTED, 0);
        }
    } else {
        ctx->gpr[3] = can;
    }
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x160);
}

/** 80240064 PSO3_Battle_SendEventPacket_Thunk (30 instructions). Builds a 0x58-byte event packet on the stack:
 *  header from GetGlobalByte6CCC_Thunk6, then four 0x14-byte records copied from `self`'s buffer (+0xDDC) at
 *  offset 0x401 + i*0x14 into packet offset 8 + i*0x14, byte-swaps it and sends it
 *  (PSO3_Battle_SendEventPacket, r3 = self). Host effect: sends a network packet. */
void port_Battle_SendEventPacket_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    ctx->gpr[28] = self;
    guest_call(ctx, PSO3_GetGlobalByte6CCC_Thunk6, sp + STK_EVT_PKT);
    ctx->gpr[30] = sp + STK_EVT_PKT;
    ctx->gpr[29] = 0;
    ctx->gpr[31] = 0;
    /* copy the four 0x14-byte records from the setup record */
    for (u32 i = 0; i < 4; i++) {
        const u32 off = i * EVT_REC_SIZE;
        const u32 buf = g_u32(ctx, self + SRV_RULES);
        guest_call(ctx, PSO3_Record24_Copy, sp + STK_EVT_PKT + off + 8, buf + off + SETUP_EVENT_RECS);
        ctx->gpr[29] = i + 1;
        ctx->gpr[31] = off + EVT_REC_SIZE;
    }
    guest_call(ctx, PSO3_ByteSwap16At2_Thunk34, sp + STK_EVT_PKT);
    guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, self, sp + STK_EVT_PKT);
    ctx->gpr[28] = old28;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x70);
}

/** 80241534 PSO3_Battle_ApplyRulesFromPacket (60 instructions). If the local side may control the battle and the state allows
 * it (self+0x24 == 0, self+0x38 == 0, record+0x130 == 0, self+0x3C not 3/4): byte-swap the packet, copy its two card
 * records and the battle rules into the record at self+0xDDC, reset invalid rules, default the byte at +0x133 to
 * (byte at +0x130) >> 1 and run PSO3_TCardServer_CheckAllReady. */
void port_Battle_ApplyRulesFromPacket(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    ctx->gpr[30] = pkt;
    ctx->gpr[3] = guest_call(ctx, PSO3_Battle_CanLocalControl, self);
    if (ctx->gpr[3] != 0 && g_u32(ctx, self + SERVER_STARTED) == 0) {
        ctx->gpr[3] = guest_call(ctx, PSO3_ByteSwap16At2_Thunk9, pkt);
        if (g_s8(ctx, self + SRV_STARTED) == 0) {
            ctx->gpr[3] = g_u32(ctx, self + SRV_RULES);
            const u32 rules = ctx->gpr[3];
            const u32 state = g_u32(ctx, self + SRV_PHASE);
            if (g_s8(ctx, rules + LOBBY_PLAYER_COUNT) == 0 && state != 3 && state != 4) {
                /* copy the card records and rules from the packet into the setup record */
                ctx->gpr[3] = guest_call(ctx, PSO3_TCardDemo_CopyRecord, rules + LOBBY_DEMO_RECORD, pkt + PKT_RECORDS);
                ctx->gpr[3] = guest_call(ctx, PSO3_TCardDemo_CopyRecord, g_u32(ctx, self + SRV_RULES) + SETUP_CARDS_B, pkt + PKT_RECORDS);
                ctx->gpr[3] = guest_call(ctx, PSO3_BattleRules_Copy, g_u32(ctx, self + SRV_RULES) + SETUP_RULES, pkt + PKT_RULES);
                const u32 invalid = guest_call(ctx, PSO3_Rules_CheckInvalid, g_u32(ctx, self + SRV_RULES) + SETUP_CHECKED_RULES);
                ctx->gpr[3] = invalid;
                if (invalid != 0)
                    ctx->gpr[3] = guest_call(ctx, PSO3_Rules_CheckAndResetInvalid, g_u32(ctx, self + SRV_RULES) + SETUP_CHECKED_RULES);
                const u32 cur = g_u32(ctx, self + SRV_RULES);
                ctx->gpr[3] = cur;
                if (g_s8(ctx, cur + SETUP_BYTE_133) == 0)
                    g_w8(ctx, cur + SETUP_BYTE_133, (u32)(g_s8(ctx, cur + LOBBY_PLAYER_COUNT) >> 1));
                ctx->gpr[3] = guest_call(ctx, PSO3_TCardServer_CheckAllReady, self);
            }
        }
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80242E78 PSO3_GetGlobalByte6CCC_Thunk15 (18 instructions). Initialises a 0x50-byte record: global byte at +0, zero the
 *  area at +8, size byte 0x50 at +4 and command byte 5 at +1. Returns self. */
void port_GetGlobalByte6CCC_Thunk15(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_GetGlobalByte6CCC_8023D9C8, self);
    guest_call(ctx, PSO3_Mem_ZeroViaThunkN, self + PKT_BODY);
    g_w8(ctx, self + PKT_SIZE, 0x50);
    g_w8(ctx, self + PKT_CMD, 5);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80243088 PSO3_ByteSwap16At2_Thunk47 (8 instructions). Tail thunk: calls PSO3_ByteSwap16AtPlus2 with the
 *  caller's registers unchanged. */
void port_ByteSwap16At2_Thunk47(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, ctx->gpr[3]);
    port_frame_leave(ctx, 0x10);
}

/** 80257584 PSO3_AbilityCtx_ResolveForPlayerSlot (116 instructions). Moves the ability record `handle` (r4) of
 *  battle context `self` (r3) out of the owner's slot list (owner = CardHandle_GetPlayerIndex(handle)) into either
 *  the owner's slot +0xF0 (record type 5, target player r5) or the board record at +0xE0 (squares r5/r6), then
 *  resets the handle record and compacts the owner's slot. Returns 1 on success, 0 when something is not valid. */
void port_AbilityCtx_ResolveForPlayerSlot(CPUState* ctx) {
    const u32 self = ctx->gpr[3], handleArg = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 r28 = handleArg, r27 = arg5, r26 = arg6, r29, r30;
    u32 result = 0;
    ctx->gpr[28] = r28; ctx->gpr[31] = self; ctx->gpr[27] = r27; ctx->gpr[26] = r26;
    r29 = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, r28);
    ctx->gpr[29] = r29;
    if (guest_call(ctx, PSO3_Battle_IsPlayerSlotLive, self, r29) == 0) goto done;

    /* find the ability record in the owner's slot list */
    r30 = self + (u32)((s32)(s16)r29 << 2);
    ctx->gpr[30] = r30;
    {
        const s32 wanted = (s16)r28;
        u32 rec = g_u32(ctx, r30 + ABCTX_SLOTS) + SLOTREC_FIRST;
        r28 = 0;
        for (int n = 0; n < 6; n++, rec += SLOTREC_SIZE) {
            if (g_s16(ctx, rec) == wanted) { r28 = rec; break; }
        }
        ctx->gpr[28] = r28;
        if (r28 == 0) goto done;
    }
    {
        const u32 info = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, self, (u32)g_s16(ctx, r28));  /* GetRecordById */
        if (info == 0) goto done;
        if (g_u8(ctx, info + INFO_TYPE) == INFO_TYPE_TARGETED) {
            if (guest_call(ctx, PSO3_Battle_IsPlayerSlotLive, self, (u32)(s32)(s16)r27) == 0) goto done;
            r30 = g_u32(ctx, self + (u32)(r27 << 2) + ABCTX_SLOTS) + SLOT_TARGET_RECORD;
            ctx->gpr[30] = r30;
            guest_call(ctx, PSO3_Board_IsValidSquare_Thunk2, self, r30);              /* Board_IsValidSquare_Thunk2 */
            guest_call(ctx, PSO3_Record14_Copy, r30, r28);
        } else {
            if (guest_call(ctx, PSO3_Battle_IsPlayerSlotLive_ThunkC, self, r29) == 0) {   /* IsPlayerSlotLive_ThunkC */
                r27 = 0xFFFFFFFFu;
                r26 = 0xFFFFFFFFu;
                ctx->gpr[27] = r27; ctx->gpr[26] = r26;
            } else if (guest_call(ctx, PSO3_Board_IsValidSquare_Thunk, self, r27, r26) == 0) {   /* Board_IsValidSquare_Thunk */
                goto done;
            }
            const u32 slot = g_u32(ctx, r30 + ABCTX_SLOTS);
            r30 = slot + SLOT_BOARD_RECORD;
            ctx->gpr[30] = r30;
            if (g_s16(ctx, slot + SLOT_BOARD_RECORD) != -1) goto done;
            guest_call(ctx, PSO3_Record14_Copy, r30, r28);
            g_w8(ctx, r30 + RECORD_SQUARE_X, r27);
            g_w8(ctx, r30 + RECORD_SQUARE_Y, r26);
            if (guest_call(ctx, PSO3_Board_IsValidSquare_Thunk, self, r27, r26) != 0)
                guest_call(ctx, PSO3_CardStatus_SetFlag10, g_u32(ctx, self + ABCTX_CARD_STATUS), r27, r26);   /* CardStatus_SetFlag10 */
        }
    }
    guest_call(ctx, PSO3_Record_InitSentinels_8022EEF8, r28);
    guest_call(ctx, PSO3_RecordList_CompactSlot, self, r29);
    result = 1;
done:
    ctx->gpr[3] = result;
    ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8026E730 PSO3_AiObj_CreateWithRandomVecAlt3 (91 instructions). r3, r4 = ctor arguments, r5 = value tested against a
 * short table, r6 = vector pointer (x at +0, z at +8), f1 = a float stored at +0x1C of the setup block. Picks a random
 * entry (rand * float constants -> index, 0x1C bytes per entry) of a table at 0x8041C8AC (or of 0x8041C900 when
 * PSO3_Table_ContainsShort37(r5) is true), builds a 12-word setup block on the stack (template at 0x8041CA80 with fields
 * overwritten from the entry and the vector), allocates 0xCC bytes, constructs PSO3_AiObjVec_Ctor(obj, r3, r4, block)
 * when the allocation worked and calls PSO3_AiObj_SetVecB8(obj, entry+0x10, entry+0x14, entry+8). Returns the object. */
void port_AiObj_CreateWithRandomVecAlt3(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], vec = ctx->gpr[6];
    const double f31in = ctx->fpr[1];
    u32 old[5];
    for (int k = 0; k < 5; k++) old[k] = ctx->gpr[27 + k];
    const f64 save_ps0 = ctx->fpr[31], save_ps1 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    port_save_fpr(ctx, sp + STK_AI_SAVED_F31, 31);
    set_fpr(ctx, 31, f31in);
    ctx->gpr[29] = arg3; ctx->gpr[30] = arg4; ctx->gpr[27] = arg5; ctx->gpr[31] = vec;

    /* pick a random table entry: index = rand() / 32768 * 3 */
    const u32 r = guest_call(ctx, SDK_rand);
    g_w32(ctx, sp + STK_AI_CONV_HI + 4, r ^ 0x80000000u);
    g_w32(ctx, sp + STK_AI_CONV_HI, F64_HI_2_52);
    const double bias = read_f64(ctx, F64_I2F_SIGNED_ALT);
    double f1 = g_f32(ctx, POOL_F32_1_OVER_32768_C);
    const double f2 = (float)(read_f64(ctx, sp + STK_AI_CONV_HI) - bias);
    double f0 = g_f32(ctx, POOL_F32_3_0_C);
    f1 = (float)(f1 * f2);
    f0 = (float)(f0 * f1);
    u64 bits = 0;
    if (!ppc_fctiw(ctx, f0, true, &bits)) port_branch("AiObj_CreateWithRandomVecAlt3: float conversion refused");
    g_w32(ctx, sp + STK_AI_FCTIW_HI, (u32)(bits >> 32));
    g_w32(ctx, sp + STK_AI_FCTIW_HI + 4, (u32)bits);
    const u32 index = g_u32(ctx, sp + STK_AI_FCTIW_HI + 4);
    const u32 offset = index * AIREC_SIZE;
    u32 entry = AI_ENTRY_TABLE + offset;
    ctx->gpr[28] = offset; ctx->gpr[27] = entry;
    if (guest_call(ctx, PSO3_Table_ContainsShort37, arg5, index, arg5, vec) != 0) {
        entry = AI_ENTRY_TABLE_ALT + offset;
        ctx->gpr[27] = entry;
    }
    /* template block: 12 words from 0x8041CA80 (lis -0x7fbe; addi -0x3580) to sp+8 */
    for (u32 i = 0; i < 12; i++) g_w32(ctx, sp + STK_AI_PARAMS + 4 * i, g_u32(ctx, AI_SETUP_TEMPLATE + 4 * i));

    const double c2 = g_f32(ctx, POOL_F32_0_0_C);
    const double vx = g_f32(ctx, vec), vz = g_f32(ctx, vec + 8);
    write_f32(ctx, sp + STK_AIP_REC4, g_f32(ctx, entry + AIREC_F4));
    write_f32(ctx, sp + STK_AIP_RECFC, g_f32(ctx, entry + AIREC_FC));
    write_f32(ctx, sp + STK_AIP_POS_X, vx);
    const double e0 = (float)(g_f32(ctx, entry + AIREC_F0) + c2);
    write_f32(ctx, sp + STK_AIP_POS_Z, vz);
    write_f32(ctx, sp + STK_AIP_ARG_F1, ctx->fpr[31]);
    write_f32(ctx, sp + STK_AIP_REC0_BIASED, e0);
    write_f32(ctx, sp + STK_AIP_REC10, g_f32(ctx, entry + AIREC_F10));
    write_f32(ctx, sp + STK_AIP_POS_X2, vx);
    const double e18 = (float)(g_f32(ctx, entry + AIREC_F18) + c2);
    write_f32(ctx, sp + STK_AIP_POS_Z2, vz);
    write_f32(ctx, sp + STK_AIP_REC18_BIASED, e18);

    /* allocate and construct the object, then give it the entry's vector */
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, AIOBJ_SIZE);
    ctx->gpr[31] = obj;
    if (obj != 0) {
        obj = guest_call(ctx, PSO3_AiObjVec_Ctor, obj, arg3, arg4, sp + STK_AI_PARAMS);
        ctx->gpr[31] = obj;
    }
    set_fpr(ctx, 1, g_f32(ctx, entry + AIREC_F10));
    set_fpr(ctx, 2, g_f32(ctx, entry + AIREC_F14));
    set_fpr(ctx, 3, g_f32(ctx, entry + AIREC_F8));
    guest_call(ctx, PSO3_AiObj_SetVecB8, obj);
    ctx->gpr[3] = obj;
    ctx->fpr[31] = save_ps0;
    ctx->ps1[31] = (f64)(f32)save_ps1;
    for (int k = 0; k < 5; k++) ctx->gpr[27 + k] = old[k];
    port_frame_leave(ctx, 0x70);
}

/** 8029B8E8 PSO3_TCCRuleSelectMenu_GetSelectedForRule (33 instructions). For rule number `rule` (0..12) finds the menu row
 *  whose clamped rule index equals it and returns that row's clamped option value; 0 when out of range / not found. */
void port_TCCRuleSelectMenu_GetSelectedForRule(CPUState* ctx) {
    const u32 self = ctx->gpr[3], rule = ctx->gpr[4];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self; ctx->gpr[30] = rule;
    ctx->gpr[3] = 0;
    if ((s32)rule >= 0 && (s32)rule < RULEMENU_ROWS) {
        for (u32 row = 0; row < RULEMENU_ROWS; row++) {
            ctx->gpr[31] = row;
            const u32 clamped = guest_call(ctx, PSO3_TCCRuleSelectMenu_ClampRuleIndex, self, row);   /* ClampRuleIndex */
            if ((s32)rule == (s32)clamped) {
                guest_call(ctx, PSO3_TCCRuleSelectMenu_ClampOption, self, row, g_u32(ctx, self + (row << 2) + RULEMENU_OPTIONS));  /* ClampOption */
                break;
            }
            ctx->gpr[3] = 0;
        }
    }
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 802A110C PSO3_RatingDelta_Calculate (142 instructions). r3 = player index (0..3, otherwise returns 0). Builds three
 * 2-entry tables on the stack from constants (0x8041EC98 -> sp+0x18 totals, 0x8041ECA0 -> sp+0x10 counts, 0x8041ECA8 ->
 * sp+8 fallback), then adds each player's value (s16 at +0x54 of its CardClient record) to the team's (record +0x10)
 * total unless the player block says it is a CPU (s8 +0x1B7B != 0, then it overwrites the fallback entry). Averages
 * the totals, finds the team of the first human-flagged block (+8 bit 4), and returns a rating delta looked up from the
 * team score difference (halved in card battles for ranked players). */
void port_RatingDelta_Calculate(CPUState* ctx) {
    const u32 player = ctx->gpr[3];
    u32 old[5];
    for (int k = 0; k < 5; k++) old[k] = ctx->gpr[27 + k];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[30] = player;
    if ((s32)player < 0 || (s32)player >= 4) {
        ctx->gpr[3] = 0;
        for (int k = 0; k < 5; k++) ctx->gpr[27 + k] = old[k];
        port_frame_leave(ctx, 0x40);
        return;
    }
    /* start from the constant tables: totals, counts, fallback values */
    g_w32(ctx, sp + STK_RATING_TOTALS, g_u32(ctx, RATING_INIT_TOTALS));
    g_w32(ctx, sp + STK_RATING_TOTALS + 4, g_u32(ctx, RATING_INIT_TOTALS + 4));
    g_w32(ctx, sp + STK_RATING_COUNTS, g_u32(ctx, RATING_INIT_COUNTS));
    g_w32(ctx, sp + STK_RATING_COUNTS + 4, g_u32(ctx, RATING_INIT_COUNTS + 4));
    g_w32(ctx, sp + STK_RATING_FALLBACK, g_u32(ctx, RATING_INIT_FALLBACK));
    g_w32(ctx, sp + STK_RATING_FALLBACK + 4, g_u32(ctx, RATING_INIT_FALLBACK + 4));
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[31] = i; ctx->gpr[29] = 4 * i;
        const u32 cc = guest_call(ctx, PSO3_CardClient_GetField18C, (u32)(s32)(s16)i);
        ctx->gpr[28] = cc;
        if (cc == 0) continue;
        const u32 team = g_u32(ctx, cc + CCLIENT_TEAM);
        ctx->gpr[27] = team;
        if ((s32)team <= -1 || (s32)team >= 2) continue;
        guest_call(ctx, PSO3_Battle_GetPlayerBlock38_8022C75C, (u32)(s32)(s16)i);
        const u32 block = g_u32(ctx, G_PLAYER_TABLE /* lis -0x7fb3; addi 0x6c30 */ + 4 * i);
        if (g_s8(ctx, block + PLAYER_BLOCK_IS_CPU) == 0) {
            const u32 total = sp + STK_RATING_TOTALS + (team << 2), count = sp + STK_RATING_COUNTS + (team << 2);
            const u32 value = (u32)g_s16(ctx, cc + CCLIENT_RATING);
            const u32 oldCount = g_u32(ctx, count);
            g_w32(ctx, total, g_u32(ctx, total) + value);
            g_w32(ctx, count, oldCount + 1);
        } else {
            g_w32(ctx, sp + STK_RATING_FALLBACK + (team << 2), (u32)g_s16(ctx, cc + CCLIENT_RATING));
        }
    }
    /* average (or fall back to the stored value) per team */
    for (u32 k = 0; k < 2; k++) {
        const u32 count = g_u32(ctx, sp + STK_RATING_COUNTS + 4 * k);
        if ((s32)count > 0) g_w32(ctx, sp + STK_RATING_TOTALS + 4 * k, (u32)port_div((s32)g_u32(ctx, sp + STK_RATING_TOTALS + 4 * k), (s32)count));
        else g_w32(ctx, sp + STK_RATING_TOTALS + 4 * k, g_u32(ctx, sp + STK_RATING_FALLBACK + 4 * k));
    }
    u32 teamA = 0, teamB = 1;
    ctx->gpr[27] = teamA; ctx->gpr[28] = teamB;
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[29] = i;
        const u32 block = guest_call(ctx, PSO3_Battle_GetPlayerBlock38_8022C75C, (u32)(s32)(s16)i);
        if (block != 0 && (g_u32(ctx, block + PLAYER_BLOCK_FLAGS) & 4) != 0) {
            const u32 cc = guest_call(ctx, PSO3_CardClient_GetField18C, (u32)(s32)(s16)i);
            if (cc != 0) {
                teamA = g_u32(ctx, cc + CCLIENT_TEAM);
                teamB = 1 - teamA;                                           /* subfic r28, r27, 1 */
                ctx->gpr[27] = teamA; ctx->gpr[28] = teamB;
                break;
            }
        }
    }
    const u32 mine = guest_call(ctx, PSO3_CardClient_GetField18C, (u32)(s32)(s16)player);
    if (mine != 0 && g_u32(ctx, mine + CCLIENT_TEAM) == teamA) {
        const u32 diff = g_u32(ctx, sp + STK_RATING_TOTALS + (teamB << 2)) - g_u32(ctx, sp + STK_RATING_TOTALS + (teamA << 2));
        teamA = guest_call(ctx, PSO3_Table9_GetThresholdValue, diff);
    } else {
        const u32 diff = g_u32(ctx, sp + STK_RATING_TOTALS + (teamA << 2)) - g_u32(ctx, sp + STK_RATING_TOTALS + (teamB << 2));
        teamA = guest_call(ctx, PSO3_RankTable_LookupByScore, diff);
    }
    ctx->gpr[27] = teamA;
    if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0) {
        if (guest_call(ctx, PSO3_CardClient_GetRankForPlayer, (u32)(s32)(s16)player) != 0)
            teamA = (u32)((s32)teamA / 2);
    }
    ctx->gpr[3] = teamA;
    for (int k = 0; k < 5; k++) ctx->gpr[27 + k] = old[k];
    port_frame_leave(ctx, 0x40);
}

/** 802A62F8 PSO3_TCCAdObjChrPlayer_SetPoseByMode_Thunk (18 instructions). Stores the mode (arg4) at self+0x104, calls
 * PSO3_TCCAdObjChrPlayer_SetPoseByMode(self, mode), then if the global at r13-0x4AD0 is non-null calls
 * PSO3_Window_Close_Thunk7(global, mode). Returns the last r3. */
void port_TCCAdObjChrPlayer_SetPoseByMode_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], mode = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = mode;
    g_w32(ctx, self + CHRPLAYER_MODE, mode);
    ctx->gpr[3] = guest_call(ctx, PSO3_TCCAdObjChrPlayer_SetPoseByMode, self, g_u32(ctx, self + CHRPLAYER_MODE));
    const u32 global = guest_call(ctx, PSO3_Global_Get4ad0);
    ctx->gpr[3] = global;
    if (global != 0)
        ctx->gpr[3] = guest_call(ctx, PSO3_Window_Close_Thunk7, global, mode);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802AAFA0 PSO3_ByteSwap16At2_Thunk50 (8 instructions). Tail thunk to PSO3_ByteSwap16AtPlus2(self). */
void port_ByteSwap16At2_Thunk50(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    port_frame_leave(ctx, 0x10);
}

/** 802B0FB4 PSO3_Table_MapIndex2x4 (37 instructions). Maps (arg3 in 0..1, arg4 in 0..3) to key = arg4 + arg3*4 (must be < 7)
 * and returns the index (0..3) of the entry in the 4-entry table at 0x804F26C8 (8 bytes each: valid word, key word) whose
 * valid word is not -1 and key equals it; otherwise -1. */
void port_Table_MapIndex2x4(CPUState* ctx) {
    const s32 a = (s32)ctx->gpr[3], b = (s32)ctx->gpr[4];
    if (a < 0 || a >= 2 || b < 0 || b >= 4) { ctx->gpr[3] = (u32)-1; return; }
    const s32 key = b + a * 4;
    if (key < 0 || key >= 7) { ctx->gpr[3] = (u32)-1; return; }
    const u32 table = MAPINDEX_TABLE;                  /* lis -0x7fb1; addi 0x26c8 */
    for (u32 i = 0; i < 4; i++) {
        const u32 entry = table + i * MAPINDEX_ENTRY_SIZE;
        if (g_u32(ctx, entry) != 0xFFFFFFFFu && key == g_s32(ctx, entry + MAPINDEX_KEY)) {
            ctx->gpr[3] = i;
            return;
        }
    }
    ctx->gpr[3] = (u32)-1;
}

/** 802B6590 PSO3_Object_QuerySub30 (13 instructions). Returns the address of the +0x34 field of the sub-object at +0x30, or 0
 *  if there is none. r3 = self. */
void port_Object_QuerySub30(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 sub = g_u32(ctx, self + OBJ_SUB30);
    ctx->gpr[3] = sub;
    if (sub != 0) guest_call(ctx, PSO3_Object_GetAt34, sub);
    else ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}

/** 802B686C PSO3_Trade_GetPartnerName (23 instructions). Returns the trade partner's name pointer for trade object
 *  `self` (r3, partner id at +0x20): online/offline scene -> identity (GetCurrentIdentity) + 0x370, otherwise the
 *  player object's virtual method +0x30. */
void port_Trade_GetPartnerName(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_Scene_IsOnlineOrOffline) != 0) {
        const u32 identity = guest_call(ctx, PSO3_GetCurrentIdentity_8011B56C, g_u32(ctx, self + TRADE_PARTNER_ID));
        ctx->gpr[3] = identity + IDENTITY_NAME;
    } else {
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, self + TRADE_PARTNER_ID));   /* TObjPlayer_GetBySlot */
        const u32 vtable = g_u32(ctx, player + OBJ_VTABLE);
        const u32 method = g_u32(ctx, vtable + VTBL_GET_NAME);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, player);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802BB540 PSO3_TFileBrowserList_CursorDown (21 instructions). Moves the cursor (+0x2C) down one entry; if it passes the last
 *  entry it is clamped to count-1 and 0 is returned, otherwise 1. r3 = self. */
void port_TFileBrowserList_CursorDown(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 count = guest_call(ctx, PSO3_TFileBrowserList_GetEntryCount, self);
    const u32 next = g_u32(ctx, self + FILELIST_CURSOR) + 1;
    g_w32(ctx, self + FILELIST_CURSOR, next);
    if ((s32)next < (s32)count) {
        ctx->gpr[3] = 1;
    } else {
        g_w32(ctx, self + FILELIST_CURSOR, count - 1);
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802CFBBC PSO3_TMatrixRenderer_Dtor (32 instructions). Destructor: r3 = object (may be 0), r4 = flags (>0: free).
 * Sets the vtable at +0x18, deletes the buffer at +0x1C, clears the global instance pointer (r13-0x400C) when it is this
 * object, runs PSO3_TObject_Dtor(self, 0) and frees the object when the flags are positive. Returns self. */
void port_TMatrixRenderer_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, MATRIXR_VTABLE);
        const u32 buffer = g_u32(ctx, self + MATRIXR_BUFFER);
        ctx->gpr[3] = buffer;
        if (buffer != 0) guest_call(ctx, PSO3_OperatorDelete_800A546C, buffer);
        if (g_u32(ctx, SMALL_DATA(SD_MATRIXR_INSTANCE)) == self) g_w32(ctx, SMALL_DATA(SD_MATRIXR_INSTANCE), 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802F9F24 PSO3_TCAeDispSub_Dtor (49 instructions). Destructor: r3 = object (may be 0), r4 = flags (>0: free).
 * Sets the vtable at +0x18; when the array pointer at +0x20 is set, calls the virtual deleter (vtable +8, arg 1) of
 * each of its 6 entries that is not 0 and deletes the array; clears the global instance pointer (r13-0x3B60) when it is
 * this object, runs PSO3_TObject_Dtor(self, 0) and frees the object when the flags are positive. Returns self. */
void port_TCAeDispSub_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    u32 old[4];
    for (int k = 0; k < 4; k++) old[k] = ctx->gpr[28 + k];
    (void)port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    ctx->gpr[29] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCAeDispSub);
        if (g_u32(ctx, self + CAE_ENTRIES) != 0) {
            for (u32 i = 0; i < CAE_ENTRY_COUNT; i++) {
                ctx->gpr[30] = i; ctx->gpr[31] = 4 * i;
                const u32 entry = g_u32(ctx, g_u32(ctx, self + CAE_ENTRIES) + 4 * i);
                ctx->gpr[3] = entry;
                if (entry != 0) {
                    const u32 method = g_u32(ctx, g_u32(ctx, entry) + VTBL_DELETER);
                    ctx->gpr[12] = method;
                    ctx->ctr = method;
                    guest_call(ctx, method, entry, 1);
                }
            }
            guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, self + CAE_ENTRIES));
        }
        if (g_u32(ctx, SMALL_DATA(SD_CAE_INSTANCE)) == self) g_w32(ctx, SMALL_DATA(SD_CAE_INSTANCE), 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    for (int k = 0; k < 4; k++) ctx->gpr[28 + k] = old[k];
    port_frame_leave(ctx, 0x20);
}
