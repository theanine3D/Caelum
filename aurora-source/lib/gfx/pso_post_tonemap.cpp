// PSO recomp patch: Blender's Filmic and AgX views, baked into 3D tables by tools/bake_tonemap_lut.py. It runs on the way to
// the window, so the frame buffer stays as the game drew it: effects that read it back never see the change, and a frame the
// game does not redraw is not mapped twice.
#include "pso_post_aa.hpp"

#include <array>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <vector>

#include <aurora/gfx.hpp>
#include <webgpu/webgpu_cpp.h>

#include "../webgpu/gpu.hpp"

namespace aurora::gfx::pso_post_aa {
namespace {
using webgpu::g_device;

#include "pso_tonemap_lut.inc"

std::atomic<int> g_tonemap{TonemapOff};
std::atomic<bool> g_scope3D{false};   // "3D Only" (aurora_pso_set_tonemap_scope)
std::atomic<float> g_exposure{0.f};
std::atomic<float> g_gamma{1.f};
std::atomic<int> g_contrast{3}; // Very Low, Low, Base, High, Very High.
wgpu::Buffer g_uniforms;

constexpr const char* Shader = R"(
@group(0) @binding(0) var src: texture_2d<f32>;
@group(0) @binding(1) var lut: texture_3d<f32>;
@group(0) @binding(2) var smp: sampler;
@group(0) @binding(3) var<uniform> settings: vec4f; // exposure stops, display gamma, padding

// Blender: scale every scene-linear channel by 2^exposure before the view,
// then apply an exponent of 1/gamma to its display-encoded output.
const KEY: f32 = 65536.0;          // the table's coordinates, as in tools/bake_tonemap_lut.py
const MAX_LINEAR: f32 = 64.0;

fn decode(c: vec3f) -> vec3f {
    return select(pow((c + 0.055) / 1.055, vec3f(2.4)), c / 12.92, c <= vec3f(0.04045));
}

@vertex fn vs_main(@builtin(vertex_index) vi: u32) -> @builtin(position) vec4f {
    var positions = array<vec2f, 3>(vec2f(-1.0, 1.0), vec2f(-1.0, -3.0), vec2f(3.0, 1.0));
    return vec4f(positions[vi], 0.0, 1.0);
}

@fragment fn fs_main(@builtin(position) pos: vec4f) -> @location(0) vec4f {
    let c = textureLoad(src, vec2i(pos.xy), 0);
    let size = f32(textureDimensions(lut).x);
    // above 1 only with HDR Rendering (a float scene); the table reaches far beyond it (MAX_LINEAR)
    let lin = decode(max(c.rgb, vec3f(0.0)));
    let exposed = lin * exp2(settings.x);
    let shaped = log2(exposed * KEY + 1.0) / log2(MAX_LINEAR * KEY + 1.0);
    let coord = saturate(shaped) * (size - 1.0) / size + 0.5 / size;
    let mapped = textureSampleLevel(lut, smp, coord, 0.0).rgb;
    let exponent = min(1.0 / max(settings.y, 0.000001), 100.0);
    return vec4f(pow(max(mapped, vec3f(0.0)), vec3f(settings.z * exponent)), c.a);
}
)";

wgpu::RenderPipeline g_pipeline;
wgpu::Sampler g_sampler;
std::array<std::array<wgpu::TextureView, 5>, 2> g_luts;
const uint16_t* const Tables[2][5] = {
    {g_filmic_very_low, g_filmic_low, g_filmic_base, g_filmic_high, g_filmic_very_high},
    {g_agx_very_low, g_agx_low, g_agx_base, g_agx_high, g_agx_very_high},
};
webgpu::TextureWithSampler g_target;
// In-frame ("3D Only") pass: the frame buffer is copied, then mapped back onto itself (MSAA: onto every sample, resolved
// like bloom's composite). Its own pipeline: the frame buffer's sample count.
wgpu::RenderPipeline g_framePipeline;
uint32_t g_framePipelineSamples = 0;
wgpu::Texture g_frameCopy;
wgpu::TextureView g_frameCopyView;
wgpu::Extent3D g_frameCopySize{};

uint16_t half_from_unit(float v) {
  if (v < 1.f / 16384.f) {
    // Display gamma can lift these values into the visible range. Preserve half
    // subnormals instead of rounding every value below the normal range to black.
    return static_cast<uint16_t>(std::lround(std::ldexp(v, 24)));
  }
  uint32_t bits;
  std::memcpy(&bits, &v, sizeof bits);
  const uint32_t exponent = (bits >> 23) - 127 + 15;
  return static_cast<uint16_t>((exponent << 10) | ((bits >> 13) & 0x3FF));
}

wgpu::TextureView make_lut(const char* label, const uint16_t* table) {
  const wgpu::Extent3D size{LutSize, LutSize, LutSize};
  const wgpu::TextureDescriptor descriptor{
      .label = label,
      .usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst,
      .dimension = wgpu::TextureDimension::e3D,
      .size = size,
      .format = wgpu::TextureFormat::RGBA16Float,
      .mipLevelCount = 1,
      .sampleCount = 1,
  };
  const auto texture = g_device.CreateTexture(&descriptor);
  std::vector<uint16_t> texels(LutSize * LutSize * LutSize * 4);
  for (size_t i = 0; i < texels.size() / 4; ++i) {
    for (size_t c = 0; c < 3; ++c) {
      texels[i * 4 + c] = half_from_unit(static_cast<float>(table[i * 3 + c]) / 65535.f);
    }
    texels[i * 4 + 3] = half_from_unit(1.f);
  }
  const wgpu::TexelCopyTextureInfo to{.texture = texture};
  const wgpu::TexelCopyBufferLayout layout{.bytesPerRow = LutSize * 8, .rowsPerImage = LutSize};
  webgpu::g_queue.WriteTexture(&to, texels.data(), texels.size() * sizeof(uint16_t), &layout, &size);
  return texture.CreateView();
}

void create_target(const webgpu::TextureWithSampler& source) {
  const wgpu::TextureDescriptor descriptor{
      .label = "Tonemap target",
      .usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopySrc,
      .dimension = wgpu::TextureDimension::e2D,
      .size = source.size,
      .format = source.format,
      .mipLevelCount = 1,
      .sampleCount = 1,
  };
  g_target = source;
  g_target.texture = g_device.CreateTexture(&descriptor);
  g_target.view = g_target.texture.CreateView();
}
} // namespace

