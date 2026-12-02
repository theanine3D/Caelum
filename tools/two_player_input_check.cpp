/* Real launcher/PAD integration; no disc, saves, network or OS input injection.
 * Usage: pso_input_check <launcher assets> <new private ini> [visual seconds] [title snapshots...]. */
#include "../caelum/gfx/pso_launcher.cpp"
#include "../caelum/gfx/pso_gfx_input.h"
#include <set>
#include <fstream>
#include <iterator>
static std::string file_bytes(const std::string& path) {
  std::ifstream f(path,std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f),{});
}
static BOOL empty_preferences(u32,u32* state,char*,u32,char*,u32) {*state=0;return TRUE;}
static void ignore_save(u32,u32,const char*,const char*) {}
static int checks,failures;
static void check(bool ok,const char* what) {
  checks++;if(!ok){failures++;printf("FAIL: %s\n",what);fflush(stdout);}
}
static void click(const char* id) {
  auto* e=L.doc->GetElementById(id);
  if(!e){check(false,id);return;}
  e->Click();
}
static void pump() {
  for(int i=0;i<4;i++){aurora_update();SDL_UpdateJoysticks();SDL_Delay(10);}
  pso_launcher_apply_input();
}
static unsigned buttons(const unsigned char* p){return(p[0]<<8)|p[1];}
static void read(unsigned char* pads){pump();check(pso_gfx_pads(pads)!=0,"four-port read succeeds");}
static int find_device(SDL_JoystickID id) {
  for(unsigned i=0;i<PADCount();i++) {
    SDL_Gamepad* p=PADGetSDLGamepadForIndex(i);
    if(p && SDL_GetGamepadID(p)==id)return i;
  }
  return -1;
}
int main(int argc,char** argv) {
  if(argc<3)return 2;
  bool title_cases=true;
  for(unsigned scene:{2u,4u,6u,7u,9u,10u,11u,13u,22u,23u,25u}) {
    title_cases &= pso_input_on_title(scene,0)!=0;
    for(unsigned mode=1;mode<=32;mode++)title_cases &= !pso_input_on_title(scene,mode);
  }
  check(title_cases,"title mode recognized in every shared session scene, excluding other menu modes");
  check(pso_input_mouse_buttons(SDL_BUTTON_LMASK,pso_input_on_title(10,0))==(PAD_BUTTON_A|PAD_BUTTON_START),
        "cold title left-click supplies A plus Start");
  check(pso_input_mouse_buttons(SDL_BUTTON_LMASK,pso_input_on_title(9,0))==(PAD_BUTTON_A|PAD_BUTTON_START),
        "post-online title left-click supplies A plus Start");
  bool gameplay=true;
  for(unsigned scene:{1u,3u,5u,14u,15u,24u,26u})
    gameplay &= !pso_input_on_title(scene,0) && pso_input_mouse_buttons(SDL_BUTTON_LMASK,pso_input_on_title(scene,0))==PAD_BUTTON_A;
  check(gameplay,"gameplay/lobby left-click stays A even with stale title-mode zero");
  check(pso_input_mouse_buttons(SDL_BUTTON_RMASK,1)==PAD_BUTTON_B &&
        pso_input_mouse_buttons(SDL_BUTTON_MMASK,1)==0 && pso_input_mouse_buttons(0,1)==0,
        "right-click remains B, middle click and released buttons do not press Start");
  for(int arg=4;arg<argc;arg++) {
    const std::string snapshot=file_bytes(argv[arg]);
    unsigned cpu_bytes=0;
    if(snapshot.size()>=12)std::memcpy(&cpu_bytes,snapshot.data()+8,4);
    const size_t ram_offset=32u+size_t(cpu_bytes);
    const bool valid=snapshot.size()>=ram_offset+24*1024*1024 && !snapshot.compare(0,8,"PSOSNAP2");
    check(valid,"title regression snapshot has valid RAM layout");
    if(!valid)continue;
    auto word=[&](unsigned address) {
      const auto* p=reinterpret_cast<const unsigned char*>(snapshot.data()+ram_offset+address-0x80000000u);
      return unsigned(p[0])<<24|unsigned(p[1])<<16|unsigned(p[2])<<8|p[3];
    };
    const unsigned scene=word(0x80496520),mode=word(0x8057a740);
    check(pso_input_on_title(scene,mode)!=0,"actual saved title state recognized");
    check((pso_input_mouse_buttons(SDL_BUTTON_LMASK,pso_input_on_title(scene,mode))&PAD_BUTTON_START)!=0,
          "actual saved title state gives left-click Start");
    printf("title snapshot: scene %u, mode %u, left-click A+Start\n",scene,mode);
  }
  /* Refuse to reuse a config. Never read or change the player package. */
  FILE* existing=fopen(argv[2],"rb");if(existing){fclose(existing);return 2;}
  pso_cfg_load(argv[2]);
  char* prefs=SDL_GetPrefPath(nullptr,"ReRoll two-player private input check");
  std::string legacyPath=std::string(prefs)+"controller_ports.dat";SDL_free(prefs);
  const std::string legacyBefore=file_bytes(legacyPath);
  static unsigned char ram[24*1024*1024];
  SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
  if(!pso_gfx_init(ram,sizeof ram,"ReRoll two-player private input check"))return 2;
  static unsigned char fifo[0x10000];GXInit(fifo,sizeof fifo);
  L.dir=argv[1];
  if(!load_font(L.dir))return 2;
  auto* ctx=aurora::rmlui::get_context();
  L.doc=ctx->LoadDocument(L.dir+"/launcher.rml");if(!L.doc)return 2;
  for(const char* id:{"tab-player1","tab-player2","btn-controls-reset","btn-controls-clear","btn-controls-device","btn-controls-back",
                      "btn-controls-profiles","profiles-box"})
    L.doc->GetElementById(id)->AddEventListener("click",&g_click);
  L.doc->GetElementById("control-list")->AddEventListener("click",&g_click);
  show_page(Page::Controls);refresh_controls();L.doc->Show();ctx->Update();
  SDL_AddEventWatch(capture_key_event,nullptr);
  unsigned char pads[48];read(pads);
  check(pso_cfg_get("input.device",nullptr) && pso_cfg_get("input2.device",nullptr),
        "missing INI assignments migrate legacy/default preferences once");
  check(pads[10]==0 && pads[22]==0,"both logical controllers inserted");
  check(pads[34]==255 && pads[46]==255,"ports three and four absent");
  bool blank=true;
  for(const auto& b:g_def_buttons[1])blank&=b.scancode==0;
  for(const auto& a:g_def_axes[1])blank&=a.scancode==0;
  check(blank,"all P2 default keyboard buttons/sticks/triggers are unbound");
  auto check_scroll=[&]() {
    auto* list=L.doc->GetElementById("control-list");
    ctx->Update();list->SetScrollTop(10000);ctx->Update();
    const float top=list->GetScrollTop();auto* row=L.doc->GetElementById("row-19");
    check(top>0,"controls list actually scrolled to lower rows");
    click("row-19");ctx->Update();
    check(L.capture==19 && list->GetScrollTop()==top && L.doc->GetElementById("row-19")==row,
          "starting capture retains row and scroll position");
    g_capture_key=SDL_SCANCODE_ESCAPE;poll_capture();ctx->Update();
    check(L.capture==-1 && list->GetScrollTop()==top,"cancel capture preserves scroll position");
    click("row-19");g_capture_key=SDL_SCANCODE_X;poll_capture();ctx->Update();
    check(L.capture==-1 && current_key(19)==SDL_SCANCODE_X && list->GetScrollTop()==top,
          "completing capture preserves scroll position");
    pso_cfg_save();pso_cfg_load(argv[2]);g_input_dirty=true;pso_launcher_apply_input();
    check(current_key(19)==SDL_SCANCODE_X,"explicit keyboard assignment survives INI reload");
    click("btn-controls-reset");
  };
  check_scroll();
  click("tab-player2");check(L.player==1,"P2 tab selects P2");
  blank=true;for(int i=0;i<kTypingInput;i++)blank&=current_key(i)==0;
  check(blank,"fresh P2 setup shows no assigned keyboard keys");
  check_scroll();
  click("btn-controls-clear");
  bool clear=true;for(int i=0;i<kTypingInput;i++)clear&=current_key(i)==0 && current_pad(i)=="-";
  check(clear,"Clear empties every P2 keyboard/gamepad row");
  check(pso_cfg_save()!=0,"private config saved");
  pso_cfg_load(argv[2]);g_input_dirty=true;pso_launcher_apply_input();
  check(current_key(0)==0,"clear survives reload");
  click("tab-player1");check(current_key(0)==SDL_SCANCODE_X,"clearing P2 preserves P1");
  click("tab-player2");click("btn-controls-reset");
  blank=true;for(int i=0;i<kTypingInput;i++)blank&=current_key(i)==0;
  check(blank,"P2 reset restores blank keyboard defaults");
  click("row-0");
  SDL_Event key{};key.type=SDL_EVENT_KEY_DOWN;key.key.scancode=SDL_SCANCODE_X;
  SDL_PushEvent(&key);pump();poll_capture();
  check(L.capture==-1 && current_key(0)==SDL_SCANCODE_X,"short keyboard tap captured on P2");
  click("tab-player1");check(current_key(0)==SDL_SCANCODE_X,"P2 keyboard rebind preserves P1");
  click("tab-player2");click("btn-controls-reset");

  SDL_JoystickID ids[2];SDL_Joystick* joys[2];
  for(int p=0;p<2;p++) {
    SDL_VirtualJoystickDesc d;SDL_INIT_INTERFACE(&d);
    d.type=SDL_JOYSTICK_TYPE_GAMEPAD;d.naxes=6;d.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;
    d.button_mask=(1u<<SDL_GAMEPAD_BUTTON_COUNT)-1;d.axis_mask=63;
    d.vendor_id=0x1209;d.product_id=0xEE30+p;
    d.name=p ? "PSO check controller 2" : "PSO check controller 1";
    ids[p]=SDL_AttachVirtualJoystick(&d);joys[p]=SDL_OpenJoystick(ids[p]);
    if(!joys[p])return 2;
    SDL_SetJoystickVirtualAxis(joys[p],4,-32768);SDL_SetJoystickVirtualAxis(joys[p],5,-32768);
  }
  pump();
  int indices[2]={find_device(ids[0]),find_device(ids[1])};
  check(indices[0]>=0 && indices[1]>=0,"two virtual gamepads discovered by Aurora");
  if(indices[0]<0 || indices[1]<0)return 2;
  for(int p=0;p<2;p++) {
    pso_cfg_set((input_prefix(p)+"device").c_str(),"");
    PADSetPortForIndex(indices[p],p);
  }
  g_devices_dirty=true;pso_launcher_apply_input();
  check(!std::strcmp(pso_cfg_get("input.device",""),"controller") &&
        !std::strcmp(pso_cfg_get("input2.device",""),"controller"),"physical selections saved to INI");
  check(std::strlen(pso_cfg_get("input.device.guid",""))==32 &&
        std::strlen(pso_cfg_get("input2.device.guid",""))==32,"both stable device GUIDs saved to INI");
  /* Erase in-memory/Aurora assignments without changing the INI, then rebuild
   * them solely from the saved portable config, as in a fresh process. */
  PADSetPortPreferenceCallbacks(empty_preferences,ignore_save);
  PADClearPort(0);PADClearPort(1);
  pso_cfg_load(argv[2]);pso_launcher_configure_input_storage();PADReloadPortPreferences();
  check(PADGetIndexForPort(0)==indices[0] && PADGetIndexForPort(1)==indices[1],
        "INI alone restores both device assignments after in-memory preferences erased");
  PADClearPort(1);
  check(!std::strcmp(pso_cfg_get("input2.device",""),"none"),"keyboard-only selection stored as none in INI");
  PADReloadPortPreferences();check(PADGetIndexForPort(1)==-1,"explicit none survives preference reload");
  PADSetPortForIndex(indices[1],1);g_input_dirty=true;pso_launcher_apply_input();
  printf("devices indices=%d,%d assigned=%d,%d\n",indices[0],indices[1],PADGetIndexForPort(0),PADGetIndexForPort(1));
  SDL_SetJoystickVirtualButton(joys[0],SDL_GAMEPAD_BUTTON_SOUTH,true);
  SDL_SetJoystickVirtualButton(joys[1],SDL_GAMEPAD_BUTTON_EAST,true);
  read(pads);
  printf("virtual raw=%d,%d native=%d,%d guest=%04x,%04x\n",
      SDL_GetJoystickButton(joys[0],SDL_GAMEPAD_BUTTON_SOUTH),SDL_GetJoystickButton(joys[1],SDL_GAMEPAD_BUTTON_EAST),
      PADGetNativeButtonPressed(0),PADGetNativeButtonPressed(1),buttons(pads),buttons(pads+12));
  check(buttons(pads)==PAD_BUTTON_A,"first gamepad drives only P1 A");
  check(buttons(pads+12)==PAD_BUTTON_B,"second gamepad drives only P2 B");
  click("btn-controls-clear");
  SDL_SetJoystickVirtualAxis(joys[1],0,32767);
  SDL_SetJoystickVirtualAxis(joys[1],5,32767);
  read(pads);bool neutral=true;
  for(int i=12;i<22;i++)neutral&=pads[i]==0;
  check(neutral && pads[22]==0,"P2 clear suppresses held button/stick/trigger but remains inserted");
  check(buttons(pads)==PAD_BUTTON_A,"P2 clear keeps P1 live");
  /* Rebind from empty with a real second-device native button via capture. */
  SDL_SetJoystickVirtualButton(joys[0],SDL_GAMEPAD_BUTTON_SOUTH,false);
  SDL_SetJoystickVirtualButton(joys[1],SDL_GAMEPAD_BUTTON_EAST,false);
  SDL_SetJoystickVirtualAxis(joys[1],0,0);SDL_SetJoystickVirtualAxis(joys[1],5,-32768);
  pump();L.capture=0;poll_capture();
  SDL_SetJoystickVirtualButton(joys[1],SDL_GAMEPAD_BUTTON_NORTH,true);pump();poll_capture();
  check(L.capture==-1,"P2 native button captured");
  read(pads);check(buttons(pads+12)==PAD_BUTTON_A && buttons(pads)==0,"rebound P2 button isolated from P1");
  SDL_SetJoystickVirtualButton(joys[1],SDL_GAMEPAD_BUTTON_NORTH,false);pump();
  L.capture=12;SDL_SetJoystickVirtualAxis(joys[1],1,-32768);pump();poll_capture();
  check(L.capture==-1,"P2 native stick captured");
  read(pads);check((signed char)pads[15]>100 && pads[3]==0,"rebound P2 stick has full upward range, P1 neutral");
  SDL_SetJoystickVirtualAxis(joys[1],1,0);pump();
  pso_cfg_save();pso_cfg_load(argv[2]);g_input_dirty=true;pso_launcher_apply_input();
  SDL_SetJoystickVirtualButton(joys[1],SDL_GAMEPAD_BUTTON_NORTH,true);read(pads);
  check(buttons(pads+12)==PAD_BUTTON_A,"native rebind persists across reload");
  SDL_SetJoystickVirtualButton(joys[1],SDL_GAMEPAD_BUTTON_NORTH,false);pump();
  /* Saved profiles: both players' bindings, Gamepad choices and the C-stick camera go through a slot and back. */
  {
    const int g1=PADGetIndexForPort(0),g2=PADGetIndexForPort(1);
    check(g1>=0 && g2>=0 && g1!=g2,"profiles: both ports hold a gamepad before saving");
    pso_cfg_set_int(key_name(0,0).c_str(),SDL_SCANCODE_X);
    pso_cfg_set_int(key_name(3,1).c_str(),SDL_SCANCODE_K);
    pso_cfg_set("input.cstick_camera","0");
    g_input_dirty=true;pso_launcher_apply_input();
    const std::string p2pad=pso_cfg_get(pad_name(0,1).c_str(),"");
    check(!p2pad.empty() && p2pad!="-2","profiles: P2 holds a gamepad button binding to save");
    click("btn-controls-profiles");ctx->Update();
    check(L.profiles_open && !L.doc->GetElementById("profiles-modal")->IsClassSet("hidden"),"profiles: window opens");
    bool inside=!nav_list().empty();
    for(auto* e:nav_list()){bool in=false;for(auto* p=e;p;p=p->GetParentNode())in|=p->GetId()=="profiles-box";inside&=in;}
    check(inside,"profiles: gamepad highlight stays inside the window");
    auto* load=L.doc->GetElementById("profile-load-1");
    check(load && load->HasAttribute("disabled") && !nav_ok(load),"profiles: an empty slot cannot be loaded");
    click("profile-save-1");
    check(profile_used(0) && L.profile_note=="Saved profile 1.","profiles: slot 1 saved");
    check(!std::strcmp(pso_cfg_get("profile1.device1",""),"controller") &&
          !std::strcmp(pso_cfg_get("profile1.device2",""),"controller") &&
          std::strlen(pso_cfg_get("profile1.device2.guid",""))==32,"profiles: both Gamepad choices stored");
    const std::string a="A="+std::to_string(SDL_SCANCODE_X)+",";
    check(!std::string(pso_cfg_get("profile1.player1","")).compare(0,a.size(),a) &&
          !std::strcmp(pso_cfg_get("profile1.cstick_camera",""),"0"),"profiles: P1 bindings and C-stick camera stored");
    check(std::strlen(pso_cfg_get("profile1.player1",""))<PSO_CFG_VAL && std::strlen(pso_cfg_get("profile1.player2",""))<PSO_CFG_VAL,
          "profiles: binding lines fit an ini value");
    click("btn-profiles-close");check(!L.profiles_open,"profiles: Close shuts the window");
    /* change everything the profile holds */
    click("tab-player1");click("btn-controls-clear");click("tab-player2");click("btn-controls-reset");
    pso_cfg_set("input.cstick_camera","1");
    PADClearPort(1);PADSetPortForIndex(g2,0);
    check(PADGetIndexForPort(0)==g2 && PADGetIndexForPort(1)==-1,"profiles: assignments changed before loading");
    check(pso_cfg_save()!=0,"profiles: ini written");pso_cfg_load(argv[2]);
    click("btn-controls-profiles");click("profile-load-1");
    check(L.profile_note=="Loaded profile 1.","profiles: slot 1 loaded");
    check(PADGetIndexForPort(0)==g1 && PADGetIndexForPort(1)==g2,"profiles: loading restores both Gamepad choices");
    L.player=0;check(current_key(0)==SDL_SCANCODE_X,"profiles: P1 keyboard key restored");
    L.player=1;check(current_key(3)==SDL_SCANCODE_K && p2pad==pso_cfg_get(pad_name(0,1).c_str(),""),
                     "profiles: P2 keyboard key and gamepad button restored");
    check(pso_cfg_get_int("input.cstick_camera",1)==0,"profiles: C-stick camera restored");
    SDL_SetJoystickVirtualButton(joys[1],SDL_GAMEPAD_BUTTON_NORTH,true);read(pads);
    check(buttons(pads+12)==PAD_BUTTON_A && buttons(pads)==0,"profiles: restored P2 gamepad binding is live on P2 only");
    SDL_SetJoystickVirtualButton(joys[1],SDL_GAMEPAD_BUTTON_NORTH,false);pump();
    /* overwrite and delete ask first; B leaves the question */
    click("profile-save-1");
    check(L.profile_ask==0 && L.doc->GetElementById("profile-yes-1"),"profiles: saving over a slot asks first");
    nav_back();check(L.profile_ask==-1 && L.profiles_open,"profiles: B cancels the question, window stays");
    click("profile-save-4");check(profile_used(3),"profiles: slot 4 saved");
    click("profile-delete-1");check(L.profile_ask==1,"profiles: delete asks first");
    click("profile-yes-1");
    check(!profile_used(0) && !pso_cfg_get("profile1.player1",nullptr) && !pso_cfg_get("profile1.device1.guid",nullptr),
          "profiles: delete removes the whole section");
    check(pso_cfg_save()!=0,"profiles: ini written after delete");pso_cfg_load(argv[2]);
    check(!profile_used(0) && profile_used(3),"profiles: slots survive an ini reload");
    /* a hand-edited slot: unknown inputs and non-numbers are left out, missing inputs go back to defaults */
    pso_cfg_set("profile3.saved","x");pso_cfg_set("profile3.device1","bogus");
    pso_cfg_set("profile3.player1","A=12;B=evil<x>,1;NOPE=5;START=,-2,,");
    check(profile_load(2),"profiles: hand-edited slot loads");
    L.player=0;
    check(current_key(0)==12 && !std::strcmp(pso_cfg_get(key_name(1,0).c_str(),"?"),"") &&
          !std::strcmp(pso_cfg_get(pad_name(1,0).c_str(),"?"),"1") && !std::strcmp(pso_cfg_get(pad_name(4,0).c_str(),"?"),"-2") &&
          !std::strcmp(pso_cfg_get("input.device",""),"auto"),"profiles: hand-edited values filtered");
    click("profile-load-4");
    check(PADGetIndexForPort(0)==g1 && PADGetIndexForPort(1)==g2 && current_key(0)==SDL_SCANCODE_X,"profiles: slot 4 restores the state");
    nav_back();check(!L.profiles_open,"profiles: B closes the window");
    pso_cfg_remove_prefix("profile3.");pso_cfg_remove_prefix("profile4.");
    L.player=1;pso_cfg_set(key_name(3,1).c_str(),"");g_input_dirty=true;pso_launcher_apply_input();
    printf("profiles: %d checks so far, %d failures\n",checks,failures);fflush(stdout);
    SDL_SetJoystickVirtualButton(joys[1],SDL_GAMEPAD_BUTTON_NORTH,true);pump();   /* held, as the checks below expect */
  }
  SDL_CloseJoystick(joys[0]);joys[0]=nullptr;SDL_DetachVirtualJoystick(ids[0]);ids[0]=0;
  read(pads);
  check(PADGetIndexForPort(1)==find_device(ids[1]),"unplugging P1 does not steal P2's device");
  check(buttons(pads+12)==PAD_BUTTON_A,"P2 profile remains active after device-list index shifts");
  SDL_SetJoystickVirtualButton(joys[1],SDL_GAMEPAD_BUTTON_NORTH,false);
  click("tab-player1");click("btn-controls-clear");
  click("tab-player2");pso_cfg_set_int(key_name(0,1).c_str(),SDL_SCANCODE_X);g_input_dirty=true;pso_launcher_apply_input();
  check(current_key(0)==SDL_SCANCODE_X,"P2 can take former P1 key after P1 cleared");
  click("tab-player1");check(current_key(0)==0,"P1 remains empty after P2 rebind");
  click("btn-controls-reset");click("tab-player2");click("btn-controls-reset");
  click("tab-player1");refresh_controls();
  check(file_bytes(legacyPath)==legacyBefore,"controller_ports.dat not created or changed by assignment edits");
  printf("%d checks, %d failures\n",checks,failures);fflush(stdout);
  int visual=argc>3 ? atoi(argv[3]) : 0;
  if(visual && std::getenv("PSO_PROFILES_VISUAL")) {   /* show the Saved Profiles window: two slots, one asking */
    click("btn-controls-profiles");click("profile-save-1");click("profile-save-3");click("profile-delete-3");
  }
  Uint64 end=SDL_GetTicks()+visual*1000;
  while(visual && SDL_GetTicks()<end) {
    aurora_update();if(!aurora_begin_frame())continue;
    nav_update();poll_capture();aurora_end_frame();
  }
  L.doc->Close();ctx->Update();L.doc=nullptr;
  SDL_RemoveEventWatch(capture_key_event,nullptr);
  for(int p=0;p<2;p++){if(joys[p])SDL_CloseJoystick(joys[p]);if(ids[p])SDL_DetachVirtualJoystick(ids[p]);}
  pso_gfx_shutdown();return failures ? 1 : 0;
}
