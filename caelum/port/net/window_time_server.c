/* online8.c - online / lobby / chat / network batch 8: online session start and stop, the online login
 * handler, the card-mode switch to online rules, the deck validator the server runs, the trade-card server
 * object, the local card-server (lobby root) helpers, the chat-target busy tests and the server-time window.
 *
 * Every function here is a port of recompiled PowerPC code; see port.h for the rules of a port. All callees go
 * through guest_call (ported or not). Functions that save callee-saved registers (stmw / stw r31) need no code
 * for that: the port wrapper writes those frame words and a port simply never touches r29..r31 / f31.
 * Several of them call the 64-bit unsigned divide helper 0x80340950 with the 64-bit time base of
 * 0x8031E718 in r3:r4, the divisor 0:r6 (the bus clock word at 0x800000F8 divided by 4): the quotient's low
 * word comes back in r4.
 *
 * Host-side effects: the online login / session functions start or end network sessions, the TWindowTimeServer
 * functions draw a frame. Not rewindable by a fuzzer. */

#include "port.h"
#include "leafops.h"

void port_TObjSuisouLobby_ClassInit(CPUState* ctx);
void port_SysInit_RunSceneTermTables(CPUState* ctx);
void port_OnlineLogin_Handler(CPUState* ctx);
void port_CardMode_SwitchToOnlineRules(CPUState* ctx);
void port_Session_OnlineTerm(CPUState* ctx);
void port_Session_OnlineInit(CPUState* ctx);
void port_TObjPlayer_CreateInLobby(CPUState* ctx);
void port_Battle_ValidateDeckServer(CPUState* ctx);
void port_TAdDrawLineTask_ClearFlag10ViaThunk2(CPUState* ctx);
void port_BattleStats_GetWithLineTaskReset(CPUState* ctx);
void port_TCardEntryMenu_StateShowServerMessage(CPUState* ctx);
void port_TAdDrawLineTask_ClearFlag10_Thunk2(CPUState* ctx);
void port_LoginTimestamps_Update(CPUState* ctx);
void port_TTradeCardServer_Dtor(CPUState* ctx);
void port_TTradeCardServer_Ctor(CPUState* ctx);
void port_SysInit_TradeCardServer_Term(CPUState* ctx);
void port_TLobby_CreateLocalCardServer(CPUState* ctx);
void port_SysInit_CardLobbyRoot_Term(CPUState* ctx);
void port_SysInit_CardLobbyRoot_Init(CPUState* ctx);
void port_Lobby_IsCounterFreeForPlayer(CPUState* ctx);
void port_ChatTarget_IsBusy(CPUState* ctx);
void port_TWindowTimeServer_UpdateServerTimeText(CPUState* ctx);
void port_TWindowTimeServer_DrawFrame(CPUState* ctx);
void port_TWindowTimeServer_Render(CPUState* ctx);
void port_TWindowTimeServer_Update(CPUState* ctx);
void port_TWindowTimeServer_Dtor(CPUState* ctx);
void port_TWindowTimeServer_Ctor(CPUState* ctx);

/* ---- callees ---- */
static const u32 K_memset                   = SDK_memset;
static const u32 K_memmove                  = SDK_memmove;
static const u32 K_Scene_GetCurrentSub      = PSO3_Scene_GetCurrentSub_8011BAB0;
static const u32 K_TimeBase_Get64           = SDK_OSGetTime;   /* 64-bit time base in r3:r4 */
static const u32 K_UDiv64                   = SDK___div2i;   /* (r3:r4) / (r5:r6), quotient in r3:r4 */
static const u32 K_UIObject_MarkForDelete   = PSO3_UIObject_MarkForDelete_80017B74;
static const u32 K_Alloc                    = PSO3_Heap_Alloc_80134514;   /* alloc(size) */
static const u32 K_TaskObj_Ctor             = PSO3_TObject_Ctor_80134A60;   /* base-object constructor (this, flag) */
static const u32 K_TaskObj_Dtor             = PSO3_TObject_Dtor;
static const u32 K_TaskObj_Free             = PSO3_Heap_Free;
static const u32 K_TObjPlayer_GetBySlot     = PSO3_TObjPlayer_GetBySlot_800D7910;
static const u32 K_TObjPlayer_Create        = PSO3_TObjPlayer_Create;
static const u32 K_Scene_IsOnlineLobby      = PSO3_Scene_IsLobbyRoot;


/* ---- names for offsets, stack slots and constants used below (names only; values are the game's) ---- */
/* r13-relative globals (SMALL_DATA offsets) */
enum {
    SD_ONLINE_RATING      = -0x43FC,   /* last accepted rating value of the login handler */
    SD_SESSION_ENDED      = -0x6D28,   /* 1 after the online session was terminated, 0 after init */
    SD_SESSION_OBJECT     = -0x4434,   /* object deleted at session end */
    SD_RULES_LOCK         = -0x55F0,   /* halfword: nonzero blocks the switch to online rules */
    SD_ONLINE_FLAG        = -0x4404,   /* flag byte, copied to SD_ONLINE_FLAG_COPY */
    SD_ONLINE_FLAG_COPY   = -0x4403,
    SD_SLOT_PRESENT       = -0x43E0,   /* byte array: slot seen in the lobby */
    SD_TRADE_SERVER       = -0x41D8,   /* the global TTradeCardServer instance */
    SD_TRADE_CLASS_WORD   = -0x6A90,   /* word copied to the trade server at +0 */
    SD_CARD_LOBBY_ROOT    = -0x4158,   /* the card-lobby root object */
    SD_CARD_SERVER_WORD   = -0x4154,   /* word at +0x3F0 of the local card server */
    SD_NO_LOCAL_SERVER    = -0x6A30,   /* nonzero: no local card server is created */
    SD_TIMESERVER_WORD    = -0x66E8    /* word copied to the TWindowTimeServer at +0 */
};

/* constants */
#define OS_BUS_CLOCK_ADDR     0x800000F8u   /* bus clock word; time base / (bus clock / 4) = seconds */
#define SESSION_TABLES_BASE   G_SESSION_TABLES_BASE   /* session tables block */
#define SESS_EXPIRE_DELAY     0x127500u     /* 1209600 s = 14 days after the start time */
#define PLAYER_TABLE_COUNT    4             /* 4 player objects in the pointer table */

/* the session tables (offsets from SESSION_TABLES_BASE) */
enum {
    SESSTAB_PLAYER_PTRS = 0x38,    /* 4 pointers to player objects */
    SESSTAB_BYTE_348    = 0x348,
    SESSTAB_RULES_A     = 0x360,   /* 0x110 bytes: copy of the packet rules */
    SESSTAB_RULES_B     = 0x470,   /* 0x138 bytes: second copy */
    SESSTAB_STATUS      = 0x5A8    /* 4 entries of 0x14 bytes */
};

/* the online session record (what GetBattleStats(0) returns) */
enum {
    SESS_RANK_LIMIT     = 0x1FD0,  /* largest accepted |rating value| */
    SESS_LOGIN_TS_0     = 0x20E8,  /* five login timestamps, shifted up by one place on each login */
    SESS_LOGIN_TS_1     = 0x20EC,  /* newest timestamp */
    SESS_START_TIME     = 0x2114,  /* 0 until the session got a start time */
    SESS_TIME           = 0x2118,  /* time base / (bus clock / 4) at login */
    SESS_EXPIRE_TIME    = 0x211C   /* SESS_TIME + SESS_EXPIRE_DELAY */
};

/* the rules packet of CardMode_SwitchToOnlineRules */
enum {
    PKT_RULES_COPY      = 8,       /* the rules copied into the session tables */
    PKT_MODE            = 0x11A,   /* signed byte: card mode passed on */
    PKT_FIELD_124       = 0x124,   /* signed word, offline when >= 0 */
    PKT_HAS_FLAGS       = 0x140    /* byte: nonzero -> full switch */
};

/* object layout shared by the virtual-call helpers */
enum {
    OBJ_VTABLE          = 0x18,    /* -> vtable */
    VT_DTOR             = 0x8,     /* vtable slot: destructor (this, delete flag) */
    VT_CARD_LOOKUP      = 0x1C     /* card database vtable slot: look a card id up */
};