// needs HDR Rendering (2026-11-15): the curve is there to bring values above white back into range
bool tonemap_enabled() noexcept { return g_tonemap.load(std::memory_order_relaxed) != TonemapOff && hdr_scene(); }
bool tonemap_3d_only() noexcept { return tonemap_enabled() && g_scope3D.load(std::memory_order_relaxed); }
bool tonemap_at_present() noexcept { return tonemap_enabled() && !g_scope3D.load(std::memory_order_relaxed); }

const webgpu::TextureWithSampler& run_tonemap(const wgpu::CommandEncoder& cmd, const webgpu::TextureWithSampler& source) {
  if (!g_pipeline) {
    const wgpu::ShaderSourceWGSL shader{wgpu::ShaderSourceWGSL::Init{.code = Shader}};
    const wgpu::ShaderModuleDescriptor moduleDescriptor{.nextInChain = &shader, .label = "Tonemap"};
    const auto module = g_device.CreateShaderModule(&moduleDescriptor);
    const wgpu::ColorTargetState target{.format = source.format};
    const wgpu::FragmentState fragment{.module = module, .entryPoint = "fs_main", .targetCount = 1, .targets = &target};
    const wgpu::RenderPipelineDescriptor descriptor{
        .label = "Tonemap",
        .vertex = {.module = module, .entryPoint = "vs_main"},
        .primitive = {.topology = wgpu::PrimitiveTopology::TriangleList},
        .fragment = &fragment,
    };
    g_pipeline = g_device.CreateRenderPipeline(&descriptor);
    const wgpu::SamplerDescriptor samplerDescriptor{
        .label = "Tonemap sampler",
        .magFilter = wgpu::FilterMode::Linear,
        .minFilter = wgpu::FilterMode::Linear,
    };
    g_sampler = g_device.CreateSampler(&samplerDescriptor);
    const wgpu::BufferDescriptor bufferDescriptor{
        .label = "Tonemap uniforms",
        .usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst,
        .size = 16,
    };
    g_uniforms = g_device.CreateBuffer(&bufferDescriptor);
  }
  const std::array<float, 4> settings{g_exposure.load(std::memory_order_relaxed),
                                      g_gamma.load(std::memory_order_relaxed), LutGamma, 0.f};
  const unsigned view = g_tonemap.load(std::memory_order_relaxed) == TonemapAgx ? 1 : 0;
  const unsigned contrast = g_contrast.load(std::memory_order_relaxed);
  auto& lut = g_luts[view][contrast];
  if (!lut) {
    lut = make_lut(view ? "AgX contrast table" : "Filmic contrast table", Tables[view][contrast]);
  }
  webgpu::g_queue.WriteBuffer(g_uniforms, 0, settings.data(), sizeof(settings));
  if (!g_target.view || g_target.size.width != source.size.width || g_target.size.height != source.size.height) {
    create_target(source);
  }
  const std::array entries{
      wgpu::BindGroupEntry{.binding = 0, .textureView = source.view},
      wgpu::BindGroupEntry{.binding = 1, .textureView = lut},
      wgpu::BindGroupEntry{.binding = 2, .sampler = g_sampler},
      wgpu::BindGroupEntry{.binding = 3, .buffer = g_uniforms},
  };
  const wgpu::BindGroupDescriptor bindGroupDescriptor{
      .layout = g_pipeline.GetBindGroupLayout(0),
      .entryCount = entries.size(),
      .entries = entries.data(),
  };
  const auto bindGroup = g_device.CreateBindGroup(&bindGroupDescriptor);
  const wgpu::RenderPassColorAttachment attachment{
      .view = g_target.view,
      .loadOp = wgpu::LoadOp::Clear,
      .storeOp = wgpu::StoreOp::Store,
      .clearValue = {0.0, 0.0, 0.0, 0.0},
  };
  const wgpu::RenderPassDescriptor passDescriptor{
      .label = "Tonemap Pass",
      .colorAttachmentCount = 1,
      .colorAttachments = &attachment,
  };
  const auto pass = cmd.BeginRenderPass(&passDescriptor);
  pass.SetPipeline(g_pipeline);
  pass.SetBindGroup(0, bindGroup);
  pass.Draw(3);
  pass.End();
  return g_target;
}

