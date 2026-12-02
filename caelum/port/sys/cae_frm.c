/* Batch93 readable ports: 2026-11-10 recordings audit (menus and UI) (pso_ep3_ports_batch93.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* Field offsets of the game objects used below (names from what the functions do with them). */
enum {
    OBJ_VTABLE = 0x18,            /* TObject-derived classes: vtable pointer */
    CAEFRM_VTABLE = 0x88,         /* TCAeFrm-derived classes: vtable pointer (own, not at 0x18) */
    CAEFRM_POS = 0x40,            /* vec3: position (x, y, z) */
    CAEFRM_POS_Z = 0x64,          /* f32: z of the second position copy (0x5C..0x64) */
    CAEFRM_POS_BASE = 0x5C,       /* vec3: base position, also set when the flag is 0 */
    CAEFRM_NEXT_ACTIVE = 0xD8,    /* TCAeFrmNext: non-zero while the sine wobble is active */
    CAEFRM_NEXT_PHASE = 0xDC,     /* TCAeFrmNext: wobble phase counter */
    WINDOW_ENTRY_TABLE = 0x84,    /* TWindow: table of 8-byte entries (flag word first) */
    MSGTEXT_LINE_LENS = 0xC,      /* TMessageText: u32 array of line lengths */
    MSGTEXT_SELECTED_LINE = 0x38, /* TMessageText: input of WrapLineIndex */
    MSGTEXT_ONE = 0x40,           /* TMessageText: set to 1 when the flag word has bit 0 clear */
    MSGTEXT_WIDTH = 0x44,         /* TMessageText: f32 wrapped line width */
    MSGTEXT_FLAGS = 0x58,         /* TMessageText: flag word, bit 0 = measure width */
    MSGTEXT_BUFFER = 0x8C,        /* TMessageText: heap buffer, freed by FreeBuffers */
    MSGTEXT_SUB_A = 0x90,         /* TMessageText: sub-struct of 5 words */
    MSGTEXT_SUB_B = 0xA4,         /* TMessageText: sub-struct of 4 words (also the line list) */
    FILELIST_CURSOR = 0x2C,       /* TFileBrowserList: cursor index */
    FILELIST_OWNER = 0x68,        /* TFileBrowserList: owner / arg5 of the ctor thunk */
    STRLAY_FLAGS = 0x74,          /* TWindowMenuStringLayout: u16 flags (0x4 cancelled, 0x8 locked, 0x400 silent) */
    STRLAY_SCROLL_PAIR = 0x6C,    /* TWindowMenuStringLayout: float pair clamped by ClampGap */
    STRLAY_VIEW_TOP = 0x50,       /* TWindowMenuStringLayout: f32 */
    STRLAY_MEMBER_A = 0x84,       /* TWindowMenuStringLayout: owned member (freed in dtor) */
    STRLAY_MEMBER_B = 0x88,       /* TWindowMenuStringLayout: owned member (freed in dtor) */
    TLOGO_PACKAGE = 0x38,         /* TLogo: the AePackage child */
    KBSOFT_PAGE = 0x68,           /* TWindowKeyBoardSoft: current key page */
    EPANEL_CHILD = 0xDC,          /* TCAeLayEPanel: child object */
    DICEANIM_CHILD = 0x1E4,       /* TDiceFrameAnim: child */
    DICEANIM_LIST = 0x1E8,        /* TDiceFrameAnim: list record */
    WL_TICK = 0xD8,               /* TCAeLayWinLose: tick */
    WL_STEP = 0xDC,               /* TCAeLayWinLose: intro step */
    WL_RESULT = 0xE0,             /* TCAeLayWinLose: result (0 win, 3 loss) */
    SCROLLBAR_OBJECT = 0x94,      /* TWindowMessageScrollBar: the 12-byte scroll object */
};
/* Stack slots (sp + n). */
enum {
    STK_CONV_HI = 8,              /* int -> double conversion scratch: high word */
    STK_CONV_LO = 0xC,            /* int -> double conversion scratch: low word / fctiw result */
    STK_RANGE_MIN = 8,            /* f32 range passed to Float_ClampGap */
    STK_RANGE_MAX = 0xC,
};
#define CAE_INT_TO_DOUBLE_HI 0x43300000u /* high word of the 2^52 magic double used for int -> float conversion */

/** 800762E4 PSO3_Array5a60_Init12Strided (22 instructions). Fills two 12-entry arrays (pointers in small data) with index<<21 plus 0x10000 / 0x10010000. */
void port_Array5a60_Init12Strided(CPUState* ctx) {
    if (g_u32(ctx, G_STATS_TABLE_DEFAULT_8057C4C0) == 0) return;
    if (g_u32(ctx, G_STATS_TABLE_SCENE_F_8057C4C4) == 0) return;
    u32 off = 0;
    for (u32 i = 0; i < 12; i++) {
        const u32 shifted = i << 21;
        g_w32(ctx, g_u32(ctx, G_STATS_TABLE_DEFAULT_8057C4C0) + off, shifted + 0x10000u);
        g_w32(ctx, g_u32(ctx, G_STATS_TABLE_SCENE_F_8057C4C4) + off, shifted + 0x10010000u);
        off += 4;
    }
    ctx->gpr[3] = off;
}

