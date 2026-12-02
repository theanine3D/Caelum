/* Batch106: lobby/connection windows, card-entry and battle-preparation menus, auction slots, main cursor,
 * battle messages, figure effects and stage start-up helpers.
 * Behavior-preserving PAL ports (pso_ep3_ports_batch106.md). Guest memory only through the accessors;
 * registers the original leaves for its callees (pass-through r3/r4/r5, float scratch) are mirrored. */
#include "port.h"
#include "layout.h"

#define FN6_HEAP_ALLOC        PSO3_Heap_Alloc_80134514   /* PSO3_Heap_Alloc(size) */
#define FN6_HEAP_FREE         PSO3_Heap_Free   /* PSO3_Heap_Free(p) */
#define FN6_TOBJECT_CTOR      PSO3_TObject_Ctor_80134A60   /* PSO3_TObject_Ctor(self, parent) */
#define FN6_TOBJECT_DTOR      PSO3_TObject_Dtor   /* PSO3_TObject_Dtor(self, flags) */
#define FN6_MARK_DELETE       PSO3_UIObject_MarkForDelete_80017B74   /* PSO3_UIObject_MarkForDelete(obj) */
#define FN6_WINDOW_CLOSE      PSO3_Window_Close   /* PSO3_Window_Close(win) */
#define FN6_SET_STATE         PSO3_TCCMenuSeqBase_SetState   /* PSO3_TCCMenuSeqBase_SetState(menu, state) */
#define FN6_STATE_CHANGED     PSO3_TCCMenuSeqBase_IsStateJustChanged   /* PSO3_TCCMenuSeqBase_IsStateJustChanged(menu) */
#define FN6_GET_STRING        PSO3_Text_GetString_8008DBDC   /* PSO3_Text_GetString(group, index) */
#define FN6_SPRINTF           SDK_sprintf

enum { OBJ6_VTABLE = 0x18 };

/* ---- field offsets of the game objects handled in this file (prefix = class / topic) ---- */
enum {
    /* TAdDialingMessageWindow */
    DIALMSG_OWNER_VALUE = 0x20, DIALMSG_BASE_WINDOW = 0x24, DIALMSG_HOLDER = 0x28,
    /* TAdConnectAgreementGC: the formatted message text */
    AGREE_TEXT = 0x3C,
    /* TAdDialingGC: phase 0..2 and the status of that phase */
    DIALING_PHASE = 0x1C, DIALING_STATUS = 0x20,
    /* battle event 1E message and packet (received message and the packets built from it) */
    BMSG_ID = 0x08, BMSG_RESULT = 0x0C, BMSG_PHASE = 0x0D, BMSG_PLAYER = 0x10,
    /* battle server (see layout.h SERVER_SESSIONS) */
    BATTLE_PHASE = 0x2C, BATTLE_MODE = 0x38, BATTLE_READY = 0xE10,
    BATTLE_SPOT_CELL_COUNT = 0x1B98, BATTLE_SPOT_CELL = 0x1BAC, BATTLE_SPOT_CELLS_X = 0x1BC0, BATTLE_SPOT_CELLS_Y = 0x1BC1,
    /* Story Character record */
    STORYCHAR_FLAGS = 0x50, STORYCHAR_X = 0x54, STORYCHAR_Y = 0x55,
    /* battle event 2C packet (assist card given to a Story Character) */
    ASSISTPKT_KIND = 0x08, ASSISTPKT_PLAYER = 0x09, ASSISTPKT_X = 0x10, ASSISTPKT_Y = 0x11, ASSISTPKT_SPOT = 0x12, ASSISTPKT_CARD = 0x14,
    /* TCCBattlePrepMenu */
    BPM_FRAMES = 0x48, BPM_CIPHER_SEED = 0x4C, BPM_MAIN_WINDOW = 0x64, BPM_WHEEL = 0x68, BPM_RULE_SUBMENU = 0x6C,
    BPM_TALK = 0x7C, BPM_CIPHER = 0x88, BPM_FLAGS = 0x170,
    /* TCCRuleSelectMenu */
    RULESEL_OPTION_WINDOW = 0x64, RULESEL_ROW_COUNT = 0x2E0, RULESEL_RULE = 0x2E4, RULESEL_CHOICES = 0x2E8,
    RULESEL_OWNER = 0x384, RULESEL_PAIRS_A = 0x38C, RULESEL_PAIRS_B = 0x390, RULESEL_FLAGS = 0x3AC,
    /* TWindowMakeTeam */
    MAKETEAM_MODE = 0x20, MAKETEAM_CHOICE = 0x24, MAKETEAM_FIELDS = 0x30,
    /* auction slot entry */
    AUCTION_ENTRY_ROW_POS = 0x10,
    /* TAdSinglePlyChrSelectGC */
    CHRSEL_WAIT_FRAMES = 0x1C, CHRSEL_STATE = 0x20, CHRSEL_SLOT_A = 0x28, CHRSEL_CURSOR = 0x2C,
    CHRSEL_STATUS_PANEL = 0x30, CHRSEL_LAYOUT = 0x60, CHRSEL_GUILD_CARD = 0x64,
    /* TScreenFlashEffect / TCFigureCreature (same object: vtable 0x804813B0) */
    FLASH_FRAME = 0x1C, FLASH_SCRIPT = 0x20, FLASH_CHILD = 0x24,
    FLASH_ENABLED = 0x28, FLASH_VALUE = 0x2C, FLASH_IDS = 0x30, FLASH_PREV_IDS = 0x70, FLASH_FX = 0xB0,
    FLASH_ENDED = 0xF0, FLASH_END_TIMER = 0xF4,
    /* flash script steps (12 bytes each) */
    FCMD_LENGTH = 0x02, FCMD_SIZE = 0x0C, FCMD_END = 0x0E,
    /* TWindowMessageYesNoTaskShare */
    YESNO_CHILD_A = 0x20, YESNO_CHILD_B = 0x24, YESNO_CLOSED = 0x28, YESNO_GROUP = 0x2C,
    /* any UI object: u16 flags, 0x10 = hidden */
    UIOBJ_FLAGS = 0x04, UIOBJ_HIDDEN = 0x10,
    /* received menu packet (TCCMenuSeqBase_InitGlobalFlagsForLocalPlayer) */
    MENUPKT_KIND = 0x08, MENUPKT_PLAYER = 0x09, MENUPKT_VALUE = 0x0C,
    /* TMainCursor */
    CURSOR_STATE = 0x1C, CURSOR_Y_REST = 0x28, CURSOR_Y = 0x30, CURSOR_Y_LIMIT = 0x34, CURSOR_SE_HANDLE = 0x40, CURSOR_FADE = 0x4C,
    /* TAdPlyStatusGC */
    PLYSTAT_ENTRY0 = 0x24, PLYSTAT_ENTRY1 = 0x48, PLYSTAT_MODE = 0x34, PLYSTAT_LAYOUT = 0x6C,
    PLYSTAT_LINES = 0x190, PLYSTAT_CLASS = 0x1C0,
    /* TCardEntryMenu */
    CARDENTRY_STATE = 0x34, CARDENTRY_IMAGE = 0x64, CARDENTRY_FOLDER_WINDOW = 0x70, CARDENTRY_DECK_LIST = 0x74,
    CARDENTRY_WARN_SCROLLER = 0x8C, CARDENTRY_PLAYERS = 0x94, CARDENTRY_DECK_CHOICE = 0xB0, CARDENTRY_SEAT = 0xBC,
    BATTLEPREP_PADMENU = 0x78, CARDENTRY_CURSOR = 0xC0, CARDENTRY_OWNER_SEAT = 0xD4, CARDENTRY_PREVIEW = 0xD8,
    CARDENTRY_READY = 0x14C, CARDENTRY_RULE_SUBMENU = 0x84, BATTLEPREP_SOURCE = 0xA8, H116_MENU_SLOT_B4 = 0xB4,
    CARDENTRY_SEAT_LIST = 0xC4, RULEMENU_ENTRY_COUNT = 0xDC, BATTLEPREP_SLOT_STATES = 0x15C, RULEMENU_ROW_ID = 0x16C,
    CARDENTRY_CARD_MAP = 0xACC, CARDENTRY_FLAGS = 0xAD0, CARDENTRY_WAIT_FRAMES = 0x154, CARDENTRY_FRAMES = 0x158,
    /* the rule-menu state block (RULE_MENU_BLOCK) */
    DEFAULT_RULES = 0x124, ACTIVE_SLOT = 0x11C, RULE_A = 0x698, RULE_B = 0x6CC,
    /* TBinModel */
    BINMODEL_TEXTURES = 0x430, BINMODEL_MOTIONS = 0x434,
    /* identity record: 0x50-byte appearance block */
    P97_IDENT_APPEARANCE = 0x370,
    /* TCFigureEffectRBoss (counting effect) */
    RBOSS_VALUE = 0x1C, RBOSS_TARGET = 0x20, RBOSS_LIMIT = 0x24, RBOSS_STEP = 0x28, RBOSS_DELAY = 0x2C,
    RBOSS_SE_KEY = 0x3C, RBOSS_SLOT_HELD = 0x40,
    /* stage ambient-SE component */
    AMBSE_OCCLUDER = 0x10,
    /* TObjNpcBase */
    NPC_POS = 0x38, NPC_OLD_POS = 0x44, NPC_PROBE_POS = 0x2FC, NPC_VEL = 0x308, NPC_VEL_Z = 0x310,
    /* collision hit: -> face; face normal components; vec3 components */
    HIT_FACE = 0x04, FACE_NORMAL_X = 0x0C, FACE_NORMAL_Z = 0x14, VEC3_Y = 0x04, VEC3_Z = 0x08,
    /* TObjEnemy and its spawn record */
    ENEMY_BASE_HEIGHT = 0x2B8, ENEMY_HEIGHT_OFFSET = 0x32C, SPAWN_HEIGHT = 0x06,
    /* deck editor (global r13-0x4150 object) */
    DECKEDIT_MAP_NAME = 0x1DF0, DECKEDIT_INTRO_TEXT = 0x2440,
    /* save-slot / game data: play time in seconds */
    PLAYTIME_SECONDS = 0x0C,
    /* rule-violation message owner: the scroll-bar window */
    VIOLATION_WINDOW = 0x1C,
};

/* float constants from the constant pool (r2-relative) */
#define CURSOR_DROP_STEP        CONST_POOL(-0x6E44)   /* f32 1.0: per-frame drop of the main cursor */
#define CURSOR_FADE_STEP        CONST_POOL(-0x6E40)   /* f32 0.2: per-frame fade-out step */
#define CURSOR_FADE_END         CONST_POOL(-0x6E50)   /* f32 0.0: fade value at which the cursor is deleted */
#define WAITSTART_PRIORITY      CONST_POOL(-0x3B70)   /* f32 30200.0: window priority of the start-wait rule text */
#define MAINMENU_SCROLL_TOP     CONST_POOL(-0x3A64)   /* f32 252.0: scroll top of the main menu window */
#define INFOPANEL_PRIORITY      CONST_POOL(-0x3A68)   /* f32 31100.0: window priority of the info panel */
#define ENTRY_WAIT_LIMIT        CONST_POOL(-0x3B6C)   /* f32 900.0: state 11 waits this many frames */
#define FLASH_DEPTH             CONST_POOL(-0x3560)   /* f32 -10.0: depth of the screen-flash quad */
#define FLASH_PERIOD_180        G_FLASH_PERIOD_180   /* f32 180.0: sine period of kinds 1/2 */
#define FLASH_PERIOD_90         CONST_POOL(-0x353C)   /* f32 90.0: sine period of kinds 10/11/12 */
#define FLASH_ANGLE_UNITS       G_FLASH_ANGLE_UNITS   /* f32 182.0444 (65536 / 360): angle units per degree */
#define FLASH_ALPHA_MAX         G_POOL_F32_255_0   /* f32 255.0 */
#define WHEEL_ANGLE_UNITS       CONST_POOL(-0x40C8)   /* f32 182.0444: angle units per degree */
#define WHEEL_SPIN_PER_FRAME    CONST_POOL(-0x40C4)   /* f32 0.703125: wheel spin in degrees per frame */
#define NPC_PROBE_REACH         CONST_POOL(-0x7F88)   /* f32 5.0: the probe goal is extended this far */
#define NPC_SLIDE_SIDE_LIMIT    CONST_POOL(-0x7FD4)   /* f32 0.0: sign test of velocity . tangent */
#define NPC_LEDGE_HEIGHT        CONST_POOL(-0x7F8C)   /* f32 10.0: lifts the goal for the ledge test */
#define MAPINTRO_SCROLL_SCALE   CONST_POOL(-0x3A5C)   /* f32 0.3: scale of the intro scroll steps */
#define PLYSTAT_GUIDE_WIDTH     CONST_POOL(-0x4DF4)   /* f32 432.0 */
#define PLYSTAT_GUIDE_HEIGHT    CONST_POOL(-0x4DF0)   /* f32 421.0 */

/* addresses of data tables / constants in the game image */
#define RULE_MENU_BLOCK         G_RULE_MENU_BLOCK   /* the rule-menu state block */
#define RULE_DEFAULTS_CARD      G_RULE_DEFAULTS_CARD   /* default rule set in card battles */
#define RULE_DEFAULTS_OTHER     G_RULE_DEFAULTS_OTHER   /* default rule set otherwise */
#define RULE_OPTION_TABLE_FIXED G_RULEMENU_BASE_SRC   /* first 0x34-byte option table */
#define BATTLE_ENTRY_RECORDS    G_ENTRY_ROW_TABLE   /* four 0x110-byte battle entry records */
#define BATTLEPREP_ITEM_TEXTS   G_BATTLEPREP_ITEM_TEXTS   /* u32[4] rule text ids of the main menu items (0x28 0x29 0x2A 0x2C) */
#define BATTLEPREP_MAIN_LAYOUT  G_BATTLEPREP_MAIN_LAYOUT   /* layout of the four-item main window */
#define BATTLEPREP_INFO_LAYOUT  G_BATTLEPREP_INFO_LAYOUT   /* layout of the two-line info window */
#define BATTLEPREP_PLAYERSEL    G_BATTLEPREP_PLAYERSEL   /* argument of PlayerSelectWindow_Build */
#define FMT_LABEL_VALUE         G_FMT_LABEL_VALUE   /* "%s: %s" */
#define PLYSTAT_CLASS_TABLE     G_PLYSTAT_CLASS_TABLE   /* u32[10] class texts, indexed by the class byte */
#define PLYSTAT_TIME_FORMAT     G_PLYSTAT_TIME_FORMAT   /* ":%04d:%02d" style play-time format */
#define VIOLATION_ROW_TABLE     G_VIOLATION_ROW_TABLE   /* 11 rows {mask, text index} of the rule violations */
#define VIOLATION_LINE_FORMAT   G_VIOLATION_LINE_FORMAT   /* "%s\n%s" */
#define CARDENTRY_STATE_TABLE   G_CARDENTRY_STATE_TABLE   /* the card-entry state jump table */
#define STORY_ASSIST_CARDS      G_STORY_ASSIST_CARDS   /* s16[5] assist card candidates per map spot (0x0A bytes each) */
#define WHEEL_POINTS_SRC        G_WHEEL_POINTS_SRC   /* nine 16-byte wheel sample points */
#define WHEEL_POINTS_DST        G_WHEEL_POINTS_DST   /* the transformed points */
#define INT_BIAS_AUCTION        G_INT_BIAS_AUCTION   /* f64 2^52 + 2^31: int-to-float bias */
#define INT_BIAS_WHEEL          G_CLOCK_BIAS_DOUBLE   /* same bias */

static void set_fpr(CPUState* ctx, unsigned reg, double value) { ctx->fpr[reg] = value; ctx->ps1[reg] = value; }
static void set_fpr_ps0(CPUState* ctx, unsigned reg, double value) { ctx->fpr[reg] = value; }
static double read_f64(CPUState* ctx, u32 at) {
    union { u64 u; double d; } v = { ((u64)g_u32(ctx, at) << 32) | g_u32(ctx, at + 4) };
    return v.d;
}
static double round_to_single(double v) { return (double)(float)v; }
static void write_f32(CPUState* ctx, u32 at, double value) { union { float f; u32 u; } v = { (float)value }; g_w32(ctx, at, v.u); }
static double magic106(CPUState* ctx, u32 at, u32 word) {      /* int-to-float idiom words at sp+off */
    g_w32(ctx, at, 0x43300000u);
    g_w32(ctx, at + 4, word);
    return read_f64(ctx, at);
}
static void clear_cr1eq106(CPUState* ctx) { ctx->cr &= ~(0x80000000u >> 6); }   /* crclr cr1eq (varargs: no FPRs) */
static void fmadds_to_fpr(CPUState* ctx, unsigned out, double a, double c, double b) {
    double value;
    if (ppc_fma(ctx, a, c, b, true, false, false, &value)) set_fpr(ctx, out, value);
}
static u32 fctiwz_store106(CPUState* ctx, unsigned reg, double value, u32 at) {
    u64 bits;
    union { u64 u; double d; } v;
    if (ppc_fctiw(ctx, value, true, &bits)) { v.u = bits; ctx->fpr[reg] = v.d; }
    v.d = ctx->fpr[reg];
    g_w32(ctx, at, (u32)(v.u >> 32));
    g_w32(ctx, at + 4, (u32)v.u);
    return (u32)v.u;
}
/* simple destructor shape: vtable, base destructor (flags 0), free when the low half of r4 is positive */
static void dtor106(CPUState* ctx, u32 vt_off, u32 vt, u32 base_dtor, u32 free_fn) {
    const u32 self = ctx->gpr[3], deleting = ctx->gpr[4];
    if (self) {
        g_w32(ctx, self + vt_off, vt);
        guest_call(ctx, base_dtor, self, 0);
        if ((s16)deleting > 0) guest_call(ctx, free_fn, self);
    }
    ctx->gpr[3] = self;
}

/* ===================================================================================== */
/* Player action palette, status and connection windows                                   */
/* ===================================================================================== */


/* PSO3_TAdPlyStatusGC_Create (801C18E4, 24 instructions). r3/r4 constructor arguments.
 * Create the single player-status window (r13-0x4AD0) once. Returns it. */
void port_TAdPlyStatusGC_Create(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    /* only the first call builds the window; later calls return the same one */
    if (!g_u32(ctx, G_TADPLYSTATUSGC_INSTANCE)) {
        u32 window = guest_call(ctx, FN6_HEAP_ALLOC, 0x70);
        if (window) window = guest_call(ctx, PSO3_TAdPlyStatusGC_Ctor, window, a, b);
        g_w32(ctx, G_TADPLYSTATUSGC_INSTANCE, window);
    }
    /* return the shared window */
    ctx->gpr[3] = g_u32(ctx, G_TADPLYSTATUSGC_INSTANCE);
}

/* PSO3_TAdDialingMessageWindow_Ctor (801D9170, 41 instructions). r3 window, r4 owner value
 * (+0x20), r5 message. Parent r13-0x502C; creates the 0x24-byte base window (+0x24, parent
 * r13-0x5070) and an empty 0x1C TObject (+0x28). Returns self. */
void port_TAdDialingMessageWindow_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], value = ctx->gpr[4], message = ctx->gpr[5];
    /* base object and vtable */
    guest_call(ctx, FN6_TOBJECT_CTOR, self, g_u32(ctx, G_OBJ_LAYER_WINDOW_CTRL));
    g_w32(ctx, self + OBJ6_VTABLE, VTABLE_TAdDialingMessageWindow);
    const u32 tasks = g_u32(ctx, G_TAD_DIALING_MESSAGE_WINDOW_BASE_WORD);
    g_w32(ctx, self + 0x00, tasks);
    g_w32(ctx, self + 0x1C, 0);
    g_w32(ctx, self + DIALMSG_OWNER_VALUE, value);
    /* the 0x24-byte base message window */
    u32 base = guest_call(ctx, FN6_HEAP_ALLOC, 0x24, tasks);
    if (base) base = guest_call(ctx, PSO3_TAdDialingMessageWindow_CtorBase, base, g_u32(ctx, G_GAME_OBJ_ROOT_B), self, message);   /* CtorBase */
    g_w32(ctx, self + DIALMSG_BASE_WINDOW, base);
    /* the empty 0x1C-byte TObject holder */
    u32 holder = guest_call(ctx, FN6_HEAP_ALLOC, 0x1C);
    if (holder) holder = guest_call(ctx, FN6_TOBJECT_CTOR, holder, 0);
    g_w32(ctx, self + DIALMSG_HOLDER, holder);
    ctx->gpr[3] = self;
}

/* PSO3_TAdConnectAgreementGC_BuildMessage (802FBC48, 41 instructions). r3 agreement window.
 * Format text 0x12/0x1E with the link message (0x12/0x20 when the link is usable, else
 * 0x12/0x1F; without the device kind it also switches the scene to sub-mode 0x0B) into +0x3C.
 * Returns the text buffer. */
void port_TAdConnectAgreementGC_BuildMessage(CPUState* ctx) {
    const u32 window = ctx->gpr[3];
    /* pick the detail line from the link state (and leave sub-mode 0x0B when there is no device kind) */
    u32 detail;
    if (guest_call(ctx, PSO3_Net_IsLinkStateUsable, 1)) detail = guest_call(ctx, FN6_GET_STRING, 0x12, 0x20);   /* Net_IsLinkStateUsable */
    else if (guest_call(ctx, PSO3_Exi_IsDeviceKind)) detail = guest_call(ctx, FN6_GET_STRING, 0x12, 0x1F);
    else {
        detail = guest_call(ctx, FN6_GET_STRING, 0x12, 0x1F);
        guest_call(ctx, PSO3_Scene_SetSubMode0B, detail);
    }
    /* format the message into the window text buffer */
    const u32 format = guest_call(ctx, FN6_GET_STRING, 0x12, 0x1E);
    clear_cr1eq106(ctx);
    guest_call(ctx, FN6_SPRINTF, window + AGREE_TEXT, format, detail);
    ctx->gpr[3] = window + AGREE_TEXT;
}

