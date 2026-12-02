/* Batch76 readable ports: updates, constructors / destructors, memory-card writes, jingle player and jukebox (pso_ep3_ports_batch76.md). */
#include "port.h"
#include "host_audio.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* Guest object layout used by the destructor / init helpers below. */
enum {
    OBJ_VTABLE = 0x18,         /* u32: vtable pointer of the object */
    VTBL_DTOR_SLOT = 8,        /* vtable +8: deleting destructor, called as (obj, 1) */
    VTBL_KEY_SLOT = 0x14,      /* vtable +0x14: returns the 32-bit xor key (ByteSwap32InPlace_ThunkY) */
    CAMERA_OBJ_COUNT = 15,     /* entries of the G_CAM_OBJ_TABLE pointer array */
    SYMCHAT_TABLE = 0x540,     /* TSymbolChat: byte-swapped copy of the symbol chat table */
    SYMCHAT_TABLE_SIZE = 0x420,
    SYMCHAT_ENTRY_SIZE = 0x58, /* 12 entries of 0x58 bytes */
    SYMCHAT_ENTRY_COUNT = 0xC,
    SYMCHAT_NAMED_COUNT = 6,   /* first 6 entries get a group name copied in */
    SYMCHAT_TEXT_GROUP_BASE = 0xEA
};
/* Constants for the collision probes (csnLookAt / csnVectorUnderUseBuffer). */
#define CSN_RESULT_OK G_CSN_RESULT_OK /* lis -0x7fb7; addi 0x6f58: non-zero "visible" result object */

/* helper from draft 4 */
/** Virtual call of slot 2 (offset 8) of the vtable at obj+0x18, arguments (obj, 1): lwz r12,0x18(obj); lwz r12,8(r12); mtctr; bctrl. */
static void q76_g4_vdtor(CPUState* ctx, u32 obj) {
    /* method = obj->vtable[dtor slot]; call it as method(obj, 1) */
    const u32 method = g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + VTBL_DTOR_SLOT);
    ctx->gpr[12] = method; ctx->ctr = method;
    guest_call(ctx, method, obj, 1);
}

