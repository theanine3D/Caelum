#include <atomic>
#include <unordered_map>
#include "recording.hpp"

#include "encoding.hpp"
#include "pso_post_aa.hpp"
#include "frame.hpp"
#include "resource_cache.hpp"

#include "clear.hpp"
#include "pipeline_cache.hpp"
#include "render_worker.hpp"
#include "tex_copy_conv.hpp"
#include "tex_palette_conv.hpp"
#include "texture.hpp"
#include "../gx/fifo.hpp"
#include "../gx/command_processor.hpp"
#include "../gx/pso_interp_profile.hpp"
#include "../gx/gx.hpp"
#include "../gx/pipeline.hpp"
#ifdef AURORA_ENABLE_RMLUI
#include "../rmlui/pipeline.hpp"
#endif
#include "../window.hpp"

#include <array>
#include <cstring>
#include <new>
#include <optional>
#include <ranges>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>
#include <chrono>
#include <cstdio>
#include <cstdlib>

#include <absl/container/flat_hash_map.h>
#include <magic_enum.hpp>
#include <tracy/Tracy.hpp>

namespace aurora::gfx {
using namespace detail;

namespace {
constexpr Module Log{"aurora::gfx"};

struct FrameRecorder {
  struct UiBinding {
    gx::ui_layout::Element element;
    Range uniform;
    uint32_t projectionOffset, command, firstInspect, lastInspect;
    float factor, windowWidth;
    ClipRect scissor;
  };
  std::unordered_map<uint32_t,std::vector<UiBinding>> ui;
  std::vector<gx::ui_layout::Element> deckNameFields;
  FramePacket* packet = nullptr;
  size_t frameSlot = 0;
  uint32_t currentRenderPass = UINT32_MAX;
  uint32_t drawCallCount = 0;
  uint32_t mergedDrawCallCount = 0;
  bool inOffscreen = false;
  std::optional<RenderPass> suspendedEfbPass;
  // PSO recomp: the suspended pass's screen-UI bindings (ui is keyed by pass index, and the offscreen pass takes the
  // popped pass's index)
  std::optional<std::vector<UiBinding>> suspendedEfbUi;
  Viewport suspendedEfbViewport;
  ClipRect suspendedEfbScissor;
  webgpu::TextureWithSampler offscreenColor;
  webgpu::TextureWithSampler offscreenDepth;
  Viewport cachedViewport;
  ClipRect cachedScissor;
  bool suppressRenderWorker = false;
  bool normalRequested = false;
#ifdef AURORA_GFX_DEBUG_GROUPS
  std::vector<std::string> debugGroupStack;
#endif

  [[nodiscard]] bool active() const noexcept { return packet != nullptr; }

  FramePacket& frame() const {
    CHECK(packet != nullptr, "No active recording session");
    return *packet;
  }

  RenderPassList& passes() const { return frame().renderPasses; }
};

FrameRecorder g_recorder;

std::string pass_label(std::string_view kind) {
#ifdef AURORA_GFX_DEBUG_GROUPS
  if (!g_recorder.debugGroupStack.empty()) {
    return fmt::format("{} ({})", kind, g_recorder.debugGroupStack.back());
  }
#endif
  return std::string{kind};
}

void set_efb_targets(RenderPass& pass) {
  const auto layout = scene_render_target_layout();
  pass.colorAttachmentCount = layout.colorAttachmentCount;
  auto& sceneColor = pass.colorAttachments[SceneColorAttachmentIndex];
  sceneColor.semantic = ColorAttachmentSemantic::SceneColor;
  sceneColor.format = layout.colorAttachments[SceneColorAttachmentIndex].format;
  sceneColor.size = webgpu::g_frameBuffer.size;
  sceneColor.view = webgpu::g_frameBuffer.view;
  sceneColor.resolveView = layout.sampleCount > 1 ? webgpu::g_frameBufferResolved.view : nullptr;
  for (uint32_t i = SceneColorAttachmentIndex + 1; i < layout.colorAttachmentCount; ++i) {
    auto& color = pass.colorAttachments[i];
    color.semantic = layout.colorAttachments[i].semantic;
    color.format = layout.colorAttachments[i].format;
    if (color.semantic == ColorAttachmentSemantic::Normal) {
      color.size = webgpu::g_normalBuffer.size;
      color.view = webgpu::g_normalBuffer.view;
    } else {
      AURORA_ASSERT(false, "Scene render-target attachment {} has no backing texture", i);
    }
  }
  pass.depthStencilView = webgpu::g_depthBuffer.view;
  pass.depthStencilFormat = layout.depthStencilFormat;
  pass.copySourceTexture =
      webgpu::g_graphicsConfig.msaaSamples > 1 ? webgpu::g_frameBufferResolved.texture : webgpu::g_frameBuffer.texture;
  pass.copySourceView =
      webgpu::g_graphicsConfig.msaaSamples > 1 ? webgpu::g_frameBufferResolved.view : webgpu::g_frameBuffer.view;
  pass.copySourceDepthView = webgpu::g_depthBuffer.view;
  if (webgpu::g_graphicsConfig.normalBuffer) {
    pass.copySourceNormalTexture = webgpu::g_normalBuffer.texture;
  }
  pass.msaaSamples = layout.sampleCount;
  pass.hasDepth = true;
  pass.hasStencil = false;
}

void set_single_color_target(RenderPass& pass, wgpu::TextureFormat format, const wgpu::Extent3D size,
                             wgpu::TextureView view, wgpu::TextureView resolveView = {}) {
  auto& color = pass.colorAttachments[SceneColorAttachmentIndex];
  color.semantic = ColorAttachmentSemantic::SceneColor;
  color.format = format;
  color.size = size;
  color.view = std::move(view);
  color.resolveView = std::move(resolveView);
  pass.colorAttachmentCount = 1;
}

struct OffscreenCacheKey {
  uint32_t width;
  uint32_t height;

