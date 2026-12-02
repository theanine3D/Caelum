/* p4a.c - draft ports: the blocking character save and a TWindow helper
 * (builder plan priority 1: these differ between the PAL and USA/Japan discs).
 *
 *   0x80116FDC PSO3_CharSave_RunBlocking                 (287 instructions)
 *   0x8030BA88 PSO3_TWindow_ResetAndAddTextLine          (34 instructions)
 *
 * HOST-SIDE EFFECTS: CharSave_RunBlocking does memory-card I/O (writes the character file), opens
 * message windows, polls the pad and the disc and presents frames in several wait loops (each
 * frame is its own guest_call, so the loops never nest). TWindow_ResetAndAddTextLine only builds
 * a window object.
 */
#include "port.h"

/* r13 = 0x80581F20 (small data area) */
#define P4A_SDA(off) (0x80581F20u + (u32)(off))

static inline void p4a_wf32(CPUState* ctx, u32 a, f32 v) {
    union { f32 f; u32 u; } x;
    x.f = v;
    g_w32(ctx, a, x.u);
}

enum {
    P4A_PAD_RECORD = G_PAD_STATE,   /* the pad state record handed to Pad_IsPressed */
    P4A_WIN_POS    = G_P4A_WIN_POS,   /* message window placement (f32 x,y) */
    P4A_WIN_SIZE   = G_P4A_WIN_SIZE,   /* message window size (f32 w,h) */
    P4A_WIN_POS_AN = G_P4A_WIN_POS_AN,   /* animation target written once (f32 x,y) */
    P4A_IMAGE_PAIR = G_CRYPT_SEEDS,   /* two words that both receive the save-image base */
};
#define P4A_CARD_CHECK_ARG  P4A_SDA(-0x506C)   /* u32: argument of TCheckMemoryCard_New */
#define P4A_FLAG_POS        P4A_SDA(-0x53B7)   /* u8: animation position computed */
#define P4A_FLAG_VAL        P4A_SDA(-0x53B0)   /* u8: animation value computed */
#define P4A_VAL             P4A_SDA(-0x53B4)   /* f32: that animation value */
#define P4A_SAVE_STATE      P4A_SDA(-0x53F8)   /* u32: save state word (set to 6 when writing) */
#define P4A_CARD            P4A_SDA(-0x53F4)   /* u32: the current card/slot number */
#define P4A_ENC_ARG         P4A_SDA(-0x5418)   /* u32: block handed to EncryptBlock */

/* object layout: vtable pointer, and the vtable slots used here */
enum {
    P4A_OBJ_VTABLE     = 0x18,   /* object -> its vtable */
    P4A_VT_DESTRUCTOR  = 0x08,   /* vtable slot 2: destructor (r4 = 1: also free) */
    P4A_VT_UPDATE      = 0x0C,   /* vtable slot 3: per-frame update */
};

/* pad masks, window text ids (group, index) and constant-pool floats used below */
enum {
    P4A_PAD_ABORT_BUTTON   = 0x8,     /* Pad_IsPressed mask: abort the card check */
    P4A_PAD_CONTINUE_MASK  = 0x60E,   /* Pad_IsPressed mask: dismiss the failure window */
    P4A_TEXT_GRP_CARD      = 0x18,    /* text group: memory-card messages */
    P4A_TEXT_GRP_CARD_ERR  = 0x14,    /* text group: card error messages */
    P4A_TEXT_GRP_SCROLL    = 0x32,    /* text group of the scroll-bar window line */
    P4A_SCENE_AFTER_FAIL   = 2,       /* scene requested after a failed save */
};
#define P4A_F32_WIN_X_OFFSET   (GUEST_R2 - 0x6670)   /* f32 20.0: x offset added to the window position */
#define P4A_F32_WIN_Y_OFFSET   (GUEST_R2 - 0x666C)   /* f32 10.0: y offset added to the window bottom */
#define P4A_F32_WIN_W_INSET    (GUEST_R2 - 0x6668)   /* f32 40.0: subtracted from the window width */

/* delete a game object through its destructor (virtual slot 2 = +8 of the vtable at +0x18) */
static void p4a_delete(CPUState* ctx, u32 obj) {
    if (obj == 0) return;
    guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + P4A_OBJ_VTABLE) + P4A_VT_DESTRUCTOR), obj, 1);
}

