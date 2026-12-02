/* figure_skin.h - per-card figure skins: a modpack gives a creature card its own 3D model
 * (pso_ep3_caelum_figure_skins.md). Included after host_guest_call and the GC memory helpers in host.c.
 *
 * caelum_card_skin.txt in an active modpack: one "<card id> <BML file> [model index]" per line ('#' comments). The
 * card id may be a stock card or a new card of the pack (caelum_card_alias.txt). The BML can be any disc file -
 * for example an unused Episode I/II model such as bm_ene_bm1_shark.bml - or a file the pack adds. Read once, like
 * the card aliases (Caelum restarts when the active modpacks change); local mods are not served online.
 *
 * How a creature figure gets its model (PAL): PSO3_TCFigureCreatureBase_Update 8020E7A4 calls the class's
 * LoadModels (vtable +0x4C) every frame until it returns 1, then InitModel (+0x50) once. InitModel copies the
 * class's loaded model into the instance: node tree at fig + 0x34, texture list at fig + 0xFC (47 classes store them
 * directly, the bosses through PSO3_TCFigureCreatureBase_SetMotionAndTexlist 80212780), radius at fig + 0x210 (from
 * PSO3_NjNode_MaxReach 8020CA20). The motions come from the class and address the nodes by order.
 *
 * The hooks (one row per class in port/figure_skin_addrs.inc; these functions are only reached through the vtable,
 * so the dispatcher always asks the host):
 *   LoadModels - after the original returns 1, a skinned card loads its skin with the game's BML loader
 *                (PSO3_SysAlloc 0x444 + PSO3_TBinModel_LoadByName 8001C990, mode 1 = synchronous, a descriptor
 *                {BML name, model member names, motion member names (none), s16 models, s16 motions} built in guest
 *                memory from the BML header). It answers 0 until the load is ready (TBinModel word 0 bit 0x400), so
 *                the figure waits for it as for its own files; a load not ready after FIGURE_SKIN_WAIT calls is dropped.
 *   InitModel  - after the original, the skin's model replaces fig + 0x34 / + 0xFC when its node tree has the same
 *                parent list as the stock one (otherwise the class motions would move the wrong nodes: the stock
 *                model stays and the console says why). + 0x210 follows when the class derived it from the model.
 *   Dtor       - after the original, the skin's TBinModel is released (PSO3_TBinModel_Release 8001C7F8 with free)
 *                and the descriptor freed (PSO3_SysFree 8002C634).
 * Card id: s16 at [fig + 0x198] + 0xD8 + 6 (the card slot's record, PSO3_CardSlot_GetSubD8 80144FA0), the card's
 * own id (a new card keeps its id there; only the table lookups alias it). */
#ifndef PSO_FIGURE_SKIN_H
#define PSO_FIGURE_SKIN_H
#include <ctype.h>

typedef struct { u32 load, init, dtor; } FigureSkinClass;
static const FigureSkinClass figure_skin_classes[] = {
#include "../port/figure_skin_addrs.inc"
};
#define FIGURE_SKIN_CLASSES ((int)(sizeof figure_skin_classes / sizeof figure_skin_classes[0]))
#define FIGURE_SKIN_SLOTS 64
#define FIGURE_SKIN_WAIT 1800          /* LoadModels calls (about 30 s) before a skin load is given up */
#define FIGURE_SKIN_MAX_ENTRIES 64      /* BML header entries read */

typedef struct { char bml[48]; int model; } FigureSkinRule;
typedef struct { u32 fig, obj, desc; int card, model, state, waits; } FigureSkinSlot;   /* state 1 loading, 2 ready, 3 failed */
static FigureSkinRule* figure_skin_rules;   /* [1000], NULL until read; rule.bml[0] == 0: no skin */
static FigureSkinSlot figure_skin_slots[FIGURE_SKIN_SLOTS];

/* a C string into guest memory at a; returns the address after its terminator */
static u32 figure_skin_put(CPUState* ctx, u32 a, const char* s) {
    const size_t n = strlen(s) + 1;
    memcpy(ctx->ram + (a - GC_RAM_BASE), s, n);
    return a + (u32)n;
}

static int figure_skin_file_ok(const char* s) {
    size_t n = strlen(s);
    if (n < 5 || n >= 48) return 0;
    for (size_t i = 0; i < n; i++)
        if (!(isalnum((unsigned char)s[i]) || s[i] == '_' || s[i] == '-' || s[i] == '.')) return 0;
    return 1;
}
static int figure_skin_name_ok(const char* s) {
    const size_t n = strlen(s);
    return figure_skin_file_ok(s) && (!strcmp(s + n - 4, ".bml") || !strcmp(s + n - 4, ".BML"));
}

/* Item card skins (pso_ep3_caelum_figure_skins.md, items): an item card's look is the story character's equipped item.
 * PSO3_TCFigureHumor_SetEquipVisualForCard 801FFD2C finds the card's item code; TCFigureHumor_EquipItem 801F48D0
 * makes the TItem and keeps the card reference at item + 0xFC; PSO3_TItemEquipBase_LookupEffectId 80066AF0 builds the
 * item bytes {kind, sub, byte EE} and PSO3_ItemPMT_ReadEntryCopy 8006B5C0 queues a load task (0x48 bytes, Object_Ctor
 * Thunk19 8006A73C: slot, model member, texture member) in one of 12 slots: the ItemModel.afs member (partition 180,
 * PRS chunk model, decoded into the slot's 0x2C00 bytes by TNjModelLoader_LoadModelChunks 8006A978) and the
 * ItemTexture.afs member (partition 181, PRS GVM). A card listed with "<card> <model file> [<texture file>]" gets the
 * virtual members ITEM_SKIN_MEMBER + rule (model always, texture when given; otherwise the stock texture), which the
 * host's ADXF_OpenAfs answers with the pack's files (item_skin_file). The files have the disc members' format. */
