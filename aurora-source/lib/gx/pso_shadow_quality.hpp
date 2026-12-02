#pragma once
#include <cstdint>

namespace aurora::gx::pso_shadow {
// The retired Very High value (3) migrates to High rather than disabling shadows.
constexpr int valid_quality(int quality) { return quality == 3 ? 2 : quality >= 0 && quality <= 2 ? quality : 0; }
struct Size { unsigned width, height; int quality; };
// Limit the complete pass (RGBA color + depth + capture + replay scratch). The
// budget prevents large internal scales allocating gigabytes.
constexpr Size choose_size(unsigned width, unsigned height, int requested, unsigned limit,
                           uint64_t budget = 512ull * 1024 * 1024) {
  for (int q = valid_quality(requested); q > 0; --q) {
    const uint64_t w = uint64_t(width) << q, h = uint64_t(height) << q;
    if (width && height && w <= limit && h <= limit && w * h <= budget / 16)
      return {static_cast<unsigned>(w), static_cast<unsigned>(h), q};
  }
  return {width, height, 0};
}
}
