/* Batch60 readable ports: texture/model release and init, motion tables, dtors, load requests (temp/audit_1108/b60) (pso_ep3_ports_batch60.md). */
#include "port.h"
static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }


/* Field offsets of game objects used below. */
enum {
    OBJ_VTABLE = 0x18,            /* TObject: pointer to the vtable */
    LOADREQ_STATE = 0x2C,         /* TChCr load request: 0 = start load, 1 = update load */
    LOADREQ_COUNTER = 0x70,       /* TChCr load request: frames left, deleted when it goes below 0 */
    PLAYER_FLAGS = 0x30,          /* TObjPlayer: flag word (0x10000 = skip the stop handling) */
    PLAYER_ACTION = 0x326,        /* TObjPlayer: s16 current action id (passed to DoAction on begin) */
    PLAYER_ACTION_ARG = 0xB8,     /* TObjPlayer: s16 optional argument of the current action */
    PLAYER_STATE = 0x33C,         /* TObjPlayer: animation state (0x10 = animation state begun) */
    PLAYER_MOTION = 0x5F0,        /* TObjPlayer: embedded motion record */
    OPTCTRL_OUTPUT_MODE = 0x20,   /* TWindowOptionCtrl: s16 chosen sound output mode */
    AFSREQ_SHARED = 0x34,         /* TChCrLoadAfsTextureReq: -> the word the shared load updates */
    AFSREQ_MASK = 0x6C,           /* TChCrLoadAfsTextureReq: bit mask cleared in the shared word */
    STK_TEX_INFO = 8,             /* texture info built by SysInit_ShadowTex_Init */
    STK_RECORD = 8                /* 52-byte record built by PlayerAct_AnimState_Request */
};

/* Small-data (r13) globals. */
#define BIN_MODEL_GLOBAL          G_ITEM_MODEL /* global bin model object */
#define OWNER3_TEXTURE            SMALL_DATA(-0x57BC) /* Texture_ReleaseByOwner3: texture */
#define OWNER3_FILECACHE          SMALL_DATA(-0x57C0) /* Texture_ReleaseByOwner3: file-cache entry */
#define OWNER2_TEXTURE            SMALL_DATA(-0x575C)
#define OWNER2_FILECACHE          SMALL_DATA(-0x5760)
#define OWNERD_TEXTURE            SMALL_DATA(-0x5714)
#define OWNERD_FILECACHE          SMALL_DATA(-0x5718)
#define OWNERC_TEXTURE            SMALL_DATA(-0x570c)
#define OWNERC_FILECACHE          SMALL_DATA(-0x5710)
#define OWNERB_TEXTURE            SMALL_DATA(-0x5704)
#define OWNERB_FILECACHE          SMALL_DATA(-0x5708)
#define OWNERA_TEXTURE            SMALL_DATA(-0x56FC)
#define OWNERA_FILECACHE          SMALL_DATA(-0x5700)
#define TEXT_SHOP_FILECACHE       SMALL_DATA(-0x5160) /* text shop file-cache entry */
#define CMCHAR_MOTION_OBJ         G_CM_SELF /* TObjMotion of the character-model scene */
#define CMCHAR_LOAD_SOURCE        G_CHCR_OBJECT_STATE_8057D038 /* TCMCharacter providing the load phase */
#define DEFERRED_LIST_SINGLETON   SMALL_DATA(-0x4BA0) /* the one TDeferredRenderList */
#define PLAYERTEX_BLOCK_B         G_PLAYERTEX_BLOCK_B /* 0xE0-byte block */
#define PLAYERTEX_BLOCK_A         SMALL_DATA(-0x4070) /* 0x198-byte block */
#define FLYMEKA_DARK_MODEL        G_FLYMEKA_DARK_MODEL
#define FLYMEKA_HERO_MODEL        G_FLYMEKA_HERO_MODEL
#define PIGEON_MODEL              G_PIGEON_MODEL
#define RAINBOW_MODEL             SMALL_DATA(-0x49c8)
#define BUTTERFLY_MODEL           SMALL_DATA(-0x49C0)
#define TEXT_FALLBACK_STRING      SMALL_DATA(-0x6780) /* returned for an out-of-range text index */
#define F32_NEG_64                (GUEST_R2 - 0x57E0) /* f32 -64.0: window icon draw offset */

/* Data tables / addresses. */
#define MOTION_SET_TABLE          G_MOTION_SET_TABLE /* per class group: row of motion sets */
#define MOTION_TABLE_FOR_MODE     G_MOTION_TABLE_FOR_MODE /* per mode: pointer to a motion table */
#define STRING_ID_TABLE           G_STRING_ID_TABLE /* text ids, 8 entries + fallback */