  bool operator==(const OffscreenCacheKey& rhs) const { return width == rhs.width && height == rhs.height; }
  template <typename H>
  friend H AbslHashValue(H h, const OffscreenCacheKey& key) {
    return H::combine(std::move(h), key.width, key.height);
  }
};
struct OffscreenCacheEntry {
  webgpu::TextureWithSampler color;
  webgpu::TextureWithSampler depth;
};
absl::flat_hash_map<OffscreenCacheKey, OffscreenCacheEntry> g_offscreenCache;

// Pooled destinations for the public resolve_pass API. Entries are recycled
// per frame slot: a slot is only re-acquired after the render worker has
// submitted its previous frame, and queue serialization orders the new frame's
// copies after the old frame's reads.
struct PassSnapshotEntry {
  webgpu::TextureWithSampler color;
  webgpu::TextureWithSampler depth; // R32Float raw depth
  webgpu::TextureWithSampler normal;
};
struct PassSnapshotPool {
  std::vector<PassSnapshotEntry> entries;
  size_t used = 0;
};
std::array<PassSnapshotPool, FrameSlotCount> g_passSnapshotPools;

PassSnapshotEntry& acquire_pass_snapshot(uint32_t width, uint32_t height, bool wantColor, bool wantDepth,
                                         bool wantNormal) {
  auto& pool = g_passSnapshotPools[g_recorder.frameSlot];
  if (pool.used == pool.entries.size()) {
    pool.entries.emplace_back();
  }
  auto& entry = pool.entries[pool.used++];
  const wgpu::Extent3D size{width, height, 1};
  if (wantColor && (!entry.color.texture || entry.color.size.width != width || entry.color.size.height != height ||
                    entry.color.format != webgpu::g_graphicsConfig.surfaceConfiguration.format)) {
    const auto format = webgpu::g_graphicsConfig.surfaceConfiguration.format;
    const wgpu::TextureDescriptor desc{
        .label = "Pass Snapshot Color",
        // RenderAttachment: filled by a clamping pass from an HDR scene (PSO recomp)
        .usage = wgpu::TextureUsage::CopyDst | wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::RenderAttachment,
        .dimension = wgpu::TextureDimension::e2D,
        .size = size,
        .format = format,
        .mipLevelCount = 1,
        .sampleCount = 1,
    };
    auto texture = webgpu::g_device.CreateTexture(&desc);
    auto view = texture.CreateView();
    entry.color = webgpu::TextureWithSampler{
        .texture = std::move(texture),
        .view = std::move(view),
        .size = size,
        .format = format,
    };
  }
  if (wantDepth && (!entry.depth.texture || entry.depth.size.width != width || entry.depth.size.height != height)) {
    const wgpu::TextureDescriptor desc{
        .label = "Pass Snapshot Depth",
        .usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding,
        .dimension = wgpu::TextureDimension::e2D,
        .size = size,
        .format = wgpu::TextureFormat::R32Float,
        .mipLevelCount = 1,
        .sampleCount = 1,
    };
    auto texture = webgpu::g_device.CreateTexture(&desc);
    auto view = texture.CreateView();
    entry.depth = webgpu::TextureWithSampler{
        .texture = std::move(texture),
        .view = std::move(view),
        .size = size,
        .format = wgpu::TextureFormat::R32Float,
    };
  }
  if (wantNormal && (!entry.normal.texture || entry.normal.size.width != width || entry.normal.size.height != height)) {
    const wgpu::TextureDescriptor desc{
        .label = "Pass Snapshot Normal",
        .usage = wgpu::TextureUsage::CopyDst | wgpu::TextureUsage::TextureBinding,
        .dimension = wgpu::TextureDimension::e2D,
        .size = size,
        .format = webgpu::NormalBufferFormat,
        .mipLevelCount = 1,
        .sampleCount = 1,
    };
    auto texture = webgpu::g_device.CreateTexture(&desc);
    auto view = texture.CreateView();
    entry.normal = webgpu::TextureWithSampler{
        .texture = std::move(texture),
        .view = std::move(view),
        .size = size,
        .format = webgpu::NormalBufferFormat,
    };
  }
  return entry;
}

FramePacket& current_frame_packet() { return g_recorder.frame(); }

RenderPassList& current_render_passes() { return g_recorder.passes(); }

StagingHighWater current_high_water(const FramePacket& frame) noexcept {
  return {
      .verts = static_cast<uint32_t>(frame.verts.size()),
      .uniforms = static_cast<uint32_t>(frame.uniforms.size()),
      .indices = static_cast<uint32_t>(frame.indices.size()),
      .storage = static_cast<uint32_t>(frame.storage.size()),
      .textureUpload = static_cast<uint32_t>(frame.textureUpload.size()),
      .textureUploadCount = frame.textureUploads.size(),
  };
}

FrameOp capture_frame_op(FramePacket& frame, FrameOpType type, uint32_t index) {
  FrameOp op{
      .type = type,
      .index = index,
      .renderPass =
          type == FrameOpType::RenderPass && index < frame.renderPasses.size() ? &frame.renderPasses[index] : nullptr,
      .textureCopy = type == FrameOpType::TextureCopy && index < frame.textureCopies.size()
                         ? &frame.textureCopies[index]
                         : nullptr,
      .encoderTask =
          type == FrameOpType::EncoderTask && index < frame.encoderTasks.size() ? &frame.encoderTasks[index] : nullptr,
      .highWater = current_high_water(frame),
  };
  op.textureUploads.reserve(op.highWater.textureUploadCount);
  for (size_t i = 0; i < op.highWater.textureUploadCount; ++i) {
    op.textureUploads.push_back(&frame.textureUploads[i]);
  }
  return op;
}

void seal_pass(FramePacket& frame, uint32_t passIndex) {
  if (passIndex >= frame.renderPasses.size()) {
    return;
  }
  auto& pass = frame.renderPasses[passIndex];
  if (pass.sealed) {
    return;
  }
  pass.sealed = true;
}

Range push(ByteBuffer& target, const uint8_t* data, size_t length, size_t alignment) {
  gx::pso_interp_profile::Scope timing(gx::pso_interp_profile::Upload);
  if (alignment != 0) {
    const size_t begin = target.size();
    const size_t alignedBegin = AURORA_ALIGN(begin, alignment);
    if (alignedBegin > begin) {
      target.append_zeroes(alignedBegin - begin);
    }
  }
  const auto begin = target.size();
  if (!target.owned() && begin + length > target.capacity()) {
    // PSO port: a frame buffer is a fixed mapped staging range; overflowing it used to abort() the process.
    static unsigned s_overflows;
    if (s_overflows++ < 8) {
      Log.error("frame buffer overflow: {} + {} > {} (draw data dropped)", begin, length, target.capacity());
    }
    return {0, 0};
  }
  if (length > 0) {
    target.append(data, length);
  }
  return {static_cast<uint32_t>(begin), static_cast<uint32_t>(length)};
}

Range map(ByteBuffer& target, size_t length, size_t alignment) {
  if (alignment != 0) {
    const size_t begin = target.size();
    const size_t alignedBegin = AURORA_ALIGN(begin, alignment);
    if (alignedBegin > begin) {
      target.append_zeroes(alignedBegin - begin);
    }
  }
  auto begin = target.size();
  if (!target.owned() && begin + length > target.capacity()) {
    static unsigned s_mapOverflows;
    if (s_mapOverflows++ < 8) {
      Log.error("frame buffer overflow (map): {} + {} > {} (draw data dropped)", begin, length, target.capacity());
    }
    return {0, 0};
  }
  if (length > 0) {
    target.append_zeroes(length);
  }
  return {static_cast<uint32_t>(begin), static_cast<uint32_t>(length)};
}

// For our public API, warn instead of fatal-ing when called outside an active recording frame.
bool check_recording(const char* name) {
  if (!g_recorder.active())
    UNLIKELY {
      Log.warn("{}: called outside an active frame", name);
      return false;
    }
  return true;
}

void push_command(CommandType type, const Command::Data& data) {
  if (g_recorder.currentRenderPass == UINT32_MAX)
    UNLIKELY {
      Log.warn("Dropping command {}", magic_enum::enum_name(type));
      return;
    }
  auto& renderPass = current_render_passes()[g_recorder.currentRenderPass];
  AURORA_ASSERT(!renderPass.sealed, "Attempted to append command {} to sealed render pass {}",
                magic_enum::enum_name(type), g_recorder.currentRenderPass);
  if (type == CommandType::Draw || type == CommandType::CustomDraw) {
    renderPass.hasDraws = true;
  }
  renderPass.commands.push_back({
      .type = type,
#ifdef AURORA_GFX_DEBUG_GROUPS
      .debugGroupStack = g_recorder.debugGroupStack,
#endif
      .data = data,
  });
}

template <class T>
concept InlinePayload =
    std::is_trivially_copyable_v<T> && std::is_aggregate_v<T> && std::is_trivially_destructible_v<T>;

template <InlinePayload T>
T& inline_payload(void* ptr) noexcept {
  // C++20 equivalent of C++23's std::start_lifetime_as
  return *std::launder(static_cast<T*>(std::memmove(ptr, ptr, sizeof(T))));
}

template <auto Renderer, InlinePayload T>
void encode_draw(void* payload, const wgpu::RenderPassEncoder& pass, const RenderPass& passInfo) {
  const T& data = inline_payload<T>(payload);
  if constexpr (std::is_invocable_v<decltype(Renderer), const T&, const wgpu::RenderPassEncoder&,
                                    const wgpu::Extent3D&>) {
    Renderer(data, pass, passInfo.colorAttachments[SceneColorAttachmentIndex].size);
  } else {
    static_assert(std::is_invocable_v<decltype(Renderer), const T&, const wgpu::RenderPassEncoder&>);
    Renderer(data, pass);
  }
}

template <auto Renderer, InlinePayload T>
DrawCommand make_draw_command(const T& data) {
  static_assert(sizeof(T) <= InlineDrawPayloadSize);
  static_assert(alignof(T) <= alignof(std::max_align_t));
  DrawCommand command{.encoder = encode_draw<Renderer, T>};
  std::memcpy(command.payload.data(), &data, sizeof(data));
  return command;
}

void push_draw_command(DrawCommand data) {
  push_command(CommandType::Draw, Command::Data{.draw = data});
  ++g_recorder.drawCallCount;
}

OffscreenCacheEntry get_offscreen_textures(uint32_t width, uint32_t height) {
  OffscreenCacheKey key{width, height};
  if (const auto it = g_offscreenCache.find(key); it != g_offscreenCache.end()) {
    return it->second;
  }
  const auto colorFormat = webgpu::g_graphicsConfig.surfaceConfiguration.format;
  const wgpu::Extent3D size{width, height, 1};
  const wgpu::TextureDescriptor colorDesc{
      .label = "Offscreen Color",
      .usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopySrc |
               wgpu::TextureUsage::CopyDst,
      .dimension = wgpu::TextureDimension::e2D,
      .size = size,
      .format = colorFormat,
      .mipLevelCount = 1,
      .sampleCount = 1,
  };
  auto colorTexture = webgpu::g_device.CreateTexture(&colorDesc);
  auto colorView = colorTexture.CreateView();
  webgpu::TextureWithSampler color{
      .texture = std::move(colorTexture),
      .view = std::move(colorView),
      .size = size,
      .format = colorFormat,
  };
  const auto depthFormat = webgpu::g_graphicsConfig.depthFormat;
  const wgpu::TextureDescriptor depthDesc{
      .label = "Offscreen Depth",
      .usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding,
      .dimension = wgpu::TextureDimension::e2D,
      .size = size,
      .format = depthFormat,
      .mipLevelCount = 1,
      .sampleCount = 1,
  };
  auto depthTexture = webgpu::g_device.CreateTexture(&depthDesc);
  auto depthView = depthTexture.CreateView();
  webgpu::TextureWithSampler depth{
      .texture = std::move(depthTexture),
      .view = std::move(depthView),
      .size = size,
      .format = depthFormat,
  };
  OffscreenCacheEntry entry{
      .color = std::move(color),
      .depth = std::move(depth),
  };
  auto [insertIt, _] = g_offscreenCache.emplace(key, std::move(entry));
  return insertIt->second;
}

void enqueue_pass(FramePacket& frame, uint32_t passIndex);

void resume_efb_pass_loading(const RenderPass& prevPass) {
  RenderPass newPass{
      .label = pass_label("EFB"),
      .colorAttachments = prevPass.colorAttachments,
      .colorAttachmentCount = prevPass.colorAttachmentCount,
      .depthStencilView = prevPass.depthStencilView,
      .depthStencilFormat = prevPass.depthStencilFormat,
      .copySourceTexture = prevPass.copySourceTexture,
      .copySourceView = prevPass.copySourceView,
      .copySourceDepthView = prevPass.copySourceDepthView,
      .copySourceNormalTexture = prevPass.copySourceNormalTexture,
      .msaaSamples = prevPass.msaaSamples,
      .clearDepth = false,
      .hasDepth = prevPass.hasDepth,
      .hasStencil = prevPass.hasStencil,
  };
  for (uint32_t i = 0; i < newPass.colorAttachmentCount; ++i) {
    newPass.colorAttachments[i].loadOp = wgpu::LoadOp::Undefined;
    newPass.colorAttachments[i].clear = false;
  }
  newPass.commands.reserve(2048);
  current_render_passes().emplace_back(std::move(newPass));
  ++g_recorder.currentRenderPass;
  push_command(CommandType::SetViewport, Command::Data{.setViewport = g_recorder.cachedViewport});
  push_command(CommandType::SetScissor, Command::Data{.setScissor = g_recorder.cachedScissor});
}

void suspend_efb() {
  AURORA_ASSERT(g_recorder.active() && g_recorder.currentRenderPass != UINT32_MAX,
                "suspend_efb called outside of an active recording frame");
  AURORA_ASSERT(!g_recorder.inOffscreen, "suspend_efb called while offscreen rendering is active");
  AURORA_ASSERT(!g_recorder.suspendedEfbPass, "suspend_efb called with an EFB pass already suspended");

  auto& currentPass = current_render_passes()[g_recorder.currentRenderPass];
  if (!currentPass.has_consumer()) {
    if (auto found = g_recorder.ui.find(g_recorder.currentRenderPass); found != g_recorder.ui.end()) {
      g_recorder.suspendedEfbUi = std::move(found->second);
      g_recorder.ui.erase(found);
    }
    g_recorder.suspendedEfbPass = std::move(currentPass);
    current_render_passes().pop_back();
    --g_recorder.currentRenderPass;
  } else {
    enqueue_pass(current_frame_packet(), g_recorder.currentRenderPass);
  }
  g_recorder.suspendedEfbViewport = g_recorder.cachedViewport;
  g_recorder.suspendedEfbScissor = g_recorder.cachedScissor;
}

void finish_current_offscreen() {
  AURORA_ASSERT(g_recorder.active() && g_recorder.currentRenderPass != UINT32_MAX,
                "finish_current_offscreen called outside of an active recording frame");
  AURORA_ASSERT(g_recorder.inOffscreen, "finish_current_offscreen called without an active offscreen pass");

  auto& offscreenPass = current_render_passes()[g_recorder.currentRenderPass];
  offscreenPass.discardable = !offscreenPass.has_consumer();
  enqueue_pass(current_frame_packet(), g_recorder.currentRenderPass);
  g_recorder.offscreenColor = {};
  g_recorder.offscreenDepth = {};
}

void start_offscreen(uint32_t width, uint32_t height) {
  AURORA_ASSERT(width != 0 && height != 0, "start_offscreen requires nonzero dimensions ({}x{})", width, height);
  AURORA_ASSERT(g_recorder.active(), "start_offscreen called outside of an active recording frame");

  auto offscreenEntry = get_offscreen_textures(width, height);
  g_recorder.offscreenColor = std::move(offscreenEntry.color);
  g_recorder.offscreenDepth = std::move(offscreenEntry.depth);

  RenderPass newPass{
      .label = pass_label("Offscreen"),
      .depthStencilView = g_recorder.offscreenDepth.view,
      .depthStencilFormat = g_recorder.offscreenDepth.format,
      .copySourceTexture = g_recorder.offscreenColor.texture,
      .copySourceView = g_recorder.offscreenColor.view,
      .copySourceDepthView = g_recorder.offscreenDepth.view,
      .msaaSamples = 1,
      .clearDepthValue = gx::UseReversedZ ? 0.f : 1.f,
      .clearDepth = true,
      .hasDepth = true,
      .hasStencil = false,
  };
  set_single_color_target(newPass, g_recorder.offscreenColor.format, {width, height}, g_recorder.offscreenColor.view);
  current_render_passes().emplace_back(std::move(newPass));
  ++g_recorder.currentRenderPass;
  g_recorder.inOffscreen = true;

  g_recorder.cachedViewport = {0.f, 0.f, static_cast<float>(width), static_cast<float>(height), 0.f, 1.f};
  g_recorder.cachedScissor = {0, 0, static_cast<int32_t>(width), static_cast<int32_t>(height)};
  push_command(CommandType::SetViewport, Command::Data{.setViewport = g_recorder.cachedViewport});
  push_command(CommandType::SetScissor, Command::Data{.setScissor = g_recorder.cachedScissor});
}

void restore_efb() {
  AURORA_ASSERT(g_recorder.active(), "restore_efb called outside of an active recording frame");
  AURORA_ASSERT(g_recorder.inOffscreen, "restore_efb called without a suspended EFB pass");

  g_recorder.inOffscreen = false;
  if (g_recorder.suspendedEfbPass) {
    current_render_passes().emplace_back(std::move(*g_recorder.suspendedEfbPass));
    g_recorder.suspendedEfbPass.reset();
    if (g_recorder.suspendedEfbUi) {   // back under the resumed pass's index
      g_recorder.ui[static_cast<uint32_t>(current_render_passes().size() - 1)] = std::move(*g_recorder.suspendedEfbUi);
      g_recorder.suspendedEfbUi.reset();
    }
  } else {
    auto& pass = current_render_passes().emplace_back();
    pass.label = pass_label("EFB");
    set_efb_targets(pass);
    for (uint32_t i = 0; i < pass.colorAttachmentCount; ++i) {
      pass.colorAttachments[i].clear = false;
      pass.colorAttachments[i].loadOp = wgpu::LoadOp::Undefined;
    }
    pass.clearDepth = false;
  }
  ++g_recorder.currentRenderPass;
  set_efb_targets(current_render_passes()[g_recorder.currentRenderPass]);

  g_recorder.cachedViewport = g_recorder.suspendedEfbViewport;
  g_recorder.cachedScissor = g_recorder.suspendedEfbScissor;
  push_command(CommandType::SetViewport, Command::Data{.setViewport = g_recorder.cachedViewport});
  push_command(CommandType::SetScissor, Command::Data{.setScissor = g_recorder.cachedScissor});
}

void enqueue_op(FramePacket& frame, uint32_t opIndex) {
  if (opIndex >= frame.ops.size() || g_recorder.suppressRenderWorker) {
    return;
  }
  auto op = frame.ops[opIndex];
  render_worker::enqueue_encode_pass(frame.frameId, opIndex, [packet = &frame, op = std::move(op)] {
    if (op.renderPass == nullptr && op.textureCopy == nullptr && op.encoderTask == nullptr) {
      return;
    }
    encode_op(packet->encoder, *packet, op);
  });
}

// last layout per pass index (enqueue_pass), with the deck name fields it saw (`before`) and added (`added`)
struct LayoutCache {std::vector<gx::ui_layout::Element> elements,before,added;gx::ui_layout::Result layout;std::vector<bool> hidden;size_t containers{};bool valid{},battle{};uint64_t owners{};int isolation{};};
std::unordered_map<uint32_t,LayoutCache> g_layoutCache;
// Subsystem isolation of the widescreen layout (battle_subsystems): 0 off, 1 battle stages only, 2 every screen
// (default, user decision 2026-11-26). Start value from PSO_BATTLE_ISOLATE (0 / 1 / 2); the debug window's Render tab
// changes it live.
std::atomic<int> g_uiIsolation{[]{const char* e=std::getenv("PSO_BATTLE_ISOLATE");return e&&e[0]=='0'?0:e&&e[0]=='1'?1:2;}()};

void enqueue_pass(FramePacket& frame, uint32_t passIndex) {
  if (auto found=g_recorder.ui.find(passIndex);found!=g_recorder.ui.end()) {
    auto& bindings=found->second;
    std::vector<gx::ui_layout::Element> elements;
    for(const auto& b:bindings)elements.push_back(b.element);
    {   // A screen-covering grid of 32x32 tiles is a dimming layer (Z menu, play_1030_151708.q14; its texture address varies):
        // Stretch, and out of grouping, where it regrouped the HUD
      std::unordered_map<uint32_t,unsigned> gridTiles;
      // (merged draws join whole tiles, so also multiples of 32)
      auto gridTiles32=[](const gx::ui_layout::Element& e)->unsigned{
        auto on=[](float v){return std::fabs(v/32-std::round(v/32))<=.002f;};
        const float w=e.box.x1-e.box.x0,h=e.box.y1-e.box.y0;
        if(!e.texture||w<31.9f||h<31.9f||!on(w)||!on(h)||!on(e.box.x0)||!on(e.box.y0))return 0;
        return static_cast<unsigned>(std::round(w/32)*std::round(h/32));};
      for(const auto& e:elements)gridTiles[e.texture]+=gridTiles32(e);
      for(auto& e:elements)if(gridTiles32(e)&&gridTiles[e.texture]>=290)e.ruleAnchor=gx::ui_layout::Stretch;
    }
    if(gx::fifo::pso_ui_battle_stage()){   // a screen-sweeping effect layer (DICE BONUS): one Stretch layer, out of
      const auto sweep=gx::ui_layout::sweep_layers(elements);   // grouping, where it pulled HUD panels to Stretch
      for(size_t i=0;i<elements.size();i++)if(sweep[i]&&elements[i].ruleAnchor<0)elements[i].ruleAnchor=gx::ui_layout::Stretch;
    }
    const auto layoutStart=std::chrono::steady_clock::now();
    // A pass whose draw list is exactly last frame's (a still menu) reuses that layout. The deck name fields
    // collected by the frame's earlier passes must match too; a reused pass adds the fields it added then.
    // PSO_UI_LAYOUT_CACHE=0: always compute.
    auto& cache=g_layoutCache;
    static const bool useCache=!(std::getenv("PSO_UI_LAYOUT_CACHE")&&std::getenv("PSO_UI_LAYOUT_CACHE")[0]=='0');
    auto& cached=cache[passIndex];
    std::vector<bool> hidden;
    gx::ui_layout::Result layout;
    size_t containerCount=0;
    const bool battleStage=gx::fifo::pso_ui_battle_stage();   // battle widescreen by owner (anchor_battle_owners)
    const int isolation=g_uiIsolation.load(std::memory_order_relaxed);
    const bool isolate=isolation==2||(isolation==1&&battleStage);
    const uint64_t ownerPattern=isolate?gx::ui_layout::owner_pattern(elements,isolation==2):0;
    auto& fields=g_recorder.deckNameFields;
    if(useCache&&cached.valid&&cached.battle==battleStage&&cached.isolation==isolation&&cached.owners==ownerPattern&&gx::ui_layout::same_elements(cached.before,fields)&&
       gx::ui_layout::same_elements(cached.elements,elements)){
      layout=cached.layout;hidden=cached.hidden;containerCount=cached.containers;
      fields.insert(fields.end(),cached.added.begin(),cached.added.end());
    } else {
      const size_t had=fields.size();
      if(useCache)cached.before=fields;
      // one layout over `els`: the automatic layout, the explicit rules and the passes after them; returns the number
      // of widget containers. With isolation on (g_uiIsolation) it runs once per subsystem (battle_subsystems).
      auto computeLayout=[&](const std::vector<gx::ui_layout::Element>& els,gx::ui_layout::Result& lay,std::vector<bool>& hid)->size_t{
        std::vector<gx::ui_layout::Element> automaticElements;std::vector<size_t> automaticIndex;
        for(size_t i=0;i<els.size();i++)if(els[i].ruleAnchor<0){automaticElements.push_back(els[i]);automaticIndex.push_back(i);}
        const auto containers=gx::ui_layout::widget_containers(automaticElements,&hid);
        const auto world=gx::ui_layout::world_sprite_split(automaticElements);
        if(std::find(world.begin(),world.end(),true)==world.end())lay=gx::ui_layout::classify(automaticElements,containers);
        else{   // 3D-projected sprites stay out of 2D grouping (Center); classify the rest
          std::vector<gx::ui_layout::Element> rest;std::vector<size_t> index;
          for(size_t i=0;i<automaticElements.size();i++)if(!world[i]){rest.push_back(automaticElements[i]);index.push_back(i);}
          const auto restContainers=gx::ui_layout::widget_containers(rest);
          const auto part=gx::ui_layout::classify(rest,restContainers);
          lay=part;lay.anchors.assign(automaticElements.size(),gx::ui_layout::Center);
          for(size_t j=0;j<index.size();j++)lay.anchors[index[j]]=part.anchors[j];
        }
        // PSO_UI_LAYOUT_TRACE="x y": after each automatic pass, print the anchor of every draw whose box holds that point
        static const char* traceAt=std::getenv("PSO_UI_LAYOUT_TRACE");
        auto trace=[&](const char* step){
          if(!traceAt)return;static FILE* f=std::fopen((std::string(traceAt).substr(std::string(traceAt).find(' ',std::string(traceAt).find(' ')+1)+1)).c_str(),"w");
          float x=0,y=0;std::sscanf(traceAt,"%f %f",&x,&y);if(!f)return;
          for(size_t t=0;t<automaticElements.size();t++){const auto& b=automaticElements[t].box;
            if(x>=b.x0&&x<=b.x1&&y>=b.y0&&y<=b.y1)std::fprintf(f,"%s %zu %.1f %.1f %.1f %.1f %u\n",step,t,b.x0,b.y0,b.x1,b.y1,unsigned(lay.anchors[t]));}
          std::fflush(f);};
        trace("classify");
        gx::ui_layout::anchor_deck_widgets(automaticElements,lay,fields);
        trace("anchor_deck_widgets");
        gx::ui_layout::anchor_battle_bars(automaticElements,lay);
        trace("anchor_battle_bars");
        gx::ui_layout::anchor_battle_cards(automaticElements,lay);
        trace("anchor_battle_cards");
        gx::ui_layout::anchor_field_slots(automaticElements,lay);
        trace("anchor_field_slots");
        gx::ui_layout::anchor_side_cards(automaticElements,lay);
        trace("anchor_side_cards");
        gx::ui_layout::anchor_column_hp_bars(automaticElements,lay);
        trace("anchor_column_hp_bars");
        gx::ui_layout::anchor_title_letters(automaticElements,lay);
        trace("anchor_title_letters");
        gx::ui_layout::anchor_ex_labels(automaticElements,lay);
        trace("anchor_ex_labels");
        gx::ui_layout::anchor_stat_panels(automaticElements,lay);
        trace("anchor_stat_panels");
        gx::ui_layout::anchor_status_row(automaticElements,lay,false);   // the panels' sides first: thumbnails copy them
        gx::ui_layout::anchor_combat_rosters(automaticElements,lay);
        trace("anchor_combat_rosters");
        gx::ui_layout::anchor_card_cursor(automaticElements,lay);   // after every card / slot owner is final
        trace("anchor_card_cursor");
        gx::ui_layout::anchor_status_row(automaticElements,lay);   // after the cursor pass: it re-homes the row's cursor
        trace("anchor_status_row");
        gx::ui_layout::anchor_battle_abilities(automaticElements,lay);
        trace("anchor_battle_abilities");
        gx::ui_layout::anchor_chat_bubbles(automaticElements,lay);
        trace("anchor_chat_bubbles");
        gx::ui_layout::apply_widget_containers(automaticElements,containers,lay);
        trace("apply_widget_containers");
        gx::ui_layout::anchor_announcement_text(automaticElements,lay);
        trace("anchor_announcement_text");
        gx::ui_layout::anchor_message_info_text(automaticElements,lay);   // the info message window: one block
        gx::ui_layout::stretch_edge_frames(automaticElements,lay);   // untextured line + corner frames from a screen edge
        gx::ui_layout::anchor_keyboard_windows(automaticElements,lay);   // soft keyboard + input line: Center, by their render functions
        trace("anchor_message_info_text");
        const auto automaticLayout=lay;const auto automaticHidden=hid;
        lay.anchors.resize(els.size());hid.assign(els.size(),false);
        for(size_t i=0;i<els.size();i++)if(els[i].ruleAnchor>=0)lay.anchors[i]=static_cast<gx::ui_layout::Anchor>(els[i].ruleAnchor);
        for(size_t i=0;i<automaticIndex.size();i++){lay.anchors[automaticIndex[i]]=automaticLayout.anchors[i];hid[automaticIndex[i]]=automaticHidden[i];}
        gx::ui_layout::anchor_result_content(els,lay);
        gx::ui_layout::anchor_text_on_panels(els,lay);   // after rules: a ruled button carries its label
        // Column ownership is final even after a card vanishes or another semantic pass overlaps it.
        gx::ui_layout::anchor_column_hp_bars(els,lay);
        return containers.size();
      };
      if(isolate){
        const auto subsystem=gx::ui_layout::battle_subsystems(elements,isolation==2);
        std::vector<uint32_t> keys;
        for(uint32_t k:subsystem)if(std::find(keys.begin(),keys.end(),k)==keys.end())keys.push_back(k);
        layout.anchors.assign(elements.size(),gx::ui_layout::Center);hidden.assign(elements.size(),false);
        for(uint32_t key:keys){
          std::vector<gx::ui_layout::Element> part;std::vector<size_t> index;
          for(size_t i=0;i<elements.size();i++)if(subsystem[i]==key){part.push_back(elements[i]);index.push_back(i);}
          // tickers (gx::ui_layout::layer_tickers) stay out of the layout and take their panel's anchor
          const auto ticker=gx::ui_layout::layer_tickers(part);
          std::vector<gx::ui_layout::Element> rest;std::vector<size_t> restIndex,local(part.size(),part.size());
          for(size_t j=0;j<part.size();j++)if(ticker[j]==part.size()){local[j]=rest.size();rest.push_back(part[j]);restIndex.push_back(index[j]);}
          gx::ui_layout::Result partLayout;std::vector<bool> partHidden;
          containerCount+=computeLayout(rest,partLayout,partHidden);
          for(size_t j=0;j<restIndex.size();j++){layout.anchors[restIndex[j]]=partLayout.anchors[j];hidden[restIndex[j]]=partHidden[j];}
          for(size_t j=0;j<part.size();j++)if(ticker[j]!=part.size())layout.anchors[index[j]]=partLayout.anchors[local[ticker[j]]];
        }
      }else containerCount=computeLayout(elements,layout,hidden);
      gx::ui_layout::anchor_window_effect_lights(elements,layout);   // across subsystems: a light takes what it lights
      if(battleStage)gx::ui_layout::keep_side_widgets(elements,layout);   // a side widget never goes Stretch (DICE BONUS)
      if(useCache){cached.elements=elements;cached.layout=layout;cached.hidden=hidden;cached.containers=containerCount;cached.battle=battleStage;cached.isolation=isolation;cached.owners=ownerPattern;
        cached.added.assign(fields.begin()+had,fields.end());cached.valid=true;}
    }
    if(static FILE* dump=std::getenv("PSO_UI_LAYOUT_DUMP")?std::fopen(std::getenv("PSO_UI_LAYOUT_DUMP"),"w"):nullptr;dump){
      static unsigned pass=0;
      static const unsigned limit=std::getenv("PSO_UI_LAYOUT_DUMP_PASSES")?std::strtoul(std::getenv("PSO_UI_LAYOUT_DUMP_PASSES"),nullptr,10):32;
      // PSO_UI_LAYOUT_DUMP_BOX="x0,y0,x1,y1" (a test aid): only items touching this box in 640x480 units - long replays
      static const gx::ui_layout::Rect only=[]{gx::ui_layout::Rect r{-1e9f,-1e9f,1e9f,1e9f};
        if(const char* s=std::getenv("PSO_UI_LAYOUT_DUMP_BOX"))std::sscanf(s,"%f,%f,%f,%f",&r.x0,&r.y0,&r.x1,&r.y1);return r;}();
      if(pass++<limit){for(size_t i=0;i<elements.size();i++){
        if(elements[i].box.x1<only.x0||elements[i].box.x0>only.x1||elements[i].box.y1<only.y0||elements[i].box.y0>only.y1)continue;
        const auto& e=elements[i];std::fprintf(dump,"pass %u item %zu rect %.3f %.3f %.3f %.3f tex %08X context %016llX clip %016llX depth %.9g anchor %u hidden %u next %u field %u bar %u stat %u hand %u side %u tag %u font %u art %u rule %d ability %u roster %u bstage %u owner %u %08X own %u %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X born %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X\n",pass,i,e.box.x0,e.box.y0,e.box.x1,e.box.y1,e.texture,(unsigned long long)e.context,(unsigned long long)e.clip,e.depth,unsigned(layout.anchors[i]),unsigned(hidden[i]),unsigned(e.wordSelectNext),unsigned(e.fieldSlot),unsigned(e.battleBar),unsigned(e.statPanel),unsigned(e.battleCard),unsigned(e.sideCard),unsigned(e.playerTag),unsigned(e.font),unsigned(e.compressedArtwork),e.ruleAnchor,unsigned(e.abilityTile),unsigned(e.combatPanel),unsigned(battleStage),unsigned(e.ownerKind),unsigned(e.owner),unsigned(e.tagKind),e.chain[0],e.chain[1],e.chain[2],e.chain[3],e.chain[4],e.chain[5],e.chain[6],e.chain[7],e.chain[8],e.chain[9],e.chain[10],e.chain[11],e.frame[0],e.frame[1],e.frame[2],e.frame[3],e.frame[4],e.frame[5],e.frame[6],e.frame[7],e.frame[8],e.frame[9],e.frame[10],e.frame[11],e.born[0],e.born[1],e.born[2],e.born[3],e.born[4],e.born[5],e.born[6],e.born[7],e.born[8],e.born[9],e.born[10],e.born[11]);
        // exact box and the remaining markers, for offline replays of classify (temp/anchor_fix_1111/harness.cpp)
        std::fprintf(dump,"pass %u extra %zu exact %a %a %a %a %a ord %u bubble %u ticker %u whp %u sfg %u cursor %u chp %u ex %u npanel %u micon %u tut %u deck %u dname %u dmenu %u dport %u dart %u dtile %u dpart %u rows %u cedge %u csep %u\n",
          pass,i,e.box.x0,e.box.y0,e.box.x1,e.box.y1,e.depth,unsigned(e.depthOrdered),unsigned(e.chatBubble),unsigned(e.hintTicker),unsigned(e.worldHpBar),
          unsigned(e.smallFontGlyph),unsigned(e.cursorCorner),unsigned(e.columnHpBar),unsigned(e.exLabel),unsigned(e.playerNamePanel),unsigned(e.centralMenuIcon),
          unsigned(e.tutorialBackground),unsigned(e.deckEditor),unsigned(e.deckNameField),unsigned(e.deckMenuPanel),unsigned(e.deckPortrait),unsigned(e.deckArtwork),
          unsigned(e.deckAnimatedTile),unsigned(e.deckPart),unsigned(e.resultRows),unsigned(e.chartEdge),unsigned(e.chartSeparator));
      }std::fflush(dump);}
    }
    if(static FILE* log=std::getenv("PSO_UI_LAYOUT_LOG")?std::fopen(std::getenv("PSO_UI_LAYOUT_LOG"),"w"):nullptr;log){
      size_t anchors[4]{};for(auto a:layout.anchors)anchors[a]++;
      std::fprintf(log,"elements %zu groups %zu backgrounds %zu center %zu stretch %zu left %zu right %zu limited %d containers %zu ms %.3f\n",elements.size(),layout.groups,layout.backgrounds,anchors[0],anchors[1],anchors[2],anchors[3],layout.limited,containerCount,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-layoutStart).count());std::fflush(log);
    }
    auto& commands=frame.renderPasses[passIndex].commands;
    std::unordered_map<uint64_t,Range> copies;
    bool copiedUniform=false;
    CommandList adjusted;adjusted.reserve(commands.size()+bindings.size()*2);
    size_t next=0;
    for(uint32_t ci=0;ci<commands.size();ci++) {
      auto command=std::move(commands[ci]);
      if(next<bindings.size()&&bindings[next].command==ci) {
        const size_t item=next++;
        const auto& b=bindings[item];const auto anchor=layout.anchors[item];
        if(hidden[item]){gx::fifo::pso_ui_inspect_hidden(b.firstInspect,b.lastInspect);continue;}
        gx::fifo::pso_ui_inspect_anchor(b.firstInspect,b.lastInspect,static_cast<uint8_t>(anchor));
        if(anchor!=gx::ui_layout::Center && b.uniform.size>=b.projectionOffset+64 && b.factor>0) {
          gx::DrawData draw;
          std::memcpy(&draw,command.data.draw.payload.data(),sizeof(draw));
          const uint64_t key=(uint64_t(b.uniform.offset)<<2)|anchor;
          auto it=copies.find(key);
          if(it==copies.end()) {
            std::vector<uint8_t> bytes(b.uniform.size);
            std::memcpy(bytes.data(),frame.uniforms.data()+b.uniform.offset,bytes.size());
            float projection[16];std::memcpy(projection,bytes.data()+b.projectionOffset,64);
            gx::ui_layout::transform_projection(projection,anchor,b.factor);
            std::memcpy(bytes.data()+b.projectionOffset,projection,64);
            const size_t aligned=align_uniform(static_cast<uint32_t>(frame.uniforms.size()));
            const bool fits=frame.uniforms.owned()||aligned+bytes.size()+gx::MaxUniformSize<=frame.uniforms.capacity();
            const Range range=fits?push(frame.uniforms,bytes.data(),bytes.size(),resources().limits.minUniformBufferOffsetAlignment):Range{};
            it=copies.emplace(key,range).first;
          }
          if(!it->second.size) {
            gx::fifo::pso_ui_inspect_anchor(b.firstInspect,b.lastInspect,gx::ui_layout::Center);
            adjusted.push_back(std::move(command));
            continue;
          }
          copiedUniform=true;
          draw.uniformRange=it->second;
          std::memcpy(command.data.draw.payload.data(),&draw,sizeof(draw));
          auto clip=b.scissor;
          if(clip.width<b.windowWidth-1) {
            const float pad=b.windowWidth*(1-b.factor)*0.5f;
            if(anchor==gx::ui_layout::Stretch){clip.x=static_cast<int32_t>(std::floor((clip.x-pad)/b.factor));clip.width=static_cast<int32_t>(std::ceil(clip.width/b.factor));}
            else clip.x+=static_cast<int32_t>(std::round(anchor==gx::ui_layout::Left?-pad:pad));
            const int32_t right=std::clamp(clip.x+clip.width,0,static_cast<int32_t>(b.windowWidth));
            clip.x=std::clamp(clip.x,0,static_cast<int32_t>(b.windowWidth));clip.width=std::max(0,right-clip.x);
            adjusted.push_back({.type=CommandType::SetScissor,.data={.setScissor=clip}});
            adjusted.push_back(std::move(command));
            adjusted.push_back({.type=CommandType::SetScissor,.data={.setScissor=b.scissor}});
            continue;
          }
        }
      }
      adjusted.push_back(std::move(command));
    }
    commands=std::move(adjusted);g_recorder.ui.erase(found);
    // Bind groups reserve MaxUniformSize even for smaller shaders. Keep the
    // same trailing safety range after the newly appended projection copies.
    if(copiedUniform)frame.uniforms.append_zeroes(gx::MaxUniformSize);
  }
  seal_pass(frame, passIndex);
  const auto opIndex = static_cast<uint32_t>(frame.ops.size());
  frame.ops.emplace_back(capture_frame_op(frame, FrameOpType::RenderPass, passIndex));
  enqueue_op(frame, opIndex);
}
} // namespace

