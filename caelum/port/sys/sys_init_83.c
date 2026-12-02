/* Batch83 readable ports: 2026-11-10 recordings audit (Modkit-useful) (pso_ep3_ports_batch83.md). */
#include "port.h"
#include "layout.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* ---- names used by the functions below (all values are the game's own offsets/addresses) ---- */

/* every game object (TObject): the vtable pointer sits at +0x18 */
enum { OBJ_VTABLE = 0x18 };

/* guest globals at r13 + offset (small-data area) */
#define SD_DROP_TABLE_5B30  G_SD_DROP_TABLE_5B30
#define SD_LOCKON_MODEL     G_SD_LOCKON_MODEL   /* the lock-on cursor bin model (TBinModel*) */
#define SD_LOCKON_ENTRY_A   G_SD_LOCKON_ENTRY_A   /* its entry 0 */
#define SD_LOCKON_ENTRY_B   G_SD_LOCKON_ENTRY_B   /* its entry 0 again */
#define SD_LOCKON_ENTRY_C   SMALL_DATA(-0x58BC)   /* its entry 2 */
#define SD_TECHNIC_MODEL    G_SD_TECHNIC_MODEL   /* the technic bin model */
#define SD_TECHNIC_TEXLIST  G_SD_TECHNIC_TEXLIST   /* the technic texture list (technic.gvm) */
#define SD_BIWAMUSHI_MODEL  SMALL_DATA(-0x4DC0)
#define SD_SCENE_SORA       SMALL_DATA(-0x5310)   /* the TSceneSora (sky scene) */
#define SD_SCENE            G_SD_SCENE   /* the TScene */
#define SD_BOMA_FIGDATA     G_GLOBAL_BOMA_MODEL   /* Boma figure data (model table at +0x430, motion at +0x434) */
#define SD_DG_GUN_MODEL     G_SD_DG_GUN_MODEL
#define SD_DG_TEXLIST_DARK  G_SD_DG_TEXLIST_DARK
#define SD_DG_TEXLIST_LIGHT G_SD_DG_TEXLIST_LIGHT
#define SD_DG_INIT_FLAG     SMALL_DATA(-0x47C4)   /* s8: the cached float below is set */
#define SD_DG_CACHED_F32    SMALL_DATA(-0x47C8)
#define SD_DARKGUNNER_FIGDATA G_SD_DARKGUNNER_FIGDATA
#define SD_WOLF_FIGDATA     G_SD_WOLF_FIGDATA
#define SD_DBOSS_MODEL      G_SD_DBOSS_MODEL
#define SD_RBOSS_COUNT      G_SD_RBOSS_COUNT   /* number of live RBoss effects */
#define SD_AITALK_OBJ       G_TALKCTX_INSTANCE
#define SD_HEROAIDE_MODEL   G_SD_HEROAIDE_MODEL   /* the NPC hero-aide bin model */

/* float constant pool (r2 + offset) */
#define POOL_F32_10_0       (GUEST_R2 - 0x7170)   /* f32 10.0 */
#define POOL_F32_0_0_ITEM   (GUEST_R2 - 0x6FAC)   /* f32 0.0 */
#define POOL_F32_15_0       (GUEST_R2 - 0x6F98)   /* f32 15.0 */
#define POOL_F32_1_0        (GUEST_R2 - 0x46C0)   /* f32 1.0 */
#define POOL_F32_0_0        (GUEST_R2 - 0x46D0)   /* f32 0.0 */

/* guest data tables, strings and vtables (addresses as the game loads them with lis/addi) */
#define SCENE_SUB_TABLE     G_SCENE_SUB_TABLE   /* 8-byte entries per sub-scene; first word = entry table */
#define SCENE_KIND_TABLE    G_SCENEFILE_CACHE   /* 8-byte entries per packet kind; first word -> item table */
#define AREA_WORD_TABLE     G_AREA_WORD_TABLE   /* 18 pairs of words, copied to the stack */
#define SCENE_RECORD_TABLE  G_SUBTABLE_BASE   /* one pointer per sub-scene to its 16-byte records */
#define TECHNIC_MODEL_NAME  G_TECHNIC_MODEL_NAME
#define TECHNIC_TEXLIST     G_TECHNIC_TEXLIST
#define STR_TECHNIC_GVM     G_STR_TECHNIC_GVM   /* "technic.gvm" */
#define STR_TECHNIC_PT      G_STR_TECHNIC_PT   /* "technic_pt" */
#define LOCKON_MODEL_NAME   G_LOCKON_MODEL_NAME
#define BIWAMUSHI_NAME_BATTLE G_BIWAMUSHI_NAME_BATTLE /* used while in a battle stage with scene id 12 or 13 */
#define BIWAMUSHI_NAME_DEFAULT G_BIWAMUSHI_NAME_DEFAULT
#define BOMA_MOTION_DATA    G_BOMA_MOTION_DATA
#define BOMA_MODEL_TABLE    G_BOMA_MODEL_TABLE   /* per model index: figure data pointer */
#define DG_MOTION_DATA      G_DG_MOTION_DATA
#define WOLF_MOTION_DATA    G_WOLF_MOTION_DATA
#define WOLF_MODEL_TABLE    G_WOLF_MODEL_TABLE
#define DBOSS_MODEL_NAME    G_DBOSS_MODEL_NAME
#define MOTION_SET_TABLE    G_MOTION_SET_TABLE_80485E28   /* per class group: row of motion-set pointers */
#define GACHA_POOL_BASE     G_GACHA_DATA   /* four 0x78-byte pools start at +0xC0 */
#define SCENARIO_PATH_BUF   G_CHAPTER_PATH_BUF   /* the shared path buffer the Build*Path functions format into */
#define STR_FMT_DIR_NAME_EXT G_STR_FMT_DIR_NAME_EXT  /* "%s\%s%s" */
#define STR_EXT_DAT         G_STR_EXT_DAT   /* ".dat" */
#define STR_FMT_DIR_NAME_LANG_EXT G_STR_FMT_DIR_NAME_LANG_EXT /* "%s\%s%s%s" */
#define STR_EXT_BIN         G_STR_EXT_BIN   /* ".bin" */
#define ITEM_TYPE10_VTABLE  G_ITEM_TYPE10_VTABLE
#define ITEM_TWINRECOILA_VTABLE G_VTABLE_TITEM_TWIN_RECOIL_A
#define ITEM_DEPLOYWEAPONB_VTABLE G_VTABLE_TITEM_DEPLOY_WEAPON_B
#define ITEM_TYPE02_VTABLE  G_ITEM_TYPE02_VTABLE

/* flags and ids */
#define ENEMY_FLAG_NO_HIT_PARTICLE 0x02000000u
#define HITFX_ELEM_1  0xF1u
#define HITFX_ELEM_2  0xF2u
#define HITFX_ELEM_4  0xE3u
#define HITFX_ELEM_8  0x10Du

/* enemy + its spawn-set entry (InitFromSetEntry) */
enum {
    ENEMY_ELEMENT = 0x2E4,      /* s32: 1, 2, 4 or 8 */
    ENEMY_HALF_1C = 0x1C, ENEMY_HALF_28 = 0x28, ENEMY_HALF_2A = 0x2A, ENEMY_HALF_2C = 0x2C,
    ENEMY_POS_COPY = 0x38, ENEMY_POS = 0x50, ENEMY_ROT = 0x5C,
    ENEMY_CRYPT = 0x160,        /* V2Crypt state */
    ENEMY_FLOATS = 0x354,       /* f32[5] from the set entry */
    ENEMY_WORD_368 = 0x368, ENEMY_WORD_36C = 0x36C,
    SETENT_HALF_0 = 0x00, SETENT_HALF_6 = 0x06, SETENT_HALF_8 = 0x08, SETENT_HALF_A = 0x0A,
    SETENT_POS = 0x10, SETENT_ROT = 0x1C, SETENT_FLOATS = 0x28,
    SETENT_SHORT_3C = 0x3C, SETENT_SHORT_3E = 0x3E,
};

/* scene-sub packet (kind, index, hword, two floats) and the scene record it fills */
enum {
    SUBPKT_KIND = 0, SUBPKT_INDEX = 1, SUBPKT_HWORD = 2, SUBPKT_F32_A = 4, SUBPKT_F32_B = 8,
    SCREC_ITEM_PTR = 0x90,      /* -> item table[index] */
    SCREC_ENTRY_PTR = 0x94,     /* -> entry table[kind] */
    SCREC_KIND = 0x98, SCREC_INDEX = 0x99, SCREC_HWORD = 0x9A,
    SCREC_F32_A = 0x9C, SCREC_F32_B = 0xA0,
    SCENEREC_STRIDE = 0x10,     /* size of a sub-scene record */
};

/* TEffStarLight2D */
enum {
    STAR_ORIGIN_X = 0x1C, STAR_ORIGIN_Y = 0x20,   /* copy of the projected screen position */
    STAR_SCREEN_X = 0x24, STAR_SCREEN_Y = 0x28,   /* projected screen position */
    STAR_POS = 0x2C,            /* Vec3 world position */
    STAR_PARAMS = 0x38,
};

/* item objects (TItem*), built on the equip-sub constructor */
enum {
    ITEM_PARAM_1EC = 0x1EC,     /* f32 */
    ITEM_CB_1F4 = 0x1F4, ITEM_CB_1F8 = 0x1F8, ITEM_CB_1FC = 0x1FC,   /* function pointers */
    ITEM_FIELD_200 = 0x200, ITEM_FIELD_204 = 0x204,
    ITEM_SLOT_218 = 0x218, ITEM_SLOT_21C = 0x21C, ITEM_SLOT_220 = 0x220, ITEM_SLOT_224 = 0x224,
    ITEMDATA_BYTE1 = 1, ITEMDATA_KIND = 2,   /* bytes of the item data record */
    LOCKCNT_COUNT = 0x1C, LOCKCNT_TABLE = 0x20, LOCKCNT_ARG6 = 0x24, LOCKCNT_ARG7 = 0x28,
    PMT_STAR_FIRST_INDEX = 0x2AF,    /* first ItemPMT index asked for its star value */
    PMT_STAR_ROWS_5B = 0x10,         /* rows written as 5 bytes */
    PMT_STAR_TOTAL = 0x48,           /* rows in all */
};

