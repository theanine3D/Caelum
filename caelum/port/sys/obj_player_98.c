/* Batch98 readable ports: 2026-11-10 recordings audit (characters, NPCs, loading) (pso_ep3_ports_batch98.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* Field offsets of the objects handled in this file. */
enum {
    OBJ_VTABLE = 0x18,            /* every game object: -> its vtable (the class pointer is at +0) */
    EZBONE_OWNER = 0x98,          /* TObjEZBoneRotPlayer: the object passed to the ctor (arg4) */
    EZBONE_LAST_STATE = 0x9C,     /* TObjEZBoneRotPlayer: copy of the owner state (owner +0x60) */
    EZBONE_OWNER_STATE = 0x60,    /* the owner (player) object: its state / facing word */
    NPC_MODEL_AUX = 0x24,         /* TObjNpc*: second model value (table +0xC) */
    NPC_MODEL_ENTRY = 0x34,       /* TObjNpc*: first model value (table +8) */
    NPC_PARAMS = 0x350,           /* TObjNpcBase: -> its stats / movement parameters entry (table +0x24) */
    NPC_VARIANT = 0x5C,           /* TObjNpcHeroAide / HeroScientist: variant index */
    NPCSTATS_ENTRY = 0x24,        /* enemy stats table entry: its stats entry */
    NPCSTATS_VOLUMES = 0x40,      /* enemy stats table entry: hit volumes handed to AllocVolumes */
    BINTEX_DATA = 8,              /* entry of the global model table (BINMODEL_TEXTURES): data word */
    BINTEX_OBJECT = 0xC,          /* same entry: object / texture list word */
    BINMODEL_TEXTURES = 0x430,    /* TBinModel: -> table of 0x10-byte texture entries */
    CHRPLAYER_MODE = 0x104,       /* TCCAdObjChrPlayer: pose mode */
    CHRPLAYER_BUFFER = 0xE0,      /* TCCAdObjChrPlayer: 0xC00-byte buffer */
    RELCHUNK_LOADED = 0x14,       /* TRelChunkFile: loaded flag */
    TSRV_REQ = 0x2C,              /* TTradeCardServer: u32[4] request slot per seat (4 = none) */
    TSRV_ANS = 0x34,              /* TTradeCardServer: u32[4] answer slot per seat (4 = none) */
    NPC_VF_INIT = 0x144,          /* NPC vtable slot: virtual init called from the ctors */
    PLAYER_STATUS_OBJ = 0x3B4,    /* TObjPlayer: status marker object, created on demand */
    PLAYER_CLASS_TABLE = 0x7C4,   /* TObjPlayer: class skill table */
    PLAYER_VF_SKILL_LEVEL = 0x40, /* player vtable slot: returns the skill level */
    PHOTON_CHAIR_ANGLE = 0x60,    /* player: facing angle steered by the photon chair */
    PHOTON_CHAIR_DIR = 0x308,     /* player: move direction vector (3 f32) */
    PLAYER_SUB44 = 0x44,          /* object: sub-object released by Object_ReleaseSub44 */
    RELCHUNK_BASE_PTR = 4,        /* TRelChunkFile: +0 / +4 (offsets, cleared by Reset) */
    RELCHUNK_BUFFER = 8,          /* TRelChunkFile: -> allocated buffer */
    RELCHUNK_SIZE = 0xC,          /* TRelChunkFile: file size */
    RELCHUNK_COUNT_SRC = 0x10,    /* RelChunkHdr: field whose big-endian value is the chunk count */
    RELCHUNK_TABLE = 0x1C,        /* TRelChunkFile: 0x20-byte table cleared by Reset */
    RELCHUNK_VTABLE = 0x3C,       /* TRelChunkFile: vtable-like pointer reset by the dtor */
    BATTLE_PLAYERS = 0xE00,       /* battle object: 4 x u32 player pointers */
    BATTLE_PLAYER_SUMMARY = 0x1EDC, /* player: 0x28-byte summary record */
    SUMMARY_SIZE = 0x28,          /* bytes per player summary */
    PLAYER_DECK = 0x84,           /* card player: -> deck object */
    PLAYER_HAND_IDS = 0x62,       /* card player: 6 x u16 hand card ids (0xFFFF = empty) */
    IDLE_STATE = 0x20,            /* TReleaseWhenIdle: state (2 = released) */
    IDLE_KEY = 0x24,              /* TReleaseWhenIdle: held list key */
    IDLE_AUX = 0x28,              /* TReleaseWhenIdle: cleared with the key */
    SEAT_COUNT = 4,               /* players / seats in a battle */
};

/* Stack slots. */
enum {
    STK_BUF = 8,                  /* the buffer / out-value / record built at sp + STK_BUF */
    STK_BUF_HALF = 0xA,           /* halfword inside the record at sp + STK_BUF */
};

#define NPC_STATS_TABLE_BASE G_NPC_STATS_TABLE_BASE   /* enemy stats table entry used by NPC defaults (+0x24 stats entry, +0x40 volumes) */
#define PHOTON_CHAIR_ACTION_TABLE G_PHOTON_CHAIR_ACTION_TABLE /* 9-entry jump table of the PhotonChair action handlers */
#define RELCHUNK_VTABLE_VALUE G_RELCHUNK_VTABLE_VALUE  /* value the TRelChunkFile dtor writes back at +0x3C */
#define PLAYER_UPDATER_VTABLE G_PLAYER_UPDATER_VTABLE  /* TPlayerUpdater vtable */
#define DEBUG_LINE_FORMAT G_DEBUG_LINE_FORMAT      /* sprintf format of the file/line debug message */
#define DEBUG_GET_LINE_FN 0x80388E74u      /* function returning the line number for the debug message */
#define CONTROL_CLASS_PTR G_ADLINE_TREE_B /* class pointer passed to TObjControl_Ctor */