namespace detail {

void begin_recording(FramePacket& packet, size_t frameSlot) {
  CHECK(!g_recorder.active(), "A recording session is already active");
  if (g_recorder.normalRequested && webgpu::enable_normal_buffer()) {
    g_recorder.normalRequested = false;
  }
  g_recorder.packet = &packet;
  g_recorder.frameSlot = frameSlot;
  g_passSnapshotPools[frameSlot].used = 0;
  g_recorder.drawCallCount = 0;
  g_recorder.mergedDrawCallCount = 0;
  g_recorder.ui.clear();
  gx::fifo::pso_ui_begin_frame();
  g_recorder.deckNameFields.clear();
  g_recorder.suspendedEfbPass.reset();
  g_recorder.suspendedEfbUi.reset();

  current_render_passes().emplace_back();
  auto& pass = current_render_passes()[0];
  pass.label = pass_label("EFB");
  set_efb_targets(pass);
  pass.colorAttachments[SceneColorAttachmentIndex].clearValue = gx::g_gxState.clearColor;
  pass.clearDepthValue = gx::clear_depth_value();
  g_recorder.currentRenderPass = 0;
  g_recorder.cachedViewport = gx::map_logical_viewport(gx::g_gxState.logicalViewport);
  g_recorder.cachedScissor = gx::map_logical_scissor(gx::g_gxState.logicalScissor);
  push_command(CommandType::SetViewport, Command::Data{.setViewport = g_recorder.cachedViewport});
  push_command(CommandType::SetScissor, Command::Data{.setScissor = g_recorder.cachedScissor});
}

RecordedFrame end_recording() {
  CHECK(g_recorder.active(), "No active recording session");
  AURORA_ASSERT(!g_recorder.inOffscreen, "end_frame called while offscreen rendering is active");
  AURORA_ASSERT(g_recorder.currentRenderPass == UINT32_MAX,
                "end_frame called before finish finalized the current render pass");
  auto& frame = g_recorder.frame();
  frame.stats.drawCallCount = g_recorder.drawCallCount;
  frame.stats.mergedDrawCallCount = g_recorder.mergedDrawCallCount;
  frame.stats.lastVertSize = frame.verts.size();
  frame.stats.lastUniformSize = frame.uniforms.size();
  frame.stats.lastIndexSize = frame.indices.size();
  frame.stats.lastStorageSize = frame.storage.size();
  frame.stats.lastTextureUploadSize = frame.textureUpload.size();

  for (auto& array : gx::g_gxState.arrays) {
    array.cachedRange = {};
  }
#if defined(AURORA_GFX_DEBUG_GROUPS)
  if (!g_recorder.debugGroupStack.empty()) {
    for (auto& item : std::ranges::reverse_view(g_recorder.debugGroupStack)) {
      Log.warn("Debug group was not popped at end of frame: {}", item);
    }
    g_recorder.debugGroupStack.clear();
  }
#endif
  const RecordedFrame recorded{.packet = g_recorder.packet, .frameSlot = g_recorder.frameSlot};
  g_recorder.packet = nullptr;
  g_recorder.frameSlot = 0;
  return recorded;
}

void shutdown_recording() {
  for (auto& pool : g_passSnapshotPools) {
    pool = {};
  }
  g_recorder.currentRenderPass = UINT32_MAX;
  g_offscreenCache.clear();
  g_recorder.offscreenColor = {};
  g_recorder.offscreenDepth = {};
  g_recorder.suspendedEfbPass.reset();
  g_recorder.inOffscreen = false;
  g_recorder.packet = nullptr;
  g_recorder.frameSlot = 0;
  g_recorder.suppressRenderWorker = false;
  g_recorder.normalRequested = false;
}

namespace testing {

void suppress_render_worker(bool suppress) noexcept { g_recorder.suppressRenderWorker = suppress; }

void seed_offscreen_cache(uint32_t width, uint32_t height, wgpu::TextureFormat colorFormat,
                          wgpu::TextureFormat depthFormat) {
  const wgpu::Extent3D size{width, height, 1};
  g_offscreenCache.insert_or_assign(OffscreenCacheKey{width, height},
                                    OffscreenCacheEntry{
                                        .color = {.size = size, .format = colorFormat},
                                        .depth = {.size = size, .format = depthFormat},
                                    });
}

} // namespace testing

void increment_merged_draw_count() noexcept {
  if (g_recorder.active()) {
    ++g_recorder.mergedDrawCallCount;
  }
}

} // namespace detail