/* round 2 names (same spelling / value as the other port files) */
enum {
    CAMTAB_OBJECT = 0x14,       /* G_CAM_OBJ_TABLE + 0x14: pointer to the camera-shot object */
    ITEMENTRY_FLAGS = 4, ITEMENTRY_TYPE = 8, ITEMENTRY_SIZE = 0x1C,   /* equipped-item record */
    STAGECOMP_CHILD_A = 0x10, STAGECOMP_CHILD_B = 0x14,   /* scene: two owned objects */
    DECK_SLOT_COUNT = 0x10,     /* s32: number of slots */
    DECK_SLOT_INDEX = 0x16,     /* u16 of a slot: its index */
    DECK_SLOT_STATE = 0x18,     /* slot state word (2 = drawn) */
    DECK_ORDER = 0x10C,         /* u16[]: card handles in draw order */
    DECK_NEXT_POS = 0x14C,      /* index of the next card to draw */
    PLAYER_NO = 0x40,           /* s16 player id */
    STATUSHOLDER_BLOCK = 0x20,  /* status holder: the status block */
    SESSION_HAND = 0x62,        /* s16[6]: card ids in the hand (-1 = empty) */
    GACHA_POOL_MODE0 = 0xC0, GACHA_POOL_MODE1 = 0x138, GACHA_POOL_MODE2 = 0x1B0, GACHA_POOL_MODE3 = 0x228,
};

/* TQuestThread */
enum { QUEST_RECORD = 0x1C, QUEST_TABLE = 0x20, QUEST_ENTRY = 0x3C, QUEST_WORD_190 = 0x190 };

/* figures (TCFigure*): shared base fields and the model data they read */
enum {
    FIG_NODE_A = 0x34, FIG_NODE_B = 0xFC, FIG_MOTION_HALF = 0xB8, FIG_REACH = 0x210,
    FIG_MODEL_INDEX = 0x540,
    FIG_DG_F32_178 = 0x178, FIG_DG_F32_580 = 0x580,
    FIGDATA_MODELS = 0x430, FIGDATA_MOTION = 0x434,
    MODELS_NODE_A = 8, MODELS_NODE_B = 0xC,           /* Boma / Wolf */
    MODELS_DG_NODE_A = 0x18, MODELS_DG_NODE_B = 0x1C, /* Dark Gunner */
    RBOSS_BUFFER = 0x38, RBOSS_COUNTED = 0x40,
};

/* battle controller / owner / session fields */
enum {
    CTRL_SERVER = 0x1ED4,       /* -> the battle server */
    CTRL_STATUS = 0x1ED8,       /* -> the status holder (+0x20 = status block) */
    SERVER_PAIR_TABLE = 0x1B4C, /* server: s8 pairs, 5 rows x 2 pairs */
    PAIRARG_A = 0x54, PAIRARG_B = 0x55,
    BATTLE_CUR_TEAM = 0x44,     /* s32 */
    BATTLE_PLAYER_OBJS = 0xE00, /* u32[4] */
    AIPLAYER_SUB = 0x44,
    OWNER_ACTIVE_COUNT = 0x3120, OWNER_HAND_COUNT = 0x17C, OWNER_HAND_REFS = 0x16A, /* s16[] */
};

/* card-map data, map list, scenario files */
enum {
    CMAP_BUFFER = 0x5A38, CMAP_HANDLE = 0x5A3C, CMAP_STATE_A = 0x5A40, CMAP_STATE_B = 0x5A44, CMAP_ARG = 0x5A48,
    MAPLIST_ENTRIES = 0x5C, MAPLIST_COUNT = 0x68, MAPLIST_ENTRY_SIZE = 0x5A18, MAPENT_ID = 4,
    SCEN_NODE = 0x1C,           /* scenario -> its chapter node */
    SCEN_BIN_NAME = 0x10, SCEN_DAT_NAME14 = 0x14, SCEN_DAT_NAME18 = 0x18,   /* node: name pointers */
    CHAP_FLAGS = 4, CHAP_PTR_10 = 0x10, CHAP_PTR_14 = 0x14, CHAP_PTR_18 = 0x18,
    CHAP_REC_OFFSET = 0x2C, CHAP_REC_COUNT = 0x30, CHAP_DATA_OFFSET = 0x34,
    CHREC_SIZE = 4, CHREC_PTR_18 = 0x18, CHREC_PTR_1C = 0x1C, CHREC_PTR_20 = 0x20,
};

/* stack slots (offsets from sp) */
enum {
    STK_SCREEN_X = 8, STK_SCREEN_Y = 0xC,            /* projected position */
    STK_TRIPLE = 8,                                  /* three words from TableA7d38_GetTriple */
    STK_AREA_TABLE = 8,                              /* 18 copied word pairs */
    STK_CONV_HI = 8, STK_CONV_LO = 0xC,              /* fctiw result as a double */
    STK_FILENAME = 8,                                /* map file name buffer */
    STK_POOL_PTR = 8,                         /* gacha pool pointer */
    STK_STEP = 8, STK_STEP_X = 0x10, STK_STEP_Y = 0x14,   /* PushGridSteps step record */
    STK_MAGIC_A = 0x18, STK_MAGIC_A_LO = 0x1C,       /* int-to-double scratch (x) */
    STK_MAGIC_B = 0x20, STK_MAGIC_B_LO = 0x24,       /* int-to-double scratch (y) */
    STK_SAVED_F31 = 0x50, STK_SAVED_PS1_31 = 0x5C,
    STK_CYCLE_MAGIC = 0x10, STK_CYCLE_MAGIC_LO = 0x14, STK_CYCLE_SAVED_F31 = 0x20,
};

/* helper from draft 5 */
static u32 a83_g5_load_model(CPUState* ctx, u32 mode, u32 name) {
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
    if (obj != 0) obj = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, obj, mode, name, 0, 0, 0, 0);
    return obj;
}

/** 80014E28 PSO3_TObjEnemyBase_SpawnElementHitParticle (47 instructions). Unless flag 0x02000000 is set, spawns a hit particle chosen by the element at +0x2E4 (1, 2, 4, 8). */
void port_TObjEnemyBase_SpawnElementHitParticle(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg4;
    ctx->gpr[30] = self;
    /* skip the effect when the enemy has the no-hit-particle flag */
    ctx->gpr[3] = guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, ENEMY_FLAG_NO_HIT_PARTICLE);
    if (ctx->gpr[3] == 0) {
        /* pick the particle id for the enemy's element */
        const s32 element = g_s32(ctx, self + ENEMY_ELEMENT);
        u32 particle = 0;
        if (element == 1) particle = HITFX_ELEM_1;
        else if (element == 2) particle = HITFX_ELEM_2;
        else if (element == 4) particle = HITFX_ELEM_4;
        else if (element == 8) particle = HITFX_ELEM_8;
        if (particle) ctx->gpr[3] = guest_call(ctx, PSO3_Particle_CreateWithArg, arg4, particle, 0x40);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80022A10 PSO3_Scene_GetCurrentSub_Thunk (44 instructions). Copies a scene-sub packet (kind, index, hword, two floats) into the current scene record and resolves its table pointers. */
void port_Scene_GetCurrentSub_Thunk(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = pkt;
    ctx->gpr[3] = G_CAM_OBJ_TABLE; /* lis -0x7fbd; addi 0x4ad8 */
    const u32 rec = g_u32(ctx, G_CAM_OBJ_TABLE + CAMTAB_OBJECT);
    ctx->gpr[31] = rec;
    if (rec) {
        /* copy the packet into the record */
        g_w8(ctx, rec + SCREC_INDEX, g_u8(ctx, pkt + SUBPKT_INDEX));
        g_w8(ctx, rec + SCREC_KIND, g_u8(ctx, pkt + SUBPKT_KIND));
        g_w16(ctx, rec + SCREC_HWORD, g_u16(ctx, pkt + SUBPKT_HWORD));
        set_fpr(ctx, 0, g_f32(ctx, pkt + SUBPKT_F32_A));
        write_f32(ctx, rec + SCREC_F32_A, ctx->fpr[0]);
        set_fpr(ctx, 0, g_f32(ctx, pkt + SUBPKT_F32_B));
        write_f32(ctx, rec + SCREC_F32_B, ctx->fpr[0]);
        /* resolve the record's entry and item pointers through the tables */
        const u32 sub = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
        const u32 sub_table = SCENE_SUB_TABLE;
        const u32 entry_table = g_u32(ctx, sub_table + sub * 8);
        g_w32(ctx, rec + SCREC_ENTRY_PTR, entry_table + (u32)g_u8(ctx, rec + SCREC_KIND) * 8);
        const u32 kind_table = SCENE_KIND_TABLE;
        u32 r3 = g_u32(ctx, kind_table + (u32)g_u8(ctx, pkt) * 8);
        r3 = g_u32(ctx, r3);
        g_w32(ctx, rec + SCREC_ITEM_PTR, g_u32(ctx, r3 + (u32)g_u8(ctx, rec + SCREC_INDEX) * 4));
        ctx->gpr[3] = r3;
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800330AC PSO3_TEffStarLight2D_Ctor (38 instructions). Builds the base object, copies params and position, projects the position to the screen. */
void port_TEffStarLight2D_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pos = ctx->gpr[4], params = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = pos;
    ctx->gpr[29] = self;
    ctx->gpr[31] = params;
    /* base object, then copy the parameters and the position */
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg6, params, arg6);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TEffStarLight2D);
    g_w32(ctx, self, g_u32(ctx, G_VTBL_PTR_TEFFSTARLIGHT2D));
    guest_call(ctx, PSO3_TEffStarLight2D_CopyParams, self + STAR_PARAMS, params);                /* CopyParams */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + STAR_POS, pos);                   /* Vec3_Copy */
    guest_call(ctx, PSO3_Nj_ProjectToScreen_803873A0, 0, self + STAR_POS, sp + STK_SCREEN_X);             /* Nj_ProjectToScreen */
    /* store the projected screen position and keep a copy of it as the origin */
    write_f32(ctx, self + STAR_SCREEN_X, g_f32(ctx, sp + STK_SCREEN_X));
    write_f32(ctx, self + STAR_SCREEN_Y, g_f32(ctx, sp + STK_SCREEN_Y));
    set_fpr(ctx, 0, g_f32(ctx, self + STAR_SCREEN_X));
    write_f32(ctx, self + STAR_ORIGIN_X, g_f32(ctx, self + STAR_SCREEN_X));
    set_fpr(ctx, 0, g_f32(ctx, self + STAR_SCREEN_Y));
    write_f32(ctx, self + STAR_ORIGIN_Y, g_f32(ctx, self + STAR_SCREEN_Y));
    ctx->gpr[3] = self;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8004A534 PSO3_TObjEnemy_InitFromSetEntry (46 instructions). Copies spawn-entry fields (position, rotation, 5 floats, shorts) into the enemy and inits its crypt state. */
