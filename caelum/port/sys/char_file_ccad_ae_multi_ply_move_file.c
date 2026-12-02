/* p3a.c - draft ports: the character-file save loop and the two memory-card file menus
 * (builder plan priority 1: these differ between the PAL and USA/Japan discs).
 *
 *   0x80113ACC PSO3_CharFile_OpenAndQueue                 (359 instructions)
 *   0x802DEDF0 PSO3_TCCAdAeMultiPlyMoveFile_Ctor          (145 instructions)
 *   0x802B27D0 PSO3_TCCAdAeMultiPlyFileSelect_Ctor        (134 instructions)
 *
 * HOST-SIDE EFFECTS: OpenAndQueue does memory-card I/O (open/mount/write the character file),
 * opens message windows, polls the pad and the disc and presents frames. The two constructors
 * load Ae packages (disc/file reads through the callees) and allocate layers.
 */
#include "port.h"

/* r13 = 0x80581F20 (small data area) */
#define SDA(off) (0x80581F20u + (u32)(off))

/* Field offsets shared by the game objects used below. */
enum {
    OBJ_VTABLE     = 0x18,   /* every game object: pointer to its vtable */
    MENU_PKG_A     = 0x60,   /* menu sequence: first Ae package (language-dependent) */
    MENU_PKG_B     = 0x70,   /* menu sequence: second Ae package (language 5) */
    VSLOT_DTOR     = 0x8,    /* vtable slot 2: destructor(obj, delete_flag) */
    VSLOT_UPDATE   = 0xC,    /* vtable slot 3: per-frame update */
    /* the character-file record (S = CF_FILE_REC): window animation positions it holds */
    OBJ_CLASS_ID   = 0x0,    /* every game object: class id word */
    MENUSEQ_STATE  = 0x34,   /* TCCMenuSeqBase: menu state */
    AELAYER_ELEM   = 0x1C,   /* TAeLayer: the embedded layout element / card object */
    MF_ENTRIES     = 0x78, MF_ENTRIES_SIZE = 0x1DC, MF_ENTRY_STRIDE = 0x44, MFE_HAS_INFO = 0x40,   /* TCCAdAeMultiPlyMoveFile: 7 per-slot text entries */
    MOVEFILE_LAYOUT = 0x6C,        /* AE layer object that receives the texts and slot layers */
    MOVEFILE_LAYER_74 = 0x74,      /* layer whose element is attached for the used save slots */
    MOVEFILE_CURSOR_COL = 0x254,   /* u32: cursor column (0..1) */
    MOVEFILE_CURSOR_ROW = 0x258,   /* u32: cursor row (0..3) */
    MOVEFILE_NAME_A = 0x25C,       /* char[16] (three name strings, 0x30 bytes) */
    MOVEFILE_SELECTED = 0x28C,     /* u8: -1 = nothing selected */
    MOVEFILE_BOX_TEXT_42 = 0x290,  /* text drawn into layout element 0x42 */
    MOVEFILE_BOX_COLOR = 0x294,    /* colour word of each 0x10-byte box record (the four records start at 0x290) */
    MOVEFILE_BOX_STRIDE = 0x10,
    MOVEFILE_BOX_MODE_42 = 0x298,  /* word at +8 of the box-42 record */
    MOVEFILE_BOX_TEXT_45 = 0x2A0,
    MOVEFILE_BOX_MODE_45 = 0x2A8,
    MOVEFILE_BOX_TEXT_44 = 0x2B0,
    MOVEFILE_BOX_MODE_44 = 0x2B8,
    MOVEFILE_BOX_TEXT_43 = 0x2C0,
    MOVEFILE_BOX_MODE_43 = 0x2C8,
    MOVEFILE_SLOT_POS = 0x2D0,     /* 2x4 grid of 0x30-byte transforms */
    MOVEFILE_CARD_OBJ = 0x450,     /* Ae object that is positioned */
    MOVEFILE_ICON_SRC = 0x474,     /* layer whose element is the cursor icon source */
    MOVEFILE_FLAGS = 0x498,        /* bit 0 set once the Ae object is placed */
    FILESEL_STATE = 0x34,          /* TCCAdAeMultiPlyFileSelect: s32 layout state */
    FILESEL_LAYER_A = 0x64, FILESEL_LAYER_B = 0x68, FILESEL_LAYER_C = 0x6C,
    FILESEL_SRC_LAYER = 0x78,      /* layer whose element is the icon source */
    FILESEL_ENTRIES = 0x7C, FILESEL_ENTRIES_SIZE = 0x1DC, FILESEL_ENTRY_STRIDE = 0x44, FILESEL_ENTRY_HAS_INFO = 0x40,
    FILESEL_CURSOR_COL = 0x258, FILESEL_CURSOR_ROW = 0x25C,
    FILESEL_SELECTED = 0x290,      /* s8: selected icon index (0xFF = none) */
    FILESEL_BOX_88 = 0x294, FILESEL_BOX_89 = 0x2A4, FILESEL_BOX_87 = 0x2B4, FILESEL_BOX_86 = 0x2C4,   /* 16-byte text records */
    CFREC_POS_A_X  = 0x1D8,  /* f32: "saving" window x */
    CFREC_POS_A_Y  = 0x1DC,  /* f32: "saving" window y */
    CFREC_POS_B_X  = 0x1E0,  /* f32: result window x */
    CFREC_POS_B_Y_IN = 0x1E4, /* f32: source of the result window y */
    CFREC_POS_C_X  = 0x1E8,  /* f32 */
    CFREC_POS_C_Y  = 0x1EC,  /* f32 */
    /* constant pool offsets below r2 (GUEST_R2 - x) */
    POOL_F32_20_0  = 0x6670, /* f32 20.0 */
    POOL_F32_10_0  = 0x666C, /* f32 10.0 */
    POOL_F32_40_0  = 0x6668, /* f32 40.0 */
    POOL_F32_640_0 = 0x6660, /* f32 640.0: screen width */
    POOL_F32_0_5   = 0x6664, /* f32 0.5 */
};

