#include "command_processor.hpp"
#include "../gfx/pso_snapshot.hpp"
#include "../gfx/pso_post_aa.hpp"
#include "pso_interp.hpp"
#include "pso_ui_interp.hpp"
#include "pso_interp_profile.hpp"
#include "pso_measure_cache.hpp"
#include "pso_ui_texture_identity.hpp"
#include "pso_light_debug.hpp"
#include "pso_probes.hpp"
#include "../gfx/texture_convert.hpp"
#include <array>
#include <bit>
#include <cmath>
#include <string>
#include <unordered_map>
#include <mutex>
#include <atomic>
#include <unordered_set>

#include "../gfx/depth_peek.hpp"
#include "../gfx/recording.hpp"
#include "../internal.hpp"
#include "dolphin/gd/GDGeometry.h"
#include "dolphin/gx/GXAurora.h"
#include "dolphin/gx/GXTexture.h"
#include "gx.hpp"
#include "pso_shadow.hpp"
#include "pso_shadow_capture.hpp"
#include "pso_caster_map.hpp"
#include "../gfx/pipeline_cache.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "pipeline.hpp"
#include "regs.hpp"
#include "shader_info.hpp"
#include "texture.hpp"

#include <tracy/Tracy.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace aurora::gx::fifo {
namespace {
constexpr Module Log{"aurora::gx::fifo"};

u16 prepare_idx_buffer(ByteBuffer& buf, GXPrimitive prim, u16 vtxStart, u16 vtxCount) noexcept {
  u16 numIndices = 0;
  if (prim == GX_QUADS) {
    buf.reserve_extra((vtxCount / 4) * 6 * sizeof(u16));

    for (u16 v = 0; v < vtxCount; v += 4) {
      u16 idx0 = vtxStart + v;
      u16 idx1 = vtxStart + v + 1;
      u16 idx2 = vtxStart + v + 2;
      u16 idx3 = vtxStart + v + 3;

      buf.append(idx0);
      buf.append(idx1);
      buf.append(idx2);
      numIndices += 3;

      buf.append(idx2);
      buf.append(idx3);
      buf.append(idx0);
      numIndices += 3;
    }
  } else if (prim == GX_TRIANGLES) {
    buf.reserve_extra(vtxCount * sizeof(u16));
    for (u16 v = 0; v < vtxCount; ++v) {
      const u16 idx = vtxStart + v;
      buf.append(idx);
      ++numIndices;
    }
  } else if (prim == GX_TRIANGLEFAN) {
    buf.reserve_extra(((u32(vtxCount) - 3) * 3 + 3) * sizeof(u16));
    for (u16 v = 0; v < vtxCount; ++v) {
      const u16 idx = vtxStart + v;
      if (v < 3) {
        buf.append(idx);
        ++numIndices;
        continue;
      }
      buf.append(std::array{vtxStart, static_cast<u16>(idx - 1), idx});
      numIndices += 3;
    }
  } else if (prim == GX_TRIANGLESTRIP) {
    buf.reserve_extra(((static_cast<u32>(vtxCount) - 3) * 3 + 3) * sizeof(u16));
    for (u16 v = 0; v < vtxCount; ++v) {
      const u16 idx = vtxStart + v;
      if (v < 3) {
        buf.append(idx);
        ++numIndices;
        continue;
      }
      if ((v & 1) == 0) {
        buf.append(std::array{static_cast<u16>(idx - 2), static_cast<u16>(idx - 1), idx});
      } else {
        buf.append(std::array{static_cast<u16>(idx - 1), static_cast<u16>(idx - 2), idx});
      }
      numIndices += 3;
    }
  } else if (prim == GX_LINES || prim == GX_LINESTRIP || prim == GX_POINTS) {
    buf.reserve_extra(6 * sizeof(u16));
    buf.append<u16>(0);
    buf.append<u16>(1);
    buf.append<u16>(3);
    buf.append<u16>(3);
    buf.append<u16>(2);
    buf.append<u16>(0);
    numIndices = 6;
  } else
    UNLIKELY FATAL("unsupported primitive type {}", static_cast<u32>(prim));
  return numIndices;
}

// GX FIFO opcodes - use CP_ prefix to avoid clashing with GXCommandList.h macros
constexpr u8 CP_CMD_NOP = GX_NOP;
constexpr u8 CP_CMD_LOAD_CP_REG = GX_LOAD_CP_REG;
constexpr u8 CP_CMD_LOAD_XF_REG = GX_LOAD_XF_REG;
constexpr u8 CP_CMD_LOAD_INDX_A = GX_LOAD_INDX_A;
constexpr u8 CP_CMD_LOAD_INDX_B = GX_LOAD_INDX_B;
constexpr u8 CP_CMD_LOAD_INDX_C = GX_LOAD_INDX_C;
constexpr u8 CP_CMD_LOAD_INDX_D = GX_LOAD_INDX_D;
constexpr u8 CP_CMD_CALL_DL = GX_CMD_CALL_DL;
constexpr u8 CP_CMD_INVAL_VTX = GX_CMD_INVL_VC;
constexpr u8 CP_CMD_LOAD_BP_REG = GX_LOAD_BP_REG & GX_OPCODE_MASK;

// Primitive type mask
constexpr u8 CP_OPCODE_MASK = GX_OPCODE_MASK;
constexpr u8 CP_VAT_MASK = GX_VAT_MASK;

struct FogRangeLutKey {
  std::array<u16, 10> rangeK;
  f32 rangeCenter;
  f32 renderWidth;
  u32 targetWidth;

  bool operator==(const FogRangeLutKey&) const = default;
};

struct FogRangeLutEntry {
  FogRangeLutKey key;
  std::vector<f32> factors;
};

constexpr size_t MaxFogRangeLuts = 32;
std::vector<FogRangeLutEntry> sFogRangeLuts;

struct DrawCache {
  uint64_t targetLayoutKey = 0;
  PipelineConfig config{};
  ShaderInfo shaderInfo{};
  gfx::PipelineRef pipelineRef{};
  GXBindGroups bindGroups{};
  uint64_t bindGeneration = 0;
  GXVtxFmt fmt = GX_MAX_VTXFMT;
  u8 lineMode = 0;
  bool hasPipeline = false;
  gfx::Range uniformRange{};
  gfx::Range fogRange{};
  FogRangeLutKey fogRangeKey{};
  bool hasFogRange = false;
  GXVtxFmt lastDrawFmt = GX_MAX_VTXFMT;
  u8 debugView = 0;   // PSO recomp: the debug view this pipeline was built for (pso_light_debug.hpp)
  bool perPixel = false;   // PSO recomp: built with per-pixel lighting (ShaderConfig::psoPerPixel)
};
DrawCache sDrawCache;

FogRangeLutKey fog_range_lut_key() noexcept {
  const auto& state = g_gxState.fog;
  const f32 logicalWidth = std::max(g_gxState.logicalViewport.width, 1.f);
  const f32 renderWidth = std::max(g_gxState.renderViewport.width, 1.f);
  return {
      .rangeK = state.rangeK,
      .rangeCenter = ((static_cast<f32>(state.rangeCenter) - g_gxState.logicalViewport.left) / logicalWidth) * 2.f -
                     1.f + (g_gxState.renderViewport.left / renderWidth) * 2.f,
      .renderWidth = renderWidth,
      .targetWidth = gfx::get_render_target_size().x,
  };
}

std::vector<f32> build_fog_range_lut(const FogRangeLutKey& key) {
  std::array<f32, 10> rangeK;
  for (u32 i = 0; i < rangeK.size(); ++i) {
    const u32 source = (i & ~1u) | (1u - (i & 1u));
    rangeK[i] = static_cast<f32>(key.rangeK[source]) / 64.f;
  }

  std::vector<f32> lut(key.targetWidth);
  for (u32 x = 0; x < key.targetWidth; ++x) {
    const f32 screenX = ((static_cast<f32>(x) + 0.5f) / key.renderWidth) * 2.f - 1.f;
    const f32 offset = screenX - key.rangeCenter;
    const f32 rangeIndex = std::clamp(9.f - std::abs(offset) * 9.f, 0.f, 9.f);
    const u32 lower = static_cast<u32>(rangeIndex);
    const u32 upper = std::min(lower + 1, 9u);
    const f32 fraction = rangeIndex - static_cast<f32>(lower);
    const f32 k = std::max(rangeK[lower] * (1.f - fraction) + rangeK[upper] * fraction, 0.000001f);
    lut[x] = std::sqrt(offset * offset + k * k) / k;
  }
  return lut;
}

const std::vector<f32>& resolve_fog_range_lut(const FogRangeLutKey& key) {
  for (const auto& entry : sFogRangeLuts) {
    if (entry.key == key) {
      return entry.factors;
    }
  }
  if (sFogRangeLuts.size() == MaxFogRangeLuts) {
    sFogRangeLuts.erase(sFogRangeLuts.begin());
  }
  sFogRangeLuts.emplace_back(FogRangeLutEntry{key, build_fog_range_lut(key)});
  return sFogRangeLuts.back().factors;
}

gfx::Range push_fog_range_lut(const FogRangeLutKey& key) {
  const auto& lut = resolve_fog_range_lut(key);
  return gfx::push_storage(reinterpret_cast<const u8*>(lut.data()), lut.size() * sizeof(f32));
}

u8 line_mode_for_prim(GXPrimitive prim) noexcept {
  switch (prim) {
  case GX_LINES:
    return 1;
  case GX_LINESTRIP:
    return 2;
  case GX_POINTS:
    return 3;
  default:
    return 0;
  }
}
} // namespace

static void handle_draw(u8 cmd, ByteReader& reader) noexcept;
static void handle_aurora(ByteReader& reader) noexcept;

// PSO recomp patch (debug Inspect, pso_ep3_overlay_debug.md): while capture is on, every draw records its
// screen rectangle (positions run through the current position matrix, projection and viewport on the CPU),
// the textures its TEV stages sample and the top-level FIFO offset of its command, so the debug menu can
// say what is under the mouse. Off by default; costs nothing then.
struct PsoInspectDraw {
  u32 fifoOffset;     // top-level command offset (a display list: the CALL_DL command)
  u32 dlAddr;         // guest address of the display list holding the draw, 0 = directly in the FIFO
  float x0, y0, x1, y1;  // screen rectangle in the game's 640x480 units
  u32 tex[8];         // guest address of each sampled texture (0 = none)
  u16 texW[8], texH[8];
  u8 texFmt[8];
  u16 vtxCount;
  u8 ortho;          // 1 = orthographic projection, 2 = perspective but flat and facing the camera (all
                     // vertices at one view depth: how this game draws most of its 2D UI), 0 = 3D
  u8 numTex;
  u8 anchor;          // widescreen anchor applied to the draw (PsoAnchor*)
  u32 palOffset[8];   // C4 / C8: offset of the palette copy (256 x u16, as read at draw time) in sPsoPalettes, else ~0
  u8 palFmt[8];       // 0 IA8, 1 RGB565, 2 RGB5A3
  float scale;        // widescreen rule applied to the draw: size multiplier (1 = none), pivot (1 local), no clip, hidden
  u8 pivot, noclip, hidden;
  float offset;       // and its position offset, % of the window width
  float u0, v0, u1, v1;  // texcoord 0 box of the draw (its vertices' TEX0, before any texture matrix): which part
                         // of an atlas texture it shows
  u8 hasUv;           // 1 = u0..v1 valid (the draw has a TEX0 attribute)
  u8 interp;          // frame interpolation: 0 unknown (framerate not unlocked), 1 blended, 2 camera only, 3 not blended
  u8 _uvPad[2];
  const char* interpWhy;  // static text, nullptr with interp 0
  u32 sourceTex[8];    // actual image address for previews and resource lookup
  u32 resourceTex[8];  // stable native resource tokens for new Inspect picks
};
static bool sPsoInspect;
static std::vector<PsoInspectDraw> sPsoDraws;
static std::atomic<bool> sPsoAutomatic{true};
static std::atomic<bool> sPsoHasManualRules{false};
// Name-entry cursor: a small depth mask followed by an opaque screen quad.
// Keep ownership within this recorded present, including interpolated replays.
static std::vector<gx::ui_layout::Rect> sPsoTypingFields;
// Between the game's shadow markers 1 and 2: its shadow casters are being drawn into the shadow texture. With
// contact shadows on, those draws are dropped, so the texture stays empty and the game's own shadow disappears.
static bool sPsoShadowCapture;
static unsigned sPsoTraceDraws, sPsoTraceLit, sPsoTraceDepth;   // PSO_SCOPE_TRACE counters (perspective draws)
// depth-writing main-picture draws inside the current scenery scope: an empty scope (Unguis Lapis draws its stage as a
// stage component, wrapped in its own scenery markers by host.c) takes no depth snapshot
static unsigned sPsoScopeDepth;
static bool sPsoStageProp;   // inside a stage-component scenery scope (markers 7 / 8): no mesh capture
static u32 pso_ui_guest_word(u32 offset) noexcept;   // a big-endian word of the guest RAM copy (defined below)
// Contact shadows' caster map (pso_caster_map.hpp, plan section 21). From the scenery end that gives the frame's
// scenery snapshot (pso_caster_begin) every depth-writing world draw outside the scenery and sky scopes is recorded a
// second time: the same draw with a depth-only pipeline and the map's projection in a copy of its uniform. Where the
// scene effects are about to run (pso_caster_flush) the recorded draws go into an offscreen pass of the map's size,
// and that pass's depth becomes the map.
struct PsoCasterDraw { DrawData data; uint32_t config; };
static std::vector<PsoCasterDraw> sPsoCasterDraws;
static std::vector<PipelineConfig> sPsoCasterConfigs;                    // depth-only variants, this frame
static std::unordered_map<gfx::PipelineRef, uint32_t> sPsoCasterConfigOf;   // scene pipeline -> index in the above
static pso_caster::Map sPsoCasterMap;
static bool sPsoCasterOn;     // recording: a map was set up at this frame's scenery end
static bool sPsoCasterLast;   // the last GX draw pushed has a caster copy (a merged draw extends both)
static bool sPsoCasterSkipped;   // PSO_CASTER_SKIP left a draw out this frame
static gfx::Range sPsoCasterSrcUniform, sPsoCasterUniform;   // the caster uniform made from that scene uniform
constexpr size_t PsoCasterMaxDraws = 8192;
// First-person view (caelum/runtime/host.c fpv_*): between the in-band markers 9 and 10 the game draws the local
// player's own model, which the first-person camera sits inside. Those draws are not shown. While the caster map is
// being recorded they are still pushed, writing nothing (PsoGhostGuard), so that their depth-only copies reach the map
// and the player keeps a contact shadow; without a map they are dropped.
static bool sPsoHideOwn;      // inside markers 9 .. 10
static bool sPsoGhostDepth;   // the draw being pushed is such a hidden draw and would have written depth
struct PsoGhostGuard {
  bool on, colorUpdate, alphaUpdate, depthUpdate;
  explicit PsoGhostGuard(bool ghost) noexcept : on(ghost) {
    if (!on) return;
    auto& s = g_gxState;
    colorUpdate = s.colorUpdate; alphaUpdate = s.alphaUpdate; depthUpdate = s.depthUpdate;
    sPsoGhostDepth = s.depthUpdate && s.depthCompare;
    s.colorUpdate = s.alphaUpdate = s.depthUpdate = false;
    s.dirty |= DirtyPipeline;
  }
  ~PsoGhostGuard() {
    if (!on) return;
    auto& s = g_gxState;
    s.colorUpdate = colorUpdate; s.alphaUpdate = alphaUpdate; s.depthUpdate = depthUpdate;
    s.dirty |= DirtyPipeline;
    sPsoGhostDepth = false;
  }
};
static void pso_caster_reset() noexcept {
  sPsoCasterDraws.clear(); sPsoCasterConfigs.clear(); sPsoCasterConfigOf.clear();
  sPsoCasterOn = sPsoCasterLast = sPsoCasterSkipped = false;
  sPsoCasterSrcUniform = sPsoCasterUniform = {};
}
// PSO_FACE_TRACE=1 (test aid, 2026-11-26, the one-tick face shadow of recording faceflicker): every frame's caster-map
// light, camera and pass, and every present's interpolation step, in the log - for a live session, where the flicker
// happens and a replay does not show it.
static bool pso_face_trace() noexcept { static const bool on = std::getenv("PSO_FACE_TRACE") != nullptr; return on; }
static void pso_caster_begin(const float cam[12]) noexcept {
  pso_caster_reset();
  static const bool off = std::getenv("PSO_CASTER_MAP") && std::getenv("PSO_CASTER_MAP")[0] == '0';   // test switch
  if (off || !UseReversedZ || !gfx::pso_post_aa::shadows_on() || gfx::is_offscreen()) {
    if (pso_face_trace() && !gfx::is_offscreen()) { std::fprintf(stdout, "  [caster-map] begin: skipped (off %d shadows %d)\n", int(off), int(gfx::pso_post_aa::shadows_on())); std::fflush(stdout); }
    return;
  }
  // the scene light, world space, pointing away from the light (GAME_LIGHT_PARAMS 0x8049AAC0, see marker 3 below)
  const float toLight[3] = {-std::bit_cast<float>(pso_ui_guest_word(0x0049AAC0u)), -std::bit_cast<float>(pso_ui_guest_word(0x0049AAC4u)),
                            -std::bit_cast<float>(pso_ui_guest_word(0x0049AAC8u))};
  const float ll = toLight[0] * toLight[0] + toLight[1] * toLight[1] + toLight[2] * toLight[2];
  if (!std::isfinite(ll) || ll < 0.8f || ll > 1.2f) {
    if (pso_face_trace()) { std::fprintf(stdout, "  [caster-map] begin: no light (to light %.3f %.3f %.3f)\n", toLight[0], toLight[1], toLight[2]); std::fflush(stdout); }
    return;
  }
  static const unsigned sizes[4] = {1024u, 1024u, 2048u, 2048u};
  sPsoCasterOn = pso_caster::build(sPsoCasterMap, cam, toLight, sizes[std::clamp(gfx::pso_post_aa::light_shadow_quality(), 0, 3)]);
  static const bool trace = std::getenv("PSO_CASTER_TRACE") != nullptr || pso_face_trace();   // test aid
  static unsigned shown = 0;
  if (trace && (pso_face_trace() || (shown++ % 20) == 0)) {
    std::fprintf(stdout, "  [caster-map] begin: ok %d eye %.1f %.1f %.1f forward %.3f %.3f %.3f to light %.3f %.3f %.3f\n", int(sPsoCasterOn),
                 cam[3], cam[7], cam[11], -cam[2], -cam[6], -cam[10], toLight[0], toLight[1], toLight[2]);
    // the same light in view space: through the camera matrix, and the game's own copy at + 0xC
    std::fprintf(stdout, "  [caster-map] view light: by camera %.3f %.3f %.3f, game %.3f %.3f %.3f\n",
                 cam[0] * toLight[0] + cam[4] * toLight[1] + cam[8] * toLight[2], cam[1] * toLight[0] + cam[5] * toLight[1] + cam[9] * toLight[2],
                 cam[2] * toLight[0] + cam[6] * toLight[1] + cam[10] * toLight[2], -std::bit_cast<float>(pso_ui_guest_word(0x0049AACCu)),
                 -std::bit_cast<float>(pso_ui_guest_word(0x0049AAD0u)), -std::bit_cast<float>(pso_ui_guest_word(0x0049AAD4u)));
    std::fflush(stdout);
  }
}
// the draw just pushed (`draw`, made with `config` and the uniform `uniform`) is a caster
static void pso_caster_record(const DrawData& draw, const PipelineConfig& config) noexcept {
  uint32_t index;
  if (const auto found = sPsoCasterConfigOf.find(draw.pipeline); found != sPsoCasterConfigOf.end()) index = found->second;
  else {
    PipelineConfig c = config;   // the shader stays (vertex transform, textures, alpha test); only depth is written
    c.depthFunc = GX_LEQUAL; c.depthCompare = c.depthUpdate = true;
    c.colorUpdate = c.alphaUpdate = false;
    c.cullMode = GX_CULL_NONE;   // seen from the light, not from the camera
    c.blendMode = GX_BM_NONE; c.blendFacSrc = GX_BL_ONE; c.blendFacDst = GX_BL_ZERO; c.blendOp = GX_LO_COPY;
    c.dstAlpha = UINT32_MAX;
    index = static_cast<uint32_t>(sPsoCasterConfigs.size());
    sPsoCasterConfigs.push_back(c);
    sPsoCasterConfigOf.emplace(draw.pipeline, index);
  }
  if (draw.uniformRange.offset != sPsoCasterSrcUniform.offset || draw.uniformRange.size != sPsoCasterSrcUniform.size ||
      sPsoCasterUniform.size == 0) {
    // the uniform begins with two vec2f, then the projection (fill_uniform, shader_info.cpp; no line mode here)
    sPsoCasterSrcUniform = draw.uniformRange;
    static const bool cpuCopy = !(std::getenv("PSO_CASTER_CPU_UNIFORM") && std::getenv("PSO_CASTER_CPU_UNIFORM")[0] == '0');   // test switch
    const auto* bytes = cpuCopy ? last_built_uniform(draw.uniformRange) : nullptr;   // its CPU copy (shader_info.cpp), when it is the last one
    sPsoCasterUniform = bytes ? gfx::push_uniform_patched_from(bytes, draw.uniformRange.size, 16,
                                                               reinterpret_cast<const uint8_t*>(sPsoCasterMap.clip), sizeof sPsoCasterMap.clip)
                              : gfx::push_uniform_patched(draw.uniformRange, 16, reinterpret_cast<const uint8_t*>(sPsoCasterMap.clip),
                                                          sizeof sPsoCasterMap.clip);
    if (sPsoCasterUniform.size == 0) { sPsoCasterSrcUniform = {}; return; }
  }
  {   // PSO_CASTER_SKIP="first-last" (a test aid): those caster draws of each frame, by order, stay out of the map
    static const char* skip = std::getenv("PSO_CASTER_SKIP");
    static unsigned first = 0, last = 0, ordinal = 0;
    static const bool parsed = skip && std::sscanf(skip, "%u-%u", &first, &last) == 2;
    if (parsed) {
      if (sPsoCasterDraws.empty() && !sPsoCasterSkipped) ordinal = 0;
      const unsigned at = ordinal++;
      if (at >= first && at <= last) { sPsoCasterSkipped = true; return; }
    }
  }
  {   // PSO_CASTER_TRACE=2 (a test aid): the state of every caster draw of the 30th frame
    static const bool list = std::getenv("PSO_CASTER_TRACE") && std::getenv("PSO_CASTER_TRACE")[0] == '2';
    static unsigned frame = 0;
    if (list) {
      if (sPsoCasterDraws.empty()) ++frame;
      if (frame == 30) {
        const auto& s = g_gxState;
        const auto& a = s.colorChannelConfig[GX_ALPHA0];
        std::fprintf(stdout, "  [caster-draw] %zu vtx %u blend %d %d/%d acmp %d>%u op %d %d>%u dfunc %d cull %d lit %d amat %s %.2f tg %u tev %u tex %08X\n",
                     sPsoCasterDraws.size(), unsigned(draw.vtxCount), int(s.blendMode), int(s.blendFacSrc), int(s.blendFacDst),
                     int(s.alphaCompare.comp0), s.alphaCompare.ref0, int(s.alphaCompare.op), int(s.alphaCompare.comp1), s.alphaCompare.ref1,
                     int(s.depthFunc), int(s.cullMode), int(s.colorChannelConfig[0].lightingEnabled), a.matSrc == GX_SRC_VTX ? "vtx" : "reg",
                     s.colorChannelState[GX_ALPHA0].matColor.w(), unsigned(s.numTexGens), unsigned(s.numTevStages), s.bpRegCache[0x94]);
        std::fflush(stdout);
      }
    }
  }
  auto& rec = sPsoCasterDraws.emplace_back(PsoCasterDraw{draw, index});
  rec.data.pipeline = {};
  rec.data.uniformRange = sPsoCasterUniform;
  rec.data.dstAlpha = UINT32_MAX;
  sPsoCasterLast = true;
}
void pso_caster_flush() noexcept {
  if (!sPsoCasterOn) return;
  const bool draw = !sPsoCasterDraws.empty() && !gfx::is_offscreen();
  if (draw) {
    const unsigned size = sPsoCasterMap.size;
    gfx::begin_offscreen(size, size);   // cleared to the far depth (0: nothing there)
    static std::vector<gfx::PipelineRef> refs;
    refs.clear();
    // for this pass's target layout; blocking: a pipeline still being built would leave its draw out of the map for this
    // frame (a missing head let the hair above shadow the face for one frame, recording faceflicker, 2026-11-26)
    for (const auto& c : sPsoCasterConfigs) refs.push_back(gfx::find_pipeline_blocking(c, gfx::get_render_target_layout()));
    for (auto& rec : sPsoCasterDraws) {
      rec.data.pipeline = refs[rec.config];
      gfx::push_draw_command(rec.data);
    }
    gfx::set_pass_depth_snapshot(gfx::pso_post_aa::caster_target(size));
    gfx::end_offscreen();
    gfx::pso_post_aa::note_caster_map(sPsoCasterMap.w2l, sPsoCasterMap.texel, 2.f * pso_caster::HalfDepth, size);
    static const bool trace = std::getenv("PSO_CASTER_TRACE") != nullptr || pso_face_trace();   // test aid
    static unsigned shown = 0;
    if (trace && (pso_face_trace() || shown++ < 2000)) {
      // a pipeline is built in the background the first time its draw is seen; until then that draw is left out
      size_t waiting = 0;
      wgpu::RenderPipeline built;
      for (const auto ref : refs) waiting += gfx::get_pipeline(ref, built) ? 0 : 1;
      std::fprintf(stdout, "  [caster-map] pass: %zu draws, %zu pipelines (%zu not built yet), size %u, texel %.3f\n", sPsoCasterDraws.size(),
                   sPsoCasterConfigs.size(), waiting, size, sPsoCasterMap.texel);
      std::fflush(stdout);
    }
  }
  pso_caster_reset();
}
void pso_ui_begin_frame() noexcept {sPsoTypingFields.clear();pso_shadow::new_frame();sPsoShadowCapture=false;pso_caster_reset();sPsoHideOwn=false;}
static bool sPsoStrictUi, sPsoUiValid;
static std::array<float,4> sPsoInterpBox;
static bool sPsoInterpUi; // set for every draw, independently of widescreen/Inspect
static bool sPsoDebugFlat; // debug views / survey: this draw is flat (pso_light_debug.hpp)
static gx::ui_layout::Element sPsoUiElement;
// Owner tags from the exe (host_gfx.c hostgfx_owner_tag, battle widescreen by owner): 26 words each - FIFO offset,
// kind, the functions owning the caller frames [12], their call identities [12]. A draw takes the newest tag since the previous draw; the draws of one
// display list share its tag.
namespace pso_owner {
// 38 words: offset, kind, functions owning the caller frames [12], call identities [12], first-drawn frame + 1 of a
// render-list level's object [12] (host_gfx.c OWN_WORDS)
inline std::vector<std::array<uint32_t,38>> tags;
inline size_t cursor=0;
inline uint32_t base=0,lastOffset=~0u;
inline const std::array<uint32_t,38>* last=nullptr;
inline const std::array<uint32_t,38>* next(uint32_t offset){
  if(offset==lastOffset)return last;   // another draw of the same display list
  const std::array<uint32_t,38>* found=nullptr;
  while(cursor<tags.size()&&uint64_t(tags[cursor][0])+base<=offset)found=&tags[cursor++];
  lastOffset=offset;last=found;
  return found;
}
}
static uint32_t sPsoUiInspect=~0u;
static uint32_t sPsoInterpInspect=~0u; // the record of the draw in progress
static uint8_t sPsoLastInterp=0;static const char* sPsoLastInterpWhy=nullptr; // a merged draw: as the draw it joins
static float sPsoUiDepth;
static uint32_t sPsoUiMatrix;
static float sPsoUiViewZ;
struct PsoNativeMeasurement {
  PsoInspectDraw draw{};
  bool screen=false, strict=false;
  u32 matrix=0;
  float depth=0, viewZ=0;
};
static pso_measure_cache::TickRecords<PsoNativeMeasurement> sPsoTickMeasurements;
static bool pso_tick_measurements_enabled() {
  // Experimental: first-present key/storage cost can outweigh repeat savings.
  static const bool on=std::getenv("PSO_INTERP_TICK_MEASURE")&&std::getenv("PSO_INTERP_TICK_MEASURE")[0]=='1';
  return on;
}
// PSO3_Scene_IsInBattleStage (8022CDD4) from the guest RAM copy: scene 0xE/0xF (0x80496520), sub-scene 1 (r13-0x539C
// = 0x8057CB84) and the stage id (signed byte at r13-0x43E7 = 0x8057DB39) 0..0x12. The lobby root is sub-scene 0.
bool pso_ui_battle_stage() noexcept {
  const u32 scene=pso_ui_guest_word(0x00496520u);
  if(scene!=0xE&&scene!=0xF)return false;
  if(pso_ui_guest_word(0x0057CB84u)!=1)return false;
  const int8_t id=static_cast<int8_t>(pso_ui_guest_word(0x0057DB38u)>>16&0xFF);   // byte 0x8057DB39 of the word at ...38
  return id>=0&&id<=0x12;
}
void pso_ui_inspect_anchor(uint32_t first,uint32_t last,uint8_t anchor) noexcept {
  if(first==~0u||last==~0u)return;
  for(size_t i=first;i<=last&&i<sPsoDraws.size();i++)sPsoDraws[i].anchor=anchor;
}

