/* Batch72 readable ports: memory pool, codecs, camera / orbit helpers, memory card reads, vector math (temp/audit_1108/b72) (pso_ep3_ports_batch72.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 3 */
/** helpers for group 3 */
static void q72_g3_wd(CPUState* c, u32 a, u64 v) { g_w32(c, a, (u32)(v >> 32)); g_w32(c, a + 4, (u32)v); }   /* stfd of raw bits */
static u64 q72_g3_fctiwz(CPUState* c, double prev, double v) {   /* fctiwz: raw bits of the FPR after the op */
    union { double d; u64 u; } x; u64 res;
    x.d = prev;
    if (ppc_fctiw(c, v, true, &res)) x.u = res;
    return x.u;
}

/* Memory pool (PSO3_MemPool_*): the pool object keeps the head of its sorted free list; each free node is a small record. */
enum {
    POOL_FREE_LIST = 0x2C,      /* pool + 0x2C: pointer to the free-list head link */
    POOLNODE_NEXT  = 0x00,      /* next free node */
    POOLNODE_PREV  = 0x04,      /* link that points back at this node */
    POOLNODE_ADDR  = 0x08,      /* start address of the free block */
    POOLNODE_SIZE  = 0x0C       /* size of the free block in bytes (multiple of 32) */
};
#define POOL_ALIGN_MASK 0x1Fu   /* allocations round up to 32 bytes */

/* View-parameter block built on the stack by TCameraCtrl_SetViewParams_Thunk (screen-sized values). */
enum {
    STK_VIEW_CENTER_X = 0x10,   /* f32 320.0 */
    STK_VIEW_CENTER_Y = 0x14,   /* f32 240.0 */
    STK_VIEW_WIDTH    = 0x30,   /* f32 640.0 */
    STK_VIEW_HEIGHT   = 0x34,   /* f32 480.0 */
    STK_VIEW_ORIGIN_X = 0x38,   /* f32 0.0 */
    STK_VIEW_ORIGIN_Y = 0x3C,   /* f32 0.0 */
    STK_VIEW_20       = 0x40,   /* f32 20.0 */
    STK_VIEW_15       = 0x44,   /* f32 15.0 */
    STK_VIEW_ONE      = 0x48,   /* f32 1.0 */
    STK_VIEW_085      = 0x4C    /* f32 0.85 */
};
#define VIEW_FLAGS_OFFSET 8                 /* flag word inside the view-parameter global */
#define VIEW_FLAG_DIRTY   0x400u            /* cleared before the view is rebuilt */
#define VIEW_GLOBAL       G_CAM_MODE_BLOCK       /* the view-parameter global */
#define VIEW_F32_0        (GUEST_R2 - 0x7E40)   /* f32 0.0 */
#define VIEW_F32_320      (GUEST_R2 - 0x7E30)   /* f32 320.0: half screen width */
#define VIEW_F32_240      (GUEST_R2 - 0x7E2C)   /* f32 240.0: half screen height */
#define VIEW_F32_640      (GUEST_R2 - 0x7E38)   /* f32 640.0: screen width */
#define VIEW_F32_480      (GUEST_R2 - 0x7E34)   /* f32 480.0: screen height */
#define VIEW_F32_20       (GUEST_R2 - 0x7E20)   /* f32 20.0 */
#define VIEW_F32_15       (GUEST_R2 - 0x7E1C)   /* f32 15.0 */
#define VIEW_F32_1        (GUEST_R2 - 0x7E3C)   /* f32 1.0 */
#define VIEW_F32_085      (GUEST_R2 - 0x7E18)   /* f32 0.85 */

/* Ray-test set (PSO3_Math_AbsFloat): the object holds a point list, the result record collects the best hit. */
enum {
    RAYSET_COUNT    = 0x00,     /* number of points */
    RAYSET_ORIGIN_X = 0x0C,     /* vec3 added to every point */
    RAYSET_ORIGIN_Y = 0x10,
    RAYSET_ORIGIN_Z = 0x14,
    RAYSET_POINTS   = 0x18,     /* pointer to the vec3 point array */
    RAYHIT_FLAG     = 0x00,     /* result: 1 when a hit was found */
    RAYHIT_TRIS     = 0x04,     /* result: pointer to the triangle records */
    RAYHIT_INDEX    = 0x08,     /* result: index of the best hit (-1 none) */
    RAYHIT_BEST     = 0x0C      /* result: best |distance| so far */
};
#define RAYSET_POINT_STRIDE 0xC             /* one vec3 */
#define RAYSET_TRI_STRIDE   0x1C            /* one triangle record */
#define RAY_F32_M1 (GUEST_R2 - 0x7CD4)      /* f32 -1.0: initial best distance */

/* Object-list radius query (PSO3_GetGlobal58B8ViaThunk2). */
/* File cache entry (PSO3_FileCache_Register). */
enum {
    FILECACHE_NAME_PTR = 0x00,  /* points at the name field */
    FILECACHE_ARG_A    = 0x1C,
    FILECACHE_ARG_B    = 0x20,
    FILECACHE_NAME     = 0x28,  /* 16 chars + NUL */
    FILECACHE_SIZE     = 0x3C   /* allocation size of the entry */
};

enum {
    LISTOBJ_X = 0x04,           /* position x */
    LISTOBJ_Z = 0x0C,           /* position z (compared with the query position + 8) */
    LISTOBJ_RADIUS = 0x10,      /* radius of the object */
    LISTOBJ_FLAGS = 0x14
};
#define LISTOBJ_FLAG_SKIP 0x40000000u       /* bit 30: object ignored by the query */
#define LISTQ_MAX_RESULTS 0xF               /* the loop stops when the 15th match is counted (14 stored) */

/* ---- Phase 3 names (pass 2): field offsets of the objects handled below ---- */
enum {
    OBJ_VTABLE = 0x18,          /* every TObject: pointer to its vtable */
    /* TNameTagAura */
    NTAURA_PLAYER_SLOT = 0x5C,  /* player slot the aura belongs to */
    PLAYER_AURA_ATTACH = 0x2FC, /* player + 0x2FC: attach point for the title-aura particle */
    /* TObjWaitEntryHairMoveSim */
    HAIR_ID_BYTE   = 0x88D,     /* id byte matched against the table key */
    HAIR_BLOCK_FLG = 0x88E,     /* byte: bits 1 and 3 (0x0A) disable the lookup */
    HAIR_SHORT_B   = 0x89A,
    HAIR_SHORT_A   = 0x89C,
    HAIR_ROW_SIZE  = 0x10,      /* one hair table row */
    /* TObjBgmColCtrl */
    BGMCTRL_TIMER = 0x1C,
    /* TOptionsPage */
    OPTPAGE_CHILD_C = 0x2C, OPTPAGE_CHILD_B = 0x28, OPTPAGE_CHILD_A = 0x24,
    /* TPlyOnCountOver / player */
    PLYCOUNT_FLAGS = 0x0C,
    PLAYER_MAG     = 0x5B0,     /* player + 0x5B0: equipped mag item */
    /* Sub6x42 / Sub6x40 packet (built at sp + 8) and player fields */
    STK_SUB_PKT       = 8,
    STK_SUB_SLOT      = 0xA,    /* u16 player slot in the packet */
    STK_SUB_POS_X     = 0xC,    /* f32 */
    STK_SUB_POS_Z     = 0x10,   /* f32 */
    STK_SUB_ARG       = 0x14,   /* u32 handed to Object_Set0E (6x40 only) */
    PLAYER_POS_X      = 0x3F4,
    PLAYER_POS_Z      = 0x3FC,
    PLAYER_OBJ_5EC    = 0x5EC,
    PLAYER_ACTION_MASK_BIT = 0x1E,
    /* TwoBufferObj users */
    TWOBUF_PTR = 0x14,
    /* TWindowMainMenu */
    MAINMENU_CHILD = 0x30, MAINMENU_FLAGS = 0x58, MAINMENU_SLOT = 0x60,
    /* TWindowRoom / TWindowTimer: Vec2 rect pos */
    WINROOM_RECT_X = 0x34, WINROOM_RECT_W = 0x3C,
    WINTIMER_FLAGS = 0x64,
    /* Battle player records */
    BATREC_SIZE = 0x46C,
    /* TOrbitPosition */
    ORBIT_POS_Y = 0x3C, ORBIT_POS_X = 0x40, ORBIT_POS_Z = 0x44,
    ORBIT_CENTER_X = 0x4C, ORBIT_RADIUS = 0x6C, ORBIT_ANGLE_A = 0x70, ORBIT_ANGLE_B = 0x74,
    /* TObjCMHairMenu */
    HAIRMENU_VISUAL = 0x1C, HAIRMENU_COSTUME_VAL = 0x28, HAIRMENU_ONE = 0x30, HAIRMENU_F32 = 0x34,
    /* TObjCMAssignMenu paging */
    ASSIGN_SELECTED = 0x28, ASSIGN_COUNT = 0x2C, ASSIGN_TOTAL = 0x30,
    ASSIGN_PAGE_SIZE = 0x44, ASSIGN_PAGE = 0x48, ASSIGN_PAGES = 0x4C, ASSIGN_PAGE_ENTRIES = 0x50, ASSIGN_CURSOR = 0x54,
    /* input edge state block at 0x804D4C38 */
    EDGE_CURRENT = 0xC, EDGE_LAST = 4, EDGE_REPEAT = 8, EDGE_PRESSED = 0x14,
    /* TEffIndirectCtrl */
    EFFIND_BUF = 0x28, EFFIND_TEX = 0x2C,
    /* AnimScript manager (G_GAME_ANIM_SCRIPT_MGR) and its records (same names as render/misc.c) */
    ANIMMGR_COUNT = 8, ANIMMGR_RECORDS = 0x10, ANIMREC_SIZE = 0x34, ANIMREC_LIST_A = 0x20, ANIMREC_LIST_B = 0x24,
    ANIMREC_COUNT_A = 0x28, ANIMREC_COUNT_B = 0x2C, ANIMITEM_A_SIZE = 0x10, ANIMITEM_A_FLAGS = 0xC, ANIMITEM_A_OBJECT = 4,
    ANIMITEM_B_SIZE = 0x20, ANIMITEM_B_FLAGS = 0x1C, ANIMITEM_B_OBJECT = 0x14,
    TOBJ_FLAGS = 0x1C, INPUTMENU_AE_A = 0x20,   /* TObject flag word; TInputMenu: the four AE child objects from +0x20 */
    /* TObjPathObj (projectile B) */
    PATH_MODE_IN = 0x84, PROJ_TABLE_ROW = 0xD8, PROJ_JITTER_COUNTDOWN = 0xDC,
    PROJ_FADE_VALUE = 0x9C, PROJ_PATH_POS = 0xB4, PROJ_LATERAL = 0xB8,
    /* TAdTimeSetGC */
    ADTIME_STATE = 0x1C, ADTIME_MEMCARD = 0x44, ADTIME_TIMER = 0x64,
    /* TAdPlyStatusGC / TAdxStreamHolder */
    ADPLY_CHILD = 0x6C, ADX_HANDLE = 0x1C
};