void queue_texture_upload(TextureUpload upload) {
  if (g_recorder.currentRenderPass != UINT32_MAX) {
    AURORA_ASSERT(!current_render_passes()[g_recorder.currentRenderPass].sealed,
                  "Attempted to append texture upload to sealed render pass {}", g_recorder.currentRenderPass);
  }
  current_frame_packet().textureUploads.emplace_back(std::move(upload));
}

void queue_texture_upload_data(const uint8_t* data, uint32_t bytesPerRow, uint32_t rowsPerImage,
                               wgpu::TexelCopyTextureInfo tex, wgpu::Extent3D size) {
  const auto copyBytesPerRow = AURORA_ALIGN(bytesPerRow, 256);
  auto& frame = current_frame_packet();
  if (frame.textureUpload.size() + copyBytesPerRow * rowsPerImage <= TextureUploadSize) {
    const auto range = push_texture_data(data, bytesPerRow, rowsPerImage);
    const wgpu::TexelCopyBufferLayout layout{
        .offset = range.offset,
        .bytesPerRow = bytesPerRow,
        .rowsPerImage = rowsPerImage,
    };
    queue_texture_upload(TextureUpload{layout, std::move(tex), size});
    return;
  }

  const uint64_t uploadSize = copyBytesPerRow * rowsPerImage;
  const wgpu::BufferDescriptor descriptor{
      .label = "Overflow Texture Upload Buffer",
      .usage = wgpu::BufferUsage::MapWrite | wgpu::BufferUsage::CopySrc,
      .size = uploadSize,
      .mappedAtCreation = true,
  };
  auto buffer = webgpu::g_device.CreateBuffer(&descriptor);
  auto* dst = static_cast<uint8_t*>(buffer.GetMappedRange(0, uploadSize));
  for (uint32_t row = 0; row < rowsPerImage; ++row) {
    memcpy(dst, data, bytesPerRow);
    data += bytesPerRow;
    dst += copyBytesPerRow;
  }
  buffer.Unmap();

  const wgpu::TexelCopyBufferLayout layout{
      .offset = 0,
      .bytesPerRow = bytesPerRow,
      .rowsPerImage = rowsPerImage,
  };
  queue_texture_upload(TextureUpload{layout, std::move(tex), size, std::move(buffer)});
}

