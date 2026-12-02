/* Hot-function batch122 (2026-11-27 recordings audit): next 50 functions of the list (earlier-audit leftovers first, by calls) (pso_ep3_ports_batch122.md). */
#include "port.h"
#include "layout.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* ---- names used in this file (values read with tools/port_peek.py) ---- */

/* Small-data (r13-relative) globals */
#define SD_BATTLEPARAM_PTR_A   (-0x5E10)   /* -> battle parameter buffer, section 0 */
#define SD_BATTLEPARAM_PTR_B   (-0x5E0C)   /* -> section 0 again */
#define SD_BATTLEPARAM_PTR_C   (-0x5E08)   /* -> section 1 (buffer + 0xD80) */
#define SD_BATTLEPARAM_PTR_D   (-0x5E04)   /* -> section 2 (buffer + 0x1F80) */
#define SD_BATTLEPARAM_PTR_E   (-0x5E00)   /* -> section 3 (buffer + 0x2B80) */
#define SD_BATTLEPARAM_FLAG    (-0x5DF4)   /* word cleared when the buffers are set up */
#define SD_DIFFICULTY          (-0x59F8)   /* current difficulty */
#define SD_FLAG_5D6C           (-0x5D6C)   /* byte flag cleared before the slot record init */
#define SD_SNAP_BYTE           (-0x5D38)   /* byte, cleared by the snapshot init */
#define SD_SNAP_HALF           (-0x5D36)   /* halfword, cleared */
#define SD_SNAP_WORD_A         (-0x5D30)   /* word, cleared */
#define SD_SNAP_WORD_B         (-0x5D2C)   /* word, cleared */
#define SD_SNAP_WORD_C         (-0x5D28)   /* word, cleared */
#define SD_BUFTABLE_WORD_A     (-0x5B38)   /* word cleared by OperatorNewViaThunk2 */
#define SD_BUFTABLE_WORD_B     (-0x5B34)   /* word cleared by OperatorNewViaThunk2 */
#define SD_ITEMDROP_VTABLE_PTR (-0x7E44)   /* word copied to item-drop self+0 */
#define SD_ITEMDROP_BYTE       (-0x5AD4)   /* sign-extended byte arg of the item-drop ctor */
#define SD_ITEMDROP_SCRATCH_A  (-0x5AEC)   /* -> first 0xC00 scratch buffer */
#define SD_ITEMDROP_SCRATCH_B  (-0x5AF0)   /* -> second 0xC00 scratch buffer */
#define SD_BLOCK_30_A          (-0x5A5C)   /* -> first 0x30 block of Thunk6 */
#define SD_BLOCK_30_B          (-0x5A60)   /* -> second 0x30 block of Thunk6 */
#define SD_COUNTER_A           (-0x5A68)   /* counter cleared by Thunk6 */
#define SD_COUNTER_B           (-0x5A64)   /* counter cleared by Thunk6 */
#define SD_CURSOR_SELF_PTR     (-0x7D08)   /* word copied to cursor self+0 */
#define SD_GAME_FLAGS          (-0x5678)   /* u32 game flag word (bit set by GameFlagBit_Set) */
#define SD_SAVE_IMAGE          (-0x5414)   /* -> the save image */
#define SD_SAVE_SERIAL_IMAGE   (-0x5400)   /* -> the saved image whose serial (+0x110) is compared */
#define SD_BINMODEL           (-0x4DA8)   /* bin model handle */
#define SD_BINMODEL_TABLE     (-0x4DA0)   /* -> table of 0x14-byte entries (one per model index) */
#define SD_TRADE_BYTE_A        (-0x4D4E)   /* trade state byte (set to 4) */
#define SD_TRADE_BYTE_B        (-0x4D4D)   /* trade state byte (cleared) */
#define SD_TRADE_WORD_A        (-0x4D4C)   /* trade state words (cleared) */
#define SD_TRADE_WORD_B        (-0x4D48)
#define SD_TRADE_WORD_C        (-0x4D44)
#define SD_TRADE_WORD_D        (-0x4D40)
#define SD_TRADE_WORD_E        (-0x4D3C)
#define SD_CARDBATTLE_SEED     (-0x3B98)   /* seed used instead of a random value in a card battle */

/* Guest addresses of static tables / records */
#define SLOT_RECORD_96780      G_SLOT_RECORD_96780   /* 28-byte slot record */
#define SNAPSHOT_FLOATS        G_SNAP_CAPTURE_TEX   /* two f32 (320.0 / 240.0) */
#define BUFFER_TABLE_A9C0      G_BUFFER_TABLE_A9C0   /* two 0x200-byte block pointers */
#define LOCKCOUNT_CTRL_TABLE   G_LOCKCOUNT_CTRL_TABLE   /* 7 item lock-count controller pointers */
#define ITEMDROP_PTRPAIR_TABLE G_ITEMDROP_PTRPAIR_TABLE   /* pointer-pair table iterated by the item drop */
#define STATIC_WORDS_1CD0      G_FOGMGR_TABLE   /* 12 words cleared by StaticInit_Clear12 */
#define NEG1_TABLE_6EE8        G_QUEST_SCRIPT_TABLE_804A6EE8   /* 0x12 words filled with -1 */
#define WORD_TABLE_F02E4       G_WORD_TABLE_F02E4   /* -1 terminated word table */
#define TRADE_SLOTS            G_TRADE_SLOTS   /* two 0x1F0-byte slots */
#define WORDS_F2510            G_CCENTRY_CELL_TABLE   /* 4 words (+0x10) cleared */
#define WORDS_F6AE8            G_WORDS_F6AE8   /* 4 words cleared */
#define CURSOR_PALETTE         G_CURSOR_PALETTE   /* colour entries, 16 bytes each, indexed by palette slot */
#define CURSOR_BLOCKED_COLOR   G_CURSOR_BLOCKED_COLOR   /* = CURSOR_PALETTE + 0x40: colour of a blocked cursor */
#define PATHOBJ_RANDOM_VT      G_PATHOBJ_RANDOM_VT   /* vtable of the random path object */
#define ENTRYTABLE_RESET_VT    G_PAGED_VTABLE   /* vtable TEntryTable_Dtor leaves behind */
#define TIMER_DELETE_D_VT      G_TIMER_DELETE_D_VT   /* vtable TTimerDeleteD_Dtor leaves behind */
#define AITALK_VT              G_TALKCTX_VTABLE   /* vtable of the AI talk context */

/* Constant pool (r2-relative) floats and the int-to-float bias doubles */
#define F32_320_0              CONST_POOL_BELOW(0x7C58)   /* f32 320.0 */
#define F32_240_0              CONST_POOL_BELOW(0x7C54)   /* f32 240.0 */
#define ITEMDROP_RAND_SCALE    CONST_POOL_BELOW(0x7454)   /* f32 1/32768 (3.0517578125e-05) */
#define ITEMDROP_U32_SCALE     CONST_POOL_BELOW(0x7460)   /* f32 4294967296.0 */
#define ITEMDROP_U16_SCALE     CONST_POOL_BELOW(0x7464)   /* f32 65536.0 */
#define F32_3_75               CONST_POOL_BELOW(0x6E3C)   /* f32 3.75 */
#define F32_1_0                CONST_POOL_BELOW(0x6E44)   /* f32 1.0 */
#define F32_5_0                CONST_POOL_BELOW(0x6E38)   /* f32 5.0 */
#define F32_0_5                CONST_POOL_BELOW(0x6E34)   /* f32 0.5 */
#define F32_ZERO               G_PROJ_F32_ZERO   /* f32 0.0 */
#define PATH_RAND_SCALE        G_F32_RAND_SCALE   /* f32 1/32768 */
#define F32_1_0_B              CONST_POOL_BELOW(0x5234)   /* f32 1.0 */
#define F32_1000_0             CONST_POOL_BELOW(0x5218)   /* f32 1000.0 */
#define F32_4_0                G_F32_4_0   /* f32 4.0 */
#define F32_30_0               G_F32_30_0   /* f32 30.0 */
#define F32_150_0              G_F32_150_0_80582118   /* f32 150.0 */
#define TALK_RAND_SCALE        CONST_POOL_BELOW(0x307C)   /* f32 1/32768 */
#define TALK_U32_SCALE         CONST_POOL_BELOW(0x3080)   /* f32 4294967296.0 */
/* Doubles used to turn a signed/unsigned int into a float: the pair 0x43300000:int is 2^52 + int,
 * the bias is subtracted afterwards. */
#define BIAS_DBL_ITEMDROP      G_BIAS_DBL_ITEMDROP   /* f64 0x4330000080000000 = 2^52 + 2^31 (signed int bias) */
#define BIAS_DBL_PATH_SIGNED   G_BIAS_DBL_PATH_SIGNED   /* f64 0x4330000080000000 = 2^52 + 2^31 */
#define BIAS_DBL_PATH_UNSIGNED G_SAMPLE_BIAS_ADDR   /* f64 0x4330000000000000 = 2^52 */
#define BIAS_DBL_TALK          G_BIAS_DBL_TALK   /* f64 0x4330000080000000 = 2^52 + 2^31 */

