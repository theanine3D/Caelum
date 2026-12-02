/* Batch100 readable ports: 2026-11-10 recordings audit (tier 1: larger Modkit-useful functions) (pso_ep3_ports_batch100.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 4 */
/** Batch100 group 4 draft. */

/* fctiwz f0, src; stfd f0, off(sp): store the 64-bit result on the stack, f0 = result bits (no store if the op raised). */
static void a100_g4_fctiw_stfd(CPUState* c, double v, u32 addr) {
    u64 res;
    if (ppc_fctiw(c, v, true, &res)) {
        union { u64 u; double d; } x; x.u = res;
        c->fpr[0] = c->ps1[0] = x.d;
        g_w32(c, addr, (u32)(res >> 32));
        g_w32(c, addr + 4, (u32)res);
    }
}

/* Names shared by the functions below (Phase 3: names only - the compiled code is unchanged). */
enum { VEC_X = 0, VEC_Y = 4, VEC_Z = 8 };          /* f32 vec3 components */
enum { OBJ_VTABLE = 0x18 };                         /* every game object: -> its vtable */
enum { VT_GET_EQUIP_SLOT = 0x84 };                  /* item vtable: slot the item sits in (s8) */
enum {   /* item vtable slots called by the equip / unequip code (names by what the call does) */
    ITEM_VT_ON_EQUIP_SLOT = 0x4C,   /* (item, slot s8): called for an item that takes the requested slot */
    ITEM_VT_ON_EQUIPPED = 0x50,     /* (item): called once the item sits in its slot */
    ITEM_VT_REMOVE_STATS = 0x64,    /* (item, field 318, field 31C, field 2B0 of the owner): take the stat effect off the owner */
};
enum { ITEM_BONE_CAPTURE = 0xF8, ITEM_BONE_CAPTURE_ID = 0xFC };   /* TItem: bone-capture arguments (pointer, s16) */
enum {   /* TCardServer turn fields (names as in battle/battle_2.c) and team gauges (layout.h) */
    SRV_TURN_COUNT = 0x28, SRV_TURN_PHASE = 0x2C, SRV_SIDE_FIRST = 0x30, SRV_SIDE_FLAG = 0x34,
    CARDSRV_WORD_24 = 0x24,          /* u32: must be 0 for a received deck packet to be accepted */
    CARDSRV_NEXT_PLAYER = 0x44,
    CARDSRV_BYTE_40 = 0x40,          /* u8: cleared by the constructor, sent in the rules packet after the next-player byte */
    SERVER_TEAM_POOL = 0x1B68,       /* s32 damage pool per team */
    SERVER_TEAM_LEVEL = 0x1B70,      /* s32 per team: pool / (count x 12), at most 8 */
    SERVER_BYTE_1B94 = 0x1B94
};
enum { CARDSRVBASE_BLOCK_20 = 0x20, CARDSRVBASE_BLOCK_158 = 0x158, CARDSRVBASE_BYTE_400 = 0x400, CARDSRVBASE_BLOCK_464 = 0x464 };   /* TCardServerBase: blocks cleared by the reset */
enum { LOBBY_SLOT_FLAG_DECKPKT = 0x3F6 };            /* lobby record: byte 2 of the slot flags (LOBBY_SLOT_FLAGS + 2) */
enum {   /* card HUD element fields (the AI plan reset target; names as in render/cardhud.c) */
    HUDE_ID_MAIN = 0x0C, HUDE_ID_NAME = 0x10, HUDE_ID_FRAME = 0x14, HUDE_CARD = 0x1C,
    HUDE_TP_SHOWN = 0x2C, HUDE_AP_SHOWN = 0x30, HUDE_HP_SHOWN = 0x34, HUDE_EXTRA_SHOWN = 0x38,
    HUDE_TP_FRAC = 0x3C, HUDE_AP_FRAC = 0x40, HUDE_HP_FRAC = 0x44, HUDE_EXTRA_FRAC = 0x48,
    HUDE_TP_RAW = 0x4C, HUDE_AP_RAW = 0x50, HUDE_HP_RAW = 0x54, HUDE_EXTRA_RAW = 0x58,
    HUDE_TP_TIMER = 0x5C, HUDE_AP_TIMER = 0x60, HUDE_HP_TIMER = 0x64, HUDE_EXTRA_TIMER = 0x68,
    HUDE_SE_DONE = 0x6C, HUDE_SPRING_POS = 0x70, HUDE_SPRING_VEL = 0x74, HUDE_XFORM = 0x78, HUDE_XFORM_Y = 0x7C, HUDE_XFORM_Z = 0x80,
    HUDE_ALPHA = 0xA8, HUDE_EDGE_FADE = 0xAC
};
enum { TOWER_YAW = 0x10, TOWER_LEVEL = 0x14, TOWER_TIME = 0x1C };      /* StageComp TowerProp (names as in sys/card_draw.c) */
enum { STAGETEX_PART0 = 0x10, STAGETEX_PART1 = 0x14, STAGETEX_PARTS = 0x2C, STAGETEX_BOSS_DONE = 0xBC };   /* StageTex prop (names as in sys/stage_comp_107.c) */

/* TEffStarLight2D fields and stack slots */
enum {
    STARLIGHT_SCREEN_X = 0x1C,   /* f32: current screen x of the effect point */
    STARLIGHT_SCREEN_Y = 0x20,   /* f32: current screen y */
    STARLIGHT_PREV_X = 0x24,     /* f32: screen x when the last child was spawned (the child gets the pair at +0x24) */
    STARLIGHT_PREV_Y = 0x28,     /* f32: screen y when the last child was spawned */
    STARLIGHT_WORLD_POS = 0x2C,  /* vec3: the effect point in world space */
    STARLIGHT_CHILD_PARAM_A = 0x38, /* f32: passed to the child constructor in f1 */
    STARLIGHT_CHILD_PARAM_B = 0x3C, /* f32: passed to the child constructor in f2 */
};
enum { STK_STAR_SCREEN = 8, STK_STAR_VIEW = 0x10 };   /* stack: screen xy (f32 x2); view-space vec3 of the point */
#define STAR_BEHIND_LIMIT CONST_POOL_BELOW(0x7AB8)    /* f32 0.0: view z above this = behind the camera, skip */
#define STAR_SCREEN_MIN CONST_POOL_BELOW(0x7AAC)      /* f32 -100.0: screen x / y lower bound */
#define STAR_SCREEN_MAX_X CONST_POOL_BELOW(0x7AA8)    /* f32 740.0: screen x upper bound */
#define STAR_SCREEN_MAX_Y CONST_POOL_BELOW(0x7AA4)    /* f32 580.0: screen y upper bound */
#define STAR_MIN_MOVE_SQ CONST_POOL_BELOW(0x7AA0)     /* f32 1.0: squared screen distance that spawns a child */
#define STAR_CHILD_SIZE 0x30                          /* bytes of one child effect object */
/** 80032EF8 PSO3_TEffStarLight2D_Update (70 instructions). Projects the effect point to the screen and spawns a child star-light effect when it moved far enough. */
void port_TEffStarLight2D_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    u32 child;
    ctx->gpr[31] = self;
    /* transform the world point into view space; behind the camera (z > 0) = nothing to draw */
    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, self + STARLIGHT_WORLD_POS, sp + STK_STAR_VIEW);
    set_fpr(ctx, 1, g_f32(ctx, sp + STK_STAR_VIEW + VEC_Z));
    set_fpr(ctx, 0, g_f32(ctx, STAR_BEHIND_LIMIT));
    if (ctx->fpr[1] > ctx->fpr[0]) goto done;                   /* fcmpo f1,f0; bgt */
    /* project to the screen and keep only points inside the (slightly enlarged) screen rectangle */
    guest_call(ctx, PSO3_Nj_ProjectToScreen_803873A0, 0, self + STARLIGHT_WORLD_POS, sp + STK_STAR_SCREEN + VEC_X);
    set_fpr(ctx, 2, g_f32(ctx, sp + STK_STAR_SCREEN + VEC_X));
    set_fpr(ctx, 1, g_f32(ctx, STAR_SCREEN_MIN));
    if (!(ctx->fpr[2] > ctx->fpr[1] || ctx->fpr[2] == ctx->fpr[1])) goto done;   /* x >= min */
    set_fpr(ctx, 0, g_f32(ctx, STAR_SCREEN_MAX_X));
    if (!(ctx->fpr[2] < ctx->fpr[0] || ctx->fpr[2] == ctx->fpr[0])) goto done;   /* x <= max */
    set_fpr(ctx, 2, g_f32(ctx, sp + STK_STAR_SCREEN + VEC_Y));
    if (!(ctx->fpr[2] > ctx->fpr[1] || ctx->fpr[2] == ctx->fpr[1])) goto done;   /* y >= min */
    set_fpr(ctx, 0, g_f32(ctx, STAR_SCREEN_MAX_Y));
    if (!(ctx->fpr[2] < ctx->fpr[0] || ctx->fpr[2] == ctx->fpr[0])) goto done;   /* y <= max */
    /* remember the previous screen position, store the new one */
    set_fpr(ctx, 1, g_f32(ctx, self + STARLIGHT_SCREEN_X));
    set_fpr(ctx, 0, g_f32(ctx, STAR_MIN_MOVE_SQ));
    write_f32(ctx, self + STARLIGHT_PREV_X, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, self + STARLIGHT_SCREEN_Y));
    write_f32(ctx, self + STARLIGHT_PREV_Y, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, sp + STK_STAR_SCREEN + VEC_X));
    write_f32(ctx, self + STARLIGHT_SCREEN_X, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, sp + STK_STAR_SCREEN + VEC_Y));
    write_f32(ctx, self + STARLIGHT_SCREEN_Y, ctx->fpr[1]);
    /* squared distance between the new and the previous screen position */
    set_fpr(ctx, 4, g_f32(ctx, self + STARLIGHT_SCREEN_X));
    set_fpr(ctx, 3, g_f32(ctx, self + STARLIGHT_PREV_X));
    set_fpr(ctx, 2, g_f32(ctx, self + STARLIGHT_SCREEN_Y));
    set_fpr(ctx, 1, g_f32(ctx, self + STARLIGHT_PREV_Y));
    set_fpr(ctx, 3, (float)(ctx->fpr[4] - ctx->fpr[3]));
    set_fpr(ctx, 1, (float)(ctx->fpr[2] - ctx->fpr[1]));
    set_fpr(ctx, 2, (float)(ctx->fpr[3] * ctx->fpr[3]));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[1]));
    set_fpr(ctx, 1, (float)(ctx->fpr[2] + ctx->fpr[1]));
    if (!(ctx->fpr[1] > ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0])) goto done;   /* dist^2 >= threshold */
    /* moved far enough: spawn a child star-light that trails from the previous to the current position */
    child = guest_call(ctx, PSO3_Heap_Alloc_80134514, STAR_CHILD_SIZE);
    if (child == 0) goto done;
    set_fpr(ctx, 1, g_f32(ctx, self + STARLIGHT_CHILD_PARAM_A));
    set_fpr(ctx, 2, g_f32(ctx, self + STARLIGHT_CHILD_PARAM_B));
    guest_call(ctx, PSO3_TEffStarLightChild_Ctor, child, self + STARLIGHT_PREV_X, self + STARLIGHT_SCREEN_X, self);
done:
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* fog table */
#define FOG_DEFAULT_ENTRY G_FOG_DEFAULT_ENTRY           /* the default fog entry (copied into every table entry before the file is read) */
#define FOG_ENTRIES G_FOG_ENTRIES         /* u32: -> the table of FOG_ENTRY_COUNT entries */
#define FOG_FILE_NAME G_FOG_FILE_NAME               /* "fogentry.dat" */
#define FOG_F32_4000 CONST_POOL_BELOW(0x760C)   /* f32 4000.0: default entry +8 */
#define FOG_F32_100 CONST_POOL_BELOW(0x7608)    /* f32 100.0: default entry +0xC */
#define FOG_F32_0_01 CONST_POOL_BELOW(0x7604)   /* f32 0.01: default entry +0x10 */
#define FOG_F32_ZERO CONST_POOL_BELOW(0x7630)   /* f32 0.0 */
#define FOG_F32_640 CONST_POOL_BELOW(0x762C)    /* f32 640.0: default entry +0x30 */
enum { FOG_ENTRY_SIZE = 0x40, FOG_ENTRY_COUNT = 0x80, FOG_TABLE_BYTES = 0x2000 };
enum {   /* fog entry fields (names as in render/camera.c) */
    FOGENTRY_COLOR = 0x4, FOGENTRY_VALUE1 = 0x8, FOGENTRY_VALUE2 = 0xC, FOGENTRY_RATE = 0x10,
    FOGENTRY_FIELD_14 = 0x14, FOGENTRY_PARAMS = 0x18,   /* f32[8] */
    FOGENTRY_WOBBLE3 = 0x30, FOGENTRY_FLAGS = 0x38      /* u8[8] */
};
/** 8004F7D0 PSO3_Fog_InitSystem (70 instructions). Fills the default fog entry, allocates and fills 128 fog entries, reads the fog file and clears the fog globals. */
void port_Fog_InitSystem(CPUState* ctx) {
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 fog = FOG_DEFAULT_ENTRY;
    /* fill the default fog entry: enabled, three float parameters, eight zero floats and flags */
    set_fpr(ctx, 3, g_f32(ctx, FOG_F32_4000));
    set_fpr(ctx, 2, g_f32(ctx, FOG_F32_100));
    set_fpr(ctx, 1, g_f32(ctx, FOG_F32_0_01));
    set_fpr(ctx, 0, g_f32(ctx, FOG_F32_ZERO));
    g_w32(ctx, G_FOG_FLAGS, 0);
    g_w32(ctx, fog, 1);
    g_w32(ctx, fog + FOGENTRY_COLOR, 0);
    write_f32(ctx, fog + FOGENTRY_VALUE1, ctx->fpr[3]);
    write_f32(ctx, fog + FOGENTRY_VALUE2, ctx->fpr[2]);
    write_f32(ctx, fog + FOGENTRY_RATE, ctx->fpr[1]);
    g_w32(ctx, fog + FOGENTRY_FIELD_14, 0);
    for (u32 i = 0; i < 8; i++) {
        write_f32(ctx, fog + FOGENTRY_PARAMS + i * 4, ctx->fpr[0]);
        g_w8(ctx, fog + FOGENTRY_FLAGS + i, 0);
    }
    set_fpr(ctx, 0, g_f32(ctx, FOG_F32_640));
    write_f32(ctx, fog + FOGENTRY_WOBBLE3, ctx->fpr[0]);
    /* allocate the table and fill all entries with the default */
    ctx->gpr[3] = guest_call(ctx, PSO3_OperatorNew_800A5494, FOG_TABLE_BYTES);
    g_w32(ctx, FOG_ENTRIES, ctx->gpr[3]);
    ctx->gpr[30] = fog;
    ctx->gpr[29] = 0;
    ctx->gpr[31] = 0;
    do {
        const u32 entries = g_u32(ctx, FOG_ENTRIES);
        guest_call(ctx, PSO3_FogEntry_Copy, entries + ctx->gpr[31], fog);
        ctx->gpr[29]++;
        ctx->gpr[31] += FOG_ENTRY_SIZE;
    } while ((s32)ctx->gpr[29] < FOG_ENTRY_COUNT);
    /* overwrite the table from fogentry.dat */
    guest_call(ctx, PSO3_File_Read_8004D528, FOG_FILE_NAME, g_u32(ctx, FOG_ENTRIES));
    /* clear the four fog slots, then enable fog and create the fog controller */
    for (u32 i = 0; i < 4; i++) g_w32(ctx, G_FOG_SLOTS /* lis -0x7fb7; addi 0x7930 */ + i * 4, 0);
    ctx->gpr[3] = 16;
    guest_call(ctx, PSO3_Fog_Enable_800FB95C);
    guest_call(ctx, PSO3_TFogCtrl_EOR_Create);
    guest_call(ctx, PSO3_StaticInit_Clear12);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TItemEquipBase fields */
enum {
    ITEMEQ_OWNER = 0xF0,           /* -> the owning player object */
    ITEMEQ_BONUS_2BC = 0x174,      /* s16: amount this item added to the owner's +0x2BC value */
    ITEMEQ_BONUS_2BE = 0x176,      /* s16: amount this item added to the owner's +0x2BE value */
};
/* TItemEquipBase fields (named in readability round 3). */
enum {
    ITEM_VT_REMOVE_BONUS = 0xC4,   /* vtable slot (item): take the owner bonus off; pair of ITEM_VT_APPLY_BONUS 0xC0 */
};

/** 800665C0 PSO3_TItemEquipBase_RemoveStats (60 instructions). Removes the item's stat bonus from its owner object and clears the stat blocks. */
void port_TItemEquipBase_RemoveStats(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[28] = self;
    ctx->gpr[29] = flag;
    u32 owner = g_u32(ctx, self + ITEMEQ_OWNER);
    ctx->gpr[3] = owner;
    if (owner) {
        /* ask the item (virtual, vtable +0x64) to take its stat effect off the owner */
        ctx->gpr[31] = guest_call(ctx, PSO3_TItemEquipBase_GetField318, owner);                 /* GetField318 */
        ctx->gpr[30] = guest_call(ctx, PSO3_TItemEquipBase_GetField31C, g_u32(ctx, self + ITEMEQ_OWNER)); /* GetField31C */
        const u32 v2b0 = guest_call(ctx, PSO3_ItemEquip_Get2B0, g_u32(ctx, self + ITEMEQ_OWNER)); /* Get2B0 */
        u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + ITEM_VT_REMOVE_STATS);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self, ctx->gpr[31], ctx->gpr[30], v2b0);
        if (flag != 0) {
            /* flag set: also subtract the two stored bonus amounts from the owner and re-clamp its values */
            u32 neg = (u32)(s32)(s16)(0u - (u32)g_s16(ctx, self + ITEMEQ_BONUS_2BC));
            guest_call(ctx, PSO3_Object_AddClamp2bc, g_u32(ctx, self + ITEMEQ_OWNER), neg);      /* AddClamp2bc */
            neg = (u32)(s32)(s16)(0u - (u32)g_s16(ctx, self + ITEMEQ_BONUS_2BE));
            guest_call(ctx, PSO3_Object_AddClamp2be, g_u32(ctx, self + ITEMEQ_OWNER), neg);      /* AddClamp2be */
            method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + ITEM_VT_REMOVE_BONUS);
            ctx->gpr[12] = method; ctx->ctr = method;
            guest_call(ctx, method, self);
            owner = g_u32(ctx, self + ITEMEQ_OWNER);
            method = g_u32(ctx, g_u32(ctx, owner + OBJ_VTABLE) + 0x124);
            ctx->gpr[12] = method; ctx->ctr = method;
            guest_call(ctx, method, owner);
            guest_call(ctx, PSO3_TObjEnemyBase_ClampHP, g_u32(ctx, self + ITEMEQ_OWNER));           /* ClampHP */
            guest_call(ctx, PSO3_ClampField32eToMax2ba, g_u32(ctx, self + ITEMEQ_OWNER));           /* ClampField32e */
        }
        /* finally clear the item's own stat blocks */
        guest_call(ctx, PSO3_TItemEquipBase_ClearStatBlocks, self);                                   /* ClearStatBlocks */
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* item record / PMT entry / effect slots */
enum { ITEMREC_TYPE = 0, ITEMREC_EXTRA = 2 };                 /* item record: type byte; extra byte (used with the 0x6D entry) */
enum { PMT_ENTRY_ARG_A = 4, PMT_ENTRY_ARG_B = 6 };            /* s16 values of the PMT entry, offset by the per-type tables */
#define ITEM_TYPE_OFFSETS_A G_ITEM_TYPE_OFFSETS_A                       /* s16[type]: added to PMT_ENTRY_ARG_A */
#define ITEM_TYPE_OFFSETS_B G_ITEM_TYPE_OFFSETS_B                       /* s16[type]: added to PMT_ENTRY_ARG_B */
#define PMT_FX_OWNER G_PMT_FX_OWNER                      /* u32: passed to the slot object's constructor (0 = no effects) */
#define PMT_FX_SLOT_USED G_PMT_FX_SLOT_USED                  /* u32: -> u32[12], 1 = slot taken */
/** 8006B5C0 PSO3_ItemPMT_ReadEntryCopy (67 instructions). Looks up the PMT entry of an item record, adds the per-type offsets and creates the first free object slot (returns its index or -1). */
void port_ItemPMT_ReadEntryCopy(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    int found = 0;
    if (self) {
        /* find the PMT entry of this item */
        const u32 entry = guest_call(ctx, PSO3_ItemPMT_GetEntry, self);
        if (entry) {
            ctx->gpr[31] = (u32)g_s16(ctx, entry + PMT_ENTRY_ARG_A);
            ctx->gpr[30] = (u32)g_s16(ctx, entry + PMT_ENTRY_ARG_B);
            if ((s32)ctx->gpr[31] != -1 && (s32)ctx->gpr[30] != -1) {
                /* add the per-type offsets to the two entry values */
                const u32 off = g_u8(ctx, self) << 1;
                ctx->gpr[30] += (u32)g_s16(ctx, ITEM_TYPE_OFFSETS_B + off);
                ctx->gpr[31] += (u32)g_s16(ctx, ITEM_TYPE_OFFSETS_A + off);
                if (ctx->gpr[30] == 0x6D) {
                    const u32 extra = g_u8(ctx, self + ITEMREC_EXTRA);
                    if (extra) ctx->gpr[30] = extra + 0x10000u + 0xD51u;
                }
                /* take the first free of the 12 effect slots and create its 0x48-byte object */
                if (g_u32(ctx, PMT_FX_OWNER) != 0) {
                    const u32 table = g_u32(ctx, PMT_FX_SLOT_USED);
                    if (table) {
                        ctx->gpr[29] = 0;
                        for (u32 i = 0; i < 12; i++) {
                            if (g_u32(ctx, table + i * 4) == 0) {
                                g_w32(ctx, table + i * 4, 1);
                                const u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x48);
                                if (obj)
                                    guest_call(ctx, PSO3_Object_CtorThunk19, obj, g_u32(ctx, PMT_FX_OWNER), ctx->gpr[29], ctx->gpr[31], ctx->gpr[30]);
                                found = 1;
                                break;
                            }
                            ctx->gpr[29]++;
                        }
                    }
                }
            }
        }
    }
    ctx->gpr[3] = found ? ctx->gpr[29] : 0xFFFFFFFFu;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* mag motion table + editor file */
