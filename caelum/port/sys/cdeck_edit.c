/* Batch78 readable ports: the online_menus queue leftovers (deck edit, card info panels, keyboard layouts, regen, records) (pso_ep3_ports_batch78.md). */
#include "port.h"
#include "layout.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* A layout element sits AE_ELEM bytes into an Ae layer. */
enum { AE_ELEM = 0x1C };

/* helper from draft 3 */
static u32 q78_g3_elem(u32 obj) { return obj ? obj + AE_ELEM : obj; }

/* helper from draft 4 */
static void q78_g4_putb(CPUState* ctx, u32 out, u32 base, u32 key) { g_w16(ctx, out, g_u8(ctx, base + (key & 0xFF))); }
static void q78_g4_putw(CPUState* ctx, u32 out, u32 base, u32 key) { g_w16(ctx, out, g_u16(ctx, base + ((key << 1) & 0x1FE))); }

/* Text entry widget fields used by the tail below. */
enum {
    KBDW_FLAGS = 0x64,     /* bit 1 shift lock, 4 alt table, 8 alt table 2, 0x10 ..., 0x80 shifted; see the code */
    KBDW_STATE = 0x74,     /* -> the state object whose flags are at KBDOBJ_FLAGS */
    KBDOBJ_FLAGS = 0xB8,   /* state object: 1 layout path B, 2 word mode, 4 alt, 8 hiragana->katakana */
    OBJ_VTABLE = 0x18      /* any object: the vtable pointer */
};

/* 80166000 tail: r3 = flags(+0x74)->+0xB8 bit0 ? (self[0x64] bit7 ? 2 : 0) : 1 */
static void q78_g4_kbd_tail(CPUState* ctx, u32 self) {
    u32 obj = g_u32(ctx, self + KBDW_STATE);
    if (g_u32(ctx, obj + KBDOBJ_FLAGS) & 1) {
        u32 bit = (g_u32(ctx, self + KBDW_FLAGS) >> 7) & 1;
        ctx->gpr[3] = bit ? 2u : 0u;
    } else {
        ctx->gpr[3] = 1;
    }
}

/* helper from draft 4 */
static void q78_g4_del_field(CPUState* ctx, u32 self, u32 off) {
    u32 p = g_u32(ctx, self + off);
    ctx->gpr[3] = p;
    if (p != 0) {
        u32 vt = g_u32(ctx, p + OBJ_VTABLE);
        u32 method = g_u32(ctx, vt + 8);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, p, 1);
        g_w32(ctx, self + off, 0);
    }
}

/* Word-filter buffer inside the game data object. */
enum {
    GAMEDATA_WORD_BUF = 0xFF0,    /* the filtered text is copied here */
    WORD_BUF_COPY_LEN = 0xAB      /* bytes copied; byte +0xAB is then set to 0 */
};

/** 8001A860 PSO3_StrBuf_FilterAndGet (36 instructions). Masks bad words in the string, copies it into the game data buffer and updates the auto-reply flag (enabled when the auto-reply text is non-empty). */
void port_StrBuf_FilterAndGet(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* r30 keeps the input string; r31 gets the destination buffer below */
    ctx->gpr[30] = self;
    /* the game data object comes back from a call with the argument 0xFFFF (lis 1; addi -1) */
    const u32 gameData = guest_call(ctx, PSO3_GetCurrentGameData, 0xFFFFu);             /* lis r4,1; addi r3,r4,-1 */
    const u32 buf = gameData + GAMEDATA_WORD_BUF;
    ctx->gpr[31] = buf;
    /* get the data pointer of the game data object (the word-filter dictionary base) */
    const u32 base1 = guest_call(ctx, PSO3_StrBuf_GetBase, gameData);
    /* mask the bad words in the input string */
    const u32 masked = guest_call(ctx, PSO3_WordFilter_MaskBadWords, self, base1);
    /* get the data pointer of the masked string */
    const u32 base2 = guest_call(ctx, PSO3_StrBuf_GetBase, masked);
    /* copy the masked text into the game data buffer and terminate it */
    guest_call(ctx, SDK_strncpy, buf, base2, WORD_BUF_COPY_LEN);
    g_w8(ctx, buf + WORD_BUF_COPY_LEN, 0);
    /* set bit 2 of a small-data flag word (the chat text changed) */
    g_w32(ctx, G_AUTOREPLY_FLAGS, g_u32(ctx, G_AUTOREPLY_FLAGS) | 4);
    /* the auto-reply is enabled exactly when it has a text */
    if (guest_call(ctx, PSO3_AutoReply_GetText_Thunk) != 0) guest_call(ctx, PSO3_AutoReply_IsEnabled_Thunk, 1);
    else guest_call(ctx, PSO3_AutoReply_IsEnabled_Thunk, 0);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Camera control state block at 0x804965A8 (CAMCTRL_STATE). */
#define CAMCTRL_STATE G_CAM_MODE_BLOCK
enum {
    CAMST_FLAGS = 8,                 /* the state flags word */
    CAMST_FLAG_MODE_CHANGE = 4,      /* a mode change is pending */
    CAMST_FLAG_COMMITTED = 0x20,     /* set once the change has been applied */
    CAMMODE_TARGETED = 5,            /* the mode that points the camera at a target object */
    CAMOBJ_TARGET = 0x54,            /* camera object: the target to look at */
    CAMTBL_OBJ = 0x14,               /* camera object table: the camera object of mode 5 */
    CAM_PLAYER_SLOTS = 4
};

/** 8001F52C PSO3_TCameraCtrl_CommitModeChange (53 instructions). Clears the pending mode-change flag, sets the camera target for mode 5, then re-attaches camera targets of the player(s). Always returns 0. */
void port_TCameraCtrl_CommitModeChange(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 st = CAMCTRL_STATE;
    ctx->gpr[31] = st;
    /* a pending mode change: apply it once */
    u32 flags = g_u32(ctx, st + CAMST_FLAGS);
    ctx->gpr[3] = flags;
    if (flags & CAMST_FLAG_MODE_CHANGE) {
        g_w32(ctx, st + CAMST_FLAGS, flags & ~(u32)CAMST_FLAG_MODE_CHANGE);
        /* in the targeted mode the camera object takes the target from a small-data global */
        const u32 mode = guest_call(ctx, PSO3_TCameraCtrl_GetCurrentMode, flags);
        if ((mode & 0xFFFFu) == CAMMODE_TARGETED) {
            const u32 obj = g_u32(ctx, G_CAM_OBJ_TABLE + CAMTBL_OBJ);
            ctx->gpr[3] = obj;
            if (obj != 0) {
                const u32 v = g_u32(ctx, G_CAMERA_TARGETED_TARGET);
                if (v != 0) g_w32(ctx, obj + CAMOBJ_TARGET, v);
            }
        }
        g_w32(ctx, st + CAMST_FLAGS, g_u32(ctx, st + CAMST_FLAGS) | CAMST_FLAG_COMMITTED);
    }
    /* re-attach the camera targets: every player in split screen, else only the local seat */
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) {
        for (s32 i = 0; i < CAM_PLAYER_SLOTS; i++) {
            ctx->gpr[31] = (u32)i;
            const u32 p = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, (u32)i);
            if (p != 0) guest_call(ctx, PSO3_TObjPlayer_AttachCameraTargets, p, 0);
        }
    } else {
        const u32 p = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, G_GAME_HUD_SEAT));
        if (p != 0) guest_call(ctx, PSO3_TObjPlayer_AttachCameraTargets, p, 0);
    }
    ctx->gpr[3] = 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum { NPCTALK_OBJ_SIZE = 0x38 };   /* bytes allocated for the talk camera object */