/* PSO3_TAdDialingGC_UpdateStatusText (801B4488, 41 instructions). r3 dialing window.
 * By phase +0x1C (0, 1, 2) and status +0x20: phase 0 refreshes text 0 while a status is set;
 * phases 1/2 show message 0x19 for status 1 and their own status text for status 2. */
void port_TAdDialingGC_UpdateStatusText(CPUState* ctx) {
    const u32 window = ctx->gpr[3];
    const s32 phase = g_s32(ctx, window + DIALING_PHASE), status = g_s32(ctx, window + DIALING_STATUS);
    if (phase == 0) {
        if (status != 0) guest_call(ctx, PSO3_TAdDialingGC_UpdateStatusText0, window);          /* UpdateStatusText0 */
    } else if (phase == 1 || phase == 2) {
        if (status == 1) guest_call(ctx, PSO3_TAdDialingGC_SetMessage, window, 0x19);   /* SetMessage */
        else if (status == 2) guest_call(ctx, phase == 1 ? PSO3_TAdDialingGC_UpdateStatusTextA : PSO3_TAdDialingGC_UpdateStatusTextB, window);   /* TextA / TextB */
    }
}

/* ===================================================================================== */
/* Battle messages and battle-preparation menu                                            */
/* ===================================================================================== */

#define FN6_MSG1E_INIT  PSO3_BattleMsg1E_Init   /* PSO3_BattleMsg1E_Init(packet) */
#define FN6_MSG_SWAP    PSO3_Pkt_ByteSwapHdr16_32   /* PSO3_Pkt_ByteSwapHdr16_32(packet) */
#define FN6_SEND_EVENT  PSO3_Battle_SendEventPacket_8023E6B0   /* PSO3_Battle_SendEventPacket(battle, packet) */

/* PSO3_BattleMsg1E_InitAndSendAlt (80241AC4, 43 instructions). r3 battle, r4 received message.
 * When the local side controls the battle: byte-swap the message, send event 1E phase 1, begin
 * the player's turn from the message (+0x10/+0x12/+0x14) and send event 1E phase 2. */
void port_BattleMsg1E_InitAndSendAlt(CPUState* ctx) {
    const u32 battle = ctx->gpr[3], message = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x30);
    if (guest_call(ctx, PSO3_Battle_CanLocalControl, battle, message)) {
        /* byte-swap the received message for the local copy */
        guest_call(ctx, PSO3_ByteSwap16At2And16Alt33, message);
        static const u8 phases[2] = { 1, 2 };
        for (unsigned i = 0; i < 2; i++) {
            /* pass 0 sends phase 1 in the frame slot +0x18, pass 1 phase 2 in +8 */
            const u32 packet = i == 0 ? sp + 0x18 : sp + 8;
            guest_call(ctx, FN6_MSG1E_INIT, packet);
            const u32 id = g_u32(ctx, message + BMSG_ID);
            g_w32(ctx, packet + BMSG_ID, id);
            g_w8(ctx, packet + BMSG_PHASE, phases[i]);
            guest_call(ctx, FN6_MSG_SWAP, packet, id);
            guest_call(ctx, FN6_SEND_EVENT, battle, packet);
            /* between the two phases the player begins its turn from the message */
            if (i == 0)
                guest_call(ctx, PSO3_Battle_BeginPlayerTurn, battle, (u32)g_s16(ctx, message + BMSG_PLAYER), (u32)g_s16(ctx, message + 0x12),
                           message + 0x14);                             /* PSO3_Battle_BeginPlayerTurn */
        }
    }
    port_frame_leave(ctx, 0x30);
}

/* PSO3_TCCBattlePrepMenu_StateRuleSelect (8029DE88, 44 instructions). r3 menu.
 * On entry open the rule-select submenu (+0x6C) and start closing the main window; back to
 * state 2 without a submenu or when it requests closing (deleting it, global bit 1 set). */
void port_TCCBattlePrepMenu_StateRuleSelect(CPUState* ctx) {
    const u32 menu = ctx->gpr[3];
    /* on entry: open the rule-select submenu and start closing the main window */
    if (guest_call(ctx, FN6_STATE_CHANGED, menu)) {
        if (!g_u32(ctx, menu + BPM_RULE_SUBMENU)) g_w32(ctx, menu + BPM_RULE_SUBMENU, guest_call(ctx, PSO3_TCCRuleSelectMenu_New, menu, 1));   /* RuleSelectMenu_New */
        const u32 window = g_u32(ctx, menu + BPM_MAIN_WINDOW);
        ctx->gpr[3] = window;
        if (window) guest_call(ctx, PSO3_Window_BeginClose, window);
    }
    /* no submenu: back to the main state */
    if (!g_u32(ctx, menu + BPM_RULE_SUBMENU)) guest_call(ctx, FN6_SET_STATE, menu, 2);
    /* the submenu asked to close: delete it and go back */
    if (!guest_call(ctx, PSO3_TCCMenuSeqBase_IsCloseRequested, g_u32(ctx, menu + BPM_RULE_SUBMENU))) return;   /* IsCloseRequested */
    guest_call(ctx, PSO3_Global_Set41f4Bit1);
    const u32 sub = g_u32(ctx, menu + BPM_RULE_SUBMENU);
    ctx->gpr[3] = sub;
    if (sub) { guest_call(ctx, FN6_MARK_DELETE, sub); g_w32(ctx, menu + BPM_RULE_SUBMENU, 0); }
    guest_call(ctx, FN6_SET_STATE, menu, 2);
}

/* TCCMenuSeqBase fields (named in readability round 3). */
enum {
    MENUSEQ_STATE = 0x34,   /* s32 menu state */
};

/* TCCRuleSelectMenu fields (named in readability round 3). */
enum {
    RULEMENU_ALL_VALID = 0x388,   /* s32: 1 until a rule fails the deck check */
};

/* PSO3_TCCRuleSelectMenu_Ctor (8029D0F0, 46 instructions). r3 menu, r4 parent, r5 owner.
 * TCCMenuSeqBase with 3 wheel entries; 13 rule rows, owner +0x384, cursor -1, cleared windows and
 * the four rule pairs at +0x38C; loads the rule indices. Returns self. */
void port_TCCRuleSelectMenu_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], owner = ctx->gpr[5];
    guest_call(ctx, PSO3_TCCMenuSeqBase_Ctor, self, ctx->gpr[4], 3);
    g_w32(ctx, self + OBJ6_VTABLE, VTABLE_TCCRuleSelectMenu);
    const u32 tasks = g_u32(ctx, SMALL_DATA(-0x6AB8));
    g_w32(ctx, self + 0x00, tasks);
    /* rule-menu members: 13 rows, owner, cleared flags, cursor -1, no current rule */
    g_w32(ctx, self + RULESEL_ROW_COUNT, 0xD);
    g_w32(ctx, self + RULESEL_OWNER, owner);
    g_w32(ctx, self + RULESEL_FLAGS, 0);
    g_w32(ctx, self + MENUSEQ_STATE, 0);
    g_w32(ctx, self + 0x38, 0xFFFFFFFFu);
    g_w32(ctx, self + RULESEL_RULE, 0);
    /* clear the four window pointers at +0x60..+0x6C */
    for (u32 off = 0x60; off <= 0x6C; off += 4) g_w32(ctx, self + off, 0);
    g_w32(ctx, self + RULEMENU_ALL_VALID, 1);
    /* clear the four rule pairs */
    for (u32 i = 0; i < 4; i++) { g_w32(ctx, self + RULESEL_PAIRS_A + i * 8, 0); g_w32(ctx, self + RULESEL_PAIRS_B + i * 8, 0); }
    /* load the rule indices into +0x3A4 */
    guest_call(ctx, PSO3_TCCRuleSelectMenu_LoadRuleIndices, self, 0x3A4, 0xFFFFFFFFu, 0, 0xD, tasks);   /* LoadRuleIndices */
    ctx->gpr[3] = self;
}

/* TWindowMakeTeam fields (named in readability round 3). */
enum {
    MAKETEAM_CHILD_WIN_B = 0x34,   /* child window, closed in the destructor */
    MAKETEAM_UI_OBJECT = 0x38,   /* UI object, marked for deletion in the destructor */
    MAKETEAM_BUF_B = 0x28,   /* heap buffer freed in the destructor */
    MAKETEAM_BUF_A = 0x2C,   /* heap buffer freed in the destructor */
};

/* PSO3_TWindowMakeTeam_Ctor (8016B4BC, 45 instructions). r3 window, r4 parent, r5 mode.
 * Build the team-making field list (+0x30) and, except in modes 3/4, label entry 4 with the
 * yes/no text of the default choice (+0x24 = 1). Returns self. */
void port_TWindowMakeTeam_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], mode = ctx->gpr[5];
    guest_call(ctx, FN6_TOBJECT_CTOR, self);
    g_w32(ctx, self + OBJ6_VTABLE, VTABLE_TWindowMakeTeam);
    const u32 tasks = g_u32(ctx, G_TWINDOWMAKETEAM_CLASS_NAME_PTR);
    g_w32(ctx, self + 0x00, tasks);
    g_w8(ctx, self + 0x1C, 0); g_w8(ctx, self + 0x1D, 0);
    g_w32(ctx, self + MAKETEAM_MODE, mode);
    /* build the field list */
    g_w32(ctx, self + MAKETEAM_FIELDS, guest_call(ctx, PSO3_TWindowMakeTeam_CreateFieldList, self, tasks));    /* CreateFieldList */
    g_w32(ctx, self + MAKETEAM_CHILD_WIN_B, 0); g_w32(ctx, self + MAKETEAM_UI_OBJECT, 0); g_w32(ctx, self + MAKETEAM_BUF_B, 0); g_w32(ctx, self + MAKETEAM_BUF_A, 0);
    g_w8(ctx, self + 0x1E, 0); g_w8(ctx, self + 0x1F, 0);
    g_w32(ctx, self + MAKETEAM_CHOICE, 1);
    const s32 now = g_s32(ctx, self + MAKETEAM_MODE);
    /* modes other than 3/4 label entry 4 with the default yes/no choice */
    if (now != 3 && now != 4) {
        const u32 label = guest_call(ctx, PSO3_TWindowMakeTeam_GetYesNoLabel, g_u32(ctx, self + MAKETEAM_CHOICE));   /* GetYesNoLabel */
        guest_call(ctx, PSO3_TWindowBase_ApplyToEntriesById, g_u32(ctx, self + MAKETEAM_FIELDS), label, 4);           /* ApplyToEntriesById */
    }
    ctx->gpr[3] = self;
}

/* ===================================================================================== */
/* Auction slots                                                                          */
/* ===================================================================================== */

enum { AUCTION_COUNT = 0x76, AUCTION_LIMIT = 0x7A };
#define AUCTION_COLOUR_GREY 0xFF909090u   /* ARGB text colour of the plain slot text */

/* Common start of the two auction slot setters: take the next free entry of the slot window,
 * place it at row*20 (single float at +0x10) and set its value (+0x5C). Returns the entry, or 0
 * when the window is full (r3 then stays the window). `sp` = the original 0x30 frame. */
static u32 auction_next_entry106(CPUState* ctx, u32 window, u32 value, u32 sp) {
    /* a full window gives no entry */
    const s32 count = g_s16(ctx, window + AUCTION_COUNT);
    if (count >= g_s16(ctx, window + AUCTION_LIMIT)) return 0;
    const u32 entry = guest_call(ctx, PSO3_TWindowBase_GetEntry, window, (u32)count);
    /* row position = count * 20, converted to float with the int-to-float bias */
    const u32 row = (u32)g_s16(ctx, window + AUCTION_COUNT) * 0x14u;
    const double bias = read_f64(ctx, INT_BIAS_AUCTION);
    set_fpr_ps0(ctx, 1, bias);
    set_fpr(ctx, 0, round_to_single(magic106(ctx, sp + 8, row ^ 0x80000000u) - bias));
    write_f32(ctx, entry + AUCTION_ENTRY_ROW_POS, ctx->fpr[0]);
    /* store the entry value */
    guest_call(ctx, PSO3_Object_Set5c, entry, value, row);
    return entry;
}
static void auction_advance106(CPUState* ctx, u32 window) {
    const s32 count = g_s16(ctx, window + AUCTION_COUNT);
    g_w16(ctx, window + AUCTION_COUNT, (u32)(count + 1));
    ctx->gpr[3] = (u32)count;
}

/* PSO3_AuctionSlot_SetTextAndFlag (802F74B4, 45 instructions). r3 slot window, r4 text, r5 value,
 * r6 flags. Fill the next entry with the text (colour 0xFF909090) and flags | 0x0A. Returns the
 * entry count before the increment (or the window when full). */
void port_AuctionSlot_SetTextAndFlag(CPUState* ctx) {
    const u32 window = ctx->gpr[3], text = ctx->gpr[4], value = ctx->gpr[5], flags = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* next free entry (0 when the window is full) */
    const u32 entry = auction_next_entry106(ctx, window, value, sp);
    if (entry) {
        /* grey text, flags | 0x0A, then count + 1 */
        guest_call(ctx, PSO3_AuctionSlot_SetText, entry, text, 0, AUCTION_COLOUR_GREY);
        guest_call(ctx, PSO3_WEntry_SetFlag1_Thunk, window, entry, flags | 0x0A);
        auction_advance106(ctx, window);
    }
    port_frame_leave(ctx, 0x30);
}

/* PSO3_AuctionSlot_SetTextFromEntry (802F7568, 50 instructions). r3 slot window, r4 text, r5 value,
 * r6 colour handle. Like SetTextAndFlag, with the normalized handle (kind 9) as colour and flag 9. */
void port_AuctionSlot_SetTextFromEntry(CPUState* ctx) {
    const u32 window = ctx->gpr[3], text = ctx->gpr[4], value = ctx->gpr[5], handle = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 entry = auction_next_entry106(ctx, window, value, sp);
    if (entry) {
        /* colour from the normalized handle (kind 9), flag 9 */
        const u32 colour = guest_call(ctx, PSO3_Handle_Normalize, window, handle, 9);
        guest_call(ctx, PSO3_AuctionSlot_SetText, entry, text, 0, colour);
        guest_call(ctx, PSO3_WEntry_SetFlag1_Thunk, window, entry, 9);
        auction_advance106(ctx, window);
    }
    port_frame_leave(ctx, 0x30);
}

/* ===================================================================================== */
/* Constructors and destructors                                                           */
/* ===================================================================================== */

/* TCCAeEffLoading fields (named in readability round 3). */
enum {
    AEEFF_STATE = 0xB8,   /* s32 state: 0 create layers, 1 tick */
    AEEFF_TIMER = 0xB4,   /* s32 countdown timer, decremented per tick */
};

/* PSO3_TCCAeEffLoading_Ctor (802FAC1C, 47 instructions). r3 loading effect. Base construction,
 * three -1 slots at +0xA8 and cleared state words (+0x48..+0x6C, +0x70..+0x9C, +0xA0..). */
void port_TCCAeEffLoading_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TCCAeEffLoadingBase_Ctor, self);
    g_w32(ctx, self + OBJ6_VTABLE, VTABLE_TCCAeEffLoading);
    g_w32(ctx, self + 0x00, g_u32(ctx, G_TCCAE_EFF_LOADING_VTABLE_PTR));
    g_w32(ctx, self + AEEFF_STATE, 0); g_w32(ctx, self + 0xA4, 0); g_w32(ctx, self + AEEFF_TIMER, 0);
    /* three -1 slots, then the cleared state words */
    for (u32 i = 0; i < 3; i++) g_w32(ctx, self + 0xA8 + i * 4, 0xFFFFFFFFu);
    g_w32(ctx, self + 0x48, 0);
    for (u32 i = 0; i < 9; i++) g_w32(ctx, self + 0x4C + i * 4, 0);
    for (u32 i = 0; i < 12; i++) g_w32(ctx, self + 0x70 + i * 4, 0);
    g_w32(ctx, self + 0xA0, 0);
    ctx->gpr[3] = self;
}

/* PSO3_TAdSinglePlyChrSelectGC_Ctor (801A3178, 50 instructions). r3 character-select screen,
 * r4 parent. Clear the members, create the file-select layout (+0x60), slot A (+0x28), the
 * status panel (+0x30) and the 0x708-byte selection cursor (+0x2C), both hidden (flag 0x10).
 * Returns self. */
void port_TAdSinglePlyChrSelectGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, FN6_TOBJECT_CTOR, self);
    g_w32(ctx, self + OBJ6_VTABLE, VTABLE_TAdSinglePlyChrSelectGC);
    g_w32(ctx, self + 0x00, g_u32(ctx, G_CLASSNAME_TADSINGLEPLYCHRSELECTGC));
    guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_ClearMembers, self, G_SYSFREE_ARG_BLOCK);                   /* ClearMembers */
    /* file-select layout, slot A and the status panel (hidden) */
    g_w32(ctx, self + CHRSEL_LAYOUT, guest_call(ctx, PSO3_TCCAdAeSinglePlyFileSelect_Create, self));       /* TCCAdAeSinglePlyFileSelect_Create */
    g_w32(ctx, self + CHRSEL_SLOT_A, guest_call(ctx, PSO3_TAdChrSelASlot_GetOrCreate, self, 0));    /* TAdChrSelASlot_GetOrCreate */
    g_w32(ctx, self + CHRSEL_STATUS_PANEL, guest_call(ctx, PSO3_AdStatusPanel_GetOrCreate, self, 0, 1, 0, 0, 0));   /* AdStatusPanel_GetOrCreate */
    guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, g_u32(ctx, self + CHRSEL_STATUS_PANEL));
    /* the 0x708-byte selection cursor (hidden) */
    u32 cursor = guest_call(ctx, FN6_HEAP_ALLOC, 0x708);
    if (cursor) cursor = guest_call(ctx, PSO3_TAdSelectCurGC_Ctor, cursor, self, G_ADCHRSEL_RECT_TABLE, G_ADCHRSEL_CURSOR_PARAMS);   /* TAdSelectCurGC_Ctor */
    g_w32(ctx, self + CHRSEL_CURSOR, cursor);
    guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, g_u32(ctx, self + CHRSEL_CURSOR));
    ctx->gpr[3] = self;
}

/* PSO3_TScreenFlashEffect_Dtor (802CF690, 51 instructions). r3 flash effect, r4 deletion flag.
 * Decrement the active-flash count, commit a pending camera mode 5, reset the card camera
 * director, clear the r13-0x4004 owner, destroy the child effect (+0x24, virtual +8 with 1). */
void port_TScreenFlashEffect_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], deleting = ctx->gpr[4];
    if (self) {
        g_w32(ctx, self + OBJ6_VTABLE, G_VT_TSCREENFLASHEFFECT);
        /* one flash less in the active count */
        const u32 count = g_u32(ctx, G_SCREEN_FLASH_ACTIVE_COUNT);
        g_w32(ctx, G_SCREEN_FLASH_ACTIVE_COUNT, count - 1);
        /* a pending camera mode 5 is committed, the card camera director reset */
        if ((guest_call(ctx, PSO3_TCameraCtrl_GetCurrentMode, count) & 0xFFFF) == 5)        /* TCameraCtrl_GetCurrentMode */
            guest_call(ctx, PSO3_TCameraCtrl_CommitModeChange);                                /* TCameraCtrl_CommitModeChange */
        guest_call(ctx, PSO3_TCardCameraDirector_SetMode_Thunk2, 0, 1);                              /* TCardCameraDirector_SetMode_Thunk2 */
        /* release the screen-effect owner slot */
        if (g_u32(ctx, G_GAME_MOTION_CLIP) == self) g_w32(ctx, G_GAME_MOTION_CLIP, 0);
        /* destroy the child effect through its virtual +8 */
        const u32 child = g_u32(ctx, self + FLASH_CHILD);
        if (child) {
            guest_call(ctx, g_u32(ctx, g_u32(ctx, child + OBJ6_VTABLE) + 8), child, 1);
            g_w32(ctx, self + FLASH_CHILD, 0);
        }
        /* base destructor, heap free when deleting */
        guest_call(ctx, FN6_TOBJECT_DTOR, self, 0);
        if ((s16)deleting > 0) guest_call(ctx, FN6_HEAP_FREE, self);
    }
    ctx->gpr[3] = self;
}


/* ===================================================================================== */
/* Battle preparation start and NPC talk                                                  */
/* ===================================================================================== */

/* PSO3_TCCBattlePrepMenu_StateInit (8029E1DC, 50 instructions). r3 menu.
 * Once +0x48 frames have passed: a remote owner gets the area NPC talk (0x0B for kind 1, else
 * 0x0C) and the shop; init the cipher at +0x88 with +0x4C, reset the entries outside battle state
 * 0x4404, build the info panel and the player-select window, then state 3 (in 0x4404) or 2. */
void port_TCCBattlePrepMenu_StateInit(CPUState* ctx) {
    const u32 menu = ctx->gpr[3];
    /* wait until the menu has been shown for a frame */
    if (g_s32(ctx, menu + BPM_FRAMES) < 1) return;
    /* a remote owner gets the area NPC talk and the shop */
    if (!guest_call(ctx, PSO3_TCCMenuSeqBase_IsLocalPlayerOwner, menu)) {                          /* IsLocalPlayerOwner */
        const u32 kind = guest_call(ctx, PSO3_Object_Get1c, menu);
        g_w32(ctx, menu + BPM_TALK, guest_call(ctx, PSO3_NpcTalk_NewForArea, kind == 1 ? 0xB : 0xC));   /* NpcTalk_NewForArea */
        guest_call(ctx, PSO3_TShopSequence_SetActiveShopForPlayer);                                    /* SetActiveShopForPlayer */
    }
    /* seed the cipher */
    guest_call(ctx, PSO3_V2Crypt_Init, menu + BPM_CIPHER, g_u32(ctx, menu + BPM_CIPHER_SEED));
    /* outside battle state 0x4404 reset the battle entries */
    if (!guest_call(ctx, PSO3_Battle_IsFlag4404Set)) {
        guest_call(ctx, PSO3_Mem_ZeroThunkCViaThunk2);
        guest_call(ctx, PSO3_Battle_ZeroAndMoveA);
    }
    /* build the info panel and the player-select window */
    guest_call(ctx, PSO3_TCCBattlePrepMenu_BuildInfoPanel);                                        /* BuildInfoPanel */
    guest_call(ctx, PSO3_PlayerSelectWindow_Build, BATTLEPREP_PLAYERSEL);
    /* state 3 in battle state 0x4404, else 2 */
    guest_call(ctx, FN6_SET_STATE, menu, guest_call(ctx, PSO3_Battle_IsFlag4404Set) ? 3 : 2);
}


