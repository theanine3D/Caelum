/* Batch92 readable ports: 2026-11-10 recordings audit (menus and UI) (pso_ep3_ports_batch92.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }


/* r13 (small-data) offsets of the globals used below. */
enum {
    SD_ROOM_WINDOW      = -0x5954,  /* -> the lazily created room window singleton */
    SD_LAYOUT_SLOT      = -0x77E0,  /* s32: selected window layout slot */
    SD_LAYOUT_DIRTY     = -0x4FF0,  /* s32: set to 1 when the layout slot was changed */
    SD_TEXTURE_4        = -0x49B4,  /* -> texture released by Texture_ReleaseAndFree4 */
    SD_WINDOW_4268      = -0x4268,  /* -> window closed by the Thunk8 / Thunk4 ports */
    SD_WINDOW_4190      = -0x4190,  /* -> window closed by Window_Close_Thunk9 */
    SD_WINDOW_418C      = -0x418C,  /* -> window closed / opened by the Thunk3 / Thunk6 ports */
    SD_RULE_TEXT_NONE   = -0x6AB0,  /* -> string returned for a negative rule text id */
    SD_UIOBJECT_3A70    = -0x3A70,  /* -> UI object marked for delete by Thunk22 */
    SD_HEAP_PTR_5148    = -0x5148,  /* the two globals List_ResetAll clears */
    SD_HEAP_PTR_5144    = -0x5144
};

/* Layout slot numbers selected by the Window_CopyLayoutSlot* ports. */
enum {
    LAYOUT_SLOT_P = 5, LAYOUT_SLOT_M = 0x1C, LAYOUT_SLOT_J = 0x18, LAYOUT_SLOT_H = 6,
    LAYOUT_SLOT_G = 0x14, LAYOUT_SLOT_F = 0x13, LAYOUT_SLOT_E = 0x12
};

/* Object field offsets (prefix = the class that owns the field). */
enum {
    MAKETEAM_NAME_TEXT   = 0x28,    /* TWindowMakeTeam: -> name text being entered */
    MAKETEAM_ENTRY_LIST  = 0x30,    /* TWindowMakeTeam: -> window with the entry flags */
    ADENTER_FIELD_A4     = 0xA4, ADENTER_FIELD_A8 = 0xA8, ADENTER_FIELD_AC = 0xAC,
    ADENTER_WORDS_6BC    = 0x6BC,   /* TAdEnterText: 16 words */
    ADENTER_FIELD_6FC    = 0x6FC,   /* set to -1 */
    ADENTER_FIELD_700    = 0x700,
    ADSCROLL_WINDOW      = 0x40,    /* TAdScrollWinGC: -> window to close */
    UIOBJ_VTABLE         = 0x18,    /* vtable pointer (secondary one at +0x1C in TAeLayer) */
    DIALING_ARG5         = 0x20,    /* TAdDialingMessageWindow: constructor arg r5 */
    DIALING_ARG6         = 0x1C,    /* TAdDialingMessageWindow: constructor arg r6 */
    SHORT6_VALUES        = 0x62,    /* List_FindShort6: six s16 entries */
    SHORT7_COUNT         = 0x48,    /* List_ContainsShort7: entry count */
    SHORT6B_COUNT        = 0xC,     /* List_ContainsShort6: entry count */
    STRUCT98_COUNT       = 0x438,   /* Struct98 list: number of used slots (max 6) */
    STRUCT98_STRIDE      = 0xB4,
    UIOBJ_FLAGS          = 0x4C,    /* UI object flags; bit 0 = hidden */
    UIOBJ_POS            = 0x28,    /* vec3 position */
    UIOBJ_SNAP_POS       = 0x40,    /* vec3 copy of the position */
    AELAYER_STRUCT24     = 0xA4,    /* TAeLayer: embedded struct reset on create */
    MSGTEXT_LINE_TABLE   = 0xC,     /* TMessageText: -> table of line pointers */
    MENUSEQ_OWNER        = 0x3C,    /* TCCMenuSeqBase: owning player index */
    TITLESEL_LAYER       = 0x60,    /* TCCTitleSelPlayerSide: -> layer */
    ICONLIST_SLOTS       = 0xE8,    /* TIconList: 10 slots of ICONLIST_STRIDE */
    ICONLIST_STRIDE      = 0x14,
    CLOSEPAIR_WIN_A      = 0x20, CLOSEPAIR_WIN_B = 0x24, /* Window_Close_Thunk5: two windows */
    WINENTRY_FLAGS       = 0xCC,    /* List_ResetAll: byte; bit 0 cleared in each 0xD0-byte entry */
    WINENTRY_STRIDE      = 0xD0,
    BEGINCLOSE_WINDOW    = 0x1C     /* Window_BeginCloseViaThunk2: -> window */
};