/* ---- Phase 3 names (pass 3) ---- */
/* Small-data globals (offsets from r13). */
enum {
    SD_CARD_CHANNEL     = -0x53E4,  /* memory-card channel / control block passed to the card calls */
    SD_CARD_WORK_BUF    = -0x53D4,  /* pointer to the card work buffer the file is read into */
    SD_CARD_BUSY        = -0x5ECC,  /* flag: 1 while a card read is in progress */
    SD_LIVE_SYSTEM_DATA = -0x5404,  /* the live system-file data the card copy is compared with */
    SD_MESH_PTR_BUF     = -0x4BD8,  /* write cursor of the global record-pointer buffer (8 bytes per record) */
    SD_MESH_PAIR_BUF    = -0x4BD4,  /* write cursor of the global short-pair buffer */
    SD_TABLE_SRC_A      = -0x4A4C,  /* first global source table */
    SD_TABLE_SRC_B      = -0x4A48,  /* second global source table */
    SD_TBINMODEL        = -0x3A78   /* global TBinModel pointer */
};
/* Memory-card system file. */
#define CARD_SYSFILE_SIZE        0x12C   /* bytes of system data copied out of the card buffer */
#define CARD_SYSFILE_OFFSET      0x2048  /* where the system data sits inside the card file buffer */
#define CARD_CLOSE_TRIES         0x96    /* frames to wait for the card close (150) */
#define CARD_ERR_NAME            ((u32)-1)   /* result: name mismatch */
#define CARD_ERR_CRC             ((u32)-2)   /* result: CRC mismatch */
#define CARD_ERR_ALLOC           ((u32)-3)   /* result: allocation failed */
/* Byte-swap block (Alt14). */
enum {
    SWAP_HALF_0 = 2, SWAP_HALF_1 = 6, SWAP_HALF_2 = 8,   /* halfwords swapped */
    SWAP_WORD_FIRST = 0x0C, SWAP_WORD_LAST = 0x38        /* words swapped, step 4 */
};
/* Transform record (SetTransform_ApplyToPointAndAngle): +4 position xyz, +0x10 angles xyz. */
enum {
    XF_POS_X = 0x04, XF_POS_Y = 0x08, XF_POS_Z = 0x0C,
    XF_ANGLE_X = 0x10, XF_ANGLE_Y = 0x14, XF_ANGLE_Z = 0x18,
    ANGVEC_Y = 4, ANGVEC_Z = 8                 /* second / third angle of the destination vector */
};
/* IndexedMesh: object lists and 16-byte records. */
enum {
    MESH_RECORDS = 0x00,        /* pointer to the 16-byte record array */
    MESH_LIST_A  = 0x08,        /* first sub list */
    MESH_LIST_B  = 0x0C,        /* second sub list */
    MESHREC_TYPE = 0x00,        /* u8 record type (0xFF ends the array) */
    MESHREC_COUNT = 0x02,       /* u16 number of short pairs */
    MESHREC_PAIRS = 0x08,       /* pointer to the short pairs */
    MESHREC_SIZE = 0x10
};
#define MESHREC_END      0xFF
#define MESH_PTR_ENTRY   8      /* record pointer + pair-buffer cursor */
/* UIObject children / flags. */
enum {
    UIOBJ_FLAGS = 0x3C,
    UIOBJ_CHILD_4C = 0x4C, UIOBJ_CHILD_1C = 0x1C, UIOBJ_CHILD_24 = 0x24, UIOBJ_CHILD_20 = 0x20
};
#define UIOBJ_FLAG_BIT2 4u
/* Table_InitFromGlobals: the table at 0x8046A9C8. */
#define TABLE_BASE G_TABLE_BASE
enum {
    TABLE_SLOTS = 16,           /* halfword slots, all set to TABLE_EMPTY */
    TABLE_SRC_A_PTR = 0x20, TABLE_SRC_B_PTR = 0x24,   /* the two source table pointers */
    TABLE_SRC_A_FIRST = 0x28, TABLE_SRC_B_FIRST = 0x2C, /* first word of each source */
    TABLE_COUNT = 0x30,         /* shared entry count */
    SRCTAB_COUNT = 4            /* source table: entry count at +4 */
};
#define TABLE_EMPTY 0xFFFFu
/* Vec2 segment helpers: x at +0, y at +4; the int->double conversion trick uses stack temporaries. */
enum {
    VEC2_Y = 4,
    STK_CVT_A_HI = 0x08, STK_CVT_A_LO = 0x0C,      /* 0x43300000 : (int ^ 0x80000000) read back as a double */
    STK_CVT_B_HI = 0x10, STK_CVT_B_LO = 0x14       /* the same conversion repeated */
};
#define CVT_HI_WORD      0x43300000u   /* high word of the 2^52 double used to convert an int */
#define CVT_SIGN_FLIP    0x80000000u   /* flips the sign bit of an int before the conversion */
#define INT2DBL_BIAS     G_MAGIC_DOUBLE_CONST   /* f64 4503601774854144.0 (0x4330000080000000): 2^52 + 2^31 */
#define VEC2_F32_0       (GUEST_R2 - 0x3FB0)   /* f32 0.0 */
/* MoveAndCopyVec3. */
enum { VEC3_SIZE = 0xC, STK_VEC3_COPY = 8 };
/* Rand_SelectValueAlt. */
enum {
    RAND_TRIES = 0x88,          /* retries before giving up */
    STK_RAND_CVT_HI = 0x08, STK_RAND_CVT_LO = 0x0C,   /* int -> double conversion temporaries */
    STK_RAND_FCTIWZ = 0x10, STK_RAND_INT = 0x14,      /* fctiwz result (64 bits) and its low word */
    STK_SAVE_F29 = 0x30, STK_SAVE_F30 = 0x40, STK_SAVE_F31 = 0x50
};
#define RAND_INT2DBL_BIAS G_CVT_BIAS_F64_ECC0           /* f64 4503601774854144.0: same 2^52 + 2^31 bias */
#define RAND_F32_SCALE    (GUEST_R2 - 0x3A14)   /* f32 3.0517578125e-05 (2^-15): rand() to 0..1 */
#define RAND_F32_136      (GUEST_R2 - 0x3A18)   /* f32 136.0: range of the scaled value */
/* Counter_TickAndWrap: s16 fields. */
enum {
    CTR_SCROLL = 0x00,          /* first visible index */
    CTR_CURRENT = 0x02,         /* current index (incremented here) */
    CTR_LIMIT = 0x04,           /* number of entries */
    CTR_FIELD_6 = 0x06,         /* visible rows */
    CTR_FIELD_8 = 0x08,         /* rows kept below the cursor */
    CTR_FLAGS = 0x0A            /* bit 0: wrap to the start */
};
#define CTR_FLAG_WRAP 1
/* Codec_DecodeXor7fDelta. */
#define CODEC_XOR_KEY 0x7Fu
#define CODEC_MAX_LEN 0x20
/* TwoBufferObj_ReleaseAndDtor2: table of two TwoBufferObj pointers. */
#define TWOBUF_TABLE G_CITYMOJI_MESH_TABLE
enum { TWOBUF_TABLE_SLOTS = 2 };

/** 8001A3AC PSO3_Aram_WriteSync (40 instructions). Flushes a buffer, posts an ARQ request and pumps frames until the done flag clears. */
void port_Aram_WriteSync(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[30] = arg5;
    ctx->gpr[28] = arg3;
    ctx->gpr[29] = arg4;
    if (arg5 == 0 && arg4 == 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 len = (arg6 + 0x1F) & 0xFFFFFFE0u;
        ctx->gpr[31] = len;
        g_w32(ctx, G_ARAM_REQUEST_BUSY, 1);
        guest_call(ctx, SDK_DCFlushRange, arg4, len);
        guest_call(ctx, SDK_ARQPostRequest, sp + 8, arg3, 0, 1, arg4, arg5, len,
                   PSO3_Global_Clear5e20 /* lis -0x7ffe; addi -0x5860 */);       /* ARQPostRequest */
        while (g_u32(ctx, G_ARAM_REQUEST_BUSY) != 0) guest_call(ctx, PSO3_Frame_UpdateAndRender);
        ctx->gpr[3] = 1;
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 8001A5CC PSO3_MemPool_AllocBySize (52 instructions). Walks the pool's free list for a node of at least the 32-byte-rounded size; exact fit is unlinked and returned, larger node is split via FindFreeNode; 0 if none. */
void port_MemPool_AllocBySize(CPUState* ctx) {
    const u32 pool = ctx->gpr[3], size = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = pool;
    /* round the request up to 32 bytes */
    const u32 need = (size + POOL_ALIGN_MASK) & 0xFFFFFFE0u;
    ctx->gpr[31] = need;
    /* start at the free-list head */
    u32 prev = g_u32(ctx, pool + POOL_FREE_LIST);
    u32 node = g_u32(ctx, prev);
    u32 result = 0;
    ctx->gpr[4] = prev;
    while (node != 0) {
        ctx->gpr[30] = node;
        const u32 nodeSize = g_u32(ctx, node + POOLNODE_SIZE);
        if (nodeSize >= need) {
            if (nodeSize == need) {
                g_w32(ctx, prev, g_u32(ctx, node));
                const u32 nxt = g_u32(ctx, node);
                ctx->gpr[3] = nxt;
                if (nxt != 0) g_w32(ctx, nxt + POOLNODE_PREV, prev);
                g_w32(ctx, node, 0);
                g_w32(ctx, node + POOLNODE_PREV, 0);
                result = node;
                break;
            }
            const u32 fresh = guest_call(ctx, PSO3_List_FindFreeNode, pool);
            if (fresh != 0) {
                g_w32(ctx, fresh, 0);
                g_w32(ctx, fresh + POOLNODE_PREV, 0);
                g_w32(ctx, fresh + POOLNODE_ADDR, g_u32(ctx, node + POOLNODE_ADDR));
                g_w32(ctx, fresh + POOLNODE_SIZE, need);
                g_w32(ctx, node + POOLNODE_ADDR, g_u32(ctx, node + POOLNODE_ADDR) + need);
                g_w32(ctx, node + POOLNODE_SIZE, g_u32(ctx, node + POOLNODE_SIZE) - need);
                result = fresh;
                break;
            }
        }
        prev = node;
        ctx->gpr[4] = prev;
        node = g_u32(ctx, prev);
    }
    ctx->gpr[3] = result;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8001EB88 PSO3_TCameraCtrl_SetViewParams_Thunk (35 instructions). Clears flag 0x400 in a global, builds a view-parameter block on the stack and calls SetViewParams. */
void port_TCameraCtrl_SetViewParams_Thunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x50);
    const u32 base = VIEW_GLOBAL; /* lis -0x7fb7; addi 0x65a8 */
    const u32 flags = g_u32(ctx, base + VIEW_FLAGS_OFFSET);
    if (flags & VIEW_FLAG_DIRTY) g_w32(ctx, base + VIEW_FLAGS_OFFSET, flags & ~VIEW_FLAG_DIRTY);
    /* load the screen-sized constants into f0..f8 */
    set_fpr(ctx, 4, g_f32(ctx, VIEW_F32_0));
    set_fpr(ctx, 8, g_f32(ctx, VIEW_F32_320));
    set_fpr(ctx, 7, g_f32(ctx, VIEW_F32_240));
    set_fpr(ctx, 6, g_f32(ctx, VIEW_F32_640));
    set_fpr(ctx, 5, g_f32(ctx, VIEW_F32_480));
    set_fpr(ctx, 3, g_f32(ctx, VIEW_F32_20));
    set_fpr(ctx, 2, g_f32(ctx, VIEW_F32_15));
    set_fpr(ctx, 1, g_f32(ctx, VIEW_F32_1));
    set_fpr(ctx, 0, g_f32(ctx, VIEW_F32_085));
    /* fill the view-parameter block, then hand it to SetViewParams */
    write_f32(ctx, sp + STK_VIEW_CENTER_X, ctx->fpr[8]);
    write_f32(ctx, sp + STK_VIEW_CENTER_Y, ctx->fpr[7]);
    write_f32(ctx, sp + STK_VIEW_WIDTH, ctx->fpr[6]);
    write_f32(ctx, sp + STK_VIEW_HEIGHT, ctx->fpr[5]);
    write_f32(ctx, sp + STK_VIEW_ORIGIN_X, ctx->fpr[4]);
    write_f32(ctx, sp + STK_VIEW_ORIGIN_Y, ctx->fpr[4]);
    write_f32(ctx, sp + STK_VIEW_20, ctx->fpr[3]);
    write_f32(ctx, sp + STK_VIEW_15, ctx->fpr[2]);
    write_f32(ctx, sp + STK_VIEW_ONE, ctx->fpr[1]);
    write_f32(ctx, sp + STK_VIEW_085, ctx->fpr[0]);
    guest_call(ctx, PSO3_TCameraCtrl_SetViewParams, sp + 8, base);
    port_frame_leave(ctx, 0x50);
}

/** 800278CC PSO3_Math_AbsFloat (65 instructions). Tests each of the object's points against a ray/triangle helper and keeps the hit whose |dot| distance term is larger than the stored best; returns the hit flag. */
void port_Math_AbsFloat(CPUState* ctx) {
    const u32 self = ctx->gpr[3], out = ctx->gpr[4];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[26] = self;
    ctx->gpr[27] = out;
    set_fpr(ctx, 0, g_f32(ctx, RAY_F32_M1));
    u32 idx = 0;
    ctx->gpr[31] = 0;
    /* reset the result: no hit, index -1, best distance -1.0 */
    g_w32(ctx, out + RAYHIT_FLAG, 0);
    g_w32(ctx, out + RAYHIT_INDEX, 0xFFFFFFFFu);
    write_f32(ctx, out + RAYHIT_BEST, ctx->fpr[0]);
    u32 pts = g_u32(ctx, self + RAYSET_POINTS);
    u32 tri = g_u32(ctx, out + RAYHIT_TRIS);
    const s32 count = (s32)g_u32(ctx, self + RAYSET_COUNT);
    ctx->gpr[29] = pts; ctx->gpr[28] = tri; ctx->gpr[30] = (u32)count;
    /* test every point (shifted by the origin) against the triangle; keep the largest |distance| hit */
    while ((s32)idx < count) {
        set_fpr(ctx, 1, g_f32(ctx, self + RAYSET_ORIGIN_X));
        set_fpr(ctx, 0, g_f32(ctx, pts));
        set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
        write_f32(ctx, sp + 8, ctx->fpr[0]);
        set_fpr(ctx, 1, g_f32(ctx, self + RAYSET_ORIGIN_Y));
        set_fpr(ctx, 0, g_f32(ctx, pts + 4));
        set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
        write_f32(ctx, sp + 0xC, ctx->fpr[0]);
        set_fpr(ctx, 1, g_f32(ctx, self + RAYSET_ORIGIN_Z));
        set_fpr(ctx, 0, g_f32(ctx, pts + 8));
        set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
        write_f32(ctx, sp + 0x10, ctx->fpr[0]);
        ctx->gpr[31] = idx;
        if (guest_call(ctx, PSO3_Collision_RayTriangleFromVec3Alt, self + RAYSET_ORIGIN_X, sp + 8, g_u32(ctx, self + 8), tri) != 0) {
            set_fpr(ctx, 1, g_f32(ctx, sp + 0x10));
            set_fpr(ctx, 0, g_f32(ctx, tri + 8));
            set_fpr(ctx, 3, g_f32(ctx, sp + 8));
            set_fpr(ctx, 2, g_f32(ctx, tri + 0));
            set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[0]));
            set_fpr(ctx, 0, g_f32(ctx, tri + 0x14));
            set_fpr(ctx, 3, (float)(ctx->fpr[3] - ctx->fpr[2]));
            set_fpr(ctx, 2, g_f32(ctx, tri + 0xC));
            set_fpr(ctx, 0, (float)(ctx->fpr[1] * ctx->fpr[0]));
            fmadds_to_fpr(ctx, 1, 3, 2, 0);
            guest_call(ctx, PSO3_fabsf_80013FE8);                               /* fabsf */
            set_fpr(ctx, 0, g_f32(ctx, out + RAYHIT_BEST));
            if (ctx->fpr[0] < ctx->fpr[1]) {                            /* fcmpo; bge skips otherwise */
                g_w32(ctx, out + RAYHIT_FLAG, 1);
                write_f32(ctx, out + RAYHIT_BEST, ctx->fpr[1]);
                g_w32(ctx, out + RAYHIT_INDEX, idx);
            }
        }
        pts += RAYSET_POINT_STRIDE;
        tri += RAYSET_TRI_STRIDE;
        idx++;
        ctx->gpr[29] = pts; ctx->gpr[28] = tri;
    }
    ctx->gpr[3] = g_u32(ctx, out + RAYHIT_FLAG);
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 80027F28 PSO3_GetGlobal58B8ViaThunk2 (47 instructions). Collects up to 14 objects of the global list whose flag matches the mask, bit 30 clear and within radius of the position; zero-terminates the output; returns its first entry. */
void port_GetGlobal58B8ViaThunk2(CPUState* ctx) {
    const u32 pos = ctx->gpr[3], out0 = ctx->gpr[4], mask = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 out = out0;
    s32 count = 0;
    ctx->gpr[28] = pos;
    ctx->gpr[29] = out0;
    ctx->gpr[30] = mask;
    ctx->gpr[31] = 0;
    u32 list = guest_call(ctx, PSO3_GetGlobal58B8);
    list = guest_call(ctx, PSO3_Object_GetAt1c, list);
    for (;;) {
        const u32 obj = g_u32(ctx, list);
        list += 4;
        ctx->gpr[5] = obj;
        if (obj == 0) break;
        const u32 flags = g_u32(ctx, obj + LISTOBJ_FLAGS);
        /* skip objects whose flags do not match the mask or that are flagged ignored */
        if ((flags & mask) == 0) continue;
        if (flags & LISTOBJ_FLAG_SKIP) continue;
        /* squared distance (x, z) against radius squared */
        set_fpr(ctx, 1, g_f32(ctx, obj + LISTOBJ_Z));
        set_fpr(ctx, 0, g_f32(ctx, pos + 8));
        set_fpr(ctx, 2, g_f32(ctx, obj + LISTOBJ_RADIUS));
        set_fpr(ctx, 3, (float)(ctx->fpr[1] - ctx->fpr[0]));
        set_fpr(ctx, 1, g_f32(ctx, obj + LISTOBJ_X));
        set_fpr(ctx, 0, g_f32(ctx, pos + 0));
        set_fpr(ctx, 2, (float)(ctx->fpr[2] * ctx->fpr[2]));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[0]));
        set_fpr(ctx, 0, (float)(ctx->fpr[3] * ctx->fpr[3]));
        fmadds_to_fpr(ctx, 0, 1, 1, 0);
        if (!(ctx->fpr[0] < ctx->fpr[2] || ctx->fpr[0] == ctx->fpr[2])) continue;
        count++;
        ctx->gpr[31] = (u32)count;
        if (count >= LISTQ_MAX_RESULTS) break;
        g_w32(ctx, out, obj);
        out += 4;
    }
    g_w32(ctx, out, 0);
    ctx->gpr[3] = g_u32(ctx, out0);
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8002A4EC PSO3_LFG_EncryptBuffer (38 instructions). Copies the source into the destination, then scatters each 256-byte block through the byte permutation table at 0x804971B0. */
void port_LFG_EncryptBuffer(CPUState* ctx) {
    const u32 src = ctx->gpr[4], dst = ctx->gpr[5], len = ctx->gpr[6];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = src;
    ctx->gpr[30] = dst;
    ctx->gpr[31] = len;
    guest_call(ctx, SDK_memmove, dst, src, len);
    const u32 table = G_LFG_PERM_TABLE; /* lis -0x7fb7; addi 0x71b0 */
    /* each 256-byte block: dst[table[i]] = src[i] */
    const u32 blocks = len >> 8;
    u32 off = 0;
    for (u32 b = 0; b < blocks; b++) {
        for (u32 i = 0; i < 0x100; i++) {
            const u32 v = g_u8(ctx, src + off + i);
            const u32 idx = g_u8(ctx, table + i);
            g_w8(ctx, dst + off + idx, v);
        }
        off += 0x100;
    }
    ctx->gpr[3] = off;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8002C554 PSO3_Vec3_NormalizeOrZero (34 instructions). Normalises the vec3 at r3; if its squared length is 0 or the result is inf/nan, zeroes it; returns the length-like value in f1. */
void port_Vec3_NormalizeOrZero(CPUState* ctx) {
    const u32 vec = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const double oldf31 = ctx->fpr[31], oldps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[31] = vec;
    set_fpr(ctx, 31, g_f32(ctx, GUEST_R2 - 0x7CA4));
    guest_call(ctx, PSO3_Nj_Vec3_LengthSq_80387384, vec);
    const double zero = g_f32(ctx, GUEST_R2 - 0x7CA4);
    set_fpr(ctx, 0, zero);
    if (zero == ctx->fpr[1]) {
        write_f32(ctx, vec, zero);
        write_f32(ctx, vec + 4, zero);
        write_f32(ctx, vec + 8, zero);
    } else {
        guest_call(ctx, PSO3_Nj_Vec3_Normalize, vec);
        ctx->fpr[31] = ctx->ps1[31] = ctx->fpr[1];
        if (guest_call(ctx, PSO3_TCameraCtrl_IsInfOrNan) != 0) {
            const double z = g_f32(ctx, GUEST_R2 - 0x7CA4);
            set_fpr(ctx, 31, z);
            write_f32(ctx, vec, z);
            write_f32(ctx, vec + 4, z);
            write_f32(ctx, vec + 8, z);
        }
    }
    ctx->fpr[1] = ctx->ps1[1] = ctx->fpr[31];
    ctx->fpr[31] = oldf31;
    ctx->ps1[31] = oldps31;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8004D194 PSO3_FileCache_Register (34 instructions). Allocates a 0x3C object, stores the 16-char name and two args, applies relocations; returns the object. */
void port_FileCache_Register(CPUState* ctx) {
    const u32 name = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[28] = name; ctx->gpr[29] = arg4; ctx->gpr[30] = arg5;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, FILECACHE_SIZE);
    ctx->gpr[31] = obj;
    if (obj != 0) {
        obj = guest_call(ctx, PSO3_Object_CtorThunk17, obj, G_REL_FILE_LIST /* lis -0x7fb7; addi 0x789c */);
        ctx->gpr[31] = obj;
    }
    /* name field: 16 chars + NUL, copied then pointed to by the first word */
    guest_call(ctx, SDK_memset, obj + FILECACHE_NAME, 0, 0x11);
    guest_call(ctx, SDK_strncpy, obj + FILECACHE_NAME, name, 0x10);
    g_w32(ctx, obj + FILECACHE_NAME_PTR, obj + FILECACHE_NAME);
    g_w32(ctx, obj + FILECACHE_ARG_A, arg4);
    g_w32(ctx, obj + FILECACHE_ARG_B, arg5);
    guest_call(ctx, PSO3_RelFile_ApplyRelocations, obj);
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80052EF0 PSO3_TNameTagAura_UpdateTitleAura (54 instructions). Every 60th tick (phase 30) find the ':' in the player's turn-state string and spawn the matching title-aura particle for the name that follows. */
void port_TNameTagAura_UpdateTitleAura(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 old[6];   /* saved r26..r31 */
    for (unsigned i = 0; i < 6; i++) old[i] = ctx->gpr[26 + i];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[26] = self;
    const s32 tick = g_s32(ctx, G_GAME_FIGURE_TICK);
    const s32 phase = tick - (tick / 0x3C) * 0x3C;
    if (phase == 0x1E) {   /* half-way through each 60-tick period */
        ctx->gpr[3] = g_u32(ctx, self + NTAURA_PLAYER_SLOT);
        const u32 battle = guest_call(ctx, PSO3_PlayerBattleCtx_GetIfNotInBattle);
        ctx->gpr[29] = battle;
        if (battle != 0) {
            const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, self + NTAURA_PLAYER_SLOT));
            ctx->gpr[28] = player;
            if (player != 0) {
                u32 p = guest_call(ctx, PSO3_GetTurnStatePtr_Thunk, battle);
                ctx->gpr[27] = p;
                int found = 0;
                for (;;) {
                    const u32 ch = g_u8(ctx, p);
                    ctx->gpr[3] = ch;
                    if (ch == 0x3A)   /* ch == ':' */ { found = 1; break; }
                    if ((s8)ch == 0) break;
                    p++;
                    ctx->gpr[27] = p;
                }
                if (found) {
                    const u32 tblB = 0x803E97F8u;   /* lis -0x7fc1; addi -0x6808 */
                    const u32 tblA = 0x8043C0A0u;   /* lis -0x7fbc; addi -0x3f60 */
                    ctx->gpr[30] = tblB;
                    ctx->gpr[29] = tblA;
                    for (u32 i = 0; i < 4; i++) {
                        ctx->gpr[26] = i;
                        ctx->gpr[31] = i * 4;
                        const u32 name = g_u32(ctx, tblA + i * 4);
                        if ((s32)guest_call(ctx, SDK_strcmp, p + 1, name) == 0)
                            guest_call(ctx, PSO3_Particle_CreateWithArg, player + PLAYER_AURA_ATTACH, g_u32(ctx, tblB + i * 4), 0x40);
                    }
                }
            }
        }
    } else {
        ctx->gpr[3] = self;
    }
    for (unsigned i = 0; i < 6; i++) ctx->gpr[26 + i] = old[i];
    port_frame_leave(ctx, 0x20);
}

