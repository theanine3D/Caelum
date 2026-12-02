/* lobby_ext.h - extra online lobbies from a modpack: caelum_lobbies.txt (pso_ep3_caelum_data_file_extensions.md,
 * sections 5 and 6). Included after host_guest_call, host_fst_find_exact and the GC memory helpers in host.c.
 *
 * caelum_lobbies.txt: one "<lobby number> <scene stem> <based-on map> <name>" per line ('#' comments), for example
 *     20 map_cardlobby06 15 Lobby C6
 * lobby number 20..63; scene stem the base name of the scene files (Scene/<stem>n.rel, c.rel, .gvm, .tam, s.gj,
 * s.gvm, s.njm; SET/<stem>o.dat optional); based-on map 0..19, a stock lobby whose object set (SET file) the new
 * lobby uses when the pack has none; name the teleporter menu text (up to 40 characters, the rest of the line).
 *
 * How the game picks a lobby scene (PAL, step 1 of the doc): the server's join packet (0x67) carries the lobby
 * number; PSO3_Lobby_Start 80094794 stores it as the area-15 map number (r13-0x597C). The scene files are named from
 * the map-name list of area 15 (descriptor 0x80455868 = {0x80455750, 20}, read through PSO3_Area_GetMapFileList
 * 801200E8), the object set from the SET-name list (descriptor 0x80455E78 = {0x80455D60, 20} in the table at
 * 0x80455E00, r13-0x52F0). Every other reader of the map number decides by range, so maps from 20 behave as card
 * lobbies. The lobby number is also the index of the lobby in the server's lobby list (0x83): the teleporter's item
 * ids and PSO3_Lobby_RefreshAndChange (0x84 with entry n of the list) use it.
 *
 * What Caelum does:
 *   - writes longer area-15 lists (the 20 stock entries + the pack's maps) into guest memory it reserves above the
 *     OS arena (CAELUM_GUEST_RESERVE) and points both descriptors at them (checked again before every area-15
 *     map lookup and every lobby join, so a loaded save state gets them back);
 *   - 0x83 (PSO3_NetRcv_83_LobbyList 800F6CF0): the client keeps 20 entries as before (its array has room for 21
 *     and the handler's copy for 21); entries 20.. of a longer list are kept by the host;
 *   - 0x84 (PSO3_Net_Snd84_ChangeLobby 800F55E0) for index 20..: sends the host's entry;
 *   - the teleporter menu (PSO3_TObjWarpLobby_OpenDestMenu 800C486C) gets one item per pack lobby that the server
 *     listed, after the five Episode III lobbies.
 * Without caelum_lobbies.txt, or with a server that lists 20 lobbies, nothing changes.
 * Test aids: PSO_LOBBY_TEST_FORCE=<n> joins map n whatever the server sends; PSO_LOBBY_TEST_LIST=1 makes up list
 * entries 20.. for the pack's lobbies (copies of entry 19) when the server lists only 20. */
#ifndef PSO_LOBBY_EXT_H
#define PSO_LOBBY_EXT_H
#include <ctype.h>

/* 64 KB of guest RAM that the game never uses: OSInit sets ArenaHi to 0x81700000 when the boot info leaves it 0
 * (main.c), and no game code addresses 0x81700000-0x817FFFFF. The lobby lists use the first 8 KB. */
#define CAELUM_GUEST_RESERVE 0x817F0000u
#define LOBBY_EXT_BASE     CAELUM_GUEST_RESERVE
#define LOBBY_EXT_MAPS     (LOBBY_EXT_BASE + 0x0000u)   /* 64 x {name, name} */
#define LOBBY_EXT_SETS     (LOBBY_EXT_BASE + 0x0200u)   /* 64 x {name triple, 1} */
#define LOBBY_EXT_TRIPLES  (LOBBY_EXT_BASE + 0x0400u)   /* 64 x 3 names */
#define LOBBY_EXT_STEMS    (LOBBY_EXT_BASE + 0x0800u)   /* 64 x 32 bytes */
#define LOBBY_EXT_NAMES    (LOBBY_EXT_BASE + 0x1000u)   /* 64 x 48 bytes */
#define LOBBY_EXT_MAX      64
#define LOBBY_STOCK_MAPS   20

