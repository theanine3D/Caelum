// Real session-only Options handlers and PNG dumping versus Dolphin's actual naming/decoder bodies.
#define NOMINMAX
#include "../caelum/gfx/pso_launcher.cpp"
#include "../aurora-source/lib/gfx/pso_texture_dump.hpp"
#include "../aurora-source/lib/gfx/texture.hpp"
#include <png.h>
#include <stdexcept>
#include <vector>
#include <fstream>
#include <fmt/format.h>
#include "dolphin_dump_reference.inc"
namespace aurora::gx::texture {
aurora::gfx::TextureHandle resolve_static_texture(const GXTexObj_&);
aurora::gfx::TextureHandle resolve_static_palette_texture(const GXTexObj_&,const GXTlutObj_&);
}
static unsigned checks=0,images=0;
static void check(bool ok,const char* message){++checks;if(!ok)throw std::runtime_error(message);}
static void capture_options(const std::filesystem::path& path){
  for(int n=0;n<5;++n){aurora_update();if(aurora_begin_frame())aurora_end_frame();SDL_Delay(20);}
  HWND window=static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(pso_gfx_window()),SDL_PROP_WINDOW_WIN32_HWND_POINTER,nullptr));
  RECT rect{};GetClientRect(window,&rect);const int w=rect.right,h=rect.bottom;
  HDC src=GetDC(window),dst=CreateCompatibleDC(src);BITMAPINFO info{};
  info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=w;info.bmiHeader.biHeight=-h;
  info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;void* data=nullptr;
  HBITMAP bitmap=CreateDIBSection(src,&info,DIB_RGB_COLORS,&data,nullptr,0);auto old=SelectObject(dst,bitmap);
  check(PrintWindow(window,dst,3)!=0,"private Options window capture");GdiFlush();
  std::vector<uint8_t> rgba(size_t(w)*h*4);auto* input=static_cast<uint8_t*>(data);
  for(size_t i=0;i<rgba.size();i+=4){rgba[i]=input[i+2];rgba[i+1]=input[i+1];rgba[i+2]=input[i];rgba[i+3]=255;}
  SelectObject(dst,old);DeleteObject(bitmap);DeleteDC(dst);ReleaseDC(window,src);
  png_image image{};image.version=PNG_IMAGE_VERSION;image.width=w;image.height=h;image.format=PNG_FORMAT_RGBA;
  check(png_image_write_to_file(&image,path.string().c_str(),0,rgba.data(),0,nullptr)!=0,"Options capture PNG");
}
static void decode_check(const std::filesystem::path& file, unsigned w,unsigned h,unsigned fmt,
    const uint8_t* raw,const std::vector<uint8_t>& palette,unsigned palfmt){
  const unsigned bw=fmt==0||fmt==1||fmt==2||fmt==8||fmt==9||fmt==14?8:4;
  const unsigned bh=fmt==0||fmt==8||fmt==14?8:4;
  const unsigned ew=(w+bw-1)/bw*bw,eh=(h+bh-1)/bh*bh;
  std::vector<uint32_t> expected(size_t(ew)*eh);
  dolphin_reference::_TexDecoder_DecodeImpl(expected.data(),raw,ew,eh,
    dolphin_reference::TextureFormat(fmt),palette.data(),dolphin_reference::TLUTFormat(palfmt));
  png_image image{};image.version=PNG_IMAGE_VERSION;
  check(png_image_begin_read_from_file(&image,file.string().c_str())!=0,"Dolphin-named PNG exists and is readable");
  check(image.width==w&&image.height==h,"raw dimensions, not padded tile dimensions");
  image.format=PNG_FORMAT_RGBA;std::vector<uint8_t> actual(PNG_IMAGE_SIZE(image));
  check(png_image_finish_read(&image,nullptr,actual.data(),0,nullptr)!=0,"RGBA PNG decode");png_image_free(&image);
  for(unsigned y=0;y<h;++y)check(std::memcmp(actual.data()+size_t(y)*w*4,reinterpret_cast<const uint8_t*>(expected.data())+size_t(y)*ew*4,w*4)==0,"all dumped RGBA pixels match Dolphin decoder");
  ++images;
}
int main(int argc,char** argv){
 try{
  if(argc!=3||std::filesystem::exists(argv[2]))return 2;
  const std::string assets=argv[1];const std::filesystem::path out=argv[2];std::filesystem::create_directories(out);
  const auto ini=(out/"test.ini").string();_putenv_s("PSO_INI_PATH",ini.c_str());_putenv_s("PSO_LAUNCHER_DIR",assets.c_str());
  static unsigned char ram[24*1024*1024];check(pso_gfx_init(ram,sizeof ram,"Caelum private Dolphin texture dump check")!=0,"graphics init");
  check(!aurora_pso_get_dump_textures(),"dump defaults OFF at boot");
  check(load_font(assets),"private Options font");
  L=Launcher();L.dir=assets;L.ini=ini;pso_cfg_load(ini.c_str());pso_cfg_save();
  L.doc=aurora::rmlui::get_context()->LoadDocument(assets+"/launcher.rml");check(L.doc!=nullptr,"Options document");
  build_option_rows();bind_page_events();
  size_t index=0;while(index<g_opts.size()&&g_opts[index].kind!=OK::DumpTextures)++index;
  check(index<g_opts.size()&&g_opts[index].tab==3&&!g_opts[index].key,"Misc session-only option has no INI key");
  for(bool overlay:{false,true}){
    L.overlay=overlay;show_page(Page::Options);show_tab(3);refresh_options();L.doc->Show();aurora::rmlui::get_context()->Update();
    check(L.doc->GetElementById("tab-misc")->GetInnerRML().find("Enable ONLY when actually needed.")!=std::string::npos,"requested warning below toggle");
    auto* button=L.doc->GetElementById("o-"+std::to_string(index));const auto before=read_file(ini);
    check(opt_text(g_opts[index])=="Off","OFF text");button->Click();refresh_options();
    check(aurora_pso_get_dump_textures()&&opt_text(g_opts[index])=="On","real click enables dumper");
    pso_cfg_save();check(read_file(ini)==before,"enabled setting never saved even by explicit config save");
    capture_options(out/(overlay?"options_overlay.png":"options_launcher.png"));
    options_snapshot();button->Click();check(!aurora_pso_get_dump_textures(),"real click disables dumper");
    options_cancel();check(aurora_pso_get_dump_textures(),"Cancel restores session state");
    options_snapshot();options_reset_tab();check(!aurora_pso_get_dump_textures(),"Misc defaults disable dumping");
    options_cancel();check(aurora_pso_get_dump_textures(),"Cancel undoes session default reset");button->Click();
  }
  L.doc->Close();L.doc=nullptr;
  // Unique source bytes per test invocation. Never delete or overwrite existing dumps.
  const auto salt=uint32_t(SDL_GetPerformanceCounter());
  const auto dump=std::filesystem::u8path(SDL_GetBasePath())/"dump";
  std::vector<std::filesystem::path> written;
  for(unsigned format:{0u,1u,2u,3u,4u,5u,6u,8u,9u,10u,14u})for(unsigned palfmt=0;palfmt<((format>=8&&format<=10)?3u:1u);++palfmt)
    for(unsigned variant=0;variant<3;++variant){
      const unsigned w=variant==0?16:variant==1?7:32,h=variant==0?8:variant==1?5:16,mips=variant==2?6:1;
      std::vector<uint8_t> raw;for(unsigned level=0;level<mips;++level)raw.resize(raw.size()+GXGetTexBufferSize(std::max(1u,w>>level),std::max(1u,h>>level),format,false,0));
      const bool indexed=format>=8&&format<=10;
      for(unsigned i=0;i<raw.size();++i)raw[i]=uint8_t(i*31+(salt>>(8*(i%4)))+variant*17+palfmt*37);
      if(indexed)for(unsigned i=0;i<raw.size();++i)raw[i]=format==10?(i%2?uint8_t(raw[i]&15):0):format==9?uint8_t(raw[i]&15):raw[i];
      const unsigned entries=format==8?16:format==9?256:16384;
      std::vector<uint8_t> palette(entries*2);for(unsigned i=0;i<palette.size();++i)palette[i]=uint8_t(i*53+salt+palfmt*47);
      GXTexObj_ obj{};obj.mWidth=w;obj.mHeight=h;obj.mFormat=format;obj.data=raw.data();obj.flags=uint8_t(2u|unsigned(mips>1));obj.mode1=((mips-1)*16)<<8;
      GXTlutObj_ tlut{};tlut.data=palette.data();tlut.numEntries=entries;tlut.format=GXTlutFmt(palfmt);
      dolphin_reference::TextureInfo info{};info.m_raw_width=w;info.m_raw_height=h;info.m_texture_format=dolphin_reference::TextureFormat(format);
      info.m_texture_size=GXGetTexBufferSize(w,h,format,false,0);info.m_data=raw;info.m_mipmaps_enabled=mips>1;
      if(indexed){info.m_palette_size=entries*2;info.m_tlut_data=palette;}
      const auto name=info.CalculateTextureName().GetFullName();const auto base=dump/(name+".png");
      check(!std::filesystem::exists(base),"fresh test source identity");
      const bool cacheTest=(format==0||format==8)&&variant==0&&palfmt==0;
      auto resolve=[&](){return indexed?aurora::gx::texture::resolve_static_palette_texture(obj,tlut):aurora::gx::texture::resolve_static_texture(obj);};
      aurora::gfx::TextureHandle cached;
      if(cacheTest){
        obj.texObjId=0xffff0000+format;obj.texDataVersion=1;tlut.tlutObjId=0xffff1000;tlut.tlutDataVersion=1;
        aurora_update();check(aurora_begin_frame(),"begin texture resolver cache test");cached=resolve();aurora_end_frame();
        check(bool(cached),"normal texture load works with dumper OFF");
      }else aurora::gfx::pso_texture_dump::loaded(obj,indexed?&tlut:nullptr);
      check(!std::filesystem::exists(base),"OFF produces no dump");
      aurora_pso_set_dump_textures(1);
      if(cacheTest){
        aurora_update();check(aurora_begin_frame(),"begin cached texture dump frame");auto same=resolve();aurora_end_frame();
        check(same==cached,"real palette/non-palette resolver dumps even on object-cache hits");
      }else aurora::gfx::pso_texture_dump::loaded(obj,indexed?&tlut:nullptr);
      size_t offset=0;for(unsigned level=0;level<mips;++level){
        const auto file=dump/(name+(level?fmt::format("_mip{}",level):"")+".png");written.push_back(file);
        const unsigned mw=std::max(1u,w>>level),mh=std::max(1u,h>>level);
        decode_check(file,mw,mh,format,raw.data()+offset,palette,palfmt);offset+=GXGetTexBufferSize(mw,mh,format,false,0);
      }
      const auto timestamp=std::filesystem::last_write_time(base);
      aurora::gfx::pso_texture_dump::loaded(obj,indexed?&tlut:nullptr);
      check(std::filesystem::last_write_time(base)==timestamp,"duplicate load does not rewrite dump");
      aurora::gfx::pso_texture_dump::shutdown();check(!aurora_pso_get_dump_textures(),"new session resets dumper OFF");
      aurora_pso_set_dump_textures(1);aurora::gfx::pso_texture_dump::loaded(obj,indexed?&tlut:nullptr);
      check(std::filesystem::last_write_time(base)==timestamp,"existing files preserved across sessions");aurora_pso_set_dump_textures(0);
    }
  std::ofstream report(out/"dump_files.txt");for(const auto& file:written)report<<file.string()<<'\n';
  pso_gfx_shutdown();printf("PASS %u checks / %u PNGs against Dolphin source decoder and naming; session-only Options\n",checks,images);return 0;
 }catch(const std::exception& e){fprintf(stderr,"FAIL after %u checks / %u images: %s\n",checks,images,e.what());pso_gfx_shutdown();return 1;}
}
