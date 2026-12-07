#include <gtest/gtest.h>

#include "gfx/frame_packet.hpp"
#include "gfx/recording.hpp"
#include "gfx/resources.hpp"
#include "gfx/texture.hpp"
#include "webgpu/gpu.hpp"
#include "gx/pipeline.hpp"
#include "gx/pso_interp.hpp"
#include "gx/pso_shadow_capture.hpp"
#include "gx/pso_measure_cache.hpp"
#include "gx/pso_ui_interp.hpp"
#include "gx/shader_info.hpp"
#include "gfx/pso_snapshot.hpp"
#include "gfx/pso_latency.hpp"
#include "gfx/pso_post_aa.hpp"

#include <algorithm>
#include <memory>

namespace aurora::gfx {
namespace {

constexpr auto ColorFormat = wgpu::TextureFormat::RGBA8Unorm;
constexpr auto DepthFormat = wgpu::TextureFormat::Depth24Plus;

class GfxRecordingTest : public ::testing::Test {
protected:
  void SetUp() override {
    // These tests run without a WebGPU device; its uninitialized limit is
    // WGPU_LIMIT_U32_UNDEFINED, not a usable uniform-buffer alignment.
    detail::resources().limits.minUniformBufferOffsetAlignment = 256;
    webgpu::g_graphicsConfig.surfaceConfiguration.format = ColorFormat;
    webgpu::g_graphicsConfig.depthFormat = DepthFormat;
    webgpu::g_graphicsConfig.msaaSamples = 1;
    webgpu::g_frameBuffer.size = {640, 480, 1};
    webgpu::g_frameBuffer.format = ColorFormat;
    webgpu::g_depthBuffer.size = {640, 480, 1};
    webgpu::g_depthBuffer.format = DepthFormat;
    detail::testing::suppress_render_worker(true);
    detail::begin_recording(frame, 0);
  }

  void TearDown() override {
    if (recordingActive) {
      if (is_offscreen()) {
        end_offscreen();
      }
      finish();
      detail::end_recording();
    }
    detail::shutdown_recording();
  }

  void seed(uint32_t width, uint32_t height) {
    detail::testing::seed_offscreen_cache(width, height, ColorFormat, DepthFormat);
  }

  void copy_current_offscreen() {
    const auto& pass = frame.renderPasses.back();
    const auto& size = pass.colorAttachments[SceneColorAttachmentIndex].size;
    auto target = std::make_shared<TextureRef>(wgpu::Texture{}, wgpu::TextureView{}, wgpu::TextureView{}, size,
                                               ColorFormat, 1, GX_TF_RGBA8);
    resolve_pass_into(std::move(target), {0, 0, static_cast<int32_t>(size.width), static_cast<int32_t>(size.height)},
                      false, false, false, {}, 1.f);
  }

  size_t count_efb_passes() const {
    return static_cast<size_t>(
        std::ranges::count_if(frame.renderPasses, [](const auto& pass) { return pass.label.starts_with("EFB"); }));
  }

