/* City object types in all area-15 lobbies (stock and custom).
 *
 * Map Force Warp (697): native city type with no model resource dependency. Preserve all 22 lobby class indices,
 * append its exact city record, and permit native 6x55 handling during lobby command dispatch. Always on, including
 * release and ports OFF. No sample placements, file rewriting, environment flags or forced movement.
 * Native sources: 80124FB8, 801250CC, 800C640C, 800FC99C, 800FCB64, 800E0688.
 * See pso_ep3_object_trigger_links.md and temp/lobby_warp_permanent_1115.
 *
 * Card City Map Warp pads (723 / 729 / 739, TObjCardCityMapWarpVariant0-2; decoration only, no teleport): their
 * exact city records are appended after 697 too (create functions 800B996C / 800B991C / 800B98CC). They draw from
 * the card-city model globals r13-0x5680 (TBinModel of bm_obj_card_city.bml) / r13-0x567C (its loose GVM), which
 * only the city's class-init list (0x8044FBB8) fills: PSO3_TBinModel_LoadCardCityGvm 800B8A68 (LoadByName mode 5 =
 * synchronous, then LoadPvmFileTls) and PSO3_TBinModel_ReleaseAndFree 800B8A10. In a lobby both globals are 0.
 * When an active lobby object set (SET/map_cardlobbyNNo.dat, NN 01..64, modpack or disc) places one of these types,
 * the lobby's class-init list (0x8044FC58, 17 {load, release} pairs) is copied to LOBBY_CLASS_LIST with that pair
 * appended, and the scene list table 0x8044FCE8[15] points at the copy: the game loads and frees the archive with
 * the lobby, as the city does. The load runs with asset_memory_force (asset_memory.h), so every block (about 193 KiB
 * of models and motions plus about 290 KiB of textures, temp/cardcity_mem_1126) is in the PC asset arena and none
 * in the original 24 MiB heaps. Without such a placement nothing changes (stock list, nothing loaded).
 * Test aid: PSO_LOBBY_WARPS_LOG=1 prints the decision and each forced load. */
#ifndef PSO_LOBBY_WARPS_H
#define PSO_LOBBY_WARPS_H
#include "asset_memory.h"   /* asset_memory_force: the lobby's card-city load goes to the PC arena */
#define LOBBY_WARP_TABLE (CAELUM_GUEST_RESERVE + 0x8000u)      /* 27 x 16 bytes (0x8000-0x81AF) */
#define LOBBY_WARP_TABLE_PTR (0x804502F8u + 15u * 4u)
#define LOBBY_CLASS_LIST (CAELUM_GUEST_RESERVE + 0x8400u)      /* 17 + 1 pairs + the 0 pair (0x8400-0x848F) */
#define LOBBY_CLASS_PTR (0x8044FCE8u + 15u * 4u)
#define LOBBY_STOCK_ROWS 22u
#define LOBBY_STOCK_LIST 0x8044FC58u
#define LOBBY_STOCK_PAIRS 17u
enum { LOBBY_CC_LOAD = 0x800B8A68u, LOBBY_CC_RELEASE = 0x800B8A10u,
       LOBBY_CC_RENDER = 0x800B9744u, LOBBY_CC_UPDATE = 0x800B97F0u,     /* TObjCardCityMapWarp_Render / _Update */
       LOBBY_CLASS_WALK = 0x80120280u };                                  /* PSO3_SceneInit_IsAborted_Thunk2(sub) */
static const u32 lobby_warp_types[] = { 697, 723, 729, 739 };
static const u32 lobby_warp_ctors[] = { 0x800C640Cu, 0x800B996Cu, 0x800B991Cu, 0x800B98CCu };
#define LOBBY_WARP_EXTRA ((u32)(sizeof lobby_warp_types / sizeof lobby_warp_types[0]))
static int lobby_cardcity = -1;   /* -1 not decided yet, 0 no lobby set places a pad, 1 load the archive in lobbies */

static int lobby_warps_range(CPUState* ctx, u32 p, u32 n) {
    return p >= GC_RAM_BASE && (u64)p + n <= (u64)GC_RAM_BASE + ctx->ram_size;
}

static int lobby_warps_log(void) {
    static int on = -1;
    if (on < 0) on = getenv("PSO_LOBBY_WARPS_LOG") != NULL;
    return on;
}