/** 80021A14 PSO3_NpcTalk_New (26 instructions). Allocates and creates the NPC talk camera object unless split screen is active (then returns 0). */
void port_NpcTalk_New(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    /* no NPC talk camera in split screen (returns 0) */
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) {
        ctx->gpr[3] = 0;
    } else {
        /* the local seat is the camera owner */
        const u32 cam = g_u32(ctx, G_GAME_HUD_SEAT);
        ctx->gpr[31] = cam;
        /* allocate the object and construct it with the seat, the caller and the game object root */
        u32 res = guest_call(ctx, PSO3_Heap_Alloc_80134514, NPCTALK_OBJ_SIZE);
        if (res != 0) {
            const u32 r6 = g_u32(ctx, G_GAME_OBJ_ROOT_C);
            res = guest_call(ctx, PSO3_CameraCtrl_CreateWithLight, res, cam, self, r6);
        }
        ctx->gpr[3] = res;
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* String table (pointer in small data -0x56C0): 4 slots, each holds a string buffer and a tag. */
enum {
    STRTBL_SLOT_COUNT = 4,
    STRTBL_TAG = 0x1C,         /* per slot (stride 4): u32 tag */
    STRTBL_STR = 0x2C,         /* per slot (stride 4): -> the string buffer */
    STRTBL_TAG_COPIED = 0x78,  /* tag value after a copy */
    STRTBL_COPY_MAX = 0x100    /* max bytes copied */
};

/** 800B3158 PSO3_Str_CopyN3 (24 instructions). Copies a string into table slot (index < 4) and stores 0x78 in its tag. */
void port_Str_CopyN3(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 table = g_u32(ctx, G_STR_SLOT_TABLE);
    ctx->gpr[6] = table;
    if (table != 0 && (self & 0xFFFFu) < STRTBL_SLOT_COUNT) {
        /* slot byte offset = index * 4 (kept in r31) */
        const u32 off = (self << 2) & 0x0003FFFCu;
        ctx->gpr[31] = off;
        /* copy the string into the slot buffer, then tag the slot (r3 = the slot address) */
        guest_call(ctx, SDK_strncpy, g_u32(ctx, table + off + STRTBL_STR), arg4, STRTBL_COPY_MAX);
        const u32 base = g_u32(ctx, G_STR_SLOT_TABLE);
        ctx->gpr[3] = base + off;
        g_w32(ctx, base + off + STRTBL_TAG, STRTBL_TAG_COPIED);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TObjCardCityDoor fields. */
enum {
    DOOR_VTABLE = 0x18,        /* the object's vtable */
    DOOR_OWNER = 0xA4,         /* the object whose flags bit 0 is set when the door has closed */
    DOOR_STATE = 0xAC,         /* 1 while opening, 0 once closed */
    DOOR_POSITION = 0xB4,      /* f32: how far the door is open */
    DOOR_STEP_INFO = 0xB8,     /* -> record: +0 f32 closing step, +4 f32 argument of the vtable test */
    DOOR_VT_TEST = 0x38,       /* vtable slot: test (the f1 value is passed in) */
    DOOR_VT_OPEN = 0x50,       /* vtable slot: open */
    OWNER_FLAGS = 0x18         /* the owner's flags word */
};

/** 800B9314 PSO3_TObjCardCityDoor_StateClosing (43 instructions). Slides the door closed by the step at obj->0xB8; opens via vtable 0x50 when the vtable 0x38 test passes, sets the done flag when finished. */
void port_TObjCardCityDoor_StateClosing(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    u32 r4 = g_u32(ctx, self + DOOR_STEP_INFO);
    u32 method = g_u32(ctx, g_u32(ctx, self + DOOR_VTABLE) + DOOR_VT_TEST);
    set_fpr(ctx, 1, g_f32(ctx, r4 + 4));
    ctx->gpr[12] = method; ctx->ctr = method;
    if (guest_call(ctx, method, self, r4) != 0) {
        g_w32(ctx, self + DOOR_STATE, 1);
        method = g_u32(ctx, g_u32(ctx, self + DOOR_VTABLE) + DOOR_VT_OPEN);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self);
    } else {
        const u32 p = g_u32(ctx, self + DOOR_STEP_INFO);
        ctx->gpr[3] = p;
        const float f2 = g_f32(ctx, self + DOOR_POSITION);
        float f1 = g_f32(ctx, p);
        const float f0 = g_f32(ctx, GUEST_R2 - 0x6B9C);        /* f32 0.0: the closed position */
        set_fpr(ctx, 2, f2); set_fpr(ctx, 1, f1); set_fpr(ctx, 0, f0);
        f1 = (float)(f2 - f1);
        set_fpr(ctx, 1, f1);
        write_f32(ctx, self + DOOR_POSITION, f1);
        f1 = g_f32(ctx, self + DOOR_POSITION);
        set_fpr(ctx, 1, f1);
        if (f1 < f0 || f1 == f0) {                       /* fcmpo + cror eq = lt|eq */
            write_f32(ctx, self + DOOR_POSITION, f0);
            g_w32(ctx, self + DOOR_STATE, 0);
            const u32 q = g_u32(ctx, self + DOOR_OWNER);
            ctx->gpr[3] = q;
            g_w32(ctx, q + OWNER_FLAGS, g_u32(ctx, q + OWNER_FLAGS) | 1);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800CB5A4 PSO3_TObjPlayer_TickRegenCounter (24 instructions). Increments the regen counter, wraps to 0 at the interval and returns 1 on wrap. */
void port_TObjPlayer_TickRegenCounter(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    /* r29 = player, r30 = wrapped result (0), r31 = new counter */
    ctx->gpr[29] = self;
    ctx->gpr[30] = 0;
    /* next counter value = current + 1 */
    u32 counter = guest_call(ctx, PSO3_TObjPlayer_GetRegenCounter, self);
    ctx->gpr[4] = counter;
    ctx->gpr[31] = counter + 1;
    /* regen interval for this player (depends on its level) */
    u32 interval = guest_call(ctx, PSO3_TObjPlayer_GetRegenInterval, self, counter);
    /* reached the interval: wrap to 0 and report a tick */
    if ((s32)ctx->gpr[31] >= (s32)interval) {
        ctx->gpr[31] = 0;
        ctx->gpr[30] = 1;
    }
    /* store the counter; return 1 on wrap, else 0 */
    guest_call(ctx, PSO3_TObjPlayer_SetRegenCounter, self, ctx->gpr[31]);
    ctx->gpr[3] = ctx->gpr[30];
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TObjPlayer regen-interval constants (doubles in the constant pool). */
#define REGEN_SCALE_FLAGGED G_REGEN_SCALE_FLAGGED   /* f64 0.8 */
#define REGEN_SCALE_PLAIN G_REGEN_SCALE_PLAIN     /* f64 0.55 */
enum { PLAYER_VTABLE = 0x18, PLAYER_VT_GET_LEVEL = 0x40, REGEN_LEVEL_MAX = 0x63, REGEN_BASE_FLAGGED = 0x5A, REGEN_BASE_PLAIN = 0x3C };

/** 800CB614 PSO3_TObjPlayer_GetRegenInterval (53 instructions). Asks the object for a value (vtable +0x40), clamps it to 0x63, scales it by one of two constants and returns 0x5A (flag set) or 0x3C minus the truncated result. */
void port_TObjPlayer_GetRegenInterval(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = self;
    const u32 method = g_u32(ctx, g_u32(ctx, self + PLAYER_VTABLE) + PLAYER_VT_GET_LEVEL);
    ctx->gpr[12] = method; ctx->ctr = method;
    u32 value = guest_call(ctx, method, self);
    ctx->gpr[31] = value;
    if ((s32)value > REGEN_LEVEL_MAX) { value = REGEN_LEVEL_MAX; ctx->gpr[31] = value; }
    const u32 flag = guest_call(ctx, PSO3_TObjPlayer_TestFlag890Bit3, self);
    const u32 biased = value ^ 0x80000000u;           /* xoris r3, r31, 0x8000 */
    u32 result;
    if (flag) {
        g_w32(ctx, sp + 0x0C, biased);
        g_w32(ctx, sp + 0x08, 0x43300000u);
        ctx->fpr[2] = read_f64(ctx, G_GAME_MAGIC_S32_H /* lis -0x7fc1; addi -0x2b60 */);
        ctx->fpr[0] = read_f64(ctx, REGEN_SCALE_FLAGGED /* lis -0x7fc1; addi -0x2b70 */);
        ctx->fpr[1] = read_f64(ctx, sp + 8);
        ctx->fpr[1] = ctx->fpr[1] - ctx->fpr[2];
        ctx->fpr[0] = ctx->fpr[1] * ctx->fpr[0];
        u64 converted;
        if (ppc_fctiw(ctx, ctx->fpr[0], true, &converted)) {
            union {u64 u; double d;} v = {converted}; ctx->fpr[0] = v.d;
        }
        union {double d; u64 u;} bits = {ctx->fpr[0]};
        g_w32(ctx, sp + 0x10, (u32)(bits.u >> 32)); g_w32(ctx, sp + 0x14, (u32)bits.u);
        ctx->gpr[31] = g_u32(ctx, sp + 0x14);
        result = REGEN_BASE_FLAGGED - ctx->gpr[31];                 /* subfic r3, r31, 0x5a */
    } else {
        g_w32(ctx, sp + 0x14, biased);
        g_w32(ctx, sp + 0x10, 0x43300000u);
        ctx->fpr[2] = read_f64(ctx, G_GAME_MAGIC_S32_H /* lis -0x7fc1; addi -0x2b60 */);
        ctx->fpr[0] = read_f64(ctx, REGEN_SCALE_PLAIN /* lis -0x7fc1; addi -0x2b68 */);
        ctx->fpr[1] = read_f64(ctx, sp + 0x10);
        ctx->fpr[1] = ctx->fpr[1] - ctx->fpr[2];
        ctx->fpr[0] = ctx->fpr[1] * ctx->fpr[0];
        u64 converted;
        if (ppc_fctiw(ctx, ctx->fpr[0], true, &converted)) {
            union {u64 u; double d;} v = {converted}; ctx->fpr[0] = v.d;
        }
        union {double d; u64 u;} bits = {ctx->fpr[0]};
        g_w32(ctx, sp + 0x08, (u32)(bits.u >> 32)); g_w32(ctx, sp + 0x0C, (u32)bits.u);
        ctx->gpr[31] = g_u32(ctx, sp + 0x0C);
        result = REGEN_BASE_PLAIN - ctx->gpr[31];                 /* subfic r3, r31, 0x3c */
    }
    ctx->gpr[3] = result;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TObjAreaWarp fields. */
enum {
    AREAWARP_FLAGS8 = 0x550,         /* block cleared by ClearFlags8 */
    AREAWARP_FLAGS8_VALUE = 0x406,   /* argument given to ClearFlags8 */
    AREAWARP_FLAGS334_OR = 0x100     /* bits ORed into the flags at +0x334 */
};

/** 800D25C0 PSO3_TObjAreaWarp_ClearAndOrFlags (30 instructions). Clears flags, resets object slots 0..3, ORs 0x100 into flags 334, sets the battle active bit. */
void port_TObjAreaWarp_ClearAndOrFlags(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* clear the flags block */
    guest_call(ctx, PSO3_TObjAreaWarp_ClearFlags8, self + AREAWARP_FLAGS8, AREAWARP_FLAGS8_VALUE);
    /* reset the four object slots (0..3) */
    guest_call(ctx, PSO3_Object_ResetAt340, self, 0);
    guest_call(ctx, PSO3_Object_ResetAt340, self, 1);
    guest_call(ctx, PSO3_Object_ResetAt340, self, 2);
    guest_call(ctx, PSO3_Object_ResetAt340, self, 3);
    /* OR the flag bit into flags 334 */
    guest_call(ctx, PSO3_TObjPlayer_OrFlags334, self, AREAWARP_FLAGS334_OR);
    /* mark the battle active for the local seat */
    guest_call(ctx, PSO3_Battle_SetActiveBit, g_u32(ctx, G_GAME_HUD_SEAT));
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Player action state. */
enum {
    PLAYER_ACT_BITS = 0x5EC,             /* u32 action bits */
    PLAYER_ACT_FLAG_WALK = 4,            /* walking */
    PLAYER_ACT_STOP = 1                  /* DoAction argument: stop */
};
#define PLAYER_VOLUME_FLAGS 0x01C00000u  /* flags cleared by ClearVolumeFlags */

/** 800E8A30 PSO3_PlayerAct_Walk_ForceStop (26 instructions). If flag 4 is set in the bits at +0x5EC: clear it, clear volume flags and run action 1. */
void port_PlayerAct_Walk_ForceStop(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* only when the walk flag is set: clear it, clear the volume flags and run action 1; otherwise return 0 */
    if (guest_call(ctx, PSO3_Bits32_Test_8001968C, self + PLAYER_ACT_BITS, PLAYER_ACT_FLAG_WALK) != 0) {
        guest_call(ctx, PSO3_Flags_AndNot_8001967C, self + PLAYER_ACT_BITS, PLAYER_ACT_FLAG_WALK);
        guest_call(ctx, PSO3_TObjFieldBase_ClearVolumeFlags, self, 0, PLAYER_VOLUME_FLAGS);
        guest_call(ctx, PSO3_TObjPlayer_DoAction, self, PLAYER_ACT_STOP, 0);
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Byte-swap records: byte +1 is the entry count, the entries start at +4. */
enum {
    SWAPREC_COUNT = 1,
    SWAPREC_ENTRIES = 4,
    SWAP_ALT3_MAX_WORDS = 0x1E
};

/** 800F35D4 PSO3_ByteSwap16At2And32Alt3 (24 instructions). Byte-swaps the u16 at +2 (via 800EFF00), then up to min(byte at +1, 30) u32 words starting at +4. */
void port_ByteSwap16At2And32Alt3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self;
    /* swap the u16 at +2 */
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup, self);
    s32 i = 0;
    u32 off = 0;
    ctx->gpr[30] = 0; ctx->gpr[31] = 0;
    /* swap each u32 entry, at most min(count, 0x1E) */
    for (;;) {
        const s32 count = (s32)g_u8(ctx, self + SWAPREC_COUNT);
        if (i >= count) break;
        if (i < SWAP_ALT3_MAX_WORDS == 0) break;
        guest_call(ctx, PSO3_ByteSwap32InPlace, self + (off + SWAPREC_ENTRIES));
        i++; off += 4;
        ctx->gpr[30] = (u32)i; ctx->gpr[31] = off;
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum { SWAP_THUNK5_MAX_RECORDS = 0x20, SWAP_THUNK5_RECORD_SIZE = 0xD4 };

/** 800F42A0 PSO3_ByteSwap16At2_Thunk5 (24 instructions). Byte-swaps the header, then up to min(count, 32) records of 0xD4 bytes starting at +4. */
void port_ByteSwap16At2_Thunk5(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self;
    /* swap the header u16 at +2 */
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup, self);
    s32 i = 0;
    u32 off = 0;
    ctx->gpr[30] = 0;
    ctx->gpr[31] = 0;
    /* swap each 0xD4-byte record with the record swapper, at most 0x20 of them */
    while (i < (s32)g_u8(ctx, self + SWAPREC_COUNT) && i < SWAP_THUNK5_MAX_RECORDS) {
        guest_call(ctx, PSO3_ByteSwapU16At2U32At4And32Alt3, self + (off + SWAPREC_ENTRIES));
        i++;
        off += SWAP_THUNK5_RECORD_SIZE;
        ctx->gpr[30] = (u32)i;
        ctx->gpr[31] = off;
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* Record copied by Rec8_Copy_b_Thunk15. */
enum {
    REC15_TAIL_A = 0x64, REC15_TAIL_B = 0x68, REC15_TAIL_C = 0x6C,   /* three loose words */
    REC15_SUBRECORD = 0x70                                           /* sub-record copied by Rec8_Copy_b_Thunk7 */
};

/** 800F43DC PSO3_Rec8_Copy_b_Thunk15 (49 instructions). Copies the first 0x70 bytes of a record (word-wise) and then calls the sub-record copy at +0x70; returns self. */
void port_Rec8_Copy_b_Thunk15(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* words +0..+0x10 */
    g_w32(ctx, self + 0, g_u32(ctx, src + 0));
    g_w32(ctx, self + 4, g_u32(ctx, src + 4));
    g_w32(ctx, self + 8, g_u32(ctx, src + 8));
    g_w32(ctx, self + 0xC, g_u32(ctx, src + 0xC));
    g_w32(ctx, self + 0x10, g_u32(ctx, src + 0x10));
    /* words +0x14..+0x2F (four pairs, copied the way the compiler unrolled them) */
    u32 p = src + 0x10, q = self + 0x10;
    for (int i = 0; i < 4; i++) {
        u32 a = g_u32(ctx, p + 4);
        p += 8;
        u32 b = g_u32(ctx, p);
        g_w32(ctx, q + 4, a);
        q += 8;
        g_w32(ctx, q, b);
    }
    /* words +0x34..+0x63 (six pairs) */
    p = src + 0x30; q = self + 0x30;
    for (int i = 0; i < 6; i++) {
        u32 a = g_u32(ctx, p + 4);
        p += 8;
        u32 b = g_u32(ctx, p);
        g_w32(ctx, q + 4, a);
        q += 8;
        g_w32(ctx, q, b);
    }
    /* the three words +0x64..+0x6F */
    const u32 w64 = g_u32(ctx, src + REC15_TAIL_A), w68 = g_u32(ctx, src + REC15_TAIL_B), w6c = g_u32(ctx, src + REC15_TAIL_C);
    g_w32(ctx, self + REC15_TAIL_A, w64);
    g_w32(ctx, self + REC15_TAIL_B, w68);
    g_w32(ctx, self + REC15_TAIL_C, w6c);
    /* copy the sub-record; the extra arguments are left in registers as the original does */
    guest_call(ctx, PSO3_Rec8_Copy_b_Thunk7, self + REC15_SUBRECORD, src + REC15_SUBRECORD, w64, g_u32(ctx, src + 0xC), src);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum { REC7_BLOCK = 0x40 };   /* eight 8-byte records at +0 end here; the word block starts here */

/** 800F44A0 PSO3_Rec8_Copy_b_Thunk7 (40 instructions). Copies eight 8-byte records through 0x80093E80, then the 0x24 bytes at +0x40..+0x63 word by word; returns self. */
void port_Rec8_Copy_b_Thunk7(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[27] = self;
    ctx->gpr[28] = src;
    ctx->gpr[30] = self;
    ctx->gpr[31] = self + REC7_BLOCK;
    ctx->gpr[29] = src;
    /* copy the eight 8-byte records (+0..+0x3F) with Rec8_Copy_b */
    do {
        guest_call(ctx, PSO3_Rec8_Copy_b, ctx->gpr[30], ctx->gpr[29]);
        ctx->gpr[30] += 8; ctx->gpr[29] += 8;
    } while (ctx->gpr[30] < ctx->gpr[31]);
    /* copy the word at +0x40, then the remaining words in pairs up to +0x63 */
    g_w32(ctx, self + REC7_BLOCK, g_u32(ctx, src + REC7_BLOCK));
    for (u32 off = 0x44; off <= 0x5C; off += 8) {
        const u32 first = g_u32(ctx, src + off);
        const u32 second = g_u32(ctx, src + off + 4);
        g_w32(ctx, self + off, first);
        g_w32(ctx, self + off + 4, second);
    }
    ctx->gpr[3] = self;
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum { SWAP_THUNK4_MAX_ENTRIES = 0x38, SWAP_THUNK4_ENTRY_SIZE = 0x20 };

/** 800F470C PSO3_ByteSwap16At2_Thunk4 (24 instructions). Swaps the header, then up to min(count byte at +1, 0x38) 0x20-byte entries at +4 through 0x800F476C. */
void port_ByteSwap16At2_Thunk4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    /* swap the header u16 at +2 */
    guest_call(ctx, PSO3_ByteSwap16AtPlus2_Dup, self);
    ctx->gpr[30] = 0;
    ctx->gpr[31] = 0;
    /* swap each 0x20-byte entry, at most min(count, 0x38) */
    for (;;) {
        const s32 count = (s32)g_u8(ctx, self + SWAPREC_COUNT);
        if (!((s32)ctx->gpr[30] < count)) break;
        if (!((s32)ctx->gpr[30] < SWAP_THUNK4_MAX_ENTRIES)) break;
        guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk17, self + (ctx->gpr[31] + SWAPREC_ENTRIES));
        ctx->gpr[30] += 1; ctx->gpr[31] += SWAP_THUNK4_ENTRY_SIZE;
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum { REC2_SUBRECORD_B = 0x60 };   /* second sub-record, copied by Rec8_Copy_b_Thunk7 */

/** 800F6C54 PSO3_Rec8_Copy_b_Thunk2 (39 instructions). Copies a record (word, sub-record, header words and a 0x48 byte block) and returns self. */
void port_Rec8_Copy_b_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = src;
    /* word +0, then the sub-record at +4 */
    g_w32(ctx, self, g_u32(ctx, src));
    guest_call(ctx, PSO3_Rec8_Copy_b, self + 4, src + 4);
    /* words +0xC..+0x17 */
    g_w32(ctx, self + 0x0C, g_u32(ctx, src + 0x0C));
    const u32 w10 = g_u32(ctx, src + 0x10);
    const u32 w14 = g_u32(ctx, src + 0x14);
    g_w32(ctx, self + 0x10, w10);
    g_w32(ctx, self + 0x14, w14);
    g_w32(ctx, self + 0x18, g_u32(ctx, src + 0x18));
    /* eight word pairs from +0x1C, then the last word */
    u32 s = src + 0x18, d = self + 0x18;
    for (int i = 0; i < 8; i++) {
        const u32 a = g_u32(ctx, s + 4);
        s += 8;
        const u32 b = g_u32(ctx, s);
        g_w32(ctx, d + 4, a);
        d += 8;
        g_w32(ctx, d, b);
    }
    g_w32(ctx, d + 4, g_u32(ctx, s + 4));
    /* second sub-record at +0x60 */
    guest_call(ctx, PSO3_Rec8_Copy_b_Thunk7, self + REC2_SUBRECORD_B, src + REC2_SUBRECORD_B);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Keyboard layout tables (one per layout kind 0..4, from Kbd_GetLayoutKind): a u8 table of 256 key -> character
 * (PLAIN, SHIFT, ALT = the flag 8 variant), or a u16 table of 256 words for layout 0 (WORD_*). */
#define KBD_L0_PLAIN G_KBD_L0_PLAIN
#define KBD_L0_SHIFT G_KBD_L0_SHIFT
#define KBD_L0_WORD_PLAIN G_KBD_L0_WORD_PLAIN
#define KBD_L0_WORD_SHIFT G_KBD_L0_WORD_SHIFT
#define KBD_L0_WORD_ALT G_KBD_L0_WORD_ALT
#define KBD_L1_PLAIN G_KBD_L1_PLAIN
#define KBD_L1_SHIFT G_KBD_L1_SHIFT
#define KBD_L2_PLAIN G_KBD_L2_PLAIN
#define KBD_L2_SHIFT G_KBD_L2_SHIFT
#define KBD_L2_ALT G_KBD_L2_ALT
#define KBD_L3_PLAIN G_KBD_L3_PLAIN
#define KBD_L3_SHIFT G_KBD_L3_SHIFT
#define KBD_L3_ALT G_KBD_L3_ALT
#define KBD_L4_PLAIN G_KBD_L4_PLAIN
#define KBD_L4_SHIFT G_KBD_L4_SHIFT
#define KBD_L4_ALT G_KBD_L4_ALT
/* Text entry widget fields (KBDW_FLAGS, KBDW_STATE, KBDOBJ_FLAGS are defined before q78_g4_kbd_tail). */
enum {
    KBDW_ID = 0x20         /* s16 passed to the game-data flag setters */
};

/** 80165DA4 PSO3_TTextEntryWidgetBase_UpdateKbdLayout (282 instructions). Translates a key code to a character via per-layout tables, writes it (16 bit) to *out and returns 1, or 2 / 0 depending on the shift flag. */
void port_TTextEntryWidgetBase_UpdateKbdLayout(CPUState* ctx) {
    const u32 self = ctx->gpr[3], key = ctx->gpr[4], out = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[28] = self;
    ctx->gpr[29] = key;
    ctx->gpr[30] = out;
    /* r31 = whether the shifted table applies (flag bits depend on the key class) */
    const u32 f64 = g_u32(ctx, self + KBDW_FLAGS);
    u32 r31;
    if (f64 & 1) {
        r31 = f64 & 0x20;
    } else {
        ctx->gpr[6] = f64;
        if (guest_call(ctx, PSO3_Key_Classify, self, key, out, f64) != 0) r31 = g_u32(ctx, self + KBDW_FLAGS) & 0x20;
        else r31 = g_u32(ctx, self + KBDW_FLAGS) & 0x80;
    }
    ctx->gpr[31] = r31;
    /* path B: the state object is in layout-0 mode with word input (flags bit 0) */
    int pathB = 0;
    {
        u32 obj = g_u32(ctx, self + KBDW_STATE);
        if (g_u32(ctx, obj + KBDOBJ_FLAGS) & 1) {
            u32 k = guest_call(ctx, PSO3_Kbd_GetLayoutKind_8008D108, G_KBD_STATE);
            if ((k & 0xFF) == 0) pathB = 1;
        }
    }
    /* path A: byte tables chosen by layout kind (0..4) */
    if (!pathB) {
        u32 k = guest_call(ctx, PSO3_Kbd_GetLayoutKind_8008D108, G_KBD_STATE) & 0xFF;
        switch (k) {
        case 0:
            if ((g_u32(ctx, self + KBDW_FLAGS) & 4) && g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) == 0) {
                q78_g4_putw(ctx, out, KBD_L0_WORD_ALT, key);
            } else if (r31 != 0) {
                q78_g4_putb(ctx, out, KBD_L0_SHIFT, key);
            } else {
                q78_g4_putb(ctx, out, KBD_L0_PLAIN, key);
            }
            break;
        case 2:
            if (g_u32(ctx, self + KBDW_FLAGS) & 8) q78_g4_putb(ctx, out, KBD_L2_ALT, key);
            else if (r31 != 0) q78_g4_putb(ctx, out, KBD_L2_SHIFT, key);
            else q78_g4_putb(ctx, out, KBD_L2_PLAIN, key);
            break;
        case 4:
            if (g_u32(ctx, self + KBDW_FLAGS) & 8) q78_g4_putb(ctx, out, KBD_L4_ALT, key);
            else if (r31 != 0) q78_g4_putb(ctx, out, KBD_L4_SHIFT, key);
            else q78_g4_putb(ctx, out, KBD_L4_PLAIN, key);
            break;
        case 3:
            if (g_u32(ctx, self + KBDW_FLAGS) & 8) q78_g4_putb(ctx, out, KBD_L3_ALT, key);
            else if (r31 != 0) q78_g4_putb(ctx, out, KBD_L3_SHIFT, key);
            else q78_g4_putb(ctx, out, KBD_L3_PLAIN, key);
            break;
        default: /* 1 and >= 5 */
            if (r31 != 0) q78_g4_putb(ctx, out, KBD_L1_SHIFT, key);
            else q78_g4_putb(ctx, out, KBD_L1_PLAIN, key);
            break;
        }
        /* r3 result: 1 / 0 / 2 as for a normal key (shift flag) */
        q78_g4_kbd_tail(ctx, self);
    } else {
        /* path B: use word tables when the state object has word mode */
        const u32 flags = g_u32(ctx, g_u32(ctx, self + KBDW_STATE) + KBDOBJ_FLAGS);
        if (flags & 2) {
            if (g_u32(ctx, self + KBDW_FLAGS) & 4) q78_g4_putw(ctx, out, KBD_L0_WORD_ALT, key);
            else if (r31 != 0) q78_g4_putw(ctx, out, KBD_L0_WORD_SHIFT, key);
            else q78_g4_putw(ctx, out, KBD_L0_WORD_PLAIN, key);
            ctx->gpr[3] = 1;
        } else if (flags & 4) {
            if (guest_call(ctx, PSO3_Key_Classify, self, key) != 0) {
                if (g_u32(ctx, self + KBDW_FLAGS) & 4) q78_g4_putw(ctx, out, KBD_L0_WORD_ALT, key);
                else if (r31 != 0) q78_g4_putb(ctx, out, KBD_L0_SHIFT, key);
                else q78_g4_putb(ctx, out, KBD_L0_PLAIN, key);
                ctx->gpr[3] = ((g_u32(ctx, self + KBDW_FLAGS) >> 7) & 1) ? 2u : 0u;
            } else {
                if (g_u32(ctx, self + KBDW_FLAGS) & 4) q78_g4_putw(ctx, out, KBD_L0_WORD_ALT, key);
                else if (r31 != 0) q78_g4_putw(ctx, out, KBD_L0_WORD_SHIFT, key);
                else q78_g4_putw(ctx, out, KBD_L0_WORD_PLAIN, key);
                ctx->gpr[3] = 1;
            }
        } else {
            /* no table: ask the keyboard for the shifted character; fold hiragana to katakana when requested */
            u32 ch = guest_call(ctx, PSO3_Keyboard_GetShiftChar, self, key);
            g_w16(ctx, out, ch & 0xFFFF);
            u32 fl2 = g_u32(ctx, g_u32(ctx, self + KBDW_STATE) + KBDOBJ_FLAGS);
            ctx->gpr[3] = 1;
            if (fl2 & 8) {
                u32 v = g_u16(ctx, out);
                ctx->gpr[3] = v;
                if (v < 0x829F) {
                    ctx->gpr[3] = 1;
                } else if (v > 0x82F1) {
                    ctx->gpr[3] = 1;
                } else {
                    if (v > 0x82DD) g_w16(ctx, out, v + 1);
                    u32 v2 = g_u16(ctx, out);
                    ctx->gpr[3] = 1;
                    g_w16(ctx, out, v2 + 0xA1);
                }
            }
        }
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* Deletes the object stored at self+off (virtual destructor slot 2 with flag 1) and clears the field; mirrors the original's r3 (the loaded pointer, or the callee result). */

/* Key handler table (0x8045B3A8): ptmf records of 12 bytes at +KBDH_LIVE (a live copy of the template at +KBDH_TEMPLATE). */
#define KBD_HANDLER_TABLE G_KBD_HANDLER_TABLE
enum {
    KBDH_TEMPLATE = 0x84,
    KBDH_LIVE = 0x1BC,
    KBDH_PTMF_SIZE = 12,
    KEYACT_LAST = 0x1F,        /* codes above this are not actions */
    KEYACT_MODE_A = 0x1A,      /* codes below this call a handler; this toggles flag 1 of the state object */
    KEYACT_MODE_B = 0x1B,      /* cycles the alt / shift mode */
    KEYACT_MODE_C = 0x1E       /* toggles flag 0x10 of the widget */
};

/** 80166490 PSO3_TTextEntryWidgetE_UpdateKbdLayout (404 instructions). First call copies a 0x138-byte table block (and leaves its words in stack temps); then maps the key through the layout-specific table and runs the key handler (ptmf), or toggles widget flags for keys 0x1A, 0x1B and 0x1E. */
void port_TTextEntryWidgetE_UpdateKbdLayout(CPUState* ctx) {
    const u32 self = ctx->gpr[3], key_in = ctx->gpr[4];
    const u32 saved_r14 = ctx->gpr[14];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0xD0);
    const u32 T = KBD_HANDLER_TABLE;
    ctx->gpr[29] = self;
    ctx->gpr[30] = key_in;
    ctx->gpr[31] = T;
    /* first call only: copy the template handler block over the live one */
    if ((s8)g_u8(ctx, G_KBD_HANDLER_TABLE_INIT_DONE) == 0) {
        /* [T+0x1BC+k] = [T+0x84+k] for k = 0..0x134; the middle words also pass through stack temps */
        g_w32(ctx, sp + 0x78, g_u32(ctx, T + 0xE4));
        for (u32 i = 0; i < 19; i++) g_w32(ctx, sp + 8 + 4 * i, g_u32(ctx, T + 0xE8 + 4 * i));
        g_w32(ctx, sp + 0x54, g_u32(ctx, T + 0x134));
        g_w32(ctx, sp + 0x7C, g_u32(ctx, T + 0x198));
        for (u32 i = 0; i < 8; i++) g_w32(ctx, sp + 0x58 + 4 * i, g_u32(ctx, T + 0x19C + 4 * i));
        for (u32 k = 0; k <= 0x134; k += 4) g_w32(ctx, T + KBDH_LIVE + k, g_u32(ctx, T + KBDH_TEMPLATE + k));
        g_w8(ctx, G_KBD_HANDLER_TABLE_INIT_DONE, 1);
    }
    /* r14 = the single-byte-font flag (kept for the whole call) */
    const u32 flag = g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK);
    ctx->gpr[14] = flag;
    /* translate the key through the plain table of the layout kind */
    const u32 kind = guest_call(ctx, PSO3_Kbd_GetLayoutKind_8008D108, G_KBD_STATE) & 0xFF;
    u32 table;
    switch (kind) {
    case 0: table = KBD_L0_PLAIN; break;
    case 2: table = KBD_L2_PLAIN; break;
    case 4: table = KBD_L4_PLAIN; break;
    case 3: table = KBD_L3_PLAIN; break;
    default: table = KBD_L1_PLAIN; break;
    }
    ctx->gpr[3] = table;
    const u32 key = g_u8(ctx, table + (key_in & 0xFF));
    ctx->gpr[30] = key;
    /* key code 0x20+ is not an action: return 0; codes below 0x1A run their handler (ptmf call) */
    if (key > KEYACT_LAST) { ctx->gpr[3] = 0; goto leave; }
    if (key < KEYACT_MODE_A) {
        ctx->gpr[12] = (T + KBDH_LIVE) + key * KBDH_PTMF_SIZE;
        guest_call(ctx, SDK___ptmf_scall, g_u32(ctx, self + KBDW_STATE));
        ctx->gpr[3] = 1;
        goto leave;
    }
    /* the three mode keys 0x1E, 0x1A and 0x1B change widget / state flags */
    if (key == KEYACT_MODE_C) {
        const u32 v = g_u32(ctx, self + KBDW_FLAGS);
        if (v & 1) g_w32(ctx, self + KBDW_FLAGS, v | 0x10);
        else if (flag != 0 || (v & 0x80)) g_w32(ctx, self + KBDW_FLAGS, v ^ 0x10);
        else {
            const u32 obj = g_u32(ctx, self + KBDW_STATE);
            g_w32(ctx, obj + KBDOBJ_FLAGS, g_u32(ctx, obj + KBDOBJ_FLAGS) | 2);
            guest_call(ctx, PSO3_GameData_ModifyFlags10_Thunk7, (u32)(s32)g_s16(ctx, self + KBDW_ID), 1);
        }
    } else if (key == KEYACT_MODE_A) {
        if (flag == 0 && guest_call(ctx, PSO3_Object_Get64Bit5, self) == 0) {
            const u32 obj = g_u32(ctx, self + KBDW_STATE);
            const u32 v = g_u32(ctx, obj + KBDOBJ_FLAGS);
            if (v & 1) {
                g_w32(ctx, obj + KBDOBJ_FLAGS, v & ~1u);
                guest_call(ctx, PSO3_GameData_ModifyFlags10_Thunk8, (u32)(s32)g_s16(ctx, self + KBDW_ID), 0);
                guest_call(ctx, PSO3_TTextEntryWidgetE_ResetState, g_u32(ctx, self + KBDW_STATE));
            } else {
                g_w32(ctx, obj + KBDOBJ_FLAGS, v | 1);
                guest_call(ctx, PSO3_GameData_ModifyFlags10_Thunk8, (u32)(s32)g_s16(ctx, self + KBDW_ID), 1);
            }
        }
    } else if (key == KEYACT_MODE_B) {
        if (guest_call(ctx, PSO3_Object_Get64Bit5, self) == 0) {
            const u32 f = g_u32(ctx, self + KBDW_FLAGS);
            if ((f & 0x84) != 0x84) {
                const u32 obj = g_u32(ctx, self + KBDW_STATE);
                const u32 w = g_u32(ctx, obj + KBDOBJ_FLAGS);
                int to_bit7 = 1;
                if (w & 2) {
                    g_w32(ctx, obj + KBDOBJ_FLAGS, w & ~2u);
                    guest_call(ctx, PSO3_GameData_ModifyFlags10_Thunk7, (u32)(s32)g_s16(ctx, self + KBDW_ID), 0);
                } else if (f & 4) {
                    g_w32(ctx, obj + KBDOBJ_FLAGS, w ^ 4);
                    const u32 obj2 = g_u32(ctx, self + KBDW_STATE);
                    const u32 on = (g_u32(ctx, obj2 + KBDOBJ_FLAGS) & 4) ? 1u : 0u;
                    guest_call(ctx, PSO3_GameData_ModifyFlags10_Thunk9, (u32)(s32)g_s16(ctx, self + KBDW_ID), on);
                    to_bit7 = 0;
                }
                if (to_bit7) {
                    if (g_u32(ctx, self + KBDW_FLAGS) & 0x80) {
                        const u32 obj3 = g_u32(ctx, self + KBDW_STATE);
                        g_w32(ctx, obj3 + KBDOBJ_FLAGS, g_u32(ctx, obj3 + KBDOBJ_FLAGS) | 8);
                        guest_call(ctx, PSO3_GameData_ModifyFlags10_Thunk10, (u32)(s32)g_s16(ctx, self + KBDW_ID), 1);
                    } else {
                        const u32 obj3 = g_u32(ctx, self + KBDW_STATE);
                        g_w32(ctx, obj3 + KBDOBJ_FLAGS, g_u32(ctx, obj3 + KBDOBJ_FLAGS) & ~8u);
                        guest_call(ctx, PSO3_GameData_ModifyFlags10_Thunk10, (u32)(s32)g_s16(ctx, self + KBDW_ID), 0);
                    }
                }
            }
        }
    }
    ctx->gpr[3] = 1;
leave:
    ctx->gpr[14] = saved_r14;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0xD0);
}

/* Level text formatting. */
#define TEXT_LEVEL_LIMITS G_TEXT_LEVEL_LIMITS   /* s32 per style: the highest level shown (999999, 99, 30, 15, 999 ...) */
#define TEXT_LV_SEPARATOR G_TEXT_LV_SEPARATOR   /* " Lv." */
enum {
    LVSTYLE_LEVEL_FIRST = 0,       /* "<level> <name>" */
    LVSTYLE_NAME_PLUS = 1,         /* "<name>+<level>" */
    LVSTYLE_NAME_LV = 2,           /* "<name> Lv.<level>" */
    LVSTYLE_NAME_LEVEL = 4,        /* "<name><level>" (also 3) */
    LVSTYLE_LEVEL_FIRST_SPLIT = 5, /* like 0, but splits a Japanese-romaji name before "Ja" */
    LVSTYLE_NAME_ONLY = 7,
    STK_LEVEL_TEXT = 8             /* stack: the formatted level number */
};

/** 801C8A74 PSO3_TextTable_FormatWithLevel (163 instructions). Formats a level number next to a name string into the output buffer (position pointer in r7); the layout depends on the style (level first, name+level, name Lv.level ...). */
void port_TextTable_FormatWithLevel(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], name = ctx->gpr[5], out = ctx->gpr[6], pos = ctx->gpr[7];
    const u32 saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[27] = self; ctx->gpr[29] = name; ctx->gpr[30] = out; ctx->gpr[31] = pos;
    /* which layout this text uses (style 7 = the name alone) */
    const u32 style = guest_call(ctx, PSO3_TextTable_GetFormatStyle, arg4);
    ctx->gpr[28] = style;
    if ((s32)style == LVSTYLE_NAME_ONLY) {
        guest_call(ctx, PSO3_Str_AppendBounded, name, out, pos);
        goto done;
    }
    {
        /* level from the object; a level <= 0 shows the name alone; clamp to the style limit, then format it */
        u32 level = guest_call(ctx, PSO3_Object_Get14B, self);
        const u32 limit = g_u32(ctx, TEXT_LEVEL_LIMITS + (style << 2));
        ctx->gpr[0] = limit;
        if ((s32)level <= 0) {
            guest_call(ctx, PSO3_Str_AppendBounded, name, out, pos);
            goto done;
        }
        if ((s32)level > (s32)limit) level = limit;
        guest_call(ctx, PSO3_StrBuf_WriteInt, level, sp + STK_LEVEL_TEXT);
    }
    /* put name and level together the way the style wants */
    switch ((s32)style) {
    case LVSTYLE_LEVEL_FIRST:
    case LVSTYLE_LEVEL_FIRST_SPLIT:
        if ((s32)style == LVSTYLE_LEVEL_FIRST_SPLIT && (s32)g_u32(ctx, G_TEXTTBL_MODE) == 2) {
            u32 len = guest_call(ctx, SDK_strlen, name);
            ctx->gpr[28] = len;
            const u32 len2 = guest_call(ctx, SDK_strlen, sp + STK_LEVEL_TEXT);
            if (!guest_call(ctx, PSO3_Str_FitsIn128, len + (len2 + 1), pos)) goto done;
            u32 split = len;
            ctx->gpr[27] = split;
            if ((s32)(len - 1) > 0) {
                for (u32 i = 0; i < len - 1; i++) {
                    const s32 c0 = (s8)g_u8(ctx, name + i);
                    const s32 c1 = (s8)g_u8(ctx, name + i + 1);
                    if ((c0 == 'J' || c0 == 'j') && c1 == 'a') { split = i; ctx->gpr[27] = split; break; }
                }
            }
            if (split != 0) {
                guest_call(ctx, SDK_strncpy, out + g_u32(ctx, pos), name, split);
                g_w32(ctx, pos, g_u32(ctx, pos) + split);
            }
            guest_call(ctx, PSO3_Str_AppendBounded, sp + STK_LEVEL_TEXT, out, pos);
            guest_call(ctx, PSO3_Str_AppendSpaceOrNewline, out, pos);
            len = len - split;
            ctx->gpr[28] = len;
            if ((s32)len <= 0) goto done;
            guest_call(ctx, SDK_strncpy, out + g_u32(ctx, pos), name + split, len);
            g_w32(ctx, pos, g_u32(ctx, pos) + len);
            goto done;
        }
        guest_call(ctx, PSO3_Str_AppendBounded, sp + STK_LEVEL_TEXT, out, pos);
        if (g_u32(ctx, G_TEXTTBL_MODE) != 0) guest_call(ctx, PSO3_Str_AppendChar, ' ', out, pos);
        guest_call(ctx, PSO3_Str_AppendBounded, name, out, pos);
        break;
    case LVSTYLE_NAME_PLUS:
        guest_call(ctx, PSO3_Str_AppendBounded, name, out, pos);
        guest_call(ctx, PSO3_Str_AppendChar, '+', out, pos);
        guest_call(ctx, PSO3_Str_AppendBounded, sp + STK_LEVEL_TEXT, out, pos);
        break;
    case LVSTYLE_NAME_LV:
        guest_call(ctx, PSO3_Str_AppendBounded, name, out, pos);
        guest_call(ctx, PSO3_Str_AppendBounded, TEXT_LV_SEPARATOR, out, pos);
        guest_call(ctx, PSO3_Str_AppendBounded, sp + STK_LEVEL_TEXT, out, pos);
        break;
    case 3:
    case LVSTYLE_NAME_LEVEL:
        guest_call(ctx, PSO3_Str_AppendBounded, name, out, pos);
        guest_call(ctx, PSO3_Str_AppendBounded, sp + STK_LEVEL_TEXT, out, pos);
        break;
    default:
        break;
    }
done:
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/* Card info panel (self) and card record (rec) fields used by the compact fill. */
enum {
    CIP_CARD = 0x06,            /* s16 card id */
    CIP_FLAGS = 0x28,           /* bit 0x40000000: no card info available */
    CIP_NO_INFO = 0x40000000,
    RECORD_NAME = 0x04,         /* card record: the name string */
    RECORD_NAME_ALT = 0xA0,     /* card record: the name string used when the single-byte font flag is set */
    RECORD_STATS = 0x48,        /* four s32 numbers (+0x48, +0x4C, +0x50, +0x54) */
    RECORD_RARITY = 0x45,       /* s8 (also named RECORD_COST elsewhere) */
    RECORD_ICON_LISTS = 0x58    /* three lists of 8 bytes: +0x58, +0x60, +0x68 */
};

/* CardInfoPanel fields (named in readability round 3). */
enum {
    CIP_STAT_A_VALUE = 0x1C,   /* s8 live value for stat 0x3E (<0: use record stat) */
    CIP_STAT_B_VALUE = 0x1E,   /* s8 live value for stat 0x3F (<0: use record stat) */
    CIP_STAT_C_VALUE = 0x1D,   /* s8 live value for stat 0x40 (<0: use record stat) */
};

/* InfoTable fields (named in readability round 3). */
enum {
    INFOTBL_ICON_LIST0_FIRST_TEXT = 0x150,   /* u32[6] first text slot per entry count, icon list 0 */
    INFOTBL_ICON_LIST1_FIRST_TEXT = 0x168,   /* u32[6] first text slot per entry count, icon list 1 */
    INFOTBL_ICON_LIST2_FIRST_TEXT = 0x180,   /* u32[6] first text slot per entry count, icon list 2 */
};

/** 8021F348 PSO3_CardInfoPanel_FillCompact (382 instructions). Fills the compact card info panel layout with texts, numbers and draw callbacks; returns the count of valid name strings (also left in r3). */
void port_CardInfoPanel_FillCompact(CPUState* ctx) {
    const u32 self = ctx->gpr[3], elem = ctx->gpr[4];
    const s32 index = (s32)ctx->gpr[5];
    u32 saved[10];
    for (int k = 0; k < 10; k++) saved[k] = ctx->gpr[22 + k];
    const u32 sp = port_frame_enter(ctx, 0x30);
    (void)sp;
    const u32 tbl = G_INFO_TBL;                                             /* lis -0x7fb9; addi 0x7028 */
    ctx->gpr[25] = elem; ctx->gpr[26] = self; ctx->gpr[22] = (u32)index; ctx->gpr[30] = tbl;
    s32 count = 0;                                                           /* r29 */
    /* the card record of this player and card (none: return 0) */
    const u32 rec = guest_call(ctx, PSO3_Battle_GetCardRecordForPlayer_801E97F0, (u32)(s32)g_s16(ctx, self + CIP_CARD), (u32)(s32)g_s8(ctx, self));
    ctx->gpr[31] = rec;
    ctx->gpr[29] = 0;
    if (rec == 0) { ctx->gpr[3] = 0; goto done; }
    {
        /* count the usable name strings (length >= 2) of the card; `chosen` is the one numbered `index` */
        u32 chosen = 0;                                                      /* r23 */
        if (!(g_u32(ctx, self + CIP_FLAGS) & CIP_NO_INFO)) {
            s32 n = 0;                                                       /* r27 */
            for (s32 k = 0; k < 9; k++) {
                const u32 s = guest_call(ctx, PSO3_StrTable3c30_GetChecked, (u32)(s32)g_s16(ctx, self + CIP_CARD), (u32)k);
                if (s != 0) {
                    const u32 len = guest_call(ctx, SDK_strlen, s);
                    if (len >= 2) {
                        n++;
                        if (n == index) chosen = s;
                    }
                }
            }
            count = n;
        }
        ctx->gpr[29] = (u32)count;
        /* no layout element: only the count is wanted */
        if (elem == 0) { ctx->gpr[3] = (u32)count; goto done; }
        /* show the chosen name string with its navigation arrows */
        if (index > 0 && chosen != 0) {
            u32 t5;
            switch ((s32)g_s8(ctx, rec + RECORD_TYPE)) {
                case 0: t5 = 0xAF; break;
                case 1: t5 = 0xAD; break;
                case 2: t5 = 0xB0; break;
                case 3: t5 = 0xAE; break;
                case 5: t5 = 0xAB; break;
                default: t5 = 0xA8; break;
            }
            guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, elem, 0x5C, t5);
            guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, elem, 0x61, 0xA9);
            guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, elem, 0x5F, 0x152);
            if (count > index) {
                guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, elem, 0x60, 0xAA);
                guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, elem, 0x5D, 0x153);
            }
            guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk7, elem, 0x62, chosen);
            ctx->gpr[3] = (u32)count;
            goto done;
        }
    }
    /* no card info: show the "none" text */
    if (g_u32(ctx, self + CIP_FLAGS) & CIP_NO_INFO) {
        guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, elem, 9, 0x95);
        ctx->gpr[3] = 0;
        goto done;
    }
    {
        /* title text by card type */
        u32 t9;
        switch ((s32)g_s8(ctx, rec + RECORD_TYPE)) {
            case 0: t9 = 0x99; break;
            case 1: t9 = 0x97; break;
            case 2: t9 = 0x9A; break;
            case 3: t9 = 0x98; break;
            case 5: t9 = 0x93; break;
            default: t9 = 0x80; break;
        }
        guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, elem, 9, t9);
    }
    /* card name, range overlay and cost */
    if (g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) == 0) guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk4, elem, 0x3C, rec + RECORD_NAME);
    else guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk4, elem, 0x3C, rec + RECORD_NAME_ALT);
    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, elem, 0x3D, PSO3_Board_DrawRangeOverlay, g_u32(ctx, rec)); /* lis -0x7fde; addi -0x1274 */
    guest_call(ctx, PSO3_LayoutElem_SetPackedDrawCallback, elem, 0xA, 1, g_u32(ctx, rec), 0);
    /* the four stat numbers (from the record, or the live values) */
    if (g_u8(ctx, rec + RECORD_TYPE) == 5) {
        guest_call(ctx, PSO3_LayoutElem_SetDigits, elem, 0x3E, rec + RECORD_STATS, 0);
        guest_call(ctx, PSO3_LayoutElem_SetDigits, elem, 0x3F, rec + RECORD_STATS + 4, 0);
        guest_call(ctx, PSO3_LayoutElem_SetDigits, elem, 0x40, rec + RECORD_STATS + 8, 0);
        guest_call(ctx, PSO3_LayoutElem_SetDigits, elem, 0x41, rec + RECORD_STATS + 12, 0);
    } else {
        const s32 k1 = (s32)g_s8(ctx, self + 1);
        if (k1 == 0 || (k1 >= 7 && k1 < 0xF)) {
            const s32 v = (s32)g_s8(ctx, self + CIP_STAT_A_VALUE);
            if (v > 0) guest_call(ctx, PSO3_LayoutElem_SetGlyphNumber, elem, 0x3E, 0x227, (u32)v, 0);
            else guest_call(ctx, PSO3_LayoutElem_SetGlyphNumber, elem, 0x3E, 0x227, 0, 0);
        } else {
            guest_call(ctx, PSO3_LayoutElem_SetDigits, elem, 0x3E, rec + RECORD_STATS, 0);
        }
        {
            const s32 v = (s32)g_s8(ctx, self + CIP_STAT_B_VALUE);
            if (v >= 0) {
                if ((s32)g_s16(ctx, self + 4) == 2) guest_call(ctx, PSO3_CardDraw_RegisterSlotA, elem, 0x3F, 0x227, (u32)v, 0);
                else guest_call(ctx, PSO3_LayoutElem_SetGlyphNumber, elem, 0x3F, 0x227, (u32)v, 0);
            } else {
                guest_call(ctx, PSO3_LayoutElem_SetDigits, elem, 0x3F, rec + RECORD_STATS + 4, 0);
            }
        }
        {
            const s32 v = (s32)g_s8(ctx, self + CIP_STAT_C_VALUE);
            if (v >= 0) {
                if ((s32)g_s16(ctx, self + 4) == 2) guest_call(ctx, PSO3_CardDraw_RegisterSlotA, elem, 0x40, 0x227, (u32)v, 0);
                else guest_call(ctx, PSO3_LayoutElem_SetGlyphNumber, elem, 0x40, 0x227, (u32)v, 0);
            } else {
                guest_call(ctx, PSO3_LayoutElem_SetDigits, elem, 0x40, rec + RECORD_STATS + 8, 0);
            }
        }
        guest_call(ctx, PSO3_LayoutElem_SetDigits, elem, 0x41, rec + RECORD_STATS + 12, 0);
    }
    {
        /* the three icon lists: count valid entries (max 8, shown 5) and set their texts */
        s32 c1 = 0, c2 = 0, c3 = 0;                                          /* r28, r27, r26 */
        for (s32 k = 0; k < 8; k++) { if (g_s8(ctx, rec + RECORD_ICON_LISTS + (u32)c1) == 0) break; c1++; }
        for (s32 k = 0; k < 8; k++) { if (g_s8(ctx, rec + RECORD_ICON_LISTS + 8 + (u32)c2) == 0) break; c2++; }
        for (s32 k = 0; k < 8; k++) { if (g_s8(ctx, rec + RECORD_ICON_LISTS + 16 + (u32)c3) == 0) break; c3++; }
        if (c1 > 5) c1 = 5;
        if (c2 > 5) c2 = 5;
        if (c3 > 5) c3 = 5;
        for (s32 i = 0; i < c1; i++) {
            const u32 t = g_u32(ctx, tbl + INFOTBL_ICON_LIST0_FIRST_TEXT + ((u32)c1 << 2));
            const s32 b = (s32)g_s8(ctx, rec + RECORD_ICON_LISTS + (u32)i);
            guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, elem, (u32)i + t, (u32)(c1 + (b - 1) * 5 + 0xBF));
        }
        for (s32 i = 0; i < c2; i++) {
            const u32 t = g_u32(ctx, tbl + INFOTBL_ICON_LIST1_FIRST_TEXT + ((u32)c2 << 2));
            const s32 b = (s32)g_s8(ctx, rec + RECORD_ICON_LISTS + 8 + (u32)i);
            guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, elem, (u32)i + t, (u32)(c2 + (b - 1) * 5 + 0xBF));
        }
        for (s32 i = 0; i < c3; i++) {
            const u32 t = g_u32(ctx, tbl + INFOTBL_ICON_LIST2_FIRST_TEXT + ((u32)c3 << 2));
            const s32 b = (s32)g_s8(ctx, rec + RECORD_ICON_LISTS + 16 + (u32)i);
            guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, elem, (u32)i + t, (u32)(c3 + (b - 1) * 5 + 0xBF));
        }
    }
    {
        /* rarity / element text */
        const s32 e = (s32)g_s8(ctx, rec + RECORD_RARITY);
        if (e > 0) {
            const u32 raw = g_u8(ctx, rec + RECORD_RARITY + 1);
            u32 t = (u32)(e + 0xEC);
            if (raw == 2) t = 0xF4;
            if ((s32)(s8)raw == 3) t = 0xF5;
            guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, elem, 0x3B, t);
        }
    }
    ctx->gpr[3] = (u32)count;