/** 80059DB4 PSO3_TObjWaitEntryHairMoveSim_HasHairEntry (41 instructions). Returns 1 when a hair table row matches the object's id byte and one of its short/byte fields. */
void port_TObjWaitEntryHairMoveSim_HasHairEntry(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if ((s8)g_u8(ctx, self + HAIR_BLOCK_FLG) & 0x0A) { ctx->gpr[3] = 0; return; }
    u32 row = G_HAIR_TABLE;      /* lis -0x7fbc; addi -0x2f18 */
    for (;;) {
        /* rows are sorted by key; a negative key ends the table */
        const s8 key = (s8)g_u8(ctx, row);
        if (key < 0) break;
        const s8 cur = (s8)g_u8(ctx, self + HAIR_ID_BYTE);
        if (key > cur) break;
        if (key == cur) {
            const s32 a = g_s16(ctx, self + HAIR_SHORT_A);
            if (a == (s8)g_u8(ctx, row + 1) || a == (s8)g_u8(ctx, row + 2) ||
                g_s16(ctx, self + HAIR_SHORT_B) == (s8)g_u8(ctx, row + 3)) {
                ctx->gpr[3] = 1;
                return;
            }
        }
        row += HAIR_ROW_SIZE;
    }
    ctx->gpr[3] = 0;
}

/* AreaLight fields (named in readability round 3). */
enum {
    ALIGHT_AREA = 0x28,   /* u32 area index, init 0xFFFF (none) */
    ALIGHT_DIR_Y = 0x4,   /* f32 direction Y */
    ALIGHT_DIR_Z = 0x8,   /* f32 direction Z */
    ALIGHT_DIR_W = 0xC,   /* f32 fourth direction component (pad) */
    ALIGHT_COLOR = 0x10,   /* f32 colour R (colour block starts here) */
    ALIGHT_COLOR_G = 0x14,   /* f32 colour G */
    ALIGHT_COLOR_B = 0x18,   /* f32 colour B */
    ALIGHT_AMBIENT = 0x20,   /* f32 ambient level */
    ALIGHT_COLOR_A = 0x1C,   /* f32 colour A */
    ALIGHT_FLAGS = 0x24,   /* u32 flags, init 0 */
};

/** 8008F3E8 PSO3_StaticInit_8045ab1c (50 instructions). Initialises two static tables of 0x2C-byte records (32 at 0x8049AB1C, 8 at 0x8049B09C): nine floats set to a constant, +0x28 = 0xFFFF, +0x24 = 0; then clears two small-data words. */
void port_StaticInit_8045ab1c(CPUState* ctx) {
    const double f0 = g_f32(ctx, GUEST_R2 - 0x6EA0);   /* f32 0.0 */
    u32 off = 0;
    for (int i = 0; i < 32; i++) {
        const u32 rec = G_GAME_AREA_LIGHTS_B /* lis -0x7fb6; addi -0x54e4 */ + off;
        off += 0x2C;
        g_w32(ctx, rec + ALIGHT_AREA, 0xFFFFu);
        write_f32(ctx, rec + 0x00, f0); write_f32(ctx, rec + ALIGHT_DIR_Y, f0); write_f32(ctx, rec + ALIGHT_DIR_Z, f0);
        write_f32(ctx, rec + ALIGHT_DIR_W, f0); write_f32(ctx, rec + ALIGHT_COLOR, f0); write_f32(ctx, rec + ALIGHT_COLOR_G, f0);
        write_f32(ctx, rec + ALIGHT_COLOR_B, f0); write_f32(ctx, rec + ALIGHT_AMBIENT, f0); write_f32(ctx, rec + ALIGHT_COLOR_A, f0);
        g_w32(ctx, rec + ALIGHT_FLAGS, 0);
    }
    g_w32(ctx, G_GAME_AREA_LIGHTS_B_COUNT, 0);
    off = 0;
    for (int i = 0; i < 8; i++) {
        const u32 rec = G_GAME_AREA_LIGHTS /* lis -0x7fb6; addi -0x4f64 */ + off;
        off += 0x2C;
        g_w32(ctx, rec + ALIGHT_AREA, 0xFFFFu);
        write_f32(ctx, rec + 0x00, f0); write_f32(ctx, rec + ALIGHT_DIR_Y, f0); write_f32(ctx, rec + ALIGHT_DIR_Z, f0);
        write_f32(ctx, rec + ALIGHT_DIR_W, f0); write_f32(ctx, rec + ALIGHT_COLOR, f0); write_f32(ctx, rec + ALIGHT_COLOR_G, f0);
        write_f32(ctx, rec + ALIGHT_COLOR_B, f0); write_f32(ctx, rec + ALIGHT_AMBIENT, f0); write_f32(ctx, rec + ALIGHT_COLOR_A, f0);
        g_w32(ctx, rec + ALIGHT_FLAGS, 0);
    }
    g_w32(ctx, G_GAME_AREA_LIGHT_COUNT, 0);
    set_fpr(ctx, 0, f0);
    ctx->gpr[3] = off;   /* 8 * 0x2C = 0x160 left in r3 by the loop counter */
}

/** 8009F874 PSO3_Vec3_ToAngles (39 instructions). From the vector at r3 computes two fixed-point angles: *r5 = -(atan2(x,y) * scale) and *r4 = atan2(z, sqrt(x*x+y*y)) * scale (truncated to int). */
void port_Vec3_ToAngles(CPUState* ctx) {
    const u32 vec = ctx->gpr[3], out4 = ctx->gpr[4], out5 = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    u64 bits;
    ctx->gpr[29] = vec; ctx->gpr[30] = out4; ctx->gpr[31] = out5;
    set_fpr(ctx, 1, g_f32(ctx, vec));
    set_fpr(ctx, 2, g_f32(ctx, vec + 4));
    guest_call(ctx, PSO3_atan2f_8001594C);
    ctx->gpr[3] = 0x803F0000u /* lis -0x7fc1 */;
    ctx->fpr[0] = read_f64(ctx, G_ANGLE_UNITS_PER_RAD /* lis -0x7fc1; lfd -0x4c80 */) * ctx->fpr[1];
    bits = q72_g3_fctiwz(ctx, ctx->fpr[0], ctx->fpr[0]);
    q72_g3_wd(ctx, sp + 8, bits);
    ctx->gpr[0] = (u32)(0u - g_u32(ctx, sp + 0xC));
    g_w32(ctx, out5, ctx->gpr[0]);
    {
        const double x = g_f32(ctx, vec), y = g_f32(ctx, vec + 4);
        set_fpr(ctx, 1, (float)(x * x));
        set_fpr(ctx, 0, (float)(y * y));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] + ctx->fpr[0]));
    }
    guest_call(ctx, PSO3_sqrtf_80015100);
    set_fpr(ctx, 2, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, vec + 8));
    guest_call(ctx, PSO3_atan2f_8001594C);
    ctx->gpr[3] = 0x803F0000u /* lis -0x7fc1 */;
    ctx->fpr[0] = read_f64(ctx, G_ANGLE_UNITS_PER_RAD /* lis -0x7fc1; lfd -0x4c80 */) * ctx->fpr[1];
    bits = q72_g3_fctiwz(ctx, ctx->fpr[0], ctx->fpr[0]);
    q72_g3_wd(ctx, sp + 0x10, bits);
    ctx->gpr[0] = g_u32(ctx, sp + 0x14);
    g_w32(ctx, out4, ctx->gpr[0]);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 800B755C PSO3_TObjBgmColCtrl_Update (51 instructions). Counts down a timer; when it expires and conditions hold, starts the seasonal lobby BGM. */
