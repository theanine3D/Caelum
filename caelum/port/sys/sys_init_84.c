/* Batch84 readable ports: 2026-11-10 recordings audit (Modkit-useful) (pso_ep3_ports_batch84.md). */
#include "port.h"
/* TObjEnemyBase definition fields (named in readability round 3). */
enum {
    ENEMYDEF_STAT_BASE = 0x18,   /* u32 base value of the derived stats in the stats table entry */
};


static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 1 */
/* Batch84 group 1 draft. */

/* fctiwz + stfd: stores the converted double at `at` (both words), returns the low word (the later lwz at at + 4) */
static u32 a84_g1_trunc(CPUState* c, double v, u32 at) {
    union { double d; u64 u; } x = { v };
    u64 bits = x.u, conv;
    if (ppc_fctiw(c, v, true, &conv)) bits = conv;
    g_w32(c, at, (u32)(bits >> 32));
    g_w32(c, at + 4, (u32)bits);
    return (u32)bits;
}

/* psq_l / lfd restore of a saved FPR: ps0 exact, ps1 re-quantised to a single (denormal -> 0) */
static void a84_g1_fpr_restore(CPUState* c, unsigned r, double ps0, double ps1) {
    union { float f; u32 u; } s; s.f = (float)ps1;
    if ((s.u & 0x7F800000u) == 0 && (s.u & 0x007FFFFFu) != 0) s.u = 0;
    c->fpr[r] = ps0;
    c->ps1[r] = (double)s.f;
}

/* helper from draft 2 */
/* Batch84 group 2 draft. */

/* helper from draft 2 */
static u32 a84_g2_cti(CPUState* ctx, double v) {
    u64 res = 0;
    ppc_fctiw(ctx, v, true, &res); /* CHECK: refused conversion falls back to 0 */
    return (u32)res;
}

/* helper from draft 4 */
/* fctiwz f<r>, v ; stfd f<r>, at(r1): sets FPR r to the converted bits, writes both words at `at`, returns the low word */
static u32 a84_g4_ctiwz(CPUState* c, unsigned r, double v, u32 at) {
    u64 bits = 0;
    c->fpr[r] = v;
    if (ppc_fctiw(c, v, true, &bits)) { union { u64 u; double d; } x = { bits }; c->fpr[r] = x.d; }
    union { double d; u64 u; } y = { c->fpr[r] };
    g_w32(c, at, (u32)(y.u >> 32));
    g_w32(c, at + 4, (u32)y.u);
    return (u32)y.u;
}

/* helper from draft 5 */
static void a84_g5_stats(CPUState* ctx, u32 self, u32 e) {
    const u32 a = g_u32(ctx, e + ENEMYDEF_STAT_BASE);
    g_w16(ctx, self + 0x2B8, (u16)(a + (u32)(s32)g_s16(ctx, self + 0x2BC) + (u32)(s32)g_s16(ctx, e + 6)));
    e = g_u32(ctx, self + 0x2B0);
    g_w16(ctx, self + 0x2BA, (u16)(g_u32(ctx, e + ENEMYDEF_STAT_BASE) + (u32)(s32)g_s16(ctx, self + 0x2BE) + (u32)(s32)g_s16(ctx, e + 2)));
}

/* ---- names for the offsets and constants used below (object layouts: see the doc comment of each function) ---- */
/* TObjEnemyBase */
enum {
    ENEMY_DEFINITION   = 0x2B0,    /* -> the enemy's stats table entry */
    ENEMY_BASE_HEIGHT     = 0x2B8,    /* s16: first derived stat (entry +0x18 word + bonus A + entry s16 +6) */
    ENEMY_DERIVED_B     = 0x2BA,    /* s16: second derived stat (entry's +0x18 word + bonus B + entry s16 +2) */
    ENEMY_BONUS_A       = 0x2BC,    /* s16 */
    ENEMY_BONUS_B       = 0x2BE,    /* s16 */
};
#define CP_F32_0_1  0x7F64          /* r2 pool: f32 0.1 (scale of the stats entry's +0xA field) */
#define CONST_DOUBLE_AS_INT_BIAS G_CONST_F64_CVT_MAGIC /* f64 0x4330000080000000: 2^52 + 2^31, the int-to-double conversion bias */

/* scene-file slot table: 8 slots of { u32 handle, u32 buffer } */
#define SCENE_FILE_SLOTS      G_SCENEFILE_CACHE
#define SCENE_FILE_LISTS      G_SCENE_SUB_TABLE   /* per scene: { -> names (8 bytes per file), count } */
#define SCENE_FILE_SLOT_MAX   8

/* TEffStarLightChild: a rectangle of two 2D points that slides to its midpoint */
enum {
    STAR_STEP    = 0x1C,    /* f32: move-towards step per update (ctor: 0.5 * distance(A, B) / divisor) */
    STAR_A_X     = 0x20,    /* f32 point A */
    STAR_A_Y     = 0x24,
    STAR_B_X     = 0x28,    /* f32 point B */
    STAR_B_Y     = 0x2C,
};
enum {                      /* Update stack slots */
    STK_MID_X    = 0x08,    /* f32 midpoint of the two points (both move towards it) */
    STK_MID_Y    = 0x0C,
    STK_MID_Z    = 0x10,    /* 0.0 */
    STK_B_VEC    = 0x14,    /* vec3 copy of point B (z = 0.0 at +0x1C) */
    STK_B_Y      = 0x18,
    STK_A_VEC    = 0x20,    /* vec3 copy of point A (z = 0.0 at +0x28) */
    STK_A_Y      = 0x24,
};
enum {                      /* Ctor stack slots */
    STK_DIR_X    = 0x08,    /* vec3: direction from point A to point B, normalized */
    STK_DIR_Y    = 0x0C,
    STK_DIR_Z    = 0x10,
};
#define CP_F32_0_0          0x7AB8      /* r2 pool: f32 0.0 */
#define CP_F32_0_5          0x7A9C      /* r2 pool: f32 0.5 */
#define CP_F32_1_0          0x7AA0      /* r2 pool: f32 1.0 */
#define CP_F32_NEG100       0x7AAC      /* r2 pool: f32 -100.0: low bound of the on-screen test */
#define CP_F32_X_MAX_740    0x7AA8      /* r2 pool: f32 740.0: x upper bound */
#define CP_F32_Y_MAX_580    0x7AA4      /* r2 pool: f32 580.0: y upper bound */

/* TItemEquipBase: the equip stat bonuses an item adds */
enum {
    EQUIP_BONUS_C       = 0x100,    /* s16[7] */
    EQUIP_STATS         = 0x124,    /* sub-object read by the GetSignedHalf helpers */
    EQUIP_BONUS_0       = 0x154,    /* s16 */
    EQUIP_BONUS_ARR     = 0x156,    /* s16[5] */
    EQUIP_BONUS_WORD    = 0x170,    /* u32 */
    EQUIP_BITS          = 0x180,    /* bit set (Bits32_Set) */
    EQUIP_INNER         = 0x194,    /* -> inner object; its byte +0x1A is the mode */
    EQUIP_FLAGS         = 0x1A4,    /* u32 flag bits */
    EQUIP_INNER_MODE    = 0x1A,
};

/* TItemShoot: the shot object */
enum {
    SHOOT_POS        = 0x1C,    /* vec3: start position (copied from the argument) */
    SHOOT_ANGLE_X    = 0x28,    /* angle written by Vec3_ToAngles */
    SHOOT_ROT_Y      = 0x2C,    /* s32 angle units: atan2(vel x, vel z) */
    SHOOT_ANGLE_Z    = 0x30,
    SHOOT_SPEED      = 0x34,    /* f32: the speed argument */
    SHOOT_VEL        = 0x38,    /* vec3: direction * distance / speed (x; y at +0x3C, z at +0x40) */
    SHOOT_VEL_Y      = 0x3C,
    SHOOT_VEL_Z      = 0x40,
    SHOOT_TARGET     = 0x44,    /* vec3: end position */
    SHOOT_FIELD_50   = 0x50,    /* cleared */
    SHOOT_ITEM_D8    = 0x54,    /* the item's D8 field */
};
#define RAD_TO_ANGLE_UNITS G_ANGLE16_PER_RAD  /* f64 10430.38 = 65536 / 2pi */

/* the quest record: the saved/restored interpreter state (0x174 bytes, same layout as the G_QOPC_* globals) */
enum {
    QREC_CODE         = 0x00,   /* -> the script code section */
    QREC_LABELS       = 0x04,   /* -> the label table */
    QREC_REGS         = 0x08,   /* -> the 0x400-byte register file */
    QREC_MSG_WINDOW   = 0x0C,
    QREC_STACK_DEPTH  = 0x1C,
    QREC_SCRIPT_POS   = 0x20,
    QREC_MSG_ID       = 0x2C,
    QREC_ARG_SLOTS    = 0x34,   /* 0x20 bytes */
    QREC_BLOCK_54     = 0x54,   /* 0x100 bytes */
};
#define QREC_BLOCK_54_GLOBAL G_QREC_BLOCK_54_GLOBAL

/* creature figures (Boma, Dark Gunner, Wolf): shared base fields */
enum {
    FIG_STATE        = 0xB8,    /* s16: animation / action state */
    FIG_SE_EMITTER   = 0x174,   /* sound-effect emitter handed to SE_Play */
    FIG_VALUE_538    = 0x538,   /* u32 value looked up in a cached table */
    FIG_TYPE_540     = 0x540,   /* wolf variant index (selects the model) */
    DGUN_TIMER_554   = 0x554,   /* u32: truncated float */
    DGUN_FIELD_558   = 0x558,
    DGUN_FLAG_560    = 0x560,
    DGUN_COUNT_564   = 0x564,
};
#define CP_F32_ANGLE_PER_DEG 0x5354 /* r2 pool: f32 182.04444 = 65536 / 360 */

/* ---- batch 2 names ---- */
/* card sprite draw (CardDraw_DrawCardFromAeFrame) */
enum {
    AEFRAME_COLOR     = 0x54,   /* u32: the frame's texture colour (modulated with the packed colour) */
    AEFRAME_X         = 0x5C,   /* f32 */
    AEFRAME_Y         = 0x60,   /* f32 */
    AEFRAME_SCALE     = 0x78,   /* f32 */
    DRAWOBJ_Z         = 0x0C,   /* f32 */
    DRAWOBJ_FLAGS     = 0x10,   /* u16; bit 4 -> sprite flag 0x08000000 */
    DRAWOBJ_CHAN0     = 0x14,   /* f32 0..1 channels: 0 is the top byte of the packed colour, 3 the low byte */
    DRAWOBJ_CHAN1     = 0x18,
    DRAWOBJ_CHAN2     = 0x1C,
    DRAWOBJ_CHAN3     = 0x20,
    STK_GLYPH_W       = 0x18,   /* f32 pair filled by CardGlyph_GetSize */
    STK_GLYPH_H       = 0x1C,
    STK_SPRITE_X      = 0x20,   /* vec3 handed to DrawCardSprite */
    STK_SPRITE_Y      = 0x24,
    STK_SPRITE_Z      = 0x28,
};
#define CP_DRAW_255    0x4288   /* r2 pool: f32 255.0 */
#define CP_DRAW_1_0    0x4284   /* r2 pool: f32 1.0 */
#define CP_DRAW_0_5    0x4280   /* r2 pool: f32 0.5 */
/* Dice_ApplyModifiers */
enum {
    SESSION_SERVER   = 0x1ED4, /* -> the object whose +0x1B3C is the assist list */
    H118G2_PL_PLAYER_NO     = 0x40,   /* s16 */
    DICE_VALUES       = 0x58,   /* s8[2]: the two dice */
    DICE_MAX          = 9,
};
/* StageComp_FlashLight_Render */
enum {
    FLASH_LIGHT_BASE  = 0x04,   /* u32: the light index minus 1 */
    FLASH_REF_BRIGHT  = 0x14,   /* f32: reference brightness for the distance attenuation */
    FLASH_POS         = 0x1C,   /* vec3: the light position (before the camera transform) */
    FLASH_SPOT_CUTOFF = 0x40,   /* f32: the spot cut-off angle */
    STK_LIGHT_POS     = 0x08,   /* vec3 */
    STK_LIGHT_DIR     = 0x14,   /* vec3 */
    STK_LIGHT_DIR_Y   = 0x18,
    STK_LIGHT_DIR_Z   = 0x1C,
};
/* TPlayerEffModel */
enum { PEM_ENTRY = 0x2C, PEM_MOTION = 0x30, PEM_OWNER = 0x34 };
/* TFieldOccupancy */
enum {
    OCC_YAW           = 0x38,   /* f32 camera yaw in degrees */
    OCC_DISTANCE      = 0x24,   /* f32 */
    OCC_FOCUS         = 0x2C,   /* vec3 (copied again to +0x48) */
    OCC_FOCUS2        = 0x48,   /* vec3 */
    FIELDOCC_ROW          = 0xC4,   /* s32: the area / grid index (-1 becomes 0) */
    OCC_REQUEST       = 0xCC,   /* u32: refresh request pending */
    OCC_FRAMES        = 0xD0,   /* s32: frame counter, bumped every update */
    FIELDOCC_COL          = 0xD4,   /* s32: the selected camera zone (< 0 = none) */
};
#define FIELDOCC_RANGE_TABLE G_FIELDOCC_RANGE_TABLE  /* per area 0x2D0 bytes of 0x48-byte zone records */
#define CP_OCC_ZERO    0x3D28       /* r2 pool: f32 0.0 */
#define ANGLE_UNITS_PER_RAD G_ANGLE_UNITS_PER_RAD_8041C670 /* f64 10430.38 = 65536 / 2pi */
#define ANGLE_UNIT_TO_DEG   G_ANGLE_UNIT_TO_DEG /* f64 0.0054931640625 = 360 / 65536 */
/* TObjKazariCard and the shared indexed-model tables */
#define INDEXED_MODEL_ARRAY G_TWOBUF_MODEL_TABLE /* bin models by index */
#define INDEXED_MESH_ARRAY  G_TWOBUF_OBJ_TABLE /* IndexedMesh objects by index (0 = none) */
enum {
    KAZ_AUX           = 0xAC,   /* bin-model entry aux */
    KAZ_ENTRY         = 0xB0,   /* bin-model entry */
    KAZ_MESH          = 0xB4,   /* IndexedMesh or 0 */
    KAZ_MOTION        = 0xB8,
    KAZ_FLOAT_BC      = 0xBC,
    KAZ_BYTE_C2       = 0xC2,   /* high byte of the record's +0x38 */
    KAZ_BYTE_C3       = 0xC3,   /* low byte */
    KAZREC_MODEL      = 0x30,   /* spawn record: model index */
    KAZREC_FLAGS      = 0x34,   /* bit 0 = measure the entry's size */
    KAZREC_VALUE      = 0x38,
};
/* Battle_SumPlayerCardStats: 25 entries of 16 bytes */
enum {
    SUMSTAT_LIST      = 0xCBC,  /* entry +0 s16 handle */
    SUMSTAT_LIST_VAL  = 0xCBE,  /* entry +2 s16 value */
    SUMSTAT_LIST_REL  = 0xCC4,  /* entry +8 s32: relative level */
    SUMSTAT_LIST_EXTRA = 0xCC8, /* entry +0xC s32 */
    SUMSTAT_COUNT     = 0xE4C,
    SUMSTAT_ACTIONS   = 0xE50,
    SUMSTAT_ENTRY_MAX = 0x19,
};
/* TCardMapData_LoadIntoCurrent */
#define MAP_DATA_SIZE       0x5A18
#define MAP_CAMERAS         0x1518  /* 10 camera records of 0x48 per side (side stride 0x2D0) */
#define MAP_GRIDS           0x118   /* 10 grids of 0x100 per side (side stride 0xA00) */
#define MAP_EXTRA_CAM_A     0x1AB8  /* three more 0x48-byte camera records per side */
#define MAP_EXTRA_CAM_B     0x1B48
#define MAP_EXTRA_CAM_C     0x1BD8
#define MAP_FILE_ID_BASE    0x1F5   /* file id of map index 0 */
/* TCardPsoText2: a pool of 10 text lines linked in a list */
enum {
    TXT_POOL          = 0x1C,   /* -> the 10 lines */
    TXT_BUFFER        = 0x20,   /* 0x800-byte text buffer */
    TXT_FREE_HEAD     = 0x24,
    LINE_NEXT         = 0x08,
    LINE_PREV         = 0x0C,
    LINE_SIZE         = 0x434,
    TXT_LINE_COUNT    = 10,
};
/* scenario choice chunk files / map .bin names */
#define CHOICE_FILENAME_BUF G_CHOICE_FILENAME_BUF /* static buffer the name is formatted into */
#define STR_DOT_BIN         G_STR_DOT_BIN /* ".bin" */
#define STR_FMT_SSS         G_STR_FMT_SSS /* "%s%s%s" */
enum {
    SCENARIO_CHUNKS   = 0x84,
    CHUNK_FLAGS       = 0x14,   /* bit 1 / 2 / 4 select which name gets the language suffix */
    CHUNK_NAME_B      = 0x18,
    CHUNK_NAME_A      = 0x1C,
    CHUNK_NAME_C      = 0x20,
    OWNED_CARDS_MAX   = 0x1F4,
};
/* TCFigureCreatureBase_MoveEffectTask */
enum { MOVEFX_VEC_A = 0x3C, MOVEFX_VEC_B = 0x48 };
#define CP_ZERO_3558 0x3558         /* r2 pool: f32 0.0 */
#define CP_SCREEN_W  0x350C         /* r2 pool: f32 640.0 */
#define CP_SCREEN_H  0x3508         /* r2 pool: f32 480.0 */
/* TCCAeObjDeckCharaImage */
enum {
    DECK_PACKAGE      = 0x1C,   /* -> the AePackage child */
    DECK_LAYER        = 0x20,   /* -> the layer created once the package is ready */
    DECK_START        = 0x28,   /* vec3 */
    DECK_POS          = 0x34,   /* vec3 (current x at +0x34, y at +0x38) */
    DECK_POS_Y        = 0x38,
    DECK_TARGET       = 0x40,   /* vec3 (x at +0x40, y at +0x44) */
    DECK_TARGET_Y     = 0x44,
    DECK_REQUESTS     = 0x4C,   /* bit 0: set flag 0x20 on the layer, bit 1: clear its flag */
};
/* MapMsg_PickLine / AITalk_PickLine */
#define INT_TO_DOUBLE_BIAS_B G_BIAS_DBL_TALK /* f64 0x4330000080000000 */
#define CP_RAND_TO_UNIT      0x307C      /* r2 pool: f32 1/32768 (scales rand()) */
#define CP_PERCENT           0x3078      /* r2 pool: f32 0.01 */
#define MAPMSG_RECORDS       0x28F0      /* per group (stride 0x1040): 13 records of 0x104 */
enum {
    MSGREC_CHANCE     = 0x02,   /* s16: percent chance the message plays */
    AITALK_GROUPS     = 0x70,   /* u32[] by list index: line groups */
    TEXT_ID_TABLE_MAX = 0x480,
};
#define AITALK_TEXT_IDS G_AITALK_TEXT_IDS /* s16 text id -> string id */

/* ---- round 2 names: same spelling / value as the other port files use for the same class and field ---- */
enum {
    OBJ_VTABLE          = 0x18,     /* every object: its class vtable pointer */
    OBJ_POS             = 0x38,     /* TObjFieldBase: position vec3 */
    PLAYER_POS_X        = 0x38,     /* TObjPlayer: position x (y at +0x3C, z at +0x40) */
    ENEMY_HEIGHT_OFFSET = 0x32C,    /* TObjEnemyBase: s16, starts as a copy of ENEMY_BASE_HEIGHT */
    STK_A_Z             = 0x28,     /* StarLightChild.Update stack: z of the point A copy (0.0) */
    STK_B_Z             = 0x1C,     /* z of the point B copy (0.0) */
    QUESTCOL_ID         = 6,        /* TObjQuestCol: u16 object id */
    SETENEMY_SIZE       = 0x48,     /* enemy set record size */
    SETENEMY_ID         = 0xA,      /* u16 running id (+0x1000 alias) */
    SETENEMY_FIELD_4    = 4,        /* u16 slot counter */
    SETOBJ_SIZE         = 0x44,     /* object set record size */
    SETOBJ_FLAGS        = 2,        /* u16, cleared on load */
    OVFIG_CLEARED       = 0x458,    /* creature figure state: word cleared */
    OVL_ANCHOR_N        = 0x4A8,    /* s32 number of recorded anchor points */
    FIG_FADE            = 0x4E8,    /* f32 appear fade */
    BATTLE_ASSIST_LIST  = 0x1B3C,   /* battle server: the assist list */
    SRV_SESSIONS        = 0xE00,    /* card server: 4 pointers to PlayerSession */
    FIELDOCC_HEIGHT     = 0x3C,     /* TFieldOccupancy: f32 */
    FIELDOCC_HORIZ      = 0x44,     /* f32 */
    BINMODEL_TEXTURES   = 0x430,    /* TBinModel: -> entries of 0x10 bytes (+8: the entry's object) */
    SCENARIO_USED_LIST  = 0x1C,     /* scenario: the used-chunk (choice) stack */
    DECK_START_Y        = 0x2C,     /* TCCAeObjDeckCharaImage: start vec3 y */
    DECK_START_Z        = 0x30,     /* start vec3 z */
    MOVEFX_VEC_A_Y      = 0x40,     /* MoveEffectTask: vector A y (x at +0x3C) */
    MOVEFX_VEC_A_Z      = 0x44,
    QREC_CHOSEN_REG     = 0x14,     /* byte: register index that receives the chosen item id */
    QREC_VA_FLAG        = 0x30,     /* word cleared by va_start / va_call */
    QREC_AWARD_ENTRY    = 0x15C,    /* -> the item-name entry object */
    QREC_AWARD_SELECT   = 0x160,    /* -> the item-name select object */
    QREC_AWARD_OK_WIN   = 0x164,    /* -> the "item OK" window */
    QREC_ITEM_WND       = 0x168,    /* -> the item-select window */
    QREC_ITEM_WND_ON    = 0x16C,    /* nonzero while the item-select window exists */
};
#define FIELDOCC_ROW_STRIDE  0x2D0u
#define FIELDOCC_COL_STRIDE  0x48u
#define MAPMSG_GROUP_STRIDE  0x1040
#define MAPMSG_RECORD_SIZE   0x104
/* r13 small-data globals */
#define SD_QOPC_SCRIPT_BASE G_TEXT_MARKUP_BASE_8057CA10
#define SD_QOPC_CHOSEN_REG SMALL_DATA(-0x54F8)
#define SD_QOPC_VA_FLAG G_SD_QOPC_VA_FLAG
#define SD_QOPC_AWARD_ENTRY SMALL_DATA(-0x54D0)
#define SD_QOPC_AWARD_SELECT SMALL_DATA(-0x54CC)
#define SD_QOPC_AWARD_OK_WIN SMALL_DATA(-0x54C8)
#define SD_QOPC_ITEM_WND SMALL_DATA(-0x54C4)
#define SD_QOPC_ITEM_WND_ON SMALL_DATA(-0x54C0)
#define SD_SET_ID_COUNTER G_SD_SET_ID_COUNTER
#define SD_SET_SLOT_COUNTER G_SD_SET_SLOT_COUNTER
#define SD_QUESTCOL_CTRL G_SD_QUESTCOL_CTRL
#define SD_AREA_FLAGS SMALL_DATA(-0x5674)
#define SD_AREA_FLAGS_SRC G_SD_AREA_FLAGS_SRC
#define SD_BIRD_MODEL SMALL_DATA(-0x4DA8)
#define SD_BIRD_TEXLIST SMALL_DATA(-0x4DA4)
#define SD_BIRD_TABLE G_SD_BIRD_TABLE
#define SD_BOMA_STATIC_A SMALL_DATA(-0x48B8)
#define SD_BOMA_STATIC_A_INIT SMALL_DATA(-0x48B4)
#define SD_BOMA_STATIC_B SMALL_DATA(-0x48B0)
#define SD_BOMA_STATIC_B_INIT SMALL_DATA(-0x48AC)
#define SD_DARKGUNNER_FIGDATA G_SD_DARKGUNNER_FIGDATA
#define SD_DG_GUN_MODEL G_SD_DG_GUN_MODEL
#define SD_DG_TEXLIST_LIGHT G_SD_DG_TEXLIST_LIGHT
#define SD_DG_TEXLIST_DARK G_SD_DG_TEXLIST_DARK
#define DGUNNER_GROUP_A G_DGUNNER_GROUP_A
#define DGUNNER_GROUP_B G_DGUNNER_GROUP_B
#define SD_WOLF_FIGDATA G_SD_WOLF_FIGDATA
#define SD_WOLF_STATIC_A SMALL_DATA(-0x4550)
#define SD_WOLF_STATIC_A_INIT SMALL_DATA(-0x454C)
#define SD_WOLF_STATIC_B SMALL_DATA(-0x4548)
#define SD_WOLF_STATIC_B_INIT SMALL_DATA(-0x4544)
#define SD_CREATURE_SHARED_REFS SMALL_DATA(-0x4524)
#define SD_CREATURE_SHARED_BUF3 SMALL_DATA(-0x4534)
#define SD_CREATURE_SHARED_NEW2 SMALL_DATA(-0x4520)
#define SD_FLASH_COLOR_R_INIT SMALL_DATA(-0x4338)
#define SD_FLASH_COLOR_R SMALL_DATA(-0x433C)
#define SD_FLASH_COLOR_G_INIT SMALL_DATA(-0x4330)
#define SD_FLASH_COLOR_G SMALL_DATA(-0x4334)
#define SD_FLASH_COLOR_B_INIT SMALL_DATA(-0x4328)
#define SD_FLASH_COLOR_B SMALL_DATA(-0x432C)
#define SD_SHARED_EFFECT_MODEL G_SD_SHARED_EFFECT_MODEL
#define GLOBAL_TWOBUF_COUNT SMALL_DATA(-0x42CC)
#define GLOBAL_TWOBUF_42D0 SMALL_DATA(-0x42D0)
#define SD_INDEXED_MESH_MODEL G_SD_INDEXED_MESH_MODEL
#define STORY_BUF_A G_STORY_BUF_A
#define SD_DECK_EASE_INIT SMALL_DATA(-0x3BEC)
#define SD_DECK_EASE SMALL_DATA(-0x3BF0)