void port_TObjEnemy_InitFromSetEntry(CPUState* ctx) {
    const u32 self = ctx->gpr[3], entry = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = entry;
    g_w16(ctx, self + ENEMY_HALF_1C, g_u16(ctx, entry + SETENT_HALF_6));
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + ENEMY_POS, entry + SETENT_POS);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + ENEMY_POS_COPY, self + ENEMY_POS);
    guest_call(ctx, PSO3_Copy12Bytes, self + ENEMY_ROT, entry + SETENT_ROT);
    /* the five float parameters */
    for (u32 i = 0; i < 5; i++) {
        const u32 off = i * 4;
        set_fpr(ctx, 0, g_f32(ctx, entry + off + SETENT_FLOATS));
        write_f32(ctx, self + off + ENEMY_FLOATS, ctx->fpr[0]);
    }
    ctx->gpr[3] = 20;
    g_w32(ctx, self + ENEMY_WORD_368, (u32)(s32)g_s16(ctx, entry + SETENT_SHORT_3C));
    g_w32(ctx, self + ENEMY_WORD_36C, (u32)(s32)g_s16(ctx, entry + SETENT_SHORT_3E));
    g_w16(ctx, self + ENEMY_HALF_28, (u16)g_s16(ctx, entry + SETENT_HALF_8));
    g_w16(ctx, self + ENEMY_HALF_2A, (u16)g_s16(ctx, entry + SETENT_HALF_A));
    g_w16(ctx, self + ENEMY_HALF_2C, (u16)g_s16(ctx, entry + SETENT_HALF_0));
    /* seed the crypt state from the half at +0x1C */
    guest_call(ctx, PSO3_V2Crypt_Init, self + ENEMY_CRYPT, g_u16(ctx, self + ENEMY_HALF_1C) + g_u32(ctx, G_GAME_SESSION_SEED));
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8005F8E0 PSO3_TItemPmtManager_AllocDropTables (34 instructions). Allocates the drop-table objects into small-data globals and resets them. */
void port_TItemPmtManager_AllocDropTables(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 p = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x0001E610u /* lis 2; addi -0x19f0 */);
    p = guest_call(ctx, SDK___construct_new_array, p, PSO3_TItem_DropInfo_Ctor /* lis -0x7ffa; addi -0x2634 */, 0, 0x24, 0xD80);
    g_w32(ctx, SD_DROP_TABLE_5B30, p);
    p = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x48);
    g_w32(ctx, G_DROP_TABLE_PTRS, p);
    p = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x48);
    g_w32(ctx, G_DROP_TABLE_AUX_PTRS, p);
    p = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x40);
    g_w32(ctx, G_DROP_TABLE_BUF_40, p);
    g_w32(ctx, SMALL_DATA(-0x5B20), 0);
    p = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x24);
    g_w32(ctx, G_DROP_TABLE_U16_ARRAY, p);
    guest_call(ctx, PSO3_Bits32_Clear_80019AAC, G_DROP_TABLE_BITS);
    guest_call(ctx, PSO3_TItemPmtManager_ResetDropTables);
    port_frame_leave(ctx, 0x10);
}

/** 800617F0 PSO3_ItemPMT_GetStarValue_Thunk (33 instructions). Fills a star-value table: 16 five-byte entries (star-1, star-1, star, star+1, star+1), then 0x48-0x10 single bytes. */
void port_ItemPMT_GetStarValue_Thunk(CPUState* ctx) {
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 idx = 0;
    u32 dst = g_u32(ctx, G_ITEM_STAR_TABLE);
    ctx->gpr[31] = idx;
    ctx->gpr[30] = dst;
    do {
        const u32 r3 = guest_call(ctx, PSO3_ItemPMT_GetStarValue, idx + PMT_STAR_FIRST_INDEX);
        const u32 star = r3 & 0xFF;
        idx++;
        g_w8(ctx, dst + 0, (u8)(star - 1));
        g_w8(ctx, dst + 1, (u8)(star - 1));
        g_w8(ctx, dst + 2, (u8)r3);
        g_w8(ctx, dst + 3, (u8)(star + 1));
        g_w8(ctx, dst + 4, (u8)(star + 1));
        dst += 5;
        ctx->gpr[30] = dst;
        ctx->gpr[31] = idx;
    } while (idx != PMT_STAR_ROWS_5B);
    while (idx != PMT_STAR_TOTAL) {
        const u32 r3 = guest_call(ctx, PSO3_ItemPMT_GetStarValue, idx + PMT_STAR_FIRST_INDEX);
        g_w8(ctx, dst, (u8)r3);
        dst++;
        idx++;
        ctx->gpr[30] = dst;
        ctx->gpr[31] = idx;
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006BC34 PSO3_TItemLockCountCtrl_Ctor (31 instructions). Allocates and clears a zeroed table of count dwords. */
void port_TItemLockCountCtrl_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4], count = ctx->gpr[5], param6 = ctx->gpr[6], param7 = ctx->gpr[7];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[27] = self;
    ctx->gpr[28] = count;
    ctx->gpr[29] = param6;
    ctx->gpr[30] = param7;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, parent, count, param6, param7);
    const u32 size = count << 2;
    ctx->gpr[31] = size;
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemLockCountCtrl);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TITEMLOCKCOUNTCTRL));
    g_w32(ctx, self + LOCKCNT_COUNT, count);
    const u32 buf = guest_call(ctx, PSO3_OperatorNew_800A5494, size);
    g_w32(ctx, self + LOCKCNT_TABLE, buf);
    g_w32(ctx, self + LOCKCNT_ARG6, param6);
    g_w32(ctx, self + LOCKCNT_ARG7, param7);
    guest_call(ctx, SDK_memset, g_u32(ctx, self + LOCKCNT_TABLE), 0, size);
    ctx->gpr[3] = self;
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80081D34 PSO3_TItemType10_Ctor (30 instructions). Runs the equip-sub ctor, sets the vtable, ORs flag 2 and, when the EE byte is zero, flag 0x20 plus a float and a pointer. Returns self. */
void port_TItemType10_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TItemEquipSub_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, ITEM_TYPE10_VTABLE);
    guest_call(ctx, PSO3_TItem_OrFlags1C0, self, 2);
    if ((guest_call(ctx, PSO3_TItemEquipBase_GetByteEE, self) & 0xFF) == 0) {
        guest_call(ctx, PSO3_TItem_OrFlags1C0, self, 0x20);
        set_fpr(ctx, 0, g_f32(ctx, POOL_F32_10_0));
        g_w32(ctx, self + ITEM_CB_1F8, PSO3_TItemEffLavis_Create); /* lis -0x7ffa; addi 0x4be0 */
        write_f32(ctx, self + ITEM_PARAM_1EC, ctx->fpr[0]);
    }
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80082180 PSO3_TItemTwinRecoilA_Ctor (49 instructions). Builds the equip sub-object, sets vtable and flags, picks slot 0x218 by kind byte. */
void port_TItemTwinRecoilA_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4], data = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = data;
    guest_call(ctx, PSO3_TItemEquipSub_Ctor, self, parent, data);
    g_w32(ctx, self + OBJ_VTABLE, ITEM_TWINRECOILA_VTABLE);
    guest_call(ctx, PSO3_TItem_OrFlags1C0, self, 0x203);
    g_w32(ctx, self + ITEM_CB_1F4, PSO3_Particle_CreateViaThunkB /* lis -0x7ffa; addi 0x48b8 */);
    g_w32(ctx, self + ITEM_SLOT_218, 0xFFFFFFFFu);
    g_w32(ctx, self + ITEM_SLOT_21C, 0);
    g_w32(ctx, self + ITEM_SLOT_220, 0xFFFFFFFFu);
    g_w32(ctx, self + ITEM_SLOT_224, 0);
    const s32 kind = (s32)g_u8(ctx, data + ITEMDATA_KIND);
    if (kind == 5 || kind == 7) g_w32(ctx, self + ITEM_SLOT_218, 2);
    ctx->gpr[3] = 0xFFFFFFFFu;
    if (g_u8(ctx, data + ITEMDATA_KIND) >= 5) guest_call(ctx, PSO3_Object_SetHalf1d4, self, 0xFFFFFFFFu);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80089348 PSO3_TItemDeployWeaponB_Ctor (30 instructions). Base-constructs the item, then sets its vtable, callbacks, and float/zero fields. */
void port_TItemDeployWeaponB_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TItemEquipSub_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, ITEM_DEPLOYWEAPONB_VTABLE);
    set_fpr(ctx, 0, g_f32(ctx, POOL_F32_0_0_ITEM));
    write_f32(ctx, self + ITEM_FIELD_200, ctx->fpr[0]);
    set_fpr(ctx, 0, g_f32(ctx, POOL_F32_15_0));
    ctx->gpr[3] = self;
    g_w32(ctx, self + ITEM_CB_1F4, PSO3_Particle_CreateAndPlaySE /* lis -0x7ffa; addi 0x41a4 */);
    g_w32(ctx, self + ITEM_FIELD_204, 0);
    g_w32(ctx, self + ITEM_CB_1FC, PSO3_Particle_CreateAtFoundTarget /* lis -0x7ffa; addi 0x5b5c */);
    g_w32(ctx, self + ITEM_CB_1F8, PSO3_TItemShootModel_CreateWithParticle2 /* lis -0x7ff9; addi 0x7048 */);
    write_f32(ctx, self + ITEM_PARAM_1EC, ctx->fpr[0]);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8008A01C PSO3_TItemType02_Ctor (39 instructions). Builds a type-02 item on top of the equip-sub constructor: vtable, flag at +0x200, optional flag/half setters. */
void port_TItemType02_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4], data = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = data;
    guest_call(ctx, PSO3_TItemEquipSub_Ctor, self, parent, data);
    g_w32(ctx, self + OBJ_VTABLE, ITEM_TYPE02_VTABLE);
    if (g_u8(ctx, data + ITEMDATA_KIND) == 5 || g_u8(ctx, data + ITEMDATA_BYTE1) == 0x8F) g_w32(ctx, self + ITEM_FIELD_200, 1);
    else g_w32(ctx, self + ITEM_FIELD_200, 0);
    if (g_s32(ctx, self + ITEM_FIELD_200) != 0) guest_call(ctx, PSO3_TItem_OrFlags1C0, self, 0x800);
    if (g_u8(ctx, data + ITEMDATA_KIND) > 5) guest_call(ctx, PSO3_Object_SetHalf1d4, self, 0xFFFFFFFFu);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009D230 PSO3_LockOnCursor_LoadModel (38 instructions). On first use allocates and loads the lock-on cursor bin model and caches its entries 0, 0, 2 in small data. */