/** 80059F50 PSO3_TObjEZBoneRotPlayer_Dtor (22 instructions). Sets vtable, runs base dtor, frees self when arg4 > 0 (signed 16-bit). */
void port_TObjEZBoneRotPlayer_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjEZBoneRotPlayer);
        guest_call(ctx, PSO3_TObjEZBoneRotBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8005A0A4 PSO3_TObjEZBoneRotPlayer_Ctor (22 instructions). Base ctor, then vtable/class ptr, owner and cached field. */
void port_TObjEZBoneRotPlayer_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    guest_call(ctx, PSO3_TObjEZBoneRotBase_Ctor, self, arg4);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjEZBoneRotPlayer);
    g_w32(ctx, self, g_u32(ctx, G_VTBL_PTR_TOBJEZBONEROTPLAYER));
    g_w32(ctx, self + EZBONE_OWNER, arg4);
    g_w32(ctx, self + EZBONE_LAST_STATE, g_u32(ctx, g_u32(ctx, self + EZBONE_OWNER) + EZBONE_OWNER_STATE));
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8005A0FC PSO3_TObjEZBoneRotPlayer_Create (22 instructions). Allocates 0xA0 bytes and constructs the object (returns 0 when allocation fails). */
void port_TObjEZBoneRotPlayer_Create(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = a3;
    ctx->gpr[30] = a4;
    ctx->gpr[31] = a5;
    u32 result = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xA0);
    if (result) result = guest_call(ctx, PSO3_TObjEZBoneRotPlayer_Ctor, result, a3, a4, a5);
    ctx->gpr[3] = result;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 800A5938 PSO3_TObjNpcBase_InitDefaults (30 instructions). Init enemy stats from a table entry, alloc volumes, register, apply editor params. */
void port_TObjNpcBase_InitDefaults(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 tbl = NPC_STATS_TABLE_BASE;
    ctx->gpr[31] = tbl;
    ctx->gpr[30] = self;
    guest_call(ctx, PSO3_TObjEnemyBase_InitStatsFromEntry, self, tbl);
    g_w32(ctx, self + NPC_PARAMS, tbl + NPCSTATS_ENTRY);
    guest_call(ctx, PSO3_TObjFieldBase_AllocVolumes, self, tbl + NPCSTATS_VOLUMES, 1);
    guest_call(ctx, PSO3_TObjFieldBase_AssignIdAndRegister, self);
    guest_call(ctx, PSO3_TObjEnemy_UpdateHitCenter, self);
    guest_call(ctx, PSO3_TObjEnemyBase_CopyHitCenterTo74, self);
    guest_call(ctx, PSO3_TObjNpcBase_ApplyEditorParams, self, 0, 3);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800A83A4 PSO3_TObjNpcMaleChild_Create (26 instructions). Allocates a control object and the NPC, constructs both, returns the NPC (or 0). */
void port_TObjNpcMaleChild_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Allocate a control object (0x20 bytes) and the NPC, constructing both; r30 keeps the argument. */
    ctx->gpr[30] = self;
    u32 control = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x20);
    ctx->gpr[31] = control;
    if (control) {
        control = guest_call(ctx, PSO3_TObjControl_Ctor, control, g_u32(ctx, CONTROL_CLASS_PTR));
        ctx->gpr[31] = control;
    }
    u32 npc = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x3B8);
    if (npc) npc = guest_call(ctx, PSO3_TObjNpcMaleChild_Ctor, npc, control, self);
    /* Return the NPC (0 if the allocation failed). */
    ctx->gpr[3] = npc;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800A84F0 PSO3_TObjNpcMaleChild_Ctor (36 instructions). Base ctor, sets vtable and globals, virtual init (+0x144), copies two values from the global table. */
void port_TObjNpcMaleChild_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    /* Base NPC constructor. */
    guest_call(ctx, PSO3_TNpcGroupB_Ctor, self, arg4, arg5);
    /* Install this class's vtable and class pointer. */
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjNpcMaleChild);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TOBJNPCMALECHILD));
    const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + NPC_VF_INIT);
    ctx->gpr[12] = method; ctx->ctr = method;
    /* Call the virtual init at vtable slot NPC_VF_INIT. */
    guest_call(ctx, method, self, arg5);
    /* Reset the remembered previous positions. */
    guest_call(ctx, PSO3_TObjEnemyBase_ResetPrevPositions, self);
    u32 tbl = g_u32(ctx, g_u32(ctx, G_NPC_MALE_CHILD_MODEL) + BINMODEL_TEXTURES);
    g_w32(ctx, self + NPC_MODEL_ENTRY, g_u32(ctx, tbl + BINTEX_DATA));
    tbl = g_u32(ctx, g_u32(ctx, G_NPC_MALE_CHILD_MODEL) + BINMODEL_TEXTURES);
    g_w32(ctx, self + NPC_MODEL_AUX, g_u32(ctx, tbl + BINTEX_OBJECT));
    ctx->gpr[0] = g_u32(ctx, tbl + BINTEX_OBJECT);
    /* Default NPC stats, volumes and editor parameters. */
    guest_call(ctx, PSO3_TObjNpcBase_InitDefaults, self, tbl);
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800A8580 PSO3_TObjNpcMaleDwarf_Create (26 instructions). Allocates a control object and the NPC, constructs both, returns the NPC (or 0). */
void port_TObjNpcMaleDwarf_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Allocate a control object (0x20 bytes) and the NPC, constructing both; r30 keeps the argument. */
    ctx->gpr[30] = self;
    u32 control = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x20);
    ctx->gpr[31] = control;
    if (control) {
        control = guest_call(ctx, PSO3_TObjControl_Ctor, control, g_u32(ctx, CONTROL_CLASS_PTR));
        ctx->gpr[31] = control;
    }
    u32 npc = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x3B8);
    if (npc) npc = guest_call(ctx, PSO3_TObjNpcMaleDwarf_Ctor, npc, control, self);
    /* Return the NPC (0 if the allocation failed). */
    ctx->gpr[3] = npc;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800A86CC PSO3_TObjNpcMaleDwarf_Ctor (36 instructions). Base ctor, sets vtable, calls virtual 0x144, copies two fields from the global table, returns self. */