void pso_ui_inspect_hidden(uint32_t first,uint32_t last) noexcept {
  if(first==~0u||last==~0u)return;
  for(size_t i=first;i<=last&&i<sPsoDraws.size();i++)sPsoDraws[i].hidden=true;
}

// PSO recomp patch (widescreen anchors, pso_ep3_widescreen_plan.md step 4): rules from pso_gfx.dll (the debug
// window's Inspect buttons / widescreen_rules.ini). A 2D draw sampling texture `tex` as its first texture whose
// rectangle's centre lies in the rule's region (all 0 = anywhere) gets the rule's anchor; tex 0 matches any
// textured 2D draw in the region (font glyphs drawn over a panel).
struct PsoWsRule {
  u32 tex;
  float x0, y0, x1, y1;
  int anchor;
  u32 marker;   // screen marker: the rule applies only while this texture was drawn last frame (0 = always)
  float scale;  // size multiplier (0 or 1 = none)
  int pivot;    // 0 = screen centre (global), 1 = the element's own centre (local)
  int noclip;   // 1 = not clipped by its viewport / scissor (drawn with whole-window ones)
  int hidden;   // 1 = not drawn at all (debug: find which draw is which)
  float offset; // position offset in % of the window width (+ = right), applied after everything else
  int exact;    // 1 = the draw's own rectangle must equal the rule's (tagged rect, +2 margin) within 2 px, instead of
                //     only its centre lying inside: same-texture elements whose rects overlap stop catching each other
  int uv;       // 1 = the draw's texcoord box (PsoInspectDraw u0..v1) must equal the rule's within 1/512: tells the
                //     parts of one atlas texture apart (a panel and the scrollbar cut from the same image)
  float u0, v0, u1, v1;
  int markerUv; // 1 = the screen marker is one part of its texture: the marker counts as drawn only when a draw
                //     showed texture `marker` with this texcoord box (within 1/512) - an atlas part as the marker
  float mu0, mv0, mu1, mv1;
};
static std::mutex sPsoRulesLock;
static std::vector<PsoWsRule> sPsoRulesShared;
static std::atomic<u32> sPsoRulesVersion{0};

// screen markers: the textures drawn in the previous frame (pso_gfx.dll bumps sPsoFrameGen once per frame)
static std::atomic<u32> sPsoFrameGen{0};
static std::unordered_set<u32> sPsoTexCur, sPsoTexPrev;
// and per texture the texcoord boxes it was drawn with (texture-part markers, PsoWsRule::markerUv)
struct PsoUvBox { float u0, v0, u1, v1; };
static std::unordered_map<u32, std::vector<PsoUvBox>> sPsoPartCur, sPsoPartPrev;
static u32 sPsoTexGen;
static const std::vector<u32>& pso_tex_identities(u32 addr,u16 w,u16 h,u32 fmt) noexcept;
static const std::vector<u32>& pso_draw_identities(const PsoInspectDraw& m,u32 i) noexcept {
  return pso_tex_identities(m.sourceTex[i]?m.sourceTex[i]:m.tex[i],m.texW[i],m.texH[i],m.texFmt[i]);
}
static void pso_marker_note(const PsoInspectDraw& m) noexcept {
  const u32 g = sPsoFrameGen.load(std::memory_order_acquire);
  if (g != sPsoTexGen) {
    sPsoTexPrev.swap(sPsoTexCur);
    sPsoTexCur.clear();
    sPsoPartPrev.swap(sPsoPartCur);
    sPsoPartCur.clear();
    sPsoTexGen = g;
  }
  for (u32 i=0;i<m.numTex && i<8;++i) if (m.tex[i]) {
    for (auto id:pso_draw_identities(m,i)) {
      sPsoTexCur.insert(id);
      if (i==0 && m.hasUv) {
        auto& v=sPsoPartCur[id];
        if (v.size()<256) v.push_back({m.u0,m.v0,m.u1,m.v1});
      }
    }
  }
}
static bool pso_part_drawn(const std::unordered_map<u32, std::vector<PsoUvBox>>& parts, const PsoWsRule& r) noexcept {
  const auto it = parts.find(r.marker);
  if (it == parts.end()) return false;
  constexpr float tol = 1.f / 512.f;
  for (const auto& b : it->second)
    if (std::fabs(b.u0 - r.mu0) <= tol && std::fabs(b.v0 - r.mv0) <= tol && std::fabs(b.u1 - r.mu1) <= tol &&
        std::fabs(b.v1 - r.mv1) <= tol)
      return true;
  return false;
}

// the rules are indexed by texture, so a draw only walks the rules for its own texture plus the "any texture"
// ones (thousands of rules cost about nothing); both lists keep table order, merged by index, so the first match
// in table order still wins
static bool pso_rule_hit(const PsoWsRule& r, const PsoInspectDraw& m, float cx, float cy) noexcept {
  if (r.marker != 0) {
    if (r.markerUv) {
      if (!pso_part_drawn(sPsoPartPrev, r) && !pso_part_drawn(sPsoPartCur, r)) return false;
    } else if (!sPsoTexPrev.count(r.marker) && !sPsoTexCur.count(r.marker)) {
      return false;
    }
  }
  if (r.uv) {   // only the draws showing this part of the texture
    constexpr float tol = 1.f / 512.f;
    if (!m.hasUv || std::fabs(m.u0 - r.u0) > tol || std::fabs(m.v0 - r.v0) > tol || std::fabs(m.u1 - r.u1) > tol ||
        std::fabs(m.v1 - r.v1) > tol)
      return false;
  }
  const bool any = r.x0 == 0.f && r.y0 == 0.f && r.x1 == 0.f && r.y1 == 0.f;
  if (!any && r.exact) {
    constexpr float tol = 2.f;
    return std::fabs(m.x0 - (r.x0 + 2.f)) <= tol && std::fabs(m.y0 - (r.y0 + 2.f)) <= tol &&
           std::fabs(m.x1 - (r.x1 - 2.f)) <= tol && std::fabs(m.y1 - (r.y1 - 2.f)) <= tol;
  }
  return any || (cx >= r.x0 && cx <= r.x1 && cy >= r.y0 && cy <= r.y1);
}
static const PsoWsRule* pso_rule_match(const PsoInspectDraw& m) noexcept {
  static std::vector<PsoWsRule> rules;
  static std::unordered_map<u32, std::vector<u32>> byTex;   // texture -> rule indices, table order
  static std::vector<u32> anyTex;                           // rules with tex 0 (any texture)
  static u32 version = 0;
  const u32 v = sPsoRulesVersion.load(std::memory_order_acquire);
  if (v != version) {
    std::lock_guard lk(sPsoRulesLock);
    rules = sPsoRulesShared;
    version = v;
    byTex.clear();
    anyTex.clear();
    for (u32 i = 0; i < rules.size(); i++) (rules[i].tex ? byTex[rules[i].tex] : anyTex).push_back(i);
  }
  if (m.numTex == 0) return nullptr;
  const float cx = (m.x0 + m.x1) * 0.5f, cy = (m.y0 + m.y1) * 0.5f;
  // One native resource can have several historical addresses. Merge every
  // applicable index in original table order; never discard aliases by picking
  // the first matching fingerprint. Refresh on every guest frame/address reuse.
  static std::unordered_map<u32,std::vector<u32>> bySource;
  static u32 sourceFrame=~0u,sourceVersion=~0u;
  const u32 frame=sPsoFrameGen.load(std::memory_order_acquire);
  if (sourceFrame!=frame || sourceVersion!=v) {bySource.clear();sourceFrame=frame;sourceVersion=v;}
  const u32 source=m.sourceTex[0]?m.sourceTex[0]:m.tex[0];
  auto [entry,fresh]=bySource.try_emplace(source);
  if (fresh) {
    auto& indices=entry->second;
    for (auto id:pso_draw_identities(m,0)) if (const auto it=byTex.find(id);it!=byTex.end())
      indices.insert(indices.end(),it->second.begin(),it->second.end());
    std::sort(indices.begin(),indices.end());
    indices.erase(std::unique(indices.begin(),indices.end()),indices.end());
  }
  const auto& own=entry->second;
  // a "whole texture" rule (this texture, anywhere, no screen marker) is the texture's default: when it is the first
  // match, a later matching rule for the same texture that has a screen marker still wins (screen-specific
  // overrides of a texture whose everywhere-else behaviour is a whole-texture rule)
  size_t a = 0, b = 0;
  while (a < own.size() || b < anyTex.size()) {
    const u32 i = b >= anyTex.size() || (a < own.size() && own[a] < anyTex[b]) ? own[a++] : anyTex[b++];
    const PsoWsRule& r = rules[i];
    if (!pso_rule_hit(r, m, cx, cy)) continue;
    const bool whole = r.tex != 0 && r.marker == 0 && r.x0 == 0.f && r.y0 == 0.f && r.x1 == 0.f && r.y1 == 0.f;
    if (whole)
      for (size_t k = a; k < own.size(); ++k) {
        const PsoWsRule& later = rules[own[k]];
        if (later.marker != 0 && pso_rule_hit(later, m, cx, cy)) return &later;
      }
    return &r;
  }
  return nullptr;
}
// PSO recomp patch (2026-10-22): texture fingerprints. Rules name a texture by its guest address, but a screen reached
// another way (the title after the license prompt on a fresh card) can load the same texture somewhere else. A
// texture's fingerprint (FNV-1a 64 of its size, format and pixel data) maps it back to the address its rules were
// tagged at (the table pso_gfx.dll hands over). PSO_TEX_LOG=<file> lists every texture seen: address, size, format,
// fingerprint and the address it was mapped to.
struct PsoTexSeen { u16 w, h; u32 fmt; std::vector<u32> identities; };
static std::unordered_map<u32, PsoTexSeen> sPsoTexSeen;
static std::mutex sPsoFpLock;
static std::unordered_map<u64, std::vector<u32>> sPsoFpShared;
static std::atomic<u32> sPsoFpVersion{0};
extern "C" void aurora_pso_set_tex_fingerprints(const unsigned long long* fp, const unsigned* addr, unsigned n) {
  std::lock_guard lk(sPsoFpLock);
  sPsoFpShared.clear();
  for (unsigned i = 0; i < n; i++) pso_texture_alias_add(sPsoFpShared[fp[i]],addr[i]);
  sPsoFpVersion.fetch_add(1, std::memory_order_release);
}
// FNV-1a style over 8-byte words (texture sizes are multiples of 32 bytes), then a final avalanche
static u64 pso_tex_fp(const u8* p, u32 bytes, u16 w, u16 h, u32 fmt) noexcept {
  u64 x = 0xCBF29CE484222325ull ^ (static_cast<u64>(w) | static_cast<u64>(h) << 16 | static_cast<u64>(fmt) << 32);
  x *= 0x100000001B3ull;
  u32 i = 0;
  for (; i + 8 <= bytes; i += 8) {
    u64 v;
    std::memcpy(&v, p + i, 8);
    x = (x ^ v) * 0x100000001B3ull;
    x ^= x >> 29;
  }
  for (; i < bytes; i++) x = (x ^ p[i]) * 0x100000001B3ull;
  x ^= x >> 33; x *= 0xFF51AFD7ED558CCDull; x ^= x >> 33;
  return x;
}
// the texture log can also be started / stopped while running (debug window Inspect: "Record fingerprints");
// the render thread picks the request up at its next texture
static std::mutex sPsoTexLogLock;
static std::string sPsoTexLogPath;
static std::atomic<u32> sPsoTexLogReq{0};
static std::atomic<u32> sPsoTexLogCount{0};
extern "C" void aurora_pso_tex_log(const char* path) {   // path = start a new log there, null / "" = stop
  std::lock_guard lk(sPsoTexLogLock);
  sPsoTexLogPath = path ? path : "";
  sPsoTexLogReq.fetch_add(1, std::memory_order_release);
}
extern "C" unsigned aurora_pso_tex_log_count(void) { return sPsoTexLogCount.load(std::memory_order_relaxed); }

// the address the rules know this texture by (0x80xxxxxx form): its own unless its fingerprint is in the table
static const PsoTextureAlias kPsoTextureAliases[] = {
#include "pso_ui_texture_aliases.inc"
};
static const std::vector<u32>& pso_tex_identities(u32 addr,u16 w,u16 h,u32 fmt) noexcept {
  static std::unordered_map<u64,std::vector<u32>> table;
  static PsoTextureResources resources;
  static u32 version=~0u,rulesVersion=~0u,frame=~0u;
  static const u8* ram=nullptr;
  static std::unordered_set<u32> ruled;
  static FILE* log=nullptr;
  static bool logOpen=false;
  static u32 logReq=0;
  if (!logOpen) {logOpen=true;if (const char* e=std::getenv("PSO_TEX_LOG");e&&e[0]) log=std::fopen(e,"w");}
  if (const u32 q=sPsoTexLogReq.load(std::memory_order_acquire);q!=logReq) {
    logReq=q;if(log)std::fclose(log);log=nullptr;
    std::lock_guard lk(sPsoTexLogLock);
    if(!sPsoTexLogPath.empty())log=std::fopen(sPsoTexLogPath.c_str(),"w");
    sPsoTexLogCount.store(0,std::memory_order_relaxed);sPsoTexSeen.clear();
  }
  const u32 generation=sPsoFrameGen.load(std::memory_order_acquire);
  if (generation!=frame || ram!=g_guestBase) {
    frame=generation;ram=g_guestBase;sPsoTexSeen.clear();
    resources.rebuild(g_guestBase,g_guestSize,kPsoTextureAliases,std::size(kPsoTextureAliases));
  }
  if (const u32 rv=sPsoRulesVersion.load(std::memory_order_acquire);rv!=rulesVersion) {
    std::lock_guard lk(sPsoRulesLock);rulesVersion=rv;ruled.clear();
    for(const auto& r:sPsoRulesShared){if(r.tex)ruled.insert(r.tex);if(r.marker)ruled.insert(r.marker);}
    sPsoTexSeen.clear();
  }
  if (const u32 v=sPsoFpVersion.load(std::memory_order_acquire);v!=version) {
    std::lock_guard lk(sPsoFpLock);table=sPsoFpShared;version=v;sPsoTexSeen.clear();
    if(log){std::fprintf(log,"# fingerprint table: %u entries; native resource aliases enabled\n",unsigned(table.size()));std::fflush(log);}
  }
  if (auto it=sPsoTexSeen.find(addr);it!=sPsoTexSeen.end() && it->second.w==w && it->second.h==h && it->second.fmt==fmt)
    return it->second.identities;
  PsoTexSeen seen{w,h,fmt,{}};
  auto& ids=seen.identities;
  // Keep raw-address precedence for still-valid legacy/session picks.
  if(ruled.count(addr))pso_texture_alias_add(ids,addr);
  const auto& native=resources.aliases(addr);
  for(auto id:native)if(ruled.count(id))pso_texture_alias_add(ids,id);
  const u32 font=pso_font_texture_identity(g_guestBase,g_guestSize,addr,w,h,fmt);
  if(font!=addr && ruled.count(font))pso_texture_alias_add(ids,font);
  const bool historical=!ids.empty();
  const u32 phys=addr&0x1FFFFFFFu,bytes=GXGetTexBufferSize(w,h,fmt,false,0);
  u64 fingerprint=0;
  // Native identities avoid hashing ordinary immutable assets and changing
  // glyph caches. Unknown uploads retain the complete fingerprint fallback.
  // No first-32-byte cache: two images can share that prefix after reuse.
  if(g_guestBase && bytes && bytes<=(4u<<20) && phys<=g_guestSize && bytes<=g_guestSize-phys &&
     (log || (!historical && !table.empty()))) {
    fingerprint=pso_tex_fp(g_guestBase+phys,bytes,w,h,fmt);
    if(const auto it=table.find(fingerprint);it!=table.end())for(auto id:it->second)pso_texture_alias_add(ids,id);
  }
  // Stable tokens are retained even for resources without historical picks.
  for(auto id:native)if((id&0xFC000000u)==0xE0000000u)pso_texture_alias_add(ids,id);
  pso_texture_alias_add(ids,addr);
  if(ids.empty())ids.push_back(addr);
  if(log){
    std::fprintf(log,"%08X %u %u %u %016llX -> %08X\n",addr,w,h,fmt,(unsigned long long)fingerprint,ids.front());
    std::fflush(log);sPsoTexLogCount.fetch_add(1,std::memory_order_relaxed);
  }
  auto [it,inserted]=sPsoTexSeen.insert_or_assign(addr,std::move(seen));
  return it->second.identities;
}
static u32 pso_tex_canon(u32 addr,u16 w,u16 h,u32 fmt) noexcept {
  return pso_tex_identities(addr,w,h,fmt).front();
}

static std::vector<u8> sPsoPalettes;
static u32 sPsoTopOffset, sPsoDlAddr;
u32 g_psoChunkStart;   // set by fifo.cpp process_to: where this process() chunk starts in the frame buffer
static int sPsoDepth;

static float pso_read_comp(const u8* p, GXCompType type, u8 frac, bool le) {
  switch (type) {
  case GX_U8: return static_cast<float>(p[0]) / static_cast<float>(1u << frac);
  case GX_S8: return static_cast<float>(static_cast<s8>(p[0])) / static_cast<float>(1u << frac);
  case GX_U16: {
    const u16 v = le ? static_cast<u16>(p[0] | p[1] << 8) : static_cast<u16>(p[0] << 8 | p[1]);
    return static_cast<float>(v) / static_cast<float>(1u << frac);
  }
  case GX_S16: {
    const u16 v = le ? static_cast<u16>(p[0] | p[1] << 8) : static_cast<u16>(p[0] << 8 | p[1]);
    return static_cast<float>(static_cast<s16>(v)) / static_cast<float>(1u << frac);
  }
  case GX_F32: default: {
    const u32 v = le ? (p[0] | p[1] << 8 | p[2] << 16 | static_cast<u32>(p[3]) << 24)
                     : (static_cast<u32>(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]);
    float f;
    std::memcpy(&f, &v, 4);
    return f;
  }
  }
}

// out != nullptr: only measure (widescreen auto-stretch), store nothing
static bool pso_inspect_record(GXVtxFmt fmt, const u8* data, u16 vtxCount, u32 vtxSize,
                               PsoInspectDraw* out = nullptr, bool* screenSpace = nullptr) noexcept {
  pso_interp_profile::Scope timing(pso_interp_profile::Inspect);
  sPsoStrictUi=false;
  if (screenSpace) *screenSpace=false;
  const auto& vtxFmt = g_gxState.vtxFmts[fmt];
  // byte offsets of the matrix index and the position inside one vertex
  u32 offset = 0, posOff = 0, pnOff = UINT32_MAX;
  for (int i = GX_VA_PNMTXIDX; i <= GX_VA_POS; ++i) {
    const auto attr = static_cast<GXAttr>(i);
    const auto desc = g_gxState.vtxDesc[i];
    if (desc == GX_NONE) continue;
    if (i == GX_VA_PNMTXIDX) pnOff = offset;
    if (i == GX_VA_POS) { posOff = offset; break; }
    if (i < GX_VA_POS) { offset += 1; continue; }   // matrix index attributes: one byte each
  }
  const auto posDesc = g_gxState.vtxDesc[GX_VA_POS];
  const auto& pf = vtxFmt.attrs[GX_VA_POS];
  const u32 n = pf.cnt == GX_POS_XY ? 2 : 3;
  const u32 csize = comp_type_size(GX_VA_POS, pf.type);
  const auto& vp = g_gxState.logicalViewport;
  const auto& proj = g_gxState.proj;
  PsoInspectDraw d{};
  d.fifoOffset = sPsoTopOffset;
  d.dlAddr = sPsoDepth > 0 ? sPsoDlAddr : 0;
  d.vtxCount = vtxCount;
  d.ortho = g_gxState.projType == GX_ORTHOGRAPHIC;
  d.x0 = d.y0 = 1e9f;
  d.x1 = d.y1 = -1e9f;
  bool any = false;
  bool screenMatrices=true;
  float zmin = 1e30f, zmax = -1e30f;
  for (u32 v = 0; v < vtxCount; ++v) {
    const u8* vtx = data + v * vtxSize;
    const u8* pp = nullptr;
    bool le = false;
    if (posDesc == GX_DIRECT) {
      pp = vtx + posOff;
    } else if (posDesc == GX_INDEX8 || posDesc == GX_INDEX16) {
      const u32 idx = posDesc == GX_INDEX16 ? (u32(vtx[posOff]) << 8 | vtx[posOff + 1]) : vtx[posOff];
      if (idx == (posDesc == GX_INDEX16 ? 0xFFFFu : 0xFFu)) continue;
      const auto& arr = g_gxState.arrays[GX_VA_POS];
      if (arr.data == nullptr || idx * arr.stride + csize * n > arr.size) continue;
      pp = static_cast<const u8*>(arr.data) + idx * arr.stride;
      le = arr.le;
    } else {
      continue;
    }
    const float x = pso_read_comp(pp, pf.type, pf.frac, le);
    const float y = pso_read_comp(pp + csize, pf.type, pf.frac, le);
    const float z = n == 3 ? pso_read_comp(pp + 2 * csize, pf.type, pf.frac, le) : 0.f;
    u32 mtx = g_gxState.currentPnMtx;
    if (pnOff != UINT32_MAX) mtx = vtx[pnOff] / 3;
    if (mtx >= MaxPnMtx) mtx = 0;
    const auto& m = g_gxState.pnMtx[mtx].pos;
    sPsoUiMatrix=mtx;
    // Ninja's screen matrix is axis aligned with a fixed screen-centre origin.
    // A world billboard may be flat too; flatness alone is NOT a UI classifier.
    const bool diagonal=std::fabs(m.m0[1])+std::fabs(m.m1[0])+std::fabs(m.m2[0])+std::fabs(m.m2[1])<0.00001f;
    const bool screenOrigin=std::fabs(m.m0[0])>1e-8f&&std::fabs(m.m1[1])>1e-8f&&std::fabs(m.m2[2]-1)<1e-5f&&std::fabs(m.m2[3])<1e-5f&&
                            std::fabs(m.m0[3])+std::fabs(m.m1[3])<1e-5f&&
                            std::fabs(m.m0[2]+320.f*m.m0[0])<=std::max(0.001f,std::fabs(m.m0[0])*2.f)&&
                            std::fabs(m.m1[2]+240.f*m.m1[1])<=std::max(0.001f,std::fabs(m.m1[1])*2.f);
    const bool pixelOrtho=g_gxState.projType==GX_ORTHOGRAPHIC&&
      std::fabs(m.m0[2])+std::fabs(m.m1[2])<1e-5f&&
      std::fabs(std::fabs(proj.m0[0]*vp.width)-2.f)<0.01f&&std::fabs(std::fabs(proj.m1[1]*vp.height)-2.f)<0.01f;
    screenMatrices&=diagonal&&(screenOrigin||pixelOrtho);
    const float mx = m.m0[0] * x + m.m0[1] * y + m.m0[2] * z + m.m0[3];
    const float my = m.m1[0] * x + m.m1[1] * y + m.m1[2] * z + m.m1[3];
    const float mz = m.m2[0] * x + m.m2[1] * y + m.m2[2] * z + m.m2[3];
    zmin = std::min(zmin, mz);
    zmax = std::max(zmax, mz);
    sPsoUiViewZ=mz;
    const float cx = proj.m0[0] * mx + proj.m0[1] * my + proj.m0[2] * mz + proj.m0[3];
    const float cy = proj.m1[0] * mx + proj.m1[1] * my + proj.m1[2] * mz + proj.m1[3];
    const float cz = proj.m2[0] * mx + proj.m2[1] * my + proj.m2[2] * mz + proj.m2[3];
    const float cw = proj.m3[0] * mx + proj.m3[1] * my + proj.m3[2] * mz + proj.m3[3];
    if (!(cw > 1e-6f || cw < -1e-6f)) continue;
    if (!d.ortho && cw <= 0.f) continue;   // behind the camera
    sPsoUiDepth=cz/cw;
    const float sx = vp.left + (cx / cw + 1.f) * 0.5f * vp.width;
    const float sy = vp.top + (1.f - cy / cw) * 0.5f * vp.height;
    d.x0 = std::min(d.x0, sx); d.x1 = std::max(d.x1, sx);
    d.y0 = std::min(d.y0, sy); d.y1 = std::max(d.y1, sy);
    any = true;
    // 2026-11-26 (city inner view: this loop was ~8% of the FIFO thread): a perspective draw already spanning view
    // depth in front of the camera is a world draw - more vertices only widen the span (the flat tests below compare it
    // with at most 1/1000 of the depth), so it stays non-flat, not UI, not screen-space; its rectangle is used only for
    // flat draws. The rest is skipped; Inspect still measures everything.
    static const bool early = !(std::getenv("PSO_MEASURE_EARLY") && std::getenv("PSO_MEASURE_EARLY")[0] == '0');   // test switch
    if (early && !sPsoInspect && !d.ortho && zmax < 0.f && zmax - zmin > 1e-3f * std::max(1.f, std::fabs(zmin))) break;
  }
  if (!any) return false;
  if (!d.ortho && zmax - zmin <= 1e-3f * std::max(1.f, std::fabs(zmax))) d.ortho = 2;
  // Projected world particles can also use Ninja's screen matrix, but still
  // participate in world depth testing. Overlay UI bypasses that comparison;
  // pixel-space orthographic UI is already separated by its projection.
  const bool overlayDepth=g_gxState.projType==GX_ORTHOGRAPHIC||!g_gxState.depthCompare||g_gxState.depthFunc==GX_ALWAYS;
  // CPU-projected character meshes can contain a perfectly flat strip in an
  // idle pose. Their surface normals distinguish them from screen sprites;
  // flatness must not put those strips into particle/UI nearest-piece matching.
  const bool modelSurface=g_gxState.projType==GX_PERSPECTIVE&&g_gxState.vtxDesc[GX_VA_NRM]!=GX_NONE;
  sPsoStrictUi=!modelSurface&&screenMatrices&&overlayDepth&&zmax-zmin<=1e-5f*std::max(1.f,std::fabs(zmax));
  // Interpolation also excludes depth-tested, CPU-projected screen sprites.
  // Their positions are already in screen coordinates; they have no world pose
  // that can safely receive a view-space camera correction. This is deliberately
  // broader than the UI-only widescreen/snapshot policy above.
  if (screenSpace) *screenSpace=!modelSurface&&screenMatrices&&zmax-zmin<=1e-5f*std::max(1.f,std::fabs(zmax));
  {   // texcoord 0 box (raw TEX0, before any texture matrix): which part of an atlas the draw shows
    const auto tcDesc = g_gxState.vtxDesc[GX_VA_TEX0];
    if (tcDesc != GX_NONE) {
      u32 tcOff = 0;
      for (int i = GX_VA_PNMTXIDX; i < GX_VA_TEX0; ++i) {
        const auto& af = vtxFmt.attrs[i];
        switch (g_gxState.vtxDesc[i]) {
        case GX_NONE: break;
        case GX_DIRECT:
          tcOff += comp_type_size(static_cast<GXAttr>(i), af.type) * comp_cnt_count(static_cast<GXAttr>(i), af.cnt);
          break;
        case GX_INDEX8: tcOff += i == GX_VA_NRM && af.cnt == GX_NRM_NBT3 ? 3 : 1; break;
        case GX_INDEX16: tcOff += i == GX_VA_NRM && af.cnt == GX_NRM_NBT3 ? 6 : 2; break;
        }
      }
      const auto& tf = vtxFmt.attrs[GX_VA_TEX0];
      const u32 tsize = comp_type_size(GX_VA_TEX0, tf.type);
      const u32 tn = tf.cnt == GX_TEX_S ? 1 : 2;
      float u0 = 1e30f, v0 = 1e30f, u1 = -1e30f, v1 = -1e30f;
      bool got = false;
      for (u32 v = 0; v < vtxCount; ++v) {
        const u8* vtx = data + v * vtxSize;
        const u8* tp = nullptr;
        bool le = false;
        if (tcDesc == GX_DIRECT) {
          tp = vtx + tcOff;
        } else {
          const u32 idx = tcDesc == GX_INDEX16 ? (u32(vtx[tcOff]) << 8 | vtx[tcOff + 1]) : vtx[tcOff];
          if (idx == (tcDesc == GX_INDEX16 ? 0xFFFFu : 0xFFu)) continue;
          const auto& arr = g_gxState.arrays[GX_VA_TEX0];
          if (arr.data == nullptr || idx * arr.stride + tsize * tn > arr.size) continue;
          tp = static_cast<const u8*>(arr.data) + idx * arr.stride;
          le = arr.le;
        }
        const float tu = pso_read_comp(tp, tf.type, tf.frac, le);
        const float tv = tn == 2 ? pso_read_comp(tp + tsize, tf.type, tf.frac, le) : 0.f;
        u0 = std::min(u0, tu); u1 = std::max(u1, tu);
        v0 = std::min(v0, tv); v1 = std::max(v1, tv);
        got = true;
      }
      if (got) { d.u0 = u0; d.v0 = v0; d.u1 = u1; d.v1 = v1; d.hasUv = 1; }
    }
  }
  for (u32 i = 0; i < g_gxState.numTevStages && i < MaxTevStages; ++i) {
    const u32 map = g_gxState.tevStages[i].texMapId;
    if (map >= MaxTextures) continue;
    const auto& t = g_gxState.loadedTextures[map];
    const u32 addr = (t.image3 & 0xFFFFFFu) << 5;
    bool dup = false;
    for (u32 k = 0; k < d.numTex; ++k) dup |= d.tex[k] == (addr | 0x80000000u);
    if (dup || d.numTex >= 8 || addr == 0) continue;
    d.texW[d.numTex] = static_cast<u16>(t.width());
    d.texH[d.numTex] = static_cast<u16>(t.height());
    d.texFmt[d.numTex] = static_cast<u8>(GXTexObj_::get_bits(t.image0, 4, 20));
    d.tex[d.numTex] = addr | 0x80000000u;   // the real address (Inspect reads the pixels there); rule matching uses
                                            // the fingerprint-mapped one (pso_canon_draw)
    d.palOffset[d.numTex] = ~0u;
    const u32 f = d.texFmt[d.numTex];
    const auto& tl = g_gxState.loadedTluts[map < MaxTluts ? map : 0];
    if (!out && (f == 8 || f == 9) && tl.data != nullptr && sPsoPalettes.size() < (8u << 20)) {
      d.palOffset[d.numTex] = static_cast<u32>(sPsoPalettes.size());
      d.palFmt[d.numTex] = static_cast<u8>(tl.format);
      const u8* src = static_cast<const u8*>(tl.data);
      const u32 bytes = std::min<u32>(512, static_cast<u32>(tl.numEntries) * 2);
      sPsoPalettes.insert(sPsoPalettes.end(), src, src + bytes);
      sPsoPalettes.resize(d.palOffset[d.numTex] + 512, 0);
    }
    d.numTex++;
  }
  if (out) { *out = d; return true; }
  for (u32 i=0;i<d.numTex && i<8;++i) {
    d.sourceTex[i]=d.tex[i];
    for (auto id:pso_draw_identities(d,i))
      if ((id&0xFC000000u)==0xE0000000u) d.resourceTex[i]=id;
    if (!d.resourceTex[i]) for (auto id:pso_draw_identities(d,i))
      if (id!=d.sourceTex[i]) {d.resourceTex[i]=id;break;}
  }
  if (sPsoDraws.size() < 20000) sPsoDraws.push_back(d);
  return true;
}