static inline void p3a_wf32(CPUState* ctx, u32 a, f32 v) {
    union { f32 f; u32 u; } x;
    x.f = v;
    g_w32(ctx, a, x.u);
}

/* ============================================================================================
 * 0x80113ACC PSO3_CharFile_OpenAndQueue (359 instructions)
 *
 * Saves the current character to the memory card, with the on-screen messages around it.
 *  1. Opens a TCheckMemoryCard object and pumps frames until it reports "done" (pad button 8 or a
 *     disc error aborts: returns 0).
 *  2. Loop: prepares the character file on the card (on a retry first re-checks and re-opens the
 *     card). If that fails, a message window waits for the pad (button 4) / a disc error, returns 0.
 *  3. On success: stores the identity and encrypts the entry, writes the character file, shows
 *     the "saving" window and runs the card state machine until it finishes. A card status of
 *     -127 or -125 (the card was pulled / the file is busy) asks for a retry (r22 = 1).
 *  4. Then a result window (text 0x14/1 "retry?" or 0x18/5 "done") is shown; for a retry it waits
 *     for pad button 0xC (answer yes -> loop again), otherwise for button 0x60E (-> leave the scene).
 * Returns r20: 1 = the file was saved, 0 = it was not.
 *
 * The callee-saved registers are mirrored in ctx->gpr[19..31] exactly as the original keeps them,
 * and the caller's values restored on return (callees spill them into stack frames that later
 * uninitialised reads can pick up):
 *   r19 = the pad record (0x804A2938), later the current message window
 *   r20 = the check-card object, later the result (0/1)        r21 = r24 = 0x803F02A0 (window size)
 *   r22 = retry flag                                            r23 = r25 = 0x803F0298 (window pos)
 *   r26 = 0x803F02A8        r27 = pad record 0x804A2938         r28/r29/r30 = &S + 0x1E8/0x1E0/0x1D8
 *   r31 = &S (0x80455290, the character file name/buffer record)
 * ========================================================================================== */
enum {
    CF_PAD_RECORD  = G_PAD_STATE,   /* the pad state record handed to Pad_IsPressed */
    CF_WIN_POS     = G_CF_WIN_POS,   /* message window placement (f32 x,y) */
    CF_WIN_SIZE    = G_CF_WIN_SIZE,   /* message window size (f32 w,h) */
    CF_WIN_AUX     = G_CF_WIN_AUX,   /* a second f32 pair read for the animation values */
    CF_FILE_REC    = G_CF_FILE_REC,   /* character file record (name) used by OpenByName; r31 */
};
#define CF_CARD        SDA(-0x53F4)   /* u32: the current card/slot number */
#define CF_FLAG_A      SDA(-0x53AF)   /* u8: "position A computed" */
#define CF_FLAG_B      SDA(-0x53A8)   /* u8 */
#define CF_VAL_B       SDA(-0x53AC)   /* f32 */
#define CF_FLAG_C      SDA(-0x53A7)   /* u8 */
#define CF_FLAG_D      SDA(-0x53A6)   /* u8 */

