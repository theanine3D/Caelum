/* rules.c - functions of the rules object: events, effect removal, small tests (see port.h for the rules of a port, layout.h for the offsets). */
#include "port.h"
#include "layout.h"
#include <string.h>
#include <stdio.h>

/* The rules object (server+0xDE0) is the first argument of all of these; +0x1C leads back to
 * the battle server. Game code 0x802431B0..0x80246084, as far as ported. */

/* ---- field offsets, key codes and addresses used below (one name per meaning, grouped by object) ---- */

/* two-chunk stream buffer (Buffer_ReadByte, Mem_CopyThunk2) */
enum {
    SBUF_CHUNK1     = 0x04,     /* -> chunk 1: the bytes below size1 */
    SBUF_CHUNK2     = 0x10,     /* -> chunk 2: the bytes from size1 on */
    SBUF_DST        = 0x18,     /* -> where a full chunk 2 is flushed to */
    SBUF_USED2      = 0x1C,     /* u32: bytes used in chunk 2 */
    SBUF_SIZE1      = 0x24,     /* u32: bytes already moved into chunk 1 */
    SBUF_ERROR      = 0x2C,     /* u32: set to 1 when a read goes past both chunks */
    SBUF_FLUSH_SIZE = 0x17FF,   /* chunk 2 is flushed when it holds this many bytes */
};
/* bit-level LFSR stream (Random_StepLfsr) and plain byte stream (Stream_ReadByteAdvance) */
enum {
    RNG_BITS_LEFT   = 8,        /* u8: bits left in the bit buffer */
    RNG_BIT_BUFFER  = 9,        /* u8: the byte being shifted out */
    STREAM_PTR      = 0xC,      /* -> next byte to read */
};
/* V2 cipher state: u32 counter at +0, u32 table[56] at +4 */
enum { V2_TABLE = 4, V2_LAST_INDEX = 0x37 /* 55: last table word */ };
/* V3 cipher state: table of 521 words at +4, write cursor, end pointer */
enum {
    V3_TABLE        = 4,
    V3_TABLE_END_INIT = 0x828,  /* initial end pointer: table + 0x824 */
    V3_CURSOR_RESET = 0x824,    /* the cursor is parked here after Init */
    V3_CURSOR       = 0x82C,    /* -> the next word to write */
    V3_END          = 0x830,    /* -> end of the table */
    V3_MIX_DISTANCE = 0x7A4,    /* bytes between the two XOR partners in Mix */
};
/* keyboard object: layout kind byte, 256-bit key bitmap; key codes as used by Kbd_IsKeyDown */
enum {
    KBD_LAYOUT_KIND = 1,        /* u8 */
    KBD_KEY_BITMAP  = 0x90,     /* u32[8]: bit per key */
    KBD_KEY_SHIFT_L = 0x54,
    KBD_KEY_SHIFT_R = 0x55,
    KBD_KEY_CTRL_L  = 0x56,
    KBD_KEY_ALT     = 0x57,
    KBD_KEY_CTRL_R  = 0x5B,
};
/* pad state record built by Kbd_PopQueuedChar / counted by Pad_UpdateHoldCounters */
enum {
    PADSTATE_HELD         = 0x00,   /* u32 buttons held (from the direct key table) */
    PADSTATE_PRESSED      = 0x08,   /* u32 buttons from the queued characters */
    PADSTATE_BUTTONS_COPY = 0x48,   /* u32: copy of HELD; the hold counters count against it */
    PADSTATE_PRESSED_COPY = 0x4C,   /* u32: copy of PRESSED */
};
#define KBD_PAD_KEYS        G_KBD_PAD_KEYS   /* u32[6]: keys of the direct pad mapping */
#define KBD_PAD_MASKS       G_KBD_PAD_MASKS   /* u32[6]: the pad button mask of each of those keys */
#define ENVSOUND_TABLE      G_ENVSOUND_TABLE   /* 40 entries of 0xA0 bytes */
enum { ENVSOUND_STRIDE = 0xA0, ENVSOUND_COUNT = 0x28, ENVSOUND_FIELD = 4, ENVSOUND_FX_SLOTS = 0x20 };
/* TObject: the base of the game's object tree (children form a ring through PREV / NEXT) */
enum {
    TOBJ_VTABLE     = 0x18,
    TOBJ_PARENT     = 0x10,
    TOBJ_CHILDREN   = 0x14,     /* -> first child */
    TOBJ_PREV       = 0x08,     /* previous sibling (the first child's PREV is the last one) */
    TOBJ_NEXT       = 0x0C,     /* next sibling, 0 at the end */
};
/* UI object / object list */
enum {
    UIOBJ_FLAGS         = 4,        /* u16 */
    UIOBJ_FLAG_0x10     = 0x10,
    OBJLIST_FLAGS       = 0x1C,     /* u32 */
    OBJLIST_F_RENDERING = 0x002,    /* set while the passes of ObjList_Draw run */
    OBJLIST_F_0x200     = 0x200,    /* set by TAdDrawLineTask_RenderAndClear during its first pass */
    OBJLIST_F_DRAWN     = 0x100,    /* set when ObjList_Draw is done; ObjList_Present consumes it */
};
/* quad-sprite object */
enum {
    QSPRITE_SIZE        = 0x2C,     /* bytes of one quad-sprite object */
    QSPRITE_SPRITES     = 0x1C,     /* -> sprite list (count * QSPRITE_SIZE) */
    QSPRITE_PTRS        = 0x20,     /* -> pointer list (count * 4) */
    QSPRITE_PARAMS      = 0x28,     /* -> the construction parameters */
    QSPRITE_PARAM_COUNT = 0xC,      /* in the parameters: number of sprites */
    QSPRITE_DESC_STRIDE = 0x28,     /* descriptor table entry */
    QSPRITE_DESC_TYPE   = 0x24,     /* in a descriptor: 0 Normal, 1 Scl, 2 Col, 3 SclCol, 4 SclColRot */
    QSPRITE_COUNT       = 0x6C,     /* 108 descriptors */
};
#define QSPRITE_BASE_VTABLE G_VT_TQUADSPRITEBASE
#define QSPRITE_DESC_TABLE  G_BB_TABLE
/* binary model */
enum {
    BINMODEL_FLAGS       = 0,
    BINMODEL_F_TEMP_BUF  = 0x002,
    BINMODEL_F_TEMP_0x100 = 0x100,
    BINMODEL_F_TEMP_0x200 = 0x200,
    BINMODEL_TEXKEYS     = 0x18,    /* u32[]: keys marked in the list when the temp buffer is released */
    BINMODEL_TEXKEY_COUNT = 0x418,
    BINMODEL_TEXTURES    = 0x430,   /* -> entries of 0x10 bytes: flags, ?, data, texture object */
    BINMODEL_MATERIALS   = 0x434,   /* -> entries of 8 bytes: ?, data */
    BINMODEL_TEXTURE_COUNT = 0x438,
    BINTEX_STRIDE = 0x10, BINTEX_FLAGS = 0, BINTEX_DATA = 8, BINTEX_OBJECT = 0xC,   /* texture entry */
    BINMODEL_MATERIAL_COUNT = 0x43C,
    HEAPOWNER_NO_FREE    = 0x424,   /* SysHeap_Free_Thunk3 frees nothing while this word is non-zero */
};
#define BINMODEL_TEMPBUF_A  G_BINMODEL_TEMPBUF_A
#define BINMODEL_TEMPBUF_B  G_BINMODEL_TEMPBUF_B
/* pads */
#define PAD_CONTROLLER_IDS  G_PAD_CONTROLLER_IDS   /* u32[4]: the peripheral index of each pad */
#define PAD_COMBO_PAD_IDS   G_PAD_COMBO_PAD_IDS   /* u32[4]: the pad channel ids for the combo recalibration */
#define PAD_RECAL_PAD_IDS   G_PAD_RECAL_PAD_IDS   /* u32[4]: the pad channel ids for the reset-button recalibration */
#define PAD_COMBO_A_COUNTERS G_PAD_COMBO_A_COUNTERS  /* u8[4]: frames the 0x40A combo has been held, per pad */
#define PAD_COMBO_B_COUNTERS G_PAD_COMBO_B_COUNTERS  /* u32[4]: frames the 0x608 combo has been held, per pad */
#define PAD_RECAL_PENDING   G_PAD_RECAL_PENDING   /* u8: a recalibration was requested */
#define PAD_RESET_PENDING   G_PAD_RESET_PENDING   /* u8: the reset button was seen pressed */
enum {
    PADREC_STRIDE        = 0x50,    /* one record of the pad table */
    PADREC_BUTTONS       = 0x20,    /* u32: buttons held */
    PADARR_CONNECTED     = 0x10,    /* pad array: 4 connected flags after the 4 slot pointers */
    PERIPH_STATE_PTR     = 0x30,    /* peripheral: -> status word, bit 0 = connected */
    NJ_PERI_STRIDE       = 0x34,
    PAD_COMBO_A_MASK     = 0x40A,
    PAD_COMBO_A_FRAMES   = 15,
    PAD_COMBO_B_MASK     = 0x608,
    PAD_COMBO_B_FRAMES   = 90,
};
#define U16_VALIDATORS      G_U16_VALIDATORS   /* 14 entries of 0x14 bytes; validator function at +0x10 */
enum { U16_VALIDATOR_STRIDE = 0x14, U16_VALIDATOR_FN = 0x10, U16_VALIDATOR_COUNT = 14 };
/* heap: heap+0 -> sentinel free block, heap+8 = alignment mask; free block = { next, size }, data at +8 */
enum { HEAP_FIRST_FREE = 0, HEAP_ALIGN_MASK = 8, BLOCK_NEXT = 0, BLOCK_SIZE = 4, BLOCK_DATA = 8 };
#define HEAP_DEFAULT        G_HEAP_DEFAULT   /* -> the default heap (r13-0x58B0) */
#define CURRENT_SCENE       G_CURRENT_SCENE
#define CURRENT_SUB_SCENE   G_CURRENT_SUB_SCENE   /* r13-0x539C */
/* REL file header (RelFile_ApplyRelocations) */
enum { REL_BASE = 0x1C, REL_RELOC_OFFSET = 0x20, REL_ENTRY = 0x24 };
/* file cache entry (linked through TOBJ_NEXT) */
enum { FCACHE_DATA = 0x1C, FCACHE_OWNER = 0x24 };
#define FILE_CACHE_HEAD     G_FILE_CACHE_HEAD   /* G_REL_FILE_LIST + 0x14 */

/* (pose): three bytes x, y, direction = 0 */
void port_Pose_Clear(CPUState* ctx) {
    g_w8(ctx, ctx->gpr[3], 0); g_w8(ctx, ctx->gpr[3] + 1, 0); g_w8(ctx, ctx->gpr[3] + 2, 0);
}

void port_Rules_TestByte38(CPUState* ctx) { ctx->gpr[3] = g_s8(ctx, ctx->gpr[3] + 0x38) != 0; }

/* battle / hit packet (kind 06) fields (same names as damage.c) */
enum {
    PKT_ATTACKER = 0x08, PKT_TARGET = 0x0A, PKT_AMOUNT = 0x0C, PKT_KIND = 0x10, PKT_EFFECT = 0x11,
    PKT09_ACTION = 0x0C,    /* kind 09: the empty action record */
};

/* (packet): header of a kind-09 battle packet (0x1C words) with an empty action record at +0xC */
void port_BattlePkt_Init09(CPUState* ctx) {
    const u32 packet = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_GetGlobalByte6CCC, packet);
    guest_call(ctx, PSO3_ActionCtx_PrepareExec, packet + PKT09_ACTION);
    g_w8(ctx, packet + 4, 9);
    g_w8(ctx, packet + 1, 0x1C);
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = packet;
}

/* PSO3_Card_SortStatusSlotsByRank(rules, card) (original: 0x8024326C).
 * The original collects the used slots, bubble-sorts their priority bytes - and then overwrites
 * every one of them with its position among the used slots. Only that last step survives, so
 * this is all it does: the n-th used status slot gets priority n (0, 1, 2, ...). */
void port_Card_RenumberStatusSlots(CPUState* ctx) {
    const u32 card = ctx->gpr[4];
    u32 n = 0;
    for (u32 i = 0; i < 9; i++) {
        u32 slot = card + CARD_STATUS + i * 0x10;
        if (g_s8(ctx, slot + SLOT_OPCODE) != 0) g_w8(ctx, slot + SLOT_PRIORITY, n++);
    }
}

/* PSO3_Card_GetBoardPose(rules, out pose, card, -, attacker or 0) (original: 0x80243364).
 * pose = the card's position (4 bytes copied; byte 2 is the direction). With an attacker that
 * has declared a direction: standing on the same square the card takes the attacker's
 * direction, otherwise the opposite one - it turns to face the attack. */
void port_Card_GetBoardPose(CPUState* ctx) {
    const u32 out = ctx->gpr[4], card = ctx->gpr[5], attacker = ctx->gpr[7];
    port_frame_enter(ctx, 0x10);
    if (card) {
        s32 same = attacker && g_s8(ctx, attacker + CARD_ATTACK_DIRECTION) >= 0
                   && g_s8(ctx, attacker + CARD_POS_X) == g_s8(ctx, card + CARD_POS_X)
                   && g_s8(ctx, attacker + CARD_POS_Y) == g_s8(ctx, card + CARD_POS_Y);
        guest_call(ctx, PSO3_Copy4Bytes, out, card + CARD_POS_X);
        if (attacker && g_s8(ctx, attacker + CARD_ATTACK_DIRECTION) >= 0) {
            s32 d = g_s8(ctx, attacker + CARD_ATTACK_DIRECTION);
            if (same) g_w8(ctx, out + 2, (u32)d);
            else g_w8(ctx, out + 2, d == 0 ? 2 : d == 1 ? 3 : d == 2 ? 0 : d == 3 ? 1 : 2);
        }
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Card_IsStatusBlocked(rules, ability slot, card, instance a, instance b) (original:
 * 0x8024346C) -> 1 when the ability's effect may not land on the card:
 *   - the card is destroyed (flags 1 or 2);
 *   - it has guard bit 0x10 and is neither of the two given instances;
 *   - effect 0x1C on a Story Character;
 *   - one of the effects 5, 6, 0xA, 0xB, 0x14, 0x18, 0x1C, 0x2E when the card holds status 0x5A
 *     or the condition context says so (PSO3_Object_ProcessGetId). */
void port_Card_IsStatusBlocked(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], ability = ctx->gpr[4], card = ctx->gpr[5], inst_a = ctx->gpr[6], inst_b = ctx->gpr[7];
    port_frame_enter(ctx, 0x20);
#define RETURN(v) do { port_frame_leave(ctx, 0x20); ctx->gpr[3] = (v); return; } while (0)
    if (!ability || !card) RETURN(0);
    if (g_u32(ctx, card + CARD_FLAGS) & 3) RETURN(1);
    if (guest_call(ctx, PSO3_BitSet_Test, card + CARD_GUARD_BITS, 0x10)
        && (int16_t)inst_a != (int16_t)guest_call(ctx, PSO3_Card_GetInstanceId, card)
        && (int16_t)inst_b != (int16_t)guest_call(ctx, PSO3_Card_GetInstanceId, card))
        RETURN(1);
    if (g_s8(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, card) + RECORD_TYPE) == 0
        || g_u8(ctx, guest_call(ctx, PSO3_Card_GetDefRecord, card) + RECORD_TYPE) == 1) {
        if (g_u8(ctx, ability + ABILITY_EFFECT) == EFFECT_BLOCKED_ON_SC) RETURN(1);
    }
    switch (g_u8(ctx, ability + ABILITY_EFFECT)) {
    case 0x05: case 0x06: case 0x0A: case 0x0B: case 0x14: case 0x18: case 0x1C: case 0x2E:
        if (guest_call(ctx, PSO3_Card_FindStatusSlotEx, rules, card, 0x5A, 0xFFFFFFFFu, 0xFFFFFFFFu)) RETURN(1);
        if (guest_call(ctx, PSO3_Object_ProcessGetId, g_u32(ctx, g_u32(ctx, rules + RULES_SERVER) + SERVER_COND_CTX),
                       guest_call(ctx, PSO3_Card_GetInstanceId, card)))
            RETURN(1);
        break;
    default:
        break;
    }
    RETURN(0);
#undef RETURN
}

