// PSO recomp (pso_ep3_modern_lighting_plan.md, phase 2): light probes for the scene bounce light.
//
// Three inputs, all gathered on the FIFO thread (command_processor.cpp):
//   - the scenery's triangles in world space with a colour each (the draws inside the scenery scope, decoded on
//     the CPU: vertex colour x the texture's mean colour), collected as the game draws them;
//   - probe positions: one per 2 m of walkable floor of the scene's collision mesh (its flat pieces are where the
//     player can stand), 1 m above the floor. A scene with placeholder collision (most battle stages: one flat
//     quad) gets no probes and keeps the world grid alone;
//   - a key of the map on screen: another map starts over.
// A worker thread builds a BVH over the triangles and, from each probe, casts rays in all directions; the mean
// colour of what they hit is the probe's colour. The result is handed to the renderer as the cells of a wrapped
// world grid with the same layout as the bounce light's world grid (pso_post_ao.cpp), where a probe's cell takes
// precedence over what the camera happened to see. So a place has its colour before the camera looks at it, and
// the colour is the light arriving from around it, not only the surfaces inside one cell.
//
// The mesh grows as new scenery comes into view (the game culls what is off screen); the probes are traced again
// when it has grown enough.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>
#include <unordered_set>
#include <vector>

namespace aurora::gx::pso_probes {

// the wrapped grid shared with pso_post_ao.cpp: GX x GY x GZ cells of Cell game units
inline constexpr int GX = 64, GY = 16, GZ = 64;
inline constexpr float Cell = 40.f;
inline constexpr int TexW = GX * 8, TexH = GY * 8;

struct Tri {
  float p[3][3];
  float c[3];
};
struct Probe {
  float p[3];
};

inline std::atomic<bool> g_enabled{false};   // the bounce light uses probes (set by the renderer)
inline std::mutex g_mutex;
inline std::vector<Tri> g_tris;               // the scenery so far (guarded)
inline std::unordered_set<uint64_t> g_seen;   // triangles already stored (FIFO thread only)
inline std::vector<Probe> g_probes;           // guarded
inline uint32_t g_mapKey = 0;                 // FIFO thread
inline size_t g_builtTris = 0;                // triangles the last trace used (guarded)
inline bool g_probesTraced = false;           // guarded
inline std::atomic<bool> g_busy{false};
inline std::vector<uint8_t> g_result;         // TexW x TexH RGBA8: colour, alpha = confidence (guarded)
inline uint64_t g_resultGeneration = 0;       // guarded
inline std::atomic<uint32_t> g_statTris{0}, g_statProbes{0}, g_statTraces{0}, g_statCells{0}, g_statMs{0};
inline std::chrono::steady_clock::time_point g_lastLaunch;
inline uint32_t g_jobKey = 0;                 // the map the running trace belongs to

// Sun shadows (pso_post_ao.cpp traces the scene light against the scenery per pixel): the BVH of the last build as
// two float arrays for textures - nodes, two texels each {lo.xyz, left} {hi.xyz, count}; triangles, three texels
// each {p0} {edge 1} {edge 2} - and how open the scene is toward its light (0 = everything is under cover: an
// interior whose "sun" is a fill light the scenery was never meant to block; 1 = open ground).
inline std::atomic<bool> g_wantBvh{false};    // sun shadows are on (set by the renderer)
inline std::vector<float> g_bvhNodes, g_bvhTris;   // guarded
inline uint32_t g_bvhNodeCount = 0, g_bvhTriCount = 0;   // guarded
inline uint64_t g_bvhGeneration = 0;          // guarded
inline std::atomic<float> g_sunOpen{0.f};
// vertices of scenery draws that were found to move (command_processor.cpp leaves them out of the mesh)
inline std::atomic<uint32_t> g_movingVerts{0};
inline std::atomic<uint32_t> g_meshTris{0};
// A fifth of the scenery or more moves (Tower of Caelum, Via Tubus: the stage travels): a mesh captured once
// says nothing about where that scenery is now, so sun shadows stay off.
inline bool scenery_moves() noexcept {
  const uint32_t moving = g_movingVerts.load(std::memory_order_relaxed), still = g_meshTris.load(std::memory_order_relaxed) * 3;
  return moving > 600 && moving * 4 >= still;
}
inline float g_light[3] = {0.f, 1.f, 0.f};    // unit direction to the scene light, world space (guarded)
inline float g_builtLight[3] = {0.f, 0.f, 0.f};   // the direction the last open-scene measure used (guarded)
inline constexpr uint32_t BvhTexW = 1024, BvhMaxNodes = 262144, BvhMaxTris = 174592;   // 1024 x 512 texels each

inline bool want_bvh() noexcept { return g_wantBvh.load(std::memory_order_relaxed); }
inline void set_light(const float dir[3]) {
  std::lock_guard lock(g_mutex);
  std::memcpy(g_light, dir, 12);
}

// the scenery is captured for the probes, for the sun shadows, or both
inline bool enabled() noexcept { return g_enabled.load(std::memory_order_relaxed) || g_wantBvh.load(std::memory_order_relaxed); }
inline bool probes_wanted() noexcept { return g_enabled.load(std::memory_order_relaxed); }

// Another map: forget the mesh, the probes and the result.
inline void begin_map(uint32_t key) {
  if (key == g_mapKey) return;
  std::lock_guard lock(g_mutex);
  g_mapKey = key;
  g_tris.clear();
  g_seen.clear();
  g_probes.clear();
  g_builtTris = 0;
  g_probesTraced = false;
  g_result.assign(size_t(TexW) * TexH * 4, 0);
  ++g_resultGeneration;
  g_bvhNodes.clear();
  g_bvhTris.clear();
  g_bvhNodeCount = g_bvhTriCount = 0;
  ++g_bvhGeneration;
  g_sunOpen = 0.f;
  g_statTris = 0;
  g_movingVerts = 0;
  g_meshTris = 0;
  g_statProbes = 0;
  g_statCells = 0;
}
inline bool have_probes() {
  std::lock_guard lock(g_mutex);
  return !g_probes.empty();
}
inline void set_probes(std::vector<Probe>&& probes) {
  std::lock_guard lock(g_mutex);
  g_probes = std::move(probes);
  g_probesTraced = false;
  g_statProbes = uint32_t(g_probes.size());
}

// One scenery triangle, world space. Stored once: the game draws the same scenery every frame. True when it was new.
inline bool add_triangle(const float a[3], const float b[3], const float c[3], const float colour[3]) {
  // identity: the centroid to a quarter unit and the size
  const float cx = (a[0] + b[0] + c[0]) / 3.f, cy = (a[1] + b[1] + c[1]) / 3.f, cz = (a[2] + b[2] + c[2]) / 3.f;
  const float e1[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, e2[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
  const float nx = e1[1] * e2[2] - e1[2] * e2[1], ny = e1[2] * e2[0] - e1[0] * e2[2], nz = e1[0] * e2[1] - e1[1] * e2[0];
  const float area2 = std::sqrt(nx * nx + ny * ny + nz * nz);
  if (!(area2 > 1e-3f) || !std::isfinite(area2) || std::fabs(cx) > 1e6f || std::fabs(cy) > 1e6f || std::fabs(cz) > 1e6f) return false;
  uint64_t h = 1469598103934665603ull;
  const auto mix = [&](int64_t v) { h = (h ^ uint64_t(v)) * 1099511628211ull; };
  mix(std::llround(cx * 4.f));
  mix(std::llround(cy * 4.f));
  mix(std::llround(cz * 4.f));
  mix(std::llround(area2 * 2.f));
  if (!g_seen.insert(h).second) return false;
  Tri t;
  std::memcpy(t.p[0], a, 12);
  std::memcpy(t.p[1], b, 12);
  std::memcpy(t.p[2], c, 12);
  std::memcpy(t.c, colour, 12);
  std::lock_guard lock(g_mutex);
  if (g_tris.size() < 400000) g_tris.push_back(t);
  g_statTris = uint32_t(g_tris.size());
  g_meshTris = uint32_t(g_tris.size());
  return true;
}

namespace detail {
struct Node {
  float lo[3], hi[3];
  uint32_t left, count;   // count > 0: a leaf of `count` triangles from `left`; else children at left, left + 1
};
struct Bvh {
  std::vector<Tri> tris;
  std::vector<Node> nodes;
};
inline void bounds(const Bvh& b, uint32_t first, uint32_t count, float lo[3], float hi[3]) {
  for (int k = 0; k < 3; ++k) { lo[k] = 1e30f; hi[k] = -1e30f; }
  for (uint32_t i = first; i < first + count; ++i)
    for (int v = 0; v < 3; ++v)
      for (int k = 0; k < 3; ++k) {
        lo[k] = std::min(lo[k], b.tris[i].p[v][k]);
        hi[k] = std::max(hi[k], b.tris[i].p[v][k]);
      }
}
inline void build(Bvh& b, uint32_t node, uint32_t first, uint32_t count) {
  bounds(b, first, count, b.nodes[node].lo, b.nodes[node].hi);
  if (count <= 4) { b.nodes[node].left = first; b.nodes[node].count = count; return; }
  int axis = 0;
  float best = -1.f;
  for (int k = 0; k < 3; ++k) {
    const float e = b.nodes[node].hi[k] - b.nodes[node].lo[k];
    if (e > best) { best = e; axis = k; }
  }
  const auto centre = [axis](const Tri& t) { return t.p[0][axis] + t.p[1][axis] + t.p[2][axis]; };
  const uint32_t mid = first + count / 2;
  std::nth_element(b.tris.begin() + first, b.tris.begin() + mid, b.tris.begin() + first + count,
                   [&](const Tri& x, const Tri& y) { return centre(x) < centre(y); });
  const uint32_t child = uint32_t(b.nodes.size());
  b.nodes.push_back({});
  b.nodes.push_back({});
  b.nodes[node].left = child;
  b.nodes[node].count = 0;
  build(b, child, first, mid - first);
  build(b, child + 1, mid, first + count - mid);
}
// closest hit along o + t d within tmax; returns the triangle or -1
inline int trace(const Bvh& b, const float o[3], const float d[3], float tmax) {
  const float inv[3] = {1.f / (std::fabs(d[0]) > 1e-9f ? d[0] : 1e-9f), 1.f / (std::fabs(d[1]) > 1e-9f ? d[1] : 1e-9f),
                        1.f / (std::fabs(d[2]) > 1e-9f ? d[2] : 1e-9f)};
  uint32_t stack[64];
  int sp = 0, hit = -1;
  stack[sp++] = 0;
  while (sp > 0) {
    const Node& n = b.nodes[stack[--sp]];
    float t0 = 0.f, t1 = tmax;
    for (int k = 0; k < 3; ++k) {
      float a = (n.lo[k] - o[k]) * inv[k], c = (n.hi[k] - o[k]) * inv[k];
      if (a > c) std::swap(a, c);
      t0 = std::max(t0, a);
      t1 = std::min(t1, c);
    }
    if (t0 > t1) continue;
    if (n.count == 0) {
      if (sp < 62) { stack[sp++] = n.left; stack[sp++] = n.left + 1; }
      continue;
    }
    for (uint32_t i = n.left; i < n.left + n.count; ++i) {
      const Tri& t = b.tris[i];
      const float e1[3] = {t.p[1][0] - t.p[0][0], t.p[1][1] - t.p[0][1], t.p[1][2] - t.p[0][2]};
      const float e2[3] = {t.p[2][0] - t.p[0][0], t.p[2][1] - t.p[0][1], t.p[2][2] - t.p[0][2]};
      const float px = d[1] * e2[2] - d[2] * e2[1], py = d[2] * e2[0] - d[0] * e2[2], pz = d[0] * e2[1] - d[1] * e2[0];
      const float det = e1[0] * px + e1[1] * py + e1[2] * pz;
      if (std::fabs(det) < 1e-9f) continue;
      const float idet = 1.f / det;
      const float sx = o[0] - t.p[0][0], sy = o[1] - t.p[0][1], sz = o[2] - t.p[0][2];
      const float u = (sx * px + sy * py + sz * pz) * idet;
      if (u < 0.f || u > 1.f) continue;
      const float qx = sy * e1[2] - sz * e1[1], qy = sz * e1[0] - sx * e1[2], qz = sx * e1[1] - sy * e1[0];
      const float v = (d[0] * qx + d[1] * qy + d[2] * qz) * idet;
      if (v < 0.f || u + v > 1.f) continue;
      const float tt = (e2[0] * qx + e2[1] * qy + e2[2] * qz) * idet;
      if (tt > 0.05f && tt < tmax) { tmax = tt; hit = int(i); }
    }
  }
  return hit;
}
inline int wrap(int v, int n) { return ((v % n) + n) % n; }

inline void run(std::vector<Tri> tris, std::vector<Probe> probes, uint32_t key, std::array<float, 3> light, bool wantBvh) {
  const auto t0 = std::chrono::steady_clock::now();
  Bvh b;
  b.tris = std::move(tris);
  if (b.tris.size() > BvhMaxTris) b.tris.resize(BvhMaxTris);
  b.nodes.reserve(b.tris.size());
  b.nodes.push_back({});
  if (!b.tris.empty()) build(b, 0, 0, uint32_t(b.tris.size()));
  if (wantBvh && !b.tris.empty() && b.nodes.size() <= BvhMaxNodes) {
    // How open the scene is toward its light: from the probes (where a character can stand), else from a sample of
    // the scenery's own triangles, a ray toward the light; the share that gets through.
    int through = 0, cast = 0;
    const auto test = [&](const float o[3]) {
      ++cast;
      if (trace(b, o, light.data(), 2400.f) < 0) ++through;
    };
    if (probes.size() >= 16) {
      const size_t step = std::max<size_t>(1, probes.size() / 400);
      for (size_t i = 0; i < probes.size(); i += step) test(probes[i].p);
    } else {
      const size_t step = std::max<size_t>(1, b.tris.size() / 400);
      for (size_t i = 0; i < b.tris.size(); i += step) {
        const Tri& t = b.tris[i];
        const float e1[3] = {t.p[1][0] - t.p[0][0], t.p[1][1] - t.p[0][1], t.p[1][2] - t.p[0][2]};
        const float e2[3] = {t.p[2][0] - t.p[0][0], t.p[2][1] - t.p[0][1], t.p[2][2] - t.p[0][2]};
        float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
        const float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (len < 1e-6f) continue;
        float facing = (n[0] * light[0] + n[1] * light[1] + n[2] * light[2]) / len;
        const float sign = facing < 0.f ? -1.f : 1.f;   // either side may be the visible one
        facing *= sign;
        if (facing < 0.3f || n[1] * sign / len < 0.5f) continue;   // ground-like surfaces turned to the light
        const float o[3] = {(t.p[0][0] + t.p[1][0] + t.p[2][0]) / 3.f + n[0] * sign / len * 2.f,
                            (t.p[0][1] + t.p[1][1] + t.p[2][1]) / 3.f + n[1] * sign / len * 2.f + 20.f,
                            (t.p[0][2] + t.p[1][2] + t.p[2][2]) / 3.f + n[2] * sign / len * 2.f};
        test(o);
      }
    }
    std::vector<float> nodes(b.nodes.size() * 8), packed(b.tris.size() * 12);
    for (size_t i = 0; i < b.nodes.size(); ++i) {
      const Node& n = b.nodes[i];
      const float v[8] = {n.lo[0], n.lo[1], n.lo[2], float(n.left), n.hi[0], n.hi[1], n.hi[2], float(n.count)};
      std::memcpy(&nodes[i * 8], v, sizeof v);
    }
    for (size_t i = 0; i < b.tris.size(); ++i) {
      const Tri& t = b.tris[i];
      const float v[12] = {t.p[0][0], t.p[0][1], t.p[0][2], 0.f,
                           t.p[1][0] - t.p[0][0], t.p[1][1] - t.p[0][1], t.p[1][2] - t.p[0][2], 0.f,
                           t.p[2][0] - t.p[0][0], t.p[2][1] - t.p[0][1], t.p[2][2] - t.p[0][2], 0.f};
      std::memcpy(&packed[i * 12], v, sizeof v);
    }
    std::lock_guard lock(g_mutex);
    if (key == g_jobKey) {
      g_bvhNodes = std::move(nodes);
      g_bvhTris = std::move(packed);
      g_bvhNodeCount = uint32_t(b.nodes.size());
      g_bvhTriCount = uint32_t(b.tris.size());
      ++g_bvhGeneration;
      g_sunOpen = cast >= 8 ? float(through) / float(cast) : 0.f;
    }
  }
  // directions: an even spread over the sphere (a golden-angle spiral)
  constexpr int Rays = 96;
  float dirs[Rays][3];
  for (int i = 0; i < Rays; ++i) {
    const float z = 1.f - 2.f * (float(i) + 0.5f) / float(Rays), r = std::sqrt(std::max(0.f, 1.f - z * z));
    const float a = float(i) * 2.39996323f;
    dirs[i][0] = r * std::cos(a);
    dirs[i][1] = z;
    dirs[i][2] = r * std::sin(a);
  }
  std::vector<float> sum(size_t(TexW) * TexH * 4, 0.f);
  const auto texel = [](int cx, int cy, int cz) {
    const int x = wrap(cx, GX), y = wrap(cy, GY), z = wrap(cz, GZ);
    return (size_t((z / 8) * GY + y) * TexW + size_t((z % 8) * GX + x)) * 4;
  };
  uint32_t cells = 0;
  for (const Probe& pr : probes) {
    float c[3] = {0.f, 0.f, 0.f};
    int hits = 0;
    if (!b.tris.empty())
      for (int i = 0; i < Rays; ++i) {
        const int h = trace(b, pr.p, dirs[i], 1200.f);   // 60 m: light from across a plaza still counts
        if (h < 0) continue;   // open sky or scenery not seen yet: says nothing
        c[0] += b.tris[h].c[0];
        c[1] += b.tris[h].c[1];
        c[2] += b.tris[h].c[2];
        ++hits;
      }
    if (hits < Rays / 6) continue;   // too little around it is known yet
    const float k = 1.f / float(hits);
    const int cx = int(std::floor(pr.p[0] / Cell)), cy = int(std::floor(pr.p[1] / Cell)), cz = int(std::floor(pr.p[2] / Cell));
    // the probe's own cell, and at lower weight the cell above (a character's upper body and head)
    for (int up = 0; up < 2; ++up) {
      const size_t t = texel(cx, cy + up, cz);
      const float w = up ? 0.5f : 1.f;
      if (sum[t + 3] == 0.f) ++cells;
      sum[t] += c[0] * k * w;
      sum[t + 1] += c[1] * k * w;
      sum[t + 2] += c[2] * k * w;
      sum[t + 3] += w;
    }
  }
  std::vector<uint8_t> out(size_t(TexW) * TexH * 4, 0);
  for (size_t t = 0; t < out.size(); t += 4) {
    const float w = sum[t + 3];
    if (w <= 0.f) continue;
    for (int k = 0; k < 3; ++k) out[t + k] = uint8_t(std::clamp(sum[t + k] / w, 0.f, 1.f) * 255.f + 0.5f);
    out[t + 3] = uint8_t(std::clamp(w, 0.f, 1.f) * 255.f + 0.5f);
  }
  {
    std::lock_guard lock(g_mutex);
    if (key == g_jobKey) {   // still the map this trace was started for
      g_result = std::move(out);
      ++g_resultGeneration;
      g_statCells = cells;
    }
  }
  g_statTraces.fetch_add(1);
  g_statMs = uint32_t(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
  std::fprintf(stdout, "  [probes] trace %u: %zu probes, %zu scenery triangles, %u cells lit, open to the light %.2f, %u ms\n",
               g_statTraces.load(), probes.size(), b.tris.size(), cells, g_sunOpen.load(), g_statMs.load());
  std::fflush(stdout);
  g_busy = false;
}
} // namespace detail

// Once per frame (FIFO thread, after the scenery): start a trace when there are probes and the mesh has grown
// enough since the last one, at most about once a second.
inline void tick() {
  if (!enabled() || g_busy.load()) return;
  const auto now = std::chrono::steady_clock::now();
  if (now - g_lastLaunch < std::chrono::milliseconds(900)) return;
  std::vector<Tri> tris;
  std::vector<Probe> probes;
  std::array<float, 3> light{};
  const bool wantBvh = want_bvh();
  {
    std::lock_guard lock(g_mutex);
    if ((g_probes.empty() && !wantBvh) || g_tris.size() < 64) return;
    // again when the mesh has grown by 2.5%, when probes arrived, or when the scene light has turned by about 3 degrees
    const float turned = g_light[0] * g_builtLight[0] + g_light[1] * g_builtLight[1] + g_light[2] * g_builtLight[2];
    const bool lightMoved = wantBvh && turned < 0.9986f;
    const bool grown = g_tris.size() >= g_builtTris + g_builtTris / 40 + 48;
    const bool probesNew = !g_probes.empty() && !g_probesTraced;
    if (g_builtTris != 0 && !grown && !probesNew && !lightMoved && !(wantBvh && g_bvhTriCount == 0)) return;
    tris = g_tris;
    if (probes_wanted()) probes = g_probes;
    g_builtTris = g_tris.size();
    g_probesTraced = !g_probes.empty();
    g_jobKey = g_mapKey;
    std::memcpy(light.data(), g_light, 12);
    std::memcpy(g_builtLight, g_light, 12);
  }
  g_lastLaunch = now;
  g_busy = true;
  std::thread(detail::run, std::move(tris), std::move(probes), g_jobKey, light, wantBvh).detach();
}

// For the renderer: the BVH when it is newer than `generation`.
inline bool take_bvh(uint64_t& generation, std::vector<float>& nodes, std::vector<float>& tris, uint32_t& nodeCount, uint32_t& triCount) {
  std::lock_guard lock(g_mutex);
  if (g_bvhGeneration == generation) return false;
  generation = g_bvhGeneration;
  nodes = g_bvhNodes;
  tris = g_bvhTris;
  nodeCount = g_bvhNodeCount;
  triCount = g_bvhTriCount;
  return true;
}

// For the renderer: the result when it is newer than `generation` (which is then updated).
inline bool take_result(uint64_t& generation, std::vector<uint8_t>& out) {
  std::lock_guard lock(g_mutex);
  if (g_resultGeneration == generation || g_result.empty()) return false;
  generation = g_resultGeneration;
  out = g_result;
  return true;
}

} // namespace aurora::gx::pso_probes