/** 80020214 PSO3_TCameraCtrl_Dtor (47 instructions). Clears the 15 camera objects, releases the base object, optionally frees self. */
void port_TCameraCtrl_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[26] = self;
    ctx->gpr[27] = flags;
    if (self != 0) {
        const u32 table = G_CAM_OBJ_TABLE; /* lis -0x7fbd; addi 0x4ad8 */
        g_w32(ctx, self + OBJ_VTABLE, G_CAMVT_CTRL); /* lis -0x7fbd; addi 0x4b50 */
        g_w32(ctx, G_GAME_CAMERA_OBJ, 0);
        ctx->gpr[29] = 0;
        ctx->gpr[30] = table;
        for (u32 i = 0; i < CAMERA_OBJ_COUNT; i++) {
            ctx->gpr[28] = i;
            ctx->gpr[31] = i * 4;
            const u32 obj = g_u32(ctx, table + i * 4);
            if (obj != 0) {
                const u32 vtbl = g_u32(ctx, obj + OBJ_VTABLE);
                const u32 method = g_u32(ctx, vtbl + VTBL_DTOR_SLOT);
                ctx->gpr[12] = method;
                ctx->ctr = method;
                guest_call(ctx, method, obj, 1);
                g_w32(ctx, table + i * 4, 0);
            }
        }
        g_w32(ctx, G_CAM_MODE_BLOCK + 4, 0); /* lis -0x7fb7; addi 0x65a8; stw 4(r) */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80025D30 PSO3_InitSymbolChat (49 instructions). Copies the 0x420-byte symbol chat table to this+0x540, byte-swaps its 12 entries and initialises each. */
void port_InitSymbolChat(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 base = self + SYMCHAT_TABLE; /* destination of the table copy */
    ctx->gpr[28] = base;
    u32 src = guest_call(ctx, PSO3_SetGlobal5C28_Call59138, G_STR_SYMBOLCHAT_DAT /* lis -0x7fc2; addi 0x720c */);
    ctx->gpr[29] = src;
    guest_call(ctx, PSO3_Nj_MemCopy_8038CED4, base, src, SYMCHAT_TABLE_SIZE);
    guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, src);
    u32 i = 0, off = 0;
    ctx->gpr[30] = 0; ctx->gpr[31] = 0;
    do {
        guest_call(ctx, PSO3_ByteSwap32And16InPlace4, base + off);
        const u32 entry = guest_call(ctx, PSO3_GameData_GetEntry58, i);
        ctx->gpr[29] = entry;
        const u32 grp = guest_call(ctx, PSO3_Text_GetGroup2, i + SYMCHAT_TEXT_GROUP_BASE);
        guest_call(ctx, PSO3_Str_CopyN12, entry, grp);
        i++; off += SYMCHAT_ENTRY_SIZE;
        ctx->gpr[30] = i; ctx->gpr[31] = off;
    } while ((s32)i < SYMCHAT_NAMED_COUNT);
    off = i * SYMCHAT_ENTRY_SIZE;
    ctx->gpr[31] = off;
    /* remaining entries: byte-swap and just initialise the slot */
    while ((s32)i < SYMCHAT_ENTRY_COUNT) {
        guest_call(ctx, PSO3_ByteSwap32And16InPlace4, base + off);
        guest_call(ctx, PSO3_GameData_GetEntry58, i);
        guest_call(ctx, PSO3_Slot_Init28, ctx->gpr[3]);
        i++; off += SYMCHAT_ENTRY_SIZE;
        ctx->gpr[30] = i; ctx->gpr[31] = off;
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80028680 PSO3_csnLookAt (39 instructions). Returns 0x80496F58 unless the distance test or the ray/triangle test fails, then 0. */
void port_csnLookAt(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self; ctx->gpr[30] = arg4;
    guest_call(ctx, PSO3_Stub_Nop_FO, self, arg4);
    u32 result = CSN_RESULT_OK;
    ctx->gpr[31] = result;
    guest_call(ctx, PSO3_Stub_Nop_FM, self, arg4);
    if (guest_call(ctx, PSO3_Vec3_DistanceToGlobal58B8Sq, self, arg4) == 0) {
        result = 0;
    } else {
        /* r5 = lis 1; addi -0x8000 = 0x00008000; r6 = 0x80496B58 (lis -0x7fb7; addi 0x6b58) */
        if (guest_call(ctx, PSO3_Collision_RayTriangleFromVec3B, self, arg4, 0x00008000u, G_COLL_CANDIDATES) == 0) result = 0;
    }
    ctx->gpr[31] = result;
    guest_call(ctx, PSO3_Stub_Nop_FP, G_STR_CSN_LOOK_AT /* lis -0x7fc2; addi 0x7350 */);
    ctx->gpr[3] = result;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8002871C PSO3_csnVectorUnderUseBuffer (63 instructions). Two-way probe (global58B8 thunk + floor probe) in an order chosen by *arg4; returns 0x80496F58 or 0. */
void port_csnVectorUnderUseBuffer(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[28] = a; ctx->gpr[29] = b; ctx->gpr[30] = c;
    guest_call(ctx, PSO3_Stub_Nop_FT);
    guest_call(ctx, PSO3_Stub_Nop_FO);
    guest_call(ctx, PSO3_Stub_Nop_FN, a);
    u32 result = CSN_RESULT_OK;
    ctx->gpr[31] = result;
    if (g_u32(ctx, b) == 0) {
        if (guest_call(ctx, PSO3_GetGlobal58B8ViaThunk2, a, b, c) == 0) {
            result = 0;
        } else if ((s32)guest_call(ctx, PSO3_Collision_FloorProbe, a, c, b) == 0) {
            result = 0;
        }
    } else {
        if ((s32)guest_call(ctx, PSO3_Collision_FloorProbe, a, c, b) == 0) {
            if (guest_call(ctx, PSO3_GetGlobal58B8ViaThunk2, a, b, c) == 0) {
                result = 0;
            } else if ((s32)guest_call(ctx, PSO3_Collision_FloorProbe, a, c, b) == 0) {
                result = 0;
            }
        }
    }
    ctx->gpr[31] = result;
    guest_call(ctx, PSO3_Stub_Nop_FP, G_STR_CSN_VECTOR_UNDER_USE_BUFFER); /* lis -0x7fc2; addi 0x735c */
    ctx->gpr[3] = result;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8002A2AC PSO3_ByteSwap32InPlace_ThunkY (34 instructions). For each 32-bit word of buf (count (len+3)/4): byte-swap, xor with the object's virtual method 0x14 result, byte-swap back. */
void port_ByteSwap32InPlace_ThunkY(CPUState* ctx) {
    const u32 self = ctx->gpr[3], buf = ctx->gpr[4], len = ctx->gpr[5];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const s32 count = ((s32)(len + 3)) / 4; /* srawi 2; addze */
    ctx->gpr[26] = self; ctx->gpr[27] = buf; ctx->gpr[28] = (u32)count;
    s32 i = 0; u32 off = 0;
    ctx->gpr[29] = 0; ctx->gpr[31] = 0;
    while (i < count) {
        const u32 p = buf + off;
        ctx->gpr[30] = p;
        guest_call(ctx, PSO3_ByteSwap32InPlace, p);
        const u32 method = g_u32(ctx, g_u32(ctx, self) + VTBL_KEY_SLOT);
        ctx->gpr[12] = method; ctx->ctr = method;
        const u32 key = guest_call(ctx, method, self);
        g_w32(ctx, p, g_u32(ctx, p) ^ key);
        guest_call(ctx, PSO3_ByteSwap32InPlace, p);
        i++; off += 4;
        ctx->gpr[29] = (u32)i; ctx->gpr[31] = off;
    }
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

#define G_TDLGRAPH_OBJ SMALL_DATA(-0x5D10) /* global: the TDL graph progress object, 0 = none */

/** 8002D1B8 PSO3_TDLGraph_ReportProgress (33 instructions). Creates, deletes or updates the TDL graph progress object. Arguments: progress, total. Progress 0 with a live graph deletes it; otherwise a missing graph is created and the progress is set. */
void port_TDLGraph_ReportProgress(CPUState* ctx) {
    const u32 progress = ctx->gpr[3], total = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* keep both arguments in r30/r31 like the original */
    ctx->gpr[30] = progress;
    ctx->gpr[31] = total;
    /* only valid reports count: progress >= 0 and total > 0 */
    if ((s32)progress >= 0 && (s32)total > 0) {
        /* progress 0 with a live graph deletes it; without one, a new graph is created and then updated */
        bool update = false;
        if (progress == 0) {
            const u32 obj = g_u32(ctx, G_TDLGRAPH_OBJ);
            ctx->gpr[3] = obj;
            if (obj != 0) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
            } else {
                guest_call(ctx, PSO3_TDLGraph_Create);
                update = true;
            }
        } else {
            const u32 obj = g_u32(ctx, G_TDLGRAPH_OBJ);
            ctx->gpr[0] = obj;
            if (obj != 0) update = true;
        }
        /* push the current progress/total into the graph object */
        if (update) {
            const u32 obj = g_u32(ctx, G_TDLGRAPH_OBJ);
            ctx->gpr[3] = obj;
            if (obj != 0) guest_call(ctx, PSO3_TDLGraph_SetProgress, obj, progress, total);
        }
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TNameTagAura fields. */
enum {
    NAMETAG_PLAYER_SLOT = 0x5C, /* u32: slot of the player this tag follows */
    NAMETAG_STATE = 0x60        /* s32: game-data state last shown (3 = in a battle) */
};

/** 80052FC8 PSO3_TNameTagAura_Update (59 instructions). Deletes the tag when its player is gone, else refreshes text/colour when the game-data state changes. */
void port_TNameTagAura_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    /* look up the tracked player; the tag disappears with it */
    const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, self + NAMETAG_PLAYER_SLOT));
    ctx->gpr[30] = player;
    if (player == 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    } else {
        /* when the game-data state of the player changed, rebuild text and colour */
        const u32 state = guest_call(ctx, PSO3_GetCurrentGameData_Thunk3, g_u32(ctx, self + NAMETAG_PLAYER_SLOT));
        if ((s32)g_u32(ctx, self + NAMETAG_STATE) != (s32)state) {
            g_w32(ctx, self + NAMETAG_STATE, state);
            const u32 text = guest_call(ctx, PSO3_TNameTagAura_BuildNameTagText, g_u32(ctx, self + NAMETAG_PLAYER_SLOT));
            ctx->gpr[31] = text;
            guest_call(ctx, PSO3_TFontSmallHelp_SetText, self, text);
            if (text != 0) {
                /* state 3: colour comes from the battle context when the player is not in a battle */
                if (g_u32(ctx, self + NAMETAG_STATE) == 3) {
                    const u32 bctx = guest_call(ctx, PSO3_PlayerBattleCtx_GetIfNotInBattle, g_u32(ctx, self + NAMETAG_PLAYER_SLOT));
                    if (bctx != 0) {
                        const u32 color = guest_call(ctx, PSO3_Table_ProcessRecord, bctx);
                        guest_call(ctx, PSO3_TFontSmallHelp_SetColorRGB, self, color);
                    } else {
                        const u32 color = guest_call(ctx, PSO3_TNameTagAura_Get_874, player);
                        guest_call(ctx, PSO3_TFontSmallHelp_SetColorRGB, self, color);
                    }
                } else {
                    const u32 color = guest_call(ctx, PSO3_TNameTagAura_Get_874, player);
                    guest_call(ctx, PSO3_TFontSmallHelp_SetColorRGB, self, color);
                }
            }
        }
        /* every frame: update the font object and the title aura */
        guest_call(ctx, PSO3_TFontSmallHelp_Update, self);
        guest_call(ctx, PSO3_TNameTagAura_UpdateTitleAura, self);
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TLOC list objects (ListClear / End / Start share the layout). */
enum {
    TLOC_OWNER_SLOT = 0x1C,     /* embedded owner-slot sub-object (passed by address) */
    TLOC_TARGET_RESULT = 0x424  /* in the slot target: pointer to the result-code holder */
};

/** 8009974C PSO3_TLOC_ListClear_Dtor (37 instructions). Destructor: resets the owner's result code, destroys the list and frees it when flagged. */
void port_TLOC_ListClear_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    /* only a live object is torn down */
    if (self != 0) {
        /* restore this class' vtable before the teardown */
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TLOC_ListClear);
        /* with a live owner slot, report result code 0 to its target */
        if (guest_call(ctx, PSO3_TLOC_Start_GetOwnerSlotThunk, self + TLOC_OWNER_SLOT) != 0) {
            const u32 target = guest_call(ctx, PSO3_TLOC_ListClear_GetTarget, self + TLOC_OWNER_SLOT);
            if (g_u32(ctx, target + TLOC_TARGET_RESULT) != 0) {
                const u32 t2 = guest_call(ctx, PSO3_TLOC_ListClear_GetTarget, self + TLOC_OWNER_SLOT);
                guest_call(ctx, PSO3_TLOC_ListClear_SetResultCode, g_u32(ctx, t2 + TLOC_TARGET_RESULT), 0);
            }
        }
        /* destroy the list base part */
        guest_call(ctx, PSO3_TLOC_ListClear_Destroy, self, 0);
        /* delete flag: also free the object itself */
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80099AA4 PSO3_TLOC_End_Dtor (37 instructions). Destructor: restores the vtable, reports result code 0 to the owner slot, destroys the list and frees when arg > 0. */
void port_TLOC_End_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s16 del = (s16)ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = ctx->gpr[4];
    /* only a live object is torn down */
    if (self != 0) {
        /* restore this class' vtable before the teardown */
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TLOC_End);
        /* with a live owner slot, report result code 0 to its target */
        if (guest_call(ctx, PSO3_TLOC_Start_GetOwnerSlotThunk, self + TLOC_OWNER_SLOT) != 0) {
            u32 tgt = guest_call(ctx, PSO3_TLOC_ListClear_GetTarget, self + TLOC_OWNER_SLOT);
            if (g_u32(ctx, tgt + TLOC_TARGET_RESULT) != 0) {
                tgt = guest_call(ctx, PSO3_TLOC_ListClear_GetTarget, self + TLOC_OWNER_SLOT);
                guest_call(ctx, PSO3_TLOC_End_SetResultCode, g_u32(ctx, tgt + TLOC_TARGET_RESULT), 0);
            }
        }
        /* destroy the list base part */
        guest_call(ctx, PSO3_TLOC_ListClear_Destroy, self, 0);
        /* delete flag: also free the object itself */
        if (del > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80099D30 PSO3_TLOC_Start_Dtor (37 instructions). Destructor: resets the owner's result code, destroys the list base, frees when delete flag > 0. */
void port_TLOC_Start_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    /* only a live object is torn down */
    if (self != 0) {
        /* restore this class' vtable before the teardown */
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TLOC_Start);
        /* with a live owner slot, report result code 0 to its target */
        if ((s32)guest_call(ctx, PSO3_TLOC_Start_GetOwnerSlotThunk, self + TLOC_OWNER_SLOT) != 0) {
            const u32 t = guest_call(ctx, PSO3_TLOC_ListClear_GetTarget, self + TLOC_OWNER_SLOT);
            if (g_u32(ctx, t + TLOC_TARGET_RESULT) != 0) {
                const u32 t2 = guest_call(ctx, PSO3_TLOC_ListClear_GetTarget, self + TLOC_OWNER_SLOT);
                guest_call(ctx, PSO3_TLOC_Start_SetResultCode, g_u32(ctx, t2 + TLOC_TARGET_RESULT), 0);
            }
        }
        /* destroy the list base part */
        guest_call(ctx, PSO3_TLOC_ListClear_Destroy, self, 0);
        /* delete flag: also free the object itself */
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009A5D4 PSO3_GetByte0_8009a5cc_Thunk3 (37 instructions). Returns 1 when the two objects have matching index, byte 0 and byte 0x1D. */
void port_GetByte0_8009a5cc_Thunk3(CPUState* ctx) {
    const u32 obj_a = ctx->gpr[3], obj_b = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[28] = obj_a;
    ctx->gpr[29] = obj_b;
    u32 result = 0;
    ctx->gpr[30] = 0;
    /* step 1: the index of obj_b (its half-word at +4) must match obj_a */
    const u32 half = guest_call(ctx, PSO3_Object_GetHalf4, obj_b);
    if (guest_call(ctx, PSO3_Object_CompareIndex, obj_a, half) != 0) {
        /* step 2: byte 0 of both objects must be equal */
        const u32 byteB = guest_call(ctx, PSO3_GetByte0_8009a5cc, obj_b) & 0xFF;
        ctx->gpr[31] = byteB;
        const u32 byteA = guest_call(ctx, PSO3_GetByte0_8009a5cc, obj_a) & 0xFF;
        if (byteA == byteB) {
            /* step 3: byte 0x1D of both objects must be equal; then the result is 1 */
            const u32 flagB = guest_call(ctx, PSO3_Object_GetByte1D, obj_b) & 0xFF;
            ctx->gpr[31] = flagB;
            const u32 flagA = guest_call(ctx, PSO3_Object_GetByte1D, obj_a) & 0xFF;
            if (flagA == flagB) result = 1;
        }
    }
    ctx->gpr[30] = result;
    ctx->gpr[3] = result & 0xFF;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TLockOnCursor fields. */
enum {
    LOCKON_BITS = 0x1C,          /* 32-bit flag set */
    LOCKON_CANDIDATES = 0x24,    /* candidate list */
    LOCKON_VEC3 = 0x3C,          /* vector, cleared by the constructor */
    LOCKON_SUB48 = 0x48,         /* sub-object with vtable 0x80446c9c */
    LOCKON_ENTRIES = 0x5C,       /* array of candidate entries */
    LOCKON_ENTRY_SIZE = 0x124,
    LOCKON_ENTRY_COUNT = 4,
    LOCKON_TARGET_INFO = 0x4EC,
    LOCKON_TARGET_REF = 0x508,
    LOCKON_PALETTE = 0x510,
    LOCKON_LIST = 0x520
};

/** 8009D664 PSO3_TLockOnCursor_Ctor (47 instructions). Constructs the lock-on cursor object and its sub-objects, then sets the target player. */
void port_TLockOnCursor_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], player = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = player;
    /* base object first */
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TLockOnCursor);
    /* construct the sub-objects in field order */
    guest_call(ctx, PSO3_Bits32_Ctor, self + LOCKON_BITS);
    guest_call(ctx, PSO3_TLockOnCursor_CandidateList4_Ctor, self + LOCKON_CANDIDATES);
    guest_call(ctx, PSO3_TLockOnCursor_ClearVec3, self + LOCKON_VEC3);
    guest_call(ctx, PSO3_Vt80446c9c_Ctor, self + LOCKON_SUB48);
    /* array of 4 candidate entries, 0x124 bytes each */
    guest_call(ctx, SDK___construct_array, self + LOCKON_ENTRIES,
               PSO3_Array11x8_ConstructThunk /* lis -0x7ff6; addi -0x27e8 */,
               PSO3_TLockOnCursor_CandidateEntry_Dtor /* lis -0x7ff6; addi -0x2b50 */, LOCKON_ENTRY_SIZE, LOCKON_ENTRY_COUNT);
    guest_call(ctx, PSO3_TLockOnCursor_TargetInfo_Ctor, self + LOCKON_TARGET_INFO);
    guest_call(ctx, PSO3_TLockOnCursor_TargetRef_Ctor, self + LOCKON_TARGET_REF);
    guest_call(ctx, PSO3_TLockOnCursor_PaletteState_Ctor, self + LOCKON_PALETTE);
    guest_call(ctx, PSO3_TLockOnCursor_List446c90_Ctor, self + LOCKON_LIST);
    /* word at offset 0 is read from a small-data global */
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TLOCKONCURSOR));
    /* aim the cursor at the requested player, then clear the flag set */
    guest_call(ctx, PSO3_TLockOnCursor_SetTargetPlayer, self, player);
    guest_call(ctx, PSO3_Bits32_Clear_80019AAC, self + LOCKON_BITS);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TMovie fields. */
enum {
    MOVIE_STREAM = 0x1C,   /* stream object, closed and freed */
    MOVIE_PLAYER = 0x20,   /* player object, stopped and freed */
    MOVIE_CALLBACK = 0x44  /* optional end callback (called with self) */
};

/** 800A1A04 PSO3_TMovie_Dtor (49 instructions). Stops and frees the movie/stream objects, runs the 0x44 callback, calls TObject_Dtor and frees the object when flagged. */
void port_TMovie_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self; ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TMovie);
        /* wait for the disc, then stop the player before the stream */
        guest_call(ctx, PSO3_TMovie_WaitForDisc);
        guest_call(ctx, PSO3_Frame_End_800FC81C);
        /* stop and free the player */
        u32 obj = g_u32(ctx, self + MOVIE_PLAYER);
        if (obj) {
            guest_call(ctx, PSO3_TMovie_StopAndFree, obj, 1);
            g_w32(ctx, self + MOVIE_PLAYER, 0);
        }
        guest_call(ctx, PSO3_Frame_End_800FC81C);
        guest_call(ctx, PSO3_Frame_End_800FC81C);
        /* close and free the stream */
        obj = g_u32(ctx, self + MOVIE_STREAM);
        if (obj) {
            guest_call(ctx, PSO3_TMovie_CloseStreamAndFree, obj, 1);
            g_w32(ctx, self + MOVIE_STREAM, 0);
        }
        guest_call(ctx, PSO3_Frame_End_800FC81C);
        /* run the end callback if one was set */
        const u32 cb = g_u32(ctx, self + MOVIE_CALLBACK);
        if (cb) {
            ctx->gpr[12] = cb; ctx->ctr = cb;
            guest_call(ctx, cb, self);
        }
        /* drop the pre-retrace callback, then base destructor */
        guest_call(ctx, PSO3_Vis_SetPreRetraceCallback_Thunk);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TODragonfly (TODragonflyMachine01) fields and states. */
enum {
    DRAGONFLY_POS = 0x38,           /* vec3: current position */
    DRAGONFLY_PICK_RADIUS = 0x6C,   /* f32: added to 30.0 for the destination search range */
    DRAGONFLY_ARRIVE_RADIUS = 0x70, /* f32: arrival distance (plus 1e-5, then squared) */
    DRAGONFLY_STATE = 0xAC,         /* s32: DRAGONFLY_ST_* */
    DRAGONFLY_DEST = 0xD4,          /* vec3: destination */
    DRAGONFLY_VELOCITY = 0xE0,      /* vec3: step added to the position each frame */
    DRAGONFLY_BOB_AMPLITUDE = 0xEC, /* f32 */
    DRAGONFLY_BOB_OFFSET = 0xF0,    /* f32: amplitude * sin(phase) */
    DRAGONFLY_PHASE_STEP = 0xF8,    /* u32: phase increment per frame (angle units) */
    DRAGONFLY_PHASE = 0xFC,         /* u32: sine phase (angle units) */
    DRAGONFLY_IDLE_TIMER = 0xCC,
    DRAGONFLY_VTBL_UPDATE_SLOT = 0x38, /* vtable +0x38: update handler used when the global flag is set */
    DRAGONFLY_ST_IDLE = 0,
    DRAGONFLY_ST_FLY = 1,           /* fly to the destination */
    DRAGONFLY_ST_PERCH = 2,
    DRAGONFLY_ST_FLEE = 3           /* flee to a new destination */
};
#define DRAGONFLY_NEAR_RADIUS_SQ_F32 (GUEST_R2 - 0x6C58)   /* f32 900.0: squared player-near radius (30.0^2) */
#define DRAGONFLY_PICK_RANGE_BASE_F32 (GUEST_R2 - 0x6C70)  /* f32 30.0: base of the destination search range */
#define DRAGONFLY_ARRIVE_EPS_F32 (GUEST_R2 - 0x6C64)       /* f32 1e-5: added to the arrival radius */

/** 800B3EFC PSO3_TODragonfly_State1_FlyToPoint (41 instructions). If a player is near, picks a new destination (state 3), otherwise moves toward the point or stops when close. */
void port_TODragonfly_State1_FlyToPoint(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* f1 = squared radius for the "any player near" test */
    set_fpr(ctx, 1, g_f32(ctx, DRAGONFLY_NEAR_RADIUS_SQ_F32));
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_TODragonfly_AnyPlayerWithin, self) == 1) {
        /* a player is near: search a new destination within 30.0 + own radius; on success flee (state 3) */
        set_fpr(ctx, 1, g_f32(ctx, DRAGONFLY_PICK_RANGE_BASE_F32));
        set_fpr(ctx, 0, g_f32(ctx, self + DRAGONFLY_PICK_RADIUS));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] + ctx->fpr[0]));
        if (guest_call(ctx, PSO3_TODragonfly_PickNewDestination, self) == 1) {
            ctx->gpr[3] = 3;
            ctx->gpr[0] = 0;
            g_w32(ctx, self + DRAGONFLY_STATE, DRAGONFLY_ST_FLEE);
            g_w32(ctx, self + DRAGONFLY_IDLE_TIMER, 0);
        }
    } else {
        /* no player near: squared XZ distance to the destination against the squared arrival radius */
        guest_call(ctx, PSO3_Vec3_DistXZSq_8009F360, self + DRAGONFLY_DEST, self + DRAGONFLY_POS);
        set_fpr(ctx, 2, g_f32(ctx, DRAGONFLY_ARRIVE_EPS_F32));
        set_fpr(ctx, 0, g_f32(ctx, self + DRAGONFLY_ARRIVE_RADIUS));
        set_fpr(ctx, 0, (float)(ctx->fpr[2] + ctx->fpr[0]));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[0]));
        if (ctx->fpr[1] < ctx->fpr[0]) { /* fcmpo; bge skips when not less */
            ctx->gpr[0] = 0;
            g_w32(ctx, self + DRAGONFLY_STATE, DRAGONFLY_ST_IDLE);
        } else {
            /* still too far: advance the position by the velocity */
            guest_call(ctx, PSO3_Nj_Vec3_Add_80386F6C, self + DRAGONFLY_POS, self + DRAGONFLY_VELOCITY);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800B4740 PSO3_TODragonflyMachine01_Update (56 instructions). Advances the sine phase, then runs the state handler (vtable slot 0x38 or states 0..3). */
void port_TODragonflyMachine01_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* advance the bobbing phase */
    g_w32(ctx, self + DRAGONFLY_PHASE, g_u32(ctx, self + DRAGONFLY_PHASE) + g_u32(ctx, self + DRAGONFLY_PHASE_STEP));
    guest_call(ctx, PSO3_Nj_Sin_80384780, g_u32(ctx, self + DRAGONFLY_PHASE));
    {
        /* bob offset = amplitude * sin(phase) */
        const float f0 = (float)((double)g_f32(ctx, self + DRAGONFLY_BOB_AMPLITUDE) * ctx->fpr[1]);
        set_fpr(ctx, 0, f0);
        write_f32(ctx, self + DRAGONFLY_BOB_OFFSET, f0);
    }
    /* special mode: let the vtable update handler run instead of the state machine */
    if ((s32)guest_call(ctx, PSO3_Global5CF4_ActiveAndModeNot2or4) == 1) {
        const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + DRAGONFLY_VTBL_UPDATE_SLOT);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, self);
    } else {
        /* otherwise animate the wings and run the handler of the current state */
        guest_call(ctx, PSO3_TODragonfly_AdvanceWingAnim, self);
        const s32 state = g_s32(ctx, self + DRAGONFLY_STATE);
        if (state == DRAGONFLY_ST_PERCH) {
            guest_call(ctx, PSO3_TODragonflyMachine01_UpdateSwingState, self);
            guest_call(ctx, PSO3_TODragonfly_State2_Perch, self);
        } else if (state < 2) {
            if (state == DRAGONFLY_ST_IDLE) {
                guest_call(ctx, PSO3_TODragonflyMachine01_UpdateSwingState, self);
                guest_call(ctx, PSO3_TODragonfly_State0_Idle, self);
            } else if (state >= 0) {
                guest_call(ctx, PSO3_TODragonfly_State1_FlyToPoint, self);
            }
        } else if (state < 4) {
            /* state 3 (flee) */
            guest_call(ctx, PSO3_TODragonfly_State3_FleeToPoint, self);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define G_BGMCOL_CTRL_OBJ G_BGMCOL_CTRL_OBJ_8057C890 /* global: the BGM collision controller object (0 = none) */

/** 800B769C PSO3_TObjBgmColCtrl_Dtor (34 instructions). Deletes the global controller object at -0x5690(r13), calls TObject_Dtor and frees this when flagged. */
void port_TObjBgmColCtrl_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self; ctx->gpr[31] = flags;
    /* only a live object is torn down */
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjBgmColCtrl);
        /* delete the global controller object through its virtual destructor */
        const u32 obj = g_u32(ctx, G_BGMCOL_CTRL_OBJ);
        if (obj) {
            q76_g4_vdtor(ctx, obj);
            g_w32(ctx, G_BGMCOL_CTRL_OBJ, 0);
        }
        /* base destructor, then free self when flagged */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* BGM zone table: 12 entries of 0x14 bytes (vec3 position, then two parameters). */
#define BGMCOL_ZONE_TABLE G_BGMCOL_ZONE_TABLE
enum {
    BGMCOL_SCENE = 0x12,       /* the only scene that has BGM zones */
    BGMCOL_ZONE_COUNT = 12,
    BGMCOL_ZONE_SIZE = 0x14,
    BGMCOL_ZONE_PARAM_A = 0x0C,
    BGMCOL_ZONE_PARAM_B = 0x10,
    BGMCOL_OBJ_SIZE = 0xA0,    /* TObjBgmCol allocation */
    STK_BGM_RECORD = 8,        /* spawn record */
    STK_BGM_POS = 0x14,        /* record position (vec3) */
    STK_BGM_PARAM_A = 0x2C,
    STK_BGM_PARAM_B = 0x38
};

/** 800B77DC PSO3_TObjBgmColCtrl_SpawnBgmZones (45 instructions). In scene 0x12 spawns 12 BGM collision objects from a 0x14-byte table. */
void port_TObjBgmColCtrl_SpawnBgmZones(CPUState* ctx) {
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x60);
    g_w32(ctx, SMALL_DATA(-0x5698), 4);
    /* initialise the spawn record on the stack */
    guest_call(ctx, PSO3_SpawnRecord_Init, sp + STK_BGM_RECORD);
    /* only this scene has BGM zones */
    if (guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == BGMCOL_SCENE) {
        const u32 table = BGMCOL_ZONE_TABLE /* lis -0x7fc1; addi -0x3edc */;
        ctx->gpr[29] = sp + STK_BGM_POS;
        ctx->gpr[30] = table;
        for (s32 i = 0; i < BGMCOL_ZONE_COUNT; i++) {
            const u32 entry = table + (u32)i * BGMCOL_ZONE_SIZE;
            ctx->gpr[27] = (u32)i;
            ctx->gpr[31] = (u32)i * BGMCOL_ZONE_SIZE;
            ctx->gpr[28] = entry;
            /* copy the zone position and its two parameters into the record */
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_BGM_POS, entry);
            const u32 w0 = g_u32(ctx, entry + BGMCOL_ZONE_PARAM_A);
            set_fpr(ctx, 0, g_f32(ctx, entry + BGMCOL_ZONE_PARAM_A));
            const u32 w1 = g_u32(ctx, entry + BGMCOL_ZONE_PARAM_B);
            g_w32(ctx, sp + STK_BGM_PARAM_A, w0);
            g_w32(ctx, sp + STK_BGM_PARAM_B, w1);
            /* allocate and construct one BGM collision object for the zone */
            const u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, BGMCOL_OBJ_SIZE);
            if (obj != 0) guest_call(ctx, PSO3_TObjBgmCol_Ctor, obj, g_u32(ctx, G_BGMCOL_CTRL_OBJ), sp + STK_BGM_RECORD);
        }
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x60);
}