/** 8009DBF4 PSO3_TLogo_Dtor (24 instructions). Resets vtable/field, runs base dtor, frees when flag > 0; returns self. */
void port_TLogo_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TLogo);
        g_w32(ctx, self + TLOGO_PACKAGE, 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* WEntry fields (named in readability round 3). */
enum {
    WENTRY_SCALE = 0xC,   /* f32 text scale */
    WENTRY_KIND = 0x20,   /* u8 kind (0x35 = none) */
    WENTRY_ICON = 0x21,   /* u8 icon id (0x35 = none) */
    WENTRY_TEXT = 0x24,   /* owned text string pointer */
    WENTRY_COLOR1 = 0x34,   /* u32 colour of text 1, -1 = default */
    WENTRY_DATA = 0x1C,   /* u32 caller value / user data */
};

/** 80160558 PSO3_WEntry_SetOwnedStr_Thunk3 (27 instructions). Sets float/type bytes, re-sets the owned string with (8, 1), stores flags and returns the callee's r3. */
void port_WEntry_SetOwnedStr_Thunk3(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x5E74) /* f32 -36.0 */);
    ctx->gpr[31] = arg5;
    ctx->gpr[30] = self;
    write_f32(ctx, self + WENTRY_SCALE, ctx->fpr[0]);
    g_w8(ctx, self + WENTRY_KIND, 0x35);
    g_w8(ctx, self + WENTRY_ICON, 0x35);
    const u32 str = g_u32(ctx, self + WENTRY_TEXT);
    const u32 res = guest_call(ctx, PSO3_WEntry_SetOwnedStr, self, arg4, str, 8, 1);
    g_w32(ctx, self + WENTRY_TEXT, res);
    g_w32(ctx, self + WENTRY_COLOR1, 0xFFFFFFFFu);
    g_w32(ctx, self + WENTRY_DATA, arg5);
    g_w16(ctx, self + 2, (u16)(g_u16(ctx, self + 2) | 0x45));
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801681AC PSO3_TWindowKeyBoardSoft_UpdateInputMode_Thunk (26 instructions). Sets byte 0x68 from the mode in small data (0 -> 4, 1..4 -> 0), then calls UpdateInputMode. */
void port_TWindowKeyBoardSoft_UpdateInputMode_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const s32 mode = g_s32(ctx, G_GAME_FONT_SINGLE_BYTE_OK);
    if (mode == 0) g_w8(ctx, self + KBSOFT_PAGE, 4);
    else if (mode >= 1 && mode < 5) g_w8(ctx, self + KBSOFT_PAGE, 0);
    guest_call(ctx, PSO3_TWindowKeyBoardSoft_UpdateInputMode, self, arg4);
    port_frame_leave(ctx, 0x10);
}

/* WEntry fields (named in readability round 3). */
enum {
    WENTRY_COLOR = 0x28,   /* u32 text colour (ARGB), 0xFF909090 = grey */
};

/** 8016B76C PSO3_TWindow_GetEntry_Thunk11 (22 instructions). Gets window entry, sets its field 0x28 to a constant and sets flag 0x10 in the entry table word. */
void port_TWindow_GetEntry_Thunk11(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg4;
    ctx->gpr[30] = self;
    const u32 idx = (u32)(s32)(s16)arg4;
    const u32 entry = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, idx);
    const u32 table = g_u32(ctx, self + WINDOW_ENTRY_TABLE);
    g_w32(ctx, entry + WENTRY_COLOR, 0xFF909090u /* lis -0x6f; addi -0x6f70 */);
    const u32 off = idx << 3;
    g_w32(ctx, table + off, g_u32(ctx, table + off) | 0x10);
    ctx->gpr[3] = off;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8016B7C4 PSO3_TWindow_GetEntryThunk2 (21 instructions). Gets window entry, stores arg5 in field 0x28 and clears flag 0x10 in the entry table word. */
void port_TWindow_GetEntryThunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = arg4;
    ctx->gpr[29] = self;
    ctx->gpr[31] = arg5;
    const u32 idx = (u32)(s32)(s16)arg4;
    const u32 entry = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, idx);
    const u32 table = g_u32(ctx, self + WINDOW_ENTRY_TABLE);
    const u32 off = idx << 2 << 1;
    g_w32(ctx, entry + WENTRY_COLOR, arg5);
    g_w32(ctx, table + off, g_u32(ctx, table + off) & ~0x10u);
    ctx->gpr[3] = entry;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8016F188 PSO3_Window_CreateInformationCounter (30 instructions). Sets global pos, allocs and creates the information menu window, returns it. */
void port_Window_CreateInformationCounter(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg;
    guest_call(ctx, PSO3_Object_SetGlobalPos, G_INFO_COUNTER_POS /* lis -0x7fc1; addi 0x3360 */, arg);
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x84);
    ctx->gpr[31] = obj;
    if (obj) {
        const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, 0xB8);
        obj = guest_call(ctx, PSO3_TWindowMenuInfomation_Create, obj, pos, arg);
        ctx->gpr[31] = obj;
    }
    guest_call(ctx, PSO3_WinScroll_CreateWithSysAlloc, obj, G_STR_INFORMATION_COUNTER /* lis -0x7fc1; addi 0x3378 */);
    ctx->gpr[3] = obj;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80170258 PSO3_TWindowMessage_NewScaledSize (23 instructions). Computes (arg4[1] - c) / c, calls 0x8038473C, truncates to int and calls TWindowMessage_New_b with that + 2. */