/* ===================================================================================== */
/* Shared yes/no message windows                                                          */
/* ===================================================================================== */

#define YESNO_SHARED_LIST SMALL_DATA(-0x3BDC)   /* five shared window slots */
#define YESNO_SHARED_REFS SMALL_DATA(-0x3BE0)   /* reference count of that list */

/* destroy a child object through its virtual +8 (flag 1) and clear the field */
static void delete_child106(CPUState* ctx, u32 field) {
    const u32 child = g_u32(ctx, field);
    ctx->gpr[3] = child;
    if (child) guest_call(ctx, g_u32(ctx, g_u32(ctx, child + OBJ6_VTABLE) + 8), child, 1);
    g_w32(ctx, field, 0);
}

/* PSO3_TWindowMessageYesNoTaskShare_Update (802EC7FC, 56 instructions). r3 window.
 * Update its two child objects (+0x20, +0x24) through virtual +0x0C while their chain is alive,
 * otherwise destroy them; then the base yes/no update. */
void port_TWindowMessageYesNoTaskShare_Update(CPUState* ctx) {
    const u32 window = ctx->gpr[3];
    /* update each child while alive, else destroy it */
    for (u32 field = YESNO_CHILD_A; field <= YESNO_CHILD_B; field += 4) {
        const u32 child = g_u32(ctx, window + field);
        ctx->gpr[3] = child;
        if (!child) continue;
        if (guest_call(ctx, PSO3_TObject_IsAliveChain_8013453C, child)) {
            const u32 again = g_u32(ctx, window + field);
            guest_call(ctx, g_u32(ctx, g_u32(ctx, again + OBJ6_VTABLE) + 0x0C), again);
        } else delete_child106(ctx, window + field);
    }
    /* base yes/no update */
    guest_call(ctx, PSO3_TWindowMessageYesNo_Update, window);
}

/* PSO3_TWindowMessageYesNoTaskShare_Dtor (802EC934, 64 instructions). r3 window, r4 deletion flag.
 * Remove it from the shared list, destroy both children, release the list with its last
 * reference, then the yes/no destructor and optional heap free. Returns self. */
void port_TWindowMessageYesNoTaskShare_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], deleting = ctx->gpr[4];
    if (self) {
        g_w32(ctx, self + OBJ6_VTABLE, VTABLE_TWindowMessageYesNoTaskShare);
        /* remove self from the shared list */
        for (u32 i = 0; i < 5; i++) {
            const u32 list = g_u32(ctx, YESNO_SHARED_LIST);
            if (list && g_u32(ctx, list + i * 4) == self) g_w32(ctx, list + i * 4, 0);
        }
        /* destroy both children */
        delete_child106(ctx, self + YESNO_CHILD_A);
        delete_child106(ctx, self + YESNO_CHILD_B);
        /* release the list with the last reference */
        const u32 refs = g_u32(ctx, YESNO_SHARED_REFS) - 1;
        g_w32(ctx, YESNO_SHARED_REFS, refs);
        if (refs == 0) guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, YESNO_SHARED_LIST));
        /* base destructor, heap free when deleting */
        guest_call(ctx, PSO3_TWindowMessageYesNo_Dtor, self, 0);
        if ((s16)deleting > 0) guest_call(ctx, FN6_HEAP_FREE, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TWindowMessageYesNoTaskShare_Render (802EC6CC, 76 instructions). r3 window.
 * While open (+0x28 == 0): draw its children in 3D with fog off (ZMode compare/update on),
 * skipping child +0x20 when an earlier shared window of the same group (+0x2C) is open, and
 * skipping hidden children (flag 0x10); restore the 3D control word afterwards. */
void port_TWindowMessageYesNoTaskShare_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (g_u32(ctx, self + YESNO_CLOSED) != 0) return;
    /* is an earlier open shared window of the same group covering this one? */
    const u32 group_byte = g_u8(ctx, self + YESNO_GROUP);
    u32 covered = 0;
    ctx->gpr[3] = group_byte;
    const u32 list = g_u32(ctx, YESNO_SHARED_LIST);
    if ((s8)group_byte >= 0 && list) {
        u32 i = 0;
        for (; i < 5; i++) {
            const u32 other = g_u32(ctx, list + i * 4);
            if (!other) continue;
            if (other == self) break;
            if (g_s8(ctx, other + YESNO_GROUP) == (s8)group_byte && g_u32(ctx, other + YESNO_CLOSED) == 0) { covered = 1; break; }
        }
        ctx->gpr[3] = i * 4;
    }
    /* 3D state: Z compare/update on, fog off */
    guest_call(ctx, PSO3_Gx_SetZModeAndCompLoc_8009EECC);
    guest_call(ctx, SDK_GXSetZMode, 1, 7, 1);
    guest_call(ctx, PSO3_Nj_SetModel_8009EDC8, 1);
    const u32 control = g_u32(ctx, G_NJ_RENDER_MODE);
    guest_call(ctx, PSO3_Nj_Control3D_8038D514, 1);
    guest_call(ctx, PSO3_Fog_DisableAndResetView);
    /* draw the visible children through virtual +0x10 */
    for (u32 field = YESNO_CHILD_A; field <= YESNO_CHILD_B; field += 4) {
        const u32 child = g_u32(ctx, self + field);
        ctx->gpr[3] = child;
        if (!child || (field == YESNO_CHILD_A && covered) || (g_u16(ctx, child + UIOBJ_FLAGS) & UIOBJ_HIDDEN)) continue;
        guest_call(ctx, g_u32(ctx, g_u32(ctx, child + OBJ6_VTABLE) + 0x10), child);
    }
    /* restore fog and the saved 3D control word */
    guest_call(ctx, PSO3_Fog_EnableAndApplyScreenShift);
    guest_call(ctx, PSO3_Nj_Control3D_8038D514, control);
}

/* ===================================================================================== */
/* Battle-preparation states, rules and global menu flags                                 */
/* ===================================================================================== */

/* PSO3_TCCBattlePrepMenu_StatePlayerSelect (8029DF38, 58 instructions). r3 menu.
 * On entry create the player-select wheel (+0x68), close the main window and rebuild the
 * player-select window. When the wheel closes: launch (state 7, +0x170 bit0) if battle state
 * 0x4404 is set and the wheel confirmed, else back to state 2; the wheel is deleted. */
void port_TCCBattlePrepMenu_StatePlayerSelect(CPUState* ctx) {
    const u32 menu = ctx->gpr[3];
    /* on entry: create the wheel, close the main window, rebuild the player-select window */
    if (guest_call(ctx, FN6_STATE_CHANGED, menu)) {
        if (!g_u32(ctx, menu + BPM_WHEEL)) g_w32(ctx, menu + BPM_WHEEL, guest_call(ctx, PSO3_TCCMenuSeqBase_CreateWithWheel, menu));   /* CreateWithWheel */
        const u32 window = g_u32(ctx, menu + BPM_MAIN_WINDOW);
        if (window) guest_call(ctx, PSO3_Window_BeginClose, window);
        guest_call(ctx, PSO3_PlayerSelectWindow_Build, 0);
    }
    /* no wheel: back to the main state */
    if (!g_u32(ctx, menu + BPM_WHEEL)) guest_call(ctx, FN6_SET_STATE, menu, 2);
    if (!guest_call(ctx, PSO3_TCCMenuSeqBase_IsCloseRequested, g_u32(ctx, menu + BPM_WHEEL))) return;   /* IsCloseRequested */
    /* wheel confirmed in battle state 0x4404: launch (state 7), else back to state 2 */
    if (guest_call(ctx, PSO3_Battle_IsFlag4404Set) && guest_call(ctx, PSO3_Object_Get14c, g_u32(ctx, menu + BPM_WHEEL))) {   /* 4404, Get14c */
        g_w32(ctx, menu + BPM_FLAGS, g_u32(ctx, menu + BPM_FLAGS) | 1);
        guest_call(ctx, FN6_SET_STATE, menu, 7);
    } else guest_call(ctx, FN6_SET_STATE, menu, 2);
    /* delete the wheel */
    const u32 wheel = g_u32(ctx, menu + BPM_WHEEL);
    ctx->gpr[3] = wheel;
    if (wheel) { guest_call(ctx, FN6_MARK_DELETE, wheel); g_w32(ctx, menu + BPM_WHEEL, 0); }
}

/* RuleMenu fields (named in readability round 3). */
enum {
    RULE_BLOCK_B = 0x138,   /* start of the 0x230-byte second rule block */
    RULE_BLOCK_C = 0x700,   /* start of the 0x1C4-byte block after option table B */
    RULE_CHOICES = 0x368,   /* start of the 0x330-byte rule choices cleared before cipher re-seed */
};

/* PSO3_RuleMenu_ResetState (802C6854, 59 instructions).
 * Clear the rule-menu block 0x804F2EB0, load the default rule set (card battle 0x80421888,
 * otherwise 0x80421874) and the two 0x34-byte option tables, clear the r13-0x4080 word and
 * re-seed both rule ciphers. */
void port_RuleMenu_ResetState(CPUState* ctx) {
    const u32 rules = RULE_MENU_BLOCK;
    #define FN6_MEMSET  SDK_memset
    #define FN6_MEMMOVE SDK_memmove
    /* clear the three parts of the rule block */
    guest_call(ctx, FN6_MEMSET, rules, 0, 0x138);
    guest_call(ctx, FN6_MEMSET, rules + RULE_BLOCK_B, 0, 0x230);
    guest_call(ctx, FN6_MEMSET, rules + RULE_BLOCK_C, 0, 0x1C4);
    /* load the default rule set */
    const u32 defaults = guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) ? RULE_DEFAULTS_CARD : RULE_DEFAULTS_OTHER;
    guest_call(ctx, FN6_MEMMOVE, rules + DEFAULT_RULES, defaults, 0x14);
    g_w32(ctx, rules + ACTIVE_SLOT, 0);
    g_w32(ctx, G_RULE_MENU_FLAGS, 0);
    /* load the two option tables */
    guest_call(ctx, FN6_MEMMOVE, rules + RULE_A, RULE_OPTION_TABLE_FIXED, 0x34);
    const u32 options = guest_call(ctx, PSO3_Scene_IsCardBattle_Thunk3);
    guest_call(ctx, FN6_MEMMOVE, rules + RULE_B, options, 0x34);
    /* clear the choices and re-seed both rule ciphers */
    guest_call(ctx, FN6_MEMSET, rules + RULE_CHOICES, 0, 0x330);
    guest_call(ctx, PSO3_V2Crypt_InitWithRand2);
    guest_call(ctx, PSO3_V2Crypt_InitWithRand);
}


/* PSO3_TCCMenuSeqBase_InitGlobalFlagsForLocalPlayer (802A9148, 64 instructions). r3 received
 * menu packet (+8 menu kind -1..0x14, +9 player 0..3, +0xC value). Kind -1 sets global menu flag
 * 1. For another player's shop/auction kinds (1, 2 / 0x11) close the local one when open; then
 * hand the player and value to the kind's handler object. */
void port_TCCMenuSeqBase_InitGlobalFlagsForLocalPlayer(CPUState* ctx) {
    const u32 packet = ctx->gpr[3];
    guest_call(ctx, PSO3_ByteSwap16At2And32Alt56, packet);
    /* validate kind (-1..0x14) and player (0..3) */
    const s32 kind = g_s8(ctx, packet + MENUPKT_KIND);
    ctx->gpr[3] = (u32)kind;
    if (kind < -1 || kind >= 0x15) return;
    const u32 player_byte = g_u8(ctx, packet + MENUPKT_PLAYER);
    if ((s8)player_byte < 0 || (s8)player_byte >= 4) return;
    /* kind -1 only sets global menu flag 1 */
    if (kind == -1) { guest_call(ctx, PSO3_TCCMenuSeqBase_SetGlobalMenuFlags, 1); return; }          /* SetGlobalMenuFlags */
    /* for another player, close the local shop/auction window of that kind when open */
    const u32 local = (u32)(s32)(s16)guest_call(ctx, PSO3_Battle_GetLocalPlayerIndex, (u32)kind, player_byte);   /* GetLocalPlayerIndex */
    if ((u32)(s32)g_s8(ctx, packet + MENUPKT_PLAYER) != local) {
        const s32 now = g_s8(ctx, packet + MENUPKT_KIND);
        if (now == 1 || now == 2) {
            if (guest_call(ctx, PSO3_Global_Test4230, local)) guest_call(ctx, PSO3_Object_MarkForDeleteViaThunk8);   /* Test4230, MarkForDeleteViaThunk8 */
        } else if (now == 0x11) {
            if (guest_call(ctx, PSO3_Global_Test3b70, local)) guest_call(ctx, PSO3_Object_MarkForDeleteViaThunk7);   /* Test3b70, MarkForDeleteViaThunk7 */
        }
    }
    /* hand the player and value to the kind handler */
    const u32 handler = guest_call(ctx, PSO3_Table21_CallHandler, (u32)g_s8(ctx, packet + MENUPKT_KIND));
    if (!handler) return;
    guest_call(ctx, PSO3_Object_Set3c, handler, (u32)g_s8(ctx, packet + MENUPKT_PLAYER));
    guest_call(ctx, PSO3_Object_Set4c, handler, g_u32(ctx, packet + MENUPKT_VALUE));
}

/* PSO3_Auction_BuildSlotText (802F7630, 72 instructions). r3 slot window, r4-r7 the four column
 * texts, r8/r9 colours of columns 0/1, r10 entry value, stack argument 9 flags. Fills the next
 * entry (or re-fills entry r10 when the window is full) and advances the count while not full.
 * Returns the count before the increment. */
void port_Auction_BuildSlotText(CPUState* ctx) {
    const u32 window = ctx->gpr[3], t0 = ctx->gpr[4], t1 = ctx->gpr[5], t2 = ctx->gpr[6], t3 = ctx->gpr[7];
    const u32 c0 = ctx->gpr[8], c1 = ctx->gpr[9], value = ctx->gpr[10];
    const u32 flags = g_u32(ctx, ctx->gpr[1] + 8);                        /* 9th argument (caller frame) */
    const u32 sp = port_frame_enter(ctx, 0x40);
    /* a full window re-fills entry r10, otherwise take the next entry */
    u32 entry;
    if (g_s16(ctx, window + AUCTION_COUNT) >= g_s16(ctx, window + AUCTION_LIMIT))
        entry = guest_call(ctx, PSO3_TWindowBase_GetEntry, window, value);
    else entry = auction_next_entry106(ctx, window, value, sp);
    /* the four column texts */
    guest_call(ctx, PSO3_AuctionSlot_SetText, entry, t0, 0, c0);
    guest_call(ctx, PSO3_AuctionSlot_SetText, entry, t1, 1, c1);
    guest_call(ctx, PSO3_AuctionSlot_SetText, entry, t2, 2, 0xFFFFFFFFu);
    guest_call(ctx, PSO3_AuctionSlot_SetText, entry, t3, 3, 0xFFFFFFFFu);
    /* flags, then advance the count while not full */
    guest_call(ctx, PSO3_WEntry_SetFlag1_Thunk, window, entry, flags);
    const s32 count = g_s16(ctx, window + AUCTION_COUNT);
    if (count < g_s16(ctx, window + AUCTION_LIMIT)) g_w16(ctx, window + AUCTION_COUNT, (u32)(count + 1));
    ctx->gpr[3] = (u32)count;
    port_frame_leave(ctx, 0x40);
}

/* ===================================================================================== */
/* Main cursor and action palette                                                         */
/* ===================================================================================== */


/* PSO3_TMainCursor_Update (8009A81C, 74 instructions). r3 cursor.
 * Invalid actions switch to state 2 (fade out, deleted below r2-0x6E50). State 0 drops the cursor
 * by r2-0x6E44 per frame to its lower limit, then rests in state 1 with the pickup or blocked SE. */
void port_TMainCursor_Update(CPUState* ctx) {
    const u32 cursor = ctx->gpr[3];
    /* an invalid action switches to the fade-out state 2 */
    if (g_s32(ctx, cursor + CURSOR_STATE) != 2) {
        guest_call(ctx, PSO3_TMainCursor_ValidateAction, cursor);                             /* ValidateAction */
        if (guest_call(ctx, PSO3_TMainCursor_TestFlag1Invalid, cursor)) g_w32(ctx, cursor + CURSOR_STATE, 2);   /* TestFlag1Invalid */
    }
    /* state 0: drop to the lower limit, then rest (state 1) and play the SE */
    const s32 state = g_s32(ctx, cursor + CURSOR_STATE);
    if (state == 0) {
        set_fpr(ctx, 1, g_f32(ctx, cursor + CURSOR_Y));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[1] - g_f32(ctx, CURSOR_DROP_STEP)));
        write_f32(ctx, cursor + CURSOR_Y, ctx->fpr[0]);
        set_fpr(ctx, 1, g_f32(ctx, cursor + CURSOR_Y));
        set_fpr(ctx, 0, g_f32(ctx, cursor + CURSOR_Y_LIMIT));
        if (ctx->fpr[1] > ctx->fpr[0]) return;
        set_fpr(ctx, 0, g_f32(ctx, cursor + CURSOR_Y_REST));
        write_f32(ctx, cursor + CURSOR_Y, ctx->fpr[0]);
        g_w32(ctx, cursor + CURSOR_STATE, 1);
        if (guest_call(ctx, PSO3_TMainCursor_TestFlag8, cursor)) return;                  /* TestFlag8 */
        const u32 se = guest_call(ctx, PSO3_TMainCursor_TestFlag4Blocked, cursor) ? 0x2416 : 0x1D11;   /* TestFlag4Blocked */
        guest_call(ctx, PSO3_SE_Play_80130608, se, cursor + CURSOR_SE_HANDLE, 0, 1);
    /* state 2: fade out, delete the cursor when the fade reaches its end */
    } else if (state == 2) {
        guest_call(ctx, PSO3_TMainCursor_GetFloat0, cursor + CURSOR_FADE);                       /* GetFloat0 -> f1 */
        set_fpr(ctx, 2, g_f32(ctx, CURSOR_FADE_STEP));
        set_fpr(ctx, 0, g_f32(ctx, CURSOR_FADE_END));
        set_fpr(ctx, 1, round_to_single(ctx->fpr[1] - ctx->fpr[2]));
        if (ctx->fpr[1] > ctx->fpr[0]) guest_call(ctx, PSO3_TMainCursor_SetFloat0, cursor + CURSOR_FADE);   /* SetFloat0(f1) */
        else guest_call(ctx, FN6_MARK_DELETE, cursor);
    }
}


/* ===================================================================================== */
/* Single-player character select                                                         */
/* ===================================================================================== */

/* PSO3_TAdSinglePlyChrSelectGC_StateCheckSaves (801A2A98, 75 instructions). r3 select screen.
 * B (or stick-back) cancels to state 0x0B with SE 0x51426. When the slot list is ready (state
 * 1) or the card has no characters (+0x64 == 0) close the message and go to state 0 / 2; while
 * the memory card is still busy for more than 10 frames show message 0x16. */
void port_TAdSinglePlyChrSelectGC_StateCheckSaves(CPUState* ctx) {
    const u32 screen = ctx->gpr[3];
    /* B (or stick back) cancels to state 0x0B */
    if (guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_STATE, 2) || guest_call(ctx, PSO3_Pad_IsPressedWithStick, G_PAD_RECORD_COPY, 2)) {   /* Pad_IsPressed(+Stick) */
        guest_call(ctx, PSO3_SE_Play_80130608, 0x51426u, 0, 0, 0);
        g_w32(ctx, screen + CHRSEL_STATE, 0x0B);
        return;
    }
    #define CHRSEL_MESSAGE 0x3C
    /* slot list ready: close the message, state 0 */
    if (guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, g_u32(ctx, screen + CHRSEL_SLOT_A)) == 1) {   /* Parent_GetState */
        const u32 message = g_u32(ctx, screen + CHRSEL_MESSAGE);
        ctx->gpr[3] = message;
        if (message) { guest_call(ctx, FN6_WINDOW_CLOSE, message); g_w32(ctx, screen + CHRSEL_MESSAGE, 0); }
        g_w32(ctx, screen + CHRSEL_STATE, 0);
        return;
    }
    /* memory card still busy: keep waiting */
    if (guest_call(ctx, PSO3_MemCard_FinishAndClose, 0)) return;
    /* no characters on the card: close the message, state 2 */
    if (g_s32(ctx, screen + CHRSEL_GUILD_CARD) == 0) {
        const u32 message = g_u32(ctx, screen + CHRSEL_MESSAGE);
        ctx->gpr[3] = message;
        if (message) { guest_call(ctx, FN6_WINDOW_CLOSE, message); g_w32(ctx, screen + CHRSEL_MESSAGE, 0); }
        g_w32(ctx, screen + CHRSEL_STATE, 2);
        return;
    }
    /* after more than 10 frames of waiting show message 0x16 */
    const u32 waited = g_u32(ctx, screen + CHRSEL_WAIT_FRAMES);
    g_w32(ctx, screen + CHRSEL_WAIT_FRAMES, waited + 1);
    ctx->gpr[3] = waited;
    if ((s32)(waited + 1) <= 0x0A || g_u32(ctx, screen + CHRSEL_MESSAGE)) return;
    g_w32(ctx, screen + CHRSEL_MESSAGE, guest_call(ctx, PSO3_TAdChrSelASlotGC_CreateMessageWindow, g_u32(ctx, screen + CHRSEL_SLOT_A), 0, 0x16));   /* CreateMessageWindow */
}

