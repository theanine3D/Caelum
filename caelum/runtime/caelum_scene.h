/* Caelum extension scene layer: draws the server's extension objects and plays the room's extension music
 * (pso_ep3_teaserv_lua_ideas_plan.md sections 6.3 and 6.4). Included once by host.c, after caelum_ext.h (the room
 * state), figure_skin.h and music/lobby_ext.h.
 *
 * Objects. A lobby object normally exists because the lobby's SET file places it and the area's class list loaded
 * its model (PSO3_SetData_DispatchObjectSets 80124B48). An extension object is neither placed nor in a class list, so
 * this layer owns it on the host side:
 * - load:  the object's BML (any disc or modpack file) is loaded with the game's own loader, exactly as
 *          figure_skin.h does: PSO3_SysAlloc 8002C654 (0x444 bytes) + PSO3_TBinModel_LoadByName 8001C990, mode 1
 *          (synchronous, own heap blocks), with a descriptor {BML name, model member names, motion member names,
 *          s16 models, s16 motions} built from the BML header (the format of the game's own descriptors, e.g.
 *          0x8046B78C for bm_obj_lobby_main.bml). One load per game tick, at PADRead (start of a scene tick, the
 *          place quit_save_poll makes its guest calls), never inside a draw. Everything the load allocates (the
 *          descriptor, the TBinModel, every model, motion and texture block, small ones too) goes to the PC asset
 *          arena (asset_memory_force in asset_memory.h), so extension objects never use the original 24 MiB heaps.
 *          Objects that use the same BML share one load (cscene_bmls, counted): the second fish of an archive costs
 *          no load and no memory, and is set up in the same tick. The game draws one TBinModel many times too (every
 *          model and motion is passed per draw). The BML is freed when the last object using it goes.
 * - draw:  from PSO3_TObjPlayer_Render 800D84D8 of the local player (the one object every lobby and city has), once
 *          per frame, before the player: the calls of PSO3_TObjLobbyMain_Render 801D0F58 - Nj_PushMatrix, TranslateM,
 *          RotateY, Scale, SetTexList (TBinModel +0x430 table: +8 node tree, +0xC texture list), then
 *          PSO3_Nj_DrawMotion 8038AFF0 (frame in f1) or PSO3_Nj_DrawObject 80389B50, Nj_PopMatrix. Every register is
 *          restored (the player's render goes on with its own).
 *          The motion frame is (server time - object start) x 30 per second, so every client shows the same pose.
 * - free:  PSO3_TBinModel_Release 8001C7F8 + PSO3_SysFree 8002C634 when the object leaves the room, the room
 *          changes, the scene changes (word 0x80496520, or a pending change 0x80496530) or the server goes away.
 * Both model formats are drawn, chosen by the member's extension: GX-format (.gj, lobby and city props) with
 * PSO3_Nj_DrawObject / DrawMotion, chunk-format (.nj: players, NPCs, creatures, skinned bodies) with the calls of
 * PSO3_TObjMotion_DrawSkinned 800A0704 (80393F14 / 80393ADC). The textures come with the BML (a model without its
 * own texture list uses the list of an earlier model of the archive, or is not drawn when there is none). Episode III
 * creature BMLs (bm_ene_palrappy_model.bml: one model, re3_pal_lappy.nj; bm_ene_rappy_motion.bml) set header +9,
 * which makes the synchronous loader expect each model's textures inside the archive and step its reads by 0x20, yet
 * they hold no textures and are laid out in 0x800 steps (the game reads them with the asynchronous Bml_LoadExec, which
 * steps 0x800 and loads each model's own loose GVM, re3_pal_lappy.GVM). For an archive with +9 and no model entry
 * with a texture size, this load sets port_bml_ignore_flag9: the ported reader takes +9 as 0, so it steps 0x800 and
 * loads <member>.gvm with PSO3_BinModel_LoadTextureSub 8001B90C afterwards (asset_loaders.h checks the same layout).
 * User 2026-11-29: those pets drew black with white noise; bm_ene_rappy_motion.bml was refused as unsafe data.
 * Motions: a motion the object's BML does not hold is taken from the BML on the disc (or a loose overlay file) that
 * does, which is loaded as well and shared like any other (Episode III creatures keep their motions apart, e.g. every
 * Rappy's in bm_ene_rappy_motion.bml). The index of motion names is read from the BML headers once, on first need;
 * a file whose name holds "motion" wins over another BML with the same motion.
 * Objects have no collision and no shadow. "show=0" objects are loaded and not drawn (the server uses it to load a
 * model before a show starts).
 *
 * Attached objects (attach=<lobby slot>; the player object is 0x804A2D78[slot]):
 * - bone=<node> (a hat on the head, node 58) and bone=-1 without follow (a rigid root attachment) are drawn from
 *   PSO3_TObjPlayer_DrawAttachedParts 800D818C, which the game calls for each player right after its body, where it
 *   draws the head parts the same way: the node matrices (player +0xE0, 0x30 bytes a node, view space, filled by that
 *   body draw) are fresh and the current matrix is the player's own (position, facing +0x60, scale). A bone object
 *   starts from PSO3_Nj_PushMatrixFrom 80387E78 (node matrix), a root object from Nj_PushMatrix (the player's). With
 *   upright=1 a bone object starts from the player's matrix moved to the node's place (the node's view-space position
 *   taken back through the current matrix, r13-0x31AC, in the locked-cache scratchpad): it bobs with the head but stays level and turns with the
 *   player. The head node's own axes are oblique (node 58 in a city state: its y axis points mostly backward). Then
 *   x/y/z, ry, rx (Nj_RotateX 80387D2C), rz (Nj_RotateZ 80387920), scale, as for any object. It moves, turns and bobs
 *   with the player's animation, and the first-person view hides it with the player.
 * - follow=1 (a pet): drawn with the room objects. Its place is the player's position (+0x38) plus x/z turned by the
 *   player's facing; each tick it moves 8% of the way there (it trails), turns toward where it moves, and plays
 *   move=<motion> while it is more than 2 units away (its own motion otherwise). A jump of over 150 units snaps.
 *   A change between the two motions is cross-faded over CSCENE_PET_FADE_MS with the game's motion blend
 *   (Nj_DrawMotionBlendEnvMap 80393EB4, as fieldobj.c draw_motion_envmap); chunk (.nj) models only, GX (.gj) models
 *   switch at once.
 * An attached object whose player is not in the room is not drawn.
 *
 * Music. The room's music file is started with PSO3_BGM_PlayFile 8013125C (the game's own crossfade and volume) at
 * the position (server time - music start): host_audio_seek_next makes the next start of that file begin there.
 * While it plays, PSO3_Lobby_PlaySeasonalBgm 800B7438 is held (TObjBgmColCtrl_Update would otherwise bring the
 * lobby track back); when the room's music ends, that function runs again and restores the normal lobby music.
 *
 * Test aid: PSO_CEXT_TEST=<text file with a SNAPSHOT body> shows that room without a server, with positions taken
 * relative to the local player (x/y/z are offsets), in any scene with a player (the offline city too); with
 * PSO_CEXT_TEST_VIEW=1 they are right/up/forward offsets from the camera instead (each frame). Its attached objects
 * (any attach=) are attached to the local player. PSO_CEXT_TRACE=1 prints the
 * loaded model table. */
#ifndef PSO_CAELUM_SCENE_H
#define PSO_CAELUM_SCENE_H

#include <math.h>
#include <time.h>
#include "asset_memory.h"   /* asset_memory_force: object loads go to the PC arena */
extern int port_bml_ignore_flag9;   /* port/sys/zz_modkit_loaders.c: a synchronous load reads header +9 as 0 */

#define CSCENE_MAX_ENTRIES 96
#define CSCENE_NAME_ADDR (CAELUM_GUEST_RESERVE + 0xE000u)   /* 64 bytes: the music file name for BGM_PlayFile */
#define CSCENE_FPS 30.0
#define CSCENE_BLEND_ADDR (CAELUM_GUEST_RESERVE + 0xE040u)  /* 16 bytes: the motion pair of a pet's cross-fade */
#define CSCENE_PET_FADE_MS 250                              /* how long a pet takes to blend idle <-> move */

