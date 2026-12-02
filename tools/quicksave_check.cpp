// Load the actual old/new DLL. Only private app storage and this fixture's window.
#define NOMINMAX
#include <windows.h>
#include <SDL3/SDL.h>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <thread>
static unsigned checks;
static void check(bool ok,const char* what) { ++checks;if(!ok)throw std::runtime_error(what); }
template<class T> static T symbol(HMODULE dll,const char* name) {
  auto result=reinterpret_cast<T>(GetProcAddress(dll,name));if(!result)throw std::runtime_error(name);return result;
}
int main(int argc,char** argv) {
  if(argc<2)return 2;
  void (*shutdown)()=nullptr;
  try {
    auto dll=LoadLibraryW(std::filesystem::u8path(argv[1]).c_str());check(dll!=nullptr,"load actual renderer DLL");
    auto init=symbol<int(*)(const void*,unsigned,const char*)>(dll,"pso_gfx_init");
    auto poll=symbol<int(*)()>(dll,"pso_gfx_poll_events");
    auto hotkeys=symbol<unsigned(*)()>(dll,"pso_gfx_hotkeys");
    shutdown=symbol<void(*)()>(dll,"pso_gfx_shutdown");
    symbol<void(*)(unsigned,unsigned)>(dll,"pso_gfx_request_window_size")(640,480);
    static unsigned char ram[24*1024*1024];check(init(ram,sizeof ram,"Caelum private F5 latch check")!=0,"init private window");
    for(int i=0;i<10;++i){poll();SDL_Delay(10);}
    int count=0;auto windows=SDL_GetWindows(&count);check(count==1,"only fixture window exists");
    auto* window=windows[0];SDL_free(windows);const auto id=SDL_GetWindowID(window);
    // SDL_PushEvent drives the same installed watch as OS input, with a valid
    // target window. No global keyboard injection or foreground-window changes.
    auto tap=[&]{SDL_Event e{};e.type=SDL_EVENT_KEY_DOWN;e.key.windowID=id;
      e.key.scancode=SDL_SCANCODE_F5;e.key.key=SDLK_F5;e.key.down=true;
      check(SDL_PushEvent(&e),"queue SDL F5 down");
      e.type=SDL_EVENT_KEY_UP;e.key.down=false;check(SDL_PushEvent(&e),"queue SDL F5 up");
      SDL_FlushEvents(SDL_EVENT_KEY_DOWN,SDL_EVENT_KEY_UP);};
    hotkeys();tap();
    check(!SDL_GetKeyboardState(nullptr)[SDL_SCANCODE_F5],"tap already released before game poll");
    const auto first=hotkeys();
    if(argc==3) {
      check(first==0,"old DLL reproduces missed short tap");shutdown();shutdown=nullptr;
      printf("PASS: old DLL misses a complete SDL F5 down/up before polling\n");return 0;
    }
    check(first==1,"short tap retained after release");check(hotkeys()==0,"request consumed once");
    for(int i=0;i<20;++i){tap();check(hotkeys()==1,"every single tap captured");check(hotkeys()==0,"no duplicate saves");}
    auto event=[&](Uint32 type,SDL_WindowID target,bool repeat=false,SDL_Scancode code=SDL_SCANCODE_F5) {
      SDL_Event e{};e.type=type;e.key.windowID=target;e.key.scancode=code;e.key.key=code==SDL_SCANCODE_F5 ? SDLK_F5 : SDLK_F6;
      e.key.down=type==SDL_EVENT_KEY_DOWN;e.key.repeat=repeat;check(SDL_PushEvent(&e),"queue real SDL event");
    };
    event(SDL_EVENT_KEY_DOWN,id);event(SDL_EVENT_KEY_UP,id);
    SDL_FlushEvents(SDL_EVENT_KEY_DOWN,SDL_EVENT_KEY_UP);SDL_Delay(100);
    check(hotkeys()==1&&hotkeys()==0,"tap survives event draining and delayed consumer");
    for(int i=0;i<10;++i)event(SDL_EVENT_KEY_DOWN,id,true);
    check(hotkeys()==0,"held-key repeats cannot create extra saves");event(SDL_EVENT_KEY_UP,id);
    event(SDL_EVENT_KEY_DOWN,0);event(SDL_EVENT_KEY_UP,0);
    event(SDL_EVENT_KEY_DOWN,id,false,SDL_SCANCODE_F6);check(hotkeys()==0,"no window and other keys ignored");
    event(SDL_EVENT_KEY_DOWN,id);event(SDL_EVENT_KEY_UP,id);
    SDL_Event lost{};lost.type=SDL_EVENT_WINDOW_FOCUS_LOST;lost.window.windowID=id;SDL_PushEvent(&lost);
    check(hotkeys()==1,"accepted press survives subsequent focus loss");
    for(int i=0;i<10;++i){event(SDL_EVENT_KEY_DOWN,id);event(SDL_EVENT_KEY_UP,id);}
    check(hotkeys()==1&&hotkeys()==0,"rapid burst coalesces while a request is pending");
    // Producer's SDL watch and consumer's atomic exchange run on separate threads.
    std::atomic<int> acknowledged{0};std::atomic<bool> failed{false};
    std::thread producer([&]{for(int i=1;i<=2000;++i) {
      SDL_Event e{};e.type=SDL_EVENT_KEY_DOWN;e.key.windowID=id;e.key.scancode=SDL_SCANCODE_F5;e.key.down=true;
      if(!SDL_PushEvent(&e)){failed=true;break;}
      while(acknowledged.load()<i&&!failed.load())std::this_thread::yield();
    }});
    int received=0;const auto deadline=SDL_GetTicks()+5000;
    while(received<2000&&SDL_GetTicks()<deadline&&!failed.load()) {
      if(hotkeys()&1u){++received;acknowledged=received;}else std::this_thread::yield();
    }
    failed=true;producer.join();check(received==2000,"all cross-thread taps consumed without loss");check(hotkeys()==0,"cross-thread latch fully drained");
    event(SDL_EVENT_KEY_DOWN,id);check(init(ram,sizeof ram,"Caelum private F5 latch check")!=0,"reinitialize guest input");
    check(hotkeys()==0,"startup clears launcher-era presses");
    shutdown();shutdown=nullptr;check(hotkeys()==0,"closed renderer has no save requests");
    printf("PASS: %u checks, 21 single taps and 2000 cross-thread requests\n",checks);return 0;
  }catch(const std::exception& e){fprintf(stderr,"FAIL: %s\n",e.what());if(shutdown)shutdown();return 1;}
}