  detail::FramePacket frame;
  bool recordingActive = true;
};

TEST_F(GfxRecordingTest, PostProcessingStartsAtScreenUiAfterFlatWorldSprites) {
  pso_post_aa::frame_begin();
  for (unsigned i = 0; i < 2000; ++i) pso_post_aa::note_draw(false, false);
  pso_post_aa::note_draw(true, false); // Flat particle inside the world, before more geometry.
  EXPECT_TRUE(frame.encoderTasks.empty());
  for (unsigned i = 0; i < 2000; ++i) pso_post_aa::note_draw(false, false);
  pso_post_aa::note_draw(true, true); // First confirmed overlay, before its vertices are recorded.
  ASSERT_EQ(frame.encoderTasks.size(), 1u);
  EXPECT_EQ(frame.ops.back().type, detail::FrameOpType::EncoderTask);
  pso_post_aa::note_draw(true, true);
  EXPECT_EQ(frame.encoderTasks.size(), 1u);
}

TEST_F(GfxRecordingTest, PostProcessingUiBoundarySurvivesChangingVisibility) {
  for (unsigned sceneDraws : {6000u, 4000u, 7000u, 3500u}) {
    pso_post_aa::frame_begin();
    const auto before = frame.encoderTasks.size();
    for (unsigned i = 0; i < sceneDraws; ++i) pso_post_aa::note_draw(false, false);
    pso_post_aa::note_draw(true, false);
    EXPECT_EQ(frame.encoderTasks.size(), before);
    pso_post_aa::note_draw(true, true);
    EXPECT_EQ(frame.encoderTasks.size(), before + 1);
  }
}

TEST_F(GfxRecordingTest, PostProcessingSkipsSmallMenuModelScenes) {
  pso_post_aa::frame_begin();
  for (unsigned i = 0; i < 400; ++i) pso_post_aa::note_draw(false, false);
  pso_post_aa::note_draw(true, true);
  EXPECT_TRUE(frame.encoderTasks.empty());
}

TEST_F(GfxRecordingTest, CreateRestoreReturnsToEfb) {
  seed(320, 180);
  begin_offscreen(320, 180);
  ASSERT_TRUE(is_offscreen());

  end_offscreen();

  EXPECT_FALSE(is_offscreen());
  ASSERT_EQ(frame.renderPasses.size(), 2u);
  EXPECT_TRUE(frame.renderPasses[0].sealed);
  EXPECT_TRUE(frame.renderPasses[0].discardable);
  EXPECT_EQ(count_efb_passes(), 1u);
}

TEST_F(GfxRecordingTest, EfbPassUsesDiscoveredSceneLayout) {
  ASSERT_FALSE(frame.renderPasses.empty());
  const auto discovered = scene_render_target_layout();
  const auto targetLayout = frame.renderPasses.front().target_layout();

  EXPECT_EQ(targetLayout.key, discovered.key);
  EXPECT_EQ(targetLayout.colorAttachmentCount, discovered.colorAttachmentCount);
  EXPECT_EQ(targetLayout.colorAttachments[SceneColorAttachmentIndex].semantic, ColorAttachmentSemantic::SceneColor);
}

TEST_F(GfxRecordingTest, CopiedOffscreenPassIsRetainedOnRestore) {
  seed(320, 180);
  begin_offscreen(320, 180);
  copy_current_offscreen();

  end_offscreen();

  ASSERT_EQ(frame.renderPasses.size(), 3u);
  EXPECT_TRUE(frame.renderPasses[0].sealed);
  EXPECT_FALSE(frame.renderPasses[0].discardable);
  EXPECT_TRUE(frame.renderPasses[0].has_consumer());
  EXPECT_TRUE(frame.renderPasses[1].sealed);
  EXPECT_TRUE(frame.renderPasses[1].discardable);
}

TEST_F(GfxRecordingTest, ReplacementRetainsCopiedPassesAndDiscardsContinuations) {
  seed(320, 180);
  seed(160, 90);
  begin_offscreen(320, 180);
  copy_current_offscreen();
  begin_offscreen(160, 90);
  copy_current_offscreen();

  end_offscreen();

  ASSERT_EQ(frame.renderPasses.size(), 5u);
  EXPECT_TRUE(frame.renderPasses[0].has_consumer());
  EXPECT_FALSE(frame.renderPasses[0].discardable);
  EXPECT_TRUE(frame.renderPasses[1].discardable);
  EXPECT_TRUE(frame.renderPasses[2].has_consumer());
  EXPECT_FALSE(frame.renderPasses[2].discardable);
  EXPECT_TRUE(frame.renderPasses[3].discardable);
  EXPECT_EQ(count_efb_passes(), 1u);
}

TEST_F(GfxRecordingTest, RepeatedUncopiedCreatesDiscardEarlierPasses) {
  seed(320, 180);
  seed(160, 90);
  begin_offscreen(320, 180);
  begin_offscreen(160, 90);
  end_offscreen();

  ASSERT_EQ(frame.renderPasses.size(), 3u);
  EXPECT_TRUE(frame.renderPasses[0].sealed);
  EXPECT_TRUE(frame.renderPasses[0].discardable);
  EXPECT_TRUE(frame.renderPasses[1].sealed);
  EXPECT_TRUE(frame.renderPasses[1].discardable);
  EXPECT_EQ(count_efb_passes(), 1u);
}

TEST_F(GfxRecordingTest, PublicCreatePassRejectsExistingOffscreenPass) {
  seed(320, 180);
  seed(160, 90);
  ASSERT_TRUE(create_pass(320, 180));

  EXPECT_FALSE(create_pass(160, 90));

  ResolvedTargets ignored;
  EXPECT_TRUE(resolve_pass({.color = false, .depth = false}, ignored));
}

TEST_F(GfxRecordingTest, FinalizedPassesAreSealedOrDeliberatelyDiscarded) {
  seed(320, 180);
  seed(160, 90);
  begin_offscreen(320, 180);
  copy_current_offscreen();
  begin_offscreen(160, 90);
  end_offscreen();
  finish();

  ASSERT_FALSE(frame.renderPasses.empty());
  for (const auto& pass : frame.renderPasses) {
    EXPECT_TRUE(pass.sealed);
    if (!pass.has_consumer() && pass.label.starts_with("Offscreen")) {
      EXPECT_TRUE(pass.discardable);
    }
  }
  detail::end_recording();
  recordingActive = false;
}

TEST_F(GfxRecordingTest, PsoUiClonesSharedWorldUniformBeforeAnchoring) {
  float uniform[20]{};uniform[4]=0.75f;uniform[9]=uniform[14]=uniform[19]=1;
  const auto original=push_uniform(uniform);
  ASSERT_EQ(original.size,sizeof(uniform));
  gx::DrawData world{};world.uniformRange=original;world.instanceCount=1;push_draw_command(world);
  set_scissor({100,0,200,480});
  gx::DrawData ui=world;push_draw_command(ui);
  pso_ui_note({{10,10,100,40},1,1,0},original,16,0.75f,1280,~0u,false);
  finish();
  const auto& commands=frame.renderPasses[0].commands;
  std::vector<gx::DrawData> draws;
  for(const auto& command:commands)if(command.type==detail::CommandType::Draw){gx::DrawData draw;std::memcpy(&draw,command.data.draw.payload.data(),sizeof(draw));draws.push_back(draw);}
  ASSERT_EQ(draws.size(),2u);EXPECT_EQ(draws[0].uniformRange.offset,original.offset);
  EXPECT_NE(draws[1].uniformRange.offset,original.offset);
  float worldX,uiShift;std::memcpy(&worldX,frame.uniforms.data()+original.offset+16,4);
  std::memcpy(&uiShift,frame.uniforms.data()+draws[1].uniformRange.offset+28,4);
  EXPECT_FLOAT_EQ(worldX,0.75f);EXPECT_FLOAT_EQ(uiShift,-0.25f);
  // A left shift of160px clips the negative portion instead of unsigned-wrapping it.
  bool clipped=false;for(const auto& command:commands)if(command.type==detail::CommandType::SetScissor&&command.data.setScissor.x==0&&command.data.setScissor.width==140)clipped=true;
  EXPECT_TRUE(clipped);detail::end_recording();recordingActive=false;
}

TEST_F(GfxRecordingTest, PsoUiLineUniformKeepsLineParametersAndFollowsPanel) {
  // Lines have an extra16-byte parameter block before their projection.
  float lineUniform[24]{};lineUniform[4]=123.f;lineUniform[8]=0.75f;
  lineUniform[13]=lineUniform[18]=lineUniform[23]=1;
  const auto original=push_uniform(lineUniform);gx::DrawData line{};line.uniformRange=original;
  push_draw_command(line);pso_ui_note({{111,285,234,307},1,0,0},original,32,0.75f,1280,~0u,false);
  float panelUniform[20]{};panelUniform[4]=0.75f;panelUniform[9]=panelUniform[14]=panelUniform[19]=1;
  const auto panelRange=push_uniform(panelUniform);gx::DrawData panel{};panel.uniformRange=panelRange;
  push_draw_command(panel);pso_ui_note({{19,260,326,448},1,1,0},panelRange,16,0.75f,1280,~0u,false);
  finish();
  std::vector<gx::DrawData> draws;
  for(const auto& command:frame.renderPasses[0].commands)if(command.type==detail::CommandType::Draw){gx::DrawData draw;std::memcpy(&draw,command.data.draw.payload.data(),sizeof(draw));draws.push_back(draw);}
  ASSERT_EQ(draws.size(),2u);
  float parameters,shift;
  std::memcpy(&parameters,frame.uniforms.data()+draws[0].uniformRange.offset+16,4);
  std::memcpy(&shift,frame.uniforms.data()+draws[0].uniformRange.offset+44,4);
  EXPECT_FLOAT_EQ(parameters,123.f);EXPECT_FLOAT_EQ(shift,-0.25f);
  std::memcpy(&shift,frame.uniforms.data()+draws[1].uniformRange.offset+28,4);
  EXPECT_FLOAT_EQ(shift,-0.25f);
  detail::end_recording();recordingActive=false;
}

TEST_F(GfxRecordingTest, PsoKeyboardVirtualContainerDoesNotAddGpuDraws) {
  float uniform[20]{};uniform[4]=0.75f;uniform[9]=uniform[14]=uniform[19]=1;
  const auto original=push_uniform(uniform);gx::DrawData draw{};draw.uniformRange=original;
  auto emit=[&](gx::ui_layout::Element element){push_draw_command(draw);pso_ui_note(element,original,16,0.75f,1280,~0u,false);};
  emit({{17,310,324,446},1,0,0});
  for(int r=0;r<6;r++)for(int c=0;c<14;c++)emit({{float(60+c*19),float(312+r*19),float(72+c*19),float(330+r*19)},1,9,-.1f});
  emit({{419,369,487,387},1,9,-.2f});emit({{469,389,515,407},1,9,-.2f});
  emit({{515,389,520,407},1,0,-.3f});
  finish();std::vector<gx::DrawData> draws;
  for(const auto& command:frame.renderPasses[0].commands)if(command.type==detail::CommandType::Draw){gx::DrawData value;std::memcpy(&value,command.data.draw.payload.data(),sizeof(value));draws.push_back(value);}
  ASSERT_EQ(draws.size(),88u); // outline +84 keys +2 text runs +caret; no container quad
  EXPECT_NE(draws[0].uniformRange.offset,original.offset); // keyboard still Left
  for(size_t i=85;i<draws.size();i++)EXPECT_EQ(draws[i].uniformRange.offset,original.offset); // input Center
  detail::end_recording();recordingActive=false;
}

TEST_F(GfxRecordingTest, PsoUiOpacityUniformDoesNotModifyNativeStateOrFollowingDraw) {
  const auto saved=gx::g_gxState;
  gx::ShaderInfo info{};info.sampledColorChannels.set(0);
  for(unsigned channel:{0u,2u}){
    gx::g_gxState.colorChannelConfig[channel].lightingEnabled=false;
    gx::g_gxState.colorChannelConfig[channel].matSrc=GX_SRC_REG;
    gx::g_gxState.colorChannelState[channel].matColor={.125f,.375f,.625f,.875f};
  }
  auto occurrences=[&](gfx::Range range,float alpha){
    const std::array<float,4> color{.125f,.375f,.625f,alpha};unsigned n=0;
    for(size_t at=range.offset;at+sizeof(color)<=range.offset+range.size;at+=4)
      n+=std::memcmp(frame.uniforms.data()+at,color.data(),sizeof(color))==0;
    return n;
  };
  gx::pso_ui_interp::opacity=.5f;gx::pso_ui_interp::opacityValid=true;
  const auto blended=gx::build_uniform(info);EXPECT_EQ(occurrences(blended,.5f),2u);
  EXPECT_FLOAT_EQ(gx::g_gxState.colorChannelState[0].matColor.w(),.875f);
  EXPECT_FLOAT_EQ(gx::g_gxState.colorChannelState[2].matColor.w(),.875f);
  gx::pso_ui_interp::reset_draw();
  const auto exact=gx::build_uniform(info);EXPECT_EQ(occurrences(exact,.875f),2u);
  EXPECT_EQ(occurrences(exact,.5f),0u);EXPECT_EQ(occurrences(blended,.5f),2u);
  gx::g_gxState=saved;
}

TEST_F(GfxRecordingTest, PsoUniformBlendsOnlyShaderReadableMatrixSlots) {
  using namespace gx;
  using namespace gx::pso_interp;
  const auto saved = g_gxState;
  const auto oldCam = g_cam;
  auto* oldMatch = g_match;
  const bool oldBlend=g_blend, oldKey=g_keyValid, oldCamValid=g_camValid, oldUi=g_screenUi;
  g_blend=g_keyValid=g_camValid=true; g_screenUi=false; g_match=nullptr;
  g_gxState.projType=GX_PERSPECTIVE;
  g_gxState.depthCompare=true; g_gxState.depthFunc=GX_LEQUAL;
  g_gxState.logicalViewport.width=640; g_gxState.logicalViewport.height=480;
  g_gxState.currentPnMtx=7; // Already divided by three; must not become slot two.
  Mat3x4<float> id{};float* values=reinterpret_cast<float*>(&id);
  values[0]=values[5]=values[10]=1;
  g_cam=id;auto* camera=reinterpret_cast<float*>(&g_cam);
  camera[0]=camera[5]=0;camera[1]=-1;camera[4]=1;camera[3]=12;
  for(auto& m:g_gxState.pnMtx){m.pos=id;m.nrm=id;}
  ShaderInfo info{};
  auto check=[&](std::bitset<MaxPnMtx> expected){
    EXPECT_EQ(interpolated_pn_slots(info),expected);
    const auto range=build_uniform(info);
    for(unsigned i=0;i<MaxPnMtx;++i){
      Mat3x4<float> position;
      std::memcpy(&position,frame.uniforms.data()+range.offset+80+i*sizeof(position),sizeof(position));
      auto want=expected.test(i)?g_cam:id;
      EXPECT_EQ(0,std::memcmp(&position,&want,sizeof(want)))<<"slot "<<i;
      Mat3x4<float> normal;
      std::memcpy(&normal,frame.uniforms.data()+range.offset+80+(MaxPnMtx+MaxTexMtx+i)*sizeof(normal),sizeof(normal));
      auto wantNormal=expected.test(i)?rotation_only(g_cam):id;
      EXPECT_EQ(0,std::memcmp(&normal,&wantNormal,sizeof(wantNormal)))<<"normal slot "<<i;
      EXPECT_EQ(0,std::memcmp(&g_gxState.pnMtx[i].pos,&id,sizeof(id)));
    }
  };
  std::bitset<MaxPnMtx> single;single.set(7);check(single);
  info.sampledTexCoords.set(0);g_gxState.tcgs[0].type=GX_TG_MTX2x4;
  g_gxState.tcgs[0].mtx=static_cast<GXTexMtx>(GX_PNMTX3);
  auto texgen=single;texgen.set(3);check(texgen); // Texgen may read a PN uniform too.
  g_gxState.tcgs[0].mtx=GX_TEXMTX0;check(single);
  g_gxState.tcgs[0].mtx=GX_IDENTITY;check(single);
  std::bitset<MaxPnMtx> all;all.set();
  info.indexAttr.set(GX_VA_TEX0MTXIDX);check(all);
  info.indexAttr.reset();info.indexAttr.set(GX_VA_PNMTXIDX);check(all);
  g_gxState=saved;g_cam=oldCam;g_match=oldMatch;
  g_blend=oldBlend;g_keyValid=oldKey;g_camValid=oldCamValid;g_screenUi=oldUi;
}

TEST_F(GfxRecordingTest, PsoWordSelectCentersAllColumnsWithoutAddingDraws) {
  float uniform[20]{};uniform[4]=0.75f;uniform[9]=uniform[14]=uniform[19]=1;
  const auto original=push_uniform(uniform);gx::DrawData draw{};draw.uniformRange=original;
  auto emit=[&](gx::ui_layout::Element element){push_draw_command(draw);pso_ui_note(element,original,16,0.75f,1280,~0u,false);};
  emit({{26,36,257,89},1,7,0}); // lobby HUD retains Left
  for(int r=0;r<3;r++)emit({{290.f,310.f+r*20,354.f,330.f+r*20},1,6,0});
  emit({{32,310,50,430},1,6,0});emit({{34,312,48,326},1,8,-.1f});
  for(int r=0;r<6;r++)emit({{50.f,310.f+r*20,290.f,330.f+r*20},1,6,0});
  for(int r=0;r<6;r++)emit({{370.f,310.f+r*20,610.f,330.f+r*20},1,6,0});
  emit({{54,311,100,329},1,9,-.1f});emit({{374,311,450,329},1,9,-.1f});
  emit({{54,329,174,330},1,0,-.2f});
  finish();std::vector<gx::DrawData> draws;
  for(const auto& command:frame.renderPasses[0].commands)if(command.type==detail::CommandType::Draw){gx::DrawData value;std::memcpy(&value,command.data.draw.payload.data(),sizeof(value));draws.push_back(value);}
  ASSERT_EQ(draws.size(),21u);EXPECT_NE(draws[0].uniformRange.offset,original.offset);
  for(size_t i=1;i<draws.size();i++)EXPECT_EQ(draws[i].uniformRange.offset,original.offset);
  detail::end_recording();recordingActive=false;
}

TEST_F(GfxRecordingTest, PsoUiResolvesChildUsingLaterContainerInSamePass) {
  float uniform[20]{};uniform[4]=0.75f;uniform[9]=uniform[14]=uniform[19]=1;
  const auto original=push_uniform(uniform);gx::DrawData ui{};ui.uniformRange=original;
  // Front text is submitted before a behind container: depth, not submission
  // order, makes it a child. Their combined anchor must remain Center.
  push_draw_command(ui);pso_ui_note({{110,20,130,30},1,2,-0.1f},original,16,0.75f,1280,~0u,false);
  push_draw_command(ui);pso_ui_note({{100,10,400,150},1,1,0},original,16,0.75f,1280,~0u,false);
  finish();
  for(const auto& command:frame.renderPasses[0].commands)if(command.type==detail::CommandType::Draw){gx::DrawData draw;std::memcpy(&draw,command.data.draw.payload.data(),sizeof(draw));EXPECT_EQ(draw.uniformRange.offset,original.offset);}
  detail::end_recording();recordingActive=false;
}

TEST_F(GfxRecordingTest, PsoUiKeepsCenterWhenMappedUniformSpaceIsFull) {
  float uniform[20]{};
  std::vector<uint8_t> mapped(sizeof(uniform)+gx::MaxUniformSize);
  frame.uniforms=ByteBuffer(mapped.data(),mapped.size());
  const auto original=push_uniform(uniform);
  gx::DrawData ui{};ui.uniformRange=original;push_draw_command(ui);
  pso_ui_note({{10,10,100,40},1,1,0},original,16,0.75f,1280,~0u,false);
  finish();
  EXPECT_EQ(frame.uniforms.size(),mapped.size());
  for(const auto& command:frame.renderPasses[0].commands)if(command.type==detail::CommandType::Draw){
    gx::DrawData draw;std::memcpy(&draw,command.data.draw.payload.data(),sizeof(draw));
    EXPECT_EQ(draw.uniformRange,original);
  }
  detail::end_recording();recordingActive=false;
}

TEST_F(GfxRecordingTest, PsoUiUntexturedPanelJoinsHalfOverlappingText) {
  float uniform[20]{};uniform[4]=0.75f;uniform[9]=uniform[14]=uniform[19]=1;
  const auto original=push_uniform(uniform);gx::DrawData ui{};ui.uniformRange=original;
  push_draw_command(ui);pso_ui_note({{17,260,229,440},1,0,0},original,16,0.75f,1280,~0u,false);
  // Ten of the text's twenty pixels overlap the panel. Its own center would
  // receive Center, but the enlarged group must use the panel's Left anchor.
  push_draw_command(ui);pso_ui_note({{219,275,239,295},1,2,-0.1f},original,16,0.75f,1280,~0u,false);
  finish();
  unsigned count=0;
  for(const auto& command:frame.renderPasses[0].commands)if(command.type==detail::CommandType::Draw){
    gx::DrawData draw;std::memcpy(&draw,command.data.draw.payload.data(),sizeof(draw));
    EXPECT_NE(draw.uniformRange.offset,original.offset);
    float shift;std::memcpy(&shift,frame.uniforms.data()+draw.uniformRange.offset+28,4);
    EXPECT_FLOAT_EQ(shift,-0.25f);count++;
  }
  EXPECT_EQ(count,2u);detail::end_recording();recordingActive=false;
}

} // namespace
} // namespace aurora::gfx

