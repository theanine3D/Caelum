#include "enhance_ar.h"
/* misc.c - ui: 4 port(s), split out of hand_scrd.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"
/* TObject fields (named in readability round 3). */
enum {
    OBJ_VTABLE = 0x18,   /* vtable pointer */
};



static const u32 K_Heap_Alloc          = PSO3_Heap_Alloc_80134514;

static const u32 K_SysAlloc            = PSO3_SysAlloc_8002C654;

static const u32 K_memmove             = SDK_memmove;

static const u32 K_File_GetSize        = PSO3_File_GetSize_8004D4B4;

static const u32 K_SysHeap_Alloc       = PSO3_SysHeap_Alloc_8038CF94;

static const u32 K_File_Read           = PSO3_File_Read_8004D528;

static const u32 K_OSLink              = SDK_OSLink;

static const u32 K_TMovie_GetStream    = PSO3_TMovie_GetStream;

static const u32 K_UIObject_MarkForDelete = PSO3_UIObject_MarkForDelete_80017B74;

/* =====================================================================================
 *  Item trade state (r13-0x4D4D state byte, r13-0x4D50 flag halfword, r13-0x4D48 timer)
 * ===================================================================================== */
enum {
    TRADE_STATE = -0x4d4d,       /* s8 trade state */
    TRADE_FLAGS = -0x4d50,       /* u16 flag bits */
    TRADE_TIMER = -0x4d48,       /* frames waited for the other side */
    TRADE_PEER  = -0x4d4e,       /* s8 peer slot */
    TRADE_WIN   = -0x4d40        /* the trade window object */
};

enum { NAME_GUILDCARD = G_STR_CARD_GUILD_FALLBACK, NAME_CHARACTER = G_CF_FILE_REC, NAME_SYSTEM = G_STR_CARD_SYSTEM };

enum { AE_LAYER_VTABLE = VTABLE_TAeLayer, AE_CLIP_VTABLE = 0x8047B8C4, AE_OBJ_VTABLE = VTABLE_TAeObject };

static const u32 K_Battle_IsFlag4404Set = PSO3_Battle_IsFlag4404Set;

static const u32 K_TObjPlayer_GetLocalPlayer = PSO3_TObjPlayer_GetLocalPlayer;

static const u32 K_TCCEntryCounterSequence_Create = PSO3_TCCEntryCounterSequence_Create;

/* =====================================================================================
 *  Menu character model, motion init, menu sequence base
 * ===================================================================================== */
static const u32 K_SysFreeWrap         = PSO3_SysFreeWrap;

static const u32 K_GetCurrentIdentity  = PSO3_GetCurrentIdentity_8011B56C;

static const u32 K_CharVisual_Copy     = PSO3_CharVisual_Copy;

   /* (dst, src) */
static const u32 K_ChrPartLoader_Ctor  = PSO3_ChrPartLoader_Ctor;

static const u32 K_SaveSlot_IsUsed_Thunk6 = PSO3_SaveSlot_IsUsed_Thunk6;

static const u32 K_GetIdentityObj      = PSO3_GetIdentityObj;

static const u32 K_TCFigureHumor_GetAppearanceForCard = PSO3_TCFigureHumor_GetAppearanceForCard;

static const u32 K_Card_IsStoryCharOwned = PSO3_Card_IsStoryCharOwned_801E9AA4;

static const u32 K_CharModel_ResolveVariant = PSO3_CharModel_ResolveVariant;

static const u32 K_Global_Set6978      = PSO3_Global_Set6978;

static const u32 K_Global_Set6978_18   = PSO3_Global_Set6978_18;

static const u32 K_TCCPlayerTexCtrl_Ctor = PSO3_TCCPlayerTexCtrl_Ctor;

static const u32 K_TMenuCharModel_InitMotion = PSO3_TMenuCharModel_InitMotion;

static const u32 K_Object_Check4a8Zero = PSO3_Object_Check4a8Zero;

static const u32 K_TMenuCharModel_PlayIdleVariant1 = PSO3_TMenuCharModel_PlayIdleVariant1;

static const u32 K_TMenuCharModel_PlayIdleVariant2 = PSO3_TMenuCharModel_PlayIdleVariant2;

static const u32 K_TMenuCharModel_PlayIdleBase = PSO3_TMenuCharModel_PlayIdleBase;

static const u32 K_TObjMotion_AdvanceMotion = PSO3_TObjMotion_AdvanceMotion_800A0BAC;

