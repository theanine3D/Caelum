#include <aurora/aurora.h>
#include <aurora/time.hpp>

#ifdef AURORA_ENABLE_GX
#include "gfx/resources.hpp"
#include "gfx/frame.hpp"
#include "gfx/pso_snapshot.hpp"
#include "gfx/pso_post_aa.hpp"
#include "gfx/pso_latency.hpp"
#include "gfx/recording.hpp"
#include "gfx/render_worker.hpp"
#include "gx/command_processor.hpp"
#include "gx/fifo.hpp"
#include "gx/gx.hpp"
#include "gx/pso_light_debug.hpp"
#include "gx/texture.hpp"
#include "imgui.hpp"
#include "webgpu/gpu.hpp"
#if defined(__linux__)
void caelum_prefer_lavapipe();   // webgpu/gpu.cpp
#endif
#include "webgpu/gpu_prof.hpp"
#include <webgpu/webgpu_cpp.h>
#endif

#ifdef AURORA_ENABLE_RMLUI
#include "rmlui.hpp"
#endif

#include "input.hpp"
#include "internal.hpp"
#include "thread.hpp"
#include "window.hpp"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_messagebox.h>
#include <magic_enum.hpp>

#include "system_info.hpp"
#include "tracy/Tracy.hpp"

namespace aurora {
AuroraConfig g_config;
uint32_t g_sdlCustomEventsStart;
char g_gameName[4];
static bool g_presentBlack = false;

namespace {
constexpr Module Log{"aurora"};

#ifdef AURORA_ENABLE_GX
// GPU
using webgpu::g_device;
using webgpu::g_queue;
using webgpu::g_surface;

uint32_t clamp_scissor_coord(double value, uint32_t maximum) noexcept {
  if (!std::isfinite(value)) {
    return 0;
  }
  return static_cast<uint32_t>(std::clamp(value, 0.0, static_cast<double>(maximum)));
}

void set_present_viewport(const wgpu::RenderPassEncoder& pass, const gfx::Viewport& viewport, uint32_t surfaceWidth,
                          uint32_t surfaceHeight) noexcept {
  pass.SetViewport(viewport.left, viewport.top, viewport.width, viewport.height, viewport.znear, viewport.zfar);
  const auto scissorX = clamp_scissor_coord(std::floor(viewport.left), surfaceWidth);
  const auto scissorY = clamp_scissor_coord(std::floor(viewport.top), surfaceHeight);
  const auto scissorRight = clamp_scissor_coord(std::ceil(viewport.left + viewport.width), surfaceWidth);
  const auto scissorBottom = clamp_scissor_coord(std::ceil(viewport.top + viewport.height), surfaceHeight);
  pass.SetScissorRect(scissorX, scissorY, scissorRight - scissorX, scissorBottom - scissorY);
}
#endif

#ifdef AURORA_ENABLE_GX
constexpr std::array PreferredBackendOrder{
#ifdef ENABLE_BACKEND_WEBGPU
    BACKEND_WEBGPU,
#endif
#ifdef DAWN_ENABLE_BACKEND_D3D12
    BACKEND_D3D12,
#endif
#ifdef DAWN_ENABLE_BACKEND_METAL
    BACKEND_METAL,
#endif
#ifdef DAWN_ENABLE_BACKEND_VULKAN
    BACKEND_VULKAN,
#endif
#ifdef DAWN_ENABLE_BACKEND_D3D11
    BACKEND_D3D11,
#endif
// #ifdef DAWN_ENABLE_BACKEND_DESKTOP_GL
//     BACKEND_OPENGL,
// #endif
#ifdef DAWN_ENABLE_BACKEND_OPENGLES
    BACKEND_OPENGLES,
#endif
#ifdef DAWN_ENABLE_BACKEND_NULL
    BACKEND_NULL,
#endif
};
#else
constexpr std::array<AuroraBackend, 0> PreferredBackendOrder{};
#endif

bool g_initialFrame = false;

// PSO port: a C++ exception that reaches std::terminate (or an abort) used to kill the process without a word
// in the run log. Print what() and the throwing thread's module+offset frames, flushed, then abort as before.
#include <exception>
#include <cstdio>
#include <cstdlib>
#ifdef _WIN32
#include <windows.h>
#endif
[[noreturn]] static void pso_terminate_handler() {
  std::fprintf(stdout, "  [aurora TERMINATE] uncaught C++ exception or terminate\n");
  try {
    if (auto ep = std::current_exception()) {
      std::rethrow_exception(ep);
    }
  } catch (const std::exception& e) {
    std::fprintf(stdout, "  [aurora TERMINATE] what(): %s\n", e.what());
  } catch (...) {
    std::fprintf(stdout, "  [aurora TERMINATE] non-std exception\n");
  }
#ifdef _WIN32
  void* frames[24];
  const USHORT n = CaptureStackBackTrace(0, 24, frames, nullptr);
  for (USHORT i = 0; i < n; ++i) {
    HMODULE mod = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       static_cast<LPCSTR>(frames[i]), &mod);
    char name[MAX_PATH] = "?";
    if (mod) {
      GetModuleFileNameA(mod, name, MAX_PATH);
    }
    std::fprintf(stdout, "  [aurora TERMINATE] #%u %s+0x%llX\n", i, name,
                 static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(frames[i]) -
                                                 reinterpret_cast<uintptr_t>(mod)));
  }
#endif
  std::fflush(nullptr);
  std::abort();
}