/* PSO3_Battle_ResolveCardRefOrReport(rules, card handle, report code) (original: 0x802436D4)
 * -> the handle if it still stands for a card, else -1 - after telling the clients (hit packet
 * kind 4 / effect 0x7E with the code) unless the code is 0. */
void port_Battle_ResolveCardRefOrReport(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], handle = ctx->gpr[4], code = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x30);
    const u32 packet = f + 8;
    u32 r = handle;
    if (!guest_call(ctx, PSO3_Card_ResolveEffectiveCardId_Thunk, g_u32(ctx, rules + RULES_SERVER), handle, code)) {
        if (code) {
            guest_call(ctx, PSO3_BattlePkt_InitKind06, packet);
            guest_call(ctx, PSO3_CardSlotRef_Clear, packet + 8);
            g_w8(ctx, packet + PKT_KIND, 4);
            g_w16(ctx, packet + PKT_ATTACKER, 0xFFFF);
            g_w16(ctx, packet + PKT_TARGET, 0xFFFF);
            g_w8(ctx, packet + PKT_AMOUNT, code);
            g_w8(ctx, packet + PKT_EFFECT, 0x7E);
            guest_call(ctx, PSO3_BattlePkt_SwapAndDecodeBody, packet);
            guest_call(ctx, PSO3_Battle_SendEventPacket, g_u32(ctx, rules + RULES_SERVER), packet);
        }
        r = 0xFFFFFFFFu;
    }
    port_frame_leave(ctx, 0x30);
    ctx->gpr[3] = r;
}

/* PSO3_Range_ResolveRangeId(rules, card or 0, range id, attacker or 0) (original: 0x8024376C):
 * the range id as given when there is no attacker with a declared direction, else what the
 * condition context makes of it for this card (PSO3_Card_ResolveRangeSource). */
void port_Range_ResolveRangeId(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], card = ctx->gpr[4], range = ctx->gpr[5], attacker = ctx->gpr[6];
    port_frame_enter(ctx, 0x10);
    u32 r = range;
    if (attacker && g_s8(ctx, attacker + CARD_ATTACK_DIRECTION) >= 0) {
        s32 inst = card ? (int16_t)guest_call(ctx, PSO3_Card_GetInstanceId, card) : -1;
        r = guest_call(ctx, PSO3_Card_ResolveRangeSource, g_u32(ctx, g_u32(ctx, rules + RULES_SERVER) + SERVER_COND_CTX),
                       (u32)inst, range, 0);
    }
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r;
}

/* (rules, source, card) (original: 0x802437E8) -> 1 if anything was removed: every status on
 * the card that came from `source` is removed (last slot first) */
void port_Card_RemoveEffectsFromSource(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], source = ctx->gpr[4], card = ctx->gpr[5];
    port_frame_enter(ctx, 0x20);
    u32 any = 0;
    for (s32 i = 8; i >= 0; i--) {
        u32 slot = card + CARD_STATUS + (u32)i * 0x10;
        if (g_s8(ctx, slot + SLOT_OPCODE) == 0 || g_s16(ctx, slot + SLOT_SOURCE) != (int16_t)source) continue;
        if (guest_call(ctx, PSO3_CardAbility_RemoveEffect, rules, slot, card)) any = 1;
    }
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = any;
}

/* (rules, source) (original: 0x8024386C, misnamed PSO3_Session_GetStoryCharacterRecord) -> 1 if
 * anything was removed: the same for every card of every player */
void port_Battle_RemoveEffectsFromSource(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], source = ctx->gpr[4];
    port_frame_enter(ctx, 0x20);
    u32 any = 0;
    for (u32 player = 0; player < 4; player++) {
        u32 session = guest_call(ctx, PSO3_Ctx_GetPlayerSession, g_u32(ctx, rules + RULES_SERVER), player);
        if (!session) continue;
        u32 c = guest_call(ctx, PSO3_Session_GetStoryCharacter, session);
        if (c && guest_call(ctx, PSO3_Card_RemoveEffectsFromSource, rules, source, c)) any = 1;
        for (u32 n = 0; n < 8; n++) {
            c = guest_call(ctx, PSO3_Session_GetCardAt, session, n);
            if (c && guest_call(ctx, PSO3_Card_RemoveEffectsFromSource, rules, source, c)) any = 1;
        }
    }
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = any;
}

/* (rules, card or 0, killer handle) (original: 0x80244110): a card at 0 HP is destroyed */
void port_Card_CheckDestroyed(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], card = ctx->gpr[4], killer_handle = ctx->gpr[5];
    port_frame_enter(ctx, 0x10);
    if (card) {
        u32 killer = guest_call(ctx, PSO3_Ctx_GetCardByHandle, g_u32(ctx, rules + RULES_SERVER), killer_handle);
        if ((s32)guest_call(ctx, PSO3_Card_GetHP, card) <= 0) guest_call(ctx, PSO3_Card_OnDestroyed, card, killer);
    }
    port_frame_leave(ctx, 0x10);
}

/* (rules, card, source handle) (original: 0x8024416C): tells the clients "effect 0x7E" on the
 * card (hit packet kind 4) */
void port_Battle_SendCardEvent7E(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], card = ctx->gpr[4], handle = ctx->gpr[5];
    const u32 f = port_frame_enter(ctx, 0x30);
    const u32 packet = f + 8;
    guest_call(ctx, PSO3_BattlePkt_InitKind06, packet);
    guest_call(ctx, PSO3_CardSlotRef_Clear, packet + 8);
    g_w8(ctx, packet + PKT_KIND, 4);
    g_w16(ctx, packet + PKT_ATTACKER, guest_call(ctx, PSO3_Battle_ResolveCardRefOrReport, rules, handle, 0x13));
    g_w16(ctx, packet + PKT_TARGET, guest_call(ctx, PSO3_Card_GetInstanceId, card));
    g_w8(ctx, packet + PKT_AMOUNT, 0);
    g_w8(ctx, packet + PKT_EFFECT, 0x7E);
    guest_call(ctx, PSO3_BattlePkt_SwapAndDecodeBody, packet);
    guest_call(ctx, PSO3_Battle_SendEventPacket, g_u32(ctx, rules + RULES_SERVER), packet);
    port_frame_leave(ctx, 0x30);
}

static int has_status_48(CPUState* ctx, u32 rules, u32 c) {
    for (u32 i = 0; i < 9; i++) {
        u32 slot = c + CARD_STATUS + i * 0x10;
        if (!guest_call(ctx, PSO3_StatusSlot_IsSourceSuppressed, rules, slot, guest_call(ctx, PSO3_Card_GetInstanceId, c))
            && g_u8(ctx, slot + SLOT_OPCODE) == ST_DICE_PLUS_ONE)
            return 1;
    }
    return 0;
}

/* PSO3_Player_HasDicePlusOneEffect(rules, player) (original: 0x80244200) -> 1 when the player's
 * Story Character or one of its set cards holds an unsuppressed status 0x48 */
void port_Player_HasStatus48(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], player = ctx->gpr[4];
    port_frame_enter(ctx, 0x30);
    u32 r = 0;
    u32 session = guest_call(ctx, PSO3_Ctx_GetPlayerSession, g_u32(ctx, rules + RULES_SERVER), (u32)(int16_t)player);
    if (session) {
        u32 c = guest_call(ctx, PSO3_Session_GetStoryCharacter, session);
        if (c && has_status_48(ctx, rules, c)) r = 1;
        for (u32 n = 0; !r && n < 8; n++) {
            c = guest_call(ctx, PSO3_Session_GetCardAt, session, n);
            if (c && has_status_48(ctx, rules, c)) r = 1;
        }
    }
    port_frame_leave(ctx, 0x30);
    ctx->gpr[3] = r;
}

/* (rules, card) (original: 0x80244E64) -> 1 when the card is destroyed, or at 0 HP and not
 * protected from destruction */
void port_Card_ShouldBeDestroyed(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], card = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    u32 r;
    if (g_u32(ctx, card + CARD_FLAGS) & 3) r = 1;
    else if ((s32)guest_call(ctx, PSO3_Card_GetHP, card) > 0) r = 0;
    else
        r = !guest_call(ctx, PSO3_Card_IsProtectedFromDestruction, g_u32(ctx, g_u32(ctx, rules + RULES_SERVER) + SERVER_COND_CTX),
                        guest_call(ctx, PSO3_Card_GetInstanceId, card));
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r;
}

/* (rules, status slot) (original: 0x8024506C, misnamed ..._Thunk2) -> 1 when the ability that
 * made the status (ability slot+5 of the source card slot+6) has trigger 0x20 or 0x21 */
void port_StatusSlot_IsFromTrigger2021(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], slot = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    u32 r = 0;
    u32 rec = guest_call(ctx, PSO3_Card_GetRecordByIdResolved, g_u32(ctx, rules + RULES_SERVER), (u32)g_s16(ctx, slot + SLOT_SOURCE));
    if (rec) {
        s32 trigger = g_s8(ctx, rec + RECORD_ABILITIES + ABILITY_TRIGGER + (u32)(g_s8(ctx, slot + SLOT_ABILITY_INDEX) * 0x20));
        r = trigger == 0x20 || trigger == 0x21;
    }
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = r;
}

/* PSO3_CardAbility_NotifyEvent(rules, action record, event, card, argument) (original:
 * 0x80245F68): each of the card's nine status slots gets the event (PSO3_CardAbility_ApplySlotEffect) */
void port_CardAbility_NotifyEvent(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], action = ctx->gpr[4], event = ctx->gpr[5], card = ctx->gpr[6], arg = ctx->gpr[7];
    port_frame_enter(ctx, 0x30);
    for (u32 i = 0; i < 9; i++)
        guest_call(ctx, PSO3_CardAbility_ApplySlotEffect, rules, event, card + CARD_STATUS + i * 0x10, i, action, card, arg, 0);
    port_frame_leave(ctx, 0x30);
    ctx->gpr[3] = 1;
}

/* PSO3_CardAbility_BroadcastEvent(rules, event, card a, card b, argument, action record or 0)
 * (original: 0x80245FE4): builds the action record the status effects will see - for a == b from
 * that card alone (then replaced by the given record, if any), else from the pair - and sends
 * the event to card b's status slots. */
void port_CardAbility_BroadcastEvent(CPUState* ctx) {
    const u32 rules = ctx->gpr[3], event = ctx->gpr[4], a = ctx->gpr[5], b = ctx->gpr[6], arg = ctx->gpr[7], given = ctx->gpr[8];
    const u32 f = port_frame_enter(ctx, 0x90);
    const u32 action = f + 8;
    guest_call(ctx, PSO3_ActionCtx_PrepareExec, action);
    if (a == b) {
        guest_call(ctx, PSO3_ActionCtx_BuildRemapped, rules, a, action);
        if (given) guest_call(ctx, PSO3_ActionCtx_Copy, action, given);
    } else {
        guest_call(ctx, PSO3_ActionCtx_BuildRemappedPair, rules, a, b, action);
    }
    u32 r = guest_call(ctx, PSO3_CardAbility_NotifyEvent, rules, action, event, b, arg);
    port_frame_leave(ctx, 0x90);
    ctx->gpr[3] = r;
}

/* TCardRuler phase-timer record (PhaseTimerReset) */
enum {
    CARDRULER_RECORD_SIZE = 0x80,   /* bytes zeroed first */
    CARDRULER_WORD_4      = 0x04,   /* u32, -1 = none */
    CARDRULER_WORD_8      = 0x08,   /* u32, -1 = none */
    CARDRULER_HALF_C      = 0x0C,   /* s16 */
    CARDRULER_HALF_E      = 0x0E,   /* s16 */
    CARDRULER_HALF_10     = 0x10,   /* s16 */
    CARDRULER_TIMERS      = 0x12,   /* s16[8]: one per phase timer */
    CARDRULER_SLOTS       = 0x22,   /* s16[36]: per card slot */
    CARDRULER_WORD_70     = 0x70,   /* u32, -1 = none */
    CARDRULER_WORD_74     = 0x74,   /* u32, -1 = none */
};

/* PSO3_TCardRuler_PhaseTimerReset(self) (original: 0x801EFDB4): reset the card ruler's phase
 * timers and per-slot state.  Zeroes 0x80 bytes, then sets -1 to: u32 +4/+8/+0x70/+0x74, s16
 * +0xC/+0xE/+0x10, the 8 s16s +0x12..+0x20 (one per timer), and the 36 s16s +0x22..+0x6A
 * (per-card-slot values). */
void port_TCardRuler_PhaseTimerReset(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    /* wipe the whole record, then mark every field "none" (-1) */
    memset(g_ptr(ctx, self), 0, CARDRULER_RECORD_SIZE);
    g_w32(ctx, self + CARDRULER_WORD_4, 0xFFFFFFFF);
    g_w32(ctx, self + CARDRULER_WORD_8, 0xFFFFFFFF);
    g_w16(ctx, self + CARDRULER_HALF_10, 0xFFFF);
    g_w16(ctx, self + CARDRULER_HALF_E, 0xFFFF);
    g_w16(ctx, self + CARDRULER_HALF_C, 0xFFFF);
    g_w32(ctx, self + CARDRULER_WORD_70, 0xFFFFFFFF);
    g_w32(ctx, self + CARDRULER_WORD_74, 0xFFFFFFFF);
    /* the 8 per-timer s16s */
    for (u32 i = 0; i < 8; i++)
        g_w16(ctx, self + CARDRULER_TIMERS + i * 2, 0xFFFF);
    /* the 36 per-card-slot s16s */
    for (u32 i = 0; i < 36; i++)
        g_w16(ctx, self + CARDRULER_SLOTS + i * 2, 0xFFFF);
}

/* PSO3_Buffer_ReadByte(buffer, offset) (original: 0x80316990): read one byte from a two-chunk
 * stream buffer.  If offset < size1 (+0x24) read from chunk1 (+4); else if offset-size1 < size2
 * (+0x1C) read from chunk2 (+0x10); else set the error flag (+0x2C = 1) and return 0. */
void port_Buffer_ReadByte(CPUState* ctx) {
    const u32 buf = ctx->gpr[3], offset = ctx->gpr[4];
    const u32 size1 = g_u32(ctx, buf + SBUF_SIZE1);
    if (offset < size1) {
        ctx->gpr[3] = g_u8(ctx, g_u32(ctx, buf + SBUF_CHUNK1) + offset);
        return;
    }
    const u32 rel = offset - size1;
    const u32 size2 = g_u32(ctx, buf + SBUF_USED2);
    if (rel < size2) {
        ctx->gpr[3] = g_u8(ctx, g_u32(ctx, buf + SBUF_CHUNK2) + rel);
        return;
    }
    g_w32(ctx, buf + SBUF_ERROR, 1);
    ctx->gpr[3] = 0;
}

/* PSO3_Random_StepLfsr(self) (original: 0x80316AFC): return the next pseudo-random bit from a
 * bit-level LFSR stream.  The state object has a bit counter at +8 and a bit buffer at +9.
 * When the counter reaches 0 a fresh byte is read from the stream (+8 = 8).  Returns bit 0 of
 * the buffer and shifts it right by 1. */
