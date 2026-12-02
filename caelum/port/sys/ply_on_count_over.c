/* Batch105: player/NPC lifecycle, battle-preparation menus, message text, HUD and stage start-up.
 * Behavior-preserving PAL ports (pso_ep3_ports_batch105.md). Guest memory only through the accessors;
 * registers the original leaves for its callees (pass-through r3/r4/r5, float scratch) are mirrored. */
#include "port.h"
#include "layout.h"

/* engine services shared by many ports below */
#define FN_HEAP_ALLOC        PSO3_Heap_Alloc_80134514   /* PSO3_Heap_Alloc(size) */
#define FN_HEAP_FREE         PSO3_Heap_Free   /* PSO3_Heap_Free(p) */
#define FN_SYS_FREE          PSO3_SysFree_8002C634   /* PSO3_SysFree(p) */
#define FN_TOBJECT_CTOR      PSO3_TObject_Ctor_80134A60   /* PSO3_TObject_Ctor(self, parent) */
#define FN_TOBJECT_DTOR      PSO3_TObject_Dtor   /* PSO3_TObject_Dtor(self, flags) */
#define FN_TOBJECT_SETPARENT PSO3_TObject_SetParent   /* PSO3_TObject_SetParent(obj, parent) */
#define FN_MARK_DELETE       PSO3_UIObject_MarkForDelete_80017B74   /* PSO3_UIObject_MarkForDelete(obj) */
#define FN_WINDOW_CLOSE      PSO3_Window_Close   /* PSO3_Window_Close(win) */
#define FN_PLAYER_BY_SLOT    PSO3_TObjPlayer_GetBySlot_800D7910   /* PSO3_TObjPlayer_GetBySlot(slot u16) */
#define FN_MEMSET            SDK_memset   /* memset(dst, value, size) */
#define FN_CVT_FP2UNSIGNED   SDK___cvt_fp2unsigned   /* __cvt_fp2unsigned(f1) */

enum { UIOBJ_CLASS_WORD = 0x00,    /* TObject: class word (the ctors copy a global word into it) */
       OBJ_VTABLE = 0x18,        /* TObject virtual table */
       WIN_BUSY = 0x75,          /* TWindowBase: u8, non-zero while the window is animating */
       PLY_MOTION = 0xF8,        /* TObjPlayer: motion data */
       AEFRM_VTABLE = 0x88 };    /* TCAeFrm-derived layout virtual table */

/* The compiler's int-to-float idiom builds the double {0x43300000, word} (= 2^52 + word) on the stack and
 * subtracts a bias constant. The high word and the three bias doubles used below: */
#define INT2F_HI             0x43300000u    /* high word of 2^52 */
#define SIGN_FLIP            0x80000000u    /* signed word -> biased word (xor) */
#define INT2F_SIGNED_EC30    G_INT2F_SIGNED_EC30    /* f64 4503601774854144.0 = 2^52 + 2^31: bias for signed words */
#define INT2F_SIGNED_E468    G_INT2F_SIGNED_E468    /* f64 4503601774854144.0 (same value, signed) */
#define INT2F_UNSIGNED_E460  G_INT2F_UNSIGNED_E460    /* f64 4503599627370496.0 = 2^52: bias for unsigned words */
#define INT2F_SIGNED_E2D8    G_INT2F_SIGNED_E2D8    /* f64 4503601774854144.0 (same value, signed) */
#define INT2F_SIGNED_CDA8    G_INT2F_SIGNED_CDA8    /* f64 4503601774854144.0 (same value, signed) */
/* the int-to-float stack slots of the functions below (relative to their sp) */
enum { STK_I2F_MAGIC = 8,    /* scratch double written by magic105 */
       STK_I2F_HI = 0x10,    /* second double: high word (INT2F_HI) ... */
       STK_I2F_LO = 0x14,    /* ... and its low word */
       STK_I2F_MAGIC_B = 0x18 };

/* float register as a single-precision instruction or lfs leaves it (both paired lanes) */
static void set_fpr(CPUState* ctx, unsigned reg, double value) { ctx->fpr[reg] = value; ctx->ps1[reg] = value; }
/* float register as lfd leaves it (lane 1 untouched) */
static void set_fpr_ps0(CPUState* ctx, unsigned reg, double value) { ctx->fpr[reg] = value; }
static double read_f64(CPUState* ctx, u32 at) {                       /* 64-bit guest double */
    union { u64 u; double d; } v = { ((u64)g_u32(ctx, at) << 32) | g_u32(ctx, at + 4) };
    return v.d;
}
static double round_to_single(double v) { return (double)(float)v; }          /* fadds/fsubs/fmuls rounding */
static void write_f32(CPUState* ctx, u32 at, double value) {           /* stfs */
    union { float f; u32 u; } v = { (float)value };
    g_w32(ctx, at, v.u);
}
/* the compiler's int-to-float idiom: write {0x43300000, word} at sp+off and return that double
 * (subtracting the bias constant is the caller's fsubs) */
static double magic105(CPUState* ctx, u32 at, u32 word) {
    g_w32(ctx, at, INT2F_HI);
    g_w32(ctx, at + 4, word);
    return read_f64(ctx, at);
}

/* Shared shape of the simple destructors: r3 self, r4 signed low-half deletion flag. Install the
 * class's virtual table, run the base destructor with flags 0, free when the flag is positive.
 * `r5` mirrors the high half the original left in r5 for the base destructor (0 = untouched). */
static void dtor105(CPUState* ctx, u32 vt_off, u32 vt, u32 r5, u32 base_dtor, u32 free_fn) {
    const u32 self = ctx->gpr[3], deleting = ctx->gpr[4];
    if (self) {
        g_w32(ctx, self + vt_off, vt);
        if (r5) guest_call(ctx, base_dtor, self, 0, r5);
        else guest_call(ctx, base_dtor, self, 0);
        if ((s16)deleting > 0) guest_call(ctx, free_fn, self);
    }
    ctx->gpr[3] = self;
}

/* ===================================================================================== */
/* Player count-over timers and the action palette                                       */
/* ===================================================================================== */

/* Count-over timer and marker objects (both 0x24 bytes), the PK editor's action palettes. */
enum { COUNTOVER_OBJ_SIZE = 0x24,
       TIMER_SLOT = 0x1C,            /* player slot the timer watches (half) */
       TIMER_FRAMES = 0x1E,          /* frames left (signed half) */
       TIMER_CALLBACK = 0x20,        /* expiry callback(player, count) */
       MARKER_KIND = 0x1C,           /* marker kind (byte) */
       MARKER_CLEARED_BYTE = 0x1D,
       MARKER_SLOT = 0x1E,           /* player slot (half) */
       MARKER_CLEARED_WORD = 0x20 };
#define MARKER_VTABLE      G_MARKER_VTABLE
#define TIMER_PARENT_LIST  G_SD_TASK_PARENT_5050     /* task list the timers are parented to */
/* Action palette: count word at +0, then two arrays of four 4-byte slots; palettes come in pairs. */
enum { PALETTE_SLOTS_A = 0x04, PALETTE_SLOTS_B = 0x14, PALETTE_PAIR_SECOND = 0x24 };
/* TPlyPKEditor fields reset together with the action palette. */
enum { PKEDITOR_RECORD24 = 0x34C, PKEDITOR_STRUCT50 = 0x370, PKEDITOR_PALETTES = 0x3C0 };

/* PSO3_TPlyOnCountOver_Dtor (800DE08C, 22 instructions). r3 timer, r4 deletion flag.
 * TObject destructor, optional heap free. Returns self. */
void port_TPlyOnCountOver_Dtor(CPUState* ctx) {
    dtor105(ctx, OBJ_VTABLE, VTABLE_TPlyOnCountOver, 0x80450000u, FN_TOBJECT_DTOR, FN_HEAP_FREE);
}

/* PSO3_TPlyPKEditor_ActionPalette_Init (800EE374, 22 instructions). r3 palette.
 * Clears the count word, then the four 4-byte slots at +4 and the four at +0x14. */
void port_TPlyPKEditor_ActionPalette_Init(CPUState* ctx) {
    const u32 palette = ctx->gpr[3];
    g_w32(ctx, palette, 0);
    for (u32 slot = 0; slot < 4; slot++) {
        guest_call(ctx, PSO3_Struct_Clear4Bytes, palette + slot * 4 + PALETTE_SLOTS_A);
        guest_call(ctx, PSO3_Struct_Clear4Bytes, palette + slot * 4 + PALETTE_SLOTS_B);
    }
}

/* PSO3_TPlyOnCountOver_Marker_Ctor (800DDEB0, 22 instructions).
 * r3 marker, r4 parent player (passed to TObject_Ctor), r5 player slot, r6 marker kind.
 * Fields: +0x1C kind byte, +0x1D cleared byte, +0x1E slot half, +0x20 cleared word. Returns self. */
void port_TPlyOnCountOver_Marker_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], slot = ctx->gpr[5], kind = ctx->gpr[6];
    guest_call(ctx, FN_TOBJECT_CTOR, self);                 /* parent = caller's r4 */
    g_w32(ctx, self + OBJ_VTABLE, MARKER_VTABLE);
    g_w8(ctx, self + MARKER_KIND, kind);
    g_w8(ctx, self + MARKER_CLEARED_BYTE, 0);
    g_w16(ctx, self + MARKER_SLOT, slot);
    g_w32(ctx, self + MARKER_CLEARED_WORD, 0);
    ctx->gpr[3] = self;
}

/* PSO3_TPlyOnCountOver_Ctor (800DD0C8, 24 instructions).
 * r3 timer, r4 player slot, r5 frame count, r6 expiry callback. Parent = the r13-0x5050 task list,
 * +0 copies the r13-0x7A80 word. Fields +0x1C slot, +0x1E remaining frames, +0x20 callback. */
void port_TPlyOnCountOver_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], slot = ctx->gpr[4], frames = ctx->gpr[5], callback = ctx->gpr[6];
    guest_call(ctx, FN_TOBJECT_CTOR, self, g_u32(ctx, TIMER_PARENT_LIST));
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TPlyOnCountOver);
    g_w32(ctx, self + UIOBJ_CLASS_WORD, g_u32(ctx, G_PTR_CLASSNAME_TPLYONCOUNTOVER));
    g_w16(ctx, self + TIMER_SLOT, slot);
    g_w16(ctx, self + TIMER_FRAMES, frames);
    g_w32(ctx, self + TIMER_CALLBACK, callback);
    ctx->gpr[3] = self;
}

/* PSO3_TPlyPKEditor_ActionPalette_InitThunk2 (801935F4, 13 instructions).
 * r3 palette pair: initialize the palettes at +0 and +0x24. */
void port_TPlyPKEditor_ActionPalette_InitThunk2(CPUState* ctx) {
    const u32 pair = ctx->gpr[3];
    guest_call(ctx, PSO3_TPlyPKEditor_ActionPalette_Init, pair);
    guest_call(ctx, PSO3_TPlyPKEditor_ActionPalette_Init, pair + PALETTE_PAIR_SECOND);
}

/* PSO3_TPlyOnCountOver_Create (800DD128, 22 instructions).
 * r3 slot, r4 frames, r5 callback: allocate a 0x24-byte timer and construct it. Returns it or 0. */
void port_TPlyOnCountOver_Create(CPUState* ctx) {
    const u32 slot = ctx->gpr[3], frames = ctx->gpr[4], callback = ctx->gpr[5];
    const u32 timer = guest_call(ctx, FN_HEAP_ALLOC, COUNTOVER_OBJ_SIZE);
    if (timer) guest_call(ctx, PSO3_TPlyOnCountOver_Ctor, timer, slot, frames, callback);
}

/* PSO3_TPlyPKEditor_ResetActionPalette (80193550, 24 instructions). r3 editor.
 * Clear the four header bytes, the card event data, the 0x34C record, the 0x370 table,
 * the 0x3C0 palette pair and the 0x14-byte fill. */
void port_TPlyPKEditor_ResetActionPalette(CPUState* ctx) {
    const u32 editor = ctx->gpr[3];
    g_w8(ctx, editor + 3, 0); g_w8(ctx, editor + 2, 0); g_w8(ctx, editor + 1, 0); g_w8(ctx, editor + 0, 0);
    guest_call(ctx, PSO3_ClearCardEventData_Thunk3, editor);
    guest_call(ctx, PSO3_Record24_Clear, editor + PKEDITOR_RECORD24);
    guest_call(ctx, PSO3_Struct50_Init, editor + PKEDITOR_STRUCT50);
    guest_call(ctx, PSO3_TPlyPKEditor_ActionPalette_InitThunk2, editor + PKEDITOR_PALETTES);    /* ActionPalette_InitThunk2 */
    guest_call(ctx, PSO3_Object_Fill14, editor);
}

/* PSO3_TPlyOnCountOver_Marker_Create (800DDE44, 27 instructions).
 * r3 player slot, r4 marker kind. Needs the slot's player; allocates and constructs a marker
 * owned by it. Returns the marker, or 0 when the player or the allocation is missing. */
void port_TPlyOnCountOver_Marker_Create(CPUState* ctx) {
    const u32 slot = ctx->gpr[3], kind = ctx->gpr[4];
    /* markers are owned by the slot's player */
    const u32 player = guest_call(ctx, FN_PLAYER_BY_SLOT, slot & 0xFFFFu);
    if (!player) { ctx->gpr[3] = 0; return; }
    /* allocate and construct the marker */
    const u32 marker = guest_call(ctx, FN_HEAP_ALLOC, COUNTOVER_OBJ_SIZE);
    if (marker) guest_call(ctx, PSO3_TPlyOnCountOver_Marker_Ctor, marker, player, slot, kind);
}

/* PSO3_TPlyOnCountOver_Update (800DD054, 29 instructions). r3 timer.
 * Deleted when its player is gone. Otherwise count +0x1E down; when it goes negative, call the
 * expiry callback (r3 player, r4 the decremented count) and delete the timer. */
void port_TPlyOnCountOver_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    /* the timer lives only while its player exists */
    const u32 player = guest_call(ctx, FN_PLAYER_BY_SLOT, g_u16(ctx, self + TIMER_SLOT));
    if (!player) { guest_call(ctx, FN_MARK_DELETE, self); return; }
    /* count one frame down (signed half) */
    const u32 count = (u32)(g_s16(ctx, self + TIMER_FRAMES) - 1);
    g_w16(ctx, self + TIMER_FRAMES, count);
    if ((s16)count >= 0) return;                         /* r3 stays the player */
    /* expired: tell the callback, then remove the timer */
    const u32 callback = g_u32(ctx, self + TIMER_CALLBACK);
    if (callback) guest_call(ctx, callback, player, count);
    guest_call(ctx, FN_MARK_DELETE, self);
}

/* PSO3_TWindow_GetEntry_Thunk3 (80159AA8, 17 instructions). r3 window.
 * When byte +0x75 is zero, return the masked flags of entry 0; otherwise 0. */
void port_TWindow_GetEntry_Thunk3(CPUState* ctx) {
    const u32 window = ctx->gpr[3];
    if (g_u8(ctx, window + WIN_BUSY) != 0) { ctx->gpr[3] = 0; return; }
    const u32 entry = guest_call(ctx, PSO3_TWindowBase_GetEntry, window, 0);
    guest_call(ctx, PSO3_Object_Mask2_10, entry);
}

/* ===================================================================================== */
/* Layout/window destructors                                                              */
/* ===================================================================================== */

/* TWindowTacticalSituation fields; its callback window (TWindowCallBack) rect fields. */
enum { TACSIT_OWNER = 0x20, TACSIT_PACKAGE = 0x24, TACSIT_LAYER = 0x28,
       TACSIT_CELLS = 0x2C,            /* 4 rows x 8 words */
       TACSIT_CELL_ROW_STRIDE = 0x20,
       TACSIT_EXTRA_WORDS = 0xAC,      /* four words after the cell table */
       TACSIT_CALLBACK_WINDOW = 0xBC,
       TACSIT_WIDGET_ID = 0x1B,        /* UI layout widget the callback window is placed at */
       CBWIN_POS = 0x34, CBWIN_SIZE = 0x3C };
#define TACSIT_CALLBACK_SIZE_DATA G_TACSIT_CALLBACK_SIZE_DATA
#define TACSIT_PACKAGE_DATA       G_TACSIT_PACKAGE_DATA
#define TACSIT_PACKAGE_VTABLE     G_TACSIT_PACKAGE_VTABLE
#define RADAR_CURRENT             G_RADAR_CURRENT   /* the radar layout currently shown */
#define RADAR_VTABLE              G_RADAR_VTABLE

/* PSO3_TWindowTacticalSituationPackage_Dtor (802F3FB4, 22 instructions): TAeObject base. */
void port_TWindowTacticalSituationPackage_Dtor(CPUState* ctx) {
    dtor105(ctx, OBJ_VTABLE, TACSIT_PACKAGE_VTABLE, G_CARDRULER_HI, PSO3_TAeObject_Dtor, FN_HEAP_FREE);
}

/* PSO3_TCAeFrmTaisenShikou_Dtor (8025670C, 22 instructions): TCAeFrm base, system free. */
void port_TCAeFrmTaisenShikou_Dtor(CPUState* ctx) {
    dtor105(ctx, AEFRM_VTABLE, G_TCAEFRMTAISENSHIKOU_VTABLE, G_CARDRULER_HI, PSO3_TCAeFrm_Dtor, FN_SYS_FREE);
}

/* PSO3_TCAeLayKirikaeZ_Dtor (802FA24C, 22 instructions): TCAeFrm base, system free. */
void port_TCAeLayKirikaeZ_Dtor(CPUState* ctx) {
    dtor105(ctx, AEFRM_VTABLE, G_KIRIKAEZ_VTABLE, G_CARDRULER_HI, PSO3_TCAeFrm_Dtor, FN_SYS_FREE);
}

/* PSO3_TCAeLayRader_Dtor (80262CE0, 28 instructions). r3 radar layout, r4 deletion flag.
 * Also clears the r13-0x4310 current-radar pointer when it is this layout. */
void port_TCAeLayRader_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], deleting = ctx->gpr[4];
    if (self) {
        g_w32(ctx, self + AEFRM_VTABLE, RADAR_VTABLE);
        if (g_u32(ctx, RADAR_CURRENT) == self) g_w32(ctx, RADAR_CURRENT, 0);
        guest_call(ctx, PSO3_TCAeFrm_Dtor, self, 0);
        if ((s16)deleting > 0) guest_call(ctx, FN_SYS_FREE, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TWindowTacticalSituation_Dtor (802F4EB8, 29 instructions). r3 window, r4 deletion flag.
 * Closes the callback window at +0xBC first. */
void port_TWindowTacticalSituation_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], deleting = ctx->gpr[4];
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowTacticalSituation);
        const u32 callback_window = g_u32(ctx, self + TACSIT_CALLBACK_WINDOW);
        if (callback_window) { guest_call(ctx, FN_WINDOW_CLOSE, callback_window); g_w32(ctx, self + TACSIT_CALLBACK_WINDOW, 0); }
        guest_call(ctx, FN_TOBJECT_DTOR, self, 0);
        if ((s16)deleting > 0) guest_call(ctx, FN_HEAP_FREE, self);
    }
    ctx->gpr[3] = self;
}

/* ===================================================================================== */
/* Battle preparation menu                                                                */
/* ===================================================================================== */

