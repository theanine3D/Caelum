// PSO recomp patch: SMAA 1x, medium preset (no diagonal or corner detection). Enhanced Subpixel Morphological Antialiasing
// by Jimenez et al., MIT license (see smaa/AreaTex.h); the shaders are a WGSL port of its three passes.
#include "pso_post_aa.hpp"

#include <array>
#include <string>

#include <aurora/gfx.hpp>
#include <webgpu/webgpu_cpp.h>

#include "../webgpu/gpu.hpp"
#include "smaa/AreaTex.h"
#include "smaa/SearchTex.h"

namespace aurora::gfx::pso_post_aa {
namespace {
using webgpu::g_device;

constexpr const char* VertexShader = R"(
@vertex fn vs_main(@builtin(vertex_index) vi: u32) -> @builtin(position) vec4f {
    var positions = array<vec2f, 3>(vec2f(-1.0, 1.0), vec2f(-1.0, -3.0), vec2f(3.0, 1.0));
    return vec4f(positions[vi], 0.0, 1.0);
}
)";

constexpr const char* EdgeShader = R"(
@group(0) @binding(0) var color: texture_2d<f32>;

const THRESHOLD: f32 = 0.1;
const LOCAL_CONTRAST: f32 = 2.0;

fn luma(p: vec2i) -> f32 {
    let size = vec2i(textureDimensions(color));
    return dot(textureLoad(color, clamp(p, vec2i(0), size - 1), 0).rgb, vec3f(0.2126, 0.7152, 0.0722));
}

@fragment fn fs_main(@builtin(position) pos: vec4f) -> @location(0) vec4f {
    let p = vec2i(pos.xy);
    let l = luma(p);
    let left = luma(p + vec2i(-1, 0));
    let top = luma(p + vec2i(0, -1));
    let delta = abs(vec2f(l - left, l - top));
    var edges = step(vec2f(THRESHOLD), delta);
    if (edges.x == 0.0 && edges.y == 0.0) {
        return vec4f(0.0);
    }
    let around = max(abs(vec2f(l - luma(p + vec2i(1, 0)), l - luma(p + vec2i(0, 1)))), delta);
    let far_ = abs(vec2f(left - luma(p + vec2i(-2, 0)), top - luma(p + vec2i(0, -2))));
    let most = max(around, far_);
    edges *= step(vec2f(max(most.x, most.y)), LOCAL_CONTRAST * delta);
    return vec4f(edges, 0.0, 0.0);
}
)";

constexpr const char* WeightShader = R"(
@group(0) @binding(0) var edges_tex: texture_2d<f32>;
@group(0) @binding(1) var area_tex: texture_2d<f32>;
@group(0) @binding(2) var search_tex: texture_2d<f32>;
@group(0) @binding(3) var linear_smp: sampler;
@group(0) @binding(4) var point_smp: sampler;

const MAX_SEARCH_STEPS: f32 = 8.0;
const AREA_MAX_DISTANCE: f32 = 16.0;
const AREA_PIXEL: vec2f = vec2f(1.0 / 160.0, 1.0 / 560.0);
const SEARCH_SIZE: vec2f = vec2f(66.0, 33.0);
const SEARCH_PACKED: vec2f = vec2f(64.0, 16.0);

fn edge(uv: vec2f) -> vec2f { return textureSampleLevel(edges_tex, linear_smp, uv, 0.0).rg; }

fn search_length(e: vec2f, offset: f32) -> f32 {
    var scale = SEARCH_SIZE * vec2f(0.5, -1.0);
    var bias = SEARCH_SIZE * vec2f(offset, 1.0);
    scale += vec2f(-1.0, 1.0);
    bias += vec2f(0.5, -0.5);
    scale /= SEARCH_PACKED;
    bias /= SEARCH_PACKED;
    return textureSampleLevel(search_tex, point_smp, scale * e + bias, 0.0).r;
}

fn search_left(start: vec2f, end: f32, rt: vec2f) -> f32 {
    var uv = start;
    var e = vec2f(0.0, 1.0);
    while (uv.x > end && e.g > 0.8281 && e.r == 0.0) {
        e = edge(uv);
        uv.x -= 2.0 * rt.x;
    }
    let offset = -(255.0 / 127.0) * search_length(e, 0.0) + 3.25;
    return rt.x * offset + uv.x;
}

