// PSO recomp patch: bloom on the 3D scene. Bright pixels are picked out, blurred down and back up a chain of smaller
// textures, and added to the picture. Runs on an HDR scene only (HDR Rendering): what stacked glows push above white
// is what glows (threshold 1 by default).
#include "pso_post_aa.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <string>
#include <vector>

#include <aurora/gfx.hpp>
#include <webgpu/webgpu_cpp.h>

#include "../webgpu/gpu.hpp"

namespace aurora::gfx::pso_post_aa {
namespace {
using webgpu::g_device;

constexpr auto ChainFormat = wgpu::TextureFormat::RGBA16Float;   // 8-bit bands visibly once blurred this far

constexpr const char* Common = R"(
@group(0) @binding(0) var src: texture_2d<f32>;
@group(0) @binding(1) var smp: sampler;

struct Uniforms {
    curve: vec4f,   // threshold - knee, 2 * knee, 0.25 / knee, threshold
    limit: f32,
    sample_scale: f32,
};
@group(0) @binding(2) var<uniform> u: Uniforms;

@vertex fn vs_main(@builtin(vertex_index) vi: u32) -> @builtin(position) vec4f {
    var positions = array<vec2f, 3>(vec2f(-1.0, 1.0), vec2f(-1.0, -3.0), vec2f(3.0, 1.0));
    return vec4f(positions[vi], 0.0, 1.0);
}

fn tap(uv: vec2f) -> vec3f { return textureSampleLevel(src, smp, uv, 0.0).rgb; }
)";

// Unity's threshold curve: a quadratic fade through the knee, then linear above the threshold.
constexpr const char* BrightShader = R"(
@fragment fn fs_main(@builtin(position) pos: vec4f) -> @location(0) vec4f {
    let c = min(tap(pos.xy * 2.0 / vec2f(textureDimensions(src))), vec3f(u.limit));
    let peak = max(c.r, max(c.g, c.b));
    let knee = clamp(peak - u.curve.x, 0.0, u.curve.y);
    let amount = max(u.curve.z * knee * knee, peak - u.curve.w) / max(peak, 1e-4);
    return vec4f(c * amount, 1.0);
}
)";

constexpr const char* DownShader = R"(
@fragment fn fs_main(@builtin(position) pos: vec4f) -> @location(0) vec4f {
    let px = 1.0 / vec2f(textureDimensions(src));
    let uv = pos.xy * px * 2.0;   // this target is half the size of its source
    var c = tap(uv) * 4.0;
    c += tap(uv + vec2f(-px.x, -px.y));
    c += tap(uv + vec2f(px.x, -px.y));
    c += tap(uv + vec2f(-px.x, px.y));
    c += tap(uv + vec2f(px.x, px.y));
    return vec4f(c / 8.0, 1.0);
}
)";

constexpr const char* UpShader = R"(
@fragment fn fs_main(@builtin(position) pos: vec4f) -> @location(0) vec4f {
    let size = 1.0 / vec2f(textureDimensions(src));
    let uv = pos.xy * size * 0.5;
    let px = size * u.sample_scale;
    var c = tap(uv + vec2f(-2.0 * px.x, 0.0)) + tap(uv + vec2f(2.0 * px.x, 0.0));
    c += tap(uv + vec2f(0.0, -2.0 * px.y)) + tap(uv + vec2f(0.0, 2.0 * px.y));
    c += (tap(uv + vec2f(-px.x, -px.y)) + tap(uv + vec2f(px.x, -px.y))) * 2.0;
    c += (tap(uv + vec2f(-px.x, px.y)) + tap(uv + vec2f(px.x, px.y))) * 2.0;
    return vec4f(c / 12.0, 1.0);
}
)";

constexpr const char* CompositeShader = R"(
@fragment fn fs_main(@builtin(position) pos: vec4f) -> @location(0) vec4f {
    let uv = pos.xy * 0.5 / vec2f(textureDimensions(src));
    return vec4f(tap(uv), 1.0);
}
)";

struct Level {
  wgpu::Texture texture;
  wgpu::TextureView view;
  wgpu::Extent3D size;
};

wgpu::RenderPipeline g_bright;
wgpu::RenderPipeline g_down;
wgpu::RenderPipeline g_up;
wgpu::RenderPipeline g_composite;
wgpu::Sampler g_sampler;
std::vector<Level> g_levels;
wgpu::Extent3D g_sourceSize{};
wgpu::Buffer g_uniforms;