#define MAG_MOTION_FILE G_MAG_MOTION_FILE              /* "itemmagmotion.dat" */
#define MAG_EDIT_FILE G_MAG_EDIT_FILE                /* "ItemMagEdit.prs" */
#define MAG_MOTION_TABLE G_MAG_MOTION_TABLE     /* u32: -> the mag motion records */
#define MAG_EDIT_OBJ G_MAG_EDIT_OBJ         /* u32: -> the loaded ItemMagEdit file object */
#define MAG_EDIT_FIRST_WORD G_MAG_EDIT_FIRST_WORD  /* u32: first word of the editor file's data */
enum {
    MAG_MOTION_COUNT = 0x5A,        /* records in the file */
    MAG_MOTION_RECORD_SIZE = 0x64,  /* 11 words, then 3 sub-records */
    MAG_MOTION_SUBRECORDS = 0x34,   /* offset of the 3 sub-records (4 words = 0x10 bytes each) */
    MAG_MOTION_SUB_COUNT = 3,
    MAG_MOTION_SUB_SIZE = 0x10,
};
/** 8006F060 PSO3_TItemPmtManager_LoadMagMotionAndEditor (75 instructions). Loads the mag motion table (90 byte-swapped records), then loads the editor file and stores its first word. */
void port_TItemPmtManager_LoadMagMotionAndEditor(CPUState* ctx) {
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* load itemmagmotion.dat; it is big-endian data, so byte-swap every word in place */
    ctx->gpr[3] = guest_call(ctx, PSO3_SetGlobal5C28_Thunk, MAG_MOTION_FILE);
    g_w32(ctx, MAG_MOTION_TABLE, ctx->gpr[3]);
    ctx->gpr[31] = 0;
    ctx->gpr[29] = ctx->gpr[3];
    do {
        const u32 rec = ctx->gpr[29];
        guest_call(ctx, PSO3_ByteSwap32InPlace, rec);
        guest_call(ctx, PSO3_ByteSwap32InPlace, rec + 8);
        guest_call(ctx, PSO3_ByteSwap32InPlace, rec + 0x10);
        guest_call(ctx, PSO3_ByteSwap32InPlace, rec + 0x14);
        guest_call(ctx, PSO3_ByteSwap32InPlace, rec + 0x18);
        guest_call(ctx, PSO3_ByteSwap32InPlace, rec + 0x1C);
        guest_call(ctx, PSO3_ByteSwap32InPlace, rec + 0x20);
        guest_call(ctx, PSO3_ByteSwap32InPlace, rec + 0x24);
        guest_call(ctx, PSO3_ByteSwap32InPlace, rec + 0x28);
        guest_call(ctx, PSO3_ByteSwap32InPlace, rec + 0x2C);
        guest_call(ctx, PSO3_ByteSwap32InPlace, rec + 0x30);
        ctx->gpr[28] = rec + MAG_MOTION_SUBRECORDS;
        ctx->gpr[30] = 0;
        do {
            const u32 sub = ctx->gpr[28];
            guest_call(ctx, PSO3_ByteSwap32InPlace, sub);
            guest_call(ctx, PSO3_ByteSwap32InPlace, sub + 4);
            guest_call(ctx, PSO3_ByteSwap32InPlace, sub + 8);
            guest_call(ctx, PSO3_ByteSwap32InPlace, sub + 0x0C);
            ctx->gpr[30]++;
            ctx->gpr[28] += MAG_MOTION_SUB_SIZE;
        } while ((s32)ctx->gpr[30] < MAG_MOTION_SUB_COUNT);
        ctx->gpr[31]++;
        ctx->gpr[29] += MAG_MOTION_RECORD_SIZE;
    } while ((s32)ctx->gpr[31] < MAG_MOTION_COUNT);
    /* load ItemMagEdit.prs and keep the first word of its data */
    ctx->gpr[28] = 0;
    ctx->gpr[3] = guest_call(ctx, PSO3_SysAlloc_8002C654, 8);
    u32 obj = ctx->gpr[3];
    if (obj) {
        obj = guest_call(ctx, PSO3_RelPrsFile_Load, obj, MAG_EDIT_FILE, 0x1000);
    }
    g_w32(ctx, MAG_EDIT_OBJ, obj);
    if (obj) ctx->gpr[28] = guest_call(ctx, PSO3_Object_Get4M, obj);
    if (ctx->gpr[28]) g_w32(ctx, MAG_EDIT_FIRST_WORD, g_u32(ctx, ctx->gpr[28]));
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* weapon sound rows (shared by PlayWeaponSfx0 / PlayWeaponSfx1) */
enum { ITEMREC_SUBTYPE = 1, ITEMREC_VARIANT = 0x14 };                       /* item record: sub-type byte; variant index (selects the remapped sound) */
enum { PMT_WEAPON_ROWS = 0x34, PMT_SFX_REMAP = 0x48 };                      /* item PMT: -> 0x20-byte rows per item type; -> remap table {count, entries} */
enum { WSFX_ID_A = 0, WSFX_PARAM_A = 4, WSFX_ID_B = 8, WSFX_PARAM_B = 0xC };/* a row's two (sound id, parameter) pairs */
enum { WSFX_ROW_ALT = 0x10 };                                               /* PlayWeaponSfx1 reads the second group of pairs in the row */
enum { STK_SFX_IDS = 0x10, STK_SFX_PARAMS = 8 };                            /* stack copies: ids at +0x10 / +0x14, parameters at +8 / +0xC */
enum { WSFX_KIND_SWORD_VARIANT = 2, WSFX_SWORD_SUB = 6, WSFX_SWORD_ROW = 0x32,
       WSFX_KIND_89 = 0x89, WSFX_89_SUB = 3, WSFX_89_ROW = 0x10, WSFX_ROW_COUNT = 0xAA };
enum { WSFX_ROW_SIZE_SHIFT = 5, WSFX_ROW_OFFSET_MASK = 0x1FE0, WSFX_REMAP_ENTRY_SIZE = 0x0C };
/** 800776E4 PSO3_ItemPMT_PlayWeaponSfx1 (76 instructions). Looks up the weapon's two sound ids in the PMT, remaps them through the sound table and plays them with their parameters. */
void port_ItemPMT_PlayWeaponSfx1(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r26 = ctx->gpr[26];
    const u32 saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* pick the PMT row: two item kinds use a fixed row instead of their type */
    const u32 kind = g_u8(ctx, self);
    u32 id = kind;
    if (kind == WSFX_KIND_SWORD_VARIANT && g_u8(ctx, self + ITEMREC_SUBTYPE) == WSFX_SWORD_SUB) id = WSFX_SWORD_ROW;
    if (kind == WSFX_KIND_89 && g_u8(ctx, self + ITEMREC_SUBTYPE) == WSFX_89_SUB) id = WSFX_89_ROW;
    if ((id & 0xFF) < WSFX_ROW_COUNT) {
        /* copy the row's two (sound id, parameter) pairs to the stack */
        const u32 pmt = g_u32(ctx, G_GAME_ITEM_PMT);
        const u32 rowOff = (id << WSFX_ROW_SIZE_SHIFT) & WSFX_ROW_OFFSET_MASK;
        const u32 variant = g_u32(ctx, self + ITEMREC_VARIANT);
        const u32 row = g_u32(ctx, pmt + PMT_WEAPON_ROWS) + rowOff;
        ctx->gpr[29] = sp + STK_SFX_IDS;
        ctx->gpr[30] = sp + STK_SFX_PARAMS;
        ctx->gpr[28] = variant << 2;
        ctx->gpr[27] = 0;
        ctx->gpr[31] = 0;
        g_w32(ctx, sp + STK_SFX_IDS, g_u32(ctx, row + WSFX_ROW_ALT + WSFX_ID_A));
        g_w32(ctx, sp + STK_SFX_PARAMS, g_u32(ctx, row + WSFX_ROW_ALT + WSFX_PARAM_A));
        g_w32(ctx, sp + STK_SFX_IDS + 4, g_u32(ctx, row + WSFX_ROW_ALT + WSFX_ID_B));
        g_w32(ctx, sp + STK_SFX_PARAMS + 4, g_u32(ctx, row + WSFX_ROW_ALT + WSFX_PARAM_B));
        u32 r3 = 0;
        /* for each pair: remap the id through the table (by variant), play it and set its parameter */
        do {
            const u32 table = g_u32(ctx, G_GAME_ITEM_PMT);
            r3 = g_u32(ctx, ctx->gpr[29] + ctx->gpr[31]);
            const u32 remap = g_u32(ctx, table + PMT_SFX_REMAP);
            ctx->gpr[26] = g_u32(ctx, ctx->gpr[30] + ctx->gpr[31]);
            u32 count = g_u32(ctx, remap);
            u32 entry = g_u32(ctx, remap + 4);
            if (count != 0) {
                u32 left = count;
                do {
                    if ((s32)r3 == (s32)g_u32(ctx, entry)) r3 = g_u32(ctx, ctx->gpr[28] + g_u32(ctx, entry + 4));
                    entry += WSFX_REMAP_ENTRY_SIZE;
                } while (--left != 0);
            }
            if ((s32)r3 != 0) {
                r3 = guest_call(ctx, PSO3_SE_Play_80130608, r3, 0, 0, 0);
                if ((s32)ctx->gpr[26] != 0) r3 = guest_call(ctx, PSO3_SE_SetParam, r3, ctx->gpr[26], 0);
            }
            ctx->gpr[27]++;
            ctx->gpr[31] += 4;
        } while ((s32)ctx->gpr[27] != 2);
        ctx->gpr[3] = r3;
    }
    ctx->gpr[26] = saved_r26;
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 80077814 PSO3_ItemPMT_PlayWeaponSfx0 (59 instructions). Plays up to two sound effects from the weapon PMT row (+ params). */
void port_ItemPMT_PlayWeaponSfx0(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* pick the PMT row: two item kinds use a fixed row instead of their type */
    const u32 kind = g_u8(ctx, self);
    u32 idx = kind;
    if (kind == WSFX_KIND_SWORD_VARIANT && g_u8(ctx, self + ITEMREC_SUBTYPE) == WSFX_SWORD_SUB) idx = WSFX_SWORD_ROW;
    if (kind == WSFX_KIND_89 && g_u8(ctx, self + ITEMREC_SUBTYPE) == WSFX_89_SUB) idx = WSFX_89_ROW;
    if ((idx & 0xFF) < WSFX_ROW_COUNT) {
        /* copy the row's two (sound id, parameter) pairs to the stack */
        const u32 table = g_u32(ctx, G_GAME_ITEM_PMT);
        const u32 off = (idx << WSFX_ROW_SIZE_SHIFT) & WSFX_ROW_OFFSET_MASK;
        const u32 row = g_u32(ctx, table + PMT_WEAPON_ROWS) + off;
        const u32 w0 = g_u32(ctx, row + WSFX_ID_A), w1 = g_u32(ctx, row + WSFX_PARAM_A), w2 = g_u32(ctx, row + WSFX_ID_B), w3 = g_u32(ctx, row + WSFX_PARAM_B);
        u32 ret = 0;
        g_w32(ctx, sp + STK_SFX_IDS, w0);
        g_w32(ctx, sp + STK_SFX_PARAMS, w1);
        g_w32(ctx, sp + STK_SFX_IDS + 4, w2);
        g_w32(ctx, sp + STK_SFX_PARAMS + 4, w3);
        ctx->gpr[29] = sp + STK_SFX_IDS;
        ctx->gpr[30] = sp + STK_SFX_PARAMS;
        /* play each non-zero sound id and set its parameter */
        for (u32 i = 0; i < 2; i++) {
            ctx->gpr[28] = i;
            ctx->gpr[31] = i * 4;
            ret = g_u32(ctx, sp + STK_SFX_IDS + i * 4);
            ctx->gpr[27] = g_u32(ctx, sp + STK_SFX_PARAMS + i * 4);
            if ((s32)ret != 0) {
                ret = guest_call(ctx, PSO3_SE_Play_80130608, ret, 0, 0, 0);
                if ((s32)ctx->gpr[27] != 0) ret = guest_call(ctx, PSO3_SE_SetParam, ret, ctx->gpr[27], 0);
            }
        }
        ctx->gpr[3] = ret;
    } else {
        ctx->gpr[3] = self;
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* collision state of an enemy object */
enum { ENEMY_COLL_STATE = 0xA4 };                                  /* -> collision state record */
enum { COLLSTATE_FLAGS = 0x18, HIT_PARTS = 0x18 };                 /* state: flag word; hit record: parts mask */
enum { COLLSTATE_TOUCHED = 0x00080000, COLLSTATE_PUSHED_OUT = 0x00400000 };
#define FIELD_OBJ_COUNT G_FIELD_OBJ_COUNT                        /* s32: number of field object registry slots */
#define COLL_MAX_DIST CONST_POOL_BELOW(0x6CC8)                     /* f32 10000.0: collision search distance (f1) */
enum { FIELDOBJ_ID = 0x1C, FIELDOBJ_ID_LIMIT = 0x1000 };           /* field object: u16 id; ids >= limit are not collided with */
/** 800B2570 PSO3_TObjEnemyBase_CollideWithPlayers (63 instructions). Clears collision flags, collides with every field object and pushes out of overlapping ones. */
void port_TObjEnemyBase_CollideWithPlayers(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[31] = self;
    u32 state = g_u32(ctx, self + ENEMY_COLL_STATE);
    if (state) {
        /* clear the "touched" and "pushed out" flags from the last frame */
        g_w32(ctx, state + COLLSTATE_FLAGS, g_u32(ctx, state + COLLSTATE_FLAGS) & ~(COLLSTATE_TOUCHED | COLLSTATE_PUSHED_OUT));
        ctx->gpr[29] = 0;
        while ((s32)ctx->gpr[29] < g_s32(ctx, FIELD_OBJ_COUNT)) {
            /* collide with every field object that has a normal id */
            const u32 obj = guest_call(ctx, PSO3_FieldObjRegistry_At, ctx->gpr[29]);     /* FieldObjRegistry_At */
            ctx->gpr[30] = obj;
            if (obj && g_u16(ctx, obj + FIELDOBJ_ID) < FIELDOBJ_ID_LIMIT) {
                set_fpr(ctx, 1, g_f32(ctx, COLL_MAX_DIST));
                /* a hit: mark touched, and push out unless the parts are compatible */
                const u32 hit = guest_call(ctx, PSO3_TObjEnemyBase_CollideWith, self, obj);    /* CollideWith */
                ctx->gpr[28] = hit;
                if (hit) {
                    u32 st = g_u32(ctx, self + ENEMY_COLL_STATE);
                    g_w32(ctx, st + COLLSTATE_FLAGS, g_u32(ctx, st + COLLSTATE_FLAGS) | COLLSTATE_TOUCHED);
                    st = g_u32(ctx, self + ENEMY_COLL_STATE);
                    const u32 parts = g_u32(ctx, hit + HIT_PARTS);
                    if (guest_call(ctx, PSO3_TObjEnemyBase_ArePartsCompatible, g_u32(ctx, st + COLLSTATE_FLAGS), parts) == 0) {  /* ArePartsCompatible */
                        if (guest_call(ctx, PSO3_TObjEnemyBase_ResolvePushOut, self, obj, hit) != 0) {            /* ResolvePushOut */
                            st = g_u32(ctx, self + ENEMY_COLL_STATE);
                            g_w32(ctx, st + COLLSTATE_FLAGS, g_u32(ctx, st + COLLSTATE_FLAGS) | COLLSTATE_PUSHED_OUT);
                        }
                    }
                }
            }
            ctx->gpr[29]++;
        }
        state = g_u32(ctx, self + ENEMY_COLL_STATE);
        /* neither touched nor pushed out: refresh the collision volume's world position */
        ctx->gpr[3] = state;
        if ((g_u32(ctx, state + COLLSTATE_FLAGS) & (COLLSTATE_TOUCHED | COLLSTATE_PUSHED_OUT)) == 0)
            guest_call(ctx, PSO3_TObjFieldBase_UpdateVolumeWorldPos, self);                              /* UpdateVolumeWorldPos */
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* quest lock object */
enum { QUESTLOCK_EDGE_PARAM = 0xAC };                              /* f32: passed to GetEdgeState in f1 */
enum { EDGE_STATE_INSIDE = 0, EDGE_STATE_ENTER = 1, EDGE_STATE_LEAVE = 3 };   /* results of TObjQuestColBase_GetEdgeState */
enum { PAD_BUTTON_ACTION = 4 };                                    /* Pad_IsPressed mask of the action button */
/** 800BF210 PSO3_TObjQuestColALock_IsTriggered (58 instructions). Returns 1 when the slot player presses the button while inside the lock's edge state 0. */
void port_TObjQuestColALock_IsTriggered(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* the local player of the HUD seat; no player: not triggered */
    const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, G_GAME_HUD_SEAT));   /* GetBySlot */
    ctx->gpr[30] = player;
    if (!player) { ctx->gpr[3] = 0; }
    /* a pending flag (PLAYER_FLAGS334, +0x334) on the player: clear it and report "not triggered" */
    else if (guest_call(ctx, PSO3_TObj_HasFlag334_100, player) != 0) {                          /* HasFlag334_100 */
        guest_call(ctx, PSO3_TObjPlayer_ClearFlags334_Thunk, player);                                       /* ClearFlags334 */
        ctx->gpr[3] = 0;
    } else if (guest_call(ctx, PSO3_Bits32_Test_Thunk15_Thunk, player) != 0) {                        /* Bits32_Test */
        guest_call(ctx, PSO3_TObjPlayer_ClearFlags334_Thunk, player);
        ctx->gpr[3] = 0;
    } else {
        /* otherwise tell all player slots, then look at the edge state around the lock */
        guest_call(ctx, PSO3_TObjFieldBase_NotifyAllPlayerSlots, self, 0xFFFFFFFFu);                            /* NotifyAllPlayerSlots */
        set_fpr(ctx, 1, g_f32(ctx, self + QUESTLOCK_EDGE_PARAM));
        const u32 edge = guest_call(ctx, PSO3_TObjQuestColBase_GetEdgeState, self);                        /* GetEdgeState */
        ctx->gpr[31] = edge;
        if (edge == EDGE_STATE_ENTER) guest_call(ctx, PSO3_TObjPlayer_OrFlags334ViaThunk, player);                        /* OrFlags334 */
        if (edge == EDGE_STATE_LEAVE) guest_call(ctx, PSO3_TObjPlayer_ClearFlags334_Thunk, player);
        if (edge != EDGE_STATE_INSIDE) { ctx->gpr[3] = 0; }
        else {
            guest_call(ctx, PSO3_TObjPlayer_OrFlags334ViaThunk, player);
            /* lis -0x7fb6; addi 0x2918; addi 0x20 */
            ctx->gpr[3] = guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_STATE, PAD_BUTTON_ACTION) != 0 ? 1 : 0;   /* Pad_IsPressed */
        }
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* player equipment */
enum { PLAYER_EQUIP_SLOTS = 0xD04 };                       /* the player's equip slot list (ItemSlots_Get / SetEquipSlot) */
enum { EQUIP_SLOT_ALT_MIN = 9, EQUIP_SLOT_ALT_MAX = 0xC }; /* slot numbers the "state pair 13" items may use; anything else -> 9 */
/** 800D7054 PSO3_TObjPlayer_EquipItem (72 instructions). Puts an item into its equip slot, replacing/unequipping the previous one. */
void port_TObjPlayer_EquipItem(CPUState* ctx) {
    const u32 self = ctx->gpr[3], item = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    s32 slot = (s32)ctx->gpr[5];
    ctx->gpr[29] = self; ctx->gpr[30] = item; ctx->gpr[31] = (u32)slot;
    /* find the slot: this kind of item takes the requested slot (clamped), others ask the item (vtable +0x84) */
    if (guest_call(ctx, PSO3_IsStatePair13, item) != 0) {
        if (slot < EQUIP_SLOT_ALT_MIN || slot > EQUIP_SLOT_ALT_MAX) slot = EQUIP_SLOT_ALT_MIN;
        ctx->gpr[31] = (u32)slot;
        const u32 method = g_u32(ctx, g_u32(ctx, item + OBJ_VTABLE) + ITEM_VT_ON_EQUIP_SLOT);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, item, (u32)(s32)(s8)slot);
    } else {
        const u32 method = g_u32(ctx, g_u32(ctx, item + OBJ_VTABLE) + VT_GET_EQUIP_SLOT);
        ctx->gpr[12] = method; ctx->ctr = method;
        const u32 r = guest_call(ctx, method, item);
        slot = (s32)(s8)r;
        ctx->gpr[31] = (u32)slot;
    }
    /* put the item into the slot; an item already there is unequipped first */
    const u32 cur = guest_call(ctx, PSO3_ItemSlots_Get, self + PLAYER_EQUIP_SLOTS, (u32)slot);
    if (cur == 0) {
        guest_call(ctx, PSO3_TObjPlayer_SetEquipSlot, self + PLAYER_EQUIP_SLOTS, (u32)slot, item);
        const u32 method = g_u32(ctx, g_u32(ctx, item + OBJ_VTABLE) + ITEM_VT_ON_EQUIPPED);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, item);
    } else if (cur != item) {
        guest_call(ctx, PSO3_TObjPlayer_UnequipItem, self);
        guest_call(ctx, PSO3_TObjPlayer_SetEquipSlot, self + PLAYER_EQUIP_SLOTS, (u32)slot, item);
        const u32 method = g_u32(ctx, g_u32(ctx, item + OBJ_VTABLE) + ITEM_VT_ON_EQUIPPED);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, item);
    }
    /* if the player is in the matching action state, refresh its motion from the input */
    if (guest_call(ctx, PSO3_TObjPlayer_ActionMaskTest, self, 2) != 0) {
        const u32 input = guest_call(ctx, PSO3_TObjPlayer_GetInputForDevice326, self);
        guest_call(ctx, PSO3_TObjMotion_SetMotionImmediate, self, input);
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TObjMotion fields (the motion state of a player / figure) */
enum {
    MOTION_FLAGS = 0xB0,        /* u32: bit 4 cleared when a new motion starts */
    MOTION_ENTRY_FLAGS = 0xB4,  /* u32: copy of the motion entry's flags (bit 0x20000000 -> SetMotionFlag80) */
    MOTION_ID = 0xB8,           /* s16: current motion id */
    MOTION_FRAME = 0xC0,        /* f32: current frame */
    MOTION_END = 0xC4,          /* f32: end frame */
    MOTION_SPEED = 0xC8,        /* f32: speed from the motion entry */
    MOTION_ENTRY_ID = 0xF4,     /* u16: the entry's first halfword */
    MOTION_DATA = 0xF8,         /* -> motion data (+4: the frame count) */
    PLAYER_CONTROLLER = 0x40C,  /* player: -> the controller object */
};
enum { MOTIONENT_ID = 0, MOTIONENT_SPEED = 8, MOTIONENT_FLAGS = 0xC };   /* motion entry: u16, f32, u32 */
#define F64_2POW52 G_F64_2POW52              /* f64 4503599627370496.0 (2^52): bias for unsigned int -> float */
#define F32_MOTION_FRAME_RESET CONST_POOL_BELOW(0x69B8)   /* f32 0.0 */
enum { MOTION_ENTRY_FLAG_80 = 0x20000000 };   /* the entry asks for SetMotionFlag80 */
#define I2F_HI_WORD 0x43300000u             /* high word of 2^52: builds the double of an int in the stack */
enum { STK_I2F = 8 };                       /* stack double used for the int -> float conversion */
/* TPlayerMotionIface fields (named in readability round 3). */
enum {
    MOTIFACE_VT_GET_SET = 0x1C,   /* vtable slot: motion set from the two controller values */
};

/** 800DA984 PSO3_TObjPlayer_SetMotionFromController (61 instructions). Picks the motion through the controller object's vtable (+0x1C), caches it and copies speed/frame data from the motion entry into the player. */
void port_TObjPlayer_SetMotionFromController(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* ask the controller object (vtable +0x1C) which motion fits the two controller values */
    ctx->gpr[30] = self;
    ctx->gpr[31] = (u32)(s32)(s16)guest_call(ctx, PSO3_TObjPlayer_Controller_GetValue, self);
    const u32 value = guest_call(ctx, PSO3_TObjPlayer_Controller_GetValue_b, self);
    const u32 ctrl = g_u32(ctx, self + PLAYER_CONTROLLER);
    const u32 method = g_u32(ctx, g_u32(ctx, ctrl + 8) + MOTIFACE_VT_GET_SET);
    ctx->gpr[12] = method; ctx->ctr = method;
    const u32 motion = guest_call(ctx, method, ctrl, value, ctx->gpr[31]);
    guest_call(ctx, PSO3_TObjMotion_Set_D8, self, motion);
    guest_call(ctx, PSO3_TObjMotion_CacheMotionPtr_800A021C, self, (u32)g_s16(ctx, self + MOTION_ID));
    /* cache the motion and copy speed / id / frame data from its entry */
    const u32 entry = guest_call(ctx, PSO3_TObjMotion_GetMotionEntry, self, (u32)g_s16(ctx, self + MOTION_ID));
    set_fpr(ctx, 0, g_f32(ctx, entry + MOTIONENT_SPEED));
    g_w32(ctx, sp + STK_I2F, I2F_HI_WORD);
    set_fpr(ctx, 1, read_f64(ctx, F64_2POW52));
    write_f32(ctx, self + MOTION_SPEED, ctx->fpr[0]);
    g_w16(ctx, self + MOTION_ENTRY_ID, (u32)g_u16(ctx, entry + MOTIONENT_ID));
    g_w32(ctx, sp + STK_I2F + 4, g_u32(ctx, g_u32(ctx, self + MOTION_DATA) + 4));
    set_fpr(ctx, 0, (float)(read_f64(ctx, sp + STK_I2F) - ctx->fpr[1]));
    write_f32(ctx, self + MOTION_END, ctx->fpr[0]);
    g_w32(ctx, self + MOTION_FLAGS, g_u32(ctx, self + MOTION_FLAGS) & ~4u);
    g_w32(ctx, self + MOTION_ENTRY_FLAGS, g_u32(ctx, entry + MOTIONENT_FLAGS));
    ctx->gpr[3] = entry;
    if (g_u32(ctx, self + MOTION_ENTRY_FLAGS) & MOTION_ENTRY_FLAG_80) guest_call(ctx, PSO3_TObjMotion_SetMotionFlag80_800A0A54, self);
    /* frame past the end: reset it to 0 */
    set_fpr(ctx, 1, g_f32(ctx, self + MOTION_FRAME));
    set_fpr(ctx, 0, g_f32(ctx, self + MOTION_END));
    if (ctx->fpr[1] > ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0]) {
        set_fpr(ctx, 0, g_f32(ctx, F32_MOTION_FRAME_RESET));
        write_f32(ctx, self + MOTION_FRAME, ctx->fpr[0]);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* quest op 0x94: spawn record on the stack */
enum { STK_SPAWN_RECORD = 8, STK_I2F_PAIRS = 0x48 };
#define SIGN_FLIP 0x80000000u               /* xor: signed int -> the low word of the 2^52 + 2^31 biased double */
#define I2F_BIAS_SIGNED G_I2F_BIAS_SIGNED                  /* f64 4503601774854144.0 (2^52 + 2^31): bias for signed int -> float */

/** 80106E84 PSO3_QOp_94_set_obj_param (70 instructions). Quest op: builds a spawn record from 6 script registers (ints converted to float) plus register b and calls TObjQuestColALock_Create. */
void port_QOp_94_set_obj_param(CPUState* ctx) {
    const u32 first_reg = ctx->gpr[3], dest_reg = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x80);
    ctx->gpr[30] = first_reg;
    ctx->gpr[31] = dest_reg;
    /* start from a default spawn record */
    guest_call(ctx, PSO3_SpawnRecord_Init, sp + STK_SPAWN_RECORD);
    /* read the six script registers first_reg..first_reg+5 (register index masked to the 256-entry file) */
    const u32 regs = g_u32(ctx, G_QOPC_REGS_PTR);
    const u32 bias_addr = I2F_BIAS_SIGNED;
    const double bias = read_f64(ctx, bias_addr);
#define A100_G3_IDX(n) ((((n) << 2)) & 0x3FCu)
    const u32 v0 = g_u32(ctx, regs + A100_G3_IDX(first_reg));
    const u32 v1 = g_u32(ctx, regs + A100_G3_IDX(first_reg + 1));
    const u32 v2 = g_u32(ctx, regs + A100_G3_IDX(first_reg + 2));
    const u32 v3 = g_u32(ctx, regs + A100_G3_IDX(first_reg + 3));
    const u32 v4 = g_u32(ctx, regs + A100_G3_IDX(first_reg + 4));
    const u32 v5 = g_u32(ctx, regs + A100_G3_IDX(first_reg + 5));
    /* convert each int register to float via the 2^52 double trick and store it in the record */
    g_w32(ctx, sp + STK_I2F_PAIRS, I2F_HI_WORD);
    g_w32(ctx, sp + 0x4C, v0 ^ SIGN_FLIP);
    g_w32(ctx, sp + 0x50, I2F_HI_WORD);
    set_fpr(ctx, 1, bias);
    set_fpr(ctx, 0, (float)(read_f64(ctx, sp + STK_I2F_PAIRS) - bias));
    g_w32(ctx, sp + 0x58, I2F_HI_WORD);
    write_f32(ctx, sp + 0x14, ctx->fpr[0]);
    g_w32(ctx, sp + 0x60, I2F_HI_WORD);
    g_w32(ctx, sp + 0x54, v1 ^ SIGN_FLIP);
    g_w32(ctx, sp + 0x68, I2F_HI_WORD);
    set_fpr(ctx, 0, (float)(read_f64(ctx, sp + 0x50) - bias));
    write_f32(ctx, sp + 0x18, ctx->fpr[0]);
    g_w32(ctx, sp + 0x5C, v2 ^ SIGN_FLIP);
    set_fpr(ctx, 0, (float)(read_f64(ctx, sp + 0x58) - bias));
    write_f32(ctx, sp + 0x1C, ctx->fpr[0]);
    g_w32(ctx, sp + 0x64, v3 ^ SIGN_FLIP);
    set_fpr(ctx, 0, (float)(read_f64(ctx, sp + 0x60) - bias));
    write_f32(ctx, sp + 0x2C, ctx->fpr[0]);
    g_w32(ctx, sp + 0x38, v4);
    g_w32(ctx, sp + 0x6C, v5 ^ SIGN_FLIP);
    set_fpr(ctx, 0, (float)(read_f64(ctx, sp + 0x68) - bias));
    write_f32(ctx, sp + 0x30, ctx->fpr[0]);
    ctx->gpr[30] = first_reg + 5;
    /* create the lock object from the record */
    guest_call(ctx, PSO3_TObjQuestColALock_Create, sp + STK_SPAWN_RECORD, regs + A100_G3_IDX(dest_reg),
               A100_G3_IDX(first_reg + 5), A100_G3_IDX(first_reg + 4), A100_G3_IDX(first_reg + 3), A100_G3_IDX(first_reg + 2),
               v1 ^ SIGN_FLIP, I2F_HI_WORD);
#undef A100_G3_IDX
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x80);
}

/* TQuestFile */
#define QUESTFILE_VTABLE G_QUESTFILE_VTABLE            /* its vtable */
#define QUEST_DIR_NAME G_QUEST_DIR_NAME              /* "QUEST": the directory quest files are read from */
#define QUEST_PARENT_DIR CONST_POOL_BELOW(0x6724)   /* ".." */
#define QUEST_FILE_MODE_RUN G_QUEST_FILE_MODE_RUN     /* u32: -> the quest file running its quest thread (mode 0) */
#define QUEST_FILE_MODE_LOAD G_QUEST_FILE_MODE_LOAD    /* u32: -> the quest file that is only loaded (mode 1) */
enum {
    QUESTFILE_HEADER = 0x24,       /* the parsed quest header */
    QUESTFILE_BUFFER = 0x198,      /* -> the file contents */
    QUESTFILE_MODE = 0x1A0,        /* 0 = load and run, 1 = load only, else delete */
    QUESTFILE_BUFFER_SLACK = 0x400,/* bytes allocated beyond the file size */
    QUESTFILE_THREAD_SIZE = 0x194, /* bytes of the TQuestThread object */
};
/** 8010D974 PSO3_TQuestFile_CtorLoad (78 instructions). Constructs a quest file object; mode 0 loads the quest file and starts the quest thread, mode 1 only loads it, other modes mark it for deletion. */
void port_TQuestFile_CtorLoad(CPUState* ctx) {
    const u32 self = ctx->gpr[3], file = ctx->gpr[5], mode = ctx->gpr[6];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    ctx->gpr[30] = file;
    ctx->gpr[31] = mode;
    /* base constructor, then this class's vtable and the mode */
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, QUESTFILE_VTABLE);
    g_w32(ctx, self + QUESTFILE_MODE, mode);
    g_w32(ctx, self + QUESTFILE_BUFFER, 0);
    const s32 kind = (s32)g_u32(ctx, self + QUESTFILE_MODE);
    /* mode 0: read the quest file from QUEST, parse its header and start the quest thread */
    if (kind == 0) {
        guest_call(ctx, PSO3_File_SetCurrentDir, QUEST_DIR_NAME);
        const s32 size = (s32)guest_call(ctx, PSO3_File_GetSize_8004D4B4, file);
        if (size < 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        /* any other mode: the object deletes itself */
        } else {
            const u32 buf = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, (u32)size + QUESTFILE_BUFFER_SLACK);
            g_w32(ctx, self + QUESTFILE_BUFFER, buf);
            guest_call(ctx, PSO3_File_Read_8004D528, file, g_u32(ctx, self + QUESTFILE_BUFFER));
            guest_call(ctx, PSO3_File_SetCurrentDir, QUEST_PARENT_DIR);
            g_w32(ctx, QUEST_FILE_MODE_RUN, self);
            guest_call(ctx, PSO3_QuestFile_ParseHeader, g_u32(ctx, self + QUESTFILE_BUFFER), self + QUESTFILE_HEADER);
            const u32 thread = guest_call(ctx, PSO3_Heap_Alloc_80134514, QUESTFILE_THREAD_SIZE);
            if (thread) guest_call(ctx, PSO3_TQuestThread_Ctor, thread, self, 0);
        }
        guest_call(ctx, PSO3_TGlobalBlockClear_ClearGlobalBlock);
    /* mode 1: only read and parse it */
    } else if (kind == 1) {
        const s32 size = (s32)guest_call(ctx, PSO3_File_GetSize_8004D4B4, file);
        if (size < 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        } else {
            const u32 buf = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, (u32)size + QUESTFILE_BUFFER_SLACK);
            g_w32(ctx, self + QUESTFILE_BUFFER, buf);
            guest_call(ctx, PSO3_File_Read_8004D528, file, g_u32(ctx, self + QUESTFILE_BUFFER));
            g_w32(ctx, QUEST_FILE_MODE_LOAD, self);
            guest_call(ctx, PSO3_QuestFile_ParseHeader, g_u32(ctx, self + QUESTFILE_BUFFER), self + QUESTFILE_HEADER);
        }
    } else {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* area event files */
#define AREAEVT_TABLE SMALL_DATA(-0x52F0)       /* u32: -> table of {-> sub-table, count} (8 bytes each), indexed by r4 */
#define AREAEVT_HEAP G_FREE_TABLE_B_HEAP_8057CC54        /* u32: the heap the file is loaded into */
#define AREAEVT_BUFFERS G_FREE_TABLE_B             /* u32[]: loaded file buffers, per slot */
#define AREAEVT_EXTENSION G_AREAEVT_EXTENSION           /* ".evt" */
enum { AREAEVT_ENTRY_SIZE = 0x0C, AREAEVT_ENTRY_NAME = 4 };   /* sub-sub-table entry; its +4 is the file name id */
/** 80121000 PSO3_AreaEvt_LoadFile (60 instructions). Loads the asset file for area-event table entry (r4, r5, r6) into the 0x804A7E10 slot of r3 and byte-swaps it. */
void port_AreaEvt_LoadFile(CPUState* ctx) {
    const u32 slot = ctx->gpr[3], idxA = ctx->gpr[4], idxB = ctx->gpr[5], idxC = ctx->gpr[6];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    u32 off, tabA, tabB, entry, size, buf;
    ctx->gpr[31] = slot;
    /* walk the three table levels (r4, r5, r6); out of range = fail with 0 */
    off = idxA << 3;
    tabA = g_u32(ctx, g_u32(ctx, AREAEVT_TABLE) + off);        /* r4 */
    if (tabA == 0 || (s32)(g_u32(ctx, g_u32(ctx, AREAEVT_TABLE) + off + 4) - 1) < (s32)idxB) {
        ctx->gpr[3] = 0; goto done;
    }
    off = idxB << 3;
    tabB = g_u32(ctx, tabA + off);                              /* r7 */
    if (tabB == 0 || (s32)(g_u32(ctx, tabA + off + 4) - 1) < (s32)idxC) {
        ctx->gpr[3] = 0; goto done;
    }
    /* build the file name, size the file and read it into the area heap */
    entry = tabB + idxC * AREAEVT_ENTRY_SIZE;
    guest_call(ctx, PSO3_BuildAssetFileName, sp + 8, g_u32(ctx, entry + AREAEVT_ENTRY_NAME), AREAEVT_EXTENSION);
    size = guest_call(ctx, PSO3_File_GetSize_8004D4B4, sp + 8);
    if ((s32)size <= 0) { ctx->gpr[3] = 0; goto done; }
    buf = guest_call(ctx, PSO3_Heap_AllocFrom_8009E8B4, g_u32(ctx, AREAEVT_HEAP), size);
    ctx->gpr[30] = buf;
    if (buf == 0) { ctx->gpr[3] = 0; goto done; }
    guest_call(ctx, PSO3_File_Read_8004D528, sp + 8, buf);
    /* store the buffer in the slot and byte-swap it */
    g_w32(ctx, AREAEVT_BUFFERS + (slot << 2), buf);
    guest_call(ctx, PSO3_AreaTable7e10_ByteSwap, slot);
    ctx->gpr[3] = 1;
done:
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* enemy set file */
enum { ENEMYSET_SIZE = 0x48, ENEMYSET_ID = 2 };   /* record size; u16 id (set to the record index) */
/** 8012344C PSO3_SetData_LoadEnemySetsForScene (62 instructions). Reads the battle-map enemy set file, byte-swaps/assigns ids and loads the chunk; returns 0 if a scene is already active. */
void port_SetData_LoadEnemySetsForScene(CPUState* ctx) {
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 r;
    guest_call(ctx, PSO3_Global_SetViewportA1000);
    g_w32(ctx, G_SD_SET_ID_COUNTER, 0);
    g_w32(ctx, G_SD_SET_SLOT_COUNTER, 0);
    /* a scene is already active: nothing to load, return 0 */
    r = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
    if (r != 0) {
        r = guest_call(ctx, PSO3_Scene_GetCurrentSceneObj);
        if (r != 0) { ctx->gpr[3] = 0; goto done; }
    }
    /* read the battle-map enemy set file into a temporary buffer */
    ctx->gpr[30] = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, 0x00010000u - 0x8000u);   /* PSO3_SysAlloc2(0x8000) */
    ctx->gpr[29] = 0;
    r = guest_call(ctx, PSO3_Scenario_LoadBattleMapTexture);
    r = guest_call(ctx, PSO3_File_Read_8004D528, r, ctx->gpr[30]);
    if ((s32)r > 0) ctx->gpr[29] = r;
    /* byte-swap every record and number it */
    ctx->gpr[27] = ctx->gpr[30];
    ctx->gpr[28] = ctx->gpr[29] / ENEMYSET_SIZE;                        /* divwu */
    ctx->gpr[26] = 0;
    ctx->gpr[31] = 0;
    while ((s32)ctx->gpr[26] < (s32)ctx->gpr[28]) {
        guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk8, ctx->gpr[27]);
        g_w16(ctx, ctx->gpr[27] + ENEMYSET_ID, ctx->gpr[31]);
        ctx->gpr[26]++;
        ctx->gpr[27] += ENEMYSET_SIZE;
    }
    /* assign ids, load the sets and free the buffer */
    guest_call(ctx, PSO3_EnemySet_AssignIds, ctx->gpr[30], ctx->gpr[28], 0);
    guest_call(ctx, PSO3_SetData_LoadEnemySetsChunk, 0, ctx->gpr[30], ctx->gpr[29]);
    guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, ctx->gpr[30]);
    guest_call(ctx, PSO3_Global_OffsetViewportA, g_u32(ctx, G_SD_SET_ID_COUNTER) & 0xFFFFu);
    g_w32(ctx, G_BATTLE_DEBUG_NAME_INDEX_A, g_u32(ctx, G_SD_SET_SLOT_COUNTER));
    guest_call(ctx, PSO3_Table_Sum18B);
    ctx->gpr[3] = 1;
done:
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801F48D0 PSO3_TCFigureHumor_EquipItem (69 instructions). Bumps a stats counter, then picks up and equips the item record (or clears equip slot 6 when none). */
void port_TCFigureHumor_EquipItem(CPUState* ctx) {
    const u32 self = ctx->gpr[3], rec = ctx->gpr[4], extra = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 item, slot, r;
    ctx->gpr[28] = self; ctx->gpr[30] = rec; ctx->gpr[29] = extra;
    /* count the pick-up in the stats and remember the counter in the record */
    r = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);
    r = guest_call(ctx, PSO3_Stats_IncrementCounter, r);
    g_w32(ctx, rec + 0x0C, r);
    item = guest_call(ctx, PSO3_ItemRec_GetValidOrSceneSub_Thunk, rec);
    ctx->gpr[31] = item;
    /* a real item: its slot comes from the item (vtable +0x84); put away what was there first */
    if (item != 0) {
        const u32 method = g_u32(ctx, g_u32(ctx, item + OBJ_VTABLE) + VT_GET_EQUIP_SLOT);
        ctx->gpr[12] = method; ctx->ctr = method;
        slot = (u32)(s32)(s8)guest_call(ctx, method, item);
        ctx->gpr[30] = slot;
        r = guest_call(ctx, PSO3_ItemSlots_Get, self + PLAYER_EQUIP_SLOTS, slot);
        if (r != 0) {
            r = guest_call(ctx, PSO3_TItem_Get_D8_8003BD0C, r);
            guest_call(ctx, PSO3_TObjPlayer_UseOrConsumeItem, self, r, 1);
            guest_call(ctx, PSO3_TObjPlayer_SetEquipSlot, self + PLAYER_EQUIP_SLOTS, slot, 0);
        }
        g_w32(ctx, item + ITEM_BONE_CAPTURE, g_u32(ctx, self + 0x10));
        g_w32(ctx, item + ITEM_BONE_CAPTURE_ID, extra);
        r = guest_call(ctx, PSO3_TObjPlayer_PickUpItem, self, item);
        if (r != 0) {
            guest_call(ctx, PSO3_TObjPlayer_SetFlag334_20000, self);
            guest_call(ctx, PSO3_TObjPlayer_EquipItem, self, item, 0);
            guest_call(ctx, PSO3_TObjPlayer_ClearFlag334_20000, self);
        }
    /* no item: just clear equip slot 6 */
    } else {
        r = guest_call(ctx, PSO3_ItemSlots_Get, self + PLAYER_EQUIP_SLOTS, 6);
        if (r != 0) {
            r = guest_call(ctx, PSO3_TItem_Get_D8_8003BD0C, r);
            guest_call(ctx, PSO3_TObjPlayer_UseOrConsumeItem, self, r, 1);
            guest_call(ctx, PSO3_TObjPlayer_SetEquipSlot, self + PLAYER_EQUIP_SLOTS, 6, 0);
        }
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TCFigureBoma */
enum {
    BOMA_VARIANT = 0x540,          /* u32: weapon variant (indexes the key-track and scale tables) */
    BOMA_TRAILS = 0x544,           /* u32[2]: the weapon trail objects (index 1 for motion 4, 0 for motion 3) */
    FIG_SE_EMITTER = 0x174,        /* vec3 the step sounds play at */
};
enum { BOMA_MOTION_A = 3, BOMA_MOTION_B = 4 };                     /* the two attack motions that have a weapon trail */
enum { STK_BOMA_ROT = 8, STK_BOMA_POS = 0x14, STK_BOMA_TRAIL_A = 0x20, STK_BOMA_TRAIL_B = 0x2C };
#define BOMA_KEYTRACKS_B G_BOMA_KEYTRACKS_B            /* u32[variant]: key track of motion 4 */
#define BOMA_KEYTRACKS_A G_BOMA_KEYTRACKS_A            /* u32[variant]: key track of motion 3 */
#define BOMA_SCALES G_BOMA_SCALES                 /* vec3[variant]: model scale */
#define BOMA_TRAIL_END_FRAME G_BOMA_TRAIL_END_FRAME   /* f32 12.0: the trail is only fed while the frame is before this */
#define BOMA_STEP_FRAME G_BOMA_STEP_FRAME        /* f32 7.0: argument of FrameCrossed (the step frame) */
#define BOMA_SPEED_LIMIT CONST_POOL_BELOW(0x4744)       /* f32 0.5: threshold for the two motion-speed sounds */
enum { BOMA_SFX_STEP_ALT = 0x40038F0F, BOMA_SFX_STEP = 0x00038F0C, BOMA_SFX_SPEED = 0x40038F33 };
/** 801F58E4 PSO3_TCFigureBoma_UpdateWeaponTrail (77 instructions). While the motion time is below a limit, transforms the weapon key point and passes it to the trail object. */
void port_TCFigureBoma_UpdateWeaponTrail(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    set_fpr(ctx, 0, g_f32(ctx, BOMA_TRAIL_END_FRAME));
    ctx->gpr[31] = self;
    set_fpr(ctx, 1, g_f32(ctx, self + MOTION_FRAME));
    if (ctx->fpr[1] < ctx->fpr[0]) {
        /* pick the key track of the current attack motion (3 or 4) */
        const s32 mode = g_s16(ctx, self + MOTION_ID);
        u32 key = 0;
        if (mode == BOMA_MOTION_B) {
            /* lis -0x7fb3; addi 0x6640 */
            ctx->gpr[3] = g_u32(ctx, BOMA_KEYTRACKS_B + (g_u32(ctx, self + BOMA_VARIANT) << 2));
            key = guest_call(ctx, PSO3_KeyTrack_FindKeyAtTime, ctx->gpr[3]);                   /* KeyTrack_FindKeyAtTime */
            ctx->gpr[29] = 1;
        } else if (mode == BOMA_MOTION_A) {
            /* lis -0x7fb3; addi 0x6628 */
            ctx->gpr[3] = g_u32(ctx, BOMA_KEYTRACKS_A + (g_u32(ctx, self + BOMA_VARIANT) << 2));
            key = guest_call(ctx, PSO3_KeyTrack_FindKeyAtTime, ctx->gpr[3]);
            ctx->gpr[29] = 0;
        }
        ctx->gpr[30] = key;
        /* build the weapon key point in world space: position, yaw rotation and model scale */
        if (key) {
            guest_call(ctx, PSO3_TCFigureCreatureBase_GetPosAndRot_802107AC, self, sp + STK_BOMA_POS, sp + STK_BOMA_ROT);             /* GetPosAndRot */
            guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);                                      /* Nj_PushMatrix */
            guest_call(ctx, PSO3_Nj_UnitMatrix_80387358, 0);                                   /* Nj_UnitMatrix */
            guest_call(ctx, PSO3_Nj_Translate_80388288, sp + STK_BOMA_POS);                           /* Nj_Translate */
            guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, sp + STK_BOMA_ROT + VEC_Y));             /* Nj_RotateY */
            /* lis -0x7fb9; addi -0x1a6c = 0x80470000 - 0x1A6C */
            guest_call(ctx, PSO3_Nj_ScaleV_80388228, BOMA_SCALES + g_u32(ctx, self + BOMA_VARIANT) * 12);   /* Nj_ScaleV */
            guest_call(ctx, PSO3_Nj_CalcPoints_80386FBC, 0, key, sp + STK_BOMA_TRAIL_A, 2);                /* Nj_CalcPoints */
            guest_call(ctx, PSO3_Nj_PopMatrix_80388200);                                      /* Nj_PopMatrix */
            /* hand the transformed points to the trail object (virtual call, vtable +0x18) */
            const u32 trail = g_u32(ctx, self + (ctx->gpr[29] << 2) + BOMA_TRAILS);
            ctx->gpr[3] = trail;
            if (trail) {
                const u32 method = g_u32(ctx, g_u32(ctx, trail + OBJ_VTABLE) + 0x18);
                ctx->gpr[12] = method; ctx->ctr = method;
                guest_call(ctx, method, trail, sp + STK_BOMA_TRAIL_A, sp + STK_BOMA_TRAIL_B);
            }
        }
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x50);
}