enum {
    /* sizes */
    BATTLEPARAM_BUF_SIZE = 0x3D80,   /* whole battle parameter buffer */
    BATTLEPARAM_SEC_1    = 0xD80,    /* offsets of the later sections inside it */
    BATTLEPARAM_SEC_2    = 0x1F80,
    BATTLEPARAM_SEC_3    = 0x2B80,
    /* every TObject-derived object */
    OBJ_VTABLE           = 0x18,     /* -> vtable */
    /* TRecordBuffer: records of 32 bytes (vec3 a, word, vec3 b, word) */
    RECBUF_FLUSH_OBJ     = 0x18,     /* -> object whose vtable slot 0x1C flushes the buffer */
    RECBUF_COUNT         = 0x1C,     /* u32 number of stored records */
    RECBUF_WORD_A        = 0x120,    /* word stored after vec3 a */
    RECBUF_WORD_B        = 0x124,    /* word stored after vec3 b */
    RECBUF_RECORDS       = 0x20,     /* first record */
    RECBUF_MAX           = 0x10,     /* flush when this many records are stored */
    RECBUF_VT_FLUSH      = 0x1C,     /* vtable slot: flush */
    /* TItemDrop */
    ITEMDROP_ITER        = 0x1C,     /* -> pointer-pair table iterator */
    ITEMDROP_CRYPTS      = 0x20,     /* -> table of 17 V2 crypt contexts */
    ITEMDROP_CRYPT_COUNT = 0x11,
    ITEMDROP_CRYPT_SIZE  = 0xE8,
    /* TMainCursor */
    CURSOR_TARGET_DONE   = 0x1C,     /* word cleared on init */
    CURSOR_POS_A         = 0x28,     /* f32 position floats seeded on init */
    CURSOR_POS_B         = 0x30,
    CURSOR_POS_C         = 0x34,
    CURSOR_POS_D         = 0x38,
    CURSOR_POS_E         = 0x3C,
    CURSOR_COLOR         = 0x4C,     /* colour member (also its vtable object) */
    CURSOR_MEMBER_BITS   = 0x20,     /* Bits32 member */
    CURSOR_MEMBER_ID     = 0x24,     /* IdU16 member */
    CURSOR_MEMBER_COLOR  = 0x60,     /* colour member */
    CURSOR_OWNER_PALETTE = 0x500,    /* owner player: action palette */
    /* path object */
    PATHOBJ_MODEL_INDEX  = 0x84,
    PATHOBJ_CLAMPED_INDEX = 0xC8,
    PATHOBJ_ENTRY        = 0x98,
    PATHOBJ_MOTION       = 0x9C,
    PATHOBJ_MOTION_B     = 0xA0,
    PATHOBJ_F_A4         = 0xA4,
    PATHOBJ_PHASE        = 0xA8,
    PATHOBJ_F_90         = 0x90,
    PATHOBJ_RANDOM_INT   = 0xCC,
    /* battle server (self of the Battle_/Player_ functions) */
    SERVER_PLAN          = 0x1ED4,   /* -> plan object (its +0x1B44 is the cond context) */
    SERVER_PLAYER_ACTIONS = 0x1C10,  /* action copies, 100 bytes per player */
    SERVER_ACTION_VALID  = 0x1DA0,   /* byte per player */
    SERVER_ACTION_CLEAR  = 0x1DA4,   /* 4 bytes per player */
    SERVER_ACTION_LOG    = 0x48,     /* action log entries, 100 bytes each */
    SERVER_ACTION_COUNT  = 0xCC8,    /* s32 entries in the log */
    SERVER_TEAMIDS       = 0x78,     /* u32[4]: team word per slot */
    SERVER_PLAYER_RECS   = 0x2C,     /* u32[4]: player record per slot */
    ACTION_COPY_SIZE     = 100,      /* bytes of an action record copy */
    ACTION_LOG_MAX       = 0x20,
    /* condition context (server+0x1B44) */
    COND_ERROR           = 0x90,     /* s32 error code of the last failed check */
    /* session pools */
    SESSION_POOL_2       = 0x4C,     /* s16 pool for cost pool 2 */
    SESSION_POOL_1       = 0x4E,     /* s16 pool for cost pool 1 */
    PLAYERSTATE_FLAGS    = 0x08,     /* u32 flags of the player state (0x80: cannot play) */
    PLAYERSTATE_AFFORD_2 = 0x02,     /* s8 amount for cost pool 2 */
    PLAYERSTATE_AFFORD_1 = 0x03,     /* s8 amount for cost pool 1 */
    PLAYERSTATE_FLAG_BLOCKED = 0x80,
    CARDREC_COST         = 0x46,     /* card record: s8 amount it needs from the pool */
    CARDFLAG_ACTED_SOURCE = 0x400,   /* CARD_FLAGS bit set on the action's source card */
    CARDFLAG_ACTED_TARGET = 0x800,   /* CARD_FLAGS bit set on the action's target card */
    /* cost pools returned by Plan_GetCostPool */
    COST_POOL_1          = 1,
    COST_POOL_2          = 2,
    /* error codes stored at COND_ERROR */
    ERR_NO_ACTION        = -0x78,    /* null action / bad player slot */
    ERR_NO_PLAYER        = -0x72,    /* no player (state) */
    ERR_PLAYER_BLOCKED   = -0x70,    /* player flag 0x80 set */
    ERR_COST_TOO_HIGH    = -0x80,    /* cost too high or not legal */
    ERR_BAD_COST_POOL    = -0x5F,    /* unknown cost pool */
    ERR_NO_SESSION       = -0x67,    /* acting card has no session */
    ERR_NO_TEAMMATE      = -0x66,    /* no teammate with enough pool */
    ERR_LOG_FULL         = -0x71,    /* action log full */
    ERR_BAD_STATE        = -0x5D,    /* controller not in the right state */
    /* misc */
    SLOT_BYTES_1F0       = 0x1F0,    /* size of a trade slot */
    ARRAY20_VALUES       = 0x1C,     /* Array20: first of the 32 words */
    HISTORY_A            = 0x88,     /* s16[16] history */
    HISTORY_B            = 0xA8,     /* s16[16] history */
    PTRARRAY_COUNT       = 0x120,    /* object pointer array: count */
    TALK_HELPER          = 0x90,     /* AI talk ctx: -> helper object */
    TALK_TABLE_A         = 0x70,
    TALK_TABLE_B         = 0x80,
    TALK_HELPER_SIZE     = 0x834,
    ENTRYTABLE_WORDS     = 0x20,     /* four words cleared by the dtor */
    /* names shared with other port files */
    PLAYER_LOCKON_TARGET = 0x424,    /* TObjPlayer: -> lock-on cursor record */
    LOCKON_LIST          = 0x520,    /* TLockOnCursor record of a player */
    SAVE_HDR_SERIAL      = 0x110,    /* memory-card serial inside the save image */
    CTRL_STATE           = 0x38,     /* battle controller: state byte */
    BATTLE_PHASE         = 0x2C,     /* battle object: phase */
};

/** 8001A69C PSO3_SysHeap_FreeAndFree (23 instructions). Frees the heap block a holder points at (clearing the pointer) and,
 *  when arg4 (signed 16-bit) is positive, frees the holder itself. Arg r3 = holder (may be null), r4 = flag. Returns the holder. */
void port_SysHeap_FreeAndFree(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    /* free the block the holder points at (clearing the pointer), then the holder when flag > 0 */
    if (self) {
        const u32 block = g_u32(ctx, self);
        if (block) {
            guest_call(ctx, PSO3_SysHeap_Free_8038CFEC, block);
            g_w32(ctx, self, 0);
        }
        if ((s16)flag > 0)
            guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8001A9BC PSO3_SysInit_1a990_Init (8 instructions). Calls PSO3_Global_Clear5e18; r3 is the callee's. */
void port_SysInit_1a990_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Global_Clear5e18);
    port_frame_leave(ctx, 0x10);
}

/** 8001B300 PSO3_SysInit_BattleParamBuffers_Init (31 instructions). Allocates and zeroes the 0x3D80-byte battle parameter
 *  buffer, publishes its five section pointers (+0, +0, +0xD80, +0x1F80, +0x2B80) in the small-data globals, applies the
 *  current difficulty and area, loads the battle parameters and clears the flag at -0x5DF4(r13). Returns what
 *  BattleParam_Load returns. */
void port_SysInit_BattleParamBuffers_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* allocate the buffer and zero it byte by byte */
    const u32 buf = guest_call(ctx, PSO3_OperatorNew_800A5494, BATTLEPARAM_BUF_SIZE);
    for (u32 i = 0; i < BATTLEPARAM_BUF_SIZE; i++) g_w8(ctx, buf + i, 0);            /* byte-clear loop (ctr = 0x3D80) */
    /* publish the section pointers in the small-data globals */
    g_w32(ctx, SMALL_DATA(SD_BATTLEPARAM_PTR_A), buf);
    g_w32(ctx, SMALL_DATA(SD_BATTLEPARAM_PTR_B), buf);
    const u32 difficulty = g_u32(ctx, SMALL_DATA(SD_DIFFICULTY));
    g_w32(ctx, SMALL_DATA(SD_BATTLEPARAM_PTR_C), buf + BATTLEPARAM_SEC_1);
    g_w32(ctx, SMALL_DATA(SD_BATTLEPARAM_PTR_D), buf + BATTLEPARAM_SEC_2);
    g_w32(ctx, SMALL_DATA(SD_BATTLEPARAM_PTR_E), buf + BATTLEPARAM_SEC_3);
    /* apply difficulty and current area, then load the parameters for that area */
    guest_call(ctx, PSO3_BattleParam_SetDifficulty, difficulty);
    const u32 area = guest_call(ctx, PSO3_Area_GetCurrent);
    const u32 area2 = guest_call(ctx, PSO3_BattleParam_SetAreaId, area);
    guest_call(ctx, PSO3_BattleParam_Load, area2);                                /* PSO3_BattleParam_Load: r3 passes through SetAreaId */
    /* clear the "loaded" flag */
    g_w32(ctx, SMALL_DATA(SD_BATTLEPARAM_FLAG), 0);
    port_frame_leave(ctx, 0x10);
}

/** 80025E2C PSO3_SysInit_96780_Init (12 instructions). Clears the byte flag at r13-0x5D6C, then initialises the 28-byte slot record at 0x80496780. */
void port_SysInit_96780_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    g_w8(ctx, SMALL_DATA(SD_FLAG_5D6C), 0);
    guest_call(ctx, PSO3_Slot_Init28, SLOT_RECORD_96780);
    port_frame_leave(ctx, 0x10);
}

/** 8002C198 PSO3_SysInit_Snapshot_Init (19 instructions). Seeds two floats at 0x80435A9C/+4 from the constant pool, clears a group of small-data fields, then clears the r13-0x5190 global. */
void port_SysInit_Snapshot_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 base = SNAPSHOT_FLOATS;
    /* load the two seed floats (f32 320.0 and 240.0) from the constant pool */
    set_fpr(ctx, 1, g_f32(ctx, F32_320_0));
    set_fpr(ctx, 0, g_f32(ctx, F32_240_0));
    ctx->gpr[0] = 0;
    /* store them at base / base+4 and clear the small-data fields in between */
    write_f32(ctx, base, ctx->fpr[1]);
    g_w8(ctx, SMALL_DATA(SD_SNAP_BYTE), 0);
    write_f32(ctx, base + 4, ctx->fpr[0]);
    g_w32(ctx, SMALL_DATA(SD_SNAP_WORD_A), 0);
    g_w16(ctx, SMALL_DATA(SD_SNAP_HALF), 0);
    g_w32(ctx, SMALL_DATA(SD_SNAP_WORD_B), 0);
    g_w32(ctx, SMALL_DATA(SD_SNAP_WORD_C), 0);
    /* last step: clear the r13-0x5190 global */
    guest_call(ctx, PSO3_Global_Clear5190, base);
    port_frame_leave(ctx, 0x10);
}

/* TRecordBuffer fields (named in readability round 3). */
enum {
    RECBUF_REC_A_Y = 0x4,   /* f32 y of the record's first vec3 */
    RECBUF_REC_A_Z = 0x8,   /* f32 z of the record's first vec3 */
    RECBUF_REC_WORD_A = 0xC,   /* u32 word after the first vec3 (copy of buffer +0x120) */
    RECBUF_REC_B_X = 0x10,   /* f32 x of the record's second vec3 */
    RECBUF_REC_B_Y = 0x14,   /* f32 y of the record's second vec3 */
    RECBUF_REC_B_Z = 0x18,   /* f32 z of the record's second vec3 */
    RECBUF_REC_WORD_B = 0x1C,   /* u32 word after the second vec3 (copy of buffer +0x124) */
};