void port_TObjBgmColCtrl_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* count the timer down; nothing happens until it has expired */
    const s32 timer = g_s32(ctx, self + BGMCTRL_TIMER);
    g_w32(ctx, self + BGMCTRL_TIMER, (u32)(timer - 1));
    if (timer > 0) goto done;
    ctx->gpr[3] = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
    if ((s32)ctx->gpr[3] != 0xf) {
        ctx->gpr[3] = g_u32(ctx, G_GAME_HUD_SEAT);
        ctx->gpr[3] = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, ctx->gpr[3]);
        if (ctx->gpr[3] == 0) goto done;
    }
    ctx->gpr[3] = guest_call(ctx, PSO3_TObjBgmColCtrl_GetGlobal5520);
    if ((s32)ctx->gpr[3] != 0) goto done;
    ctx->gpr[3] = guest_call(ctx, PSO3_Mode_StubbedModeFlag);
    if ((s32)ctx->gpr[3] == 1) {
        ctx->gpr[3] = guest_call(ctx, PSO3_TObjBgmColCtrl_IsGlobal50D4Set);
        if ((s32)ctx->gpr[3] != 0) goto done;
        guest_call(ctx, PSO3_Lobby_PlaySeasonalBgm);
        goto done;
    }
    ctx->gpr[3] = g_u32(ctx, G_BGMCOL_CTRL_OBJ_8057C890);
    g_w32(ctx, G_BGMCOL_ZONE_ACTIVE, 0);
    if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_TObject_UpdateChildren_801347B0, ctx->gpr[3]);
    if ((s32)g_u32(ctx, G_BGMCOL_ZONE_ACTIVE) != 0) goto done;
    ctx->gpr[3] = guest_call(ctx, PSO3_TObjBgmColCtrl_IsGlobal50D4Set);
    if ((s32)ctx->gpr[3] == 0) guest_call(ctx, PSO3_Lobby_PlaySeasonalBgm);
    ctx->gpr[3] = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
    if ((s32)ctx->gpr[3] != 0xf) goto done;
    ctx->gpr[3] = g_u32(ctx, SMALL_DATA(-0x598c));
    if ((s32)ctx->gpr[3] == (s32)g_u32(ctx, G_LOBBY_BGM_SEASON)) goto done;
    guest_call(ctx, PSO3_Lobby_PlaySeasonalBgm);
done:
    port_frame_leave(ctx, 0x10);
}

/** 800C87A0 PSO3_TOptionsPage_Dtor (42 instructions). Sets the vtable, stops ADX, marks three child UI objects for deletion and clears them, runs the base dtor and frees when the delete flag is positive; returns self. */
void port_TOptionsPage_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, G_OPTION_SCENE_VTABLE); /* lis -0x7fbb; addi 0x6f8 */
        guest_call(ctx, PSO3_Adx_StopAll, self);
        u32 child = g_u32(ctx, self + OPTPAGE_CHILD_C);
        if (child != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child);
            g_w32(ctx, self + OPTPAGE_CHILD_C, 0);
        }
        child = g_u32(ctx, self + OPTPAGE_CHILD_B);
        if (child != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child);
            g_w32(ctx, self + OPTPAGE_CHILD_B, 0);
        }
        child = g_u32(ctx, self + OPTPAGE_CHILD_A);
        if (child != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child);
            g_w32(ctx, self + OPTPAGE_CHILD_A, 0);
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DD7B0 PSO3_TPlyOnCountOver_MoveSpeed_Compute (41 instructions). Scales the move speed f1 by player state factors, stores it via SetF8 and returns the (mag-scaled) speed. */
void port_TPlyOnCountOver_MoveSpeed_Compute(CPUState* ctx) {
    const u32 self = ctx->gpr[3], player = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double oldf31 = ctx->fpr[31], oldps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    double speed = ctx->fpr[1];
    ctx->fpr[31] = ctx->ps1[31] = speed;
    ctx->gpr[31] = player; ctx->gpr[30] = self;
    if (guest_call(ctx, PSO3_TObjPlayer_IsStoredOutsideAndFlagged, player) != 0) {
        speed = (float)(speed * (double)g_f32(ctx, GUEST_R2 - 0x6934 /* f32 0.5 */));
    } else if (guest_call(ctx, PSO3_Bits32_Test_8001968C, self + PLYCOUNT_FLAGS, 8) != 0) {
        speed = (float)(speed * (double)g_f32(ctx, GUEST_R2 - 0x6930 /* f32 0.75 */));
    }
    ctx->fpr[31] = ctx->ps1[31] = speed;
    set_fpr(ctx, 1, speed);
    guest_call(ctx, PSO3_TPlyOnCountOver_MoveSpeed_SetF8, self);
    if (guest_call(ctx, PSO3_TItemMag_TestBit1At4, player + PLAYER_MAG) != 0) {
        guest_call(ctx, PSO3_TItemMag_GetF8, player + PLAYER_MAG);
        speed = (float)(speed * ctx->fpr[1]);
        ctx->fpr[31] = ctx->ps1[31] = speed;
    }
    set_fpr(ctx, 1, speed);
    ctx->fpr[31] = oldf31;
    ctx->ps1[31] = oldps31;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800E7FC8 PSO3_Sub6x42_Run (41 instructions). Handles sub-command 0x42: builds/byte-swaps the packet in a stack buffer, and if it validates and the target player is active and allows action 0x1E, copies two floats into the player (+0x3F4, +0x3FC) and does action 4. */
void port_Sub6x42_Run(CPUState* ctx) {
    const u32 pkt_src = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = pkt_src;
    guest_call(ctx, PSO3_TNpcPlayer_InitSub42, sp + STK_SUB_PKT);
    guest_call(ctx, PSO3_TObjPlayer_CopySubHeaderRet_Thunk6, sp + STK_SUB_PKT, pkt_src);                  /* CopySubHeaderRet_Thunk6 */
    guest_call(ctx, PSO3_TNpcPlayer_ByteSwapSub42, sp + STK_SUB_PKT);                           /* ByteSwapSub42 */
    if (guest_call(ctx, PSO3_SubCmd_ValidateFieldObjTargetCameraA, sp + STK_SUB_PKT) != 0) {                /* ValidateFieldObjTargetCameraA */
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u16(ctx, sp + STK_SUB_SLOT));   /* GetBySlot */
        ctx->gpr[31] = player;
        if (player != 0 && guest_call(ctx, PSO3_TObjPlayer_IsActiveInCurrentMap, player) != 0 &&           /* IsActiveInCurrentMap */
            guest_call(ctx, PSO3_TObjPlayer_ActionMaskTest, player, PLAYER_ACTION_MASK_BIT) != 0) {                    /* ActionMaskTest */
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_SUB_POS_X));
            write_f32(ctx, player + PLAYER_POS_X, ctx->fpr[0]);
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_SUB_POS_Z));
            write_f32(ctx, player + PLAYER_POS_Z, ctx->fpr[0]);
            guest_call(ctx, PSO3_TObjPlayer_DoAction, player, 4, 0);             /* DoAction */
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800E888C PSO3_Sub6x40_Walk (44 instructions). Handles sub-command 0x40: like 6x42 but also calls Object_Set0E(player+0x5EC, packet+0x14) and does action 2. */
void port_Sub6x40_Walk(CPUState* ctx) {
    const u32 pkt_src = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = pkt_src;
    guest_call(ctx, PSO3_TNpcPlayer_InitSub40, sp + STK_SUB_PKT);
    guest_call(ctx, PSO3_TObjPlayer_CopySubHeaderRet_Thunk30, sp + STK_SUB_PKT, pkt_src);                  /* CopySubHeaderRet_Thunk30 */
    guest_call(ctx, PSO3_TNpcPlayer_ByteSwapSub40, sp + STK_SUB_PKT);                           /* ByteSwapSub40 */
    if (guest_call(ctx, PSO3_SubCmd_ValidateFieldObjTargetCameraB, sp + STK_SUB_PKT) != 0) {                /* ValidateFieldObjTargetCameraB */
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u16(ctx, sp + STK_SUB_SLOT));   /* GetBySlot */
        ctx->gpr[31] = player;
        if (player != 0 && guest_call(ctx, PSO3_TObjPlayer_IsActiveInCurrentMap, player) != 0 &&           /* IsActiveInCurrentMap */
            guest_call(ctx, PSO3_TObjPlayer_ActionMaskTest, player, PLAYER_ACTION_MASK_BIT) != 0) {                    /* ActionMaskTest */
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_SUB_POS_X));
            write_f32(ctx, player + PLAYER_POS_X, ctx->fpr[0]);
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_SUB_POS_Z));
            write_f32(ctx, player + PLAYER_POS_Z, ctx->fpr[0]);
            guest_call(ctx, PSO3_Object_Set0E, player + PLAYER_OBJ_5EC, g_u32(ctx, sp + STK_SUB_ARG));  /* Object_Set0E */
            guest_call(ctx, PSO3_TObjPlayer_DoAction, player, 2, 0);             /* DoAction */
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80114AD0 PSO3_MemCard_ReadSystemFileData (64 instructions). Reads the system file from the memory card into a temp buffer, waits for close, then compares it with the live data; returns the compare result (0 on failure). */
void port_MemCard_ReadSystemFileData(CPUState* ctx) {
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 name = G_STR_CARD_SYSTEM; /* lis -0x7fbb; addi 0x52e4 */
    u32 result = 0;
    ctx->gpr[31] = 0;
    /* Allocate a temp buffer for the file data. */
    const u32 buf = guest_call(ctx, PSO3_SysAlloc_8002C654, CARD_SYSFILE_SIZE);                /* SysAlloc */
    ctx->gpr[30] = buf;
    if (buf == 0) {
        ctx->gpr[3] = 0;
    } else if (guest_call(ctx, PSO3_MemCard_OpenByName, g_u32(ctx, SMALL_DATA(SD_CARD_CHANNEL)), name, 1) != 0) {
        guest_call(ctx, PSO3_SysFree_8002C634, buf);                              /* SysFree */
        ctx->gpr[3] = 0;
    } else {
        /* Mark the card busy, read the file and silence the rumble motors. */
        g_w32(ctx, SMALL_DATA(SD_CARD_BUSY), 1);
        result = guest_call(ctx, PSO3_MemCard_ReadFile, g_u32(ctx, SMALL_DATA(SD_CARD_CHANNEL)), name, g_u32(ctx, SMALL_DATA(SD_CARD_WORK_BUF)));
        ctx->gpr[31] = result;
        guest_call(ctx, PSO3_Pad_StopAllRumble);                                   /* StopAllRumble */
        if (result != 0) {
            g_w32(ctx, SMALL_DATA(SD_CARD_BUSY), 0);
            ctx->gpr[3] = 0;
        } else {
            s32 tries = CARD_CLOSE_TRIES;
            ctx->gpr[31] = (u32)tries;
            int failed = 0;
            /* Pump frames until the card close finishes (or the tries run out). */
            while (guest_call(ctx, PSO3_MemCard_FinishAndClose, g_u32(ctx, SMALL_DATA(SD_CARD_CHANNEL))) != 0) {   /* FinishAndClose */
                tries--;
                ctx->gpr[31] = (u32)tries;
                if (tries < 0) { failed = 1; break; }
                guest_call(ctx, PSO3_MemCard_DrawWaitFrame);                           /* DrawWaitFrame */
                guest_call(ctx, PSO3_Frame_End_800FC81C);                           /* Frame_End */
            }
            if (failed) {
                ctx->gpr[3] = 0;
            } else {
                /* Copy the system data out of the card buffer and compare it with the live data. */
                const u32 src = g_u32(ctx, SMALL_DATA(SD_CARD_WORK_BUF));
                g_w32(ctx, SMALL_DATA(SD_CARD_BUSY), 0);
                guest_call(ctx, SDK_memmove, buf, src + CARD_SYSFILE_OFFSET, CARD_SYSFILE_SIZE);
                result = guest_call(ctx, PSO3_Object_Compare118, buf, g_u32(ctx, SMALL_DATA(SD_LIVE_SYSTEM_DATA)));
                ctx->gpr[31] = result;
                guest_call(ctx, PSO3_SysFree_8002C634, buf);                      /* SysFree */
                ctx->gpr[3] = result;
            }
        }
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80114E68 PSO3_MemCard_ReadSystemFileChecked (63 instructions). Reads the system file from the memory card, verifies name and CRC; returns 0, -1 (name), -2 (crc) or -3 (alloc failed). */
void port_MemCard_ReadSystemFileChecked(CPUState* ctx) {
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    u32 result = 0;
    ctx->gpr[30] = 0;
    /* Allocate a buffer for the system data. */
    u32 buf = guest_call(ctx, PSO3_SysAlloc_8002C654, CARD_SYSFILE_SIZE);
    ctx->gpr[31] = buf;
    if (buf == 0) {
        ctx->gpr[3] = CARD_ERR_ALLOC;
    } else {
        const u32 name = G_STR_CARD_SYSTEM; /* lis -0x7fbb; addi 0x52e4 */
        if (guest_call(ctx, PSO3_MemCard_OpenByName, g_u32(ctx, SMALL_DATA(SD_CARD_CHANNEL)), name, 1) == 0) {
            /* Read the file, then wait for the card close. */
            g_w32(ctx, SMALL_DATA(SD_CARD_BUSY), 1);
            guest_call(ctx, PSO3_MemCard_ReadFile, g_u32(ctx, SMALL_DATA(SD_CARD_CHANNEL)), name, g_u32(ctx, SMALL_DATA(SD_CARD_WORK_BUF)));
            guest_call(ctx, PSO3_Pad_StopAllRumble);
            while (guest_call(ctx, PSO3_MemCard_FinishAndClose, g_u32(ctx, SMALL_DATA(SD_CARD_CHANNEL))) != 0) {
                guest_call(ctx, PSO3_MemCard_DrawWaitFrame);
                guest_call(ctx, PSO3_Frame_End_800FC81C);
            }
            const u32 src = g_u32(ctx, SMALL_DATA(SD_CARD_WORK_BUF)) + CARD_SYSFILE_OFFSET;
            g_w32(ctx, SMALL_DATA(SD_CARD_BUSY), 0);
            guest_call(ctx, SDK_memmove, buf, src, CARD_SYSFILE_SIZE);
            /* The first word holds the stored CRC: check the name, then recompute the CRC with that word zeroed. */
            const u32 savedCrc = g_u32(ctx, buf);
            ctx->gpr[29] = savedCrc;
            if (guest_call(ctx, PSO3_Object_Compare118, buf, g_u32(ctx, SMALL_DATA(SD_LIVE_SYSTEM_DATA))) == 0) {
                result = CARD_ERR_NAME;
                ctx->gpr[30] = result;
            }
            g_w32(ctx, buf, 0);
            if (guest_call(ctx, PSO3_CRC32, buf, CARD_SYSFILE_SIZE) != savedCrc) {
                result = CARD_ERR_CRC;
                ctx->gpr[30] = result;
            }
        }
        guest_call(ctx, PSO3_SysFree_8002C634, buf);
        ctx->gpr[3] = result;
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8011E588 PSO3_TwoBufferObj_Destroy (65 instructions). Walks the global table (0x...-0x5394(r13)); for entries flagged 0x20 destroys the TwoBufferObj at +0x14 and clears the pointer. */
void port_TwoBufferObj_Destroy(CPUState* ctx) {
    const u32 old25 = ctx->gpr[25], old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    (void)sp;
    if (g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR) != 0) {
        u32 off = 0;
        for (s32 i = 0; ; i++, off += ANIMREC_SIZE) {
            const u32 tbl = g_u32(ctx, G_GAME_ANIM_SCRIPT_MGR);
            ctx->gpr[3] = tbl;
            if (!(i < (s32)g_s16(ctx, tbl + ANIMMGR_COUNT))) break;
            const u32 entry = g_u32(ctx, tbl + ANIMMGR_RECORDS) + off;
            for (s32 j = 0; j < (s32)g_u32(ctx, entry + ANIMREC_COUNT_A); j++) {
                const u32 rec = g_u32(ctx, entry + ANIMREC_LIST_A) + (u32)j * ANIMITEM_A_SIZE;
                if (g_u32(ctx, rec + ANIMITEM_A_FLAGS) & 0x20) {
                    const u32 obj = g_u32(ctx, rec + ANIMITEM_A_OBJECT);
                    const u32 buf = g_u32(ctx, obj + TWOBUF_PTR);
                    if (buf != 0) {
                        guest_call(ctx, PSO3_TwoBufferObj_Dtor, buf, 1);
                        g_w32(ctx, obj + TWOBUF_PTR, 0);
                    }
                }
            }
            for (s32 k = 0; k < (s32)g_u32(ctx, entry + ANIMREC_COUNT_B); k++) {
                const u32 rec = g_u32(ctx, entry + ANIMREC_LIST_B) + (u32)k * ANIMITEM_B_SIZE;
                if (g_u32(ctx, rec + ANIMITEM_B_FLAGS) & 0x20) {
                    const u32 obj = g_u32(ctx, rec + ANIMITEM_B_OBJECT);
                    const u32 buf = g_u32(ctx, obj + TWOBUF_PTR);
                    if (buf != 0) {
                        guest_call(ctx, PSO3_TwoBufferObj_Dtor, buf, 1);
                        g_w32(ctx, obj + TWOBUF_PTR, 0);
                    }
                }
            }
        }
    }
    ctx->gpr[25] = old25; ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 80120490 PSO3_ByteSwap16And32_Alt14 (40 instructions). Byte-swaps three halfwords (+2,+6,+8) and twelve words (+0xC..+0x38) in place. */
void port_ByteSwap16And32_Alt14(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Three halfwords. */
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + SWAP_HALF_0);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + SWAP_HALF_1);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + SWAP_HALF_2);
    /* Twelve words. */
    for (u32 off = SWAP_WORD_FIRST; off <= SWAP_WORD_LAST; off += 4)
        guest_call(ctx, PSO3_ByteSwap32InPlace, self + off);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80125220 PSO3_SetTransform_ApplyToPointAndAngle (46 instructions). Pushes a matrix, translates/rotates by the transform at r5, transforms the point r3, then adds the transform's angles (+0x10..+0x18) to the angle vector r4. */
void port_SetTransform_ApplyToPointAndAngle(CPUState* ctx) {
    const u32 point = ctx->gpr[3], angle = ctx->gpr[4], xf = ctx->gpr[5];
    u32 saved_r29_31[3];
    for (unsigned i = 0; i < 3; i++) saved_r29_31[i] = ctx->gpr[29 + i];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = point; ctx->gpr[30] = angle; ctx->gpr[31] = xf;
    /* Push the environment matrix, apply the transform (translate, rotate Z/X/Y) and transform the point in place. */
    guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, G_NJ_ENVMAP_MATRIX);      /* lis -0x7fac; addi -0x2cc0 ; PSO3_Nj_PushMatrixFrom */
    set_fpr(ctx, 1, g_f32(ctx, xf + XF_POS_X));
    set_fpr(ctx, 2, g_f32(ctx, xf + XF_POS_Y));
    set_fpr(ctx, 3, g_f32(ctx, xf + XF_POS_Z));
    guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
    guest_call(ctx, PSO3_Nj_RotateZ_80387920, 0, g_u32(ctx, xf + XF_ANGLE_Z));
    guest_call(ctx, PSO3_Nj_RotateX_80387D2C, 0, g_u32(ctx, xf + XF_ANGLE_X));
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, xf + XF_ANGLE_Y));
    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, point, point);
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    /* Add the transform's angles to the destination angle vector. */
    u32 v = g_u32(ctx, angle);
    g_w32(ctx, angle, v + g_u32(ctx, xf + XF_ANGLE_X));
    v = g_u32(ctx, angle + ANGVEC_Y);
    g_w32(ctx, angle + ANGVEC_Y, v + g_u32(ctx, xf + XF_ANGLE_Y));
    v = g_u32(ctx, angle + ANGVEC_Z);
    g_w32(ctx, angle + ANGVEC_Z, v + g_u32(ctx, xf + XF_ANGLE_Z));
    ctx->gpr[3] = v;
    for (unsigned i = 0; i < 3; i++) ctx->gpr[29 + i] = saved_r29_31[i];
    port_frame_leave(ctx, 0x20);
}

