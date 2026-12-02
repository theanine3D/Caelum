/* Batch56: player placement/collision/attack areas, NPC objects and status ticks, quest controllers and set-data loaders -
 * reached in online_warps_teleporters / language_switching / character_Creation (pso_ep3_ports_batch56.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* Stack slots of the caller's frame where g1_fctiwz56 stores the fctiwz result (the original's stfd target). */
enum { G1_FCTIWZ_HI = 0x100, G1_FCTIWZ_LO = 0x104 };

/* helper from draft 1 */
static u32 g1_fctiwz56(CPUState* c, u32 sp, double v) {
    union { double d; u64 u; } x = { v };
    u64 bits = x.u, conv;
    if (ppc_fctiw(c, v, true, &conv)) bits = conv;
    g_w32(c, sp + G1_FCTIWZ_HI, (u32)(bits >> 32));
    g_w32(c, sp + G1_FCTIWZ_LO, (u32)bits);
    return (u32)bits;
}

/* Field offsets of a group-A NPC / player object, and stack scratch slots of the status ticks. */
enum {
    NPCA_VTABLE         = 0x18,   /* -> the vtable (virtual methods read from it) */
    NPCA_KIND           = 0x1C,   /* u16: >= 0x1000 means a player-side object, below it an NPC */
    NPCA_STATUS_FLAGS   = 0x30,   /* status/motion flag word (TestFlagsAt30, OrFlags30, ClearFlags30) */
    NPCA_POS            = 0x38,   /* position vector (the sound / effect origin) */
    NPCA_STATUS_BITS_COPY = 0x330, /* receives the low 6 bits of the flag word before a stat is drained */
    NPCA_FX_CONFUSE     = 0x254,  /* effect vector of the confuse status (zeroed when it ends) */
    NPCA_FX_STATUS      = 0x260,  /* effect vector of the poison-type status */
    NPCA_FX_ATTACK_BUFF = 0x26C,  /* effect vector of the attack buff */
    NPCA_FX_DEFENSE_BUFF = 0x278, /* effect vector of the defense buff */
    NPCA_FX_STATUS_4000 = 0x284,  /* effect vector of status flag 0x4000 */
    NPCA_FX_PERIOD      = 0x2D,   /* 45 ticks between effect / sound repeats */
    NPCA_STK_A          = 8,      /* conversion scratch pairs: +0 / +4 hold the magic double, +8 / +0xC the result */
    NPCA_STK_B          = 0x10,
    NPCA_STK_C          = 0x18,
    NPCA_STK_D          = 0x20
};
#define NPCA_MAGIC_DOUBLE_HI  0x43300000u   /* high word of the int->double trick constant 2^52 */
#define NPCA_MAGIC_DOUBLE_BIAS G_CONST_F64_CVT_MAGIC  /* f64 2^52 + 2^31: subtracted after xoris 0x8000 to get the signed value */

/* Field offsets of the player object (TObjPlayer), as used by the functions below. */
enum {
    PLR_POS_X           = 0x38,   /* f32 position x (y at +0x3C, z at +0x40) */
    PLR_POS_Y           = 0x3C,
    PLR_POS_Z           = 0x40,
    PLR_ANGLE           = 0x60,   /* facing angle (65536 units per turn) */
    PLR_ORIGIN_X        = 0x2FC,  /* f32 x of the attack / probe origin (y +0x300, z +0x304) */
    PLR_ORIGIN_Y        = 0x300,
    PLR_ORIGIN_Z        = 0x304,
    PLR_VEL_X           = 0x308,  /* f32 velocity vector (y +0x30C, z +0x310) */
    PLR_VEL_Z           = 0x310,
    PLR_WALL_X          = 0x3F4,  /* f32 x of the last wall contact point (z at +0x3FC) */
    PLR_WALL_Z          = 0x3FC,
    PLR_TECH_LEVELS     = 0x428,  /* technique slot list (PlySlotList10) */
    PLR_CAMERA_ANCHOR   = 0x5E0,  /* object read for the slide distance */
    PLR_SPAWN_ANGLE_DST = 0x5F0,  /* receives the facing angle on battle-scene entry */
    PLR_POS_HISTORY     = 0x6AC,  /* array of float pairs (recent positions) */
    PLR_WEAPON_SLOT     = 0x828,  /* weapon / challenge status object */
    PLR_EQUIP           = 0x84C   /* equipment record */
};
#define PLR_F32_ZERO        (GUEST_R2 - 0x69B8)   /* f32 0.0 */
#define PLR_ANGLE_PER_RAD   G_ATAN2_TO_ANGLE_ADDR           /* f64 10430.38 = 65536 / (2 pi): radians to angle units */

/* Attack-area record (0x124 bytes each, the array starts at player + 0x5C) written by ComputeAttackArea. */
enum {
    ATKREC_ARRAY        = 0x5C,
    ATKREC_STRIDE       = 0x124,
    ATKREC_ORIGIN       = 0x1C,   /* vec3 copied from the player's attack origin */
    ATKREC_REACH        = 0x28,   /* f32 reach: radius + forward range */
    ATKREC_COS_A        = 0x2C,   /* f32 cosine of ANGLE_A */
    ATKREC_COS_B        = 0x30,   /* f32 cosine of ANGLE_B */
    ATKREC_ANGLE_A      = 0x34,   /* angle (65536 per turn) */
    ATKREC_ANGLE_B      = 0x38,
    ATKREC_RADIUS       = 0x3C,   /* f32 radius */
    ATKREC_SUB_A        = 0x40,   /* sub-object cleared when the kind changes */
    ATKREC_SUB_B        = 0x9C
};
#define ATK_MELEE_REACH     (GUEST_R2 - 0x6E2C)   /* f32 15.0: reach of the kind-1 (bare-hand) area */
#define ATK_FORWARD_DIST    (GUEST_R2 - 0x6E28)   /* f32 50.0: distance in front of the player of the kind-3 case 0x8009C5AC point */
#define ATK_BARE_RADIUS     (GUEST_R2 - 0x6E50)   /* f32 0.0: radius of the kind-1 area */
#define ATK_JUMPTABLE       G_ATK_JUMPTABLE           /* kind-3 technique jump table (19 entries) */

/* Attack-parameter records: the ItemPMT_GetWeaponRange record (kind 1 / 2 areas) and the Tech_ComputeLevelParams
 * record (kind 3 / 4 areas), as read by ComputeAttackArea. */
enum {
    WPNRANGE_RADIUS     = 0x4,    /* f32 radius (offset 0 is the f32 reach) */
    WPNRANGE_ANGLE_A    = 0x8,    /* angle copied to ATKREC_ANGLE_A */
    WPNRANGE_ANGLE_B    = 0xC,    /* angle copied to ATKREC_ANGLE_B */
    WPNRANGE_VALUE      = 0x10,   /* value passed to Object_Set4H (the first two fields are reach and radius) */
    TECHPARAMS_REACH    = 0x8,    /* f32 added to the radius for ATKREC_REACH */
    TECHPARAMS_RADIUS   = 0xC,    /* f32 radius */
    TECHPARAMS_ANGLE_A  = 0x18,   /* angle copied to ATKREC_ANGLE_A */
    TECHPARAMS_ANGLE_B  = 0x1C,   /* angle copied to ATKREC_ANGLE_B */
    TECHPARAMS_VALUE    = 0x22    /* s8 value passed to Object_Set4H */
};

/* Talk packet (TObjNpcBase_ByteSwapTalkPacket): the 16-bit and 32-bit fields it byte-swaps. */
enum {
    TALKPKT_H2 = 2, TALKPKT_H4 = 4, TALKPKT_H6 = 6, TALKPKT_H8 = 8, TALKPKT_HA = 0xA,   /* 16-bit fields */
    TALKPKT_W0C = 0xC, TALKPKT_W10 = 0x10, TALKPKT_W14 = 0x14                           /* 32-bit fields */
};

/* Collision query result (csnCheckPluralVector / PolyBuff) and its hit records (COLLHIT_* as in sys/scene_54.c). */
enum {
    COLLRES_HITS        = 4,      /* -> array of hit records (the first starts with the contact point) */
    COLLRES_INDEX       = 8,      /* s32 index of the chosen hit record */
    COLLRES_PUSH        = 0xC,    /* f32 distance scaled with the hit normal for the push-out */
    COLLHIT_SIZE        = 0x1C,   /* hit record: vec3 point, vec3 normal, u32 flags */
    COLLHIT_NORMAL      = 0xC,
    MV_VEC_SIZE         = 0xC     /* bytes of a vec3 (ring vectors, ring pointer stride) */
};

/* Stack slots of MoveWithCollision. */
enum {
    MV_HIT_NORMAL       = 8,      /* vec3: normal of the wall hit by the ring probe */
    MV_WALL_NORMAL      = 0x14,   /* vec3: normal of the first wall (copied from the ring) */
    MV_TARGET           = 0x20,   /* vec3: the slid target position */
    MV_TARGET_Y         = 0x24,
    MV_TARGET_Z         = 0x28,
    MV_SLIDE_OUT        = 0x2C,   /* vec3: slide result */
    MV_SLIDE_OUT_Z      = 0x34,
    MV_DOT_VEC          = 0x38,   /* vec3: projection scratch */
    MV_HIT_POINT        = 0x44,   /* vec3: the wall contact point */
    MV_HIT_POINT_Y      = 0x48,
    MV_HIT_POINT_Z      = 0x4C,
    MV_DIR              = 0x50,   /* vec3: normalised move direction / difference */
    MV_DIR_Y            = 0x54,
    MV_MOVE_X           = 0x5C,   /* vec3: the movement vector (y at +0x60, z at +0x64) */
    MV_MOVE_Y           = 0x60,
    MV_MOVE_Z           = 0x64,
    MV_SEG_END          = 0x68,   /* vec3: end point of the single-vector test */
    MV_SEG_START        = 0x74,   /* vec3: start point of the single-vector test */
    MV_SEG_END_Y        = 0x6C,
    MV_SEG_END_Z        = 0x70,
    MV_SEG_START_Y      = 0x78,
    MV_SEG_START_Z      = 0x7C,
    MV_QUERY            = 0x80,   /* collision query: +0 vector count, +4 radius, +8 flags, +0xC start point, +0x18 ring pointer */
    MV_QUERY_RADIUS     = 0x84,
    MV_QUERY_FLAGS      = 0x88,
    MV_QUERY_START_X    = 0x8C,
    MV_QUERY_START_Y    = 0x90,
    MV_QUERY_START_Z    = 0x94,
    MV_QUERY_RING_PTR   = 0x98,
    MV_RING             = 0x9C,   /* ring of 8 offset vectors (0xC bytes each) */
    MV_RING_Y           = 0xA0,
    MV_RING_Z           = 0xA4
};
#define MV_F32_PAD_HEIGHT   (GUEST_R2 - 0x6980)   /* f32 5.0: probe height above the player position */
#define MV_F32_RADIUS_PAD   (GUEST_R2 - 0x697C)   /* f32 4.0: added to the movement length for the ring radius */
#define MV_F32_WALL_DOT_MAX (GUEST_R2 - 0x6978)   /* f32 -0.87: the wall counts as blocking when dot(dir, normal) is above this */
#define MV_F32_EPSILON      (GUEST_R2 - 0x6998)   /* f32 1e-5 */
#define MV_COLL_FLAGS       0x28A0                /* collision query flag word */
#define MV_RING_COUNT       8                     /* vectors of the probe ring */
#define MV_RING_STEP        0x2000                /* angle step between ring vectors (1/8 turn) */

/* Fields of a group-A/B NPC object (TObjNpcBase) used by Update. */
enum {
    NPCB_TRIGGER_A      = 0x3A0,  /* s32 id of the trigger whose set state shows the NPC */
    NPCB_TRIGGER_B      = 0x3A4,  /* s32 id of the trigger that hides it */
    NPCB_NOTIFY_FLAG    = 0x3A8,  /* s32 > 0: tell every player slot about this NPC */
    NPCB_TRIGGER_SRC    = 0x38C,  /* s32 selects which trigger table (0 = first, else second) */
    NPCB_VISIBLE        = 0x390,  /* s32 1 = volume enabled */
    NPCB_STATE          = 0x326   /* s16 behaviour state: 0 idle .. 5 talk */
};
#define NPCB_CLEAR_FLAGS    0x1B3F    /* motion flags cleared at the end of every update */

/* Vtable slots of PlyMotionSet (offsets into its vtable) and fields of the quest menu object. */
enum {
    MOTIONSET_VT_8 = 0x8,         /* slot returning the motion file of a set / index */
    MOTIONSET_VT_10 = 0x10,       /* slot: availability check */
    MOTIONSET_VT_20 = 0x20,       /* slot: load the set data */
    MOTIONSET_VT_134 = 0x134,     /* slot returning the output chunk-reference array */
    VT_SLOT_12C = 0x12C,          /* vtable slot returning the motion count per set */
    QMENU_FLAGS = 0x28,           /* flags word of the quest menu window (bit 0: run the close thunk) */
    QMENU_WINDOW_A = 0x30,        /* first window pointer */
    QMENU_WINDOW_B = 0x34,        /* second window pointer */
    QMENU_STATE = 0x38,           /* state, set to 7 when a window is closed */
    QMENU_VIRTUAL_DELETE = 0x4C   /* non-zero: window A is closed through its virtual delete */
};

/* TObject / destructor common: vtable pointer. */
enum { OBJ_VTABLE = 0x18, MOTIONSET_VTABLE = 8 };

/* Quest-download records (4 x 0x3C bytes at 0x804A6F40). */
#define DLQ_RECORDS         G_DLQ_RECORDS
enum { DLQ_RECORD_SIZE = 0x3C, DLQ_BUFFER = 0x38 };

/* Set-data (object / enemy .dat) globals. */
#define SETDAT_FILE_BUF     G_SETDAT_FILE_BUF   /* u32 -> the 0x8000-byte read buffer */
#define SETDAT_FILE_BUF_CAP G_SETDAT_FILE_BUF_CAP   /* s32 capacity of that buffer */
#define SETDAT_OBJ_COUNTER  G_SETDAT_OBJ_COUNTER   /* running object id counter */
#define SETDAT_SET_COUNTER  G_SETDAT_SET_COUNTER   /* running set id counter */
#define SETDAT_FLAGS        G_LEVEL_LOAD_DONE_8057CCF4   /* s16 set-data state flags */
enum { SETDAT_OBJ_RECORD = 0x44, SETDAT_ENEMY_RECORD = 0x48 };
/* Fields of the 0x44-byte object records / 0x48-byte enemy records read from the .dat files. */
enum {
    SETDAT_REC_SET_ID   = 4,      /* u16 set id, written by ObjectSet_AssignIds */
    SETDAT_REC_STATE    = 2,      /* s16 saved state, cleared when loaded */
    SETDAT_OBJ_REC_ID   = 8,      /* u16 object id (running counter + SETDAT_OBJ_ID_BASE) */
    SETDAT_ENEMY_REC_ID = 0xA,    /* u16 enemy id */
    SETDAT_OBJ_ID_BASE  = 0x4000
};
/* Per-scene saved-state list of the set data (the 0x18-byte scene record layout is SETREC_* in sys/scene_55.c). */
enum {
    SETREC_OBJ_COUNT    = 0x0,    /* s32 object count */
    SETREC_ENEMY_COUNT  = 0x4,    /* s32 enemy count */
    SETREC_OBJ_IDS      = 0x10,   /* -> packed 8-byte entries of the objects (id, state) */
    SETREC_ENEMY_IDS    = 0x14,   /* -> packed 8-byte entries of the enemies */
    SETREC_SIZE         = 0x18,
    SETSAVE_ID          = 0,      /* u16 id of a packed entry */
    SETSAVE_STATE       = 2,      /* s16 saved state of a packed entry */
    SETSAVE_SIZE        = 8
};