#define ITEM_SKIN_MAX 64
#define ITEM_SKIN_MEMBER 0x1000
typedef struct { int card; char model[48], tex[48]; } ItemSkinRule;
static ItemSkinRule item_skin_rules[ITEM_SKIN_MAX];
static int item_skin_count;

static const FigureSkinRule* figure_skin_rule(int card) {
    static int loaded;
    if (!loaded) {
        loaded = 1;
        u32 off = 0, len = 0;
        if (host_fst_find_exact("caelum_card_skin.txt", &off, &len) && len && len <= 65536) {
            char* text = (char*)malloc(len + 1);
            figure_skin_rules = (FigureSkinRule*)calloc(1000, sizeof(FigureSkinRule));
            if (text && figure_skin_rules && host_disc_read(off, text, len)) {
                text[len] = 0;
                int rules = 0;
                int items = 0;
                for (char* line = strtok(text, "\r\n"); line; line = strtok(NULL, "\r\n")) {
                    int id = 0, model = 0;
                    char name[64] = "", extra[64] = "";
                    if (line[0] == '#') continue;
                    const int got = sscanf(line, "%d %63s %63s", &id, name, extra);
                    const int bml = figure_skin_name_ok(name);
                    if (bml && got >= 3) {
                        char* end = NULL;
                        model = (int)strtol(extra, &end, 10);
                        if (!end || *end) model = -1;
                    }
                    if (got < 2 || id <= 0 || id >= 1000 || model < 0 || model > 31 || !figure_skin_file_ok(name) ||
                        (!bml && ((got >= 3 && !figure_skin_file_ok(extra)) || item_skin_count >= ITEM_SKIN_MAX))) {
                        printf("  [mods] caelum_card_skin.txt: skipped \"%.60s\"\n", line);
                        continue;
                    }
                    if (!bml) {   /* an item card: its model member file [and texture member file] */
                        ItemSkinRule* r = &item_skin_rules[item_skin_count++];
                        r->card = id;
                        snprintf(r->model, sizeof r->model, "%s", name);
                        snprintf(r->tex, sizeof r->tex, "%s", got >= 3 ? extra : "");
                        items++;
                        continue;
                    }
                    snprintf(figure_skin_rules[id].bml, sizeof figure_skin_rules[id].bml, "%s", name);
                    figure_skin_rules[id].model = got >= 3 ? model : 0;
                    rules++;
                }
                printf("  [mods] caelum_card_skin.txt: %d figure skin(s), %d item skin(s)\n", rules, items);
                fflush(stdout);
            }
            free(text);
        }
    }
    if (!figure_skin_rules || card <= 0 || card >= 1000 || !figure_skin_rules[card].bml[0]) return NULL;
    return &figure_skin_rules[card];
}

/* the item skin rule of a card, or -1 (reads caelum_card_skin.txt once, through figure_skin_rule) */
static int item_skin_index(int card) {
    figure_skin_rule(card);
    for (int i = 0; i < item_skin_count; i++)
        if (item_skin_rules[i].card == card) return i;
    return -1;
}

/* ADXF_OpenAfs (host.c): the pack file behind a virtual member of ItemModel.afs (180) / ItemTexture.afs (181) */
static int item_skin_file(int ptid, int flid, u32* off, u32* len) {
    if ((ptid != 180 && ptid != 181) || flid < ITEM_SKIN_MEMBER || flid >= ITEM_SKIN_MEMBER + item_skin_count) return 0;
    const ItemSkinRule* r = &item_skin_rules[flid - ITEM_SKIN_MEMBER];
    const char* name = ptid == 180 ? r->model : r->tex;
    if (!name[0] || !host_fst_find_exact(name, off, len) || !*len) {
        printf("  [mods] item skin: card %d: %s is not in an active modpack\n", r->card, name[0] ? name : "(texture)");
        return 0;
    }
    return 1;
}

/* PSO3_TItemEquipBase_LookupEffectId 80066AF0 (item r3, sub r4): for a skinned card, ReadEntryCopy's work with the
 * rule's virtual members (the original stores the load slot at item + 0x17A, -1 when nothing is queued) */