void port_TObjNpcMaleDwarf_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    /* Base NPC constructor. */
    guest_call(ctx, PSO3_TNpcGroupB_Ctor, self, arg4, arg5);
    /* Install this class's vtable and class pointer. */
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjNpcMaleDwarf);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TOBJNPCMALEDWARF));
    u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + NPC_VF_INIT);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    /* Call the virtual init at vtable slot NPC_VF_INIT. */
    guest_call(ctx, method, self, arg5);
    /* Reset the remembered previous positions. */
    guest_call(ctx, PSO3_TObjEnemyBase_ResetPrevPositions, self);
    u32 t = g_u32(ctx, g_u32(ctx, G_NPC_MALE_DWARF_MODEL) + BINMODEL_TEXTURES);
    g_w32(ctx, self + NPC_MODEL_ENTRY, g_u32(ctx, t + BINTEX_DATA));
    t = g_u32(ctx, g_u32(ctx, G_NPC_MALE_DWARF_MODEL) + BINMODEL_TEXTURES);
    g_w32(ctx, self + NPC_MODEL_AUX, g_u32(ctx, t + BINTEX_OBJECT));
    /* Default NPC stats, volumes and editor parameters. */
    guest_call(ctx, PSO3_TObjNpcBase_InitDefaults, self);
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800CBAC0 PSO3_TObjPlayer_GetOrCreateStatusObj3B4 (28 instructions). Returns the status object at +0x3B4, creating it or updating it with arg4; 0 if not in sub scene 0F. */
void port_TObjPlayer_GetOrCreateStatusObj3B4(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    /* Only available in sub scene 0F. */
    if (guest_call(ctx, PSO3_TObjPlayer_IsSubScene0F_800CBFEC) == 0) {
        ctx->gpr[3] = 0;
    } else {
        u32 obj = g_u32(ctx, self + PLAYER_STATUS_OBJ);
        ctx->gpr[3] = obj;
        if (obj == 0) {
            guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);
            guest_call(ctx, PSO3_TPlyOnCountOver_Marker_Create, ctx->gpr[3], arg4);
            g_w32(ctx, self + PLAYER_STATUS_OBJ, ctx->gpr[3]);
        } else {
            guest_call(ctx, PSO3_TObjPlayer_SetByte1C, obj, arg4);
        }
        ctx->gpr[3] = g_u32(ctx, self + PLAYER_STATUS_OBJ);
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800CBC34 PSO3_TObjPlayer_UpdateClassTable7C4 (21 instructions). Gets class id and the vf+0x40 value, then clamps the class skill level in the table at +0x7C4. */
void port_TObjPlayer_UpdateClassTable7C4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = guest_call(ctx, PSO3_TObjPlayer_GetClassId, self);
    /* Ask the player vtable for the skill level and clamp it in the class table. */
    const u32 vt = g_u32(ctx, self + OBJ_VTABLE);
    const u32 method = g_u32(ctx, vt + PLAYER_VF_SKILL_LEVEL);
    ctx->gpr[12] = method; ctx->ctr = method;
    const u32 level = guest_call(ctx, method, self);
    guest_call(ctx, PSO3_TForceOperate_SetClassSkillLevelClamped, self + PLAYER_CLASS_TABLE, level, ctx->gpr[31]);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800DC284 PSO3_PlayerSystem_Init (26 instructions). Allocates player objects, resets globals, loads motion data, lock-on cursor and footstamp. */
void port_PlayerSystem_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Object_NewAndAlloc);
    guest_call(ctx, PSO3_Global_Set55c4, 0);
    guest_call(ctx, PSO3_Global_Set55c0, 1);
    guest_call(ctx, PSO3_Global_Set55bc, 0);
    g_w32(ctx, SMALL_DATA(-0x55B4), 0);
    /* Load the player motion data into ARAM. */
    guest_call(ctx, PSO3_PlyMotionData_AllocDir);
    guest_call(ctx, PSO3_PlyMotionData_Open);
    guest_call(ctx, PSO3_PlyMotionData_CopyDir);
    guest_call(ctx, PSO3_PlyMotionData_UploadAram);
    guest_call(ctx, PSO3_PlyMotionData_Close);
    /* Lock-on cursor model and footstamp graphics. */
    guest_call(ctx, PSO3_LockOnCursor_LoadModel);
    guest_call(ctx, PSO3_LoadPlayerFootstampGvm);
    guest_call(ctx, PSO3_Bits32_ClearViaThunk5);
    g_w32(ctx, G_PLAYER_ITEM_ID_FLAGS, 0);
    port_frame_leave(ctx, 0x10);
}

/** 800DE510 PSO3_PlayerAct_PhotonChair_Update (35 instructions). Steers the angle at [self+0x60], moves along the normalised direction at self+0x308 and applies velocity when the move is not blocked. */
void port_PlayerAct_PhotonChair_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* Steer the facing angle towards the target (angle step written to the stack slot). */
    u32 r = guest_call(ctx, PSO3_Object_ProcessSub34cC, self);
    r = guest_call(ctx, PSO3_Angle_ApproachStep, self, g_u32(ctx, self + PHOTON_CHAIR_ANGLE), r, sp + STK_BUF);
    g_w32(ctx, self + PHOTON_CHAIR_ANGLE, r);
    /* Normalise the move direction. */
    guest_call(ctx, PSO3_Vec3_NormalizeOrZero, self + PHOTON_CHAIR_DIR);
    /* f32 0.04 (r2-0x690C): a length below this means no movement. */
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x690C));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[0]));
    if (ctx->fpr[1] < ctx->fpr[0]) {
        guest_call(ctx, PSO3_TObjPlayer_ClearVelocity, self);
    } else {
        guest_call(ctx, PSO3_Nj_SinCos_Thunk2, g_u32(ctx, self + PHOTON_CHAIR_ANGLE), self + PHOTON_CHAIR_DIR);
    }
    /* Apply the velocity only when the collision move did not block. */
    if (guest_call(ctx, PSO3_TObjPlayer_TryMoveWithCollision, self) == 0) guest_call(ctx, PSO3_TObjPlayer_ApplyVelocity, self);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 800DEC94 PSO3_TObjPlayer_Action18_PhotonChair (31 instructions). Jump-table dispatch on (s16)arg4 (0..8) to the PhotonChair action handlers. */