void port_TWindowMessage_NewScaledSize(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const float c = g_f32(ctx, GUEST_R2 - 0x5BC0 /* f32 20.0: line height */);
    ctx->gpr[31] = arg4;
    ctx->gpr[30] = self;
    const float diff = (float)((double)g_f32(ctx, arg4 + 4) - (double)c);
    set_fpr(ctx, 1, (float)((double)diff / (double)c));
    guest_call(ctx, 0x8038473Cu);
    u64 bits = 0;
    if (ppc_fctiw(ctx, ctx->fpr[1], true, &bits)) {
        ctx->fpr[0] = ctx->ps1[0] = 0;
        g_w32(ctx, sp + STK_CONV_HI, (u32)(bits >> 32));
        g_w32(ctx, sp + STK_CONV_LO, (u32)bits);
    }
    const u32 r5 = g_u32(ctx, sp + STK_CONV_LO) + 2;
    guest_call(ctx, PSO3_TWindowMessage_New_b, self, arg4, r5);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80173A44 PSO3_TVerticalMenuWindowC_Dtor (22 instructions). Sets vtable, runs base dtor, frees self when flag > 0. */
void port_TVerticalMenuWindowC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        const u32 vtbl = G_VTABLE_TWINDOW_SHOP_OBJ; /* lis -0x7fba; addi -0x41a8 */
        g_w32(ctx, self + OBJ_VTABLE, vtbl);
        ctx->gpr[5] = G_SYSFREE_ARG_BLOCK;
        guest_call(ctx, PSO3_TVerticalMenuWindow_Dtor, self, 0, G_SYSFREE_ARG_BLOCK);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TRelChunkFile fields (named in readability round 3). */
enum {
    RELCHUNK_TABLE = 0x1C,   /* 0x20-byte name buffer (string up to 0x1F chars) */
};

/** 80194CF4 PSO3_Str_OverwriteTrimmed (25 instructions). Copies a string into self+0x1C, truncated to 0x1F chars (NUL at self+0x3B). */
void port_Str_OverwriteTrimmed(CPUState* ctx) {
    const u32 self = ctx->gpr[3], str = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = str;
    ctx->gpr[30] = self;
    const s32 len = (s32)guest_call(ctx, SDK_strlen, str);
    if (len > 0x1F) {
        guest_call(ctx, SDK_strncpy, self + RELCHUNK_TABLE, str, 0x1F);
        g_w8(ctx, self + 0x3B, 0);
    } else {
        guest_call(ctx, SDK_strcpy, self + RELCHUNK_TABLE, str);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801AC984 PSO3_TWindowPartyStatus_Ctor (24 instructions). Builds the status window base, sets vtable, class data and the u16 at +0x20. */
void port_TWindowPartyStatus_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, 0xB3);
    guest_call(ctx, PSO3_TWindowStatus_Ctor, self, pos, g_u32(ctx, G_GAME_HUD_SEAT));
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowPartyStatus);
    g_w32(ctx, self, g_u32(ctx, G_CLASSDESC_TWINDOWPARTYSTATUS));
    g_w16(ctx, self + 0x20, (u16)arg4);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801B0C58 PSO3_List_ProcessSubSlots (22 instructions). Calls InitFFFF3 on each 4-byte slot at self+8 for Return4B() slots. */
void port_List_ProcessSubSlots(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    const u32 count = guest_call(ctx, PSO3_Global_Return4B);
    ctx->gpr[30] = count;
    u32 i = 0, off = 0;
    ctx->gpr[29] = i;
    ctx->gpr[31] = off;
    while ((s32)i < (s32)count) {
        guest_call(ctx, PSO3_Struct_InitFFFF3, self + (off + 8));
        i++; off += 4;
        ctx->gpr[29] = i;
        ctx->gpr[31] = off;
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TAdGuideButtonGC fields (named in readability round 3). */
enum {
    ADGUIDE_SLIDE_STEP = 0x13C,   /* s32 slide-in step, starts -1, counts up to target */
    ADGUIDE_SLIDE_HOLD = 0x140,   /* s32 step counter 0..8 once slide-in reached target */
    ADGUIDE_ACTIVE = 0x1A4,   /* s32 nonzero = animation running */
};

/** 801B8A6C PSO3_TAdGuideButtonGC_Ctor (25 instructions). Base object ctor, vtable, defaults, stores Global_Get4e18 result to a global. */
void port_TAdGuideButtonGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdGuideButtonGC);
    g_w32(ctx, self, g_u32(ctx, G_CLASSDESC_TADGUIDEBUTTONGC));
    g_w32(ctx, self + ADGUIDE_SLIDE_STEP, 0xFFFFFFFFu);
    g_w32(ctx, self + ADGUIDE_SLIDE_HOLD, 0);
    const u32 g = guest_call(ctx, PSO3_Global_Get4e18);
    g_w32(ctx, SMALL_DATA(-0x4B58), g);
    g_w32(ctx, self + ADGUIDE_ACTIVE, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801F0A7C PSO3_TDirectionSelect_Dtor (22 instructions). Sets vtable, runs the base dtor, frees self when flag s16 > 0. */
void port_TDirectionSelect_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self != 0) {
        g_w32(ctx, self + 8, G_TDIRECTIONSELECT_VTABLE /* lis -0x7fb9; addi -0x22d8 */);
        guest_call(ctx, PSO3_TCardRequestBase_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80212F5C PSO3_TCAeFrm_SetPosition (21 instructions). Copies vec3 to +0x40 (and +0x5C when arg5 == 0), stores z to +0x64. */
void port_TCAeFrm_SetPosition(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pos = ctx->gpr[4], flag = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    ctx->gpr[30] = pos;
    ctx->gpr[31] = flag;
    /* position := *pos, base position too unless flag is set, then z mirrored */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + CAEFRM_POS, pos);
    if (flag == 0) guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + CAEFRM_POS_BASE, pos);
    set_fpr(ctx, 0, g_f32(ctx, pos + 8));
    write_f32(ctx, self + CAEFRM_POS_Z, ctx->fpr[0]);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80215CEC PSO3_TCAeFrmPlayer_Dtor (22 instructions). Sets the vtable (0x804749E8), runs TCAeFrm_Dtor and frees self when flags > 0; returns self. */
void port_TCAeFrmPlayer_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + CAEFRM_VTABLE, G_TCAEFRMPLAYER_VTABLE /* lis -0x7fb9; addi 0x49e8 */);
        guest_call(ctx, PSO3_TCAeFrm_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80215D44 PSO3_TCAeFrmPlayer_Ctor (22 instructions). Base constructor, sets vtable 0x88 and class name, clears field 0xD8. */
void port_TCAeFrmPlayer_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCAeFrm_Ctor, self);
    g_w32(ctx, self + CAEFRM_VTABLE, G_TCAEFRMPLAYER_VTABLE /* lis -0x7fb9; addi 0x49e8 */);
    guest_call(ctx, PSO3_TCFrameItem_SetClassName, self, self, G_STR_TCAE_FRM_PLAYER /* lis -0x7fbe; addi -0x6c70 */);
    g_w32(ctx, self + 0xD8, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80216470 PSO3_TCAeLayWinLose_Dtor (22 instructions). Sets vtable, runs TCAeFrm dtor, frees self when flag > 0. */
void port_TCAeLayWinLose_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        const u32 vtbl = G_TCAELAYWINLOSE_VTABLE; /* lis -0x7fb9; addi 0x4ab0 */
        g_w32(ctx, self + CAEFRM_VTABLE, vtbl);
        ctx->gpr[5] = 0x80470000u;
        guest_call(ctx, PSO3_TCAeFrm_Dtor, self, 0, 0x80470000u);
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802164C8 PSO3_TCAeLayWinLose_Ctor (24 instructions). Runs TCAeFrm_Ctor, sets the vtable (0x80474AB0) and class name, zeroes 0xD8/0xE0/0xDC; returns self. */
void port_TCAeLayWinLose_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCAeFrm_Ctor, self, arg4);
    g_w32(ctx, self + CAEFRM_VTABLE, G_TCAELAYWINLOSE_VTABLE /* lis -0x7fb9; addi 0x4ab0 */);
    guest_call(ctx, PSO3_TCFrameItem_SetClassName, self, self, G_STR_TCAE_LAY_WIN_LOSE /* lis -0x7fbe; addi -0x69e0 */);
    g_w32(ctx, self + WL_TICK, 0);
    g_w32(ctx, self + WL_RESULT, 0);
    g_w32(ctx, self + WL_STEP, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022116C PSO3_TCAeFrm_CreateAndInitSlot2 (20 instructions). Allocates 0x144 bytes and, if successful, initialises with CreateAndInitSlot. */
void port_TCAeFrm_CreateAndInitSlot2(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x144);
    if (obj != 0) obj = guest_call(ctx, PSO3_TCAeFrm_CreateAndInitSlot, obj, arg3, arg4);
    ctx->gpr[3] = obj;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80225EB8 PSO3_List_WalkNested (22 instructions). Leaf: walks a NULL-terminated list of tables; each non-empty entry spins until its 12-byte records have a non-zero word at +8. */
void port_List_WalkNested(CPUState* ctx) {
    u32 r0 = ctx->gpr[0], r3 = ctx->gpr[3], r4 = ctx->gpr[4], r5 = ctx->gpr[5];
    u32 ctr = ctx->ctr;
    while ((r0 = g_u32(ctx, r4)) != 0) {
        r5 = g_u32(ctx, r4);
        r4 += 4;
        while ((r3 = g_u32(ctx, r5)) != 0) {
            r0 = g_u32(ctx, r3 + 4);
            r3 = g_u32(ctx, r3);
            ctr = r0;
            if ((s32)r0 > 0) {
                do {
                    /* original spins forever here when the word is zero (beq to itself) */
                    r0 = g_u32(ctx, r3 + 8);
                    if (r0 == 0) { for (;;) { } }   /* beq to itself: cr0 never changes (constant-condition loop, not assumed to end) */
                    r3 += 0xC;
                    ctr--;
                } while (ctr != 0);
            }
            r5 += 4;
        }
    }
    ctx->gpr[0] = r0; ctx->gpr[3] = r3; ctx->gpr[4] = r4; ctx->gpr[5] = r5;
    ctx->ctr = ctr;
}

/** 80225F9C PSO3_Text_CompareNoCase (26 instructions). Case-insensitive ASCII compare of two strings; returns 1 if equal. */
void port_Text_CompareNoCase(CPUState* ctx) {
    u32 a = ctx->gpr[3], b = ctx->gpr[4];
    for (;;) {
        s32 c1 = (s8)g_u8(ctx, a);
        s32 c2 = (s8)g_u8(ctx, b);
        a++; b++;
        if (c1 >= 0x41 && c1 <= 0x5A) c1 += 0x20;
        if (c2 >= 0x41 && c2 <= 0x5A) c2 += 0x20;
        if ((s8)c1 != (s8)c2) { ctx->gpr[3] = 0; return; }
        if ((s8)c1 == 0) { ctx->gpr[3] = 1; return; }
    }
}

/** 80256764 PSO3_TCAeFrmTaisenShikou_Ctor (24 instructions). Base constructor, sets vtable 0x88 and class name, clears 0xD8 and stores a float constant at 0xDC. */
void port_TCAeFrmTaisenShikou_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCAeFrm_Ctor, self);
    g_w32(ctx, self + CAEFRM_VTABLE, G_TCAEFRMTAISENSHIKOU_VTABLE /* lis -0x7fb8; addi -0x2a38 */);
    guest_call(ctx, PSO3_TCFrameItem_SetClassName, self, self, G_STR_TCAE_FRM_TAISEN_SHIKOU /* lis -0x7fbe; addi -0x50a8 */);
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x3EE8) /* f32 0.0 */);
    g_w32(ctx, self + CAEFRM_NEXT_ACTIVE, 0);
    write_f32(ctx, self + CAEFRM_NEXT_PHASE, ctx->fpr[0]);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8026371C PSO3_TCAeLayEPanel_Ctor (22 instructions). Frame ctor, vtable at +0x88, class name, clears +0xDC. */