/** 80133548 PSO3_ObjLayers_UpdateAll (45 instructions). Calls TObjControl_ClearFlag8 on each of 19 consecutive global object pointers. */
void port_ObjLayers_UpdateAll(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    for (int i = 0; i < 19; i++)
        guest_call(ctx, PSO3_TObjControl_ClearFlag8, g_u32(ctx, SMALL_DATA(-0x5074 + 4 * i)));
    port_frame_leave(ctx, 0x10);
}

/** 8016A844 PSO3_TWindowMainMenu_Dtor (40 instructions). Sets the vtable, releases child window and player slot, closes sub windows and menu, runs the base dtor and frees when the delete flag is positive; returns self. */
void port_TWindowMainMenu_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowMainMenu); /* lis -0x7fba; addi -0x4708 */
        const u32 child = g_u32(ctx, self + MAINMENU_CHILD);
        if (child != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child);
            g_w32(ctx, self + MAINMENU_CHILD, 0);
        }
        if (g_u32(ctx, self + MAINMENU_FLAGS) & 1u) guest_call(ctx, PSO3_TObjPlayer_GetBySlot_Thunk6, g_u32(ctx, self + MAINMENU_SLOT));
        guest_call(ctx, PSO3_TWindowMainMenu_CloseSubWindows, self);
        guest_call(ctx, PSO3_TWindowMainMenu_DeleteSubWindow, self);
        guest_call(ctx, PSO3_TWindowMainMenu_CloseMenu, self);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* WEntry fields (named in readability round 3). */
enum {
    WENTRY_X = 0xC,   /* f32 entry x offset */
    WENTRY_TEXT_W = 0x14,   /* f32 measured text width */
};

/** 80173394 PSO3_TWindowRoom_Ctor (46 instructions). Constructs a window-entry base at the widget position 0xB9, sets the room-window vtables, sets the entry text (0x60 chars), measures it and widens/shifts the window rect by the text size. Returns self. */
void port_TWindowRoom_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], text = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 entry;
    ctx->gpr[30] = self; ctx->gpr[31] = text;
    {
        const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, 0xB9);
        guest_call(ctx, PSO3_TWindowEntryBase_Ctor, self, G_WINDOWROOM_POS /* lis -0x7fba; addi -0x41d4 */, 4, pos);   /* TWindowEntryBase_Ctor */
    }
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowRoom);
    g_w32(ctx, self, g_u32(ctx, G_TWINDOWROOM_CLASS_NAME_PTR));
    entry = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, 0);                  /* TWindowBase_GetEntry */
    ctx->gpr[31] = entry;
    guest_call(ctx, PSO3_WEntry_SetText, entry, text, 0x60);                /* WEntry_SetText */
    guest_call(ctx, PSO3_TWindowText_MeasureWrapDefault, entry);                            /* TWindowText_MeasureWrapDefault */
    set_fpr(ctx, 1, g_f32(ctx, entry + WENTRY_X));
    set_fpr(ctx, 0, g_f32(ctx, entry + WENTRY_TEXT_W));
    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - 0x5AF0 /* f32 23.0: extra width */));
    set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
    set_fpr(ctx, 0, (float)(ctx->fpr[2] + ctx->fpr[0]));
    write_f32(ctx, self + WINROOM_RECT_W, ctx->fpr[0]);
    set_fpr(ctx, 1, g_f32(ctx, self + WINROOM_RECT_X));
    set_fpr(ctx, 0, g_f32(ctx, self + WINROOM_RECT_W));
    set_fpr(ctx, 0, (float)(ctx->fpr[1] - ctx->fpr[0]));
    write_f32(ctx, self + WINROOM_RECT_X, ctx->fpr[0]);
    guest_call(ctx, PSO3_TWindow_SyncRectFromTarget_8014E8F0, self);                             /* TWindow_SyncRectFromTarget */
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80182BD4 PSO3_TWindowTimer_UpdateTargetPos (33 instructions). Picks a UI layout widget position (0xB1 if flag bit 0 set, else 0xB0 or 0x22 by global bits) and copies it into the Vec2 at +0x34. */
void port_TWindowTimer_UpdateTargetPos(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 pos;
    if (g_u32(ctx, self + WINTIMER_FLAGS) & 1) {
        pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, 0xB1);
    } else if (guest_call(ctx, PSO3_Global_Get4fc4Bit0B_8015150C) != 0 ||
               guest_call(ctx, PSO3_Global_Get4fc4Bit1_80151518) != 0 ||
               guest_call(ctx, PSO3_Global_Get4fc4Bit0_80151544) != 0) {
        pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, 0xB0);
    } else {
        pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, 0x22);
    }
    guest_call(ctx, PSO3_Vec2_Copy_8002AE98, self + WINROOM_RECT_X, pos);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80188594 PSO3_Battle_FindReadySlot (61 instructions). Scans the 128 battle player records (0x46C bytes from 0x804B1528) for the first one that is in use, has its three paired fields consistent and matches PlayerVisual_Compare against the saved value; stores the found record (or keeps the old) in SD(-0x4EC0) and sets the status SD(-0x4EA8) to 2/1/0. Returns 1 when a slot was found or one was already remembered, else 0. */