/* delete a game object through its destructor (virtual slot 2 = +8 of the vtable at +0x18) */
static void p3a_delete(CPUState* ctx, u32 obj) {
    if (obj == 0) return;
    guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + VSLOT_DTOR), obj, 1);
}

static u32 p3a_pressed(CPUState* ctx, u32 button) {
    return guest_call(ctx, PSO3_Pad_IsPressed, CF_PAD_RECORD, button);
}

static u32 p3a_charfile_body(CPUState* ctx) {
    const u32 S = CF_FILE_REC;

    ctx->gpr[31] = S;
    u32 card_obj = guest_call(ctx, PSO3_TCheckMemoryCard_New, g_u32(ctx, SDA(-0x506C)), 0, 1);   /* TCheckMemoryCard_New */
    ctx->gpr[20] = card_obj;
    if (card_obj == 0) return 0;

    /* wait until the check-card object is done */
    guest_call(ctx, PSO3_Object_Set4cOneB, card_obj);                 /* Object_Set4cOneB */
    ctx->gpr[19] = CF_PAD_RECORD;
    for (;;) {
        guest_call(ctx, PSO3_Nj_ApplyViewport_8038B558);                       /* Nj_ApplyViewport */
        guest_call(ctx, g_u32(ctx, g_u32(ctx, card_obj + OBJ_VTABLE) + VSLOT_UPDATE), card_obj);   /* virtual slot 3: update */
        if (guest_call(ctx, PSO3_Object_Check3cIs1, card_obj) != 0) break;   /* Object_Check3cIs1 */
        guest_call(ctx, PSO3_Pad_Update_800C97E8);                       /* Pad_Update */
        guest_call(ctx, PSO3_Loader_WaitIdleFrames);                       /* Loader_WaitIdleFrames */
        guest_call(ctx, PSO3_MemCard_DrawWaitFrame);                       /* MemCard_DrawWaitFrame */
        if ((s8)guest_call(ctx, PSO3_Disc_PollError_800C96DC) != 0 || p3a_pressed(ctx, 8) != 0) {   /* disc error / abort */
            p3a_delete(ctx, card_obj);
            return 0;
        }
        guest_call(ctx, PSO3_Frame_End_800FC81C);                       /* Frame_End */
    }
    p3a_delete(ctx, card_obj);

    /* the register set the original builds before the main loop */
    ctx->gpr[24] = CF_WIN_SIZE;  ctx->gpr[25] = CF_WIN_POS;
    ctx->gpr[21] = ctx->gpr[24]; ctx->gpr[23] = ctx->gpr[25];
    ctx->gpr[27] = CF_PAD_RECORD;
    ctx->gpr[30] = S + 0x1D8;    ctx->gpr[26] = CF_WIN_AUX;
    ctx->gpr[29] = S + 0x1E0;    ctx->gpr[28] = S + 0x1E8;
    ctx->gpr[22] = 0;                                       /* retry flag */

    for (;;) {
        /* one-time animation values for the "saving" window (flags in the small data area) */
        if (g_u8(ctx, CF_FLAG_A) == 0) {
            f32 f1 = g_f32(ctx, CF_WIN_POS + 4), f0 = g_f32(ctx, CF_WIN_SIZE + 4);
            f32 f3 = g_f32(ctx, GUEST_R2 - POOL_F32_20_0);
            f0 = f1 + f0;
            f32 f2 = g_f32(ctx, CF_WIN_POS);
            f1 = g_f32(ctx, GUEST_R2 - POOL_F32_10_0);
            f2 = f3 + f2;
            g_w8(ctx, CF_FLAG_A, 1);
            f0 = f1 + f0;
            p3a_wf32(ctx, S + 0x1D8, f2);
            p3a_wf32(ctx, S + 0x1DC, f0);
        }
        if (g_u8(ctx, CF_FLAG_B) == 0) {
            f32 f0 = g_f32(ctx, GUEST_R2 - POOL_F32_40_0), f1 = g_f32(ctx, CF_WIN_SIZE);
            g_w8(ctx, CF_FLAG_B, 1);
            f0 = f1 - f0;
            p3a_wf32(ctx, CF_VAL_B, f0);
        }

        /* prepare the character file (a retry re-checks and re-opens the card first) */
        u32 ok;
        if (ctx->gpr[22] == 0) {
            ok = guest_call(ctx, PSO3_MemCard_PrepareCharacterFile);              /* MemCard_PrepareCharacterFile */
        } else {
            guest_call(ctx, SDK_CARDCheck, g_u32(ctx, CF_CARD));
            if (guest_call(ctx, PSO3_MemCard_OpenByName, g_u32(ctx, CF_CARD), S, 1) != 0) {  /* MemCard_OpenByName */
                ok = 1;
            } else if (guest_call(ctx, PSO3_MemCard_Probe, g_u32(ctx, CF_CARD)) == 0) {  /* MemCard_Probe */
                ok = guest_call(ctx, PSO3_MemCard_PrepareCharacterFile);
            } else if (guest_call(ctx, PSO3_MemCard_FinishAndClose, g_u32(ctx, CF_CARD)) != 0) {  /* MemCard_FinishAndClose */
                ok = guest_call(ctx, PSO3_MemCard_PrepareCharacterFile);
            } else if (guest_call(ctx, PSO3_MemCard_Mount, g_u32(ctx, CF_CARD)) == 0) {  /* MemCard_Mount */
                ok = guest_call(ctx, PSO3_MemCard_PrepareCharacterFile);
            } else if (guest_call(ctx, PSO3_MemCard_MountAndCheck, g_u32(ctx, CF_CARD)) == 0) {  /* MemCard_MountAndCheck */
                ok = 1;
            } else {
                ok = guest_call(ctx, PSO3_MemCard_PrepareCharacterFile);
            }
        }

        if (ok == 0) {
            /* the file could not be prepared: show the error window until the pad answers */
            u32 w = guest_call(ctx, PSO3_TWindowMessage_New, CF_WIN_POS, CF_WIN_SIZE, 1, 4);   /* TWindowMessage_New */
            ctx->gpr[19] = w;
            guest_call(ctx, PSO3_TWindow_AddLine, w, guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x18, 3), 3);   /* AddLine(text 0x18/3) */
            guest_call(ctx, PSO3_TWindow_ResetLines, w);                /* TWindow_ResetLines */
            for (;;) {
                guest_call(ctx, PSO3_Nj_ApplyViewport_8038B558);
                guest_call(ctx, PSO3_Pad_Update_800C97E8);
                guest_call(ctx, PSO3_Loader_WaitIdleFrames);
                guest_call(ctx, PSO3_MemCard_DrawWaitFrame);
                if ((s8)guest_call(ctx, PSO3_Disc_PollError_800C96DC) != 0 || p3a_pressed(ctx, 4) != 0) break;
                guest_call(ctx, PSO3_Frame_End_800FC81C);
            }
            p3a_delete(ctx, w);
            return 0;
        }

        /* success: store the character, write the file, show the "saving" window */
        ctx->gpr[22] = 0;
        guest_call(ctx, PSO3_SaveSystem_LoadCurrentIdentityAndCards);                       /* SaveSystem_LoadCurrentIdentityAndCards */
        guest_call(ctx, PSO3_Save_EncryptAndCreateEntry);                       /* Save_EncryptAndCreateEntry */
        guest_call(ctx, PSO3_MemCard_WriteCharacterFile);                       /* MemCard_WriteCharacterFile */
        guest_call(ctx, PSO3_Global_Store3At10, 0x23);                 /* Global_Store3At10 */
        u32 w = guest_call(ctx, PSO3_TWindowMessage_New, ctx->gpr[25], ctx->gpr[24], 1, 4);
        ctx->gpr[19] = w;
        guest_call(ctx, PSO3_Global_Set3At10);                       /* Global_Set3At10 */
        if (w != 0) {
            guest_call(ctx, PSO3_TWindow_AddLine, w, guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x18, 2), 3);
            guest_call(ctx, PSO3_UIObject_ParentToMainCtrl, w);                /* UIObject_ParentToMainCtrl */
        }
        guest_call(ctx, PSO3_TWindow_ResetLines, w);

        /* run the card state machine until it is finished */
        for (;;) {
            guest_call(ctx, PSO3_Nj_ApplyViewport_8038B558);
            guest_call(ctx, PSO3_Pad_Update_800C97E8);
            guest_call(ctx, PSO3_MemCard_OpStateMachine_8011A13C);                   /* MemCard_OpStateMachine */
            guest_call(ctx, PSO3_MemCard_DrawWaitFrame);
            if (guest_call(ctx, PSO3_MemCard_Probe, g_u32(ctx, CF_CARD)) != 1) {   /* card gone */
                ctx->gpr[20] = 0;
                break;
            }
            if (guest_call(ctx, PSO3_MemCard_GetOpState) == 0) {        /* MemCard_GetOpState: idle */
                ctx->gpr[20] = 1;
                u32 st = guest_call(ctx, PSO3_MemCard_GetLastStatus, 0);   /* MemCard_GetLastStatus */
                if ((u32)(st + 0x10000u) == 0xFF81u ||                              /* status -127 */
                    (u32)(guest_call(ctx, PSO3_MemCard_GetLastStatus, 0) + 0x10000u) == 0xFF83u) { /* status -125 */
                    ctx->gpr[20] = 0;
                    ctx->gpr[22] = 1;                       /* retry */
                }
                break;
            }
            guest_call(ctx, PSO3_Frame_End_800FC81C);
        }
        p3a_delete(ctx, ctx->gpr[19]);

        /* the result window */
        guest_call(ctx, PSO3_Global_Store3At10, 0x23);
        w = guest_call(ctx, PSO3_TWindowMessage_New, ctx->gpr[23], ctx->gpr[21], 1, 4);
        ctx->gpr[19] = w;
        guest_call(ctx, PSO3_Global_Set3At10);
        if (w != 0) {
            if (ctx->gpr[22] != 0)
                guest_call(ctx, PSO3_TWindow_AddLine, w, guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x14, 1), 3);
            else
                guest_call(ctx, PSO3_TWindow_AddLine, w, guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x18, 5), 3);
            guest_call(ctx, PSO3_UIObject_ParentToMainCtrl, w);
        }
        guest_call(ctx, PSO3_TWindow_ResetLines, w);

        if (ctx->gpr[20] == 0) {
            if (g_u8(ctx, CF_FLAG_C) == 0) {
                f32 f1 = g_f32(ctx, GUEST_R2 - POOL_F32_640_0), f0 = g_f32(ctx, CF_WIN_AUX);
                f32 f2 = g_f32(ctx, GUEST_R2 - POOL_F32_0_5);
                f0 = f1 - f0;
                g_w8(ctx, CF_FLAG_C, 1);
                f0 = f2 * f0;
                p3a_wf32(ctx, S + 0x1E0, f0);
            }
            if (g_u8(ctx, CF_FLAG_D) == 0) {
                f32 f1 = g_f32(ctx, S + 0x1E4), f0 = g_f32(ctx, CF_WIN_AUX + 4);
                f32 f3 = g_f32(ctx, GUEST_R2 - POOL_F32_20_0), f2 = g_f32(ctx, S + 0x1E0);
                f0 = f1 + f0;
                f1 = g_f32(ctx, GUEST_R2 - POOL_F32_10_0);
                f2 = f3 + f2;
                g_w8(ctx, CF_FLAG_D, 1);
                f0 = f1 + f0;
                p3a_wf32(ctx, S + 0x1E8, f2);
                p3a_wf32(ctx, S + 0x1EC, f0);
            }
            for (;;) {                                      /* wait for the pad answer */
                guest_call(ctx, PSO3_Nj_ApplyViewport_8038B558);
                guest_call(ctx, PSO3_Pad_Update_800C97E8);
                guest_call(ctx, PSO3_Loader_WaitIdleFrames);
                guest_call(ctx, PSO3_MemCard_DrawWaitFrame);
                if ((s8)guest_call(ctx, PSO3_Disc_PollError_800C96DC) != 0) break;
                if (ctx->gpr[22] != 0) {
                    if (p3a_pressed(ctx, 0xC) != 0) { ctx->gpr[22] = 0; break; }
                } else if (p3a_pressed(ctx, 0x60E) != 0) {
                    guest_call(ctx, PSO3_BattleScene_HandleDiscErrorExit_800C64F8);           /* BattleScene_HandleDiscErrorExit */
                    break;
                }
                guest_call(ctx, PSO3_Frame_End_800FC81C);
            }
        }
        p3a_delete(ctx, ctx->gpr[19]);
        if (ctx->gpr[22] == 0) return ctx->gpr[20];
    }
}