/** 80032030 PSO3_SysInit_ShadowTex_Term (13 instructions). Releases the shadow texture if its object has a nonzero field at +8. */
void port_SysInit_ShadowTex_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* The shadow texture list lives in a global; its object may be absent. */
    const u32 slot = G_SHADOW_TEX_LIST; /* lis -0x7fbd (0x80430000); lwzu +0x6160 */
    const u32 obj = g_u32(ctx, slot);
    ctx->gpr[3] = slot;
    ctx->gpr[4] = obj;
    if (g_u32(ctx, obj + 8) != 0) guest_call(ctx, PSO3_Nj_ReleaseTexture_803887F4, slot, obj);
    port_frame_leave(ctx, 0x10);
}

/** 80032064 PSO3_SysInit_ShadowTex_Init (25 instructions). Builds a 256x256 texture info, names it and registers the shadow texture, clears a small-data word. */
void port_SysInit_ShadowTex_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* Describe a 256x256 texture, name it, register it. */
    guest_call(ctx, PSO3_Nj_SetTextureInfo, sp + STK_TEX_INFO, 0, 2, 0x100, 0x100);
    const u32 tex = g_u32(ctx, G_SHADOW_TEX_LIST /* lis -0x7fbd; addi 0x6160 */);
    guest_call(ctx, PSO3_Nj_SetTextureName, tex, sp + STK_TEX_INFO, 0x2EE1, 0x08800000u /* lis 0x880 */);
    guest_call(ctx, 0x8038C3ACu, G_SHADOW_TEX_LIST /* lis -0x7fbd; addi 0x6160 */);
    ctx->gpr[0] = 0;
    g_w32(ctx, SMALL_DATA(-0x5CD0), 0);
    port_frame_leave(ctx, 0x30);
}

/** 80032778 PSO3_SysInit_FrameCopyTex_Init (11 instructions). Clears a flag byte and creates the frame-copy texture (arg 0). */
void port_SysInit_FrameCopyTex_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* Clear the screen-capture flags, then create the frame-copy texture. */
    ctx->gpr[0] = 0;
    g_w8(ctx, G_GAME_SCREEN_CAPTURE_FLAGS, 0);
    guest_call(ctx, PSO3_Gfx_CreateFrameCopyTex, 0);
    port_frame_leave(ctx, 0x10);
}

/* IsTextEntryNonEmpty fields (named in readability round 3). */
enum {
    TEXTENTRY_FLAGS = 0xA,   /* u8 flags, bit 0x80 set = entry is non-empty */
};

/** 80067BE0 PSO3_IsTextEntryNonEmpty (24 instructions). Returns 1 unless the lead-byte check hits, type is 2 or 4, or flag 0x80 at +0xA is clear. */
void port_IsTextEntryNonEmpty(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_Sjis_IsLeadByteRange, self) != 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 type = g_u8(ctx, self);
        if (type == 2 || type == 4 || (g_u8(ctx, self + TEXTENTRY_FLAGS) & 0x80) == 0) ctx->gpr[3] = 0;
        else ctx->gpr[3] = 1;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006B4F0 PSO3_BinModel_GetEntryWithMotion (29 instructions). Stores entry, aux0C and motion of the global bin model through three out-pointers (all must be non-null). */
