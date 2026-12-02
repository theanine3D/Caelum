#include <cstdlib>
// PSO recomp patch: depth of field on the 3D scene. The game has no focus data, so focus follows what is at the screen's
// centre, smoothed over time. With reversed Z and a far plane far beyond the near one, depth is about near / distance, so
// the thin-lens blur |1 - focus distance / distance| is |1 - depth / focus depth| and needs no projection matrix.
#include "pso_post_aa.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <string>
#include <vector>

#include <aurora/gfx.hpp>
#include <webgpu/webgpu_cpp.h>

#include "../webgpu/gpu.hpp"

namespace aurora::gfx::pso_post_aa {
namespace {
using webgpu::g_device;

constexpr auto HalfFormat = wgpu::TextureFormat::RGBA16Float;
constexpr double FocusSeconds = 0.15;
// Measured at the default camera in the lobby (save state play_1030_220451.q1), where Focus Range is right.
constexpr float ReferenceDistance = 50.73f;
constexpr float ReferenceDepth = 0.019653f;

std::atomic<float> g_cameraDistance{0.f};
std::atomic<std::chrono::steady_clock::duration::rep> g_cameraTime{0};
// Battle overview (orbit) camera: eye to look-at distance, and when it was last published.
std::atomic<float> g_battleDistance{0.f};
std::atomic<std::chrono::steady_clock::duration::rep> g_battleTime{0};
// The overview shows the whole grid around its look-at point; the sharp zone reaches this share of the camera distance
// in front of and behind that point, so both players stay sharp on any map size (the background beyond still blurs).
float battle_reach() {   // PSO_DOF_BATTLE_REACH overrides it (tuning aid)
  static const float reach = [] { const char* e = std::getenv("PSO_DOF_BATTLE_REACH"); const float v = e ? float(std::atof(e)) : 0.75f;
                                   return v > 0.05f && v < 0.98f ? v : 0.75f; }();
  return reach;
}

constexpr const char* Common = R"(
@group(0) @binding(0) var color: texture_2d<f32>;
@group(0) @binding(1) var depth: texture_depth_2d;
@group(0) @binding(2) var smp: sampler;
@group(0) @binding(3) var focus_tex: texture_2d<f32>;

struct Uniforms {
    strength: f32,
    max_blur: f32,
    camera_focus: f32,   // depth of the player while the follow camera runs, else 0
    base_range: f32,     // the Focus Range setting
    near_range: f32,     // sharp limit in front of the focus, this frame
    far_range: f32,      // sharp limit behind it, this frame
    pad0: f32,
    pad1: f32,
    scene: vec4f,        // the area the frame's 3D draws covered (uv x0, y0, x1, y1); nothing outside it is blurred
};
fn in_scene(uv: vec2f) -> bool {
    return uv.x >= u.scene.x && uv.y >= u.scene.y && uv.x <= u.scene.z && uv.y <= u.scene.w;
}
@group(0) @binding(4) var<uniform> u: Uniforms;

@vertex fn vs_main(@builtin(vertex_index) vi: u32) -> @builtin(position) vec4f {
    var positions = array<vec2f, 3>(vec2f(-1.0, 1.0), vec2f(-1.0, -3.0), vec2f(3.0, 1.0));
    return vec4f(positions[vi], 0.0, 1.0);
}

fn depth_at(uv: vec2f) -> f32 {
    let size = vec2i(textureDimensions(depth));
    return textureLoad(depth, clamp(vec2i(uv * vec2f(size)), vec2i(0), size - 1), 0);
}

fn blur_amount(d: f32, focus: f32) -> f32 {
    if (focus <= 1e-6) {
        return 0.0;
    }
    let x = abs(1.0 - d / focus);
    if (d > focus) {
        return clamp((x - u.near_range) * u.strength, 0.0, 1.0);
    }
    // Behind the focus x never passes 1, so it is measured within what is left above the limit:
    // far away is as blurred with a close camera as with the default one.
    let t = (x - u.far_range) / max(1.0 - u.far_range, 1e-3);
    return clamp(t * (1.0 - u.base_range) * u.strength, 0.0, 1.0);
}
)";

// Below the centre, where the third-person camera keeps the character (lobby: about 65% down the picture).
constexpr const char* FocusShader = R"(
@fragment fn fs_main() -> @location(0) vec4f {
    if (u.camera_focus > 0.0) {
        return vec4f(u.camera_focus, 0.0, 0.0, 1.0);
    }
    var sum = depth_at(vec2f(0.5, 0.65));
    sum += depth_at(vec2f(0.47, 0.65)) + depth_at(vec2f(0.53, 0.65));
    sum += depth_at(vec2f(0.5, 0.6)) + depth_at(vec2f(0.5, 0.7));
    return vec4f(sum / 5.0, 0.0, 0.0, 1.0);
}
)";