/* ===================================================================================== */
/* Player status window, card-entry menu and battle-prep main menu                        */
/* ===================================================================================== */

/* TAdPlyStatusGC fields (named in readability round 3). */
enum {
    PLYSTAT_ENTRY0_SIZE_X = 0x28,   /* f32 guide entry 0 width (432.0) */
    PLYSTAT_ENTRY0_SIZE_Y = 0x2C,   /* f32 guide entry 0 height (421.0) */
    PLYSTAT_ENTRY0_SIZE2_X = 0x30,   /* f32 guide entry 0 second width copy */
    PLYSTAT_ENTRY0_TEXT = 0x44,   /* u32 guide entry 0 text pointer (text 0x1E/4) */
    PLYSTAT_ENTRY1_SIZE_X = 0x4C,   /* f32 guide entry 1 width (432.0) */
    PLYSTAT_ENTRY1_SIZE_Y = 0x50,   /* f32 guide entry 1 height (421.0) */
    PLYSTAT_ENTRY1_SIZE2_X = 0x54,   /* f32 guide entry 1 second width copy */
    PLYSTAT_ENTRY1_SIZE2_Y = 0x58,   /* f32 guide entry 1 second height copy */
    PLYSTAT_ENTRY1_TEXT = 0x68,   /* u32 guide entry 1 text pointer (text 0x1E/5) */
};

/* PSO3_TAdPlyStatusGC_Ctor (801C17B0, 77 instructions). r3 status window, r4 parent, r5 owner
 * (stored at r13-0x4AC8). Two 0x24-byte guide entries at +0x24 (texts 0x1E/4 and 0x1E/5, size
 * r2-0x4DF4/-0x4DF0, 8x30 cells), the guide buttons, and the draw-line task hidden. Returns self. */
void port_TAdPlyStatusGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], owner = ctx->gpr[5];
    guest_call(ctx, FN6_TOBJECT_CTOR, self);
    g_w32(ctx, self + OBJ6_VTABLE, VTABLE_TAdPlyStatusGC);
    /* two 0x24-byte guide entries */
    guest_call(ctx, SDK___construct_array, self + PLYSTAT_ENTRY0, PSO3_Struct24_InitSentinels, 0, 0x24, 2);
    g_w32(ctx, self + 0x00, g_u32(ctx, G_CLASSDESC_TADPLYSTATUSGC));
    const double width = g_f32(ctx, PLYSTAT_GUIDE_WIDTH), height = g_f32(ctx, PLYSTAT_GUIDE_HEIGHT);
    set_fpr(ctx, 1, width);
    g_w32(ctx, self + 0x1C, 0);
    set_fpr(ctx, 0, height);
    g_w32(ctx, self + 0x20, g_u32(ctx, self + 0x1C));
    g_w32(ctx, self + PLYSTAT_LAYOUT, 0);
    g_w32(ctx, SMALL_DATA(-0x4ACC), 0);
    g_w32(ctx, G_TADPLYSTATUSGC_OWNER, owner);
    g_w32(ctx, SMALL_DATA(-0x4AC0), 1);
    /* entry 0 (at +0x24): size, text 0x1E/4, 8x30 cells */
    g_w32(ctx, self + PLYSTAT_ENTRY0, 2);
    write_f32(ctx, self + PLYSTAT_ENTRY0_SIZE_X, width); write_f32(ctx, self + PLYSTAT_ENTRY0_SIZE_Y, height);
    write_f32(ctx, self + PLYSTAT_ENTRY0_SIZE2_X, width); write_f32(ctx, self + 0x34, height);
    g_w32(ctx, self + PLYSTAT_ENTRY0_TEXT, guest_call(ctx, FN6_GET_STRING, 0x1E, 4, 1, 0, 0));
    g_w32(ctx, self + 0x38, 0);
    set_fpr(ctx, 1, width);
    g_w32(ctx, self + 0x3C, 8);
    set_fpr(ctx, 0, height);
    g_w32(ctx, self + 0x40, 0x1E);
    /* entry 1 (at +0x48): same size, text 0x1E/5 */
    g_w32(ctx, self + PLYSTAT_ENTRY1, 2);
    write_f32(ctx, self + PLYSTAT_ENTRY1_SIZE_X, width); write_f32(ctx, self + PLYSTAT_ENTRY1_SIZE_Y, height);
    write_f32(ctx, self + PLYSTAT_ENTRY1_SIZE2_X, width); write_f32(ctx, self + PLYSTAT_ENTRY1_SIZE2_Y, height);
    g_w32(ctx, self + PLYSTAT_ENTRY1_TEXT, guest_call(ctx, FN6_GET_STRING, 0x1E, 5, 0x1E));
    g_w32(ctx, self + 0x5C, 0);
    g_w32(ctx, self + 0x60, 8);
    g_w32(ctx, self + 0x64, 0x1E);
    /* guide buttons, then hide the draw-line task */
    guest_call(ctx, PSO3_TAdGuideButtonGC_CreateWithPos, self, self + PLYSTAT_ENTRY0, 8);                 /* TAdGuideButtonGC_CreateWithPos */
    const u32 task = guest_call(ctx, PSO3_TAdPlyStatusGC_GetDrawLineTask);                      /* GetDrawLineTask */
    if (task) guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, task);
    ctx->gpr[3] = self;
}

#define CARDENTRY_LAST_CURSOR SMALL_DATA(-0x424C)

/* PSO3_TCardEntryMenu_StateSelectCharaFolder (8028EB50, 82 instructions). r3 card-entry menu.
 * On entry open the folder window. Track the cursor (+0xC0), refreshing the preview line when it
 * moves in preview mode (+0xD8); a selection goes to state 6 (or 7 with the owner seat: the local
 * player in card battles, else +0xC4); cancel hides the info object and goes to state 4. */
void port_TCardEntryMenu_StateSelectCharaFolder(CPUState* ctx) {
    const u32 menu = ctx->gpr[3];
    /* first use: reset the remembered cursor */
    if (g_s8(ctx, G_CARDENTRY_CHARAFOLDER_INIT) == 0) {
        g_w32(ctx, CARDENTRY_LAST_CURSOR, 0xFFFFFFFFu);
        g_w8(ctx, G_CARDENTRY_CHARAFOLDER_INIT, 1);
    }
    /* on entry open the folder window */
    if (guest_call(ctx, FN6_STATE_CHANGED, menu)) {
        guest_call(ctx, PSO3_UI_CloseWindow4194);
        guest_call(ctx, PSO3_TWindow_RuleMenu_OpenAlt, menu);
        g_w32(ctx, CARDENTRY_LAST_CURSOR, 0xFFFFFFFFu);
    }
    /* follow the cursor */
    const u32 window = g_u32(ctx, menu + CARDENTRY_FOLDER_WINDOW);
    ctx->gpr[3] = window;
    if (!window) return;
    const u32 entry = guest_call(ctx, PSO3_Window_GetCurrentEntry, window);              /* Window_GetCurrentEntry */
    g_w32(ctx, menu + CARDENTRY_CURSOR, entry);
    /* preview mode: refresh the preview line when the cursor moved */
    if (g_u32(ctx, menu + CARDENTRY_PREVIEW) != 0 && g_u32(ctx, CARDENTRY_LAST_CURSOR) != g_u32(ctx, menu + CARDENTRY_CURSOR)) {
        guest_call(ctx, PSO3_TAdDrawLineTask_ClearFlag10ViaThunk2, menu, g_u32(ctx, menu + CARDENTRY_CURSOR), 0, G_CARDENTRY_VEC2_171_160);   /* ClearFlag10ViaThunk2 */
        g_w32(ctx, CARDENTRY_LAST_CURSOR, g_u32(ctx, menu + CARDENTRY_CURSOR));
    }
    /* selection: state 6, or state 7 with the owner seat */
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag2, g_u32(ctx, menu + CARDENTRY_FOLDER_WINDOW))) {
        if (g_u32(ctx, menu + CARDENTRY_PREVIEW) == 0) {
            g_w32(ctx, menu + CARDENTRY_SEAT, entry);
            guest_call(ctx, FN6_SET_STATE, menu, 6);
        } else {
            u32 seat;
            if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C)) seat = (u32)(s32)(s16)guest_call(ctx, PSO3_Battle_GetLocalPlayerIndex);   /* IsCardBattle, GetLocalPlayerIndex */
            else seat = g_u32(ctx, menu + CARDENTRY_SEAT_LIST);
            g_w32(ctx, menu + CARDENTRY_SEAT, seat);
            g_w32(ctx, menu + CARDENTRY_CURSOR, entry);
            guest_call(ctx, FN6_SET_STATE, menu, 7);
        }
    /* cancel: hide the info object, state 4 */
    } else if (guest_call(ctx, PSO3_TWindowBase_GetFlag4, g_u32(ctx, menu + CARDENTRY_FOLDER_WINDOW))) {
        const u32 info = g_u32(ctx, menu + CARDENTRY_IMAGE);
        if (info) guest_call(ctx, PSO3_UIObj_HideAndSnapPos, info);
        guest_call(ctx, FN6_SET_STATE, menu, 4);
    }
}

/* PSO3_TCardEntryMenu_StateWaitStart (8028DE18, 83 instructions). r3 card-entry menu.
 * On entry of a card battle without the local rule flags show rule text 0x35 (window priority
 * r2-0x3B70). When the rules allow starting: team balance (outside state 0x4404) decides state 0x11
 * or the block reason + state 0x10. Otherwise START on the menu's pad sends entry action 1/3/0x0B. */
void port_TCardEntryMenu_StateWaitStart(CPUState* ctx) {
    const u32 menu = ctx->gpr[3];
    /* entering a card battle without the local rule flags: show rule text 0x35 on top */
    if (guest_call(ctx, FN6_STATE_CHANGED, menu) && guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) && !guest_call(ctx, PSO3_Battle_TestRuleFlagsForLocalPlayer)) {
        const u32 text = guest_call(ctx, PSO3_RuleText_Get, 0x35);
        guest_call(ctx, PSO3_TWindow_AddLine_Thunk2, G_CARDENTRY_WINDOW_VEC2_195_212, G_CARDENTRY_LINE_POS_PAD, text, 0, 0x80420000u);   /* TWindow_AddLine_Thunk2 */
        const u32 window = g_u32(ctx, G_MESSAGE_PAGE_8057DD8C);
        ctx->gpr[3] = window;
        if (window) {
            set_fpr(ctx, 1, g_f32(ctx, WAITSTART_PRIORITY));
            guest_call(ctx, PSO3_TWindowBase_SetPriorityAndReinsert, window);                         /* SetPriorityAndReinsert */
        }
    }
    /* rules allow starting: team balance decides state 0x11 or the block reason + state 0x10 */
    if (guest_call(ctx, PSO3_RuleFlags_TestViaThunk)) {
        u32 reason = 0;
        if (!guest_call(ctx, PSO3_Battle_IsFlag4404Set)) reason = guest_call(ctx, PSO3_BattlePrep_CheckTeamBalance);   /* 4404, CheckTeamBalance */
        if (reason == 0) guest_call(ctx, FN6_SET_STATE, menu, 0x11);
        else {
            guest_call(ctx, PSO3_TCardEntryMenu_ShowStartBlockReason, menu, G_CARDENTRY_WINDOW_VEC2_195_212, G_CARDENTRY_START_REASON_POS_A, reason);    /* ShowStartBlockReason */
            guest_call(ctx, FN6_SET_STATE, menu, 0x10);
        }
        guest_call(ctx, PSO3_UI_CloseWindow4194);
        return;
    }
    if (guest_call(ctx, PSO3_Battle_IsFlag4404Set) && guest_call(ctx, PSO3_Global_Get20OrNull)) return;   /* 4404, Global_Get20OrNull */
    /* otherwise START on the menu pad sends entry action 1/3/0x0B */
    const u32 pad = guest_call(ctx, PSO3_Global_Return0, menu) * 0x50;
    if (guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_MAIN + pad, 2, pad)) {
        guest_call(ctx, PSO3_TCardEntryMenu_SendEntryAction, menu, 1, 3, 0x0B);                  /* SendEntryAction */
        guest_call(ctx, PSO3_UI_CloseWindow4194);
    }
}

/* PSO3_TCCBattlePrepMenu_BuildMainMenu (8029D678, 89 instructions). r3 menu.
 * Create (or reopen) the four-item main window (+0x64, title rule text 0x14, items from the
 * 0x8041EBA0 text ids) and enable/disable items 2 (rules locked by r13-0x4080 bit0), 3 (team
 * balance) and 1; the remote side's window is read-only (flag 0x40). */
void port_TCCBattlePrepMenu_BuildMainMenu(CPUState* ctx) {
    const u32 menu = ctx->gpr[3];
    #define FN6_ENTRY_ON  PSO3_TWindow_GetEntry_Thunk11   /* PSO3_TWindow_GetEntry_Thunk11(window, index): enable */
    #define FN6_ENTRY_OFF PSO3_TWindow_GetEntryThunk2   /* PSO3_TWindow_GetEntryThunk2(window, index, -1): disable */
    const u32 window = g_u32(ctx, menu + BPM_MAIN_WINDOW);
    /* no window yet: create it with its four items */
    if (!window) {
        const u32 title = guest_call(ctx, PSO3_RuleText_Get, 0x14);
        g_w32(ctx, menu + BPM_MAIN_WINDOW, guest_call(ctx, PSO3_TWindowMenu_CreateWithScroll_Thunk, BATTLEPREP_MAIN_LAYOUT, 4, title));   /* CreateWithScroll_Thunk */
        if (!g_u32(ctx, menu + BPM_MAIN_WINDOW)) return;
        for (u32 i = 0; i < 4; i++) {
            const u32 text = guest_call(ctx, PSO3_RuleText_Get, g_u32(ctx, BATTLEPREP_ITEM_TEXTS + i * 4));
            guest_call(ctx, PSO3_TWindow_AddItem, g_u32(ctx, menu + BPM_MAIN_WINDOW), text, 0xC, i);
        }
        set_fpr(ctx, 1, g_f32(ctx, MAINMENU_SCROLL_TOP));
        guest_call(ctx, PSO3_TWindow_SetScrollTop, g_u32(ctx, menu + BPM_MAIN_WINDOW));
        guest_call(ctx, PSO3_TWindow_LayoutEntriesScroll, g_u32(ctx, menu + BPM_MAIN_WINDOW));          /* LayoutEntriesScroll */
        guest_call(ctx, PSO3_TWindowMenu_SetCursorClamped, g_u32(ctx, menu + BPM_MAIN_WINDOW), 0);       /* SetCursorClamped */
    } else {
        /* window exists: reopen it */
        guest_call(ctx, PSO3_TWindow_OpenWithSE, window);
        guest_call(ctx, PSO3_TCameraEditor_ClearConfirmFlagAndRefresh, g_u32(ctx, menu + BPM_MAIN_WINDOW));          /* ClearConfirmFlagAndRefresh */
    }
    /* enable/disable item 2 (rules locked), 3 (team balance) and 1 */
    if (!guest_call(ctx, PSO3_Global_Get4080Bit0)) guest_call(ctx, FN6_ENTRY_ON, g_u32(ctx, menu + BPM_MAIN_WINDOW), 2);   /* Global_Get4080Bit0 */
    else guest_call(ctx, FN6_ENTRY_OFF, g_u32(ctx, menu + BPM_MAIN_WINDOW), 2, 0xFFFFFFFFu);
    if (!guest_call(ctx, PSO3_BattlePrep_CheckTeamBalanceThunk)) guest_call(ctx, FN6_ENTRY_ON, g_u32(ctx, menu + BPM_MAIN_WINDOW), 3);   /* CheckTeamBalanceThunk */
    else guest_call(ctx, FN6_ENTRY_OFF, g_u32(ctx, menu + BPM_MAIN_WINDOW), 3, 0xFFFFFFFFu);
    if (guest_call(ctx, PSO3_Global_Get4080Bit0)) guest_call(ctx, FN6_ENTRY_OFF, g_u32(ctx, menu + BPM_MAIN_WINDOW), 1, 0xFFFFFFFFu);
    else guest_call(ctx, FN6_ENTRY_ON, g_u32(ctx, menu + BPM_MAIN_WINDOW), 1);
    /* the remote side gets a read-only window */
    if (guest_call(ctx, PSO3_Battle_IsCardBattleRemoteSide)) guest_call(ctx, PSO3_TWindowBase_SetFlag40, g_u32(ctx, menu + BPM_MAIN_WINDOW));   /* RemoteSide, SetFlag40 */
}

/* ===================================================================================== */
/* Figure effects                                                                         */
/* ===================================================================================== */

/* PSO3_TCFigureEffectRBoss_Update (802CE648, 87 instructions). r3 counting effect.
 * After its start delay (+0x2C) step the shown value +0x1C by +0x28 towards +0x20, playing the
 * keyed SE +0x3C when the next step (20/18 frame windows in r13-0x3FFC/-0x3FF4) still moves; it
 * deletes itself (releasing its r13-0x4000 slot) once the value passes +0x24 or drops below 0. */
void port_TCFigureEffectRBoss_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    /* count the start delay down, then step the value towards the target */
    const u32 delay = g_u32(ctx, self + RBOSS_DELAY);
    if (delay) g_w32(ctx, self + RBOSS_DELAY, delay - 1);
    else if (g_s32(ctx, self + RBOSS_TARGET) > g_s32(ctx, self + RBOSS_VALUE))
        g_w32(ctx, self + RBOSS_VALUE, g_u32(ctx, self + RBOSS_VALUE) + g_u32(ctx, self + RBOSS_STEP));
    /* first use: default SE windows of 20 and 18 frames */
    if (g_s8(ctx, G_RBOSS_SE_DELAY_WINDOW_INIT) == 0) { g_w32(ctx, G_RBOSS_SE_DELAY_WINDOW, 0x14); g_w8(ctx, G_RBOSS_SE_DELAY_WINDOW_INIT, 1); }
    if (g_s8(ctx, G_RBOSS_SE_LOOKAHEAD_STEPS_INIT) == 0) { g_w32(ctx, G_RBOSS_SE_LOOKAHEAD_STEPS, 0x12); g_w8(ctx, G_RBOSS_SE_LOOKAHEAD_STEPS_INIT, 1); }
    /* play the keyed SE while the next step still moves */
    if (g_s32(ctx, self + RBOSS_DELAY) < g_s32(ctx, G_RBOSS_SE_DELAY_WINDOW)) {
        const s32 step = g_s32(ctx, self + RBOSS_STEP);
        const s32 ahead = (s32)(g_u32(ctx, self + RBOSS_VALUE) + (u32)step * g_u32(ctx, G_RBOSS_SE_LOOKAHEAD_STEPS));
        const int moving = step > 0 ? g_s32(ctx, self + RBOSS_TARGET) > ahead : ahead > 0;
        if (moving) guest_call(ctx, PSO3_SE_PlayKeyed_80130424, g_u32(ctx, self + RBOSS_SE_KEY), self, 0, 0, 0);
    }
    /* delete itself once the value passes its limit or drops below 0 */
    const s32 limit = g_s32(ctx, self + RBOSS_LIMIT), value = g_s32(ctx, self + RBOSS_VALUE);
    ctx->gpr[3] = (u32)limit;
    if ((limit > 0 && limit <= value) || value < 0) {
        if (g_u32(ctx, self + RBOSS_SLOT_HELD)) {
            g_w32(ctx, G_SD_RBOSS_COUNT, g_u32(ctx, G_SD_RBOSS_COUNT) - 1);
            g_w32(ctx, self + RBOSS_SLOT_HELD, 0);
        }
        guest_call(ctx, FN6_MARK_DELETE, self);
    }
}

/* ===================================================================================== */
/* Turn messages, menu construction and layouts                                           */
/* ===================================================================================== */

/* PSO3_Battle_SendMsg1E (80241B70, 90 instructions). r3 battle, r4 received ready message.
 * When the local side controls the battle: acknowledge (event 1E phase 1), validate (battle mode
 * 1/2, player 0..3), mark the player ready (+0xE10, player +0x248 bit0, publish its state) and
 * advance the turn once every present player is ready; then send phase 2 with the result. */