void port_TCAeLayEPanel_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCAeFrm_Ctor, self);
    g_w32(ctx, self + CAEFRM_VTABLE, G_TCAELAYEPANEL_VTABLE /* lis -0x7fb8; addi -0x2540 */);
    guest_call(ctx, PSO3_TCFrameItem_SetClassName, self, self, G_STR_TCAE_LAY_EPANEL /* lis -0x7fbe; addi -0x4c70 */);
    g_w32(ctx, self + EPANEL_CHILD, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TDiceFrameAnim fields (named in readability round 3). */
enum {
    DICEANIM_ROLL = 0xDC,   /* s32 dice roll index (-1 none), picks text 0xD0+n */
    DICEANIM_TICK = 0xE0,   /* s32 frame counter, reset on sprite change */
    DICEANIM_RECORD_ID = 0xD8,   /* s32 id of the shown action record (-1 none) */
};

/** 8026B740 PSO3_TCAeFrm_CreateThunk2 (23 instructions). Base constructor, sets vtable 0x88, clears record at 0x1E8 and initialises fields (-1/0). */
void port_TCAeFrm_CreateThunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCAeFrm_Ctor, self);
    g_w32(ctx, self + CAEFRM_VTABLE, G_VTABLE_TDICE_FRAME_ANIM_8047_E020 /* lis -0x7fb8; addi -0x1fe0 */);
    guest_call(ctx, PSO3_Record_Clear10, self + DICEANIM_LIST);
    g_w32(ctx, self + DICEANIM_ROLL, 0xFFFFFFFFu);
    g_w32(ctx, self + DICEANIM_TICK, 0);
    g_w32(ctx, self + DICEANIM_CHILD, 0);
    g_w32(ctx, self + DICEANIM_RECORD_ID, 0xFFFFFFFFu);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Struct98 fields (named in readability round 3). */