/* TObjEnemyBase fields (named in readability round 3). */
enum {
    ENEMY_CURRENT_DERIVED_B = 0x32E,   /* s16 current value of ENEMY_DERIVED_B, clamped to 0..max */
    ENEMY_ATTACK_MIN = 0x2C8,   /* s16 current attack, fixed part (entry s16 +0) */
    ENEMY_BASE_ATTACK_MIN = 0x2C0,   /* s16 base copy of ENEMY_ATTACK_MIN (entry s16 +0) */
    ENEMY_ATTACK_RANGE = 0x2CA,   /* s16 current attack, random part (starts 0) */
    ENEMY_BASE_ATTACK_RANGE = 0x2C2,   /* s16 base copy of ENEMY_ATTACK_RANGE (starts 0) */
    ENEMY_EVASION = 0x2CC,   /* s16 current evasion (entry s16 +4) */
    ENEMY_BASE_EVASION = 0x2C4,   /* s16 base copy of ENEMY_EVASION (entry s16 +4) */
    ENEMY_DEFENSE = 0x2CE,   /* s16 current defense (entry s16 +8) */
    ENEMY_BASE_DEFENSE = 0x2C6,   /* s16 base copy of ENEMY_DEFENSE (entry s16 +8) */
    ENEMY_ACCURACY = 0x2D0,   /* s16 accuracy used in the hit roll */
    ENEMY_CRIT_CHANCE = 0x2D2,   /* s16 critical hit chance (entry s16 +0xC) */
    ENEMY_ELEMENT_BONUS_3 = 0x2EE,   /* s16 elemental damage bonus, element slot 3 */
    ENEMY_ELEMENT_BONUS_4 = 0x2F0,   /* s16 elemental damage bonus, element slot 4 */
    ENEMY_ELEMENT_BONUS_2 = 0x2EC,   /* s16 elemental damage bonus, element slot 2 */
    ENEMY_ELEMENT_BONUS_1 = 0x2EA,   /* s16 elemental damage bonus, element slot 1 */
    ENEMY_ELEMENT_BONUS_0 = 0x2E8,   /* s16 elemental damage bonus, element slot 0 */
    ENEMY_ELEMENT_RESIST_3 = 0x2F8,   /* s16 elemental resistance percent, element slot 3 */
    ENEMY_ELEMENT_RESIST_4 = 0x2FA,   /* s16 elemental resistance percent, element slot 4 */
    ENEMY_ELEMENT_RESIST_2 = 0x2F6,   /* s16 elemental resistance percent, element slot 2 */
    ENEMY_ELEMENT_RESIST_1 = 0x2F4,   /* s16 elemental resistance percent, element slot 1 */
    ENEMY_ELEMENT_RESIST_0 = 0x2F2,   /* s16 elemental resistance percent, element slot 0 */
};

/* EnemyDefinition fields (named in readability round 3). */
enum {
    ENEMYDEF_ACCURACY = 0xA,   /* s16 accuracy; enemy field 0x2D0 = this * 0.1 */
    ENEMYDEF_CRIT_CHANCE = 0xC,   /* s16 critical hit chance, copied to enemy 0x2D2 */
};

/** 800170A0 PSO3_TObjEnemyBase_InitStatsFromEntry (89 instructions). Stores the stats entry pointer (if given), derives the stat fields from it and clears the status words; returns 1, or 0 when no entry exists. */
void port_TObjEnemyBase_InitStatsFromEntry(CPUState* ctx) {
    const u32 self = ctx->gpr[3], entry = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 e;
    /* a new entry replaces the stored one; with no argument keep the stored entry (none: fail) */
    if (entry != 0) {
        g_w32(ctx, self + ENEMY_DEFINITION, entry);
        e = g_u32(ctx, self + ENEMY_DEFINITION);
        a84_g5_stats(ctx, self, e);
        g_w16(ctx, self + ENEMY_HEIGHT_OFFSET, (u16)g_s16(ctx, self + ENEMY_BASE_HEIGHT));
        g_w16(ctx, self + ENEMY_CURRENT_DERIVED_B, (u16)g_s16(ctx, self + ENEMY_DERIVED_B));
    } else {
        e = g_u32(ctx, self + ENEMY_DEFINITION);
        if (e == 0) { ctx->gpr[3] = 0; port_frame_leave(ctx, 0x20); return; }
        a84_g5_stats(ctx, self, e);
    }
    /* copy the entry's first three shorts into both the current and the maximum fields */
    e = g_u32(ctx, self + ENEMY_DEFINITION);
    const u16 v0 = (u16)g_s16(ctx, e);
    const double f1 = read_f64(ctx, CONST_DOUBLE_AS_INT_BIAS);
    ctx->fpr[1] = f1;
    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - CP_F32_0_1));
    g_w16(ctx, self + ENEMY_ATTACK_MIN, v0);
    g_w16(ctx, self + ENEMY_BASE_ATTACK_MIN, v0);
    g_w16(ctx, self + ENEMY_ATTACK_RANGE, 0);
    g_w16(ctx, self + ENEMY_BASE_ATTACK_RANGE, 0);
    e = g_u32(ctx, self + ENEMY_DEFINITION);
    g_w32(ctx, sp + 8, 0x43300000u);
    const u16 v4 = (u16)g_s16(ctx, e + 4);
    g_w16(ctx, self + ENEMY_EVASION, v4);
    g_w16(ctx, self + ENEMY_BASE_EVASION, v4);
    e = g_u32(ctx, self + ENEMY_DEFINITION);
    const u16 v8 = (u16)g_s16(ctx, e + 8);
    g_w16(ctx, self + ENEMY_DEFENSE, v8);
    g_w16(ctx, self + ENEMY_BASE_DEFENSE, v8);
    e = g_u32(ctx, self + ENEMY_DEFINITION);
    g_w32(ctx, sp + 0xC, (u32)(s32)g_s16(ctx, e + ENEMYDEF_ACCURACY) ^ 0x80000000u);
    set_fpr(ctx, 0, (float)(read_f64(ctx, sp + 8) - f1));
    set_fpr(ctx, 0, (float)(ctx->fpr[2] * ctx->fpr[0]));
    /* ps0 = int(entry s16 +0xA) * 0.1 via the 2^52 bias trick, then fctiwz (truncate) and store the low word */
    u64 converted;
    if (ppc_fctiw(ctx, ctx->fpr[0], true, &converted)) {
        union {u64 u; double d;} value = {converted}; ctx->fpr[0] = value.d;
    }
    union {double d; u64 u;} bits = {ctx->fpr[0]};
    g_w32(ctx, sp + 0x10, (u32)(bits.u >> 32)); g_w32(ctx, sp + 0x14, (u32)bits.u);
    g_w16(ctx, self + ENEMY_ACCURACY, (u16)g_u32(ctx, sp + 0x14));
    e = g_u32(ctx, self + ENEMY_DEFINITION);
    g_w16(ctx, self + ENEMY_CRIT_CHANCE, (u16)g_s16(ctx, e + ENEMYDEF_CRIT_CHANCE));
    /* clear the status words */
    g_w16(ctx, self + ENEMY_ELEMENT_BONUS_3, 0);
    g_w16(ctx, self + ENEMY_ELEMENT_BONUS_4, 0);
    g_w16(ctx, self + ENEMY_ELEMENT_BONUS_2, 0);
    g_w16(ctx, self + ENEMY_ELEMENT_BONUS_1, 0);
    g_w16(ctx, self + ENEMY_ELEMENT_BONUS_0, 0);
    g_w16(ctx, self + ENEMY_ELEMENT_RESIST_3, 0);
    g_w16(ctx, self + ENEMY_ELEMENT_RESIST_4, 0);
    g_w16(ctx, self + ENEMY_ELEMENT_RESIST_2, 0);
    g_w16(ctx, self + ENEMY_ELEMENT_RESIST_1, 0);
    g_w16(ctx, self + ENEMY_ELEMENT_RESIST_0, 0);
    ctx->gpr[3] = 1;
    port_frame_leave(ctx, 0x20);
}

/** 80022FB0 PSO3_SysInit_SceneFiles_Init (62 instructions). Clears the 8 scene-file slots, then for the current scene's file list allocates a buffer per file (by size) and loads each file into it. */
void port_SysInit_SceneFiles_Init(CPUState* ctx) {
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 slots = SCENE_FILE_SLOTS;
    /* empty every slot buffer pointer */
    for (u32 i = 0; i < SCENE_FILE_SLOT_MAX; i++) g_w32(ctx, slots + i * 8 + 4, 0);
    ctx->gpr[3] = 0x40;
    u32 r3 = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) << 3;
    /* this scene's list of files (8-byte entries) */
    const u32 list = SCENE_FILE_LISTS + r3;
    ctx->gpr[28] = list;
    if (g_u32(ctx, list) != 0) {
        const u32 count = g_u32(ctx, list + 4);
        ctx->gpr[27] = count;
        if (count < SCENE_FILE_SLOT_MAX) {
    /* pass 1: allocate a buffer per file, sized from the file (stop if a file is missing) */
            bool aborted = false;
            u32 off = 0;
            for (u32 i = 0; i < count; i++) {
                const u32 name = g_u32(ctx, g_u32(ctx, list) + off);
                r3 = guest_call(ctx, PSO3_File_GetSize_8004D4B4, name);
                if ((s32)r3 <= -1) { aborted = true; break; }
                r3 = guest_call(ctx, PSO3_SysHeap_Alloc_8038CF94, r3);
                g_w32(ctx, slots + off + 4, r3);
                off += 8;
            }
            if (!aborted) {
    /* pass 2: load every file into its buffer */
                off = 0;
                for (u32 i = 0; i < count; i++) {
                    const u32 name = g_u32(ctx, g_u32(ctx, list) + off);
                    const u32 entry = slots + off;
                    const u32 buf = g_u32(ctx, entry + 4);
                    r3 = guest_call(ctx, PSO3_File_LoadCached, name, buf);
                    g_w32(ctx, entry, r3);
                    off += 8;
                }
            }
        }
    }
    ctx->gpr[3] = r3;
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8003316C PSO3_TEffStarLightChild_Update (95 instructions). Moves the child's two 2D points toward their targets (midpoint / second pair); deletes the object when the points leave their range or when both have arrived. */
void port_TEffStarLightChild_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    const double f6 = g_f32(ctx, GUEST_R2 - CP_F32_0_0), f5 = g_f32(ctx, GUEST_R2 - CP_F32_0_5);
    ctx->gpr[30] = self;
    ctx->gpr[31] = 0;
    /* midpoint = 0.5 * (A + B) per axis; both points are copied to stack vec3s with z = 0 */
    write_f32(ctx, sp + STK_MID_Z, f6);
    const double f4 = g_f32(ctx, self + STAR_A_X), f3 = g_f32(ctx, self + STAR_B_X);
    double f0 = (float)(f4 + f3);
    f0 = (float)(f5 * f0);
    write_f32(ctx, sp + STK_MID_X, f0);
    const double f2 = g_f32(ctx, self + STAR_A_Y), f1 = g_f32(ctx, self + STAR_B_Y);
    f0 = (float)(f2 + f1);
    write_f32(ctx, sp + STK_A_Z, f6);
    write_f32(ctx, sp + STK_A_VEC, f4);
    f0 = (float)(f5 * f0);
    write_f32(ctx, sp + STK_A_Y, f2);
    write_f32(ctx, sp + STK_MID_Y, f0);
    write_f32(ctx, sp + STK_B_Z, f6);
    write_f32(ctx, sp + STK_B_VEC, f3);
    write_f32(ctx, sp + STK_B_Y, f1);
    /* move point A towards the midpoint by the step, then store it back */
    set_fpr(ctx, 1, g_f32(ctx, self + STAR_STEP));
    guest_call(ctx, PSO3_Vec3_MoveTowards_8009F624, sp + STK_A_VEC, sp + STK_MID_X, sp + STK_A_VEC);
    write_f32(ctx, self + STAR_A_X, g_f32(ctx, sp + STK_A_VEC));
    write_f32(ctx, self + STAR_A_Y, g_f32(ctx, sp + STK_A_Y));
    /* same for point B */
    set_fpr(ctx, 1, g_f32(ctx, self + STAR_STEP));
    guest_call(ctx, PSO3_Vec3_MoveTowards_8009F624, sp + STK_B_VEC, sp + STK_MID_X, sp + STK_B_VEC);
    write_f32(ctx, self + STAR_B_X, g_f32(ctx, sp + STK_B_VEC));
    write_f32(ctx, self + STAR_B_Y, g_f32(ctx, sp + STK_B_Y));
    /* in-range test: fcmpo + cror, so every compare is "ge" / "le" and false for NaN */
    /* all four coordinates must lie inside -100..740 (x) and -100..580 (y) */
    u32 inside = 0;
    const double lo = g_f32(ctx, GUEST_R2 - CP_F32_NEG100);
    set_fpr(ctx, 2, lo);
    f0 = g_f32(ctx, self + STAR_A_X);
    if (f0 > lo || f0 == lo) {
        const double hiA = g_f32(ctx, GUEST_R2 - CP_F32_X_MAX_740);
        set_fpr(ctx, 1, hiA);
        if (f0 < hiA || f0 == hiA) {
            double v = g_f32(ctx, self + STAR_A_Y);
            if (v > lo || v == lo) {
                const double hiB = g_f32(ctx, GUEST_R2 - CP_F32_Y_MAX_580);
                if (v < hiB || v == hiB) {
                    v = g_f32(ctx, self + STAR_B_X);
                    if ((v > lo || v == lo) && (v < hiA || v == hiA)) {
                        const double w = g_f32(ctx, self + STAR_B_Y);
                        set_fpr(ctx, 1, w);
                        if ((w > lo || w == lo) && (w < hiB || w == hiB)) inside = 1;
                    }
                }
            }
        }
    }
    ctx->gpr[31] = inside;
    /* leaving the range deletes the object; so does both points having reached the midpoint */
    if (inside == 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    } else {
        double a = g_f32(ctx, sp + STK_MID_X), b = g_f32(ctx, sp + STK_B_VEC);
        set_fpr(ctx, 1, a);
        if (a == b) {
            a = g_f32(ctx, sp + STK_MID_Y); b = g_f32(ctx, sp + STK_B_Y);
            set_fpr(ctx, 1, a);
            if (a == b) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        }
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 80033340 PSO3_TEffStarLightChild_Ctor (95 instructions). Constructs a star-light child effect: vtable, two points offset along the normalized direction, and a radius/length value. */
void port_TEffStarLightChild_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pA = ctx->gpr[4], pB = ctx->gpr[5], arg6 = ctx->gpr[6];
    const double arg1 = ctx->fpr[1], arg2 = ctx->fpr[2];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double of30 = ctx->fpr[30], op30 = ctx->ps1[30], of31 = ctx->fpr[31], op31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    port_save_fpr(ctx, sp + 0x40, 31);
    port_save_fpr(ctx, sp + 0x30, 30);
    ctx->fpr[30] = arg1;
    ctx->gpr[30] = pA;
    ctx->fpr[31] = arg2;
    ctx->gpr[29] = self;
    ctx->gpr[31] = pB;
    /* base object, then this class's vtable */
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg6);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TEffStarLightChild);
    const float zero = g_f32(ctx, GUEST_R2 - CP_F32_0_0);
    g_w32(ctx, self, g_u32(ctx, G_VTBL_PTR_TEFFSTARLIGHTCHILD));
    /* a divisor (arg 2) of 0 or less becomes 1.0 */
    if (ctx->fpr[31] < zero || ctx->fpr[31] == zero) set_fpr(ctx, 31, g_f32(ctx, GUEST_R2 - CP_F32_1_0));
    /* direction A -> B in 2D (z = 0), normalized; a zero-length direction stays all zero */
    write_f32(ctx, sp + STK_DIR_X, (float)((double)g_f32(ctx, pB) - (double)g_f32(ctx, pA)));
    const float dy = (float)((double)g_f32(ctx, pB + 4) - (double)g_f32(ctx, pA + 4));
    write_f32(ctx, sp + STK_DIR_Z, zero);
    write_f32(ctx, sp + STK_DIR_Y, dy);
    guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, sp + STK_DIR_X);
    if ((double)zero == ctx->fpr[1]) {
        write_f32(ctx, sp + STK_DIR_X, zero);
        write_f32(ctx, sp + STK_DIR_Y, zero);
        write_f32(ctx, sp + STK_DIR_Z, zero);
    } else {
        guest_call(ctx, PSO3_Nj_Vec3_Normalize, sp + STK_DIR_X);
    }
    /* point A = pB + (dir.y, dir.x) * offset (arg 1), point B = pB - (dir.y, dir.x) * offset */
    set_fpr(ctx, 1, g_f32(ctx, sp + STK_DIR_Y));
    set_fpr(ctx, 0, g_f32(ctx, pB));
    fmadds_to_fpr(ctx, 0, 1, 30, 0);
    write_f32(ctx, self + STAR_A_X, ctx->fpr[0]);
    set_fpr(ctx, 1, g_f32(ctx, sp + STK_DIR_X));
    set_fpr(ctx, 0, g_f32(ctx, pB + 4));
    fmadds_to_fpr(ctx, 0, 1, 30, 0);
    write_f32(ctx, self + STAR_A_Y, ctx->fpr[0]);
    set_fpr(ctx, 1, g_f32(ctx, sp + STK_DIR_Y));
    set_fpr(ctx, 0, g_f32(ctx, pB));
    ctx->fpr[1] = -ctx->fpr[1];
    fmadds_to_fpr(ctx, 0, 1, 30, 0);
    write_f32(ctx, self + STAR_B_X, ctx->fpr[0]);
    set_fpr(ctx, 1, g_f32(ctx, sp + STK_DIR_X));
    set_fpr(ctx, 0, g_f32(ctx, pB + 4));
    ctx->fpr[1] = -ctx->fpr[1];
    fmadds_to_fpr(ctx, 0, 1, 30, 0);
    write_f32(ctx, self + STAR_B_Y, ctx->fpr[0]);
    /* keep the y values ordered (A.y >= B.y) */
    const float y1 = g_f32(ctx, self + STAR_A_Y), y2 = g_f32(ctx, self + STAR_B_Y);
    if (y1 < y2 || y1 == y2) {
        write_f32(ctx, self + STAR_B_Y, y1);
        write_f32(ctx, self + STAR_A_Y, y2);
    }
    /* step = 0.5 * distance(A, B) / divisor */
    const float x1 = g_f32(ctx, self + STAR_A_X), x2 = g_f32(ctx, self + STAR_B_X);
    const float z1 = g_f32(ctx, self + STAR_A_Y), z2 = g_f32(ctx, self + STAR_B_Y);
    const float dx = (float)((double)x1 - (double)x2);
    const float dz = (float)((double)z1 - (double)z2);
    const float sum = (float)((double)(float)((double)dx * dx) + (double)(float)((double)dz * dz));
    set_fpr(ctx, 1, sum);
    guest_call(ctx, PSO3_sqrtf_80015100);
    const float k = g_f32(ctx, GUEST_R2 - CP_F32_0_5);
    ctx->gpr[3] = self;
    const float scaled = (float)(ctx->fpr[1] * (double)k);
    write_f32(ctx, self + STAR_STEP, (float)((double)scaled / ctx->fpr[31]));
    ctx->fpr[31] = of31; ctx->ps1[31] = (float)op31;
    ctx->fpr[30] = of30; ctx->ps1[30] = (float)op30;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x50);
}

/* TItemEquipBase fields (named in readability round 3). */
enum {
    OWNERTOT_EXTRA = 0x1C,   /* u32 in owner's +0x31C totals record; gets item EQUIP_BONUS_EXTRA */
};