static u32 item_skin_last_item;   /* the last TItem LookupEffectId saw (PSO_ITEM_LOAD_TRACE) */
static bool item_skin_call(CPUState* ctx, u32 address) {
    if (address != 0x80066AF0u) return false;
    const u32 item = ctx->gpr[3], sub = ctx->gpr[4];
    if (item < 0x80000000u || item >= (GC_RAM_BASE + ctx->ram_size)) return false;
    item_skin_last_item = item;
    figure_skin_rule(0);   /* reads caelum_card_skin.txt once */
    static int trace_all = -1;
    if (trace_all < 0) trace_all = getenv("PSO_FIGURE_SKIN_TRACE") != NULL;
    if (!item_skin_count && !trace_all) return false;   /* no item skins: nothing to look up */
    const s32 ref = (s32)gc_read_u32(ctx, item + 0xFCu);
    if (ref < 0 || ref > 0x7FFF) return false;
    /* The card lookup is a guest call: it leaves its result in r3 (and may change the other volatile registers).
     * When this item has no skin the original / port runs next with the caller's registers, so they are put back
     * (without this the port got the card id as its item: the slot at +0x17A stayed -1 and no equipped item was
     * drawn, 2026-11-10). */
    u32 gpr[32], lr = ctx->lr, ctr = ctx->ctr, cr = ctx->cr, xer = ctx->xer, fpscr = ctx->fpscr, pc = ctx->pc;
    f64 fpr[32], ps1[32];
    memcpy(gpr, ctx->gpr, sizeof gpr); memcpy(fpr, ctx->fpr, sizeof fpr); memcpy(ps1, ctx->ps1, sizeof ps1);
    const int card = (int)(s16)(guest_call(ctx, 0x801E9C00u, (u32)ref) & 0xFFFFu);   /* PSO3_CardRef_ToCardId */
    const int k = item_skin_index(card);
    if (k < 0 && !trace_all) {
        memcpy(ctx->gpr, gpr, sizeof gpr); memcpy(ctx->fpr, fpr, sizeof fpr); memcpy(ctx->ps1, ps1, sizeof ps1);
        ctx->lr = lr; ctx->ctr = ctr; ctx->cr = cr; ctx->xer = xer; ctx->fpscr = fpscr; ctx->pc = pc;
        return false;
    }
    {   /* PSO_FIGURE_SKIN_TRACE=1: every equipped item's card (test aid) */
        static int trace = -1;
        if (trace < 0) trace = getenv("PSO_FIGURE_SKIN_TRACE") != NULL;
        if (trace) { printf("  [skin] item %08X card ref %d card %d%s\n", item, ref, card, k >= 0 ? " (item skin)" : ""); fflush(stdout); }
        if (trace && k < 0) {   /* the stock result too: load slot, item bytes, PMT entry's model / texture numbers */
            const u32 a[2] = { item, sub };
            host_guest_call_original(ctx, address, 2, a);
            const u32 kind = guest_call(ctx, 0x8005C1E0u, item) & 0xFF, ee = guest_call(ctx, 0x80066B4Cu, item) & 0xFF;
            printf("  [skin]   stock: slot %d, bytes {%u, %u, %u}, kind word %08X\n", (s16)g_u16(ctx, item + 0x17A), kind, sub & 0xFF,
                   ee, gc_read_u32(ctx, item + 0xD8));
            fflush(stdout);
            ctx->pc = ctx->lr & ~3u;
            return true;
        }
    }
    if (k < 0) {   /* (only reached while tracing, which handles it above) */
        memcpy(ctx->gpr, gpr, sizeof gpr); memcpy(ctx->fpr, fpr, sizeof fpr); memcpy(ctx->ps1, ps1, sizeof ps1);
        ctx->lr = lr; ctx->ctr = ctr; ctx->cr = cr; ctx->xer = xer; ctx->fpscr = fpscr; ctx->pc = pc;
        return false;
    }
    const u32 sp = port_frame_enter(ctx, 0x30), bytes = sp + 8;
    guest_call(ctx, 0x800697E4u, bytes);                                    /* PSO3_ClearCardEventData */
    g_w8(ctx, bytes, guest_call(ctx, 0x8005C1E0u, item));                   /* PSO3_TItem_GetKind */
    g_w8(ctx, bytes + 1, sub);
    g_w8(ctx, bytes + 2, guest_call(ctx, 0x80066B4Cu, item));               /* PSO3_TItemEquipBase_GetByteEE */
    s32 slot = -1;
    const u32 entry = guest_call(ctx, 0x80069D0Cu, bytes);                  /* PSO3_ItemPMT_GetEntry */
    if (entry && (s16)g_u16(ctx, entry + 4) != -1 && (s16)g_u16(ctx, entry + 6) != -1) {
        const u32 cls = g_u8(ctx, bytes);                                   /* stock texture: ReadEntryCopy's rule */
        s32 tex = (s16)g_u16(ctx, entry + 6) + (s16)g_u16(ctx, 0x803EA548u + 2 * cls);
        if (tex == 0x6D && g_u8(ctx, bytes + 2)) tex = (s32)g_u8(ctx, bytes + 2) + 0x10D51;
        if (item_skin_rules[k].tex[0]) tex = ITEM_SKIN_MEMBER + k;
        const s32 model = ITEM_SKIN_MEMBER + k;
        const u32 parent = gc_read_u32(ctx, 0x80581F20u - 0x5AC4u), flags = gc_read_u32(ctx, 0x80581F20u - 0x5ABCu);
        if (parent && flags) {
            for (s32 i = 0; i < 12; i++) {
                if (gc_read_u32(ctx, flags + 4u * (u32)i) != 0) continue;
                gc_write_u32(ctx, flags + 4u * (u32)i, 1);
                slot = i;
                const u32 task = guest_call(ctx, 0x80134514u, 0x48);          /* PSO3_Heap_Alloc */
                if (task) guest_call(ctx, 0x8006A73Cu, task, parent, (u32)i, (u32)model, (u32)tex);   /* the load task */
                break;
            }
        }
    }
    port_frame_leave(ctx, 0x30);
    g_w16(ctx, item + 0x17A, (u32)slot);                                     /* s16 at +0x17A */
    printf("  [mods] item skin: card %d -> %s%s%s (load slot %d)\n", card, item_skin_rules[k].model,
           item_skin_rules[k].tex[0] ? " + " : "", item_skin_rules[k].tex, slot);
    fflush(stdout);
    ctx->pc = ctx->lr & ~3u;
    return true;
}