enum {
    LOBBY_MAP_DESC = 0x80455868u, LOBBY_MAP_LIST = 0x80455750u,   /* area 15 of 0x804557F0 */
    LOBBY_SET_DESC = 0x80455E78u, LOBBY_SET_LIST = 0x80455D60u,   /* area 15 of 0x80455E00 */
    LOBBY_FN_GET_MAP_FILE_LIST = 0x801200E8u, LOBBY_FN_START = 0x80094794u, LOBBY_FN_RCV_83 = 0x800F6CF0u,
    LOBBY_FN_SND_84 = 0x800F55E0u, LOBBY_FN_OPEN_DEST_MENU = 0x800C486Cu,
    LOBBY_SESSION_CONNECTED = 0x3910, LOBBY_SESSION_ENTRIES = 0x4BA8
};

typedef struct { int used, base; char stem[32], name[48]; } LobbyExt;
static LobbyExt lobby_ext[LOBBY_EXT_MAX];
static int lobby_ext_top;                       /* highest pack lobby number + 1, 0 = none */
static u32 lobby_ext_file_off, lobby_ext_file_len, lobby_ext_file_sum;
static u8 lobby_ext_entry[LOBBY_EXT_MAX][12];   /* the server's list entries 20.. (wire bytes) */
static int lobby_ext_listed;                    /* entries in the server's last list */

static int lobby_ext_stem_ok(const char* s) {
    const size_t n = strlen(s);
    if (n < 3 || n > 23) return 0;
    for (size_t i = 0; i < n; i++) if (!(isalnum((unsigned char)s[i]) || s[i] == '_')) return 0;
    return 1;
}

static int lobby_ext_has(const char* dir, const char* stem, const char* suffix) {
    char path[64];
    u32 off = 0, len = 0;
    snprintf(path, sizeof path, "%s/%s%s", dir, stem, suffix);
    return host_fst_find_exact(path, &off, &len) && len;
}

/* (re)reads caelum_lobbies.txt when the file the lookup finds changes (packs come and go with the online mode and
 * the server's pack list); returns 1 when the table changed */