void port_TObjPlayer_Action18_PhotonChair(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 idx = (u32)(s32)(s16)ctx->gpr[4];
    const u32 base = PHOTON_CHAIR_ACTION_TABLE;
    /* Only indices 0..8 are valid; each jump table entry is a handler address. */
    if (idx <= 8) {
        const u32 target = g_u32(ctx, base + idx * 4);
        ctx->gpr[4] = base; /* the original leaves the table base in r4 */
        ctx->gpr[0] = target;
        ctx->ctr = target;
        switch (target) {
        case 0x800DECC4u: guest_call(ctx, PSO3_PlayerAct_PhotonChair_Interrupt, self, base, arg5); break;
        case 0x800DECCCu: guest_call(ctx, PSO3_PlayerAct_PhotonChair_Control, self, base, arg5); break;
        case 0x800DECD4u: guest_call(ctx, PSO3_PlayerAct_PhotonChair_Stop, self, base, arg5); break;
        case 0x800DECDCu: guest_call(ctx, PSO3_Stub_Nop_DR, self, base, arg5); break;
        case 0x800DECE4u: guest_call(ctx, PSO3_PlayerAct_PhotonChair_Request, self, base, arg5); break;
        case 0x800DECECu: guest_call(ctx, PSO3_PlayerAct_PhotonChair_Begin, self, base, arg5); break;
        case 0x800DECF4u: guest_call(ctx, PSO3_PlayerAct_PhotonChair_Update, self, base, arg5); break;
        case 0x800DECFCu: guest_call(ctx, PSO3_PlayerAct_PhotonChair_End, self, base, arg5); break;
        default: break; /* CHECK: jump table entry other than the 8 handlers (ded00 = return) */
        }
    } /* CHECK: bctr table at 0x80450BC8 read at run time; callee r4 is the table base, r0 clobbered */
    port_frame_leave(ctx, 0x10);
}

/** 800EC08C PSO3_TObjPlayer_ByteSwapSubHeaderAndSendM (19 instructions). Clears flags, builds a kind-3b record on the stack from the halfword at self+0 and sends it. */
void port_TObjPlayer_ByteSwapSubHeaderAndSendM(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Flags_AndNot_Thunk7, self);
    guest_call(ctx, PSO3_Struct_Clear2WordsF, self + 0x4C);
    guest_call(ctx, PSO3_Record_InitKind3b, sp + STK_BUF);
    g_w16(ctx, sp + STK_BUF_HALF, g_u16(ctx, self));
    guest_call(ctx, PSO3_TObjPlayer_ByteSwapSubHeaderAndSendC, sp + STK_BUF);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 800F3E90 PSO3_Object_ReleaseSub44 (13 instructions). Calls the no-op stub on the sub-object at +0x44, returns self. */
void port_Object_ReleaseSub44(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Stub_Nop_CF, self + PLAYER_SUB44);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801159EC PSO3_CharFile_Write (24 instructions). Stores the global byte; if < 2, writes the memory-card file, else returns -1. */
void port_CharFile_Write(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 value = (u32)(s32)(s8)guest_call(ctx, PSO3_GetGlobalByte5E38);
    ctx->gpr[3] = value;
    g_w32(ctx, G_CARD_CHAR_SLOT, value);
    if ((s32)value >= 2) {
        ctx->gpr[3] = 0xFFFFFFFFu;
    } else {
        guest_call(ctx, PSO3_Global_Set4aec, value);
        g_w32(ctx, G_QVM_G_WRITING, 1);
        guest_call(ctx, PSO3_MemCard_WriteFile, g_u32(ctx, G_CARD_CHAR_SLOT), G_CF_FILE_REC /* lis -0x7fbb; addi 0x5290 */,
                   g_u32(ctx, G_CARD_READ_SIZE), g_u32(ctx, G_SD_CARD_FILE_BLOCKS));
    }
    port_frame_leave(ctx, 0x10);
}

/** 80194BF0 PSO3_RelChunkHdr_GetCount (9 instructions). Tail-style call of ReadBE32 on self+0x10. */
void port_RelChunkHdr_GetCount(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_ReadBE32_b, self, self + RELCHUNK_COUNT_SRC);
    port_frame_leave(ctx, 0x10);
}

/** 80194CAC PSO3_ReadBE32_bViaThunk (15 instructions). self[1] = self[2] + ReadBE32_b(self[0]). */
void port_ReadBE32_bViaThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 r = guest_call(ctx, PSO3_ReadBE32_b_Thunk, g_u32(ctx, self));
    g_w32(ctx, self + RELCHUNK_BASE_PTR, g_u32(ctx, self + RELCHUNK_BUFFER) + r);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80194D58 PSO3_RelChunkFile_FreeBuffer (16 instructions). Deletes the buffer at +8 and clears the pointer. */