constexpr const char* BlurShader = R"(
const TAPS: i32 = 24;

@fragment fn fs_main(@builtin(position) pos: vec4f) -> @location(0) vec4f {
    let size = vec2f(textureDimensions(color));
    let uv = pos.xy * 2.0 / size;
    let focus = textureLoad(focus_tex, vec2i(0), 0).r;
    let radius = vec2f(u.max_blur * size.y / size.x, u.max_blur);
    var sum = vec3f(0.0);
    var total = 0.0;
    for (var i = 0; i < TAPS; i += 1) {
        let r = sqrt((f32(i) + 0.5) / f32(TAPS));
        let angle = f32(i) * 2.39996;
        // taps stay inside the 3D area: outside it is what the game never drew (a black border), not scene
        let p = clamp(uv + vec2f(cos(angle), sin(angle)) * r * radius, u.scene.xy, u.scene.zw);
        // sharp pieces give little, so what is in focus does not bleed into a blurred background
        let w = blur_amount(depth_at(p), focus) + 0.02;
        sum += textureSampleLevel(color, smp, p, 0.0).rgb * w;
        total += w;
    }
    return vec4f(sum / total, 1.0);
}
)";

constexpr const char* CompositeShader = R"(
@fragment fn fs_main(@builtin(position) pos: vec4f) -> @location(0) vec4f {
    let uv = pos.xy / vec2f(textureDimensions(depth));
    let focus = textureLoad(focus_tex, vec2i(0), 0).r;
    if (!in_scene(uv)) { return vec4f(0.0); }   // untouched outside the 3D area
    return vec4f(textureSampleLevel(color, smp, uv, 0.0).rgb, blur_amount(depth_at(uv), focus));
}
)";

const wgpu::BlendState FocusBlend{
    .color = {.operation = wgpu::BlendOperation::Add,
              .srcFactor = wgpu::BlendFactor::Constant,
              .dstFactor = wgpu::BlendFactor::OneMinusConstant},
    .alpha = {.operation = wgpu::BlendOperation::Add, .srcFactor = wgpu::BlendFactor::One, .dstFactor = wgpu::BlendFactor::Zero},
};
const wgpu::BlendState CoverBlend{
    .color = {.operation = wgpu::BlendOperation::Add,
              .srcFactor = wgpu::BlendFactor::SrcAlpha,
              .dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha},
    .alpha = {.operation = wgpu::BlendOperation::Add, .srcFactor = wgpu::BlendFactor::Zero, .dstFactor = wgpu::BlendFactor::One},
};

wgpu::RenderPipeline g_focus;
wgpu::RenderPipeline g_blur;
wgpu::RenderPipeline g_composite;
wgpu::Sampler g_sampler;
wgpu::Buffer g_uniforms;
wgpu::TextureView g_focusView;
wgpu::TextureView g_halfView;
wgpu::Extent3D g_size{};
bool g_focusValid = false;
std::chrono::steady_clock::time_point g_lastRun;

wgpu::RenderPipeline make_pipeline(const char* label, const char* fragment, wgpu::TextureFormat format, const wgpu::BlendState* blend,
                                   uint32_t targetSamples, uint32_t depthSamples) {
  std::string code = std::string{Common} + fragment;
  if (depthSamples > 1) {
    constexpr std::string_view depthType = "texture_depth_2d";
    code.replace(code.find(depthType), depthType.size(), "texture_depth_multisampled_2d");
  }
  const wgpu::ShaderSourceWGSL source{wgpu::ShaderSourceWGSL::Init{.code = code.c_str()}};
  const wgpu::ShaderModuleDescriptor moduleDescriptor{.nextInChain = &source, .label = label};
  const auto module = g_device.CreateShaderModule(&moduleDescriptor);
  const wgpu::ColorTargetState target{
      .format = format,
      .blend = blend,
      // destination alpha stays what the game wrote: its later blends can read it
      .writeMask = blend == &CoverBlend ? wgpu::ColorWriteMask::Red | wgpu::ColorWriteMask::Green | wgpu::ColorWriteMask::Blue
                                        : wgpu::ColorWriteMask::All,
  };
  const wgpu::FragmentState fragmentState{.module = module, .entryPoint = "fs_main", .targetCount = 1, .targets = &target};
  const wgpu::RenderPipelineDescriptor descriptor{
      .label = label,
      .vertex = {.module = module, .entryPoint = "vs_main"},
      .primitive = {.topology = wgpu::PrimitiveTopology::TriangleList},
      .multisample = {.count = targetSamples},
      .fragment = &fragmentState,
  };
  return g_device.CreateRenderPipeline(&descriptor);
}

