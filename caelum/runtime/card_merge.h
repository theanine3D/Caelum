/* card_merge.h - region-independent card packs: caelum_cards.bin (pso_ep3_caelum_modkit_region_cards.md). A pack no
 * longer ships the whole card table and TextCard files of the disc it was made on; it ships only its additions, and
 * Caelum merges them into whatever region's files the game loads. Included in host.c before its hook chains.
 *
 * caelum_cards.bin (written by the Caelum Modkit, card_merge.py; little-endian):
 *     "CCMG" u16 version (1) u16 0, u32 new cards, u32 field patches, u32 text records
 *     new card:   u16 base card, u8 slot origin x3 (base ability slot 0..2 each new slot came from, 0xFF none), u8 0,
 *                 u16 0, then the 0x128-byte card record as built on the source disc (canonical PAL rules)
 *     patch:      u16 card, u16 offset, u16 size, u16 0, then size bytes padded to 4: bytes of a stock card's record
 *     text:       u16 card, u8 language ('E', 'F', 'G', 'J', 'S'), u8 0, then the 0x400-byte TextCard record
 *
 * How the game reads the two files (PAL; the same layout on all three discs):
 *   - PSO3_CardDB_LoadFromPRS 80285468 relocates PsoCardDataTbl_Base.prs into a 0x36EC0 buffer and calls
 *     PSO3_CardTable_LoadFromArray 8023D51C (r3 = the record array): it counts 0x128-byte records up to a negative
 *     type byte (+0x44) and copies each into a heap node (PSO3_CardTable_InsertNode 8023D7D4); the buffer is freed
 *     afterwards. On USA / Japan discs Caelum first converts the gameplay fields to the common PAL rules
 *     (canonical_card.c, same hook), names and the localized ability label bytes (+31 of each ability slot) stay
 *     the disc's.
 *   - PSO3_TCardPsoText2_Update 802C8E98 reads one card's 1024-byte TextCard record (file by the language word
 *     r13-0x5A04: J E G F S) into the entry's text buffer (+0x34) and calls PSO3_TCardPsoText2_SplitLines 802C92F8.
 *
 * What Caelum does with the file (otherwise nothing changes):
 *   - LoadFromArray (after the canonical conversion): the disc's records are copied into guest memory above the
 *     arena (CARDMERGE_BASE, 256 KB of the unused 1 MB lobby_ext.h shows), the patches are written into them, the new
 *     cards are appended (an id the table has already is skipped and reported), each new card's ability label bytes
 *     are taken from its base card in THIS table (the slot origins say which), the sentinel follows, and r3 points at
 *     the copy. So two discs with different texts each keep their own wording.
 *   - SplitLines: a text record of the pack for that card and the game's language replaces the one just read.
 * Gameplay data (not in pso_mod_cosmetic_file): online it is read only from a pack the server provides; a server must
 * also know the new cards to use them in battles (pso_ep3_caelum_card_server_compatibility.md).
 * Test aid: PSO_CARDMERGE_LOG=1 prints every merged card and text record. */
#ifndef PSO_CARD_MERGE_H
#define PSO_CARD_MERGE_H

#define CARDMERGE_BASE      0x81780000u          /* 256 KB: 0x81780000-0x817BFFFF */
#define CARDMERGE_SIZE      0x40000u
#define CARDMERGE_RECORD    0x128u
#define CARDMERGE_TEXT      0x400u
#define CARDMERGE_ID_LIMIT  0x2EFu               /* the save's collection range (new_cards.ID_LIMIT) */
enum { CARDMERGE_FN_LOAD = 0x8023D51Cu, CARDMERGE_FN_SPLIT = 0x802C92F8u, CARDMERGE_LANGUAGE_WORD = 0x8057C51Cu };

static u8* cardmerge_data;                       /* the file, NULL = none */
static u32 cardmerge_len, cardmerge_off, cardmerge_sum;
static u32 cardmerge_new, cardmerge_patches, cardmerge_texts;
static u32 cardmerge_new_at, cardmerge_patch_at, cardmerge_text_at;   /* offsets of each section */

static u32 cardmerge_le16(const u8* p) { return (u32)p[0] | (u32)p[1] << 8; }
static u32 cardmerge_le32(const u8* p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }

