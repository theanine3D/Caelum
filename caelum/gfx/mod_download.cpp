// Server modpack download (F2 mod list): share-link resolution, download with limits and readable errors, prompt and
// install. Platform services (HTTP, dialogs) come from mod_platform.hpp: mod_platform_win.cpp / mod_platform_posix.cpp.
#include "mod_download.hpp"
#include "mod_platform.hpp"
#include "pso_mods.hpp"
#include <algorithm>
#include <fstream>
#include <thread>
#include <stdexcept>

namespace caelum::mods {
namespace {
bool progress_download(const Requirement& r,std::vector<uint8_t>& bytes,std::string& error) {
  std::unique_ptr<platform::Progress> window;
  try{window=std::make_unique<platform::Progress>("Downloading server modpack",r.name);}
  catch(const std::exception& e){error=e.what();return false;}
  std::atomic<unsigned> progress{0};std::atomic<bool> cancel{false},done{false};
  std::thread worker([&]{try{bytes=download(r.url,progress,cancel);}catch(const std::exception& e){error=e.what();}done=true;});
  while(!done)if(window->update(progress)&&!cancel){cancel=true;window->cancelling();}
  worker.join();window.reset();
  if(cancel){error="Download cancelled";return false;}return error.empty();
}
bool is_html(const std::string& type) {
  return lower(type.substr(0,9))=="text/html";
}
// A refused or missing file, by the host the link was resolved to.
void check_status(const platform::HttpHead& head,const std::string& host) {
  if(head.status==200)return;
  if(host=="drive.usercontent.google.com"&&head.status==404)throw std::runtime_error("Google Drive has no file for this modpack link (deleted, or a wrong link)");
  if(host=="www.dropbox.com"&&(head.status==404||head.status==410))throw std::runtime_error("Dropbox has no file for this modpack link (deleted, or a wrong link)");
  if(host=="www.dropbox.com"&&head.status==429)throw std::runtime_error("Dropbox's download limit for this modpack is reached; try again later");
  if(host=="api.onedrive.com") {
    if(head.status==404)throw std::runtime_error("OneDrive has no file for this modpack link (deleted, no longer shared, or a wrong link)");
    if(head.status==401||head.status==403)
      throw std::runtime_error("OneDrive refused the download without sign-in. Microsoft no longer serves some personal OneDrive "
                               "share links to apps; the server should host this modpack elsewhere");
  }
  throw std::runtime_error("Mod download returned HTTP "+std::to_string(head.status));
}
// A web page instead of the ZIP. Returns the next URL to try (Drive's virus-scan form), or throws a readable error.
std::string web_page(const platform::HttpHead& head,const std::string& host,const std::string& page,int attempt) {
  const std::string final_host=url_host(head.final_url);
  if(final_host=="accounts.google.com"||final_host=="login.live.com"||final_host=="login.microsoftonline.com"||
     (final_host=="www.dropbox.com"&&head.final_url.find("/login")!=std::string::npos))
    throw std::runtime_error("The file host asks to sign in: the modpack is not shared publicly (\"Anyone with the link\")");
  if(host=="drive.usercontent.google.com") {
    const auto next=drive_confirm_url(page);
    if(attempt==0&&!next.empty())return next;
    if(page.find("quota")!=std::string::npos||page.find("Too many users")!=std::string::npos)
      throw std::runtime_error("Google Drive's download limit for this modpack is reached; try again later");
  }
  if(host=="www.dropbox.com") { // Dropbox answers 200 with a page for these
    if(page.find("Invalid Link")!=std::string::npos||page.find("doesn't exist")!=std::string::npos)
      throw std::runtime_error("Dropbox has no file for this modpack link (deleted, or a wrong link)");
    if(page.find("too much traffic")!=std::string::npos)
      throw std::runtime_error("Dropbox's download limit for this modpack is reached; try again later");
  }
  throw std::runtime_error("The modpack link opened a web page, not a ZIP file");
}
}
// Google Drive's virus-scan page (large files, or Drive changing its rules): a GET form "download-form" whose hidden
// inputs (id, export, confirm, uuid) lead to the file. Returns that URL, or empty when the page is not that form.
std::string drive_confirm_url(const std::string& page) {
  constexpr auto npos=std::string::npos;
  const auto marker=page.find("id=\"download-form\"");if(marker==npos)return {};
  const auto form=page.rfind("<form",marker),form_end=page.find("</form>",marker);
  if(form==npos||form_end==npos)return {};
  auto attr=[](const std::string& tag,const std::string& name)->std::string{
    auto p=tag.find(" "+name+"=\"");if(p==npos)return {};
    p+=name.size()+3;const auto q=tag.find('"',p);return q==npos?std::string():tag.substr(p,q-p);
  };
  auto token=[](const std::string& s){return !s.empty()&&s.size()<=128&&s.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-")==npos;};
  const std::string action=attr(page.substr(form,page.find('>',form)-form+1),"action");
  if(action!="https://drive.usercontent.google.com/download")return {};
  std::string query;bool has_id=false;
  for(auto p=page.find("<input",form);p<form_end;p=page.find("<input",p+1)) {
    const std::string tag=page.substr(p,page.find('>',p)-p+1);
    if(attr(tag,"type")!="hidden")continue;
    const auto name=attr(tag,"name"),value=attr(tag,"value");
    if(!token(name)||!token(value))return {};
    has_id|=name=="id";query+=(query.empty()?"?":"&")+name+"="+value;
  }
  return has_id?action+query:std::string();
}
std::vector<uint8_t> download(const std::string& link,std::atomic<unsigned>& progress,std::atomic<bool>& cancel) {
  std::string url=direct_download_url(link); // share links -> direct file links (mod_protocol.hpp)
  constexpr size_t limit=1024ull*1024*1024;
  for(int attempt=0;;++attempt) {
    const std::string host=url_host(url);
    platform::HttpHead head;bool got_head=false,html=false;std::string page;std::vector<uint8_t> result;
    platform::http_get(url,cancel,[&](const platform::HttpHead& h){
      head=h;got_head=true;check_status(h,host);html=is_html(h.content_type);
      if(!html&&h.length>limit)throw std::runtime_error("Mod download exceeds 1 GiB");
    },[&](const uint8_t* data,size_t n){
      if(html){page.append(reinterpret_cast<const char*>(data),n);return page.size()<(1u<<18);}
      if(result.size()+n>limit)throw std::runtime_error("Mod download exceeds 1 GiB");
      result.insert(result.end(),data,data+n);
      progress=head.length?static_cast<unsigned>(std::min<uint64_t>(999,result.size()*1000ull/head.length)):0;
      return true;
    });
    if(cancel)throw std::runtime_error("Download cancelled");
    if(!got_head)throw std::runtime_error("Mod download failed (no response)");
    if(html){url=web_page(head,host,page,attempt);continue;}
    if(head.length&&result.size()!=head.length)throw std::runtime_error("Incomplete mod download");
    progress=1000;return result;
  }
}
// A pack of the mods folder with exactly these bytes (the server's SHA-256): the catalog's own entry, so the Mods
// page sees it in use, whatever its file name or offline enable state.
static std::shared_ptr<Pack> installed(const Requirement& r) {
  auto& c=catalog();
  for(auto& p:c.packs)
    if(p->valid()&&c.compatible(*p)&&!p->bytes.empty()&&digest(p->bytes)==r.sha256)return p;
  auto target=c.root/(r.sha256+".zip");
  if(std::filesystem::is_regular_file(target)){auto p=Pack::open(target);if(p->valid()&&c.compatible(*p)&&digest(p->bytes)==r.sha256)return p;}
  return nullptr;
}
namespace {
std::string tr(const std::string& english){return translate_hook?translate_hook(english):english;}
// A ready copy in the mods folder under its SHA-256 name (a download of an earlier session), else null.
std::shared_ptr<Pack> on_disk(const Requirement& r) {
  auto target=catalog().root/(r.sha256+".zip");
  if(!std::filesystem::is_regular_file(target))return nullptr;
  auto p=Pack::open(target);
  return p->valid()&&digest(p->bytes)==r.sha256?p:nullptr;
}
// Downloaded bytes checked against the server's SHA-256 and saved as <sha256>.zip; error says why not.
std::shared_ptr<Pack> save_download(const Requirement& r,const std::vector<uint8_t>& bytes,std::string& error) {
  auto& c=catalog();
  if(digest(bytes)!=r.sha256){error="Downloaded modpack SHA256 does not match the server list";return nullptr;}
  auto target=c.root/(r.sha256+".zip");
  // A per-process sibling avoids sharing partial downloads between clients.
  auto temp=target;temp+=".part"+std::to_string(platform::process_id());
  try {
    {std::ofstream out(temp,std::ios::binary|std::ios::trunc);out.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());if(!out)throw std::runtime_error("Cannot save downloaded ZIP");}
    auto p=Pack::open(temp);if(!p->valid())throw std::runtime_error(p->error);
    if(!c.compatible(*p))throw std::runtime_error("Server modpack is incompatible with the selected disc");
    if(std::filesystem::exists(target))throw std::runtime_error("An invalid file already exists at the downloaded modpack path");
    std::filesystem::rename(temp,target);p->file=target;
    return p;
  }catch(const std::exception& e){error=e.what();std::error_code ec;std::filesystem::remove(temp,ec);return nullptr;}
}
// The question: which packs are missing and what downloading them does; last, what the refusing button does (the
// native window says Yes / No, the in-game box Download / Cancel).
std::string question(const std::string& missing,bool ingame_box=false) {
  return tr("This server needs these modpacks, which are not installed yet:")+"\n\n"+missing+"\n"+
         tr("Download them now? They are added to your Mods list and used while you play on servers that require them. "
            "They stay disabled for offline play unless you enable them in Mods.")+"\n\n"+
         tr(ingame_box?"Cancel returns to the title screen.":"No returns to the title screen.");
}
}

bool download_prompt(const std::vector<Requirement>& required,std::vector<std::shared_ptr<Pack>>& packs,std::string& error) {
  if(required.empty())return true;
  // Packs already in the mods folder are used as they are: the prompt only asks about packs still to download.
  std::vector<std::shared_ptr<Pack>> found(required.size());
  std::string missing;
  for(size_t i=0;i<required.size();++i){found[i]=installed(required[i]);if(!found[i])missing+=required[i].name+"\n";}
  if(!missing.empty() && !platform::ask_yes_no("Server modpacks",question(missing)))return false;
  auto& c=catalog();std::filesystem::create_directories(c.root);
  for(size_t i=0;i<required.size();++i)for(const auto& r=required[i];;) {
    error.clear();std::shared_ptr<Pack> p=found[i];
    if(p){p->session=true;packs.push_back(p);break;}   // installed: its offline enable state stays as it is
    p=on_disk(r);
    if(!p) {
      std::vector<uint8_t> bytes;
      if(!progress_download(r,bytes,error)&&error=="Download cancelled")return false;
      if(error.empty())p=save_download(r,bytes,error);
    }
    if(p&&!c.compatible(*p)){error="Server modpack is incompatible with the selected disc";p.reset();}
    if(p){p->enabled=false;p->session=true;packs.push_back(p);break;}
    if(!platform::ask_retry("Mod download failed",error+"\n\nRetry the download?"))return false;
  }
  return true;
}

// ---- the in-game flow (ingame()): the same steps, one per call, answers from the in-game dialog ----
namespace {
struct Flow {
  enum Stage { Idle, Ask, Download, Failed, Done } stage=Idle;
  std::vector<Requirement> required;
  std::vector<std::shared_ptr<Pack>> found, packs;
  size_t index=0;
  std::thread worker;
  std::atomic<unsigned> progress{0};
  std::atomic<bool> cancel{false}, finished{false};
  std::vector<uint8_t> bytes;
  std::string error;
  unsigned shown=~0u;   // the percentage on screen
};
Flow flow;
void stop_worker(){if(flow.worker.joinable()){flow.cancel=true;flow.worker.join();}}
void reset(){stop_worker();flow.stage=Flow::Idle;flow.required.clear();flow.found.clear();flow.packs.clear();flow.index=0;}
std::string progress_text(){
  const auto& r=flow.required[flow.index];
  std::string text=tr("Downloading server modpack")+"\n\n"+r.name;
  if(flow.required.size()>1)text+="  ("+std::to_string(flow.index+1)+" / "+std::to_string(flow.required.size())+")";
  return text+"\n\n"+std::to_string(flow.progress/10)+" %";
}
// Takes the packs that need no download, then starts the next download (Download) or is done (Done).
void next() {
  auto& c=catalog();
  for(;flow.index<flow.required.size();++flow.index) {
    const auto& r=flow.required[flow.index];
    std::shared_ptr<Pack> p=flow.found[flow.index];
    if(p){p->session=true;flow.packs.push_back(p);continue;}   // installed: its offline enable state stays as it is
    p=on_disk(r);
    if(p&&c.compatible(*p)){p->enabled=false;p->session=true;flow.packs.push_back(p);continue;}
    flow.stage=Flow::Download;flow.progress=0;flow.cancel=false;flow.finished=false;flow.bytes.clear();flow.error.clear();
    flow.shown=~0u;
    flow.worker=std::thread([url=r.url]{
      try{flow.bytes=download(url,flow.progress,flow.cancel);}catch(const std::exception& e){flow.error=e.what();}
      flow.finished=true;
    });
    dialog_hooks.show(tr("Server modpacks").c_str(),progress_text().c_str(),"",tr("Cancel").c_str());
    flow.shown=flow.progress/10;
    return;
  }
  flow.stage=Flow::Done;
}
}

int download_begin(const std::vector<Requirement>& required) {
  reset();
  if(required.empty())return 1;
  flow.required=required;flow.found.resize(required.size());
  std::string missing;
  for(size_t i=0;i<required.size();++i){flow.found[i]=installed(required[i]);if(!flow.found[i])missing+=required[i].name+"\n";}
  std::filesystem::create_directories(catalog().root);
  if(missing.empty()){next();return flow.stage==Flow::Done?1:3;}
  flow.stage=Flow::Ask;
  dialog_hooks.show(tr("Server modpacks").c_str(),question(missing,true).c_str(),tr("Download").c_str(),tr("Cancel").c_str());
  return 3;
}

int download_poll() {
  switch(flow.stage) {
  case Flow::Ask: {
    const int answer=dialog_hooks.result();
    if(answer<0)return 3;
    if(answer==0){reset();return 0;}
    next();
    break;
  }
  case Flow::Download: {
    if(dialog_hooks.result()==0)flow.cancel=true;   // Cancel (or B) while downloading
    if(!flow.finished) {
      if(flow.progress/10!=flow.shown){flow.shown=flow.progress/10;dialog_hooks.text(progress_text().c_str());}
      return 3;
    }
    flow.worker.join();
    if(flow.cancel){dialog_hooks.close();reset();return 0;}
    std::shared_ptr<Pack> p;
    if(flow.error.empty())p=save_download(flow.required[flow.index],flow.bytes,flow.error);
    flow.bytes.clear();flow.bytes.shrink_to_fit();
    if(p){p->enabled=false;p->session=true;flow.packs.push_back(p);++flow.index;next();break;}
    flow.stage=Flow::Failed;
    dialog_hooks.show(tr("Mod download failed").c_str(),(flow.error+"\n\n"+tr("Retry the download?")).c_str(),
                      tr("Retry").c_str(),tr("Cancel").c_str());
    return 3;
  }
  case Flow::Failed: {
    const int answer=dialog_hooks.result();
    if(answer<0)return 3;
    if(answer==0){reset();return 0;}
    next();
    break;
  }
  case Flow::Done: break;
  default: return 0;
  }
  if(flow.stage!=Flow::Done)return 3;
  dialog_hooks.close();
  return 1;
}

void download_abandon() {
  if(flow.stage==Flow::Idle)return;
  reset();
  if(ingame())dialog_hooks.close();
}

std::vector<std::shared_ptr<Pack>> download_take() {
  auto packs=std::move(flow.packs);
  reset();
  return packs;
}

DialogHooks dialog_hooks;
namespace {std::atomic<bool> ingame_on{false};}
void set_ingame(bool on){ingame_on=on;}
bool ingame(){return ingame_on&&dialog_hooks.show&&dialog_hooks.text&&dialog_hooks.result&&dialog_hooks.close;}
void notify(const std::string& title,const std::string& text) {
  if(ingame()){dialog_hooks.show(tr(title).c_str(),text.c_str(),tr("OK").c_str(),"");return;}
  platform::show_error(title,text);
}
} // namespace caelum::mods