ProcessResult process(const u8* data, u32 size) noexcept {
  ZoneScoped;
  ByteReader reader{{data, size}};

  while (!reader.empty()) {
    if (sPsoDepth == 0) sPsoTopOffset = g_psoChunkStart + static_cast<u32>(reader.offset());   // PSO recomp patch (Inspect)
    const u8 cmd = reader.read<u8>();
    u8 opcode = cmd & CP_OPCODE_MASK;

    switch (opcode) {
    case CP_CMD_NOP:
      continue;

    case CP_CMD_LOAD_BP_REG: {
      pso_interp_profile::Scope timing(pso_interp_profile::Registers);
      const u32 value = reader.read<u32>();
      handle_bp(value);
      if (reg_get(value, 8, 24) == GX_BP_REG_DRAWDONE) {
        return {static_cast<u32>(reader.offset()), true};
      }
      break;
    }

    case CP_CMD_LOAD_CP_REG: {
      pso_interp_profile::Scope timing(pso_interp_profile::Registers);
      const u8 addr = reader.read<u8>();
      handle_cp(addr, reader.read<u32>());
      break;
    }

    case CP_CMD_LOAD_XF_REG: {
      pso_interp_profile::Scope timing(pso_interp_profile::Registers);
      const u32 header = reader.read<u32>();
      const u32 count = ((header >> 16) & 0xFFFF) + 1;
      const u16 addr = header & 0xFFFF;
      handle_xf(addr, reader.take(count * sizeof(u32)));
      break;
    }

    case CP_CMD_LOAD_INDX_A:
    case CP_CMD_LOAD_INDX_B:
    case CP_CMD_LOAD_INDX_C:
    case CP_CMD_LOAD_INDX_D: {
      ZoneScopedN("LOAD_INDX");
      const u32 arrayType = GX_POS_MTX_ARRAY + (opcode - CP_CMD_LOAD_INDX_A) / 0x08;
      const u16 srcArrayIdx = reader.read<u16>();
      const u16 addrLen = reader.read<u16>();

      const u16 len = (addrLen >> 12) + 1;
      const u16 dstAddr = addrLen & 0x0FFF;
      auto const& array = g_gxState.arrays[arrayType];
      const u32 srcOffset = static_cast<u32>(srcArrayIdx) * array.stride;
      const u32 srcSize = static_cast<u32>(len) * sizeof(u32);
      AURORA_ASSERT(array.data != nullptr, "indexed XF load from unmapped array {}", arrayType);
      AURORA_ASSERT(srcOffset <= array.size && srcSize <= array.size - srcOffset,
                    "indexed XF load outside array {}: offset={}, size={}, array size={}", arrayType, srcOffset,
                    srcSize, array.size);
      auto const* srcData = static_cast<const u8*>(array.data) + srcOffset;
      if (!copy_xf_data(dstAddr, srcData, len, array.le ? std::endian::little : std::endian::big)) {
#ifndef NDEBUG
        Log.debug("Unimplemented indexed XF load (opcode 0x{:02X}, dstAddr=%04x)", opcode, dstAddr);
#endif
      }
      break;
    }

    case CP_CMD_CALL_DL: {
      // Call display list: 8 bytes (address + size)
      if (g_guestBase != nullptr) {
        // PSO recomp patch: a raw GameCube FIFO - run the list from guest RAM (the hardware
        // fetches it from the physical address; lists cannot nest, so the recursion is 1 deep)
        const u32 dlAddr = reader.read<u32>();
        const u32 dlSize = reader.read<u32>();
        u32 avail = 0;
        const u8* dl = guest_ptr(dlAddr, &avail);
        if (dl != nullptr && dlSize <= avail) {
          sPsoDlAddr = dlAddr;
          ++sPsoDepth;
          process(dl, dlSize);
          --sPsoDepth;
        } else {
          Log.warn("CALL_DL outside guest RAM: {:08X} +{:X}", dlAddr, dlSize);
        }
        break;
      }
      Log.warn("Ignoring nested GX_CMD_CALL_DL");
      reader.skip(8);
      break;
    }

    case CP_CMD_INVAL_VTX: {
      for (auto& array : g_gxState.arrays) {
        array.cachedRange = {};
      }
      g_gxState.dirty |= DirtyImmediates;
      break;
    }

    case GX_AURORA: {
      handle_aurora(reader);
      break;
    }

    // Draw commands: 0x80-0xBF
    case GX_DRAW_QUADS:
    case GX_DRAW_TRIANGLES:
    case GX_DRAW_TRIANGLE_STRIP:
    case GX_DRAW_TRIANGLE_FAN:
    case GX_DRAW_LINES:
    case GX_DRAW_LINE_STRIP:
    case GX_DRAW_POINTS: {
      handle_draw(cmd, reader);
      break;
    }

    default:
      // Check if it's a draw command (0x80-0xBF range)
      if (cmd >= 0x80) {
        handle_draw(cmd, reader);
      } else {
        // Hex dump surrounding bytes for debugging
        {
          const size_t pos = reader.offset();
          size_t dumpStart = (pos > 17) ? pos - 17 : 0;
          size_t dumpEnd = (pos + 16 < size) ? pos + 16 : size;
          std::string hex;
          for (size_t i = dumpStart; i < dumpEnd; i++) {
            if (i == pos - 1)
              hex += fmt::format("[{:02x}]", data[i]);
            else
              hex += fmt::format(" {:02x}", data[i]);
          }
          Log.error("  hex dump (pos {}-{}):{}", dumpStart, dumpEnd - 1, hex);
        }
        FATAL("command_processor: unknown opcode 0x{:02X} at pos {}", cmd, reader.offset() - 1);
      }
      break;
    }
  }
  return {size, false};
}

[[noreturn]] static void handle_draw_overrun(size_t totalVtxBytes, const ByteReader& reader) noexcept {
  // Hex dump around the draw command for debugging
  const size_t pos = reader.offset();
  const size_t size = reader.size();
  const u8* data = reader.data();
  size_t cmdPos = pos - 2 - 1; // opcode byte position (before vtxCount and pos++)
  size_t dumpStart = (cmdPos > 16) ? cmdPos - 16 : 0;
  size_t dumpEnd = (cmdPos + 32 < size) ? cmdPos + 32 : size;
  std::string hex;
  for (size_t i = dumpStart; i < dumpEnd; i++) {
    if (i == cmdPos)
      hex += fmt::format("[{:02x}]", data[i]);
    else
      hex += fmt::format(" {:02x}", data[i]);
  }
  Log.error("  hex dump around draw cmd (pos {}-{}):{}", dumpStart, dumpEnd - 1, hex);
  FATAL("draw vertex data overrun: need {} bytes at pos {}, have {}", totalVtxBytes, pos, reader.remaining());
}

static u32 calc_vtx_size(GXVtxFmt fmt) noexcept {
  u32 vtxSize = 0;
  const auto& vtxFmt = g_gxState.vtxFmts[fmt];
  for (int i = GX_VA_PNMTXIDX; i <= GX_VA_TEX7; ++i) {
    const auto& attrFmt = vtxFmt.attrs[i];
    switch (g_gxState.vtxDesc[i]) {
    case GX_NONE:
      break;
    case GX_DIRECT: {
      const auto attr = static_cast<GXAttr>(i);
      vtxSize += comp_type_size(attr, attrFmt.type) * comp_cnt_count(attr, attrFmt.cnt);
      break;
    }
    case GX_INDEX8:
      vtxSize += i == GX_VA_NRM && attrFmt.cnt == GX_NRM_NBT3 ? 3 : 1;
      break;
    case GX_INDEX16:
      vtxSize += i == GX_VA_NRM && attrFmt.cnt == GX_NRM_NBT3 ? 6 : 2;
      break;
    }
  }
  g_gxState.lastVtxFmt = fmt;
  g_gxState.lastVtxSize = vtxSize;
  return vtxSize;
}

static void push_gx_draw(GXPrimitive prim, GXVtxFmt fmt, u16 vtxCount, gfx::Range vertRange, gfx::Range idxRange,
                         u32 numIndices) noexcept {
  auto& state = g_gxState;
  auto& cache = sDrawCache;
  sPsoCasterLast = false;
  // PSO recomp patch (frame interpolation): key this draw; a blended present rebuilds its uniform
  {pso_interp_profile::Scope timing(pso_interp_profile::Match);
   pso_interp::key_draw(sPsoDepth > 0 ? sPsoDlAddr : 0, state.cpRegCache[0xA0], state.bpRegCache[0x94], prim, vtxCount,
                       fmt, sPsoInterpUi);}
  // Even an excluded UI draw must rebuild after a camera-corrected world draw;
  // the same GX matrix can otherwise reuse an interpolated cached uniform.
  if (pso_interp::active()) state.dirty |= DirtyUniform;

  DrawImmediateData immediates{.vtxStart = vertRange.offset, .currentPnMtx = state.currentPnMtx};
  for (int i = GX_VA_POS; i <= GX_VA_TEX7; ++i) {
    if (state.vtxDesc[i] != GX_INDEX8 && state.vtxDesc[i] != GX_INDEX16) {
      continue;
    }
    auto& array = state.arrays[i];
    if (array.cachedRange.size == 0) {
      array.cachedRange = gfx::push_storage(static_cast<const uint8_t*>(array.data), array.size);
    }
    immediates.arrayStart[i - GX_VA_POS] = array.cachedRange.offset;
  }

  const u8 lineMode = line_mode_for_prim(prim);
  const auto targetLayoutKey = gfx::get_render_target_layout().key;
  // PSO recomp (pso_light_debug.hpp): debug views and the draw survey, world draws only (perspective, depth
  // tested, not screen UI, not an offscreen pass). View 0 and no survey: nothing changes.
  const bool psoWorldDraw = state.projType != GX_ORTHOGRAPHIC && state.depthCompare && !sPsoInterpUi && !sPsoDebugFlat &&
                            !gfx::is_offscreen();
  if (state.projType != GX_ORTHOGRAPHIC) {
    ++sPsoTraceDraws;
    if (state.colorChannelConfig[0].lightingEnabled) ++sPsoTraceLit;
    if (state.depthCompare && state.depthUpdate) ++sPsoTraceDepth;
    if (pso_light_debug::g_scope == 1 && state.depthCompare && state.depthUpdate && !gfx::is_offscreen()) ++sPsoScopeDepth;
  }
  // PSO recomp (ambient occlusion, gfx/pso_post_ao.cpp): the scene's projection and viewport, from a full-size
  // perspective draw that writes depth. The pass rebuilds view space from the depth buffer with them.
  if (gfx::pso_post_aa::ao_on() && state.projType != GX_ORTHOGRAPHIC && state.depthCompare && state.depthUpdate &&
      !gfx::is_offscreen() && state.logicalViewport.width >= 600.f) {
    const auto [tw, th] = gfx::get_render_target_size();
    const auto& v = state.renderViewport;
    gfx::pso_post_aa::note_depth_draw(pso_light_debug::g_scope == 1, vtxCount);
    if (tw > 0 && th > 0 && v.width > 0.f && v.height > 0.f) {
      // The projection the depth was drawn with: under frame interpolation the zoom is blended (shader_info.cpp).
      // This tick's projection rebuilt the blended depth at the wrong field of view, and the false occlusion it
      // found darkened additive glows on every blended present (city door lights flickering in the talk camera).
      const auto proj = pso_interp::projection(state.proj);
      gfx::pso_post_aa::note_world_proj(proj.m0.x() * pso_wide_factor(), proj.m1.y(), proj.m2.z(),
                                        proj.m2.w(), v.left / tw, v.top / th, (v.left + v.width) / tw,
                                        (v.top + v.height) / th);
      // contact shadows: the scene light, from the game's light state (GAME_LIGHT_PARAMS 0x8049AAC0: the three
      // floats at +0xC are the scene light's direction in view space, pointing away from the light; GX light 0 of an
      // ordinary lit draw sits at -1e8 times it). Not GX light 0 of whatever draw comes first: an object under an
      // area light (the city tunnel's red and blue lights) carries that light instead, and shadows followed it.
      if (gfx::pso_post_aa::shadows_on()) {
        const float dx = std::bit_cast<float>(pso_ui_guest_word(0x0049AACCu)), dy = std::bit_cast<float>(pso_ui_guest_word(0x0049AAD0u)),
                    dz = std::bit_cast<float>(pso_ui_guest_word(0x0049AAD4u));
        if (std::isfinite(dx) && std::isfinite(dy) && std::isfinite(dz)) gfx::pso_post_aa::note_world_light(-dx, -dy, -dz);
      }
    }
  }
  u8 psoDebugView = psoWorldDraw ? static_cast<u8>(pso_light_debug::g_view.load(std::memory_order_relaxed)) : 0;
  // PSO recomp (modern lighting, Per-Pixel Lighting): GX channel lighting per pixel for lit world draws. Unlit draws
  // (baked scenery, UI) keep their pipelines.
  bool psoPerPixel = false;
  if (psoWorldDraw && gfx::pso_post_aa::per_pixel_light())
    for (const auto& cc : state.colorChannelConfig) psoPerPixel = psoPerPixel || cc.lightingEnabled;
  if (psoDebugView == pso_light_debug::ViewScope) psoDebugView += static_cast<u8>(pso_light_debug::g_scope);   // 6, 7, 8
  if (pso_light_debug::collecting()) {
    const auto& c0 = state.colorChannelConfig[0];
    const auto& a0 = state.colorChannelConfig[GX_ALPHA0];
    pso_light_debug::Key key;
    key.v = {u8(psoWorldDraw), u8(sPsoInterpUi || sPsoDebugFlat), u8(c0.lightingEnabled), u8(c0.matSrc == GX_SRC_VTX), u8(c0.ambSrc == GX_SRC_VTX),
             u8(u32(state.colorChannelState[0].lightMask.to_ulong()) & 0xFF), u8(c0.diffFn), u8(c0.attnFn), u8(a0.lightingEnabled),
             u8(a0.matSrc == GX_SRC_VTX), u8(state.numChans), u8(state.vtxDesc[GX_VA_NRM] != GX_NONE),
             u8(state.vtxDesc[GX_VA_CLR0] != GX_NONE), u8(state.numTexGens), u8(state.numTevStages), u8(state.blendMode),
             u8(state.blendFacSrc), u8(state.blendFacDst), u8((state.depthCompare ? 1 : 0) | (state.depthUpdate ? 2 : 0)),
             u8((u8(state.depthFunc) & 0x0F) | (u8(state.fog.type) << 4)), u8(pso_light_debug::g_scope)};
    pso_light_debug::LitSample lit{};
    const bool haveLit = psoWorldDraw && c0.lightingEnabled;
    if (haveLit) {
      const auto& l = state.lights[0];
      const auto& cs = state.colorChannelState[0];
      const float vals[18] = {l.pos.x(), l.pos.y(), l.pos.z(), l.dir.x(), l.dir.y(), l.dir.z(), l.color.x(), l.color.y(),
                              l.color.z(), l.color.w(), cs.ambColor.x(), cs.ambColor.y(), cs.ambColor.z(), cs.ambColor.w(),
                              cs.matColor.x(), cs.matColor.y(), cs.matColor.z(), cs.matColor.w()};
      std::memcpy(&lit, vals, sizeof vals);
      lit.lightMask = u32(cs.lightMask.to_ulong());
    }
    const bool haveFog = psoWorldDraw && state.fog.type != GX_FOG_NONE;
    const float fog[8] = {float(state.fog.type), state.fog.a, state.fog.b, state.fog.c, state.fog.color.x(), state.fog.color.y(),
                          state.fog.color.z(), state.fog.color.w()};
    pso_light_debug::note(key, vtxCount, haveLit ? &lit : nullptr, haveFog ? fog : nullptr);
  }
  const bool pipelineValid = cache.hasPipeline && (state.dirty & DirtyPipeline) == 0 && cache.fmt == fmt &&
                             cache.lineMode == lineMode && cache.targetLayoutKey == targetLayoutKey &&
                             cache.debugView == psoDebugView && cache.perPixel == psoPerPixel;
  if (!pipelineValid) {
    const bool hadPipeline = cache.hasPipeline;
    const auto prevSampledTextures = cache.shaderInfo.sampledTextures;
    const auto prevSampledIndTextures = cache.shaderInfo.sampledIndTextures;
    populate_pipeline_config(cache.config, prim, fmt);
    cache.config.shaderConfig.psoDebugView = psoDebugView;
    cache.debugView = psoDebugView;
    cache.config.shaderConfig.psoPerPixel = psoPerPixel;
    cache.perPixel = psoPerPixel;
    cache.shaderInfo = build_shader_info(cache.config.shaderConfig);
    cache.pipelineRef = gfx::pipeline_ref(cache.config);
    cache.targetLayoutKey = targetLayoutKey;
    cache.fmt = fmt;
    cache.lineMode = lineMode;
    cache.hasPipeline = true;
    state.dirty = (state.dirty & ~DirtyPipeline) | DirtyUniform;
    if (!hadPipeline || prevSampledTextures != cache.shaderInfo.sampledTextures ||
        prevSampledIndTextures != cache.shaderInfo.sampledIndTextures) {
      cache.bindGeneration = 0;
    }
  }

  const bool bindGroupsValid =
      (state.dirty & DirtyTextures) == 0 && cache.bindGeneration == texture::current_bind_generation();
  if (!bindGroupsValid) {
    pso_interp_profile::Scope timing(pso_interp_profile::Textures);
    const auto prevBindGroup = cache.bindGroups.textureBindGroup;
    resolve_sampled_textures(cache.shaderInfo);
    cache.bindGroups = build_bind_groups(cache.shaderInfo);
    cache.bindGeneration = texture::current_bind_generation();
    state.dirty &= ~DirtyTextures;
    // For texture_size_bias uniform
    if (cache.bindGroups.textureBindGroup != prevBindGroup) {
      state.dirty |= DirtyUniform;
    }
  }

  const bool uniformValid = (state.dirty & DirtyUniform) == 0 && cache.uniformRange.size != 0;
  if (!uniformValid) {
    cache.uniformRange = build_uniform(cache.shaderInfo);
    state.dirty &= ~DirtyUniform;
  }
  if (cache.config.shaderConfig.fogRangeEnabled) {
    const auto key = fog_range_lut_key();
    if (!cache.hasFogRange || cache.fogRangeKey != key) {
      cache.fogRange = push_fog_range_lut(key);
      cache.fogRangeKey = key;
      cache.hasFogRange = true;
    }
  }
  immediates.fogRangeBase = cache.fogRange.offset / sizeof(u32);

  state.dirty &= ~DirtyImmediates;

  uint32_t instanceCount = 1;
  if (prim == GX_LINES) {
    instanceCount = vtxCount / 2;
  } else if (prim == GX_LINESTRIP) {
    instanceCount = vtxCount - 1;
  } else if (prim == GX_POINTS) {
    instanceCount = vtxCount;
  }
  cache.lastDrawFmt = fmt;
  gfx::push_draw_command(DrawData{
      .pipeline = cache.pipelineRef,
      .vertRange = vertRange,
      .idxRange = idxRange,
      .uniformRange = cache.uniformRange,
      .immediateData = immediates,
      .vtxCount = vtxCount,
      .indexCount = numIndices,
      .instanceCount = instanceCount,
      .bindGroups = cache.bindGroups,
      .dstAlpha = state.dstAlpha,
  });
  // PSO recomp (contact shadows' caster map): what is drawn after the scenery and writes depth casts. Not the
  // scenery (scope 1), the sky (scope 2) or a stage drawn as a stage component.
  if (sPsoCasterOn && psoWorldDraw && (state.depthUpdate || sPsoGhostDepth) && lineMode == 0 && instanceCount == 1 && pso_light_debug::g_scope == 0 &&
      !sPsoStageProp && state.logicalViewport.width >= 600.f && sPsoCasterDraws.size() < PsoCasterMaxDraws) {
    if (const auto* pushed = gfx::get_last_draw_command<DrawData>()) pso_caster_record(*pushed, cache.config);
  }
  if(sPsoUiValid)gfx::pso_ui_note(sPsoUiElement,cache.uniformRange,16+(lineMode?16:0),
    pso_wide_factor_screen(),state.renderViewport.width,sPsoUiInspect,false);
}

static void handle_draw_unmerged(GXPrimitive prim, GXVtxFmt fmt, u16 vtxCount, gfx::Range vertRange) noexcept {
  ZoneScoped;
  u32 numIndices = 0;
  gfx::Range idxRange;

  if (prim != GX_TRIANGLES) {
    ZoneScopedN("build idx buffer");
    static ByteBuffer idxBuf;
    numIndices = prepare_idx_buffer(idxBuf, prim, 0, vtxCount);
    idxRange = gfx::push_indices(idxBuf.data(), idxBuf.size(), 4);
    idxBuf.clear();
  }

  push_gx_draw(prim, fmt, vtxCount, vertRange, idxRange, numIndices);
}

// PSO recomp patch: guest vertex arrays (CP 0xA0-0xAB) have no length on the hardware; grow each
// indexed array's size to cover the highest index this draw uses (all-ones = a skipped vertex, as
// in Dolphin's vertex loader). A grown array is re-uploaded (cachedRange reset).
// ---- PSO recomp: light probes (pso_probes.hpp) ----------------------------------------------------------------
// The camera-to-world matrix and the map key of this frame's scenery (read at the scenery-begin marker).
static float sPsoSceneCam[12];
static bool sPsoSceneCamOk;
static u32 sPsoSceneKey;
static unsigned sPsoSceneFrames;

// Mean colour of the texture on TEV stage 0's map (mip 0 decoded once per texture, alpha-weighted). False when
// there is none or its format is not decoded here (palette textures: which palette a map uses is not tracked).
static bool pso_texture_mean(float out[3]) noexcept {
  static std::unordered_map<uint64_t, std::array<float, 4>> cache;   // [3] = 0: not decodable
  static u32 cacheKey = 0;
  if (cacheKey != sPsoSceneKey) { cache.clear(); cacheKey = sPsoSceneKey; }
  const auto& st = g_gxState;
  if (st.numTevStages == 0) return false;
  const unsigned map = st.tevStages[0].texMapId;
  if (map >= MaxTextures) return false;
  const auto& t = st.loadedTextures[map];
  if (!t.has_data() || !t.width() || !t.height() || t.width() > 1024 || t.height() > 1024) return false;
  const auto format = t.format();
  const auto* data = static_cast<const uint8_t*>(t.data);
  uint64_t key = (uint64_t(t.image3) << 32) ^ t.image0;
  for (int i = 0; i < 16; ++i) key = (key ^ data[i]) * 1099511628211ull;
  auto it = cache.find(key);
  if (it == cache.end()) {
    std::array<float, 4> mean{0.f, 0.f, 0.f, 0.f};
    switch (format) {
    case GX_TF_I4: case GX_TF_I8: case GX_TF_IA4: case GX_TF_IA8: case GX_TF_RGB565: case GX_TF_RGB5A3: case GX_TF_RGBA8:
    case GX_TF_CMPR: {
      const auto bytes = GXGetTexBufferSize(t.width(), t.height(), GXTexFmt(format), false, 0);
      const auto pixels = gfx::convert_texture(format, t.width(), t.height(), 1, {data, bytes});
      const size_t n = size_t(t.width()) * t.height();
      if (pixels.format == wgpu::TextureFormat::RGBA8Unorm && pixels.data.size() >= n * 4) {
        double sum[3] = {0, 0, 0}, weight = 0;
        const uint8_t* px = pixels.data.data();
        const size_t step = n > 16384 ? n / 16384 : 1;   // a sample of a large texture is enough
        for (size_t i = 0; i < n; i += step) {
          const double a = px[i * 4 + 3] / 255.0;
          sum[0] += px[i * 4] * a; sum[1] += px[i * 4 + 1] * a; sum[2] += px[i * 4 + 2] * a;
          weight += a;
        }
        if (weight > 0.5) mean = {float(sum[0] / weight / 255.0), float(sum[1] / weight / 255.0), float(sum[2] / weight / 255.0), 1.f};
      }
      break;
    }
    default:
      break;
    }
    it = cache.emplace(key, mean).first;
  }
  if (it->second[3] == 0.f) return false;
  out[0] = it->second[0]; out[1] = it->second[1]; out[2] = it->second[2];
  return true;
}

// One vertex colour (GX_VA_CLR0) from its raw bytes; layouts as the WGSL fetch_* helpers in shader.cpp.
static void pso_decode_color(const u8* p, GXCompType type, bool le, float out[3]) noexcept {
  const auto u16v = [&]() { return le ? u32(p[0]) | u32(p[1]) << 8 : u32(p[0]) << 8 | u32(p[1]); };
  switch (static_cast<int>(type)) {
  case GX_RGB565: { const u32 v = u16v(); out[0] = float((v >> 11) & 31) / 31.f; out[1] = float((v >> 5) & 63) / 63.f; out[2] = float(v & 31) / 31.f; break; }
  case GX_RGBA4: { const u32 v = u16v(); out[0] = float((v >> 12) & 15) / 15.f; out[1] = float((v >> 8) & 15) / 15.f; out[2] = float((v >> 4) & 15) / 15.f; break; }
  case GX_RGBA6: { const u32 v = u32(p[0]) << 16 | u32(p[1]) << 8 | u32(p[2]); out[0] = float((v >> 18) & 63) / 63.f; out[1] = float((v >> 12) & 63) / 63.f; out[2] = float((v >> 6) & 63) / 63.f; break; }
  default: out[0] = float(p[0]) / 255.f; out[1] = float(p[1]) / 255.f; out[2] = float(p[2]) / 255.f; break;   // RGB8, RGBX8, RGBA8
  }
}