static const u32 K_TCCMenuSeqBase_IsCloseRequested = PSO3_TCCMenuSeqBase_IsCloseRequested;

static const u32 K_TCCMenuSeqBase_RequestClose = PSO3_TCCMenuSeqBase_RequestClose;

static const u32 K_TObjControl_SetFlag8 = PSO3_TObjControl_SetFlag8;

static const u32 K_TCCMenuSeqBase_IsStateJustChanged = PSO3_TCCMenuSeqBase_IsStateJustChanged;

static const u32 K_Scene_IsCardBattle  = PSO3_Scene_IsCardBattle_8022D79C;

static const u32 K_TCCMenuSeqBase_UpdatePlayerSlotStates = PSO3_TCCMenuSeqBase_UpdatePlayerSlotStates;

static const u32 K_TCCMenuSeqBase_SetState = PSO3_TCCMenuSeqBase_SetState;

/* =====================================================================================
 *  Field offsets and constants of the functions below
 * ===================================================================================== */
/* TMenuCharModel (menu character model object) */
enum {
    MM_COLOR         = 0x60,   /* colour word (0xF3D5 = default, darkened by 0x100 per frame) */
    MM_STATE         = 0xfc,   /* state machine state */
    MM_PENDING_STATE = 0x100,  /* requested state + 1 (0 = none) */
    MM_KIND          = 0x104,  /* which character the model shows */
    MM_ARG           = 0x108,  /* loader argument (character / story id) */
    MM_IDENTITY      = 0x10c,  /* identity index or player slot, depending on the kind */
    MM_SAVE_SLOT     = 0x110,  /* save slot of kind 1 */
    MM_CARD          = 0x12c,  /* card of kind 7 */
    MM_IDLE_TIMER    = 0x130,  /* frames since the motion started */
    MM_DARKEN        = 0x134,  /* 1 = darken the colour word each frame */
    MM_VISUAL        = 0x138,  /* the model's own copy of the character visual (0x50 bytes) */
    MM_LOADER        = 0x188,  /* part loader (0x4AC bytes) */
    MM_TEXCTRL       = 0x18c   /* texture controller */
};
enum { MM_STATE_RELEASE = 0, MM_STATE_BUILD = 1, MM_STATE_WAIT_LOADER = 2, MM_STATE_IDLE = 3 };
enum { MM_KIND_PLAYER = 0, MM_KIND_SAVE_SLOT = 1, MM_KIND_PLAYER_ALT = 2, MM_KIND_IDENTITY_FIRST = 3,
       MM_KIND_IDENTITY_LAST = 6, MM_KIND_STORY_CARD = 7, MM_KIND_OTHER_PLAYER = 8 };
enum {
    MM_COLOR_DEFAULT   = 0xF3D5,  /* colour word for player / save slot visuals */
    MM_COLOR_DARKEN    = 0x100,
    MM_IDLE_VARIANT1_A = 0x384,   /* idle timer values (frames) */
    MM_IDLE_VARIANT2   = 0x546,
    MM_IDLE_VARIANT1_B = 0x708,
    MM_IDLE_WRAP       = 0x8ca,
    MM_LOADER_SIZE     = 0x4ac,
    MM_IDENT_VISUAL    = 0x370    /* offset of the character visual inside an identity object */
};
/* TCCMenuSeqBase (card-city menu sequence) */
enum {
    MS_STATE      = 0x1c,   /* current state */
    MS_FLAGS      = 0x30,   /* flags: 2/4 state-change pair, 0x10 delete, 0x20 countdown */
    MS_NEXT_STATE = 0x34,   /* state entered when the countdown expires */
    MS_COUNTER_40 = 0x40,
    MS_COUNTER_44 = 0x44,
    MS_STATE_TIME = 0x48,   /* frames in the current state */
    MS_COUNTDOWN  = 0x5c
};
enum { MS_FLAG_CHANGED = 2, MS_FLAG_CHANGED_PREV = 4, MS_FLAG_DELETE = 0x10, MS_FLAG_COUNTDOWN = 0x20 };
/* TCardCityCtrl */
enum { CITY_ENTRY_DONE = 0x1c };   /* 1 once the entry counter sequence was created */
/* relocatable module object: +0 bss area, +4 file image */
enum { REL_BSS = 0, REL_IMAGE = 4, REL_HDR_BSS_SIZE = 0x20, REL_STREAM_INIT_FN = 0x34 };