/** 8003D4C4 PSO3_TRecordBuffer_AppendRecord (42 instructions). Appends a 32-byte record (vec3 a, word +0x120, vec3 b, word +0x124) to the buffer; when 16 records are stored it first calls the flush method (vtable slot 0x1C of the object at +0x18). */
void port_TRecordBuffer_AppendRecord(CPUState* ctx) {
    const u32 self = ctx->gpr[3], vecA = ctx->gpr[4], vecB = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self; ctx->gpr[30] = vecA; ctx->gpr[31] = vecB;
    /* buffer full: call the flush method first */
    ctx->gpr[0] = g_u32(ctx, self + RECBUF_COUNT);
    if ((s32)ctx->gpr[0] >= RECBUF_MAX) {
        const u32 vtable = g_u32(ctx, self + RECBUF_FLUSH_OBJ);
        const u32 method = g_u32(ctx, vtable + RECBUF_VT_FLUSH);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, self);
    }
    /* write the 32-byte record: vec3 a, word, vec3 b, word */
    const u32 count = g_u32(ctx, self + RECBUF_COUNT);
    const u32 rec = self + (count << 5) + RECBUF_RECORDS;
    write_f32(ctx, rec + 0x00, g_f32(ctx, vecA + 0));
    write_f32(ctx, rec + RECBUF_REC_A_Y, g_f32(ctx, vecA + 4));
    write_f32(ctx, rec + RECBUF_REC_A_Z, g_f32(ctx, vecA + 8));
    g_w32(ctx, rec + RECBUF_REC_WORD_A, g_u32(ctx, self + RECBUF_WORD_A));
    write_f32(ctx, rec + RECBUF_REC_B_X, g_f32(ctx, vecB + 0));
    write_f32(ctx, rec + RECBUF_REC_B_Y, g_f32(ctx, vecB + 4));
    write_f32(ctx, rec + RECBUF_REC_B_Z, g_f32(ctx, vecB + 8));
    g_w32(ctx, rec + RECBUF_REC_WORD_B, g_u32(ctx, self + RECBUF_WORD_B));
    /* count++ */
    ctx->gpr[3] = g_u32(ctx, self + RECBUF_COUNT);
    g_w32(ctx, self + RECBUF_COUNT, ctx->gpr[3] + 1);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8005ED94 PSO3_OperatorNewViaThunk2 (22 instructions). Clears two small-data words (-0x5B38 / -0x5B34) and allocates
 *  two 0x200-byte blocks into the pointer table at 0x8049A9C0. Returns the last allocation. */
void port_OperatorNewViaThunk2(CPUState* ctx) {
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    const u32 table = BUFFER_TABLE_A9C0;
    ctx->gpr[31] = table;
    ctx->gpr[30] = 0;
    ctx->gpr[29] = 0;
    g_w32(ctx, SMALL_DATA(SD_BUFTABLE_WORD_A), 0);
    g_w32(ctx, SMALL_DATA(SD_BUFTABLE_WORD_B), 0);
    u32 block = 0;
    /* allocate two 0x200-byte blocks into the pointer table */
    for (u32 i = 0; i < 2; i++) {
        ctx->gpr[29] = i;
        ctx->gpr[30] = i * 4;
        block = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x200);
        g_w32(ctx, table + i * 4, block);
    }
    ctx->gpr[3] = block;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8005FA2C PSO3_GetCurrentIdentity_Thunk (20 instructions). When one of the two stubs returns 1: sets the global, asks for
 *  the current identity (0xFFFF) and, if non-zero, runs PSO3_Object_SetByte7Bit0 on it (r3 passes through). */
void port_GetCurrentIdentity_Thunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    u32 r = guest_call(ctx, PSO3_Stub_Return0_T);
    if (r != 1) r = guest_call(ctx, PSO3_Stub_Return0_U);
    if (r == 1) {
        guest_call(ctx, PSO3_Global_Set5b00One);
        const u32 id = guest_call(ctx, PSO3_GetCurrentIdentity_8011B56C, 0xFFFFu);   /* lis 1; addi -1 */
        if (id) guest_call(ctx, PSO3_Object_SetByte7Bit0, id);
    }
    port_frame_leave(ctx, 0x10);
}

/** 80062E04 PSO3_TItemDrop_Ctor (90 instructions). Constructs the item-drop object: base TObject ctor, vtable, 17 random-seeded
 *  V2 crypt contexts in a table (self+0x20), two 0xC00 scratch buffers and the pointer-pair table iterator (self+0x1C).
 *  Args: r3 = self, r4 = parent (passed to the base ctor), r5 = byte stored at small-data -0x5AD4. Returns self. */
void port_TItemDrop_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    u32 old_gpr[6];                                            /* r26..r31 */
    double old_fpr[4], old_ps1[4];                             /* f28..f31 */
    for (unsigned i = 0; i < 6; i++) old_gpr[i] = ctx->gpr[26 + i];
    for (unsigned i = 0; i < 4; i++) { old_fpr[i] = ctx->fpr[28 + i]; old_ps1[i] = ctx->ps1[28 + i]; }
    const u32 sp = port_frame_enter(ctx, 0x70);
    /* base TObject ctor, vtable, global words and the table of crypt contexts */
    ctx->gpr[31] = self;
    ctx->gpr[26] = arg5;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4, arg5);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemDrop);
    g_w32(ctx, self, g_u32(ctx, SMALL_DATA(SD_ITEMDROP_VTABLE_PTR)));
    g_w32(ctx, SMALL_DATA(SD_ITEMDROP_BYTE), (u32)(s32)(s8)arg5);            /* extsb r0, r26 */
    ctx->gpr[3] = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x44 /* 17 pointers */);
    g_w32(ctx, self + ITEMDROP_CRYPTS, ctx->gpr[3]);
    set_fpr(ctx, 29, g_f32(ctx, ITEMDROP_RAND_SCALE));
    ctx->gpr[26] = 0;
    ctx->fpr[28] = read_f64(ctx, BIAS_DBL_ITEMDROP);
    ctx->gpr[30] = 0;
    set_fpr(ctx, 30, g_f32(ctx, ITEMDROP_U32_SCALE));
    ctx->gpr[27] = 0x43300000u;
    set_fpr(ctx, 31, g_f32(ctx, ITEMDROP_U16_SCALE));
    /* 17 times: create a V2 crypt context seeded with two random 16-bit halves (high | low) */
    do {
        /* two random values scaled by f30 / f31 and converted to unsigned */
        u32 r = guest_call(ctx, SDK_rand);
        g_w32(ctx, sp + 8, ctx->gpr[27]); g_w32(ctx, sp + 0xC, r ^ 0x80000000u);
        set_fpr(ctx, 0, (float)(read_f64(ctx, sp + 8) - ctx->fpr[28]));
        set_fpr(ctx, 0, (float)(ctx->fpr[29] * ctx->fpr[0]));
        set_fpr(ctx, 1, (float)(ctx->fpr[30] * ctx->fpr[0]));
        ctx->gpr[28] = guest_call(ctx, SDK___cvt_fp2unsigned);
        r = guest_call(ctx, SDK_rand);
        g_w32(ctx, sp + 0x10, ctx->gpr[27]); g_w32(ctx, sp + 0x14, r ^ 0x80000000u);
        set_fpr(ctx, 0, (float)(read_f64(ctx, sp + 0x10) - ctx->fpr[28]));
        set_fpr(ctx, 0, (float)(ctx->fpr[29] * ctx->fpr[0]));
        set_fpr(ctx, 1, (float)(ctx->fpr[31] * ctx->fpr[0]));
        ctx->gpr[29] = guest_call(ctx, SDK___cvt_fp2unsigned);
        u32 crypt = guest_call(ctx, PSO3_SysAlloc_8002C654, ITEMDROP_CRYPT_SIZE);
        ctx->gpr[0] = crypt;
        if (crypt) {
            ctx->gpr[4] = ctx->gpr[28] | ctx->gpr[29];
            ctx->gpr[0] = guest_call(ctx, PSO3_V2Crypt_Init_Thunk, crypt, ctx->gpr[4]);
        }
        ctx->gpr[3] = g_u32(ctx, self + ITEMDROP_CRYPTS);
        ctx->gpr[26]++;
        g_w32(ctx, ctx->gpr[3] + ctx->gpr[30], ctx->gpr[0]);
        ctx->gpr[30] += 4;
    } while (ctx->gpr[26] != ITEMDROP_CRYPT_COUNT);
    /* two 0xC00-byte scratch buffers and the pointer-pair table iterator */
    ctx->gpr[3] = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, 0xC00);
    g_w32(ctx, SMALL_DATA(SD_ITEMDROP_SCRATCH_A), ctx->gpr[3]);
    ctx->gpr[3] = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, 0xC00);
    g_w32(ctx, SMALL_DATA(SD_ITEMDROP_SCRATCH_B), ctx->gpr[3]);
    ctx->gpr[3] = guest_call(ctx, PSO3_PtrPairTable_NewIterator, ITEMDROP_PTRPAIR_TABLE);
    g_w32(ctx, self + ITEMDROP_ITER, ctx->gpr[3]);
    ctx->gpr[3] = self;
    for (unsigned i = 0; i < 6; i++) ctx->gpr[26 + i] = old_gpr[i];
    for (unsigned i = 0; i < 4; i++) { ctx->fpr[28 + i] = old_fpr[i]; ctx->ps1[28 + i] = old_ps1[i]; }
    port_frame_leave(ctx, 0x70);
}

/** 800745D8 PSO3_TItemLockCountCtrl_Create (111 instructions). Allocates and constructs the seven item lock-count
 *  controllers (0x2c bytes each, ctor 0x8006BC34) and stores the pointers (0 when the allocation failed) into the
 *  table at 0x8049A9E8 (7 words). Leaves r3 = the table address like the original. */
void port_TItemLockCountCtrl_Create(CPUState* ctx) {
    const u32 table = LOCKCOUNT_CTRL_TABLE;
    /* ctor arguments per entry: r6 / r7 (lis -0x7ff9 = 0x80070000 plus the addi) */
    static const u32 arg6[7] = {
        PSO3_TObjPlayer_SlotCmdA,                            /* lis -0x7ff9; addi 0x4538 */
        PSO3_TObjPlayer_SlotCmdB,                            /* lis -0x7ff9; addi 0x4504 */
        PSO3_TObjPlayer_SlotCmdC,                            /* lis -0x7ff9; addi 0x44d0 */
        PSO3_TObjPlayer_SlotCmdD,                            /* lis -0x7ff9; addi 0x449c */
        PSO3_TObjPlayer_SlotCmdE,                            /* lis -0x7ff9; addi 0x4468 */
        PSO3_TObjPlayer_SlotCmdF,                            /* lis -0x7ff9; addi 0x4434 */
        PSO3_TObjPlayer_SlotCmdG,                            /* lis -0x7ff9; addi 0x4400 */
    };
    static const u32 arg7[7] = {
        PSO3_TObjPlayer_SlotCmdH,                            /* lis -0x7ff9; addi 0x43cc */
        PSO3_TObjPlayer_SlotCmdI,                            /* lis -0x7ff9; addi 0x4398 */
        PSO3_TObjPlayer_SlotCmdJ,                            /* lis -0x7ff9; addi 0x4364 */
        PSO3_TObjPlayer_SlotCmdK,                            /* lis -0x7ff9; addi 0x4330 */
        PSO3_TObjPlayer_SlotCmdL,                            /* lis -0x7ff9; addi 0x42fc */
        PSO3_TObjPlayer_SlotCmdM,                            /* lis -0x7ff9; addi 0x42c8 */
        PSO3_TObjPlayer_SlotCmdN,                            /* lis -0x7ff9; addi 0x4294 */
    };
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* per controller: allocate 0x2C bytes, construct it if the allocation worked, store the pointer */
    for (u32 i = 0; i < 7; i++) {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x2C);
        if (obj) obj = guest_call(ctx, PSO3_TItemLockCountCtrl_Ctor, obj, 0, 0xC, arg6[i], arg7[i]);
        ctx->gpr[0] = obj;
        g_w32(ctx, table + 4 * i, obj);
    }
    ctx->gpr[3] = table;
    port_frame_leave(ctx, 0x10);
}