void queue_texture_copy(wgpu::TexelCopyTextureInfo src, wgpu::TexelCopyTextureInfo dst, wgpu::Extent3D size) {
  ZoneScoped;
  auto& frame = current_frame_packet();
  if (g_recorder.currentRenderPass != UINT32_MAX) {
    enqueue_pass(frame, g_recorder.currentRenderPass);
    g_recorder.currentRenderPass = UINT32_MAX;
  }

  const auto copyIndex = static_cast<uint32_t>(frame.textureCopies.size());
  frame.textureCopies.emplace_back(TextureCopy{
      .src = std::move(src),
      .dst = std::move(dst),
      .size = size,
  });
  const auto opIndex = static_cast<uint32_t>(frame.ops.size());
  frame.ops.emplace_back(capture_frame_op(frame, FrameOpType::TextureCopy, copyIndex));
  enqueue_op(frame, opIndex);
}

void begin_color_pass(const ColorPassDescriptor& desc) {
  ZoneScoped;
  auto& frame = current_frame_packet();
  if (g_recorder.currentRenderPass != UINT32_MAX) {
    enqueue_pass(frame, g_recorder.currentRenderPass);
  }

  RenderPass pass{
      .label = desc.label != nullptr ? desc.label : "",
      .depthStencilView = desc.depthStencilView,
      .depthStencilFormat = desc.depthStencilFormat,
      .msaaSamples = desc.sampleCount,
      .clearDepthValue = desc.depthClearValue,
      .depthLoadOp = desc.depthLoadOp,
      .depthStoreOp = desc.depthStoreOp,
      .stencilLoadOp = desc.stencilLoadOp,
      .stencilStoreOp = desc.stencilStoreOp,
      .stencilClearValue = desc.stencilClearValue,
      .clearDepth = desc.depthLoadOp == wgpu::LoadOp::Clear,
      .hasDepth = desc.hasDepth,
      .hasStencil = desc.hasStencil,
  };
  set_single_color_target(pass, desc.colorFormat, desc.targetSize, desc.colorView, desc.resolveView);
  auto& color = pass.colorAttachments[SceneColorAttachmentIndex];
  color.clearValue = {
      static_cast<float>(desc.clearColor.r),
      static_cast<float>(desc.clearColor.g),
      static_cast<float>(desc.clearColor.b),
      static_cast<float>(desc.clearColor.a),
  };
  color.loadOp = desc.colorLoadOp;
  color.storeOp = desc.colorStoreOp;
  color.clear = desc.colorLoadOp == wgpu::LoadOp::Clear;
  pass.commands.reserve(128);
  frame.renderPasses.emplace_back(std::move(pass));
  g_recorder.currentRenderPass = static_cast<uint32_t>(frame.renderPasses.size() - 1);

  g_recorder.cachedViewport = {
      0.f, 0.f, static_cast<float>(desc.targetSize.width), static_cast<float>(desc.targetSize.height), 0.f, 1.f};
  g_recorder.cachedScissor = {0, 0, static_cast<int32_t>(desc.targetSize.width),
                              static_cast<int32_t>(desc.targetSize.height)};
  push_command(CommandType::SetViewport, Command::Data{.setViewport = g_recorder.cachedViewport});
  push_command(CommandType::SetScissor, Command::Data{.setScissor = g_recorder.cachedScissor});
}