void port_CharFile_OpenAndQueue(CPUState* ctx)
{
    u32 saved[13];
    for (int i = 0; i < 13; i++) saved[i] = ctx->gpr[19 + i];
    port_frame_enter(ctx, 0x40);
    u32 result = p3a_charfile_body(ctx);
    port_frame_leave(ctx, 0x40);
    for (int i = 0; i < 13; i++) ctx->gpr[19 + i] = saved[i];
    ctx->gpr[3] = result;
}

/* ============================================================================================
 * 0x802DEDF0 PSO3_TCCAdAeMultiPlyMoveFile_Ctor (145 instructions)
 *
 * Constructor of the "move/copy character file" menu sequence between the two memory cards.
 * r3 = self, r4 passed through to the base constructor (kind 0xF). Fills the vtable, zeroes the
 * file-slot tables, initialises the 7 slot name strings (text 0xE/0x1C, 0x13 chars each), the
 * 4 colour words (0xFF333333) and the 4 option records, then loads the Ae packages and creates
 * three layers (two with flag 0x80 set). A failed package load puts the sequence in state 3.
 * Returns self.
 * Mirrored callee-saved registers: r31 = self (whole function); r28/r29/r30 = loop counter /
 * zero / byte offset (i*0x44) during the name loop, 7 / 0 / 0x1EC afterwards.
 * ========================================================================================== */