void port_RelChunkFile_FreeBuffer(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 buf = g_u32(ctx, self + RELCHUNK_BUFFER);
    ctx->gpr[3] = buf;
    if (buf != 0) {
        guest_call(ctx, PSO3_OperatorDelete_800A546C, buf);
        ctx->gpr[0] = 0;
        g_w32(ctx, self + RELCHUNK_BUFFER, 0);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80194D98 PSO3_RelChunkFile_AllocBuffer (22 instructions). Allocates the buffer at self+8; on failure sets error 4 and returns 0, else 1. */
void port_RelChunkFile_AllocBuffer(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 size = guest_call(ctx, PSO3_Object_GetC, self);
    const u32 buf = guest_call(ctx, PSO3_OperatorNew_800A5494, size);
    g_w32(ctx, self + RELCHUNK_BUFFER, buf);
    if (g_u32(ctx, self + RELCHUNK_BUFFER) == 0) {
        guest_call(ctx, PSO3_RelChunkFile_SetError, self, 4);
        ctx->gpr[3] = 0;
    } else {
        ctx->gpr[3] = 1;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80194E74 PSO3_RelChunkFile_QuerySize (23 instructions). Stores the size of file arg4 at +0xC; sets error 1 and returns 0 if the test fails, else 1. */
void port_RelChunkFile_QuerySize(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    g_w32(ctx, self + RELCHUNK_SIZE, guest_call(ctx, PSO3_File_GetSizeImpl, arg4));
    if (guest_call(ctx, PSO3_Object_TestC, self) == 0) {
        guest_call(ctx, PSO3_RelChunkFile_SetError, self, 1);
        ctx->gpr[3] = 0;
    } else {
        ctx->gpr[3] = 1;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80194ED0 PSO3_RelChunkFile_Reset (22 instructions). Zeroes +0/+4, the 0x20 bytes at +0x1C, and +8/+0xC/+0x14/+0x18. */
void port_RelChunkFile_Reset(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Clear every member. */
    g_w32(ctx, self, 0);
    g_w32(ctx, self + RELCHUNK_BASE_PTR, 0);
    guest_call(ctx, SDK_memset, self + RELCHUNK_TABLE, 0, 0x20);
    ctx->gpr[0] = 0;
    g_w32(ctx, self + RELCHUNK_BUFFER, 0);
    g_w32(ctx, self + RELCHUNK_SIZE, 0);
    g_w32(ctx, self + RELCHUNK_LOADED, 0);
    g_w32(ctx, self + 0x18, 0);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80194F28 PSO3_TRelChunkFile_Dtor (18 instructions). Resets the vtable at +0x3c and frees the object when the delete flag (s16 r4) is > 0; returns self. */
void port_TRelChunkFile_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Reset the vtable pointer; free the object when the delete flag is set. */
    if (self != 0) {
        g_w32(ctx, self + RELCHUNK_VTABLE, RELCHUNK_VTABLE_VALUE);
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8019D308 PSO3_CharSave_CreateNewCharacter (26 instructions). Stores the slot byte, copies the item record, inits the stats; returns 1. */
void port_CharSave_CreateNewCharacter(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5], d = ctx->gpr[6], e = ctx->gpr[7];
    const u32 old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = b; ctx->gpr[31] = e; ctx->gpr[27] = a; ctx->gpr[29] = c; ctx->gpr[30] = d;
    g_w8(ctx, e, b);
    const u32 ptr = guest_call(ctx, PSO3_TObjPlayer_GetPtr4, e);
    guest_call(ctx, PSO3_TItem_CopyItemRecord_ThunkA, b, c, ptr);
    guest_call(ctx, PSO3_ChrCreate_InitStats, a, e, d);
    ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    ctx->gpr[3] = 1;
    port_frame_leave(ctx, 0x20);
}

/** 801AE7F8 PSO3_TAdChrSelASlotGC_Ctor (24 instructions). Base ctor, sets vtable and class pointer, clears members, creates the player loader. */
void port_TAdChrSelASlotGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4, arg5);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdChrSelASlotGC);
    g_w32(ctx, self, g_u32(ctx, G_CLASSDESC_TADCHRSELASLOTGC));
    guest_call(ctx, PSO3_TAdChrSelASlotGC_ClearMembers, self, arg5);
    guest_call(ctx, PSO3_TAdChrSelASlotGC_CreatePlayerLoader, self, arg5);
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801AE858 PSO3_TAdChrSelASlot_GetOrCreate (26 instructions). Returns the cached slot object in r13-0x4CE8, creating (0x80 bytes) and caching it on first use. */
void port_TAdChrSelASlot_GetOrCreate(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = a3;
    ctx->gpr[31] = a4;
    u32 obj = g_u32(ctx, G_ASLOT_GLOBAL);
    if (obj) {
        ctx->gpr[3] = obj;
    } else {
        obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x80);
        if (obj) obj = guest_call(ctx, PSO3_TAdChrSelASlotGC_Ctor, obj, a3, a4);
        g_w32(ctx, G_ASLOT_GLOBAL, obj);
        ctx->gpr[3] = obj;
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801CCFEC PSO3_TObjPlayer_GetIfState2 (19 instructions). Looks up the player by (u16)arg3; if found and its state is not 2, calls GetPosAndU16(player, -1). */
void port_TObjPlayer_GetIfState2(CPUState* ctx) {
    const u32 slot = ctx->gpr[3] & 0xFFFF;
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = slot;
    const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, slot);
    ctx->gpr[31] = player;
    if (player != 0) {
        if (guest_call(ctx, PSO3_TObjPlayer_IsState324Eq2, player) == 0)
            guest_call(ctx, PSO3_TObjPlayer_GetPosAndU16, player, 0xFFFFFFFFu);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80219594 PSO3_Object_CallVf12ForPlayerTeam (24 instructions). For 4 players calls TObject_CallVf12(self,-1) then Battle_GetPlayerTeam(.., i); counts results != -1. */
void port_Object_CallVf12ForPlayerTeam(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    u32 count = 0, i = 0;
    ctx->gpr[30] = count;
    ctx->gpr[31] = i;
    do {
        ctx->gpr[3] = guest_call(ctx, PSO3_TObject_CallVf12_801DD254, self, 0xFFFFFFFFu);
        const u32 team = guest_call(ctx, PSO3_Battle_GetPlayerTeam_801EF394, ctx->gpr[3], i);
        if ((s32)team != -1) { count++; ctx->gpr[30] = count; }
        i++;
        ctx->gpr[31] = i;
    } while ((s32)i < 4);
    ctx->gpr[3] = count;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80225D28 PSO3_DebugLog_FileLine (22 instructions). sprintf a line from the file name and a number, then OSReport it. */
void port_DebugLog_FileLine(CPUState* ctx) {
    const u32 file = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x90);
    ctx->gpr[31] = file;
    const u32 line = guest_call(ctx, DEBUG_GET_LINE_FN, 0);
    ctx->cr &= ~0x02000000u;
    /* Format "file(line)" into the stack buffer and print it. */
    guest_call(ctx, SDK_sprintf, sp + STK_BUF, DEBUG_LINE_FORMAT, file, line);
    ctx->cr &= ~0x02000000u;
    guest_call(ctx, SDK_OSReport, sp + STK_BUF);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x90);
}

/** 802392DC PSO3_TObjPlayer_CopySubHeaderViaThunk3 (19 instructions). Thunk call, then copies words 2..4 from src. */
void port_TObjPlayer_CopySubHeaderViaThunk3(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    guest_call(ctx, PSO3_TObjPlayer_CopySubHeader_Thunk3, self, arg4);
    g_w32(ctx, self + 8, g_u32(ctx, arg4 + 8));
    g_w32(ctx, self + 0x0C, g_u32(ctx, arg4 + 0x0C));
    g_w32(ctx, self + 0x10, g_u32(ctx, arg4 + 0x10));
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8023C824 PSO3_Player_RefillHandAndPublish (28 instructions). Rebuilds the deck order, clears six halfwords at +0x62.. to 0xFFFF, refills the hand to 5 and publishes state. */
void port_Player_RefillHandAndPublish(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Deck_MakeCardHandle_Thunk, g_u32(ctx, self + PLAYER_DECK));
    guest_call(ctx, PSO3_Deck_RebuildOrder, g_u32(ctx, self + PLAYER_DECK));
    /* Empty the six hand slots (0xFFFF). */
    for (u32 i = 0; i < 6; i++) g_w16(ctx, self + PLAYER_HAND_IDS + i * 2, 0xFFFF);
    /* Draw back up to 5 cards and publish. */
    guest_call(ctx, PSO3_Player_RefillHand, self, 5);
    guest_call(ctx, PSO3_Player_PublishState_8023BD98, self, 0);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8023E610 PSO3_Battle_SendAllPlayerSummaries (40 instructions). Builds 4 x 0x28-byte player summaries at sp+8 (copy or zero), byte-swaps and sends the event packet. */
void port_Battle_SendAllPlayerSummaries(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0xD0);
    ctx->gpr[27] = self;
    guest_call(ctx, PSO3_GetGlobalByte6CCC_Thunk10, sp + STK_BUF);
    const u32 buf = sp + STK_BUF;
    ctx->gpr[29] = buf;
    /* Per seat: copy the player summary, or zero it when the seat is empty. */
    for (u32 i = 0; i < 4; i++) {
        const u32 player = g_u32(ctx, self + BATTLE_PLAYERS + i * 4);
        const u32 dst = buf + (i * 0x28 + 8);
        ctx->gpr[28] = i; ctx->gpr[30] = i * 4; ctx->gpr[31] = i * 0x28;
        ctx->gpr[4] = player;
        if (player != 0) guest_call(ctx, PSO3_Struct28_Copy, dst, player + BATTLE_PLAYER_SUMMARY);
        else guest_call(ctx, SDK_memset, dst, 0, 0x28);
    }
    /* Byte-swap the packet and send it. */
    guest_call(ctx, PSO3_ByteSwap16At2And16Alt48, sp + STK_BUF);
    guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, self, sp + STK_BUF);
    ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0xD0);
}

/** 8023FBF4 PSO3_Battle_PublishAllPlayers (23 instructions). Calls PublishState(player, arg4) for each of the 4 non-null player slots at +0xE00. */
void port_Battle_PublishAllPlayers(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self; ctx->gpr[29] = arg4;
    /* Publish the state of every seated player. */
    for (u32 i = 0; i < 4; i++) {
        const u32 player = g_u32(ctx, self + BATTLE_PLAYERS + i * 4);
        ctx->gpr[30] = i; ctx->gpr[31] = i * 4;
        ctx->gpr[3] = player;
        if (player != 0) {
            ctx->gpr[4] = arg4;
            guest_call(ctx, PSO3_Player_PublishState_8023BD98, player, arg4);
        }
    }
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80241294 PSO3_Player_PublishState_Thunk (23 instructions). Calls PublishState(player, arg4) for each non-null player pointer in the four slots at +0xE00. */
void port_Player_PublishState_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    ctx->gpr[29] = arg4;
    /* Publish the state of every seated player. */
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[3] = g_u32(ctx, self + BATTLE_PLAYERS + i * 4);
        if (ctx->gpr[3]) guest_call(ctx, PSO3_Player_PublishState_8023BD98, ctx->gpr[3], arg4);
    }
    ctx->gpr[28] = old28;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8024216C PSO3_Player_TickSkipAndRemove (23 instructions). Ticks skip state for each of 4 non-null entries at +0xE00, then removes destroyed cards. */
void port_Player_TickSkipAndRemove(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    /* Tick the skip state of every seated player. */
    for (u32 i = 0; (s32)i < 4; i++) {
        ctx->gpr[30] = i;
        ctx->gpr[31] = i * 4;
        const u32 entry = g_u32(ctx, self + BATTLE_PLAYERS + i * 4);
        ctx->gpr[3] = entry;
        if (entry) guest_call(ctx, PSO3_Player_TickSkipState, entry);
    }
    /* Then remove destroyed cards and send the update. */
    guest_call(ctx, PSO3_CardSet_RemoveDestroyedAndSend, self);
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 802726AC PSO3_TObjNpcWalkingMeka_Hero_Create (26 instructions). Allocates a TObjControl (0x20) and a Hero object (0x3C0) and constructs them. */
void port_TObjNpcWalkingMeka_Hero_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Allocate a control object (0x20 bytes) and the NPC, constructing both; r30 keeps the argument. */
    ctx->gpr[30] = arg;
    u32 ctrl = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x20);
    ctx->gpr[31] = ctrl;
    if (ctrl) {
        ctrl = guest_call(ctx, PSO3_TObjControl_Ctor, ctrl, g_u32(ctx, CONTROL_CLASS_PTR));
        ctx->gpr[31] = ctrl;
    }
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x3C0);
    if (obj) obj = guest_call(ctx, PSO3_TObjNpcWalkingMeka_Hero_Ctor, obj, ctrl, arg);
    /* Return the NPC (0 if the allocation failed). */
    ctx->gpr[3] = obj;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8028B014 PSO3_TPlayerUpdater_Dtor (22 instructions). If self non-null: set vtable, run string-layout dtor, free when flags (s16) > 0; returns self. */
void port_TPlayerUpdater_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        ctx->gpr[5] = G_CARDRULER_HI; /* lis -0x7fb8 (left in r5: high half of the vtable address) */
        g_w32(ctx, self + OBJ_VTABLE, PLAYER_UPDATER_VTABLE);
        guest_call(ctx, PSO3_TWindowMenuStringLayout_Dtor, self, 0, G_CARDRULER_HI);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8028FD3C PSO3_TCCEntryCounterSequence_AllSeatsReady (23 instructions). 1 if none of the 4 seat bytes equals 4, else 0. */
void port_TCCEntryCounterSequence_AllSeatsReady(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 result = 1;
    /* A seat byte of 4 means not ready. */
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[31] = i;
        guest_call(ctx, PSO3_Struct_CopyByte, sp + STK_BUF, G_SHOP_SEAT_STATES + i);
        ctx->gpr[0] = g_u8(ctx, sp + STK_BUF);
        if (g_u8(ctx, sp + STK_BUF) == 4) { result = 0; break; }
    }
    ctx->gpr[3] = result;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80292194 PSO3_TReleaseWhenIdle_ReleaseWhenIdle (22 instructions). If the idle check is 0 and a key is held at +0x24, marks it in the list and resets +0x24/+0x28 to 0 and +0x20 to 2. */
void port_TReleaseWhenIdle_ReleaseWhenIdle(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 chk = guest_call(ctx, PSO3_Object_Check20Is1, self);
    if ((s32)chk == 0) {
        const u32 key = g_u32(ctx, self + IDLE_KEY);
        ctx->gpr[3] = key;
        if (key) {
            guest_call(ctx, PSO3_List_MarkByKey_8004D720, key);
            ctx->gpr[3] = 0;
            g_w32(ctx, self + IDLE_KEY, 0);
            g_w32(ctx, self + IDLE_AUX, 0);
            g_w32(ctx, self + IDLE_STATE, 2);
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802A4384 PSO3_Net_SendToPlayerOrLoopback_Thunk4 (26 instructions). Records the value for a slot, or forwards to Thunk3 when loopback applies. */
void port_Net_SendToPlayerOrLoopback_Thunk4_a98(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Slot comes from the signed halfword at arg4 + 6. */
    const u32 slot = (u32)(s32)g_s16(ctx, arg4 + 6);
    const u32 entry = self + (slot << 2);
    ctx->gpr[7] = slot;
    ctx->gpr[5] = entry;
    if (g_u32(ctx, entry + TSRV_ANS) == 4) {
        g_w32(ctx, entry + TSRV_ANS, g_u16(ctx, arg4 + 2));
    } else {
        const u32 other = g_u32(ctx, entry + TSRV_REQ);
        ctx->gpr[5] = other;
        if (other != 4 && g_u32(ctx, G_GAME_HUD_SEAT) == g_u32(ctx, G_HUD_SEAT_OTHER)) {
            const u32 w = g_u16(ctx, arg4 + 2);
            ctx->gpr[6] = w;
            guest_call(ctx, PSO3_Net_SendToPlayerOrLoopback_Thunk3, self, slot, other, w);
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 802A6618 PSO3_TCCAdObjChrPlayer_Ctor (32 instructions). Sets vtable and zeroed fields, allocates 0xC00 buffer, creates the status UI and sets the pose by mode. */
void port_TCCAdObjChrPlayer_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    ctx->gpr[5] = g_u32(ctx, SMALL_DATA(-0x6A70));
    g_w32(ctx, self, ctx->gpr[5]);
    ctx->gpr[0] = 0;
    g_w32(ctx, self + 0xFC, 0);
    g_w32(ctx, self + 0x100, 0);
    g_w32(ctx, self + 0x110, 0);
    g_w32(ctx, self + CHRPLAYER_MODE, arg4);
    g_w32(ctx, self + 0x188, 0);
    g_w32(ctx, self + 0x18C, 0);
    g_w32(ctx, self + CHRPLAYER_BUFFER, guest_call(ctx, PSO3_OperatorNew_800A5494, 0xC00));
    if (guest_call(ctx, PSO3_TAdPlyStatusGC_Create, self, arg4) != 0) guest_call(ctx, PSO3_TAdDrawLineTask_SetFlag4);
    guest_call(ctx, PSO3_TCCAdObjChrPlayer_SetPoseByMode, self, g_u32(ctx, self + CHRPLAYER_MODE));
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802A952C PSO3_TCCEntryCounterSequence_StartForLocalPlayer (30 instructions). Byte-swaps record, and in a card battle for a non-local owner with valid record/table entry starts the sequence. */
void port_TCCEntryCounterSequence_StartForLocalPlayer(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16At2And16Alt14, self);
    if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) == 0) { ctx->gpr[3] = 0; goto done; }
    {
        const s32 local = (s16)guest_call(ctx, PSO3_Battle_GetLocalPlayerIndex);
        ctx->gpr[3] = (u32)local;
        if ((s32)g_s8(ctx, self + 5) == local) goto done;
    }
    if (guest_call(ctx, PSO3_Record_ValidateRanges, self) == 0) { ctx->gpr[3] = 0; goto done; }
    if (guest_call(ctx, PSO3_Table_TestEntry, self) == 0) { ctx->gpr[3] = 0; goto done; }
    guest_call(ctx, PSO3_TCCEntryCounterSequence_StartForPlayer, self);
done:
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802A9F38 PSO3_TObjPlayer_CopySubHeaderViaThunk4 (33 instructions). Thunk4 copy of the sub header, then copies the fields at +8..+0x13 from src; returns self. */
void port_TObjPlayer_CopySubHeaderViaThunk4(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = src;
    guest_call(ctx, PSO3_TObjPlayer_CopySubHeader_Thunk4, self, src);
    g_w16(ctx, self + 8, (u16)g_s16(ctx, src + 8));
    g_w16(ctx, self + 0xA, (u16)g_s16(ctx, src + 0xA));
    for (u32 o = 0xC; o <= 0x13; o++) g_w8(ctx, self + o, g_u8(ctx, src + o));
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802E7900 PSO3_TObjNpcHeroGovernor_Create (26 instructions). Allocates a control object (0x20) and the governor (0x3B8); returns the governor or 0. */
void port_TObjNpcHeroGovernor_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Allocate a control object (0x20 bytes) and the NPC, constructing both; r30 keeps the argument. */
    ctx->gpr[30] = self;
    u32 ctl = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x20);
    ctx->gpr[31] = ctl;
    if (ctl != 0) {
        ctl = guest_call(ctx, PSO3_TObjControl_Ctor, ctl, g_u32(ctx, CONTROL_CLASS_PTR));
        ctx->gpr[31] = ctl;
    }
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x3B8);
    if (obj != 0) obj = guest_call(ctx, PSO3_TObjNpcHeroGovernor_Ctor, obj, ctl, self);
    /* Return the NPC (0 if the allocation failed). */
    ctx->gpr[3] = obj;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802E7A94 PSO3_TObjNpcHeroGovernor_Ctor (36 instructions). Group-B NPC ctor, sets vtable/class, calls vf+0x144, resets positions, loads BinModel entries, init defaults. */
void port_TObjNpcHeroGovernor_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    /* Base NPC constructor. */
    guest_call(ctx, PSO3_TNpcGroupB_Ctor, self, arg4, arg5);
    /* Install this class's vtable and class pointer. */
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjNpcHeroGovernor);
    g_w32(ctx, self, g_u32(ctx, G_TOBJ_NPC_HERO_GOVERNOR_VTABLE_PTR));
    const u32 vt = g_u32(ctx, self + OBJ_VTABLE);
    const u32 method = g_u32(ctx, vt + NPC_VF_INIT);
    ctx->gpr[12] = method; ctx->ctr = method;
    /* Call the virtual init at vtable slot NPC_VF_INIT. */
    guest_call(ctx, method, self, arg5);
    /* Reset the remembered previous positions. */
    guest_call(ctx, PSO3_TObjEnemyBase_ResetPrevPositions, self);
    g_w32(ctx, self + NPC_MODEL_ENTRY, guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, G_NPC_HERO_BODY_BML), 0));
    g_w32(ctx, self + NPC_MODEL_AUX, guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, G_NPC_HERO_BODY_BML), 0));
    /* Default NPC stats, volumes and editor parameters. */
    guest_call(ctx, PSO3_TObjNpcBase_InitDefaults, self);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802F1EAC PSO3_File_Read_Thunk (24 instructions). Reads a file into self (arg4 = file), then applies base offsets to each table entry listed after the count. */
void port_File_Read_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    guest_call(ctx, PSO3_File_Read_8004D528, arg4, self);
    /* The file starts with a count and offsets; apply the base to each listed table. */
    const s32 count = g_s32(ctx, self);
    u32 p = self + 4;
    ctx->gpr[30] = (u32)count;
    ctx->gpr[31] = p;
    ctx->gpr[29] = 0;
    for (s32 i = 0; i < count; i++) {
        ctx->gpr[29] = (u32)i;
        ctx->gpr[31] = p;
        guest_call(ctx, PSO3_Table_ApplyBaseOffsets, self + g_u32(ctx, p));
        p += 4;
    }
    ctx->gpr[28] = old28;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 802F548C PSO3_TObjNpcHeroAide_Create (26 instructions). Allocates the control object and the 0x3B8-byte HeroAide object; returns it (0 if allocation failed). */
void port_TObjNpcHeroAide_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Allocate a control object (0x20 bytes) and the NPC, constructing both; r30 keeps the argument. */
    ctx->gpr[30] = self;
    u32 ctl = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x20);
    ctx->gpr[31] = ctl;
    if (ctl != 0) {
        ctl = guest_call(ctx, PSO3_TObjControl_Ctor, ctl, g_u32(ctx, CONTROL_CLASS_PTR));
        ctx->gpr[31] = ctl;
    }
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x3B8);
    if (obj != 0) obj = guest_call(ctx, PSO3_TObjNpcHeroAide_Ctor, obj, ctl, self);
    ctx->gpr[0] = obj;
    /* Return the NPC (0 if the allocation failed). */
    ctx->gpr[3] = obj;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802F5620 PSO3_TObjNpcHeroAide_Ctor (36 instructions). Base ctor, vtable and class ptr, virtual init (slot 0x144), model lookups, then NPC defaults; returns self. */