/* (re)reads caelum_cards.bin when the file the lookup finds changes; checks every section's bounds first */
static void cardmerge_read(void) {
    u32 off = 0, len = 0;
    const int found = host_fst_find_exact("caelum_cards.bin", &off, &len) && len >= 16 && len <= 4u * 1024u * 1024u;
    if (!found) off = len = 0;
    u8* data = NULL;
    u32 sum = 0;
    if (found) {
        data = (u8*)malloc(len);
        if (!data || !host_disc_read(off, data, len)) { free(data); data = NULL; off = len = 0; }
        else for (u32 i = 0; i < len; i++) sum = sum * 31u + data[i];
    }
    if (off == cardmerge_off && len == cardmerge_len && sum == cardmerge_sum) { free(data); return; }
    free(cardmerge_data);
    cardmerge_data = NULL; cardmerge_new = cardmerge_patches = cardmerge_texts = 0;
    cardmerge_off = off; cardmerge_len = len; cardmerge_sum = sum;
    if (!data) return;
    if (memcmp(data, "CCMG", 4) || cardmerge_le16(data + 4) != 1) {
        printf("  [mods] caelum_cards.bin: not a version-1 card merge file, ignored\n"); fflush(stdout);
        free(data); return;
    }
    const u32 news = cardmerge_le32(data + 8), patches = cardmerge_le32(data + 12), texts = cardmerge_le32(data + 16);
    u32 at = 20;
    const u32 new_at = at;
    if (news > 256u || (u64)at + (u64)news * (8u + CARDMERGE_RECORD) > len) goto bad;
    at += news * (8u + CARDMERGE_RECORD);
    const u32 patch_at = at;
    for (u32 i = 0; i < patches; i++) {
        if (at + 8u > len) goto bad;
        const u32 offset = cardmerge_le16(data + at + 2), size = cardmerge_le16(data + at + 4);
        if (!size || offset + size > CARDMERGE_RECORD || at + 8u + ((size + 3u) & ~3u) > len) goto bad;
        at += 8u + ((size + 3u) & ~3u);
    }
    const u32 text_at = at;
    if ((u64)at + (u64)texts * (4u + CARDMERGE_TEXT) != len) goto bad;
    cardmerge_data = data; cardmerge_new = news; cardmerge_patches = patches; cardmerge_texts = texts;
    cardmerge_new_at = new_at; cardmerge_patch_at = patch_at; cardmerge_text_at = text_at;
    printf("  [mods] caelum_cards.bin: %u new card(s), %u field patch(es), %u text record(s)\n", news, patches, texts);
    fflush(stdout);
    return;
bad:
    printf("  [mods] caelum_cards.bin: damaged (sizes do not add up), ignored\n"); fflush(stdout);
    free(data);
}

static u32 cardmerge_find(CPUState* ctx, u32 base, u32 count, u32 id) {
    for (u32 i = 0; i < count; i++)
        if (gc_read_u32(ctx, base + i * CARDMERGE_RECORD) == id) return base + i * CARDMERGE_RECORD;
    return 0;
}

