/* sc_weapons.h - Story Characters' default weapons: caelum_sc_weapons.txt (pso_ep3_caelum_sc_weapons.md). Included in
 * host.c before its hook chains.
 *
 * Where the game takes them from (PAL code, which Caelum runs for every region):
 *   - PSO3_TCFigureHumor_SetEquipVisualForCard 801FFD2C (vtable 80470D44, ported port_TCFigureHumor_SetEquipVisualForCard; r4 = the
 *     figure's equip visual block, r5 = the card reference, s16 card at +8): the card (CardRef_ToCardId 801E9C00,
 *     then TableC34_LookupPair 801E9A58: the game's pairs and caelum_card_alias.txt) is looked up in the card table.
 *     A Hunters Story Character (type 0 at +0x44) gets an empty weapon slot; any other card by class +0x96 in one of
 *     three DOL tables {card, code}: weapons 8041688C (217 pairs, slot 0, code), shields 80416F54 (slot 1) and mags
 *     80416FDC (slot 2). The 12 Arkz Story Characters with a weapon are in the weapon table next to the item cards
 *     (Endu 278 -> 0x8F, the code of Flowen's Sword 356). EquipVisual_SetSlot 80209998(block, slot, code, card)
 *     stores code at block + 4 * slot and the card at block + 0x14 + 4 * slot; returns 1 when a slot was set.
 *   - PSO3_TCFigureHumor_GetEquipVisualForCard 80200478 (vtable 80470D28; r3 = figure, r4 = card data, card at +6,
 *     count at +0x1C): the weapon code of a card for the figure (card < 9: 0, otherwise the weapon table).
 *
 * caelum_sc_weapons.txt (written by the Caelum Modkit, sc_weapons.py), one line per Story Character, '#' comments:
 *     <Story Character card> <weapon item card>    the item card's weapon code (weapon table; an item card of the
 *                                                  pack's own uses its alias' code)
 *     <Story Character card> none                  no weapon
 *     <Story Character card> code=<hex>            a raw weapon code ((variant << 16) | weapon), for items with no card
 *     <Story Character card> default               the game's own weapon (a line that only sets "solid")
 *   and after any of them, optionally, the word "solid": the character's items are drawn with their own materials,
 *   without the hologram look an Arkz Story Character's items get in battle (sc_holo_call below). Cosmetic only.
 * A listed card replaces both functions: Set stores the code in slot 0 and returns 1, Get returns the code. The
 * card is matched before and after the alias (so a new Story Character made from Endu follows Endu's line unless it
 * has its own). Unlisted cards run the game's code. Battle rules are not touched (the weapon is the figure's look and
 * the pose / attack set picked from it); the file is found like every other pack file (host_fst_find_exact).
 * Test aid: PSO_SCWEAPON_LOG=1 prints each override the first time it is used (and when its code changes). */
#ifndef PSO_SC_WEAPONS_H
#define PSO_SC_WEAPONS_H

#define SCWEAPON_MAX 1000
enum {
    SCWEAPON_FN_SET = 0x801FFD2Cu, SCWEAPON_FN_GET = 0x80200478u, SCWEAPON_FN_CARDREF = 0x801E9C00u,
    SCWEAPON_FN_PAIR = 0x801E9A58u, SCWEAPON_FN_SLOT = 0x80209998u,
    SCWEAPON_TABLE = 0x8041688Cu, SCWEAPON_TABLE_COUNT = 0xD9
};

/* per card: 0 = not listed, 1 = item card (scweapon_item), 2 = none, 3 = raw code (scweapon_code), 4 = the game's */
static u8 scweapon_kind[SCWEAPON_MAX];
static u8 scweapon_solid[SCWEAPON_MAX];   /* 1: no hologram on this character's items ("solid") */
static s16 scweapon_item[SCWEAPON_MAX];
static u32 scweapon_code[SCWEAPON_MAX];
static u32 scweapon_file_off, scweapon_file_len, scweapon_file_sum;
static int scweapon_lines;

