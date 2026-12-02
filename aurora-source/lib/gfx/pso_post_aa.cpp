#include <algorithm>
#include <cmath>
#include <string>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include "pso_post_aa.hpp"

#include <array>
#include <atomic>
#include <mutex>

#include <aurora/gfx.hpp>
#include <webgpu/webgpu_cpp.h>

#include "../webgpu/gpu.hpp"
#include "../gx/pso_probes.hpp"
#include "recording.hpp"

namespace aurora::gfx::pso_post_aa {
std::mutex g_bloomMutex;
AuroraPsoBloom g_bloom;
std::atomic<bool> g_bloomOn{false};
AuroraPsoDof g_dof;
std::atomic<bool> g_dofOn{false};

// area: the pixels the final blend writes (x, y, width, height), the rest keeps its picture
void run_smaa(const wgpu::CommandEncoder& cmd, const wgpu::Queue& queue, const wgpu::TextureView& source,
              const wgpu::TextureView& target, wgpu::Extent3D size, wgpu::TextureFormat format, const uint32_t area[4]);
void shutdown_smaa() noexcept;
void run_bloom(const wgpu::CommandEncoder& cmd, const wgpu::Queue& queue, const AuroraPsoBloom& params);
void shutdown_bloom() noexcept;
void run_dof(const wgpu::CommandEncoder& cmd, const wgpu::Queue& queue, const AuroraPsoDof& params, const float scene[4]);
void shutdown_dof() noexcept;
void dof_camera(float distance) noexcept;
void dof_battle(float distance) noexcept;
AuroraPsoAo g_ao;
std::atomic<bool> g_aoOn{false};
AuroraPsoContactShadow g_shadow;
std::atomic<bool> g_shadowOn{false};
std::atomic<bool> g_hideGameShadow{false};
AuroraPsoBounce g_bounce;
std::atomic<bool> g_bounceOn{false};
AuroraPsoSunShadow g_sun;
std::atomic<bool> g_sunOn{false};
std::atomic<int> g_lightShadowQuality{1};
std::atomic<bool> g_perPixelLight{false};
void run_ao(const wgpu::CommandEncoder& cmd, const wgpu::Queue& queue, const AuroraPsoAo& params,
            const AuroraPsoContactShadow& shadow, const AuroraPsoBounce& bounce, const float view[4], const float proj[4],
            const float light[4], bool sceneryDepth, bool sceneryPicture, const float cam[12], const AuroraPsoSunShadow& sun,
            const float sunDir[4]);
void snapshot_scenery(const wgpu::CommandEncoder& cmd, const wgpu::Queue& queue, bool picture, float responseTime,
                      const float cam[12], const float view[4], const float proj[4], uint32_t key, bool stageMask);
void pre_stage_depth(const wgpu::CommandEncoder& cmd);
void shutdown_ao() noexcept;

namespace {
using webgpu::g_device;
using webgpu::g_frameBuffer;

// Battles and the city draw thousands of 3D draws, after some flat setup draws. A menu with a model (Battle Result: about
// 400) is mostly UI that is already on the picture, so it stays unfiltered.
constexpr unsigned MinSceneDraws = 1000;

constexpr const char* FxaaShader = R"(
@group(0) @binding(0) var src: texture_2d<f32>;
@group(0) @binding(1) var smp: sampler;

@vertex fn vs_main(@builtin(vertex_index) vi: u32) -> @builtin(position) vec4f {
    var positions = array<vec2f, 3>(vec2f(-1.0, 1.0), vec2f(-1.0, -3.0), vec2f(3.0, 1.0));
    return vec4f(positions[vi], 0.0, 1.0);
}

fn luma(c: vec3f) -> f32 { return dot(c, vec3f(0.299, 0.587, 0.114)); }
fn tap(uv: vec2f) -> vec4f { return textureSampleLevel(src, smp, uv, 0.0); }
fn tap_luma(uv: vec2f) -> f32 { return luma(tap(uv).rgb); }

const EDGE_MIN: f32 = 0.0312;
const EDGE_RELATIVE: f32 = 0.125;
const SUBPIXEL: f32 = 0.75;
const STEPS: i32 = 10;

@fragment fn fs_main(@builtin(position) pos: vec4f) -> @location(0) vec4f {
    let px = 1.0 / vec2f(textureDimensions(src));
    let uv = pos.xy * px;
    let center = tap(uv);
    let m = luma(center.rgb);
    let n = tap_luma(uv + vec2f(0.0, -px.y));
    let s = tap_luma(uv + vec2f(0.0, px.y));
    let e = tap_luma(uv + vec2f(px.x, 0.0));
    let w = tap_luma(uv + vec2f(-px.x, 0.0));
    let hi = max(m, max(max(n, s), max(e, w)));
    let lo = min(m, min(min(n, s), min(e, w)));
    let range = hi - lo;
    if (range < max(EDGE_MIN, hi * EDGE_RELATIVE)) {
        return center;
    }

    let nw = tap_luma(uv - px);
    let se = tap_luma(uv + px);
    let ne = tap_luma(uv + vec2f(px.x, -px.y));
    let sw = tap_luma(uv + vec2f(-px.x, px.y));
    let blend = abs((2.0 * (n + s + e + w) + nw + ne + sw + se) / 12.0 - m) / range;
    let smooth_blend = smoothstep(0.0, 1.0, clamp(blend, 0.0, 1.0));
    let subpixel = smooth_blend * smooth_blend * SUBPIXEL;

    let horizontal = abs(n + s - 2.0 * m) * 2.0 + abs(ne + se - 2.0 * e) + abs(nw + sw - 2.0 * w) >=
                     abs(e + w - 2.0 * m) * 2.0 + abs(ne + nw - 2.0 * n) + abs(se + sw - 2.0 * s);
    let l0 = select(w, n, horizontal);
    let l1 = select(e, s, horizontal);
    let first_side = abs(l0 - m) >= abs(l1 - m);
    let side_luma = select(l1, l0, first_side);
    let gradient = 0.25 * abs(side_luma - m);
    let edge_luma = 0.5 * (m + side_luma);

    var step_across = select(vec2f(px.x, 0.0), vec2f(0.0, px.y), horizontal);
    if (first_side) {
        step_across = -step_across;
    }
    let along = select(vec2f(0.0, px.y), vec2f(px.x, 0.0), horizontal);
    let edge_uv = uv + step_across * 0.5;

    var dist_neg = 0.0;
    var dist_pos = 0.0;
    var end_neg = 0.0;
    var end_pos = 0.0;
    var done_neg = false;
    var done_pos = false;
    var size = 1.0;
    for (var i = 0; i < STEPS; i += 1) {
        if (i >= 4) {
            size = min(size + 1.0, 4.0);
        }
        if (!done_neg) {
            dist_neg += size;
            end_neg = tap_luma(edge_uv - along * dist_neg) - edge_luma;
            done_neg = abs(end_neg) >= gradient;
        }
        if (!done_pos) {
            dist_pos += size;
            end_pos = tap_luma(edge_uv + along * dist_pos) - edge_luma;
            done_pos = abs(end_pos) >= gradient;
        }
        if (done_neg && done_pos) {
            break;
        }
    }

    let negative_nearer = dist_neg < dist_pos;
    let end_near = select(end_pos, end_neg, negative_nearer);
    var edge_blend = 0.0;
    if ((m - edge_luma < 0.0) != (end_near < 0.0)) {
        edge_blend = 0.5 - min(dist_neg, dist_pos) / (dist_neg + dist_pos);
    }
    let offset = max(edge_blend, subpixel);
    let color = tap(uv + step_across * offset);
    return vec4f(color.rgb, center.a);   // later blends can read destination alpha
}
)";

std::atomic<int> g_mode{ModeOff};
EncoderTaskId g_taskType = InvalidEncoderTask;

// Recording side: only the thread that records draws touches these.
unsigned g_sceneDraws = 0;
// An opaque scenery scope that wrote depth ended this frame (host.c markers 3 / 4): a game world is on screen, however
// few draws it takes. A custom map built from a few large meshes (a Caelum Modkit lobby: about 265 3D draws a frame)
// stays under MinSceneDraws, and without this its scene effects (contact shadows, AO, bloom...) never ran.
bool g_sceneryScope = false;
float g_sceneRect[4] = {1.f, 1.f, 0.f, 0.f};   // union of the 3D draws' viewport/scissor this frame (uv); empty = none
bool g_filtered = false;     // the scene effects (bloom, depth of field, FXAA/SMAA) ran this frame
bool g_tonemapped = false;   // the "3D Only" tonemap ran this frame
bool g_sawUi = false;        // confirmed screen UI was drawn this frame
// "3D Only" tonemapping: on from TonemapOnDraws 3D draws, and kept for TonemapHoldFrames frames below TonemapOffDraws, so
// a frame whose 3D draw count dips does not flip the whole picture between mapped and unmapped (flicker).
constexpr unsigned TonemapOnDraws = 200, TonemapOffDraws = 50, TonemapHoldFrames = 30;
bool g_tonemapActive = false;
unsigned g_tonemapQuiet = 0;

// Render worker side.
wgpu::RenderPipeline g_pipeline;
wgpu::BindGroupLayout g_layout;
wgpu::Sampler g_sampler;
wgpu::Texture g_copy;
wgpu::TextureView g_copyView;
wgpu::BindGroup g_bindGroup;
wgpu::Extent3D g_copySize{};

void create_pipeline() {
  const std::array entries{
      wgpu::BindGroupLayoutEntry{
          .binding = 0,
          .visibility = wgpu::ShaderStage::Fragment,
          .texture = {.sampleType = wgpu::TextureSampleType::Float, .viewDimension = wgpu::TextureViewDimension::e2D},
      },
      wgpu::BindGroupLayoutEntry{
          .binding = 1,
          .visibility = wgpu::ShaderStage::Fragment,
          .sampler = {.type = wgpu::SamplerBindingType::Filtering},
      },
  };
  const wgpu::BindGroupLayoutDescriptor layoutDescriptor{
      .label = "Post AA Bind Group Layout",
      .entryCount = entries.size(),
      .entries = entries.data(),
  };
  g_layout = g_device.CreateBindGroupLayout(&layoutDescriptor);
  const wgpu::ShaderSourceWGSL source{wgpu::ShaderSourceWGSL::Init{.code = FxaaShader}};
  const wgpu::ShaderModuleDescriptor moduleDescriptor{.nextInChain = &source, .label = "FXAA"};
  const auto module = g_device.CreateShaderModule(&moduleDescriptor);
  const wgpu::PipelineLayoutDescriptor pipelineLayoutDescriptor{
      .bindGroupLayoutCount = 1,
      .bindGroupLayouts = &g_layout,
  };
  const auto pipelineLayout = g_device.CreatePipelineLayout(&pipelineLayoutDescriptor);
  const wgpu::ColorTargetState target{.format = g_frameBuffer.format};
  const wgpu::FragmentState fragment{.module = module, .entryPoint = "fs_main", .targetCount = 1, .targets = &target};
  const wgpu::RenderPipelineDescriptor descriptor{
      .label = "FXAA",
      .layout = pipelineLayout,
      .vertex = {.module = module, .entryPoint = "vs_main"},
      .primitive = {.topology = wgpu::PrimitiveTopology::TriangleList},
      .fragment = &fragment,
  };
  g_pipeline = g_device.CreateRenderPipeline(&descriptor);
  const wgpu::SamplerDescriptor samplerDescriptor{
      .label = "Post AA Sampler",
      .magFilter = wgpu::FilterMode::Linear,
      .minFilter = wgpu::FilterMode::Linear,
  };
  g_sampler = g_device.CreateSampler(&samplerDescriptor);
}

// payload: the 3D area of this frame (uv), what to run (1 = scene effects, 2 = "3D Only" tonemap), and for ambient
// occlusion the world projection (p00, p11, p22, p23) with its viewport (uv); proj[0] == 0: none seen this frame
// light: GX light 0's direction to the light (view space), light[3] != 0 when a lit world draw was seen;
// sceneryDepth: the depth buffer was copied at the scenery-end marker this frame (contact shadows)
// sceneryShare: the share of the frame's depth-writing world vertices that were drawn inside the scenery scope
// cam: the camera-to-world matrix read at the scenery end (world grid lookups)
// sun: the unit direction to the scene light in world space, sun[3] != 0 when the game's light state gave one
struct TaskPayload { float scene[4]; uint32_t what; float proj[4]; float view[4]; float light[4]; uint32_t sceneryDepth;
                     float sceneryShare; float cam[12]; };
static_assert(sizeof(TaskPayload) <= InlineDrawPayloadSize, "a larger payload is dropped and no effect runs");
// The scene light's direction in world space, [3] != 0 when known. Not in the payload (it is full): the direction
// is the same for a whole scene, so the render side reads the latest.
std::atomic<float> g_worldSun[4] = {};
void run_effects(const EncoderTaskContext& context, const wgpu::CommandEncoder& cmd, const TaskPayload& p);
void run_task(const EncoderTaskContext& context, const wgpu::CommandEncoder& cmd, const void* payload, size_t payloadSize, void*) {
  TaskPayload p{{0.f, 0.f, 1.f, 1.f}, 1u, {0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 1.f}, {0.f, 0.f, 0.f, 0.f}, 0u, 0.f, {}};
  if (payload && payloadSize == sizeof p) std::memcpy(&p, payload, sizeof p);
  if (p.what & 1u) run_effects(context, cmd, p);
  if (p.what & 2u) run_tonemap_in_frame(cmd);   // after bloom / depth of field / edge smoothing: they see the game's colours
}
void run_effects(const EncoderTaskContext& context, const wgpu::CommandEncoder& cmd, const TaskPayload& p) {
  const float* scene = p.scene;
  // Ambient occlusion first: it belongs to the scene's light, so bloom and the rest see the shaded picture.
  if (g_aoOn.load(std::memory_order_relaxed) || g_shadowOn.load(std::memory_order_relaxed) ||
      g_bounceOn.load(std::memory_order_relaxed) || g_sunOn.load(std::memory_order_relaxed)) {
    AuroraPsoAo params;
    aurora_pso_get_ao(&params);
    AuroraPsoContactShadow shadow;
    aurora_pso_get_contact_shadow(&shadow);
    AuroraPsoBounce bounce;
    aurora_pso_get_bounce(&bounce);
    // full from 60% scenery (city 0.7-0.9, Tener Sinus 0.7), none below 35% (a stage built from objects: near 0)
    const float t = std::clamp((p.sceneryShare - 0.35f) / 0.25f, 0.f, 1.f);
    bounce.strength *= t * t * (3.f - 2.f * t);
    // sceneryDepth: 1 = depth copied at the scenery end, 2 = and the scenery's picture
    AuroraPsoSunShadow sun;
    aurora_pso_get_sun_shadow(&sun);
    const float sunDir[4] = {g_worldSun[0].load(), g_worldSun[1].load(), g_worldSun[2].load(), g_worldSun[3].load()};
    run_ao(cmd, context.queue, params, shadow, bounce, p.view, p.proj, p.light, p.sceneryDepth != 0, p.sceneryDepth == 2,
           p.cam, sun, sunDir);
  }
  // Bloom next: edges are smoothed last.
  if (g_bloomOn.load(std::memory_order_relaxed) && hdr_scene()) {   // made for HDR values: needs HDR Rendering
    AuroraPsoBloom params;
    aurora_pso_get_bloom(&params);
    run_bloom(cmd, context.queue, params);
  }
  if (g_dofOn.load(std::memory_order_relaxed)) {
    AuroraPsoDof params;
    aurora_pso_get_dof(&params);
    run_dof(cmd, context.queue, params, scene);
  }
  if (g_mode.load(std::memory_order_relaxed) == ModeOff || webgpu::g_graphicsConfig.msaaSamples != 1) {
    return;
  }
  if (!g_pipeline) {
    create_pipeline();
  }
  const auto size = g_frameBuffer.size;
  if (!g_copy || g_copySize.width != size.width || g_copySize.height != size.height) {
    const wgpu::TextureDescriptor descriptor{
        .label = "Post AA source",
        .usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst,
        .dimension = wgpu::TextureDimension::e2D,
        .size = size,
        .format = g_frameBuffer.format,
        .mipLevelCount = 1,
        .sampleCount = 1,
    };
    g_copy = g_device.CreateTexture(&descriptor);
    g_copyView = g_copy.CreateView();
    g_copySize = size;
    const std::array entries{
        wgpu::BindGroupEntry{.binding = 0, .textureView = g_copyView},
        wgpu::BindGroupEntry{.binding = 1, .sampler = g_sampler},
    };
    const wgpu::BindGroupDescriptor bindGroupDescriptor{
        .layout = g_layout,
        .entryCount = entries.size(),
        .entries = entries.data(),
    };
    g_bindGroup = g_device.CreateBindGroup(&bindGroupDescriptor);
  }

  const wgpu::TexelCopyTextureInfo from{.texture = g_frameBuffer.texture};
  const wgpu::TexelCopyTextureInfo to{.texture = g_copy};
  cmd.CopyTextureToTexture(&from, &to, &size);
  // Edges are smoothed inside the 3D area only (the 3D draws' viewport within scissor: the pixels whose centres it
  // covers). Its border keeps its pixels: the game's scene starts a line below a black top line, and FXAA blended the
  // scene's first row into the black row above it - a dim scene-coloured line that a fade to black, drawn over the 3D
  // area only, left lit over the black screen (2026-11-27, play_1127_013427.q2).
  const auto pixel = [](float share, uint32_t n) {
    return static_cast<uint32_t>(std::clamp(std::ceil(share * static_cast<float>(n) - 0.5f), 0.f, static_cast<float>(n)));
  };
  const uint32_t area[4] = {pixel(scene[0], size.width), pixel(scene[1], size.height), pixel(scene[2], size.width),
                            pixel(scene[3], size.height)};
  if (area[2] <= area[0] || area[3] <= area[1]) return;
  const uint32_t rect[4] = {area[0], area[1], area[2] - area[0], area[3] - area[1]};
  if (g_mode.load(std::memory_order_relaxed) == ModeSmaa) {
    run_smaa(cmd, context.queue, g_copyView, g_frameBuffer.view, size, g_frameBuffer.format, rect);
    return;
  }

  const wgpu::RenderPassColorAttachment attachment{
      .view = g_frameBuffer.view,
      .loadOp = wgpu::LoadOp::Load,
      .storeOp = wgpu::StoreOp::Store,
  };
  const wgpu::RenderPassDescriptor passDescriptor{
      .label = "Post AA Pass",
      .colorAttachmentCount = 1,
      .colorAttachments = &attachment,
  };
  const auto pass = cmd.BeginRenderPass(&passDescriptor);
  pass.SetPipeline(g_pipeline);
  pass.SetBindGroup(0, g_bindGroup);
  pass.SetScissorRect(rect[0], rect[1], rect[2], rect[3]);
  pass.Draw(3);
  pass.End();
}

bool effects_on() noexcept {
  return g_bloomOn.load(std::memory_order_relaxed) || g_dofOn.load(std::memory_order_relaxed) ||
         g_aoOn.load(std::memory_order_relaxed) || g_shadowOn.load(std::memory_order_relaxed) ||
         g_bounceOn.load(std::memory_order_relaxed) || g_sunOn.load(std::memory_order_relaxed) ||
         (g_mode.load(std::memory_order_relaxed) != ModeOff && webgpu::g_graphicsConfig.msaaSamples == 1);
}
// Recording side: the last world draw's projection and viewport this frame (note_world_proj)
float g_worldProj[4] = {0.f, 0.f, 0.f, 0.f};
float g_worldView[4] = {0.f, 0.f, 1.f, 1.f};
// Recording side, contact shadows: the scene light seen on a lit world draw this frame, and whether the depth copy
// at the scenery-end marker was pushed this frame
float g_worldLight[4] = {0.f, 0.f, 0.f, 0.f};
unsigned g_sceneryDepth = 0;   // 0 none, 1 depth, 2 depth and picture
unsigned g_scenerySnapshots = 0;   // snapshots pushed this frame
unsigned g_resets = 0, g_afterReset = 0;   // PSO_FRAME_TRACE: depth-reset quads this frame, 3D draws after the last
unsigned g_effectsAt = ~0u;         // PSO_FRAME_TRACE: 3D draws so far when the scene effects were queued
unsigned g_copies = 0;             // depth-clearing copies of the picture so far this frame (note_efb_copy)
unsigned g_snapshotCopies = ~0u;   // their number when this frame's last snapshot was taken (~0: none taken)
unsigned g_mainPassCopies = ~0u;   // the same of the last frame that took one: the pass the screen shows
bool g_resnap = false;             // a copy followed a snapshot: the next opaque scenery end takes it again
unsigned long long g_sceneryVerts = 0, g_laterVerts = 0, g_earlyVerts = 0;   // depth-writing world vertices in / outside the scenery scope
EncoderTaskId g_sceneryTask = InvalidEncoderTask;
float g_worldCam[12] = {};   // recording side: the camera-to-world matrix read at the scenery end
// the snapshot's payload: whether the picture is wanted, and what the world grid needs to place it in the world
struct SceneryPayload { uint32_t picture; uint32_t key; float cam[12]; float view[4]; float proj[4]; uint32_t stageMask; };
EncoderTaskId g_preStageTask = InvalidEncoderTask;
bool g_stagePropThis = false, g_stagePropLast = false;   // a stage-component scenery scope in this / the last frame
bool g_stagePropBegun = false;                            // its begin copy was taken this frame
void run_pre_stage_task(const EncoderTaskContext&, const wgpu::CommandEncoder& cmd, const void*, size_t, void*) { pre_stage_depth(cmd); }
void run_scenery_task(const EncoderTaskContext& context, const wgpu::CommandEncoder& cmd, const void* payload, size_t payloadSize,
                      void*) {
  SceneryPayload s{};
  if (payload && payloadSize == sizeof s) std::memcpy(&s, payload, sizeof s);
  AuroraPsoBounce bounce;
  aurora_pso_get_bounce(&bounce);
  snapshot_scenery(cmd, context.queue, s.picture != 0, bounce.responseTime, s.cam, s.view, s.proj, s.key, s.stageMask != 0);
}
// atUi: called at the first confirmed screen UI draw (inside the FIFO); else after the frame (a frame without UI).
bool filter_now(bool insideFifo, bool atUi) {
  if (is_offscreen()) return false;
  const bool effects = !g_filtered && effects_on() && (g_sceneDraws >= MinSceneDraws || g_sceneryScope);
  // after the frame only if it had no UI: mapping there would map the UI as well
  const bool tonemap = !g_tonemapped && tonemap_3d_only() && (atUi || !g_sawUi) &&
                       (g_sceneDraws >= TonemapOnDraws || (g_tonemapActive && g_sceneDraws > 0));
  if (!effects && !tonemap) return false;
  if (g_taskType == InvalidEncoderTask) {
    g_taskType = register_encoder_task_type({.label = "Post AA", .callback = run_task});
  }
  TaskPayload p{{g_sceneRect[0], g_sceneRect[1], g_sceneRect[2], g_sceneRect[3]}, (effects ? 1u : 0u) | (tonemap ? 2u : 0u),
                {g_worldProj[0], g_worldProj[1], g_worldProj[2], g_worldProj[3]},
                {g_worldView[0], g_worldView[1], g_worldView[2], g_worldView[3]},
                {g_worldLight[0], g_worldLight[1], g_worldLight[2], g_worldLight[3]}, g_sceneryDepth,
                g_sceneryVerts + g_laterVerts ? float(double(g_sceneryVerts) / double(g_sceneryVerts + g_laterVerts)) : 0.f,
                {}};
  std::memcpy(p.cam, g_worldCam, sizeof p.cam);
  {   // PSO_SCOPE_TRACE=1 (a test aid): the scenery share the bounce light sees
    static const bool trace = std::getenv("PSO_SCOPE_TRACE") != nullptr;
    static unsigned shown = 0;
    if (trace && effects && (shown++ % 30) == 0) {
      std::fprintf(stdout, "  [scope] scenery share %.3f (%llu scenery, of them %llu before the snapshot; %llu later vertices)\n",
                   p.sceneryShare, g_sceneryVerts, g_earlyVerts, g_laterVerts);
      std::fflush(stdout);
    }
  }
  if (p.scene[0] >= p.scene[2] || p.scene[1] >= p.scene[3]) { p.scene[0] = p.scene[1] = 0.f; p.scene[2] = p.scene[3] = 1.f; }
  const bool pushed = insideFifo ? detail::push_encoder_task_in_fifo(g_taskType, &p, sizeof p)
                                 : push_encoder_task(g_taskType, &p, sizeof p);
  if (pushed && effects) g_effectsAt = g_sceneDraws;
  if (pushed) { g_filtered |= effects; g_tonemapped |= tonemap; }
  return pushed;
}
} // namespace