done:
    for (int k = 0; k < 10; k++) ctx->gpr[22 + k] = saved[k];
    port_frame_leave(ctx, 0x30);
}

/* Target modes of an ability (the value in the card record / ability slot). */
#define TGT_ID_LIST_TABLE G_TGT_ID_LIST_TABLE   /* u32 per mode 11..26: -> a list of s32 card ids, ended by -1 */
enum {
    ABIL_VT_LOOKUP = 0x1C,          /* vtable slot: look up a card object by id */
    ABIL_PLAYER_TEAM = 0x78,        /* self: s32 per player slot (x 4): the team */
    RECORD_TARGET_MODE = 0x92,      /* card record: s8 target mode of the card itself */
    RECORD_ABILITY0_TARGET = 0xE5,  /* card record: s8 target mode of ability slot 0 (slots 0x20 apart) */
    ABIL_SLOT_SIZE = 32,
    TGT_ANY = 0,
    TGT_SAME_TEAM = 4,
    TGT_OTHER_PLAYER = 5,
    TGT_OTHER_TEAM = 6,
    TGT_ID_LIST_FIRST = 11,
    TGT_ID_LIST_LAST = 26,
    TGT_LAST = 0x22
};

/** 80278464 PSO3_Ability_EvalTargetMode (274 instructions). Decides whether a target (team/slot/card state) satisfies target mode r8; returns 0/1 (or the "same-owner" flag for several modes). */
void port_Ability_EvalTargetMode(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a5 = ctx->gpr[4 + 1];
    const u32 a4 = ctx->gpr[4], a6 = ctx->gpr[6], a7 = ctx->gpr[7], a8 = ctx->gpr[8], a9 = ctx->gpr[9], a10 = ctx->gpr[10];
    s32 r31 = g_s32(ctx, ctx->gpr[1] + 8);              /* 0x48(r1) in the original frame = caller sp + 8 */
    const u32 saved_r21 = ctx->gpr[21], saved_r22 = ctx->gpr[22], saved_r23 = ctx->gpr[23], saved_r24 = ctx->gpr[24], saved_r25 = ctx->gpr[25];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    (void)sp;
    const s32 q = (s16)a4;                              /* extsh r28 */
    const s32 p = (s16)a6;                              /* extsh r29 */
    const u32 id = a7;                                  /* r30 */
    const s32 slot = (s32)a9;                           /* r21 */
    const u32 flag22 = a10;                             /* r22 */
    s32 type;                                           /* r23 */
    u32 method, r24, r25, r26;
    u32 result = 0;
    ctx->gpr[28] = a4; ctx->gpr[27] = self; ctx->gpr[29] = a6; ctx->gpr[30] = a7;
    ctx->gpr[23] = a8; ctx->gpr[21] = a9; ctx->gpr[22] = a10;
    ctx->gpr[31] = (u32)r31;
    /* look up three card objects through the vtable: r24 = the source (arg a5), r25 = the target (id), r26 = the card a8 */
    method = g_u32(ctx, g_u32(ctx, self + ALIST_VT) + ABIL_VT_LOOKUP);
    ctx->gpr[12] = method; ctx->ctr = method;
    r24 = guest_call(ctx, method, self, a5);
    ctx->gpr[24] = r24;
    method = g_u32(ctx, g_u32(ctx, self + ALIST_VT) + ABIL_VT_LOOKUP);
    ctx->gpr[12] = method; ctx->ctr = method;
    r25 = guest_call(ctx, method, self, id);
    ctx->gpr[25] = r25;
    method = g_u32(ctx, g_u32(ctx, self + ALIST_VT) + ABIL_VT_LOOKUP);
    ctx->gpr[12] = method; ctx->ctr = method;
    r26 = guest_call(ctx, method, self, a8);
    ctx->gpr[26] = r26;
    /* r31 = the stack argument, never negative */
    if (r31 < 0) r31 = 0;
    ctx->gpr[31] = (u32)r31;
    if (r24 == 0) { result = 0; goto done; }
    /* type = the target mode: from ability slot `slot` of the source card, or from the card itself */
    if (slot >= 0) {
        type = (s8)g_u8(ctx, r24 + (u32)slot * ABIL_SLOT_SIZE + RECORD_ABILITY0_TARGET);
        if (slot >= 3) { result = 0; goto done; }
    } else {
        type = (s8)g_u8(ctx, r24 + RECORD_TARGET_MODE);
    }
    ctx->gpr[23] = (u32)type;
    if (slot < 0 && g_u8(ctx, r24 + RECORD_TYPE) == RECORD_TYPE_ITEM) {
        const u32 r = guest_call(ctx, PSO3_Card_IsIdRange29b, self, id);
        if (r != 0) { result = 0; goto done; }
    }
    /* flag22 makes the team / state modes 4..9 behave like "any" */
    if (flag22 != 0 && type >= 4 && type < 10) type = 0;
    {
        /* flag = the basic same-owner test shared by most modes */
        u32 flag = 0;
        /* 8027857C-802785A0: li r3,0; slot >= 0 -> 1; else p == q -> 1; else p == -1 -> 1 (bc 4,0 jumps to li r3,1 when
         * slot is NOT negative - the port had "slot < 0 &&" and returned 0 for every ability-slot target; found by the
         * card test harness 2026-11-18, PSO_PORT_VERIFY 0x80278464 r3 port 0 / original 1) */
        if (slot >= 0 || p == q || p == -1) flag = 1;
        ctx->gpr[23] = (u32)type;
        if ((u32)type > TGT_LAST) { result = 0; goto done; }
        /* evaluate the mode */
        switch (type) {
        case TGT_ANY: result = flag; break;
        case 1: case 2: case 3:                         /* 802785C8/E0/F8: kind at +0x96 == type-1 */
            if (r25 == 0) { result = 0; break; }
            if ((s32)g_s16(ctx, r25 + RECORD_SPECIES) != type - 1) { result = 0; break; }
            result = flag; break;
        case TGT_SAME_TEAM:
            if (p == q) { result = 1; break; }
            if (q == -1 || p == -1) { result = 0; break; }
            result = (g_s32(ctx, self + (u32)(q << 2) + ABIL_PLAYER_TEAM) == g_s32(ctx, self + (u32)(p << 2) + ABIL_PLAYER_TEAM)) ? 1 : 0;
            break;
        case TGT_OTHER_PLAYER:
            result = (p == q) ? 0 : 1; break;
        case TGT_OTHER_TEAM:
            if (p == q) { result = 0; break; }
            if (q == -1 || p == -1) { result = 0; break; }
            result = (g_s32(ctx, self + (u32)(q << 2) + ABIL_PLAYER_TEAM) == g_s32(ctx, self + (u32)(p << 2) + ABIL_PLAYER_TEAM)) ? 1 : 0;
            break;
        case 7: {
            if (r26 == 0) { result = flag; break; }
            const u32 b = g_u8(ctx, r26 + RECORD_TYPE);
            result = (b == 1 || (s8)b == 0) ? 0 : flag; break;
        }
        case 8: {
            if (r25 == 0) { result = flag; break; }
            const u32 b = g_u8(ctx, r25 + RECORD_TYPE);
            result = (b == 1 || (s8)b == 0) ? 0 : flag; break;
        }
        case 9: {
            if (r25 == 0) { result = 0; break; }
            const u32 b = g_u8(ctx, r25 + RECORD_TYPE);
            result = (b == 1 || (s8)b == 0) ? flag : 0; break;
        }
        case 10: {
            if (r25 == 0) { result = 0; break; }
            const s32 h = g_s16(ctx, r25 + RECORD_SPECIES);
            result = (h == 0 || h == 1) ? flag : 0; break;
        }
        case 27: {
            if (r25 == 0) { result = 0; break; }
            const s32 h = g_s16(ctx, r25 + RECORD_SPECIES);
            result = (h == 0 || h == 2) ? flag : 0; break;
        }
        case 28: {
            if (r25 == 0) { result = 0; break; }
            const s32 h = g_s16(ctx, r25 + RECORD_SPECIES);
            result = (h == 1 || h == 2) ? flag : 0; break;
        }
        case 11: case 12: case 13: case 14: case 15: case 16: case 17: case 18:
        case 19: case 20: case 21: case 22: case 23: case 24: case 25: case 26: {
            /* 802787xx: table of -1-terminated id lists at 0x8047E850 (lis -0x7fb8; addi -0x17b0) */
            u32 list = g_u32(ctx, TGT_ID_LIST_TABLE + (u32)(type - TGT_ID_LIST_FIRST) * 4);
            const s32 want = (s16)id;
            result = 0;
            for (;;) {
                const s32 v = g_s32(ctx, list);
                if (v < 0) break;
                if (want == v) { result = flag; break; }
                list += 4;
            }
            break;
        }
        case 29: result = (r31 == 1 || r31 == 0) ? flag : 0; break;
        case 30: result = (r31 == 2 || r31 == 0) ? flag : 0; break;
        case 31: result = ((u32)(r31 - 1) <= 1 || r31 == 0) ? flag : 0; break;
        case 32: case 33: case 34: {
            const int ok = (type == 32) ? (r31 == 1 || r31 == 0)
                         : (type == 33) ? (r31 == 2 || r31 == 0)
                         : ((u32)(r31 - 1) <= 1 || r31 == 0);
            if (!ok) { result = 0; break; }
            if (r26 == 0) { result = flag; break; }
            {
                const u32 b = g_u8(ctx, r26 + RECORD_TYPE);
                result = (b == 1 || (s8)b == 0) ? 0 : flag;
            }
            break;
        }
        default: result = 0; break;                      /* unreachable: 0x22 is the table end */
        }
    }
done:
    ctx->gpr[3] = result;
    ctx->gpr[21] = saved_r21; ctx->gpr[22] = saved_r22; ctx->gpr[23] = saved_r23; ctx->gpr[24] = saved_r24; ctx->gpr[25] = saved_r25;
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/* ARGB text colours. */
#define COLOUR_ARGB_DARK_GREY 0xFF333333u
#define COLOUR_ARGB_RED 0xFFFF0000u
#define COLOUR_ARGB_YELLOW 0xFFFFFF00u
#define COLOUR_ARGB_BLUE 0xFF0000FFu
#define COLOUR_ARGB_LIGHT_RED 0xFFFF5555u
/* TCDeckEdit object (self) fields. A layout element sits AE_ELEM bytes into an Ae layer. */
enum {
    CDE_PARENT = 0x10,
    DECKEDIT_DECK_LAYER = 0xB0,    /* also named so in ui/ccae_obj_deck.c */
    DECKEDIT_OWNED_COUNTS = 0x134, /* -> u32 owned count per card id (as in ui/shop_sequence_47.c) */
    DECKEDIT_LAYOUT_SLOTS = 0x278, /* index into the layout element table (as in ui/shop_sequence_47.c) */
    DECKEDIT_SELKIND_MENU = 0x98,  /* the select-kind sub-menu (also named so in ui/cdeck_edit_40.c) */
    DECKEDIT_SELECTED = 0xC4,      /* the chosen kind */
    SUBDECK_OWNED_COUNTS = 0x48,   /* TCDeckEditSubBase: the object with the per-card owned counts */
    DECKEDIT_ENTRY_COUNT = 0xD34,  /* TCDeckEditSubBase: number of selectable entries */
    SUBDECK_ENTRY_CURRENT = 0xD38, /* TCDeckEditSubBase: the number shown before the entry count in the "n/m" text */
    SUBDECK_PAD_SLOT = 0xC20,      /* TCDeckEditSubBase: controller slot of the editing player (as in ui/cdeck_edit.c, GetC20UnlessPlayerBusy) */
    DECKEDIT_OWNED_A4 = 0xA4,      /* TCDeckEdit: a sibling sub-menu object, deleted with +0x98 and +0x9C (owned list 0xA0, 0x9C, 0xA4 in ui/cdeck_edit_40.c) */
    DECKEDIT_MENU_ARG = 0xBC,      /* TCDeckEdit: the r5 argument of MainMenu_Ctor, handed on to the sub-menu creators (as in ui/cdeck_edit_39.c) */
    CDE_BAR = 0x1C,                /* the scrolling card bar object (AnimBar) */
    CDE_CARD_VIEW = 0x20,
    CDE_ICON_PANEL = 0x38,
    CDE_MODE = 0x40,               /* deck edit mode 0..4 */
    CDE_AE_PACKAGE = 0x60,
    CDE_EXT_PACKAGE = 0x64,        /* a package handed in by the caller */
    CDE_LAYER_MAIN = 0x68,
    CDE_LAYER_CARD = 0x6C,
    CDE_LAYER_EXTRA = 0x70,
    CDE_CURSOR = 0x84,
    CDE_DECK_INFO = 0x94,
    CDE_SUBSCREEN = 0x9C,
    CDE_TITLE_TEXT = 0x150,        /* text box record: +0 text, +4 colour, +8 flag */
    CDE_SLOT_TEXT = 0x170,         /* three text box records, 0x10 apart */
    CDE_SLOT_COLOUR = 0x174,
    CDE_SLOT_FLAG = 0x178,
    CDE_WRAPPED_TEXT = 0x1A0,
    CDE_FLAGS_63C = 0x63C,
    CDE_STATUS_BUF = 0xCD4,        /* 0x20 byte status string */
    CDE_LEVEL_FALLBACK = 0xC9C,
    CDE_FIRST_SLOT = 0xCF8,
    CDE_SCROLL = 0xCFC,            /* bar position in card slots (multiple of 4) */
    CDE_ANIM_SPEED = 0xD00,        /* f32 */
    CDE_ANIM_PROGRESS = 0xD04,     /* f32 */
    CDE_DECK = 0x1900,             /* the deck being edited (0 = none) */
    CDE_CARD_TABLE = 0x1904,       /* 0x2F0 card objects, one per card id */
    CDE_PACKAGE = 0x24C8,
    CDE_BAR_LAYER = 0x24CC,
    CDE_MODE_LAYER = 0x24D0,
    CDE_STATUS_LAYER = 0x24D4,
    CDE_LAYER_24D8 = 0x24D8,
    CDE_MODE_TEXT0 = 0x24E0,       /* text box records, 0x10 apart */
    CDE_MODE_TEXT1 = 0x24F0,
    CDE_MODE_TEXT2 = 0x2500,
    CDE_MODE_TEXT3 = 0x2510,
    CDE_MODE_TEXT4 = 0x2520,
    CDE_STATUS_TEXT = 0x2530,
    CDE_STATUS_COLOUR = 0x2534,
    CDE_FLAGS_2558 = 0x2558,
    CDE_ANIM_STATE = 0x255C,       /* 5/6 bar scrolling, 7/8 jump, 9 re-layout, 0 idle */
    CDE_ENTRY = 0x2560,            /* current entry index */
    SIZEOF_AEPACKAGE = 0x5C,
    SIZEOF_DECKINFO = 0x134,
    SIZEOF_DRAWCURSOR = 0x50,
    SIZEOF_DECKCARDVIEW = 0xF4
};
#define CDE_PACKAGE_NAME G_CDE_PACKAGE_NAME      /* "deck_edit_main" */
#define CDE_TEXT_IDS G_CDE_TEXT_IDS          /* text ids of the three slot texts */
#define CDE_ELEM_IDS G_CDE_ELEM_IDS          /* layout element ids of the three slot texts */
#define CDE_MODE_ELEM_TABLE G_CDE_MODE_ELEM_TABLE   /* per index: layout element id of the card layer text */
#define CDE_CARD_SLOT_ELEMS G_CDE_CARD_SLOT_ELEMS   /* per bar slot (x 0x18): the layout element id */
#define CDE_FMT_LEVEL_ADDR G_CDE_FMT_LEVEL_ADDR    /* "%s %2d/%2d" */
#define CDE_FMT_COUNT_ADDR G_CDE_FMT_COUNT_ADDR    /* "%s %3d/%3d" */
#define CDE_F64_MINUS_1 G_CDE_F64_MINUS_1       /* f64 -1.0 */
#define CDE_F64_PLUS_1 G_CDE_F64_PLUS_1        /* f64 1.0 */
#define CDE_STATIC_TEXTBOX G_CDE_STATIC_TEXTBOX    /* shared text box record: +0 text, +4 colour */
#define CDE_STATIC_TEXTBOX_COLOUR G_CDE_STATIC_TEXTBOX_COLOUR
#define CDE_BAR_STEP CONST_POOL_BELOW(0x3C18)   /* f32 0.2: the bar animation step */
#define CDE_F32_ZERO CONST_POOL_BELOW(0x3C14)   /* f32 0.0 */
#define CDE_F32_ONE CONST_POOL_BELOW(0x3C10)    /* f32 1.0 */

/** 8027A8FC PSO3_TCDeckEdit_BuildMainLayout (178 instructions). Creates the AePackage (+0x60) and the layers at +0x68/+0x6C/+0x70, fills their texts, then allocates the deck-info (+0x94) and cursor (+0x84) objects. */
void port_TCDeckEdit_BuildMainLayout(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r23 = ctx->gpr[23];
    const u32 saved_r24 = ctx->gpr[24];
    const u32 saved_r25 = ctx->gpr[25];
    const u32 saved_r26 = ctx->gpr[26];
    const u32 saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self;
    /* use the package handed in at +0x64 if there is one (flag 4 of +0x63C), else create the "deck_edit_main" package */
    u32 v = g_u32(ctx, self + CDE_EXT_PACKAGE);
    if (v) {
        g_w32(ctx, self + CDE_AE_PACKAGE, v);
        g_w32(ctx, self + CDE_FLAGS_63C, g_u32(ctx, self + CDE_FLAGS_63C) | 4);
    } else {
        if (g_u32(ctx, self + CDE_AE_PACKAGE)) {
            ctx->gpr[3] = self;
            ctx->gpr[23] = saved_r23; ctx->gpr[24] = saved_r24; ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27;
            ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
            port_frame_leave(ctx, 0x30);
            return;
        }
        if (g_u32(ctx, self + CDE_FLAGS_63C) & 4) {
            v = guest_call(ctx, PSO3_Heap_Alloc_80134514, SIZEOF_AEPACKAGE);
            if (v) v = guest_call(ctx, PSO3_AePackage_Ctor, v, g_u32(ctx, self + CDE_PARENT), CDE_PACKAGE_NAME, 1);
            g_w32(ctx, self + CDE_AE_PACKAGE, v);
        } else {
            v = guest_call(ctx, PSO3_Heap_Alloc_80134514, SIZEOF_AEPACKAGE);
            if (v) v = guest_call(ctx, PSO3_AePackage_Ctor, v, self, CDE_PACKAGE_NAME, 1);
            g_w32(ctx, self + CDE_AE_PACKAGE, v);
        }
    }
    /* main layer (id depends on the single-byte font flag) and its fixed texts */
    const u32 mode = g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK);
    v = guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + CDE_AE_PACKAGE), mode ? 0xE2u : 0xCCu, 1);
    g_w32(ctx, self + CDE_LAYER_MAIN, v);
    guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + CDE_LAYER_MAIN) + AE_ELEM, 0x31, 0x28);
    guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + CDE_LAYER_MAIN) + AE_ELEM, 0x33, 0x2A);
    guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + CDE_LAYER_MAIN) + AE_ELEM, 0x35, 0x2C);
    guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + CDE_LAYER_MAIN) + AE_ELEM, 0x37, 0x2E);
    /* the three slot text boxes: text from the text table, dark grey, element ids from tables */
    const u32 colour = COLOUR_ARGB_DARK_GREY;
    const u32 idsA = CDE_TEXT_IDS;
    const u32 idsB = CDE_ELEM_IDS;
    ctx->gpr[23] = 0;
    ctx->gpr[25] = colour; ctx->gpr[27] = idsA; ctx->gpr[28] = idsB;
    ctx->gpr[30] = 0; ctx->gpr[29] = 0; ctx->gpr[26] = 1;
    do {
        const u32 slot = self + ctx->gpr[29];
        ctx->gpr[24] = slot;
        const u32 arg = g_u32(ctx, idsA + ctx->gpr[30]);
        g_w32(ctx, slot + CDE_SLOT_COLOUR, colour);
        g_w32(ctx, slot + CDE_SLOT_FLAG, 1);
        v = guest_call(ctx, PSO3_Text27_GetOrDefault, arg);
        g_w32(ctx, slot + CDE_SLOT_TEXT, v);
        u32 layer = g_u32(ctx, self + CDE_LAYER_MAIN);
        if (layer) layer += AE_ELEM;
        guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, layer, g_u32(ctx, idsB + ctx->gpr[30]), slot + CDE_SLOT_TEXT);
        ctx->gpr[23] += 1; ctx->gpr[29] += 0x10; ctx->gpr[30] += 4;
    } while ((s32)ctx->gpr[23] < 3);
    g_w32(ctx, self + CDE_TITLE_TEXT + 4, colour);
    g_w32(ctx, self + CDE_TITLE_TEXT + 8, 1);
    g_w32(ctx, self + CDE_TITLE_TEXT, 0);
    v = g_u32(ctx, self + CDE_LAYER_MAIN); if (v) v += AE_ELEM;
    guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, v, 0x3B, self + CDE_TITLE_TEXT);
    v = g_u32(ctx, self + CDE_LAYER_MAIN); if (v) v += AE_ELEM;
    guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, v, 0x3D, self + CDE_WRAPPED_TEXT);
    /* card layer; its sprite is shown in the main layer (element 0x43) */
    v = guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + CDE_AE_PACKAGE), 0x62, 1);
    g_w32(ctx, self + CDE_LAYER_CARD, v);
    guest_call(ctx, PSO3_CardObjFlags_Set20_8024F244, g_u32(ctx, self + CDE_LAYER_CARD) + AE_ELEM);
    u32 sprite = g_u32(ctx, self + CDE_LAYER_CARD);
    if (sprite) sprite += AE_ELEM;
    guest_call(ctx, PSO3_LayoutElem_SetAeSprite, g_u32(ctx, self + CDE_LAYER_MAIN) + AE_ELEM, 0x43, sprite, 0);
    {
        const u32 index = g_u32(ctx, self + DECKEDIT_LAYOUT_SLOTS) << 2;
        const u32 owner = g_u32(ctx, self + CDE_LAYER_CARD);
        const u32 text = g_u32(ctx, CDE_MODE_ELEM_TABLE + index);
        guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, owner + AE_ELEM, text, 0x20);
    }
    /* extra layer (flag 0x80) */
    v = guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + CDE_AE_PACKAGE), 0xC8, 1);
    g_w32(ctx, self + CDE_LAYER_EXTRA, v);
    v = g_u32(ctx, self + CDE_LAYER_EXTRA);
    if (v) guest_call(ctx, PSO3_CardObjFlags_Set80, v + AE_ELEM);
    /* deck info object at +0x94, then the cursor at +0x84; r3 returns the cursor */
    v = guest_call(ctx, PSO3_Heap_Alloc_80134514, SIZEOF_DECKINFO);
    if (v) v = guest_call(ctx, PSO3_TAeIconDeckInfo_Ctor, v, self, 0);
    g_w32(ctx, self + CDE_DECK_INFO, v);
    v = guest_call(ctx, PSO3_Heap_Alloc_80134514, SIZEOF_DRAWCURSOR);
    if (v) v = guest_call(ctx, PSO3_TDrawCursor_Ctor, v, self);
    g_w32(ctx, self + CDE_CURSOR, v);
    ctx->gpr[3] = v;
    ctx->gpr[23] = saved_r23;
    ctx->gpr[24] = saved_r24;
    ctx->gpr[25] = saved_r25;
    ctx->gpr[26] = saved_r26;
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 8027B390 PSO3_TCDeckEdit_ReturnToMainScreen (163 instructions). Rebuilds / validates the main deck-edit sub-screen object at +0x9C and sets the follow-up state. */
void port_TCDeckEdit_ReturnToMainScreen(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    int to478 = 0;
    /* no sub-screen yet: drop the old fields and create it from the current menu state (r4..r7 = menu selections) */
    if (g_u32(ctx, self + CDE_SUBSCREEN) == 0) {
        q78_g4_del_field(ctx, self, DECKEDIT_SELKIND_MENU);
        q78_g4_del_field(ctx, self, DECKEDIT_OWNED_A4);
        u32 dirty = guest_call(ctx, PSO3_TCDeckEdit_MainMenu_IsDirty, self);
        u32 r4 = g_u32(ctx, self + DECKEDIT_DECK_LAYER), r5 = g_u32(ctx, self + DECKEDIT_MENU_ARG);
        u32 r6 = g_u32(ctx, self + DECKEDIT_SELECTED), r7 = g_u32(ctx, self + DECKEDIT_OWNED_COUNTS);
        u32 obj = guest_call(ctx, PSO3_TCDeckEditSubBase_Create, self, r4, r5, r6, r7, dirty);
        g_w32(ctx, self + CDE_SUBSCREEN, obj);
        if (g_u32(ctx, self + CDE_SUBSCREEN) != 0) {
            to478 = 1;
        } else {
            guest_call(ctx, PSO3_Set62C_8027e174, self, 2);
            q78_g4_del_field(ctx, self, 0x9C);
            goto done;
        }
    }
    (void)to478;
    /* only act when the sub-screen has its mode; failed creation falls back to state 2 */
    if (guest_call(ctx, PSO3_TCDeckEdit_IsMode_Thunk, g_u32(ctx, self + CDE_SUBSCREEN)) == 0) goto done;
    if (guest_call(ctx, PSO3_Object_GetD34, g_u32(ctx, self + CDE_SUBSCREEN)) == 0) {
        guest_call(ctx, PSO3_Set62C_8027e174, self, 2);
        q78_g4_del_field(ctx, self, 0x9C);
        goto done;
    }
    if (guest_call(ctx, PSO3_Object_Get2558Bit0, g_u32(ctx, self + CDE_SUBSCREEN)) == 0) goto done;
    /* bit 2 set: the sub-screen is finished, so rebuild it for the next entry until one is valid */
    if (guest_call(ctx, PSO3_Object_Get2558Bit2, g_u32(ctx, self + CDE_SUBSCREEN)) != 0) {
        for (;;) {
            q78_g4_del_field(ctx, self, 0x9C);
            u32 r3 = g_u32(ctx, self + DECKEDIT_DECK_LAYER);
            ctx->gpr[3] = r3;
            if (r3 == 0) {
                guest_call(ctx, PSO3_PushState624, self, 9);
                goto done;
            }
            u32 v = guest_call(ctx, PSO3_Object_Get20C, r3);
            u32 mapped = guest_call(ctx, PSO3_Menu_MapPairCode, g_u32(ctx, self + DECKEDIT_SELECTED), v);
            g_w32(ctx, self + DECKEDIT_SELECTED, mapped);
            u32 dirty = guest_call(ctx, PSO3_TCDeckEdit_MainMenu_IsDirty, self);
            u32 r4 = g_u32(ctx, self + DECKEDIT_DECK_LAYER), r5 = g_u32(ctx, self + DECKEDIT_MENU_ARG);
            u32 r6 = g_u32(ctx, self + DECKEDIT_SELECTED), r7 = g_u32(ctx, self + DECKEDIT_OWNED_COUNTS);
            u32 obj = guest_call(ctx, PSO3_TCDeckEditSubBase_Create, self, r4, r5, r6, r7, dirty);
            g_w32(ctx, self + CDE_SUBSCREEN, obj);
            u32 cur = g_u32(ctx, self + CDE_SUBSCREEN);
            ctx->gpr[3] = cur;
            if (cur == 0) continue;
            if (guest_call(ctx, PSO3_Object_GetD34, cur) == 0) continue;
            goto done;
        }
    }
    /* bit 5: back to state 2 */
    if (guest_call(ctx, PSO3_Object_Get2558Bit5, g_u32(ctx, self + CDE_SUBSCREEN)) != 0) {
        guest_call(ctx, PSO3_Set62C_8027e174, self, 2);
        goto done;
    }
    /* states 5 and 7: rebuild the main screen; state 6: go to state 5 */
    if (guest_call(ctx, PSO3_TCDeckEdit_IsState630, self, 5) != 0 || guest_call(ctx, PSO3_TCDeckEdit_IsState630, self, 7) != 0) {
        guest_call(ctx, PSO3_TCDeckEdit_RebuildMainScreen, self);
        goto done;
    }
    if (guest_call(ctx, PSO3_TCDeckEdit_IsState630, self, 6) != 0) {
        guest_call(ctx, PSO3_Set62C_8027e174, self, 5);
    }
done:
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80281AFC PSO3_DeckInfoPanel_BuildContents (327 instructions). Creates the layers and texts of the deck info panel for the current mode, the deck card view and the icon panel. */
void port_DeckInfoPanel_BuildContents(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[31] = self;
    /* the common layers: 0x4E (not stored), the bar layer 0x51, layer 0xCE */
    guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + CDE_PACKAGE), 0x4E, 1);
    g_w32(ctx, self + CDE_BAR_LAYER, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + CDE_PACKAGE), 0x51, 1));
    g_w32(ctx, self + CDE_LAYER_24D8, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + CDE_PACKAGE), 0xCE, 1));
    /* the mode layer and its texts differ per deck edit mode (0..4); each text goes into a layout element */
    const u32 mode = g_u32(ctx, self + CDE_MODE);
    if (mode == 0) {
        const u32 id = g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) == 0 ? 0x82 : 0x91;
        g_w32(ctx, self + CDE_MODE_LAYER, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + CDE_PACKAGE), id, 1));
        g_w32(ctx, self + CDE_MODE_TEXT0, guest_call(ctx, PSO3_Text27_GetOrDefault, 0x10));
        g_w32(ctx, self + CDE_MODE_TEXT1, guest_call(ctx, PSO3_Text27_GetOrDefault, 2));
        g_w32(ctx, self + CDE_MODE_TEXT2, guest_call(ctx, PSO3_Text27_GetOrDefault, 0x12));
        g_w32(ctx, self + CDE_MODE_TEXT3, guest_call(ctx, PSO3_Text27_GetOrDefault, 0x0B));
        g_w32(ctx, self + CDE_MODE_TEXT4, guest_call(ctx, PSO3_Text27_GetOrDefault, 6));
        if (g_u32(ctx, self + CDE_MODE_LAYER) != 0) {
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, q78_g3_elem(g_u32(ctx, self + CDE_MODE_LAYER)), 0, self + CDE_MODE_TEXT0);
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, q78_g3_elem(g_u32(ctx, self + CDE_MODE_LAYER)), 2, self + CDE_MODE_TEXT1);
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, q78_g3_elem(g_u32(ctx, self + CDE_MODE_LAYER)), 4, self + CDE_MODE_TEXT2);
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, q78_g3_elem(g_u32(ctx, self + CDE_MODE_LAYER)), 6, self + CDE_MODE_TEXT3);
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, q78_g3_elem(g_u32(ctx, self + CDE_MODE_LAYER)), 8, self + CDE_MODE_TEXT4);
        }
    } else if (mode == 2) {
        g_w32(ctx, self + CDE_MODE_LAYER, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + CDE_PACKAGE), 0xA0, 1));
        g_w32(ctx, self + CDE_MODE_TEXT0, guest_call(ctx, PSO3_Text27_GetOrDefault, 0x0D));
        g_w32(ctx, self + CDE_MODE_TEXT3, guest_call(ctx, PSO3_Text27_GetOrDefault, 0x0B));
        if (g_u32(ctx, self + CDE_MODE_LAYER) != 0) {
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, q78_g3_elem(g_u32(ctx, self + CDE_MODE_LAYER)), 0x10F, self + CDE_MODE_TEXT0);
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, q78_g3_elem(g_u32(ctx, self + CDE_MODE_LAYER)), 0x111, self + CDE_MODE_TEXT3);
        }
    } else if (mode == 3) {
        g_w32(ctx, self + CDE_MODE_LAYER, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + CDE_PACKAGE), 0xB4, 1));
        g_w32(ctx, self + CDE_MODE_TEXT0, guest_call(ctx, PSO3_Text27_GetOrDefault, 0x51));
        g_w32(ctx, self + CDE_MODE_TEXT3, guest_call(ctx, PSO3_Text27_GetOrDefault, 0x0B));
        g_w32(ctx, self + CDE_MODE_TEXT1, guest_call(ctx, PSO3_Text27_GetOrDefault, 0x0D));
        g_w32(ctx, self + CDE_MODE_TEXT4, guest_call(ctx, PSO3_Text27_GetOrDefault, 0x52));
        g_w32(ctx, self + CDE_STATUS_TEXT, guest_call(ctx, PSO3_Text27_GetOrDefault, 0x58));
        if (g_u32(ctx, self + CDE_MODE_LAYER) != 0) {
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, q78_g3_elem(g_u32(ctx, self + CDE_MODE_LAYER)), 0x117, self + CDE_MODE_TEXT0);
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, q78_g3_elem(g_u32(ctx, self + CDE_MODE_LAYER)), 0x11B, self + CDE_MODE_TEXT3);
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, q78_g3_elem(g_u32(ctx, self + CDE_MODE_LAYER)), 0x119, self + CDE_MODE_TEXT1);
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, q78_g3_elem(g_u32(ctx, self + CDE_MODE_LAYER)), 0x11D, self + CDE_MODE_TEXT4);
        }
    } else if (mode == 1) {
        g_w32(ctx, self + CDE_MODE_LAYER, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + CDE_PACKAGE), 0xAA, 1));
        g_w32(ctx, self + CDE_MODE_TEXT0, guest_call(ctx, PSO3_Text27_GetOrDefault, 2));
        g_w32(ctx, self + CDE_MODE_TEXT3, guest_call(ctx, PSO3_Text27_GetOrDefault, 0x0B));
        g_w32(ctx, self + CDE_STATUS_TEXT, guest_call(ctx, PSO3_Text27_GetOrDefault, 0x43));
        if (g_u32(ctx, self + CDE_MODE_LAYER) != 0) {
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, q78_g3_elem(g_u32(ctx, self + CDE_MODE_LAYER)), 0x113, self + CDE_MODE_TEXT0);
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, q78_g3_elem(g_u32(ctx, self + CDE_MODE_LAYER)), 0x115, self + CDE_MODE_TEXT3);
        }
    } else {
        g_w32(ctx, self + CDE_MODE_LAYER, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + CDE_PACKAGE), 0xC0, 1));
        g_w32(ctx, self + CDE_MODE_TEXT0, guest_call(ctx, PSO3_Text27_GetOrDefault, 0x53));
        g_w32(ctx, self + CDE_MODE_TEXT1, guest_call(ctx, PSO3_Text27_GetOrDefault, 2));
        g_w32(ctx, self + CDE_MODE_TEXT3, guest_call(ctx, PSO3_Text27_GetOrDefault, 0x0B));
        g_w32(ctx, self + CDE_MODE_TEXT3, guest_call(ctx, PSO3_Text27_GetOrDefault, 0x0B));
        g_w32(ctx, self + CDE_STATUS_TEXT, guest_call(ctx, PSO3_Text27_GetOrDefault, 0x55));
        if (g_u32(ctx, self + CDE_MODE_LAYER) != 0) {
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, q78_g3_elem(g_u32(ctx, self + CDE_MODE_LAYER)), 0xC6, self + CDE_MODE_TEXT0);
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, q78_g3_elem(g_u32(ctx, self + CDE_MODE_LAYER)), 0xC7, self + CDE_MODE_TEXT1);
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, q78_g3_elem(g_u32(ctx, self + CDE_MODE_LAYER)), 0xC8, self + CDE_MODE_TEXT3);
        }
    }
    /* status layer 0x42; in modes 1..4 the status text is element 0x47 */
    g_w32(ctx, self + CDE_STATUS_LAYER, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + CDE_PACKAGE), 0x42, 1));
    {
        const u32 m = g_u32(ctx, self + CDE_MODE);
        if ((m == 4 || m == 3 || m == 1 || m == 2) && g_u32(ctx, self + CDE_STATUS_LAYER) != 0)
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, q78_g3_elem(g_u32(ctx, self + CDE_STATUS_LAYER)), 0x47, self + CDE_STATUS_TEXT);
    }
    {
        /* the deck card view */
        u32 view = guest_call(ctx, PSO3_Heap_Alloc_80134514, SIZEOF_DECKCARDVIEW);
        if (view != 0) view = guest_call(ctx, PSO3_DeckCardView_Ctor, view, self, g_u32(ctx, self + SUBDECK_OWNED_COUNTS), g_u32(ctx, self + SUBDECK_PAD_SLOT));
        g_w32(ctx, self + CDE_CARD_VIEW, view);
    }
    if (g_u32(ctx, self + CDE_CARD_VIEW) != 0) {
        guest_call(ctx, PSO3_TCardDetailPage_ApplyCardSpriteFlags_Thunk, g_u32(ctx, self + CDE_CARD_VIEW));
        if (g_u32(ctx, self + CDE_STATUS_LAYER) != 0) {
            const u32 sprite = q78_g3_elem(guest_call(ctx, PSO3_Object_GetField24IfFlag, g_u32(ctx, self + CDE_CARD_VIEW)));
            guest_call(ctx, PSO3_LayoutElem_SetAeSprite, g_u32(ctx, self + CDE_STATUS_LAYER) + AE_ELEM, 0x46, sprite, 0);
        }
    }
    /* with a deck: build the icon panel and refresh it from the deck */
    if (g_u32(ctx, self + CDE_DECK) != 0) {
        u32 icon = guest_call(ctx, PSO3_Heap_Alloc_80134514, SIZEOF_DECKINFO);
        if (icon != 0) icon = guest_call(ctx, PSO3_TAeIconDeckInfo_Ctor, icon, self, 1);
        g_w32(ctx, self + CDE_ICON_PANEL, icon);
        if (g_u32(ctx, self + CDE_ICON_PANEL) != 0) {
            guest_call(ctx, PSO3_DeckInfoPanel_Refresh, g_u32(ctx, self + CDE_ICON_PANEL), g_u32(ctx, self + CDE_DECK), 1);
            if (g_u32(ctx, self + CDE_ICON_PANEL) != 0) guest_call(ctx, PSO3_Object_Set130Bit1, g_u32(ctx, self + CDE_ICON_PANEL));
        }
    }
    {
        /* measure the card bar: the width between two transformed points is stored as the animation speed (+0xD00) */
        const u32 layer = g_u32(ctx, self + CDE_BAR_LAYER);
        const u32 tex = g_u32(ctx, CDE_CARD_SLOT_ELEMS);
        guest_call(ctx, PSO3_TAeLayer_DrawTransformed_8024ED4C, layer + AE_ELEM, tex, sp + 8);
    }
    set_fpr(ctx, 1, g_f32(ctx, sp + 0x18));
    set_fpr(ctx, 0, g_f32(ctx, sp + 0x0C));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[0]));
    guest_call(ctx, PSO3_fabs);
    ctx->fpr[0] = (float)ctx->fpr[1];
    write_f32(ctx, self + CDE_ANIM_SPEED, ctx->fpr[0]);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 80282018 PSO3_TCDeckEdit_AnimateCardBarToEntry (265 instructions). State machine (+0x255C 5..9) scrolling the card bar towards the current entry, then re-lays out the 0x18 visible cards. */