/** 80066280 PSO3_TItemEquipBase_SubtractStatBlocks (89 instructions). Subtracts this item's stat bonuses from up to three stat blocks (a: three stat helpers, b: 0x20-byte block, c: 0x10-byte block). */
void port_TItemEquipBase_SubtractStatBlocks(CPUState* ctx) {
    const u32 self = ctx->gpr[3], blockA = ctx->gpr[4], blockB = ctx->gpr[5], blockC = ctx->gpr[6];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = blockA; ctx->gpr[29] = self; ctx->gpr[30] = blockB; ctx->gpr[31] = blockC;
    /* block a: subtract the three stat helpers' values */
    if (blockA != 0) {
        u32 v = guest_call(ctx, PSO3_Object_GetSignedHalf0G, self + EQUIP_STATS);
        guest_call(ctx, PSO3_TItemEquipBase_Stat_SubAt0, blockA, v);
        v = guest_call(ctx, PSO3_Object_GetSignedHalf2F, self + EQUIP_STATS);
        guest_call(ctx, PSO3_TItemEquipBase_Stat_SubAt2, blockA, v);
        v = guest_call(ctx, PSO3_Object_GetSignedHalf4D, self + EQUIP_STATS);
        guest_call(ctx, PSO3_TItemEquipBase_Stat_SubAt4, blockA, v);
    }
    /* block b: first short, the word at +0x1C, then five shorts from +2 */
    if (blockB != 0) {
        s32 v;
        v = g_s16(ctx, self + EQUIP_BONUS_0);
        g_w16(ctx, blockB + 0, (u32)(g_s16(ctx, blockB + 0) - v));
        v = (s32)g_u32(ctx, self + EQUIP_BONUS_WORD);
        g_w32(ctx, blockB + OWNERTOT_EXTRA, g_u32(ctx, blockB + OWNERTOT_EXTRA) - (u32)v);
        for (u32 i = 0; i < 5; i++) {
            v = g_s16(ctx, self + EQUIP_BONUS_ARR + i * 2);
            g_w16(ctx, blockB + 2 + i * 2, (u32)(g_s16(ctx, blockB + 2 + i * 2) - v));
        }
        ctx->gpr[3] = (u32)v;
    }
    /* block c: seven shorts */
    if (blockC != 0) {
        s32 v = 0;
        for (u32 i = 0; i < 7; i++) {
            v = g_s16(ctx, self + EQUIP_BONUS_C + i * 2);
            g_w16(ctx, blockC + i * 2, (u32)(g_s16(ctx, blockC + i * 2) - v));
        }
        ctx->gpr[3] = (u32)v;
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800731DC PSO3_TItemProShield_ApplyEquipFlags (94 instructions). Sets equip bits/bytes on a shield item from its type byte and mode. */
void port_TItemProShield_ApplyEquipFlags(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 full = guest_call(ctx, PSO3_TItemEquipBase_GetByteEE, self);
    ctx->gpr[30] = full;
    const u32 kind = full & 0xFF;
    /* special shield types set bits in the bit set / the flag word and the byte at +0x179 */
    switch (kind) {
    case 0x22: case 0x23:
        g_w32(ctx, self + EQUIP_FLAGS, g_u32(ctx, self + EQUIP_FLAGS) | 1);
        break;
    case 0x16:
        guest_call(ctx, PSO3_Bits32_Set, self + EQUIP_BITS, 0x80);
        break;
    case 0x31:
        guest_call(ctx, PSO3_TItemEquipBase_SetByte179, self, 0x3A);
        guest_call(ctx, PSO3_Bits32_Set, self + EQUIP_BITS, 2);
        g_w32(ctx, self + EQUIP_FLAGS, g_u32(ctx, self + EQUIP_FLAGS) | 2);
        break;
    case 0x30:
        guest_call(ctx, PSO3_TItemEquipBase_SetByte179, self, 0x28);
        break;
    case 0x2A:
        g_w32(ctx, self + EQUIP_FLAGS, g_u32(ctx, self + EQUIP_FLAGS) | 2);
        break;
    case 0x32:
        guest_call(ctx, PSO3_TItemEquipBase_SetByte179, self, 0x3A);
        g_w32(ctx, self + EQUIP_FLAGS, g_u32(ctx, self + EQUIP_FLAGS) | 2);
        break;
    default:
        break;
    }
    /* a family of shield types shares byte 0x22 + flag 2 */
    if (kind == 0x27 || (kind >= 0x33 && kind <= 0x39) || (kind >= 0x53 && kind <= 0x82) || kind == 0x52) {
        guest_call(ctx, PSO3_TItemEquipBase_SetByte179, self, 0x22);
        g_w32(ctx, self + EQUIP_FLAGS, g_u32(ctx, self + EQUIP_FLAGS) | 2);
    }
    /* the inner object's mode (1 or 3) adds flag 4 or 8 */
    const u32 inner = g_u32(ctx, self + EQUIP_INNER);
    ctx->gpr[3] = inner;
    const u32 mode = g_u8(ctx, inner + EQUIP_INNER_MODE);
    if (mode == 1) g_w32(ctx, self + EQUIP_FLAGS, g_u32(ctx, self + EQUIP_FLAGS) | 4);
    else if (mode == 3) g_w32(ctx, self + EQUIP_FLAGS, g_u32(ctx, self + EQUIP_FLAGS) | 8);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80076E40 PSO3_TItemShoot_Ctor (80 instructions). Builds the shot object: copies start/end positions, sets velocity (direction * distance / speed), Y rotation from atan2 and the angle vector, stores the item's D8 field; returns self. */
void port_TItemShoot_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], item = ctx->gpr[4], start = ctx->gpr[5], target = ctx->gpr[6];
    const double f30 = ctx->fpr[1];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double oldF30 = ctx->fpr[30], oldF31 = ctx->fpr[31], oldP30 = ctx->ps1[30], oldP31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[29] = item; ctx->gpr[28] = self; ctx->gpr[30] = start; ctx->gpr[31] = target;
    ctx->fpr[30] = f30;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, g_u32(ctx, G_WEIGHT_OWNER_PTR));
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemShoot); /* lis -0x7fbc; addi -0x3b8 */
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TITEMSHOOT));
    /* copy start and end positions; velocity starts as the end position */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + SHOOT_POS, start);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + SHOOT_TARGET, target);
    const u32 copied = ctx->gpr[3];
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + SHOOT_VEL, copied);
    write_f32(ctx, self + SHOOT_SPEED, f30);
    /* velocity = target - start; remember its length, normalize it and scale by length / speed */
    guest_call(ctx, PSO3_Nj_Vec3_Sub_803879F4, self + SHOOT_VEL, start);
    guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, self + SHOOT_VEL);
    const double f31 = ctx->fpr[1];
    ctx->fpr[31] = f31;
    guest_call(ctx, PSO3_Nj_Vec3_Normalize, self + SHOOT_VEL);
    set_fpr(ctx, 1, (float)(f31 / f30));
    const double scale = ctx->fpr[1];
    write_f32(ctx, self + SHOOT_VEL, (float)(g_f32(ctx, self + SHOOT_VEL) * scale));
    write_f32(ctx, self + SHOOT_VEL_Y, (float)(g_f32(ctx, self + SHOOT_VEL_Y) * scale));
    write_f32(ctx, self + SHOOT_VEL_Z, (float)(g_f32(ctx, self + SHOOT_VEL_Z) * scale));
    /* Y rotation = atan2(vel x, vel z) converted to angle units; the other angles come from the velocity vector */
    set_fpr(ctx, 1, g_f32(ctx, self + SHOOT_VEL));
    set_fpr(ctx, 2, g_f32(ctx, self + SHOOT_VEL_Z));
    guest_call(ctx, PSO3_atan2f_8001594C);
    const double angle = read_f64(ctx, RAD_TO_ANGLE_UNITS) * ctx->fpr[1];
    g_w32(ctx, self + SHOOT_ROT_Y, a84_g4_ctiwz(ctx, 0, angle, sp + 8));
    guest_call(ctx, PSO3_Vec3_ToAngles_8009F874, self + SHOOT_VEL, self + SHOOT_ANGLE_X, self + SHOOT_ANGLE_Z);
    g_w32(ctx, self + SHOOT_FIELD_50, 0);
    g_w32(ctx, self + SHOOT_ITEM_D8, guest_call(ctx, PSO3_TItem_Get_D8_8003BD0C, item));
    guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, self);
    ctx->gpr[3] = self;
    ctx->fpr[30] = oldF30; ctx->ps1[30] = (float)oldP30;
    ctx->fpr[31] = oldF31; ctx->ps1[31] = (float)oldP31;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 800B9FD8 PSO3_Area_GetCurrent_Thunk (52 instructions). Copies the area flag word, then clears/sets flag bits depending on the current area and the mode argument. */
void port_Area_GetCurrent_Thunk(CPUState* ctx) {
    const u32 mode = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = mode;
    g_w32(ctx, SD_AREA_FLAGS, g_u32(ctx, SD_AREA_FLAGS_SRC));
    const u32 area = guest_call(ctx, PSO3_Area_GetCurrent);
    if (area == 0) {
        u32 flags = g_u32(ctx, SD_AREA_FLAGS);
        flags |= 1;
        g_w32(ctx, SD_AREA_FLAGS, flags);
        for (u32 bit = 10; bit < 17; bit++) flags &= ~(1u << bit);
        g_w32(ctx, SD_AREA_FLAGS, flags);
    } else {
        const s32 m = (s32)mode;
        if (m == 1) guest_call(ctx, PSO3_Flags_ClearMask, area);
        else if (m == 0) guest_call(ctx, PSO3_Global_Set5674Bit0, area);
        else if (m == 2) guest_call(ctx, PSO3_Flags_ClearMask2, area);
        u32 flags = g_u32(ctx, SD_AREA_FLAGS);
        for (u32 bit = 11; bit < 15; bit++) flags &= ~(1u << bit);
        g_w32(ctx, SD_AREA_FLAGS, flags);
    }
    ctx->gpr[3] = 1;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TObject fields (named in readability round 3). */
enum {
    TOBJ_CHILD = 0x14,   /* first child of the quest collision base object */
    TOBJ_NEXT = 0xC,   /* next sibling, 0 at the end */
};

/** 800BE9B8 PSO3_FieldObj_ReleaseIfMatch_Thunk (58 instructions). Walks the object list and marks the first object matching one of six field-0 keys whose id (+6) equals the argument for deletion. */
void port_FieldObj_ReleaseIfMatch_Thunk(CPUState* ctx) {
    const u32 id = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = id;
    if ((s32)id >= 0) {
        u32 list = g_u32(ctx, SD_QUESTCOL_CTRL);
        ctx->gpr[3] = list;
        u32 next = g_u32(ctx, list + TOBJ_CHILD);
        ctx->gpr[31] = next;
        for (;;) {
            /* 0x800BEA74 */
            list = g_u32(ctx, SD_QUESTCOL_CTRL);
            ctx->gpr[3] = list;
            if (g_u32(ctx, list + TOBJ_CHILD) == 0 || next == 0) break;
            const u32 obj = next;
            next = g_u32(ctx, obj + TOBJ_NEXT);
            ctx->gpr[30] = obj;
            ctx->gpr[31] = next;
            bool match = false;
            for (u32 k = 0; k < 6; k++) {
                if (guest_call(ctx, PSO3_Field0_Equals, obj, g_u32(ctx, SMALL_DATA(-0x7B0C + 4 * k))) != 0) { match = true; break; }
            }
            if (!match) continue;
            if ((s32)g_u16(ctx, obj + QUESTCOL_ID) != (s32)id) continue;
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
            break;
        }
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* QuestVars fields (named in readability round 3). */
enum {
    QREC_MENU_WINDOW = 0x10,   /* -> quest menu window (TWindowMenu), closed when reset */
    QREC_STAT_ARG_1 = 0x170,   /* u16 statistic argument 1 (from QOp prepare_statistic) */
    QREC_STAT_ARG_2 = 0x172,   /* u16 statistic argument 2 (from QOp prepare_statistic) */
};

/** 8010A494 PSO3_QuestVars_SaveAndClear (74 instructions). Copies the quest variable globals (and two memmove blocks) into the save record at r3 and zeroes the ones that reset. */
void port_QuestVars_SaveAndClear(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* save the interpreter globals into the record */
    g_w32(ctx, self + QREC_CODE, g_u32(ctx, SD_QOPC_SCRIPT_BASE));
    g_w32(ctx, self + QREC_LABELS, g_u32(ctx, G_QOPC_LABELS_PTR));
    g_w32(ctx, self + QREC_REGS, g_u32(ctx, G_QOPC_REGS_PTR));
    g_w32(ctx, self + QREC_MSG_WINDOW, g_u32(ctx, G_QOPC_MSG_WINDOW));
    g_w32(ctx, self + QREC_MENU_WINDOW, g_u32(ctx, G_QOPC_MENU_WINDOW));
    g_w8(ctx, self + QREC_CHOSEN_REG, g_u8(ctx, SD_QOPC_CHOSEN_REG));
    g_w32(ctx, self + QREC_STACK_DEPTH, g_u32(ctx, G_QOPC_STACK_DEPTH));
    g_w32(ctx, self + QREC_SCRIPT_POS, g_u32(ctx, G_QOPC_SCRIPT_POS));
    g_w32(ctx, self + 0x24, g_u32(ctx, SMALL_DATA(-0x54EC)));
    g_w32(ctx, self + 0x28, g_u32(ctx, SMALL_DATA(-0x54E4)));
    g_w32(ctx, self + QREC_MSG_ID, g_u32(ctx, G_QOPC_MSG_ID));
    g_w32(ctx, self + QREC_VA_FLAG, g_u32(ctx, SD_QOPC_VA_FLAG));
    guest_call(ctx, SDK_memmove, self + QREC_ARG_SLOTS, G_ARG_SLOTS, 0x20);
    guest_call(ctx, SDK_memmove, self + QREC_BLOCK_54, QREC_BLOCK_54_GLOBAL, 0x100);
    /* the message window and the globals at -0x54FC / +0x15C..+0x16C reset after being saved */
    g_w32(ctx, G_QOPC_MSG_WINDOW, 0);
    g_w32(ctx, G_QOPC_MENU_WINDOW, 0);
    g_w8(ctx, self + 0x154, g_u8(ctx, SMALL_DATA(-0x54D8)));
    g_w8(ctx, self + 0x155, g_u8(ctx, SMALL_DATA(-0x54D7)));
    g_w16(ctx, self + 0x156, g_u16(ctx, SMALL_DATA(-0x54D6)));
    g_w16(ctx, self + 0x158, g_u16(ctx, SMALL_DATA(-0x54D4)));
    g_w32(ctx, self + QREC_AWARD_ENTRY, g_u32(ctx, SD_QOPC_AWARD_ENTRY));
    g_w32(ctx, SD_QOPC_AWARD_ENTRY, 0);
    g_w32(ctx, self + QREC_AWARD_SELECT, g_u32(ctx, SD_QOPC_AWARD_SELECT));
    g_w32(ctx, SD_QOPC_AWARD_SELECT, 0);
    g_w32(ctx, self + QREC_AWARD_OK_WIN, g_u32(ctx, SD_QOPC_AWARD_OK_WIN));
    g_w32(ctx, SD_QOPC_AWARD_OK_WIN, 0);
    g_w32(ctx, self + QREC_ITEM_WND, g_u32(ctx, SD_QOPC_ITEM_WND));
    g_w32(ctx, SD_QOPC_ITEM_WND, 0);
    g_w32(ctx, self + QREC_ITEM_WND_ON, g_u32(ctx, SD_QOPC_ITEM_WND_ON));
    g_w32(ctx, SD_QOPC_ITEM_WND_ON, 0);
    g_w16(ctx, self + QREC_STAT_ARG_1, g_u16(ctx, G_QOPC_STAT_ARG_2));
    g_w16(ctx, self + QREC_STAT_ARG_2, g_u16(ctx, G_QOPC_STAT_ARG_3));
    ctx->gpr[3] = 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8010A5BC PSO3_QuestVars_Restore (66 instructions). Copies the save record at r3 back into the quest variable globals and the two memmove blocks. */
void port_QuestVars_Restore(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* restore the interpreter globals from the record */
    g_w32(ctx, SD_QOPC_SCRIPT_BASE, g_u32(ctx, self + QREC_CODE));
    g_w32(ctx, G_QOPC_LABELS_PTR, g_u32(ctx, self + QREC_LABELS));
    g_w32(ctx, G_QOPC_REGS_PTR, g_u32(ctx, self + QREC_REGS));
    g_w32(ctx, G_QOPC_MSG_WINDOW, g_u32(ctx, self + QREC_MSG_WINDOW));
    g_w32(ctx, G_QOPC_MENU_WINDOW, g_u32(ctx, self + QREC_MENU_WINDOW));
    g_w8(ctx, SD_QOPC_CHOSEN_REG, g_u8(ctx, self + QREC_CHOSEN_REG));
    g_w32(ctx, G_QOPC_STACK_DEPTH, g_u32(ctx, self + QREC_STACK_DEPTH));
    g_w32(ctx, G_QOPC_SCRIPT_POS, g_u32(ctx, self + QREC_SCRIPT_POS));
    g_w32(ctx, SMALL_DATA(-0x54EC), g_u32(ctx, self + 0x24));
    g_w32(ctx, SMALL_DATA(-0x54E4), g_u32(ctx, self + 0x28));
    g_w32(ctx, G_QOPC_MSG_ID, g_u32(ctx, self + QREC_MSG_ID));
    g_w32(ctx, SD_QOPC_VA_FLAG, g_u32(ctx, self + QREC_VA_FLAG));
    guest_call(ctx, SDK_memmove, G_ARG_SLOTS, self + QREC_ARG_SLOTS, 0x20);
    guest_call(ctx, SDK_memmove, QREC_BLOCK_54_GLOBAL, self + QREC_BLOCK_54, 0x100);
    g_w8(ctx, SMALL_DATA(-0x54D8), g_u8(ctx, self + 0x154));
    g_w8(ctx, SMALL_DATA(-0x54D7), g_u8(ctx, self + 0x155));
    g_w16(ctx, SMALL_DATA(-0x54D6), g_u16(ctx, self + 0x156));
    g_w16(ctx, SMALL_DATA(-0x54D4), g_u16(ctx, self + 0x158));
    g_w32(ctx, SD_QOPC_AWARD_ENTRY, g_u32(ctx, self + QREC_AWARD_ENTRY));
    g_w32(ctx, SD_QOPC_AWARD_SELECT, g_u32(ctx, self + QREC_AWARD_SELECT));
    g_w32(ctx, SD_QOPC_AWARD_OK_WIN, g_u32(ctx, self + QREC_AWARD_OK_WIN));
    g_w32(ctx, SD_QOPC_ITEM_WND, g_u32(ctx, self + QREC_ITEM_WND));
    g_w32(ctx, SD_QOPC_ITEM_WND_ON, g_u32(ctx, self + QREC_ITEM_WND_ON));
    g_w16(ctx, G_QOPC_STAT_ARG_2, g_u16(ctx, self + QREC_STAT_ARG_1));
    g_w16(ctx, G_QOPC_STAT_ARG_3, g_u16(ctx, self + QREC_STAT_ARG_2));
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* QuestRecord fields (named in readability round 3). */
enum {
    QREC_STATISTIC_A = 0x170,   /* u16 saved quest statistic value (global r13-0x54B8) */
    QREC_STATISTIC_B = 0x172,   /* u16 saved quest statistic value (global r13-0x54B6) */
};

/** 8010A6C4 PSO3_QuestFile_ParseHeader (81 instructions). Byte-swaps the quest header fields, points the parsed record at its sections, clears it and byte-swaps the section table words. */
void port_QuestFile_ParseHeader(CPUState* ctx) {
    const u32 hdr = ctx->gpr[3], out = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = hdr;
    ctx->gpr[28] = out;
    /* byte-swap the header words (big-endian file -> host order) */
    guest_call(ctx, PSO3_ByteSwap32InPlace, hdr);
    guest_call(ctx, PSO3_ByteSwap32InPlace, hdr + 4);
    guest_call(ctx, PSO3_ByteSwap32InPlace, hdr + 8);
    guest_call(ctx, PSO3_ByteSwap16InPlace, hdr + 0xC);
    guest_call(ctx, PSO3_ByteSwap16InPlace, hdr + 0xE);
    guest_call(ctx, PSO3_ByteSwap16InPlace, hdr + 0x12);
    g_w16(ctx, G_QOPC_STAT_ARG_1, (u16)(s16)(s8)g_u8(ctx, hdr + 0x12));
    /* the record's three section pointers are header-relative offsets; the rest of the record starts cleared */
    g_w32(ctx, out, hdr + g_u32(ctx, hdr));
    g_w32(ctx, out + QREC_LABELS, hdr + g_u32(ctx, hdr + 4));
    g_w32(ctx, out + QREC_REGS, hdr + g_u32(ctx, hdr + 8));
    g_w32(ctx, out + QREC_MSG_WINDOW, 0);
    g_w32(ctx, out + 0x10, 0);
    g_w8(ctx, out + QREC_CHOSEN_REG, 0);
    g_w32(ctx, out + QREC_STACK_DEPTH, 0);
    g_w32(ctx, out + QREC_SCRIPT_POS, 0);
    g_w32(ctx, out + 0x24, 0);
    g_w32(ctx, out + 0x28, 0);
    g_w32(ctx, out + QREC_VA_FLAG, 0);
    guest_call(ctx, SDK_memset, out + QREC_ARG_SLOTS, 0, 0x20);
    guest_call(ctx, SDK_memset, g_u32(ctx, out + QREC_REGS), 0, 0x400);
    guest_call(ctx, SDK_memset, out + QREC_BLOCK_54, 0, 0x100);
    /* byte-swap the section table words (one per 4 bytes between header +4 and +8) */
    const u32 count = (g_u32(ctx, hdr + 8) - g_u32(ctx, hdr + 4)) >> 2;
    ctx->gpr[30] = count;
    for (u32 i = 0, off = 0; i < count; i++, off += 4) {
        ctx->gpr[29] = i; ctx->gpr[31] = off;
        guest_call(ctx, PSO3_ByteSwap32InPlace, g_u32(ctx, out + QREC_LABELS) + off);
    }
    /* clear the remaining saved-globals */
    g_w8(ctx, SMALL_DATA(-0x54D8), 0);
    g_w8(ctx, SMALL_DATA(-0x54D7), 0);
    g_w16(ctx, SMALL_DATA(-0x54D6), 0);
    g_w16(ctx, SMALL_DATA(-0x54D4), 0);
    g_w32(ctx, out + QREC_AWARD_ENTRY, 0);
    g_w32(ctx, out + QREC_AWARD_SELECT, 0);
    g_w32(ctx, out + QREC_AWARD_OK_WIN, 0);
    g_w32(ctx, out + QREC_ITEM_WND, 0);
    g_w32(ctx, out + QREC_ITEM_WND_ON, 0);
    g_w16(ctx, out + QREC_STATISTIC_A, 0);
    g_w16(ctx, out + QREC_STATISTIC_B, 0);
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8010CC80 PSO3_TQuestThread_CopyQuestRecord (67 instructions). Copies the 0x174-byte quest record from r4 into r3 word by word. */
void port_TQuestThread_CopyQuestRecord(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    g_w32(ctx, dst, g_u32(ctx, src));
    g_w32(ctx, dst + QREC_LABELS, g_u32(ctx, src + QREC_LABELS));
    g_w32(ctx, dst + QREC_REGS, g_u32(ctx, src + QREC_REGS));
    g_w32(ctx, dst + QREC_MSG_WINDOW, g_u32(ctx, src + QREC_MSG_WINDOW));
    g_w32(ctx, dst + QREC_MENU_WINDOW, g_u32(ctx, src + QREC_MENU_WINDOW));
    g_w8(ctx, dst + QREC_CHOSEN_REG, g_u8(ctx, src + QREC_CHOSEN_REG));
    g_w32(ctx, dst + 0x18, g_u32(ctx, src + 0x18));
    g_w32(ctx, dst + QREC_STACK_DEPTH, g_u32(ctx, src + QREC_STACK_DEPTH));
    g_w32(ctx, dst + QREC_SCRIPT_POS, g_u32(ctx, src + QREC_SCRIPT_POS));
    g_w32(ctx, dst + 0x24, g_u32(ctx, src + 0x24));
    g_w32(ctx, dst + 0x28, g_u32(ctx, src + 0x28));
    g_w32(ctx, dst + QREC_MSG_ID, g_u32(ctx, src + QREC_MSG_ID));
    g_w32(ctx, dst + QREC_VA_FLAG, g_u32(ctx, src + QREC_VA_FLAG));
    u32 r6 = src + 0x30, r7 = dst + 0x30;
    for (int i = 0; i < 4; i++) {
        const u32 w = g_u32(ctx, r6 + 4);
        r6 += 8;
        const u32 w2 = g_u32(ctx, r6);
        g_w32(ctx, r7 + 4, w);
        r7 += 8;
        g_w32(ctx, r7, w2);
    }
    r7 = dst + 0x50; r6 = src + 0x50;
    for (int i = 0; i < 0x20; i++) {
        const u32 w = g_u32(ctx, r6 + 4);
        r6 += 8;
        const u32 w2 = g_u32(ctx, r6);
        g_w32(ctx, r7 + 4, w);
        r7 += 8;
        g_w32(ctx, r7, w2);
    }
    g_w8(ctx, dst + 0x154, g_u8(ctx, src + 0x154));
    g_w8(ctx, dst + 0x155, g_u8(ctx, src + 0x155));
    g_w16(ctx, dst + 0x156, g_u16(ctx, src + 0x156));
    g_w16(ctx, dst + 0x158, g_u16(ctx, src + 0x158));
    g_w32(ctx, dst + QREC_AWARD_ENTRY, g_u32(ctx, src + QREC_AWARD_ENTRY));
    g_w32(ctx, dst + QREC_AWARD_SELECT, g_u32(ctx, src + QREC_AWARD_SELECT));
    g_w32(ctx, dst + QREC_AWARD_OK_WIN, g_u32(ctx, src + QREC_AWARD_OK_WIN));
    g_w32(ctx, dst + QREC_ITEM_WND, g_u32(ctx, src + QREC_ITEM_WND));
    g_w32(ctx, dst + QREC_ITEM_WND_ON, g_u32(ctx, src + QREC_ITEM_WND_ON));
    g_w16(ctx, dst + QREC_STATISTIC_A, g_u16(ctx, src + QREC_STATISTIC_A));
    g_w16(ctx, dst + QREC_STATISTIC_B, g_u16(ctx, src + QREC_STATISTIC_B));
}

/** 80122FA4 PSO3_EnemySet_AssignIds (52 instructions). Gives each 0x48-byte enemy-set entry its running id (+0x1000 alias) and slot counter, advancing the two global counters by the entry's count. */
void port_EnemySet_AssignIds(CPUState* ctx) {
    const u32 base = ctx->gpr[3], count = ctx->gpr[4], table = ctx->gpr[5];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[27] = base; ctx->gpr[28] = count; ctx->gpr[29] = table;
    for (s32 i = 0; i < (s32)count; i++) {
        const u32 entry = base + (u32)i * SETENEMY_SIZE;
        ctx->gpr[30] = (u32)i; ctx->gpr[26] = (u32)i * SETENEMY_SIZE; ctx->gpr[31] = entry;
        const u32 id = g_u32(ctx, SD_SET_ID_COUNTER);
        g_w32(ctx, SD_SET_ID_COUNTER, id + 1);
        g_w16(ctx, entry + SETENEMY_ID, (u16)(id + 0x1000));
        ctx->gpr[3] = g_u32(ctx, SD_SET_SLOT_COUNTER);
        g_w32(ctx, SD_SET_SLOT_COUNTER, ctx->gpr[3] + 1);
        g_w16(ctx, entry + SETENEMY_FIELD_4, (u16)ctx->gpr[3]);
        const s32 n = g_s16(ctx, entry + 6);
        if (n > 0) {
            const u32 slot = g_u32(ctx, SD_SET_SLOT_COUNTER);
            ctx->gpr[3] = g_u32(ctx, SD_SET_ID_COUNTER);
            g_w32(ctx, SD_SET_SLOT_COUNTER, slot + (u32)n);
            g_w32(ctx, SD_SET_ID_COUNTER, ctx->gpr[3] + (u32)(s32)g_s16(ctx, entry + 6));
        } else {
            const u32 found = guest_call(ctx, PSO3_Table_FindSubById2, table, entry);
            if ((s32)found > 0) {
                const u32 slot = g_u32(ctx, SD_SET_SLOT_COUNTER);
                const u32 id2 = g_u32(ctx, SD_SET_ID_COUNTER);
                g_w32(ctx, SD_SET_SLOT_COUNTER, slot + found);
                g_w32(ctx, SD_SET_ID_COUNTER, id2 + found);
                g_w16(ctx, entry + 6, (u16)found);
            }
        }
    }
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8012334C PSO3_SetData_LoadObjectSetsForScene (64 instructions). Reads the scene's map .dat (0x44-byte object sets), byte-swaps and numbers them, loads them, then returns 1 (0 when a scene object already exists). */
void port_SetData_LoadObjectSetsForScene(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    guest_call(ctx, PSO3_Global_SetViewportB4000, arg3);
    g_w32(ctx, G_SETDAT_OBJ_COUNTER, 0);
    g_w32(ctx, G_SETDAT_SET_COUNTER, 0);
    u32 r3 = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0, arg3);
    if (r3 != 0) {
        r3 = guest_call(ctx, PSO3_Scene_GetCurrentSceneObj, r3);
        if (r3 != 0) {
            ctx->gpr[3] = 0;
            goto done;
        }
    }
    {
        const u32 buf = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, 0x00008000u /* lis 1; addi -0x8000 */);
        u32 size = 0;
        ctx->gpr[29] = 0;
        ctx->gpr[30] = buf;
        const u32 path = guest_call(ctx, PSO3_Scenario_GetMapDatPath, buf);
        const u32 read = guest_call(ctx, PSO3_File_Read_8004D528, path, buf);
        if ((s32)read > 0) size = read;
        ctx->gpr[29] = size;
        u32 entry = buf;
        const u32 count = size / SETOBJ_SIZE;                    /* divwu */
        ctx->gpr[27] = entry;
        ctx->gpr[28] = count;
        for (u32 i = 0; (s32)i < (s32)count; i++) {
            ctx->gpr[26] = i;
            ctx->gpr[27] = entry;
            guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk7, entry);
            g_w16(ctx, entry + SETOBJ_FLAGS, 0);
            entry += SETOBJ_SIZE;
        }
        guest_call(ctx, PSO3_ObjectSet_AssignIds, buf, count, 0);
        guest_call(ctx, PSO3_SetData_LoadObjectSetsChunk, 0, buf, size);
        if (buf != 0) guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, buf);
        guest_call(ctx, PSO3_Global_OffsetViewportB, g_u32(ctx, G_SETDAT_OBJ_COUNTER) & 0xFFFFu);
        g_w32(ctx, G_BATTLE_DEBUG_NAME_INDEX_B, g_u32(ctx, G_SETDAT_SET_COUNTER));
        guest_call(ctx, PSO3_Table_Sum18, ctx->gpr[3]);
        ctx->gpr[3] = 1;
    }
done:
    ctx->gpr[26] = saved_r26;
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80126F30 PSO3_Party_CanStartQuest (60 instructions). Returns 2 for a lone online player, 0 if any player is in a blocking state, else 1 if every other player is within range of the local one. */
void port_Party_CanStartQuest(CPUState* ctx) {
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double of31 = ctx->fpr[31], op31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    port_save_fpr(ctx, sp + 0x20, 31);
    u32 result;
    if (guest_call(ctx, PSO3_Global_Get55c4) != 0 && (s32)guest_call(ctx, PSO3_ActiveList12_Count) == 1) { result = 2; goto done; }
    for (s32 slot = 0; slot < 4; slot++) {
        ctx->gpr[31] = (u32)slot;
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, (u32)slot);
        if (player != 0) {
            const s32 state = (s32)guest_call(ctx, PSO3_TObjPlayer_Get3DC, player);
            if (state != 0x12 && state != 0) { result = 0; goto done; }
        }
    }
    {
        const u32 localSlot = g_u32(ctx, G_HUD_SEAT_OTHER);
        ctx->gpr[30] = 1;
        const u32 local = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, localSlot);
        set_fpr(ctx, 31, g_f32(ctx, GUEST_R2 - 0x65E8));
        ctx->gpr[31] = local;
        u32 ok = 1;
        for (s32 slot = 0; slot < 4; slot++) {
            ctx->gpr[29] = (u32)slot;
            if (slot == (s32)g_u32(ctx, G_HUD_SEAT_OTHER)) continue;
            const u32 other = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, (u32)slot);
            if (other == 0) continue;
            guest_call(ctx, PSO3_Vec3_DistXZSq_b, local + PLAYER_POS_X, other + PLAYER_POS_X);
            if (ctx->fpr[1] > ctx->fpr[31]) ok = 0;
            ctx->gpr[30] = ok;
        }
        result = ok;
    }
done:
    ctx->gpr[3] = result;
    ctx->fpr[31] = of31; ctx->ps1[31] = (float)op31;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 80196F50 PSO3_Obj_UpdateSineMotionAlt2 (99 instructions). Adds a sine-warped offset to every byte of a 64x64 table, clamped to 0..254. */
void port_Obj_UpdateSineMotionAlt2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6], arg7 = ctx->gpr[7], arg8 = ctx->gpr[8];
    u32 oldr[11];
    for (int i = 0; i < 11; i++) oldr[i] = ctx->gpr[21 + i];
    const double oldf29 = ctx->fpr[29], oldf30 = ctx->fpr[30], oldf31 = ctx->fpr[31];
    const double oldp29 = ctx->ps1[29], oldp30 = ctx->ps1[30], oldp31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x90);
    const u32 r23 = arg8 & 0xFF, r26 = arg4 & 0xFF, r24 = arg5 & 0xFF;
    set_fpr(ctx, 29, g_f32(ctx, GUEST_R2 - CP_F32_ANGLE_PER_DEG));
    set_fpr(ctx, 30, read_f64(ctx, G_I2F_BIAS_SINE_MOTION_UNSIGNED /* lis -0x7fbf; lfd 0x1888 */));
    set_fpr(ctx, 31, read_f64(ctx, G_I2F_BIAS_SINE_MOTION_SIGNED /* lis -0x7fbf; lfd 0x1880 */));
    const double f29 = ctx->fpr[29], f30 = ctx->fpr[30], f31 = ctx->fpr[31];
    /* for each cell of the 64x64 byte table add a sine-warped offset (phases from the arguments) and clamp the result to 0..254 */
    for (u32 i = 0; (s32)i < 0x40; i++) {
        u32 lo = arg7 + i * r23;
        float a = (float)((double)lo);
        a = (float)(f29 * (double)a);
        u32 ang = a84_g2_cti(ctx, a);
        guest_call(ctx, PSO3_Nj_Sin_80384780, ang);
        float b = (float)((double)r24);
        b = (float)((double)b * ctx->fpr[1]);
        const u32 w = a84_g2_cti(ctx, b);
        const u32 r27 = (u32)(s32)(s16)w ^ 0x80000000u;
        for (u32 j = 0; (s32)j < 0x40; j++) {
            u32 lo2 = arg6 + j * r23;
            float c = (float)((double)lo2);
            c = (float)(f29 * (double)c);
            guest_call(ctx, PSO3_Nj_Sin_80384780, a84_g2_cti(ctx, c));
            const double f2 = (float)((double)r26);
            const double f0 = (float)((double)r27 - 2147483648.0);
            double fused;
            if (!ppc_fma(ctx, f2, ctx->fpr[1], f0, true, false, false, &fused)) fused = 0; /* CHECK: refused fma */
            const u32 add = a84_g2_cti(ctx, fused);
            const u32 idx = guest_call(ctx, PSO3_Table_GetU16, j & 0xFF, i & 0xFF, 0x40);
            s32 val = (s32)(s16)(g_u8(ctx, self + idx) + add);
            if (val >= 0xFF) val = 0xFE;
            if (val <= 0) val = 0;
            g_w8(ctx, self + idx, (u32)val);
        }
    }
    (void)f31;
    ctx->fpr[29] = oldf29; ctx->fpr[30] = oldf30; ctx->fpr[31] = oldf31;
    ctx->ps1[29] = oldp29; ctx->ps1[30] = oldp30; ctx->ps1[31] = oldp31;
    for (int i = 0; i < 11; i++) ctx->gpr[21 + i] = oldr[i];
    port_frame_leave(ctx, 0x90);
}

