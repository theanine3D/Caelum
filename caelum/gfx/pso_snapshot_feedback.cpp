// Successful saves cross from the PNG worker to the UI thread here. No state is persisted.
// part of pso_gfx.dll (via caelum_snapshots): pso_gfx_data_dir is our own export, not an import. MSVC let the
// dllimport through (LNK4217); MinGW ld does not ("undefined reference to __imp_pso_gfx_data_dir").
#define PSO_GFX_BUILD
#include "pso_snapshot_feedback.h"
#include "pso_gfx.h"
#include <SDL3/SDL.h>
#include <aurora/rmlui.hpp>
#include "../../aurora-source/lib/gfx/pso_snapshot.hpp"
#include <algorithm>
#include <chrono>
#include <ctime>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <span>
#include <vector>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#endif

namespace snapshot_feedback {
namespace {
struct Saved {
  std::string path;
  std::vector<uint8_t> rgba;
  unsigned width{}, height{};
  uint64_t serial{};
};
std::mutex mutex;
std::deque<Saved> pending;
bool accepting = false;
std::string lastPath;
uint64_t lastSerial = 0;
std::vector<std::byte> thumbnail;
std::mutex thumbnailMutex;
unsigned thumbWidth = 0, thumbHeight = 0;
SDL_AudioStream* sound = nullptr;
bool ownsAudio = false;
unsigned savedCount = 0, soundCount = 0, clipboardCount = 0;
Saved clipboardRetry;
unsigned clipboardAttempts = 0;
alignas(2) const uint8_t soundPcm[] = {
#include "sfx_snapshot_pcm.inc"
};

std::filesystem::path folder() {
  if (const char* e = std::getenv("PSO_SNAPSHOT_TEST"); e && *e)   // test runs: their own folder (PSO_SNAPSHOT_DIR)
    if (const char* d = std::getenv("PSO_SNAPSHOT_DIR"); d && *d) return std::filesystem::u8path(d);
  const char* base = pso_gfx_data_dir();   // the exe folder, or the data folder (--data / RecompLauncher)
  return (base && base[0] ? std::filesystem::u8path(base) : std::filesystem::current_path()) / "snapshots";
}
std::string utf8(const std::filesystem::path& p) {
  const auto s = p.u8string(); return {reinterpret_cast<const char*>(s.data()), s.size()};
}
bool platform_open(const std::filesystem::path& path) {
#ifdef _WIN32
  return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr,L"open",path.c_str(),nullptr,nullptr,SW_SHOWNORMAL)) > 32;
#else
  // Percent-encode the file URL; spaces, #, %, quotes and non-ASCII bytes are data.
  const auto raw = utf8(std::filesystem::absolute(path));
  std::string url = "file://";
  for (unsigned char c : raw) {
    if ((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='/'||c=='-'||c=='_'||c=='.'||c=='~') url+=char(c);
    else { char encoded[4]; std::snprintf(encoded,sizeof encoded,"%%%02X",c); url+=encoded; }
  }
  return SDL_OpenURL(url.c_str());
#endif
}
auto openPath = platform_open;

void saved(const char* path, const uint8_t* rgba, unsigned w, unsigned h, uint64_t serial) {
  std::lock_guard lock{mutex};
  if (!accepting) return;
  pending.push_back({path,{rgba,rgba+size_t(w)*h*4},w,h,serial});
}

bool copy_image(const Saved& image) {
#ifdef _WIN32
  HWND owner=nullptr; int count=0;
  if (SDL_Window** windows=SDL_GetWindows(&count)) {
    if(count)owner=static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(windows[0]),SDL_PROP_WINDOW_WIN32_HWND_POINTER,nullptr));
    SDL_free(windows);
  }
  if (!owner || !OpenClipboard(owner)) return false;
  const size_t stride = (size_t(image.width)*3+3)&~size_t(3);
  HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE|GMEM_ZEROINIT,sizeof(BITMAPINFOHEADER)+stride*image.height);
  if (!memory) { CloseClipboard(); return false; }
  auto* header = static_cast<BITMAPINFOHEADER*>(GlobalLock(memory));
  if (!header) { GlobalFree(memory); CloseClipboard(); return false; }
  header->biSize=sizeof *header; header->biWidth=LONG(image.width); header->biHeight=LONG(image.height);
  header->biPlanes=1; header->biBitCount=24; header->biCompression=BI_RGB;
  auto* pixels = reinterpret_cast<uint8_t*>(header+1);
  for(unsigned y=0;y<image.height;++y) for(unsigned x=0;x<image.width;++x) {
    const auto* src=&image.rgba[(size_t(y)*image.width+x)*4];
    auto* dst=pixels+size_t(image.height-1-y)*stride+size_t(x)*3;
    dst[0]=src[2];dst[1]=src[1];dst[2]=src[0];
  }
  GlobalUnlock(memory);
  const bool ok=EmptyClipboard() && SetClipboardData(CF_DIB,memory)!=nullptr;
  CloseClipboard();
  if(!ok)GlobalFree(memory); // Successful SetClipboardData transfers ownership to Windows.
  return ok;