enum { INFOCOL_RADIUS = 0xAC /* f32: activation radius of the info post */ };

/** 800BCFD4 PSO3_TObjInfoCol_Update (38 instructions). If the local player is within range (radius at +0xAC) and presses the button, opens the lobby menu widget. */
void port_TObjInfoCol_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* f1 = radius^2 for the "local player within range" test */
    const float radius = g_f32(ctx, self + INFOCOL_RADIUS);
    set_fpr(ctx, 0, radius);
    set_fpr(ctx, 1, (float)(radius * radius));
    if ((s32)guest_call(ctx, PSO3_TObjInfoCol_IsLocalPlayerWithin, self) == 1) {
        /* the action button was pressed */
        if ((s32)guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_STATE /* lis -0x7fb6; addi 0x2918; addi 0x20 */, 4) != 0) {
            /* the local player must not be flagged (0x334 bit 0x100) and must have a non-null CFC */
            const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, G_GAME_HUD_SEAT));
            ctx->gpr[31] = player;
            int proceed = 1;
            if (player != 0) {
                if ((s32)guest_call(ctx, PSO3_TObj_HasFlag334_100, player) != 0) proceed = 0;
            }
            if (proceed && player != 0) {
                if ((s32)guest_call(ctx, PSO3_TObjPlayer_IsCFCNull_80032164, player) == 0) proceed = 0;
            }
            /* open the lobby menu widget unless global 0x5998 is set */
            if (proceed) {
                if ((s32)guest_call(ctx, PSO3_TObjInfoCol_IsGlobal5998Zero) != 0) guest_call(ctx, PSO3_Lobby_BuildMenuWidget_0xcf);
            }
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum { OPTPAGE_MODE = 0x20 /* s32: 0..3, picks the config page flags */ };

/** 800C8470 PSO3_TOptionsPage_OpenConfigPageForMode (34 instructions). Opens the boot-switcher config page with flags chosen by mode 0..3. */
void port_TOptionsPage_OpenConfigPageForMode(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* mode 0:(1,0) 1:(0,0) 2:(1,1) 3:(0,1) */
    const s32 mode = g_s32(ctx, self + OPTPAGE_MODE);
    if (mode == 2) guest_call(ctx, PSO3_BootSwitcher_OpenConfigPage, 1, 1);
    else if (mode < 2) {
        if (mode == 0) guest_call(ctx, PSO3_BootSwitcher_OpenConfigPage, 1, 0);
        else if (mode >= 0) guest_call(ctx, PSO3_BootSwitcher_OpenConfigPage, 0, 0);
    } else if (mode < 4) {
        guest_call(ctx, PSO3_BootSwitcher_OpenConfigPage, 0, 1);
    }
    port_frame_leave(ctx, 0x10);
}

/* 6x3F packet, parsed into a stack buffer (stack slots) and the flag it sets on the player. */
enum { PLAYER_FACING = 0x60 }; /* TObjPlayer: facing angle */
#define SUB3F_PLAYER_FLAG_BIT 0x00100000u /* cleared or set in the player flags at +0x30 depending on the packet */
enum {
    STK_PKT = 8,                /* packet buffer */
    STK_PKT_PLAYER_SLOT = 0xA,  /* u16: slot of the player to move */
    STK_PKT_FLAG = 0xC,         /* s16: 1 sets SUB3F_PLAYER_FLAG_BIT, else clears it */
    STK_PKT_VALUE = 0xE,        /* s16: stored in the player at +0x60 */
    STK_PKT_SCENE = 0x10,       /* s16: scene object id, < 0 = unchanged */
    STK_PKT_AREA = 0x12,        /* s16: area id, < 0 = unchanged */
    STK_PKT_POS = 0x14          /* vec3: new position */
};