/* deck validator */
enum {
    DECK_CARDS          = 0x1F,    /* 31 halfword card ids, id 0 = the story character */
    CARD_TYPE_BYTE      = 0x44,    /* type byte in a card record: 0/1 story character, 2/3 sided cards */
    DECK_ERR_LIST       = -0x7C,   /* unknown card in the list */
    DECK_ERR_FIRST      = -0x80,   /* unknown / wrong first card */
    DECK_ERR_MAX_COPIES = -0x7F,   /* a card used more than 3 times */
    DECK_ERR_LIMIT      = -0x7B,   /* more copies than the limit table allows */
    DECK_ERR_TYPE       = -0x7A,   /* unknown card or a story-character type */
    DECK_ERR_SIDE_A     = -0x7E,   /* type-2 card with side != 0 */
    DECK_ERR_SIDE_B     = -0x7D    /* type-3 card with side != 1 */
};

/* the draw-line task: child object */
enum { LINETASK_CHILD = 0x64, LINETASK_ARG_C0 = 0xC0, LINETASK_ARG_D8 = 0xD8, OBJ_FLAGS_4C = 0x4C };

/* the server-time window */
enum {
    TSW_SHOW_FRAME      = 0x64,    /* word: nonzero draws the frame */
    TSW_PARTS           = 0x24,    /* the window parts block */
    TSW_LEFT_X          = 0x34,    /* f32: left edge of the window */
    TSW_WIDTH           = 0x3C,    /* f32: window width */
    WENTRY_TEXT_W       = 0x14,    /* f32: entry text width (TWindowBase entry) */
    LOBBYREC_SERVER_MSG = 0x2760,  /* s8 string: server message of the lobby record */
    PLAYER_BLOCK_IS_CPU = 0x1B7B,  /* s8 (name as in battle_125.c) */
    PLAYER_LIVE_FLAG    = 0x3F,    /* u8, non-zero while the player slot is live */
    PLAYER_LOBBY_REC8   = 0xDAC,   /* TObjPlayer: lobby record head */
    VT_ACTIVATE         = 0x20,    /* vtable slot: activate(self) */
    CARDSRV_WORD_3F0    = 0x3F0,   /* TCardServerBase: word at +0x3F0 */
    TSRV_FLAGS          = 0x1C,    /* TTradeCardServer fields (names as in net.c) */
    TSRV_COUNTDOWN      = 0x20,
    TSRV_STATE          = 0x24,
    TSRV_SIDE_ARG       = 0x28,
    TSRV_REQ            = 0x2C,    /* request slots */
    TSRV_ANS            = 0x34,    /* answer slots */
    /* the window rectangle record passed to DrawFrame */
    RECT_X              = 0,
    RECT_Y              = 4,
    RECT_W              = 8,
    RECT_COLOR          = 0x34,
    RECT_SCALE          = 0x38,
    /* stack: the magic-number int to float conversion and the truncated result */
    STK_MAGIC_HI        = 8,       /* 0x43300000 */
    STK_MAGIC_LO        = 0xC,     /* the int xor 0x80000000 */
    STK_TRUNC_HI        = 0x10,
    STK_TRUNC_LO        = 0x14,    /* the truncated integer */
    /* stack: the sprite quad block built by DrawFrame */
    STK_QUAD            = 8,
    STK_QUAD_X0         = 8,
    STK_QUAD_Y0         = 0xC,
    STK_QUAD_X1         = 0x10,
    STK_QUAD_Y1         = 0x14,
    STK_QUAD_U0         = 0x18,
    STK_QUAD_V0         = 0x1C,
    STK_QUAD_U1         = 0x20,
    STK_QUAD_V1         = 0x24,
    STK_SAVED_F31       = 0x30
};

/* float constants of the server-time window, as offsets from r2 (GUEST_R2 + off) */
enum {
    CP_TIME_DIVISOR     = -0x30F0,   /* f32 30.0: server time divisor */
    CP_F32_17_0         = -0x30EC,   /* f32 17.0: text offset */
    CP_F32_M1_0         = -0x30E8,   /* f32 -1.0 */
    CP_SCALE_BIAS       = -0x30E4,   /* f32 0.0299 */
    CP_F32_32_0         = -0x30E0,   /* f32 32.0: quad width */
    CP_F32_29_0         = -0x30DC,   /* f32 29.0: quad height */
    CP_UV_0_4453        = -0x30D8,   /* f32 0.4453125 */
    CP_UV_0_4258        = -0x30D4,   /* f32 0.42578125 */
    CP_UV_0_5703        = -0x30D0,   /* f32 0.5703125 */
    CP_UV_0_5391        = -0x30CC,   /* f32 0.5390625 */
    CP_F32_64_0         = -0x30C8,   /* f32 64.0 */
    CP_UV_0_6953        = -0x30C4,   /* f32 0.6953125 */
    CP_UV_0_8203        = -0x30C0,   /* f32 0.8203125 */
    CP_F32_14_0         = -0x30BC    /* f32 14.0 */
};

/* the object at `obj` deleted through its virtual destructor (vtable at +0x18, slot at +8) with flag 1 */
static void vdelete(CPUState* ctx, u32 obj) {
    guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + VT_DTOR), obj, 1u);
}

/* =====================================================================================
 * 0x801D8C84  PSO3_TObjSuisouLobby_ClassInit  (23 instructions)
 * Allocates a 0x444-byte object and, if the allocation worked, constructs it (class descriptor
 * 0x8046C840, kind 5). The object (or 0) goes to r13-0x4940; the result of 0x801D09E4 to r13-0x493C.
 * ===================================================================================== */
void port_TObjSuisouLobby_ClassInit(CPUState* ctx)
{
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444u);
    if (obj != 0)
        obj = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, obj, 5u, G_PTR_STR_BM_OBJ_LOBBY_SUISOU_BML, 0u, 0u, 0u, 0u);
    g_w32(ctx, G_TOBJSUISOULOBBY_BML, obj);
    const u32 r = guest_call(ctx, PSO3_Global_Get49b4);
    g_w32(ctx, SMALL_DATA(-0x493C), r);
}

/* =====================================================================================
 * 0x801F4554  PSO3_SysInit_RunSceneTermTables  (12 instructions)
 * Runs five scene-termination routines in a row, with no arguments.
 * ===================================================================================== */
void port_SysInit_RunSceneTermTables(CPUState* ctx)
{
    guest_call(ctx, PSO3_SysInit_MapGvm_Term);
    guest_call(ctx, PSO3_SysInit_SceneMotion_Term);
    guest_call(ctx, PSO3_SysInit_SceneRel_Term);
    guest_call(ctx, PSO3_SysInit_SetData_Term);
    guest_call(ctx, PSO3_SysInit_Enemy_Term);
}

/* =====================================================================================
 * 0x8022B108  PSO3_OnlineLogin_Handler  (57 instructions)
 * Clears r13-0x43FC. If 0x8022D79C says no (offline) it runs 0x8022B308 and is done. Otherwise, unless
 * 0x8022ACBC is nonzero, it fetches the online session record (0x802A25A4(0)); with a record it resets the
 * login timestamps (0x802A1440, 0x802A0FF4), stores the time base divided by (bus clock / 4) at record+0x2118,
 * asks 0x802A0E48 for a value and, if |value| <= record+0x1FD0, hands it to 0x802A1058 and remembers it at
 * r13-0x43FC. Finally it sends a halfword counter (min(previous + 1, 999)) through 0x8022F7B4/0x8022F7A8 and
 * calls 0x8011782C(0).
 * ===================================================================================== */