const wgpu::BlendState AddScaled{
    .color = {.operation = wgpu::BlendOperation::Add,
              .srcFactor = wgpu::BlendFactor::Constant,
              .dstFactor = wgpu::BlendFactor::One},
    .alpha = {.operation = wgpu::BlendOperation::Add, .srcFactor = wgpu::BlendFactor::Zero, .dstFactor = wgpu::BlendFactor::One},
};

wgpu::RenderPipeline make_pipeline(const char* label, const char* fragment, wgpu::TextureFormat format, bool additive,
                                   uint32_t samples) {
  const std::string code = std::string{Common} + fragment;
  const wgpu::ShaderSourceWGSL source{wgpu::ShaderSourceWGSL::Init{.code = code.c_str()}};
  const wgpu::ShaderModuleDescriptor moduleDescriptor{.nextInChain = &source, .label = label};
  const auto module = g_device.CreateShaderModule(&moduleDescriptor);
  const wgpu::ColorTargetState target{
      .format = format,
      .blend = additive ? &AddScaled : nullptr,
      // destination alpha stays what the game wrote: its later blends can read it
      .writeMask = additive ? wgpu::ColorWriteMask::Red | wgpu::ColorWriteMask::Green | wgpu::ColorWriteMask::Blue
                            : wgpu::ColorWriteMask::All,
  };
  const wgpu::FragmentState fragmentState{.module = module, .entryPoint = "fs_main", .targetCount = 1, .targets = &target};
  const wgpu::RenderPipelineDescriptor descriptor{
      .label = label,
      .vertex = {.module = module, .entryPoint = "vs_main"},
      .primitive = {.topology = wgpu::PrimitiveTopology::TriangleList},
      .multisample = {.count = samples},
      .fragment = &fragmentState,
  };
  return g_device.CreateRenderPipeline(&descriptor);
}

// The scene's black border (2026-11-26, play_1126_110038.q3: the glow of a bright battle-intro shot lit the black top
// rows the game's scissor (1, 1, 639, 479) keeps out of its scene): its logical top row and height, and the bloom frame
// that last saw it (the scissor is set every frame the scene draws; a menu without it leaves the composite whole)
std::atomic<int> g_borderTop{0}, g_borderHeight{480};
std::atomic<uint64_t> g_borderFrame{0};
std::atomic<uint64_t> g_bloomFrame{1};   // read by note_scene_border on the FIFO thread

void draw(const wgpu::CommandEncoder& cmd, const wgpu::RenderPipeline& pipeline, const wgpu::TextureView& source,
          const wgpu::TextureView& target, const wgpu::TextureView& resolve, wgpu::LoadOp load, double constant,
          bool usesUniforms = false, uint32_t skipTop = 0, wgpu::Extent3D targetSize = {}) {
  const std::array entries{
      wgpu::BindGroupEntry{.binding = 0, .textureView = source},
      wgpu::BindGroupEntry{.binding = 1, .sampler = g_sampler},
      wgpu::BindGroupEntry{.binding = 2, .buffer = g_uniforms},
  };
  const wgpu::BindGroupDescriptor bindGroupDescriptor{
      .layout = pipeline.GetBindGroupLayout(0),
      .entryCount = usesUniforms ? entries.size() : entries.size() - 1,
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
      .label = "Bloom Pass",
      .colorAttachmentCount = 1,
      .colorAttachments = &attachment,
  };
  const auto pass = cmd.BeginRenderPass(&passDescriptor);
  pass.SetPipeline(pipeline);
  pass.SetBindGroup(0, bindGroup);
  const wgpu::Color blend{constant, constant, constant, constant};
  pass.SetBlendConstant(&blend);
  if (skipTop > 0 && skipTop < targetSize.height) pass.SetScissorRect(0, skipTop, targetSize.width, targetSize.height - skipTop);
  pass.Draw(3);
  pass.End();
}

// Unity's diffusion: a fractional number of halvings of the half-size picture. The whole part is the chain length, the
// rest widens the upsample tap. Being relative to the size, the glow looks the same at any internal resolution.
float diffusion_log(wgpu::Extent3D size, float diffusion) {
  const auto longest = static_cast<float>(std::max(size.width, size.height) / 2);
  return std::max(std::log2(longest) + std::clamp(diffusion, 1.f, 10.f) - 10.f, 1.f);
}

void create_levels(wgpu::Extent3D size, int count) {
  g_levels.clear();
  uint32_t w = size.width, h = size.height;
  for (int i = 0; i < count; ++i) {
    w = std::max(w / 2, 1u);
    h = std::max(h / 2, 1u);
    const wgpu::Extent3D levelSize{w, h, 1};
    const wgpu::TextureDescriptor descriptor{
        .label = "Bloom level",
        .usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding,
        .dimension = wgpu::TextureDimension::e2D,
        .size = levelSize,
        .format = ChainFormat,
        .mipLevelCount = 1,
        .sampleCount = 1,
    };
    auto texture = g_device.CreateTexture(&descriptor);
    auto view = texture.CreateView();
    g_levels.push_back({std::move(texture), std::move(view), levelSize});
  }
  g_sourceSize = size;
}
} // namespace