/** 800E8F1C PSO3_Sub6x3F_SetPosition (60 instructions). Parses a 6x3F packet into a stack buffer and, if valid, moves the target player to the position and updates its scene/area/flags. */
void port_Sub6x3F_SetPosition(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self;
    /* parse the packet into the stack buffer: init, copy header, byte-swap, validate */
    guest_call(ctx, PSO3_TObjPlayer_InitSub3F, sp + STK_PKT);
    guest_call(ctx, PSO3_TObjPlayer_CopySubHeaderRet_Thunk28, sp + STK_PKT, self);
    guest_call(ctx, PSO3_TObjPlayer_ByteSwapSub3F, sp + STK_PKT);
    if (guest_call(ctx, PSO3_SubCmd_ValidateFieldObjTarget_Thunk9, sp + STK_PKT) != 0) {
        /* find the target player */
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u16(ctx, sp + STK_PKT_PLAYER_SLOT));
        ctx->gpr[31] = player;
        if (player) {
            /* move the player to the packet position */
            guest_call(ctx, PSO3_TObjFieldBase_CopyPosTo, player, sp + STK_PKT_POS);
            guest_call(ctx, PSO3_TObjPlayer_SetFlag334_400000, player);
            /* optional new scene object / area */
            s32 scene = g_s16(ctx, sp + STK_PKT_SCENE);
            if (scene >= 0) {
                guest_call(ctx, PSO3_TObjPlayer_SetSceneObj3E0, player, (u32)scene);
                const u32 area = guest_call(ctx, PSO3_Area_Lookup, (u32)(s32)g_s16(ctx, sp + STK_PKT_SCENE));
                guest_call(ctx, PSO3_TObjPlayer_SetSub3DC, player, area);
            }
            s32 areaId = g_s16(ctx, sp + STK_PKT_AREA);
            if (areaId >= 0) guest_call(ctx, PSO3_TObj_SetAreaIdForScene, player, (u32)areaId);
            /* copy the value and set or clear the flag bit */
            ctx->gpr[0] = (u32)(s32)g_s16(ctx, sp + STK_PKT_VALUE);
            g_w32(ctx, player + PLAYER_FACING, ctx->gpr[0]);
            ctx->gpr[0] = (u32)(s32)g_s16(ctx, sp + STK_PKT_FLAG);
            if ((s32)ctx->gpr[0] != 1) guest_call(ctx, PSO3_TObjMotion_ClearFlags30, player, SUB3F_PLAYER_FLAG_BIT /* lis 0x10 */);
            else guest_call(ctx, PSO3_TObjFieldBase_OrFlags30, player, SUB3F_PLAYER_FLAG_BIT /* lis 0x10 */);
            /* finally trigger the player action 1 */
            guest_call(ctx, PSO3_TObjPlayer_DoAction, player, 1, 0);
        } else {
            ctx->gpr[3] = 0;
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* Layout of the record swapped by ByteSwap32And16. */
enum {
    SWAPREC_SUB4 = 4,              /* sub-struct swapped by ByteSwap16InPlace_Thunk4 */
    SWAPREC_SHORTS_FIRST = 0x104,  /* eight 16-bit values 0x104..0x112 */
    SWAPREC_SHORTS_LAST = 0x112,
    SWAPREC_WORD_A = 0x114,
    SWAPREC_WORD_B = 0x118
};

/** 800F0240 PSO3_ByteSwap32And16 (33 instructions). Byte-swaps the 32/16-bit fields of a record in place. */
void port_ByteSwap32And16(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* leading 32-bit word, then the sub-struct at +4 */
    guest_call(ctx, PSO3_ByteSwap32InPlace, self);
    guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk4, self + SWAPREC_SUB4);
    /* the 16-bit values */
    for (u32 off = SWAPREC_SHORTS_FIRST; off <= SWAPREC_SHORTS_LAST; off += 2) guest_call(ctx, PSO3_ByteSwap16InPlace, self + off);
    /* trailing 32-bit words */
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + SWAPREC_WORD_A);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + SWAPREC_WORD_B);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Layout of the sub-struct swapped by ByteSwap16InPlace_Thunk4. */
enum {
    SWAPSTRUCT_WORDS = 4,         /* 23 32-bit words start here */
    SWAPSTRUCT_WORD_COUNT = 0x17,
    SWAPSTRUCT_SUB60 = 0x60,
    SWAPSTRUCT_SUBB0 = 0xB0,
    SWAPSTRUCT_ENTRIES = 0xC0,    /* 3 entries of 8 bytes */
    SWAPSTRUCT_ENTRY_STRIDE = 8,
    SWAPSTRUCT_ENTRY_COUNT = 3
};

/** 800F02C4 PSO3_ByteSwap16InPlace_Thunk4 (33 instructions). Byte-swaps a struct: 16-bit head, 23 words at +4, sub-structs at +0x60 and +0xB0, 3 entries at +0xC0 stride 8. */
void port_ByteSwap16InPlace_Thunk4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    /* leading 16-bit value */
    guest_call(ctx, PSO3_ByteSwap16InPlace, self);
    /* 23 32-bit words */
    for (u32 i = 0, off = 0; (s32)i < SWAPSTRUCT_WORD_COUNT; i++, off += 4) {
        ctx->gpr[30] = i;
        ctx->gpr[31] = off;
        guest_call(ctx, PSO3_ByteSwap32InPlace_ThunkT, self + (off + SWAPSTRUCT_WORDS));
    }
    /* the sub-structs at +0x60 and +0xB0 (r30/r31 as the original left them) */
    ctx->gpr[30] = 0x17;
    ctx->gpr[31] = 0x5C;
    guest_call(ctx, PSO3_ByteSwap16And32InPlace4, self + SWAPSTRUCT_SUB60);
    guest_call(ctx, PSO3_ByteSwap32InPlaceViaThunk, self + SWAPSTRUCT_SUBB0);
    /* 3 entries of 8 bytes */
    for (u32 i = 0, off = 0; (s32)i < SWAPSTRUCT_ENTRY_COUNT; i++, off += SWAPSTRUCT_ENTRY_STRIDE) {
        ctx->gpr[30] = i;
        ctx->gpr[31] = off;
        guest_call(ctx, PSO3_ByteSwap32InPlace_ThunkP, self + (off + SWAPSTRUCT_ENTRIES));
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TGlobalBlockClear fields. */
#define GLOBALBLOCK_VTABLE G_QUESTFILE_VTABLE
enum {
    GLOBALBLOCK_BUFFER = 0x198,  /* buffer freed by the destructor */
    GLOBALBLOCK_FLAG = 0x1A0     /* s32: 0 = this object owns the global block */
};

enum { GAMEDATA_WORD = 0x44C }; /* game data object */

/** 8010D48C PSO3_TGlobalBlockClear_Dtor (34 instructions). Resets the global block, frees the buffer at +0x198, releases the base object, optionally frees self. */
void port_TGlobalBlockClear_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    /* only a live object is torn down */
    if (self != 0) {
        /* restore this class' vtable before the teardown */
        g_w32(ctx, self + OBJ_VTABLE, GLOBALBLOCK_VTABLE); /* lis -0x7fbb; addi 0x5014 */
        /* owner: clear its global slot and the global block; otherwise just reset the other global */
        if ((s32)g_u32(ctx, self + GLOBALBLOCK_FLAG) == 0) {
            g_w32(ctx, G_QUEST_FILE_MODE_RUN, 0);
            guest_call(ctx, PSO3_TGlobalBlockClear_ClearGlobalBlock);
        } else {
            g_w32(ctx, G_QUEST_FILE_MODE_LOAD, 0);
        }
        /* free the buffer */
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, g_u32(ctx, self + GLOBALBLOCK_BUFFER));
        /* base destructor, then free self when flagged */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Memory card save globals (small data). */
#define MEMCARD_NOT_ATTEMPTED 0xFFFF0000u   /* result when nothing was tried */
#define G_SYSTEM_FILE_BUFFER G_MC_CARD_OBJ /* system file data buffer (0x12C bytes), 0 = none */
#define G_SAVE_BLOCK_A G_SAVE_BLOCK_A_8057CB08  /* encrypted character save block A */
#define G_SAVE_BLOCK_B G_SAVE_BLOCK_B_8057CB0C  /* character save block B */
#define G_SAVE_IDENTITY_COPY G_SAVE_IDENTITY_COPY_8057CB10  /* copy of the identity part (0x41C bytes) */
#define G_SAVE_GAMEDATA_COPY G_SAVE_GAMEDATA_COPY_8057CB14  /* copy of the game-data part (0x358C bytes) */

/** 80115968 PSO3_MemCard_OpenSystemFileForUpdate (33 instructions). Opens the system file by name and rewrites it; returns the error code (0xFFFF0000 if nothing was attempted). */
void port_MemCard_OpenSystemFileForUpdate(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* start with "nothing attempted" */
    u32 r31 = MEMCARD_NOT_ATTEMPTED; /* lis -1 */
    ctx->gpr[31] = r31;
    /* only with a system file buffer and an idle card */
    if (g_u32(ctx, G_SYSTEM_FILE_BUFFER) != 0 && (s32)guest_call(ctx, PSO3_MemCard_GetOpState) == 0) {
        r31 = guest_call(ctx, PSO3_MemCard_OpenByName, g_u32(ctx, G_MC_HANDLE_C), G_STR_CARD_SYSTEM /* lis -0x7fbb; addi 0x52e4 */, 1);
        ctx->gpr[31] = r31;
        /* opened fine and rumble is off: write the system file */
        if (r31 == 0 && (s32)guest_call(ctx, PSO3_Pad_StopAllRumble_Thunk) != 0) {
            r31 = guest_call(ctx, PSO3_MemCard_WriteSystemFile, g_u32(ctx, G_MC_HANDLE_C));
            ctx->gpr[31] = r31;
            /* success: record the new card state (0xF) */
            if (r31 == 0) guest_call(ctx, PSO3_Global_Set53f8, 0xF);
        }
    }
    ctx->gpr[3] = r31;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80117670 PSO3_Save_WriteAll (35 instructions). Stops rumble; when save globals are set, snapshots the character and writes the save file. Returns 0xFFFF0000. */
void port_Save_WriteAll(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* no rumble while the card is written */
    guest_call(ctx, PSO3_Pad_StopAllRumble);
    /* only when the save block and both copies exist */
    if (g_u32(ctx, G_SAVE_IDENTITY_COPY) != 0 && g_u32(ctx, G_SAVE_GAMEDATA_COPY) != 0 && g_u32(ctx, G_SAVE_BLOCK_A) != 0) {
        /* outside challenge/battle rules (and mode 1) snapshot the character first */
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, G_GAME_HUD_SEAT));
        if (player != 0) {
            if ((s32)guest_call(ctx, PSO3_TObjPlayer_IsChallengeOrBattleRules, player) == 0 && g_s32(ctx, SMALL_DATA(-0x6D28)) == 1) {
                guest_call(ctx, PSO3_CharSave_SnapshotFromIdentity);
                guest_call(ctx, PSO3_Global_Return1G);
            }
        }
        /* then update playtime and the card collection and write the file */
        guest_call(ctx, PSO3_Global_ClearBits, 3);
        guest_call(ctx, PSO3_UpdatePlaytime);
        guest_call(ctx, PSO3_CardColl_LoadToGD);
        guest_call(ctx, PSO3_MemCard_WriteSaveFile);
    }
    ctx->gpr[3] = 0xFFFF0000u /* lis r3,-1 */;
    port_frame_leave(ctx, 0x10);
}

enum {
    SAVE_IDENTITY_SIZE = 0x41C,
    SAVE_GAMEDATA_SIZE = 0x358C
};

/* CharSave fields (named in readability round 3). */
enum {
    SLOT_WORD_36C = 0x36C,   /* u32 word of the identity block, must be 0 to copy item record */
};

/* GameData fields (named in readability round 3). */
enum {
    GAMEDATA_WORD_448 = 0x448,   /* u32 word next to GAMEDATA_WORD, must be 0 */
};

/** 80118494 PSO3_CharSave_ClearHandsAndStatsAndSync (48 instructions). Copies identity and game data into the save buffers, then clears or copies item records. */
void port_CharSave_ClearHandsAndStatsAndSync(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* copy the identity and game-data parts of the save block into their buffers */
    u32 identity_src = guest_call(ctx, PSO3_GetIdentityPtr, g_u32(ctx, G_SAVE_BLOCK_A));
    guest_call(ctx, SDK_memmove, g_u32(ctx, G_SAVE_IDENTITY_COPY), identity_src, SAVE_IDENTITY_SIZE);
    u32 gamedata_src = guest_call(ctx, PSO3_GetGameDataPtr, g_u32(ctx, G_SAVE_BLOCK_A));
    guest_call(ctx, SDK_memmove, g_u32(ctx, G_SAVE_GAMEDATA_COPY), gamedata_src, SAVE_GAMEDATA_SIZE);
    /* save the card collection from the game data */
    guest_call(ctx, PSO3_CardColl_SaveFromGD, 0);
    /* item records: clear the hands/stats, or copy the item record when the save is empty */
    if (guest_call(ctx, PSO3_GetGlobal53CC) == 0) {
        if ((u32)guest_call(ctx, PSO3_Object_TestGlobalFlag, 1) != 0) {
            guest_call(ctx, PSO3_CharSave_ClearHandsAndStats);
        } else {
            const u32 save = g_u32(ctx, G_SAVE_IDENTITY_COPY);
            ctx->gpr[3] = save;
            if (g_u8(ctx, save) == 0 && g_s32(ctx, save + SLOT_WORD_36C) == 0) {
                const u32 gd = g_u32(ctx, G_SAVE_GAMEDATA_COPY);
                ctx->gpr[4] = gd;
                if (g_s32(ctx, gd + GAMEDATA_WORD_448) == 0 && g_s32(ctx, gd + GAMEDATA_WORD) == 0)
                    guest_call(ctx, PSO3_TItem_CopyItemRecordForPlayer, save, gd);
            }
        }
    }
    /* finally copy the single-byte-font flag into the save header */
    const u32 value = g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK);
    const u32 save = g_u32(ctx, G_SAVE_IDENTITY_COPY);
    ctx->gpr[3] = save;
    g_w8(ctx, save + 3, value);
    port_frame_leave(ctx, 0x10);
}

/* Memory card file header (0x60 bytes) built on the stack, and the file-record strings (G_CF_FILE_REC). */
#define SYSTEM_FILE_SIZE 0x12C
enum {
    STK_HDR = 8,               /* header start: file name at +0 */
    STK_HDR_SIZE = 0x60,
    STK_HDR_NAME2 = 0x1A,      /* second string (comment line) */
    STK_HDR_DATA = 0x3C,       /* 0x10 bytes of icon/banner data */
    STK_HDR_DATA_SIZE = 0x10,
    STK_HDR_FIELD_54 = 0x54,   /* u16 = 1 */
    STK_HDR_FIELD_56 = 0x56,   /* u16 = 1 */
    STK_HDR_FIELD_58 = 0x58,   /* u32 = 0 */
    STK_HDR_FIELD_5C = 0x5C,   /* u16 = 0 */
    STK_HDR_BUFFER = 0x60,     /* u32: data buffer of the file */
    STK_HDR_LENGTH = 0x64,     /* u32: data length */
    CFREC_TITLE = 0x74,        /* "PSO EPISODE III" */
    CFREC_SYSTEM_NAME = 0x88,  /* "SYSTEM_FILE" */
    CFREC_CHARACTER_NAME = 0x20, /* "CHARACTER_FILE" */
    CFREC_DATA_SYSTEM = 0x120,
    CFREC_DATA_CHARACTER = 0x44
};