void port_OnlineLogin_Handler(CPUState* ctx)
{
    g_w32(ctx, SMALL_DATA(SD_ONLINE_RATING), 0);
    if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) == 0) {
        guest_call(ctx, PSO3_Battle_IsScene0EAnd440CIs1);
        return;
    }
    if (guest_call(ctx, PSO3_IsSlotIndexInvalid) != 0) return;

    const u32 rec = guest_call(ctx, PSO3_GetBattleStats, 0u);
    if (rec != 0) {
        guest_call(ctx, PSO3_RecentOpponents_Update, rec);
        guest_call(ctx, PSO3_LoginTimestamps_Update, rec);
        guest_call(ctx, K_TimeBase_Get64);
        const u32 div = g_u32(ctx, OS_BUS_CLOCK_ADDR) >> 2;
        guest_call(ctx, K_UDiv64, ctx->gpr[3], ctx->gpr[4], 0u, div);
        g_w32(ctx, rec + SESS_TIME, ctx->gpr[4]);
        const s32 v = (s32)guest_call(ctx, PSO3_RankTable_GetRankForScore, g_u32(ctx, G_GAME_HUD_SEAT));
        const s32 lim = g_s32(ctx, rec + SESS_RANK_LIMIT);
        const u32 m = (u32)(v >> 31);
        const s32 absv = (s32)(((u32)v ^ m) - m);
        if (!(lim < absv)) {
            guest_call(ctx, PSO3_Rating_Update, rec, (u32)v);
            g_w32(ctx, SMALL_DATA(SD_ONLINE_RATING), (u32)v);
        }
    }
    const u32 cnt = guest_call(ctx, PSO3_Global_GetHalf1150) & 0xFFFFu;
    const s32 next = (s32)(cnt + 1);
    u32 arg = 0x3E7;
    if (next < 0x3E7) arg = (u32)next;
    guest_call(ctx, PSO3_Global_SetHalf1150, arg & 0xFFFFu);
    guest_call(ctx, PSO3_CharFile_SaveBlocking, 0u);
}

/* =====================================================================================
 * 0x8022D260  PSO3_CardMode_SwitchToOnlineRules  (66 instructions)
 * r3 = the rules/session packet. Unless a flag halfword (r13-0x55F0) is set or the current sub-scene is 0xF it:
 * runs 0x8022ED88(packet), copies packet+8 into two session tables (0x804D6F58: 0x110 bytes, 0x804D7068: 0x138
 * bytes) and, when the byte at packet+0x140 is nonzero, copies a flag byte (r13-0x4404 -> r13-0x4403),
 * runs 0x8022BB20 for slots 0..3, and either (online) runs 0x8022AC8C or (offline, with packet+0x124 >= 0)
 * the login handler 0x8022B108, 0x802BB3C0, builds a record at sp+8 (0x80285D8C) and copies byte +0x3F of the
 * four player objects (pointer table 0x804D6C30) to +0x1B7B, then 0x8023046C(player). Always ends with 0x801EEDE4.
 * Frame 0x5A30 (the record at sp+8).
 * ===================================================================================== */
enum { CMSO_FRAME = 0x5A30 };

void port_CardMode_SwitchToOnlineRules(CPUState* ctx)
{
    const u32 pkt = ctx->gpr[3];
    const u32 base = SESSION_TABLES_BASE;
    const u32 sp = port_frame_enter(ctx, CMSO_FRAME);

    if (g_s16(ctx, SMALL_DATA(SD_RULES_LOCK)) == 0 && guest_call(ctx, K_Scene_GetCurrentSub) != 0xF) {
        guest_call(ctx, PSO3_ByteSwap16At2And32And16Alt6, pkt);
        guest_call(ctx, K_memmove, base + SESSTAB_RULES_A, pkt + PKT_RULES_COPY, 0x110u);
        guest_call(ctx, K_memmove, base + SESSTAB_RULES_B, pkt + PKT_RULES_COPY, 0x138u);
        if (g_s8(ctx, pkt + PKT_HAS_FLAGS) != 0) {
            g_w8(ctx, SMALL_DATA(SD_ONLINE_FLAG_COPY), g_u8(ctx, SMALL_DATA(SD_ONLINE_FLAG)));
            for (u32 i = 0; i < 4; i++) guest_call(ctx, PSO3_Battle_ClearActiveBit, i);
            if (guest_call(ctx, PSO3_IsSlotIndexInvalid) != 0) {
                guest_call(ctx, PSO3_CardMode_ChangeToRulesStage);
            } else if (g_s32(ctx, pkt + PKT_FIELD_124) >= 0) {
                guest_call(ctx, PSO3_OnlineLogin_Handler);
                guest_call(ctx, PSO3_Global_Check440cIs3);
                guest_call(ctx, PSO3_TCardMapData_LoadIntoCurrent, sp + 8, (u32)g_s8(ctx, pkt + PKT_MODE));
                for (u32 i = 0; i < 4; i++) {
                    const u32 p = g_u32(ctx, base + SESSTAB_PLAYER_PTRS + 4 * i);
                    g_w8(ctx, p + PLAYER_BLOCK_IS_CPU, g_u8(ctx, p + PLAYER_LIVE_FLAG));
                }
                ctx->gpr[3] = (u32)g_s8(ctx, pkt + PKT_MODE);
                guest_call(ctx, PSO3_CardMode_Change, ctx->gpr[3]);
            }
        }
        guest_call(ctx, PSO3_Battle_RefreshAllPlayers);
    }
    port_frame_leave(ctx, CMSO_FRAME);
}

/* =====================================================================================
 * 0x8022D8C4  PSO3_Session_OnlineTerm  (23 instructions)
 * Runs 0x802C944C, deletes the object at r13-0x4434 (virtual destructor, flag 1) and clears the pointer if it
 * was set, sets r13-0x6D28 = 1 and clears r13-0x440C. Returns 1.
 * ===================================================================================== */
void port_Session_OnlineTerm(CPUState* ctx)
{
    guest_call(ctx, PSO3_Object_MarkForDeleteAndFree);
    const u32 obj = g_u32(ctx, SMALL_DATA(SD_SESSION_OBJECT));
    if (obj != 0) {
        vdelete(ctx, obj);
        g_w32(ctx, SMALL_DATA(SD_SESSION_OBJECT), 0);
    }
    ctx->gpr[3] = 1;
    g_w32(ctx, SMALL_DATA(SD_SESSION_ENDED), 1);
    g_w32(ctx, G_STORY_MODE_WORD_EZ, 0);
}

/* =====================================================================================
 * 0x8022D920  PSO3_Session_OnlineInit  (65 instructions)
 * Resets the four 0x14-byte entries at 0x804D71A0 (0x80235680 each), clears two bytes of the session tables,
 * r13-0x43FC, runs 0x8022D7C8 and 0x802C9484, clears r13-0x6D28 and r13-0x4404, takes the time base divided by
 * (bus clock / 4) and, when online (0x8022D79C) and the session record (0x802A25A4(0)) exists with no start
 * time yet (+0x2114 == 0), stores the time at +0x2118 / +0x2114 and time + 0x127500 at +0x211C; if it already
 * had one it runs 0x802A0F48(record). Finally clears 0x9000 bytes at 0x804D79C8.
 * ===================================================================================== */
void port_Session_OnlineInit(CPUState* ctx)
{
    const u32 base = SESSION_TABLES_BASE;
    for (u32 i = 0, off = 0; i < 4; i++, off += 0x14)
        guest_call(ctx, PSO3_Struct_InitStatus, base + SESSTAB_STATUS + off);
    g_w8(ctx, base + SESSTAB_RULES_B + 0x110, 0);
    g_w8(ctx, base + SESSTAB_BYTE_348 + 0x13, 0);
    g_w32(ctx, SMALL_DATA(SD_ONLINE_RATING), 0);
    guest_call(ctx, PSO3_BattleClient_AllocMirrors);
    guest_call(ctx, PSO3_AllocAndReadFile);
    /* reset the session flags, then take the time base as seconds */
    g_w32(ctx, SMALL_DATA(SD_SESSION_ENDED), 0);
    g_w8(ctx, SMALL_DATA(SD_ONLINE_FLAG), 0);
    guest_call(ctx, K_TimeBase_Get64);
    const u32 div = g_u32(ctx, OS_BUS_CLOCK_ADDR) >> 2;
    guest_call(ctx, K_UDiv64, ctx->gpr[3], ctx->gpr[4], 0u, div);
    const u32 lo = ctx->gpr[4];                 /* r30 */
    if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0) {
        const u32 rec = guest_call(ctx, PSO3_GetBattleStats, 0u);
        if (rec != 0) {
            if (g_s32(ctx, rec + SESS_START_TIME) == 0) {
                g_w32(ctx, rec + SESS_TIME, lo);
                g_w32(ctx, rec + SESS_START_TIME, lo);
                lf_ca(ctx, (u64)lo + (u64)SESS_EXPIRE_DELAY);       /* addc */
                g_w32(ctx, rec + SESS_EXPIRE_TIME, lo + SESS_EXPIRE_DELAY);
            } else {
                guest_call(ctx, PSO3_CardRegenTimer_Check, rec);
            }
        }
    }
    guest_call(ctx, K_memset, G_MEM_ZERO_BLOCK, 0u, 0x9000u);
}