void port_LockOnCursor_LoadModel(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (g_u32(ctx, SD_LOCKON_MODEL) == 0) {
        u32 model = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
        ctx->gpr[3] = model;
        if (model) {
            model = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, model, 5, LOCKON_MODEL_NAME, 0, 0, 0, 0);
            ctx->gpr[3] = model;
        }
        g_w32(ctx, SD_LOCKON_MODEL, model);
        if (model) {
            ctx->gpr[3] = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, model, 0);
            g_w32(ctx, SD_LOCKON_ENTRY_A, ctx->gpr[3]);
            ctx->gpr[3] = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, SD_LOCKON_MODEL), 0);
            g_w32(ctx, SD_LOCKON_ENTRY_B, ctx->gpr[3]);
            ctx->gpr[3] = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, SD_LOCKON_MODEL), 2);
            g_w32(ctx, SD_LOCKON_ENTRY_C, ctx->gpr[3]);
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 800BA0E4 PSO3_Area_Lookup_Thunk (31 instructions). Copies a 36-word table to the stack; if the area lookup result is not in the word table, returns table[area], else -1. */
void port_Area_Lookup_Thunk(CPUState* ctx) {
    const u32 area = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0xA0);
    const u32 table_src = AREA_WORD_TABLE; /* lis -0x7fc1; addi -0x38ac (r4 = base - 4, then lwz 4(r4) / lwzu 8(r4)) */
    ctx->gpr[30] = area;
    ctx->gpr[31] = 0xFFFFFFFFu;
    /* copy the 18 word pairs of the area table onto the stack */
    for (u32 i = 0; i < 0x12; i++) {
        g_w32(ctx, sp + STK_AREA_TABLE + 8 * i, g_u32(ctx, table_src + 8 * i));
        g_w32(ctx, sp + STK_AREA_TABLE + 4 + 8 * i, g_u32(ctx, table_src + 8 * i + 4));
    }
    /* when the looked-up value is not in the table, answer table[area] */
    const u32 found = guest_call(ctx, PSO3_Area_Lookup, area);
    if (guest_call(ctx, PSO3_Table_ContainsWord, found) == 0) ctx->gpr[31] = g_u32(ctx, sp + STK_AREA_TABLE + (area << 2));
    ctx->gpr[3] = ctx->gpr[31];
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0xA0);
}

/** 800EAB38 PSO3_TObjPlayer_CopyItemEntry_Thunk2 (34 instructions). For each of count 0x1C-byte entries with flag 8 set, copies it to dest (type 0) and dest+0x1C (type 2). Returns 1. */
void port_TObjPlayer_CopyItemEntry_Thunk2(CPUState* ctx) {
    const s32 count = (s32)ctx->gpr[3];
    u32 ent = ctx->gpr[4];
    const u32 dest = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = (u32)count;
    ctx->gpr[29] = ent;
    ctx->gpr[30] = dest;
    for (s32 i = 0; i < count; i++) {
        ctx->gpr[31] = (u32)i;
        if (g_u32(ctx, ent + ITEMENTRY_FLAGS) & 8) {
            if (g_u8(ctx, ent + ITEMENTRY_TYPE) == 0) guest_call(ctx, PSO3_TObjPlayer_CopyItemEntry, dest, ent);
            if (g_u8(ctx, ent + ITEMENTRY_TYPE) == 2) guest_call(ctx, PSO3_TObjPlayer_CopyItemEntry, dest + ITEMENTRY_SIZE, ent);
        }
        ent += ITEMENTRY_SIZE;
        ctx->gpr[29] = ent;
    }
    ctx->gpr[3] = 1;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8010D2A4 PSO3_TQuestThread_Ctor (33 instructions). Base-constructs, sets vtable, copies the quest record, picks the entry for the index, and marks the object for delete if that entry is -1. */
void port_TQuestThread_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    ctx->gpr[30] = arg4;
    ctx->gpr[31] = arg5;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4, arg5);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TQuestThread);
    g_w32(ctx, self, g_u32(ctx, G_PTR_CLASSNAME_TQUESTTHREAD));
    guest_call(ctx, PSO3_TQuestThread_CopyQuestRecord, self + QUEST_RECORD, arg4 + 0x24);
    const u32 table = g_u32(ctx, self + QUEST_TABLE);
    const u32 entry = g_u32(ctx, table + (arg5 << 2));
    g_w32(ctx, self + QUEST_ENTRY, entry);
    g_w32(ctx, self + QUEST_WORD_190, 0);
    if ((s32)g_u32(ctx, self + QUEST_ENTRY) == -1) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    ctx->gpr[3] = self;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80123544 PSO3_SceneInit_IsAborted_Thunk (38 instructions). Walks 18 table entries (calling a stub per valid one unless the scene init aborted), then updates globals; returns 0 if aborted else 1. */
void port_SceneInit_IsAborted_Thunk(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    for (u32 i = 0; i < 0x12; i++) {
        ctx->gpr[31] = i;
        if (guest_call(ctx, PSO3_TableA7d38_GetTriple, i, sp + STK_TRIPLE) == 1 && (s32)g_u32(ctx, sp + STK_TRIPLE) >= 0) {
            if (guest_call(ctx, PSO3_SceneInit_IsAborted) != 0) {
                ctx->gpr[3] = 0;
                ctx->gpr[31] = saved_r31;
                port_frame_leave(ctx, 0x20);
                return;
            }
            guest_call(ctx, PSO3_Stub_Return0_S, i, g_u32(ctx, sp + STK_TRIPLE), g_u32(ctx, sp + STK_TRIPLE + 4), g_u32(ctx, sp + STK_TRIPLE + 8));
        }
    }
    guest_call(ctx, PSO3_Global_OffsetViewportA, g_u32(ctx, G_SD_SET_ID_COUNTER) & 0xFFFFu);
    g_w32(ctx, G_BATTLE_DEBUG_NAME_INDEX_A, g_u32(ctx, G_SD_SET_SLOT_COUNTER));
    guest_call(ctx, PSO3_Table_Sum18B);
    ctx->gpr[3] = 1;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80124DC8 PSO3_Scene_GetCurrentSubAlt (34 instructions). Searches the current sub-scene's 16-byte record table for the id in *arg3; copies the record via 80124E50 and returns its index, else -1. */
void port_Scene_GetCurrentSubAlt(CPUState* ctx) {
    const u32 key = ctx->gpr[3], dest = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = key;
    ctx->gpr[30] = dest;
    ctx->gpr[31] = 0;
    const u32 sub = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
    const u32 table = g_u32(ctx, SCENE_RECORD_TABLE + (sub << 2));
    u32 rec = table;
    u32 index = 0;
    u32 result = 0xFFFFFFFFu;
    while (table != 0) {
        const s32 id = g_s16(ctx, rec);
        ctx->gpr[3] = (u32)id;
        if (id == -1) break;
        if (id == (s32)g_s16(ctx, key)) {
            ctx->gpr[4] = rec;
            guest_call(ctx, PSO3_Record_CopyS16WordFloatB, dest, rec);
            result = index;
            break;
        }
        rec += SCENEREC_STRIDE;
        index++;
        ctx->gpr[31] = index;
    }
    ctx->gpr[3] = result;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** Group-5 helper: allocate a 0x444-byte model slot and load a named model into it; returns the slot (or 0 if allocation failed). */

/** 80139080 PSO3_SysInit_TechnicModels_Term (33 instructions). Releases the technic textures and frees the model and texture list. */
void port_SysInit_TechnicModels_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Global_Clear5000);
    const u32 texAddr = TECHNIC_TEXLIST;                               /* lis -0x7fba; lwzu -0x67c4 */
    u32 r4 = g_u32(ctx, texAddr);
    if (g_u32(ctx, r4 + 8) != 0) guest_call(ctx, PSO3_Nj_ReleaseTexture_803887F4, texAddr, r4);   /* Nj_ReleaseTexture */
    u32 list = g_u32(ctx, SD_TECHNIC_TEXLIST);
    if (list != 0) {
        r4 = g_u32(ctx, list);
        if (g_u32(ctx, r4 + 8) != 0) guest_call(ctx, PSO3_Nj_ReleaseTexture_803887F4, list, r4);
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, g_u32(ctx, SD_TECHNIC_TEXLIST));
        g_w32(ctx, SD_TECHNIC_TEXLIST, 0);
    }
    const u32 model = g_u32(ctx, SD_TECHNIC_MODEL);
    ctx->gpr[3] = model;
    if (model != 0) guest_call(ctx, PSO3_TBinModel_Release, model, 1);
    g_w32(ctx, SD_TECHNIC_MODEL, 0);
    port_frame_leave(ctx, 0x10);
}

/** 80139104 PSO3_SysInit_TechnicModels_Init (31 instructions). Loads the technic model and the texture lists. */
void port_SysInit_TechnicModels_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 model = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
    if (model != 0) {
        model = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, model, 1, TECHNIC_MODEL_NAME, 0, 0, 0, 0);  /* TBinModel_LoadByName */
    }
    g_w32(ctx, SD_TECHNIC_MODEL, model);
    const u32 tex = guest_call(ctx, PSO3_LoadPvmFileTls, STR_TECHNIC_GVM);  /* LoadPvmFileTls */
    g_w32(ctx, SD_TECHNIC_TEXLIST, tex);
    guest_call(ctx, PSO3_TexList_LoadPvmInto, STR_TECHNIC_PT, TECHNIC_TEXLIST);  /* TexList_LoadPvmInto */
    guest_call(ctx, PSO3_Nj_InitCurrent);
    port_frame_leave(ctx, 0x10);
}

/** 80198740 PSO3_SysInit_BiwaMushiModel_Init (45 instructions). Loads the BiwaMushi model into the small-data slot, choosing the name by battle-stage scene id (12/13). */
void port_SysInit_BiwaMushiModel_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 obj;
    if (guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4) != 0
        && (guest_call(ctx, PSO3_Scene_GetCurrentId_802304C4) == 0xC || guest_call(ctx, PSO3_Scene_GetCurrentId_802304C4) == 0xD)) {
        obj = a83_g5_load_model(ctx, 1, BIWAMUSHI_NAME_BATTLE);
    } else {
        obj = a83_g5_load_model(ctx, 1, BIWAMUSHI_NAME_DEFAULT);
    }
    g_w32(ctx, SD_BIWAMUSHI_MODEL, obj);
    port_frame_leave(ctx, 0x10);
}