// Interpolation must not classify GX_ALWAYS UI as world geometry. In particular,
// adding/removing an identical menu quad must never borrow another quad's pose.
namespace aurora::gx::pso_interp {
namespace {
class PsoInterpolationTest : public ::testing::Test {
  GXState saved;
protected:
  void SetUp() override {
    saved = g_gxState;
    g_worldPoses.clear();
    g_prev.clear(); g_cur.clear(); g_seen.clear(); g_dBins.clear();
    g_priorValid = false; g_priorCount = 0; g_priorAge = 0; g_groups.clear();
    g_blend = g_record = true; g_alpha = .5f; g_camValid = true;
    g_screenUi = g_keyValid = false; g_match = nullptr;
    g_gxState.projType = GX_PERSPECTIVE;
    g_gxState.depthCompare = true; g_gxState.depthFunc = GX_LEQUAL;
    g_gxState.logicalViewport.width = 640; g_gxState.logicalViewport.height = 480;
    g_gxState.currentPnMtx = 0;
    Mat3x4<float> id{};
    float* v = reinterpret_cast<float*>(&id); v[0] = v[5] = v[10] = 1;
    for (auto& m : g_gxState.pnMtx) { m.pos = id; m.nrm = id; }
    g_cam = id; reinterpret_cast<float*>(&g_cam)[3] = 12;
  }
  void TearDown() override {
    g_gxState = saved; g_prev.clear(); g_cur.clear(); g_seen.clear(); g_dBins.clear();
    g_priorValid = false; g_priorCount = 0; g_priorAge = 0; g_groups.clear();
    g_blend = g_record = g_camValid = g_keyValid = g_screenUi = false; g_match = nullptr;
  }
  void key(bool ui=false) { key_draw(0, 0, 1, GX_QUADS, 4, 0, ui); }
  void exact() {
    EXPECT_EQ(0, std::memcmp(&g_gxState.pnMtx[0].pos, &matrixResult(), sizeof(Mat3x4<float>)));
  }
  const Mat3x4<float>& matrixResult() { result = matrix(0,true); return result; }
  Mat3x4<float> result;
};
TEST_F(PsoInterpolationTest, AlwaysDepthMenuDoesNotInterpolateOrVoteForCamera) {
  g_gxState.depthFunc = GX_ALWAYS;
  for (int i=0;i<4;i++) { key(); exact(); }
  EXPECT_TRUE(g_cur.empty()); EXPECT_TRUE(g_dBins.empty()); EXPECT_TRUE(g_seen.empty());
}
TEST_F(PsoInterpolationTest, StrictUiAndTexturelessPanelsStayExact) {
  key(true); exact(); EXPECT_FALSE(g_keyValid); EXPECT_TRUE(g_cur.empty());
  g_gxState.depthCompare=false; key(); exact(); EXPECT_TRUE(g_cur.empty());
  g_gxState.projType=GX_ORTHOGRAPHIC; key(); exact(); EXPECT_TRUE(g_cur.empty());
}
TEST_F(PsoInterpolationTest, UiBetweenWorldDrawsDoesNotDisableWorldCamera) {
  key(); EXPECT_TRUE(g_keyValid); EXPECT_FLOAT_EQ(f(matrix(0,true))[3],12);
  key(true); exact(); EXPECT_FALSE(g_keyValid);
  key(); EXPECT_TRUE(g_keyValid); EXPECT_FLOAT_EQ(f(matrix(0,true))[3],12);
}
TEST_F(PsoInterpolationTest, OffscreenShadowPassStaysExact) {
  g_gxState.logicalViewport.width=256; g_gxState.logicalViewport.height=256;
  key(); exact(); EXPECT_TRUE(g_cur.empty());
}
TEST_F(PsoInterpolationTest, NonzeroDecodedMatrixSlotSelectsTheNearestModel) {
  auto& st=g_gxState;st.currentPnMtx=6;g_blend=false;g_record=true;
  g_presentId=10;g_vtxHash=0;g_runBest=0;
  g_baseCur.clear();g_basePrev.clear();g_looseBaseCur.clear();g_looseBasePrev.clear();
  for(float x:{100.f,200.f}){reinterpret_cast<float*>(&st.pnMtx[6].pos)[3]=x;key();}
  g_prev=g_cur;g_basePrev=g_baseCur;g_looseBasePrev=g_looseBaseCur;g_cur.clear();g_seen.clear();
  reinterpret_cast<float*>(&st.pnMtx[6].pos)[3]=201;g_dValid=false;g_camValid=false;g_blend=true;
  key();ASSERT_NE(g_match,nullptr);EXPECT_FLOAT_EQ(f(g_match->mtx[6].pos)[3],200);
  EXPECT_FLOAT_EQ(f(matrix(6,true))[3],200.5f);
}
TEST_F(PsoInterpolationTest, CameraConsensusUsesTheDecodedActiveMatrixSlot) {
  auto& st=g_gxState;st.currentPnMtx=6;g_blend=false;g_record=true;
  g_presentId=10;g_runBest=0;
  g_baseCur.clear();g_basePrev.clear();g_looseBaseCur.clear();g_looseBasePrev.clear();
  reinterpret_cast<float*>(&st.pnMtx[6].pos)[3]=80;
  for(unsigned i=0;i<8;i++){g_vtxHash=i+1;key();}
  g_prev=g_cur;g_basePrev=g_baseCur;g_looseBasePrev=g_looseBaseCur;g_cur.clear();g_seen.clear();
  reinterpret_cast<float*>(&st.pnMtx[6].pos)[3]=78;g_dValid=false;g_camValid=false;g_blend=true;
  // a weak prior (one draw), so this present's measurement may take over (2026-11-17: no takeover without a prior)
  g_prior={};{float* p=reinterpret_cast<float*>(&g_prior);p[0]=p[5]=p[10]=1;}g_priorValid=true;g_priorCount=1;g_priorAge=1;
  for(unsigned i=0;i<8;i++){g_vtxHash=i+1;key();}
  ASSERT_TRUE(g_camValid);EXPECT_FLOAT_EQ(f(g_d)[3],2);EXPECT_FLOAT_EQ(f(matrix(6,true))[3],79);
  g_priorValid=false;g_priorCount=0;
}

// No camera measured yet (the first blending present after a pause): nothing takes over inside the present, and every
// matched draw blends its own two matrices - no draw is left a tick ahead and no early group becomes the camera.
TEST_F(PsoInterpolationTest, WithoutPriorDrawsBlendThemselvesAndNothingTakesOver) {
  auto& st=g_gxState;st.currentPnMtx=0;g_blend=false;g_record=true;
  g_presentId=12;g_runBest=0;g_priorValid=false;g_priorCount=0;g_alpha=.5f;
  g_baseCur.clear();g_basePrev.clear();g_looseBaseCur.clear();g_looseBasePrev.clear();
  float* m=reinterpret_cast<float*>(&st.pnMtx[0].pos);
  for(unsigned i=0;i<12;i++){g_vtxHash=100+i;m[7]=100.f+10*i;key();}     // walls
  for(unsigned i=0;i<20;i++){g_vtxHash=200+i;m[7]=0;m[3]=500.f+10*i;key();}   // platform
  m[3]=0;
  g_prev=g_cur;g_basePrev=g_baseCur;g_looseBasePrev=g_looseBaseCur;g_cur.clear();g_seen.clear();
  g_dValid=false;g_camValid=false;g_blend=true;g_record=false;
  for(unsigned i=0;i<12;i++){g_vtxHash=100+i;m[3]=0;m[7]=94.f+10*i;key();   // the walls moved 6 (drawn first)
    ASSERT_NE(g_match,nullptr);EXPECT_FALSE(g_camValid);EXPECT_FLOAT_EQ(f(matrix(0,true))[7],97.f+10*i);}
  for(unsigned i=0;i<20;i++){g_vtxHash=200+i;m[7]=0;m[3]=500.f+10*i;key();
    ASSERT_NE(g_match,nullptr);EXPECT_FALSE(g_camValid);EXPECT_FLOAT_EQ(f(matrix(0,true))[3],500.f+10*i);}
  EXPECT_EQ(g_runBest,0u);EXPECT_FALSE(g_dBins.empty());   // measured for the next present, not used in this one
  m[3]=m[7]=0;g_prev.clear();g_cur.clear();g_dBins.clear();
}

TEST_F(PsoInterpolationTest, IdleCpuSkinCannotInventCameraMotionBetweenModelPasses) {
  auto& st=g_gxState;st.vtxDesc.fill(GX_NONE);st.vtxDesc[GX_VA_POS]=GX_DIRECT;
  st.vtxFmts[0].attrs[GX_VA_POS].type=GX_F32;
  st.vtxFmts[0].attrs[GX_VA_POS].cnt=GX_POS_XYZ;st.lastVtxFmt=GX_VTXFMT0;
  g_blend=false;g_record=true;g_runBest=0;g_presentId=30;
  g_baseCur.clear();g_basePrev.clear();g_looseBaseCur.clear();g_looseBasePrev.clear();
  // Some idle strips are bit-identical across ticks. Both preview passes use
  // identity PN matrices; neither matrix carries the scene's camera motion.
  for(unsigned i=0;i<16;i++){g_vtxHash=i+1;key();}
  g_prev=g_cur;g_basePrev=g_baseCur;g_looseBasePrev=g_looseBaseCur;
  g_cur.clear();g_seen.clear();g_dValid=g_camValid=false;g_blend=true;
  for(unsigned pass=0;pass<2;pass++)for(unsigned i=0;i<16;i++){
    g_vtxHash=i+1;key();EXPECT_FALSE(g_camValid);
    EXPECT_EQ(matrix(0,true),st.pnMtx[0].pos);
  }
  EXPECT_TRUE(g_dBins.empty());EXPECT_EQ(g_runBest,0u);
}

TEST_F(PsoInterpolationTest, MatchedWorldDepthStaysConsistentBeforeCameraConsensus) {
  g_gxState.vtxDesc.fill(GX_NONE);g_gxState.vtxDesc[GX_VA_POS]=GX_INDEX16;
  auto& cur=g_gxState.pnMtx[0].pos;reinterpret_cast<float*>(&cur)[3]=80;
  Record partner{g_gxState.pnMtx};reinterpret_cast<float*>(&partner.mtx[0].pos)[3]=81;
  g_match=&partner;g_keyValid=true;
  for(float alpha:{0.f,.25f,.5f,.75f}){
    g_alpha=alpha;g_camValid=false;g_dValid=false;const char* how="";
    const auto early=matrix_(0,true,&how);EXPECT_STREQ(how,"world-early-match");
    EXPECT_FLOAT_EQ(f(early)[3],81-alpha);
    auto motion=partner.mtx[0].pos;reinterpret_cast<float*>(&motion)[3]=1;
    set_camera_motion(motion);ASSERT_TRUE(g_camValid);
    EXPECT_EQ(early,matrix(0,true));
  }
}
TEST_F(PsoInterpolationTest, LayeredWorldPassesSharePoseAcrossMatchesAndCameraRefinement) {
  g_gxState.vtxDesc.fill(GX_NONE);g_gxState.vtxDesc[GX_VA_POS]=GX_INDEX16;
  reinterpret_cast<float*>(&g_gxState.pnMtx[0].pos)[3]=80;
  Record partner{g_gxState.pnMtx};reinterpret_cast<float*>(&partner.mtx[0].pos)[3]=84;
  g_match=&partner;g_keyValid=true;
  auto first=matrix(0,true);auto normal=matrix(0,false);
  EXPECT_FLOAT_EQ(f(first)[3],82);
  // The scrolling-texture pass loses its partner while another rigid group
  // refines the global camera. It must retain the first pass's depth and light.
  g_match=nullptr;reinterpret_cast<float*>(&g_cam)[3]=12;
  reinterpret_cast<float*>(&g_cam)[0]=.9f;
  EXPECT_EQ(matrix(0,true),first);EXPECT_EQ(matrix(0,false),normal);
  // Other objects, views, screen UI and the next present remain independent.
  reinterpret_cast<float*>(&g_gxState.pnMtx[0].pos)[3]=90;
  EXPECT_NE(matrix(0,true),first);
  reinterpret_cast<float*>(&g_gxState.pnMtx[0].pos)[3]=80;
  g_screenUi=true;EXPECT_EQ(matrix(0,true),g_gxState.pnMtx[0].pos);g_screenUi=false;
  g_gxState.logicalViewport.left=1;EXPECT_NE(matrix(0,true),first);
  g_gxState.logicalViewport.left=0;++g_presentId;EXPECT_NE(matrix(0,true),first);
}
TEST_F(PsoInterpolationTest, UnmatchedFirstWorldPassRemainsConsistentWhenConsensusAppears) {
  g_keyValid=true;g_camValid=false;
  auto first=matrix(0,true);
  g_camValid=true;EXPECT_EQ(matrix(0,true),first);
}
TEST_F(PsoInterpolationTest, EarlyWorldMatchRejectsCutsMissingPartnersAndUi) {
  g_gxState.vtxDesc.fill(GX_NONE);g_gxState.vtxDesc[GX_VA_POS]=GX_INDEX16;
  auto& cur=g_gxState.pnMtx[0].pos;reinterpret_cast<float*>(&cur)[3]=80;
  Record partner{g_gxState.pnMtx};reinterpret_cast<float*>(&partner.mtx[0].pos)[3]=81;
  g_camValid=false;g_keyValid=true;
  g_match=nullptr;exact();g_match=&partner;
  g_screenUi=true;exact();g_screenUi=false;
  g_gxState.projType=GX_ORTHOGRAPHIC;exact();g_gxState.projType=GX_PERSPECTIVE;
  g_gxState.depthFunc=GX_ALWAYS;exact();g_gxState.depthFunc=GX_LEQUAL;
  g_gxState.depthCompare=false;exact();g_gxState.depthCompare=true;
  g_gxState.logicalViewport.width=256;exact();g_gxState.logicalViewport.width=640;
  reinterpret_cast<float*>(&partner.mtx[0].pos)[3]=100;exact();
  cur={};exact();
}

// Tower of Caelum (play_1108_000128.q4): the platform rides with the camera (D = identity) while the tower walls,
// drawn first, stream past at 6 units per tick. The walls must not become the camera midway through a present, the
// platform must stay exact, and the walls must still find their partners through their own group motion.
class PsoRigidGroupTest : public PsoInterpolationTest {
protected:
  Mat3x4<float> id{};
  void SetUp() override {
    PsoInterpolationTest::SetUp();
    float* v = reinterpret_cast<float*>(&id); v[0] = v[5] = v[10] = 1;
    g_baseCur.clear(); g_basePrev.clear(); g_looseBaseCur.clear(); g_looseBasePrev.clear();
    g_presentId = 50; g_runBest = 0; g_gxState.vtxDesc.fill(GX_NONE); g_gxState.vtxDesc[GX_VA_POS] = GX_INDEX16;
    g_sigGroupCur.clear(); g_sigGroupPrev.clear(); g_groupsKept.clear(); g_groupFallbackValid = false;
  }
  void at(float x, float y) {
    auto* m = reinterpret_cast<float*>(&g_gxState.pnMtx[0].pos); m[3] = x; m[7] = y;
  }
  // previous tick: 16 wall pieces at y = 100 + 10i, 40 platform pieces at x = 500 + 10i
  void record_previous() {
    g_blend = false; g_record = true;
    for (unsigned i = 0; i < 16; i++) { g_vtxHash = 1000 + i; at(0, 100 + 10.f * i); key(); }
    for (unsigned i = 0; i < 40; i++) { g_vtxHash = 2000 + i; at(500 + 10.f * i, 0); key(); }
    g_prev = g_cur; g_basePrev = g_baseCur; g_looseBasePrev = g_looseBaseCur;
    g_cur.clear(); g_seen.clear(); g_baseCur.clear(); g_looseBaseCur.clear();
    g_blend = true; g_record = false;
  }
  void camera(const Mat3x4<float>& prior, uint32_t count, uint32_t age, std::vector<Mat3x4<float>> groups) {
    g_prior = prior; g_priorValid = true; g_priorCount = count; g_priorAge = age; g_groups = std::move(groups);
    set_camera_motion(prior);
  }
  Mat3x4<float> wall() const { Mat3x4<float> d = id; reinterpret_cast<float*>(&d)[7] = 6; return d; }
};
TEST_F(PsoRigidGroupTest, WallsDrawnFirstDoNotBecomeTheCamera) {
  record_previous();
  for (uint32_t age : {0u, 1u}) {
    g_cur.clear(); g_seen.clear(); g_dBins.clear(); g_runBest = 0; ++g_presentId;
    camera(id, 40, age, {wall()});
    for (unsigned i = 0; i < 16; i++) {
      g_vtxHash = 1000 + i; at(0, 94 + 10.f * i); key();
      ASSERT_NE(g_match, nullptr) << "wall " << i << " matched through its group motion";
      EXPECT_FLOAT_EQ(f(matrix(0, true))[7], 97 + 10.f * i);   // lerp(previous, current, .5)
      EXPECT_EQ(g_d, id) << "camera stays the platform's after wall " << i;
    }
    for (unsigned i = 0; i < 40; i++) {
      g_vtxHash = 2000 + i; at(500 + 10.f * i, 0); key();
      ASSERT_NE(g_match, nullptr);
      EXPECT_EQ(matrix(0, true), g_gxState.pnMtx[0].pos) << "platform piece " << i << " exact";
    }
  }
}
TEST_F(PsoRigidGroupTest, WithoutGroupHypothesisWallsStayNativeNotDisplaced) {
  record_previous();
  camera(id, 40, 1, {});
  for (unsigned i = 0; i < 16; i++) {
    g_vtxHash = 1000 + i; at(0, 94 + 10.f * i); key();
    EXPECT_EQ(g_match, nullptr);
    EXPECT_EQ(matrix(0, true), g_gxState.pnMtx[0].pos);   // the identity camera leaves it where it is
  }
  EXPECT_EQ(g_d, id);
}
// A wall segment that wrapped around this tick (its twin is a whole segment away) has no partner; its siblings of the
// same signature moved with the wall group, so it is blended with that group's motion instead of standing a tick ahead
// (the Tower of Caelum stutter, 2026-11-17).
TEST_F(PsoRigidGroupTest, WrappedSegmentMovesWithItsSiblingsGroup) {
  g_blend = false; g_record = true;
  for (unsigned i = 0; i < 4; i++) { g_vtxHash = 3000; at(0, 100 + 10.f * i); key(); }   // one signature, four segments
  g_prev = g_cur; g_basePrev = g_baseCur; g_looseBasePrev = g_looseBaseCur;
  g_cur.clear(); g_seen.clear(); g_baseCur.clear(); g_looseBaseCur.clear();
  g_blend = true; g_record = false;
  camera(id, 40, 1, {wall()});
  g_alpha = .5f; set_camera_motion(id);
  // three segments moved by 6 (their twins at y - 6 + 6), the fourth wrapped to the other end
  for (unsigned i = 0; i < 3; i++) { g_vtxHash = 3000; at(0, 94 + 10.f * i); key(); ASSERT_NE(g_match, nullptr); }
  g_vtxHash = 3000; at(0, 500); key();
  EXPECT_EQ(g_match, nullptr);
  EXPECT_TRUE(g_groupFallbackValid);
  const Mat3x4<float> m = matrix(0, true);
  EXPECT_FLOAT_EQ(f(m)[7], 503.f);   // halfway from where the group motion puts it one tick ago (506) to 500
}
// A group motion the newest measurement lacks stays a hypothesis for two ticks, then expires.
TEST_F(PsoRigidGroupTest, GroupMissingFromMeasurementIsKeptTwoTicks) {
  g_prev.clear(); g_prev[1] = Record{};
  DBin a; a.count = 20; DBin b; b.count = 9;
  for (int i = 0; i < 12; i++) { a.sum[i] = (i == 0 || i == 5 || i == 10) ? 20 : 0; b.sum[i] = (i == 0 || i == 5 || i == 10) ? 9 : 0; }
  b.sum[7] = 7 * 9;
  g_dBins[1] = a; g_dBins[2] = b;
  begin_present(.5f, false, true);
  ASSERT_EQ(g_groups.size(), 1u);
  for (int tick = 1; tick <= 3; tick++) {
    g_dBins.clear(); g_dBins[1] = a;   // only the camera measured
    g_prev[1] = Record{};
    begin_present(.3f, true, true);
    if (tick <= 2) { ASSERT_EQ(g_groups.size(), 1u) << tick; EXPECT_FLOAT_EQ(f(g_groups[0])[7], 7); }
    else EXPECT_TRUE(g_groups.empty());
  }
  g_prev.clear(); g_cur.clear(); g_dBins.clear();
}
TEST_F(PsoRigidGroupTest, DominantNewMotionStillTakesOver) {
  record_previous();
  // a prior from a sparser scene: the 40 platform pieces moving 2 units clearly outweigh it
  camera(id, 20, 1, {});
  for (unsigned i = 0; i < 40; i++) { g_vtxHash = 2000 + i; at(498 + 10.f * i, 0); key(); }
  EXPECT_FLOAT_EQ(f(g_d)[3], 2);
  // a refinement of the same camera (0.5 units) backed by a quarter of the draws takes over on a new tick's present
  g_cur.clear(); g_seen.clear(); g_runBest = 0; ++g_presentId; g_dBins.clear();
  Mat3x4<float> near = id; reinterpret_cast<float*>(&near)[3] = 1.5f;
  camera(near, 40, 1, {});
  for (unsigned i = 0; i < 40; i++) { g_vtxHash = 2000 + i; at(498 + 10.f * i, 0); key(); }
  EXPECT_FLOAT_EQ(f(g_d)[3], 2);
}
TEST_F(PsoRigidGroupTest, PriorSurvivesExactPresentButNotTwoUnmeasuredTicks) {
  g_prev.clear(); g_prev[1] = Record{};   // something to blend from
  DBin a; a.count = 20; DBin b; b.count = 9;
  for (int i = 0; i < 12; i++) { a.sum[i] = (i == 0 || i == 5 || i == 10) ? 20 : 0; b.sum[i] = (i == 0 || i == 5 || i == 10) ? 9 : 0; }
  a.sum[3] = 2 * 20; b.sum[7] = 7 * 9;
  g_dBins[1] = a; g_dBins[2] = b;
  begin_present(.5f, false, true);
  ASSERT_TRUE(g_priorValid); EXPECT_FLOAT_EQ(f(g_d)[3], 2); EXPECT_EQ(g_priorAge, 0u);
  ASSERT_EQ(g_groups.size(), 1u); EXPECT_FLOAT_EQ(f(g_groups[0])[7], 7);
  g_dBins.clear();
  begin_present(1.f, false, true);   // exact present: collects nothing, keeps the camera
  EXPECT_TRUE(g_dValid); EXPECT_FLOAT_EQ(f(g_d)[3], 2);
  g_prev[1] = Record{};
  begin_present(.3f, true, true);    // next tick's first present starts from it
  EXPECT_TRUE(g_dValid); EXPECT_EQ(g_priorAge, 1u);
  begin_present(.3f, true, true);    // a second tick without any measurement: stale
  EXPECT_FALSE(g_dValid); EXPECT_FALSE(g_priorValid);
  g_prev.clear(); g_cur.clear();
}

TEST_F(PsoInterpolationTest, CpuViewSpaceModelKeepsCameraCorrectionWithIdentityMatrixPartner) {
  auto& st = g_gxState;
  st.vtxDesc.fill(GX_NONE); st.vtxDesc[GX_VA_POS] = GX_DIRECT;
  st.vtxFmts[0].attrs[GX_VA_POS].type = GX_F32;
  st.vtxFmts[0].attrs[GX_VA_POS].cnt = GX_POS_XYZ; st.lastVtxFmt = GX_VTXFMT0;
  // CPU-skinned character vertices move in view space, but their PN matrix is
  // identity on both ticks. An identity partner does not mean screen-fixed UI.
  Record partner{st.pnMtx}; g_match = &partner; g_keyValid = true;
  const float angle = .04f;
  g_d = st.pnMtx[0].pos;
  auto* d = reinterpret_cast<float*>(&g_d);
  d[0] = d[10] = std::cos(angle); d[2] = std::sin(angle); d[8] = -std::sin(angle);
  set_camera_motion(g_d);
  EXPECT_EQ(matrix(0, true), g_cam);
  EXPECT_EQ(matrix(0, false), rotation_only(g_cam));
  g_match = nullptr;
  EXPECT_EQ(matrix(0, true), g_cam); // Matching must not change the camera path.
}

TEST_F(PsoInterpolationTest, LocalSpaceFixedMatrixGuardStillAppliesToIndexedGeometry) {
  auto& st = g_gxState;
  st.vtxDesc.fill(GX_NONE); st.vtxDesc[GX_VA_POS] = GX_INDEX16;
  st.lastVtxFmt = GX_VTXFMT0;
  Record partner{st.pnMtx}; g_match = &partner; g_keyValid = true;
  g_d = g_cam; // A moving camera and an unchanged local-space draw.
  EXPECT_EQ(matrix(0, true), st.pnMtx[0].pos);
}

class PsoParticleSpawnTest : public PsoInterpolationTest {
protected:
  std::vector<uint8_t> native, out;
  void SetUp() override {
    PsoInterpolationTest::SetUp();
    g_objPrev.clear(); g_objCur.clear(); g_loosePrev.clear(); g_looseCur.clear();
    g_d = g_gxState.pnMtx[0].pos; g_dValid = true; g_presentId = 100;
    g_screenUi = true;
    auto& st = g_gxState;
    st.vtxDesc.fill(GX_NONE);
    st.vtxDesc[GX_VA_POS] = st.vtxDesc[GX_VA_CLR0] = GX_DIRECT;
    st.vtxFmts[0].attrs[GX_VA_POS].type = GX_F32;
    st.vtxFmts[0].attrs[GX_VA_POS].cnt = GX_POS_XYZ;
    st.vtxFmts[0].attrs[GX_VA_CLR0].type = GX_RGBA8;
    st.depthUpdate = false; st.blendMode = GX_BM_BLEND;
    st.blendFacSrc = GX_BL_SRCALPHA; st.blendFacDst = GX_BL_INVSRCALPHA;
    st.numTevStages = 1; st.tevStages[0] = TevStage{};
    auto& stage = st.tevStages[0]; stage.channelId = GX_COLOR0A0;
    stage.alphaPass.b = GX_CA_TEXA; stage.alphaPass.c = GX_CA_RASA;
    st.colorChannelConfig[GX_ALPHA0] = ColorChannelConfig{};
    st.colorChannelConfig[GX_ALPHA0].matSrc = GX_SRC_VTX;
    st.tevSwapTable[0] = TevSwap{};
    st.alphaCompare = AlphaCompare{};
    native.resize(64);
    for (unsigned v = 0; v < 4; ++v) {
      put_be_f32(native.data() + v * 16, float(v & 1));
      put_be_f32(native.data() + v * 16 + 4, float(v / 2));
      put_be_f32(native.data() + v * 16 + 8, 10.f);
      native[v * 16 + 12] = 31; native[v * 16 + 13] = 63;
      native[v * 16 + 14] = 127; native[v * 16 + 15] = 200;
    }
  }
  void TearDown() override {
    g_objPrev.clear(); g_objCur.clear(); g_loosePrev.clear(); g_looseCur.clear();
    g_dValid = false;
    PsoInterpolationTest::TearDown();
  }
  bool draw() { return object_vertices(0, GX_QUADS, 4, 16, native.data(), native.size(), out); }
};

TEST_F(PsoParticleSpawnTest, UnmatchedParticleFadesAcrossRepeatedPresentsWithoutChangingNativeHistory) {
  const auto original = native;
  for (float alpha : {0.f, .25f, .5f, .75f}) {
    g_alpha = alpha;
    ASSERT_TRUE(draw());
    for (unsigned b = 0; b < native.size(); ++b)
      EXPECT_EQ(out[b], b % 16 == 15 ? uint8_t(std::lround(200 * alpha)) : native[b]);
    g_record = false; ++g_presentId;
  }
  EXPECT_EQ(native, original);
  ASSERT_EQ(g_objCur.size(), 1u);
  EXPECT_EQ(g_objCur.begin()->second.size(), 1u);
  g_blend = false; g_alpha = 1.f; EXPECT_FALSE(draw());
  objects_new_tick(); g_blend = g_record = true; g_alpha = 0.f; ++g_presentId;
  ASSERT_TRUE(draw()); EXPECT_EQ(out, native); // Matched next tick starts at full native opacity.
}

TEST_F(PsoParticleSpawnTest, FlatNormalBearingModelStripsAreNotScreenParticles) {
  auto& st=g_gxState;st.vtxDesc[GX_VA_NRM]=GX_DIRECT;
  st.vtxFmts[0].attrs[GX_VA_NRM].type=GX_F32;st.vtxFmts[0].attrs[GX_VA_NRM].cnt=GX_NRM_XYZ;
  std::vector<uint8_t> mesh(4*28);
  for(unsigned v=0;v<4;v++){
    std::memcpy(mesh.data()+v*28,native.data()+v*16,12);
    put_be_f32(mesh.data()+v*28+16,1.f); // surface normal, not a particle quad
    std::memcpy(mesh.data()+v*28+24,native.data()+v*16+12,4);
  }
  EXPECT_FALSE(object_vertices(0,GX_TRIANGLESTRIP,4,28,mesh.data(),mesh.size(),out));
  EXPECT_TRUE(g_objCur.empty());EXPECT_TRUE(g_looseCur.empty());
}
TEST_F(PsoParticleSpawnTest, CpuSkinnedGeometryUsesTheDecodedMatrixSlot) {
  auto& st=g_gxState;st.currentPnMtx=6;g_screenUi=false;g_blend=false;
  reinterpret_cast<float*>(&st.pnMtx[2].pos)[3]=70; // the old, double-divided slot is unrelated
  EXPECT_FALSE(draw());ASSERT_EQ(g_objCur.size(),1u);
  g_objCur.clear();g_looseCur.clear();st.pnMtx[2].pos=st.pnMtx[0].pos;
  reinterpret_cast<float*>(&st.pnMtx[6].pos)[3]=70;
  EXPECT_FALSE(draw());EXPECT_TRUE(g_objCur.empty());
}
TEST_F(PsoParticleSpawnTest, OverlayOpaqueDepthWritingAndCutDrawsStayExact) {
  g_gxState.depthFunc = GX_ALWAYS; EXPECT_FALSE(draw());
  g_gxState.depthFunc = GX_LEQUAL; g_gxState.depthUpdate = true; EXPECT_FALSE(draw());
  g_gxState.depthUpdate = false; g_gxState.blendMode = GX_BM_NONE; EXPECT_FALSE(draw());
  g_gxState.blendMode = GX_BM_BLEND; g_camValid = false; EXPECT_FALSE(draw());
  g_camValid = true; g_gxState.logicalViewport.width = 256; EXPECT_FALSE(draw());
}

TEST_F(PsoParticleSpawnTest, UnsupportedAlphaEquationsAndSourcesStayExact) {
  auto& st = g_gxState;
  st.colorChannelConfig[GX_ALPHA0].matSrc = GX_SRC_REG; EXPECT_FALSE(draw());
  st.colorChannelConfig[GX_ALPHA0].matSrc = GX_SRC_VTX;
  st.tevStages[0].alphaPass.d = GX_CA_KONST; EXPECT_FALSE(draw());
  st.tevStages[0].alphaPass.d = GX_CA_ZERO;
  st.tevStages[0].colorPass.c = GX_CC_RASA; EXPECT_FALSE(draw());
  st.tevStages[0].colorPass.c = GX_CC_ZERO;
  st.alphaCompare.comp0 = GX_GREATER; st.alphaCompare.ref0 = 128; EXPECT_FALSE(draw());
  st.alphaCompare.ref0 = 0; ASSERT_TRUE(draw());
  st.blendFacDst = GX_BL_ONE; ASSERT_TRUE(draw()); // Additive particles use source alpha too.
}

TEST_F(PsoParticleSpawnTest, WorldParticleFadesButDistantHistoryPreventsRepeatedFalseBirths) {
  g_screenUi = false;
  ASSERT_TRUE(draw());
  objects_new_tick(); ++g_presentId;
  for (unsigned v = 0; v < 4; ++v) put_be_f32(native.data() + v * 16, 100.f + float(v & 1));
  EXPECT_FALSE(draw());
  EXPECT_FLOAT_EQ(be_f32(native.data()), 100.f);
  EXPECT_EQ(g_objPrev.begin()->second[0].usedIn, 0u);
}

TEST_F(PsoParticleSpawnTest, ExtraParticleCanFadeAfterExistingPartnerWasConsumed) {
  ASSERT_TRUE(draw()); objects_new_tick(); ++g_presentId;
  ASSERT_TRUE(draw()); EXPECT_EQ(out, native);
  for (unsigned v = 0; v < 4; ++v) put_be_f32(native.data() + v * 16, 100.f + float(v & 1));
  ASSERT_TRUE(draw()); EXPECT_EQ(out[15], 100);
  EXPECT_FLOAT_EQ(be_f32(out.data()), 100.f);
}

TEST_F(PsoParticleSpawnTest, CpuVertexAndMatrixPathsUseTheSameCameraDuringSidewaysRotation) {
  g_screenUi = false; g_gxState.lastVtxFmt = GX_VTXFMT0;
  const auto previous = native;
  ASSERT_TRUE(draw()); objects_new_tick(); ++g_presentId;
  auto motion = g_gxState.pnMtx[0].pos;
  float* d = reinterpret_cast<float*>(&motion);
  d[0] = d[10] = std::cos(.04f); d[2] = std::sin(.04f); d[8] = -std::sin(.04f); d[3] = .2f;
  set_camera_motion(motion);
  Mat3x4<float> inv; ASSERT_TRUE(inverse(motion, inv));
  for (unsigned v = 0; v < 4; ++v) {
    float p[3]; for (unsigned c = 0; c < 3; ++c) p[c] = be_f32(previous.data() + v * 16 + c * 4);
    for (unsigned r = 0; r < 3; ++r)
      put_be_f32(native.data() + v * 16 + r * 4, f(inv)[r*4]*p[0] + f(inv)[r*4+1]*p[1] + f(inv)[r*4+2]*p[2] + f(inv)[r*4+3]);
  }
  ASSERT_TRUE(draw());
  Record partner{g_gxState.pnMtx}; g_match = &partner; g_keyValid = true;
  const auto rendered = matrix(0, true);
  for (unsigned v = 0; v < 4; ++v) {
    float p[3]; for (unsigned c = 0; c < 3; ++c) p[c] = be_f32(out.data() + v * 16 + c * 4);
    for (unsigned r = 0; r < 3; ++r) {
      const float projected = f(rendered)[r*4]*p[0] + f(rendered)[r*4+1]*p[1] + f(rendered)[r*4+2]*p[2] + f(rendered)[r*4+3];
      const float old = be_f32(previous.data() + v * 16 + r * 4);
      const float current = be_f32(native.data() + v * 16 + r * 4);
      EXPECT_NEAR(projected, old + (current-old)*g_alpha, 1e-5f);
    }
  }
}

// The online lobby chair (recording chair_flicker): its glow is 50 CPU-built strips drawn twice, with depth writes and
// then about 0.27 units larger without them, and the chair moves with the camera while the camera turns around it.
class PsoChairGlowTest : public PsoParticleSpawnTest {
protected:
  void SetUp() override {
    PsoParticleSpawnTest::SetUp();
    g_screenUi = false; g_gxState.lastVtxFmt = GX_VTXFMT0; g_gxState.depthUpdate = true;
  }
  void quad(float ox, float z) {
    for (unsigned v = 0; v < 4; ++v) {
      put_be_f32(native.data() + v * 16, float(v & 1) + ox);
      put_be_f32(native.data() + v * 16 + 4, float(v / 2));
      put_be_f32(native.data() + v * 16 + 8, z);
    }
  }
  void pass(bool depthWrites) { g_gxState.depthUpdate = depthWrites; }
  void next_tick() { objects_new_tick(); ++g_presentId; }
};
TEST_F(PsoChairGlowTest, PiecesOfTwoRenderPassesKeepTheirOwnPartners) {
  pass(true); quad(0.f, 10.f); draw();
  pass(false); quad(.3f, 10.f); draw();   // the second pass's copy, 0.3 units out
  next_tick();
  // the chair moved 0.35: the other pass's copy is now closer than the piece's own previous position
  pass(true); quad(.35f, 10.f); ASSERT_TRUE(draw());
  EXPECT_FLOAT_EQ(be_f32(out.data()), .175f);           // lerp(0, .35, .5), not lerp(.3, .35, .5)
  pass(false); quad(.65f, 10.f); ASSERT_TRUE(draw());
  EXPECT_FLOAT_EQ(be_f32(out.data()), .475f);           // lerp(.3, .65, .5)
}
TEST_F(PsoChairGlowTest, CameraAttachedPiecesMatchWhereTheyWereInViewSpace) {
  // three pieces 1.5 units apart, 35 units in front of the camera; they stay put in view space
  const float xs[] = {0.f, 1.5f, 3.f};
  for (float x : xs) { quad(x, -35.f); draw(); }
  next_tick();
  // the world camera turned 0.03 rad: D^-1 moves each previous piece 1.05 units to -x, 0.45 from its neighbour
  auto motion = g_gxState.pnMtx[0].pos;
  float* d = reinterpret_cast<float*>(&motion);
  d[0] = d[10] = std::cos(.03f); d[2] = -std::sin(.03f); d[8] = std::sin(.03f);
  set_camera_motion(motion);
  Record partner{g_gxState.pnMtx}; g_match = &partner; g_keyValid = true;
  for (float x : xs) {
    quad(x, -35.f); ASSERT_TRUE(draw());
    const auto rendered = matrix(0, true);
    for (unsigned v = 0; v < 4; ++v) {
      float p[3]; for (unsigned c = 0; c < 3; ++c) p[c] = be_f32(out.data() + v * 16 + c * 4);
      for (unsigned r = 0; r < 3; ++r) {
        const float shown = f(rendered)[r*4]*p[0] + f(rendered)[r*4+1]*p[1] + f(rendered)[r*4+2]*p[2] + f(rendered)[r*4+3];
        EXPECT_NEAR(shown, be_f32(native.data() + v * 16 + r * 4), .02f) << "piece at " << x << " stays where it is";
      }
    }
  }
}
} // namespace
} // namespace aurora::gx::pso_interp