AuroraInfo initialize(int argc, char* argv[], const AuroraConfig& config) noexcept {
  std::set_terminate(pso_terminate_handler);
  g_config = config;
  Log.info("Aurora initializing");
  log_system_information();
  if (g_config.appName == nullptr) {
    g_config.appName = "Aurora";
  } else {
    g_config.appName = strdup(g_config.appName);
  }
  if (g_config.userPath == nullptr) {
    g_config.userPath = SDL_GetPrefPath(nullptr, g_config.appName);
  } else {
    g_config.userPath = strdup(g_config.userPath);
  }
  if (g_config.cachePath == nullptr) {
    g_config.cachePath = SDL_GetPrefPath(nullptr, g_config.appName);
  } else {
    g_config.cachePath = strdup(g_config.cachePath);
  }
  if (g_config.resourcesPath == nullptr) {
    g_config.resourcesPath = SDL_GetBasePath();
  } else {
    g_config.resourcesPath = strdup(g_config.resourcesPath);
  }
  if (g_config.msaa == 0) {
    g_config.msaa = 1;
  }
  if (g_config.maxTextureAnisotropy == 0) {
    g_config.maxTextureAnisotropy = 16;
  }
  AURORA_ASSERT(window::initialize(), "Error initializing window");

  g_sdlCustomEventsStart = SDL_RegisterEvents(2);
  AURORA_ASSERT(g_sdlCustomEventsStart, "Failed to allocate user events: {}", SDL_GetError());
  AURORA_ASSERT(window::initialize_event_watch(), "Error initializing SDL event watch");

#ifdef AURORA_ENABLE_GX
  /* Attempt to create a window using the calling application's desired backend */
  AuroraBackend selectedBackend = config.desiredBackend;
  bool windowCreated = false;
  /* Caelum (softwareRenderer != 0): the GPU backends (the desired one first), then a software adapter, never the Null
   * backend (the game cannot run on it). 2 = the player chose "Software": the software adapters first, the GPU
   * backends only if none of them works. Nothing at all: a message box, then the usual assert. */
  const uint8_t software = config.softwareRenderer;
  auto try_backend = [&](AuroraBackend backend, bool allowCpu, bool forceFallback) {
    selectedBackend = backend;
    if (!window::create_window(backend)) {
      return false;
    }
    if (webgpu::initialize(backend, allowCpu, forceFallback)) {
      return true;
    }
    window::destroy_window();
    return false;
  };
  auto try_gpu = [&]() {
    if (selectedBackend != BACKEND_AUTO && try_backend(selectedBackend, config.allowCpuAdapter, false)) {
      return true;
    }
    for (const auto backendType : PreferredBackendOrder) {
      if (software != 0 && backendType == BACKEND_NULL) {
        continue;
      }
      if (try_backend(backendType, config.allowCpuAdapter, false)) {
        return true;
      }
    }
    return false;
  };
  auto try_software = [&]() {
    constexpr std::array<AuroraBackend, 0
#ifdef DAWN_ENABLE_BACKEND_D3D11
                                            + 1
#endif
#ifdef DAWN_ENABLE_BACKEND_D3D12
                                            + 1
#endif
#ifdef DAWN_ENABLE_BACKEND_VULKAN
                                            + 1
#endif
                         >
        SoftwareOrder{
#ifdef DAWN_ENABLE_BACKEND_D3D11
            BACKEND_D3D11,   // WARP: the D3D11 one is the most complete and fastest
#endif
#ifdef DAWN_ENABLE_BACKEND_D3D12
            BACKEND_D3D12,   // WARP for D3D12
#endif
#ifdef DAWN_ENABLE_BACKEND_VULKAN
            BACKEND_VULKAN,  // the Vulkan loader's CPU device: lavapipe (Mesa) or SwiftShader
#endif
        };
    for (const auto backendType : SoftwareOrder) {
      if (try_backend(backendType, true, true)) {
        Log.warn("Using a software renderer (backend {})", static_cast<int>(backendType));
        return true;
      }
    }
    return false;
  };
  const AuroraBackend desired = selectedBackend;
  if (software == 2) {
#if defined(__linux__)
    caelum_prefer_lavapipe();   // webgpu/gpu.cpp: the Vulkan loader sees only lavapipe
#endif
    windowCreated = try_software();
    if (!windowCreated) {
      selectedBackend = desired;   // try_gpu starts with the desired backend again
      windowCreated = try_gpu();
    }
  } else {
    windowCreated = try_gpu();
    if (!windowCreated && software != 0) {
      windowCreated = try_software();
    }
  }
  if (!windowCreated && software != 0) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, config.appName ? config.appName : "Caelum",
                             "No graphics device could be started, not even the software renderer.\n"
                             "Please update your graphics driver.",
                             nullptr);
  }

  AURORA_ASSERT(windowCreated, "Error creating window: {}", SDL_GetError());

  // Initialize SDL_Renderer for ImGui when we can't use a Dawn backend
  if (webgpu::g_backendType == wgpu::BackendType::Null) {
    AURORA_ASSERT(window::create_renderer(), "Failed to initialize SDL renderer: {}", SDL_GetError());
  }