/* ---- skipped functions ----
 * none: all 120 functions of the list are ported above (see hand_scrd.rows).
 * Items worth a second look when proving: 0x801AE1E8 (frame leftovers of the table copy), 0x80250E38 (FPR
 * spill words via port_save_fpr; ps1 of f29..f31 is not re-quantised), 0x802A5C40 (large state machine),
 * 0x803167DC (PRS core: per-byte guest calls, ends only on the stream's end flag). */

/* releases the menu model's texture controller (+0x18C: virtual deleting destructor, slot +8) and its
 * part loader (+0x188: SysFreeWrap(p, 1)), clearing both pointers */
static void menu_model_release(CPUState* ctx, u32 self) {
    u32 p = g_u32(ctx, self + MM_TEXCTRL);
    if (p != 0) {
        const u32 fn = g_u32(ctx, g_u32(ctx, p + OBJ_VTABLE) + 8);
        ctx->gpr[12] = fn;
        guest_call(ctx, fn, p, 1);
        g_w32(ctx, self + MM_TEXCTRL, 0);
    }
    p = g_u32(ctx, self + MM_LOADER);
    if (p != 0) {
        guest_call(ctx, K_SysFreeWrap, p, 1);
        g_w32(ctx, self + MM_LOADER, 0);
    }
}

/* allocates a 0x4AC-byte part loader and constructs it over the model's visual copy (+0x138):
 * (loader, owner, visual, arg); 0 on allocation failure */
static u32 menu_model_make_loader(CPUState* ctx, u32 self, u32 arg) {
    u32 p = guest_call(ctx, K_SysAlloc, MM_LOADER_SIZE);
    if (p != 0) p = guest_call(ctx, K_ChrPartLoader_Ctor, p, self, self + MM_VISUAL, arg);
    return p;
}

/* PSO3_Rel_LoadAndLink(this, name) (original: 0x801B0DB4, 49 ins): loads a relocatable module file:
 * this+0 / +4 start empty; the file size (File_GetSize(name)) > 0 gets a buffer (SysHeap_Alloc,
 * +4) and the file is read into it; when the module header (+0x20 of the image) asks for a bss
 * area it is allocated into +0; then OSLink(image, bss) and the module's init function (the pointer
 * at +0x34 of TMovie_GetStream(this)) is called.  Returns `this` (also on an allocation failure).
 * Reads a file (host-side I/O). */
void port_Rel_LoadAndLink(CPUState* ctx) {
    const u32 self = ctx->gpr[3], name = ctx->gpr[4];
    g_w32(ctx, self + REL_BSS, 0);
    g_w32(ctx, self + REL_IMAGE, 0);
    const s32 size = (s32)guest_call(ctx, K_File_GetSize, name);
    if (size > 0) {
        g_w32(ctx, self + REL_IMAGE, guest_call(ctx, K_SysHeap_Alloc, (u32)size));
        if (g_u32(ctx, self + REL_IMAGE) == 0) { ctx->gpr[3] = self; return; }
        guest_call(ctx, K_File_Read, name, g_u32(ctx, self + REL_IMAGE));
        const u32 bss = g_u32(ctx, g_u32(ctx, self + REL_IMAGE) + REL_HDR_BSS_SIZE);
        if (bss != 0) {
            g_w32(ctx, self + REL_BSS, guest_call(ctx, K_SysHeap_Alloc, bss));
            if (g_u32(ctx, self + REL_BSS) == 0) { ctx->gpr[3] = self; return; }
        }
        guest_call(ctx, K_OSLink, g_u32(ctx, self + REL_IMAGE), g_u32(ctx, self + REL_BSS));
        const u32 stream = guest_call(ctx, K_TMovie_GetStream, self);
        if (stream != 0) {
            const u32 fn = g_u32(ctx, stream + REL_STREAM_INIT_FN);
            ctx->gpr[12] = fn;
            guest_call(ctx, fn, stream);
        }
    }
    ctx->gpr[3] = self;
}

/* PSO3_TCardCityCtrl_Update(this) (original: 0x802708F4, 22 ins): once the battle flag
 * (Battle_IsFlag4404Set) is up and a local player exists, creates the entry counter sequence
 * (TCCEntryCounterSequence_Create) a single time (+0x1C = 1). */