TEST(PsoSnapshotRequestTest, QueuedFrameKeepsItsOwnPath) {
  using namespace aurora::gfx::pso_snapshot;
  aurora_pso_snapshot_request("first.png");
  const auto first = take_frame_request();
  // A new present can begin before the GPU worker encodes/submits the first.
  aurora_pso_snapshot_request("second.png");
  EXPECT_EQ(first.path,"first.png");
  EXPECT_EQ(take_frame_request().path,"second.png");
  EXPECT_TRUE(take_frame_request().path.empty());
  frame_drawn();
  EXPECT_FALSE(g_hide2D.load());
}

TEST(PsoLatencySampleTest, QueuedPresentKeepsItsOwnTimestamps) {
  using namespace aurora::gfx::pso_latency;
  double first[10] = {1,2,3,4,5,6,.5,.01,1,9};
  set(first); const auto queued = take();
  double second[10] = {11,12,13,14,15,16,.9,.02,0,19};
  set(second); const auto next = take();
  EXPECT_TRUE(queued.valid); EXPECT_TRUE(next.valid);
  EXPECT_DOUBLE_EQ(queued.v[0], 1); EXPECT_DOUBLE_EQ(queued.v[6], .5);
  EXPECT_DOUBLE_EQ(next.v[0], 11); EXPECT_DOUBLE_EQ(next.v[6], .9);
  EXPECT_FALSE(take().valid);
}
TEST(PsoSnapshotRequestTest, EmptyOlderFrameCannotConsumeLaterRequest) {
  using namespace aurora::gfx::pso_snapshot;
  const auto older = take_frame_request();
  EXPECT_TRUE(older.path.empty());
  aurora_pso_snapshot_request("later.png");
  // The old packet owns its empty ticket. Completion cannot inspect or clear
  // shared request state; the next frame still receives the new ticket.
  EXPECT_TRUE(older.path.empty());
  auto completion = encode(wgpu::CommandEncoder{}, aurora::webgpu::TextureWithSampler{}, older);
  EXPECT_FALSE(completion);
  EXPECT_EQ(take_frame_request().path,"later.png");
  frame_drawn();
}