void port_Battle_SendMsg1E(CPUState* ctx) {
    const u32 battle = ctx->gpr[3], message = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x40);
    if (guest_call(ctx, PSO3_Battle_CanLocalControl, battle, message)) {
        s32 error = 0;
        guest_call(ctx, PSO3_ByteSwap16At2And16Alt56, message);
        /* validate the battle mode (1/2) and the player (0..3) */
        const s32 mode = g_s8(ctx, battle + BATTLE_MODE);
        if (mode != 2 && mode != 1) error = -0x5D;
        const s32 player = g_s16(ctx, message + BMSG_PLAYER);
        if (player < 0 || player >= 4) error = -0x78;
        /* acknowledge: event 1E phase 1 */
        const u32 ack = sp + 0x18, reply = sp + 8;
        guest_call(ctx, FN6_MSG1E_INIT, ack);
        u32 id = g_u32(ctx, message + BMSG_ID);
        g_w32(ctx, ack + BMSG_ID, id);
        g_w8(ctx, ack + BMSG_PHASE, 1);
        guest_call(ctx, FN6_MSG_SWAP, ack, id);
        guest_call(ctx, FN6_SEND_EVENT, battle, ack);
        /* mark the player ready and advance the turn once every present player is ready */
        if (error == 0) {
            const u32 slot = battle + (u32)player * 4;
            if (g_u32(ctx, slot + SERVER_SESSIONS)) {
                g_w32(ctx, slot + BATTLE_READY, 1);
                const u32 p = g_u32(ctx, slot + SERVER_SESSIONS);
                g_w32(ctx, p + SESSION_STATE_FLAGS, g_u32(ctx, p + SESSION_STATE_FLAGS) | 1);
                guest_call(ctx, PSO3_Player_PublishState_8023BD98, g_u32(ctx, slot + SERVER_SESSIONS), 0, slot);
                u32 all = 1, i = 0;
                for (; i < 4; i++)
                    if (g_u32(ctx, battle + SERVER_SESSIONS + i * 4) && g_s32(ctx, battle + BATTLE_READY + i * 4) == 0) { all = 0; break; }
                if (all) guest_call(ctx, PSO3_Battle_AdvanceTurnAndBroadcast, battle, battle + 12, 1);   /* AdvanceTurnAndBroadcast */
            } else error = -0x72;
        }
        /* reply: event 1E phase 2 with the result */
        guest_call(ctx, FN6_MSG1E_INIT, reply);
        id = g_u32(ctx, message + BMSG_ID);
        g_w32(ctx, reply + BMSG_ID, id);
        g_w8(ctx, reply + BMSG_PHASE, 2);
        g_w8(ctx, reply + BMSG_RESULT, (u32)error);
        guest_call(ctx, FN6_MSG_SWAP, reply, id);
        guest_call(ctx, FN6_SEND_EVENT, battle, reply);
    }
    port_frame_leave(ctx, 0x40);
}

/* TCCMenuSeqBase fields (named in readability round 3). */
enum {
    MENUSEQ_PREV_STATE = 0x38,   /* s32 previous menu state (-1 at start) */
};

/* PSO3_TCCMenuSeqBase_ConstructWithWheel (8028F66C, 92 instructions). r3 menu, r4 parent.
 * TCCMenuSeqBase with 5 wheel entries and the card-entry state cleared; the owner seat (+0xD4)
 * is r13-0x5BAC in card battles, the player count (+0x94) 1 there or the global 7A98 value;
 * outside battle state 0x4404 the card wheel is reset and ranked. Returns self. */
void port_TCCMenuSeqBase_ConstructWithWheel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TCCMenuSeqBase_Ctor, self, ctx->gpr[4], 5);
    g_w32(ctx, self + OBJ6_VTABLE, G_CARDENTRYMENU_VTABLE);
    /* clear the state words (the 0 entry stands for the -1 word at +0xAC) */
    static const u16 cleared[] = {
        CARDENTRY_READY, CARDENTRY_FLAGS, BATTLEPREP_SOURCE, 0, CARDENTRY_DECK_CHOICE, H116_MENU_SLOT_B4, CARDENTRY_SEAT,
        CARDENTRY_WAIT_FRAMES, CARDENTRY_FRAMES };
    for (unsigned i = 0; i < sizeof cleared / sizeof cleared[0]; i++) {
        if (cleared[i]) g_w32(ctx, self + cleared[i], 0);
        else g_w32(ctx, self + 0xAC, 0xFFFFFFFFu);
    }
    g_w32(ctx, G_CARDENTRY_STATE_FRAMES, 0);
    g_w32(ctx, SMALL_DATA(-0x4258), 0);
    /* clear the remaining members */
    static const u16 more[] = {
        CARDENTRY_PREVIEW, RULEMENU_ENTRY_COUNT, 0x98, CARDENTRY_CURSOR, 0xAD4, 0xA0, 0xA4, 0x9C, 0x60, 0x64, 0x68,
        CARDENTRY_DECK_LIST, BATTLEPREP_PADMENU, 0x6C, CARDENTRY_FOLDER_WINDOW, 0x7C,
        0x68, CARDENTRY_RULE_SUBMENU, 0x88, CARDENTRY_WARN_SCROLLER, 0x90, CARDENTRY_CARD_MAP, 0x150 };
    for (unsigned i = 0; i < sizeof more / sizeof more[0]; i++) g_w32(ctx, self + more[i], 0);
    for (u32 i = 0; i < 4; i++) g_w32(ctx, self + CARDENTRY_SEAT_LIST + i * 4, 0xFFFFFFFFu);
    g_w32(ctx, self + CARDENTRY_STATE, 1);
    g_w32(ctx, self + MENUSEQ_PREV_STATE, 0);
    /* clear the entry tables */
    guest_call(ctx, SDK_memset, self + BATTLEPREP_SLOT_STATES, 0, 0x10);
    guest_call(ctx, SDK_memset, self + 0xE0, 0, 0x6C);
    guest_call(ctx, SDK_memset, self + RULEMENU_ROW_ID, 0, 0x960);
    /* owner seat (card battles only) and player count */
    const u32 mask = guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) ? 0xFFFFFFFFu : 0;
    g_w32(ctx, self + CARDENTRY_OWNER_SEAT, g_u32(ctx, G_HUD_SEAT_OTHER) & mask);
    ctx->gpr[3] = mask;
    u32 players;
    if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C)) players = 1;
    else players = guest_call(ctx, PSO3_GetGlobal7A98);
    g_w32(ctx, self + CARDENTRY_PLAYERS, players);
    /* outside battle state 0x4404 reset and rank the card wheel */
    if (!guest_call(ctx, PSO3_Battle_IsFlag4404Set)) guest_call(ctx, PSO3_CardWheel_ResetAndRank, self);   /* 4404, CardWheel_ResetAndRank */
    ctx->gpr[3] = self;
}

/* PSO3_TAdPlyStatusGC_UpdateLayoutB (802DC704, 94 instructions). r3 status layout, r4 player.
 * Format the player's status strings (+0x190 lines, +0x1C0 class byte) and put the three lines
 * and the class icon text into the layout (+0x6C, element ids 0xBA/0xB9/0xB8/0xAC in mode 1,
 * 0x4E/0x4F/0x50/0x42 in mode 2; classes 0..9 from the 0x80423AE8 table). */
void port_TAdPlyStatusGC_UpdateLayoutB(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TAdPlyStatusGC_FormatStatusStringsFor, ctx->gpr[4], self + PLYSTAT_LINES, self + PLYSTAT_CLASS);   /* FormatStatusStringsFor */
    /* modes 1 and 2 use different layout element ids */
    const s32 mode = g_s32(ctx, self + PLYSTAT_MODE);
    if (mode != 1 && mode != 2) return;
    static const u8 ids[2][4] = { { 0xBA, 0xB9, 0xB8, 0xAC }, { 0x4E, 0x4F, 0x50, 0x42 } };
    const u8* id = ids[mode - 1];
    /* put the three status lines into the layout */
    for (u32 line = 0; line < 3; line++) {
        u32 layout = g_u32(ctx, self + PLYSTAT_LAYOUT);
        if (layout) layout += 0x1C;
        guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, layout, id[line], self + PLYSTAT_LINES + line * 0x10);   /* SetTextWrapped */
    }
    const u32 layout = g_u32(ctx, self + PLYSTAT_LAYOUT);
    if (!layout) return;
    /* class icon text from the class table (classes 0..9) */
    const u32 cls = g_u8(ctx, self + PLYSTAT_CLASS);
    ctx->gpr[3] = cls;
    if ((s8)cls < 0 || (s8)cls >= 10) return;
    guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, layout + 0x1C, id[3], g_u32(ctx, PLYSTAT_CLASS_TABLE + (u32)(s8)cls * 4));   /* SetTextByIndex */
}

/* PSO3_TCFigureCreature_CreateWithMotion (802CF75C, 97 instructions). r3 effect, r4 parent,
 * r5 definition (+4 camera arg, +8 motion index or -1, +0xC value). Becomes the r13-0x4004
 * screen effect: requests camera mode 5, plays its sub-scene hook, resets the camera target
 * vector and, for a motion, creates the 0x100 figure motion with the creature bank's motion and
 * texture list. Clears its 16-slot tables and counts itself in r13-0x4008. Returns self. */
void port_TCFigureCreature_CreateWithMotion(CPUState* ctx) {
    const u32 self = ctx->gpr[3], def = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x30);
    guest_call(ctx, FN6_TOBJECT_CTOR, self);
    g_w32(ctx, self + OBJ6_VTABLE, G_VT_TSCREENFLASHEFFECT);
    /* become the screen effect and remember the definition */
    const double near_ = g_f32(ctx, G_POOL_F32_0_0), far_ = g_f32(ctx, G_POOL_F32_1_0);
    set_fpr(ctx, 1, near_);
    set_fpr(ctx, 0, far_);
    g_w32(ctx, self + FLASH_FRAME, g_u32(ctx, def + 0x0C));
    g_w32(ctx, self + FLASH_SCRIPT, def);
    g_w32(ctx, G_GAME_MOTION_CLIP, self);
    g_w32(ctx, self + FLASH_ENDED, 0);
    /* request camera mode 5 with the definition argument */
    const u32 arg = g_u32(ctx, def + 4);
    g_w8(ctx, sp + 0x14, 1);
    g_w8(ctx, sp + 0x15, arg);
    g_w16(ctx, sp + 0x16, 0);
    write_f32(ctx, sp + 0x18, near_);
    write_f32(ctx, sp + 0x1C, far_);
    guest_call(ctx, PSO3_TCameraCtrl_RequestMode, 5, arg, 0);
    guest_call(ctx, PSO3_Scene_GetCurrentSub_Thunk10, sp + 0x14, 0x3555);
    /* reset the camera target vector */
    const u32 w0 = g_u32(ctx, G_CAMERA_TARGET_RESET_VEC3), w1 = g_u32(ctx, 0x804226D0u), w2 = g_u32(ctx, 0x804226D4u);
    g_w32(ctx, sp + 8, w0); g_w32(ctx, sp + 0x0C, w1); g_w32(ctx, sp + 0x10, w2);
    guest_call(ctx, PSO3_Vec3_Copy_ThunkU, 0x804812C8u, 0x804812C8u, sp + 8, w1, w0);
    /* a motion index creates the 0x100 figure motion from the creature bank */
    if (g_s32(ctx, def + 8) >= 0) {
        u32 motion = guest_call(ctx, FN6_HEAP_ALLOC, 0x100);
        if (motion) motion = guest_call(ctx, PSO3_TCFigureMotion_Ctor, motion, 0);
        g_w32(ctx, self + FLASH_CHILD, motion);
        const u32 bank = g_u32(ctx, G_GLOBAL_BUFFERS8C_MODEL2), index = g_u32(ctx, def + 8);
        const u32 texlist = g_u32(ctx, g_u32(ctx, bank + BINMODEL_TEXTURES) + index * 16 + 8);
        const u32 motions = g_u32(ctx, bank + BINMODEL_MOTIONS) + index * 8;
        guest_call(ctx, PSO3_TCFigureCreatureBase_SetMotionAndTexlist, g_u32(ctx, self + FLASH_CHILD), 0x804812B8u, motions, 0, texlist, 0, index);   /* SetMotionAndTexlist */
    } else g_w32(ctx, self + FLASH_CHILD, 0);
    g_w32(ctx, self + FLASH_VALUE, 0);
    g_w32(ctx, self + FLASH_ENABLED, 0);
    /* clear the 16-slot tables */
    for (u32 i = 0; i < 16; i++) {
        g_w32(ctx, self + FLASH_IDS + i * 4, 0xFFFFFFFFu);
        g_w32(ctx, self + FLASH_PREV_IDS + i * 4, 0xFFFFFFFFu);
        g_w32(ctx, self + FLASH_FX + i * 4, 0);
    }
    g_w32(ctx, self + FLASH_END_TIMER, 0);
    /* count this flash */
    g_w32(ctx, G_SCREEN_FLASH_ACTIVE_COUNT, g_u32(ctx, G_SCREEN_FLASH_ACTIVE_COUNT) + 1);
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x30);
}

/* PSO3_TCardEntryMenu_StateInit (8028F264, 100 instructions). r3 card-entry menu.
 * In battle state 0x4404 (rule text 0x37 on entry) load the downloaded card map data (+0xACC,
 * 0x5A4C bytes) and move it to the deck editor; otherwise spawn the CPU opponents of the deck
 * editor's map (no editor: send FF). Then create the deck character image (+0x64, hidden), the
 * non-select warning scroller (+0x8C) and go to state 2. */
void port_TCardEntryMenu_StateInit(CPUState* ctx) {
    const u32 menu = ctx->gpr[3];
    /* battle state 0x4404: show rule text 0x37 on entry */
    if (guest_call(ctx, FN6_STATE_CHANGED, menu) && guest_call(ctx, PSO3_Battle_IsFlag4404Set)) {
        const u32 text = guest_call(ctx, PSO3_RuleText_Get, 0x37);
        guest_call(ctx, PSO3_TWindow_AddLineViaThunk2, G_CARDENTRY_INIT_LINE_POS, text, 0);
    }
    if (guest_call(ctx, PSO3_Battle_IsFlag4404Set)) {
        /* battle state 0x4404: load the downloaded card map data and move it to the deck editor */
        const u32 data = guest_call(ctx, PSO3_Global_GetLoadedStruct35b0);
        if (!data) return;
        if (!g_u32(ctx, menu + CARDENTRY_CARD_MAP)) {
            guest_call(ctx, PSO3_RuleMenu_ResetTable, menu, data);
            u32 map = guest_call(ctx, FN6_HEAP_ALLOC, 0x5A4C);
            if (map) map = guest_call(ctx, PSO3_TCardMapData_Ctor, map, menu);
            g_w32(ctx, menu + CARDENTRY_CARD_MAP, map);
            const u32 now = g_u32(ctx, menu + CARDENTRY_CARD_MAP);
            ctx->gpr[3] = now;
            if (now) guest_call(ctx, PSO3_Packet_Init_Thunk7, now, g_u32(ctx, data + 0x1BC), 1);
        }
        const u32 map = g_u32(ctx, menu + CARDENTRY_CARD_MAP);
        ctx->gpr[3] = map;
        if (!map || !guest_call(ctx, PSO3_TCDeckEdit_Get5A44, map)) return;
        const u32 editor = guest_call(ctx, PSO3_GetGlobal4150);
        if (editor) guest_call(ctx, PSO3_TCardMapData_ReleaseAndMove, editor, g_u32(ctx, menu + CARDENTRY_CARD_MAP));   /* ReleaseAndMove */
        guest_call(ctx, PSO3_Global_Set41f4Bit1);
        guest_call(ctx, PSO3_UI_CloseWindow4194);
    } else {
        /* otherwise spawn the CPU opponents of the deck editor map */
        const u32 editor = guest_call(ctx, PSO3_GetGlobal4150);
        if (!editor) { guest_call(ctx, PSO3_TCCEntryCounter_SendLocalPlayerFF); return; }            /* SendLocalPlayerFF */
        if (!guest_call(ctx, PSO3_TCDeckEdit_Get5A44, editor)) return;
        guest_call(ctx, PSO3_Map_SpawnCpuOpponents, editor);
    }
    /* deck character image (hidden) */
    u32 image = guest_call(ctx, FN6_HEAP_ALLOC, 0x50);
    if (image) {
        set_fpr(ctx, 1, g_f32(ctx, G_CARDENTRY_VEC2_171_160));
        set_fpr(ctx, 2, g_f32(ctx, G_CARDENTRY_FLOAT_160));
        image = guest_call(ctx, PSO3_TCCAeObjDeckCharaImage_Ctor, image, menu, G_CARDENTRY_VEC2_171_160);   /* TCCAeObjDeckCharaImage_Ctor */
    }
    g_w32(ctx, menu + CARDENTRY_IMAGE, image);
    const u32 shown = g_u32(ctx, menu + CARDENTRY_IMAGE);
    if (shown) guest_call(ctx, PSO3_UIObj_HideAndSnapPos, shown);
    /* non-select warning scroller, then state 2 */
    u32 warn = guest_call(ctx, FN6_HEAP_ALLOC, 0x20);
    if (warn) warn = guest_call(ctx, PSO3_TDeckNonselWarnMsgScrollWin_Ctor, warn, menu);            /* TDeckNonselWarnMsgScrollWin_Ctor */
    g_w32(ctx, menu + CARDENTRY_WARN_SCROLLER, warn);
    guest_call(ctx, FN6_SET_STATE, menu, 2);
}

/* BattlePrep fields (named in readability round 3). */
enum {
    ENTRY_BACKUP_RECORDS = 0x440,   /* backup copy of the four 0x110-byte entry records */
    ENTRY_SLOT_TABLE = 0x880,   /* slot table rebuilt by BattleEntry_BuildSlotTable */
};

/* PSO3_DeckSlotWidget_BuildWithRuleText (8028B06C, 104 instructions). r3 widget, r4 parent,
 * r5/r6 layout arguments. A 4-column string layout with the two deck slot rows (rule texts 0x0D,
 * 0x0E), the separator, the "start" (0x27) and "back" (0x26) rows; then refresh the startable
 * state, back up the four 0x110-byte entry records (0x804F19E0 -> +0x440) and rebuild the slot
 * table. Returns self. */
void port_DeckSlotWidget_BuildWithRuleText(CPUState* ctx) {
    const u32 self = ctx->gpr[3], a = ctx->gpr[5], b = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x90), entries = BATTLE_ENTRY_RECORDS;
    /* 4-column string layout */
    guest_call(ctx, PSO3_TWindowMenuStringLayout_Ctor, self, ctx->gpr[4], 4, a, b, 0x804F0000u);   /* TWindowMenuStringLayout_Ctor */
    g_w32(ctx, self + OBJ6_VTABLE, G_PLAYER_UPDATER_VTABLE);
    const u32 title = guest_call(ctx, PSO3_RuleText_Get, 0x2E, G_CARDRULER_HI);
    clear_cr1eq106(ctx);
    guest_call(ctx, FN6_SPRINTF, sp + 0x10, G_STR_PCT_50S, title);
    /* the two deck slot rows (rule texts 0x0D, 0x0E) */
    static const u8 rows[2][3] = { { 0x0D, 0, 1 }, { 0x0E, 2, 3 } };
    for (unsigned r = 0; r < 2; r++) {
        const u32 blank = g_u32(ctx, G_DECKSLOT_BLANK_TEXT);
        const u32 text = guest_call(ctx, PSO3_RuleText_Get, rows[r][0]);
        g_w32(ctx, sp + 8, 0);                                            /* 9th argument: flags 0 */
        guest_call(ctx, PSO3_Auction_BuildSlotText, self, g_u32(ctx, G_DECKSLOT_BLANK_TEXT), text, blank, blank, 0xFFFFFFFFu, 0xFFFFFFFFu,
                   r == 0 ? 0 : 3);                                       /* PSO3_Auction_BuildSlotText */
        guest_call(ctx, PSO3_DeckSlotWidget_Setup, self, rows[r][1]);
        guest_call(ctx, PSO3_DeckSlotWidget_Setup, self, rows[r][2]);
    }
    /* separator, "start" (0x27) and "back" (0x26) rows */
    guest_call(ctx, PSO3_AuctionSlot_SetTextAndFlag, self, g_u32(ctx, G_DECKSLOT_BLANK_TEXT), 6, 0);   /* AuctionSlot_SetTextAndFlag */
    guest_call(ctx, PSO3_AuctionSlot_SetTextFromEntry, self, guest_call(ctx, PSO3_RuleText_Get, 0x27), 7, 0xFF80C0FFu);   /* SetTextFromEntry */
    guest_call(ctx, PSO3_AuctionSlot_SetTextFromEntry, self, guest_call(ctx, PSO3_RuleText_Get, 0x26), 8, 0xFFFF8080u);
    /* refresh the startable state, back up the four entry records, rebuild the slot table */
    guest_call(ctx, PSO3_BattlePrep_CheckStartableThunk, self);
    for (u32 i = 0; i < 4; i++) guest_call(ctx, SDK_memmove, entries + ENTRY_BACKUP_RECORDS + i * 0x110, entries + i * 0x110, 0x110);
    guest_call(ctx, PSO3_BattleEntry_BuildSlotTable, entries + ENTRY_SLOT_TABLE);
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x90);
}

/* ===================================================================================== */
/* Battle figures and title side select                                                   */
/* ===================================================================================== */



/* ===================================================================================== */
/* Card-entry menu states                                                                 */
/* ===================================================================================== */

#define FN6_CURSOR_ECHO   PSO3_TCCMenuSeqBase_SendCursorEcho   /* PSO3_TCCMenuSeqBase_SendCursorEcho(menu, kind, value) */
#define FN6_LOCAL_BATTLE  PSO3_Battle_IsCardBattleAndLocal5BAC
#define FN6_REMOTE_BATTLE PSO3_Battle_IsCardBattleRemoteSide
#define FN6_PREV_STATE    PSO3_TCardEntryMenu_ReturnToPrevState   /* PSO3_TCardEntryMenu_ReturnToPrevState(menu) */
#define FN6_CURRENT_ENTRY PSO3_Window_GetCurrentEntry   /* PSO3_Window_GetCurrentEntry(window) */


/* PSO3_TCardEntryMenu_UpdateStates (8028F3F4, 114 instructions). r3 card-entry menu.
 * Run the handler for state +0x34 (20-entry jump table 0x8047F044; state 11 waits +0x154 frames
 * against r2-0x3B6C before returning, state 19 requests closing and skips the rest). Count frames
 * (+0x158, r13-0x4250); in battle state 0x4404 refresh the start button and let the CPU deck
 * submit itself outside states 0x0B/0x0E/0x11/0x13. */
