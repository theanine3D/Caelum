/* pc_prompts.h - confirmation screens that only make sense on a real GameCube, answered on the player's behalf. */
#ifndef PSO_PC_PROMPTS_H
#define PSO_PC_PROMPTS_H

#include <stdbool.h>
#include "core/cpu.h"

/* True when `address` was a prompt screen's per-frame update and has been handled. PSO_AUTO_PROMPTS=0 (launcher ini
 * [online] auto_prompts=0) shows the original prompts. */
bool pc_prompts_call(CPUState* ctx, u32 address);

/* Start belongs to the soft keyboard while it is open. Shared by the original
 * call-site hook and the readable main-menu port (guest_call uses a sentinel LR). */
bool pc_prompts_menu_start_suppressed(CPUState* ctx, u32 pad);

/* True when the Options menu item `id` ("Network Option" 16, "Snapshot" 11) is left out on the PC. Shared by the
 * AddItem call-site hook and the readable CreateMainMenu port (guest_call uses a sentinel LR). */
bool pc_prompts_options_item_hidden(u32 id);

#endif
