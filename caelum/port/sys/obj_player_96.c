/* Batch96 readable ports: 2026-11-10 recordings audit (menus, UI, audio) (pso_ep3_ports_batch96.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }


/* Small-data (r13-relative) globals used here; pass to SMALL_DATA(). */
#define SD_NET_OBJECT        (-0x59B0)   /* ptr: the network/lobby connection object */
#define SD_MENU_WINDOW_PREV  (-0x5948)   /* ptr: the menu window currently shown (closed first) */
#define SD_MENU_WINDOW       (-0x5944)   /* ptr: the menu window just created */
#define SD_MENU_STATE        (-0x5998)   /* s32: menu state machine value */
#define SD_SE_ENABLED        (-0x5108)   /* s32: sound effects enabled */
#define SD_ADX_DISABLED      (-0x50D8)   /* u32: nonzero = ADX streaming disabled */
#define SD_BGM_ACTIVE_SLOT   (-0x50D0)   /* u32: which of the two BGM crossfade slots is active (0/1) */
#define SD_BGM_FADE_FRAMES   (-0x508C)   /* u32: crossfade duration in frames */
#define SD_BGM_FADE_STEP     (-0x5090)   /* f32: per-frame crossfade step = 1 / duration * 200.0 */
#define SD_ENVSOUND_STATE    (-0x4FDC)   /* u32: environment sound state (cleared by EnvSound_Reset) */
#define SD_OBJ_TYPE_DEFAULT  (-0x7B5C)   /* u32: default object type word copied into new objects at +0 */
#define SD_BGM_STEP_NUMER    (-0x7910)   /* f32 200.0: numerator of the crossfade step */

/* Guest data addresses (spelled out from their lis/addi pairs). */
#define ADXF_VTABLE_A        G_ADXF_VTABLE_A /* vtable of the handle subclass built by OpenPartitionAndInitBits_Thunk2 */
#define ADXF_VTABLE_B        G_ADXF_VTABLE_B /* vtable built by OpenPartitionAndInitBits_Thunk */
#define ADXF_VTABLE_C        G_TRESOURCEBASE_VTABLE /* vtable of the base TAdxFileHandle */
#define ENVSOUND_PARAM_TABLES G_ENVSOUND_PARAM_TABLES /* ptr table, one per scene sub: 8-byte param pairs */
#define SE_VOICE_TABLE       G_ENVSOUND_TABLE /* 0x20 voice slots, stride SE_VOICE_SIZE */
#define SE_VOICE_SIZE        0xA0u
#define SE_VOICE_COUNT       0x20
#define KIRIKAEZ_VTABLE      G_KIRIKAEZ_VTABLE /* vtable (+0x88 member) of TCAeLayKirikaeZ */
#define KIRIKAEZ_CLASS_NAME  G_KIRIKAEZ_CLASS_NAME /* "TCAeLayKirikaeZ" */
#define TMESSAGETEXT_VTABLE  G_BUFFEROBJ_VTABLE
#define FMT_PERCENT_S_ADX    G_FMT_PERCENT_S_ADX /* "%s.adx" */
#define F64_MAGIC_SIGNED     G_F64_MAGIC_SIGNED_803F10E0 /* f64 0x4330000080000000: signed int -> float bias */
#define F64_MAGIC_SIGNED_B   G_F64_MAGIC_SIGNED_B /* f64 0x4330000080000000: same bias, other copy */
#define F64_MAGIC_UNSIGNED   G_F64_MAGIC_UNSIGNED_8042C408 /* f64 0x4330000000000000: unsigned int -> float bias */
#define CARD_ID_BGM_DELAY    0x29E       /* card id that stretches the BGM delay */
#define BGM_DELAY_FRAMES     0x122       /* delay used when that card is present */
#define SE_VOICE_KEYOFF_ALL  0x40        /* index passed by FXKeyOff_Thunk5 */

/* Field offsets of the game objects touched below. */
enum { PLAYER_HP = 0x32C, PLAYER_ITEM_SLOTS = 0xD04, PLAYER_MEMBER_7CC = 0x7CC };  /* u16 HP; table with item slot entries */
enum { PLAYER_ITEM_SLOT_MAG = 2 };                                       /* item slot index of the mag */
enum { PLAYER_FLAG_4000 = 0x4000, PLAYER_FLAG_10000 = 0x10000 };         /* bits of the +0x334 flag word */
enum { ADXF_HANDLE = 4, ADXF_VTABLE = 0x14, ADXF_STATE = 0x18, ADXF_BITS = 0x1C, ADXF_OPEN_COUNT = 0xC };   /* handle ptr; vtable; state 1/4; Bits32 set */
enum { ADXF_STATE_READY = 1, ADXF_STATE_FAILED = 4 };
enum { ENVSND_VTABLE = 0x18, ENVSND_SCENE_INDEX = 0x84, ENVSND_VOLUME = 0x88, ENVSND_VOLUME_CLAMPED = 0x90,
       ENVSND_FADE = 0x94, ENVSND_ABS_6C = 0x98, ENVSND_PARAMS = 0x9C, ENVSND_F70_COPY = 0xA4, ENVSND_SRC_6C = 0x6C, ENVSND_SRC_70 = 0x70 };
enum { ENVSND_VTABLE_INIT = 0x1C };                                       /* vtable slot run by the ctor */
enum { NET_VTABLE = 0x18, NET_VTABLE_SEND = 0x28, NET_CONNECTED = 0x3910, NET_GUILDCARD_ID = 0x3900 };   /* connection object: send(buf,len); connected flag; 8-byte id */
enum { PKT_TYPE = 0, PKT_FLAGS = 1, PKT_SIZE = 2, PKT_BLOCKED_SENDERS = 0xC6, PKT_SIMPLE_MAIL = 0x81 };
enum { MAIL_SIZE = 0x220, BLOCKED_SIZE = 0x7C };
enum { STK_MAIL_BUF = 8, STK_MAIL_ID = 0xC, STK_MAIL_NAME = 0x14, STK_MAIL_GC = 0x24, STK_MAIL_TEXT = 0x28, STK_MAIL_NAME_END = 0x2B, STK_MAIL_TEXT_END = 0xD3 };
enum { STK_F64_LO = 0xC, STK_F64_HI = 8, STK_BLOCKED_BUF = 8 };          /* int->float magic double on the stack: high word at +8, low at +0xC */
enum { STK_SEARCH_ID = 8 };
enum { SE_CHANNEL_COUNT = 0x28 };
enum { VOICE_STATE = 4, VOICE_FLAGS = 8, VOICE_C = 0xC, VOICE_ID_HI = 0x10, VOICE_ID_LO = 0x14, VOICE_ARG4 = 0x1C,
       VOICE_ARG6 = 0x3C, VOICE_40 = 0x40, VOICE_44 = 0x44, VOICE_ARG5 = 0x88, VOICE_92 = 0x92 };
enum { DLG_VTABLE = 0x18, DLG_CHILD_A = 0x24, DLG_CHILD_B = 0x28 };      /* TAdDialingMessageWindow children: marked for delete / destroyed via vtable */
enum { OBJ_VTABLE = 0x18, VT_DESTROY = 8 };
enum { MSGTEXT_LINE_COUNT = 0x20, MSGTEXT_LINE = 0x34, MSGTEXT_STATE = 0x40, MSGTEXT_SCROLL_X = 0x44, MSGTEXT_SCROLL_Y = 0x4C,
       MSGTEXT_SCROLL_STEP = 0x50, MSGTEXT_PROMPT = 0x88, MSGTEXT_HAS_SUB = 0x8C, MSGTEXT_SUB = 0x90, MSGTEXT_LAYERS = 0xA4 };