/** 801F5D5C PSO3_TCFigureBoma_MotionTick (64 instructions). Plays step sounds at motion frame crossings, updates the weapon trail and plays two more sounds from the motion speed values. */
void port_TCFigureBoma_MotionTick(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* attack motions 3 and 4: step sound when the step frame is crossed, then feed the weapon trail */
    const s32 mode = g_s16(ctx, self + MOTION_ID);
    if (mode >= BOMA_MOTION_A && mode < BOMA_MOTION_B + 1) {
        set_fpr(ctx, 1, g_f32(ctx, BOMA_STEP_FRAME));
        if (guest_call(ctx, PSO3_TObjMotion_FrameCrossed, self) != 0) {                         /* TObjMotion_FrameCrossed */
            if (g_u32(ctx, self + BOMA_VARIANT) == 5)
                guest_call(ctx, PSO3_SE_Play_80130608, BOMA_SFX_STEP_ALT, self + FIG_SE_EMITTER, 0, 0); /* lis 0x4004; addi -0x70f1 */
            else
                guest_call(ctx, PSO3_SE_Play_80130608, BOMA_SFX_STEP, self + FIG_SE_EMITTER, 0, 0); /* lis 4; addi -0x70f4 */
        }
        guest_call(ctx, PSO3_TCFigureBoma_UpdateWeaponTrail, self);                                    /* UpdateWeaponTrail */
    }
    /* two more sounds from the motion speed values (virtual call, vtable +0xC0, with 0 then 1) */
    u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + 0xC0);
    ctx->gpr[12] = method; ctx->ctr = method;
    guest_call(ctx, method, self, 0);
    set_fpr(ctx, 0, g_f32(ctx, BOMA_SPEED_LIMIT));
    if (ctx->fpr[1] < ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0]) {
        method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + 0xC0);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self, 1);
        set_fpr(ctx, 0, g_f32(ctx, BOMA_SPEED_LIMIT));
        if (ctx->fpr[1] > ctx->fpr[0])
            guest_call(ctx, PSO3_SE_Play_80130608, BOMA_SFX_SPEED, self + FIG_SE_EMITTER, 0, 0);     /* lis 0x4004; addi -0x70cd */
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TCFigureClaw */
#define CLAW_SCALE_INIT G_CLAW_SCALE_INIT             /* vec3: the default model scale */
#define CLAW_TRANSLATE_INIT G_CLAW_TRANSLATE_INIT         /* vec3: the default model offset */
#define CLAW_SCALE G_CLAW_SCALE                  /* vec3 copy of CLAW_SCALE_INIT (made on the first draw) */
#define CLAW_TRANSLATE G_CLAW_TRANSLATE              /* vec3 copy of CLAW_TRANSLATE_INIT */
#define CLAW_SCALE_READY SMALL_DATA(-0x4834)    /* u8: CLAW_SCALE has been initialised */
#define CLAW_TRANSLATE_READY SMALL_DATA(-0x4833)/* u8: CLAW_TRANSLATE has been initialised */
#define SAVED_CONST_ATTR_A G_ITEM_SAVE_B  /* u32: saved G_NJ_CONST_ATTR_A while drawing */
#define SAVED_CONST_ATTR_B G_ITEM_SAVE_C  /* u32: saved G_NJ_CONST_ATTR_B while drawing */
enum { CLAW_TEXLIST = 0xFC, CLAW_MODEL = 0x550, CLAW_MODEL_DRAW_STATE = 0x53C };   /* model object vtable slots 0x20 (begin) / 0x24 (end) */
enum { NJ_RENDER_MODE_BIT_1 = 1 };
/* TCFigureClaw fields (named in readability round 3). */
enum {
    CLAWMODEL_VT_BEGIN_DRAW = 0x20,   /* model object vtable slot called before the motion draw */
    CLAWMODEL_VT_END_DRAW = 0x24,   /* model object vtable slot called after the motion draw */
};