enum {
    MF_VTABLE      = VTABLE_TCCAdAeMultiPlyMoveFile,
    MF_KIND        = 0xF,
    MF_PKG_A       = G_MF_PKG_A, /* Ae package file name for the sequence */
    MF_PKG_B       = G_MF_PKG_B, /* second package (language 5) */
};
/* TCCMenuSeqBase fields (named in readability round 3). */
enum {
    MENUSEQ_PREV_STATE = 0x38,   /* s32 previous menu state (-1 at start) */
};

void port_TCCAdAeMultiPlyMoveFile_Ctor(CPUState* ctx)
{
    const u32 s28 = ctx->gpr[28], s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    const u32 self = ctx->gpr[3];
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCCMenuSeqBase_Ctor, self, ctx->gpr[4], MF_KIND);      /* TCCMenuSeqBase_Ctor */

    g_w32(ctx, self + OBJ_VTABLE, MF_VTABLE);
    g_w32(ctx, self + OBJ_CLASS_ID, g_u32(ctx, SDA(-0x67D8)));
    g_w32(ctx, self + 0x64, 0);
    g_w32(ctx, self + 0x68, 0);
    g_w32(ctx, self + MOVEFILE_LAYOUT, 0);
    g_w32(ctx, self + MOVEFILE_ICON_SRC, 0);
    g_w32(ctx, self + MOVEFILE_LAYER_74, 0);
    g_w32(ctx, self + MENUSEQ_STATE, 0);
    g_w32(ctx, self + MENUSEQ_PREV_STATE, 0xFFFFFFFFu);
    g_w32(ctx, self + MOVEFILE_FLAGS, 0);
    g_w32(ctx, self + MOVEFILE_CURSOR_COL, 1);
    g_w32(ctx, self + MOVEFILE_CURSOR_ROW, 0);
    g_w8(ctx, self + MOVEFILE_SELECTED, 0xFF);
    g_w32(ctx, SDA(-0x3DA4), 0);
    guest_call(ctx, SDK_memset, self + MOVEFILE_NAME_A, 0, 0x30);
    guest_call(ctx, SDK_memset, self + MOVEFILE_SLOT_POS, 0, 0x180);
    guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_ResetHeldPlates);                                  /* MoveFile_ResetHeldPlates */
    guest_call(ctx, SDK_memset, self + MF_ENTRIES, 0, MF_ENTRIES_SIZE);

    /* seven slot records of 0x44 bytes: name string at +0x78, a zero word at +0xB8 */
    ctx->gpr[30] = 0;
    ctx->gpr[28] = 0;
    ctx->gpr[29] = 0;
    for (u32 i = 0; i < 7; i++) {
        ctx->gpr[28] = i;
        ctx->gpr[30] = i * 0x44;
        g_w32(ctx, self + MF_ENTRIES + MFE_HAS_INFO + i * MF_ENTRY_STRIDE, 0);
        u32 name = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0xE, 0x1C);        /* Text_GetString */
        guest_call(ctx, SDK_strncpy, self + MF_ENTRIES + i * MF_ENTRY_STRIDE, name, 0x13);
    }
    ctx->gpr[28] = 7;
    ctx->gpr[30] = 7 * 0x44;

    for (u32 i = 0; i < 4; i++) g_w32(ctx, self + MOVEFILE_BOX_COLOR + i * MOVEFILE_BOX_STRIDE, 0xFF333333u);
    g_w32(ctx, self + MOVEFILE_BOX_MODE_42, 1);
    g_w32(ctx, self + MOVEFILE_BOX_MODE_45, 1);
    g_w32(ctx, self + MOVEFILE_BOX_MODE_44, 2);
    g_w32(ctx, self + MOVEFILE_BOX_MODE_43, 2);
    g_w32(ctx, self + MOVEFILE_BOX_TEXT_42, guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x26, 0));
    g_w32(ctx, self + MOVEFILE_BOX_TEXT_45, guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x26, 1));
    g_w32(ctx, self + MOVEFILE_BOX_TEXT_44, 0);
    g_w32(ctx, self + MOVEFILE_BOX_TEXT_43, 0);

    /* the Ae packages; a failed load puts the sequence in state 3 */
    g_w32(ctx, self + MENU_PKG_A, guest_call(ctx, PSO3_AePackage_CreateForLang, self, MF_PKG_A, 1, g_u32(ctx, SDA(-0x5A04))));
    if (g_u32(ctx, self + MENU_PKG_A) == 0) guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 3);   /* TCCMenuSeqBase_SetState */
    g_w32(ctx, self + MENU_PKG_B, guest_call(ctx, PSO3_AePackage_CreateForLang, self, MF_PKG_B, 1, 5));
    if (g_u32(ctx, self + MENU_PKG_B) == 0) guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 3);

    /* three layers; the first two (id 0x12) and the third (id 0) are created hidden (flag 0x80) */
    static const struct { u32 slot, id; } layers[3] = { { MOVEFILE_ICON_SRC, 0x12 }, { MOVEFILE_CARD_OBJ, 0x12 }, { MOVEFILE_LAYER_74, 0 } };
    for (int k = 0; k < 3; k++) {
        g_w32(ctx, self + layers[k].slot, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + MENU_PKG_B), layers[k].id, 1));
        u32 layer = g_u32(ctx, self + layers[k].slot);
        if (layer != 0) guest_call(ctx, PSO3_CardObjFlags_Set80, layer + AELAYER_ELEM);   /* CardObjFlags_Set80 */
    }

    port_frame_leave(ctx, 0x20);
    ctx->gpr[28] = s28; ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[3] = self;
}