enum { RULESEL_COUNT = 0x2E0, RULESEL_CUR = 0x2E8, RULESEL_PLAYER = 0x31C, RULESEL_DEFAULT = 0x350 };   /* three u32 arrays of menu indices */
enum { MSG_CUR_LINE = 0x38, MSG_GLYPHS_DRAWN = 0x54, MSG_ALPHA = 0x60, MSG_SEL_BASE = 0x6C, MSG_SEL_OFFSET = 0x74 };   /* TMessageText: names shared with ui/mng.c and render/tutorial_text.c */
enum { TWIN_CURSOR = 0x8C, TWIN_ENTRY_COUNT = 0x90, TWIN_PAIR_OBJ = 0x94, TWIN_SCROLL_Y = 0x4C };
enum { TWENTRY_Y = 0x10, TWENTRY_H = 0x18, TWENTRY_FLAGS = 2 };
enum { TWIN_SCROLL_FLAGS = 0x30, TWIN_SCROLL_VALUE = 0x60, TWIN_PARTS_RECT = 0x24 };
enum { FILEBROWSER_SUB = 0x10, FILEBROWSER_ROWS = 0x24, FILEBROWSER_LIST = 0x28, FILEBROWSER_CURSOR = 0x2C, FILEBROWSER_PATHS = 0x88 };
enum { TITLESEL_STATE = 0x34, TITLESEL_CHOICE = 0xE0 };
enum { SLIDE_FRAMES = 0x54, SLIDE_TARGET_A = 0x40, SLIDE_TARGET_B = 0x50, SLIDE_Y = 0x70, SLIDE_FLAGS = 0x74 };
enum { KIRIKAEZ_VT_MEMBER = 0x88, KIRIKAEZ_ANIM = 0x90, KIRIKAEZ_A = 0x54, KIRIKAEZ_B = 0x58, KIRIKAEZ_D8 = 0xD8 };
enum { NPC_POS = 0x38 };                                                 /* vec3: NPC position */
enum { ENVSND_OBJECT_SIZE = 0xA8, STUBBED_MODE = 1 };                    /* allocation size; Mode_StubbedModeFlag value that skips creation */
enum { STK_PAIR_X = 8, STK_PAIR_Y = 0xC };                               /* float pair built on the stack */
enum { CARDMODE_BATTLE_START = 0x14, MENU_STATE_BATTLE = 0xA, MENU_STATE_OTHER = 0xC };
enum { SE_OBJ_MUTED = 8 };                                               /* bit of the halfword at +2: no click sound */
enum { TWENTRY_FLAG_8 = 0x8, TWENTRY_FLAG_10 = 0x10 };                   /* entry flag bits that map to mask bits 4 / 8 */
#define SLOT_COLOR_DEFAULT 0xFF909090u                                   /* default colour of the entry's 4 slots */


/** 800104C4 PSO3_TObjPlayer_SetHP (10 instructions). Stores the HP halfword at +0x32C and clamps it to max HP. */
void port_TObjPlayer_SetHP(CPUState* ctx) {
    const u32 self = ctx->gpr[3], hp = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* store the new HP halfword */
    g_w16(ctx, self + PLAYER_HP, hp);
    /* clamp it to the player max HP */
    guest_call(ctx, PSO3_Object_ClampShortToMaxHP, self, self + PLAYER_HP);
    port_frame_leave(ctx, 0x10);
}

/** 8002A014 PSO3_Net_SndC6_BlockedSenders_Thunk (12 instructions). Fills a 0x90 byte stack buffer via FindValidRoomByGuildCard, then sends the C6 blocked-senders packet from it. */
void port_Net_SndC6_BlockedSenders_Thunk_a96(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x90);
    /* fill the stack buffer */
    guest_call(ctx, PSO3_Lobby_FindValidRoomByGuildCard, sp + STK_BLOCKED_BUF);
    /* send the C6 packet from it on the net object */
    guest_call(ctx, PSO3_Net_SndC6_BlockedSenders, g_u32(ctx, SMALL_DATA(SD_NET_OBJECT)), sp + STK_BLOCKED_BUF);
    port_frame_leave(ctx, 0x90);
}

/** 8005FDEC PSO3_TObjPlayer_GetMag (10 instructions). Returns the item slot 2 entry of the player's slot table. */
void port_TObjPlayer_GetMag(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* fetch the mag entry of the item slot table (its result stays in r3) */
    guest_call(ctx, PSO3_ItemSlots_Get, self + PLAYER_ITEM_SLOTS, PLAYER_ITEM_SLOT_MAG);
    port_frame_leave(ctx, 0x10);
}