/* StoredPlayer fields (named in readability round 3). */
enum {
    STORED_CHARACTER = 0x20,   /* character record inside a stored player identity */
};

/* =====================================================================================
 * 0x80230080  PSO3_TObjPlayer_CreateInLobby  (64 instructions)
 * r3 = a player record; its slot is the signed byte at +8. Runs 0x802307A4(record), marks the slot in the
 * flag array r13-0x43E0 (byte = 1). Unless the slot is our own (r13-0x5BB8) or we are not in the online
 * lobby (0x8022CD90) or the slot already has a TObjPlayer: if the slot's "joined" byte (array r13-0x43E4) is
 * set it creates the object (kind 4, from the slot's identity at 0x804E1C7C + slot * 0x43C), copies the lobby
 * record into object+0xDAC (0x80091528) and calls its virtual method +0x20; else, if the halfword at the slot's
 * side record (0x804E2D6C + slot * 0x48C) is 0..3, runs 0x800DBE08(side record). Ends with 0x80230000(slot).
 * ===================================================================================== */
void port_TObjPlayer_CreateInLobby(CPUState* ctx)
{
    const u32 rec = ctx->gpr[3];
    guest_call(ctx, PSO3_ByteSwap16At2_Thunk45, rec);
    g_w8(ctx, SMALL_DATA(SD_SLOT_PRESENT) + (u32)g_s8(ctx, rec + 8), 1);
    const s32 mine = g_s32(ctx, G_GAME_HUD_SEAT);
    if (g_s8(ctx, rec + 8) == mine) return;
    if (guest_call(ctx, K_Scene_IsOnlineLobby) == 0) return;

    const u32 slot = (u32)g_s8(ctx, rec + 8);
    if (guest_call(ctx, K_TObjPlayer_GetBySlot, slot) != 0) return;

    if (g_s8(ctx, G_SC_OWNED_FLAGS + slot) != 0) {
        const u32 ident = G_HUMOR_BATTLE_PLAYERS + slot * 0x43Cu;
        u32 obj = guest_call(ctx, K_TObjPlayer_Create, slot, 4u, ident + STORED_CHARACTER);
        guest_call(ctx, PSO3_Rec8_Copy, obj + PLAYER_LOBBY_REC8, ident);
        guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + VT_ACTIVATE), obj);
    } else {
        const u32 side = G_SYNC_RECORDS + slot * 0x48Cu;
        const u32 v = g_u16(ctx, side);
        if ((s32)v >= 0 && (s32)v < 4)
            guest_call(ctx, PSO3_TObjPlayer_CreateFromSyncRecordWithAlloc, side);
    }
    guest_call(ctx, PSO3_TObjPlayer_CopyPosIfFlag, slot);
}

/* =====================================================================================
 * 0x80273274  PSO3_Battle_ValidateDeckServer  (115 instructions)
 * r3 = the card database object (virtual method +0x1C looks a card id up), r4 = the deck (31 halfword card
 * ids; id 0 is the story character), r5 = optional table of per-card copy limits (halfwords) or 0.
 * Returns 0 if the deck is valid, else a negative code: 0 for no deck pointer; -0x7C an unknown card in the
 * list; -0x80 an unknown / wrong first card (its type byte +0x44 must be 0 or 1, remembered in side);
 * -0x7F a card used more than 3 times; -0x7B more copies than the limit table allows; -0x7A unknown card or
 * a card whose type is 0 or 1; -0x7E a type-2 card with side != 0; -0x7D a type-3 card with side != 1.
 * ===================================================================================== */
void port_Battle_ValidateDeckServer(CPUState* ctx)
{
    const u32 db = ctx->gpr[3];
    const u32 deck = ctx->gpr[4];
    const u32 limits = ctx->gpr[5];

    if (deck == 0) { ctx->gpr[3] = 0; return; }
    for (u32 i = 0; i < DECK_CARDS; i++) {
        const u32 c = guest_call(ctx, g_u32(ctx, g_u32(ctx, db + OBJ_VTABLE) + VT_CARD_LOOKUP), db, (u32)g_s16(ctx, deck + 2 * i));
        if (c == 0) { ctx->gpr[3] = (u32)(s32)DECK_ERR_LIST; return; }
    }
    u32 card = guest_call(ctx, g_u32(ctx, g_u32(ctx, db + OBJ_VTABLE) + VT_CARD_LOOKUP), db, (u32)g_s16(ctx, deck));
    if (card == 0) { ctx->gpr[3] = (u32)(s32)DECK_ERR_FIRST; return; }
    s32 side;
    {
        const s32 t = g_s8(ctx, card + CARD_TYPE_BYTE);
        if (t == 1) side = 1;
        else if (t == 0) side = 0;
        else { ctx->gpr[3] = (u32)(s32)DECK_ERR_FIRST; return; }
    }
    for (u32 k = 1; k < DECK_CARDS; k++) {
        const s32 id = g_s16(ctx, deck + 2 * k);
        s32 same = 0;
        for (u32 j = 1; j <= 30; j++)
            if (id == g_s16(ctx, deck + 2 * j)) same++;
        if (same > 3) { ctx->gpr[3] = (u32)(s32)DECK_ERR_MAX_COPIES; return; }
        if (limits != 0) {
            const s32 lim = (s32)g_u16(ctx, limits + (((u32)id << 1) & 0xFFFFFFFEu));
            if (same > lim) { ctx->gpr[3] = (u32)(s32)DECK_ERR_LIMIT; return; }
        }
        card = guest_call(ctx, g_u32(ctx, g_u32(ctx, db + OBJ_VTABLE) + VT_CARD_LOOKUP), db, (u32)id);
        if (card == 0) { ctx->gpr[3] = (u32)(s32)DECK_ERR_TYPE; return; }
        const s32 t = g_s8(ctx, card + CARD_TYPE_BYTE);
        if (t == 2) {
            if (side != 0) { ctx->gpr[3] = (u32)(s32)DECK_ERR_SIDE_A; return; }
        } else if (t > 2) {
            if (t < 4 && side != 1) { ctx->gpr[3] = (u32)(s32)DECK_ERR_SIDE_B; return; }
        } else if (t >= 0) {
            ctx->gpr[3] = (u32)(s32)DECK_ERR_TYPE; return;
        }
    }
    ctx->gpr[3] = 0;
}

/* =====================================================================================
 * 0x8028C7B4  PSO3_TAdDrawLineTask_ClearFlag10ViaThunk2  (31 instructions)
 * r3 = the task, r5 / r6 = values passed on. If the child object at +0x64 exists: marks it (0x8028FBFC), asks
 * 0x8028B948(task, task+0xD8 value, task+0xC0 value, r5) and, if that answers nonzero, sets the child's
 * value from 0x8027E368() (0x8028FBF4); then sets the child's second value to r6 (0x8028FBE0). Returns 0.
 * ===================================================================================== */
void port_TAdDrawLineTask_ClearFlag10ViaThunk2(CPUState* ctx)
{
    const u32 task = ctx->gpr[3];
    const u32 a5 = ctx->gpr[5];
    const u32 a6 = ctx->gpr[6];
    const u32 child = g_u32(ctx, task + LINETASK_CHILD);
    if (child != 0) {
        guest_call(ctx, PSO3_TAdDrawLineTask_ClearFlag10_Thunk2, child);
        if (guest_call(ctx, PSO3_Stage_GetRecordPtr, task, g_u32(ctx, task + LINETASK_ARG_D8), g_u32(ctx, task + LINETASK_ARG_C0), a5) != 0) {
            const u32 v = guest_call(ctx, PSO3_Object_GetSignedHalf4C);
            guest_call(ctx, PSO3_Object_SetHalf24, g_u32(ctx, task + LINETASK_CHILD), v);
        }
        guest_call(ctx, PSO3_Object_CopyVec2To40, g_u32(ctx, task + LINETASK_CHILD), a6);
    }
    ctx->gpr[3] = 0;
}