/* Table addresses. */
#define ROOM_WINDOW_VTABLE      G_ROOM_WINDOW_VTABLE /* vtable / class data passed to the TWindowRoom ctor */
#define WINDOW_ENTRIES_BASE     G_WINDOW_ENTRIES_BASE /* 8 entries of 0xD0 bytes; bit 0 of byte +0xCC cleared */
#define DIALING_VTABLE          G_DIALING_VTABLE
#define SHORT_TABLE_5           G_SHORT_TABLE_5 /* -1 terminated s16 table */
#define SHORT_TABLE_4           G_SHORT_TABLE_4 /* -1 terminated s16 table */
#define SHORT_TABLE_3           G_SHORT_TABLE_3 /* -1 terminated s16 table */
#define AELAYER_VTABLE          G_AELAYER_VTABLE
#define TACTICAL_VTABLE         G_TACSIT_PACKAGE_VTABLE
#define VALUE_LIST_TABLE        G_VALUE_LIST_TABLE /* table of list pointers, indexed by r4 */

/** 80095F0C PSO3_TWindowRoom_Create (19 instructions). Lazily allocates and constructs the room window singleton. */
void port_TWindowRoom_Create(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 inst = g_u32(ctx, SMALL_DATA(SD_ROOM_WINDOW));
    /* Not created yet: allocate 0x64 bytes and construct the window in them. */
    if (inst == 0) {
        const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x64);
        inst = mem;
        if (mem) {
            ctx->gpr[4] = ROOM_WINDOW_VTABLE /* lis -0x7fb6; addi -0x1b24 */;
            inst = guest_call(ctx, PSO3_TWindowRoom_Ctor, mem, ROOM_WINDOW_VTABLE);
        }
        g_w32(ctx, SMALL_DATA(SD_ROOM_WINDOW), inst);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8009AC5C PSO3_TMainCursor_Sub_Dtor (15 instructions). Frees self when delete flag (r4 as s16) is positive; returns self. */
void port_TMainCursor_Sub_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self != 0 && (s16)arg4 > 0) guest_call(ctx, PSO3_SysFree_8002C634, self, arg4);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8012FA48 PSO3_List_ResetAll (20 instructions). Clears two globals, calls Clear4fc4Bits, clears bit 0 of byte +0xCC in 8 entries of 0xD0 bytes. */
void port_List_ResetAll(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, SMALL_DATA(SD_HEAP_PTR_5148), 0);
    g_w32(ctx, SMALL_DATA(SD_HEAP_PTR_5144), 0);
    guest_call(ctx, PSO3_Global_Clear4fc4Bits);
    /* Clear bit 0 of the status byte in each of the 8 entries. */
    u32 p = WINDOW_ENTRIES_BASE /* lis -0x7fb5; addi -0x7d18 */;
    u32 r0 = 0;
    for (int i = 0; i < 8; i++) {
        r0 = g_u8(ctx, p + WINENTRY_FLAGS) & 0xFEu;
        g_w8(ctx, p + WINENTRY_FLAGS, (u8)r0);
        p += WINENTRY_STRIDE;
    }
    ctx->gpr[0] = r0;
    ctx->gpr[3] = p;
    port_frame_leave(ctx, 0x10);
}

/** 8014A2BC PSO3_Window_CopyLayoutSlotP (12 instructions). Copies layout slot then selects slot 5. */
void port_Window_CopyLayoutSlotP(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Copy77E0To77DC);
    ctx->gpr[3] = LAYOUT_SLOT_P;
    g_w32(ctx, SMALL_DATA(SD_LAYOUT_SLOT), LAYOUT_SLOT_P);
    g_w32(ctx, SMALL_DATA(SD_LAYOUT_DIRTY), 1);
    port_frame_leave(ctx, 0x10);
}

/** 8014A3C8 PSO3_Window_CopyLayoutSlotM (12 instructions). Calls Copy77E0To77DC, then sets slot -0x77E0(r13)=0x1C and -0x4FF0(r13)=1. */
void port_Window_CopyLayoutSlotM(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Copy77E0To77DC);
    ctx->gpr[3] = LAYOUT_SLOT_M;
    g_w32(ctx, SMALL_DATA(SD_LAYOUT_SLOT), LAYOUT_SLOT_M);
    g_w32(ctx, SMALL_DATA(SD_LAYOUT_DIRTY), 1);
    port_frame_leave(ctx, 0x10);
}