/** 8019BD0C PSO3_SysInit_BirdModel_Init (56 instructions). Allocates and loads the bird bin model and PVM for the current scene (battle-stage scene 4 uses a different model/PVM pair) and stores the three globals. */
void port_SysInit_BirdModel_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 nameAddr, pvmAddr, tableAddr;
    if (guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4) != 0 && guest_call(ctx, PSO3_Scene_GetCurrentId_802304C4) == 4) {
        nameAddr = G_PTR_STR_BM_FE_OBJ_TOBI_BML; /* lis -0x7fba; addi 0x69a0 */
        pvmAddr = G_STR_TEX_FE_OBJ_TOBI_GVM;  /* lis -0x7fbf; addi 0x1ed8 */
        tableAddr = G_BIRD_MODEL_TABLE_B; /* lis -0x7fbf; addi 0x1e18 */
    } else {
        nameAddr = G_PTR_STR_BM_OBJ_JUNGLE_KAMOME_BML; /* lis -0x7fba; addi 0x6974 */
        pvmAddr = G_STR_OBJ_JUNGLE_KAMOME_GVM;  /* lis -0x7fbf; addi 0x1eec */
        tableAddr = G_BIRD_MODEL_TABLE_A; /* lis -0x7fbf; addi 0x1ddc */
    }
    u32 model = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
    if (model != 0) model = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, model, 5, nameAddr, 0, 0, 0, 0);
    g_w32(ctx, SD_BIRD_MODEL, model);
    ctx->gpr[3] = guest_call(ctx, PSO3_LoadPvmFileTls, pvmAddr);
    g_w32(ctx, SD_BIRD_TEXLIST, ctx->gpr[3]);
    g_w32(ctx, SD_BIRD_TABLE, tableAddr);
    port_frame_leave(ctx, 0x10);
}

/** 801F5A70 PSO3_TCFigureBoma_OnActionFlags (93 instructions). Maps the action-flag bits of a Boma figure to its state halfword (+0xB8), the creature F_C0 reset, the +0x538 value and sound effects; returns 0. */
void port_TCFigureBoma_OnActionFlags(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = flags;
    ctx->gpr[30] = self;
    if (flags & 0x1) g_w16(ctx, self + FIG_STATE, 0);
    if (flags & 0x2) g_w16(ctx, self + FIG_STATE, 2);
    if (flags & 0x8) g_w16(ctx, self + FIG_STATE, 1);
    if (flags & 0x10) {
        g_w16(ctx, self + FIG_STATE, 3);
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x474C));
        guest_call(ctx, PSO3_TCFigureCreatureBase_SetF_C0, self);
        if ((s8)g_u8(ctx, SD_BOMA_STATIC_A_INIT) == 0) {
            g_w32(ctx, SD_BOMA_STATIC_A, 0x1C);
            g_w8(ctx, SD_BOMA_STATIC_A_INIT, 1);
        }
        g_w32(ctx, self + FIG_VALUE_538, g_u32(ctx, SD_BOMA_STATIC_A));
    }
    if (flags & 0x400) {
        g_w16(ctx, self + FIG_STATE, 3);
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x474C));
        guest_call(ctx, PSO3_TCFigureCreatureBase_SetF_C0, self);
        if ((s8)g_u8(ctx, SD_BOMA_STATIC_B_INIT) == 0) {
            g_w32(ctx, SD_BOMA_STATIC_B, 0x19);
            g_w8(ctx, SD_BOMA_STATIC_B_INIT, 1);
        }
        g_w32(ctx, self + FIG_VALUE_538, g_u32(ctx, SD_BOMA_STATIC_B));
    }
    if (flags & 0x4) g_w16(ctx, self + FIG_STATE, 2);
    if (flags & 0x20) {
        guest_call(ctx, PSO3_SE_Play_80130608, 0x00038F03u /* lis 4; addi -0x70fd */, self + FIG_SE_EMITTER, 0, 0);
        g_w16(ctx, self + FIG_STATE, 6);
    }
    if (flags & 0x40) {
        /* both branches of the +0x540 compare (>= 3 and everything else) make the identical call */
        guest_call(ctx, PSO3_SE_Play_80130608, 0x00038F21u /* lis 4; addi -0x70df */, self + FIG_SE_EMITTER, 0, 0);
        g_w16(ctx, self + FIG_STATE, 8);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}

/** 801F9C34 PSO3_TCFigureDarkGunner_OnActionFlags (76 instructions). Maps the action-flag bits of a Dark Gunner figure to its state halfword (+0xB8), counters at +0x554..+0x564 and sound effects; returns 0. */
void port_TCFigureDarkGunner_OnActionFlags(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = flags;
    ctx->gpr[30] = self;
    if (flags & 0x1) g_w16(ctx, self + FIG_STATE, 1);
    if (flags & 0x2) g_w16(ctx, self + FIG_STATE, 1);
    if (flags & 0x8) g_w16(ctx, self + FIG_STATE, 1);
    if (flags & 0x10) {
        g_w32(ctx, self + DGUN_FLAG_560, 1);
        g_w32(ctx, self + DGUN_FIELD_558, 0);
        g_w32(ctx, self + DGUN_COUNT_564, g_u32(ctx, self + DGUN_COUNT_564) + 1);
        const u32 low = a84_g1_trunc(ctx, g_f32(ctx, G_DARK_GUNNER_TIMER_START_F32), sp + 8);
        g_w32(ctx, self + DGUN_TIMER_554, low);
    }
    if (flags & 0x400) {
        g_w32(ctx, self + DGUN_FLAG_560, 1);
        g_w32(ctx, self + DGUN_FIELD_558, 0);
        g_w32(ctx, self + DGUN_COUNT_564, g_u32(ctx, self + DGUN_COUNT_564) + 1);
        const u32 low = a84_g1_trunc(ctx, g_f32(ctx, G_TCFIGURE_DARK_GUNNER_TIMER_F32), sp + 8);
        g_w32(ctx, self + DGUN_TIMER_554, low);
    }
    if (flags & 0x4) g_w16(ctx, self + FIG_STATE, 1);
    if (flags & 0x20) {
        guest_call(ctx, PSO3_SE_Play_80130608, 0x40038F0Au /* lis 0x4004; addi -0x70f6 */, self + FIG_SE_EMITTER, 0, 0);
        g_w16(ctx, self + FIG_STATE, 5);
    }
    if (flags & 0x40) {
        guest_call(ctx, PSO3_SE_Play_80130608, 0x40038F31u /* lis 0x4004; addi -0x70cf */, self + FIG_SE_EMITTER, 0, 0);
        g_w16(ctx, self + FIG_STATE, 7);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x20);
}

/** 801FA504 PSO3_TCFigureDarkGunner_LoadModels (80 instructions). Loads the Dark Gunner bin model once and caches its entries/aux pointers; returns 1 if the model is usable, else 0. */
void port_TCFigureDarkGunner_LoadModels(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    if (g_u32(ctx, SD_DARKGUNNER_FIGDATA) == 0) {
        const u32 src = 0x80436C00u; /* lis -0x7fbd; addi 0x6c00 */
        const u32 name0 = 0x80415C58u; /* lis -0x7fbf; addi 0x5c58 */
        const u32 w0 = g_u32(ctx, src), w1 = g_u32(ctx, src + 4), w2 = g_u32(ctx, src + 8), w3 = g_u32(ctx, src + 0xC);
        g_w32(ctx, sp + 8, w0);
        g_w32(ctx, sp + 0xC, w1);
        g_w32(ctx, sp + 0x10, w2);
        g_w32(ctx, sp + 0x14, w3);
        g_w32(ctx, sp + 8, name0);
        u32 model = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
        if (model != 0) model = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, model, 2, sp + 8, 0, 0, 0, 0);
        g_w32(ctx, SD_DARKGUNNER_FIGDATA, model);
    }
    ctx->gpr[3] = g_u32(ctx, SD_DARKGUNNER_FIGDATA);
    if (guest_call(ctx, PSO3_Word0_TestBit10_8001B67C, ctx->gpr[3]) == 0) {
        ctx->gpr[3] = 0;
    } else {
        if (g_u32(ctx, SD_DG_GUN_MODEL) == 0)
            g_w32(ctx, SD_DG_GUN_MODEL, guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, SD_DARKGUNNER_FIGDATA), 0));
        if (g_u32(ctx, SD_DG_TEXLIST_LIGHT) == 0)
            g_w32(ctx, SD_DG_TEXLIST_LIGHT, guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, SD_DARKGUNNER_FIGDATA), 0));
        if (g_u32(ctx, SD_DG_TEXLIST_DARK) == 0)
            g_w32(ctx, SD_DG_TEXLIST_DARK, guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, SD_DARKGUNNER_FIGDATA), 2));
        if (g_u32(ctx, DGUNNER_GROUP_B) == 0) {
            u32 entry = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, SD_DARKGUNNER_FIGDATA), 1);
            u32 p = g_u32(ctx, entry + 0x2C);
            p = g_u32(ctx, p + 4);
            g_w32(ctx, DGUNNER_GROUP_A, g_u32(ctx, p + 4));
            entry = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, SD_DARKGUNNER_FIGDATA), 0);
            p = g_u32(ctx, entry + 4);
            g_w32(ctx, DGUNNER_GROUP_B, g_u32(ctx, p + 4));
        }
        ctx->gpr[3] = 1;
    }
    port_frame_leave(ctx, 0x20);
}