void set_mode(int mode) noexcept { g_mode.store(mode, std::memory_order_relaxed); }

void set_bloom(float strength) noexcept {
  AuroraPsoBloom params;
  aurora_pso_get_bloom(&params);
  params.intensity = strength * 2.f;
  aurora_pso_put_bloom(&params);
}

// FXAA and SMAA are skipped under MSAA, which already covers these edges; bloom works with all of them.
bool enabled() noexcept { return effects_on() || tonemap_3d_only(); }

void note_scene_rect(float x0, float y0, float x1, float y1) noexcept {
  g_sceneRect[0] = std::min(g_sceneRect[0], x0); g_sceneRect[1] = std::min(g_sceneRect[1], y0);
  g_sceneRect[2] = std::max(g_sceneRect[2], x1); g_sceneRect[3] = std::max(g_sceneRect[3], y1);
}

void frame_begin() noexcept {
  g_stagePropLast = g_stagePropThis;
  g_stagePropThis = false;
  g_stagePropBegun = false;
  {   // PSO_FRAME_TRACE=1 (a test aid): one line per frame about the frame that ended - depth-clearing copies of the
      // picture, 3D draws, whether a world projection was seen and whether the scene effects were queued
    static const bool trace = std::getenv("PSO_FRAME_TRACE") != nullptr;
    static unsigned frame = 0;
    if (trace) {
      static const auto start = std::chrono::steady_clock::now();
      const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
      std::fprintf(stdout, "  [frame] %u copies %u scene draws %u proj %d effects %d at %d resets %u then %u snapshots %u t %.1f\n", frame++, g_copies,
                   g_sceneDraws, int(g_worldProj[0] != 0.f), int(g_filtered), int(g_effectsAt), g_resets, g_afterReset,
                   g_scenerySnapshots, ms);
      std::fflush(stdout);
    }
  }
  g_effectsAt = ~0u;
  g_resets = g_afterReset = 0;
  {   // PSO_SCOPE_TRACE=1: where a frame starts among the scope markers (the marker trace lives in command_processor.cpp)
    static const bool trace = std::getenv("PSO_SCOPE_TRACE") != nullptr;
    static unsigned shown = 0;
    if (trace && shown++ < 40) {
      std::fprintf(stdout, "  [scope] frame begins (snapshots taken last frame %u, filtered %d)\n", g_scenerySnapshots, int(g_filtered));
      std::fflush(stdout);
    }
  }
  {   // PSO_TONEMAP_LOG=1 (a test aid): one character per frame, T = the "3D Only" pass ran, - = not; 60 per line
    static const bool log = std::getenv("PSO_TONEMAP_LOG") != nullptr;
    static std::string line;
    static unsigned frames = 0;
    if (log && tonemap_3d_only() && frames++ > 0) {
      line += g_tonemapped ? 'T' : '-';
      if (line.size() >= 60) { std::fprintf(stdout, "  [tonemap3d] %s (3D draws %u)\n", line.c_str(), g_sceneDraws); std::fflush(stdout); line.clear(); }
    }
  }
  // "3D Only" hold: decided from the frame that just ended
  if (g_sceneDraws >= TonemapOnDraws) { g_tonemapActive = true; g_tonemapQuiet = 0; }
  else if (g_sceneDraws < TonemapOffDraws) { if (++g_tonemapQuiet >= TonemapHoldFrames) g_tonemapActive = false; }
  else g_tonemapQuiet = 0;
  g_tonemapped = false;
  g_sawUi = false;
  g_sceneDraws = 0;
  g_sceneryScope = false;
  g_sceneRect[0] = g_sceneRect[1] = 1.f; g_sceneRect[2] = g_sceneRect[3] = 0.f;
  g_worldProj[0] = g_worldProj[1] = g_worldProj[2] = g_worldProj[3] = 0.f;
  g_worldLight[3] = 0.f;
  g_sceneryDepth = 0;
  g_scenerySnapshots = 0;
  g_sceneryVerts = g_laterVerts = g_earlyVerts = 0;
  g_filtered = false;
  if (g_snapshotCopies != ~0u) g_mainPassCopies = g_snapshotCopies;
  g_snapshotCopies = ~0u;
  g_copies = 0;
  g_resnap = false;
}