/** 801F80E0 PSO3_TCFigureClaw_DrawModel (78 instructions). Draws the claw figure model with translate/scale vectors cached once. */
void port_TCFigureClaw_DrawModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* first draw only: copy the default scale and offset vectors to their working copies */
    if ((s8)g_u8(ctx, CLAW_SCALE_READY) == 0) {
        const u32 src = CLAW_SCALE_INIT;
        const u32 dst = CLAW_SCALE;
        const u32 a = g_u32(ctx, src), b = g_u32(ctx, src + 4), c = g_u32(ctx, src + 8);
        g_w32(ctx, dst, a); g_w32(ctx, dst + 4, b); g_w32(ctx, dst + 8, c);
        g_w8(ctx, CLAW_SCALE_READY, 1);
    }
    if ((s8)g_u8(ctx, CLAW_TRANSLATE_READY) == 0) {
        const u32 src = CLAW_TRANSLATE_INIT;
        const u32 dst = CLAW_TRANSLATE;
        const u32 a = g_u32(ctx, src), b = g_u32(ctx, src + 4), c = g_u32(ctx, src + 8);
        g_w32(ctx, dst, a); g_w32(ctx, dst + 4, b); g_w32(ctx, dst + 8, c);
        g_w8(ctx, CLAW_TRANSLATE_READY, 1);
    }
    /* set the texture list and save the render mode / constant attributes */
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, self + CLAW_TEXLIST));
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    {
        const u32 v5 = g_u32(ctx, G_NJ_RENDER_MODE), v4 = g_u32(ctx, G_NJ_CONST_ATTR_A), v0 = g_u32(ctx, G_NJ_CONST_ATTR_B);
        g_w32(ctx, G_GAME_SAVED_RENDER_MODE, v5);
        g_w32(ctx, SAVED_CONST_ATTR_A, v4);
        g_w32(ctx, SAVED_CONST_ATTR_B, v0);
    }
    {
        const u32 method = g_u32(ctx, g_u32(ctx, self + CLAW_MODEL) + CLAWMODEL_VT_BEGIN_DRAW);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self + CLAW_MODEL_DRAW_STATE);
    }
    /* draw with render-mode bit 1 set: translate, scale and draw the motion with the environment map */
    g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) | NJ_RENDER_MODE_BIT_1);
    guest_call(ctx, PSO3_Nj_Translate_80388288, CLAW_TRANSLATE);
    guest_call(ctx, PSO3_Nj_ScaleV_80388228, CLAW_SCALE);
    guest_call(ctx, PSO3_TCFigureCreatureBase_DrawMotionEnvMap, self);
    g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_NJ_RENDER_MODE) & ~(u32)NJ_RENDER_MODE_BIT_1);
    {
        const u32 method = g_u32(ctx, g_u32(ctx, self + CLAW_MODEL) + CLAWMODEL_VT_END_DRAW);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self + CLAW_MODEL_DRAW_STATE);
    }
    {
        /* restore the saved render state */
        const u32 v4 = g_u32(ctx, SAVED_CONST_ATTR_A), v3 = g_u32(ctx, SAVED_CONST_ATTR_B), v0 = g_u32(ctx, G_GAME_SAVED_RENDER_MODE);
        g_w32(ctx, G_NJ_CONST_ATTR_A, v4);
        g_w32(ctx, G_NJ_CONST_ATTR_B, v3);
        g_w32(ctx, G_NJ_RENDER_MODE, v0);
    }
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TCFigureDarkGunner fields (FIGURE_ = shared by the creature figures) */
enum {
    FIGURE_TEXLIST = 0xFC,        /* -> the figure's texture list */
    FIG_EXTENT_A = 0x208,         /* s16 size/extent (fctiwz of a float constant) */
    FIG_EXTENT_B = 0x20A,         /* s16 size/extent */
    FIG_REACH = 0x210,            /* s16 reach */
    FIG_VALUE_538 = 0x538,        /* u32 value looked up in a cached table (wolf) */
    DGUN_TIMER_554 = 0x554,
    DGUN_FIELD_558 = 0x558,
    DGUN_FLAG_560 = 0x560,
    DGUN_COUNT_564 = 0x564,
    DGUN_SUBOBJ_538 = 0x538,      /* constructed sub-object (Vt80436b80) */
    DGUNNER_GLOW = 0x568,         /* f32, cleared (name as in sys/window_meseta.c) */
    DGUN_FIELD_56C = 0x56C, DGUN_FIELD_570 = 0x570,
    DG_STATE_FLAGS = 0x55C,       /* u32 state flags */
    DG_ATTACHED = 0x5B8,          /* u32[4]: -> attached effect objects (0 = none) */
    DG_ATTACHED_COUNT = 4,
    DG_FLAG_ATTACHED_ON = 0x00200000,   /* state flag: attached objects get Set340One (unless the 0x22 test passes) */
};
#define DG_SCALE G_DG_SCALE                  /* vec3: model scale (copied from DG_SCALE_INIT on the first draw) */
#define DG_SCALE_INIT G_DG_SCALE_INIT             /* vec3: the default model scale */
#define DG_SCALE_READY SMALL_DATA(-0x47C3)    /* u8: DG_SCALE has been initialised */
/** 801F9E00 PSO3_TCFigureDarkGunner_DrawModel (63 instructions). Draws the dark gunner figure (scaled body, gun model, light and fog setup) and toggles the flag on its four attached objects. */
void port_TCFigureDarkGunner_DrawModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 scale = DG_SCALE; /* lis -0x7fb9; addi -0xb70 */
    ctx->gpr[31] = self;
    /* first draw only: copy the default model scale into the working copy */
    if ((s8)g_u8(ctx, DG_SCALE_READY) == 0) {
        const u32 src = DG_SCALE_INIT; /* lis -0x7fbf; lwzu 0x5c10 */
        const u32 a = g_u32(ctx, src), b = g_u32(ctx, src + 4), c = g_u32(ctx, src + 8);
        g_w32(ctx, scale, a);
        g_w32(ctx, scale + 4, b);
        g_w32(ctx, scale + 8, c);
        g_w8(ctx, DG_SCALE_READY, 1);
        ctx->gpr[3] = c;
    }
    /* draw the scaled body with the environment map, then the gun model, then restore light and fog */
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, self + FIGURE_TEXLIST));
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    guest_call(ctx, PSO3_Nj_ScaleV_80388228, scale);
    guest_call(ctx, PSO3_TCFigureCreatureBase_DrawMotionEnvMap, self);
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    guest_call(ctx, PSO3_TCFigureDarkGunner_DrawGunModel, self);
    guest_call(ctx, PSO3_Light_ApplySceneLight_8008ECB8);
    guest_call(ctx, PSO3_Fog_Enable_800FB95C);
    /* flag = attached objects should be switched on (state flag set and the 0x22 test fails) */
    u32 flag = 0;
    ctx->gpr[30] = 0;
    if (g_u32(ctx, self + DG_STATE_FLAGS) & DG_FLAG_ATTACHED_ON) {
        if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, 0x22) == 0) flag = 1;
    }
    ctx->gpr[30] = flag;
    ctx->gpr[29] = flag & 0xFF;
    /* set or clear the flag on each of the four attached objects */
    ctx->gpr[28] = 0;
    ctx->gpr[30] = 0;
    do {
        ctx->gpr[3] = g_u32(ctx, self + ctx->gpr[30] + DG_ATTACHED);
        if (ctx->gpr[3] != 0) {
            if (ctx->gpr[29] != 0) guest_call(ctx, PSO3_Object_Set340One, ctx->gpr[3]);
            else guest_call(ctx, PSO3_Object_Clear340, ctx->gpr[3]);
        }
        ctx->gpr[28]++;
        ctx->gpr[30] += 4;
    } while ((s32)ctx->gpr[28] < DG_ATTACHED_COUNT);
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

#define DG_F32_ZERO CONST_POOL_BELOW(0x46D0)    /* f32 0.0 */
#define DG_F32_90 SMALL_DATA(-0x6FC4)           /* f32 90.0: stored as an s16 in the figure (+0x208) */
#define DG_INSTANCE_COUNT SMALL_DATA(-0x47F0)   /* u32: number of Dark Gunner figures created */
enum { DG_CARD_ID_VARIANT_A = 0x7C };           /* card id of the plain Dark Gunner (the other ids get the dark variant) */
/** 801FA644 PSO3_TCFigureDarkGunner_Ctor (72 instructions). Constructs the Dark Gunner figure and picks its variant. */
void port_TCFigureDarkGunner_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* base constructor, then the Dark Gunner vtable and a sub-object */
    guest_call(ctx, PSO3_TCFigureCreatureBase_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCFigureDarkGunner);
    guest_call(ctx, PSO3_Vt80436b80_Ctor, self + DGUN_SUBOBJ_538);
    g_w32(ctx, self, g_u32(ctx, G_TCFIGURE_DARK_GUNNER_BASE_WORD));
    /* clear the state fields */
    set_fpr(ctx, 0, g_f32(ctx, DG_F32_ZERO));
    g_w32(ctx, self + DGUN_FIELD_558, 0);
    g_w32(ctx, self + DGUN_FLAG_560, 0);
    g_w32(ctx, self + DG_STATE_FLAGS, 0);
    g_w32(ctx, self + DGUN_FIELD_56C, 0);
    g_w16(ctx, self + DGUN_FIELD_570, 0);
    write_f32(ctx, self + DGUNNER_GLOW, ctx->fpr[0]);
    g_w32(ctx, self + DGUN_COUNT_564, 0);
    /* two float parameters converted to s16 and stored in the figure */
    set_fpr(ctx, 0, g_f32(ctx, DG_F32_90));
    a100_g4_fctiw_stfd(ctx, ctx->fpr[0], sp + 8);
    g_w16(ctx, self + FIG_EXTENT_A, g_u32(ctx, sp + 0xC));
    set_fpr(ctx, 0, g_f32(ctx, G_TCFIGURE_DARK_GUNNER_EXTENT_B_F32));
    a100_g4_fctiw_stfd(ctx, ctx->fpr[0], sp + 0x10);
    g_w16(ctx, self + FIG_EXTENT_B, g_u32(ctx, sp + 0x14));
    g_w32(ctx, self + DGUN_TIMER_554, 0xD);
    {
        /* pick the variant from the card slot: plain card -> 0x22, otherwise 0x23 plus the dark variant setup */
        const u32 slotObj = guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC, self, 0xFFFFFFFFu);
        const u32 sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, slotObj);
        if (g_s16(ctx, sub + 6) == DG_CARD_ID_VARIANT_A) {
            guest_call(ctx, PSO3_TCFigureCreatureBase_Set_1EC, self, 0x22);
        } else {
            guest_call(ctx, PSO3_TCFigureCreatureBase_Set_1EC, self, 0x23);
            guest_call(ctx, PSO3_TCFigureDarkGunner_SetDarkVariant, self);
        }
    }
    /* cache the speed parameter, count the instance and clear the four attached object slots */
    guest_call(ctx, PSO3_TCFigureDarkGunner_CacheSpeedParam, self);
    g_w32(ctx, DG_INSTANCE_COUNT, g_u32(ctx, DG_INSTANCE_COUNT) + 1);
    for (u32 i = 0; i < DG_ATTACHED_COUNT; i++) g_w32(ctx, self + DG_ATTACHED + i * 4, 0);
    g_w16(ctx, self + FIG_REACH, 7);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TCFigureHumor fields, stack slots and constant-pool entries */
enum {
    HUMOR_PLAYER = 0x14,            /* -> the player object the figure represents */
    HUMOR_POSE_SCALE = 0x1F8,       /* f32: pose scale picked from the controller value */
    HUMOR_CONTROLLER_FLAGS = 0x206, /* s16: controller value as an integer */
    HUMOR_SLOT = 0x538,             /* u32: player slot number */
    STK_HUMOR_FCTIW = 8,            /* stack double of the f1 -> int conversion */
    STK_HUMOR_FCTIW_LO = 12,        /* its low word */
};
enum {   /* GUEST_R2 - n: pose scale values */
    HUMOR_POOL_0_6 = 0x45D0,        /* f32 0.6 */
    HUMOR_POOL_0_2 = 0x45CC,        /* f32 0.2 */
    HUMOR_POOL_M0_2 = 0x45C8,       /* f32 -0.2 */
    HUMOR_POOL_0_1 = 0x45C4,        /* f32 0.1 */
    HUMOR_POOL_0_5 = 0x45C0,        /* f32 0.5 */
    HUMOR_POOL_M0_3 = 0x45BC,       /* f32 -0.3 */
    HUMOR_POOL_0_3 = 0x45B8,        /* f32 0.3 */
};
/** 801FFF10 PSO3_TCFigureHumor_SetWeaponAndPose (74 instructions). Equips an item on the slot player and picks a pose scale from the controller value. */
void port_TCFigureHumor_SetWeaponAndPose(CPUState* ctx) {
    const u32 self = ctx->gpr[3], item = ctx->gpr[4], packed = ctx->gpr[5], extra = ctx->gpr[6];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[27] = self; ctx->gpr[28] = item; ctx->gpr[29] = packed; ctx->gpr[30] = extra;
    /* only act when the slot player is the figure's own player and the item id is valid */
    const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, self + HUMOR_SLOT));  /* GetBySlot */
    ctx->gpr[31] = player;
    if (player && g_u32(ctx, self + HUMOR_PLAYER) == player && (s32)item >= 0) {
        if ((s32)packed >= 0)
            guest_call(ctx, PSO3_TCFigureHumor_EquipItemAndClearAlt, player, (u32)(s32)(s16)item, (u32)(s32)(s16)(packed & 0xFFFF),
                       (u32)(s32)(s16)(packed >> 16), extra);                   /* EquipItemAndClearAlt */
        else
            guest_call(ctx, PSO3_TCFigureHumor_EquipItemAndClearAlt, player, (u32)(s32)(s16)item, 0xFFFFFFFFu, 0xFFFFFFFFu, extra);
        /* store the controller value (as an integer) in the figure */
        guest_call(ctx, PSO3_TObjPlayer_GetControllerOrFlags, player);                                   /* GetControllerOrFlags -> f1 */
        u64 converted;
        if (ppc_fctiw(ctx, ctx->fpr[1], true, &converted)) {
            union {u64 u; double d;} value = {converted}; ctx->fpr[0] = value.d;
        }
        union {double d; u64 u;} bits = {ctx->fpr[0]};
        g_w32(ctx, sp + STK_HUMOR_FCTIW, (u32)(bits.u >> 32)); g_w32(ctx, sp + STK_HUMOR_FCTIW_LO, (u32)bits.u);
        ctx->gpr[3] = player;
        g_w16(ctx, self + HUMOR_CONTROLLER_FLAGS, g_u32(ctx, sp + STK_HUMOR_FCTIW_LO));
        /* pick the pose scale from the controller value (a jump table in the original) */
        const u32 value = guest_call(ctx, PSO3_TObjPlayer_Controller_GetValue, player);                 /* Controller_GetValue */
        const u32 idx = (u32)(s32)(s16)value;
        if (idx <= 0x12) {
            ctx->gpr[3] = G_SWITCHDATA_D_0DC4;                                          /* lis -0x7fb9; addi 0xdc4: jump table base */
            u32 off;
            switch (idx) {
                case 0: off = HUMOR_POOL_0_6; break;
                case 7: case 8: case 9: off = HUMOR_POOL_M0_2; break;
                case 10: case 11: case 12: off = HUMOR_POOL_0_1; break;
                case 13: off = HUMOR_POOL_0_5; break;
                case 17: off = HUMOR_POOL_M0_3; break;
                case 18: off = HUMOR_POOL_0_3; break;
                default: off = HUMOR_POOL_0_2; break;   /* 1-6, 14-16 */
            }
            set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - off));
            write_f32(ctx, self + HUMOR_POSE_SCALE, ctx->fpr[0]);
        }
    } else {
        ctx->gpr[3] = player;
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* TCFigureWolf fields */
enum { WOLF_FLOAT_53C = 0x53C, WOLF_VARIANT = 0x540 };                         /* u32 0..3: which wolf (picked from the card id) */
#define WOLF_F32_ZERO CONST_POOL_BELOW(0x442C)         /* f32 0.0 (stored at +0x53C) */
#define WOLF_INSTANCE_COUNT G_WOLF_INSTANCE_COUNT        /* u32: number of wolf figures created */
#define WOLF_VARIANT_COUNTS G_WOLF_VARIANT_COUNTS                /* u32[4]: number of wolf figures per variant */
/** 80209878 PSO3_TCFigureWolf_Ctor (72 instructions). Constructs the Wolf figure, picks its variant from the card slot id and counts the instance. */
void port_TCFigureWolf_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* base constructor, vtable and fixed fields */
    guest_call(ctx, PSO3_TCFigureCreatureBase_Ctor, self);                                         /* CreatureBase_Ctor */
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCFigureWolf);                                       /* lis -0x7fb9; addi 0x2fe4 */
    g_w32(ctx, self, g_u32(ctx, G_VTABLE_PTR_TCFIGURE_WOLF));
    g_w16(ctx, self + FIG_EXTENT_A, 0x14);
    g_w32(ctx, self + FIG_VALUE_538, 0xD);
    set_fpr(ctx, 0, g_f32(ctx, WOLF_F32_ZERO));
    write_f32(ctx, self + WOLF_FLOAT_53C, ctx->fpr[0]);
    g_w16(ctx, self + FIG_REACH, 0xA);
    /* the card id of the slot decides the variant and the 1EC value */
    ctx->gpr[3] = guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC, self, 0xFFFFFFFFu);              /* GetCardSlotObj */
    ctx->gpr[3] = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, ctx->gpr[3]);                    /* CardSlot_GetSubD8 */
    const s32 id = g_s16(ctx, ctx->gpr[3] + 6);
    u32 variant, arg;
    if (id == 0x1CD) { variant = 2; arg = 7; }
    else if (id == 0x1CE) { variant = 3; arg = 8; }
    else if (id == 0x59) { variant = 0; arg = 7; }
    else { variant = 1; arg = 8; }
    g_w32(ctx, self + WOLF_VARIANT, variant);
    guest_call(ctx, PSO3_TCFigureCreatureBase_Set_1EC, self, arg);                                    /* CreatureBase_Set_1EC */
    /* count the instance, in total and per variant */
    g_w32(ctx, WOLF_INSTANCE_COUNT, g_u32(ctx, WOLF_INSTANCE_COUNT) + 1);
    /* lis -0x7fb3; addi 0x6be8 */
    const u32 counter = WOLF_VARIANT_COUNTS + (g_u32(ctx, self + WOLF_VARIANT) << 2);
    g_w32(ctx, counter, g_u32(ctx, counter) + 1);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* deck card module table */