/** 801F4050 PSO3_StageComp_SkyScene_CreateScenes (39 instructions). Creates the TScene (and, unless scene id 9, the TSceneSora) and stores them in the small-data globals. */
void port_StageComp_SkyScene_CreateScenes(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 obj;
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_Scene_GetCurrentId_802304C4) == 9) {
        obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x40);
        if (obj) obj = guest_call(ctx, PSO3_TScene_Ctor, obj, g_u32(ctx, self + STAGECOMP_CHILD_B));
        g_w32(ctx, SD_SCENE, obj);
    } else {
        obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xA4);
        if (obj) obj = guest_call(ctx, PSO3_TSceneSora_Ctor, obj, g_u32(ctx, self + STAGECOMP_CHILD_A));
        g_w32(ctx, SD_SCENE_SORA, obj);
        obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x40);
        if (obj) obj = guest_call(ctx, PSO3_TScene_Ctor, obj, g_u32(ctx, self + STAGECOMP_CHILD_B));
        g_w32(ctx, SD_SCENE, obj);
    }
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801F419C PSO3_StageComp_Scene_CreateScenes (41 instructions). Creates the scene objects for the current scene id. */
void port_StageComp_Scene_CreateScenes(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 id = guest_call(ctx, PSO3_Scene_GetCurrentId_802304C4);
    if ((s32)id == 9) {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x40);
        if (obj != 0) obj = guest_call(ctx, PSO3_TScene_Ctor, obj, g_u32(ctx, self + STAGECOMP_CHILD_B));   /* TScene_Ctor */
        g_w32(ctx, SD_SCENE, obj);
        ctx->gpr[3] = obj;
    } else {
        const u32 existing = g_u32(ctx, G_SCENEBASE_INSTANCE_COUNT);
        if (existing == 0) {
            u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xA4);
            if (obj != 0) obj = guest_call(ctx, PSO3_TSceneSora_Ctor, obj, g_u32(ctx, G_SD_TASK_PARENT_5068));  /* TSceneSora_Ctor */
            g_w32(ctx, SD_SCENE_SORA, obj);
            obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x40);
            if (obj != 0) obj = guest_call(ctx, PSO3_TScene_Ctor, obj, g_u32(ctx, G_SD_TASK_PARENT_5068));
            g_w32(ctx, SD_SCENE, obj);
            ctx->gpr[3] = obj;
        } else {
            ctx->gpr[3] = id;
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801F5FD8 PSO3_TCFigureBoma_InitModel (46 instructions). Sets model/motion state, loads node pointers from the model table and stores the node's max reach as a halfword. */
void port_TCFigureBoma_InitModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjMotion_Set_D8, self, BOMA_MOTION_DATA);
    u32 r4 = g_u32(ctx, SD_BOMA_FIGDATA);
    r4 = g_u32(ctx, r4 + FIGDATA_MOTION);
    guest_call(ctx, PSO3_TObjMotion_Set_DC, self, r4);
    g_w16(ctx, self + FIG_MOTION_HALF, 1);
    guest_call(ctx, PSO3_TObjMotion_SetMotionImmediate, self, (u32)(s32)g_s16(ctx, self + FIG_MOTION_HALF));
    guest_call(ctx, PSO3_TObjMotion_Set16_B8, self, (u32)(s32)g_s16(ctx, self + FIG_MOTION_HALF));
    const u32 tbl = BOMA_MODEL_TABLE;
    u32 r3 = g_u32(ctx, tbl + g_u32(ctx, self + FIG_MODEL_INDEX) * 4);
    r3 = g_u32(ctx, r3 + FIGDATA_MODELS);
    g_w32(ctx, self + FIG_NODE_A, g_u32(ctx, r3 + MODELS_NODE_A));
    r3 = g_u32(ctx, tbl + g_u32(ctx, self + FIG_MODEL_INDEX) * 4);
    r3 = g_u32(ctx, r3 + FIGDATA_MODELS);
    g_w32(ctx, self + FIG_NODE_B, g_u32(ctx, r3 + MODELS_NODE_B));
    guest_call(ctx, PSO3_NjNode_MaxReach_8020CA20, g_u32(ctx, self + FIG_NODE_A), 1);
    /* the node's max reach, truncated to an integer, becomes the figure's half-word reach */
    u64 converted;
    if (ppc_fctiw(ctx, ctx->fpr[1], true, &converted)) {
        union {u64 u; double d;} value = {converted}; ctx->fpr[0] = value.d;
    }
    union {double d; u64 u;} bits = {ctx->fpr[0]};
    g_w32(ctx, sp + STK_CONV_HI, (u32)(bits.u >> 32)); g_w32(ctx, sp + STK_CONV_LO, (u32)bits.u);
    g_w16(ctx, self + FIG_REACH, (u16)g_u32(ctx, sp + STK_CONV_LO));
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801F9EFC PSO3_TCFigureDarkGunner_DrawGunModel (36 instructions). Draws the gun model with the matching texture list. */
void port_TCFigureDarkGunner_DrawGunModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* pick the texture list by variant */
    if (guest_call(ctx, PSO3_TCFigureDarkGunner_IsDarkVariant, self) != 0)                      /* IsDarkVariant */
        guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, SD_DG_TEXLIST_DARK));      /* Nj_SetTexList */
    else
        guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, SD_DG_TEXLIST_LIGHT));
    if ((s8)g_u8(ctx, SD_DG_INIT_FLAG) == 0) {
        const double f0 = g_f32(ctx, POOL_F32_1_0);
        set_fpr(ctx, 0, f0);
        g_w8(ctx, SD_DG_INIT_FLAG, 1);
        write_f32(ctx, SD_DG_CACHED_F32, f0);
    }
    /* translate by (0, +y offset, 0) and draw the gun with the environment map */
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);                                     /* Nj_PushMatrix */
    const double f1 = g_f32(ctx, POOL_F32_0_0);
    set_fpr(ctx, 1, f1);
    const double f2 = g_f32(ctx, self + FIG_DG_F32_580);
    const double f0b = g_f32(ctx, self + FIG_DG_F32_178);
    set_fpr(ctx, 0, f0b);
    set_fpr(ctx, 3, f1);
    set_fpr(ctx, 2, (float)(f2 - f0b));
    guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);                                  /* Nj_TranslateM */
    guest_call(ctx, PSO3_Nj_DrawObjectEnvMap_80393ADC, g_u32(ctx, SD_DG_GUN_MODEL));          /* Nj_DrawObjectEnvMap */
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);                                     /* Nj_PopMatrix */
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801FA454 PSO3_TCFigureDarkGunner_InitModel (44 instructions). Sets up the figure's motion/model fields from the global figure data and selects 0x23 or 0x22 by dark variant. */
void port_TCFigureDarkGunner_InitModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjMotion_Set_D8, self, DG_MOTION_DATA);
    guest_call(ctx, PSO3_TObjMotion_Set_DC, self, g_u32(ctx, g_u32(ctx, SD_DARKGUNNER_FIGDATA) + FIGDATA_MOTION));
    g_w16(ctx, self + FIG_MOTION_HALF, 0);
    guest_call(ctx, PSO3_TObjMotion_SetMotionImmediate, self, (u32)g_s16(ctx, self + FIG_MOTION_HALF));
    guest_call(ctx, PSO3_TObjMotion_Set16_B8, self, (u32)g_s16(ctx, self + FIG_MOTION_HALF));
    const u32 dataA = g_u32(ctx, g_u32(ctx, SD_DARKGUNNER_FIGDATA) + FIGDATA_MODELS);
    g_w32(ctx, self + FIG_NODE_A, g_u32(ctx, dataA + MODELS_DG_NODE_A));
    const u32 dataB = g_u32(ctx, g_u32(ctx, SD_DARKGUNNER_FIGDATA) + FIGDATA_MODELS);
    g_w32(ctx, self + FIG_NODE_B, g_u32(ctx, dataB + MODELS_DG_NODE_B));
    if (guest_call(ctx, PSO3_TCFigureDarkGunner_IsDarkVariant, self, dataB)) guest_call(ctx, PSO3_TCFigureCreatureBase_Set_1EC, self, 0x23);
    else guest_call(ctx, PSO3_TCFigureCreatureBase_Set_1EC, self, 0x22);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802096A8 PSO3_TCFigureWolf_InitModel (46 instructions). Sets the motion data, resets motion 0, copies two model fields from the model table and stores the model reach as a half at +0x210. */