void note_efb_copy(bool clearDepth) noexcept {
  if (!clearDepth || is_offscreen() || g_filtered) return;
  ++g_copies;
  if (g_scenerySnapshots != 0) {   // what was snapshot belonged to the pass just copied away
    g_scenerySnapshots = 0;
    g_sceneryVerts = g_laterVerts = 0;
    g_resnap = true;
  }
}
bool main_scene_pass() noexcept { return g_mainPassCopies == ~0u ? false : g_copies == g_mainPassCopies; }

void note_depth_draw(bool inScenery, unsigned vertices) noexcept {
  if (g_filtered) return;   // the scene effects ran already: what follows is not part of the scene
  // Drawn before this frame's depth snapshot (the scenery end): in the snapshot, so for the bounce light it is scenery,
  // never tinted. Unguis Lapis draws its whole stage as objects before its (empty) scenery scope (plan section 18).
  const bool early = !inScenery && g_scenerySnapshots == 0;
  if (early) g_earlyVerts += vertices;
  (inScenery || early ? g_sceneryVerts : g_laterVerts) += vertices;
}

bool shadows_on() noexcept { return g_shadowOn.load(std::memory_order_relaxed); }
int light_shadow_quality() noexcept { return g_lightShadowQuality.load(std::memory_order_relaxed); }
bool per_pixel_light() noexcept { return g_perPixelLight.load(std::memory_order_relaxed); }
bool hide_game_shadow() noexcept { return g_hideGameShadow.load(std::memory_order_relaxed); }
void note_world_light(float x, float y, float z) noexcept {
  if (g_worldLight[3] != 0.f) return;   // once per frame
  const float len = std::sqrt(x * x + y * y + z * z);
  if (len < 1e-6f) return;
  g_worldLight[0] = x / len; g_worldLight[1] = y / len; g_worldLight[2] = z / len; g_worldLight[3] = 1.f;
}
void note_scenery_drawn() noexcept {
  // not after screen UI: the effects would then run at the frame's end, over UI already on the picture
  if (!g_filtered && !g_sawUi && !is_offscreen()) g_sceneryScope = true;
}
bool note_scenery_end(const float cam[12], uint32_t mapKey) noexcept {
  // once per frame, in the main picture, before the scene effects ran
  const bool picture = g_bounceOn.load(std::memory_order_relaxed);
  // The game runs its scene render twice in a frame: the opaque scenery, then (after the characters and objects)
  // the translucent scenery, which writes no depth (PSO_SCOPE_TRACE). The snapshot belongs after the first: taken
  // after the second it would contain the characters and nothing would count as drawn later.
  // PSO_SCENERY_SNAPSHOTS=n (a test aid) takes it again at later ends.
  static const unsigned limit = [] { const char* e = std::getenv("PSO_SCENERY_SNAPSHOTS"); return e ? unsigned(std::atoi(e)) : 1u; }();
  if ((!shadows_on() && !picture && !g_sunOn.load(std::memory_order_relaxed)) || g_scenerySnapshots >= limit || g_filtered ||
      is_offscreen())
    return false;
  if (g_stagePropLast || g_stagePropThis) return false;   // the stage scope gives this map's snapshot (note_stage_prop_end)
  if (g_resnap) {   // only an opaque scenery pass (it wrote depth) replaces the snapshot
    if (g_sceneryVerts == 0) return false;
    g_resnap = false;
  }
  g_snapshotCopies = g_copies;
  ++g_scenerySnapshots;
  if (g_sceneryTask == InvalidEncoderTask) {
    g_sceneryTask = register_encoder_task_type({.label = "Scenery snapshot", .callback = run_scenery_task});
  }
  SceneryPayload s{picture ? 1u : 0u, mapKey, {}, {g_worldView[0], g_worldView[1], g_worldView[2], g_worldView[3]},
                   {g_worldProj[0], g_worldProj[1], g_worldProj[2], g_worldProj[3]}};
  std::memcpy(s.cam, cam, sizeof s.cam);
  std::memcpy(g_worldCam, cam, sizeof g_worldCam);
  if (!detail::push_encoder_task_in_fifo(g_sceneryTask, &s, sizeof s)) return false;
  g_sceneryDepth = picture ? 2u : 1u;
  return true;
}