namespace aurora::gx::pso_ui_interp {
namespace {
class PsoUiMotionTest : public ::testing::Test {
protected:
  std::array<uint8_t,80> old{},now{},out{};
  std::array<float,4> a{10,10,30,30},b{30,10,50,30};
  std::array<uint32_t,Words> words{0,0x80001000,0x80002000,1,0x80003000,42,0,1,2};
  void SetUp() override {
    previous.clear();current.clear();tags.clear();counts.clear();
    for(unsigned i=0;i<4;i++){
      write_float(old.data()+i*20,float(i));write_float(now.data()+i*20,20.f+float(i));
      write_float(old.data()+i*20+4,10);write_float(now.data()+i*20+4,10);
      write_float(old.data()+i*20+8,1);write_float(now.data()+i*20+8,1);
    }
  }
  void seed(){set_tags(words.data(),1);begin(1,true,true);EXPECT_FALSE(interpolate(next(0),7,old.data(),80,a,out));}
  void TearDown() override {previous.clear();current.clear();tags.clear();counts.clear();record=blend=false;}
};
TEST_F(PsoUiMotionTest, OwnedSpriteMovesHalfwayAndDoesNotFeedBackHistory) {
  seed();set_tags(words.data(),1);begin(.5f,true,true);
  ASSERT_TRUE(interpolate(next(0),7,now.data(),80,b,out));EXPECT_FLOAT_EQ(read_float(out.data()),10);
  begin(.75f,false,true);ASSERT_TRUE(interpolate(next(0),7,now.data(),80,b,out));EXPECT_FLOAT_EQ(read_float(out.data()),15);
  set_tags(words.data(),1);begin(0,true,true);ASSERT_TRUE(interpolate(next(0),7,now.data(),80,b,out));EXPECT_FLOAT_EQ(read_float(out.data()),20);
}
TEST_F(PsoUiMotionTest, SameEntryObservedTwiceWithoutFifoIsOneDraw) {
  std::array<uint32_t,Words*2> both{};std::copy(words.begin(),words.end(),both.begin());std::copy(words.begin(),words.end(),both.begin()+Words);
  set_tags(both.data(),2);EXPECT_EQ(tags.size(),1u);EXPECT_EQ(counts[hash(tags[0])],1u);
}
TEST_F(PsoUiMotionTest, IdenticalGeometryInRepeatedPassIsOneLogicalSprite) {
  std::array<uint32_t,Words*2> both{};std::copy(words.begin(),words.end(),both.begin());std::copy(words.begin(),words.end(),both.begin()+Words);both[Words]=100;
  set_tags(both.data(),2);EXPECT_EQ(counts[hash(tags[0])],1u);
}
TEST_F(PsoUiMotionTest, DuplicateIdentityRejectsEveryDrawBeforeFirstBlend) {
  seed();std::array<uint32_t,Words*2> both{};std::copy(words.begin(),words.end(),both.begin());std::copy(words.begin(),words.end(),both.begin()+Words);both[Words]=100;both[Words+8]=3;
  set_tags(both.data(),2);begin(.5f,true,true);
  EXPECT_FALSE(interpolate(next(0),7,now.data(),80,b,out));EXPECT_FALSE(interpolate(next(100),7,now.data(),80,b,out));EXPECT_TRUE(current.empty());
}
TEST_F(PsoUiMotionTest, NewOwnerChangedUvAndContextSnap) {
  seed();set_tags(words.data(),1);begin(.5f,true,true);now[12]=1;
  EXPECT_FALSE(interpolate(next(0),7,now.data(),80,b,out));
  begin(.5f,false,true);now[12]=0;EXPECT_FALSE(interpolate(next(0),8,now.data(),80,b,out));
  words[1]++;set_tags(words.data(),1);begin(.5f,false,true);EXPECT_FALSE(interpolate(next(0),7,now.data(),80,b,out));
}
TEST_F(PsoUiMotionTest, DisappearanceAndLargeJumpSnap) {
  seed();set_tags(nullptr,0);begin(1,true,true);set_tags(words.data(),1);begin(.5f,true,true);
  EXPECT_FALSE(interpolate(next(0),7,now.data(),80,b,out));
  seed();set_tags(words.data(),1);begin(.5f,true,true);auto far=b;far[0]+=1000;far[2]+=1000;
  EXPECT_FALSE(interpolate(next(0),7,now.data(),80,far,out));
}
TEST_F(PsoUiMotionTest, DrawConsumesTagOnceAndUnknownOwnerCannotBlend) {
  set_tags(words.data(),1);begin(.5f,true,true);EXPECT_NE(next(0),nullptr);EXPECT_EQ(next(1),nullptr);
  words[1]=0;set_tags(words.data(),1);begin(.5f,true,true);EXPECT_FALSE(interpolate(next(0),7,now.data(),80,b,out));
}
TEST_F(PsoUiMotionTest, OpacityUsesOriginalHistoryAndOnlyMaterialChannelZero) {
  std::array<float,4> before{1,.5f,.25f,.2f},after{1,.5f,.25f,.8f};
  set_tags(words.data(),1);begin(1,true,true);
  EXPECT_FALSE(interpolate(next(0),7,old.data(),80,a,out,&before));
  set_tags(words.data(),1);begin(.5f,true,true);
  ASSERT_TRUE(interpolate(next(0),7,now.data(),80,b,out,&after));
  EXPECT_NEAR(material_alpha(0,1),.5f,1e-6f);EXPECT_NEAR(material_alpha(2,1),.5f,1e-6f);
  EXPECT_FLOAT_EQ(material_alpha(1,.9f),.9f);EXPECT_FLOAT_EQ(material_alpha(3,.9f),.9f);
  begin(.75f,false,true);ASSERT_TRUE(interpolate(next(0),7,now.data(),80,b,out,&after));
  EXPECT_NEAR(material_alpha(2,1),.65f,1e-6f);
  set_tags(words.data(),1);begin(0,true,true);
  ASSERT_TRUE(interpolate(next(0),7,now.data(),80,b,out,&after));
  EXPECT_FLOAT_EQ(material_alpha(2,1),.8f); // last original value, not .65
}
TEST_F(PsoUiMotionTest, PieceSwitchedOnInOneTickSnapsInsteadOfDipping) {
  std::array<float,4> before{1,1,1,0},after{1,1,1,1};
  set_tags(words.data(),1);begin(1,true,true);interpolate(next(0),7,old.data(),80,a,out,&before);
  set_tags(words.data(),1);begin(.25f,true,true);ASSERT_TRUE(interpolate(next(0),7,now.data(),80,b,out,&after));
  EXPECT_FALSE(opacityValid);EXPECT_FLOAT_EQ(material_alpha(2,1),1);
}
TEST_F(PsoUiMotionTest, OpacityOverrideCannotLeakIntoUnsupportedOrFollowingDraw) {
  std::array<float,4> before{1,1,1,.1f},after{1,1,1,.8f};
  set_tags(words.data(),1);begin(1,true,true);interpolate(next(0),7,old.data(),80,a,out,&before);
  set_tags(words.data(),1);begin(.5f,true,true);ASSERT_TRUE(interpolate(next(0),7,now.data(),80,b,out,&after));
  ASSERT_TRUE(opacityValid);reset_draw();EXPECT_FLOAT_EQ(material_alpha(2,1),1);
  begin(.5f,false,true);ASSERT_TRUE(interpolate(next(0),7,now.data(),80,b,out,&after));
  EXPECT_FALSE(interpolate(nullptr,7,now.data(),80,b,out,&after));EXPECT_FALSE(opacityValid);
  begin(1,false,false);EXPECT_FALSE(opacityValid);
}
TEST_F(PsoUiMotionTest, OpacityRecolorAndChangedPipelineSnap) {
  std::array<float,4> before{1,1,1,0},after{1,1,1,1};
  set_tags(words.data(),1);begin(1,true,true);interpolate(next(0),7,old.data(),80,a,out,&before);
  set_tags(words.data(),1);begin(.5f,true,true);after[0]=.5f;
  ASSERT_TRUE(interpolate(next(0),7,now.data(),80,b,out,&after));EXPECT_FALSE(opacityValid);
  begin(.5f,false,true);after[0]=1;
  EXPECT_FALSE(interpolate(next(0),8,now.data(),80,b,out,&after));EXPECT_FALSE(opacityValid);
}
TEST_F(PsoUiMotionTest, OpacityMissingOrInvalidMaterialDoesNotAnimate) {
  seed();std::array<float,4> after{1,1,1,.5f};
  set_tags(words.data(),1);begin(.5f,true,true);
  ASSERT_TRUE(interpolate(next(0),7,now.data(),80,b,out,&after));EXPECT_FALSE(opacityValid);
  begin(.5f,false,true);after[3]=std::numeric_limits<float>::quiet_NaN();
  EXPECT_FALSE(interpolate(next(0),7,now.data(),80,b,out,&after));EXPECT_FALSE(opacityValid);
  begin(.5f,false,true);after[3]=1.5f;
  EXPECT_FALSE(interpolate(next(0),7,now.data(),80,b,out,&after));EXPECT_FALSE(opacityValid);
}
} // namespace
} // namespace aurora::gx::pso_ui_interp

