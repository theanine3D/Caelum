// Disc-derived launcher art. No game boot, guest addresses, or bundled retail pixels.
#pragma once
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <png.h>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif
#include "../../tools/gvm_codec.h"
#include "../core/pso_prs.h"

namespace launcher_background {
using gvm::Bytes;
using Read = std::function<bool(uint64_t, void*, unsigned)>;
inline constexpr const char* cache_name = "title_background.png";
inline uint32_t be32(const uint8_t* p) {
    return uint32_t(p[0])<<24 | uint32_t(p[1])<<16 | uint32_t(p[2])<<8 | p[3];
}
inline Bytes read(const Read& source, uint64_t offset, unsigned count) {
    Bytes data(count);
    gvm::require(source(offset,data.data(),count),"Could not read title background from disc.");
    return data;
}
inline Bytes disc_package(const Read& source) {
    const auto header=read(source,0,0x42C);
    gvm::require(!std::memcmp(header.data(),"GPSP8P",6) || !std::memcmp(header.data(),"GPSE8P",6) ||
                 !std::memcmp(header.data(),"GPSJ8P",6),"Not a supported Episode III disc.");
    const uint32_t offset=be32(header.data()+0x424),size=be32(header.data()+0x428);
    gvm::require(size>=12 && size<=8*1024*1024,"Invalid disc filesystem size.");
    const auto fst=read(source,offset,size);
    const uint32_t count=be32(fst.data()+8);
    gvm::require(count && count<=fst.size()/12,"Invalid disc filesystem entries.");
    const size_t strings=size_t(count)*12;
    // This asset is at the root: skip whole subdirectories instead of matching a nested duplicate.
    for(uint32_t i=1;i<count;) {
        const uint8_t* entry=fst.data()+size_t(i)*12;
        const uint32_t word=be32(entry);
        if(word>>24) {
            const uint32_t end=be32(entry+8);
            gvm::require(end>i && end<=count,"Invalid disc directory boundary.");
            i=end;continue;
        }
        const size_t name=strings+(word&0xFFFFFF);
        gvm::require(name<fst.size(),"Invalid disc filename offset.");
        const auto* end=static_cast<const uint8_t*>(std::memchr(fst.data()+name,0,fst.size()-name));
        gvm::require(end!=nullptr,"Unterminated disc filename.");
        if(std::string(reinterpret_cast<const char*>(fst.data()+name),end-(fst.data()+name))=="title_ae.pae") {
            const uint32_t length=be32(entry+8);
            gvm::require(length>=32 && length<=16*1024*1024,"Invalid title package size.");
            return read(source,be32(entry+4),length);
        }
        ++i;
    }
    throw std::runtime_error("Disc has no title_ae.pae.");
}
inline gvm::Image reconstruct(const Bytes& package) {
    gvm::require(package.size()>=32 && gvm::be16(package.data())==1,"Invalid title PAE header.");
    const uint32_t length=be32(package.data()+4),gvmOffset=be32(package.data()+28);
    gvm::require(length>=12 && length<=16*1024*1024,"Invalid title PAE payload size.");
    Bytes payload(length);
    if(gvm::be16(package.data()+2)&1) {
        gvm::require(pso_prs_decompress(package.data()+32,uint32_t(package.size()-32),payload.data(),length,nullptr)==int(length),
                     "Invalid title PAE PRS stream.");
    } else {
        gvm::require(package.size()-32>=length,"Truncated title PAE payload.");
        std::memcpy(payload.data(),package.data()+32,length);
    }
    gvm::require(gvmOffset<=payload.size()-12,"Invalid title PAE GVM offset.");
    const auto textures=gvm::read_bank(Bytes(payload.begin()+gvmOffset,payload.end()));
    gvm::Image output{640,480,6,"Title background",Bytes(640*480*4)};
    struct Piece { const char* name; unsigned sx,sy,w,h,x,y; };
    // The right column packs two pieces into bg04 and changes rows at y256, not y224.
    constexpr Piece pieces[]={
        {"bg02",0,32,256,224,0,0}, {"bg03",0,32,256,224,256,0}, {"bg04",128,0,128,256,512,0},
        {"bg00",0,0,256,256,0,224}, {"bg01",0,0,256,256,256,224}, {"bg04",0,0,128,224,512,256}
    };
    for(const auto& piece:pieces) {
        auto texture=std::find_if(textures.begin(),textures.end(),[&](const auto& t){return t.name==piece.name;});
        gvm::require(texture!=textures.end() && texture->w==256 && texture->h==256,"Missing title background texture.");
        for(unsigned y=0;y<piece.h;y++)
            std::memcpy(output.rgba.data()+((piece.y+y)*640+piece.x)*4,
                        texture->rgba.data()+((piece.sy+y)*256+piece.sx)*4,piece.w*4);
    }
    // The final source scanline contains an edge artifact cropped out by the game.
    --output.h;
    output.rgba.resize(size_t(output.w)*output.h*4);
    return output;
}
inline FILE* open_write(const std::filesystem::path& path) {
#ifdef _WIN32
    return _wfopen(path.c_str(),L"wb");
#else
    return std::fopen(path.c_str(),"wb");
#endif
}
// Publish a complete file atomically. A concurrent launch or an existing user image wins.
inline void write_png(const std::filesystem::path& cache,const gvm::Image& image) {
    static std::atomic<unsigned> sequence{0};
    auto temporary=cache;
#ifdef _WIN32
    const auto process=_getpid();
#else
    const auto process=getpid();
#endif
    temporary+="."+std::to_string(process)+"."+std::to_string(sequence++)+".part";
    try {
        std::unique_ptr<FILE,decltype(&std::fclose)> file(open_write(temporary),std::fclose);
        gvm::require(bool(file),"Could not create launcher background PNG.");
        png_image png{};png.version=PNG_IMAGE_VERSION;png.width=image.w;png.height=image.h;png.format=PNG_FORMAT_RGBA;
        const bool written=png_image_write_to_stdio(&png,file.get(),0,image.rgba.data(),0,nullptr)!=0;
        const std::string error=png.message;png_image_free(&png);
        gvm::require(written,error.empty() ? "Could not encode launcher background PNG." : error.c_str());
        gvm::require(std::fclose(file.release())==0,"Could not finish launcher background PNG.");
        if(!std::filesystem::exists(cache)) {
            // filesystem::rename permits replacement; publishing must never replace another launch's cache.
#ifdef _WIN32
            const bool published=_wrename(temporary.c_str(),cache.c_str())==0;
#else
            const bool published=::link(temporary.c_str(),cache.c_str())==0;
#endif
            const int error=errno;
            if(!published && !std::filesystem::is_regular_file(cache))throw std::runtime_error(std::strerror(error));
        }
        std::error_code ignored;std::filesystem::remove(temporary,ignored);
    } catch(...) {
        std::error_code ignored;std::filesystem::remove(temporary,ignored);throw;
    }
}
enum class Result { Cached, Created };
inline Result ensure(const std::filesystem::path& cache,const std::function<Bytes()>& load) {
    if(std::filesystem::is_regular_file(cache))return Result::Cached; // no disc access or re-encoding
    gvm::require(!std::filesystem::exists(cache),"Background cache path is not a file.");
    write_png(cache,reconstruct(load()));
    return Result::Created;
}
} // namespace launcher_background