wgpu::TextureView make_target(const char* label, wgpu::Extent3D size) {
  const wgpu::TextureDescriptor descriptor{
      .label = label,
      .usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding,
      .dimension = wgpu::TextureDimension::e2D,
      .size = size,
      .format = HalfFormat,
      .mipLevelCount = 1,
      .sampleCount = 1,
  };
  return g_device.CreateTexture(&descriptor).CreateView();
}

void draw(const wgpu::CommandEncoder& cmd, const wgpu::RenderPipeline& pipeline, const std::vector<wgpu::BindGroupEntry>& entries,
          const wgpu::TextureView& target, const wgpu::TextureView& resolve, wgpu::LoadOp load, double constant) {
  const wgpu::BindGroupDescriptor bindGroupDescriptor{
      .layout = pipeline.GetBindGroupLayout(0),
      .entryCount = entries.size(),
      .entries = entries.data(),
  };
  const auto bindGroup = g_device.CreateBindGroup(&bindGroupDescriptor);
  const wgpu::RenderPassColorAttachment attachment{
      .view = target,
      .resolveTarget = resolve,
      .loadOp = load,
      .storeOp = wgpu::StoreOp::Store,
      .clearValue = {0.0, 0.0, 0.0, 0.0},
  };
  const wgpu::RenderPassDescriptor passDescriptor{
      .label = "DoF Pass",
      .colorAttachmentCount = 1,
      .colorAttachments = &attachment,
  };
  const auto pass = cmd.BeginRenderPass(&passDescriptor);
  pass.SetPipeline(pipeline);
  pass.SetBindGroup(0, bindGroup);
  const wgpu::Color blend{constant, constant, constant, constant};
  pass.SetBlendConstant(&blend);
  pass.Draw(3);
  pass.End();
}
} // namespace