/** 80209294 PSO3_TCFigureWolf_OnActionFlags (93 instructions). Maps the action flag bits in r4 to the wolf's animation state at +0xB8 (with sound effects and the shared +0x538 value); returns 0. */
void port_TCFigureWolf_OnActionFlags(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = flags;
    ctx->gpr[30] = self;
    if (flags & 0x100) g_w16(ctx, self + FIG_STATE, 0x11);
    if (flags & 0x001) g_w16(ctx, self + FIG_STATE, 0);
    if (flags & 0x002) g_w16(ctx, self + FIG_STATE, 1);
    if (flags & 0x008) g_w16(ctx, self + FIG_STATE, 1);
    if (flags & 0x010) {
        guest_call(ctx, PSO3_SE_Play_80130608, 0x00038F0Du /* lis 4; addi -0x70f3 */, self + FIG_SE_EMITTER, 0, 0);
        g_w16(ctx, self + FIG_STATE, 0xC);
        if (g_s8(ctx, SD_WOLF_STATIC_A_INIT) == 0) {
            g_w32(ctx, SD_WOLF_STATIC_A, 0x13);
            g_w8(ctx, SD_WOLF_STATIC_A_INIT, 1);
        }
        g_w32(ctx, self + FIG_VALUE_538, g_u32(ctx, SD_WOLF_STATIC_A));
    }
    if (flags & 0x004) g_w16(ctx, self + FIG_STATE, 1);
    if (flags & 0x400) {
        guest_call(ctx, PSO3_SE_Play_80130608, 0x00038F0Du /* lis 4; addi -0x70f3 */, self + FIG_SE_EMITTER, 0, 0);
        g_w16(ctx, self + FIG_STATE, 0xD);
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x442Cu));
        guest_call(ctx, PSO3_TCFigureCreatureBase_SetF_C0, self);
        if (g_s8(ctx, SD_WOLF_STATIC_B_INIT) == 0) {
            g_w32(ctx, SD_WOLF_STATIC_B, 0x1B);
            g_w8(ctx, SD_WOLF_STATIC_B_INIT, 1);
        }
        g_w32(ctx, self + FIG_VALUE_538, g_u32(ctx, SD_WOLF_STATIC_B));
    }
    if (flags & 0x020) {
        guest_call(ctx, PSO3_SE_Play_80130608, 0x00038F04u /* lis 4; addi -0x70fc */, self + FIG_SE_EMITTER, 0, 0);
        g_w16(ctx, self + FIG_STATE, 6);
    }
    if (flags & 0x040) {
        guest_call(ctx, PSO3_SE_Play_80130608, 0x00038F22u /* lis 4; addi -0x70de */, self + FIG_SE_EMITTER, 0, 0);
        g_w16(ctx, self + FIG_STATE, 0xE);
    }
    ctx->gpr[3] = 0;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80209760 PSO3_TCFigureWolf_LoadModels (70 instructions). Lazily loads the shared and per-type wolf models; returns 1 when both have bit 10 set. */
void port_TCFigureWolf_LoadModels(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 model = g_u32(ctx, SD_WOLF_FIGDATA);
    if (model == 0) {
        const u32 mem = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
        model = mem;
        if (mem) model = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, mem, 2, g_u32(ctx, G_WOLF_SHARED_MODEL_ARG_PTR), 0, 0, 0,
                                    0x80472FD4u /* lis -0x7fb9; addi 0x2fd4 */);
        g_w32(ctx, SD_WOLF_FIGDATA, model);
    }
    const u32 tbl = G_WOLF_MODEL_TABLE; /* lis -0x7fb3; addi 0x6bd8 */
    if (g_u32(ctx, tbl + g_u32(ctx, self + FIG_TYPE_540) * 4) == 0) {
        const u32 mem = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
        u32 r4 = mem;
        if (mem) {
            const u32 name = g_u32(ctx, G_PTR_PTR_S_BM_ENE_SAVAGEWOLF_MODEL_BML /* lis -0x7fb9; addi 0x2f94 */ + g_u32(ctx, self + FIG_TYPE_540) * 4);
            r4 = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, mem, 2, name, 0, 0, 0, 0);
        }
        g_w32(ctx, tbl + g_u32(ctx, self + FIG_TYPE_540) * 4, r4);
    }
    u32 result = 0;
    if (guest_call(ctx, PSO3_Word0_TestBit10_8001B67C, g_u32(ctx, SD_WOLF_FIGDATA)) != 0) {
        const u32 other = g_u32(ctx, tbl + g_u32(ctx, self + FIG_TYPE_540) * 4);
        if (guest_call(ctx, PSO3_Word0_TestBit10_8001B67C, other) != 0) result = 1;
    }
    ctx->gpr[3] = result;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TCFigureCreatureBase fields (named in readability round 3). */
enum {
    FIG_TRAIL_ANCHOR_X = 0x464,   /* f32 trail anchor x (caught up with the target) */
    FIG_TRAIL_TARGET_X = 0x46C,   /* f32 trail target x */
    FIG_TRAIL_TARGET_Y = 0x470,   /* f32 trail target y */
    FIG_TRAIL_ANCHOR_Y = 0x468,   /* f32 trail anchor y (caught up with the target) */
    FIG_TRAIL_MARK = 0x460,   /* f32 rotated-marker value of the trail */
    FIG_RISE = 0x4EC,   /* f32 how far the figure is raised (0 = resting) */
    FIG_REST_A = 0x4F0,   /* f32 rest-pose measure */
    FIG_REST_B = 0x4F4,   /* f32 rest-pose measure */
};

/** 80210FF4 PSO3_TCFigureCreatureBase_SharedBuffers_AcquireAndInitAnim (52 instructions). Counts a reference to the shared buffers (allocating them on the first), then resets the creature's animation vectors and fields. */
void port_TCFigureCreatureBase_SharedBuffers_AcquireAndInitAnim(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 refs = g_u32(ctx, SD_CREATURE_SHARED_REFS);
    g_w32(ctx, SD_CREATURE_SHARED_REFS, refs + 1);
    if (refs == 0) {
        g_w32(ctx, G_GAME_OVERLAY_VIEW_MTX, guest_call(ctx, PSO3_SysAlloc_8002C654, 0x30));
        g_w32(ctx, G_GAME_OVERLAY_TRAIL_MTX, guest_call(ctx, PSO3_SysAlloc_8002C654, 0x30));
        g_w32(ctx, SD_CREATURE_SHARED_BUF3, guest_call(ctx, PSO3_SysAlloc_8002C654, 0x30));
        g_w32(ctx, G_FIGURE_SKIN_OVERLAY_AT, guest_call(ctx, PSO3_OperatorNew_800A5494, 0x11200u /* lis 1; addi 0x1200 */));
        const u32 count = g_u32(ctx, G_FIGURE_CREATURE_BUFFER_COUNT);
        g_w32(ctx, SD_CREATURE_SHARED_NEW2, guest_call(ctx, PSO3_OperatorNew_800A5494, count * 0xC));
        g_w32(ctx, SMALL_DATA(-0x451C), 0);
        g_w16(ctx, G_GAME_OVERLAY_SLOT, 0xFFFF);
    }
    const double f2 = g_f32(ctx, GUEST_R2 - 0x43F4u), f1 = g_f32(ctx, GUEST_R2 - 0x43F0u), f0 = g_f32(ctx, GUEST_R2 - 0x441Cu);
    g_w32(ctx, self + OVFIG_CLEARED, 0);
    set_fpr(ctx, 2, f2);
    set_fpr(ctx, 1, f1);
    write_f32(ctx, self + FIG_TRAIL_ANCHOR_X, f2);
    set_fpr(ctx, 0, f0);
    write_f32(ctx, self + FIG_TRAIL_TARGET_X, f2);
    write_f32(ctx, self + FIG_TRAIL_TARGET_Y, f1);
    write_f32(ctx, self + FIG_TRAIL_ANCHOR_Y, f1);
    write_f32(ctx, self + 0x45C, f1);
    write_f32(ctx, self + FIG_TRAIL_MARK, f2);
    g_w32(ctx, self + OVL_ANCHOR_N, 0);
    write_f32(ctx, self + FIG_FADE, f0);
    write_f32(ctx, self + FIG_RISE, f0);
    write_f32(ctx, self + FIG_REST_A, f0);
    write_f32(ctx, self + FIG_REST_B, f0);
    if (refs != 0) ctx->gpr[3] = self; /* r3 is untouched on the already-allocated path; the first path leaves the last OperatorNew result */
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8021D634 PSO3_CardDraw_DrawCardFromAeFrame (103 instructions). Builds the packed modulate colour from the frame's four float channels, modulates it, and draws the card sprite (shrinking the offset by the glyph size when that is available). */
void port_CardDraw_DrawCardFromAeFrame_a84(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], frame = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x60);
    ctx->gpr[30] = frame;
    ctx->gpr[29] = obj;
    if (frame != 0) {
    /* sprite flags = the frame rect's two words added (+0x10 + +0x14) */
        u32 rect = guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, frame);
        u32 flags = g_u32(ctx, rect + 0x10);
        ctx->gpr[31] = flags;
        rect = guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, frame);
        flags = g_u32(ctx, rect + 0x14) + flags;
        ctx->gpr[31] = flags;
    /* sprite position from the frame, depth from the object */
        write_f32(ctx, sp + STK_SPRITE_X, g_f32(ctx, frame + AEFRAME_X));
        write_f32(ctx, sp + STK_SPRITE_Y, g_f32(ctx, frame + AEFRAME_Y));
        write_f32(ctx, sp + STK_SPRITE_Z, g_f32(ctx, obj + DRAWOBJ_Z));
        if (g_u16(ctx, obj + DRAWOBJ_FLAGS) & 4) flags |= 0x08000000u;
        ctx->gpr[31] = flags;
    /* each colour channel = float * 255, truncated to an integer */
        const double f4 = g_f32(ctx, GUEST_R2 - CP_DRAW_255);
        const double a = (float)(f4 * g_f32(ctx, obj + DRAWOBJ_CHAN0));
        const double b = (float)(f4 * g_f32(ctx, obj + DRAWOBJ_CHAN1));
        const double c = (float)(f4 * g_f32(ctx, obj + DRAWOBJ_CHAN2));
        const u32 tex = g_u32(ctx, frame + AEFRAME_COLOR);
        a84_g4_ctiwz(ctx, 1, a, sp + 0x40);
        a84_g4_ctiwz(ctx, 0, b, sp + 0x48);
        a84_g4_ctiwz(ctx, 2, c, sp + 0x38);
        const double d = (float)(f4 * g_f32(ctx, obj + DRAWOBJ_CHAN3));
        set_fpr(ctx, 3, d);
        a84_g4_ctiwz(ctx, 1, d, sp + 0x30);
    /* pack the four channels into one word (channel 0 in the top byte) and modulate it with the frame colour */
        u32 packed = (g_u32(ctx, sp + 0x44) << 24) | (g_u32(ctx, sp + 0x4C) << 16);
        packed |= g_u32(ctx, sp + 0x3C) << 8;
        packed |= g_u32(ctx, sp + 0x34);
        const u32 color = guest_call(ctx, PSO3_Color_Modulate_80228548, tex, packed);
        ctx->gpr[29] = color;
    /* skip the draw when the modulated colour has a zero top nibble (invisible) */
        if ((color & 0xF0000000u) != 0) {
    /* a default 1.0 x 1.0 glyph size; when the glyph size is known, shrink the sprite position by size * (scale - 1) * 0.5 */
            const double one = g_f32(ctx, GUEST_R2 - CP_DRAW_1_0);
            write_f32(ctx, sp + STK_GLYPH_W, one);
            write_f32(ctx, sp + STK_GLYPH_H, one);
            if (guest_call(ctx, PSO3_CardGlyph_GetSize_802246C4, 0xC, flags, sp + STK_GLYPH_H, sp + STK_GLYPH_W) != 0) {
                const double hold = g_f32(ctx, frame + AEFRAME_SCALE);
                const double f5 = g_f32(ctx, GUEST_R2 - CP_DRAW_1_0);
                double v3 = g_f32(ctx, sp + STK_GLYPH_H);
                const double diff = (float)(hold - f5);
                double v1 = g_f32(ctx, sp + STK_GLYPH_W);
                const double f6 = g_f32(ctx, GUEST_R2 - CP_DRAW_0_5);
                double v2 = g_f32(ctx, sp + STK_SPRITE_X);
                v3 = (float)(v3 * diff);
                double v0 = g_f32(ctx, sp + STK_SPRITE_Y);
                v1 = (float)(v1 * diff);
                write_f32(ctx, sp + STK_GLYPH_W, f5);
                double r;
                if (ppc_fma(ctx, f6, v3, v2, true, true, true, &r)) v2 = r;   /* fnmsubs f2, f6, f3, f2 */
                write_f32(ctx, sp + STK_GLYPH_H, f5);
                if (ppc_fma(ctx, f6, v1, v0, true, true, true, &r)) v0 = r;   /* fnmsubs f0, f6, f1, f0 */
                write_f32(ctx, sp + STK_SPRITE_X, v2);
                write_f32(ctx, sp + STK_SPRITE_Y, v0);
            }
            set_fpr(ctx, 1, g_f32(ctx, frame + AEFRAME_SCALE));
            set_fpr(ctx, 2, ctx->fpr[1]);
            g_w32(ctx, sp + 8, 0);
            g_w32(ctx, sp + 0xC, 1);
            g_w32(ctx, sp + 0x10, 0);
            guest_call(ctx, PSO3_TCardModTex_DrawCardSprite_80226418, sp + STK_SPRITE_X, color, 0xC, flags, 1, 1, 0, 0);
        } else {
            ctx->gpr[3] = color;
        }
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x60);
}

/** 802391FC PSO3_CardStruct_CopyWithNineRows (56 instructions). Copies a 0x6C-byte card record from r4 to r3: header fields, 12 bytes at +0x18, a word at +0x24 and nine 8-byte rows. */
void port_CardStruct_CopyWithNineRows(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    /* header: four bytes, two shorts, four words */
    g_w8(ctx, dst + 0, g_u8(ctx, src + 0));
    g_w8(ctx, dst + 1, g_u8(ctx, src + 1));
    g_w8(ctx, dst + 2, g_u8(ctx, src + 2));
    g_w8(ctx, dst + 3, g_u8(ctx, src + 3));
    g_w16(ctx, dst + 4, g_s16(ctx, src + 4));
    g_w16(ctx, dst + 6, g_s16(ctx, src + 6));
    u32 w0 = g_u32(ctx, src + 8), w1 = g_u32(ctx, src + 0xC);
    g_w32(ctx, dst + 8, w0);
    g_w32(ctx, dst + 0xC, w1);
    w0 = g_u32(ctx, src + 0x10); w1 = g_u32(ctx, src + 0x14);
    g_w32(ctx, dst + 0x10, w0);
    g_w32(ctx, dst + 0x14, w1);
    /* 12 raw bytes at +0x18, then the word at +0x24 */
    for (u32 i = 0x18; i < 0x24; i++) g_w8(ctx, dst + i, g_u8(ctx, src + i));
    g_w32(ctx, dst + 0x24, g_u32(ctx, src + 0x24));
    /* nine 8-byte rows, copied word by word starting at +0x24 */
    u32 from = src + 0x24, to = dst + 0x24;
    for (int row = 0; row < 9; row++) {
        const u32 lo = g_u32(ctx, from + 4);
        from += 8;
        const u32 hi = g_u32(ctx, from);
        g_w32(ctx, to + 4, lo);
        to += 8;
        g_w32(ctx, to, hi);
    }
}

/** 8023AB3C PSO3_Dice_ApplyModifiers (96 instructions). Rebuilds the assist list and, for each effect code (1 halves, 2 raises by one, 3 sets 5, 0x49 sets 6), adjusts the two positive dice bytes at +0x58, then caps both at 9. */
void port_Dice_ApplyModifiers(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    /* rebuild the assist list for this player; one pass per effect code */
    const u32 count = guest_call(ctx, PSO3_AssistList_Rebuild_802695A4, g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + BATTLE_ASSIST_LIST), (u32)(s32)g_s16(ctx, self + H118G2_PL_PLAYER_NO));
    ctx->gpr[31] = count;
    for (s32 i = 0; i < (s32)count; i++) {
        ctx->gpr[30] = (u32)i;
        const s32 code = (s32)guest_call(ctx, PSO3_AssistList_GetEffectCodeAt_8026925C, g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + BATTLE_ASSIST_LIST), (u32)i);
        if (code == 1) {
            for (u32 k = 0; k < 2; k++) {
                const u32 raw = g_u8(ctx, self + DICE_VALUES + k);
                if ((s8)raw > 0) g_w8(ctx, self + DICE_VALUES + k, (u8)(((s32)(s8)raw + 1) >> 1));
            }
        } else if (code == 2) {
            for (u32 k = 0; k < 2; k++) {
                const u32 raw = g_u8(ctx, self + DICE_VALUES + k);
                if ((s8)raw > 0) g_w8(ctx, self + DICE_VALUES + k, (u8)(raw + 1));
            }
        } else if (code == 3) {
            for (u32 k = 0; k < 2; k++)
                if ((s8)g_u8(ctx, self + DICE_VALUES + k) > 0) g_w8(ctx, self + DICE_VALUES + k, 5);
        } else if (code == 0x49) {
            for (u32 k = 0; k < 2; k++)
                if ((s8)g_u8(ctx, self + DICE_VALUES + k) > 0) g_w8(ctx, self + DICE_VALUES + k, 6);
        }
    }
    /* cap both dice at 9 */
    for (u32 k = 0; k < 2; k++) {
        const s32 v = (s8)g_u8(ctx, self + DICE_VALUES + k);
        ctx->gpr[3] = v >= DICE_MAX ? (u32)DICE_MAX : (u32)v;
        g_w8(ctx, self + DICE_VALUES + k, (u8)ctx->gpr[3]);
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8023FC50 PSO3_Ctx_GetCardByHandle (58 instructions). Finds the card with a given handle in the session of the handle's player; returns 0 when none. */
void port_Ctx_GetCardByHandle(CPUState* ctx) {
    const u32 self = ctx->gpr[3], handle = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 result = 0;
    ctx->gpr[28] = handle; ctx->gpr[29] = self;
    /* the handle selects the player (session) and the card by its instance id; the Story Character is tried first, then the 8 card slots */
    if ((s16)handle != -1) {
        const s32 player = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, handle);
        if (player != -1) {
            const u32 session = g_u32(ctx, self + ((u32)player << 2) + SRV_SESSIONS);
            ctx->gpr[30] = session;
            if (session) {
                const u32 story = guest_call(ctx, PSO3_Session_GetStoryCharacter_8023C03C, session);
                ctx->gpr[31] = story;
                if (story && (s16)handle == (s16)guest_call(ctx, PSO3_Card_GetInstanceId_80238AB4, story)) {
                    result = story;
                } else {
                    for (u32 i = 0; (s32)i < 8; i++) {
                        const u32 card = guest_call(ctx, PSO3_Session_GetCardAt_8023C014, session, i);
                        if (card && (s32)(s16)handle == (s32)(s16)guest_call(ctx, PSO3_Card_GetInstanceId_80238AB4, card)) { result = card; break; }
                    }
                }
            }
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* CardStatusSlot fields (named in readability round 3). */
enum {
    LIVECOND_TYPE = 0x70,   /* s8 status type id of a live-card condition slot */
};

/** 802435FC PSO3_Card_GetAttackStatMode (54 instructions). Scans the card's nine status slots and toggles a mode (1 for status 0x71, 2 for status 0x75) for each unsuppressed one. */
void port_Card_GetAttackStatMode(CPUState* ctx) {
    const u32 session = ctx->gpr[3], card = ctx->gpr[4];
    const u32 saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[26] = card; ctx->gpr[25] = session;
    if (card == 0) {
        ctx->gpr[3] = 0;
    } else {
    /* walk the nine 0x10-byte status slots; each unsuppressed 0x71 / 0x75 status toggles mode 1 / 2 (the same status twice cancels) */
        s32 mode = 0;
        ctx->gpr[28] = card + 0x5C;
        for (s32 i = 0; i < 9; i++) {
            const u32 slot = card + 0x5C + (u32)i * 0x10;
            ctx->gpr[30] = slot;
            if (g_s8(ctx, slot + LIVECOND_TYPE) == 0) continue;
            const u32 id = guest_call(ctx, PSO3_Card_GetInstanceId_80238AB4, card);
            if (guest_call(ctx, PSO3_StatusSlot_IsSourceSuppressed_802493FC, session, slot + LIVECOND_TYPE, id) != 0) continue;
            const s32 kind = g_s8(ctx, slot + LIVECOND_TYPE);
            if (kind == 0x75) mode = (mode == 2) ? 0 : 2;
            else if (kind < 0x75 && kind == 0x71) mode = (mode == 1) ? 0 : 1;
        }
        ctx->gpr[3] = (u32)mode;
    }
    ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 80255A44 PSO3_StageComp_FlashLight_Render (83 instructions). Sets up the flashlight spot light (index = +4 field + 1): direction from a constant vector, position from +0x1C, spot/attenuation, and loads the light. */
void port_StageComp_FlashLight_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[29] = self;
    /* light index = the object's base + 1 */
    const u32 light = g_u32(ctx, self + FLASH_LIGHT_BASE) + 1;
    ctx->gpr[30] = light;
    /* direction: the constant vector transformed by the camera and normalized */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_LIGHT_DIR, G_STAGECOMP_FLASHLIGHT_DIR_VEC3 /* lis -0x7fb8; addi -0x2a6c */);
    guest_call(ctx, PSO3_Nj_CalcVector_80387438, 0, sp + STK_LIGHT_DIR, sp + STK_LIGHT_DIR);
    guest_call(ctx, PSO3_Nj_Vec3_Normalize, sp + STK_LIGHT_DIR);
    /* position: the object's position transformed by the camera */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_LIGHT_POS, self + FLASH_POS);
    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_LIGHT_POS, sp + STK_LIGHT_POS);
    guest_call(ctx, 0x8038DAC0u, light, 1);
    /* GX light object (0x40 bytes each): spot cut-off and distance attenuation */
    const u32 gxlight = G_NJ_LIGHTS /* lis -0x7fac; addi -0x2c28 */ + (light << 6);
    ctx->gpr[31] = gxlight;
    set_fpr(ctx, 1, g_f32(ctx, self + FLASH_SPOT_CUTOFF));
    guest_call(ctx, SDK_GXInitLightSpot, gxlight, 2);
    set_fpr(ctx, 1, g_f32(ctx, G_FLASHLIGHT_ATTN_REF_DIST));
    set_fpr(ctx, 2, g_f32(ctx, self + FLASH_REF_BRIGHT));
    guest_call(ctx, SDK_GXInitLightDistAttn, gxlight, 2);
    /* light colour (lazily set function-static floats: 1.0, 1.0, 0.8) */
    if ((s8)g_u8(ctx, SD_FLASH_COLOR_R_INIT) == 0) {
        g_w8(ctx, SD_FLASH_COLOR_R_INIT, 1);
        write_f32(ctx, SD_FLASH_COLOR_R, g_f32(ctx, GUEST_R2 - 0x3F30));
    }
    if ((s8)g_u8(ctx, SD_FLASH_COLOR_G_INIT) == 0) {
        g_w8(ctx, SD_FLASH_COLOR_G_INIT, 1);
        write_f32(ctx, SD_FLASH_COLOR_G, g_f32(ctx, GUEST_R2 - 0x3F30));
    }
    if ((s8)g_u8(ctx, SD_FLASH_COLOR_B_INIT) == 0) {
        g_w8(ctx, SD_FLASH_COLOR_B_INIT, 1);
        write_f32(ctx, SD_FLASH_COLOR_B, g_f32(ctx, GUEST_R2 - 0x3F2C));
    }
    set_fpr(ctx, 1, g_f32(ctx, sp + STK_LIGHT_DIR));
    set_fpr(ctx, 2, g_f32(ctx, sp + STK_LIGHT_DIR_Y));
    set_fpr(ctx, 3, g_f32(ctx, sp + STK_LIGHT_DIR_Z));
    guest_call(ctx, PSO3_Nj_SetLightVector_8038DC78, light);
    set_fpr(ctx, 1, g_f32(ctx, SD_FLASH_COLOR_R));
    set_fpr(ctx, 2, g_f32(ctx, SD_FLASH_COLOR_G));
    set_fpr(ctx, 3, g_f32(ctx, SD_FLASH_COLOR_B));
    guest_call(ctx, PSO3_Nj_SetLightColor_8038DBA8, light);
    set_fpr(ctx, 1, g_f32(ctx, sp + STK_LIGHT_POS));
    set_fpr(ctx, 2, g_f32(ctx, sp + 0xC));
    set_fpr(ctx, 3, g_f32(ctx, sp + 0x10));
    guest_call(ctx, 0x8038DB38u, light);
    guest_call(ctx, PSO3_Nj_LoadLight_8038DD3C, light);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* TPlayerEffModel fields (named in readability round 3). */
enum {
    PEM_FADE_THRESHOLD = 0x1C,   /* s32 creature value at which the fade-out starts (ctor arg) */
    PEM_Y_OFFSET = 0x20,   /* f32 height added to the creature position when drawing */
    PEM_ALPHA = 0x24,   /* f32 fade alpha 0..1 passed to Nj_SetConstantMaterial */
    PEM_FADE_STATE = 0x28,   /* s32 fade state 0 in, 1 out, 2 hold, 3 hidden */
    PEM_FRAME = 0x38,   /* f32 motion frame (random start), wraps at motion length */
};

/** 80268B68 PSO3_TPlayerEffModel_Ctor (76 instructions). Builds the effect model object: vtable, owner, scale/offset floats, bin-model entry and motion, and a random-scaled float from the motion's first word. */
void port_TPlayerEffModel_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double of29 = ctx->fpr[29], of30 = ctx->fpr[30], of31 = ctx->fpr[31];
    const double ops29 = ctx->ps1[29], ops30 = ctx->ps1[30], ops31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x60);
    /* spill the callee-saved FPRs (stfd + psq_st) to the frame */
    { union {double d; u64 u;} b = {of31}; g_w32(ctx, sp + 0x50, (u32)(b.u >> 32)); g_w32(ctx, sp + 0x54, (u32)b.u); }
    write_f32(ctx, sp + 0x58, of31); write_f32(ctx, sp + 0x5C, ops31); /* CHECK: psq_st qr0 assumed plain float pair */
    { union {double d; u64 u;} b = {of30}; g_w32(ctx, sp + 0x40, (u32)(b.u >> 32)); g_w32(ctx, sp + 0x44, (u32)b.u); }
    write_f32(ctx, sp + 0x48, of30); write_f32(ctx, sp + 0x4C, ops30);
    { union {double d; u64 u;} b = {of29}; g_w32(ctx, sp + 0x30, (u32)(b.u >> 32)); g_w32(ctx, sp + 0x34, (u32)b.u); }
    write_f32(ctx, sp + 0x38, of29); write_f32(ctx, sp + 0x3C, ops29);
    ctx->gpr[28] = self; ctx->gpr[29] = arg4; ctx->gpr[30] = arg5;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4, arg5);
    ctx->gpr[31] = 0x43300000u;
    g_w32(ctx, self + OBJ_VTABLE, G_FADE_BASE_VTABLE /* lis -0x7fb8; addi -0x22e0 */);
    set_fpr(ctx, 3, g_f32(ctx, GUEST_R2 - 0x3D94));
    ctx->fpr[29] = read_f64(ctx, G_GAME_MAGIC_S32_D /* lis -0x7fbe; addi -0x4ac0 */);
    g_w32(ctx, self + PEM_FADE_THRESHOLD, arg5);
    const u32 vtbl = g_u32(ctx, G_CLASSNAME_TCPLAYEREFF_RINGFORITEM);
    g_w32(ctx, sp + 0xC, arg5 ^ 0x80000000u);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x3D98));
    g_w32(ctx, sp + 8, 0x43300000u);
    set_fpr(ctx, 30, g_f32(ctx, GUEST_R2 - 0x3D8C));
    ctx->fpr[0] = read_f64(ctx, sp + 8);
    g_w32(ctx, self, vtbl);
    set_fpr(ctx, 2, (float)(ctx->fpr[0] - ctx->fpr[29]));
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x3D90));
    g_w32(ctx, self + PEM_OWNER, arg4);
    ctx->fpr[31] = read_f64(ctx, G_GAME_MAGIC_U32_C /* lis -0x7fbe; -0x4ab8 */);
    fmadds_to_fpr(ctx, 1, 3, 2, 1);
    write_f32(ctx, self + PEM_Y_OFFSET, ctx->fpr[1]);
    write_f32(ctx, self + PEM_ALPHA, ctx->fpr[0]);
    g_w32(ctx, self + PEM_FADE_STATE, 3);
    /* bin-model entry and motion of the shared effect model */
    ctx->gpr[3] = g_u32(ctx, SD_SHARED_EFFECT_MODEL);
    ctx->gpr[3] = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, ctx->gpr[3], 0);
    g_w32(ctx, self + PEM_ENTRY, ctx->gpr[3]);
    ctx->gpr[3] = g_u32(ctx, SD_SHARED_EFFECT_MODEL);
    ctx->gpr[3] = guest_call(ctx, PSO3_BinModel_GetMotion, ctx->gpr[3], 0);
    g_w32(ctx, self + PEM_MOTION, ctx->gpr[3]);
    /* a random float scaled by the motion's first word */
    ctx->gpr[3] = guest_call(ctx, SDK_rand);
    const u32 motion = g_u32(ctx, self + PEM_MOTION);
    g_w32(ctx, sp + 0xC, ctx->gpr[3] ^ 0x80000000u);
    const u32 word = g_u32(ctx, motion + 4);
    g_w32(ctx, sp + 8, 0x43300000u);
    ctx->fpr[0] = read_f64(ctx, sp + 8);
    g_w32(ctx, sp + 0x14, word);
    set_fpr(ctx, 1, (float)(ctx->fpr[0] - ctx->fpr[29]));
    g_w32(ctx, sp + 0x10, 0x43300000u);
    ctx->fpr[0] = read_f64(ctx, sp + 0x10);
    set_fpr(ctx, 1, (float)(ctx->fpr[30] * ctx->fpr[1]));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[31]));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[1]));
    write_f32(ctx, self + PEM_FRAME, ctx->fpr[0]);
    ctx->gpr[3] = self;
    ctx->fpr[29] = of29; ctx->fpr[30] = of30; ctx->fpr[31] = of31;
    ctx->ps1[29] = (double)(float)ops29; ctx->ps1[30] = (double)(float)ops30; ctx->ps1[31] = (double)(float)ops31;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x60);
}