#else
  std::ifstream file(std::filesystem::u8path(image.path),std::ios::binary);
  auto* png=new std::vector<uint8_t>(std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>());
  if(png->empty()){delete png;return false;}
  const char* types[] = {"image/png"};
  const bool ok=SDL_SetClipboardData([](void* data,const char*,size_t* size)->const void* {
    auto* bytes=static_cast<std::vector<uint8_t>*>(data);*size=bytes->size();return bytes->data();
  },[](void* data){delete static_cast<std::vector<uint8_t>*>(data);},png,types,1);
  if(!ok)delete png;
  return ok;
#endif
}
void play(float gain) {
  if (!sound) {
    if(!SDL_WasInit(SDL_INIT_AUDIO)) {
      if(!SDL_InitSubSystem(SDL_INIT_AUDIO))return;
      ownsAudio=true;
    }
    const SDL_AudioSpec spec{SDL_AUDIO_S16LE,2,44100};
    sound=SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&spec,nullptr,nullptr);
  }
  if(!sound)return;
  SDL_SetAudioStreamGain(sound,std::clamp(gain,0.f,1.f));
  SDL_ClearAudioStream(sound);
  if(SDL_PutAudioStreamData(sound,soundPcm,sizeof soundPcm) && SDL_FlushAudioStream(sound) && SDL_ResumeAudioStreamDevice(sound))++soundCount;
}
void make_thumbnail(const Saved& image) {
  std::lock_guard lock{thumbnailMutex};
  const float scale=std::min(1.f,std::min(320.f/image.width,180.f/image.height));
  thumbWidth=std::max(1u,unsigned(image.width*scale));thumbHeight=std::max(1u,unsigned(image.height*scale));
  thumbnail.resize(size_t(thumbWidth)*thumbHeight*4);
  for(unsigned y=0;y<thumbHeight;++y)for(unsigned x=0;x<thumbWidth;++x) {
    const auto* src=&image.rgba[(size_t(y)*image.height/thumbHeight*image.width+size_t(x)*image.width/thumbWidth)*4];
    auto* dst=reinterpret_cast<uint8_t*>(thumbnail.data())+(size_t(y)*thumbWidth+x)*4;
    std::copy_n(src,3,dst);dst[3]=255;
  }
}
} // namespace
} // namespace snapshot_feedback

