/* Batch95 readable ports: 2026-11-10 recordings audit (menus and UI) (pso_ep3_ports_batch95.md). */
#include "port.h"

/* Field offsets of the game objects touched below (names follow the PSO3_ class names). */
enum {
    OBJ_VTABLE = 0x18,                  /* every TObject: vtable pointer */
    /* TMainCursor */
    MAINCURSOR_LIST = 0x60, MAINCURSOR_SUB446C9C = 0x4C, MAINCURSOR_SUB = 0x24,
    /* TWindow: entry list fill counter and its limit */
    WINDOW_ENTRY_COUNT = 0x76, WINDOW_ENTRY_LIMIT = 0x7A,
    /* TEffIndirectCtrl */
    EFFIND_TEX_BUF = 0x1C, EFFIND_INFO = 0x20, EFFIND_INFO_INDEX = 0x24,
    EFFIND_PARAM_3C = 0x3C, EFFIND_PARAM_40 = 0x40, EFFIND_MOTION_A = 0x48, EFFIND_MOTION_B = 0x4C,
    EFFIND_INFO_BYTE6 = 6,              /* byte 6 of the info record */
    /* TAdChrSelASlotGC: counter, state, loader and one message window per wait state */
    ADCHRSEL_TIMER = 0x1C, ADCHRSEL_STATE = 0x24, ADCHRSEL_LOADER = 0x30,
    ADCHRSEL_WIN_MSG2 = 0x58, ADCHRSEL_WIN_MSG4 = 0x5C, ADCHRSEL_WIN_MSG6 = 0x60, ADCHRSEL_WIN_MSG8 = 0x64,
    ADCHRSEL_WIN_MSGA = 0x68, ADCHRSEL_WIN_MSGC = 0x6C, ADCHRSEL_WIN_MSGE = 0x70, ADCHRSEL_WIN_MSG10 = 0x74,
    ADCHRSEL_WIN_MSG12 = 0x78, ADCHRSEL_WIN_MSG14 = 0x7C,
    /* UI object child list node */
    UINODE_NEXT = 0xC, UINODE_CHILD = 0x14,
    /* Battle object / packet / message record */
    BATTLE_MODE = 0x38, BPKT_QUEUE_POS = 0x10, BPKT_WORD8 = 8,
    MSG1E_SIZE = 1, MSG1E_TYPE = 4, MSG1E_FLAG_C = 0x0C, MSG1E_FLAG_D = 0x0D,
    /* Entry table row (stride 0x110) */
    ENTRYROW_STRIDE = 0x110, ENTRYROW_SELECT_FLAG = 0x10C,
    /* TMessageText */
    MSGTEXT_SLOT_OBJS = 0x74, MSGTEXT_SLOT_FLAGS = 0x9C, MSGTEXT_LAYER_80 = 0x80, MSGTEXT_LAYER_88 = 0x88,
    MSGTEXT_LINES_SUB = 0xA4, MSGTEXT_FIELD_34 = 0x34, MSGTEXT_FIELD_38 = 0x38, MSGTEXT_FIELD_44 = 0x44,
    VTABLE_DTOR = 8,                    /* vtable slot 2: virtual destructor */
    /* TWindowMessageScrollBar (floats) */
    SCROLLBAR_POS_70 = 0x70, SCROLLBAR_POS_88 = 0x88, SCROLLBAR_DELTA = 0x98,
    /* TFileBrowserList */
    FBLIST_SCROLL_LIST_OWNER = 0x10, FBLIST_SAVED_24 = 0x24, FBLIST_SAVED_28 = 0x28,
    FBLIST_LIST = 0x68, FBLIST_PATH_STACK = 0x88,
    /* TWindowMenuStringLayout */
    MENUSTR_FLAGS = 0x74, MENUSTR_WIDGET = 0x84,
    /* stack slots */
    STK_MOTION_A_HI = 8, STK_MOTION_A_LO = 0xC, STK_MOTION_B_HI = 0x10, STK_MOTION_B_LO = 0x14,
    STK_MSG1E = 8, STK_MSG1E_WORD8 = 0x10
};

/* Data and globals */
#define TEXT_MARKUP_TABLE     G_QOP_TABLE   /* 8-byte entries: { u32, handler } */
#define TEXT_MARKUP_BUFFER    G_TEXT_MARKUP_BUFFER   /* global markup text buffer */
#define TEXT_MARKUP_BUFFER_HI G_TEXT_MARKUP_BUFFER_HI
#define G_TEXT_MARKUP_BASE    G_TEXT_MARKUP_BASE_8057CA10   /* base the script position is added to */
#define G_RULE_SLOT_WIDGET    G_RULE_SLOT_WIDGET_8057DCB8   /* battle prep rule slot widget (singleton) */
#define G_SCROLLBAR_WINDOW    G_SCROLLBAR_WINDOW_8057DD90   /* shared scroll bar window */
#define G_MESSAGE_PAGE        G_MESSAGE_PAGE_8057DD8C   /* shared message page */
#define G_FILE_SELECT_MENU    SMALL_DATA(-0x3DB0)   /* TCCAdAeSinglePlyFileSelect singleton */
#define G_AE_EFF_LOADING_ON   G_AE_EFF_LOADING_ON_8057E3C8   /* nonzero while the loading effect runs */
#define ENTRY_ROW_TABLE       G_ENTRY_ROW_TABLE
#define ENTRY_ID_TABLE        G_ENTRY_ID_TABLE   /* s16 id per index */
#define STATUS_PANEL_TABLE    G_STATUS_PANEL_TABLE   /* cached TCCAdObjChrPlayer per slot */
#define WINDOW_OBJ_SINGLE_A   G_WINDOW_OBJ_SINGLE_A
#define WINDOW_OBJ_SINGLE_B   G_WINDOW_OBJ_SINGLE_B
#define WINDOW_TEXT_A         G_WINDOW_TEXT_A
#define WINDOW_TEXT_B         G_WINDOW_TEXT_B
#define CONST_F32_0_0_A       (GUEST_R2 - 0x3B20)   /* f32 0.0 */
#define CONST_F32_0_0_B       (GUEST_R2 - 0x3838)   /* f32 0.0: "no pending scroll" */

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }


/** 8009ABDC PSO3_TMainCursor_Dtor (32 instructions). Destroys the cursor's sub-objects and frees it when arg4 > 0. */
void port_TMainCursor_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TMainCursor);
        guest_call(ctx, PSO3_TMainCursor_List_Dtor, self + MAINCURSOR_LIST, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_TMainCursor_Sub446c9c_Dtor, self + MAINCURSOR_SUB446C9C, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_TMainCursor_Sub_Dtor, self + MAINCURSOR_SUB, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800FF054 PSO3_TextMarkup_ParseTag_Thunk (33 instructions). Reads the text stream, parsing '<' tags and copying other bytes, until the stream test says stop. */
void port_TextMarkup_ParseTag_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = arg4;
    guest_call(ctx, PSO3_Global_SetStreamB, self, arg4);
    /* Copy bytes to the output; "<" starts a tag, a stray ">" hangs exactly like the original. */
    while (guest_call(ctx, PSO3_Global_Test54b0) == 0) {
        const u32 raw = guest_call(ctx, PSO3_Stream_ReadByte2);
        const s32 c = (s8)raw;
        if (c == 0x3C) {
            guest_call(ctx, PSO3_TextMarkup_ParseTag, raw, ctx->gpr[4]);
        } else if (c == 0x3E) {
            for (;;) { }   /* original: b self (infinite loop) */
        } else {
            guest_call(ctx, PSO3_Stream_WriteByte, raw);
        }
    }
    guest_call(ctx, PSO3_Stream_WriteByte, 0);
    ctx->gpr[3] = arg4;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80109CE8 PSO3_TextMarkup_MeasureAndParse_Thunk (22 instructions). Parses markup into the global buffer, then calls the handler stored in the table entry for the index. */
void port_TextMarkup_MeasureAndParse_Thunk(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 entry = TEXT_MARKUP_TABLE + (index << 3);
    ctx->gpr[31] = g_u32(ctx, entry + 4);
    guest_call(ctx, PSO3_TextMarkup_MeasureAndParse, TEXT_MARKUP_BUFFER, TEXT_MARKUP_BUFFER_HI, entry);
    const u32 method = ctx->gpr[31];
    ctx->gpr[12] = method; ctx->ctr = method;
    guest_call(ctx, method, TEXT_MARKUP_BUFFER);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8010A1D4 PSO3_TextMarkup_MeasureAndParse (24 instructions). Parses the markup string at the global buffer and advances the offset past it. */
void port_TextMarkup_MeasureAndParse(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = arg3;
    const u32 len = guest_call(ctx, SDK_strlen, g_u32(ctx, G_TEXT_MARKUP_BASE) + g_u32(ctx, G_QOPC_SCRIPT_POS));
    ctx->gpr[31] = len;
    guest_call(ctx, PSO3_TextMarkup_ParseTag_Thunk, g_u32(ctx, G_TEXT_MARKUP_BASE) + g_u32(ctx, G_QOPC_SCRIPT_POS), arg3);
    ctx->gpr[3] = len + g_u32(ctx, G_QOPC_SCRIPT_POS);
    g_w32(ctx, G_QOPC_SCRIPT_POS, ctx->gpr[3] + 1);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8016DBC8 PSO3_TWindow_SetOwnedStrFromEntry (23 instructions). Appends an owned string to the next entry while the count is below the limit. */
void port_TWindow_SetOwnedStrFromEntry(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = arg4;
    ctx->gpr[29] = self;
    ctx->gpr[31] = arg5;
    const s32 index = g_s16(ctx, self + WINDOW_ENTRY_COUNT);                 /* lha r4, 0x76(r3): GetEntry's index argument */
    if (index < g_s16(ctx, self + WINDOW_ENTRY_LIMIT)) {
        const u32 entry = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, (u32)index);
        guest_call(ctx, PSO3_WEntry_SetOwnedStr_Thunk3, entry, arg4, arg5);
        const u32 count = (u32)(s32)g_s16(ctx, self + WINDOW_ENTRY_COUNT);
        ctx->gpr[3] = count;
        g_w16(ctx, self + WINDOW_ENTRY_COUNT, (u16)(count + 1));
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80196760 PSO3_TEffIndirectCtrl_RefreshTextureB (32 instructions). Re-uploads the texture, updates the sine motion with truncated floats, flushes 0x1000 bytes. */
void port_TEffIndirectCtrl_RefreshTextureB(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    const u32 info = guest_call(ctx, PSO3_TEffIndirectCtrl_GetInfoPtr, g_u8(ctx, self + EFFIND_INFO_INDEX));
    guest_call(ctx, PSO3_TEffIndirectCtrl_UploadTexture, self, info);
    set_fpr(ctx, 1, g_f32(ctx, self + EFFIND_MOTION_A));
    set_fpr(ctx, 0, g_f32(ctx, self + EFFIND_MOTION_B));
    u64 motion_a_bits = 0, motion_b_bits = 0;
    if (ppc_fctiw(ctx, ctx->fpr[1], true, &motion_a_bits)) { union { u64 u; double d; } x = { motion_a_bits }; ctx->fpr[1] = x.d; }
    else { union { double d; u64 u; } x = { ctx->fpr[1] }; motion_a_bits = x.u; }
    const u32 r8 = g_u32(ctx, self + EFFIND_INFO);
    if (ppc_fctiw(ctx, ctx->fpr[0], true, &motion_b_bits)) { union { u64 u; double d; } x = { motion_b_bits }; ctx->fpr[0] = x.d; }
    else { union { double d; u64 u; } x = { ctx->fpr[0] }; motion_b_bits = x.u; }
    const u32 r3 = g_u32(ctx, self + EFFIND_TEX_BUF);
    const u32 r6 = g_u32(ctx, self + EFFIND_PARAM_3C);
    g_w32(ctx, sp + STK_MOTION_A_HI, (u32)(motion_a_bits >> 32)); g_w32(ctx, sp + STK_MOTION_A_LO, (u32)motion_a_bits);
    const u32 r7 = g_u32(ctx, self + EFFIND_PARAM_40);
    g_w32(ctx, sp + STK_MOTION_B_HI, (u32)(motion_b_bits >> 32)); g_w32(ctx, sp + STK_MOTION_B_LO, (u32)motion_b_bits);
    const u32 r4 = g_u32(ctx, sp + STK_MOTION_A_LO);
    const u32 r5 = g_u32(ctx, sp + STK_MOTION_B_LO);
    const u32 r8b = g_u8(ctx, r8 + EFFIND_INFO_BYTE6);
    guest_call(ctx, PSO3_Obj_UpdateSineMotionAlt2, r3, r4, r5, r6, r7, r8b);
    guest_call(ctx, SDK_DCFlushRange, g_u32(ctx, self + EFFIND_TEX_BUF), 0x1000);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801AC9E4 PSO3_TWindowPartyStatus_Create (21 instructions). Allocates 0x64 bytes and constructs the window with a 2-bit value derived from a global and the argument. */
void port_TWindowPartyStatus_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 glob = g_u32(ctx, G_GAME_HUD_SEAT);
    ctx->gpr[31] = (glob + (arg + 1)) & 3;
    const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x64, glob);
    u32 result = mem;
    if (mem) result = guest_call(ctx, PSO3_TWindowPartyStatus_Ctor, mem, ctx->gpr[31]);
    ctx->gpr[3] = result;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801AD730 PSO3_TAdChrSelASlotGC_WaitLoaderMsg12 (34 instructions). Closes the message window once the loader state passes 11, else opens message 0x12. */
void port_TAdChrSelASlotGC_WaitLoaderMsg12(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Step 1: ask the loader how far it is. */
    const u32 state = guest_call(ctx, PSO3_TAdChrSelASlotGC_Loader_GetState, g_u32(ctx, self + ADCHRSEL_LOADER));
    /* Step 2: loader is past this stage - close our message window and advance the state. Otherwise
       open the message window once the timer has run long enough. */
    if ((s32)state > 0xB) {
        const u32 win = g_u32(ctx, self + ADCHRSEL_WIN_MSG12);
        ctx->gpr[3] = win;
        if (win != 0) {
            guest_call(ctx, PSO3_Window_Close, win);
            g_w32(ctx, self + ADCHRSEL_WIN_MSG12, 0);
        }
        g_w32(ctx, self + ADCHRSEL_STATE, 0xC);
    } else if ((s32)g_u32(ctx, self + ADCHRSEL_TIMER) > 0xA && g_u32(ctx, self + ADCHRSEL_WIN_MSG12) == 0) {
        const u32 win = guest_call(ctx, PSO3_TAdChrSelASlotGC_CreateMessageWindow, self, 0, 0x12);
        g_w32(ctx, self + ADCHRSEL_WIN_MSG12, win);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801AD7B8 PSO3_TAdChrSelASlotGC_WaitLoaderMsg14 (34 instructions). Closes message window 0x7C when loader state > 10 (state 11), else creates it once ready. */
void port_TAdChrSelASlotGC_WaitLoaderMsg14(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[3] = g_u32(ctx, self + ADCHRSEL_LOADER);
    if ((s32)guest_call(ctx, PSO3_TAdChrSelASlotGC_Loader_GetState) > 0xA) {
        ctx->gpr[3] = g_u32(ctx, self + ADCHRSEL_WIN_MSG14);
        if (ctx->gpr[3] != 0) {
            guest_call(ctx, PSO3_Window_Close, ctx->gpr[3]);
            g_w32(ctx, self + ADCHRSEL_WIN_MSG14, 0);
        }
        g_w32(ctx, self + ADCHRSEL_STATE, 0xB);
    } else if ((s32)g_u32(ctx, self + ADCHRSEL_TIMER) > 0xF && g_u32(ctx, self + ADCHRSEL_WIN_MSG14) == 0) {
        ctx->gpr[3] = guest_call(ctx, PSO3_TAdChrSelASlotGC_CreateMessageWindow, self, 0, 0x14);
        g_w32(ctx, self + ADCHRSEL_WIN_MSG14, ctx->gpr[3]);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801AD840 PSO3_TAdChrSelASlotGC_WaitLoaderMsg10 (34 instructions). Closes or creates the message window depending on the loader state. */
void port_TAdChrSelASlotGC_WaitLoaderMsg10(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const u32 state = guest_call(ctx, PSO3_TAdChrSelASlotGC_Loader_GetState, g_u32(ctx, self + ADCHRSEL_LOADER));
    if ((s32)state > 8) {
        ctx->gpr[3] = g_u32(ctx, self + ADCHRSEL_WIN_MSG10);
        if (ctx->gpr[3]) {
            guest_call(ctx, PSO3_Window_Close, ctx->gpr[3]);
            g_w32(ctx, self + ADCHRSEL_WIN_MSG10, 0);
        }
        g_w32(ctx, self + ADCHRSEL_STATE, 0x0A);
    } else if ((s32)g_u32(ctx, self + ADCHRSEL_TIMER) > 0x0A && g_u32(ctx, self + ADCHRSEL_WIN_MSG10) == 0) {
        guest_call(ctx, PSO3_TAdChrSelASlotGC_CreateMessageWindow, self, 0, 0x10);
        g_w32(ctx, self + ADCHRSEL_WIN_MSG10, ctx->gpr[3]);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801AD8C8 PSO3_TAdChrSelASlotGC_WaitLoaderMsgE (34 instructions). Closes the message window once the loader state passes 7, else opens message 0xE. */
void port_TAdChrSelASlotGC_WaitLoaderMsgE(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 state = guest_call(ctx, PSO3_TAdChrSelASlotGC_Loader_GetState, g_u32(ctx, self + ADCHRSEL_LOADER));
    if ((s32)state > 7) {
        const u32 win = g_u32(ctx, self + ADCHRSEL_WIN_MSGE);
        ctx->gpr[3] = win;
        if (win != 0) {
            guest_call(ctx, PSO3_Window_Close, win);
            g_w32(ctx, self + ADCHRSEL_WIN_MSGE, 0);
        }
        g_w32(ctx, self + ADCHRSEL_STATE, 9);
    } else if ((s32)g_u32(ctx, self + ADCHRSEL_TIMER) > 0xA && g_u32(ctx, self + ADCHRSEL_WIN_MSGE) == 0) {
        const u32 win = guest_call(ctx, PSO3_TAdChrSelASlotGC_CreateMessageWindow, self, 0, 0xE);
        g_w32(ctx, self + ADCHRSEL_WIN_MSGE, win);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801AD950 PSO3_TAdChrSelASlotGC_WaitLoaderMsgC (34 instructions). Same as Msg14 for window 0x6C: state > 6 closes it and sets 8, else creates it. */
void port_TAdChrSelASlotGC_WaitLoaderMsgC(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[3] = g_u32(ctx, self + ADCHRSEL_LOADER);
    if ((s32)guest_call(ctx, PSO3_TAdChrSelASlotGC_Loader_GetState) > 6) {
        ctx->gpr[3] = g_u32(ctx, self + ADCHRSEL_WIN_MSGC);
        if (ctx->gpr[3] != 0) {
            guest_call(ctx, PSO3_Window_Close, ctx->gpr[3]);
            g_w32(ctx, self + ADCHRSEL_WIN_MSGC, 0);
        }
        g_w32(ctx, self + ADCHRSEL_STATE, 8);
    } else if ((s32)g_u32(ctx, self + ADCHRSEL_TIMER) > 0xA && g_u32(ctx, self + ADCHRSEL_WIN_MSGC) == 0) {
        ctx->gpr[3] = guest_call(ctx, PSO3_TAdChrSelASlotGC_CreateMessageWindow, self, 0, 0xC);
        g_w32(ctx, self + ADCHRSEL_WIN_MSGC, ctx->gpr[3]);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801AD9D8 PSO3_TAdChrSelASlotGC_WaitLoaderMsgA (34 instructions). Closes or creates the message window depending on the loader state. */
void port_TAdChrSelASlotGC_WaitLoaderMsgA(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const u32 state = guest_call(ctx, PSO3_TAdChrSelASlotGC_Loader_GetState, g_u32(ctx, self + ADCHRSEL_LOADER));
    if ((s32)state > 5) {
        ctx->gpr[3] = g_u32(ctx, self + ADCHRSEL_WIN_MSGA);
        if (ctx->gpr[3]) {
            guest_call(ctx, PSO3_Window_Close, ctx->gpr[3]);
            g_w32(ctx, self + ADCHRSEL_WIN_MSGA, 0);
        }
        g_w32(ctx, self + ADCHRSEL_STATE, 7);
    } else if ((s32)g_u32(ctx, self + ADCHRSEL_TIMER) > 0x0A && g_u32(ctx, self + ADCHRSEL_WIN_MSGA) == 0) {
        guest_call(ctx, PSO3_TAdChrSelASlotGC_CreateMessageWindow, self, 0, 0x0A);
        g_w32(ctx, self + ADCHRSEL_WIN_MSGA, ctx->gpr[3]);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801ADA60 PSO3_TAdChrSelASlotGC_WaitLoaderMsg8 (34 instructions). Closes the message window once the loader is past state 4, otherwise opens it after a delay. */
void port_TAdChrSelASlotGC_WaitLoaderMsg8(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 state = guest_call(ctx, PSO3_TAdChrSelASlotGC_Loader_GetState, g_u32(ctx, self + ADCHRSEL_LOADER));
    if ((s32)state > 4) {
        const u32 win = g_u32(ctx, self + ADCHRSEL_WIN_MSG8);
        ctx->gpr[3] = win;
        if (win) {
            guest_call(ctx, PSO3_Window_Close, win);
            g_w32(ctx, self + ADCHRSEL_WIN_MSG8, 0);
        }
        g_w32(ctx, self + ADCHRSEL_STATE, 6);
    } else if ((s32)g_u32(ctx, self + ADCHRSEL_TIMER) > 10 && g_u32(ctx, self + ADCHRSEL_WIN_MSG8) == 0) {
        const u32 win = guest_call(ctx, PSO3_TAdChrSelASlotGC_CreateMessageWindow, self, 0, 8);
        g_w32(ctx, self + ADCHRSEL_WIN_MSG8, win);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801ADAE8 PSO3_TAdChrSelASlotGC_WaitLoaderMsg6 (34 instructions). When the loader state is past 3 closes the message window and sets state 5; otherwise opens message window 6 after counter > 10. */
void port_TAdChrSelASlotGC_WaitLoaderMsg6(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 state = guest_call(ctx, PSO3_TAdChrSelASlotGC_Loader_GetState, g_u32(ctx, self + ADCHRSEL_LOADER));
    if ((s32)state > 3) {
        const u32 win = g_u32(ctx, self + ADCHRSEL_WIN_MSG6);
        ctx->gpr[3] = win;
        if (win != 0) {
            guest_call(ctx, PSO3_Window_Close, win);
            g_w32(ctx, self + ADCHRSEL_WIN_MSG6, 0);
        }
        g_w32(ctx, self + ADCHRSEL_STATE, 5);
    } else if ((s32)g_u32(ctx, self + ADCHRSEL_TIMER) > 10 && g_u32(ctx, self + ADCHRSEL_WIN_MSG6) == 0) {
        const u32 win = guest_call(ctx, PSO3_TAdChrSelASlotGC_CreateMessageWindow, self, 0, 6);
        g_w32(ctx, self + ADCHRSEL_WIN_MSG6, win);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801ADB70 PSO3_TAdChrSelASlotGC_WaitLoaderMsg4 (34 instructions). Closes the message window once the loader state passes 2, else opens message 4. */
void port_TAdChrSelASlotGC_WaitLoaderMsg4(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 state = guest_call(ctx, PSO3_TAdChrSelASlotGC_Loader_GetState, g_u32(ctx, self + ADCHRSEL_LOADER));
    if ((s32)state > 2) {
        const u32 win = g_u32(ctx, self + ADCHRSEL_WIN_MSG4);
        ctx->gpr[3] = win;
        if (win != 0) {
            guest_call(ctx, PSO3_Window_Close, win);
            g_w32(ctx, self + ADCHRSEL_WIN_MSG4, 0);
        }
        g_w32(ctx, self + ADCHRSEL_STATE, 4);
    } else if ((s32)g_u32(ctx, self + ADCHRSEL_TIMER) > 0xA && g_u32(ctx, self + ADCHRSEL_WIN_MSG4) == 0) {
        const u32 win = guest_call(ctx, PSO3_TAdChrSelASlotGC_CreateMessageWindow, self, 0, 4);
        g_w32(ctx, self + ADCHRSEL_WIN_MSG4, win);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801ADBF8 PSO3_TAdChrSelASlotGC_WaitLoaderMsg2 (34 instructions). Same as Msg14 for window 0x58: state > 1 closes it and sets 3, else creates it. */
void port_TAdChrSelASlotGC_WaitLoaderMsg2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[3] = g_u32(ctx, self + ADCHRSEL_LOADER);
    if ((s32)guest_call(ctx, PSO3_TAdChrSelASlotGC_Loader_GetState) > 1) {
        ctx->gpr[3] = g_u32(ctx, self + ADCHRSEL_WIN_MSG2);
        if (ctx->gpr[3] != 0) {
            guest_call(ctx, PSO3_Window_Close, ctx->gpr[3]);
            g_w32(ctx, self + ADCHRSEL_WIN_MSG2, 0);
        }
        g_w32(ctx, self + ADCHRSEL_STATE, 3);
    } else if ((s32)g_u32(ctx, self + ADCHRSEL_TIMER) > 0xA && g_u32(ctx, self + ADCHRSEL_WIN_MSG2) == 0) {
        ctx->gpr[3] = guest_call(ctx, PSO3_TAdChrSelASlotGC_CreateMessageWindow, self, 0, 2);
        g_w32(ctx, self + ADCHRSEL_WIN_MSG2, ctx->gpr[3]);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801D9214 PSO3_TAdDialingMessageWindow_Create (20 instructions). Allocates 0x2C bytes and constructs the window. */
void port_TAdDialingMessageWindow_Create(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x2C);
    if (obj != 0) obj = guest_call(ctx, PSO3_TAdDialingMessageWindow_Ctor, obj, arg3, arg4);
    ctx->gpr[3] = obj;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80215C04 PSO3_TCAeFrmPlayer_Create (20 instructions). Allocates 0xDC bytes and runs the constructor on them; returns the object or null. */
void port_TCAeFrmPlayer_Create(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    const u32 player = guest_call(ctx, PSO3_SysAlloc_8002C654, 0xDC);
    u32 result = player;
    if (player != 0) result = guest_call(ctx, PSO3_TCAeFrmPlayer_Ctor, player, arg3, arg4);
    ctx->gpr[3] = result;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80215FDC PSO3_TCAeLayWinLose_Create (20 instructions). Allocates 0xE4 bytes and constructs the object. */
void port_TCAeLayWinLose_Create(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0xE4);
    if (obj != 0) obj = guest_call(ctx, PSO3_TCAeLayWinLose_Ctor, obj, arg3, arg4);
    ctx->gpr[3] = obj;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80218570 PSO3_UIObject_SetFlag0x10ViaThunk2 (20 instructions). Walks the child list at node+0x14 (next at +0xC), setting flag 0x10 on each and recursing into it. */
void port_UIObject_SetFlag0x10ViaThunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    u32 node = g_u32(ctx, arg4 + UINODE_CHILD);
    ctx->gpr[31] = node;
    while (node != 0) {
        guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, node);
        guest_call(ctx, PSO3_UIObject_SetFlag0x10ViaThunk2, self, node);
        node = g_u32(ctx, node + UINODE_NEXT);
        ctx->gpr[31] = node;
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80241624 PSO3_BattleMsg1E_InitSendAndResume (35 instructions). If the local player may control the battle, byte-swaps the packet, optionally resumes the queue, builds and sends a battle event packet. */
void port_BattleMsg1E_InitSendAndResume(CPUState* ctx) {
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[29] = self;
    ctx->gpr[30] = pkt;
    if (guest_call(ctx, PSO3_Battle_CanLocalControl, self, pkt) != 0) {
        u32 code = 0;
        if (g_u8(ctx, self + BATTLE_MODE) != 3) code = (u32)-0x5D;
        ctx->gpr[31] = code;
        guest_call(ctx, PSO3_ByteSwap16At2And16Alt55, pkt);
        if (code == 0)
            guest_call(ctx, PSO3_Battle_ResumeQueueAndPublish, self, (u32)(s32)g_s16(ctx, pkt + BPKT_QUEUE_POS));
        /* Build the type 0x1E event record on the stack and send it. */
        guest_call(ctx, PSO3_BattleMsg1E_Init, sp + STK_MSG1E);
        g_w32(ctx, sp + STK_MSG1E_WORD8, g_u32(ctx, pkt + BPKT_WORD8));
        guest_call(ctx, PSO3_Pkt_ByteSwapHdr16_32, sp + STK_MSG1E);
        guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, self, sp + STK_MSG1E);
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 80242EF4 PSO3_BattleMsg1E_Init (19 instructions). Initializes a battle message record (type 0x1E). */
void port_BattleMsg1E_Init(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_GetGlobalByte6CCC_8023D9C8);
    g_w8(ctx, self + MSG1E_TYPE, 0x1E);
    g_w8(ctx, self + MSG1E_SIZE, 4);
    g_w8(ctx, self + MSG1E_FLAG_C, 0);
    g_w8(ctx, self + MSG1E_FLAG_D, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802562EC PSO3_TCAeFrmTaisenShikou_Create (20 instructions). Allocates 0xE0 bytes and runs the constructor. */
void port_TCAeFrmTaisenShikou_Create(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0xE0);
    if (obj) obj = guest_call(ctx, PSO3_TCAeFrmTaisenShikou_Ctor, obj, arg3, arg4);
    ctx->gpr[3] = obj;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802629A4 PSO3_TCAeLayRader_Create (20 instructions). Allocates 0xF8 bytes and constructs the radar layer with the two arguments. */
void port_TCAeLayRader_Create(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    const u32 mem = guest_call(ctx, PSO3_SysAlloc_8002C654, 0xF8);
    u32 result = mem;
    if (mem) result = guest_call(ctx, PSO3_TCAeLayRader_Ctor, mem, arg3, arg4);
    ctx->gpr[3] = result;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8026B3A8 PSO3_TCAeFrm_CreateFromSysAlloc2 (20 instructions). Allocates 0x1F8 bytes and constructs the frame in them; returns the object or null. */
void port_TCAeFrm_CreateFromSysAlloc2(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x1F8);
    if (obj) obj = guest_call(ctx, PSO3_TCAeFrm_CreateThunk2, obj, arg3, arg4);
    ctx->gpr[3] = obj;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8028A2A4 PSO3_TWindow_Entry_IsSelectableEither (33 instructions). Picks IsSelectableA or IsSelectableB for the entry depending on a per-index flag in the table. */
void port_TWindow_Entry_IsSelectableEither(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 win = g_u32(ctx, G_RULE_SLOT_WIDGET);
    if (win != 0) {
        const u32 row = ENTRY_ROW_TABLE + index * ENTRYROW_STRIDE;
        const u32 idTable = ENTRY_ID_TABLE;
        const u32 id = (u32)(s32)(s16)g_u32(ctx, idTable + (index << 2));
        if (g_u32(ctx, row + ENTRYROW_SELECT_FLAG) != 0)
            guest_call(ctx, PSO3_TWindow_Entry_IsSelectableA, win, id, (u32)-1);
        else
            guest_call(ctx, PSO3_TWindow_Entry_IsSelectableB, win, id, win);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8028AC40 PSO3_TWindow_OpenWithSE_Thunk2 (22 instructions). Builds the rule slot widget once, otherwise resets its flags and reopens the window. */
void port_TWindow_OpenWithSE_Thunk2(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 obj = g_u32(ctx, G_RULE_SLOT_WIDGET);
    ctx->gpr[3] = obj;
    if (obj == 0) {
        guest_call(ctx, PSO3_BattlePrep_BuildRuleSlotWidget, obj);
    } else {
        guest_call(ctx, PSO3_Widget_SetByte18AndRefresh_Thunk2, obj);
        guest_call(ctx, PSO3_Object_Clear74Bits, g_u32(ctx, G_RULE_SLOT_WIDGET));
        guest_call(ctx, PSO3_Object_Clear74Bits678, g_u32(ctx, G_RULE_SLOT_WIDGET));
        guest_call(ctx, PSO3_Object_Clear74Bits567, g_u32(ctx, G_RULE_SLOT_WIDGET));
        guest_call(ctx, PSO3_TWindow_OpenWithSE, g_u32(ctx, G_RULE_SLOT_WIDGET));
    }
    ctx->gpr[3] = g_u32(ctx, G_RULE_SLOT_WIDGET);
    port_frame_leave(ctx, 0x10);
}

/** 80291758 PSO3_List_ProcessSlot (22 instructions). For slot 0..4: sets clip state on the slot's object and marks slot flag at +0x9C. */
void port_List_ProcessSlot(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 slot = (s32)ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    if (slot >= 0 && slot < 5) {
        const u32 off = (u32)slot << 2;
        ctx->gpr[31] = off;
        guest_call(ctx, PSO3_AeHost_SetClipState5, g_u32(ctx, self + off + MSGTEXT_SLOT_OBJS));
        ctx->gpr[3] = self + off;
        g_w32(ctx, self + off + MSGTEXT_SLOT_FLAGS, 1);
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8029180C PSO3_TMessageText_AttachAndSetFlag (28 instructions). For slot 0..4: parents the slot object to self, updates its line pointer and flag, clears the slot at +0x9C. */
void port_TMessageText_AttachAndSetFlag(CPUState* ctx) {
    const u32 self = ctx->gpr[3], idx = ctx->gpr[4];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    if ((s32)idx >= 0 && (s32)idx < 5) {
        const u32 off = idx << 2;
        ctx->gpr[31] = off;
        const u32 obj = g_u32(ctx, self + off + MSGTEXT_SLOT_OBJS);
        ctx->gpr[30] = obj;
        guest_call(ctx, PSO3_TObject_SetParent, obj, self);
        guest_call(ctx, PSO3_TMessageText_GetLinePtrViaThunk3, obj);
        guest_call(ctx, PSO3_TMessageText_SetFlag58_4, obj);
        ctx->gpr[3] = self + off;
        g_w32(ctx, self + off + MSGTEXT_SLOT_FLAGS, 0);
    }
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80293E8C PSO3_TMessageText_SetFastForward_Thunk (19 instructions). Resets fast-forward, fetches the line pointer, clears two fields and sets a float constant. */
void port_TMessageText_SetFastForward_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TMessageText_SetFastForward, self, 0);
    guest_call(ctx, PSO3_TMessageText_GetLinePtrViaThunk2, self + MSGTEXT_LINES_SUB);
    set_fpr(ctx, 0, g_f32(ctx, CONST_F32_0_0_A));
    g_w32(ctx, self + MSGTEXT_FIELD_38, 0);
    g_w32(ctx, self + MSGTEXT_FIELD_34, 0);
    write_f32(ctx, self + MSGTEXT_FIELD_44, ctx->fpr[0]);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80294C0C PSO3_TMessageText_GetLinePtrViaThunk2 (19 instructions). Calls GetLinePtr_Thunk2 for each line index 0..count-1. */
void port_TMessageText_GetLinePtrViaThunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    u32 i = 0;
    ctx->gpr[31] = 0;
    while ((s32)i < (s32)g_u32(ctx, self)) {
        guest_call(ctx, PSO3_TMessageText_GetLinePtr_Thunk2, self, i);
        i++;
        ctx->gpr[31] = i;
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802967A0 PSO3_TMessageText_DeleteLayers (32 instructions). Deletes the layer objects at +0x88 and +0x80 through their virtual destructors and clears the fields. */
void port_TMessageText_DeleteLayers(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    u32 layer = g_u32(ctx, self + MSGTEXT_LAYER_88);
    ctx->gpr[3] = layer;
    if (layer) {
        const u32 vt = g_u32(ctx, layer);
        const u32 method = g_u32(ctx, vt + VTABLE_DTOR);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, layer, 1);
        g_w32(ctx, self + MSGTEXT_LAYER_88, 0);
    }
    layer = g_u32(ctx, self + MSGTEXT_LAYER_80);
    ctx->gpr[3] = layer;
    if (layer) {
        const u32 vt = g_u32(ctx, layer);
        const u32 method = g_u32(ctx, vt + VTABLE_DTOR);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, layer, 1);
        g_w32(ctx, self + MSGTEXT_LAYER_80, 0);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8029CFB8 PSO3_TCCRuleSelectMenu_New (20 instructions). Allocates 0x3B0 bytes and constructs the menu. */
void port_TCCRuleSelectMenu_New(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    u32 menu = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x3B0);
    if (menu != 0) menu = guest_call(ctx, PSO3_TCCRuleSelectMenu_Ctor, menu, arg3, arg4);
    ctx->gpr[3] = menu;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8029D090 PSO3_TCCRuleSelectMenu_Dtor (24 instructions). Destructor: resets the vtable, closes windows, runs the base dtor and frees when flagged. */
void port_TCCRuleSelectMenu_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCCRuleSelectMenu);
        guest_call(ctx, PSO3_TCCRuleSelectMenu_CloseWindows, self);
        guest_call(ctx, PSO3_TCCMenuSeqBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802A6728 PSO3_AdStatusPanel_GetOrCreate (35 instructions). Lazily creates the status panel object cached in table 0x8047FEC0[arg6] and returns it. */
void port_AdStatusPanel_GetOrCreate(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6], a7 = ctx->gpr[7], a8 = ctx->gpr[8];
    const u32 old24 = ctx->gpr[24], old25 = ctx->gpr[25], old26 = ctx->gpr[26], old27 = ctx->gpr[27];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 tab = STATUS_PANEL_TABLE;
    const u32 off = a6 << 2;
    ctx->gpr[24] = a3; ctx->gpr[25] = a4; ctx->gpr[26] = a5; ctx->gpr[27] = a6;
    ctx->gpr[28] = a7; ctx->gpr[29] = a8; ctx->gpr[30] = off; ctx->gpr[31] = tab;
    if (g_u32(ctx, tab + off) == 0) {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x190);
        if (obj) obj = guest_call(ctx, PSO3_TCCAdObjChrPlayer_InitMotionAndCtor, obj, a3, a4, a5, a6, a7, a8);
        g_w32(ctx, tab + off, obj);
    }
    ctx->gpr[3] = g_u32(ctx, tab + off);
    ctx->gpr[24] = old24; ctx->gpr[25] = old25; ctx->gpr[26] = old26; ctx->gpr[27] = old27;
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 802A99E0 PSO3_TWindow_ResetAndAddLine (30 instructions). Lazily creates the shared scroll bar window, then adds a line (flags|0x80) and resets it. */
void port_TWindow_ResetAndAddLine(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg5;
    ctx->gpr[31] = arg6;
    /* Create the shared scroll bar window on first use. */
    if (g_u32(ctx, G_SCROLLBAR_WINDOW) == 0) {
        const u32 scroll_bar = guest_call(ctx, PSO3_TWindowMessageScrollBar_Create, arg3, arg4, 0, 0x1E);
        g_w32(ctx, G_SCROLLBAR_WINDOW, scroll_bar);
    }
    /* Add the line with the 0x80 flag, then reset the window state. */
    u32 scroll_bar = g_u32(ctx, G_SCROLLBAR_WINDOW);
    ctx->gpr[3] = scroll_bar;
    if (scroll_bar != 0) {
        guest_call(ctx, PSO3_TWindow_AddLine, scroll_bar, arg5, arg6 | 0x80);
        guest_call(ctx, PSO3_TWindow_ResetLines, g_u32(ctx, G_SCROLLBAR_WINDOW));
        guest_call(ctx, PSO3_TWindowBase_GetEntry_Thunk, g_u32(ctx, G_SCROLLBAR_WINDOW));
        guest_call(ctx, PSO3_Object_InitFloats70, g_u32(ctx, G_SCROLLBAR_WINDOW));
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802A9A58 PSO3_TWindow_ResetAndAddLine_Thunk (29 instructions). Calls ResetAndAddLine with one of two global window objects chosen by a flag. */
void port_TWindow_ResetAndAddLine_Thunk(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    if ((s32)g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) == 0) {
        guest_call(ctx, PSO3_TWindow_ResetAndAddLine,
                   WINDOW_OBJ_SINGLE_A,
                   WINDOW_TEXT_A, arg3, arg4);
    } else {
        guest_call(ctx, PSO3_TWindow_ResetAndAddLine,
                   WINDOW_OBJ_SINGLE_B,
                   WINDOW_TEXT_B, arg3, arg4);
    }
    port_frame_leave(ctx, 0x10);
}

/** 802A9B00 PSO3_TWindow_AddLine_Thunk2 (23 instructions). Lazily creates the shared message page at -0x4194(r13), then adds a line (flags | 0x80). */
void port_TWindow_AddLine_Thunk2(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg5;
    ctx->gpr[31] = arg6;
    if (g_u32(ctx, G_MESSAGE_PAGE) == 0) {
        const u32 message_page = guest_call(ctx, PSO3_TWindowMessagePage_Create_Thunk2, arg3, arg4, 1);
        g_w32(ctx, G_MESSAGE_PAGE, message_page);
    }
    ctx->gpr[3] = g_u32(ctx, G_MESSAGE_PAGE);
    if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_TWindow_AddLine, ctx->gpr[3], arg5, arg6 | 0x80);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802B520C PSO3_TWindowMessageScrollBar_ApplyScrollDelta (22 instructions). If the pending delta differs from the constant, adds it to two fields, scales it and clamps. */
void port_TWindowMessageScrollBar_ApplyScrollDelta(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    set_fpr(ctx, 2, g_f32(ctx, CONST_F32_0_0_B));
    set_fpr(ctx, 1, g_f32(ctx, self + SCROLLBAR_DELTA));
    if (!(ctx->fpr[2] == ctx->fpr[1])) {
        set_fpr(ctx, 0, g_f32(ctx, self + SCROLLBAR_POS_88));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] + ctx->fpr[1]));
        write_f32(ctx, self + SCROLLBAR_POS_88, ctx->fpr[0]);
        set_fpr(ctx, 1, g_f32(ctx, self + SCROLLBAR_POS_70));
        set_fpr(ctx, 0, g_f32(ctx, self + SCROLLBAR_DELTA));
        set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
        write_f32(ctx, self + SCROLLBAR_POS_70, ctx->fpr[0]);
        set_fpr(ctx, 0, g_f32(ctx, self + SCROLLBAR_DELTA));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[2]));
        write_f32(ctx, self + SCROLLBAR_DELTA, ctx->fpr[0]);
        guest_call(ctx, PSO3_Float_ClampGap_ThunkD, self);
    }
    port_frame_leave(ctx, 0x10);
}

/** 802B5298 PSO3_TWindowMessageScrollBar_Create (25 instructions). Sets params, allocates 0x9C bytes and constructs the scroll bar; returns it or null. */
void port_TWindowMessageScrollBar_Create(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = a3; ctx->gpr[31] = a6; ctx->gpr[30] = a5;
    guest_call(ctx, PSO3_Params8045bcf4_Set, a4, a6);
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x9C);
    if (obj) obj = guest_call(ctx, PSO3_TWindowMessageScrollBar_Ctor, obj, a3, a5, a6);
    ctx->gpr[3] = obj;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 802BA4EC PSO3_TFileBrowserList_SendConfirmEcho (22 instructions). Packs two 8-bit list values into a halfword and sends a cursor echo (type 1). */
void port_TFileBrowserList_SendConfirmEcho(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    const u32 cursor_lo = (u32)(s32)(s16)guest_call(ctx, PSO3_Object_Get2c, g_u32(ctx, self + FBLIST_LIST));
    ctx->gpr[31] = cursor_lo;
    const u32 cursor_hi = (u32)(s32)(s16)guest_call(ctx, PSO3_List_GetLastAt88, g_u32(ctx, self + FBLIST_LIST));
    u32 packed = (cursor_lo & 0xFF);
    packed = (packed & ~0xFF00u) | ((cursor_hi << 8) & 0xFF00u);
    guest_call(ctx, PSO3_TCCMenuSeqBase_SendCursorEcho, self, 1, (u32)(s32)(s16)packed);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802BA544 PSO3_TFileBrowserList_SendCursorEcho (22 instructions). Packs two bytes from the list object (+0x68) into a halfword and sends the cursor echo. */
void port_TFileBrowserList_SendCursorEcho(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    const u32 cursor_lo = (u32)(s32)(s16)guest_call(ctx, PSO3_Object_Get2c, g_u32(ctx, self + FBLIST_LIST));
    ctx->gpr[31] = cursor_lo;
    const u32 cursor_hi = (u32)(s32)(s16)guest_call(ctx, PSO3_List_GetLastAt88, g_u32(ctx, self + FBLIST_LIST));
    u32 packed = cursor_lo & 0xFF;
    packed = (packed & ~0xFF00u) | ((cursor_hi << 8) & 0xFF00u);
    guest_call(ctx, PSO3_TCCMenuSeqBase_SendCursorEcho, self, 0, (u32)(s32)(s16)packed);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* TFileBrowserList view fields (named in readability round 3). */
enum {
    FBL_VIEW_SCROLL_LIST = 0x28,   /* the scroll list of the view object */
};

/** 802BB13C PSO3_TFileBrowserList_GoToParentFolder (31 instructions). Pops the path stack; if possible restores the saved cursor/scroll, resets the list layout and returns 1, else 0. */
void port_TFileBrowserList_GoToParentFolder(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Pop one path level; fails (returns 0) at the root. */
    if (guest_call(ctx, PSO3_Object_DecField50, self + FBLIST_PATH_STACK) == 0) {
        ctx->gpr[3] = 0;
    } else {
        /* Restore the cursor and scroll position saved for the parent folder, then relayout. */
        g_w32(ctx, self + FBLIST_SAVED_28, guest_call(ctx, PSO3_List_GetLastEntryValueA, self + FBLIST_PATH_STACK));
        g_w32(ctx, self + FBLIST_SAVED_24, guest_call(ctx, PSO3_List_GetLastEntryValueB, self + FBLIST_PATH_STACK));
        const u32 last = guest_call(ctx, PSO3_List_GetLast2c, self + FBLIST_PATH_STACK);
        guest_call(ctx, PSO3_TFileBrowserList_SetCursorClamped, self, last);
        guest_call(ctx, PSO3_ScrollList_ResetCursorAndLayout, g_u32(ctx, g_u32(ctx, self + FBLIST_SCROLL_LIST_OWNER) + FBL_VIEW_SCROLL_LIST));
        ctx->gpr[3] = 1;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802DD1E8 PSO3_TCCAdAeSinglePlyFileSelect_Create (24 instructions). Singleton create: returns null if the global (-0x3DB0(r13)) is set, else allocs 0x204, constructs, stores and returns it. */
void port_TCCAdAeSinglePlyFileSelect_Create(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = a3;
    if (g_u32(ctx, G_FILE_SELECT_MENU) != 0) {
        ctx->gpr[3] = 0;
    } else {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x204);
        if (obj) obj = guest_call(ctx, PSO3_TCCAdAeSinglePlyFileSelect_Ctor, obj, a3);
        g_w32(ctx, G_FILE_SELECT_MENU, obj);
        ctx->gpr[3] = obj;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802EC8DC PSO3_TWindowMessageYesNoTaskShare_Create (22 instructions). Allocates 0x34 bytes and runs the constructor. */
void port_TWindowMessageYesNoTaskShare_Create(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = arg3;
    ctx->gpr[30] = arg4;
    ctx->gpr[31] = arg5;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x34);
    if (obj) obj = guest_call(ctx, PSO3_TWindowMessageYesNoTaskShare_Ctor, obj, arg3, arg4, arg5);
    ctx->gpr[3] = obj;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 802F7040 PSO3_TWindowMenuStringLayout_OnConfirm (29 instructions). If not yet confirmed, plays the SE and, when the entry allows it, marks the menu confirmed. */
void port_TWindowMenuStringLayout_OnConfirm(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    if (guest_call(ctx, PSO3_TWindowMenuStringLayout_IsConfirmed, self) == 0) {
        const u32 entry = guest_call(ctx, PSO3_TWindowMenuStringLayout_GetCurrentEntry, self);
        ctx->gpr[31] = entry;
        guest_call(ctx, PSO3_SE_Play_Thunk5, entry);
        if (guest_call(ctx, PSO3_Object_CheckBit2Of2Clear, entry) != 0) {
            g_w16(ctx, self + MENUSTR_FLAGS, (u16)(g_u16(ctx, self + MENUSTR_FLAGS) | 2));
            ctx->gpr[3] = g_u32(ctx, self + MENUSTR_WIDGET);
            if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_Widget_SetByte18AndRefresh, ctx->gpr[3], 2);
        }
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802FA0D0 PSO3_TCAeLayKirikaeZ_Create (20 instructions). Allocates 0xDC bytes and runs the constructor on them; returns the object or null. */
void port_TCAeLayKirikaeZ_Create(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    const u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0xDC);
    u32 result = obj;
    if (obj != 0) result = guest_call(ctx, PSO3_TCAeLayKirikaeZ_Ctor, obj, arg3, arg4);
    ctx->gpr[3] = result;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802FABC4 PSO3_TCCAeEffLoading_Dtor (22 instructions). Sets the vtable, runs the base dtor and frees the object when arg4 > 0. */
void port_TCCAeEffLoading_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCCAeEffLoading);
        guest_call(ctx, PSO3_TCCAeEffLoadingBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* TCCAeEffLoadingBase fields (named in readability round 3). */
enum {
    EFFLOAD_STATE = 0x1C,   /* s32 state: 0 start fade-in, 1 run, 2 fade-out, 3 delete */
};

/** 802FB37C PSO3_TCCAeEffLoadingBase_Update (28 instructions). If a global is set, dispatches on the state field: 0 fade in, 1 update, 2 fade out, 3 mark for delete. */
void port_TCCAeEffLoadingBase_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (g_u32(ctx, G_AE_EFF_LOADING_ON) != 0) {
        switch ((s32)g_u32(ctx, self + EFFLOAD_STATE)) {
        case 0: guest_call(ctx, PSO3_TCCAeEffLoadingBase_StartFadeIn, self); break;
        case 1: guest_call(ctx, PSO3_TCCAeEffLoadingBase_UpdateAndDispatch, self); break;
        case 2: guest_call(ctx, PSO3_TCCAeEffLoadingBase_State_FadeOut, self); break;
        case 3: guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self); break;
        default: break;
        }
    }
    port_frame_leave(ctx, 0x10);
}