void port_Battle_FindReadySlot(CPUState* ctx) {
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 end = G_CMCHAR_TINT_TABLE /* lis -0x7fb5; addi 0x1528; addis 2; addi 0x3600 */;
    u32 rec = G_CM_PART_TABLE /* lis -0x7fb5; addi 0x1528 */;
    ctx->gpr[30] = end;
    while (rec < end) {
        int skip = 0;
        ctx->gpr[31] = rec;
        if (g_s32(ctx, rec) == 0) skip = 1;
        else if (g_s32(ctx, rec + 0x14) != 0 && g_s32(ctx, rec + 0x10) == 0) skip = 1;
        else if (g_s32(ctx, rec + 0x188) != 0 && g_s32(ctx, rec + 0x184) == 0) skip = 1;
        else if (g_s32(ctx, rec + 0x2FC) != 0 && g_s32(ctx, rec + 0x2F8) == 0) skip = 1;
        else if (guest_call(ctx, PSO3_PlayerVisual_Compare, rec, g_u32(ctx, G_CHCR_OBJECT_STATE_8057D038)) != 0) break;   /* PlayerVisual_Compare */
        if (skip) { /* fall to next record */ }
        rec += BATREC_SIZE;
        ctx->gpr[31] = rec;
    }
    ctx->gpr[31] = rec;
    if (rec == end) {
        if (g_u32(ctx, G_CMCHAR_CUR_PART_REC) == 0) { g_w32(ctx, G_CMCHAR_LOAD_STATE, 0); ctx->gpr[3] = 0; }
        else { g_w32(ctx, G_CMCHAR_LOAD_STATE, 1); ctx->gpr[3] = 1; }
    } else {
        g_w32(ctx, G_CMCHAR_CUR_PART_REC, rec);
        ctx->gpr[3] = 1;
        g_w32(ctx, G_CMCHAR_LOAD_STATE, 2);
    }
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80189CC4 PSO3_TOrbitPosition_UpdateOrbitPos (32 instructions). Sets position x/y/z from an orbit radius and two angles via Nj_Sin/Nj_Cos. */
void port_TOrbitPosition_UpdateOrbitPos(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const f64 oldf31 = ctx->fpr[31], oldp31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    port_save_fpr(ctx, sp + 0x10, 31);
    g_w32(ctx, sp + 0xC, old31);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Nj_Sin_80384780, g_u32(ctx, self + ORBIT_ANGLE_A));              /* Nj_Sin */
    set_fpr(ctx, 2, g_f32(ctx, self + ORBIT_RADIUS));
    set_fpr(ctx, 0, g_f32(ctx, self + ORBIT_CENTER_X));
    fmadds_to_fpr(ctx, 0, 2, 1, 0);
    write_f32(ctx, self + ORBIT_POS_X, ctx->fpr[0]);
    guest_call(ctx, PSO3_Nj_Cos_8038479C, g_u32(ctx, self + ORBIT_ANGLE_A));              /* Nj_Cos */
    set_fpr(ctx, 0, g_f32(ctx, self + ORBIT_RADIUS));
    set_fpr(ctx, 31, (float)(ctx->fpr[0] * ctx->fpr[1]));
    guest_call(ctx, PSO3_Nj_Sin_80384780, g_u32(ctx, self + ORBIT_ANGLE_B));              /* Nj_Sin */
    set_fpr(ctx, 0, (float)(ctx->fpr[31] * ctx->fpr[1]));
    write_f32(ctx, self + ORBIT_POS_Y, ctx->fpr[0]);
    guest_call(ctx, PSO3_Nj_Cos_8038479C, g_u32(ctx, self + ORBIT_ANGLE_B));              /* Nj_Cos */
    set_fpr(ctx, 0, (float)(ctx->fpr[31] * ctx->fpr[1]));
    write_f32(ctx, self + ORBIT_POS_Z, ctx->fpr[0]);
    ctx->fpr[31] = oldf31; ctx->ps1[31] = oldp31;                       /* psq_l / lfd restore */
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/* TObjCMHairMenu fields (named in readability round 3). */
enum {
    HAIR_SELECTED = 0x24,   /* s32 selected option (same name in obj_player_62.c) */
};

/** 8018CB2C PSO3_TObjCMHairMenu_Ctor (44 instructions). Constructs the hair-menu object: base ctor, vtable, globals, costume-table lookup, zeroed fields. */
void port_TObjCMHairMenu_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);                                 /* TObject_Ctor */
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjCMHairMenu);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TOBJCMHAIRMENU));
    g_w32(ctx, self + HAIRMENU_VISUAL, g_u32(ctx, G_CHCR_OBJECT_STATE_8057D038));
    g_w32(ctx, self + 0x20, 0);
    g_w32(ctx, self + HAIR_SELECTED, 0);
    const u32 costume = guest_call(ctx, PSO3_CharVisual_GetEffectiveCostume, g_u32(ctx, self + HAIRMENU_VISUAL));
    const u32 entry = G_CHR_TABLE /* lis -0x7fba; addi 0x2950 */ + costume * 0x2C;
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x56B4 /* f32 0.0 */));
    g_w32(ctx, self + HAIRMENU_COSTUME_VAL, (u32)(s32)g_s16(ctx, entry + 8));
    g_w32(ctx, self + HAIRMENU_ONE, 1);
    write_f32(ctx, self + HAIRMENU_F32, ctx->fpr[0]);
    for (u32 k = 0; k < 3; k++) g_w32(ctx, self + 0x38 + 4 * k, 0);
    guest_call(ctx, PSO3_ChCr_SetGlobal745C, 5);                                    /* ChCr_SetGlobal745C */
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8018D330 PSO3_TObjCMAssignMenu_SetupPaging (45 instructions). Finds the selected index, then fills the paging fields (0x44..0x54) for pages of 9 entries. */
void port_TObjCMAssignMenu_SetupPaging(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 count = g_s32(ctx, self + ASSIGN_COUNT);
    s32 found = 0, i = 0;
    for (s32 left = count; left > 0; left--) {
        if (i == g_s32(ctx, self + ASSIGN_SELECTED)) break;
        found++;
        i++;
    }
    g_w32(ctx, self + ASSIGN_PAGE_SIZE, g_u32(ctx, self + ASSIGN_TOTAL));
    g_w32(ctx, self + ASSIGN_PAGE, 0);
    g_w32(ctx, self + ASSIGN_PAGES, 1);
    g_w32(ctx, self + ASSIGN_PAGE_ENTRIES, g_u32(ctx, self + ASSIGN_TOTAL));
    g_w32(ctx, self + ASSIGN_CURSOR, (u32)found);
    if (g_s32(ctx, self + ASSIGN_TOTAL) <= 10) return;
    const s32 page = found / 9;
    g_w32(ctx, self + ASSIGN_PAGE_SIZE, 9);
    g_w32(ctx, self + ASSIGN_PAGE, (u32)page);
    const s32 pages = (g_s32(ctx, self + ASSIGN_TOTAL) + 8) / 9;
    g_w32(ctx, self + ASSIGN_PAGES, (u32)pages);
    g_w32(ctx, self + ASSIGN_CURSOR, (u32)(found - page * 9));
    g_w32(ctx, self + ASSIGN_PAGE_ENTRIES, (u32)(g_s32(ctx, self + ASSIGN_TOTAL) - g_s32(ctx, self + ASSIGN_PAGE) * 9));
    if (g_s32(ctx, self + ASSIGN_PAGE_ENTRIES) <= 9) return;
    g_w32(ctx, self + ASSIGN_PAGE_ENTRIES, 9);
}

/** 8018F604 PSO3_Input_UpdateEdgeState (43 instructions). Leaf: key-repeat style edge tracking of pad bits 0xF0 in the state block at 0x804D4C38. */
void port_Input_UpdateEdgeState(CPUState* ctx) {
    const u32 base = G_CMM_INPUT_STATE; /* lis -0x7fb3; addi 0x4c38 */
    u32 cur = g_u32(ctx, base + EDGE_CURRENT);
    ctx->gpr[3] = cur;
    g_w32(ctx, base + EDGE_PRESSED, 0);
    u32 bits = cur & 0xF0u;
    if (bits == 0) {
        g_w32(ctx, base + EDGE_REPEAT, 0);
        g_w32(ctx, base + EDGE_LAST, 0);
        g_w32(ctx, base + EDGE_PRESSED, 0);
        return;
    }
    if ((bits & g_u32(ctx, base + EDGE_LAST)) != 0) {
        const u32 old = g_u32(ctx, base + EDGE_REPEAT);
        ctx->gpr[3] = old;
        const u32 count = old + 1;
        g_w32(ctx, base + EDGE_REPEAT, count);
        if (count != 7 && (s32)count < 10) return;
        const u32 prev = g_u32(ctx, base + EDGE_LAST);
        ctx->gpr[3] = prev;
        g_w32(ctx, base + EDGE_REPEAT, 7);
        g_w32(ctx, base + EDGE_PRESSED, prev);
        return;
    }
    u32 table = G_INPUT_REPEAT_MASK_TABLE; /* lis -0x7fba; addi 0x5740 */
    u32 rest = bits;
    u32 entry;
    for (;;) {
        entry = g_u32(ctx, table);
        rest &= ~entry;
        if (rest == 0) break;
        table += 4;
    }
    ctx->gpr[3] = base;
    bits &= entry;
    g_w32(ctx, base + EDGE_LAST, bits);
    g_w32(ctx, base + EDGE_PRESSED, bits);
    g_w32(ctx, base + EDGE_REPEAT, 0);
}

/** 80196A7C PSO3_TEffIndirectCtrl_Dtor (33 instructions). Releases texture/buffers, runs the base dtor and frees self when flags > 0; returns self. */
void port_TEffIndirectCtrl_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self; ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TEffIndirectCtrl);
        if (g_u32(ctx, self + EFFIND_TEX) != 0) {
            guest_call(ctx, PSO3_Nj_ReleaseTexture_803887F4, g_u32(ctx, self + EFFIND_TEX));
            guest_call(ctx, PSO3_SysFree_8002C634, g_u32(ctx, self + EFFIND_TEX));
        }
        if (g_u32(ctx, self + EFFIND_BUF) != 0) {
            guest_call(ctx, PSO3_SysFree_8002C634, g_u32(ctx, self + EFFIND_BUF));
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TObjPathObj fields (named in readability round 3). */
enum {
    PROJ_MODEL = 0xA8,   /* path model entry (BinModel_GetEntry result) */
    PROJ_PATH_RECORD = 0xAC,   /* path record (BinModel_GetMotion result) */
    PROJ_PATH_START = 0xB0,   /* second BinModel_GetMotion result handed to the path sampler */
};

/** 8019BB4C PSO3_TObjPathObj_CreateRandomAlt2 (71 instructions). Constructs a path object: sets vtable, model entry/motions (mode clamped 0..2), then a random-derived integer at +0xDC. */
void port_TObjPathObj_CreateRandomAlt2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPathObj_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, G_TPATHPROJECTILEB_VTABLE);                       /* lis -0x7fba; addi 0x6a3c */
    guest_call(ctx, PSO3_Lobby_GetValidMode598C_Thunk2, self);
    write_f32(ctx, self + PROJ_FADE_VALUE, g_f32(ctx, GUEST_R2 - 0x5234 /* f32 1.0 */));
    g_w32(ctx, self + PROJ_MODEL, guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, G_PIGEON_MODEL), g_u32(ctx, self + 0xA0)));
    g_w32(ctx, self + PROJ_PATH_RECORD, guest_call(ctx, PSO3_BinModel_GetMotion, g_u32(ctx, G_PIGEON_MODEL), 0));
    s32 mode = g_s32(ctx, self + PATH_MODE_IN);
    if (mode < 0) mode = 0;
    else if (mode > 2) mode = 2;
    g_w32(ctx, self + PROJ_TABLE_ROW, (u32)mode);
    {
        const u32 tbl = G_PROJ_TABLE;                            /* lis -0x7fbf; addi 0x1e60 */
        const u32 m = g_u32(ctx, self + PROJ_TABLE_ROW);
        const u32 entry = g_u32(ctx, tbl + m * 0x14u);
        g_w32(ctx, self + PROJ_PATH_START, guest_call(ctx, PSO3_BinModel_GetMotion, g_u32(ctx, G_PIGEON_MODEL), entry));
    }
    ctx->gpr[3] = self;
    {
        const float f0 = g_f32(ctx, GUEST_R2 - 0x5238 /* f32 0.0 */);
        write_f32(ctx, self + PROJ_PATH_POS, f0);
        write_f32(ctx, self + PROJ_LATERAL, f0);
    }
    guest_call(ctx, PSO3_NjMotion_SampleAndComputeAnglesA, self);
    write_f32(ctx, self + 0x90, g_f32(ctx, GUEST_R2 - 0x5218 /* f32 1000.0 */));
    {
        const u32 r = guest_call(ctx, SDK_rand);
        const u32 low = r ^ 0x80000000u;
        g_w32(ctx, sp + 0xC, low);
        g_w32(ctx, sp + 8, 0x43300000u);
        ctx->gpr[3] = self;
        const double bias = read_f64(ctx, G_BIAS_DBL_PATH_SIGNED);             /* lis -0x7fbf; addi 0x1ec8 (lfd) */
        const double conv = read_f64(ctx, sp + 8);
        set_fpr(ctx, 3, g_f32(ctx, GUEST_R2 - 0x5230));
        set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - 0x5220));
        set_fpr(ctx, 4, (float)(conv - bias));
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x5224));
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x5228));
        set_fpr(ctx, 3, (float)(ctx->fpr[3] * ctx->fpr[4]));
        set_fpr(ctx, 2, (float)(ctx->fpr[2] * ctx->fpr[3]));
        fmadds_to_fpr(ctx, 0, 1, 2, 0);
        union { double d; u64 u; } cv = { ctx->fpr[0] };
        u64 conv_bits;
        u64 bits = cv.u;
        if (ppc_fctiw(ctx, ctx->fpr[0], true, &conv_bits)) bits = conv_bits;
        g_w32(ctx, sp + 0x10, (u32)(bits >> 32));
        g_w32(ctx, sp + 0x14, (u32)bits);
        g_w32(ctx, self + PROJ_JITTER_COUNTDOWN, (u32)bits);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/* TAdTimeSetGC fields (named in readability round 3). */
enum {
    ADTIME_STATE_PTMF_DELTA = 0xC,   /* state table entry: update method pointer word 0 (this delta) */
    ADTIME_STATE_PTMF_VTBL = 0x10,   /* state table entry: update method pointer word 1 (vtable offset) */
};

/** 801A7DAC PSO3_TAdTimeSetGC_Update (45 instructions). Stores the memory-card status at +0x44 (bit 0 -> SetState 0), calls the per-state pointer-to-member handler from the table at 0x80467EA4, then decrements the timer at +0x64 clamped at 0. */
void port_TAdTimeSetGC_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    g_w32(ctx, self + ADTIME_MEMCARD, guest_call(ctx, PSO3_TAdTimeSetGC_CheckMemCardStatus, self));    /* CheckMemCardStatus */
    if (g_u32(ctx, self + ADTIME_MEMCARD) & 1) guest_call(ctx, PSO3_TAdTimeSetGC_SetState, self, 0);   /* SetState */
    {
        const u32 rec = G_TIMESET_STATE_TABLE + g_u32(ctx, self + ADTIME_STATE) * 0x18u;   /* lis -0x7fba; addi 0x7ea4 */
        const u32 a = g_u32(ctx, rec + ADTIME_STATE_PTMF_DELTA), b = g_u32(ctx, rec + ADTIME_STATE_PTMF_VTBL), c = g_u32(ctx, rec + ANIMITEM_B_OBJECT);
        g_w32(ctx, sp + 8, a);
        g_w32(ctx, sp + 0xC, b);
        g_w32(ctx, sp + 0x10, c);
        if (guest_call(ctx, SDK___ptmf_test, sp + 8) != 0) {
            ctx->gpr[12] = sp + 8;
            guest_call(ctx, SDK___ptmf_scall, self);                     /* __ptmf_scall (r12 = the ptmf) */
        }
    }
    const u32 timer = g_u32(ctx, self + ADTIME_TIMER);
    ctx->gpr[3] = timer;
    g_w32(ctx, self + ADTIME_TIMER, timer - 1);
    if ((s32)g_u32(ctx, self + ADTIME_TIMER) < 0) g_w32(ctx, self + ADTIME_TIMER, 0);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 801B3568 PSO3_IndexedMesh_AppendRecord (71 instructions). Adjusts the two sub lists when they test positive for the value; if either did, walks the 16-byte records (type 5/6) and appends each record pointer and its short pairs to the global buffers. */