void port_TCFigureWolf_InitModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjMotion_Set_D8, self, WOLF_MOTION_DATA);
    guest_call(ctx, PSO3_TObjMotion_Set_DC, self, g_u32(ctx, g_u32(ctx, SD_WOLF_FIGDATA) + FIGDATA_MOTION));
    g_w16(ctx, self + FIG_MOTION_HALF, 0);
    guest_call(ctx, PSO3_TObjMotion_SetMotionImmediate, self, (u32)(s32)g_s16(ctx, self + FIG_MOTION_HALF));
    guest_call(ctx, PSO3_TObjMotion_Set16_B8, self, (u32)(s32)g_s16(ctx, self + FIG_MOTION_HALF));
    const u32 table = WOLF_MODEL_TABLE;
    u32 entry = g_u32(ctx, table + (g_u32(ctx, self + FIG_MODEL_INDEX) << 2));
    g_w32(ctx, self + FIG_NODE_A, g_u32(ctx, g_u32(ctx, entry + FIGDATA_MODELS) + MODELS_NODE_A));
    entry = g_u32(ctx, table + (g_u32(ctx, self + FIG_MODEL_INDEX) << 2));
    g_w32(ctx, self + FIG_NODE_B, g_u32(ctx, g_u32(ctx, entry + FIGDATA_MODELS) + MODELS_NODE_B));
    guest_call(ctx, PSO3_NjNode_MaxReach_8020CA20, g_u32(ctx, self + FIG_NODE_A), 1);
    u64 converted;
    if (ppc_fctiw(ctx, ctx->fpr[1], true, &converted)) {
        union {u64 u; double d;} value = {converted}; ctx->fpr[0] = value.d;
    }
    union {double d; u64 u;} bits = {ctx->fpr[0]};
    g_w32(ctx, sp + STK_CONV_HI, (u32)(bits.u >> 32)); g_w32(ctx, sp + STK_CONV_LO, (u32)bits.u);
    g_w16(ctx, self + FIG_REACH, g_u32(ctx, sp + STK_CONV_LO));
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80209EE4 PSO3_CFigure_FindTeammate (48 instructions). Returns the index of the first other active player on the same team, or -1. */
void port_CFigure_FindTeammate(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 result = 0xFFFFFFFFu;
    const u32 slot = guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC, self, 0xFFFFFFFFu); /* GetCardSlotObj */
    const u32 sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, slot);               /* CardSlot_GetSubD8 */
    const s32 mine = (s8)g_u8(ctx, sub);
    ctx->gpr[30] = (u32)mine;
    const u32 myObj = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, (u32)mine);        /* Battle_GetPlayerObj */
    ctx->gpr[29] = myObj;
    if (myObj != 0) {
        for (s32 i = 0; i < 4; i++) {
            ctx->gpr[28] = (u32)i;
            const u32 other = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, (u32)i);
            ctx->gpr[27] = other;
            const u32 active = guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, (u32)i);  /* Battle_IsPlayerActive */
            if (active == 0) continue;
            if (other == 0) continue;
            if (i == mine) continue;
            const u32 my_team = guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, myObj, 0xFFFFFFFFu);   /* Battle_GetPlayerTeam */
            ctx->gpr[31] = my_team;
            const u32 other_team = guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, other, 0xFFFFFFFFu);
            if ((s32)other_team == (s32)my_team) { result = (u32)i; ctx->gpr[3] = result; break; }
        }
        if (result == 0xFFFFFFFFu) ctx->gpr[3] = result;
    } else {
        ctx->gpr[3] = result;
    }
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8020A45C PSO3_TCFigureCreatureBase_OwnerHasCardInHand (41 instructions). Returns 1 when the owner's hand holds the given card id (or any card when the id is -1), else 0. */
void port_TCFigureCreatureBase_OwnerHasCardInHand(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = arg4;
    u32 r3 = guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC, self, 0xFFFFFFFFu);
    r3 = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, r3);
    r3 = guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, r3);
    ctx->gpr[3] = r3;
    ctx->gpr[29] = r3;
    u32 result = 0;
    if (r3 && (s32)g_u32(ctx, r3 + OWNER_ACTIVE_COUNT) > 0) {
        const s32 wanted = (s16)arg4;
        ctx->gpr[30] = (u32)wanted;
        ctx->gpr[28] = 0;
        ctx->gpr[31] = 0;
        while ((s32)ctx->gpr[28] < (s32)g_u32(ctx, r3 + OWNER_HAND_COUNT)) {
            const u32 ref = (u32)(s32)g_s16(ctx, r3 + ctx->gpr[31] + OWNER_HAND_REFS);
            ctx->gpr[3] = guest_call(ctx, PSO3_CardRef_ToCardId_801E9C00, ref);
            const s32 hand_card = (s16)ctx->gpr[3];
            if (hand_card != -1 && (wanted == hand_card || wanted == -1)) { result = 1; break; }
            ctx->gpr[28]++;
            ctx->gpr[31] += 2;
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80210520 PSO3_TCFigureCreatureBase_MovePath_PushGridSteps (51 instructions). For each of count (x,y) int pairs builds a step record on the stack (flag word, two floats) and pushes it. */
void port_TCFigureCreatureBase_MovePath_PushGridSteps(CPUState* ctx) {
    const u32 self = ctx->gpr[3], count = ctx->gpr[5], flag = ctx->gpr[7];
    u32 pairs = ctx->gpr[4];
    const u32 saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f31 = ctx->fpr[31], saved_ps1_31 = ctx->ps1[31];
    (void)saved_f31; (void)saved_ps1_31;
    const u32 sp = port_frame_enter(ctx, 0x60);
    port_save_fpr(ctx, sp + STK_SAVED_F31, 31);
    ctx->gpr[25] = self; ctx->gpr[26] = pairs; ctx->gpr[27] = count; ctx->gpr[28] = flag;
    ctx->gpr[29] = 0; ctx->gpr[30] = 0x20000000u; ctx->gpr[31] = 0x43300000u;
    ctx->gpr[6] = 0x80420000u /* lis -0x7fbe */;
    ctx->fpr[31] = read_f64(ctx, G_GAME_MAGIC_S32_G /* lis -0x7fbe; lfd -0x6da0 */);
    for (u32 i = 0; (s32)i < (s32)count; i++, pairs += 8) {
        ctx->gpr[29] = i; ctx->gpr[26] = pairs;
        guest_call(ctx, PSO3_Struct_ClearAndInitFloats2, sp + STK_STEP);
        g_w32(ctx, sp + STK_MAGIC_A, 0x43300000u);
        g_w32(ctx, sp + STK_MAGIC_B, 0x43300000u);
        g_w32(ctx, sp + STK_STEP, (flag ? 0x20000000u : 0u) | 1);
        g_w32(ctx, sp + STK_MAGIC_A_LO, g_u32(ctx, pairs) ^ 0x80000000u);
        set_fpr(ctx, 0, (float)(read_f64(ctx, sp + STK_MAGIC_A) - ctx->fpr[31]));
        write_f32(ctx, sp + STK_STEP_X, ctx->fpr[0]);
        g_w32(ctx, sp + STK_MAGIC_B_LO, g_u32(ctx, pairs + 4) ^ 0x80000000u);
        set_fpr(ctx, 0, (float)(read_f64(ctx, sp + STK_MAGIC_B) - ctx->fpr[31]));
        write_f32(ctx, sp + STK_STEP_Y, ctx->fpr[0]);
        guest_call(ctx, PSO3_TCFigureCreatureBase_MovePath_Push, self, sp + STK_STEP);
    }
    ctx->ps1[31] = g_f32(ctx, sp + STK_SAVED_PS1_31);
    ctx->fpr[31] = read_f64(ctx, sp + STK_SAVED_F31);
    ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x60);
}

/** 80225F10 PSO3_psoLoadTexturePvmFile_Thunk (35 instructions). For each 8-byte entry (file, list) up to a zero list: loads the PVM file if set, then matches every item of every list in the pointer-list table. */
void port_psoLoadTexturePvmFile_Thunk(CPUState* ctx) {
    const u32 entries = ctx->gpr[3], list_table = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = entries;
    ctx->gpr[29] = list_table;
    ctx->gpr[4] = g_u32(ctx, ctx->gpr[28] + 4);
    while (ctx->gpr[4] != 0) {
        ctx->gpr[3] = g_u32(ctx, ctx->gpr[28]);
        if (ctx->gpr[3] != 0) ctx->gpr[3] = guest_call(ctx, PSO3_psoLoadTexturePvmFile, ctx->gpr[3], ctx->gpr[4]);
        ctx->gpr[31] = ctx->gpr[29];
        while (g_u32(ctx, ctx->gpr[31]) != 0) {
            ctx->gpr[30] = g_u32(ctx, ctx->gpr[31]);
            ctx->gpr[31] += 4;
            while (g_u32(ctx, ctx->gpr[30]) != 0) {
                ctx->gpr[3] = g_u32(ctx, ctx->gpr[30]);
                ctx->gpr[30] += 4;
                ctx->gpr[4] = g_u32(ctx, ctx->gpr[28] + 4);
                ctx->gpr[3] = guest_call(ctx, PSO3_List_MatchAndCopyFields, ctx->gpr[3], ctx->gpr[4]);
            }
        }
        ctx->gpr[28] += 8;
        ctx->gpr[4] = g_u32(ctx, ctx->gpr[28] + 4);
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8023603C PSO3_Deck_MakeCardHandle_Thunk (32 instructions). For each card index below the deck count, stores its handle and an 8-byte slot record; then sets two flags. */
void port_Deck_MakeCardHandle_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 handle_off = 0, slot_off = 0, idx = 0;
    ctx->gpr[27] = self;
    ctx->gpr[30] = 0;
    ctx->gpr[28] = 0;
    ctx->gpr[29] = 0;
    ctx->gpr[31] = 0;
    while ((s32)idx < (s32)g_u32(ctx, self + DECK_SLOT_COUNT)) {
        const u32 handle = guest_call(ctx, PSO3_Deck_MakeCardHandle, self, idx);
        const u32 slot = self + slot_off;
        g_w16(ctx, self + handle_off + DECK_ORDER, handle);
        slot_off += 8; handle_off += 2;
        ctx->gpr[31] = slot_off; ctx->gpr[30] = handle_off;
        g_w16(ctx, slot + DECK_SLOT_INDEX, idx);
        idx++;
        ctx->gpr[28] = idx;
        g_w32(ctx, slot + DECK_SLOT_STATE, 0);
    }
    g_w32(ctx, self + DECK_SLOT_STATE, 1);
    g_w32(ctx, self + DECK_NEXT_POS, 1);
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8023AA74 PSO3_Dice_ApplyAssistModifiers (50 instructions). Walks the assist-effect list and adjusts the halfword at arg4: code 1 halves (rounded), 2 adds 1, 3 sets 5, 0x49 sets 6. */
void port_Dice_ApplyAssistModifiers(CPUState* ctx) {
    const u32 self = ctx->gpr[3], out = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    ctx->gpr[29] = out;
    u32 r3 = guest_call(ctx, PSO3_AssistList_Rebuild_802695A4, g_u32(ctx, g_u32(ctx, self + CTRL_SERVER) + SERVER_ASSISTS), (u32)(s32)g_s16(ctx, self + PLAYER_NO));
    const s32 total = (s32)r3;
    ctx->gpr[31] = r3;
    for (s32 i = 0; i < total; i++) {
        ctx->gpr[30] = (u32)i;
        const s32 code = (s32)guest_call(ctx, PSO3_AssistList_GetEffectCodeAt_8026925C, g_u32(ctx, g_u32(ctx, self + CTRL_SERVER) + SERVER_ASSISTS), (u32)i);
        r3 = (u32)code;
        if (code == 3) {
            g_w16(ctx, out, 5);
        } else if (code == 1) {
            s32 value = g_s16(ctx, out);
            r3 = (u32)value;
            s32 x = value + 1;
            s32 half = (x >> 1) + ((x < 0 && (x & 1)) ? 1 : 0);
            g_w16(ctx, out, (u16)half);
        } else if (code == 2) {
            s32 value = g_s16(ctx, out);
            r3 = (u32)value;
            g_w16(ctx, out, (u16)(value + 1));
        } else if (code == 0x49) {
            g_w16(ctx, out, 6);
        }
    }
    ctx->gpr[3] = r3;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8023B5D0 PSO3_Card_SwapStatusPairs (49 instructions). For each of 5 rows x 2 pairs, when the pair equals the byte pair at +0x54/+0x55 of arg, sets flag 0x10 for the other pair of the row. */
void port_Card_SwapStatusPairs(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r26 = ctx->gpr[26];
    const u32 saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = arg4;
    ctx->gpr[28] = self;
    if (arg4 != 0) {
        ctx->gpr[31] = 0;
        ctx->gpr[27] = 0;
        do {
            ctx->gpr[30] = 0;
            ctx->gpr[26] = 0;
            do {
                const u32 base = g_u32(ctx, self + CTRL_SERVER);
                ctx->gpr[3] = base;
                const s32 want0 = g_s8(ctx, arg4 + PAIRARG_A);
                const u32 row = ctx->gpr[27] + base;
                const u32 pair = row + ctx->gpr[26];
                ctx->gpr[3] = (u32)(s32)g_s8(ctx, pair + SERVER_PAIR_TABLE);
                if ((s32)ctx->gpr[3] == want0) {
                    ctx->gpr[3] = (u32)(s32)g_s8(ctx, pair + SERVER_PAIR_TABLE + 1);
                    const s32 want1 = g_s8(ctx, arg4 + PAIRARG_B);
                    if ((s32)ctx->gpr[3] == want1) {
                        const u32 other = row + ((1u - ctx->gpr[30]) << 1);
                        const u32 status = g_u32(ctx, self + CTRL_STATUS) + STATUSHOLDER_BLOCK;
                        const u32 a = (u32)(s32)g_s8(ctx, other + SERVER_PAIR_TABLE);
                        const u32 b = (u32)(s32)g_s8(ctx, other + SERVER_PAIR_TABLE + 1);
                        ctx->gpr[3] = guest_call(ctx, PSO3_CardStatus_SetFlag10, status, a, b);
                    }
                }
                ctx->gpr[30]++;
                ctx->gpr[26] += 2;
            } while ((s32)ctx->gpr[30] < 2);
            ctx->gpr[31]++;
            ctx->gpr[27] += 4;
        } while ((s32)ctx->gpr[31] < 5);
    }
    ctx->gpr[26] = saved_r26;
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8023BB18 PSO3_CardList6_Compact (28 instructions). Packs the non-(-1) halfwords of the 6-entry list at +0x62 to the front and fills the rest with -1. */
void port_CardList6_Compact(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 count = 0;
    u32 dest = 0, src = 0;
    for (u32 n = 0; n < 6; n++, src += 2) {
        const s32 card = g_s16(ctx, self + SESSION_HAND + src);
        if (card != -1) {
            g_w16(ctx, self + SESSION_HAND + dest, (u16)card);
            dest += 2;
            count++;
        }
    }
    if ((s32)count >= 6) return;
    for (u32 n = count; n < 6; n++) g_w16(ctx, self + SESSION_HAND + n * 2, 0xFFFF);
}

/** 80240BA0 PSO3_Battle_ComputeStoryCharacterPower (43 instructions). For each of 4 player slots on the current team, computes attack power of the story character and its 8 cards. */
void port_Battle_ComputeStoryCharacterPower(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[27] = self;
    for (u32 i = 0; i < 4; i++) {
        const u32 off = i * 4 + BATTLE_PLAYER_OBJS;
        ctx->gpr[29] = i;
        ctx->gpr[31] = i * 4;
        ctx->gpr[30] = off;
        u32 obj = g_u32(ctx, self + off);
        ctx->gpr[3] = obj;
        if (obj != 0) {
            const u32 team = guest_call(ctx, PSO3_Session_GetTeamIndex_80239FEC, obj);       /* Session_GetTeamIndex */
            ctx->gpr[3] = team;
            if ((s32)g_u32(ctx, self + BATTLE_CUR_TEAM) == (s32)team) {
                const u32 chr = guest_call(ctx, PSO3_Session_GetStoryCharacter_8023C03C, g_u32(ctx, self + off));   /* Session_GetStoryCharacter */
                ctx->gpr[3] = chr;
                if (chr != 0) guest_call(ctx, PSO3_Card_ComputeAttackPower_80236EE8, chr, 1, 0);  /* Card_ComputeAttackPower */
                for (s32 k = 0; k < 8; k++) {
                    ctx->gpr[28] = (u32)k;
                    const u32 card = guest_call(ctx, PSO3_Session_GetCardAt_8023C014, g_u32(ctx, self + off), (u32)k);   /* Session_GetCardAt */
                    ctx->gpr[3] = card;
                    if (card != 0) guest_call(ctx, PSO3_Card_ComputeAttackPower_80236EE8, card, 1, 0);
                }
            }
        }
    }
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80252E08 PSO3_Creature_CheckSlotFlag (30 instructions). Returns 1 when slot arg has no table entry and its object's sub-object passes the 0x6B check, else 0. */
void port_Creature_CheckSlotFlag(CPUState* ctx) {
    const u32 slot = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = slot;
    u32 result = 0;
    if (guest_call(ctx, PSO3_Table_GetEntry20, slot) == 0) {
        const u32 tbl = G_AI_PLAYER_TABLE; /* lis -0x7fb1; addi -0x64f8 */
        u32 obj = g_u32(ctx, tbl + slot * 4);
        ctx->gpr[3] = obj;
        if (obj) {
            const u32 sub = g_u32(ctx, obj + AIPLAYER_SUB);
            ctx->gpr[3] = sub;
            if (sub) {
                if (guest_call(ctx, PSO3_Object_Check6B, sub) != 0) result = 1;
            }
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80285920 PSO3_TCardMapData_LoadForScene (38 instructions). Builds the map filename, releases old buffers, allocates a buffer for the file size and registers the file. Returns 1 when registered. */
void port_TCardMapData_LoadForScene(CPUState* ctx) {
    const u32 self = ctx->gpr[3], scene = ctx->gpr[4], arg = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = arg;
    ctx->gpr[30] = self;
    guest_call(ctx, PSO3_MapData_BuildFilename, self, sp + STK_FILENAME, 0x20, scene);
    guest_call(ctx, PSO3_TCardMapData_ReleaseBuffers, self);
    const u32 size = guest_call(ctx, PSO3_File_GetSize_8004D4B4, sp + STK_FILENAME);
    if ((s32)size <= 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 buf = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, size); /* arg unchanged: r3 = file size */
        g_w32(ctx, self + CMAP_BUFFER, buf);
        g_w32(ctx, self + CMAP_STATE_B, 0);
        g_w32(ctx, self + CMAP_STATE_A, 0);
        guest_call(ctx, PSO3_ADXF_RegisterFile_8004DAD4, sp + STK_FILENAME, g_u32(ctx, self + CMAP_BUFFER), self + CMAP_STATE_A, self + CMAP_HANDLE);
        g_w32(ctx, self + CMAP_ARG, arg);
        ctx->gpr[3] = g_u32(ctx, self + CMAP_HANDLE) != 0 ? 1 : 0;
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 802B89A4 PSO3_Menu_MapIndex19 (44 instructions). Maps an index 0..18 to a map number through the jump-table order (10 and 16 give 0). */
void port_Menu_MapIndex19(CPUState* ctx) {
    static const u8 map_by_index[19] = {7, 0xE, 4, 0xD, 0xA, 1, 9, 3, 0x13, 8, 0, 6, 0xC, 0x10, 0x12, 0xF, 0, 0x11, 5};
    const u32 index = ctx->gpr[3];
    ctx->gpr[5] = index > 0x12 ? 0 : map_by_index[index];
    ctx->gpr[3] = ctx->gpr[5];
}

/** 802BC2BC PSO3_TMapListLoader_IsDownloadDone_Thunk (30 instructions). If the download is done, returns the entry (stride 0x5A18) whose id at +4 equals arg, else 0. */
void port_TMapListLoader_IsDownloadDone_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], key = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = key;
    u32 found = 0;
    if (guest_call(ctx, PSO3_TMapListLoader_IsDownloadDone, self, key) != 0) {               /* IsDownloadDone */
        const u32 count = g_u32(ctx, self + MAPLIST_COUNT);
        u32 off = 0;
        if ((s32)count > 0) {
            for (u32 k = 0; k < count; k++) {
                const u32 entry = g_u32(ctx, self + MAPLIST_ENTRIES) + off;
                if ((s32)key == (s32)g_u32(ctx, entry + MAPENT_ID)) { found = entry; break; }
                off += MAPLIST_ENTRY_SIZE;
            }
        }
    }
    ctx->gpr[3] = found;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802CC340 PSO3_Scenario_BuildDatPath18 (33 instructions). Formats "%s\%s%s" (dir name, scenario field +0x18, ".dat") into the shared path buffer 0x804F5E80 and returns it, or 0 when a link is null. */
void port_Scenario_BuildDatPath18(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 node = g_u32(ctx, self + SCEN_NODE);
    if (!node) { ctx->gpr[3] = 0; port_frame_leave(ctx, 0x10); return; }
    const u32 name = g_u32(ctx, node + SCEN_DAT_NAME18);
    ctx->gpr[31] = name;
    if (!name) { ctx->gpr[3] = 0; ctx->gpr[31] = saved_r31; port_frame_leave(ctx, 0x10); return; }
    const u32 dir = guest_call(ctx, PSO3_Scenario_GetDirName, node);
    guest_call(ctx, SDK_sprintf, SCENARIO_PATH_BUF, STR_FMT_DIR_NAME_EXT, dir, name, STR_EXT_DAT);
    ctx->gpr[3] = SCENARIO_PATH_BUF;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802CC3C4 PSO3_Scenario_BuildDatPath14 (33 instructions). Formats "<dir>/<name>" style path via sprintf into a static buffer and returns the buffer, or 0 when the scenario/name is missing. */
void port_Scenario_BuildDatPath14(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 scen = g_u32(ctx, self + SCEN_NODE);
    ctx->gpr[3] = scen;
    if (scen == 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 name = g_u32(ctx, scen + SCEN_DAT_NAME14);
        ctx->gpr[31] = name;
        if (name == 0) {
            ctx->gpr[3] = 0;
        } else {
            const u32 dir = guest_call(ctx, PSO3_Scenario_GetDirName, scen);
            const u32 buf = SCENARIO_PATH_BUF;
            const u32 fmt = STR_FMT_DIR_NAME_EXT;
            const u32 str = STR_EXT_DAT;
            ctx->cr &= ~0x02000000u;   /* crclr cr1eq: no float varargs */
            guest_call(ctx, SDK_sprintf, buf, fmt, dir, name, str);
            ctx->gpr[3] = SCENARIO_PATH_BUF;
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802CC448 PSO3_Scenario_BuildLangBinPath (37 instructions). Formats "%s\%s%s%s" (dir name, scenario field +0x10, language suffix, ".bin") into the shared path buffer and returns it, or 0 when a link is null. */
void port_Scenario_BuildLangBinPath(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 node = g_u32(ctx, self + SCEN_NODE);
    if (!node) { ctx->gpr[3] = 0; port_frame_leave(ctx, 0x10); return; }
    const u32 name = g_u32(ctx, node + SCEN_BIN_NAME);
    ctx->gpr[31] = name;
    if (!name) { ctx->gpr[3] = 0; ctx->gpr[31] = saved_r31; port_frame_leave(ctx, 0x10); return; }
    const u32 dir = guest_call(ctx, PSO3_Scenario_GetDirName, node);
    ctx->gpr[30] = dir;
    const u32 suffix = guest_call(ctx, PSO3_Lang_GetFileSuffix, 5);
    guest_call(ctx, SDK_sprintf, SCENARIO_PATH_BUF, STR_FMT_DIR_NAME_LANG_EXT, dir, name, suffix, STR_EXT_BIN);
    ctx->gpr[3] = SCENARIO_PATH_BUF;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802CC550 PSO3_ScenarioChapter_Relocate (41 instructions). If the chapter header is flagged, rebases its three header pointers and the pointers of every record by the data offset. */
void port_ScenarioChapter_Relocate(CPUState* ctx) {
    const u32 hdr = g_u32(ctx, ctx->gpr[3] + SCEN_NODE);
    if ((g_u32(ctx, hdr + CHAP_FLAGS) & 1) == 0) return;
    const u32 base = hdr + g_u32(ctx, hdr + CHAP_DATA_OFFSET);
    ctx->gpr[3] = base;
    g_w32(ctx, hdr + CHAP_PTR_10, g_u32(ctx, hdr + CHAP_PTR_10) + base);
    g_w32(ctx, hdr + CHAP_PTR_14, g_u32(ctx, hdr + CHAP_PTR_14) + base);
    g_w32(ctx, hdr + CHAP_PTR_18, g_u32(ctx, hdr + CHAP_PTR_18) + base);
    u32 rec = hdr + g_u32(ctx, hdr + CHAP_REC_OFFSET);
    for (s32 i = 0; i < (s32)g_u32(ctx, hdr + CHAP_REC_COUNT); i++) {
        u32 ptr = g_u32(ctx, rec + CHREC_PTR_18);
        if (ptr != 0) g_w32(ctx, rec + CHREC_PTR_18, ptr + base);
        ptr = g_u32(ctx, rec + CHREC_PTR_1C);
        if (ptr != 0) g_w32(ctx, rec + CHREC_PTR_1C, ptr + base);
        ptr = g_u32(ctx, rec + CHREC_PTR_20);
        if (ptr != 0) g_w32(ctx, rec + CHREC_PTR_20, ptr + base);
        rec += g_u32(ctx, rec + CHREC_SIZE);
    }
}

/** 802CE7A4 PSO3_TCFigureEffectRBoss_Dtor (33 instructions). Resets the vtable, decrements the global counter if the +0x40 flag is set, deletes the buffer at +0x38, runs the base dtor, frees the object when the delete flag is positive. */
void port_TCFigureEffectRBoss_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCFigureEffectRBoss);
        if (g_u32(ctx, self + RBOSS_COUNTED) != 0) g_w32(ctx, SD_RBOSS_COUNT, g_u32(ctx, SD_RBOSS_COUNT) - 1);
        const u32 buffer = g_u32(ctx, self + RBOSS_BUFFER);
        ctx->gpr[3] = buffer;
        if (buffer != 0) guest_call(ctx, PSO3_OperatorDelete_800A546C, buffer);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802E1620 PSO3_TCFigureDBoss_LoadModels (31 instructions). Lazily loads the DBoss model into its small-data slot and returns whether bit 10 of its flag word is set. */
void port_TCFigureDBoss_LoadModels(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (g_u32(ctx, SD_DBOSS_MODEL) == 0) {
        const u32 obj = a83_g5_load_model(ctx, 2, DBOSS_MODEL_NAME);
        g_w32(ctx, SD_DBOSS_MODEL, obj);
    }
    ctx->gpr[3] = guest_call(ctx, PSO3_Word0_TestBit10_8001B67C, g_u32(ctx, SD_DBOSS_MODEL)) != 0 ? 1 : 0;
    port_frame_leave(ctx, 0x10);
}

/** 802E2828 PSO3_StageComp_SEProp_GetCyclePhase (29 instructions). Returns (float)(trunc(f1) % 0x834) + the result of 0x803845C8(f1). */
void port_StageComp_SEProp_GetCyclePhase(CPUState* ctx) {
    const f64 arg1 = ctx->fpr[1];
    const f64 saved_f31 = ctx->fpr[31], saved_ps1_31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    port_save_fpr(ctx, sp + STK_CYCLE_SAVED_F31, 31);
    u64 converted;
    if (ppc_fctiw(ctx, ctx->fpr[1], true, &converted)) {
        union { u64 u; double d; } value = { converted };
        ctx->fpr[0] = value.d;
    }
    ctx->fpr[2] = read_f64(ctx, G_INT_TO_DOUBLE_BIAS_B /* lis -0x7fbd; lfd -0x5470 */);
    ctx->gpr[3] = 0x80430000u;
    ctx->gpr[0] = 0x43300000u;
    ctx->gpr[4] = 0x834;
    g_w32(ctx, sp + STK_CYCLE_MAGIC, 0x43300000u);
    union { double d; u64 u; } bits = { ctx->fpr[0] };
    g_w32(ctx, sp + STK_CONV_HI, (u32)(bits.u >> 32));
    g_w32(ctx, sp + STK_CONV_LO, (u32)bits.u);
    const s32 value = (s32)g_u32(ctx, sp + STK_CONV_LO);
    ctx->gpr[3] = (u32)value;
    const s32 quotient = port_div(value, 0x834);
    const u32 remainder = (u32)value - (u32)quotient * 0x834u;
    ctx->gpr[0] = remainder ^ 0x80000000u;
    g_w32(ctx, sp + STK_CYCLE_MAGIC_LO, ctx->gpr[0]);
    ctx->fpr[0] = read_f64(ctx, sp + STK_CYCLE_MAGIC);
    set_fpr(ctx, 31, (float)(ctx->fpr[0] - ctx->fpr[2]));
    ctx->fpr[1] = arg1;
    guest_call(ctx, 0x803845C8u);
    set_fpr(ctx, 31, (float)(ctx->fpr[31] + ctx->fpr[1]));
    ctx->fpr[1] = ctx->fpr[31];
    ctx->fpr[31] = saved_f31;
    {   /* psq_l qr0: both lanes as singles; lfd then overwrites lane 0 only */
        union { float f; u32 u; } s = { (float)saved_ps1_31 };
        if ((s.u & 0x7F800000u) == 0 && (s.u & 0x007FFFFFu) != 0) s.u = 0;
        ctx->ps1[31] = s.f;
    }
    port_frame_leave(ctx, 0x30);
}

/** 802ED368 PSO3_TPlayerMotionCtrlB_GetMotionSet (29 instructions). Returns table[classGroup][motion] when both indices are valid, else 0. */
void port_TPlayerMotionCtrlB_GetMotionSet(CPUState* ctx) {
    const u32 group = ctx->gpr[4], motion = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = group;
    ctx->gpr[31] = motion;
    if (guest_call(ctx, PSO3_PlyMotion_IsClassGroupValid, group) == 0) {
        ctx->gpr[3] = 0;
    } else if (guest_call(ctx, PSO3_CheckAtLeast19, motion) == 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 row = g_u32(ctx, MOTION_SET_TABLE + (group << 2));
        ctx->gpr[3] = g_u32(ctx, row + (motion << 2));
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802F1D44 PSO3_AITalk_SetProfileForSpeaker (42 instructions). When the AI-talk object exists and speaker id is 0..0x29, calls SetProfile with a mode chosen by the CPU group index. */
void port_AITalk_SetProfileForSpeaker(CPUState* ctx) {
    const u32 speaker = ctx->gpr[3], id = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = speaker;
    ctx->gpr[31] = id;
    if (g_u32(ctx, SD_AITALK_OBJ) != 0 && (s32)id >= 0 && (s32)id < 0x2A) {
        const u32 grp = guest_call(ctx, PSO3_Map_CpuGroupIndex, (u32)(s32)(s16)speaker);
        if ((s32)grp < 0) {
            guest_call(ctx, PSO3_AITalk_SetProfile, g_u32(ctx, SD_AITALK_OBJ), speaker, 0, id);
        } else if (g_u32(ctx, G_AITALK_SCENARIO_DATA) != 0) {
            guest_call(ctx, PSO3_AITalk_SetProfile, g_u32(ctx, SD_AITALK_OBJ), speaker, 1, grp);
        } else {
            guest_call(ctx, PSO3_AITalk_SetProfile, g_u32(ctx, SD_AITALK_OBJ), speaker, 0, id);
        }
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802F52F0 PSO3_TObjNpcHeroAide_GetModelAux (31 instructions). Clamps the index (flag at r13-0x4408 selects the mapping) and returns the aux entry of the bin model at r13-0x3b78. */
void port_TObjNpcHeroAide_GetModelAux(CPUState* ctx) {
    s32 index = (s32)ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (g_s32(ctx, G_STORY_SIDE_WORD) == 0) {
        if (index >= 3) index = 2;
        else if (index == 0) index = 0;
        else if (index > 0) index = 1;
        else index = 2;
    } else {
        if (index < 0) index = 0;
        if (index >= 3) index = 0;
    }
    ctx->gpr[4] = (u32)index;
    guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, SD_HEROAIDE_MODEL), (u32)index);
    port_frame_leave(ctx, 0x10);
}

/** 8030FB54 PSO3_TCShopGachaSequence_BuildGachaPool (49 instructions). Picks a pool table by mode (0..3) and fills 16 shorts at arg3 with NextEligiblePoolCard results for rating+1. */
void port_TCShopGachaSequence_BuildGachaPool(CPUState* ctx) {
    u32 out = ctx->gpr[3];
    const s32 mode = (s32)ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = out;
    ctx->gpr[30] = (u32)mode;
    ctx->gpr[31] = GACHA_POOL_BASE;
    guest_call(ctx, PSO3_GetBattleStats, g_u32(ctx, G_GAME_HUD_SEAT));
    u32 pool = 0;
    if (mode == 0) pool = GACHA_POOL_BASE + GACHA_POOL_MODE0;
    else if (mode == 1) pool = GACHA_POOL_BASE + GACHA_POOL_MODE1;
    else if (mode == 2) pool = GACHA_POOL_BASE + GACHA_POOL_MODE2;
    else if (mode == 3) pool = GACHA_POOL_BASE + GACHA_POOL_MODE3;
    if (pool != 0) {
        g_w32(ctx, sp + STK_POOL_PTR, pool);
        const u32 rating = guest_call(ctx, PSO3_WinRating_Get_Thunk) + 1;
        ctx->gpr[30] = rating;
        for (u32 i = 0; i < 0x10; i++) {
            ctx->gpr[31] = i;
            const u32 card = guest_call(ctx, PSO3_TCShopGachaSequence_NextEligiblePoolCard, sp + STK_POOL_PTR, rating);
            g_w16(ctx, out, card);
            ctx->gpr[31] = i + 1;
            out += 2;
            ctx->gpr[29] = out;
        }
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}
