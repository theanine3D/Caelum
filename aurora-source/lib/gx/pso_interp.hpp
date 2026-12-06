#pragma once
// PSO recomp patch (frame interpolation): presents between game ticks show the camera moving smoothly from the
// previous tick to the current one. The game still ticks 30 times a second; the renderer replays the newest tick's
// FIFO several times with blend factor alpha (0 = previous tick, 1 = this tick). Idea after Dusklight's camera
// interpolation and record_final_mtx / lookup_replacement (dusklight/src/dusk/interp, CC0).
//
// The camera's motion is measured from the draws: for static scenery D = Mprev * Mcur^-1 is the same for every
// draw, so the most common D among matched depth-tested full-screen draws is the camera's (C = lerp(D, I, alpha);
// camera cuts snap; the last present's winner stays the camera unless the same motion refines it or another group
// clearly outweighs it, and the runner-up rigid groups help nearest matching). Objects: matched draws blend their own
// matrices, CPU-animated pieces are blended vertex by
// vertex (object_vertices), unmatched draws keep their pose under the blended camera (PSO_INTERP_OBJECTS=0: camera
// only). The world camera's zoom is blended too. Matched draws that stayed put on screen while the camera moved (3D-drawn UI),
// draws with depth testing off (the flat UI), offscreen passes (smaller viewports) and orthographic draws are left
// as they are.
//
// A draw is identified by what it draws - display list, vertex array, texture, primitive, vertex count, format and
// a hash of its vertex bytes - and how many times that combination already drew in this present.
#include "gx.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <string>
#include <vector>