static void stage_trace(const char* what) {   // PSO_SCOPE_TRACE=1
  static const bool trace = std::getenv("PSO_SCOPE_TRACE") != nullptr;
  static unsigned shown = 0;
  if (trace && shown++ < 60) {
    std::fprintf(stdout, "  [scope] stage %s: begun %d filtered %d offscreen %d snapshots %u\n", what, int(g_stagePropBegun),
                 int(g_filtered), int(is_offscreen()), g_scenerySnapshots);
    std::fflush(stdout);
  }
}
void note_stage_prop_begin() noexcept {
  stage_trace("begin");
  g_stagePropThis = true;
  g_stagePropBegun = false;
  const bool picture = g_bounceOn.load(std::memory_order_relaxed);
  if ((!shadows_on() && !picture && !g_sunOn.load(std::memory_order_relaxed)) || g_filtered || is_offscreen()) return;
  if (g_preStageTask == InvalidEncoderTask) {
    g_preStageTask = register_encoder_task_type({.label = "Depth before the stage", .callback = run_pre_stage_task});
  }
  g_stagePropBegun = detail::push_encoder_task_in_fifo(g_preStageTask, nullptr, 0);
}
void note_stage_prop_end(const float cam[12], uint32_t mapKey) noexcept {
  stage_trace("end");
  const bool picture = g_bounceOn.load(std::memory_order_relaxed);
  if (!g_stagePropBegun || (!shadows_on() && !picture && !g_sunOn.load(std::memory_order_relaxed)) || g_filtered || is_offscreen())
    return;
  g_stagePropBegun = false;
  g_snapshotCopies = g_copies;
  ++g_scenerySnapshots;
  if (g_sceneryTask == InvalidEncoderTask) {
    g_sceneryTask = register_encoder_task_type({.label = "Scenery snapshot", .callback = run_scenery_task});
  }
  SceneryPayload s{picture ? 1u : 0u, mapKey, {}, {g_worldView[0], g_worldView[1], g_worldView[2], g_worldView[3]},
                   {g_worldProj[0], g_worldProj[1], g_worldProj[2], g_worldProj[3]}, 1u};
  std::memcpy(s.cam, cam, sizeof s.cam);
  std::memcpy(g_worldCam, cam, sizeof g_worldCam);
  if (detail::push_encoder_task_in_fifo(g_sceneryTask, &s, sizeof s)) g_sceneryDepth = picture ? 2u : 1u;
}