/* Does an active lobby object set place a Card City Map Warp pad? 0x44-byte records, u16 little-endian type at +0. */
static int lobby_cardcity_wanted(void) {
    for (u32 n = 1; n <= 64; n++) {
        char name[48];
        snprintf(name, sizeof name, "SET/map_cardlobby%02uo.dat", n);
        u32 off = 0, len = 0;
        if (!host_fst_find_exact(name, &off, &len) || !len || len % 0x44u || len > 0x40000u) continue;
        u8* data = (u8*)malloc(len);
        if (!data) continue;
        int found = 0;
        if (host_disc_read(off, data, len))
            for (u32 at = 0; at < len && !found; at += 0x44u) {
                const u32 type = (u32)data[at] | (u32)data[at + 1] << 8;
                for (u32 k = 1; k < LOBBY_WARP_EXTRA; k++) if (type == lobby_warp_types[k]) found = 1;
            }
        free(data);
        if (found) {
            if (lobby_warps_log()) { printf("  [lobby warps] %s places a Card City Map Warp pad: the lobby loads bm_obj_card_city.bml\n", name); fflush(stdout); }
            return 1;
        }
    }
    return 0;
}

/* The lobby's class-init list with the card-city {load, release} pair appended (only when lobby_cardcity). */
static void lobby_class_install(CPUState* ctx) {
    const u32 pointer = gc_read_u32(ctx, LOBBY_CLASS_PTR);
    if (pointer != LOBBY_STOCK_LIST && pointer != LOBBY_CLASS_LIST) return;
    if (lobby_cardcity <= 0) {   /* no pad placed: the stock list */
        if (pointer == LOBBY_CLASS_LIST) gc_write_u32(ctx, LOBBY_CLASS_PTR, LOBBY_STOCK_LIST);
        return;
    }
    if (gc_read_u32(ctx, LOBBY_STOCK_LIST + 8u * LOBBY_STOCK_PAIRS) != 0 ||
        gc_read_u32(ctx, LOBBY_STOCK_LIST) != 0x800C4C64u ||
        gc_read_u32(ctx, 0x8044FBB8u + 6u * 4u) != LOBBY_CC_LOAD || gc_read_u32(ctx, 0x8044FBB8u + 7u * 4u) != LOBBY_CC_RELEASE ||
        !lobby_warps_range(ctx, LOBBY_CLASS_LIST, 8u * (LOBBY_STOCK_PAIRS + 2u))) return;
    unsigned char* target = ctx->ram + LOBBY_CLASS_LIST - GC_RAM_BASE;
    memcpy(target, ctx->ram + LOBBY_STOCK_LIST - GC_RAM_BASE, 8u * LOBBY_STOCK_PAIRS);
    gc_write_u32(ctx, LOBBY_CLASS_LIST + 8u * LOBBY_STOCK_PAIRS, LOBBY_CC_LOAD);
    gc_write_u32(ctx, LOBBY_CLASS_LIST + 8u * LOBBY_STOCK_PAIRS + 4u, LOBBY_CC_RELEASE);
    gc_write_u32(ctx, LOBBY_CLASS_LIST + 8u * (LOBBY_STOCK_PAIRS + 1u), 0);
    gc_write_u32(ctx, LOBBY_CLASS_LIST + 8u * (LOBBY_STOCK_PAIRS + 1u) + 4u, 0);
    gc_write_u32(ctx, LOBBY_CLASS_PTR, LOBBY_CLASS_LIST);
}

static int lobby_warps_install(CPUState* ctx) {
    const u32 stock = 0x804500B8u, city = 0x8044FD78u, rows = LOBBY_STOCK_ROWS + LOBBY_WARP_EXTRA + 1u;
    const u32 pointer = gc_read_u32(ctx, LOBBY_WARP_TABLE_PTR);
    if ((pointer != stock && pointer != LOBBY_WARP_TABLE) ||
        !lobby_warps_range(ctx, LOBBY_WARP_TABLE, rows * 16u) ||
        gc_read_u32(ctx, stock + LOBBY_STOCK_ROWS * 16u) >> 16 != 0xFFFFu ||
        gc_read_u32(ctx, 0x804502F8u) != city) return 0;
    u32 source[sizeof lobby_warp_types / sizeof lobby_warp_types[0]] = { 0 };
    for (u32 i = 0; i < 64; i++) {
        const u32 row = city + i * 16u;
        const u32 type = gc_read_u32(ctx, row) >> 16;
        if (type == 0xFFFFu) break;
        for (u32 k = 0; k < LOBBY_WARP_EXTRA; k++) if (type == lobby_warp_types[k] && !source[k]) source[k] = row;
    }
    for (u32 k = 0; k < LOBBY_WARP_EXTRA; k++)
        if (!source[k] || gc_read_u32(ctx, source[k] + 4) != lobby_warp_ctors[k]) return 0;
    unsigned char built[(LOBBY_STOCK_ROWS + 4u + 1u) * 16u];
    memcpy(built, ctx->ram + stock - GC_RAM_BASE, LOBBY_STOCK_ROWS * 16u);
    for (u32 k = 0; k < LOBBY_WARP_EXTRA; k++)
        memcpy(built + (LOBBY_STOCK_ROWS + k) * 16u, ctx->ram + source[k] - GC_RAM_BASE, 16u);
    memset(built + (rows - 1u) * 16u, 0, 16u);
    built[(rows - 1u) * 16u] = 0xFF;  built[(rows - 1u) * 16u + 1] = 0xFF;   /* the end row, type 0xFFFF (big-endian) */
    unsigned char* target = ctx->ram + LOBBY_WARP_TABLE - GC_RAM_BASE;
    if (pointer != LOBBY_WARP_TABLE || memcmp(target, built, rows * 16u)) {
        memcpy(target, built, rows * 16u);
        gc_write_u32(ctx, LOBBY_WARP_TABLE_PTR, LOBBY_WARP_TABLE);
    }
    return 1;
}