/** 800763A0 PSO3_OperatorNew_Thunk6 (21 instructions). Allocates two 0x30-byte blocks (small data -0x5A5C and -0x5A60), runs
 *  the strided array init on the second one and clears the two counters at -0x5A68 / -0x5A64. Returns r3 (self). */
void port_OperatorNew_Thunk6(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[3] = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x30);
    g_w32(ctx, SMALL_DATA(SD_BLOCK_30_A), ctx->gpr[3]);
    ctx->gpr[3] = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x30);
    g_w32(ctx, SMALL_DATA(SD_BLOCK_30_B), ctx->gpr[3]);
    guest_call(ctx, PSO3_Array5a60_Init12Strided, ctx->gpr[3]);                 /* PSO3_Array5a60_Init12Strided (r3 = the block just allocated) */
    ctx->gpr[0] = 0;
    ctx->gpr[3] = self;
    g_w32(ctx, SMALL_DATA(SD_COUNTER_A), 0);
    g_w32(ctx, SMALL_DATA(SD_COUNTER_B), 0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009AA2C PSO3_TMainCursor_Init (72 instructions). Sets up a main-battle cursor object: looks up its owner player and
 *  palette slot (deleting the cursor if either is missing), seeds its position floats, snaps it to the target sphere,
 *  and colours it (blocked colour if pickup is blocked, otherwise the palette entry of its slot). */
void port_TMainCursor_Init(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    /* find the owning player; no owner -> delete the cursor */
    ctx->gpr[29] = self;
    const u32 owner = guest_call(ctx, PSO3_TMainCursor_GetOwnerPlayer, self);
    ctx->gpr[30] = owner;
    if (owner == 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    } else {
        const u32 actionId = guest_call(ctx, PSO3_TMainCursor_GetActionId, self) & 0xFF; /* GetActionId */
        ctx->gpr[31] = actionId;
        const u32 actionKind = guest_call(ctx, PSO3_TMainCursor_GetActionKind, self) & 0xFF; /* GetActionKind */
        const u32 slot = guest_call(ctx, PSO3_TMainCursor_PaletteFindSlot_Thunk, owner + CURSOR_OWNER_PALETTE, owner, actionKind, actionId); /* PaletteFindSlot_Thunk */
        ctx->gpr[31] = slot;
        if (slot == 0xFFFFFFFFu) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);                         /* MarkForDelete */
        } else {
            /* seed the position floats (3.75, 5.0, 0.5 and 1.0 from the pool) */
            g_w32(ctx, self + CURSOR_TARGET_DONE, 0);
            const float c0 = g_f32(ctx, F32_3_75);
            set_fpr(ctx, 0, c0);
            set_fpr(ctx, 1, g_f32(ctx, F32_1_0));
            write_f32(ctx, self + CURSOR_POS_A, c0);
            set_fpr(ctx, 2, g_f32(ctx, F32_5_0));
            set_fpr(ctx, 3, g_f32(ctx, self + CURSOR_POS_A));
            set_fpr(ctx, 0, g_f32(ctx, F32_0_5));
            set_fpr(ctx, 1, (float)(ctx->fpr[3] - ctx->fpr[1]));          /* fsubs */
            write_f32(ctx, self + CURSOR_POS_C, ctx->fpr[1]);
            set_fpr(ctx, 1, g_f32(ctx, self + CURSOR_POS_A));
            set_fpr(ctx, 1, (float)(ctx->fpr[2] + ctx->fpr[1]));          /* fadds */
            write_f32(ctx, self + CURSOR_POS_D, ctx->fpr[1]);
            set_fpr(ctx, 1, g_f32(ctx, self + CURSOR_POS_D));
            write_f32(ctx, self + CURSOR_POS_B, ctx->fpr[1]);
            write_f32(ctx, self + CURSOR_POS_E, ctx->fpr[0]);
            /* snap to the target sphere, then pick the colour */
            guest_call(ctx, PSO3_TMainCursor_SnapToTargetSphere, self);                         /* SnapToTargetSphere */
            if (guest_call(ctx, PSO3_TMainCursor_IsTargetPickupBlocked, self) != 0)                /* IsTargetPickupBlocked */
                guest_call(ctx, PSO3_TMainCursor_SetFlag4Blocked, self);                     /* SetFlag4Blocked */
            if (guest_call(ctx, PSO3_TMainCursor_TestFlag4Blocked, self) != 0) {              /* TestFlag4Blocked */
                guest_call(ctx, PSO3_TMainCursor_SetColor, self + CURSOR_COLOR, CURSOR_BLOCKED_COLOR); /* SetColor: blocked colour */
            } else {
                guest_call(ctx, PSO3_TMainCursor_SetColor, self + CURSOR_COLOR, CURSOR_PALETTE + (slot << 4)); /* SetColor: palette entry of the slot */
            }
        }
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8009AD2C PSO3_TMainCursor_Ctor (51 instructions). Constructs a main cursor: base TObject ctor (r3 = this, r4 = parent),
 *  vtable 0x80446CF0, member constructors at +0x20 / +0x24 / +0x4C / +0x60, then sets target object (r5), action kind (r6),
 *  height (f1), action id (r7), target sphere (r8) and owner id (r9). Returns this. */
void port_TMainCursor_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4];
    const u32 targetObj = ctx->gpr[5], actionKind = ctx->gpr[6], actionId = ctx->gpr[7];
    const u32 targetSphere = ctx->gpr[8], ownerId = ctx->gpr[9];
    const double height = ctx->fpr[1];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f31 = ctx->fpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    (void)sp;
    /* keep the arguments in the callee-saved registers like the original */
    ctx->fpr[31] = height;
    ctx->gpr[26] = self; ctx->gpr[27] = targetObj; ctx->gpr[28] = actionKind;
    ctx->gpr[29] = actionId; ctx->gpr[30] = targetSphere; ctx->gpr[31] = ownerId;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, parent);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TMainCursor);                               /* lis -0x7fbc; addi 0x6cf0: vtable */
    guest_call(ctx, PSO3_Bits32_Ctor, self + CURSOR_MEMBER_BITS);
    guest_call(ctx, PSO3_TMainCursor_IdU16_Init, self + CURSOR_MEMBER_ID);                          /* IdU16_Init */
    guest_call(ctx, PSO3_Vt80446c9c_Ctor, self + CURSOR_COLOR);                          /* Vt80446c9c_Ctor */
    guest_call(ctx, PSO3_TMainCursor_Color_Ctor, self + CURSOR_MEMBER_COLOR);                          /* Color_Ctor */
    g_w32(ctx, self, g_u32(ctx, SMALL_DATA(SD_CURSOR_SELF_PTR)));
    guest_call(ctx, PSO3_TMainCursor_SetTargetObj, self, targetObj);                      /* SetTargetObj */
    guest_call(ctx, PSO3_TMainCursor_SetActionKind, self, actionKind & 0xFF);              /* SetActionKind */
    ctx->fpr[1] = height;
    guest_call(ctx, PSO3_TMainCursor_SetHeightF2C, self);                                 /* SetHeightF2C: f1 = height */
    guest_call(ctx, PSO3_TMainCursor_SetActionId, self, actionId & 0xFF);                /* SetActionId */
    guest_call(ctx, PSO3_TMainCursor_SetTargetSphere, self, targetSphere & 0xFF);            /* SetTargetSphere */
    guest_call(ctx, PSO3_TMainCursor_SetOwnerId, self, ownerId);                        /* SetOwnerId */
    ctx->gpr[3] = self;
    ctx->fpr[31] = saved_f31;
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 800AFB5C PSO3_StaticInit_Clear12 (10 instructions). Zeroes the twelve words at 0x804A1CD0. */
void port_StaticInit_Clear12(CPUState* ctx) {
    const u32 table = STATIC_WORDS_1CD0;
    for (u32 i = 0; i < 12; i++) g_w32(ctx, table + i * 4, 0);
    ctx->gpr[0] = 0xC;
    ctx->gpr[3] = 0x30;
    ctx->gpr[4] = table;
    ctx->gpr[5] = 0;
    ctx->ctr = 0;
}