void port_TObjNpcHeroAide_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    /* Base NPC constructor. */
    guest_call(ctx, PSO3_TNpcGroupB_Ctor, self, arg4, arg5);
    /* Install this class's vtable and class pointer. */
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjNpcHeroAide);
    g_w32(ctx, self, g_u32(ctx, G_TOBJ_NPC_HERO_AIDE_VTABLE_PTR));
    ctx->gpr[12] = g_u32(ctx, self + OBJ_VTABLE);
    const u32 method = g_u32(ctx, ctx->gpr[12] + NPC_VF_INIT);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    /* Call the virtual init at vtable slot NPC_VF_INIT. */
    guest_call(ctx, method, self, arg5);
    /* Reset the remembered previous positions. */
    guest_call(ctx, PSO3_TObjEnemyBase_ResetPrevPositions, self);
    g_w32(ctx, self + NPC_MODEL_ENTRY, guest_call(ctx, PSO3_TObjNpcHeroAide_GetModelEntry, self, g_u32(ctx, self + NPC_VARIANT)));
    g_w32(ctx, self + NPC_MODEL_AUX, guest_call(ctx, PSO3_TObjNpcHeroAide_GetModelAux, self, g_u32(ctx, self + NPC_VARIANT)));
    /* Default NPC stats, volumes and editor parameters. */
    guest_call(ctx, PSO3_TObjNpcBase_InitDefaults, self);
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802FCC94 PSO3_TObjNpcSecretaryBase_Create (26 instructions). Allocates the 0x20-byte control object, then the 0x3B8-byte secretary object constructed with it. */
void port_TObjNpcSecretaryBase_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Allocate a control object (0x20 bytes) and the NPC, constructing both; r30 keeps the argument. */
    ctx->gpr[30] = arg;
    u32 ctl = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x20);
    ctx->gpr[31] = ctl;
    if (ctl) {
        ctl = guest_call(ctx, PSO3_TObjControl_Ctor, ctl, g_u32(ctx, CONTROL_CLASS_PTR));
        ctx->gpr[31] = ctl;
    }
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x3B8);
    if (obj) obj = guest_call(ctx, PSO3_TObjNpcSecretaryBase_Ctor, obj, ctl, arg);
    /* Return the NPC (0 if the allocation failed). */
    ctx->gpr[3] = obj;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802FCDE0 PSO3_TObjNpcSecretaryBase_Ctor (36 instructions). Base ctor, sets vtable and globals, virtual init (+0x144), copies two values from the global table. */