void port_TCardCityCtrl_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_Battle_IsFlag4404Set) != 0 && g_s32(ctx, self + CITY_ENTRY_DONE) == 0) {
        if (guest_call(ctx, K_TObjPlayer_GetLocalPlayer) != 0) {
            guest_call(ctx, K_TCCEntryCounterSequence_Create);
            g_w32(ctx, self + CITY_ENTRY_DONE, 1);
        }
    }
}

/* PSO3_TMenuCharModel_Update(this) (original: 0x802A5C40, 353 ins): state machine (state +0xFC,
 * pending state +0x100: when set the state returns to it minus one after a release).  States 0 / 1
 * release the old model (texture controller +0x18C, part loader +0x188).  State 1 builds the model
 * for the kind in +0x104: 0 / 2 the current player's visual (identity 0xFFFF + 0x370, colour word
 * +0x60 = 0xF3D5), 1 the visual of save slot +0x110, 3..6 the identity object of +0x10C, 7 a card's
 * story character (+0x12C / +0x108: appearance memmove of 0x50 bytes; owned story characters get a
 * plain loader, others a resolved variant plus a TCCPlayerTexCtrl), 8 another player's visual
 * (0x804E1C7C + slot * 0x43C + 0x390 when the flag byte at r13-0x43E4 + slot is set, else 0x804E2D6C +
 * slot * 0x48C + 0xC8; the local slot r13-0x5BB8 uses the current identity); then InitMotion and state 2.
 * State 2 waits for the loader (Check4a8Zero) -> state 3, timer +0x130 = 0.  State 3 counts the idle
 * timer: darkens the colour word (-0x100) when +0x134 == 1, plays the idle variants at 0x384 / 0x708
 * (variant 1) and 0x546 (variant 2), wraps at 0x8CA (base idle) and advances the motion. */