/** 800B0DF4 PSO3_Slots_ClearAll16 (16 instructions). Sets pointer entry 0..15 of the table to null (PSO3_Table_SetPointer3). */
void port_Slots_ClearAll16(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    for (u32 i = 0; i < 0x10; i++) {
        ctx->gpr[31] = i;
        guest_call(ctx, PSO3_Table_SetPointer3, i, 0);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800B9E74 PSO3_GameFlagBit_SetFiltered (28 instructions). Sets game flag bit `flag` (r3), but while an area is active only
 *  for flags below 5, 10..11 and 16 and above; flags 5..9 and 12..15 are ignored then. */
void port_GameFlagBit_SetFiltered(CPUState* ctx) {
    const s32 flag = (s32)ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = (u32)flag;
    if (guest_call(ctx, PSO3_Area_GetCurrent) == 0) {
        guest_call(ctx, PSO3_GameFlagBit_Set, (u32)flag);
    } else {
        int set;
        if (flag >= 0xC) set = flag >= 0x10;
        else if (flag >= 0xA) set = 1;
        else set = flag < 5;
        if (set) guest_call(ctx, PSO3_GameFlagBit_Set, (u32)flag);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800BA0A8 PSO3_GameFlagBit_Set (15 instructions). Looks up a bit index with the area lookup (0x800BA0E4, r3
 *  passes through) and, when it is not negative, sets that bit in the global flag word at -0x5678(r13). */
void port_GameFlagBit_Set(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 bit = guest_call(ctx, PSO3_Area_Lookup_Thunk);           /* PSO3_Area_Lookup_Thunk, r3 unchanged */
    if ((s32)bit >= 0) {
        const u32 flags = g_u32(ctx, SMALL_DATA(SD_GAME_FLAGS));
        const u32 mask = (bit & 0x20) ? 0u : (1u << (bit & 0x1F));   /* slw */
        g_w32(ctx, SMALL_DATA(SD_GAME_FLAGS), flags | mask);
    }
    ctx->gpr[3] = bit;
    port_frame_leave(ctx, 0x10);
}

/** 800BA164 PSO3_SysInit_b9ee4_Init (10 instructions). Clears the global at 0x800B9EE4, then calls
 *  PSO3_Area_GetCurrent_Thunk(0) and returns its result. */
void port_SysInit_b9ee4_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Global_Clear5678);                           /* PSO3_Global_Clear5678 (r3 passes through) */
    guest_call(ctx, PSO3_Area_GetCurrent_Thunk, 0);                        /* PSO3_Area_GetCurrent_Thunk(0) */
    port_frame_leave(ctx, 0x10);
}

/** 800EE050 PSO3_TPlyPKEditor_ActionPalette_FindSlotDefault (20 instructions). FindSlot with the 7th argument read from *self. */
void port_TPlyPKEditor_ActionPalette_FindSlotDefault(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[28] = self; ctx->gpr[29] = a4; ctx->gpr[30] = a5; ctx->gpr[31] = a6;
    const u32 a7 = guest_call(ctx, PSO3_TPlyPKEditor_GetU32At0, self);
    guest_call(ctx, PSO3_TPlyPKEditor_ActionPalette_FindSlot, self, a4, a5, a6, a7);
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800EE0A8 PSO3_TPlyPKEditor_ActionPalette_FindSlot (75 instructions). Returns the index (0-3) of the first palette slot matching the (id, type) pair, or -1; slot 0 is returned early when the optional owner (arg r4)'s own entry at +0x424+0x520 matches. */
void port_TPlyPKEditor_ActionPalette_FindSlot(CPUState* ctx) {
    const u32 self = ctx->gpr[3], owner = ctx->gpr[4], id = ctx->gpr[5], type = ctx->gpr[6], mode = ctx->gpr[7];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[30] = self; ctx->gpr[27] = id; ctx->gpr[28] = type; ctx->gpr[29] = mode;
    u32 result = 0;
    int done = 0;
    /* first: when an owner is given, its own entry decides slot 0 */
    if (owner != 0) {
        const u32 inner = g_u32(ctx, owner + PLAYER_LOCKON_TARGET /* owner -> inner object */);
        if (inner != 0) {
            const u32 entry = inner + LOCKON_LIST /* the owner own palette entry */;
            ctx->gpr[31] = entry;
            if (guest_call(ctx, PSO3_TPlyPKEditor_GetU32At4, entry) != 0) {
                if ((guest_call(ctx, PSO3_GetByte0_8009a5cc, entry) & 0xFF) == 1) {
                    if ((s32)(s16)id == (s32)(guest_call(ctx, PSO3_GetByte0_8009a5cc, entry) & 0xFF)) { result = 0; done = 1; }
                } else if (guest_call(ctx, PSO3_CursorTarget_Matches, entry, id & 0xFF, type & 0xFF) != 0) {
                    result = 0; done = 1;
                }
            }
        }
    }
    /* otherwise scan the four palette slots (4 bytes each) for the first match */
    if (!done) {
        u32 slot = guest_call(ctx, PSO3_Object_SelectSub4Or14, self, mode);
        const s32 idSigned = (s32)(s16)id;
        ctx->gpr[29] = slot;
        ctx->gpr[31] = (u32)idSigned;
        result = (u32)-1;
        for (u32 i = 0; i < 4; i++) {
            ctx->gpr[30] = i;
            ctx->gpr[29] = slot;
            if ((guest_call(ctx, PSO3_GetByte0_8009a5cc, slot) & 0xFF) == 1) {
                if (idSigned == (s32)(guest_call(ctx, PSO3_GetByte0_8009a5cc, slot) & 0xFF)) { result = i; break; }
            } else if (guest_call(ctx, PSO3_CursorTarget_Matches, slot, id & 0xFF, type & 0xFF) != 0) {
                result = i; break;
            }
            slot += 4;
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8010D39C PSO3_SysInit_Table6ee8_Init (10 instructions). Fills the 0x12-word table at 0x804A6EE8 with -1.
 *  Leaves r3 = 0x48 (byte offset after the loop) like the original. */
void port_SysInit_Table6ee8_Init(CPUState* ctx) {
    const u32 table = NEG1_TABLE_6EE8;
    for (u32 i = 0; i < 0x12; i++) g_w32(ctx, table + i * 4, 0xFFFFFFFFu);
    ctx->gpr[3] = 0x12 * 4;
}

/** 80115774 PSO3_Card1_VerifyAndRead (41 instructions). Returns 0 with no save image, 1 when the CRC or the memory-card
 *  serial (8 bytes at image+0x110) does not match, else 7 or 5 depending on PSO3_SlotValidity_Check (0 -> 7, else 5). */
void port_Card1_VerifyAndRead(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 image = g_u32(ctx, SMALL_DATA(SD_SAVE_IMAGE));
    /* no save image -> 0; bad CRC or serial mismatch -> 1 */
    if (image == 0) { ctx->gpr[3] = 0; port_frame_leave(ctx, 0x10); return; }
    if (guest_call(ctx, PSO3_SaveImage_VerifyCRC, image) == 0) {
        ctx->gpr[3] = 1; port_frame_leave(ctx, 0x10); return;
    }
    guest_call(ctx, PSO3_MemCard_GetSerial, 1, sp + 8);                /* PSO3_MemCard_GetSerial(1, &serial) */
    const u32 saved = g_u32(ctx, SMALL_DATA(SD_SAVE_SERIAL_IMAGE));
    for (u32 i = 0; i < 8; i++) {
        if (g_u8(ctx, saved + SAVE_HDR_SERIAL + i) != g_u8(ctx, sp + 8 + i)) {
            ctx->gpr[3] = 1; port_frame_leave(ctx, 0x10); return;
        }
    }
    /* image is fine: 7 or 5 depending on the slot validity check */
    const u32 ok = guest_call(ctx, PSO3_SlotValidity_Check, g_u32(ctx, SMALL_DATA(SD_SAVE_IMAGE)));
    ctx->gpr[3] = ok == 0 ? 7 : 5;
    port_frame_leave(ctx, 0x10);
}

/** 8011B9E4 PSO3_Table_ContainsWord (15 instructions). Returns 1 when r3 appears in the -1 terminated word table at 0x803F02E4,
 *  else 0. Leaf function, no frame. */
void port_Table_ContainsWord(CPUState* ctx) {
    const u32 value = ctx->gpr[3];
    const u32 table = WORD_TABLE_F02E4;
    u32 offset = 0;
    ctx->gpr[5] = table;
    for (;;) {
        ctx->gpr[0] = g_u32(ctx, table + offset);
        if (ctx->gpr[0] == 0xFFFFFFFFu) { ctx->gpr[4] = offset; ctx->gpr[3] = 0; return; }
        offset += 4;
        ctx->gpr[4] = offset;
        if (value == ctx->gpr[0]) { ctx->gpr[3] = 1; return; }
    }
}

/** 8019BC68 PSO3_TObjPathObj_CreateRandom3 (19 instructions). Allocates 0xD0 bytes and constructs a path object with
 *  PSO3_TObjPathObj_CreateRandom(obj, -0x5054(r13), arg); returns the object, or 0 when the allocation failed. */
void port_TObjPathObj_CreateRandom3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xD0);
    ctx->gpr[0] = obj;
    if (obj) {
        const u32 r4 = g_u32(ctx, G_WEIGHT_OWNER_PTR);
        obj = guest_call(ctx, PSO3_TObjPathObj_CreateRandom, obj, r4, self);
        ctx->gpr[0] = obj;
    }
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8019C3A0 PSO3_TObjPathObj_CreateRandom (89 instructions). Path-object constructor variant: base ctor, vtable, bin model entry
 *  and motions, clamped model index (self+0x84 limited to 0..2 into self+0xC8), a random start phase (self+0xA8) from the motion
 *  length, the sampled angles, and a random value (self+0xCC) converted with fctiwz. Returns self. */
void port_TObjPathObj_CreateRandom(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self;
    /* base ctor, vtable, bin model entry and motion */
    guest_call(ctx, PSO3_TObjPathObj_Ctor, self, arg4, arg5);
    g_w32(ctx, self + OBJ_VTABLE, PATHOBJ_RANDOM_VT);
    g_w32(ctx, self + PATHOBJ_ENTRY, guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, SMALL_DATA(SD_BINMODEL)), 0));
    g_w32(ctx, self + PATHOBJ_MOTION, guest_call(ctx, PSO3_BinModel_GetMotion, g_u32(ctx, SMALL_DATA(SD_BINMODEL)), 0));
    /* clamp the model index to 0..2 and fetch the motion of that entry */
    s32 index = g_s32(ctx, self + PATHOBJ_MODEL_INDEX);
    if (index < 0) index = 0;
    else if (index > 2) index = 2;
    g_w32(ctx, self + PATHOBJ_CLAMPED_INDEX, (u32)index);
    {
        const u32 entry = g_u32(ctx, SMALL_DATA(SD_BINMODEL_TABLE)) + g_u32(ctx, self + PATHOBJ_CLAMPED_INDEX) * 0x14;
        g_w32(ctx, self + PATHOBJ_MOTION_B, guest_call(ctx, PSO3_BinModel_GetMotion, g_u32(ctx, SMALL_DATA(SD_BINMODEL)), g_u32(ctx, entry)));
    }
    /* f32 0.0 into +0xA4 */
    set_fpr(ctx, 0, g_f32(ctx, F32_ZERO));
    write_f32(ctx, self + PATHOBJ_F_A4, ctx->fpr[0]);

    /* random phase = (random - bias) * k * (motion length - bias2) * k2 */
    u32 r = guest_call(ctx, SDK_rand);
    const u32 length = g_u32(ctx, g_u32(ctx, self + PATHOBJ_MOTION) + 4);
    g_w32(ctx, sp + 0xC, r ^ 0x80000000u);
    g_w32(ctx, sp + 8, 0x43300000u);
    ctx->fpr[1] = read_f64(ctx, BIAS_DBL_PATH_SIGNED);
    ctx->fpr[2] = read_f64(ctx, BIAS_DBL_PATH_UNSIGNED);
    ctx->fpr[0] = read_f64(ctx, sp + 8);
    g_w32(ctx, sp + 0x14, length);
    set_fpr(ctx, 4, (float)(ctx->fpr[0] - ctx->fpr[1]));
    set_fpr(ctx, 3, g_f32(ctx, PATH_RAND_SCALE));
    g_w32(ctx, sp + 0x10, 0x43300000u);
    set_fpr(ctx, 0, g_f32(ctx, F32_1_0_B));
    ctx->fpr[1] = read_f64(ctx, sp + 0x10);
    set_fpr(ctx, 3, (float)(ctx->fpr[3] * ctx->fpr[4]));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[2]));
    set_fpr(ctx, 0, (float)(ctx->fpr[1] - ctx->fpr[0]));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[3]));
    write_f32(ctx, self + PATHOBJ_PHASE, ctx->fpr[0]);
    guest_call(ctx, PSO3_NjMotion_SampleAndComputeAnglesB, self);

    /* f32 1000.0 into +0x90, then a random value mapped to 150 + 30 * (4 * rand01) and truncated by fctiwz */
    set_fpr(ctx, 0, g_f32(ctx, F32_1000_0));
    write_f32(ctx, self + PATHOBJ_F_90, ctx->fpr[0]);
    r = guest_call(ctx, SDK_rand);
    g_w32(ctx, sp + 0x1C, r ^ 0x80000000u);
    ctx->fpr[1] = read_f64(ctx, BIAS_DBL_PATH_SIGNED);
    g_w32(ctx, sp + 0x18, 0x43300000u);
    set_fpr(ctx, 3, g_f32(ctx, PATH_RAND_SCALE));
    ctx->fpr[0] = read_f64(ctx, sp + 0x18);
    set_fpr(ctx, 2, g_f32(ctx, F32_4_0));
    set_fpr(ctx, 4, (float)(ctx->fpr[0] - ctx->fpr[1]));
    set_fpr(ctx, 1, g_f32(ctx, F32_30_0));
    set_fpr(ctx, 0, g_f32(ctx, F32_150_0));
    set_fpr(ctx, 3, (float)(ctx->fpr[3] * ctx->fpr[4]));
    set_fpr(ctx, 2, (float)(ctx->fpr[2] * ctx->fpr[3]));
    fmadds_to_fpr(ctx, 0, 1, 2, 0);                                   /* fmadds f0 = f1 * f2 + f0 */
    u64 converted;
    if (ppc_fctiw(ctx, ctx->fpr[0], true, &converted)) {       /* fctiwz */
        union { u64 u; double d; } value = { converted }; ctx->fpr[0] = value.d;
    }
    union { double d; u64 u; } bits = { ctx->fpr[0] };
    g_w32(ctx, sp + 0x20, (u32)(bits.u >> 32)); g_w32(ctx, sp + 0x24, (u32)bits.u);
    g_w32(ctx, self + PATHOBJ_RANDOM_INT, (u32)bits.u);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 801A1AE4 PSO3_Slots2x1f0_Reset (28 instructions). Resets the trade state at small data -0x4D4E..-0x4D3C (byte 4, byte 0, five
 *  zero words), runs PSO3_Object_ProcessTwo on the two 0x1F0-byte slots at 0x804D4CE0 and then PSO3_ItemTrade_ResetAndMarkD. */