/* ============================================================================================
 * 0x802B27D0 PSO3_TCCAdAeMultiPlyFileSelect_Ctor (134 instructions)
 *
 * Constructor of the character-file selection menu (same family as MoveFile above, kind 0xE,
 * all field offsets shifted by 4 in the lower part). Loads two Ae packages and two layers
 * (flag 0x80 set on each); a failed package load puts the sequence in state 3, and a failed
 * first layer returns early (the second layer is then not created). Returns self.
 * Mirrored callee-saved registers: as MoveFile (r31 = self, r28/r29/r30 loop state).
 * ========================================================================================== */
enum {
    FS_VTABLE      = VTABLE_TCCAdAeMultiPlyFileSelect,
    FS_KIND        = 0xE,
    FS_PKG_A       = G_FS_PKG_A,
    FS_PKG_B       = G_FS_PKG_B,
};
/* TCCAdAeMultiPlyFileSelect fields (named in readability round 3). */
enum {
    FILESEL_BOX_COLOR = 0x298,   /* u32 colour 0xFF333333 at +4 of each 16-byte box record (x4) */
    FILESEL_BOX_88_MODE = 0x29C,   /* s32 mode word (+8) of the FILESEL_BOX_88 record */
    FILESEL_BOX_89_MODE = 0x2AC,   /* s32 mode word (+8) of the FILESEL_BOX_89 record */
    FILESEL_BOX_87_MODE = 0x2BC,   /* s32 mode word (+8) of the FILESEL_BOX_87 record */
    FILESEL_BOX_86_MODE = 0x2CC,   /* s32 mode word (+8) of the FILESEL_BOX_86 record */
    FILESEL_EFFECT_LAYER = 0x74,   /* u32 TAeLayer (id 0x12) of the effect package */
};