fn search_right(start: vec2f, end: f32, rt: vec2f) -> f32 {
    var uv = start;
    var e = vec2f(0.0, 1.0);
    while (uv.x < end && e.g > 0.8281 && e.r == 0.0) {
        e = edge(uv);
        uv.x += 2.0 * rt.x;
    }
    let offset = -(255.0 / 127.0) * search_length(e, 0.5) + 3.25;
    return -rt.x * offset + uv.x;
}

fn search_up(start: vec2f, end: f32, rt: vec2f) -> f32 {
    var uv = start;
    var e = vec2f(1.0, 0.0);
    while (uv.y > end && e.r > 0.8281 && e.g == 0.0) {
        e = edge(uv);
        uv.y -= 2.0 * rt.y;
    }
    let offset = -(255.0 / 127.0) * search_length(e.gr, 0.0) + 3.25;
    return rt.y * offset + uv.y;
}

fn search_down(start: vec2f, end: f32, rt: vec2f) -> f32 {
    var uv = start;
    var e = vec2f(1.0, 0.0);
    while (uv.y < end && e.r > 0.8281 && e.g == 0.0) {
        e = edge(uv);
        uv.y += 2.0 * rt.y;
    }
    let offset = -(255.0 / 127.0) * search_length(e.gr, 0.5) + 3.25;
    return -rt.y * offset + uv.y;
}

fn area(dist: vec2f, e1: f32, e2: f32) -> vec2f {
    let uv = AREA_MAX_DISTANCE * round(4.0 * vec2f(e1, e2)) + dist;
    let scaled = AREA_PIXEL * uv + 0.5 * AREA_PIXEL;
    // the first of the 7 subtextures is the one for 1x (no subsample offset)
    return textureSampleLevel(area_tex, linear_smp, vec2f(scaled.x, scaled.y / 7.0), 0.0).rg;
}

@fragment fn fs_main(@builtin(position) pos: vec4f) -> @location(0) vec4f {
    let size = vec2f(textureDimensions(edges_tex));
    let rt = 1.0 / size;
    let uv = pos.xy * rt;
    let o0 = uv.xyxy + rt.xyxy * vec4f(-0.25, -0.125, 1.25, -0.125);
    let o1 = uv.xyxy + rt.xyxy * vec4f(-0.125, -0.25, -0.125, 1.25);
    let o2 = vec4f(o0.x, o0.z, o1.y, o1.w) + vec4f(-2.0, 2.0, -2.0, 2.0) * rt.xxyy * MAX_SEARCH_STEPS;

    var weights = vec4f(0.0);
    let e = textureSampleLevel(edges_tex, point_smp, uv, 0.0).rg;
    if (e.g > 0.0) {   // edge at the top of this pixel
        let x0 = search_left(o0.xy, o2.x, rt);
        let x1 = search_right(o0.zw, o2.y, rt);
        let y = o1.y;
        let e1 = edge(vec2f(x0, y)).r;
        let e2 = edge(vec2f(x1 + rt.x, y)).r;
        let d = abs(round(size.x * vec2f(x0, x1) - pos.x));
        let w = area(sqrt(d), e1, e2);
        weights.r = w.r;
        weights.g = w.g;
    }
    if (e.r > 0.0) {   // edge at the left of this pixel
        let y0 = search_up(o1.xy, o2.z, rt);
        let y1 = search_down(o1.zw, o2.w, rt);
        let x = o0.x;
        let e1 = edge(vec2f(x, y0)).g;
        let e2 = edge(vec2f(x, y1 + rt.y)).g;
        let d = abs(round(size.y * vec2f(y0, y1) - pos.y));
        let w = area(sqrt(d), e1, e2);
        weights.b = w.r;
        weights.a = w.g;
    }
    return weights;
}
)";

constexpr const char* BlendShader = R"(
@group(0) @binding(0) var color: texture_2d<f32>;
@group(0) @binding(1) var blend_tex: texture_2d<f32>;
@group(0) @binding(2) var smp: sampler;

fn tap(uv: vec2f) -> vec4f { return textureSampleLevel(color, smp, uv, 0.0); }

