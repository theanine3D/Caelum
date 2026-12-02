/* city_ext.h - a story chapter's offline city from new scene files: caelum_cities.txt (the lobby data-file system of
 * lobby_ext.h, applied to area 0; pso_ep3_caelum_data_file_extensions.md section 9). Included after lobby_ext.h.
 *
 * caelum_cities.txt: one "<side> <chapter> <scene stem>" per line ('#' comments), for example
 *     H 23 map_city03
 * side H (Hunters) or A (Arkz); chapter 1..99, the chapter's number (its file is hero_<n>.bin / dark_<n>.bin, so a
 * Modkit New Chapter works as well as a stock one); scene stem up to 20 characters [A-Za-z0-9_]. The pack holds the
 * stem's scene files under the city's names: Scene/<stem>.gvm, <stem>_00n.rel, _00c.rel, _00.tam, _00i.bin,
 * _00s.gj, _00s.gvm (and _00s.njm when the template city has one), plus <stem>d.dat. A line whose Scene/<stem>_00n.rel
 * is not served is skipped.
 *
 * How the game picks the city (PAL): PSO3_Scenario_CreateChapterObject 802D2C80 ends with
 * 8011FDB4(area 0, side) (side 0 Hunters city map_city00, 1 Arkz map_city01, 2 the alternate Hunters city
 * map_city02, from the chapter descriptor's flag 0x10000). The scene files are named from area 0's map-name list
 * (descriptor 0x804557F0 = {0x80455698, 3}: pairs {"map_city0N", "map_city0N_00"}, read through
 * PSO3_Area_GetMapFileList 801200E8 by every scene loader).
 *
 * What Caelum does: at that 8011FDB4(0, side) call it looks up the current chapter (DeckID_Get 0x2E / 0x2F + 1, side
 * from r13-0x4408). For a listed chapter it points area 0's descriptor at a copy of the list (in the guest memory
 * lobby_ext.h reserves, after the lobby lists) whose entry `side` names the new stem; any other chapter gets the stock
 * list back. The map number stays the chapter's own (0, 1 or 2), so everything the game keys by the map number - the
 * lights and fog, music, NPCs and the scenario's placements - is the city the chapter would have used.
 * The SET descriptor is copied separately, preserving both variants and replacing only their door/object name
 * (+8) when <stem>d.dat is served; old packs retain their stock placement set. The descriptor is checked again before every area-0
 * map lookup, so a loaded save state gets the list back. Without the file nothing changes. */
#ifndef PSO_CITY_EXT_H
#define PSO_CITY_EXT_H

#define CITY_EXT_BASE   (CAELUM_GUEST_RESERVE + 0x2000u)   /* after the lobby lists (0x0000-0x1FFF) */
#define CITY_EXT_LIST   (CITY_EXT_BASE + 0x00u)            /* 3 x {name, name} */
#define CITY_EXT_NAME0  (CITY_EXT_BASE + 0x40u)            /* "<stem>" (32 bytes) */
#define CITY_EXT_NAME1  (CITY_EXT_BASE + 0x60u)            /* "<stem>_00" (32 bytes) */
#define CITY_EXT_SETS   (CITY_EXT_BASE + 0x80u)            /* 3 x {triple, count} */
#define CITY_EXT_TRIPLES (CITY_EXT_BASE + 0xA0u)          /* 3 maps x 2 variants x {NPC, objects, doors} */
#define CITY_EXT_MAX    64
enum {
    CITY_SET_DESC = 0x80455E00u, CITY_SET_LIST = 0x80455A8Cu,
    CITY_MAP_DESC = 0x804557F0u, CITY_MAP_LIST = 0x80455698u, CITY_STOCK_MAPS = 3,
    CITY_FN_SET_AREA = 0x8011FDB4u, CITY_FN_DECKID_GET = 0x80296C3Cu, CITY_FN_STORY_ACTIVE = 0x802CC034u,
    CITY_SIDE_WORD = 0x8057DB18u   /* r13-0x4408: 0 Hunters, else Arkz */
};

typedef struct { int side, chapter; char stem[24]; } CityExt;
static CityExt city_ext[CITY_EXT_MAX];
static int city_ext_count;
static u32 city_ext_file_off, city_ext_file_len, city_ext_file_sum;
static int city_ext_active = -1;        /* index into city_ext of the list installed now, -1 = stock */
static int city_ext_active_map;         /* the map entry it replaces */