/* TFieldOccupancy fields (named in readability round 3). */
enum {
    OCC_PREV_ZONE = 0xD8,   /* s32 previous camera zone (copy of FIELDOCC_COL taken by CameraZone_Select) */
    OCCZONE_FOCUS_X = 0xC,   /* f32 x of the zone focus point (copied to OCC_FOCUS) */
    OCCZONE_FOCUS_Y = 0x10,   /* f32 y of the zone focus point */
    OCCZONE_FOCUS_Z = 0x14,   /* f32 z of the zone focus point */
    OCC_ZONE_PARAM = 0x28,   /* f32 copied from zone record +0x20 */
    OCCZONE_PARAM = 0x20,   /* f32 zone record value copied to OCC_ZONE_PARAM */
};

/** 8026BDA8 PSO3_TFieldOccupancy_Update (151 instructions). Rebuilds the occupancy grid and camera zone, refreshes/clears the pending request state, and when a zone is selected derives the camera yaw (+0x38), distance (+0x24) and the position vectors (+0x2C/+0x48) from the zone record; bumps the frame counter +0xD0. */
void port_TFieldOccupancy_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const double s28_0 = ctx->fpr[28], s28_1 = ctx->ps1[28];
    const double s29_0 = ctx->fpr[29], s29_1 = ctx->ps1[29];
    const double s30_0 = ctx->fpr[30], s30_1 = ctx->ps1[30];
    const double s31_0 = ctx->fpr[31], s31_1 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    port_save_fpr(ctx, sp + 0x60, 31);
    port_save_fpr(ctx, sp + 0x50, 30);
    port_save_fpr(ctx, sp + 0x40, 29);
    port_save_fpr(ctx, sp + 0x30, 28);
    ctx->gpr[31] = self;
    if (g_s32(ctx, self + FIELDOCC_ROW) == -1) g_w32(ctx, self + FIELDOCC_ROW, 0);
    /* rebuild the occupancy grid and pick the camera zone */
    guest_call(ctx, PSO3_TFieldOccupancy_BuildOccupancyGrid, self);
    guest_call(ctx, PSO3_CameraZone_Select, self);
    /* the update runs unless there is no request and no new zone */
    const u32 flag = g_u32(ctx, self + OCC_REQUEST);
    bool run = true;
    if (flag == 0) {
        const s32 a = g_s32(ctx, self + FIELDOCC_COL), b = g_s32(ctx, self + OCC_PREV_ZONE);
        if (a == b || a < 0) run = false;
    }
    if (run) {
        if (flag != 0) {
            if (g_s32(ctx, self + OCC_FRAMES) > g_s32(ctx, G_FIELD_OCCUPANCY_FRAME_LIMIT)) {
                guest_call(ctx, PSO3_TFieldOccupancy_RequestRefresh, self);
                g_w32(ctx, self + OCC_FRAMES, 0);
                g_w32(ctx, self + OCC_REQUEST, 0);
            }
        }
        if (g_u32(ctx, self + OCC_REQUEST) != 0) {
            if (g_s32(ctx, self + OCC_FRAMES) > g_s32(ctx, G_FIELD_OCCUPANCY_FRAME_LIMIT)) {
                guest_call(ctx, PSO3_TFieldOccupancy_RequestRefresh, self);
                g_w32(ctx, self + OCC_FRAMES, 0);
                g_w32(ctx, self + OCC_REQUEST, 0);
            }
        }
        if (guest_call(ctx, PSO3_TFieldOccupancy_Get_94, self) != 0) g_w32(ctx, self + OCC_REQUEST, 0);
    /* the zone record (0x48 bytes) of the selected zone; its vectors give the focus point and the direction */
        const u32 rec = FIELDOCC_RANGE_TABLE + (u32)g_s32(ctx, self + FIELDOCC_ROW) * FIELDOCC_ROW_STRIDE + (u32)g_s32(ctx, self + FIELDOCC_COL) * FIELDOCC_COL_STRIDE;
        const double v0 = g_f32(ctx, rec), v4 = g_f32(ctx, rec + 4), v8 = g_f32(ctx, rec + 8);
        const double vc = g_f32(ctx, rec + OCCZONE_FOCUS_X), v10 = g_f32(ctx, rec + OCCZONE_FOCUS_Y), v14 = g_f32(ctx, rec + OCCZONE_FOCUS_Z);
        set_fpr(ctx, 30, (float)(v0 - vc));
        set_fpr(ctx, 28, (float)(v8 - v14));
        write_f32(ctx, sp + 8, vc);
        write_f32(ctx, sp + 0xC, v10);
        write_f32(ctx, sp + 0x10, v14);
        set_fpr(ctx, 29, (float)(v4 - v10));
        set_fpr(ctx, 0, (float)(ctx->fpr[28] * ctx->fpr[28]));
        fmadds_to_fpr(ctx, 1, 30, 30, 0);
        ctx->gpr[3] = rec;
        guest_call(ctx, PSO3_sqrtf_80015100, rec);
        ctx->fpr[31] = ctx->fpr[1];
        if (guest_call(ctx, PSO3_Float_InOpenRange, ctx->gpr[3]) != 0) {
            write_f32(ctx, self + OCC_YAW, g_f32(ctx, GUEST_R2 - CP_OCC_ZERO));
        } else {
            ctx->fpr[1] = ctx->fpr[30];
            ctx->fpr[2] = ctx->fpr[28];
            guest_call(ctx, PSO3_atan2f_8001594C, ctx->gpr[3]);
            g_w32(ctx, sp + 0x20, 0x43300000u);
            const double k0 = read_f64(ctx, ANGLE_UNITS_PER_RAD);
            const double k2 = read_f64(ctx, G_F64_INT2F_SIGNED_BIAS_C660 /* f64 2^52 + 2^31: int-to-double bias */);
            const double prod = k0 * ctx->fpr[1];
            const double k1 = read_f64(ctx, ANGLE_UNIT_TO_DEG);
            u32 low = a84_g1_trunc(ctx, prod, sp + 0x18);
            low ^= 0x80000000u;                            /* xoris r0, r0, 0x8000 */
            g_w32(ctx, sp + 0x24, low);
            ctx->fpr[1] = read_f64(ctx, sp + 0x20) - k2;
            write_f32(ctx, self + OCC_YAW, k1 * ctx->fpr[1]);     /* fmul then frsp */
        }
    /* copy the focus vectors from the zone record */
        const u32 rec2 = FIELDOCC_RANGE_TABLE + (u32)g_s32(ctx, self + FIELDOCC_ROW) * FIELDOCC_ROW_STRIDE + (u32)g_s32(ctx, self + FIELDOCC_COL) * FIELDOCC_COL_STRIDE;
        write_f32(ctx, self + OCC_ZONE_PARAM, g_f32(ctx, rec2 + OCCZONE_PARAM));
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + OCC_FOCUS, sp + 8);
        const double zero = g_f32(ctx, GUEST_R2 - CP_OCC_ZERO);
        write_f32(ctx, self + 0x40, zero);
        write_f32(ctx, self + FIELDOCC_HEIGHT, zero);
        write_f32(ctx, self + OCC_DISTANCE, ctx->fpr[31]);
        write_f32(ctx, self + FIELDOCC_HORIZ, ctx->fpr[29]);
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + OCC_FOCUS2, sp + 8);
    }
    /* count the frame */
    const u32 count = g_u32(ctx, self + OCC_FRAMES);
    ctx->gpr[3] = count;
    g_w32(ctx, self + OCC_FRAMES, count + 1);
    a84_g1_fpr_restore(ctx, 31, s31_0, s31_1);
    a84_g1_fpr_restore(ctx, 30, s30_0, s30_1);
    a84_g1_fpr_restore(ctx, 29, s29_0, s29_1);
    a84_g1_fpr_restore(ctx, 28, s28_0, s28_1);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x70);
}

/* TObjKazariCard fields (named in readability round 3). */
enum {
    KZ_COLOR_A = 0xD0,   /* f32 fourth colour channel (alpha) of the constant-material pass */
    KZ_COLOR_B = 0xCC,   /* f32 third colour channel of the constant-material pass */
    KZ_COLOR_G = 0xC8,   /* f32 second colour channel of the constant-material pass */
    KZ_COLOR = 0xC4,   /* f32 first colour channel (rgba) of the constant-material pass */
    KZ_FLAGS = 0xD4,   /* u32 flags (bit 0 = extra draw pass), cleared by the ctor */
    KAZREC_POS = 0xC,   /* spawn record: position vec3 */
    KZ_ROT = 0x5C,   /* rotation (x, y, z) fed to Nj_RotateXYZ */
    KAZREC_ROT = 0x18,   /* spawn record: rotation 12 bytes */
};

/* BinModel fields (named in readability round 3). */
enum {
    BINMODEL_MOTIONS = 0x434,   /* u32 motion table word; nonzero = model has motions */
};

/** 8026CE38 PSO3_TObjKazariCard_Ctor (101 instructions). Builds the decoration-card object from its spawn record: vtable, copied vectors, bin-model entry/aux/motion from the model table and an optional drawn float. */
void port_TObjKazariCard_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], rec = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self; ctx->gpr[31] = rec;
    /* base field object, then this class's vtable and the float fields */
    guest_call(ctx, PSO3_TObjFieldBase_Ctor, self, arg4, rec);
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x3D1C));
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjKazariCard);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TOBJKAZARICARD));
    write_f32(ctx, self + KZ_COLOR_A, ctx->fpr[0]);
    write_f32(ctx, self + KZ_COLOR_B, ctx->fpr[0]);
    write_f32(ctx, self + KZ_COLOR_G, ctx->fpr[0]);
    write_f32(ctx, self + KZ_COLOR, ctx->fpr[0]);
    g_w32(ctx, self + KZ_FLAGS, 0);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + OBJ_POS, rec + KAZREC_POS);
    guest_call(ctx, PSO3_Copy12Bytes, self + KZ_ROT, rec + KAZREC_ROT);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + 0x68, rec + 0x24);
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x3D20));
    write_f32(ctx, self + KAZ_FLOAT_BC, ctx->fpr[0]);
    g_w8(ctx, self + KAZ_BYTE_C3, 0);
    g_w8(ctx, self + KAZ_BYTE_C2, 0);
    /* model index from the record: look up bin model, entry, aux and motion in the shared tables (or clear them when out of range) */
    const u32 idx = g_u32(ctx, rec + KAZREC_MODEL);
    if ((s32)idx < (s32)g_u32(ctx, GLOBAL_TWOBUF_COUNT) && (s32)idx >= 0) {
        const u32 tableA = INDEXED_MODEL_ARRAY;
        const u32 tableB = INDEXED_MESH_ARRAY;
        ctx->gpr[3] = guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, tableA + idx * 4), 0);
        g_w32(ctx, self + KAZ_AUX, ctx->gpr[3]);
        ctx->gpr[3] = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, tableA + g_u32(ctx, rec + KAZREC_MODEL) * 4), 0);
        g_w32(ctx, self + KAZ_ENTRY, ctx->gpr[3]);
        g_w32(ctx, self + KAZ_MESH, g_u32(ctx, tableB + g_u32(ctx, rec + KAZREC_MODEL) * 4));
        ctx->gpr[3] = g_u32(ctx, tableA + g_u32(ctx, rec + KAZREC_MODEL) * 4);
        if (g_u32(ctx, ctx->gpr[3] + BINMODEL_MOTIONS) != 0) {
            ctx->gpr[3] = guest_call(ctx, PSO3_BinModel_GetMotion, ctx->gpr[3], 0);
            g_w32(ctx, self + KAZ_MOTION, ctx->gpr[3]);
        } else {
            g_w32(ctx, self + KAZ_MOTION, 0);
        }
        if (g_u32(ctx, self + KAZ_MESH) != 0) {
            g_w8(ctx, self + KAZ_BYTE_C2, (u8)(g_u32(ctx, rec + KAZREC_VALUE) >> 8));
            g_w8(ctx, self + KAZ_BYTE_C3, (u8)g_u32(ctx, rec + KAZREC_VALUE));
        }
        if ((g_u32(ctx, rec + KAZREC_FLAGS) & 1) != 0) {
            ctx->gpr[3] = guest_call(ctx, PSO3_Nj_DrawObjectAtTransformB, g_u32(ctx, self + KAZ_ENTRY), 1);
            write_f32(ctx, self + KAZ_FLOAT_BC, ctx->fpr[1]);
        }
    } else {
        g_w32(ctx, self + KAZ_AUX, 0);
        g_w32(ctx, self + KAZ_ENTRY, 0);
        g_w32(ctx, self + KAZ_MOTION, 0);
        g_w32(ctx, self + KAZ_MESH, 0);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Model fields (named in readability round 3). */
enum {
    NJ_OBJ_CHILD = 0x2C,   /* NJS_OBJECT-style node: first child */
};

/** 8026D164 PSO3_Model_LoadIndexedAlt (66 instructions). For each 8-byte table entry (name, flags, index) loads its bin model and builds an indexed mesh (or 0) into the two global arrays. */
void port_Model_LoadIndexedAlt(CPUState* ctx) {
    u32 entry = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 modelArray = INDEXED_MODEL_ARRAY;
    const u32 meshArray = INDEXED_MESH_ARRAY;
    u32 r3 = 0x804F0000u; /* lis -0x7fb1 */
    ctx->gpr[30] = entry; ctx->gpr[31] = modelArray;
    g_w32(ctx, GLOBAL_TWOBUF_42D0, entry);
    /* each 8-byte entry: name, flags (bit 0 = build a mesh, bit 1 = use the sub-entry's +0x2C), mesh arg */
    while (g_u32(ctx, entry) != 0) {
        ctx->gpr[30] = entry;
        u32 model = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
        if (model != 0) model = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, model, 1, g_u32(ctx, entry), 0, 0, 0, 0);
        const u32 slotOff = g_u32(ctx, GLOBAL_TWOBUF_COUNT) << 2;
        g_w32(ctx, modelArray + slotOff, model);
        if (g_u8(ctx, entry + 4) & 1) {
            u32 sub = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, modelArray + slotOff), 0);
            if (g_u8(ctx, entry + 4) & 2) sub = g_u32(ctx, sub + NJ_OBJ_CHILD);
            ctx->gpr[29] = sub;
            u32 mesh = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x14);
            if (mesh != 0) mesh = guest_call(ctx, PSO3_IndexedMesh_Ctor, mesh, sub, (u32)g_s8(ctx, entry + 5));
            g_w32(ctx, meshArray + (g_u32(ctx, GLOBAL_TWOBUF_COUNT) << 2), mesh);
        } else {
            g_w32(ctx, meshArray + slotOff, 0);
        }
        r3 = g_u32(ctx, GLOBAL_TWOBUF_COUNT);
        entry += 8;
        g_w32(ctx, GLOBAL_TWOBUF_COUNT, r3 + 1);
    }
    ctx->gpr[3] = r3;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* Battle fields (named in readability round 3). */
enum {
    SUMSTAT_SRC_VALUES = 0xF00,   /* s16[0x24] values of a player entry, -1 ends */
    SUMSTAT_SRC_HANDLE = 0xEFC,   /* s16 card handle of a player entry (0x64-byte records) */
};