enum { PREP_STATE = 0x34, PREP_WAIT_TIMER = 0x48, PREP_REGISTER_TIMER = 0x80, PREP_RETRIES = 0x84,
       PREP_SHOP = 0x7C, PREP_FLAGS = 0x170 };
enum { PREP_WINDOW_MAIN = 0x64,      /* the main menu window */
       PREP_WINDOW_60 = 0x60,
       PREP_OBJECT_68 = 0x68, PREP_OBJECT_6C = 0x6C, PREP_OBJECT_70 = 0x70,
       PREP_REGISTER_INTERVAL = 0x1E };   /* frames between player re-registrations */
/* menu states (the handler index in PrepMenu_UpdateStates); 1 = Init, 7 = LoadMap, 9 = Launch are not set by name here */
enum { PREP_STATE_MAIN_MENU = 2, PREP_STATE_PLAYER_SELECT = 3, PREP_STATE_MAP_SELECT = 4,
       PREP_STATE_RULE_SELECT = 5, PREP_STATE_APPLY_MAP = 6, PREP_STATE_SHOW_MAP_INTRO = 8,
       PREP_STATE_WAIT_PLAYERS = 10, PREP_STATE_WAIT_START2 = 11, PREP_STATE_CLOSE = 12 };
#define PREP_STATE_JUMP_TABLE G_PREP_STATE_JUMP_TABLE
#define PREP_SHARED_WINDOW    G_PANEL      /* window shared with the other menus; closed with the menu */
#define PREP_FRAME_COUNTER    SMALL_DATA(-0x41F8)
#define PREP_WAIT_LIMIT_F32   CONST_POOL(-0x3A60)      /* f32 900.0: frames of waiting before START works */
#define CARD_LINK             G_NET_OBJECT      /* the card-battle network link */
#define PREP_GLOBAL_FLAGS G_PREP_GLOBAL_FLAGS                  /* bit0 start request, bit1 info panel dirty */
#define PAD_P1_NEW        G_PAD_MAIN                     /* pad state + 0x20 (pressed edges) */

/* PSO3_TCCBattlePrepMenu_CloseWindows (8029E46C, 48 instructions). r3 menu.
 * Close the windows at +0x64/+0x60, delete the objects at +0x68/+0x6C/+0x70, close the shared
 * r13-0x41F0 window, then begin closing the menu itself. */
void port_TCCBattlePrepMenu_CloseWindows(CPUState* ctx) {
    const u32 menu = ctx->gpr[3];
    static const u32 windows[] = { PREP_WINDOW_MAIN, PREP_WINDOW_60 }, objects[] = { PREP_OBJECT_68, PREP_OBJECT_6C, PREP_OBJECT_70 };
    /* close the two windows and forget them */
    for (unsigned i = 0; i < 2; i++) {
        const u32 window = g_u32(ctx, menu + windows[i]);
        if (window) { guest_call(ctx, FN_WINDOW_CLOSE, window); g_w32(ctx, menu + windows[i], 0); }
    }
    /* delete the three attached objects and forget them */
    for (unsigned i = 0; i < 3; i++) {
        const u32 object = g_u32(ctx, menu + objects[i]);
        if (object) { guest_call(ctx, FN_MARK_DELETE, object); g_w32(ctx, menu + objects[i], 0); }
    }
    /* close the window shared with the other menus */
    const u32 shared = g_u32(ctx, PREP_SHARED_WINDOW);
    if (shared) { guest_call(ctx, FN_WINDOW_CLOSE, shared); g_w32(ctx, PREP_SHARED_WINDOW, 0); }
    /* finally start closing the menu itself */
    guest_call(ctx, PSO3_Window_BeginClose_Thunk3, menu);
}

/* The common tail of StateWaitStart2/StateWaitPlayers: after +0x48 frames of waiting (compared
 * as single float against r2-0x3A60), START on pad 1 sends the local player's FF entry, unless a
 * shortcut window is open. `sp` = the original's 0x20 frame (int-to-float scratch at +8). */
static void prep_start_on_button105(CPUState* ctx, u32 menu, u32 sp) {
    const u32 waited = g_u32(ctx, menu + PREP_WAIT_TIMER);
    const double bias = read_f64(ctx, INT2F_SIGNED_EC30);
    set_fpr_ps0(ctx, 2, bias);
    set_fpr(ctx, 0, g_f32(ctx, PREP_WAIT_LIMIT_F32));
    set_fpr(ctx, 1, round_to_single(magic105(ctx, sp + STK_I2F_MAGIC, waited ^ SIGN_FLIP) - bias));
    ctx->gpr[3] = 0x80420000u;                              /* high half of the bias address (lis r3) */
    if (!(ctx->fpr[1] > ctx->fpr[0])) return;               /* ble */
    if (guest_call(ctx, PSO3_ShortCut_IsActive_Thunk, 0x80420000u, waited)) return;
    if (guest_call(ctx, PSO3_Pad_IsPressed, PAD_P1_NEW, 2))
        guest_call(ctx, PSO3_TCCEntryCounter_SendLocalPlayerFF);                                 /* SendLocalPlayerFF */
}

/* PSO3_TCCBattlePrepMenu_StateWaitStart2 (8029D7DC, 50 instructions). r3 menu.
 * A pending start request (global bit0) is consumed: under three retries it re-enters state 10.
 * Otherwise, outside the 0x4404 battle state, START sends the local player's entry. */
void port_TCCBattlePrepMenu_StateWaitStart2(CPUState* ctx) {
    const u32 menu = ctx->gpr[3], sp = port_frame_enter(ctx, 0x20);
    const u32 flags = g_u32(ctx, PREP_GLOBAL_FLAGS);
    if (flags & 1) {
        g_w32(ctx, PREP_GLOBAL_FLAGS, flags & ~1u);
        if (g_s32(ctx, menu + PREP_RETRIES) < 3) {
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, menu, PREP_STATE_WAIT_PLAYERS);
            const u32 retries = g_u32(ctx, menu + PREP_RETRIES);
            g_w32(ctx, menu + PREP_RETRIES, retries + 1);
            ctx->gpr[3] = retries;
            port_frame_leave(ctx, 0x20);
            return;
        }
    }
    if (!guest_call(ctx, PSO3_Battle_IsFlag4404Set, menu, flags))
        prep_start_on_button105(ctx, menu, sp);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TCCBattlePrepMenu_StateWaitPlayers (8029D8A4, 66 instructions). r3 menu.
 * Rebuild the slot table for a cleared rule, re-register players every 30 frames in card
 * battles, and when the local entry is valid send battle kind 1D and enter state 11. */
void port_TCCBattlePrepMenu_StateWaitPlayers(CPUState* ctx) {
    const u32 menu = ctx->gpr[3], sp = port_frame_enter(ctx, 0x20);
    /* battle state 0x4404 with a cleared rule: rebuild the slot table */
    if (guest_call(ctx, PSO3_Battle_IsFlag4404Set) && guest_call(ctx, PSO3_PlayerSlot_ClearFlagsIfRule))   /* IsFlag4404Set, ClearFlagsIfRule */
        guest_call(ctx, PSO3_BattleEntry_BuildSlotTable_Thunk);                                       /* BuildSlotTable_Thunk */
    /* card battle: re-register the players every PREP_REGISTER_INTERVAL frames */
    if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C)) {
        const u32 timer = g_u32(ctx, menu + PREP_REGISTER_TIMER);
        g_w32(ctx, menu + PREP_REGISTER_TIMER, timer - 1);
        ctx->gpr[3] = timer;
        if ((s32)(timer - 1) < 0) {
            g_w32(ctx, menu + PREP_REGISTER_TIMER, PREP_REGISTER_INTERVAL);
            guest_call(ctx, PSO3_RuleMenu_RegisterPlayers, timer);
        }
    }
    /* the local entry is valid: announce battle kind 1D and wait for START, otherwise allow START */
    if (guest_call(ctx, PSO3_Battle_IsLocalIdxEq5BAC)) {
        if (guest_call(ctx, PSO3_CardClient_IsPlayerEntryValidAndRank)) {                                  /* IsPlayerEntryValidAndRank */
            guest_call(ctx, PSO3_Net_SendBattleKind1D_Thunk);
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, menu, PREP_STATE_WAIT_START2);
            g_w32(ctx, menu + PREP_REGISTER_TIMER, 0);
        } else if (!guest_call(ctx, PSO3_Battle_IsFlag4404Set)) {
            prep_start_on_button105(ctx, menu, sp);
        }
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TCCBattlePrepMenu_Dtor (8029E52C, 49 instructions). r3 menu, r4 deletion flag.
 * Clears global bit 2, closes a remote owner's shop, closes the windows, withdraws the ready flag
 * in a card battle (when +0x170 bit0 is clear and a connection exists), clears global flag 8,
 * then the TCCMenuSeqBase destructor and optional heap free. Returns self. */
void port_TCCBattlePrepMenu_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], deleting = ctx->gpr[4];
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCCBattlePrepMenu);
        guest_call(ctx, PSO3_Global_ClearBits2, 2, G_CARDRULER_HI);
        if (!guest_call(ctx, PSO3_TCCMenuSeqBase_IsLocalPlayerOwner, self)) {               /* IsLocalPlayerOwner */
            guest_call(ctx, PSO3_Shop_CloseForLocalPlayer);
            const u32 shop = g_u32(ctx, self + PREP_SHOP);
            if (shop) { guest_call(ctx, FN_MARK_DELETE, shop); g_w32(ctx, self + PREP_SHOP, 0); }
        }
        guest_call(ctx, PSO3_TCCBattlePrepMenu_CloseWindows, self);
        if (!(g_u32(ctx, self + PREP_FLAGS) & 1) && guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C)) {
            const u32 link = g_u32(ctx, CARD_LINK);
            ctx->gpr[3] = link;
            if (link) guest_call(ctx, PSO3_Net_SendReadyFlagOff, link);
        }
        guest_call(ctx, PSO3_TCCBattlePrepMenu_ClearGlobalFlag8);                              /* ClearGlobalFlag8 */
        guest_call(ctx, PSO3_TCCMenuSeqBase_Dtor, self, 0);
        if ((s16)deleting > 0) guest_call(ctx, FN_HEAP_FREE, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TCCBattlePrepMenu_UpdateStates (8029E2A4, 82 instructions). r3 menu.
 * Run the handler for state +0x34 (jump table 0x8047FA44; state 12 closes the menu), show the
 * opponent-left notice in states 2..5 of an abandoned 0x0E scene, rebuild a dirty info panel and
 * count frames in r13-0x41F8. Returns the frame count before the increment. */
void port_TCCBattlePrepMenu_UpdateStates(CPUState* ctx) {
    static const u32 handlers[PREP_STATE_CLOSE + 1] = {
        0, PSO3_TCCBattlePrepMenu_StateInit, PSO3_TCCBattlePrepMenu_StateMainMenu, PSO3_TCCBattlePrepMenu_StatePlayerSelect, PSO3_TCCBattlePrepMenu_StateMapSelect, PSO3_TCCBattlePrepMenu_StateRuleSelect, PSO3_TCCBattlePrepMenu_StateApplyMap,
        PSO3_TCCBattlePrepMenu_StateLoadMap, PSO3_TCCBattlePrepMenu_StateShowMapIntro, PSO3_TCCBattlePrepMenu_StateLaunch, PSO3_TCCBattlePrepMenu_StateWaitPlayers, PSO3_TCCBattlePrepMenu_StateWaitStart2, 0 };
    const u32 menu = ctx->gpr[3], state = g_u32(ctx, menu + PREP_STATE);
    if (state <= PREP_STATE_CLOSE) {
        if (handlers[state]) guest_call(ctx, handlers[state], menu, PREP_STATE_JUMP_TABLE);
        else if (state == PREP_STATE_CLOSE) {
            guest_call(ctx, PSO3_TCCBattlePrepMenu_CloseWindows, menu, PREP_STATE_JUMP_TABLE);
            guest_call(ctx, PSO3_TCCMenuSeqBase_RequestClose, menu);                  /* RequestClose */
            if (!guest_call(ctx, PSO3_TCCMenuSeqBase_IsLocalPlayerOwner, menu)) {
                const u32 shop = g_u32(ctx, menu + PREP_SHOP);
                ctx->gpr[3] = shop;
                if (shop) { guest_call(ctx, FN_MARK_DELETE, shop); g_w32(ctx, menu + PREP_SHOP, 0); }
            }
            if (guest_call(ctx, PSO3_Battle_IsCardBattleRemoteSide)) guest_call(ctx, FN_MARK_DELETE, menu);  /* RemoteSide */
        } else ctx->gpr[4] = PREP_STATE_JUMP_TABLE;                        /* state 0: table read, no call */
    }
    if (guest_call(ctx, PSO3_Battle_IsScene0EAnd440CIs1)) {                           /* IsScene0EAnd440CIs1 */
        const s32 now = g_s32(ctx, menu + PREP_STATE);
        if (now < PREP_STATE_APPLY_MAP && now >= PREP_STATE_MAIN_MENU) guest_call(ctx, PSO3_TCCBattlePrepMenu_ShowOpponentLeftNotice, menu);   /* ShowOpponentLeftNotice */
    }
    if ((g_u32(ctx, PREP_GLOBAL_FLAGS) & 2) && guest_call(ctx, PSO3_TCCBattlePrepMenu_BuildInfoPanel))  /* BuildInfoPanel */
        g_w32(ctx, PREP_GLOBAL_FLAGS, g_u32(ctx, PREP_GLOBAL_FLAGS) & ~2u);
    const u32 frames = g_u32(ctx, PREP_FRAME_COUNTER);
    g_w32(ctx, PREP_FRAME_COUNTER, frames + 1);
    ctx->gpr[3] = frames;
}

/* ===================================================================================== */
/* Message text                                                                           */
/* ===================================================================================== */

enum { MSG_FIRST_LINE = 0x20,  /* visible line count / wrap modulus */
       MSG_BASE_X = 0x2C,      /* signed line width limit */
       MSG_RING_POS = 0x34, MSG_LINE = 0x38, MSG_STATE = 0x40, MSG_SCROLL = 0x44,
       MSG_FLAGS = 0x58,       /* bit0 = ring (wrapping) mode */
       MSG_BYTES = 0x90,       /* source byte ring */
       MSG_LINES = 0xA4 };     /* line buffer */
#define MSG_SCROLL_RESET_F32  G_MSG_SCROLL_RESET_F32   /* f32 0.0: scroll offset at the start of a line */
#define MSG_LINE_MARGIN_F32   CONST_POOL(-0x3B10)   /* f32 0.5: slack added to the width limit */
enum { STK_MEASURE_CHAR = 8 };   /* MeasureLine: the character bytes appended to the line */
#define FN_MSG_WRAP_LINE   PSO3_TMessageText_WrapLineIndex   /* PSO3_TMessageText_WrapLineIndex(self, line) */
#define FN_MSG_LINE_PTR2   PSO3_TMessageText_GetLinePtr_Thunk2   /* PSO3_TMessageText_GetLinePtr_Thunk2(lines, index) */

/* PSO3_TMessageText_GetWrapLineIndex_Thunk (80293ED8, 58 instructions). r3 message text.
 * Advance to the next line and return its line buffer. Ring mode wraps the ring position by the
 * line count once the lines are full; linear mode instead sets state 2 at the end and otherwise
 * resets the scroll offset to the r2-0x3B20 constant. */
void port_TMessageText_GetWrapLineIndex_Thunk(CPUState* ctx) {
    const u32 text = ctx->gpr[3];
    const u32 next = g_u32(ctx, text + MSG_LINE) + 1;
    if (g_u32(ctx, text + MSG_FLAGS) & 1) {
        if ((s32)next < g_s32(ctx, text + MSG_FIRST_LINE)) {
            g_w32(ctx, text + MSG_LINE, next);
            guest_call(ctx, FN_MSG_WRAP_LINE, text, g_u32(ctx, text + MSG_LINE));
        } else {
            g_w32(ctx, text + MSG_RING_POS, g_u32(ctx, text + MSG_RING_POS) + 1);
            const u32 pos = g_u32(ctx, text + MSG_RING_POS), lines = g_u32(ctx, text + MSG_FIRST_LINE);
            g_w32(ctx, text + MSG_RING_POS, pos - (u32)port_div((s32)pos, (s32)lines) * lines);
            guest_call(ctx, FN_MSG_WRAP_LINE, text, g_u32(ctx, text + MSG_LINE), pos);
        }
    } else {
        if ((s32)next >= g_s32(ctx, text + MSG_FIRST_LINE)) {
            g_w32(ctx, text + MSG_STATE, 2);
            return;                                          /* r3 = text */
        }
        set_fpr(ctx, 0, g_f32(ctx, MSG_SCROLL_RESET_F32));
        write_f32(ctx, text + MSG_SCROLL, ctx->fpr[0]);
        g_w32(ctx, text + MSG_LINE, g_u32(ctx, text + MSG_LINE) + 1);
        guest_call(ctx, FN_MSG_WRAP_LINE, text, g_u32(ctx, text + MSG_LINE));
    }
    guest_call(ctx, FN_MSG_LINE_PTR2, text + MSG_LINES, ctx->gpr[3]);
}

/* PSO3_TMessageText_MeasureLine (8029403C, 67 instructions). r3 message text.
 * Append the next character (two bytes for a Shift-JIS lead byte) to the current line, measure
 * the line and commit the bytes. Returns 1 while the width stays below +0x2C plus the r2-0x3B10
 * margin (as single floats), 0 when the character overflows. */
void port_TMessageText_MeasureLine(CPUState* ctx) {
    const u32 text = ctx->gpr[3], sp = port_frame_enter(ctx, 0x40);
    guest_call(ctx, PSO3_RingBuffer_GetByteWrapped, text + MSG_BYTES, 0);
    /* one character, or two bytes for a Shift-JIS lead byte */
    const u32 lead = guest_call(ctx, PSO3_Text_IsSjisLead, ctx->gpr[3]);
    const u32 bytes = (lead != 0) + 1;
    const u32 line = guest_call(ctx, FN_MSG_WRAP_LINE, text, g_u32(ctx, text + MSG_LINE), (lead != 0));
    u32 fits = 1;
    /* append the character's bytes to the line */
    for (u32 i = 0; (s32)i < (s32)bytes; i++) {
        const u32 byte = guest_call(ctx, PSO3_RingBuffer_GetByteWrapped, text + MSG_BYTES, (u32)(s32)(s8)i);
        g_w8(ctx, sp + STK_MEASURE_CHAR, byte);
        guest_call(ctx, PSO3_TMessageText_GetLinePtr_Thunk, text + MSG_LINES, line, sp + STK_MEASURE_CHAR, 1);   /* GetLinePtr_Thunk (append) */
    }
    guest_call(ctx, PSO3_TMessageText_GetLinePtr, text + MSG_LINES, line);
    /* measure the line in pixels */
    const u32 width = guest_call(ctx, PSO3_Text_MeasureWidth, ctx->gpr[3]);
    /* limit = line width limit (+0x2C) + margin, as single floats */
    const double signed_bias = read_f64(ctx, INT2F_SIGNED_E468), unsigned_bias = read_f64(ctx, INT2F_UNSIGNED_E460);
    const double limit = round_to_single(magic105(ctx, sp + STK_I2F_MAGIC_B, g_u32(ctx, text + MSG_BASE_X) ^ SIGN_FLIP) - signed_bias);
    g_w32(ctx, sp + STK_I2F_LO, width);
    const double margin = g_f32(ctx, MSG_LINE_MARGIN_F32);
    g_w32(ctx, sp + STK_I2F_HI, INT2F_HI);
    set_fpr_ps0(ctx, 2, read_f64(ctx, sp + STK_I2F_HI));
    set_fpr_ps0(ctx, 3, unsigned_bias);
    set_fpr(ctx, 0, round_to_single(margin + limit));
    set_fpr(ctx, 1, round_to_single(ctx->fpr[2] - unsigned_bias));
    /* width >= limit: the character does not fit */
    if (ctx->fpr[1] > ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0]) fits = 0;
    /* commit the bytes */
    guest_call(ctx, PSO3_TMessageText_GetLinePtrViaThunk, text + MSG_LINES, line, bytes);  /* GetLinePtrViaThunk (commit) */
    ctx->gpr[3] = fits;
    port_frame_leave(ctx, 0x40);
}