/** 8011931C PSO3_MemCard_FillSystemFileHeader (44 instructions). Builds the 0x60-byte save-file header on the stack (names, banner, icon) and calls BuildFile. */
void port_MemCard_FillSystemFileHeader(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    const u32 base = G_CF_FILE_REC; /* lis -0x7fbb; addi 0x5290 */
    ctx->gpr[31] = base;
    /* zero the header, then fill title, file name and icon data */
    guest_call(ctx, SDK_memset, sp + STK_HDR, 0, STK_HDR_SIZE);
    guest_call(ctx, SDK_strcpy, sp + STK_HDR, base + CFREC_TITLE);
    guest_call(ctx, SDK_strcpy, sp + STK_HDR_NAME2, base + CFREC_SYSTEM_NAME);
    guest_call(ctx, SDK_memmove, sp + STK_HDR_DATA, base + CFREC_DATA_SYSTEM, STK_HDR_DATA_SIZE);
    /* banner/icon setup, then the fixed fields */
    guest_call(ctx, PSO3_MemCard_SetFileBannerIcon, sp + STK_HDR, 0);
    const u32 r6 = g_u32(ctx, G_SYSTEM_FILE_BUFFER);
    g_w16(ctx, sp + STK_HDR_FIELD_54, 1);
    g_w16(ctx, sp + STK_HDR_FIELD_56, 1);
    g_w32(ctx, sp + STK_HDR_FIELD_58, 0);
    g_w16(ctx, sp + STK_HDR_FIELD_5C, 0);
    g_w32(ctx, sp + STK_HDR_BUFFER, r6);
    g_w32(ctx, sp + STK_HDR_LENGTH, SYSTEM_FILE_SIZE);
    /* the data buffer is the system file buffer; build the card file */
    guest_call(ctx, PSO3_MemCard_BuildFile, g_u32(ctx, G_MC_SYSTEM_SIZE), sp + STK_HDR, 0, r6, 0, 1);
    guest_call(ctx, PSO3_Stub_Nop_CE, sp + STK_HDR);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x70);
}

#define SAVE_FILE_SIZE 0x000194B0u /* size of the character file data */

/** 801193CC PSO3_CreateFileEntry (58 instructions). Builds a memory-card file header on the stack, writes it to the card and decrypts the block. */
void port_CreateFileEntry(CPUState* ctx) {
    const u32 which = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    ctx->gpr[30] = which;
    const u32 tbl = G_CF_FILE_REC /* lis -0x7fbb; addi 0x5290 */;
    ctx->gpr[31] = tbl;
    /* zero the header, then fill title, file name and icon data */
    guest_call(ctx, SDK_memset, sp + STK_HDR, 0, STK_HDR_SIZE);
    guest_call(ctx, SDK_strcpy, sp + STK_HDR, tbl + CFREC_TITLE);
    guest_call(ctx, SDK_strcpy, sp + STK_HDR_NAME2, tbl + CFREC_CHARACTER_NAME);
    guest_call(ctx, SDK_memmove, sp + STK_HDR_DATA, tbl + CFREC_DATA_CHARACTER, STK_HDR_DATA_SIZE);
    /* banner/icon setup, then the fixed fields */
    guest_call(ctx, PSO3_MemCard_SetFileBannerIcon, sp + STK_HDR, 2);
    g_w16(ctx, sp + STK_HDR_FIELD_54, 1);
    g_w16(ctx, sp + STK_HDR_FIELD_56, 1);
    g_w32(ctx, sp + STK_HDR_FIELD_58, 0);
    g_w16(ctx, sp + STK_HDR_FIELD_5C, 0);
    /* the data buffer is save block A (which != 0) or B */
    if (which != 0) g_w32(ctx, sp + STK_HDR_BUFFER, g_u32(ctx, G_SAVE_BLOCK_A));
    else g_w32(ctx, sp + STK_HDR_BUFFER, g_u32(ctx, G_SAVE_BLOCK_B));
    g_w32(ctx, sp + STK_HDR_LENGTH, SAVE_FILE_SIZE /* lis 2; addi -0x6b50 */);
    /* build the card file, then decrypt the same block for use */
    guest_call(ctx, PSO3_MemCard_BuildFile, g_u32(ctx, G_CARD_READ_SIZE), sp + STK_HDR, 0);
    guest_call(ctx, PSO3_Stub_Nop_CE, sp + STK_HDR);
    if (which != 0) guest_call(ctx, PSO3_DecryptBlock, g_u32(ctx, G_SAVE_BLOCK_A));
    else guest_call(ctx, PSO3_DecryptBlock, g_u32(ctx, G_SAVE_BLOCK_B));
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x70);
}

/* 0x44-byte handler table entries and the handler objects they create. */
enum {
    HANDLER_ENTRY_SIZE = 0x44,
    HENT_FLAGS = 2,        /* s16: HFLAG_* and more */
    HENT_FIELD_4 = 4,      /* s16: copied to the object index (HOBJ_INDEX) */
    HENT_FIELD_A = 0xA,    /* s16: must be 0 for plain entries */
    HENT_FIELD_C = 0xC,    /* s16: copied to HOBJ_FIELD_28 */
    HENT_OBJ = 0x40,       /* u32: the handler object created for the entry */
    HOBJ_FIELD_28 = 0x28,
    HOBJ_INDEX = 0x2C,     /* s16: table index, -1 = none */
    HOBJ_ENTRY = 0x80,     /* u32: back pointer to the table entry */
    VTBL_INIT_SLOT = 0x18, /* vtable +0x18: initialise the object from a table row */
    HFLAG_BUSY = 1,        /* set only while the entry is dispatched */
    HFLAG_ACTIVE = 2       /* an object exists for the entry */
};