namespace aurora::gx::ui_layout {
TEST(PsoFieldSlotTest, FullPictureFrameAndContentsStayCenteredDuringSelection) {
  for (float scale : {1.f, 1.2f}) for (bool pictureFirst : {false, true}) {
    Element frame;frame.box={145,110,145+58*scale,110+43*scale};
    frame.context=17;frame.texture=0x1234;frame.fieldSlot=true;
    Element picture=frame;picture.texture=0x5678;picture.fieldSlot=false;
    Element label;label.box={150,135,170,145};label.context=17;label.texture=0x9999;label.font=true;
    std::vector<Element> items=pictureFirst?std::vector<Element>{picture,frame,label}:std::vector<Element>{frame,picture,label};
    // A neighboring full-picture slot establishes the centered roster plane;
    // a lone foreground battle slot with the same atlas must keep its side.
    Element peer=frame;peer.box={220,110,278,153};
    Element peerPicture=peer;peerPicture.texture=0xABCD;peerPicture.fieldSlot=false;
    items.push_back(peer);items.push_back(peerPicture);
    for (Anchor prior : {Left, Right, Stretch, Center}) {
      Result result;result.anchors.assign(items.size(),prior);
      anchor_field_slots(items,result);
      for (auto anchor:result.anchors) EXPECT_EQ(anchor,Center);
    }
  }
}

TEST(PsoFieldSlotTest, FullPictureForegroundSlotRetainsSideOverStatusRoster) {
  for(float x:{17.f,553.f}){
    Element frame;frame.box={x,286,x+70,338};frame.context=17;frame.texture=1;frame.fieldSlot=true;frame.depth=-.988f;
    Element picture=frame;picture.texture=2;picture.fieldSlot=false;
    Element label=picture;label.box={x+10,310,x+25,325};label.font=true;
    Element roster=frame;roster.box={315,175,373,218};roster.depth=-.98f;
    Element rosterPicture=roster;rosterPicture.fieldSlot=false;rosterPicture.texture=3;
    Element peer=roster;peer.box={373,175,431,218};
    Element peerPicture=peer;peerPicture.fieldSlot=false;peerPicture.texture=4;
    std::vector<Element> items{picture,frame,label,roster,rosterPicture,peer,peerPicture};
    Result result;result.anchors.assign(items.size(),Center);anchor_field_slots(items,result);
    for(size_t i=0;i<3;i++)EXPECT_EQ(result.anchors[i],x<320?Left:Right);
    for(size_t i=3;i<items.size();i++)EXPECT_EQ(result.anchors[i],Center);
  }
}

TEST(PsoFieldSlotTest, EmptyAndNarrowCardSlotsRetainTheirBattleSide) {
  for (float x : {32.f,500.f}) {
    Element frame;frame.box={x,290,x+58,333};frame.context=17;frame.texture=1;frame.fieldSlot=true;
    Element card=frame;card.box={x+12,292,x+46,331};card.texture=2;card.fieldSlot=false;
    for (bool occupied : {false,true}) {
      std::vector<Element> items{frame};if(occupied)items.push_back(card);
      Result result;result.anchors.assign(items.size(),Center);
      anchor_field_slots(items,result);
      for(auto anchor:result.anchors)EXPECT_EQ(anchor,x<320?Left:Right);
    }
  }
}

TEST(PsoFieldSlotTest, SameRectangleInAnotherProjectionDoesNotClaimSlot) {
  Element frame;frame.box={145,110,203,153};frame.context=17;frame.texture=1;frame.fieldSlot=true;
  Element picture=frame;picture.context=18;picture.texture=2;picture.fieldSlot=false;
  std::vector<Element> items{frame,picture};Result result;result.anchors.assign(2,Center);
  anchor_field_slots(items,result);
  EXPECT_EQ(result.anchors[0],Left);EXPECT_EQ(result.anchors[1],Center);
}
} // namespace aurora::gx::ui_layout