/** 8006AB24 PSO3_TAdxFileHandle_OpenPartitionAndInitBits_Thunk2 (27 instructions). Base init, then vtable ptr and zeroed fields. */
void port_TAdxFileHandle_OpenPartitionAndInitBits_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* base init */
    guest_call(ctx, PSO3_TAdxFileHandle_OpenPartitionAndInitBits, self);
    /* switch to this subclass vtable and zero its extra fields */
    g_w32(ctx, self + ADXF_VTABLE, ADXF_VTABLE_A);
    g_w32(ctx, self + 0x24, 0);
    for (u32 i = 0; i < 4; i++) g_w32(ctx, self + 0x2C + i * 4, 0);
    g_w32(ctx, self + 0x28, 0);
    g_w32(ctx, self + 0x3C, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006AC94 PSO3_TAdxFileHandle_OpenPartitionAndInitBits_Thunk (17 instructions). Base init, then vtable ptr and zero field. */
void port_TAdxFileHandle_OpenPartitionAndInitBits_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* base init */
    guest_call(ctx, PSO3_TAdxFileHandle_OpenPartitionAndInitBits, self);
    /* switch to this subclass vtable and zero its extra field */
    g_w32(ctx, self + ADXF_VTABLE, ADXF_VTABLE_B);
    g_w32(ctx, self + 0x24, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006AEE8 PSO3_TAdxFileHandle_CloseAndTestBit (21 instructions). Close file, set state 1 or 4 by Bits32_Test result. */
void port_TAdxFileHandle_CloseAndTestBit(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* close the file */
    guest_call(ctx, PSO3_TAdxFileHandle_CloseFile, self);
    /* state 1 if bit 1 of the bit set is set, else state 4 */
    if (guest_call(ctx, PSO3_Bits32_Test_8001968C, self + ADXF_BITS, 1) != 0) g_w32(ctx, self + ADXF_STATE, ADXF_STATE_READY);
    else g_w32(ctx, self + ADXF_STATE, ADXF_STATE_FAILED);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006B048 PSO3_TAdxFileHandle_OpenPartitionAndInitBits (21 instructions). Opens the partition, sets the vtable and clears the bit set. */
void port_TAdxFileHandle_OpenPartitionAndInitBits(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* open the partition */
    guest_call(ctx, PSO3_ADXF_OpenPartitionWithNew, self);
    /* set the vtable, then construct and clear the bit set */
    g_w32(ctx, self + ADXF_VTABLE, ADXF_VTABLE_C);
    guest_call(ctx, PSO3_Bits32_Ctor, self + ADXF_BITS);
    g_w32(ctx, self + ADXF_STATE, 0);
    guest_call(ctx, PSO3_Bits32_Clear_80019AAC, self + ADXF_BITS);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006B284 PSO3_TAdxFileHandle_CloseFile (17 instructions). Closes the ADX file handle at +4 if open and clears the handle fields. */
void port_TAdxFileHandle_CloseFile(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 handle = g_u32(ctx, self + ADXF_HANDLE);
    ctx->gpr[3] = handle;
    /* only close a handle that is open, then clear the handle fields */
    if (handle != 0) {
        guest_call(ctx, SDK_ADXF_Close, handle);
        g_w32(ctx, self + ADXF_HANDLE, 0);
        g_w32(ctx, self + ADXF_OPEN_COUNT, 0);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80078D30 PSO3_TObjPlayer_SetFlag334_10000 (9 instructions). ORs 0x10000 into the +0x334 flags via OrFlags334. */
void port_TObjPlayer_SetFlag334_10000(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* OR the flag into the +0x334 flag word */
    guest_call(ctx, PSO3_TObjPlayer_OrFlags334, self, PLAYER_FLAG_10000);
    port_frame_leave(ctx, 0x10);
}

/** 80079A14 PSO3_TObjPlayer_GetPtr30_Thunk (9 instructions). Calls GetPtr30 on the member at +0x7CC. */
void port_TObjPlayer_GetPtr30_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* forward to the member object */
    guest_call(ctx, PSO3_TObjPlayer_GetPtr30, self + PLAYER_MEMBER_7CC);
    port_frame_leave(ctx, 0x10);
}

/** 80096A3C PSO3_Window_MenuCreate4A (36 instructions). Closes the current menu window and opens a two-item menu. */
void port_Window_MenuCreate4A(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* close the menu window that is currently shown */
    guest_call(ctx, PSO3_TWindowMenu_StartClose, g_u32(ctx, SMALL_DATA(SD_MENU_WINDOW_PREV)));
    /* create the new two-item menu at widget position 0xC1 */
    const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, 0xC1);
    const u32 win = guest_call(ctx, PSO3_TWindowMenu_Create4, pos, 2);
    g_w32(ctx, SMALL_DATA(SD_MENU_WINDOW), win);
    /* item 0 (text 0x39) */
    u32 text = guest_call(ctx, PSO3_Text_GetGroup6_Thunk, 0x39);
    guest_call(ctx, PSO3_TWindow_AddItem, g_u32(ctx, SMALL_DATA(SD_MENU_WINDOW)), text, 6, 0); /* CHECK: AddItem may be an LR-keyed hook (Options menu), verify */
    /* item 1 (text 0x3A) */
    text = guest_call(ctx, PSO3_Text_GetGroup6_Thunk, 0x3A);
    guest_call(ctx, PSO3_TWindow_AddItem, g_u32(ctx, SMALL_DATA(SD_MENU_WINDOW)), text, 6, 1); /* CHECK: AddItem may be an LR-keyed hook (Options menu), verify */
    /* size and lay out the window, then set the menu state to 4 */
    guest_call(ctx, PSO3_TWindowMenu_FitToEntries, g_u32(ctx, SMALL_DATA(SD_MENU_WINDOW)));
    guest_call(ctx, PSO3_TWindow_LayoutEntriesScroll, g_u32(ctx, SMALL_DATA(SD_MENU_WINDOW)));
    guest_call(ctx, PSO3_TWindow_SetFlag74Bit0, g_u32(ctx, SMALL_DATA(SD_MENU_WINDOW)));
    g_w32(ctx, SMALL_DATA(SD_MENU_STATE), 4);
    port_frame_leave(ctx, 0x10);
}

/** 80099E34 PSO3_TObjPlayer_GetBySlot_Thunk14 (9 instructions). Looks up the player object by the u16 slot stored at *r3. */
void port_TObjPlayer_GetBySlot_Thunk14(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* look the player up by the u16 slot (the result stays in r3) */
    guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u16(ctx, self));
    port_frame_leave(ctx, 0x10);
}

/** 800A56CC PSO3_TObjNpcBase_PlayVoiceSE (14 instructions). Plays sound effect 0x40002404 at the NPC position (+0x38). */
void port_TObjNpcBase_PlayVoiceSE(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* play the voice SE 0x40002404 at the NPC position */
    guest_call(ctx, PSO3_SE_Play_80130608, 0x40002404u, self + NPC_POS, 0, 0);
    port_frame_leave(ctx, 0x10);
}

/** 800BC058 PSO3_TObjEnvSoundEx_Create (24 instructions). Allocates and constructs a TObjEnvSoundEx unless the stubbed-mode flag is 1; returns the object or 0. */
void port_TObjEnvSoundEx_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* in stubbed mode no object is made */
    if ((s32)guest_call(ctx, PSO3_Mode_StubbedModeFlag) == STUBBED_MODE) {
        ctx->gpr[3] = 0;
    } else {
        /* allocate and construct the object */
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, ENVSND_OBJECT_SIZE);
        if (obj) obj = guest_call(ctx, PSO3_TObjEnvSoundEx_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), self);
        ctx->gpr[3] = obj;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 800BC0B8 PSO3_TObjEnvSoundEx_LoadSoundParams (53 instructions). Copies per-scene sound params, clamps fields, returns 1 if a table existed. */
void port_TObjEnvSoundEx_LoadSoundParams(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = 1;
    /* per-scene table of 8-byte param pairs (ptr table indexed by the scene sub) */
    const u32 sub = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
    const u32 table = g_u32(ctx, ENVSOUND_PARAM_TABLES + sub * 4);
    if (table != 0) {
        const u32 src = table + g_u32(ctx, self + ENVSND_SCENE_INDEX) * 8;
        guest_call(ctx, PSO3_Struct_Copy2WordsI, self + ENVSND_PARAMS, src);
    } else {
        ctx->gpr[31] = 0;
        g_w32(ctx, self + ENVSND_PARAMS, 0xFFFFFFFFu);
        g_w32(ctx, self + ENVSND_PARAMS + 4, 0xFFFFFFFFu);
    }
    /* ENVSND_ABS_6C = |value at +0x6C| */
    set_fpr(ctx, 1, g_f32(ctx, self + ENVSND_SRC_6C));
    guest_call(ctx, PSO3_fabsf_80013FE8);
    write_f32(ctx, self + ENVSND_ABS_6C, ctx->fpr[1]);
    /* copy the +0x70 value; at or below 0.0 replace it with 200.0 */
    const double limit = g_f32(ctx, G_F64_5_57697ENEG315 /* f32 0.0: lower limit of the +0x70 value */);
    set_fpr(ctx, 0, limit);
    set_fpr(ctx, 1, g_f32(ctx, self + ENVSND_SRC_70));
    write_f32(ctx, self + ENVSND_F70_COPY, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, self + ENVSND_F70_COPY));
    if (ctx->fpr[1] < limit || ctx->fpr[1] == limit) {   /* fcmpo f1,f0 ; cror eq,lt,eq ; bne skips otherwise */
        set_fpr(ctx, 0, g_f32(ctx, G_F32_200_0_805807EC /* f32 200.0: value used when it is <= the limit */));
        write_f32(ctx, self + ENVSND_F70_COPY, ctx->fpr[0]);
    }
    /* clamp the signed volume to -127..127 */
    g_w32(ctx, self + ENVSND_VOLUME_CLAMPED, g_u32(ctx, self + ENVSND_VOLUME));
    if (g_s32(ctx, self + ENVSND_VOLUME_CLAMPED) < -0x7F) g_w32(ctx, self + ENVSND_VOLUME_CLAMPED, (u32)-0x7F);
    if (g_s32(ctx, self + ENVSND_VOLUME_CLAMPED) > 0x7F) g_w32(ctx, self + ENVSND_VOLUME_CLAMPED, 0x7F);
    ctx->gpr[3] = ctx->gpr[31];
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800BC378 PSO3_TObjEnvSoundEx_Ctor (30 instructions). Base ctor, sets vtable/type, runs vtable slot 0x1C and LoadSoundParams. */
void port_TObjEnvSoundEx_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    /* base constructor */
    guest_call(ctx, PSO3_TObjRootBase_Ctor, self, arg4, arg5);
    /* set the vtable and the default type word */
    g_w32(ctx, self + ENVSND_VTABLE, VTABLE_TObjEnvSoundEx);
    g_w32(ctx, self, g_u32(ctx, SMALL_DATA(SD_OBJ_TYPE_DEFAULT)));
    /* run vtable slot 0x1C (init), then load the sound params */
    const u32 vt = g_u32(ctx, self + ENVSND_VTABLE);
    const u32 method = g_u32(ctx, vt + ENVSND_VTABLE_INIT);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, self, arg5);
    guest_call(ctx, PSO3_TObjEnvSoundEx_LoadSoundParams, self);
    /* initial fade value -127.0 */
    set_fpr(ctx, 0, g_f32(ctx, G_F32_NEG_127_0 /* f32 -127.0 */));
    write_f32(ctx, self + ENVSND_FADE, g_f32(ctx, G_F32_NEG_127_0 /* f32 -127.0 */));
    guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, self);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800CE3E4 PSO3_TObjPlayer_ClearFlag334_4000 (9 instructions). Clears flag 0x4000 via ClearFlags334. */
void port_TObjPlayer_ClearFlag334_4000(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* clear the flag in the +0x334 flag word */
    guest_call(ctx, PSO3_TObjPlayer_ClearFlags334, self, PLAYER_FLAG_4000);
    port_frame_leave(ctx, 0x10);
}

/** 800CE408 PSO3_TObjPlayer_SetFlag334_4000 (9 instructions). Calls OrFlags334(self, 0x4000). */
void port_TObjPlayer_SetFlag334_4000(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* set the flag in the +0x334 flag word */
    guest_call(ctx, PSO3_TObjPlayer_OrFlags334, self, PLAYER_FLAG_4000);
    port_frame_leave(ctx, 0x10);
}