void port_IndexedMesh_AppendRecord(CPUState* ctx) {
    const u32 obj = ctx->gpr[4], val = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = obj;
    ctx->gpr[30] = val;
    /* Adjust both sub lists; remember whether either matched the value. */
    s32 changed = 0;
    ctx->gpr[31] = 0;
    ctx->gpr[3] = g_u32(ctx, obj + MESH_LIST_A);
    if (ctx->gpr[3] != 0) {
        ctx->gpr[3] = guest_call(ctx, PSO3_List_TestType8Value, ctx->gpr[3], val & 0xFFFFu);
        if ((s32)ctx->gpr[3] == 1) {
            ctx->gpr[3] = guest_call(ctx, PSO3_List_AdjustType8Flags, g_u32(ctx, obj + MESH_LIST_A));
            changed = 1;
            ctx->gpr[31] = 1;
        }
    }
    ctx->gpr[3] = g_u32(ctx, obj + MESH_LIST_B);
    if (ctx->gpr[3] != 0) {
        ctx->gpr[3] = guest_call(ctx, PSO3_List_TestType8Value, ctx->gpr[3], val & 0xFFFFu);
        if ((s32)ctx->gpr[3] == 1) {
            ctx->gpr[3] = guest_call(ctx, PSO3_List_AdjustType8Flags, g_u32(ctx, obj + MESH_LIST_B));
            changed = 1;
            ctx->gpr[31] = 1;
        }
    }
    if (changed != 0) {
        /* Walk the records; for type 5/6 append the record pointer and copy its short pairs. */
        u32 rec = g_u32(ctx, obj + MESH_RECORDS);
        while (rec != 0) {
            const u32 type = g_u8(ctx, rec + MESHREC_TYPE);
            if (type == MESHREC_END) break;
            if (type == 5 || type == 6) {
                u32 p = g_u32(ctx, SMALL_DATA(SD_MESH_PTR_BUF));
                ctx->gpr[3] = p;
                g_w32(ctx, p, rec);
                const u32 cur = g_u32(ctx, SMALL_DATA(SD_MESH_PAIR_BUF));
                p = g_u32(ctx, SMALL_DATA(SD_MESH_PTR_BUF));
                ctx->gpr[3] = p;
                g_w32(ctx, p + 4, cur);
                p = g_u32(ctx, SMALL_DATA(SD_MESH_PTR_BUF));
                ctx->gpr[3] = p;
                g_w32(ctx, SMALL_DATA(SD_MESH_PTR_BUF), p + MESH_PTR_ENTRY);
                const u32 cnt = g_u16(ctx, rec + MESHREC_COUNT);
                u32 src = g_u32(ctx, rec + MESHREC_PAIRS);
                if ((s32)cnt > 0) {
                    for (u32 k = 0; k < cnt; k++) {
                        u32 dst = g_u32(ctx, SMALL_DATA(SD_MESH_PAIR_BUF));
                        ctx->gpr[3] = dst;
                        const s32 a = g_s16(ctx, src + 0);
                        g_w32(ctx, SMALL_DATA(SD_MESH_PAIR_BUF), dst + 2);
                        g_w16(ctx, dst, (u32)a);
                        dst = g_u32(ctx, SMALL_DATA(SD_MESH_PAIR_BUF));
                        ctx->gpr[3] = dst;
                        const s32 b = g_s16(ctx, src + 2);
                        src += 4;
                        g_w32(ctx, SMALL_DATA(SD_MESH_PAIR_BUF), dst + 2);
                        g_w16(ctx, dst, (u32)b);
                    }
                }
            }
            rec += MESHREC_SIZE;
        }
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801BAA60 PSO3_TInputMenu_Dtor (37 instructions). If self is non-null: sets the vtable (0x80469BD8), clears +0x1C, marks the four child objects at +0x20..+0x2C for deletion and zeroes the slots, runs TObject_Dtor, and frees self when the delete flag (s16) is > 0. Returns self. */
void port_TInputMenu_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[26] = self; ctx->gpr[27] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, G_AEOBJ_VTABLE /* lis -0x7fb9; addi -0x6428 */);
        g_w32(ctx, self + TOBJ_FLAGS, 0);
        for (u32 i = 0; i < 4; i++) {
            const u32 slot = self + INPUTMENU_AE_A + 4 * i;
            const u32 child = g_u32(ctx, slot);
            ctx->gpr[28] = 0x20 + 4 * i; ctx->gpr[29] = i; ctx->gpr[30] = 0; ctx->gpr[31] = 4 * i;
            if (child != 0) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child);                /* UIObject_MarkForDelete */
                g_w32(ctx, slot, 0);
            }
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);                      /* TObject_Dtor */
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);      /* Heap_Free */
    }
    ctx->gpr[3] = self;
    ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 801BAEC0 PSO3_UIObject_SetFlag0x10ViaThunk (29 instructions). Sets bit 2 of the flags at +0x3C, then calls SetFlag0x10 on the non-null children at +0x4C, +0x1C, +0x24, +0x20. */
void port_UIObject_SetFlag0x10ViaThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    g_w32(ctx, self + UIOBJ_FLAGS, g_u32(ctx, self + UIOBJ_FLAGS) | UIOBJ_FLAG_BIT2);
    /* Then SetFlag0x10 on every non-null child. */
    static const u32 offs[4] = { UIOBJ_CHILD_4C, UIOBJ_CHILD_1C, UIOBJ_CHILD_24, UIOBJ_CHILD_20 };
    for (unsigned i = 0; i < 4; i++) {
        const u32 child = g_u32(ctx, self + offs[i]);
        ctx->gpr[3] = child;
        if (child != 0) guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, child);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801C1728 PSO3_TAdPlyStatusGC_Dtor (34 instructions). Resets vtable, releases the child UI object, clears a global, runs the base dtor and frees the object if flag > 0. */
void port_TAdPlyStatusGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdPlyStatusGC);
        const u32 child = g_u32(ctx, self + ADPLY_CHILD);
        if (child != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child);                        /* UIObject_MarkForDelete */
            g_w32(ctx, self + ADPLY_CHILD, 0);
        }
        if (g_u32(ctx, G_TADPLYSTATUSGC_INSTANCE) != 0) g_w32(ctx, G_TADPLYSTATUSGC_INSTANCE, 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);                          /* TObject_Dtor */
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);          /* Heap_Free */
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801CADA0 PSO3_Table_InitFromGlobals (40 instructions). If both global tables exist, fills a 16-halfword table with -1 and records the table pointers, their first words and a shared count. */
void port_Table_InitFromGlobals(CPUState* ctx) {
    const u32 tabA = g_u32(ctx, SMALL_DATA(SD_TABLE_SRC_A));
    if (tabA == 0) return;
    const u32 tabB = g_u32(ctx, SMALL_DATA(SD_TABLE_SRC_B));
    if (tabB == 0) return;
    /* Clear the 16-slot table, then record the source tables and their first words. */
    const u32 base = TABLE_BASE; /* lis -0x7fb9; addi -0x5638 */
    for (u32 i = 0; i < TABLE_SLOTS; i++) g_w16(ctx, base + 2 * i, TABLE_EMPTY);
    ctx->gpr[3] = base;
    g_w32(ctx, base + TABLE_SRC_A_PTR, tabA);
    g_w32(ctx, base + TABLE_SRC_B_PTR, tabB);
    const u32 a0 = g_u32(ctx, tabA);
    g_w32(ctx, base + TABLE_SRC_A_FIRST, a0);
    const u32 b0 = g_u32(ctx, tabB);
    g_w32(ctx, base + TABLE_SRC_B_FIRST, b0);
    if (a0 == 0) return;
    if (b0 == 0) return;
    /* Store the shared count only when both sources have the same positive count. */
    const s32 na = (s32)g_u32(ctx, tabA + SRCTAB_COUNT), nb = (s32)g_u32(ctx, tabB + SRCTAB_COUNT);
    if (na < 1) return;
    if (nb < 1) return;
    if (na != nb) return;
    g_w32(ctx, base + TABLE_COUNT, (u32)na);
}

/** 80251104 PSO3_Vec2_InterpolateOnSegmentAlt (50 instructions). If the point/segment side tests differ, writes interpolated x (on the r5-r6 segment at y = (float)r4) and y to r7; returns 1, else 0. */
void port_Vec2_InterpolateOnSegmentAlt(CPUState* ctx) {
    const u32 ref_x = ctx->gpr[3], ref_y = ctx->gpr[4], p1 = ctx->gpr[5], p0 = ctx->gpr[6], out = ctx->gpr[7];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[26] = ref_x; ctx->gpr[27] = ref_y; ctx->gpr[28] = p1; ctx->gpr[29] = p0; ctx->gpr[30] = out;
    /* Test which side of the line each segment end is on; no crossing means 0. */
    const u32 side0 = guest_call(ctx, PSO3_Float_CompareLessThan2, ref_x, ref_y, p0);
    ctx->gpr[31] = side0;
    const u32 side1 = guest_call(ctx, PSO3_Float_CompareLessThan2, ref_x, ref_y, p1);
    if ((s32)side1 == (s32)side0) {
        ctx->gpr[3] = 0;
    } else {
        /* Crossing: x = p1.x + slope * (y - p1.y), with y converted from the int argument. */
        const double f5 = g_f32(ctx, p1);
        const u32 r4 = ref_y ^ CVT_SIGN_FLIP;
        const double f1a = g_f32(ctx, p0);
        const double f4 = g_f32(ctx, p1 + VEC2_Y);
        const double f0a = g_f32(ctx, p0 + VEC2_Y);
        const double f1b = (float)(f5 - f1a);
        const double f2 = read_f64(ctx, INT2DBL_BIAS);
        const double f0b = (float)(f4 - f0a);
        g_w32(ctx, sp + STK_CVT_A_LO, r4);
        g_w32(ctx, sp + STK_CVT_A_HI, CVT_HI_WORD);
        const double f3 = (float)(f1b / f0b);
        const double f1c = read_f64(ctx, sp + STK_CVT_A_HI);
        g_w32(ctx, sp + STK_CVT_B_LO, r4);
        g_w32(ctx, sp + STK_CVT_B_HI, CVT_HI_WORD);
        const double f0c = read_f64(ctx, sp + STK_CVT_B_HI);
        double f1d = (float)(f1c - f2);
        const double f0d = (float)(f0c - f2);
        f1d = (float)(f1d - f4);
        f1d = (float)(f3 * f1d);
        f1d = (float)(f5 + f1d);
        write_f32(ctx, out, f1d);
        write_f32(ctx, out + VEC2_Y, f0d);
        set_fpr(ctx, 5, f5); set_fpr(ctx, 4, f4); set_fpr(ctx, 2, f2); set_fpr(ctx, 3, f3);
        set_fpr(ctx, 0, f0d);
        set_fpr(ctx, 1, f1d);
        ctx->gpr[3] = 1;
    }
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 802511CC PSO3_Vec2_ComputeLineEquationAlt (39 instructions). If the two compares differ, writes x = a.x + (-a.y) * ((a.x-b.x)/(a.y-b.y)) and 1.0-ish constant to out (r7) and returns 1, else returns 0. */
void port_Vec2_ComputeLineEquationAlt(CPUState* ctx) {
    const u32 ref_x = ctx->gpr[3], ref_y = ctx->gpr[4], p = ctx->gpr[5], q = ctx->gpr[6], out = ctx->gpr[7];
    u32 saved_r26_31[6];
    for (unsigned i = 0; i < 6; i++) saved_r26_31[i] = ctx->gpr[26 + i];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = q; ctx->gpr[28] = p; ctx->gpr[26] = ref_x; ctx->gpr[27] = ref_y; ctx->gpr[30] = out;
    /* Test both segment ends against the reference point; no crossing means 0. */
    const u32 c1 = guest_call(ctx, PSO3_Float_CompareR5Offset4, ref_x, ref_y, q);
    ctx->gpr[31] = c1;
    const u32 c2 = guest_call(ctx, PSO3_Float_CompareR5Offset4, ref_x, ref_y, p);
    if ((s32)c2 == (s32)c1) {
        ctx->gpr[3] = 0;
    } else {
        /* Crossing: out.x = p.x + (p.x-q.x)/(p.y-q.y) * -p.y, out.y = 0.0. */
        const float py = g_f32(ctx, p + VEC2_Y);
        const float qy = g_f32(ctx, q + VEC2_Y);
        const float px = g_f32(ctx, p);
        const float neg = -py;
        const float qx = g_f32(ctx, q);
        const float dy = (float)((double)py - (double)qy);
        const float k = g_f32(ctx, VEC2_F32_0);
        const float dx = (float)((double)px - (double)qx);
        const float ratio = (float)((double)dx / (double)dy);
        const float prod = (float)((double)ratio * (double)neg);
        const float res = (float)((double)px + (double)prod);
        set_fpr(ctx, 1, res);
        ctx->gpr[3] = 1;
        write_f32(ctx, out, res);
        write_f32(ctx, out + VEC2_Y, k);
    }
    for (unsigned i = 0; i < 6; i++) ctx->gpr[26 + i] = saved_r26_31[i];
    port_frame_leave(ctx, 0x20);
}

/** 80251268 PSO3_Vec2_InterpolateOnSegment (51 instructions). If the two less-than compares differ, writes (float)a1 and an interpolated y to out (r7) and returns 1, else returns 0. */
void port_Vec2_InterpolateOnSegment(CPUState* ctx) {
    const u32 ref_x = ctx->gpr[3], ref_y = ctx->gpr[4], p = ctx->gpr[5], q = ctx->gpr[6], out = ctx->gpr[7];
    u32 saved_r26_31[6];
    for (unsigned i = 0; i < 6; i++) saved_r26_31[i] = ctx->gpr[26 + i];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[29] = q; ctx->gpr[28] = p; ctx->gpr[26] = ref_x; ctx->gpr[27] = ref_y; ctx->gpr[30] = out;
    /* Test both segment ends against the reference; no crossing means 0. */
    const u32 c1 = guest_call(ctx, PSO3_Float_CompareLessThan, ref_x, ref_y, q);
    ctx->gpr[31] = c1;
    const u32 c2 = guest_call(ctx, PSO3_Float_CompareLessThan, ref_x, ref_y, p);
    if ((s32)c2 == (s32)c1) {
        ctx->gpr[3] = 0;
    } else {
        /* Crossing: out.x = (float)ref_x, out.y = p.y + slope * (x - p.x). */
        const float py = g_f32(ctx, p + VEC2_Y);                     /* f3 = p.y */
        const float qy = g_f32(ctx, q + VEC2_Y);                     /* f2 = q.y */
        const float px = g_f32(ctx, p);                         /* f1 = p.x */
        const float qx = g_f32(ctx, q);                         /* f0 = q.x */
        const float dy = (float)((double)py - (double)qy);
        const double bias = read_f64(ctx, INT2DBL_BIAS);             /* lis -0x7fbe; addi -0x5430 (lfd) */
        ctx->gpr[3] = 1;
        const float dx = (float)((double)px - (double)qx);
        const u32 low = ref_x ^ CVT_SIGN_FLIP;
        g_w32(ctx, sp + STK_CVT_A_LO, low);
        g_w32(ctx, sp + STK_CVT_A_HI, CVT_HI_WORD);
        const float slope = (float)((double)dy / (double)dx);
        const double c_a = read_f64(ctx, sp + STK_CVT_A_HI);
        g_w32(ctx, sp + STK_CVT_B_LO, low);
        g_w32(ctx, sp + STK_CVT_B_HI, CVT_HI_WORD);
        const double c_b = read_f64(ctx, sp + STK_CVT_B_HI);
        const float fx = (float)(c_a - bias);
        const float fx2 = (float)(c_b - bias);
        write_f32(ctx, out, fx);
        const float x0 = g_f32(ctx, p);
        const float y0 = g_f32(ctx, p + VEC2_Y);
        const float t = (float)((double)fx2 - (double)x0);
        set_fpr(ctx, 1, t);
        set_fpr(ctx, 3, slope);
        set_fpr(ctx, 0, y0);
        fmadds_to_fpr(ctx, 0, 3, 1, 0);
        write_f32(ctx, out + VEC2_Y, ctx->fpr[0]);
    }
    for (unsigned i = 0; i < 6; i++) ctx->gpr[26 + i] = saved_r26_31[i];
    port_frame_leave(ctx, 0x30);
}

/** 80251334 PSO3_Vec2_ComputeLineEquation (40 instructions). If the side tests of r3/r4 against r5 and r6 differ, writes slope-form line (const, slope*-x+y) to r7 and returns 1, else 0. */
void port_Vec2_ComputeLineEquation(CPUState* ctx) {
    const u32 ref_x = ctx->gpr[3], ref_y = ctx->gpr[4], p1 = ctx->gpr[5], p0 = ctx->gpr[6], out = ctx->gpr[7];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[26] = ref_x; ctx->gpr[27] = ref_y; ctx->gpr[28] = p1; ctx->gpr[29] = p0; ctx->gpr[30] = out;
    /* Test which side of the reference each segment end is on; no crossing means 0. */
    const u32 side0 = guest_call(ctx, PSO3_Float_CompareR5Offset0, ref_x, ref_y, p0);
    ctx->gpr[31] = side0;
    const u32 side1 = guest_call(ctx, PSO3_Float_CompareR5Offset0, ref_x, ref_y, p1);
    if ((s32)side1 == (s32)side0) {
        ctx->gpr[3] = 0;
    } else {
        /* Crossing: out.x = 0.0, out.y = p1.y + slope * -p1.x with slope = (p1.y-p0.y)/(p1.x-p0.x). */
        set_fpr(ctx, 3, g_f32(ctx, p1 + VEC2_Y));
        set_fpr(ctx, 0, g_f32(ctx, p0 + VEC2_Y));
        set_fpr(ctx, 2, g_f32(ctx, p1));
        set_fpr(ctx, 1, g_f32(ctx, p0));
        set_fpr(ctx, 3, (float)(ctx->fpr[3] - ctx->fpr[0]));
        set_fpr(ctx, 0, g_f32(ctx, VEC2_F32_0));
        set_fpr(ctx, 1, (float)(ctx->fpr[2] - ctx->fpr[1]));
        write_f32(ctx, out, ctx->fpr[0]);
        set_fpr(ctx, 2, (float)(ctx->fpr[3] / ctx->fpr[1]));
        set_fpr(ctx, 1, g_f32(ctx, p1));
        set_fpr(ctx, 0, g_f32(ctx, p1 + VEC2_Y));
        set_fpr(ctx, 1, -ctx->fpr[1]);
        fmadds_to_fpr(ctx, 0, 2, 1, 0);
        write_f32(ctx, out + VEC2_Y, ctx->fpr[0]);
        ctx->gpr[3] = 1;
    }
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8025148C PSO3_MoveAndCopyVec3 (50 instructions). For count > 3 copies the Vec3 array to a stack buffer, then writes it back in an interleaved order (first, then odd/even picks from both ends). */
void port_MoveAndCopyVec3(CPUState* ctx) {
    const u32 arr = ctx->gpr[3], count = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x80);
    ctx->gpr[29] = count;
    ctx->gpr[28] = arr;
    if ((s32)count > 3) {
        /* Copy the array to the stack buffer. */
        guest_call(ctx, SDK_memmove, sp + STK_VEC3_COPY, arr, count * VEC3_SIZE);
        /* Write it back interleaved: element 0 first, then odd i from the front, even i from the back. */
        u32 off = 0;
        for (s32 i = 0; i < (s32)count; i++, off += VEC3_SIZE) {
            ctx->gpr[30] = (u32)i; ctx->gpr[31] = off;
            u32 src;
            if (i == 0) src = sp + STK_VEC3_COPY + off;
            else if (i & 1) src = sp + STK_VEC3_COPY + (u32)(i / 2 + 1) * VEC3_SIZE;
            else src = sp + STK_VEC3_COPY + (u32)((s32)count - i / 2) * VEC3_SIZE;
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, arr + off, src);               /* Vec3_Copy */
        }
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x80);
}