void port_Random_StepLfsr(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    /* consume one bit; refill the bit buffer from the stream when it ran dry */
    u32 counter = g_u8(ctx, self + RNG_BITS_LEFT);
    counter = (counter - 1) & 0xFF;
    g_w8(ctx, self + RNG_BITS_LEFT, counter);
    if (counter == 0) {
        const u32 b = guest_call(ctx, PSO3_Stream_ReadByteAdvance, self);
        g_w8(ctx, self + RNG_BIT_BUFFER, b);
        g_w8(ctx, self + RNG_BITS_LEFT, 8);
    }
    const u32 bits = g_u8(ctx, self + RNG_BIT_BUFFER);
    ctx->gpr[3] = bits & 1;
    g_w8(ctx, self + RNG_BIT_BUFFER, (bits >> 1) & 0xFF);
}

/* PSO3_Mem_CopyThunk2(buffer) (original: 0x803169D4): reserve the next byte in a two-chunk
 * stream buffer.  If the used size (+0x1C) has reached 0x17FF, flush chunk2 to chunk1+size1
 * and reset.  Returns a pointer to the reserved byte (chunk2 + old used size) and increments
 * the used size. */
void port_Mem_CopyThunk2(CPUState* ctx) {
    const u32 buf = ctx->gpr[3];
    u32 used = g_u32(ctx, buf + SBUF_USED2);
    if (used >= SBUF_FLUSH_SIZE) {
        g_w32(ctx, buf + SBUF_USED2, 0);
        const u32 dst = g_u32(ctx, buf + SBUF_DST) + g_u32(ctx, buf + SBUF_SIZE1);
        guest_call(ctx, PSO3_memcpy, dst, g_u32(ctx, buf + SBUF_CHUNK2), SBUF_FLUSH_SIZE);
        g_w32(ctx, buf + SBUF_SIZE1, g_u32(ctx, buf + SBUF_SIZE1) + SBUF_FLUSH_SIZE);
        used = 0;
    }
    g_w32(ctx, buf + SBUF_USED2, used + 1);
    ctx->gpr[3] = g_u32(ctx, buf + SBUF_CHUNK2) + used;
}

/* PSO3_V2Crypt_Crypt(state, data, length) (original: 0x8002A6D4): XOR-encrypt a buffer in
 * 32-bit words with the V2 stream cipher.  The word count is (length + 3) / 4.  Each word is
 * XORed with the next key from V2Crypt_Next. */
void port_V2Crypt_Crypt(CPUState* ctx) {
    const u32 state = ctx->gpr[3], data = ctx->gpr[4];
    const u32 words = ((s32)ctx->gpr[5] + 3) / 4;
    for (u32 i = 0; i < words; i++) {
        const u32 key = guest_call(ctx, PSO3_V2Crypt_Next, state);
        g_w32(ctx, data + i * 4, g_u32(ctx, data + i * 4) ^ key);
    }
}

/* PSO3_V2Crypt_Mix(state) (original: 0x8002A794): mix the 56-word V2 cipher state.  First
 * loop: table[1..24] -= table[0x21..0x38] (24 words).  Second loop: table[25..55] -= table[1..31]
 * (31 words).  The state layout is u32 counter at +0, u32 table[56] at +4. */
void port_V2Crypt_Mix(CPUState* ctx) {
    const u32 state = ctx->gpr[3];
    for (u32 i = 0; i < 24; i++)
        g_w32(ctx, state + V2_TABLE + (i + 1) * 4, g_u32(ctx, state + V2_TABLE + (i + 1) * 4) - g_u32(ctx, state + V2_TABLE + (i + 0x20) * 4));
    for (u32 i = 0; i < 31; i++)
        g_w32(ctx, state + V2_TABLE + (i + 25) * 4, g_u32(ctx, state + V2_TABLE + (i + 25) * 4) - g_u32(ctx, state + V2_TABLE + (i + 1) * 4));
}

/* PSO3_V2Crypt_Next(state) (original: 0x8002A73C): advance the V2 cipher and return the next
 * key word.  The counter at +0 increments; past 0x37 (55) the state is mixed and the counter
 * resets to 1.  Returns table[counter] (the word at +counter*4+4). */
void port_V2Crypt_Next(CPUState* ctx) {
    const u32 state = ctx->gpr[3];
    /* step the counter; after the last table word (55) mix the table and start over at word 1 */
    u32 counter = g_u32(ctx, state) + 1;
    g_w32(ctx, state, counter);
    if (counter > V2_LAST_INDEX) {
        guest_call(ctx, PSO3_V2Crypt_Mix, state);
        counter = 1;
        g_w32(ctx, state, counter);
    }
    ctx->gpr[3] = g_u32(ctx, state + counter * 4 + V2_TABLE);
}

/* PSO3_Stream_ReadByteAdvance(self) (original: 0x80316AE8): read one byte from a stream at its
 * current pointer (+0xC) and advance the pointer.  Returns the byte. */
void port_Stream_ReadByteAdvance(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 ptr = g_u32(ctx, self + STREAM_PTR);
    g_w32(ctx, self + STREAM_PTR, ptr + 1);
    ctx->gpr[3] = g_u8(ctx, ptr);
}

/* PSO3_Gx_ComputeOffset2(a, b, c) (original: 0x80197310): compute a GX offset from three
 * bitfield operands.  Returns ((a << 2) & 0x3E0) + (a & 7) + ((((b >> 2) & 0x3F) * c) << 2) +
 * ((b << 3) & 0x18).  (PPC rlwinm masks: a: SH 2 MB 22 ME 26 = 0x3E0; b: SH 3 MB 27 ME 28 = 0x18;
 * b >> 2: rotl 30, MB 26 ME 31 = 0x3F.) */
void port_Gx_ComputeOffset2(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5];
    /* split the operands into the bitfields named in the doc comment */
    const u32 hi = (b >> 2) & 0x3F;
    const u32 mid = (a << 2) & 0x3E0;
    const u32 lo = a & 7;
    const u32 adj = (b << 3) & 0x18;
    /* the original is a leaf that clobbers r0 / r4 / r5 / r6; callers spill them, so keep them
     * exact: r0 = (b << 3) & 0x18, r5 = hi * c, r4 = r5 << 2, r6 = (a << 2) & 0x3E0 */
    ctx->gpr[6] = mid;
    ctx->gpr[5] = hi * c;
    ctx->gpr[0] = adj;
    ctx->gpr[4] = ctx->gpr[5] << 2;
    ctx->gpr[3] = mid + lo + ctx->gpr[4] + adj;
}

/* PSO3_TV3Crypt_V3Crypt_Mix(state) (original: 0x801D959C): mix the V3 network cipher state.
 * Two-pass XOR over the table at state+4: first pass XORs table[i] with table[i + 0x7A4/4]
 * from the table start to the end pointer (+0x830); second pass XORs the remaining words with
 * the table head.  The end pointer at +0x830 marks the table end. */
void port_TV3Crypt_V3Crypt_Mix(CPUState* ctx) {
    const u32 state = ctx->gpr[3];
    const u32 table = state + V3_TABLE;
    const u32 end = g_u32(ctx, state + V3_END);
    u32 out = table;
    u32 inp = table + V3_MIX_DISTANCE;
    g_w32(ctx, state + V3_CURSOR, table);
    while (inp != end) {
        g_w32(ctx, out, g_u32(ctx, out) ^ g_u32(ctx, inp));
        out += 4;
        inp += 4;
    }
    u32 head = table;
    while (out != end) {
        g_w32(ctx, out, g_u32(ctx, out) ^ g_u32(ctx, head));
        out += 4;
        head += 4;
    }
}

/* TV3Crypt fields (named in readability round 3). */
enum {
    V3_WORD15 = 0x40,   /* u32 table word w[15] (V3_TABLE + 15*4) */
};

/* PSO3_TV3Crypt_V3Crypt_Init(state, seed) (original: 0x801D9600): initialise the V3 network
 * cipher state (table of 521 words at state+4, write cursor at +0x82C, end pointer at +0x830).
 * 1. 17 seed words: per word 32 LCG steps, seed = seed * 0x5D588B65 + 1, the word shifts right
 *    one bit and takes bit 31 of the updated seed as its new top bit (rlwimi r7,r4,0,0,0).
 * 2. w[16] = (w[16] << 23) ^ (w[0] >> 9) ^ w[15].
 * 3. w[k] = w[k-1] ^ ((w[k-17] << 23) ^ (w[k-16] >> 9)) up to the end pointer.
 * 4. the virtual Mix (vt+8) three times, then the cursor is reset to state+0x824. */
void port_TV3Crypt_V3Crypt_Init(CPUState* ctx) {
    const u32 state = ctx->gpr[3];
    u32 seed = ctx->gpr[4];
    const u32 mult = 0x5D588B65u;
    u32 bits = 0;
    g_w32(ctx, state + V3_END, state + V3_TABLE_END_INIT);
    g_w32(ctx, state + V3_CURSOR, state + V3_TABLE);
    for (u32 w = 0; w <= 16; w++) {                  /* ble: r8 = 1..17 -> 17 words */
        for (u32 b = 0; b < 32; b++) {
            seed = seed * mult;
            bits >>= 1;
            seed += 1;
            bits = (bits & 0x7FFFFFFFu) | (seed & 0x80000000u);
        }
        const u32 pos = g_u32(ctx, state + V3_CURSOR);
        g_w32(ctx, state + V3_CURSOR, pos + 4);
        g_w32(ctx, pos, bits);
    }
    /* w[16] = (w[16] << 23) ^ (w[0] >> 9) ^ w[15] */
    u32 prev;                                        /* r9: pointer to w[k-1] */
    {
        prev = g_u32(ctx, state + V3_CURSOR) - 4;        /* w[16] */
        g_w32(ctx, state + V3_CURSOR, prev);
        const u32 w0 = g_u32(ctx, state + V3_TABLE);
        const u32 w15 = g_u32(ctx, state + V3_WORD15);
        g_w32(ctx, prev, w15 ^ ((g_u32(ctx, prev) << 23) ^ (w0 >> 9)));
        g_w32(ctx, state + V3_CURSOR, prev + 4);
    }
    /* expand the table */
    {
        u32 r7 = state + 4, r8 = state + 8;
        while (g_u32(ctx, state + V3_CURSOR) != g_u32(ctx, state + V3_END)) {
            const u32 out = g_u32(ctx, state + V3_CURSOR);
            const u32 val = g_u32(ctx, prev) ^ ((g_u32(ctx, r7) << 23) ^ (g_u32(ctx, r8) >> 9));
            r7 += 4; r8 += 4; prev += 4;
            g_w32(ctx, state + V3_CURSOR, out + 4);
            g_w32(ctx, out, val);
        }
    }
    /* three virtual Mix calls (vt+8) */
    {
        const u32 vt = g_u32(ctx, state);
        const u32 fn = g_u32(ctx, vt + 8);
        guest_call(ctx, fn, state);
        guest_call(ctx, fn, state);
        guest_call(ctx, fn, state);
    }
    g_w32(ctx, state + V3_CURSOR, state + V3_CURSOR_RESET);
}

/* PSO3_Kbd_IsCtrlHeld(self) (original: 0x8008CEB8): is the Ctrl key held on this keyboard?
 * Checks key 0x56 (left Ctrl) first; then the keyboard layout kind (0 = none, 2/3/4 = layouts
 * without Ctrl); otherwise checks key 0x5B (right Ctrl). */
void port_Kbd_IsCtrlHeld(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, PSO3_Kbd_IsKeyDown, self, KBD_KEY_CTRL_L)) { ctx->gpr[3] = 1; return; }
    const u32 layout = guest_call(ctx, PSO3_Kbd_GetLayoutKind, G_KBD_STATE) & 0xFF;
    if (layout == 0 || layout == 2 || layout == 3 || layout == 4) { ctx->gpr[3] = 0; return; }
    ctx->gpr[3] = guest_call(ctx, PSO3_Kbd_IsKeyDown, self, KBD_KEY_CTRL_R) != 0;
}

/* PSO3_Pad_UpdateHoldCounter(self, counter_ptr, mask, buttons) (original: 0x800CA3C8): update
 * one hold-duration counter.  If the button (mask) is held in `buttons`, the s16 counter at
 * `counter_ptr` increments (saturating at 0x7FFF via extsh); otherwise it resets to 0. */
void port_Pad_UpdateHoldCounter(CPUState* ctx) {
    const u32 ptr = ctx->gpr[4], mask = ctx->gpr[5], buttons = ctx->gpr[6];
    const s16 old = (s16)g_u16(ctx, ptr);
    const u32 held = buttons & mask;
    const s16 next = held ? (s16)(old + 1) : 0;
    g_w16(ctx, ptr, (u32)(u16)next);
}

/* PSO3_Pad_UpdateHoldCounters(self) (original: 0x800CA3EC): update all 14 hold-duration
 * counters for one pad state.  Buttons at self+0x48, counters at +0x2C..+0x46 (s16 each). */
void port_Pad_UpdateHoldCounters(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 buttons = g_u32(ctx, self + PADSTATE_BUTTONS_COPY);
    static const struct { u32 off; u32 mask; } tbl[14] = {
        {0x2C, 0x10}, {0x2E, 0x20}, {0x30, 0x40}, {0x32, 0x80},
        {0x34, 0x100000}, {0x36, 0x200000}, {0x38, 0x400000}, {0x3A, 0x800000},
        {0x3C, 0x4000000}, {0x3E, 0x8000000}, {0x40, 0x10000000}, {0x42, 0x20000000},
        {0x44, 0x20000}, {0x46, 0x10000},
    };
    for (int i = 0; i < 14; i++) {
        const u32 ptr = self + tbl[i].off;
        const s16 old = (s16)g_u16(ctx, ptr);
        const s16 next = (buttons & tbl[i].mask) ? (s16)(old + 1) : 0;
        g_w16(ctx, ptr, (u32)(u16)next);
    }
}

/* PSO3_EnvSound_GetField(index) (original: 0x8014B418): look up a field of the environment
 * sound table (40 entries of 0xA0 bytes at 0x804AA56C, field at +4).  Out of range returns -9. */
void port_EnvSound_GetField(CPUState* ctx) {
    const s32 index = (s32)ctx->gpr[3];
    if (index < 0 || index >= ENVSOUND_COUNT) {
        ctx->gpr[3] = (u32)-9;
        return;
    }
    ctx->gpr[3] = g_u32(ctx, ENVSOUND_TABLE + (u32)index * ENVSOUND_STRIDE + ENVSOUND_FIELD);
}

/* PSO3_Kbd_IsShiftHeld(self) (original: 0x8008D014): is either Shift key held?  Keys 0x54
 * (left) or 0x55 (right). */
void port_Kbd_IsShiftHeld(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    ctx->gpr[3] = (guest_call(ctx, PSO3_Kbd_IsKeyDown, self, KBD_KEY_SHIFT_L) ||
                   guest_call(ctx, PSO3_Kbd_IsKeyDown, self, KBD_KEY_SHIFT_R)) ? 1 : 0;
}

/* PSO3_Kbd_IsAltHeld(self) (original: 0x8008CFE8): is the Alt key held?  Key 0x57. */
void port_Kbd_IsAltHeld(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, PSO3_Kbd_IsKeyDown, ctx->gpr[3], KBD_KEY_ALT) != 0;
}

/* PSO3_UIObject_SetFlag0x10(self) (original: 0x80018538): set bit 0x10 in the UI object's u16
 * flags at +4. */