// A draw inside the scenery scope: its triangles go to the probes' mesh, in world space, with a colour each
// (vertex colour or the material register, times the texture's mean colour). Position decode as pso_inspect_record.
static void pso_capture_scenery(GXPrimitive prim, GXVtxFmt fmt, const u8* data, u16 vtxCount, u32 vtxSize) noexcept {
  const auto& st = g_gxState;
  if (!sPsoSceneCamOk || st.projType == GX_ORTHOGRAPHIC || !st.depthCompare || !st.depthUpdate || vtxCount < 3) return;
  if (prim != GX_TRIANGLES && prim != GX_TRIANGLESTRIP && prim != GX_TRIANGLEFAN && prim != GX_QUADS) return;
  const auto& vtxFmt = st.vtxFmts[fmt];
  // byte offsets of the position and colour inside a vertex (attribute order and sizes as calc_vtx_size)
  u32 off = 0, posOff = UINT32_MAX, pnOff = UINT32_MAX, clrOff = UINT32_MAX;
  for (int i = GX_VA_PNMTXIDX; i <= GX_VA_TEX7; ++i) {
    const auto desc = st.vtxDesc[i];
    if (desc == GX_NONE) continue;
    if (i == GX_VA_PNMTXIDX) pnOff = off;
    if (i == GX_VA_POS) posOff = off;
    if (i == GX_VA_CLR0) clrOff = off;
    const auto attr = static_cast<GXAttr>(i);
    const auto& af = vtxFmt.attrs[i];
    if (desc == GX_DIRECT) off += comp_type_size(attr, af.type) * comp_cnt_count(attr, af.cnt);
    else if (desc == GX_INDEX8) off += i == GX_VA_NRM && af.cnt == GX_NRM_NBT3 ? 3 : 1;
    else if (desc == GX_INDEX16) off += i == GX_VA_NRM && af.cnt == GX_NRM_NBT3 ? 6 : 2;
  }
  if (posOff == UINT32_MAX || off > vtxSize) return;
  // Captured once, done (2026-11-26, the city's inner view: every frame read every scenery draw again - its vertices
  // to world space and each triangle against the stored ones - ~13% of the FIFO thread). A draw instance is its
  // source (display list or position array, vertex count, format, primitive) placed in the world (its matrix times the
  // camera, rounded to 1/64) that brought no new triangle in three frames in a row is skipped from then on: a static
  // piece settles after its first frames; animated scenery (water, signs) keeps bringing new triangles and is read as
  // before until the moving-source rule below leaves it out - the stored mesh is the same as without the skip. The same
  // piece placed elsewhere is another instance. Draws with per-vertex matrices are always read. Cleared with the scene.
  // PSO_PROBE_CAPTURE_ONCE=0: no skip (test switch).
  static std::unordered_map<uint64_t, uint8_t> capturedInstances;   // instance -> frames in a row it brought nothing new
  static u32 capturedKey = 0;
  if (capturedKey != sPsoSceneKey) { capturedInstances.clear(); capturedKey = sPsoSceneKey; }
  static const bool captureOnce = !(std::getenv("PSO_PROBE_CAPTURE_ONCE") && std::getenv("PSO_PROBE_CAPTURE_ONCE")[0] == '0');   // test switch
  uint64_t instanceKey = 0;
  if (captureOnce && pnOff == UINT32_MAX) {
    const u32 slot = st.currentPnMtx < MaxPnMtx ? st.currentPnMtx : 0;
    const auto& pm = st.pnMtx[slot].pos;
    const float rows[3][4] = {{pm.m0[0], pm.m0[1], pm.m0[2], pm.m0[3]}, {pm.m1[0], pm.m1[1], pm.m1[2], pm.m1[3]},
                              {pm.m2[0], pm.m2[1], pm.m2[2], pm.m2[3]}};
    const float* cam = sPsoSceneCam;
    uint64_t h = (uint64_t(sPsoDepth > 0 ? sPsoDlAddr : st.cpRegCache[0xA0]) << 32) ^ (uint64_t(vtxCount) << 8) ^ uint64_t(fmt) ^
                 (uint64_t(prim) << 24);
    bool finite = true;
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 4; ++c) {   // world matrix = camera-to-world x view matrix
        float w = cam[r * 4] * rows[0][c] + cam[r * 4 + 1] * rows[1][c] + cam[r * 4 + 2] * rows[2][c] + (c == 3 ? cam[r * 4 + 3] : 0.f);
        finite = finite && std::isfinite(w);
        h = (h ^ uint64_t(int64_t(std::llround(double(w) * 64.0)))) * 0x100000001B3ull;
      }
    if (finite) {
      instanceKey = h | 1;
      if (const auto it = capturedInstances.find(instanceKey); it != capturedInstances.end() && it->second >= 3) return;
    }
  }
  const auto posDesc = st.vtxDesc[GX_VA_POS];
  const auto& pf = vtxFmt.attrs[GX_VA_POS];
  const int n = pf.cnt == GX_POS_XY ? 2 : 3;
  const u32 csize = comp_type_size(GX_VA_POS, pf.type);
  const auto clrDesc = clrOff != UINT32_MAX ? st.vtxDesc[GX_VA_CLR0] : GX_NONE;
  const auto& c0 = st.colorChannelConfig[0];
  const auto& cs = st.colorChannelState[0];
  const bool vertexColour = clrDesc != GX_NONE && c0.matSrc == GX_SRC_VTX;
  float base[3] = {cs.matColor.x(), cs.matColor.y(), cs.matColor.z()};
  if (c0.lightingEnabled) {   // lit scenery (battle stages): the ambient register plus half of light 0 stands in
    const auto& l = st.lights[0];
    const float shade[3] = {std::min(1.f, cs.ambColor.x() + 0.5f * l.color.x()), std::min(1.f, cs.ambColor.y() + 0.5f * l.color.y()),
                            std::min(1.f, cs.ambColor.z() + 0.5f * l.color.z())};
    for (int k = 0; k < 3; ++k) base[k] *= shade[k];
  }
  float tex[3] = {0.7f, 0.7f, 0.7f};   // no decodable texture: a middling grey keeps the vertex colour's hue
  pso_texture_mean(tex);

  static std::vector<float> world, colour;   // FIFO thread only
  static std::vector<u8> valid;
  world.resize(size_t(vtxCount) * 3);
  colour.resize(size_t(vtxCount) * 3);
  valid.assign(vtxCount, 0);
  for (u32 v = 0; v < vtxCount; ++v) {
    const u8* vtx = data + v * vtxSize;
    const u8* pp;
    bool le = false;
    if (posDesc == GX_DIRECT) pp = vtx + posOff;
    else {
      const u32 idx = posDesc == GX_INDEX16 ? (u32(vtx[posOff]) << 8 | vtx[posOff + 1]) : vtx[posOff];
      const auto& arr = st.arrays[GX_VA_POS];
      if (arr.data == nullptr || idx * arr.stride + csize * n > arr.size) continue;
      pp = static_cast<const u8*>(arr.data) + idx * arr.stride;
      le = arr.le;
    }
    const float x = pso_read_comp(pp, pf.type, pf.frac, le), y = pso_read_comp(pp + csize, pf.type, pf.frac, le);
    const float z = n == 3 ? pso_read_comp(pp + 2 * csize, pf.type, pf.frac, le) : 0.f;
    u32 mtx = st.currentPnMtx;
    if (pnOff != UINT32_MAX) mtx = vtx[pnOff] / 3;
    if (mtx >= MaxPnMtx) mtx = 0;
    const auto& m = st.pnMtx[mtx].pos;
    const float vx = m.m0[0] * x + m.m0[1] * y + m.m0[2] * z + m.m0[3];
    const float vy = m.m1[0] * x + m.m1[1] * y + m.m1[2] * z + m.m1[3];
    const float vz = m.m2[0] * x + m.m2[1] * y + m.m2[2] * z + m.m2[3];
    const float* cam = sPsoSceneCam;   // camera-to-world: three rows of four
    world[v * 3] = cam[0] * vx + cam[1] * vy + cam[2] * vz + cam[3];
    world[v * 3 + 1] = cam[4] * vx + cam[5] * vy + cam[6] * vz + cam[7];
    world[v * 3 + 2] = cam[8] * vx + cam[9] * vy + cam[10] * vz + cam[11];
    float c[3] = {base[0], base[1], base[2]};
    if (vertexColour) {
      const auto ctype = vtxFmt.attrs[GX_VA_CLR0].type;
      const u32 bytes = comp_type_size(GX_VA_CLR0, ctype);
      const u8* cp = nullptr;
      bool cle = false;
      if (clrDesc == GX_DIRECT) cp = vtx + clrOff;
      else {
        const u32 idx = clrDesc == GX_INDEX16 ? (u32(vtx[clrOff]) << 8 | vtx[clrOff + 1]) : vtx[clrOff];
        const auto& arr = st.arrays[GX_VA_CLR0];
        if (arr.data != nullptr && idx * arr.stride + bytes <= arr.size) { cp = static_cast<const u8*>(arr.data) + idx * arr.stride; cle = arr.le; }
      }
      if (cp) pso_decode_color(cp, ctype, cle, c);
    }
    for (int k = 0; k < 3; ++k) colour[v * 3 + k] = c[k] * tex[k];
    valid[v] = std::isfinite(world[v * 3]) && std::isfinite(world[v * 3 + 1]) && std::isfinite(world[v * 3 + 2]);
  }
  // Scenery that moves (animated parts, scrolling geometry) gives "new" triangles every frame and would grow the
  // mesh without end. A draw - told apart by its display list or position array, vertex count and format - that
  // still brings new triangles in more than 40 different frames is taken as moving and left out from then on (a
  // static piece drawn in several places can bring new triangles a few times, as the camera uncovers them).
  struct Source { u32 frame = ~0u; u32 frames = 0; };
  static std::unordered_map<uint64_t, Source> sources;
  static u32 sourcesKey = 0;
  if (sourcesKey != sPsoSceneKey) { sources.clear(); sourcesKey = sPsoSceneKey; }
  const uint64_t sourceKey = (uint64_t(sPsoDepth > 0 ? sPsoDlAddr : st.cpRegCache[0xA0]) << 32) ^ (uint64_t(vtxCount) << 8) ^ uint64_t(fmt) ^
                             (uint64_t(prim) << 24);
  auto& source = sources[sourceKey];
  if (source.frames > 40) return;
  bool added = false;
  const auto emit = [&](u32 a, u32 b, u32 c) {
    if (!valid[a] || !valid[b] || !valid[c]) return;
    const float col[3] = {(colour[a * 3] + colour[b * 3] + colour[c * 3]) / 3.f, (colour[a * 3 + 1] + colour[b * 3 + 1] + colour[c * 3 + 1]) / 3.f,
                          (colour[a * 3 + 2] + colour[b * 3 + 2] + colour[c * 3 + 2]) / 3.f};
    added = pso_probes::add_triangle(&world[a * 3], &world[b * 3], &world[c * 3], col) || added;
  };
  if (prim == GX_TRIANGLES) for (u32 v = 0; v + 2 < vtxCount; v += 3) emit(v, v + 1, v + 2);
  else if (prim == GX_QUADS) for (u32 v = 0; v + 3 < vtxCount; v += 4) { emit(v, v + 1, v + 2); emit(v + 2, v + 3, v); }
  else if (prim == GX_TRIANGLEFAN) for (u32 v = 2; v < vtxCount; ++v) emit(0, v - 1, v);
  else for (u32 v = 2; v < vtxCount; ++v) emit(v - 2, v - 1, v);
  if (added && source.frame != sPsoSceneFrames) {
    source.frame = sPsoSceneFrames;
    if (++source.frames == 41) pso_probes::g_movingVerts += vtxCount;   // from now on left out: it moves
  }
  if (instanceKey && capturedInstances.size() < (1u << 20)) {   // settled: three frames in a row with nothing new
    auto& quiet = capturedInstances[instanceKey];
    quiet = added ? 0 : uint8_t(std::min(quiet + 1, 3));
  }
}

// Probe positions from the scene's collision mesh in guest memory: a point every Cell units over each walkable
// floor face, 1 m (20 units) above it. Layout (ported consumers, port/sys/scene54.c, port/sys/math.c; loader
// port/render/zz_modkit_scene.c): owner = [0x8057C668]; at owner + 0x1C a zero-terminated list of entry pointers;
// entry + 0 = mesh; mesh = {vertex count, vertices, face count, faces}; vertex = three floats, world space; face,
// 0x24 bytes = {u16 v0, v1, v2, flags, normal (three floats), ...}. A floor: normal y above 0.7 and no wall bit
// (0x20) or pass-through bit (0x2000). A scene with fewer than 8 floor faces has placeholder collision (the 256-byte
// files of most battle stages: one flat quad): no probes, the world grid alone serves it.
static void pso_read_collision_probes() noexcept {
  const auto valid = [](u32 a) { return a >= 0x80000000u && a - 0x80000000u < g_guestSize; };
  const auto word = [](u32 a) { return pso_ui_guest_word(a & 0x1FFFFFFFu); };
  const auto f32at = [&](u32 a) { return std::bit_cast<float>(word(a)); };
  const u32 owner = word(0x8057C668u);
  if (!valid(owner)) return;
  std::vector<pso_probes::Probe> probes;
  std::unordered_set<uint64_t> cells;
  unsigned floors = 0;
  for (u32 e = 0; e < 512; ++e) {
    const u32 entry = word(owner + 0x1Cu + 4u * e);
    if (!valid(entry)) break;
    const u32 mesh = word(entry);
    if (!valid(mesh)) continue;
    const u32 nv = word(mesh), vptr = word(mesh + 4), nf = word(mesh + 8), fptr = word(mesh + 0xC);
    if (!valid(vptr) || !valid(fptr) || nv > 60000 || nf > 60000) continue;
    for (u32 f = 0; f < nf; ++f) {
      const u32 fa = fptr + f * 0x24u;
      const u32 w0 = word(fa), w1 = word(fa + 4);
      const u32 i0 = w0 >> 16, i1 = w0 & 0xFFFF, i2 = w1 >> 16, flags = w1 & 0xFFFF;
      const float ny = f32at(fa + 0xC);
      if (!(ny > 0.7f) || (flags & 0x2020u) || i0 >= nv || i1 >= nv || i2 >= nv) continue;
      ++floors;
      float p[3][3];
      const u32 idx[3] = {i0, i1, i2};
      bool ok = true;
      for (int k = 0; k < 3; ++k)
        for (int c = 0; c < 3; ++c) { p[k][c] = f32at(vptr + idx[k] * 12u + 4u * c); ok = ok && std::isfinite(p[k][c]) && std::fabs(p[k][c]) < 1e6f; }
      if (!ok) continue;
      const float minx = std::min({p[0][0], p[1][0], p[2][0]}), maxx = std::max({p[0][0], p[1][0], p[2][0]});
      const float minz = std::min({p[0][2], p[1][2], p[2][2]}), maxz = std::max({p[0][2], p[1][2], p[2][2]});
      const float det = (p[1][2] - p[2][2]) * (p[0][0] - p[2][0]) + (p[2][0] - p[1][0]) * (p[0][2] - p[2][2]);
      if (std::fabs(det) < 1e-6f || maxx - minx > 20000.f || maxz - minz > 20000.f) continue;
      const float C = pso_probes::Cell;
      for (float gx = (std::floor(minx / C) + 0.5f) * C; gx <= maxx; gx += C)
        for (float gz = (std::floor(minz / C) + 0.5f) * C; gz <= maxz; gz += C) {
          const float a = ((p[1][2] - p[2][2]) * (gx - p[2][0]) + (p[2][0] - p[1][0]) * (gz - p[2][2])) / det;
          const float b = ((p[2][2] - p[0][2]) * (gx - p[2][0]) + (p[0][0] - p[2][0]) * (gz - p[2][2])) / det;
          const float c = 1.f - a - b;
          if (a < 0.f || b < 0.f || c < 0.f) continue;
          const float y = a * p[0][1] + b * p[1][1] + c * p[2][1] + 20.f;
          const int64_t cx = std::llround(std::floor(gx / C)), cy = std::llround(std::floor(y / C)), cz = std::llround(std::floor(gz / C));
          if (!cells.insert(uint64_t(cx & 0x1FFFFF) << 42 | uint64_t(cy & 0x1FFFFF) << 21 | uint64_t(cz & 0x1FFFFF)).second) continue;
          if (probes.size() < 20000) probes.push_back({{gx, y, gz}});
        }
    }
  }
  if (floors < 8) return;   // placeholder collision
  pso_probes::set_probes(std::move(probes));
}

static void guest_fit_arrays(GXVtxFmt fmt, const u8* data, u16 vtxCount, u32 vtxSize) noexcept {
  pso_interp_profile::Scope timing(pso_interp_profile::Arrays);
  const auto& vtxFmt = g_gxState.vtxFmts[fmt];
  u32 offset = 0;
  for (int i = GX_VA_PNMTXIDX; i <= GX_VA_TEX7; ++i) {
    const auto attr = static_cast<GXAttr>(i);
    const auto& attrFmt = vtxFmt.attrs[i];
    const auto desc = g_gxState.vtxDesc[i];
    if (desc == GX_DIRECT) {
      offset += comp_type_size(attr, attrFmt.type) * comp_cnt_count(attr, attrFmt.cnt);
      continue;
    }
    if (desc != GX_INDEX8 && desc != GX_INDEX16) {
      continue;
    }
    const u32 idxBytes = desc == GX_INDEX16 ? 2 : 1;
    const u32 count = i == GX_VA_NRM && attrFmt.cnt == GX_NRM_NBT3 ? 3 : 1;
    const u32 skip = desc == GX_INDEX16 ? 0xFFFF : 0xFF;
    u32 maxIdx = 0;
    bool any = false;
    for (u32 v = 0; v < vtxCount; ++v) {
      const u8* p = data + v * vtxSize + offset;
      for (u32 k = 0; k < count; ++k, p += idxBytes) {
        const u32 idx = idxBytes == 2 ? (u32(p[0]) << 8 | p[1]) : p[0];
        if (idx != skip && (!any || idx > maxIdx)) {
          maxIdx = idx;
          any = true;
        }
      }
    }
    offset += idxBytes * count;
    auto& array = g_gxState.arrays[i];
    if (!any || array.data == nullptr) {
      continue;
    }
    const u32 elem = comp_type_size(attr, attrFmt.type) * comp_cnt_count(attr, attrFmt.cnt);
    u32 avail = 0;
    guest_ptr(static_cast<u32>(static_cast<const u8*>(array.data) - g_guestBase), &avail);
    u32 need = maxIdx * array.stride + std::max<u32>(elem, array.stride);
    need = std::min(need, avail);
    if (need > array.size) {
      // at least double: each growth re-uploads the whole array, and a model drawn strip by strip
      // with rising indices otherwise uploads it once per draw (Amplum Umbra: 4841 uploads, 77 MiB
      // in one frame, overflowing the 64 MiB storage buffer -> later draws read offset 0 = garbage)
      array.size = std::min(std::max(need, array.size * 2), avail);
      array.cachedRange = {};
      g_gxState.dirty |= DirtyImmediates;
    }
  }
}

// PSO recomp patch (widescreen): does this draw sample a full-width screen copy made in widescreen
// (CopyTextureRef::wideF < 1) through a plain texcoord (no texture matrix)? Such a 2D quad is a whole-screen
// post effect (zoom / motion blur: Gx_Setup2DTexturedBlendState 0x800321B0 draws the frame copy over 640x480 plus
// a margin with uv 0..1); centred it would squeeze the wide picture into the middle 4:3, stretched it lines up.
static bool pso_samples_wide_copy_direct() noexcept {
  for (u32 s = 0; s < g_gxState.numTevStages && s < MaxTevStages; ++s) {
    const auto& st = g_gxState.tevStages[s];
    if (st.texMapId == GX_TEXMAP_NULL || st.texCoordId == GX_TEXCOORD_NULL) continue;
    const u32 map = st.texMapId & 7, tc = st.texCoordId;
    if (map >= MaxTextures || tc >= MaxTexCoord) continue;
    const auto it = g_gxState.copyTextures.find(g_gxState.loadedTextures[map].data);
    if (it == g_gxState.copyTextures.end() || it->second.wideF >= 1.f) continue;
    if (g_gxState.tcgs[tc].mtx == GX_IDENTITY) return true;
  }
  return false;
}

// PSO recomp patch (widescreen): a 2D tile that samples a widescreen screen copy at (about) its own screen position.
// The final boss's entrance distortion (play_1029_145712.q4) redraws the frame copy (80886A60, 640x480 RGB565) as a
// grid of ~6x6 tiles, each offset a little; centred, the warped picture stays locked into the middle 4:3. Its draws
// are not strict screen UI, so anchor rules never reach them. A tile showing another part of the copy (a thumbnail)
// does not qualify.
static bool pso_samples_wide_copy_in_place(const PsoInspectDraw& m, float lw, float lh) noexcept {
  if (!m.hasUv || lw <= 0.f || lh <= 0.f || !pso_samples_wide_copy_direct()) return false;
  constexpr float tol = 0.08f;   // the distortion's offset, in shares of the screen
  return std::fabs(m.u0 - m.x0 / lw) <= tol && std::fabs(m.u1 - m.x1 / lw) <= tol &&
         std::fabs(m.v0 - m.y0 / lh) <= tol && std::fabs(m.v1 - m.y1 / lh) <= tol;
}

static u32 pso_ui_guest_word(u32 offset) noexcept {
  if(!g_guestBase||g_guestSize<offset+4)return 0;
  const auto* p=g_guestBase+offset;
  return (u32(p[0])<<24)|(u32(p[1])<<16)|(u32(p[2])<<8)|u32(p[3]);
}
static bool pso_credits_overlay() noexcept {
  return gx::ui_layout::credits_overlay_draw(pso_ui_guest_word(0x00496520u),
      pso_ui_guest_word(0x0057CB84u),pso_ui_guest_word(0x0057A740u),g_guestBase!=nullptr,sPsoStrictUi);
}

static bool pso_manga_overlay() noexcept {
  if(!g_guestBase||!sPsoStrictUi)return false;
  // r13-0x4220: owned exclusively by IllustDemo_CreatePackage (80295508),
  // released and zeroed by 802954C0 from both illustration destructors.
  const u32 package=pso_ui_guest_word(0x0057DD00u);
  const u32 offset=package-0x80000000u;
  const u32 vtable=package>=0x80000000u&&uint64_t(offset)+0x1cu<=g_guestSize?
    pso_ui_guest_word(offset+0x18u):0;
  return gx::ui_layout::manga_overlay_draw(true,true,package,vtable,static_cast<u32>(g_guestSize));
}
// An explicit rule with an exact rectangle outranks the illust_demo Center policy above; the draw then takes the
// normal rule path. The tutorial (scene 24) runs under that package, and its 3x3 backdrop of 256x256 tiles needs
// Stretch (scene 0x18 rows in pso_overlay.cpp kImportedRules; play_1111_204917.q1). Rules without `exact` never
// override it, so the manga cutscenes keep their Center layout.
static bool pso_manga_rule_exception(const PsoInspectDraw& m,bool manual) noexcept {
  if(!manual)return false;
  const PsoWsRule* rule=pso_rule_match(m);
  return rule&&rule->exact;
}

