// Real RmlUi Options and SDL virtual gamepad; isolated INI, no game/disc required.
#include "../caelum/gfx/pso_launcher.cpp"
#include "../caelum/gfx/voice/voice_engine.h"
#include "../caelum/runtime/pso_mod_api.h"
extern "C" int pso_mod_api_v1(PsoModApi* out,unsigned size);
extern "C" void pso_mod_async(int on);
extern "C" int pso_mod_manifest_poll(void);
#include <set>
#include <stdexcept>
#ifndef _WIN32   /* Linux build of this check */
#include <stdlib.h>
static int _putenv_s(const char* k,const char* v){return setenv(k,v,1);}
#endif
extern "C" int pso_overlay_frame_begin(void);
extern "C" int pso_overlay_captures_input(void);
static unsigned checks;
static void check(bool ok,const char* message) {
  ++checks; if(!ok)throw std::runtime_error(message);
}
static void pump() {
  for(int i=0;i<4;++i){aurora_update();SDL_UpdateJoysticks();SDL_Delay(10);}
  aurora::rmlui::get_context()->Update();
}
static std::string row_key(Rml::Element* e) {
  for(auto* p=e;p;p=p->GetParentNode()) {
    auto id=p->GetId();
    if(id=="options-tabs"||id=="options-buttons"||id.rfind("orow-",0)==0)return id;
  }
  return e->GetId();
}
int main(int argc,char** argv) {
 try {
  if(argc!=3||std::filesystem::exists(argv[2]))return 2;
  const std::string assets=argv[1],ini=argv[2];
  _putenv_s("PSO_LAUNCHER_DIR",assets.c_str());
  pso_cfg_load(ini.c_str());pso_cfg_save();
  SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
  static unsigned char ram[24*1024*1024];
  check(pso_gfx_init(ram,sizeof ram,"Caelum private Options navigation check")!=0,"GFX init");
  L=Launcher();L.dir=assets;L.ini=ini;
  check(load_font(assets),"font");
  auto* ctx=aurora::rmlui::get_context();
  L.doc=ctx->LoadDocument(assets+"/launcher.rml");check(L.doc!=nullptr,"Options document");
  build_option_rows();bind_page_events();SDL_AddEventWatch(capture_key_event,nullptr);
  lang_picker_build();
  check(L.doc->GetElementById("lang-cycle")->IsClassSet("short-button"),"compact language selector uses short-button artwork class");
  // Keep the navigation fixture's existing footer-wrap expectations: the
  // language-picker control is audited separately from the Options page.
  L.doc->RemoveChild(L.doc->GetElementById("lang-picker"));
  Rml::ElementList compactSteps;L.doc->QuerySelectorAll(compactSteps,"button.ostep");
  check(!compactSteps.empty(),"Options step controls exist");
  for(auto* e:compactSteps)check(e->IsClassSet("short-button"),"every +/- control uses short-button artwork class");
  {   // Mouse Sensitivity lives in Controller Setup's settings column since 2026-11-20 (not in Options > Misc)
    for(size_t i=0;i<g_opts.size();++i)check(!g_opts[i].key||std::string(g_opts[i].key)!="input.mouse_sensitivity","mouse sensitivity left the Options tabs");
    for(const char* id:{"btn-mouse-less","btn-mouse-more","mouse-sens-value","btn-cstick-camera","btn-controls-device","controls-right"})
      check(L.doc->GetElementById(id)!=nullptr,"Controller Setup settings column has its controls");
    pso_cfg_set_int("input.mouse_sensitivity",100);
    for(int value=90;value>=0;value-=10){check(mouse_sensitivity_click("btn-mouse-less"),"mouse step handled");check(mouse_sensitivity()==value,"mouse sensitivity steps down to zero");}
    mouse_sensitivity_click("btn-mouse-less");check(mouse_sensitivity()==0,"mouse sensitivity stops at zero");
    mouse_sensitivity_click("btn-mouse-more");check(mouse_sensitivity()==10,"mouse sensitivity can be reenabled");
    pso_cfg_set_int("input.mouse_sensitivity",400);check(mouse_sensitivity()==100,"legacy high sensitivity displays the supported maximum");
    pso_cfg_set_int("input.mouse_sensitivity",100);pso_gfx_set_mouse_sensitivity(100);
    check(kInputs[kFpvInput].name==std::string("FPV")&&kMenuInput==kFpvInput+1&&kMenuInput==kInputCount-1&&
          kInputs[kMenuInput].name==std::string("MENU"),"In-game Menu is the last mappable input, below 1st Person View");
    pso_cfg_set("input.key.FPV","");pso_cfg_set("input.pad.FPV","");
    check(pso_launcher_fpv_scancode()==SDL_SCANCODE_TAB&&pso_launcher_fpv_button()==SDL_GAMEPAD_BUTTON_RIGHT_STICK,"1st Person View defaults: Tab and the right stick pressed in");
    pso_cfg_set("input.pad.FPV","-2");check(pso_launcher_fpv_button()<0,"a cleared 1st Person View button stays cleared");
    pso_cfg_set("input.pad.FPV","");
    pso_cfg_set("input.key.MENU","");pso_cfg_set("input.pad.MENU","");
    check(pso_launcher_menu_scancode()==SDL_SCANCODE_ESCAPE&&pso_launcher_menu_button()==SDL_GAMEPAD_BUTTON_GUIDE,"In-game Menu defaults: Esc and the Guide button");
    pso_cfg_set_int("input.key.MENU",SDL_SCANCODE_F10);pso_cfg_set_int("input.pad.MENU",SDL_GAMEPAD_BUTTON_BACK);
    check(pso_launcher_menu_scancode()==SDL_SCANCODE_F10&&pso_launcher_menu_button()==SDL_GAMEPAD_BUTTON_BACK,"In-game Menu can be remapped");
    pso_cfg_set("input.pad.MENU","-2");check(pso_launcher_menu_button()<0,"a cleared In-game Menu button stays cleared");
    pso_cfg_set("input.key.MENU","0");check(pso_launcher_menu_scancode()==SDL_SCANCODE_ESCAPE,"In-game Menu with nothing bound still opens on Esc");
    pso_cfg_set_int("input.key.MENU",SDL_SCANCODE_LCTRL);check(pso_launcher_menu_scancode()==SDL_SCANCODE_ESCAPE,"a reserved key is not used for In-game Menu");
    pso_cfg_set("input.key.MENU","");pso_cfg_set("input.pad.MENU","");
  }
  g_favorites={{"192.0.2.1","Private layout check"}};refresh_favorites();
  for(const char* action:{"Use","Edit","Remove"})
    check(L.doc->GetElementById(std::string("favorite-")+action+"-0")->IsClassSet("short-button"),"every compact favorite action uses short-button artwork class");
  for(const char* id:{"btn-start","btn-options-back","tab-btn-video","tab-player1","btn-controls-device","btn-favorite-add","btn-mods-install"})
    check(!L.doc->GetElementById(id)->IsClassSet("short-button"),"regular buttons and tabs keep their artwork class");
  L.doc->Show();show_page(Page::Options);show_tab(0);refresh_options();pump();
  SDL_VirtualJoystickDesc desc;SDL_INIT_INTERFACE(&desc);
  desc.type=SDL_JOYSTICK_TYPE_GAMEPAD;desc.naxes=6;desc.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;
  desc.button_mask=(1u<<SDL_GAMEPAD_BUTTON_COUNT)-1;desc.axis_mask=63;
  desc.vendor_id=0x1209;desc.product_id=0xEE36;desc.name="PSO Options check";
  auto id=SDL_AttachVirtualJoystick(&desc);auto* joy=SDL_OpenJoystick(id);check(joy!=nullptr,"virtual pad");
  SDL_SetJoystickVirtualAxis(joy,4,-32768);SDL_SetJoystickVirtualAxis(joy,5,-32768);pump();
  int index=-1;
  for(unsigned i=0;i<PADCount();++i)if(auto* pad=PADGetSDLGamepadForIndex(i))if(SDL_GetGamepadID(pad)==id)index=int(i);
  check(index>=0,"Aurora discovers virtual pad");PADSetPortForIndex(index,0);
  pso_cfg_set("input.device","");g_devices_dirty=true;pso_launcher_apply_input();
  auto tick=[&](){pump();nav_update();ctx->Update();};
  auto button=[&](SDL_GamepadButton b,bool down){SDL_SetJoystickVirtualButton(joy,b,down);tick();};
  auto press=[&](SDL_GamepadButton b){button(b,true);button(b,false);};
  auto axis=[&](int a,int v){SDL_SetJoystickVirtualAxis(joy,a,Sint16(v));tick();};
  N=Nav();tick();tick();check(N.armed,"pad arms after release");
  for(bool overlay:{false,true}) {
    L.overlay=overlay;show_page(Page::Options);show_tab(0);refresh_options();tick();
    check(L.doc->IsClassSet("ingame-options")==overlay,"background class only in overlay");
    check(L.doc->GetElementById("bg")->IsVisible(true)!=overlay,"disc image visible only in launcher Options");
    {  // user 2026-11-17: in-game Options tints the game 85-94% so bright scenes cannot drown the text
      const int alpha=L.doc->GetComputedValues().background_color().alpha;
      check(overlay ? alpha>=217&&alpha<=240 : alpha!=0,"overlay Options backdrop 85-94% opaque, launcher unchanged");
    }
    // every tab, and on Enhance every section (one is shown at a time)
    for(int tab=0;tab<4;++tab) for(int section=0;section<(tab==0?int(g_subNames.size()):1);++section) {
      show_tab(tab);if(tab==0)show_sub(section);refresh_options();tick();
      const char* ids[]={"tab-btn-enhance","tab-btn-video","tab-btn-audio","tab-btn-misc"};
      nav_set(ids[tab]);
      std::set<std::string> expected,visited;
      for(auto* e:nav_list())expected.insert(row_key(e));
      check(expected.size()>2,"tab has options between header and footer");
      press(SDL_GAMEPAD_BUTTON_DPAD_UP);
      check(row_key(L.doc->GetElementById(N.id))=="options-buttons","Up from top wraps to footer");
      check(N.id=="btn-options-cancel","Up wraps to final menu item");
      press(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
      check(row_key(L.doc->GetElementById(N.id))=="options-tabs","Down from footer wraps to top");
      check(N.id=="tab-btn-enhance","Down wraps to first menu item");
      for(size_t n=0;n<expected.size();++n) {
        auto* e=L.doc->GetElementById(N.id);check(nav_ok(e),"navigation target visible and enabled");
        check(visited.insert(row_key(e)).second,"each row visited once per loop");
        press(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
      }
      check(visited==expected&&row_key(L.doc->GetElementById(N.id))=="options-tabs","every active row reachable through scroll viewport");
    }
    show_tab(0);show_sub(0);refresh_options();tick();
    for(int n=1;n<=4;++n){press(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);check(g_tab==n%4,"right shoulder cycles all tabs");}
    for(int n=1;n<=4;++n){press(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);check(g_tab==(4-n)%4,"left shoulder cycles all tabs");}
    button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,true);int held=g_tab;
    tick();tick();check(g_tab==held,"holding shoulder does not repeat");button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,false);
    for(int n=0;n<4;++n){int before=g_tab;axis(5,32767);check(g_tab==(before+1)%4,"right trigger cycles tabs");axis(5,-32768);}
    for(int n=0;n<4;++n){int before=g_tab;axis(4,32767);check(g_tab==(before+3)%4,"left trigger cycles tabs");axis(4,-32768);}
    int before=g_tab;axis(5,32767);axis(5,-10000);axis(5,32767);
    check(g_tab==(before+1)%4,"trigger hysteresis prevents repeated switching");axis(5,-32768);
    SDL_SetJoystickVirtualButton(joy,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,true);
    SDL_SetJoystickVirtualButton(joy,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,true);before=g_tab;tick();
    check(g_tab==before,"simultaneous left and right cancel");
    SDL_SetJoystickVirtualButton(joy,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,false);button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,false);
  }
  // Enhance sections and the lighting preset row
  L.overlay=false;show_page(Page::Options);show_tab(0);refresh_options();tick();
  check(g_subNames.size()==4,"Enhance has four sections");
  for(int s=0;s<int(g_subNames.size());++s) {
    check(option_click("esub-btn-"+std::to_string(s),&apply_window),"section button handled");tick();
    for(int k=0;k<int(g_subNames.size());++k)
      check(L.doc->GetElementById("esub-"+std::to_string(k))->IsVisible(true)==(k==s),"only the chosen Enhance section is shown");
    check(L.doc->GetElementById("esub-btn-"+std::to_string(s))->IsClassSet("sel"),"chosen section button highlighted");
  }
  {
    size_t row=0;for(size_t i=0;i<g_opts.size();++i)if(g_opts[i].kind==OK::LightPreset)row=i;
    const std::string preset="o-"+std::to_string(row);
    for(const char* k:kLightKeys)pso_cfg_set_int(k,0);
    check(light_preset()==0,"all lighting off is the Off preset");
    for(int p=1;p<=4;++p) {
      option_click(preset,&apply_window);check(light_preset()==p%4,"preset row steps Off, Low, Medium, High");
      for(int k=0;k<kLightToggles;++k)check(pso_cfg_get_int(kLightKeys[k],0)==kLightPresets[p%4][k],"preset sets each lighting option");
      if(p%4)check(pso_cfg_get_int(kLightKeys[kLightToggles],1)==kLightPresets[p%4][kLightToggles],"preset sets the lighting shadow quality");
    }
    pso_cfg_set_int("video.scene_bounce",1);check(light_preset()==4,"a hand-made mix shows Custom");
    option_click(preset,&apply_window);check(light_preset()==1,"Custom steps on to Low");
    for(const char* k:kLightKeys)pso_cfg_set_int(k,0);pso_cfg_save();
  }
  if(const char* hold=std::getenv("PSO_OPTIONS_CHECK_HOLD")) {   // for a screenshot: keep one section on screen
    show_sub(std::atoi(hold));refresh_options();
    static unsigned char fifo[256*1024];bool gx=false;
    for(int n=0;n<300;++n) {   // drawn frames, as the launcher's own loop does
      aurora_update();ctx->Update();
      if(!aurora_begin_frame())continue;
      if(!gx){GXAuroraSetGuestMemory(nullptr,0);GXInit(fifo,sizeof fifo);gx=true;}
      lang_frame();aurora_end_frame();SDL_Delay(16);
    }
    pso_gfx_shutdown();return 0;
  }
  {  // Controller Setup (2026-11-20): two columns - the inputs (about 70%), the input settings (about 30%)
    L.overlay=false;L.player=0;show_page(Page::Controls);refresh_controls();tick();tick();
    const std::string lastId="row-"+std::to_string(kFpvInput);
    auto* last=L.doc->GetElementById(lastId);
    check(last!=nullptr&&last->GetChild(0)->GetInnerRML()=="1st Person View","1st Person View is the list's last row");
    check(last->GetChild(1)->GetInnerRML()=="Tab","its default key is Tab");
    check(last->GetChild(2)->GetInnerRML()==PADGetNativeButtonName(SDL_GAMEPAD_BUTTON_RIGHT_STICK),"its default gamepad button is the right stick pressed in");
    check(L.doc->GetElementById("row-"+std::to_string(kInputCount))==nullptr,"no row after it");
    auto span=[&](const char* id,float& x0,float& x1){auto* e=L.doc->GetElementById(id);x0=e->GetAbsoluteOffset(Rml::BoxArea::Border).x;x1=x0+e->GetOffsetWidth();};
    float l0,l1,r0,r1;span("controls-left",l0,l1);span("controls-right",r0,r1);
    check(r0>=l1&&r1-r0<l1-l0,"settings column right of the inputs, and narrower");
    const float share=(l1-l0)/(r1-l0);check(share>0.64f&&share<0.76f,"about a 70 / 30 split");
    nav_set("row-0");press(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    check(N.id=="btn-controls-device"||N.id=="btn-cstick-camera"||N.id=="btn-mouse-less"||N.id=="btn-mouse-more","Right from the list reaches the settings column");
    std::set<std::string> seen;
    for(int n=0;n<8;++n){seen.insert(N.id);press(SDL_GAMEPAD_BUTTON_DPAD_DOWN);}
    check(seen.count("btn-cstick-camera")&&(seen.count("btn-mouse-less")||seen.count("btn-mouse-more")),"Down walks the settings column");
    nav_set("btn-mouse-less");press(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);check(N.id=="btn-mouse-more","Right from - reaches +");
    press(SDL_GAMEPAD_BUTTON_DPAD_LEFT);check(N.id=="btn-mouse-less","Left from + returns to -");
    press(SDL_GAMEPAD_BUTTON_DPAD_LEFT);check(N.id.rfind("row-",0)==0||N.id.rfind("tab-player",0)==0,"Left from the settings column returns to the inputs");
    L.player=1;refresh_controls();tick();
    check(L.doc->GetElementById(lastId)==nullptr,"player 2 has no PC-only inputs");
    L.player=0;refresh_controls();tick();
  }
  {  // Servers page (user 2026-11-17): Clear was nearly unreachable (Nickname -> Cancel) and Right on Add favorite
     // jumped up to DNS. Rows: DNS / each favorite's actions / editor fields / Add, Clear / Save, Cancel.
    L.overlay=false;show_page(Page::Servers);g_favorites={{"192.0.2.1","Nav check"}};refresh_favorites();tick();tick();
    nav_set("favorite-name");
    press(SDL_GAMEPAD_BUTTON_DPAD_DOWN);check(N.id=="btn-favorite-clear","Servers: Down from Nickname reaches Clear");
    press(SDL_GAMEPAD_BUTTON_DPAD_DOWN);check(N.id=="btn-servers-cancel","Servers: Down from Clear reaches Cancel");
    press(SDL_GAMEPAD_BUTTON_DPAD_UP);check(N.id=="btn-favorite-clear","Servers: Up from Cancel returns to Clear");
    press(SDL_GAMEPAD_BUTTON_DPAD_LEFT);check(N.id=="btn-favorite-add","Servers: Left from Clear reaches Add favorite");
    press(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);check(N.id=="btn-favorite-clear","Servers: Right from Add favorite reaches Clear");
    press(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);check(N.id=="btn-favorite-clear","Servers: Right at the row's end stays");
    press(SDL_GAMEPAD_BUTTON_DPAD_LEFT);press(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    check(N.id=="btn-servers-back","Servers: Down from Add favorite reaches Save and Return");
    press(SDL_GAMEPAD_BUTTON_DPAD_UP);press(SDL_GAMEPAD_BUTTON_DPAD_UP);
    check(N.id=="favorite-address","Servers: Up from Add favorite reaches the address field");
    press(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);check(N.id=="favorite-name","Servers: Right from the address reaches Nickname");
    press(SDL_GAMEPAD_BUTTON_DPAD_UP);
    check(N.id.rfind("favorite-",0)==0&&N.id.size()>2&&N.id.substr(N.id.size()-2)=="-0","Servers: Up from Nickname reaches the favorite's buttons");
    press(SDL_GAMEPAD_BUTTON_DPAD_UP);check(N.id=="opt-dns","Servers: Up from the favorites reaches DNS");
    nav_set("favorite-name");   // the stick, a little off straight down: still Clear
    axis(SDL_GAMEPAD_AXIS_LEFTY,30000);axis(SDL_GAMEPAD_AXIS_LEFTX,9000);axis(SDL_GAMEPAD_AXIS_LEFTY,0);axis(SDL_GAMEPAD_AXIS_LEFTX,0);
    check(N.id=="btn-favorite-clear","Servers: stick down from Nickname reaches Clear");
    g_favorites.clear();refresh_favorites();
  }
  show_sub(0);
  L.overlay=false;show_page(Page::Options);options_snapshot();
  pso_cfg_set_int("video.shadow_quality",2);pso_cfg_save();
  press(SDL_GAMEPAD_BUTTON_GUIDE);check(L.page==Page::Main&&!L.have_snapshot,"launcher Guide activates Save and Return");
  check(!L.doc->IsClassSet("ingame-options"),"launcher background restored after Options");
  pso_cfg_load(ini.c_str());check(pso_cfg_get_int("video.shadow_quality",0)==2,"Guide retains saved settings");
  L.doc->Close();L.doc=nullptr;SDL_RemoveEventWatch(capture_key_event,nullptr);ctx->Update();
  _putenv_s("PSO_INI_PATH",ini.c_str());
  // GFX initialization installed the overlay event watch. The launcher's Guide
  // event is still queued there; consume it to open the real overlay menu.
  check(pso_overlay_frame_begin()!=0,"open overlay through Guide event");pump();
  {  // Voice Chat (user 2026-11-17): greyed out offline and on servers without voice chat; choosing it then only shows a
     // short note; a server's voice configuration (F2 0x10) enables it until the connection ends
    Rml::Element *vb=nullptr,*hint=nullptr,*vbox=nullptr;
    auto* rctx=aurora::rmlui::get_context();
    for(int i=0;i<rctx->GetNumDocuments();++i)if(auto* d=rctx->GetDocument(i))if(auto* e=d->GetElementById("ov-voice")){
      vb=e;hint=d->GetElementById("ov-voice-hint");vbox=d->GetElementById("ov-voice-box");}
    check(vb&&hint&&vbox,"in-game menu has the Voice Chat button and its note");
    check(vb->IsClassSet("off")&&hint->IsClassSet("hidden"),"Voice Chat greyed out offline, no note yet");
    press(SDL_GAMEPAD_BUTTON_DPAD_DOWN);pso_overlay_frame_begin();
    press(SDL_GAMEPAD_BUTTON_SOUTH);pso_overlay_frame_begin();pump();
    check(!hint->IsClassSet("hidden")&&vbox->IsClassSet("hidden"),"choosing the greyed button shows the note, not the panel");
    const char cfg[]="v=1\nself=7\n";
    pso_voice_server(0x10,cfg,sizeof cfg-1);pso_overlay_frame_begin();
    check(!vb->IsClassSet("off"),"a server's voice configuration enables Voice Chat");
    pso_voice_online(0);pso_overlay_frame_begin();
    check(vb->IsClassSet("off"),"leaving the server greys it out again");
    press(SDL_GAMEPAD_BUTTON_DPAD_UP);pso_overlay_frame_begin();   // back on Return to Game for the steps below
  }
  // menu order (2026-11-16): Return to Game, Voice Chat, Options, ...
  press(SDL_GAMEPAD_BUTTON_DPAD_DOWN);pso_overlay_frame_begin();
  press(SDL_GAMEPAD_BUTTON_DPAD_DOWN);pso_overlay_frame_begin();
  press(SDL_GAMEPAD_BUTTON_SOUTH);pso_overlay_frame_begin();pump();
  check(L.doc&&L.overlay&&L.page==Page::Options,"real overlay Options entry");
  press(SDL_GAMEPAD_BUTTON_GUIDE);pso_overlay_frame_begin();
  check(!L.doc&&!L.have_snapshot,"overlay Guide event activates Save and Return and closes Options");
  pso_cfg_load(ini.c_str());check(pso_cfg_get_int("video.shadow_quality",0)==2,"overlay Guide retains settings");
  {  // Server modpacks (user 2026-11-17): the question, the download and Retry / Cancel in the game's menu box with the
     // gamepad, not native windows; the exe polls the answer (pso_mod_manifest_poll) while the game keeps running
    PsoModApi api{};check(pso_mod_api_v1(&api,sizeof api)==1,"mod API");
    pso_mod_async(1);api.online(1);
    const std::string list="CMOD1\n"+std::string(64,'a')+"\tNav check pack\thttp://127.0.0.1:9/nav_check.zip\n";
    Rml::ElementDocument* ov=nullptr;
    auto* rctx=aurora::rmlui::get_context();
    for(int i=0;i<rctx->GetNumDocuments();++i)if(auto* d=rctx->GetDocument(i))if(d->GetElementById("ov-notice"))ov=d;
    check(ov!=nullptr,"in-game menu document");
    auto shown=[&](const char* id){auto* e=ov->GetElementById(id);return e&&!e->IsClassSet("hidden")&&e->IsVisible(true);};
    auto inner=[&](const char* id){auto* e=ov->GetElementById(id);return e?std::string(e->GetInnerRML()):std::string();};
    check(api.manifest(list.data(),unsigned(list.size()))==3,"a missing server modpack is asked about in the game");
    pso_overlay_frame_begin();pump();pso_overlay_frame_begin();
    check(shown("ov-notice")&&inner("title")=="Server modpacks"&&inner("notice-text").find("Nav check pack")!=std::string::npos,
          "the in-game box names the pack");
    check(shown("ov-notice-ok")&&inner("ov-notice-ok")=="Download"&&shown("ov-notice-cancel"),"with Download and Cancel");
    check(pso_mod_manifest_poll()==3,"no answer yet: the exe keeps waiting");
    press(SDL_GAMEPAD_BUTTON_EAST);pso_overlay_frame_begin();
    check(pso_mod_manifest_poll()==0,"B (Cancel) refuses the server's packs");
    check(api.manifest(list.data(),unsigned(list.size()))==3,"asked again");
    pso_overlay_frame_begin();pump();pso_overlay_frame_begin();
    press(SDL_GAMEPAD_BUTTON_SOUTH);pso_overlay_frame_begin();   // A on Download (focused)
    int r=3;
    for(int i=0;i<400&&r==3&&inner("title")!="Mod download failed";++i){r=pso_mod_manifest_poll();pso_overlay_frame_begin();pump();SDL_Delay(10);}
    check(r==3&&inner("title")=="Mod download failed"&&inner("ov-notice-ok")=="Retry"&&shown("ov-notice-cancel"),
          "a failed download offers Retry / Cancel in the game");
    press(SDL_GAMEPAD_BUTTON_EAST);pso_overlay_frame_begin();
    check(pso_mod_manifest_poll()==0,"Cancel after the failure refuses");
    api.online(0);pso_mod_async(0);
  }
  {  // In-game Menu (user 2026-12-15): the overlay opens and closes with the remappable input (default Esc / Guide)
    auto key=[&](SDL_Scancode sc){
      for(bool down:{true,false}){SDL_Event e{};e.type=down?SDL_EVENT_KEY_DOWN:SDL_EVENT_KEY_UP;e.key.scancode=sc;
        e.key.key=SDL_GetKeyFromScancode(sc,SDL_KMOD_NONE,false);e.key.down=down;SDL_PushEvent(&e);}
      pso_overlay_frame_begin();pump();pso_overlay_frame_begin();};
    // (SDL holds a quick Guide release back ~250 ms - SDL_MINIMUM_GUIDE_BUTTON_DELAY_MS - and drops a press inside it:
    //  wait that out after every press, as a player's own presses do)
    auto pad=[&](SDL_GamepadButton b){press(b);pso_overlay_frame_begin();pump();pso_overlay_frame_begin();
      SDL_Delay(300);pump();pso_overlay_frame_begin();};
    auto open=[&]{return pso_overlay_captures_input()!=0;};
    for(int i=0;i<8&&open();++i)key(SDL_SCANCODE_ESCAPE);
    check(!open(),"overlay closed before the In-game Menu checks");
    pso_cfg_set_int("input.key.MENU",SDL_SCANCODE_F10);pso_cfg_set_int("input.pad.MENU",SDL_GAMEPAD_BUTTON_BACK);
    key(SDL_SCANCODE_ESCAPE);check(!open(),"remapped In-game Menu: Esc no longer opens the menu");
    pad(SDL_GAMEPAD_BUTTON_GUIDE);check(!open(),"remapped In-game Menu: Guide no longer opens the menu");
    key(SDL_SCANCODE_F10);check(open(),"remapped In-game Menu key opens the menu");
    key(SDL_SCANCODE_F10);check(!open(),"remapped In-game Menu key closes it again");
    pad(SDL_GAMEPAD_BUTTON_BACK);check(open(),"remapped In-game Menu button opens the menu");
    pad(SDL_GAMEPAD_BUTTON_BACK);check(!open(),"remapped In-game Menu button closes it again");
    key(SDL_SCANCODE_F10);check(open(),"menu open again");
    key(SDL_SCANCODE_ESCAPE);check(!open(),"Esc still backs out of the open menu");
    pso_cfg_set("input.key.MENU","");pso_cfg_set("input.pad.MENU","");
    key(SDL_SCANCODE_ESCAPE);check(open(),"default In-game Menu: Esc opens");
    key(SDL_SCANCODE_ESCAPE);check(!open(),"default: Esc closes");
    pad(SDL_GAMEPAD_BUTTON_GUIDE);check(open(),"default In-game Menu: Guide opens");
    pad(SDL_GAMEPAD_BUTTON_GUIDE);check(!open(),"default: Guide closes");
    key(SDL_SCANCODE_F10);check(!open(),"default: F10 does nothing");
  }
  SDL_CloseJoystick(joy);SDL_DetachVirtualJoystick(id);
  pso_gfx_shutdown();
  printf("PASS: %u real Options document / virtual gamepad checks\n",checks);return 0;
 }catch(const std::exception& e){fprintf(stderr,"FAIL after %u checks: %s\n",checks,e.what());if(L.doc){L.doc->Close();L.doc=nullptr;}pso_gfx_shutdown();return 1;}
}