#define MODULE_TABLE G_MODULE_TABLE                    /* table of 0x18-byte module entries, ends at the entry whose +8 is 0 */
#define MODULES_INIT_DONE G_MODULES_INIT_DONE       /* s32: the one-time init has run */
enum {
    MODULE_USE_COUNT = 0x10,        /* s32: how many card client slots use the module */
    MODULE_ENTRY_SIZE = 0x18,
    MODULE_CLIENT_COUNT = 4,        /* card clients scanned */
    CARDCLIENT_MODULE_IDS = 0x14,   /* s16[31]: module ids used by the client */
    CARDCLIENT_MODULE_ID_COUNT = 0x1F,
};
/** 80212334 PSO3_SysInit_DeckCardModules_Init (71 instructions). One-time init: counts module uses from the four card clients, then runs/clears module entries in the 0x80473134 table. */
void port_SysInit_DeckCardModules_Init(CPUState* ctx) {
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 mod, ent, cnt;
    /* one-time init: skip when it already ran */
    if (g_s32(ctx, MODULES_INIT_DONE) != 0) goto done;
    guest_call(ctx, PSO3_TBinModel_LoadAndGetEntry);
    ctx->gpr[3] = 0x80470000u;
    /* count, for every module id of the four card clients, how many times the module is used */
    ctx->gpr[28] = 0;
    ctx->gpr[30] = MODULE_TABLE /* lis -0x7fb9; addi 0x3134 */;
    do {
        ctx->gpr[29] = guest_call(ctx, PSO3_CardClient_GetField18C, (u32)(s32)(s16)ctx->gpr[28]);
        if (ctx->gpr[29] != 0) {
            ctx->gpr[27] = 0;
            ctx->gpr[31] = 0;
            do {
                const u32 id = (u32)(s32)g_s16(ctx, ctx->gpr[29] + ctx->gpr[31] + CARDCLIENT_MODULE_IDS);
                mod = guest_call(ctx, PSO3_ModuleTable_FindById, ctx->gpr[30], id);
                cnt = g_u32(ctx, mod + MODULE_USE_COUNT);
                ctx->gpr[27]++;
                ctx->gpr[31] += 2;
                g_w32(ctx, mod + MODULE_USE_COUNT, cnt + 1);
            } while ((s32)ctx->gpr[27] < CARDCLIENT_MODULE_ID_COUNT);
        }
        ctx->gpr[28]++;
    } while ((s32)ctx->gpr[28] < MODULE_CLIENT_COUNT);
    /* walk the module table: a module that is in use and has no other entry with the same function in use gets its function called, the others are cleared */
    ctx->gpr[3] = 0x80470000u /* lis -0x7fb9 */;
    ctx->gpr[29] = MODULE_TABLE /* lis -0x7fb9; addi 0x3134 */;
    while (g_u32(ctx, ctx->gpr[29] + 8) != 0) {
        if ((s32)g_u32(ctx, ctx->gpr[29] + MODULE_USE_COUNT) > 0) {
            ent = ctx->gpr[29] + MODULE_ENTRY_SIZE;
            while (g_u32(ctx, ent + 8) != 0) {
                ctx->gpr[3] = g_u32(ctx, ent);
                if (ctx->gpr[3] == g_u32(ctx, ctx->gpr[29]) && (s32)g_u32(ctx, ent + MODULE_USE_COUNT) > 0) { ent = 0; break; }
                ent += MODULE_ENTRY_SIZE;
            }
            if (ent != 0) {
                const u32 method = g_u32(ctx, ctx->gpr[29]);
                ctx->gpr[12] = method; ctx->ctr = method;
                guest_call(ctx, method, ctx->gpr[3]);   /* CHECK: r3 argument is a leftover (last loaded table word or 0x80470000) */
            } else {
                g_w32(ctx, ctx->gpr[29] + MODULE_USE_COUNT, 0);
            }
        }
        ctx->gpr[29] += MODULE_ENTRY_SIZE;
    }
    g_w32(ctx, MODULES_INIT_DONE, 1);
done:
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* deck fields */
enum {
    DECK_FLAG_D = 0x0D,         /* u8: flag byte, set to 1 by the constructor (name as in sys/layout_elem.c) */
    DECK_SLOT_COUNT = 0x10,     /* s32: number of slots */
    DECK_SLOTS = 0x18,          /* slot entries, DECK_SLOT_SIZE bytes each; the first word is 0 for an empty slot */
    DECK_SLOT_SIZE = 8,
    DECK_ORDER = 0x10C,         /* u16[]: card handles in draw order */
    DECK_ORDER_COUNT = 0x14C,   /* u32: number of filled entries of DECK_ORDER */
};
/** 80235F20 PSO3_Deck_RebuildOrder (71 instructions). Rebuilds the deck draw order: non-empty slots first, then empty slots, then shuffles. */
void port_Deck_RebuildOrder(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* flagged deck: slots with state 4 become empty again */
    if ((s8)g_u8(ctx, self + DECK_FLAG_D) != 0) {
        for (u32 i = 0; (s32)i < g_s32(ctx, self + DECK_SLOT_COUNT); i++) {
            const u32 off = self + i * DECK_SLOT_SIZE + DECK_SLOTS;
            if (g_u32(ctx, off) == 4) g_w32(ctx, off, 0);
        }
    }
    /* pass 1: card handles of the non-empty slots go first */
    ctx->gpr[28] = 0;
    ctx->gpr[29] = 0;
    g_w32(ctx, self + DECK_ORDER_COUNT, 0);
    while ((s32)ctx->gpr[28] < g_s32(ctx, self + DECK_SLOT_COUNT)) {
        if (g_u32(ctx, self + ctx->gpr[29] + DECK_SLOTS) != 0) {
            const u32 handle = guest_call(ctx, PSO3_Deck_MakeCardHandle, self, ctx->gpr[28]);
            const u32 n = g_u32(ctx, self + DECK_ORDER_COUNT);
            g_w32(ctx, self + DECK_ORDER_COUNT, n + 1);
            g_w16(ctx, self + (n << 1) + DECK_ORDER, handle);
        }
        ctx->gpr[28]++;
        ctx->gpr[29] += DECK_SLOT_SIZE;
    }
    ctx->gpr[28] = 0;
    ctx->gpr[29] = 0;
    ctx->gpr[30] = g_u32(ctx, self + DECK_ORDER_COUNT) << 1;
    while ((s32)ctx->gpr[28] < g_s32(ctx, self + DECK_SLOT_COUNT)) {
        if (g_u32(ctx, self + ctx->gpr[29] + DECK_SLOTS) == 0) {
            const u32 handle = guest_call(ctx, PSO3_Deck_MakeCardHandle, self, ctx->gpr[28]);
            g_w16(ctx, self + ctx->gpr[30] + DECK_ORDER, handle);
            ctx->gpr[30] += 2;
        }
        ctx->gpr[28]++;
        ctx->gpr[29] += DECK_SLOT_SIZE;
    }
    /* then shuffle the order */
    guest_call(ctx, PSO3_Deck_ShuffleOrder, self);
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* card set fields and the "slots reset" packet */
enum {
    CARDSET_ID = 0x40,          /* s16: id written to the packet */
    CARDSET_MAIN_CARD = 0x1C,   /* -> the main card (0 = missing) */
    CARDSET_SLOT_CARDS = 0x20,  /* u32[8]: -> the slot cards */
    CARDSET_SLOT_COUNT = 8,
    CARDSET_STATES = 0x4A4,     /* per card (main = 0, slot n = n): 0x100-byte state block */
    CARDSET_REFS = 0xDA4,       /* per card: 0x74-byte reference block */
    CARDSET_REF_SIZE = 0x74,
    CARDSET_BATTLE = 0x1ED4,    /* -> the battle the packet is sent to */
    STK_RESET_PKT = 8,          /* packet: header, then slot id byte, then the mask of reset slots (u16) */
    STK_RESET_PKT_ID = 0x10,
    STK_RESET_PKT_MASK = 0x12,
};
/** 8023A134 PSO3_CardSet_ReplicateAll (64 instructions). Replicates the main card and 8 slot cards, resets missing ones and sends one event packet listing the reset slots. */
void port_CardSet_ReplicateAll(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r26 = ctx->gpr[26];
    const u32 saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[26] = self;
    ctx->gpr[27] = arg4;
    ctx->gpr[29] = 0;
    /* main card: replicate it, or reset its state (bit 0 of the reset mask) when it is missing */
    ctx->gpr[3] = g_u32(ctx, self + CARDSET_MAIN_CARD);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_Card_ReplicateState_80237794, ctx->gpr[3], arg4);
    } else {
        ctx->gpr[29] |= 1;
        guest_call(ctx, PSO3_CardState_ResetAndZero, self + CARDSET_STATES);
        guest_call(ctx, PSO3_CardRef_ResetAndZero, self + CARDSET_REFS);
    }
    /* the eight slot cards the same way (bit n+1 of the mask) */
    ctx->gpr[28] = 0;
    ctx->gpr[31] = 0;
    ctx->gpr[30] = 1;
    do {
        ctx->gpr[3] = g_u32(ctx, self + ctx->gpr[31] + CARDSET_SLOT_CARDS);
        if (ctx->gpr[3] != 0) {
            guest_call(ctx, PSO3_Card_ReplicateState_80237794, ctx->gpr[3], arg4);
        } else {
            const u32 slot = ctx->gpr[28] + 1;
            ctx->gpr[29] |= 1u << (slot & 63);
            guest_call(ctx, PSO3_CardState_ResetAndZero, self + (slot << 8) + CARDSET_STATES);
            guest_call(ctx, PSO3_CardRef_ResetAndZero, self + slot * CARDSET_REF_SIZE + CARDSET_REFS);
        }
        ctx->gpr[28]++;
        ctx->gpr[31] += 4;
    } while ((s32)ctx->gpr[28] < CARDSET_SLOT_COUNT);
    /* send one event packet naming the reset slots, unless the battle batches replication */
    if ((s32)ctx->gpr[29] != 0) {
        ctx->gpr[3] = g_u32(ctx, self + CARDSET_BATTLE);
        if (guest_call(ctx, PSO3_Battle_IsReplicationBatched_8023DBBC, ctx->gpr[3]) == 0) {
            guest_call(ctx, PSO3_GetGlobalByte6CCC_Thunk16, sp + STK_RESET_PKT);
            g_w8(ctx, sp + STK_RESET_PKT_ID, (u32)g_s16(ctx, self + CARDSET_ID));
            g_w16(ctx, sp + STK_RESET_PKT_MASK, ctx->gpr[29]);
            guest_call(ctx, PSO3_ByteSwap16At2And16Alt38, sp + STK_RESET_PKT);
            guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, g_u32(ctx, self + CARDSET_BATTLE), sp + STK_RESET_PKT);
        }
    }
    ctx->gpr[26] = saved_r26;
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* TCardServer fields; LOBBY_ = the record at SRV_RULES */
enum {
    SRV_STARTED = 0x38,           /* s8: state byte (0 = lobby phase) */
    SRV_PHASE = 0x3C,      /* u32: result of the last ready check: 0 no players, 1 not all decks in, 2 empty slots differ, 3 all ready */
    SRV_RULES = 0xDDC,          /* -> lobby record (decks and ready flags) */
    SRV_SESSIONS = 0xE00,        /* u32[4]: -> the player objects */
    SRV_RULES_CACHE = 0xDE8,    /* 0x18 bytes: the rules packet body sent last */
    SRV_DECK_RULES = 0x1B44,    /* -> the deck rules object (validates decks, holds the result code) */
    DECK_RULES_RESULT = 0x88,   /* s32: result code of the last deck / card request */
    LOBBY_PLAYER_COUNT = 0x130, /* s8: players expected */
    LOBBY_EMPTY_COUNT = 0x134,  /* s8: empty deck slots expected */
    LOBBY_READY_COUNT = 0x400,  /* u8: decks received so far */
    LOBBY_DEMO_RECORD = 0x20,   /* the demo record sent with the decks */
    LOBBY_SLOT_RECORDS = 0x290, /* deck records, LOBBY_SLOT_RECORD_SIZE bytes each (4) */
    LOBBY_SLOT_RECORD_SIZE = 0x58,
    LOBBY_SLOT_DECK_STATE = 0x2A0,  /* u32 per slot (LOBBY_SLOT_RECORDS + 0x10 of the record): 0 = the slot is empty */
};
/** 80240A28 PSO3_TCardServer_CheckAllReady (60 instructions). Checks the lobby's ready state, records the result code in self+0x3C, broadcasts the rules if changed and returns 1 only when everyone is ready. */
void port_TCardServer_CheckAllReady(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* not in the lobby phase: nothing to check */
    if ((s8)g_u8(ctx, self + SRV_STARTED) != 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 lobby = g_u32(ctx, self + SRV_RULES);
        const s32 count = g_s8(ctx, lobby + LOBBY_PLAYER_COUNT);
        if (count == 0) {
            g_w32(ctx, self + SRV_PHASE, 0);
            guest_call(ctx, PSO3_TCardServer_BroadcastRulesIfChanged_80241D94, self, 0);
            ctx->gpr[3] = 0;
        } else if (count != g_s8(ctx, lobby + LOBBY_READY_COUNT)) {
            g_w32(ctx, self + SRV_PHASE, 1);
            guest_call(ctx, PSO3_TCardServer_BroadcastRulesIfChanged_80241D94, self, 0);
            ctx->gpr[3] = 0;
        } else {
            /* count the deck slots that are empty; they must match the expected number */
            s32 empty = 0;
            for (u32 i = 0; i < 4; i++)
                if (g_u32(ctx, lobby + i * LOBBY_SLOT_RECORD_SIZE + LOBBY_SLOT_DECK_STATE) == 0) empty++;
            if (empty != g_s8(ctx, lobby + LOBBY_EMPTY_COUNT)) {
                g_w32(ctx, self + SRV_PHASE, 2);
                guest_call(ctx, PSO3_TCardServer_BroadcastRulesIfChanged_80241D94, self, 0);
                ctx->gpr[3] = 0;
            } else {
                g_w32(ctx, self + SRV_PHASE, 3);
                guest_call(ctx, PSO3_TCardServer_BroadcastRulesIfChanged_80241D94, self, 0);
                ctx->gpr[3] = 1;
            }
        }
    }
    port_frame_leave(ctx, 0x10);
}

enum {   /* the all-decks packet built on the stack */
    STK_DECKS_PKT = 0x14C,      /* header, 4 ready bytes at +8, 4 deck records at +0xC */
    DECKS_PKT_READY = 8,
    DECKS_PKT_RECORDS = 0xC,
    DECKS_PKT_REC_SLOT_ID = 0x1C,   /* record +0x10: set to -1 for an empty slot */
    STK_DECKS_CMD = 8,          /* command message (BattleCmdHandler_05) */
    STK_DECKS_DEMO = 0x10,      /* the demo record copied into the message */
};
/** 802412F0 PSO3_Battle_SendAllPlayerDecks (67 instructions). If the local side controls the battle, builds and sends the four player deck records and the demo record. */
void port_Battle_SendAllPlayerDecks(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x2D0);
    ctx->gpr[28] = self;
    if (guest_call(ctx, PSO3_Battle_CanLocalControl, self) != 0) {
        /* only the side that controls the battle sends: build the packet of the four deck records */
        const u32 buf = sp + STK_DECKS_PKT;
        guest_call(ctx, PSO3_GetGlobalByte6CCC_Thunk5, buf);
        u32 i = 0, off = 0;
        ctx->gpr[29] = 0; ctx->gpr[31] = 0;
        do {
            if (guest_call(ctx, PSO3_Table_GetSlotByte, self, (u32)(s32)(s16)i) != 0) {
                g_w8(ctx, buf + i + DECKS_PKT_READY, 1);
                guest_call(ctx, PSO3_BattleEventRec_CopyB, buf + off + DECKS_PKT_RECORDS, g_u32(ctx, self + SRV_RULES) + off + LOBBY_SLOT_RECORDS);
            } else {
                const u32 rec = buf + off;
                ctx->gpr[30] = rec;
                g_w8(ctx, buf + i + DECKS_PKT_READY, 0);
                guest_call(ctx, SDK_memset, rec + DECKS_PKT_RECORDS, 0, LOBBY_SLOT_RECORD_SIZE);
                g_w32(ctx, rec + DECKS_PKT_REC_SLOT_ID, 0xFFFFFFFFu);
            }
            i++; off += LOBBY_SLOT_RECORD_SIZE;
            ctx->gpr[29] = i; ctx->gpr[31] = off;
        } while ((s32)i < 4);
        /* send the decks, then the command message with the demo record */
        guest_call(ctx, PSO3_ByteSwap16At2And32Alt37, buf);
        guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, self, buf);
        guest_call(ctx, PSO3_BattleCmdHandler_05, sp + STK_DECKS_CMD);
        guest_call(ctx, PSO3_TCardDemo_CopyRecord, sp + STK_DECKS_DEMO, g_u32(ctx, self + SRV_RULES) + LOBBY_DEMO_RECORD);
        guest_call(ctx, PSO3_ByteSwap16At2And32And16Alt6, sp + STK_DECKS_CMD);
        guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, self, sp + STK_DECKS_CMD);
        guest_call(ctx, PSO3_Player_PublishState_Thunk, self, 0);
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x2D0);
}