static void draw_prim(GXPrimitive prim, GXVtxFmt fmt, u16 vtxCount, ByteReader& reader) noexcept {
  pso_shadow::begin_draw();
  pso_ui_interp::reset_draw();
  ZoneScoped;
  sPsoUiValid=false;sPsoUiInspect=~0u;
  bool uiNoclip=false;
  u32 vtxSize;
  if (g_gxState.lastVtxFmt == fmt)
    LIKELY { vtxSize = g_gxState.lastVtxSize; }
  else
    UNLIKELY { vtxSize = calc_vtx_size(fmt); }

  u32 totalVtxBytes = vtxCount * vtxSize;
  if (totalVtxBytes > reader.remaining())
    UNLIKELY { handle_draw_overrun(totalVtxBytes, reader); }
  pso_interp::note_vertices(reader.data() + reader.offset(), totalVtxBytes);   // PSO recomp patch (frame interpolation)
  if (g_guestBase != nullptr) {
    guest_fit_arrays(fmt, reader.data() + reader.offset(), vtxCount, vtxSize);
  }
  // Interpolation classification, widescreen layout and snapshots ask about
  // the same original vertices/state. Repeats of an interpolation tick can also
  // reuse immutable measurements after an exact input comparison. GPU staging,
  // blending and layout still run afresh. Inspect keeps its palette capture path.
  static const bool reuseMeasurement=!(std::getenv("PSO_INTERP_MEASURE_CACHE")&&std::getenv("PSO_INTERP_MEASURE_CACHE")[0]=='0');
  static const bool verifyMeasurement=std::getenv("PSO_INTERP_MEASURE_VERIFY")!=nullptr;
  PsoInspectDraw nativeMeasurement{};bool haveMeasurement=false,measurementValid=false,measuredScreen=false;
  const bool tickCache=reuseMeasurement&&!sPsoInspect&&sPsoTickMeasurements.enabled();
  size_t measurementSlot=0;bool haveMeasurementSlot=false;
  static pso_measure_cache::Key measurementKey;
  static const bool verifyTick=std::getenv("PSO_INTERP_TICK_MEASURE_VERIFY")!=nullptr;
  auto measure=[&](PsoInspectDraw& out,bool* screen=nullptr){
    if(!reuseMeasurement||sPsoInspect)return pso_inspect_record(fmt,reader.data()+reader.offset(),vtxCount,vtxSize,&out,screen);
    if(!haveMeasurement){
      const bool eligible=tickCache&&pso_measure_cache::key_for(measurementKey,g_gxState,g_guestBase,g_guestSize,
        fmt,reader.data()+reader.offset(),totalVtxBytes,vtxCount,vtxSize,sPsoTopOffset,sPsoDepth?sPsoDlAddr:0);
      if(eligible&&!haveMeasurementSlot){measurementSlot=sPsoTickMeasurements.next();haveMeasurementSlot=true;}
      const auto* cached=eligible?sPsoTickMeasurements.find(measurementSlot,measurementKey):nullptr;
      if(cached){
        nativeMeasurement=cached->draw;measuredScreen=cached->screen;measurementValid=true;
        sPsoStrictUi=cached->strict;sPsoUiMatrix=cached->matrix;sPsoUiDepth=cached->depth;sPsoUiViewZ=cached->viewZ;
        if(verifyTick){
          PsoInspectDraw check{};bool checkScreen=false;
          const bool valid=pso_inspect_record(fmt,reader.data()+reader.offset(),vtxCount,vtxSize,&check,&checkScreen);
          AURORA_ASSERT(valid&&checkScreen==cached->screen&&sPsoStrictUi==cached->strict&&
            sPsoUiMatrix==cached->matrix&&sPsoUiDepth==cached->depth&&sPsoUiViewZ==cached->viewZ&&
            std::memcmp(&check,&cached->draw,sizeof(check))==0,"Tick measurement differs from native calculation");
          static uint64_t checks=0;
          if(++checks%100000==0){std::fprintf(stdout,"  [tick-measure] verified=%llu mismatches=0\n",(unsigned long long)checks);std::fflush(stdout);}
        }
      }else{
        measurementValid=pso_inspect_record(fmt,reader.data()+reader.offset(),vtxCount,vtxSize,&nativeMeasurement,&measuredScreen);
      }
      // Collapsing menu animations can contain singular/NaN transforms. Keep
      // the original path for failed or nonfinite measurements.
      haveMeasurement=measurementValid&&std::isfinite(sPsoUiDepth)&&std::isfinite(sPsoUiViewZ);
      if(eligible&&!cached&&haveMeasurement)
        sPsoTickMeasurements.store(measurementSlot,measurementKey,{nativeMeasurement,measuredScreen,sPsoStrictUi,sPsoUiMatrix,sPsoUiDepth,sPsoUiViewZ});
    }else if(verifyMeasurement){
      PsoInspectDraw check{};bool screen=false;
      const bool strict=sPsoStrictUi;const auto matrix=sPsoUiMatrix;
      const float depth=sPsoUiDepth,viewZ=sPsoUiViewZ;
      const bool valid=pso_inspect_record(fmt,reader.data()+reader.offset(),vtxCount,vtxSize,&check,&screen);
      AURORA_ASSERT(valid==measurementValid&&screen==measuredScreen&&strict==sPsoStrictUi&&matrix==sPsoUiMatrix&&
        depth==sPsoUiDepth&&viewZ==sPsoUiViewZ&&(!valid||std::memcmp(&check,&nativeMeasurement,sizeof(check))==0),
        "Draw-local UI measurement differs from uncached result");
      static uint64_t checks=0;
      if(++checks%100000==0)std::fprintf(stdout,"  [measure-cache] verified=%llu mismatches=0\n",(unsigned long long)checks);
    }
    out=nativeMeasurement;if(screen)*screen=measuredScreen;return measurementValid;
  };
  sPsoInterpUi = false;
  if (pso_interp::active()) {
    PsoInspectDraw measured{};
    measure(measured,&sPsoInterpUi);
    sPsoInterpBox={measured.x0,measured.y0,measured.x1,measured.y1};
  }
  pso_interp::g_screenUi = sPsoInterpUi;   // this draw's classification, also for the vertex blending below
  {   // PSO recomp patch (widescreen): per-draw anchor. An untextured 2D quad spanning the game's whole width
      // (cutscene letterbox bars, fades, flashes) is stretched across the window; textured 2D draws follow the
      // anchor rules; everything else stays centred.
    int anchor = PsoAnchorCenter;
    float scale = 1.f, pivX = 0.f, pivY = 0.f;
    bool noclip = false;
    bool hidden = false;
    float offPct = 0.f;
    int pivotMode = 1;
    if (g_psoWidescreen && pso_wide_factor_screen() != 1.f) {
      PsoInspectDraw m{};
      const float lw = static_cast<float>(logical_fb_size().x);
      const bool measured = measure(m);
      const bool automatic=sPsoAutomatic.load(std::memory_order_relaxed);
      const bool strictUi=sPsoStrictUi;
      if(static FILE* probe=std::getenv("PSO_UI_LAYOUT_PROBE")?std::fopen(std::getenv("PSO_UI_LAYOUT_PROBE"),"w"):nullptr;probe){
        static std::unordered_set<uint64_t> seen;
        const auto& p=g_gxState.pnMtx[sPsoUiMatrix].pos;float sx=p.m0[0];uint32_t bits;std::memcpy(&bits,&sx,4);uint64_t key=(uint64_t(m.tex[0])<<32)|bits;
        if(measured&&m.ortho&&seen.size()<512&&seen.insert(key).second){
          std::fprintf(probe,"auto %d strict %d ortho %u tex %08X rect %.1f %.1f %.1f %.1f matrix %.6f %.6f %.6f / %.6f %.6f %.6f / %.6f %.6f f %.4f z %.5f depthtest %d func %d\n",automatic,strictUi,m.ortho,m.tex[0],m.x0,m.y0,m.x1,m.y1,p.m0[0],p.m0[3],p.m0[1],p.m1[1],p.m1[3],p.m1[0],p.m2[2],p.m2[3],pso_wide_factor_screen(),sPsoUiViewZ,g_gxState.depthCompare,g_gxState.depthFunc);std::fflush(probe);}
      }
      const gx::ui_layout::Rect typingBox{m.x0,m.y0,m.x1,m.y1};
      const bool typingField=measured&&m.ortho&&gx::ui_layout::typing_field_draw(typingBox,vtxCount,
        m.texW[0],m.texH[0],m.texFmt[0],m.hasUv,m.u0,m.v0,m.u1,m.v1);
      if(typingField&&sPsoTypingFields.size()<16)sPsoTypingFields.push_back(typingBox);
      const bool typingCaret=measured&&strictUi&&!m.numTex&&std::any_of(sPsoTypingFields.begin(),sPsoTypingFields.end(),
        [&](const auto& field){return gx::ui_layout::typing_caret_draw(field,typingBox);});
      const bool typingPaint=measured&&m.ortho&&!m.numTex&&gx::ui_layout::typing_paint_draw(!sPsoTypingFields.empty(),
        g_gxState.depthCompare&&g_gxState.depthFunc==GX_LEQUAL,
        g_gxState.blendMode==GX_BM_NONE&&g_gxState.colorUpdate,typingBox,lw,static_cast<float>(logical_fb_size().y));
      const bool typingOwned=typingField||typingCaret||typingPaint;
      if(typingOwned)if(static FILE* audit=std::getenv("PSO_TYPING_UI_LOG")?std::fopen(std::getenv("PSO_TYPING_UI_LOG"),"w"):nullptr;audit){
        std::fprintf(audit,"%s rect %.3f %.3f %.3f %.3f -> Center\n",typingField?"field":typingCaret?"mask":"paint",m.x0,m.y0,m.x1,m.y1);std::fflush(audit);
      }
      const bool manual=sPsoHasManualRules.load(std::memory_order_relaxed);
      if (measured && m.ortho != 0 && (manual || sPsoInspect))
        for (u32 i=0;i<m.numTex && i<8;++i) {
          m.sourceTex[i]=m.tex[i];
          const auto& ids=pso_tex_identities(m.tex[i],m.texW[i],m.texH[i],m.texFmt[i]);
          m.tex[i]=ids.front();
          for(auto id:ids)if((id&0xFC000000u)==0xE0000000u)m.resourceTex[i]=id;
        }
      if (measured && manual) pso_marker_note(m);
      if (measured && m.ortho != 0) {
        const auto& popupVp=g_gxState.logicalViewport;
        const float popupDepth=(g_gxState.depthFunc==GX_GREATER||g_gxState.depthFunc==GX_GEQUAL)?-sPsoUiDepth:sPsoUiDepth;
        const gx::ui_layout::Rect popupBox{(m.x0-popupVp.left)*640/popupVp.width,(m.y0-popupVp.top)*480/popupVp.height,
          (m.x1-popupVp.left)*640/popupVp.width,(m.y1-popupVp.top)*480/popupVp.height};
        const bool hpPopup=strictUi&&gx::ui_layout::hp_popup_draw(popupBox,m.texW[0],m.texH[0],m.texFmt[0],
          m.hasUv,m.u0,m.v0,m.u1,m.v1,popupDepth);
        // PSO_HP_POPUP_LOG also writes <file>.miss: draws of the popup's glyph cells that were not taken as a popup
        // (their plane, strict UI flag), to find a popup that falls to the generic layout
        if(!hpPopup&&m.texFmt[0]==14&&m.hasUv&&((m.texW[0]==256&&m.texH[0]==256&&(std::fabs(m.v0-.4727f)<.003f||std::fabs(m.v0-.5742f)<.003f))||
           (m.texW[0]==256&&std::fabs(m.u1-.25f)<.003f&&std::fabs(m.v1-.1016f)<.003f)||(m.texW[0]==128&&std::fabs(m.u1-.7266f)<.003f)))
          if(static FILE* miss=std::getenv("PSO_HP_POPUP_LOG")?std::fopen((std::string(std::getenv("PSO_HP_POPUP_LOG"))+".miss").c_str(),"w"):nullptr;miss){
            std::fprintf(miss,"tex %08X %ux%u rect %.3f %.3f %.3f %.3f uv %.6f %.6f %.6f %.6f depth %.9g strict %d -> not a popup\n",
              m.tex[0],m.texW[0],m.texH[0],popupBox.x0,popupBox.y0,popupBox.x1,popupBox.y1,m.u0,m.v0,m.u1,m.v1,popupDepth,int(strictUi));
            std::fflush(miss);
          }
        const float px = lw / 640.f;   // one 640x480 unit in logical pixels
        if (!automatic && m.numTex == 0 && m.x1 <= 8.f * px && m.y1 <= 8.f * px) {
          // an untextured speck in the picture's top-left corner (the ending credits draw a 2x2 white quad at (1,1)
          // that a TV's overscan hid): not drawn
          hidden = true;
        } else if(hpPopup){
          // The complete damage/healing popup owns its original screen position.
          // Resolve before imported position rules and keep every animated copy
          // out of container grouping, including the HP word as well as +/-digits.
          anchor=PsoAnchorCenter;
          if(static FILE* audit=std::getenv("PSO_HP_POPUP_LOG")?std::fopen(std::getenv("PSO_HP_POPUP_LOG"),"w"):nullptr;audit){
            std::fprintf(audit,"tex %08X rect %.3f %.3f %.3f %.3f uv %.6f %.6f %.6f %.6f depth %.9g anchor 0\n",
              m.tex[0],popupBox.x0,popupBox.y0,popupBox.x1,popupBox.y1,m.u0,m.v0,m.u1,m.v1,popupDepth);std::fflush(audit);
          }
        } else if(strictUi&&gx::ui_layout::tutorial_artwork_draw(pso_ui_guest_word(0x00496520u),vtxCount,
                    m.texW[0],m.texH[0],m.texFmt[0],m.hasUv,m.u0,m.v0,m.u1,m.v1)){
          // Independent scene artwork: closing dialogue/menu containers cannot
          // change its anchor, and positional imported rules cannot supersede it.
          anchor=PsoAnchorCenter;
          if(static FILE* audit=std::getenv("PSO_TUTORIAL_ART_LOG")?std::fopen(std::getenv("PSO_TUTORIAL_ART_LOG"),"w"):nullptr;audit){
            std::fprintf(audit,"tex %08X rect %.3f %.3f %.3f %.3f uv %.6f %.6f %.6f %.6f anchor 0\n",
              m.tex[0],m.x0,m.y0,m.x1,m.y1,m.u0,m.v0,m.u1,m.v1);std::fflush(audit);
          }
        } else if(typingOwned){
          anchor=PsoAnchorCenter;
        } else if (gx::ui_layout::stretch_solid_draw(automatic,strictUi,m.ortho!=0,m.numTex,
                     {m.x0,m.y0,m.x1,m.y1},lw,static_cast<float>(logical_fb_size().y))) {
          // Solid fades/bars are a global screen-effect exception, independent
          // of the textured-layout policy and title/manual-rule selection.
          anchor = PsoAnchorStretch;
        } else if (m.x0 <= lw * 0.025f && m.x1 >= lw * 0.975f && pso_samples_wide_copy_direct()) {
          anchor = PsoAnchorStretch;   // whole-screen copy drawn back (blur): over the whole window
          pso_interp::g_screenCopySeen = true;
          if(static FILE* audit=std::getenv("PSO_SCREEN_COPY_LOG")?std::fopen(std::getenv("PSO_SCREEN_COPY_LOG"),"w"):nullptr;audit){
            std::fprintf(audit,"copy-back tex %08X %ux%u rect %.3f %.3f %.3f %.3f uv %.6f %.6f %.6f %.6f lw %.1f vtx %u vp %.2f %.2f %.2f %.2f sc %d %d %d %d\n",
              m.tex[0],m.texW[0],m.texH[0],m.x0,m.y0,m.x1,m.y1,m.u0,m.v0,m.u1,m.v1,lw,m.vtxCount,
              g_gxState.logicalViewport.left,g_gxState.logicalViewport.top,g_gxState.logicalViewport.width,
              g_gxState.logicalViewport.height,g_gxState.logicalScissor.x,g_gxState.logicalScissor.y,
              g_gxState.logicalScissor.width,g_gxState.logicalScissor.height);std::fflush(audit);
          }
        } else if (pso_samples_wide_copy_in_place(m, lw, static_cast<float>(logical_fb_size().y))) {
          anchor = PsoAnchorStretch;   // the same, as a grid of distorted tiles
          pso_interp::g_screenCopySeen = true;
        } else if(pso_manga_overlay()&&!pso_manga_rule_exception(m,manual)) {
          // Every strict2D illustration overlay shares the original 4:3 layout,
          // including panels and later-pass text. Solid screen effects above
          // retain Stretch; world sprites never enter this path.
          anchor = PsoAnchorCenter;
          if(static FILE* audit=std::getenv("PSO_MANGA_UI_LOG")?std::fopen(std::getenv("PSO_MANGA_UI_LOG"),"w"):nullptr;audit){
            std::fprintf(audit,"manga tex %08X rect %.3f %.3f %.3f %.3f -> Center\n",m.tex[0],m.x0,m.y0,m.x1,m.y1);
            std::fflush(audit);
          }
        } else if(pso_credits_overlay()) {
          // Scroll position and atlas changes cannot alter the credits anchor.
          // Movie frames use host memory and are excluded; solid fades above
          // retain Stretch. This is independent of automatic container grouping.
          anchor = PsoAnchorLeft;
        } else {
          const PsoWsRule* hit = manual&&(!automatic||strictUi) ? pso_rule_match(m) : nullptr;
          const bool deferredRule=hit&&hit->anchor>=0&&hit->anchor<=3&&hit->scale==1.f&&
            hit->offset==0.f&&!hit->noclip&&!hit->hidden;
          if(automatic&&strictUi&&(!hit||deferredRule) && prim!=GX_POINTS) {
            // Viewport/scissor distinguish adjacency contexts; nested text can
            // still inherit a container even when it has a tighter scissor.
            uint64_t context=1469598103934665603ull;
            const auto& vp=g_gxState.logicalViewport;
            const float values[]={vp.left,vp.top,vp.width,vp.height};
            for(float value:values){uint32_t bits;std::memcpy(&bits,&value,4);context=(context^bits)*1099511628211ull;}
            for(unsigned row=0;row<4;row++)for(unsigned col=0;col<4;col++){
              float value=g_gxState.proj[row][col];uint32_t bits;std::memcpy(&bits,&value,4);context=(context^bits)*1099511628211ull;
            }
            float depth=sPsoUiDepth;
            if(g_gxState.depthFunc==GX_GREATER||g_gxState.depthFunc==GX_GEQUAL)depth=-depth;
            sPsoUiElement={{(m.x0-vp.left)*640/vp.width,(m.y0-vp.top)*480/vp.height,
                           (m.x1-vp.left)*640/vp.width,(m.y1-vp.top)*480/vp.height},context,m.tex[0],depth};
            sPsoUiElement.tutorialBackground=gx::ui_layout::tutorial_background_draw(m.tex[0],m.texW[0],m.texH[0],
              m.texFmt[0],m.hasUv,m.u0,m.v0,m.u1,m.v1);
            sPsoUiElement.wordSelectNext=gx::ui_layout::word_select_next_draw(vtxCount,m.texW[0],m.texH[0],
              m.texFmt[0],m.hasUv,m.u0,m.v0,m.u1,m.v1);
            // Shared PAL execution ABI: capture the scene on this strict2D draw,
            // so deferred layout does not read a later scene after a transition.
            constexpr u32 sceneOffset=0x00496520u;
            u32 scene=0;
            if(g_guestBase&&g_guestSize>=sceneOffset+4){const auto* p=g_guestBase+sceneOffset;
              scene=(u32(p[0])<<24)|(u32(p[1])<<16)|(u32(p[2])<<8)|u32(p[3]);}
            sPsoUiElement.deckEditor=gx::ui_layout::deck_editor_scene(scene);
            sPsoUiElement.deckNameField=gx::ui_layout::deck_widget_draw(scene,sPsoUiElement.box,vtxCount,
                m.texW[0],m.texH[0],m.texFmt[0],m.hasUv,m.u0,m.v0,m.u1,m.v1,true);
            sPsoUiElement.deckMenuPanel=gx::ui_layout::deck_widget_draw(scene,sPsoUiElement.box,vtxCount,
                m.texW[0],m.texH[0],m.texFmt[0],m.hasUv,m.u0,m.v0,m.u1,m.v1,false);
            sPsoUiElement.deckPortrait=gx::ui_layout::deck_character_image(scene,sPsoUiElement.box,vtxCount,
                m.texW[0],m.texH[0],m.texFmt[0],m.hasUv,m.u0,m.v0,m.u1,m.v1,false);
            sPsoUiElement.deckArtwork=gx::ui_layout::deck_character_image(scene,sPsoUiElement.box,vtxCount,
                m.texW[0],m.texH[0],m.texFmt[0],m.hasUv,m.u0,m.v0,m.u1,m.v1,true);
            sPsoUiElement.deckAnimatedTile=gx::ui_layout::deck_animated_tile(scene,sPsoUiElement.box,vtxCount,
                m.texW[0],m.texH[0],m.texFmt[0],m.hasUv,m.u0,m.v0,m.u1,m.v1);
            sPsoUiElement.battleBar=gx::ui_layout::battle_bar_draw(sPsoUiElement.box,m.texFmt[0],m.hasUv,m.u0,m.v0,m.u1,m.v1);
            sPsoUiElement.chatBubble=gx::ui_layout::chat_bubble_draw(m.hasUv,m.u0,m.v0,m.u1,m.v1);
            sPsoUiElement.statPanel=gx::ui_layout::stat_panel_draw(sPsoUiElement.box,m.hasUv,m.u0,m.v0,m.u1,m.v1);
            sPsoUiElement.combatPanel=gx::ui_layout::combat_panel_draw(sPsoUiElement.box,m.texW[0],m.texH[0],m.texFmt[0],m.hasUv,m.u0,m.v0,m.u1,m.v1);
            sPsoUiElement.abilityTile=gx::ui_layout::ability_tile_draw(sPsoUiElement.box,m.texW[0],m.texH[0],m.texFmt[0],m.hasUv,m.u0,m.v0,m.u1,m.v1);
            sPsoUiElement.hintTicker=gx::ui_layout::hint_ticker_draw(sPsoUiElement.box,m.hasUv,m.u0,m.v0,m.u1,m.v1);
            sPsoUiElement.worldHpBar=gx::ui_layout::world_hp_bar_draw(sPsoUiElement.box,m.hasUv,m.u0,m.v0,m.u1,m.v1);
            sPsoUiElement.smallFontGlyph=gx::ui_layout::small_font_glyph(sPsoUiElement.box,m.texW[0],m.texH[0],m.texFmt[0],m.hasUv,m.v0,m.v1)||
              gx::ui_layout::voice_talk_icon(m.sourceTex[0]?m.sourceTex[0]:m.tex[0],m.texW[0],m.texH[0],m.texFmt[0]);
            sPsoUiElement.battleCard=gx::ui_layout::battle_card_draw(sPsoUiElement.box,m.texW[0],m.texH[0],m.texFmt[0],m.hasUv,m.u0,m.v0,m.u1,m.v1);
            sPsoUiElement.fieldSlot=gx::ui_layout::field_slot_draw(sPsoUiElement.box,m.texW[0],m.texH[0],m.texFmt[0],m.hasUv,m.u0,m.v0,m.u1,m.v1);
            sPsoUiElement.exLabel=gx::ui_layout::ex_label_draw(m.texW[0],m.texH[0],m.texFmt[0],m.hasUv,m.u0,m.v0,m.v1);
            sPsoUiElement.sideCard=gx::ui_layout::side_card_draw(sPsoUiElement.box,m.texW[0],m.texH[0],m.texFmt[0],m.hasUv,m.u0,m.v0,m.u1,m.v1);
            sPsoUiElement.columnHpBar=gx::ui_layout::column_hp_bar_draw(sPsoUiElement.box,m.texW[0],m.texH[0],m.texFmt[0],m.hasUv,m.u0,m.v0,m.u1,m.v1);
            sPsoUiElement.cursorCorner=gx::ui_layout::cursor_corner_draw(sPsoUiElement.box,m.texW[0],m.texH[0],m.texFmt[0],m.hasUv,m.u0,m.v0,m.u1,m.v1);
            sPsoUiElement.playerTag=gx::ui_layout::player_tag_draw(sPsoUiElement.box,m.texW[0],m.texH[0],m.texFmt[0],m.hasUv,m.u0,m.v0,m.u1,m.v1);
            sPsoUiElement.ruleAnchor=deferredRule?hit->anchor:-1;
            sPsoUiElement.compressedArtwork=m.hasUv&&m.texFmt[0]==14;
            auto near=[](float a,float b){return std::fabs(a-b)<=1.f/512;};
            const bool atlas=m.hasUv&&m.texW[0]==256&&m.texH[0]==256&&m.texFmt[0]==14;
            sPsoUiElement.resultRows=atlas&&near(m.u0,.0020f)&&near(m.v0,.8379f)&&near(m.u1,.5273f)&&near(m.v1,1);
            sPsoUiElement.chartEdge=atlas&&near(m.u0,.0020f)&&near(m.v0,.7520f)&&near(m.u1,.25f)&&near(m.v1,1);
            sPsoUiElement.chartSeparator=atlas&&near(m.u0,.0020f)&&near(m.v0,.6152f)&&near(m.u1,.5859f)&&near(m.v1,.6289f);
            sPsoUiElement.playerNamePanel=gx::ui_layout::player_name_panel(sPsoUiElement.box,vtxCount,
                m.texW[0],m.texH[0],m.texFmt[0],m.hasUv,m.u0,m.v0,m.u1,m.v1);
            sPsoUiElement.centralMenuIcon=gx::ui_layout::central_menu_icon(sPsoUiElement.box,vtxCount,
                m.texW[0],m.texH[0],m.texFmt[0],m.hasUv,m.u0,m.v0,m.u1,m.v1);
            sPsoUiElement.font=m.texW[0]==256&&m.texH[0]==256&&m.texFmt[0]==8;
            sPsoUiElement.deckPart=gx::ui_layout::deck_editor_part(scene,sPsoUiElement.box,vtxCount,
              m.texW[0],m.texH[0],m.texFmt[0],m.hasUv,m.u0,m.v0,m.u1,m.v1);
            uint64_t clip=1469598103934665603ull;
            const auto& sc=g_gxState.logicalScissor;
            for(int32_t value:{sc.x,sc.y,sc.width,sc.height})clip=(clip^static_cast<uint32_t>(value))*1099511628211ull;
            sPsoUiElement.clip=clip;
              sPsoUiElement.depthOrdered=g_gxState.depthCompare&&g_gxState.depthFunc!=GX_ALWAYS;
            sPsoUiValid=true;
          }
          if (static FILE* mlog = std::getenv("PSO_MATCH_LOG") ? std::fopen(std::getenv("PSO_MATCH_LOG"), "w") : nullptr;
              mlog) {   // debug: each texture + rectangle once, with the rule it got
            static std::unordered_set<u64> seen;
            const u64 key = (static_cast<u64>(m.tex[0]) << 32) ^ (static_cast<u64>(static_cast<int>(m.x0)) << 20) ^
                            (static_cast<u64>(static_cast<int>(m.y0)) << 10) ^ static_cast<u64>(static_cast<int>(m.x1)) ^
                            (static_cast<u64>(hit ? hit->anchor + 1 : 0) << 60);   // and again when its rule changes
            if (seen.insert(key).second) {
              std::fprintf(mlog, "%08X rect %.0f,%.0f-%.0f,%.0f uv %.3f,%.3f -> %s anchor %d\n", m.tex[0], m.x0, m.y0, m.x1,
                           m.y1, m.u0, m.v0, hit ? "rule" : "none", hit ? hit->anchor : -1);
              std::fflush(mlog);
            }
          }
          if (const PsoWsRule* r = hit) {
            // Optional audit: identify complete winning exceptions, including UV
            // and marker constraints, rather than guessing from scene families.
            if (static FILE* audit=std::getenv("PSO_RULE_AUDIT")?std::fopen(std::getenv("PSO_RULE_AUDIT"),"w"):nullptr; audit) {
              static std::unordered_set<std::string> seen;
              const std::string bytes(reinterpret_cast<const char*>(r),sizeof(*r));
              if(seen.insert(bytes).second) {
                for(unsigned char c:bytes)std::fprintf(audit,"%02x",c);
                std::fprintf(audit,"\n");std::fflush(audit);
              }
            }
            anchor = sPsoUiValid?PsoAnchorCenter:r->anchor; // deferred simple rules are transformed once, after ownership
            noclip = r->noclip != 0;
            hidden = r->hidden != 0;
            offPct = r->offset;
            pivotMode = r->pivot;
            if (r->scale > 0.f && r->scale != 1.f) {
              scale = r->scale;
              if (r->pivot == 1) {   // the element's centre, back into clip space (inverse of the Inspect mapping)
                const auto& vp = g_gxState.logicalViewport;
                if (vp.width > 0.f && vp.height > 0.f) {
                  pivX = ((m.x0 + m.x1) * 0.5f - vp.left) / vp.width * 2.f - 1.f;
                  pivY = 1.f - ((m.y0 + m.y1) * 0.5f - vp.top) / vp.height * 2.f;
                }
              }
            }
          }
        }
      }
    }
    {   // no clip: whole-window viewport + scissor for this draw; the projection maps its own viewport back
      uiNoclip=noclip;
      static bool sNoclipOn = false;
      float nsx = 1.f, nsy = 1.f, nox = 0.f, noy = 0.f;
      if (noclip) {
        const auto [tw, th] = gfx::get_render_target_size();
        const auto& v = g_gxState.renderViewport;
        if (tw > 0 && th > 0 && v.width > 0.f && v.height > 0.f) {
          const float W = static_cast<float>(tw), H = static_cast<float>(th);
          nsx = v.width / W;
          nsy = v.height / H;
          nox = 2.f * (v.left + v.width * 0.5f) / W - 1.f;
          noy = 1.f - 2.f * (v.top + v.height * 0.5f) / H;
          gfx::set_viewport({.left = 0.f, .top = 0.f, .width = W, .height = H, .znear = v.znear, .zfar = v.zfar});
          gfx::set_scissor({.x = 0, .y = 0, .width = static_cast<int32_t>(tw), .height = static_cast<int32_t>(th)});
          sNoclipOn = true;
        }
      } else if (sNoclipOn) {
        gfx::set_viewport(g_gxState.renderViewport);
        gfx::set_scissor(g_gxState.renderScissor);
        sNoclipOn = false;
      }
      // position offset: % of the window width, turned into clip X of the viewport the draw ends up in
      float off = 0.f;
      if (offPct != 0.f) {
        const auto [tw, th] = gfx::get_render_target_size();
        const float vw = noclip ? static_cast<float>(tw) : g_gxState.renderViewport.width;
        if (vw > 0.f) off = 2.f * offPct / 100.f * static_cast<float>(tw) / vw;
      }
      if (off != g_psoDrawOffX) {
        g_psoDrawOffX = off;
        g_gxState.dirty |= DirtyUniform;
      }
      if (nsx != g_psoNoclipSX || nsy != g_psoNoclipSY || nox != g_psoNoclipOX || noy != g_psoNoclipOY) {
        g_psoNoclipSX = nsx;
        g_psoNoclipSY = nsy;
        g_psoNoclipOX = nox;
        g_psoNoclipOY = noy;
        g_gxState.dirty |= DirtyUniform;
      }
    }
    if (static FILE* log=std::getenv("PSO_SOLID_UI_LOG")?std::fopen(std::getenv("PSO_SOLID_UI_LOG"),"w"):nullptr;log&&anchor==PsoAnchorStretch) {
      static unsigned count=0;
      if(count<32){PsoInspectDraw solid{};
        if(measure(solid)&&!solid.numTex){
          count++;const auto& sc=g_gxState.logicalScissor;
          std::fprintf(log,"solid rect %.0f %.0f %.0f %.0f automatic %d strict %d vertices %u clip %d %d %d %d blend %u %u %u writes %d %d dstalpha %u -> Stretch\n",solid.x0,solid.y0,solid.x1,solid.y1,sPsoAutomatic.load(std::memory_order_relaxed),int(sPsoStrictUi),unsigned(vtxCount),sc.x,sc.y,sc.width,sc.height,unsigned(g_gxState.blendMode),unsigned(g_gxState.blendFacSrc),unsigned(g_gxState.blendFacDst),int(g_gxState.colorUpdate),int(g_gxState.alphaUpdate),g_gxState.dstAlpha);std::fflush(log);
        }
      }
    }
    if (anchor != g_psoDrawAnchor || scale != g_psoDrawScale || pivX != g_psoDrawPivotX || pivY != g_psoDrawPivotY) {
      g_psoDrawAnchor = anchor;
      g_psoDrawScale = scale;
      g_psoDrawPivotX = pivX;
      g_psoDrawPivotY = pivY;
      g_gxState.dirty |= DirtyUniform;
    }
    if (sPsoInspect && pso_inspect_record(fmt, reader.data() + reader.offset(), vtxCount, vtxSize) &&
        !sPsoDraws.empty()) {
      auto& rec = sPsoDraws.back();
      rec.anchor = static_cast<u8>(anchor);
      rec.scale = scale;
      rec.pivot = static_cast<u8>(pivotMode);
      rec.noclip = noclip;
      rec.hidden = hidden;
      rec.offset = offPct;
      if(sPsoUiValid)sPsoUiInspect=static_cast<uint32_t>(sPsoDraws.size()-1);
      sPsoInterpInspect=static_cast<uint32_t>(sPsoDraws.size()-1);
    } else sPsoInterpInspect=~0u;
    {   // PSO recomp patch (Snapshot, gfx/pso_snapshot.cpp): count 3D draws; on a snapshot frame skip the 2D ones:
        // orthographic draws (except whole-screen copies of the picture drawn back: blur / water), and perspective
        // draws that are flat at one view depth with depth testing off - how this game draws most of its UI
        // (3D sprites such as particles are flat too, but depth-tested)
      const bool ortho = g_gxState.projType == GX_ORTHOGRAPHIC;
      // PSO recomp (pso_light_debug.hpp): a flat draw (orthographic, or at one view depth: UI, bars, sprites) is not
      // a world draw for the debug views and the survey. Measured only while one of them is on.
      sPsoDebugFlat = false;
      if (pso_light_debug::g_view.load(std::memory_order_relaxed) != 0 || pso_light_debug::collecting()) {
        PsoInspectDraw m;
        sPsoDebugFlat = ortho || (measure(m) && m.ortho == 2);
      }
      gfx::pso_snapshot::count_draw(!ortho);
      if (gfx::pso_post_aa::enabled() && !hidden) {   // the same test as the snapshot's 2D draws
        PsoInspectDraw m;
        const bool measured = measure(m);
        const bool flat = ortho ? !pso_samples_wide_copy_direct() : measured && m.ortho == 2;
        // A flat world sprite is not the start of the HUD. Use the same screen-matrix and
        // overlay-depth checks as UI layout, so the cutoff belongs to this present's UI.
        // A whole-screen quad that writes depth is a depth reset inside the scene, not the HUD: the battle-opening
        // cutscenes draw the scene, then such a quad (depth test always, depth writes on, a dimming blend), then a
        // second 3D pass (the opponent's entrance and the ground around it). Taken for the UI, it ran the scene effects
        // before that second pass, and when the game stopped drawing the quad, ambient occlusion suddenly took in the
        // second pass's ground layer (2026-11-24, play_1124_070810.q1).
        const bool depthReset = flat && measured && g_gxState.depthUpdate && m.x0 <= 8.f && m.y0 <= 8.f && m.x1 >= 632.f &&
                                m.y1 >= 472.f;
        const bool atUi = flat && measured && sPsoStrictUi && !depthReset;
        if (atUi) pso_caster_flush();   // the caster map, before the scene effects
        if (depthReset) gfx::pso_post_aa::note_depth_reset();
        gfx::pso_post_aa::note_draw(flat, atUi);
        if (!flat) {   // the 3D area: viewport within scissor, as a share of the render target
          const auto [tw, th] = gfx::get_render_target_size();
          const auto& v = g_gxState.renderViewport;const auto& c = g_gxState.renderScissor;
          if (tw > 0 && th > 0) {
            const float x0 = std::max(v.left, float(c.x)), y0 = std::max(v.top, float(c.y));
            const float x1 = std::min(v.left + v.width, float(c.x + c.width)), y1 = std::min(v.top + v.height, float(c.y + c.height));
            if (x1 > x0 && y1 > y0) gfx::pso_post_aa::note_scene_rect(x0 / tw, y0 / th, x1 / tw, y1 / th);
          }
        }
      }
      if ((gfx::pso_snapshot::g_hide2D.load(std::memory_order_relaxed) ||
           gfx::pso_snapshot::g_debugHide2D.load(std::memory_order_relaxed)) && !hidden) {
        if (ortho) {
          hidden = !pso_samples_wide_copy_direct();
        } else {
          // A perspective draw counts as 2D when it is flat at one view depth AND drawn like UI: through Ninja's
          // screen matrix, or with depth testing off. A depth-tested world object that happens to face the camera
          // exactly is flat too (the glowing disc of the tower cutscene, towerflicker recording, 2026-11-28): it
          // vanished for those frames from snapshots and with the debug menu's Hide UI.
          PsoInspectDraw m;
          bool screen = false;
          hidden = measure(m, &screen) && m.ortho == 2 &&
                   (screen || !g_gxState.depthCompare || g_gxState.depthFunc == GX_ALWAYS);
        }
        if (hidden) gfx::pso_snapshot::count_hidden();
      }
    }
    // PSO recomp (contact shadows, gfx/pso_post_ao.cpp): the game's own projected shadow is replaced, so its caster
    // draws into the shadow texture are dropped while the option hides it
    if (sPsoShadowCapture) {
      // Retain blended ground markers/effects. Item/weapon silhouettes use
      // unlit opaque depth-writing draws, unlike the character's lit black pass.
      static const bool trace = std::getenv("PSO_SHADOW_CAPTURE_TRACE") != nullptr;
      static unsigned shown = 0;
      const auto& c0 = g_gxState.colorChannelConfig[0];
      const auto& cs = g_gxState.colorChannelState[0];
      const bool blackCaster = c0.lightingEnabled && cs.lightMask.none() && c0.matSrc == GX_SRC_REG && cs.matColor.x() == 0.f &&
                               cs.matColor.y() == 0.f && cs.matColor.z() == 0.f;
      const bool hideCaster=pso_shadow::hide_capture_draw(g_gxState,sPsoShadowCapture,gfx::is_offscreen(),gfx::pso_post_aa::hide_game_shadow());
      if (hideCaster) hidden = true;
      {   // PSO_SHADOW_KEPT_TRACE=1 (test aid): the shadow-capture draws that are kept (drawn into the game's shadow)
        static const bool keptTrace = std::getenv("PSO_SHADOW_KEPT_TRACE") != nullptr;
        static unsigned keptShown = 0;
        if (keptTrace && sPsoShadowCapture && !hideCaster && keptShown++ < 2000) {
          std::fprintf(stdout, "  [shadow-kept] vtx %u off %d proj %d lit %d mask %lu matsrc %d mat %.2f %.2f %.2f %.2f amb %.2f %.2f %.2f texgens %u tev %u blend %u/%u/%u depth %u/%u/%u tex %06x cull %u alpha %u/%u\n",
                       unsigned(vtxCount), int(gfx::is_offscreen()), int(g_gxState.projType), int(c0.lightingEnabled), cs.lightMask.to_ulong(), int(c0.matSrc),
                       cs.matColor.x(), cs.matColor.y(), cs.matColor.z(), cs.matColor.w(), cs.ambColor.x(), cs.ambColor.y(), cs.ambColor.z(),
                       unsigned(g_gxState.numTexGens), unsigned(g_gxState.numTevStages), unsigned(g_gxState.blendMode), unsigned(g_gxState.blendFacSrc),
                       unsigned(g_gxState.blendFacDst), unsigned(g_gxState.depthCompare), unsigned(g_gxState.depthFunc), unsigned(g_gxState.depthUpdate),
                       unsigned(g_gxState.bpRegCache[0x94] & 0xFFFFFFu), unsigned(g_gxState.cullMode), unsigned(g_gxState.alphaCompare.comp0), unsigned(g_gxState.alphaCompare.ref0));
          std::fflush(stdout);
        }
      }
      if(trace&&hideCaster&&!blackCaster){
        static unsigned itemShown=0;
        if(itemShown++<200)std::fprintf(stdout,"  [shadow-item-hidden] vtx %u tev %u depth %u/%u/%u\n",unsigned(vtxCount),
          unsigned(g_gxState.numTevStages),unsigned(g_gxState.depthCompare),unsigned(g_gxState.depthFunc),unsigned(g_gxState.depthUpdate));
      }
      if (trace && !blackCaster && shown++ < 200) {
        std::fprintf(stdout, "  [shadow-capture] vtx %u lit %d mask %lu matsrc %d ambsrc %d mat %.2f %.2f %.2f %.2f amb %.2f %.2f %.2f chans %u texgens %u tev %u blend %u/%u/%u proj %d\n",
                     unsigned(vtxCount), int(c0.lightingEnabled), cs.lightMask.to_ulong(), int(c0.matSrc), int(c0.ambSrc), cs.matColor.x(),
                     cs.matColor.y(), cs.matColor.z(), cs.matColor.w(), cs.ambColor.x(), cs.ambColor.y(), cs.ambColor.z(),
                     unsigned(g_gxState.numChans), unsigned(g_gxState.numTexGens), unsigned(g_gxState.numTevStages),
                     unsigned(g_gxState.blendMode), unsigned(g_gxState.blendFacSrc), unsigned(g_gxState.blendFacDst),
                     int(g_gxState.projType));
        std::fflush(stdout);
      }
    }
    // first-person view: the player's own model is not drawn (kept as a caster while the caster map is recorded)
    if (sPsoHideOwn && !gfx::is_offscreen() && !sPsoCasterOn) hidden = true;
    if (hidden) {   // hidden rule: consume the vertices, draw nothing (still listed by Inspect)
      reader.take(totalVtxBytes);
      return;
    }
  }
  const PsoGhostGuard ghostGuard{sPsoHideOwn && !gfx::is_offscreen() && sPsoCasterOn};

  {   // PSO recomp patch: clamp texcoords of flat 2D UI that shows at most one copy of its texture (see gx.hpp)
    // Screen UI may use a perspective projection with screen-space matrices; sPsoStrictUi covers both.
    static const bool enabled=!(std::getenv("PSO_UI_UV_CLAMP")&&std::getenv("PSO_UI_UV_CLAMP")[0]=='0');
    const auto& st=g_gxState;bool clamp=false;
    if(enabled&&st.numIndStages==0&&st.numTexGens==1&&
       st.tcgs[0].type==GX_TG_MTX2x4&&st.tcgs[0].src==GX_TG_TEX0&&st.tcgs[0].mtx==GX_IDENTITY&&st.tcgs[0].postMtx==GX_PTIDENTITY){
      bool repeats=false;
      for(u32 i=0;i<st.numTevStages&&i<MaxTevStages;i++){const u32 map=st.tevStages[i].texMapId;
        if(map<MaxTextures&&(st.loadedTextures[map].wrap_s()!=GX_CLAMP||st.loadedTextures[map].wrap_t()!=GX_CLAMP))repeats=true;}
      constexpr float eps=1.f/4096;
      PsoInspectDraw m{};
      clamp=repeats&&measure(m)&&sPsoStrictUi&&m.hasUv&&m.u0>=-eps&&m.v0>=-eps&&m.u1<=1+eps&&m.v1<=1+eps;
    }
    if(clamp!=g_psoClampUiUv){g_psoClampUiUv=clamp;g_gxState.dirty|=DirtyTextures;}
  }
  const bool cleanState = g_gxState.dirty == 0 && fmt == sDrawCache.lastDrawFmt && sDrawCache.lineMode == 0 &&
                          prim != GX_LINES && prim != GX_LINESTRIP && prim != GX_POINTS;
  auto* lastDraw = cleanState ? gfx::get_last_draw_command<DrawData>() : nullptr;
  // Only screen UI needs independent interpolation uniforms. Disabling
  // batching for world meshes as well can exhaust the frame uniform arena on
  // the final boss's many small primitives.
  // 2026-11-19: with frame interpolation running, every present of a tick
  // (first, blended, or a further alpha-1 replay) keeps screen UI unmerged.
  // Merging only the alpha-1 replays gave automatic layout two different
  // element lists per tick, and popups over the battle-counter Setup panel
  // alternated Center/Right on every present (temp/widescreen_fix_1119).
  // 2026-11-21: screen UI is never merged, with or without frame interpolation.
  // Merged UI draws gave automatic layout and the exact-rect / texcoord rules
  // other elements at unlock_fps 0 than at 1/2 (one box for a whole word instead
  // of its glyphs: the deck name went Left at 0 and Center at 2,
  // temp/ws_regress_1121). World meshes still merge.
  const bool canMerge = !sPsoStrictUi && lastDraw != nullptr && lastDraw->instanceCount == 1 &&
    gfx::pso_ui_can_merge(sPsoUiValid?&sPsoUiElement:nullptr);

  // Push raw vertex data to buffer. Merged draws must remain contiguous with the previous range.
  const auto vertexData = reader.take(totalVtxBytes);
  // PSO recomp (pso_probes.hpp): the scenery's triangles, for the light probes (before draws are merged: every one)
  if (pso_light_debug::g_scope == 1 && !sPsoStageProp && pso_probes::enabled() && gfx::pso_post_aa::main_scene_pass()) pso_capture_scenery(prim, fmt, vertexData.data(), vtxCount, vtxSize);
  if(vtxCount==4&&g_gxState.projType==GX_ORTHOGRAPHIC&&g_gxState.vtxDesc[GX_VA_TEX0]==GX_NONE){
    // The credits draw an untextured one-pixel quad at the origin every frame: a white dot in the window's corner, where a
    // console's overscan hides it. Not drawn.
    PsoInspectDraw dot{};
    if(pso_inspect_record(fmt,vertexData.data(),vtxCount,vtxSize,&dot)&&!dot.numTex&&
       dot.x0>=-1.5f&&dot.y0>=-1.5f&&dot.x1<=3.5f&&dot.y1<=3.5f&&dot.x1-dot.x0<=2.5f&&dot.y1-dot.y0<=2.5f)return;
  }
  {   // owner tag of this draw (battle widescreen by owner)
    const auto* own=pso_owner::next(sPsoTopOffset);
    if(sPsoUiValid){
      sPsoUiElement.tagKind=own?uint8_t((*own)[1]):0;
      for(int k=0;k<12;k++){sPsoUiElement.chain[k]=own?(*own)[2+k]:0;sPsoUiElement.frame[k]=own?(*own)[14+k]:0;sPsoUiElement.born[k]=own?(*own)[26+k]:0;}
    }
  }
  const uint8_t* upload=vertexData.data();std::array<uint8_t,96> interpolated;
  const char* uiWhy=nullptr;
  if(pso_ui_interp::enabled()&&pso_interp::active()) {
    const auto* tag=pso_ui_interp::next(sPsoTopOffset);
    if(sPsoUiValid){   // owner of this draw, for the layout dump (2026-11-26 coverage study)
      const bool own=tag&&pso_ui_interp::lastExact&&tag->id[0]!=0;
      sPsoUiElement.ownerKind=!own?0:tag->id[0]==pso_ui_interp::Text?2:tag->id[0]==pso_ui_interp::Part?3:1;
      sPsoUiElement.owner=!own?0:sPsoUiElement.ownerKind==2?tag->id[4]:sPsoUiElement.ownerKind==3?tag->id[1]:tag->id[0];
    }
    // AE sprites and owned native text/window quads. Native glyph provenance is
    // string identity + character position, never global draw order or nearest glyph.
    const auto& st=g_gxState;const auto& vf=st.vtxFmts[fmt];
    const bool native=tag&&(tag->id[0]==pso_ui_interp::Text||tag->id[0]==pso_ui_interp::Part);
    const bool colored=native&&st.vtxDesc[GX_VA_CLR0]==GX_DIRECT&&vf.attrs[GX_VA_CLR0].type==GX_RGBA8;
    const bool textured=st.vtxDesc[GX_VA_TEX0]==GX_DIRECT&&vf.attrs[GX_VA_TEX0].type==GX_F32;
    bool format=(prim==GX_QUADS||(native&&(prim==GX_TRIANGLESTRIP||prim==GX_TRIANGLEFAN)))&&
      vtxCount==4&&vtxSize==12+(colored?4:0)+(textured?8:0)&&vtxSize<=24&&
      (native||vtxSize==20)&&sPsoDepth==0&&sPsoInterpUi&&sPsoStrictUi&&
      st.vtxDesc[GX_VA_POS]==GX_DIRECT&&vf.attrs[GX_VA_POS].type==GX_F32&&vf.attrs[GX_VA_POS].cnt==GX_POS_XYZ;
    for(int attr=GX_VA_PNMTXIDX;attr<=GX_VA_TEX7;attr++)
      if(attr!=GX_VA_POS&&!(textured&&attr==GX_VA_TEX0)&&!(colored&&attr==GX_VA_CLR0))format&=st.vtxDesc[attr]==GX_NONE;
    // Unsupported font routines must not inherit a part's tile ordinal.
    if(tag&&tag->id[0]==pso_ui_interp::Part&&textured&&st.loadedTextures[0].format()==GX_TF_C4)format=false;
    if(format){
      uint64_t context=1469598103934665603ull;
      const auto bytes=[&](const void* p,size_t n){auto* b=static_cast<const uint8_t*>(p);for(size_t i=0;i<n;i++)context=(context^b[i])*1099511628211ull;};
      bytes(&st.proj,sizeof(st.proj));
      const unsigned slot=st.currentPnMtx; // already a decoded matrix slot for every provenance type
      bytes(&st.pnMtx[slot<MaxPnMtx?slot:0].pos,sizeof(Mat3x4<float>));
      if(native){
        bytes(&prim,sizeof(prim));
        for(unsigned i=0;i<MaxVtxAttr;++i)if(st.vtxDesc[i]!=GX_NONE){bytes(&i,sizeof(i));bytes(&st.vtxDesc[i],sizeof(st.vtxDesc[i]));bytes(&vf.attrs[i],sizeof(vf.attrs[i]));}
        bytes(&st.numChans,sizeof(st.numChans));
        for(unsigned i=0;i<std::min<unsigned>(st.numChans,2);++i){bytes(&st.colorChannelConfig[i],sizeof(st.colorChannelConfig[i]));bytes(&st.colorChannelConfig[i+2],sizeof(st.colorChannelConfig[i+2]));}
        bytes(st.tevStages.data(),std::min<unsigned>(st.numTevStages,MaxTevStages)*sizeof(st.tevStages[0]));
        if(textured)for(unsigned i=0;i<st.numTevStages&&i<MaxTevStages;++i){
          const unsigned map=st.tevStages[i].texMapId;if(map>=MaxTextures)continue;
          bytes(&st.loadedTextures[map].image0,4);bytes(&st.loadedTextures[map].image3,4);bytes(&st.bpRegCache[0x94+map],4);
        }
      }else{
        bytes(st.colorChannelConfig.data(),sizeof(st.colorChannelConfig));bytes(st.tevStages.data(),sizeof(st.tevStages));
        bytes(&st.bpRegCache[0x94],4);bytes(&st.bpRegCache[0x88],4);bytes(&st.bpRegCache[0x8C],4);
      }
      bytes(&st.numTevStages,sizeof(st.numTevStages));
      bytes(&st.alphaCompare,sizeof(st.alphaCompare));
      for(float v:{st.logicalViewport.left,st.logicalViewport.top,st.logicalViewport.width,st.logicalViewport.height})bytes(&v,4);
      if(!native)for(int32_t v:{st.logicalScissor.x,st.logicalScissor.y,st.logicalScissor.width,st.logicalScissor.height})bytes(&v,4);
      for(uint32_t v:{uint32_t(st.depthCompare),uint32_t(st.depthFunc),uint32_t(st.blendMode),uint32_t(st.blendFacSrc),uint32_t(st.blendFacDst),
          uint32_t(st.projType),uint32_t(g_psoDrawAnchor),
          pso_ui_guest_word(0x00496520u),pso_ui_guest_word(0x0057A740u)})bytes(&v,4);
      const auto& rgb=st.colorChannelConfig[GX_COLOR0];const auto& a=st.colorChannelConfig[GX_ALPHA0];
      const auto& col=st.colorChannelState[GX_COLOR0].matColor;
      const std::array<float,4> material{col.x(),col.y(),col.z(),col.w()};
      const bool materialSource=!rgb.lightingEnabled&&!a.lightingEnabled&&rgb.matSrc==GX_SRC_REG&&a.matSrc==GX_SRC_REG;
      const auto& sc=st.renderScissor;
      const std::array<float,4> clip{float(sc.x),float(sc.y),float(sc.x+sc.width),float(sc.y+sc.height)};
      if(pso_ui_interp::interpolate(tag,context,upload,vertexData.size(),sPsoInterpBox,interpolated,
          materialSource?&material:nullptr,vtxSize,colored?12:~0u,native&&!uiNoclip?&clip:nullptr))upload=interpolated.data();
      else uiWhy="UI piece with no usable match in the previous tick";
    }else if(sPsoInterpUi)uiWhy=tag?"UI draw of an unsupported shape":"UI draw with no identity tag";
  }
  {   // PSO recomp patch (frame interpolation, PSO_INTERP_OBJECTS=1): CPU-animated pieces blended between ticks
    pso_interp_profile::Scope timing(pso_interp_profile::Vertices);
    static std::vector<uint8_t> objectVertices;
    if (upload == vertexData.data() &&
        pso_interp::object_vertices(fmt, prim, vtxCount, vtxSize, upload, vertexData.size(), objectVertices))
      upload = objectVertices.data();
  }
  if(upload==vertexData.data()&&pso_ui_interp::enabled()&&pso_interp::active()&&sPsoInterpUi&&sPsoDepth==0&&vtxCount==4&&
     (prim==GX_QUADS||prim==GX_TRIANGLESTRIP||prim==GX_TRIANGLEFAN)&&vtxSize<=24){
    // no owner identity, or it had no match: the same picture in the previous tick (pso_ui_interp::fallback)
    const auto& st=g_gxState;const auto& vf=st.vtxFmts[fmt];
    const bool colored=st.vtxDesc[GX_VA_CLR0]==GX_DIRECT&&vf.attrs[GX_VA_CLR0].type==GX_RGBA8;
    const bool textured=st.vtxDesc[GX_VA_TEX0]==GX_DIRECT&&vf.attrs[GX_VA_TEX0].type==GX_F32;
    bool format=vtxSize==12u+(colored?4u:0u)+(textured?8u:0u)&&st.vtxDesc[GX_VA_POS]==GX_DIRECT&&vf.attrs[GX_VA_POS].type==GX_F32&&vf.attrs[GX_VA_POS].cnt==GX_POS_XYZ;
    for(int attr=GX_VA_PNMTXIDX;attr<=GX_VA_TEX7;attr++)
      if(attr!=GX_VA_POS&&!(textured&&attr==GX_VA_TEX0)&&!(colored&&attr==GX_VA_CLR0))format&=st.vtxDesc[attr]==GX_NONE;
    if(format){
      uint64_t context=1469598103934665603ull;
      const auto bytes=[&](const void* p,size_t n){auto* b=static_cast<const uint8_t*>(p);for(size_t i=0;i<n;i++)context=(context^b[i])*1099511628211ull;};
      bytes(&st.proj,sizeof(st.proj));
      const unsigned slot=st.currentPnMtx;
      bytes(&st.pnMtx[slot<MaxPnMtx?slot:0].pos,sizeof(Mat3x4<float>));
      bytes(&prim,sizeof(prim));
      bytes(&st.numTevStages,sizeof(st.numTevStages));
      bytes(st.tevStages.data(),std::min<unsigned>(st.numTevStages,MaxTevStages)*sizeof(st.tevStages[0]));
      bytes(&st.alphaCompare,sizeof(st.alphaCompare));
      if(textured)for(unsigned i=0;i<st.numTevStages&&i<MaxTevStages;++i){
        const unsigned map=st.tevStages[i].texMapId;if(map>=MaxTextures)continue;
        bytes(&st.loadedTextures[map].image0,4);bytes(&st.loadedTextures[map].image3,4);bytes(&st.bpRegCache[0x94+map],4);
      }
      for(uint32_t v:{uint32_t(st.depthCompare),uint32_t(st.depthFunc),uint32_t(st.blendMode),uint32_t(st.blendFacSrc),uint32_t(st.blendFacDst),
          uint32_t(st.projType),uint32_t(g_psoDrawAnchor)})bytes(&v,4);
      const auto& rgb=st.colorChannelConfig[GX_COLOR0];const auto& a=st.colorChannelConfig[GX_ALPHA0];
      const auto& col=st.colorChannelState[GX_COLOR0].matColor;
      const std::array<float,4> material{col.x(),col.y(),col.z(),col.w()};
      // merged draws share one uniform: the material opacity and clip only where they are never merged
      const bool materialSource=sPsoStrictUi&&!rgb.lightingEnabled&&!a.lightingEnabled&&rgb.matSrc==GX_SRC_REG&&a.matSrc==GX_SRC_REG;
      if(materialSource)bytes(material.data(),12);
      if(pso_ui_interp::fallback(context,upload,vertexData.size(),sPsoInterpBox,interpolated,materialSource?&material:nullptr,vtxSize,
          colored?12:~0u))upload=interpolated.data();
    }
  }
  const bool uiBlended=upload==interpolated.data(),vertexBlended=upload!=vertexData.data()&&!uiBlended;
  // Inspect: what frame interpolation does with this draw (after push_gx_draw: the matrix match needs its key)
  const auto noteInterp=[&](bool merged){
    if(sPsoInterpInspect>=sPsoDraws.size())return;
    auto& rec=sPsoDraws[sPsoInterpInspect];sPsoInterpInspect=~0u;
    if(!pso_interp::g_probe){rec.interp=0;rec.interpWhy=nullptr;return;}
    if(uiBlended){rec.interp=1;rec.interpWhy="UI piece matched by identity";}
    else if(vertexBlended){rec.interp=1;rec.interpWhy="vertices blended";}
    else if(merged){rec.interp=sPsoLastInterp;rec.interpWhy=sPsoLastInterpWhy;}
    else{
      const unsigned slot=g_gxState.currentPnMtx;
      rec.interp=pso_interp::matrix_status(slot<MaxPnMtx?slot:0,&rec.interpWhy);
      if(rec.interp==3&&uiWhy&&!pso_interp::g_screenCopyLast)rec.interpWhy=uiWhy;
    }
    sPsoLastInterp=rec.interp;sPsoLastInterpWhy=rec.interpWhy;
    static const char* surveyPath=std::getenv("PSO_INTERP_SURVEY");
    if(surveyPath&&rec.ortho){
      static FILE* f=std::fopen(surveyPath,"w");static unsigned lines=0;
      if(f&&lines<60000){lines++;
        std::fprintf(f,"%u st=%u %s|prim=%x n=%u sz=%u dep=%d strict=%d ui=%d tex=%08X %ux%u fmt=%x rect=%.0f,%.0f,%.0f,%.0f uv=%.3f,%.3f,%.3f,%.3f%c",
          pso_interp::g_presentId,rec.interp,rec.interpWhy?rec.interpWhy:"-",unsigned(prim),unsigned(vtxCount),unsigned(vtxSize),int(sPsoDepth),int(sPsoStrictUi),int(sPsoInterpUi),
          rec.tex[0],rec.texW[0],rec.texH[0],rec.texFmt[0],rec.x0,rec.y0,rec.x1,rec.y1,rec.u0,rec.v0,rec.u1,rec.v1,10);std::fflush(f);}
    }
  };
  gfx::Range vertRange = gfx::push_verts(upload, vertexData.size(), canMerge ? 0 : 4);

  // Try to merge with previous draw call
  if (canMerge) {
    u32 numIndices = 0;
    gfx::Range idxRange;
    static ByteBuffer idxBuf;
    const bool hadIndexRange = lastDraw->idxRange.size != 0;
    if (lastDraw->indexCount == 0 && prim != GX_TRIANGLES) {
      // Generate triangle index buffer for previous draw
      lastDraw->indexCount = prepare_idx_buffer(idxBuf, GX_TRIANGLES, 0, lastDraw->vtxCount);
    }
    if (lastDraw->indexCount != 0) {
      numIndices += prepare_idx_buffer(idxBuf, prim, lastDraw->vtxCount, vtxCount);
      idxRange = gfx::push_indices(idxBuf.data(), idxBuf.size(), hadIndexRange ? 0 : 4);
      idxBuf.clear();
    }
    CHECK(lastDraw->vertRange.offset + lastDraw->vertRange.size == vertRange.offset,
          "Non-consecutive vertex ranges ({} < {})", lastDraw->vertRange.offset + lastDraw->vertRange.size,
          vertRange.offset);
    if (hadIndexRange) {
      CHECK(lastDraw->idxRange.offset + lastDraw->idxRange.size == idxRange.offset,
            "Non-consecutive index ranges ({} < {})", lastDraw->idxRange.offset + lastDraw->idxRange.size,
            idxRange.offset);
    }
    lastDraw->vertRange.size += vertRange.size;
    if (lastDraw->idxRange.size == 0) {
      lastDraw->idxRange = idxRange;
    } else {
      lastDraw->idxRange.size += idxRange.size;
    }
    lastDraw->vtxCount += vtxCount;
    lastDraw->indexCount += numIndices;
    if (sPsoCasterLast && !sPsoCasterDraws.empty()) {   // contact shadows' caster map: the copy of that draw grows with it
      auto& copy = sPsoCasterDraws.back().data;
      copy.vertRange = lastDraw->vertRange; copy.idxRange = lastDraw->idxRange;
      copy.vtxCount = lastDraw->vtxCount; copy.indexCount = lastDraw->indexCount;
    }
    gfx::detail::increment_merged_draw_count();
    if(sPsoUiValid)gfx::pso_ui_note(sPsoUiElement,lastDraw->uniformRange,16,pso_wide_factor_screen(),
      g_gxState.renderViewport.width,sPsoUiInspect,true);
    noteInterp(true);
    return;
  }

  if(pso_ui_interp::clipValid){
    const auto [tw,th]=gfx::get_render_target_size();const auto& c=pso_ui_interp::blendedClip;
    const int x=std::clamp(int(std::floor(c[0])),0,int(tw)),y=std::clamp(int(std::floor(c[1])),0,int(th));
    const int r=std::clamp(int(std::ceil(c[2])),x,int(tw)),b=std::clamp(int(std::ceil(c[3])),y,int(th));
    gfx::set_scissor({x,y,r-x,b-y});
    handle_draw_unmerged(prim, fmt, vtxCount, vertRange);
    gfx::set_scissor(g_gxState.renderScissor);
  }else handle_draw_unmerged(prim, fmt, vtxCount, vertRange);
  noteInterp(false);
}