namespace aurora::gx::pso_measure_cache {
TEST(PsoTickMeasurementTest, ExactKeyCoversMeasurementInputsAndRejectsMutableArrays) {
  GXState st{};std::vector<u8> ram(4096);std::array<u8,1280> vertices{};
  st.vtxDesc[GX_VA_POS]=GX_DIRECT;
  st.vtxFmts[0].attrs[GX_VA_POS].type=GX_F32;
  st.vtxFmts[0].attrs[GX_VA_POS].cnt=GX_POS_XYZ;
  st.numTevStages=1;st.tevStages[0].texMapId=GX_TEXMAP0;
  const auto original=st;
  auto make=[&](Key& key,u32 offset=10,u32 dl=0){return key_for(key,st,ram.data(),ram.size(),GX_VTXFMT0,vertices.data(),vertices.size(),64,20,offset,dl);};
  Key initial,key;ASSERT_TRUE(make(initial));
  auto changed=[&](auto edit){st=original;edit();ASSERT_TRUE(make(key));EXPECT_NE(initial,key);};
  changed([&]{vertices[3]=1;});vertices[3]=0;
  changed([&]{st.currentPnMtx=2;});
  changed([&]{st.pnMtx[9].pos.m0[0]=2;});
  changed([&]{st.proj.m0[0]=2;});
  changed([&]{st.logicalViewport.width=1280;});
  changed([&]{st.depthCompare=!st.depthCompare;});
  changed([&]{st.depthFunc=GX_ALWAYS;});
  changed([&]{st.vtxFmts[0].attrs[GX_VA_POS].frac=3;});
  changed([&]{st.loadedTextures[0].image0=123;});
  changed([&]{st.loadedTextures[0].image3=123;});
  changed([&]{st.tevStages[0].texMapId=GX_TEXMAP_NULL;});
  st=original;ASSERT_TRUE(make(key,11));EXPECT_NE(initial,key);
  ASSERT_TRUE(make(key,10,123));EXPECT_NE(initial,key);
  st=original;st.pnMtx[0].nrm.m0[0]=3;ASSERT_TRUE(make(key));EXPECT_EQ(initial,key);
  st=original;st.vtxDesc[GX_VA_POS]=GX_INDEX8;
  st.arrays[GX_VA_POS]={ram.data(),4096,12,false,{}};
  ASSERT_TRUE(make(initial));
  st.arrays[GX_VA_POS].cachedRange={16,32};ASSERT_TRUE(make(key));EXPECT_EQ(initial,key);
  st.arrays[GX_VA_POS].stride=16;ASSERT_TRUE(make(key));EXPECT_NE(initial,key);
  st.arrays[GX_VA_POS].data=vertices.data();EXPECT_FALSE(make(key));
  st.arrays[GX_VA_POS].data=ram.data()+4090;EXPECT_FALSE(make(key));
  st=original;st.vtxDesc[GX_VA_TEX0]=GX_INDEX16;
  st.arrays[GX_VA_TEX0]={vertices.data(),80,8,false,{}};EXPECT_FALSE(make(key));
  st=original;EXPECT_FALSE(key_for(key,st,ram.data(),ram.size(),GX_VTXFMT0,vertices.data(),80,4,20,10,0));
}

TEST(PsoTickMeasurementTest, TickLifetimeOrderingFallbackAndBudgetAreBounded) {
  TickRecords<int> cache;Key key{1,2,3},different{1,2,4};
  cache.begin(true);EXPECT_EQ(cache.next(),0u);EXPECT_EQ(cache.find(0,key),nullptr);
  cache.store(0,key,42);const auto bytes=cache.bytes();
  cache.begin(false);ASSERT_NE(cache.find(0,key),nullptr);EXPECT_EQ(*cache.find(0,key),42);
  EXPECT_EQ(cache.find(1,key),nullptr);EXPECT_EQ(cache.find(0,different),nullptr);
  cache.store(0,key,99);EXPECT_EQ(*cache.find(0,key),42); // Repeats cannot replace native records.
  cache.disable();EXPECT_EQ(cache.find(0,key),nullptr);
  cache.begin(true);EXPECT_EQ(cache.bytes(),0u);EXPECT_EQ(cache.find(0,key),nullptr);
  cache.store(TickRecords<int>::MaxEntries,key,7);EXPECT_EQ(cache.bytes(),0u);
  Key oversized(TickRecords<int>::MaxBytes,0);cache.store(0,oversized,7);EXPECT_EQ(cache.bytes(),0u);
  cache.store(0,key,7);EXPECT_EQ(cache.bytes(),bytes);
}
} // namespace aurora::gx::pso_measure_cache

