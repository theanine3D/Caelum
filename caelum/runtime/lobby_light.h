/* lobby_light.h - included by host.c before its hook chains.
 *
 * A lobby's own light and fog (caelum_lobby_lights.bin, Caelum Modkit 0.7.94; pso_ep3_caelum_modkit_lighting.md).
 *
 * In the game every lobby takes light record 15 of lightentry.bin (the area number; PSO3_Light_ApplySceneEntry
 * 8008E984 copies record N = GetCurrentSub 8011BAB0, or the battle stage of 80229468 when >= 0, + 48 when 801AC748
 * says the alternate asset set, from the table at r13-0x59DC) and fog record 34 (lobby list positions 0-14) or 37
 * (15 and up, the card lobbies and the new lobbies) of fogentry.dat (Fog_InitForScene 8004F668 -> Fog_ApplyToAll
 * 8004E18C -> TFogCtrl_SetEntry 8004EA40 -> FogEntry_Copy 8004EE78, whose row pointer comes from PSO3_Global_GetRow64
 * 8004E664: table r13-0x5BD8 + row * 0x40). So one lobby's light was every lobby's.
 *
 * caelum_lobby_lights.bin gives a lobby list position (AREA_VARIANT 8004F770 in area 15: 0-19 the stock lobbies,
 * 20 and up the new lobbies of caelum_lobbies.txt) its own records:
 *   "CLL1", u32 count (LE), then count entries of 0x88 bytes:
 *     u16 position (LE), u8 flags (1 light, 2 fog), u8 0,
 *     light record (0x44 bytes, lightentry.bin's layout: little-endian floats),
 *     fog record (0x40 bytes, fogentry.dat's layout: big-endian).
 * Light: while a lobby with its own light applies its scene light, its record takes the place of record N in the table
 * (the call runs once more through this chain, which then lets the port run) and the stock bytes go back afterwards.
 * Fog: while a lobby with its own fog is the current scene, PSO3_Global_GetRow64 of its fog row (34 or 37) returns
 * the lobby's record, kept at LOBBY_LIGHT_FOG_ADDR in the Caelum guest reserve. Lobbies without an entry, and every
 * other scene, are untouched. Stock clients do not read the file: only Caelum players see a lobby's own lighting.
 * The file is found like every other pack file (host_fst_find_exact) and read again when it changes.
 *   PSO_LOBBYLIGHT_LOG=1  prints each lobby light / fog put in place.
 */
#ifndef LOBBY_LIGHT_H
#define LOBBY_LIGHT_H

#define LOBBY_LIGHT_FN_APPLY   0x8008E984u   /* PSO3_Light_ApplySceneEntry */
#define LOBBY_LIGHT_FN_ROW64   0x8004E664u   /* PSO3_Global_GetRow64 (fog table row) */
#define LOBBY_LIGHT_FN_SUB     0x8011BAB0u   /* GetCurrentSub */
#define LOBBY_LIGHT_FN_STAGE   0x80229468u   /* battle stage, or < 0 */
#define LOBBY_LIGHT_FN_ALT     0x801AC748u   /* alternate asset set: light record + 48 */
#define LOBBY_LIGHT_FN_VARIANT 0x8004F770u   /* AREA_VARIANT: the lobby list position in area 15 */
#define LOBBY_LIGHT_FOG_ADDR   (CAELUM_GUEST_RESERVE + 0xE400u)   /* 0x40 bytes: the current lobby's own fog record */
#define LOBBY_LIGHT_MAX        64
#define LOBBY_LIGHT_ENTRY      0x88u

static u8 lobby_light_flags[LOBBY_LIGHT_MAX];
static u8 lobby_light_rec[LOBBY_LIGHT_MAX][0x44];
static u8 lobby_light_fog[LOBBY_LIGHT_MAX][0x40];
static u32 lobby_light_file_off, lobby_light_file_len, lobby_light_file_sum;
static int lobby_light_count, lobby_light_busy, lobby_light_log = -1;

/* (re)reads caelum_lobby_lights.bin when the file the lookup finds changes */
static void lobby_light_read(void) {
    u32 off = 0, len = 0, sum = 0;
    u8* data = NULL;
    const int found = host_fst_find_exact("caelum_lobby_lights.bin", &off, &len) && len >= 8 && len <= 8u + LOBBY_LIGHT_MAX * LOBBY_LIGHT_ENTRY;
    if (!found) off = len = 0;
    if (found) {
        data = (u8*)malloc(len);
        if (!data || !host_disc_read(off, data, len)) { free(data); data = NULL; off = len = 0; }
        else for (u32 i = 0; i < len; i++) sum = sum * 31u + data[i];
    }
    if (off == lobby_light_file_off && len == lobby_light_file_len && sum == lobby_light_file_sum) { free(data); return; }
    lobby_light_file_off = off; lobby_light_file_len = len; lobby_light_file_sum = sum;
    memset(lobby_light_flags, 0, sizeof lobby_light_flags);
    lobby_light_count = 0;
    if (!data) return;
    const u32 count = (u32)data[4] | (u32)data[5] << 8 | (u32)data[6] << 16 | (u32)data[7] << 24;
    if (memcmp(data, "CLL1", 4) || len != 8u + count * LOBBY_LIGHT_ENTRY) {
        printf("  [mods] caelum_lobby_lights.bin: not a lobby lighting file, ignored\n");
        fflush(stdout); free(data); return;
    }
    for (u32 i = 0; i < count; i++) {
        const u8* e = data + 8 + i * LOBBY_LIGHT_ENTRY;
        const u32 position = (u32)e[0] | (u32)e[1] << 8, flags = e[2];
        if (position >= LOBBY_LIGHT_MAX || !flags || (flags & ~3u) || lobby_light_flags[position]) {
            printf("  [mods] caelum_lobby_lights.bin: entry %u skipped\n", i);
            continue;
        }
        lobby_light_flags[position] = (u8)flags;
        memcpy(lobby_light_rec[position], e + 4, 0x44);
        memcpy(lobby_light_fog[position], e + 4 + 0x44, 0x40);
        lobby_light_count++;
    }
    free(data);
    printf("  [mods] caelum_lobby_lights.bin: %d lobby lighting entr%s\n", lobby_light_count, lobby_light_count == 1 ? "y" : "ies");
    fflush(stdout);
}

