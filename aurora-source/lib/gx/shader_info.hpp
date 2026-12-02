#pragma once

#include "gx.hpp"

namespace aurora::gx {
ShaderInfo build_shader_info(const ShaderConfig& config) noexcept;
// PN uniform slots read by the generated vertex shader. Dynamic indices keep all slots.
std::bitset<MaxPnMtx> interpolated_pn_slots(const ShaderInfo& info) noexcept;
gfx::Range build_uniform(const ShaderInfo& info) noexcept;
// the CPU bytes of the last uniform build_uniform pushed, when `range` is that one (else nullptr)
const uint8_t* last_built_uniform(const gfx::Range& range) noexcept;
u8 color_channel(GXChannelID id) noexcept;
}; // namespace aurora::gx