/* =====================================================================================
 * 0x8028C830  PSO3_BattleStats_GetWithLineTaskReset  (36 instructions)
 * r3 = the task, r4 / r5 / r6 = values. Unless r13-0x440C == 1 or the child at +0x64 is missing: marks the
 * child (0x8028FBFC), calls 0x8028C8C0(task, r4, r5, &local, 0) and, if it stored a record pointer in the
 * local (sp+8), gives the record's first halfword (signed) to the child (0x8028FBF4); then sets the child's
 * second value to r6 (0x8028FBE0). Returns 0. Frame 0x20.
 * ===================================================================================== */
void port_BattleStats_GetWithLineTaskReset(CPUState* ctx)
{
    const u32 task = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x20);
    if (g_s32(ctx, G_STORY_MODE_WORD_EZ) != 1) {
        const u32 child = g_u32(ctx, task + LINETASK_CHILD);
        if (child != 0) {
            guest_call(ctx, PSO3_TAdDrawLineTask_ClearFlag10_Thunk2, child);
            guest_call(ctx, PSO3_GetBattleStats_Thunk4, task, a4, a5, sp + 8, 0u);
            const u32 rec = g_u32(ctx, sp + 8);
            if (rec != 0)
                guest_call(ctx, PSO3_Object_SetHalf24, g_u32(ctx, task + LINETASK_CHILD), (u32)g_s16(ctx, rec));
            guest_call(ctx, PSO3_Object_CopyVec2To40, g_u32(ctx, task + LINETASK_CHILD), a6);
        }
    }
    ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x20);
}

/* =====================================================================================
 * 0x8028F174  PSO3_TCardEntryMenu_StateShowServerMessage  (60 instructions)
 * r3 = the menu. If 0x8022B2F0 says so, or the server message cannot be shown, the menu goes to state 3
 * (0x802A90B4(menu, 3)). Otherwise, when 0x8028F894(menu) is nonzero it needs the lobby record (0x802B6C50)
 * that passes 0x802857EC and has a message byte at +0x2760; the message (+0x2760) is shown with 0x802A9B00. Then
 * (if no early exit) it asks 0x800CA65C(0x804A2AC8 + 0x50 * 0x8028B8F4(menu) + 0x20, 4) and, when nonzero, runs
 * 0x802A9ACC and goes to state 3.
 * ===================================================================================== */
void port_TCardEntryMenu_StateShowServerMessage(CPUState* ctx)
{
    const u32 menu = ctx->gpr[3];
    if (guest_call(ctx, PSO3_Battle_IsFlag4404Set) != 0) {
        guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, menu, 3u);
        return;
    }
    if (guest_call(ctx, PSO3_TCCMenuSeqBase_IsStateJustChanged, menu) != 0) {
        const u32 rec = guest_call(ctx, PSO3_GetGlobal4150);
        if (rec == 0 || guest_call(ctx, PSO3_TCDeckEdit_Get5A44, rec) == 0) {
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, menu, 3u);
            return;
        }
        if (g_s8(ctx, rec + LOBBYREC_SERVER_MSG) == 0) {
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, menu, 3u);
            return;
        }
        guest_call(ctx, PSO3_TWindow_AddLine_Thunk2, G_CARDENTRY_SERVER_MSG_WINDOW_RECT, G_CARDENTRY_SERVER_MSG_POS, rec + LOBBYREC_SERVER_MSG, 2u);
    }
    const u32 idx = guest_call(ctx, PSO3_Global_Return0, menu);
    if (guest_call(ctx, PSO3_Pad_IsPressed, G_BATTLE_SEAT_TABLE + idx * 0x50u + 0x20u, 4u) != 0) {
        guest_call(ctx, PSO3_UI_CloseWindow4194);
        guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, menu, 3u);
    }
}

/* =====================================================================================
 * 0x8028FBFC  PSO3_TAdDrawLineTask_ClearFlag10_Thunk2  (14 instructions)
 * r3 = the object. Runs 0x80018220(object) and then sets bit 2 of the word at +0x4C.
 * ===================================================================================== */
void port_TAdDrawLineTask_ClearFlag10_Thunk2(CPUState* ctx)
{
    const u32 obj = ctx->gpr[3];
    guest_call(ctx, PSO3_TAdDrawLineTask_ClearFlag10_80018220, obj);
    g_w32(ctx, obj + OBJ_FLAGS_4C, g_u32(ctx, obj + OBJ_FLAGS_4C) | 2u);
}

/* =====================================================================================
 * 0x802A0FF4  PSO3_LoginTimestamps_Update  (25 instructions)
 * r3 = the online session record. Shifts the five login timestamp words at +0x20E8..+0x20F8 up by one place
 * (+0x20EC..+0x20FC; highest first), then stores the low word of (time base / (bus clock / 4)) at +0x20EC.
 * ===================================================================================== */
void port_LoginTimestamps_Update(CPUState* ctx)
{
    const u32 rec = ctx->gpr[3];
    for (u32 off = 0x10; off != 0; off -= 4)
        g_w32(ctx, rec + off + SESS_LOGIN_TS_1, g_u32(ctx, rec + off + SESS_LOGIN_TS_0));
    ctx->gpr[3] = 0;
    guest_call(ctx, K_TimeBase_Get64);
    const u32 div = g_u32(ctx, OS_BUS_CLOCK_ADDR) >> 2;
    guest_call(ctx, K_UDiv64, ctx->gpr[3], ctx->gpr[4], 0u, div);
    g_w32(ctx, rec + SESS_LOGIN_TS_1, ctx->gpr[4]);
}

/* =====================================================================================
 * 0x802A4B8C  PSO3_TTradeCardServer_Dtor  (28 instructions)
 * r3 = this, r4 = delete flag. For a non-null object: puts the base vtable (0x8047FE08) back, clears the
 * global instance pointer r13-0x41D8 if it is this object, runs the base destructor 0x80134944(this, 0) and,
 * if the flag (signed halfword) is positive, frees the memory (0x801344EC). Returns this.
 * ===================================================================================== */
void port_TTradeCardServer_Dtor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 flag = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TTradeCardServer);
        if (g_u32(ctx, SMALL_DATA(SD_TRADE_SERVER)) == self) g_w32(ctx, SMALL_DATA(SD_TRADE_SERVER), 0);
        guest_call(ctx, K_TaskObj_Dtor, self, 0u);
        if ((s32)(s16)flag > 0) guest_call(ctx, K_TaskObj_Free, self);
    }
    ctx->gpr[3] = self;
}

/* =====================================================================================
 * 0x802A4BFC  PSO3_TTradeCardServer_Ctor  (35 instructions)
 * r3 = this. Base constructor 0x80134A60(this), vtable 0x8047FE08 at +0x18, the word at r13-0x6A90 at +0,
 * becomes the global instance (r13-0x41D8) if there was none, +0x1C / +0x20 / +0x24 = 0, +0x28 = 2 and the
 * four words +0x2C..+0x38 = 4. Returns this.
 * ===================================================================================== */
void port_TTradeCardServer_Ctor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_TaskObj_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TTradeCardServer);
    g_w32(ctx, self, g_u32(ctx, SMALL_DATA(SD_TRADE_CLASS_WORD)));
    if (g_u32(ctx, SMALL_DATA(SD_TRADE_SERVER)) == 0) g_w32(ctx, SMALL_DATA(SD_TRADE_SERVER), self);
    g_w32(ctx, self + TSRV_FLAGS, 0);
    g_w32(ctx, self + TSRV_COUNTDOWN, 0);
    g_w32(ctx, self + TSRV_STATE, 0);
    g_w32(ctx, self + TSRV_SIDE_ARG, 2);
    for (u32 off = 0; off < 8; off += 4) {
        g_w32(ctx, self + off + TSRV_REQ, 4);
        g_w32(ctx, self + off + TSRV_ANS, 4);
    }
    ctx->gpr[3] = self;
}