static int figure_skin_card(CPUState* ctx, u32 fig) {
    const u32 slot = gc_read_u32(ctx, fig + 0x198u);
    if (slot < 0x80000000u || slot >= (GC_RAM_BASE + ctx->ram_size)) return 0;
    const u32 half = gc_read_u32(ctx, slot + 0xD8u + 4u);   /* s16 at +6: the low half of the word at +4 */
    return (int)(s16)(half & 0xFFFFu);
}

static FigureSkinSlot* figure_skin_slot(u32 fig) {
    for (int i = 0; i < FIGURE_SKIN_SLOTS; i++)
        if (figure_skin_slots[i].state && figure_skin_slots[i].fig == fig) return &figure_skin_slots[i];
    return NULL;
}

static int figure_skin_is_model(const char* name) {
    size_t n = strnlen(name, 0x20);
    if (n < 4) return 0;
    const char* e = name + n - 3;
    return (e[0] == '.' && (e[1] == 'n' || e[1] == 'N' || e[1] == 'g' || e[1] == 'G') && (e[2] == 'j' || e[2] == 'J'));
}

/* Build the descriptor and start the load; 0 when the BML cannot serve the rule. */
static int figure_skin_start(CPUState* ctx, FigureSkinSlot* s, const FigureSkinRule* rule) {
    u32 off = 0, len = 0;
    unsigned char head[0x40 + 0x40 * FIGURE_SKIN_MAX_ENTRIES];
    if (!host_fst_find_exact(rule->bml, &off, &len) || len < 0x80) {
        printf("  [mods] figure skin: card %d: %s is not on the disc or in an active modpack\n", s->card, rule->bml);
        return 0;
    }
    const u32 want = len < sizeof head ? len : (u32)sizeof head;
    if (!host_disc_read(off, head, want)) return 0;
    const u32 entries = ((u32)head[4] << 24) | ((u32)head[5] << 16) | ((u32)head[6] << 8) | head[7];
    int models = 0;
    char names[FIGURE_SKIN_MAX_ENTRIES][0x21];
    for (u32 i = 0; i < entries && i < FIGURE_SKIN_MAX_ENTRIES && 0x80 + 0x40 * i <= want; i++) {
        memcpy(names[i], head + 0x40 + 0x40 * i, 0x20);
        names[i][0x20] = 0;
        if (!figure_skin_is_model(names[i])) break;   /* models come first; the loader reads them in order */
        models++;
    }
    if (models <= rule->model) {
        printf("  [mods] figure skin: card %d: %s has %d model(s), model %d asked\n", s->card, rule->bml, models, rule->model);
        return 0;
    }
    /* guest block: descriptor (0x10), model name list (models + 1 words), empty motion list (1 word), strings */
    u32 size = 0x10u + 4u * (u32)(models + 1) + 4u + (u32)strlen(rule->bml) + 1u;
    for (int i = 0; i < models; i++) size += (u32)strlen(names[i]) + 1u;
    size = (size + 31u) & ~31u;
    const u32 sz[1] = { size };
    const u32 desc = host_guest_call(ctx, 0x8002C654u, 1, sz);              /* PSO3_SysAlloc */
    if (!desc) return 0;
    const u32 list = desc + 0x10u, empty = list + 4u * (u32)(models + 1);
    u32 str = empty + 4u;
    gc_write_u32(ctx, desc, str);
    str = figure_skin_put(ctx, str, rule->bml);
    for (int i = 0; i < models; i++) {
        gc_write_u32(ctx, list + 4u * (u32)i, str);
        str = figure_skin_put(ctx, str, names[i]);
    }
    gc_write_u32(ctx, list + 4u * (u32)models, 0);
    gc_write_u32(ctx, empty, 0);
    gc_write_u32(ctx, desc + 4u, list);
    gc_write_u32(ctx, desc + 8u, empty);
    gc_write_u32(ctx, desc + 0xCu, ((u32)models << 16) | 0u);                 /* s16 models, s16 motions */
    const u32 osz[1] = { 0x444u };
    const u32 obj = host_guest_call(ctx, 0x8002C654u, 1, osz);
    if (!obj) { const u32 f[1] = { desc }; host_guest_call(ctx, 0x8002C634u, 1, f); return 0; }
    /* mode 1: synchronous - the BML is read and every model parsed into its own heap block (Nj_ParseChunk, no
     * arena) before the call returns. Mode 2 (the classes' asynchronous requests) shares the "TBinModel_REQ"
     * request buffers with the figure that is still loading, and a second request there overwrote that figure's
     * model (2026-11-09 test: Hildebear's node tree at 814AA440 became vertex data). */
    const u32 args[7] = { obj, 1u, desc, 0, 0, 0, 0 };
    host_guest_call(ctx, 0x8001C990u, 7, args);                            /* PSO3_TBinModel_LoadByName */
    s->obj = obj;
    s->desc = desc;
    return 1;
}

