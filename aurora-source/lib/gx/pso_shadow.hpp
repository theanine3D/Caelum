#pragma once
#include "../gfx/types.hpp"

namespace aurora::gx::pso_shadow {
void marker(unsigned kind) noexcept;
void begin_draw() noexcept;
void new_frame() noexcept;
bool active() noexcept;
gfx::Viewport viewport(const gfx::Viewport& logical) noexcept;
gfx::ClipRect scissor(const gfx::ClipRect& logical) noexcept;
void size(unsigned& width, unsigned& height) noexcept;
void finish_copy(bool color, bool alpha, bool depth) noexcept;
}