/** 802A1E00 PSO3_Rand_SelectValueAlt (67 instructions). Up to 0x88 tries: rand() scaled to an int, CardCheckSerialNo(r3,r4,int) gives a 64-bit pair; (0,0) returns (0,0), a pair for which KeyCard_Find is 0 is returned in r3/r4, otherwise retry; after 0x88 tries returns (0,0). */
void port_Rand_SelectValueAlt(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f29 = ctx->fpr[29], saved_f30 = ctx->fpr[30], saved_f31 = ctx->fpr[31];
    const double saved_ps1_29 = ctx->ps1[29], saved_ps1_30 = ctx->ps1[30], saved_ps1_31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x60);
    double f29, f30, f31;
    u32 r3 = 0, r4 = 0, i;
    port_save_fpr(ctx, sp + STK_SAVE_F31, 31);
    port_save_fpr(ctx, sp + STK_SAVE_F30, 30);
    port_save_fpr(ctx, sp + STK_SAVE_F29, 29);
    /* Load the scale constants (2^-15 and 136.0) and the int->double bias. */
    f30 = g_f32(ctx, RAND_F32_SCALE);
    f31 = g_f32(ctx, RAND_F32_136);
    f29 = read_f64(ctx, RAND_INT2DBL_BIAS);
    set_fpr(ctx, 30, f30); set_fpr(ctx, 31, f31); ctx->fpr[29] = f29;
    ctx->gpr[26] = a; ctx->gpr[27] = b;
    for (i = 0; i < RAND_TRIES; i++) {
        union { double d; u64 u; } conv;
        double f0;
        u64 bits;
        u32 r28, r29;
        /* rand() -> double -> scaled -> truncated int, then derive a candidate serial from it. */
        const u32 rnd = guest_call(ctx, SDK_rand);
        g_w32(ctx, sp + STK_RAND_CVT_HI, CVT_HI_WORD);
        g_w32(ctx, sp + STK_RAND_CVT_LO, rnd ^ CVT_SIGN_FLIP);
        conv.u = ((u64)g_u32(ctx, sp + STK_RAND_CVT_HI) << 32) | g_u32(ctx, sp + STK_RAND_CVT_LO);
        f0 = (float)(conv.d - f29);                                 /* fsubs */
        f0 = (float)(f30 * f0);                                     /* fmuls */
        f0 = (float)(f31 * f0);                                     /* fmuls */
        bits = q72_g3_fctiwz(ctx, f0, f0);
        q72_g3_wd(ctx, sp + STK_RAND_FCTIWZ, bits);
        r3 = guest_call(ctx, PSO3_Card_CheckSerialNo, a, b, g_u32(ctx, sp + STK_RAND_INT));   /* Card_CheckSerialNo -> r3:r4 */
        r4 = ctx->gpr[4];
        r28 = r4; r29 = r3;
        ctx->gpr[28] = r28; ctx->gpr[29] = r29; ctx->gpr[30] = i;
        if (r28 == 0 && r29 == 0) { r3 = 0; r4 = 0; goto done; }
        if (guest_call(ctx, PSO3_KeyCard_Find, a, r4, r29, r28) == 0) {   /* KeyCard_Find (r4 left as returned = r28) */
            r4 = r28; r3 = r29; goto done;
        }
    }
    r3 = 0; r4 = 0;
done:
    ctx->gpr[3] = r3; ctx->gpr[4] = r4;
    ctx->fpr[31] = saved_f31; ctx->ps1[31] = (double)(float)saved_ps1_31;
    ctx->fpr[30] = saved_f30; ctx->ps1[30] = (double)(float)saved_ps1_30;
    ctx->fpr[29] = saved_f29; ctx->ps1[29] = (double)(float)saved_ps1_29;
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x60);
}

/* BattleStats fields (named in readability round 3). */
enum {
    BATTLESTATS_ENTRIES = 0x450,   /* array of 0x1C2 8-byte entries, zeroed by Clear */
};

/** 802A2290 PSO3_BattleStats_Clear (34 instructions). Zeroes byte 0 and bytes +4..+0x2F4, then 0x1C2 8-byte entries from +0x450, then calls CardInventory_RecomputeGroupTotals and BattleStats_Scramble on self. */
void port_BattleStats_Clear(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    g_w8(ctx, self, 0);
    for (u32 i = 0; i < 0x2F1; i++) g_w8(ctx, self + 4 + i, 0);
    for (u32 i = 0; i < 0x1C2; i++) {
        const u32 p = self + BATTLESTATS_ENTRIES + 8 * i;
        g_w32(ctx, p + 4, 0);
        g_w32(ctx, p + 0, 0);
    }
    guest_call(ctx, PSO3_CardInventory_RecomputeGroupTotals, self);                             /* CardInventory_RecomputeGroupTotals */
    guest_call(ctx, PSO3_BattleStats_Scramble, self);                             /* BattleStats_Scramble */
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802CA540 PSO3_TAdxStreamHolder_Dtor (29 instructions). Sets the vtable, closes the ADX file handle if open, runs the base dtor and frees when the delete flag is positive; returns self. */
void port_TAdxStreamHolder_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, G_VT_TADXSTREAMHOLDER); /* lis -0x7fb8; addi 0x1158 */
        const u32 handle = g_u32(ctx, self + ADX_HANDLE);
        if (handle != 0) {
            guest_call(ctx, SDK_ADXF_Close, handle);
            g_w32(ctx, self + ADX_HANDLE, 0);
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802E4C70 PSO3_Counter_TickAndWrap (46 instructions). Calls SubHalfs, increments the s16 counter at +2 and wraps/clamps against +4; returns 1 when it advanced or wrapped, 0 when it stayed. */
void port_Counter_TickAndWrap(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const s32 sub = (s32)guest_call(ctx, PSO3_Object_SubHalfs, self);
    /* Advance the current index. */
    const s16 inc = (s16)(g_s16(ctx, self + CTR_CURRENT) + 1);
    g_w16(ctx, self + CTR_CURRENT, (u16)inc);
    const s32 limit = g_s16(ctx, self + CTR_LIMIT);
    if ((s32)inc >= limit) {
        /* Reached the limit: wrap to the start, or step back and report no movement. */
        if (g_s16(ctx, self + CTR_FLAGS) & CTR_FLAG_WRAP) {
            guest_call(ctx, PSO3_Counter_SetIndexPair, self, 0);
            ctx->gpr[3] = 1;
        } else {
            const s16 cur = g_s16(ctx, self + CTR_CURRENT);
            ctx->gpr[3] = 0;
            g_w16(ctx, self + CTR_CURRENT, (u16)(s16)(cur - 1));
        }
    } else {
        /* Still inside the list: scroll the window by one when the cursor hit its last row. */
        const s32 r7 = g_s16(ctx, self + CTR_FIELD_6);
        const s32 r0 = g_s16(ctx, self + CTR_FIELD_8);
        const s32 r5 = g_s16(ctx, self + CTR_SCROLL);
        const s32 lastIdx = r7 - r0 - 1;
        const s32 endPos = r7 + r5 - 1;
        if (sub == lastIdx && endPos < limit - 1) g_w16(ctx, self + CTR_SCROLL, (u16)(r5 + 1));
        ctx->gpr[3] = 1;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802ECBEC PSO3_Codec_DecodeXor7fDelta (34 instructions). Decodes up to n-1 (n clamped 1..32) bytes: first is src^0x7f, later ones add (src^0x7f, sign-extended) to the previous output; stops at a zero source byte; zero-terminates; returns the final dst pointer. */
void port_Codec_DecodeXor7fDelta(CPUState* ctx) {
    u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    s32 n = (s32)ctx->gpr[5];
    if (n < 1) n = 1;
    else if (n > CODEC_MAX_LEN) n = CODEC_MAX_LEN;
    /* Room for a terminating zero. */
    s32 count = n - 1;
    u32 idx = 0;
    for (s32 k = 0; k < count; k++) {
        const u32 b = g_u8(ctx, src);
        if (b == 0) {
            g_w8(ctx, dst, 0);
            ctx->gpr[3] = dst;
            return;
        }
        /* First byte is stored directly; the rest are signed deltas from the previous output byte. */
        if (idx == 0) {
            g_w8(ctx, dst, b ^ CODEC_XOR_KEY);
        } else {
            const s32 d = (s8)((b ^ CODEC_XOR_KEY) & 0xFFu);
            const u32 prevByte = g_u8(ctx, dst - 1);
            g_w8(ctx, dst, (u32)((s32)prevByte + d) & 0xFFu);
        }
        idx++;
        src++;
        dst++;
    }
    g_w8(ctx, dst, 0);
    ctx->gpr[3] = dst;
}

/** 8030EB38 PSO3_TwoBufferObj_ReleaseAndDtor2 (31 instructions). Destroys and clears the two TwoBufferObj pointers at 0x8048A1EC, then releases and clears the TBinModel at SD(-0x3A78). r3 is the last loaded pointer / release result. */
void port_TwoBufferObj_ReleaseAndDtor2(CPUState* ctx) {
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 table = TWOBUF_TABLE;
    u32 p;
    ctx->gpr[29] = table; ctx->gpr[30] = 0;
    /* Destroy and clear both TwoBufferObj pointers. */
    for (u32 i = 0; i < TWOBUF_TABLE_SLOTS; i++) {
        ctx->gpr[28] = i; ctx->gpr[31] = 4 * i;
        p = g_u32(ctx, table + 4 * i);
        ctx->gpr[3] = p;
        if (p != 0) {
            guest_call(ctx, PSO3_TwoBufferObj_Dtor, p, 1);                     /* TwoBufferObj_Dtor */
            g_w32(ctx, table + 4 * i, 0);
        }
    }
    /* Release and clear the global TBinModel. */
    p = g_u32(ctx, SMALL_DATA(SD_TBINMODEL));
    ctx->gpr[3] = p;
    if (p != 0) {
        guest_call(ctx, PSO3_TBinModel_Release, p, 1);                         /* TBinModel_Release */
        g_w32(ctx, SMALL_DATA(SD_TBINMODEL), 0);
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}