static void figure_skin_release(CPUState* ctx, FigureSkinSlot* s) {
    if (s->obj) { const u32 a[2] = { s->obj, 1u }; host_guest_call(ctx, 0x8001C7F8u, 2, a); }   /* TBinModel_Release + free */
    if (s->desc) { const u32 a[1] = { s->desc }; host_guest_call(ctx, 0x8002C634u, 1, a); }    /* PSO3_SysFree */
    memset(s, 0, sizeof *s);
}

/* a guest pointer as a cached RAM address (the uncached mirror 0xC0000000 maps to the same RAM), 0 when outside */
static u32 figure_skin_ram(CPUState* ctx, u32 a) {
    if (a >= 0xC0000000u && a < 0xC0000000u + ctx->ram_size && !(a >= 0xCC000000u && a < 0xD0000000u)) a -= 0x40000000u;
    return a >= 0x80000000u && a < (GC_RAM_BASE + ctx->ram_size) ? a : 0;
}

/* parent list of a node tree in guest memory (child +0x2C, sibling +0x30); -1 when it is not a sane tree */
static u32 figure_skin_bad;   /* the pointer that made the last walk fail (diagnostics) */
static int figure_skin_tree(CPUState* ctx, u32 root, s16* parents, int max) {
    u32 stack_node[256]; int stack_parent[256]; int sp = 0, n = 0;
    figure_skin_bad = root;
    if (!(root = figure_skin_ram(ctx, root))) return -1;
    stack_node[sp] = root; stack_parent[sp++] = -1;
    while (sp) {
        const u32 raw = stack_node[--sp]; const int parent = stack_parent[sp];
        const u32 node = figure_skin_ram(ctx, raw);
        figure_skin_bad = raw;
        if (n >= max || !node) return -1;
        const int index = n;
        parents[n++] = (s16)parent;
        const u32 child = gc_read_u32(ctx, node + 0x2Cu), sibling = gc_read_u32(ctx, node + 0x30u);
        if (sibling) { if (sp >= 256) return -1; stack_node[sp] = sibling; stack_parent[sp++] = parent; }
        if (child) { if (sp >= 256) return -1; stack_node[sp] = child; stack_parent[sp++] = index; }
    }
    return n;
}

static float figure_skin_reach(CPUState* ctx, u32 node) {
    const u32 a[2] = { node, 1u };
    host_guest_call(ctx, 0x8020CA20u, 2, a);                                /* PSO3_NjNode_MaxReach -> f1 */
    return (float)ctx->fpr[1];
}

/* The creature figures' shared overlay vertex buffer (TCFigureCreatureBase_SharedBuffers_AcquireAndInitAnim 80210FF4,
 * r13 - 0x4528 = 8057D9F8): the first figure allocates 0x11200 bytes with PSO3_OperatorNew, the last one frees it
 * (SharedBuffers_Release 80210F50, PSO3_OperatorDelete). PSO3_CardFigure_ComputeOverlayTransform 80211FE0 copies every
 * vertex a strip names into it at the vertex's own buffer slot (s16 slot << 5), so a model whose vertices use slot 2192
 * or above writes past it. No stock model does; an imported skin can (2026-11-25: Pikachu, slots up to 3046, wrote
 * over the next heap blocks). Before a skin is worn the buffer is swapped for one of FIGURE_SKIN_OVERLAY_BYTES (the
 * Modkit's limit for a skin's slots, chunk_writer.MAX_SLOTS), once per buffer: the release frees it as its own. */
#define FIGURE_SKIN_OVERLAY_AT 0x8057D9F8u
#define FIGURE_SKIN_OVERLAY_STOCK 0x11200u
#define FIGURE_SKIN_OVERLAY_BYTES (8192u * 32u)
static u32 figure_skin_overlay;   /* the enlarged buffer last put in place */
static int figure_skin_overlay_ready(CPUState* ctx) {
    const u32 now = gc_read_u32(ctx, FIGURE_SKIN_OVERLAY_AT);
    if (!now) return 0;                                                     /* no figure holds the buffers */
    if (now == figure_skin_overlay) return 1;
    const u32 sz[1] = { FIGURE_SKIN_OVERLAY_BYTES };
    const u32 big = host_guest_call(ctx, 0x800A5494u, 1, sz);              /* PSO3_OperatorNew */
    if (!big) {
        printf("  [mods] figure skin: no room for the %u-byte figure vertex buffer\n", (unsigned)FIGURE_SKIN_OVERLAY_BYTES);
        return 0;
    }
    gc_write_u32(ctx, FIGURE_SKIN_OVERLAY_AT, big);
    const u32 f[1] = { now };
    host_guest_call(ctx, 0x800A546Cu, 1, f);                                /* PSO3_OperatorDelete */
    figure_skin_overlay = big;
    return 1;
}

