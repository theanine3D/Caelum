#ifndef PSO_CANONICAL_DATA_H
#define PSO_CANONICAL_DATA_H

#include "core/cpu.h"
#include "pso_source_profile.h"

/* One PAL execution ABI; selected-disc data is imported into that ABI.
 * Experimental bring-up is enabled with PSO_CANONICAL_DATA=1. No PAL
 * image, extracted PAL file, or prebuilt PAL memory cache is read. */
u32 pso_canonical_load(CPUState* ctx, const u8* source, size_t size);
int pso_canonical_active(void);
const PsoSourceProfile* pso_canonical_profile(void);
/* Guest CARD metadata uses the execution ABI's game code; disk headers retain
 * the selected source-disc identity. NULL means ordinary native behavior. */
const char* pso_canonical_guest_game_code(void);
/* A source path fallback for a missing canonical resource, or NULL. The caller
 * must check canonical mod overrides and an exact disc path first. */
const char* pso_canonical_asset_alias(const char* name);
u8* pso_canonical_asset_rewrite(const char* name, const u8* file, u32 size, u32* out_size);
/* a package that has an element-relayout recipe for this source region (exact names; the rebuild checks the bytes) */
int pso_canonical_relayout_wanted(const char* name);
void pso_canonical_reset(void);
/* Normalize the known source ggtable animation index ABI, before relocation.
 * 1 = converted/already canonical, 0 = another package, -1 = invalid known shape.
 * No textures, cells or animation tracks are replaced. */
int pso_canonical_ae_normalize(CPUState* ctx, u32 address);
/* Always-on source-data/language adapters, also reached by in-chunk entry checks. */
bool pso_canonical_call(CPUState* ctx, u32 address);
/* The hooks above recognise Options-menu callers by their return address; readable ports call through guest_call
 * (a sentinel LR) and ask these instead. */
/* The next Lang_Switch (0x8008DA90) is the player's choice in the Options menu (PSO3_TWindowOptionCtrl_ApplyLanguage). */
void pso_canonical_note_options_language_switch(void);
/* The language window (PSO3_TWindowOptionCtrl_CreateLanguageWindow) leaves out languages the source disc lacks. */
bool pso_canonical_language_entry_hidden(int language);
/* The Options main menu (PSO3_TWindowOptionCtrl_CreateMainMenu) leaves out item `id` (3 = Language when the source
 * disc has no language menu). */
bool pso_canonical_options_item_hidden(u32 id);

#endif