namespace aurora::gx::pso_ui_interp {
namespace {
class PsoNativeTextTest : public ::testing::Test {
protected:
  std::array<uint8_t,96> old{},now{},out{};
  std::array<uint32_t,Words> words{0,Text,0x8015961C,0x80001000,123,456,1,1,2};
  std::array<float,4> a{10,10,30,30},b{30,10,50,30};
  void SetUp() override {
    previous.clear();current.clear();
    for(unsigned i=0;i<4;++i){
      write_float(old.data()+i*24,10.f+float(i));write_float(now.data()+i*24,30.f+float(i));
      for(auto* data:{old.data(),now.data()}){
        write_float(data+i*24+4,10.f);write_float(data+i*24+8,1.f);
        data[i*24+12]=10;data[i*24+13]=20;data[i*24+14]=30;
        write_float(data+i*24+16,float(i&1));write_float(data+i*24+20,float(i>>1));
      }
      old[i*24+15]=80;now[i*24+15]=160;
    }
  }
  void seed(){set_tags(words.data(),1);begin(1,true,true);EXPECT_FALSE(interpolate(next(0),7,old.data(),96,a,out,nullptr,24,12));}
  void TearDown() override{previous.clear();current.clear();record=blend=false;}
};
TEST_F(PsoNativeTextTest, GlyphPositionsAndVertexAlphaBlendWithoutChangingNativeHistory){
  seed();set_tags(words.data(),1);begin(.5f,true,true);
  ASSERT_TRUE(interpolate(next(0),7,now.data(),96,b,out,nullptr,24,12));
  EXPECT_FLOAT_EQ(read_float(out.data()),20);EXPECT_EQ(out[15],120);
  EXPECT_EQ(now[15],160);EXPECT_FLOAT_EQ(read_float(now.data()),30);
  begin(.75f,false,true);ASSERT_TRUE(interpolate(next(0),7,now.data(),96,b,out,nullptr,24,12));
  EXPECT_FLOAT_EQ(read_float(out.data()),25);EXPECT_EQ(out[15],140);
  set_tags(words.data(),1);begin(0,true,true);ASSERT_TRUE(interpolate(next(0),7,now.data(),96,b,out,nullptr,24,12));
  EXPECT_FLOAT_EQ(read_float(out.data()),30);EXPECT_EQ(out[15],160);
}
TEST_F(PsoNativeTextTest, RepeatedLettersKeepTheirCharacterIdentitiesAndNewTextSnaps){
  seed();words[6]=2;set_tags(words.data(),1);begin(.5f,true,true);
  EXPECT_FALSE(interpolate(next(0),7,now.data(),96,b,out,nullptr,24,12));
  words[6]=1;words[4]++;set_tags(words.data(),1);begin(.5f,true,true);
  EXPECT_FALSE(interpolate(next(0),7,now.data(),96,b,out,nullptr,24,12));
}
TEST_F(PsoNativeTextTest, ClippedGlyphRecolorAndDepthChangesSnap){
  seed();set_tags(words.data(),1);begin(.5f,true,true);
  auto changed=now;changed[12]++;EXPECT_FALSE(interpolate(next(0),7,changed.data(),96,b,out,nullptr,24,12));
  changed=now;write_float(changed.data()+16,.25f);EXPECT_FALSE(interpolate(&tags[0],7,changed.data(),96,b,out,nullptr,24,12));
  changed=now;write_float(changed.data()+8,2.f);EXPECT_FALSE(interpolate(&tags[0],7,changed.data(),96,b,out,nullptr,24,12));
}
TEST_F(PsoNativeTextTest, ChangedWindowTileCountRejectsAllPreviousPieces){
  words[1]=Part;words[6]=0;
  std::array<uint32_t,Words*3> data{};
  for(unsigned i=0;i<3;++i){std::copy(words.begin(),words.end(),data.begin()+i*Words);data[i*Words]=i*100;data[i*Words+6]=i;}
  set_tags(data.data(),2);begin(1,true,true);
  EXPECT_FALSE(interpolate(next(0),7,old.data(),96,a,out,nullptr,24,12));
  EXPECT_FALSE(interpolate(next(100),7,old.data(),96,a,out,nullptr,24,12));
  set_tags(data.data(),3);begin(.5f,true,true);
  EXPECT_FALSE(interpolate(next(0),7,now.data(),96,b,out,nullptr,24,12));
  EXPECT_FALSE(interpolate(next(100),7,now.data(),96,b,out,nullptr,24,12));
}
TEST_F(PsoNativeTextTest, UntexturedWindowQuadUsesTheSameSafePath){
  std::array<uint8_t,64> before{},after{},blended{};
  for(unsigned i=0;i<4;++i){
    std::memcpy(before.data()+16*i,old.data()+24*i,16);std::memcpy(after.data()+16*i,now.data()+24*i,16);
  }
  words[1]=Part;set_tags(words.data(),1);begin(1,true,true);
  EXPECT_FALSE(interpolate(next(0),7,before.data(),64,a,blended,nullptr,16,12));
  set_tags(words.data(),1);begin(.5f,true,true);
  ASSERT_TRUE(interpolate(next(0),7,after.data(),64,b,blended,nullptr,16,12));
  EXPECT_FLOAT_EQ(read_float(blended.data()),20);EXPECT_EQ(blended[15],120);
}
TEST_F(PsoNativeTextTest, MovingClipInterpolatesWithoutChangingNativeClipOrLeaking){
  const std::array<float,4> before{10,20,100,200},after{30,40,140,240};
  set_tags(words.data(),1);begin(1,true,true);
  EXPECT_FALSE(interpolate(next(0),7,old.data(),96,a,out,nullptr,24,12,&before));
  set_tags(words.data(),1);begin(.5f,true,true);
  ASSERT_TRUE(interpolate(next(0),7,now.data(),96,b,out,nullptr,24,12,&after));
  EXPECT_TRUE(clipValid);EXPECT_EQ(blendedClip,(std::array<float,4>{20,30,120,220}));
  EXPECT_EQ(after,(std::array<float,4>{30,40,140,240}));
  reset_draw();EXPECT_FALSE(clipValid);
  EXPECT_FALSE(interpolate(nullptr,7,now.data(),96,b,out,nullptr,24,12,&after));EXPECT_FALSE(clipValid);
}
} // namespace
} // namespace aurora::gx::pso_ui_interp

namespace aurora::gx::pso_shadow {
namespace {
GXState item_capture_state(){
  GXState s{};s.projType=GX_PERSPECTIVE;s.blendMode=GX_BM_NONE;
  s.depthCompare=s.depthUpdate=true;s.depthFunc=GX_LESS;
  s.colorChannelConfig[0].matSrc=GX_SRC_REG;s.colorChannelConfig[0].lightingEnabled=false;
  s.colorChannelState[0].matColor={0.f,0.f,0.f,.73f};s.colorChannelState[0].lightMask.reset();return s;
}
TEST(PsoShadowCaptureTest, ReplacesUnlitWeaponAndFadingItemSilhouettes){
  auto s=item_capture_state();EXPECT_TRUE(hide_capture_draw(s,true,true,true));
  s.colorChannelState[0].matColor.w()=.1f;EXPECT_TRUE(hide_capture_draw(s,true,true,true));
  s.numTevStages=3;EXPECT_TRUE(hide_capture_draw(s,true,true,true)); // weapon overlay passes
}
TEST(PsoShadowCaptureTest, KeepsBlendedGroundMarkersAndEffects){
  auto s=item_capture_state();s.blendMode=GX_BM_BLEND;
  s.blendFacSrc=GX_BL_SRCALPHA;s.blendFacDst=GX_BL_INVSRCALPHA;
  s.depthFunc=GX_LEQUAL;EXPECT_FALSE(hide_capture_draw(s,true,true,true));
  s.blendFacDst=GX_BL_ONE;EXPECT_FALSE(hide_capture_draw(s,true,true,true));
}
TEST(PsoShadowCaptureTest, ReplacesAlphaBlendedTexturedSilhouettes){
  // FOnewearl jester-hat pompoms in the capture (play_1119_222018.q1): black, alpha-blended, textured, LEQUAL, no depth writes
  auto s=item_capture_state();s.blendMode=GX_BM_BLEND;s.blendFacSrc=GX_BL_SRCALPHA;s.blendFacDst=GX_BL_INVSRCALPHA;
  s.depthFunc=GX_LEQUAL;s.depthUpdate=false;s.numTexGens=1;s.colorChannelState[0].matColor.w()=1.f;
  EXPECT_TRUE(hide_capture_draw(s,true,true,true));
  EXPECT_TRUE(hide_capture_draw(s,true,false,true));   // 2026-11-26: also drawn straight into the frame buffer
  EXPECT_FALSE(hide_capture_draw(s,true,true,false));
  EXPECT_FALSE(hide_capture_draw(s,false,true,true));
  s.blendFacDst=GX_BL_INVSRCALPHA;s.colorChannelState[0].matColor.x()=.5f;EXPECT_FALSE(hide_capture_draw(s,true,true,true));
}
TEST(PsoShadowCaptureTest, ReplacesGlowingAdditiveParts){
  // robot NPC's red eye (recording robot_shadow): unlit black, additive (src alpha, one), textured, drawn into the
  // frame buffer (not offscreen) during the capture - a glow, not a caster
  auto s=item_capture_state();s.blendMode=GX_BM_BLEND;s.blendFacSrc=GX_BL_SRCALPHA;s.blendFacDst=GX_BL_ONE;
  s.depthFunc=GX_LEQUAL;s.depthUpdate=false;s.numTexGens=1;s.colorChannelState[0].matColor.w()=1.f;
  EXPECT_TRUE(hide_capture_draw(s,true,false,true));EXPECT_TRUE(hide_capture_draw(s,true,true,true));
  EXPECT_FALSE(hide_capture_draw(s,true,false,false));EXPECT_FALSE(hide_capture_draw(s,false,false,true));
  s.numTexGens=0;EXPECT_FALSE(hide_capture_draw(s,true,false,true));   // untextured: a ground marker, kept
  s.numTexGens=1;s.projType=GX_ORTHOGRAPHIC;EXPECT_FALSE(hide_capture_draw(s,true,false,true));
  s.projType=GX_PERSPECTIVE;s.colorChannelState[0].matColor.x()=.5f;EXPECT_FALSE(hide_capture_draw(s,true,false,true));
}
TEST(PsoShadowCaptureTest, ReplacesLitBlackCastersWithLightsEnabled){
  // battle casters (play_1121_091720.q1): lighting on, black register material, lights 1-3 enabled (mask 14)
  auto s=item_capture_state();s.colorChannelConfig[0].lightingEnabled=true;
  s.colorChannelState[0].lightMask.set(1);s.colorChannelState[0].lightMask.set(2);s.colorChannelState[0].lightMask.set(3);
  EXPECT_TRUE(hide_capture_draw(s,true,true,true));EXPECT_FALSE(hide_capture_draw(s,true,true,false));
  s.colorChannelState[0].matColor.y()=.2f;EXPECT_FALSE(hide_capture_draw(s,true,true,true));   // not black: kept
}
TEST(PsoShadowCaptureTest, NeverHidesOutsideTheCaptureOrWithoutReplacement){
  auto s=item_capture_state();EXPECT_FALSE(hide_capture_draw(s,false,true,true));
  EXPECT_FALSE(hide_capture_draw(s,false,false,true));EXPECT_FALSE(hide_capture_draw(s,true,true,false));
  EXPECT_FALSE(hide_capture_draw(s,true,false,false));
}
TEST(PsoShadowCaptureTest, KeepsNonCasterMaterials){
  auto s=item_capture_state();s.colorChannelState[0].matColor.x()=.5f;EXPECT_FALSE(hide_capture_draw(s,true,true,true));
  s=item_capture_state();s.colorChannelConfig[0].matSrc=GX_SRC_VTX;EXPECT_FALSE(hide_capture_draw(s,true,true,true));
  s=item_capture_state();s.projType=GX_ORTHOGRAPHIC;EXPECT_FALSE(hide_capture_draw(s,true,true,true));
}
TEST(PsoShadowCaptureTest, ReplacesEveryOffscreenBlackCasterWhateverLightsAndDepth){
  // 2026-12-07 (play_1207_161712.q1): the Chain Sawd's parts in battle - unlit black, alpha-blended, textured, LEQUAL
  // without depth writes, lights 1-3 enabled (mask 14; an unlit draw ignores the mask). Any opaque depth state counts too.
  auto s=item_capture_state();s.blendMode=GX_BM_BLEND;s.blendFacSrc=GX_BL_SRCALPHA;s.blendFacDst=GX_BL_INVSRCALPHA;
  s.depthFunc=GX_LEQUAL;s.depthUpdate=false;s.numTexGens=1;s.colorChannelState[0].matColor.w()=1.f;
  s.colorChannelState[0].lightMask.set(1);s.colorChannelState[0].lightMask.set(2);s.colorChannelState[0].lightMask.set(3);
  EXPECT_TRUE(hide_capture_draw(s,true,true,true));EXPECT_TRUE(hide_capture_draw(s,true,false,true));
  EXPECT_FALSE(hide_capture_draw(s,true,true,false));
  s.blendFacSrc=GX_BL_ONE;s.blendFacDst=GX_BL_INVSRCALPHA;EXPECT_TRUE(hide_capture_draw(s,true,true,true));
  EXPECT_TRUE(hide_capture_draw(s,true,false,true));
  s=item_capture_state();s.colorChannelState[0].lightMask.set(0);EXPECT_TRUE(hide_capture_draw(s,true,true,true));
  s=item_capture_state();s.depthUpdate=false;EXPECT_TRUE(hide_capture_draw(s,true,true,true));
  s=item_capture_state();s.depthCompare=false;EXPECT_TRUE(hide_capture_draw(s,true,true,true));
  s=item_capture_state();s.depthFunc=GX_LEQUAL;EXPECT_TRUE(hide_capture_draw(s,true,true,true));
  EXPECT_TRUE(hide_capture_draw(s,true,false,true));
}
TEST(PsoShadowCaptureTest, ReplacesFrameBufferCaptureLikeOffscreen){
  // 2026-12-07 (play_1207_161712.q1, Drop Shadow Quality Default): the capture goes to the frame buffer; the Chain
  // Sawd's silhouette (texture 826343E0, 5 vertices) is unlit black, opaque, LESS with depth writes, alpha .73
  auto s=item_capture_state();s.numTexGens=1;EXPECT_TRUE(hide_capture_draw(s,true,false,true));
  s.blendMode=GX_BM_BLEND;s.numTexGens=0;EXPECT_FALSE(hide_capture_draw(s,true,false,true));   // ground marker
  s=item_capture_state();s.projType=GX_ORTHOGRAPHIC;EXPECT_FALSE(hide_capture_draw(s,true,false,true));
  s=item_capture_state();s.colorChannelConfig[0].matSrc=GX_SRC_VTX;EXPECT_FALSE(hide_capture_draw(s,true,false,true));
}
TEST(PsoShadowCaptureTest, PreservesCharacterCasterReplacement){
  auto s=item_capture_state();s.colorChannelConfig[0].lightingEnabled=true;s.blendMode=GX_BM_BLEND;
  EXPECT_TRUE(hide_capture_draw(s,true,true,true));EXPECT_FALSE(hide_capture_draw(s,true,true,false));
}
}
}