/* r13 small-data globals (names as in the other port files where they exist). */
#define SD_QUEST_FILE_RUN       G_QUEST_FILE_MODE_RUN   /* -> quest file running its quest thread (QUEST_FILE_MODE_RUN in sys/item_pmt.c) */
#define SD_QUEST_FILE_LOAD      G_QUEST_FILE_MODE_LOAD   /* -> quest file that is only loaded (QUEST_FILE_MODE_LOAD in sys/item_pmt.c) */
#define SD_NPC_TOWN_MOTION      G_SD_NPC_TOWN_MOTION   /* -> the town motion file-cache entry */
#define SD_TASK_PARENT_5068     G_SD_TASK_PARENT_5068   /* task parent handed to the TForceOperate constructor */
#define SD_TASK_PARENT_5050     G_SD_TASK_PARENT_5050   /* task list the NPC player objects are parented to (TIMER_PARENT_LIST in sys/ply_on_count_over.c) */
#define R13_TASK_PARENT         G_WINDOWCTRL_OWNER   /* parent object of the NPC player constructors (as in quest/qopa.c) */
#define SD_QUESTCOL_CTRL        G_SD_QUESTCOL_CTRL   /* the quest collision base object (as in sys/sys_init_84.c) */
#define SD_QUESTCOLCTRL_CLASS   SMALL_DATA(-0x7AF4)   /* class word stored at +0 of a TQuestColCtrl */
#define SD_NET_SEND_MODE        G_SD_NET_SEND_MODE   /* s32: 1 = send through the network dispatcher */
#define SD_UDP_LIST             G_SD_UDP_LIST   /* -> the UDP peer manager (G_UdpList in sys/boot_switcher_dol.c) */
enum { NPCTAB_COUNT = 0x19, NPCTAB_STRIDE = 0x36 };   /* table at 0x8046AAD8: entries, bytes per entry */
enum { NPCSPAWN_COUNT = 0x1C };   /* TNpcPlayer_CreateFromPlayer task: number of slots visited */
enum { SPAWNREC_SIZE = 0x14 };   /* bytes per spawn record of the table at 0x804A2C88 (index = scene entry) */
enum { UDPLIST_FIRST_PEER = 0x14, UDPPEER_NEXT = 0xC };   /* peer manager: first peer node; node: next node */
#define SD_LOOPBACK_DISPATCH    SMALL_DATA(-0x5530)   /* 1 while a packet is dispatched locally (net/net.c) */
#define SD_BGM_STARTED          G_SD_BGM_STARTED   /* 1 once the quest BGM was started */
#define SD_BGM_FORCE            G_SD_BGM_FORCE   /* non-zero: start the BGM even without a battle object */
#define SD_BGM_DECK             G_SD_BGM_DECK   /* deck id the BGM is chosen for */
#define SD_BGM_CTRL_INSTANCE    G_SD_BGM_CTRL_INSTANCE   /* the live TQuestBgmCtrl (set by its constructor) */
#define SD_DL_WINDOW            SMALL_DATA(-0x5464)   /* quest-download window (0 = none) */
#define QVM_G_RETRY_PENDING     G_QVM_G_RETRY_PENDING   /* as in net/quest_vm_down_load_server.c */
#define SD_DL_FLAG_545C         SMALL_DATA(-0x545C)
#define SD_DL_FLAG_5458         SMALL_DATA(-0x5458)
#define SD_DL_COUNTER_5478      SMALL_DATA(-0x5478)   /* the four quest-download counters */
#define SD_DL_COUNTER_5474      SMALL_DATA(-0x5474)
#define SD_DL_COUNTER_5470      SMALL_DATA(-0x5470)
#define SD_DL_COUNTER_546C      SMALL_DATA(-0x546C)
#define SD_SETDAT_CLEARED_A     G_SD_SETDAT_CLEARED_A   /* cleared with the other set-data counters */
#define SD_SETDAT_CLEARED_B     G_SD_SETDAT_CLEARED_B
#define SD_SET_SLOT_COUNTER     G_SD_SET_SLOT_COUNTER   /* as in sys/sys_init_84.c */
#define SD_SET_ID_COUNTER       G_SD_SET_ID_COUNTER
#define SD_DOORREC_BUFFER       G_SD_DOORREC_BUFFER   /* door record buffer (SD_DOORREC_BUFFER in sys/scene_55.c) */
#define SD_DOORREC_COUNT        G_SD_DOORREC_COUNT
#define SD_SETDAT_BUFFER_B      G_SD_SETDAT_BUFFER_B   /* second buffer / count pair, cleared with the door records */
#define SD_SETDAT_COUNT_B       G_SD_SETDAT_COUNT_B
#define SD_SETENEMY_BUFFER      G_SD_SETENEMY_BUFFER   /* enemy set records (sys/scene_55.c) */
#define SD_SETOBJ_BUFFER        G_SD_SETOBJ_BUFFER   /* object set records */
#define SD_SET_SUB              SMALL_DATA(-0x5268)   /* current scene sub of the set data (-1 = none) */
#define SD_SET_SCENE            SMALL_DATA(-0x5264)   /* scene the set data was loaded for */
#define SD_NPC_COUNTER_49D8     SMALL_DATA(-0x49D8)   /* the NPC counter cleared by Npc_Init */
#define NPC_PRESET_PENDING      SMALL_DATA(-0x56E4)   /* as in sys/ply_on_count_over.c */

/* helper from draft 3 */
/* Helper shared by the three TNpcGroupA status functions: the original's
 *   extsh r3; lis r0,0x4330; xoris r3,r3,0x8000; stw r3,A+4(r1); lfd f1,0x6540(0x803E0000); stw r0,A(r1);
 *   lfd f0,A(r1); fsubs f0,f0,f1; fmuls f0,f0,f31; fctiwz f0,f0; stfd f0,B(r1); lwz r4,B+4(r1)
 * Returns the r4 value (the truncated product); f1 = the 2^52 magic constant, r0 = 0x43300000 afterwards. */
static u32 nq56_convert(CPUState* ctx, u32 sp, u32 A, u32 B, u32 stat) {
    const s32 value = (s32)(s16)stat;
    ctx->gpr[0] = NPCA_MAGIC_DOUBLE_HI;
    g_w32(ctx, sp + A + 4, (u32)value ^ 0x80000000u);
    ctx->fpr[1] = read_f64(ctx, NPCA_MAGIC_DOUBLE_BIAS /* lis -0x7fc2; lfd 0x6540 */);
    g_w32(ctx, sp + A, NPCA_MAGIC_DOUBLE_HI);
    ctx->fpr[0] = read_f64(ctx, sp + A);
    set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[31]));
    u64 converted;
    if (ppc_fctiw(ctx, ctx->fpr[0], true, &converted)) {
        union { u64 u; double d; } v = { converted }; ctx->fpr[0] = v.d;
    }
    union { double d; u64 u; } bits = { ctx->fpr[0] };
    g_w32(ctx, sp + B, (u32)(bits.u >> 32)); g_w32(ctx, sp + B + 4, (u32)bits.u);
    ctx->gpr[4] = g_u32(ctx, sp + B + 4);
    return ctx->gpr[4];
}

/* helper from draft 4 */
/* shared tail of TickStatus02/10: the stat drain through the magic-double conversion (stack temps at sp+8..sp+0x14) */
static void nq56_buff_drain(CPUState* ctx, u32 obj, u32 sp, u32 flag) {
    g_w32(ctx, obj + NPCA_STATUS_BITS_COPY, g_u32(ctx, obj + NPCA_STATUS_FLAGS) & 0x3Fu);
    guest_call(ctx, PSO3_TObjPlayer_GetBuffMultiplier, obj, flag);
    ctx->fpr[31] = -ctx->fpr[1];                                   /* fneg f31, f1 */
    const s32 s16v = (s32)(s16)guest_call(ctx, PSO3_TObjPlayer_GetS16_2C4, obj);  /* PSO3_TObjPlayer_GetS16_2C4, extsh */
    ctx->fpr[1] = read_f64(ctx, NPCA_MAGIC_DOUBLE_BIAS /* lis -0x7fc2; lfd 0x6540 */);
    g_w32(ctx, sp + NPCA_STK_A + 4, (u32)s16v ^ 0x80000000u);
    g_w32(ctx, sp + NPCA_STK_A, NPCA_MAGIC_DOUBLE_HI);
    double f0 = read_f64(ctx, sp + NPCA_STK_A);
    f0 = (double)(float)(f0 - ctx->fpr[1]);                        /* fsubs */
    f0 = (double)(float)(f0 * ctx->fpr[31]);                       /* fmuls */
    union { double d; u64 u; } o; o.d = f0;
    u64 bits = o.u;
    if (!ppc_fctiw(ctx, f0, true, &bits)) bits = o.u;              /* fctiwz */
    g_w32(ctx, sp + NPCA_STK_B, (u32)(bits >> 32));
    g_w32(ctx, sp + NPCA_STK_B + 4, (u32)bits);
    ctx->fpr[0] = ((union { u64 u; double d; }){ bits }).d;
    guest_call(ctx, PSO3_TObjPlayer_AddStat2CC, obj, g_u32(ctx, sp + NPCA_STK_B + 4));
}

/* helper from draft 5 */
/* Group 5: NPC group A buff tick, NPC base update/dtors, player set, set-data loader, motion loader, NPC init. */

/* the shared tail of TickDefenseBuff: undo the defense buff (stat 2CE += -multiplier * stat 2C6) and zero the vector at +0x278.
 * `in` / `out` are the two stack scratch slots the original used for the int->double and double->int conversions. */
static void nq56_buff_undo(CPUState* ctx, u32 self, u32 sp, u32 in, u32 out) {
    guest_call(ctx, PSO3_TObjPlayer_GetBuffMultiplier, self, 3);
    ctx->fpr[31] = -ctx->fpr[1];                                   /* fneg f31, f1 */
    s32 stat = (s32)(s16)guest_call(ctx, PSO3_TObjPlayer_GetBaseStat2C6, self);       /* extsh */
    g_w32(ctx, sp + in + 4, (u32)stat ^ 0x80000000u);               /* xoris */
    g_w32(ctx, sp + in, NPCA_MAGIC_DOUBLE_HI);
    ctx->fpr[1] = read_f64(ctx, NPCA_MAGIC_DOUBLE_BIAS /* lis -0x7fc2; lfd 0x6540 */);
    ctx->fpr[0] = read_f64(ctx, sp + in);
    set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));              /* fsubs */
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[31]));             /* fmuls */
    u64 bits;
    union { double d; u64 u; } conv = { ctx->fpr[0] };
    bits = conv.u;
    if (ppc_fctiw(ctx, ctx->fpr[0], true, &bits)) { union { u64 u; double d; } v = { bits }; ctx->fpr[0] = v.d; }
    g_w32(ctx, sp + out, (u32)(bits >> 32));
    g_w32(ctx, sp + out + 4, (u32)bits);
    guest_call(ctx, PSO3_TObjPlayer_AddStat2CE, self, g_u32(ctx, sp + out + 4));
    guest_call(ctx, PSO3_Vec3_Zero, self + NPCA_FX_DEFENSE_BUFF);
}

/** 8001599C PSO3_TNpcGroupA_TickDefenseBuff (154 instructions). Ticks the defense-buff status slot 3: counts the timer, plays the buff sound and spawns the follow effect every 45 ticks, and when the buff runs out (or the state is 2) removes the stat change. Returns 1 while the buff is active, else 0. */
void port_TNpcGroupA_TickDefenseBuff(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const f64 oldf31 = ctx->fpr[31], oldp31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    u32 result;
    ctx->gpr[31] = self;
    /* slot 3 = defense buff: is it set at all? */
    if ((s32)guest_call(ctx, PSO3_TObjEnemy_StatusSlot_GetValue, self, 3) > 0) {
        /* count the timer down by one; > 0 means the buff is still running */
        const s32 timer = (s32)guest_call(ctx, PSO3_TNpcGroupA_StatusSlot_AddTimer, self, 3, 0xFFFFFFFFu);
        if (timer > 0) {
            if (timer - port_div(timer, NPCA_FX_PERIOD) * NPCA_FX_PERIOD == 0 && guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, 0x02000000u) == 0) {
                const s32 id = (s32)guest_call(ctx, PSO3_TNpcGroupA_StatusSlot_GetId, self, 3);
                if (id == 0xA || id == 0xC) {
                    const u32 method = g_u32(ctx, g_u32(ctx, self + NPCA_VTABLE) + (id == 0xA ? 0x11C : 0x120));
                    ctx->gpr[12] = method; ctx->ctr = method;
                    guest_call(ctx, method, self);
                    int play = 1;
                    if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, 0x10000000u) != 0)
                        play = guest_call(ctx, PSO3_TObjPlayer_IsState324Eq1, self) != 0;
                    if (play) guest_call(ctx, PSO3_SE_Play_80130608, id == 0xA ? 0x40020E2Cu : 0x4002182Du, self + NPCA_POS, 0, 0);
                }
                const u32 p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x64);
                if (p != 0) {
                    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x7F64));
                    guest_call(ctx, PSO3_TTecFollowEffect_Ctor, p, G_NPCA_DEFENSE_BUFF_FX_PARAMS /* lis -0x7fc2; addi 0x6510 */, G_NPCA_BUFF_FX_PARAMS_B /* lis -0x7fc2; addi 0x6520 */,
                               NPCA_FX_PERIOD, self, g_u32(ctx, G_GAME_OBJ_ROOT_C));
                }
            }
            ctx->gpr[3] = 1;
            result = 1;
        } else {
            nq56_buff_undo(ctx, self, sp, NPCA_STK_A, NPCA_STK_B);
            ctx->gpr[3] = 0;
            result = 0;
        }
    } else {
        if (guest_call(ctx, PSO3_TObjPlayer_IsState324Eq2, self) != 0) nq56_buff_undo(ctx, self, sp, NPCA_STK_B, NPCA_STK_A);
        ctx->gpr[3] = 0;
        result = 0;
    }
    ctx->gpr[3] = result;
    ctx->fpr[31] = oldf31;
    ctx->ps1[31] = (f64)(f32)oldp31;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 80015C1C PSO3_TNpcGroupA_TickAttackBuff (196 instructions). Per-tick handling of the attack-buff status slot 2: while the timer runs it plays the buff sound / spawns the follow effect every 45 ticks (returns 1), when it expires it removes the stat modifiers and clears the vector at +0x26C (returns 0). */