/** 80125128 PSO3_Handler_DispatchById_Thunk (62 instructions). Walks an array of 0x44-byte entries and dispatches/initialises a handler object for each eligible entry. */
void port_Handler_DispatchById_Thunk(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], count = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    u32 entry = arg3;
    s32 i = 0;
    ctx->gpr[29] = count;
    /* walk the entries; the entry id is at +0 (-1 = unused) */
    for (; i < (s32)count; i++, entry += HANDLER_ENTRY_SIZE) {
        ctx->gpr[31] = entry;
        ctx->gpr[30] = (u32)i;
        const s32 flags = g_s16(ctx, entry + HENT_FLAGS);
        ctx->gpr[3] = (u32)flags;
        /* skip entries that are flagged 8 or already active, or unused */
        if (flags & 8) continue;
        if (flags & HFLAG_ACTIVE) continue;
        if (g_s16(ctx, entry) == -1) continue;
        if (!(flags & 0x10) && !(flags & HFLAG_BUSY)) {
            if (g_s16(ctx, entry + HENT_FIELD_A) != 0) continue;
        }
        /* create the handler object for the entry */
        const u32 obj = guest_call(ctx, PSO3_Handler_DispatchById, entry);
        if (obj != 0) {
            g_w32(ctx, entry + HENT_OBJ, obj);
            g_w16(ctx, entry + HENT_FLAGS, (u16)(g_s16(ctx, entry + HENT_FLAGS) | HFLAG_ACTIVE));
            /* link object and entry */
            g_w16(ctx, obj + HOBJ_FIELD_28, (u16)g_s16(ctx, entry + HENT_FIELD_C));
            g_w16(ctx, obj + HOBJ_INDEX, (u16)g_s16(ctx, entry + HENT_FIELD_4));
            g_w32(ctx, obj + HOBJ_ENTRY, entry);
            const s32 idx = g_s16(ctx, obj + HOBJ_INDEX);
            if (idx != -1) {
                /* call vtable slot 0x18 (init) with the table row selected by the object index */
                u32 method = g_u32(ctx, obj + OBJ_VTABLE);
                const u32 off = (u32)idx << 2;
                const u32 r4 = g_u32(ctx, G_SETDATA_TABLE_C);
                method = g_u32(ctx, method + VTBL_INIT_SLOT);
                ctx->gpr[12] = method;
                ctx->ctr = method;
                guest_call(ctx, method, obj, r4 + off, 0);
            }
        } else {
            g_w32(ctx, entry + HENT_OBJ, 0);
            ctx->gpr[3] = 0;
        }
        /* dispatch done: clear the busy bit */
        g_w16(ctx, entry + HENT_FLAGS, (u16)(g_s16(ctx, entry + HENT_FLAGS) & 0xFFFE));
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* Transform records: key at +0xC; point/angle offsets and stride differ between the two thunks. */
enum {
    XFORM_KEY = 0xC,       /* s16: key of the table record to apply */
    XFORM48_SIZE = 0x48,
    XFORM48_POINT = 0x14,
    XFORM48_ANGLE = 0x20,
    XFORM44_SIZE = 0x44,
    XFORM44_POINT = 0x10,
    XFORM44_ANGLE = 0x1C
};

/** 801252D8 PSO3_SetTransform_ApplyToPointAndAngle_Thunk2 (33 instructions). For each 0x48-byte record, looks up its table entry (cached by key) and applies the transform. */
void port_SetTransform_ApplyToPointAndAngle_Thunk2(CPUState* ctx) {
    const u32 base = ctx->gpr[3], count = ctx->gpr[4];
    const u32 saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    (void)sp;
    ctx->gpr[25] = base;
    ctx->gpr[26] = count;
    u32 lastKey = 0xFFFFFFFFu;          /* r28 */
    u32 record = ctx->gpr[29];          /* r29 is read before it is ever set when the first key is -1 */
    u32 offset = 0;                      /* r31 */
    s32 i = 0;                           /* r27 */
    for (; i < (s32)count; i++, offset += XFORM48_SIZE) {
        const u32 rec = base + offset;   /* r30 */
        const s32 key = g_s16(ctx, rec + XFORM_KEY);
        ctx->gpr[3] = (u32)key;
        /* look the record up again only when the key changed */
        if ((s32)(s16)lastKey != key) {
            record = guest_call(ctx, PSO3_Table5394_FindRecordByKey, (u32)key);
            lastKey = (u32)g_s16(ctx, rec + XFORM_KEY);
        }
        ctx->gpr[27] = (u32)i; ctx->gpr[28] = lastKey; ctx->gpr[29] = record;
        ctx->gpr[30] = rec; ctx->gpr[31] = offset;
        /* apply the record to the point and angle of this entry */
        if (record != 0) guest_call(ctx, PSO3_SetTransform_ApplyToPointAndAngle, rec + XFORM48_POINT, rec + XFORM48_ANGLE, record);
    }
    ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 8012535C PSO3_SetTransform_ApplyToPointAndAngle_Thunk (33 instructions). For each 0x44-byte record applies its transform, looking up the record by key (cached while the key repeats). */
void port_SetTransform_ApplyToPointAndAngle_Thunk(CPUState* ctx) {
    const u32 base = ctx->gpr[3], count = ctx->gpr[4];
    const u32 saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    u32 key = (u32)-1;           /* r28 */
    u32 rec = ctx->gpr[29];      /* r29: not initialised by the original, caller's value */
    ctx->gpr[25] = base;
    ctx->gpr[26] = count;
    for (s32 i = 0; i < (s32)count; i++) {
        const u32 p = base + (u32)i * XFORM44_SIZE;
        const s16 k = g_s16(ctx, p + XFORM_KEY);
        ctx->gpr[3] = (u32)(s32)k;
        /* look the record up again only when the key changed */
        if ((s32)(s16)key != (s32)k) {
            rec = guest_call(ctx, PSO3_Table5394_FindRecordByKey, (u32)(s32)k);
            key = (u32)(s32)g_s16(ctx, p + XFORM_KEY);
        }
        /* apply the record to the point and angle of this entry */
        if (rec != 0) guest_call(ctx, PSO3_SetTransform_ApplyToPointAndAngle, p + XFORM44_POINT, p + XFORM44_ANGLE, rec);
    }
    ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

#define G_JINGLE_PLAYING G_JINGLE_PLAYING_8057CE98 /* global: non-zero while a jingle is playing */
enum {
    JINGLE_COUNT = 4,
    ADX_TABLE_HANDLE = 4  /* G_ADX_TABLE + 4: the ADXT handle */
};

/** 80130C4C PSO3_Jingle_PlayAcx (41 instructions). Starts jingle number r3 (0..3) from memory through ADXT, sets volume and leaves it paused. */
void port_Jingle_PlayAcx(CPUState* ctx) {
    const u32 jingle_index = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = jingle_index;
    /* only jingles 0..3, and only when none is playing */
    if ((s32)jingle_index >= 0 && (s32)jingle_index < JINGLE_COUNT && g_u32(ctx, G_JINGLE_PLAYING) == 0) {
        guest_call(ctx, PSO3_Adx_StopAllAndStop);
        u32 handle = g_u32(ctx, G_STREAM_BUFS /* lis -0x7fb5; addi -0x7020 */);
        ctx->gpr[31] = handle;
        g_w32(ctx, G_JINGLE_PLAYING, 1);
        /* load the jingle file into the stream buffer */
        const u32 name = g_u32(ctx, G_JINGLE_NAMES /* lis -0x7fba; addi -0x733c */ + (jingle_index << 2));
        guest_call(ctx, PSO3_TGStream_gsSctLoadFile_Thunk, name, handle);
        const u32 adx = G_ADX_TABLE /* lis -0x7fba; addi -0x7348 */;
        ctx->gpr[31] = adx;
        ctx->gpr[30] = jingle_index;
        /* CHECK: LR hook at 0x80130CBC (ADXT_StartMemIdx 0x803786A0 recognised by return address 0x80130CC0; jingle index in r30) */
        /* tell the host audio about the start, then start from memory */
        host_audio_note_jingle_start();
        guest_call(ctx, SDK_ADXT_StartMemIdx, g_u32(ctx, adx + ADX_TABLE_HANDLE), handle, 0);
        /* set the output volume and leave the stream paused */
        const u32 vol = guest_call(ctx, PSO3_Global_Get5130);
        guest_call(ctx, SDK_ADXT_SetOutVol, g_u32(ctx, adx + ADX_TABLE_HANDLE), vol);
        guest_call(ctx, SDK_ADXT_Pause, g_u32(ctx, adx + ADX_TABLE_HANDLE), 0);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TWindowMainMenu fields. */
enum {
    MAINMENU_TACTICAL_WIN = 0x30, /* TWindowTacticalSituation, only in battle stages */
    MAINMENU_TACTICAL_SIZE = 0xC0,
    MAINMENU_ROWS = 0x34,         /* 4 rows of 8 bytes: s16, s16, u32 */
    MAINMENU_ROW_B = 0x36,
    MAINMENU_ROW_C = 0x38,
    MAINMENU_ROW_SIZE = 8,
    MAINMENU_ROW_COUNT = 4,
    MAINMENU_ARG = 0x60,          /* constructor argument r5 */
    MAINMENU_FLAGS = 0x58,
    MMENU_DEPTH = 0x5C,           /* s16: number of pages entered */
    MMENU_CURSOR = 0x5E,          /* s16: saved cursor */
    MMENU_HOVER = 0x54,
    MMENU_WINDOW = 0x1C,          /* ptr: the menu window */
    MAINMENU_SUBWINDOW = 0x20,
    MAINMENU_PAGE_LIST = 0x24,
    MAINMENU_PAGE_INDEX = 0x2C,
    MMENU_PAGE = 0x68
};

/** 8016A8E4 PSO3_TWindowMainMenu_Ctor (60 instructions). Constructs the main-menu window, clears its fields and, in a battle stage, creates the tactical-situation window. */
void port_TWindowMainMenu_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    /* base object, vtable, class pointer and the constructor argument */
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowMainMenu);
    g_w32(ctx, self, g_u32(ctx, G_TWINDOWMAINMENU_CLASS_NAME_PTR));
    g_w32(ctx, self + MAINMENU_ARG, arg5);
    g_w32(ctx, self + MAINMENU_FLAGS, 0);
    g_w16(ctx, self + MMENU_DEPTH, 0);
    g_w16(ctx, self + MMENU_CURSOR, 0);
    g_w32(ctx, self + MMENU_HOVER, 0x28);
    /* clear the four rows */
    for (u32 i = 0, off = 0; i < MAINMENU_ROW_COUNT; i++, off += MAINMENU_ROW_SIZE) {
        g_w16(ctx, self + (off + MAINMENU_ROWS), 0);
        g_w16(ctx, self + (off + MAINMENU_ROW_B), 0);
        g_w32(ctx, self + (off + MAINMENU_ROW_C), 0);
    }
    /* clear the remaining fields, then reset the scroll */
    g_w32(ctx, self + MMENU_WINDOW, 0);
    g_w32(ctx, self + MAINMENU_SUBWINDOW, 0);
    g_w32(ctx, self + MAINMENU_PAGE_LIST, 0);
    g_w32(ctx, self + 0x28, 0);
    g_w32(ctx, self + MAINMENU_PAGE_INDEX, 0);
    g_w32(ctx, self + MAINMENU_TACTICAL_WIN, 0);
    g_w32(ctx, self + MMENU_PAGE, 0);
    guest_call(ctx, PSO3_TWindowMainMenu_ResetScroll, self);
    /* in a battle stage: create the tactical-situation window */
    if ((s32)guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4) != 0) {
        u32 win = guest_call(ctx, PSO3_Heap_Alloc_80134514, MAINMENU_TACTICAL_SIZE);
        ctx->gpr[31] = win;
        if (win != 0) {
            const u32 g = guest_call(ctx, PSO3_Global_Get4fb8);
            win = guest_call(ctx, PSO3_TWindowTacticalSituation_Ctor, win, g, g_u32(ctx, self + MAINMENU_ARG));
            ctx->gpr[31] = win;
        }
        g_w32(ctx, self + MAINMENU_TACTICAL_WIN, win);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {
    OPTCTRL_CHILD = 0x4C,      /* TAdPlayerLoadGC child */
    OPTCTRL_STATE = 0x1C,
    OPTCTRL_FLAGS = 0x1D,
    OPTCTRL_RESULT = 0x24,
    OPTCTRL_MENU_MAIN = 0x28,
    OPTCTRL_MENU_SUB = 0x2C,
    OPTCTRL_WIN_30 = 0x30,
    OPTCTRL_WIN_CHOICE = 0x34,
    OPTCTRL_WIN_BALANCE = 0x38,
    OPTCTRL_WIN_SNAPSHOT = 0x3C,
    OPTCTRL_WIN_RESET_CONFIRM = 0x40,
    OPTCTRL_WIN_SERIAL = 0x44,
    OPTCTRL_PAD_CONFIG = 0x48,
    OPTCTRL_CHILD_SIZE = 0x24
};

/** 8017287C PSO3_TWindowOptionCtrl_Ctor (43 instructions). Constructs the option-control window, allocates its 0x24-byte child and loads the output mode. */
void port_TWindowOptionCtrl_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowOptionCtrl);
    g_w32(ctx, self, g_u32(ctx, G_TWINDOWOPTIONCTRL_CLASS_NAME_PTR));
    /* clear the field block +0x28..+0x48 */
    g_w32(ctx, self + OPTCTRL_MENU_MAIN, 0);
    g_w32(ctx, self + OPTCTRL_MENU_SUB, 0);
    g_w32(ctx, self + OPTCTRL_WIN_30, 0);
    g_w32(ctx, self + OPTCTRL_WIN_CHOICE, 0);
    g_w32(ctx, self + OPTCTRL_WIN_BALANCE, 0);
    g_w32(ctx, self + OPTCTRL_WIN_SNAPSHOT, 0);
    g_w32(ctx, self + OPTCTRL_WIN_RESET_CONFIRM, 0);
    g_w32(ctx, self + OPTCTRL_WIN_SERIAL, 0);
    g_w32(ctx, self + OPTCTRL_PAD_CONFIG, 0);
    /* create the child object */
    u32 child = guest_call(ctx, PSO3_Heap_Alloc_80134514, OPTCTRL_CHILD_SIZE);
    if (child != 0) child = guest_call(ctx, PSO3_TAdPlayerLoadGC_Ctor, child, self, 2);
    g_w32(ctx, self + OPTCTRL_CHILD, child);
    /* load the sound output mode into the window */
    guest_call(ctx, PSO3_TWindowOptionCtrl_LoadOutputMode, self);
    g_w32(ctx, self + OPTCTRL_RESULT, 4);
    g_w8(ctx, self + OPTCTRL_FLAGS, 0);
    g_w8(ctx, self + OPTCTRL_STATE, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Orbit table: 15 words copied once to a working area, then used as pointer-to-member entries of 0xC bytes. */
#define ORBIT_TABLE_SRC G_ORBIT_TABLE_SRC
#define G_ORBIT_INITIALISED SMALL_DATA(-0x4E8C) /* byte: working copy already made */
#define G_ORBIT_SELECTED G_NJ_FADE_STATE    /* index of the selected pointer-to-member */
enum {
    ORBIT_TABLE_WORDS = 15,
    ORBIT_WORK_OFFSET = 0x3C,
    ORBIT_ENTRY_SIZE = 0xC
};

/** 8018A394 PSO3_TOrbitPosition_Update (57 instructions). Copies the 15-word orbit table to its working area once, then calls the selected pointer-to-member and UpdateOrbitPos. */
void port_TOrbitPosition_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r24_to_r31[8] = { ctx->gpr[24], ctx->gpr[25], ctx->gpr[26], ctx->gpr[27], ctx->gpr[28], ctx->gpr[29], ctx->gpr[30], ctx->gpr[31] };
    const u32 sp = port_frame_enter(ctx, 0x30);
    (void)sp;
    const u32 tab = ORBIT_TABLE_SRC; /* lis -0x7fba; addi 0x5068 */
    ctx->gpr[31] = self;
    ctx->gpr[24] = tab;
    /* first call: copy the table to its working area */
    if ((s8)g_u8(ctx, G_ORBIT_INITIALISED) == 0) {
        u32 table_words[ORBIT_TABLE_WORDS];
        for (u32 i = 0; i < ORBIT_TABLE_WORDS; i++) table_words[i] = g_u32(ctx, tab + i * 4);
        for (u32 i = 0; i < ORBIT_TABLE_WORDS; i++) g_w32(ctx, tab + ORBIT_WORK_OFFSET + i * 4, table_words[i]);
        g_w8(ctx, G_ORBIT_INITIALISED, 1);
    }
    /* call the selected pointer-to-member, then update the orbit position */
    const u32 idx = g_u32(ctx, G_ORBIT_SELECTED);
    ctx->gpr[12] = tab + ORBIT_WORK_OFFSET + (u32)((s32)idx * ORBIT_ENTRY_SIZE);
    guest_call(ctx, SDK___ptmf_scall, self);
    guest_call(ctx, PSO3_TOrbitPosition_UpdateOrbitPos, self);
    for (int i = 0; i < 8; i++) ctx->gpr[24 + i] = saved_r24_to_r31[i];
    port_frame_leave(ctx, 0x30);
}

enum {
    CHARSEL_CHILD = 0x20,  /* TCCAeCharaSelect */
    CHARSEL_CHILD_SIZE = 0x88
};

/** 8018A86C PSO3_TChCrCharSelect_Ctor (51 instructions). Constructs the character-select object and its child TCCAeCharaSelect. */
void port_TChCrCharSelect_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TChCrCharSelect);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TCHCRCHARSELECT));
    /* reset the selection global and initialise the table */
    guest_call(ctx, PSO3_ChCr_SetGlobal745C, 0xFFFFFFFFu);
    guest_call(ctx, PSO3_Struct18_InitFromTable);
    /* a stored selection pair (-1 = none) decides whether the child starts with one */
    u32 has_selection;
    if (g_s32(ctx, G_CHRSEL_GROUP) == -1 || g_s32(ctx, G_CHRSEL_SELECTION) == -1) {
        g_w32(ctx, G_CHRSEL_GROUP, 0);
        g_w32(ctx, G_CHRSEL_SELECTION, 0);
        g_w32(ctx, G_CHRSEL_STATE_INDEX, 0);
        has_selection = 0;
    } else {
        g_w32(ctx, G_CHRSEL_STATE_INDEX, 1);
        has_selection = 1;
    }
    ctx->gpr[31] = has_selection;
    /* create the character-select child and restore its saved state */
    u32 child = guest_call(ctx, PSO3_Heap_Alloc_80134514, CHARSEL_CHILD_SIZE);
    if (child != 0) child = guest_call(ctx, PSO3_TCCAeCharaSelect_Ctor, child, self, has_selection, 0xA);
    g_w32(ctx, self + CHARSEL_CHILD, child);
    const u32 obj = g_u32(ctx, self + CHARSEL_CHILD);
    ctx->gpr[3] = obj;
    if (obj != 0) guest_call(ctx, PSO3_Object_SetClampedState, obj, g_u32(ctx, G_CHRSEL_SELECTION));
    /* finally initialise the 8x3 table */
    guest_call(ctx, PSO3_TableD4c50_Init8x3);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {
    CMMENU_SUB = 0x1C,       /* embedded sub-object */
    CMMENU_CHILD = 0x50,     /* child deleted through its virtual destructor */
    CMSUB_FIELD_33 = 0x33    /* byte in the sub-object, set to 2 */
};

/* CharAppearance fields (named in readability round 3). */
enum {
    APPEAR_COLOR24 = 0x18,   /* u32 ARGB name colour, reset to 0xFFDFF56E */
};