/* The archive loaded on demand (lobby_warps_tick): for a lobby scene built before the extended list was in place
 * (a save state, a build without this feature when the scene began). 0 or the scene word it was loaded in. */
static u32 lobby_cc_scene;
static int lobby_cc_loaded;
static int lobby_cc_inside;

static void lobby_cc_guest(CPUState* ctx, u32 address) {
    u32 gpr[32]; f64 fpr[32], ps1[32];
    const u32 lr = ctx->lr, ctr = ctx->ctr, cr = ctx->cr, xer = ctx->xer, fpscr = ctx->fpscr;
    memcpy(gpr, ctx->gpr, sizeof gpr); memcpy(fpr, ctx->fpr, sizeof fpr); memcpy(ps1, ctx->ps1, sizeof ps1);
    lobby_cc_inside = 1;
    host_guest_call(ctx, address, 0, NULL);
    lobby_cc_inside = 0;
    memcpy(ctx->gpr, gpr, sizeof gpr); memcpy(ctx->fpr, fpr, sizeof fpr); memcpy(ctx->ps1, ps1, sizeof ps1);
    ctx->lr = lr; ctx->ctr = ctr; ctx->cr = cr; ctx->xer = xer; ctx->fpscr = fpscr;
}

/* PADRead (start of a game tick, outside any draw): load the archive in a lobby whose list did not (globals 0), and
 * give it back when that scene goes (scene word 0x80496520 changes or a change is pending at 0x80496530), while the
 * scene's heaps still exist. An archive the extended list loaded is left to the list's own release. */
static u32 lobby_cc_model;   /* the TBinModel the on-demand load put in r13-0x5680 */

static void lobby_warps_tick(CPUState* ctx) {
    const u32 scene = gc_read_u32(ctx, 0x80496520u), pending = gc_read_u32(ctx, 0x80496530u);
    const u32 model = gc_read_u32(ctx, 0x80581F20u - 0x5680u), textures = gc_read_u32(ctx, 0x80581F20u - 0x567Cu);
    const u32 area = gc_read_u32(ctx, 0x80581F20u - 0x539Cu);
    if (lobby_cc_loaded && model != lobby_cc_model) lobby_cc_loaded = 0;   /* the game freed or replaced it (a list's release) */
    if (lobby_cc_loaded && (area != 15 || scene != lobby_cc_scene || pending)) {
        /* leaving the lobby (city and lobby can share a scene word: the area tells): give our copy back now, while
         * the lobby's heaps still exist; a pad still drawn this frame sees 0 and skips its draw */
        lobby_cc_loaded = 0;
        lobby_cc_guest(ctx, LOBBY_CC_RELEASE);   /* PSO3_TBinModel_ReleaseAndFree */
        if (lobby_warps_log()) { printf("  [lobby warps] leaving the lobby: bm_obj_card_city.bml released\n"); fflush(stdout); }
        return;
    }
    if (lobby_cc_loaded || pending || !scene || model || textures || area != 15 ||
        gc_read_u32(ctx, 0x8057C058u)) return;   /* r13-0x5EC8: an area change is under way (its lists run) */
    if (lobby_cardcity < 0) lobby_cardcity = lobby_cardcity_wanted();
    if (lobby_cardcity <= 0) return;
    const u32 forced_before = asset_memory_forced;
    asset_memory_force++;
    lobby_cc_guest(ctx, LOBBY_CC_LOAD);
    asset_memory_force--;
    lobby_cc_model = gc_read_u32(ctx, 0x80581F20u - 0x5680u);
    lobby_cc_loaded = lobby_cc_model != 0;
    lobby_cc_scene = scene;
    if (lobby_warps_log()) {
        printf("  [lobby warps] bm_obj_card_city.bml loaded on demand: model %08X, textures %08X, %u blocks in the PC arena\n",
               gc_read_u32(ctx, 0x80581F20u - 0x5680u), gc_read_u32(ctx, 0x80581F20u - 0x567Cu), asset_memory_forced - forced_before);
        fflush(stdout);
    }
}