void port_Slots2x1f0_Reset(CPUState* ctx) {
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = 0;
    ctx->gpr[29] = 0;
    ctx->gpr[31] = TRADE_SLOTS;
    g_w8(ctx, SMALL_DATA(SD_TRADE_BYTE_A), 4);
    g_w8(ctx, SMALL_DATA(SD_TRADE_BYTE_B), 0);
    g_w32(ctx, SMALL_DATA(SD_TRADE_WORD_A), 0);
    g_w32(ctx, SMALL_DATA(SD_TRADE_WORD_B), 0);
    g_w32(ctx, SMALL_DATA(SD_TRADE_WORD_C), 0);
    g_w32(ctx, SMALL_DATA(SD_TRADE_WORD_D), 0);
    g_w32(ctx, SMALL_DATA(SD_TRADE_WORD_E), 0);
    /* process both 0x1F0-byte slots */
    do {
        ctx->gpr[3] = ctx->gpr[31] + ctx->gpr[30];
        guest_call(ctx, PSO3_Object_ProcessTwo, ctx->gpr[3]);
        ctx->gpr[29]++;
        ctx->gpr[30] += SLOT_BYTES_1F0;
    } while ((s32)ctx->gpr[29] < 2);
    guest_call(ctx, PSO3_ItemTrade_ResetAndMarkD);                              /* PSO3_ItemTrade_ResetAndMarkD (r3 = ProcessTwo's result) */
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801AE918 PSO3_TAdChrSelBSlotGC_IsSlotCharValid (17 instructions). r4 = save slot index; returns 1 when the slot is
 *  used and its record word at +8 equals 1, else 0. */
void port_TAdChrSelBSlotGC_IsSlotCharValid(CPUState* ctx) {
    const u32 slotIndex = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 rec = guest_call(ctx, PSO3_SaveSlot_IsUsed_Thunk, slotIndex);
    ctx->gpr[3] = rec ? (g_u32(ctx, rec + 8) == 1 ? 1 : 0) : 0;
    port_frame_leave(ctx, 0x10);
}

/** 801DF2A4 PSO3_Array20_RemoveValue (14 instructions). Zeroes the first of the 32 words at array+0x1C equal to value
 *  (r4). Leaf; r3 is advanced by the matching byte offset like the original (unchanged when nothing matches). */
void port_Array20_RemoveValue(CPUState* ctx) {
    const u32 array = ctx->gpr[3], value = ctx->gpr[4];
    for (u32 off = 0; off < 0x80; off += 4) {
        if (g_u32(ctx, array + off + ARRAY20_VALUES) == value) {
            g_w32(ctx, array + off + ARRAY20_VALUES, 0);
            ctx->gpr[3] = array + off;
            return;
        }
    }
}

/** 8022E800 PSO3_ByteSwap16At2And16Alt18_Send (13 instructions). Byte-swaps the packet fields, then sends it. */
void port_ByteSwap16At2And16Alt18_Send(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16At2And16Alt18, self);
    guest_call(ctx, PSO3_Packet_Send, self);                     /* PSO3_Packet_Send (network send) */
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022E8EC PSO3_ByteSwap16At2And16Alt36 (17 instructions). Byte-swaps a packet header (16 bit at +2), the halfwords at +0x10 and
 *  +0x12, and calls the no-op stub for +0x14. */
void port_ByteSwap16At2And16Alt36(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 0x10);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 0x12);
    guest_call(ctx, PSO3_Stub_Nop_Z, self + 0x14);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022E970 PSO3_ByteSwap16At2And16Alt11_Send (13 instructions). Byte-swaps the packet's 16-bit fields, then sends it. */
void port_ByteSwap16At2And16Alt11_Send(CPUState* ctx) {
    const u32 packet = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = packet;
    guest_call(ctx, PSO3_ByteSwap16At2And16Alt11, packet);
    guest_call(ctx, PSO3_Packet_Send, packet); /* network send */
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802395A4 PSO3_History_Shift15AndPush (13 instructions). Two parallel s16 histories at +0x88 and +0xA8 of the
 *  object: shifts both up by one slot (15 moves, from the end), then stores arg4 / arg5 into slot 0. */
void port_History_Shift15AndPush(CPUState* ctx) {
    const u32 self = ctx->gpr[3], val1 = ctx->gpr[4], val2 = ctx->gpr[5];
    u32 off = 0x1E;
    for (int n = 0; n < 15; n++) {
        const u32 p = self + off;
        off -= 2;
        g_w16(ctx, p + HISTORY_A, (u32)g_s16(ctx, p + 0x86));
        g_w16(ctx, p + HISTORY_B, (u32)g_s16(ctx, p + 0xA6));
    }
    g_w16(ctx, self + HISTORY_A, val1);
    g_w16(ctx, self + HISTORY_B, val2);
}

/** 8023B030 PSO3_Plan_ComputeActionCost_Thunk (12 instructions). Calls Plan_ComputeActionCost(ctx->+0x1ED4->+0x1B44, r4,
 *  0, 0) and returns its result. r4 passes through. */
void port_Plan_ComputeActionCost_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 inner = g_u32(ctx, g_u32(ctx, self + SERVER_PLAN) + SERVER_COND_CTX);
    guest_call(ctx, PSO3_Plan_ComputeActionCost, inner, arg4, 0, 0);
    port_frame_leave(ctx, 0x10);
}

/** 8023B060 PSO3_Session_TryPayCost (45 instructions). Computes the action cost (arg r4 = action); if the matching pool (+0x4C or +0x4E, chosen by the plan's cost pool 2 / 1) holds enough, optionally (arg r5) spends it. Returns 1 when affordable else 0. */
void port_Session_TryPayCost(CPUState* ctx) {
    const u32 self = ctx->gpr[3], action = ctx->gpr[4], spend = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[28] = self; ctx->gpr[29] = action; ctx->gpr[30] = spend;
    /* what the action costs, and which pool pays for it */
    const u32 cost = guest_call(ctx, PSO3_Plan_ComputeActionCost_Thunk, self, action, spend);
    ctx->gpr[31] = cost;
    const u32 plan = g_u32(ctx, self + SERVER_PLAN);
    const u32 pool = guest_call(ctx, PSO3_Plan_GetCostPool, g_u32(ctx, plan + SERVER_COND_CTX), action, plan);
    /* affordable when the pool holds at least the cost; spend it when asked to */
    u32 result = 0;
    if ((s32)pool == COST_POOL_2) {
        if (g_s16(ctx, self + SESSION_POOL_2) >= (s32)cost) {
            if (spend != 0) guest_call(ctx, PSO3_Session_SpendPool2_8023B5A8, self, cost);
            result = 1;
        }
    } else if ((s32)pool >= COST_POOL_1 && (s32)pool < COST_POOL_2) {
        if (g_s16(ctx, self + SESSION_POOL_1) >= (s32)cost) {
            if (spend != 0) guest_call(ctx, PSO3_Session_SpendPool1_8023B598, self, cost);
            result = 1;
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8023EAAC PSO3_Player_SyncSessionAndSendEvent (117 instructions). r3 = battle context, r4 = action context (card ids at
 *  +0x50, 16-bit entries ended by -1). Finds the first card whose record has a positive byte at +0x46, resolves its
 *  player index and session, checks that a teammate session has at least as large a pool, copies the action context into
 *  the player's slot (0x1C10 + 100 * index), marks it and sends the event packet. Returns 1 on success, 0 when no card
 *  found, -1 when no teammate qualified; error codes -0x67 / -0x66 go to +0x90 of the object at +0x1B44.
 *  Host-side effects: Battle_SendEventPacket (network packet). */
void port_Player_SyncSessionAndSendEvent(CPUState* ctx) {
    const u32 self = ctx->gpr[3], act = ctx->gpr[4];
    u32 saved[12];                                                      /* r20..r31 */
    for (int i = 0; i < 12; i++) saved[i] = ctx->gpr[20 + i];
    const u32 sp = port_frame_enter(ctx, 0x50);
    ctx->gpr[26] = self;
    ctx->gpr[27] = act;
    u32 found = 0, rec = 0, pool = 0, playerIdx = 0xFFFFFFFFu, session = 0, cardId = 0xFFFFFFFFu, off = 0;
    u32 result = 0;
    ctx->gpr[23] = 0; ctx->gpr[31] = 0; ctx->gpr[30] = 0; ctx->gpr[29] = 0xFFFFFFFFu;
    ctx->gpr[22] = 0; ctx->gpr[28] = 0xFFFFFFFFu; ctx->gpr[25] = 0;
    /* find the first action card whose record needs a positive amount */
    for (;;) {
        const s32 id = g_s16(ctx, act + off + ACTION_CARDS);
        if (id == -1) break;
        rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved_8023FB58, self, (u32)id);
        ctx->gpr[31] = rec;
        if (rec != 0) {
            const s32 count = g_s8(ctx, rec + CARDREC_COST);
            if (count > 0) {
                pool = (u32)count;
                ctx->gpr[30] = pool;
                const u32 slotBase = act + off;
                ctx->gpr[24] = slotBase;
                const u32 handle = (u32)g_s16(ctx, slotBase + ACTION_CARDS);
                found = 1;
                ctx->gpr[23] = 1;
                playerIdx = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, handle);
                ctx->gpr[29] = playerIdx;
                session = guest_call(ctx, PSO3_Ctx_GetPlayerSession_80240D4C, self, (u32)(s32)(s16)playerIdx);
                cardId = (u32)g_s16(ctx, slotBase + ACTION_CARDS);
                ctx->gpr[28] = cardId;
                ctx->gpr[22] = session;
                break;
            }
        }
        off += 2;
        ctx->gpr[25] = off;
    }
    /* check the session and a teammate, then copy the action in and send the event */
    do {
        if (!found) { result = 0; break; }
        if (session == 0) {
            const u32 obj = g_u32(ctx, self + SERVER_COND_CTX);
            g_w32(ctx, obj + COND_ERROR, (u32)ERR_NO_SESSION);
            result = 0;
            break;
        }
        const s32 me = (s32)(s16)playerIdx;
        ctx->gpr[24] = (u32)me;
        u32 teammate = 0;
        ctx->gpr[23] = 0;
        for (s32 other = 0; other < 4; other++) {
            ctx->gpr[21] = (u32)other;
            if (other == me) continue;
            const u32 otherSession = guest_call(ctx, PSO3_Ctx_GetPlayerSession_80240D4C, self, (u32)other); /* GetPlayerSession */
            ctx->gpr[20] = otherSession;
            if (otherSession == 0) continue;
            const u32 otherTeam = guest_call(ctx, PSO3_Session_GetTeamIndex_80239FEC, otherSession);
            ctx->gpr[25] = otherTeam;
            const u32 myTeam = guest_call(ctx, PSO3_Session_GetTeamIndex_80239FEC, session);
            if ((s32)myTeam != (s32)otherTeam) continue;
            const u32 otherPool = guest_call(ctx, PSO3_Session_GetPool2_8023CBA8, otherSession);
            if ((s32)otherPool < (s32)pool) continue;
            teammate = 1;
            ctx->gpr[23] = 1;
        }
        if (!teammate) {
            const u32 obj = g_u32(ctx, self + SERVER_COND_CTX);
            g_w32(ctx, obj + COND_ERROR, (u32)ERR_NO_TEAMMATE);
            result = 0xFFFFFFFFu;
            break;
        }
        const u32 meU = (u32)me;
        guest_call(ctx, PSO3_ActionCtx_Copy_801E23B4, self + meU * ACTION_COPY_SIZE + SERVER_PLAYER_ACTIONS, act);
        g_w8(ctx, self + meU + SERVER_ACTION_VALID, 1);
        for (u32 k = 0; k < 4; k++) g_w8(ctx, self + meU * 4 + SERVER_ACTION_CLEAR + k, 0);
        guest_call(ctx, PSO3_GetGlobalByte6CCC_Thunk8, sp + 8);
        g_w8(ctx, sp + 0x10, playerIdx);
        g_w8(ctx, sp + 0x11, g_u8(ctx, rec + CARDREC_COST));
        g_w16(ctx, sp + 0x12, cardId);
        guest_call(ctx, PSO3_ByteSwap16At2And16Alt42, sp + 8);
        guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, self, sp + 8);                     /* PSO3_Battle_SendEventPacket (network) */
        result = 1;
    } while (0);
    ctx->gpr[3] = result;
    for (int i = 0; i < 12; i++) ctx->gpr[20 + i] = saved[i];
    port_frame_leave(ctx, 0x50);
}