void run_bloom(const wgpu::CommandEncoder& cmd, const wgpu::Queue& queue, const AuroraPsoBloom& params) {
  const auto samples = webgpu::g_graphicsConfig.msaaSamples;
  const auto& frameBuffer = webgpu::g_frameBuffer;
  if (!g_bright) {
    g_bright = make_pipeline("Bloom bright", BrightShader, ChainFormat, false, 1);
    g_down = make_pipeline("Bloom down", DownShader, ChainFormat, false, 1);
    g_up = make_pipeline("Bloom up", UpShader, ChainFormat, true, 1);
    g_composite = make_pipeline("Bloom composite", CompositeShader, frameBuffer.format, true, samples);
    const wgpu::SamplerDescriptor samplerDescriptor{
        .label = "Bloom sampler",
        .magFilter = wgpu::FilterMode::Linear,
        .minFilter = wgpu::FilterMode::Linear,
    };
    g_sampler = g_device.CreateSampler(&samplerDescriptor);
    const wgpu::BufferDescriptor bufferDescriptor{
        .label = "Bloom uniforms",
        .usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst,
        .size = 32,
    };
    g_uniforms = g_device.CreateBuffer(&bufferDescriptor);
  }
  const float spread = diffusion_log(frameBuffer.size, params.diffusion);
  const int count = std::clamp(static_cast<int>(spread), 1, 8);
  if (static_cast<int>(g_levels.size()) != count || g_sourceSize.width != frameBuffer.size.width ||
      g_sourceSize.height != frameBuffer.size.height) {
    create_levels(frameBuffer.size, count);
  }
  const float knee = std::max(params.threshold * params.softKnee, 1e-4f);
  const std::array<float, 8> uniforms{params.threshold - knee, 2.f * knee, 0.25f / knee, params.threshold,
                                      params.clamp,            0.5f + spread - std::floor(spread), 0.f, 0.f};
  queue.WriteBuffer(g_uniforms, 0, uniforms.data(), sizeof(uniforms));

  const auto& source = webgpu::present_source();
  draw(cmd, g_bright, source.view, g_levels[0].view, {}, wgpu::LoadOp::Clear, 1.0, true);
  for (size_t i = 1; i < g_levels.size(); ++i) {
    draw(cmd, g_down, g_levels[i - 1].view, g_levels[i].view, {}, wgpu::LoadOp::Clear, 1.0);
  }
  // Each larger level keeps its own sharper glow and adds the wider one from below.
  for (size_t i = g_levels.size() - 1; i > 0; --i) {
    draw(cmd, g_up, g_levels[i].view, g_levels[i - 1].view, {}, wgpu::LoadOp::Load, 1.0, true);
  }
  const bool multisampled = samples > 1;
  uint32_t skipTop = 0;   // the scene's black top rows stay black (the scene scissor's top, as map_logical_scissor floors it)
  if (g_borderFrame.load(std::memory_order_relaxed) + 2 >= g_bloomFrame) {
    const int top = g_borderTop.load(std::memory_order_relaxed), height = g_borderHeight.load(std::memory_order_relaxed);
    if (top > 0 && height > 0) skipTop = static_cast<uint32_t>(std::floor(float(top) * float(frameBuffer.size.height) / float(height)));
  }
  ++g_bloomFrame;
  draw(cmd, g_composite, g_levels[0].view, frameBuffer.view, multisampled ? webgpu::g_frameBufferResolved.view : wgpu::TextureView{},
       wgpu::LoadOp::Load, params.intensity / static_cast<double>(g_levels.size()), false, skipTop, frameBuffer.size);
}

void note_scene_border(int logicalTop, int logicalHeight) noexcept {
  g_borderTop.store(logicalTop, std::memory_order_relaxed);
  g_borderHeight.store(logicalHeight, std::memory_order_relaxed);
  g_borderFrame.store(g_bloomFrame.load(std::memory_order_relaxed), std::memory_order_relaxed);
}

void shutdown_bloom() noexcept {
  g_bright = {};
  g_down = {};
  g_up = {};
  g_composite = {};
  g_sampler = {};
  g_levels.clear();
  g_sourceSize = {};
  g_uniforms = {};
}

} // namespace aurora::gfx::pso_post_aa