void end_color_pass() {
  ZoneScoped;
  if (g_recorder.currentRenderPass == UINT32_MAX) {
    return;
  }
  enqueue_pass(current_frame_packet(), g_recorder.currentRenderPass);
  g_recorder.currentRenderPass = UINT32_MAX;
}

template <>
gx::DrawData* get_last_draw_command() {
  if (g_recorder.currentRenderPass >= current_render_passes().size()) {
    return nullptr;
  }
  auto& last = current_render_passes()[g_recorder.currentRenderPass].commands.back();
  if (last.type != CommandType::Draw || last.data.draw.encoder != encode_draw<gx::render, gx::DrawData>) {
    return nullptr;
  }
  return &inline_payload<gx::DrawData>(last.data.draw.payload.data());
}

Vec2<uint32_t> get_render_target_size() noexcept {
  if (g_recorder.currentRenderPass < current_render_passes().size()) {
    const auto& size =
        current_render_passes()[g_recorder.currentRenderPass].colorAttachments[SceneColorAttachmentIndex].size;
    return {size.width, size.height};
  }
  const auto windowSize = window::get_window_size();
  return {windowSize.fb_width, windowSize.fb_height};
}

void set_viewport(const Viewport& cmd) noexcept {
  if (cmd != g_recorder.cachedViewport) {
    push_command(CommandType::SetViewport, Command::Data{.setViewport = cmd});
    g_recorder.cachedViewport = cmd;
  }
}

void set_scissor(const ClipRect& cmd) noexcept {
  if (cmd != g_recorder.cachedScissor) {
    push_command(CommandType::SetScissor, Command::Data{.setScissor = cmd});
    g_recorder.cachedScissor = cmd;
  }
}

template <>
void push_draw_command(clear::DrawData data) {
  push_draw_command(make_draw_command<clear::render>(data));
}

template <>
PipelineRef pipeline_ref(const clear::PipelineConfig& config) {
  return find_pipeline(config, get_render_target_layout());
}