/* The owner's five message boxes (see CreateWithFlag). */
enum { MSGBOX_COUNT = 5, MSGBOX_SIZE = 0xB4, MSGBOX_TEXT_BYTES = 0x1000, MSGBOX_LINES = 0x80, MSGBOX_PAGES = 5,
       MSGBOX_GRID_BASE = 0x64, MSGBOX_GRID_STEP = 0x14,
       MSGBOX_TABLE = 0x74,          /* owner + 0x74[i]: the boxes */
       MSGBOX_PAGE_COUNT = 0x88,     /* owner + 0x88[i]: page count of box i */
       MSGBOX_FIELD_9C = 0x9C };     /* owner + 0x9C[i]: cleared */

/* PSO3_TMessageText_CreateWithFlag (802919EC, 64 instructions). r3 owner.
 * Create the owner's five message-text boxes (0xB4 bytes, 0x1000-byte text, 0x80 lines, 5 pages).
 * Box 0 gets the default grid; boxes 1..4 a 0x64+20*i square grid with 0x14x3 derived indices.
 * Boxes go to owner+0x74[i], with page count 5 at +0x88[i] and 0 at +0x9C[i]. Returns 5. */
void port_TMessageText_CreateWithFlag(CPUState* ctx) {
    const u32 owner = ctx->gpr[3], sp = port_frame_enter(ctx, 0x30);
    for (u32 i = 0; i < MSGBOX_COUNT; i++) {
        /* allocate and construct box i, with its text and line buffers */
        u32 box = guest_call(ctx, FN_HEAP_ALLOC, MSGBOX_SIZE);
        if (box) box = guest_call(ctx, PSO3_Object_CtorThunk21, box, owner);
        guest_call(ctx, PSO3_Buffer_FreeAndAlloc_Thunk, box, MSGBOX_TEXT_BYTES, MSGBOX_LINES, MSGBOX_PAGES);
        /* box 0 keeps the default grid, the others get a square grid of 0x64 + 0x14 * i */
        if (i == 0) guest_call(ctx, PSO3_Object_InitGridField, box);
        else {
            guest_call(ctx, PSO3_Object_Clear58Bits345, box);
            const u32 word = (MSGBOX_GRID_STEP * i + MSGBOX_GRID_BASE) ^ SIGN_FLIP;
            const double bias = read_f64(ctx, INT2F_SIGNED_E2D8);
            const double size = round_to_single(magic105(ctx, sp + STK_I2F_MAGIC, word) - bias);
            g_w32(ctx, sp + STK_I2F_LO, word);
            g_w32(ctx, sp + STK_I2F_HI, INT2F_HI);
            set_fpr_ps0(ctx, 0, read_f64(ctx, sp + STK_I2F_HI));
            set_fpr(ctx, 1, size);
            set_fpr(ctx, 2, round_to_single(ctx->fpr[0] - bias));
            guest_call(ctx, PSO3_Object_SetIntPairFromFloats, box, word);
            guest_call(ctx, PSO3_Grid_ComputeDerivedIndices, box, 0x14, 3);
        }
        /* register the box in the owner's tables */
        guest_call(ctx, PSO3_TMessageText_SetFlag58_4, box);
        g_w32(ctx, owner + MSGBOX_TABLE + i * 4, box);
        g_w32(ctx, owner + MSGBOX_PAGE_COUNT + i * 4, MSGBOX_PAGES);
        g_w32(ctx, owner + MSGBOX_FIELD_9C + i * 4, 0);
    }
    ctx->gpr[3] = MSGBOX_COUNT;
    port_frame_leave(ctx, 0x30);
}

enum { ILLUST_PICTURE = 0x1C, ILLUST_HELPER = 0xC8 };
#define ILLUST_DEMO_VTABLE G_VTABLE_TCARD_EFFECT_POOL

/* PSO3_IllustDemo_CreateWithMessage (80291EAC, 43 instructions).
 * r3 demo object, r4 parent, r5 script, r6 package data. Construct the illustration demo: its
 * package, a 0x5C picture object (+0x1C), a 0x4C 8047F230 object (+0xC8), the AE package, the
 * five message boxes and the slot table. Returns self. */
void port_IllustDemo_CreateWithMessage(CPUState* ctx) {
    const u32 self = ctx->gpr[3], script = ctx->gpr[5], package = ctx->gpr[6];
    guest_call(ctx, FN_TOBJECT_CTOR, self);
    g_w32(ctx, self + OBJ_VTABLE, ILLUST_DEMO_VTABLE);
    guest_call(ctx, PSO3_IllustDemo_CreatePackage, package, G_CARDRULER_HI);
    /* picture object (+0x1C) */
    u32 picture = guest_call(ctx, FN_HEAP_ALLOC, 0x5C);
    if (picture) picture = guest_call(ctx, PSO3_Object_CreateWithAlloc, picture, self);
    g_w32(ctx, self + ILLUST_PICTURE, picture);
    /* 0x8047F230 helper object (+0xC8) */
    u32 helper = guest_call(ctx, FN_HEAP_ALLOC, 0x4C);
    if (helper) helper = guest_call(ctx, PSO3_TObj8047f230_Ctor, helper, self);
    g_w32(ctx, self + ILLUST_HELPER, helper);
    guest_call(ctx, PSO3_AePackage_CreateWithAlloc, self, script, package);
    guest_call(ctx, PSO3_TMessageText_CreateWithFlag, self);
    guest_call(ctx, PSO3_Table_ResetSlotsB0, self);
    ctx->gpr[3] = self;
}

/* ===================================================================================== */
/* Windows                                                                                */
/* ===================================================================================== */

/* TAeLayer fields (named in readability round 3). */
enum {
    AELAYER_EMBEDDED = 0x1C,   /* TAeLayer: embedded layout element */
};

/* PSO3_TWindowTacticalSituation_Ctor (802F4F2C, 85 instructions). r3 window, r4 parent,
 * r5 owner. Creates the callback window (placed at UI widget 0x1B, size 0x8042C23C), the 0x5C
 * package, the 0x16/0x10 AE layer and clears the 4x8 cell table at +0x2C and four words at +0xAC.
 * Returns self. */
void port_TWindowTacticalSituation_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], owner = ctx->gpr[5];
    guest_call(ctx, FN_TOBJECT_CTOR, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowTacticalSituation);
    const u32 tasks = g_u32(ctx, SMALL_DATA(-0x6698));
    g_w32(ctx, self + UIOBJ_CLASS_WORD, tasks);
    g_w32(ctx, self + TACSIT_OWNER, owner);
    g_w32(ctx, self + 0x1C, 0);
    /* callback window; placed at the widget position, sized from data, then adopted by this window */
    const u32 created = guest_call(ctx, PSO3_TWindowCallBack_Create_Thunk, PSO3_Window_DrawScaledPanelB_Thunk, tasks);   /* TWindowCallBack_Create_Thunk */
    g_w32(ctx, self + TACSIT_CALLBACK_WINDOW, created);
    if (g_u32(ctx, self + TACSIT_CALLBACK_WINDOW)) {
        const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, TACSIT_WIDGET_ID);
        g_w32(ctx, G_TACSIT_WIDGET_POS, pos);
        guest_call(ctx, PSO3_Vec2_Copy_8002AE98, g_u32(ctx, self + TACSIT_CALLBACK_WINDOW) + CBWIN_POS, pos);
        const u32 window = g_u32(ctx, self + TACSIT_CALLBACK_WINDOW);
        guest_call(ctx, PSO3_Vec2_Copy_8002AE98, window + CBWIN_SIZE, TACSIT_CALLBACK_SIZE_DATA, window);
        guest_call(ctx, PSO3_TWindow_SyncRectFromTarget_8014E8F0, g_u32(ctx, self + TACSIT_CALLBACK_WINDOW));
        guest_call(ctx, PSO3_TWindow_ResetOpenState, g_u32(ctx, self + TACSIT_CALLBACK_WINDOW));
        guest_call(ctx, FN_TOBJECT_SETPARENT, g_u32(ctx, self + TACSIT_CALLBACK_WINDOW), self);
    }
    /* 0x5C package and its AE layer */
    u32 package = guest_call(ctx, FN_HEAP_ALLOC, 0x5C);
    if (package) package = guest_call(ctx, PSO3_TWindowTacticalSituation_PackageCtor, package, self, TACSIT_PACKAGE_DATA);  /* PackageCtor */
    g_w32(ctx, self + TACSIT_PACKAGE, package);
    const u32 layer = guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + TACSIT_PACKAGE), 0x16, 0x10);  /* TAeLayer_Create */
    g_w32(ctx, self + TACSIT_LAYER, layer);
    guest_call(ctx, PSO3_CardObjFlags_Set20_8024F244, g_u32(ctx, self + TACSIT_LAYER) + AELAYER_EMBEDDED);
    /* clear the 4 x 8 cell table and the four extra words */
    for (u32 row = 0; row < 4; row++) {
        for (u32 cell = 0; cell < 8; cell++) g_w32(ctx, self + TACSIT_CELLS + row * TACSIT_CELL_ROW_STRIDE + cell * 4, 0);
        g_w32(ctx, self + TACSIT_EXTRA_WORDS + row * 4, 0);
    }
    ctx->gpr[3] = self;
}

/* TVerticalMenuWindowC fields */
enum { VMENU_PARTS = 0x24, VMENU_SCROLL_PARAMS = 0x6C, VMENU_FLAGS = 0x74, VMENU_FLAG_NO_CURSOR_BAR = 0x80,
       VMENU_COUNT_VALUE = 0x76,     /* signed half passed to the count fraction */
       VMENU_CHILD = 0x84, VMENU_SCROLLBAR = 0x88, VMENU_COUNT = 0x8C };

/* PSO3_TVerticalMenuWindowC_Render (80173974, 44 instructions). r3 menu window.
 * Build the scrolled draw parameters, dispatch flag 0x80000, update window parts, draw the cursor
 * bar (unless +0x74 bit 0x80), the count fraction (+0x8C > 0), the +0x84 child and the
 * +0x88 scrollbar. */
void port_TVerticalMenuWindowC_Render(CPUState* ctx) {
    const u32 window = ctx->gpr[3];
    const u32 params = guest_call(ctx, PSO3_TWindow_BuildDrawParamsScrolled, window);         /* BuildDrawParamsScrolled */
    /* dispatch on window flag 0x80000 */
    guest_call(ctx, PSO3_TWindow_DispatchByFlag80000, window, params);                   /* DispatchByFlag80000 */
    guest_call(ctx, PSO3_WinParts_UpdateAll, window, window + VMENU_PARTS, params);
    if (!(g_u16(ctx, window + VMENU_FLAGS) & VMENU_FLAG_NO_CURSOR_BAR)) guest_call(ctx, PSO3_TWindowMenu_DrawCursorBarIfSelectable, window, params);
    /* count fraction, only when the count is positive */
    const u32 count = g_u32(ctx, window + VMENU_COUNT);
    ctx->gpr[6] = count;
    if ((s32)count > 0)
        guest_call(ctx, PSO3_WinIcon_DrawCountFraction, window, params, (u32)g_s16(ctx, window + VMENU_COUNT_VALUE), count);   /* DrawCountFraction */
    /* the child, then the scrollbar */
    u32 child = g_u32(ctx, window + VMENU_CHILD);
    ctx->gpr[3] = child;
    if (child) guest_call(ctx, PSO3_Thunk_80182978, child, params);
    child = g_u32(ctx, window + VMENU_SCROLLBAR);
    ctx->gpr[3] = child;
    if (child) guest_call(ctx, PSO3_TWindowMenu_DrawScrollbarIfNeeded, child, params, window + VMENU_SCROLL_PARAMS);   /* DrawScrollbarIfNeeded */
}

/* ===================================================================================== */
/* Player objects                                                                         */
/* ===================================================================================== */

/* Fields shared by the field objects (players, chairs, spawn records). */
enum { OBJ_SLOT = 0x1C,          /* player slot (half) */
       OBJ_POS = 0x38,           /* position vec3 */
       OBJ_ROT = 0x5C,           /* rotation vec3 (Y at +4) */
       OBJ_ANGLE_Y = 0x60,       /* facing angle */
       PLAYER_FACING_WORD = 0x3EC,
       CHARREC_LEVEL_SOURCE = 0x88,   /* in the character record: what the level is read from */
       LEVEL_ENTRY_SIZE = 0x0C, PLAYER_STAT_COUNT = 6 };
/* 6x24 "set position and reset" subcommand: the byte-swapped record on the stack (record = sp + 8). */
enum { STK_RESET_RECORD = 8, STK_RESET_SLOT = 0x0A, STK_RESET_FACING = 0x0C, STK_RESET_POS = 0x10 };

/* PSO3_TObjPlayer_GetInputByDeviceKind (800CD848, 42 instructions). r3 player, r4 kind.
 * Dispatch through the 16-entry jump table at 0x804509BC to the controller query for the kind;
 * larger kinds use the weapon motion kind. Returns the query's result. */
void port_TObjPlayer_GetInputByDeviceKind(CPUState* ctx) {
    static const u32 query[16] = {
        PSO3_TObjPlayer_GetWeaponMotionKind, PSO3_TObjPlayer_GetWeaponMotionKind, PSO3_Scene_IsInBattleStage_Thunk2, PSO3_Scene_IsInBattleStage_Thunk2, PSO3_TObjPlayer_Controller_Vf78, PSO3_TObjPlayer_Controller_Vf44, PSO3_TObjPlayer_Controller_Vf48, PSO3_TObjPlayer_Controller_Vf4C,
        PSO3_TObjPlayer_Controller_Vf40, PSO3_TObjPlayer_Controller_Vf74, PSO3_TObjPlayer_Controller_Vf54, PSO3_TObjPlayer_Controller_Vf70_b, PSO3_TObjPlayer_Controller_Vf70, PSO3_TObjPlayer_Controller_Vf68, PSO3_TObjPlayer_Controller_Vf60, PSO3_TObjPlayer_Controller_Vf6C };
    const u32 player = ctx->gpr[3], kind = ctx->gpr[4];
    if (kind > 15) guest_call(ctx, PSO3_TObjPlayer_GetWeaponMotionKind, player);
    else guest_call(ctx, query[kind], player, G_SWITCHDATA_D_09BC, 0x80450000u);
}

/* PSO3_TObjPlayer_Sub6x24_SetPositionReset (800CE300, 49 instructions). r3 6x24 subcommand.
 * Copy and byte-swap the packet into a stack record; for a valid target player copy its position
 * and the facing word (+0x3EC/+0x60), refresh its hit centre and state flags, start the
 * 2-frame count-over timer (callback 800CE3C4) and reattach the camera for state 1. */
void port_TObjPlayer_Sub6x24_SetPositionReset(CPUState* ctx) {
    const u32 packet = ctx->gpr[3], sp = port_frame_enter(ctx, 0x30), record = sp + STK_RESET_RECORD;
    guest_call(ctx, PSO3_TObjPlayer_InitSub24, record);
    guest_call(ctx, PSO3_TObjPlayer_Sub24_Copy, record, packet);
    guest_call(ctx, PSO3_TObjPlayer_ByteSwapSub24, record);                            /* ByteSwapSub24 */
    if (guest_call(ctx, PSO3_SubCmd_ValidateFieldObjTargetVec3Alt2, record)) {                      /* ValidateFieldObjTargetVec3Alt2 */
        const u32 player = guest_call(ctx, FN_PLAYER_BY_SLOT, g_u16(ctx, sp + STK_RESET_SLOT));
        if (player) {
            guest_call(ctx, PSO3_TObjFieldBase_CopyPosTo, player, sp + STK_RESET_POS);
            const u32 facing = g_u32(ctx, sp + STK_RESET_FACING);
            g_w32(ctx, player + PLAYER_FACING_WORD, facing);
            g_w32(ctx, player + OBJ_ANGLE_Y, facing);
            guest_call(ctx, PSO3_TObjEnemyBase_UpdateHitCenter, player);                    /* UpdateHitCenter */
            guest_call(ctx, PSO3_TObjPlayer_SetFlag334_4000, player);                    /* SetFlag334_4000 */
            guest_call(ctx, PSO3_TObjPlayer_CallHeldItemVfA8, player);                    /* CallHeldItemVfA8 */
            const u32 slot = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, player);   /* GetU16_1C */
            guest_call(ctx, PSO3_TPlyOnCountOver_Create, slot, 2, PSO3_TObjPlayer_ClearFlag334_4000_Thunk);       /* TPlyOnCountOver_Create */
            if (guest_call(ctx, PSO3_TObjPlayer_IsState324Eq1, player))                /* IsState324Eq1 */
                guest_call(ctx, PSO3_TObjPlayer_AttachCameraTargets, player, 0);              /* AttachCameraTargets */
        }
    }
    port_frame_leave(ctx, 0x30);
}

/* PSO3_PlyLevelTbl_ComputeStats (800D3C48, 69 instructions). r3 class, r4 level source,
 * r5 output stats (six halves). Start from the class base stats, then for every level up to the
 * current one add the six growth bytes of its 12-byte table entry, each capped by the class
 * stat-cap table. */
void port_PlyLevelTbl_ComputeStats(CPUState* ctx) {
    static const u32 growth_byte[PLAYER_STAT_COUNT] = { PSO3_Object_GetByte0C, PSO3_Object_GetByte1, PSO3_Object_GetByte2, PSO3_Object_GetByte3, PSO3_Object_GetByte4, PSO3_Object_GetByte5 };
    const u32 cls = ctx->gpr[3], source = ctx->gpr[4], stats = ctx->gpr[5];
    const s32 level = (s32)guest_call(ctx, PSO3_GetLevel, source);
    const u32 base = guest_call(ctx, PSO3_GetClassBaseStats, cls);
    guest_call(ctx, PSO3_Struct0e_CopyShorts, stats, base);
    u32 entry = guest_call(ctx, PSO3_GetLevelEntry, cls, 0);
    if (!entry) return;
    const u32 caps = guest_call(ctx, PSO3_GetStatCapTable, cls);
    for (s32 i = 0; i < level; i++) {
        entry += LEVEL_ENTRY_SIZE;
        for (u32 stat = 0; stat < PLAYER_STAT_COUNT; stat++) {
            const u32 value = guest_call(ctx, growth_byte[stat], entry);
            guest_call(ctx, PSO3_ApplyStatGrowth, value & 0xFF, stats + stat * 2, (u32)g_s16(ctx, caps + stat * 2));  /* ApplyStatGrowth */
        }
    }
}