typedef struct {
    char id[CEXT_MAX_ID];
    char model[CEXT_MAX_FILE], part[CEXT_MAX_FILE], motion[CEXT_MAX_FILE];
    u32 obj;              /* guest: the shared TBinModel (cscene_bmls[bml - 1].obj); 0 = not loaded */
    int bml;              /* 1-based index of the BML load this object uses, 0 = none */
    int state;            /* 0 free, 1 loaded, 2 failed (kept so the load is not retried every tick) */
    int model_index, motion_index;   /* motion_index -1: no motion */
    char move[CEXT_MAX_FILE];        /* follow: the motion while moving */
    int move_index;                  /* -1: none */
    int motion_bml, move_bml;        /* 1-based load holding the motion / move when it is not in the object's BML */
    u32 motion_obj, move_obj;        /* guest: the TBinModel the motion / move comes from (0: none) */
    int motions_pending;             /* 1: a motion is in another BML, loaded in a later tick (cscene_tick) */
    float pet[3], pet_yaw;           /* follow: where it is now and its heading (radians) */
    int pet_have, pet_moving;
    /* follow: cross-fade between the idle and the move motion (cscene_pet_fade). shown_* is the motion drawn last,
     * from_* the one fading out since fade_start_ms (0 = no fade running). */
    int shown_set, shown_index, from_index;
    u32 shown_obj, from_obj;
    long long fade_start_ms;
    int chunk;            /* 1: chunk-format model (.nj), 0: GX-format (.gj) */
    int announced;
} CsceneSlot;

static CsceneSlot cscene_slots[CEXT_MAX_OBJECTS];

/* One load per BML file, shared by every object that uses it. refs counts those objects (failed ones too, so a file
 * the game cannot read is not retried by each of them). obj 0 with refs > 0: the load failed. */
typedef struct {
    char model[CEXT_MAX_FILE];
    u32 obj, desc;        /* guest: the TBinModel and its descriptor */
    int refs;
} CsceneBml;
static CsceneBml cscene_bmls[CEXT_MAX_OBJECTS];
static unsigned cscene_generation;         /* the cext_generation the slots match */
static u32 cscene_scene;                   /* scene number the loaded slots belong to */
static u32 cscene_draw_tick;               /* tick counter of the last draw (one draw per tick) */
static u32 cscene_tick_count;
static char cscene_music[CEXT_MAX_FILE];   /* the extension music now playing ("" = none) */
static int cscene_music_ok;                /* it was found and started */
static u32 cscene_music_scene;             /* the scene it was started in */
static int cscene_test_loaded;
static float cscene_test_origin[3];
static int cscene_test_has_origin;

void host_audio_seek_next(const char* name, double seconds);

static int cscene_any_loaded(void) {
    for (int i = 0; i < CEXT_MAX_OBJECTS; i++)
        if (cscene_slots[i].obj) return 1;
    return 0;
}

/* Give one reference to a shared BML load back (1-based index, 0 = none); the last one frees the load. */
static void cscene_bml_drop(CPUState* ctx, int index, int free_guest) {
    if (index <= 0) return;
    CsceneBml* b = &cscene_bmls[index - 1];
    if (--b->refs > 0) return;   /* other objects still use this BML */
    if (free_guest) {
        if (b->obj) { const u32 a[2] = { b->obj, 1u }; host_guest_call(ctx, 0x8001C7F8u, 2, a); }   /* TBinModel_Release + free */
        if (b->desc) { const u32 a[1] = { b->desc }; host_guest_call(ctx, 0x8002C634u, 1, a); }    /* PSO3_SysFree */
    }
    if (b->obj && getenv("PSO_CEXT_TRACE")) { printf("  [ext] trace: %s released\n", b->model); fflush(stdout); }
    memset(b, 0, sizeof *b);
}

static void cscene_release(CPUState* ctx, CsceneSlot* s, int free_guest) {
    if (s->obj && getenv("PSO_CEXT_TRACE")) { printf("  [ext] trace: %s unloaded\n", s->id); fflush(stdout); }
    cscene_bml_drop(ctx, s->bml, free_guest);
    cscene_bml_drop(ctx, s->motion_bml, free_guest);
    cscene_bml_drop(ctx, s->move_bml, free_guest);
    memset(s, 0, sizeof *s);
}

static int cscene_ext_is(const char* name, const char* a, const char* b) {
    const size_t n = strlen(name), m = strlen(a);
    if (n <= m) return 0;
    const char* e = name + n - m;
    for (size_t i = 0; i < m; i++) {
        const char c = (char)tolower((unsigned char)e[i]);
        if (c != a[i] && (!b || c != b[i])) return 0;
    }
    return 1;
}

static int cscene_same_name(const char* a, const char* b) {
    for (; *a && *b; a++, b++)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    return !*a && !*b;
}

/* A BML's member names (models .nj / .gj, motions .njm) and header byte +9. 0 when the file is not there. */
static char cscene_models[CSCENE_MAX_ENTRIES][0x21], cscene_motions[CSCENE_MAX_ENTRIES][0x21];
static int cscene_n_models, cscene_n_motions, cscene_flag9, cscene_inner_tex;   /* inner_tex: a model entry has a texture size */
static int cscene_parse_members(const unsigned char* head, u32 want) {
    cscene_n_models = cscene_n_motions = cscene_inner_tex = 0;
    cscene_flag9 = head[9];
    const u32 entries = ((u32)head[4] << 24) | ((u32)head[5] << 16) | ((u32)head[6] << 8) | head[7];
    for (u32 i = 0; i < entries && i < CSCENE_MAX_ENTRIES && 0x80 + 0x40 * i <= want; i++) {
        char name[0x21];
        memcpy(name, head + 0x40 + 0x40 * i, 0x20);
        name[0x20] = 0;
        if (cscene_ext_is(name, ".njm", NULL)) memcpy(cscene_motions[cscene_n_motions++], name, sizeof name);
        else if (cscene_ext_is(name, ".nj", ".gj")) {
            memcpy(cscene_models[cscene_n_models++], name, sizeof name);
            const unsigned char* t = head + 0x40 + 0x40 * i + 0x2C;
            if (t[0] | t[1] | t[2] | t[3]) cscene_inner_tex = 1;
        }
    }
    return 1;
}
static int cscene_members(const char* bml) {
    static unsigned char head[0x40 + 0x40 * CSCENE_MAX_ENTRIES];
    u32 off = 0, len = 0;
    if (!host_fst_find_exact(bml, &off, &len) || len < 0x80) return 0;
    const u32 want = len < sizeof head ? len : (u32)sizeof head;
    if (!host_disc_read(off, head, want)) return 0;
    return cscene_parse_members(head, want);
}
static int cscene_motion_in(const char* name) {   /* index among cscene_motions, -1 when absent */
    for (int i = 0; i < cscene_n_motions; i++)
        if (cscene_same_name(cscene_motions[i], name)) return i;
    return -1;
}

/* Which BML holds a motion: an index of every motion member of the disc's root BMLs and the loose overlay files,
 * read from their headers once (on first need). A file named "...motion..." wins over another holding the same
 * motion (bm_ene_rappy_motion.bml over bm_ene_lappy_ap_es.bml, which has the same Rappy motions). */
