/* Real movie-frame/menu regression check. No disc, saves, network or OS input injection.
 * Usage: pso_movie_overlay_check <launcher assets>
 * Include the real overlay so assertions can inspect menu state without test-only exports. */
#include "../caelum/gfx/pso_overlay.cpp"
#include <dolphin/pad.h>

static unsigned checks,failures;
static void check(bool ok,const char* message){
    ++checks;if(!ok)++failures;
    std::printf("%s: %s\n",ok?"PASS":"FAIL",message);std::fflush(stdout);
}
static void key(SDL_Scancode code,SDL_Keymod mods=SDL_KMOD_NONE){
    SDL_Event event{};event.type=SDL_EVENT_KEY_DOWN;event.key.scancode=code;
    event.key.mod=mods;event.key.down=true;SDL_PushEvent(&event);
    event.type=SDL_EVENT_KEY_UP;event.key.down=false;SDL_PushEvent(&event);
}
static int movie(){
    static const unsigned char pixels[]={12,30,50,255,50,30,12,255,50,30,12,255,12,30,50,255};
    return pso_gfx_movie(pixels,2,2);
}
static unsigned pad_buttons(){
    unsigned char pad[12]{};pso_gfx_pad(pad);return unsigned(pad[0])<<8|pad[1];
}
static BOOL no_preferences(u32,u32* state,char*,u32,char*,u32){*state=0;return TRUE;}
static void no_save(u32,u32,const char*,const char*){}
int main(int argc,char** argv){
    if(argc!=2)return 2;
    _putenv_s("PSO_LAUNCHER_DIR",argv[1]);_putenv_s("PSO_DEBUG","1");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
    static unsigned char ram[24*1024*1024];
    if(!pso_gfx_init(ram,sizeof ram,"Caelum movie menu private check"))return 2;
    PADSetPortPreferenceCallbacks(no_preferences,no_save);
    SDL_VirtualJoystickDesc desc;SDL_INIT_INTERFACE(&desc);
    desc.type=SDL_JOYSTICK_TYPE_GAMEPAD;desc.naxes=6;desc.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;
    desc.button_mask=(1u<<SDL_GAMEPAD_BUTTON_COUNT)-1;desc.axis_mask=63;
    desc.vendor_id=0x1209;desc.product_id=0xEE40;desc.name="Caelum movie menu check pad";
    SDL_JoystickID id=SDL_AttachVirtualJoystick(&desc);SDL_Joystick* joy=SDL_OpenJoystick(id);
    if(!joy)return 2;
    SDL_SetJoystickVirtualAxis(joy,4,-32768);SDL_SetJoystickVirtualAxis(joy,5,-32768);
    for(int i=0;i<4;i++){movie();SDL_Delay(10);}
    int device=-1;
    for(unsigned i=0;i<PADCount();i++){
        auto* gamepad=PADGetSDLGamepadForIndex(i);
        if(gamepad&&SDL_GetGamepadID(gamepad)==id)device=int(i);
    }
    check(device>=0,"virtual gamepad discovered");if(device<0)return 2;
    PADSetPortForIndex(device,0);
    SDL_SetJoystickVirtualButton(joy,SDL_GAMEPAD_BUTTON_START,true);movie();
    check((pad_buttons()&PAD_BUTTON_START)!=0,"movie skip Start is available without a menu");

    key(SDL_SCANCODE_ESCAPE);pso_gfx_frame(nullptr,0);
    check(g_open&&g_doc_shown,"overlay open before movie starts");
    movie();check(pso_overlay_captures_input()&&pad_buttons()==0,"movie retains menu input ownership");
    int focus=g_focus;key(SDL_SCANCODE_DOWN);movie();
    check(g_focus==(focus+1)%int(g_items.size()),"overlay navigation processed during movie");
    key(SDL_SCANCODE_ESCAPE);movie();
    check(!g_open&&!pso_overlay_captures_input(),"overlay closes during movie");
    check((pad_buttons()&PAD_BUTTON_START)!=0,"skip input restored immediately after overlay closes");
    SDL_SetJoystickVirtualButton(joy,SDL_GAMEPAD_BUTTON_START,false);movie();
    check(pad_buttons()==0,"skip button release reaches movie player");
    SDL_SetJoystickVirtualButton(joy,SDL_GAMEPAD_BUTTON_SOUTH,true);movie();
    check((pad_buttons()&PAD_BUTTON_A)!=0,"fresh A press can skip movie after closing menu");
    SDL_SetJoystickVirtualButton(joy,SDL_GAMEPAD_BUTTON_SOUTH,false);movie();

    key(SDL_SCANCODE_ESCAPE,SDL_KMOD_SHIFT);pso_gfx_frame(nullptr,0);
    check(g_debug_open,"debug menu open before movie starts");
    unsigned debug_frames=g_frame;movie();
    check(g_frame>debug_frames,"debug menu continues drawing during movie");
    key(SDL_SCANCODE_ESCAPE,SDL_KMOD_SHIFT);movie();
    check(!g_debug_open,"debug toggle closes menu during movie");
    key(SDL_SCANCODE_ESCAPE,SDL_KMOD_SHIFT);movie();
    check(g_debug_open,"debug menu can also open during movie");
    key(SDL_SCANCODE_ESCAPE,SDL_KMOD_SHIFT);movie();
    check(!g_debug_open,"debug menu remains toggleable on consecutive movie frames");

    key(SDL_SCANCODE_ESCAPE);movie();check(g_open,"overlay can open during movie");
    g_doc->GetElementById("ov-resume")->Click();movie();
    check(!g_open,"overlay Resume click processed during movie");
    key(SDL_SCANCODE_ESCAPE);movie();
    g_doc->GetElementById("ov-quit")->Click();
    check(movie()==0,"Quit Game propagates out of movie playback");
    SDL_CloseJoystick(joy);SDL_DetachVirtualJoystick(id);
    std::printf("%u checks, %u failures\n",checks,failures);std::fflush(stdout);
    pso_gfx_shutdown();return failures?1:0;
}