/* PSO3_TObjPlayer_Ctor (800DB01C, 103 instructions). r3 player, r4 parent, r5 character
 * record, r6 slot. TObjEnemyBase construction, every member sub-object in layout order,
 * initial state, control kind 7, character visual, level stats from record+0x88, empty
 * inventory. Returns self. */
void port_TObjPlayer_Ctor(CPUState* ctx) {
    static const struct { u16 off; u32 ctor; } members[] = {
        { 0x340, PSO3_TObjPlayer_List450b10_Ctor }, { 0x34C, PSO3_TObjPlayer_Sub1d4bb4_Ctor }, { 0x360, PSO3_Bits32_CtorViaThunk2 }, { 0x374, PSO3_TObjPlayer_MatUsage_Init },
        { 0x380, PSO3_Struct_InitTriple }, { 0x41C, PSO3_Bits32_Ctor }, { 0x428, PSO3_TObjPlayer_TechLevels428_Ctor }, { 0x4AC, PSO3_TNpcPlayer_TargetPairs_Construct },
        { 0x500, PSO3_ConstructArrayViaThunk18 }, { 0x550, PSO3_Struct10_InitSentinel }, { 0x5B0, PSO3_TObjPlayer_MagHolder4AC_Ctor }, { 0x5E0, PSO3_TObjPlayer_ScaleEffect5B0_Ctor },
        { 0x5F0, PSO3_TObjPlayer_Sub464_Ctor }, { 0x5FC, PSO3_TObjPlayer_Vec3_Ctor }, { 0x608, PSO3_TObjPlayer_MaterialState_Ctor }, { 0x634, PSO3_TObjPlayer_Sub3b8_Ctor },
        { 0x63C, PSO3_TObjPlayer_BitsEntry_Ctor }, { 0x644, PSO3_TObjPlayer_Obj450af8_Ctor }, { 0x64C, PSO3_TObjPlayer_ClearVec3 }, { 0x658, PSO3_TObjPlayer_Motion5_Init },
        { 0x66C, PSO3_TObjPlayer_ScaleVec_Ctor }, { 0x678, PSO3_TObjPlayer_TargetRef_Init }, { 0x6AC, PSO3_TObjPlayer_PosHistory_Ctor }, { 0x730, PSO3_TObjPlayer_Entry_CtorRet },
        { 0x744, PSO3_TObjPlayer_LookEntry_Init }, { 0x754, PSO3_TObjPlayer_SetFloatAndMatch }, { 0x7C4, PSO3_TForceOperate_ClearSkillsIfClass }, { 0x7C8, PSO3_TObjPlayer_ClearU32_b },
        { 0x7CC, PSO3_TObjPlayer_Status550_Ctor }, { 0x828, PSO3_TObjPlayer_Entry_Ctor1e2c }, { 0x830, PSO3_TObjPlayer_TargetEntry_Ctor }, { 0x84C, PSO3_TObjPlayer_ZeroVec3_b },
        { 0x858, PSO3_Bits32_Ctor }, { 0xD04, PSO3_TObjPlayer_EquipSlots_Ctor }, { 0xDAC, PSO3_Struct_Clear8Bytes3 } };
    const u32 self = ctx->gpr[3], record = ctx->gpr[5], slot = ctx->gpr[6];
    guest_call(ctx, PSO3_TObjEnemyBase_Ctor, self);                              /* PSO3_TObjEnemyBase_Ctor(self, parent r4, ...) */
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjPlayer);
    ctx->gpr[4] = 0x80450000u;
    for (unsigned i = 0; i < sizeof members / sizeof members[0]; i++) guest_call(ctx, members[i].ctor, self + members[i].off);
    g_w32(ctx, self + UIOBJ_CLASS_WORD, g_u32(ctx, G_PTR_CLASSNAME_TOBJPLAYER));
    guest_call(ctx, PSO3_TObjPlayer_InitState, self);
    g_w16(ctx, self + OBJ_SLOT, slot);
    guest_call(ctx, PSO3_TObjPlayer_SetControlKind, self, 7);                           /* SetControlKind */
    guest_call(ctx, PSO3_TObjPlayer_ApplyCharVisual, self, record);                      /* ApplyCharVisual */
    guest_call(ctx, PSO3_TObjPlayer_InitLevelStats, self, record + CHARREC_LEVEL_SOURCE);               /* InitLevelStats */
    guest_call(ctx, PSO3_TObjPlayer_InitInventoryEmpty, self);                              /* InitInventoryEmpty */
    ctx->gpr[3] = self;
}

/* ===================================================================================== */
/* Photon chair (lobby)                                                                   */
/* ===================================================================================== */

enum { CHAIR_PHASE = 0x94, CHAIR_FADE_A = 0x98, CHAIR_FADE_B = 0xB4, CHAIR_PARTICLE = 0xD0,
       CHAIR_TEXLIST = 0x24, CHAIR_SCALE = 0x68,
       CHAIR_ATTACH_SEAT = 2,            /* attach-point kind asked from the owner: the seat */
       PLAYER_VF_ATTACH_POS = 0x104,     /* owner virtual: attach position (kind, out vec3) */
       STK_CHAIR_DIM = 8, STK_CHAIR_COLOR = 0x18, STK_CHAIR_SEAT = 0x28 };
#define CHAIR_FADE_OUT_RATE_F32  CONST_POOL(-0x4A08)   /* f32 2.0 */
#define CHAIR_GONE_LEVEL_F32     CONST_POOL(-0x4A04)   /* f32 0.0: layer A level at which the chair is deleted */
#define CHAIR_DIM_SCALE_F32      CONST_POOL(-0x4A10)   /* f32 0.5: layer B colour scale */
#define CHAIR_SEAT_DROP_F32      CONST_POOL(-0x4A0C)   /* f32 4.6: how far the chair sits below the seat point */
#define FN_CHAIR_OWNER_SLOT PSO3_TPlyPhotonChair_GetOwnerSlot

/* PSO3_TPlyPhotonChair_Update (801D4D88, 60 instructions). r3 chair.
 * Deleted without its owner. Phase 0 fades both glow layers in; once the owner leaves the chair
 * state (flag 334 bit 26 clear) phase 1 starts fading out at rate r2-0x4A08 and the chair is
 * deleted when layer A reaches r2-0x4A04. */
void port_TPlyPhotonChair_Update(CPUState* ctx) {
    const u32 chair = ctx->gpr[3];
    /* the chair needs its owner */
    const u32 slot = guest_call(ctx, FN_CHAIR_OWNER_SLOT, chair);
    const u32 owner = guest_call(ctx, FN_PLAYER_BY_SLOT, slot & 0xFFFF);
    if (!owner) { guest_call(ctx, FN_MARK_DELETE, chair); return; }
    if (g_u32(ctx, chair + CHAIR_PHASE) == 0 && !guest_call(ctx, PSO3_TObjPlayer_TestFlag334Bit26, owner)) {   /* TestFlag334Bit26 */
        g_w32(ctx, chair + CHAIR_PHASE, 1);
        static const u32 layers[2] = { CHAIR_FADE_A, CHAIR_FADE_B };
        for (unsigned i = 0; i < 2; i++) {
            guest_call(ctx, PSO3_TPlyPhotonChair_SetFadeMode, chair + layers[i]);           /* SetFadeMode */
            set_fpr(ctx, 1, g_f32(ctx, CHAIR_FADE_OUT_RATE_F32));
            guest_call(ctx, PSO3_TPlyPhotonChair_SetFadeRate, chair + layers[i]);           /* SetFadeRate(f1) */
        }
    }
    /* phase 0 fades both layers in, phase 1 fades them out and deletes the chair */
    const s32 phase = g_s32(ctx, chair + CHAIR_PHASE);
    if (phase == 0) {
        guest_call(ctx, PSO3_Float_AccumulateByState, chair + CHAIR_FADE_A);
        guest_call(ctx, PSO3_Float_AccumulateByState, chair + CHAIR_FADE_B);
    } else if (phase == 1) {
        guest_call(ctx, PSO3_Float_SubtractByState, chair + CHAIR_FADE_A);
        guest_call(ctx, PSO3_Float_SubtractByState, chair + CHAIR_FADE_B);
        guest_call(ctx, PSO3_Object_GetFloatC, chair + CHAIR_FADE_A);            /* PSO3_Object_GetFloatC -> f1 */
        set_fpr(ctx, 0, g_f32(ctx, CHAIR_GONE_LEVEL_F32));
        if (ctx->fpr[1] < ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0]) guest_call(ctx, FN_MARK_DELETE, chair);
    }
}

/* PSO3_TPlyPhotonChair_Render (801D4C00, 87 instructions). r3 chair.
 * Take the particle colour, ask the owner (virtual +0x104, kind 2) for the seat position, place
 * the chair there (Y minus r2-0x4A0C) with the owner's rotation, and for a visible owner draw
 * glow layer B with the scaled colour (layer A with the full colour when the draw-line
 * controller exists), restoring the particle colour afterwards. */
void port_TPlyPhotonChair_Render(CPUState* ctx) {
    const u32 chair = ctx->gpr[3], sp = port_frame_enter(ctx, 0x40);
    const u32 slot = guest_call(ctx, FN_CHAIR_OWNER_SLOT, chair);
    const u32 owner = guest_call(ctx, FN_PLAYER_BY_SLOT, slot & 0xFFFF);
    if (owner) {
        const u32 color = sp + STK_CHAIR_COLOR, dim = sp + STK_CHAIR_DIM, seat = sp + STK_CHAIR_SEAT;
        guest_call(ctx, PSO3_TPlyPhotonChair_ParticleDrawCallback, chair + CHAIR_PARTICLE, color);     /* ParticleDrawCallback */
        /* dimmed colour for layer B: components 1..3 scaled by 0.5, component 0 kept */
        const double scale = g_f32(ctx, CHAIR_DIM_SCALE_F32);
        set_fpr(ctx, 3, scale);
        set_fpr(ctx, 2, round_to_single(scale * g_f32(ctx, color + 4)));
        set_fpr(ctx, 1, round_to_single(scale * g_f32(ctx, color + 8)));
        set_fpr(ctx, 4, g_f32(ctx, color));
        set_fpr(ctx, 0, round_to_single(scale * g_f32(ctx, color + 12)));
        write_f32(ctx, dim, ctx->fpr[4]); write_f32(ctx, dim + 4, ctx->fpr[2]);
        write_f32(ctx, dim + 8, ctx->fpr[1]); write_f32(ctx, dim + 12, ctx->fpr[0]);
        /* seat position from the owner */
        guest_call(ctx, g_u32(ctx, g_u32(ctx, owner + OBJ_VTABLE) + PLAYER_VF_ATTACH_POS), owner, CHAIR_ATTACH_SEAT, seat);
        write_f32(ctx, chair + OBJ_POS, g_f32(ctx, seat));
        set_fpr(ctx, 1, g_f32(ctx, seat + 4));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[1] - g_f32(ctx, CHAIR_SEAT_DROP_F32)));
        write_f32(ctx, chair + OBJ_POS + 4, ctx->fpr[0]);
        set_fpr(ctx, 0, g_f32(ctx, seat + 8));
        write_f32(ctx, chair + OBJ_POS + 8, ctx->fpr[0]);
        /* copy the owner's rotation */
        guest_call(ctx, PSO3_Copy12Bytes, chair + OBJ_ROT, owner + OBJ_ROT);
        if (guest_call(ctx, PSO3_TObjPlayer_IsCFCNull_80032164, owner)) {
            guest_call(ctx, PSO3_ParticleCtrl_CopyRgba_Thunk8, chair + CHAIR_PARTICLE);          /* CopyRgba_Thunk8 */
            guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, chair + CHAIR_TEXLIST));
            guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
            guest_call(ctx, PSO3_Nj_Translate_80388288, chair + OBJ_POS);
            guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, chair + OBJ_ANGLE_Y));
            guest_call(ctx, PSO3_Nj_ScaleV_80388228, chair + CHAIR_SCALE);
            /* draw layer A with the full colour if the draw-line controller exists, else layer B dimmed */
            const int full = guest_call(ctx, PSO3_TAdDrawLineCtrl_GetInstance) != 0;            /* TAdDrawLineCtrl_GetInstance */
            const u32 layer = chair + (full ? CHAIR_FADE_A : CHAIR_FADE_B);
            guest_call(ctx, PSO3_Nj_SetMaterialNoLight, chair + CHAIR_PARTICLE, full ? color : dim);   /* Nj_SetMaterialNoLight */
            guest_call(ctx, g_u32(ctx, g_u32(ctx, layer + 4) + 0x0C), layer);
            guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
            guest_call(ctx, PSO3_ParticleCtrl_CopyRgba_Thunk9, chair + CHAIR_PARTICLE);          /* CopyRgba_Thunk9 */
        }
    }
    port_frame_leave(ctx, 0x40);
}

/* ===================================================================================== */
/* Shared float helpers for fused multiply-add and float-to-int conversion                */
/* ===================================================================================== */

/* fmadds: a*c+b rounded once to single (the recompiler's ppc_fma), into fpr[out] */
static void fmadds_to_fpr(CPUState* ctx, unsigned out, double a, double c, double b) {
    double value;
    if (ppc_fma(ctx, a, c, b, true, false, false, &value)) set_fpr(ctx, out, value);
}
/* fctiwz into fpr[reg] followed by stfd at `at`; returns the integer word (low half) */
static u32 fctiwz_store105(CPUState* ctx, unsigned reg, double value, u32 at) {
    u64 bits;
    union { u64 u; double d; } v;
    if (ppc_fctiw(ctx, value, true, &bits)) { v.u = bits; ctx->fpr[reg] = v.d; }
    v.d = ctx->fpr[reg];
    g_w32(ctx, at, (u32)(v.u >> 32));
    g_w32(ctx, at + 4, (u32)v.u);
    return (u32)v.u;
}

/* ===================================================================================== */
/* Battle HUD, cursor and timers                                                          */
/* ===================================================================================== */

enum { STK_BLEND_PROGRESS = 8, STK_BLEND_QUAD = 0x0C };
#define BLEND_FLOOR_F32      G_BLEND_FLOOR_F32   /* f32 0.0 */
#define BLEND_FULL_F32       G_BLEND_FULL_F32   /* f32 1.0 */
#define ALPHA_MAX_F32        CONST_POOL(-0x4180)   /* f32 255.0 */
#define BLEND_QUAD_TEMPLATE  G_BLEND_QUAD_TEMPLATE           /* the 64-byte full-screen quad */

/* Battle fields (named in readability round 3). */
enum {
    BLENDQUAD_COLOR = 0xC,   /* u32 vertex colour of each quad vertex (stride 0x10) */
};

/* PSO3_Battle_UpdatePhaseWindowBlend (80228EF0, 62 instructions). In scene 7 only.
 * Ask the battle clock how far into phase window 7 it is, turn the complement (r2-0x4184 minus
 * it, not below r2-0x4188) into an alpha, set additive blending and draw the four-vertex
 * full-screen quad from 0x80419B68 with that alpha. */
void port_Battle_UpdatePhaseWindowBlend(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x50);
    if (guest_call(ctx, PSO3_Scene_GetCurrentId_802304C4) == 7) {
        const u32 progress = sp + STK_BLEND_PROGRESS, quad = sp + STK_BLEND_QUAD;
        const double floor = g_f32(ctx, BLEND_FLOOR_F32);
        set_fpr(ctx, 0, floor);
        write_f32(ctx, progress, floor);
        /* progress through phase window 7 */
        guest_call(ctx, PSO3_BattleTime_IsInPhaseWindow, 7, 0, 0, progress, 0);
        set_fpr(ctx, 2, g_f32(ctx, BLEND_FULL_F32));
        set_fpr(ctx, 0, floor);
        set_fpr(ctx, 1, round_to_single(ctx->fpr[2] - g_f32(ctx, progress)));
        write_f32(ctx, progress, ctx->fpr[1]);
        if (ctx->fpr[1] < ctx->fpr[0]) write_f32(ctx, progress, ctx->fpr[0]);
        set_fpr(ctx, 1, g_f32(ctx, progress));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[1] * floor));
        write_f32(ctx, progress, ctx->fpr[0]);
        /* additive blending */
        guest_call(ctx, PSO3_Nj_ColorBlendingMode_8038B390, 0, 8);
        guest_call(ctx, PSO3_Nj_ColorBlendingMode_8038B390, 1, 6);
        set_fpr(ctx, 1, g_f32(ctx, ALPHA_MAX_F32));
        set_fpr(ctx, 0, g_f32(ctx, progress));
        set_fpr(ctx, 1, round_to_single(ctx->fpr[1] * ctx->fpr[0]));
        /* alpha = 255 * progress, in the top byte */
        const u32 alpha = guest_call(ctx, FN_CVT_FP2UNSIGNED) << 24;
        /* copy the quad template and give all four vertices the colour */
        for (u32 i = 0; i < 64; i += 4) g_w32(ctx, quad + i, g_u32(ctx, BLEND_QUAD_TEMPLATE + i));
        for (u32 v = 0; v < 4; v++) g_w32(ctx, quad + BLENDQUAD_COLOR + v * 0x10, alpha);   /* vertex colours */
        guest_call(ctx, 0x80391F78u, 1, 0x80419BA4u, sp + 0x48, alpha);
        guest_call(ctx, 0x80391E34u, quad, 4);
        guest_call(ctx, 0x80391E14u);
    }
    port_frame_leave(ctx, 0x50);
}

enum { BOARDVIEW_FRAME = 0x1C, BOARDVIEW_MARKER = 0xA1C };
#define CURSOR_SEAT_BITS          0x3001Eu             /* the seat bits that show the cursor */
#define CURSOR_PULSE_STEP         0x670u               /* sine angle units per frame */
#define CURSOR_ONE_F32            CONST_POOL(-0x47E4)  /* f32 1.0 */
#define CURSOR_PULSE_F32          CONST_POOL(-0x47D8)  /* f32 0.5 */
#define CURSOR_ALPHA_MAX_F32      CONST_POOL(-0x47D4)  /* f32 255.0 */
#define CURSOR_MARKER_SCALE_F32   CONST_POOL(-0x47D0)  /* f32 0.95 */
#define CURSOR_LOW_F32            SMALL_DATA(-0x7078)  /* f32 0.5 */

/* PSO3_TBoardViewHelpers_RenderCursor (801E8750, 89 instructions). r3 board view.
 * When the active player's seat has cursor bits 0x3001E, pulse the alpha with a sine of the
 * frame counter (+0x1C * 0x670), modulate the cursor colour and draw the four cursor glyph
 * quadrants; then refresh the +0xA1C marker with scale r2-0x47D0. */