void port_TNpcGroupA_TickAttackBuff(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const f64 s0 = ctx->fpr[31], s1 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    port_save_fpr(ctx, sp + 0x30, 31);
    ctx->gpr[31] = self;
    u32 result;
    if ((s32)guest_call(ctx, PSO3_TObjEnemy_StatusSlot_GetValue, self, 2) > 0) {
        /* slot 2 = attack buff: count the timer down by one */
        const s32 timer = (s32)guest_call(ctx, PSO3_TNpcGroupA_StatusSlot_AddTimer, self, 2, 0xFFFFFFFFu);
        if (timer > 0) {
            if (timer % NPCA_FX_PERIOD == 0 && guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, 0x02000000u) == 0) {
                const s32 id = (s32)guest_call(ctx, PSO3_TNpcGroupA_StatusSlot_GetId, self, 2);
                if (id == 9 || id == 11) {
                    const u32 method = g_u32(ctx, g_u32(ctx, self + NPCA_VTABLE) + (id == 9 ? 0x114u : 0x118u));
                    ctx->gpr[12] = method; ctx->ctr = method;
                    guest_call(ctx, method, self);
                    if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, 0x10000000u) == 0 || guest_call(ctx, PSO3_TObjPlayer_IsState324Eq1, self) != 0)
                        guest_call(ctx, PSO3_SE_Play_80130608, id == 9 ? 0x4002282Au : 0x4002262Bu, self + NPCA_POS, 0, 0);
                }
                const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x64);
                if (mem != 0) {
                    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x7F64));
                    guest_call(ctx, PSO3_TTecFollowEffect_Ctor, mem, G_NPCA_ATTACK_BUFF_FX_PARAMS /* lis -0x7fc2; addi 0x6500 */,
                               G_NPCA_BUFF_FX_PARAMS_B /* lis -0x7fc2; addi 0x6520 */, NPCA_FX_PERIOD, self, g_u32(ctx, G_GAME_OBJ_ROOT_C));
                }
            }
            result = 1;
        } else {
            /* buff expired: take back both stat changes (2C8 from 2C0, 2CA from 2C2) */
            for (int k = 0; k < 2; k++) {
                guest_call(ctx, PSO3_TObjPlayer_GetBuffMultiplier, self, 2);
                ctx->fpr[31] = -ctx->fpr[1];
                const u32 stat = guest_call(ctx, k == 0 ? PSO3_TObjPlayer_GetBaseStat2C0 : PSO3_TObjPlayer_GetBaseStat2C2, self);
                const u32 amount = nq56_convert(ctx, sp, k == 0 ? NPCA_STK_A : NPCA_STK_C, k == 0 ? NPCA_STK_B : NPCA_STK_D, stat);
                guest_call(ctx, k == 0 ? PSO3_TObjPlayer_AddStat2C8 : PSO3_TObjPlayer_AddStat2CA, self, amount);
            }
            guest_call(ctx, PSO3_Vec3_Zero, self + NPCA_FX_ATTACK_BUFF);
            result = 0;
        }
    } else {
        result = 0;
        if (guest_call(ctx, PSO3_TObjPlayer_IsState324Eq2, self) != 0) {
            for (int k = 0; k < 2; k++) {
                guest_call(ctx, PSO3_TObjPlayer_GetBuffMultiplier, self, 2);
                ctx->fpr[31] = -ctx->fpr[1];
                const u32 stat = guest_call(ctx, k == 0 ? PSO3_TObjPlayer_GetBaseStat2C0 : PSO3_TObjPlayer_GetBaseStat2C2, self);
                const u32 amount = nq56_convert(ctx, sp, k == 0 ? NPCA_STK_D : NPCA_STK_B, k == 0 ? NPCA_STK_C : NPCA_STK_A, stat);
                guest_call(ctx, k == 0 ? PSO3_TObjPlayer_AddStat2C8 : PSO3_TObjPlayer_AddStat2CA, self, amount);
            }
            guest_call(ctx, PSO3_Vec3_Zero, self + NPCA_FX_ATTACK_BUFF);
        }
    }
    ctx->gpr[3] = result;
    ctx->fpr[31] = s0; ctx->ps1[31] = (f64)(f32)s1;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x40);
}

/** 80015F2C PSO3_TNpcGroupA_TickStatus03 (73 instructions). Per-tick handling of the poison-type status (flag 4, slot 1): while the timer runs it re-applies the motion/field flags and spawns the poison effect every 45 ticks (returns 1); on expiry it removes the stat modifier and clears the vector at +0x260 (returns 0). */
void port_TNpcGroupA_TickStatus03(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const f64 s0 = ctx->fpr[31], s1 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    port_save_fpr(ctx, sp + 0x20, 31);
    g_w32(ctx, sp + 0x18, old30); g_w32(ctx, sp + 0x1C, old31);   /* stmw r30 */
    ctx->gpr[30] = self;
    u32 result = 0;
    if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, 4) != 0) {
        const s32 timer = (s32)guest_call(ctx, PSO3_TNpcGroupA_StatusSlot_AddTimer, self, 1, 0xFFFFFFFFu);
        ctx->gpr[31] = (u32)timer;
        if (timer > 0) {
            guest_call(ctx, PSO3_TObjMotion_ClearFlags30, self, 0x3C);
            guest_call(ctx, PSO3_TObjFieldBase_OrFlags30, self, 4);
            if (timer % NPCA_FX_PERIOD == 0) guest_call(ctx, PSO3_TNpcGroupA_SpawnFxPoison, self, 1);
            result = 1;
        } else {
            guest_call(ctx, PSO3_TObjMotion_ClearFlags30, self, 0x3C);
            g_w32(ctx, self + NPCA_STATUS_BITS_COPY, g_u32(ctx, self + NPCA_STATUS_FLAGS) & 0x3Fu);
            if (g_u16(ctx, self + NPCA_KIND) >= 0x1000u) {
                guest_call(ctx, PSO3_TObjPlayer_GetBuffMultiplier, self, 1);
                ctx->fpr[31] = -ctx->fpr[1];
                const u32 stat = guest_call(ctx, PSO3_TObjPlayer_GetS16_2C4, self);
                const u32 amount = nq56_convert(ctx, sp, NPCA_STK_A, NPCA_STK_B, stat);
                guest_call(ctx, PSO3_TObjPlayer_AddStat2CC, self, amount);
            }
            guest_call(ctx, PSO3_Vec3_Zero, self + NPCA_FX_STATUS);
        }
    }
    ctx->gpr[3] = result;
    ctx->fpr[31] = s0; ctx->ps1[31] = (f64)(f32)s1;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 80016050 PSO3_TNpcGroupA_TickStatus02 (73 instructions). Per-tick status 0x20 of a group-A NPC: while the status timer runs it refreshes flags and plays a sound every 45 ticks, when it ends it drains the stat by the buff multiplier and clears the vector at +0x260. Returns 1 while active, 0 otherwise. */
void port_TNpcGroupA_TickStatus02(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const f64 s0 = ctx->fpr[31], s1 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    port_save_fpr(ctx, sp + 0x20, 31);
    ctx->gpr[30] = obj;
    if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, obj, 0x20) == 0) {
        ctx->gpr[3] = 0;
    } else {
        const s32 t = (s32)guest_call(ctx, PSO3_TNpcGroupA_StatusSlot_AddTimer, obj, 1, (u32)-1);   /* StatusSlot_AddTimer */
        ctx->gpr[31] = (u32)t;
        if (t > 0) {
            guest_call(ctx, PSO3_TObjMotion_ClearFlags30, obj, 0x3C);               /* ClearFlags30 */
            guest_call(ctx, PSO3_TObjFieldBase_OrFlags30, obj, 0x20);               /* OrFlags30 */
            if (t - port_div(t, NPCA_FX_PERIOD) * NPCA_FX_PERIOD == 0)
                guest_call(ctx, PSO3_SE_Play_80130608, 0x9E0Fu /* lis 1; addi -0x61f1 */, obj + NPCA_POS, 0, 0);   /* SE_Play */
            ctx->gpr[3] = 1;
        } else {
            guest_call(ctx, PSO3_TObjMotion_ClearFlags30, obj, 0x3C);
            nq56_buff_drain(ctx, obj, sp, 1);
            guest_call(ctx, PSO3_Vec3_Zero, obj + NPCA_FX_STATUS);             /* Vec3_Zero */
            ctx->gpr[3] = 0;
        }
    }
    ctx->fpr[31] = s0; ctx->ps1[31] = (f64)(f32)s1;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 800162D0 PSO3_TNpcGroupA_TickStatus10 (106 instructions). Per-tick handling of the group-A NPC statuses 0x4000 (timer type 4) and 2 (timer type 0, confuse effect); drains the stat and clears +0x254 when the second one ends. Returns 1 while a status is active, 0 otherwise. */
void port_TNpcGroupA_TickStatus10(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const f64 s0 = ctx->fpr[31], s1 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    port_save_fpr(ctx, sp + 0x20, 31);
    ctx->gpr[30] = obj;
    if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, obj, 0x4000) != 0 && g_u16(ctx, obj + NPCA_KIND) >= 0x1000) {
        if ((s32)guest_call(ctx, PSO3_TNpcGroupA_StatusSlot_AddTimer, obj, 4, (u32)-1) <= 0) {
            guest_call(ctx, PSO3_Vec3_Zero, obj + NPCA_FX_STATUS_4000);
            guest_call(ctx, PSO3_TObjMotion_ClearFlags30, obj, 0x4000);
        }
        ctx->gpr[3] = 1;
    } else if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, obj, 2) == 0) {
        ctx->gpr[3] = 0;
    } else {
        const s32 t = (s32)guest_call(ctx, PSO3_TNpcGroupA_StatusSlot_AddTimer, obj, 0, (u32)-1);
        ctx->gpr[31] = (u32)t;
        if (g_u16(ctx, obj + NPCA_KIND) < 0x1000) {
            if (t <= 0) {
                guest_call(ctx, PSO3_TNpcGroupA_SpawnFxConfuse, obj, 1);              /* SpawnFxConfuse */
                guest_call(ctx, PSO3_TNpcGroupA_StatusSlot_SetTimer, obj, 0, NPCA_FX_PERIOD);        /* StatusSlot_SetTimer */
            }
            ctx->gpr[3] = 1;
        } else if (t > 0) {
            guest_call(ctx, PSO3_TObjMotion_ClearFlags30, obj, 3);
            guest_call(ctx, PSO3_TObjFieldBase_OrFlags30, obj, 2);
            if (t - port_div(t, NPCA_FX_PERIOD) * NPCA_FX_PERIOD == 0) guest_call(ctx, PSO3_TNpcGroupA_SpawnFxConfuse, obj, 1);
            ctx->gpr[3] = 1;
        } else {
            guest_call(ctx, PSO3_TObjMotion_ClearFlags30, obj, 3);
            nq56_buff_drain(ctx, obj, sp, 0);
            guest_call(ctx, PSO3_Vec3_Zero, obj + NPCA_FX_CONFUSE);
            ctx->gpr[3] = 0;
        }
    }
    ctx->fpr[31] = s0; ctx->ps1[31] = (f64)(f32)s1;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 800165A4 PSO3_TNpcGroupA_UpdateStatusExpiry (100 instructions). If flag 0x40 is set it calls virtual method +0xC8 and returns 1; otherwise, for state 324 == 2, removes the stat modifiers of expired status slots 0 and 1 and clears the vectors at +0x254 / +0x260 (returns 0). */
void port_TNpcGroupA_UpdateStatusExpiry(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const f64 s0 = ctx->fpr[31], s1 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    port_save_fpr(ctx, sp + 0x20, 31);
    ctx->gpr[31] = self;
    u32 result = 0;
    if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, 0x40) != 0) {
        const u32 method = g_u32(ctx, g_u32(ctx, self + NPCA_VTABLE) + 0xC8);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self);
        result = 1;
    } else if (guest_call(ctx, PSO3_TObjPlayer_IsState324Eq2, self) != 0) {
        if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, 3) == 0) {
            if ((s32)guest_call(ctx, PSO3_TNpcGroupA_StatusSlot_GetId, self, 0) == 0x10) {
                guest_call(ctx, PSO3_TObjPlayer_GetBuffMultiplier, self, 0);
                ctx->fpr[31] = -ctx->fpr[1];
                const u32 stat = guest_call(ctx, PSO3_TObjPlayer_GetS16_2C4, self);
                const u32 amount = nq56_convert(ctx, sp, NPCA_STK_A, NPCA_STK_B, stat);
                guest_call(ctx, PSO3_TObjPlayer_AddStat2CC, self, amount);
            }
            guest_call(ctx, PSO3_Vec3_Zero, self + NPCA_FX_CONFUSE);
        }
        if (guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, self, 0x3C) == 0) {
            const s32 id = (s32)guest_call(ctx, PSO3_TNpcGroupA_StatusSlot_GetId, self, 1);
            if (id >= 2 && id < 4) {
                guest_call(ctx, PSO3_TObjPlayer_GetBuffMultiplier, self, 1);
                ctx->fpr[31] = -ctx->fpr[1];
                const u32 stat = guest_call(ctx, PSO3_TObjPlayer_GetS16_2C4, self);
                const u32 amount = nq56_convert(ctx, sp, NPCA_STK_B, NPCA_STK_A, stat);
                guest_call(ctx, PSO3_TObjPlayer_AddStat2CC, self, amount);
            }
            guest_call(ctx, PSO3_Vec3_Zero, self + NPCA_FX_STATUS);
        }
    }
    ctx->gpr[3] = result;
    ctx->fpr[31] = s0; ctx->ps1[31] = (f64)(f32)s1;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 8009C19C PSO3_TObjPlayer_ComputeAttackArea (344 instructions). Fills the attack-area record #index of the player block (kind r6, sub-kind r7) from the owner's data: flags, size, direction cosines and origin, per weapon/technique kind. */
