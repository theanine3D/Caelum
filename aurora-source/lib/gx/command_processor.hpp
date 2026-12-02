#pragma once

#include "../internal.hpp"

#include <cstdint>

namespace aurora::gx::fifo {

struct ProcessResult {
  uint32_t bytesProcessed;
  bool drawDone;
};

// Process GX FIFO commands until the next draw done event or end of buffer
ProcessResult process(const uint8_t* data, uint32_t size) noexcept;
void clear_draw_cache() noexcept;
void pso_ui_begin_frame() noexcept;
// PSO recomp (contact shadows' caster map, pso_caster_map.hpp): draws the frame's recorded casters into the map.
// Called where the scene effects are about to run: at the first screen UI draw, or after the drain.
void pso_caster_flush() noexcept;
void pso_ui_inspect_anchor(uint32_t first, uint32_t last, uint8_t anchor) noexcept;
void pso_ui_inspect_hidden(uint32_t first, uint32_t last) noexcept;
// PSO recomp (battle widescreen by owner): the game is in a battle stage (PSO3_Scene_IsInBattleStage 8022CDD4)
bool pso_ui_battle_stage() noexcept;

} // namespace aurora::gx::fifo