void port_TCardEntryMenu_UpdateStates(CPUState* ctx) {
    static const u32 handlers[20] = {
        0, PSO3_TCardEntryMenu_StateInit, PSO3_TCardEntryMenu_StateShowServerMessage, PSO3_TCardEntryMenu_StateMainMenu, PSO3_TCardEntryMenu_StateSelectSource, PSO3_TCardEntryMenu_StateSelectCharaFolder, PSO3_TCardEntryMenu_StateSelectDeck, PSO3_TCardEntryMenu_StateSelectDeckList,
        PSO3_TCardEntryMenu_StateDeckPreview, PSO3_TCardEntryMenu_StateSelectPadSlot, PSO3_TCardEntryMenu_StateConfirmLeave, 0, PSO3_TCardEntryMenu_StateEntryMenu, PSO3_TCardEntryMenu_StateRuleView, PSO3_TCardEntryMenu_StateWaitStart, PSO3_TCardEntryMenu_StateConfirmCancelEntry,
        PSO3_TCardEntryMenu_StateWaitAck, PSO3_TCardEntryMenu_EnterReadyState, PSO3_TCardEntryMenu_StateWaitOthers, 0 };
    const u32 menu = ctx->gpr[3], state = g_u32(ctx, menu + CARDENTRY_STATE);
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* run the handler of the current state; state 11 only waits, state 19 requests closing */
    if (state <= 0x13) {
        if (handlers[state]) guest_call(ctx, handlers[state], menu, CARDENTRY_STATE_TABLE);
        else if (state == 11) {
            const u32 waited = g_u32(ctx, menu + CARDENTRY_WAIT_FRAMES);
            const double bias = read_f64(ctx, G_CARDENTRY_INT_TO_DOUBLE_BIAS);
            ctx->gpr[4] = 0x80420000u;
            ctx->gpr[5] = waited + 1;
            set_fpr_ps0(ctx, 2, bias);
            set_fpr(ctx, 0, g_f32(ctx, ENTRY_WAIT_LIMIT));
            set_fpr(ctx, 1, round_to_single(magic106(ctx, sp + 8, waited ^ 0x80000000u) - bias));
            g_w32(ctx, menu + CARDENTRY_WAIT_FRAMES, waited + 1);
            if (ctx->fpr[1] > ctx->fpr[0]) {
                guest_call(ctx, FN6_PREV_STATE, menu);
                g_w32(ctx, menu + CARDENTRY_WAIT_FRAMES, 0);
            }
        } else if (state == 0x13) {
            guest_call(ctx, PSO3_TCCMenuSeqBase_RequestClose, menu, CARDENTRY_STATE_TABLE);
            port_frame_leave(ctx, 0x20);
            return;
        } else ctx->gpr[4] = CARDENTRY_STATE_TABLE;
    }
    /* count frames */
    g_w32(ctx, menu + CARDENTRY_FRAMES, g_u32(ctx, menu + CARDENTRY_FRAMES) + 1);
    const u32 frames = g_u32(ctx, G_CARDENTRY_STATE_FRAMES);
    g_w32(ctx, G_CARDENTRY_STATE_FRAMES, frames + 1);
    /* battle state 0x4404: refresh the start button, let the CPU deck submit itself */
    if (guest_call(ctx, PSO3_Battle_IsFlag4404Set, frames)) {
        #define FN6_STATE_IS PSO3_Field34_Equals   /* PSO3_Field34_Equals(menu, state) */
        if (!guest_call(ctx, FN6_STATE_IS, menu, 1)) guest_call(ctx, PSO3_TCardEntryMenu_UpdateStartButton, menu);   /* UpdateStartButton */
        if (guest_call(ctx, PSO3_Global_Get20OrNull) &&
            !guest_call(ctx, FN6_STATE_IS, menu, 0x0E) && !guest_call(ctx, FN6_STATE_IS, menu, 0x0B) &&
            !guest_call(ctx, FN6_STATE_IS, menu, 0x11) && !guest_call(ctx, FN6_STATE_IS, menu, 0x13))
            guest_call(ctx, PSO3_TCardEntryMenu_AutoSubmitCpuDeck, menu);                           /* AutoSubmitCpuDeck */
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TCardEntryMenu_StateSelectDeckList (8028E644, 122 instructions). r3 card-entry menu.
 * On entry open the deck list (no decks: close it and go back to state 4) and reset the
 * character image. Track the cursor, refreshing the rule-violation window when it moves; select
 * sends the deck selection and closes the image/violation window, cancel goes to state 5. */
void port_TCardEntryMenu_StateSelectDeckList(CPUState* ctx) {
    const u32 menu = ctx->gpr[3];
    #define DECKLIST_LAST SMALL_DATA(-0x4244)
    /* first use: reset the remembered cursor */
    if (g_s8(ctx, G_CARDENTRY_DECKLIST_INIT) == 0) { g_w32(ctx, DECKLIST_LAST, 0xFFFFFFFFu); g_w8(ctx, G_CARDENTRY_DECKLIST_INIT, 1); }
    /* on entry: open the deck list (none: close it, back to state 4) and reset the character image */
    if (guest_call(ctx, FN6_STATE_CHANGED, menu)) {
        g_w32(ctx, DECKLIST_LAST, 0xFFFFFFFFu);
        const u32 old = g_u32(ctx, menu + BATTLEPREP_PADMENU);
        if (old) { guest_call(ctx, FN6_WINDOW_CLOSE, old); g_w32(ctx, menu + BATTLEPREP_PADMENU, 0); }
        if (!guest_call(ctx, PSO3_TWindow_RuleText_Open, menu)) {
            const u32 list = g_u32(ctx, menu + CARDENTRY_DECK_LIST);
            if (list) { guest_call(ctx, FN6_WINDOW_CLOSE, list); g_w32(ctx, menu + CARDENTRY_DECK_LIST, 0); }
            guest_call(ctx, FN6_SET_STATE, menu, 4);
            return;
        }
        const u32 image = g_u32(ctx, menu + CARDENTRY_IMAGE);
        if (image) {
            guest_call(ctx, PSO3_TAdDrawLineTask_ClearFlag10_Thunk2, image);                          /* ClearFlag10_Thunk2 */
            guest_call(ctx, PSO3_Object_CopyVec2To40, g_u32(ctx, menu + CARDENTRY_IMAGE), G_CARDENTRY_VEC2_396_160);
        }
    }
    const u32 list = g_u32(ctx, menu + CARDENTRY_DECK_LIST);
    ctx->gpr[3] = list;
    if (!list) return;
    /* track the cursor and refresh the rule-violation window when it moves */
    const u32 entry = guest_call(ctx, FN6_CURRENT_ENTRY, list);
    if (guest_call(ctx, FN6_STATE_CHANGED, menu) || g_u32(ctx, DECKLIST_LAST) != entry) {
        if (g_u32(ctx, menu + CARDENTRY_WARN_SCROLLER)) {
            const u32 rule = guest_call(ctx, PSO3_Stage_SetRecordField, menu, g_u32(ctx, menu + CARDENTRY_PREVIEW), g_u32(ctx, menu + CARDENTRY_CURSOR), entry);   /* Stage_SetRecordField */
            guest_call(ctx, PSO3_RuleSelect_ShowViolationWindow, g_u32(ctx, menu + CARDENTRY_WARN_SCROLLER), rule, 1, 0);   /* RuleSelect_ShowViolationWindow */
        }
        g_w32(ctx, DECKLIST_LAST, entry);
    }
    /* select: send the deck selection, hide the image, close the violation window */
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag2, g_u32(ctx, menu + CARDENTRY_DECK_LIST))) {
        g_w32(ctx, menu + CARDENTRY_DECK_CHOICE, entry);
        guest_call(ctx, PSO3_TCardEntryMenu_SendDeckSelection, menu, 1, g_u32(ctx, menu + CARDENTRY_SEAT), 0, 0);   /* SendDeckSelection */
        const u32 image = g_u32(ctx, menu + CARDENTRY_IMAGE);
        if (image) guest_call(ctx, PSO3_UIObj_HideAndSnapPos, image);
        const u32 warn = g_u32(ctx, menu + CARDENTRY_WARN_SCROLLER);
        ctx->gpr[3] = warn;
        if (warn) guest_call(ctx, PSO3_Window_BeginCloseViaThunk2, warn);
    /* cancel: close the list and go back to state 5 */
    } else if (guest_call(ctx, PSO3_TWindowBase_GetFlag4, g_u32(ctx, menu + CARDENTRY_DECK_LIST))) {
        const u32 now = g_u32(ctx, menu + CARDENTRY_DECK_LIST);
        if (now) { guest_call(ctx, FN6_WINDOW_CLOSE, now); g_w32(ctx, menu + CARDENTRY_DECK_LIST, 0); }
        const u32 warn = g_u32(ctx, menu + CARDENTRY_WARN_SCROLLER);
        if (warn) guest_call(ctx, PSO3_Window_BeginCloseViaThunk2, warn);
        const u32 image = g_u32(ctx, menu + CARDENTRY_IMAGE);
        if (image) guest_call(ctx, PSO3_Object_CopyVec2To40, image, G_CARDENTRY_VEC2_171_160);
        guest_call(ctx, FN6_SET_STATE, menu, 5);
    }
}

/* TCCMenuSeqBase fields (named in readability round 3). */
enum {
    MENUSEQ_VT_ON_CONTROLLER_EVENT = 0x1C,   /* vtable slot: apply remote controller event to the window (menu, window) */
};

/* PSO3_TCCRuleSelectMenu_StateOptionSelect (8029C7B0, 123 instructions). r3 rule menu.
 * On entry build the option window for rule +0x2E4 (current choice +0x2E8[rule]); none: state
 * 10. In the host menu (+0x384 == 1) echo the cursor locally / follow the remote side. A forced
 * close (+0x3AC bit 3) or cancel goes to state 3; a selection stores the choice and goes to 2. */
void port_TCCRuleSelectMenu_StateOptionSelect(CPUState* ctx) {
    const u32 menu = ctx->gpr[3];
    /* on entry build the option window of the current rule */
    if (guest_call(ctx, FN6_STATE_CHANGED, menu)) {
        const u32 old = g_u32(ctx, menu + RULESEL_OPTION_WINDOW);
        if (old) { guest_call(ctx, FN6_WINDOW_CLOSE, old); g_w32(ctx, menu + RULESEL_OPTION_WINDOW, 0); }
        const u32 rule = g_u32(ctx, menu + RULESEL_RULE);
        g_w32(ctx, menu + RULESEL_OPTION_WINDOW, guest_call(ctx, PSO3_TCCRuleSelectMenu_BuildOptionMenu, menu, rule, g_u32(ctx, menu + RULESEL_CHOICES + rule * 4), 0, 1));   /* BuildOptionMenu */
    }
    if (!g_u32(ctx, menu + RULESEL_OPTION_WINDOW)) { guest_call(ctx, FN6_SET_STATE, menu, 0x0A); return; }
    #define RULE_IS_HOST (g_s32(ctx, menu + RULESEL_OWNER) == 1)
    /* host menu: echo the cursor locally / follow the remote side */
    if (RULE_IS_HOST && guest_call(ctx, FN6_LOCAL_BATTLE)) {
        const u32 entry = guest_call(ctx, FN6_CURRENT_ENTRY, g_u32(ctx, menu + RULESEL_OPTION_WINDOW));
        guest_call(ctx, FN6_CURSOR_ECHO, menu, 0, (u32)(s32)(s16)entry);
    }
    if (RULE_IS_HOST && guest_call(ctx, FN6_REMOTE_BATTLE))
        guest_call(ctx, g_u32(ctx, g_u32(ctx, menu + OBJ6_VTABLE) + MENUSEQ_VT_ON_CONTROLLER_EVENT), menu, g_u32(ctx, menu + RULESEL_OPTION_WINDOW));
    /* forced close or cancel: state 3; selection: store the choice, state 2 */
    if (g_u32(ctx, menu + RULESEL_FLAGS) & 8) {
        if (RULE_IS_HOST && guest_call(ctx, FN6_LOCAL_BATTLE)) guest_call(ctx, FN6_CURSOR_ECHO, menu, 2, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_TWindow_PlaySEIfFlag2, g_u32(ctx, menu + RULESEL_OPTION_WINDOW));
        guest_call(ctx, FN6_SET_STATE, menu, 3);
    } else if (guest_call(ctx, PSO3_TWindowBase_GetFlag2, g_u32(ctx, menu + RULESEL_OPTION_WINDOW))) {   /* GetFlag2 */
        const u32 entry = guest_call(ctx, FN6_CURRENT_ENTRY, g_u32(ctx, menu + RULESEL_OPTION_WINDOW));
        g_w32(ctx, menu + RULESEL_CHOICES + g_u32(ctx, menu + RULESEL_RULE) * 4, entry);
        if (RULE_IS_HOST && guest_call(ctx, FN6_LOCAL_BATTLE))
            guest_call(ctx, FN6_CURSOR_ECHO, menu, 1, (u32)g_s16(ctx, menu + RULESEL_CHOICES + g_u32(ctx, menu + RULESEL_RULE) * 4 + 2));
        guest_call(ctx, FN6_SET_STATE, menu, 2);
    } else if (guest_call(ctx, PSO3_TWindowBase_GetFlag4, g_u32(ctx, menu + RULESEL_OPTION_WINDOW))) {   /* GetFlag4 */
        if (RULE_IS_HOST && guest_call(ctx, FN6_LOCAL_BATTLE)) guest_call(ctx, FN6_CURSOR_ECHO, menu, 2, 0xFFFFFFFFu);
        guest_call(ctx, FN6_SET_STATE, menu, 3);
    }
    #undef RULE_IS_HOST
}

/* ===================================================================================== */
/* Story battle event, figures, stage wheel and technique effects                         */
/* ===================================================================================== */



/* NjNode fields (named in readability round 3). */
enum {
    NJNODE_ROT = 0x14,   /* rotation angles (XYZ) of the node */
    NJNODE_SCALE = 0x20,   /* scale vec3 of the node */
};

/* PSO3_StageComp_AmbientSE_UpdateWheelOcclusion (80234404, 118 instructions). r3 ambient-SE
 * component with an occluder (+0x10). Transform the nine wheel sample points (0x8047ABB4 ->
 * 0x804E3FE0) by the wheel's position, rotation, spin (r13-0x6CE0 frames scaled by r2-0x40C4 and
 * r2-0x40C8) and scale, then mark the occluder (+0x98) when the camera-to-listener segment hits
 * one of them. (The original keeps its constants in f29-f31; the caller's values stay intact.) */
void port_StageComp_AmbientSE_UpdateWheelOcclusion(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0xA0);
    if (g_u32(ctx, self + AMBSE_OCCLUDER)) {
        const u32 src = WHEEL_POINTS_SRC, dst = WHEEL_POINTS_DST;
        const double k29 = g_f32(ctx, WHEEL_ANGLE_UNITS), k30 = g_f32(ctx, WHEEL_SPIN_PER_FRAME), bias = read_f64(ctx, INT_BIAS_WHEEL);
        /* transform each wheel sample point by position, rotation, spin and scale */
        for (u32 i = 0; i < 9; i++) {
            const u32 from = src + i * 16, to = dst + i * 16;
            set_fpr(ctx, 0, g_f32(ctx, from + 0x0C));
            write_f32(ctx, to + 0x0C, ctx->fpr[0]);
            guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
            guest_call(ctx, PSO3_Nj_UnitMatrix_80387358, 0);
            guest_call(ctx, PSO3_Nj_Translate_80388288, G_AMBSE_ZERO_VEC);
            guest_call(ctx, PSO3_Nj_Translate_80388288, g_u32(ctx, G_AMBSE_WHEEL_NODE) + 8);
            guest_call(ctx, PSO3_Nj_RotateXYZ_80388080, g_u32(ctx, G_AMBSE_WHEEL_NODE) + NJNODE_ROT, 0);
            const u32 frames = g_u32(ctx, SMALL_DATA(-0x6CE0));
            set_fpr(ctx, 0, round_to_single(magic106(ctx, sp + 0x38, frames ^ 0x80000000u) - bias));
            set_fpr(ctx, 0, round_to_single(k30 * ctx->fpr[0]));
            set_fpr(ctx, 0, round_to_single(k29 * ctx->fpr[0]));
            const u32 spin = fctiwz_store106(ctx, 0, ctx->fpr[0], sp + 0x40);
            guest_call(ctx, PSO3_Nj_RotateZ_80387920, 0, 0u - spin);
            guest_call(ctx, PSO3_Nj_ScaleV_80388228, g_u32(ctx, G_AMBSE_WHEEL_NODE) + NJNODE_SCALE);
            guest_call(ctx, PSO3_Nj_CalcPointCur_80387F0C, from, to);
            guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        }
        /* camera-to-listener segment */
        guest_call(ctx, PSO3_Vec3_CopyViaThunkV, 0, sp + 0x14, sp + 8);
        set_fpr(ctx, 3, g_f32(ctx, sp + 0x14));
        set_fpr(ctx, 4, g_f32(ctx, sp + 0x18));
        set_fpr(ctx, 5, g_f32(ctx, sp + 0x1C));
        set_fpr(ctx, 2, round_to_single(g_f32(ctx, G_AMBSE_TPL_FLARE_POS) - ctx->fpr[3]));
        set_fpr(ctx, 1, round_to_single(g_f32(ctx, G_AMBIENT_SE_WHEEL_OCCLUSION_REF_A) - ctx->fpr[4]));
        set_fpr(ctx, 0, round_to_single(g_f32(ctx, G_AMBIENT_SE_WHEEL_OCCLUSION_REF_B) - ctx->fpr[5]));
        write_f32(ctx, sp + 0x20, ctx->fpr[3]); write_f32(ctx, sp + 0x24, ctx->fpr[4]); write_f32(ctx, sp + 0x28, ctx->fpr[5]);
        write_f32(ctx, sp + 0x2C, ctx->fpr[2]); write_f32(ctx, sp + 0x30, ctx->fpr[1]); write_f32(ctx, sp + 0x34, ctx->fpr[0]);
        /* mark the occluder when the segment hits one of the points */
        guest_call(ctx, PSO3_Object_Clear98, g_u32(ctx, self + AMBSE_OCCLUDER));
        for (u32 i = 0; i < 9; i++) {
            if (guest_call(ctx, PSO3_Object_TestFieldC, self, sp + 0x20, dst + i * 16)) {
                guest_call(ctx, PSO3_Object_Set98One, g_u32(ctx, self + AMBSE_OCCLUDER));
                break;
            }
        }
    }
    port_frame_leave(ctx, 0xA0);
}


/* ===================================================================================== */
/* Scene start, NPC movement, info panels and save-slot screens                           */
/* ===================================================================================== */


/* The NPC probe used twice by MoveWithWallSlide: goal = position + velocity, probe direction =
 * normalized XZ velocity; extend the goal by r2-0x7F88 along it and test the 0x8FE0 collision. */
static u32 npc_probe106(CPUState* ctx, u32 npc, u32 sp) {
    const u32 goal = sp + 0x20, dir = sp + 0x14;
    /* goal = position + velocity */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, goal, npc + NPC_PROBE_POS);
    guest_call(ctx, PSO3_Nj_Vec3_Add_80386F6C, goal, npc + NPC_VEL);
    /* probe direction = normalized XZ velocity */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, dir, npc + NPC_VEL);
    guest_call(ctx, PSO3_Vec3_NormalizeXZ, dir);
    /* extend the goal along the direction by the reach */
    const double reach = g_f32(ctx, NPC_PROBE_REACH);
    set_fpr(ctx, 4, reach);
    set_fpr(ctx, 3, g_f32(ctx, dir));
    set_fpr(ctx, 2, g_f32(ctx, goal));
    set_fpr(ctx, 1, g_f32(ctx, dir + VEC3_Z));
    set_fpr(ctx, 0, g_f32(ctx, goal + VEC3_Z));
    fmadds_to_fpr(ctx, 2, reach, ctx->fpr[3], ctx->fpr[2]);
    fmadds_to_fpr(ctx, 0, reach, ctx->fpr[1], ctx->fpr[0]);
    write_f32(ctx, goal, ctx->fpr[2]);
    write_f32(ctx, goal + VEC3_Z, ctx->fpr[0]);
    /* test the collision */
    return guest_call(ctx, PSO3_csnVector, npc + NPC_PROBE_POS, goal, 0x8FE0);
}

/* PSO3_TObjNpcBase_MoveWithWallSlide (800169D8, 128 instructions). r3 NPC.
 * Remember the old position; when the step is blocked, slide the velocity (same speed) along the
 * wall tangent (direction chosen by the sign of velocity . tangent against r2-0x7FD4) and retry.
 * An unblocked step moves to the goal if no ledge (0xE0 test r2-0x7F8C above) and a floor exists. */
