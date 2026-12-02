#include <gtest/gtest.h>

#include <aurora/gfx.hpp>

#include "gfx/clear.hpp"
#include "gfx/frame_packet.hpp"
#include "gx/pso_shadow_quality.hpp"

TEST(ShadowQuality, DefaultAndInvalidValuesPreserveBaseline) {
  using namespace aurora::gx::pso_shadow;
  for (int q : {-9, 0, 4, 100}) {
    const auto s = choose_size(341, 256, q, 16384);
    EXPECT_EQ(s.width, 341u); EXPECT_EQ(s.height, 256u); EXPECT_EQ(s.quality, 0);
  }
}
TEST(ShadowQuality, DoublesEachAxisAtEveryLevel) {
  using namespace aurora::gx::pso_shadow;
  for (int q = 1; q <= 2; ++q) {
    const auto s = choose_size(256, 256, q, 16384);
    EXPECT_EQ(s.width, 256u << q); EXPECT_EQ(s.height, 256u << q); EXPECT_EQ(s.quality, q);
  }
}
TEST(ShadowQuality, MultipliesExistingPhysicalResolutionOnlyOnce) {
  const auto s = aurora::gx::pso_shadow::choose_size(683, 512, 2, 16384);
  EXPECT_EQ(s.width, 2732u); EXPECT_EQ(s.height, 2048u); EXPECT_EQ(s.quality, 2);
}
TEST(ShadowQuality, RetiredVeryHighMigratesToHigh) {
  const auto s = aurora::gx::pso_shadow::choose_size(256, 256, 3, 16384);
  EXPECT_EQ(s.width, 1024u); EXPECT_EQ(s.height, 1024u); EXPECT_EQ(s.quality, 2);
}
TEST(ShadowQuality, FallsBackByWholeLevelsForDeviceAndMemoryLimits) {
  using namespace aurora::gx::pso_shadow;
  const auto device = choose_size(256, 256, 3, 1024);
  EXPECT_EQ(device.width, 1024u); EXPECT_EQ(device.quality, 2);
  const auto memory = choose_size(256, 256, 3, 16384, 512ull * 512 * 16);
  EXPECT_EQ(memory.width, 512u); EXPECT_EQ(memory.quality, 1);
  EXPECT_EQ(choose_size(256, 256, 3, 128).quality, 0);
}
TEST(ShadowQuality, OverflowAndZeroDimensionsCannotAllocateEnhancedTargets) {
  using namespace aurora::gx::pso_shadow;
  EXPECT_EQ(choose_size(0xffffffffu, 0xffffffffu, 3, 16384).quality, 0);
  EXPECT_EQ(choose_size(0, 256, 3, 16384).quality, 0);
}

namespace aurora::gfx {
namespace {

RenderTargetLayout base_layout() {
  RenderTargetLayout layout{
      .colorAttachmentCount = 1,
      .colorAttachments = {{{
          .semantic = ColorAttachmentSemantic::SceneColor,
          .format = wgpu::TextureFormat::RGBA8Unorm,
          .width = 128,
          .height = 128,
      }}},
      .depthStencilFormat = wgpu::TextureFormat::Depth24Plus,
      .sampleCount = 4,
  };
  detail::finalize_render_target_layout(layout);
  return layout;
}

TEST(RenderTargetLayoutTest, KeyChangesWithPipelineCompatibility) {
  const auto base = base_layout();

  auto colorFormat = base;
  colorFormat.colorAttachments[SceneColorAttachmentIndex].format = wgpu::TextureFormat::BGRA8Unorm;
  detail::finalize_render_target_layout(colorFormat);
  EXPECT_NE(colorFormat.key, base.key);

  auto colorCount = base;
  colorCount.colorAttachmentCount = 2;
  colorCount.colorAttachments[1] = {ColorAttachmentSemantic::Normal, wgpu::TextureFormat::RGBA16Float};
  detail::finalize_render_target_layout(colorCount);
  EXPECT_NE(colorCount.key, base.key);

  auto depthFormat = base;
  depthFormat.depthStencilFormat = wgpu::TextureFormat::Depth32Float;
  detail::finalize_render_target_layout(depthFormat);
  EXPECT_NE(depthFormat.key, base.key);

  auto sampleCount = base;
  sampleCount.sampleCount = 1;
  detail::finalize_render_target_layout(sampleCount);
  EXPECT_NE(sampleCount.key, base.key);
}

TEST(RenderTargetLayoutTest, RenderPassDerivesLayoutFromAttachmentState) {
  detail::RenderPass pass{
      .colorAttachmentCount = 2,
      .depthStencilFormat = wgpu::TextureFormat::Depth24Plus,
      .msaaSamples = 4,
  };
  pass.colorAttachments[SceneColorAttachmentIndex].semantic = ColorAttachmentSemantic::SceneColor;
  pass.colorAttachments[SceneColorAttachmentIndex].format = wgpu::TextureFormat::RGBA8Unorm;
  pass.colorAttachments[1].semantic = ColorAttachmentSemantic::Normal;
  pass.colorAttachments[1].format = wgpu::TextureFormat::RGBA16Float;

  const auto initial = pass.target_layout();
  EXPECT_EQ(initial.colorAttachmentCount, 2u);
  EXPECT_EQ(initial.colorAttachments[SceneColorAttachmentIndex].semantic, ColorAttachmentSemantic::SceneColor);
  EXPECT_EQ(initial.colorAttachments[1].format, wgpu::TextureFormat::RGBA16Float);
  EXPECT_EQ(initial.depthStencilFormat, wgpu::TextureFormat::Depth24Plus);
  EXPECT_EQ(initial.sampleCount, 4u);

  pass.colorAttachments[1].format = wgpu::TextureFormat::RG16Float;
  EXPECT_NE(pass.target_layout().key, initial.key);
}

} // namespace
} // namespace aurora::gfx