void port_UIObject_SetFlag0x10(CPUState* ctx) {
    g_w16(ctx, ctx->gpr[3] + UIOBJ_FLAGS, g_u16(ctx, ctx->gpr[3] + UIOBJ_FLAGS) | UIOBJ_FLAG_0x10);
}

/* PSO3_SplitScreen_IsActive() (original: 0x800C64F0, `li r3,0; blr`): is the offline multi-player
 * split-screen mode active?  The retail Episode III build compiled the mode out, so this is the
 * constant 0.  138 call sites gate the per-player camera / viewport / shadow / lobby-slot code and
 * the Field_DrawSplitScreen path of the frame tick on it. */
void port_SplitScreen_IsActive(CPUState* ctx) {
    ctx->gpr[3] = 0;
}

/* PSO3_Kbd_IsKeyDown_Thunk(key) (original: 0x800C9290): check a key on the global keyboard
 * object (0x8049AA10). */
void port_Kbd_IsKeyDown_Thunk(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, PSO3_Kbd_IsKeyDown, G_KBD_STATE, ctx->gpr[3]);
}

/* PSO3_Kbd_NoModifiers_ThunkA(key) (original: 0x800C91C8): check a key only when no modifier
 * is held.  Returns 0 if any modifier is active. */
void port_Kbd_NoModifiers_ThunkA(CPUState* ctx) {
    const u32 key = ctx->gpr[3];
    if (guest_call(ctx, PSO3_Kbd_NoModifiers, G_KBD_STATE))
        ctx->gpr[3] = guest_call(ctx, PSO3_Kbd_IsKeyDown, G_KBD_STATE, key);
    else
        ctx->gpr[3] = 0;
}

/* PSO3_Kbd_PopQueuedChar(out) (original: 0x800CA14C): build a pad state from keyboard input.
 * Zeros the current/pressed button words; checks 6 direct keys via a mask table (0x80450784
 * keys, 0x8045076C masks) for the current state; ORs queued characters' masks into the pressed
 * word; copies to the previous-state fields (+0x48/+0x4C).  Returns 0. */
void port_Kbd_PopQueuedChar(CPUState* ctx) {
    const u32 out = ctx->gpr[3];
    /* clear the held / pressed button words */
    g_w32(ctx, out, 0);
    g_w32(ctx, out + PADSTATE_PRESSED, 0);
    for (u32 i = 0; i < 6; i++) {
        const u32 key = g_u32(ctx, KBD_PAD_KEYS + i * 4) & 0xFF;
        if (guest_call(ctx, PSO3_Kbd_NoModifiers, G_KBD_STATE) &&
            guest_call(ctx, PSO3_Kbd_IsKeyDown, G_KBD_STATE, key))
            g_w32(ctx, out, g_u32(ctx, out) | g_u32(ctx, KBD_PAD_MASKS + i * 4));
    }
    /* queued characters: OR each one's button masks into the pressed word */
    const u32 count = guest_call(ctx, PSO3_Kbd_GetQueuedCount, G_KBD_STATE) & 0xFF;
    for (u32 i = 0; i < count; i++) {
        const u32 ch = guest_call(ctx, PSO3_Kbd_GetQueuedChar, G_KBD_STATE, i) & 0xFF;
        guest_call(ctx, PSO3_Table_OrMasksByKey, ch, out + PADSTATE_PRESSED);
    }
    /* the copies the hold counters and previous-frame checks use */
    g_w32(ctx, out + PADSTATE_BUTTONS_COPY, g_u32(ctx, out));
    g_w32(ctx, out + PADSTATE_PRESSED_COPY, g_u32(ctx, out + PADSTATE_PRESSED));
    ctx->gpr[3] = 0;
}

/* PSO3_TObj_GetU16_1C_Thunk(self) (original: 0x8012D754): validate a u16 field through a
 * table of 14 validator functions (entries 0x14 bytes at 0x804563B8, fn ptr at +0x10).  Each
 * validator gets the field value; if any returns 1, the thunk returns 0 (invalid).  Returns
 * 1 when all pass. */
void port_TObj_GetU16_1C_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    for (u32 i = 0; i < U16_VALIDATOR_COUNT; i++) {
        const u32 fn = g_u32(ctx, U16_VALIDATORS + i * U16_VALIDATOR_STRIDE + U16_VALIDATOR_FN);
        const u32 val = guest_call(ctx, PSO3_SplitScreen_GateValue,
                                   guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C, self) & 0xFFFF) & 0xFFFF;
        if (guest_call(ctx, fn, val) == 1) {
            ctx->gpr[3] = 0;
            return;
        }
    }
    ctx->gpr[3] = 1;
}

/* PSO3_TQuadSpriteBase_Ctor(self, params) (original: 0x800FDA74): construct a quad-sprite
 * object.  Calls TObject_Ctor, sets vtable 0x80452460, stores params at +0x28, allocates a
 * sprite list (count * 0x2C) at +0x1C and a pointer list (count * 4) at +0x20, then resets
 * the lists.  The count comes from params+0xC. */
void port_TQuadSpriteBase_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4], params = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_TObject_Ctor, self, parent);
    g_w32(ctx, self + TOBJ_VTABLE, QSPRITE_BASE_VTABLE);
    g_w32(ctx, self + QSPRITE_PARAMS, params);
    const u32 count = g_u32(ctx, params + QSPRITE_PARAM_COUNT);
    g_w32(ctx, self + QSPRITE_SPRITES, guest_call(ctx, PSO3_OperatorNew, count * QSPRITE_SIZE));
    g_w32(ctx, self + QSPRITE_PTRS, guest_call(ctx, PSO3_OperatorNew, count * 4));
    guest_call(ctx, PSO3_QuadSprite_ResetLists, self);
    port_frame_leave(ctx, 0x10);
    ctx->gpr[3] = self;
}

/* PSO3_Nj_GetPeripheral(index) (original: 0x8038D318): map a peripheral index (0..18) to a
 * peripheral object at 0x8053D7A0 + slot * 0x34.  The slot is 0 for most indices; 1 for index
 * 6, 2 for index 12, 3 for index 18. */
void port_Nj_GetPeripheral(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    u32 slot = 0;
    if (index <= 0x12) {
        if (index == 6) slot = 1;
        else if (index == 12) slot = 2;
        else if (index == 18) slot = 3;
    }
    ctx->gpr[3] = G_NJ_PERI + slot * NJ_PERI_STRIDE;
}

/* PSO3_TBinModel_Release(self, free_self) (original: 0x8001C7F8): release a binary model's
 * resources.  Handles the temp-buffer release path (flag 2 with 0x100 / not 0x100), frees texture
 * entries at +0x430 (count +0x438, stride 0x10) and material entries at +0x434 (count +0x43C,
 * stride 8), deletes both arrays, and optionally frees the model itself.  Returns self. */
void port_TBinModel_Release(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 free_self = (s32)(s16)ctx->gpr[4];
    if (!self) { ctx->gpr[3] = 0; return; }
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    if (g_u32(ctx, self) & BINMODEL_F_TEMP_BUF) {
        /* rlwinm. r0,r3,0,23,23 tests 0x100 (not 0x200); the temp buffers are the static
         * objects at lis -0x7fc2 + 0x69BC / 0x6A90 = 0x803E69BC / 0x803E6A90 */
        if (g_u32(ctx, self) & BINMODEL_F_TEMP_0x100) {
            g_w32(ctx, self, g_u32(ctx, self) | BINMODEL_F_TEMP_0x200);
            guest_call(ctx, PSO3_TmpBuf_Release, BINMODEL_TEMPBUF_A);
        } else {
            const s32 count = (s32)g_u32(ctx, self + BINMODEL_TEXKEY_COUNT);
            for (s32 i = 0; i < count; i++)
                guest_call(ctx, PSO3_List_MarkByKey, g_u32(ctx, self + BINMODEL_TEXKEYS + (u32)i * 4));
            guest_call(ctx, PSO3_TmpBuf_Release, BINMODEL_TEMPBUF_B);
        }
    }
    /* free the texture entries: data block, then the texture object (released first when flag 1) */
    /* texture entries */
    {
        const u32 tbl = g_u32(ctx, self + BINMODEL_TEXTURES);
        const u32 count = g_u32(ctx, self + BINMODEL_TEXTURE_COUNT);
        for (u32 i = 0; i < count; i++) {
            const u32 data = g_u32(ctx, tbl + i * BINTEX_STRIDE + BINTEX_DATA);
            if (data) guest_call(ctx, PSO3_SysHeap_Free_Thunk3, self, data);
            const u32 obj = g_u32(ctx, tbl + i * BINTEX_STRIDE + BINTEX_OBJECT);
            if (obj) {
                if (g_u32(ctx, tbl + i * BINTEX_STRIDE + BINTEX_FLAGS) & 1)
                    guest_call(ctx, PSO3_Nj_ReleaseTexture, obj);
                guest_call(ctx, PSO3_SysHeap_Free_Thunk3, self, g_u32(ctx, tbl + i * BINTEX_STRIDE + BINTEX_OBJECT));
            }
        }
        if (tbl) guest_call(ctx, PSO3_OperatorDelete, tbl);
    }
    /* material entries */
    {
        const u32 tbl = g_u32(ctx, self + BINMODEL_MATERIALS);
        const u32 count = g_u32(ctx, self + BINMODEL_MATERIAL_COUNT);
        for (u32 i = 0; i < count; i++)
            guest_call(ctx, PSO3_SysHeap_Free_Thunk3, self, g_u32(ctx, tbl + i * 8 + 4));
        if (tbl) guest_call(ctx, PSO3_OperatorDelete, tbl);
    }
    if (free_self > 0)
        guest_call(ctx, PSO3_SysFree, self);
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = self;
}

/* PSO3_Pad_MapControllers() (original: 0x800C9DDC): map physical controllers to two pad-state
 * arrays (0x804A2918 and 0x804A2AC8, each with 4 slot pointers + 4 connected flags at +0x10).
 * For each of the 4 controller IDs (table at 0x8045079C), fetches the peripheral via
 * Nj_GetPeripheral and checks the connected bit (peripheral+0x30 -> +0 bit 0).  Connected slots
 * store the peripheral pointer and flag 1; disconnected slots store the default peripheral
 * (0x80450738) and flag 0. */
void port_Pad_MapControllers(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x30);
    (void)sp;
    /* pass 0 fills the seat table, pass 1 the card table: a connected pad gets its peripheral, else the default state */
    for (int pass = 0; pass < 2; pass++) {
        const u32 base = pass == 0 ? G_BATTLE_SEAT_TABLE : G_BATTLE_CARD_TABLE;
        for (u32 i = 0; i < 4; i++) {
            const u32 id = g_u32(ctx, PAD_CONTROLLER_IDS + i * 4);
            const u32 periph = guest_call(ctx, PSO3_Nj_GetPeripheral, id);
            const u32 tgt = g_u32(ctx, periph + PERIPH_STATE_PTR);
            if (g_u32(ctx, tgt) & 1) {
                g_w32(ctx, base + i * 4, periph);
                g_w32(ctx, base + PADARR_CONNECTED + i * 4, 1);
            } else {
                g_w32(ctx, base + i * 4, G_PAD_STATE_TABLE);
                g_w32(ctx, base + PADARR_CONNECTED + i * 4, 0);
            }
        }
    }
    port_frame_leave(ctx, 0x30);
}

/* battle scene frame tick / draw-line task / indirect info: data words and unnamed game functions */
#define BATTLE_DEBUG_NAME_INDEX_A G_BATTLE_DEBUG_NAME_INDEX_A   /* u32 index (stride 0xC) into the debug-name table */
#define BATTLE_DEBUG_NAME_TABLE_A G_BATTLE_DEBUG_NAME_TABLE_A
#define BATTLE_DEBUG_NAME_INDEX_B G_BATTLE_DEBUG_NAME_INDEX_B   /* u32 index (stride 4) into the second debug table */
#define BATTLE_DEBUG_NAME_TABLE_B G_BATTLE_DEBUG_NAME_TABLE_B
#define ADLINE_TREE_A       G_ADLINE_TREE_A   /* TObject tree rendered flagged-children-only (first) */
#define ADLINE_TREE_B       G_ADLINE_TREE_B   /* TObject tree rendered flagged-children-only (second) */
#define ADLINE_DRAW_TREE    G_ADLINE_DRAW_TREE   /* the draw-line tree root, rendered once per pass */
#define ADLINE_PASS_BEGIN   0x80393D60u   /* unnamed game function: begin a pass (arg = pass id) */
#define ADLINE_PASS_END     0x80393D68u   /* unnamed game function: end the pass */
#define ADLINE_F_0x200_BIT  9             /* flag OBJLIST_F_0x200 is 1 << 9 */
#define INDIRECT_BUFFER_PTR G_INDIRECT_BUFFER_PTR   /* r13-0x4DE8: the 0x200-byte buffer */
#define INDIRECT_TABLE_PTR  G_INDIRECT_TABLE_PTR   /* r13-0x4DE0: the 64x64 u16 table */
#define INDIRECT_FILE_NAME  G_INDIRECT_FILE_NAME   /* u32: the file read into the buffer */

/* PSO3_BattleScene_FrameTick() (original: 0x800C6D68): the battle scene's per-frame update.
 * Calls in order: Nj_ApplyViewport, Pad_Update, Input_UpdateFrame, two debug-output stubs,
 * split-screen draw or task update, FileServer_AsyncReadUpdate, Sound_FrameUpdate,
 * MemCard_OpStateMachine, Stub_Nop_AV, Snapshot_CaptureAndSave, Disc_PollError (with error
 * exit), Loader_WaitIdleThenIsReady (with Scene_Request), PendingReload A/B (quest blocking /
 * field reload), Frame_End. */