/* a memory-card status of -127 (0xFFFFFF81) or -125 (0xFFFFFF83) */
static int p4a_status_is_81_or_83(CPUState* ctx) {
    u32 st = guest_call(ctx, PSO3_MemCard_GetLastStatus, 0);               /* MemCard_GetLastStatus */
    if ((u32)(st + 0x10000u) == 0xFF81u) return 1;
    st = guest_call(ctx, PSO3_MemCard_GetLastStatus, 0);
    return (u32)(st + 0x10000u) == 0xFF83u;
}

/* ============================================================================================
 * 0x80116FDC PSO3_CharSave_RunBlocking (287 instructions)
 *
 * Saves the current character to the memory card with on-screen messages, blocking until done.
 *  1. Opens a TCheckMemoryCard object and pumps frames until it reports done (pad button 8 or a
 *     disc error aborts: returns 0).
 *  2. Sets up the message-window animation values once (small-data flags).
 *  3. Prepares the character file. If that fails a message window (text 0x18/4) is shown until a
 *     disc error, then returns 0.
 *  4. Otherwise encrypts the entry, writes the character file, shows the "saving" window (0x18/2)
 *     and runs the card state machine until it ends. Result r29 = 1 if the card stayed and the
 *     last status was neither -127 nor -125, else 0.
 *  5. Shows a result window (0x14/1 for status -127/-125, else 0x18/5); when the save failed
 *     (r29 == 0) it waits for pad button 0x60E (then requests scene 2) or a disc error.
 * Arguments: none. Returns 1 if the file was saved, else 0.
 *
 * Callee-saved registers mirrored: r29 (result; the caller's value until it is assigned),
 * r30 (check-card object, later the current message window), r31 (the pad record). The caller's
 * values are restored on return.
 * ========================================================================================== */
