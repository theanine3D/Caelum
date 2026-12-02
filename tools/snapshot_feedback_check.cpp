// Real PNG writer -> UI-thread sound/clipboard -> real overlay and Options handlers.
// Private INI/window; no game, disc, OS input or external image-app launch required.
#define NOMINMAX
#include "../caelum/gfx/pso_launcher.cpp"
#include "../caelum/gfx/pso_snapshot_feedback.cpp"
#include "../aurora-source/lib/webgpu/gpu.hpp"
#include "../aurora-source/lib/gfx/render_worker.hpp"
#include <dolphin/gx.h>
#include <png.h>
#include <stdexcept>
#include <cmath>
extern "C" int pso_overlay_frame_begin(void);
static unsigned checks;
static std::filesystem::path opened;
static void check(bool ok,const char* text){++checks;if(!ok)throw std::runtime_error(text);}
static bool record_open(const std::filesystem::path& path){opened=path;return true;}
static void pump(){for(int i=0;i<3;++i){aurora_update();pso_overlay_frame_begin();aurora::rmlui::get_context()->Update();SDL_Delay(10);}}
static void pad(SDL_GamepadButton button){
  SDL_Event e{};e.type=SDL_EVENT_GAMEPAD_BUTTON_DOWN;e.gbutton.button=button;SDL_PushEvent(&e);pump();
  e.type=SDL_EVENT_GAMEPAD_BUTTON_UP;SDL_PushEvent(&e);pump();
}
static Rml::ElementDocument* overlay(){
  auto* ctx=aurora::rmlui::get_context();
  for(int i=0;i<ctx->GetNumDocuments();++i){auto* d=ctx->GetDocument(i);if(d->GetElementById("ov-snapshot"))return d;}
  return nullptr;
}
static aurora::gfx::pso_snapshot::Request request(const std::filesystem::path& path){
  aurora_pso_snapshot_request(snapshot_feedback::utf8(path).c_str());
  return aurora::gfx::pso_snapshot::take_frame_request();
}
static void capture(const std::filesystem::path& path){
  for(int i=0;i<5;++i){aurora_update();if(aurora_begin_frame())aurora_end_frame();SDL_Delay(20);}
  HWND hwnd=static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(pso_gfx_window()),SDL_PROP_WINDOW_WIN32_HWND_POINTER,nullptr));
  RECT rect{};GetClientRect(hwnd,&rect);const int w=rect.right,h=rect.bottom;
  HDC src=GetDC(hwnd),dst=CreateCompatibleDC(src);BITMAPINFO info{};
  info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=w;info.bmiHeader.biHeight=-h;
  info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;void* data=nullptr;
  HBITMAP bitmap=CreateDIBSection(src,&info,DIB_RGB_COLORS,&data,nullptr,0);auto old=SelectObject(dst,bitmap);
  check(PrintWindow(hwnd,dst,3)!=0,"native test window capture");GdiFlush();
  std::vector<uint8_t> rgba(size_t(w)*h*4);auto* input=static_cast<uint8_t*>(data);
  for(size_t i=0;i<rgba.size();i+=4){rgba[i]=input[i+2];rgba[i+1]=input[i+1];rgba[i+2]=input[i];rgba[i+3]=255;}
  SelectObject(dst,old);DeleteObject(bitmap);DeleteDC(dst);ReleaseDC(hwnd,src);
  png_image image{};image.version=PNG_IMAGE_VERSION;image.width=w;image.height=h;image.format=PNG_FORMAT_RGBA;
  check(png_image_write_to_file(&image,path.string().c_str(),0,rgba.data(),0,nullptr)!=0,"test capture PNG");
}
static std::array<uint8_t,3> center_pixel(const std::filesystem::path& path){
  png_image image{};image.version=PNG_IMAGE_VERSION;
  check(png_image_begin_read_from_file(&image,path.string().c_str())!=0,"read captured PNG");
  image.format=PNG_FORMAT_RGB;std::vector<uint8_t> rgb(PNG_IMAGE_SIZE(image));
  check(png_image_finish_read(&image,nullptr,rgb.data(),0,nullptr)!=0,"decode captured PNG");
  const size_t i=(size_t(image.height/2)*image.width+image.width/2)*3;
  std::array<uint8_t,3> result{rgb[i],rgb[i+1],rgb[i+2]};png_image_free(&image);return result;
}
static void tonemap_snapshots(const std::filesystem::path& out){
  aurora_update();check(aurora_begin_frame(),"begin EFB clear setup");
  GXSetCopyClear(GXColor{61,122,184,255},0xffffff);aurora_end_frame();
  std::vector<std::array<uint8_t,3>> results;
  struct Settings{int mode;float exposure,gamma;int contrast;};
  const Settings cases[]={{0,0,1,2},{1,0,1,2},{1,1.5f,1,2},{1,0,1.6f,2},
    {1,0,1,0},{1,0,1,4},{2,0,1,2},{2,-1.25f,1.3f,4},{0,0,1,2}};
  for(unsigned n=0;n<std::size(cases);++n){
    const auto s=cases[n];aurora_pso_set_tonemap(s.mode,s.exposure,s.gamma,s.contrast);
    const auto png=out/("tonemap_"+std::to_string(n)+".png");
    // Use the normal EFB clear recorded by each frame, without game inputs.
    aurora_update();check(aurora_begin_frame(),"begin tonemap capture frame");
    aurora_pso_snapshot_request(snapshot_feedback::utf8(png).c_str());aurora_end_frame();
    for(int i=0;i<150;++i){
      aurora_update();if(aurora_begin_frame())aurora_end_frame();
      aurora::gfx::render_worker::synchronize();aurora::gfx::pso_snapshot::wait_writes();
      pso_snapshot_feedback_tick(0);if(std::string(pso_snapshot_last_path())==snapshot_feedback::utf8(png))break;SDL_Delay(10);
    }
    check(std::filesystem::exists(png),"tonemapped GPU snapshot saved");
    const auto screen=out/("tonemap_screen_"+std::to_string(n)+".png");capture(screen);
    const auto saved=center_pixel(png),displayed=center_pixel(screen);results.push_back(saved);
    for(int c=0;c<3;++c)check(std::abs(int(saved[c])-int(displayed[c]))<=1,"snapshot matches displayed tonemap pixels");
  }
  check(results[0]==results[8],"turning tonemap off restores unprocessed capture");
  check(results[0]!=results[1]&&results[1]!=results[6],"Filmic and AgX affect saved pixels");
  for(unsigned i:{2u,3u,4u,5u})check(results[i]!=results[1],"exposure, gamma and contrast affect saved pixels");
  check(results[6]!=results[7],"AgX subsettings affect saved pixels");
}
int main(int argc,char** argv){
 try{
  if(argc!=3||std::filesystem::exists(argv[2]))return 2;
  const std::string assets=argv[1];const std::filesystem::path out=argv[2];std::filesystem::create_directories(out);
  _putenv_s("PSO_LAUNCHER_DIR",assets.c_str());_putenv_s("SDL_AUDIO_DRIVER","dummy");
  const std::string ini=(out/"test.ini").string();_putenv_s("PSO_INI_PATH",ini.c_str());
  pso_cfg_load(ini.c_str());pso_cfg_save();
  static unsigned char ram[24*1024*1024];
  check(pso_gfx_init(ram,sizeof ram,"Caelum private snapshot feedback check")!=0,"private graphics init");
  snapshot_feedback::openPath=record_open;
  check(!pso_snapshot_last_path()[0]&&pso_snapshot_last_revision()==0,"fresh session has no last snapshot");
  pad(SDL_GAMEPAD_BUTTON_GUIDE);auto* doc=overlay();check(doc!=nullptr,"real overlay document");
  check(!doc->GetElementById("ov-snapshot")->IsVisible(true),"no thumbnail before first successful save");
  std::vector<std::array<float,4>> originalMenu;
  const char* menuIds[]={"title","ov-resume","ov-options","ov-controls","ov-reset","ov-quit"};
  for(const auto* id:menuIds){auto* e=doc->GetElementById(id);auto p=e->GetAbsoluteOffset();originalMenu.push_back({p.x,p.y,e->GetOffsetWidth(),e->GetOffsetHeight()});}
  const unsigned w=321,h=181;std::vector<uint8_t> rgba(size_t(w)*h*4);
  for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){size_t i=(size_t(y)*w+x)*4;rgba[i]=uint8_t(x*255/w);rgba[i+1]=uint8_t(y*255/h);rgba[i+2]=120;rgba[i+3]=255;}
  aurora::gfx::pso_snapshot::save_rgba(request(out/"missing"/"fail.png"),rgba,w,h);pump();
  check(snapshot_feedback::savedCount==0&&snapshot_feedback::soundCount==0&&snapshot_feedback::clipboardCount==0,"failed save has no success effects");
  const auto file=out/std::filesystem::u8path("captured #é.png");
  aurora::gfx::pso_snapshot::save_rgba(request(file),rgba,w,h);
  check(!pso_snapshot_last_path()[0],"PNG worker cannot mutate UI/session state directly");pump();
  check(std::filesystem::exists(file)&&snapshot_feedback::savedCount==1,"successful PNG is published after close");
  check(snapshot_feedback::soundCount==1&&snapshot_feedback::sound!=nullptr,"provided sound PCM is queued once");
  check(snapshot_feedback::clipboardCount==1,"successful capture copied to real OS clipboard");
  check(OpenClipboard(nullptr)!=0,"read clipboard");
  auto memory=GetClipboardData(CF_DIB);check(memory!=nullptr,"clipboard contains image data, not a file path");
  auto* dib=static_cast<BITMAPINFOHEADER*>(GlobalLock(memory));
  check(dib&&dib->biWidth==LONG(w)&&dib->biHeight==LONG(h)&&dib->biBitCount==24,"clipboard dimensions and DIB format");
  auto* px=reinterpret_cast<uint8_t*>(dib+1);const size_t stride=(w*3+3)&~size_t(3);
  for(unsigned y:{0u,h-1})for(unsigned x:{0u,w-1}){
    const auto* expected=&rgba[(size_t(y)*w+x)*4];auto* actual=px+size_t(h-1-y)*stride+x*3;
    check(actual[0]==expected[2]&&actual[1]==expected[1]&&actual[2]==expected[0],"clipboard pixels and bottom-up/padded row layout");
  }
  GlobalUnlock(memory);CloseClipboard();
  auto* button=doc->GetElementById("ov-snapshot");
  check(button->IsVisible(true),"saved image thumbnail appears");
  for(unsigned i=0;i<std::size(menuIds);++i){auto* e=doc->GetElementById(menuIds[i]);auto p=e->GetAbsoluteOffset();
    check(originalMenu[i]==std::array<float,4>{p.x,p.y,e->GetOffsetWidth(),e->GetOffsetHeight()},"snapshot leaves original menu positions and sizes unchanged");}
  for(int n=0;n<5;++n)pad(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
  check(button->IsClassSet("focus"),"gamepad can navigate to thumbnail after Quit Game");
  pad(SDL_GAMEPAD_BUTTON_SOUTH);check(opened==file,"gamepad activation opens captured image through OS opener");
  opened.clear();button->Click();pump();check(opened==file,"mouse click handler opens same captured image");
  doc->GetElementById("ov-reset")->Click();pump();check(!button->IsVisible(true),"corner preview hidden during reset confirmation");
  doc->GetElementById("ov-reset-no")->Click();pump();check(button->IsVisible(true),"corner preview returns after canceling reset");
  for(auto size:{Rml::Vector2i{1280,720},Rml::Vector2i{640,480}}){
    SDL_SetWindowSize(pso_gfx_window(),size.x,size.y);pump();
    const auto pos=button->GetAbsoluteOffset();
    const auto dimensions=aurora::rmlui::get_context()->GetDimensions();
    check(pos.x>dimensions.x/2&&pos.y>dimensions.y/2&&dimensions.x-pos.x-button->GetOffsetWidth()<dimensions.y*.04f&&dimensions.y-pos.y-button->GetOffsetHeight()<dimensions.y*.04f,"thumbnail anchored in lower-right corner");
    check(pos.x>=0&&pos.y>=0&&pos.x+button->GetOffsetWidth()<=aurora::rmlui::get_context()->GetDimensions().x&&pos.y+button->GetOffsetHeight()<=aurora::rmlui::get_context()->GetDimensions().y,"thumbnail fits window");
    capture(out/("overlay_"+std::to_string(size.x)+".png"));
  }
  for(const char* code:i18n::kCodes){i18n::set_language(code);i18n::translate_tree(doc);check(doc->GetElementById("snapshot-label")->GetInnerRML()==i18n::tr("Last Snapshot"),"last-snapshot label in all launcher languages");}
  i18n::set_language("en");pad(SDL_GAMEPAD_BUTTON_EAST);
  // The full Options action is the last Misc row in both launcher and overlay modes.
  L=Launcher();L.dir=assets;L.ini=ini;L.doc=aurora::rmlui::get_context()->LoadDocument(assets+"/launcher.rml");
  check(L.doc!=nullptr,"real Options document");build_option_rows();bind_page_events();
  const size_t folderIndex=g_opts.size()-1;check(g_opts[folderIndex].kind==OK::OpenSnapshots&&g_opts[folderIndex].tab==3,"folder action last in Misc");
  for(bool ingame:{false,true}){
    L.overlay=ingame;show_page(Page::Options);show_tab(3);refresh_options();L.doc->Show();pump();
    const auto before=read_file(ini);opened.clear();auto* action=L.doc->GetElementById("o-"+std::to_string(folderIndex));
    check(nav_ok(action),"folder action navigable in launcher/overlay Options");action->Click();
    check(opened==snapshot_feedback::folder()&&std::filesystem::is_directory(opened),"folder action opens executable-adjacent snapshots directory");
    check(read_file(ini)==before,"opening snapshots folder cannot change settings");
  }
  L.doc->Close();L.doc=nullptr;
  tonemap_snapshots(out);
  // Exercise actual texture readback and the asynchronous PNG worker as well.
  const auto gpuFile=out/"gpu_readback.png";
  aurora_pso_snapshot_request(snapshot_feedback::utf8(gpuFile).c_str());
  for(int n=0;n<100&&!std::filesystem::exists(gpuFile);++n){
    aurora_update();if(aurora_begin_frame())aurora_end_frame();SDL_Delay(20);
  }
  aurora::gfx::pso_snapshot::wait_writes();pump();
  check(std::filesystem::exists(gpuFile)&&std::string(pso_snapshot_last_path())==snapshot_feedback::utf8(gpuFile),"actual GPU readback publishes successful asynchronous PNG");
  const auto older=request(out/"older.png"),newer=request(out/"newer.png");
  aurora::gfx::pso_snapshot::save_rgba(newer,rgba,w,h);pso_snapshot_feedback_tick(0.35f);
  aurora::gfx::pso_snapshot::save_rgba(older,rgba,w,h);pso_snapshot_feedback_tick(0.35f);
  check(std::string(pso_snapshot_last_path())==newer.path,"late older completion cannot replace newest thumbnail/clipboard");
  check(std::abs(SDL_GetAudioStreamGain(snapshot_feedback::sound)-0.35f)<0.001f,"snapshot sound respects gain");
  const std::string first=pso_snapshot_next_path(),second=pso_snapshot_next_path();
  check(first!=second&&std::filesystem::u8path(first).parent_path()==snapshot_feedback::folder(),"unique snapshot names and consistent folder");
  pso_snapshot_feedback_shutdown();pso_snapshot_feedback_init();pump();
  check(!pso_snapshot_last_path()[0]&&std::filesystem::exists(file),"fresh session clears thumbnail state without deleting saved images");
  pad(SDL_GAMEPAD_BUTTON_GUIDE);check(!overlay()->GetElementById("ov-snapshot")->IsVisible(true),"new session does not scan old snapshot files");
  pso_gfx_shutdown();
  printf("PASS %u snapshot save/audio/clipboard/overlay/Options/session checks\n",checks);return 0;
 }catch(const std::exception& e){fprintf(stderr,"FAIL after %u checks: %s\n",checks,e.what());pso_gfx_shutdown();return 1;}
}