/** 8026DDDC PSO3_Battle_SumPlayerCardStats (145 instructions). Builds a 25-entry (16-byte) card stat record list from the player slots and the state block; returns 1 if any entry exists. */
void port_Battle_SumPlayerCardStats(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 oldr[14];
    for (int i = 0; i < 14; i++) oldr[i] = ctx->gpr[18 + i];
    const u32 sp = port_frame_enter(ctx, 0x40);
    u32 result = 0;
    /* start with an empty list of up to 25 records */
    g_w32(ctx, self + SUMSTAT_COUNT, 0);
    for (u32 i = 0; (s32)i < SUMSTAT_ENTRY_MAX; i++) guest_call(ctx, PSO3_Record_InitSentinels3, self + i * 0x10 + SUMSTAT_LIST);
    const u32 state = guest_call(ctx, PSO3_Battle_GetStateBlockIfPhase4);
    if (state == 0) goto done;
    {
    /* entries for each valid player slot's cards that rank at or above the owner */
        const u32 owner = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_b_Thunk, (u32)g_s16(ctx, state + 4));
        if (owner == 0) goto done;
        const s32 base = (s32)(s8)g_u8(ctx, owner + 0x1E) + 1;
        const u32 slots = G_PLAYER_TABLE; /* lis -0x7fb3; addi 0x6c30 */
        for (u32 p = 0; (s32)p < 4; p++) {
            const u32 obj = g_u32(ctx, slots + p * 4);
            if (obj == 0) continue;
            if (guest_call(ctx, PSO3_Battle_IsPlayerEntryValid, (u32)(s32)(s16)p) == 0) continue;
            const s32 count = (s32)guest_call(ctx, PSO3_Object_Get34E, obj);
            u32 off = 0;
            for (s32 k = 0; k < count; k++, off += 0x64) {
                const u32 ent = obj + off;
                u32 boff = 0;
                for (s32 m = 0; m < 0x24; m++, boff += 2) {
                    if ((s32)g_u32(ctx, self + SUMSTAT_COUNT) >= SUMSTAT_ENTRY_MAX) break;
                    const s32 val = g_s16(ctx, ent + boff + SUMSTAT_SRC_VALUES);
                    if (val == -1) break;
                    const u32 pl = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_b_Thunk, (u32)g_s16(ctx, ent + SUMSTAT_SRC_HANDLE));
                    if (pl == 0) continue;
                    const s32 lvl = (s8)g_u8(ctx, pl + 0x1E);
                    if (lvl < base) continue;
                    const u32 n = g_u32(ctx, self + SUMSTAT_COUNT);
                    const s32 rel = lvl - base + 1;
                    const s32 extra = (s8)g_u8(ctx, pl + 3);
                    g_w16(ctx, self + (n << 4) + SUMSTAT_LIST, (u32)g_s16(ctx, ent + SUMSTAT_SRC_HANDLE));
                    g_w16(ctx, self + (g_u32(ctx, self + SUMSTAT_COUNT) << 4) + SUMSTAT_LIST_VAL, (u32)val);
                    g_w32(ctx, self + (g_u32(ctx, self + SUMSTAT_COUNT) << 4) + SUMSTAT_LIST_REL, (u32)rel);
                    g_w32(ctx, self + (g_u32(ctx, self + SUMSTAT_COUNT) << 4) + SUMSTAT_LIST_EXTRA, (u32)extra);
                    g_w32(ctx, self + SUMSTAT_COUNT, g_u32(ctx, self + SUMSTAT_COUNT) + 1);
                }
            }
        }
    /* then one entry per value of the state block, with the action card sums */
        const u32 list = g_u32(ctx, self + SUMSTAT_ACTIONS);
        u32 boff = 0;
        s32 n23 = 0;
        for (;;) {
            const u32 sum = guest_call(ctx, PSO3_Action_SumCardStat, list, state);
            const s32 v = g_s16(ctx, state + boff + 8);
            if (v == -1) break;
            if ((s32)g_u32(ctx, self + SUMSTAT_COUNT) >= SUMSTAT_ENTRY_MAX) break;
            g_w16(ctx, self + (g_u32(ctx, self + SUMSTAT_COUNT) << 4) + SUMSTAT_LIST, (u32)g_s16(ctx, state + 4));
            n23++; boff += 2;
            g_w16(ctx, self + (g_u32(ctx, self + SUMSTAT_COUNT) << 4) + SUMSTAT_LIST_VAL, (u32)v);
            g_w32(ctx, self + (g_u32(ctx, self + SUMSTAT_COUNT) << 4) + SUMSTAT_LIST_REL, 0);
            g_w32(ctx, self + (g_u32(ctx, self + SUMSTAT_COUNT) << 4) + SUMSTAT_LIST_EXTRA, sum);
            g_w32(ctx, self + SUMSTAT_COUNT, g_u32(ctx, self + SUMSTAT_COUNT) + 1);
            if (!(n23 < 0x24)) break;
        }
        result = g_u32(ctx, self + SUMSTAT_COUNT) != 0;
    }
done:
    ctx->gpr[3] = result;
    for (int i = 0; i < 14; i++) ctx->gpr[18 + i] = oldr[i];
    port_frame_leave(ctx, 0x40);
}

/** 8028082C PSO3_Model_LoadIndexed (85 instructions). Loads the indexed-mesh model and builds five IndexedMesh objects into a global array. */
void port_Model_LoadIndexed(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 mem = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
    u32 obj = mem;
    if (mem) obj = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, mem, 1, G_PTR_STR_TOWER_BG_BML /* lis -0x7fb8; addi -0x1390 */, 0, 0, 0, 0);
    g_w32(ctx, SD_INDEXED_MESH_MODEL, obj);
    static const u32 offs[5] = { 0x88, 0x98, 0xA8, 0x08, 0x18 };
    for (int i = 0; i < 5; i++) {
        mem = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x14);
        obj = mem;
        if (mem) {
            const u32 model = g_u32(ctx, SD_INDEXED_MESH_MODEL);
            const u32 arg = g_u32(ctx, g_u32(ctx, model + BINMODEL_TEXTURES) + offs[i]);
            obj = guest_call(ctx, PSO3_IndexedMesh_Ctor, mem, arg, 0);
        }
        g_w32(ctx, G_MODEL_INDEXED_TABLE /* lis -0x7fb8; addi -0x1380 */ + (u32)i * 4, obj);
    }
    ctx->gpr[3] = G_MODEL_INDEXED_TABLE; /* lis -0x7fb8; addi -0x1380 */
    port_frame_leave(ctx, 0x10);
}

/** 80285D8C PSO3_TCardMapData_LoadIntoCurrent (102 instructions). Loads map file index r4 (0..0x13) into the 0x5A18-byte map buffer r3 (or the default map when the read fails), fills empty camera/grid entries from the default map and keeps the default's byte +0xB. */
void port_TCardMapData_LoadIntoCurrent(CPUState* ctx) {
    const u32 data = ctx->gpr[3], index = ctx->gpr[4];
    const u32 saved_r18 = ctx->gpr[18], saved_r19 = ctx->gpr[19], saved_r20 = ctx->gpr[20], saved_r21 = ctx->gpr[21], saved_r22 = ctx->gpr[22];
    const u32 saved_r23 = ctx->gpr[23], saved_r24 = ctx->gpr[24], saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x60);
    ctx->gpr[18] = data;
    if ((s32)index >= 0 && (s32)index <= 0x13) {
    /* file name of map index + 0x1F5; read it, decompress into the buffer, validate, and keep a copy (the default map when the read fails) */
        guest_call(ctx, PSO3_MapData_BuildFilename, data, sp + 8, 0x20, index + MAP_FILE_ID_BASE);
        const u32 buf = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x1000);
        ctx->gpr[31] = buf;
        const u32 copy = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, MAP_DATA_SIZE);
        ctx->gpr[30] = copy;
        const u32 deflt = G_GAME_STATE; /* lis -0x7fb1; addi -0x4098 */
        if ((s32)guest_call(ctx, PSO3_File_Read_8004D528, sp + 8, buf) > 0) {
            guest_call(ctx, PSO3_PRS_Decompress, buf, data);
            guest_call(ctx, PSO3_MapData_ValidateStageId, data);
            guest_call(ctx, PSO3_Nj_MemCopy_8038CED4, copy, data, MAP_DATA_SIZE);
        } else {
            guest_call(ctx, PSO3_Nj_MemCopy_8038CED4, copy, deflt, MAP_DATA_SIZE);
        }
    /* fill empty camera / grid entries of both sides from the default map */
        for (u32 side = 0; side < 2; side++) {
            const u32 camBase = side * 0x2D0, gridBase = side * 0xA00, extra = side * 0x48;
            for (u32 j = 0; j < 10; j++) {
                const u32 camOff = j * 0x48 + MAP_CAMERAS;
                guest_call(ctx, PSO3_MapData_FillCameraIfEmpty, deflt + camBase + camOff, copy + camBase + camOff);
                const u32 gridOff = j * 0x100 + MAP_GRIDS;
                guest_call(ctx, PSO3_MapData_FillGridIfEmpty, deflt + gridBase + gridOff, copy + gridBase + gridOff);
            }
            guest_call(ctx, PSO3_MapData_FillCameraIfEmpty, deflt + extra + MAP_EXTRA_CAM_A, copy + extra + MAP_EXTRA_CAM_A);
            guest_call(ctx, PSO3_MapData_FillCameraIfEmpty, deflt + extra + MAP_EXTRA_CAM_B, copy + extra + MAP_EXTRA_CAM_B);
            guest_call(ctx, PSO3_MapData_FillCameraIfEmpty, deflt + extra + MAP_EXTRA_CAM_C, copy + extra + MAP_EXTRA_CAM_C);
        }
    /* keep a positive byte +0xB of the default */
        if (g_s8(ctx, deflt + 0xB) <= 0) g_w8(ctx, deflt + 0xB, g_u8(ctx, copy + 0xB));
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, copy);
        guest_call(ctx, PSO3_OperatorDelete_800A546C, buf);
    }
    ctx->gpr[18] = saved_r18; ctx->gpr[19] = saved_r19; ctx->gpr[20] = saved_r20; ctx->gpr[21] = saved_r21; ctx->gpr[22] = saved_r22;
    ctx->gpr[23] = saved_r23; ctx->gpr[24] = saved_r24; ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26;
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x60);
}

/** 802BCA4C PSO3_TCAeLayDiceCharge_UpdateGauge (123 instructions). Computes the dice charge gauge value (when negative) and colour, updates the layout elements and fills two text slots from the players owning this side. */
void port_TCAeLayDiceCharge_UpdateGauge_a84(CPUState* ctx) {
    const u32 self = ctx->gpr[3], side = ctx->gpr[4];
    s32 value = (s32)ctx->gpr[5];
    s32 colour = (s32)ctx->gpr[6];
    const u32 saved_r24 = ctx->gpr[24], saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x60);
    const u32 magicAddr = G_GAME_MAGIC_S32_P; /* lis -0x7fbe; lfd 0xdc8 */
    const u32 tableA = G_LIVE_TCARD_DEMO_RECORD;    /* lis -0x7fb3; addi 0x7068 */
    const u32 tableB = G_GAME_TURN_SE_MODE;    /* lis -0x7fb3; addi 0x6f40 */
    const u32 players = G_PLAYER_TABLE;   /* lis -0x7fb3; addi 0x6c30 */
    ctx->gpr[29] = self; ctx->gpr[30] = side; ctx->gpr[24] = (u32)value;
    /* a negative value means "compute it": the gauge fills as (turn state / (span * 12)) * 40, truncated */
    if (value < 0) {
        const s32 lo = g_s8(ctx, tableA + 0x114);
        const s32 hi = g_s8(ctx, tableA + 0x110);
        g_w32(ctx, sp + 8, (u32)lo);
        g_w32(ctx, sp + 0xC, (u32)(hi - lo));
        const s32 num = g_s32(ctx, tableB + side * 4 + 8);
        const s32 den = g_s32(ctx, sp + 8 + side * 4) * 12;
        const double magic = read_f64(ctx, magicAddr);
        g_w32(ctx, sp + 0x20, 0x43300000u);
        const float scale = g_f32(ctx, GUEST_R2 - 0x3740);
        g_w32(ctx, sp + 0x28, 0x43300000u);
        const s32 quot = port_div(num, den);
        g_w32(ctx, sp + 0x2C, (u32)den ^ 0x80000000u);
        const double fden = (float)(read_f64(ctx, sp + 0x28) - magic);
        const s32 rem = num - (s32)((u32)quot * (u32)den);
        g_w32(ctx, sp + 0x24, (u32)rem ^ 0x80000000u);
        const double frem = (float)(read_f64(ctx, sp + 0x20) - magic);
        const double ratio = (float)(frem / fden);
        set_fpr(ctx, 1, (float)(ratio * scale));
        u64 bits = 0;
        ppc_fctiw(ctx, ctx->fpr[1], true, &bits);
        g_w32(ctx, sp + 0x30, (u32)(bits >> 32));
        g_w32(ctx, sp + 0x34, (u32)bits);
        value = g_s32(ctx, sp + 0x34);
        ctx->gpr[24] = (u32)value;
    }
    /* a negative colour comes from the per-side table */
    if (colour < 0) colour = g_s8(ctx, tableB + side + 0x10);
    guest_call(ctx, PSO3_CardDraw_RegisterSlotC, self, 0x72, 0x1C, (u32)colour, 0);
    g_w32(ctx, sp + 0x34, (u32)value ^ 0x80000000u);
    g_w32(ctx, sp + 0x30, 0x43300000u);
    {
        const double magic = read_f64(ctx, magicAddr);
        const float scale = g_f32(ctx, GUEST_R2 - 0x3740);
        const double f1 = (float)(read_f64(ctx, sp + 0x30) - magic);
        set_fpr(ctx, 1, (float)(f1 / scale));
    }
    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk15_80224A78, self, 0x2C, 0xE);
    /* collect the (up to 2) players on this side */
    s32 count = 0;
    u32 outOff = 0;
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[24] = i;
        const u32 obj = g_u32(ctx, players + i * 4);
        if (obj != 0 && (s32)side == (s32)guest_call(ctx, PSO3_TCardRuler_Get24, obj)) {
            g_w32(ctx, sp + 0x10 + outOff, i);
            count++;
            outOff += 4;
        }
    }
    if (count > 2) count = 2;
    {
        const s32 q = port_div(2, count);
        const u32 off = (u32)(2 - (s32)((u32)q * (u32)count)) << 2;
        guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, self, 0x26, g_u32(ctx, sp + 0x10 + off) + 0x18);
    }
    {
        const s32 q = port_div(1, count);
        const u32 off = (u32)(1 - (s32)((u32)q * (u32)count)) << 2;
        guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, self, 0x2B, g_u32(ctx, sp + 0x10 + off) + 0x14);
    }
    ctx->gpr[24] = saved_r24; ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x60);
}

/* TCardPsoText2 fields (named in readability round 3). */
enum {
    TCPT_ADX = 0x30,   /* ADXF handle of the open file, 0 when closed */
    TCPT_STATE = 0x2C,   /* load state of the text cache (TCPT_ST_*) */
    TCPT_CUR = 0x28,   /* entry being loaded (pinned entry in the cache) */
};

/** 802C910C PSO3_TCardPsoText2_Ctor (52 instructions). Singleton constructor: allocates the 10-entry text-line pool and links it as a doubly linked list; returns self. */
void port_TCardPsoText2_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[27] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCardPsoText2);
    g_w32(ctx, self, g_u32(ctx, G_TCARDPSOTEXT2_CLASS_PTR));
    /* singleton: an existing instance wins; otherwise register this one */
    if (g_u32(ctx, G_GAME_PSO_TEXT_CACHE) != 0) {
        ctx->gpr[3] = self;
    } else {
        g_w32(ctx, G_GAME_PSO_TEXT_CACHE, self);
        g_w32(ctx, self + TCPT_ADX, 0);
        g_w32(ctx, self + TCPT_STATE, 0);
        g_w32(ctx, self + TXT_POOL, guest_call(ctx, PSO3_SysAlloc2_8002C6BC, 0x2A08));
        g_w32(ctx, self + TXT_BUFFER, guest_call(ctx, PSO3_SysAlloc2_8002C6BC, 0x800));
    /* reset each of the 10 lines and chain them into a doubly linked list */
        u32 prev = 0, cur = g_u32(ctx, self + TXT_POOL);
        for (u32 n = 0; n < TXT_LINE_COUNT; n++) {
            ctx->gpr[30] = cur; ctx->gpr[29] = prev; ctx->gpr[28] = n; ctx->gpr[31] = 0;
            guest_call(ctx, PSO3_TCardPsoText2_Reset_802C9334, cur);
            g_w32(ctx, cur + LINE_PREV, prev);
            g_w32(ctx, cur + LINE_NEXT, 0);
            if (prev != 0) g_w32(ctx, prev + LINE_NEXT, cur);
            prev = cur;
            cur += LINE_SIZE;
        }
        g_w32(ctx, self + TXT_FREE_HEAD, g_u32(ctx, self + TXT_POOL));
        g_w32(ctx, self + TCPT_CUR, 0);
        ctx->gpr[3] = self;
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802C9848 PSO3_CharModel_ResolveVariant (99 instructions). Maps a character model id (0..8, 0x110..0x11F) to its variant index 0..0x17; anything else gives 0x18. */
void port_CharModel_ResolveVariant(CPUState* ctx) {
    const s32 id = (s32)ctx->gpr[3];
    u32 v;
    /* table: character model id -> variant index (0x18 = none) */
    switch (id) {
    case 0x000: v = 0x18; break;
    case 0x001: v = 0x00; break;
    case 0x002: v = 0x03; break;
    case 0x003: v = 0x06; break;
    case 0x004: v = 0x01; break;
    case 0x005: v = 0x04; break;
    case 0x006: v = 0x0B; break;
    case 0x007: v = 0x11; break;
    case 0x008: v = 0x16; break;
    case 0x110: v = 0x09; break;
    case 0x111: v = 0x0A; break;
    case 0x112: v = 0x08; break;
    case 0x113: v = 0x02; break;
    case 0x114: v = 0x05; break;
    case 0x115: v = 0x07; break;
    case 0x116: v = 0x0C; break;
    case 0x117: v = 0x0E; break;
    case 0x118: v = 0x0D; break;
    case 0x119: v = 0x13; break;
    case 0x11A: v = 0x12; break;
    case 0x11B: v = 0x15; break;
    case 0x11C: v = 0x17; break;
    case 0x11D: v = 0x14; break;
    case 0x11E: v = 0x0F; break;
    case 0x11F: v = 0x10; break;
    default:    v = 0x18; break;
    }
    ctx->gpr[3] = v;
}

/** 802CB7C4 PSO3_Scenario_LoadChoiceChunkFile (61 instructions). In a battle scenario with a choice on the stack, formats the chunk file name of the chosen chunk (with language suffix when flagged) into a global buffer and returns it, else 0. */
void port_Scenario_LoadChoiceChunkFile(CPUState* ctx) {
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 result;
    if (guest_call(ctx, PSO3_Battle_Is440cEq2) == 0) { result = 0; goto done; }
    {
        const u32 scen = guest_call(ctx, PSO3_Scenario_GetCurrent);
        ctx->gpr[31] = scen;
        if (scen == 0 || g_u32(ctx, scen + SCENARIO_USED_LIST + 0x58) == 0) { result = 0; goto done; }
        if (guest_call(ctx, PSO3_ChoiceStack_PeekTop, scen + SCENARIO_USED_LIST, sp + 8, 0, 0, 0) == 0) { result = 0; goto done; }
    /* the chosen chunk, its name and whether it takes the language suffix */
        const u32 chunk = guest_call(ctx, PSO3_ChunkList_GetNth, g_u32(ctx, scen + SCENARIO_CHUNKS), g_u32(ctx, sp + 8));
        const u32 name = g_u32(ctx, chunk + CHUNK_NAME_A);
        const u32 flag = g_u32(ctx, chunk + CHUNK_FLAGS) & 2;
        ctx->gpr[31] = name;
        if (name == 0) { result = 0; goto done; }
        const u32 fmtArg7 = STR_DOT_BIN;
        ctx->gpr[30] = fmtArg7;
    /* name = "<chunk name><suffix>.bin" via sprintf("%s%s%s"); suffix is the language suffix or an empty string */
        u32 suffix;
        if (flag != 0) suffix = guest_call(ctx, PSO3_Lang_GetFileSuffix, 5);
        else suffix = GUEST_R2 - 0x3570;
        ctx->cr &= ~0x02000000u;
        ctx->gpr[3] = guest_call(ctx, SDK_sprintf, CHOICE_FILENAME_BUF, STR_FMT_SSS, name, suffix, fmtArg7);
        result = CHOICE_FILENAME_BUF;
    }
done:
    ctx->gpr[3] = result;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802CB8B8 PSO3_MapData_BuildBinFilename (68 instructions). For the current scenario's top choice builds the map .bin file name with sprintf into a static buffer (0x804F5E60) and returns it; 0 when there is no battle/scenario/name. */
void port_MapData_BuildBinFilename(CPUState* ctx) {
    const u32 which = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = which;
    if (guest_call(ctx, PSO3_Battle_Is440cEq2, which) == 0) { ctx->gpr[3] = 0; goto done; }
    {
        const u32 scenario = guest_call(ctx, PSO3_Scenario_GetCurrent, ctx->gpr[3]);
        ctx->gpr[31] = scenario;
        const u32 stack = scenario + SCENARIO_USED_LIST;
        if (scenario == 0 || g_u32(ctx, stack + 0x58) == 0
            || guest_call(ctx, PSO3_ChoiceStack_PeekTop, stack, sp + 8, 0, 0, 0) == 0) {
            ctx->gpr[3] = 0;
            goto done;
        }
        const u32 chunk = guest_call(ctx, PSO3_ChunkList_GetNth, g_u32(ctx, scenario + SCENARIO_CHUNKS), g_u32(ctx, sp + 8));
    /* which = 0 uses name B (flag bit 1), otherwise name C (flag bit 4) */
        u32 name, test;
        if (which == 0) {
            test = g_u32(ctx, chunk + CHUNK_FLAGS) & 0x1;
            name = g_u32(ctx, chunk + CHUNK_NAME_B);
        } else {
            test = g_u32(ctx, chunk + CHUNK_FLAGS) & 0x4;
            name = g_u32(ctx, chunk + CHUNK_NAME_C);
        }
        ctx->gpr[31] = name;
        if (name == 0) { ctx->gpr[3] = 0; goto done; }
        const u32 kind = STR_DOT_BIN;
        ctx->gpr[30] = kind;
    /* name = "<name><suffix>.bin" via sprintf("%s%s%s") */
        u32 suffix;
        if (test != 0) suffix = guest_call(ctx, PSO3_Lang_GetFileSuffix, 5);
        else suffix = GUEST_R2 - 0x3570;
        ctx->gpr[3] = suffix;
        ctx->cr &= ~0x02000000u;                           /* crclr cr1eq */
        guest_call(ctx, SDK_sprintf, CHOICE_FILENAME_BUF, STR_FMT_SSS, name, suffix, kind);
        ctx->gpr[3] = CHOICE_FILENAME_BUF;
    }
done:
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802CBE20 PSO3_Scenario_ListOwnedCards (64 instructions). Fills the owned-card id buffer (max 500) and stores its pointer to *out; returns the count. */
void port_Scenario_ListOwnedCards(CPUState* ctx) {
    const u32 out = ctx->gpr[3];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29],
              saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    u32 count = 0, off = 0;
    /* in a scenario battle: the cards of the scenario's list the player owns; otherwise ids 500..999 */
    if (guest_call(ctx, PSO3_Battle_Is440cEq2) != 0) {
        const u32 cur = guest_call(ctx, PSO3_Scenario_GetCurrent);
        const s32 n = (s32)guest_call(ctx, PSO3_List_GetNodeFields, g_u32(ctx, cur + SCENARIO_CHUNKS), sp + 8);
        for (s32 i = 0; i < n; i++) {
            const u32 id = g_u32(ctx, g_u32(ctx, sp + 8)) & 0x3FFFFFFFu;
            if (guest_call(ctx, PSO3_HasCard_ByKind, id, 0) != 0) {
                if ((s32)count >= OWNED_CARDS_MAX) break;
                g_w32(ctx, g_u32(ctx, STORY_BUF_A) + off, id);
                count++; off += 4;
            }
            g_w32(ctx, sp + 8, g_u32(ctx, sp + 8) + 4);
        }
    } else {
        for (u32 i = 0; (s32)i < OWNED_CARDS_MAX; i++) {
            const u32 id = i + 0x1F4;
            if (guest_call(ctx, PSO3_HasCard_ByKind, id, 0) != 0) {
                if ((s32)count >= OWNED_CARDS_MAX) break;
                g_w32(ctx, g_u32(ctx, STORY_BUF_A) + off, id);
                count++; off += 4;
            }
        }
    }
    g_w32(ctx, out, g_u32(ctx, STORY_BUF_A));
    ctx->gpr[3] = count;
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 802CDECC PSO3_TCFigureCreatureBase_MoveEffectTask_Ctor (51 instructions). Constructs the task object: base ctor, vtable 0x80481380, six arguments plus the stack argument stored, two vectors (+0x3C from arg8 or zero, +0x48 from arg10 or a copy of +0x3C); returns self. */
void port_TCFigureCreatureBase_MoveEffectTask_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 a7 = ctx->gpr[7], a8 = ctx->gpr[8], a9 = ctx->gpr[9], a10 = ctx->gpr[10];
    const u32 stack_arg = g_u32(ctx, ctx->gpr[1] + 8);     /* 0x38(r1) after the frame is opened */
    u32 old[9];
    for (int i = 0; i < 9; i++) old[i] = ctx->gpr[23 + i];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[23] = self; ctx->gpr[31] = stack_arg;
    ctx->gpr[24] = a4; ctx->gpr[25] = a5; ctx->gpr[26] = a6; ctx->gpr[27] = a7;
    ctx->gpr[28] = a8; ctx->gpr[29] = a9; ctx->gpr[30] = a10;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, a4, a5, a6, a7, a8, a9, a10);
    g_w32(ctx, self + OBJ_VTABLE, 0x80481380u /* lis -0x7fb8; addi 0x1380 */);
    g_w32(ctx, self + 0x1C, 0);
    g_w32(ctx, self + 0x20, a4);
    g_w32(ctx, self + 0x30, a5);
    g_w32(ctx, self + 0x24, a6);
    g_w32(ctx, self + 0x28, a7);
    g_w32(ctx, self + 0x2C, 0);
    g_w32(ctx, self + 0x38, stack_arg);
    /* vector A = argument 8, or zero; vector B = argument 10, or a copy of vector A */
    if (a8 != 0) {
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + MOVEFX_VEC_A, a8);
    } else {
        const double zero = g_f32(ctx, GUEST_R2 - CP_ZERO_3558);
        write_f32(ctx, self + MOVEFX_VEC_A_Z, zero);
        write_f32(ctx, self + MOVEFX_VEC_A_Y, zero);
        write_f32(ctx, self + MOVEFX_VEC_A, zero);
    }
    if (a10 != 0) guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + MOVEFX_VEC_B, a10);
    else guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + MOVEFX_VEC_B, self + MOVEFX_VEC_A);
    g_w32(ctx, self + 0x34, a9);
    ctx->gpr[3] = self;
    for (int i = 0; i < 9; i++) ctx->gpr[23 + i] = old[i];
    port_frame_leave(ctx, 0x30);
}