void note_world_proj(float p00, float p11, float p22, float p23, float x0, float y0, float x1, float y1) noexcept {
  g_worldProj[0] = p00; g_worldProj[1] = p11; g_worldProj[2] = p22; g_worldProj[3] = p23;
  g_worldView[0] = x0; g_worldView[1] = y0; g_worldView[2] = x1; g_worldView[3] = y1;
}
bool ao_on() noexcept {
  return g_aoOn.load(std::memory_order_relaxed) || g_shadowOn.load(std::memory_order_relaxed) ||
         g_bounceOn.load(std::memory_order_relaxed) || g_sunOn.load(std::memory_order_relaxed);
}
void note_world_sun(const float dir[3]) noexcept {
  g_worldSun[0] = dir[0]; g_worldSun[1] = dir[1]; g_worldSun[2] = dir[2]; g_worldSun[3] = 1.f;
}

void note_depth_reset() noexcept { ++g_resets; g_afterReset = 0; }

void note_draw(bool flat2D, bool overlayUI) noexcept {
  if (!flat2D) {
    ++g_sceneDraws;
    if (g_resets) ++g_afterReset;
  } else if (overlayUI) {
    // Screen UI follows the scene, while flat world sprites can be interleaved with it.
    // Never estimate this boundary from a previous frame's visibility/draw count: if that
    // count drops, the fallback would blur the HUD after it was drawn.
    g_sawUi = true;
    filter_now(true, true);
  }
}