void port_TBoardViewHelpers_RenderCursor(CPUState* ctx) {
    const u32 view = ctx->gpr[3];
    guest_call(ctx, PSO3_ActionList_FindActive, view);
    const u32 board = guest_call(ctx, PSO3_Obj_Get61A0_80158288, ctx->gpr[3]);
    if (!board) return;
    guest_call(ctx, PSO3_ActionList_FindActive, view);
    const u32 seat0 = guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, ctx->gpr[3]);
    const u32 bits = guest_call(ctx, PSO3_GetU32At5de4Indexed_8021AE48, board, (u32)(s32)(s16)seat0);   /* GetU32At5de4Indexed */
    ctx->gpr[4] = 0x30000u;
    if (!(bits & CURSOR_SEAT_BITS)) return;
    guest_call(ctx, PSO3_ActionList_FindActive, view);
    const u32 seat = (u32)(s32)(s16)guest_call(ctx, PSO3_Card_GetSeatIndex_801DD2DC, ctx->gpr[3]);
    guest_call(ctx, PSO3_Nj_Sin_80384780, g_u32(ctx, view + BOARDVIEW_FRAME) * CURSOR_PULSE_STEP);  /* PSO3_Nj_Sin -> f1 */
    const double half = g_f32(ctx, CURSOR_ONE_F32), low = g_f32(ctx, CURSOR_LOW_F32);
    set_fpr(ctx, 4, low);
    set_fpr(ctx, 3, round_to_single(half + ctx->fpr[1]));
    set_fpr(ctx, 2, g_f32(ctx, CURSOR_PULSE_F32));
    set_fpr(ctx, 1, round_to_single(half - low));
    set_fpr(ctx, 0, g_f32(ctx, CURSOR_ALPHA_MAX_F32));
    set_fpr(ctx, 2, round_to_single(ctx->fpr[2] * ctx->fpr[3]));
    fmadds_to_fpr(ctx, 1, ctx->fpr[2], ctx->fpr[1], low);
    set_fpr(ctx, 1, round_to_single(ctx->fpr[0] * ctx->fpr[1]));
    const u32 alpha = guest_call(ctx, FN_CVT_FP2UNSIGNED);
    const u32 color = guest_call(ctx, PSO3_Color_Modulate_Thunk2, view, (alpha << 24) | 0x00FFFFFFu);   /* Color_Modulate_Thunk2 */
    static const struct { u8 off, part; } glyphs[4] = { { 0x58, 1 }, { 0x64, 3 }, { 0x70, 0 }, { 0x7C, 2 } };
    for (unsigned i = 0; i < 4; i++)
        guest_call(ctx, PSO3_UiText_DrawFont10, view + glyphs[i].off, color, 0x08000000u + glyphs[i].part, seat);   /* DrawFont10 */
    const u32 marker = g_u32(ctx, view + BOARDVIEW_MARKER);
    ctx->gpr[3] = marker;
    if (marker) {
        set_fpr(ctx, 1, g_f32(ctx, CURSOR_MARKER_SCALE_F32));
        guest_call(ctx, PSO3_Vec3_Copy_ThunkS, marker);
    }
}

enum { HUD_DIRECTORS = 0x5A18, HUD_DIRECTOR_FLAGS = 0x5A28, HUD_DIRECTOR_TIMERS = 0x5B90, HUD_CLEARED_WORDS = 0x76F0,
       HUD_DIRECTOR_TIMER_INIT = 10000, CARD_CAMERA_DIRECTOR_SIZE = 0xEC };
#define HUD_RESET_SLOT SMALL_DATA(-0x4348)

/* PSO3_BattleHud_Create (802553B0, 86 instructions).
 * Create the four per-player card camera directors (shared block 0x804E40F0 +0x5A18, timers 10000
 * at +0x5B90, flags at +0x5A28), clear the HUD work areas, reset r13-0x4348, apply the four window
 * presets and load the stage camera REL. */
void port_BattleHud_Create(CPUState* ctx) {
    const u32 hud = G_DIRECTOR_BASE;
    /* one camera director per player */
    for (u32 i = 0; i < 4; i++) {
        u32 director = guest_call(ctx, FN_HEAP_ALLOC, CARD_CAMERA_DIRECTOR_SIZE);
        if (director) director = guest_call(ctx, PSO3_TCardCameraDirector_Create, director, i);   /* TCardCameraDirector_Create */
        g_w32(ctx, hud + HUD_DIRECTORS + i * 4, director);
        g_w32(ctx, hud + HUD_DIRECTOR_TIMERS + i * 4, HUD_DIRECTOR_TIMER_INIT);
        g_w32(ctx, hud + HUD_DIRECTOR_FLAGS + i * 4, 0);
    }
    for (u32 i = 0; i < 4; i++) g_w32(ctx, hud + HUD_CLEARED_WORDS + i * 4, 0);
    g_w32(ctx, HUD_RESET_SLOT, 0xFFFFFFFFu);
    static const struct { u16 off, size; } areas[] = {
        { 0x5A38, 0x30 }, { 0x5A68, 0x30 }, { 0x5A98, 0x08 }, { 0x5AD0, 0x10 }, { 0x5AA0, 0x30 },
        { 0x7748, 0x160 }, { 0x7700, 0x30 }, { 0x7730, 0x10 }, { 0x7740, 0x08 } };
    /* clear the HUD work areas */
    for (unsigned i = 0; i < sizeof areas / sizeof areas[0]; i++) guest_call(ctx, FN_MEMSET, hud + areas[i].off, 0, areas[i].size);
    /* window presets 0..3 */
    for (u32 i = 0; i < 4; i++) guest_call(ctx, PSO3_Window_ApplyPreset8045af18_8015536C, i);      /* Window_ApplyPreset8045af18 */
    guest_call(ctx, PSO3_Global_InitMinus1);
    guest_call(ctx, PSO3_Stage_LoadCameraRel);
}

enum { MODETIMER_SPRITE = 0x4C, MODETIMER_ANIM = 0x90, MODETIMER_STEADY = 0xD8, MODETIMER_LAST_TIME = 0xDC,
       MODETIMER_SPRITE_LOW = 0x2CC,     /* sprite shown while the time is below the limit */
       MODETIMER_RATE_ALT = 0x19, MODETIMER_RATE = 0x1E, MODETIMER_RATE_UNITS = 0x0C,   /* limit = rate * 12 */
       MODETIMER_STEADY_MAX = 0xC8, MODETIMER_HIDE_DELAY = 0x14 };
#define MODETIMER_STEADY_OFF  (-0x3C98)   /* f32 0.0: pool offset used while the time is unchanged */
#define MODETIMER_CHANGED_OFF (-0x3C94)   /* f32 1.0: pool offset used when it changed or is hidden */

/* PSO3_TCAeLayModeTimer_Update (802797A8, 101 instructions). r3 mode-timer layout.
 * Show the remaining-time counter of the current player: below 25/30 frames x12 (video-mode
 * dependent) it uses sprite 0x2CC and brightens (r2-0x3C98) when unchanged; otherwise hides
 * (sprite -1, r2-0x3C94) after 20 steady frames. Restarts the blink animation when time runs out
 * on the same sprite. Remembers the time in +0xDC. */
void port_TCAeLayModeTimer_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TCAeFrm_Update_8021DAD0, self);
    guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self);
    /* remaining time of the current player */
    const u32 player = guest_call(ctx, PSO3_TObject_CallVf12_801DD254, ctx->gpr[3], 0xFFFFFFFFu);
    s32 time = 0;
    if (player) time = (s32)guest_call(ctx, PSO3_Video_IsModeFlag_Thunk, player);
    s32 limit = (guest_call(ctx, PSO3_Video_IsModeFlag_8000E8D8) ? MODETIMER_RATE_ALT : MODETIMER_RATE) * MODETIMER_RATE_UNITS;
    s32 sprite;
    u32 anim = g_u32(ctx, self + MODETIMER_ANIM);
    /* below the limit show the low-time sprite, else hide */
    if (time < limit) {
        sprite = MODETIMER_SPRITE_LOW;
        ctx->gpr[3] = anim;
        if (anim) {
            set_fpr(ctx, 1, g_f32(ctx, CONST_POOL(g_s32(ctx, self + MODETIMER_LAST_TIME) == time ? MODETIMER_STEADY_OFF : MODETIMER_CHANGED_OFF)));
            guest_call(ctx, PSO3_Ae_SetF30_8024F298, anim);
        }
    } else {
        sprite = -1;
        ctx->gpr[3] = anim;
        if (anim) { set_fpr(ctx, 1, g_f32(ctx, CONST_POOL(MODETIMER_CHANGED_OFF))); guest_call(ctx, PSO3_Ae_SetF30_8024F298, anim); }
    }
    /* sprite changed: swap it (hiding waits MODETIMER_HIDE_DELAY steady frames) */
    if (sprite != g_s32(ctx, self + MODETIMER_SPRITE)) {
        if (sprite < 0) {
            const s32 steady = g_s32(ctx, self + MODETIMER_STEADY);
            ctx->gpr[3] = (u32)steady;
            if (steady < MODETIMER_STEADY_MAX) g_w32(ctx, self + MODETIMER_STEADY, (u32)(steady + 1));
        }
        if (g_s32(ctx, self + MODETIMER_STEADY) >= MODETIMER_HIDE_DELAY || sprite >= 0) {
            g_w32(ctx, self + MODETIMER_STEADY, 0);
            guest_call(ctx, PSO3_TCAeFrm_SetSecondaryOwner_80212A30, self, 0);
            g_w32(ctx, self + MODETIMER_SPRITE, (u32)sprite);
            guest_call(ctx, PSO3_TCAeFrm_RebuildSprite_8021DFF4, self, 0x10);
        }
    } else {
        limit = (guest_call(ctx, PSO3_Video_IsModeFlag_8000E8D8) ? MODETIMER_RATE_ALT : MODETIMER_RATE) * MODETIMER_RATE_UNITS;
        const s32 previous = g_s32(ctx, self + MODETIMER_LAST_TIME);
        ctx->gpr[3] = (u32)previous;
        if (previous >= limit) {
            limit = (guest_call(ctx, PSO3_Video_IsModeFlag_8000E8D8) ? MODETIMER_RATE_ALT : MODETIMER_RATE) * MODETIMER_RATE_UNITS;
            if (time < limit && g_u32(ctx, self + MODETIMER_ANIM)) {
                g_w32(ctx, self + MODETIMER_STEADY, 0);
                guest_call(ctx, PSO3_TCAeFrm_SetSecondaryOwner_80212A30, self, 0);
                guest_call(ctx, PSO3_AeAnim_SetMode_8024F1E4, g_u32(ctx, self + MODETIMER_ANIM), 0);
            }
        }
    }
    /* remember the time */
    g_w32(ctx, self + MODETIMER_LAST_TIME, (u32)time);
}

/* ===================================================================================== */
/* Card battle stage start-up                                                             */
/* ===================================================================================== */

#define FN_DEBUG_LINE PSO3_DebugLog_FileLine   /* PSO3_DebugLog_FileLine(text) */

enum { TCGAME_SIZE = 0x178, WINDOWCTRL_MAIN_SIZE = 0x1C, WINDOWCTRL_SIZE = 0xEC };

/* The common middle of the stage 0C/0D start functions: TCGame, both window controllers, the
 * four default window presets, a debug line and the fog/light set-up. Returns 0 when scene
 * initialization was aborted before TCGame or the windows. */
static int stage_start_body105(CPUState* ctx, u32 last_line) {
    if (guest_call(ctx, PSO3_SceneInit_IsAborted)) return 0;
    if (guest_call(ctx, FN_HEAP_ALLOC, TCGAME_SIZE)) guest_call(ctx, PSO3_TCGame_Ctor, ctx->gpr[3], g_u32(ctx, G_WEIGHT_OWNER_PTR));   /* TCGame_Ctor */
    if (guest_call(ctx, PSO3_SceneInit_IsAborted)) return 0;
    if (guest_call(ctx, FN_HEAP_ALLOC, WINDOWCTRL_MAIN_SIZE)) guest_call(ctx, PSO3_TWindowCtrlMain_Ctor, ctx->gpr[3]);   /* TWindowCtrlMain_Ctor */
    if (guest_call(ctx, FN_HEAP_ALLOC, WINDOWCTRL_SIZE)) guest_call(ctx, PSO3_TWindowCtrl_Ctor, ctx->gpr[3], g_u32(ctx, G_WINDOWCTRL_OWNER));   /* TWindowCtrl_Ctor */
    for (u32 i = 0; i <= 3; i++) guest_call(ctx, PSO3_Window_ApplyDefaultPreset, i);
    guest_call(ctx, FN_DEBUG_LINE, last_line);
    guest_call(ctx, PSO3_Fog_LoadTable);
    guest_call(ctx, PSO3_Fog_InitForScene);
    guest_call(ctx, PSO3_Nop_8002e7b8);
    guest_call(ctx, PSO3_Light_ApplySceneEntry);
    return 1;
}

/* The common start: init table, current-sub hook, card window and info display textures and the
 * battle HUD, each preceded by its debug line (`lines` = six debug text addresses). */
static void stage_start_head105(CPUState* ctx, const u32* lines, u32 init_table, u32 init_count) {
    guest_call(ctx, FN_DEBUG_LINE, lines[0]);
    guest_call(ctx, PSO3_InitTable_RunForward, init_table, init_count);
    guest_call(ctx, FN_DEBUG_LINE, lines[1]);
    guest_call(ctx, PSO3_Scene_CurrentSub_Call4ae38);
    guest_call(ctx, FN_DEBUG_LINE, lines[2]);
    guest_call(ctx, FN_DEBUG_LINE, lines[3]);
    guest_call(ctx, PSO3_Tex_LoadCardWindow);
    guest_call(ctx, FN_DEBUG_LINE, lines[4]);
    guest_call(ctx, PSO3_Tex_LoadInfoDsp);
    guest_call(ctx, FN_DEBUG_LINE, lines[5]);
    guest_call(ctx, PSO3_BattleHud_Create);
}

#define STAGE0D_INIT_TABLE G_STAGE0D_INIT_TABLE
enum { STAGE0D_INIT_COUNT = 0x40 };
#define STAGE0C_INIT_TABLE G_STAGE0C_INIT_TABLE
enum { STAGE0C_INIT_COUNT = 0x48 };
#define FLARE_TEMPLATE     G_FLARE_TEMPLATE    /* 60-byte lens flare template */
#define FLARE_PARAMS       G_FLARE_PARAMS    /* three words that replace template words +0x0C..+0x14 */
enum { FLARE_TEMPLATE_BYTES = 60, STK_FLARE = 8, STK_FLARE_WORDS = 0x14 };

/* PSO3_CardMode0D_Stage0D_Start (802B4BE4, 71 instructions): start card stage 0D. */
void port_CardMode0D_Stage0D_Start(CPUState* ctx) {
    static const u32 lines[6] = { G_STR_MAP_SET_CARD_BATTLE_TOP_F8B0, G_STR_MAP_SET_CARD_BATTLE_AFTER_TABLE_F8C8, G_STR_MAP_SET_CARD_BATTLE_AFTER_ENEMY_F8E8, G_STR_MAP_SET_CARD_BATTLE_AFTER_ITEM_F908, G_STR_MAP_SET_CARD_BATTLE_AFTER_WINDOW_F924, G_STR_MAP_SET_CARD_BATTLE_AFTER_DSP_F944 };
    stage_start_head105(ctx, lines, STAGE0D_INIT_TABLE, STAGE0D_INIT_COUNT);
    stage_start_body105(ctx, G_STR_MAP_SET_CARD_BATTLE_AFTER_ALL_F960);
}

/* PSO3_CardMode0C_Stage0C_Start (802B4A20, 97 instructions): start card stage 0C, then create
 * its lens flare from the 60-byte template at 0x8041F7A4 (words +0x0C..+0x14 replaced by the
 * three words at 0x8041F798) and clear the flare's +0x98 state. */
void port_CardMode0C_Stage0C_Start(CPUState* ctx) {
    static const u32 lines[6] = { G_STR_MAP_SET_CARD_BATTLE_TOP_F7E0, G_STR_MAP_SET_CARD_BATTLE_AFTER_TABLE_F7F8, G_STR_MAP_SET_CARD_BATTLE_AFTER_ENEMY_F818, G_STR_MAP_SET_CARD_BATTLE_AFTER_ITEM_F838, G_STR_MAP_SET_CARD_BATTLE_AFTER_WINDOW_F854, G_STR_MAP_SET_CARD_BATTLE_AFTER_DSP_F874 };
    const u32 sp = port_frame_enter(ctx, 0x50);
    stage_start_head105(ctx, lines, STAGE0C_INIT_TABLE, STAGE0C_INIT_COUNT);
    if (stage_start_body105(ctx, G_STR_MAP_SET_CARD_BATTLE_AFTER_ALL_F890)) {
        const u32 flare = sp + STK_FLARE;
        for (u32 i = 0; i < FLARE_TEMPLATE_BYTES; i += 4) g_w32(ctx, flare + i, g_u32(ctx, FLARE_TEMPLATE + i));
        const u32 w0 = g_u32(ctx, FLARE_PARAMS), w1 = g_u32(ctx, G_CARD_MODE0C_FLARE_PARAMS_B), w2 = g_u32(ctx, G_CARD_MODE0C_FLARE_PARAMS_C);
        g_w32(ctx, sp + STK_FLARE_WORDS, w0); g_w32(ctx, sp + STK_FLARE_WORDS + 4, w1); g_w32(ctx, sp + STK_FLARE_WORDS + 8, w2);
        const u32 effect = guest_call(ctx, PSO3_TEF_LensFlare_Create, flare, w1, w0, FLARE_PARAMS);
        if (effect) guest_call(ctx, PSO3_Object_Clear98, effect);
    }
    port_frame_leave(ctx, 0x50);
}

/* ===================================================================================== */
/* Items, models and NPC templates                                                        */
/* ===================================================================================== */

#define SE_EQUIP        0x40009E0Au   /* equip sound of armor/shields */
#define SE_ITEM6_EQUIP  0x40018A0Cu   /* sound when no kind-6 item is equipped */
enum { SHIELD_SE_OBJECT = 0xF0, SHIELD_OWNER = 0x17C,
       SHIELD_KIND_ARMOR_TIMERS = 0x27, SHIELD_KIND_EFFECT = 0x1A,
       SHIELD_KIND_DEFAULT_FIRST = 0x53, SHIELD_KIND_DEFAULT_LAST = 0x82,
       SHIELD_TIMER_FRAMES = 0x1C2, SHIELD_TIMER_SIZE = 0x2C, SHIELD_EFFECT_SIZE = 0x2C, SHIELD_KIND_EFFECT_SIZE = 0x30 };

/* PSO3_TItemProShield_OnEquipSpawnEffects (80073614, 88 instructions). r3 equipped shield item.
 * Play the equip sound (0x40009E0A at the owner) unless flag 0x40 is set; with an owner (+0x17C)
 * spawn the effect timers of the shield kind (0x27: two 0x1C2-frame armor timers, 0x1A: one
 * effect object) and for kinds 0x53..0x82 the default kind effect. */