/* =====================================================================================
 * 0x802A4C88  PSO3_SysInit_TradeCardServer_Term  (16 instructions)
 * If the global trade-card server (r13-0x41D8) exists, marks it for deletion and clears the pointer.
 * ===================================================================================== */
void port_SysInit_TradeCardServer_Term(CPUState* ctx)
{
    const u32 obj = g_u32(ctx, SMALL_DATA(SD_TRADE_SERVER));
    if (obj != 0) {
        guest_call(ctx, K_UIObject_MarkForDelete, obj);
        g_w32(ctx, SMALL_DATA(SD_TRADE_SERVER), 0);
    }
}

/* =====================================================================================
 * 0x802B5514  PSO3_TLobby_CreateLocalCardServer  (42 instructions)
 * Only when r13-0x6A30 is 0 and our slot (r13-0x5BB8) equals r13-0x5BAC: deletes the old card-lobby root
 * object (r13-0x4158, virtual destructor), creates a new 0x1C-byte one (alloc + base ctor), creates a 0x13EC
 * byte card server on it (0x80258504(obj, root)) and stores the word at +0x3F0 of the server (or of
 * address 0 when the allocation failed) in r13-0x4154.
 * ===================================================================================== */
void port_TLobby_CreateLocalCardServer(CPUState* ctx)
{
    if (g_s32(ctx, SMALL_DATA(SD_NO_LOCAL_SERVER)) != 0) return;
    if (g_s32(ctx, G_GAME_HUD_SEAT) != g_s32(ctx, G_HUD_SEAT_OTHER)) return;

    const u32 old = g_u32(ctx, SMALL_DATA(SD_CARD_LOBBY_ROOT));
    if (old != 0) {
        vdelete(ctx, old);
        g_w32(ctx, SMALL_DATA(SD_CARD_LOBBY_ROOT), 0);
    }
    u32 root = guest_call(ctx, K_Alloc, 0x1Cu);
    if (root != 0) root = guest_call(ctx, K_TaskObj_Ctor, root, 0u);
    g_w32(ctx, SMALL_DATA(SD_CARD_LOBBY_ROOT), root);

    u32 srv = guest_call(ctx, K_Alloc, 0x13ECu);
    if (srv != 0)
        srv = guest_call(ctx, PSO3_TCardServerBase_Ctor, srv, g_u32(ctx, SMALL_DATA(SD_CARD_LOBBY_ROOT)));
    g_w32(ctx, SMALL_DATA(SD_CARD_SERVER_WORD), g_u32(ctx, srv + CARDSRV_WORD_3F0));
}

/* =====================================================================================
 * 0x802B55BC  PSO3_SysInit_CardLobbyRoot_Term  (20 instructions)
 * Deletes the card-lobby root (r13-0x4158, virtual destructor) if set, clears the pointer and r13-0x4154.
 * ===================================================================================== */
void port_SysInit_CardLobbyRoot_Term(CPUState* ctx)
{
    const u32 root = g_u32(ctx, SMALL_DATA(SD_CARD_LOBBY_ROOT));
    if (root != 0) {
        vdelete(ctx, root);
        g_w32(ctx, SMALL_DATA(SD_CARD_LOBBY_ROOT), 0);
    }
    g_w32(ctx, SMALL_DATA(SD_CARD_SERVER_WORD), 0);
}

/* =====================================================================================
 * 0x802B560C  PSO3_SysInit_CardLobbyRoot_Init  (37 instructions)
 * Clears r13-0x4154. If the current scene (0x8000E9C8) is 0xE: clears r13-0x6A30, re-creates the card-lobby
 * root object (delete the old, alloc 0x1C + base ctor). Otherwise sets r13-0x6A30 = 1. Then 0x802B5514.
 * ===================================================================================== */
void port_SysInit_CardLobbyRoot_Init(CPUState* ctx)
{
    g_w32(ctx, SMALL_DATA(SD_CARD_SERVER_WORD), 0);
    if (guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8) == 0xE) {
        const u32 old = g_u32(ctx, SMALL_DATA(SD_CARD_LOBBY_ROOT));
        g_w32(ctx, SMALL_DATA(SD_NO_LOCAL_SERVER), 0);
        if (old != 0) {
            vdelete(ctx, old);
            g_w32(ctx, SMALL_DATA(SD_CARD_LOBBY_ROOT), 0);
        }
        u32 root = guest_call(ctx, K_Alloc, 0x1Cu);
        if (root != 0) root = guest_call(ctx, K_TaskObj_Ctor, root, 0u);
        g_w32(ctx, SMALL_DATA(SD_CARD_LOBBY_ROOT), root);
    } else {
        g_w32(ctx, SMALL_DATA(SD_NO_LOCAL_SERVER), 1);
    }
    guest_call(ctx, PSO3_TLobby_CreateLocalCardServer);
}

/* =====================================================================================
 * 0x802EA634  PSO3_Lobby_IsCounterFreeForPlayer  (21 instructions)
 * r3 = a counter record (+0 flags, +4 player slot). If the slot has a TObjPlayer and 0x8012D6FC(player) == 1
 * the answer is 1, else bit 1 of the flags word.
 * ===================================================================================== */
void port_Lobby_IsCounterFreeForPlayer(CPUState* ctx)
{
    const u32 rec = ctx->gpr[3];
    const u32 p = guest_call(ctx, K_TObjPlayer_GetBySlot, g_u32(ctx, rec + 4));
    if (p != 0 && guest_call(ctx, PSO3_Lobby_IsCounterFree, p) == 1) {
        ctx->gpr[3] = 1;
        return;
    }
    ctx->gpr[3] = (g_u32(ctx, rec) >> 1) & 1u;
}

/* =====================================================================================
 * 0x802EA6A8  PSO3_ChatTarget_IsBusy  (29 instructions)
 * r3 = a chat target record (+0 flags, +4 player slot). If the slot has a TObjPlayer: 0x800D254C(player).
 * Else if slot < 4 and the entry of the 4-pointer table at 0x804D6C30 is nonzero: 0x8022BB14(entry).
 * Else bit 0 of the flags word.
 * ===================================================================================== */
void port_ChatTarget_IsBusy(CPUState* ctx)
{
    const u32 rec = ctx->gpr[3];
    const u32 p = guest_call(ctx, K_TObjPlayer_GetBySlot, g_u32(ctx, rec + 4));
    if (p != 0) {
        guest_call(ctx, PSO3_TObj_HasFlag334_100, p);
        return;
    }
    const s32 slot = g_s32(ctx, rec + 4);
    if (slot < 4) {
        const u32 e = g_u32(ctx, G_PLAYER_TABLE + (((u32)slot << 2) & 0xFFFFFFFCu));
        if (e != 0) {
            guest_call(ctx, PSO3_Object_Get30Bit0, e);
            return;
        }
    }
    ctx->gpr[3] = g_u32(ctx, rec) & 1u;
}

/* ---- single-precision register helpers, the recompiler's own semantics ---- */
static void f_lfs(CPUState* ctx, u32 d, u32 addr) { ctx->fpr[d] = (f64)g_f32(ctx, addr); ctx->ps1[d] = ctx->fpr[d]; }
static void f_c(CPUState* ctx, u32 d, s32 r2off) { f_lfs(ctx, d, GUEST_R2 + (u32)r2off); }
static void f_adds(CPUState* ctx, u32 d, u32 a, u32 b) { ctx->fpr[d] = (f64)(f32)(ctx->fpr[a] + ctx->fpr[b]); ctx->ps1[d] = ctx->fpr[d]; }
static void f_subs(CPUState* ctx, u32 d, u32 a, u32 b) { ctx->fpr[d] = (f64)(f32)(ctx->fpr[a] - ctx->fpr[b]); ctx->ps1[d] = ctx->fpr[d]; }
static void f_divs(CPUState* ctx, u32 d, u32 a, u32 b) { ctx->fpr[d] = (f64)(f32)(ctx->fpr[a] / ctx->fpr[b]); ctx->ps1[d] = ctx->fpr[d]; }
static void f_stfs(CPUState* ctx, u32 r, u32 addr) {
    union { f32 f; u32 u; } x; x.f = (f32)ctx->fpr[r]; g_w32(ctx, addr, x.u);
}
static f64 read_f64(CPUState* ctx, u32 a) { return lf_f64(((u64)g_u32(ctx, a) << 32) | g_u32(ctx, a + 4)); }