void port_TCDeckEdit_AnimateCardBarToEntry(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[30] = self;
    const s32 st = (s32)g_u32(ctx, self + CDE_ANIM_STATE);
    /* state 7: jump the bar back four slots */
    if (st == 7) {
        s32 v = (s32)g_u32(ctx, self + CDE_SCROLL) / 4;
        if (v == 0) {
            guest_call(ctx, PSO3_TCDeckEdit_Set255C, self, 0);
            goto done;
        }
        g_w32(ctx, self + CDE_SCROLL, 0);
        guest_call(ctx, PSO3_TCDeckEdit_SetCurrentEntry, self, g_u32(ctx, self + CDE_ENTRY) - 4);
        guest_call(ctx, PSO3_TCDeckEdit_Set255C, self, 9);
        g_w32(ctx, self + CDE_FLAGS_2558, g_u32(ctx, self + CDE_FLAGS_2558) | 0x800);
        goto done;
    }
    /* state 8: jump the bar forward four slots */
    if (st == 8) {
        u32 fl = guest_call(ctx, PSO3_Gx_Flush2, g_u32(ctx, self + DECKEDIT_ENTRY_COUNT) - 5);
        s32 r3 = (s32)fl / 4;
        u32 r4 = (u32)r3 << 2;
        s32 a = (s32)r4 / 4;
        s32 b = (s32)g_u32(ctx, self + CDE_SCROLL) / 4;
        ctx->gpr[3] = (u32)a;
        ctx->gpr[4] = r4;
        if (a == b) {
            guest_call(ctx, PSO3_TCDeckEdit_Set255C, self, 0);
            goto done;
        }
        g_w32(ctx, self + CDE_SCROLL, r4);
        guest_call(ctx, PSO3_TCDeckEdit_SetCurrentEntry, self, g_u32(ctx, self + CDE_ENTRY) + 4);
        guest_call(ctx, PSO3_TCDeckEdit_Set255C, self, 9);
        g_w32(ctx, self + CDE_FLAGS_2558, g_u32(ctx, self + CDE_FLAGS_2558) | 0x800);
        goto done;
    }
    /* states 5 / 6: scroll the bar right / left by animating the progress value toward 1.0 */
    if (st == 5 || st == 6) {
        set_fpr(ctx, 1, g_f32(ctx, self + CDE_ANIM_PROGRESS));
        if (guest_call(ctx, PSO3_Float_InOpenRange) != 0 && g_u32(ctx, self + CDE_BAR) != 0) {
            u32 r0;
            if (guest_call(ctx, PSO3_TCDeckEdit_Is255C, self, 5) != 0) r0 = g_u32(ctx, self + CDE_SCROLL) + 4;
            else r0 = g_u32(ctx, self + CDE_SCROLL) - 4;
            s32 q = (s32)r0 / 4;
            u32 bar = g_u32(ctx, self + CDE_BAR);
            set_fpr(ctx, 1, g_f32(ctx, CDE_BAR_STEP));
            guest_call(ctx, PSO3_AnimBar_SetTarget, bar, (u32)q);
        }
        {
            double f0;
            if ((s32)g_u32(ctx, self + CDE_ANIM_STATE) == 5) f0 = read_f64(ctx, CDE_F64_MINUS_1);
            else f0 = read_f64(ctx, CDE_F64_PLUS_1);
            set_fpr(ctx, 4, g_f32(ctx, CDE_BAR_STEP));
            set_fpr(ctx, 2, (float)f0);
            set_fpr(ctx, 3, g_f32(ctx, self + CDE_ANIM_SPEED));
            set_fpr(ctx, 0, g_f32(ctx, self + CDE_ANIM_PROGRESS));
            set_fpr(ctx, 1, g_f32(ctx, CDE_F32_ZERO));
            fmadds_to_fpr(ctx, 0, 4, 3, 0);
            write_f32(ctx, self + CDE_ANIM_PROGRESS, ctx->fpr[0]);
            set_fpr(ctx, 0, g_f32(ctx, self + CDE_ANIM_PROGRESS));
            u32 card = g_u32(ctx, self + CDE_BAR_LAYER);
            set_fpr(ctx, 2, (float)(ctx->fpr[2] * ctx->fpr[0]));
            guest_call(ctx, PSO3_CardObj_SetXY18_8024F2E0, card + AE_ELEM);
        }
        {
            set_fpr(ctx, 2, g_f32(ctx, self + CDE_ANIM_SPEED));
            set_fpr(ctx, 1, g_f32(ctx, self + CDE_ANIM_PROGRESS));
            set_fpr(ctx, 0, g_f32(ctx, CDE_F32_ONE));
            set_fpr(ctx, 1, (float)(ctx->fpr[2] - ctx->fpr[1]));
            if (ctx->fpr[1] > ctx->fpr[0]) goto done; /* fcmpo; bgt */
        }
        if (guest_call(ctx, PSO3_TCDeckEdit_Is255C, self, 5) != 0) g_w32(ctx, self + CDE_SCROLL, g_u32(ctx, self + CDE_SCROLL) + 4);
        else g_w32(ctx, self + CDE_SCROLL, g_u32(ctx, self + CDE_SCROLL) - 4);
        {
            s32 round = (s32)guest_call(ctx, PSO3_Object_RoundUpD34To4, self);
            s32 cur = (s32)g_u32(ctx, self + CDE_SCROLL);
            if (cur < 0) g_w32(ctx, self + CDE_SCROLL, (u32)(cur + round));
            else if (!(round > cur)) g_w32(ctx, self + CDE_SCROLL, (u32)(cur - round));
        }
        set_fpr(ctx, 0, g_f32(ctx, CDE_F32_ZERO));
        write_f32(ctx, self + CDE_ANIM_PROGRESS, ctx->fpr[0]);
        guest_call(ctx, PSO3_CardObj_ApplyDisplayAndAe, g_u32(ctx, self + CDE_BAR_LAYER) + AE_ELEM);
        guest_call(ctx, PSO3_TCDeckEdit_Set255C, self, 9);
        g_w32(ctx, self + CDE_FLAGS_2558, g_u32(ctx, self + CDE_FLAGS_2558) | 0x800);
        /* the step finished: move the bar one slot, reset the progress, ask for a re-layout */
        /* falls through to the layout pass (80282268) */
    } else if (st != 9) {
        goto done;
    }
    /* 80282268: layout pass */
    /* layout pass: first reset all 0x2F0 card objects */
    ctx->gpr[31] = 0;
    ctx->gpr[29] = 0;
    do {
        u32 p = g_u32(ctx, self + ctx->gpr[29] + CDE_CARD_TABLE);
        ctx->gpr[3] = p;
        if (p != 0) guest_call(ctx, PSO3_Object_Set32Two, p);
        ctx->gpr[31] += 1;
        ctx->gpr[29] += 4;
    } while ((s32)ctx->gpr[31] < 0x2F1);
    /* then place the 0x18 visible cards (slot index in r31); empty slots clear their element */
    ctx->gpr[28] = 1;
    ctx->gpr[31] = 0;
    ctx->gpr[29] = 0;
    do {
        ctx->gpr[27] = g_u32(ctx, self + CDE_SCROLL) + ctx->gpr[31] - 8;
        ctx->gpr[26] = guest_call(ctx, PSO3_Table1904_GetByCardIndex, self, ctx->gpr[27]);
        const u32 card = ctx->gpr[26];
        if ((g_u32(ctx, self + CDE_FLAGS_2558) & 0x2000) == 0 && card != 0) {
            if ((s32)ctx->gpr[31] >= 4 && (s32)ctx->gpr[31] < 0x14) {
                if ((s32)g_u32(ctx, self + CDE_MODE) == 3) {
                    s32 w = (s32)guest_call(ctx, PSO3_LiveCard_GetWheelPosition, card);
                    if (w > 0) guest_call(ctx, PSO3_AuctionUi_EnsureLayers_ThunkA, card);
                    else guest_call(ctx, PSO3_AuctionUi_EnsureLayers_ThunkB, card);
                } else {
                    guest_call(ctx, PSO3_AuctionUi_EnsureLayers_ThunkA, card);
                }
            } else {
                guest_call(ctx, PSO3_Object_Set32Two, card);
            }
            if (guest_call(ctx, PSO3_TCCAeObjCardBase_Get_2C, card) != 0) {
                u32 sub = guest_call(ctx, PSO3_TCCAeObjCardBase_Get_2C, card);
                u32 r3 = sub ? sub + AE_ELEM : sub;
                ctx->gpr[3] = r3;
                u32 r6 = g_u32(ctx, self + CDE_BAR_LAYER);
                u32 r4 = g_u32(ctx, CDE_CARD_SLOT_ELEMS + ctx->gpr[29]);
                guest_call(ctx, PSO3_LayoutElem_SetKind4, r6 + AE_ELEM, r4, r3, 0);
            }
            ctx->gpr[28] = 1;
        } else {
            if (card != 0) guest_call(ctx, PSO3_Object_Set32Two, card);
            u32 r5 = g_u32(ctx, self + CDE_BAR_LAYER);
            u32 r4 = g_u32(ctx, CDE_CARD_SLOT_ELEMS + ctx->gpr[29]);
            guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, r5 + AE_ELEM, r4);
            if (ctx->gpr[28] != 0) {
                u32 r3 = g_u32(ctx, self + DECKEDIT_ENTRY_COUNT);
                if (ctx->gpr[27] == r3 + 1) g_w32(ctx, self + CDE_FIRST_SLOT, ctx->gpr[31]);
            }
            ctx->gpr[28] = 0;
        }
        ctx->gpr[31] += 1;
        ctx->gpr[29] += 4;
    } while ((s32)ctx->gpr[31] < 0x18);
    /* back to idle; step the entry back until it is valid, then refresh the help panel and the bar */
    guest_call(ctx, PSO3_TCDeckEdit_Set255C, self, 0);
    while (guest_call(ctx, PSO3_TCDeckEdit_GetCurrentEntry_Thunk2, self) != 0) {
        if (guest_call(ctx, PSO3_Object_Check2560Equals, self, 0) != 0) break;
        guest_call(ctx, PSO3_TCDeckEdit_SetCurrentEntry, self, g_u32(ctx, self + CDE_ENTRY) - 1);
    }
    guest_call(ctx, PSO3_TCardHelpPanel_RefreshForEntry, self);
    {
        u32 bar = g_u32(ctx, self + CDE_BAR);
        ctx->gpr[3] = bar;
        if (bar != 0) {
            s32 q = (s32)g_u32(ctx, self + CDE_SCROLL) / 4;
            set_fpr(ctx, 1, g_f32(ctx, CDE_BAR_STEP));
            guest_call(ctx, PSO3_AnimBar_SetTarget, bar, (u32)q);
        }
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

/** 8028243C PSO3_TCDeckEdit_UpdateStatusText (228 instructions). Updates the deck editor's card-bar texts and the status text/color for the current mode. */
void port_TCDeckEdit_UpdateStatusText(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* finish the bar animation and refresh the help panel; nothing more without a status layer */
    guest_call(ctx, PSO3_TCDeckEdit_AnimateCardBarToEntry, self);
    guest_call(ctx, PSO3_TCardHelpPanel_RefreshForEntry, self);
    if (g_u32(ctx, self + CDE_STATUS_LAYER) == 0) goto done;
    /* show or clear the two status arrows (elements 0x45 / 0x44) */
    if (guest_call(ctx, PSO3_Object_CheckIndexAtLeast4, self) != 0)
        guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + CDE_STATUS_LAYER) + AE_ELEM, 0x45, 0x19);
    else
        guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + CDE_STATUS_LAYER) + AE_ELEM, 0x45);
    if (guest_call(ctx, PSO3_CardSlot_IsNextPlayable, self) != 0)
        guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + CDE_STATUS_LAYER) + AE_ELEM, 0x44, 0x1A);
    else
        guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + CDE_STATUS_LAYER) + AE_ELEM, 0x44);
    {
        /* status text and colour for modes 0 and 2 */
        const u32 mode = g_u32(ctx, self + CDE_MODE);
        if (mode == 0) {
            const u32 flags = g_u32(ctx, self + CDE_FLAGS_2558);
            if (flags & 0x100u) {
                g_w32(ctx, self + CDE_STATUS_TEXT, guest_call(ctx, PSO3_Text27_GetOrDefault, 0x45));
                g_w32(ctx, self + CDE_STATUS_COLOUR, COLOUR_ARGB_RED);
            } else if (flags & 0x4000u) {
                g_w32(ctx, self + CDE_STATUS_TEXT, guest_call(ctx, PSO3_Text27_GetOrDefault, 0x46));
                g_w32(ctx, self + CDE_STATUS_COLOUR, COLOUR_ARGB_RED);
            } else if (flags & 0x80u) {
                g_w32(ctx, self + CDE_STATUS_TEXT, guest_call(ctx, PSO3_Text27_GetOrDefault, 0x44));
                g_w32(ctx, self + CDE_STATUS_COLOUR, COLOUR_ARGB_RED);
            } else {
                g_w32(ctx, self + CDE_STATUS_TEXT, guest_call(ctx, PSO3_Text27_GetOrDefault, 0x43));
                g_w32(ctx, self + CDE_STATUS_COLOUR, COLOUR_ARGB_DARK_GREY);
            }
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, q78_g3_elem(g_u32(ctx, self + CDE_STATUS_LAYER)), 0x47, self + CDE_STATUS_TEXT);
        } else if (mode == 2) {
            int special = 0;
            if (guest_call(ctx, PSO3_TCDeckEdit_GetCurrentEntry, self, sp + 8) != 0) {
                const u32 half = guest_call(ctx, PSO3_Object_GetSignedHalf1cB, g_u32(ctx, sp + 8));
                if (guest_call(ctx, PSO3_List_ContainsShort, self, (u32)(s32)(s16)half) != 0) special = 1;
            }
            if (special) {
                g_w32(ctx, self + CDE_STATUS_TEXT, guest_call(ctx, PSO3_Text27_GetOrDefault, 0x57));
                g_w32(ctx, self + CDE_STATUS_COLOUR, COLOUR_ARGB_YELLOW);
            } else {
                g_w32(ctx, self + CDE_STATUS_TEXT, guest_call(ctx, PSO3_Text27_GetOrDefault, 0x43));
                g_w32(ctx, self + CDE_STATUS_COLOUR, COLOUR_ARGB_DARK_GREY);
            }
        }
    }
    {
        const u32 mode = g_u32(ctx, self + CDE_MODE);
        /* modes 3 and 0/1: the count text ("n/m" or the level) in the shared text box */
        if (mode == 3) {
            guest_call(ctx, SDK_memset, self + CDE_STATUS_BUF, 0, 0x20);
            const u32 text = guest_call(ctx, PSO3_Text27_GetOrDefault, 0x0F);
            ctx->cr &= ~0x02000000u;   /* crclr cr1eq: no float varargs */
            guest_call(ctx, SDK_snprintf, self + CDE_STATUS_BUF, 0x1F, CDE_FMT_COUNT_ADDR, text,
                       g_u32(ctx, self + SUBDECK_ENTRY_CURRENT), g_u32(ctx, self + DECKEDIT_ENTRY_COUNT));
            g_w32(ctx, CDE_STATIC_TEXTBOX, self + CDE_STATUS_BUF);
            g_w32(ctx, CDE_STATIC_TEXTBOX_COLOUR, COLOUR_ARGB_DARK_GREY);
            const u32 idx = (g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) != 0 && g_u32(ctx, self + CDE_MODE) == 3) ? 0x48 : 0x43;
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, q78_g3_elem(g_u32(ctx, self + CDE_STATUS_LAYER)), idx, CDE_STATIC_TEXTBOX);
        } else if (mode == 0 || mode == 1) {
            u32 level;
            if (g_u32(ctx, self + CDE_DECK) != 0) level = guest_call(ctx, PSO3_Object_GetAc, g_u32(ctx, self + CDE_DECK));
            else level = g_u32(ctx, self + CDE_LEVEL_FALLBACK);
            ctx->gpr[30] = level;
            const u32 text = guest_call(ctx, PSO3_Text27_GetOrDefault, 0x0E);
            ctx->cr &= ~0x02000000u;   /* crclr cr1eq: no float varargs */
            guest_call(ctx, SDK_sprintf, self + CDE_STATUS_BUF, CDE_FMT_LEVEL_ADDR, text, level - 1, 0x1E);
            g_w32(ctx, CDE_STATIC_TEXTBOX, self + CDE_STATUS_BUF);
            if ((s32)level == 0x1F) g_w32(ctx, CDE_STATIC_TEXTBOX_COLOUR, COLOUR_ARGB_BLUE);
            else g_w32(ctx, CDE_STATIC_TEXTBOX_COLOUR, COLOUR_ARGB_RED);
            const u32 idx = (g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) != 0 && g_u32(ctx, self + CDE_MODE) == 3) ? 0x48 : 0x43;
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, q78_g3_elem(g_u32(ctx, self + CDE_STATUS_LAYER)), idx, CDE_STATIC_TEXTBOX);
        }
    }