void port_TItemProShield_OnEquipSpawnEffects(CPUState* ctx) {
    const u32 item = ctx->gpr[3];
    if (!guest_call(ctx, PSO3_TItem_TestFlag40_8005C534, item))
        guest_call(ctx, PSO3_SE_Play_80130608, SE_EQUIP, g_u32(ctx, item + SHIELD_SE_OBJECT) + OBJ_POS, 0, 0);
    if (!g_u32(ctx, item + SHIELD_OWNER)) return;
    const u32 kind = guest_call(ctx, PSO3_TItemEquipBase_GetByteEE, item) & 0xFF;
    #define FN_OWNER_SLOT PSO3_TItem_GetOwnerSlot
    if (kind == SHIELD_KIND_ARMOR_TIMERS) {
        if (g_u32(ctx, item + SHIELD_OWNER)) {
            static const u32 timers[2] = { PSO3_TItemProArmor_TimerEventCtor_fd60, PSO3_TItemProArmor_TimerEventCtor_fd40 };   /* TimerEventCtor_fd60 / _fd40 */
            for (unsigned i = 0; i < 2; i++) {
                const u32 timer = guest_call(ctx, PSO3_Heap_AllocGame58B0, SHIELD_TIMER_SIZE);
                if (!timer) { if (i) break; else continue; }
                const u32 slot = guest_call(ctx, FN_OWNER_SLOT, item);
                guest_call(ctx, timers[i], timer, g_u32(ctx, item + SHIELD_OWNER), slot, SHIELD_TIMER_FRAMES);
            }
        }
    } else if (kind == SHIELD_KIND_EFFECT) {
        if (g_u32(ctx, item + SHIELD_OWNER)) {
            const u32 effect = guest_call(ctx, FN_HEAP_ALLOC, SHIELD_EFFECT_SIZE);
            if (effect) {
                const u32 slot = guest_call(ctx, FN_OWNER_SLOT, item);
                guest_call(ctx, PSO3_Object_CtorThunk, effect, g_u32(ctx, item + SHIELD_OWNER), slot);
            }
        }
    }
    if (kind >= SHIELD_KIND_DEFAULT_FIRST && kind <= SHIELD_KIND_DEFAULT_LAST) {
        const u32 effect = guest_call(ctx, FN_HEAP_ALLOC, SHIELD_KIND_EFFECT_SIZE);
        if (effect) {
            const u32 slot = guest_call(ctx, FN_OWNER_SLOT, item);
            guest_call(ctx, PSO3_Object_CtorDefault, effect, g_u32(ctx, item + SHIELD_OWNER), slot, kind);
        }
    }
    #undef FN_OWNER_SLOT
}

#define CONTAINER_MODEL        G_CONTAINER_MODEL   /* the container model */
#define CONTAINER_TEXLIST      G_CONTAINER_TEXLIST   /* its texture list */
#define CONTAINER_NAMES_A      SMALL_DATA(-0x5658)   /* texture-name tables */
#define CONTAINER_NAMES_B      SMALL_DATA(-0x5654)
#define CONTAINER_SORT_A_F32   CONST_POOL(-0x6B64)   /* f32 9.0: first float of the sorted-slot insert */
#define CONTAINER_SORT_B_F32   CONST_POOL(-0x6B7C)   /* f32 0.0: second float of the sorted-slot insert */
enum { CONTAINER_MODEL_SIZE = 0x444 };

/* PSO3_SysInit_ContainerModel_Init (800BBBC0, 93 instructions).
 * Load the container model and texture list for the current sub-scene into r13-0x5660/-0x565C
 * (sub-scenes 0x1C, 0x1D, 0x1F use the alternate model with its node flag 0x100000; the others
 * the default model and the alternate or normal texture set), set the two texture-name tables
 * at r13-0x5658/-0x5654 and register model entry B in the sorted slot list. */
void port_SysInit_ContainerModel_Init(CPUState* ctx) {
    const u32 names = 0x8044E258u;
    g_w32(ctx, CONTAINER_MODEL, 0);
    g_w32(ctx, CONTAINER_TEXLIST, 0);
    /* sub-scene decides the model and texture set */
    const s32 sub = (s32)guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0, 0x80450000u);
    const int alternate = sub == 0x1C || sub == 0x1D || sub == 0x1F;
    u32 model = guest_call(ctx, PSO3_SysAlloc_8002C654, CONTAINER_MODEL_SIZE);
    if (model) model = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, model, 5, names + (alternate ? 0x54 : 0x10), 0, 0, 0, 0);  /* LoadByName */
    g_w32(ctx, CONTAINER_MODEL, model);
    /* alternate set (node flag 0x100000 on its entry 2) or the default set */
    if (alternate) {
        g_w32(ctx, CONTAINER_TEXLIST, guest_call(ctx, PSO3_LoadPvmFileTls, G_STR_OBJ_SEABED_CON_GVM));
        g_w32(ctx, CONTAINER_NAMES_A, names + 0xB0 + 0x98);
        g_w32(ctx, CONTAINER_NAMES_B, names + 0xB0 + 0xE4);
        const u32 entry = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, CONTAINER_MODEL), 1, names + 0xB0);   /* BinModel_GetEntry */
        const u32 node = guest_call(ctx, PSO3_Tree_ResetAndDestroyAlt, entry, 2);
        if (node) g_w32(ctx, node, g_u32(ctx, node) | 0x00100000u);
        guest_call(ctx, PSO3_TObjContainerBase_GetModelEntryB, 1);                              /* GetModelEntryB */
    } else {
        const u32 file = guest_call(ctx, PSO3_Mode_UseAltAssetSet) ? G_STR_FS_OBJ_HAKO01_A_GVM : G_STR_FS_OBJ_HAKO01_N_GVM;
        g_w32(ctx, CONTAINER_TEXLIST, guest_call(ctx, PSO3_LoadPvmFileTls, file));
        g_w32(ctx, CONTAINER_NAMES_A, names + 0xB0);
        g_w32(ctx, CONTAINER_NAMES_B, names + 0xB0 + 0x4C);
        guest_call(ctx, PSO3_TObjContainerBase_GetModelEntryB, 1, names + 0xB0);
    }
    /* register model entry B in the sorted slot list */
    const u32 entry = ctx->gpr[3];
    set_fpr(ctx, 1, g_f32(ctx, CONTAINER_SORT_A_F32));
    set_fpr(ctx, 2, g_f32(ctx, CONTAINER_SORT_B_F32));
    guest_call(ctx, PSO3_SortedRecord16_InsertSlot_Thunk, 1, entry, g_u32(ctx, CONTAINER_TEXLIST));   /* SortedRecord16_InsertSlot_Thunk */
}

#define NPC_PRESET_FILE     SMALL_DATA(-0x56E8)   /* the preset file buffer while it is loaded */
#define NPC_PRESET_PENDING  SMALL_DATA(-0x56E4)   /* non-zero: use the pending copy at template +0x478 */
#define NPC_PRESET_HANDLE   SMALL_DATA(-0x7BF8)
#define NPC_DIFFICULTY      G_NPC_DIFFICULTY   /* 0..3 */
enum { NPC_PRESET_FILE_SIZE = 0x1400, NPC_PRESET_RECORD_SIZE = 0x50, NPC_PENDING_COPY = 0x478,
       NPC_PRESET_STRIDE = 0x28, NPC_PRESET_BASE_LEVEL = 2,
       NPC_LEVEL_PER_STEP = 0x19, NPC_LEVEL_HARD_BONUS = 0x96, NPC_LEVEL_MAX = 0xC6,
       NPC_NAMES_DIFF0 = 0x36A0, NPC_NAMES_DIFF1 = 0x37A0, NPC_NAMES_DIFF2 = 0x38A0, NPC_NAMES_DIFF3 = 0x39A0,
       NPC_TEMPLATE_CLASS = 0x31, NPC_TEMPLATE_CHARACTER = 0x5C, NPC_CHARACTER_VISUAL = 0x370 };

/* PSO3_NpcTemplate_LoadPreset (800AEA18, 124 instructions). r3 preset index.
 * Read the preset file (or reuse the pending copy at +0x478), copy the preset's character
 * visual into the template buffer 0x804A1808, byte-swap it and create the NPC character at
 * +0x5C with the level of the current difficulty (r13-0x59F8: base + 25 per step, +150 for 3,
 * at most 198) from the per-difficulty name table. Returns the character, or 0 while a load
 * buffer is still open. */
void port_NpcTemplate_LoadPreset(CPUState* ctx) {
    const u32 index = ctx->gpr[3], presets = G_NPC_TEMPLATE_PRESETS, buffer = G_NPC_PRESET_BUFFER;
    if (g_u32(ctx, NPC_PRESET_FILE)) { ctx->gpr[3] = 0; return; }
    /* read the preset file, or reuse the pending copy */
    const u32 file = guest_call(ctx, PSO3_OperatorNew_800A5494, NPC_PRESET_FILE_SIZE);
    g_w32(ctx, NPC_PRESET_FILE, file);
    if (g_s32(ctx, NPC_PRESET_PENDING) != 0) {
        g_w32(ctx, NPC_PRESET_PENDING, 0);
        guest_call(ctx, PSO3_CharVisual_Copy, buffer, buffer + NPC_PENDING_COPY);
    } else {
        guest_call(ctx, PSO3_File_Read_8004D528, g_u32(ctx, NPC_PRESET_HANDLE), file);
        guest_call(ctx, PSO3_CharVisual_Copy, buffer, g_u32(ctx, NPC_PRESET_FILE) + index * NPC_PRESET_RECORD_SIZE);
    }
    /* byte-swap the template and release the file buffer */
    guest_call(ctx, PSO3_LobbyRec_ByteSwapSub, buffer);
    guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, NPC_PRESET_FILE));
    const s32 difficulty = g_s32(ctx, NPC_DIFFICULTY);
    g_w32(ctx, NPC_PRESET_FILE, 0);
    /* level = preset base level + 25 per difficulty step (150 on difficulty 3), at most 198 */
    const s32 step = (difficulty >= 0 && difficulty <= 2) ? difficulty : 2;
    const u32 base_level = g_u16(ctx, presets + index * NPC_PRESET_STRIDE + NPC_PRESET_BASE_LEVEL);
    s32 level = (s32)(base_level + (u32)(step * NPC_LEVEL_PER_STEP));
    if (difficulty == 3) level = (s32)(base_level + NPC_LEVEL_HARD_BONUS);
    if (level >= NPC_LEVEL_MAX) level = NPC_LEVEL_MAX;
    /* name table of the difficulty */
    u32 table = NPC_NAMES_DIFF0;
    if (difficulty == 1) table = NPC_NAMES_DIFF1;
    else if (difficulty == 2) table = NPC_NAMES_DIFF2;
    else if (difficulty == 3) table = NPC_NAMES_DIFF3;
    /* create the character, then copy the visual back */
    guest_call(ctx, PSO3_CharSave_CreateNewCharacter, g_u8(ctx, buffer + NPC_TEMPLATE_CLASS), 5, g_u32(ctx, presets + table + index * 4),
               (u32)level, buffer + NPC_TEMPLATE_CHARACTER);                           /* PSO3_CharSave_CreateNewCharacter */
    guest_call(ctx, PSO3_CharVisual_Copy, buffer + NPC_TEMPLATE_CHARACTER + NPC_CHARACTER_VISUAL, buffer);
    ctx->gpr[3] = buffer + NPC_TEMPLATE_CHARACTER;
}

/* ===================================================================================== */
/* NPC objects                                                                            */
/* ===================================================================================== */

enum { NPC_MOVE_KEEP_HEIGHT = 1, NPC_MOVE_SKIP_LINE_OF_SIGHT = 2, NPC_MOVE_SKIP_COLLISION = 4 };   /* flags */
enum { NPC_PLATFORM = 0xA4, NPC_MOVE_TARGET = 0x29C, NPC_MOVE_POS = 0x2FC, NPC_HEIGHT_OFFSET = 0x300 };
enum { STK_MOVE_GOAL = 8, STK_FCTIWZ_OUT = 0x18 };
#define NPC_PLATFORM_OFFSET_Y_F32  CONST_POOL(-0x7FD4)   /* f32 0.0 */
#define NPC_ANGLE_UNITS_PER_RAD    G_ENEMY_FAR_ROTATE_DATA           /* f64 10430.38 = 65536 / (2 pi) */

/* NpcPlatform fields (named in readability round 3). */
enum {
    PLATFORM_RADIUS = 0xC,   /* f32 radius of the floor record the NPC stands on */
};

/* PSO3_TObjNpcBase_SetMoveTarget (80016C54, 98 instructions). r3 NPC, r4 target position,
 * r5 flags (bit0 keep target height offset, bit1 skip line-of-sight, bit2 skip collision).
 * The target needs a floor; a moving platform (+0xA4) carries it with the platform's rotation.
 * Returns 1 and stores the target at +0x29C when it is reachable. */
void port_TObjNpcBase_SetMoveTarget(CPUState* ctx) {
    const u32 npc = ctx->gpr[3], target = ctx->gpr[4], flags = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x30), goal = sp + STK_MOVE_GOAL;
    if (!guest_call(ctx, PSO3_TObjEnemyBase_RaycastFloor, npc, target, 0)) {
        ctx->gpr[3] = 0; port_frame_leave(ctx, 0x30); return;
    }
    /* goal = target, with the NPC's own height unless the target keeps its offset */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, goal, target);
    if (!(flags & NPC_MOVE_KEEP_HEIGHT)) {
        set_fpr(ctx, 0, g_f32(ctx, npc + NPC_HEIGHT_OFFSET));
        write_f32(ctx, goal + 4, ctx->fpr[0]);
    } else {
        set_fpr(ctx, 1, g_f32(ctx, npc + NPC_HEIGHT_OFFSET));
        set_fpr(ctx, 2, g_f32(ctx, goal + 4));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[1] - g_f32(ctx, npc + OBJ_POS + 4)));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[2] + ctx->fpr[0]));
        write_f32(ctx, goal + 4, ctx->fpr[0]);
    }
    /* standing on a moving platform: rotate the goal offset by the platform's rotation */
    if (g_u32(ctx, npc + NPC_PLATFORM)) {
        const u32 offset = G_COLL_SCRATCH;
        guest_call(ctx, PSO3_Nj_Vec3_Sub_803879F4, goal, npc + NPC_MOVE_POS);
        set_fpr(ctx, 1, g_f32(ctx, goal));
        set_fpr(ctx, 2, g_f32(ctx, goal + 8));
        guest_call(ctx, PSO3_atan2f_8001594C);                                  /* PSO3_atan2f -> f1 */
        set_fpr(ctx, 0, g_f32(ctx, NPC_PLATFORM_OFFSET_Y_F32));
        set_fpr_ps0(ctx, 2, read_f64(ctx, NPC_ANGLE_UNITS_PER_RAD));
        write_f32(ctx, offset + 4, ctx->fpr[0]);
        set_fpr_ps0(ctx, 1, ctx->fpr[2] * ctx->fpr[1]);                      /* fmul (double) */
        write_f32(ctx, offset + 0, ctx->fpr[0]);
        const u32 platform = g_u32(ctx, npc + NPC_PLATFORM);
        const u32 angle = fctiwz_store105(ctx, 0, ctx->fpr[1], sp + STK_FCTIWZ_OUT);
        set_fpr(ctx, 0, g_f32(ctx, platform + PLATFORM_RADIUS));
        write_f32(ctx, offset + 8, ctx->fpr[0]);
        guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, G_NJ_ENVMAP_MATRIX, platform, offset);
        guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, angle);
        guest_call(ctx, PSO3_Nj_CalcVector_80387438, 0, offset, offset);
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        guest_call(ctx, PSO3_Nj_Vec3_Add_80386F6C, goal, offset);
        guest_call(ctx, PSO3_Nj_Vec3_Add_80386F6C, goal, npc + NPC_MOVE_POS);
    }
    /* reject a blocked line of sight or collision, otherwise store the target */
    u32 result = 1;
    if (!(flags & NPC_MOVE_SKIP_LINE_OF_SIGHT) && guest_call(ctx, PSO3_TObjEnemyBase_IsLineBlocked, npc, goal)) result = 0;          /* IsLineBlocked */
    else if (!(flags & NPC_MOVE_SKIP_COLLISION) && guest_call(ctx, PSO3_csnVector, npc + NPC_MOVE_POS, goal, 0xFFFFFFFFu)) result = 0;   /* csnVector */
    else guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, npc + NPC_MOVE_TARGET, target);
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x30);
}

enum { HERO_AUX_ENTRY = 0x24, HERO_MODEL_ENTRY = 0x34, HERO_STATS_PTR = 0x350, HERO_IDLE_DELAY = 0x3B8, HERO_FIELD_3BC = 0x3BC,
       HERO_BANK_MOTIONS = 0x434 };
#define HERO_BANK              G_HERO_BANK    /* the Hero model/motion bank */
#define HERO_IDLE_BASE         SMALL_DATA(-0x6BB4)    /* idle delay base (frames, integer) */
#define HERO_IDLE_SCALE_F32    CONST_POOL(-0x3CB4)    /* f32 0.5 */
#define HERO_RAND_SCALE_F32    CONST_POOL(-0x3CB8)    /* f32 1/32768: scales rand() into 0..1 */

/* TObjNpcBase vtable fields (named in readability round 3). */
enum {
    NPC_VF_INIT = 0x144,   /* vtable slot: virtual init called from the NPC ctors */
};

/* PSO3_TObjNpcWalkingMeka_Hero_Ctor (80272800, 95 instructions). r3 NPC, r4 parent, r5 set
 * record. Construct the Hero walking-meka NPC: base NPC, virtual +0x144 set-record apply, model
 * and motion from the r13-0x42B0 bank, stats/volumes from 0x8047E3F0, editor parameters, and a
 * random idle delay of r13-0x6BB4 * r2-0x3CB4 * (1 + rand * r2-0x3CB8) frames at +0x3B8. */
void port_TObjNpcWalkingMeka_Hero_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], record = ctx->gpr[5], params = 0x8047E3F0u;
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[6] = G_CARDRULER_HI;
    guest_call(ctx, PSO3_TObjNpcBase_Ctor, self);
    /* Hero class: apply the set record, then model, motion, stats and volumes */
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjNpcWalkingMeka_Hero);
    g_w32(ctx, self + UIOBJ_CLASS_WORD, g_u32(ctx, G_CLASSNAME_TOBJNPCWALKINGMEKA_HERO));
    guest_call(ctx, g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + NPC_VF_INIT), self, record);
    guest_call(ctx, PSO3_TObjEnemyBase_ResetPrevPositions, self);                               /* ResetPrevPositions */
    g_w32(ctx, self + HERO_MODEL_ENTRY, guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, HERO_BANK), 0));   /* BinModel_GetEntry */
    g_w32(ctx, self + HERO_AUX_ENTRY, guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, HERO_BANK), 0));   /* GetEntryAux0C */
    guest_call(ctx, PSO3_TObjEnemyBase_SetMotionSet, self, G_NPC_WALKING_MEKA_HERO_MOTION_LIST, g_u32(ctx, g_u32(ctx, HERO_BANK) + HERO_BANK_MOTIONS), 0);   /* SetMotionSet */
    guest_call(ctx, PSO3_TObjEnemyBase_InitStatsFromEntry, self, params + 0x24);                /* InitStatsFromEntry */
    g_w32(ctx, self + HERO_STATS_PTR, params + 0x48);
    guest_call(ctx, PSO3_TObjFieldBase_AllocVolumes, self, params + 0x64, 1);             /* AllocVolumes */
    guest_call(ctx, PSO3_TObjFieldBase_AssignIdAndRegister, self);                               /* AssignIdAndRegister */
    guest_call(ctx, PSO3_TObjEnemy_UpdateHitCenter, self);                               /* TObjEnemy_UpdateHitCenter */
    guest_call(ctx, PSO3_TObjEnemyBase_CopyHitCenterTo74, self);                               /* CopyHitCenterTo74 */
    guest_call(ctx, PSO3_TObjNpcBase_ApplyEditorParams, self, 0, 3);                         /* ApplyEditorParams */
    g_w32(ctx, self + HERO_FIELD_3BC, 0);
    /* idle delay = base * 0.5 * (1 + rand * 1/32768) frames */
    const double bias = read_f64(ctx, INT2F_SIGNED_CDA8);
    const u32 base = g_u32(ctx, HERO_IDLE_BASE);
    set_fpr_ps0(ctx, 1, bias);
    set_fpr(ctx, 2, g_f32(ctx, HERO_IDLE_SCALE_F32));
    set_fpr(ctx, 0, round_to_single(magic105(ctx, sp + STK_I2F_MAGIC, base ^ SIGN_FLIP) - bias));
    const double delay = round_to_single(ctx->fpr[2] * ctx->fpr[0]);            /* the original keeps it in f31 */
    const u32 random = guest_call(ctx, SDK_rand, 0x80420000u, base);
    g_w32(ctx, sp + STK_I2F_LO, random ^ SIGN_FLIP);
    set_fpr_ps0(ctx, 2, bias);
    g_w32(ctx, sp + STK_I2F_HI, INT2F_HI);
    set_fpr(ctx, 0, g_f32(ctx, HERO_RAND_SCALE_F32));
    set_fpr(ctx, 1, round_to_single(read_f64(ctx, sp + STK_I2F_HI) - bias));
    set_fpr(ctx, 0, round_to_single(ctx->fpr[0] * ctx->fpr[1]));
    fmadds_to_fpr(ctx, 0, delay, ctx->fpr[0], delay);
    g_w32(ctx, self + HERO_IDLE_DELAY, fctiwz_store105(ctx, 0, ctx->fpr[0], sp + STK_FCTIWZ_OUT));
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x40);
}