void port_TObjPlayer_ComputeAttackArea(CPUState* ctx) {
    const u32 self = ctx->gpr[3], owner = ctx->gpr[4], index = ctx->gpr[5];
    const u32 kindArg = ctx->gpr[6], subArg = ctx->gpr[7];
    const u32 old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[30] = owner; ctx->gpr[29] = self; ctx->gpr[28] = kindArg; ctx->gpr[27] = subArg;
    if (owner == 0) goto done;
    {
        const u32 rec = self + index * ATKREC_STRIDE + ATKREC_ARRAY;      /* r31 */
        ctx->gpr[31] = rec;
        if (guest_call(ctx, PSO3_CursorTarget_Matches_Thunk, rec, kindArg & 0xFF, subArg & 0xFF) == 0) {
            guest_call(ctx, PSO3_Object_Clear0F, rec + ATKREC_SUB_A);
            guest_call(ctx, PSO3_Object_Clear0E, rec + ATKREC_SUB_B);
        }
        guest_call(ctx, PSO3_Record_SetByte0_Thunk2, rec, kindArg & 0xFF);
        guest_call(ctx, PSO3_Record_SetByte1_Thunk2, rec, subArg & 0xFF);
        const s32 kind = (s16)kindArg;
        const s32 sub = (s16)subArg;
        u32 params = 0;                                     /* r28 after the table lookups */
        int tail = 0;                                       /* 1 = GetStatus828IfChallenge, 2 = Config_WriteFour */
        if (kind == 1) {
            if (guest_call(ctx, PSO3_TObjPlayer_IsState324Eq3, owner) != 0) goto done;
            guest_call(ctx, PSO3_Record_ClearBit2_Thunk, rec);
            guest_call(ctx, PSO3_Object_Set8, rec, 0x00020000u);
            guest_call(ctx, PSO3_Object_SetCG, rec, 0x00008000u);
            guest_call(ctx, PSO3_Object_Set10B, rec, 0xC0000000u);
            guest_call(ctx, PSO3_Object_Set14B, rec, 0x30040800u);
            guest_call(ctx, PSO3_Object_Set4H, rec, 1);
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, rec + ATKREC_ORIGIN, owner + PLR_ORIGIN_X);
            set_fpr(ctx, 1, g_f32(ctx, ATK_BARE_RADIUS));
            ctx->fpr[0] = ctx->ps1[0] = g_f32(ctx, ATK_MELEE_REACH);
            write_f32(ctx, rec + ATKREC_RADIUS, ctx->fpr[1]);
            write_f32(ctx, rec + ATKREC_REACH, ctx->fpr[0]);
            g_w32(ctx, rec + ATKREC_ANGLE_A, 0x8000);
            g_w32(ctx, rec + ATKREC_ANGLE_B, 0x8000);
            ctx->gpr[3] = g_u32(ctx, rec + ATKREC_ANGLE_A);
            guest_call(ctx, PSO3_Nj_Cos_8038479C, ctx->gpr[3]);
            write_f32(ctx, rec + ATKREC_COS_A, ctx->fpr[1]);
            guest_call(ctx, PSO3_Nj_Cos_8038479C, g_u32(ctx, rec + ATKREC_ANGLE_B));
            write_f32(ctx, rec + ATKREC_COS_B, ctx->fpr[1]);
            goto done;
        } else if (kind == 2) {
            ctx->gpr[3] = guest_call(ctx, PSO3_Item_GetSlotKind6, owner);
            params = guest_call(ctx, PSO3_ItemPMT_GetWeaponRange, ctx->gpr[3], subArg);
            ctx->gpr[28] = params;
            guest_call(ctx, PSO3_Record_ClearBit2_Thunk, rec);
            guest_call(ctx, PSO3_Get0_800121c4_Thunk, self, owner, rec);
            guest_call(ctx, PSO3_Object_SetCG, rec, 0);
            guest_call(ctx, PSO3_Object_Set14B, rec, 0x00040800u);
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, rec + ATKREC_ORIGIN, owner + PLR_ORIGIN_X);
            ctx->fpr[0] = ctx->ps1[0] = g_f32(ctx, params + WPNRANGE_RADIUS);
            write_f32(ctx, rec + ATKREC_RADIUS, ctx->fpr[0]);
            set_fpr(ctx, 1, g_f32(ctx, params));
            ctx->fpr[0] = ctx->ps1[0] = g_f32(ctx, rec + ATKREC_RADIUS);
            ctx->fpr[0] = ctx->ps1[0] = (float)(ctx->fpr[1] + ctx->fpr[0]);
            write_f32(ctx, rec + ATKREC_REACH, ctx->fpr[0]);
            g_w32(ctx, rec + ATKREC_ANGLE_A, g_u32(ctx, params + WPNRANGE_ANGLE_A));
            g_w32(ctx, rec + ATKREC_ANGLE_B, g_u32(ctx, params + WPNRANGE_ANGLE_B));
            guest_call(ctx, PSO3_Nj_Cos_8038479C, g_u32(ctx, rec + ATKREC_ANGLE_A));
            write_f32(ctx, rec + ATKREC_COS_A, ctx->fpr[1]);
            guest_call(ctx, PSO3_Nj_Cos_8038479C, g_u32(ctx, rec + ATKREC_ANGLE_B));
            write_f32(ctx, rec + ATKREC_COS_B, ctx->fpr[1]);
            guest_call(ctx, PSO3_Object_Set4H, rec, g_u32(ctx, params + WPNRANGE_VALUE));
            goto done;
        } else if (kind == 3 || kind == 4) {
            u32 caseIndex = 0;
            if (kind == 3) {
                const u32 u16val = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, owner);
                ctx->gpr[28] = u16val;
                const u32 lvl = guest_call(ctx, PSO3_PlySlotList10_GetTechLevel, owner + PLR_TECH_LEVELS, subArg);
                ctx->gpr[27] = (u32)(s32)(s16)subArg;
                params = guest_call(ctx, PSO3_Tech_ComputeLevelParams, (u32)(s32)(s16)subArg, lvl & 0xFF, u16val);
                caseIndex = (u32)(s32)(s16)subArg;
                tail = 3;
            } else {
                if (sub != 9 && sub != 10) goto done;
                const u32 u16val = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, owner);
                params = guest_call(ctx, PSO3_Tech_ComputeLevelParams, sub == 10 ? 0xF : 0x11, 0xE, u16val);
                tail = sub == 10 ? 1 : 2;
            }
            ctx->gpr[28] = params;
            guest_call(ctx, PSO3_Record_ClearBit2_Thunk, rec);
            ctx->fpr[0] = ctx->ps1[0] = g_f32(ctx, params + TECHPARAMS_RADIUS);
            write_f32(ctx, rec + ATKREC_RADIUS, ctx->fpr[0]);
            set_fpr(ctx, 1, g_f32(ctx, params + TECHPARAMS_REACH));
            ctx->fpr[0] = ctx->ps1[0] = g_f32(ctx, rec + ATKREC_RADIUS);
            ctx->fpr[0] = ctx->ps1[0] = (float)(ctx->fpr[1] + ctx->fpr[0]);
            write_f32(ctx, rec + ATKREC_REACH, ctx->fpr[0]);
            g_w32(ctx, rec + ATKREC_ANGLE_A, g_u32(ctx, params + TECHPARAMS_ANGLE_A));
            guest_call(ctx, PSO3_Nj_Cos_8038479C, g_u32(ctx, rec + ATKREC_ANGLE_A));
            write_f32(ctx, rec + ATKREC_COS_A, ctx->fpr[1]);
            g_w32(ctx, rec + ATKREC_ANGLE_B, g_u32(ctx, params + TECHPARAMS_ANGLE_B));
            guest_call(ctx, PSO3_Nj_Cos_8038479C, g_u32(ctx, rec + ATKREC_ANGLE_B));
            write_f32(ctx, rec + ATKREC_COS_B, ctx->fpr[1]);
            guest_call(ctx, PSO3_Object_Set4H, rec, (u32)g_s8(ctx, params + TECHPARAMS_VALUE));
            if (tail == 1 || tail == 2) {
                guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, rec + ATKREC_ORIGIN, owner + PLR_ORIGIN_X);
                guest_call(ctx, tail == 1 ? PSO3_TObjPlayer_GetStatus828IfChallenge : PSO3_Config_WriteFour, self, owner, rec);
                goto done;
            }
            /* kind 3: jump table at 0x80446C44 indexed by the sign-extended sub-kind */
            if (caseIndex > 0x12) goto done;
            ctx->gpr[27] = caseIndex;
            const u32 target = g_u32(ctx, ATK_JUMPTABLE + caseIndex * 4);   /* lis -0x7fbc; addi 0x6c44 */
            switch (target) {
            case 0x8009C570u:
                guest_call(ctx, PSO3_Get0_800121c4_Thunk, self, owner, rec);
                guest_call(ctx, PSO3_Object_SetCG, rec, 0);
                guest_call(ctx, PSO3_Object_Set14B, rec, 0x00040800u);
                guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, rec + ATKREC_ORIGIN, owner + PLR_ORIGIN_X);
                break;
            case 0x8009C5ACu: {
                guest_call(ctx, PSO3_Object_Set8, rec, 0x00008000u);
                guest_call(ctx, PSO3_Object_SetCG, rec, 0);
                guest_call(ctx, PSO3_Object_Set10B, rec, 0x60000000u);
                guest_call(ctx, PSO3_Object_Set14B, rec, 0x00040800u);
                guest_call(ctx, PSO3_Nj_Sin_80384780, g_u32(ctx, owner + PLR_ANGLE));
                set_fpr(ctx, 2, g_f32(ctx, ATK_FORWARD_DIST));
                ctx->gpr[3] = G_TEXT_MARKUP_BUFFER_HI;                  /* lis -0x7fb6 */
                set_fpr(ctx, 0, g_f32(ctx, owner + PLR_ORIGIN_X));
                fmadds_to_fpr(ctx, 0, 2, 1, 0);
                const u32 buf = G_COLL_HIT_POINT;                /* lis -0x7fb6; stfsu 0x700 */
                ctx->gpr[3] = buf;
                write_f32(ctx, buf, ctx->fpr[0]);
                set_fpr(ctx, 0, g_f32(ctx, owner + PLR_ORIGIN_Y));
                write_f32(ctx, buf + 4, ctx->fpr[0]);
                guest_call(ctx, PSO3_Nj_Cos_8038479C, g_u32(ctx, owner + PLR_ANGLE));
                set_fpr(ctx, 2, g_f32(ctx, ATK_FORWARD_DIST));
                set_fpr(ctx, 0, g_f32(ctx, owner + PLR_ORIGIN_Z));
                fmadds_to_fpr(ctx, 0, 2, 1, 0);
                write_f32(ctx, buf + 8, ctx->fpr[0]);
                guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, rec + ATKREC_ORIGIN, buf);
                break;
            }
            case 0x8009C634u:
                guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, rec + ATKREC_ORIGIN, owner + PLR_ORIGIN_X);
                guest_call(ctx, PSO3_TObjPlayer_GetStatus828IfChallenge, self, owner, rec);
                break;
            case 0x8009C654u:
                if (guest_call(ctx, PSO3_Get0_800121c4, owner + PLR_WEAPON_SLOT) != 0) {
                    guest_call(ctx, PSO3_Object_Set8, rec, 0x0000A000u);
                    guest_call(ctx, PSO3_Object_Set10B, rec, 0x30000000u);
                } else {
                    guest_call(ctx, PSO3_Object_Set8, rec, 0x00008000u);
                    guest_call(ctx, PSO3_Object_Set10B, rec, 0x20000000u);
                }
                guest_call(ctx, PSO3_Object_SetCG, rec, 0x00030000u);
                guest_call(ctx, PSO3_Object_Set14B, rec, 0xC0040800u);
                guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, rec + ATKREC_ORIGIN, owner + PLR_ORIGIN_X);
                break;
            case 0x8009C6CCu:
                guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, rec + ATKREC_ORIGIN, owner + PLR_ORIGIN_X);
                guest_call(ctx, PSO3_Config_WriteFour, self, owner, rec);
                break;
            default: /* CHECK: unknown jump-table target (table read from guest memory at run time) */
                break;
            }
        }
        /* kinds other than 1..4 fall through here with nothing more to do */
    }
done:
    ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 800A6190 PSO3_TObjNpcBase_ByteSwapTalkPacket (25 instructions). Byte-swaps the fields of a talk packet in place (16-bit at +2,+4..+0xA, 32-bit at +0xC,+0x10,+0x14). */
void port_TObjNpcBase_ByteSwapTalkPacket(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = pkt;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, pkt);
    guest_call(ctx, PSO3_ByteSwap16InPlace, pkt + TALKPKT_H4);
    guest_call(ctx, PSO3_ByteSwap16InPlace, pkt + TALKPKT_H6);
    guest_call(ctx, PSO3_ByteSwap16InPlace, pkt + TALKPKT_H8);
    guest_call(ctx, PSO3_ByteSwap16InPlace, pkt + TALKPKT_HA);
    guest_call(ctx, PSO3_ByteSwap32InPlace, pkt + TALKPKT_W0C);
    guest_call(ctx, PSO3_ByteSwap32InPlace, pkt + TALKPKT_W10);
    guest_call(ctx, PSO3_ByteSwap32InPlace, pkt + TALKPKT_W14);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800A6A3C PSO3_TObjNpcBase_Update (110 instructions). Updates volume flags from the two trigger ids, runs the state handler for the NPC state (idle, turn home, wander, path loop, path wander, talk), advances the motion and hit center, notifies the player slots and clears motion flags. */
void port_TObjNpcBase_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    /* no trigger ids set: the NPC is always visible */
    if ((s32)g_u32(ctx, self + NPCB_TRIGGER_A) <= 0 && (s32)g_u32(ctx, self + NPCB_TRIGGER_B) <= 0) {
        g_w32(ctx, self + NPCB_VISIBLE, 1);
        guest_call(ctx, PSO3_TObjFieldBase_SetVolumeFlags, self, 0, 1);
    } else {
        /* pick the trigger table (first or second set), then show/hide by the state of trigger A and B */
        const u32 table = g_u32(ctx, g_u32(ctx, self + NPCB_TRIGGER_SRC) == 0 ? SD_QUEST_FILE_RUN : SD_QUEST_FILE_LOAD);
        ctx->gpr[31] = table;
        s32 id = (s32)g_u32(ctx, self + NPCB_TRIGGER_A);
        if (id > 0) {
            if (guest_call(ctx, PSO3_PtrArray2C_Get, table, (u32)id) != 0) {
                g_w32(ctx, self + NPCB_VISIBLE, 1);
                guest_call(ctx, PSO3_TObjFieldBase_SetVolumeFlags, self, 0, 1);
            } else {
                g_w32(ctx, self + NPCB_VISIBLE, 0);
                guest_call(ctx, PSO3_TObjFieldBase_ClearVolumeFlags, self, 0, 1);
            }
        }
        id = (s32)g_u32(ctx, self + NPCB_TRIGGER_B);
        if (id > 0) {
            if (guest_call(ctx, PSO3_PtrArray2C_Get, table, (u32)id) != 0) {
                g_w32(ctx, self + NPCB_VISIBLE, 0);
                guest_call(ctx, PSO3_TObjFieldBase_ClearVolumeFlags, self, 0, 1);
            }
        }
    }
    /* run the handler of the current behaviour state */
    switch (g_s16(ctx, self + NPCB_STATE)) {
        case 0: guest_call(ctx, PSO3_TObjNpcBase_StateIdle, self); break;
        case 1: guest_call(ctx, PSO3_TObjNpcBase_StateTurnToHome, self); break;
        case 2: guest_call(ctx, PSO3_TObjNpcBase_StateRandomWander, self); break;
        case 3: guest_call(ctx, PSO3_TObjNpcBase_StatePathLoop, self); break;
        case 4: guest_call(ctx, PSO3_TObjNpcBase_StatePathWander, self); break;
        case 5: guest_call(ctx, PSO3_TObjNpcBase_StateTalk, self); break;
        default: break;
    }
    /* advance the motion and refresh the hit centre */
    guest_call(ctx, PSO3_TObjMotion_AdvanceMotion_800A0BAC, self);
    guest_call(ctx, PSO3_TObjEnemy_UpdateHitCenter, self);
    guest_call(ctx, PSO3_TObjEnemyBase_CopyHitCenterTo74, self);
    /* tell every player slot about this NPC (not in the stubbed mode) */
    if ((s32)g_u32(ctx, self + NPCB_NOTIFY_FLAG) > 0) {
        if (guest_call(ctx, PSO3_Mode_StubbedModeFlag) == 0) guest_call(ctx, PSO3_TObjFieldBase_NotifyAllPlayerSlots, self, 0xFFFFFFFFu);
    }
    guest_call(ctx, PSO3_TObjMotion_ClearFlags30, self, NPCB_CLEAR_FLAGS);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800A6BF4 PSO3_NpcTownMotion_Free (13 instructions). Releases the town motion file-cache entry (if any) and clears the global pointer. */