void resolve_pass_into(TextureHandle texture, ClipRect rect, bool clearColor, bool clearAlpha, bool clearDepth,
                       Vec4<float> clearColorValue, float clearDepthValue, GXTexFmt resolveFormat) {
  pso_post_aa::note_efb_copy(clearDepth);   // PSO recomp patch (modern lighting): a pass of its own ends here
  // Resolve current render pass
  auto& prevPass = current_render_passes()[g_recorder.currentRenderPass];
  prevPass.resolveTarget = std::move(texture);
  prevPass.resolveRect = rect;
  prevPass.resolveFormat = resolveFormat;
  // Push UV transform uniform for tex_copy_conv (crop region in UV space)
  const auto srcW = static_cast<float>(prevPass.colorAttachments[SceneColorAttachmentIndex].size.width);
  const auto srcH = static_cast<float>(prevPass.colorAttachments[SceneColorAttachmentIndex].size.height);
  const std::array uvTransform{
      static_cast<float>(rect.x) / srcW,
      static_cast<float>(rect.y) / srcH,
      static_cast<float>(rect.width) / srcW,
      static_cast<float>(rect.height) / srcH,
  };
  prevPass.resolveUniformRange = push_uniform(uvTransform);
  enqueue_pass(current_frame_packet(), g_recorder.currentRenderPass);

  // Populate new render pass from previous
  const auto msaaSamples = prevPass.msaaSamples;
  RenderPass newPass{
      .label = pass_label(g_recorder.inOffscreen ? "Offscreen" : "EFB"),
      .colorAttachments = prevPass.colorAttachments,
      .colorAttachmentCount = prevPass.colorAttachmentCount,
      .depthStencilView = prevPass.depthStencilView,
      .depthStencilFormat = prevPass.depthStencilFormat,
      .copySourceTexture = prevPass.copySourceTexture,
      .copySourceView = prevPass.copySourceView,
      .copySourceDepthView = prevPass.copySourceDepthView,
      .copySourceNormalTexture = prevPass.copySourceNormalTexture,
      .msaaSamples = msaaSamples,
      .clearDepthValue = clearDepthValue,
      .clearDepth = clearDepth,
      .hasDepth = prevPass.hasDepth,
      .hasStencil = prevPass.hasStencil,
  };
  const bool fullColorClear = clearColor && clearAlpha;
  for (uint32_t i = 0; i < newPass.colorAttachmentCount; ++i) {
    auto& color = newPass.colorAttachments[i];
    color.loadOp = wgpu::LoadOp::Undefined;
    if (color.semantic == ColorAttachmentSemantic::Normal && clearDepth) {
      color.clear = true;
    } else {
      color.clear = false;
    }
  }
  if (fullColorClear) {
    auto& sceneColor = newPass.colorAttachments[SceneColorAttachmentIndex];
    sceneColor.clear = true;
    sceneColor.clearValue = clearColorValue;
  }
  newPass.commands.reserve(2048);
  current_render_passes().emplace_back(std::move(newPass));
  ++g_recorder.currentRenderPass;

  if (!fullColorClear && (clearColor || clearAlpha)) {
    // If we're only clearing color _or_ alpha, perform a clear draw
    push_draw_command(clear::DrawData{
        .pipeline = pipeline_ref(clear::PipelineConfig{
            .clearColor = clearColor,
            .clearAlpha = clearAlpha,
            .clearDepth = false,
        }),
        .color =
            wgpu::Color{
                .r = clearColorValue.x(),
                .g = clearColorValue.y(),
                .b = clearColorValue.z(),
                .a = clearColorValue.w(),
            },
    });
  }
  push_command(CommandType::SetViewport, Command::Data{.setViewport = g_recorder.cachedViewport});
  push_command(CommandType::SetScissor, Command::Data{.setScissor = g_recorder.cachedScissor});
}

void queue_palette_conv(tex_palette_conv::ConvRequest req) {
  auto& renderPass = current_render_passes()[g_recorder.currentRenderPass];
  AURORA_ASSERT(!renderPass.sealed, "Attempted to append palette conversion to sealed render pass {}",
                g_recorder.currentRenderPass);
  renderPass.paletteConvs.push_back(std::move(req));
}

bool is_offscreen() noexcept { return g_recorder.inOffscreen; }

bool has_normal_attachment() noexcept {
  CHECK(g_recorder.currentRenderPass != UINT32_MAX, "has_normal_attachment called outside of a frame");
  const auto& pass = current_render_passes()[g_recorder.currentRenderPass];
  for (uint32_t i = 0; i < pass.colorAttachmentCount; ++i) {
    if (pass.colorAttachments[i].semantic == ColorAttachmentSemantic::Normal) {
      return true;
    }
  }
  return false;
}

RenderTargetLayout get_render_target_layout() noexcept {
  CHECK(g_recorder.currentRenderPass != UINT32_MAX, "get_render_target_layout called outside of a frame");
  return current_render_passes()[g_recorder.currentRenderPass].target_layout();
}

void clear_caches() noexcept {
  g_offscreenCache.clear();
  clear_bind_group_cache();
}

bool push_custom_draw(DrawTypeId type, const void* payload, size_t payloadSize) {
  if (type == InvalidDrawType) {
    Log.warn("push_custom_draw: invalid draw type");
    return false;
  }
  if (payloadSize > InlineDrawPayloadSize) {
    Log.warn("push_custom_draw: payload size {} exceeds inline payload size {}", payloadSize, InlineDrawPayloadSize);
    return false;
  }
  if (payloadSize > 0 && payload == nullptr) {
    Log.warn("push_custom_draw: non-zero payload size with null payload");
    return false;
  }
  if (!find_runtime_draw_type(type)) {
    Log.warn("push_custom_draw: unregistered draw type {:#x}", type);
    return false;
  }

  gx::fifo::drain();

  if (!g_recorder.active() || g_recorder.currentRenderPass == UINT32_MAX) {
    Log.warn("push_custom_draw: called outside an active render pass");
    return false;
  }

  CustomDrawCommand draw{};
  draw.type = type;
  draw.payloadSize = static_cast<uint32_t>(payloadSize);
  if (payloadSize > 0) {
    std::memcpy(draw.payload.data(), payload, payloadSize);
  }
  push_command(CommandType::CustomDraw, Command::Data{.customDraw = draw});
  ++g_recorder.drawCallCount;
  return true;
}

void begin_offscreen(uint32_t width, uint32_t height) {
  ZoneScoped;
  AURORA_ASSERT(width != 0 && height != 0, "begin_offscreen requires nonzero dimensions ({}x{})", width, height);
  AURORA_ASSERT(g_recorder.active() && g_recorder.currentRenderPass != UINT32_MAX,
                "begin_offscreen called outside of an active recording frame");

  if (g_recorder.inOffscreen) {
    finish_current_offscreen();
  } else {
    suspend_efb();
  }
  start_offscreen(width, height);
}

void end_offscreen() {
  ZoneScoped;
  finish_current_offscreen();
  restore_efb();
}

void release_offscreen_cache(uint32_t width, uint32_t height) {
  // Recorded packets own their texture references until GPU work completes.
  g_offscreenCache.erase(OffscreenCacheKey{width, height});
}

bool create_pass(uint32_t width, uint32_t height) {
  if (width == 0 || height == 0) {
    Log.warn("create_pass: invalid size {}x{}", width, height);
    return false;
  }

  gx::fifo::drain();

  if (!g_recorder.active() || g_recorder.currentRenderPass == UINT32_MAX) {
    Log.warn("create_pass: called outside an active render pass");
    return false;
  }
  if (g_recorder.inOffscreen) {
    Log.warn("create_pass: an offscreen pass is already active (nesting is unsupported)");
    return false;
  }

  begin_offscreen(width, height);
  return true;
}

bool resolve_pass(const ResolveDesc& desc, ResolvedTargets& out) {
  out = {};
  gx::fifo::drain();

  if (!g_recorder.active() || g_recorder.currentRenderPass == UINT32_MAX) {
    Log.warn("resolve_pass: called outside an active render pass");
    return false;
  }

  bool wantDepth = desc.depth;
  if (wantDepth && !tex_copy_conv::snapshot_depth_supported()) {
    Log.warn("resolve_pass: depth snapshots are unsupported on this device");
    wantDepth = false;
  }

  auto& prevPass = current_render_passes()[g_recorder.currentRenderPass];
  const uint32_t width = prevPass.colorAttachments[SceneColorAttachmentIndex].size.width;
  const uint32_t height = prevPass.colorAttachments[SceneColorAttachmentIndex].size.height;
  const bool wantNormal = desc.normal && prevPass.copySourceNormalTexture;
  if (desc.normal && !g_recorder.inOffscreen && !webgpu::g_graphicsConfig.normalBuffer && webgpu::g_hasCoreFeatures &&
      webgpu::g_graphicsConfig.msaaSamples == 1) {
    g_recorder.normalRequested = true;
  }
  // Requesting no snapshots is a plain pass break (or offscreen close, discarding its output).
  if (desc.color || wantDepth || wantNormal) {
    auto& entry = acquire_pass_snapshot(width, height, desc.color, wantDepth, wantNormal);
    if (desc.color) {
      prevPass.snapshotColorDst = entry.color.texture;
      out.color = entry.color.view;
      out.colorFormat = entry.color.format;
    }
    if (wantDepth) {
      prevPass.snapshotDepthDst = entry.depth.view;
      out.depth = entry.depth.view;
    }
    if (wantNormal) {
      prevPass.snapshotNormalDst = entry.normal.texture;
      out.normal = entry.normal.view;
    }
  }
  out.width = width;
  out.height = height;

  if (g_recorder.inOffscreen) {
    // Seal the offscreen pass and resume the EFB.
    end_offscreen();
    return true;
  }

  // Seal the current EFB pass and continue on a new one that loads the existing contents.
  // EFB writes persist into the loading continuation, so content keeps the pass alive even
  // without a consumer.
  prevPass.discardable = !prevPass.has_consumer() && !prevPass.has_content();
  enqueue_pass(current_frame_packet(), g_recorder.currentRenderPass);
  resume_efb_pass_loading(prevPass);
  return true;
}

void set_pass_depth_snapshot(const wgpu::TextureView& dst) {
  if (!dst || !tex_copy_conv::snapshot_depth_supported()) return;
  if (!g_recorder.active() || g_recorder.currentRenderPass == UINT32_MAX) return;
  current_render_passes()[g_recorder.currentRenderPass].snapshotDepthDst = dst;
}