static void city_ext_read(void) {
    u32 off = 0, len = 0;
    const int found = host_fst_find_exact("caelum_cities.txt", &off, &len) && len && len <= 65536;
    char* text = NULL;
    u32 sum = 0;
    if (found) {
        text = (char*)malloc(len + 1);
        if (!text || !host_disc_read(off, text, len)) { free(text); text = NULL; }
        else { text[len] = 0; for (u32 i = 0; i < len; i++) sum = sum * 31u + (u8)text[i]; }
    }
    if ((text ? off : 0) == city_ext_file_off && (text ? len : 0) == city_ext_file_len && sum == city_ext_file_sum) {
        free(text);
        return;
    }
    city_ext_file_off = text ? off : 0; city_ext_file_len = text ? len : 0; city_ext_file_sum = sum;
    city_ext_count = 0;
    if (!text) return;
    for (char* line = strtok(text, "\r\n"); line && city_ext_count < CITY_EXT_MAX; line = strtok(NULL, "\r\n")) {
        while (*line == ' ' || *line == '\t') line++;
        if (!*line || *line == '#') continue;
        char side = 0, stem[64] = "";
        int chapter = 0;
        if (sscanf(line, " %c %d %63s", &side, &chapter, stem) != 3 || (toupper((unsigned char)side) != 'H' &&
            toupper((unsigned char)side) != 'A') || chapter < 1 || chapter > 99 || !lobby_ext_stem_ok(stem) || strlen(stem) > 20) {
            printf("  [mods] caelum_cities.txt: skipped \"%.60s\"\n", line);
            continue;
        }
        if (!lobby_ext_has("Scene", stem, "_00n.rel")) {
            printf("  [mods] caelum_cities.txt: %c%d: Scene/%s_00n.rel is not in an active modpack\n", side, chapter, stem);
            continue;
        }
        CityExt* e = &city_ext[city_ext_count++];
        e->side = toupper((unsigned char)side) == 'A';
        e->chapter = chapter;
        snprintf(e->stem, sizeof e->stem, "%s", stem);
    }
    free(text);
    printf("  [mods] caelum_cities.txt: %d chapter city(s)\n", city_ext_count);
    fflush(stdout);
}

/* Only replace the door/object placement name (+8 in the name triple). Chapter NPC/object sets still
 * belong to the chapter. Missing custom .dat keeps the stock set for older packs. */
static void city_ext_put_sets(CPUState* ctx) {
    char path[40];
    u32 off = 0, len = 0;
    if (city_ext_active >= 0) snprintf(path, sizeof path, "%sd.dat", city_ext[city_ext_active].stem);
    if (city_ext_active < 0 || !host_fst_find_exact(path, &off, &len) || !len) {
        gc_write_u32(ctx, CITY_SET_DESC, CITY_SET_LIST);
        gc_write_u32(ctx, CITY_SET_DESC + 4, CITY_STOCK_MAPS);
        return;
    }
    for (u32 m = 0; m < CITY_STOCK_MAPS; m++) {
        const u32 stock = gc_read_u32(ctx, CITY_SET_LIST + 8 * m);
        const u32 triple = CITY_EXT_TRIPLES + 24 * m;
        /* Both stock city variants use the same door file; preserve both triples and their count. */
        for (u32 variant = 0; variant < 2; variant++)
            for (u32 k = 0; k < 3; k++)
                gc_write_u32(ctx, triple + 12 * variant + 4 * k, (int)m == city_ext_active_map && k == 2 ?
                             CITY_EXT_NAME0 : gc_read_u32(ctx, stock + 12 * variant + 4 * k));
        gc_write_u32(ctx, CITY_EXT_SETS + 8 * m, triple);
        gc_write_u32(ctx, CITY_EXT_SETS + 8 * m + 4, gc_read_u32(ctx, CITY_SET_LIST + 8 * m + 4));
    }
    gc_write_u32(ctx, CITY_SET_DESC, CITY_EXT_SETS);
    gc_write_u32(ctx, CITY_SET_DESC + 4, CITY_STOCK_MAPS);
}