void port_NpcTownMotion_Free(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 entry = g_u32(ctx, SD_NPC_TOWN_MOTION);
    ctx->gpr[3] = entry;
    if (entry != 0) {
        guest_call(ctx, PSO3_FileCache_ReleaseByOwner, entry);
        g_w32(ctx, SD_NPC_TOWN_MOTION, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 800A6C54 PSO3_TObjNpcBase_Dtor (24 instructions). Sets the NPC base vtable, frees the buffers, runs the enemy destructor and frees the object when the delete flag (signed 16-bit) is positive; returns the object. */
void port_TObjNpcBase_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjNpcBase);
        guest_call(ctx, PSO3_TObj_FreeBuffers9C, self);
        guest_call(ctx, PSO3_TObjEnemy_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800A6E6C PSO3_TNpcGroupA_Dtor (22 instructions). Destructor: when the object is non-null stores the TNpcGroupA vtable at +0x18, runs the TObjNpcBase destructor (flag 0) and frees the object when the delete flag is positive; returns the object. */
void port_TNpcGroupA_Dtor(CPUState* ctx) {
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    const u32 obj = ctx->gpr[3];
    const u32 flag = ctx->gpr[4];
    ctx->gpr[30] = obj;
    ctx->gpr[31] = flag;
    if (obj != 0) {
        g_w32(ctx, obj + OBJ_VTABLE, G_VTABLE_TNPCGROUPA /* lis -0x7fbc; addi 0x7858 */);
        guest_call(ctx, PSO3_TObjNpcBase_Dtor, obj, 0);
        if ((s32)(s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, obj);
    }
    ctx->gpr[3] = obj;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* fctiwz of v as the original does it, with the stfd to 0x100(r1) that follows; returns the low word (lwz 0x104(r1)) */

/** 800A8110 PSO3_TNpcGroupB_Dtor (22 instructions). Sets the vtable, runs the NPC base destructor and frees the object when flag > 0; returns self. */
void port_TNpcGroupB_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self; ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, G_VTABLE_TNPCGROUPB /* lis -0x7fbb; addi -0x77e0 */);
        guest_call(ctx, PSO3_TObjNpcBase_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800A8498 PSO3_TObjNpcMaleChild_Dtor (22 instructions). Destructor: sets the vtable, runs the group-B NPC destructor and frees the object when the delete flag (signed 16 bit) is positive. Returns the object. */
void port_TObjNpcMaleChild_Dtor(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = obj; ctx->gpr[31] = flag;
    if (obj != 0) {
        g_w32(ctx, obj + OBJ_VTABLE, VTABLE_TObjNpcMaleChild);
        guest_call(ctx, PSO3_TNpcGroupB_Dtor, obj, 0);
        if ((s32)(s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, obj);
    }
    ctx->gpr[3] = obj;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800A8674 PSO3_TObjNpcMaleDwarf_Dtor (22 instructions). Sets the dwarf vtable, runs the group B destructor and frees the object when the delete flag (signed 16-bit) is positive; returns the object. */
void port_TObjNpcMaleDwarf_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjNpcMaleDwarf);
        guest_call(ctx, PSO3_TNpcGroupB_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800BE1D0 PSO3_TObjPlayerSet_Create (19 instructions). Allocates 0x90 bytes and constructs a player set with the global parent and the given argument; returns the object or 0. */
void port_TObjPlayerSet_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = arg;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x90);
    if (obj != 0) obj = guest_call(ctx, PSO3_TObjPlayerSet_Ctor, obj, g_u32(ctx, SD_TASK_PARENT_5050), arg);
    ctx->gpr[3] = obj;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800BE21C PSO3_TObjPlayerSet_Dtor (22 instructions). Sets the player set vtable, runs the root base destructor and frees the object when the delete flag (signed 16-bit) is positive; returns the object. */
void port_TObjPlayerSet_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjPlayerSet);
        guest_call(ctx, PSO3_TObjRootBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800BEAA0 PSO3_TQuestColCtrl_Create (21 instructions). Allocates and constructs the quest collision base object (stored at r13-0x5630), then allocates and constructs the controller. */
void port_TQuestColCtrl_Create(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
    if (obj != 0) obj = guest_call(ctx, PSO3_TObject_Ctor_80134A60, obj, 0);
    ctx->gpr[0] = obj;
    g_w32(ctx, SD_QUESTCOL_CTRL, obj);
    const u32 ctrl = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
    if (ctrl != 0) guest_call(ctx, PSO3_TQuestColCtrl_Ctor, ctrl, g_u32(ctx, G_WEIGHT_OWNER_PTR));
    port_frame_leave(ctx, 0x10);
}

/** 800BEB34 PSO3_TQuestColCtrl_Dtor (34 instructions). Sets the vtable, deletes the base object at r13-0x5630 through its vtable, runs the TObject destructor and frees the object when flag > 0; returns self. */
void port_TQuestColCtrl_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self; ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TQuestColCtrl);
        const u32 base = g_u32(ctx, SD_QUESTCOL_CTRL);
        if (base != 0) {
            const u32 method = g_u32(ctx, g_u32(ctx, base + OBJ_VTABLE) + 8);
            ctx->gpr[12] = method; ctx->ctr = method;
            guest_call(ctx, method, base, 1);
            ctx->gpr[0] = 0;
            g_w32(ctx, SD_QUESTCOL_CTRL, 0);
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800BEBBC PSO3_TQuestColCtrl_Ctor (17 instructions). Runs the TObject constructor, then sets the vtable at +0x18 (0x8044F0E0) and the class word at +0 from r13-0x7AF4; returns this. */
void port_TQuestColCtrl_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);
    ctx->gpr[4] = 0x80450000u;                                      /* lis r4,-0x7fbb */
    ctx->gpr[0] = VTABLE_TQuestColCtrl;                                      /* addi r0,r4,-0xf20 */
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TQuestColCtrl);
    ctx->gpr[0] = g_u32(ctx, SD_QUESTCOLCTRL_CLASS);
    g_w32(ctx, self, ctx->gpr[0]);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800D45A0 PSO3_TObjPlayer_MoveWithCollision (373 instructions). Moves the player by its velocity (+0x308) against the collision world: in mode-flag-1 it only runs the single-vector test; otherwise it probes forward and then a ring of 8 vectors, slides along the hit wall (updating +0x3F4/+0x3FC/+0x38/+0x40) and returns the hit record (or 0). */
void port_TObjPlayer_MoveWithCollision(CPUState* ctx) {
    const u32 old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    double sv_f[4], sv_p[4];
    for (unsigned i = 0; i < 4; i++) { sv_f[i] = ctx->fpr[28 + i]; sv_p[i] = ctx->ps1[28 + i]; }
    const u32 sp = port_frame_enter(ctx, 0x160);
    const u32 obj = ctx->gpr[3];
    u32 r26 = 0, r27 = 0, r28 = 0, r29 = 0, r31 = 0;
    double f31 = 0;
    ctx->gpr[30] = obj;
#define G1(n, v) (r##n = (u32)(v), ctx->gpr[n] = r##n)
    /* mode flag 1: only test the straight move vector against the collision world */
    if (guest_call(ctx, PSO3_TObjPlayer_IsModeFlag1, obj) != 0) {
        set_fpr(ctx, 1, g_f32(ctx, obj + PLR_VEL_X));
        set_fpr(ctx, 2, g_f32(ctx, obj + PLR_VEL_Z));
        guest_call(ctx, PSO3_atan2f_8001594C);
        G1(27, g1_fctiwz56(ctx, sp, read_f64(ctx, PLR_ANGLE_PER_RAD /* lis -0x7fc1; lfd -0x2b40 */) * ctx->fpr[1]));
        guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, obj + PLR_VEL_X);
        float f28 = (float)ctx->fpr[1];
        guest_call(ctx, PSO3_Object_GetRecord2cFloat, obj, 0);
        float f29 = (float)(f28 + (float)ctx->fpr[1]);
        guest_call(ctx, PSO3_Nj_Sin_80384780, r27);
        f28 = (float)(f29 * (float)ctx->fpr[1]);
        guest_call(ctx, PSO3_Nj_Cos_8038479C, r27);
        float f0 = g_f32(ctx, obj + PLR_POS_X);
        float f4 = (float)(f29 * (float)ctx->fpr[1]);
        float f2 = g_f32(ctx, MV_F32_PAD_HEIGHT);
        write_f32(ctx, sp + MV_SEG_START, f0);
        float f1 = (float)(f0 + f28);
        f0 = g_f32(ctx, obj + PLR_POS_Y);
        float f3 = (float)(f2 + f0);
        write_f32(ctx, sp + MV_SEG_START_Y, f3);
        f2 = g_f32(ctx, obj + PLR_POS_Z);
        f0 = (float)(f2 + f4);
        write_f32(ctx, sp + MV_SEG_START_Z, f2);
        write_f32(ctx, sp + MV_SEG_END, f1);
        write_f32(ctx, sp + MV_SEG_END_Y, f3);
        write_f32(ctx, sp + MV_SEG_END_Z, f0);
        set_fpr(ctx, 0, f0); set_fpr(ctx, 1, f1); set_fpr(ctx, 2, f2); set_fpr(ctx, 3, f3); set_fpr(ctx, 4, f4);
        guest_call(ctx, PSO3_csnVector, sp + MV_SEG_START, sp + MV_SEG_END, MV_COLL_FLAGS);
        goto done;                                           /* r3 = the callee's result */
    }
    /* normal mode: probe along the move vector first (a query of 1 vector with the player radius) */
    guest_call(ctx, PSO3_Object_GetRecord2cFloat, obj, 0);
    f31 = ctx->fpr[1]; ctx->fpr[31] = f31;
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + MV_MOVE_X, obj + PLR_VEL_X);
    write_f32(ctx, sp + MV_MOVE_Y, g_f32(ctx, PLR_F32_ZERO));
    G1(31, sp + MV_QUERY_START_X);
    guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, sp + MV_MOVE_X);
    g_w32(ctx, sp + MV_QUERY, 1);
    float f28 = (float)((float)f31 + (float)ctx->fpr[1]);
    g_w32(ctx, sp + MV_QUERY_FLAGS, MV_COLL_FLAGS);
    write_f32(ctx, sp + MV_QUERY_START_X, g_f32(ctx, obj + PLR_POS_X));
    write_f32(ctx, sp + MV_QUERY_START_Y, (float)(g_f32(ctx, MV_F32_PAD_HEIGHT) + g_f32(ctx, obj + PLR_POS_Y)));
    write_f32(ctx, sp + MV_QUERY_START_Z, g_f32(ctx, obj + PLR_POS_Z));
    g_w32(ctx, sp + MV_QUERY_RING_PTR, sp + MV_RING);
    set_fpr(ctx, 1, g_f32(ctx, sp + MV_MOVE_X));
    set_fpr(ctx, 2, g_f32(ctx, sp + MV_MOVE_Z));
    guest_call(ctx, PSO3_atan2f_8001594C);
    G1(28, g1_fctiwz56(ctx, sp, read_f64(ctx, PLR_ANGLE_PER_RAD /* lis -0x7fc1; lfd -0x2b40 */) * ctx->fpr[1]));
    guest_call(ctx, PSO3_Nj_Sin_80384780, r28);
    {
        float f1 = (float)(f28 * (float)ctx->fpr[1]);
        write_f32(ctx, sp + MV_RING_Y, g_f32(ctx, PLR_F32_ZERO));
        write_f32(ctx, sp + MV_RING, f1);
    }
    guest_call(ctx, PSO3_Nj_Cos_8038479C, r28);
    {
        float f1 = (float)(f28 * (float)ctx->fpr[1]);
        float f0 = (float)(g_f32(ctx, MV_F32_RADIUS_PAD) + f28);
        write_f32(ctx, sp + MV_RING_Z, f1);
        write_f32(ctx, sp + MV_QUERY_RADIUS, f0);
        set_fpr(ctx, 1, f1);
    }
    G1(26, guest_call(ctx, PSO3_csnCheckPluralVector, sp + MV_QUERY));
    if (r26 != 0) {
        G1(27, g_u32(ctx, r26 + COLLRES_INDEX));
        const u32 r0 = g_u32(ctx, r26 + COLLRES_HITS);
        G1(29, r0 + (u32)((s32)r27 * COLLHIT_SIZE + COLLHIT_NORMAL));
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + MV_DIR, sp + MV_MOVE_X);
        guest_call(ctx, PSO3_Vec3_NormalizeOrZero, sp + MV_DIR);
        guest_call(ctx, PSO3_Nj_Vec3_Dot_80387044, sp + MV_DIR, r29);
        if (ctx->fpr[1] > (double)g_f32(ctx, MV_F32_WALL_DOT_MAX)) {
            const u32 p = g_u32(ctx, sp + MV_QUERY_RING_PTR) + (u32)((s32)r27 * MV_VEC_SIZE);
            const float x3 = g_f32(ctx, sp + MV_QUERY_START_X), x2 = g_f32(ctx, sp + MV_QUERY_START_Y), x1 = g_f32(ctx, sp + MV_QUERY_START_Z);
            write_f32(ctx, sp + MV_HIT_POINT, (float)(x3 + g_f32(ctx, p)));
            write_f32(ctx, sp + MV_HIT_POINT_Y, (float)(x2 + g_f32(ctx, p + 4)));
            write_f32(ctx, sp + MV_HIT_POINT_Z, (float)(x1 + g_f32(ctx, p + 8)));
            guest_call(ctx, PSO3_Vec3_Sub_8009FA50, g_u32(ctx, r26 + COLLRES_HITS), sp + MV_HIT_POINT, sp + MV_DIR);
            guest_call(ctx, PSO3_Nj_Vec3_Dot_Thunk, sp + MV_DIR, r29, sp + MV_DOT_VEC);
            guest_call(ctx, PSO3_Vec3_Sub_8009FA50, r31, obj + PLR_WALL_X, sp + MV_DIR);
            write_f32(ctx, sp + MV_DIR_Y, g_f32(ctx, PLR_F32_ZERO));
            guest_call(ctx, PSO3_Nj_Vec3_Length_Thunk, sp + MV_DIR, sp + MV_DOT_VEC, sp + MV_SLIDE_OUT);
            write_f32(ctx, obj + PLR_WALL_X, (float)(g_f32(ctx, obj + PLR_POS_X) + g_f32(ctx, sp + MV_SLIDE_OUT)));
            write_f32(ctx, obj + PLR_WALL_Z, (float)(g_f32(ctx, obj + PLR_POS_Z) + g_f32(ctx, sp + MV_SLIDE_OUT_Z)));
            guest_call(ctx, PSO3_Nj_Vec3_Length_Thunk, obj + PLR_VEL_X, sp + MV_DOT_VEC, sp + MV_SLIDE_OUT);
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, obj + PLR_VEL_X, sp + MV_SLIDE_OUT);
            G1(26, 0);
        }
    }
    /* second probe: a ring of 8 vectors around the player to find a wall to slide along */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + MV_MOVE_X, obj + PLR_VEL_X);
    write_f32(ctx, sp + MV_QUERY_RADIUS, f31);
    g_w32(ctx, sp + MV_QUERY, MV_RING_COUNT);
    G1(27, sp + MV_RING);
    G1(29, 0);
    {
        float f1 = g_f32(ctx, sp + MV_MOVE_X);
        float f0 = g_f32(ctx, sp + MV_MOVE_Z);
        float f2 = g_f32(ctx, obj + PLR_POS_X);
        f28 = g_f32(ctx, PLR_F32_ZERO);
        write_f32(ctx, sp + MV_QUERY_START_X, (float)(f2 + f1));
        f1 = g_f32(ctx, obj + PLR_POS_Z);
        write_f32(ctx, sp + MV_QUERY_START_Z, (float)(f1 + f0));
    }
    do {
        guest_call(ctx, PSO3_Nj_Sin_80384780, r28);
        write_f32(ctx, r27, (float)((float)f31 * (float)ctx->fpr[1]));
        write_f32(ctx, r27 + 4, f28);
        guest_call(ctx, PSO3_Nj_Cos_8038479C, r28);
        G1(29, r29 + 1);
        G1(28, r28 + MV_RING_STEP);
        write_f32(ctx, r27 + 8, (float)((float)f31 * (float)ctx->fpr[1]));
        G1(27, r27 + MV_VEC_SIZE);
    } while ((s32)r29 < MV_RING_COUNT);
    G1(31, guest_call(ctx, PSO3_csnCheckPluralVectorPolyBuff, sp + MV_QUERY));
    if (r31 == 0) goto ret26;
    G1(28, g_u32(ctx, r31 + COLLRES_INDEX));
    {
        const u32 r0 = g_u32(ctx, r31 + COLLRES_HITS);
        G1(29, (u32)((s32)r28 * COLLHIT_SIZE));
        G1(27, r0 + (r29 + COLLHIT_NORMAL));
    }
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + MV_DIR, sp + MV_MOVE_X);
    guest_call(ctx, PSO3_Vec3_NormalizeOrZero, sp + MV_DIR);
    guest_call(ctx, PSO3_Nj_Vec3_Dot_80387044, sp + MV_DIR, r27);
    {
        const double dot = ctx->fpr[1];
        if (dot <= (double)g_f32(ctx, MV_F32_WALL_DOT_MAX)) { G1(26, r31); goto ret26; }
        if (dot > (double)g_f32(ctx, PLR_F32_ZERO)) { G1(26, 0); goto ret26; }
    }
    {
        const float f4 = (float)(g_f32(ctx, MV_F32_EPSILON) + g_f32(ctx, r31 + COLLRES_PUSH));
        const u32 p = g_u32(ctx, r31 + COLLRES_HITS) + (r29 + COLLHIT_NORMAL);
        const float f2 = g_f32(ctx, sp + MV_QUERY_START_X), f0a = g_f32(ctx, sp + MV_QUERY_START_Z);
        const float f30 = (float)(g_f32(ctx, p) * f4);
        const float f29 = (float)(g_f32(ctx, p + 8) * f4);
        ctx->fpr[30] = ctx->ps1[30] = f30;
        ctx->fpr[29] = ctx->ps1[29] = f29;
        write_f32(ctx, sp + MV_TARGET_Y, g_f32(ctx, sp + MV_QUERY_START_Y));
        write_f32(ctx, sp + MV_TARGET, (float)(f2 + f30));
        write_f32(ctx, sp + MV_TARGET_Z, (float)(f0a + f29));
        const u32 ang = guest_call(ctx, PSO3_TObjPlayer_AngleToPoint, sp + MV_TARGET, obj + PLR_WALL_X);
        G1(26, ang);
        G1(29, guest_call(ctx, PSO3_Angle_Interpolate, g_u32(ctx, obj + PLR_ANGLE), r26));
        G1(29, guest_call(ctx, PSO3_TObjPlayer_AngleHalfway, r29, r26));
        guest_call(ctx, PSO3_Nj_Sin_80384780, r29);
        float s = (float)ctx->fpr[1];
        ctx->fpr[28] = ctx->ps1[28] = s;
        guest_call(ctx, PSO3_Object_GetFloat0, obj + PLR_CAMERA_ANCHOR);
        write_f32(ctx, sp + MV_MOVE_Y, g_f32(ctx, PLR_F32_ZERO));
        write_f32(ctx, sp + MV_MOVE_X, (float)((float)ctx->fpr[1] * s));
        guest_call(ctx, PSO3_Nj_Cos_8038479C, r29);
        float c = (float)ctx->fpr[1];
        ctx->fpr[28] = ctx->ps1[28] = c;
        guest_call(ctx, PSO3_Object_GetFloat0, obj + PLR_CAMERA_ANCHOR);
        const float f3 = (float)((float)ctx->fpr[1] * c);
        const float g0 = g_f32(ctx, sp + MV_TARGET_Z), g2 = g_f32(ctx, sp + MV_TARGET);
        const float g1v = g_f32(ctx, sp + MV_MOVE_X);
        write_f32(ctx, sp + MV_MOVE_Z, f3);
        write_f32(ctx, sp + MV_QUERY_START_X, (float)(g2 + g1v));
        write_f32(ctx, sp + MV_QUERY_START_Z, (float)(g0 + f3));
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + MV_WALL_NORMAL, g_u32(ctx, sp + MV_QUERY_RING_PTR) + (u32)((s32)r28 * MV_VEC_SIZE));
        set_fpr(ctx, 1, g_f32(ctx, sp + MV_MOVE_X));
        set_fpr(ctx, 2, g_f32(ctx, sp + MV_MOVE_Z));
        guest_call(ctx, PSO3_atan2f_8001594C);
        G1(29, g1_fctiwz56(ctx, sp, read_f64(ctx, PLR_ANGLE_PER_RAD /* lis -0x7fc1; lfd -0x2b40 */) * ctx->fpr[1]));
        const float z = g_f32(ctx, PLR_F32_ZERO);
        ctx->fpr[28] = ctx->ps1[28] = z;
        G1(27, sp + MV_RING);
        G1(28, 0);
        do {
            guest_call(ctx, PSO3_Nj_Sin_80384780, r29);
            write_f32(ctx, r27, (float)((float)f31 * (float)ctx->fpr[1]));
            write_f32(ctx, r27 + 4, z);
            guest_call(ctx, PSO3_Nj_Cos_8038479C, r29);
            G1(28, r28 + 1);
            G1(29, r29 + MV_RING_STEP);
            write_f32(ctx, r27 + 8, (float)((float)f31 * (float)ctx->fpr[1]));
            G1(27, r27 + MV_VEC_SIZE);
        } while ((s32)r28 < MV_RING_COUNT);
        const u32 hit = guest_call(ctx, PSO3_csnCheckPluralVectorPolyBuff, sp + MV_QUERY);
        if (hit == 0) {
            write_f32(ctx, obj + PLR_POS_X, (float)(g_f32(ctx, obj + PLR_POS_X) + f30));
            G1(26, 0);
            write_f32(ctx, obj + PLR_POS_Z, (float)(g_f32(ctx, obj + PLR_POS_Z) + f29));
            goto ret26;
        }
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + MV_HIT_NORMAL, g_u32(ctx, sp + MV_QUERY_RING_PTR) + g_u32(ctx, hit + COLLRES_INDEX) * MV_VEC_SIZE);
        write_f32(ctx, sp + MV_MOVE_X, -g_f32(ctx, obj + PLR_VEL_Z));
        write_f32(ctx, sp + MV_MOVE_Z, g_f32(ctx, obj + PLR_VEL_X));
        guest_call(ctx, PSO3_Nj_Vec3_Dot_80387044, sp + MV_MOVE_X, sp + MV_WALL_NORMAL);
        f31 = ctx->fpr[1]; ctx->fpr[31] = f31;
        guest_call(ctx, PSO3_Nj_Vec3_Dot_80387044, sp + MV_MOVE_X, sp + MV_HIT_NORMAL);
        const float prod = (float)((float)f31 * (float)ctx->fpr[1]);
        set_fpr(ctx, 1, prod);
        if (prod >= g_f32(ctx, PLR_F32_ZERO)) {
            write_f32(ctx, obj + PLR_POS_X, (float)(g_f32(ctx, obj + PLR_POS_X) + f30));
            G1(26, 0);
            write_f32(ctx, obj + PLR_POS_Z, (float)(g_f32(ctx, obj + PLR_POS_Z) + f29));
        } else {
            G1(26, r31);
        }
    }