/** 8014A458 PSO3_Window_CopyLayoutSlotJ (12 instructions). Copies layout slot then selects slot 0x18. */
void port_Window_CopyLayoutSlotJ(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Copy77E0To77DC);
    ctx->gpr[3] = LAYOUT_SLOT_J;
    g_w32(ctx, SMALL_DATA(SD_LAYOUT_SLOT), LAYOUT_SLOT_J);
    g_w32(ctx, SMALL_DATA(SD_LAYOUT_DIRTY), 1);
    port_frame_leave(ctx, 0x10);
}

/** 8014A4B8 PSO3_Window_CopyLayoutSlotH (12 instructions). Calls Copy77E0To77DC, then sets slot -0x77E0(r13)=6 and -0x4FF0(r13)=1. */
void port_Window_CopyLayoutSlotH(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Copy77E0To77DC);
    ctx->gpr[3] = LAYOUT_SLOT_H;
    g_w32(ctx, SMALL_DATA(SD_LAYOUT_SLOT), LAYOUT_SLOT_H);
    g_w32(ctx, SMALL_DATA(SD_LAYOUT_DIRTY), 1);
    port_frame_leave(ctx, 0x10);
}

/** 8014A4E8 PSO3_Window_CopyLayoutSlotG (12 instructions). Copies layout slot, then sets two small-data globals. */
void port_Window_CopyLayoutSlotG(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Copy77E0To77DC, self);
    ctx->gpr[3] = LAYOUT_SLOT_G;
    ctx->gpr[0] = 1;
    g_w32(ctx, SMALL_DATA(SD_LAYOUT_SLOT), LAYOUT_SLOT_G);
    g_w32(ctx, SMALL_DATA(SD_LAYOUT_DIRTY), 1);
    port_frame_leave(ctx, 0x10);
}

/** 8014A518 PSO3_Window_CopyLayoutSlotF (12 instructions). Calls the 77E0/77DC copy helper, then sets two small-data globals. */
void port_Window_CopyLayoutSlotF(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Copy77E0To77DC, self);
    ctx->gpr[3] = LAYOUT_SLOT_F;
    g_w32(ctx, SMALL_DATA(SD_LAYOUT_SLOT), LAYOUT_SLOT_F);
    g_w32(ctx, SMALL_DATA(SD_LAYOUT_DIRTY), 1);
    port_frame_leave(ctx, 0x10);
}

/** 8014A548 PSO3_Window_CopyLayoutSlotE (12 instructions). Calls PSO3_Copy77E0To77DC, then sets the 77E0 slot to 0x12 and the 4FF0 flag to 1. */
void port_Window_CopyLayoutSlotE(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Copy77E0To77DC);
    ctx->gpr[3] = LAYOUT_SLOT_E;
    ctx->gpr[0] = 1;
    g_w32(ctx, SMALL_DATA(SD_LAYOUT_SLOT), LAYOUT_SLOT_E);
    g_w32(ctx, SMALL_DATA(SD_LAYOUT_DIRTY), 1);
    port_frame_leave(ctx, 0x10);
}