enum {   /* received deck packet (pkt) and lobby per-slot fields */
    DECKPKT_SLOT = 0x10,        /* s16: player slot 0..3 */
    DECKPKT_FLAG = 0x12,        /* u8 stored into the lobby (+0x3F6 + slot*3) */
    DECKPKT_RECORD = 0x14,      /* deck record copied into the lobby */
    DECKPKT_DECK = 0x28,        /* the deck itself (validated and fixed up in place) */
    LOBBY_SLOT_FLAGS = 0x3F4,   /* 3 bytes per slot: [0] deck present, [2] DECKPKT_FLAG */
};
/** 802413FC PSO3_Battle_ValidateAndSendDecks (78 instructions). Validates a received deck, stores it in the player slot, recounts ready slots and sends all decks. */
void port_Battle_ValidateAndSendDecks(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[31] = self; ctx->gpr[29] = pkt;
    if (guest_call(ctx, PSO3_Battle_CanLocalControl, self) != 0 && g_u32(ctx, self + CARDSRV_WORD_24) == 0) {   /* CanLocalControl */
        /* byte-swap the packet; accept it only in the lobby phase and for a slot 0..3 */
        guest_call(ctx, PSO3_ByteSwap16At2And16Alt19, pkt);                                      /* ByteSwap16At2And16Alt19 */
        int store = 1;
        if (g_s8(ctx, self + SRV_STARTED) == 0 && g_u32(ctx, self + SRV_PHASE) != 3 && g_u32(ctx, self + SRV_PHASE) != 4) {
            const s32 slot = g_s16(ctx, pkt + DECKPKT_SLOT);
            ctx->gpr[30] = (u32)slot;
            if (slot < 0 || slot >= 4) store = 0;
            else {
                guest_call(ctx, PSO3_Battle_ValidateDeckServer, g_u32(ctx, self + SRV_DECK_RULES), pkt + DECKPKT_DECK, 0);  /* ValidateDeckServer */
                guest_call(ctx, PSO3_Deck_SubstituteRestrictedCards, g_u32(ctx, self + SRV_DECK_RULES), pkt + DECKPKT_DECK);     /* SubstituteRestrictedCards */
                guest_call(ctx, PSO3_BattleEventRec_CopyB, g_u32(ctx, self + SRV_RULES) + (u32)slot * LOBBY_SLOT_RECORD_SIZE + LOBBY_SLOT_RECORDS, pkt + DECKPKT_RECORD);
                const u32 off3 = (u32)slot * 3;
                g_w8(ctx, g_u32(ctx, self + SRV_RULES) + off3 + LOBBY_SLOT_FLAGS, 1);
                g_w8(ctx, g_u32(ctx, self + SRV_RULES) + off3 + LOBBY_SLOT_FLAG_DECKPKT, g_u8(ctx, pkt + DECKPKT_FLAG));
                guest_call(ctx, PSO3_Card_SetSlotFlag3f5, self, (u32)slot);                  /* Card_SetSlotFlag3f5 */
            }
        }
        /* recount the received decks, then send all decks and re-check readiness */
        if (store) {
            g_w8(ctx, g_u32(ctx, self + SRV_RULES) + LOBBY_READY_COUNT, 0);
            ctx->gpr[30] = 0;
            do {
                if (guest_call(ctx, PSO3_Table_GetSlotByte, self, (u32)(s32)(s16)ctx->gpr[30]) != 0) {   /* Table_GetSlotByte */
                    const u32 base = g_u32(ctx, self + SRV_RULES);
                    g_w8(ctx, base + LOBBY_READY_COUNT, g_u8(ctx, base + LOBBY_READY_COUNT) + 1);
                }
                ctx->gpr[30]++;
            } while ((s32)ctx->gpr[30] < 4);
            guest_call(ctx, PSO3_Battle_SendAllPlayerDecks, self);                                 /* SendAllPlayerDecks */
            guest_call(ctx, PSO3_TCardServer_CheckAllReady, self);                                 /* CheckAllReady */
        }
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum {   /* set-card request packet (pkt) and reply message on the stack */
    SETCARD_PKT_ID = 8,         /* request id echoed in the reply */
    SETCARD_PKT_SLOT = 0x10,    /* s16: player slot 0..3 */
    SETCARD_PKT_HAND = 0x12,    /* s16: hand index (-1 = invalid) */
    SETCARD_PKT_ARG_A = 0x14,
    SETCARD_PKT_ARG_B = 0x16,
    SETCARD_PKT_DATA = 0x18,
    STK_REPLY = 8,              /* reply message: header, echoed id at +8, result byte at +0xC */
    STK_REPLY_ID = 0x10,
    STK_REPLY_RESULT = 0x14,
    ERR_BAD_STATE = -0x5D,      /* result codes stored in DECK_RULES_RESULT */
    ERR_BAD_REQUEST = -0x78,
    ERR_NO_PLAYER = -0x72,
};
/** 802418AC PSO3_Player_SetCardFromHandAndSend (70 instructions). Validates a set-card request, applies it to the player, stores the result code and sends the event packet. */
void port_Player_SetCardFromHandAndSend(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self; ctx->gpr[29] = pkt;
    if (guest_call(ctx, PSO3_Battle_CanLocalControl, self) != 0) {                              /* CanLocalControl */
        /* validate: right server state, valid hand index and slot; otherwise the error code goes to the reply */
        u32 err = 0;
        if (g_u8(ctx, self + SRV_STARTED) != 3) err = (u32)ERR_BAD_STATE;
        if (g_u32(ctx, self + SRV_TURN_PHASE) != 2) err = (u32)ERR_BAD_STATE;
        ctx->gpr[30] = err;
        guest_call(ctx, PSO3_ByteSwap16At2And16Alt11, pkt);                                      /* ByteSwap16At2And16Alt11 */
        if (g_s16(ctx, pkt + SETCARD_PKT_HAND) == -1) err = (u32)ERR_BAD_REQUEST;
        const s32 slot = g_s16(ctx, pkt + SETCARD_PKT_SLOT);
        if (slot < 0 || slot >= 4) err = (u32)ERR_BAD_REQUEST;
        ctx->gpr[30] = err;
        if (err != 0) {
            g_w32(ctx, g_u32(ctx, self + SRV_DECK_RULES) + DECK_RULES_RESULT, err);
        } else {
            /* valid: apply the card to the slot player */
            g_w32(ctx, g_u32(ctx, self + SRV_DECK_RULES) + DECK_RULES_RESULT, 0);
            const u32 player = g_u32(ctx, self + ((u32)slot << 2) + SRV_SESSIONS);
            ctx->gpr[3] = player;
            if (player)
                guest_call(ctx, PSO3_Player_SetCardFromHand, player, (u32)g_s16(ctx, pkt + SETCARD_PKT_HAND), (u32)g_s16(ctx, pkt + SETCARD_PKT_ARG_A),
                           pkt + SETCARD_PKT_DATA, (u32)g_s16(ctx, pkt + SETCARD_PKT_ARG_B), 0);         /* Player_SetCardFromHand */
            else
                g_w32(ctx, g_u32(ctx, self + SRV_DECK_RULES) + DECK_RULES_RESULT, (u32)ERR_NO_PLAYER);
        }
        /* reply with the request id and the result code */
        guest_call(ctx, PSO3_BattleMsg1E_Init, sp + STK_REPLY);                                   /* BattleMsg1E_Init */
        g_w32(ctx, sp + STK_REPLY_ID, g_u32(ctx, pkt + SETCARD_PKT_ID));
        g_w8(ctx, sp + STK_REPLY_RESULT, g_u32(ctx, g_u32(ctx, self + SRV_DECK_RULES) + DECK_RULES_RESULT));
        guest_call(ctx, PSO3_Pkt_ByteSwapHdr16_32, sp + STK_REPLY);                                   /* Pkt_ByteSwapHdr16_32 */
        guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, self, sp + STK_REPLY);                             /* Battle_SendEventPacket */
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

enum {   /* return-card request (req) */
    RETURN_REQ_ID = 8,          /* request id echoed in the reply */
    RETURN_REQ_SLOT = 0x10,     /* s16: player slot 0..3 */
    RETURN_REQ_HAND = 0x12,     /* s16: hand index */
    PLAYER_FLAGS = 0x248,       /* player object: flag word */
    PLAYER_FLAG_RETURN_REFUSED = 0x80,   /* the player may not return cards (error -0x70) */
};
/* Battle fields (named in readability round 3). */
enum {
    BATTLE_PHASE = 0x2C,   /* s32 battle phase (checked == 5 here) */
};

/** 802419C4 PSO3_Battle_SendReturnCardMsg (64 instructions). Validates a return-card request, returns the hand card to the deck and sends the result packet. */
void port_Battle_SendReturnCardMsg(CPUState* ctx) {
    const u32 self = ctx->gpr[3], req = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    u32 r, plr;
    s32 idx;
    ctx->gpr[29] = self; ctx->gpr[30] = req;
    r = guest_call(ctx, PSO3_Battle_CanLocalControl, self);
    if (r == 0) { ctx->gpr[3] = r; goto done; }
    /* validate the request (server state, slot, player present and allowed); r31 is the result code */
    ctx->gpr[31] = 0;
    if (g_u8(ctx, self + SRV_STARTED) != 3) ctx->gpr[31] = (u32)ERR_BAD_STATE;
    if ((s32)g_u32(ctx, self + BATTLE_PHASE) != 5) ctx->gpr[31] = (u32)ERR_BAD_STATE;
    guest_call(ctx, PSO3_ByteSwap16At2And16Alt17, req);
    idx = (s32)g_s16(ctx, req + RETURN_REQ_SLOT);
    ctx->gpr[3] = (u32)idx;
    if (idx < 0 || idx >= 4) ctx->gpr[31] = (u32)ERR_BAD_REQUEST;
    if (ctx->gpr[31] == 0) {
        /* return the hand card to the deck; result 1 = failed */
        const u32 base = self + ((u32)idx << 2);
        ctx->gpr[31] = base;
        plr = g_u32(ctx, base + SRV_SESSIONS);
        ctx->gpr[3] = plr;
        if (plr == 0) {
            ctx->gpr[31] = (u32)ERR_NO_PLAYER;
        } else if (g_u32(ctx, plr + PLAYER_FLAGS) & PLAYER_FLAG_RETURN_REFUSED) {
            ctx->gpr[31] = (u32)-0x70;
        } else {
            r = guest_call(ctx, PSO3_Player_ReturnHandCardToDeck_8023C4F0, plr, (u32)(s32)g_s16(ctx, req + RETURN_REQ_HAND));
            ctx->gpr[31] = ((1u - r) != 0) ? 1u : 0u;
            guest_call(ctx, PSO3_Player_PublishState_8023BD98, g_u32(ctx, base + SRV_SESSIONS), 0);
        }
    }
    /* reply with the request id and the result code */
    guest_call(ctx, PSO3_BattleMsg1E_Init, sp + STK_REPLY);
    g_w32(ctx, sp + STK_REPLY_ID, g_u32(ctx, req + RETURN_REQ_ID));
    g_w8(ctx, sp + STK_REPLY_RESULT, ctx->gpr[31]);
    guest_call(ctx, PSO3_Pkt_ByteSwapHdr16_32, sp + STK_REPLY);
    guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, self, sp + STK_REPLY);
done:
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

enum {   /* rules packet on the stack: header at +8, 0x18-byte body at +0x10 */
    STK_RULES_PKT = 8,
    STK_RULES_BODY = 0x10,
    RULES_BODY_SIZE = 0x18,
    RULES_BODY_PLAYER_IDS = 0x1C,   /* packet +0x1C + i: id of player i (0xFF = none) */
};
/** 80241D94 PSO3_TCardServer_BroadcastRulesIfChanged (74 instructions). Builds the rules packet from the server state and broadcasts it if it differs from the cached copy (or forced). */
void port_TCardServer_BroadcastRulesIfChanged(CPUState* ctx) {
    const u32 self = ctx->gpr[3], force = ctx->gpr[4];
    const u32 saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    u32 i, p;
    ctx->gpr[28] = self; ctx->gpr[29] = force;
    guest_call(ctx, PSO3_GetGlobalByte6CCC_Thunk14, sp + STK_RULES_PKT);
    ctx->gpr[31] = sp + STK_RULES_BODY; ctx->gpr[25] = sp + STK_RULES_PKT; ctx->gpr[30] = 0; ctx->gpr[27] = 0; ctx->gpr[26] = 0xFFFFFFFFu;
    /* fill the packet body from the server fields */
    g_w16(ctx, sp + STK_RULES_BODY, g_u32(ctx, self + SRV_TURN_COUNT));
    g_w8(ctx, sp + 0x12, g_u32(ctx, self + SRV_TURN_PHASE));
    g_w8(ctx, sp + 0x13, g_u32(ctx, self + SRV_SIDE_FLAG));
    g_w8(ctx, sp + 0x14, g_u32(ctx, self + CARDSRV_NEXT_PLAYER));
    g_w8(ctx, sp + 0x15, g_u8(ctx, self + CARDSRV_BYTE_40));
    g_w8(ctx, sp + 0x16, g_u8(ctx, self + SRV_STARTED));
    g_w8(ctx, sp + 0x17, g_u32(ctx, self + SRV_PHASE));
    g_w32(ctx, sp + 0x18, g_u32(ctx, self + SERVER_TEAM_POOL));
    g_w32(ctx, sp + 0x1C, g_u32(ctx, self + SERVER_TEAM_POOL + 4));
    g_w8(ctx, sp + 0x20, g_u32(ctx, self + SERVER_TEAM_LEVEL));
    g_w8(ctx, sp + 0x21, g_u32(ctx, self + SERVER_TEAM_LEVEL + 4));
    g_w8(ctx, sp + 0x22, g_u32(ctx, self + SRV_SIDE_FIRST));
    g_w8(ctx, sp + 0x23, g_u8(ctx, self + SERVER_BYTE_1B94));
    /* the id of every player (0xFF for an empty slot) */
    for (i = 0; (s32)i < 4; i++) {
        p = g_u32(ctx, self + SRV_SESSIONS + i * 4);
        ctx->gpr[3] = p;
        if (p != 0) {
            ctx->gpr[3] = guest_call(ctx, PSO3_Object_Get44D, p);
            g_w8(ctx, sp + STK_RULES_PKT + i + RULES_BODY_PLAYER_IDS, ctx->gpr[3]);
        } else {
            g_w8(ctx, sp + STK_RULES_PKT + i + RULES_BODY_PLAYER_IDS, 0xFF);
        }
        ctx->gpr[30] = i + 1;
        ctx->gpr[27] = (i + 1) * 4;
    }
    /* send only when the body differs from the cached copy (or forced) */
    ctx->gpr[3] = guest_call(ctx, SDK_memcmp, self + SRV_RULES_CACHE, sp + STK_RULES_BODY, RULES_BODY_SIZE);
    if (ctx->gpr[3] != 0 || force != 0) {
        guest_call(ctx, PSO3_Struct18_CopyMixed, self + SRV_RULES_CACHE, sp + STK_RULES_BODY);
        guest_call(ctx, PSO3_ByteSwap16At2And32And16Alt5, sp + STK_RULES_PKT);
        guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, self, sp + STK_RULES_PKT);
    }
    ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x50);
}

/* aim table: 4 entries of AIM_ENTRY_SIZE bytes */
#define AIM_TABLE G_AIM_TABLE
#define AIM_I2F_BIAS G_AIM_I2F_BIAS            /* f64 4503601774854144.0 (2^52 + 2^31): bias for the signed int -> float conversion */
#define AIM_ANGLE_UNIT G_AIM_ANGLE_UNIT          /* f64 0.0054931640625 = 360 / 65536: angle units -> degrees */
enum {
    AIM_ENTRY_SIZE = 0x58,
    AIM_TABLE_BYTES = 0x160,        /* 4 entries */
    AIM_ENTRY_MODE = 0,             /* u32 */
    AIM_ENTRY_EXTRA = 4,            /* u32 */
    AIM_ENTRY_VEC_A = 8,            /* vec3 */
    AIM_ENTRY_VEC_B = 0x14,         /* vec3 */
    AIM_ENTRY_ANGLE = 0x20,         /* f32: aim angle in degrees */
    STK_AIM_QUERY = 8,              /* s32 angle returned by QueryOut14 */
    STK_AIM_I2F = 0x10,             /* the int -> double conversion (high word, then low word) */
    STK_AIM_I2F_LO = 0x14,
};
/** 80253514 PSO3_TCFigureCreature_InitAim (67 instructions). Clears the aim table, fills slot entry idx with the vectors and aim angle, then starts the next attack aim and camera mode. */
void port_TCFigureCreature_InitAim(CPUState* ctx) {
    const u32 idx = ctx->gpr[3], figure = ctx->gpr[4], vecA = ctx->gpr[5], vecB = ctx->gpr[6], mode = ctx->gpr[7], extra = ctx->gpr[8];
    const u32 saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[30] = figure; ctx->gpr[29] = idx; ctx->gpr[27] = vecA;
    ctx->gpr[25] = vecB; ctx->gpr[31] = mode; ctx->gpr[26] = extra;
    /* lis -0x7fb1; addi -0x47c8 = 0x804F0000 - 0x47C8 */
    /* clear the aim table, then fill entry idx: mode, extra, the two vectors */
    guest_call(ctx, SDK_memset, AIM_TABLE, 0, AIM_TABLE_BYTES);
    const u32 off = idx * AIM_ENTRY_SIZE;
    ctx->gpr[28] = off;
    const u32 entry = AIM_TABLE + off;
    ctx->gpr[27] = entry;
    g_w32(ctx, entry, mode);
    g_w32(ctx, entry + AIM_ENTRY_EXTRA, extra);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, entry + AIM_ENTRY_VEC_A, vecA);                              /* Vec3_Copy */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, entry + AIM_ENTRY_VEC_B, vecB);
    /* with a figure: query its angle (an int in 65536ths of a turn) and store it as degrees */
    if (figure) {
        guest_call(ctx, PSO3_TCFigureCreature_QueryOut14, figure, 0, sp + STK_AIM_QUERY);                        /* QueryOut14 */
        g_w32(ctx, sp + STK_AIM_I2F, I2F_HI_WORD);
        g_w32(ctx, sp + STK_AIM_I2F_LO, g_u32(ctx, sp + STK_AIM_QUERY) ^ SIGN_FLIP);
        const double bias = read_f64(ctx, AIM_I2F_BIAS);                            /* lis -0x7fbe; addi -0x50f8 */
        const double scale = read_f64(ctx, AIM_ANGLE_UNIT);                           /* lis -0x7fbe; addi -0x5110 */
        double t = read_f64(ctx, sp + STK_AIM_I2F) - bias;
        t = scale * t;
        set_fpr(ctx, 1, bias);
        set_fpr(ctx, 2, scale);
        set_fpr(ctx, 0, (float)t);
        write_f32(ctx, AIM_TABLE + off + AIM_ENTRY_ANGLE, t);
        ctx->gpr[3] = AIM_TABLE + off;
    }
    /* aim the next attack, then switch the player's camera mode */
    guest_call(ctx, PSO3_TCFigureCreatureBase_AimNextAttack, idx, figure);                                  /* AimNextAttack */
    /* lis -0x7fb1; addi -0x64f8 = 0x804F0000 - 0x64F8 */
    ctx->gpr[3] = g_u32(ctx, G_AI_PLAYER_TABLE + (idx << 2));
    if (ctx->gpr[3])
        guest_call(ctx, PSO3_TCardCameraDirector_SetCameraMode, ctx->gpr[3], mode);                        /* TCardCameraDirector_SetCameraMode */
    ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

enum { SRVBASE_SERVER = 0x3F0, SERVER_OBJ_SIZE = 0x1F64 };   /* TCardServerBase: -> its TCardServer; size of a TCardServer */
/* TCardServerBase fields (named in readability round 3). */
enum {
    CARDSRVBASE_BYTES3_ARRAY = 0x3F4,   /* 4 records of 3 bytes, cleared by Struct_Clear3Bytes */
    CARDSRVBASE_BOARDSQUARES = 0x290,   /* 4 board squares of 0x58 bytes, cleared by BoardSquare_Clear */
    CARDSRVBASE_STATUS_ARRAY = 0x401,   /* 4 status records of 0x14 bytes, set by Struct_InitStatus */
    CARDSRVBASE_WORDS_454 = 0x454,   /* 4 words, cleared by the reset */
    CARDSRVBASE_BLOCKS_5D8 = 0x5D8,   /* 4 blocks of 0x384 bytes, memset to 0 by the reset */
};

/** 80258384 PSO3_TCardServerBase_ResetAndCreateServer (74 instructions). Deletes the current server object, clears the card/board/player blocks and creates a fresh TCardServer. */
void port_TCardServerBase_ResetAndCreateServer(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r24 = ctx->gpr[24], saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[24] = self;
    /* delete the current server object (virtual destructor, vtable +8, delete flag 1) */
    const u32 server = g_u32(ctx, self + SRVBASE_SERVER);
    if (server) {
        const u32 method = g_u32(ctx, g_u32(ctx, server + OBJ_VTABLE) + 8);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, server, 1);
        g_w32(ctx, self + SRVBASE_SERVER, 0);
    }
    /* clear the card, board and player blocks */
    guest_call(ctx, SDK_memset, self + CARDSRVBASE_BLOCK_20, 0, 0x138);
    guest_call(ctx, SDK_memset, self + CARDSRVBASE_BLOCK_158, 0, 0x138);
    g_w8(ctx, self + CARDSRVBASE_BYTE_400, 0);
    guest_call(ctx, SDK_memset, self + CARDSRVBASE_BLOCK_464, 0, 0x174);
    ctx->gpr[27] = 0; ctx->gpr[25] = 0; ctx->gpr[26] = 0; ctx->gpr[31] = 0;
    ctx->gpr[30] = 0; ctx->gpr[29] = 0; ctx->gpr[28] = 0;
    do {
        guest_call(ctx, PSO3_Struct_Clear3Bytes, self + ctx->gpr[27] + CARDSRVBASE_BYTES3_ARRAY);
        guest_call(ctx, PSO3_BoardSquare_Clear, self + ctx->gpr[28] + CARDSRVBASE_BOARDSQUARES);
        guest_call(ctx, PSO3_Struct_InitStatus, self + ctx->gpr[29] + CARDSRVBASE_STATUS_ARRAY);
        g_w32(ctx, self + ctx->gpr[30] + CARDSRVBASE_WORDS_454, ctx->gpr[26]);
        guest_call(ctx, SDK_memset, self + ctx->gpr[31] + CARDSRVBASE_BLOCKS_5D8, 0, 0x384);
        ctx->gpr[25]++;
        ctx->gpr[30] += 4;
        ctx->gpr[29] += 0x14;
        ctx->gpr[28] += 0x58;
        ctx->gpr[27] += 3;
        ctx->gpr[31] += 0x384;
    } while ((s32)ctx->gpr[25] < 4);
    /* create a fresh TCardServer */
    u32 created = guest_call(ctx, PSO3_Heap_Alloc_80134514, SERVER_OBJ_SIZE);
    if (created) created = guest_call(ctx, PSO3_TCardServer_CtorFull, created, self);
    g_w32(ctx, self + SRVBASE_SERVER, created);
    ctx->gpr[24] = saved_r24; ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

#define AIPLAN_F32_ZERO G_AIPLAN_F32_ZERO    /* f32 0.0 */
/** 80265454 PSO3_AiPlan_Reset (80 instructions). Deletes the three owned sub-objects (virtual dtor, delete flag 1) and resets all plan fields to defaults. */
void port_AiPlan_Reset(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 off, obj, method, k;
    ctx->gpr[31] = self;
    /* delete the three owned sub-objects (offsets 0, 4, 8) through their virtual destructor */
    for (off = 0; off <= 8; off += 4) {
        obj = g_u32(ctx, self + off);
        ctx->gpr[3] = obj;
        if (obj != 0) {
            method = g_u32(ctx, g_u32(ctx, obj) + 8);
            ctx->gpr[12] = method; ctx->ctr = method;
            guest_call(ctx, method, obj, 1);
            g_w32(ctx, self + off, 0);
        }
    }
    /* reset every plan field: floats to 0.0, ids to -1 / 0xFFFF, the rest to 0 */
    set_fpr(ctx, 0, g_f32(ctx, AIPLAN_F32_ZERO));
    g_w16(ctx, self + 0x1E, 0xFFFF);
    g_w16(ctx, self + HUDE_CARD, 0xFFFF);
    write_f32(ctx, self + HUDE_EXTRA_SHOWN, ctx->fpr[0]);
    write_f32(ctx, self + HUDE_AP_SHOWN, ctx->fpr[0]);
    write_f32(ctx, self + HUDE_TP_SHOWN, ctx->fpr[0]);
    write_f32(ctx, self + HUDE_HP_SHOWN, ctx->fpr[0]);
    write_f32(ctx, self + HUDE_EXTRA_FRAC, ctx->fpr[0]);
    write_f32(ctx, self + HUDE_AP_FRAC, ctx->fpr[0]);
    write_f32(ctx, self + HUDE_TP_FRAC, ctx->fpr[0]);
    write_f32(ctx, self + HUDE_HP_FRAC, ctx->fpr[0]);
    g_w32(ctx, self + HUDE_EXTRA_TIMER, 0);
    g_w32(ctx, self + HUDE_AP_TIMER, 0);
    g_w32(ctx, self + HUDE_TP_TIMER, 0);
    g_w32(ctx, self + HUDE_HP_TIMER, 0);
    write_f32(ctx, self + HUDE_SPRING_VEL, ctx->fpr[0]);
    write_f32(ctx, self + HUDE_SPRING_POS, ctx->fpr[0]);
    g_w32(ctx, self + HUDE_ID_MAIN, 0xFFFFFFFFu);
    g_w32(ctx, self + HUDE_ID_FRAME, 0xFFFFFFFFu);
    g_w32(ctx, self + HUDE_ID_NAME, 0xFFFFFFFFu);
    g_w32(ctx, self + HUDE_EXTRA_RAW, 0);
    g_w32(ctx, self + HUDE_AP_RAW, 0);
    g_w32(ctx, self + HUDE_TP_RAW, 0);
    g_w32(ctx, self + HUDE_HP_RAW, 0);
    write_f32(ctx, self + HUDE_EDGE_FADE, ctx->fpr[0]);
    write_f32(ctx, self + HUDE_ALPHA, ctx->fpr[0]);
    g_w32(ctx, self + HUDE_SE_DONE, 0);
    for (k = 0; k < 4; k++) {
        const u32 p = self + k * 0x0C;
        write_f32(ctx, p + HUDE_XFORM_Z, ctx->fpr[0]);
        write_f32(ctx, p + HUDE_XFORM_Y, ctx->fpr[0]);
        write_f32(ctx, p + HUDE_XFORM, ctx->fpr[0]);
        ctx->gpr[4] = p;
    }
    ctx->gpr[3] = 4 * 0x0C;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* card battle scene start (shared by the card modes) */
#define LOG_MAPSET_TOP_09 G_LOG_MAPSET_TOP_09            /* "MapSet_CardBattle_TOP" */
#define LOG_MAPSET_AFTER_TABLE_09 G_LOG_MAPSET_AFTER_TABLE_09    /* "MapSet_CardBattle_AfterTable" */
#define LOG_MAPSET_AFTER_ENEMY_09 G_LOG_MAPSET_AFTER_ENEMY_09    /* "MapSet_CardBattle_AfterEnemy" */
#define LOG_MAPSET_AFTER_ITEM_09 G_LOG_MAPSET_AFTER_ITEM_09     /* "MapSet_CardBattle_AfterItem" */
#define LOG_MAPSET_AFTER_WINDOW_09 G_LOG_MAPSET_AFTER_WINDOW_09   /* "MapSet_CardBattle_AfterWindow" */
#define LOG_MAPSET_AFTER_DSP_09 G_LOG_MAPSET_AFTER_DSP_09      /* "MapSet_CardBattle_AfterDsp" */
#define LOG_MAPSET_AFTER_ALL_09 G_LOG_MAPSET_AFTER_ALL_09      /* "MapSet_CardBattle_AfterAll" */
#define CARDMODE09_INIT_TABLE G_CARDMODE09_INIT_TABLE        /* table run forward at scene start (0x48 entries) */
#define WINDOWCTRL_OWNER G_WINDOWCTRL_OWNER     /* u32: passed to the TWindowCtrl constructor */
enum {
    TCGAME_SIZE = 0x178,             /* bytes of a TCGame object */
    WINDOWCTRLMAIN_SIZE = 0x1C,      /* bytes of a TWindowCtrlMain */
    WINDOWCTRL_SIZE = 0xEC,          /* bytes of a TWindowCtrl */
    WINDOW_PRESET_LAST = 3,          /* window presets 0..3 get the default preset */
};
/** 8026C198 PSO3_CardMode09_TowerOfCaelum_Start (71 instructions). Card mode start: logs, loads textures, creates the battle HUD, game, window controllers and fog/light setup unless scene init aborted. */
void port_CardMode09_TowerOfCaelum_Start(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_DebugLog_FileLine, LOG_MAPSET_TOP_09 /* lis -0x7fbe; addi -0x3988 */);
    guest_call(ctx, PSO3_InitTable_RunForward, CARDMODE09_INIT_TABLE /* lis -0x7fb8; addi -0x1f30 */, 0x48);
    guest_call(ctx, PSO3_DebugLog_FileLine, LOG_MAPSET_AFTER_TABLE_09 /* lis -0x7fbe; addi -0x3970 */);
    guest_call(ctx, PSO3_Scene_CurrentSub_Call4ae38);
    guest_call(ctx, PSO3_DebugLog_FileLine, LOG_MAPSET_AFTER_ENEMY_09 /* lis -0x7fbe; addi -0x3950 */);
    guest_call(ctx, PSO3_DebugLog_FileLine, LOG_MAPSET_AFTER_ITEM_09 /* lis -0x7fbe; addi -0x3930 */);
    /* load the card window and info display textures */
    guest_call(ctx, PSO3_Tex_LoadCardWindow);
    guest_call(ctx, PSO3_DebugLog_FileLine, LOG_MAPSET_AFTER_WINDOW_09 /* lis -0x7fbe; addi -0x3914 */);
    guest_call(ctx, PSO3_Tex_LoadInfoDsp);
    guest_call(ctx, PSO3_DebugLog_FileLine, LOG_MAPSET_AFTER_DSP_09 /* lis -0x7fbe; addi -0x38f4 */);
    /* create the battle HUD; skip the rest when scene init was aborted */
    guest_call(ctx, PSO3_BattleHud_Create);
    if (guest_call(ctx, PSO3_SceneInit_IsAborted) == 0) {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, TCGAME_SIZE);
        if (obj) guest_call(ctx, PSO3_TCGame_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR));
        if (guest_call(ctx, PSO3_SceneInit_IsAborted) == 0) {
            obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, WINDOWCTRLMAIN_SIZE);
            if (obj) guest_call(ctx, PSO3_TWindowCtrlMain_Ctor, obj);
            obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, WINDOWCTRL_SIZE);
            if (obj) guest_call(ctx, PSO3_TWindowCtrl_Ctor, obj, g_u32(ctx, WINDOWCTRL_OWNER));
            /* apply the default preset to each of the four windows */
            ctx->gpr[31] = 0;
            do {
                guest_call(ctx, PSO3_Window_ApplyDefaultPreset, ctx->gpr[31]);
                ctx->gpr[31]++;
            } while ((s32)ctx->gpr[31] <= WINDOW_PRESET_LAST);
            guest_call(ctx, PSO3_DebugLog_FileLine, LOG_MAPSET_AFTER_ALL_09 /* lis -0x7fbe; addi -0x38d8 */);
            /* fog and light setup of the scene */
            guest_call(ctx, PSO3_Fog_LoadTable);
            guest_call(ctx, PSO3_Fog_InitForScene);
            guest_call(ctx, PSO3_Nop_8002e7b8);
            guest_call(ctx, PSO3_Light_ApplySceneEntry);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* stage prop constructors */
enum { PROP_SUBVTABLE = 0x0C };                              /* u32: -> the prop's second vtable */
#define TOWERPROP_VTABLE G_TOWERPROP_VTABLE
#define TOWERPROP_F32_1200 CONST_POOL_BELOW(0x3C20)          /* f32 1200.0: stored at +0x14 */
#define TOWERPROP_F32_ZERO CONST_POOL_BELOW(0x3C48)          /* f32 0.0: stored at +0x18 */
#define TOWERPROP_F32_0_005 CONST_POOL_BELOW(0x3C1C)         /* f32 0.005: argument of every figure event */
#define TOWERPROP_FLARE_BLOCK G_TOWERPROP_FLARE_BLOCK                    /* 60-byte template, copied (from +4) to the stack */
#define TOWERPROP_FLARE_VEC G_TOWERPROP_FLARE_VEC                      /* vec3 copied to the lens flare description */
enum { STK_TOWERPROP_FLARE = 8 };                            /* lens flare description built on the stack */
/* StageComp fields (named in readability round 3). */
enum {
    TOWER_SPEED = 0x18,   /* f32 current speed of the tower prop */
};