done:
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TCCAeObjDeck fields. */
enum {
    REC_SHORT_JP = 0xB4,           /* card record: short name, two-byte font (as in ui/card_info_panel.c) */
    DECKOBJ_CARD_ID = 0xA8,        /* s16: the shown card */
    DECK_NAME = 0x24,              /* char[0x19] deck title */
    DECKOBJ_COUNT = 0xAC,          /* number of cards in the deck */
    DECK_DATE = 0xB0,              /* date of the deck: u16, u8, u8 */
    DECKOBJ_LAYER = 0xB8,          /* the Ae layer that shows the texts */
    DECKOBJ_SUMMARY_BUF = 0xBC,    /* 0xD3 byte summary text */
    DECKOBJ_SUMMARY_LEN = 0xD3,
    DECKOBJ_ALT = 0x20,            /* 0: first summary text, else the second */
    DECKOBJ_BOX_COUNT = 0x190,     /* text box records: +0 text, +4 colour, +8 flags (0x10 apart) */
    DECKOBJ_BOX_MODE = 0x1A0,
    DECKOBJ_BOX_C = 0x1B0,
    DECKOBJ_BOX_D = 0x1C0,
    DECKOBJ_BOX_NAME = 0x1D0,
    DECKOBJ_COUNTERS = 0x1E0,      /* 0x12 u32 stat counters */
    DECKOBJ_COUNTER_NUM = 0x12,
    DECKOBJ_SUMS = 0x214,          /* three sums of counters, then the copy of +0xAC at +0x224 */
    DECKOBJ_COUNTER_TEXT = 0x228,  /* 0x12 strings of 16 bytes */
    DECKOBJ_TEXT_MODE_A = DECKOBJ_COUNTER_TEXT + 13 * 16,   /* counter text 13 */
    DECKOBJ_TEXT_MODE_B = DECKOBJ_COUNTER_TEXT + 14 * 16,
    DECKOBJ_TEXT_C = DECKOBJ_COUNTER_TEXT + 15 * 16,
    DECKOBJ_TEXT_D = DECKOBJ_COUNTER_TEXT + 16 * 16,
    DECKOBJ_TEXT_COUNT = DECKOBJ_COUNTER_TEXT + 17 * 16,    /* counter text 17 */
    DECKOBJ_COLOUR_READY = -0x3BF4,   /* small data: byte, the colour below is initialised */
    DECKOBJ_COLOUR = -0x3BF8      /* small data: the colour of the count texts */
};
#define FMT_PAD2D CONST_POOL_BELOW(0x3120)   /* "%2d" */