void port_BattleScene_FrameTick(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* input and viewport first */
    guest_call(ctx, PSO3_Nj_ApplyViewport);
    guest_call(ctx, PSO3_Pad_Update);
    guest_call(ctx, PSO3_Input_UpdateFrame);
    guest_call(ctx, PSO3_DebugPrintf_Stripped, BATTLE_DEBUG_NAME_TABLE_A + g_u32(ctx, BATTLE_DEBUG_NAME_INDEX_A) * 0xC, 0);
    guest_call(ctx, PSO3_DebugPrintf_Stripped, BATTLE_DEBUG_NAME_TABLE_B + g_u32(ctx, BATTLE_DEBUG_NAME_INDEX_B) * 4, 0);
    /* split screen draws the field itself, otherwise run the task update masks */
    if (guest_call(ctx, PSO3_SplitScreen_IsActive))
        guest_call(ctx, PSO3_Field_DrawSplitScreen);
    else
        guest_call(ctx, PSO3_Task_RunUpdateMasks);
    /* background services: file reads, sound, memory card, screenshot */
    guest_call(ctx, PSO3_FileServer_AsyncReadUpdate);
    guest_call(ctx, PSO3_Sound_FrameUpdate);
    guest_call(ctx, PSO3_MemCard_OpStateMachine);
    guest_call(ctx, PSO3_Stub_Nop_AV);
    guest_call(ctx, PSO3_Snapshot_CaptureAndSave);
    /* disc error leaves the scene; a finished loader requests scene 0; pending reloads run blocking */
    if ((s8)guest_call(ctx, PSO3_Disc_PollError) != 0)
        guest_call(ctx, PSO3_BattleScene_HandleDiscErrorExit);
    if (guest_call(ctx, PSO3_Loader_WaitIdleThenIsReady))
        guest_call(ctx, PSO3_Scene_Request, 0);
    if (guest_call(ctx, PSO3_PendingReload_GetA)) {
        guest_call(ctx, PSO3_BattleScene_EnterQuestBlocking);
        guest_call(ctx, PSO3_PendingReload_ClearA);
    }
    if (guest_call(ctx, PSO3_PendingReload_GetB)) {
        guest_call(ctx, PSO3_BattleScene_ReloadFieldBlocking);
        guest_call(ctx, PSO3_PendingReload_ClearB);
    }
    /* end of frame */
    guest_call(ctx, PSO3_Frame_End);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TAdDrawLineTask_RenderAndClear(self) (original: 0x80133938): render a line-drawing task
 * in two passes (model 0 and model 2).  Sets flag 0x200 at +0x1C, renders two flagged child
 * trees, then for each pass: sets the model, renders the draw-line tree, and restores state.
 * The second pass also sets flag 0x10 on the tree root. */
void port_TAdDrawLineTask_RenderAndClear(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* mark the first pass, then render the flagged children of the two helper trees */
    g_w32(ctx, self + OBJLIST_FLAGS, g_u32(ctx, self + OBJLIST_FLAGS) | OBJLIST_F_0x200);
    /* r13-0x5064 / -0x5058 / -0x5060 (r13 = 0x80581F20) */
    guest_call(ctx, PSO3_TObject_RenderFlaggedChildren, g_u32(ctx, ADLINE_TREE_A));
    guest_call(ctx, PSO3_TObject_RenderFlaggedChildren, g_u32(ctx, ADLINE_TREE_B));
    /* pass 1: model 0 */
    guest_call(ctx, PSO3_Nj_SetModel, 0);
    guest_call(ctx, ADLINE_PASS_BEGIN, 4);
    guest_call(ctx, PSO3_TAdDrawLineTask_ClearFlag10, g_u32(ctx, ADLINE_DRAW_TREE));
    guest_call(ctx, PSO3_TObject_RenderChildren, g_u32(ctx, ADLINE_DRAW_TREE));
    guest_call(ctx, PSO3_Call38af88With804a07d8);
    guest_call(ctx, ADLINE_PASS_END);
    g_w32(ctx, self + OBJLIST_FLAGS, g_u32(ctx, self + OBJLIST_FLAGS) & ~(1 << ADLINE_F_0x200_BIT));
    /* pass 2: model 2, flag 0x200 cleared first; this pass also sets flag 0x10 on the tree root */
    guest_call(ctx, PSO3_Nj_SetModel, 2);
    guest_call(ctx, ADLINE_PASS_BEGIN, 2);
    guest_call(ctx, PSO3_TAdDrawLineTask_ClearFlag10, g_u32(ctx, ADLINE_DRAW_TREE));
    guest_call(ctx, PSO3_TObject_RenderChildren, g_u32(ctx, ADLINE_DRAW_TREE));
    guest_call(ctx, PSO3_UIObject_SetFlag0x10, g_u32(ctx, ADLINE_DRAW_TREE));
    guest_call(ctx, ADLINE_PASS_END);
    guest_call(ctx, PSO3_Call38af88With804a07d8);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_IndirectInfo_Load() (original: 0x801975EC): load the texture indirection table.
 * Allocates a 0x200-byte buffer (r13-0x4DE8) and a 0x2000-byte table (r13-0x4DE0), fills the
 * table with Gx_ComputeOffset2 values (64x64 u16 entries), and reads a file into the buffer. */
void port_IndirectInfo_Load(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    /* the 0x200-byte buffer, zeroed */
    const u32 buf = guest_call(ctx, PSO3_SysHeap_Alloc, 0x200);
    g_w32(ctx, INDIRECT_BUFFER_PTR, buf);
    guest_call(ctx, PSO3_memset, buf, 0, 0x200);
    /* the 64x64 u16 table: entry (col,row) = Gx_ComputeOffset2(col, row, 64) */
    const u32 table = guest_call(ctx, PSO3_SysHeap_Alloc, 0x2000);
    g_w32(ctx, INDIRECT_TABLE_PTR, table);
    if (table) {
        for (u32 row = 0; row < 0x40; row++) {
            for (u32 col = 0; col < 0x40; col++) {
                const u32 val = guest_call(ctx, PSO3_Gx_ComputeOffset2, col, row, 0x40);
                g_w16(ctx, table + (col + row * 0x40) * 2, val);
            }
        }
    }
    /* finally read the file into the buffer */
    guest_call(ctx, PSO3_File_Read, g_u32(ctx, INDIRECT_FILE_NAME), buf);
    port_frame_leave(ctx, 0x20);
}

/* RelFile fields (named in readability round 3). */
enum {
    RELTABLE_ENTRY_OFFSET = 0x10,   /* u32 entry-point offset (table[4]); base is added */
};

/* PSO3_RelFile_ApplyRelocations(rel) (original: 0x8004D334): apply REL file relocations.  The
 * relocation table is at base+reloc_offset (offset at +0x20, base at +0x1C).  Each entry is a
 * u16 word offset; the word at that offset gets the base added.  After relocating, the entry
 * point at +0x24 is set to base + table[4].  Returns the entry point. */
void port_RelFile_ApplyRelocations(CPUState* ctx) {
    const u32 rel = ctx->gpr[3];
    const u32 reloc_off = g_u32(ctx, rel + REL_RELOC_OFFSET);
    const u32 base = g_u32(ctx, rel + REL_BASE);
    const u32 table = base + reloc_off - 0x20;
    const u32 count = g_u32(ctx, table + 4);
    /* walk the u16 word-offset list: each entry moves the target on, and the word there gets the base added */
    u32 p = base + g_u32(ctx, table);
    u32 target = base;
    for (u32 i = 0; i < count; i++) {
        target += g_u16(ctx, p) * 4;
        p += 2;
        g_w32(ctx, target, g_u32(ctx, target) + base);
    }
    g_w32(ctx, rel + REL_ENTRY, base + g_u32(ctx, table + RELTABLE_ENTRY_OFFSET));
    ctx->gpr[3] = g_u32(ctx, rel + REL_ENTRY);
}

/* PSO3_Kbd_IsKeyDown(self, key) (original: 0x8008D0CC): test a key bit in the keyboard's
 * 256-bit bitmap at +0x90.  Word index = key >> 5, bit index = key & 31.  Returns 0 or 1. */
void port_Kbd_IsKeyDown(CPUState* ctx) {
    const u32 self = ctx->gpr[3], key = ctx->gpr[4] & 0xFF;
    const u32 word = g_u32(ctx, self + KBD_KEY_BITMAP + (key >> 5) * 4);
    ctx->gpr[3] = (word >> (key & 31)) & 1;
}

/* PSO3_Kbd_GetLayoutKind(self) (original: 0x8008D108): return the keyboard layout kind byte at
 * +1. */
void port_Kbd_GetLayoutKind(CPUState* ctx) {
    ctx->gpr[3] = g_u8(ctx, ctx->gpr[3] + KBD_LAYOUT_KIND);
}

/* PSO3_Kbd_NoModifiers(self) (original: 0x8008CE54): is no modifier key held?  Shift (keys
 * 0x54/0x55), then Alt (0x57), then Ctrl as Kbd_IsCtrlHeld: key 0x56, else - unless the GLOBAL
 * keyboard's (0x8049AA10) layout kind is 0/2/3/4 - key 0x5B.  Returns 0 if any is held, 1
 * otherwise.  Inlined (not guest_call) because the callees are in the same chunk. */
static inline u32 kbd_bit(CPUState* ctx, u32 self, u32 key) {
    return (g_u32(ctx, self + KBD_KEY_BITMAP + (key >> 5) * 4) >> (key & 31)) & 1;
}
void port_Kbd_NoModifiers(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (kbd_bit(ctx, self, KBD_KEY_SHIFT_L) || kbd_bit(ctx, self, KBD_KEY_SHIFT_R)) { ctx->gpr[3] = 0; return; }
    if (kbd_bit(ctx, self, KBD_KEY_ALT)) { ctx->gpr[3] = 0; return; }
    if (kbd_bit(ctx, self, KBD_KEY_CTRL_L)) { ctx->gpr[3] = 0; return; }
    const u32 layout = g_u8(ctx, G_KBD_STATE + KBD_LAYOUT_KIND);
    const bool no_ctrl_layout = layout == 0 || layout == 2 || layout == 3 || layout == 4;
    ctx->gpr[3] = (!no_ctrl_layout && kbd_bit(ctx, self, KBD_KEY_CTRL_R)) ? 0 : 1;
}

/* PSO3_SplitScreen_GateValue(value) (original: 0x8012EA50): returns `value` only while split-screen
 * mode is active, else 0 (`and r3, r31, mask` with mask = -(IsActive != 0)). */
void port_SplitScreen_GateValue(CPUState* ctx) {
    const u32 value = ctx->gpr[3];
    ctx->gpr[3] = guest_call(ctx, PSO3_SplitScreen_IsActive) != 0 ? value : 0;
}

enum { OBJ_ID = 0x1C };   /* TObjFieldBase: u16 object id (as in fieldobj.c) */

/* PSO3_TObjFieldBase_GetU16_1C(self) (original: 0x8000F0E0): return the u16 field at +0x1C. */
void port_TObjFieldBase_GetU16_1C(CPUState* ctx) {
    ctx->gpr[3] = g_u16(ctx, ctx->gpr[3] + OBJ_ID);
}

/* PSO3_QuadSprites_Init() (original: 0x800FDE8C): initialise 108 quad-sprite objects from a
 * descriptor table at 0x80452490 (stride 0x28, type at +0x24).  Each type allocates 0x2C bytes
 * and calls its constructor; results are stored in the pointer array at 0x804A6188.  Types:
 * 0 = Normal, 1 = Scl, 2 = Col, 3 = SclCol, 4 = SclColRot. */
void port_QuadSprites_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    for (u32 i = 0; i < QSPRITE_COUNT; i++) {
        const u32 desc = QSPRITE_DESC_TABLE + i * QSPRITE_DESC_STRIDE;
        const u32 type = g_u32(ctx, desc + QSPRITE_DESC_TYPE);
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc, QSPRITE_SIZE);
        if (obj) {
            const u32 arg2 = g_u32(ctx, G_GAME_OBJ_ROOT_D);
            u32 ctor;
            switch (type) {
            case 0: ctor = PSO3_TQuadSpriteNormal_Ctor; break;
            case 1: ctor = PSO3_TQuadSpriteScl_Ctor; break;
            case 2: ctor = PSO3_TQuadSpriteCol_Ctor; break;
            case 3: ctor = PSO3_TQuadSpriteSclCol_Ctor; break;
            case 4: ctor = PSO3_TQuadSpriteSclColRot_Ctor; break;
            default: obj = 0; goto store;
            }
            obj = guest_call(ctx, ctor, obj, arg2, desc);
        }
    store:
        g_w32(ctx, G_GAME_QUAD_BATCHES + i * 4, obj);
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_SysHeap_Free_Thunk3(owner, ptr) (original: 0x8001B848): conditionally free a pointer.
 * Only frees if owner+0x424 == 0 and ptr != 0. */
void port_SysHeap_Free_Thunk3(CPUState* ctx) {
    const u32 owner = ctx->gpr[3], ptr = ctx->gpr[4];
    if (g_u32(ctx, owner + HEAPOWNER_NO_FREE) == 0 && ptr != 0)
        guest_call(ctx, PSO3_SysHeap_Free, ptr);
}

#define CRT_RAND_STATE  G_CRT_RAND_STATE   /* u32 LCG state, initially 1 */
#define CRT_RAND_MULT   0x41C64E6Du
#define CRT_RAND_INC    0x3039u

/* rand() (original: 0x80346500): the C runtime's LCG random number generator.  State at
 * r13-0x6310 (0x8057BC10); multiplier 0x41C64E6D, increment 0x3039.  Returns (state >> 16) & 0x7FFF. */
void port_rand(CPUState* ctx) {
    const u32 state = g_u32(ctx, CRT_RAND_STATE);
    /* step the LCG and return bits 16..30 */
    const u32 next = state * CRT_RAND_MULT + CRT_RAND_INC;
    g_w32(ctx, CRT_RAND_STATE, next);
    ctx->gpr[3] = (next >> 16) & 0x7FFF;
}

/* PSO3_OperatorNew(size) (original: 0x800A5494): thin wrapper around SysHeap_Alloc. */
void port_OperatorNew(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, PSO3_SysHeap_Alloc, ctx->gpr[3]);
}

/* host pointer for a guest range [a, a+len) when it lies in plain MEM1 (0x80xxxxxx / 0xC0xxxxxx
 * mirror); NULL for the locked cache (0xE0000000), MMIO (0xCC......) or past the end of RAM - g_ptr
 * would index outside the host RAM block there, so the callers fall back to the original. */
static u8* mem1_ptr(CPUState* ctx, u32 a, u32 len) {
    const u32 top = a >> 28;
    if ((top != 0x8 && top != 0xC) || (a >> 24) == 0xCC) return NULL;
    const u32 phys = a & 0x1FFFFFFFu;
    if (phys >= ctx->ram_size || len > ctx->ram_size - phys) return NULL;
    return ctx->ram + phys;
}

/* PSO3_Mem_FillForward(dst, byte, count) (original: 0x8000E414): fill a buffer with a byte.
 * Optimized memset in the original (align to 4, 32-byte chunks, 4-byte chunks, byte tail); the
 * result is a plain fill.  Outside plain MEM1 the original runs (it goes through guest memory
 * accesses, which handle the special ranges). */
void port_Mem_FillForward(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], byte = ctx->gpr[4] & 0xFF, count = ctx->gpr[5];
    u8* p = mem1_ptr(ctx, dst, count);
    if (p) memset(p, (int)byte, count);
    else guest_call_original(ctx, PSO3_Mem_FillForward, dst, byte, count);
}

/* PSO3_DCStoreRange(addr, size) (original: 0x80318FB4): data-cache store — no-op on host
 * (coherent memory). */
void port_DCStoreRange(CPUState* ctx) { (void)ctx; }

/* PSO3_DCFlushRange(addr, size) (original: 0x80318F84): data-cache flush — no-op on host. */
void port_DCFlushRange(CPUState* ctx) { (void)ctx; }

/* PSO3_DCInvalidateRange(addr, size) (original: 0x80318F58): data-cache invalidate — no-op on
 * host. */
void port_DCInvalidateRange(CPUState* ctx) { (void)ctx; }

/* (memmove 0x8000E4CC and memcpy 0x80344114 were registered as pass-throughs that only called
 * their own original: no readable code, a host dispatch per call - removed from the table.) */

/* strncpy(dst, src, n) (original: 0x8034791C): bounded string copy, returns dst (r3 is left as
 * it came in).  Outside plain MEM1 the original runs. */
void port_strncpy(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4], n = ctx->gpr[5];
    u8* d = mem1_ptr(ctx, dst, n);
    u8* s = mem1_ptr(ctx, src, 1);
    if (d && s) {
        /* the source is read only up to its NUL / n bytes: bound the host read by the end of RAM */
        const u32 phys = src & 0x1FFFFFFFu;
        const u32 room = ctx->ram_size - phys;
        u32 len = 0;
        while (len < n && len < room && s[len]) len++;
        if (len == n || len < room) {   /* stopped by n or by the NUL (not by the end of RAM) */
            memmove(d, s, len);
            if (len < n) memset(d + len, 0, n - len);
            return;
        }
    }
    ctx->gpr[3] = guest_call_original(ctx, SDK_strncpy, dst, src, n);
}