#else
  AuroraBackend selectedBackend = BACKEND_NULL;
  AURORA_ASSERT(window::create_window(BACKEND_NULL), "Error creating window: {}", SDL_GetError());
  AURORA_ASSERT(window::create_renderer(), "Failed to initialize SDL renderer: {}", SDL_GetError());
#endif

  window::show_window();
  thread::set_current({
      .name = "Main thread",
      .affinity = thread::Affinity::SharedCache,
  });

#ifdef AURORA_ENABLE_GX
  gfx::initialize();
  gx::fifo::init();
  imgui::create_context();
#endif
  const auto size = window::get_window_size();
  Log.info("Using framebuffer size {}x{} scale {}", size.fb_width, size.fb_height, size.scale);
#ifdef AURORA_ENABLE_GX
  if (g_config.imGuiInitCallback != nullptr) {
    g_config.imGuiInitCallback(&size);
  }
  imgui::initialize();
#endif

#ifdef AURORA_ENABLE_RMLUI
  rmlui::initialize(size);
#endif

  g_initialFrame = true;
  g_config.desiredBackend = selectedBackend;
  return {
      .backend = selectedBackend,
      .userPath = g_config.userPath,
      .cachePath = g_config.cachePath,
      .window = window::get_sdl_window(),
      .windowSize = size,
  };
}

void shutdown() noexcept {
#ifdef AURORA_ENABLE_GX
  gx::fifo::shutdown();
  gfx::render_worker::synchronize();
#ifdef AURORA_ENABLE_RMLUI
  rmlui::shutdown();
#endif
  imgui::shutdown();
  gfx::shutdown();
  webgpu::shutdown();
  gfx::pso_snapshot::wait_writes(); // Finish PNG I/O before the renderer DLL can unload.
#endif
  input::shutdown();
  window::shutdown();
}

