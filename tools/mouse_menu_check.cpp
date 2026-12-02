/* Real SDL event watch -> packed guest PAD checks, with private preferences.
 * Includes the real host overlay to verify input ownership without OS input.
 * Usage: pso_mouse_menu_check <launcher assets> <new output directory> */
#include "../caelum/gfx/pso_overlay.cpp"
#include <dolphin/pad.h>
#include "../caelum/gfx/pso_gfx_input.h"
#include <stdexcept>
extern "C" SDL_Window* pso_gfx_window(void);
static SDL_Window* test_focus;
extern "C" SDL_Window* pso_mouse_check_focus(void){return test_focus;}
static unsigned checks;
static void check(bool ok,const char* message){++checks;if(!ok)throw std::runtime_error(message);}
static BOOL no_preferences(u32,u32* state,char*,u32,char*,u32){*state=0;return TRUE;}
static void no_save(u32,u32,const char*,const char*){}
static unsigned read_pad(){
  unsigned char pads[48]{};check(pso_gfx_pads(pads)!=0,"packed PAD read");
  check(pads[12]==0&&pads[13]==0,"mouse never drives player two");
  return unsigned(pads[0])<<8|pads[1];
}
static void motion(float x,float y,SDL_WindowID window=0){
  SDL_Event e{};e.type=SDL_EVENT_MOUSE_MOTION;e.motion.windowID=window?window:SDL_GetWindowID(pso_gfx_window());
  e.motion.xrel=x;e.motion.yrel=y;check(SDL_PushEvent(&e),"SDL mouse motion queued");
}
static void wheel(float y){
  SDL_Event e{};e.type=SDL_EVENT_MOUSE_WHEEL;e.wheel.windowID=SDL_GetWindowID(pso_gfx_window());e.wheel.y=y;
  check(SDL_PushEvent(&e),"SDL wheel queued");
}
int main(int argc,char** argv){
  try{
    if(argc!=3||std::filesystem::exists(argv[2]))return 2;
    const std::filesystem::path out=argv[2];std::filesystem::create_directories(out);
    _putenv_s("PSO_GPU_CACHE_DIR",out.string().c_str());_putenv_s("PSO_LAUNCHER_DIR",argv[1]);
    _putenv_s("PSO_INI_PATH",(out/"private.ini").string().c_str());
    // Deterministic gesture timing: threshold, axis, reversal, cadence and expiry.
    for(unsigned direction:{PAD_BUTTON_UP,PAD_BUTTON_DOWN,PAD_BUTTON_LEFT,PAD_BUTTON_RIGHT}){
      PsoMouseMotion m{};
      float x=direction==PAD_BUTTON_LEFT?-24.f:direction==PAD_BUTTON_RIGHT?24.f:0.f;
      float y=direction==PAD_BUTTON_UP?-24.f:direction==PAD_BUTTON_DOWN?24.f:0.f;
      pso_input_motion_feed(&m,x/2,y/2,1000);check(pso_input_motion_read(&m,1000)==0,"subthreshold motion is idle");
      pso_input_motion_feed(&m,x/2,y/2,1010);
      check(pso_input_motion_read(&m,1010)==direction,"24 pixels selects correct direction");
      check(pso_input_motion_read(&m,1040)==direction,"tap held for two PAD reads");
      check(pso_input_motion_read(&m,1070)==0&&pso_input_motion_read(&m,1100)==0,"tap releases without auto-repeat");
    }
    PsoMouseMotion m{};pso_input_motion_feed(&m,10000,0,1000);
    const unsigned sequence[]={PAD_BUTTON_RIGHT,PAD_BUTTON_RIGHT,0u,PAD_BUTTON_RIGHT,PAD_BUTTON_RIGHT,0u,0u};
    for(unsigned expected:sequence)
      check(pso_input_motion_read(&m,1000)==expected,"large swipe bounded to two taps with release gap");
    pso_input_motion_clear(&m);pso_input_motion_feed(&m,25,-40,1000);
    check(pso_input_motion_read(&m,1000)==PAD_BUTTON_UP,"diagonal uses dominant vertical axis");
    pso_input_motion_clear(&m);pso_input_motion_feed(&m,-40,25,1000);
    check(pso_input_motion_read(&m,1000)==PAD_BUTTON_LEFT,"diagonal uses dominant horizontal axis");
    pso_input_motion_clear(&m);pso_input_motion_feed(&m,23,0,1000);pso_input_motion_feed(&m,-24,0,1010);
    check(pso_input_motion_read(&m,1010)==PAD_BUTTON_LEFT,"reversal discards opposite residual");
    pso_input_motion_clear(&m);pso_input_motion_feed(&m,23,0,1000);pso_input_motion_feed(&m,1,0,1200);
    check(pso_input_motion_read(&m,1200)==0,"idle gap discards partial motion");
    pso_input_motion_feed(&m,48,0,1210);check(pso_input_motion_read(&m,1400)==0,"stale queued motion discarded");

    static unsigned char ram[24*1024*1024];pso_gfx_request_backend(2);
    check(pso_gfx_init(ram,sizeof ram,"Caelum private mouse menu check")!=0,"graphics initialized");
    PADSetPortPreferenceCallbacks(no_preferences,no_save);
    // Control focus explicitly: CI/background processes cannot reliably take
    // the foreground from the user's app. No OS focus or input is injected.
    test_focus=pso_gfx_window();
    pso_gfx_set_mouse_sensitivity(100);
    read_pad();
    for(auto delta:{std::pair{0.f,-48.f},std::pair{0.f,48.f},std::pair{-48.f,0.f},std::pair{48.f,0.f}}){
      motion(delta.first,delta.second);
      const unsigned expected=delta.first<0?PAD_BUTTON_LEFT:delta.first>0?PAD_BUTTON_RIGHT:delta.second<0?PAD_BUTTON_UP:PAD_BUTTON_DOWN;
      check(read_pad()==expected&&read_pad()==expected,"SDL motion reaches guest direction");
      check(read_pad()==0&&read_pad()==0,"SDL motion tap releases");
    }
    // Disable while a tap is held: zero must clear both the tap and its queue.
    motion(96,0);check(read_pad()==PAD_BUTTON_RIGHT,"movement queued before disabling");
    pso_gfx_set_mouse_sensitivity(0);
    check(read_pad()==0,"zero immediately clears held and pending movement");
    motion(10000,-10000);check(read_pad()==0&&read_pad()==0,"zero ignores large mouse movement");
    wheel(1);check(read_pad()==PAD_BUTTON_UP,"wheel still works at zero sensitivity");
    read_pad();read_pad();read_pad();
    check(pso_input_mouse_buttons(SDL_BUTTON_LMASK,0)==PAD_BUTTON_A&&
          pso_input_mouse_buttons(SDL_BUTTON_RMASK,0)==PAD_BUTTON_B,"mouse button mapping remains independent of movement");
    pso_gfx_set_mouse_sensitivity(10);check(read_pad()==0,"reenabling does not replay disabled movement");
    motion(240,0);check(read_pad()==0,"ten percent filters half-threshold movement");
    motion(240,0);check(read_pad()==PAD_BUTTON_RIGHT,"ten percent scales movement correctly");
    read_pad();read_pad();read_pad();
    pso_gfx_set_mouse_sensitivity(100);
    motion(46,0);check(read_pad()==0,"real event path filters jitter");
    motion(24,0,0x7FFFFFFF);check(read_pad()==0,"foreign window motion ignored");
    g_open=true;check(read_pad()==0,"overlay blocks game input");motion(0,-96);check(read_pad()==0,"overlay movement discarded");
    g_open=false;check(read_pad()==0,"closing overlay has no stale motion");
    g_debug_open=true;read_pad();motion(0,96);check(read_pad()==0,"debug window movement discarded");
    g_debug_open=false;check(read_pad()==0,"closing debug window has no stale motion");
    motion(0,-48);SDL_Event lost{};lost.type=SDL_EVENT_WINDOW_FOCUS_LOST;lost.window.windowID=SDL_GetWindowID(pso_gfx_window());
    SDL_PushEvent(&lost);check(read_pad()==0,"focus loss clears queued motion");
    test_focus=nullptr;read_pad();motion(0,-48);check(read_pad()==0,"unfocused window discards movement");
    test_focus=pso_gfx_window();check(read_pad()==0,"focus return has no stale motion");
    wheel(1);motion(48,0);check(read_pad()==PAD_BUTTON_UP,"wheel direction takes priority over mouse motion");
    check(read_pad()==PAD_BUTTON_UP&&read_pad()==0&&read_pad()==0,"wheel cadence retained and mouse queue cleared");
    SDL_Event middle{};middle.type=SDL_EVENT_MOUSE_BUTTON_DOWN;middle.button.windowID=SDL_GetWindowID(pso_gfx_window());middle.button.button=SDL_BUTTON_MIDDLE;
    SDL_PushEvent(&middle);wheel(1);check(read_pad()==PAD_BUTTON_LEFT,"middle-button horizontal wheel mode retained");
    read_pad();read_pad();read_pad();motion(0,-48);
    check(read_pad()==PAD_BUTTON_UP,"mouse axes independent of horizontal wheel mode");
    pso_gfx_shutdown();printf("PASS: %u gesture / SDL / packed-PAD / overlay / wheel checks\n",checks);return 0;
  }catch(const std::exception& e){fprintf(stderr,"FAIL after %u checks: %s\n",checks,e.what());pso_gfx_shutdown();return 1;}
}