ret26:
    ctx->gpr[3] = r26;
done:
    ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    for (unsigned i = 0; i < 4; i++) { ctx->fpr[28 + i] = sv_f[i]; ctx->ps1[28 + i] = sv_p[i]; }
    port_frame_leave(ctx, 0x160);
#undef G1
}

/** 800D988C PSO3_TObjPlayer_PlaceOnMapEnter (173 instructions). Puts a player object at its spawn position when a map is entered (area entry spawn, scene spawn record or default 0,0,0), then syncs previous position, hit centre and position history and attaches the camera targets. */
void port_TObjPlayer_PlaceOnMapEnter(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = obj;
    int skip_to_end = 0;
    int to_sync = 0;
    if ((s32)guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8) == 0xE
        && guest_call(ctx, PSO3_TObjPlayer_IsModeFlag1) == 0
        && guest_call(ctx, PSO3_TObjPlayer_IsState324Eq1, obj) != 0
        && guest_call(ctx, PSO3_TObjPlayer_ReturnOne, obj) == 0
        && guest_call(ctx, PSO3_TObj_TestFlags334, obj, 0x100000) == 0
        && guest_call(ctx, PSO3_TObjPlayer_IsSubScene0Or12) != 0) {
        guest_call(ctx, PSO3_TObjPlayer_OrFlags334, obj, 0x100000);
        u32 t = guest_call(ctx, PSO3_Area_GetCurrent_Thunk3, obj);
        guest_call(ctx, PSO3_TObjFieldBase_CopyPosTo, obj, t);
        g_w32(ctx, obj + PLR_ANGLE, guest_call(ctx, PSO3_Area_GetCurrent_Thunk4, obj));
        guest_call(ctx, PSO3_TObjPlayer_GetPosAndU16, obj, 0x1E);
        guest_call(ctx, PSO3_LobbyBgm_PlayIndex, 3);
        u32 p = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x24);
        ctx->gpr[31] = p;
        if (p != 0) {
            const u32 u = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, obj);
            guest_call(ctx, PSO3_TForceOperate_Ctor, p, g_u32(ctx, SD_TASK_PARENT_5068), u);
        }
        to_sync = 1;
    } else if (guest_call(ctx, PSO3_Battle_IsFlag4404Set) != 0 && guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0) {
        const u32 u = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, obj);
        guest_call(ctx, PSO3_TObjPlayer_CopyPosIfFlag, u & 0xFFFFu);
        guest_call(ctx, PSO3_TObjPlayer_SetU32At4, obj + PLR_SPAWN_ANGLE_DST, g_u32(ctx, obj + PLR_ANGLE));
        guest_call(ctx, PSO3_TObjPlayer_AttachCameraTargets, obj, 0);
        skip_to_end = 1;
    }
    /* normal spawn: scene spawn record, else the area entry spawn, else the origin */
    if (!skip_to_end && !to_sync) {
        if (guest_call(ctx, PSO3_TObjPlayer_IsState324Eq2, obj) == 0) {
            const u32 u = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, obj);
            const u32 rec = guest_call(ctx, PSO3_TObjPlayer_GetForSceneSub, u, obj + PLR_ANGLE);
            if (rec != 0) {
                guest_call(ctx, PSO3_TObjFieldBase_CopyPosTo, obj, rec);
            } else {
                const u32 idx = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, obj) & 0xFFFFu;
                const u32 spawn = 0x804A2C88u /* lis -0x7fb6; addi 0x2c88 */ + idx * SPAWNREC_SIZE;
                ctx->gpr[31] = spawn;
                if (guest_call(ctx, PSO3_TObjPlayer_IsState324Eq2, obj) == 0 && guest_call(ctx, PSO3_TObjPlayer_SpawnRec_GetFlag, spawn) == 1) {
                    guest_call(ctx, PSO3_TObjPlayer_SpawnRec_SetFlag, spawn, 0);
                    g_w32(ctx, obj + PLR_ANGLE, guest_call(ctx, PSO3_TObjPlayer_SpawnRec_GetAngle, spawn));
                    const u32 pos = guest_call(ctx, PSO3_TObjPlayer_SpawnRec_GetPos, spawn);
                    guest_call(ctx, PSO3_TObjFieldBase_CopyPosTo, obj, pos);
                } else {
                    const u32 e = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, obj) & 0xFFFFu;
                    const u32 entry = guest_call(ctx, PSO3_TObjPlayer_FindAreaEntrySpawn, obj, e);
                    ctx->gpr[31] = entry;
                    if (entry != 0) {
                        guest_call(ctx, PSO3_TObjFieldBase_CopyPosTo, obj, entry + PLR_POS_X);
                        g_w32(ctx, obj + PLR_ANGLE, g_u32(ctx, entry + PLR_ANGLE));
                    } else {
                        set_fpr(ctx, 1, g_f32(ctx, PLR_F32_ZERO));
                        ctx->fpr[2] = ctx->fpr[1];
                        ctx->fpr[3] = ctx->fpr[1];
                        guest_call(ctx, PSO3_TObjPlayer_SetPos, obj);
                    }
                }
            }
        }
        to_sync = 1;
    }
    /* sync previous position, hit centre, equipment and position history, then attach the camera */
    if (to_sync) {
        guest_call(ctx, PSO3_TObjPlayer_SyncPrevPos, obj);
        guest_call(ctx, PSO3_TObjEnemyBase_UpdateHitCenter, obj);
        guest_call(ctx, PSO3_ItemEquip_Get2B0_Thunk, obj + PLR_EQUIP, obj);
        set_fpr(ctx, 1, g_f32(ctx, obj + PLR_POS_X));
        set_fpr(ctx, 2, g_f32(ctx, obj + PLR_POS_Z));
        guest_call(ctx, PSO3_TObjPlayer_SetPositionHistoryEntry, obj, 0);
        guest_call(ctx, PSO3_Array16_InitFloatPairs, obj + PLR_POS_HISTORY);
        if (guest_call(ctx, PSO3_TObjPlayer_IsModeFlag1) != 0) {
            guest_call(ctx, PSO3_TObjPlayer_AttachCameraTargets, obj, 0);
        } else if (guest_call(ctx, PSO3_TObjFieldBase_IsLocalPlayerObject, obj) != 0) {
            u32 target = obj;
            int other = 0;
            if (guest_call(ctx, PSO3_TObjPlayer_IsState324Eq1, obj) == 0) {
                const u32 pl = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, G_GAME_HUD_SEAT));
                if (pl != 0) { target = pl; other = 1; }
            }
            (void)other;
            guest_call(ctx, PSO3_TObjPlayer_AttachCameraTargets, target, 0);
        }
    }
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800EFAE0 PSO3_TNpcPlayer_Pair_SetBothU16 (18 instructions). Fetches the pair at object+0x20 and sets its two u16 halves from r5 and r6; returns the second setter's result. */
void port_TNpcPlayer_Pair_SetBothU16(CPUState* ctx) {
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    const u32 obj = ctx->gpr[3];
    const u32 a = ctx->gpr[5], b = ctx->gpr[6];
    ctx->gpr[31] = a;
    ctx->gpr[30] = b;
    const u32 pair = guest_call(ctx, PSO3_Object_GetAt20, obj);
    ctx->gpr[31] = pair;
    guest_call(ctx, PSO3_TNpcPlayer_Pair_SetU16At0, pair, a);
    guest_call(ctx, PSO3_TNpcPlayer_Pair_SetU16At2, pair, b);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800FD0F4 PSO3_TNpcPlayer_SendOrLoopbackSub (32 instructions). Sends a packet through the network dispatcher when online; offline it appends it to every receive buffer of the player list and dispatches it locally with the loopback flag set. */
void port_TNpcPlayer_SendOrLoopbackSub(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = pkt;
    if (g_s32(ctx, SD_NET_SEND_MODE) == 1) {
        guest_call(ctx, PSO3_Net_SendViaDispatch, pkt);
    } else {
        const u32 list = g_u32(ctx, SD_UDP_LIST);
        if (list != 0) {
            u32 node = g_u32(ctx, list + UDPLIST_FIRST_PEER);
            ctx->gpr[31] = node;
            while (node != 0) {
                guest_call(ctx, PSO3_Net_AppendToRecvBuf, node, pkt);
                node = g_u32(ctx, node + UDPPEER_NEXT);
                ctx->gpr[31] = node;
            }
        }
        g_w32(ctx, SD_LOOPBACK_DISPATCH, 1);
        guest_call(ctx, PSO3_Net_DispatchPacket, pkt);
        g_w32(ctx, SD_LOOPBACK_DISPATCH, 0);
    }
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800FEEF4 PSO3_TQuestBgmCtrl_Update (24 instructions). Once (flag at r13-0x5520), when a battle object exists or the flag at r13-0x551C is set, picks the stage BGM for the deck and starts playing it. */
void port_TQuestBgmCtrl_Update(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (g_u32(ctx, SD_BGM_STARTED) == 0) {
        const u32 obj = guest_call(ctx, PSO3_PtrArray2C_Get, g_u32(ctx, SD_QUEST_FILE_LOAD), 0xFF);
        if (obj != 0 || g_u32(ctx, SD_BGM_FORCE) != 0) {
            guest_call(ctx, PSO3_DeckID_SetIfBattleMode2, g_u32(ctx, SD_BGM_DECK));
            guest_call(ctx, PSO3_Battle_GetStageBgmFile, ctx->gpr[3]);
            guest_call(ctx, PSO3_BGM_PlayFile_8013125C, ctx->gpr[3]);
            ctx->gpr[0] = 1;
            g_w32(ctx, SD_BGM_STARTED, 1);
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 800FEF54 PSO3_TQuestBgmCtrl_Dtor (27 instructions). Destructor: sets the vtable, clears the four quest BGM globals, runs the base destructor and frees the object when the delete flag is positive. Returns the object. */
void port_TQuestBgmCtrl_Dtor(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = obj; ctx->gpr[31] = flag;
    if (obj != 0) {
        g_w32(ctx, obj + OBJ_VTABLE, VTABLE_TQuestBgmCtrl);
        g_w32(ctx, SD_BGM_STARTED, 0);
        g_w32(ctx, SD_BGM_FORCE, 0);
        g_w32(ctx, SD_BGM_DECK, 0);
        g_w32(ctx, SD_BGM_CTRL_INSTANCE, 0);
        guest_call(ctx, PSO3_TObject_Dtor, obj, 0);
        if ((s32)(s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, obj);
    }
    ctx->gpr[3] = obj;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801106E4 PSO3_SysInit_QuestDownload_Term (50 instructions). Closes the download window held in the small-data slot and frees the four buffers (+0x38 of each 0x3C entry at 0x804A6F40), then clears three flags and runs the progress thunk. */
void port_SysInit_QuestDownload_Term(CPUState* ctx) {
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    const u32 base = DLQ_RECORDS; /* lis -0x7fb6; addi 0x6f40 */
    ctx->gpr[31] = base;
    u32 win = g_u32(ctx, SD_DL_WINDOW);
    ctx->gpr[3] = win;
    if (win != 0) {
        guest_call(ctx, PSO3_Window_Close, win);
        g_w32(ctx, SD_DL_WINDOW, 0);
    }
    static const u32 offs[4] = { 0, DLQ_RECORD_SIZE, 2 * DLQ_RECORD_SIZE, 3 * DLQ_RECORD_SIZE };
    for (unsigned i = 0; i < 4; i++) {
        const u32 e = base + offs[i];
        ctx->gpr[30] = e;
        const u32 p = g_u32(ctx, e + DLQ_BUFFER);
        ctx->gpr[3] = p;
        if (p != 0) {
            guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, p);
            g_w32(ctx, e + DLQ_BUFFER, 0);
        }
    }
    g_w32(ctx, QVM_G_RETRY_PENDING, 0);
    g_w32(ctx, SD_DL_FLAG_545C, 0);
    g_w32(ctx, SD_DL_FLAG_5458, 0);
    guest_call(ctx, PSO3_TDLGraph_ReportProgress_Thunk4);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801107AC PSO3_SysInit_QuestDownload_Init (36 instructions). Clears the four quest-download counters and the three flags in small data and memsets the four 0x3C-byte records at 0x804A6F40. */
void port_SysInit_QuestDownload_Init(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 base = DLQ_RECORDS;                                   /* lis -0x7fb6; addi 0x6f40 */
    ctx->gpr[31] = base;
    g_w32(ctx, SD_DL_COUNTER_5478, 0);
    g_w32(ctx, SD_DL_COUNTER_5474, 0);
    g_w32(ctx, SD_DL_COUNTER_5470, 0);
    g_w32(ctx, SD_DL_COUNTER_546C, 0);
    guest_call(ctx, SDK_memset, base, 0, DLQ_RECORD_SIZE);
    guest_call(ctx, SDK_memset, base + DLQ_RECORD_SIZE, 0, DLQ_RECORD_SIZE);
    guest_call(ctx, SDK_memset, base + 2 * DLQ_RECORD_SIZE, 0, DLQ_RECORD_SIZE);
    guest_call(ctx, SDK_memset, base + 3 * DLQ_RECORD_SIZE, 0, DLQ_RECORD_SIZE);
    ctx->gpr[0] = 0;
    g_w32(ctx, QVM_G_RETRY_PENDING, 0);
    g_w32(ctx, SD_DL_FLAG_545C, 0);
    g_w32(ctx, SD_DL_FLAG_5458, 0);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80122D48 PSO3_Set_LoadEnemyDat (51 instructions). Builds the enemy data file name, reads it, byte-swaps each 0x48-byte record and clears its +2 halfword, assigns ids and loads the enemy sets. Returns 1 on success, 0 when the read fails or the file is larger than the buffer. */
void port_Set_LoadEnemyDat(CPUState* ctx) {
    const u32 area = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[26] = area;
    guest_call(ctx, PSO3_BuildAssetFileName, sp + 8, arg4, G_STR_E_DAT /* lis -0x7fc1; addi 0xb50 */);
    const s32 size = (s32)guest_call(ctx, PSO3_File_Read_8004D528, sp + 8, g_u32(ctx, SETDAT_FILE_BUF));
    ctx->gpr[30] = (u32)size;
    if (size < 0) {
        ctx->gpr[3] = 0;
    } else if (size > g_s32(ctx, SETDAT_FILE_BUF_CAP)) {
        ctx->gpr[3] = 0;
    } else {
        u32 rec = g_u32(ctx, SETDAT_FILE_BUF);
        const u32 count = (u32)size / 0x48u;
        ctx->gpr[29] = rec; ctx->gpr[28] = count; ctx->gpr[31] = 0;
        for (s32 i = 0; i < (s32)count; i++) {
            ctx->gpr[27] = (u32)i;
            guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk8, rec);
            g_w16(ctx, rec + SETDAT_REC_STATE, 0);
            rec += SETDAT_ENEMY_RECORD;
            ctx->gpr[29] = rec;
        }
        const u32 lookup = guest_call(ctx, PSO3_Area_Lookup, area);
        guest_call(ctx, PSO3_EnemySet_AssignIds, g_u32(ctx, SETDAT_FILE_BUF), count, lookup);
        guest_call(ctx, PSO3_SetData_LoadEnemySetsChunk, area, g_u32(ctx, SETDAT_FILE_BUF), (u32)size);
        ctx->gpr[3] = 1;
    }
    ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x40);
}

/** 80122E14 PSO3_Set_LoadObjectDat (51 instructions). Builds the object-dat file name, reads the file into the buffer at r13-0x5270 (fails when unreadable or larger than r13-0x526C), byte-swaps each 0x44-byte object record and clears its +2 half-word, assigns ids and loads the object sets for the area. Returns 1 on success, else 0. */
void port_Set_LoadObjectDat(CPUState* ctx) {
    const u32 area = ctx->gpr[3], arg4 = ctx->gpr[4];
    u32 saved[6];
    for (u32 i = 0; i < 6; i++) saved[i] = ctx->gpr[26 + i];
    const u32 sp = port_frame_enter(ctx, 0x40);
    for (u32 i = 0; i < 6; i++) g_w32(ctx, sp + 0x28 + 4 * i, saved[i]);   /* stmw r26 */
    ctx->gpr[26] = area;
    guest_call(ctx, PSO3_BuildAssetFileName, sp + 8, arg4, G_STR_O_DAT /* lis -0x7fc1; addi 0xb58 */);
    const s32 size = (s32)guest_call(ctx, PSO3_File_Read_8004D528, sp + 8, g_u32(ctx, SETDAT_FILE_BUF));
    ctx->gpr[30] = (u32)size;
    u32 result;
    if (size < 0 || size > g_s32(ctx, SETDAT_FILE_BUF_CAP)) {
        result = 0;
    } else {
        u32 rec = g_u32(ctx, SETDAT_FILE_BUF);
        const u32 count = (u32)size / SETDAT_OBJ_RECORD;
        ctx->gpr[29] = rec; ctx->gpr[28] = count; ctx->gpr[27] = 0; ctx->gpr[31] = 0;
        for (u32 i = 0; (s32)i < (s32)count; i++) {
            guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk7, rec);
            g_w16(ctx, rec + SETDAT_REC_STATE, 0);
            rec += SETDAT_OBJ_RECORD;
            ctx->gpr[27] = i + 1; ctx->gpr[29] = rec;
        }
        const u32 areaInfo = guest_call(ctx, PSO3_Area_Lookup, area);
        guest_call(ctx, PSO3_ObjectSet_AssignIds, g_u32(ctx, SETDAT_FILE_BUF), count, areaInfo);
        guest_call(ctx, PSO3_SetData_LoadObjectSetsChunk, area, g_u32(ctx, SETDAT_FILE_BUF), (u32)size);
        result = 1;
    }
    ctx->gpr[3] = result;
    for (u32 i = 0; i < 6; i++) ctx->gpr[26 + i] = saved[i];
    port_frame_leave(ctx, 0x40);
}

/** 80122EE0 PSO3_SetData_LoadObjectAndEnemyDat (49 instructions). Clears the set-data globals, switches directory, allocates the 0x8000-byte buffer and loads the object and enemy dat files, then publishes the results and restores the directory. */
void port_SetData_LoadObjectAndEnemyDat(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    g_w32(ctx, SD_SETDAT_CLEARED_A, 0);
    g_w32(ctx, SD_SETDAT_CLEARED_B, 0);
    g_w32(ctx, SETDAT_SET_COUNTER, 0);
    g_w32(ctx, SD_SET_SLOT_COUNTER, 0);
    g_w32(ctx, SETDAT_OBJ_COUNTER, 0);
    g_w32(ctx, SD_SET_ID_COUNTER, 0);
    /* switch to the set-data directory (string "SET") */
    guest_call(ctx, PSO3_File_SetCurrentDir, GUEST_R2 - 0x65F8);
    g_w16(ctx, SETDAT_FLAGS, 0);
    if (guest_call(ctx, PSO3_GlobalBuf5270_Alloc, 0x8000 /* lis 1; addi -0x8000 */) != 0) {
        guest_call(ctx, PSO3_Set_LoadObjectDat, arg3, arg4);
        guest_call(ctx, PSO3_Set_LoadEnemyDat, arg3, arg4);
        guest_call(ctx, PSO3_Global_OffsetViewportB, g_u32(ctx, SETDAT_OBJ_COUNTER) & 0xFFFF);
        const u32 a = g_u32(ctx, SETDAT_SET_COUNTER);
        const u32 b = g_u32(ctx, SD_SET_ID_COUNTER);
        g_w32(ctx, G_BATTLE_DEBUG_NAME_INDEX_B, a);
        guest_call(ctx, PSO3_Global_OffsetViewportA, b & 0xFFFF);
        g_w32(ctx, G_BATTLE_DEBUG_NAME_INDEX_A, g_u32(ctx, SD_SET_SLOT_COUNTER));
        guest_call(ctx, PSO3_SysFreeIfNotNull_Thunk3);
        g_w16(ctx, SETDAT_FLAGS, (u32)g_s16(ctx, SETDAT_FLAGS) | 1);
    }
    /* back to the parent directory ("..") */
    guest_call(ctx, PSO3_File_SetCurrentDir, GUEST_R2 - 0x65F4);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80123074 PSO3_ObjectSet_AssignIds (39 instructions). For each 0x44-byte object record writes the running ids (+8 = object counter + 0x4000, +4 = set counter), then advances both counters by the sub-entry count the table lookup returns when it is not negative. */
void port_ObjectSet_AssignIds(CPUState* ctx) {
    const u32 arr = ctx->gpr[3], count = ctx->gpr[4], tbl = ctx->gpr[5];
    const u32 old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[27] = arr; ctx->gpr[28] = count; ctx->gpr[29] = tbl;
    u32 off = 0;
    for (s32 i = 0; i < (s32)count; i++) {
        ctx->gpr[30] = (u32)i; ctx->gpr[31] = off;
        const u32 c8 = g_u32(ctx, SETDAT_OBJ_COUNTER);
        const u32 rec = arr + off;
        g_w32(ctx, SETDAT_OBJ_COUNTER, c8 + 1);
        g_w16(ctx, rec + SETDAT_OBJ_REC_ID, c8 + SETDAT_OBJ_ID_BASE);
        const u32 c4 = g_u32(ctx, SETDAT_SET_COUNTER);
        g_w32(ctx, SETDAT_SET_COUNTER, c4 + 1);
        g_w16(ctx, rec + SETDAT_REC_SET_ID, c4);
        const s32 r = (s32)guest_call(ctx, PSO3_Table_FindSubById, tbl, rec, c4);
        if (r >= 0) {
            const u32 n4 = g_u32(ctx, SETDAT_SET_COUNTER) + (u32)r;
            const u32 n8 = g_u32(ctx, SETDAT_OBJ_COUNTER) + (u32)r;
            g_w32(ctx, SETDAT_SET_COUNTER, n4);
            g_w32(ctx, SETDAT_OBJ_COUNTER, n8);
        }
        off += SETDAT_OBJ_RECORD;
    }
    ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 801239CC PSO3_SetData_LoadObjectSetsChunk (28 instructions). Inserts an allocated priority list for slot r3; on success stores the entry count (r5 / 0x44) in the per-slot table at 0x804A8098 and returns 1, else stores -1 and returns 0. */
void port_SetData_LoadObjectSetsChunk(CPUState* ctx) {
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    const u32 slot = ctx->gpr[3], arg4 = ctx->gpr[4], size = ctx->gpr[5];
    ctx->gpr[30] = slot;
    ctx->gpr[31] = size;
    const u32 table = 0x804A8098u; /* lis -0x7fb5; addi -0x7f68 */
    if ((s32)guest_call(ctx, PSO3_PrioList_InsertAllocatedAlt, slot, arg4, size) == 1) {
        g_w32(ctx, table + (slot << 2), size / SETDAT_OBJ_RECORD);
        ctx->gpr[3] = 1;
    } else {
        g_w32(ctx, table + (slot << 2), 0xFFFFFFFFu);
        ctx->gpr[3] = 0;
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80125894 PSO3_SetData_FreeEditBuffers (21 instructions). Deletes and clears the two edit buffers (pointer + size pairs at r13-0x5244 / r13-0x523C) if allocated. */
void port_SetData_FreeEditBuffers(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = g_u32(ctx, SD_DOORREC_BUFFER);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_OperatorDelete_800A546C, ctx->gpr[3]);
        ctx->gpr[0] = 0;
        g_w32(ctx, SD_DOORREC_BUFFER, 0);
        g_w32(ctx, SD_DOORREC_COUNT, 0);
    }
    ctx->gpr[3] = g_u32(ctx, SD_SETDAT_BUFFER_B);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_OperatorDelete_800A546C, ctx->gpr[3]);
        ctx->gpr[0] = 0;
        g_w32(ctx, SD_SETDAT_BUFFER_B, 0);
        g_w32(ctx, SD_SETDAT_COUNT_B, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 80125A50 PSO3_SysInit_SetData_Term (15 instructions). Frees the set-data edit buffers, clears bits 0x8 and 0x10 of the halfword at -0x522C(r13), then stores the state and frees. */
void port_SysInit_SetData_Term(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_SetData_FreeEditBuffers);
    const u32 v = (u32)g_s16(ctx, SETDAT_FLAGS);
    const u32 first = v & ~0x8u;
    g_w16(ctx, SETDAT_FLAGS, first);
    const u32 second = (u32)(s32)(s16)first & ~0x10u;
    g_w16(ctx, SETDAT_FLAGS, second);
    guest_call(ctx, PSO3_SetData_StoreStateAndFree, first);
    port_frame_leave(ctx, 0x10);
}

/** 80125A8C PSO3_SysInit_SetData_Init (34 instructions). Loads the area sets, clears the set-data flags/counters, records the current scene sub and scene object, then loads the door data or marks the scene as -1. */
void port_SysInit_SetData_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    guest_call(ctx, PSO3_SetData_LoadAreaSets);
    const s32 flags = g_s16(ctx, SETDAT_FLAGS);
    g_w32(ctx, SD_DOORREC_BUFFER, 0);
    const u32 first = (u32)flags & ~8u;                      /* rlwinm 0,0x1d,0x1b */
    const u32 second = (u32)(s32)(s16)first & ~0x10u;         /* extsh; rlwinm 0,0x1c,0x1a */
    g_w16(ctx, SETDAT_FLAGS, first);
    g_w32(ctx, SD_SETDAT_BUFFER_B, 0);
    g_w32(ctx, SD_DOORREC_COUNT, 0);
    g_w32(ctx, SD_SETDAT_COUNT_B, 0);
    g_w16(ctx, SETDAT_FLAGS, second);
    g_w32(ctx, SD_SET_SUB, guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0));
    const u32 scene = guest_call(ctx, PSO3_Scene_GetCurrentSceneObj);
    g_w32(ctx, SD_SET_SCENE, scene);
    if (guest_call(ctx, PSO3_Area_GetDoorDatInfo, scene, sp + 8) != 0) {
        const u32 a = g_u32(ctx, sp + 8), b = g_u32(ctx, sp + 0xC), c = g_u32(ctx, sp + 0x10);
        guest_call(ctx, PSO3_Set_LoadDoorDat, a, b, c);
    } else {
        g_w32(ctx, SD_SET_SUB, 0xFFFFFFFFu);
    }
    port_frame_leave(ctx, 0x20);
}

/** 80125E2C PSO3_SetData_StoreStateAndFree (61 instructions). Copies the saved state words of the two runtime tables back into the current scene's set-data tables (matching ids), then frees both tables. */
void port_SetData_StoreStateAndFree(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 scene = guest_call(ctx, PSO3_Scene_GetCurrentSceneObj);
    const u32 rec = G_PRIO_ENTRIES /* lis -0x7fb6; addi 0x7ee8 */ + scene * SETREC_SIZE;     /* r4 */
    u32 e = g_u32(ctx, SD_SETOBJ_BUFFER);
    if (e != 0) {
        u32 dst = g_u32(ctx, rec + SETREC_OBJ_IDS);
        for (s32 i = 0; i < g_s32(ctx, rec + SETREC_OBJ_COUNT); i++, e += SETDAT_OBJ_RECORD, dst += SETSAVE_SIZE) {
            if (g_u16(ctx, e + SETDAT_OBJ_REC_ID) == g_u16(ctx, dst + SETSAVE_ID)) g_w16(ctx, dst + SETSAVE_STATE, (u32)g_s16(ctx, e + SETDAT_REC_STATE));
        }
    }
    const u32 second = g_u32(ctx, SD_SETENEMY_BUFFER);
    if (second != 0) {
        u32 src = second, dst = g_u32(ctx, rec + SETREC_ENEMY_IDS);
        for (s32 i = 0; i < g_s32(ctx, rec + SETREC_ENEMY_COUNT); i++, src += SETDAT_ENEMY_RECORD, dst += SETSAVE_SIZE) {
            if (g_u16(ctx, src + SETDAT_ENEMY_REC_ID) == g_u16(ctx, dst + SETSAVE_ID)) g_w16(ctx, dst + SETSAVE_STATE, (u32)g_s16(ctx, src + SETDAT_REC_STATE));
        }
    }
    ctx->gpr[3] = g_u32(ctx, SD_SETENEMY_BUFFER);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, ctx->gpr[3]);
        g_w32(ctx, SD_SETENEMY_BUFFER, 0);
    }
    ctx->gpr[3] = g_u32(ctx, SD_SETOBJ_BUFFER);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, ctx->gpr[3]);
        g_w32(ctx, SD_SETOBJ_BUFFER, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8019583C PSO3_PlyMotionSet_LoadMotions (84 instructions). Loads every motion of a player motion set through its virtual methods, copying each motion's chunk reference into the output array; returns 1 on success, 0 when the set or its data is unavailable. */
void port_PlyMotionSet_LoadMotions(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    u32 saved[7];
    for (unsigned i = 0; i < 7; i++) saved[i] = ctx->gpr[25 + i];
    const u32 sp = port_frame_enter(ctx, 0x30);
    u32 result = 0;
    u32 method;
    ctx->gpr[25] = self; ctx->gpr[26] = arg4; ctx->gpr[29] = arg5; ctx->gpr[28] = arg6;
    method = g_u32(ctx, g_u32(ctx, self + MOTIONSET_VTABLE) + MOTIONSET_VT_10);
    ctx->gpr[12] = method; ctx->ctr = method;
    if (guest_call(ctx, method, self) != 0) {
        method = g_u32(ctx, g_u32(ctx, self + MOTIONSET_VTABLE) + MOTIONSET_VT_20);
        ctx->gpr[12] = method; ctx->ctr = method;
        ctx->gpr[31] = guest_call(ctx, method, self, arg5, arg6);
        if (ctx->gpr[31] != 0) {
            guest_call(ctx, PSO3_ChunkRef_Clear, sp + 8);
            method = g_u32(ctx, g_u32(ctx, self + MOTIONSET_VTABLE) + MOTIONSET_VT_134);
            ctx->gpr[12] = method; ctx->ctr = method;
            ctx->gpr[28] = guest_call(ctx, method, self, arg5);
            ctx->gpr[30] = 0;
            for (;;) {
                method = g_u32(ctx, g_u32(ctx, self + MOTIONSET_VTABLE) + VT_SLOT_12C);
                ctx->gpr[12] = method; ctx->ctr = method;
                if (!((s32)ctx->gpr[30] < (s32)guest_call(ctx, method, self))) break;
                guest_call(ctx, PSO3_PlyMotionData_GetChunk, g_u32(ctx, ctx->gpr[31]), sp + 8);
                ctx->gpr[29] = guest_call(ctx, PSO3_Object_Get4D, sp + 8);
                const u32 c0 = guest_call(ctx, PSO3_Object_Get0, sp + 8);
                ctx->gpr[29] = guest_call(ctx, PSO3_PlyMotionSet_LoadOneMotion, self, arg4, ctx->gpr[30], ctx->gpr[29], c0);
                if (ctx->gpr[29] != 0) {
                    method = g_u32(ctx, g_u32(ctx, self + MOTIONSET_VTABLE) + MOTIONSET_VT_8);
                    ctx->gpr[12] = method; ctx->ctr = method;
                    const u32 file = guest_call(ctx, method, self, arg4, ctx->gpr[30]);
                    ctx->gpr[27] = guest_call(ctx, PSO3_RelFile_ApplyAndDestroy, file, ctx->gpr[29]);
                }
                guest_call(ctx, PSO3_ChunkRef_Copy, ctx->gpr[28], g_u32(ctx, ctx->gpr[27]));
                ctx->gpr[31] += 4;
                ctx->gpr[28] += 8;
                ctx->gpr[30]++;
            }
            result = 1;
        }
    }
    ctx->gpr[3] = result;
    for (unsigned i = 0; i < 7; i++) ctx->gpr[25 + i] = saved[i];
    port_frame_leave(ctx, 0x30);
}

/** 801BFA70 PSO3_QuestMenu_CloseWindows (37 instructions). Closes the windows at +0x30 (virtual delete or window close, depending on +0x4C) and +0x34, clearing the pointers and setting state +0x38 to 7. */
void port_QuestMenu_CloseWindows(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    u32 win = g_u32(ctx, self + QMENU_WINDOW_A);
    ctx->gpr[3] = win;
    if (win != 0) {
        if (g_s32(ctx, self + QMENU_VIRTUAL_DELETE) != 0) {
            const u32 method = g_u32(ctx, g_u32(ctx, win + OBJ_VTABLE) + 8);
            ctx->gpr[12] = method; ctx->ctr = method;
            guest_call(ctx, method, win, 1);
        } else {
            guest_call(ctx, PSO3_Window_Close, win);
        }
        ctx->gpr[3] = 0; ctx->gpr[0] = 7;
        g_w32(ctx, self + QMENU_WINDOW_A, 0);
        g_w32(ctx, self + QMENU_STATE, 7);
    }
    win = g_u32(ctx, self + QMENU_WINDOW_B);
    ctx->gpr[3] = win;
    if (win != 0) {
        guest_call(ctx, PSO3_Window_Close, win);
        ctx->gpr[3] = 0; ctx->gpr[0] = 7;
        g_w32(ctx, self + QMENU_WINDOW_B, 0);
        g_w32(ctx, self + QMENU_STATE, 7);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801BFC58 PSO3_QuestMenu_CloseWindows_Thunk3 (8 instructions). Tail-forwards to PSO3_QuestMenu_CloseWindows. */
void port_QuestMenu_CloseWindows_Thunk3(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_QuestMenu_CloseWindows, ctx->gpr[3]);
    port_frame_leave(ctx, 0x10);
}

/** 801BFEC0 PSO3_TQuestMenuWindow_CloseWindows (20 instructions). Closes the quest menu windows and, when bit 0 of the flags word at +0x28 is set, runs the close thunk with -1 arguments. */
void port_TQuestMenuWindow_CloseWindows(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = obj;
    guest_call(ctx, PSO3_QuestMenu_CloseWindows, obj);
    if ((g_u32(ctx, obj + QMENU_FLAGS) & 1u) != 0)
        guest_call(ctx, PSO3_QuestMenu_CloseWindows_Thunk, obj, 0, (u32)-1, (u32)-1, (u32)-1);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801CCBAC PSO3_TNpcPlayer_CreateFromPlayer (51 instructions). Constructor of the NPC-player group: sets the vtable, zeroes the count and, for each of the 12 player slots whose player is in state 3 and has a valid motion id, creates an NPC player with the AI parameters and counts it; returns the object. */
void port_TNpcPlayer_CreateFromPlayer(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 saved[5];
    for (unsigned i = 0; i < 5; i++) saved[i] = ctx->gpr[27 + i];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[27] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, G_ANONVT_VTABLE /* lis -0x7fb9; addi -0x4fe0 */);
    g_w32(ctx, self + NPCSPAWN_COUNT, 0);
    for (u32 slot = 0; slot < 0xC; slot++) {
        ctx->gpr[29] = slot;
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, slot);
        ctx->gpr[28] = player;
        if (player == 0) continue;
        if (guest_call(ctx, PSO3_TObjPlayer_IsState324Eq3, player) == 0) continue;
        if ((guest_call(ctx, PSO3_TNpcPlayer_GetPlayerU16_678, player) & 0xFFFF) == 0xFFFF) continue;
        const u32 npc = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xE8);
        ctx->gpr[30] = npc;
        if (npc != 0) {
            const u32 ai = guest_call(ctx, PSO3_Object_Get67c, player);
            ctx->gpr[31] = ai;
            const u32 id = guest_call(ctx, PSO3_TNpcPlayer_GetPlayerU16_678, player);
            guest_call(ctx, PSO3_TNpcPlayer_CreateWithAiParams, npc, id, slot & 0xFFFF, ai, g_u32(ctx, R13_TASK_PARENT));
        }
        g_w32(ctx, self + NPCSPAWN_COUNT, g_u32(ctx, self + NPCSPAWN_COUNT) + 1);
    }
    ctx->gpr[3] = self;
    for (unsigned i = 0; i < 5; i++) ctx->gpr[27 + i] = saved[i];
    port_frame_leave(ctx, 0x20);
}

/** 801CCECC PSO3_NpcTable_Clear (10 instructions). Zeroes the first byte of each of the 0x19 entries (stride 0x36) of the table at 0x8046AAD8. */
void port_NpcTable_Clear(CPUState* ctx) {
    const u32 table = 0x8046AAD8u /* lis -0x7fb9; addi -0x5528 */;
    u32 off = 0;
    for (u32 i = 0; i < NPCTAB_COUNT; i++) { g_w8(ctx, table + off, 0); off += NPCTAB_STRIDE; }
    ctx->gpr[3] = off;
    ctx->gpr[4] = table;
    ctx->gpr[5] = 0;
    ctx->gpr[0] = 0x19;
    ctx->ctr = 0;
}

/** 801CD2E0 PSO3_Npc_DeleteAllQuestNpcs (28 instructions). For player slots 0..11, if the object exists and its state 324 equals 3, calls its virtual method +8 with 1 (delete). */
void port_Npc_DeleteAllQuestNpcs(CPUState* ctx) {
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, sp + 8, old30); g_w32(ctx, sp + 0xC, old31);   /* stmw r30 */
    for (u32 slot = 0; (s32)slot < 12; slot++) {
        ctx->gpr[31] = slot;
        const u32 obj = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, slot);
        ctx->gpr[30] = obj;
        if (obj != 0 && guest_call(ctx, PSO3_TObjPlayer_IsState324Eq3, obj) != 0) {
            const u32 method = g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + 8);
            ctx->gpr[12] = method; ctx->ctr = method;
            guest_call(ctx, method, obj, 1);
        }
    }
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801CDD74 PSO3_SysInit_Npc_Init (30 instructions). Clears an NPC counter, clears the NPC table, zeroes a global and initialises the 12 x 6-word table at 0x804D5B00 (each word 0, word +0x18 = 0x19). Leaves r3 = 0x240. */
void port_SysInit_Npc_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    g_w32(ctx, SD_NPC_COUNTER_49D8, 0);
    guest_call(ctx, PSO3_NpcTable_Clear);
    g_w32(ctx, NPC_PRESET_PENDING, 0);
    const u32 base = 0x804D5B00u; /* lis -0x7fb3; addi 0x5b00 */
    for (u32 row = 0; row < 0xC; row++) {
        for (u32 k = 0; k < 6; k++) {
            const u32 at = base + row * 0x30 + k * 4;
            g_w32(ctx, at, 0);
            g_w32(ctx, at + 0x18, 0x19);
        }
    }
    ctx->gpr[3] = 0x240;
    port_frame_leave(ctx, 0x10);
}

