/* Battle start on the card server: the reader of a map's warp pairs and random spots, so the Caelum Modkit's
 * placement-spot editing comes from this port. Read against the PAL instructions; compared with the original PPC code by
 * tools/check_ports_generic.py and by recorded A/B. See pso_ep3_caelum_modkit_maps.md ("Start spots"). */
#include "port.h"

#define g_u32(c, a) mem_read32((c), (a))
#define g_s8(c, a) ((s32)(int8_t)mem_read8((c), (a)))
#define g_w32(c, a, v) mem_write32((c), (a), (u32)(v))
#define g_w16(c, a, v) mem_write16((c), (a), (u16)(v))
#define g_w8(c, a, v) mem_write8((c), (a), (u8)(v))

static u32 frame(CPUState* ctx, u32 size, u32 first, u32 offset, u32* keep) {
    for (u32 r = first; r < 32; r++) keep[r - first] = ctx->gpr[r];
    const u32 sp = port_frame_enter(ctx, size);
    for (u32 r = first; r < 32; r++) g_w32(ctx, sp + offset + (r - first) * 4, keep[r - first]);
    return sp;
}
static void restore(CPUState* ctx, u32 first, const u32* keep) { for (u32 r = first; r < 32; r++) ctx->gpr[r] = keep[r - first]; }

/* Field offsets of the card server (TCardServer) and of its rules record (server + SRV_RULES). */
enum {
    SRV_STARTED = 0x38,        /* byte, set to 1 when the battle starts */
    SRV_PHASE = 0x3C,          /* word, battle phase (4 = running) */
    SRV_CIPHER = 0xCE0,        /* V2 cipher state */
    SRV_VERSION_TIME = 0xDD0,  /* word, result of 80349330 */
    SRV_RULES = 0xDDC,         /* pointer to the rules record */
    SRV_SESSIONS = 0xE00,      /* 4 pointers to PlayerSession */
    SRV_WARP_COUNT = 0x1B48,
    SRV_WARP_PAIRS = 0x1B4C,   /* 5 slots x 4 bytes: two (x, y) pairs */
    SRV_SPOT_COUNT = 0x1B98,   /* 5 x word: random spots per group */
    SRV_SPOT_PICK = 0x1BAC,    /* 5 x word: random pick per group, -1 none */
    SRV_SPOT_LIST = 0x1BC0,    /* 5 x 0x10 bytes: (x, y) pairs, at most 8 */
};
enum {
    RULES_BATTLE_REC = 0x20,   /* record copied into the battle-start packet */
    RULES_TILES = 0x24,        /* 16x16 map tile bytes */
    RULES_UNK_136 = 0x136,
    RULES_HP_MODE = 0x14C,     /* byte, 2 = common HP */
    RULES_STATUS = 0x401,      /* per player, 0x14 apart */
    RULES_GRID = 0x464,        /* 16x16 placement grid bytes */
};
/* Stack slots of port_TCardServer_StartBattle. */
enum {
    STK_TEAM_HP = 8,           /* 2 words, lowest Story Character HP per team */
    STK_PKT46 = 0x10,          /* packet for handler 46 */
    STK_PKT46_TEXT1 = 0x18,
    STK_PKT46_TEXT2 = 0x58,
    STK_PKT05 = 0xDC,          /* packet for handler 05 */
    STK_PKT05_RECORD = 0xE4,
    STK_PKT05_FLAG = 0x21C,
};
#define HP_COMMON_LIMIT 99     /* teams whose lowest HP is below this get the 80236188 call */
#define MAX_SPOTS 8            /* random spots kept per group */
#define GRID_GROUP_MASK 0x40   /* grid cell 0x40 | g = random spot of group g */

/** 80240284 PSO3_TCardServer_StartBattle. r3 server (its rules record at +0xDDC):
 * - +0x38 = 1; the V2 cipher at +0xCE0 is seeded from 8038D970.
 * - Players 0..3: a present slot (80240754) gets a new 0x1F04-byte PlayerSession (80134514, 8023CFD0); an absent one
 *   has its status at rules +0x401 + i*0x14 reset (80235680).
 * - Rule byte +0x14C == 2 (common HP): per team, the lowest Story Character HP (start 8041A714); every Story
 *   Character of a team whose lowest HP is under 99 gets 80236188.
 * - rules +0x136 = 0; 8023CDE4 per session; first player (8023EC80); status links reset (802411B4).
 * - Map tiles (rules +0x24, 16x16): every value above 1 becomes 1.
 * - +0x1B48 = 0; the five warp-pair slots (+0x1B4C + k*4) are cleared to -1.
 * - Placement grid (rules +0x464, row y, column x): 0x3N = warp point of group N (first free of the two pairs at
 *   +0x1B4C / +0x1B4E + N*4, bytes x, y); 0x10 / 0x20 / 0x50 = the tile under it becomes 0 (blocked).
 * - Groups g 0..4: the cells holding 0x40 | g (at most 8) are listed at +0x1BC0 + g*0x10 (x, y pairs), the count at
 *   +0x1B98 + g*4 and, when there are any, a random pick (80240B18 with the count) at +0x1BAC + g*4 (else -1).
 * - Then the start packets: state publish, demo command 05, card sets, decks, events, phase 4, rules broadcast, the
 *   battle-start record (rules +0x20 copied, flag 1) and the version packet "[V1][FINAL2.0] ..." / build date. */