static void figure_skin_apply(CPUState* ctx, FigureSkinSlot* s) {
    const u32 table = gc_read_u32(ctx, s->obj + 0x430u);
    const u32 node = gc_read_u32(ctx, table + 0x10u * (u32)s->model + 8u), tex = gc_read_u32(ctx, table + 0x10u * (u32)s->model + 0xCu);
    const u32 stock = gc_read_u32(ctx, s->fig + 0x34u);
    static s16 a[512], b[512];
    const int na = figure_skin_tree(ctx, stock, a, 512);
    const u32 bad_a = figure_skin_bad;
    const int nb = figure_skin_tree(ctx, node, b, 512);
    const u32 bad_b = figure_skin_bad;
    const FigureSkinRule* rule = figure_skin_rule(s->card);
    if (na <= 0 || nb != na || memcmp(a, b, sizeof(s16) * (size_t)na)) {
        printf("  [mods] figure skin: card %d: %s model %d has %d nodes, the figure's model %d; the trees differ, stock model kept\n",
               s->card, rule ? rule->bml : "?", s->model, nb, na);
        if (getenv("PSO_FIGURE_SKIN_TRACE")) {
            printf("  [skin] stock root %08X (bad %08X), skin table %08X root %08X tex %08X (bad %08X)\n",
                   stock, na < 0 ? bad_a : 0, table, node, tex, nb < 0 ? bad_b : 0);
            for (u32 k = 0; k < 4; k++)
                printf("  [skin]   skin table[%u] %08X %08X %08X %08X\n", k, gc_read_u32(ctx, table + 16 * k),
                       gc_read_u32(ctx, table + 16 * k + 4), gc_read_u32(ctx, table + 16 * k + 8), gc_read_u32(ctx, table + 16 * k + 12));
            for (int pass = 0; pass < 2; pass++) {   /* the first nodes of each tree, depth first: address, flags, child, sibling */
                u32 stack[64]; int sp = 0, shown = 0;
                const u32 r = figure_skin_ram(ctx, pass ? node : stock);
                if (r) stack[sp++] = r;
                while (sp && shown < 24) {
                    const u32 at = stack[--sp];
                    const u32 child = gc_read_u32(ctx, at + 0x2Cu), sib = gc_read_u32(ctx, at + 0x30u);
                    printf("  [skin]   %s node %08X flags %08X model %08X child %08X sibling %08X\n", pass ? "skin " : "stock",
                           at, gc_read_u32(ctx, at), gc_read_u32(ctx, at + 4), child, sib);
                    shown++;
                    if (figure_skin_ram(ctx, sib) && sp < 64) stack[sp++] = figure_skin_ram(ctx, sib);
                    if (figure_skin_ram(ctx, child) && sp < 64) stack[sp++] = figure_skin_ram(ctx, child);
                }
            }
        }
        fflush(stdout);
        return;
    }
    if (!figure_skin_overlay_ready(ctx)) {
        printf("  [mods] figure skin: card %d: %s model %d kept off, the figure vertex buffer could not grow; stock model kept\n",
               s->card, rule ? rule->bml : "?", s->model);
        fflush(stdout);
        return;
    }
    const u32 r = gc_read_u32(ctx, s->fig + 0x210u) >> 16;                 /* u16 radius */
    const int derived = (((u32)(int)figure_skin_reach(ctx, stock)) & 0xFFFFu) == r;   /* (short)(int)MaxReach, as Boma */
    gc_write_u32(ctx, s->fig + 0x34u, node);
    if (tex) gc_write_u32(ctx, s->fig + 0xFCu, tex);
    if (derived) {
        const u32 w = gc_read_u32(ctx, s->fig + 0x210u);
        gc_write_u32(ctx, s->fig + 0x210u, (w & 0xFFFFu) | (((u32)(int)figure_skin_reach(ctx, node) & 0xFFFFu) << 16));
    }
    printf("  [mods] figure skin: card %d wears %s model %d (%d nodes%s)\n", s->card, rule ? rule->bml : "?", s->model, na,
           tex ? "" : ", stock textures");
    fflush(stdout);
}

/* ---- caelum_card_sound.txt: a card's own sounds (pso_ep3_caelum_card_sounds.md) ----
 * One "<card id> <sound id> <replacement>" per line ('#' comments): the sound id as the figure class passes it to
 * PSO3_SE_Play 80130608 (e.g. 0x38F21), the replacement another sound id, "-" (silent) or a WAV file of the modpack
 * (PCM 16-bit, or 8-bit, mono or stereo; host_audio_custom_play mixes it with the sound effects). The figure is found
 * from SE_Play's position argument: the classes pass fig + 0x174, and every creature figure passes its class's
 * InitModel (figure_skin_call keeps fig -> card while rules exist) and leaves through its Dtor. */
static const u32 figure_sound_hooks[] = {
#include "../port/figure_sound_addrs.inc"
};
#define FIGURE_SOUND_WAV_LIMIT (8u << 20)
typedef struct { int card; u32 sound; int kind; u32 id; char file[48]; s16* pcm; u32 frames; int ch, rate, tried, used; } FigureSoundRule;
static FigureSoundRule* figure_sound_rules;
static int figure_sound_count = -1;
typedef struct { u32 fig; int card; } FigureSeen;
static FigureSeen figure_seen[64];