/** 802727A8 PSO3_TObjNpcWalkingMeka_Hero_Dtor (22 instructions). Destructor: when the object is non-null stores the Hero vtable at +0x18, runs the TObjNpcBase destructor (flag 0) and frees the object when the delete flag is positive; returns the object. */
void port_TObjNpcWalkingMeka_Hero_Dtor(CPUState* ctx) {
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    const u32 obj = ctx->gpr[3];
    const u32 flag = ctx->gpr[4];
    ctx->gpr[30] = obj;
    ctx->gpr[31] = flag;
    if (obj != 0) {
        g_w32(ctx, obj + OBJ_VTABLE, VTABLE_TObjNpcWalkingMeka_Hero);
        guest_call(ctx, PSO3_TObjNpcBase_Dtor, obj, 0);
        if ((s32)(s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, obj);
    }
    ctx->gpr[3] = obj;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802E7A3C PSO3_TObjNpcHeroGovernor_Dtor (22 instructions). If this is non-null, sets the vtable at +0x18 (0x804849F8), runs the TNpcGroupB destructor and frees the object when the delete flag (r4, signed half-word) is positive. Returns this. */
void port_TObjNpcHeroGovernor_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, sp + 8, old30); g_w32(ctx, sp + 0xC, old31);   /* stmw r30 */
    ctx->gpr[30] = self; ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjNpcHeroGovernor);                  /* lis -0x7fb8; addi 0x49f8 */
        guest_call(ctx, PSO3_TNpcGroupB_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802ED56C PSO3_PlyMotionSet_Battle_Dtor (22 instructions). Destructor: when the object is non-null stores the Battle motion-set vtable at +8, runs the TPlyMotionSetIface destructor (flag 0) and frees the object when the delete flag is positive; returns the object. */
void port_PlyMotionSet_Battle_Dtor(CPUState* ctx) {
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    const u32 obj = ctx->gpr[3];
    const u32 flag = ctx->gpr[4];
    ctx->gpr[30] = obj;
    ctx->gpr[31] = flag;
    if (obj != 0) {
        g_w32(ctx, obj + MOTIONSET_VTABLE, G_PLYMOTION_BATTLE_VT /* lis -0x7fb8; addi 0x5e30 */);
        guest_call(ctx, PSO3_TPlyMotionSetIface_Dtor, obj, 0);
        if ((s32)(s16)flag > 0) guest_call(ctx, PSO3_TPlyOnCountOver_FreeToGameHeap, obj);
    }
    ctx->gpr[3] = obj;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802F55C8 PSO3_TObjNpcHeroAide_Dtor (22 instructions). Sets the vtable, runs the TNpcGroupB destructor and frees the object when flag > 0; returns self. */
void port_TObjNpcHeroAide_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self; ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjNpcHeroAide);
        guest_call(ctx, PSO3_TNpcGroupB_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802FCD88 PSO3_TObjNpcSecretaryBase_Dtor (22 instructions). Destructor: sets the vtable, runs the group-A NPC destructor and frees the object when the delete flag (signed 16 bit) is positive. Returns the object. */
void port_TObjNpcSecretaryBase_Dtor(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = obj; ctx->gpr[31] = flag;
    if (obj != 0) {
        g_w32(ctx, obj + OBJ_VTABLE, VTABLE_TObjNpcSecretaryBase);
        guest_call(ctx, PSO3_TNpcGroupA_Dtor, obj, 0);
        if ((s32)(s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, obj);
    }
    ctx->gpr[3] = obj;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}