static void handle_draw(u8 cmd, ByteReader& reader) noexcept {
  const auto fmt = static_cast<GXVtxFmt>(cmd & CP_VAT_MASK);
  const auto prim = static_cast<GXPrimitive>(cmd & CP_OPCODE_MASK);
  draw_prim(prim, fmt, reader.read<u16>(), reader);
}

void handle_aurora(ByteReader& reader) noexcept {
  sPsoUiValid=false;
  ZoneScoped;
  const u16 subCmd = reader.read<u16>();

  if (subCmd == GX_AURORA_PSO_SHADOW_PASS) {
    const u8 rawKind = reader.read<u8>();
    if (rawKind == 9 || rawKind == 10) {   // first-person view: the local player's own model begins / ends
      sPsoHideOwn = rawKind == 9;
      return;
    }
    // kinds 3..6: draw-scope markers of the lighting debug tools (pso_light_debug.hpp): scenery / sky begin, end.
    // 7 / 8: a stage drawn as a stage component (Unguis Lapis, host.c light_scope_call): scenery like 3 / 4 for the
    // depth snapshot, the bounce light and the debug views, but kept out of the scenery mesh (its plants sway).
    const bool stagePropMarker = rawKind == 7 || rawKind == 8;
    const u8 kind = stagePropMarker ? u8(rawKind - 4) : rawKind;
    if (kind >= 3 && kind <= 6) sPsoStageProp = stagePropMarker && kind == 3;
    if (kind >= 3) {
      {   // PSO_SCOPE_TRACE=1 (a test aid): the order of scope markers in a frame, with the world draws between them
        static const bool trace = std::getenv("PSO_SCOPE_TRACE") != nullptr;
        static unsigned shown = 0;
        if (trace && shown++ < 120) {
          std::fprintf(stdout, "  [scope] marker %u offscreen %d main pass %d: since last marker %u draws (%u lit, %u depth-writing)\n", unsigned(kind),
                       int(gfx::is_offscreen()), int(gfx::pso_post_aa::main_scene_pass()), sPsoTraceDraws, sPsoTraceLit, sPsoTraceDepth);
          std::fflush(stdout);
        }
        sPsoTraceDraws = sPsoTraceLit = sPsoTraceDepth = 0;
      }
      {
        if (kind == 3) sPsoScopeDepth = 0;
        if (rawKind == 7) gfx::pso_post_aa::note_stage_prop_begin();
      }
      pso_light_debug::g_scope = kind == 3 ? 1 : kind == 5 ? 2 : 0;
      if (kind == 3) {
        // The scenery begins. For the world grid and the probes: the game's camera matrix (0x80496650, built by
        // TCameraCtrl_Update: camera-to-world, three rows of four floats, the eye in the last column - equal to
        // the camera eye 0x80496568 in the city, lobby and battle dumps) and a key of the map on screen (scene,
        // sub-scene, and that area's variant word in the table at 0x804A7D38).
        float axes = 0.f;
        sPsoSceneCamOk = true;
        for (u32 i = 0; i < 12; ++i) {
          sPsoSceneCam[i] = std::bit_cast<float>(pso_ui_guest_word(0x00496650u + 4u * i));
          sPsoSceneCamOk = sPsoSceneCamOk && std::isfinite(sPsoSceneCam[i]);
          if (i % 4 != 3) axes += sPsoSceneCam[i] * sPsoSceneCam[i];
        }
        sPsoSceneCamOk = sPsoSceneCamOk && axes > 2.5f && axes < 3.5f && !gfx::is_offscreen();
        const u32 scene = pso_ui_guest_word(0x00496520u), sub = pso_ui_guest_word(0x0057CB84u);
        const u32 variant = sub < 36 ? pso_ui_guest_word(0x004A7D38u + 12u * sub + 4u) : 0;
        sPsoSceneKey = (scene << 20) ^ (sub << 10) ^ variant ^ 0x5EEDu;
        if (pso_probes::enabled()) pso_probes::begin_map(sPsoSceneKey);
        // Sun shadows: the scene light's direction in world space. GAME_LIGHT_PARAMS 0x8049AAC0 + 0: three floats,
        // unit, pointing away from the light (rotated by the camera matrix it equals the view-space copy at + 0xC
        // in the city, lobby and two battle dumps).
        const float lx = std::bit_cast<float>(pso_ui_guest_word(0x0049AAC0u)), ly = std::bit_cast<float>(pso_ui_guest_word(0x0049AAC4u)),
                    lz = std::bit_cast<float>(pso_ui_guest_word(0x0049AAC8u));
        const float ll = lx * lx + ly * ly + lz * lz;
        if (std::isfinite(ll) && ll > 0.8f && ll < 1.2f) {
          const float toLight[3] = {-lx, -ly, -lz};
          gfx::pso_post_aa::note_world_sun(toLight);
          if (pso_probes::want_bvh()) pso_probes::set_light(toLight);
        }
      }
      if (kind == 4) {
        // Contact shadows / bounce light: the opaque scenery is complete here.
        // Frame interpolation: a present between two ticks draws the world with view' = C * view (pso_interp g_cam),
        // so its camera-to-world matrix is cam * C^-1. Without this the world positions rebuilt from depth jump on
        // every in-between present while the camera moves (sun shadows flickered). The scenery capture keeps the
        // tick's matrix: it reads the tick's own GX matrices.
        float shownCam[12];
        std::memcpy(shownCam, sPsoSceneCam, sizeof shownCam);
        static const bool followInterp = !(std::getenv("PSO_SUN_INTERP_FIX") && std::getenv("PSO_SUN_INTERP_FIX")[0] == '0');   // test switch
        if (followInterp && pso_interp::g_blend && pso_interp::g_camValid) {
          Mat3x4<float> tick, back;
          std::memcpy(&tick, sPsoSceneCam, sizeof shownCam);
          if (pso_interp::inverse(pso_interp::g_cam, back)) {
            const Mat3x4<float> shown = pso_interp::mul(tick, back);
            std::memcpy(shownCam, &shown, sizeof shownCam);
          }
        }
        if (sPsoScopeDepth > 0) gfx::pso_post_aa::note_scenery_drawn();   // a world is on screen (effects threshold)
        // the stage draws twice a frame: opaque, then a see-through pass that writes no depth (it gives no snapshot)
        if (stagePropMarker) { if (sPsoScopeDepth > 0) gfx::pso_post_aa::note_stage_prop_end(shownCam, sPsoSceneKey); }
        else if (sPsoScopeDepth > 0 && gfx::pso_post_aa::note_scenery_end(shownCam, sPsoSceneKey) && sPsoSceneCamOk)
          pso_caster_begin(shownCam);   // contact shadows: what is drawn from here on casts
        if (pso_probes::enabled() && sPsoSceneCamOk) {
          // probe positions come from the collision mesh, which may load a little after the scenery: asked again
          // every half second until it is there (or never, where the collision is a placeholder)
          if ((sPsoSceneFrames++ % 30) == 0 && pso_probes::probes_wanted() && !pso_probes::have_probes()) pso_read_collision_probes();
          pso_probes::tick();
        }
      }
    } else {
      // 1 = the game starts drawing its shadow casters into the shadow texture, 2 = it copies that texture
      sPsoShadowCapture = kind == 1;
      pso_shadow::marker(kind);
    }
    return;
  }

  if (subCmd == GX_AURORA_LOAD_VIEWPORT_RENDER) {
    const f32 left = reader.read<f32>();
    const f32 top = reader.read<f32>();
    const f32 width = reader.read<f32>();
    const f32 height = reader.read<f32>();
    const f32 nearZ = reader.read<f32>();
    const f32 farZ = reader.read<f32>();
    set_render_viewport({
        .left = left,
        .top = top,
        .width = width,
        .height = height,
        .znear = nearZ,
        .zfar = farZ,
    });
  } else if (subCmd == GX_AURORA_LOAD_SCISSOR_RENDER) {
    const s32 left = reader.read<s32>();
    const s32 top = reader.read<s32>();
    const s32 width = reader.read<s32>();
    const s32 height = reader.read<s32>();
    set_render_scissor({left, top, width, height});
  } else if (subCmd == GX_AURORA_LOAD_PROJECTION_FULL) {
    auto& proj = g_gxState.proj;
    for (int r = 0; r < 4; ++r) {
      for (int c = 0; c < 4; ++c) {
        proj[r][c] = reader.read<f32>();
      }
    }
    // Invalidate projection XF regs
    for (u32 reg = 0x20; reg <= 0x26; ++reg) {
      g_gxState.xfRegValid.reset(reg);
    }
    g_gxState.dirty |= DirtyUniform;
  } else if (subCmd >= GX_AURORA_LOAD_ARRAYBASE && subCmd <= (GX_AURORA_LOAD_ARRAYBASE | 0x0f)) {
    const u32 attrIdx = subCmd - GX_AURORA_LOAD_ARRAYBASE + GX_VA_POS;
    const u64 arrayAddr = reader.read<u64>();
    const u32 arraySize = reader.read<u32>();
    const bool le = reader.read<u8>() == 1;

    auto& array = g_gxState.arrays[attrIdx];
    const auto newData = reinterpret_cast<void*>(arrayAddr);
    if (array.data != newData || array.size != arraySize || array.le != le) {
      if (array.le != le) {
        // Endianness is baked into the shader
        g_gxState.dirty |= DirtyPipeline;
      }
      array.data = newData;
      array.size = arraySize;
      array.le = le;
      array.cachedRange = {};
      g_gxState.dirty |= DirtyImmediates;
    }
  } else if (subCmd == GX_AURORA_LOAD_TEXOBJ) {
    const auto texMapId = reader.read<u8>();
    CHECK(texMapId < MaxTextures, "invalid texture map id {}", texMapId);
    auto& slot = g_gxState.loadedTextures[texMapId];
    const auto newData = reinterpret_cast<const void*>(reader.read<u64>());
    const u32 newWidth = reader.read<u32>();
    const u32 newHeight = reader.read<u32>();
    const auto newFormat = static_cast<GXTexFmt>(reader.read<u32>());
    const auto newTlut = static_cast<GXTlut>(reader.read<u32>());
    u8 newFlags = slot.flags & ~0x80u; // Reset no-cache flag
    if (reader.read<u8>() != 0) {
      newFlags |= 1u;
    } else {
      newFlags &= ~1u;
    }
    const u32 newTexObjId = reader.read<u32>();
    const u32 newTexDataVersion = reader.read<u32>();
    if (slot.data != newData || slot.mWidth != newWidth || slot.mHeight != newHeight ||
        slot.mFormat != static_cast<u32>(newFormat) || slot.tlut != newTlut || slot.flags != newFlags ||
        slot.texObjId != newTexObjId || slot.texDataVersion != newTexDataVersion) {
      slot.data = newData;
      slot.mWidth = newWidth;
      slot.mHeight = newHeight;
      slot.mFormat = newFormat;
      slot.tlut = newTlut;
      slot.flags = newFlags;
      slot.texObjId = newTexObjId;
      slot.texDataVersion = newTexDataVersion;
      g_gxState.dirty |= DirtyTextures;
    }
  } else if (subCmd == GX_AURORA_LOAD_TLUT) {
    const auto idx = reader.read<u8>();
    CHECK(idx < MaxTluts, "invalid tlut slot {}", idx);
    auto& slot = g_gxState.loadedTluts[idx];
    const auto newData = reinterpret_cast<const void*>(reader.read<u64>());
    const auto newFormat = static_cast<GXTlutFmt>(reader.read<u32>());
    const u16 newNumEntries = reader.read<u16>();
    const u32 newTlutObjId = reader.read<u32>();
    const u32 newTlutDataVersion = reader.read<u32>();
    const u8 newFlags = slot.flags & ~0x80u; // Reset no-cache flag
    if (slot.data != newData || slot.format != newFormat || slot.numEntries != newNumEntries ||
        slot.tlutObjId != newTlutObjId || slot.tlutDataVersion != newTlutDataVersion || slot.flags != newFlags) {
      if (slot.tlutObjId != newTlutObjId || slot.tlutDataVersion != newTlutDataVersion) {
        texture::invalidate_bindings();
      }
      slot.data = newData;
      slot.format = newFormat;
      slot.numEntries = newNumEntries;
      slot.tlutObjId = newTlutObjId;
      slot.tlutDataVersion = newTlutDataVersion;
      slot.flags = newFlags;
      g_gxState.dirty |= DirtyTextures;
    }
  } else if (subCmd == GX_AURORA_PSO_TMEM_WRITE) {
    // PSO recomp patch: TMEM bytes captured when the game issued a palette load (GXAurora.h)
    const u32 tmemAddr = reader.read<u32>();
    const u32 size = reader.read<u32>();
    const auto bytes = reader.take(size);
    if (tmemAddr < GuestTmemSize) {
      std::memcpy(g_guestTmem + tmemAddr, bytes.data(), std::min<u32>(size, GuestTmemSize - tmemAddr));
    }
  } else if (subCmd == GX2_SET_POLYGON_OFFSET) {
    const f32 frontOffset = reader.read<f32>();
    const f32 frontScale = reader.read<f32>();
    const f32 backOffset = reader.read<f32>();
    const f32 backScale = reader.read<f32>();
    const f32 clamp = reader.read<f32>();
    if (g_gxState.frontOffset != frontOffset || g_gxState.frontScale != frontScale ||
        g_gxState.backOffset != backOffset || g_gxState.backScale != backScale || g_gxState.clamp != clamp) {
      g_gxState.frontOffset = frontOffset;
      g_gxState.frontScale = frontScale;
      g_gxState.backOffset = backOffset;
      g_gxState.backScale = backScale;
      g_gxState.clamp = clamp;
      g_gxState.dirty |= DirtyPipeline;
    }
  } else if (subCmd == GX_AURORA_LOAD_COPY_SRC) {
    const s32 left = reader.read<s32>();
    const s32 top = reader.read<s32>();
    const s32 width = reader.read<s32>();
    const s32 height = reader.read<s32>();
    g_gxState.texCopySrc = {left, top, width, height};
  } else if (subCmd == GX_AURORA_LOAD_COPY_DST) {
    g_gxState.texCopyDstWidth = reader.read<u32>();
    g_gxState.texCopyDstHeight = reader.read<u32>();
    g_gxState.texCopyFmt = static_cast<GXTexFmt>(reader.read<u32>());
    reader.skip(1); // mipmap is not implemented, but remains part of the command payload
    g_gxState.texCopyDstWide = true;
  } else if (subCmd == GX_AURORA_LOAD_COPY_DEST) {
    g_gxState.texCopyDest = reinterpret_cast<const void*>(reader.read<u64>());
  } else if (subCmd == GX_AURORA_REQUEST_DEPTH_SNAPSHOT) {
    gfx::depth_peek::request_snapshot();
  } else if (subCmd == GX_AURORA_BEGIN_OFFSCREEN) {
    const u32 width = reader.read<u32>();
    const u32 height = reader.read<u32>();
    gfx::begin_offscreen(width, height);
  } else if (subCmd == GX_AURORA_END_OFFSCREEN) {
    gfx::end_offscreen();
  } else if (subCmd == GX_AURORA_DESTROY_TEXOBJ) {
    evict_texture_object(reader.read<u32>());
  } else if (subCmd == GX_AURORA_DESTROY_TLUT) {
    evict_tlut_object(reader.read<u32>());
  } else if (subCmd == GX_AURORA_DESTROY_COPY_TEX) {
    evict_copy_texture(reinterpret_cast<const void*>(reader.read<u64>()));
  } else if (subCmd == GX_AURORA_DRAW_SIZED) {
    const u8 cmd = reader.read<u8>();
    const u32 byteLen = reader.read<u32>();
    const GXVtxFmt fmt = static_cast<GXVtxFmt>(cmd & CP_VAT_MASK);
    const GXPrimitive prim = static_cast<GXPrimitive>(cmd & CP_OPCODE_MASK);
    if (byteLen != 0) {
      u32 vtxSize;
      if (g_gxState.lastVtxFmt == fmt) {
        vtxSize = g_gxState.lastVtxSize;
      } else {
        vtxSize = calc_vtx_size(fmt);
      }
      AURORA_ASSERT(vtxSize != 0 && byteLen % vtxSize == 0,
                    "GX_AURORA_DRAW_SIZED: {} bytes is not a whole number of size-{} vertices", byteLen, vtxSize);
      u32 vtxCount = byteLen / vtxSize;
      AURORA_ASSERT(vtxCount <= 0xFFFF, "GX_AURORA_DRAW_SIZED: too many vertices ({})", vtxCount);
      draw_prim(prim, fmt, static_cast<u16>(vtxCount), reader);
    }
  } else if (subCmd == GX_AURORA_DRAW_INDEXED) {
    ZoneScopedN("DRAW_INDEXED");
    sPsoUiValid=false;sPsoUiInspect=~0u;
    const u8 cmd = reader.read<u8>();
    const u16 vtxCount = reader.read<u16>();
    const u32 indexCount = reader.read<u32>();
    const GXVtxFmt fmt = static_cast<GXVtxFmt>(cmd & CP_VAT_MASK);
    const GXPrimitive prim = static_cast<GXPrimitive>(cmd & CP_OPCODE_MASK);
    AURORA_ASSERT(prim == GX_TRIANGLES, "GX_AURORA_DRAW_INDEXED: primitive must be GX_TRIANGLES, got {}",
                  static_cast<u32>(prim));
    const size_t idxBytes = static_cast<size_t>(indexCount) * sizeof(u16);
    // Index data is always host-endian; push it to the GPU buffer as-is
    const auto indexData = reader.take(idxBytes);
    const gfx::Range idxRange = gfx::push_indices(indexData.data(), indexData.size(), 4);
    u32 vtxSize;
    if (g_gxState.lastVtxFmt == fmt) {
      vtxSize = g_gxState.lastVtxSize;
    } else {
      vtxSize = calc_vtx_size(fmt);
    }
    const u32 totalVtxBytes = vtxCount * vtxSize;
    pso_ui_interp::reset_draw();
    if(pso_ui_interp::enabled()&&pso_interp::active())pso_ui_interp::next(sPsoTopOffset); // unsupported indexed draw consumes provenance
    const auto vertexData = reader.take(totalVtxBytes);
    pso_interp::note_vertices(vertexData.data(), vertexData.size());
    sPsoInterpUi = false;
    if (pso_interp::active()) {
      PsoInspectDraw measured{};
      pso_inspect_record(fmt, vertexData.data(), vtxCount, vtxSize, &measured, &sPsoInterpUi);
    }
    const gfx::Range vertRange = gfx::push_verts(vertexData.data(), vertexData.size(), 4);
    if(g_psoWidescreen&&pso_wide_factor_screen()!=1.f&&indexCount<=65535&&indexCount){
      PsoInspectDraw measured{};
      const bool automatic=sPsoAutomatic.load(std::memory_order_relaxed);
      const bool haveBounds=pso_inspect_record(fmt,vertexData.data(),vtxCount,vtxSize,&measured);
      const float lw=static_cast<float>(logical_fb_size().x);
      const bool solid=haveBounds&&gx::ui_layout::stretch_solid_draw(automatic,sPsoStrictUi,measured.ortho!=0,
        measured.numTex,{measured.x0,measured.y0,measured.x1,measured.y1},lw,static_cast<float>(logical_fb_size().y));
      if((automatic&&haveBounds&&sPsoStrictUi)||solid){
        // Re-enter the ordinary UI path, including untextured full-width fades
        // in title/manual mode. Only UI is expanded;
        // world meshes retain their original indexed buffers and draw batching.
        ByteBuffer triangles;bool valid=true;
        for(u32 i=0;i<indexCount;i++){uint16_t index;std::memcpy(&index,indexData.data()+i*2,2);if(index>=vtxCount){valid=false;break;}triangles.append(vertexData.data()+index*vtxSize,vtxSize);}
        if(valid){
          ByteReader uiReader{{triangles.data(),triangles.size()}};draw_prim(prim,fmt,static_cast<u16>(indexCount),uiReader);return;
        }
      }
      g_psoDrawAnchor=PsoAnchorCenter;g_psoDrawScale=1;g_psoDrawOffX=0;g_gxState.dirty|=DirtyUniform;
    }
    if (indexCount != 0) {
      if(g_psoClampUiUv){g_psoClampUiUv=false;g_gxState.dirty|=DirtyTextures;}
      push_gx_draw(prim, fmt, vtxCount, vertRange, idxRange, indexCount);
    }
  } else if (subCmd == GX_AURORA_DEBUG_GROUP_PUSH) {
    auto label = reader.read_string();
    gfx::push_debug_group(std::move(label));
  } else if (subCmd == GX_AURORA_DEBUG_GROUP_POP) {
    pop_debug_group();
  } else if (subCmd == GX_AURORA_DEBUG_MARKER_INSERT) {
    auto label = reader.read_string();
    gfx::insert_debug_marker(std::move(label));
  }

  else {
    Log.error("Unknown Aurora subcommand: {:04X}", subCmd);
  }
}