/** 80280678 PSO3_StageComp_TowerProp_Ctor (78 instructions). Tower prop constructor: sets vtable and floats, copies a 60-byte template to the stack, creates the lens flare and spawns five figure events. */
void port_StageComp_TowerProp_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    ctx->gpr[31] = self;
    /* base constructor, second vtable and the float fields */
    guest_call(ctx, PSO3_StageComp_Prop_Ctor, self);
    g_w32(ctx, self + PROP_SUBVTABLE, TOWERPROP_VTABLE /* lis -0x7fb8; addi -0x12e4 */);
    g_w32(ctx, self + TOWER_YAW, 0);
    set_fpr(ctx, 1, g_f32(ctx, TOWERPROP_F32_1200));
    set_fpr(ctx, 0, g_f32(ctx, TOWERPROP_F32_ZERO));
    write_f32(ctx, self + TOWER_LEVEL, ctx->fpr[1]);
    write_f32(ctx, self + TOWER_SPEED, ctx->fpr[0]);
    g_w32(ctx, self + TOWER_TIME, 0);
    {
        /* copy the 60-byte lens flare template to the stack, then overwrite its +0xC..+0x14 with the vec3 */
        const u32 src = TOWERPROP_FLARE_BLOCK; /* lis -0x7fbe; addi -0x2564; addi -4 */
        for (u32 k = 0; k < 7; k++) {
            g_w32(ctx, sp + 8 + 8 * k, g_u32(ctx, src + 4 + 8 * k));
            g_w32(ctx, sp + 0x0C + 8 * k, g_u32(ctx, src + 8 + 8 * k));
        }
        g_w32(ctx, sp + 0x40, g_u32(ctx, src + 0x3C));
    }
    const u32 tmpl = TOWERPROP_FLARE_VEC; /* lis -0x7fbe; addi -0x2570 */
    const u32 t0 = g_u32(ctx, tmpl), t1 = g_u32(ctx, tmpl + 4), t2 = g_u32(ctx, tmpl + 8);
    g_w32(ctx, sp + 0x14, t0);
    g_w32(ctx, sp + 0x18, t1);
    g_w32(ctx, sp + 0x1C, t2);
    /* create the lens flare and clear its 0x98 field */
    const u32 flare = guest_call(ctx, PSO3_TEF_LensFlare_Create, sp + STK_TOWERPROP_FLARE, t1, t0, tmpl);
    if (flare) guest_call(ctx, PSO3_Object_Clear98, flare);
    /* spawn five figure events */
    static const u32 ids[5] = { 0x40049E01u, 0x40049E04u, 0x40049E05u, 0x40049E06u, 0x40049E07u }; /* lis 0x4005; addi -0x61ff/-0x61fc/-0x61fb/-0x61fa/-0x61f9 */
    for (int i = 0; i < 5; i++) {
        set_fpr(ctx, 1, g_f32(ctx, TOWERPROP_F32_0_005));
        guest_call(ctx, PSO3_CFigureEvent_Spawn, ids[i], 1, 0);
    }
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x50);
}