/* (re)reads caelum_sc_weapons.txt when the file the lookup finds changes */
static void scweapon_read(void) {
    u32 off = 0, len = 0, sum = 0;
    char* text = NULL;
    const int found = host_fst_find_exact("caelum_sc_weapons.txt", &off, &len) && len && len <= 64u * 1024u;
    if (!found) off = len = 0;
    if (found) {
        text = (char*)malloc(len + 1);
        if (!text || !host_disc_read(off, text, len)) { free(text); text = NULL; off = len = 0; }
        else { text[len] = 0; for (u32 i = 0; i < len; i++) sum = sum * 31u + (u8)text[i]; }
    }
    if (off == scweapon_file_off && len == scweapon_file_len && sum == scweapon_file_sum) { free(text); return; }
    scweapon_file_off = off; scweapon_file_len = len; scweapon_file_sum = sum;
    memset(scweapon_kind, 0, sizeof scweapon_kind);
    memset(scweapon_solid, 0, sizeof scweapon_solid);
    scweapon_lines = 0;
    if (!text) return;
    for (char* line = strtok(text, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        while (*line == ' ' || *line == '\t') line++;
        if (!*line || *line == '#') continue;
        music_ext_trim(line);
        char* end;
        const long card = strtol(line, &end, 10);
        int ok = card > 0 && card < SCWEAPON_MAX && (*end == ' ' || *end == '\t') && !scweapon_kind[card];
        if (ok) {
            while (*end == ' ' || *end == '\t') end++;
            /* an optional last word "solid" (no hologram), separated by spaces or tabs */
            char* last = end + strlen(end);
            while (last > end && last[-1] != ' ' && last[-1] != '\t') last--;
            if (last > end && !strcmp(last, "solid")) {
                scweapon_solid[card] = 1;
                char* cut = last;
                while (cut > end && (cut[-1] == ' ' || cut[-1] == '\t')) cut--;
                *cut = 0;
            }
            if (!strcmp(end, "default")) scweapon_kind[card] = 4;
            else if (!strcmp(end, "none")) scweapon_kind[card] = 2;
            else if (!strncmp(end, "code=", 5)) {
                char* e2;
                const unsigned long code = strtoul(end + 5, &e2, 16);
                ok = end[5] && !*e2 && code > 0 && code <= 0xFFFFFFu;
                if (ok) { scweapon_kind[card] = 3; scweapon_code[card] = (u32)code; }
            } else {
                char* e2;
                const long item = strtol(end, &e2, 10);
                ok = *end && !*e2 && item > 0 && item < SCWEAPON_MAX;
                if (ok) { scweapon_kind[card] = 1; scweapon_item[card] = (s16)item; }
            }
        }
        if (!ok) { if (card > 0 && card < SCWEAPON_MAX && !scweapon_kind[card]) scweapon_solid[card] = 0;
                   printf("  [mods] caelum_sc_weapons.txt: skipped \"%.60s\"\n", line); continue; }
        scweapon_lines++;
    }
    free(text);
    printf("  [mods] caelum_sc_weapons.txt: %d Story Character weapon(s)\n", scweapon_lines);
    fflush(stdout);
}

/* PSO3_TableC34_LookupPair(card, &out): the paired card or the card itself. The out word sits in a frame made below
 * r1 (the callee saves its LR at r1 + 4 of that frame, the s16 lives at + 0x10). Registers are kept. */
static int scweapon_pair(CPUState* ctx, int card) {
    u32 saved[32];
    memcpy(saved, ctx->gpr, sizeof saved);
    const u32 lr = ctx->lr;
    ctx->gpr[1] -= 0x40;
    const u32 out = ctx->gpr[1] + 0x10;
    g_w16(ctx, out, (u16)card);
    const u32 found = guest_call(ctx, SCWEAPON_FN_PAIR, (u32)card, out);
    const int pair = found ? (int)(s16)g_u16(ctx, out) : card;
    memcpy(ctx->gpr, saved, sizeof saved);
    ctx->lr = lr;
    return pair;
}

static int scweapon_table_code(CPUState* ctx, int item, u32* code) {
    for (u32 i = 0; i < SCWEAPON_TABLE_COUNT; i++)
        if ((s32)gc_read_u32(ctx, SCWEAPON_TABLE + 8u * i) == item) { *code = gc_read_u32(ctx, SCWEAPON_TABLE + 8u * i + 4); return 1; }
    return 0;
}

/* the override for this card (before or after its alias): 1 and *code set, or 0 = run the game's code */
static int scweapon_lookup(CPUState* ctx, int card, u32* code) {
    if (!scweapon_lines) return 0;
    int listed = card > 0 && card < SCWEAPON_MAX && scweapon_kind[card] ? card : 0;
    if (!listed) {
        const int pair = scweapon_pair(ctx, card);
        if (pair != card && pair > 0 && pair < SCWEAPON_MAX && scweapon_kind[pair]) listed = pair;
    }
    if (!listed) return 0;
    switch (scweapon_kind[listed]) {
    case 4: return 0;                           /* "default": the game's weapon (the line only sets "solid") */
    case 2: *code = 0; return 1;
    case 3: *code = scweapon_code[listed]; return 1;
    default: {
        const int item = scweapon_item[listed];
        if (scweapon_table_code(ctx, item, code)) return 1;
        const int pair = scweapon_pair(ctx, item);
        if (pair != item && scweapon_table_code(ctx, pair, code)) return 1;
        static int warned[SCWEAPON_MAX];
        if (!warned[listed]) {
            warned[listed] = 1;
            printf("  [mods] caelum_sc_weapons.txt: card %d is not a weapon item card, card %d keeps its weapon\n", item, listed);
            fflush(stdout);
        }
        return 0;
    }
    }
}

static bool sc_weapons_call(CPUState* ctx, u32 address) {
    if (address != SCWEAPON_FN_SET && address != SCWEAPON_FN_GET) return false;
    static int log = -1;
    if (log < 0) log = getenv("PSO_SCWEAPON_LOG") != NULL;
    const u32 ret = ctx->lr & ~3u;
    u32 code = 0;
    if (address == SCWEAPON_FN_SET) {
        static u32 calls;
        if (!(calls++ & 255u)) scweapon_read();   /* Set runs for every figure every frame: look for a changed file now and then */
        if (!scweapon_lines) return false;
        const u32 block = ctx->gpr[4], ref = ctx->gpr[5];
        const s16 ref_card = (s16)g_u16(ctx, ref + 8);
        u32 saved[32];
        memcpy(saved, ctx->gpr, sizeof saved);
        const u32 lr = ctx->lr;
        const int card = (int)guest_call(ctx, SCWEAPON_FN_CARDREF, (u32)(s32)ref_card);
        memcpy(ctx->gpr, saved, sizeof saved);
        ctx->lr = lr;
        if (!scweapon_lookup(ctx, card, &code)) return false;
        guest_call(ctx, SCWEAPON_FN_SLOT, block, 0, code, (u32)(s32)ref_card);
        memcpy(ctx->gpr, saved, sizeof saved);
        ctx->gpr[3] = 1;
        ctx->lr = lr;
        ctx->pc = ret;
        static u32 logged[SCWEAPON_MAX];
        if (log && card > 0 && card < SCWEAPON_MAX && logged[card] != code + 1u) {
            logged[card] = code + 1u;
            printf("  [scweapon] card %d: weapon code 0x%X (set)\n", card, code); fflush(stdout);
        }
        return true;
    }
    if (!scweapon_lines) return false;
    const u32 data = ctx->gpr[4];
    if (!data || (s8)g_u8(ctx, data + 0x1C) < 1) return false;
    const int card = (int)(s16)g_u16(ctx, data + 6);
    if (!scweapon_lookup(ctx, card, &code)) return false;
    ctx->gpr[3] = code;
    ctx->pc = ret;
    static u32 logged_get[SCWEAPON_MAX];
    if (log && card > 0 && card < SCWEAPON_MAX && logged_get[card] != code + 1u) {
        logged_get[card] = code + 1u;
        printf("  [scweapon] card %d: weapon code 0x%X (get)\n", card, code); fflush(stdout);
    }
    return true;
}

/* Investigation aid (2026-11-23, Arkz weapons' hologram look). CardFigure_BeginOverlayDraw 80211570 is called by
 * every equipped-item draw (TItemEquip_DrawModel 8007B7EC and four other item draws) after TCFigure_BeginBoneCapture
 * stored the figure at r13-0x452C and the node at r13-0x6DE8. It looks up the figure's battle slot
 * (GetBattleSlotEntry 802109C8(figure, node); record at slot + 0xD8: kind +4, card +6) and, when kind is 1 or the
 * card is in the pair table 0x80414C34, projects the "fujiyaji" texture onto the model through extra TEV stages
 * (the hologram look); CardFigure_EndOverlayDraw 802110C4 undoes it. Both do nothing when the figure is 0, and End
 * clears figure and node afterwards in any case.
 * A card marked "solid" in caelum_sc_weapons.txt (before or after its alias, as the weapon lines) gets the figure
 * cleared on entry, so its items are drawn with their own materials (no hologram, no overlay marker capture).
 *   PSO_SCHOLO_LOG=1        prints each (kind, card) the overlay sees, once.
 *   PSO_TEST_SOLID=<cards>  test switch, the same for these cards (decimal, ',' separated). */
static bool sc_holo_call(CPUState* ctx, u32 address) {
    if (address != 0x80211570u) return false;
    static int log = -1;
    static char solid[256];
    if (log < 0) {
        log = getenv("PSO_SCHOLO_LOG") != NULL;
        const char* s = getenv("PSO_TEST_SOLID");
        snprintf(solid, sizeof solid, ",%s,", s ? s : "");
    }
    if (!log && solid[1] == ',' && !scweapon_lines) return false;
    const u32 figure = gc_read_u32(ctx, ctx->gpr[13] - 0x452Cu);
    const s16 node = (s16)(gc_read_u32(ctx, (ctx->gpr[13] - 0x6DE8u) & ~3u) >> (((ctx->gpr[13] - 0x6DE8u) & 2u) ? 0 : 16));
    if (!figure || node == -1) return false;
    u32 saved[32];
    memcpy(saved, ctx->gpr, sizeof saved);
    const u32 saved_lr = ctx->lr, saved_ctr = ctx->ctr;
    const u32 args[2] = { figure, (u32)(s32)node };
    const u32 slot = host_guest_call(ctx, 0x802109C8u, 2, args);           /* GetBattleSlotEntry */
    memcpy(ctx->gpr, saved, sizeof saved);
    ctx->lr = saved_lr; ctx->ctr = saved_ctr;
    if (!slot || slot < GC_RAM_BASE || (u64)(slot - GC_RAM_BASE) + 0x100u > ctx->ram_size) return false;
    const u32 word = gc_read_u32(ctx, slot + 0xD8u + 4u);
    const int kind = (s16)(word >> 16), card = (s16)(word & 0xFFFFu);
    if (log) {
        static int seen[64][2], seen_n;
        int known = 0;
        for (int i = 0; i < seen_n; i++) if (seen[i][0] == kind && seen[i][1] == card) known = 1;
        if (!known && seen_n < 64) {
            seen[seen_n][0] = kind; seen[seen_n][1] = card; seen_n++;
            printf("  [scholo] overlay: figure %08X node %d slot %08X kind %d card %d\n", figure, node, slot, kind, card);
            fflush(stdout);
        }
    }
    char key[16];
    snprintf(key, sizeof key, ",%d,", card);
    int clear = strstr(solid, key) != NULL;
    if (!clear && scweapon_lines && card > 0 && card < SCWEAPON_MAX) {
        clear = scweapon_solid[card];
        if (!clear && !scweapon_kind[card]) {       /* unlisted: the card it borrows from (a new Story Character) */
            const int pair = scweapon_pair(ctx, card);
            clear = pair != card && pair > 0 && pair < SCWEAPON_MAX && scweapon_solid[pair];
        }
    }
    if (clear) gc_write_u32(ctx, ctx->gpr[13] - 0x452Cu, 0);   /* the original then skips the overlay */
    return false;
}
#endif
