// Real option handlers and Cancel, isolated settings and application storage.
#define NOMINMAX
#include "../caelum/gfx/pso_launcher.cpp"
namespace aurora::gx { extern bool g_psoWidescreen; }
#include <fstream>
#include <map>
static std::map<std::string,std::string> changes;
static void changed(const char* key,const char* value) { changes[key]=value; }
static void no_window_change() {}
static unsigned checks;
static void check(bool ok,const char* text) { ++checks;if(!ok)throw std::runtime_error(text); }
static void option(const char* key,bool inc=true) {
  for(size_t i=0;i<g_opts.size();++i)if(g_opts[i].key&&!strcmp(g_opts[i].key,key)) {
    const auto id="o-"+std::to_string(i)+(g_opts[i].kind==OK::Step ? inc ? "-inc" : "-dec" : "");
    check(option_click(id,no_window_change),"option handler");return;
  }
  throw std::runtime_error("Unknown option");
}
#pragma comment(lib,"gdi32.lib")
static void capture(const std::filesystem::path& path) {
  auto* window=pso_gfx_window();
  HWND hwnd=static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(window),SDL_PROP_WINDOW_WIN32_HWND_POINTER,nullptr));
  RECT r{};GetClientRect(hwnd,&r);const int w=r.right,h=r.bottom;
  HDC source=GetDC(hwnd),target=CreateCompatibleDC(source);
  BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=w;info.bmiHeader.biHeight=-h;
  info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
  void* data=nullptr;HBITMAP bitmap=CreateDIBSection(source,&info,DIB_RGB_COLORS,&data,nullptr,0);
  auto old=SelectObject(target,bitmap);check(PrintWindow(hwnd,target,3)!=0,"native fixture client screenshot");
  GdiFlush();gvm::Image image;image.w=w;image.h=h;image.rgba.resize(size_t(w)*h*4);
  const auto* src=static_cast<unsigned char*>(data);
  for(size_t i=0;i<image.rgba.size();i+=4){image.rgba[i]=src[i+2];image.rgba[i+1]=src[i+1];image.rgba[i+2]=src[i];image.rgba[i+3]=255;}
  SelectObject(target,old);DeleteObject(bitmap);DeleteDC(target);ReleaseDC(hwnd,source);
  launcher_background::write_png(path,image);
}
static void render_ui() {
  for(int i=0;i<5;++i){aurora_update();if(aurora_begin_frame())aurora_end_frame();SDL_Delay(20);}
}
int main(int argc,char** argv) {
 try {
  if(argc!=3)return 2;
  const std::filesystem::path out=argv[1];if(std::filesystem::exists(out))return 2;std::filesystem::create_directories(out);
  L=Launcher();L.ini=(out/"test.ini").string();L.dir=argv[2];
  pso_cfg_load(L.ini.c_str());pso_cfg_save();
  static unsigned char ram[24*1024*1024];
  if(!pso_gfx_init(ram,sizeof ram,"Caelum private live options check"))return 2;
  L.overlay=true;build_opt_table();pso_launcher_set_live_options(changed);options_snapshot();
  option("audio.master_volume",false);check(changes["audio.master_volume"]=="90","volume click forwarded immediately");
  option("audio.mute_in_background");check(changes["audio.mute_in_background"]=="1","mute preference forwarded immediately");
  option("video.show_stats");check(changes["video.show_stats"]=="1","stats live");
  option("video.unlock_fps");check(changes["video.unlock_fps"]=="1","framerate live request");
  option("video.widescreen");check(aurora::gx::g_psoWidescreen,"widescreen live");
  option("video.backend");option("general.readable_ports");
  check(!changes.count("video.backend")&&!changes.count("general.readable_ports")&&!changes.count("misc.swap_memory_cards"),"restart settings are not applied to host");
  options_cancel();
  check(changes["audio.master_volume"]=="100","Cancel restores absent-key default volume, not zero");
  check(changes["audio.mute_in_background"]=="0"&&changes["video.show_stats"]=="0"&&changes["video.unlock_fps"]=="0","Cancel restores live toggles");
  check(!aurora::gx::g_psoWidescreen,"Cancel restores widescreen");
  auto* ctx=aurora::rmlui::get_context();check(load_font(L.dir),"launcher fonts");
  L.doc=ctx->LoadDocument(L.dir+"/launcher.rml");check(L.doc!=nullptr,"real options document");
  auto* camera=L.doc->GetElementById("btn-cstick-camera");camera->AddEventListener("click",&g_click);
  camera->Click();check(changes["input.cstick_camera"]=="0","C-stick button applies live");
  camera->Click();check(changes["input.cstick_camera"]=="1","C-stick button restores live");
  auto field=[&](const char* id,const char* value){auto* e=L.doc->GetElementById(id);check(e!=nullptr,"test field exists");static_cast<Rml::ElementFormControlInput*>(e)->SetValue(value);};
  servers_open();
  field("opt-dns","not valid!");check(!servers_commit()&&!changes.count("network.dns"),"invalid network values not published");
  field("opt-dns","192.168.1");check(!servers_commit(),"a dotted number that is no IPv4 address is refused");
  field("opt-dns","-bad.example");check(!servers_commit(),"a label starting with '-' is refused");
  field("opt-dns","keep.example:1234");check(!servers_commit(),"no :port in the server address");
  // 2026-11-24: one field, saved by kind - IPv4 = the DNS address, a domain name (DynDNS) = the server address
  pso_cfg_set("network.server","keep.example");
  servers_open();check(server_field("opt-dns")=="keep.example","the field shows the server address in use");
  field("opt-dns","127.0.0.1");
  check(servers_commit()&&changes["network.dns"]=="127.0.0.1"&&changes["network.server"].empty(),"an IPv4 address is saved as the DNS address and clears the server address");
  servers_open();field("opt-dns","myserver.dyndns.example");
  check(servers_commit()&&changes["network.server"]=="myserver.dyndns.example"&&changes["network.dns"].empty(),"a domain name is saved as the server address and clears the DNS address");
  pso_cfg_set("network.dns","10.0.0.5");pso_cfg_set("network.server","hand.example");
  servers_open();check(servers_commit()&&!strcmp(pso_cfg_get("network.dns",""),"10.0.0.5")&&!strcmp(pso_cfg_get("network.server",""),"hand.example"),"an unchanged field keeps both keys as they were");
  field("opt-dns","");
  check(servers_commit()&&changes["network.dns"].empty()&&changes["network.server"].empty(),"a cleared field clears both");
  build_option_rows();
  camera->RemoveEventListener("click",&g_click);
  bind_page_events();
  L.overlay=false;
  auto click=[&](const char* id){auto* e=L.doc->GetElementById(id);check(e!=nullptr,"click target exists");e->Click();ctx->Update();};
  auto add=[&](const char* address,const char* name){field("favorite-address",address);field("favorite-name",name);return favorite_add();};
  pso_cfg_set("network.recent_dns1","10.1.2.3");
  check(!L.doc->GetElementById("tab-network")&&!L.doc->GetElementById("tab-btn-network"),"Network tab removed");
  click("btn-options");
  check(L.page==Page::Options&&g_tab==0&&std::string(nav_default(Page::Options))=="tab-btn-enhance","Enhance opens first");
  for(const auto& o:g_opts) {
    if(!o.key)continue;
    if(!strncmp(o.key,"video.bloom",11)||!strcmp(o.key,"video.dof")||!strcmp(o.key,"video.tonemap"))
      check(o.tab==0,"enhancements grouped in Enhance");
    if(!strcmp(o.key,"video.unlock_fps")||!strcmp(o.key,"video.show_stats"))   // moved to Video (current launcher table)
      check(o.tab==1,"frame rate options on Video");
    if(!strcmp(o.key,"video.vsync"))check(o.tab==1,"video stays on Video");
    if(!strcmp(o.key,"audio.master_volume"))check(o.tab==2,"audio stays on Audio");
  }
  field("opt-dns","invalid");click("btn-options-back");
  check(L.page==Page::Main,"Options Save is independent of hidden Servers fields");
  click("btn-servers");
  check(L.page==Page::Servers&&g_favorites.empty(),"Servers replaces placeholder and starts with explicit favorites");
  check(!add("","name")&&!add("256.1.2.3","bad"),"favorites reject empty and invalid addresses");
  check(add(" 127.0.0.1 ","  Local <&> | = test  "),"add named favorite and trim whitespace");
  check(add("10.0.0.1",""),"optional nickname may be blank");
  check(!add("127.0.0.1","duplicate"),"duplicate favorite rejected");favorite_clear();
  check(!strcmp(pso_cfg_get("network.favorite_count","missing"),"0"),"draft edits do not write config");
  click("favorite-Use-0");check(server_field("opt-dns")=="127.0.0.1","Use favorite fills active DNS");
  click("favorite-Edit-0");field("favorite-name","Renamed <&> | = test");click("btn-favorite-add");
  check(g_favorites[0].name=="Renamed <&> | = test","Edit updates nickname");
  check(L.doc->GetElementById("favorites-list")->GetInnerRML().find("&lt;")!=std::string::npos,"nickname rendered as escaped text");
  click("btn-servers-back");check(L.page==Page::Main,"Save returns to main");
  pso_cfg_load(L.ini.c_str());click("btn-servers");
  check(g_favorites.size()==2&&g_favorites[0].name=="Renamed <&> | = test"&&g_favorites[1].name.empty(),"favorites round trip through existing INI");
  check(server_field("opt-dns")=="127.0.0.1"&&!strcmp(pso_cfg_get("network.dns",""),"127.0.0.1")&&!pso_cfg_get("network.server","")[0],"active address saved");
  auto saved=read_file(L.ini);
  click("favorite-Edit-0");field("favorite-name","");click("btn-favorite-add");
  click("favorite-Remove-1");field("opt-dns","10.2.3.4");click("btn-servers-cancel");
  check(read_file(L.ini)==saved,"Cancel leaves saved INI byte exact");
  click("btn-servers");check(g_favorites.size()==2&&g_favorites[0].name=="Renamed <&> | = test"&&server_field("opt-dns")=="127.0.0.1","Cancel discards favorite and DNS drafts");
  click("favorite-Edit-1");click("favorite-Remove-0");
  field("favorite-name","remaining");check(favorite_add()&&g_favorites.size()==1&&g_favorites[0].name=="remaining","removal keeps edited row index aligned");
  click("favorite-Remove-0");check(g_favorites.empty(),"last favorite removable");
  check(servers_commit(),"save empty favorites");pso_cfg_load(L.ini.c_str());servers_open();check(g_favorites.empty(),"deleted favorites stay deleted after reload");
  check(!strcmp(pso_cfg_get("network.recent_dns1",""),"10.1.2.3"),"legacy history preserved without becoming favorites");
  field("favorite-address","10.9.8.7");field("favorite-name","unsaved editor");check(servers_commit(),"Save includes pending editor");
  servers_open();check(g_favorites.size()==1&&g_favorites[0].name=="unsaved editor","pending editor persists");
  check(add("10.1.1.1","line\nbreak")&&g_favorites.back().name.find_first_of("\r\n")==std::string::npos,"text input strips INI line breaks");favorite_clear();
  check(add("home.dyndns.example","Home (DynDNS)"),"a favorite may be a domain name");favorite_clear();
  check(!add("bad_name!","x")&&!add("10.0.0","x"),"favorites refuse invalid names");favorite_clear();
  { const size_t i=g_favorites.size()-1;click(("favorite-Use-"+std::to_string(i)).c_str());check(server_field("opt-dns")=="home.dyndns.example","Use fills a domain-name favorite"); }
  while(g_favorites.size()<kFavoriteMax)check(add(("10.0.1."+std::to_string(g_favorites.size()+1)).c_str(),"Favorite"),"fill bounded favorites");
  check(!add("10.0.2.1","overflow"),"favorites limit enforced");favorite_clear();
  check(servers_commit(),"full favorites persist");pso_cfg_load(L.ini.c_str());servers_open();check(g_favorites.size()==32,"all 32 favorites reload");
  // Exercise real native layouts and controller focus with enough rows to scroll.
  L.doc->Show();
  for(const auto size:{Rml::Vector2i(1280,720),Rml::Vector2i(960,720)}) {
    SDL_SetWindowSize(pso_gfx_window(),size.x,size.y);
    for(int i=0;i<10;++i){aurora_update();if(aurora_begin_frame())aurora_end_frame();SDL_Delay(20);}
    ctx->Update();show_page(Page::Main);ctx->Update();
    check(nav_ok(L.doc->GetElementById("btn-servers")),"Servers main button visible");
    render_ui();capture(out/("main_"+std::to_string(size.x)+".png"));
    click("btn-options");
    for(int tab=0;tab<4;++tab) {
      show_tab(tab);ctx->Update();
      render_ui();capture(out/("options_"+std::to_string(tab)+"_"+std::to_string(size.x)+".png"));
      check(nav_ok(L.doc->GetElementById("btn-options-back")),"Options footer visible on every tab");
      check(L.doc->GetElementById("options-buttons")->GetAbsoluteOffset().y+L.doc->GetElementById("options-buttons")->GetOffsetHeight()<ctx->GetDimensions().y,"Options footer fits native window");
    }
    click("btn-options-back");click("btn-servers");ctx->Update();
    check(L.doc->GetElementById("servers-buttons")->GetAbsoluteOffset().y+L.doc->GetElementById("servers-buttons")->GetOffsetHeight()<ctx->GetDimensions().y,"Servers footer fits native window");
    render_ui();capture(out/("servers_"+std::to_string(size.x)+".png"));
    nav_set("favorite-Use-31");ctx->Update();
    check(L.doc->GetElementById("favorites-list")->GetScrollTop()>0,"controller focus scrolls to final favorite");
    nav_activate();check(server_field("opt-dns")==g_favorites[31].address,"controller activates favorite");
    nav_set("btn-servers-cancel");nav_move(3);check(N.id=="btn-servers-back","controller reaches Save from Cancel");
    nav_back();check(L.page==Page::Main,"controller Back saves and returns");
  }
  // Filling unrelated settings must report failure before changing any stored values.
  servers_open();
  // Exercise config capacity with a missing DNS key in a separate in-memory fixture.
  g_pso_cfg_n=0;for(int i=0;i<PSO_CFG_MAX_ENTRIES;++i)pso_cfg_set(("other.key"+std::to_string(i)).c_str(),"preserve");
  const auto full=std::vector<PsoCfgEntry>(g_pso_cfg,g_pso_cfg+g_pso_cfg_n);
  check(!servers_commit()&&g_pso_cfg_n==PSO_CFG_MAX_ENTRIES&&!memcmp(full.data(),g_pso_cfg,sizeof g_pso_cfg),"full INI rejected without corrupting unrelated settings");
  pso_cfg_load(L.ini.c_str());
  L.doc->Close();ctx->Update();L.doc=nullptr;
  L.overlay=false;changes.clear();option("audio.master_volume",false);check(changes.empty(),"launcher edits remain pending for boot");
  const auto ini=L.ini;_putenv_s("PSO_INI_PATH",ini.c_str());
  check(overlay_options_open(argv[2])!=0,"real in-game Options entry opens");ctx->Update();
  check(g_tab==0&&L.page==Page::Options&&nav_ok(L.doc->GetElementById("tab-btn-enhance")),"in-game Options starts on Enhance");
  show_tab(2);ctx->Update();const int volume=pso_cfg_get_int("audio.master_volume",100);
  option("audio.master_volume",false);check(changes["audio.master_volume"]==std::to_string(volume-10),"moved tabs retain live audio callback");
  L.doc->GetElementById("btn-options-cancel")->Click();check(!overlay_options_frame(0),"in-game Cancel closes page");
  check(changes["audio.master_volume"]==std::to_string(volume),"in-game Cancel restores volume");
  _putenv_s("PSO_INI_PATH","");
  pso_gfx_shutdown();printf("PASS: %u real launcher live/options/servers/layout checks\n",checks);return 0;
 } catch(const std::exception& e) { fprintf(stderr,"FAIL: %s\n",e.what());if(L.doc){L.doc->Close();L.doc=nullptr;}pso_gfx_shutdown();return 1; }
}