using namespace snapshot_feedback;
extern "C" void pso_snapshot_feedback_init() {
  {std::lock_guard lock{mutex};accepting=true;pending.clear();}
  lastPath.clear();lastSerial=0;
  {std::lock_guard lock{thumbnailMutex};thumbnail.clear();thumbWidth=thumbHeight=0;}
  clipboardRetry={};clipboardAttempts=0;savedCount=soundCount=clipboardCount=0;
  aurora_pso_snapshot_set_saved_callback(saved);
  aurora::rmlui::register_texture_provider("snapshot",[](std::string_view)->std::optional<aurora::rmlui::RuntimeTexture>{
    std::lock_guard lock{thumbnailMutex};
    if(thumbnail.empty())return {};
    // The render interface consumes the span immediately; a per-thread copy also
    // keeps it valid if the UI accepts another snapshot while textures upload.
    thread_local std::vector<std::byte> upload;
    upload=thumbnail;
    return aurora::rmlui::RuntimeTexture{thumbWidth,thumbHeight,upload,false,false};
  });
}
extern "C" void pso_snapshot_feedback_tick(float gain) {
  std::deque<Saved> completed;
  {std::lock_guard lock{mutex};completed.swap(pending);}
  for(auto& image:completed) {
    ++savedCount;play(gain);
    // GPU callbacks / PNG compression may finish out of order: retain the newest capture.
    if(image.serial<=lastSerial)continue;
    lastSerial=image.serial;lastPath=image.path;make_thumbnail(image);
    if(!std::getenv("PSO_SNAPSHOT_TEST")){clipboardRetry=std::move(image);clipboardAttempts=120;}   // test runs never touch the clipboard
  }
  if(clipboardAttempts) {
    if(copy_image(clipboardRetry)){++clipboardCount;clipboardAttempts=0;clipboardRetry={};}
    else if(!--clipboardAttempts){std::fprintf(stdout,"  [snapshot] clipboard unavailable\n");clipboardRetry={};}
  }
}
extern "C" const char* pso_snapshot_next_path() {
  static std::string path;
  static unsigned counter=0;
  std::error_code ec;const auto dir=folder();std::filesystem::create_directories(dir,ec);
  if(ec){path.clear();return path.c_str();}
  const auto now=std::chrono::system_clock::now();
  const auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
  const time_t time=std::chrono::system_clock::to_time_t(now);std::tm t{};
#ifdef _WIN32
  localtime_s(&t,&time);
#else
  localtime_r(&time,&t);
#endif
  char name[100];std::snprintf(name,sizeof name,"pso3_%04d%02d%02d_%02d%02d%02d_%03d_%u.png",t.tm_year+1900,t.tm_mon+1,t.tm_mday,t.tm_hour,t.tm_min,t.tm_sec,int(ms%1000),++counter);
  path=utf8(dir/name);return path.c_str();
}
extern "C" const char* pso_snapshot_last_path() { return lastPath.c_str(); }
extern "C" unsigned long long pso_snapshot_last_revision() { return lastSerial; }
extern "C" float pso_snapshot_last_aspect() { return thumbHeight ? float(thumbWidth)/thumbHeight : 1.f; }
extern "C" int pso_snapshot_open_last() {
  std::error_code ec;
  return !lastPath.empty() && std::filesystem::is_regular_file(std::filesystem::u8path(lastPath),ec) && openPath(std::filesystem::u8path(lastPath));
}
extern "C" int pso_snapshot_open_folder() {
  std::error_code ec;const auto dir=folder();std::filesystem::create_directories(dir,ec);
  return !ec && openPath(dir);
}
extern "C" void pso_snapshot_feedback_shutdown() {
  aurora_pso_snapshot_set_saved_callback(nullptr);
  {std::lock_guard lock{mutex};accepting=false;pending.clear();}
  if(sound)SDL_DestroyAudioStream(sound);sound=nullptr;
  if(ownsAudio)SDL_QuitSubSystem(SDL_INIT_AUDIO);ownsAudio=false;
  aurora::rmlui::unregister_texture_provider("snapshot");
  lastPath.clear();lastSerial=0;
  {std::lock_guard lock{thumbnailMutex};thumbnail.clear();}
  clipboardRetry={};clipboardAttempts=0;
}