const AuroraEvent* update() noexcept {
  ZoneScoped;
  if (g_initialFrame) {
    g_initialFrame = false;
    input::initialize();
  }
#ifdef AURORA_ENABLE_GX
  gx::update();
#endif
  return window::poll_events();
}

bool begin_frame() noexcept {
  ZoneScoped;
#ifdef AURORA_ENABLE_GX
  {
    if (!window::is_presentable()) {
      webgpu::release_surface();
      return false;
    }
    if (window::is_paused()) {
      return false;
    }
    if (!g_surface) {
      webgpu::refresh_surface(true);
      if (!g_surface) {
        return false;
      }
    }
  }

  imgui::new_frame(window::get_window_size());
  if (!gfx::begin_frame()) {
    return false;
  }
  gx::fifo::begin_frame();
  gfx::pso_post_aa::frame_begin();
  gx::pso_light_debug::frame_mark();   // PSO recomp: debug draw survey (gx/pso_light_debug.hpp)
  gfx::pso_snapshot::frame_begin();   // PSO recomp: Snapshot draw counter (gfx/pso_snapshot.cpp)
#endif
  return true;
}

void end_frame() noexcept {
  ZoneScoped;
  const bool presentBlack = g_presentBlack;
  g_presentBlack = false;
#ifdef AURORA_ENABLE_GX
  gx::fifo::drain();
  gx::fifo::pso_caster_flush();   // PSO recomp: contact shadows' caster map, before the scene effects
  gfx::pso_post_aa::frame_drawn();
  gfx::pso_snapshot::frame_drawn();   // PSO recomp: the snapshot frame's draws are done
  auto snapshotPath = gfx::pso_snapshot::take_frame_request();
  gx::fifo::end_frame();
  gx::texture::end_frame();
  gfx::finish();
  auto imguiDrawData = imgui::freeze();

  const auto& presentSource = webgpu::present_source();
  const auto viewport = webgpu::calculate_present_viewport(webgpu::g_graphicsConfig.surfaceConfiguration.width,
                                                           webgpu::g_graphicsConfig.surfaceConfiguration.height,
                                                           presentSource.size.width, presentSource.size.height);

  wgpu::BindGroup rmlBindGroup;
  bool rmlOverlay = false;
#if AURORA_ENABLE_RMLUI
  if (rmlui::is_initialized()) {
    auto rmlFrame = rmlui::record_frame(viewport);
    rmlBindGroup = std::move(rmlFrame.bindGroup);
    rmlOverlay = rmlFrame.overlay;
  }
#endif

  const auto latencySample = gfx::pso_latency::take();
  gfx::end_frame([rmlBindGroup = std::move(rmlBindGroup), rmlOverlay, viewport, presentBlack, latencySample,
                  snapshotPath = std::move(snapshotPath),
                  imguiDrawData = std::move(imguiDrawData)](
                     wgpu::CommandEncoder& encoder, std::vector<gfx::AfterSubmitCallback> afterSubmitCallbacks) {
    wgpu::Texture currentTexture;
    wgpu::TextureView currentView;
    auto surfaceStatus = wgpu::SurfaceGetCurrentTextureStatus::Error;
    {
      window::SurfaceLock surfaceLock;
      if (window::is_presentable() && g_surface) {
        ZoneScopedN("Acquire texture");
        wgpu::SurfaceTexture surfaceTexture;
        g_surface.GetCurrentTexture(&surfaceTexture);
        surfaceStatus = surfaceTexture.status;
        if (surfaceStatus == wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal) {
          currentTexture = std::move(surfaceTexture.texture);
          currentView = currentTexture.CreateView();
        }
      }
    }

    const bool canPresent = currentTexture && currentView;
    // Capture the same final game texture that is presented, with this frame's
    // live tonemap/exposure/gamma/contrast applied exactly once, before host UI.
    const webgpu::TextureWithSampler* gamePicture = nullptr;
    if (!snapshotPath.path.empty() || (canPresent && (!rmlBindGroup || rmlOverlay))) {
      const auto& resampledSource = webgpu::resample_present_source(encoder, viewport);
      gamePicture = &(gfx::pso_post_aa::tonemap_at_present()   // "3D Only": mapped inside the frame instead
          ? gfx::pso_post_aa::run_tonemap(encoder, resampledSource) : resampledSource);
    }
    auto snapshotAfterSubmit = gamePicture
        ? gfx::pso_snapshot::encode(encoder, *gamePicture, snapshotPath) : std::function<void()>{};
    if (canPresent) {
      wgpu::BindGroup presentBindGroup;
      if (rmlBindGroup && !rmlOverlay) {
        presentBindGroup = rmlBindGroup;
      } else {
        presentBindGroup = webgpu::create_copy_bind_group(*gamePicture);
      }
      {
        const std::array attachments{
            wgpu::RenderPassColorAttachment{
                .view = currentView,
                .loadOp = wgpu::LoadOp::Clear,
                .storeOp = wgpu::StoreOp::Store,
            },
        };
        const wgpu::RenderPassDescriptor renderPassDescriptor{
            .label = "EFB copy render pass",
            .colorAttachmentCount = attachments.size(),
            .colorAttachments = attachments.data(),
            .timestampWrites = webgpu::gpu_prof::pass_writes("Present blit"),
        };
        const auto pass = encoder.BeginRenderPass(&renderPassDescriptor);
        // Copy EFB -> XFB (swapchain)
        pass.SetPipeline(webgpu::g_CopyPipeline);
        pass.SetBindGroup(0, presentBindGroup, 0, nullptr);
        set_present_viewport(pass, viewport, webgpu::g_graphicsConfig.surfaceConfiguration.width,
                             webgpu::g_graphicsConfig.surfaceConfiguration.height);

        pass.Draw(3);
        if (rmlBindGroup && rmlOverlay) {
          pass.SetPipeline(webgpu::g_CopyPremultipliedAlphaPipeline);
          pass.SetBindGroup(0, rmlBindGroup, 0, nullptr);
          pass.Draw(3);
        }
        pass.End();
      }
      {
        const std::array attachments{
            wgpu::RenderPassColorAttachment{
                .view = currentView,
                .loadOp = wgpu::LoadOp::Load,
                .storeOp = wgpu::StoreOp::Store,
            },
        };
        const wgpu::RenderPassDescriptor renderPassDescriptor{
            .label = "ImGui render pass",
            .colorAttachmentCount = attachments.size(),
            .colorAttachments = attachments.data(),
            .timestampWrites = webgpu::gpu_prof::pass_writes("ImGui"),
        };
        const auto pass = encoder.BeginRenderPass(&renderPassDescriptor);
        pass.SetViewport(0.f, 0.f, static_cast<float>(webgpu::g_graphicsConfig.surfaceConfiguration.width),
                         static_cast<float>(webgpu::g_graphicsConfig.surfaceConfiguration.height), 0.f, 1.f);
        imgui::render(pass, imguiDrawData);
        pass.End();
      }
    } else {
      Log.info("Skipping present; window not presentable");
    }
    if (canPresent && presentBlack) {
      /* Clear the entire native surface after compositing. Game FIFO, EFB copies,
       * resources and GPU state still execute normally; the next frame is intact. */
      const wgpu::RenderPassColorAttachment attachment{
          .view = currentView,
          .loadOp = wgpu::LoadOp::Clear,
          .storeOp = wgpu::StoreOp::Store,
          .clearValue = {0., 0., 0., 1.},
      };
      const wgpu::RenderPassDescriptor descriptor{
          .label = "Skipped prompt blackout",
          .colorAttachmentCount = 1,
          .colorAttachments = &attachment,
      };
      auto pass = encoder.BeginRenderPass(&descriptor);
      pass.End();
    }
    webgpu::gpu_prof::frame_end(encoder);
    const wgpu::CommandBufferDescriptor cmdBufDescriptor{.label = "Redraw command buffer"};
    const auto buffer = encoder.Finish(&cmdBufDescriptor);
    {
      ZoneScopedN("Queue Submit");
      g_queue.Submit(1, &buffer);
    }
    webgpu::gpu_prof::after_submit();
    if (snapshotAfterSubmit) snapshotAfterSubmit();
    if (canPresent && g_surface) {
      ZoneScopedN("Present");
      wgpu::ConvertibleStatus status = wgpu::Status::Error;
      {
        window::SurfaceLock surfaceLock;
        if (window::is_presentable()) {
          status = g_surface.Present();
        }
      }
      if (status) {
        gfx::after_present();
        gfx::pso_latency::presented(latencySample);
      } else {
        Log.warn("Surface present failed");
        webgpu::release_surface();
      }
    } else if (g_surface) {
      switch (surfaceStatus) {
      case wgpu::SurfaceGetCurrentTextureStatus::Timeout:
        Log.warn("Surface texture acquisition timed out");
        break;
      case wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal:
      case wgpu::SurfaceGetCurrentTextureStatus::Outdated:
        Log.info("Surface texture is {}, reconfiguring swapchain", magic_enum::enum_name(surfaceStatus));
        window::push_custom_event(window::CustomEvent::RefreshSurface);
        break;
      case wgpu::SurfaceGetCurrentTextureStatus::Lost:
        Log.warn("Surface texture is {}, releasing surface", magic_enum::enum_name(surfaceStatus));
        webgpu::release_surface();
        break;
      case wgpu::SurfaceGetCurrentTextureStatus::Error:
        Log.warn("Surface texture is {}, dropping surface", magic_enum::enum_name(surfaceStatus));
        g_surface = {};
        break;
      default:
        if (!window::is_presentable()) {
          webgpu::release_surface();
        } else {
          Log.error("Failed to get surface texture: {}", magic_enum::enum_name(surfaceStatus));
        }
        break;
      }
    }
    for (auto& callback : afterSubmitCallbacks) {
      if (callback) {
        callback();
      }
    }
    gfx::after_submit();

    TracyPlotConfig("aurora: lastVertSize", tracy::PlotFormatType::Memory, false, true, 0);
    TracyPlotConfig("aurora: lastUniformSize", tracy::PlotFormatType::Memory, false, true, 0);
    TracyPlotConfig("aurora: lastIndexSize", tracy::PlotFormatType::Memory, false, true, 0);
    TracyPlotConfig("aurora: lastStorageSize", tracy::PlotFormatType::Memory, false, true, 0);
    TracyPlotConfig("aurora: lastTextureUploadSize", tracy::PlotFormatType::Memory, false, true, 0);

    const auto& stats = gfx::detail::resources().stats;
    TracyPlot("aurora: queuedPipelines", static_cast<int64_t>(stats.queuedPipelines));
    TracyPlot("aurora: createdPipelines", static_cast<int64_t>(stats.createdPipelines));
    TracyPlot("aurora: drawCallCount", static_cast<int64_t>(stats.drawCallCount));
    TracyPlot("aurora: mergedDrawCallCount", static_cast<int64_t>(stats.mergedDrawCallCount));
    TracyPlot("aurora: lastVertSize", static_cast<int64_t>(stats.lastVertSize));
    TracyPlot("aurora: lastUniformSize", static_cast<int64_t>(stats.lastUniformSize));
    TracyPlot("aurora: lastIndexSize", static_cast<int64_t>(stats.lastIndexSize));
    TracyPlot("aurora: lastStorageSize", static_cast<int64_t>(stats.lastStorageSize));
    TracyPlot("aurora: lastTextureUploadSize", static_cast<int64_t>(stats.lastTextureUploadSize));
  });

#endif
}
} // namespace
} // namespace aurora