enum {
    STRUCT98_COUNT = 0x438,   /* s32 number of used slots (max 6) */
    STRUCT98_APPENDED_COUNT = 0x43C,   /* s32 slots appended after the first COUNT ones; incremented per append */
};

/** 8026D26C PSO3_Struct98_AppendOffset6 (21 instructions). If count+base < 6, copies into slot (0xB4 stride) and increments self+0x43C. */
void port_Struct98_AppendOffset6(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[3] = g_u32(ctx, self + STRUCT98_COUNT);
    const u32 total = ctx->gpr[3] + g_u32(ctx, self + STRUCT98_APPENDED_COUNT);
    if ((s32)total < 6) {
        guest_call(ctx, PSO3_Struct98_Copy, self + total * 0xB4u, arg4);
        const u32 n = g_u32(ctx, self + STRUCT98_APPENDED_COUNT);
        ctx->gpr[3] = n;
        g_w32(ctx, self + STRUCT98_APPENDED_COUNT, n + 1);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80279758 PSO3_TCAeLayModeTimer_Create (20 instructions). Allocates 0xE0 bytes and constructs the object; returns it or 0. */
void port_TCAeLayModeTimer_Create(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0xE0);
    if (obj) obj = guest_call(ctx, PSO3_TCAeLayModeTimer_Ctor, obj, arg3, arg4);
    ctx->gpr[3] = obj;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8027995C PSO3_TCAeLayModeTimer_Dtor (22 instructions). Sets the vtable (0x8047EA40), runs TCAeFrm_Dtor and frees self when flags > 0; returns self. */
void port_TCAeLayModeTimer_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + CAEFRM_VTABLE, G_LAYTIMER_VTABLE /* lis -0x7fb8; addi -0x15c0 */);
        guest_call(ctx, PSO3_TCAeFrm_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802862F8 PSO3_TCAeFrm_CreateFromSysAlloc (20 instructions). SysAlloc(0x1A4) then CreateThunk(obj, a, b); returns obj or 0. */
void port_TCAeFrm_CreateFromSysAlloc(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = a;
    ctx->gpr[31] = b;
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x1A4);
    if (obj) obj = guest_call(ctx, PSO3_TCAeFrm_CreateThunk, obj, a, b);
    ctx->gpr[3] = obj;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TAeObjLayer fields (named in readability round 3). */
enum {
    AELAYER_CARD = 0x1C,   /* embedded card object (vtable set to base vtable+0x18) */
};

/** 8029248C PSO3_TAeObjLayer_Dtor (24 instructions). Sets two vtable pointers, runs TAeLayer dtor, frees self when flag > 0. */
void port_TAeObjLayer_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        const u32 vtbl = G_AELAYER_VTABLE; /* lis -0x7fb8; addi -0xec8 */
        g_w32(ctx, self + OBJ_VTABLE, vtbl);
        g_w32(ctx, self + AELAYER_CARD, vtbl + 0x18);
        ctx->gpr[0] = vtbl + 0x18;
        guest_call(ctx, PSO3_TAeLayer_Dtor, self, 0, vtbl);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80293FC0 PSO3_TMessageText_MeasureAndWrap (31 instructions). If flag bit0 set, measures the wrapped line width into +0x44 (float), else sets +0x40 = 1. */
void port_TMessageText_MeasureAndWrap(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    if (g_u32(ctx, self + MSGTEXT_FLAGS) & 1) {
        const u32 line = guest_call(ctx, PSO3_TMessageText_WrapLineIndex, self, g_u32(ctx, self + MSGTEXT_SELECTED_LINE));
        const u32 ptr = guest_call(ctx, PSO3_TMessageText_GetLinePtr, self + MSGTEXT_SUB_B, line);
        const u32 width = guest_call(ctx, PSO3_Text_MeasureWidth, ptr);
        g_w32(ctx, sp + STK_CONV_LO, width);
        g_w32(ctx, sp + STK_CONV_HI, CAE_INT_TO_DOUBLE_HI);
        const double bias = read_f64(ctx, G_INT2F_UNSIGNED_E460); /* lis -0x7fbe; lfd -0x1ba0 */
        set_fpr(ctx, 1, bias);
        set_fpr(ctx, 0, (float)(read_f64(ctx, sp + STK_CONV_HI) - bias));
        write_f32(ctx, self + MSGTEXT_WIDTH, ctx->fpr[0]);
    } else {
        g_w32(ctx, self + MSGTEXT_ONE, 1);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802947C4 PSO3_TMessageText_FreeBuffers (20 instructions). Clears two sub-structs and frees the buffer at +0x8C. */
void port_TMessageText_FreeBuffers(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Struct_Clear5Words, self + MSGTEXT_SUB_A);
    guest_call(ctx, PSO3_Struct_Clear4Words, self + MSGTEXT_SUB_B);
    const u32 buf = g_u32(ctx, self + MSGTEXT_BUFFER);
    ctx->gpr[3] = buf;
    if (buf != 0) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, buf);
        g_w32(ctx, self + MSGTEXT_BUFFER, 0);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80294ACC PSO3_TMessageText_GetLinePtrViaThunk (25 instructions). Gets line pointer; if non-null, truncates the line at (len - arg5), clamped to 0, with a NUL and stores the new length. */
void port_TMessageText_GetLinePtrViaThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    ctx->gpr[30] = arg4;
    ctx->gpr[31] = arg5;
    u32 line = guest_call(ctx, PSO3_TMessageText_GetLinePtr, self, arg4, arg5);
    if (line != 0) {
        const u32 lens = g_u32(ctx, self + MSGTEXT_LINE_LENS);
        const u32 off = arg4 << 2;
        s32 len = (s32)(g_u32(ctx, lens + off) - arg5);
        if (len < 0) len = 0;
        g_w8(ctx, line + (u32)len, 0);
        line = g_u32(ctx, self + MSGTEXT_LINE_LENS);
        g_w32(ctx, line + off, (u32)len);
    }
    ctx->gpr[3] = line;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80296FF4 PSO3_TCAeFrmNext_AdjustPosition (23 instructions). If +0xD8 set, subtracts a sine wobble from pos->y (offset 4). */
void port_TCAeFrmNext_AdjustPosition(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pos = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = pos;
    if (g_u32(ctx, self + CAEFRM_NEXT_ACTIVE) != 0) {
        const u32 angle = g_u32(ctx, self + CAEFRM_NEXT_PHASE) * g_u32(ctx, G_CAEFRM_ANGLE_STEP); /* u32 896: angle step per phase tick */
        guest_call(ctx, PSO3_Nj_Sin_80384780, angle);
        set_fpr(ctx, 3, g_f32(ctx, G_CAEFRM_WOBBLE_AMPLITUDE)); /* f32 2.0: wobble amplitude factor */
        set_fpr(ctx, 2, g_f32(ctx, G_CAEFRM_WOBBLE_OFFSET)); /* f32 2.0: wobble offset */
        set_fpr(ctx, 0, g_f32(ctx, pos + 4));
        fmadds_to_fpr(ctx, 1, 3, 1, 2);
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
        write_f32(ctx, pos + 4, ctx->fpr[0]);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029718C PSO3_TCAeFrmNext_Dtor (22 instructions). If self: resets vtable 0x88, calls TCAeFrm_Dtor(self, 0) and frees self when (s16)arg4 > 0; returns self. */
void port_TCAeFrmNext_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self != 0) {
        g_w32(ctx, self + CAEFRM_VTABLE, G_TCAEFRMNEXT_VTABLE /* lis -0x7fb8; addi -0xd78 */);
        guest_call(ctx, PSO3_TCAeFrm_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029DD34 PSO3_TCCBattlePrepMenu_StateApplyMap (28 instructions). Picks menu state 12 or 2 depending on battle flag / global / deck-edit state. */
void port_TCCBattlePrepMenu_StateApplyMap(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    if (guest_call(ctx, PSO3_Battle_IsFlag4404Set) == 0) {
        const u32 g = guest_call(ctx, PSO3_GetGlobal4150);
        ctx->gpr[31] = g;
        if (g == 0) {
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 0xC);
            goto done;
        }
        if (guest_call(ctx, PSO3_TCDeckEdit_Get5A44) == 0) goto done;
        guest_call(ctx, PSO3_RuleMenu_CopyDefaultTable, g);
    }
    guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 2);
done:
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802B5400 PSO3_TWindowMessageScrollBar_Dtor (30 instructions). Sets vtable, frees the buffer at +0x94, base dtor, frees self when flag s16 > 0. */
void port_TWindowMessageScrollBar_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowMessageScrollBar);
        const u32 buf = g_u32(ctx, self + SCROLLBAR_OBJECT);
        if (buf != 0) {
            guest_call(ctx, PSO3_SysFree_Thunk30, buf, 1);
            g_w32(ctx, self + SCROLLBAR_OBJECT, 0);
        }
        guest_call(ctx, PSO3_TWindowMessage_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802BABA4 PSO3_TFileBrowserList_Dtor (24 instructions). Resets vtable/field, runs base dtor, frees when flag > 0; returns self. */
void port_TFileBrowserList_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, 0x80480908u /* lis -0x7fb8; addi 0x908 */);
        g_w32(ctx, self + FILELIST_OWNER, 0);
        guest_call(ctx, PSO3_TCCMenuSeqBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802BAC04 PSO3_TCCMenuSeqBase_CreateThunk (22 instructions). Runs the TCCMenuSeqBase ctor, then installs own vtable and fields; returns self. */
void port_TCCMenuSeqBase_CreateThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg5;
    ctx->gpr[30] = self;
    guest_call(ctx, PSO3_TCCMenuSeqBase_Ctor, self, arg4, 4);
    g_w32(ctx, self + OBJ_VTABLE, 0x80480908u); /* lis -0x7fb8; addi 0x908 */
    g_w32(ctx, self + FILELIST_OWNER, arg5);
    g_w32(ctx, self + 0x60, 1);
    g_w32(ctx, self + 0x64, 0);
    ctx->gpr[4] = 1;
    ctx->gpr[0] = 0;
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802BB5C4 PSO3_TFileBrowserList_SetCursorClamped (20 instructions). Stores the cursor (arg4) clamped to [0, entry count] at 0x2C; returns the entry count. */
void port_TFileBrowserList_SetCursorClamped(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    const u32 count = guest_call(ctx, PSO3_TFileBrowserList_GetEntryCount, self, arg4);
    u32 cursor = arg4;
    if ((s32)cursor < 0) cursor = 0;
    else if (!((s32)cursor < (s32)count)) cursor = count;
    g_w32(ctx, self + FILELIST_CURSOR, cursor);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802C7C34 PSO3_TCCTitleSelPlayerSide_Dtor (22 instructions). Sets vtable, runs base dtor, frees when flag > 0; returns self. */
void port_TCCTitleSelPlayerSide_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCCTitleSelPlayerSide);
        guest_call(ctx, PSO3_TCCMenuSeqBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* ChunkList fields (named in readability round 3). */
enum {
    CHUNKLIST_HEADER = 0x1C,   /* u32 -> header of the first chunk (0 = empty list) */
};

/* ChunkHeader fields (named in readability round 3). */
enum {
    CHUNKHDR_FIRST_OFFSET = 0x2C,   /* s32 byte offset from the header to the first chunk */
    CHUNKHDR_COUNT = 0x30,   /* s32 number of chunks in the list */
};

/** 802CC26C PSO3_ChunkList_GetNth (21 instructions). Walks n relative links from the first chunk at list+0x1C; null if n out of range. */
void port_ChunkList_GetNth(CPUState* ctx) {
    const u32 n = ctx->gpr[4];
    u32 p = g_u32(ctx, ctx->gpr[3] + CHUNKLIST_HEADER);
    if (p == 0) { ctx->gpr[3] = 0; return; }
    const u32 off = g_u32(ctx, p + CHUNKHDR_FIRST_OFFSET);
    const u32 count = g_u32(ctx, p + CHUNKHDR_COUNT);
    ctx->gpr[0] = off;
    ctx->gpr[5] = count;
    p += off;
    if ((s32)n < 0 || (s32)count < (s32)n) { ctx->gpr[3] = 0; return; }
    ctx->ctr = n;
    for (u32 i = 0; i < n; i++) {
        const u32 step = g_u32(ctx, p + 4);
        ctx->gpr[0] = step;
        p += step;
    }
    ctx->ctr = 0;
    ctx->gpr[3] = p;
}

/** 802F6FD0 PSO3_TWindowMenuStringLayout_OnCancel (28 instructions). Unless flag 0x8 set or already confirmed: plays cancel SE (if flag 0x400 clear) and sets flag 0x4. */
void port_TWindowMenuStringLayout_OnCancel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if ((g_u16(ctx, self + STRLAY_FLAGS) & 0x8) == 0) {
        if (guest_call(ctx, PSO3_TWindowMenuStringLayout_IsConfirmed, self) == 0) {
            if ((g_u16(ctx, self + STRLAY_FLAGS) & 0x400) == 0)
                guest_call(ctx, PSO3_SE_Play_80130608, 0x00051426u /* lis 5; addi 0x1426 */, 0, 0, 0);
            g_w16(ctx, self + STRLAY_FLAGS, (u16)(g_u16(ctx, self + STRLAY_FLAGS) | 4));
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802F7258 PSO3_TWindowMenuStringLayout_ClampScrollToView (27 instructions). Builds a (min,max) scroll range and clamps via Float_ClampGap when +0x88 is set. */
void port_TWindowMenuStringLayout_ClampScrollToView(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[4] = self;
    if (g_u32(ctx, self + STRLAY_MEMBER_B) != 0) {
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x2FF4) /* f32 0.0 */);
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x2FF0) /* f32 20.0 */);
        write_f32(ctx, sp + STK_RANGE_MIN, ctx->fpr[1]);
        set_fpr(ctx, 1, g_f32(ctx, self + STRLAY_VIEW_TOP));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[0]));
        write_f32(ctx, sp + STK_RANGE_MAX, ctx->fpr[1]);
        if (g_u32(ctx, self + STRLAY_MEMBER_A) != 0) {
            set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x2FEC) /* f32 6.0 */);
            set_fpr(ctx, 0, (float)(ctx->fpr[1] - ctx->fpr[0]));
            write_f32(ctx, sp + STK_RANGE_MAX, ctx->fpr[0]);
        }
        guest_call(ctx, PSO3_Float_ClampGap, g_u32(ctx, self + STRLAY_MEMBER_B), self + STRLAY_SCROLL_PAIR, sp + STK_RANGE_MIN);
    }
    port_frame_leave(ctx, 0x10);
}

