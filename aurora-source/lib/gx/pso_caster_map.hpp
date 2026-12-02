#pragma once
// PSO recomp (contact shadows, pso_ep3_modern_lighting_plan.md section 21): a light-space caster map.
//
// The screen-space march of section 10 judged casters from the depth buffer, so what a ground pixel received changed
// whenever the camera turned (states play_1119_222018.q2 / .q3). Instead, what the game draws after its opaque
// scenery (characters, creatures, objects; the same set the march counts as casters) is drawn a second time, depth
// only, along the scene light into a square orthographic map, and receivers look that map up by their world
// position: the shadow on the ground only changes when the casters or the light move.
//
// The map covers a fixed box around a point ahead of the camera (about where the game centres its own shadow
// texture, PSO3_Shadow_SetupProjectionAndLight 0x80031E4C). Its axes come from the light and the world's up axis
// alone and its centre is snapped to whole texels, so the camera only chooses which part of the world is covered.
// Receivers outside the box keep the screen-space march.
//
// The caster draws are the main picture's own draws: same vertices, matrices, textures and alpha test, with the
// projection in their uniform replaced by `clip` (view space -> map) and a depth-only pipeline
// (command_processor.cpp pso_caster_*).
#include <cmath>

namespace aurora::gx::pso_caster {

constexpr float HalfExtent = 80.f;    // game units across the light (a character is about 12 units tall)
constexpr float HalfDepth = 320.f;    // along the light, either side of the centre
constexpr float Ahead = 60.f;         // the centre lies this far ahead of the eye, level with it (the follow camera
                                      // keeps the player about 35 units ahead)

struct Map {
  float w2l[12];   // world -> (x ndc, y ndc, depth 0-1 with 1 = nearest the light), three rows of four
  float clip[16];  // GX view space -> clip of the caster pass, four rows (z = depth, w = 1): the uniform's projection
  float texel;     // world size of one texel
  unsigned size;   // texels across
  bool ok;
};

// cam: the camera-to-world matrix of the main picture (three rows of four, GX view space: the camera looks along -z);
// toLight: toward the scene light, world space
inline bool build(Map& m, const float cam[12], const float toLight[3], unsigned size) {
  m.ok = false;
  float lx = toLight[0], ly = toLight[1], lz = toLight[2];
  const float ll = std::sqrt(lx * lx + ly * ly + lz * lz);
  float sum = 0.f;
  for (int i = 0; i < 12; ++i) sum += cam[i];
  if (!(ll > 0.5f) || !std::isfinite(ll) || !std::isfinite(sum) || size == 0) return false;
  lx /= ll; ly /= ll; lz /= ll;
  // light-space axes from the light and the world's up axis only (never from the camera)
  float ux = 0.f, uy = 1.f, uz = 0.f;
  if (std::fabs(ly) > 0.99f) { uy = 0.f; uz = 1.f; }
  float xx = uy * lz - uz * ly, xy = uz * lx - ux * lz, xz = ux * ly - uy * lx;
  const float xl = std::sqrt(xx * xx + xy * xy + xz * xz);
  xx /= xl; xy /= xl; xz /= xl;
  const float yx = ly * xz - lz * xy, yy = lz * xx - lx * xz, yz = lx * xy - ly * xx;
  // centre: ahead of the eye along the view direction's level part (the whole direction when looking straight down)
  const float eye[3] = {cam[3], cam[7], cam[11]};
  float fx = -cam[2], fy = 0.f, fz = -cam[10];
  float fl = std::sqrt(fx * fx + fz * fz);
  if (fl < 0.2f) { fx = -cam[2]; fy = -cam[6]; fz = -cam[10]; fl = std::sqrt(fx * fx + fy * fy + fz * fz); }
  if (!(fl > 1e-3f)) return false;
  const float c[3] = {eye[0] + fx / fl * Ahead, eye[1] + fy / fl * Ahead, eye[2] + fz / fl * Ahead};
  m.texel = 2.f * HalfExtent / float(size);
  m.size = size;
  float cx = xx * c[0] + xy * c[1] + xz * c[2], cy = yx * c[0] + yy * c[1] + yz * c[2];
  float cz = lx * c[0] + ly * c[1] + lz * c[2];
  cx = std::round(cx / m.texel) * m.texel;   // whole texels: a still caster keeps its texels while the camera moves
  cy = std::round(cy / m.texel) * m.texel;
  cz = std::round(cz / 8.f) * 8.f;
  const float ih = 1.f / HalfExtent, id = 0.5f / HalfDepth;
  const float w2l[12] = {xx * ih, xy * ih, xz * ih, -cx * ih,
                         yx * ih, yy * ih, yz * ih, -cy * ih,
                         lx * id, ly * id, lz * id, (HalfDepth - cz) * id};
  for (int i = 0; i < 12; ++i) m.w2l[i] = w2l[i];
  for (int r = 0; r < 3; ++r) {
    for (int k = 0; k < 4; ++k) {
      float s = k == 3 ? w2l[r * 4 + 3] : 0.f;
      for (int j = 0; j < 3; ++j) s += w2l[r * 4 + j] * cam[j * 4 + k];
      m.clip[r * 4 + k] = s;
    }
  }
  m.clip[12] = 0.f; m.clip[13] = 0.f; m.clip[14] = 0.f; m.clip[15] = 1.f;
  for (float v : m.clip) if (!std::isfinite(v)) return false;
  m.ok = true;
  return true;
}

} // namespace aurora::gx::pso_caster