/** 802EB65C PSO3_TCCAeObjDeck_RefreshSummaryText (266 instructions). Sums the stat counters, formats them, sets the layout text boxes and the card summary text. */
void port_TCCAeObjDeck_RefreshSummaryText(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0xE0);
    u32 rec, elem, r;
    s32 i;
    ctx->gpr[30] = self;
    /* the three sums of the stat counters */
    g_w32(ctx, self + DECKOBJ_SUMS, g_u32(ctx, self + DECKOBJ_COUNTERS) + (g_u32(ctx, self + 0x1E4) + g_u32(ctx, self + 0x1E8) + g_u32(ctx, self + 0x1EC) + g_u32(ctx, self + 0x1F0)));
    g_w32(ctx, self + DECKOBJ_SUMS + 4, g_u32(ctx, self + 0x1F4) + (g_u32(ctx, self + 0x1F8) + g_u32(ctx, self + 0x1FC) + g_u32(ctx, self + 0x200)));
    g_w32(ctx, self + DECKOBJ_SUMS + 8, g_u32(ctx, self + 0x204) + (g_u32(ctx, self + 0x208) + g_u32(ctx, self + 0x20C) + g_u32(ctx, self + 0x210)));
    g_w32(ctx, self + DECKOBJ_SUMS + 0x10, g_u32(ctx, self + DECKOBJ_COUNT));
    /* format each counter as "%2d" (the last one minus 1) */
    for (i = 0; i < DECKOBJ_COUNTER_NUM; i++) {
        u32 value = g_u32(ctx, self + DECKOBJ_COUNTERS + (u32)i * 4);
        ctx->gpr[31] = (u32)i; ctx->gpr[28] = (u32)i * 4; ctx->gpr[29] = (u32)i * 16;
        if (i == 0x11) value -= 1;
        r = guest_call(ctx, SDK_sprintf, self + DECKOBJ_COUNTER_TEXT + (u32)i * 16, FMT_PAD2D, value);
    }
    ctx->gpr[31] = 0x12; ctx->gpr[28] = 0x48; ctx->gpr[29] = 0x120;
    ctx->gpr[3] = r;
    /* first call: initialise the shared colour (light red) */
    if ((s8)g_u8(ctx, SMALL_DATA(DECKOBJ_COLOUR_READY)) == 0) {
        ctx->gpr[3] = COLOUR_ARGB_LIGHT_RED;                       /* lis -1; addi 0x5555 */
        g_w8(ctx, SMALL_DATA(DECKOBJ_COLOUR_READY), 1);
        g_w32(ctx, SMALL_DATA(DECKOBJ_COLOUR), COLOUR_ARGB_LIGHT_RED);
    }
    /* with a layer: point its text boxes at the formatted texts (the colour is white when the deck is full) */
    if (g_u32(ctx, self + DECKOBJ_LAYER) != 0) {
        u32 v;
        g_w32(ctx, self + DECKOBJ_BOX_COUNT, self + DECKOBJ_TEXT_COUNT);
        v = guest_call(ctx, PSO3_TCCAeObjDeck_IsDeckFull, self) != 0 ? 0xFFFFFFFFu : g_u32(ctx, SMALL_DATA(DECKOBJ_COLOUR));
        g_w32(ctx, self + DECKOBJ_BOX_COUNT + 4, v);
        elem = g_u32(ctx, self + DECKOBJ_LAYER); if (elem) elem += AE_ELEM;
        guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, elem, 0x5E, self + DECKOBJ_BOX_COUNT);
        v = g_u32(ctx, self + DECKOBJ_ALT) == 0 ? self + DECKOBJ_TEXT_MODE_A : self + DECKOBJ_TEXT_MODE_B;
        g_w32(ctx, self + DECKOBJ_BOX_MODE, v);
        elem = g_u32(ctx, self + DECKOBJ_LAYER); if (elem) elem += AE_ELEM;
        guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, elem, 0x5D, self + DECKOBJ_BOX_MODE);
        g_w32(ctx, self + DECKOBJ_BOX_C, self + DECKOBJ_TEXT_C);
        elem = g_u32(ctx, self + DECKOBJ_LAYER); if (elem) elem += AE_ELEM;
        guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, elem, 0x5C, self + DECKOBJ_BOX_C);
        g_w32(ctx, self + DECKOBJ_BOX_D, self + DECKOBJ_TEXT_D);
        elem = g_u32(ctx, self + DECKOBJ_LAYER); if (elem) elem += AE_ELEM;
        guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, elem, 0x5B, self + DECKOBJ_BOX_D);
        g_w32(ctx, self + DECKOBJ_BOX_NAME, self + DECK_NAME);
        v = guest_call(ctx, PSO3_TCCAeObjDeck_IsDeckFull, self) != 0 ? 0xFFFFFFFFu : g_u32(ctx, SMALL_DATA(DECKOBJ_COLOUR));
        g_w32(ctx, self + DECKOBJ_BOX_NAME + 4, v);
        g_w32(ctx, self + DECKOBJ_BOX_NAME + 8, g_u32(ctx, self + DECKOBJ_BOX_NAME + 8) | 0x20);
        elem = g_u32(ctx, self + DECKOBJ_LAYER); if (elem) elem += AE_ELEM;
        guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, elem, 0x5A, self + DECKOBJ_BOX_NAME);
    }
    /* summary text for the card: counters as digit words, formatted with text 0x3A or 0x3B */
    rec = guest_call(ctx, PSO3_CardTable_GetRecordById_8023D5C8, (u32)(s32)(s16)g_u32(ctx, self + DECKOBJ_CARD_ID));
    ctx->gpr[31] = rec;
    if (rec != 0) {
        u32 text;
        guest_call(ctx, SDK_memset, self + DECKOBJ_SUMMARY_BUF, 0, DECKOBJ_SUMMARY_LEN);
        for (i = 0; i < DECKOBJ_COUNTER_NUM; i++) {
            ctx->gpr[27] = (u32)i; ctx->gpr[28] = (u32)i * 4; ctx->gpr[29] = (u32)i * 8;
            guest_call(ctx, PSO3_Number_ToDigitWords, g_u32(ctx, self + DECKOBJ_COUNTERS + (u32)i * 4), sp + 0x30 + (u32)i * 8, 3, 1);
        }
        if (g_u32(ctx, self + DECKOBJ_ALT) == 0) {
            text = guest_call(ctx, PSO3_Text27_GetOrDefault, 0x3A);
            g_w32(ctx, sp + 8, sp + 0x40);
            g_w32(ctx, sp + 0xC, sp + 0x48);
            g_w32(ctx, sp + 0x10, sp + 0xA8);
            g_w32(ctx, sp + 0x14, sp + 0x78);
            g_w32(ctx, sp + 0x18, sp + 0x80);
            g_w32(ctx, sp + 0x1C, sp + 0x88);
            g_w32(ctx, sp + 0x20, sp + 0xB0);
            g_w32(ctx, sp + 0x24, g_u16(ctx, self + DECK_DATE));
            g_w32(ctx, sp + 0x28, g_u8(ctx, self + DECK_DATE + 2));
            g_w32(ctx, sp + 0x2C, g_u8(ctx, self + DECK_DATE + 3));
            guest_call(ctx, SDK_snprintf, self + DECKOBJ_SUMMARY_BUF, DECKOBJ_SUMMARY_LEN - 1, text, self + DECK_NAME, rec + REC_SHORT_JP, sp + 0x98, sp + 0x30, sp + 0x38);
        } else {
            text = guest_call(ctx, PSO3_Text27_GetOrDefault, 0x3B);
            g_w32(ctx, sp + 8, sp + 0x68);
            g_w32(ctx, sp + 0xC, sp + 0x70);
            g_w32(ctx, sp + 0x10, sp + 0xA8);
            g_w32(ctx, sp + 0x14, sp + 0x78);
            g_w32(ctx, sp + 0x18, sp + 0x80);
            g_w32(ctx, sp + 0x1C, sp + 0x88);
            g_w32(ctx, sp + 0x20, sp + 0xB0);
            g_w32(ctx, sp + 0x24, g_u16(ctx, self + DECK_DATE));
            g_w32(ctx, sp + 0x28, g_u8(ctx, self + DECK_DATE + 2));
            g_w32(ctx, sp + 0x2C, g_u8(ctx, self + DECK_DATE + 3));
            guest_call(ctx, SDK_snprintf, self + DECKOBJ_SUMMARY_BUF, DECKOBJ_SUMMARY_LEN - 1, text, self + DECK_NAME, rec + REC_SHORT_JP, sp + 0xA0, sp + 0x58, sp + 0x60);
        }
        /* set the layer texts by deck state */
        if (g_u32(ctx, self + DECKOBJ_LAYER) != 0) {
            if (guest_call(ctx, PSO3_TCCAeObjDeck_IsDeckFull, self) != 0)
                guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + DECKOBJ_LAYER) + AE_ELEM, 0x54, 0x18);
            else
                guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + DECKOBJ_LAYER) + AE_ELEM, 0x54, 0x19);
            if (g_u32(ctx, self + DECKOBJ_ALT) == 0)
                guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + DECKOBJ_LAYER) + AE_ELEM, 0x5F, 0x14);
            else
                guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + DECKOBJ_LAYER) + AE_ELEM, 0x5F, 0x16);
        }
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0xE0);
}