void port_CharSave_RunBlocking(CPUState* ctx)
{
    const u32 s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    u32 result = 0;

    u32 card_obj = guest_call(ctx, PSO3_TCheckMemoryCard_New, g_u32(ctx, P4A_CARD_CHECK_ARG), 0, 1);   /* TCheckMemoryCard_New */
    ctx->gpr[30] = card_obj;
    if (card_obj == 0) goto done;                           /* original: r3 = 0, leave */

    guest_call(ctx, PSO3_Object_Set4cOneB, card_obj);                 /* Object_Set4cOneB */
    ctx->gpr[31] = P4A_PAD_RECORD;
    for (;;) {                                              /* wait until the check-card object is done */
        guest_call(ctx, PSO3_Nj_ApplyViewport_8038B558);                       /* Nj_ApplyViewport */
        guest_call(ctx, g_u32(ctx, g_u32(ctx, card_obj + P4A_OBJ_VTABLE) + P4A_VT_UPDATE), card_obj);   /* virtual slot 3: update */
        if (guest_call(ctx, PSO3_Object_Check3cIs1, card_obj) != 0) {  /* Object_Check3cIs1 */
            p4a_delete(ctx, card_obj);
            break;
        }
        guest_call(ctx, PSO3_Pad_Update_800C97E8);                       /* Pad_Update */
        guest_call(ctx, PSO3_Loader_WaitIdleFrames);                       /* Loader_WaitIdleFrames */
        guest_call(ctx, PSO3_MemCard_DrawWaitFrame);                       /* MemCard_DrawWaitFrame */
        if ((s8)guest_call(ctx, PSO3_Disc_PollError_800C96DC) != 0 ||        /* Disc_PollError */
            guest_call(ctx, PSO3_Pad_IsPressed, ctx->gpr[31], P4A_PAD_ABORT_BUTTON) != 0) {   /* Pad_IsPressed(8): abort */
            p4a_delete(ctx, card_obj);
            result = 0;
            goto done;
        }
        guest_call(ctx, PSO3_Frame_End_800FC81C);                       /* Frame_End */
    }

    /* step 2: one-time animation values for the message windows */
    if ((s8)g_u8(ctx, P4A_FLAG_POS) == 0) {
        f32 f1 = g_f32(ctx, P4A_WIN_POS + 4), f0 = g_f32(ctx, P4A_WIN_SIZE + 4);
        f32 f3 = g_f32(ctx, P4A_F32_WIN_X_OFFSET);
        f32 f2 = g_f32(ctx, P4A_WIN_POS);
        f0 = f1 + f0;
        f1 = g_f32(ctx, P4A_F32_WIN_Y_OFFSET);
        f2 = f3 + f2;
        g_w8(ctx, P4A_FLAG_POS, 1);
        f0 = f1 + f0;
        p4a_wf32(ctx, P4A_WIN_POS_AN, f2);
        p4a_wf32(ctx, P4A_WIN_POS_AN + 4, f0);
    }
    if ((s8)g_u8(ctx, P4A_FLAG_VAL) == 0) {
        f32 f0 = g_f32(ctx, P4A_F32_WIN_W_INSET), f1 = g_f32(ctx, P4A_WIN_SIZE);
        g_w8(ctx, P4A_FLAG_VAL, 1);
        f0 = f1 - f0;
        p4a_wf32(ctx, P4A_VAL, f0);
    }

    if (guest_call(ctx, PSO3_MemCard_PrepareCharacterFile) == 0) {                /* MemCard_PrepareCharacterFile failed */
        u32 w = guest_call(ctx, PSO3_TWindowMessage_New, P4A_WIN_POS, P4A_WIN_SIZE, 1, 4);   /* TWindowMessage_New */
        ctx->gpr[30] = w;
        if (w != 0) {
            u32 text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, P4A_TEXT_GRP_CARD, 4);        /* Text_GetString */
            guest_call(ctx, PSO3_TWindow_AddLine, w, text, 3);                /* TWindow_AddLine */
            guest_call(ctx, PSO3_UIObject_ParentToMainCtrl, w);                         /* UIObject_ParentToMainCtrl */
        }
        guest_call(ctx, PSO3_TWindow_ResetLines, w);                    /* TWindow_ResetLines (also for a null window) */
        for (;;) {
            guest_call(ctx, PSO3_Nj_ApplyViewport_8038B558);
            guest_call(ctx, PSO3_Pad_Update_800C97E8);
            guest_call(ctx, PSO3_Loader_WaitIdleFrames);
            guest_call(ctx, PSO3_MemCard_DrawWaitFrame);
            if ((s8)guest_call(ctx, PSO3_Disc_PollError_800C96DC) != 0) break;
            guest_call(ctx, PSO3_Frame_End_800FC81C);
        }
        p4a_delete(ctx, w);
        result = 0;
        goto done;
    }

    /* step 4: success: write the character file, show the "saving" window */
    guest_call(ctx, PSO3_SaveImage_GetBase_Thunk);                           /* SaveImage_GetBase_Thunk */
    u32 base = guest_call(ctx, PSO3_GetGlobal5404_Field118);                /* GetGlobal5404_Field118 */
    g_w32(ctx, P4A_IMAGE_PAIR + 4, base);
    g_w32(ctx, P4A_IMAGE_PAIR, base);
    guest_call(ctx, PSO3_EncryptBlock, g_u32(ctx, P4A_ENC_ARG));  /* EncryptBlock */
    guest_call(ctx, PSO3_CreateFileEntry, 1);                        /* CreateFileEntry */
    guest_call(ctx, PSO3_CharFile_Write);                           /* CharFile_Write (memory card) */
    g_w32(ctx, P4A_SAVE_STATE, 6);
    guest_call(ctx, PSO3_Global_Store3At10, 0x23);                     /* Global_Store3At10 */
    u32 w = guest_call(ctx, PSO3_TWindowMessage_New, P4A_WIN_POS, P4A_WIN_SIZE, 1, 4);
    ctx->gpr[30] = w;
    guest_call(ctx, PSO3_Global_Set3At10);                           /* Global_Set3At10 */
    if (w != 0) {
        u32 text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, P4A_TEXT_GRP_CARD, 2);
        guest_call(ctx, PSO3_TWindow_AddLine, w, text, 3);
        guest_call(ctx, PSO3_UIObject_ParentToMainCtrl, w);
    }
    guest_call(ctx, PSO3_TWindow_ResetLines, w);

    /* run the card state machine until it is finished */
    u32 saved_ok;
    for (;;) {
        guest_call(ctx, PSO3_Nj_ApplyViewport_8038B558);
        guest_call(ctx, PSO3_Pad_Update_800C97E8);
        guest_call(ctx, PSO3_MemCard_OpStateMachine_8011A13C);                       /* MemCard_OpStateMachine */
        guest_call(ctx, PSO3_MemCard_DrawWaitFrame);
        if (guest_call(ctx, PSO3_MemCard_Probe, g_u32(ctx, P4A_CARD)) != 1) {   /* MemCard_Probe: card gone */
            saved_ok = 0;
            break;
        }
        if (guest_call(ctx, PSO3_MemCard_GetOpState) == 0) {            /* MemCard_GetOpState: idle */
            saved_ok = 1;
            ctx->gpr[29] = 1;
            if (p4a_status_is_81_or_83(ctx)) saved_ok = 0;
            break;
        }
        guest_call(ctx, PSO3_Frame_End_800FC81C);
    }
    ctx->gpr[29] = saved_ok;
    p4a_delete(ctx, ctx->gpr[30]);

    /* step 5: the result window */
    guest_call(ctx, PSO3_Global_Store3At10, 0x23);
    w = guest_call(ctx, PSO3_TWindowMessage_New, P4A_WIN_POS, P4A_WIN_SIZE, 1, 4);
    ctx->gpr[30] = w;
    guest_call(ctx, PSO3_Global_Set3At10);
    if (w != 0) {
        u32 text;
        if (p4a_status_is_81_or_83(ctx))
            text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, P4A_TEXT_GRP_CARD_ERR, 1);
        else
            text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, P4A_TEXT_GRP_CARD, 5);
        guest_call(ctx, PSO3_TWindow_AddLine, w, text, 3);
        guest_call(ctx, PSO3_UIObject_ParentToMainCtrl, w);
    }
    guest_call(ctx, PSO3_TWindow_ResetLines, w);

    if (saved_ok == 0) {                                    /* failed: wait for the pad / a disc error */
        ctx->gpr[31] = P4A_PAD_RECORD;
        for (;;) {
            guest_call(ctx, PSO3_Nj_ApplyViewport_8038B558);
            guest_call(ctx, PSO3_Pad_Update_800C97E8);
            guest_call(ctx, PSO3_Loader_WaitIdleFrames);
            guest_call(ctx, PSO3_MemCard_DrawWaitFrame);
            if ((s8)guest_call(ctx, PSO3_Disc_PollError_800C96DC) != 0) break;
            if (guest_call(ctx, PSO3_Pad_IsPressed, ctx->gpr[31], P4A_PAD_CONTINUE_MASK) != 0) {
                guest_call(ctx, PSO3_Scene_Request_8000EA98, P4A_SCENE_AFTER_FAIL);            /* Scene_Request(2) */
                break;
            }
            guest_call(ctx, PSO3_Frame_End_800FC81C);
        }
    }
    p4a_delete(ctx, ctx->gpr[30]);
    result = saved_ok;

