// Real launcher handlers/codecs, explicit discs, new private output only.
// Usage: pso_launcher_background_check OUT SOURCE_LAUNCHER PAL USA JAPAN
#include "../caelum/gfx/pso_launcher.cpp"
#include <fstream>
#include <iterator>

namespace fs=std::filesystem;
static std::string utf8(const fs::path& path) { const auto s=path.u8string();return {s.begin(),s.end()}; }
static unsigned checks,failures;
static void check(bool ok,const char* description) {
    ++checks;if(!ok)++failures;
    std::printf("%s: %s\n",ok ? "PASS" : "FAIL",description);std::fflush(stdout);
}
static launcher_background::Bytes bytes(const fs::path& path) {
    std::ifstream f(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(f),{}};
}
static gvm::Image png_read(const fs::path& path) {
#ifdef _WIN32
    FILE* f=_wfopen(path.c_str(),L"rb");
#else
    FILE* f=std::fopen(path.c_str(),"rb");
#endif
    if(!f)throw std::runtime_error("Cannot read test PNG.");
    png_image p{};p.version=PNG_IMAGE_VERSION;
    bool ok=png_image_begin_read_from_stdio(&p,f)!=0;
    gvm::Image image;image.w=p.width;image.h=p.height;p.format=PNG_FORMAT_RGBA;
    if(ok){image.rgba.resize(PNG_IMAGE_SIZE(p));ok=png_image_finish_read(&p,nullptr,image.rgba.data(),0,nullptr)!=0;}
    const std::string error=p.message;png_image_free(&p);std::fclose(f);
    if(!ok)throw std::runtime_error(error);return image;
}
static launcher_background::Bytes package(const char* path,unsigned& reads) {
    std::unique_ptr<void,decltype(&pso_disc_close)> disc(pso_disc_open(path),pso_disc_close);
    if(!disc)throw std::runtime_error("Cannot open test disc.");
    return launcher_background::disc_package([&](uint64_t offset,void* data,unsigned size){
        ++reads;return pso_disc_read(disc.get(),offset,data,size)!=0;
    });
}
static void assets(const fs::path& source,const fs::path& target) {
    fs::create_directories(target);
    for(const auto& entry:fs::directory_iterator(source))if(entry.is_regular_file() && entry.path().filename()!=launcher_background::cache_name)
        fs::copy_file(entry.path(),target/entry.path().filename());
}
int main(int argc,char** argv) {
    if(argc!=6){std::fprintf(stderr,"Usage: OUT SOURCE_LAUNCHER PAL USA JAPAN\n");return 2;}
    try {
        const fs::path out=fs::u8path(argv[1]);
        if(fs::exists(out))throw std::runtime_error("Output must be a new directory.");
        fs::create_directories(out);
        gvm::Image reference;
        for(int region=0;region<3;region++) {
            const auto folder=out/(region==0 ? "pal" : region==1 ? "usa" : "jpn");fs::create_directory(folder);
            const auto cache=folder/launcher_background::cache_name;unsigned reads=0;
            auto result=launcher_background::ensure(cache,[&]{return package(argv[3+region],reads);});
            check(result==launcher_background::Result::Created && reads>0,"missing PNG extracts from selected regional disc");
            const auto image=png_read(cache);
            check(image.w==640 && image.h==479 && image.rgba.size()==640*479*4,"PNG decodes to 640x479 background with final source row removed");
            if(region==0)reference=image;
            else check(image.rgba==reference.rgba,"regional reconstructed pixels match PAL");
            const auto before=bytes(cache);bool called=false;
            result=launcher_background::ensure(cache,[&]() -> gvm::Bytes {called=true;throw std::runtime_error("Disc must not be opened.");});
            check(result==launcher_background::Result::Cached && !called && bytes(cache)==before,"warm cache skips disc loading and preserves file bytes");
            auto custom=image;custom.rgba[0]^=255;
            launcher_background::write_png(cache,custom);
            check(bytes(cache)==before,"PNG publisher preserves a cache that already exists");
            const auto edited=folder/"custom.png";launcher_background::write_png(edited,custom);
            fs::copy_file(edited,cache,fs::copy_options::overwrite_existing);
            launcher_background::ensure(cache,[]() -> gvm::Bytes {throw std::runtime_error("Must preserve edited cache.");});
            check(bytes(cache)==bytes(edited),"player-edited PNG is retained without regeneration");
            fs::remove(cache);reads=0;
            launcher_background::ensure(cache,[&]{return package(argv[3+region],reads);});
            check(reads>0 && png_read(cache).rgba==reference.rgba,"deleting cache regenerates it correctly");
        }
        unsigned reads=0;auto source=package(argv[3],reads);
        for(unsigned mutation=0;mutation<4;mutation++) {
            auto broken=source;
            if(mutation==0)broken.resize(12);
            if(mutation==1)std::fill(broken.begin()+4,broken.begin()+8,255);
            if(mutation==2)std::fill(broken.begin()+28,broken.begin()+32,255);
            if(mutation==3)broken.resize(36);
            const auto cache=out/("bad"+std::to_string(mutation)+".png");bool rejected=false;
            try{launcher_background::ensure(cache,[&]{return broken;});}catch(const std::exception&){rejected=true;}
            check(rejected && !fs::exists(cache),"malformed package rejected without partial cache");
        }
        bool failed=false;const auto missing=out/"missing.png";
        try{launcher_background::ensure(missing,[]() -> gvm::Bytes {throw std::runtime_error("Missing disc.");});}catch(const std::exception&){failed=true;}
        check(failed && !fs::exists(missing),"unavailable disc leaves cache absent for a later retry");
        const auto blocked=out/"blocked.png";fs::create_directory(blocked);bool called=false;failed=false;
        try{launcher_background::ensure(blocked,[&]{called=true;return source;});}catch(const std::exception&){failed=true;}
        check(failed && !called && fs::is_directory(blocked),"non-file cache path is preserved");
        // Real RmlUi page: cold creation, warm no-disc use, shared overlay, unchanged menu geometry.
        const auto ui=out/"ui";assets(fs::u8path(argv[2]),ui);
        const auto ini=out/"test.ini";pso_cfg_load(utf8(ini).c_str());
        static unsigned char ram[24*1024*1024];
        if(!pso_gfx_init(ram,sizeof ram,"ReRoll private launcher background check"))return 2;
        static unsigned char fifo[0x10000];GXInit(fifo,sizeof fifo);
        auto* ctx=aurora::rmlui::get_context();L=Launcher();L.dir=utf8(ui);L.disc=argv[3];
        if(!load_font(L.dir))throw std::runtime_error("Missing test font.");
        L.doc=ctx->LoadDocument(L.dir+"/launcher.rml");if(!L.doc)throw std::runtime_error("Cannot load launcher UI.");
        refresh_background();
        check(L.doc->GetElementById("bg")->GetAttribute<Rml::String>("src","")==launcher_background::cache_name,
              "real launcher page uses cached background source");
        check(png_read(ui/launcher_background::cache_name).rgba==reference.rgba,"real launcher cold path reconstructs correct pixels");
        const auto saved=bytes(ui/launcher_background::cache_name);L.disc="deliberately_missing_disc.rvz";refresh_background();
        L.overlay=true;refresh_background();
        check(bytes(ui/launcher_background::cache_name)==saved,"disc change and shared overlay retain existing cached image");
        show_page(Page::Main);L.doc->Show();ctx->Update();
        for(int i=0;i<8;i++){aurora_update();if(aurora_begin_frame())aurora_end_frame();SDL_Delay(15);}
        check(nav_ok(L.doc->GetElementById("btn-start")) && nav_ok(L.doc->GetElementById("btn-change-disc")),"main launcher controls remain visible and enabled");
        L.overlay=false;build_option_rows();set_text("disc-path",html_escape(argv[3]));ctx->Update();
        auto* credit=L.doc->GetElementById("port-credit");auto* discLabel=L.doc->GetElementById("disc-path");
        check(credit && credit->GetInnerRML()=="ported by Theanine3D" && credit->IsVisible(true),"credit appears on main launcher screen");
        check(credit->GetComputedValues().color()==discLabel->GetComputedValues().color() &&
              credit->GetComputedValues().font_size()==discLabel->GetComputedValues().font_size() &&
              std::fabs(credit->GetAbsoluteOffset().y-discLabel->GetAbsoluteOffset().y)<1,"credit matches disc-path color, size and bottom baseline");
        auto* logo=L.doc->GetElementById("logo");
        {
            const float w=ctx->GetDimensions().x,lw=logo ? logo->GetOffsetWidth() : 0,lh=logo ? logo->GetOffsetHeight() : 0;
            const float lx=logo ? logo->GetAbsoluteOffset().x : 0;
            std::printf("logo: %.1f %.1f %.1f x %.1f in %.0f wide\n",lx,logo ? logo->GetAbsoluteOffset().y : 0,lw,lh,w);
            check(logo && logo->IsVisible(true) && logo->GetAttribute<Rml::String>("src","")=="logo_cardinal.png" &&
                  !L.doc->GetElementById("title") && !L.doc->GetElementById("subtitle"),"main screen shows logo instead of text title");
            check(std::fabs(lw-w/3)<2 && std::fabs(lw/lh-2100.f/811.f)<0.02f,"logo is one third of window width with image aspect");
            check(std::fabs(lx+lw/2-w/2)<2,"logo is horizontally centered");
            auto* menu=L.doc->GetElementById("menu");
            check(lx+lw<=menu->GetAbsoluteOffset().x,"logo does not overlap the main menu column");
        }
        for(const char* id:{"btn-options","btn-controls","btn-options-cancel","btn-controls-back"})
            L.doc->GetElementById(id)->AddEventListener("click",&g_click);
        for(bool controls:{false,true}) {
            L.doc->GetElementById(controls ? "btn-controls" : "btn-options")->Click();ctx->Update();
            auto* panel=L.doc->GetElementById(controls ? "controls-panel" : "options-panel");
            auto* buttons=L.doc->GetElementById(controls ? "controls-buttons" : "options-buttons");
            const auto p=panel->GetAbsoluteOffset(),b=buttons->GetAbsoluteOffset();
            std::printf("panel %s: %.1f %.1f %.1f %.1f; footer %.1f %.1f %.1f %.1f\n",controls ? "controls" : "options",
                        p.x,p.y,panel->GetOffsetWidth(),panel->GetOffsetHeight(),b.x,b.y,buttons->GetOffsetWidth(),buttons->GetOffsetHeight());
            check(panel->IsVisible(true) && !credit->IsVisible(true),"submenu panel is visible and main-screen credit is hidden");
            check(!logo->IsVisible(true),"logo is hidden on submenus");
            check(panel->GetProperty("decorator")!=nullptr && panel->GetComputedValues().pointer_events()==Rml::Style::PointerEvents::None,
                  "beveled panel is decorated and does not intercept controls");
            check(b.y+buttons->GetOffsetHeight()<=p.y+panel->GetOffsetHeight()+1,"submenu footer fits inside enclosing panel");
            for(int i=0;i<4;i++){aurora_update();if(aurora_begin_frame())aurora_end_frame();SDL_Delay(15);}
            check(nav_ok(L.doc->GetElementById(controls ? "btn-controls-back" : "btn-options-cancel")),"submenu return control remains usable");
            L.doc->GetElementById(controls ? "btn-controls-back" : "btn-options-cancel")->Click();ctx->Update();
        }
        L.doc->Close();ctx->Update();L.doc=nullptr;pso_gfx_shutdown();
        bool partial=false;for(const auto& entry:fs::recursive_directory_iterator(out))partial|=entry.path().extension()==".part";
        check(!partial,"no temporary PNG files remain");
        std::printf("%u checks, %u failures\n",checks,failures);return failures ? 1 : 0;
    }catch(const std::exception& error){std::fprintf(stderr,"background check: %s\n",error.what());return 2;}
}