void port_TObjNpcBase_MoveWithWallSlide(CPUState* ctx) {
    const u32 npc = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x40), goal = sp + 0x20, tangent = sp + 8;
    /* remember the old position and probe the step */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, npc + NPC_OLD_POS, npc + NPC_POS);
    u32 hit = npc_probe106(ctx, npc, sp);
    /* blocked: slide the velocity (same speed) along the wall tangent and probe again */
    if (hit) {
        const u32 face = g_u32(ctx, hit + HIT_FACE);
        set_fpr(ctx, 0, g_f32(ctx, face + FACE_NORMAL_Z));
        write_f32(ctx, tangent, ctx->fpr[0]);
        set_fpr_ps0(ctx, 0, -(double)g_f32(ctx, face + FACE_NORMAL_X));
        write_f32(ctx, tangent + VEC3_Z, ctx->fpr[0]);
        guest_call(ctx, PSO3_Vec3_NormalizeXZ, tangent);
        set_fpr(ctx, 1, g_f32(ctx, npc + NPC_VEL));
        set_fpr(ctx, 0, g_f32(ctx, npc + NPC_VEL_Z));
        set_fpr(ctx, 1, round_to_single(ctx->fpr[1] * ctx->fpr[1]));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[0] * ctx->fpr[0]));
        set_fpr(ctx, 1, round_to_single(ctx->fpr[1] + ctx->fpr[0]));
        guest_call(ctx, PSO3_sqrtf_80015100);                                     /* PSO3_sqrtf -> f1 speed */
        const double speed = ctx->fpr[1];
        set_fpr(ctx, 2, g_f32(ctx, npc + NPC_VEL_Z));
        set_fpr(ctx, 0, g_f32(ctx, tangent + VEC3_Z));
        set_fpr(ctx, 3, g_f32(ctx, npc + NPC_VEL));
        set_fpr(ctx, 2, round_to_single(ctx->fpr[2] * ctx->fpr[0]));
        set_fpr(ctx, 4, g_f32(ctx, tangent));
        set_fpr(ctx, 0, g_f32(ctx, NPC_SLIDE_SIDE_LIMIT));
        fmadds_to_fpr(ctx, 2, ctx->fpr[3], ctx->fpr[4], ctx->fpr[2]);
        if (ctx->fpr[2] > ctx->fpr[0] || ctx->fpr[2] == ctx->fpr[0]) {
            set_fpr(ctx, 0, round_to_single(ctx->fpr[4] * speed));
            write_f32(ctx, npc + NPC_VEL, ctx->fpr[0]);
            set_fpr(ctx, 0, round_to_single(g_f32(ctx, tangent + VEC3_Z) * speed));
            write_f32(ctx, npc + NPC_VEL_Z, ctx->fpr[0]);
        } else {
            set_fpr_ps0(ctx, 0, -ctx->fpr[4]);
            set_fpr(ctx, 0, round_to_single(ctx->fpr[0] * speed));
            write_f32(ctx, npc + NPC_VEL, ctx->fpr[0]);
            set_fpr_ps0(ctx, 0, -(double)g_f32(ctx, tangent + VEC3_Z));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[0] * speed));
            write_f32(ctx, npc + NPC_VEL_Z, ctx->fpr[0]);
        }
        hit = npc_probe106(ctx, npc, sp);
        if (hit) { port_frame_leave(ctx, 0x40); return; }
    }
    /* free step: move to the goal when there is no ledge and a floor exists */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, goal, npc + NPC_PROBE_POS);
    guest_call(ctx, PSO3_Nj_Vec3_Add_80386F6C, goal, npc + NPC_VEL);
    set_fpr(ctx, 1, g_f32(ctx, goal + VEC3_Y));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[1] + g_f32(ctx, NPC_LEDGE_HEIGHT)));
    write_f32(ctx, goal + VEC3_Y, ctx->fpr[0]);
    if (!guest_call(ctx, PSO3_csnVecterUnder, goal, 0xE0) &&
        guest_call(ctx, PSO3_TObjEnemyBase_RaycastFloor, npc, goal, 0))
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, npc + NPC_POS, goal);
    port_frame_leave(ctx, 0x40);
}

/* PSO3_TCCBattlePrepMenu_BuildInfoPanel (8029D478, 128 instructions).
 * Rebuild the two-line info window (r13-0x41F0, title rule text 0x11): line 0 the map (rule text
 * 3 with 0x1B, or the downloaded map name when rules are locked and a map is loaded), line 1 the
 * rule set (5 with 0x19 when default, else 0x1A); read-only, flag 74 bit 7, priority r2-0x3A68.
 * Returns 1, or 0 when the window could not be created. */
void port_TCCBattlePrepMenu_BuildInfoPanel(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x80), line = sp + 8;
    #define PANEL G_PANEL
    #define FN6_RULE_TEXT PSO3_RuleText_Get
    /* drop the old panel and create a new two-line window */
    guest_call(ctx, SDK_memset, line, 0, 0x64);
    const u32 old = g_u32(ctx, PANEL);
    if (old) { guest_call(ctx, FN6_MARK_DELETE, old); g_w32(ctx, PANEL, 0); }
    const u32 title = guest_call(ctx, FN6_RULE_TEXT, 0x11);
    const u32 window = guest_call(ctx, PSO3_TWindowMenu_CreateWithScroll_Thunk, BATTLEPREP_INFO_LAYOUT, 2, title);   /* CreateWithScroll_Thunk */
    g_w32(ctx, PANEL, window);
    if (!window) { ctx->gpr[3] = 0; port_frame_leave(ctx, 0x80); return; }
    /* line 0: the map (rule text, or the downloaded map name when rules are locked) */
    if (!guest_call(ctx, PSO3_Global_Get4080Bit0) || !guest_call(ctx, PSO3_BattleState_Get11C)) {   /* Get4080Bit0, BattleState_Get11C */
        const u32 value = guest_call(ctx, FN6_RULE_TEXT, 0x1B);
        const u32 label = guest_call(ctx, FN6_RULE_TEXT, 3);
        clear_cr1eq106(ctx);
        guest_call(ctx, FN6_SPRINTF, line, FMT_LABEL_VALUE, label, value);
    } else {
        const u32 editor = guest_call(ctx, PSO3_GetGlobal4150);
        if (editor && guest_call(ctx, PSO3_TCDeckEdit_Get5A44, editor)) {
            const u32 label = guest_call(ctx, FN6_RULE_TEXT, 3);
            clear_cr1eq106(ctx);
            guest_call(ctx, FN6_SPRINTF, line, FMT_LABEL_VALUE, label, editor + DECKEDIT_MAP_NAME);
        }
    }
    guest_call(ctx, PSO3_TWindow_AddItem, g_u32(ctx, PANEL), line, 5, 0);
    /* line 1: the rule set (default or custom) */
    const int defaults = guest_call(ctx, PSO3_RuleMenu_CompareDefaultTable) != 0;               /* RuleMenu_CompareDefaultTable */
    const u32 value = guest_call(ctx, FN6_RULE_TEXT, defaults ? 0x19 : 0x1A);
    const u32 label = guest_call(ctx, FN6_RULE_TEXT, 5);
    clear_cr1eq106(ctx);
    guest_call(ctx, FN6_SPRINTF, line, defaults ? G_STR_PCT_S_COLON_CA_PCT_S_EC24 : FMT_LABEL_VALUE, label, value);
    guest_call(ctx, PSO3_TWindow_AddItem, g_u32(ctx, PANEL), line, 5, 1);
    /* read-only, flag 74 bit 7, priority */
    set_fpr(ctx, 1, g_f32(ctx, G_BPREP_INFO_SCROLL_F32));
    guest_call(ctx, PSO3_TWindow_SetScrollTop, g_u32(ctx, PANEL), 0x80420000u);
    guest_call(ctx, PSO3_TWindowBase_SetFlag40, g_u32(ctx, PANEL));                      /* SetFlag40 */
    guest_call(ctx, PSO3_TWindow_SetFlag74Bit7, g_u32(ctx, PANEL));
    set_fpr(ctx, 1, g_f32(ctx, INFOPANEL_PRIORITY));
    guest_call(ctx, PSO3_TWindowBase_SetPriorityAndReinsert, g_u32(ctx, PANEL));                      /* SetPriorityAndReinsert */
    ctx->gpr[3] = 1;
    #undef PANEL
    port_frame_leave(ctx, 0x80);
}

/* close/delete a field object and clear the field (r3 left as the field value when empty) */
static void drop_field106(CPUState* ctx, u32 field, u32 fn) {
    const u32 object = g_u32(ctx, field);
    ctx->gpr[3] = object;
    if (object) { guest_call(ctx, fn, object); g_w32(ctx, field, 0); }
}

/* TAdSinglePlyChrSelectGC fields (named in readability round 3). */
enum {
    CHRSEL_LAST_SLOT = 0x58,   /* s32 slot the info panel shows (-1 = none) */
    CHRSEL_MENU = 0x38,   /* u32 -> slot menu window (closed with Window_Close) */
    CHRSEL_FADE = 0x54,   /* u32 -> fade object (marked for delete) */
};

/* PSO3_TAdSinglePlyChrSelectGC_StateEnter (801A2BC4, 130 instructions). r3 select screen.
 * Reset the entry fields, preview mode 1, refresh the slot info texts, close all sub-windows.
 * B cancels to state 0x0B; once the slot list reaches state 0x0E show "checking" (text 0x16/0),
 * open the memory card, verify the guild card (+0x64) and load the system file; state 1. */
void port_TAdSinglePlyChrSelectGC_StateEnter(CPUState* ctx) {
    const u32 screen = ctx->gpr[3];
    #define FN6_INFO_TEXT PSO3_TAdSinglePlyChrSelect_SetInfoText   /* PSO3_TAdSinglePlyChrSelect_SetInfoText(layout, line, text) */
    /* reset the entry fields, preview mode 1, refresh the slot info texts */
    guest_call(ctx, PSO3_TAdEnterText_ResetFields, g_u32(ctx, screen + CHRSEL_CURSOR));
    guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Preview_SetMode, g_u32(ctx, screen + CHRSEL_STATUS_PANEL), 1);           /* Preview_SetMode */
    u32 layout = g_u32(ctx, screen + CHRSEL_LAYOUT);
    if (layout) guest_call(ctx, PSO3_SaveSlot_GetCharInfoAndLayout, layout);                     /* SaveSlot_GetCharInfoAndLayout */
    for (u32 line = 0; line < 2; line++) {
        layout = g_u32(ctx, screen + CHRSEL_LAYOUT);
        ctx->gpr[3] = layout;
        if (layout) guest_call(ctx, FN6_INFO_TEXT, layout, line, g_u32(ctx, SMALL_DATA(-0x7380)));
    }
    /* close all sub-windows */
    g_w32(ctx, screen + CHRSEL_LAST_SLOT, 0xFFFFFFFFu);
    drop_field106(ctx, screen + CHRSEL_MENU, FN6_WINDOW_CLOSE);
    for (u32 field = 0x44; field <= 0x50; field += 4) drop_field106(ctx, screen + field, PSO3_UIObject_DeleteWrap);   /* UIObject_DeleteWrap */
    drop_field106(ctx, screen + 0x3C, FN6_WINDOW_CLOSE);
    drop_field106(ctx, screen + 0x40, FN6_WINDOW_CLOSE);
    drop_field106(ctx, screen + CHRSEL_FADE, FN6_MARK_DELETE);
    /* B cancels to state 0x0B */
    if (guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_STATE, 2) || guest_call(ctx, PSO3_Pad_IsPressedWithStick, G_PAD_RECORD_COPY, 2)) {   /* B */
        guest_call(ctx, PSO3_SE_Play_80130608, 0x51426u, 0, 0, 0);
        g_w32(ctx, screen + CHRSEL_STATE, 0x0B);
        return;
    }
    /* wait for slot list state 0x0E, then show "checking" and open the memory card */
    if (guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, g_u32(ctx, screen + CHRSEL_SLOT_A)) != 0x0E) return;   /* Parent_GetState */
    if (g_u32(ctx, screen + CHRSEL_LAYOUT))
        guest_call(ctx, FN6_INFO_TEXT, g_u32(ctx, screen + CHRSEL_LAYOUT), 0, guest_call(ctx, FN6_GET_STRING, 0x16, 0));
    layout = g_u32(ctx, screen + CHRSEL_LAYOUT);
    if (layout) guest_call(ctx, FN6_INFO_TEXT, layout, 1, g_u32(ctx, SMALL_DATA(-0x7380)));
    /* verify the guild card, load the system file, go to state 1 */
    guest_call(ctx, PSO3_MemCard_CheckAndOpen);
    g_w32(ctx, screen + CHRSEL_STATE, 1);
    g_w32(ctx, screen + CHRSEL_GUILD_CARD, guest_call(ctx, PSO3_CharFile_VerifyAndCloseGuildCard));              /* CharFile_VerifyAndCloseGuildCard */
    guest_call(ctx, PSO3_MemCard_LoadSystemAndGuildCard);                                         /* MemCard_LoadSystemAndGuildCard */
}


/* the deck-list window's common finish: cursor 0, scroll bounds 0x8041E200/4, layout, flags */
static void rule_list_finish106(CPUState* ctx, u32 menu) {
    guest_call(ctx, PSO3_TWindowMenu_SetCursorClamped, g_u32(ctx, menu + CARDENTRY_DECK_LIST), 0);             /* SetCursorClamped */
    set_fpr(ctx, 1, g_f32(ctx, G_TWINDOW_SCROLL_BOTTOM_POS));
    set_fpr(ctx, 2, g_f32(ctx, G_TWINDOW_SCROLL_BOTTOM_Y));
    guest_call(ctx, PSO3_TWindow_SetScrollBottom, g_u32(ctx, menu + CARDENTRY_DECK_LIST), G_TWINDOW_SCROLL_BOTTOM_POS);
    guest_call(ctx, PSO3_TWindow_LayoutEntriesScroll, g_u32(ctx, menu + CARDENTRY_DECK_LIST));                /* LayoutEntriesScroll */
    guest_call(ctx, PSO3_Object_Set74Bit200, g_u32(ctx, menu + CARDENTRY_DECK_LIST));
    guest_call(ctx, PSO3_Object_Set74Bit1000, g_u32(ctx, menu + CARDENTRY_DECK_LIST));
    g_w32(ctx, menu + CARDENTRY_DECK_CHOICE, 0);
}

/* PSO3_TWindow_RuleText_Open (8028CDA4, 132 instructions). r3 card-entry menu.
 * Reopen the deck list (+0x74) if it exists; otherwise build it for the selected source (+0xC0):
 * no decks gives a single disabled "no deck" entry (+0xAD0 bit0 set), else one entry per deck,
 * disabled when the deck breaks the rules (record result other than 0 / 0x80000). Returns 1, or
 * 0 when the window could not be created. */
void port_TWindow_RuleText_Open(CPUState* ctx) {
    const u32 menu = ctx->gpr[3];
    /* the list exists: just reopen it */
    const u32 window = g_u32(ctx, menu + CARDENTRY_DECK_LIST);
    if (window) {
        guest_call(ctx, PSO3_TWindow_OpenWithSE, window);
        guest_call(ctx, PSO3_TCameraEditor_ClearConfirmFlagAndRefresh, g_u32(ctx, menu + CARDENTRY_DECK_LIST));            /* ClearConfirmFlagAndRefresh */
        guest_call(ctx, PSO3_TWindowMainMenu_Menu_ClearFlag4, g_u32(ctx, menu + CARDENTRY_DECK_LIST));            /* Menu_ClearFlag4 */
        guest_call(ctx, PSO3_Object_Clear74Bits678B, g_u32(ctx, menu + CARDENTRY_DECK_LIST));
        guest_call(ctx, PSO3_Object_Clear74Bits567C, g_u32(ctx, menu + CARDENTRY_DECK_LIST));
        ctx->gpr[3] = 1;
        return;
    }
    /* build the list for the selected source */
    g_w32(ctx, menu + CARDENTRY_FLAGS, g_u32(ctx, menu + CARDENTRY_FLAGS) & ~1u);
    const s32 decks = g_s16(ctx, menu + g_u32(ctx, menu + CARDENTRY_CURSOR) * 0x64 + 0x16E);
    const u32 title = guest_call(ctx, PSO3_RuleText_Get, 0x15);
    /* no decks: one disabled "no deck" entry */
    if (decks <= 0) {
        g_w32(ctx, menu + CARDENTRY_DECK_LIST, guest_call(ctx, PSO3_TWindowMenu_CreateWithScroll_Thunk, G_OPREC_WINDOW_LAYOUT, 1, title));   /* CreateWithScroll_Thunk */
        const u32 none = guest_call(ctx, PSO3_RuleText_Get, 0x8D);
        guest_call(ctx, PSO3_TWindow_AddItemDisabled, g_u32(ctx, menu + CARDENTRY_DECK_LIST), none, 4, 0);
        rule_list_finish106(ctx, menu);
        g_w32(ctx, menu + CARDENTRY_FLAGS, g_u32(ctx, menu + CARDENTRY_FLAGS) | 1);
        ctx->gpr[3] = 1;
        return;
    }
    g_w32(ctx, menu + CARDENTRY_DECK_LIST, guest_call(ctx, PSO3_TWindowMenu_CreateWithScroll_Thunk, G_OPREC_WINDOW_LAYOUT, (u32)decks, title));
    if (!g_u32(ctx, menu + CARDENTRY_DECK_LIST)) { ctx->gpr[3] = 0; return; }
    /* one entry per deck, disabled when the deck breaks the rules */
    for (s32 i = 0; i < decks; i++) {
        const u32 result = guest_call(ctx, PSO3_Stage_SetRecordField, menu, g_u32(ctx, menu + CARDENTRY_PREVIEW), g_u32(ctx, menu + CARDENTRY_CURSOR), (u32)i);   /* Stage_SetRecordField */
        const u32 record = guest_call(ctx, PSO3_Stage_GetRecordPtr, menu, g_u32(ctx, menu + CARDENTRY_PREVIEW), g_u32(ctx, menu + CARDENTRY_CURSOR), (u32)i);   /* Stage_GetRecordPtr */
        const u32 name = guest_call(ctx, PSO3_Text_GetGroup34Safe, g_u32(ctx, record));
        const u32 add = (result == 0 || result == 0x80000u) ? PSO3_TWindow_AddItem : PSO3_TWindow_AddItemDisabled;   /* AddItem / AddItemDisabled */
        guest_call(ctx, add, g_u32(ctx, menu + CARDENTRY_DECK_LIST), name, 4, (u32)i);
    }
    rule_list_finish106(ctx, menu);
    ctx->gpr[3] = 1;
}

/* PSO3_TAdPlyStatusGC_FormatStatusStringsFor (801C1068, 134 instructions). r3 source (0/2 current
 * game, 1 selected save slot), r4 three 16-byte output lines, r5 optional class byte out.
 * Lines: section (or text 0x1E/0 when flagged), class (or 0x1E/0), play time "h:mm" (capped at
 * 9999:59). The play time comes from the game data +0xC; without it the caller's r28 is used, as
 * in the original. Returns sprintf's result (or 0 when the slot is empty). */
void port_TAdPlyStatusGC_FormatStatusStringsFor(CPUState* ctx) {
    const u32 source = ctx->gpr[3], out = ctx->gpr[4], cls = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x70);
    u32 seconds = ctx->gpr[28], record = 0;
    /* clear the three 16-byte output lines */
    for (u32 line = 0; line < 3; line++) guest_call(ctx, SDK_memset, out + line * 0x10, 0, 0x10);
    /* source 1: the selected save slot */
    if ((s32)source == 1) {
        const u32 slot = guest_call(ctx, PSO3_SaveSlot_IsUsed_Thunk, g_u32(ctx, SMALL_DATA(-0x4AC4)));   /* SaveSlot_IsUsed_Thunk */
        if (slot) seconds = g_u32(ctx, slot + PLAYTIME_SECONDS);
        const u32 selector = guest_call(ctx, PSO3_Global_Get4d64);
        if (selector) {
            guest_call(ctx, PSO3_TAdChrSel_GetSlotEntry, selector);                       /* TAdChrSel_GetSlotEntry */
            if (guest_call(ctx, PSO3_SaveSlot_IsUsed_Thunk4, ctx->gpr[3])) {               /* SaveSlot_IsUsed_Thunk4 */
                guest_call(ctx, PSO3_TAdChrSel_GetSlotEntry, selector);
                record = guest_call(ctx, PSO3_SaveSlot_IsUsed_Thunk6, ctx->gpr[3]);        /* SaveSlot_IsUsed_Thunk6 */
            }
        }
        if (!record) { port_frame_leave(ctx, 0x70); return; }
    /* source 0/2: the current game */
    } else if ((s32)source == 0 || (s32)source == 2) {
        const u32 game = guest_call(ctx, PSO3_GetCurrentGameData, 0xFFFF);
        if (game) seconds = g_u32(ctx, game + PLAYTIME_SECONDS);
        record = guest_call(ctx, PSO3_GetCurrentIdentity_8011B56C, 0xFFFF);
    }
    /* copy the identity block, split the play time into hours and minutes */
    for (u32 i = 0; i < 80; i += 4) g_w32(ctx, sp + 8 + i, g_u32(ctx, record + P97_IDENT_APPEARANCE + i));
    const u32 minutes_total = seconds / 60;
    u32 hours = minutes_total / 60, minutes = minutes_total - hours * 60;
    if (hours > 9999) { hours = 9999; minutes = 59; }
    if (minutes > 59) minutes = 59;
    /* format section, class and play time lines */
    const s32 flags = g_s8(ctx, sp + 0x3A);
    const u32 fmt = CONST_POOL(-0x4DFC);
    u32 text = (flags & 2) ? guest_call(ctx, FN6_GET_STRING, 0x1E, 0)
                           : guest_call(ctx, PSO3_Global_GetIndexedPointer, (u32)g_s8(ctx, sp + 0x39));
    clear_cr1eq106(ctx);
    guest_call(ctx, FN6_SPRINTF, out, fmt, text);
    text = (flags & 1) ? guest_call(ctx, FN6_GET_STRING, 0x1E, 0)
                       : guest_call(ctx, PSO3_Table_GetPointer8, (u32)g_s8(ctx, sp + 0x38));
    clear_cr1eq106(ctx);
    guest_call(ctx, FN6_SPRINTF, out + 0x10, fmt, text);
    clear_cr1eq106(ctx);
    guest_call(ctx, FN6_SPRINTF, out + 0x20, PLYSTAT_TIME_FORMAT, hours, minutes);
    if (cls) g_w8(ctx, cls, g_u8(ctx, sp + 0x38));
    port_frame_leave(ctx, 0x70);
}

/* PSO3_RuleSelect_ShowViolationWindow (80309088, 135 instructions). r3 owner, r4 violation mask,
 * r5 mode (0 = deck check with header), r6 header kind. Compose the message (header 0x28/0x31 or
 * 0x28/0x36, line 0x32/2, then one line per set bit of the 11-entry table 0x8042D048) and show it
 * in a scroll-bar window (+0x1C); an empty message closes the window. */