void clear_draw_cache() noexcept {
  sDrawCache.bindGeneration = 0;
  sDrawCache.uniformRange = {};
  sDrawCache.fogRange = {};
  sDrawCache.hasFogRange = false;
}

} // namespace aurora::gx::fifo

// PSO recomp patch (Inspect): plain C entry points for pso_gfx.dll. begin() clears and turns capture on for the
// draws that follow; result() returns the records (read them after aurora_end_frame: the FIFO is processed on a
// worker thread). fifoOffset counts from the start of the frame's FIFO buffer (aurora_pso_fifo_size before the write).
extern "C" void aurora_pso_inspect_begin(int on) {
  aurora::gx::fifo::sPsoInspect = on != 0;
  if (on) {
    aurora::gx::fifo::sPsoDraws.clear();   // off: keep the last frame's records for reading
    aurora::gx::fifo::sPsoPalettes.clear();
  }
}
extern "C" const void* aurora_pso_inspect_palettes(unsigned* bytes) {
  *bytes = static_cast<unsigned>(aurora::gx::fifo::sPsoPalettes.size());
  return aurora::gx::fifo::sPsoPalettes.data();
}
extern "C" const void* aurora_pso_inspect_result(unsigned* count, unsigned* recordSize) {
  *count = static_cast<unsigned>(aurora::gx::fifo::sPsoDraws.size());
  *recordSize = sizeof(aurora::gx::fifo::PsoInspectDraw);
  return aurora::gx::fifo::sPsoDraws.data();
}

// PSO recomp patch (widescreen anchors): replace the rule table (pso_gfx.dll, any thread)
extern "C" void aurora_pso_ws_set_rules(const void* rules, int count) {
  using aurora::gx::fifo::PsoWsRule;
  std::lock_guard lk(aurora::gx::fifo::sPsoRulesLock);
  const auto* r = static_cast<const PsoWsRule*>(rules);
  aurora::gx::fifo::sPsoRulesShared.assign(r, r + (count > 0 ? count : 0));
  aurora::gx::fifo::sPsoHasManualRules.store(count>0,std::memory_order_release);
  aurora::gx::fifo::sPsoRulesVersion.fetch_add(1, std::memory_order_release);
}
// PSO recomp patch (frame interpolation): called by pso_gfx.dll before each present's FIFO (the FIFO worker is
// idle then). `ram`: the guest RAM copy this tick's FIFO reads. A tick's first present saves the GPU state it starts
// from, moving pointers into the previous tick's RAM copy to this one; each further present of the tick restores
// that state, so a replay starts exactly where the first one did.
extern "C" void aurora_pso_ui_interp_tags(const unsigned* tags,unsigned count){
  aurora::gx::pso_ui_interp::set_tags(tags,std::min(count,16384u));
}
extern "C" void aurora_pso_ui_interp_base(unsigned base){aurora::gx::pso_ui_interp::fifo_base(base);}
extern "C" void aurora_pso_owner_tags(const unsigned* tags,unsigned count){
  auto& t=aurora::gx::fifo::pso_owner::tags;t.clear();
  if(tags)for(unsigned i=0;i<std::min(count,16384u);i++){std::array<uint32_t,38> a;std::memcpy(a.data(),tags+i*38,sizeof a);t.push_back(a);}
}
extern "C" void aurora_pso_owner_base(unsigned base){
  using namespace aurora::gx::fifo::pso_owner;
  aurora::gx::fifo::pso_owner::base=base;cursor=0;lastOffset=~0u;last=nullptr;
}
extern "C" void aurora_pso_interp_profile_end(){aurora::gx::pso_interp_profile::end();}
// PSO recomp patch (frame interpolation, per-character fallback, 2026-11-26, recording faceflicker): a look at a new
// tick's FIFO before it is drawn. A character's blink changes the shape of its face pieces (CPU-animated, direct float
// positions); no piece of the last tick has that shape, so they cannot be blended, and drawn at this tick's pose
// among blended hair and head they came apart (streaks, a dark mark at the eye) for one frame. Found here first, the
// whole character - the run of pieces around them in draw order, near them in space - is drawn at this tick's pose
// in every present of the tick (pso_interp::g_nativePieces). The matching follows object_vertices (draw order, one
// partner each, identity = texture coordinates + texture + render pass): the character is marked when one of its
// pieces was drawn last tick in another render pass (BP 0x40 Z mode / 0x41 blend) - what a blink actually does;
// object_vertices has no partner for it then. A partner whose shape differs no longer marks it (2026-12-06, see the
// shape check below). PSO_INTERP_CHAR_NATIVE=0: off;
// PSO_INTERP_CHAR_TRACE=1: each character found, the scan's decisions and the pieces the draw rejects.
namespace {
// 2026-11-26 (city inner view, ~3.8 ms per tick before): positions live in one flat buffer per tick (posAt: offset,
// count: vertices) instead of a vector per piece, the vertex-bytes hash is taken only for the pieces a character
// marks (data / bytes: this tick's FIFO or display list), and the identity hash reads 8 bytes per step.
struct PsoPrescanPiece {
  uint64_t group = 0, ident = 0, identAnyPass = 0, hash = 0;
  float cx = 0, cy = 0, cz = 0;
  uint32_t posAt = 0, count = 0;
  const uint8_t* data = nullptr;
  size_t bytes = 0;
  bool judged = true;   // within the range (pieces in the margin beyond it are only partners for the next tick)
};
uint32_t sPsoPrescanCp[256] = {};
uint32_t sPsoPrescanBp[256] = {};   // CP registers carry over between ticks (a FIFO need not set VCD/VAT again)
struct PsoPrescan {
  uint32_t (&cp)[256] = sPsoPrescanCp;
  uint32_t (&bp)[256] = sPsoPrescanBp;
  const uint8_t* ram = nullptr;
  uint32_t ramSize = 0;
  std::vector<PsoPrescanPiece> pieces;
  std::vector<float> pos;   // every piece's vertex positions (x, y, z), at piece.posAt
  bool hashAll = false;     // the trace keys every piece by its vertex-bytes hash
  float range2 = 0;         // squared camera distance a piece's centre must be within (0: any)
  float judge2 = 0;         // and the squared distance within which it is judged (range2 adds a margin)
  uint32_t stopOp = 0, stopDepth = 0, stopped = 0, dls = 0, draws = 0;
  size_t stopAt = 0;
  static uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
  static float bef(const uint8_t* p) { return std::bit_cast<float>(be32(p)); }
  static uint32_t bits(uint32_t v, int s, int n) { return (v >> s) & ((1u << n) - 1u); }
  // bytes per vertex for VAT format fmt (as host_gfx.c vertex_size / tools/gxfifo.py)
  uint32_t vsize(int fmt) const {
    static const uint32_t comp[8] = {1, 1, 2, 2, 4, 0, 0, 0};
    static const uint32_t clr[8] = {2, 3, 4, 2, 3, 4, 0, 0};
    const uint32_t lo = cp[0x50], hi = cp[0x60], a = cp[0x70 + fmt], b = cp[0x80 + fmt], c = cp[0x90 + fmt];
    uint32_t size = bits(lo, 0, 1);
    for (int i = 0; i < 8; i++) size += bits(lo, 1 + i, 1);
    const auto idx = [](uint32_t t) { return t == 2 ? 1u : t == 3 ? 2u : 0u; };
    uint32_t t = bits(lo, 9, 2);
    size += t == 1 ? (bits(a, 0, 1) ? 3 : 2) * comp[bits(a, 1, 3)] : idx(t);
    t = bits(lo, 11, 2);
    if (t == 1) size += (bits(a, 9, 1) ? 9 : 3) * comp[bits(a, 10, 3)];
    else if (t) size += idx(t) * ((bits(a, 9, 1) && bits(a, 31, 1)) ? 3 : 1);
    t = bits(lo, 13, 2); size += t == 1 ? clr[bits(a, 14, 3)] : idx(t);
    t = bits(lo, 15, 2); size += t == 1 ? clr[bits(a, 18, 3)] : idx(t);
    const uint32_t tc[8][3] = {{a, 21, 22}, {b, 0, 1}, {b, 9, 10}, {b, 18, 19}, {b, 27, 28}, {c, 5, 6}, {c, 14, 15}, {c, 23, 24}};
    for (int i = 0; i < 8; i++) {
      t = bits(hi, 2 * i, 2);
      size += t == 1 ? (bits(tc[i][0], tc[i][1], 1) ? 2 : 1) * comp[bits(tc[i][0], tc[i][2], 3)] : idx(t);
    }
    return size;
  }
  void draw(uint32_t prim, int fmt, uint32_t count, uint32_t vs, const uint8_t* d) {
    const uint32_t lo = cp[0x50], a = cp[0x70 + fmt];
    // the pieces object_vertices blends: direct float XYZ positions, no matrix indices
    if (count == 0 || vs < 12 || bits(lo, 0, 9) != 0 || bits(lo, 9, 2) != 1 || bits(a, 0, 1) != 1 || bits(a, 1, 3) != 4) return;
    uint32_t skip = 12;
    if (bits(lo, 11, 2) == 1) skip += (bits(a, 9, 1) ? 9 : 3) * (bits(a, 10, 3) == 4 ? 4 : bits(a, 10, 3) >= 2 ? 2 : 1);
    static const uint32_t clr[8] = {2, 3, 4, 2, 3, 4, 0, 0};
    uint32_t colorEnd = skip;
    if (bits(lo, 13, 2) == 1) colorEnd += clr[bits(a, 14, 3)];
    if (bits(lo, 15, 2) == 1) colorEnd += clr[bits(a, 18, 3)];
    if (colorEnd > vs) colorEnd = skip;
    bool judged = true;
    if (range2 > 0) {   // only pieces near the camera (view space): a blink is seen on a close character only
      float sx = 0, sy = 0, sz = 0;
      for (uint32_t v = 0; v < count; v++) { sx += bef(d + v * vs); sy += bef(d + v * vs + 4); sz += bef(d + v * vs + 8); }
      sx /= count; sy /= count; sz /= count;
      if (!(sx * sx + sy * sy + sz * sz < range2)) return;
      judged = sx * sx + sy * sy + sz * sz < judge2;
    }
    PsoPrescanPiece pc;
    pc.judged = judged;
    pc.group = (uint64_t(count) << 32) ^ (uint64_t(vs) << 16) ^ (uint64_t(fmt) << 8) ^ prim;
    pc.data = d;
    pc.bytes = size_t(count) * vs;
    if (hashAll) pc.hash = aurora::gx::pso_interp::piece_bytes_hash(d, pc.bytes);
    // the render pass is part of the identity, as in object_vertices: Z mode (BP 0x40) and blend mode (BP 0x41); a
    // blink draws the eye pieces with another blend, so they lose their exact partner there too
    uint64_t id = (0xCBF29CE484222325ull ^ pc.group ^ (uint64_t(bp[0x94]) << 40)) * 0x100000001B3ull;
    uint64_t passId = (0x9E3779B97F4A7C15ull ^ bp[0x40]) * 0x100000001B3ull;
    passId = (passId ^ (bp[0x41] & 0xFFFFu)) * 0x100000001B3ull;
    for (uint32_t v = 0; v < count; v++) {   // the bytes after the colours (texture coordinates): equality only
      const uint8_t* q = d + size_t(v) * vs;
      uint32_t k = colorEnd;
      for (; k + 8 <= vs; k += 8) { uint64_t w; std::memcpy(&w, q + k, 8); id = (id ^ w) * 0x100000001B3ull; id ^= id >> 29; }
      for (; k < vs; k++) id = (id ^ q[k]) * 0x100000001B3ull;
    }
    pc.identAnyPass = id;
    pc.ident = id ^ passId;
    pc.posAt = uint32_t(pos.size());
    pc.count = count;
    pos.resize(pos.size() + size_t(count) * 3);
    float* out = pos.data() + pc.posAt;
    for (uint32_t v = 0; v < count; v++)
      for (int k = 0; k < 3; k++) out[v * 3 + k] = bef(d + v * vs + k * 4);
    for (uint32_t v = 0; v < count; v++) { pc.cx += out[v * 3]; pc.cy += out[v * 3 + 1]; pc.cz += out[v * 3 + 2]; }
    pc.cx /= count; pc.cy /= count; pc.cz /= count;
    if (!std::isfinite(pc.cx) || !std::isfinite(pc.cy) || !std::isfinite(pc.cz)) { pos.resize(pc.posAt); return; }
    pieces.push_back(pc);
  }
  void walk(const uint8_t* p, size_t n, int depth) {
    size_t i = 0;
    while (i < n) {
      const uint8_t op = p[i];
      if (op == 0x00 || op == 0x48) { i++; continue; }
      if (op == 0x50 && i + 4 <= n && p[i + 1] == 0 && p[i + 2] == 0x53) { i += 4; continue; }
      if (op == 0x08) { if (i + 6 > n) return; cp[p[i + 1]] = be32(p + i + 2); i += 6; continue; }
      if (op == 0x61) { if (i + 5 > n) return; bp[p[i + 1]] = be32(p + i + 1) & 0xFFFFFFu; i += 5; continue; }
      if (op == 0x20 || op == 0x28 || op == 0x30 || op == 0x38) { i += 5; continue; }
      if (op == 0x10) { if (i + 5 > n) return; i += 5 + 4 * size_t((be32(p + i + 1) >> 16) + 1); continue; }
      if (op == 0x40) {
        if (i + 9 > n) return;
        const uint32_t addr = be32(p + i + 1) & 0x1FFFFFFFu, size = be32(p + i + 5);   // as guest_ptr
        dls++;
        if (depth < 2 && ram && size_t(addr) + size <= ramSize) walk(ram + addr, size, depth + 1);
        i += 9;
        continue;
      }
      if (op >= 0x80 && op <= 0xBF) {
        if (i + 3 > n) return;
        const uint32_t count = uint32_t(p[i + 1]) << 8 | p[i + 2];
        const int fmt = op & 7;
        const uint32_t vs = vsize(fmt);
        const size_t len = size_t(count) * vs;
        if (i + 3 + len > n) return;
        draws++;
        draw(op & 0xF8, fmt, count, vs, p + i + 3);
        i += 3 + len;
        continue;
      }
      stopOp = op; stopDepth = depth; stopAt = i; stopped++;
      return;   // an unknown command: stop (the pieces found so far still count)
    }
  }
};
// Lists of the last tick's pieces by a 64-bit key, each in draw order (pieces are added in draw order): open
// addressing to the list's first and last piece, `next` links the rest. Rebuilt every tick, nothing sorted.
struct PsoChainIndex {
  std::vector<uint64_t> keys;
  std::vector<int32_t> head, tail, next;
  uint32_t mask = 0;
  void reset(size_t n) {
    size_t cap = 64;
    while (cap < n * 2) cap <<= 1;
    keys.assign(cap, 0); head.assign(cap, -1); tail.assign(cap, -1); next.assign(n, -1);
    mask = uint32_t(cap - 1);
  }
  uint32_t slot(uint64_t k) const {
    uint32_t i = uint32_t((k * 0x9E3779B97F4A7C15ull) >> 32) & mask;
    while (head[i] >= 0 && keys[i] != k) i = (i + 1) & mask;
    return i;
  }
  void add(uint64_t k, uint32_t j) {
    const uint32_t i = slot(k);
    if (head[i] < 0) { keys[i] = k; head[i] = tail[i] = int32_t(j); }
    else { next[tail[i]] = int32_t(j); tail[i] = int32_t(j); }
  }
  int32_t first(uint64_t k) const { return head[slot(k)]; }
};
std::vector<PsoPrescanPiece> sPsoPrescanPrev;
std::vector<float> sPsoPrescanPrevPos;   // the last tick's positions (PsoPrescanPiece::posAt)
} // namespace