done:
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
    ctx->gpr[3] = result;
}

/* ============================================================================================
 * 0x8030BA88 PSO3_TWindow_ResetAndAddTextLine (34 instructions)
 *
 * Builds the scroll-bar message window of a TWindow owner: creates it into this+0x66C and, if
 * that worked, adds one line of text 0x32/0, resets the lines, then runs two init thunks.
 * Argument r3 = owner object. No result.
 * Callee-saved registers mirrored: r31 (= the owner object).
 * ========================================================================================== */
enum { P4A_OWNER_SCROLLBAR = 0x66C };   /* owner field: the TWindowMessageScrollBar */

void port_TWindow_ResetAndAddTextLine(CPUState* ctx)
{
    const u32 s31 = ctx->gpr[31];
    const u32 self = ctx->gpr[3];
    ctx->gpr[31] = self;

    u32 sb = guest_call(ctx, PSO3_TWindowMessageScrollBar_Create, G_CARD_SCROLL_RECT, G_CARD_SCROLL_PARAMS, 0, 0x1E);   /* TWindowMessageScrollBar_Create */
    g_w32(ctx, self + P4A_OWNER_SCROLLBAR, sb);
    sb = g_u32(ctx, self + P4A_OWNER_SCROLLBAR);
    if (sb != 0) {
        u32 text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, P4A_TEXT_GRP_SCROLL, 0);   /* Text_GetString */
        guest_call(ctx, PSO3_TWindow_AddLine, g_u32(ctx, self + P4A_OWNER_SCROLLBAR), text, 3);   /* TWindow_AddLine */
        guest_call(ctx, PSO3_TWindow_ResetLines, g_u32(ctx, self + P4A_OWNER_SCROLLBAR));            /* TWindow_ResetLines */
        guest_call(ctx, PSO3_TWindowBase_GetEntry_Thunk, g_u32(ctx, self + P4A_OWNER_SCROLLBAR));            /* TWindowBase_GetEntry_Thunk */
        guest_call(ctx, PSO3_Object_InitFloats70, g_u32(ctx, self + P4A_OWNER_SCROLLBAR));            /* Object_InitFloats70 */
    }
    ctx->gpr[31] = s31;
}