// C API bindings
AuroraInfo aurora_initialize(int argc, char* argv[], const AuroraConfig* config) {
  return aurora::initialize(argc, argv, *config);
}
void aurora_shutdown() { aurora::shutdown(); }
const AuroraEvent* aurora_update() { return aurora::update(); }
bool aurora_begin_frame() { return aurora::begin_frame(); }
void aurora_end_frame() { aurora::end_frame(); }
void aurora_end_frame_black() { aurora::g_presentBlack = true; aurora::end_frame(); }
AuroraBackend aurora_get_backend() { return aurora::g_config.desiredBackend; }
const AuroraBackend* aurora_get_available_backends(size_t* count) {
  if (count != nullptr) {
    *count = aurora::PreferredBackendOrder.size();
  }
  return aurora::PreferredBackendOrder.data();
}
void aurora_set_log_level(AuroraLogLevel level) { aurora::g_config.logLevel = level; }
void aurora_set_pause_on_focus_lost(bool value) { aurora::g_config.pauseOnFocusLost = value; }
void aurora_set_background_input(bool value) {
  aurora::g_config.allowJoystickBackgroundEvents = value;
  aurora::window::set_background_input(value);
}
void aurora_set_resampler(AuroraSampler sampler) {
#ifdef AURORA_ENABLE_GX
  aurora::webgpu::set_resampler(sampler);
#else
  (void)sampler;
#endif
}
void aurora_set_timescale(float scale) { aurora::time::set_scale(scale); }
float aurora_get_timescale() { return aurora::time::scale(); }