extern "C" void aurora_pso_interp_prescan(const void* fifo, unsigned size, const void* ram, unsigned ramSize) {
  using namespace aurora::gx;
  static const bool off = std::getenv("PSO_INTERP_CHAR_NATIVE") && std::getenv("PSO_INTERP_CHAR_NATIVE")[0] == '0';
  static const bool trace = std::getenv("PSO_INTERP_CHAR_TRACE") != nullptr;
  pso_interp::g_nativePieces.clear();
  if (off || !fifo || !size) { sPsoPrescanPrev.clear(); sPsoPrescanPrevPos.clear(); return; }
  static PsoPrescan scan;   // reused: its buffers keep their capacity from tick to tick
  scan.pieces.clear(); scan.pos.clear();
  scan.stopOp = scan.stopDepth = scan.stopped = scan.dls = scan.draws = 0; scan.stopAt = 0;
  scan.hashAll = trace;
  // 2026-11-26 (user: the blink fix slowed the whole game - city inner view 55-58 fps - for a rare effect seen only on
  // a character close to the camera): only pieces within 100 units of the camera (view space; battle_test close-ups
  // were marked at 25-100, the battle overview at 100-150, most marks at 800-15000 - scenery no one sees blink).
  // PSO_INTERP_CHAR_RANGE=<units>, 0 = any distance (the old behaviour).
  static const float range = [] { const char* e = std::getenv("PSO_INTERP_CHAR_RANGE"); return e ? float(std::atof(e)) : 100.f; }();
  // 2026-11-27 (user: an NPC walked up to "teleports" a few feet for a frame or two; recording npcstutter): a piece
  // crossing into the range had no partner in the last tick's scan (it was outside), a loose partner of another piece
  // disagreed in shape, and the whole run of pieces around it was drawn at the tick's pose for 2-3 ticks. Pieces are
  // scanned 25 units further (the camera moves ~1.5 a tick) and only those within the range are judged: one entering
  // it finds its own partner.
  scan.range2 = range > 0 ? (range + 25.f) * (range + 25.f) : 0;
  scan.judge2 = range > 0 ? range * range : 0;
  scan.ram = static_cast<const uint8_t*>(ram);
  scan.ramSize = ramSize;
  scan.walk(static_cast<const uint8_t*>(fifo), size, 0);
  auto& cur = scan.pieces;
  const float* curPos = scan.pos.data();
  const float* prevPos = sPsoPrescanPrevPos.data();
  if (trace) { pso_interp::g_prescanWhy.clear(); pso_interp::g_prescanAll.clear(); for (const auto& pc : cur) pso_interp::g_prescanAll.insert(pc.hash); }
  if (trace) {
    static unsigned shown = 0;
    if (shown++ < 40)
      std::fprintf(stdout, "  [interp-char] scan: %u bytes, %u draws, %u display lists, %zu pieces; stopped %u times (last op %02x depth %u at %zu)\n",
                   size, scan.draws, scan.dls, cur.size(), scan.stopped, scan.stopOp, scan.stopDepth, scan.stopAt);
  }
  // where a piece of the last tick is now: moved with the world camera (D^-1) or left in view space (as dist())
  std::remove_cv_t<decltype(pso_interp::g_d)> dinv{};
  const bool haveD = pso_interp::g_dValid && pso_interp::inverse(pso_interp::g_d, dinv);
  const float* di = pso_interp::f(dinv);
  const auto moved = [&](float x, float y, float z, int r) {
    return haveD ? di[r * 4] * x + di[r * 4 + 1] * y + di[r * 4 + 2] * z + di[r * 4 + 3] : (r == 0 ? x : r == 1 ? y : z);
  };
  // Partner search (2026-11-26, the city's inner view: ~2700 pieces a tick, most of a few shape groups - every piece
  // walked every last-tick piece of its group, before every present of the tick). The last tick's pieces go into lists
  // in draw order by group, by identity (exact partners, pass 0), by identity in any render pass (the other-pass
  // check) and by 8-unit cell of the centre moved with the camera and in view space (loose partners lie within 4
  // units, pass 1: the cells the piece's 4-unit box touches hold them all). Each search walks its list, or the cells'
  // pieces put back in draw order, in the order the group walk met them - the same decisions. A last-tick piece whose
  // moved centre is not finite (its NaN distance passed the old test) is always a loose candidate. The moved centres
  // are computed once.
  static PsoChainIndex byGroup, byIdent, byAnyPass, byMovedCell, byViewCell;
  static std::vector<float> prevMoved;
  static std::vector<uint32_t> prevOdd, loose;
  const size_t np = sPsoPrescanPrev.size();
  byGroup.reset(np); byIdent.reset(np); byAnyPass.reset(np); byMovedCell.reset(np); byViewCell.reset(np);
  prevMoved.resize(np * 3); prevOdd.clear();
  const auto cellOf = [](float v) { return int32_t(std::clamp(std::floor(v / 8.f), -1048576.f, 1048575.f)); };
  const auto cellKey = [](uint64_t group, int32_t x, int32_t y, int32_t z) {
    uint64_t k = (group ^ 0xD6E8FEB86659FD93ull) * 0x100000001B3ull;
    k = (k ^ uint32_t(x)) * 0x100000001B3ull; k = (k ^ uint32_t(y)) * 0x100000001B3ull;
    return (k ^ uint32_t(z)) * 0x100000001B3ull;
  };
  for (uint32_t j = 0; j < np; j++) {
    const auto& p = sPsoPrescanPrev[j];
    float* m = &prevMoved[j * 3];
    for (int r = 0; r < 3; r++) m[r] = moved(p.cx, p.cy, p.cz, r);
    byGroup.add(p.group, j); byIdent.add(p.ident, j); byAnyPass.add(p.identAnyPass, j);
    if (std::isfinite(m[0]) && std::isfinite(m[1]) && std::isfinite(m[2])) byMovedCell.add(cellKey(p.group, cellOf(m[0]), cellOf(m[1]), cellOf(m[2])), j);
    else prevOdd.push_back(j);
    byViewCell.add(cellKey(p.group, cellOf(p.cx), cellOf(p.cy), cellOf(p.cz)), j);
  }
  const auto looseCandidates = [&](const PsoPrescanPiece& c) {
    loose.clear();
    const int32_t x0 = cellOf(c.cx - 4.f), x1 = cellOf(c.cx + 4.f), y0 = cellOf(c.cy - 4.f), y1 = cellOf(c.cy + 4.f),
                  z0 = cellOf(c.cz - 4.f), z1 = cellOf(c.cz + 4.f);
    for (const PsoChainIndex* index : {&byMovedCell, &byViewCell})
      for (int32_t x = x0; x <= x1; x++)
        for (int32_t y = y0; y <= y1; y++)
          for (int32_t z = z0; z <= z1; z++)
            for (int32_t j = index->first(cellKey(c.group, x, y, z)); j >= 0; j = index->next[j]) loose.push_back(uint32_t(j));
    for (const uint32_t j : prevOdd) loose.push_back(j);
    std::sort(loose.begin(), loose.end());
    loose.erase(std::unique(loose.begin(), loose.end()), loose.end());
  };
  std::vector<uint32_t> changed, looseFails;
  std::vector<uint8_t> used(sPsoPrescanPrev.size(), 0);   // one partner per piece, as usedIn in object_vertices
  // closest-vertex cost of a pair, with the shape disagreement and the piece's size (as vertexCost)
  const auto pairCost = [&](const PsoPrescanPiece& c, const PsoPrescanPiece& p, float dm, float dv, float* shapeOut, float* sizeOut) {
    const bool view = dv < dm;
    double sum = 0, shape = 0, ext = 0;
    pso_interp::RigidFit fit;   // a piece that only rotated (a turning body) keeps its partner, as in object_vertices
    const size_t count = c.count;
    const float* cpos = curPos + c.posAt;
    const float pcen[3] = {view ? p.cx : moved(p.cx, p.cy, p.cz, 0), view ? p.cy : moved(p.cx, p.cy, p.cz, 1),
                           view ? p.cz : moved(p.cx, p.cy, p.cz, 2)};
    const float ccen[3] = {c.cx, c.cy, c.cz};
    for (size_t v = 0; v < count; v++) {
      const float* q = prevPos + p.posAt + v * 3;
      double co[3], po[3];
      for (int r = 0; r < 3; r++) {
        const float from = view ? q[r] : moved(q[0], q[1], q[2], r);
        const double dd = cpos[v * 3 + r] - from;
        co[r] = double(cpos[v * 3 + r]) - ccen[r];
        po[r] = double(from) - pcen[r];
        const double s = co[r] - po[r];
        sum += dd * dd; shape += s * s; ext += co[r] * co[r];
      }
      fit.add(co, po);
    }
    *sizeOut = float(std::sqrt(ext / count));
    *shapeOut = pso_interp::rotation_tolerant_shape(float(std::sqrt(shape / count)), *sizeOut, fit, count);
    return float(sum / count);
  };
  for (uint32_t i = 0; i < cur.size(); i++) {
    const auto& c = cur[i];
    const auto why = [&](int code) { if (trace) pso_interp::g_prescanWhy[c.hash] = code; };
    if (!c.judged) { why(7); continue; }   // in the margin beyond the range: a partner only
    if (byGroup.first(c.group) < 0) { why(0); continue; }
    // pass 0: exact partners (same texture coordinates and texture) within 8 units; pass 1: loose ones within 4
    bool decided = false;
    for (int pass = 0; pass < 2 && !decided; pass++) {
      int best = -1;
      float bestCost = 1e30f, bestShape = 0, bestSize = 0, bestPlain = 0, bestDeg = -1, bestRot = -1;
      uint32_t cands = 0, usedSkipped = 0;
      if (pass == 1) looseCandidates(c);
      int32_t chain = pass == 0 ? byIdent.first(c.ident) : -1;
      for (size_t q = 0;; q++) {
        uint32_t j;
        if (pass == 0) { if (chain < 0) break; j = uint32_t(chain); chain = byIdent.next[chain]; }
        else { if (q >= loose.size()) break; j = loose[q]; }
        const auto& p = sPsoPrescanPrev[j];
        if (p.group != c.group || (pass == 0 && p.ident != c.ident)) continue;
        const float mx = prevMoved[j * 3], my = prevMoved[j * 3 + 1], mz = prevMoved[j * 3 + 2];
        const float dm = (mx - c.cx) * (mx - c.cx) + (my - c.cy) * (my - c.cy) + (mz - c.cz) * (mz - c.cz);
        const float dv = (p.cx - c.cx) * (p.cx - c.cx) + (p.cy - c.cy) * (p.cy - c.cy) + (p.cz - c.cz) * (p.cz - c.cz);
        if (std::min(dm, dv) >= (pass == 0 ? 64.f : 16.f)) continue;
        if (used[j]) { usedSkipped++; continue; }   // taken by another piece within reach
        float shape = 0, size = 0;
        const float cost = pairCost(c, p, dm, dv, &shape, &size);
        cands++;
        if (cost < bestCost) {
          bestCost = cost; best = int(j); bestShape = shape; bestSize = size;
          bestPlain = pso_interp::g_lastShapePlain; bestDeg = pso_interp::g_lastShapeDegrees; bestRot = pso_interp::g_lastShapeRotated;
        }
      }
      if (best < 0) {
        // no exact partner: the same piece drawn in another render pass last tick (a blink draws the eye pieces with
        // another blend) - object_vertices cannot pair it, so its character is drawn at this tick's pose
        if (pass == 0) {
          bool passChanged = false;
          for (int32_t q = byAnyPass.first(c.identAnyPass); q >= 0; q = byAnyPass.next[q]) {
            const uint32_t j = uint32_t(q);
            const auto& p = sPsoPrescanPrev[j];
            if (used[j] || p.group != c.group || p.identAnyPass != c.identAnyPass || p.ident == c.ident) continue;
            const float dv = (p.cx - c.cx) * (p.cx - c.cx) + (p.cy - c.cy) * (p.cy - c.cy) + (p.cz - c.cz) * (p.cz - c.cz);
            const float mx = prevMoved[j * 3], my = prevMoved[j * 3 + 1], mz = prevMoved[j * 3 + 2];
            const float dm = (mx - c.cx) * (mx - c.cx) + (my - c.cy) * (my - c.cy) + (mz - c.cz) * (mz - c.cz);
            if (std::min(dm, dv) < 64.f) { passChanged = true; break; }
          }
          if (passChanged) {
            if (trace) {
              static unsigned shownPass = 0;
              if (shownPass++ < 400)
                std::fprintf(stdout, "  [interp-char] present %u: piece #%u (%u vertices at %.1f %.1f %.1f) render pass changed\n",
                             pso_interp::g_presentId, i, c.count, c.cx, c.cy, c.cz);
            }
            changed.push_back(i); why(6); decided = true; break;
          }
        }
        continue;   // no partner of this kind: the next pass
      }
      decided = true;
      if (bestShape > bestSize / 3.f + 0.3f && !pso_interp::unique_exact_partner(pass == 0, cands, usedSkipped)) {   // drawn unblended
        if (trace) {
          static unsigned shownShape = 0;
          if (shownShape++ < 400)
            std::fprintf(stdout, "  [interp-char] present %u: piece #%u (%u vertices at %.1f %.1f %.1f) pass %d shape %.2f size %.2f (plain %.2f, rotation %.0f deg leaves %.2f); %u candidates, %u used\n",
                         pso_interp::g_presentId, i, c.count, c.cx, c.cy, c.cz, pass, bestShape, bestSize, bestPlain, bestDeg, bestRot, cands, usedSkipped);
        }
        // 2026-12-06 (recording playerstutter): a shape failure no longer draws the whole character at the tick's pose -
        // only this piece is drawn as it is (object_vertices). Walking and turning characters failed the check every few
        // ticks (deforming hip and coat pieces, tiny pieces with identical twins close by, footstep triangles) and each
        // failure made the whole body jump. A blink changes the render pass (why 6), which still marks the character.
        // PSO_INTERP_CHAR_SHAPE=1: shape failures mark the character too (as before).
        // A face expression changes several pieces' texture coordinates at once (playerstutter present 34: 17 head
        // pieces, loose partners only): loose failures still mark the character when 3 or more lie together (below).
        static const bool shapeNative = std::getenv("PSO_INTERP_CHAR_SHAPE") && std::getenv("PSO_INTERP_CHAR_SHAPE")[0] == '1';
        if (shapeNative) changed.push_back(i);
        else if (pass == 1) looseFails.push_back(i);
        why(pass == 0 ? 5 : 3);
      }
      else { used[best] = 1; why(pass == 0 ? 1 : 2); }
    }
    if (!decided) why(4);
  }
  // each changed piece's character: the run of pieces around it in draw order that stay near it (a few far ones,
  // such as a foot, may lie between)
  constexpr float Radius = 15.f;
  constexpr int MaxMisses = 6;
  // loose shape failures: only a group of 3 or more within 4 units of each other (a face changing expression) marks
  // the character; a lone one (a footstep triangle) is just drawn as it is
  for (const uint32_t k : looseFails) {
    int near = 0;
    for (const uint32_t j : looseFails) {
      const float dx = cur[j].cx - cur[k].cx, dy = cur[j].cy - cur[k].cy, dz = cur[j].cz - cur[k].cz;
      if (dx * dx + dy * dy + dz * dz < 16.f) near++;
    }
    if (near >= 3) changed.push_back(k);
  }
  std::vector<uint8_t> mark(cur.size(), 0);
  for (const uint32_t k : changed) {
    if (mark[k]) continue;
    const auto near = [&](uint32_t j) {
      const float dx = cur[j].cx - cur[k].cx, dy = cur[j].cy - cur[k].cy, dz = cur[j].cz - cur[k].cz;
      return dx * dx + dy * dy + dz * dz < Radius * Radius;
    };
    uint32_t first = k, last = k;
    for (int64_t j = int64_t(k) - 1, misses = 0; j >= 0 && misses < MaxMisses; j--) { if (near(uint32_t(j))) { first = uint32_t(j); misses = 0; } else misses++; }
    for (uint32_t j = k + 1, misses = 0; j < cur.size() && misses < MaxMisses; j++) { if (near(j)) { last = j; misses = 0; } else misses++; }
    for (uint32_t j = first; j <= last; j++) {
      if (!mark[j] && !cur[j].hash) cur[j].hash = pso_interp::piece_bytes_hash(cur[j].data, cur[j].bytes);
      mark[j] = 1; pso_interp::g_nativePieces.insert(cur[j].hash);
    }
    if (trace)
      std::fprintf(stdout, "  [interp-char] present %u: piece #%u of %zu (%u vertices at %.1f %.1f %.1f) changed shape: pieces #%u-#%u drawn at this tick's pose\n",
                   pso_interp::g_presentId, k, cur.size(), cur[k].count, cur[k].cx, cur[k].cy, cur[k].cz, first, last);
  }
  sPsoPrescanPrev.swap(cur);          // the scan's buffers get the last tick's back: no allocation next tick
  sPsoPrescanPrevPos.swap(scan.pos);
}

extern "C" void aurora_pso_interp_present(float alpha, int newTick, const void* ram, unsigned ramSize) {
  static const bool faceTrace = std::getenv("PSO_FACE_TRACE") != nullptr;   // test aid (pso_face_trace)
  {   // PSO_INTERP_NEW_ALPHA=<0..1> (test aid): every tick's first present at this alpha, as live play often has right
      // after a camera cut (replays' clock rarely gives that)
    static const float forced = [] { const char* e = std::getenv("PSO_INTERP_NEW_ALPHA"); return e ? float(std::atof(e)) : -1.f; }();
    if (forced >= 0.f && newTick && alpha >= 1.f) alpha = forced;
  }
  if (faceTrace) { std::fprintf(stdout, "  [present] alpha %.3f new tick %d\n", alpha, newTick); std::fflush(stdout); }
  aurora::gx::pso_interp_profile::begin(newTick!=0);
  using namespace aurora::gx;
  if(fifo::pso_tick_measurements_enabled()){
    if(pso_interp_profile::enabled()){
      static unsigned presents=0;static size_t peak=0;
      const auto& records=fifo::sPsoTickMeasurements;
      peak=std::max(peak,records.capacity_bytes());
      if(++presents%120==0){std::fprintf(stdout,"  [tick-measure] hits=%llu misses=%llu owned_capacity_peak=%zu bytes\n",
        (unsigned long long)records.hits,(unsigned long long)records.misses,peak);std::fflush(stdout);}
    }
    fifo::sPsoTickMeasurements.begin(newTick!=0);
  }
  static GXState saved;
  static bool haveSaved = false;
  auto& st = g_gxState;
  if (newTick || !haveSaved) {
    const u8* oldBase = g_guestBase;
    const u8* newBase = static_cast<const u8*>(ram);
    if (oldBase != nullptr && newBase != nullptr && oldBase != newBase) {
      auto rebase = [&](const void*& p) {
        const u8* q = static_cast<const u8*>(p);
        if (q >= oldBase && q < oldBase + g_guestSize) p = newBase + (q - oldBase);
      };
      for (auto& a : st.arrays) { rebase(a.data); a.cachedRange = {}; }
      for (auto& t : st.loadedTextures) rebase(t.data);
    }
    GXAuroraSetGuestMemory(ram, ramSize);
    saved = st;
    haveSaved = true;
  } else {
    st = saved;
  }
  st.dirty = DirtyAll;
  {
    static const bool stats = std::getenv("PSO_INTERP_STATS") != nullptr;
    static unsigned presents;
    if (stats && ++presents % 300 == 0) {
      std::fprintf(stdout, "  [interp] last 300 presents: %llu matched, %llu unmatched, %llu matched but snapped%s; camera from %u agreeing draws, D.t=(%.3f %.3f %.3f); CPU-animated pieces blended %llu, unmatched %llu; screen sprites blended %llu, unmatched %llu; texture matrices blended %llu\n",
                   (unsigned long long)pso_interp::g_statBlend, (unsigned long long)pso_interp::g_statMiss,
                   (unsigned long long)pso_interp::g_statSnap, pso_interp::g_camValid ? "" : " (no camera)",
                   pso_interp::g_dValid ? pso_interp::g_dCount : 0u, pso_interp::f(pso_interp::g_d)[3],
                   pso_interp::f(pso_interp::g_d)[7], pso_interp::f(pso_interp::g_d)[11],
                   (unsigned long long)pso_interp::g_statObjBlend, (unsigned long long)pso_interp::g_statObjMiss,
                   (unsigned long long)pso_interp::g_statSpriteBlend, (unsigned long long)pso_interp::g_statSpriteMiss,
                   (unsigned long long)pso_interp::g_statTexBlend);
      std::fprintf(stdout, "  [interp-loose] pieces/sprites: loose matches %llu, misses without identity %llu, too far %llu; "
                   "matrix draws: no partner %llu, loose partner %llu, other rigid group %llu; camera takeovers blocked %llu\n",
                   (unsigned long long)pso_interp::g_statLooseBlend, (unsigned long long)pso_interp::g_statMissNoSig,
                   (unsigned long long)pso_interp::g_statMissFar, (unsigned long long)pso_interp::g_statNearMiss,
                   (unsigned long long)pso_interp::g_statNearLoose, (unsigned long long)pso_interp::g_statNearGroup,
                   (unsigned long long)pso_interp::g_statTakeoverBlocked);
      pso_interp::g_statLooseBlend = pso_interp::g_statMissNoSig = pso_interp::g_statMissFar = 0;
      pso_interp::g_statNearMiss = pso_interp::g_statNearLoose = 0;
      pso_interp::g_statNearGroup = pso_interp::g_statTakeoverBlocked = 0;
      std::fprintf(stdout, "  [interp-spawn] faded unmatched particle quads %llu; CPU-animated pieces matched in view space %llu\n",
                   (unsigned long long)pso_interp::g_statSpawnFade, (unsigned long long)pso_interp::g_statObjViewSpace);
      pso_interp::g_statSpawnFade = pso_interp::g_statObjViewSpace = 0;
      std::fprintf(stdout, "  [interp-cpu] view-space matrix corrections %llu, with matrix partner %llu\n",
                   (unsigned long long)pso_interp::g_statCpuCamera,
                   (unsigned long long)pso_interp::g_statCpuCameraMatched);
      pso_interp::g_statCpuCamera = pso_interp::g_statCpuCameraMatched = 0;
      pso_interp::g_statSpriteBlend = pso_interp::g_statSpriteMiss = 0;
      pso_interp::g_statObjBlend = pso_interp::g_statObjMiss = pso_interp::g_statTexBlend = 0;
      std::fflush(stdout);
      pso_interp::g_statBlend = pso_interp::g_statMiss = pso_interp::g_statSnap = 0;
    }
  }
  // Inspect keeps alpha at 1: the exact picture, with the status of every draw
  pso_interp::g_probe = pso_ui_interp::probe = fifo::sPsoInspect;
  {   // the tick's screen captures again where the last present bound its own copies (copy_tex)
    bool changed = false;
    for (const auto& r : pso_interp::g_copyRestore) {
      const auto it = g_gxState.copyTextures.find(r.dest);
      if (it != g_gxState.copyTextures.end() && it->second.handle == r.bound) { it->second = r.tick; changed = true; }
    }
    pso_interp::g_copyRestore.clear();
    if (changed) texture::invalidate_bindings();
  }
  pso_interp::begin_present(alpha, newTick != 0, true);
  if (newTick) pso_interp::objects_new_tick();
  pso_ui_interp::begin(alpha,newTick!=0,pso_ui_interp::enabled()&&!pso_interp::g_screenCopyLast);
  if(pso_ui_interp::enabled()&&std::getenv("PSO_INTERP_STATS")) {
    static unsigned count;
    if(++count%300==0){std::fprintf(stdout,"  [ui-interp] tags=%zu accepted=%llu moving=%llu fading=%llu rejected=%llu\n",pso_ui_interp::tags.size(),
      (unsigned long long)pso_ui_interp::accepted,(unsigned long long)pso_ui_interp::moving,(unsigned long long)pso_ui_interp::fading,(unsigned long long)pso_ui_interp::rejected);std::fflush(stdout);}
    if(count%300==0){std::fprintf(stdout,"  [ui-native] text=%llu moving=%llu parts=%llu moving=%llu\n",
      (unsigned long long)pso_ui_interp::textAccepted,(unsigned long long)pso_ui_interp::textMoving,
      (unsigned long long)pso_ui_interp::partAccepted,(unsigned long long)pso_ui_interp::partMoving);std::fflush(stdout);}
  }
}

extern "C" void aurora_pso_ws_automatic(int enabled) {
  aurora::gx::fifo::sPsoAutomatic.store(enabled!=0,std::memory_order_release);
}

// PSO recomp patch (widescreen screen markers): one call per game frame, before its FIFO is written
extern "C" void aurora_pso_ws_frame(void) {
  aurora::gx::fifo::sPsoTickMeasurements.disable();
  aurora::gx::fifo::sPsoFrameGen.fetch_add(1, std::memory_order_release);
}