void frame_drawn() noexcept {
  if (enabled()) {
    filter_now(false, false);
  }
}

void shutdown() noexcept {
  shutdown_smaa();
  shutdown_bloom();
  shutdown_dof();
  shutdown_ao();
  shutdown_tonemap();
  g_taskType = InvalidEncoderTask;
  g_sceneryTask = InvalidEncoderTask;
  g_pipeline = {};
  g_layout = {};
  g_sampler = {};
  g_bindGroup = {};
  g_copyView = {};
  g_copy = {};
  g_copySize = {};
}

} // namespace aurora::gfx::pso_post_aa

extern "C" void aurora_pso_set_post_aa(int mode) {
  aurora::gfx::pso_post_aa::set_mode(mode);
}

extern "C" void aurora_pso_set_bloom(float strength) {
  aurora::gfx::pso_post_aa::set_bloom(strength);
}

extern "C" void aurora_pso_dof_camera(float distance) {
  aurora::gfx::pso_post_aa::dof_camera(distance);
}

extern "C" void aurora_pso_dof_battle(float distance) {
  aurora::gfx::pso_post_aa::dof_battle(distance);
}

extern "C" void aurora_pso_get_dof(AuroraPsoDof* out) {
  std::lock_guard lock{aurora::gfx::pso_post_aa::g_bloomMutex};
  *out = aurora::gfx::pso_post_aa::g_dof;
}