/* the current lobby list position with an entry of these flags, or -1 (not a lobby, or no entry). Registers kept. */
static int lobby_light_position(CPUState* ctx, u32 flag) {
    if (!lobby_light_count) return -1;
    u32 saved[32];
    memcpy(saved, ctx->gpr, sizeof saved);
    const u32 lr = ctx->lr, cr = ctx->cr, ctr = ctx->ctr;
    int position = -1;
    if (guest_call(ctx, LOBBY_LIGHT_FN_SUB) == 0xFu) {
        const u32 v = guest_call(ctx, LOBBY_LIGHT_FN_VARIANT);
        if (v < LOBBY_LIGHT_MAX && (lobby_light_flags[v] & flag)) position = (int)v;
    }
    memcpy(ctx->gpr, saved, sizeof saved);
    ctx->lr = lr; ctx->cr = cr; ctx->ctr = ctr;
    return position;
}

static bool lobby_light_call(CPUState* ctx, u32 address) {
    if (address != LOBBY_LIGHT_FN_APPLY && address != LOBBY_LIGHT_FN_ROW64) return false;
    if (lobby_light_busy) return false;
    if (lobby_light_log < 0) lobby_light_log = getenv("PSO_LOBBYLIGHT_LOG") != NULL;
    if (address == LOBBY_LIGHT_FN_ROW64) {
        const u32 row = ctx->gpr[3];
        if (row != 34u && row != 37u) return false;
        static int read_once;
        if (!read_once) { read_once = 1; lobby_light_read(); }   /* a scene's fog can come before its light */
        const int position = lobby_light_position(ctx, 2);
        if (position < 0 || row != (position >= 15 ? 37u : 34u)) return false;
        for (u32 i = 0; i < 0x40; i++) g_w8(ctx, LOBBY_LIGHT_FOG_ADDR + i, lobby_light_fog[position][i]);
        static int logged = -1;
        if (lobby_light_log && logged != position) {
            logged = position;
            printf("  [lobbylight] lobby %d: own fog (row %u)\n", position, row); fflush(stdout);
        }
        ctx->gpr[4] = g_u32(ctx, ctx->gpr[13] - 0x5BD8u);   /* as the original leaves it: the table */
        ctx->gpr[3] = LOBBY_LIGHT_FOG_ADDR;
        ctx->pc = ctx->lr & ~3u;
        return true;
    }
    lobby_light_read();   /* once per scene light: a changed file is seen on the next scene */
    const u32 table = g_u32(ctx, ctx->gpr[13] - 0x59DCu);
    if (!table) return false;
    const int position = lobby_light_position(ctx, 1);
    if (position < 0) return false;
    u32 saved[32];
    memcpy(saved, ctx->gpr, sizeof saved);
    const u32 lr = ctx->lr;
    /* the record the function will copy, picked as it picks it */
    u32 record = guest_call(ctx, LOBBY_LIGHT_FN_SUB);
    if ((s32)guest_call(ctx, LOBBY_LIGHT_FN_STAGE) >= 0) record = guest_call(ctx, LOBBY_LIGHT_FN_STAGE);
    if (guest_call(ctx, LOBBY_LIGHT_FN_ALT)) record += 48u;
    if (record >= 256u) { memcpy(ctx->gpr, saved, sizeof saved); ctx->lr = lr; return false; }
    const u32 at = table + record * 0x44u;
    u8 stock[0x44];
    for (u32 i = 0; i < 0x44; i++) { stock[i] = g_u8(ctx, at + i); g_w8(ctx, at + i, lobby_light_rec[position][i]); }
    memcpy(ctx->gpr, saved, sizeof saved);
    ctx->lr = lr;
    lobby_light_busy = 1;
    guest_call(ctx, LOBBY_LIGHT_FN_APPLY);   /* through the chain again: this hook lets the port run */
    lobby_light_busy = 0;
    for (u32 i = 0; i < 0x44; i++) g_w8(ctx, at + i, stock[i]);
    memcpy(ctx->gpr, saved, sizeof saved);
    ctx->lr = lr;
    ctx->pc = lr & ~3u;
    if (lobby_light_log) { printf("  [lobbylight] lobby %d: own light (record %u)\n", position, record); fflush(stdout); }
    return true;
}

#endif