/** 8028B9BC PSO3_TCardEntryMenu_CloseAllWindows (79 instructions). Closes the entry menu windows and marks each non-null child UI object for deletion, clearing its pointer. */
void port_TCardEntryMenu_CloseAllWindows(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    static const u16 offs[11] = {0x74, 0x6C, 0x70, 0x78, 0x68, 0x7C, 0x84, 0x88, 0x64, 0x8C, 0x90};
    ctx->gpr[31] = self;
    /* close the menu's own windows */
    guest_call(ctx, PSO3_Object_DeleteWrap_Thunk, self);
    guest_call(ctx, PSO3_UI_CloseWindow4194);
    guest_call(ctx, PSO3_Window_CloseViaThunk8);
    /* mark each child UI object for deletion and clear its pointer */
    for (unsigned i = 0; i < 11; i++) {
        ctx->gpr[3] = g_u32(ctx, self + offs[i]);
        if (ctx->gpr[3] != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);
            g_w32(ctx, self + offs[i], 0);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum { ENTRYMENU_REASON_WINDOW = 0x90 };                          /* u32: -> the message window showing the start-block reason */
#define ENTRYMENU_REASON_PRIORITY CONST_POOL_BELOW(0x3B78)       /* f32 30000.0: window priority */
/** 8028C9A8 PSO3_TCardEntryMenu_ShowStartBlockReason (76 instructions). Closes the reason window when no block flags remain, otherwise opens a message window with the rule text for the first set flag. */
void port_TCardEntryMenu_ShowStartBlockReason(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    u32 flags = ctx->gpr[6] & ~0x10u;                           /* rlwinm. r6,r6,0,28,26 */
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 win, bit, i, text = 0;
    ctx->gpr[28] = self; ctx->gpr[29] = a4; ctx->gpr[30] = a5;
    /* no block flags (bit 0x10 ignored): close the reason window */
    if (flags == 0) {
        win = g_u32(ctx, self + ENTRYMENU_REASON_WINDOW);
        ctx->gpr[3] = win;
        if (win != 0) {
            guest_call(ctx, PSO3_Window_Close, win);
            g_w32(ctx, self + ENTRYMENU_REASON_WINDOW, 0);
        }
        goto done;
    }
    /* a window is already open */
    if (g_u32(ctx, self + ENTRYMENU_REASON_WINDOW) != 0) goto done;
    /* the text belongs to the first set flag (bits 1, 2, 4; bit 8 has no text) */
    ctx->gpr[31] = 0;
    for (i = 0; i < 4; i++) {
        bit = 1u << i;
        if ((flags & bit) == 0) continue;
        if (bit == 1) text = guest_call(ctx, PSO3_RuleText_Get, 0x89);
        else if (bit == 2) text = guest_call(ctx, PSO3_RuleText_Get, 0x8A);
        else if (bit == 4) text = guest_call(ctx, PSO3_RuleText_Get, 0x8C);
        /* bit 8: no text (r31 stays 0) */
        ctx->gpr[31] = text;
        break;
    }
    /* open the message window with that text on top of the other windows */
    win = guest_call(ctx, PSO3_TWindowMessagePage_Create_Thunk2, a4, a5, 1);
    g_w32(ctx, self + ENTRYMENU_REASON_WINDOW, win);
    win = g_u32(ctx, self + ENTRYMENU_REASON_WINDOW);
    ctx->gpr[3] = win;
    if (win != 0) {
        guest_call(ctx, PSO3_TWindow_AddLine, win, ctx->gpr[31], 0x82);
        win = g_u32(ctx, self + ENTRYMENU_REASON_WINDOW);
        set_fpr(ctx, 1, g_f32(ctx, ENTRYMENU_REASON_PRIORITY));
        guest_call(ctx, PSO3_TWindowBase_SetPriorityAndReinsert, win);
    }
done:
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum {   /* deck entries (0x8C bytes each) checked against the rule */
    DECKENTRY_SIZE = 0x8C,
    DECKENTRY_KEY = 0x58,       /* u32: index of the result in the menu's result table */
    DECKENTRY_ACTIVE = 0x66,    /* s8: entry in use */
    DECKENTRY_CARDS = 0x14,     /* the card list passed to the check */
    DECKENTRY_CARD_COUNT = 0x1F,
    RULESEL_RESULTS = 0x38C,    /* result table: 8 bytes per key */
};
#define RULE_CHECK_FUNCS G_RULE_CHECK_FUNCS    /* function pointers, one per rule mode (4 bytes apart) */
/** 8029B328 PSO3_TCCRuleSelectMenu_CheckDecksAgainstRule (57 instructions). For rule modes 2/3 runs the per-rule check on each of 4 deck entries, stores the results and returns 1 only if all pass. */
void port_TCCRuleSelectMenu_CheckDecksAgainstRule(CPUState* ctx) {
    const u32 self = ctx->gpr[3], decks = ctx->gpr[4], mode = ctx->gpr[5], arg = ctx->gpr[6];
    const u32 saved_r23 = ctx->gpr[23], saved_r24 = ctx->gpr[24], saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    u32 e, method, r, slotoff, base, idx;
    ctx->gpr[24] = self; ctx->gpr[30] = decks; ctx->gpr[23] = mode; ctx->gpr[31] = arg;
    /* only rule modes 2 and 3 check the decks; otherwise everything passes */
    r = guest_call(ctx, PSO3_TCCRuleSelectMenu_IsDeckCheckEnabled, self);
    if (r == 0) { ctx->gpr[3] = 1; goto done; }
    if (mode != 2 && mode != 3) { ctx->gpr[3] = 1; goto done; }
    ctx->gpr[28] = RULE_CHECK_FUNCS /* lis -0x7fb8; addi -0x808 */;
    slotoff = (3u - mode != 0) ? 4u : 0u;
    ctx->gpr[26] = slotoff;
    ctx->gpr[25] = 1;
    ctx->gpr[27] = self + slotoff;
    base = ctx->gpr[27];
    /* run the rule check on each used deck entry and store its result; r25 stays 1 only if all pass */
    for (idx = 0; (s32)idx < 4; idx++) {
        e = decks + idx * DECKENTRY_SIZE;
        ctx->gpr[23] = idx;
        ctx->gpr[29] = idx * DECKENTRY_SIZE;
        if (g_s8(ctx, e + DECKENTRY_ACTIVE) != 0) {
            method = g_u32(ctx, RULE_CHECK_FUNCS + slotoff);
            ctx->gpr[24] = g_u32(ctx, e + DECKENTRY_KEY);
            ctx->gpr[12] = method; ctx->ctr = method;
            r = guest_call(ctx, method, arg, e + DECKENTRY_CARDS, DECKENTRY_CARD_COUNT);
            g_w32(ctx, base + (ctx->gpr[24] << 3) + RULESEL_RESULTS, r);
            if (g_u32(ctx, base + (ctx->gpr[24] << 3) + RULESEL_RESULTS) != 0) ctx->gpr[25] = 0;
        }
    }
    ctx->gpr[23] = 4;
    ctx->gpr[3] = ctx->gpr[25];
done:
    ctx->gpr[23] = saved_r23; ctx->gpr[24] = saved_r24; ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26;
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

enum {   /* TCCBattlePrepMenu */
    BATTLEPREP_OLD_WINDOW = 0x64,   /* -> window closed when the map screen opens */
    BATTLEPREP_SCREEN = 0x70,       /* -> the paged info screen */
    PAGED_INFO_SCREEN_SIZE = 0x30,
    BATTLEPREP_STATE_PICKED = 6,    /* state after a map was chosen */
    BATTLEPREP_STATE_NOT_PICKED = 2,/* state when the screen ended without a choice */
};
#define BATTLEPREP_GLOBAL_WINDOW G_PANEL    /* u32: -> a second window closed together with the old one */
/** 8029DDA4 PSO3_TCCBattlePrepMenu_StateMapSelect (57 instructions). On state entry creates the paged info screen and closes the old windows; then once it finishes moves the menu to state 6 (selection made) or 2 and frees the screen. */
void port_TCCBattlePrepMenu_StateMapSelect(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* state just entered: create the paged info screen and close the older windows */
    if (guest_call(ctx, PSO3_TCCMenuSeqBase_IsStateJustChanged, self) != 0) {
        ctx->gpr[3] = guest_call(ctx, PSO3_Heap_Alloc_80134514, PAGED_INFO_SCREEN_SIZE);
        u32 screen = ctx->gpr[3];
        if (screen != 0) screen = guest_call(ctx, PSO3_TPagedInfoScreen_Create, screen, self);
        g_w32(ctx, self + BATTLEPREP_SCREEN, screen);
        ctx->gpr[3] = g_u32(ctx, self + BATTLEPREP_OLD_WINDOW);
        if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_Window_BeginClose, ctx->gpr[3]);
        ctx->gpr[3] = g_u32(ctx, BATTLEPREP_GLOBAL_WINDOW);
        if (ctx->gpr[3] != 0) {
            guest_call(ctx, PSO3_Window_Close, ctx->gpr[3]);
            g_w32(ctx, BATTLEPREP_GLOBAL_WINDOW, 0);
        }
        guest_call(ctx, PSO3_Window_BeginClose_Thunk3, self);
    }
    /* screen finished: a chosen map moves to the picked state, otherwise back; then free the screen */
    ctx->gpr[3] = guest_call(ctx, PSO3_Object_Check1cNot4, g_u32(ctx, self + BATTLEPREP_SCREEN));
    if (ctx->gpr[3] == 0) {
        ctx->gpr[3] = guest_call(ctx, PSO3_CardList_GetEntry88ViaThunk10, g_u32(ctx, self + BATTLEPREP_SCREEN));
        if ((s32)ctx->gpr[3] > 0) {
            guest_call(ctx, PSO3_Global_StoreObject2eb0, ctx->gpr[3]);
            guest_call(ctx, PSO3_Mem_ZeroThunkCViaThunk2);
            guest_call(ctx, PSO3_TCCRuleSelectMenu_ClearDeckCheckFlag);
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, BATTLEPREP_STATE_PICKED);
        } else {
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, BATTLEPREP_STATE_NOT_PICKED);
        }
        ctx->gpr[3] = g_u32(ctx, self + BATTLEPREP_SCREEN);
        if (ctx->gpr[3] != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);
            g_w32(ctx, self + BATTLEPREP_SCREEN, 0);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {   /* entry action packet on the stack (header at +8) */
    STK_ENTRY_PKT = 8,
    STK_ENTRY_GROUP = 0x10,         /* u8: 0 for kinds 0 and 1, 1 for kinds 2 and 3 */
    STK_ENTRY_KIND = 0x11,          /* u8: the action kind */
    STK_ENTRY_PLAYER = 0x12,        /* u8: local player index */
    STK_ENTRY_ARG = 0x13,           /* u8: the action argument */
    STK_ENTRY_SELF_1C = 0x14,       /* u8: the menu's +0x1C byte */
    ENTRY_SEND_COOLDOWN = 0x96,
    CARDENTRY_BYTE_1C = 0x1C,       /* u8: copied into the action packet */
    CARDENTRY_WORD_40 = 0x40,       /* u32: cleared after the packet is sent */
};
/** 802A9FEC PSO3_TCardEntryMenu_SendEntryAction (59 instructions). Sends an entry-menu action packet (kinds 0..3) with a cooldown. */
void port_TCardEntryMenu_SendEntryAction(CPUState* ctx) {
    const u32 self = ctx->gpr[3], kind = ctx->gpr[4], arg = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[29] = self; ctx->gpr[30] = kind; ctx->gpr[31] = arg;
    guest_call(ctx, PSO3_GetGlobalByte6CC8_ThunkC, sp + STK_ENTRY_PKT);
    g_w8(ctx, sp + STK_ENTRY_SELF_1C, g_u32(ctx, self + CARDENTRY_BYTE_1C));
    ctx->gpr[3] = guest_call(ctx, PSO3_Battle_GetLocalPlayerIndex);
    g_w8(ctx, sp + STK_ENTRY_PLAYER, ctx->gpr[3]);
    /* fill the packet by action kind (0..3); an unknown kind sends nothing */
    int ok = 1;
    switch ((s32)kind) {
    case 0:
        g_w8(ctx, sp + STK_ENTRY_ARG, arg);
        g_w8(ctx, sp + STK_ENTRY_GROUP, 0);
        g_w8(ctx, sp + STK_ENTRY_KIND, 0);
        break;
    case 1:
        g_w8(ctx, sp + STK_ENTRY_GROUP, 0);
        g_w8(ctx, sp + STK_ENTRY_KIND, 1);
        g_w8(ctx, sp + STK_ENTRY_ARG, arg);
        break;
    case 2:
        g_w8(ctx, sp + STK_ENTRY_GROUP, 1);
        g_w8(ctx, sp + STK_ENTRY_KIND, 2);
        g_w8(ctx, sp + STK_ENTRY_ARG, arg);
        break;
    case 3:
        g_w8(ctx, sp + STK_ENTRY_GROUP, 1);
        g_w8(ctx, sp + STK_ENTRY_KIND, 3);
        g_w8(ctx, sp + STK_ENTRY_ARG, arg);
        break;
    default:
        ok = 0;
        break;
    }
    /* start the send cooldown and send the packet */
    if (ok) {
        guest_call(ctx, PSO3_TCardEntryMenu_SetSendCooldown, self, ENTRY_SEND_COOLDOWN);
        guest_call(ctx, PSO3_Net_SendPacketTraced_Thunk2, sp + STK_ENTRY_PKT);
        g_w32(ctx, self + CARDENTRY_WORD_40, 0);
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

#define LOG_MAPSET_TOP_11 G_LOG_MAPSET_TOP_11            /* "MapSet_CardBattle_TOP" */
#define LOG_MAPSET_AFTER_TABLE_11 G_LOG_MAPSET_AFTER_TABLE_11    /* "MapSet_CardBattle_AfterTable" */
#define LOG_MAPSET_AFTER_ENEMY_11 G_LOG_MAPSET_AFTER_ENEMY_11    /* "MapSet_CardBattle_AfterEnemy" */
#define LOG_MAPSET_AFTER_ITEM_11 G_LOG_MAPSET_AFTER_ITEM_11     /* "MapSet_CardBattle_AfterItem" */
#define LOG_MAPSET_AFTER_WINDOW_11 G_LOG_MAPSET_AFTER_WINDOW_11   /* "MapSet_CardBattle_AfterWindow" */
#define LOG_MAPSET_AFTER_DSP_11 G_LOG_MAPSET_AFTER_DSP_11      /* "MapSet_CardBattle_AfterDsp" */
#define LOG_MAPSET_AFTER_ALL_11 G_LOG_MAPSET_AFTER_ALL_11      /* "MapSet_CardBattle_AfterAll" */
#define CARDMODE11_INIT_TABLE G_CARDMODE11_INIT_TABLE        /* table run forward at scene start (0x40 entries) */
/** 802BD9C8 PSO3_CardMode11_ViaTubus_Start (71 instructions). Loads card-mode textures, HUD, game/window objects, fog and light for scene start. */
void port_CardMode11_ViaTubus_Start(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_DebugLog_FileLine, LOG_MAPSET_TOP_11 /* lis -0x7fbe; addi 0xdf8 */);
    guest_call(ctx, PSO3_InitTable_RunForward, CARDMODE11_INIT_TABLE /* lis -0x7fb8; addi 0xa20 */, 0x40);
    guest_call(ctx, PSO3_DebugLog_FileLine, LOG_MAPSET_AFTER_TABLE_11 /* lis -0x7fbe; addi 0xe10 */);
    guest_call(ctx, PSO3_Scene_CurrentSub_Call4ae38);
    guest_call(ctx, PSO3_DebugLog_FileLine, LOG_MAPSET_AFTER_ENEMY_11 /* lis -0x7fbe; addi 0xe30 */);
    guest_call(ctx, PSO3_DebugLog_FileLine, LOG_MAPSET_AFTER_ITEM_11 /* lis -0x7fbe; addi 0xe50 */);
    /* load the card window and info display textures */
    guest_call(ctx, PSO3_Tex_LoadCardWindow);
    guest_call(ctx, PSO3_DebugLog_FileLine, LOG_MAPSET_AFTER_WINDOW_11 /* lis -0x7fbe; addi 0xe6c */);
    guest_call(ctx, PSO3_Tex_LoadInfoDsp);
    guest_call(ctx, PSO3_DebugLog_FileLine, LOG_MAPSET_AFTER_DSP_11 /* lis -0x7fbe; addi 0xe8c */);
    /* create the battle HUD; skip the rest when scene init was aborted */
    guest_call(ctx, PSO3_BattleHud_Create);
    if (guest_call(ctx, PSO3_SceneInit_IsAborted) == 0) {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, TCGAME_SIZE);
        if (obj != 0) guest_call(ctx, PSO3_TCGame_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR));
        if (guest_call(ctx, PSO3_SceneInit_IsAborted) == 0) {
            obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, WINDOWCTRLMAIN_SIZE);
            if (obj != 0) guest_call(ctx, PSO3_TWindowCtrlMain_Ctor, obj);
            obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, WINDOWCTRL_SIZE);
            if (obj != 0) guest_call(ctx, PSO3_TWindowCtrl_Ctor, obj, g_u32(ctx, WINDOWCTRL_OWNER));
            /* apply the default preset to each of the four windows */
            for (s32 i = 0; i <= WINDOW_PRESET_LAST; i++) {
                ctx->gpr[31] = (u32)i;
                guest_call(ctx, PSO3_Window_ApplyDefaultPreset, (u32)i);
            }
            ctx->gpr[31] = 4;
            guest_call(ctx, PSO3_DebugLog_FileLine, LOG_MAPSET_AFTER_ALL_11 /* lis -0x7fbe; addi 0xea8 */);
            /* fog and light setup of the scene */
            guest_call(ctx, PSO3_Fog_LoadTable);
            guest_call(ctx, PSO3_Fog_InitForScene);
            guest_call(ctx, PSO3_Nop_8002e7b8);
            guest_call(ctx, PSO3_Light_ApplySceneEntry);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {   /* StageTex prop */
    STAGETEX_SWARM = 0xB8,          /* -> the particle swarm */
    STAGETEX_SWARM_SIZE = 0x64,     /* bytes of the swarm object */
    STAGETEX_SWARM_COUNT_DEFAULT = 0x56,
    STAGETEX_SWARM_COUNT_SCENE_D = 0xC8,
    STAGETEX_SCENE_D = 0xD,         /* scene id with the bigger swarm */
};
#define STAGETEX_VTABLE G_STAGETEX_VTABLE
#define STAGETEX_VEC G_STAGETEX_VEC        /* vec3 copied into the sub-object at +0x14 */
#define STAGETEX_F32_1_5 CONST_POOL_BELOW(0x3710)    /* f32 1.5 */
/** 802BDE50 PSO3_StageComp_StageTex_Ctor (66 instructions). Stage texture prop constructor: base ctor, vtable, sub-objects, a particle swarm (scene 0xD differs) and a copied vector. */
void port_StageComp_StageTex_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* base constructor, second vtable and the sub-objects */
    guest_call(ctx, PSO3_StageComp_Prop_Ctor, self);
    g_w32(ctx, self + PROP_SUBVTABLE, STAGETEX_VTABLE /* lis -0x7fb8; addi 0xa60 */);
    guest_call(ctx, PSO3_Vec3_RotateYConst_Thunk, self + STAGETEX_PART0);
    guest_call(ctx, PSO3_Vt8046d358_Ctor, self + STAGETEX_PART1);
    guest_call(ctx, SDK___construct_array, self + STAGETEX_PARTS, PSO3_Obj_ApplyRandomYaw /* lis -0x7fe2; addi 0x1f88 */, PSO3_TWaveEmitter_Dtor /* lis -0x7fe2; addi 0x1f30 */, 0x1C, 5);
    /* create the particle swarm (a bigger one in scene 0xD; f1 = 1.5, f2 = 0.9 or 1.0) */
    u32 swarm = guest_call(ctx, PSO3_Scene_GetCurrentId_802304C4) == STAGETEX_SCENE_D ? 1 : 0;
    u32 mem = guest_call(ctx, PSO3_SysAlloc_8002C654, STAGETEX_SWARM_SIZE);
    if (mem) {
        set_fpr(ctx, 1, g_f32(ctx, STAGETEX_F32_1_5));
        set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - (swarm ? 0x370C : 0x3708)));
        mem = guest_call(ctx, PSO3_ParticleSwarm_Init, mem, swarm ? STAGETEX_SWARM_COUNT_SCENE_D : STAGETEX_SWARM_COUNT_DEFAULT);
    }
    g_w32(ctx, self + STAGETEX_SWARM, mem);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x3704));
    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - 0x3700));
    /* copy the template vec3 into the sub-object at +0x14 */
    const u32 src = STAGETEX_VEC; /* lis -0x7fbe; addi 0xec8 */
    g_w32(ctx, sp + 8, g_u32(ctx, src));
    g_w32(ctx, sp + 0x0C, g_u32(ctx, src + 4));
    g_w32(ctx, sp + 0x10, g_u32(ctx, src + 8));
    guest_call(ctx, PSO3_Vec3_Copy_ThunkY, self + STAGETEX_PART1, sp + 8);
    g_w32(ctx, self + STAGETEX_BOSS_DONE, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* story progress */
#define STORY_DECK_SELECTION G_MAPBIN_SCRATCH_PATH         /* u8: cleared at init */
#define STORY_PROGRESS_OBJ G_STORY_PROGRESS_OBJ   /* u32: -> the progress object */
#define STORY_BUF_A G_STORY_BUF_A          /* u32: -> work buffer (STORY_BUF_A_SIZE bytes) */
#define STORY_BUF_B G_STORY_BUF_B          /* u32: -> work buffer (STORY_BUF_B_SIZE bytes) */
enum {
    STORY_PROGRESS_SIZE = 0x88,
    STORY_BUF_A_SIZE = 0x7D0,
    STORY_BUF_B_SIZE = 0x2D0,
    STORY_FLAG_SIDE0 = 0x1F42,      /* global flag for side 0 / for side 1: 0x1F43 */
    STORY_FLAG_SIDE1 = 0x1F43,
};
/** 802CC16C PSO3_SysInit_StoryProgress_Init (57 instructions). Resets story progress state: replaces the progress object, clears a global flag/deck selection and reallocates two work buffers. */
void port_SysInit_StoryProgress_Init(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w8(ctx, STORY_DECK_SELECTION /* lis -0x7fb1; 0x5d78 */, 0);
    /* replace the progress object */
    u32 obj = g_u32(ctx, STORY_PROGRESS_OBJ);
    if (obj) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
        g_w32(ctx, STORY_PROGRESS_OBJ, 0);
    }
    obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, STORY_PROGRESS_SIZE);
    if (obj) obj = guest_call(ctx, PSO3_Object_CtorThunk6, obj, g_u32(ctx, G_GAME_OBJ_ROOT_A));
    /* if the side's flag is set: save the active deck selection and clear the flag */
    const u32 mode = g_u32(ctx, G_STORY_SIDE_WORD);
    g_w32(ctx, STORY_PROGRESS_OBJ, obj);
    ctx->gpr[31] = mode ? STORY_FLAG_SIDE1 : STORY_FLAG_SIDE0;
    if (guest_call(ctx, PSO3_GlobalFlag_TestBool, ctx->gpr[31]) != 0) {
        guest_call(ctx, PSO3_DeckConfig_SaveActiveSelection, g_u32(ctx, G_STORY_SIDE_WORD) != 0 ? 1u : 0u);
        guest_call(ctx, PSO3_GlobalFlag_Assign, ctx->gpr[31], 0);
    }
    /* reallocate the two work buffers */
    u32 buf = g_u32(ctx, STORY_BUF_A);
    if (buf) guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, buf);
    buf = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, STORY_BUF_A_SIZE);
    const u32 other = g_u32(ctx, STORY_BUF_B);
    g_w32(ctx, STORY_BUF_A, buf);
    if (other) guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, other);
    buf = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, STORY_BUF_B_SIZE);
    g_w32(ctx, STORY_BUF_B, buf);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {   /* TCardAeUnloadA */
    AEUNLOAD_SCALE = 0x20,          /* f32: passed to the motion draw in f1 */
    AEUNLOAD_TEXLIST = 0x24,        /* -> texture list */
    AEUNLOAD_MODEL = 0x28,          /* -> model */
    AEUNLOAD_MOTION = 0x2C,         /* -> motion */
    AEUNLOAD_ROT_Y = 0x34,
    AEUNLOAD_POS = 0x3C,            /* vec3 */
    AEUNLOAD_FLASH_TIMER = 0x50,    /* s32: frames left of the screen flash */
    AEUNLOAD_FLASH_ACTIVE = 0x54,   /* s32: flash runs when >= 0 */
    STK_AE_I2F = 8,                 /* timer -> double conversion (high word at +8, low at +0xC) */
    STK_AE_I2F_LO = 0xC,
    STK_AE_FCTIW = 0x10,            /* double -> int conversion (low word at +0x14) */
    STK_AE_FCTIW_LO = 0x14,
};
#define AEUNLOAD_I2F_BIAS G_BIAS_80422708               /* f64 4503601774854144.0 (2^52 + 2^31) */
#define AEUNLOAD_F32_15 CONST_POOL_BELOW(0x3564)    /* f32 15.0: flash length in frames */
#define AEUNLOAD_F32_256 CONST_POOL_BELOW(0x3568)   /* f32 256.0: alpha scale */
#define AEUNLOAD_F32_M10 CONST_POOL_BELOW(0x3560)   /* f32 -10.0: argument of the flash draw */
/** 802CCB00 PSO3_TCardAeUnloadA_Render (65 instructions). Draws the unload model and a fading screen flash when enabled by the global flag. */
void port_TCardAeUnloadA_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    if (g_u32(ctx, G_NJ_DRAW_MODE) & 2u) {
        guest_call(ctx, PSO3_Fog_Disable_800FB938);
        guest_call(ctx, PSO3_Nj_MotionRotAltInterpOn_80393FE4);
        /* draw the model with its motion when texture list, model and motion are all set */
        const u32 tex = g_u32(ctx, self + AEUNLOAD_TEXLIST);
        if (tex != 0 && g_u32(ctx, self + AEUNLOAD_MODEL) != 0 && g_u32(ctx, self + AEUNLOAD_MOTION) != 0) {
            guest_call(ctx, PSO3_Nj_SetTexList_80388E20, tex);
            guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
            guest_call(ctx, PSO3_Nj_Translate_80388288, self + AEUNLOAD_POS);
            guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, self + AEUNLOAD_ROT_Y));
            ctx->gpr[3] = g_u32(ctx, self + AEUNLOAD_MODEL);
            ctx->gpr[4] = g_u32(ctx, self + AEUNLOAD_MOTION);
            set_fpr(ctx, 1, g_f32(ctx, self + AEUNLOAD_SCALE));
            guest_call(ctx, PSO3_Nj_DrawMotionEnvMap_80393F14, ctx->gpr[3], ctx->gpr[4]);
            guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        }
        guest_call(ctx, PSO3_Nj_MotionRotAltInterpOff_80393FF0);
        /* screen flash: alpha = 256 * timer / 15, at most 0xFF, drawn as the top byte of the colour */
        const s32 timer = g_s32(ctx, self + AEUNLOAD_FLASH_TIMER);
        if (timer > 0 && g_s32(ctx, self + AEUNLOAD_FLASH_ACTIVE) >= 0) {
            g_w32(ctx, sp + STK_AE_I2F_LO, (u32)timer ^ SIGN_FLIP);
            const double bias = read_f64(ctx, AEUNLOAD_I2F_BIAS /* lis -0x7fbe; addi 0x2708 */);
            set_fpr(ctx, 2, bias);
            g_w32(ctx, sp + STK_AE_I2F, I2F_HI_WORD);
            set_fpr(ctx, 0, g_f32(ctx, AEUNLOAD_F32_15));
            set_fpr(ctx, 1, read_f64(ctx, sp + STK_AE_I2F));
            set_fpr(ctx, 3, g_f32(ctx, AEUNLOAD_F32_256));
            set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[2]));
            set_fpr(ctx, 0, (float)(ctx->fpr[1] / ctx->fpr[0]));
            set_fpr(ctx, 0, (float)(ctx->fpr[3] * ctx->fpr[0]));
            a100_g4_fctiw_stfd(ctx, ctx->fpr[0], sp + STK_AE_FCTIW);
            u32 alpha = g_u32(ctx, sp + STK_AE_FCTIW_LO);
            if (alpha > 0xFF) alpha = 0xFF;
            set_fpr(ctx, 1, g_f32(ctx, AEUNLOAD_F32_M10));
            guest_call(ctx, PSO3_TCFigureEffectRBoss_DrawScreenFlash, alpha << 24);
        }
        guest_call(ctx, PSO3_Fog_Enable_800FB95C);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum {   /* TCFigureCamFocus */
    CAMFOCUS_SCALE = 0x20,          /* f32 (0.0 at construction) */
    CAMFOCUS_PARAM_A = 0x24,
    CAMFOCUS_PARAM_B = 0x28,
    CAMFOCUS_PARAM_C = 0x2C,
    CAMFOCUS_ROT = 0x30,            /* vec3 */
    CAMFOCUS_POS = 0x3C,            /* vec3 */
    CAMFOCUS_MODE = 0x54,           /* camera mode requested (negative = none) */
    STK_CAMREQ = 8,                 /* camera request on the stack: +8 u8 = 1, +9 u8 mode, +0xC and +0x10 f32 */
    STK_CAMREQ_MODE = 9,
    STK_CAMREQ_PARAM_A = 0xC,
    STK_CAMREQ_PARAM_B = 0x10,
};
#define CAMFOCUS_VTABLE G_CAMFOCUS_VTABLE
#define CAMFOCUS_COUNTER G_CAMFOCUS_COUNTER          /* u32: number of figures created */
#define CAMFOCUS_F32_ZERO G_POOL_F32_0_0    /* f32 0.0 */
#define CAMFOCUS_F32_0_5 G_POOL_F32_0_5     /* f32 0.5 */
/** 802CCEC4 PSO3_TCFigureCamFocus_Ctor (63 instructions). Constructs the camera-focus figure object and requests a camera mode. */
void port_TCFigureCamFocus_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], owner = ctx->gpr[4], mode = ctx->gpr[5], p6 = ctx->gpr[6], p7 = ctx->gpr[7], p8 = ctx->gpr[8];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[26] = self; ctx->gpr[27] = owner; ctx->gpr[28] = mode;
    ctx->gpr[29] = p6; ctx->gpr[30] = p7; ctx->gpr[31] = p8;
    {
        /* base constructor with the object found through the owner's card data */
        const u32 cd = guest_call(ctx, PSO3_TCFigureCreatureBase_GetOwnerCardData_80210960, owner);
        const u32 obj = guest_call(ctx, PSO3_Object_Get66dc_8021AB20, cd);
        guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, obj);
    }
    /* vtable, instance counter and the parameters; position and rotation come from the owner */
    set_fpr(ctx, 0, g_f32(ctx, CAMFOCUS_F32_ZERO));
    g_w32(ctx, self + OBJ_VTABLE, CAMFOCUS_VTABLE /* lis -0x7fb8; addi 0x1338 */);
    const u32 counter = g_u32(ctx, CAMFOCUS_COUNTER);
    g_w32(ctx, CAMFOCUS_COUNTER, counter + 1);
    g_w32(ctx, self + CAMFOCUS_PARAM_A, p6);
    g_w32(ctx, self + CAMFOCUS_PARAM_B, p7);
    g_w32(ctx, self + CAMFOCUS_PARAM_C, p8);
    write_f32(ctx, self + CAMFOCUS_SCALE, ctx->fpr[0]);
    g_w32(ctx, self + CAMFOCUS_MODE, mode);
    guest_call(ctx, PSO3_TCFigureCreatureBase_GetPosAndRot_802107AC, owner, self + CAMFOCUS_POS, self + CAMFOCUS_ROT, counter);
    /* a camera mode was requested: send the camera request and move the position */
    if ((s32)mode >= 0) {
        set_fpr(ctx, 1, g_f32(ctx, CAMFOCUS_F32_ZERO));
        set_fpr(ctx, 0, g_f32(ctx, CAMFOCUS_F32_0_5));
        g_w8(ctx, sp + STK_CAMREQ_MODE, mode);
        g_w8(ctx, sp + STK_CAMREQ, 1);
        g_w16(ctx, sp + 0xA, 0);
        write_f32(ctx, sp + STK_CAMREQ_PARAM_A, ctx->fpr[1]);
        write_f32(ctx, sp + STK_CAMREQ_PARAM_B, ctx->fpr[0]);
        guest_call(ctx, PSO3_TCameraCtrl_RequestMode, 5, 1);
        guest_call(ctx, PSO3_Scene_GetCurrentSub_Thunk10, sp + STK_CAMREQ, 0x3555);
        guest_call(ctx, PSO3_Vec3_Copy_ThunkU, self + CAMFOCUS_POS, self + CAMFOCUS_POS, self + CAMFOCUS_ROT);
    }
    /* clear the remaining state */
    g_w32(ctx, self + 0x1C, 0);
    g_w32(ctx, self + 0x48, 0);
    g_w32(ctx, self + 0x4C, 0);
    g_w32(ctx, self + 0x50, 0);
    ctx->gpr[3] = self;
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* scenario reward */
enum {
    SCENARIO_CHUNKS = 0x84,                 /* scenario: -> the list of chunks (cards and flags) */
    STK_REWARD_FLAGS = 8,                   /* stack pointer: next flag word */
    STK_REWARD_CARDS = 0xC,                 /* stack pointer: next card word */
    REWARD_FLAG_SIDE1 = 0x1F47,             /* global flag: reward given (side 1) */
    REWARD_FLAG_SIDE0 = 0x1F46,             /* (side 0) */
};
#define REWARD_WORD_ID_MASK 0x3FFFFFFFu     /* card word: card id */
#define REWARD_WORD_FLAG_MASK 0x7FFFFFFFu   /* flag word: flag id */
#define REWARD_WORD_VALUE_BIT 0x80000000u   /* top bit: the flag value / the card kind */
/** 802D2AE0 PSO3_Scenario_GrantRewardOrFlag (61 instructions). If the reward flag (0x1F47, or 0x1F46 when mode is 0) is unset, hands out the current scenario's card list and flag list, sets the flag and returns 1; otherwise returns 0. */
void port_Scenario_GrantRewardOrFlag(CPUState* ctx) {
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 flag = REWARD_FLAG_SIDE1;
    if (g_u32(ctx, G_STORY_SIDE_WORD) == 0) flag = REWARD_FLAG_SIDE0;
    ctx->gpr[29] = flag;
    /* reward already given: nothing to do (returns 0) */
    if (guest_call(ctx, PSO3_GlobalFlag_TestBool, flag) != 0) {
        ctx->gpr[3] = 0;
    } else {
        /* hand out the card list of the current scenario... */
        const u32 scenario = guest_call(ctx, PSO3_Scenario_GetCurrent);
        ctx->gpr[28] = g_u32(ctx, scenario + SCENARIO_CHUNKS);
        ctx->gpr[31] = guest_call(ctx, PSO3_List_GetNodeFields, ctx->gpr[28], sp + STK_REWARD_CARDS);
        for (ctx->gpr[30] = 0; (s32)ctx->gpr[30] < (s32)ctx->gpr[31]; ctx->gpr[30]++) {
            const u32 word = g_u32(ctx, g_u32(ctx, sp + STK_REWARD_CARDS));
            guest_call(ctx, PSO3_Card_RemoveOrReturnByKind, word & REWARD_WORD_ID_MASK, 0, word & REWARD_WORD_VALUE_BIT);
            g_w32(ctx, sp + STK_REWARD_CARDS, g_u32(ctx, sp + STK_REWARD_CARDS) + 4);
        }
        /* ...then apply its flag list, and finally set the reward flag */
        ctx->gpr[31] = guest_call(ctx, PSO3_List_GetNodePointerAndValue, ctx->gpr[28], sp + STK_REWARD_FLAGS);
        for (ctx->gpr[30] = 0; (s32)ctx->gpr[30] < (s32)ctx->gpr[31]; ctx->gpr[30]++) {
            const u32 word = g_u32(ctx, g_u32(ctx, sp + STK_REWARD_FLAGS));
            guest_call(ctx, PSO3_GlobalFlag_Assign_Thunk4, word & REWARD_WORD_FLAG_MASK, word & REWARD_WORD_VALUE_BIT);
            g_w32(ctx, sp + STK_REWARD_FLAGS, g_u32(ctx, sp + STK_REWARD_FLAGS) + 4);
        }
        guest_call(ctx, PSO3_GlobalFlag_Assign, flag, 1);
        ctx->gpr[3] = 1;
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum {   /* scenario record and its chunks */
    SCENARIO_USED_LIST = 0x1C,      /* list of chunk indexes already used */
    SCENARIO_HAS_CHUNKS = 0x70,     /* u32: 0 = no chunks */
    CHUNK_TYPE = 0,                 /* u32 */
    CHUNK_STATE = 0x24,             /* s32: battle state the chunk waits for (type 1) / maximum value (type 2) */
    CHUNK_DECK = 0x28,              /* s32: deck index (type 1) */
    CHUNK_TYPE_BY_STATE = 1,
    CHUNK_TYPE_BY_LIMIT = 2,
    CHUNK_DECK_ANY = 0x2A,          /* matches every deck */
};
/** 802D36B4 PSO3_Story_GetCurrentScenarioState (78 instructions). Finds the index of the first available scenario chunk matching the current battle state, or -1. */
void port_Story_GetCurrentScenarioState(CPUState* ctx) {
    const u32 saved_r23 = ctx->gpr[23], saved_r24 = ctx->gpr[24], saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    (void)sp;
    const u32 sc = guest_call(ctx, PSO3_Scenario_GetCurrent);
    ctx->gpr[28] = sc + SCENARIO_USED_LIST;
    /* no chunks: -1 */
    if (g_u32(ctx, sc + SCENARIO_HAS_CHUNKS) == 0) {
        ctx->gpr[3] = 0xFFFFFFFFu;
    } else {
        const u32 list = sc + SCENARIO_USED_LIST;
        const u32 chunks = g_u32(ctx, sc + SCENARIO_CHUNKS);
        ctx->gpr[27] = chunks;
        const u32 deck = guest_call(ctx, PSO3_TCCRuleSelectMenu_IsDeckCheckEnabled_Thunk, 0);
        const u32 idx = guest_call(ctx, PSO3_Table80422788_FindIndex, (u32)(s32)(s16)deck);
        const s32 wanted = (s32)(s16)idx;
        ctx->gpr[26] = (u32)wanted;
        const u32 state = guest_call(ctx, PSO3_BattleState_Get11C);
        ctx->gpr[29] = state;
        const u32 deckId = guest_call(ctx, PSO3_DeckID_Get, g_u32(ctx, G_STORY_SIDE_WORD) == 0 ? 0x2C : 0x2D);
        const s32 limit25 = (s32)(deckId + 1);
        ctx->gpr[25] = (u32)limit25;
        const s32 count = (s32)guest_call(ctx, PSO3_Object_GetChild30, chunks);
        ctx->gpr[30] = (u32)count;
        /* first chunk that is still available (no progress card, not used yet) and matches */
        s32 result = -1;
        ctx->gpr[23] = 0xFFFFFFFFu;
        for (s32 i = 0; i < count; i++) {
            ctx->gpr[24] = (u32)i;
            const u32 chunk = guest_call(ctx, PSO3_ChunkList_GetNth, chunks, (u32)i);
            ctx->gpr[31] = chunk;
            if (guest_call(ctx, PSO3_Story_HasProgressCard, (u32)i) != 0) continue;
            if (guest_call(ctx, PSO3_List_ContainsValue2, list, (u32)i) != 0) continue;
            const u32 type = g_u32(ctx, chunk + CHUNK_TYPE);
            if (type == CHUNK_TYPE_BY_STATE) {
                const s32 v = g_s32(ctx, chunk + CHUNK_DECK);
                const int match = (v == CHUNK_DECK_ANY) || (v == wanted);
                if (!match) continue;
                if (g_s32(ctx, chunk + CHUNK_STATE) != (s32)state) continue;
                result = i;
                ctx->gpr[23] = (u32)result;
                break;
            } else if (type == CHUNK_TYPE_BY_LIMIT) {
                if (g_s32(ctx, chunk + CHUNK_STATE) > limit25) continue;
                result = i;
                ctx->gpr[23] = (u32)result;
                break;
            }
        }
        ctx->gpr[3] = (u32)result;
    }
    ctx->gpr[23] = saved_r23; ctx->gpr[24] = saved_r24; ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* AI talk data */
#define AITALK_FILE G_AITALK_FILE                 /* "AITalk.bin" */
#define AITALK_PATH_FORMAT G_AITALK_PATH_FORMAT          /* "%s\%s": directory, then the scenario's file name */
#define AITALK_BASE_DATA G_AITALK_BASE_DATA    /* u32: -> the loaded base file */
#define AITALK_SCENARIO_DATA G_AITALK_SCENARIO_DATA/* u32: -> the loaded per-scenario file */
#define AITALK_CTX G_TALKCTX_INSTANCE          /* u32: -> the AI talk context object */
enum { AITALK_CTX_SIZE = 0x94, STK_AITALK_PATH = 8 };
/** 802F1F0C PSO3_AITalk_Load (68 instructions). Frees and reloads the two AI talk data files (base and per-scenario) and recreates the AI talk context object. */
void port_AITalk_Load(CPUState* ctx) {
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x110);
    /* free the old base and scenario data */
    ctx->gpr[3] = g_u32(ctx, AITALK_BASE_DATA);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, ctx->gpr[3]);
        g_w32(ctx, AITALK_BASE_DATA, 0);
    }
    ctx->gpr[3] = g_u32(ctx, AITALK_SCENARIO_DATA);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, ctx->gpr[3]);
        g_w32(ctx, AITALK_SCENARIO_DATA, 0);
    }
    /* load AITalk.bin */
    ctx->gpr[30] = AITALK_FILE; /* lis -0x7fbd; addi -0x4020 */
    ctx->gpr[3] = guest_call(ctx, PSO3_File_GetSize_8004D4B4, ctx->gpr[30]);
    if ((s32)ctx->gpr[3] > 0) {
        ctx->gpr[3] = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, ctx->gpr[3]);
        ctx->gpr[31] = ctx->gpr[3];
        guest_call(ctx, PSO3_File_Read_Thunk, ctx->gpr[3], ctx->gpr[30]);
        g_w32(ctx, AITALK_BASE_DATA, ctx->gpr[31]);
    }
    /* load the per-scenario file named by the scenario directory and the choice chunk */
    ctx->gpr[30] = guest_call(ctx, PSO3_Scenario_LoadChoiceChunkFile);
    ctx->gpr[3] = guest_call(ctx, PSO3_Scenario_GetDirName);
    if (ctx->gpr[30] != 0) {
        ctx->cr &= ~0x02000000u;
        guest_call(ctx, SDK_sprintf, sp + STK_AITALK_PATH, AITALK_PATH_FORMAT /* lis -0x7fbd; addi -0x4014 */, ctx->gpr[3], ctx->gpr[30]);
        ctx->gpr[30] = sp + STK_AITALK_PATH;
        ctx->gpr[3] = guest_call(ctx, PSO3_File_GetSize_8004D4B4, ctx->gpr[30]);
        if ((s32)ctx->gpr[3] > 0) {
            ctx->gpr[3] = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, ctx->gpr[3]);
            ctx->gpr[31] = ctx->gpr[3];
            guest_call(ctx, PSO3_File_Read_Thunk, ctx->gpr[3], ctx->gpr[30]);
            g_w32(ctx, AITALK_SCENARIO_DATA, ctx->gpr[31]);
        }
    }
    /* recreate the AI talk context object */
    ctx->gpr[3] = g_u32(ctx, AITALK_CTX);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);
        g_w32(ctx, AITALK_CTX, 0);
    }
    ctx->gpr[3] = guest_call(ctx, PSO3_Heap_Alloc_80134514, AITALK_CTX_SIZE);
    u32 object = ctx->gpr[3];
    if (object != 0) object = guest_call(ctx, PSO3_TAITalkCtx_Ctor, object, g_u32(ctx, G_WEIGHT_OWNER_PTR));
    g_w32(ctx, AITALK_CTX, object);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x110);
}