extern "C" void aurora_pso_put_dof(const AuroraPsoDof* in) {
  std::lock_guard lock{aurora::gfx::pso_post_aa::g_bloomMutex};
  aurora::gfx::pso_post_aa::g_dof = *in;
  aurora::gfx::pso_post_aa::g_dofOn.store(in->strength > 0.f, std::memory_order_relaxed);
}

extern "C" void aurora_pso_get_ao(AuroraPsoAo* out) {
  std::lock_guard lock{aurora::gfx::pso_post_aa::g_bloomMutex};
  *out = aurora::gfx::pso_post_aa::g_ao;
}

extern "C" void aurora_pso_put_ao(const AuroraPsoAo* in) {
  std::lock_guard lock{aurora::gfx::pso_post_aa::g_bloomMutex};
  aurora::gfx::pso_post_aa::g_ao = *in;
  aurora::gfx::pso_post_aa::g_aoOn.store(in->strength > 0.f, std::memory_order_relaxed);
}

extern "C" void aurora_pso_get_contact_shadow(AuroraPsoContactShadow* out) {
  std::lock_guard lock{aurora::gfx::pso_post_aa::g_bloomMutex};
  *out = aurora::gfx::pso_post_aa::g_shadow;
}

extern "C" void aurora_pso_put_contact_shadow(const AuroraPsoContactShadow* in) {
  std::lock_guard lock{aurora::gfx::pso_post_aa::g_bloomMutex};
  aurora::gfx::pso_post_aa::g_shadow = *in;
  aurora::gfx::pso_post_aa::g_shadowOn.store(in->strength > 0.f, std::memory_order_relaxed);
  aurora::gfx::pso_post_aa::g_hideGameShadow.store(in->strength > 0.f && in->hideGameShadow != 0.f, std::memory_order_relaxed);
}

