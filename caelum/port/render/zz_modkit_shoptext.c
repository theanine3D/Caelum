/* Shop text (TextShop<Language>.rel): the game side of the Caelum Modkit's shop text editor. Read against the PAL
 * instructions; compared with the original PPC code by tools/check_ports_generic.py. See
 * pso_ep3_caelum_modkit_text.md ("Shop text").
 *
 * The REL is loaded by FileEntry_Create 8004D21C (port_FileEntry_Create) and relocated by RelFile_ApplyRelocations
 * 8004D334 (port_RelFile_ApplyRelocations), which returns data + trailer root offset; that root pointer is kept in
 * r13-0x5160. Root word 0 is the group table: string = group_table[group][index] (generated leaves 8012E8CC
 * TextShop_GetString and 8012E960 Table_NestedLookup; the variant lookup below). With no archive every lookup
 * returns the fallback string at r13-0x7938. */
#include "port.h"

#define g_u32(c, a) mem_read32((c), (a))
#define g_w32(c, a, v) mem_write32((c), (a), (u32)(v))

/* Small-data globals (r13-relative) */
#define SHOP_ARCHIVE_ROOT SMALL_DATA(-0x5160) /* root of the loaded TextShop REL; 0 = no archive */
#define SHOP_FALLBACK_STRING SMALL_DATA(-0x7938) /* string returned when no archive is loaded */
#define SHOP_KIND SMALL_DATA(-0x5170)         /* shop kind, valid 0..9 */
#define SHOP_KIND_MAX 9
/* Tables in the game's data */
#define SHOP_VARIANT_GROUP_TABLE G_SHOP_VARIANT_GROUP_TABLE /* u32[variant kind]: string group number */
#define SHOP_REL_NAME_TABLE G_SHOP_REL_NAME_TABLE      /* u32[language flag]: TextShop<language>.rel file name */

/* port_TextShop_GetStringForVariant stack slots */
enum { STK_SAVED_R31 = 0xC };
/** 8012E8F8 PSO3_TextShop_GetStringForVariant. r3 index: with the shop archive loaded, the string at index r3 of
 * the group the current mode variant selects (801AC858, group number from the table 803F0F58); otherwise the
 * fallback string (r13-0x7938). */
void port_TextShop_GetStringForVariant(CPUState* ctx) {
    /* r31 is callee-saved: keep it and store it in the frame like the original */
    const u32 keep = ctx->gpr[31], index = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, sp + STK_SAVED_R31, keep);
    u32 r;
    if (g_u32(ctx, SHOP_ARCHIVE_ROOT) != 0) {
        /* archive loaded: pick the group of the current mode variant, then group[index] */
        const u32 variant = guest_call(ctx, PSO3_Mode_GetVariantKind);
        const u32 group = g_u32(ctx, SHOP_VARIANT_GROUP_TABLE + (variant << 2));
        const u32 table = g_u32(ctx, g_u32(ctx, SHOP_ARCHIVE_ROOT));
        r = g_u32(ctx, g_u32(ctx, table + (group << 2)) + (index << 2));
    } else {
        /* no archive: fallback string */
        r = g_u32(ctx, SHOP_FALLBACK_STRING);
    }
    ctx->gpr[31] = keep;
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x10);
}

/** 8012E9FC PSO3_SysInit_TextShopRel_Init: the shop kind (r13-0x5170) outside 0..9 is reset to 0; then
 * TextShop<language>.rel (name table 80456550 by r13-0x5A04) is loaded and relocated (FileEntry_Create) and its
 * root kept in r13-0x5160. */
void port_SysInit_TextShopRel_Init(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    /* reset an out-of-range shop kind */
    const s32 kind = (s32)g_u32(ctx, SHOP_KIND);
    if (kind < 0 || kind > SHOP_KIND_MAX) g_w32(ctx, SHOP_KIND, 0);
    /* load and relocate the REL named by the language flag; keep its root */
    const u32 name = g_u32(ctx, SHOP_REL_NAME_TABLE + (g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) << 2));
    g_w32(ctx, SHOP_ARCHIVE_ROOT, guest_call(ctx, PSO3_FileEntry_Create, name));
    port_frame_leave(ctx, 0x10);
}