/** 80240F44 PSO3_Player_TryCommitAction (114 instructions). Validates a player action (arg r4 = player slot 0-3, arg r5 = action record) and commits it: stores an error code at session+0x90 and returns 0 on failure, 1 on success; marks the source / target cards (flags 0x400 / 0x800) and publishes their tables. */
void port_Player_TryCommitAction(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], act = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self; ctx->gpr[30] = act;
    u32 result = 0;
    /* validate the player slot (0..3) and that the player exists */
    const s32 slotIndex = (s32)(s16)arg4;
    if (slotIndex < 0 || slotIndex >= 4) {
        g_w32(ctx, g_u32(ctx, self + SERVER_COND_CTX) + COND_ERROR, (u32)ERR_NO_ACTION);
        goto leave;
    }
    const u32 player = g_u32(ctx, self + (u32)(slotIndex << 2) + SERVER_SESSIONS);
    ctx->gpr[31] = player;
    if (player == 0) {
        g_w32(ctx, g_u32(ctx, self + SERVER_COND_CTX) + COND_ERROR, (u32)ERR_NO_PLAYER);
        goto leave;
    }
    {
        const s32 palette = g_s16(ctx, act + ACTION_CARDS);
        if (palette != -1) g_w16(ctx, act + 6, (u32)palette);
        else if (g_s16(ctx, act + 6) != -1) g_w16(ctx, act + ACTION_CARDS, (u32)g_s16(ctx, act + 6));
    }
    if (guest_call(ctx, PSO3_Play_CheckLegalAndAffordable, g_u32(ctx, self + SERVER_COND_CTX), act) == 0) goto leave;
    {
        const s32 sync = (s32)guest_call(ctx, PSO3_Player_SyncSessionAndSendEvent, self, act);
        if (sync == 1) { result = 1; goto leave; }
        if (sync == -1) goto leave;
    }
    {
        const s32 count = g_s32(ctx, self + SERVER_ACTION_COUNT);
        if (count >= ACTION_LOG_MAX) {
            g_w32(ctx, g_u32(ctx, self + SERVER_COND_CTX) + COND_ERROR, (u32)ERR_LOG_FULL);
            goto leave;
        }
        g_w32(ctx, self + SERVER_ACTION_COUNT, (u32)(count + 1));
        guest_call(ctx, PSO3_ActionCtx_Copy_801E23B4, self + (u32)(count * ACTION_COPY_SIZE + SERVER_ACTION_LOG), act);
    }
    /* commit, then flag the source and target cards and publish their card tables */
    guest_call(ctx, PSO3_Player_CommitAction, player, act);
    {
        u32 handle = guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport_Thunk, self, (u32)g_s16(ctx, act + ACTION_SOURCE), 1);
        u32 card = guest_call(ctx, PSO3_Ctx_GetCardByHandle_8023FC50, self, handle);
        if (card != 0) {
            g_w32(ctx, card + CARD_FLAGS, g_u32(ctx, card + CARD_FLAGS) | CARDFLAG_ACTED_SOURCE);
            const u32 session = guest_call(ctx, PSO3_Card_GetSession_802364D0, card);
            if (session != 0) guest_call(ctx, PSO3_Player_PublishCardTable, session, 0);
        }
        handle = guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport_Thunk, self, (u32)g_s16(ctx, act + ACTION_FIELD_62), 2);
        card = guest_call(ctx, PSO3_Ctx_GetCardByHandle_8023FC50, self, handle);
        if (card != 0) {
            card = guest_call(ctx, PSO3_Ctx_GetCardByHandle_8023FC50, self, (u32)g_s16(ctx, act + 8));
            if (card != 0) {
                g_w32(ctx, card + CARD_FLAGS, g_u32(ctx, card + CARD_FLAGS) | CARDFLAG_ACTED_TARGET);
                const u32 session = guest_call(ctx, PSO3_Card_GetSession_802364D0, card);
                guest_call(ctx, PSO3_Player_PublishCardTable, session, 0);
            }
        }
    }
    result = 1;
leave:
    ctx->gpr[3] = result;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* Battle fields (named in readability round 3). */
enum {
    COMMITPKT_ARG = 0x10,   /* s16 argument of Player_TryCommitAction, echoed in the event packet */
    COMMITPKT_CTX = 0x14,   /* action context block committed and re-sent */
};

/** 802416B0 PSO3_Battle_CommitActionAndSend (63 instructions). Battle controller (r3) commits a received action record (r4) when
 *  the local side may control: validates the controller state (byte +0x38 == 3 and word +0x2C == 4, else error -0x5D), tries
 *  PSO3_Player_TryCommitAction and sends the action event packet (sp+0x18), then always sends the status packet (sp+8, type
 *  0x1E) with the result code from +0x1B44 -> +0x90.
 *  Host effects: two PSO3_Battle_SendEventPacket calls (network send). */
void port_Battle_CommitActionAndSend(CPUState* ctx) {
    const u32 self = ctx->gpr[3], action = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0xA0);
    ctx->gpr[29] = self;
    ctx->gpr[30] = action;
    if (guest_call(ctx, PSO3_Battle_CanLocalControl, self, action) == 0) {
        ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
        port_frame_leave(ctx, 0xA0);
        return;
    }
    /* controller must be in the right state (byte +0x38 == 3, word +0x2C == 4) */
    u32 error = 0;
    if (g_u8(ctx, self + CTRL_STATE) != 3) error = (u32)ERR_BAD_STATE;
    if (g_u32(ctx, self + BATTLE_PHASE) != 4) error = (u32)ERR_BAD_STATE;
    ctx->gpr[31] = error;
    guest_call(ctx, PSO3_ByteSwap16At2And16Alt18, action);
    if (error == 0) {
        const u32 session = g_u32(ctx, self + SERVER_COND_CTX);
        g_w32(ctx, session + COND_ERROR, 0);
        if (guest_call(ctx, PSO3_Player_TryCommitAction, self, (u32)g_s16(ctx, action + COMMITPKT_ARG), action + COMMITPKT_CTX) != 0) {
            guest_call(ctx, PSO3_ActionCtx_PrepareExecWithGlobal, sp + 0x18);
            g_w16(ctx, sp + 0x20, (u32)g_s16(ctx, action + COMMITPKT_ARG));
            guest_call(ctx, PSO3_ActionCtx_Copy_801E23B4, sp + 0x24, action + COMMITPKT_CTX);
            guest_call(ctx, PSO3_ByteSwap16At2And16Alt16, sp + 0x18);
            guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, self, sp + 0x18);
        }
    } else {
        g_w32(ctx, g_u32(ctx, self + SERVER_COND_CTX) + COND_ERROR, error);
    }
    guest_call(ctx, PSO3_BattleMsg1E_Init, sp + 8);
    g_w32(ctx, sp + 0x10, g_u32(ctx, action + 8));
    g_w8(ctx, sp + 0x14, g_u32(ctx, g_u32(ctx, self + SERVER_COND_CTX) + COND_ERROR));
    guest_call(ctx, PSO3_Pkt_ByteSwapHdr16_32, sp + 8);
    guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, self, sp + 8);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0xA0);
}

/** 80264088 PSO3_fabsf_ThunkF_Thunk (34 instructions). Scans the object pointer array at arg3 (count at +0x120)
 *  for the first non-null entry whose signed half-word (0x80267BCC) equals (s16)arg4, and tail-returns
 *  PSO3_fabsf_ThunkF(entry, arg5, arg6) (0x8026520C); returns 0 when none matches. */
void port_fabsf_ThunkF_Thunk(CPUState* ctx) {
    const u32 arr = ctx->gpr[3], key = (u32)(s32)(s16)ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[26] = arr; ctx->gpr[27] = arg5; ctx->gpr[28] = arg6; ctx->gpr[30] = key;
    u32 idx = 0, off = 0;
    ctx->gpr[29] = 0; ctx->gpr[31] = 0;
    u32 result = 0;
    /* scan the entries for the first object whose key matches */
    for (;;) {
        if ((s32)idx >= g_s32(ctx, arr + PTRARRAY_COUNT)) { result = 0; break; }
        const u32 obj = g_u32(ctx, arr + off);
        if (obj) {
            const u32 half = guest_call(ctx, PSO3_Object_GetSignedHalf1cC, obj);
            if (key == (u32)(s32)(s16)half) {
                result = guest_call(ctx, PSO3_fabsf_ThunkF, g_u32(ctx, arr + off), arg5, arg6);
                break;
            }
        }
        idx++; off += 4;
        ctx->gpr[29] = idx; ctx->gpr[31] = off;
    }
    ctx->gpr[3] = result;
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80265690 PSO3_fabsf_ThunkFViaThunk (14 instructions). If the object's kind word at +0x38 is 0x18, tail-calls the helper
 *  on the sub-object at +0x120 (r4..r6 and f1 pass through); otherwise returns 0. */
void port_fabsf_ThunkFViaThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    if (g_u32(ctx, self + 0x38) == 0x18) guest_call(ctx, PSO3_fabsf_ThunkF_Thunk, self + 0x120, arg4, arg5, arg6);
    else ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}