void port_TCCAdAeMultiPlyFileSelect_Ctor(CPUState* ctx)
{
    const u32 s28 = ctx->gpr[28], s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    const u32 self = ctx->gpr[3];
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCCMenuSeqBase_Ctor, self, ctx->gpr[4], FS_KIND);      /* TCCMenuSeqBase_Ctor */

    g_w32(ctx, self + OBJ_VTABLE, FS_VTABLE);
    g_w32(ctx, self + OBJ_CLASS_ID, g_u32(ctx, SDA(-0x6A48)));
    g_w32(ctx, self + FILESEL_STATE, 0);
    g_w32(ctx, self + 0x38, 0xFFFFFFFFu);
    g_w32(ctx, self + FILESEL_LAYER_A, 0);
    g_w32(ctx, self + FILESEL_LAYER_B, 0);
    g_w32(ctx, self + FILESEL_LAYER_C, 0);
    g_w32(ctx, self + 0x74, 0);
    g_w32(ctx, self + 0x474, 0);
    g_w32(ctx, self + FILESEL_CURSOR_COL, 0);
    g_w32(ctx, self + FILESEL_CURSOR_ROW, 0);
    g_w8(ctx, self + FILESEL_SELECTED, 0xFF);
    g_w32(ctx, SDA(-0x415C), 0);
    guest_call(ctx, SDK_memset, self + 0x260, 0, 0x30);
    guest_call(ctx, SDK_memset, self + 0x2D4, 0, 0x180);
    guest_call(ctx, SDK_memset, self + FILESEL_ENTRIES, 0, FILESEL_ENTRIES_SIZE);

    ctx->gpr[30] = 0;
    ctx->gpr[28] = 0;
    ctx->gpr[29] = 0;
    for (u32 i = 0; i < 7; i++) {
        ctx->gpr[28] = i;
        ctx->gpr[30] = i * 0x44;
        g_w32(ctx, self + FILESEL_ENTRIES + FILESEL_ENTRY_HAS_INFO + i * FILESEL_ENTRY_STRIDE, 0);
        u32 name = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0xE, 0x1C);        /* Text_GetString */
        guest_call(ctx, SDK_strncpy, self + FILESEL_ENTRIES + i * FILESEL_ENTRY_STRIDE, name, 0x13);
    }
    ctx->gpr[28] = 7;
    ctx->gpr[30] = 7 * 0x44;

    for (u32 i = 0; i < 4; i++) g_w32(ctx, self + FILESEL_BOX_COLOR + i * 0x10, 0xFF333333u);
    g_w32(ctx, self + FILESEL_BOX_88_MODE, 1);
    g_w32(ctx, self + FILESEL_BOX_89_MODE, 1);
    g_w32(ctx, self + FILESEL_BOX_87_MODE, 2);
    g_w32(ctx, self + FILESEL_BOX_86_MODE, 2);
    g_w32(ctx, self + FILESEL_BOX_88, guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x26, 0));
    g_w32(ctx, self + FILESEL_BOX_89, guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x26, 1));
    g_w32(ctx, self + FILESEL_BOX_87, 0);
    g_w32(ctx, self + FILESEL_BOX_86, 0);

    g_w32(ctx, self + MENU_PKG_A, guest_call(ctx, PSO3_AePackage_CreateForLang, self, FS_PKG_A, 1, g_u32(ctx, SDA(-0x5A04))));
    if (g_u32(ctx, self + MENU_PKG_A) == 0) guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 3);   /* TCCMenuSeqBase_SetState */
    g_w32(ctx, self + MENU_PKG_B, guest_call(ctx, PSO3_AePackage_CreateForLang, self, FS_PKG_B, 1, 5));
    if (g_u32(ctx, self + MENU_PKG_B) == 0) guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 3);

    g_w32(ctx, self + FILESEL_EFFECT_LAYER, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + MENU_PKG_B), 0x12, 1));   /* TAeLayer_Create */
    u32 layer = g_u32(ctx, self + FILESEL_EFFECT_LAYER);
    if (layer != 0) {
        guest_call(ctx, PSO3_CardObjFlags_Set80, layer + AELAYER_ELEM);                /* CardObjFlags_Set80 */
        g_w32(ctx, self + FILESEL_SRC_LAYER, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + MENU_PKG_B), 0, 1));
        layer = g_u32(ctx, self + FILESEL_SRC_LAYER);
        if (layer != 0) guest_call(ctx, PSO3_CardObjFlags_Set80, layer + AELAYER_ELEM);
    }

    port_frame_leave(ctx, 0x20);
    ctx->gpr[28] = s28; ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[3] = self;
}