void port_TObjNpcSecretaryBase_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    /* Base NPC constructor. */
    guest_call(ctx, PSO3_TNpcGroupA_Ctor, self, arg4, arg5);
    /* Install this class's vtable and class pointer. */
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjNpcSecretaryBase);
    g_w32(ctx, self, g_u32(ctx, G_TOBJ_NPC_SECRETARY_BASE_VTABLE_PTR));
    const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + NPC_VF_INIT);
    ctx->gpr[12] = method; ctx->ctr = method;
    /* Call the virtual init at vtable slot NPC_VF_INIT. */
    guest_call(ctx, method, self, arg5);
    /* Reset the remembered previous positions. */
    guest_call(ctx, PSO3_TObjEnemyBase_ResetPrevPositions, self);
    u32 tbl = g_u32(ctx, g_u32(ctx, G_NPC_SECRETARY_BINMODEL) + BINMODEL_TEXTURES);
    g_w32(ctx, self + NPC_MODEL_ENTRY, g_u32(ctx, tbl + BINTEX_DATA));
    tbl = g_u32(ctx, g_u32(ctx, G_NPC_SECRETARY_BINMODEL) + BINMODEL_TEXTURES);
    g_w32(ctx, self + NPC_MODEL_AUX, g_u32(ctx, tbl + BINTEX_OBJECT));
    ctx->gpr[0] = g_u32(ctx, tbl + BINTEX_OBJECT);
    /* Default NPC stats, volumes and editor parameters. */
    guest_call(ctx, PSO3_TObjNpcBase_InitDefaults, self, tbl);
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}