/* TWindow fields (named in readability round 3). */
enum {
    WINDOW_ENTRY_COUNT = 0x76,   /* s16 entries filled so far (height = count * 20) */
    WINDOW_FLAGS = 0x30,   /* u32 window flags (0x40 = scroll helper / extra margin) */
    WINDOW_TARGET_W = 0x3C,   /* f32 target width */
    WINDOW_TARGET_Y = 0x40,   /* f32 y the window animates to (bottom edge) */
    WINDOW_CONTENT_H = 0x80,   /* f32 summed content height */
};

/** 802F7388 PSO3_TWindow_SyncRectFromTarget_Thunk (30 instructions). Computes a height from the s16 at 0x76 (times 20, minus constants, plus one when flag 0x40 is set), stores f1/rect values at 0x3C/0x40/0x80 and calls TWindow_SyncRectFromTarget. */
void port_TWindow_SyncRectFromTarget_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const double arg1 = ctx->fpr[1];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 hi = CAE_INT_TO_DOUBLE_HI;
    const double bias = read_f64(ctx, G_INT_BIAS_AUCTION /* lis -0x7fbd; addi -0x3c00 */);
    set_fpr(ctx, 3, bias);
    const s32 h = (s32)(s16)g_u16(ctx, self + WINDOW_ENTRY_COUNT) * 0x14;
    const u32 flags = g_u32(ctx, self + WINDOW_FLAGS);
    g_w32(ctx, sp + STK_CONV_HI, hi);
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x2FE0) /* f32 2.0 */);
    const u32 low = (u32)h ^ 0x80000000u;
    g_w32(ctx, sp + STK_CONV_LO, low);
    set_fpr(ctx, 2, read_f64(ctx, sp + STK_CONV_HI));
    set_fpr(ctx, 2, (float)(ctx->fpr[2] - ctx->fpr[3]));
    set_fpr(ctx, 2, (float)(ctx->fpr[2] - ctx->fpr[0]));
    if (flags & 0x40) {
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x2FEC) /* f32 6.0 */);
        set_fpr(ctx, 2, (float)(ctx->fpr[2] + ctx->fpr[0]));
    }
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x2FF0) /* f32 20.0 */);
    write_f32(ctx, self + WINDOW_TARGET_W, arg1);
    set_fpr(ctx, 0, (float)(ctx->fpr[0] + ctx->fpr[2]));
    write_f32(ctx, self + WINDOW_TARGET_Y, ctx->fpr[0]);
    write_f32(ctx, self + WINDOW_CONTENT_H, ctx->fpr[2]);
    guest_call(ctx, PSO3_TWindow_SyncRectFromTarget_8014E8F0, self, low, 0x80430000u /* lis -0x7fbd */, (u32)h);
    port_frame_leave(ctx, 0x10);
}