void port_RuleSelect_ShowViolationWindow(CPUState* ctx) {
    const u32 owner = ctx->gpr[3], mask = ctx->gpr[4], mode = ctx->gpr[5], kind = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x460), text = sp + 0x224, prev = sp + 8;
    #define FN6_STRNCPY  SDK_strncpy
    #define FN6_SNPRINTF SDK_snprintf
    /* start the message with the header (deck check mode) */
    guest_call(ctx, SDK_memset, text, 0, 0x21C);
    guest_call(ctx, SDK_memset, prev, 0, 0x21C);
    if ((s32)mode == 0) {
        guest_call(ctx, FN6_STRNCPY, text, guest_call(ctx, FN6_GET_STRING, 0x28, (s32)kind != 0 ? 0x31 : 0x36), 0x21B);
        guest_call(ctx, FN6_STRNCPY, prev, text, 0x21B);
    }
    /* one line per set violation bit */
    if (mask) {
        const u32 head = guest_call(ctx, FN6_GET_STRING, 0x32, 2);
        if ((s32)mode == 0) {
            clear_cr1eq106(ctx);
            guest_call(ctx, FN6_SNPRINTF, text, 0x21B, VIOLATION_LINE_FORMAT, prev, head);
        } else guest_call(ctx, FN6_STRNCPY, text, head, 0x21B);
        guest_call(ctx, FN6_STRNCPY, prev, text, 0x21B);
        for (u32 i = 0; i < 11; i++) {
            const u32 row = VIOLATION_ROW_TABLE + i * 8;
            if (!(mask & g_u32(ctx, row))) continue;
            const u32 line = guest_call(ctx, FN6_GET_STRING, 0x32, g_u32(ctx, row + 4));
            clear_cr1eq106(ctx);
            guest_call(ctx, FN6_SNPRINTF, text, 0x21B, VIOLATION_LINE_FORMAT, prev, line);
            guest_call(ctx, FN6_STRNCPY, prev, text, 0x21B);
        }
    }
    /* empty message closes the window, otherwise show it in a scroll-bar window */
    if (g_s8(ctx, text) == 0) {
        drop_field106(ctx, owner + VIOLATION_WINDOW, FN6_WINDOW_CLOSE);
    } else {
        drop_field106(ctx, owner + VIOLATION_WINDOW, FN6_MARK_DELETE);
        g_w32(ctx, owner + VIOLATION_WINDOW, guest_call(ctx, PSO3_TWindowMessageScrollBar_Create, G_VIOLATION_WINDOW_POS, G_VIOLATION_WINDOW_SIZE, 0, 0x1E));   /* ScrollBar_Create */
        if (g_u32(ctx, owner + VIOLATION_WINDOW)) {
            guest_call(ctx, PSO3_TWindow_AddLine, g_u32(ctx, owner + VIOLATION_WINDOW), text, 3);
            guest_call(ctx, PSO3_TWindow_ResetLines, g_u32(ctx, owner + VIOLATION_WINDOW));
            guest_call(ctx, PSO3_TWindowBase_GetEntry_Thunk, g_u32(ctx, owner + VIOLATION_WINDOW));        /* GetEntry_Thunk */
            guest_call(ctx, PSO3_Object_InitFloats70, g_u32(ctx, owner + VIOLATION_WINDOW));
        }
    }
    port_frame_leave(ctx, 0x460);
}

/* PSO3_TObjEnemy_ApplySpawnRecord (8004A2E4, 137 instructions). r3 enemy, r4 spawn record.
 * Height offset +0x32C = +0x2B8 - record+6; apply the record's spawn flags (all but the low six
 * on difficulty 3; otherwise calling the matching state virtuals for bits 1/2/4/5 not yet set),
 * then hand each byte parameter pair (+8/+9 for kinds 9/11, +0xA/+0xB for kinds 10/12) to virtual
 * +0xCC / +0xD0 as {kind, float value}, clearing the bytes. */
void port_TObjEnemy_ApplySpawnRecord(CPUState* ctx) {
    const u32 enemy = ctx->gpr[3], rec = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x40);
    /* height offset = base height - record height */
    g_w16(ctx, enemy + ENEMY_HEIGHT_OFFSET, (u32)(g_s16(ctx, enemy + ENEMY_BASE_HEIGHT) - g_s16(ctx, rec + SPAWN_HEIGHT)));
    /* spawn flags: all but the low six on difficulty 3, else call the state virtuals for bits not yet set */
    u32 flags;
    if (g_s32(ctx, G_NPC_DIFFICULTY) == 3) flags = g_u32(ctx, rec) & 0xFFFFFFC0u;
    else {
        flags = g_u32(ctx, rec);
        static const struct { u8 bit, slot; } states[4] = { { 2, 0xB4 }, { 4, 0xC4 }, { 0x10, 0xBC }, { 0x20, 0xC0 } };
        for (unsigned i = 0; i < 4; i++) {
            if (!(flags & states[i].bit) || guest_call(ctx, PSO3_TestFlagsAt30_8000EFEC, enemy, states[i].bit)) continue;   /* TestFlagsAt30 */
            const u32 fn = g_u32(ctx, g_u32(ctx, enemy + OBJ6_VTABLE) + states[i].slot);
            if (i == 3) guest_call(ctx, fn, enemy, 0);
            else guest_call(ctx, fn, enemy);
        }
    }
    /* apply the flags */
    guest_call(ctx, PSO3_TObjFieldBase_OrFlags30, enemy, flags);
    /* hand each byte parameter pair to virtual +0xCC / +0xD0 as {kind, float value} and clear the bytes */
    static const struct { u8 kind_off, value_off, skip, low, high, out, slot; } params[2] = {
        { 8, 9, 0x0A, 9, 0x0C, 0x10, 0xCC }, { 0x0A, 0x0B, 0x0B, 0x0A, 0x0D, 0x08, 0xD0 } };
    for (unsigned p = 0; p < 2; p++) {
        const u32 value = g_u8(ctx, rec + params[p].value_off), kind = g_u8(ctx, rec + params[p].kind_off);
        const double bias = read_f64(ctx, G_OBJENEMY_SPAWN_BIAS_U32_F64);
        set_fpr_ps0(ctx, 1, bias);
        g_w8(ctx, rec + params[p].kind_off, 0);
        set_fpr(ctx, 0, round_to_single(magic106(ctx, sp + 0x20, value) - bias));
        g_w32(ctx, sp + 0x18, kind);
        write_f32(ctx, sp + 0x1C, ctx->fpr[0]);
        g_w8(ctx, rec + params[p].value_off, 0);
        ctx->gpr[3] = 0x43300000u;
        if ((s32)kind == params[p].skip || (s32)kind < params[p].low || (s32)kind >= params[p].high) continue;
        g_w32(ctx, sp + params[p].out, g_u32(ctx, sp + 0x18));
        g_w32(ctx, sp + params[p].out + 4, g_u32(ctx, sp + 0x1C));
        guest_call(ctx, g_u32(ctx, g_u32(ctx, enemy + OBJ6_VTABLE) + params[p].slot), enemy, sp + params[p].out);
    }
    port_frame_leave(ctx, 0x40);
}

/* PSO3_Battle_EnterPhase4_MapSpots (80242200, 139 instructions). r3 battle.
 * For each of the five map spots with an active cell (+0x1BAC): when a story character with flag
 * 0x80 stands on the cell, draw a random assist card for the spot (table 0x8047B070) and give it to
 * every story character within one cell (event 0x2C packet per player); spots with several cells
 * move to a different random cell (event). Then enter phase 4 (+0x2C). */
void port_Battle_EnterPhase4_MapSpots(CPUState* ctx) {
    const u32 battle = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x60);
    #define FN6_RAND_BELOW PSO3_RandBelow_80240B18   /* PSO3_RandBelow(battle, n) */
    #define FN6_STORY_CHAR PSO3_Session_GetStoryCharacter_8023C03C   /* PSO3_Session_GetStoryCharacter(player) */
    for (u32 spot = 0; spot < 5; spot++) {
        const u32 spot_state = battle + spot * 4;
        /* spots without an active cell are skipped */
        const s32 cell = g_s32(ctx, spot_state + BATTLE_SPOT_CELL);
        if (cell < 0) continue;
        const u32 at = battle + spot * 0x10 + (u32)cell * 2;
        const s32 x = g_s8(ctx, at + BATTLE_SPOT_CELLS_X), y = g_s8(ctx, at + BATTLE_SPOT_CELLS_Y);
        /* is a story character with flag 0x80 standing on the cell? */
        u32 found = 0;
        for (u32 i = 0; i < 4; i++) {
            const u32 player = g_u32(ctx, battle + SERVER_SESSIONS + i * 4);
            ctx->gpr[3] = player;
            if (!player) continue;
            const u32 story = guest_call(ctx, FN6_STORY_CHAR, player);
            if (story && (g_u32(ctx, story + STORYCHAR_FLAGS) & 0x80) && g_s8(ctx, story + STORYCHAR_X) == x && g_s8(ctx, story + STORYCHAR_Y) == y) {
                found = 1;
                break;
            }
        }
        if (!found) continue;
        /* draw a random assist card of this spot (never 0) */
        const u32 cards = STORY_ASSIST_CARDS + spot * 0x0A;
        u32 card = 0;
        while ((s16)card == 0) {
            const u32 pick = guest_call(ctx, FN6_RAND_BELOW, battle, 5);
            card = (u32)g_s16(ctx, cards + pick * 2);
        }
        /* give the card to every story character within one cell and tell the others (event 0x2C) */
        for (u32 i = 0; i < 4; i++) {
            const u32 player = g_u32(ctx, battle + SERVER_SESSIONS + i * 4);
            ctx->gpr[3] = player;
            if (!player) continue;
            const u32 story = guest_call(ctx, FN6_STORY_CHAR, player);
            if (!story) continue;
            s32 dx = g_s8(ctx, story + STORYCHAR_X) - x;
            if (dx < 0) dx = -dx;
            if (dx > 1) continue;
            s32 dy = g_s8(ctx, story + STORYCHAR_Y) - y;
            if (dy < 0) dy = -dy;
            ctx->gpr[3] = (u32)dy;
            if (dy > 1) continue;
            if (!guest_call(ctx, PSO3_Assist_ApplyToPlayerAndRefresh, g_u32(ctx, battle + SERVER_SESSIONS + i * 4), card)) continue;   /* Assist_ApplyToPlayerAndRefresh */
            const u32 packet = sp + 8;
            guest_call(ctx, PSO3_BattleCmdHandler_2C, packet);                         /* PSO3_BattleCmdHandler_2C (init) */
            g_w8(ctx, packet + ASSISTPKT_PLAYER, i);
            g_w8(ctx, packet + ASSISTPKT_KIND, 1);
            g_w32(ctx, packet + ASSISTPKT_CARD, (u32)(s32)(s16)card);
            g_w8(ctx, packet + ASSISTPKT_X, (u32)x);
            g_w8(ctx, packet + ASSISTPKT_Y, (u32)y);
            g_w8(ctx, packet + ASSISTPKT_SPOT, spot);
            guest_call(ctx, PSO3_ByteSwap16At2_Thunk33, packet);
            guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, battle, packet);
        }
        /* spots with several cells move to a different random cell */
        if (g_s32(ctx, spot_state + BATTLE_SPOT_CELL_COUNT) > 1) {
            const u32 current = g_u32(ctx, spot_state + BATTLE_SPOT_CELL);
            u32 next = current;
            while (next == current) next = guest_call(ctx, FN6_RAND_BELOW, battle, g_u32(ctx, spot_state + BATTLE_SPOT_CELL_COUNT));
            g_w32(ctx, spot_state + BATTLE_SPOT_CELL, next);
            guest_call(ctx, PSO3_Battle_SendEventPacket_Thunk2, battle);                         /* SendEventPacket_Thunk2 */
        }
    }
    /* enter phase 4 */
    g_w32(ctx, battle + BATTLE_PHASE, 4);
    port_frame_leave(ctx, 0x60);
}

/* ===================================================================================== */
/* Screen flash and the map intro                                                         */
/* ===================================================================================== */

/* TScreenFlashEffect fields (named in readability round 3). */
enum {
    FLASH_SCRIPT_STEPS = 0x18,   /* script def: -> list of 12-byte flash steps */
};

/* PSO3_TScreenFlashEffect_Render (802CEEE4, 140 instructions). r3 flash effect.
 * Find the current step of the flash script (+0x20 definition +0x18, 12-byte steps, time +0x1C)
 * and draw it: kinds 1/11 white and 2/12 black sine pulses (half/full period constants
 * r2-0x3514/-0x353C), 10 a black pulse with offset, 9/16 solid black, 15 solid white. */
void port_TScreenFlashEffect_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    #define FN6_DRAW_FLASH PSO3_TCFigureEffectRBoss_DrawScreenFlash   /* PSO3_TCFigureEffectRBoss_DrawScreenFlash(color, f1 depth) */
    /* find the current step of the flash script (12-byte steps) */
    u32 step = g_u32(ctx, g_u32(ctx, self + FLASH_SCRIPT) + FLASH_SCRIPT_STEPS);
    s32 time = g_s32(ctx, self + FLASH_FRAME);
    s32 kind;
    for (;;) {
        kind = g_s16(ctx, step);
        if (kind >= FCMD_END) break;
        const s32 length = g_s16(ctx, step + FCMD_LENGTH);
        if (length > time) break;
        time -= length;
        step += FCMD_SIZE;
    }
    /* script end: kinds 16/15 draw a solid black/white flash */
    const double depth = g_f32(ctx, FLASH_DEPTH);
    if (kind >= FCMD_END) {
        ctx->gpr[3] = step;
        if (kind == 0x10) { set_fpr(ctx, 1, depth); guest_call(ctx, FN6_DRAW_FLASH, 0xFF000000u); }
        else if (kind == 0x0F) { set_fpr(ctx, 1, depth); guest_call(ctx, FN6_DRAW_FLASH, 0xFFFFFFFFu); }
        port_frame_leave(ctx, 0x20);
        return;
    }
    /* progress t = time / step length */
    const s32 length = g_s16(ctx, step + FCMD_LENGTH);
    const double bias = read_f64(ctx, G_BIAS_80422708);
    set_fpr_ps0(ctx, 2, bias);
    const double t = round_to_single(magic106(ctx, sp + 8, (u32)time ^ 0x80000000u) - bias);
    g_w32(ctx, sp + 0x14, (u32)length ^ 0x80000000u);
    g_w32(ctx, sp + 0x10, 0x43300000u);
    set_fpr(ctx, 1, t);
    set_fpr(ctx, 0, round_to_single(read_f64(ctx, sp + 0x10) - bias));
    set_fpr(ctx, 2, round_to_single(ctx->fpr[1] / ctx->fpr[0]));
    ctx->gpr[3] = 0x43300000u;
    if ((u32)kind > 0x0C) { port_frame_leave(ctx, 0x20); return; }
    ctx->gpr[3] = G_SWITCHDATA_D_1304;
    double period;
    int white, offset = 0;
    /* pulse parameters by kind: period, white or black, offset */
    switch (kind) {
    case 1: period = g_f32(ctx, FLASH_PERIOD_180); white = 1; break;
    case 2: period = g_f32(ctx, FLASH_PERIOD_180); white = 0; break;
    case 11: period = g_f32(ctx, FLASH_PERIOD_90); white = 1; break;
    case 12: period = g_f32(ctx, FLASH_PERIOD_90); white = 0; break;
    case 10: period = g_f32(ctx, FLASH_PERIOD_90); white = 0; offset = 1; break;
    case 9: set_fpr(ctx, 1, depth); guest_call(ctx, FN6_DRAW_FLASH, 0xFF000000u); port_frame_leave(ctx, 0x20); return;
    default: port_frame_leave(ctx, 0x20); return;
    }
    /* angle = period * progress (* units per degree), alpha = sine * 255 */
    set_fpr(ctx, 0, period);
    set_fpr(ctx, 1, g_f32(ctx, FLASH_ANGLE_UNITS));
    if (offset) fmadds_to_fpr(ctx, 0, period, ctx->fpr[2], period);
    else set_fpr(ctx, 0, round_to_single(period * ctx->fpr[2]));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[1] * ctx->fpr[0]));
    const u32 angle = fctiwz_store106(ctx, 0, ctx->fpr[0], sp + 0x10);
    guest_call(ctx, PSO3_Nj_Sin_80384780, angle);                                  /* PSO3_Nj_Sin -> f1 */
    set_fpr(ctx, 0, g_f32(ctx, FLASH_ALPHA_MAX));
    set_fpr(ctx, 1, round_to_single(ctx->fpr[0] * ctx->fpr[1]));
    const u32 alpha = guest_call(ctx, SDK___cvt_fp2unsigned) << 24;
    set_fpr(ctx, 1, depth);
    /* draw the pulse */
    guest_call(ctx, FN6_DRAW_FLASH, white ? (alpha | 0x00FFFFFFu) : alpha);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TCCBattlePrepMenu_StateShowMapIntro (8029DA44, 143 instructions). r3 menu.
 * On entry close the windows and show the downloaded map's intro text with the local player's
 * name (no map/name: launch, state 9). Without a local player close (state 12). Online the
 * stick scrolls the intro window (+-25 steps scaled by r2-0x3A5C); A (button 4) closes the text
 * and launches (state 9). */
void port_TCCBattlePrepMenu_StateShowMapIntro(CPUState* ctx) {
    const u32 menu = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x1D0);
    #define INTRO_WINDOW G_SCROLLBAR_WINDOW_8057DD90
    /* on entry: close the windows and show the map intro with the local player name */
    if (guest_call(ctx, FN6_STATE_CHANGED, menu)) {
        guest_call(ctx, PSO3_TCCBattlePrepMenu_CloseWindows, menu);                               /* CloseWindows */
        const u32 editor = guest_call(ctx, PSO3_GetGlobal4150);
        u32 ctxp = 0;
        if (editor && guest_call(ctx, PSO3_TCDeckEdit_Get5A44, editor) && g_s8(ctx, editor + DECKEDIT_INTRO_TEXT) != 0) {
            const u32 local = (u32)(s32)(s16)guest_call(ctx, PSO3_Battle_GetLocalPlayerIndex);    /* GetLocalPlayerIndex */
            ctxp = guest_call(ctx, PSO3_PlayerBattleCtx_GetIfNotInBattle, local);                   /* PlayerBattleCtx_GetIfNotInBattle */
        }
        if (!ctxp) { guest_call(ctx, FN6_SET_STATE, menu, 9); port_frame_leave(ctx, 0x1D0); return; }
        const u32 name = guest_call(ctx, PSO3_PlayerBattleCtx_GetName, ctxp);              /* PlayerBattleCtx_GetName */
        clear_cr1eq106(ctx);
        guest_call(ctx, FN6_SPRINTF, sp + 8, editor + DECKEDIT_INTRO_TEXT, name);
        if (g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK)) guest_call(ctx, PSO3_TWindow_ResetAndAddLine_Thunk, sp + 8, 2);   /* ResetAndAddLine_Thunk */
        else guest_call(ctx, PSO3_TWindow_AddLine_Thunk2, G_CCBATTLE_MAPINTRO_WINDOW_RECT, G_BPREP_NOTICE_OFFSET_X, sp + 8, 2);    /* TWindow_AddLine_Thunk2 */
    }
    /* no local player: close (state 12) */
    if (!guest_call(ctx, PSO3_TObjPlayer_GetLocalPlayer)) {                                  /* TObjPlayer_GetLocalPlayer */
        guest_call(ctx, FN6_SET_STATE, menu, 0x0C);
        port_frame_leave(ctx, 0x1D0);
        return;
    }
    /* the stick scrolls the intro window (+-25 steps) */
    const u32 pad = guest_call(ctx, PSO3_Get3CC);
    if (g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) && g_u32(ctx, INTRO_WINDOW)) {
        s32 scroll = 0;
        if (!guest_call(ctx, PSO3_ShortCut_IsActive_Thunk)) scroll = g_s16(ctx, G_BATTLE_SEAT_TABLE + pad * 0x50 + 0x3A);   /* ShortCut_IsActive_Thunk */
        const double bias = read_f64(ctx, G_INT2F_SIGNED_EC30);
        if (scroll < 0) {
            scroll += 0x19;
            const u32 window = g_u32(ctx, INTRO_WINDOW);
            ctx->gpr[3] = window;
            if (window) {
                const u32 word = (u32)scroll ^ 0x80000000u;
                set_fpr_ps0(ctx, 1, bias);
                set_fpr(ctx, 2, g_f32(ctx, MAPINTRO_SCROLL_SCALE));
                set_fpr(ctx, 0, round_to_single(magic106(ctx, sp + 0x1B0, word) - bias));
                set_fpr(ctx, 1, round_to_single(ctx->fpr[2] * ctx->fpr[0]));
                guest_call(ctx, PSO3_Object_AddFloat98, window, word, 0x80420000u);
            }
        }
        if (scroll > 0) {
            const u32 window = g_u32(ctx, INTRO_WINDOW);
            ctx->gpr[3] = window;
            if (window) {
                const u32 word = (u32)(scroll - 0x19) ^ 0x80000000u;
                set_fpr_ps0(ctx, 1, bias);
                set_fpr(ctx, 2, g_f32(ctx, MAPINTRO_SCROLL_SCALE));
                set_fpr(ctx, 0, round_to_single(magic106(ctx, sp + 0x1B0, word) - bias));
                set_fpr(ctx, 1, round_to_single(ctx->fpr[2] * ctx->fpr[0]));
                guest_call(ctx, PSO3_Object_AddFloat98Alt, window, word, 0x80420000u);
            }
        }
    }
    /* A closes the text and launches (state 9) */
    if (guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_MAIN + pad * 0x50, 4, pad * 0x50)) {
        if (g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK)) guest_call(ctx, PSO3_Window_Close_Thunk9);
        else guest_call(ctx, PSO3_UI_CloseWindow4194);
        guest_call(ctx, FN6_SET_STATE, menu, 9);
    }
    port_frame_leave(ctx, 0x1D0);
}