/* shadow render-to-texture */
enum {
    STK_COPY_CLEAR_COLOUR = 8,     /* sp slot: the GX copy-clear colour */
    SCREEN_AA_FLAG        = 0x19,  /* u8 in the screen object: anti-aliasing */
    SCREEN_SAMPLE_PATTERN = 0x1A,  /* 12 bytes: GX sample pattern */
    SCREEN_VFILTER        = 0x32,  /* 7 bytes: GX vertical filter */
    SHADOW_TEX_SIZE       = 0x100, /* shadow texture is 256x256 */
    SCREEN_W              = 0x280, /* 640 */
    SCREEN_H              = 0x1E0, /* 480 */
};
#define SHADOW_CLEAR_COLOUR G_SHADOW_CLEAR_COLOUR   /* r2-0x1CD4: copy clear colour word */
#define SHADOW_Z_CLEAR      0xFFFFFF      /* copy-clear z: max depth */
#define SHADOW_FN_8038DAC0  0x8038DAC0u   /* unnamed game function, called with (0, 1) before LoadLight */
#define SHADOW_FN_8038BD3C  0x8038BD3Cu   /* unnamed game function, called with 0 after the scene light */

/* TexListEntry fields (named in readability round 3). */
enum {
    TEX_GX_HEADER = 0xC,   /* u32 pointer to the GX texture header */
    GXHDR_IMAGE = 0x20,   /* u32 pointer to the image data in the GX header */
};

/* PSO3_Shadow_RenderToTexture() (original: 0x80031C80): render shadows to a texture.  Early-
 * exits if SplitScreen_IsActive, shadow disabled, or no shadow object (0x8057C168).  Pops two matrices,
 * sets GX copy filter/clear/tex-copy state, copies the texture, restores filter/viewport/scissor/
 * projection, sets ambient light and applies scene lighting.  Float pool r2: 0.0 (-0x7B38),
 * 640.0 (-0x7B04), 480.0 (-0x7B00), 1.0 (-0x7B30), 0.3 (-0x7ADC). */
void port_Shadow_RenderToTexture(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    /* nothing to do in split screen, with shadows off, or without the camera object */
    if (guest_call(ctx, PSO3_SplitScreen_IsActive)) { port_frame_leave(ctx, 0x20); return; }
    if (!guest_call(ctx, PSO3_Shadow_IsEnabled)) { port_frame_leave(ctx, 0x20); return; }
    if (g_u32(ctx, G_GAME_CAMERA_OBJ) == 0) { port_frame_leave(ctx, 0x20); return; }
    /* drop the two matrices, then set up the copy: no filter, cull off, clear colour and z */
    guest_call(ctx, PSO3_Nj_PopMatrix);
    guest_call(ctx, PSO3_Nj_PopMatrix);
    guest_call(ctx, SDK_GXSetCopyFilter, 0, 0, 0, 0);          /* GXSetCopyFilter(0,0,0,0) */
    guest_call(ctx, PSO3_Render_CullOff);
    g_w32(ctx, sp + STK_COPY_CLEAR_COLOUR, g_u32(ctx, SHADOW_CLEAR_COLOUR));       /* copy clear colour from r2-0x1CD4 */
    guest_call(ctx, SDK_GXSetCopyClear, sp + STK_COPY_CLEAR_COLOUR, SHADOW_Z_CLEAR);    /* GXSetCopyClear(colour, z=0xFFFFFF) */
    /* copy the 256x256 frame region into the shadow texture */
    guest_call(ctx, SDK_GXSetTexCopySrc, 0, 0, SHADOW_TEX_SIZE, SHADOW_TEX_SIZE);
    guest_call(ctx, SDK_GXSetTexCopyDst, SHADOW_TEX_SIZE, SHADOW_TEX_SIZE, 2, 0);
    {
        const u32 p = g_u32(ctx, G_SHADOW_TEX_LIST);          /* texture pointer chain */
        guest_call(ctx, SDK_GXCopyTex, g_u32(ctx, g_u32(ctx, g_u32(ctx, p + 8) + TEX_GX_HEADER) + GXHDR_IMAGE), 1);
    }
    guest_call(ctx, SDK_GXPixModeSync);
    /* restore the screen's own copy filter */
    {
        const u32 shadow = g_u32(ctx, G_NJ_SCREEN);     /* shadow object (r13-0x31EC) */
        const u32 aa = guest_call(ctx, PSO3_Global_Get6730) & 0xFF;
        guest_call(ctx, SDK_GXSetCopyFilter, g_u8(ctx, shadow + SCREEN_AA_FLAG), shadow + SCREEN_SAMPLE_PATTERN, aa, shadow + SCREEN_VFILTER);
    }
    /* GXSetViewport takes 6 float args in FPRs (not GPRs) */
    ctx->fpr[1] = 0.0; ctx->fpr[2] = 0.0; ctx->fpr[3] = 640.0;
    ctx->fpr[4] = 480.0; ctx->fpr[5] = 0.0; ctx->fpr[6] = 1.0;
    guest_call(ctx, SDK_GXSetViewport);
    /* full 640x480 scissor, 2D projection */
    guest_call(ctx, SDK_GXSetScissor, 0, 0, SCREEN_W, SCREEN_H);
    guest_call(ctx, SDK_GXSetProjection, G_NJ_2D_VIEW, 0);
    /* Nj_SetLightAmbient takes 3 float args in FPRs */
    ctx->fpr[1] = 0.3; ctx->fpr[2] = 0.3; ctx->fpr[3] = 0.3;
    guest_call(ctx, PSO3_Nj_SetLightAmbient);
    /* ambient 0.3 light, then the scene lighting back on */
    guest_call(ctx, SHADOW_FN_8038DAC0, 0, 1);
    guest_call(ctx, PSO3_Nj_LoadLight, 0);
    guest_call(ctx, PSO3_Light_ApplySceneLight);
    guest_call(ctx, SHADOW_FN_8038BD3C, 0);
    guest_call(ctx, PSO3_Gx_ApplyScreenShift);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TShopSequenceFactory_Ret0Slot4() (original: 0x8012DE5C): always returns 0. */
void port_TShopSequenceFactory_Ret0Slot4(CPUState* ctx) {
    ctx->gpr[3] = 0;
}

/* PSO3_Heap_Alloc(size) (original: 0x80134514): allocate from the default heap (r13-0x58B0). */
void port_Heap_Alloc(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, PSO3_Heap_AllocFrom, g_u32(ctx, HEAP_DEFAULT), ctx->gpr[3]);
}

#define OS_BASE_TIME_HI 0x800030D8u   /* OS globals: s64 base time (hi word) */
#define OS_BASE_TIME_LO 0x800030DCu   /* low word */

/* __OSGetSystemTime() (original: 0x8031E738): return the OS system time (64-bit in r3:r4).
 * Disables interrupts, reads OSGetTime + the time base offset (0x800030D8/0x800030DC), restores
 * interrupts. */
void port_OSGetSystemTime(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    /* read the time base with interrupts off, add the base time offset */
    const u32 saved = guest_call(ctx, PSO3_OSDisableInterrupts);
    guest_call(ctx, PSO3_OSGetTime);  /* returns 64-bit in r3:r4 (r3=hi, r4=lo) */
    const u32 time_hi = ctx->gpr[3], time_lo = ctx->gpr[4];
    const u32 base_hi = g_u32(ctx, OS_BASE_TIME_HI);   /* big-endian s64 at 0x800030D8: hi word first */
    const u32 base_lo = g_u32(ctx, OS_BASE_TIME_LO);
    guest_call(ctx, PSO3_OSRestoreInterrupts, saved);
    /* 64-bit add: lo = time_lo + base_lo, hi = time_hi + base_hi + carry */
    const u64 result = ((u64)time_hi << 32 | time_lo) + ((u64)base_hi << 32 | base_lo);
    ctx->gpr[3] = (u32)(result >> 32);  /* hi */
    ctx->gpr[4] = (u32)result;          /* lo */
    port_frame_leave(ctx, 0x20);
}

enum {
    STK_STR_PTR   = 0x14,   /* str_struct: current pointer */
    STK_STR_EOF   = 0x18,   /* str_struct: EOF flag */
    STK_OUT_VALUE = 0x08,   /* strtol out: value */
    STK_OUT_SIGN  = 0x0C,   /* strtol out: sign */
    STK_OUT_OVERFLOW = 0x10, /* strtol out: overflow flag */
    ERRNO_ERANGE  = 0x22,
};
#define CRT_ERRNO          G_CRT_ERRNO   /* r13-0x3618 */
#define CRT_STRING_GETCHAR 0x803465E4u   /* char_get callback of the string reader */

/* PSO3_ParseDecimal(str) (original: 0x80348A40): parse a decimal integer string via the internal
 * strtol at 0x80348FB8. The call is 7 args: (base=10, max=0x7FFFFFFF, char_get=0x803465E4,
 * &str_struct, &out1, &out2_sign, &out3_overflow). On overflow clamps to INT_MAX/INT_MIN and sets
 * errno (r13-0x3618) to 0x22 (ERANGE). */