/* TWindowBase entry fields (named in readability round 3). */
enum {
    WENTRY_X = 0xC,   /* f32 entry x offset */
};

/* =====================================================================================
 * 0x802ECD30  PSO3_TWindowTimeServer_UpdateServerTimeText  (47 instructions)
 * r3 = the window. Takes the integer from 0x8001B5B0(1), converts it to float (the 0x43300000 magic number
 * trick), divides it by the constant at r2-0x30F0 and truncates to int; runs 0x8013306C, 0x80132BD8(int);
 * creates the text object (0x80151550(window, 0)), sets its text/size (0x8001A8F0 -> 0x80161C74(obj, text,
 * 0x60)), 0x80151698, 0x80161998, then sets obj+0xC = window.f[0x3C] - const(r2-0x30EC) - obj.f[0x14].
 * Frame 0x20.
 * ===================================================================================== */
void port_TWindowTimeServer_UpdateServerTimeText(CPUState* ctx)
{
    const u32 win = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);

    /* server time as a float: int -> f64 through the 0x43300000 magic-number trick */
    u32 v = guest_call(ctx, PSO3_Clock_GetServerTime, 1u);
    v ^= 0x80000000u;
    g_w32(ctx, sp + STK_MAGIC_LO, v);
    g_w32(ctx, sp + STK_MAGIC_HI, 0x43300000u);
    ctx->gpr[3] = v;
    ctx->gpr[0] = 0x43300000u;
    ctx->gpr[4] = 0x80430000u;
    ctx->fpr[2] = read_f64(ctx, 0x80430000u + (u32)(s32)-0x4BB8);
    /* divide by 30.0 (CP_TIME_DIVISOR) and truncate to int (fctiw) */
    f_c(ctx, 0, CP_TIME_DIVISOR);
    ctx->fpr[1] = read_f64(ctx, sp + STK_MAGIC_HI);
    f_subs(ctx, 1, 1, 2);
    f_divs(ctx, 0, 1, 0);
    {
        u64 res;
        if (ppc_fctiw(ctx, ctx->fpr[0], true, &res)) ctx->fpr[0] = lf_f64(res);
    }
    {
        const u64 bits = lf_f64bits(ctx->fpr[0]);
        g_w32(ctx, sp + STK_TRUNC_HI, (u32)(bits >> 32));
        g_w32(ctx, sp + STK_TRUNC_LO, (u32)bits);
    }
    const u32 num = g_u32(ctx, sp + STK_TRUNC_LO);                 /* r31 */
    /* format the number into the string buffer and put it into the window's text entry */
    guest_call(ctx, PSO3_StrBuf_Reset);
    guest_call(ctx, PSO3_StrBuf_WritePaddedInt, num);
    const u32 txt = guest_call(ctx, PSO3_TWindowBase_GetEntry, win, 0u);
    const u32 str = guest_call(ctx, PSO3_StrBuf_GetBase);
    guest_call(ctx, PSO3_WEntry_SetText, txt, str, 0x60u);
    guest_call(ctx, PSO3_TWindowText_MeasureWrapDefault, txt);
    guest_call(ctx, PSO3_TWindow_ResetF20, txt);
    /* right-align the text: entry x = window.f[0x3C] - 17.0 - entry.f[0x14] */
    f_lfs(ctx, 2, win + TSW_WIDTH);
    f_c(ctx, 1, CP_F32_17_0);
    f_lfs(ctx, 0, txt + WENTRY_TEXT_W);
    f_subs(ctx, 1, 2, 1);
    f_subs(ctx, 0, 1, 0);
    f_stfs(ctx, 0, txt + WENTRY_X);
    port_frame_leave(ctx, 0x20);
}

/* =====================================================================================
 * 0x802ECDEC  PSO3_TWindowTimeServer_DrawFrame  (106 instructions)
 * r3 = (unused), r4 = the window's rectangle record (floats: +0 x, +4 y, +8 width, +0x34 colour word, +0x38
 * scale). f31 = const(r2-0x30E8) / (const(r2-0x30E4) + scale). Sets up 2D drawing (0x8038D610(1),
 * 0x80388E20(r13-0x4FD0), 0x8038D904(3, colour)), then draws three sprite quads, each a 7-float block built on
 * the stack (sp+8..) and handed to 0x801585A0(rect, block) and 0x8038D670(block) with f1 = f31; finally
 * 0x8038D650. Frame 0x40; f31 is saved at sp+0x30 and restored.
 * ===================================================================================== */
void port_TWindowTimeServer_DrawFrame(CPUState* ctx)
{
    const u32 rect = ctx->gpr[4];                           /* r31 */
    const u32 sp = port_frame_enter(ctx, 0x40);
    const f64 save_ps0 = ctx->fpr[31], save_ps1 = ctx->ps1[31];
    port_save_fpr(ctx, sp + STK_SAVED_F31, 31);

    /* f31 = -1.0 / (0.0299 + scale), the scale handed to the sprite quads */
    f_c(ctx, 1, CP_SCALE_BIAS);
    f_lfs(ctx, 0, rect + RECT_SCALE);
    f_c(ctx, 2, CP_F32_M1_0);
    f_adds(ctx, 0, 1, 0);
    f_divs(ctx, 31, 2, 0);
    guest_call(ctx, PSO3_Nj_Begin2D_8038D610, 1u);
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, G_GAME_WINICON_TEXLIST));
    guest_call(ctx, PSO3_Nj_SetSpriteTexAndColor_8038D904, 3u, g_u32(ctx, rect + RECT_COLOR));

    /* quad 1 */
    f_lfs(ctx, 2, rect + RECT_X);
    f_c(ctx, 1, CP_F32_32_0);
    f_stfs(ctx, 2, sp + STK_QUAD_X0);
    f_c(ctx, 0, CP_F32_29_0);
    f_adds(ctx, 5, 1, 2);
    f_lfs(ctx, 6, rect + RECT_Y);
    f_c(ctx, 3, CP_UV_0_4453);
    f_adds(ctx, 4, 0, 6);
    f_c(ctx, 2, CP_UV_0_4258);
    f_c(ctx, 1, CP_UV_0_5703);
    f_c(ctx, 0, CP_UV_0_5391);
    f_stfs(ctx, 6, sp + STK_QUAD_Y0);
    f_stfs(ctx, 5, sp + STK_QUAD_X1);
    f_stfs(ctx, 4, sp + STK_QUAD_Y1);
    f_stfs(ctx, 3, sp + STK_QUAD_U0);
    f_stfs(ctx, 2, sp + STK_QUAD_V0);
    f_stfs(ctx, 1, sp + STK_QUAD_U1);
    f_stfs(ctx, 0, sp + STK_QUAD_V1);
    guest_call(ctx, PSO3_Window_ScaleRect_801585A0, rect, sp + STK_QUAD);
    ctx->fpr[1] = ctx->fpr[31]; ctx->ps1[1] = ctx->ps1[31];
    guest_call(ctx, PSO3_Nj_DrawSpriteQuad_8038D670, sp + STK_QUAD);

    /* quad 2 */
    f_c(ctx, 1, CP_F32_32_0);
    f_lfs(ctx, 0, rect + RECT_X);
    f_c(ctx, 5, CP_F32_64_0);
    f_adds(ctx, 7, 1, 0);
    f_c(ctx, 4, CP_F32_29_0);
    f_c(ctx, 3, CP_UV_0_5703);
    f_c(ctx, 2, CP_UV_0_4258);
    f_stfs(ctx, 7, sp + STK_QUAD_X0);
    f_c(ctx, 1, CP_UV_0_6953);
    f_lfs(ctx, 6, rect + RECT_Y);
    f_c(ctx, 0, CP_UV_0_5391);
    f_stfs(ctx, 6, sp + STK_QUAD_Y0);
    f_adds(ctx, 4, 4, 6);
    f_lfs(ctx, 6, rect + RECT_W);
    f_adds(ctx, 6, 7, 6);
    f_stfs(ctx, 4, sp + STK_QUAD_Y1);
    f_stfs(ctx, 3, sp + STK_QUAD_U0);
    f_subs(ctx, 3, 6, 5);
    f_stfs(ctx, 2, sp + STK_QUAD_V0);
    f_stfs(ctx, 3, sp + STK_QUAD_X1);
    f_stfs(ctx, 1, sp + STK_QUAD_U1);
    f_stfs(ctx, 0, sp + STK_QUAD_V1);
    guest_call(ctx, PSO3_Window_ScaleRect_801585A0, rect, sp + STK_QUAD);
    ctx->fpr[1] = ctx->fpr[31]; ctx->ps1[1] = ctx->ps1[31];
    guest_call(ctx, PSO3_Nj_DrawSpriteQuad_8038D670, sp + STK_QUAD);

    /* quad 3 */
    f_lfs(ctx, 1, rect + RECT_X);
    f_lfs(ctx, 0, rect + RECT_W);
    f_c(ctx, 6, CP_F32_32_0);
    f_adds(ctx, 0, 1, 0);
    f_c(ctx, 4, CP_F32_29_0);
    f_c(ctx, 3, CP_UV_0_6953);
    f_c(ctx, 2, CP_UV_0_4258);
    f_subs(ctx, 5, 0, 6);
    f_c(ctx, 1, CP_UV_0_8203);
    f_c(ctx, 0, CP_UV_0_5391);
    f_stfs(ctx, 5, sp + STK_QUAD_X0);
    f_adds(ctx, 5, 6, 5);
    f_lfs(ctx, 6, rect + RECT_Y);
    f_adds(ctx, 4, 4, 6);
    f_stfs(ctx, 6, sp + STK_QUAD_Y0);
    f_stfs(ctx, 5, sp + STK_QUAD_X1);
    f_stfs(ctx, 4, sp + STK_QUAD_Y1);
    f_stfs(ctx, 3, sp + STK_QUAD_U0);
    f_stfs(ctx, 2, sp + STK_QUAD_V0);
    f_stfs(ctx, 1, sp + STK_QUAD_U1);
    f_stfs(ctx, 0, sp + STK_QUAD_V1);
    guest_call(ctx, PSO3_Window_ScaleRect_801585A0, rect, sp + STK_QUAD);
    ctx->fpr[1] = ctx->fpr[31]; ctx->ps1[1] = ctx->ps1[31];
    guest_call(ctx, PSO3_Nj_DrawSpriteQuad_8038D670, sp + STK_QUAD);
    guest_call(ctx, PSO3_Nj_End2D_8038D650);

    /* the epilogue's psq_l / lfd of f31: ps0 comes back exact (the lfd), ps1 through a single (the psq_l) -
     * f31 is callee-saved, so the caller must get its own value back */
    ctx->fpr[31] = save_ps0;
    ctx->ps1[31] = (f64)(f32)save_ps1;
    port_frame_leave(ctx, 0x40);
}

