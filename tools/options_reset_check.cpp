// Private real RmlUi reset/draft/save/cancel checks, including live host callbacks.
#define NOMINMAX
#include "../caelum/gfx/pso_launcher.cpp"
#include <map>
#include <stdexcept>
#pragma comment(lib,"gdi32.lib")
extern "C" void aurora_pso_get_tonemap(int*,float*,float*,int*);
static unsigned checks;
static std::map<std::string,std::string> changes;
static void changed(const char* key,const char* value){changes[key]=value;}
static void check(bool ok,const char* why){++checks;if(!ok)throw std::runtime_error(why);}
static void capture(const std::string& path) {
  HWND hwnd=static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(pso_gfx_window()),SDL_PROP_WINDOW_WIN32_HWND_POINTER,nullptr));
  RECT r{};GetClientRect(hwnd,&r);int w=r.right,h=r.bottom;
  HDC source=GetDC(hwnd),target=CreateCompatibleDC(source);HBITMAP bitmap=CreateCompatibleBitmap(source,w,h);auto old=SelectObject(target,bitmap);
  check(PrintWindow(hwnd,target,3)!=0,"capture test window");
  BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=w;info.bmiHeader.biHeight=-h;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
  gvm::Image image;image.w=w;image.h=h;image.rgba.resize(size_t(w)*h*4);GetDIBits(target,bitmap,0,h,image.rgba.data(),&info,DIB_RGB_COLORS);
  for(size_t i=0;i<image.rgba.size();i+=4){std::swap(image.rgba[i],image.rgba[i+2]);image.rgba[i+3]=255;}
  SelectObject(target,old);DeleteObject(bitmap);DeleteDC(target);ReleaseDC(hwnd,source);launcher_background::write_png(path,image);
}
int main(int argc,char** argv) {
  try {
    if(argc!=3||std::filesystem::exists(argv[2]))return 2;
    const std::string assets=argv[1],out=argv[2];std::filesystem::create_directories(out);
    _putenv_s("PSO_GPU_CACHE_DIR",out.c_str());_putenv_s("PSO_WINDOW_SIZE","1280x720");
    pso_gfx_request_backend(2);static unsigned char ram[24*1024*1024];
    check(pso_gfx_init(ram,sizeof ram,"Caelum private Options reset check")!=0,"graphics initialization");
    L=Launcher();L.dir=assets;L.ini=out+"/private.ini";
    check(load_font(assets),"font");auto* ctx=aurora::rmlui::get_context();
    L.doc=ctx->LoadDocument(assets+"/launcher.rml");check(L.doc!=nullptr,"document");build_option_rows();bind_page_events();L.doc->Show();
    pso_launcher_set_live_options(changed);
    auto setting=[](const OptDef& o){return o.key&&o.kind!=OK::Foldout&&o.kind!=OK::PanelReset;};
    std::map<std::string,int> baseline;
    for(const auto& o:g_opts)if(setting(o))baseline[o.key]=o.def==o.vmin?o.vmax:o.vmin;
    auto seed=[&]{L.options_pending=false;pso_cfg_load(L.ini.c_str());for(const auto& [k,v]:baseline)pso_cfg_set_int(k.c_str(),v);pso_cfg_set_int("video.fullscreen",0);pso_cfg_set_int("video.width",960);pso_cfg_set_int("video.height",720);pso_cfg_set("custom.keep","untouched");check(pso_cfg_save()!=0,"seed private settings");};
    auto click=[&](const char* id){auto* e=L.doc->GetElementById(id);check(e!=nullptr,"click target");e->Click();ctx->Update();};
    const char* tabs[]={"tab-btn-enhance","tab-btn-video","tab-btn-audio","tab-btn-misc"};
    for(bool overlay:{false,true})for(int tab=0;tab<4;++tab) {
      seed();const auto original=read_file(L.ini);L.overlay=overlay;L.done=false;options_snapshot();show_page(Page::Options);click(tabs[tab]);refresh_options();ctx->Update();
      auto* save=L.doc->GetElementById("btn-options-back"),*reset=L.doc->GetElementById("btn-options-reset"),*cancel=L.doc->GetElementById("btn-options-cancel");
      check(reset->GetAbsoluteOffset().x>=save->GetAbsoluteOffset().x+save->GetOffsetWidth()-1,"Reset is right of Save");
      check(cancel->GetAbsoluteOffset().x>=reset->GetAbsoluteOffset().x+reset->GetOffsetWidth()-1,"Cancel follows Reset");
      check(std::fabs(reset->GetAbsoluteOffset().y-save->GetAbsoluteOffset().y)<1,"footer fits one row");
      click("btn-options-reset");check(L.options_pending&&L.have_snapshot,"reset stays a cancellable draft");
      check(read_file(L.ini)==original,"reset does not write INI");
      for(const auto& o:g_opts)if(setting(o))check(opt_value(o)==(o.tab==tab?o.def:baseline.at(o.key)),"only selected tab resets, including hidden/disabled settings");
      if(tab==1)check(pso_cfg_get_int("video.fullscreen",-1)==0&&pso_cfg_get_int("video.width",0)==1280&&pso_cfg_get_int("video.height",0)==960,"video window defaults");
      if(overlay&&tab==2)check(changes["audio.master_volume"]=="100"&&changes["audio.mute_in_background"]=="0","audio reset previews live");
      if(!overlay&&tab==0){for(int i=0;i<5;++i){aurora_update();if(aurora_begin_frame())aurora_end_frame();SDL_Delay(20);}capture(out+"/reset-footer.png");}
      // A later ordinary edit on another tab, and an unrelated save request,
      // must not flush the pending reset into the player's INI.
      click(tabs[(tab+1)%4]);
      for(size_t i=0;i<g_opts.size();++i)if(setting(g_opts[i])&&g_opts[i].tab==g_tab&&g_opts[i].kind!=OK::Checkbox&&option_enabled(g_opts[i])) {
        const auto id="o-"+std::to_string(i)+(g_opts[i].kind==OK::Step?"-inc":"");click(id.c_str());break;
      }
      check(launcher_cfg_save()!=0&&read_file(L.ini)==original,"later edits/save paths preserve draft on disk");
      click("btn-options-cancel");check(!L.options_pending&&!L.have_snapshot,"Cancel clears draft");check(read_file(L.ini)==original,"Cancel restores exact original INI");
      for(const auto& o:g_opts)if(setting(o))check(opt_value(o)==baseline.at(o.key),"Cancel restores settings across tabs");
      if(overlay&&tab==2)check(changes["audio.master_volume"]=="0"&&changes["audio.mute_in_background"]=="1","Cancel restores live audio");
      int mode,contrast;float exposure,gamma;aurora_pso_get_tonemap(&mode,&exposure,&gamma,&contrast);
      check(mode==baseline["video.tonemap"]&&std::fabs(exposure-baseline["video.tonemap_exposure"]/100.f)<1e-5&&std::fabs(gamma-baseline["video.tonemap_gamma"]/100.f)<1e-5,"Cancel restores live tonemapping");
      // Explicit Save commits precisely the current-tab reset.
      seed();L.done=false;options_snapshot();show_page(Page::Options);click(tabs[tab]);click("btn-options-reset");click("btn-options-back");
      check(!L.options_pending&&!L.have_snapshot,"Save commits draft");pso_cfg_load(L.ini.c_str());
      for(const auto& o:g_opts)if(setting(o))check(opt_value(o)==(o.tab==tab?o.def:baseline.at(o.key)),"saved reset survives reload with other tabs intact");
      check(!strcmp(pso_cfg_get("custom.keep",""),"untouched"),"unrelated keys preserved");
    }
    // A failed save must leave both the draft and Cancel available.
    seed();L.overlay=false;L.done=false;options_snapshot();show_page(Page::Options);show_tab(0);click("btn-options-reset");
    const std::string path=g_pso_cfg_path;snprintf(g_pso_cfg_path,sizeof g_pso_cfg_path,"%s/missing/private.ini",out.c_str());click("btn-options-back");
    check(L.page==Page::Options&&L.options_pending&&L.have_snapshot,"failed Save retains cancellable draft");
    snprintf(g_pso_cfg_path,sizeof g_pso_cfg_path,"%s",path.c_str());click("btn-options-cancel");
    L.doc->Close();L.doc=nullptr;pso_gfx_shutdown();printf("PASS: %u tab reset/draft/save/cancel/layout checks\n",checks);return 0;
  }catch(const std::exception& e){fprintf(stderr,"FAIL after %u checks: %s\n",checks,e.what());if(L.doc){L.doc->Close();L.doc=nullptr;}pso_gfx_shutdown();return 1;}
}