/** 8026B224 PSO3_SysFreeAndFree (23 instructions). Destructor-style helper: if self is non-null, frees the buffer
 *  pointer at self+8 (0x8002C674, only when non-null) and clears it, then frees self (0x8002C634) when (s16)arg4 > 0.
 *  Returns self. */
void port_SysFreeAndFree(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self; ctx->gpr[31] = flags;
    /* free the buffer at +8 (clearing the pointer), then self when (s16)flags > 0 */
    if (self) {
        const u32 buf = g_u32(ctx, self + 8);
        if (buf) {
            guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, buf);
            g_w32(ctx, self + 8, 0);
        }
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80272F2C PSO3_Ctx_GetTeammateSC (43 instructions). Looks up the player index of card handle arg4 (0x80230910);
 *  if that player has a record at self+0x2C+4*idx, searches the other three slots for one with the same word at
 *  +0x78+4*slot as the player's and a non-null record, returning that record's s16 at +0. Otherwise -1. */
void port_Ctx_GetTeammateSC(CPUState* ctx) {
    const u32 self = ctx->gpr[3], handle = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const s32 idx = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, handle);
    s32 result = -1;
    /* a teammate is another slot with the same team word and a non-null record */
    if (idx != -1 && g_u32(ctx, self + SERVER_PLAYER_RECS + ((u32)idx << 2)) != 0) {
        const u32 mine = g_u32(ctx, self + SERVER_TEAMIDS + ((u32)idx << 2));
        for (s32 slot = 0; slot < 4; slot++) {
            if (slot == idx) continue;
            const u32 base = self + ((u32)slot << 2);
            if (g_u32(ctx, base + SERVER_TEAMIDS) != mine) continue;
            const u32 rec = g_u32(ctx, base + SERVER_PLAYER_RECS);
            if (rec == 0) continue;
            result = g_s16(ctx, rec);
            break;
        }
    }
    ctx->gpr[3] = (u32)result;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802730F8 PSO3_Play_CheckLegalAndAffordable (83 instructions). Validates a planned play (arg4 = play record) for
 *  the context arg3: on failure stores an error code at ctx+0x90 and returns 0 (-0x78 null play, -0x72 no player
 *  state, -0x70 player flag 0x80 set, -0x80 cost too high / not legal, -0x5F unknown cost pool); returns 1 when the
 *  play is legal and affordable. Cost pool 2 checks the cost against s8 +2 of the player state and runs
 *  PSO3_Battle_ValidateAttack, pool 1 checks s8 +3 and runs PSO3_Action_CheckLegal. */
void port_Play_CheckLegalAndAffordable(CPUState* ctx) {
    const u32 self = ctx->gpr[3], play = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[28] = self; ctx->gpr[29] = play;
    u32 ret;
    if (play == 0) {
        g_w32(ctx, self + COND_ERROR, (u32)ERR_NO_ACTION);
        ret = 0;
    } else {
        const u32 state = guest_call(ctx, PSO3_Battle_GetPlayerState1C_802730CC, self, (u32)g_s16(ctx, play));
        ctx->gpr[30] = state;
        if (state == 0) {
            g_w32(ctx, self + COND_ERROR, (u32)ERR_NO_PLAYER);
            ret = 0;
        } else if (g_u32(ctx, state + PLAYERSTATE_FLAGS) & PLAYERSTATE_FLAG_BLOCKED) {
            g_w32(ctx, self + COND_ERROR, (u32)ERR_PLAYER_BLOCKED);
            ret = 0;
        } else {
            /* cost against the pool amount of the player state, then the rule check of that pool */
            const u32 cost = guest_call(ctx, PSO3_Plan_ComputeActionCost, self, play, 0, 0);
            ctx->gpr[31] = cost;
            const s32 pool = (s32)guest_call(ctx, PSO3_Plan_GetCostPool, self, play);
            if (pool == COST_POOL_2) {
                if ((s32)cost > g_s8(ctx, state + PLAYERSTATE_AFFORD_2)) {
                    g_w32(ctx, self + COND_ERROR, (u32)ERR_COST_TOO_HIGH);
                    ret = 0;
                } else {
                    ret = guest_call(ctx, PSO3_Battle_ValidateAttack, self, play) != 0;
                }
            } else if (pool == COST_POOL_1) {
                if ((s32)cost > g_s8(ctx, state + PLAYERSTATE_AFFORD_1)) {
                    g_w32(ctx, self + COND_ERROR, (u32)ERR_COST_TOO_HIGH);
                    ret = 0;
                } else if (guest_call(ctx, PSO3_Action_CheckLegal, self, play) != 0) {
                    ret = 1;
                } else {
                    g_w32(ctx, self + COND_ERROR, (u32)ERR_COST_TOO_HIGH);
                    ret = 0;
                }
            } else {
                g_w32(ctx, self + COND_ERROR, (u32)ERR_BAD_COST_POOL);
                ret = 0;
            }
        }
    }
    ctx->gpr[3] = ret;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80290594 FUN_80290594 (11 instructions). Clears four words at 0x804F2520..0x804F252C. Leaf, returns r3 = 16. */
void port_h122_80290594(CPUState* ctx) {
    u32 offset = 0;
    ctx->gpr[6] = 0;
    ctx->gpr[5] = WORDS_F2510;
    ctx->gpr[0] = 4;
    for (unsigned i = 0; i < 4; i++) {
        ctx->gpr[4] = ctx->gpr[5] + offset;
        offset += 4;
        g_w32(ctx, ctx->gpr[4] + 0x10, 0);
    }
    ctx->gpr[3] = offset;
}

/** 802B6F34 PSO3_TEntryTable_Dtor (27 instructions). r3 = this (may be null), r4 = delete flags. Resets the vtable to
 *  0x804807A8 and clears the four words at +0x20..+0x2C, runs the TObject destructor, and frees the memory when the
 *  flags (signed 16-bit) are positive. Returns this. */
void port_TEntryTable_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    /* reset vtable and the four words at +0x20..+0x2C, run the TObject dtor, free when flags > 0 */
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, ENTRYTABLE_RESET_VT);
        g_w32(ctx, self + ENTRYTABLE_WORDS, 0);
        g_w32(ctx, self + 0x24, 0);
        g_w32(ctx, self + 0x28, 0);
        g_w32(ctx, self + 0x2C, 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802B708C PSO3_TEntryTable_HasEntryById (8 instructions). Thunk: calls PSO3_TMapListLoader_IsDownloadDone_Thunk2 with
 *  the caller's registers unchanged and returns its result. */
void port_TEntryTable_HasEntryById(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_TMapListLoader_IsDownloadDone_Thunk2, a3, a4);
    port_frame_leave(ctx, 0x10);
}

/** 802D15D0 PSO3_TTimerDeleteD_Dtor (22 instructions). Destructor: when self is non-null, sets the vtable word at
 *  +0x18 to 0x80481488, runs PSO3_TObject_Dtor(self, 0) and frees self when (s16)arg4 > 0. Returns self. */
void port_TTimerDeleteD_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self; ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, TIMER_DELETE_D_VT);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802D16B0 PSO3_Object_CreateWithVec3WithAlloc (23 instructions). Allocates a 0x30-byte object and, if the allocation worked, builds it with Object_CreateWithVec3 (owner = the global from Global_GetEither, three args passed through). Returns the constructor's result, or 0 when the allocation failed. */
void port_Object_CreateWithVec3WithAlloc(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[28] = a3; ctx->gpr[29] = a4; ctx->gpr[30] = a5;
    const u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x30);
    ctx->gpr[31] = obj;
    if (obj != 0) {
        const u32 owner = guest_call(ctx, PSO3_Global_GetEither);
        guest_call(ctx, PSO3_Object_CreateWithVec3, obj, owner, a3, a4, a5);
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802F1BBC PSO3_TAITalkCtx_Ctor (70 instructions). Constructs the AI talk context: base ctor, vtable 0x804860F0, clears
 *  two 4-word tables (+0x70, +0x80), resets the 4 talk profiles, then creates the helper object at +0x90 and calls its
 *  vtable method +0x10 with a seed (the card-battle global, or a random value scaled to unsigned). Returns self. */
void port_TAITalkCtx_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, AITALK_VT);
    guest_call(ctx, PSO3_Object_Clear50, self + 0x1C);
    for (u32 i = 0; i < 4; i++) {
        g_w32(ctx, self + TALK_TABLE_A + i * 4, 0);
        g_w32(ctx, self + TALK_TABLE_B + i * 4, 0);
    }
    for (u32 p = 0; p < 4; p++) {
        ctx->gpr[30] = p;
        guest_call(ctx, PSO3_AITalk_SetProfile, self, (u32)(s32)(s16)p, 0, 0xFFFFFFFFu);   /* PSO3_AITalk_SetProfile(self, p, 0, -1) */
    }
    /* seed for the helper: the card-battle global, else a random value scaled to unsigned */
    u32 seed;
    if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0) {
        seed = g_u32(ctx, SMALL_DATA(SD_CARDBATTLE_SEED));
        ctx->gpr[3] = seed;
    } else {
        const u32 rnd = guest_call(ctx, SDK_rand);
        g_w32(ctx, sp + 0xC, rnd ^ 0x80000000u);
        g_w32(ctx, sp + 8, 0x43300000u);
        const double bias = read_f64(ctx, BIAS_DBL_TALK);
        set_fpr(ctx, 3, bias);
        set_fpr(ctx, 1, g_f32(ctx, TALK_RAND_SCALE));
        double f2 = read_f64(ctx, sp + 8);
        set_fpr(ctx, 0, g_f32(ctx, TALK_U32_SCALE));
        f2 = (float)(f2 - bias);
        set_fpr(ctx, 2, f2);
        set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[2]));
        set_fpr(ctx, 1, (float)(ctx->fpr[0] * ctx->fpr[1]));
        seed = guest_call(ctx, SDK___cvt_fp2unsigned);                /* __cvt_fp2unsigned(f1) */
    }
    ctx->gpr[30] = seed;
    /* create the helper object and call its vtable method +0x10 with the seed */
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, TALK_HELPER_SIZE);
    if (obj) obj = guest_call(ctx, PSO3_Vt8046ca58_Ctor, obj);
    g_w32(ctx, self + TALK_HELPER, obj);
    const u32 helper = g_u32(ctx, self + TALK_HELPER);
    const u32 method = g_u32(ctx, g_u32(ctx, helper) + 0x10);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, helper, seed);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802F6C58 FUN_802f6c58 (10 instructions). Clears four words at 0x804F6AE8..0x804F6AF4. Leaf, returns r3 = 16. */
void port_h122_802F6C58(CPUState* ctx) {
    u32 offset = 0;
    ctx->gpr[5] = 0;
    ctx->gpr[4] = WORDS_F6AE8;
    ctx->gpr[0] = 4;
    for (unsigned i = 0; i < 4; i++) {
        g_w32(ctx, ctx->gpr[4] + offset, 0);
        offset += 4;
    }
    ctx->gpr[3] = offset;
}