/* =====================================================================================
 * 0x802ECF94  PSO3_TWindowTimeServer_Render  (22 instructions)
 * r3 = the window. Gets 0x8014ED4C(window); if the word at +0x64 is nonzero draws the frame
 * (DrawFrame(window, that)); then 0x8015ED7C(window, window+0x24, that).
 * ===================================================================================== */
void port_TWindowTimeServer_Render(CPUState* ctx)
{
    const u32 win = ctx->gpr[3];
    const u32 h = guest_call(ctx, PSO3_TWindow_BuildDrawParams_Thunk, win);
    if (g_s32(ctx, win + TSW_SHOW_FRAME) != 0)
        guest_call(ctx, PSO3_TWindowTimeServer_DrawFrame, win, h);
    guest_call(ctx, PSO3_WinParts_UpdateAll, win, win + TSW_PARTS, h);
}

/* =====================================================================================
 * 0x802ECFEC  PSO3_TWindowTimeServer_Update  (18 instructions)
 * r3 = the window. Refreshes the server time text (0x802ECD30), then 0x801510A4, 0x80150CB0 and
 * 0x8015EDF4(window, window+0x24).
 * ===================================================================================== */
void port_TWindowTimeServer_Update(CPUState* ctx)
{
    const u32 win = ctx->gpr[3];
    guest_call(ctx, PSO3_TWindowTimeServer_UpdateServerTimeText, win);
    guest_call(ctx, PSO3_TWindow_Thunk150ebc, win);
    guest_call(ctx, PSO3_Window_AnimateRectStep, win);
    guest_call(ctx, PSO3_WinParts_DrawAll, win, win + TSW_PARTS);
}

/* =====================================================================================
 * 0x802ED034  PSO3_TWindowTimeServer_Dtor  (22 instructions)
 * r3 = this, r4 = delete flag. For a non-null object: puts the class vtable (0x80485CD8) at +0x18, runs the
 * base destructor 0x801510CC(this, 0) and, when the flag (signed halfword) is positive, frees the memory
 * (0x801344EC). Returns this.
 * ===================================================================================== */
void port_TWindowTimeServer_Dtor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 flag = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowTimeServer);
        guest_call(ctx, PSO3_TWindowEntryBase_Dtor, self, 0u);
        if ((s32)(s16)flag > 0) guest_call(ctx, K_TaskObj_Free, self);
    }
    ctx->gpr[3] = self;
}

/* =====================================================================================
 * 0x802ED08C  PSO3_TWindowTimeServer_Ctor  (49 instructions)
 * r3 = this. Base constructor 0x80151138(this, 0x80485CC4, 4, 0x80172E40(0xBA)), class vtable (0x80485CD8)
 * at +0x18, the word at r13-0x66E8 at +0, then +0x3C = const(r2-0x30BC) + (float)0x800A239C(0x8042B450)
 * + const(r2-0x30EC) (the int converted with the 0x43300000 magic number trick), +0x34 -= +0x3C, +0x64 = 1,
 * 0x8014E8F0(this), UpdateServerTimeText(this). Returns this. Frame 0x20.
 * ===================================================================================== */
void port_TWindowTimeServer_Ctor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);

    /* base window constructor with the layout position of widget 0xBA */
    const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, 0xBAu);
    guest_call(ctx, PSO3_TWindowEntryBase_Ctor, self, G_WINDOW_TIMESERVER_LAYOUT, 4u, pos);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowTimeServer);
    g_w32(ctx, self, g_u32(ctx, SMALL_DATA(SD_TIMESERVER_WORD)));
    /* text width (int) -> float, then the window width = 14.0 + width + 17.0 */
    const u32 v = guest_call(ctx, PSO3_Font_MeasureWidth_800A239C, G_STR_99_99);
    g_w32(ctx, sp + STK_MAGIC_LO, v);
    f_c(ctx, 1, CP_F32_14_0);
    g_w32(ctx, sp + STK_MAGIC_HI, 0x43300000u);
    ctx->fpr[3] = read_f64(ctx, 0x80430000u + (u32)(s32)-0x4BA8);
    ctx->fpr[2] = read_f64(ctx, sp + STK_MAGIC_HI);
    f_c(ctx, 0, CP_F32_17_0);
    f_subs(ctx, 2, 2, 3);
    f_adds(ctx, 1, 1, 2);
    f_adds(ctx, 0, 0, 1);
    f_stfs(ctx, 0, self + TSW_WIDTH);
    f_lfs(ctx, 1, self + TSW_LEFT_X);
    f_lfs(ctx, 0, self + TSW_WIDTH);
    f_subs(ctx, 0, 1, 0);
    f_stfs(ctx, 0, self + TSW_LEFT_X);
    /* shrink the left edge by the new width, show the frame, sync the rectangle and draw the first time text */
    g_w32(ctx, self + TSW_SHOW_FRAME, 1);
    guest_call(ctx, PSO3_TWindow_SyncRectFromTarget_8014E8F0, self);
    guest_call(ctx, PSO3_TWindowTimeServer_UpdateServerTimeText, self);
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x20);
}
