// Real RmlUi mod page, private catalog/INI, no player data modified.
// SDL_OpenURL is caught (g_opened): a website link click must not open a real browser during the test.
#include <SDL3/SDL.h>
#include <string>
static std::string g_opened;
static bool test_open_url(const char* url){g_opened=url?url:"";return true;}
#define SDL_OpenURL test_open_url
#include "../caelum/gfx/pso_launcher.cpp"
#include <stdexcept>
static void capture(const std::string& path) {
  auto window=pso_gfx_window();
  HWND hwnd=static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(window),SDL_PROP_WINDOW_WIN32_HWND_POINTER,nullptr));
  RECT rect{};GetClientRect(hwnd,&rect);int w=rect.right,h=rect.bottom;
  HDC dc=GetDC(hwnd),mem=CreateCompatibleDC(dc);HBITMAP bitmap=CreateCompatibleBitmap(dc,w,h);
  HGDIOBJ old=SelectObject(mem,bitmap);PrintWindow(hwnd,mem,3);
  BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=w;info.bmiHeader.biHeight=-h;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
  std::vector<unsigned char> pixels(size_t(w)*h*4);GetDIBits(mem,bitmap,0,h,pixels.data(),&info,DIB_RGB_COLORS);
  SelectObject(mem,old);DeleteObject(bitmap);DeleteDC(mem);ReleaseDC(hwnd,dc);
  for(size_t i=0;i<pixels.size();i+=4){std::swap(pixels[i],pixels[i+2]);pixels[i+3]=255;}
  png_image image{};image.version=PNG_IMAGE_VERSION;image.width=w;image.height=h;image.format=PNG_FORMAT_RGBA;
  if(!png_image_write_to_file(&image,path.c_str(),0,pixels.data(),0,nullptr))throw std::runtime_error(image.message);
}
static unsigned checks;
static void check(bool ok,const char* why){++checks;printf("%s: %s\n",ok?"PASS":"FAIL",why);fflush(stdout);if(!ok)throw std::runtime_error(why);}
int main(int argc,char** argv) {
  try {
    if(argc!=4)return 2;
    _putenv_s("PSO_MODS",argv[2]);_putenv_s("PSO_WINDOW_SIZE","1280x720");
    _putenv_s("PSO_GPU_CACHE_DIR",argv[3]);
    std::filesystem::create_directories(argv[3]);
    pso_gfx_request_backend(2);
    static unsigned char ram[24*1024*1024];
    check(pso_gfx_init(ram,sizeof ram,"Caelum private Mods check")!=0,"GFX init");
    L=Launcher();L.dir=argv[1];L.ini=std::string(argv[3])+"/private.ini";
    std::filesystem::create_directories(argv[3]);pso_cfg_load(L.ini.c_str());
    check(load_font(L.dir),"font");auto* ctx=aurora::rmlui::get_context();
    {   // Defaults on a fresh ini (user 2026-11-25): Unlock framerate = Unlimited (1), Widescreen = On (1)
      build_opt_table();int fps=-1,wide=-1;
      for(const auto& o:g_opts){if(o.key&&!std::strcmp(o.key,"video.unlock_fps"))fps=opt_value(o);if(o.key&&!std::strcmp(o.key,"video.widescreen"))wide=opt_value(o);}
      check(fps==1,"Unlock framerate defaults to Unlimited");check(wide==1,"Widescreen defaults to On");
    }
    L.doc=ctx->LoadDocument(L.dir+"/launcher.rml");check(L.doc!=nullptr,"launcher document");
    bind_page_events();L.doc->Show();show_page(Page::Main);ctx->Update();
    auto* mods=L.doc->GetElementById("btn-mods"),*servers=L.doc->GetElementById("btn-servers");
    check(mods->GetAbsoluteOffset().y>servers->GetAbsoluteOffset().y,"Mods below Servers");
    mods->Click();ctx->Update();check(L.page==Page::Mods,"Mods handler opens page");
    check(!L.doc->GetElementById("page-main")->IsVisible(true),"main page hidden");
    auto& c=caelum::mods::catalog();check(!c.packs.empty(),"ZIP scan");
    {   // Row layout: the status sits at the right on the name's line, above Remove; Version / Author on their own lines
      size_t i=0;while(i<c.packs.size()&&!c.packs[i]->valid())++i;
      check(i<c.packs.size(),"valid pack for the layout");
      auto* remove=L.doc->GetElementById("mod-remove-"+std::to_string(i));
      auto* row=remove->GetParentNode()->GetParentNode();
      Rml::ElementList found;row->GetElementsByClassName(found,"mod-status");check(found.size()==1,"one status element");
      auto* status=found[0];found.clear();row->GetElementsByClassName(found,"mod-name");auto* name=found[0];found.clear();
      const float status_right=status->GetAbsoluteOffset().x+status->GetOffsetWidth(),remove_right=remove->GetAbsoluteOffset().x+remove->GetOffsetWidth();
      printf("layout: name x %.0f w %.0f y %.0f | status x %.0f w %.0f y %.0f | remove x %.0f w %.0f y %.0f\n",
             name->GetAbsoluteOffset().x,name->GetOffsetWidth(),name->GetAbsoluteOffset().y,status->GetAbsoluteOffset().x,
             status->GetOffsetWidth(),status->GetAbsoluteOffset().y,remove->GetAbsoluteOffset().x,remove->GetOffsetWidth(),
             remove->GetAbsoluteOffset().y);
      check(status->GetAbsoluteOffset().x>name->GetAbsoluteOffset().x+name->GetOffsetWidth(),"status right of the name, not touching it");
      check(std::abs(status_right-remove_right)<0.05f*ctx->GetDimensions().x,"status right-aligned with Remove");
      check(status->GetAbsoluteOffset().y<remove->GetAbsoluteOffset().y,"status above Remove");
      check(std::abs(status->GetAbsoluteOffset().y-name->GetAbsoluteOffset().y)<name->GetOffsetHeight(),"status on the name's line");
      found.clear();row->GetElementsByClassName(found,"mod-detail");
      std::vector<std::string> lines;for(auto* e:found){std::string t;e->GetInnerRML(t);lines.push_back(t);}
      auto has=[&](const char* label){for(auto& t:lines)if(t.find(label)!=std::string::npos)return true;return false;};
      check(has("Version:")&&has("Author:"),"labelled Version and Author lines");
      check(found.size()>=2&&found[1]->GetAbsoluteOffset().y>found[0]->GetAbsoluteOffset().y,"details on separate lines");
      check(L.doc->GetElementById("mods-list")->GetInnerRML().find("Downloaded from a server")!=std::string::npos,"server download labelled");
    }
    {   // Website (2026-11-25): an http(s) address is a link that opens the browser; anything else stays plain text
      size_t web=c.packs.size(),plain=c.packs.size();
      for(size_t i=0;i<c.packs.size();++i){
        if(c.packs[i]->website=="https://example.com/caelum")web=i;
        if(c.packs[i]->website=="file:///C:/Windows/win.ini")plain=i;
      }
      check(web<c.packs.size()&&plain<c.packs.size(),"fixture packs with a website");
      auto* link=L.doc->GetElementById("mod-web-"+std::to_string(web));
      check(link!=nullptr&&link->IsClassSet("mod-link"),"https website is a link");
      check(L.doc->GetElementById("mod-web-"+std::to_string(plain))==nullptr,"file: website is not a link");
      check(L.doc->GetElementById("mods-list")->GetInnerRML().find("win.ini")!=std::string::npos,"file: website still shown as text");
      check(mod_web_url("http://a.b/c")&&mod_web_url("HTTPS://x.org")&&!mod_web_url("https://")&&!mod_web_url("https:///etc")&&
            !mod_web_url("javascript:alert(1)")&&!mod_web_url("example.com")&&!mod_web_url("https://a b")&&!mod_web_url("https://a\"b"),
            "only plain http(s) addresses are links");
      g_opened.clear();link->Click();ctx->Update();
      check(g_opened=="https://example.com/caelum","clicking the link opens the website");
      for(int n=0;n<8;++n){aurora_update();if(aurora_begin_frame())aurora_end_frame();SDL_Delay(15);}
      capture(std::string(argv[3])+"/mods-link.png");
    }
    for(size_t i=0;i<c.packs.size();++i) {
      const auto id="mod-toggle-"+std::to_string(i);auto* button=L.doc->GetElementById(id);check(button!=nullptr,"pack row button");
      if(!c.packs[i]->valid()) {
        check(button->GetAttribute("disabled")&&button->IsPseudoClassSet("disabled"),"invalid pack disabled and styled");
        check(!nav_ok(button),"invalid pack excluded from navigation");
        check(button->GetParentNode()->GetParentNode()->GetInnerRML().find("Invalid")!=std::string::npos,"invalid status label");   // (the status sits in the row's head)
      } else {
        bool before=c.packs[i]->enabled;button->Click();ctx->Update();
        check(c.packs[i]->enabled!=before,"enable handler persists preference");
        L.doc->GetElementById(id)->Click();ctx->Update();check(c.packs[i]->enabled==before,"disable handler restores preference");
      }
    }
    check(nav_ok(L.doc->GetElementById("btn-mods-install")),"Install is navigable");
    auto* install=L.doc->GetElementById("btn-mods-install"),*list=L.doc->GetElementById("mods-list");
    check(install->GetInnerRML()=="Install New...","Install renamed");
    check(install->GetAbsoluteOffset().y<list->GetAbsoluteOffset().y,"Install is above the list");
    check(L.doc->GetElementById("btn-mods-back")->GetAbsoluteOffset().y>list->GetAbsoluteOffset().y,"Back stays below the list");
    {   // Removal: cancel keeps everything, confirm disables first and deletes the ZIP.
      size_t i=0;while(i<c.packs.size()&&!c.packs[i]->valid())++i;
      check(i<c.packs.size(),"valid pack for removal");
      std::string error;check(c.set_enabled(i,true,error),"enabled before removal");mods_refresh();ctx->Update();
      const auto file=c.packs[i]->file;auto state=file;state+=".enabled";const size_t count=c.packs.size();const auto n=std::to_string(i);
      auto* remove=L.doc->GetElementById("mod-remove-"+n);check(remove!=nullptr&&nav_ok(remove),"Remove is navigable");
      remove->Click();ctx->Update();
      check(L.doc->GetElementById("mod-remove-"+n)==nullptr&&L.doc->GetElementById("mods-list")->GetInnerRML().find("cannot be undone")!=std::string::npos,"warning shown");
      check(std::filesystem::exists(file),"warning alone keeps the ZIP");
      for(int n2=0;n2<4;++n2){aurora_update();if(aurora_begin_frame())aurora_end_frame();SDL_Delay(15);}
      capture(std::string(argv[3])+"/mods-confirm.png");
      L.doc->GetElementById("mod-keep-"+n)->Click();ctx->Update();
      check(std::filesystem::exists(file)&&std::filesystem::exists(state)&&c.packs[i]->enabled,"Cancel keeps ZIP and enabled state");
      L.doc->GetElementById("mod-remove-"+n)->Click();ctx->Update();
      L.doc->GetElementById("mod-delete-"+n)->Click();ctx->Update();
      check(!std::filesystem::exists(file)&&!std::filesystem::exists(state),"ZIP and enabled state removed");
      check(c.packs.size()==count-1,"catalog updated");
    }
    auto* footer=L.doc->GetElementById("mods-buttons");
    check(footer->GetAbsoluteOffset().y+footer->GetOffsetHeight()<=ctx->GetDimensions().y,"footer fits viewport");
    for(int n=0;n<8;++n){aurora_update();if(aurora_begin_frame())aurora_end_frame();SDL_Delay(15);}
    capture(std::string(argv[3])+"/mods-page.png");
    {   // Japanese (no spaces): every Testing page text wraps inside its box (word-break, body.lang-ja)
      i18n::load_fonts(L.dir);i18n::set_language("ja");testing_refresh();show_page(Page::Testing);lang_frame();
      for(int n=0;n<8;++n){ctx->Update();aurora_update();if(aurora_begin_frame())aurora_end_frame();SDL_Delay(15);}
      check(L.doc->IsClassSet("lang-ja"),"Japanese marks the document");
      auto* box=L.doc->GetElementById("testing-box");
      const float right=box->GetAbsoluteOffset().x+box->GetOffsetWidth();
      Rml::ElementList texts;box->GetElementsByTagName(texts,"div");
      for(auto* e:texts) {
        const bool wide=e->GetScrollWidth()>e->GetClientWidth()+1.0f||e->GetAbsoluteOffset().x+e->GetOffsetWidth()>right+1.0f;
        if(wide){std::string t;e->GetInnerRML(t);printf("too wide: %s\n",t.substr(0,80).c_str());}
        check(!wide,"Japanese Testing text inside its box");
      }
      capture(std::string(argv[3])+"/testing-ja.png");
      i18n::set_language("en");lang_frame();show_page(Page::Mods);ctx->Update();
    }
    nav_back();ctx->Update();check(L.page==Page::Main,"Back returns to main");
    L.doc->Close();L.doc=nullptr;pso_gfx_shutdown();
    printf("PASS: %u real Mods page checks\n",checks);return 0;
  }catch(const std::exception& e){fprintf(stderr,"FAIL after %u checks: %s\n",checks,e.what());if(L.doc){L.doc->Close();L.doc=nullptr;}pso_gfx_shutdown();return 1;}
}