void run_tonemap_in_frame(const wgpu::CommandEncoder& cmd) {
  if (!tonemap_enabled()) return;
  const auto& source = webgpu::present_source();   // the resolved picture under MSAA
  const auto& frameBuffer = webgpu::g_frameBuffer;
  const uint32_t samples = webgpu::g_graphicsConfig.msaaSamples;
  if (!g_pipeline) {   // the shared resources (sampler, uniforms) come with the present pipeline
    const webgpu::TextureWithSampler probe = source;
    run_tonemap(cmd, probe);   // never presented: builds g_pipeline / g_sampler / g_uniforms once
  }
  if (!g_framePipeline || g_framePipelineSamples != samples) {
    const wgpu::ShaderSourceWGSL shader{wgpu::ShaderSourceWGSL::Init{.code = Shader}};
    const wgpu::ShaderModuleDescriptor moduleDescriptor{.nextInChain = &shader, .label = "Tonemap (3D only)"};
    const auto module = g_device.CreateShaderModule(&moduleDescriptor);
    const wgpu::ColorTargetState target{.format = frameBuffer.format};
    const wgpu::FragmentState fragment{.module = module, .entryPoint = "fs_main", .targetCount = 1, .targets = &target};
    const wgpu::RenderPipelineDescriptor descriptor{
        .label = "Tonemap (3D only)",
        .vertex = {.module = module, .entryPoint = "vs_main"},
        .primitive = {.topology = wgpu::PrimitiveTopology::TriangleList},
        .multisample = {.count = samples},
        .fragment = &fragment,
    };
    g_framePipeline = g_device.CreateRenderPipeline(&descriptor);
    g_framePipelineSamples = samples;
  }
  if (!g_frameCopy || g_frameCopySize.width != source.size.width || g_frameCopySize.height != source.size.height) {
    const wgpu::TextureDescriptor descriptor{
        .label = "Tonemap (3D only) source",
        .usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst,
        .dimension = wgpu::TextureDimension::e2D,
        .size = source.size,
        .format = source.format,
        .mipLevelCount = 1,
        .sampleCount = 1,
    };
    g_frameCopy = g_device.CreateTexture(&descriptor);
    g_frameCopyView = g_frameCopy.CreateView();
    g_frameCopySize = source.size;
  }
  const wgpu::TexelCopyTextureInfo from{.texture = source.texture};
  const wgpu::TexelCopyTextureInfo to{.texture = g_frameCopy};
  const wgpu::Extent3D size = source.size;
  cmd.CopyTextureToTexture(&from, &to, &size);
  const std::array<float, 4> settings{g_exposure.load(std::memory_order_relaxed),
                                      g_gamma.load(std::memory_order_relaxed), LutGamma, 0.f};
  const unsigned view = g_tonemap.load(std::memory_order_relaxed) == TonemapAgx ? 1 : 0;
  const unsigned contrast = g_contrast.load(std::memory_order_relaxed);
  auto& lut = g_luts[view][contrast];
  if (!lut) lut = make_lut(view ? "AgX contrast table" : "Filmic contrast table", Tables[view][contrast]);
  webgpu::g_queue.WriteBuffer(g_uniforms, 0, settings.data(), sizeof(settings));
  const std::array entries{
      wgpu::BindGroupEntry{.binding = 0, .textureView = g_frameCopyView},
      wgpu::BindGroupEntry{.binding = 1, .textureView = lut},
      wgpu::BindGroupEntry{.binding = 2, .sampler = g_sampler},
      wgpu::BindGroupEntry{.binding = 3, .buffer = g_uniforms},
  };
  const wgpu::BindGroupDescriptor bindGroupDescriptor{
      .layout = g_framePipeline.GetBindGroupLayout(0),
      .entryCount = entries.size(),
      .entries = entries.data(),
  };
  const auto bindGroup = g_device.CreateBindGroup(&bindGroupDescriptor);
  const wgpu::RenderPassColorAttachment attachment{
      .view = frameBuffer.view,
      .resolveTarget = samples > 1 ? webgpu::g_frameBufferResolved.view : wgpu::TextureView{},
      .loadOp = wgpu::LoadOp::Load,
      .storeOp = wgpu::StoreOp::Store,
  };
  const wgpu::RenderPassDescriptor passDescriptor{
      .label = "Tonemap (3D only) Pass",
      .colorAttachmentCount = 1,
      .colorAttachments = &attachment,
  };
  const auto pass = cmd.BeginRenderPass(&passDescriptor);
  pass.SetPipeline(g_framePipeline);
  pass.SetBindGroup(0, bindGroup);
  pass.Draw(3);
  pass.End();
}