void port_TMenuCharModel_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 state = g_s32(ctx, self + MM_STATE);
    if (state == MM_STATE_RELEASE || state == MM_STATE_BUILD) {
        menu_model_release(ctx, self);
        const u32 pend = g_u32(ctx, self + MM_PENDING_STATE);
        if (pend != 0) {
            g_w32(ctx, self + MM_STATE, pend - 1);
            g_w32(ctx, self + MM_PENDING_STATE, 0);
            return;
        }
        if (state == MM_STATE_RELEASE) return;
        const s32 kind = g_s32(ctx, self + MM_KIND);
        if (kind == MM_KIND_PLAYER || kind == MM_KIND_PLAYER_ALT) {
            const u32 id = guest_call(ctx, K_GetCurrentIdentity, 0xFFFF);
            guest_call(ctx, K_CharVisual_Copy, self + MM_VISUAL, id + MM_IDENT_VISUAL);
            g_w32(ctx, self + MM_LOADER, menu_model_make_loader(ctx, self, 0));
            g_w32(ctx, self + MM_COLOR, MM_COLOR_DEFAULT);
        } else if (kind == MM_KIND_SAVE_SLOT) {
            const u32 id = guest_call(ctx, K_SaveSlot_IsUsed_Thunk6, g_u32(ctx, self + MM_SAVE_SLOT));
            guest_call(ctx, K_CharVisual_Copy, self + MM_VISUAL, id + MM_IDENT_VISUAL);
            g_w32(ctx, self + MM_LOADER, menu_model_make_loader(ctx, self, 0));
            g_w32(ctx, self + MM_COLOR, MM_COLOR_DEFAULT);
        } else if (kind >= MM_KIND_IDENTITY_FIRST && kind <= MM_KIND_IDENTITY_LAST) {
            const u32 id = guest_call(ctx, K_GetIdentityObj, g_u32(ctx, self + MM_IDENTITY));
            guest_call(ctx, K_CharVisual_Copy, self + MM_VISUAL, id + MM_IDENT_VISUAL);
            g_w32(ctx, self + MM_LOADER, menu_model_make_loader(ctx, self, g_u32(ctx, self + MM_ARG)));
        } else if (kind == MM_KIND_STORY_CARD) {
            const u32 app = guest_call(ctx, K_TCFigureHumor_GetAppearanceForCard, g_u32(ctx, self + MM_CARD),
                                       g_u32(ctx, self + MM_ARG));
            guest_call(ctx, K_memmove, self + MM_VISUAL, app, 0x50);
            const u32 card = g_u32(ctx, self + MM_CARD), arg = g_u32(ctx, self + MM_ARG);
            const int own_character=enhance_ar_character_seat(ctx,arg);
            if (own_character>=0 ? own_character : guest_call(ctx, K_Card_IsStoryCharOwned, (u32)(s32)(s16)card, arg) != 0) {
                g_w32(ctx, self + MM_LOADER, menu_model_make_loader(ctx, self, g_u32(ctx, self + MM_ARG)));
            } else {
                const u32 v = guest_call(ctx, K_CharModel_ResolveVariant, g_u32(ctx, self + MM_CARD));
                guest_call(ctx, K_Global_Set6978, v);
                g_w32(ctx, self + MM_LOADER, menu_model_make_loader(ctx, self, g_u32(ctx, self + MM_ARG)));
                u32 t = guest_call(ctx, K_Heap_Alloc, 0x48);
                if (t != 0) t = guest_call(ctx, K_TCCPlayerTexCtrl_Ctor, t, g_u32(ctx, self + MM_LOADER), self);
                g_w32(ctx, self + MM_TEXCTRL, t);
                guest_call(ctx, K_Global_Set6978_18);
            }
        } else if (kind == MM_KIND_OTHER_PLAYER) {
            const u32 slot = g_u32(ctx, self + MM_IDENTITY);
            if ((s32)slot == g_s32(ctx, G_GAME_HUD_SEAT)) {
                const u32 id = guest_call(ctx, K_GetCurrentIdentity, 0xFFFF);
                guest_call(ctx, K_CharVisual_Copy, self + MM_VISUAL, id + MM_IDENT_VISUAL);
            } else if (g_s8(ctx, G_SC_OWNED_FLAGS + slot) != 0) {
                guest_call(ctx, K_CharVisual_Copy, self + MM_VISUAL, G_HUMOR_BATTLE_PLAYERS + slot * 0x43c + 0x390);
            } else {
                guest_call(ctx, K_CharVisual_Copy, self + MM_VISUAL, G_SYNC_RECORDS + slot * 0x48c + 0xc8);
            }
            g_w32(ctx, self + MM_LOADER, menu_model_make_loader(ctx, self, g_u32(ctx, self + MM_ARG)));
        }
        guest_call(ctx, K_TMenuCharModel_InitMotion, self);
        g_w32(ctx, self + MM_STATE, 2);
        return;
    }
    if (state == MM_STATE_WAIT_LOADER) {
        const u32 pend = g_u32(ctx, self + MM_PENDING_STATE);
        if (pend != 0) {
            menu_model_release(ctx, self);
            g_w32(ctx, self + MM_STATE, g_u32(ctx, self + MM_PENDING_STATE) - 1);
            g_w32(ctx, self + MM_PENDING_STATE, 0);
            return;
        }
        if (guest_call(ctx, K_Object_Check4a8Zero, g_u32(ctx, self + MM_LOADER)) != 0) {
            g_w32(ctx, self + MM_STATE, 3);
            g_w32(ctx, self + MM_IDLE_TIMER, 0);
        }
        return;
    }
    if (state == MM_STATE_IDLE) {
        if (g_s32(ctx, self + MM_PENDING_STATE) != 0) {
            menu_model_release(ctx, self);
            g_w32(ctx, self + MM_STATE, g_u32(ctx, self + MM_PENDING_STATE) - 1);
            g_w32(ctx, self + MM_PENDING_STATE, 0);
            return;
        }
        if (g_s32(ctx, self + MM_DARKEN) == 1) g_w32(ctx, self + MM_COLOR, g_u32(ctx, self + MM_COLOR) - MM_COLOR_DARKEN);
        g_w32(ctx, self + MM_IDLE_TIMER, g_u32(ctx, self + MM_IDLE_TIMER) + 1);
        const s32 t = g_s32(ctx, self + MM_IDLE_TIMER);
        if (t == MM_IDLE_VARIANT1_A || t == MM_IDLE_VARIANT1_B) guest_call(ctx, K_TMenuCharModel_PlayIdleVariant1, self);
        else if (t == MM_IDLE_VARIANT2) guest_call(ctx, K_TMenuCharModel_PlayIdleVariant2, self);
        if (g_s32(ctx, self + MM_IDLE_TIMER) == MM_IDLE_WRAP) {
            guest_call(ctx, K_TMenuCharModel_PlayIdleBase, self);
            g_w32(ctx, self + MM_IDLE_TIMER, 0);
        }
        ctx->gpr[3] = guest_call(ctx, K_TObjMotion_AdvanceMotion, self);
    }
}

/* TObject fields (named in readability round 3). */
enum {
    TOBJ_VTABLE = 0x18,   /* ptr the object's vtable */
};