static int figure_sound_active(void) {
    if (figure_sound_count >= 0) return figure_sound_count > 0;
    figure_sound_count = 0;
    u32 off = 0, len = 0;
    if (!host_fst_find_exact("caelum_card_sound.txt", &off, &len) || !len || len > 65536) return 0;
    char* text = (char*)malloc(len + 1);
    figure_sound_rules = (FigureSoundRule*)calloc(512, sizeof(FigureSoundRule));
    if (text && figure_sound_rules && host_disc_read(off, text, len)) {
        text[len] = 0;
        for (char* line = strtok(text, "\r\n"); line && figure_sound_count < 512; line = strtok(NULL, "\r\n")) {
            int card = 0;
            char sound[32] = "", what[64] = "";
            if (line[0] == '#') continue;
            if (sscanf(line, "%d %31s %63s", &card, sound, what) != 3 || card <= 0 || card >= 1000) {
                printf("  [mods] caelum_card_sound.txt: skipped \"%.60s\"\n", line);
                continue;
            }
            FigureSoundRule* r = &figure_sound_rules[figure_sound_count];
            memset(r, 0, sizeof *r);
            r->card = card;
            r->sound = (u32)strtoul(sound, NULL, 0);
            const size_t n = strlen(what);
            if (!strcmp(what, "-")) r->kind = 2;
            else if (n > 4 && n < sizeof r->file && (!strcmp(what + n - 4, ".wav") || !strcmp(what + n - 4, ".WAV"))) {
                int ok = 1;
                for (size_t i = 0; i < n; i++) ok &= isalnum((unsigned char)what[i]) || what[i] == '_' || what[i] == '-' || what[i] == '.';
                if (!ok) { printf("  [mods] caelum_card_sound.txt: skipped \"%.60s\"\n", line); continue; }
                r->kind = 3; snprintf(r->file, sizeof r->file, "%s", what);
            } else {
                char* end = NULL;
                r->id = (u32)strtoul(what, &end, 0);
                if (!end || *end) { printf("  [mods] caelum_card_sound.txt: skipped \"%.60s\"\n", line); continue; }
                r->kind = 1;
            }
            figure_sound_count++;
        }
        printf("  [mods] caelum_card_sound.txt: %d card sound(s)\n", figure_sound_count);
        fflush(stdout);
    }
    free(text);
    return figure_sound_count > 0;
}

static void figure_seen_set(u32 fig, int card) {
    FigureSeen* free_slot = NULL;
    for (int i = 0; i < 64; i++) {
        if (figure_seen[i].fig == fig) { figure_seen[i].card = card; return; }
        if (!figure_seen[i].fig && !free_slot) free_slot = &figure_seen[i];
    }
    if (!free_slot) free_slot = &figure_seen[0];   /* more than 64 figures: forget the first */
    free_slot->fig = fig; free_slot->card = card;
}

static void figure_seen_drop(u32 fig) {
    for (int i = 0; i < 64; i++) if (figure_seen[i].fig == fig) figure_seen[i].fig = 0;
}

static int figure_seen_card(u32 fig) {
    for (int i = 0; i < 64; i++) if (figure_seen[i].fig == fig) return figure_seen[i].card;
    return 0;
}

/* load a rule's WAV once (RIFF "fmt " PCM 8 / 16-bit, 1-2 channels, "data"); 0 when it cannot be used */
static int figure_sound_wav(FigureSoundRule* r) {
    if (r->tried) return r->pcm != NULL;
    r->tried = 1;
    u32 off = 0, len = 0;
    if (!host_fst_find_exact(r->file, &off, &len) || len < 44 || len > FIGURE_SOUND_WAV_LIMIT) {
        printf("  [mods] card sound: %s is not in an active modpack (or too large)\n", r->file); return 0;
    }
    u8* data = (u8*)malloc(len);
    if (!data || !host_disc_read(off, data, len) || memcmp(data, "RIFF", 4) || memcmp(data + 8, "WAVE", 4)) {
        printf("  [mods] card sound: %s is not a WAV file\n", r->file); free(data); return 0;
    }
    int fmt = 0, ch = 0, rate = 0, bits = 0;
    const u8* pcm = NULL; u32 pcm_len = 0;
    for (u32 at = 12; at + 8 <= len;) {
        const u32 size = (u32)data[at + 4] | ((u32)data[at + 5] << 8) | ((u32)data[at + 6] << 16) | ((u32)data[at + 7] << 24);
        if (size > len - at - 8) break;
        if (!memcmp(data + at, "fmt ", 4) && size >= 16) {
            fmt = data[at + 8] | (data[at + 9] << 8); ch = data[at + 10] | (data[at + 11] << 8);
            rate = (int)((u32)data[at + 12] | ((u32)data[at + 13] << 8) | ((u32)data[at + 14] << 16) | ((u32)data[at + 15] << 24));
            bits = data[at + 22] | (data[at + 23] << 8);
        } else if (!memcmp(data + at, "data", 4)) { pcm = data + at + 8; pcm_len = size; }
        at += 8 + size + (size & 1);
    }
    if (fmt != 1 || (ch != 1 && ch != 2) || (bits != 8 && bits != 16) || rate < 4000 || rate > 96000 || !pcm) {
        printf("  [mods] card sound: %s must be PCM 8 / 16-bit, mono or stereo\n", r->file); free(data); return 0;
    }
    const u32 frames = pcm_len / (u32)(ch * (bits / 8));
    r->pcm = (s16*)malloc((size_t)frames * (size_t)ch * sizeof(s16) + 2);
    if (r->pcm) {
        for (u32 i = 0; i < frames * (u32)ch; i++)
            r->pcm[i] = bits == 16 ? (s16)(pcm[2 * i] | (pcm[2 * i + 1] << 8)) : (s16)((pcm[i] - 128) << 8);
        r->frames = frames; r->ch = ch; r->rate = rate;
    }
    free(data);
    return r->pcm != NULL;
}