void port_TCardServer_StartBattle(CPUState* ctx) {
    u32 keep[6];
    const u32 o = ctx->gpr[3];
    const u32 sp = frame(ctx, 0x240, 26, 0x228, keep);
    mem_write8(ctx, o + SRV_STARTED, 1);
    guest_call(ctx, PSO3_V2Crypt_Init, o + SRV_CIPHER, guest_call(ctx, 0x8038D970u, o));
    for (u32 i = 0; i < 4; i++) {
        if (guest_call(ctx, PSO3_Table_GetSlotByte, o, (u32)(s32)(int16_t)i)) {
            const u32 session = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1F04);
            if (session) guest_call(ctx, PSO3_PlayerSession_Ctor, session, (u32)(s32)(int16_t)i, o);
        } else {
            guest_call(ctx, PSO3_Struct_InitStatus, g_u32(ctx, o + SRV_RULES) + i * 0x14 + RULES_STATUS);
        }
    }
    if (mem_read8(ctx, g_u32(ctx, o + SRV_RULES) + RULES_HP_MODE) == 2) {
        const u32 lowest = sp + STK_TEAM_HP;
        g_w32(ctx, lowest, g_u32(ctx, 0x8041A714u));
        g_w32(ctx, lowest + 4, g_u32(ctx, 0x8041A718u));
        for (u32 i = 0; i < 4; i++) {
            const u32 slot = o + SRV_SESSIONS + i * 4;
            if (!g_u32(ctx, slot)) continue;
            const u32 sc = guest_call(ctx, PSO3_Session_GetStoryCharacter_8023C03C, g_u32(ctx, slot));
            if (!sc) continue;
            const u32 team = guest_call(ctx, PSO3_Session_GetTeamIndex_80239FEC, g_u32(ctx, slot));
            const s32 hp = (s32)guest_call(ctx, PSO3_Card_GetHP_80238DA0, sc);
            const s32 cur = (s32)g_u32(ctx, lowest + (team << 2));
            g_w32(ctx, lowest + (team << 2), hp < cur ? guest_call(ctx, PSO3_Card_GetHP_80238DA0, sc) : (u32)cur);
        }
        for (u32 i = 0; i < 4; i++) {
            const u32 slot = o + SRV_SESSIONS + i * 4;
            if (!g_u32(ctx, slot)) continue;
            const u32 sc = guest_call(ctx, PSO3_Session_GetStoryCharacter_8023C03C, g_u32(ctx, slot));
            if (!sc) continue;
            const u32 team = guest_call(ctx, PSO3_Session_GetTeamIndex_80239FEC, g_u32(ctx, slot));
            if ((s32)g_u32(ctx, lowest + (team << 2)) < HP_COMMON_LIMIT) guest_call(ctx, PSO3_Object_Set20And1c, sc);
        }
    }
    g_w16(ctx, g_u32(ctx, o + SRV_RULES) + RULES_UNK_136, 0);
    for (u32 i = 0; i < 4; i++)
        if (g_u32(ctx, o + SRV_SESSIONS + i * 4)) guest_call(ctx, PSO3_Session_GetTeamIndexDerived, g_u32(ctx, o + SRV_SESSIONS + i * 4));
    guest_call(ctx, PSO3_Battle_DetermineFirstPlayer, o);
    guest_call(ctx, PSO3_Card_ResetStatusLinks, o);
    for (u32 y = 0; y < 16; y++)
        for (u32 x = 0; x < 16; x++) {
            const u32 at = g_u32(ctx, o + SRV_RULES) + x + RULES_TILES + y * 16;
            if (g_s8(ctx, at) > 1) mem_write8(ctx, at, 1);
        }
    g_w32(ctx, o + SRV_WARP_COUNT, 0);
    for (u32 k = 0; k < 5; k++) { g_w8(ctx, o + SRV_WARP_PAIRS + k * 4, 0xFF); g_w8(ctx, o + SRV_WARP_PAIRS + 2 + k * 4, 0xFF); }
    for (u32 y = 0; y < 16; y++)
        for (u32 x = 0; x < 16; x++) {
            const u32 at = g_u32(ctx, o + SRV_RULES) + x + y * 16;
            const s32 v = g_s8(ctx, at + RULES_GRID);
            const u32 hi = (u32)v & 0xF0, lo = (u32)v & 0xF;
            if (hi == 0x30) {
                const u32 pair = o + lo * 4;
                if (g_s8(ctx, pair + SRV_WARP_PAIRS) < 0) { g_w8(ctx, pair + SRV_WARP_PAIRS, x); g_w8(ctx, pair + SRV_WARP_PAIRS + 1, y); }
                else if (g_s8(ctx, pair + SRV_WARP_PAIRS + 2) < 0) { g_w8(ctx, pair + SRV_WARP_PAIRS + 2, x); g_w8(ctx, pair + SRV_WARP_PAIRS + 3, y); }
            } else if (hi == 0x10 || hi == 0x20 || hi == 0x50) {
                mem_write8(ctx, at + RULES_TILES, 0);
            }
        }
    for (u32 g = 0; g < 5; g++) {
        const u32 entry = o + g * 4, list = o + g * 0x10;
        g_w32(ctx, entry + SRV_SPOT_PICK, 0xFFFFFFFFu);
        const s32 target = (s32)(g | GRID_GROUP_MASK);
        u32 count = 0;
        for (u32 y = 0; y < 16; y++)
            for (u32 x = 0; x < 16; x++)
                if (g_s8(ctx, g_u32(ctx, o + SRV_RULES) + x + y * 16 + RULES_GRID) == target && (s32)count < MAX_SPOTS) {
                    g_w8(ctx, list + count * 2 + SRV_SPOT_LIST, x);
                    g_w8(ctx, list + count * 2 + SRV_SPOT_LIST + 1, y);
                    count++;
                }
        g_w32(ctx, entry + SRV_SPOT_COUNT, count);
        if ((s32)count > 0) g_w32(ctx, entry + SRV_SPOT_PICK, guest_call(ctx, PSO3_RandBelow_80240B18, o, count));
    }
    guest_call(ctx, PSO3_Player_PublishState_Thunk, o, 1);
    guest_call(ctx, PSO3_Battle_SendDemoCmd05, o);
    for (u32 i = 0; i < 4; i++)
        if (g_u32(ctx, o + SRV_SESSIONS + i * 4)) guest_call(ctx, PSO3_CardSet_ReplicateAll, g_u32(ctx, o + SRV_SESSIONS + i * 4), 1);
    guest_call(ctx, PSO3_Battle_SendAllPlayerDecks, o);
    guest_call(ctx, PSO3_Battle_SendEventPacket_Thunk, o);
    g_w32(ctx, o + SRV_PHASE, 4);
    guest_call(ctx, PSO3_TCardServer_BroadcastRulesIfChanged_80241D94, o, 1);
    guest_call(ctx, PSO3_Battle_SendEventPacket_Thunk2, o);
    guest_call(ctx, PSO3_BattleCmdHandler_05, sp + STK_PKT05);
    guest_call(ctx, PSO3_TCardDemo_CopyRecord, sp + STK_PKT05_RECORD, g_u32(ctx, o + SRV_RULES) + RULES_BATTLE_REC);
    mem_write8(ctx, sp + STK_PKT05_FLAG, 1);
    guest_call(ctx, PSO3_ByteSwap16At2And32And16Alt6, sp + STK_PKT05);
    guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, o, sp + STK_PKT05);
    g_w32(ctx, o + SRV_VERSION_TIME, guest_call(ctx, 0x80349330u, 0));
    guest_call(ctx, PSO3_BattleCmdHandler_46, sp + STK_PKT46);
    guest_call(ctx, SDK_strncpy, sp + STK_PKT46_TEXT1, G_STR_V1_FINAL2_0_03_09_13_15_30_BY_K_TOYA, 0x40);
    guest_call(ctx, SDK_strncpy, sp + STK_PKT46_TEXT2, G_STR_APR_5_2004_15_03_57, 0x40);
    guest_call(ctx, PSO3_ByteSwap16At2And32Alt43, sp + STK_PKT46);
    guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, o, sp + STK_PKT46);
    restore(ctx, 26, keep);
    port_frame_leave(ctx, 0x240);
}