bool push_encoder_task(EncoderTaskId type, const void* payload, size_t payloadSize) {
  if (type == InvalidEncoderTask) {
    Log.warn("push_encoder_task: invalid encoder task type");
    return false;
  }
  if (payloadSize > InlineDrawPayloadSize) {
    Log.warn("push_encoder_task: payload size {} exceeds inline payload size {}", payloadSize, InlineDrawPayloadSize);
    return false;
  }
  if (payloadSize > 0 && payload == nullptr) {
    Log.warn("push_encoder_task: non-zero payload size with null payload");
    return false;
  }
  if (!find_runtime_encoder_task_type(type)) {
    Log.warn("push_encoder_task: unregistered encoder task type {:#x}", type);
    return false;
  }

  gx::fifo::drain();
  return detail::push_encoder_task_in_fifo(type, payload, payloadSize);
}

namespace detail {
bool push_encoder_task_in_fifo(EncoderTaskId type, const void* payload, size_t payloadSize) {
  if (!g_recorder.active() || g_recorder.currentRenderPass == UINT32_MAX) {
    Log.warn("push_encoder_task: called outside an active render pass");
    return false;
  }
  if (g_recorder.inOffscreen) {
    Log.warn("push_encoder_task: unsupported while an offscreen pass is active");
    return false;
  }

  // Seal the current EFB pass, record the task between it and a continuation
  // pass that loads the existing contents. EFB writes persist into the continuation, so
  // content keeps the sealed pass alive even without a consumer.
  auto& frame = current_frame_packet();
  auto& prevPass = current_render_passes()[g_recorder.currentRenderPass];
  prevPass.discardable = !prevPass.has_consumer() && !prevPass.has_content();
  enqueue_pass(frame, g_recorder.currentRenderPass);

  const auto taskIndex = static_cast<uint32_t>(frame.encoderTasks.size());
  auto& task = frame.encoderTasks.emplace_back(EncoderTask{.type = type});
  task.payloadSize = static_cast<uint32_t>(payloadSize);
  if (payloadSize > 0) {
    std::memcpy(task.payload.data(), payload, payloadSize);
  }
  const auto opIndex = static_cast<uint32_t>(frame.ops.size());
  frame.ops.emplace_back(capture_frame_op(frame, FrameOpType::EncoderTask, taskIndex));
  enqueue_op(frame, opIndex);

  resume_efb_pass_loading(prevPass);
  return true;
}
} // namespace detail

template <>
void push_draw_command(gx::DrawData data) {
  push_draw_command(make_draw_command<gx::render>(data));
}

bool pso_ui_can_merge(const gx::ui_layout::Element* element) noexcept {
  const auto it=g_recorder.ui.find(g_recorder.currentRenderPass);
  const bool previous=it!=g_recorder.ui.end()&&!it->second.empty()&&
    it->second.back().command+1==g_recorder.passes()[g_recorder.currentRenderPass].commands.size();
  if(!element)return !previous;
  if(!previous)return false;
  const auto& a=it->second.back().element;
  return a.ruleAnchor==element->ruleAnchor&&a.columnHpBar==element->columnHpBar&&
         !a.wordSelectNext&&!element->wordSelectNext&&
         a.deckPart==gx::ui_layout::DeckPart::None&&element->deckPart==gx::ui_layout::DeckPart::None&&
         a.deckNameField==element->deckNameField&&a.deckMenuPanel==element->deckMenuPanel&&
         a.deckPortrait==element->deckPortrait&&a.deckArtwork==element->deckArtwork&&
         a.deckAnimatedTile==element->deckAnimatedTile&&
         a.deckEditor==element->deckEditor&&a.font==element->font&&
         a.texture==element->texture&&a.tutorialBackground==element->tutorialBackground&&
         gx::ui_layout::same_plane(a,*element)&&gx::ui_layout::adjacent(a.box,element->box);
}
void pso_ui_note(const gx::ui_layout::Element& element,Range uniform,uint32_t projectionOffset,
                 float factor,float windowWidth,uint32_t inspectIndex,bool merged) noexcept {
  if(!g_recorder.active()||g_recorder.currentRenderPass==UINT32_MAX)return;
  auto& list=g_recorder.ui[g_recorder.currentRenderPass];
  if(merged&&!list.empty()){list.back().element.box=gx::ui_layout::combine(list.back().element.box,element.box);list.back().lastInspect=inspectIndex;return;}
  list.push_back({element,uniform,projectionOffset,static_cast<uint32_t>(g_recorder.passes()[g_recorder.currentRenderPass].commands.size()-1),inspectIndex,inspectIndex,factor,windowWidth,g_recorder.cachedScissor});
}

#ifdef AURORA_ENABLE_RMLUI
template <>
void push_draw_command(rmlui::DrawData data) {
  push_draw_command(make_draw_command<rmlui::render>(data));
}
#endif

template <>
PipelineRef pipeline_ref(const gx::PipelineConfig& config) {
  return find_pipeline(config, get_render_target_layout());
}

#ifdef AURORA_ENABLE_RMLUI
template <>
PipelineRef pipeline_ref(const rmlui::PipelineConfig& config) {
  return find_pipeline(config);
}
#endif

void finish() {
  ZoneScoped;
  if (!g_recorder.active()) {
    return;
  }
  AURORA_ASSERT(!g_recorder.inOffscreen, "finish called while offscreen rendering is active");
  if (g_recorder.currentRenderPass != UINT32_MAX) {
    auto& frame = current_frame_packet();
    frame.uniforms.append_zeroes(gx::MaxUniformSize);
    auto& pass = frame.renderPasses[g_recorder.currentRenderPass];
    pass.captureDepthSnapshot = true;
    enqueue_pass(frame, g_recorder.currentRenderPass);
    g_recorder.currentRenderPass = UINT32_MAX;
  }
}

Range push_verts(const uint8_t* data, size_t length, size_t alignment) {
  ZoneScoped;
  if (!check_recording("push_verts")) {
    return {};
  }
  return push(current_frame_packet().verts, data, length, alignment);
}

Range push_indices(const uint8_t* data, size_t length, size_t alignment) {
  ZoneScoped;
  if (!check_recording("push_indices")) {
    return {};
  }
  return push(current_frame_packet().indices, data, length, alignment);
}

Range push_uniform_patched(Range src, uint32_t offset, const uint8_t* data, uint32_t length) {
  if (!g_recorder.active() || src.size == 0 || offset + length > src.size) return {};
  auto& uniforms = current_frame_packet().uniforms;
  if (size_t(src.offset) + src.size > uniforms.size()) return {};
  static std::vector<uint8_t> bytes;
  bytes.assign(uniforms.data() + src.offset, uniforms.data() + src.offset + src.size);
  std::memcpy(bytes.data() + offset, data, length);
  return push_uniform(bytes.data(), bytes.size());
}

// 2026-11-26 (city inner view: every contact-shadow caster draw copied its draw's uniform out of the mapped frame
// buffer - slow, write-combined memory - megabytes a frame): from the CPU copy, patched on the way in.
Range push_uniform_patched_from(const uint8_t* srcBytes, uint32_t srcSize, uint32_t offset, const uint8_t* data, uint32_t length) {
  if (!g_recorder.active() || !srcBytes || srcSize == 0 || offset + length > srcSize) return {};
  const Range range = push_uniform(srcBytes, srcSize);
  if (range.size) std::memcpy(current_frame_packet().uniforms.data() + range.offset + offset, data, length);
  return range;
}

Range push_uniform(const uint8_t* data, size_t length) {
  ZoneScoped;
  if (!check_recording("push_uniform")) {
    return {};
  }
  return push(current_frame_packet().uniforms, data, length, resources().limits.minUniformBufferOffsetAlignment);
}

Range push_storage(const uint8_t* data, size_t length) {
  ZoneScoped;
  if (!check_recording("push_storage")) {
    return {};
  }
  return push(current_frame_packet().storage, data, length, resources().limits.minStorageBufferOffsetAlignment);
}

Range push_texture_data(const uint8_t* data, u32 bytesPerRow, u32 rowsPerImage) {
  // For CopyBufferToTexture, we need an alignment of 256 per row (see Dawn kTextureBytesPerRowAlignment)
  const auto copyBytesPerRow = AURORA_ALIGN(bytesPerRow, 256);
  const auto range = map(current_frame_packet().textureUpload, copyBytesPerRow * rowsPerImage, 0);
  u8* dst = current_frame_packet().textureUpload.data() + range.offset;
  for (u32 i = 0; i < rowsPerImage; ++i) {
    memcpy(dst, data, bytesPerRow);
    data += bytesPerRow;
    dst += copyBytesPerRow;
  }
  return range;
}

uint32_t align_uniform(uint32_t value) {
  return AURORA_ALIGN(value, detail::resources().limits.minUniformBufferOffsetAlignment);
}

void insert_debug_marker(std::string label) {
#if defined(AURORA_GFX_DEBUG_GROUPS)
  auto& markers = current_frame_packet().debugMarkers;
  const auto idx = markers.size();
  markers.emplace_back(std::move(label));
  push_command(CommandType::DebugMarker, {.debugMarkerIndex = idx});
#endif
}

void push_debug_group(std::string label) {
#if defined(AURORA_GFX_DEBUG_GROUPS)
  g_recorder.debugGroupStack.push_back(std::move(label));
#endif
}
} // namespace aurora::gfx

void push_debug_group(const char* label) {
#ifdef AURORA_GFX_DEBUG_GROUPS
  aurora::gfx::g_recorder.debugGroupStack.emplace_back(label);
#endif
}
void pop_debug_group() {
#ifdef AURORA_GFX_DEBUG_GROUPS
  if (aurora::gfx::g_recorder.debugGroupStack.empty()) {
    aurora::gfx::Log.error("Debug group stack underflowed!");
    return;
  }

  aurora::gfx::g_recorder.debugGroupStack.pop_back();
#endif
}

extern "C" int aurora_pso_get_ui_isolation(void){return aurora::gfx::g_uiIsolation.load();}
extern "C" void aurora_pso_set_ui_isolation(int mode){aurora::gfx::g_uiIsolation.store(mode<0?0:mode>2?2:mode);}