/** 802F7B50 PSO3_TWindowMenuStringLayout_Dtor (29 instructions). If self: resets vtable 0x18, frees members 0x88 and 0x84, calls ChatBalloonBase_Dtor(self, 0), frees self when (s16)arg4 > 0; returns self. */
void port_TWindowMenuStringLayout_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowMenuStringLayout);
        guest_call(ctx, PSO3_SysFree_Thunk30, g_u32(ctx, self + STRLAY_MEMBER_B), 1);
        guest_call(ctx, PSO3_SysFreeAndFree3, g_u32(ctx, self + STRLAY_MEMBER_A), 1);
        guest_call(ctx, PSO3_TChatBalloonBase_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802FB3EC PSO3_TCCAeEffLoadingBase_Dtor (22 instructions). Sets vtable, base dtor, frees self when flag s16 > 0. */
void port_TCCAeEffLoadingBase_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCCAeEffLoadingBase);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TCCAeEffLoadingBase fields (named in readability round 3). */
enum {
    EFFLOAD_FADE_OBJ = 0x20,   /* -> fade object (0x4C bytes) created lazily, cleared by ctor */
    EFFLOAD_FADE_TIME = 0x24,   /* u32 fade-in length passed to UiFade_Start (ctor argument 5) */
    EFFLOAD_STATE = 0x1C,   /* s32 state: 0 start fade-in, 1 run, 2 fade-out, 3 delete */
    EFFLOAD_MIX_COLOR = 0x38,   /* rgba copy of G_EFFLOAD_MIX, source of the current colour */
    EFFLOAD_COLOR = 0x28,   /* current rgba colour object (r,g,b floats at +0x2C..+0x34) */
};