typedef struct { char motion[0x21]; char bml[CEXT_MAX_FILE]; int pref; } CsceneMotionHome;
static CsceneMotionHome* cscene_homes;
static int cscene_homes_n = -1, cscene_homes_cap;
static void cscene_home_add_file(const char* bml, u32 off, u32 len) {
    static unsigned char head[0x40 + 0x40 * CSCENE_MAX_ENTRIES];
    if (strlen(bml) >= CEXT_MAX_FILE || !cscene_ext_is(bml, ".bml", NULL) || len < 0x80) return;
    const u32 want = len < sizeof head ? len : (u32)sizeof head;
    if (!host_disc_read(off, head, want) || !cscene_parse_members(head, want)) return;
    int pref = 0;
    for (const char* p = bml; *p && !pref; p++) pref = _strnicmp(p, "motion", 6) == 0;
    for (int m = 0; m < cscene_n_motions; m++) {
        int at = -1;
        for (int k = 0; k < cscene_homes_n && at < 0; k++)
            if (cscene_same_name(cscene_homes[k].motion, cscene_motions[m])) at = k;
        if (at >= 0) {
            if (pref > cscene_homes[at].pref) { snprintf(cscene_homes[at].bml, CEXT_MAX_FILE, "%s", bml); cscene_homes[at].pref = pref; }
            continue;
        }
        if (cscene_homes_n == cscene_homes_cap) {
            const int cap = cscene_homes_cap ? cscene_homes_cap * 2 : 1024;
            CsceneMotionHome* grown = (CsceneMotionHome*)realloc(cscene_homes, (size_t)cap * sizeof *grown);
            if (!grown) return;
            cscene_homes = grown;
            cscene_homes_cap = cap;
        }
        CsceneMotionHome* h = &cscene_homes[cscene_homes_n++];
        memcpy(h->motion, cscene_motions[m], sizeof h->motion);
        snprintf(h->bml, sizeof h->bml, "%s", bml);
        h->pref = pref;
    }
}
static const char* cscene_motion_home(const char* motion) {
    if (cscene_homes_n < 0) {
        cscene_homes_n = 0;
        const clock_t t0 = clock();
        int files = 0;
        for (u32 i = 0; i < mod_count; i++)   /* loose overlay files (a modpack's own files are found by name only) */
            if (!mod_files[i].pack_id && !(mod_files[i].local && mods_online)) { cscene_home_add_file(mod_files[i].rel, mod_files[i].voff, mod_files[i].len); files++; }
        if (host_fst) {   /* the disc's root files (a directory entry's +8 is the index after its last entry) */
            const char* strtab = (const char*)host_fst + host_fst_n * 12;
            for (u32 i = 1; i < host_fst_n;) {
                const u8* e = host_fst + i * 12;
                if (e[0]) { i = be32(e + 8) > i ? be32(e + 8) : i + 1; continue; }
                cscene_home_add_file(strtab + (be32(e) & 0xFFFFFFu), be32(e + 4), be32(e + 8));
                files++;
                i++;
            }
        }
        printf("  [ext] motion index: %d motions in %d files (%.0f ms)\n", cscene_homes_n, files,
               (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC);
    }
    for (int k = 0; k < cscene_homes_n; k++)
        if (cscene_same_name(cscene_homes[k].motion, motion)) return cscene_homes[k].bml;
    return NULL;
}

/* A shared load of a BML (1-based index into cscene_bmls; its obj is 0 when the load failed), or 0 when no entry is
 * free. Objects that use the same BML share one load. *disc_load is set when the file was read now. */
static int cscene_bml_acquire(CPUState* ctx, const char* id, const char* bml, int* disc_load) {
    for (int i = 0; i < CEXT_MAX_OBJECTS; i++) {
        CsceneBml* b = &cscene_bmls[i];
        if (b->refs <= 0 || !cscene_same_name(b->model, bml)) continue;
        b->refs++;
        if (b->obj) printf("  [ext] %s: shares the load of %s (%d users)\n", id, bml, b->refs);
        else printf("  [ext] %s: %s could not be loaded for another object; not retried\n", id, bml);
        return i + 1;
    }
    CsceneBml* b = NULL;
    int index = 0;
    for (int i = 0; i < CEXT_MAX_OBJECTS && !b; i++)
        if (cscene_bmls[i].refs <= 0) { b = &cscene_bmls[i]; index = i + 1; }
    if (!b) return 0;
    memset(b, 0, sizeof *b);
    snprintf(b->model, sizeof b->model, "%s", bml);
    b->refs = 1;   /* also when the load below fails: the other objects using the file do not retry it */
    *disc_load = 1;
    if (!cscene_members(bml)) {
        printf("  [ext] %s: %s is not on the disc or in the server's modpacks\n", id, bml);
        return index;
    }
    const int n_models = cscene_n_models, n_motions = cscene_n_motions, flag9 = cscene_flag9;
    const int ignore9 = flag9 && !cscene_inner_tex;   /* +9 without embedded textures: read it as 0 (see the header) */
    /* guest block: descriptor (0x10), model name list, motion name list (each ends with a 0 word), strings */
    u32 size = 0x10u + 4u * (u32)(n_models + 1) + 4u * (u32)(n_motions + 1) + (u32)strlen(bml) + 1u;
    for (int i = 0; i < n_models; i++) size += (u32)strlen(cscene_models[i]) + 1u;
    for (int i = 0; i < n_motions; i++) size += (u32)strlen(cscene_motions[i]) + 1u;
    size = (size + 31u) & ~31u;
    const u32 sz[1] = { size };
    const u32 forced_before = asset_memory_forced;
    asset_memory_force++;
    const u32 desc = host_guest_call(ctx, 0x8002C654u, 1, sz);              /* PSO3_SysAlloc */
    if (!desc) { asset_memory_force--; return index; }
    const u32 mlist = desc + 0x10u, olist = mlist + 4u * (u32)(n_models + 1);
    u32 str = olist + 4u * (u32)(n_motions + 1);
    gc_write_u32(ctx, desc, str);
    str = figure_skin_put(ctx, str, bml);
    for (int i = 0; i < n_models; i++) {
        gc_write_u32(ctx, mlist + 4u * (u32)i, str);
        str = figure_skin_put(ctx, str, cscene_models[i]);
    }
    gc_write_u32(ctx, mlist + 4u * (u32)n_models, 0);
    for (int i = 0; i < n_motions; i++) {
        gc_write_u32(ctx, olist + 4u * (u32)i, str);
        str = figure_skin_put(ctx, str, cscene_motions[i]);
    }
    gc_write_u32(ctx, olist + 4u * (u32)n_motions, 0);
    gc_write_u32(ctx, desc + 4u, mlist);
    gc_write_u32(ctx, desc + 8u, olist);
    gc_write_u32(ctx, desc + 0xCu, ((u32)n_models << 16) | (u32)n_motions);   /* s16 models, s16 motions */
    const u32 osz[1] = { 0x444u };
    const u32 obj = host_guest_call(ctx, 0x8002C654u, 1, osz);
    if (!obj) { asset_memory_force--; const u32 f[1] = { desc }; host_guest_call(ctx, 0x8002C634u, 1, f); return index; }
    const u32 args[7] = { obj, 1u, desc, 0, 0, 0, 0 };   /* mode 1: synchronous, own heap blocks (see figure_skin.h) */
    port_bml_ignore_flag9 = ignore9;
    host_guest_call(ctx, 0x8001C990u, 7, args);                            /* PSO3_TBinModel_LoadByName */
    port_bml_ignore_flag9 = 0;
    const u32 table = gc_read_u32(ctx, obj + 0x430u);
    int textures = 0, missing = 0;
    for (int i = 0; ignore9 && i < n_models && figure_skin_ram(ctx, table); i++) {   /* for the log: <member>.gvm found */
        const u32 w = gc_read_u32(ctx, table + 0x10u * (u32)i);
        if (w & 1u) textures++;
        else if (w & 2u) missing++;
    }
    asset_memory_force--;
    const u32 forced = asset_memory_forced - forced_before;
    if (!figure_skin_ram(ctx, table)) {
        /* the loader gave no model table (seen with bm_ene_bulc.bml: word 0 = 0x401, table 0) */
        printf("  [ext] %s: the game's loader could not read %s (word 0 %08X, %d model(s) / %d motion(s) asked, +9 %d)\n", id,
               bml, gc_read_u32(ctx, obj), n_models, n_motions, flag9);
        const u32 a[2] = { obj, 1u }; host_guest_call(ctx, 0x8001C7F8u, 2, a);
        const u32 f[1] = { desc }; host_guest_call(ctx, 0x8002C634u, 1, f);
        return index;
    }
    b->obj = obj;
    b->desc = desc;
    if (getenv("PSO_CEXT_TRACE")) {   /* test aid: the TBinModel's model table and motion table */
        const u32 mtab = gc_read_u32(ctx, obj + 0x434u);
        printf("  [ext] trace: obj %08X word0 %08X table %08X motions %08X, %u blocks in the PC arena%s\n", obj,
               gc_read_u32(ctx, obj), table, mtab, forced, obj >= CAELUM_ASSET_BASE && table >= CAELUM_ASSET_BASE ? "" : " (NOT all)");
        for (int i = 0; i < n_models; i++) {
            const u32 t = gc_read_u32(ctx, table + 16u * (u32)i + 12u);
            printf("  [ext] trace:   model %d: %08X %08X node %08X tex %08X", i, gc_read_u32(ctx, table + 16u * (u32)i),
                   gc_read_u32(ctx, table + 16u * (u32)i + 4u), gc_read_u32(ctx, table + 16u * (u32)i + 8u), t);
            if (figure_skin_ram(ctx, t)) printf(" -> %08X %08X %08X", gc_read_u32(ctx, t), gc_read_u32(ctx, t + 4u), gc_read_u32(ctx, t + 8u));
            printf("\n");
        }
    }
    printf("  [ext] %s: loaded %s (%d model%s, %d motion%s, %u blocks in PC memory)\n", id, bml, n_models,
           n_models == 1 ? "" : "s", n_motions, n_motions == 1 ? "" : "s", forced);
    if (textures || missing)
        printf("  [ext] %s: %s keeps no textures inside (header +9 read as 0); %d model%s took its own .gvm%s\n", id, bml, textures,
               textures == 1 ? "" : "s", missing ? ", some had none on the disc" : "");
    return index;
}

/* A motion of an object: its own BML's when it has one, else the BML that holds it (loaded too). Sets *index and,
 * for another file, *bml_index / *obj. */
static void cscene_find_motion(CPUState* ctx, const CsceneSlot* s, const char* name, int own, int* index, int* bml_index,
                               u32* obj, int* disc_load, const char* what) {
    *index = own;
    if (own >= 0 || !name[0]) return;
    const char* home = cscene_motion_home(name);
    if (!home) {
        printf("  [ext] %s: %s has no motion named %s (nor does any other BML); %s\n", s->id, s->model, name, what);
        return;
    }
    const int b = cscene_bml_acquire(ctx, s->id, home, disc_load);
    *bml_index = b;
    if (!b || !cscene_bmls[b - 1].obj || !cscene_members(home) || (*index = cscene_motion_in(name)) < 0) {
        *index = -1;
        printf("  [ext] %s: %s holds %s but could not be loaded; %s\n", s->id, home, name, what);
        return;
    }
    *obj = cscene_bmls[b - 1].obj;
    printf("  [ext] %s: motion %s from %s\n", s->id, name, home);
}

/* Set up one object: its model and motions, and the BML loads (shared with other objects using those files).
 * Returns 1 when the slot can be drawn, 0 when it failed (the reason is logged). *disc_load is 1 when a BML was read
 * now, 0 when earlier loads were shared or nothing was loaded. */
static int cscene_load(CPUState* ctx, CsceneSlot* s, int* disc_load) {
    *disc_load = 0;
    if (!cscene_members(s->model)) {
        printf("  [ext] %s: %s is not on the disc or in the server's modpacks\n", s->id, s->model);
        return 0;
    }
    if (!cscene_n_models) {
        printf("  [ext] %s: %s holds no model\n", s->id, s->model);
        return 0;
    }
    s->model_index = 0;
    if (s->part[0]) {
        s->model_index = -1;
        for (int i = 0; i < cscene_n_models; i++)
            if (cscene_same_name(cscene_models[i], s->part)) s->model_index = i;
        if (s->model_index < 0) {
            printf("  [ext] %s: %s has no model named %s\n", s->id, s->model, s->part);
            return 0;
        }
    }
    /* The game has two model formats with their own draw calls (see cscene_draw): GX-format (.gj: lobby and city
     * props) and chunk-format (.nj: players, NPCs, creatures). The member's extension decides, as the names in the
     * game's own BMLs do. A chunk model given to the .gj calls draws nothing and reads wild pointers (tested with
     * bm_obj_city_sonic.bml, 2026-11-24). */
    s->chunk = !cscene_ext_is(cscene_models[s->model_index], ".gj", NULL);
    s->motion_index = s->motion[0] ? cscene_motion_in(s->motion) : -1;
    s->move_index = s->move[0] ? cscene_motion_in(s->move) : -1;
    s->bml = cscene_bml_acquire(ctx, s->id, s->model, disc_load);
    if (!s->bml || !cscene_bmls[s->bml - 1].obj) return 0;
    s->obj = cscene_bmls[s->bml - 1].obj;
    /* A motion in another BML is loaded in a later tick: the game's loader takes one disc BML per tick, and a second
     * TBinModel_LoadByName right after the first found no file (no model table, counts 0; pettest 2026-11-29). */
    s->motions_pending = (s->motion[0] && s->motion_index < 0) || (s->move[0] && s->move_index < 0);
    return 1;
}

/* The motions of an object that come from another BML (see cscene_load). *disc_load: a BML was read now. */
static void cscene_load_motions(CPUState* ctx, CsceneSlot* s, int* disc_load) {
    s->motions_pending = 0;
    cscene_find_motion(ctx, s, s->motion, s->motion_index, &s->motion_index, &s->motion_bml, &s->motion_obj, disc_load,
                       "shown without motion");
    if (*disc_load && s->move[0] && s->move_index < 0 && cscene_motion_home(s->move) &&
        (!s->motion_bml || !cscene_same_name(cscene_motion_home(s->move), cscene_bmls[s->motion_bml - 1].model))) {
        s->motions_pending = 1;   /* the move is in yet another BML: one more tick */
        return;
    }
    cscene_find_motion(ctx, s, s->move, s->move_index, &s->move_index, &s->move_bml, &s->move_obj, disc_load,
                       "it moves with its own motion");
}

static const CextObject* cscene_room_object(const CsceneSlot* s) {
    const CextSnapshot* room = cext_room();
    for (unsigned i = 0; i < room->count; i++) {
        const CextObject* o = &room->objects[i];
        if (!strcmp(o->id, s->id) && !strcmp(o->model, s->model) && !strcmp(o->part, s->part) && !strcmp(o->motion, s->motion) &&
            !strcmp(o->move, s->move))
            return o;
    }
    return NULL;
}

static u32 cscene_local_player(CPUState* ctx) {
    const u32 slot = gc_read_u32(ctx, 0x80581F20u - 0x5BB8u);
    if (slot >= 12) return 0;
    const u32 me = gc_read_u32(ctx, 0x804A2D78u + 4u * slot);
    return (me >= GC_RAM_BASE && (u64)me + 0x44 <= GC_RAM_BASE + ctx->ram_size) ? me : 0;
}

static float cscene_f32(CPUState* ctx, u32 a) {
    const u32 w = gc_read_u32(ctx, a);
    float f;
    memcpy(&f, &w, 4);
    return f;
}

static void cscene_test_room(CPUState* ctx) {
    const char* path = getenv("PSO_CEXT_TEST");
    if (cscene_test_loaded || !path || !*path) return;
    const u32 me = cscene_local_player(ctx);
    if (!me) return;   /* wait for a scene with a player */
    cscene_test_loaded = 1;
    FILE* f = fopen(path, "rb");
    static char text[CEXT_MAX_SNAPSHOT];
    const size_t n = f ? fread(text, 1, sizeof text, f) : 0;
    if (f) fclose(f);
    if (!n || !cext_parse_snapshot(text, n, &cext_incoming)) {
        printf("  [ext] PSO_CEXT_TEST: %s is not a valid snapshot\n", path);
        fflush(stdout);
        return;
    }
    for (int i = 0; i < 3; i++) cscene_test_origin[i] = cscene_f32(ctx, me + 0x38 + 4 * i);
    cscene_test_has_origin = 1;
    /* a test room has no server to name lobby slots: its attached objects are attached to the local player */
    for (unsigned i = 0; i < cext_incoming.count; i++)
        if (cext_incoming.objects[i].attach >= 0) cext_incoming.objects[i].attach = (int)gc_read_u32(ctx, 0x8057C368u);
    cext_clock_offset_ms = cext_incoming.now_ms - cext_local_ms();
    cext_state = cext_incoming;
    cext_generation++;
    printf("  [ext] PSO_CEXT_TEST: %u object(s)%s around the player at %.1f %.1f %.1f (scene %u, slot %u)\n", cext_state.count,
           cext_state.has_music ? " and music" : "", cscene_test_origin[0], cscene_test_origin[1], cscene_test_origin[2],
           gc_read_u32(ctx, 0x80496520u), gc_read_u32(ctx, 0x8057C368u));
    fflush(stdout);
}

static void cscene_music_tick(CPUState* ctx) {
    const CextSnapshot* room = cext_room();
    const char* want = room->has_music ? room->music : "";
    if (!strcmp(want, cscene_music)) return;
    if (*want) {
        u32 off = 0, len = 0;
        snprintf(cscene_music, sizeof cscene_music, "%s", want);
        cscene_music_ok = 0;
        cscene_music_scene = gc_read_u32(ctx, 0x80496520u);
        if (!host_fst_find_exact(want, &off, &len) || !len) {
            printf("  [ext] music %s is not on the disc or in the server's modpacks\n", want);
            fflush(stdout);
            cext_report_asset(want, 0);
            return;   /* remembered as "playing" so it is not retried; the lobby music goes on */
        }
        double at = (double)(cext_server_now_ms() - room->music_start_ms) / 1000.0;
        if (at < 0) at = 0;
        host_audio_seek_next(want, at);
        lobby_ext_put(ctx, CSCENE_NAME_ADDR, want, 64);
        guest_call(ctx, 0x8013125Cu, CSCENE_NAME_ADDR);                    /* PSO3_BGM_PlayFile */
        cscene_music_ok = 1;
        printf("  [ext] music %s from %.1f s\n", want, at);
    } else {
        const int was_playing = cscene_music_ok;
        cscene_music[0] = 0;
        cscene_music_ok = 0;
        if (!was_playing) return;
        guest_call(ctx, 0x800B7438u);                                      /* PSO3_Lobby_PlaySeasonalBgm: back to normal */
        printf("  [ext] music ended: the lobby's own music again\n");
    }
    fflush(stdout);
}

/* Once per game tick (PADRead): load, free, music. Guest calls happen only when the room holds something. */
static void cscene_tick(CPUState* ctx) {
    cscene_tick_count++;
    if (getenv("PSO_CEXT_TEST")) {
        cscene_test_room(ctx);
        const char* clear = getenv("PSO_CEXT_TEST_CLEAR");   /* test aid: empty the room after that many ticks */
        static u32 test_ticks;
        if (clear && cscene_test_loaded && ++test_ticks == (u32)atoi(clear)) cext_clear("PSO_CEXT_TEST_CLEAR");
    }
    if (cscene_generation == cext_generation && !cscene_any_loaded() && !cscene_music[0] && !cext_room()->has_music) return;
    u32 gpr[32]; f64 fpr[32], ps1[32];
    const u32 lr = ctx->lr, ctr = ctx->ctr, cr = ctx->cr, xer = ctx->xer, fpscr = ctx->fpscr;
    memcpy(gpr, ctx->gpr, sizeof gpr); memcpy(fpr, ctx->fpr, sizeof fpr); memcpy(ps1, ctx->ps1, sizeof ps1);
    const u32 scene = gc_read_u32(ctx, 0x80496520u), pending = gc_read_u32(ctx, 0x80496530u);
    if (cscene_music[0] && (scene != cscene_music_scene || pending)) {
        cscene_music[0] = 0;   /* the scene with that music is gone; the next scene starts its own */
        cscene_music_ok = 0;
    }
    if (cscene_any_loaded() && (scene != cscene_scene || pending)) {
        /* the scene is going away: give the models back while its heaps still exist */
        for (int i = 0; i < CEXT_MAX_OBJECTS; i++) cscene_release(ctx, &cscene_slots[i], 1);
        cscene_generation = ~0u;
        printf("  [ext] scene change: extension objects unloaded\n");
        fflush(stdout);
    }
    if (!pending && cscene_local_player(ctx)) {
        if (cscene_generation != cext_generation) {
            const CextSnapshot* room = cext_room();
            int busy = 0;
            for (int i = 0; i < CEXT_MAX_OBJECTS; i++)   /* objects that left the room or changed their files */
                if (cscene_slots[i].state && !cscene_room_object(&cscene_slots[i])) cscene_release(ctx, &cscene_slots[i], 1);
            for (int i = 0; i < CEXT_MAX_OBJECTS && !busy; i++)   /* motions from other BMLs, one read per tick */
                if (cscene_slots[i].state == 1 && cscene_slots[i].motions_pending) cscene_load_motions(ctx, &cscene_slots[i], &busy);
            for (unsigned k = 0; k < room->count && !busy; k++) {
                const CextObject* o = &room->objects[k];
                int have = 0, free_slot = -1;
                for (int i = 0; i < CEXT_MAX_OBJECTS; i++) {
                    if (cscene_slots[i].state && cscene_room_object(&cscene_slots[i]) == o) have = 1;
                    if (!cscene_slots[i].state && free_slot < 0) free_slot = i;
                }
                if (have || free_slot < 0) continue;
                CsceneSlot* s = &cscene_slots[free_slot];
                memset(s, 0, sizeof *s);
                snprintf(s->id, sizeof s->id, "%s", o->id);
                snprintf(s->model, sizeof s->model, "%s", o->model);
                snprintf(s->part, sizeof s->part, "%s", o->part);
                snprintf(s->motion, sizeof s->motion, "%s", o->motion);
                snprintf(s->move, sizeof s->move, "%s", o->move);
                int disc_load = 0;
                s->state = cscene_load(ctx, s, &disc_load) ? 1 : 2;
                cscene_scene = scene;
                cext_report_asset(s->id, s->state == 1);
                fflush(stdout);
                busy = disc_load;   /* one BML read per tick; a shared load costs nothing, so the next object follows */
            }
            for (int i = 0; i < CEXT_MAX_OBJECTS && !busy; i++)
                if (cscene_slots[i].state == 1 && cscene_slots[i].motions_pending) busy = 1;   /* not done yet */
            if (!busy) cscene_generation = cext_generation;
        }
        cscene_music_tick(ctx);
    }
    memcpy(ctx->gpr, gpr, sizeof gpr); memcpy(ctx->fpr, fpr, sizeof fpr); memcpy(ctx->ps1, ps1, sizeof ps1);
    ctx->lr = lr; ctx->ctr = ctr; ctx->cr = cr; ctx->xer = xer; ctx->fpscr = fpscr;
}

/* The object's model node and texture list, or 0 when it cannot be drawn now. */
static int cscene_model(CPUState* ctx, const CsceneSlot* s, u32* node, u32* tex) {
    if (s->state != 1 || !s->obj || !(gc_read_u32(ctx, s->obj) & 0x400u)) return 0;   /* TBinModel: load finished */
    const u32 table = gc_read_u32(ctx, s->obj + 0x430u);
    if (table < GC_RAM_BASE || (u64)table + 0x10u * (u32)(s->model_index + 1) > GC_RAM_BASE + ctx->ram_size) return 0;
    *node = gc_read_u32(ctx, table + 0x10u * (u32)s->model_index + 8u);
    *tex = gc_read_u32(ctx, table + 0x10u * (u32)s->model_index + 0xCu);
    /* A BML whose models share one texture set keeps the list on an earlier model only (bm_obj_city_sonic.bml:
     * model 0 has it, 1-3 have 0). Without a list the materials would read whatever list was set last. */
    for (int m = s->model_index - 1; !*tex && m >= 0; m--) *tex = gc_read_u32(ctx, table + 0x10u * (u32)m + 0xCu);
    return figure_skin_ram(ctx, *node) && figure_skin_ram(ctx, *tex);
}

static u32 cscene_angle(double degrees) { return (u32)(s32)lrint(degrees * 65536.0 / 360.0) & 0xFFFFu; }

/* On the current matrix: translate, turn (ry, then rx, rz), scale. */
static void cscene_place(CPUState* ctx, float x, float y, float z, double ry, const CextObject* o) {
    ctx->fpr[1] = ctx->ps1[1] = x; ctx->fpr[2] = ctx->ps1[2] = y; ctx->fpr[3] = ctx->ps1[3] = z;
    guest_call(ctx, 0x80387CA8u, 0);                                        /* PSO3_Nj_TranslateM */
    guest_call(ctx, 0x80387898u, 0, cscene_angle(ry));                      /* PSO3_Nj_RotateY */
    if (o->rx != 0.0f) guest_call(ctx, 0x80387D2Cu, 0, cscene_angle(o->rx));   /* PSO3_Nj_RotateX */
    if (o->rz != 0.0f) guest_call(ctx, 0x80387920u, 0, cscene_angle(o->rz));   /* PSO3_Nj_RotateZ */
    ctx->fpr[1] = ctx->ps1[1] = o->scale; ctx->fpr[2] = ctx->ps1[2] = o->scale; ctx->fpr[3] = ctx->ps1[3] = o->scale;
    guest_call(ctx, 0x803871E0u, 0);                                        /* PSO3_Nj_Scale */
}

/* A motion of a TBinModel (index -1: none), or 0 when it is not in RAM. */
static u32 cscene_motion(CPUState* ctx, const CsceneSlot* s, u32 motion_obj, int motion_index) {
    if (motion_index < 0) return 0;
    const u32 motion = guest_call(ctx, 0x8001B688u, motion_obj ? motion_obj : s->obj, (u32)motion_index);   /* PSO3_BinModel_GetMotion */
    return figure_skin_ram(ctx, motion) ? motion : 0;
}

/* The frame of a motion at `now`: every motion of an object runs on the object's clock (start_ms). */
static double cscene_frame(CPUState* ctx, const CextObject* o, u32 motion, long long now) {
    const u32 length = gc_read_u32(ctx, motion + 4u);
    double frame = (double)(now - o->start_ms) * CSCENE_FPS / 1000.0;
    if (frame < 0 || !length) frame = 0;
    else if (o->loop) frame = fmod(frame, (double)length);
    else if (frame > (double)length - 1.0) frame = (double)length - 1.0;
    return frame;
}

/* Pets: which motions to blend while the drawn motion changes (idle <-> move). Records a change, then gives the
 * motion fading out and the weight of the new one (0..1, eased); *from_index stays -1 when no fade is running.
 * Turning back during a fade continues from the same mix instead of jumping. */
static void cscene_pet_fade(CsceneSlot* s, int index, u32 obj, long long now, int* from_index, u32* from_obj, float* weight) {
    /* test aid: PSO_CEXT_PET_FADE_MS=<ms> lengthens the fade (unpaced test runs pass 250 ms in a frame or two) */
    static long long fade_ms = -1;
    if (fade_ms < 0) {
        const char* e = getenv("PSO_CEXT_PET_FADE_MS");
        fade_ms = (e && atoll(e) > 0) ? atoll(e) : CSCENE_PET_FADE_MS;
    }
    *from_index = -1;
    *from_obj = 0;
    *weight = 1.0f;
    if (!s->shown_set) {
        s->shown_set = 1;
        s->shown_index = index;
        s->shown_obj = obj;
        s->fade_start_ms = 0;
        return;
    }
    if (index != s->shown_index || obj != s->shown_obj) {
        const long long elapsed = s->fade_start_ms ? now - s->fade_start_ms : fade_ms;
        if (s->fade_start_ms && elapsed < fade_ms && index == s->from_index && obj == s->from_obj) {
            s->fade_start_ms = now - (fade_ms - elapsed);   /* back to where the mix was */
        } else {
            s->fade_start_ms = now;
        }
        if (getenv("PSO_CEXT_TRACE")) {
            /* the mix it starts from: 1.0 = the old motion alone, less when it turns back during a fade */
            printf("  [ext] trace: %s fades motion %d -> %d over %lld ms (starting %lld ms in)\n", s->id, s->shown_index,
                   index, fade_ms, now - s->fade_start_ms);
            fflush(stdout);
        }
        s->from_index = s->shown_index;
        s->from_obj = s->shown_obj;
        s->shown_index = index;
        s->shown_obj = obj;
    }
    if (!s->fade_start_ms) return;
    const long long t = now - s->fade_start_ms;
    if (t >= fade_ms || t < 0 || s->from_index < 0 || index < 0) {
        s->fade_start_ms = 0;
        return;
    }
    const float x = (float)t / (float)fade_ms;
    *weight = x * x * (3.0f - 2.0f * x);   /* ease in and out */
    *from_index = s->from_index;
    *from_obj = s->from_obj;
}

static u32 cscene_float_bits(float v) {
    u32 bits;
    memcpy(&bits, &v, sizeof bits);
    return bits;
}

/* The model with its motion (motion_index -1: none) on the current matrix. from_index >= 0 (pets, chunk models): the
 * motion is blended with from_index's motion, `weight` being the share of the new one. Returns 1 when a motion was
 * used. */
static int cscene_body(CPUState* ctx, const CsceneSlot* s, const CextObject* o, u32 motion_obj, int motion_index, u32 node, u32 tex,
                       long long now, u32 from_obj, int from_index, float weight) {
    guest_call(ctx, 0x80388E20u, tex);                                      /* PSO3_Nj_SetTexList */
    const u32 motion = cscene_motion(ctx, s, motion_obj, motion_index);
    const double frame = motion ? cscene_frame(ctx, o, motion, now) : 0.0;
    const u32 from = (s->chunk && motion && from_index >= 0 && weight < 1.0f) ? cscene_motion(ctx, s, from_obj, from_index) : 0;
    if (s->chunk) {
        /* chunk models: the calls of PSO3_TObjMotion_DrawSkinned 800A0704 (how NPCs and players are drawn) -
         * rotation interpolation on, no motion callback, 80393F14 (node, motion, frame) or 80393ADC (node),
         * then the blend state and the interpolation put back */
        guest_call(ctx, 0x80393FE4u);                                       /* PSO3_Nj_MotionRotAltInterpOn */
        if (from) {
            /* a cross-fade, as the game blends an object's two motions (fieldobj.c draw_motion_envmap):
             * Nj_DrawMotionBlendEnvMap 80393EB4 (node, {motion a, motion b, frame a, frame b}, f1 = weight of b) */
            gc_write_u32(ctx, CSCENE_BLEND_ADDR, from);
            gc_write_u32(ctx, CSCENE_BLEND_ADDR + 4u, motion);
            gc_write_u32(ctx, CSCENE_BLEND_ADDR + 8u, cscene_float_bits((float)cscene_frame(ctx, o, from, now)));
            gc_write_u32(ctx, CSCENE_BLEND_ADDR + 12u, cscene_float_bits((float)frame));
            ctx->fpr[1] = ctx->ps1[1] = weight;
            guest_call(ctx, 0x80393EB4u, node, CSCENE_BLEND_ADDR);          /* Nj_DrawMotionBlendEnvMap */
        } else if (motion) {
            guest_call(ctx, 0x80394100u, 0);                                /* PSO3_Nj_SetMotionCallback(none) */
            ctx->fpr[1] = ctx->ps1[1] = (float)frame;
            guest_call(ctx, 0x80393F14u, node, motion);                     /* PSO3_Nj_DrawMotionEnvMap: chunk draw with motion */
        } else {
            guest_call(ctx, 0x80393ADCu, node);                             /* PSO3_Nj_DrawObjectEnvMap: chunk draw */
        }
        guest_call(ctx, 0x8009F584u);                                       /* PSO3_Nj_SetBlendSrcAlpha */
        guest_call(ctx, 0x80393FF0u);                                       /* PSO3_Nj_MotionRotAltInterpOff */
    } else if (motion) {
        ctx->fpr[1] = ctx->ps1[1] = (float)frame;
        guest_call(ctx, 0x8038AFF0u, node, motion);                         /* PSO3_Nj_DrawMotion */
    } else {
        guest_call(ctx, 0x80389B50u, node);                                 /* PSO3_Nj_DrawObject */
    }
    return motion != 0;
}

/* The player object in a lobby slot, or 0. */
static u32 cscene_player(CPUState* ctx, int slot) {
    if (slot < 0 || slot >= 12) return 0;
    const u32 p = gc_read_u32(ctx, 0x804A2D78u + 4u * (u32)slot);
    return (p >= GC_RAM_BASE && (u64)p + 0x900u <= GC_RAM_BASE + ctx->ram_size) ? p : 0;
}

static void cscene_announce(CsceneSlot* s, const char* where, int moving) {
    if (s->announced) return;
    s->announced = 1;
    printf("  [ext] %s: drawn %s%s%s\n", s->id, where, moving ? " with its motion" : "", s->chunk ? " (character-format model)" : "");
    fflush(stdout);
}

/* A pet: one step after its player (see the header). Returns 0 when the player is not in the room. */
static int cscene_pet_step(CPUState* ctx, CsceneSlot* s, const CextObject* o) {
    const u32 p = cscene_player(ctx, o->attach);
    if (!p) { s->pet_have = 0; return 0; }
    const double a = (double)(s16)(u16)gc_read_u32(ctx, p + 0x60u) * (6.283185307179586 / 65536.0);
    const double c = cos(a), sn = sin(a);
    const float target[3] = {cscene_f32(ctx, p + 0x38u) + (float)(o->x * c + o->z * sn), cscene_f32(ctx, p + 0x3Cu) + o->y,
                             cscene_f32(ctx, p + 0x40u) + (float)(-o->x * sn + o->z * c)};
    if (!(target[0] == target[0] && target[1] == target[1] && target[2] == target[2])) return 0;
    const float dx = target[0] - s->pet[0], dz = target[2] - s->pet[2];
    const float dist = sqrtf(dx * dx + dz * dz);
    if (!s->pet_have || dist > 150.0f) {
        memcpy(s->pet, target, sizeof s->pet);
        s->pet_yaw = (float)a;
        s->pet_have = 1;
        s->pet_moving = 0;
        return 1;
    }
    for (int i = 0; i < 3; i++) s->pet[i] += (target[i] - s->pet[i]) * 0.08f;
    if (dist > 1.5f) {   /* turn toward where it goes */
        double turn = atan2((double)dx, (double)dz) - (double)s->pet_yaw;
        while (turn > 3.141592653589793) turn -= 6.283185307179586;
        while (turn < -3.141592653589793) turn += 6.283185307179586;
        s->pet_yaw += (float)(turn * 0.2);
    }
    const int moving = dist > 2.0f;
    if (moving != s->pet_moving && getenv("PSO_CEXT_TRACE")) {
        printf("  [ext] trace: %s %s (%.1f units from its place, player at %.1f %.1f)\n", s->id,
               moving ? "starts moving" : "stops", dist, target[0], target[2]);
        fflush(stdout);
    }
    s->pet_moving = moving;
    return 1;
}

/* Draw every loaded, shown room object and every pet (called inside the local player's render). */
static void cscene_draw(CPUState* ctx) {
    const long long now = cext_server_now_ms();
    for (int i = 0; i < CEXT_MAX_OBJECTS; i++) {
        CsceneSlot* s = &cscene_slots[i];
        const CextObject* o = s->state == 1 ? cscene_room_object(s) : NULL;
        u32 node = 0, tex = 0;
        if (!o || !o->show || (o->attach >= 0 && !o->follow) || !cscene_model(ctx, s, &node, &tex)) continue;
        float x = o->x, y = o->y, z = o->z;
        double ry = o->ry;
        int motion_index = s->motion_index;
        u32 motion_obj = s->motion_obj;
        int from_index = -1;
        u32 from_obj = 0;
        float weight = 1.0f;
        if (o->follow) {
            if (!cscene_pet_step(ctx, s, o)) continue;
            x = s->pet[0]; y = s->pet[1]; z = s->pet[2];
            ry += (double)s->pet_yaw * (180.0 / 3.141592653589793);
            if (s->pet_moving && s->move_index >= 0) { motion_index = s->move_index; motion_obj = s->move_obj; }
            cscene_pet_fade(s, motion_index, motion_obj, now, &from_index, &from_obj, &weight);
        } else if (cscene_test_has_origin) {
            if (getenv("PSO_CEXT_TEST_VIEW")) {
                /* test aid: x/y/z are right/up/forward offsets from the camera. The matrix at 0x80496650 is the
                 * camera's world matrix, 3 rows of 4: the columns are right, up, back and the camera position
                 * (a city state: columns (0,0,-1), (-.447,.894,0), (.894,.447,0), (47,44,-240) with the player at
                 * (35,20,-245)). */
                float m[12];
                for (int k = 0; k < 12; k++) m[k] = cscene_f32(ctx, 0x80496650u + 4u * (u32)k);
                const float ox = o->x, oy = o->y, oz = o->z;
                x = m[3] + m[0] * ox + m[1] * oy - m[2] * oz;
                y = m[7] + m[4] * ox + m[5] * oy - m[6] * oz;
                z = m[11] + m[8] * ox + m[9] * oy - m[10] * oz;
            } else {
                x += cscene_test_origin[0]; y += cscene_test_origin[1]; z += cscene_test_origin[2];
            }
        }
        guest_call(ctx, 0x803881B4u);                                       /* PSO3_Nj_PushMatrix */
        cscene_place(ctx, x, y, z, ry, o);
        const int moving = cscene_body(ctx, s, o, motion_obj, motion_index, node, tex, now, from_obj, from_index, weight);
        guest_call(ctx, 0x80388200u);                                       /* PSO3_Nj_PopMatrix */
        char where[96];
        if (o->follow) snprintf(where, sizeof where, "following player %d, at %.1f %.1f %.1f", o->attach, x, y, z);
        else snprintf(where, sizeof where, "at %.1f %.1f %.1f", x, y, z);
        cscene_announce(s, where, moving);
    }
}

/* The objects attached to this player's root or bones (called from its DrawAttachedParts; see the header). */
static void cscene_draw_attached(CPUState* ctx, u32 player) {
    int slot = -1;
    for (int k = 0; k < 12 && slot < 0; k++)
        if (cscene_player(ctx, k) == player) slot = k;
    if (slot < 0) return;
    const long long now = cext_server_now_ms();
    const u32 pool = gc_read_u32(ctx, player + 0xE0u);
    const int pool_ok = pool >= GC_RAM_BASE && (u64)pool + (CEXT_MAX_BONE + 1u) * 0x30u <= GC_RAM_BASE + ctx->ram_size;
    for (int i = 0; i < CEXT_MAX_OBJECTS; i++) {
        CsceneSlot* s = &cscene_slots[i];
        const CextObject* o = s->state == 1 ? cscene_room_object(s) : NULL;
        u32 node = 0, tex = 0;
        if (!o || !o->show || o->attach != slot || o->follow || (o->bone >= 0 && !pool_ok) || !cscene_model(ctx, s, &node, &tex)) continue;
        float x = o->x, y = o->y, z = o->z;
        if (o->bone >= 0 && o->upright) {
            /* the node's place in the player's frame: solve cur * L = node - cur.t (cur: the current matrix, 3 x 4) */
            /* Ninja keeps its matrix stack in the locked-cache scratchpad (0xE0000090 in a city state; host.c lc_read) */
            const u32 cm = gc_read_u32(ctx, ctx->gpr[13] - 0x31ACu);
            const int in_lc = lc_hit(cm, 0x30);
            if (!in_lc && (cm < GC_RAM_BASE || (u64)cm + 0x30u > GC_RAM_BASE + ctx->ram_size)) {
                if (getenv("PSO_CEXT_TRACE") && !s->announced) { printf("  [ext] trace: %s: no current matrix (r13 %08X -> %08X)\n", s->id, ctx->gpr[13], cm); s->announced = 1; }
                continue;
            }
            float m[12];
            for (int k = 0; k < 12; k++) {
                if (in_lc) { const u32 w = (u32)lc_read(cm + 4u * (u32)k, 4); memcpy(&m[k], &w, 4); }
                else m[k] = cscene_f32(ctx, cm + 4u * (u32)k);
            }
            const u32 nb = pool + 0x30u * (u32)o->bone;
            const double d[3] = {cscene_f32(ctx, nb + 0x0Cu) - m[3], cscene_f32(ctx, nb + 0x1Cu) - m[7], cscene_f32(ctx, nb + 0x2Cu) - m[11]};
            const double a = m[0], b = m[1], c = m[2], e = m[4], f = m[5], g = m[6], h = m[8], i2 = m[9], j = m[10];
            const double det = a * (f * j - g * i2) - b * (e * j - g * h) + c * (e * i2 - f * h);
            if (!(fabs(det) > 1e-9)) {
                if (getenv("PSO_CEXT_TRACE") && !s->announced) { printf("  [ext] trace: %s: current matrix %08X not invertible (det %g)\n", s->id, cm, det); s->announced = 1; }
                continue;
            }
            x += (float)(((f * j - g * i2) * d[0] - (b * j - c * i2) * d[1] + (b * g - c * f) * d[2]) / det);
            y += (float)((-(e * j - g * h) * d[0] + (a * j - c * h) * d[1] - (a * g - c * e) * d[2]) / det);
            z += (float)(((e * i2 - f * h) * d[0] - (a * i2 - b * h) * d[1] + (a * f - b * e) * d[2]) / det);
            guest_call(ctx, 0x803881B4u);                                   /* PSO3_Nj_PushMatrix: the player's own */
        } else if (o->bone >= 0) guest_call(ctx, 0x80387E78u, pool + 0x30u * (u32)o->bone);   /* PSO3_Nj_PushMatrixFrom: the node's matrix */
        else guest_call(ctx, 0x803881B4u);                                  /* PSO3_Nj_PushMatrix: the player's own */
        cscene_place(ctx, x, y, z, o->ry, o);
        const int moving = cscene_body(ctx, s, o, s->motion_obj, s->motion_index, node, tex, now, 0, -1, 1.0f);
        guest_call(ctx, 0x80388200u);                                       /* PSO3_Nj_PopMatrix */
        if (o->bone >= 0 && o->upright && !s->announced && getenv("PSO_CEXT_TRACE")) {
            printf("  [ext] trace: node %d place in the player's frame: %.2f %.2f %.2f\n", o->bone, x - o->x, y - o->y, z - o->z);
        }
        if (o->bone >= 0 && !s->announced && getenv("PSO_CEXT_TRACE")) {
            /* test aid: the node's axes in the player's frame (x = the player's side, y = up, z = forward). The node
             * matrix is view space; the camera's world matrix 0x80496650 takes it to world, the facing to the player. */
            float cam[12], nm[12], w[9];
            for (int k = 0; k < 12; k++) cam[k] = cscene_f32(ctx, 0x80496650u + 4u * (u32)k);
            for (int k = 0; k < 12; k++) nm[k] = cscene_f32(ctx, pool + 0x30u * (u32)o->bone + 4u * (u32)k);
            for (int r = 0; r < 3; r++)
                for (int c = 0; c < 3; c++) w[r * 3 + c] = cam[r * 4] * nm[c] + cam[r * 4 + 1] * nm[4 + c] + cam[r * 4 + 2] * nm[8 + c];
            const double a = (double)(s16)(u16)gc_read_u32(ctx, player + 0x60u) * (6.283185307179586 / 65536.0);
            const double c = cos(a), sn = sin(a);
            static const char axis[3] = {'x', 'y', 'z'};
            for (int col = 0; col < 3; col++) {   /* world (X, Y, Z) of the node's axis, then turned back by the facing */
                const double X = w[col], Y = w[3 + col], Z = w[6 + col];
                const double len = sqrt(X * X + Y * Y + Z * Z);
                printf("  [ext] trace: node %d %c axis in the player's frame: side %.2f up %.2f forward %.2f (length %.2f)\n",
                       o->bone, axis[col], (X * c - Z * sn) / len, Y / len, (X * sn + Z * c) / len, len);
            }
        }
        char where[64];
        if (o->bone >= 0) snprintf(where, sizeof where, "on player %d, node %d", slot, o->bone);
        else snprintf(where, sizeof where, "on player %d", slot);
        cscene_announce(s, where, moving);
    }
}

/* true: handled; false: the original function runs. */
static bool cscene_call(CPUState* ctx, u32 address) {
    if (address == 0x800B7438u && cscene_music_ok && cext_room()->has_music) {   /* Lobby_PlaySeasonalBgm: held */
        ctx->pc = ctx->lr & ~3u;
        return true;
    }
    if (address == 0x800D818Cu && cscene_any_loaded()) {                   /* PSO3_TObjPlayer_DrawAttachedParts */
        /* Every call, like the game's own head parts: the normal pass (TObjPlayer_Render) and the silhouette pass
         * (TObjPlayer_Render2 800D8808: flag 0x400, white material, the outline seen through walls). */
        const u32 player = ctx->gpr[3];
        if (gc_read_u32(ctx, 0x80496520u) != cscene_scene || gc_read_u32(ctx, 0x80496530u)) return false;
        u32 gpr[32]; f64 fpr[32], ps1[32];
        const u32 lr = ctx->lr, ctr = ctx->ctr, cr = ctx->cr, xer = ctx->xer, fpscr = ctx->fpscr, pc = ctx->pc;
        memcpy(gpr, ctx->gpr, sizeof gpr); memcpy(fpr, ctx->fpr, sizeof fpr); memcpy(ps1, ctx->ps1, sizeof ps1);
        cscene_draw_attached(ctx, player);
        memcpy(ctx->gpr, gpr, sizeof gpr); memcpy(ctx->fpr, fpr, sizeof fpr); memcpy(ctx->ps1, ps1, sizeof ps1);
        ctx->lr = lr; ctx->ctr = ctr; ctx->cr = cr; ctx->xer = xer; ctx->fpscr = fpscr; ctx->pc = pc;
        return false;   /* then the game's own head parts */
    }
    if (address != 0x800D84D8u || !cscene_any_loaded()) return false;       /* PSO3_TObjPlayer_Render */
    if (ctx->gpr[3] != cscene_local_player(ctx) || cscene_draw_tick == cscene_tick_count) return false;
    if (gc_read_u32(ctx, 0x80496520u) != cscene_scene || gc_read_u32(ctx, 0x80496530u)) return false;
    cscene_draw_tick = cscene_tick_count;
    u32 gpr[32]; f64 fpr[32], ps1[32];
    const u32 lr = ctx->lr, ctr = ctx->ctr, cr = ctx->cr, xer = ctx->xer, fpscr = ctx->fpscr, pc = ctx->pc;
    memcpy(gpr, ctx->gpr, sizeof gpr); memcpy(fpr, ctx->fpr, sizeof fpr); memcpy(ps1, ctx->ps1, sizeof ps1);
    cscene_draw(ctx);
    memcpy(ctx->gpr, gpr, sizeof gpr); memcpy(ctx->fpr, fpr, sizeof fpr); memcpy(ctx->ps1, ps1, sizeof ps1);
    ctx->lr = lr; ctx->ctr = ctr; ctx->cr = cr; ctx->xer = xer; ctx->fpscr = fpscr; ctx->pc = pc;
    return false;
}

#endif