/* ===================================================================================== */
/* Tutorial script                                                                        */
/* ===================================================================================== */

static void clear_cr1eq105(CPUState* ctx) { ctx->cr &= ~(0x80000000u >> 6); }   /* crclr cr1eq (varargs: no FPRs) */

enum { TUTOR_DEMO = 0x20, TUTOR_FILE = 0x24, TUTOR_SUBNAME = 0x2C, TUTOR_EVENT_OFFSETS = 0x54,
       TUTOR_EVENT_INDEX = 0x94, TUTOR_ILLUSTRATED = 0x98, TUTOR_FILE_SIZE = 0x2C, TUTOR_DEMO_SIZE = 0xCC };
#define TUTOR_VTABLE       G_VTABLE_TEVENTSCRIPTRUNNER
#define TUTOR_PATH_FORMAT  G_TUTOR_PATH_FORMAT    /* sprintf format "<sub><name>" */

/* PSO3_TTutorialScript_Ctor (802929A8, 104 instructions). r3 script, r4 parent, r5 script name,
 * r6 optional sub-name (copied to +0x2C), r7 with-illustration flag. Opens the registered event
 * file "<sub><name>" (format 0x8041E320) at +0x24; with illustrations also creates the
 * illustration demo (+0x20) for the file's message set and records the first event offset. */
void port_TTutorialScript_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], name = ctx->gpr[5], sub = ctx->gpr[6], illustrated = ctx->gpr[7];
    const u32 sp = port_frame_enter(ctx, 0x60), path = sp + 8;
    guest_call(ctx, FN_TOBJECT_CTOR, self);
    g_w32(ctx, self + OBJ_VTABLE, TUTOR_VTABLE);
    /* remember the sub-name, then build the event file path */
    guest_call(ctx, SDK_strlen, name, G_CARDRULER_HI);
    g_w8(ctx, self + TUTOR_SUBNAME, 0);
    if (sub) {
        guest_call(ctx, SDK_strlen, sub);
        guest_call(ctx, SDK_strcpy, self + TUTOR_SUBNAME, sub);
    }
    clear_cr1eq105(ctx);
    guest_call(ctx, SDK_sprintf, path, TUTOR_PATH_FORMAT, self + TUTOR_SUBNAME, name);
    /* with illustrations: also create the demo and record the first event offset */
    if (illustrated) {
        u32 file = guest_call(ctx, FN_HEAP_ALLOC, TUTOR_FILE_SIZE);
        if (file) file = guest_call(ctx, PSO3_Object_CreateWithRegisteredFile, file, self, path, 1);   /* CreateWithRegisteredFile */
        g_w32(ctx, self + TUTOR_FILE, file);
        const u32 messages = guest_call(ctx, PSO3_Object_GetSub10, g_u32(ctx, self + TUTOR_FILE));
        clear_cr1eq105(ctx);
        guest_call(ctx, SDK_sprintf, path, TUTOR_PATH_FORMAT, self + TUTOR_SUBNAME, messages);
        u32 demo = guest_call(ctx, FN_HEAP_ALLOC, TUTOR_DEMO_SIZE);
        if (demo) demo = guest_call(ctx, PSO3_IllustDemo_CreateWithMessage, demo, self, path, 1);   /* IllustDemo_CreateWithMessage */
        g_w32(ctx, self + TUTOR_DEMO, demo);
        g_w32(ctx, self + TUTOR_EVENT_INDEX, 0);
        const u32 offset = guest_call(ctx, PSO3_EventScript_AdvanceToOffset, g_u32(ctx, self + TUTOR_FILE), 0);   /* EventScript_AdvanceToOffset */
        g_w32(ctx, self + TUTOR_EVENT_OFFSETS + g_u32(ctx, self + TUTOR_EVENT_INDEX) * 4, offset);
        g_w32(ctx, self + TUTOR_ILLUSTRATED, 1);
    } else {
        u32 file = guest_call(ctx, FN_HEAP_ALLOC, TUTOR_FILE_SIZE);
        if (file) file = guest_call(ctx, PSO3_Object_CreateWithRegisteredFile, file, self, path, 0);
        g_w32(ctx, self + TUTOR_FILE, file);
        g_w32(ctx, self + TUTOR_DEMO, 0);
        g_w32(ctx, self + TUTOR_EVENT_INDEX, 0);
        g_w32(ctx, self + TUTOR_EVENT_OFFSETS + g_u32(ctx, self + TUTOR_EVENT_INDEX) * 4, 0);
        g_w32(ctx, self + TUTOR_ILLUSTRATED, 0);
    }
    /* clear the playback state */
    g_w32(ctx, self + 0x1C, 0); g_w32(ctx, self + 0x4C, 0); g_w32(ctx, self + 0x50, 0); g_w32(ctx, self + 0x28, 0);
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x60);
}

/* ===================================================================================== */
/* Menu sequence networking and the main battle preparation menu                          */
/* ===================================================================================== */

#define MENU_ECHO_LAST G_MENU_ECHO_LAST   /* last cursor echo sent (header at +0, fields +8..+0xE) */
#define ECHO_HEADER_READY SMALL_DATA(-0x4188)   /* byte: MENU_ECHO_LAST's header has been initialised */
/* cursor echo kinds */
enum { ECHO_MOVE = 0, ECHO_SELECT = 1, ECHO_CANCEL = 2 };
enum { ECHO_NONE = 0xFFFF,              /* "no value" half */
       ECHO_MOVE_MIN_FRAMES = 0x1E };   /* a move echo waits this long after the previous packet */
/* menu-sequence object fields */
enum { MENUSEQ_SEAT = 0x1C, MENUSEQ_STATE = 0x34, MENUSEQ_ECHO_TIMER = 0x40 };
/* the echo packet on the stack (packet = sp + 8) and the same fields in MENU_ECHO_LAST */
enum { STK_ECHO_PACKET = 8, STK_ECHO_CURSOR = 0x10, STK_ECHO_SELECTED = 0x12, STK_ECHO_KIND = 0x14,
       STK_ECHO_SEAT = 0x15, STK_ECHO_STATE = 0x16, STK_ECHO_CANCEL = 0x17, STK_ECHO_SEAT_COPY = 0x18,
       ECHO_FIELD_CURSOR = 0x08, ECHO_FIELD_KIND = 0x0C, ECHO_FIELD_SEAT = 0x0D, ECHO_FIELD_STATE = 0x0E };
/* the main menu's entries */
enum { MAINMENU_MAP = 0, MAINMENU_RULE = 1, MAINMENU_PLAYERS = 2, MAINMENU_LAUNCH = 3 };

/* PSO3_TCCMenuSeqBase_SendCursorEcho (802A9D90, 106 instructions). r3 menu, r4 kind (0 move,
 * 1 select, 2 cancel), r5 cursor value. Build the cursor-echo packet; moves are rate limited by
 * +0x40 (30 frames) and suppressed when equal to the last echo. Sends it, resets +0x40 and
 * remembers it. */
void port_TCCMenuSeqBase_SendCursorEcho(CPUState* ctx) {
    const u32 menu = ctx->gpr[3], kind = ctx->gpr[4], value = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x30), packet = sp + STK_ECHO_PACKET;
    if (g_s8(ctx, ECHO_HEADER_READY) == 0) {
        guest_call(ctx, PSO3_GetGlobalByte6CC8_ThunkB, MENU_ECHO_LAST);                 /* GetGlobalByte6CC8_ThunkB (header) */
        g_w8(ctx, ECHO_HEADER_READY, 1);
    }
    guest_call(ctx, PSO3_GetGlobalByte6CC8_ThunkB, packet);
    g_w8(ctx, sp + STK_ECHO_SEAT_COPY, g_u32(ctx, menu + MENUSEQ_SEAT));
    if ((s32)kind == ECHO_MOVE && g_s32(ctx, menu + MENUSEQ_ECHO_TIMER) < ECHO_MOVE_MIN_FRAMES) { port_frame_leave(ctx, 0x30); return; }
    if ((s32)kind < 0 || (s32)kind >= ECHO_CANCEL + 1) { port_frame_leave(ctx, 0x30); return; }
    g_w8(ctx, sp + STK_ECHO_KIND, kind);
    g_w8(ctx, sp + STK_ECHO_SEAT, g_u32(ctx, menu + MENUSEQ_SEAT));
    g_w8(ctx, sp + STK_ECHO_STATE, g_u32(ctx, menu + MENUSEQ_STATE));
    g_w16(ctx, sp + STK_ECHO_CURSOR, kind == ECHO_MOVE ? value : ECHO_NONE);
    g_w16(ctx, sp + STK_ECHO_SELECTED, kind == ECHO_SELECT ? value : ECHO_NONE);
    g_w8(ctx, sp + STK_ECHO_CANCEL, kind == ECHO_CANCEL);
    ctx->gpr[3] = 0xFFFFFFFFu;
    if (kind == ECHO_MOVE &&
        g_s8(ctx, sp + STK_ECHO_KIND) == g_s8(ctx, MENU_ECHO_LAST + ECHO_FIELD_KIND) &&
        g_s8(ctx, sp + STK_ECHO_SEAT) == g_s8(ctx, MENU_ECHO_LAST + ECHO_FIELD_SEAT) &&
        g_s8(ctx, sp + STK_ECHO_STATE) == g_s8(ctx, MENU_ECHO_LAST + ECHO_FIELD_STATE) &&
        g_s16(ctx, sp + STK_ECHO_CURSOR) == g_s16(ctx, MENU_ECHO_LAST + ECHO_FIELD_CURSOR)) {
        ctx->gpr[3] = (u32)g_s16(ctx, sp + STK_ECHO_CURSOR);
        port_frame_leave(ctx, 0x30);
        return;
    }
    guest_call(ctx, PSO3_Net_SendPacketSwapped, packet);
    g_w32(ctx, menu + MENUSEQ_ECHO_TIMER, 0);
    guest_call(ctx, PSO3_TObjPlayer_CopySubHeaderViaThunk4, MENU_ECHO_LAST, packet);             /* CopySubHeaderViaThunk4 */
    port_frame_leave(ctx, 0x30);
}

/* TCCMenuSeqBase fields (named in readability round 3). */
enum {
    MENUSEQ_VT_ON_CONTROLLER_EVENT = 0x1C,   /* vtable slot: apply remote controller event to the window (menu, window) */
};

/* PSO3_TCCBattlePrepMenu_StateMainMenu (8029E020, 111 instructions). r3 menu.
 * On entry rebuild and open the main menu window (+0x64). Echo cursor moves/selections to the
 * other side in a local card battle, follow the remote side's cursor, and dispatch the chosen
 * entry: 0 map select (state 4), 1 rule select (5), 2 player select (3), 3 launch (8, sets
 * +0x170 bit0 and global menu flag 4 in a card battle). Cancel sends FF and closes (state 12). */
void port_TCCBattlePrepMenu_StateMainMenu(CPUState* ctx) {
    const u32 menu = ctx->gpr[3];
    if (guest_call(ctx, PSO3_TCCMenuSeqBase_IsStateJustChanged, menu)) {                         /* IsStateJustChanged */
        static const u32 objects[2] = { PREP_OBJECT_68, PREP_OBJECT_6C };
        for (unsigned i = 0; i < 2; i++) {
            const u32 object = g_u32(ctx, menu + objects[i]);
            if (object) { guest_call(ctx, FN_MARK_DELETE, object); g_w32(ctx, menu + objects[i], 0); }
        }
        guest_call(ctx, PSO3_TCCBattlePrepMenu_BuildMainMenu, menu);                           /* BuildMainMenu */
        guest_call(ctx, PSO3_TWindow_OpenWithSE_Thunk6, menu);
        guest_call(ctx, PSO3_Global_Set41f4Bit1);
    }
    /* nothing more until the window exists */
    if (!g_u32(ctx, menu + PREP_WINDOW_MAIN)) return;
    if (guest_call(ctx, PSO3_Battle_IsCardBattleAndLocal5BAC)) {                               /* IsCardBattleAndLocal5BAC */
        const u32 entry = guest_call(ctx, PSO3_Window_GetCurrentEntry, g_u32(ctx, menu + PREP_WINDOW_MAIN));   /* Window_GetCurrentEntry */
        guest_call(ctx, PSO3_TCCMenuSeqBase_SendCursorEcho, menu, ECHO_MOVE, (u32)(s32)(s16)entry);
    }
    if (guest_call(ctx, PSO3_Battle_IsCardBattleRemoteSide))                                 /* IsCardBattleRemoteSide */
        guest_call(ctx, g_u32(ctx, g_u32(ctx, menu + OBJ_VTABLE) + MENUSEQ_VT_ON_CONTROLLER_EVENT), menu, g_u32(ctx, menu + PREP_WINDOW_MAIN));
    /* entry chosen: echo it and enter the state of that entry */
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag2, g_u32(ctx, menu + PREP_WINDOW_MAIN))) {
        const s32 entry = (s32)guest_call(ctx, PSO3_Window_GetCurrentEntry, g_u32(ctx, menu + PREP_WINDOW_MAIN));
        if (guest_call(ctx, PSO3_Battle_IsCardBattleAndLocal5BAC)) guest_call(ctx, PSO3_TCCMenuSeqBase_SendCursorEcho, menu, ECHO_SELECT, (u32)(s32)(s16)entry);
        switch (entry) {
        case MAINMENU_MAP: guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, menu, PREP_STATE_MAP_SELECT); break;
        case MAINMENU_RULE: guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, menu, PREP_STATE_RULE_SELECT); break;
        case MAINMENU_PLAYERS: guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, menu, PREP_STATE_PLAYER_SELECT); break;
        case MAINMENU_LAUNCH:
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, menu, PREP_STATE_SHOW_MAP_INTRO);
            g_w32(ctx, menu + PREP_FLAGS, g_u32(ctx, menu + PREP_FLAGS) | 1);
            if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C)) guest_call(ctx, PSO3_TCCMenuSeqBase_SetGlobalMenuFlags, 4);   /* SetGlobalMenuFlags */
            break;
        default: break;
        }
    /* cancelled: send FF and close */
    } else if (guest_call(ctx, PSO3_TWindowBase_GetFlag4, g_u32(ctx, menu + PREP_WINDOW_MAIN))) {
        if (guest_call(ctx, PSO3_Battle_IsCardBattleAndLocal5BAC)) guest_call(ctx, PSO3_TCCEntryCounter_SendLocalPlayerFF);   /* SendLocalPlayerFF */
        guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, menu, PREP_STATE_CLOSE);
    }
}

/* ===================================================================================== */
/* Scene reload, object motion and player spawning                                        */
/* ===================================================================================== */

#define FN_REGISTRY_COUNT PSO3_FieldObjRegistry_CountLow
#define FN_REGISTRY_AT    PSO3_FieldObjRegistry_At   /* PSO3_FieldObjRegistry_At(index) */
#define OBJ_LAYERS        G_GAME_SPECIALCAM_OBJ   /* the scene object layer list */
#define AREA_REF          G_AREA_REF

enum { ADV_POS = 0x78, ADV_PREV_POS = 0x90, ADV_RESULT = 0xA0, ADV_COLLISION_FLAGS = 0x100 };
/* stack vectors */
enum { STK_ADV_COPY = 8, STK_ADV_TO = 0x14, STK_ADV_BACK = 0x20, STK_ADV_DIR = 0x2C, STK_ADV_PROBE = 0x38,
       STK_ADV_DEST = 0x44, STK_ADV_FROM = 0x50 };
#define ADV_PROBE_MARGIN_F32  SMALL_DATA(-0x6C9C)   /* f32 10.0 */
#define ADV_ZERO_LENGTH_F32   CONST_POOL(-0x3F80)   /* f32 0.0 */
#define ADV_DROP_F32          CONST_POOL(-0x3F7C)   /* f32 5.0: how far the new position is dropped */

/* PSO3_Obj_AdvanceWithCollision (80252108, 111 instructions). r3 object, r4 movement.
 * Probe the movement extended by the r13-0x6C9C margin with a 0x100 collision vector. On a hit,
 * stop at the contact point backed off along the previous travel direction (+0x90 - +0x78,
 * normalized when not zero length) and return 1; otherwise move to the destination and return 0.
 * +0xA0 records the result. */