static int lobby_ext_read(void) {
    u32 off = 0, len = 0;
    const int found = host_fst_find_exact("caelum_lobbies.txt", &off, &len) && len && len <= 65536;
    char* text = NULL;
    u32 sum = 0;
    if (found) {
        text = (char*)malloc(len + 1);
        if (!text || !host_disc_read(off, text, len)) { free(text); text = NULL; }
        else { text[len] = 0; for (u32 i = 0; i < len; i++) sum = sum * 31u + (u8)text[i]; }
    }
    if ((text ? off : 0) == lobby_ext_file_off && (text ? len : 0) == lobby_ext_file_len && sum == lobby_ext_file_sum) {
        free(text);
        return 0;
    }
    lobby_ext_file_off = text ? off : 0; lobby_ext_file_len = text ? len : 0; lobby_ext_file_sum = sum;
    memset(lobby_ext, 0, sizeof lobby_ext);
    lobby_ext_top = 0;
    if (!text) return 1;
    int count = 0;
    for (char* line = strtok(text, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        while (*line == ' ' || *line == '\t') line++;
        if (!*line || *line == '#') continue;
        int number = -1, base = -1, used = 0;
        char stem[64] = "";
        if (sscanf(line, "%d %63s %d %n", &number, stem, &base, &used) < 3 || !used || number < LOBBY_STOCK_MAPS ||
            number >= LOBBY_EXT_MAX || base < 0 || base >= LOBBY_STOCK_MAPS || !lobby_ext_stem_ok(stem)) {
            printf("  [mods] caelum_lobbies.txt: skipped \"%.60s\"\n", line);
            continue;
        }
        if (!lobby_ext_has("Scene", stem, "n.rel")) {
            printf("  [mods] caelum_lobbies.txt: lobby %d: Scene/%sn.rel is not in an active modpack\n", number, stem);
            continue;
        }
        char* name = line + used;
        size_t n = strlen(name);
        while (n && (name[n - 1] == ' ' || name[n - 1] == '\t')) name[--n] = 0;
        if (n >= 2 && name[0] == '"' && name[n - 1] == '"') { name[n - 1] = 0; name++; }
        LobbyExt* e = &lobby_ext[number];
        e->used = 1; e->base = base;
        snprintf(e->stem, sizeof e->stem, "%s", stem);
        snprintf(e->name, sizeof e->name, "%.40s", *name ? name : stem);
        if (number + 1 > lobby_ext_top) lobby_ext_top = number + 1;
        count++;
    }
    free(text);
    printf("  [mods] caelum_lobbies.txt: %d lobby(s)\n", count);
    fflush(stdout);
    return 1;
}

static void lobby_ext_put(CPUState* ctx, u32 a, const char* s, size_t room) {
    char buf[64] = { 0 };
    snprintf(buf, sizeof buf < room ? sizeof buf : room, "%s", s);
    memcpy(ctx->ram + (a - GC_RAM_BASE), buf, room < sizeof buf ? room : sizeof buf);
}

/* makes both area-15 descriptors match the table: the longer lists, or the stock ones. full: reads the file again
 * and asks which SET files are served now (a join, the lobby list, the menu: online mode and server packs can have
 * changed); otherwise only puts the lists back when the descriptors lost them (a loaded save state) */
static u64 lobby_ext_set_mask;   /* bit m: SET/<stem>o.dat of pack lobby m is served */
static void lobby_ext_install(CPUState* ctx, int full) {
    int changed = full ? lobby_ext_read() : 0;
    if (full && lobby_ext_top) {
        u64 mask = 0;
        for (int m = LOBBY_STOCK_MAPS; m < lobby_ext_top; m++)
            if (lobby_ext[m].used && lobby_ext_has("SET", lobby_ext[m].stem, "o.dat")) mask |= 1ull << m;
        if (mask != lobby_ext_set_mask) { lobby_ext_set_mask = mask; changed = 1; }
    }
    if (!lobby_ext_top) {
        if (gc_read_u32(ctx, LOBBY_MAP_DESC) != LOBBY_MAP_LIST) {
            gc_write_u32(ctx, LOBBY_MAP_DESC, LOBBY_MAP_LIST); gc_write_u32(ctx, LOBBY_MAP_DESC + 4, LOBBY_STOCK_MAPS);
            gc_write_u32(ctx, LOBBY_SET_DESC, LOBBY_SET_LIST); gc_write_u32(ctx, LOBBY_SET_DESC + 4, LOBBY_STOCK_MAPS);
        }
        return;
    }
    if (!changed && gc_read_u32(ctx, LOBBY_MAP_DESC) == LOBBY_EXT_MAPS && gc_read_u32(ctx, LOBBY_SET_DESC) == LOBBY_EXT_SETS &&
        gc_read_u32(ctx, LOBBY_EXT_MAPS) == gc_read_u32(ctx, LOBBY_MAP_LIST))
        return;
    for (u32 m = 0; m < LOBBY_STOCK_MAPS; m++) {   /* the stock entries */
        gc_write_u32(ctx, LOBBY_EXT_MAPS + 8 * m, gc_read_u32(ctx, LOBBY_MAP_LIST + 8 * m));
        gc_write_u32(ctx, LOBBY_EXT_MAPS + 8 * m + 4, gc_read_u32(ctx, LOBBY_MAP_LIST + 8 * m + 4));
        gc_write_u32(ctx, LOBBY_EXT_SETS + 8 * m, gc_read_u32(ctx, LOBBY_SET_LIST + 8 * m));
        gc_write_u32(ctx, LOBBY_EXT_SETS + 8 * m + 4, gc_read_u32(ctx, LOBBY_SET_LIST + 8 * m + 4));
    }
    for (int m = LOBBY_STOCK_MAPS; m < lobby_ext_top; m++) {
        const LobbyExt* e = &lobby_ext[m];
        const int base = e->used ? e->base : 15;   /* a gap in the numbers: a copy of card lobby 01 */
        const u32 stem = LOBBY_EXT_STEMS + 32u * (u32)m, triple = LOBBY_EXT_TRIPLES + 12u * (u32)m;
        u32 map_name = gc_read_u32(ctx, LOBBY_MAP_LIST + 8u * (u32)base);
        u32 set_name = gc_read_u32(ctx, gc_read_u32(ctx, LOBBY_SET_LIST + 8u * (u32)base));
        if (e->used) {
            lobby_ext_put(ctx, stem, e->stem, 32);
            map_name = stem;
            if (lobby_ext_set_mask >> m & 1) set_name = stem;
            lobby_ext_put(ctx, LOBBY_EXT_NAMES + 48u * (u32)m, e->name, 48);
        }
        gc_write_u32(ctx, LOBBY_EXT_MAPS + 8u * (u32)m, map_name);
        gc_write_u32(ctx, LOBBY_EXT_MAPS + 8u * (u32)m + 4, map_name);
        for (u32 k = 0; k < 3; k++) gc_write_u32(ctx, triple + 4 * k, set_name);
        gc_write_u32(ctx, LOBBY_EXT_SETS + 8u * (u32)m, triple);
        gc_write_u32(ctx, LOBBY_EXT_SETS + 8u * (u32)m + 4, 1);
    }
    gc_write_u32(ctx, LOBBY_MAP_DESC, LOBBY_EXT_MAPS); gc_write_u32(ctx, LOBBY_MAP_DESC + 4, (u32)lobby_ext_top);
    gc_write_u32(ctx, LOBBY_SET_DESC, LOBBY_EXT_SETS); gc_write_u32(ctx, LOBBY_SET_DESC + 4, (u32)lobby_ext_top);
    if (changed) { printf("  [mods] lobby lists: area 15 holds %d maps\n", lobby_ext_top); fflush(stdout); }
}

static int lobby_ext_test_force(void) {
    static int force = -2;
    if (force == -2) { const char* e = getenv("PSO_LOBBY_TEST_FORCE"); force = e && *e ? atoi(e) : -1; }
    return force;
}

/* how many teleporter items the pack adds now: its lobbies that the server listed */
static int lobby_ext_menu_items(void) {
    int n = 0;
    for (int m = LOBBY_STOCK_MAPS; m < lobby_ext_top && m < lobby_ext_listed; m++) n += lobby_ext[m].used;
    return n;
}

/* PSO_LOBBY_TEST_LIST=1 (test aid): entries 20.. for the pack's lobbies when the server lists only 20, made from
 * entry 19 (at guest address `entry19`) with the item id counted on */
static void lobby_ext_test_list(CPUState* ctx, u32 entry19) {
    static int test = -1;
    if (test < 0) test = getenv("PSO_LOBBY_TEST_LIST") != NULL;
    if (!test || lobby_ext_top <= LOBBY_STOCK_MAPS) return;
    for (int k = LOBBY_STOCK_MAPS; k < lobby_ext_top; k++) {
        u8* e = lobby_ext_entry[k];   /* {menu id, item id, 0}: the item ids of lobbies 15-19 read 0xFB-0xFF here */
        memcpy(e, ctx->ram + (entry19 - GC_RAM_BASE), 12);
        const u32 item = ((u32)e[4] << 24 | (u32)e[5] << 16 | (u32)e[6] << 8 | e[7]) + (u32)(k - 19);
        e[4] = (u8)(item >> 24); e[5] = (u8)(item >> 16); e[6] = (u8)(item >> 8); e[7] = (u8)item;
    }
    lobby_ext_listed = lobby_ext_top;
    printf("  [lobby] test: lobby list entries 20..%d made up\n", lobby_ext_top - 1);
}

static bool lobby_ext_call(CPUState* ctx, u32 address) {
    if (address != LOBBY_FN_GET_MAP_FILE_LIST && address != LOBBY_FN_START && address != LOBBY_FN_RCV_83 &&
        address != LOBBY_FN_SND_84 && address != LOBBY_FN_OPEN_DEST_MENU)
        return false;
    const u32 ret = ctx->lr & ~3u;
    if (address == LOBBY_FN_GET_MAP_FILE_LIST) {   /* the scene loaders: lists first, then the port / original */
        if (ctx->gpr[3] == 15) lobby_ext_install(ctx, 0);
        return false;
    }
    if (address == LOBBY_FN_START) {               /* r7 = the lobby number = the area-15 map number */
        lobby_ext_install(ctx, 1);
        const int force = lobby_ext_test_force();
        if (force >= 0 && force < LOBBY_EXT_MAX && ctx->gpr[7] != (u32)force) {
            printf("  [lobby] test: join map %d instead of %u\n", force, ctx->gpr[7]);
            ctx->gpr[7] = (u32)force;
        }
        return false;
    }
    if (address == LOBBY_FN_RCV_83) {
        const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
        if (pkt < GC_RAM_BASE || (u64)pkt + 4 > GC_RAM_BASE + ctx->ram_size) return false;
        lobby_ext_install(ctx, 1);
        const int count = g_u8(ctx, pkt + 1);
        const u32 size = g_u8(ctx, pkt + 2) | (u32)g_u8(ctx, pkt + 3) << 8;
        lobby_ext_listed = count < LOBBY_STOCK_MAPS ? count : LOBBY_STOCK_MAPS;
        memset(lobby_ext_entry, 0, sizeof lobby_ext_entry);
        for (int k = LOBBY_STOCK_MAPS; k < count && k < LOBBY_EXT_MAX; k++) {
            const u32 at = pkt + 4 + 12u * (u32)k;
            if (at + 12 > pkt + size || (u64)at + 12 > GC_RAM_BASE + ctx->ram_size) break;
            u8* e = lobby_ext_entry[k];
            memcpy(e, ctx->ram + (at - GC_RAM_BASE), 12);
            /* the client array's form, as PSO3_ByteSwap16At2_Thunk7 800F6DC4 makes it for entries 0-20
               (PSO3_ByteSwapU16At2U32At4Alt2 per entry): u16 at +2 and u32 at +4 swapped. The 0x84 send swaps
               them back (800F5670), so an entry kept in wire order would go out garbled. */
            u8 t = e[2]; e[2] = e[3]; e[3] = t;
            t = e[4]; e[4] = e[7]; e[7] = t;
            t = e[5]; e[5] = e[6]; e[6] = t;
            lobby_ext_listed = k + 1;
        }
        if (count == LOBBY_STOCK_MAPS && pkt + 4 + 12u * 20u <= pkt + size) lobby_ext_test_list(ctx, pkt + 4 + 12u * 19u);
        if (count <= LOBBY_STOCK_MAPS) return false;
        printf("  [lobby] server lists %d lobbies; entries %d.. kept by Caelum\n", count, LOBBY_STOCK_MAPS);
        fflush(stdout);
        g_w8(ctx, pkt + 1, LOBBY_STOCK_MAPS);   /* the client's own array keeps 20 */
        const u32 a[2] = { self, pkt };
        host_guest_call_original(ctx, address, 2, a);
        g_w8(ctx, pkt + 1, (u8)count);
        ctx->pc = ret;
        return true;
    }
    if (address == LOBBY_FN_SND_84) {
        const u32 self = ctx->gpr[3];
        u32 index = ctx->gpr[4];
        {   /* PSO_LOBBY_TEST_PICK=<n> (test aid): the next lobby change asks for lobby n */
            static int pick = -2;
            if (pick == -2) { const char* e = getenv("PSO_LOBBY_TEST_PICK"); pick = e && *e ? atoi(e) : -1; }
            if (pick >= 0) { printf("  [lobby] test: change to lobby %d instead of %u\n", pick, index); index = (u32)pick; pick = -1; }
        }
        if (index < LOBBY_STOCK_MAPS) {
            if (index == ctx->gpr[4]) return false;
            const u32 a[2] = { self, index };
            host_guest_call_original(ctx, address, 2, a);
            ctx->pc = ret;
            return true;
        }
        if (index < LOBBY_EXT_MAX && (int)index < lobby_ext_listed && gc_read_u32(ctx, self + LOBBY_SESSION_CONNECTED)) {
            const u32 sp = port_frame_enter(ctx, 0x20), pkt = sp + 8;
            guest_call(ctx, 0x800F56A4u, pkt);                        /* PSO3_Nop_Thunk6, as the original */
            g_w8(ctx, pkt, 0x84); g_w8(ctx, pkt + 1, 0);
            g_w8(ctx, pkt + 2, 0); g_w8(ctx, pkt + 3, 0x0C);   /* big-endian, swapped below */
            memcpy(ctx->ram + (pkt + 4 - GC_RAM_BASE), lobby_ext_entry[index], 8);
            guest_call(ctx, 0x800F5670u, pkt);                        /* the original's swap (u16 at 2, u32 at 4) */
            printf("  [lobby] 0x84 packet:");
            for (u32 i = 0; i < 12; i++) printf(" %02X", g_u8(ctx, pkt + i));
            printf("\n");
            guest_call(ctx, gc_read_u32(ctx, gc_read_u32(ctx, self + 0x18) + 0x28), self, pkt, 0xC);
            port_frame_leave(ctx, 0x20);
            printf("  [lobby] change to lobby %u (Caelum's list entry)\n", index);
        } else {
            printf("  [lobby] change to lobby %u: not in the server's list, not sent\n", index);
        }
        fflush(stdout);
        ctx->pc = ret;
        return true;
    }
    /* LOBBY_FN_OPEN_DEST_MENU: the original with room for the pack's lobbies, which follow the Episode III five */
    lobby_ext_install(ctx, 1);
    if (lobby_ext_listed <= LOBBY_STOCK_MAPS) {   /* the list came before a loaded save state: the test aid only */
        const u32 session = gc_read_u32(ctx, 0x80581F20u - 0x59B0u);
        if (session >= GC_RAM_BASE && session < (GC_RAM_BASE + ctx->ram_size) && gc_read_u32(ctx, session + 0x3928) == LOBBY_STOCK_MAPS)
            lobby_ext_test_list(ctx, session + LOBBY_SESSION_ENTRIES + 12u * 19u);
    }
    const int extra = lobby_ext_menu_items();
    if (!extra) return false;
    const u32 self = ctx->gpr[3];
    u32 win = guest_call(ctx, 0x80172E40u, 0x33);                     /* PSO3_UiLayout_GetWidgetPos */
    win = guest_call(ctx, 0x8016C7E0u, win, 0x14 + extra);            /* PSO3_TWindowMenu_Create4 */
    gc_write_u32(ctx, self + 0xB0, win);
    for (u32 i = 0; i < 5; i++)                                       /* PSO3_Text_GetGroup6, PSO3_TWindow_AddItem */
        guest_call(ctx, 0x8016C62Cu, gc_read_u32(ctx, self + 0xB0), guest_call(ctx, 0x800993B0u, 0x70 + i), 6, 0xF + i);
    for (int m = LOBBY_STOCK_MAPS; m < lobby_ext_top && m < lobby_ext_listed; m++)
        if (lobby_ext[m].used)
            guest_call(ctx, 0x8016C62Cu, gc_read_u32(ctx, self + 0xB0), LOBBY_EXT_NAMES + 48u * (u32)m, 6, (u32)m);
    for (u32 i = 0; i < 15; i++)
        guest_call(ctx, 0x8016C62Cu, gc_read_u32(ctx, self + 0xB0), guest_call(ctx, 0x800993B0u, 0x61 + i), 6, i);
    {
        u32 bits = gc_read_u32(ctx, 0x80587340u - 0x6A18u); float f; memcpy(&f, &bits, 4); ctx->fpr[1] = f;
        bits = gc_read_u32(ctx, 0x80587340u - 0x6A14u); memcpy(&f, &bits, 4); ctx->fpr[2] = f;
    }
    guest_call(ctx, 0x8016BF1Cu, gc_read_u32(ctx, self + 0xB0));      /* PSO3_TWindow_SetScrollBottom */
    guest_call(ctx, 0x8016BD60u, gc_read_u32(ctx, self + 0xB0));      /* PSO3_TWindow_LayoutEntriesScroll */
    guest_call(ctx, 0x800B9AC8u, gc_read_u32(ctx, self + 0xB0));      /* PSO3_TWindowBase_SetFlag10 */
    guest_call(ctx, 0x8015479Cu);                                     /* PSO3_ShortCut_Call1547d4IfActive */
    printf("  [lobby] teleporter menu: %d pack lobby item(s)\n", extra);
    fflush(stdout);
    ctx->pc = ret;
    return true;
}
#endif