namespace aurora::gx::pso_interp {

struct Record {
  std::array<PnMtx, MaxPnMtx> mtx;
  uint32_t usedIn = 0;   // present id that already matched it (nearest matching)
  std::array<Mat3x4<float>, MaxTexMtx> tex;   // texture matrices (scrolling / animated textures)
  int8_t texMoved = -1;   // its texture matrices differed from its partner's one tick earlier: 1 yes, 0 no, -1 unknown
};

inline float g_alpha = 1.f;          // this present's blend factor
inline bool g_probe = false;         // Inspect: run the blend logic at alpha 1, to report what each draw would do
inline bool g_blend = false;         // blend this present (alpha < 1 and enabled)
inline bool g_replay = false;        // a further present of the same tick (copy_tex keeps the tick's captures)
// Screen copies a further present made into its scratch textures and bound for the rest of that present: the
// destination, the tick's capture to bind again when the next present starts, and the scratch texture bound now
// (copy_tex; restore_copies, called before begin_present).
struct CopyRestore { const void* dest; GXState::CopyTextureRef tick; gfx::TextureHandle bound; };
inline std::vector<CopyRestore> g_copyRestore;
inline bool g_record = false;        // first present of a tick: store its matrices for the next tick
// a whole-screen copy drawn back (blur / distortion, play_1029_174730.q8) in the last present: the copy holds the
// tick's picture, so blending the world under it shook the screen; such presents are shown as drawn
inline bool g_screenCopySeen = false;
inline bool g_screenCopyLast = false;   // this present follows one (UI interpolation stays off as well)
inline uint64_t g_key = 0;           // the current draw's key (push_gx_draw)
inline bool g_keyValid = false;
inline bool g_screenUi = false; // classified from this draw, never inherited from an earlier one
inline uint64_t g_vtxHash = 0;       // the next draw's vertex bytes (draw_prim), so look-alike draws keep apart
inline std::unordered_map<uint64_t, Record> g_prev, g_cur;
// the keys recorded for each signature, in draw order: a draw is matched to the NEAREST unused one of the previous
// tick, not to the one with the same occurrence number - culling (an identical object leaving the screen) or
// re-sorting shifts occurrence numbers, and an occurrence match then blends toward a different object (flicker)
inline std::unordered_map<uint64_t, std::vector<uint64_t>> g_basePrev, g_baseCur;
inline std::unordered_map<uint64_t, std::vector<uint64_t>> g_looseBasePrev, g_looseBaseCur;   // without vertex bytes
inline std::unordered_map<uint64_t, std::vector<uint64_t>> g_texBasePrev, g_texBaseCur;       // without vertex bytes or texture
inline uint64_t g_statNearMiss = 0, g_statNearLoose = 0;   // world draws with no nearest partner / found one loosely
inline bool loose_enabled();
inline Record* g_match = nullptr;   // this draw's match in the previous tick
// A draw without a partner whose siblings (same signature: display list, arrays, texture, format) were matched through
// a group motion in this or the last present - a wall segment of the Tower of Caelum that wrapped around this tick,
// its twin one segment away - moves with that group: its pose one tick ago is taken as G * M (see matrix_). Drawn as
// it is, it stood up to a tick's motion ahead of the blended walls around it for one tick (the stutter, 2026-11-17).
inline std::unordered_map<uint64_t, Mat3x4<float>> g_sigGroupCur, g_sigGroupPrev;
inline Mat3x4<float> g_groupFallback;
inline bool g_groupFallbackValid = false;
inline uint64_t g_statGroupFallback = 0;
inline std::unordered_map<uint64_t, uint32_t> g_seen;   // occurrences of each base key in this present
// PSO_INTERP_STATS=1 (aurora_pso_interp_present prints them)
inline uint64_t g_statBlend, g_statMiss, g_statSnap;
inline uint64_t g_statCpuCamera = 0, g_statCpuCameraMatched = 0;
inline uint32_t g_presentId = 0;
// the camera's motion between the two ticks, measured from the draws: for static scenery D = Mprev * Mcur^-1 is the
// same matrix for every draw (the view change), so the most common D among matched world draws is the camera's.
// Collected in each present, used from the next one on (a tick's first present uses the previous tick's D).
struct DBin { uint32_t count = 0; std::array<double, 12> sum{}; };
inline std::unordered_map<uint64_t, DBin> g_dBins;
inline Mat3x4<float> g_d;                 // measured camera motion (previous tick -> this tick, in view space)
inline bool g_dValid = false;
inline uint32_t g_dCount = 0;             // how many draws agreed (stats)
inline uint32_t g_runBest = 0;
// The camera of the last present that measured one (exact alpha-1 presents do not blend, so they collect nothing)
// and the other large rigid groups of that present. A scene can hold two big rigid groups: on the Tower of Caelum
// stage the platform rides up with the camera (D = identity, ~745 draws) while the tower walls stream past it
// (~270 draws, 6.5 units per tick), and the walls are drawn first. Letting whichever group reached eight draws first
// become the camera moved the early platform pieces with the walls until the platform group took over around draw
// 490 - a different camera for different draws of one present, worst on lit/shiny surfaces (play_1108_000128.q4).
inline Mat3x4<float> g_prior;
inline bool g_priorValid = false;
inline uint32_t g_priorCount = 0;
inline uint32_t g_priorAge = 0;           // ticks since it was measured (0 = in this tick: exact for this present)
inline std::vector<Mat3x4<float>> g_groups;   // other rigid motions of that present: nearest-match hypotheses
// Group motions measured before, with their age in ticks. When part of a group jumps (Tower of Caelum: a wall segment
// wrapping around as the tower streams past), that present's measurement loses the group, and until it is measured
// again every member had no partner and was drawn unblended - all the walls jumped by up to a tick's motion, about
// every second the user saw as a whole-screen offset (2026-11-17, play_1108_000128.q4 presents 1323-1330: 298 wall
// draws without a partner for a tick). A group missing from the new measurement stays a hypothesis for two ticks.
inline std::vector<std::pair<Mat3x4<float>, uint32_t>> g_groupsKept;
inline bool same_motion(const Mat3x4<float>& a, const Mat3x4<float>& b) {
  const float* x = reinterpret_cast<const float*>(&a);
  const float* y = reinterpret_cast<const float*>(&b);
  float rot = 0.f;
  for (int r = 0; r < 3; r++)
    for (int c = 0; c < 3; c++) rot = std::fmax(rot, std::fabs(x[r * 4 + c] - y[r * 4 + c]));
  const float dx = x[3] - y[3], dy = x[7] - y[7], dz = x[11] - y[11];
  return rot <= 0.02f && dx * dx + dy * dy + dz * dz <= 0.5f * 0.5f;
}
// the world camera's projection (zoom), recorded from the first world draw of each tick's first present and blended
// between ticks: the talk camera narrows its field of view every tick while it moves in
inline Mat4x4<float> g_projPrev, g_projCur;
inline decltype(GXState::lights) g_lightsPrev, g_lightsCur;   // light state of the previous / this tick
inline bool g_lightsPrevValid = false, g_lightsCurValid = false;
inline bool g_projPrevValid = false, g_projCurValid = false, g_projTickRecorded = false;            // the largest agreeing group in this present so far
// a camera cut (the battle camera jumping to an attack view, a scene change): more than 15 units or about 14 degrees
// in one tick. Blending across it sweeps the whole picture through the scene, so such a tick is shown as drawn.
inline bool is_cut(const Mat3x4<float>& d) {
  const float* x = reinterpret_cast<const float*>(&d);
  float rot = 0.f;
  for (int r = 0; r < 3; r++)
    for (int c = 0; c < 3; c++) rot = std::fmax(rot, std::fabs(x[r * 4 + c] - (r == c ? 1.f : 0.f)));
  return rot > 0.25f || x[3] * x[3] + x[7] * x[7] + x[11] * x[11] > 15.f * 15.f;
}

// the camera correction for this present: C = lerp(D, I, alpha)
inline Mat3x4<float> g_cam;
inline bool g_camValid = false;

inline uint64_t mix(uint64_t h, uint64_t v) { return (h ^ v) * 0x100000001B3ull; }

// affine 3x4 helpers (rows: x' = r . (x, y, z, 1))
inline const float* f(const Mat3x4<float>& m) { return reinterpret_cast<const float*>(&m); }
inline Mat3x4<float> mul(const Mat3x4<float>& a, const Mat3x4<float>& b) {
  const float* x = f(a);
  const float* y = f(b);
  Mat3x4<float> out;
  float* o = reinterpret_cast<float*>(&out);
  for (int r = 0; r < 3; r++)
    for (int c = 0; c < 4; c++)
      o[r * 4 + c] = x[r * 4] * y[c] + x[r * 4 + 1] * y[4 + c] + x[r * 4 + 2] * y[8 + c] + (c == 3 ? x[r * 4 + 3] : 0.f);
  return out;
}
inline bool inverse(const Mat3x4<float>& a, Mat3x4<float>& out) {
  const float* m = f(a);
  const float a00 = m[0], a01 = m[1], a02 = m[2], a10 = m[4], a11 = m[5], a12 = m[6], a20 = m[8], a21 = m[9], a22 = m[10];
  const float c00 = a11 * a22 - a12 * a21, c01 = a12 * a20 - a10 * a22, c02 = a10 * a21 - a11 * a20;
  const float det = a00 * c00 + a01 * c01 + a02 * c02;
  if (!std::isfinite(det) || std::fabs(det) < 1e-12f) return false;
  const float id = 1.f / det;
  float* o = reinterpret_cast<float*>(&out);
  o[0] = c00 * id; o[1] = (a02 * a21 - a01 * a22) * id; o[2] = (a01 * a12 - a02 * a11) * id;
  o[4] = c01 * id; o[5] = (a00 * a22 - a02 * a20) * id; o[6] = (a02 * a10 - a00 * a12) * id;
  o[8] = c02 * id; o[9] = (a01 * a20 - a00 * a21) * id; o[10] = (a00 * a11 - a01 * a10) * id;
  for (int r = 0; r < 3; r++) o[r * 4 + 3] = -(o[r * 4] * m[3] + o[r * 4 + 1] * m[7] + o[r * 4 + 2] * m[11]);
  return true;
}
inline Mat3x4<float> lerp(const Mat3x4<float>& a, const Mat3x4<float>& b, float t) {
  Mat3x4<float> out;
  const float* x = f(a);
  const float* y = f(b);
  float* o = reinterpret_cast<float*>(&out);
  for (int i = 0; i < 12; i++) o[i] = x[i] + (y[i] - x[i]) * t;
  return out;
}
inline Mat3x4<float> rotation_only(Mat3x4<float> m) {
  float* o = reinterpret_cast<float*>(&m);
  o[3] = o[7] = o[11] = 0.f;
  return m;
}
// close enough to blend: a camera cut, a teleport or a mismatch snaps instead of sweeping through the scene
inline bool close(const Mat3x4<float>& a, const Mat3x4<float>& b, float maxMove) {
  const float* x = f(a);
  const float* y = f(b);
  float rot = 0.f, scale = 0.f;
  for (int r = 0; r < 3; r++)
    for (int c = 0; c < 3; c++) {
      rot = std::fmax(rot, std::fabs(x[r * 4 + c] - y[r * 4 + c]));
      scale = std::fmax(scale, std::fabs(y[r * 4 + c]));
    }
  const float dx = x[3] - y[3], dy = x[7] - y[7], dz = x[11] - y[11];
  return rot <= 0.35f * (scale > 0.f ? scale : 1.f) && dx * dx + dy * dy + dz * dz <= maxMove * maxMove;
}

inline bool active() { return g_blend || g_record; }
// PSO_INTERP_NOPRIOR_EXACT=0 (test switch): the behaviour before 2026-11-17 for presents without a camera measurement
inline bool noprior_off() {
  static const bool off = std::getenv("PSO_INTERP_NOPRIOR_EXACT") && std::getenv("PSO_INTERP_NOPRIOR_EXACT")[0] == '0';
  return off;
}
// Matching range (2026-11-26, user: a far object's own motion may step at the game's rate; the city's inner view spent
// ~15% of the FIFO thread recording and matching every draw). A world draw whose matrix origin, or a CPU-animated piece
// whose centre, lies farther than this from the camera (view space) gets no record and no partner: it is drawn under
// the blended camera (world-nomatch / world-cpu-camera), so the camera stays smooth; only its own motion between
// ticks is not blended. PSO_INTERP_RANGE=<units>, 0 = any distance (the old behaviour).
inline float match_range2() {
  static const float r = [] { const char* e = std::getenv("PSO_INTERP_RANGE"); return e ? float(std::atof(e)) : 300.f; }();
  return r > 0.f ? r * r : 0.f;
}
inline void note_vertices(const uint8_t* data, size_t n) {
  static const bool off = std::getenv("PSO_INTERP_NO_VTX_KEY") != nullptr;   // A/B: the old key
  if (!active() || off) return;
  if (const float r2 = match_range2(); r2 > 0.f && g_gxState.projType == GX_PERSPECTIVE) {   // key_draw keys it not
    const float* t = f(g_gxState.pnMtx[g_gxState.currentPnMtx < MaxPnMtx ? g_gxState.currentPnMtx : 0].pos);
    if (t[3] * t[3] + t[7] * t[7] + t[11] * t[11] > r2) { g_vtxHash = 0; return; }
  }
  if (n > 512) n = 512;
  uint64_t h = 0xCBF29CE484222325ull;   // equality only: 8 bytes a step (2026-11-26, ~5% of the FIFO thread before)
  size_t i = 0;
  for (; i + 8 <= n; i += 8) { uint64_t w; std::memcpy(&w, data + i, 8); h = (h ^ w) * 0x100000001B3ull; h ^= h >> 29; }
  for (; i < n; i++) h = (h ^ data[i]) * 0x100000001B3ull;
  g_vtxHash = h;
}

inline uint32_t g_traceSwitches = 0;   // PSO_INTERP_CAM_TRACE: camera changes inside the present
inline void set_camera_motion(const Mat3x4<float>& d) {   // D measured; C = lerp(D, I, alpha) for this present
  ++g_traceSwitches;
  g_d = d;
  g_dValid = !is_cut(d);
  g_camValid = g_blend && g_dValid;
  if (g_camValid) {
    Mat3x4<float> id;
    float* i = reinterpret_cast<float*>(&id);
    for (int k = 0; k < 12; k++) i[k] = (k == 0 || k == 5 || k == 10) ? 1.f : 0.f;
    g_cam = lerp(g_d, id, g_alpha);
  }
}

// May a group of `count` agreeing draws with motion `d` replace the camera midway through this present? Always when
// nothing was measured before. Within a tick the last present's winner came from these very draws, so only the same
// motion replaces it. On a tick's first present the previous tick's camera is refined by this tick's measurement of
// the same camera (within 0.75 units / ~1 degree, backed by a quarter of the previous winner's draws). A different
// rigid group must outweigh half the previous winner (a cut, a shake, a new view) before it becomes the camera.
inline uint64_t g_statNearGroup = 0, g_statTakeoverBlocked = 0;
inline bool camera_takeover(const Mat3x4<float>& d, uint32_t count) {
  if (!g_priorValid) return true;
  if (count * 2 > g_priorCount) return true;
  if (is_cut(d) && count * 4 > g_priorCount) return true;   // a cut: stop blending early in its first present
  const float* a = f(d);
  const float* p = f(g_prior);
  float rot = 0.f;
  for (int r = 0; r < 3; r++)
    for (int c = 0; c < 3; c++) rot = std::fmax(rot, std::fabs(a[r * 4 + c] - p[r * 4 + c]));
  const float dx = a[3] - p[3], dy = a[7] - p[7], dz = a[11] - p[11];
  const float move = dx * dx + dy * dy + dz * dz;
  if (rot <= 0.002f && move <= 0.05f * 0.05f) return true;   // the same measurement
  // this tick's camera, measured by a fair share of the scene (a small slow group near the camera's motion - a
  // character, a lift - must not take over either)
  if (g_priorAge != 0 && rot <= 0.02f && move <= 0.75f * 0.75f && count * 4 > g_priorCount) return true;
  ++g_statTakeoverBlocked;
  return false;
}

// a new present: alpha and whether it starts a new tick (its first present)
inline void begin_present(float alpha, bool newTick, bool enabled) {
  {   // PSO_INTERP_CAM_TRACE=1 (test aid): the camera the previous present ended with
    static const bool trace = std::getenv("PSO_INTERP_CAM_TRACE") != nullptr;
    if (trace) {
      static float lastAlpha = 0.f;
      static bool lastNew = false;
      const float* d = f(g_d);
      static uint64_t lastBlend = 0, lastMiss = 0, lastNear = 0, lastGroup = 0, lastFallback = 0;
      std::fprintf(stdout, "  [camtrace] fallback %llu\n", (unsigned long long)(g_statGroupFallback - lastFallback));
      lastFallback = g_statGroupFallback;
      std::fprintf(stdout, "  [camtrace] present %u alpha %.3f new %d blend %d camValid %d D.t=(%.3f %.3f %.3f) r01=%.4f start %u best %u switches %u groups %zu matched %llu unmatched %llu nopartner %llu viagroup %llu\n",
                   g_presentId, lastAlpha, int(lastNew), int(g_blend), int(g_camValid), d[3], d[7], d[11], d[1], g_dCount,
                   g_runBest, g_traceSwitches, g_groups.size(), (unsigned long long)(g_statBlend - lastBlend),
                   (unsigned long long)(g_statMiss - lastMiss), (unsigned long long)(g_statNearMiss - lastNear),
                   (unsigned long long)(g_statNearGroup - lastGroup));
      lastBlend = g_statBlend; lastMiss = g_statMiss; lastNear = g_statNearMiss; lastGroup = g_statNearGroup;
      lastAlpha = alpha; lastNew = newTick;
    }
    g_traceSwitches = 0;
  }
  if (newTick) {
    g_prev.swap(g_cur);
    g_cur.clear();
    g_basePrev.swap(g_baseCur);
    g_baseCur.clear();
    g_looseBasePrev.swap(g_looseBaseCur);
    g_looseBaseCur.clear();
    g_texBasePrev.swap(g_texBaseCur);
    g_texBaseCur.clear();
    g_projPrev = g_projCur;
    g_projPrevValid = g_projCurValid;
    g_projCurValid = false;
    g_lightsPrev = g_lightsCur;
    g_lightsPrevValid = g_lightsCurValid;
    g_lightsCurValid = false;
    g_projTickRecorded = false;
  }
  ++g_presentId;
  g_sigGroupPrev.swap(g_sigGroupCur);
  g_sigGroupCur.clear();
  g_alpha = alpha < 0.f ? 0.f : alpha > 1.f ? 1.f : alpha;
  const bool screenCopy = g_screenCopySeen;
  g_screenCopySeen = false;
  g_screenCopyLast = screenCopy;
  g_blend = enabled && (g_alpha < 1.f || g_probe) && !g_prev.empty() && !screenCopy;
  g_record = enabled && newTick;
  g_replay = enabled && !newTick;
  g_seen.clear();
  g_keyValid = false;
  {   // the last measuring present's most agreed camera motion (and its other rigid groups)
    if (newTick) ++g_priorAge;
    if (!g_dBins.empty()) {
      std::vector<const DBin*> bins;
      for (const auto& [k, b] : g_dBins) if (b.count >= 8) bins.push_back(&b);
      std::sort(bins.begin(), bins.end(), [](const DBin* a, const DBin* b) { return a->count > b->count; });
      const auto mean = [](const DBin& b) {
        Mat3x4<float> m;
        float* o = reinterpret_cast<float*>(&m);
        for (int i = 0; i < 12; i++) o[i] = static_cast<float>(b.sum[i] / b.count);
        return m;
      };
      g_groups.clear();
      g_priorValid = !bins.empty();
      if (g_priorValid) {
        g_prior = mean(*bins[0]);
        g_priorCount = bins[0]->count;
        g_priorAge = newTick ? 1 : 0;
        for (size_t i = 1; i < bins.size() && g_groups.size() < 3; i++) {
          const Mat3x4<float> g = mean(*bins[i]);
          if (!is_cut(g)) g_groups.push_back(g);
        }
      }
      // group motions measured in the last two ticks that this measurement lacks stay hypotheses (after the new ones)
      static const bool keepOff = std::getenv("PSO_INTERP_KEEP_GROUPS") && std::getenv("PSO_INTERP_KEEP_GROUPS")[0] == '0';
      if (!keepOff) {
        std::vector<std::pair<Mat3x4<float>, uint32_t>> kept;
        for (const auto& g : g_groups) kept.push_back({g, 0u});
        for (auto [m, age] : g_groupsKept) {
          if (newTick) ++age;
          if (age > 2) continue;
          bool known = g_priorValid && same_motion(m, g_prior);
          for (const auto& k : kept) known = known || same_motion(m, k.first);
          if (!known) kept.push_back({m, age});
        }
        g_groups.clear();
        for (const auto& k : kept)
          if (g_groups.size() < 5) g_groups.push_back(k.first);
        g_groupsKept = std::move(kept);
      }
    }
    // A measurement older than the previous tick (interpolation paused, loading) says nothing about this tick.
    if (g_priorValid && g_priorAge > 1) { g_priorValid = false; g_groups.clear(); g_groupsKept.clear(); }
    if (g_priorValid) {
      g_d = g_prior;
      g_dValid = !is_cut(g_d);
      g_dCount = g_priorCount;
    } else if (newTick) {
      g_dValid = false;   // nothing agreed (a cut, a loading screen): no camera blending this tick
    }
    g_dBins.clear();
    g_runBest = 0;
  }
  g_camValid = g_blend && g_dValid;
  if (g_camValid) {   // C = lerp(D, I, alpha): from the previous tick's camera (alpha 0) to this tick's (1)
    Mat3x4<float> id;
    float* i = reinterpret_cast<float*>(&id);
    for (int k = 0; k < 12; k++) i[k] = (k == 0 || k == 5 || k == 10) ? 1.f : 0.f;
    g_cam = lerp(g_d, id, g_alpha);
  }
}

// Screen-matrix draws have already been projected (UI or world sprites).
// ALWAYS is enabled depth testing but performs no world occlusion. PSO uses it
// for screen-space panels/text, including textureless opening/closing effects.
inline bool world_pass() {
  const auto& st = g_gxState;
  return !g_screenUi && st.projType == GX_PERSPECTIVE && st.depthCompare && st.depthFunc != GX_ALWAYS &&
         st.logicalViewport.width >= 600.f && st.logicalViewport.height >= 440.f;
}

inline bool cpu_view_space(int slot);

// key the draw that is about to be pushed (3D draws only); records this tick's matrices on the tick's first present
inline void key_draw(uint32_t dlAddr, uint32_t posArray, uint32_t tex0, uint32_t prim, uint32_t vtxCount, uint32_t fmt, bool screenUi) {
  g_screenUi = screenUi;
  g_keyValid = false;
  if (g_record && !g_projTickRecorded && world_pass()) {
    g_projCur = g_gxState.proj;
    g_projCurValid = true;
    g_lightsCur = g_gxState.lights;
    g_lightsCurValid = true;
    g_projTickRecorded = true;
  }
  if (!g_blend && !g_record) { g_vtxHash = 0; return; }
  if (!world_pass()) { g_vtxHash = 0; return; }
  if (const float r2 = match_range2(); r2 > 0.f && !screenUi) {   // beyond the matching range: camera correction only
    const float* t = f(g_gxState.pnMtx[g_gxState.currentPnMtx < MaxPnMtx ? g_gxState.currentPnMtx : 0].pos);
    if (t[3] * t[3] + t[7] * t[7] + t[11] * t[11] > r2) {
      g_vtxHash = 0; g_key = 0; g_keyValid = true; g_match = nullptr; g_groupFallbackValid = false;
      return;
    }
  }
  uint64_t h = 0xCBF29CE484222325ull;
  h = mix(h, dlAddr); h = mix(h, posArray); h = mix(h, tex0); h = mix(h, prim); h = mix(h, vtxCount); h = mix(h, fmt);
  const uint64_t looseH = mix(h, 0x1005E);
  uint64_t texH = 0x7E5ull;   // the same mesh whatever its texture (a face's blink or mouth texture swapped)
  texH = mix(texH, dlAddr); texH = mix(texH, posArray); texH = mix(texH, prim); texH = mix(texH, vtxCount); texH = mix(texH, fmt);
  h = mix(h, g_vtxHash);
  g_vtxHash = 0;
  const uint32_t n = g_seen[h]++;
  g_key = mix(h, n);
  g_keyValid = true;
  if (g_record && g_cur.try_emplace(g_key, Record{g_gxState.pnMtx, 0, g_gxState.texMtxs}).second) { g_baseCur[h].push_back(g_key); g_looseBaseCur[looseH].push_back(g_key); g_texBaseCur[texH].push_back(g_key); }
  g_match = nullptr;
  g_groupFallbackValid = false;
  if (g_blend) {   // nearest unused record of this signature, judged where this draw was one tick ago (D * M)
    const auto bit = g_basePrev.find(h);
    {
      // CP/XF decoding already converts the hardware row index into a matrix slot.
      const int m = g_gxState.currentPnMtx < MaxPnMtx ? g_gxState.currentPnMtx : 0;
      Mat3x4<float> want = g_dValid ? mul(g_d, g_gxState.pnMtx[m].pos) : g_gxState.pnMtx[m].pos;
      const float* w = f(want);
      // a static object lines up almost exactly (D accounts for the camera), a moving one moves a few units per
      // tick; anything farther is a different object - this draw has no partner (it was culled or did not exist
      // last tick) and is drawn as it is instead of sweeping in from a look-alike elsewhere
      float best = 4.f * 4.f;
      const auto nearest = [&](const std::vector<uint64_t>& keys) {
        for (const uint64_t k : keys) {
          const auto rit = g_prev.find(k);
          if (rit == g_prev.end() || rit->second.usedIn == g_presentId) continue;
          const float* q = f(rit->second.mtx[m].pos);
          const float dx = q[3] - w[3], dy = q[7] - w[7], dz = q[11] - w[11];
          const float d = dx * dx + dy * dy + dz * dz;
          if (d < best) { best = d; g_match = &rit->second; }
        }
      };
      if (bit != g_basePrev.end()) nearest(bit->second);
      // No camera measured yet (the first blending present after a pause, a load, or a tick that had no blending
      // present): without D and the group hypotheses the nearest search pairs the scene's moving parts with nothing -
      // on the Tower of Caelum stage all ~290 wall draws were drawn a tick ahead of the blended platform, and the walls
      // (drawn first) became the camera until the platform outweighed them midway through the present: the
      // whole-screen jump after every resume from the Debug window's pause (2026-11-17). The draw's own record of the
      // last tick (same identity) is its partner then; matrix_ blends its own two matrices (world-early-match).
      if (!g_match && !g_priorValid && !noprior_off())
        if (const auto e = g_prev.find(g_key); e != g_prev.end() && e->second.usedIn != g_presentId) g_match = &e->second;
      // a member of another large rigid group (the tower streaming past the platform the camera rides on): where it
      // was one tick ago follows that group's motion, not the camera's
      if (!g_match && bit != g_basePrev.end() && g_dValid)
        for (const auto& g : g_groups) {
          want = mul(g, g_gxState.pnMtx[m].pos);
          best = 4.f * 4.f;
          nearest(bit->second);
          if (g_match) { ++g_statNearGroup; g_sigGroupCur[h] = g; break; }
        }
      // no partner, but its siblings move with a group: it moves with that group too (a wrapped segment)
      static const bool fallbackOff = std::getenv("PSO_INTERP_GROUP_FALLBACK") && std::getenv("PSO_INTERP_GROUP_FALLBACK")[0] == '0';
      // An extra copy whose twin already stands where it is (static under the camera, only used up by another copy) is
      // drawn as it is: the group motion would move it away from its place.
      bool twinInPlace = false;
      if (!g_match && g_dValid && !fallbackOff && bit != g_basePrev.end() && (g_sigGroupCur.count(h) || g_sigGroupPrev.count(h))) {
        const Mat3x4<float> here = mul(g_d, g_gxState.pnMtx[m].pos);
        const float* hw = f(here);
        for (const uint64_t k : bit->second) {
          const auto rit = g_prev.find(k);
          if (rit == g_prev.end()) continue;
          const float* q = f(rit->second.mtx[m].pos);
          if ((q[3] - hw[3]) * (q[3] - hw[3]) + (q[7] - hw[7]) * (q[7] - hw[7]) + (q[11] - hw[11]) * (q[11] - hw[11]) < 16.f) { twinInPlace = true; break; }
        }
      }
      if (!g_match && g_dValid && !fallbackOff && !twinInPlace) {
        const Mat3x4<float>* group = nullptr;
        if (const auto c = g_sigGroupCur.find(h); c != g_sigGroupCur.end()) group = &c->second;
        else if (const auto p = g_sigGroupPrev.find(h); p != g_sigGroupPrev.end()) group = &p->second;
        if (group) {
          g_groupFallback = *group;
          g_groupFallbackValid = true;
          ++g_statGroupFallback;
        }
      }
      want = g_dValid ? mul(g_d, g_gxState.pnMtx[m].pos) : g_gxState.pnMtx[m].pos;
      // the same draw with changed vertex bytes (CPU-written colours/UVs): half the distance
      if (!g_match && loose_enabled()) {
        const auto lit = g_looseBasePrev.find(looseH);
        best = 2.f * 2.f;
        if (lit != g_looseBasePrev.end()) nearest(lit->second);
        if (g_match) ++g_statNearLoose;
      }
      // The same mesh with another texture (2026-11-26, recording faceflicker): a face whose eye or mouth texture
      // changed this tick had no partner and was drawn at this tick's pose while the hair around it was blended -
      // the hair poked through the face for one tick. Its partner is the same mesh last tick (half the distance).
      // Not proven to be the cause yet: PSO_INTERP_TEXSWAP=1 turns it on; PSO_INTERP_TEXSWAP_TRACE=1: each such pairing.
      static const bool texSwapOff = !(std::getenv("PSO_INTERP_TEXSWAP") && std::getenv("PSO_INTERP_TEXSWAP")[0] == '1');
      if (!g_match && !texSwapOff && loose_enabled()) {
        const auto tit = g_texBasePrev.find(texH);
        best = 2.f * 2.f;
        if (tit != g_texBasePrev.end()) nearest(tit->second);
        static const bool texTrace = std::getenv("PSO_INTERP_TEXSWAP_TRACE") != nullptr;
        if (g_match && texTrace)
          std::fprintf(stdout, "  [interp-tex] present %u dl %08x vtx %u: partner is the same mesh with another texture\n",
                       g_presentId, dlAddr, vtxCount);
      }
      if (g_match) g_match->usedIn = g_presentId; else ++g_statNearMiss;
      {   // PSO_INTERP_MISS_TRACE=1 (test aid): the draws without a partner, buffered per present; printed for the first
          // present with more than 60 of them (where each one is now, and its nearest same-signature draw last tick)
        static const bool mt = std::getenv("PSO_INTERP_MISS_TRACE") != nullptr;
        static std::vector<std::string> lines;
        static uint32_t linesPresent = 0;
        static bool printed = false;
        if (mt && !printed) {
          if (linesPresent != g_presentId) {
            if (lines.size() > 60 && linesPresent > 100) {
              for (const auto& l : lines) std::fputs(l.c_str(), stdout);
              std::fflush(stdout);
              printed = true;
            }
            lines.clear();
            linesPresent = g_presentId;
          }
          if (!g_match && !printed) {
            const float* c = f(g_gxState.pnMtx[m].pos);
            const float* wc = f(mul(g_d, g_gxState.pnMtx[m].pos));
            float bestD = 1e30f, bx = 0, by = 0, bz = 0;
            size_t sibs = 0;
            if (bit != g_basePrev.end())
              for (const uint64_t k : bit->second) {
                const auto rit = g_prev.find(k);
                if (rit == g_prev.end()) continue;
                ++sibs;
                const float* q = f(rit->second.mtx[m].pos);
                const float d = (q[3] - wc[3]) * (q[3] - wc[3]) + (q[7] - wc[7]) * (q[7] - wc[7]) + (q[11] - wc[11]) * (q[11] - wc[11]);
                if (d < bestD) { bestD = d; bx = q[3] - wc[3]; by = q[7] - wc[7]; bz = q[11] - wc[11]; }
              }
            char buf[256];
            std::snprintf(buf, sizeof buf, "  [miss] present %u sig %016llx dl %08x vtx %u now (%.1f %.1f %.1f) siblings last tick %zu nearest offset (%.2f %.2f %.2f) fallback %d\n",
                          g_presentId, (unsigned long long)h, dlAddr, vtxCount, c[3], c[7], c[11], sibs, bx, by, bz, int(g_groupFallbackValid));
            lines.emplace_back(buf);
          }
        }
      }
    }
  }
  if (g_blend) {
    const auto it = g_prev.find(g_key);
    if (it != g_prev.end()) {
      ++g_statBlend;
      const auto& vp = g_gxState.logicalViewport;
      if (world_pass()) {
        const int m = g_gxState.currentPnMtx < MaxPnMtx ? g_gxState.currentPnMtx : 0;
        Mat3x4<float> inv;
        // CPU-skinned positions already contain the camera transform. Their
        // identity PN matrices cannot measure it. Idle strips occasionally
        // keep identical vertex bytes and used to create an identity camera
        // consensus halfway through repeated model passes: the first pass
        // wrote native depth, the next drew an interpolated pose behind it.
        if (!cpu_view_space(m) && inverse(g_gxState.pnMtx[m].pos, inv)) {
          const Mat3x4<float> d = mul(it->second.mtx[m].pos, inv);
          const float* x = f(d);
          uint64_t k = 0xCBF29CE484222325ull;
          for (int i : {0, 2, 8, 10}) k = mix(k, (uint64_t)(int64_t)std::lround(x[i] * 500.f));
          for (int i : {3, 7, 11}) k = mix(k, (uint64_t)(int64_t)std::lround(x[i] * 20.f));
          auto& b = g_dBins[k];
          ++b.count;
          for (int i = 0; i < 12; i++) b.sum[i] += x[i];
          // this present's own measurement takes over as soon as enough draws agree: the previous present's D is
          // the previous tick's motion on a tick's first present (stale across shakes, cuts and zooms) - but only
          // as a refinement of the same camera, or once it clearly dominates (see camera_takeover)
          // Without a prior there is no takeover inside the present: the first group to reach eight draws would be the
          // camera for the draws until the next one overtakes it (two cameras in one picture). The bins still make the
          // next present's prior; this present's matched draws blend their own matrices.
          if (b.count >= 8 && b.count > g_runBest && (g_priorValid || noprior_off())) {
            Mat3x4<float> mean;
            float* o = reinterpret_cast<float*>(&mean);
            for (int i = 0; i < 12; i++) o[i] = static_cast<float>(b.sum[i] / b.count);
            if (camera_takeover(mean, b.count)) {
              g_runBest = b.count;
              set_camera_motion(mean);
            }
          }
        }
      }
    } else ++g_statMiss;
  }
}

inline bool blending_draw() { return g_blend && g_keyValid; }

// Ninja's CPU-skinned model vertices are already in view space. Their identity
// PN matrix says nothing about whether they moved on screen between ticks.
inline bool cpu_view_space(int slot) {
  const auto& st = g_gxState;
  if (st.lastVtxFmt >= MaxVtxFmt || st.vtxDesc[GX_VA_POS] != GX_DIRECT) return false;
  const auto& position = st.vtxFmts[st.lastVtxFmt].attrs[GX_VA_POS];
  if (position.type != GX_F32 || position.cnt != GX_POS_XYZ) return false;
  for (int a = GX_VA_PNMTXIDX; a <= GX_VA_TEX7MTXIDX; ++a) if (st.vtxDesc[a] != GX_NONE) return false;
  const float* m = f(st.pnMtx[slot].pos);
  for (int i = 0; i < 12; ++i)
    if (std::fabs(m[i] - ((i == 0 || i == 5 || i == 10) ? 1.f : 0.f)) > 1e-5f) return false;
  return true;
}

// the matrix this draw uses in this present (pos: true = position, false = normal)
inline Mat3x4<float> matrix_(int slot, bool pos, const char** how);
// Material passes with the same native transform must share their interpolated
// pose. UV animation can remove one pass's draw identity, and camera consensus
// can refine mid-present; independently resolving those passes changes depth
// and makes layered scenery flash (Lupus Silva 2 during C-stick pans).
struct WorldPoseKey {
  std::array<uint32_t,47> words{};
  bool operator==(const WorldPoseKey& other) const { return words==other.words; }
};
struct WorldPoseHash {
  size_t operator()(const WorldPoseKey& key) const {
    uint64_t hash=0xCBF29CE484222325ull;
    for(auto word:key.words) hash=mix(hash,word);
    return static_cast<size_t>(hash);
  }
};
struct WorldPose { Mat3x4<float> pos,nrm; };
inline std::unordered_map<WorldPoseKey,WorldPose,WorldPoseHash> g_worldPoses;
inline uint32_t g_worldPosePresent=0;
inline float g_worldPoseAlpha=-1;
inline Mat3x4<float> matrix(int slot, bool pos) {
  const char* how="exact";
  if(!blending_draw() || !world_pass()) return matrix_(slot,pos,&how);
  if(g_worldPosePresent!=g_presentId || g_worldPoseAlpha!=g_alpha) {
    g_worldPoses.clear();g_worldPosePresent=g_presentId;g_worldPoseAlpha=g_alpha;
  }
  WorldPoseKey key;
  const auto& st=g_gxState;
  std::memcpy(key.words.data(),&st.pnMtx[slot].pos,48);
  std::memcpy(key.words.data()+12,&st.pnMtx[slot].nrm,48);
  std::memcpy(key.words.data()+24,&st.proj,64);
  const auto& vp=st.logicalViewport;
  const float view[]={vp.left,vp.top,vp.width,vp.height,vp.znear,vp.zfar};
  std::memcpy(key.words.data()+40,view,sizeof view);
  key.words[46]=cpu_view_space(slot);
  auto it=g_worldPoses.find(key);
  if(it==g_worldPoses.end()) {
    WorldPose pose{matrix_(slot,true,&how),matrix_(slot,false,&how)};
    it=g_worldPoses.emplace(key,pose).first;
  }
  return pos ? it->second.pos : it->second.nrm;
}
inline Mat3x4<float> matrix_(int slot, bool pos, const char** how) {
  const Mat3x4<float>& cur = pos ? g_gxState.pnMtx[slot].pos : g_gxState.pnMtx[slot].nrm;
  if (!blending_draw()) { if (g_screenUi) *how = "screen-space"; return cur; }
  // world draws: depth-tested, in a full-screen view (an offscreen pass - the drop shadow's texture - has its own
  // smaller viewport and its own camera, so it is left as it is)
  const auto& vp = g_gxState.logicalViewport;
  const bool fullView = vp.width >= 600.f && vp.height >= 440.f;
  const bool world = world_pass() && g_camValid;
  if (g_gxState.depthCompare && !fullView) { *how = "offscreen"; return cur; }
  const Record* rec = g_match;   // nearest match (key_draw)
  const Mat3x4<float>* prev = nullptr;
  if (rec) prev = pos ? &rec->mtx[slot].pos : &rec->mtx[slot].nrm;
  static const bool objects = !(std::getenv("PSO_INTERP_OBJECTS") && std::getenv("PSO_INTERP_OBJECTS")[0] == '0');
  // A matched local-space draw can interpolate before eight draws have
  // established the camera consensus. Leaving early batches native and later
  // batches blended gives the same world surface different depths in one
  // present (visible as flashes on layered scenery). Do not cross camera cuts
  // or touch CPU-view-space, screen UI, offscreen, or unmatched draws.
  if(objects&&!g_camValid&&world_pass()&&prev&&!cpu_view_space(slot)){
    Mat3x4<float> inv;
    if(inverse(g_gxState.pnMtx[slot].pos,inv)&&!is_cut(mul(rec->mtx[slot].pos,inv))){
      *how="world-early-match";return lerp(*prev,cur,g_alpha);
    }
  }
  if (!world) {   // flat UI (depth testing off) / no camera: as drawn. UI pieces matched by draw order would be
                  // blended with a different piece whenever one opens or closes (shaking, flying panels)
    *how = "flat";
    return cur;
  }
  if (cpu_view_space(slot)) {
    // object_vertices already blends animation in the current tick's view
    // space. Always move that result under the blended camera, with or without
    // a PN-matrix partner. Loose identity matches must not turn models into
    // screen-fixed draws, nor blend identity PN matrices instead of the camera.
    ++g_statCpuCamera;
    if (rec) ++g_statCpuCameraMatched;
    *how = "world-cpu-camera";
    return mul(pos ? g_cam : rotation_only(g_cam), cur);
  }
  if (prev) {     // a matched draw that did not move on screen while the camera did is fixed to the screen (UI)
    Mat3x4<float> inv;
    if (inverse(pos ? g_gxState.pnMtx[slot].pos : cur, inv)) {
      const Mat3x4<float> di = mul(pos ? *prev : rec->mtx[slot].pos, inv);
      bool fixed = true, still = true;
      for (int i = 0; i < 12; i++) {
        const float e = (i == 0 || i == 5 || i == 10) ? 1.f : 0.f;
        fixed = fixed && std::fabs(f(di)[i] - e) < 1e-3f;
        still = still && std::fabs(f(g_d)[i] - e) < 1e-3f;
      }
      if (fixed && !still) { *how = "screen-fixed"; return cur; }
    }
  }
  if (!pos) {     // normals follow the camera's rotation; the object's own turn is small within a tick
    return mul(rotation_only(g_cam), cur);
  }
  // object motion (default): matched draws blend their own matrices; CPU-animated pieces are blended vertex by vertex
  // (object_vertices), so a model's parts move together. PSO_INTERP_OBJECTS=0: camera only - every world draw at this
  // tick's pose under the blended camera.
  if (!objects) { *how = "camera"; return mul(g_cam, cur); }
  if (prev) {     // its own matrices of both ticks (camera and object motion), blended
    if (close(*prev, cur, 200.f)) { *how = "world-blend"; return lerp(*prev, cur, g_alpha); }
    ++g_statSnap;
    *how = "world-snap";
  } else if (g_groupFallbackValid) {   // a member of a moving group without its own partner (key_draw)
    *how = "world-group-motion";
    return lerp(mul(g_groupFallback, cur), cur, g_alpha);
  } else *how = "world-nomatch";
  return mul(g_cam, cur);
}

// the projection this draw uses: the world camera's (exactly this tick's) is blended from the previous tick's;
// any other projection, or a zoom jump of more than 25% in one tick (a cut), is left as it is
inline Mat4x4<float> projection(const Mat4x4<float>& cur) {
  if (!g_blend || !g_camValid || !g_projPrevValid || !g_projCurValid || !world_pass()) return cur;
  const float* c = reinterpret_cast<const float*>(&cur);
  const float* w = reinterpret_cast<const float*>(&g_projCur);
  const float* p = reinterpret_cast<const float*>(&g_projPrev);
  for (int i = 0; i < 16; i++) if (c[i] != w[i]) return cur;
  for (int i : {0, 5}) {
    const float a = std::fabs(p[i]), b = std::fabs(w[i]);
    if (a <= 0.f || b <= 0.f || a / b > 1.25f || b / a > 1.25f) return cur;
  }
  Mat4x4<float> out;
  float* o = reinterpret_cast<float*>(&out);
  for (int i = 0; i < 16; i++) o[i] = p[i] + (w[i] - p[i]) * g_alpha;
  return out;
}

// ---- object motion (on with interpolation; PSO_INTERP_OBJECTS=0 turns it off) ----
// Matched draws with their own matrices blend lerp(Mprev, Mcur) (see matrix_). Pieces the game animates on the CPU
// (identity position matrix; direct float XYZ positions already in view space, optionally direct float normals) are
// blended vertex by vertex: they are identified by everything except position and normal - texture coordinates and
// colours do not change between ticks - plus texture, primitive, count, format and render pass (depth and blend state);
// among the previous tick's pieces with that signature the nearest one (its centre moved into this tick's view space
// with D^-1, or left where it was for pieces that ride with the camera; within 8 units) is the match, each used once
// per present. Blended position: lerp(D^-1 * pprev, pcur, alpha); the camera correction is
// then applied by the identity matrix as for every world draw. Unmatched transparent particle quads can fade in;
// other unmatched pieces are drawn as they are.
// Inspect: how this draw's matrix is treated. 1 = own motion blended, 2 = follows the blended camera only, 3 = not at all
inline uint8_t matrix_status(int slot, const char** why) {
  const char* how = nullptr;
  (void)matrix_(slot, true, &how);
  if (!g_blend) { *why = g_screenCopyLast ? "off this present (screen-copy effect)" : "no 3D draws in the previous tick to blend from"; return 3; }
  if (!how) { *why = "not a world draw, and not matched"; return 3; }
  *why = how;
  if (!std::strcmp(how, "world-blend") || !std::strcmp(how, "world-early-match")) return 1;
  if (!std::strcmp(how, "world-cpu-camera") || !std::strcmp(how, "camera") || !std::strcmp(how, "world-snap") ||
      !std::strcmp(how, "world-nomatch")) return 2;
  return 3;
}

inline bool objects_enabled() {
  static const bool on = !(std::getenv("PSO_INTERP_OBJECTS") && std::getenv("PSO_INTERP_OBJECTS")[0] == '0');
  return on;
}
inline bool g_lastLooseReject = false;   // object_vertices: this piece's loose partner had another shape
// Shape check with rotation (2026-12-06, recording playerstutter): the shape check compares each vertex's offset from
// the piece's centre with its partner's. A character turning round (walking left, then right) rotates every piece of
// its body 30-90 degrees in one tick, so the offsets differed by half the piece size or more and nearly every piece
// of the player failed the check: each was drawn as it is, and the per-character fallback drew the whole player at
// the tick's pose - a visible jump at every turn, start and stop. A piece that only rotated is the same piece: its
// shape error is now what is left after the best rotation (Horn's quaternion method, 4x4 Jacobi), for rotations up to
// 120 degrees (a mirrored twin - hair strips - is a 180-degree flip at most and stays apart). A blink deforms the
// eyelid and still fails. Add the offsets of each vertex pair (current piece, last tick's partner) with add(), then
// rms_after_rotation(). PSO_INTERP_SHAPE_ROTATE=0: offsets only (the old check).
struct RigidFit {
  double s[3][3] = {};    // sum of prev offset (row) x current offset (column)
  double cc = 0, pp = 0;  // sums of squared offset lengths
  void add(const double c[3], const double p[3]) {
    for (int a = 0; a < 3; a++)
      for (int b = 0; b < 3; b++) s[a][b] += p[a] * c[b];
    cc += c[0] * c[0] + c[1] * c[1] + c[2] * c[2];
    pp += p[0] * p[0] + p[1] * p[1] + p[2] * p[2];
  }
  // RMS distance left after rotating last tick's offsets onto the current ones; a negative value when the best
  // rotation turns more than maxDegrees.
  float rms_after_rotation(size_t count, float maxDegrees, float* degreesOut = nullptr) const {
    if (!count) return 0.f;
    const double sxx = s[0][0], sxy = s[0][1], sxz = s[0][2], syx = s[1][0], syy = s[1][1], syz = s[1][2],
                 szx = s[2][0], szy = s[2][1], szz = s[2][2];
    double n[4][4] = {{sxx + syy + szz, syz - szy, szx - sxz, sxy - syx},
                      {syz - szy, sxx - syy - szz, sxy + syx, szx + sxz},
                      {szx - sxz, sxy + syx, -sxx + syy - szz, syz + szy},
                      {sxy - syx, szx + sxz, syz + szy, -sxx - syy + szz}};
    double v[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    for (int sweep = 0; sweep < 24; sweep++) {   // cyclic Jacobi: n becomes diagonal, v holds the eigenvectors
      double off = 0, diag = 0;
      for (int a = 0; a < 4; a++) {
        diag += n[a][a] * n[a][a];
        for (int b = a + 1; b < 4; b++) off += n[a][b] * n[a][b];
      }
      if (off <= 1e-24 * (diag + 1e-30)) break;
      for (int p = 0; p < 3; p++)
        for (int q = p + 1; q < 4; q++) {
          if (std::fabs(n[p][q]) < 1e-300) continue;
          const double theta = (n[q][q] - n[p][p]) / (2.0 * n[p][q]);
          const double t = (theta >= 0 ? 1.0 : -1.0) / (std::fabs(theta) + std::sqrt(theta * theta + 1.0));
          const double c = 1.0 / std::sqrt(t * t + 1.0), sn = t * c;
          for (int k = 0; k < 4; k++) {
            const double kp = n[k][p], kq = n[k][q];
            n[k][p] = c * kp - sn * kq; n[k][q] = sn * kp + c * kq;
          }
          for (int k = 0; k < 4; k++) {
            const double pk = n[p][k], qk = n[q][k];
            n[p][k] = c * pk - sn * qk; n[q][k] = sn * pk + c * qk;
          }
          for (int k = 0; k < 4; k++) {
            const double kp = v[k][p], kq = v[k][q];
            v[k][p] = c * kp - sn * kq; v[k][q] = sn * kp + c * kq;
          }
        }
    }
    int top = 0;
    for (int a = 1; a < 4; a++) if (n[a][a] > n[top][top]) top = a;
    const double qn = std::sqrt(v[0][top] * v[0][top] + v[1][top] * v[1][top] + v[2][top] * v[2][top] + v[3][top] * v[3][top]);
    const double w = qn > 0 ? std::fabs(v[0][top]) / qn : 1.0;
    const double degrees = 2.0 * std::acos(std::min(1.0, w)) * (180.0 / 3.14159265358979323846);
    if (degreesOut) *degreesOut = float(degrees);
    if (degrees > maxDegrees) return -1.f;
    return float(std::sqrt(std::max(0.0, cc + pp - 2.0 * n[top][top]) / double(count)));
  }
};
// Unique exact partner (2026-12-06, recording playerstutter): with rotation allowed, the player's hip and coat pieces
// still failed the shape check on most ticks (they deform every tick, best rotation 40-160 degrees and still off),
// and each failure drew the whole player at the tick's pose. The check exists to refuse a wrong partner (a mirrored
// twin with the same texture coordinates). When the piece has exactly one exact partner (same texture coordinates,
// texture and render pass) within reach and none of them was taken by another piece, there is no other piece it can
// be: it is blended whatever its shape. Loose partners (texture coordinates changed) keep the check.
// PSO_INTERP_SHAPE_UNIQUE=0: the check for every pair (as before).
inline bool unique_exact_partner(bool exact, uint32_t candidates, uint32_t takenByOthers) {
  static const bool off = std::getenv("PSO_INTERP_SHAPE_UNIQUE") && std::getenv("PSO_INTERP_SHAPE_UNIQUE")[0] == '0';
  return !off && exact && candidates == 1 && takenByOthers == 0;
}
// test aid (PSO_INTERP_CHAR_TRACE): the last rotation_tolerant_shape call's plain error, rotation and rotated error
inline float g_lastShapePlain = 0.f, g_lastShapeDegrees = -1.f, g_lastShapeRotated = -1.f;
// The shape error of a pair: the plain offset difference, or - when that fails the check (more than a third of the
// piece size + 0.3) - the error left after the best rotation of up to 120 degrees, if smaller.
inline float rotation_tolerant_shape(float plain, float size, const RigidFit& fit, size_t count) {
  static const bool rotateOff = std::getenv("PSO_INTERP_SHAPE_ROTATE") && std::getenv("PSO_INTERP_SHAPE_ROTATE")[0] == '0';
  g_lastShapePlain = plain; g_lastShapeDegrees = -1.f; g_lastShapeRotated = -1.f;
  if (rotateOff || plain <= size / 3.f + 0.3f) return plain;
  const float rotated = fit.rms_after_rotation(count, 120.f, &g_lastShapeDegrees);
  g_lastShapeRotated = rotated;
  return rotated >= 0.f && rotated < plain ? rotated : plain;
}
// Per-character fallback (2026-11-26, recording faceflicker): the CPU-animated pieces of a character whose face
// changes shape this tick (a blink), found before the tick is drawn (aurora_pso_interp_prescan, command_processor.cpp)
// and keyed by a hash of their vertex bytes. They are drawn at this tick's pose, all of the character together, so no
// part of it is blended while another is not.
inline std::unordered_set<uint64_t> g_nativePieces;
inline uint64_t g_statNativeChar = 0;
inline uint64_t g_statAnyPass = 0;   // pieces paired across render passes (object_vertices)
inline std::unordered_set<uint64_t> g_prescanAll;   // test aid: every piece the scan found this tick
inline std::unordered_map<uint64_t, int> g_prescanWhy;   // test aid: the scan's decision per piece hash
inline uint64_t piece_bytes_hash(const uint8_t* d, size_t n) {
  uint64_t h = 0xCBF29CE484222325ull;
  for (size_t i = 0; i < n; i++) h = (h ^ d[i]) * 0x100000001B3ull;
  return h ^ n;
}
struct Piece {
  float cx = 0.f, cy = 0.f, cz = 0.f;
  std::vector<float> pos;
  uint32_t usedIn = 0;   // present id that already matched it
};
inline std::unordered_map<uint64_t, std::vector<Piece>> g_objPrev, g_objCur;
// Loose identity (no texture coordinates or texture): sprite-sheet frames and texture swaps of the same piece.
// Entries point into g_objPrev/g_objCur so a piece is used once whichever identity matched it.
struct LooseRef { uint64_t sig; uint32_t index; };
inline std::unordered_map<uint64_t, std::vector<LooseRef>> g_loosePrev, g_looseCur;
// the same pieces keyed without the render pass (depth / blend state): see the any-pass search in object_vertices
inline std::unordered_map<uint64_t, std::vector<LooseRef>> g_anyPassPrev, g_anyPassCur;
inline uint64_t g_statObjBlend = 0, g_statObjMiss = 0, g_statSpriteBlend = 0, g_statSpriteMiss = 0;
inline uint64_t g_statLooseBlend = 0, g_statMissNoSig = 0, g_statMissFar = 0;
inline uint64_t g_statSpawnFade = 0;
inline uint64_t g_statObjViewSpace = 0;   // CPU-animated pieces matched where they were in view space (camera-attached)
inline bool loose_enabled() {
  static const bool on = !(std::getenv("PSO_INTERP_LOOSE") && std::getenv("PSO_INTERP_LOOSE")[0] == '0');
  return on;
}

inline float be_f32(const uint8_t* p) {
  const uint32_t b = (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
  float f;
  std::memcpy(&f, &b, 4);
  return f;
}
inline void put_be_f32(uint8_t* p, float f) {
  uint32_t b;
  std::memcpy(&b, &f, 4);
  p[0] = (uint8_t)(b >> 24); p[1] = (uint8_t)(b >> 16); p[2] = (uint8_t)(b >> 8); p[3] = (uint8_t)b;
}
inline void objects_new_tick() {
  g_objPrev.swap(g_objCur);
  g_objCur.clear();
  g_loosePrev.swap(g_looseCur);
  g_looseCur.clear();
  g_anyPassPrev.swap(g_anyPassCur);
  g_anyPassCur.clear();
}

// An unmatched transparent particle has no position to interpolate from. Fade its
// first visible tick instead of inventing motion or borrowing a distant particle.
// This also covers reappearance after culling; draw history cannot prove birth.
// Only a single quad with a provably vertex-alpha-modulated output qualifies.
// Work on upload bytes, never native history. Matched particles keep native colour.
inline bool spawn_vertices(uint32_t fmt, uint32_t prim, uint32_t vtxCount, uint32_t vtxSize,
                           uint32_t colorOffset, const uint8_t* data, std::vector<uint8_t>& out) {
  static const bool on = !(std::getenv("PSO_INTERP_SPAWN") && std::getenv("PSO_INTERP_SPAWN")[0] == '0');
  const auto& st = g_gxState;
  if (!on || !g_blend || !g_camValid || !objects_enabled() || prim != GX_QUADS || vtxCount != 4 ||
      st.depthUpdate || st.blendMode != GX_BM_BLEND || st.blendFacSrc != GX_BL_SRCALPHA ||
      (st.blendFacDst != GX_BL_INVSRCALPHA && st.blendFacDst != GX_BL_ONE) || st.numTevStages != 1 ||
      st.vtxDesc[GX_VA_CLR0] != GX_DIRECT || st.vtxDesc[GX_VA_CLR1] != GX_NONE ||
      st.vtxFmts[fmt].attrs[GX_VA_CLR0].type != GX_RGBA8 || colorOffset + 4 > vtxSize)
    return false;
  const auto& stage = st.tevStages[0];
  if (stage.channelId != GX_COLOR0A0 && stage.channelId != GX_ALPHA0 && stage.channelId != GX_COLOR0) return false;
  const auto& channel = st.colorChannelConfig[GX_ALPHA0];
  if (channel.lightingEnabled || channel.matSrc != GX_SRC_VTX || stage.tevSwapRas >= MaxTevSwap) return false;
  const auto& swap = st.tevSwapTable[stage.tevSwapRas];
  if (swap.alpha != GX_CH_ALPHA || swap.red == GX_CH_ALPHA || swap.green == GX_CH_ALPHA || swap.blue == GX_CH_ALPHA)
    return false;
  const auto& rgb = stage.colorPass;
  if (rgb.a == GX_CC_RASA || rgb.b == GX_CC_RASA || rgb.c == GX_CC_RASA || rgb.d == GX_CC_RASA) return false;
  const auto& a = stage.alphaPass;
  const bool direct = a.a == GX_CA_ZERO && a.b == GX_CA_ZERO && a.d == GX_CA_RASA;
  const bool product = a.a == GX_CA_ZERO && a.d == GX_CA_ZERO &&
      ((a.b == GX_CA_TEXA && a.c == GX_CA_RASA) || (a.b == GX_CA_RASA && a.c == GX_CA_TEXA));
  if ((!direct && !product) || stage.alphaOp.op != GX_TEV_ADD || stage.alphaOp.bias != GX_TB_ZERO ||
      stage.alphaOp.scale != GX_CS_SCALE_1 || stage.alphaOp.outReg != GX_TEVPREV) return false;
  // A positive cutout threshold would turn a fade back into a delayed pop.
  const auto passesZero = [](GXCompare comp, uint32_t ref) {
    return comp == GX_ALWAYS || ((comp == GX_GREATER || comp == GX_GEQUAL) && ref == 0);
  };
  if (st.alphaCompare.op != GX_AOP_AND || !passesZero(st.alphaCompare.comp0, st.alphaCompare.ref0) ||
      !passesZero(st.alphaCompare.comp1, st.alphaCompare.ref1)) return false;
  out.assign(data, data + size_t(vtxCount) * vtxSize);
  for (uint32_t v = 0; v < vtxCount; ++v) {
    const size_t offset = size_t(v) * vtxSize + colorOffset + 3;
    out[offset] = uint8_t(std::lround(data[offset] * g_alpha));
  }
  ++g_statSpawnFade;
  return true;
}

// vertices of a CPU-animated piece, blended into `out` (returns false when the draw is not one or has no match)
inline bool object_vertices(uint32_t fmt, uint32_t prim, uint32_t vtxCount, uint32_t vtxSize, const uint8_t* data,
                            size_t n, std::vector<uint8_t>& out) {
  const auto& st = g_gxState;
  // depth-tested screen-space sprites (particles and effects the game projects itself, with its screen matrix):
  // their positions are screen coordinates projected with each tick's own camera, so blending them between ticks
  // also keeps them on the blended world. Overlay UI (depth off / always) is left out: identical glyphs and list
  // items close together would match the wrong neighbour.
  const bool screen = g_screenUi && st.projType == GX_PERSPECTIVE && st.depthCompare && st.depthFunc != GX_ALWAYS &&
                      st.logicalViewport.width >= 600.f && st.logicalViewport.height >= 440.f;
  if(screen&&st.vtxDesc[GX_VA_NRM]!=GX_NONE)return false; // flat skinned surfaces are not particles
  if (!objects_enabled() || (!g_record && !g_blend) || !(world_pass() || screen) || vtxCount == 0) return false;
  const auto& vf = st.vtxFmts[fmt];
  if (st.vtxDesc[GX_VA_POS] != GX_DIRECT || vf.attrs[GX_VA_POS].type != GX_F32 || vf.attrs[GX_VA_POS].cnt != GX_POS_XYZ)
    return false;
  for (int a = GX_VA_PNMTXIDX; a <= GX_VA_TEX7MTXIDX; a++) if (st.vtxDesc[a] != GX_NONE) return false;
  uint32_t skip = 12;   // position, then a direct float normal if there is one
  if (st.vtxDesc[GX_VA_NRM] != GX_NONE) {
    if (st.vtxDesc[GX_VA_NRM] != GX_DIRECT || vf.attrs[GX_VA_NRM].type != GX_F32 || vf.attrs[GX_VA_NRM].cnt != GX_NRM_XYZ)
      return false;
    skip += 12;
  }
  if (vtxSize < skip || (size_t)vtxCount * vtxSize > n) return false;
  const float* m = f(st.pnMtx[st.currentPnMtx < MaxPnMtx ? st.currentPnMtx : 0].pos);
  if (!screen)
    for (int i = 0; i < 12; i++) if (std::fabs(m[i] - ((i == 0 || i == 5 || i == 10) ? 1.f : 0.f)) > 1e-5f) return false;
  if (const float r2 = match_range2(); r2 > 0.f && !screen) {   // beyond the matching range (view space): as drawn
    float sx = 0.f, sy = 0.f, sz = 0.f;
    for (uint32_t v = 0; v < vtxCount; v++) { sx += be_f32(data + v * vtxSize); sy += be_f32(data + v * vtxSize + 4); sz += be_f32(data + v * vtxSize + 8); }
    sx /= vtxCount; sy /= vtxCount; sz /= vtxCount;
    if (sx * sx + sy * sy + sz * sz > r2) return false;
  }
  uint64_t sig = screen ? 0x5C4EE45C4EE45C4Eull : 0xCBF29CE484222325ull;
  if (screen) for (int i = 0; i < 12; i++) { uint32_t b; std::memcpy(&b, &m[i], 4); sig = mix(sig, b); }
  // The render pass is part of the identity. The online lobby chair's glow is 50 strips drawn twice: with depth writes,
  // then the same strips about 0.27 units larger without them. With one identity a moving chair paired strips with
  // the other pass's copies, so blended strips of the depth-writing pass jumped between the shells (chair_flicker).
  sig = mix(sig, uint64_t(st.depthCompare) | uint64_t(st.depthUpdate) << 1 | uint64_t(st.depthFunc) << 2 |
                     uint64_t(st.blendMode) << 6 | uint64_t(st.blendFacSrc) << 9 | uint64_t(st.blendFacDst) << 13);
  uint64_t loose = mix(sig, 0x1005E); loose = mix(loose, prim); loose = mix(loose, vtxCount); loose = mix(loose, fmt);
  sig = mix(sig, st.bpRegCache[0x94]); sig = mix(sig, prim); sig = mix(sig, vtxCount); sig = mix(sig, fmt);
  // vertex colours are not part of the identity (particles fade and tint over their lifetime): skip their bytes
  uint32_t colorEnd = skip;
  for (int a = GX_VA_CLR0; a <= GX_VA_CLR1; a++) {
    if (st.vtxDesc[a] == GX_NONE) continue;
    if (st.vtxDesc[a] != GX_DIRECT) { colorEnd = skip; break; }   // indexed colours: keep the bytes as they are
    static constexpr uint32_t sizes[] = {2, 3, 4, 2, 3, 4};      // RGB565, RGB8, RGBX8, RGBA4, RGBA6, RGBA8
    const uint32_t t = vf.attrs[a].type;
    colorEnd += t < 6 ? sizes[t] : 4;
  }
  if (colorEnd > vtxSize) colorEnd = skip;
  for (uint32_t v = 0; v < vtxCount; v++)
    for (uint32_t b = colorEnd; b < vtxSize; b++) sig = (sig ^ data[v * vtxSize + b]) * 0x100000001B3ull;
  Piece cur;
  cur.pos.resize(vtxCount * 3);
  for (uint32_t v = 0; v < vtxCount; v++)
    for (int c = 0; c < 3; c++) cur.pos[v * 3 + c] = be_f32(data + v * vtxSize + c * 4);
  for (uint32_t v = 0; v < vtxCount; v++) { cur.cx += cur.pos[v * 3]; cur.cy += cur.pos[v * 3 + 1]; cur.cz += cur.pos[v * 3 + 2]; }
  cur.cx /= vtxCount; cur.cy /= vtxCount; cur.cz /= vtxCount;
  if (g_record) {
    auto& list = g_objCur[sig];
    list.push_back(cur);
    g_looseCur[loose].push_back({sig, uint32_t(list.size() - 1)});
    if (!screen) g_anyPassCur[mix(mix(mix(0xA11CEull, prim), vtxCount), fmt)].push_back({sig, uint32_t(list.size() - 1)});
  }
  if (!g_blend || (!screen && !g_camValid)) return false;
  {   // PSO_INTERP_CHAR_TRACE (test aid): pieces drawn here that the scan did not find
    static const bool tr = std::getenv("PSO_INTERP_CHAR_TRACE") != nullptr;
    static uint32_t pres = 0, seen = 0, missed = 0, lines = 0;
    if (tr && !screen) {
      if (pres != g_presentId) {
        if (pres && lines < 3000 && (seen + missed)) { lines++; std::fprintf(stdout, "  [interp-char] present %u: drawn pieces the scan found %u, missed %u\n", pres, seen, missed); }
        pres = g_presentId; seen = missed = 0;
      }
      const bool hit = g_prescanAll.count(piece_bytes_hash(data, size_t(vtxCount) * vtxSize)) != 0;
      (hit ? seen : missed)++;
      if (!hit && lines < 3000 && missed <= 3) std::fprintf(stdout, "  [interp-char] missed piece: %u vertices of %u bytes, fmt %u prim %02x at (%.1f %.1f %.1f)\n",
                                                    vtxCount, vtxSize, fmt, prim, cur.cx, cur.cy, cur.cz);
    }
  }
  // a character that blinks this tick: all its pieces at this tick's pose (g_nativePieces)
  if (!screen && !g_nativePieces.empty() && g_nativePieces.count(piece_bytes_hash(data, size_t(vtxCount) * vtxSize))) {
    ++g_statNativeChar;
    return false;
  }
  const auto it = g_objPrev.find(sig);
  Mat3x4<float> dinv;
  if (screen) {   // screen coordinates: no camera transform
    float* o = reinterpret_cast<float*>(&dinv);
    for (int k = 0; k < 12; k++) o[k] = (k == 0 || k == 5 || k == 10) ? 1.f : 0.f;
  }
  if (!screen && !inverse(g_d, dinv)) { ++(screen ? g_statSpriteMiss : g_statObjMiss); return false; }
  const float* di = f(dinv);
  const auto moved = [&](float x, float y, float z, int r) { return di[r * 4] * x + di[r * 4 + 1] * y + di[r * 4 + 2] * z + di[r * 4 + 3]; };
  // Where the piece was one tick ago: moved with the world camera (D^-1, anything standing in the world) or left where
  // it was in view space (anything that moves with the camera: the chair the player rides in the lobby, while the
  // camera turns around it, is about 1 unit off its D^-1 position at 35 units). The closer one counts. The blend below
  // is right for either kind: lerp(D^-1 * prev, cur, alpha) drawn under C = lerp(D, I, alpha).
  const auto dist = [&](const Piece& p) {
    const float dx = moved(p.cx, p.cy, p.cz, 0) - cur.cx, dy = moved(p.cx, p.cy, p.cz, 1) - cur.cy,
                dz = moved(p.cx, p.cy, p.cz, 2) - cur.cz;
    const float ex = p.cx - cur.cx, ey = p.cy - cur.cy, ez = p.cz - cur.cz;
    return std::fmin(dx * dx + dy * dy + dz * dz, ex * ex + ey * ey + ez * ez);
  };
  // A dense effect (the final boss's distortion grid: ~8500 tiles sharing one loose identity) is per-tick noise:
  // blending it between ticks made the tiles shake, and the loose scans below were quadratic over it (frame rate
  // dropped to a crawl). Such pieces are drawn native, stepping with the game's ticks like the original.
  constexpr size_t kDenseLoose = 1024;
  const auto looseList = g_loosePrev.find(loose);
  if (looseList != g_loosePrev.end() && looseList->second.size() > kDenseLoose) return false;
  // Vertex by vertex (2026-11-26, recording faceflicker): pieces with the same identity - the strips of a hair mesh,
  // mirrored left and right with the same texture coordinates - can have centres a few units apart. Chosen by centre
  // alone, a strip took its twin's partner while the head turned, and the blend drew strands halfway between the two,
  // across the face, for one tick. The partner is the candidate whose vertices lie closest (mean squared distance,
  // moved like the centre); a pair whose shapes disagree (the vertices' offsets from the centre differ by more than
  // a third of the piece's size) is no partner at all.
  static const bool shapeOff = std::getenv("PSO_INTERP_SHAPE") && std::getenv("PSO_INTERP_SHAPE")[0] == '0';   // test switch
  static const bool shapeTrace = std::getenv("PSO_INTERP_SHAPE_TRACE") != nullptr;                         // test aid
  const auto vertexCost = [&](const Piece& p, float* shapeErr, float* size) {
    const float dx = moved(p.cx, p.cy, p.cz, 0) - cur.cx, dy = moved(p.cx, p.cy, p.cz, 1) - cur.cy,
                dz = moved(p.cx, p.cy, p.cz, 2) - cur.cz;
    const bool view = (p.cx - cur.cx) * (p.cx - cur.cx) + (p.cy - cur.cy) * (p.cy - cur.cy) + (p.cz - cur.cz) * (p.cz - cur.cz) <
                      dx * dx + dy * dy + dz * dz;   // the closer reading of where it was, as dist()
    double sum = 0, shape = 0, ext = 0;
    RigidFit fit;
    const size_t count = std::min(p.pos.size(), cur.pos.size()) / 3;
    for (size_t v = 0; v < count; v++) {
      const float* q = &p.pos[v * 3];
      const float* c = &cur.pos[v * 3];
      float from[3], centre[3];
      for (int r = 0; r < 3; r++) {
        from[r] = view ? q[r] : moved(q[0], q[1], q[2], r);
        const float pc[3] = {p.cx, p.cy, p.cz};
        centre[r] = view ? pc[r] : moved(p.cx, p.cy, p.cz, r);
      }
      const float cc[3] = {cur.cx, cur.cy, cur.cz};
      double co[3], po[3];
      for (int r = 0; r < 3; r++) {
        const double d = c[r] - from[r];
        co[r] = double(c[r]) - cc[r];
        po[r] = double(from[r]) - centre[r];
        const double s = co[r] - po[r];
        sum += d * d; shape += s * s; ext += co[r] * co[r];
      }
      fit.add(co, po);
    }
    const double nv = count ? double(count) : 1.0;
    *size = float(std::sqrt(ext / nv));
    *shapeErr = rotation_tolerant_shape(float(std::sqrt(shape / nv)), *size, fit, count);
    return float(sum / nv);
  };
  Piece* best = nullptr;
  float bestD = screen ? 48.f * 48.f : 8.f * 8.f;
  if (it != g_objPrev.end()) {
    if (screen || shapeOff) {
      for (auto& p : it->second) {
        if (p.usedIn == g_presentId) continue;
        const float d = dist(p);
        if (d < bestD) { bestD = d; best = &p; }
      }
    } else {
      float bestCost = 1e30f, bestShape = 0.f, bestSize = 0.f, centreBest = 1e30f;
      Piece* byCentre = nullptr;
      uint32_t candidates = 0, taken = 0;
      for (auto& p : it->second) {
        if (p.pos.size() != cur.pos.size()) continue;
        const float d = dist(p);
        if (d >= bestD) continue;
        if (p.usedIn == g_presentId) { taken++; continue; }   // taken by another piece within reach
        candidates++;
        if (d < centreBest) { centreBest = d; byCentre = &p; }
        float shape = 0.f, size = 0.f;
        const float cost = vertexCost(p, &shape, &size);
        if (cost < bestCost) { bestCost = cost; best = &p; bestShape = shape; bestSize = size; }
      }
      if (best && bestShape > bestSize / 3.f + 0.3f && !unique_exact_partner(true, candidates, taken)) {
        if (shapeTrace) std::fprintf(stdout, "  [interp-shape] present %u piece %u vertices at (%.1f %.1f %.1f): no partner (shape off by %.2f, size %.2f)\n",
                                     g_presentId, unsigned(cur.pos.size() / 3), cur.cx, cur.cy, cur.cz, bestShape, bestSize);
        ++g_statObjMiss;
        return false;   // drawn as it is this tick
      }
      if (shapeTrace && best && best != byCentre)
        std::fprintf(stdout, "  [interp-shape] present %u piece %u vertices at (%.1f %.1f %.1f): partner by vertices, not the nearest centre\n",
                     g_presentId, unsigned(cur.pos.size() / 3), cur.cx, cur.cy, cur.cz);
    }
  }
  if (!best && loose_enabled()) {
    // same piece with another sprite-sheet frame or texture: half the radius, positions only (UVs stay current)
    const auto lt = looseList;
    if (lt != g_loosePrev.end()) {
      bestD = screen ? 24.f * 24.f : 4.f * 4.f;
      // Vertex by vertex here too (2026-11-26, recording faceflicker): a character's blink changes the face pieces'
      // texture coordinates, so they have no exact partner and come here. By centre alone a face piece paired with
      // another piece of the same size close by; blended toward it, the face moved apart for one tick (eye shifted,
      // hair seen through the gaps). The partner is the candidate with the closest vertices, and a pair whose shapes
      // disagree is drawn as it is. PSO_INTERP_LOOSE_SHAPE=0: centre only (old); PSO_INTERP_SHAPE_TRACE=1: decisions.
      static const bool looseShapeOff = std::getenv("PSO_INTERP_LOOSE_SHAPE") && std::getenv("PSO_INTERP_LOOSE_SHAPE")[0] == '0';
      const bool byShape = !screen && !looseShapeOff;
      float bestCost = 1e30f, bestShape = 0.f, bestSize = 0.f;
      Piece* byCentre = nullptr;
      float centreBest = bestD;
      for (const auto& r : lt->second) {
        const auto pt = g_objPrev.find(r.sig);
        if (pt == g_objPrev.end() || r.index >= pt->second.size()) continue;
        Piece& p = pt->second[r.index];
        if (p.usedIn == g_presentId) continue;
        const float d = dist(p);
        if (!byShape) {
          if (d < bestD) { bestD = d; best = &p; }
          continue;
        }
        if (d >= bestD || p.pos.size() != cur.pos.size()) continue;
        if (d < centreBest) { centreBest = d; byCentre = &p; }
        float shape = 0.f, size = 0.f;
        const float cost = vertexCost(p, &shape, &size);
        if (cost < bestCost) { bestCost = cost; best = &p; bestShape = shape; bestSize = size; }
      }
      static const bool looseRejectOff = std::getenv("PSO_INTERP_LOOSE_REJECT") && std::getenv("PSO_INTERP_LOOSE_REJECT")[0] == '0';   // test switch
      if (byShape && best && !looseRejectOff && bestShape > bestSize / 3.f + 0.3f) {
        // No piece of last tick has this shape (an eyelid closing): drawn as it is now. Carrying it along with a
        // partner's motion was tried twice (nearest centre; median vertex offset) and both brought streaks back.
        if (shapeTrace) std::fprintf(stdout, "  [interp-shape] present %u loose piece %u vertices at (%.1f %.1f %.1f): no partner (shape off by %.2f, size %.2f)\n",
                                     g_presentId, unsigned(cur.pos.size() / 3), cur.cx, cur.cy, cur.cz, bestShape, bestSize);
        best = nullptr;
        g_lastLooseReject = true;
        {
          static const bool tr = std::getenv("PSO_INTERP_CHAR_TRACE") != nullptr;
          static unsigned shown = 0;
          if (tr && shown < 400) {
            ++shown;
            const auto w = g_prescanWhy.find(piece_bytes_hash(data, size_t(vtxCount) * vtxSize));
            size_t exactN = 0, exactUsed = 0; float exactD = 1e30f;
            if (it != g_objPrev.end())
              for (const auto& q : it->second) { ++exactN; if (q.usedIn == g_presentId) ++exactUsed; exactD = std::min(exactD, dist(q)); }
            std::fprintf(stdout, "  [interp-char] present %u: draw rejects a %u-vertex piece at (%.1f %.1f %.1f) (shape %.2f size %.2f); scan said %d; exact list %zu (%zu used, nearest %.2f) depth %d/%d/%d blend %d tex %08x\n",
                         g_presentId, vtxCount, cur.cx, cur.cy, cur.cz, bestShape, bestSize, w == g_prescanWhy.end() ? -1 : w->second,
                         exactN, exactUsed, std::sqrt(exactD), int(st.depthCompare), int(st.depthUpdate), int(st.depthFunc), int(st.blendMode), unsigned(st.bpRegCache[0x94]));
          }
        }
      } else if (byShape && shapeTrace && best && best != byCentre) {
        std::fprintf(stdout, "  [interp-shape] present %u loose piece %u vertices at (%.1f %.1f %.1f): partner by vertices, not the nearest centre\n",
                     g_presentId, unsigned(cur.pos.size() / 3), cur.cx, cur.cy, cur.cz);
      }
      if (best) ++g_statLooseBlend;
    }
  }
  // Any render pass (2026-11-26, recording faceflicker - the real cause): during a blink the game draws a
  // character's eye pieces with another blend mode. The render pass is part of both identities above, so the
  // piece's own record of the last tick (same place, same shape) was never a candidate; a different piece of the same
  // size was, its shape was rejected, and the piece was drawn at this tick's pose among the blended face (streaks
  // through the face, then a dark mark at the eye). Last: any unused piece of the same size within 4 units whose
  // vertices fit (closest vertices, the same shape check). Tried and left OFF (PSO_INTERP_ANY_PASS=1): it paired
  // wrong pieces as well; the per-character fallback (aurora_pso_interp_prescan) handles the blink instead.
  static const bool anyPassOff = !(std::getenv("PSO_INTERP_ANY_PASS") && std::getenv("PSO_INTERP_ANY_PASS")[0] == '1');   // test switch, off: it paired wrong pieces (hair over an eye)
  if (!best && !screen && !anyPassOff && loose_enabled()) {
    const auto at = g_anyPassPrev.find(mix(mix(mix(0xA11CEull, prim), vtxCount), fmt));
    if (at != g_anyPassPrev.end() && at->second.size() <= kDenseLoose) {
      Piece* cand = nullptr;
      float candCost = 1e30f, candShape = 0.f, candSize = 0.f;
      for (const auto& r : at->second) {
        const auto pt = g_objPrev.find(r.sig);
        if (pt == g_objPrev.end() || r.index >= pt->second.size()) continue;
        Piece& p = pt->second[r.index];
        if (p.usedIn == g_presentId || p.pos.size() != cur.pos.size() || dist(p) >= 4.f * 4.f) continue;
        float shape = 0.f, size = 0.f;
        const float cost = vertexCost(p, &shape, &size);
        if (cost < candCost) { candCost = cost; cand = &p; candShape = shape; candSize = size; }
      }
      if (cand && candShape <= candSize / 3.f + 0.3f) {
        best = cand;
        g_lastLooseReject = false;
        ++g_statAnyPass;
        if (shapeTrace) std::fprintf(stdout, "  [interp-shape] present %u piece %u vertices at (%.1f %.1f %.1f): partner drawn in another render pass\n",
                                     g_presentId, unsigned(cur.pos.size() / 3), cur.cx, cur.cy, cur.cz);
      }
    }
  }
  {   // PSO_INTERP_ORDER_TRACE=1 (test aid): the CPU-animated world pieces of a present in draw order, printed for
      // presents where a loose piece's shape matched nothing (blink)
    static const bool orderTrace = std::getenv("PSO_INTERP_ORDER_TRACE") != nullptr;
    if (orderTrace && !screen) {
      static std::vector<std::string> lines;
      static uint32_t linesPresent = 0;
      static bool flagged = false;
      static unsigned printed = 0;
      if (linesPresent != g_presentId) {
        if (flagged && printed < 400) { ++printed; for (const auto& l : lines) std::fputs(l.c_str(), stdout); std::fflush(stdout); }
        lines.clear(); flagged = false; linesPresent = g_presentId;
      }
      if (g_lastLooseReject) flagged = true;
      char buf[200];
      std::snprintf(buf, sizeof buf, "  [interp-order] present %u #%zu piece %u vertices at (%.2f %.2f %.2f): %s\n", g_presentId,
                    lines.size(), unsigned(cur.pos.size() / 3), cur.cx, cur.cy, cur.cz,
                    best ? "blended" : g_lastLooseReject ? "SHAPE CHANGED, as it is" : "no partner, as it is");
      lines.emplace_back(buf);
    }
    g_lastLooseReject = false;
  }
  if (!best) {
    ++(it == g_objPrev.end() ? g_statMissNoSig : g_statMissFar);
    ++(screen ? g_statSpriteMiss : g_statObjMiss);
    // An unused partner outside the match radius may be a fast-moving particle,
    // not a new one. Leave it exact rather than restarting its fade every tick.
    // Consult the broad identity even when loose position matching is disabled.
    const auto history = looseList;
    if (history != g_loosePrev.end()) {
      for (const auto& ref : history->second) {
        const auto previous = g_objPrev.find(ref.sig);
        if (previous != g_objPrev.end() && ref.index < previous->second.size() &&
            previous->second[ref.index].usedIn != g_presentId) return false;
      }
    }
    return spawn_vertices(fmt, prim, vtxCount, vtxSize, skip, data, out);
  }
  best->usedIn = g_presentId;
  ++(screen ? g_statSpriteBlend : g_statObjBlend);
  if (!screen) {   // stats: matched where it was in view space (it moves with the camera), clearly closer than D^-1
    const float ex = best->cx - cur.cx, ey = best->cy - cur.cy, ez = best->cz - cur.cz;
    const float dx = moved(best->cx, best->cy, best->cz, 0) - cur.cx, dy = moved(best->cx, best->cy, best->cz, 1) - cur.cy,
                dz = moved(best->cx, best->cy, best->cz, 2) - cur.cz;
    if (std::sqrt(ex * ex + ey * ey + ez * ez) + .05f < std::sqrt(dx * dx + dy * dy + dz * dz)) ++g_statObjViewSpace;
  }
  out.assign(data, data + (size_t)vtxCount * vtxSize);
  for (uint32_t v = 0; v < vtxCount; v++) {
    const float* pp = &best->pos[v * 3];
    for (int c = 0; c < 3; c++) {
      const float from = moved(pp[0], pp[1], pp[2], c);
      put_be_f32(out.data() + v * vtxSize + c * 4, from + (cur.pos[v * 3 + c] - from) * g_alpha);
    }
  }
  return true;
}

// ---- texture animation ----
// A matched world draw's texture matrices are blended between ticks: scrolling offsets along the shortest path (a
// wrap from 0.9 to 0.1 keeps scrolling forward), rotation/scale linearly. A step of more than a quarter texture after
// unwrapping, or a large rotation/scale change, is a frame change (sprite sheets) and snaps.
inline uint64_t g_statTexBlend = 0;
// A flipbook (2026-11-26, recording faceflicker): a character's blink steps the face's texture offset to another
// frame of its texture sheet and holds it - a step small enough to pass for scrolling. Blended, the in-between present
// showed the face halfway between two frames (hair from the sheet across the face, the eye moved) for one tick. A
// scroll moves every tick; a step after a tick that did not move is a frame change and snaps.
// Not the cause of that bug after all (the loose matching in object_vertices was), so OFF by default:
// PSO_INTERP_TEX_FLIP=1: on; PSO_INTERP_TEX_FLIP_TRACE=1: each snapped step.
inline void texture_matrices(std::array<Mat3x4<float>, MaxTexMtx>& out) {
  if (!blending_draw() || !world_pass() || !objects_enabled()) return;
  if (!g_match) return;
  {
    bool moved = false;
    for (int i = 0; i < MaxTexMtx; i++) moved = moved || !(g_match->tex[i] == out[i]);
    if (g_record)
      if (const auto r = g_cur.find(g_key); r != g_cur.end()) r->second.texMoved = moved ? 1 : 0;
    static const bool flipOff = !(std::getenv("PSO_INTERP_TEX_FLIP") && std::getenv("PSO_INTERP_TEX_FLIP")[0] == '1');
    if (moved && g_match->texMoved == 0 && !flipOff) {
      static const bool trace = std::getenv("PSO_INTERP_TEX_FLIP_TRACE") != nullptr;
      if (trace) {
        int which = -1;
        for (int i = 0; i < MaxTexMtx && which < 0; i++) if (!(g_match->tex[i] == out[i])) which = i;
        const float* p = f(g_match->tex[which]);
        const float* c = reinterpret_cast<const float*>(&out[which]);
        std::fprintf(stdout, "  [interp-flip] present %u tex matrix %d offset (%.3f %.3f) -> (%.3f %.3f): frame change, not blended\n",
                     g_presentId, which, p[3], p[7], c[3], c[7]);
      }
      return;
    }
  }
  for (int i = 0; i < MaxTexMtx; i++) {
    const Mat3x4<float>& prev = g_match->tex[i];
    Mat3x4<float>& cur = out[i];
    if (prev == cur) continue;
    const float* p = f(prev);
    float* c = reinterpret_cast<float*>(&cur);
    bool ok = true;
    float res[12];
    for (int k = 0; k < 12 && ok; k++) {
      if (k % 4 == 3) {   // offsets: shortest path across a wrap
        float d = c[k] - p[k];
        d -= std::round(d);
        ok = std::fabs(d) <= 0.25f;
        res[k] = c[k] - d * (1.f - g_alpha);
      } else {
        ok = std::fabs(c[k] - p[k]) <= 0.25f * (1.f + std::fabs(c[k]));
        res[k] = p[k] + (c[k] - p[k]) * g_alpha;
      }
    }
    if (!ok) continue;
    std::memcpy(c, res, sizeof res);
    ++g_statTexBlend;
  }
}

// ---- lights ----
// Lights are uploaded in view space. A world draw shown under the blended camera gets its lights moved the same way:
// positions by C, directions by C's rotation. Colours are blended from the previous tick's lights (pulses, flashes)
// when the light kept its kind (attenuation); view-space positions change with the camera, so they are not compared.
inline void lights(decltype(GXState::lights)& out) {
  if (!blending_draw() || !world_pass() || !g_camValid) return;
  const float* c = f(g_cam);
  const bool blendColor = g_lightsPrevValid && g_lightsCurValid;
  for (size_t i = 0; i < out.size(); i++) {
    auto& l = out[i];
    float* pos = reinterpret_cast<float*>(&l.pos);
    float* dir = reinterpret_cast<float*>(&l.dir);
    const float px = pos[0], py = pos[1], pz = pos[2], dx = dir[0], dy = dir[1], dz = dir[2];
    for (int r = 0; r < 3; r++) {
      pos[r] = c[r * 4] * px + c[r * 4 + 1] * py + c[r * 4 + 2] * pz + c[r * 4 + 3];
      dir[r] = c[r * 4] * dx + c[r * 4 + 1] * dy + c[r * 4 + 2] * dz;
    }
    if (blendColor) {
      const auto& p = g_lightsPrev[i];
      const auto& w = g_lightsCur[i];
      if (p.cosAtt == w.cosAtt && p.distAtt == w.distAtt && w.color == g_gxState.lights[i].color) {   // same kind of light
        float* col = reinterpret_cast<float*>(&l.color);
        const float* pc = reinterpret_cast<const float*>(&p.color);
        for (int k = 0; k < 4; k++) col[k] = pc[k] + (col[k] - pc[k]) * g_alpha;
      }
    }
  }
}

}  // namespace aurora::gx::pso_interp