/* Deck validation. The result is a bitmask of DECKERR_ flags, or one of the early-exit codes. */
enum {
    DECK_SIZE = 0x1F,               /* cards in a deck */
    DECK_MAX_COPIES = 3,
    DECK_ID_LIMIT = 0x2F0,          /* card ids are below this */
    DECK_COUNTS_SIZE = 0xBC0,       /* u32 copy count per card id */
    DECK_REMOVED = 0xFFFF,          /* an id removed from the list */
    RECORD_KIND = 0x93,             /* card record: s8 kind (0xC / 0xD: not allowed in a deck) */
    RULES_NO_TYPE5 = 9,             /* rules object byte for the "no type 5 cards" rule */
    RULES_RARITY = 2,               /* rules object byte for the rarity rule */
    DECKERR_NONE_GIVEN = 1,         /* no ids / count 0 */
    DECKERR_BAD_ID = 2,             /* id out of range or without a record */
    DECKERR_SECOND_CHARACTER = 0x10,  /* a Story Character that is not first */
    DECKERR_HUNTER_ONLY = 0x20,     /* record type 2 in a deck of the other character kind */
    DECKERR_ARKZ_ONLY = 0x40,       /* record type 3 in a deck of the other character kind */
    DECKERR_NOT_OWNED = 0x80,       /* more copies than the player owns */
    DECKERR_TOO_MANY_COPIES = 0x100,
    DECKERR_FIRST_NOT_CHARACTER = 0x200,
    DECKERR_BASE_CHAR = 4,          /* species 0x23 / 0x24 card with a first card that is not a base character */
    DECKERR_NOT_USABLE = 8,         /* the first character cannot use this card */
    DECKERR_WRONG_SIZE = 0x800,
    DECKERR_FORBIDDEN_KIND = 0x80000
};

/** 8030B420 PSO3_Deck_Validate (216 instructions). Validates a deck of card ids (count per card, character/arkz rules, rule menu checks); returns an error bitmask (DECKERR_*) and optionally removes invalid entries. */
void port_Deck_Validate(CPUState* ctx) {
    if (!game_rules_deck_check()) { ctx->gpr[3] = 0; return; }   /* game rules 'deck_check off' (Episode III Plus) */
    const u32 player = ctx->gpr[3], ignoreOwned = ctx->gpr[4], ids = ctx->gpr[5];
    s32 n = (s32)ctx->gpr[6];                                                /* r21 */
    const u32 outList = ctx->gpr[7], outCount = ctx->gpr[8], dropInvalid = ctx->gpr[9];
    u32 saved[16];
    for (int k = 0; k < 16; k++) saved[k] = ctx->gpr[16 + k];
    const u32 sp = port_frame_enter(ctx, 0xC10);
    u32 flags = 0;                                                           /* r29 */
    u32 firstId = 0;                                                         /* r28 */
    s32 firstKind = -1;                                                      /* r27 */
    /* clear the per-card copy counters (a stack array indexed by card id) */
    const u32 counts = sp + 8;
    ctx->gpr[3] = guest_call(ctx, SDK_memset, counts, 0, DECK_COUNTS_SIZE);
    if (ids == 0 || n == 0) { ctx->gpr[3] = DECKERR_NONE_GIVEN; goto done; }
    /* check every card in the list */
    for (s32 i = 0; i < n; i++) {
        const u32 off = (u32)i * 2;                                          /* r17 */
        const s32 id = (s32)g_s16(ctx, ids + off);                           /* r25 */
        if (id <= -1 || id >= DECK_ID_LIMIT) { ctx->gpr[3] = DECKERR_BAD_ID; goto done; }
        const u32 rec = guest_call(ctx, PSO3_CardTable_GetRecordById_8023D5C8, (u32)id);               /* r31 */
        ctx->gpr[31] = rec;
        if (rec == 0) { ctx->gpr[3] = DECKERR_BAD_ID; goto done; }
        /* the first card must be a Story Character (record type 0 = Hunters, 1 = Arkz); validate it for the player */
        if (i == 0) {
            const s32 t = (s32)g_s8(ctx, rec + RECORD_TYPE);
            if (t != 0 && t != 1) { ctx->gpr[3] = DECKERR_FIRST_NOT_CHARACTER; goto done; }
            firstKind = (t != 0) ? 1 : 0;
            firstId = (u32)id;
            flags |= guest_call(ctx, PSO3_Deck_ValidateCharacter, (u32)id, player, ignoreOwned, ignoreOwned != 0 ? 2u : 0u);
        } else {
            const s32 t = (s32)g_s8(ctx, rec + RECORD_TYPE);
            if (t == 2) {
                if (firstKind != 0) { ctx->gpr[3] = DECKERR_HUNTER_ONLY; goto done; }
            } else if (t == 3) {
                if (firstKind != 1) { ctx->gpr[3] = DECKERR_ARKZ_ONLY; goto done; }
            } else if (t >= 0 && t < 2) {
                ctx->gpr[3] = DECKERR_SECOND_CHARACTER; goto done;
            }
            /* later cards: a base-character check or a "usable by this character" check */
            const s32 h = (s32)g_s16(ctx, rec + RECORD_SPECIES);
            if (h == 0x23 || h == 0x24) {
                if (guest_call(ctx, PSO3_Card_IsBaseCharId29b, firstId) == 0) flags |= DECKERR_BASE_CHAR;
            } else {
                const u32 bc = guest_call(ctx, PSO3_GetBattleController4414_8022B82C);
                if (guest_call(ctx, PSO3_Card_IsUsableByChar, bc, (u32)id, firstId) == 0) flags |= DECKERR_NOT_USABLE;
            }
        }
        {
            /* count the copies of this card: at most 3, and not more than owned (unless ignoreOwned) */
            const u32 slot = counts + ((u32)id << 2);
            const u32 c = g_u32(ctx, slot) + 1;
            g_w32(ctx, slot, c);
            if ((s32)c > DECK_MAX_COPIES) flags |= DECKERR_TOO_MANY_COPIES;
            if (ignoreOwned == 0) {
                const u32 have = guest_call(ctx, PSO3_BattleStats_GetCardCount, player, (u32)id);
                if ((s32)g_u32(ctx, slot) > (s32)have) flags |= DECKERR_NOT_OWNED;
            }
        }
        {
            /* forbidden kinds: flag it, optionally drop the id, and add it to the output list once */
            const s32 k = (s32)g_s8(ctx, rec + RECORD_KIND);
            if (k == 0xC || k == 0xD) {
                if (i == 0) flags |= DECKERR_FIRST_NOT_CHARACTER;
                flags |= DECKERR_FORBIDDEN_KIND;
                if (dropInvalid != 0) g_w16(ctx, ids + off, DECK_REMOVED);
                if (outList != 0 && outCount != 0) {
                    const s32 cnt = (s32)g_u32(ctx, outCount);
                    int found = 0;
                    if (cnt > 0) {
                        for (s32 j = 0; j < cnt; j++) {
                            if (id == (s32)g_s16(ctx, outList + (u32)j * 2)) { found = 1; break; }
                        }
                    }
                    if (!found) {
                        g_w16(ctx, outList + ((u32)cnt << 1), (u16)id);
                        g_w32(ctx, outCount, g_u32(ctx, outCount) + 1);
                    }
                }
            }
        }
    }
    {
        /* close the gaps left by removed ids (move the later ids down, shrink n) */
        u32 tail = (u32)n << 1;                                              /* r4 */
        s32 pos = 0;                                                         /* r8 */
        u32 posOff = 0;                                                      /* r3 */
        while (n > pos) {
            if ((s32)g_s16(ctx, ids + posOff) != -1) {
                pos++;
                posOff += 2;
                continue;
            }
            const s32 last = n - 1;
            if (pos < last) {
                u32 p = (u32)pos << 1;
                for (s32 k = 0; k < last - pos; k++) {
                    const u32 q = ids + p;
                    const u16 v = (u16)g_s16(ctx, q + 2);
                    g_w16(ctx, q, v);
                    p += 2;
                }
            }
            g_w16(ctx, ids + (tail - 2), DECK_REMOVED);
            tail -= 2;
            n--;
        }
    }
    if (n != DECK_SIZE) flags |= DECKERR_WRONG_SIZE;
    {
        /* the current rule menu may forbid more (type 5 cards, rarity) */
        const u32 rules1 = guest_call(ctx, PSO3_RuleMenu_GetCurrentRules);
        flags |= guest_call(ctx, PSO3_Deck_CheckRuleNoType5, (u32)(s32)g_s8(ctx, rules1 + RULES_NO_TYPE5), ids, (u32)n);
        const u32 rules2 = guest_call(ctx, PSO3_RuleMenu_GetCurrentRules);
        flags |= guest_call(ctx, PSO3_Deck_CheckRuleRarity, (u32)(s32)g_s8(ctx, rules2 + RULES_RARITY), ids, (u32)n);
    }
    ctx->gpr[3] = flags;
done:
    for (int k = 0; k < 16; k++) ctx->gpr[16 + k] = saved[k];
    port_frame_leave(ctx, 0xC10);
}

