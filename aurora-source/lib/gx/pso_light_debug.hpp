// PSO recomp (pso_ep3_modern_lighting_plan.md, phase 0): render debug views and the per-frame draw survey
// behind the Debug window's Render tab. Nothing here runs unless the debug window asks: view 0 leaves every
// shader config, pipeline and draw exactly as before.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace aurora::gx::pso_light_debug {

// Debug views (ShaderConfig::psoDebugView). Applied to world draws only.
enum View : uint8_t {
  ViewOff = 0,
  ViewLighting = 1,  // rasterised colour channel 0 without textures: baked vertex colour or the GX lighting result
  ViewTexture = 2,   // textures without the rasterised colour (channel colours white)
  ViewNormals = 3,   // view-space normals; draws without normals dark grey
  ViewDepth = 4,     // depth buffer value, near = bright
  ViewClass = 5,     // red = GX lighting on, green = unlit vertex colour, blue = unlit register colour
  ViewScope = 6,     // by draw-scope marker: green scenery, blue sky, red everything else (shader views 6, 7, 8)
  ViewCount
};

inline std::atomic<int> g_view{0};
// Draw scope from the exe's in-band markers (host_gfx.c hostgfx_scope_marker): 0 none, 1 scenery, 2 sky. FIFO thread.
inline int g_scope = 0;

// One row of the survey: draws that share the lighting-relevant state.
struct Key {
  std::array<uint8_t, 21> v{};
  bool operator<(const Key& rhs) const { return v < rhs.v; }
};
struct Count {
  uint32_t draws = 0;
  uint32_t verts = 0;
};
struct LitSample {  // register values of one lit draw (first few distinct)
  float lightPos[3], lightDir[3], lightColor[4], amb[4], mat[4];
  uint32_t lightMask;
  bool operator==(const LitSample& rhs) const { return std::memcmp(this, &rhs, sizeof(*this)) == 0; }
};

inline std::mutex g_mutex;
inline std::atomic<int> g_state{0};  // 0 idle, 1 requested, 2 collecting one frame, 3 ready
inline std::map<Key, Count> g_rows;
inline std::vector<LitSample> g_lit;
inline float g_fog[8];  // type, a, b, c, r, g, b, alpha of the last fogged world draw
inline bool g_fogSeen;

inline bool collecting() noexcept { return g_state.load(std::memory_order_relaxed) == 2; }

// called once per presented frame, before its draws
inline void frame_mark() noexcept {
  g_scope = 0;   // a frame never starts inside a scope
  const int s = g_state.load(std::memory_order_relaxed);
  if (s == 1) {
    std::lock_guard lock(g_mutex);
    g_rows.clear();
    g_lit.clear();
    g_fogSeen = false;
    g_state = 2;
  } else if (s == 2) {
    g_state = 3;
  }
}

inline void note(const Key& key, uint32_t verts, const LitSample* lit, const float* fog) noexcept {
  std::lock_guard lock(g_mutex);
  auto& row = g_rows[key];
  row.draws++;
  row.verts += verts;
  if (lit && g_lit.size() < 16) {
    bool known = false;
    for (const auto& s : g_lit) known |= s == *lit;
    if (!known) g_lit.push_back(*lit);
  }
  if (fog) {
    std::memcpy(g_fog, fog, sizeof g_fog);
    g_fogSeen = true;
  }
}

// The survey as a JSON object body (no braces): "draw_rows": [...], "lit_samples": [...], "gx_fog": {...}
inline std::string take_json() {
  std::lock_guard lock(g_mutex);
  std::string out = "\"draw_rows\": [";
  char line[512];
  bool first = true;
  for (const auto& [k, c] : g_rows) {
    const auto& v = k.v;
    std::snprintf(line, sizeof line,
                  "%s\n    {\"draws\": %u, \"verts\": %u, \"world\": %u, \"flat\": %u, \"lit\": %u, \"mat_src_vtx\": %u, "
                  "\"amb_src_vtx\": %u, \"light_mask\": %u, \"diff_fn\": %u, \"attn_fn\": %u, \"alpha_lit\": %u, "
                  "\"alpha_mat_src_vtx\": %u, \"num_chans\": %u, \"has_normal\": %u, \"has_color0\": %u, \"tex_gens\": %u, "
                  "\"tev_stages\": %u, \"blend_mode\": %u, \"blend_src\": %u, \"blend_dst\": %u, \"depth_compare\": %u, "
                  "\"depth_update\": %u, \"depth_func\": %u, \"fog_type\": %u, \"scope\": %u}",
                  first ? "" : ",", c.draws, c.verts, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10], v[11],
                  v[12], v[13], v[14], v[15], v[16], v[17], v[18] & 1, v[18] >> 1, v[19] & 0x0F, v[19] >> 4, v[20]);
    out += line;
    first = false;
  }
  out += "\n  ],\n  \"lit_samples\": [";
  first = true;
  for (const auto& s : g_lit) {
    std::snprintf(line, sizeof line,
                  "%s\n    {\"light0_pos_view\": [%g, %g, %g], \"light0_dir_view\": [%g, %g, %g], \"light0_color\": [%g, %g, %g, %g], "
                  "\"amb_reg\": [%g, %g, %g, %g], \"mat_reg\": [%g, %g, %g, %g], \"light_mask\": %u}",
                  first ? "" : ",", s.lightPos[0], s.lightPos[1], s.lightPos[2], s.lightDir[0], s.lightDir[1], s.lightDir[2],
                  s.lightColor[0], s.lightColor[1], s.lightColor[2], s.lightColor[3], s.amb[0], s.amb[1], s.amb[2], s.amb[3],
                  s.mat[0], s.mat[1], s.mat[2], s.mat[3], s.lightMask);
    out += line;
    first = false;
  }
  out += "\n  ],\n  \"gx_fog\": ";
  if (g_fogSeen) {
    std::snprintf(line, sizeof line, "{\"type\": %g, \"a\": %g, \"b\": %g, \"c\": %g, \"color\": [%g, %g, %g, %g]}", g_fog[0],
                  g_fog[1], g_fog[2], g_fog[3], g_fog[4], g_fog[5], g_fog[6], g_fog[7]);
    out += line;
  } else {
    out += "null";
  }
  g_state = 0;
  return out;
}

}  // namespace aurora::gx::pso_light_debug