void port_Obj_AdvanceWithCollision(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], move = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x70);
    const u32 dest = sp + STK_ADV_DEST, from = sp + STK_ADV_FROM, dir = sp + STK_ADV_DIR, probe = sp + STK_ADV_PROBE, back = sp + STK_ADV_BACK;
    /* dest = current position + movement; dir = its normalized direction */
    guest_call(ctx, PSO3_Vec3_Copy_ThunkV, obj, from, dest);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, dest, from);
    guest_call(ctx, PSO3_Nj_Vec3_Add_80386F6C, dest, move);
    set_fpr(ctx, 1, g_f32(ctx, dest));
    set_fpr(ctx, 0, g_f32(ctx, from));
    set_fpr(ctx, 3, g_f32(ctx, dest + 4));
    set_fpr(ctx, 2, g_f32(ctx, from + 4));
    set_fpr(ctx, 4, round_to_single(ctx->fpr[1] - ctx->fpr[0]));
    set_fpr(ctx, 1, g_f32(ctx, dest + 8));
    set_fpr(ctx, 0, g_f32(ctx, from + 8));
    set_fpr(ctx, 2, round_to_single(ctx->fpr[3] - ctx->fpr[2]));
    write_f32(ctx, dir, ctx->fpr[4]);
    set_fpr(ctx, 0, round_to_single(ctx->fpr[1] - ctx->fpr[0]));
    write_f32(ctx, dir + 4, ctx->fpr[2]);
    write_f32(ctx, dir + 8, ctx->fpr[0]);
    guest_call(ctx, PSO3_Nj_Vec3_Normalize, dir);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, probe, from);
    /* probe end = start + dir * margin */
    const double margin = g_f32(ctx, ADV_PROBE_MARGIN_F32);
    set_fpr(ctx, 5, margin);
    set_fpr(ctx, 1, g_f32(ctx, dir));
    set_fpr(ctx, 0, g_f32(ctx, probe));
    set_fpr(ctx, 3, g_f32(ctx, dir + 4));
    set_fpr(ctx, 2, g_f32(ctx, probe + 4));
    fmadds_to_fpr(ctx, 4, ctx->fpr[1], margin, ctx->fpr[0]);
    set_fpr(ctx, 1, g_f32(ctx, dir + 8));
    set_fpr(ctx, 0, g_f32(ctx, probe + 8));
    fmadds_to_fpr(ctx, 2, ctx->fpr[3], margin, ctx->fpr[2]);
    write_f32(ctx, probe, ctx->fpr[4]);
    fmadds_to_fpr(ctx, 0, ctx->fpr[1], margin, ctx->fpr[0]);
    write_f32(ctx, probe + 4, ctx->fpr[2]);
    write_f32(ctx, probe + 8, ctx->fpr[0]);
    const u32 hit = guest_call(ctx, PSO3_csnVector, from, probe, ADV_COLLISION_FLAGS);
    /* hit: stop at the contact point, backed off along the previous travel direction */
    if (hit) {
        for (u32 axis = 0; axis < 3; axis++) {
            set_fpr(ctx, 1, g_f32(ctx, obj + ADV_PREV_POS + axis * 4));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[1] - g_f32(ctx, obj + ADV_POS + axis * 4)));
            write_f32(ctx, back + axis * 4, ctx->fpr[0]);
        }
        guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, back);                           /* PSO3_Nj_Vec3_Length -> f1 */
        set_fpr(ctx, 0, g_f32(ctx, ADV_ZERO_LENGTH_F32));
        if (!(ctx->fpr[0] == ctx->fpr[1])) guest_call(ctx, PSO3_Nj_Vec3_Normalize, back);
        for (u32 axis = 0; axis < 3; axis++) {
            const u32 contact = g_u32(ctx, hit + 4);
            set_fpr(ctx, 0, g_f32(ctx, back + axis * 4));
            set_fpr(ctx, 1, g_f32(ctx, contact + axis * 4));
            set_fpr(ctx, 0, round_to_single(ctx->fpr[1] - ctx->fpr[0]));
            write_f32(ctx, obj + ADV_POS + axis * 4, ctx->fpr[0]);
        }
        g_w32(ctx, obj + ADV_RESULT, 1);
    } else {
        /* no hit: move to the destination, dropped by ADV_DROP_F32 */
        const u32 to = sp + STK_ADV_TO, copy = sp + STK_ADV_COPY;
        guest_call(ctx, PSO3_Vec3_Copy_ThunkV, obj, to, copy);
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, copy, to);
        set_fpr(ctx, 1, g_f32(ctx, copy + 4));
        set_fpr(ctx, 0, round_to_single(ctx->fpr[1] - g_f32(ctx, ADV_DROP_F32)));
        write_f32(ctx, copy + 4, ctx->fpr[0]);
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, obj + ADV_POS, to);
        g_w32(ctx, obj + ADV_RESULT, 0);
    }
    ctx->gpr[3] = g_u32(ctx, obj + ADV_RESULT);
    port_frame_leave(ctx, 0x70);
}

#define SPAWN_PENDING        G_SPAWN_PENDING   /* byte: a spawn is pending */
#define SPAWN_FLAGGED        SMALL_DATA(-0x43E0)   /* byte[4]: players flagged for this scene */
#define STORED_PLAYERS       G_HUMOR_BATTLE_PLAYERS           /* per-seat stored character records */
#define SYNC_RECORDS         G_SYNC_RECORDS           /* per-seat sync records */
enum { STORED_PLAYER_STRIDE = 0x43C, STORED_CHARACTER = 0x20, SYNC_RECORD_STRIDE = 0x48C, PLAYER_REC8 = 0xDAC,
       STK_SPAWN_PACKET = 8, STK_SPAWN_PACKET_SEAT = 0x10 };

/* TObject fields (named in readability round 3). */
enum {
    VT_ACTIVATE = 0x20,   /* vtable slot: activate(self) */
};

/* PSO3_TObjPlayer_SpawnLocalInScene (80230180, 107 instructions).
 * While a spawn is pending (r13-0x43E5): in a card battle announce the local player, then
 * create every other valid, not yet present player that is flagged for the scene (from its
 * stored character, or from its sync record when that slot number is 0..3) at its area entry
 * spawn; outside card battles create the local player from the current identity. Without a
 * pending spawn, request a search for local players in battle state 0x4404. */
void port_TObjPlayer_SpawnLocalInScene(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x30);
    if (g_s8(ctx, SPAWN_PENDING) == 0) {
        if (guest_call(ctx, PSO3_Battle_IsFlag4404Set)) guest_call(ctx, PSO3_TObjPlayer_RequestLookForLocalPlayers);   /* RequestLookForLocalPlayers */
        port_frame_leave(ctx, 0x30);
        return;
    }
    /* card battle: announce the local seat, then create the other flagged players */
    if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C)) {
        guest_call(ctx, PSO3_Net_SendToPlayerOrLoopbackWithSwap, g_u32(ctx, G_GAME_HUD_SEAT));    /* Net_SendToPlayerOrLoopbackWithSwap */
        guest_call(ctx, PSO3_GetGlobalByte6CC8_ThunkF, sp + STK_SPAWN_PACKET);                         /* GetGlobalByte6CC8_ThunkF */
        g_w8(ctx, sp + STK_SPAWN_PACKET_SEAT, g_u32(ctx, G_GAME_HUD_SEAT));
        guest_call(ctx, PSO3_Net_SendPacketTraced_Thunk8, sp + STK_SPAWN_PACKET);                         /* Net_SendPacketTraced_Thunk8 */
        for (u32 i = 0; i < 4; i++) {
            if (i == g_u32(ctx, G_GAME_HUD_SEAT)) continue;
            if (!guest_call(ctx, PSO3_Battle_IsPlayerEntryValid, (u32)(s32)(s16)i)) continue;
            if (guest_call(ctx, FN_PLAYER_BY_SLOT, i)) continue;
            ctx->gpr[3] = SPAWN_FLAGGED;
            if (g_s8(ctx, SPAWN_FLAGGED + i) == 0) continue;
            ctx->gpr[3] = G_SC_OWNED_FLAGS;
            u32 player;
            if (g_s8(ctx, G_SC_OWNED_FLAGS + i) != 0) {
                const u32 stored = STORED_PLAYERS + i * STORED_PLAYER_STRIDE;
                player = guest_call(ctx, PSO3_TObjPlayer_Create, i, 4, stored + STORED_CHARACTER);
                guest_call(ctx, PSO3_Rec8_Copy, player + PLAYER_REC8, stored);
                guest_call(ctx, g_u32(ctx, g_u32(ctx, player + OBJ_VTABLE) + VT_ACTIVATE), player);
            } else {
                const u32 sync = SYNC_RECORDS + i * SYNC_RECORD_STRIDE;
                ctx->gpr[3] = sync;
                if (g_u16(ctx, sync) >= 4) continue;
                player = guest_call(ctx, PSO3_TObjPlayer_CreateFromSyncRecordWithAlloc, sync);          /* CreateFromSyncRecordWithAlloc */
            }
            if (!player) continue;
            /* place the new player at its area entry spawn */
            const u32 slot = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, player);    /* GetU16_1C */
            const u32 spawn = guest_call(ctx, PSO3_TObjPlayer_FindAreaEntrySpawn, player, slot & 0xFFFF);   /* FindAreaEntrySpawn */
            if (!spawn) continue;
            guest_call(ctx, PSO3_TObjFieldBase_CopyPosTo, player, spawn + OBJ_POS);
            g_w32(ctx, player + OBJ_ANGLE_Y, g_u32(ctx, spawn + OBJ_ANGLE_Y));
        }
    } else {
        /* otherwise create the local player from the current identity */
        const u32 identity = guest_call(ctx, PSO3_GetCurrentIdentity_8011B56C, g_u32(ctx, G_GAME_HUD_SEAT));
        if (identity) guest_call(ctx, PSO3_TObjPlayer_Create, 0, g_u32(ctx, G_TOBJPLAYER_CREATE_ARG), identity);
    }
    g_w8(ctx, SPAWN_PENDING, 0);
    port_frame_leave(ctx, 0x30);
}

enum { PLAYER_MOTION_SCALE = 0xC0, PLAYER_CTRL_BLOCK = 0xE0, PLAYER_CONTROLLER = 0x40C, PLAYER_SPAWN_INFO_WORD = 0xDB0,
       PLAYER_FX_STATE = 0xDB8, PLAYER_FX_A = 0xDBC, PLAYER_FX_B = 0xDC0, PLAYER_FX_C = 0xDC4, PLAYER_FX_FLAG = 0xDC8, PLAYER_FX_ZERO = 0xDCC,
       CTRL_BLOCK_SIZE = 0xC00, SPAWN_INFO_STRIDE = 32, SPAWNREC_POS = 0xAC, SPAWNREC_SCALE = 0xC4, PLAYER_SHADOW_SIZE = 0x48 };
#define SPAWN_INFO_TABLE        G_RECENT_PLAYER_TABLE
#define CTRL_BLOCKS             G_CTRL_BLOCKS   /* per-slot controller blocks */
#define SPAWN_POSE_MOTION_F32   CONST_POOL(-0x4758)   /* f32 0.0: motion scale of the first pose */
#define PLAYER_FX_INIT_F32      CONST_POOL(-0x4754)   /* f32 1.0 */

/* TPlayerMotionIface fields (named in readability round 3). */
enum {
    MOTIFACE_VT_GET_KIND = 0x130,   /* vtable slot: motion bank / kind */
    MOTIFACE_VT_GET_SET = 0x1C,   /* vtable slot: motion set from the two controller values */
};

/* PSO3_TObjPlayer_CreateFromSpawnRecord (801F50F8, 112 instructions). r3 player, r4 parent,
 * r5 spawn record, r6 spawn index, r7 no-shadow flag. Construct the player, place it at the
 * record's spawn position/angle, bind its controller block (r13-0x55B0 + slot*0xC00), pose it
 * once with motion scale r2-0x4758, choose the weapon motion set, copy the record's +0xC4 value,
 * reset the +0xDB8 effect block and, unless flagged, attach its shadow object. Returns self. */
void port_TObjPlayer_CreateFromSpawnRecord(CPUState* ctx) {
    const u32 self = ctx->gpr[3], record = ctx->gpr[5], index = ctx->gpr[6], no_shadow = ctx->gpr[7];
    guest_call(ctx, PSO3_TObjPlayer_Ctor, self);                               /* PSO3_TObjPlayer_Ctor (r4..r6 as given) */
    g_w32(ctx, self + OBJ_VTABLE, G_STORY_CHAR_PLAYER_VTABLE);
    guest_call(ctx, PSO3_TObjPlayer_SetSub3DC, self, 1);
    guest_call(ctx, PSO3_TObjPlayer_SetSub3DC, self, 1);
    /* position and angle from the spawn record */
    const u32 spawn_info = SPAWN_INFO_TABLE + index * SPAWN_INFO_STRIDE;
    g_w32(ctx, self + PLAYER_SPAWN_INFO_WORD, g_u32(ctx, spawn_info + 4));
    const u32 pos = guest_call(ctx, PSO3_TObjPlayer_SpawnRec_GetPos, record + SPAWNREC_POS, spawn_info);   /* SpawnRec_GetPos */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + OBJ_POS, pos);
    g_w32(ctx, self + OBJ_ANGLE_Y, guest_call(ctx, PSO3_TObjPlayer_SpawnRec_GetAngle, record + SPAWNREC_POS));      /* SpawnRec_GetAngle */
    guest_call(ctx, PSO3_TObjPlayer_SetControllerVoiceSetByClass, self);                               /* SetControllerVoiceSetByClass */
    /* bind the slot's controller block */
    const u32 slot = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self) & 0xFFFF;
    const u32 block_offset = slot * CTRL_BLOCK_SIZE;
    g_w32(ctx, self + PLAYER_CTRL_BLOCK, g_u32(ctx, CTRL_BLOCKS) + block_offset);
    const u32 slot_word = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self, block_offset);
    guest_call(ctx, PSO3_TObjPlayer_Controller_SetU16, self, slot_word);
    guest_call(ctx, PSO3_TObjPlayer_ReloadMotionSet, self);                               /* ReloadMotionSet */
    /* pose the model once at its spawn point */
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    guest_call(ctx, PSO3_Nj_TranslateV_80387300, 0, self + OBJ_POS);
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, self + OBJ_ANGLE_Y));
    set_fpr(ctx, 1, g_f32(ctx, SPAWN_POSE_MOTION_F32));
    guest_call(ctx, PSO3_TObjPlayer_DrawMotionWithCallback_800A03F0, self, g_u32(ctx, self + PLY_MOTION), g_u32(ctx, self + PLAYER_CTRL_BLOCK));   /* DrawMotionWithCallback */
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    /* choose the motion set from the weapon kind and the controller */
    const u32 weapon_kind = guest_call(ctx, PSO3_TObjPlayer_GetWeaponMotionKind, self);       /* GetWeaponMotionKind */
    u32 controller = g_u32(ctx, self + PLAYER_CONTROLLER);
    const u32 motion_bank = guest_call(ctx, g_u32(ctx, g_u32(ctx, controller + 8) + MOTIFACE_VT_GET_KIND), controller);
    const u32 value = (u32)(s32)(s16)guest_call(ctx, PSO3_TObjPlayer_Controller_GetValue, self);   /* Controller_GetValue */
    const u32 value_b = guest_call(ctx, PSO3_TObjPlayer_Controller_GetValue_b, self);           /* Controller_GetValue_b */
    controller = g_u32(ctx, self + PLAYER_CONTROLLER);
    const u32 motion_set = guest_call(ctx, g_u32(ctx, g_u32(ctx, controller + 8) + MOTIFACE_VT_GET_SET), controller, value_b, value);
    guest_call(ctx, PSO3_TObjEnemyBase_SetMotionSet, self, motion_set, motion_bank, weapon_kind);   /* SetMotionSet */
    /* motion scale from the record, reset the effect block */
    set_fpr(ctx, 1, g_f32(ctx, record + SPAWNREC_SCALE));
    set_fpr(ctx, 0, g_f32(ctx, PLAYER_FX_INIT_F32));
    write_f32(ctx, self + PLAYER_MOTION_SCALE, ctx->fpr[1]);
    g_w32(ctx, self + PLAYER_FX_STATE, 0);
    write_f32(ctx, self + PLAYER_FX_A, ctx->fpr[0]);
    write_f32(ctx, self + PLAYER_FX_B, ctx->fpr[0]);
    write_f32(ctx, self + PLAYER_FX_C, ctx->fpr[0]);
    g_w32(ctx, self + PLAYER_FX_ZERO, 0);
    g_w32(ctx, self + PLAYER_FX_FLAG, 1);
    ctx->gpr[3] = 0;
    if (no_shadow == 0 && guest_call(ctx, FN_HEAP_ALLOC, PLAYER_SHADOW_SIZE))
        guest_call(ctx, PSO3_Object_CtorThunk27, ctx->gpr[3], self);
    ctx->gpr[3] = self;
}

/* ===================================================================================== */
/* Battle figures                                                                         */
/* ===================================================================================== */

#define FN_FIGURE_PLAY_SE PSO3_TCFigureCreatureBase_PlaySeAtPos   /* PSO3_TCFigureCreatureBase_PlaySeAtPos(figure, se, 0) */

enum { FIGURE_EQUIP_STATE = 0x550, FIGURE_EQUIP_COUNT = 0x99C, FIGURE_EQUIP_DELAY = 0x9A0,
       FIGURE_EQUIP_WAIT_FRAME = 1, FIGURE_EQUIP_ARMOR = 2, FIGURE_EQUIP_TWICE = 3,
       FIGURE_EQUIP_GAP = 6, FIGURE_EQUIP_REPEATS = 2,
       ITEM_VF_EQUIP = 0x78 };

/* PSO3_TCFigureHumor_UpdateEquipAnim (802009F0, 85 instructions). r3 humanoid battle figure,
 * r4 its field player. Equip-animation state +0x550: 1 waits for the motion frame, then runs the
 * kind-6 item's equip virtual (+0x78) or plays SE 0x40018A0C; 2 spawns the armor effect for the
 * player's slot with SE 0x40009E0A; 3 runs the kind-3 item's equip virtual with SE 0x40009E0A
 * twice, 6 frames apart (+0x9A0 delay, +0x99C count). States 1-3 end back in state 0. */
void port_TCFigureHumor_UpdateEquipAnim(CPUState* ctx) {
    const u32 figure = ctx->gpr[3], player = ctx->gpr[4];
    const s32 state = g_s32(ctx, figure + FIGURE_EQUIP_STATE);
    if (state == FIGURE_EQUIP_WAIT_FRAME) {
        guest_call(ctx, PSO3_TObjPlayer_GetControllerOrFlags, player);
        if (!guest_call(ctx, PSO3_TObjMotion_FrameCrossed, player)) return;
        const u32 item = guest_call(ctx, PSO3_Item_GetSlotKind6, player);
        if (item) guest_call(ctx, g_u32(ctx, g_u32(ctx, item + OBJ_VTABLE) + ITEM_VF_EQUIP), item);
        else guest_call(ctx, FN_FIGURE_PLAY_SE, figure, SE_ITEM6_EQUIP, 0);
        g_w32(ctx, figure + FIGURE_EQUIP_STATE, 0);
    } else if (state == FIGURE_EQUIP_ARMOR) {
        const u32 slot = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, player);
        guest_call(ctx, PSO3_ItemEffArmor_Spawn, slot);
        guest_call(ctx, FN_FIGURE_PLAY_SE, figure, SE_EQUIP, 0);
        g_w32(ctx, figure + FIGURE_EQUIP_STATE, 0);
    } else if (state == FIGURE_EQUIP_TWICE) {
        const s32 delay = g_s32(ctx, figure + FIGURE_EQUIP_DELAY);
        ctx->gpr[3] = (u32)delay;
        if (delay > 0) { g_w32(ctx, figure + FIGURE_EQUIP_DELAY, (u32)(delay - 1)); return; }
        const u32 item = guest_call(ctx, PSO3_Item_GetSlotKind3, player);
        if (item) guest_call(ctx, g_u32(ctx, g_u32(ctx, item + OBJ_VTABLE) + ITEM_VF_EQUIP), item);
        guest_call(ctx, FN_FIGURE_PLAY_SE, figure, SE_EQUIP, 0);
        g_w32(ctx, figure + FIGURE_EQUIP_DELAY, FIGURE_EQUIP_GAP);
        const u32 count = g_u32(ctx, figure + FIGURE_EQUIP_COUNT);
        g_w32(ctx, figure + FIGURE_EQUIP_COUNT, count + 1);
        ctx->gpr[3] = count;
        if ((s32)(count + 1) >= FIGURE_EQUIP_REPEATS) {
            g_w32(ctx, figure + FIGURE_EQUIP_STATE, 0);
            g_w32(ctx, figure + FIGURE_EQUIP_COUNT, 0);
            g_w32(ctx, figure + FIGURE_EQUIP_DELAY, 0);
        }
    }
}
