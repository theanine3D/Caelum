#include "gx.hpp"

#include "pipeline.hpp"
#include "texture.hpp"
#include "../dolphin/vi/vi_internal.hpp"
#include "../webgpu/gpu.hpp"
#include "../internal.hpp"
#include "../window.hpp"
#include "../gfx/resources.hpp"
#include "../gfx/recording.hpp"
#include "../gfx/pso_post_aa.hpp"
#include "../gfx/resource_cache.hpp"
#include "../gfx/texture.hpp"
#include "gx_fmt.hpp"
#include "pso_shadow.hpp"
#include "pso_shadow_quality.hpp"
#include "../gfx/clear.hpp"

#include <absl/container/flat_hash_map.h>
#include <tracy/Tracy.hpp>

#include <atomic>
#include <bit>
#include <cfloat>
#include <cmath>
#include <mutex>
#include <utility>

static aurora::Module Log("aurora::gx");

namespace aurora::gx {
using webgpu::g_device;
using webgpu::g_graphicsConfig;

GXState g_gxState{};
wgpu::BindGroup g_emptyTextureBindGroup;

namespace pso_shadow {
static std::atomic<int> requested{0};
static std::atomic<int> effective{-1};
static bool armed, capturing, inPass;
static unsigned targetWidth, targetHeight;
static float scaleX, scaleY;
static int desired_quality() {
  if (const char* env = std::getenv("PSO_SHADOW_QUALITY")) return valid_quality(std::atoi(env));
  return requested.load();
}
void request(int quality) noexcept { requested.store(valid_quality(quality)); effective.store(-1); }
bool active() noexcept { return inPass; }
void new_frame() noexcept {
  armed = capturing = false;
  if (!desired_quality() && targetWidth) {
    gfx::release_offscreen_cache(targetWidth, targetHeight);
    targetWidth = targetHeight = 0;
  }
}
void marker(unsigned kind) noexcept {
  if (kind == 1) { armed = true; capturing = false; }
  if (kind == 2) { capturing = true; armed = false; }
}
void begin_draw() noexcept {
  if (!armed || inPass) return;
  const auto& vp = g_gxState.logicalViewport;
  if (vp.width != 256.f || vp.height != 256.f) return;
  armed = false;
  const int quality = desired_quality();
  const auto [fw, fh] = logical_fb_size();
  const auto [tw, th] = gfx::get_render_target_size();
  const bool native = g_gxState.viewportPolicy == AURORA_VIEWPORT_NATIVE;
  const unsigned bw = native || !fw ? 256 : std::max(1u, unsigned(std::lround(256.f * tw / fw)));
  const unsigned bh = native || !fh ? 256 : std::max(1u, unsigned(std::lround(256.f * th / fh)));
  wgpu::Limits limits{};
  webgpu::g_device.GetLimits(&limits);
  const auto chosen = choose_size(bw, bh, quality, limits.maxTextureDimension2D);
  effective.store(chosen.quality);
  if (chosen.quality != quality) {
    static uint64_t last{};
    const uint64_t key = (uint64_t(bw) << 32) ^ (uint64_t(bh) << 8) ^ quality;
    if (key != last) {
      last = key;
      Log.warn("Shadow Quality: requested level {}, using {} ({}x{}, adapter/budget limit)", quality,
               chosen.quality, chosen.width, chosen.height);
    }
  }
  if (std::getenv("PSO_SHADOW_TRACE")) {
    static unsigned n;
    if (n++ < 80) std::printf("[shadow-quality] requested=%d effective=%d baseline=%ux%u render=%ux%u\n",
                            quality, chosen.quality, bw, bh, chosen.width, chosen.height);
  }
  if (!chosen.quality || gfx::is_offscreen()) return;
  if (targetWidth && (targetWidth != chosen.width || targetHeight != chosen.height))
    gfx::release_offscreen_cache(targetWidth, targetHeight);
  targetWidth = chosen.width; targetHeight = chosen.height;
  scaleX = targetWidth / 256.f; scaleY = targetHeight / 256.f;
  gfx::begin_offscreen(targetWidth, targetHeight);
  inPass = true;
  // Each capture starts with the same clear value used by the previous shadow
  // copy. Clear the border too; it must never contain a previous silhouette.
  gfx::push_draw_command(gfx::clear::DrawData{
      .pipeline = gfx::pipeline_ref(gfx::clear::PipelineConfig{}),
      .color = wgpu::Color{g_gxState.clearColor.x(), g_gxState.clearColor.y(),
                           g_gxState.clearColor.z(), g_gxState.clearColor.w()},
      .depth = UseReversedZ ? 0.f : 1.f});
  set_render_viewport(viewport(vp));
  set_render_scissor(scissor(g_gxState.logicalScissor));
  g_gxState.dirty |= DirtyPipeline | DirtyUniform;
}
gfx::Viewport viewport(const gfx::Viewport& v) noexcept {
  auto out = v; out.left *= scaleX; out.top *= scaleY; out.width *= scaleX; out.height *= scaleY; return out;
}
gfx::ClipRect scissor(const gfx::ClipRect& r) noexcept {
  const int l = std::clamp(int(std::floor(r.x * scaleX)), 0, int(targetWidth));
  const int t = std::clamp(int(std::floor(r.y * scaleY)), 0, int(targetHeight));
  const int right = std::clamp(int(std::ceil((r.x + r.width) * scaleX)), l, int(targetWidth));
  const int bottom = std::clamp(int(std::ceil((r.y + r.height) * scaleY)), t, int(targetHeight));
  return {l, t, right - l, bottom - t};
}
void size(unsigned& w, unsigned& h) noexcept { w = targetWidth; h = targetHeight; }
void finish_copy(bool color, bool alpha, bool depth) noexcept {
  if (!inPass || !capturing) return;
  inPass = false; capturing = false;
  gfx::end_offscreen();
  // The game's copy clears the EFB. Preserve that side effect on the suspended
  // EFB as well as on our offscreen target, including partial channel masks.
  if (color || alpha || depth)
    gfx::push_draw_command(gfx::clear::DrawData{
        .pipeline = gfx::pipeline_ref(gfx::clear::PipelineConfig{
            .clearColor = color, .clearAlpha = alpha, .clearDepth = depth}),
        .color = wgpu::Color{g_gxState.clearColor.x(), g_gxState.clearColor.y(),
                             g_gxState.clearColor.z(), g_gxState.clearColor.w()},
        .depth = clear_depth_value()});
  set_render_viewport(map_logical_viewport(g_gxState.logicalViewport));
  set_render_scissor(map_logical_scissor(g_gxState.logicalScissor));
  g_gxState.dirty |= DirtyPipeline | DirtyUniform;
}
} // namespace pso_shadow
extern "C" void aurora_pso_set_shadow_quality(int quality) { pso_shadow::request(quality); }
extern "C" int aurora_pso_shadow_quality_effective() { return pso_shadow::effective.load(); }

namespace {
wgpu::Sampler sEmptySampler;
wgpu::Texture sEmptyTexture;
wgpu::TextureView sEmptyTextureView;
std::mutex sBindGroupLayoutMutex;
absl::flat_hash_map<u32, wgpu::BindGroupLayout> sUniformBindGroupLayouts;
absl::flat_hash_map<u32, std::pair<wgpu::BindGroupLayout, wgpu::BindGroupLayout>> sTextureBindGroupLayouts;
wgpu::BindGroupLayout sTextureBindGroupLayout;
wgpu::BindGroupLayout sSamplerBindGroupLayout;
wgpu::PipelineLayout sPipelineLayout;

std::atomic<int> sPendingViewportPolicy{-1};

template <typename T>
T round_away_from_zero(float value) noexcept {
  return static_cast<T>(value < 0.0f ? std::floor(value) : std::ceil(value));
}

std::pair<f32, f32> polygon_offset_for_cull_mode(GXCullMode cullMode) noexcept {
  if (cullMode == GX_CULL_FRONT) {
    return {g_gxState.backOffset, g_gxState.backScale};
  }
  return {g_gxState.frontOffset, g_gxState.frontScale};
}

wgpu::BlendFactor to_blend_factor(GXBlendFactor fac, bool isDst) {
  switch (fac) {
    DEFAULT_FATAL("invalid blend factor {}", underlying(fac));
  case GX_BL_ZERO:
    return wgpu::BlendFactor::Zero;
  case GX_BL_ONE:
    return wgpu::BlendFactor::One;
  case GX_BL_SRCCLR: // + GX_BL_DSTCLR
    if (isDst) {
      return wgpu::BlendFactor::Src;
    } else {
      return wgpu::BlendFactor::Dst;
    }
  case GX_BL_INVSRCCLR: // + GX_BL_INVDSTCLR
    if (isDst) {
      return wgpu::BlendFactor::OneMinusSrc;
    } else {
      return wgpu::BlendFactor::OneMinusDst;
    }
  case GX_BL_SRCALPHA:
    return wgpu::BlendFactor::SrcAlpha;
  case GX_BL_INVSRCALPHA:
    return wgpu::BlendFactor::OneMinusSrcAlpha;
  case GX_BL_DSTALPHA:
    return wgpu::BlendFactor::DstAlpha;
  case GX_BL_INVDSTALPHA:
    return wgpu::BlendFactor::OneMinusDstAlpha;
  }
}

wgpu::CompareFunction to_compare_function(GXCompare func) {
  switch (func) {
    DEFAULT_FATAL("invalid depth fn {}", underlying(func));
  case GX_NEVER:
    return wgpu::CompareFunction::Never;
  case GX_LESS:
    return UseReversedZ ? wgpu::CompareFunction::Greater : wgpu::CompareFunction::Less;
  case GX_EQUAL:
    return wgpu::CompareFunction::Equal;
  case GX_LEQUAL:
    return UseReversedZ ? wgpu::CompareFunction::GreaterEqual : wgpu::CompareFunction::LessEqual;
  case GX_GREATER:
    return UseReversedZ ? wgpu::CompareFunction::Less : wgpu::CompareFunction::Greater;
  case GX_NEQUAL:
    return wgpu::CompareFunction::NotEqual;
  case GX_GEQUAL:
    return UseReversedZ ? wgpu::CompareFunction::LessEqual : wgpu::CompareFunction::GreaterEqual;
  case GX_ALWAYS:
    return wgpu::CompareFunction::Always;
  }
}

wgpu::BlendState to_blend_state(GXBlendMode mode, GXBlendFactor srcFac, GXBlendFactor dstFac, GXLogicOp op,
                                u32 dstAlpha) {
  wgpu::BlendComponent colorBlendComponent;
  switch (mode) {
    DEFAULT_FATAL("unsupported blend mode {}", underlying(mode));
  case GX_BM_NONE:
    colorBlendComponent = {
        .operation = wgpu::BlendOperation::Add,
        .srcFactor = wgpu::BlendFactor::One,
        .dstFactor = wgpu::BlendFactor::Zero,
    };
    break;
  case GX_BM_BLEND:
    colorBlendComponent = {
        .operation = wgpu::BlendOperation::Add,
        .srcFactor = to_blend_factor(srcFac, false),
        .dstFactor = to_blend_factor(dstFac, true),
    };
    break;
  case GX_BM_SUBTRACT:
    colorBlendComponent = {
        .operation = wgpu::BlendOperation::ReverseSubtract,
        .srcFactor = wgpu::BlendFactor::One,
        .dstFactor = wgpu::BlendFactor::One,
    };
    break;
  case GX_BM_LOGIC:
    switch (op) {
      DEFAULT_FATAL("unsupported logic op {}", underlying(op));
    case GX_LO_CLEAR:
      colorBlendComponent = {
          .operation = wgpu::BlendOperation::Add,
          .srcFactor = wgpu::BlendFactor::Zero,
          .dstFactor = wgpu::BlendFactor::Zero,
      };
      break;
    case GX_LO_COPY:
      colorBlendComponent = {
          .operation = wgpu::BlendOperation::Add,
          .srcFactor = wgpu::BlendFactor::One,
          .dstFactor = wgpu::BlendFactor::Zero,
      };
      break;
    case GX_LO_NOOP:
      colorBlendComponent = {
          .operation = wgpu::BlendOperation::Add,
          .srcFactor = wgpu::BlendFactor::Zero,
          .dstFactor = wgpu::BlendFactor::One,
      };
      break;
    }
    break;
  }
  wgpu::BlendComponent alphaBlendComponent;
  if (dstAlpha != UINT32_MAX) {
    alphaBlendComponent = wgpu::BlendComponent{
        .operation = wgpu::BlendOperation::Add,
        .srcFactor = wgpu::BlendFactor::Constant,
        .dstFactor = wgpu::BlendFactor::Zero,
    };
  } else {
    alphaBlendComponent = colorBlendComponent;
  }
  return {
      .color = colorBlendComponent,
      .alpha = alphaBlendComponent,
  };
}

wgpu::ColorWriteMask to_write_mask(bool colorUpdate, bool alphaUpdate) {
  wgpu::ColorWriteMask writeMask = wgpu::ColorWriteMask::None;
  if (colorUpdate) {
    writeMask |= wgpu::ColorWriteMask::Red | wgpu::ColorWriteMask::Green | wgpu::ColorWriteMask::Blue;
  }
  if (alphaUpdate) {
    writeMask |= wgpu::ColorWriteMask::Alpha;
  }
  return writeMask;
}

wgpu::PrimitiveState to_primitive_state(GXCullMode gx_cullMode) {
  auto cullMode = wgpu::CullMode::None;
  switch (gx_cullMode) {
    DEFAULT_FATAL("unsupported cull mode {}", underlying(gx_cullMode));
  case GX_CULL_FRONT:
    cullMode = wgpu::CullMode::Front;
    break;
  case GX_CULL_BACK:
    cullMode = wgpu::CullMode::Back;
    break;
  case GX_CULL_NONE:
    break;
  }
  return {
      .topology = wgpu::PrimitiveTopology::TriangleList,
      .stripIndexFormat = wgpu::IndexFormat::Undefined,
      .frontFace = wgpu::FrontFace::CW,
      .cullMode = cullMode,
  };
}
} // namespace

void set_viewport_policy(AuroraViewportPolicy policy) noexcept {
  sPendingViewportPolicy.store(policy, std::memory_order_release);
}

void update() noexcept {
  if (const int pending = sPendingViewportPolicy.exchange(-1, std::memory_order_acq_rel); pending != -1) {
    const auto policy = static_cast<AuroraViewportPolicy>(pending);
    g_gxState.viewportPolicy = policy;
    window::set_frame_buffer_aspect_fit(policy == AURORA_VIEWPORT_FIT);
  }
}

Vec2<uint32_t> logical_fb_size() noexcept {
  return gfx::is_offscreen() ? gfx::get_render_target_size() : vi::configured_fb_size();
}


// PSO recomp patch (widescreen, pso_ep3_widescreen_plan.md steps 1-2): with widescreen on and a window wider than
// the game's 4:3 picture, the game's logical screen is centred in the window at its true aspect, viewports are
// widened around their (centre-anchored) middle and every draw's clip-space X is multiplied by
// pso_wide_factor() (< 1). 3D gets a wider horizontal view (Hor+), 2D keeps its proportions, centred.
// Off-screen render targets are left alone. Widescreen off = the unchanged stretch mapping.
bool g_psoWidescreen = false;
bool g_psoClampUiUv = false;

static bool pso_wide_params(float& s, float& pad, float& f) noexcept {
  if (!g_psoWidescreen || gfx::is_offscreen() || g_gxState.viewportPolicy == AURORA_VIEWPORT_NATIVE) return false;
  const auto [lw, lh] = logical_fb_size();
  const auto [tw, th] = gfx::get_render_target_size();
  if (lw == 0 || lh == 0 || tw == 0 || th == 0) return false;
  s = static_cast<float>(th) / static_cast<float>(lh);
  const float gameW = static_cast<float>(lw) * s;
  if (gameW >= static_cast<float>(tw) - 0.5f) return false;   // window not wider than the game: nothing to do
  pad = (static_cast<float>(tw) - gameW) * 0.5f;
  f = gameW / static_cast<float>(tw);
  return true;
}

// only viewports spanning the game's whole width are widened (Hor+); smaller ones (shadow maps, 3D previews in UI
// windows) are just centred at the true scale, so the squeeze applies to full-width viewports only
static bool pso_full_width(const gfx::Viewport& v) noexcept {
  const auto [lw, lh] = logical_fb_size();
  // PSO sets its full-screen viewport at left 2 (GX's 342 origin), width 640: allow a few pixels either way
  return v.left <= 8.f && v.left + v.width >= static_cast<float>(lw) - 8.f;
}

float g_psoDrawScale = 1.f;
float g_psoDrawPivotX = 0.f, g_psoDrawPivotY = 0.f;
float g_psoNoclipSX = 1.f, g_psoNoclipSY = 1.f, g_psoNoclipOX = 0.f, g_psoNoclipOY = 0.f;
float g_psoDrawOffX = 0.f;
int g_psoDrawAnchor = 0;   // command_processor.cpp: the current draw's anchor (PsoAnchor*), 0 = centre

float pso_wide_factor() noexcept {
  float s, pad, f;
  if (g_psoDrawAnchor == PsoAnchorStretch) return 1.f;
  return pso_wide_params(s, pad, f) && pso_full_width(g_gxState.logicalViewport) ? f : 1.f;
}

// clip-space X shift for left / right anchored 2D: moves the element from the centred 4:3 picture's edge to the
// window's edge
float pso_wide_offset() noexcept {
  if (g_psoDrawAnchor != PsoAnchorLeft && g_psoDrawAnchor != PsoAnchorRight) return 0.f;
  const float f = pso_wide_factor_screen();
  return g_psoDrawAnchor == PsoAnchorLeft ? f - 1.f : 1.f - f;
}

float pso_wide_factor_screen() noexcept {
  float s, pad, f;
  return pso_wide_params(s, pad, f) && pso_full_width(g_gxState.logicalViewport) ? f : 1.f;
}

extern "C" float aurora_pso_wide_screen_factor_impl() noexcept {
  float s, pad, f;
  return pso_wide_params(s, pad, f) ? f : 1.f;
}

gfx::Viewport map_logical_viewport(const gfx::Viewport& logicalViewport) noexcept {
  if (pso_shadow::active()) return pso_shadow::viewport(logicalViewport);
  if (g_gxState.viewportPolicy == AURORA_VIEWPORT_NATIVE) {
    return logicalViewport;
  }
  {
    float s, pad, f;
    if (pso_wide_params(s, pad, f)) {
      const float cx = pad + (logicalViewport.left + logicalViewport.width * 0.5f) * s;
      const float w = logicalViewport.width * s / (pso_full_width(logicalViewport) ? f : 1.f);
      return {
          .left = cx - w * 0.5f,
          .top = logicalViewport.top * s,
          .width = w,
          .height = logicalViewport.height * s,
          .znear = logicalViewport.znear,
          .zfar = logicalViewport.zfar,
      };
    }
  }

  const auto [logicalFbWidth, logicalFbHeight] = logical_fb_size();
  const auto [targetWidth, targetHeight] = gfx::get_render_target_size();
  if (logicalFbWidth == 0 || logicalFbHeight == 0 || targetWidth == 0 || targetHeight == 0) {
    return logicalViewport;
  }

  const float scaleX = static_cast<float>(targetWidth) / static_cast<float>(logicalFbWidth);
  const float scaleY = static_cast<float>(targetHeight) / static_cast<float>(logicalFbHeight);
  return {
      .left = logicalViewport.left * scaleX,
      .top = logicalViewport.top * scaleY,
      .width = logicalViewport.width * scaleX,
      .height = logicalViewport.height * scaleY,
      .znear = logicalViewport.znear,
      .zfar = logicalViewport.zfar,
  };
}

gfx::ClipRect map_logical_scissor(const gfx::ClipRect& logicalScissor) noexcept {
  if (pso_shadow::active()) return pso_shadow::scissor(logicalScissor);
  {   // the scene's black border rows (a full-width scissor starting a few rows down), for the bloom composite
    const auto [lw, lh] = logical_fb_size();
    if (logicalScissor.y >= 1 && logicalScissor.y <= 4 && logicalScissor.x <= 4 &&
        logicalScissor.x + logicalScissor.width >= static_cast<int32_t>(lw) - 4 &&
        logicalScissor.y + logicalScissor.height >= static_cast<int32_t>(lh) - 4)
      gfx::pso_post_aa::note_scene_border(logicalScissor.y, static_cast<int>(lh));
  }
  if (g_gxState.viewportPolicy == AURORA_VIEWPORT_NATIVE) {
    return logicalScissor;
  }
  {
    float s, pad, f;
    if (pso_wide_params(s, pad, f)) {
      // a scissor spanning the game's whole width opens to the whole window; smaller ones stay centre-anchored
      const auto [lw, lh] = logical_fb_size();
      const auto [tw, th] = gfx::get_render_target_size();
      const bool full = logicalScissor.x <= 8 && logicalScissor.x + logicalScissor.width >= static_cast<int32_t>(lw) - 8;
      const float left = full ? 0.f : pad + static_cast<float>(logicalScissor.x) * s;
      const float right = full ? static_cast<float>(tw) : pad + static_cast<float>(logicalScissor.x + logicalScissor.width) * s;
      const auto l = std::clamp(static_cast<int32_t>(std::floor(left)), 0, static_cast<int32_t>(tw));
      const auto t = std::clamp(static_cast<int32_t>(std::floor(logicalScissor.y * s)), 0, static_cast<int32_t>(th));
      const auto r = std::clamp(static_cast<int32_t>(std::ceil(right)), l, static_cast<int32_t>(tw));
      const auto b = std::clamp(static_cast<int32_t>(std::ceil((logicalScissor.y + logicalScissor.height) * s)), t,
                                static_cast<int32_t>(th));
      return {.x = l, .y = t, .width = r - l, .height = b - t};
    }
  }

  const auto [logicalFbWidth, logicalFbHeight] = logical_fb_size();
  const auto [targetWidth, targetHeight] = gfx::get_render_target_size();
  if (logicalFbWidth == 0 || logicalFbHeight == 0 || targetWidth == 0 || targetHeight == 0) {
    return logicalScissor;
  }

  const float scaleX = static_cast<float>(targetWidth) / static_cast<float>(logicalFbWidth);
  const float scaleY = static_cast<float>(targetHeight) / static_cast<float>(logicalFbHeight);

  const float left = static_cast<float>(logicalScissor.x) * scaleX;
  const float top = static_cast<float>(logicalScissor.y) * scaleY;
  const float right = static_cast<float>(logicalScissor.x + logicalScissor.width) * scaleX;
  const float bottom = static_cast<float>(logicalScissor.y + logicalScissor.height) * scaleY;

  const auto mappedLeft = std::clamp(static_cast<int32_t>(std::floor(left)), 0, static_cast<int32_t>(targetWidth));
  const auto mappedTop = std::clamp(static_cast<int32_t>(std::floor(top)), 0, static_cast<int32_t>(targetHeight));
  const auto mappedRight =
      std::clamp(static_cast<int32_t>(std::ceil(right)), mappedLeft, static_cast<int32_t>(targetWidth));
  const auto mappedBottom =
      std::clamp(static_cast<int32_t>(std::ceil(bottom)), mappedTop, static_cast<int32_t>(targetHeight));

  return {
      .x = mappedLeft,
      .y = mappedTop,
      .width = mappedRight - mappedLeft,
      .height = mappedBottom - mappedTop,
  };
}

void set_logical_viewport(const gfx::Viewport& viewport) noexcept {
  if (viewport.left != g_gxState.logicalViewport.left || viewport.width != g_gxState.logicalViewport.width ||
      viewport.height != g_gxState.logicalViewport.height) {
    g_gxState.dirty |= DirtyUniform;
  }
  g_gxState.logicalViewport = viewport;
  set_render_viewport(map_logical_viewport(viewport));
}

void set_render_viewport(const gfx::Viewport& viewport) noexcept {
  if (viewport.left != g_gxState.renderViewport.left || viewport.width != g_gxState.renderViewport.width ||
      viewport.height != g_gxState.renderViewport.height) {
    g_gxState.dirty |= DirtyUniform;
  }
  g_gxState.renderViewport = viewport;
  gfx::set_viewport(viewport);
}

void set_logical_scissor(const gfx::ClipRect& scissor) noexcept {
  g_gxState.logicalScissor = scissor;
  set_render_scissor(map_logical_scissor(g_gxState.logicalScissor));
}

void set_render_scissor(const gfx::ClipRect& scissor) noexcept {
  g_gxState.renderScissor = scissor;
  gfx::set_scissor(scissor);
}

const gfx::TextureBind& get_texture(GXTexMapID id) noexcept { return g_gxState.textures[static_cast<size_t>(id)]; }

wgpu::RenderPipeline build_pipeline(const PipelineConfig& config, const gfx::RenderTargetLayout& layout,
                                    ArrayRef<wgpu::VertexBufferLayout> vtxBuffers, wgpu::ShaderModule shader,
                                    const char* label) noexcept {
  ZoneScoped;
  const float depthBias = (UseReversedZ ? -1.0f : 1.0f) * std::bit_cast<float>(config.polygonOffsetBits);
  const float depthBiasSlopeScale = (UseReversedZ ? -1.0f : 1.0f) * std::bit_cast<float>(config.polygonOffsetScaleBits);
  const float depthBiasClamp = webgpu::g_hasCoreFeatures ? std::bit_cast<float>(config.polygonOffsetClampBits) : 0.0f;
  const bool writesDepth = config.depthCompare && config.depthUpdate;
  const wgpu::DepthStencilState depthStencil{
      .format = layout.depthStencilFormat,
      .depthWriteEnabled = writesDepth,
      .depthCompare = config.depthCompare ? to_compare_function(config.depthFunc) : wgpu::CompareFunction::Always,
      .depthBias = round_away_from_zero<int32_t>(depthBias),
      .depthBiasSlopeScale = depthBiasSlopeScale,
      .depthBiasClamp = depthBiasClamp,
  };
  const auto blendState =
      to_blend_state(config.blendMode, config.blendFacSrc, config.blendFacDst, config.blendOp, config.dstAlpha);
  std::array<wgpu::ColorTargetState, gfx::MaxColorAttachments> colorTargets{};
  for (uint32_t i = 0; i < layout.colorAttachmentCount; ++i) {
    colorTargets[i] = {
        .format = layout.colorAttachments[i].format,
        .writeMask = layout.colorAttachments[i].semantic == gfx::ColorAttachmentSemantic::Normal && writesDepth
                         ? wgpu::ColorWriteMask::All
                         : wgpu::ColorWriteMask::None,
    };
  }
  colorTargets[gfx::SceneColorAttachmentIndex].blend = &blendState;
  colorTargets[gfx::SceneColorAttachmentIndex].writeMask = to_write_mask(config.colorUpdate, config.alphaUpdate);
  const wgpu::FragmentState fragmentState{
      .module = shader,
      .entryPoint = "fs_main",
      .targetCount = layout.colorAttachmentCount,
      .targets = colorTargets.data(),
  };
  const wgpu::RenderPipelineDescriptor descriptor{
      .label = label,
      .layout = sPipelineLayout,
      .vertex =
          {
              .module = shader,
              .entryPoint = "vs_main",
              .bufferCount = static_cast<uint32_t>(vtxBuffers.size()),
              .buffers = vtxBuffers.data(),
          },
      .primitive = to_primitive_state(config.cullMode),
      .depthStencil = layout.depthStencilFormat != wgpu::TextureFormat::Undefined ? &depthStencil : nullptr,
      .multisample = wgpu::MultisampleState{.count = layout.sampleCount},
      .fragment = &fragmentState,
  };
  return g_device.CreateRenderPipeline(&descriptor);
}

void populate_pipeline_config(PipelineConfig& config, GXPrimitive primitive, GXVtxFmt fmt) noexcept {
  ZoneScoped;

  const auto& vtxFmt = g_gxState.vtxFmts[fmt];
  config.shaderConfig = {};
  config.shaderConfig.fogType = g_gxState.fog.type;
  config.shaderConfig.fogRangeEnabled = g_gxState.fog.rangeEnabled;
  u8 vtxOffset = 0;
  for (int i = GX_VA_PNMTXIDX; i <= GX_VA_TEX7; ++i) {
    const auto attr = static_cast<GXAttr>(i);
    const auto type = g_gxState.vtxDesc[i];
    auto& mapping = config.shaderConfig.attrs[i];
    if (type == GX_NONE) {
      mapping = {};
      continue;
    }
    const auto& attrFmt = vtxFmt.attrs[i];
    const auto cnt = comp_cnt_count(attr, attrFmt.cnt);
    const bool nbt3 = attr == GX_VA_NRM && attrFmt.cnt == GX_NRM_NBT3;
    mapping = AttrConfig{
        .attrType = static_cast<u8>(type),
        .cnt = cnt,
        .compType = static_cast<u8>(attrFmt.type),
        .offset = vtxOffset,
        .stride = 0,
        .frac = attrFmt.frac,
        .le = false,
        .nbt3 = nbt3,
    };
    switch (type) {
    case GX_DIRECT: {
      vtxOffset += comp_type_size(attr, attrFmt.type) * cnt;
      break;
    }
    case GX_INDEX8:
      mapping.stride = g_gxState.arrays[i].stride;
      mapping.le = g_gxState.arrays[i].le;
      vtxOffset += nbt3 ? 3 : 1;
      break;
    case GX_INDEX16:
      mapping.stride = g_gxState.arrays[i].stride;
      mapping.le = g_gxState.arrays[i].le;
      vtxOffset += nbt3 ? 6 : 2;
      break;
    default:
      Log.fatal("populate_pipeline_config: Invalid vertex type {}", type);
    }
  }
  config.shaderConfig.vtxStride = vtxOffset;
  if (primitive == GX_LINES) {
    config.shaderConfig.lineMode = 1;
  } else if (primitive == GX_LINESTRIP) {
    config.shaderConfig.lineMode = 2;
  } else if (primitive == GX_POINTS) {
    config.shaderConfig.lineMode = 3;
  } else {
    config.shaderConfig.lineMode = 0;
  }
  config.shaderConfig.tevSwapTable = g_gxState.tevSwapTable;
  for (u8 i = 0; i < g_gxState.numTevStages; ++i) {
    config.shaderConfig.tevStages[i] = g_gxState.tevStages[i];
  }
  config.shaderConfig.tevStageCount = g_gxState.numTevStages;
  for (u8 i = 0; i < g_gxState.numIndStages; ++i) {
    config.shaderConfig.indStages[i] = g_gxState.indStages[i];
  }
  config.shaderConfig.numIndStages = g_gxState.numIndStages;
  for (u8 i = 0; i < MaxColorChannels; ++i) {
    const auto& cc = g_gxState.colorChannelConfig[i];
    if (cc.lightingEnabled) {
      config.shaderConfig.colorChannels[i] = cc;
    } else {
      // Only matSrc matters when lighting disabled
      config.shaderConfig.colorChannels[i] = {
          .matSrc = cc.matSrc,
      };
    }
  }
  for (u8 i = 0; i < g_gxState.numTexGens; ++i) {
    config.shaderConfig.tcgs[i] = g_gxState.tcgs[i];
  }
  if (g_gxState.alphaCompare) {
    config.shaderConfig.alphaCompare = g_gxState.alphaCompare;
  }
  const auto cullMode = config.shaderConfig.lineMode == 0 ? g_gxState.cullMode : GX_CULL_NONE;
  const auto [polygonOffset, polygonOffsetScale] = polygon_offset_for_cull_mode(cullMode);
  config = {
      .shaderConfig = config.shaderConfig,
      .depthFunc = g_gxState.depthFunc,
      .cullMode = cullMode,
      .blendMode = g_gxState.blendMode,
      .blendFacSrc = g_gxState.blendFacSrc,
      .blendFacDst = g_gxState.blendFacDst,
      .blendOp = g_gxState.blendOp,
      .dstAlpha = g_gxState.dstAlpha,
      .polygonOffsetBits = std::bit_cast<uint32_t>(polygonOffset),
      .polygonOffsetScaleBits = std::bit_cast<uint32_t>(polygonOffsetScale),
      .polygonOffsetClampBits = std::bit_cast<uint32_t>(g_gxState.clamp),
      .depthCompare = g_gxState.depthCompare,
      .depthUpdate = g_gxState.depthUpdate,
      .alphaUpdate = g_gxState.alphaUpdate,
      .colorUpdate = g_gxState.colorUpdate,
  };
}

GXBindGroups build_bind_groups(const ShaderInfo& info) noexcept {
  ZoneScoped;

  if (!info.sampledTextures.any() && !info.sampledIndTextures.any()) {
    // Don't bother re-binding anything
    return {};
  }

  // Using C WGPU types instead of C++ wrappers to avoid destructor overhead
  std::array<WGPUBindGroupEntry, MaxTextures * 2> textureEntries{};
  for (u32 i = 0; i < MaxTextures; ++i) {
    const auto& tex = g_gxState.textures[i];
    WGPUBindGroupEntry& textureEntry = textureEntries[i * 2];
    WGPUBindGroupEntry& samplerEntry = textureEntries[i * 2 + 1];
    textureEntry.binding = i * 2;
    samplerEntry.binding = i * 2 + 1;
    if (tex && (info.sampledTextures[i] || info.sampledIndTextures[i])) {
      textureEntry.textureView = tex.ref->sampleTextureView.Get();
      auto descriptor = tex.get_descriptor();
      if (g_psoClampUiUv) {
        descriptor.addressModeU = wgpu::AddressMode::ClampToEdge;
        descriptor.addressModeV = wgpu::AddressMode::ClampToEdge;
      }
      samplerEntry.sampler = gfx::sampler_ref(descriptor).Get();
    } else {
      textureEntry.textureView = sEmptyTextureView.Get();
      samplerEntry.sampler = sEmptySampler.Get();
    }
  }
  const WGPUBindGroupDescriptor textureBindGroupDescriptor{
      .label = {"GX Texture Bind Group", WGPU_STRLEN},
      .layout = sTextureBindGroupLayout.Get(),
      .entryCount = textureEntries.size(),
      .entries = textureEntries.data(),
  };
  return {
      .textureBindGroup = gfx::bind_group_ref(textureBindGroupDescriptor),
  };
}

void initialize() noexcept {
  {
    std::array<wgpu::BindGroupLayoutEntry, MaxTextures * 2> textureEntries;
    for (u32 i = 0; i < MaxTextures; ++i) {
      textureEntries[i * 2] = {
          .binding = i * 2,
          .visibility = wgpu::ShaderStage::Fragment,
          .texture =
              {
                  .sampleType = wgpu::TextureSampleType::Float,
                  .viewDimension = wgpu::TextureViewDimension::e2D,
              },
      };
      textureEntries[i * 2 + 1] = {
          .binding = i * 2 + 1,
          .visibility = wgpu::ShaderStage::Fragment,
          .sampler = {.type = wgpu::SamplerBindingType::Filtering},
      };
    }
    const wgpu::BindGroupLayoutDescriptor descriptor{
        .label = "GX Texture Bind Group Layout",
        .entryCount = textureEntries.size(),
        .entries = textureEntries.data(),
    };
    sTextureBindGroupLayout = g_device.CreateBindGroupLayout(&descriptor);
  }
  {
    constexpr wgpu::SamplerDescriptor descriptor{.label = "Empty sampler"};
    sEmptySampler = gfx::sampler_ref(descriptor);
  }
  {
    constexpr wgpu::TextureDescriptor descriptor{
        .label = "Empty texture",
        .usage = wgpu::TextureUsage::TextureBinding,
        .size = {1, 1},
        .format = wgpu::TextureFormat::RGBA8Unorm,
    };
    sEmptyTexture = g_device.CreateTexture(&descriptor);
    sEmptyTextureView = sEmptyTexture.CreateView();
  }
  {
    std::array<wgpu::BindGroupEntry, MaxTextures * 2> entries;
    for (u32 i = 0; i < MaxTextures; ++i) {
      entries[i * 2] = {
          .binding = i * 2,
          .textureView = sEmptyTextureView,
      };
      entries[i * 2 + 1] = {
          .binding = i * 2 + 1,
          .sampler = sEmptySampler,
      };
    }
    const wgpu::BindGroupDescriptor desc{
        .label = "GX Empty Texture Bind Group",
        .layout = sTextureBindGroupLayout,
        .entryCount = entries.size(),
        .entries = entries.data(),
    };
    g_emptyTextureBindGroup = g_device.CreateBindGroup(&desc);
  }
  {
    const std::array layouts{
        gfx::detail::resources().staticBindGroupLayout,
        gfx::detail::resources().uniformBindGroupLayout,
        sTextureBindGroupLayout,
    };
    const wgpu::PipelineLayoutDescriptor desc{
        .label = "GX Pipeline Layout",
        .bindGroupLayoutCount = layouts.size(),
        .bindGroupLayouts = layouts.data(),
        .immediateSize = sizeof(DrawImmediateData),
    };
    sPipelineLayout = g_device.CreatePipelineLayout(&desc);
  }
}

void shutdown() noexcept {
  // TODO we should probably store this all in g_state.gx instead
  sSamplerBindGroupLayout = {};
  sTextureBindGroupLayout = {};
  {
    std::lock_guard lock{sBindGroupLayoutMutex};
    sUniformBindGroupLayouts.clear();
    sTextureBindGroupLayouts.clear();
  }
  for (auto& item : g_gxState.textures) {
    item.ref.reset();
  }
  g_gxState.loadedTextures.fill({});
  g_gxState.loadedTluts.fill({});
  clear_copy_texture_cache();
  texture::shutdown();
}
} // namespace aurora::gx