static bool figure_sound_call(CPUState* ctx, u32 address) {
    if (address != figure_sound_hooks[0] || !figure_sound_active()) return false;
    const u32 pos = ctx->gpr[4];
    if (pos < 0x80000174u) return false;
    const int card = figure_seen_card(pos - 0x174u);
    if (!card) return false;
    FigureSoundRule* r = NULL;
    for (int i = 0; i < figure_sound_count && !r; i++)
        if (figure_sound_rules[i].card == card && figure_sound_rules[i].sound == ctx->gpr[3]) r = &figure_sound_rules[i];
    if (!r) return false;
    const u32 ret = ctx->lr & ~3u;
    if (r->used++ < 8) {
        printf("  [mods] card sound: card %d 0x%X -> %s\n", card, r->sound,
               r->kind == 1 ? "another sound" : r->kind == 2 ? "silent" : r->file);
        fflush(stdout);
    }
    if (r->kind == 1) {
        const u32 a[4] = { r->id, ctx->gpr[4], ctx->gpr[5], ctx->gpr[6] };
        ctx->gpr[3] = host_guest_call_original(ctx, address, 4, a);
    } else {
        gc_write_u32(ctx, ctx->gpr[13] - 0x791Cu, 0xFFFFFFFFu);   /* as SE_Play does before it plays (no channel) */
        if (r->kind == 3 && figure_sound_wav(r)) host_audio_custom_play(r->pcm, r->frames, r->ch, r->rate);
        ctx->gpr[3] = 0xFFFFFFFFu;
    }
    ctx->pc = ret;
    return true;
}

static bool figure_skin_call(CPUState* ctx, u32 address) {
    if (address < 0x801F0000u || address >= 0x80316000u) return false;
    int k = 0, which = -1;
    for (; k < FIGURE_SKIN_CLASSES; k++) {
        if (address == figure_skin_classes[k].load) { which = 0; break; }
        if (address == figure_skin_classes[k].init) { which = 1; break; }
        if (address == figure_skin_classes[k].dtor) { which = 2; break; }
    }
    if (which < 0) return false;
    const u32 fig = ctx->gpr[3], ret = ctx->lr & ~3u;
    {   /* PSO_FIGURE_SKIN_TRACE=1: every hooked call (test aid) */
        static int trace = -1;
        if (trace < 0) trace = getenv("PSO_FIGURE_SKIN_TRACE") != NULL;
        if (trace) {
            printf("  [skin] %s %08X fig %08X card %d\n", which == 0 ? "LoadModels" : which == 1 ? "InitModel" : "Dtor",
                   address, fig, which == 2 ? -1 : figure_skin_card(ctx, fig));
            fflush(stdout);
        }
    }
    if (which == 2) {                                                       /* Dtor: original, then release */
        figure_seen_drop(fig);                                              /* caelum_card_sound.txt registry */
        FigureSkinSlot* s = figure_skin_slot(fig);
        if (!s) return false;
        const u32 a[2] = { fig, ctx->gpr[4] };
        const u32 result = host_guest_call_original(ctx, address, 2, a);
        if ((s = figure_skin_slot(fig)) != NULL) figure_skin_release(ctx, s);
        ctx->gpr[3] = result;
        ctx->pc = ret;
        return true;
    }
    const int card = figure_skin_card(ctx, fig);
    if (which == 1 && figure_sound_active()) figure_seen_set(fig, card);   /* SE_Play finds the card from the figure */
    const FigureSkinRule* rule = figure_skin_rule(card);
    FigureSkinSlot* s = figure_skin_slot(fig);
    if (!rule && !s) return false;
    const u32 a[1] = { fig };
    u32 result = host_guest_call_original(ctx, address, 1, a);
    if (which == 0) {                                                       /* LoadModels */
        if (result != 0 && rule) {
            if (s && s->card != card) { figure_skin_release(ctx, s); s = NULL; }   /* a reused figure address */
            if (!s) {
                for (int i = 0; i < FIGURE_SKIN_SLOTS && !s; i++)
                    if (!figure_skin_slots[i].state) s = &figure_skin_slots[i];
                if (s) {
                    s->fig = fig; s->card = card; s->model = rule->model; s->state = 3;
                    if (figure_skin_start(ctx, s, rule)) s->state = 1;
                }
            }
            if (s && s->state == 1) {
                if (gc_read_u32(ctx, s->obj) & 0x400u) s->state = 2;
                else if (++s->waits > FIGURE_SKIN_WAIT) {
                    printf("  [mods] figure skin: card %d: %s did not load, stock model kept\n", card, rule->bml);
                    s->state = 3;
                }
                else result = 0;                                            /* the figure waits for the skin too */
            }
        }
    } else if (s && s->state == 2) {                                        /* InitModel */
        figure_skin_apply(ctx, s);
    }
    ctx->gpr[3] = result;
    ctx->pc = ret;
    return true;
}
#endif