/* PSO3_CardTable_LoadFromArray 8023D51C, after the canonical conversion: merge into a copy and point r3 at it */
static void cardmerge_table(CPUState* ctx) {
    cardmerge_read();
    if (!cardmerge_data || (!cardmerge_new && !cardmerge_patches)) return;
    const u32 src = ctx->gpr[3];
    if (src < GC_RAM_BASE || (u64)(src - GC_RAM_BASE) + CARDMERGE_RECORD > ctx->ram_size) return;
    u32 count = 0;
    while (count < 1000 && (s8)g_u8(ctx, src + count * CARDMERGE_RECORD + 0x44) >= 0) count++;
    if (count >= 1000 || (u64)(count + cardmerge_new + 1u) * CARDMERGE_RECORD > CARDMERGE_SIZE) {
        printf("  [mods] caelum_cards.bin: the loaded card table is not one Caelum can merge into (%u records)\n", count);
        fflush(stdout);
        return;
    }
    static int log = -1;
    if (log < 0) log = getenv("PSO_CARDMERGE_LOG") != NULL;
    u8* dst = ctx->ram + (CARDMERGE_BASE - GC_RAM_BASE);
    memcpy(dst, ctx->ram + (src - GC_RAM_BASE), (size_t)count * CARDMERGE_RECORD);
    u32 patched = 0, added = 0, skipped = 0;
    for (u32 i = 0, at = cardmerge_patch_at; i < cardmerge_patches; i++) {
        const u8* p = cardmerge_data + at;
        const u32 id = cardmerge_le16(p), offset = cardmerge_le16(p + 2), size = cardmerge_le16(p + 4);
        const u32 rec = cardmerge_find(ctx, CARDMERGE_BASE, count, id);
        if (rec) { memcpy(ctx->ram + (rec + offset - GC_RAM_BASE), p + 8, size); patched++; }
        else if (log) printf("  [cardmerge] patch for card %u: not in this table\n", id);
        at += 8u + ((size + 3u) & ~3u);
    }
    u32 total = count;
    for (u32 i = 0; i < cardmerge_new; i++) {
        const u8* p = cardmerge_data + cardmerge_new_at + i * (8u + CARDMERGE_RECORD);
        const u8* record = p + 8;
        const u32 id = (u32)record[0] << 24 | (u32)record[1] << 16 | (u32)record[2] << 8 | record[3];
        if (!id || id > CARDMERGE_ID_LIMIT || cardmerge_find(ctx, CARDMERGE_BASE, total, id) || (s8)record[0x44] < 0) {
            printf("  [mods] caelum_cards.bin: new card %u skipped (its number is taken or out of range)\n", id);
            skipped++;
            continue;
        }
        const u32 rec = CARDMERGE_BASE + total * CARDMERGE_RECORD;
        memcpy(ctx->ram + (rec - GC_RAM_BASE), record, CARDMERGE_RECORD);
        /* the localized ability label bytes (+31 of each slot) belong to this disc's base card */
        const u32 base = cardmerge_find(ctx, CARDMERGE_BASE, count, cardmerge_le16(p));
        for (u32 k = 0; base && k < 3; k++) {
            const u32 from = p[2 + k];
            if (from < 3) ctx->ram[rec + 0xC7 + k * 0x20 + 31 - GC_RAM_BASE] = ctx->ram[base + 0xC7 + from * 0x20 + 31 - GC_RAM_BASE];
        }
        if (log) printf("  [cardmerge] new card %u (base %u)\n", id, cardmerge_le16(p));
        total++; added++;
    }
    memcpy(dst + (size_t)total * CARDMERGE_RECORD, ctx->ram + (src + count * CARDMERGE_RECORD - GC_RAM_BASE), CARDMERGE_RECORD);
    ctx->gpr[3] = CARDMERGE_BASE;
    printf("  [mods] card table: %u disc card(s) + %u new, %u patched%s (caelum_cards.bin)\n", count, added, patched,
           skipped ? ", some new cards skipped" : "");
    fflush(stdout);
}

/* PSO3_TCardPsoText2_SplitLines 802C92F8 (r3 = the text entry: +0 card, +0x34 the 0x400 text just read) */
static void cardmerge_text(CPUState* ctx) {
    cardmerge_read();
    static int log = -1;
    if (log < 0) log = getenv("PSO_CARDMERGE_LOG") != NULL;
    if (log) { printf("  [cardmerge] text read: card %u, language %u\n", gc_read_u32(ctx, ctx->gpr[3]), gc_read_u32(ctx, CARDMERGE_LANGUAGE_WORD)); fflush(stdout); }
    if (!cardmerge_data || !cardmerge_texts) return;
    const u32 entry = ctx->gpr[3];
    if (entry < GC_RAM_BASE || (u64)(entry - GC_RAM_BASE) + 0x34u + CARDMERGE_TEXT > ctx->ram_size) return;
    const u32 id = gc_read_u32(ctx, entry), language = gc_read_u32(ctx, CARDMERGE_LANGUAGE_WORD);
    static const char letters[] = "JEGFS";
    if (language > 4) return;
    for (u32 i = 0; i < cardmerge_texts; i++) {
        const u8* p = cardmerge_data + cardmerge_text_at + i * (4u + CARDMERGE_TEXT);
        if (cardmerge_le16(p) != id || p[2] != (u8)letters[language]) continue;
        memcpy(ctx->ram + (entry + 0x34 - GC_RAM_BASE), p + 4, CARDMERGE_TEXT);
        if (log) { printf("  [cardmerge] text of card %u (%c) from caelum_cards.bin\n", id, letters[language]); fflush(stdout); }
        return;
    }
}

static bool card_merge_call(CPUState* ctx, u32 address) {
    if (address == CARDMERGE_FN_SPLIT) cardmerge_text(ctx);   /* the text is replaced; the original splits it */
    return false;
}
#endif