/** 800D1F5C PSO3_TObjPlayer_CopySubHeaderRet_Thunk24 (12 instructions). Calls SubHeader_CopyRet(self), returns self. */
void port_TObjPlayer_CopySubHeaderRet_Thunk24(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* copy the sub header; return self */
    guest_call(ctx, PSO3_TObjPlayer_SubHeader_CopyRet, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800EC048 PSO3_TObjPlayer_CopySubHeaderRet_Thunk18 (12 instructions). Calls SubHeader_CopyRet on the object and returns the object. */
void port_TObjPlayer_CopySubHeaderRet_Thunk18(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* copy the sub header; return self */
    guest_call(ctx, PSO3_TObjPlayer_SubHeader_CopyRet, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F3568 PSO3_Net_SndC6_BlockedSenders (27 instructions). If the +0x3910 count is nonzero, builds a 0xC6/0x7C packet header, byte-swaps it and sends it via vtable slot 0x28. */
void port_Net_SndC6_BlockedSenders_a96(CPUState* ctx) {
    const u32 self = ctx->gpr[3], buf = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = buf;
    /* only when the connection flag is set: build the header, byte-swap it */
    if (g_s32(ctx, self + NET_CONNECTED) != 0) {
        g_w8(ctx, buf + PKT_TYPE, PKT_BLOCKED_SENDERS);
        g_w16(ctx, buf + PKT_SIZE, BLOCKED_SIZE);
        guest_call(ctx, PSO3_ByteSwap16At2And32Alt3, buf);
        /* send through vtable slot 0x28 (self, buf, size) */
    const u32 vt = g_u32(ctx, self + NET_VTABLE);
        const u32 method = g_u32(ctx, vt + NET_VTABLE_SEND);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, self, buf, BLOCKED_SIZE);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F4D7C PSO3_Net_Snd81_SimpleMail (29 instructions). Builds a 0x220-byte type 0x81 packet header, byte-swaps it and sends it through the connection vtable (+0x28) when the connection flag at +0x3910 is set. */
void port_Net_Snd81_SimpleMail_a96(CPUState* ctx) {
    const u32 self = ctx->gpr[3], buf = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = buf;
    /* only when the connection flag is set: build the 0x81 header, byte-swap it */
    if (g_s32(ctx, self + NET_CONNECTED) != 0) {
        g_w8(ctx, buf + PKT_TYPE, PKT_SIMPLE_MAIL);
        g_w8(ctx, buf + PKT_FLAGS, 0);
        g_w16(ctx, buf + PKT_SIZE, MAIL_SIZE);
        guest_call(ctx, PSO3_ByteSwap16At2And32Alt17, buf);
        /* send through vtable slot 0x28 (self, buf, size) */
    u32 method = g_u32(ctx, g_u32(ctx, self + NET_VTABLE) + NET_VTABLE_SEND);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, self, buf, MAIL_SIZE);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8012F6EC PSO3_Net_Snd81_SimpleMailWithCopy (40 instructions). Builds a mail record on the stack (guild card copy, name, text) and sends it via Snd81_SimpleMail when the net object (r13-0x59B0) exists. */
void port_Net_Snd81_SimpleMailWithCopy_a96(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x240);
    ctx->gpr[29] = arg3;
    ctx->gpr[30] = arg4;
    guest_call(ctx, PSO3_Nop_Thunk, sp + STK_MAIL_BUF);
    if (g_u32(ctx, SMALL_DATA(SD_NET_OBJECT)) != 0) {
        /* copy the sender id and name, the guild card number and the (truncated) text into the record */
    const u32 glob = guest_call(ctx, PSO3_Global_Get5d40);
        ctx->gpr[31] = glob;
        guest_call(ctx, PSO3_Copy8Bytes, sp + STK_MAIL_ID, g_u32(ctx, SMALL_DATA(SD_NET_OBJECT)) + NET_GUILDCARD_ID);
        const u32 name = guest_call(ctx, PSO3_Object_GetAt8E, glob);
        guest_call(ctx, SDK_strncpy, sp + STK_MAIL_NAME, name, 0x17);
        g_w32(ctx, sp + STK_MAIL_GC, arg3);
        g_w8(ctx, sp + STK_MAIL_NAME_END, 0);
        guest_call(ctx, SDK_strncpy, sp + STK_MAIL_TEXT, arg4, 0xAB);
        g_w8(ctx, sp + STK_MAIL_TEXT_END, 0);
        /* send it */
    guest_call(ctx, PSO3_Net_Snd81_SimpleMail, g_u32(ctx, SMALL_DATA(SD_NET_OBJECT)), sp + STK_MAIL_BUF);
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x240);
}

/** 80130104 PSO3_SE_SetParam (15 instructions). When sound is enabled and the channel index is 0..0x27, forwards to SndCh_SetParam. */
void port_SE_SetParam(CPUState* ctx) {
    const u32 channel = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* forward only when sound is on and the channel is 0..0x27 */
    if (g_s32(ctx, SMALL_DATA(SD_SE_ENABLED)) != 0 && (s32)channel >= 0 && (s32)channel < SE_CHANNEL_COUNT) {
        guest_call(ctx, PSO3_SndCh_SetParam, channel, arg4, arg5, arg6);
    }
    port_frame_leave(ctx, 0x10);
}

/** 80131158 PSO3_Bgm_BeginCrossfade (34 instructions). If ADX is disabled stops all, else flips the active BGM slot, stores the duration and its reciprocal step. */
void port_Bgm_BeginCrossfade(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* ADX disabled: just stop everything */
    if (g_u32(ctx, SMALL_DATA(SD_ADX_DISABLED)) != 0) {
        guest_call(ctx, PSO3_Adx_StopAll, arg);
    } else {
        /* int -> double via the 0x43300000 magic (arg is the duration in frames) */
    g_w32(ctx, sp + STK_F64_LO, arg ^ 0x80000000u);
        g_w32(ctx, sp + STK_F64_HI, 0x43300000u);
        const u32 table = G_BGM_PAN_TABLE; /* lis -0x7fb5; addi -0x6f88 */
        const double bias = read_f64(ctx, F64_MAGIC_SIGNED); /* lis -0x7fc1; addi 0x10e0 */
        set_fpr(ctx, 1, bias);
        /* flip the active BGM slot; step = 200.0 / duration */
    const u32 slot = 1u - g_u32(ctx, SMALL_DATA(SD_BGM_ACTIVE_SLOT));
        const u32 off = (1u - slot) << 2;
        set_fpr(ctx, 2, g_f32(ctx, SMALL_DATA(SD_BGM_STEP_NUMER)));
        set_fpr(ctx, 0, (float)(read_f64(ctx, sp + STK_F64_HI) - bias));
        set_fpr(ctx, 1, g_f32(ctx, G_F32_ZERO_0DFC /* f32 0.0: pan entry of the slot */));
        g_w32(ctx, SMALL_DATA(SD_BGM_ACTIVE_SLOT), slot);
        set_fpr(ctx, 0, (float)(ctx->fpr[2] / ctx->fpr[0]));
        g_w32(ctx, SMALL_DATA(SD_BGM_FADE_FRAMES), arg);
        write_f32(ctx, table + off, ctx->fpr[1]);
        write_f32(ctx, SMALL_DATA(SD_BGM_FADE_STEP), ctx->fpr[0]);
    }
    port_frame_leave(ctx, 0x10);
}

/** 80131ABC PSO3_Sound_FXKeyOff_Thunk5 (9 instructions). Calls FXKeyOff_Thunk3(self, 0x40). */
void port_Sound_FXKeyOff_Thunk5(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* key off with index 0x40 */
    guest_call(ctx, PSO3_Sound_FXKeyOff_Thunk3, self, SE_VOICE_KEYOFF_ALL);
    port_frame_leave(ctx, 0x10);
}

/** 8014B448 PSO3_Sound_FXKeyOff_Thunk3 (17 instructions). For index 0..0x1F calls FXKeyOff on the 0xA0-byte voice entry at 0x804AA56C + index*0xA0. */
void port_Sound_FXKeyOff_Thunk3(CPUState* ctx) {
    const s32 idx = (s32)ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* valid voice index only: key off that voice entry */
    if (idx >= 0 && idx < SE_VOICE_COUNT) {
        ctx->gpr[5] = (u32)idx * SE_VOICE_SIZE;
        guest_call(ctx, PSO3_Sound_FXKeyOff_8014D128, SE_VOICE_TABLE + (u32)idx * SE_VOICE_SIZE);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8014B4DC PSO3_SE_FindOrStartVoice (82 instructions). Looks for a reusable voice slot (0x20 slots, stride 0xA0) matching the id and updates it, else claims the first free slot and starts it; returns the slot index or -6. */
void port_SE_FindOrStartVoice(CPUState* ctx) {
    const u32 id = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6], arg7 = ctx->gpr[7];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 base = SE_VOICE_TABLE;
    const u32 idHi = id >> 16, idLo = id & 0xFFFF;
    ctx->gpr[28] = arg4;
    ctx->gpr[29] = arg5;
    ctx->gpr[30] = arg6;
    /* pass 1: find an active voice with the same id and arg4 and update it */
    u32 index = 0, off = 0;
    ctx->gpr[31] = 0;
    ctx->gpr[27] = 0;
    for (int n = 0; n < SE_VOICE_COUNT; n++, index++, off += SE_VOICE_SIZE) {
        const u32 e = base + off;
        const s32 state = g_s32(ctx, e + VOICE_STATE);
        if (state != -1 && state != 1) continue;
        if (g_s32(ctx, e + VOICE_C) != 0) continue;
        if ((s32)idHi != g_s32(ctx, e + VOICE_ID_HI)) continue;
        if ((s32)idLo != g_s32(ctx, e + VOICE_ID_LO)) continue;
        if ((s32)arg4 != g_s32(ctx, e + VOICE_ARG4)) continue;
        if ((g_u32(ctx, e + VOICE_FLAGS) & 1) == 0) continue;
        ctx->gpr[31] = index;
        ctx->gpr[27] = off;
        guest_call(ctx, PSO3_Object_Set92Five, e, base, idHi, idLo, arg7);
        ctx->gpr[3] = index;
        g_w32(ctx, e + VOICE_ARG5, arg5);
        g_w32(ctx, e + VOICE_ARG6, arg6);
        goto done;
    }
    /* pass 2: claim the first free voice (state 0) and start it */
    index = 0;
    off = 0;
    ctx->gpr[27] = 0;
    ctx->gpr[31] = 0;
    for (int n = 0; n < SE_VOICE_COUNT; n++, index++, off += SE_VOICE_SIZE) {
        ctx->gpr[27] = index;
        ctx->gpr[31] = off;
        const u32 e = base + off;
        if (g_s32(ctx, e + VOICE_STATE) != 0) continue;
        guest_call(ctx, PSO3_Rng_NextLCG_Thunk5, e, 0, idHi, idLo, arg7 | 1);
        ctx->gpr[3] = index;
        g_w32(ctx, e + VOICE_ARG6, arg6);
        g_w32(ctx, e + VOICE_40, 0);
        g_w32(ctx, e + VOICE_44, 0);
        g_w32(ctx, e + VOICE_ARG5, arg5);
        g_w32(ctx, e + VOICE_ARG4, arg4);
        g_w16(ctx, e + VOICE_92, 5);
        goto done;
    }
    /* no voice free: return -6 */
    ctx->gpr[3] = (u32)-6;
done:
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8014D30C PSO3_Net_Snd40AndSomething (18 instructions). If the net object exists, sends the Snd40 guild card search with the 8 bytes at +0x3900. */
void port_Net_Snd40AndSomething_a96(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 net = g_u32(ctx, SMALL_DATA(SD_NET_OBJECT));
    /* with a net object: copy its 8-byte id to the stack and send the guild card search */
    if (net != 0) {
        const u32 lo = g_u32(ctx, net + NET_GUILDCARD_ID);
        const u32 hi = g_u32(ctx, net + NET_GUILDCARD_ID + 4);
        g_w32(ctx, sp + STK_SEARCH_ID, lo);
        g_w32(ctx, sp + STK_SEARCH_ID + 4, hi);
        guest_call(ctx, PSO3_Net_Snd40_GuildCardSearch, net, sp + STK_SEARCH_ID, arg);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8014D98C PSO3_EnvSound_Reset (10 instructions). Zeroes a small-data global, then calls Global_Clear4fc4Bit1. */
void port_EnvSound_Reset(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* clear the environment sound state, then clear the global bit */
    g_w32(ctx, SMALL_DATA(SD_ENVSOUND_STATE), 0);
    ctx->gpr[0] = 0;
    guest_call(ctx, PSO3_Global_Clear4fc4Bit1, arg3);
    port_frame_leave(ctx, 0x10);
}

/** 801D90E0 PSO3_TAdDialingMessageWindow_Dtor (36 instructions). Resets the vtable, marks child object +0x24 for delete, destroys child +0x28 via vtable (+8), runs the TObject dtor and frees when flag > 0; returns self. */
void port_TAdDialingMessageWindow_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + DLG_VTABLE, VTABLE_TAdDialingMessageWindow); /* lis -0x7fb9; addi -0x3760 */
        /* child A is only marked for delete */
    const u32 a = g_u32(ctx, self + DLG_CHILD_A);
        ctx->gpr[3] = a;
        if (a != 0) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, a);
        /* child B is destroyed through its vtable (slot 8) */
    const u32 b = g_u32(ctx, self + DLG_CHILD_B);
        ctx->gpr[3] = b;
        if (b != 0) {
            u32 method = g_u32(ctx, g_u32(ctx, b + OBJ_VTABLE) + VT_DESTROY);
            ctx->gpr[12] = method;
            ctx->ctr = method;
            guest_call(ctx, method, b, 1);
        }
        /* base dtor; free the memory when the delete flag is positive */
    guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80229624 PSO3_TCGame_IsBgmDelayElapsed (37 instructions). Scans 4 players for card 0x29E; if any player has a card returns (Global164 >= (found ? 0x122 : 0)), else 0. */
void port_TCGame_IsBgmDelayElapsed(CPUState* ctx) {
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 delay = 0, count = 0, i = 0;
    ctx->gpr[31] = 0; ctx->gpr[30] = 0; ctx->gpr[29] = 0;
    /* scan the 4 players: count those that have a card; card 0x29E sets the delay 0x122 */
    do {
        const u32 sub = guest_call(ctx, PSO3_Battle_GetPlayerSub8C, (u32)(s32)(s16)i);
        if (sub != 0) {
            const u32 cardRef = (u32)(s32)g_s16(ctx, sub);
            const s32 id = (s16)guest_call(ctx, PSO3_CardRef_ToCardId_801E9C00, cardRef);
            if (id != -1) {
                count++;
                if (id == CARD_ID_BGM_DELAY) delay = BGM_DELAY_FRAMES;
            }
        }
        i++;
        ctx->gpr[29] = i; ctx->gpr[30] = count; ctx->gpr[31] = delay;
    } while ((s32)i < 4);
    /* nobody has a card: false; else compare the global counter with the delay */
    if ((s32)count <= 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 cur = guest_call(ctx, PSO3_Global_Get164OrNull_802296B8);
        ctx->gpr[3] = cur >= delay ? 1 : 0;   /* subfc/subfze: carry = (cur >= delay) unsigned */
        ctx->gpr[0] = 0xFFFFFFFFu;
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80292E80 PSO3_EventScript_BgmCrossfade (14 instructions). Stops all ADX if the current command's halfword is 0, otherwise begins a BGM crossfade. */
void port_EventScript_BgmCrossfade(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* the command halfword (+4) is the crossfade duration; 0 stops all */
    const u32 cmd = guest_call(ctx, PSO3_EventScript_CurCmd);
    const u32 val = (u32)(s32)g_s16(ctx, cmd + 4);
    ctx->gpr[3] = val;
    if (val == 0) guest_call(ctx, PSO3_Adx_StopAll, val);
    else guest_call(ctx, PSO3_Bgm_BeginCrossfade, val);
    port_frame_leave(ctx, 0x10);
}

/** 80292EB8 PSO3_EvOp_PlayBGM (17 instructions). Formats the current event command's string argument with the format at 0x8041E428 and plays that BGM file. */
void port_EvOp_PlayBGM(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 cmd = guest_call(ctx, PSO3_EventScript_CurCmd);
    /* format "%s.adx" with the command string, then play that file */
    ctx->cr &= ~0x02000000u;
    guest_call(ctx, SDK_sprintf, sp + 8, FMT_PERCENT_S_ADX, cmd + 4);
    guest_call(ctx, PSO3_BGM_PlayFile_8013125C, sp + 8);
    port_frame_leave(ctx, 0x20);
}

/** 80293D88 PSO3_TMessageText_ScrollOneLine (39 instructions). Advances the scroll offset; at the threshold wraps the line and advances the line index modulo the line count. */
void port_TMessageText_ScrollOneLine(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* advance the scroll offset by one step */
    set_fpr(ctx, 0, g_f32(ctx, G_F32_21_0 /* f32 21.0: line height, the wrap threshold */));
    set_fpr(ctx, 2, g_f32(ctx, self + MSGTEXT_SCROLL_Y));
    set_fpr(ctx, 1, g_f32(ctx, self + MSGTEXT_SCROLL_STEP));
    set_fpr(ctx, 1, (float)(ctx->fpr[2] + ctx->fpr[1]));
    write_f32(ctx, self + MSGTEXT_SCROLL_Y, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, self + MSGTEXT_SCROLL_Y));
    /* at the threshold: reset the offsets, wrap the line and advance the line index modulo the count */
    if (ctx->fpr[1] > ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0]) {
        set_fpr(ctx, 0, g_f32(ctx, G_MSG_SCROLL_RESET_F32 /* f32 0.0 */));
        write_f32(ctx, self + MSGTEXT_SCROLL_X, ctx->fpr[0]);
        write_f32(ctx, self + MSGTEXT_SCROLL_Y, ctx->fpr[0]);
        const u32 idx = guest_call(ctx, PSO3_TMessageText_WrapLineIndex, self, 0);
        guest_call(ctx, PSO3_TMessageText_GetLinePtr_Thunk2, self + MSGTEXT_LAYERS, idx);
        const u32 next = g_u32(ctx, self + MSGTEXT_LINE) + 1;
        g_w32(ctx, self + MSGTEXT_LINE, next);
        const s32 a = g_s32(ctx, self + MSGTEXT_LINE);
        const s32 b = g_s32(ctx, self + MSGTEXT_LINE_COUNT);
        s32 q = 0;
        q = port_div(a, b);   /* divw (port.h: the recompiler's result for /0 and overflow) */
        g_w32(ctx, self + MSGTEXT_LINE, (u32)(a - (s32)((u32)q * (u32)b)));
        ctx->gpr[3] = 1;
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TMessageText fields (named in readability round 3). */
enum {
    MSGTEXT_SPEED = 0x48,   /* f32 characters per frame (reset to 18.0) */
    MSG_COLOR = 0x3C,   /* colour index set by the "\t C <digit>" escape */
};

/** 80294938 PSO3_TMessageText_GetLinePtrViaThunk3 (36 instructions). Resets message-text state fields; resets sub-structs if +0x8C is set. */
void port_TMessageText_GetLinePtrViaThunk3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    set_fpr(ctx, 3, g_f32(ctx, G_MSG_SCROLL_RESET_F32 /* f32 0.0 */));
    set_fpr(ctx, 2, g_f32(ctx, G_F32_18_0_383C /* f32 18.0 */));
    ctx->gpr[31] = self;
    set_fpr(ctx, 1, g_f32(ctx, G_F32_6_0_3840 /* f32 6.0 */));
    /* reset the line, state and scroll fields to their start values */
    g_w32(ctx, self + MSGTEXT_LINE, 0);
    set_fpr(ctx, 0, g_f32(ctx, G_F32_ONE_3844 /* f32 1.0 */));
    g_w32(ctx, self + MSG_CUR_LINE, 0);
    g_w32(ctx, self + MSG_SEL_BASE, 0);
    g_w32(ctx, self + 0x70, 0);
    g_w32(ctx, self + MSG_SEL_OFFSET, 0);
    g_w32(ctx, self + MSGTEXT_STATE, 0);
    write_f32(ctx, self + MSGTEXT_SCROLL_X, ctx->fpr[3]);
    write_f32(ctx, self + MSGTEXT_SPEED, ctx->fpr[2]);
    g_w32(ctx, self + MSG_GLYPHS_DRAWN, 0);
    write_f32(ctx, self + MSGTEXT_SCROLL_Y, ctx->fpr[3]);
    write_f32(ctx, self + MSGTEXT_SCROLL_STEP, ctx->fpr[1]);
    g_w32(ctx, self + MSG_COLOR, 0);
    write_f32(ctx, self + 0x5C, ctx->fpr[0]);
    write_f32(ctx, self + MSG_ALPHA, ctx->fpr[0]);
    ctx->gpr[0] = g_u32(ctx, self + MSGTEXT_HAS_SUB);
    /* if the sub struct is in use, reset it and the layers too */
    if (ctx->gpr[0] != 0) {
        guest_call(ctx, PSO3_Struct_ResetToHead, self + MSGTEXT_SUB);
        guest_call(ctx, PSO3_TMessageText_GetLinePtrViaThunk2, self + MSGTEXT_LAYERS);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802949C8 PSO3_TMessageText_Dtor (37 instructions). Destructor: frees buffers, deletes owned object via vtable, layers, base dtor, optional heap free. */
void port_TMessageText_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, TMESSAGETEXT_VTABLE);
        /* free the buffers */
    guest_call(ctx, PSO3_TMessageText_FreeBuffers, self);
        /* destroy the owned prompt object through its vtable (slot 8) */
    const u32 obj = g_u32(ctx, self + MSGTEXT_PROMPT);
        if (obj != 0) {
            const u32 method = g_u32(ctx, g_u32(ctx, obj) + VT_DESTROY);
            ctx->gpr[12] = method;
            ctx->ctr = method;
            guest_call(ctx, method, obj, 1);
            g_w32(ctx, self + MSGTEXT_PROMPT, 0);
        }
        /* delete the layers, run the base dtor, free when the delete flag is positive */
    guest_call(ctx, PSO3_TMessageText_DeleteLayers, self);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80295840 PSO3_TMessageText_SetWaitPrompt (37 instructions). Destroys any old wait-prompt object; if enabled creates a new one (state 3) else clears state; then resets fast-forward. */
void port_TMessageText_SetWaitPrompt(CPUState* ctx) {
    const u32 self = ctx->gpr[3], enable = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = enable;
    /* destroy the old wait-prompt object, if any */
    const u32 prompt = g_u32(ctx, self + MSGTEXT_PROMPT);
    if (prompt != 0) {
        const u32 method = g_u32(ctx, g_u32(ctx, prompt) + VT_DESTROY);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, prompt, 1);
        g_w32(ctx, self + MSGTEXT_PROMPT, 0);
    }
    /* enabled: state 3 and a new prompt object; disabled: state 0 */
    if ((s32)enable != 0) {
        g_w32(ctx, self + MSGTEXT_STATE, 3);
        const u32 obj = guest_call(ctx, PSO3_TAeAnimClipPlayer_Create_Thunk, 0);
        g_w32(ctx, self + MSGTEXT_PROMPT, obj);
        guest_call(ctx, PSO3_CardObjFlags_Set20_8024F244, g_u32(ctx, self + MSGTEXT_PROMPT));
    } else {
        g_w32(ctx, self + MSGTEXT_STATE, 0);
    }
    /* reset fast-forward */
    guest_call(ctx, PSO3_TMessageText_SetFastForward, self, 0);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029BCE8 PSO3_TCCRuleSelectMenu_LoadRuleIndices (38 instructions). Zeroes the two index arrays, then converts the current, player-default and default rule tables to menu indices. */
void port_TCCRuleSelectMenu_LoadRuleIndices(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    /* the current rules, the player defaults and the default table */
    const u32 cur = guest_call(ctx, PSO3_RuleMenu_GetCurrentRules, self);
    ctx->gpr[31] = cur;
    const u32 playerDef = guest_call(ctx, PSO3_RuleMenu_GetDefaultTableForPlayer, cur);
    ctx->gpr[30] = playerDef;
    const u32 def = guest_call(ctx, PSO3_RuleMenu_GetDefaultTable, playerDef);
    ctx->gpr[29] = def;
    /* zero the two index arrays */
    u32 off = 0;
    s32 i = 0;
    while (i < (s32)g_u32(ctx, self + RULESEL_COUNT)) {
        const u32 p = self + off;
        i++;
        g_w32(ctx, p + RULESEL_CUR, 0);
        off += 4;
        g_w32(ctx, p + RULESEL_PLAYER, 0);
    }
    /* convert each rule table to menu indices */
    guest_call(ctx, PSO3_TCCRuleSelectMenu_RulesToMenuIndices, cur, self + RULESEL_CUR);
    guest_call(ctx, PSO3_TCCRuleSelectMenu_RulesToMenuIndices, playerDef, self + RULESEL_PLAYER);
    guest_call(ctx, PSO3_TCCRuleSelectMenu_RulesToMenuIndices, def, self + RULESEL_DEFAULT);
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8029D9AC PSO3_TCCBattlePrepMenu_StateLaunch (38 instructions). Advances the story map if card battle/local idx, then changes card mode 0x14 or sets menu state 0xA / 0xC. */
void port_TCCBattlePrepMenu_StateLaunch(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* card battle or local idx 0x5BAC: advance the story map */
    if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0 || guest_call(ctx, PSO3_Battle_IsLocalIdxEq5BAC) != 0)
        guest_call(ctx, PSO3_Story_TryAdvanceMap);
    /* a map bin exists: change card mode 0x14; else go to menu state 0xA (card battle) or 0xC */
    if (guest_call(ctx, PSO3_Scenario_HasMapBinForScene) != 0) {
        guest_call(ctx, PSO3_CardMode_Change, CARDMODE_BATTLE_START);
    } else if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0) {
        if (guest_call(ctx, PSO3_Battle_IsLocalIdxEq5BAC) != 0)
            guest_call(ctx, PSO3_TCardDemo_RecordBattleState);
        guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, MENU_STATE_BATTLE);
    } else {
        guest_call(ctx, PSO3_TCardDemo_RecordBattleStateThunk);
        guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, MENU_STATE_OTHER);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802A4200 PSO3_Packet_SetLocalPlayerSlotAndSwap (10 instructions). Writes the local player slot (r13-0x5bb8) into the packet at +2 and byte-swaps it. */
void port_Packet_SetLocalPlayerSlotAndSwap_a96(CPUState* ctx) {
    const u32 packet = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* the local player slot goes into the packet halfword at +2 (shared with the size field), then byte-swap */
    g_w16(ctx, packet + PKT_SIZE, g_u32(ctx, G_GAME_HUD_SEAT));
    guest_call(ctx, PSO3_ByteSwap16At2And32Alt2, packet);
    port_frame_leave(ctx, 0x10);
}

/** 802B5174 PSO3_TWindowBase_GetEntry_Thunk (38 instructions). Fetches entries (cursor-1 wrapped) and stores a computed float pair at sp+8, then CopyPairOrDefault and ClampGap. */
void port_TWindowBase_GetEntry_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    /* the cursor entry and the previous one (wrapping to the last) */
    const u32 cursor = g_u32(ctx, self + TWIN_CURSOR);
    ctx->gpr[4] = cursor;
    s32 prev = (s32)cursor - 1;
    if (prev < 0) prev = (s32)g_u32(ctx, self + TWIN_ENTRY_COUNT) - 1;
    ctx->gpr[30] = (u32)prev;
    const u32 entryA = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, cursor);
    ctx->gpr[31] = entryA;
    const u32 entryB = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, (u32)prev);
    /* pair.x = scroll - 4.0 - 9.0; pair.y = prev.y + prev.h - cur.y */
    double f2 = g_f32(ctx, self + TWIN_SCROLL_Y);
    double f1 = g_f32(ctx, G_F64_512_0 /* f32 4.0 */);
    double f0 = g_f32(ctx, G_F32_9_0_3B14 /* f32 9.0 */);
    f1 = (float)(f2 - f1);
    f0 = (float)(f1 - f0);
    write_f32(ctx, sp + STK_PAIR_X, f0);
    f2 = g_f32(ctx, entryB + TWENTRY_Y);
    f1 = g_f32(ctx, entryB + TWENTRY_H);
    f0 = g_f32(ctx, entryA + TWENTRY_Y);
    f1 = (float)(f2 + f1);
    f0 = (float)(f1 - f0);
    write_f32(ctx, sp + STK_PAIR_Y, f0);
    set_fpr(ctx, 0, f0);
    set_fpr(ctx, 1, f1);
    set_fpr(ctx, 2, f2);
    /* store the pair, then clamp the gap */
    guest_call(ctx, PSO3_CopyPairOrDefault, g_u32(ctx, self + TWIN_PAIR_OBJ), sp + STK_PAIR_X);
    guest_call(ctx, PSO3_Float_ClampGap_ThunkD, self);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802B5364 PSO3_TWindowMessageScrollBar_Update (39 instructions). Resets the scroll value unless flag bit 1 is set, bumps the object when it is >= the threshold, then scrolls and redraws the window parts. */
void port_TWindowMessageScrollBar_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* unless flag bit 1 is set, reset the scroll value to 0x01000000 */
    if ((g_u32(ctx, self + TWIN_SCROLL_FLAGS) & 2) == 0) g_w32(ctx, self + TWIN_SCROLL_VALUE, 0x01000000u);
    /* convert it to float (int -> double magic) */
    const u32 val = g_u32(ctx, self + TWIN_SCROLL_VALUE);
    g_w32(ctx, sp + STK_F64_HI, 0x43300000u);
    g_w32(ctx, sp + STK_F64_LO, val ^ 0x80000000u);
    ctx->gpr[3] = 0x80420000u; /* lis -0x7fbe */
    set_fpr(ctx, 2, read_f64(ctx, F64_MAGIC_SIGNED_B)); /* lis -0x7fbe; lfd -0x3f8 */
    set_fpr(ctx, 0, g_f32(ctx, G_F32_7_5_3B18 /* f32 7.5: threshold */));
    set_fpr(ctx, 1, (float)(read_f64(ctx, sp + STK_F64_HI) - ctx->fpr[2]));
    /* at or above the threshold: bump the pair object */
    if (ctx->fpr[1] > ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0])
        guest_call(ctx, PSO3_Object_Inc8, g_u32(ctx, self + TWIN_PAIR_OBJ));
    /* scroll, then redraw the window parts */
    guest_call(ctx, PSO3_TWindowMessageScrollBar_ApplyScrollDelta, self);
    guest_call(ctx, PSO3_TWindowMessage_StepScroll, self);
    guest_call(ctx, PSO3_TWindow_Thunk150ebc, self);
    guest_call(ctx, PSO3_WinParts_DrawAll, self, self + TWIN_PARTS_RECT);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TFileBrowserList view fields (named in readability round 3). */
enum {
    FBL_VIEW_SCROLL_LIST = 0x28,   /* the scroll list of the view object */
};

/** 802BB1B8 PSO3_TFileBrowserList_EnterFolder (39 instructions). If the cursor entry is a folder, pushes it on the path list and resets the view; returns 1 on success. */
void port_TFileBrowserList_EnterFolder(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* only a folder entry can be entered */
    if (guest_call(ctx, PSO3_TFileBrowserList_IsEntryFolder, self) == 0) {
        ctx->gpr[3] = 0;
    } else {
        /* push the entry (low 28 bits) on the path list */
    const u32 list = g_u32(ctx, self + FILEBROWSER_LIST);
        const u32 cursor = g_u32(ctx, self + FILEBROWSER_CURSOR);               /* lwz r5, 0x2c(r31): still live in r5 at the call */
        const u32 entry = g_u32(ctx, list + (cursor << 2));
        if (guest_call(ctx, PSO3_List_AppendEntry5, self + FILEBROWSER_PATHS, entry & 0x0FFFFFFFu, cursor) == 0) {
            ctx->gpr[3] = 0;
        } else {
            /* switch to the new folder: list and rows from the last path entry, cursor reset, view reset */
    g_w32(ctx, self + FILEBROWSER_LIST, guest_call(ctx, PSO3_List_GetLastEntryValueA, self + FILEBROWSER_PATHS));
            g_w32(ctx, self + FILEBROWSER_ROWS, guest_call(ctx, PSO3_List_GetLastEntryValueB, self + FILEBROWSER_PATHS));
            guest_call(ctx, PSO3_TFileBrowserList_SetCursorClamped, self, 0);
            const u32 sub = g_u32(ctx, self + FILEBROWSER_SUB);
            guest_call(ctx, PSO3_ScrollList_ResetCursorAndLayout, g_u32(ctx, sub + FBL_VIEW_SCROLL_LIST));
            ctx->gpr[3] = 1;
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802C7B98 PSO3_TCCTitleSelPlayerSide_UpdateStates (39 instructions). Runs the handler for state 1/2/3; state 4 requests a scene change (or copies state), closes the menu and deletes the object. */
void port_TCCTitleSelPlayerSide_UpdateStates(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* run the handler of the current state */
    switch ((s32)g_u32(ctx, self + TITLESEL_STATE)) {
    case 1: guest_call(ctx, PSO3_TCCTitleSelPlayerSide_State1_BuildLayout, self); break;
    case 2: guest_call(ctx, PSO3_TCCTitleSelPlayerSide_State2_HandleInput, self); break;
    case 3: guest_call(ctx, PSO3_TCCTitleSelPlayerSide_State3_FadeOut, self); break;
    case 4:
        /* state 4: no choice made copies the state, else request scene 0xE; then close and delete */
    if ((s32)g_u32(ctx, self + TITLESEL_CHOICE) == -1) guest_call(ctx, PSO3_Copy77E0To77DC_C, self);
        else guest_call(ctx, PSO3_Scene_Request_8000EA98, 0xE);
        guest_call(ctx, PSO3_TCCMenuSeqBase_RequestClose, self);
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        break;
    default: break;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802F5834 PSO3_SE_Play_Thunk5 (26 instructions). Unless bit 8 of the halfword at +2 is set, plays SE 0x51424 if the object check passes, else SE 0x51437. */
void port_SE_Play_Thunk5(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* unless the object is muted, play one of two SEs depending on the object check */
    if ((g_u16(ctx, self + 2) & SE_OBJ_MUTED) == 0) {
        if (guest_call(ctx, PSO3_Object_CheckBit2Of2Clear, self) != 0) {
            guest_call(ctx, PSO3_SE_Play_80130608, 0x51424, 0, 0, 0);
        } else {
            guest_call(ctx, PSO3_SE_Play_80130608, 0x51437, 0, 0, 0);
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 802F6E38 PSO3_TWindow_Entry_IsSelectableB (39 instructions). Fetches the window entry, resets its 4 slots to 0xFF909090, builds a flag mask (2, |1 selectable, |4 / |8 from entry flags 0x8 / 0x10) and calls WEntry_SetFlag1. */
void port_TWindow_Entry_IsSelectableB(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 arg4 = (u32)(s32)(s16)ctx->gpr[4];
    const u32 saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 mask = 2;
    ctx->gpr[27] = self;
    ctx->gpr[29] = mask;
    /* fetch the entry and reset its 4 slots to the default colour */
    const u32 entry = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, arg4);
    ctx->gpr[30] = entry;
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[28] = i;
        ctx->gpr[31] = 0xFF910000u;
        guest_call(ctx, PSO3_Table_SetSlot20, entry, i, SLOT_COLOR_DEFAULT);
    }
    ctx->gpr[28] = 4;
    /* build the flag mask: 2, +1 selectable, +4 / +8 from entry flags 0x8 / 0x10 */
    if (guest_call(ctx, PSO3_TWindowMenu_Entry_IsSelectable, entry) != 0) mask |= 1;
    const u32 flags = g_u16(ctx, entry + TWENTRY_FLAGS);
    if (flags & TWENTRY_FLAG_8) mask |= 4;
    if (flags & TWENTRY_FLAG_10) mask |= 8;
    ctx->gpr[29] = mask;
    /* apply it */
    guest_call(ctx, PSO3_WEntry_SetFlag1_Thunk, self, entry, mask);
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802F6ED4 PSO3_TWindow_Entry_IsSelectableA (39 instructions). Initialises the entry's 4 slots, builds a flag mask from selectability and entry bits, calls SetFlag1. */
void port_TWindow_Entry_IsSelectableA(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 index = (u32)(s32)(s16)ctx->gpr[4];
    const u32 arg5 = ctx->gpr[5];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[27] = self;
    ctx->gpr[28] = arg5;
    u32 mask = 0;
    ctx->gpr[30] = mask;
    /* fetch the entry and initialise its 4 slots with arg5 */
    const u32 entry = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, index, arg5);
    ctx->gpr[31] = entry;
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[29] = i;
        guest_call(ctx, PSO3_Table_SetSlot20, entry, i, arg5);
    }
    ctx->gpr[29] = 4;
    /* build the flag mask: +1 selectable, +4 / +8 from entry flags 0x8 / 0x10 */
    if (guest_call(ctx, PSO3_TWindowMenu_Entry_IsSelectable, entry) != 0) mask |= 1;
    const u32 bits = g_u16(ctx, entry + TWENTRY_FLAGS);
    ctx->gpr[3] = bits;
    if (bits & TWENTRY_FLAG_8) mask |= 4;
    if (bits & TWENTRY_FLAG_10) mask |= 8;
    ctx->gpr[30] = mask;
    /* apply it */
    guest_call(ctx, PSO3_WEntry_SetFlag1_Thunk, self, entry, mask);
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802F72C4 PSO3_TWindowMenuStringLayout_UpdateSlideY (39 instructions). Eases the Y offset at +0x70 toward its target over the frame count at +0x54. */
void port_TWindowMenuStringLayout_UpdateSlideY(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* target: the current entry y when flag 0x20 is set, else 0.0 */
    if (g_u16(ctx, self + SLIDE_FLAGS) & 0x20) {
        const u32 entry = guest_call(ctx, PSO3_TWindowMenuStringLayout_GetCurrentEntry, self);
        set_fpr(ctx, 4, g_f32(ctx, entry + TWENTRY_Y));
    } else {
        set_fpr(ctx, 4, g_f32(ctx, G_F32_ZERO_434C /* f32 0.0: default target */));
    }
    /* no frames: jump to the target; else move by a fraction of the remaining distance */
    const u32 frames = g_u32(ctx, self + SLIDE_FRAMES);
    if (frames == 0) {
        write_f32(ctx, self + SLIDE_Y, ctx->fpr[4]);
    } else {
        set_fpr(ctx, 1, g_f32(ctx, self + SLIDE_TARGET_A));
        set_fpr(ctx, 0, g_f32(ctx, self + SLIDE_TARGET_B));
        ctx->gpr[3] = F64_MAGIC_UNSIGNED;
        set_fpr(ctx, 2, g_f32(ctx, G_F32_HALF_4358 /* f32 0.5 */));
        set_fpr(ctx, 0, (float)(ctx->fpr[1] - ctx->fpr[0]));
        g_w32(ctx, sp + STK_F64_LO, frames);
        set_fpr(ctx, 3, g_f32(ctx, self + SLIDE_Y));
        g_w32(ctx, sp + STK_F64_HI, 0x43300000u);
        fmadds_to_fpr(ctx, 4, 2, 0, 4);
        ctx->fpr[1] = read_f64(ctx, F64_MAGIC_UNSIGNED);
        ctx->fpr[0] = read_f64(ctx, sp + STK_F64_HI);
        set_fpr(ctx, 2, (float)(ctx->fpr[4] - ctx->fpr[3]));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
        set_fpr(ctx, 0, (float)(ctx->fpr[2] / ctx->fpr[0]));
        set_fpr(ctx, 0, (float)(ctx->fpr[3] + ctx->fpr[0]));
        write_f32(ctx, self + SLIDE_Y, ctx->fpr[0]);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802FA2A4 PSO3_TCAeLayKirikaeZ_Ctor (36 instructions). Constructs the frame base, sets vtable/class name/defaults, rebuilds the sprite and resets the animation. */
void port_TCAeLayKirikaeZ_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* construct the frame base */
    guest_call(ctx, PSO3_TCAeFrm_Ctor, self);
    /* set the vtable member, the class name and the defaults */
    g_w32(ctx, self + KIRIKAEZ_VT_MEMBER, KIRIKAEZ_VTABLE);
    guest_call(ctx, PSO3_TCFrameItem_SetClassName, self, self, KIRIKAEZ_CLASS_NAME);
    g_w32(ctx, self + KIRIKAEZ_B, 0xFFFFFFFFu);
    g_w32(ctx, self + KIRIKAEZ_A, 0xFFFFFFFFu);
    g_w32(ctx, self + KIRIKAEZ_D8, 1);
    /* rebuild the sprite */
    guest_call(ctx, PSO3_TCAeFrm_RebuildSprite_8021DFF4, self, 0x10);
    /* reset the animation when there is one */
    u32 anim = g_u32(ctx, self + KIRIKAEZ_ANIM);
    if (anim != 0) {
        guest_call(ctx, PSO3_AeAnim_SetMode_8024F1E4, anim, 0);
        anim = g_u32(ctx, self + KIRIKAEZ_ANIM);
        set_fpr(ctx, 1, g_f32(ctx, G_F32_ZERO_43A8 /* f32 0.0 */));
        guest_call(ctx, PSO3_Ae_SetF30_8024F298, anim);
    }
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}