/* TAeViewCardImage (self) fields. */
enum {
    AECI_CARD_ID = 0x1C,        /* s16 */
    AECI_LAYER_0 = 0x20,        /* four layers created by TAeLayer_CreateWithFlags: +0x20, +0x24, +0x28, +0x2C */
    AECI_LAYER_SPRITE = 0x24,
    AECI_LAYER_28 = 0x28,
    AECI_LAYER_TEXT = 0x2C,
    AECI_ALPHA = 0x30,          /* f32 fade 0..1 */
    AECI_HEADER_BUF = 0x34,     /* 0x40 byte buffer */
    AECI_DESC_BUF = 0x74,       /* 0x28 byte buffer */
    AECI_FRAME_COUNT = 0x9C,
    AECI_NUMBER_TEXT = 0xA0,    /* text box pointers: -> the number buffer */
    AECI_NAME_TEXT = 0xB0,
    AECI_DESC_TEXT = 0xC0,
    AECI_NUMBER_BUF = 0xD0,     /* 0xC byte buffer */
    AECI_FLAGS = 0xDC,
    AECI_FLAG_READY = 1,        /* all textures loaded */
    AECI_FLAG_PLAIN = 2,        /* set when mode == 0 */
    AECI_FLAG_AE_RAISED = 4,    /* the Ae effect is in its raised state */
    AECI_READY_FRAMES = 3
};
#define AECI_PARTICLE_CTRL_A G_AECI_PARTICLE_CTRL_A   /* 4 words, copied to the stack */
#define AECI_PARTICLE_CTRL_B G_AECI_PARTICLE_CTRL_B
#define AECI_TEXT_NO_DASH G_AECI_TEXT_NO_DASH      /* "No. - " */
#define AECI_FMT_NUMBER G_AECI_FMT_NUMBER        /* "No.%s" */
#define AECI_FMT_NAME_DESC G_AECI_FMT_NAME_DESC     /* "%s %s" */
#define AECI_ELEM_IDS G_AECI_ELEM_IDS          /* three layout element ids: number, name, description */
#define AECI_F32_FADE_START CONST_POOL_BELOW(0x2B84)   /* f32 0.0 */
#define AECI_F32_FADE_MAX CONST_POOL_BELOW(0x2B80)     /* f32 1.0 */
#define AECI_F32_FADE_STEP CONST_POOL_BELOW(0x2B7C)    /* f32 0.1 */
#define AECI_F32_RAISED CONST_POOL_BELOW(0x2B88)       /* f32 2.0 */

/** 80312BB0 PSO3_CardObj_ResetAeAndSetFlags (34 instructions). Resets the Ae effect (clear flags, F30 = f32 2.0) if flag 4 is set, else sets flag 0x20 on it and marks flag 4. */
void port_CardObj_ResetAeAndSetFlags(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    u32 obj = g_u32(ctx, self + AECI_LAYER_TEXT);
    ctx->gpr[3] = obj;
    if (obj != 0) {
        /* raised: reset the effect (clear the Ae flags, set value F30) and clear the flag */
        if (g_u32(ctx, self + AECI_FLAGS) & AECI_FLAG_AE_RAISED) {
            guest_call(ctx, PSO3_CardObj_ApplyDisplayAndAe, obj + AE_ELEM);
            guest_call(ctx, PSO3_AeFlags4_ClearE0, g_u32(ctx, self + AECI_LAYER_TEXT) + AE_ELEM);
            set_fpr(ctx, 1, g_f32(ctx, AECI_F32_RAISED));
            guest_call(ctx, PSO3_Ae_SetF30_8024F298, g_u32(ctx, self + AECI_LAYER_TEXT) + AE_ELEM);
            g_w32(ctx, self + AECI_FLAGS, g_u32(ctx, self + AECI_FLAGS) & ~(u32)AECI_FLAG_AE_RAISED);
        } else {
            /* not raised: set flag 0x20 on the layer and remember it */
            guest_call(ctx, PSO3_CardObjFlags_Set20_8024F244, obj + AE_ELEM);
            g_w32(ctx, self + AECI_FLAGS, g_u32(ctx, self + AECI_FLAGS) | AECI_FLAG_AE_RAISED);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80312DB4 PSO3_TAeViewCardImage_SetCardText (170 instructions). Refreshes the card-image Ae state and builds/sets its three text boxes (name/number, description, header). */
void port_TAeViewCardImage_SetCardText(CPUState* ctx) {
    const u32 self = ctx->gpr[3], id = ctx->gpr[4], a5 = ctx->gpr[5], mode = ctx->gpr[6];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    u32 rec, elem, r;
    ctx->gpr[28] = self; ctx->gpr[29] = id; ctx->gpr[30] = a5; ctx->gpr[31] = mode;
    /* nothing to do while the card textures are not ready (returns 0) */
    r = guest_call(ctx, PSO3_TAeViewCardImage_AreResourcesReady, self, id, a5, mode);
    if (r == 0) { ctx->gpr[3] = r; goto done; }
    /* restart the fade: clear the ready flag, mode 0 sets the plain flag */
    g_w32(ctx, self + AECI_FLAGS, g_u32(ctx, self + AECI_FLAGS) & 0xFFFFFFFEu);
    if (mode == 0) g_w32(ctx, self + AECI_FLAGS, g_u32(ctx, self + AECI_FLAGS) | AECI_FLAG_PLAIN);
    else g_w32(ctx, self + AECI_FLAGS, g_u32(ctx, self + AECI_FLAGS) & ~(u32)AECI_FLAG_PLAIN);
    {
        /* alpha starts at 0.0 */
        const float f0 = g_f32(ctx, AECI_F32_FADE_START);
        set_fpr(ctx, 0, f0);
        write_f32(ctx, self + AECI_ALPHA, f0);
    }
    {
        /* copy the default particle control block to the stack and apply it to the sprite layer */
        const u32 t = AECI_PARTICLE_CTRL_A;
        const u32 w0 = g_u32(ctx, t), w1 = g_u32(ctx, t + 4), w2 = g_u32(ctx, t + 8), w3 = g_u32(ctx, t + 0xC);
        g_w32(ctx, sp + 0x10, w0); g_w32(ctx, sp + 0x14, w1); g_w32(ctx, sp + 0x18, w2); g_w32(ctx, sp + AE_ELEM, w3);
        guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_8024F2A0, g_u32(ctx, self + AECI_LAYER_SPRITE) + AE_ELEM, sp + 0x10, w1, w0, t);
    }
    /* the card record (none: return 0) */
    rec = guest_call(ctx, PSO3_CardTable_GetRecordById_8023D5C8, id);
    ctx->gpr[27] = rec;
    if (rec == 0) { ctx->gpr[3] = 0; goto done; }
    /* the number text: "No. - " for kind 4, else "No.<n+1>" */
    guest_call(ctx, SDK_memset, self + AECI_NUMBER_BUF, 0, 0xC);
    if (g_u8(ctx, rec + RECORD_KIND) == 4) {
        guest_call(ctx, SDK_strncpy, self + AECI_NUMBER_BUF, AECI_TEXT_NO_DASH, 0xB);
    } else {
        guest_call(ctx, SDK_memset, sp + 8, 0, 8);
        guest_call(ctx, PSO3_Number_ToDigitWords, (u32)((s32)(s16)a5 + 1), sp + 8, 3, 1);
        guest_call(ctx, SDK_snprintf, self + AECI_NUMBER_BUF, 0xB, AECI_FMT_NUMBER, sp + 8);
    }
    g_w32(ctx, self + AECI_NUMBER_TEXT, self + AECI_NUMBER_BUF);
    /* mode != 0: name from the record plus the "<text> <string>" description; mode 0: a three-line header */
    if (mode != 0) {
        g_w32(ctx, self + AECI_NAME_TEXT, g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) == 0 ? rec + RECORD_NAME : rec + RECORD_NAME_ALT);
        guest_call(ctx, SDK_memset, self + AECI_DESC_BUF, 0, 0x28);
        r = guest_call(ctx, PSO3_Text_GetStringViaThunk, id);
        ctx->gpr[27] = r;
        if (r != 0) {
            const u32 s = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x33, 0x1E);
            guest_call(ctx, SDK_snprintf, self + AECI_DESC_BUF, 0x27, AECI_FMT_NAME_DESC, s, r);
        }
        g_w32(ctx, self + AECI_DESC_TEXT, self + AECI_DESC_BUF);
    } else {
        if ((s8)g_u8(ctx, G_AECI_HEADER_PLACEHOLDER_INIT) == 0) {
            const u32 v = g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) == 0 ? g_u32(ctx, G_AECI_PLACEHOLDER_STR_SJIS) : g_u32(ctx, G_AECI_PLACEHOLDER_STR_ASCII);
            g_w32(ctx, G_AECI_HEADER_PLACEHOLDER_STR, v);
            g_w8(ctx, G_AECI_HEADER_PLACEHOLDER_INIT, 1);
        }
        guest_call(ctx, SDK_memset, self + AECI_HEADER_BUF, 0, 0x40);
        for (int k = 0; k < 3; k++) {
            ctx->gpr[27] = (u32)k;
            guest_call(ctx, SDK_strcat, self + AECI_HEADER_BUF, g_u32(ctx, G_AECI_HEADER_PLACEHOLDER_STR));
        }
        ctx->gpr[27] = 3;
        g_w32(ctx, self + AECI_NAME_TEXT, self + AECI_HEADER_BUF);
        guest_call(ctx, SDK_memset, self + AECI_DESC_BUF, 0, 0x28);
        g_w32(ctx, self + AECI_DESC_TEXT, self + AECI_DESC_BUF);
    }
    /* give the three text boxes to the layout elements (number, name, description) and remember the card id */
    elem = g_u32(ctx, self + AECI_LAYER_TEXT); if (elem) elem += AE_ELEM;
    guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, elem, g_u32(ctx, AECI_ELEM_IDS), self + AECI_NUMBER_TEXT);
    elem = g_u32(ctx, self + AECI_LAYER_TEXT); if (elem) elem += AE_ELEM;
    guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, elem, g_u32(ctx, AECI_ELEM_IDS + 4), self + AECI_NAME_TEXT);
    elem = g_u32(ctx, self + AECI_LAYER_TEXT); if (elem) elem += AE_ELEM;
    guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, elem, g_u32(ctx, AECI_ELEM_IDS + 8), self + AECI_DESC_TEXT);
    g_w16(ctx, self + AECI_CARD_ID, id);
done:
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 8031305C PSO3_TAeLayer_CreateWithFlags (81 instructions). With a package (arg4) and no layers yet at +0x20..+0x2C, creates four layers (ids 0xFE, 0x100, 0x106, 0x108), flags each; returns 1, or 0 on any failure. */
void port_TAeLayer_CreateWithFlags(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkg = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = pkg;
    ctx->gpr[30] = self;
    u32 result = 0;
    /* only when a package is given and none of the four layers exists yet */
    if (pkg && !g_u32(ctx, self + AECI_LAYER_0) && !g_u32(ctx, self + AECI_LAYER_SPRITE) && !g_u32(ctx, self + AECI_LAYER_28) && !g_u32(ctx, self + AECI_LAYER_TEXT)) {
        static const u32 q78_g1_ids[4] = { 0xFE, 0x100, 0x106, 0x108 };
        result = 1;
        /* create the four layers (flag 0x10), store them in order and set flag 0x20 on each; any failure returns 0 */
        for (u32 i = 0; i < 4; i++) {
            const u32 made = guest_call(ctx, PSO3_TAeLayer_Create, pkg, q78_g1_ids[i], 0x10);
            g_w32(ctx, self + AECI_LAYER_0 + 4 * i, made);
            const u32 layer = g_u32(ctx, self + AECI_LAYER_0 + 4 * i);
            if (!layer) { result = 0; break; }
            guest_call(ctx, PSO3_CardObjFlags_Set20_8024F244, layer + AE_ELEM);
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Card name table: 0x1E rows of 0x28 bytes; word 0 = the text id, then up to 0x11 s16 card ids from +4 (0 ends the row). */
#define CARDNAME_TABLE G_CARDNAME_TABLE
enum {
    CARDNAME_ROWS = 0x1E, CARDNAME_ROW_SIZE = 0x28, CARDNAME_IDS_PER_ROW = 0x11,
    CARDNAME_IDS = 4, TEXTGROUP_CARD_NAMES = 0x33
};

/** 803131A0 PSO3_Text_GetStringViaThunk (33 instructions). Searches 0x1E rows (0x28 bytes) of up to 0x11 halfword ids at row+4 for the (sign-extended) key; on a hit returns Text_GetString(0x33, row word 0), else 0. */
void port_Text_GetStringViaThunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* search every row for the card id */
    const u32 key = (u32)(s32)(s16)ctx->gpr[3];       /* r5 = extsh r3 */
    const u32 base = CARDNAME_TABLE;
    u32 result = 0;
    for (u32 row = 0; row < CARDNAME_ROWS; row++) {
        const u32 entry = base + row * CARDNAME_ROW_SIZE;
        for (u32 i = 0; i < CARDNAME_IDS_PER_ROW; i++) {
            const u32 id = (u32)(s32)g_s16(ctx, entry + i * 2 + CARDNAME_IDS);
            if (id == 0) break;
            if (key == id) {
                result = guest_call(ctx, PSO3_Text_GetString_8008DBDC, TEXTGROUP_CARD_NAMES, g_u32(ctx, entry), key, id, base, id, row, entry);
                goto leave;
            }
        }
    }
    ctx->gpr[3] = 0;
    result = 0;
leave:
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x10);
}

/** 80313328 PSO3_TAeViewCardImage_Update (75 instructions). Fades the card image alpha up when ready, otherwise counts frames until all 4 card textures are loaded and sets the ready flag. */
void port_TAeViewCardImage_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[29] = self;
    ctx->gpr[3] = guest_call(ctx, PSO3_TAeViewCardImage_AreResourcesReady, self);
    if (ctx->gpr[3] != 0) {
        /* ready: raise the alpha by 0.1 per frame up to 1.0 and push it into the sprite layer */
        if (g_u32(ctx, self + AECI_FLAGS) & AECI_FLAG_READY) {
            const float f2 = g_f32(ctx, self + AECI_ALPHA);
            const float f1 = g_f32(ctx, AECI_F32_FADE_MAX);
            set_fpr(ctx, 2, f2);
            set_fpr(ctx, 1, f1);
            if (f2 < f1) {
                const float f0 = g_f32(ctx, AECI_F32_FADE_STEP);
                set_fpr(ctx, 0, f0);
                const float sum = (float)((double)f2 + (double)f0);
                set_fpr(ctx, 0, sum);
                write_f32(ctx, self + AECI_ALPHA, sum);
                const float again = g_f32(ctx, self + AECI_ALPHA);
                set_fpr(ctx, 0, again);
                if (again > f1) write_f32(ctx, self + AECI_ALPHA, f1);
                const u32 src = AECI_PARTICLE_CTRL_B;
                const u32 w0 = g_u32(ctx, src), w1 = g_u32(ctx, src + 4), w2 = g_u32(ctx, src + 8), w3 = g_u32(ctx, src + 0xC);
                g_w32(ctx, sp + 8, w0);
                g_w32(ctx, sp + 0xC, w1);
                g_w32(ctx, sp + 0x10, w2);
                g_w32(ctx, sp + 0x14, w3);
                const float cur = g_f32(ctx, self + AECI_ALPHA);
                set_fpr(ctx, 0, cur);
                write_f32(ctx, sp + 8, cur);
                guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_8024F2A0, g_u32(ctx, self + AECI_LAYER_SPRITE) + AE_ELEM, sp + 8);
            }
        } else {
            /* not ready yet: check that the 4 card textures are loaded; after 3 such frames set the ready flag */
            u32 ok = 1;                                                      /* r31 */
            ctx->gpr[31] = 1;
            for (u32 slot = 0; slot < 4;) {
                ctx->gpr[30] = slot;
                const u32 off = guest_call(ctx, PSO3_TAeViewCardImage_GetSlotOffset, self, (u32)(s32)g_s16(ctx, self + AECI_CARD_ID), slot);
                const u32 tex = guest_call(ctx, PSO3_CardModTex_GetTexture_Thunk, 5, off + 1, 0, 0);
                if (tex == 0) { ok = 0; ctx->gpr[31] = 0; break; }
                slot++;
                ctx->gpr[30] = slot;
            }
            if (ok != 0) {
                const u32 old = g_u32(ctx, self + AECI_FRAME_COUNT);
                g_w32(ctx, self + AECI_FRAME_COUNT, old + 1);
                ctx->gpr[3] = old;
                if ((s32)old >= AECI_READY_FRAMES) {
                    const u32 fl = g_u32(ctx, self + AECI_FLAGS) | AECI_FLAG_READY;
                    ctx->gpr[3] = fl;
                    g_w32(ctx, self + AECI_FLAGS, fl);
                    g_w32(ctx, self + AECI_FRAME_COUNT, 0);
                }
            }
        }
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}