/** 802CEDAC PSO3_TCFigureEffectRBoss_DrawScreenFlash (78 instructions). Draws a full-screen colored quad strip with alpha f1 using a color packed in r3. */
void port_TCFigureEffectRBoss_DrawScreenFlash(CPUState* ctx) {
    const u32 color = ctx->gpr[3];
    const double alpha = ctx->fpr[1];
    const u32 saved_r31 = ctx->gpr[31];
    const double oldf31 = ctx->fpr[31], oldp31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    ctx->gpr[31] = color;
    ctx->fpr[31] = ctx->ps1[31] = alpha;
    /* unpack the colour word into the 4 vertex colour bytes */
    g_w8(ctx, sp + 0xA, color & 0xFF);
    g_w8(ctx, sp + 0xB, color >> 24);
    g_w8(ctx, sp + 8, (color >> 16) & 0xFF);
    g_w8(ctx, sp + 9, (color >> 8) & 0xFF);
    guest_call(ctx, PSO3_Gx_ResetFullScreenView_8001E7A8);
    guest_call(ctx, PSO3_Nj_ColorBlendingMode_8038B390, 0, 8);
    guest_call(ctx, PSO3_Nj_ColorBlendingMode_8038B390, 1, 6);
    /* four vertices of a 640 x 480 screen quad, all with the same colour */
    const float f2 = g_f32(ctx, GUEST_R2 - CP_ZERO_3558);
    const u32 r7 = sp + 0x2C, r6 = sp + 0xC;
    g_w32(ctx, sp + 0x1C, r7);
    const u32 top = color & 0xFF000000u;
    const u32 col = g_u32(ctx, sp + 8);
    g_w32(ctx, sp + 0x20, r6);
    const float f1 = g_f32(ctx, GUEST_R2 - CP_SCREEN_W);
    g_w32(ctx, sp + 0x24, 0);
    const float f0 = g_f32(ctx, GUEST_R2 - CP_SCREEN_H);
    g_w32(ctx, sp + 0x28, 4);
    write_f32(ctx, sp + 0x2C, f2);
    write_f32(ctx, sp + 0x30, f2);
    g_w32(ctx, sp + 0xC, col);
    write_f32(ctx, sp + 0x34, f1);
    write_f32(ctx, sp + 0x38, f2);
    g_w32(ctx, sp + 0x10, col);
    write_f32(ctx, sp + 0x3C, f1);
    write_f32(ctx, sp + 0x40, f0);
    g_w32(ctx, sp + 0x14, col);
    write_f32(ctx, sp + 0x44, f2);
    write_f32(ctx, sp + 0x48, f0);
    g_w32(ctx, sp + 0x18, col);
    set_fpr(ctx, 1, ctx->fpr[31]);
    /* draw as a 2D strip; the flag is 0x12 for a fully opaque top byte (0xFF), otherwise 0x16 */
    guest_call(ctx, PSO3_Gfx_DrawColoredStrip2D_800FC024, sp + 0x1C, 4, top == 0xFF ? 0x12 : 0x16);
    guest_call(ctx, PSO3_Gx_ApplyScreenShift_8001E674);
    ctx->fpr[31] = oldf31; ctx->ps1[31] = oldp31;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x70);
}

/* TAeObjLayer fields (named in readability round 3). */
enum {
    AELAYER_CARD = 0x1C,   /* embedded card object of the layer */
};

/** 802EAA68 PSO3_TCCAeObjDeckCharaImage_Update (74 instructions). Creates the layer once it is ready, eases the position toward its target, applies set/clear flag requests and pushes the XY to the layer. */
void port_TCCAeObjDeckCharaImage_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* create the layer as soon as the package child is ready */
    if (g_u32(ctx, self + DECK_LAYER) == 0) {
        const u32 parent = g_u32(ctx, self + DECK_PACKAGE);
        if (parent != 0 && guest_call(ctx, PSO3_Field28_Bit1_8024F884, parent) != 0)
            g_w32(ctx, self + DECK_LAYER, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + DECK_PACKAGE), 0, 1));
    }
    /* ease the position towards the target: pos += (target - pos) * factor (0.3, set on first use) */
    guest_call(ctx, PSO3_Nj_Vec3_Distance_803906A8, self + DECK_POS, self + DECK_TARGET);
    if (guest_call(ctx, PSO3_Float_InOpenRange) == 0) {
        if ((s8)g_u8(ctx, SD_DECK_EASE_INIT) == 0) {
            set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x3128));
            g_w8(ctx, SD_DECK_EASE_INIT, 1);
            write_f32(ctx, SD_DECK_EASE, ctx->fpr[0]);
        }
        set_fpr(ctx, 0, g_f32(ctx, self + DECK_TARGET));
        set_fpr(ctx, 1, g_f32(ctx, self + DECK_POS));
        set_fpr(ctx, 2, g_f32(ctx, SD_DECK_EASE));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
        fmadds_to_fpr(ctx, 0, 2, 0, 1);
        write_f32(ctx, self + DECK_POS, ctx->fpr[0]);
        set_fpr(ctx, 0, g_f32(ctx, self + DECK_TARGET_Y));
        set_fpr(ctx, 1, g_f32(ctx, self + DECK_POS_Y));
        set_fpr(ctx, 2, g_f32(ctx, SD_DECK_EASE));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
        fmadds_to_fpr(ctx, 0, 2, 0, 1);
        write_f32(ctx, self + DECK_POS_Y, ctx->fpr[0]);
    }
    /* apply the set/clear flag requests, then push XY to the layer */
    const u32 layer = g_u32(ctx, self + DECK_LAYER);
    ctx->gpr[3] = layer;
    if (layer != 0) {
        if (g_u32(ctx, self + DECK_REQUESTS) & 1) {
            guest_call(ctx, PSO3_CardObjFlags_Set20_8024F244, layer + AELAYER_CARD);
            g_w32(ctx, self + DECK_REQUESTS, g_u32(ctx, self + DECK_REQUESTS) & 0xFFFFFFFEu);
        }
        if (g_u32(ctx, self + DECK_REQUESTS) & 2) {
            guest_call(ctx, PSO3_AeFlags4_ClearE0, g_u32(ctx, self + DECK_LAYER) + AELAYER_CARD);
            g_w32(ctx, self + DECK_REQUESTS, g_u32(ctx, self + DECK_REQUESTS) & 0xFFFFFFFDu);
        }
        const u32 l2 = g_u32(ctx, self + DECK_LAYER);
        set_fpr(ctx, 1, g_f32(ctx, self + DECK_POS));
        set_fpr(ctx, 2, g_f32(ctx, self + DECK_POS_Y));
        guest_call(ctx, PSO3_CardObj_SetXY18_8024F2E0, l2 + AELAYER_CARD);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802EAB90 PSO3_TCCAeObjDeckCharaImage_Ctor (51 instructions). Constructs the object, stores its position, and creates the AePackage child. */
void port_TCCAeObjDeckCharaImage_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const double fx = ctx->fpr[1], fy = ctx->fpr[2];
    const u32 saved_r31 = ctx->gpr[31];
    const double oldf30 = ctx->fpr[30], oldp30 = ctx->ps1[30], oldf31 = ctx->fpr[31], oldp31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->fpr[30] = ctx->ps1[30] = fx;
    ctx->gpr[31] = self;
    ctx->fpr[31] = ctx->ps1[31] = fy;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    const float f0 = g_f32(ctx, GUEST_R2 - 0x3124);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCCAeObjDeckCharaImage);
    g_w32(ctx, self, g_u32(ctx, G_TCCAE_OBJ_DECK_CHARA_IMAGE_VTABLE_PTR));
    /* no layer yet; the start position is the given x/y (z = 0), and the target and current position start there too */
    g_w32(ctx, self + DECK_LAYER, 0);
    g_w16(ctx, self + 0x24, 0);
    write_f32(ctx, self + DECK_START, fx);
    write_f32(ctx, self + DECK_START_Y, fy);
    write_f32(ctx, self + DECK_START_Z, f0);
    const u32 v = guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + DECK_TARGET, self + DECK_START);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + DECK_POS, v);
    /* create the AePackage child */
    const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x5C);
    u32 child = mem;
    if (mem) child = guest_call(ctx, PSO3_AePackage_Ctor, mem, self, G_STR_AE_DECK_CHARA /* lis -0x7fbd; addi -0x4c90 */, 0);
    g_w32(ctx, self + DECK_PACKAGE, child);
    ctx->gpr[3] = self;
    ctx->fpr[30] = oldf30; ctx->ps1[30] = oldp30; ctx->fpr[31] = oldf31; ctx->ps1[31] = oldp31;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 802F15E0 PSO3_MapMsg_PickLine (103 instructions). Looks up the map message record for the CPU group/type in arg, rolls a random chance against its threshold and returns the address of the first usable line (count scaled by the object's factor), or 0 / a default. */
void port_MapMsg_PickLine(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    u32 result;
    ctx->gpr[31] = arg; ctx->gpr[30] = self;
    const u32 base = G_GAME_STATE; /* lis -0x7fb1; addi -0x4098 */
    ctx->gpr[29] = base;
    const s32 group = (s32)guest_call(ctx, PSO3_Map_CpuGroupIndex, (u32)(s32)g_s16(ctx, arg));
    const s32 kind = (s32)g_u32(ctx, arg + 4);
    if (kind < 0 || kind >= 0xD) { result = g_u32(ctx, G_SPEECH_NO_LINE_RESULT); goto done; }
    if (group < 0 || group >= 3) { result = g_u32(ctx, G_SPEECH_NO_LINE_RESULT); goto done; }
    {
    /* records of this group: find the one whose kind matches */
        u32 rec = base + (u32)group * MAPMSG_GROUP_STRIDE + MAPMSG_RECORDS;
        int found = 0;
        for (int i = 0; i < 0xD; i++) {
            if ((s32)g_s16(ctx, rec) == kind) { found = 1; break; }
            rec += MAPMSG_RECORD_SIZE;
        }
        ctx->gpr[31] = rec;
        if (!found) { result = 0; goto done; }
    /* chance roll: rand / 32768 compared against chance * 0.01 */
        const u32 rnd = guest_call(ctx, SDK_rand);
        g_w32(ctx, sp + 8, 0x43300000u);
        const u32 thr = (u32)(s32)g_s16(ctx, rec + MSGREC_CHANCE) ^ 0x80000000u;
        g_w32(ctx, sp + 0xC, rnd ^ 0x80000000u);
        const double f4 = read_f64(ctx, INT_TO_DOUBLE_BIAS_B);
        double f0 = read_f64(ctx, sp + 8);
        g_w32(ctx, sp + 0x14, thr);
        const double f3 = (float)(f0 - f4);
        double f2 = g_f32(ctx, GUEST_R2 - CP_RAND_TO_UNIT);
        g_w32(ctx, sp + 0x10, 0x43300000u);
        const double f1c = g_f32(ctx, GUEST_R2 - CP_PERCENT);
        f0 = read_f64(ctx, sp + 0x10);
        f2 = (float)(f2 * f3);
        f0 = (float)(f0 - f4);
        f0 = (float)(f1c * f0);
        /* the original has a raw word 0xFC020040 here: fcmpo cr0, f2, f0 */
        if (!(f2 < f0)) { result = 0; goto done; }
    /* count the usable lines (a line ends the list when its first char is 0 or 0x5E) */
        u32 r29 = 0, r4 = 0;
        for (int i = 0; i < 4; i++) {
            const s32 ch = (s8)g_u8(ctx, rec + r4 + 4);
            if (ch == 0 || ch == 0x5E) break;
            r29++; r4 += 0x40;
        }
        ctx->gpr[29] = r29;
        if ((s32)r29 <= 0) { result = 0; goto done; }
        ctx->gpr[4] = r4;
    /* pick line index = count * the object's factor, truncated */
        guest_call(ctx, PSO3_Object_ComputeScaledCount, self, r4);
        g_w32(ctx, sp + 0x14, r29 ^ 0x80000000u);
        const double f2b = read_f64(ctx, INT_TO_DOUBLE_BIAS_B);
        g_w32(ctx, sp + 0x10, 0x43300000u);
        double v = read_f64(ctx, sp + 0x10);
        v = (float)(v - f2b);
        v = (float)(v * ctx->fpr[1]);
        ctx->fpr[0] = v;
        u64 converted;
        if (ppc_fctiw(ctx, ctx->fpr[0], true, &converted)) {
            union {u64 u; double d;} value = {converted}; ctx->fpr[0] = value.d;
        }
        union {double d; u64 u;} bits = {ctx->fpr[0]};
        g_w32(ctx, sp + 8, (u32)(bits.u >> 32)); g_w32(ctx, sp + 0xC, (u32)bits.u);
        result = rec + (g_u32(ctx, sp + 0xC) << 6) + 4;
    }
done:
    ctx->gpr[3] = result;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* AITalkGroup fields (named in readability round 3). */
enum {
    AITALK_GROUP_ENTRIES = 0xC,   /* first entry of the group (header: count, flags, ...) */
};

/* AITalkEntry fields (named in readability round 3). */
enum {
    AITALK_ENTRY_LINES = 0xC,   /* u32[count] line ids follow the 0xC-byte entry header */
};

/** 802F177C PSO3_AITalk_PickLine (100 instructions). Finds the line group for a key, rolls a random number against a threshold, then returns either a raw table entry or a looked-up text string. */
void port_AITalk_PickLine(CPUState* ctx) {
    const u32 self = ctx->gpr[3], argp = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[29] = self;
    const s32 listIdx = g_s16(ctx, argp);
    const s32 want = g_s32(ctx, argp + 4);
    const u32 group = g_u32(ctx, self + (u32)(listIdx << 2) + AITALK_GROUPS);
    ctx->gpr[31] = group;
    if (group == 0) { ctx->gpr[3] = 0; goto done; }
    {
    /* find the entry whose key matches the wanted one */
        const s32 count = g_s32(ctx, group);
        u32 cur = group + AITALK_GROUP_ENTRIES, ent = 0;
        int found = 0;
        if (count > 0) {
            for (u32 n = (u32)count; n != 0; n--) {
                ent = cur;
                ctx->gpr[30] = ent;
                const u32 next = cur + (g_u32(ctx, cur + 8) << 2) + AITALK_ENTRY_LINES;
                const s32 key = g_s32(ctx, cur);
                cur = next;
                if (key == want) { found = 1; break; }
            }
        }
        if (!found) { ctx->gpr[3] = 0; goto done; }
    /* chance roll against the entry's percent chance, then a random line index */
        const double magic = read_f64(ctx, INT_TO_DOUBLE_BIAS_B);
        const u32 rnd = guest_call(ctx, SDK_rand);
        g_w32(ctx, sp + 8, 0x43300000u);
        g_w32(ctx, sp + 0xC, rnd ^ 0x80000000u);
        g_w32(ctx, sp + 0x14, g_u32(ctx, ent + 4) ^ 0x80000000u);
        g_w32(ctx, sp + 0x10, 0x43300000u);
        const double f3 = (float)(read_f64(ctx, sp + 8) - magic);
        const double f2k = g_f32(ctx, GUEST_R2 - CP_RAND_TO_UNIT);
        const double f1k = g_f32(ctx, GUEST_R2 - CP_PERCENT);
        double f0 = (float)(read_f64(ctx, sp + 0x10) - magic);
        const double lhs = (float)(f2k * f3);
        f0 = (float)(f1k * f0);
        if (!(lhs < f0)) { ctx->gpr[3] = 0; goto done; }
        guest_call(ctx, PSO3_Object_ComputeScaledCount, self);
        const u32 countRaw = g_u32(ctx, ent + 8);
        g_w32(ctx, sp + 0x10, 0x43300000u);
        g_w32(ctx, sp + 0x14, countRaw ^ 0x80000000u);
        const u32 flags = g_u32(ctx, group + 4);
        const u32 table = ent + AITALK_ENTRY_LINES;
        f0 = (float)(read_f64(ctx, sp + 0x10) - magic);
        f0 = (float)(f0 * ctx->fpr[1]);
        u64 bits = 0;
        ppc_fctiw(ctx, f0, true, &bits);
        g_w32(ctx, sp + 8, (u32)(bits >> 32));
        g_w32(ctx, sp + 0xC, (u32)bits);
        const u32 pick = g_u32(ctx, sp + 0xC);
    /* group flag bit 0: the entries are text ids (looked up in the text table), otherwise raw values */
        if ((flags & 1) == 0) {
            ctx->gpr[3] = g_u32(ctx, table + (pick << 2));
        } else {
            s32 textId = g_s32(ctx, table + (pick << 2));
            if (textId < 0 || textId >= TEXT_ID_TABLE_MAX) textId = 0;
            const u32 str = (u32)g_s16(ctx, AITALK_TEXT_IDS + ((u32)textId << 1));
            ctx->gpr[3] = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x2C, str);
        }
    }
done:
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 8030F94C PSO3_TCShopGachaSequence_WeightedPick (53 instructions). Sums a negative-terminated weight table, draws rand() scaled to [0, total) and returns the index whose cumulative weight first exceeds the draw (0 when none does). */
void port_TCShopGachaSequence_WeightedPick(CPUState* ctx) {
    const u32 table = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[30] = table;
    /* total = sum of the weights up to the first negative word */
    u32 total = 0, p = table;
    ctx->gpr[31] = 0;
    while ((s32)g_u32(ctx, p) >= 0) {
        total += g_u32(ctx, p);
        p += 4;
        ctx->gpr[31] = total;
    }
    ctx->gpr[3] = p;
    /* draw = rand * (1/32768) * total, truncated */
    const u32 rnd = guest_call(ctx, SDK_rand, p);
    g_w32(ctx, sp + 0xC, rnd ^ 0x80000000u);
    const double magic = read_f64(ctx, G_F64_U32_BIAS /* lis -0x7fbd; lfd -0x2510 */);
    g_w32(ctx, sp + 8, 0x43300000u);
    const double scale = g_f32(ctx, GUEST_R2 - 0x2C08);
    const double f2 = (float)(read_f64(ctx, sp + 8) - magic);
    g_w32(ctx, sp + 0x14, total ^ 0x80000000u);
    g_w32(ctx, sp + 0x10, 0x43300000u);
    const double f1 = (float)(scale * f2);
    set_fpr(ctx, 1, f1);
    const double f0 = (float)(read_f64(ctx, sp + 0x10) - magic);
    const double product = (float)(f0 * f1);
    const u32 target = a84_g1_trunc(ctx, product, sp + 0x18);
    /* the first index whose running sum exceeds the draw */
    u32 index = 0, acc = 0;
    u32 q = table;
    ctx->gpr[3] = 0;
    while ((s32)g_u32(ctx, q) >= 0) {
        acc += g_u32(ctx, q);
        q += 4;
        if ((s32)acc > (s32)target) { ctx->gpr[3] = index; goto done; }
        index++;
        ctx->gpr[3] = index;
    }
    ctx->gpr[3] = 0;
done:
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}