void port_ParseDecimal(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 str = ctx->gpr[3];
    /* build the string reader struct on the stack: pointer, EOF flag */
    g_w32(ctx, sp + STK_STR_PTR, str);
    g_w32(ctx, sp + STK_STR_EOF, 0);
    guest_call_original(ctx, PSO3_strtol_impl,
        0xA,                  /* base = 10 */
        0x7FFFFFFF,           /* max */
        CRT_STRING_GETCHAR,   /* char_get function pointer */
        sp + STK_STR_PTR,     /* &str_struct */
        sp + STK_OUT_VALUE,   /* &out1 */
        sp + STK_OUT_SIGN,    /* &out2 (sign) */
        sp + STK_OUT_OVERFLOW); /* &out3 (overflow) */
    const u32 out3 = g_u32(ctx, sp + STK_OUT_OVERFLOW);  /* overflow flag */
    const u32 out2 = g_u32(ctx, sp + STK_OUT_SIGN);  /* sign */
    u32 result = ctx->gpr[3];                 /* parsed value */
    /* the original's checks (0x80348A80..0x80348AB8): an overflow flag, a positive value above
     * INT_MAX, or a negative value above 0x80000000 (unsigned) all take the clamp path */
    const bool overflow = out3 != 0 || (out2 == 0 && result > 0x7FFFFFFFu) ||
                          (out2 != 0 && result > 0x80000000u);
    if (overflow) {
        g_w32(ctx, CRT_ERRNO, ERRNO_ERANGE);  /* errno = ERANGE */
        result = ((out2 | (u32)(-(s32)out2)) >> 31) + 0x7FFFFFFFu;   /* INT_MAX, or INT_MIN if signed */
    } else if (out2 != 0) {
        result = (u32)(-(s32)result);
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_atan2f(y, x) (original: 0x8001594C): thin wrapper around the atan2 implementation at
 * 0x8034CA58, rounding the result to f32 with frsp. Float args in f1/f2. */
void port_atan2f(CPUState* ctx) {
    /* f1 / f2 are passed through untouched, exactly as the original does */
    host_guest_call_original(ctx, SDK_atan2, 0, NULL);
    ctx->fpr[1] = (f64)(f32)ctx->fpr[1];  /* frsp */
}

/* PSO3_Pad_HeldComboCheck() (original: 0x800C94D4): two per-controller hold-combo checks.
 * Combo 0x40A held 15 frames -> recalibrate all 4 controllers (counter at r13-0x55CC).
 * Combo 0x608 held 90 frames -> recalibrate that controller (counter at 0x804A2C78).
 * Then Pad_RecalibrateOnReconnect -> if true, recalibrate all. */
void port_Pad_HeldComboCheck(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x40);
    const u32 combo_table = PAD_COMBO_PAD_IDS;  /* 4 x u32 pad ids */
    /* the combo checks recalibrate the pad channels listed in the table */
    /* load combo table to stack (sp+0x08..0x14) */
    for (u32 i = 0; i < 4; i++)
        g_w32(ctx, sp + 0x08 + i * 4, g_u32(ctx, combo_table + i * 4));
    /* first loop: combo PAD_COMBO_A_MASK */
    for (u32 i = 0; i < 4; i++) {
        const u32 pad = G_BATTLE_CARD_TABLE + i * PADREC_STRIDE;
        const u32 buttons = g_u32(ctx, pad + PADREC_BUTTONS);
        if ((buttons & PAD_COMBO_A_MASK) == PAD_COMBO_A_MASK) {
            u8 counter = g_u8(ctx, PAD_COMBO_A_COUNTERS + i);
            counter++;
            g_w8(ctx, PAD_COMBO_A_COUNTERS + i, counter);
            if ((s8)counter == PAD_COMBO_A_FRAMES) {
                g_w8(ctx, PAD_RECAL_PENDING, 1);
                for (u32 j = 0; j < 4; j++)
                    guest_call(ctx, SDK_PADRecalibrate, g_u32(ctx, sp + 0x08 + j * 4));
            } else if ((s8)counter > PAD_COMBO_A_FRAMES) {
                g_w8(ctx, PAD_COMBO_A_COUNTERS + i, 0x10);
            }
        } else {
            g_w8(ctx, PAD_COMBO_A_COUNTERS + i, 0);
        }
    }
    /* second loop: combo PAD_COMBO_B_MASK */
    for (u32 i = 0; i < 4; i++) {
        const u32 pad = G_BATTLE_CARD_TABLE + i * PADREC_STRIDE;
        const u32 buttons = g_u32(ctx, pad + PADREC_BUTTONS);
        if ((buttons & PAD_COMBO_B_MASK) == PAD_COMBO_B_MASK) {
            u32 counter = g_u32(ctx, PAD_COMBO_B_COUNTERS + i * 4);
            counter++;
            g_w32(ctx, PAD_COMBO_B_COUNTERS + i * 4, counter);
            if ((f32)(s32)counter >= 90.0f) {
                g_w32(ctx, PAD_COMBO_B_COUNTERS + i * 4, 0);
                guest_call(ctx, SDK_PADRecalibrate, g_u32(ctx, sp + 0x08 + i * 4));
            }
        } else {
            g_w32(ctx, PAD_COMBO_B_COUNTERS + i * 4, 0);
        }
    }
    /* reconnect check */
    if (guest_call(ctx, PSO3_Pad_RecalibrateOnReconnect)) {
        g_w8(ctx, PAD_RECAL_PENDING, 1);
        for (u32 j = 0; j < 4; j++)
            guest_call(ctx, SDK_PADRecalibrate, g_u32(ctx, sp + 0x08 + j * 4));
    }
    port_frame_leave(ctx, 0x40);
}

/* PSO3_Input_UpdateFrame() (original: 0x800C9790): update keyboard + pad per frame. */
void port_Input_UpdateFrame(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Kbd_Update, G_KBD_STATE);
    if (!guest_call(ctx, PSO3_SplitScreen_IsActive)) {
        const u32 pad = G_PAD_RECORD_COPY;  /* 0x804A2918 + 0x160 */
        guest_call(ctx, PSO3_Kbd_PopQueuedChar, pad);
        guest_call(ctx, PSO3_Pad_UpdateHoldCounters, pad);
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_ObjList_Present(self) (original: 0x80133440): if flag 0x100 at +0x1C is set (ObjList_Draw
 * sets it at its end), draw the overlay + the two empty stubs + the screen flash; then, always,
 * clear flags 0x100 and 0x80.  PPC mask numbering: rlwinm. r0,r0,0,23,23 tests value 1<<(31-23) =
 * 0x100; rlwinm r0,r0,0,25,22 (wrapped mask) keeps everything except PPC bits 23 and 24 = 0x180. */
void port_ObjList_Present(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    if (g_u32(ctx, self + OBJLIST_FLAGS) & OBJLIST_F_DRAWN) {
        guest_call(ctx, PSO3_Scene_DrawOverlay, self);
        guest_call(ctx, PSO3_Stub_Nop_BI, self);
        guest_call(ctx, PSO3_Stub_Nop_BL, self);
        guest_call(ctx, PSO3_ScreenFlash_UpdateAndDraw);
    }
    /* the original re-reads the flags after the calls */
    g_w32(ctx, self + OBJLIST_FLAGS, g_u32(ctx, self + OBJLIST_FLAGS) & ~0x180u);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_ObjList_Draw(self) (original: 0x80133834): render pipeline — walk linked list setting/
 * clearing flag 0x10 per entry, then draw 3D scene + overlay passes with a mode toggle. */
void port_ObjList_Draw(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    /* if r13-0x5020 != r13-0x501C, walk the list and set/clear flag per entry */
    const u32 mask = g_u32(ctx, G_OBJLIST_FLAG_MASK);
    if (mask != g_u32(ctx, G_OBJLIST_FLAG_MASK_APPLIED)) {
        u32 entry = g_u32(ctx, 0x804AA2A8);  /* 0x804AA294 + 0x14 */
        u32 bit = 1;
        while (entry) {
            if (mask & bit)
                guest_call(ctx, PSO3_UIObject_SetFlag0x10, entry);
            else
                guest_call(ctx, PSO3_TAdDrawLineTask_ClearFlag10, entry);
            entry = g_u32(ctx, entry + TOBJ_NEXT);
            bit <<= 1;
        }
        g_w32(ctx, G_OBJLIST_FLAG_MASK_APPLIED, mask);
    }
    /* set bit 1, draw passes */
    g_w32(ctx, self + OBJLIST_FLAGS, g_u32(ctx, self + OBJLIST_FLAGS) | OBJLIST_F_RENDERING);
    g_w32(ctx, G_GAME_DRAW_LINE_CTRL, 0);
    guest_call(ctx, PSO3_Scene_Draw3D, self);
    g_w32(ctx, G_GAME_DRAW_LINE_CTRL, 1);
    guest_call(ctx, PSO3_TAdDrawLineTask_RenderWithZState, self);
    g_w32(ctx, G_GAME_DRAW_LINE_CTRL, 0);
    guest_call(ctx, PSO3_TObject_RenderChildrenWithState, self);
    g_w32(ctx, G_GAME_DRAW_LINE_CTRL, 1);
    guest_call(ctx, PSO3_TAdDrawLineTask_RenderAndClear, self);
    g_w32(ctx, G_GAME_DRAW_LINE_CTRL, 0);
    guest_call(ctx, PSO3_Stub_Nop_BK, self);
    guest_call(ctx, PSO3_TAdDrawLineTask_RenderWithControl3D, self);
    /* clear bit 1, set bit 8 */
    u32 flags = g_u32(ctx, self + OBJLIST_FLAGS);
    flags &= ~(1u << 1);
    flags |= (1u << 8);
    g_w32(ctx, self + OBJLIST_FLAGS, flags);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Heap_AllocFrom(heap, size) (original: 0x8009E8B4): first-fit heap allocator.  heap+8 =
 * alignment mask, heap+0 -> a sentinel node whose word [+0] is the first free block; each free
 * block is { next, size }, the user data starts at +8.  The request is rounded to
 * (size + mask + 7) & -mask; an exact fit unlinks the block, a larger one is split (the remainder
 * becomes the new free block).  Returns the data pointer or 0. */
void port_Heap_AllocFrom(CPUState* ctx) {
    const u32 heap = ctx->gpr[3];
    const u32 size = ctx->gpr[4];
    const u32 mask = g_u32(ctx, heap + HEAP_ALIGN_MASK);
    const u32 aligned = (mask + size + 7) & (u32)(0u - mask);
    /* first fit: walk the free list from the sentinel */
    u32 prev = g_u32(ctx, heap + HEAP_FIRST_FREE);                  /* r3: the sentinel node */
    for (u32 curr = g_u32(ctx, prev + BLOCK_NEXT); curr; prev = curr, curr = g_u32(ctx, prev + BLOCK_NEXT)) {
        const u32 block_size = g_u32(ctx, curr + BLOCK_SIZE);
        if (block_size < aligned) continue;           /* cmplw / blt: too small */
        if (block_size == aligned) {
            g_w32(ctx, prev + BLOCK_NEXT, g_u32(ctx, curr + BLOCK_NEXT));   /* exact fit: unlink */
        } else {
            const u32 rem = curr + aligned;               /* split: the rest stays free */
            g_w32(ctx, rem + BLOCK_NEXT, g_u32(ctx, curr + BLOCK_NEXT));
            g_w32(ctx, rem + BLOCK_SIZE, block_size - aligned);
            g_w32(ctx, curr + BLOCK_SIZE, aligned);
            g_w32(ctx, prev + BLOCK_NEXT, rem);
        }
        ctx->gpr[3] = curr + BLOCK_DATA;
        return;
    }
    ctx->gpr[3] = 0;
}

/* PSO3_Heap_FreeTo(heap, ptr) (original: 0x8009E7E0): free a block into the address-ordered free
 * list and coalesce with the next and the previous free block.  The walk has no null test (the list
 * ends in a block above every allocation); a null ptr is ignored. */
void port_Heap_FreeTo(CPUState* ctx) {
    const u32 heap = ctx->gpr[3];
    const u32 ptr = ctx->gpr[4];
    if (!ptr) return;
    /* find the free blocks around the address (list is address-ordered) */
    const u32 hdr = ptr - BLOCK_DATA;                          /* block header */
    u32 prev = g_u32(ctx, heap + HEAP_FIRST_FREE);                  /* r5: the sentinel node */
    u32 next = g_u32(ctx, prev + BLOCK_NEXT);                  /* r6 */
    while (next < hdr) {                              /* cmplw r6, r0; blt */
        prev = next;
        next = g_u32(ctx, prev + BLOCK_NEXT);
    }
    const u32 size = g_u32(ctx, hdr + BLOCK_SIZE);
    if (hdr + size == next) {                         /* merge with the next free block */
        g_w32(ctx, hdr + BLOCK_NEXT, g_u32(ctx, next + BLOCK_NEXT));
        g_w32(ctx, hdr + BLOCK_SIZE, size + g_u32(ctx, next + BLOCK_SIZE));
    } else {
        g_w32(ctx, hdr + BLOCK_NEXT, next);
    }
    if (prev + g_u32(ctx, prev + BLOCK_SIZE) == hdr) {         /* merge with the previous free block */
        g_w32(ctx, prev + BLOCK_NEXT, g_u32(ctx, hdr + BLOCK_NEXT));
        g_w32(ctx, prev + BLOCK_SIZE, g_u32(ctx, prev + BLOCK_SIZE) + g_u32(ctx, hdr + BLOCK_SIZE));
    } else {
        g_w32(ctx, prev + BLOCK_NEXT, hdr);
    }
}

/* PSO3_sqrtf(x) (original: 0x80015100): f32 square root, bit-exact to the original: if !(x > 0.0)
 * (zero, negative, NaN) x comes back unchanged (`ble`); otherwise y = frsqrte(x) (the hardware
 * estimate, ppc_frsqrte), three Newton steps in double y = (0.5 * y) * fnmsub(x, y * y, 3.0) with
 * the fused multiply-subtract, and the result is (f32)(x * y) (frsp; stfs / lfs f1 also fills ps1).
 * The constants 0.5 / 3.0 are the doubles at 0x803E6558 / 0x803E6560. */
void port_sqrtf(CPUState* ctx) {
    const f64 x = ctx->fpr[1];
    if (!(x > 0.0)) return;
    f64 y = 0.0;
    if (!ppc_frsqrte(ctx, x, &y)) port_branch("sqrtf: frsqrte refused");
    for (int i = 0; i < 3; i++) {
        const f64 sq = y * y, half = 0.5 * y;
        f64 t;
        if (!ppc_fma(ctx, x, sq, 3.0, false, true, true, &t)) t = 3.0 - x * sq;
        y = half * t;
    }
    const f64 r = (f64)(f32)(x * y);
    ctx->fpr[1] = r;
    ctx->ps1[1] = r;
    ctx->gpr[3] = ctx->gpr[4] = 0x803E0000u;     /* the original's lis r3 / r4 (constant-pool base), left dead */
}

/* memset(ptr, val, len) (original: 0x8000E3E4): thin wrapper on Mem_FillForward. */
void port_memset(CPUState* ctx) {
    const u32 ptr = ctx->gpr[3];
    const u32 val = ctx->gpr[4];
    const u32 len = ctx->gpr[5];
    guest_call(ctx, PSO3_Mem_FillForward, ptr, val, len);
    ctx->gpr[3] = ptr;
}

/* OSDisableInterrupts() (original: 0x8031A420): clear MSR.EE (0x8000), return the old EE bit. */
void port_OSDisableInterrupts(CPUState* ctx) {
    const u32 old = ctx->msr;
    ctx->msr = old & ~0x8000u;
    ctx->gpr[3] = (old >> 15) & 1;
}

/* OSRestoreInterrupts(enable) (original: 0x8031A448): set / clear MSR.EE from r3, return the
 * previous EE bit. */
void port_OSRestoreInterrupts(CPUState* ctx) {
    const u32 old = ctx->msr;
    ctx->msr = ctx->gpr[3] != 0 ? (old | 0x8000u) : (old & ~0x8000u);
    ctx->gpr[3] = (old >> 15) & 1;
}

enum { OBJ40_BYTE = 0, OBJ40_WORD_A = 0x40, OBJ40_WORD_B = 0x44 };

/* PSO3_Object_Clear40(self) (original: 0x802CA6D0): zero byte at +0, words at +0x40/+0x44. */
void port_Object_Clear40(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    g_w8(ctx, self + OBJ40_BYTE, 0);
    g_w32(ctx, self + OBJ40_WORD_A, 0);
    g_w32(ctx, self + OBJ40_WORD_B, 0);
}

enum { KBDRAW_FLAG_3 = 3, KBDRAW_FLAG_4 = 4, KBDRAW_KEYS = 5, KBDRAW_KEY_BYTES = 0x80 };

/* PSO3_Kbd_ClearRaw(self) (original: 0x8008D444): zero keyboard state (+3, +4, 128 bytes at +5). */
void port_Kbd_ClearRaw(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    g_w8(ctx, self + KBDRAW_FLAG_4, 0);
    g_w8(ctx, self + KBDRAW_FLAG_3, 0);
    for (u32 i = 0; i < KBDRAW_KEY_BYTES; i++)
        g_w8(ctx, self + KBDRAW_KEYS + i, 0);
}

enum { SCENE_BATTLE_A = 0xE, SCENE_BATTLE_B = 0xF, STAGE_ID_MAX = 0x12 };

/* PSO3_Scene_IsInBattleStage() (original: 0x8022CDD4): return 1 if scene is 0xE/0xF,
 * sub-scene is 1, and scene ID is 0..0x12. */
void port_Scene_IsInBattleStage(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 scene = guest_call(ctx, PSO3_Scene_GetCurrent);
    /* scene 0xE/0xF, sub-scene 1, stage id 0..0x12 */
    if (scene != SCENE_BATTLE_A && scene != SCENE_BATTLE_B) { ctx->gpr[3] = 0; port_frame_leave(ctx, 0x10); return; }
    const u32 sub = guest_call(ctx, PSO3_Scene_GetCurrentSub);
    if (sub == 0) { ctx->gpr[3] = 0; port_frame_leave(ctx, 0x10); return; }
    const u32 sub2 = guest_call(ctx, PSO3_Scene_GetCurrentSub);
    if (sub2 != 1) { ctx->gpr[3] = 0; port_frame_leave(ctx, 0x10); return; }
    const u32 id = guest_call(ctx, PSO3_Scene_GetCurrentId);
    ctx->gpr[3] = (id >= 0 && id <= STAGE_ID_MAX) ? 1 : 0;
    port_frame_leave(ctx, 0x10);
}

enum { V2_SEED_A = 0xE4, V2_SEED_B = 0xE0, V2_INIT_STEP = 0x15, V2_INIT_ROUNDS = 0x36, V2_TABLE_WORDS = 0x37 };

/* PSO3_V2Crypt_Init(state, seed) (original: 0x8002A7E8): initialize V2 cipher state with seed,
 * run 54 iterations of index math, then 4x V2Crypt_Mix. */
void port_V2Crypt_Init(CPUState* ctx) {
    const u32 state = ctx->gpr[3];
    const u32 seed = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* remember the seed twice, then fill the table in a stride-21 order */
    g_w32(ctx, state + V2_SEED_A, seed);
    g_w32(ctx, state + V2_SEED_B, seed);
    u32 r3 = V2_INIT_STEP;
    u32 r7 = 1;
    u32 r4 = seed;
    for (u32 i = 0; i < V2_INIT_ROUNDS; i++) {
        const u32 r0 = r3 % V2_TABLE_WORDS;
        const u32 idx = (r0 << 2) + V2_TABLE;
        g_w32(ctx, state + idx, r7);  /* state[idx] = r7 */
        r7 = r4 - r7;                  /* r7 = r4 - r7 */
        r4 = g_u32(ctx, state + idx);  /* r4 = state[idx] (old r7) */
        r3 += V2_INIT_STEP;
    }
    /* mix four times, then start the counter at the last word so the next key mixes again */
    guest_call(ctx, PSO3_V2Crypt_Mix, state);
    guest_call(ctx, PSO3_V2Crypt_Mix, state);
    guest_call(ctx, PSO3_V2Crypt_Mix, state);
    guest_call(ctx, PSO3_V2Crypt_Mix, state);
    g_w32(ctx, state + 0, V2_TABLE_WORDS);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Pad_RecalibrateOnReconnect() (original: 0x800C9074): check reset switch, if flagged
 * recalibrate all 4 controllers and return 1. */
void port_Pad_RecalibrateOnReconnect(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x30);
    (void)sp;
    if (guest_call(ctx, PSO3_OSGetResetButtonState))
        g_w8(ctx, PAD_RESET_PENDING, 1);  /* r13-0x55CE */
    if (!g_u8(ctx, PAD_RESET_PENDING)) { ctx->gpr[3] = 0; port_frame_leave(ctx, 0x30); return; }
    if (guest_call(ctx, PSO3_OSGetResetButtonState)) {
        ctx->gpr[3] = 0;
        port_frame_leave(ctx, 0x30);
        return;
    }
    /* load combo table to stack */
    for (u32 i = 0; i < 4; i++)
        g_w32(ctx, sp + 0x08 + i * 4, g_u32(ctx, PAD_RECAL_PAD_IDS + i * 4));
    for (u32 i = 0; i < 4; i++)
        guest_call(ctx, PSO3_PADRecalibrate, g_u32(ctx, sp + 0x08 + i * 4));
    g_w8(ctx, PAD_RESET_PENDING, 0);
    ctx->gpr[3] = 1;
    port_frame_leave(ctx, 0x30);
}

/* __destroy_arr(array, dtor, elem_size, count) (original: 0x80340358): call destructor on each
 * array element in reverse order with arg -1. */
void port_destroy_arr(CPUState* ctx) {
    const u32 array = ctx->gpr[3];
    const u32 dtor = ctx->gpr[4];
    const u32 elem_size = ctx->gpr[5];
    u32 count = ctx->gpr[6];
    u32 ptr = array + elem_size * count;
    while (count--) {
        ptr -= elem_size;
        guest_call(ctx, dtor, ptr, (u32)-1);
    }
}

/* PSO3_Sound_FXKeyOff_Thunk(key) (original: 0x8014BAFC): key off all 32 sound slots. */
void port_Sound_FXKeyOff_Thunk(CPUState* ctx) {
    const u32 key = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    for (u32 i = 0; i < ENVSOUND_FX_SLOTS; i++)
        guest_call(ctx, PSO3_Sound_FXKeyOff, ENVSOUND_TABLE + i * ENVSOUND_STRIDE, key);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Lobby_IsCounterFree(self) (original: 0x8012D6FC): return 1 if counter is free
 * (not in battle, sub-scene 0, and obj+0x1C halfword is 0). */
void port_Lobby_IsCounterFree(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    if (guest_call(ctx, PSO3_Scene_IsInBattleStage)) {
        ctx->gpr[3] = 0;
    } else {
        const u32 sub = guest_call(ctx, PSO3_Scene_GetCurrentSub);
        if (sub != 0) {
            ctx->gpr[3] = 0;
        } else {
            const u32 val = guest_call(ctx, PSO3_TObj_GetU16_1C_Thunk, self);
            ctx->gpr[3] = (val == 0) ? 1 : 0;
        }
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TObject_Ctor(self, parent) (original: 0x80134A60): construct a TObject, linking into
 * parent's child list if parent is given. */
void port_TObject_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 parent = ctx->gpr[4];
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TObject);  /* vtable */
    g_w16(ctx, self + 4, 0);
    g_w32(ctx, self + TOBJ_PARENT, parent);
    g_w32(ctx, self + TOBJ_CHILDREN, 0);
    g_w32(ctx, self + 0, g_u32(ctx, G_TOBJECT_CLASS_PTR));  /* r13-0x78F4 */
    if (!parent) {
        g_w32(ctx, self + TOBJ_PREV, self);
        g_w32(ctx, self + TOBJ_NEXT, 0);
        return;
    }
    const u32 first_child = g_u32(ctx, parent + TOBJ_CHILDREN);
    if (first_child) {
        const u32 old_first = g_u32(ctx, first_child + TOBJ_PREV);
        g_w32(ctx, self + TOBJ_PREV, old_first);
        g_w32(ctx, self + TOBJ_NEXT, 0);
        g_w32(ctx, old_first + TOBJ_NEXT, self);
        g_w32(ctx, first_child + TOBJ_PREV, self);
    } else {
        g_w32(ctx, self + TOBJ_PREV, self);
        g_w32(ctx, parent + TOBJ_CHILDREN, self);
        g_w32(ctx, self + TOBJ_NEXT, 0);
    }
}

/* AI weight record list: entries { u32 size, s16 id, s16 more, ... }, next entry at + size + 0x18 */
enum { AIW_SIZE = 0, AIW_ID = 4, AIW_MORE = 6, AIW_HEADER = 0x18, AIW_OUT_INDEX = 0, AIW_OUT_ENTRY = 4 };

/* PSO3_AI_FindWeightRecord(out, key) (original: 0x8026B090): search linked list at r13-0x42E8
 * for entry with s16 at +4 matching key. Stores index at out+0, entry pointer at out+4. */
void port_AI_FindWeightRecord(CPUState* ctx) {
    const u32 out = ctx->gpr[3];
    const u32 key = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 head = g_u32(ctx, G_WEIGHT_LIST_HEAD);  /* r13-0x42E8 */
    /* the original tests the head first and leaves `out` untouched when there is no list */
    if (!head) { port_frame_leave(ctx, 0x10); return; }
    guest_call(ctx, PSO3_Struct_InitMinus1And0, out);
    u32 entry = head;
    u32 index = 0;
    while (entry) {
        const s16 id = (s16)g_u16(ctx, entry + AIW_ID);
        if ((s32)id == (s32)key) {          /* cmpw: the key is compared as a full word */
            g_w32(ctx, out + AIW_OUT_INDEX, index);
            g_w32(ctx, out + AIW_OUT_ENTRY, entry);
            break;
        }
        /* step to the next entry unless this one says there is none */
        const u32 offset = g_u32(ctx, entry + AIW_SIZE);
        const u32 next_check = (s16)g_u16(ctx, entry + AIW_MORE);
        if (next_check == 0) break;
        entry = entry + offset + AIW_HEADER;
        index++;
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TQuadSpriteSclCol_Ctor(self) (original: 0x800FEA28): construct TQuadSpriteSclCol. */
void port_TQuadSpriteSclCol_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4], params = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_TQuadSpriteBase_Ctor, self, parent, params);
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TQuadSpriteSclCol);  /* vtable */
    g_w32(ctx, self + 0, g_u32(ctx, G_PTR_CLASSNAME_TQUADSPRITESCLCOL));  /* r13-0x7A20 */
    port_frame_leave(ctx, 0x10);
}

/* PSO3_State14_CardBattle_Tick() (original: 0x800C7050): if global54A8 is set, run
 * Game_FrameUpdate; else run BattleScene_FrameTick. */
void port_State14_CardBattle_Tick(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    if (guest_call(ctx, PSO3_GetGlobal54A8))
        guest_call(ctx, PSO3_Game_FrameUpdate);
    else
        guest_call(ctx, PSO3_BattleScene_FrameTick);
    port_frame_leave(ctx, 0x10);
}

/* (PSO3_List_DestroyChainAlt 0x8004ADBC: not ported.  The first attempt crashed and the fallback
 * was a pass-through to its own original, so it is no longer registered - the recompiled
 * function runs.  It walks the static-destructor table at 0x80438E90 [index] (8-byte entries,
 * terminated by a zero second word) and calls the function pointers last to first.) */

/* PSO3_Scene_GetCurrent() (original: 0x8000E9C8): return current scene ID. */
void port_Scene_GetCurrent(CPUState* ctx) {
    ctx->gpr[3] = g_u32(ctx, CURRENT_SCENE);
}

/* PSO3_Scene_GetCurrentSub() (original: 0x8011BAB0): return current sub-scene ID. */
void port_Scene_GetCurrentSub(CPUState* ctx) {
    ctx->gpr[3] = g_u32(ctx, CURRENT_SUB_SCENE);  /* r13-0x539C */
}

/* PSO3_SysFree(ptr) (original: 0x8002C634): thin wrapper on SysHeap_Free. */
void port_SysFree(CPUState* ctx) {
    guest_call(ctx, PSO3_SysHeap_Free, ctx->gpr[3]);
}

/* PSO3_Task_RunUpdateMasks() (original: 0x800C6E3C): run the task update/render/present pipeline
 * on the object list at 0x804AA294. */
void port_Task_RunUpdateMasks(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 list = G_GAME_SPECIALCAM_OBJ;
    guest_call(ctx, PSO3_ObjList_PreUpdate_Stub, list);
    guest_call(ctx, PSO3_Global_SetHalf5da0, 0);
    guest_call(ctx, PSO3_Task_UpdateWithLayerMask, list);
    guest_call(ctx, PSO3_TMainTask_Render2, list);
    guest_call(ctx, PSO3_ObjList_Draw, list);
    guest_call(ctx, PSO3_ObjList_Present, list);
    port_frame_leave(ctx, 0x10);
}

#define AMEMCACHE_ENTRIES      G_ADXTBL   /* 0x80 entries of 0x48 bytes */
#define AMEMCACHE_GLOBAL_A     G_AMEMCACHE_GLOBAL_A   /* r13-0x405C */
#define AMEMCACHE_GLOBAL_B     G_AMEMCACHE_GLOBAL_B   /* r13-0x4058 */
enum { AMEMCACHE_ENTRY_COUNT = 0x80, AMEMCACHE_ENTRY_SIZE = 0x48, AMEMCACHE_READER_SIZE = 0x226C };

/* PSO3_TAmemCacheRead_CreateIfBattle() (original: 0x802CA36C): if in a battle stage, clear 0x80
 * cache entries (0x48 bytes each) at 0x804F3978, zero two globals (r13-0x405C, r13-0x4058), and
 * allocate + construct a 0x226C-byte cache reader. */
void port_TAmemCacheRead_CreateIfBattle(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    if (!guest_call(ctx, PSO3_Scene_IsInBattleStage)) { port_frame_leave(ctx, 0x20); return; }
    /* only in a battle stage: clear the cache entries and both globals, then create the reader */
    for (u32 i = 0; i < AMEMCACHE_ENTRY_COUNT; i++)
        guest_call(ctx, PSO3_Object_Clear40, AMEMCACHE_ENTRIES + i * AMEMCACHE_ENTRY_SIZE);
    g_w32(ctx, AMEMCACHE_GLOBAL_A, 0);
    g_w32(ctx, AMEMCACHE_GLOBAL_B, 0);
    const u32 obj = guest_call(ctx, PSO3_Heap_Alloc, AMEMCACHE_READER_SIZE);
    if (obj) guest_call(ctx, PSO3_TAmemCacheRead_Ctor, obj);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_FileCache_ReleaseByOwner(owner) (original: 0x8004CCAC): walk the file-cache linked list
 * (head at 0x8049789C+0x14) and release every entry owned by `owner`: free its data pointer and
 * call its destructor (vt+8) with arg 1. */
void port_FileCache_ReleaseByOwner(CPUState* ctx) {
    const u32 owner = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    u32 entry = g_u32(ctx, FILE_CACHE_HEAD);  /* 0x8049789C + 0x14 */
    while (entry) {
        if (g_u32(ctx, entry + FCACHE_OWNER) == owner) {
            const u32 data = g_u32(ctx, entry + FCACHE_DATA);
            if (data) guest_call(ctx, PSO3_SysFreeIfNotNull, data);
            const u32 vt = g_u32(ctx, entry + TOBJ_VTABLE);
            const u32 dtor = g_u32(ctx, vt + 8);
            guest_call(ctx, dtor, entry, 1);
        }
        entry = g_u32(ctx, entry + TOBJ_NEXT);
    }
    port_frame_leave(ctx, 0x10);
}

/* strlen(s) (original: 0x80347A18): return the length of a null-terminated string.  Outside plain
 * MEM1 (or a string running off the end of RAM) the original runs. */
void port_strlen(CPUState* ctx) {
    const u32 a = ctx->gpr[3];
    const u8* s = mem1_ptr(ctx, a, 1);
    if (s) {
        const u32 room = ctx->ram_size - (a & 0x1FFFFFFFu);
        u32 len = 0;
        while (len < room && s[len]) len++;
        if (len < room) { ctx->gpr[3] = len; return; }
    }
    ctx->gpr[3] = guest_call_original(ctx, SDK_strlen, a);
}

/* PSO3_OperatorDelete(ptr) (original: 0x800A546C): free a pointer if non-null. */
void port_OperatorDelete(CPUState* ctx) {
    if (ctx->gpr[3])
        guest_call(ctx, PSO3_SysHeap_Free, ctx->gpr[3]);
}

/* PSO3_Vec3_Copy(dst, src) (original: 0x8000EF4C): copy three floats; f0 is left holding src[2]. */
void port_Vec3_Copy(CPUState* ctx) {
    const u32 d = ctx->gpr[3], s = ctx->gpr[4];
    for (u32 i = 0; i < 12; i += 4) g_w32(ctx, d + i, g_u32(ctx, s + i));
    ctx->fpr[0] = ctx->ps1[0] = (f64)g_f32(ctx, s + 8);
}

/* PSO3_Vec3_Sub(a, b, out) (original: 0x8009FA50): out = b - a, per component (single precision);
 * f1 / f0 are left holding b[2] / the z result. */
void port_Vec3_Sub(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], o = ctx->gpr[5];
    f32 r = 0, bv = 0;
    for (u32 i = 0; i < 12; i += 4) {
        bv = g_f32(ctx, b + i);
        r = bv - g_f32(ctx, a + i);
        union { f32 f; u32 u; } x = { r };
        g_w32(ctx, o + i, x.u);
    }
    ctx->fpr[1] = ctx->ps1[1] = (f64)bv;
    ctx->fpr[0] = ctx->ps1[0] = (f64)r;
}

/* PSO3_CardHandle_GetPlayerIndex(handle) (original: 0x80230910): handle = (player << 8) | slot as a
 * s16; -1 for the null handle; the player index (0..3) or -1 when it is out of range. */
void port_CardHandle_GetPlayerIndex(CPUState* ctx) {
    const s32 h = (s16)ctx->gpr[3];
    ctx->gpr[0] = (u32)h;
    if (h == -1) { ctx->gpr[3] = (u32)-1; return; }
    const s32 p = (s16)(h >> 8);
    ctx->gpr[0] = (u32)(h >> 8);
    ctx->gpr[3] = (u32)((p >= 0 && p < 4) ? p : -1);
}

/* PSO3_Card_DecodeId(handle) (original: 0x801E9B54): -1 stays -1; a handle with its nibble 3
 * (bits 12-15) set decodes to 0x1F; otherwise the low byte. */
void port_Card_DecodeId(CPUState* ctx) {
    const s32 h = (s16)ctx->gpr[3];
    ctx->gpr[4] = (u32)h;
    if (h == -1) { ctx->gpr[3] = (u32)-1; return; }
    const u32 nib = ((u32)h >> 12) & 0xF;
    ctx->gpr[0] = nib;
    ctx->gpr[3] = nib ? 0x1F : ((u32)h & 0xFF);
}

enum { ACTIONPOOL_RECORDS = 0x24, ACTIONPOOL_COUNT = 0x28, ACTIONPOOL_RECORD_SIZE = 0x15C };

/* PSO3_ActionPool_GetRecord(pool, index) (original: 0x802175C8): record `index` (0x15C each) of the
 * pool's array at +0x24, or 0 when index >= the count at +0x28 (a signed compare). */
void port_ActionPool_GetRecord(CPUState* ctx) {
    const u32 pool = ctx->gpr[3];
    const s32 idx = (s32)ctx->gpr[4];
    const s32 count = g_s32(ctx, pool + ACTIONPOOL_COUNT);
    ctx->gpr[0] = (u32)count;
    if (count > idx) {
        ctx->gpr[0] = (u32)(idx * ACTIONPOOL_RECORD_SIZE);
        ctx->gpr[3] = g_u32(ctx, pool + ACTIONPOOL_RECORDS) + (u32)(idx * ACTIONPOOL_RECORD_SIZE);
    } else {
        ctx->gpr[3] = 0;
    }
}

/* PSO3_ActionPool_GetInstance() (original: 0x80217294): the action-pool singleton (r13-0x44A4). */
void port_ActionPool_GetInstance(CPUState* ctx) {
    ctx->gpr[3] = g_u32(ctx, G_ACTION_POOL_INSTANCE);
}

enum { CARDTABLE_RECORD = 0x1C };   /* the card record inside a table node */

/* PSO3_CardTable_GetRecordById(id) (original: 0x8023D5C8): the card record (+0x1C of the table
 * node) for an id, or 0 when there is no node. */
void port_CardTable_GetRecordById(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 node = guest_call(ctx, PSO3_CardTable_FindNodeById, ctx->gpr[3]);
    ctx->gpr[0] = ctx->lr;
    ctx->gpr[3] = node ? node + CARDTABLE_RECORD : 0;
    port_frame_leave(ctx, 0x10);
}

enum { BPLAYER_DEFAULT_SLOT = 0x5C /* s16 */, BPLAYER_SLOT_TABLE = 0x220 };

/* PSO3_BattlePlayer_GetCardSlotRec(player, a, b) (original: 0x801EF5EC): CardSlotRec_Get(a,
 * b >= 0 ? b : the s16 at player+0x5C, player + 0x220). */
void port_BattlePlayer_GetCardSlotRec(CPUState* ctx) {
    const u32 pl = ctx->gpr[3], a = ctx->gpr[4];
    const s32 b = (s32)ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* a negative b means the player's own default slot */
    const u32 arg2 = b >= 0 ? (u32)b : (u32)g_s16(ctx, pl + BPLAYER_DEFAULT_SLOT);
    ctx->gpr[6] = pl;
    ctx->gpr[3] = guest_call(ctx, PSO3_CardSlotRec_Get, a, arg2, pl + BPLAYER_SLOT_TABLE);
    ctx->gpr[0] = ctx->lr;
    port_frame_leave(ctx, 0x10);
}