/* the list for entry `active` (or the stock one for -1) into area 0's descriptor */
static void city_ext_put_list(CPUState* ctx) {
    city_ext_put_sets(ctx);
    if (city_ext_active < 0) {
        if (gc_read_u32(ctx, CITY_MAP_DESC) != CITY_MAP_LIST) {
            gc_write_u32(ctx, CITY_MAP_DESC, CITY_MAP_LIST); gc_write_u32(ctx, CITY_MAP_DESC + 4, CITY_STOCK_MAPS);
        }
        return;
    }
    char name[32];
    lobby_ext_put(ctx, CITY_EXT_NAME0, city_ext[city_ext_active].stem, 32);
    snprintf(name, sizeof name, "%s_00", city_ext[city_ext_active].stem);
    lobby_ext_put(ctx, CITY_EXT_NAME1, name, 32);
    for (u32 m = 0; m < CITY_STOCK_MAPS; m++) {
        const int own = (int)m == city_ext_active_map;
        gc_write_u32(ctx, CITY_EXT_LIST + 8 * m, own ? CITY_EXT_NAME0 : gc_read_u32(ctx, CITY_MAP_LIST + 8 * m));
        gc_write_u32(ctx, CITY_EXT_LIST + 8 * m + 4, own ? CITY_EXT_NAME1 : gc_read_u32(ctx, CITY_MAP_LIST + 8 * m + 4));
    }
    gc_write_u32(ctx, CITY_MAP_DESC, CITY_EXT_LIST); gc_write_u32(ctx, CITY_MAP_DESC + 4, CITY_STOCK_MAPS);
}

/* 8011FDB4(0, map) from the chapter object: pick the list for the current chapter. The guest calls below run with
 * every register saved: the original runs after this hook with its own arguments. */
static void city_ext_chapter(CPUState* ctx, u32 map) {
    city_ext_read();
    int pick = -1, side = 0, chapter = 0;
    if (city_ext_count && map < CITY_STOCK_MAPS) {
        u32 gpr[32], lr = ctx->lr, ctr = ctx->ctr, cr = ctx->cr, xer = ctx->xer, pc = ctx->pc, fpscr = ctx->fpscr;
        f64 fpr[32], ps1[32];
        memcpy(gpr, ctx->gpr, sizeof gpr); memcpy(fpr, ctx->fpr, sizeof fpr); memcpy(ps1, ctx->ps1, sizeof ps1);
        if (host_guest_call(ctx, CITY_FN_STORY_ACTIVE, 0, NULL)) {
            side = gc_read_u32(ctx, CITY_SIDE_WORD) != 0;
            const u32 a[1] = { side ? 0x2Fu : 0x2Eu };
            chapter = (int)host_guest_call(ctx, CITY_FN_DECKID_GET, 1, a) + 1;
        }
        memcpy(ctx->gpr, gpr, sizeof gpr); memcpy(ctx->fpr, fpr, sizeof fpr); memcpy(ctx->ps1, ps1, sizeof ps1);
        ctx->fpscr = fpscr; ctx->lr = lr; ctx->ctr = ctr; ctx->cr = cr; ctx->xer = xer; ctx->pc = pc;
        for (int i = 0; i < city_ext_count && pick < 0; i++)
            if (chapter && city_ext[i].side == side && city_ext[i].chapter == chapter) pick = i;
    }
    if (pick != city_ext_active || (pick >= 0 && (int)map != city_ext_active_map)) {
        if (pick >= 0)
            printf("  [mods] city: %s chapter %d loads Scene/%s (map %u's entry; caelum_cities.txt)\n",
                   side ? "Arkz" : "Hunters", chapter, city_ext[pick].stem, map);
        else if (city_ext_active >= 0)
            printf("  [mods] city: stock city list (map %u)\n", map);
        fflush(stdout);
    }
    city_ext_active = pick; city_ext_active_map = (int)map;
    city_ext_put_list(ctx);
}

static bool city_ext_call(CPUState* ctx, u32 address) {
    if (address == CITY_FN_SET_AREA && ctx->gpr[3] == 0) {
        city_ext_chapter(ctx, ctx->gpr[4]);
        return false;
    }
    if (address == 0x801258E8u && ctx->gpr[3] == 0)
        city_ext_put_list(ctx);   /* door loader: refresh after save-state restore or pack availability changes */
    if (address == LOBBY_FN_GET_MAP_FILE_LIST && ctx->gpr[3] == 0 && city_ext_active >= 0 &&
        gc_read_u32(ctx, CITY_MAP_DESC) != CITY_EXT_LIST)
        city_ext_put_list(ctx);   /* a loaded save state: the list back */
    return false;
}
#endif
