// Actual launcher/overlay controls and renderer settings, with a private INI/cache.
#include "../caelum/gfx/pso_launcher.cpp"
#include <stdexcept>
extern "C" void aurora_pso_get_tonemap(int*,float*,float*,int*);
static unsigned checks;
static void check(bool ok,const char* why){++checks;if(!ok)throw std::runtime_error(why);}
int main(int argc,char** argv) {
  try {
    if(argc!=3)return 2;
    const std::string output=argv[2];std::filesystem::create_directories(output);
    _putenv_s("PSO_GPU_CACHE_DIR",output.c_str());_putenv_s("PSO_WINDOW_SIZE","1280x720");
    pso_gfx_request_backend(2);static unsigned char ram[24*1024*1024];
    check(pso_gfx_init(ram,sizeof ram,"Caelum private Exposure Gamma check")!=0,"graphics initialization");
    L=Launcher();L.dir=argv[1];L.ini=output+"/private.ini";pso_cfg_load(L.ini.c_str());
    check(load_font(L.dir),"font");auto* ctx=aurora::rmlui::get_context();
    L.doc=ctx->LoadDocument(L.dir+"/launcher.rml");check(L.doc!=nullptr,"document");
    build_option_rows();bind_page_events();L.doc->Show();
    auto index=[](const char* key){for(size_t i=0;i<g_opts.size();++i)if(g_opts[i].key&&!strcmp(g_opts[i].key,key))return int(i);return -1;};
    const int exposure=index("video.tonemap_exposure"),gamma=index("video.tonemap_gamma");
    check(exposure>=0&&gamma>=0&&index("video.tonemap_boost")==-1,"new controls replace Highlight Boost");
    auto control=[&](int i,const char* suffix){return L.doc->GetElementById("o-"+std::to_string(i)+suffix);};
    auto state=[&](int wantMode,float wantExposure,float wantGamma,int wantContrast){int mode,contrast;float exp,gam;aurora_pso_get_tonemap(&mode,&exp,&gam,&contrast);check(mode==wantMode&&std::fabs(exp-wantExposure)<1e-5&&std::fabs(gam-wantGamma)<1e-5&&contrast==wantContrast,"live renderer values");};
    pso_cfg_set_int("video.tonemap_boost",500);pso_cfg_set_int("video.tonemap",1);apply_tonemap();
    state(1,0,1,3); // old boost must not become whole-image exposure
    for(bool overlay:{false,true}) {
      L.overlay=overlay;show_page(Page::Options);show_tab(0);refresh_options();ctx->Update();
      check(opt_text(g_opts[exposure])=="0.00"&&opt_text(g_opts[gamma])=="1.00","neutral displayed defaults");
      for(int mode:{0,1,2}) {
        pso_cfg_set_int("video.tonemap",mode);apply_tonemap();refresh_options();ctx->Update();
        for(int i:{exposure,gamma}) {
          check(bool(control(i,"-inc")->GetAttribute("disabled"))==(mode==0),"disabled when Off");
          const int before=opt_value(g_opts[i]);control(i,"-inc")->Click();ctx->Update();
          check(opt_value(g_opts[i])==before+(mode?g_opts[i].step:0),"real click applies only when enabled");
          if(mode)control(i,"-dec")->Click();
        }
        state(mode,0,1,3);
      }
      options_snapshot();
      control(exposure,"-dec")->Click();control(gamma,"-inc")->Click();ctx->Update();state(2,-.25f,1.05f,3);
      pso_cfg_load(L.ini.c_str());check(pso_cfg_get_int("video.tonemap_exposure",999)==-25&&pso_cfg_get_int("video.tonemap_gamma",999)==105,"signed exposure and gamma persist");
      options_cancel();state(2,0,1,3);
    }
    aurora_pso_set_tonemap(1,100.f,-100.f,100);state(1,6,.1f,4);
    aurora_pso_set_tonemap(2,-100.f,100.f,-100);state(2,-6,5,0);
    L.doc->Close();L.doc=nullptr;pso_gfx_shutdown();printf("PASS: %u Exposure/Gamma launcher, overlay, persistence and renderer checks\n",checks);return 0;
  }catch(const std::exception& e){fprintf(stderr,"FAIL after %u checks: %s\n",checks,e.what());if(L.doc){L.doc->Close();L.doc=nullptr;}pso_gfx_shutdown();return 1;}
}