/** 8018EFC0 PSO3_TObjCMMainMenu_Dtor (41 instructions). Destructor: deletes the child via its vtable, resets the sub-object, calls the base dtor, frees when delete flag > 0. */
void port_TObjCMMainMenu_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    /* only a live object is torn down */
    if (self != 0) {
        /* restore this class' vtable before the teardown */
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjCMMainMenu);
        /* delete the child with its deleting destructor (child, 1) */
        const u32 child = g_u32(ctx, self + CMMENU_CHILD);
        if (child != 0) {
            const u32 method = g_u32(ctx, g_u32(ctx, child + OBJ_VTABLE) + VTBL_DTOR_SLOT);
            ctx->gpr[12] = method;
            ctx->ctr = method;
            guest_call(ctx, method, child, 1);
            g_w32(ctx, self + CMMENU_CHILD, 0);
        }
        /* reset the embedded sub-object */
        const u32 sub = g_u32(ctx, self + CMMENU_SUB);
        g_w32(ctx, sub + APPEAR_COLOR24, 0xFFDFF56Eu /* lis -0x20; addi -0xa92 */);
        g_w8(ctx, g_u32(ctx, self + CMMENU_SUB) + CMSUB_FIELD_33, 2);
        /* base destructor, then free self when flagged */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* int-to-double conversion trick used by the compiled code: high word 0x43300000 with the signed value xor 0x80000000,
 * minus the bias double 0x4330000080000000. */
#define I2F_EXPONENT_HI 0x43300000u
#define I2F_SIGN_FLIP 0x80000000u
/* TChCrEffTag fields. */
#define EFFTAG_ENTRY_TABLE G_EFFTAG_ENTRY_TABLE /* per-index table of entries to search */
#define EFFTAG_I2F_BIAS G_EFFTAG_I2F_BIAS    /* f64 4503601774854144.0 (2^52 + 2^31) */
#define G_CHCR_SELECTION G_CHCR_SELECTION_8057AAC4 /* global: currently selected index */
#define EFFTAG_BASE_F32 (GUEST_R2 - 0x54D8)      /* f32 15.0: target = 15.0 + table value */
#define EFFTAG_MAX_STEP_F32 (GUEST_R2 - 0x54D4)  /* f32 12.9333: largest step per update */
#define EFFTAG_EASE_F32 (GUEST_R2 - 0x54D0)      /* f32 0.2: share of the remaining distance */
#define EFFTAG_MIN_F32 (GUEST_R2 - 0x54CC)       /* f32 100.0: lower clamp */
#define EFFTAG_MAX_F32 (GUEST_R2 - 0x54C8)       /* f32 294.0: upper clamp */
enum {
    EFFTAG_INDEX = 0x1C,   /* s32: effect tag index */
    EFFTAG_VALUE = 0x20,   /* f32: current value */
    EFFTAG_TARGET = 0x24,  /* f32: target value */
    STK_I2F_HI = 8,        /* high word of the converted double */
    STK_I2F_LO = 0xC,      /* low word (the xor-ed integer) */
    STK_I2F2_HI = 0x10,    /* second converted value */
    STK_I2F2_LO = 0x14
};