static bool lobby_warps_call(CPUState* ctx, u32 address) {
    static int inside;
    if (address == LOBBY_CC_RENDER || address == LOBBY_CC_UPDATE) {
        /* a pad without the card-city archive (a lobby built before the list was installed, e.g. a save state): the
         * draw would read the model table at 0 + 0x430, the update its motion table - do nothing instead */
        if (gc_read_u32(ctx, 0x80581F20u - 0x5680u) && gc_read_u32(ctx, 0x80581F20u - 0x567Cu)) return false;
        ctx->pc = ctx->lr & ~3u;
        return true;
    }
    if (address == LOBBY_CC_LOAD) {
        /* the card-city archive loaded by the lobby's list: every block to the PC arena */
        if (lobby_warps_log() && !inside) {
            printf("  [lobby warps] LoadCardCityGvm: area %u, lobby list %s\n", gc_read_u32(ctx, 0x80581F20u - 0x539Cu),
                   gc_read_u32(ctx, LOBBY_CLASS_PTR) == LOBBY_CLASS_LIST ? "extended" : "stock");
            fflush(stdout);
        }
        if (lobby_cc_inside) return false;   /* lobby_warps_tick's own call: it sets the force itself */
        if (gc_read_u32(ctx, LOBBY_CLASS_PTR) == LOBBY_CLASS_LIST && gc_read_u32(ctx, 0x80581F20u - 0x539Cu) == 15 &&
            gc_read_u32(ctx, 0x80581F20u - 0x5680u)) {
            if (lobby_warps_log()) { printf("  [lobby warps] already loaded (on demand): the list's load is skipped\n"); fflush(stdout); }
            ctx->pc = ctx->lr & ~3u;   /* a second load would leak the first; the list's release frees it later */
            return true;
        }
        if (inside || gc_read_u32(ctx, LOBBY_CLASS_PTR) != LOBBY_CLASS_LIST || gc_read_u32(ctx, 0x80581F20u - 0x539Cu) == 0) return false;
        const u32 ret = ctx->lr & ~3u, forced_before = asset_memory_forced;
        inside = 1;
        asset_memory_force++;
        host_guest_call_original(ctx, LOBBY_CC_LOAD, 0, NULL);
        asset_memory_force--;
        inside = 0;
        if (lobby_warps_log()) {
            printf("  [lobby warps] bm_obj_card_city.bml loaded for the lobby: model %08X, textures %08X, %u blocks in the PC arena\n",
                   gc_read_u32(ctx, 0x80581F20u - 0x5680u), gc_read_u32(ctx, 0x80581F20u - 0x567Cu), asset_memory_forced - forced_before);
            fflush(stdout);
        }
        ctx->pc = ret;
        return true;
    }
    if (address == LOBBY_CLASS_WALK) {
        /* PSO3_SceneInit_IsAborted_Thunk2(sub): SceneSys_InitAllAndSetResume 80029E78 walks the area's class-init
         * list when the lobby scene is built (lobby-to-lobby moves keep it): put the extended list in place first */
        if (ctx->gpr[3] == 15) {
            if (lobby_cardcity < 0) lobby_cardcity = lobby_cardcity_wanted();
            lobby_class_install(ctx);
        }
        return false;
    }
    if (inside || (address != 0x80124FB8u && address != 0x80094794u &&
                   address != 0x800FC99Cu && address != 0x800FCB64u)) return false;
    if (address == 0x80094794u) {
        /* Join before scene construction; custom maps share area 15's table and list. */
        if (lobby_cardcity < 0) lobby_cardcity = lobby_cardcity_wanted();
        lobby_warps_install(ctx);
        lobby_class_install(ctx);
        return false;
    }
    if (gc_read_u32(ctx, 0x80581F20u - 0x539Cu) != 15) return false;
    if (!lobby_warps_install(ctx)) return false;
    if (address == 0x80124FB8u) return false;  /* native class lookup follows */
    const u32 entry = 0x8045215Cu;
    if (gc_read_u32(ctx, entry) != 0x00550006u ||
        gc_read_u32(ctx, entry + 4) != 0x800E0688u) return false;
    const u32 argument = ctx->gpr[3], ret = ctx->lr & ~3u;
    /* Only 6x55 gains the lobby bit, only within the native dispatcher. Keep
     * target/position/player/action validation and network handling intact. */
    inside = 1;
    gc_write_u32(ctx, entry, 0x00550007u);
    host_guest_call_original(ctx, address, 1, &argument);
    gc_write_u32(ctx, entry, 0x00550006u);
    inside = 0;
    ctx->pc = ret;
    return true;
}
#endif