extern "C" int aurora_pso_contact_shadows_on(void) { return aurora::gfx::pso_post_aa::shadows_on() ? 1 : 0; }

extern "C" void aurora_pso_get_bounce(AuroraPsoBounce* out) {
  std::lock_guard lock{aurora::gfx::pso_post_aa::g_bloomMutex};
  *out = aurora::gfx::pso_post_aa::g_bounce;
}

extern "C" void aurora_pso_put_bounce(const AuroraPsoBounce* in) {
  std::lock_guard lock{aurora::gfx::pso_post_aa::g_bloomMutex};
  aurora::gfx::pso_post_aa::g_bounce = *in;
  aurora::gfx::pso_post_aa::g_bounceOn.store(in->strength > 0.f, std::memory_order_relaxed);
  aurora::gx::pso_probes::g_enabled.store(in->strength > 0.f && in->probes > 0.f && in->world > 0.f, std::memory_order_relaxed);
}

extern "C" void aurora_pso_probe_stats(unsigned out[5]) {
  using namespace aurora::gx::pso_probes;
  out[0] = g_statTris.load();
  out[1] = g_statProbes.load();
  out[2] = g_statTraces.load();
  out[3] = g_statCells.load();
  out[4] = g_statMs.load();
}

extern "C" int aurora_pso_scenery_markers_wanted(void) {
  return aurora::gfx::pso_post_aa::shadows_on() || aurora::gfx::pso_post_aa::g_bounceOn.load(std::memory_order_relaxed) ||
                 aurora::gfx::pso_post_aa::g_sunOn.load(std::memory_order_relaxed)
             ? 1 : 0;
}

extern "C" void aurora_pso_get_sun_shadow(AuroraPsoSunShadow* out) {
  std::lock_guard lock{aurora::gfx::pso_post_aa::g_bloomMutex};
  *out = aurora::gfx::pso_post_aa::g_sun;
}

extern "C" void aurora_pso_put_sun_shadow(const AuroraPsoSunShadow* in) {
  std::lock_guard lock{aurora::gfx::pso_post_aa::g_bloomMutex};
  aurora::gfx::pso_post_aa::g_sun = *in;
  aurora::gfx::pso_post_aa::g_sunOn.store(in->strength > 0.f, std::memory_order_relaxed);
  aurora::gx::pso_probes::g_wantBvh.store(in->strength > 0.f, std::memory_order_relaxed);
}

extern "C" void aurora_pso_set_light_shadow_quality(int level) {
  aurora::gfx::pso_post_aa::g_lightShadowQuality.store(std::clamp(level, 0, 3), std::memory_order_relaxed);
}
extern "C" void aurora_pso_set_per_pixel_light(int on) { aurora::gfx::pso_post_aa::g_perPixelLight.store(on != 0, std::memory_order_relaxed); }
extern "C" int aurora_pso_get_per_pixel_light(void) { return aurora::gfx::pso_post_aa::per_pixel_light() ? 1 : 0; }
extern "C" int aurora_pso_get_light_shadow_quality(void) { return aurora::gfx::pso_post_aa::light_shadow_quality(); }
extern "C" float aurora_pso_sun_open(void) { return aurora::gx::pso_probes::g_sunOpen.load(); }
extern "C" int aurora_pso_sun_moving(void) { return aurora::gx::pso_probes::scenery_moves() ? 1 : 0; }

extern "C" void aurora_pso_get_bloom(AuroraPsoBloom* out) {
  std::lock_guard lock{aurora::gfx::pso_post_aa::g_bloomMutex};
  *out = aurora::gfx::pso_post_aa::g_bloom;
}

extern "C" void aurora_pso_put_bloom(const AuroraPsoBloom* in) {
  std::lock_guard lock{aurora::gfx::pso_post_aa::g_bloomMutex};
  aurora::gfx::pso_post_aa::g_bloom = *in;
  aurora::gfx::pso_post_aa::g_bloomOn.store(in->intensity > 0.f, std::memory_order_relaxed);
}