void port_BinModel_GetEntryWithMotion(CPUState* ctx) {
    const u32 out0 = ctx->gpr[3], out1 = ctx->gpr[4], out2 = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = out0; ctx->gpr[30] = out1; ctx->gpr[31] = out2;
    if (out0 && out1 && out2) {
        g_w32(ctx, out0, guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, BIN_MODEL_GLOBAL), 1));
        g_w32(ctx, out1, guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, BIN_MODEL_GLOBAL), 0));
        g_w32(ctx, out2, guest_call(ctx, PSO3_BinModel_GetMotion, g_u32(ctx, BIN_MODEL_GLOBAL), 0));
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800A0E68 PSO3_TObjMotion_Dtor (22 instructions). Sets vtable, runs base dtor, frees self if flag (s16) > 0. */
void port_TObjMotion_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, 0x80440000u + 0x6E90u /* lis -0x7fbc; addi 0x6e90 = 0x80446E90 */);
        guest_call(ctx, PSO3_TObjFieldBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800A555C PSO3_Texture_ReleaseByOwner3 (21 instructions). Releases texture and file-cache owner pointers in small data and clears them. */
void port_Texture_ReleaseByOwner3(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 v = g_u32(ctx, OWNER3_TEXTURE);
    ctx->gpr[3] = v;
    if (v != 0) {
        guest_call(ctx, PSO3_Nj_ReleaseTexture_803887F4, v);
        v = g_u32(ctx, OWNER3_TEXTURE);
        ctx->gpr[3] = v;
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, v);
        g_w32(ctx, OWNER3_TEXTURE, 0);
    }
    v = g_u32(ctx, OWNER3_FILECACHE);
    ctx->gpr[3] = v;
    if (v != 0) {
        guest_call(ctx, PSO3_FileCache_ReleaseByOwner, v);
        g_w32(ctx, OWNER3_FILECACHE, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 800A7F60 PSO3_Texture_ReleaseByOwner2 (21 instructions). Releases and frees the cached texture, then releases the file-cache entry, clearing both globals. */
void port_Texture_ReleaseByOwner2(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 p = g_u32(ctx, OWNER2_TEXTURE);
    ctx->gpr[3] = p;
    if (p) {
        guest_call(ctx, PSO3_Nj_ReleaseTexture_803887F4, p);
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, g_u32(ctx, OWNER2_TEXTURE));
        g_w32(ctx, OWNER2_TEXTURE, 0);
    }
    p = g_u32(ctx, OWNER2_FILECACHE);
    ctx->gpr[3] = p;
    if (p) {
        guest_call(ctx, PSO3_FileCache_ReleaseByOwner, p);
        g_w32(ctx, OWNER2_FILECACHE, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 800A8F34 PSO3_Texture_ReleaseAndFreeByOwnerD (21 instructions). Releases+frees the texture at SD(-0x5714) and the file-cache entry at SD(-0x5718), nulling both. */
void port_Texture_ReleaseAndFreeByOwnerD(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = g_u32(ctx, OWNERD_TEXTURE);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_Nj_ReleaseTexture_803887F4, ctx->gpr[3]);
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, g_u32(ctx, OWNERD_TEXTURE));
        ctx->gpr[0] = 0;
        g_w32(ctx, OWNERD_TEXTURE, 0);
    }
    ctx->gpr[3] = g_u32(ctx, OWNERD_FILECACHE);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_FileCache_ReleaseByOwner, ctx->gpr[3]);
        ctx->gpr[0] = 0;
        g_w32(ctx, OWNERD_FILECACHE, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 800A9108 PSO3_Texture_ReleaseAndFreeByOwnerC (21 instructions). Releases and frees two cached globals (-0x570c, -0x5710 of r13) and clears them. */
void port_Texture_ReleaseAndFreeByOwnerC(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 p = g_u32(ctx, OWNERC_TEXTURE);
    ctx->gpr[3] = p;
    if (p != 0) {
        guest_call(ctx, PSO3_Nj_ReleaseTexture_803887F4, p);
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, g_u32(ctx, OWNERC_TEXTURE));
        g_w32(ctx, OWNERC_TEXTURE, 0);
    }
    p = g_u32(ctx, OWNERC_FILECACHE);
    ctx->gpr[3] = p;
    if (p != 0) {
        guest_call(ctx, PSO3_FileCache_ReleaseByOwner, p);
        g_w32(ctx, OWNERC_FILECACHE, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 800A92DC PSO3_Texture_ReleaseAndFreeByOwnerB (21 instructions). Releases/frees two cached globals and clears them. */
void port_Texture_ReleaseAndFreeByOwnerB(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 v = g_u32(ctx, OWNERB_TEXTURE);
    ctx->gpr[3] = v;
    if (v != 0) {
        guest_call(ctx, PSO3_Nj_ReleaseTexture_803887F4, v);
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, g_u32(ctx, OWNERB_TEXTURE));
        g_w32(ctx, OWNERB_TEXTURE, 0);
    }
    v = g_u32(ctx, OWNERB_FILECACHE);
    ctx->gpr[3] = v;
    if (v != 0) {
        guest_call(ctx, PSO3_FileCache_ReleaseByOwner, v);
        g_w32(ctx, OWNERB_FILECACHE, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 800A94B0 PSO3_Texture_ReleaseAndFreeByOwnerA (21 instructions). Same as ReleaseByOwner3 with the -0x56FC/-0x5700 slots. */
void port_Texture_ReleaseAndFreeByOwnerA(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 v = g_u32(ctx, OWNERA_TEXTURE);
    ctx->gpr[3] = v;
    if (v != 0) {
        guest_call(ctx, PSO3_Nj_ReleaseTexture_803887F4, v);
        v = g_u32(ctx, OWNERA_TEXTURE);
        ctx->gpr[3] = v;
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, v);
        g_w32(ctx, OWNERA_TEXTURE, 0);
    }
    v = g_u32(ctx, OWNERA_FILECACHE);
    ctx->gpr[3] = v;
    if (v != 0) {
        guest_call(ctx, PSO3_FileCache_ReleaseByOwner, v);
        g_w32(ctx, OWNERA_FILECACHE, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 800E0F30 PSO3_PlayerAct_AnimState_Begin (26 instructions). Sets state 0x10, starts action, copies motion fields, sets action from motion stub. */
void port_PlayerAct_AnimState_Begin(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    g_w32(ctx, self + PLAYER_STATE, 0x10);
    guest_call(ctx, PSO3_TObjPlayer_DoAction, self, (u32)(s32)g_s16(ctx, self + PLAYER_ACTION), 6);
    g_w16(ctx, self + PLAYER_ACTION_ARG, (u16)guest_call(ctx, PSO3_Object_GetSignedHalf8, self + PLAYER_MOTION));
    g_w32(ctx, self + 0x60, guest_call(ctx, PSO3_Object_Get4I, self + PLAYER_MOTION));
    const u32 stub = guest_call(ctx, PSO3_Motion_None_Stub);
    guest_call(ctx, PSO3_TObjPlayer_SetAction, self, 0x10, (u32)(s32)(s16)stub);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800E1148 PSO3_PlayerAct_AnimState_Request (26 instructions). Builds a 52-byte record from the player and sends it. */
void port_PlayerAct_AnimState_Request(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Record_SetDefaults52, sp + STK_RECORD);
    g_w16(ctx, sp + STK_RECORD + 2, guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self));
    g_w16(ctx, sp + STK_RECORD + 4, guest_call(ctx, PSO3_Object_GetSignedHalf8, self + PLAYER_MOTION));
    g_w32(ctx, sp + STK_RECORD + 8, guest_call(ctx, PSO3_Object_Get4I, self + PLAYER_MOTION));
    g_w16(ctx, sp + STK_RECORD + 6, guest_call(ctx, PSO3_Object_GetSignedHalf0C, self + PLAYER_MOTION));
    guest_call(ctx, PSO3_Net_SendByteSwapAnd32ViaDispatch, sp + STK_RECORD);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800E11F0 PSO3_PlayerAct_AnimState_Stop (29 instructions). If flag 0x10000 at +0x30 is clear: snap to floor when the s16 at +0x5F0 is 0, else do action 5 with it and clear it. */
void port_PlayerAct_AnimState_Stop(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[0] = g_u32(ctx, self + PLAYER_FLAGS) & 0x10000u;
    if (ctx->gpr[0] == 0) {
        ctx->gpr[3] = guest_call(ctx, PSO3_TObjPlayer_GetS16At2, self + PLAYER_MOTION);
        /* Sub-object value 0: just snap to the floor; otherwise play action 5 and clear it. */
        if ((s16)ctx->gpr[3] == 0) {
            guest_call(ctx, PSO3_TObjPlayer_SnapToFloorAtPos, self);
        } else {
            const u32 v = guest_call(ctx, PSO3_TObjPlayer_GetS16At2, self + PLAYER_MOTION);
            guest_call(ctx, PSO3_TObjPlayer_DoAction, self, v, 5);
            guest_call(ctx, PSO3_TObjPlayer_SetU16At2_b, self + PLAYER_MOTION, 0);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8012E9C8 PSO3_SysInit_TextShopRel_Term (13 instructions). Releases the file-cache entry in -0x5160(r13) and clears it. */
void port_SysInit_TextShopRel_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 p = g_u32(ctx, TEXT_SHOP_FILECACHE);
    ctx->gpr[3] = p;
    if (p != 0) {
        guest_call(ctx, PSO3_FileCache_ReleaseByOwner, p);
        g_w32(ctx, TEXT_SHOP_FILECACHE, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/* TWindowOptionCtrl fields (named in readability round 3). */
enum {
    OPTCTRL_OUTPUT_MODE_CUR = 0x1E,   /* s16 output mode currently applied */
};

/** 801716B0 PSO3_TWindowOptionCtrl_LoadOutputMode (13 instructions). Stores resolved sound output mode into two halfwords. */
void port_TWindowOptionCtrl_LoadOutputMode(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 mode = guest_call(ctx, PSO3_Sound_ResolveOutputMode, self);
    g_w16(ctx, self + OPTCTRL_OUTPUT_MODE_CUR, (u16)mode);
    g_w16(ctx, self + OPTCTRL_OUTPUT_MODE, (u16)mode);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80182D94 PSO3_TWindowTimer_DrawFrame (12 instructions). Draws the three-slice window icon with the object in r4. */
void port_TWindowTimer_DrawFrame(CPUState* ctx) {
    const u32 arg4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    set_fpr(ctx, 1, g_f32(ctx, F32_NEG_64));
    guest_call(ctx, PSO3_WinIcon_DrawThreeSlice, arg4, arg4 + 0x10, 3);
    port_frame_leave(ctx, 0x10);
}

/** 80184858 PSO3_TChCrLoadAfsTextureReq_AcquireSlot_Thunk (15 instructions). Tries to acquire a load slot; on success sets state +0x2C = 1. */
void port_TChCrLoadAfsTextureReq_AcquireSlot_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((s32)guest_call(ctx, PSO3_TChCrLoadAfsTextureReq_TryAcquireLoadSlot, self) != 0) g_w32(ctx, self + LOADREQ_STATE, 1);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80184BF0 PSO3_TChCrLoadAfsTextureReq_Create (28 instructions). Constructor: copies four words from the init struct, calls Reset, returns self. */
void port_TChCrLoadAfsTextureReq_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], init = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = init;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4, init);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TChCrLoadAfsTextureReq); /* lis -0x7fba (0x80460000); addi -0x2dc0 */
    g_w32(ctx, self, g_u32(ctx, G_TCHCRLOADAFSTEXTUREREQ_CLASS_NAME_PTR));
    g_w32(ctx, self + 0x30, g_u32(ctx, init));
    g_w32(ctx, self + AFSREQ_MASK, g_u32(ctx, init + 4));
    g_w32(ctx, self + AFSREQ_SHARED, g_u32(ctx, init + 8));
    g_w32(ctx, self + LOADREQ_COUNTER, g_u32(ctx, init + 0xC));
    guest_call(ctx, PSO3_TChCrLoadAfsTextureReq_Reset, self);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80184ECC PSO3_TChCrLoadGmNjReq_Update (23 instructions). Counts down +0x70; deletes at <0, else StartLoad (state 0) or UpdateLoad (state 1). */
void port_TChCrLoadGmNjReq_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const s32 counter = (s32)g_u32(ctx, self + LOADREQ_COUNTER) - 1;
    g_w32(ctx, self + LOADREQ_COUNTER, (u32)counter);
    if (counter < 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    } else {
        const s32 state = g_s32(ctx, self + LOADREQ_STATE);
        if (state == 1) guest_call(ctx, PSO3_TChCrLoadGmNjReq_UpdateLoad, self);
        else if (state < 1 && state >= 0) guest_call(ctx, PSO3_TChCrLoadGmNjReq_StartLoad, self);
    }
    port_frame_leave(ctx, 0x10);
}

/** 80185A00 PSO3_TChCrLoadReq_Dtor (24 instructions). Destructor: sets vtable, releases load slot, base dtor, frees if flag>0; returns self. */
void port_TChCrLoadReq_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        ctx->gpr[4] = G_SYSFREE_ARG_BLOCK; /* lis r4,-0x7fba */
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TChCrLoadReq /* 0x80460000 - 0x2cb0 */);
        guest_call(ctx, PSO3_TChCrLoadReq_ReleaseLoadSlot, self, G_SYSFREE_ARG_BLOCK);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80188830 PSO3_TObjMotion_SetFlagAndDraw (13 instructions). Sets motion flag 0x80 then draws with callback. */
void port_TObjMotion_SetFlagAndDraw(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjMotion_SetMotionFlag80_800A0A54, self);
    guest_call(ctx, PSO3_TObjMotion_DrawWithCallback_800A0608, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80188864 PSO3_TCMCharacter_BlendModelForLoadPhase (23 instructions). If a motion object and a load-phase source exist, sets its 16-bit value to arg*3 + load phase. */
void port_TCMCharacter_BlendModelForLoadPhase(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    if (g_u32(ctx, CMCHAR_MOTION_OBJ) != 0) {
        const u32 src = g_u32(ctx, CMCHAR_LOAD_SOURCE);
        ctx->gpr[3] = src;
        if (src != 0) {
            const u32 phase = guest_call(ctx, PSO3_TCMCharacter_GetLoadPhase, src);
            const u32 sum = arg * 3u + phase;
            guest_call(ctx, PSO3_TObjMotion_Set16_B8, g_u32(ctx, CMCHAR_MOTION_OBJ), (u32)(s32)(s16)sum);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80188ED4 PSO3_TCMCharacter_ClearPartModelTables (24 instructions). Zeroes three part-model pointer tables (leaf). */
void port_TCMCharacter_ClearPartModelTables(CPUState* ctx) {
    const u32 base = 0x804B0000u + 0x388u + 0x20000u /* lis -0x7fb5; addi 0x388; addis 2 = 0x804D0388 */;
    u32 off = 0;
    for (int i = 0; i < 10; i++) {
        g_w32(ctx, base + 0x47F0u + off, 0);
        g_w32(ctx, base + 0x47A0u + off, 0);
        off += 8;
    }
    off = 0;
    for (int i = 0; i < 5; i++) {
        g_w32(ctx, base + 0x4840u + off, 0);
        off += 8;
    }
    g_w32(ctx, base + 0x4868u, 0);
    ctx->gpr[3] = off; /* 40 */
}

/** 80195BBC PSO3_PlyMotionData_ReadChunk (14 instructions). Tail-style wrapper: Aram_ReadSync(2, a, b, c). */
void port_PlyMotionData_ReadChunk(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Aram_ReadSync, 2, a3, a4, a5, a3);
    port_frame_leave(ctx, 0x10);
}

/** 8019B324 PSO3_SysInit_PigeonModel_Init (23 instructions). Allocs 0x444 and loads a TBinModel (kind 5), stores in -0x4d9c(r13); stores Global_Get49b4 in -0x4d98(r13). */
void port_SysInit_PigeonModel_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
    if (obj != 0) {
        obj = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, obj, 5, G_PTR_STR_BM_OBJ_LOBBY_PIGEON_BML /* lis -0x7fba; addi 0x69d0 */, 0, 0, 0, 0);
    }
    ctx->gpr[0] = obj;
    g_w32(ctx, PIGEON_MODEL, obj);
    g_w32(ctx, G_PATH_PROJECTILE_TEXLIST, guest_call(ctx, PSO3_Global_Get49b4));
    port_frame_leave(ctx, 0x10);
}

/** 801A4C8C PSO3_TAdPlayerLoadGC_Dtor (22 instructions). Sets vtable, runs TObject dtor, frees self if flag > 0; returns self. */
void port_TAdPlayerLoadGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self; ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdPlayerLoadGC);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TAdPlayerLoadGC fields (named in readability round 3). */
enum {
    TADPLAYERLOAD_MODE = 0x20,   /* u32 mode/flag taken from ctor arg 3 (0, 1 or 2) */
};

/** 801A4CE4 PSO3_TAdPlayerLoadGC_Ctor (23 instructions). Constructor: sets vtable/globals/fields, calls Global_Set4fe8(0), returns self. */
void port_TAdPlayerLoadGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4, arg5);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdPlayerLoadGC); /* lis -0x7fba (0x80460000); addi 0x7988 */
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TADPLAYERLOADGC));
    g_w32(ctx, self + 0x1C, 0);
    g_w32(ctx, self + TADPLAYERLOAD_MODE, arg5);
    guest_call(ctx, PSO3_Global_Set4fe8, 0);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801A5D70 PSO3_TCalendarTextDisplay_Dtor (22 instructions). If self non-null: set vtable 0x804680FC, run TObject dtor, free when (s16)flag > 0; returns self. */
void port_TCalendarTextDisplay_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, G_VTABLE_TCALENDARTEXTDISPLAY /* lis -0x7fb9 = 0x80470000; addi -0x7f04 */);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801AC640 PSO3_TPlyFollowParticleCtrl_Dtor (26 instructions). Sets vtable, unregisters, clears, runs base dtor, frees self if flag > 0; returns self. */
void port_TPlyFollowParticleCtrl_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self; ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TPlyFollowParticleCtrl);
        guest_call(ctx, PSO3_TObjFieldBase_Unregister, self);
        guest_call(ctx, PSO3_Object_Clear9cA4, self);
        guest_call(ctx, PSO3_TObjFieldBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801B4EF4 PSO3_TPlayerMotionCtrlA_GetMotionKindC (12 instructions). Returns 5 if controller call returns 2, else 2. */
void port_TPlayerMotionCtrlA_GetMotionKindC(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const s32 r = (s32)guest_call(ctx, PSO3_TObjPlayer_Controller_Call19513c, self);
    ctx->gpr[3] = (r == 2) ? 5 : 2;
    port_frame_leave(ctx, 0x10);
}

/** 801B4F24 PSO3_TPlayerMotionCtrlA_GetMotionKindA (12 instructions). Returns 4 if controller call returns 2, else 1. */
void port_TPlayerMotionCtrlA_GetMotionKindA(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 r = guest_call(ctx, PSO3_TObjPlayer_Controller_Call19513c);
    ctx->gpr[3] = ((s32)r == 2) ? 4 : 1;
    port_frame_leave(ctx, 0x10);
}

/** 801B4F54 PSO3_TPlayerMotionCtrlA_GetMotionKindB (13 instructions). Returns 3 if the controller call returns 2, else 0. */
void port_TPlayerMotionCtrlA_GetMotionKindB(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 ret = guest_call(ctx, PSO3_TObjPlayer_Controller_Call19513c, self);
    ctx->gpr[0] = 3;
    ctx->gpr[3] = (ret - 2u == 0u) ? 3u : 0u;
    port_frame_leave(ctx, 0x10);
}

/** 801B5094 PSO3_TPlayerMotionCtrlA_GetModeDataBlock (21 instructions). Returns a data block pointer by IsModeInteractive result: 0 -> 0x804D5548, 1 -> 0x804D5708, else 0. */
void port_TPlayerMotionCtrlA_GetModeDataBlock(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const s32 mode = (s32)guest_call(ctx, PSO3_TPlayerMotionCtrlA_IsModeInteractive);
    if (mode == 1) ctx->gpr[3] = G_PLAYER_MOTION_MODE1_DATA; /* lis -0x7fb3 (0x804D0000); addi 0x5708 */
    else if (mode == 0) ctx->gpr[3] = G_PLAYER_MOTION_MODE0_DATA; /* lis -0x7fb3; addi 0x5548 */
    else ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}

/** 801B510C PSO3_TPlayerMotionCtrlA_GetMotionSet (29 instructions). Returns table[group][index] (base 0x80469630) if group valid and index >= 19 check passes, else 0. */
void port_TPlayerMotionCtrlA_GetMotionSet(CPUState* ctx) {
    const u32 group = ctx->gpr[4], index = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = group;
    ctx->gpr[31] = index;
    if (guest_call(ctx, PSO3_PlyMotion_IsClassGroupValid, group) == 0) {
        ctx->gpr[3] = 0;
    } else if (guest_call(ctx, PSO3_CheckAtLeast19, index) == 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 base = MOTION_SET_TABLE; /* lis -0x7fb9 (0x80470000); addi -0x69d0 */
        const u32 row = g_u32(ctx, base + (group << 2));
        ctx->gpr[3] = g_u32(ctx, row + (index << 2));
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801B5180 PSO3_TPlayerMotionCtrlA_GetMotionTableForMode (21 instructions). Mode = IsModeInteractive(); if class group valid returns *table[mode] (table 0x80465590), else 0. */
void port_TPlayerMotionCtrlA_GetMotionTableForMode(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 mode = guest_call(ctx, PSO3_TPlayerMotionCtrlA_IsModeInteractive, self);
    ctx->gpr[31] = mode;
    if ((s32)guest_call(ctx, PSO3_PlyMotion_IsClassGroupValid, mode) != 0) {
        const u32 entry = g_u32(ctx, MOTION_TABLE_FOR_MODE /* lis -0x7fb9 = 0x80470000; addi -0x6a70 */ + (mode << 2));
        ctx->gpr[0] = mode << 2;
        ctx->gpr[3] = g_u32(ctx, entry);
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801B6F64 PSO3_TDeferredRenderList_Dtor (24 instructions). If self non-null: set vtable 0x804698B0, clear SD(-0x4BA0), run TObject dtor, free when (s16)flag > 0; returns self. */
void port_TDeferredRenderList_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, G_TDEFERREDRENDERLIST_VTABLE /* lis -0x7fb9 = 0x80470000; addi -0x6750 */);
        g_w32(ctx, DEFERRED_LIST_SINGLETON, 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801B6FC4 PSO3_TDeferredRenderList_Ctor (27 instructions). Base ctor, vtable, clears 24 slots at +0x20, registers singleton; returns self. */
void port_TDeferredRenderList_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, 0x80470000u - 0x6750u /* lis -0x7fb9; addi -0x6750 = 0x804698B0 */);
    g_w32(ctx, self + 0x80, 0);
    g_w32(ctx, DEFERRED_LIST_SINGLETON, self);
    for (u32 off = 0x20; off < 0x20 + 24 * 4; off += 4) g_w32(ctx, self + off, 0);
    g_w32(ctx, self + 0x1C, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801B9F78 PSO3_Text_GetString_Thunk2 (18 instructions). Clamps index (<0 or >=8 -> 8), looks up string id in table 0x804134EC, calls Text_GetString(0x2a, id). */
void port_Text_GetString_Thunk2(CPUState* ctx) {
    s32 idx = (s32)ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (idx < 0 || idx >= 8) idx = 8;
    const u32 id = g_u32(ctx, STRING_ID_TABLE /* lis -0x7fbf (0x80410000); addi 0x34ec */ + ((u32)idx << 2));
    guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x2A, id);
    port_frame_leave(ctx, 0x10);
}

/** 801CF70C PSO3_SysInit_RainbowModel_Init (21 instructions). Allocs 0x444 and loads a TBinModel (kind 1), stores in -0x49c8(r13). */
void port_SysInit_RainbowModel_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
    if (obj != 0) {
        obj = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, obj, 1, G_PTR_STR_BM_OBJ_LOBBY_RAINBOW_BML /* lis -0x7fb9 (0x80470000); addi -0x4998 */, 0, 0, 0, 0);
    }
    ctx->gpr[0] = obj;
    g_w32(ctx, RAINBOW_MODEL, obj);
    port_frame_leave(ctx, 0x10);
}

/** 801D0600 PSO3_SysInit_ButterflyModel_Init (21 instructions). Allocates 0x444 bytes and loads the butterfly bin model into it; stores the result in the global. */
void port_SysInit_ButterflyModel_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
    if (obj != 0) {
        /* lis -0x7fb9 (0x80470000); addi -0x493c = 0x8046B6C4 */
        obj = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, obj, 1, G_PTR_STR_BM_BUTTERFLY_LOBBY_BML, 0, 0, 0, 0);
    }
    g_w32(ctx, BUTTERFLY_MODEL, obj);
    port_frame_leave(ctx, 0x10);
}

/** 801D4BB4 PSO3_Motion_None_Stub_Thunk (19 instructions). Fills 5 halfwords: stub result, 0xFFFF, 0, 0, 0. */
void port_Motion_None_Stub_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 v = guest_call(ctx, PSO3_Motion_None_Stub);
    g_w16(ctx, self + 0, (u16)v);
    g_w16(ctx, self + 2, 0xFFFF /* lis 1; addi -1 */);
    g_w16(ctx, self + 4, 0);
    g_w16(ctx, self + 6, 0);
    g_w16(ctx, self + 8, 0);
    ctx->gpr[3] = 0xFFFFu;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* AeAnimPlayer fields (named in readability round 3). */
enum {
    CLIP_CLIP = 0x84,   /* the TAeObject (package) being played, passed to SetClip */
};

/** 8024F5E4 PSO3_AeAnimPlayer_SetClip_Thunk (12 instructions). Forwards to SetClip with the player's field 0x84 as second argument. */
void port_AeAnimPlayer_SetClip_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_AeAnimPlayer_SetClip, self, g_u32(ctx, self + CLIP_CLIP), arg4, arg5);
    port_frame_leave(ctx, 0x10);
}

/** 802C8CA0 PSO3_SysInit_PlayerTexAfs_Term (19 instructions). Deletes and clears two global objects. */
void port_SysInit_PlayerTexAfs_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 p = g_u32(ctx, PLAYERTEX_BLOCK_B);
    ctx->gpr[3] = p;
    if (p) {
        guest_call(ctx, PSO3_OperatorDelete_800A546C, p);
        g_w32(ctx, PLAYERTEX_BLOCK_B, 0);
    }
    p = g_u32(ctx, PLAYERTEX_BLOCK_A);
    ctx->gpr[3] = p;
    if (p) {
        guest_call(ctx, PSO3_OperatorDelete_800A546C, p);
        g_w32(ctx, PLAYERTEX_BLOCK_A, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 802C8CEC PSO3_SysInit_PlayerTexAfs_Init (19 instructions). Allocates 0x198 and 0xE0 byte blocks into SD(-0x4070)/SD(-0x406C), then opens ADXF partition 0xB2 (name 0x80421AA0). */
void port_SysInit_PlayerTexAfs_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, PLAYERTEX_BLOCK_A, guest_call(ctx, PSO3_OperatorNew_800A5494, 0x198));
    g_w32(ctx, PLAYERTEX_BLOCK_B, guest_call(ctx, PSO3_OperatorNew_800A5494, 0xE0));
    guest_call(ctx, PSO3_ADXF_OpenPartitionBlocking, 0xB2, G_STR_CARD_PLAYER_TEX_AFS /* lis -0x7fbe = 0x80420000; addi 0x1aa0 */, g_u32(ctx, PLAYERTEX_BLOCK_A), 0);
    port_frame_leave(ctx, 0x10);
}

/** 802E060C PSO3_TOFlyMekaDark_ReleaseModel (14 instructions). Releases the cached bin model (arg 1) and clears the slot. */
void port_TOFlyMekaDark_ReleaseModel(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 v = g_u32(ctx, FLYMEKA_DARK_MODEL);
    ctx->gpr[3] = v;
    if (v != 0) {
        guest_call(ctx, PSO3_TBinModel_Release, v, 1);
        g_w32(ctx, FLYMEKA_DARK_MODEL, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 802E0878 PSO3_TOFlyMekaHero_ReleaseModel (14 instructions). Releases the global bin model (flag 1) and clears the pointer. */
void port_TOFlyMekaHero_ReleaseModel(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 p = g_u32(ctx, FLYMEKA_HERO_MODEL);
    ctx->gpr[3] = p;
    if (p) {
        guest_call(ctx, PSO3_TBinModel_Release, p, 1);
        g_w32(ctx, FLYMEKA_HERO_MODEL, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 802E27E8 PSO3_Text_GetGroup34Safe (16 instructions). Returns text group 0x34 string for index 0..0xB6, else the fallback global. */
void port_Text_GetGroup34Safe(CPUState* ctx) {
    const s32 index = (s32)ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (index < 0 || index >= 0xB7) ctx->gpr[3] = g_u32(ctx, TEXT_FALLBACK_STRING);
    else guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x34, (u32)index);
    port_frame_leave(ctx, 0x10);
}

/** 802FB67C PSO3_TAeLayerRenderer_Render (14 instructions). Reset fullscreen view, render the AE layer for self, apply screen shift. */
void port_TAeLayerRenderer_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Gx_ResetFullScreenView_8001E7A8, self);
    guest_call(ctx, PSO3_TAeLayer_Render, self);
    guest_call(ctx, PSO3_Gx_ApplyScreenShift_8001E674);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}