/** 802FB444 PSO3_TCCAeEffLoadingBase_Ctor (29 instructions). TObject ctor, sets vtable 0x18, fields, and copies two RGBA values into 0x38 and 0x28. */
void port_TCCAeEffLoadingBase_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4, arg5);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCCAeEffLoadingBase);
    g_w32(ctx, self + 0, g_u32(ctx, G_TCCAE_EFF_LOADING_BASE_VTABLE_PTR));
    g_w32(ctx, self + EFFLOAD_FADE_OBJ, 0);
    g_w32(ctx, self + EFFLOAD_FADE_TIME, arg5);
    g_w32(ctx, self + EFFLOAD_STATE, 0);
    const u32 tmp = guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, self + EFFLOAD_MIX_COLOR, G_EFFLOAD_MIX /* lis -0x7fbd; addi -0x3948 */);
    guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, self + EFFLOAD_COLOR, tmp);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802FB500 PSO3_AePackage_CreateWithAllocAlt (24 instructions). Deletes the old global package, allocates 0x5C bytes and constructs a new one into the global. */
void port_AePackage_CreateWithAllocAlt(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 old = g_u32(ctx, G_AE_EFF_LOADING_ON_8057E3C8);
    ctx->gpr[3] = old;
    if (old != 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, old);
        g_w32(ctx, G_AE_EFF_LOADING_ON_8057E3C8, 0);
    }
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x5C);
    ctx->gpr[0] = obj;
    if (obj != 0) {
        const u32 r5 = g_u32(ctx, GUEST_R2 - 0x2F90);
        obj = guest_call(ctx, PSO3_AePackage_Ctor, obj, 0, r5, 1);
        ctx->gpr[0] = obj;
    }
    g_w32(ctx, G_AE_EFF_LOADING_ON_8057E3C8, obj);
    port_frame_leave(ctx, 0x10);
}

/** 803073E8 PSO3_TAeStartRepLayer_Dtor (22 instructions). Sets the vtable (0x804881D8) at 0x18, runs TObject_Dtor and frees self when flags > 0; returns self. */
void port_TAeStartRepLayer_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAeStartRepLayer);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}
