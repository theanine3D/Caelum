// PSO recomp patch: "Snapshot" - a PNG of the 3D scene without the 2D interface (the original game's snapshot
// feature saved a UI-free picture to the memory card; on the PC it goes to snapshots/ next to the exe).
//
// Flow: aurora_pso_snapshot_request(path) arms it. The next frame's FIFO is drained with g_psoSnapHide2D set, so
// command_processor.cpp's draw_prim skips every orthographic (2D) draw except whole-screen copies of the picture
// drawn back (blur, water). At the end of that frame the picture (resampled to the window size, as shown) is copied
// through the same Cinematic Tonemapping pass used for presentation, then into a readback buffer,
// mapped after submit and written as PNG on a worker thread.
// aurora_pso_last_persp_draws() = the perspective (3D) draws of the last frame: the caller uses it to refuse a
// snapshot where there is no 3D scene (title screen, menus).
#include "pso_snapshot.hpp"

#include "../webgpu/gpu.hpp"

#include <png.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <filesystem>
#include <future>
#include <chrono>

namespace aurora::gfx::pso_snapshot {
using webgpu::g_device;

std::atomic<bool> g_debugHide2D{false};
std::atomic<bool> g_hide2D{false};
static std::atomic<unsigned> s_persp{0}, s_lastPersp{0};
static std::mutex s_mutex;
static Request s_frameRequest;
static uint64_t s_serial;
static std::atomic<PsoSnapshotSaved> s_saved{nullptr};
static std::mutex s_jobsMutex;
static std::vector<std::future<void>> s_jobs;


void save_rgba(Request request, std::vector<uint8_t> rgba, uint32_t w, uint32_t h) {
  const std::string& path = request.path;
  if (!w || !h || rgba.size() != static_cast<size_t>(w) * h * 4) return;
  const auto file = std::filesystem::u8path(path);
#ifdef _WIN32
  FILE* f = _wfopen(file.c_str(), L"wb");
#else
  FILE* f = std::fopen(path.c_str(), "wb");
#endif
  if (!f) {
    std::fprintf(stdout, "  [snapshot] cannot write %s\n", path.c_str());
    std::fflush(stdout);
    return;
  }
  png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
  png_infop info = png ? png_create_info_struct(png) : nullptr;
  std::vector<uint8_t> row(static_cast<size_t>(w) * 3);
  if (!png || !info || setjmp(png_jmpbuf(png))) {
    png_destroy_write_struct(&png, &info);
    std::fclose(f);
    std::error_code ec; std::filesystem::remove(file, ec);
    return;
  }
  png_init_io(png, f);
  png_set_IHDR(png, info, w, h, 8, PNG_COLOR_TYPE_RGB, PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT,
               PNG_FILTER_TYPE_DEFAULT);
  png_write_info(png, info);
  for (uint32_t y = 0; y < h; ++y) {
    const uint8_t* s = rgba.data() + static_cast<size_t>(y) * w * 4;
    for (uint32_t x = 0; x < w; ++x) {
      row[x * 3] = s[x * 4];
      row[x * 3 + 1] = s[x * 4 + 1];
      row[x * 3 + 2] = s[x * 4 + 2];
    }
    png_write_row(png, row.data());
  }
  png_write_end(png, nullptr);
  png_destroy_write_struct(&png, &info);
  const bool written = std::ferror(f) == 0;
  if (std::fclose(f) != 0 || !written) {
    std::error_code ec; std::filesystem::remove(file, ec);
    std::fprintf(stdout, "  [snapshot] write failed %s\n", path.c_str());
    return;
  }
  std::fprintf(stdout, "  [snapshot] saved %s (%ux%u)\n", path.c_str(), w, h);
  std::fflush(stdout);
  if (const auto callback = s_saved.load()) callback(path.c_str(), rgba.data(), w, h, request.serial);
}

void wait_writes() {
  std::vector<std::future<void>> jobs;
  { std::lock_guard lock{s_jobsMutex}; jobs.swap(s_jobs); }
  for (auto& job : jobs) job.wait();
}

static std::atomic<unsigned> s_hidden{0}, s_total{0};

void frame_begin() noexcept {   // aurora begin_frame: a new frame's draws are counted
  s_persp = 0;
  s_hidden = 0;
  s_total = 0;
}

void frame_drawn() noexcept {   // after the drain: the frame's draws are known
  s_lastPersp = s_persp.load();
  if (g_hide2D) {
    std::fprintf(stdout, "  [snapshot] frame: %u draws, %u 3D, %u 2D left out\n", s_total.load(), s_persp.load(),
                 s_hidden.load());
    std::fflush(stdout);
  }
  g_hide2D = false;
}

void count_draw(bool perspective) noexcept {
  s_total.fetch_add(1, std::memory_order_relaxed);
  if (perspective) s_persp.fetch_add(1, std::memory_order_relaxed);
}

void count_hidden() noexcept { s_hidden.fetch_add(1, std::memory_order_relaxed); }

Request take_frame_request() {
  std::lock_guard lock{s_mutex};
  Request request;
  std::swap(request, s_frameRequest);
  return request;
}

std::function<void()> encode(const wgpu::CommandEncoder& encoder, const webgpu::TextureWithSampler& src,
                             const Request& request) {
  if (request.path.empty()) return {};
  if (!src.texture || src.size.width == 0 || src.size.height == 0) return {};
  const uint32_t w = src.size.width, h = src.size.height, bpr = (w * 4 + 255u) & ~255u;
  const bool bgra = src.format == wgpu::TextureFormat::BGRA8Unorm || src.format == wgpu::TextureFormat::BGRA8UnormSrgb;
  const wgpu::BufferDescriptor desc{
      .label = "Snapshot readback",
      .usage = wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst,
      .size = static_cast<uint64_t>(bpr) * h,
  };
  wgpu::Buffer buf = g_device.CreateBuffer(&desc);
  const wgpu::TexelCopyTextureInfo from{.texture = src.texture};
  const wgpu::TexelCopyBufferInfo to{.layout = {.offset = 0, .bytesPerRow = bpr, .rowsPerImage = h}, .buffer = buf};
  const wgpu::Extent3D size{w, h, 1};
  encoder.CopyTextureToBuffer(&from, &to, &size);
  return [buf, request, w, h, bpr, bgra] {
  buf.MapAsync(wgpu::MapMode::Read, 0, static_cast<uint64_t>(bpr) * h, wgpu::CallbackMode::AllowSpontaneous,
               [buf, request, w, h, bpr, bgra](wgpu::MapAsyncStatus status, wgpu::StringView) {
                 if (status != wgpu::MapAsyncStatus::Success) return;
                 const auto* p = static_cast<const uint8_t*>(buf.GetConstMappedRange(0, static_cast<size_t>(bpr) * h));
                 if (!p) { buf.Unmap(); return; }
                 std::vector<uint8_t> rgba(static_cast<size_t>(w) * h * 4);
                 for (uint32_t y = 0; p && y < h; ++y) {
                   std::memcpy(rgba.data() + static_cast<size_t>(y) * w * 4, p + static_cast<size_t>(y) * bpr,
                               static_cast<size_t>(w) * 4);
                   if (bgra)
                     for (uint32_t x = 0; x < w; ++x) std::swap(rgba[(y * w + x) * 4], rgba[(y * w + x) * 4 + 2]);
                 }
                 buf.Unmap();
                 std::lock_guard lock{s_jobsMutex};
                 std::erase_if(s_jobs, [](auto& job) { return job.wait_for(std::chrono::seconds(0)) == std::future_status::ready; });
                 s_jobs.push_back(std::async(std::launch::async, save_rgba, request, std::move(rgba), w, h));
               });
  };
}
} // namespace aurora::gfx::pso_snapshot

using namespace aurora::gfx;

// call between aurora_begin_frame and the frame's FIFO: the FIFO is processed on a worker thread while it is written,
// so the 2D draws of THIS frame are skipped and this frame is saved
extern "C" void aurora_pso_snapshot_request(const char* path) {
  std::lock_guard lock{pso_snapshot::s_mutex};
  pso_snapshot::s_frameRequest = {path ? path : "", ++pso_snapshot::s_serial};
  // Test captures can retain the whole final image for deterministic GPU A/B.
  pso_snapshot::g_hide2D = !pso_snapshot::s_frameRequest.path.empty() && std::getenv("PSO_SNAPSHOT_FULL") == nullptr;
}
extern "C" void aurora_pso_snapshot_set_saved_callback(PsoSnapshotSaved callback) { pso_snapshot::s_saved.store(callback); }
extern "C" void aurora_pso_debug_hide_ui(int hidden) { pso_snapshot::g_debugHide2D.store(hidden != 0); }
extern "C" unsigned aurora_pso_last_persp_draws(void) { return pso_snapshot::s_lastPersp.load(); }