void run_dof(const wgpu::CommandEncoder& cmd, const wgpu::Queue& queue, const AuroraPsoDof& params, const float scene[4]) {
  const auto samples = webgpu::g_graphicsConfig.msaaSamples;
  const auto& frameBuffer = webgpu::g_frameBuffer;
  if (!g_focus) {
    g_focus = make_pipeline("DoF focus", FocusShader, HalfFormat, &FocusBlend, 1, samples);
    g_blur = make_pipeline("DoF blur", BlurShader, HalfFormat, nullptr, 1, samples);
    g_composite = make_pipeline("DoF composite", CompositeShader, frameBuffer.format, &CoverBlend, samples, samples);
    const wgpu::SamplerDescriptor samplerDescriptor{
        .label = "DoF sampler",
        .magFilter = wgpu::FilterMode::Linear,
        .minFilter = wgpu::FilterMode::Linear,
    };
    g_sampler = g_device.CreateSampler(&samplerDescriptor);
    const wgpu::BufferDescriptor bufferDescriptor{
        .label = "DoF uniforms",
        .usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst,
        .size = 48,
    };
    g_uniforms = g_device.CreateBuffer(&bufferDescriptor);
    g_focusView = make_target("DoF focus", {1, 1, 1});
  }
  if (!g_halfView || g_size.width != frameBuffer.size.width || g_size.height != frameBuffer.size.height) {
    g_halfView = make_target("DoF half", {std::max(frameBuffer.size.width / 2, 1u), std::max(frameBuffer.size.height / 2, 1u), 1});
    g_size = frameBuffer.size;
  }

  // Fresh only while the follow camera runs; other cameras (battle, cutscenes) keep the screen-spot focus.
  const auto now = std::chrono::steady_clock::now();
  const float distance = g_cameraDistance.load(std::memory_order_relaxed);
  const auto published = std::chrono::steady_clock::time_point{std::chrono::steady_clock::duration{g_cameraTime.load(std::memory_order_relaxed)}};
  bool following = distance > 0.f && now - published < std::chrono::milliseconds{250};
  const float battle = g_battleDistance.load(std::memory_order_relaxed);
  const auto battleAt = std::chrono::steady_clock::time_point{std::chrono::steady_clock::duration{g_battleTime.load(std::memory_order_relaxed)}};
  const bool overview = !following && battle > 0.f && now - battleAt < std::chrono::milliseconds{250};
  // What stays sharp is a fixed stretch of the world around the character, sized by Focus Range at the reference distance.
  // A closer camera sees that stretch across a wider share of the distance.
  const float base = std::min(params.focusRange, 0.95f);
  float nearRange = base, farRange = base;
  if (following) {
    const float behind = base / (1.f - base) * ReferenceDistance;
    const float inFront = base / (1.f + base) * ReferenceDistance;
    farRange = behind / (distance + behind);
    nearRange = distance > inFront ? inFront / (distance - inFront) : 1000.f;
  }
  if (overview) {   // the battle overview: focus on its look-at point, sharp across the grid
    const float reach = battle_reach();
    farRange = reach / (1.f + reach);
    nearRange = reach / (1.f - reach);
  }
  const float cameraFocus = following ? ReferenceDepth * ReferenceDistance / distance
                                      : overview ? ReferenceDepth * ReferenceDistance / battle : 0.f;
  const std::array<float, 12> uniforms{params.strength, params.maxBlur, cameraFocus, base, nearRange, farRange, 0.f, 0.f,
                                       scene[0], scene[1], scene[2], scene[3]};
  queue.WriteBuffer(g_uniforms, 0, uniforms.data(), sizeof(uniforms));

  // Focus moves by real time, not by frames, so it is the same at any framerate.
  const double seconds = std::chrono::duration<double>(now - g_lastRun).count();
  g_lastRun = now;
  const bool jump = !g_focusValid || seconds > 0.5;   // a first frame or a return to a scene: no slow drift from old focus
  const double follow = jump ? 1.0 : 1.0 - std::exp(-seconds / FocusSeconds);
  g_focusValid = true;

  const auto& depthView = webgpu::g_depthBuffer.view;
  const auto& source = webgpu::present_source().view;
  draw(cmd, g_focus, {wgpu::BindGroupEntry{.binding = 1, .textureView = depthView}, wgpu::BindGroupEntry{.binding = 4, .buffer = g_uniforms}}, g_focusView, {}, wgpu::LoadOp::Load, follow);
  draw(cmd, g_blur,
       {
           wgpu::BindGroupEntry{.binding = 0, .textureView = source},
           wgpu::BindGroupEntry{.binding = 1, .textureView = depthView},
           wgpu::BindGroupEntry{.binding = 2, .sampler = g_sampler},
           wgpu::BindGroupEntry{.binding = 3, .textureView = g_focusView},
           wgpu::BindGroupEntry{.binding = 4, .buffer = g_uniforms},
       },
       g_halfView, {}, wgpu::LoadOp::Clear, 1.0);
  draw(cmd, g_composite,
       {
           wgpu::BindGroupEntry{.binding = 0, .textureView = g_halfView},
           wgpu::BindGroupEntry{.binding = 1, .textureView = depthView},
           wgpu::BindGroupEntry{.binding = 2, .sampler = g_sampler},
           wgpu::BindGroupEntry{.binding = 3, .textureView = g_focusView},
           wgpu::BindGroupEntry{.binding = 4, .buffer = g_uniforms},
       },
       frameBuffer.view, samples > 1 ? webgpu::g_frameBufferResolved.view : wgpu::TextureView{}, wgpu::LoadOp::Load, 1.0);
}

void dof_camera(float distance) noexcept {
  g_cameraDistance.store(distance, std::memory_order_relaxed);
  g_cameraTime.store(std::chrono::steady_clock::now().time_since_epoch().count(), std::memory_order_relaxed);
}

void dof_battle(float distance) noexcept {
  g_battleDistance.store(distance, std::memory_order_relaxed);
  g_battleTime.store(std::chrono::steady_clock::now().time_since_epoch().count(), std::memory_order_relaxed);
}

void shutdown_dof() noexcept {
  g_focus = {};
  g_blur = {};
  g_composite = {};
  g_sampler = {};
  g_uniforms = {};
  g_focusView = {};
  g_halfView = {};
  g_size = {};
  g_focusValid = false;
}

} // namespace aurora::gfx::pso_post_aa