void shutdown_tonemap() noexcept {
  g_framePipeline = {};
  g_framePipelineSamples = 0;
  g_frameCopy = {};
  g_frameCopyView = {};
  g_frameCopySize = {};
  g_pipeline = {};
  g_sampler = {};
  g_uniforms = {};
  g_luts = {};
  g_target = {};
}

} // namespace aurora::gfx::pso_post_aa

extern "C" void aurora_pso_set_tonemap(int mode, float exposure, float gamma, int contrast) {
  aurora::gfx::pso_post_aa::g_tonemap.store(std::clamp(mode, 0, 2), std::memory_order_relaxed);
  aurora::gfx::pso_post_aa::g_exposure.store(std::isfinite(exposure) ? std::clamp(exposure, -6.f, 6.f) : 0.f, std::memory_order_relaxed);
  aurora::gfx::pso_post_aa::g_gamma.store(std::isfinite(gamma) ? std::clamp(gamma, .1f, 5.f) : 1.f, std::memory_order_relaxed);
  aurora::gfx::pso_post_aa::g_contrast.store(std::clamp(contrast, 0, 4), std::memory_order_relaxed);
}

extern "C" void aurora_pso_set_tonemap_scope(int threeDOnly) {
  aurora::gfx::pso_post_aa::g_scope3D.store(threeDOnly != 0, std::memory_order_relaxed);
}

extern "C" void aurora_pso_get_tonemap(int* mode, float* exposure, float* gamma, int* contrast) {
  using namespace aurora::gfx::pso_post_aa;
  if(mode)*mode=g_tonemap.load(std::memory_order_relaxed);
  if(exposure)*exposure=g_exposure.load(std::memory_order_relaxed);
  if(gamma)*gamma=g_gamma.load(std::memory_order_relaxed);
  if(contrast)*contrast=g_contrast.load(std::memory_order_relaxed);
}