// PSO recomp patch (debug Inspect): where the game picture is presented, as fractions of the window surface
// (left, top, width, height in 0..1), so window coordinates can be mapped to the game's 640x480 units.
extern "C" void aurora_pso_present_rect(float out[4]) {
#ifdef AURORA_ENABLE_GX
  const auto sw = aurora::webgpu::g_graphicsConfig.surfaceConfiguration.width;
  const auto sh = aurora::webgpu::g_graphicsConfig.surfaceConfiguration.height;
  const auto& src = aurora::webgpu::present_source();
  const auto v = aurora::webgpu::calculate_present_viewport(sw, sh, src.size.width, src.size.height);
  if (sw && sh && v.width > 0 && v.height > 0) {
    out[0] = v.left / sw; out[1] = v.top / sh; out[2] = v.width / sw; out[3] = v.height / sh;
    return;
  }
#endif
  out[0] = 0.f; out[1] = 0.f; out[2] = 1.f; out[3] = 1.f;
}

// PSO recomp patch (widescreen): on/off from pso_gfx.dll, and the current clip-X factor (1 = none) for Inspect
extern "C" void aurora_pso_latency_frame(const double* values) {
#ifdef AURORA_ENABLE_GX
  aurora::gfx::pso_latency::set(values);
#else
  (void)values;
#endif
}
// PSO recomp (gx/pso_light_debug.hpp): debug view and the one-frame draw survey for the Debug window's Render tab.
// aurora_pso_light_survey: request = 1 starts one; returns 0 idle, 1 pending, 2 ready. _take copies the JSON body
// (truncated to cap - 1) and returns its full length.
extern "C" void aurora_pso_debug_view(int view) {
#ifdef AURORA_ENABLE_GX
  using namespace aurora::gx;
  pso_light_debug::g_view = view > 0 && view < pso_light_debug::ViewCount ? view : 0;
#else
  (void)view;
#endif
}
extern "C" int aurora_pso_light_survey(int request) {
#ifdef AURORA_ENABLE_GX
  auto& state = aurora::gx::pso_light_debug::g_state;
  int idle = 0;
  if (request) state.compare_exchange_strong(idle, 1);
  const int s = state.load();
  return s == 0 ? 0 : s == 3 ? 2 : 1;
#else
  (void)request;
  return 0;
#endif
}
extern "C" int aurora_pso_light_survey_take(char* out, int cap) {
#ifdef AURORA_ENABLE_GX
  if (aurora::gx::pso_light_debug::g_state.load() != 3) return 0;
  const std::string text = aurora::gx::pso_light_debug::take_json();
  if (out && cap > 0) {
    const size_t limit = static_cast<size_t>(cap - 1);
    const size_t n = text.size() < limit ? text.size() : limit;
    std::memcpy(out, text.data(), n);
    out[n] = 0;
  }
  return static_cast<int>(text.size());
#else
  (void)out; (void)cap;
  return 0;
#endif
}
extern "C" void aurora_pso_set_widescreen(int on) {
#ifdef AURORA_ENABLE_GX
  aurora::gx::g_psoWidescreen = on != 0;
  aurora::gx::g_gxState.dirty |= aurora::gx::DirtyUniform;
#else
  (void)on;
#endif
}
extern "C" float aurora_pso_wide_screen_factor_impl() noexcept;
extern "C" float aurora_pso_wide_factor(void) {   /* share of the window the game's 640 spans (Inspect mapping) */
#ifdef AURORA_ENABLE_GX
  return aurora_pso_wide_screen_factor_impl();
#else
  return 1.f;
#endif
}