@fragment fn fs_main(@builtin(position) pos: vec4f) -> @location(0) vec4f {
    let rt = 1.0 / vec2f(textureDimensions(color));
    let uv = pos.xy * rt;
    let center = textureSampleLevel(blend_tex, smp, uv, 0.0);
    let right = textureSampleLevel(blend_tex, smp, uv + vec2f(rt.x, 0.0), 0.0).a;
    let bottom = textureSampleLevel(blend_tex, smp, uv + vec2f(0.0, rt.y), 0.0).g;
    let a = vec4f(right, bottom, center.b, center.r);
    let source = tap(uv);
    if (dot(a, vec4f(1.0)) < 1e-5) {
        return source;
    }
    var offset = vec4f(a.x, 0.0, a.z, 0.0);
    var weight = a.xz;
    if (max(a.x, a.z) <= max(a.y, a.w)) {
        offset = vec4f(0.0, a.y, 0.0, a.w);
        weight = a.yw;
    }
    weight /= weight.x + weight.y;
    let c = uv.xyxy + offset * vec4f(rt, -rt);
    let result = weight.x * tap(c.xy) + weight.y * tap(c.zw);
    return vec4f(result.rgb, source.a);   // later blends can read destination alpha
}
)";

struct Target {
  wgpu::Texture texture;
  wgpu::TextureView view;
};

wgpu::RenderPipeline g_edgePipeline;
wgpu::RenderPipeline g_weightPipeline;
wgpu::RenderPipeline g_blendPipeline;
Target g_area;
Target g_search;
Target g_edges;
Target g_weights;
wgpu::Sampler g_linear;
wgpu::Sampler g_point;
wgpu::Extent3D g_size{};

wgpu::RenderPipeline make_pipeline(const char* label, const char* fragment, wgpu::TextureFormat format) {
  const std::string code = std::string{VertexShader} + fragment;
  const wgpu::ShaderSourceWGSL source{wgpu::ShaderSourceWGSL::Init{.code = code.c_str()}};
  const wgpu::ShaderModuleDescriptor moduleDescriptor{.nextInChain = &source, .label = label};
  const auto module = g_device.CreateShaderModule(&moduleDescriptor);
  const wgpu::ColorTargetState target{.format = format};
  const wgpu::FragmentState fragmentState{.module = module, .entryPoint = "fs_main", .targetCount = 1, .targets = &target};
  const wgpu::RenderPipelineDescriptor descriptor{
      .label = label,
      .vertex = {.module = module, .entryPoint = "vs_main"},
      .primitive = {.topology = wgpu::PrimitiveTopology::TriangleList},
      .fragment = &fragmentState,
  };
  return g_device.CreateRenderPipeline(&descriptor);
}

Target make_texture(const char* label, wgpu::Extent3D size, wgpu::TextureFormat format, wgpu::TextureUsage usage) {
  const wgpu::TextureDescriptor descriptor{
      .label = label,
      .usage = usage | wgpu::TextureUsage::TextureBinding,
      .dimension = wgpu::TextureDimension::e2D,
      .size = size,
      .format = format,
      .mipLevelCount = 1,
      .sampleCount = 1,
  };
  auto texture = g_device.CreateTexture(&descriptor);
  auto view = texture.CreateView();
  return {std::move(texture), std::move(view)};
}

Target upload_table(const wgpu::Queue& queue, const char* label, wgpu::Extent3D size, wgpu::TextureFormat format,
                    const unsigned char* bytes, uint32_t pitch) {
  auto table = make_texture(label, size, format, wgpu::TextureUsage::CopyDst);
  const wgpu::TexelCopyTextureInfo destination{.texture = table.texture};
  const wgpu::TexelCopyBufferLayout layout{.bytesPerRow = pitch, .rowsPerImage = size.height};
  queue.WriteTexture(&destination, bytes, static_cast<size_t>(pitch) * size.height, &layout, &size);
  return table;
}

