// Dolphin-compatible PNG dumps. Naming: VideoCommon/TextureInfo.cpp::CalculateTextureName;
// suffixes/deduplication: VideoCommon/TextureUtils.cpp; both mip/base defaults are enabled.
#include "pso_texture_dump.hpp"
#include "texture_convert.hpp"
#include <SDL3/SDL.h>
#include <fmt/format.h>
#include <xxhash.h>
#include <png.h>
#include <algorithm>
#include <atomic>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <unordered_set>
#include <vector>

namespace aurora::gfx::pso_texture_dump {
namespace {
std::atomic<bool> enabled{false};
std::unordered_set<std::string> dumped; // FIFO-thread owned; no I/O/decoding when disabled.

bool write_png(const std::filesystem::path& path, unsigned w, unsigned h, const uint8_t* rgba) {
#ifdef _WIN32
  FILE* file=_wfopen(path.c_str(),L"wb");
#else
  FILE* file=std::fopen(path.c_str(),"wb");
#endif
  if(!file)return false;
  auto* png=png_create_write_struct(PNG_LIBPNG_VER_STRING,nullptr,nullptr,nullptr);
  auto* info=png?png_create_info_struct(png):nullptr;
  if(!png||!info||setjmp(png_jmpbuf(png))) {
    png_destroy_write_struct(&png,&info);std::fclose(file);
    std::error_code ec;std::filesystem::remove(path,ec);return false;
  }
  png_init_io(png,file);png_set_compression_level(png,6);
  png_set_IHDR(png,info,w,h,8,PNG_COLOR_TYPE_RGBA,PNG_INTERLACE_NONE,PNG_COMPRESSION_TYPE_DEFAULT,PNG_FILTER_TYPE_DEFAULT);
  png_write_info(png,info);
  for(unsigned y=0;y<h;++y)png_write_row(png,const_cast<png_bytep>(rgba+size_t(y)*w*4));
  png_write_end(png,nullptr);png_destroy_write_struct(&png,&info);
  const bool ok=std::ferror(file)==0;const bool closed=std::fclose(file)==0;
  if(!ok||!closed){std::error_code ec;std::filesystem::remove(path,ec);return false;}
  return true;
}
}
void loaded(const GXTexObj_& obj, const GXTlutObj_* tlut) {
  if(!enabled.load(std::memory_order_relaxed)||!obj.has_data()||!obj.width()||!obj.height())return;
  // Host-created/replacement textures have no Dolphin GameCube format identity.
  const auto format=obj.format();
  switch(format){case GX_TF_I4:case GX_TF_I8:case GX_TF_IA4:case GX_TF_IA8:
    case GX_TF_RGB565:case GX_TF_RGB5A3:case GX_TF_RGBA8:case GX_TF_C4:case GX_TF_C8:
    case GX_TF_C14X2:case GX_TF_CMPR:break;default:return;}
  const auto w=obj.width(),h=obj.height();
  const auto baseBytes=GXGetTexBufferSize(w,h,GXTexFmt(format),false,0);
  const auto* data=static_cast<const uint8_t*>(obj.data);
  const bool indexed=format==GX_TF_C4||format==GX_TF_C8||format==GX_TF_C14X2;
  std::string paletteHash;
  if(indexed){
    if(!tlut||!tlut->data)return;
    unsigned lo=0xffff,hi=0;
    for(unsigned i=0;i<baseBytes;++i){
      if(format==GX_TF_C4){lo=std::min({lo,unsigned(data[i]&15),unsigned(data[i]>>4)});hi=std::max({hi,unsigned(data[i]&15),unsigned(data[i]>>4)});}
      else if(format==GX_TF_C8){lo=std::min(lo,unsigned(data[i]));hi=std::max(hi,unsigned(data[i]));}
      else {
        // Preserve the supplied Dolphin TextureInfo.cpp's C14X2 naming quirk:
        // swap16(m_data[i]) reads one byte, rather than the full 16-bit index.
        // Decoding below still uses the complete index. Names must match its dumps.
        const unsigned index=(unsigned(data[i])<<8)&0x3fff;++i;
        lo=std::min(lo,index);hi=std::max(hi,index);
      }
    }
    if(hi>=tlut->numEntries)return;
    paletteHash=fmt::format("_{:016x}",XXH64(static_cast<const uint8_t*>(tlut->data)+lo*2,(hi+1-lo)*2,0));
  }
  const auto name=fmt::format("tex1_{}x{}{}_{:016x}{}_{}",w,h,obj.has_mips()?"_m":"",XXH64(data,baseBytes,0),paletteHash,format);
  if(dumped.contains(name))return;
  const unsigned mips=std::min(obj.mip_count(),unsigned(std::bit_width(std::max(w,h))));
  // the exe folder, or Caelum's data folder (CAELUM_DATA_DIR: --data / RecompLauncher)
  const char* dataDir=std::getenv("CAELUM_DATA_DIR");
  const char* base=dataDir&&dataDir[0]?dataDir:SDL_GetBasePath();if(!base)return;
  const auto dir=std::filesystem::u8path(base)/"dump";
  std::error_code ec;std::filesystem::create_directories(dir,ec);if(ec)return;
  size_t offset=0;bool ok=true;
  for(unsigned level=0;level<mips;++level){
    const unsigned width=std::max(1u,w>>level),height=std::max(1u,h>>level);
    // Dolphin's supplied GraphicsSettings.cpp defaults arbitrary-mip detection OFF.
    // Do not reuse Aurora's independent detection (different threshold/policy).
    const auto path=dir/(name+(level?fmt::format("_mip{}",level):"")+".png");
    const auto bytes=GXGetTexBufferSize(width,height,GXTexFmt(format),false,0);
    if(!std::filesystem::exists(path,ec)) {
      auto pixels=indexed ? convert_texture_palette(format,width,height,1,{data+offset,bytes},tlut->format,tlut->numEntries,
          {static_cast<const uint8_t*>(tlut->data),size_t(tlut->numEntries)*2}) : convert_texture(format,width,height,1,{data+offset,bytes});
      if(pixels.format!=wgpu::TextureFormat::RGBA8Unorm||pixels.data.size()!=size_t(width)*height*4)return;
      ok=write_png(path,width,height,pixels.data.data())&&ok;
    }
    offset+=bytes;
  }
  if(ok)dumped.insert(name);
}
void shutdown(){enabled=false;dumped.clear();}
} // namespace aurora::gfx::pso_texture_dump
extern "C" void aurora_pso_set_dump_textures(int value){aurora::gfx::pso_texture_dump::enabled.store(value!=0,std::memory_order_relaxed);}
extern "C" int aurora_pso_get_dump_textures(){return aurora::gfx::pso_texture_dump::enabled.load(std::memory_order_relaxed);}