/* TCCMenuSeqBase fields (named in readability round 3). */
enum {
    MENUSEQ_VSLOT_STATE_UPDATE = 0x18,   /* vtable slot called each update for the current state */
};

/* PSO3_TCCMenuSeqBase_Update(this) (original: 0x802AA7EC, 102 ins): per-frame update of a card-city
 * menu sequence.  A close request marks the object for deletion in states 1, 2, 0x11 and 0x12 (and
 * when flag +0x30 bit 0x10 is set).  Otherwise: a pending global close (r13-0x41A0 bit 0) requests
 * the close; flag 2 of +0x30 becomes flag 4; a set global (r13-0x596C) only raises control flag 8;
 * else the state-change counter (+0x48) is reset on a state change, the virtual update (vtable slot
 * +0x18) runs unless flag 0x20 is set, the player slot states are refreshed in card battles, flags
 * 2 / 4 are rotated, and with flag 0x20 the countdown +0x5C expires into SetState(this, +0x34); the
 * counters +0x44 / +0x40 / +0x48 are incremented. */
void port_TCCMenuSeqBase_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_TCCMenuSeqBase_IsCloseRequested, self) != 0) {
        const s32 st = g_s32(ctx, self + MS_STATE);
        if (st == 1 || st == 2 || st == 0x11 || st == 0x12) guest_call(ctx, K_UIObject_MarkForDelete, self);
        if (g_u32(ctx, self + MS_FLAGS) & MS_FLAG_DELETE) guest_call(ctx, K_UIObject_MarkForDelete, self);
        return;
    }
    if (g_u32(ctx, G_MENUSEQ_SHARED_FLAGS) & 1) {
        guest_call(ctx, K_TCCMenuSeqBase_RequestClose, self);
        return;
    }
    u32 f = g_u32(ctx, self + MS_FLAGS);
    if (f & MS_FLAG_CHANGED) {
        g_w32(ctx, self + MS_FLAGS, f | MS_FLAG_CHANGED_PREV);
        g_w32(ctx, self + MS_FLAGS, g_u32(ctx, self + MS_FLAGS) & ~(u32)MS_FLAG_CHANGED);
    }
    if (g_s32(ctx, G_QVM_G_FREEZE) != 0) {
        guest_call(ctx, K_TObjControl_SetFlag8, self);
        return;
    }
    if (guest_call(ctx, K_TCCMenuSeqBase_IsStateJustChanged, self) != 0) g_w32(ctx, self + MS_STATE_TIME, 0);
    if ((g_u32(ctx, self + MS_FLAGS) & MS_FLAG_COUNTDOWN) == 0) {
        const u32 fn = g_u32(ctx, g_u32(ctx, self + TOBJ_VTABLE) + MENUSEQ_VSLOT_STATE_UPDATE);
        ctx->gpr[12] = fn;
        guest_call(ctx, fn, self);
    }
    if (guest_call(ctx, K_Scene_IsCardBattle) != 0) guest_call(ctx, K_TCCMenuSeqBase_UpdatePlayerSlotStates, self);
    f = g_u32(ctx, self + MS_FLAGS);
    if (f & MS_FLAG_CHANGED) {
        g_w32(ctx, self + MS_FLAGS, f | MS_FLAG_CHANGED_PREV);
        g_w32(ctx, self + MS_FLAGS, g_u32(ctx, self + MS_FLAGS) & ~(u32)MS_FLAG_CHANGED);
    } else if (f & MS_FLAG_CHANGED_PREV) {
        g_w32(ctx, self + MS_FLAGS, f & ~(u32)MS_FLAG_CHANGED_PREV);
    }
    if (g_u32(ctx, self + MS_FLAGS) & MS_FLAG_COUNTDOWN) {
        const s32 cd = g_s32(ctx, self + MS_COUNTDOWN);
        g_w32(ctx, self + MS_COUNTDOWN, (u32)(cd - 1));
        if (cd <= 0) guest_call(ctx, K_TCCMenuSeqBase_SetState, self, g_u32(ctx, self + MS_NEXT_STATE));
    }
    g_w32(ctx, self + MS_COUNTER_44, g_u32(ctx, self + MS_COUNTER_44) + 1);
    g_w32(ctx, self + MS_COUNTER_40, g_u32(ctx, self + MS_COUNTER_40) + 1);
    g_w32(ctx, self + MS_STATE_TIME, g_u32(ctx, self + MS_STATE_TIME) + 1);
}