/** 8014E8B8 PSO3_UIObject_ParentToMainCtrl (14 instructions). Sets the main control window as parent of this object. */
void port_UIObject_ParentToMainCtrl(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 main = guest_call(ctx, PSO3_TWindowCtrlMain_GetInstance);
    guest_call(ctx, PSO3_TObject_SetParent, self, main);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8016A9D4 PSO3_TWindowMakeTeam_GetYesNoLabel (14 instructions). Returns text group2 string 0x86 for nonzero, 0x87 for zero. */
void port_TWindowMakeTeam_GetYesNoLabel(CPUState* ctx) {
    const u32 flag = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (flag != 0) guest_call(ctx, PSO3_Text_GetGroup2, 0x86);
    else guest_call(ctx, PSO3_Text_GetGroup2, 0x87);
    port_frame_leave(ctx, 0x10);
}

/** 8016ABA4 PSO3_TWindowMakeTeam_UpdateCreateRowEnabled (20 instructions). Sets or tests entry flag 5 depending on whether the name text is non-empty. */
void port_TWindowMakeTeam_UpdateCreateRowEnabled(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 text = g_u32(ctx, self + MAKETEAM_NAME_TEXT);
    ctx->gpr[4] = text;
    if (text != 0 && g_s8(ctx, text) != 0)
        guest_call(ctx, PSO3_TWindow_SetEntryFlagFromPairText, g_u32(ctx, self + MAKETEAM_ENTRY_LIST), 5);
    else
        guest_call(ctx, PSO3_TWindow_TestEntryPairTextFlag, g_u32(ctx, self + MAKETEAM_ENTRY_LIST), 5);
    port_frame_leave(ctx, 0x10);
}

/** 801997C8 PSO3_TAdEnterText_ResetFields (15 instructions). Zeroes three fields, sets 0x6FC to -1, zeroes 0x700 and a 16-word array at 0x6BC. */
void port_TAdEnterText_ResetFields(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    g_w32(ctx, self + ADENTER_FIELD_A4, 0);
    g_w32(ctx, self + ADENTER_FIELD_A8, 0);
    g_w32(ctx, self + ADENTER_FIELD_AC, 0);
    g_w32(ctx, self + ADENTER_FIELD_6FC, 0xFFFFFFFFu);
    g_w32(ctx, self + ADENTER_FIELD_700, 0);
    for (u32 i = 0; i < 16; i++) g_w32(ctx, self + ADENTER_WORDS_6BC + i * 4, 0);
}

/** 801B3174 PSO3_TAdScrollWinGC_CloseWindow (16 instructions). Closes the window at +0x40 if present and clears the pointer. */
void port_TAdScrollWinGC_CloseWindow(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 win = g_u32(ctx, self + ADSCROLL_WINDOW);
    ctx->gpr[3] = win;
    if (win != 0) {
        guest_call(ctx, PSO3_Window_Close, win);
        g_w32(ctx, self + ADSCROLL_WINDOW, 0);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801D0B6C PSO3_Texture_ReleaseAndFree4 (15 instructions). If the texture pointer at -0x49B4(r13) is set: release it, free it and clear the pointer. */
void port_Texture_ReleaseAndFree4(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 tex = g_u32(ctx, SMALL_DATA(SD_TEXTURE_4));
    ctx->gpr[3] = tex;
    if (tex != 0) {
        guest_call(ctx, PSO3_Nj_ReleaseTexture_803887F4, tex);
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, g_u32(ctx, SMALL_DATA(SD_TEXTURE_4)));
        ctx->gpr[0] = 0;
        g_w32(ctx, SMALL_DATA(SD_TEXTURE_4), 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 801D8FC0 PSO3_TAdDialingMessageWindow_CtorBase (19 instructions). Base-constructs object, stores vtable and two args. */
void port_TAdDialingMessageWindow_CtorBase(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    ctx->gpr[30] = arg5;
    ctx->gpr[31] = arg6;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4, arg5, arg6);
    ctx->gpr[4] = 0x80470000u /* lis -0x7fb9 */;
    ctx->gpr[3] = self;
    ctx->gpr[0] = DIALING_VTABLE /* lis -0x7fb9; addi -0x3778 */;
    g_w32(ctx, self + UIOBJ_VTABLE, DIALING_VTABLE);
    g_w32(ctx, self + DIALING_ARG5, arg5);
    g_w32(ctx, self + DIALING_ARG6, arg6);
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 801EFE78 PSO3_Struct110_Copy (16 instructions). Copies a 0x110-byte struct from r4 to r3 (word, two halfwords, then 32 word pairs from +8). */
void port_Struct110_Copy(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    g_w32(ctx, dst, g_u32(ctx, src));
    g_w16(ctx, dst + 4, (u16)g_s16(ctx, src + 4));
    g_w16(ctx, dst + 6, (u16)g_s16(ctx, src + 6));
    u32 s = src + 4, d = dst + 4;
    u32 w4 = 0, w0 = 0;
    for (int i = 0; i < 32; i++) {
        w4 = g_u32(ctx, s + 4);
        s += 8;
        w0 = g_u32(ctx, s);
        g_w32(ctx, d + 4, w4);
        d += 8;
        g_w32(ctx, d, w0);
    }
    ctx->gpr[4] = w4;
    ctx->gpr[5] = s;
    ctx->gpr[6] = d;
    ctx->gpr[7] = (u32)(s32)g_s16(ctx, src + 4);
    ctx->gpr[0] = w0;
    ctx->ctr = 0;
}

/** 80215064 PSO3_TCAeFrm_CreateWithCtor2 (20 instructions). Allocates 0x284 bytes and runs the TCAeFrm constructor on them; returns the object or 0. */
void port_TCAeFrm_CreateWithCtor2(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x284);
    if (obj != 0) obj = guest_call(ctx, PSO3_TCAeFrm_CreateWithCtor, obj, arg3, arg4);
    ctx->gpr[3] = obj;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8021DA80 PSO3_TCAeFrm_Create (20 instructions). Allocates 0xD8 bytes and constructs a TCAeFrm in them with (r3, r4); returns the object or 0. */
void port_TCAeFrm_Create(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = arg3;
    ctx->gpr[31] = arg4;
    const u32 mem = guest_call(ctx, PSO3_SysAlloc_8002C654, 0xD8);
    ctx->gpr[0] = mem;
    if (mem != 0) {
        ctx->gpr[0] = guest_call(ctx, PSO3_TCAeFrm_Ctor, mem, arg3, arg4);
    }
    ctx->gpr[3] = ctx->gpr[0];
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8023BFD4 PSO3_List_FindShort6 (16 instructions). Searches six s16 entries at +0x62 for the value; returns the index or -1. */
void port_List_FindShort6(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 key = (s16)ctx->gpr[4];
    /* Linear search; the index of the first match is the result. */
    for (u32 i = 0; i < 6; i++) {
        if (g_s16(ctx, self + SHORT6_VALUES + i * 2) == key) { ctx->gpr[3] = i; return; }
    }
    ctx->gpr[3] = 0xFFFFFFFFu;
}

/** 80259FAC PSO3_List_ContainsShort7 (15 instructions). Returns 1 if the s16 value r4 occurs among the first (count at +0x48) s16 entries of the list. */
void port_List_ContainsShort7(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 value = (s16)ctx->gpr[4];
    const s32 count = g_s32(ctx, self + SHORT7_COUNT);
    u32 idx = 0;
    ctx->gpr[5] = (u32)value;
    if (count > 0) {
        for (s32 i = 0; i < count; i++) {
            const s32 entry = g_s16(ctx, self + idx);
            ctx->gpr[0] = (u32)entry;
            ctx->gpr[4] = idx;
            if (value == entry) { ctx->gpr[3] = 1; return; }
            idx += 2;
            ctx->gpr[4] = idx;
        }
    } else {
        ctx->gpr[0] = (u32)count;
        ctx->gpr[4] = 0;
    }
    ctx->gpr[3] = 0;
}

/** 8025C894 PSO3_List_ContainsShort6 (15 instructions). Searches count (at +0xC) shorts from the list start for a value. */
void port_List_ContainsShort6(CPUState* ctx) {
    const u32 list = ctx->gpr[3];
    const s32 key = (s16)ctx->gpr[4];
    const s32 count = g_s32(ctx, list + SHORT6B_COUNT);
    u32 off = 0;
    if (count > 0) {
        for (s32 i = 0; i < count; i++) {
            if (key == (s32)g_s16(ctx, list + off)) { ctx->gpr[3] = 1; return; }
            off += 2;
        }
    }
    ctx->gpr[3] = 0;
}

/** 80269C5C PSO3_List_ContainsShort5 (15 instructions). Searches a -1 terminated s16 table for the (sign-extended) value. */
void port_List_ContainsShort5(CPUState* ctx) {
    const s32 want = (s16)ctx->gpr[3];
    u32 p = SHORT_TABLE_5 /* lis -0x7fb8; addi -0x2120 */;
    for (;;) {
        const s32 v = g_s16(ctx, p);
        ctx->gpr[3] = (u32)v;
        ctx->gpr[4] = p;
        if (v == -1) { ctx->gpr[3] = 0; return; }
        if (v == want) { ctx->gpr[3] = 1; return; }
        p += 2;
    }
}

/** 8026D33C PSO3_Struct98_AppendSequential6 (19 instructions). If count (+0x438) < 6, copies the arg into slot count (stride 0xB4) via Struct98_Copy and increments count. */
void port_Struct98_AppendSequential6(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const s32 count = g_s32(ctx, self + STRUCT98_COUNT);
    /* Room left (max 6): copy the argument into the next slot and bump the count. */
    if (count < 6) {
        guest_call(ctx, PSO3_Struct98_Copy, self + (u32)(count * STRUCT98_STRIDE), ctx->gpr[4]);
        const u32 n = g_u32(ctx, self + STRUCT98_COUNT);
        ctx->gpr[3] = n;
        g_w32(ctx, self + STRUCT98_COUNT, n + 1);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80277984 PSO3_List_ContainsShort4 (15 instructions). Scans the -1 terminated s16 table at 0x8041D1DC for the value; returns 1 or 0. */
void port_List_ContainsShort4(CPUState* ctx) {
    const s32 key = (s16)ctx->gpr[4];
    u32 p = SHORT_TABLE_4; /* lis -0x7fbe; addi -0x2e24 */
    for (;;) {
        const s32 v = g_s16(ctx, p);
        if (v == -1) { ctx->gpr[3] = 0; return; }
        if (v == key) { ctx->gpr[3] = 1; return; }
        p += 2;
    }
}

/** 802779C0 PSO3_List_ContainsShort3 (15 instructions). Searches the -1 terminated short list at 0x8041D1A8 for (s16)r4; returns 1 if found, else 0. */
void port_List_ContainsShort3(CPUState* ctx) {
    const s32 want = (s32)(s16)ctx->gpr[4];
    u32 p = SHORT_TABLE_3 /* lis -0x7fbe; addi -0x2e58 */;
    ctx->gpr[0] = (u32)want;
    for (;;) {
        const s32 v = g_s16(ctx, p);
        ctx->gpr[3] = (u32)v;
        if (v == -1) { ctx->gpr[3] = 0; ctx->gpr[4] = p; return; }
        if (v == want) { ctx->gpr[3] = 1; ctx->gpr[4] = p; return; }
        p += 2;
    }
}

/** 802862BC PSO3_TIconList_FindIconSlot (15 instructions). Searches 10 slots (stride 0x14, at +0xE8) for the value r4; returns the slot index or -1. */
void port_TIconList_FindIconSlot(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 key = (s32)ctx->gpr[4];
    u32 off = 0;
    for (u32 i = 0; i < 10; i++) {
        const s32 v = g_s32(ctx, self + off + ICONLIST_SLOTS);
        ctx->gpr[0] = (u32)v;
        if (v == key) {
            ctx->gpr[5] = off; ctx->gpr[6] = i;
            ctx->gpr[3] = i;
            return;
        }
        off += ICONLIST_STRIDE;
        ctx->gpr[5] = off; ctx->gpr[6] = i + 1;
    }
    ctx->gpr[3] = 0xFFFFFFFFu;
}

/** 8028F8F4 PSO3_Window_CloseViaThunk8 (13 instructions). Closes the window stored in a global and clears the global. */
void port_Window_CloseViaThunk8(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 win = g_u32(ctx, SMALL_DATA(SD_WINDOW_4268));
    ctx->gpr[3] = win;
    if (win != 0) {
        guest_call(ctx, PSO3_Window_Close, win);
        ctx->gpr[0] = 0;
        g_w32(ctx, SMALL_DATA(SD_WINDOW_4268), 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8028F978 PSO3_Window_BeginClose_Thunk4 (11 instructions). Begins closing the window held in a global, if any. */
void port_Window_BeginClose_Thunk4(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 win = g_u32(ctx, SMALL_DATA(SD_WINDOW_4268));
    ctx->gpr[3] = win;
    if (win) guest_call(ctx, PSO3_Window_BeginClose, win);
    port_frame_leave(ctx, 0x10);
}

/** 8028FC34 PSO3_UIObj_HideAndSnapPos (17 instructions). Sets hide flag, ORs 1 into +0x4C, copies vec3 from +0x28 to +0x40. */
void port_UIObj_HideAndSnapPos(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, self);
    g_w32(ctx, self + UIOBJ_FLAGS, g_u32(ctx, self + UIOBJ_FLAGS) | 1);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + UIOBJ_SNAP_POS, self + UIOBJ_POS);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* TAeLayer fields (named in readability round 3). */
enum {
    AELAYER_ELEM = 0x1C,   /* embedded layout element; its vtable word is stored here */
};

/** 802924EC PSO3_TAeLayer_CreateThunk (19 instructions). Constructs the layer, installs two vtable pointers, resets the struct at +0xA4, returns self. */
void port_TAeLayer_CreateThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TAeLayer_Ctor, self);
    const u32 vt = AELAYER_VTABLE; /* lis -0x7fb8; addi -0xec8 */
    g_w32(ctx, self + UIOBJ_VTABLE, vt);
    g_w32(ctx, self + AELAYER_ELEM, vt + 0x18);
    guest_call(ctx, PSO3_Struct24_Reset, self + AELAYER_STRUCT24, vt);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80294C58 PSO3_TMessageText_GetLinePtr_Thunk2 (19 instructions). Gets the line pointer for the index, and if valid zeroes its first byte and the line-table slot. */
void port_TMessageText_GetLinePtr_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], idx = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = idx;
    const u32 line = guest_call(ctx, PSO3_TMessageText_GetLinePtr, self, idx);
    /* A valid line: empty its text and clear its slot in the line table. */
    if (line != 0) {
        g_w8(ctx, line, 0);
        const u32 table = g_u32(ctx, self + MSGTEXT_LINE_TABLE);
        ctx->gpr[3] = table;
        g_w32(ctx, table + (idx << 2), 0);
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8029B96C PSO3_TCCRuleSelectMenu_ClampOption (18 instructions). Returns the option if 0 <= option < option count, else 0. */
void port_TCCRuleSelectMenu_ClampOption(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg5;
    const s32 count = (s32)guest_call(ctx, PSO3_TCCRuleSelectMenu_GetOptionCount, self, arg4, arg5);
    if ((s32)arg5 >= 0 && count > (s32)arg5) ctx->gpr[3] = arg5;
    else ctx->gpr[3] = 0;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8029D204 PSO3_RuleText_Get (14 instructions). Negative id returns the string pointer at -0x6AB0(r13); otherwise PSO3_Text_GetString(0x28, id). */
void port_RuleText_Get(CPUState* ctx) {
    const u32 id = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    if ((s32)id < 0) {
        ctx->gpr[3] = g_u32(ctx, SMALL_DATA(SD_RULE_TEXT_NONE));
    } else {
        ctx->gpr[4] = id;
        guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x28, id);
    }
    port_frame_leave(ctx, 0x10);
}

/** 802A99AC PSO3_Window_Close_Thunk9 (13 instructions). Closes the window stored in a global and clears the global. */
void port_Window_Close_Thunk9(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 win = g_u32(ctx, SMALL_DATA(SD_WINDOW_4190));
    ctx->gpr[3] = win;
    if (win != 0) {
        guest_call(ctx, PSO3_Window_Close, win);
        ctx->gpr[0] = 0;
        g_w32(ctx, SMALL_DATA(SD_WINDOW_4190), 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 802A9CF4 PSO3_TCCMenuSeqBase_IsLocalPlayerOwner (16 instructions). Returns 1 if the local player index equals the field at +0x3C, else 0. */
void port_TCCMenuSeqBase_IsLocalPlayerOwner(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 idx = guest_call(ctx, PSO3_Battle_GetLocalPlayerIndex);
    const u32 owner = g_u32(ctx, self + MENUSEQ_OWNER);
    const u32 sidx = (u32)(s32)(s16)idx;
    ctx->gpr[0] = owner;
    ctx->gpr[3] = (sidx - owner) == 0 ? 1 : 0;
    ctx->gpr[0] = ctx->gpr[3] ? 1 : 0; /* srwi r3,r0,5 leaves r0 = cntlzw result */
    ctx->gpr[0] = (sidx - owner) == 0 ? 32 : (u32)__builtin_clz(sidx - owner);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802AA264 PSO3_Window_BeginClose_Thunk3 (11 instructions). If the window pointer at -0x418C(r13) is non-null, calls Window_BeginClose on it. */
void port_Window_BeginClose_Thunk3(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = g_u32(ctx, SMALL_DATA(SD_WINDOW_418C));
    if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_Window_BeginClose, ctx->gpr[3]);
    port_frame_leave(ctx, 0x10);
}

/** 802AA290 PSO3_TWindow_OpenWithSE_Thunk6 (11 instructions). Opens the window stored in a global if present. */
void port_TWindow_OpenWithSE_Thunk6(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 win = g_u32(ctx, SMALL_DATA(SD_WINDOW_418C));
    ctx->gpr[3] = win;
    if (win != 0) guest_call(ctx, PSO3_TWindow_OpenWithSE, win);
    port_frame_leave(ctx, 0x10);
}

/** 802BAD1C PSO3_List_GetLastEntryValueB (14 instructions). Value of the list's last entry, or 0 if none. */
void port_List_GetLastEntryValueB(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 entry = guest_call(ctx, PSO3_List_GetEntry, ctx->gpr[3], (u32)-1);
    if (entry == 0) ctx->gpr[3] = 0;
    else guest_call(ctx, PSO3_Object_Get4, entry);
    port_frame_leave(ctx, 0x10);
}

/** 802BAD54 PSO3_List_GetLastEntryValueA (14 instructions). Gets the last list entry (index -1); returns 0 if none, else Object_Get0WordB of it. */
void port_List_GetLastEntryValueA(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 entry = guest_call(ctx, PSO3_List_GetEntry, ctx->gpr[3], 0xFFFFFFFFu);
    if (entry == 0) ctx->gpr[3] = 0;
    else guest_call(ctx, PSO3_Object_Get0WordB, entry);
    port_frame_leave(ctx, 0x10);
}

/** 802C7654 PSO3_TCCTitleSelPlayerSide_IsLayerReady (16 instructions). Returns 1 if layer at +0x60 exists and its bit-1 query is non-zero. */
void port_TCCTitleSelPlayerSide_IsLayerReady(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 layer = g_u32(ctx, self + TITLESEL_LAYER);
    ctx->gpr[3] = layer;
    if (layer != 0 && (s32)guest_call(ctx, PSO3_Field28_Bit1_8024F884, layer) != 0)
        ctx->gpr[3] = 1;
    else
        ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}

/** 802E5DAC PSO3_List_ContainsValue2 (15 instructions). Searches count (at +0) words starting at +4 for a value. */
void port_List_ContainsValue2(CPUState* ctx) {
    const u32 list = ctx->gpr[3];
    const s32 key = (s32)ctx->gpr[4];
    const s32 count = g_s32(ctx, list);
    u32 off = 0;
    if (count > 0) {
        for (s32 i = 0; i < count; i++) {
            if (g_s32(ctx, list + off + 4) == key) { ctx->gpr[3] = 1; return; }
            off += 4;
        }
    }
    ctx->gpr[3] = 0;
}

/** 802EC510 PSO3_Window_Close_Thunk5 (18 instructions). Closes the windows stored at +0x20 and +0x24 when non-null. */
void port_Window_Close_Thunk5(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[3] = g_u32(ctx, self + CLOSEPAIR_WIN_A);
    if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_Window_Close, ctx->gpr[3]);
    ctx->gpr[3] = g_u32(ctx, self + CLOSEPAIR_WIN_B);
    if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_Window_Close, ctx->gpr[3]);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802F400C PSO3_TWindowTacticalSituation_PackageCtor (16 instructions). Constructs AePackage base and stores vtable. */
void port_TWindowTacticalSituation_PackageCtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_AePackage_Ctor, self, arg4, arg5, 1);
    ctx->gpr[4] = G_CARDRULER_HI /* lis -0x7fb8 */;
    ctx->gpr[0] = TACTICAL_VTABLE /* lis -0x7fb8; addi 0x61e4 */;
    g_w32(ctx, self + UIOBJ_VTABLE, TACTICAL_VTABLE);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802F7CC8 PSO3_TWindowMenuStringLayout_Pad_Pressed (11 instructions). Tests the pad object at 0x804A2A78 with Pad_IsPressedWithStick. */
void port_TWindowMenuStringLayout_Pad_Pressed(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Pad_IsPressedWithStick, G_PAD_RECORD_COPY /* lis -0x7fb6; addi 0x2918; addi 0x160 */);
    port_frame_leave(ctx, 0x10);
}

/** 802F7CF4 PSO3_TWindowMenuStringLayout_Pad_PressedRepeat (13 instructions). Tests the pad object at 0x804A2A78 with Pad_IsPressedRepeat (5=6, 6=1). */
void port_TWindowMenuStringLayout_Pad_PressedRepeat(CPUState* ctx) {
    const u32 arg4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Pad_IsPressedRepeat, G_PAD_RECORD_COPY /* lis -0x7fb6; addi 0x2918; addi 0x160 */, arg4, 6, 1);
    port_frame_leave(ctx, 0x10);
}

/** 802F9D3C PSO3_List_ContainsValue (19 instructions). Looks up the list pointer at 0x80486580[r4]; a null list matches everything, else searches the signed-terminated word list for r3. */
void port_List_ContainsValue(CPUState* ctx) {
    const u32 want = ctx->gpr[3];
    const u32 index = ctx->gpr[4];
    u32 p = g_u32(ctx, VALUE_LIST_TABLE /* lis -0x7fb8; addi 0x6580 */ + (index << 2));
    ctx->gpr[5] = G_CARDRULER_HI;
    ctx->gpr[4] = p;
    if (p == 0) { ctx->gpr[3] = 1; return; }
    for (;;) {
        const u32 v = g_u32(ctx, p);
        ctx->gpr[0] = v;
        ctx->gpr[4] = p;
        if ((s32)v < 0) { ctx->gpr[3] = 0; return; }
        if (v == want) { ctx->gpr[3] = 1; return; }
        p += 4;
    }
}

/** 803092D0 PSO3_Window_BeginCloseViaThunk2 (11 instructions). Calls PSO3_Window_BeginClose on the window at +0x1C if it is set. */
void port_Window_BeginCloseViaThunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 win = g_u32(ctx, self + BEGINCLOSE_WINDOW);
    ctx->gpr[3] = win;
    if (win != 0) guest_call(ctx, PSO3_Window_BeginClose, win);
    port_frame_leave(ctx, 0x10);
}

/** 8030EDC8 PSO3_UIObject_MarkForDeleteViaThunk22 (13 instructions). Marks the UI object at -0x3A70(r13) for deletion and clears the pointer. */
void port_UIObject_MarkForDeleteViaThunk22(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 obj = g_u32(ctx, SMALL_DATA(SD_UIOBJECT_3A70));
    ctx->gpr[3] = obj;
    if (obj != 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
        ctx->gpr[0] = 0;
        g_w32(ctx, SMALL_DATA(SD_UIOBJECT_3A70), 0);
    }
    port_frame_leave(ctx, 0x10);
}