/** 801901D8 PSO3_TChCrEffTag_Update (61 instructions). Refreshes the target value from a table on index change, then eases the value at +0x20 towards it and clamps. */
void port_TChCrEffTag_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* the selection changed: reset the tag */
    if ((s32)g_u32(ctx, self + EFFTAG_INDEX) != (s32)g_u32(ctx, G_CHCR_SELECTION))
        guest_call(ctx, PSO3_TChCrEffTag_Reset, self, g_u32(ctx, self + EFFTAG_INDEX));
    /* new target = 15.0 + (short found in the entry table, converted int -> double) */
    const s32 idx = (s32)g_u32(ctx, self + EFFTAG_INDEX);
    if (idx >= 0) {
        const u32 entry = g_u32(ctx, EFFTAG_ENTRY_TABLE /* lis -0x7fc0; addi 0x7f1c */ + ((u32)idx << 2));
        u32 v = guest_call(ctx, PSO3_TableStride20_FindShort, entry);
        v ^= I2F_SIGN_FLIP;
        ctx->gpr[3] = v;
        g_w32(ctx, sp + STK_I2F_LO, v);
        g_w32(ctx, sp + STK_I2F_HI, I2F_EXPONENT_HI);
        ctx->gpr[4] = G_INITIAL_STACK;
        set_fpr(ctx, 2, read_f64(ctx, EFFTAG_I2F_BIAS /* lis -0x7fc0; addi 0x7f50 */));
        set_fpr(ctx, 0, g_f32(ctx, EFFTAG_BASE_F32));
        set_fpr(ctx, 1, read_f64(ctx, sp + STK_I2F_HI));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[2]));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] + ctx->fpr[1]));
        write_f32(ctx, self + EFFTAG_TARGET, ctx->fpr[0]);
    }
    /* ease the value towards the target: a step of at most 12.9333, else 20% of the remaining distance */
    set_fpr(ctx, 1, g_f32(ctx, EFFTAG_MAX_STEP_F32));
    set_fpr(ctx, 2, g_f32(ctx, self + EFFTAG_VALUE));
    set_fpr(ctx, 3, g_f32(ctx, self + EFFTAG_TARGET));
    set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[2]));
    if (ctx->fpr[0] < ctx->fpr[3]) {
        write_f32(ctx, self + EFFTAG_VALUE, ctx->fpr[0]);
    } else {
        set_fpr(ctx, 0, (float)(ctx->fpr[2] - ctx->fpr[1]));
        if (ctx->fpr[0] > ctx->fpr[3]) {
            write_f32(ctx, self + EFFTAG_VALUE, ctx->fpr[0]);
        } else {
            set_fpr(ctx, 0, (float)(ctx->fpr[3] - ctx->fpr[2]));
            set_fpr(ctx, 1, g_f32(ctx, EFFTAG_EASE_F32));
            fmadds_to_fpr(ctx, 0, 1, 0, 2);
            write_f32(ctx, self + EFFTAG_VALUE, ctx->fpr[0]);
        }
    }
    /* clamp the value to [100.0, 294.0] */
    set_fpr(ctx, 1, g_f32(ctx, self + EFFTAG_VALUE));
    set_fpr(ctx, 0, g_f32(ctx, EFFTAG_MIN_F32));
    if (ctx->fpr[1] < ctx->fpr[0]) {
        write_f32(ctx, self + EFFTAG_VALUE, ctx->fpr[0]);
    } else {
        set_fpr(ctx, 0, g_f32(ctx, EFFTAG_MAX_F32));
        if (ctx->fpr[1] > ctx->fpr[0]) write_f32(ctx, self + EFFTAG_VALUE, ctx->fpr[0]);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

#define AE_SETUP_FLAGS_60 0x60u /* flag bits that make the last entry 4 wide instead of 3 */

/** 8019CD44 PSO3_Ae_SetupFiveEntries (50 instructions). Sets up five two-byte field entries on the object; the last depends on flag bits 0x60. */
void port_Ae_SetupFiveEntries(CPUState* ctx) {
    const u32 flags = ctx->gpr[3], obj = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = flags;
    ctx->gpr[31] = obj;
    /* five two-byte field entries; the last one depends on the flags */
    guest_call(ctx, PSO3_Object_SetTwoByteFields_Thunk, obj, 0, 0, 1, 0);
    guest_call(ctx, PSO3_Object_SetTwoByteFields_Thunk, obj, 1, 0, 1, 0);
    guest_call(ctx, PSO3_Object_SetTwoByteFields_Thunk, obj, 0, 1, 2, 0);
    guest_call(ctx, PSO3_Object_SetTwoByteFields_Thunk, obj, 0, 2, 2, 1);
    if ((flags & AE_SETUP_FLAGS_60) != 0) guest_call(ctx, PSO3_Object_SetTwoByteFields_Thunk, obj, 0, 3, 4, 0);
    else guest_call(ctx, PSO3_Object_SetTwoByteFields_Thunk, obj, 0, 3, 3, 0);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Character save slot fields. */
enum {
    CHARSLOT_TYPE_NEW = 5,     /* slot type written at +0 */
    CHARSLOT_FONT_OK = 3,      /* byte: single-byte font flag */
    CHARSLOT_SLOT_BYTE = 0x3A1,
    CHARSLOT_AE_FLAGS = 0x3A4, /* flags passed to Ae_SetupFiveEntries */
    CHARSLOT_AE_OBJ = 0x3C0
};

/** 8019D0B4 PSO3_CharSave_InitNewSlot (40 instructions). Initialises a fresh character slot (type 5, default item entry, stats, records); returns 1, or 0 for a null slot. */
void port_CharSave_InitNewSlot(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self;
    if (self == 0) {
        ctx->gpr[3] = 0;
    } else {
        /* mark the slot as new and copy the default item entry for its slot */
        const u32 slotByte = g_u8(ctx, self + CHARSLOT_SLOT_BYTE);
        ctx->gpr[30] = slotByte;
        g_w8(ctx, self, CHARSLOT_TYPE_NEW);
        const u32 ptr = guest_call(ctx, PSO3_TObjPlayer_GetPtr4, self);
        ctx->gpr[31] = ptr;
        const u32 idx = guest_call(ctx, PSO3_TObjPlayer_ClampIndex0To11_Thunk3, slotByte);
        guest_call(ctx, PSO3_TObjPlayer_CopyItemEntry_Thunk, CHARSLOT_TYPE_NEW, idx, ptr);
        /* default stats, then the five Ae entries and the record fill */
        guest_call(ctx, PSO3_Object_SetByte173, self, 3);
        guest_call(ctx, PSO3_ChrCreate_InitStats_Thunk, self);
        guest_call(ctx, PSO3_Ae_SetupFiveEntries, g_u32(ctx, self + CHARSLOT_AE_FLAGS), self + CHARSLOT_AE_OBJ);
        const u32 at = guest_call(ctx, PSO3_Object_GetAt408B, self);
        guest_call(ctx, PSO3_Record_Fill14AndMaybeZero, g_u32(ctx, self + CHARSLOT_AE_FLAGS), at);
        /* single-byte font flag from the game global */
        g_w8(ctx, self + CHARSLOT_FONT_OK, g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK));
        ctx->gpr[3] = 1;
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum {
    ADTIME_CHILD = 0x54,   /* deleted through its virtual destructor */
    ADTIME_WINDOW = 0x58,  /* closed */
    ADTIME_UIOBJ = 0x5C    /* marked for delete */
};

/** 801A7E60 PSO3_TAdTimeSetGC_Dtor (46 instructions). Deletes child objects at +0x54/+0x58/+0x5C, calls TObject_Dtor and frees this when flagged. */
void port_TAdTimeSetGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self; ctx->gpr[31] = flags;
    /* only a live object is torn down */
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdTimeSetGC);
        /* release the three owned objects, clearing each pointer */
        u32 obj = g_u32(ctx, self + ADTIME_CHILD);
        if (obj) {
            q76_g4_vdtor(ctx, obj);
            g_w32(ctx, self + ADTIME_CHILD, 0);
        }
        obj = g_u32(ctx, self + ADTIME_WINDOW);
        if (obj) {
            guest_call(ctx, PSO3_Window_Close, obj);
            g_w32(ctx, self + ADTIME_WINDOW, 0);
        }
        obj = g_u32(ctx, self + ADTIME_UIOBJ);
        if (obj) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
            g_w32(ctx, self + ADTIME_UIOBJ, 0);
        }
        /* base destructor, then free self when flagged */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Text-id tables of the choice menu: mode 0 uses 5 ids, otherwise 2. */
#define CHOICE_TABLE_FULL G_CHOICE_TABLE_FULL
#define CHOICE_TABLE_SHORT G_CHOICE_TABLE_SHORT
enum {
    CHOICE_COUNT_FULL = 5,
    CHOICE_COUNT_SHORT = 2,
    CHOICE_MENU_SIZE = 0x304
};

/** 801B9E8C PSO3_TChoiceMenu_CreateChoiceMenu (59 instructions). Allocates a 0x304-byte menu object, fills its text slots from a table (5 or 2 entries) and returns it. */
void port_TChoiceMenu_CreateChoiceMenu(CPUState* ctx) {
    const u32 owner = ctx->gpr[3], mode = ctx->gpr[4];
    const u32 saved_r24 = ctx->gpr[24], saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    u32 count, table;
    ctx->gpr[24] = owner;
    ctx->gpr[25] = mode;
    /* pick the text-id table by mode */
    if (mode == 0) {
        count = CHOICE_COUNT_FULL;
        table = CHOICE_TABLE_FULL /* lis -0x7fbf; addi 0x34d0 */;
    } else {
        count = CHOICE_COUNT_SHORT;
        table = CHOICE_TABLE_SHORT /* lis -0x7fbf; addi 0x34e4 */;
    }
    ctx->gpr[28] = count;
    ctx->gpr[29] = table;
    /* allocate and construct the menu layer */
    u32 menu = guest_call(ctx, PSO3_Heap_Alloc_80134514, CHOICE_MENU_SIZE);
    ctx->gpr[30] = menu;
    if (menu != 0) {
        menu = guest_call(ctx, PSO3_AeObject_CreateLayer, menu, owner);
        ctx->gpr[30] = menu;
    }
    /* size 0x140 x 0x104 (stored as floats) and the entry count */
    guest_call(ctx, PSO3_Object_InitCountersFromInts, menu, 0x140, 0x104, count);
    /* fill each slot with the text and id from the table */
    for (s32 i = 0; i < (s32)count; i++) {
        const u32 id = g_u32(ctx, table + (u32)i * 4);
        ctx->gpr[26] = (u32)i;
        ctx->gpr[27] = id;
        ctx->gpr[31] = (u32)i * 4;
        const u32 str = guest_call(ctx, PSO3_Text_GetString_Thunk2, owner, id);
        guest_call(ctx, PSO3_Str_Copy_Thunk5, menu, str, (u32)i);
        guest_call(ctx, PSO3_Table_SetSlot2cc, menu, id, (u32)i);
    }
    /* mode 0 only: flag the menu */
    if (mode == 0) guest_call(ctx, PSO3_Object_Set3cOne, menu);
    /* finish: set up the three sub-object clips */
    guest_call(ctx, PSO3_AeFlags4_Clear161_Thunk, menu);
    ctx->gpr[3] = menu;
    ctx->gpr[24] = saved_r24; ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* Choice-menu object: three sub-objects, each with an animation player at +0x1C. */
enum {
    AEMENU_SUB_A = 0x20,
    AEMENU_SUB_B = 0x24,
    AEMENU_SUB_C = 0x28,
    AEMENU_ANIM = 0x1C,        /* animation player inside a sub-object */
    AEMENU_FLAG_2F4 = 0x2F4,   /* s32 = 1 */
    AEMENU_CLIP_A = 0x1AD,
    AEMENU_CLIP_B = 0x1B3,
    AEMENU_CLIP_C = 0x1AF
};

/** 801BA8E0 PSO3_AeFlags4_Clear161_Thunk (36 instructions). Sets +0x2F4 = 1, then sets clip (0x1AD/0x1B3/0x1AF) and clears flags on the three sub-objects at +0x20/+0x24/+0x28. */
void port_AeFlags4_Clear161_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* for each sub-object: set its clip, then clear flags 0x161 */
    g_w32(ctx, self + AEMENU_FLAG_2F4, 1);
    guest_call(ctx, PSO3_AeAnimPlayer_SetClip_Thunk, g_u32(ctx, self + AEMENU_SUB_A) + AEMENU_ANIM, AEMENU_CLIP_A, 0x10);
    guest_call(ctx, PSO3_AeFlags4_Clear161, g_u32(ctx, self + AEMENU_SUB_A) + AEMENU_ANIM);
    guest_call(ctx, PSO3_AeAnimPlayer_SetClip_Thunk, g_u32(ctx, self + AEMENU_SUB_B) + AEMENU_ANIM, AEMENU_CLIP_B, 0x10);
    guest_call(ctx, PSO3_AeFlags4_Clear161, g_u32(ctx, self + AEMENU_SUB_B) + AEMENU_ANIM);
    guest_call(ctx, PSO3_AeAnimPlayer_SetClip_Thunk, g_u32(ctx, self + AEMENU_SUB_C) + AEMENU_ANIM, AEMENU_CLIP_C, 0x10);
    guest_call(ctx, PSO3_AeFlags4_Clear161, g_u32(ctx, self + AEMENU_SUB_C) + AEMENU_ANIM);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {
    AEOBJ_COUNTER = 0x40,       /* counter (3 values + bit) */
    AEOBJ_WIDTH_F32 = 0x2FC,    /* f32 from the first integer argument */
    AEOBJ_HEIGHT_F32 = 0x300    /* f32 from the second integer argument */
};
#define COUNTERS_I2F_BIAS G_COUNTERS_I2F_BIAS /* f64 4503601774854144.0 (2^52 + 2^31) */

/** 801BA9D8 PSO3_Object_InitCountersFromInts (34 instructions). Stores two int arguments as floats at +0x2FC/+0x300 and initialises the counter at +0x40. */
void port_Object_InitCountersFromInts(CPUState* ctx) {
    const u32 self = ctx->gpr[3], first = ctx->gpr[4], second = ctx->gpr[5], counter_limit = ctx->gpr[6];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* convert both integers to floats (int -> double trick) and store them as width/height */
    g_w32(ctx, sp + STK_I2F_LO, first ^ I2F_SIGN_FLIP);
    set_fpr(ctx, 2, read_f64(ctx, COUNTERS_I2F_BIAS /* lis -0x7fbf; addi 0x3510 */));
    g_w32(ctx, sp + STK_I2F_HI, I2F_EXPONENT_HI);
    const u32 sc = (u32)(s32)(s16)counter_limit;
    set_fpr(ctx, 0, read_f64(ctx, sp + STK_I2F_HI));
    ctx->gpr[31] = self;
    set_fpr(ctx, 1, (float)(ctx->fpr[0] - ctx->fpr[2]));
    g_w32(ctx, sp + STK_I2F2_LO, second ^ I2F_SIGN_FLIP);
    g_w32(ctx, sp + STK_I2F2_HI, I2F_EXPONENT_HI);
    set_fpr(ctx, 0, read_f64(ctx, sp + STK_I2F2_HI));
    write_f32(ctx, self + AEOBJ_WIDTH_F32, ctx->fpr[1]);
    set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[2]));
    write_f32(ctx, self + AEOBJ_HEIGHT_F32, ctx->fpr[0]);
    /* counter limit from the sign-extended third argument */
    guest_call(ctx, PSO3_Counter_InitThree, self + AEOBJ_COUNTER, sc, sc, 0);
    guest_call(ctx, PSO3_Counter_SetBitA, self + AEOBJ_COUNTER, 0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

#define GMSELECT_VTABLE G_GMSELECT_VTABLE
enum {
    GMSELECT_UI = 0x20,       /* UI object marked for delete */
    GMSELECT_FIELD_4C = 0x4C  /* cleared */
};

/** 801BB584 PSO3_TGameModeSelect_Dtor (35 instructions). Deletes the UI object and layers, stops audio, releases the base object, optionally frees self. */
void port_TGameModeSelect_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    /* only a live object is torn down */
    if (self != 0) {
        /* restore this class' vtable before the teardown */
        g_w32(ctx, self + OBJ_VTABLE, GMSELECT_VTABLE); /* lis -0x7fb9; addi -0x6324 */
        g_w32(ctx, G_TITLE_INSTANCE, 0);
        /* delete the UI object and the layers, reset the camera and stop all audio */
        const u32 ui = g_u32(ctx, self + GMSELECT_UI);
        if (ui != 0) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ui);
        guest_call(ctx, PSO3_TGameModeSelect_DeleteLayers, self);
        guest_call(ctx, PSO3_TCameraCtrl_SetViewParams_Thunk);
        guest_call(ctx, PSO3_Adx_StopAll);
        g_w32(ctx, self + GMSELECT_FIELD_4C, 0);
        /* base destructor, then free self when flagged */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define ANONVT_VTABLE G_ANONVT_VTABLE
enum {
    ANONVT_SLOT_COUNT = 0xC,       /* player slots 0..11 */
    ANONVT_NO_PLAYER_U16 = 0xFFFF  /* "no player" value of the NPC player u16 */
};

/** 801CCABC PSO3_TAnonVt1846b020_Dtor (60 instructions). Deletes certain player objects in slots 0..11 (type 6, or state 3 with player u16 0xFFFF), then TObject_Dtor and frees this when flagged. */
void port_TAnonVt1846b020_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self; ctx->gpr[29] = flags;
    /* only a live object is torn down */
    if (self) {
        /* restore this class' vtable before the teardown */
        g_w32(ctx, self + OBJ_VTABLE, ANONVT_VTABLE /* lis -0x7fb9; addi -0x4fe0 */);
        /* delete the players of type 6, and the state-3 players without a player id */
        for (u32 slot = 0; (s32)slot < ANONVT_SLOT_COUNT; slot++) {
            ctx->gpr[31] = slot;
            const u32 p = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, slot);
            ctx->gpr[30] = p;
            if (!p) continue;
            if (guest_call(ctx, PSO3_Object_Check324Is6, p) != 0) {
                q76_g4_vdtor(ctx, p);
            } else if (guest_call(ctx, PSO3_TObjPlayer_IsState324Eq3, p) != 0) {
                const u32 v = guest_call(ctx, PSO3_TNpcPlayer_GetPlayerU16_678, p);
                if ((v & ANONVT_NO_PLAYER_U16) == ANONVT_NO_PLAYER_U16) q76_g4_vdtor(ctx, p);
            }
        }
        ctx->gpr[31] = ANONVT_SLOT_COUNT;
        /* base destructor, then free self when flagged */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

#define JUKEBOX_NEAR_F32 (GUEST_R2 - 0x2C28) /* f32 100.0: near-player range */

/** 8030E098 PSO3_TObjJukeBox_CheckActivate (42 instructions). Returns 1 when the local player is near, pressed the button, and is not flagged / CFC-null. */
void port_TObjJukeBox_CheckActivate(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 result;
    /* f1 = range for the "local player near" test */
    set_fpr(ctx, 1, g_f32(ctx, JUKEBOX_NEAR_F32));
    if (guest_call(ctx, PSO3_TObjJukeBox_IsLocalPlayerNear) != 1) {
        result = 0;
    /* the action button must be pressed */
    } else if (guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_STATE /* lis -0x7fb6; addi 0x2918; addi 0x20 */, 4) == 0) {
        result = 0;
    } else {
        /* a flagged player (0x334 bit 0x100) cannot activate; with a player the CFC must be non-null */
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, G_GAME_HUD_SEAT));
        ctx->gpr[31] = player;
        if (player != 0 && guest_call(ctx, PSO3_TObj_HasFlag334_100, player) != 0) {
            result = 0;
        } else if (player != 0) {
            result = guest_call(ctx, PSO3_TObjPlayer_IsCFCNull_80032164, player) != 0 ? 1 : 0;
        } else {
            result = 1;
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {
    JUKEBOX_WINDOW_C0 = 0xC0,
    JUKEBOX_WINDOW_C4 = 0xC4,
    JUKEBOX_WINDOW_C8 = 0xC8
};

/** 8030E38C PSO3_TObjJukeBox_Dtor (46 instructions). Destructor: releases the player, closes up to three windows, unregisters and destroys the base, frees when flagged. */
void port_TObjJukeBox_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    /* only a live object is torn down */
    if (self != 0) {
        /* restore this class' vtable before the teardown */
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjJukeBox);
        guest_call(ctx, PSO3_TObjJukeBox_ReleasePlayer, self);
        /* close the windows that are open, last to first */
        u32 win = g_u32(ctx, self + JUKEBOX_WINDOW_C8);
        if (win != 0) { guest_call(ctx, PSO3_Window_Close, win); g_w32(ctx, self + JUKEBOX_WINDOW_C8, 0); }
        win = g_u32(ctx, self + JUKEBOX_WINDOW_C4);
        if (win != 0) { guest_call(ctx, PSO3_Window_Close, win); g_w32(ctx, self + JUKEBOX_WINDOW_C4, 0); }
        win = g_u32(ctx, self + JUKEBOX_WINDOW_C0);
        if (win != 0) { guest_call(ctx, PSO3_Window_Close, win); g_w32(ctx, self + JUKEBOX_WINDOW_C0, 0); }
        /* unregister, free the buffers, base destructor, then free self when flagged */
        guest_call(ctx, PSO3_TObjFieldBase_Unregister, self);
        guest_call(ctx, PSO3_TObj_FreeBuffers9C, self);
        guest_call(ctx, PSO3_TObjFieldBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define JUKEBOX_VOLUMES G_JUKEBOX_VOLUMES
#define G_JUKEBOX_BIN SMALL_DATA(-0x3A88) /* global: model bin */
enum {
    JUKEBOX_VTBL_INIT_SLOT = 0x1C,  /* vtable +0x1C (slot 7), called as (self, arg5) */
    JUKEBOX_CLEAR_FIRST = 0xAC,
    JUKEBOX_CLEAR_LAST = 0xC8,
    JUKEBOX_MODEL_AUX = 0x24,
    JUKEBOX_MODEL_ENTRY = 0x34
};

/** 8030E444 PSO3_TObjJukeBox_Ctor (49 instructions). Base-constructs, sets vtable, calls vtable slot 7, clears +0xAC..+0xC8, allocates volumes, registers, fetches model entries. */
void port_TObjJukeBox_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    /* base constructor, vtable, class pointer */
    guest_call(ctx, PSO3_TObjFieldBase_Ctor, self, arg4, arg5);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjJukeBox);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_PTR_TOBJJUKEBOX));
    {
        /* virtual init call (slot 7) */
        const u32 vt = g_u32(ctx, self + OBJ_VTABLE);
        const u32 method = g_u32(ctx, vt + JUKEBOX_VTBL_INIT_SLOT);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, self, arg5);
    }
    /* clear the fields +0xAC..+0xC8 */
    for (u32 off = JUKEBOX_CLEAR_FIRST; off <= JUKEBOX_CLEAR_LAST; off += 4) g_w32(ctx, self + off, 0);
    /* allocate the volumes and register the object */
    guest_call(ctx, PSO3_TObjFieldBase_AllocVolumes, self, JUKEBOX_VOLUMES /* lis -0x7fb7; addi -0x5fb8 */, 1);
    guest_call(ctx, PSO3_TObjFieldBase_AssignIdAndRegister, self);
    /* fetch the model entries */
    g_w32(ctx, self + JUKEBOX_MODEL_ENTRY, guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, G_JUKEBOX_BIN), 0));
    g_w32(ctx, self + JUKEBOX_MODEL_AUX, guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, G_JUKEBOX_BIN), 0));
    /* ask for the battle turn seed */
    guest_call(ctx, PSO3_Battle_RequestTurnSeed);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}