void initialize(const wgpu::Queue& queue, wgpu::TextureFormat colorFormat) {
  g_edgePipeline = make_pipeline("SMAA edges", EdgeShader, wgpu::TextureFormat::RG8Unorm);
  g_weightPipeline = make_pipeline("SMAA weights", WeightShader, wgpu::TextureFormat::RGBA8Unorm);
  g_blendPipeline = make_pipeline("SMAA blend", BlendShader, colorFormat);
  g_area = upload_table(queue, "SMAA area", {AREATEX_WIDTH, AREATEX_HEIGHT, 1}, wgpu::TextureFormat::RG8Unorm, areaTexBytes,
                        AREATEX_PITCH);
  g_search = upload_table(queue, "SMAA search", {SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, 1}, wgpu::TextureFormat::R8Unorm,
                          searchTexBytes, SEARCHTEX_PITCH);
  const wgpu::SamplerDescriptor linear{
      .label = "SMAA linear",
      .magFilter = wgpu::FilterMode::Linear,
      .minFilter = wgpu::FilterMode::Linear,
  };
  g_linear = g_device.CreateSampler(&linear);
  const wgpu::SamplerDescriptor point{.label = "SMAA point"};
  g_point = g_device.CreateSampler(&point);
}

template <size_t N>
void draw(const wgpu::CommandEncoder& cmd, const wgpu::RenderPipeline& pipeline, const std::array<wgpu::BindGroupEntry, N>& entries,
          const wgpu::TextureView& target, wgpu::LoadOp load, const uint32_t* area = nullptr) {
  const wgpu::BindGroupDescriptor bindGroupDescriptor{
      .layout = pipeline.GetBindGroupLayout(0),
      .entryCount = N,
      .entries = entries.data(),
  };
  const auto bindGroup = g_device.CreateBindGroup(&bindGroupDescriptor);
  const wgpu::RenderPassColorAttachment attachment{
      .view = target,
      .loadOp = load,
      .storeOp = wgpu::StoreOp::Store,
      .clearValue = {0.0, 0.0, 0.0, 0.0},
  };
  const wgpu::RenderPassDescriptor passDescriptor{
      .label = "SMAA Pass",
      .colorAttachmentCount = 1,
      .colorAttachments = &attachment,
  };
  const auto pass = cmd.BeginRenderPass(&passDescriptor);
  pass.SetPipeline(pipeline);
  pass.SetBindGroup(0, bindGroup);
  if (area) pass.SetScissorRect(area[0], area[1], area[2], area[3]);
  pass.Draw(3);
  pass.End();
}
} // namespace

void run_smaa(const wgpu::CommandEncoder& cmd, const wgpu::Queue& queue, const wgpu::TextureView& source,
              const wgpu::TextureView& target, wgpu::Extent3D size, wgpu::TextureFormat format, const uint32_t area[4]) {
  if (!g_edgePipeline) {
    initialize(queue, format);
  }
  if (!g_edges.texture || g_size.width != size.width || g_size.height != size.height) {
    g_edges = make_texture("SMAA edges", size, wgpu::TextureFormat::RG8Unorm, wgpu::TextureUsage::RenderAttachment);
    g_weights = make_texture("SMAA weights", size, wgpu::TextureFormat::RGBA8Unorm, wgpu::TextureUsage::RenderAttachment);
    g_size = size;
  }
  draw(cmd, g_edgePipeline, std::array{wgpu::BindGroupEntry{.binding = 0, .textureView = source}}, g_edges.view,
       wgpu::LoadOp::Clear);
  draw(cmd, g_weightPipeline,
       std::array{
           wgpu::BindGroupEntry{.binding = 0, .textureView = g_edges.view},
           wgpu::BindGroupEntry{.binding = 1, .textureView = g_area.view},
           wgpu::BindGroupEntry{.binding = 2, .textureView = g_search.view},
           wgpu::BindGroupEntry{.binding = 3, .sampler = g_linear},
           wgpu::BindGroupEntry{.binding = 4, .sampler = g_point},
       },
       g_weights.view, wgpu::LoadOp::Clear);
  draw(cmd, g_blendPipeline,
       std::array{
           wgpu::BindGroupEntry{.binding = 0, .textureView = source},
           wgpu::BindGroupEntry{.binding = 1, .textureView = g_weights.view},
           wgpu::BindGroupEntry{.binding = 2, .sampler = g_linear},
       },
       target, wgpu::LoadOp::Load, area);   // only the 3D area: its border keeps its pixels (pso_post_aa.cpp)
}

void shutdown_smaa() noexcept {
  g_edgePipeline = {};
  g_weightPipeline = {};
  g_blendPipeline = {};
  g_area = {};
  g_search = {};
  g_edges = {};
  g_weights = {};
  g_linear = {};
  g_point = {};
  g_size = {};
}

} // namespace aurora::gfx::pso_post_aa
