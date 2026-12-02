#define PSO_GFX_BUILD
#include "pso_gfx.h"
#include "pso_mods.hpp"
#include "mod_download.hpp"
#include "mod_platform.hpp"
#include "../runtime/pso_mod_api.h"
#include <dolphin/gx.h>
#include <aurora/texture.hpp>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <unordered_set>

extern "C" int pso_mod_relaunch(int online);

namespace caelum::mods {
namespace {
std::recursive_mutex mutex;
struct File { std::shared_ptr<Pack> pack; size_t entry; int merged = -1; };
std::vector<File> files;
// A card file several served packs carry (modpacks.hpp mergeable_file): one entry of files per set of parts, so its ID
// stays stable while the same packs serve it. parts: indexes into files, lowest priority first.
struct Merged { std::string key; std::vector<size_t> parts; std::vector<uint8_t> bytes; };
std::vector<Merged> merged;
std::vector<unsigned> sessionFiles;   // lookup priority is separate from stable file IDs
aurora::texture::ReplacementGroup textures, sessionTextures;
std::vector<std::shared_ptr<Pack>> sessionPacks;
std::shared_ptr<Pack> cachePack;
size_t cacheIndex=0;
std::vector<uint8_t> cacheBytes;
bool texture_read(void* user,const char* path,std::vector<uint8_t>& out) {
  auto* p=static_cast<Pack*>(user);
  try { for(size_t i=0;i<p->entries.size();++i)if(p->entries[i].path==path){out=p->read(i);return true;} } catch(...){}
  return false;
}
bool is_texture(const Entry& e){return lower(e.path).starts_with("texturepack/");}
// Server modpacks waiting for the server's keys (F2 flag 4 sent), with the one-time key of the request.
std::vector<std::shared_ptr<Pack>> pendingPacks;
serverpack::Key pendingSecret{};
std::string pendingRequest;
// Server modpacks never outlive their session: their files become unavailable and their keys are wiped.
void drop_server_packs() {
  // File IDs are offsets into this table, also cached as virtual DVD offsets by host.c. Never erase entries:
  // ending a sealed session must not move another pack's IDs or alias an old handle to a different file.
  // serves() rejects revoked grants, and lock() wipes the keys. Rejoining reuses these same entries.
  cachePack.reset();cacheBytes.clear();
  std::unordered_set<Pack*> locked;
  auto lock_pack=[&](const std::shared_ptr<Pack>& p){
    if(p->is_server_pack() && locked.insert(p.get()).second){p->session=false;p->lock();}
  };
  for(auto& f:files)if(f.pack)lock_pack(f.pack);
  for(auto& p:catalog().packs)lock_pack(p);
  for(auto& p:pendingPacks)lock_pack(p);
  pendingPacks.clear();pendingRequest.clear();
  crypto_wipe(pendingSecret.data(),pendingSecret.size());
}
// Publish only after every required archive has downloaded, verified and (server modpacks) unlocked.
// No local enable preference is changed by the server flow.
void publish(const std::vector<std::shared_ptr<Pack>>& packs) {
  for(auto& p:packs) {
    p->session=true;
    // Newly downloaded archives must keep the same Pack object on a later connection, just like startup packs.
    auto& known=catalog().packs;
    if(std::find(known.begin(),known.end(),p)==known.end())known.push_back(p);
    for(size_t i=0;i<p->entries.size();++i) {
      const auto& e=p->entries[i];
      if(is_texture(e)) {
        auto r=aurora::texture::register_virtual_replacement(e.path,{texture_read,p.get()},{10000});
        if(r.id)sessionTextures.registrations.push_back(r);
      }else if(lower(e.path)!="mod.txt" && lower(e.path)!="caelum_modkit_metadata.json" && !lower(e.path).starts_with("caelum_modkit/")){
        auto found=std::find_if(files.begin(),files.end(),[&](const File& f){return f.pack==p && f.entry==i;});
        if(found==files.end()){files.push_back({p,i});sessionFiles.push_back(static_cast<unsigned>(files.size()));}
        else sessionFiles.push_back(static_cast<unsigned>(found-files.begin()+1));
      }
    }
    sessionPacks.push_back(p);
  }
}
// A server's copy of a modpack replaces the player's other copies of the same project (same name and author) once it
// is ready: published, so the download or unlock has succeeded (2026-11-20: updates used to pile up as duplicates).
void supersede_older(const std::vector<std::shared_ptr<Pack>>& packs) {
  for(auto& p:packs)
    if(const size_t n=catalog().supersede(p))
      std::fprintf(stderr,"[mods] %s: removed %zu older cop%s (server copy %s)\n",p->name.c_str(),n,n==1?"y":"ies",p->file.filename().string().c_str());
}
}
std::string (*server_name_hook)()=nullptr;
// A file this process serves now: an active pack's (offline: enabled packs; online: the server's session packs), or,
// online, a cosmetic file of an enabled local pack (pso_mod_cosmetic_file: looks and sound, never gameplay).
static bool serves(const File& f) {
  if(f.merged>=0) {   // a merged card file: while every part is still served
    for(size_t part:merged[f.merged].parts)if(!serves(files[part]))return false;
    return true;
  }
  const auto& c=catalog(); const auto& p=*f.pack;
  if(c.active(p))return true;
  return c.online && p.valid() && p.enabled && c.compatible(p) && pso_mod_cosmetic_file(p.entries[f.entry].path.c_str());
}
Catalog& catalog() {
  static Catalog c([]{
    const char* env=std::getenv("PSO_MODS");
    return env&&*env?std::filesystem::u8path(env):std::filesystem::path("mods");
  }()); return c;
}
void refresh() {
  std::lock_guard lock(mutex);
  auto& c=catalog();auto previous=c.packs;c.scan();
  // Opening Mods must not replace the live objects backing stable DVD handles and session authorization.
  for(auto& p:c.packs)for(auto& old:previous)if(p->file==old->file && p->bytes==old->bytes) {
    old->enabled=p->enabled;p=old;break;
  }
  if(!c.online)c.collapse_duplicates();   // online, the server's copy decides (supersede_older)
}
std::string (*translate_hook)(const std::string&)=nullptr;
static std::string tr(const std::string& english){return translate_hook?translate_hook(english):english;}
std::string conflict_message(const std::string& name,const std::vector<Conflict>& found,bool installed) {
  // pieces from the launcher table (pso_i18n_table.inc), so the popup reads in the launcher's language
  std::string out=tr(installed?name+" was installed, but it stays disabled.":name+" cannot be enabled.");
  for(const auto& c:found) {
    out+="\n\n"+tr("It changes files that the enabled modpack "+c.pack->name+" already changes:");
    for(size_t i=0;i<c.files.size()&&i<12;++i)out+="\n    "+c.files[i];
    if(c.files.size()>12)out+="\n    "+tr(std::to_string(c.files.size()-12)+" more files");
  }
  out+="\n\n"+tr(found.size()>1?"Disable those modpacks first; then this one can be enabled.":
                                       "Disable that modpack first; then this one can be enabled.");
  return out;
}
std::string conflict_summary(const std::string& name,const std::vector<Conflict>& found,bool installed) {
  // one or two lines for the Mods page's message line (a fixed height); the files are in the popup (show_conflicts)
  std::string out=tr(installed?name+" was installed, but it stays disabled.":name+" cannot be enabled.");
  if(found.size()==1)out+=" "+tr("It conflicts with the enabled modpack "+found[0].pack->name+".");
  else out+=" "+tr("It conflicts with "+std::to_string(found.size())+" enabled modpacks.");
  return out+" "+tr("The conflict window lists the files.");
}
void show_conflicts(const std::string& name,const std::vector<Conflict>& found,bool installed) {
  try{platform::show_error(tr("Modpack conflict"),conflict_message(name,found,installed));}catch(...){}
}
std::string pick_install() {
  std::filesystem::path path;
  try{path=platform::pick_zip("Install modpack");}catch(const std::exception& e){return e.what();}
  if(path.empty())return "";
  std::string error;std::vector<Conflict> found;
  if(!catalog().install(path,false,error,&found))return error;
  if(!found.empty()) {   // installed, kept disabled: say which enabled pack and which of its files are in the way
    std::string name;for(const auto& p:catalog().packs)if(p->file.filename()==path.filename())name=p->name;
    if(name.empty())name=path.filename().string();
    show_conflicts(name,found,true);
    return conflict_summary(name,found,true);
  }
  return "Installed. Enable the modpack to use it offline.";
}
static void init_impl(const char* region) {
  std::lock_guard lock(mutex);
  auto& c=catalog(); if(region)c.region=region;
  // Unregister while the previous Pack objects are still alive (workers may be reading them).
  aurora::texture::unregister_replacements(textures);textures.registrations.clear();
  aurora::texture::unregister_replacements(sessionTextures);sessionTextures.registrations.clear();sessionPacks.clear();sessionFiles.clear();
  c.scan(); c.online=std::getenv("PSO_MODS_CLEAN_BOOT") && std::string(std::getenv("PSO_MODS_CLEAN_BOOT"))=="1"; files.clear();merged.clear();cachePack.reset();cacheBytes.clear();
  if(const size_t n=c.collapse_duplicates())std::fprintf(stderr,"[mods] removed %zu duplicate server modpack cop%s\n",n,n==1?"y":"ies");
  int priority=0;
  for(auto& p:c.packs) {
    if(!p->valid()||!p->enabled||!c.compatible(*p))continue;
    for(size_t i=0;i<p->entries.size();++i) {
      const auto& e=p->entries[i];
      if(is_texture(e)) {
        auto r=aurora::texture::register_virtual_replacement(e.path,{texture_read,p.get()},{priority});
        if(r.id)textures.registrations.push_back(r);
      } else if(lower(e.path)!="mod.txt" && lower(e.path)!="caelum_modkit_metadata.json" && !lower(e.path).starts_with("caelum_modkit/"))files.push_back({p,i});
    }
    ++priority;
  }
}
static void init(const char* region) {
  try { init_impl(region); }
  catch(const std::exception& e) {
    std::lock_guard lock(mutex);
    aurora::texture::unregister_replacements(textures);textures.registrations.clear();
    aurora::texture::unregister_replacements(sessionTextures);sessionTextures.registrations.clear();
    files.clear();merged.clear();sessionPacks.clear();sessionFiles.clear();cachePack.reset();cacheBytes.clear();catalog().packs.clear();
    std::fprintf(stderr,"[mods] Cannot load modpacks: %s\n",e.what());
  }
}
static int lookup(const char* name,unsigned* id,unsigned* size) {
  std::lock_guard lock(mutex);
  if(!name||!id||!size)return 0;
  std::string key=lower(name);std::replace(key.begin(),key.end(),'\\','/'); key=key.substr(key.find_last_of('/')+1);
  auto& c=catalog();(void)c;
  std::vector<size_t> found;   // every served copy, highest priority first
  for(size_t n=files.size()+sessionFiles.size();n>0;--n) {
    const size_t index=n>files.size()?sessionFiles[n-files.size()-1]-1:n-1;
    const auto& f=files[index];
    if(f.merged>=0||!serves(f))continue;
    const auto& e=f.pack->entries[f.entry];
    auto path=lower(e.path); if(path.substr(path.find_last_of('/')+1)!=key)continue;
    if(std::find(found.begin(),found.end(),index)==found.end())found.push_back(index);
    if(!mergeable_file(key))break;   // other files: the highest priority copy
  }
  if(found.empty())return 0;
  if(found.size()>1) {   // a card file of several packs: served merged (lowest priority first)
    std::vector<size_t> parts(found.rbegin(),found.rend());
    for(size_t i=0;i<files.size();++i)
      if(files[i].merged>=0&&merged[files[i].merged].key==key&&merged[files[i].merged].parts==parts) {
        *id=static_cast<unsigned>(i+1);*size=static_cast<unsigned>(merged[files[i].merged].bytes.size());return 1;
      }
    try {
      std::vector<std::vector<uint8_t>> data;
      for(size_t part:parts)data.push_back(files[part].pack->read(files[part].entry));
      Merged m{key,parts,merge_files(key,data)};
      std::fprintf(stderr,"[mods] %s: merged from %zu modpacks (%zu bytes)\n",key.c_str(),parts.size(),m.bytes.size());
      merged.push_back(std::move(m));
      files.push_back({nullptr,0,static_cast<int>(merged.size()-1)});
      *id=static_cast<unsigned>(files.size());*size=static_cast<unsigned>(merged.back().bytes.size());return 1;
    } catch(const std::exception& e) {
      std::fprintf(stderr,"[mods] %s: cannot merge (%s); using one modpack's copy\n",key.c_str(),e.what());
    }
  }
  const auto& e=files[found[0]].pack->entries[files[found[0]].entry];
  *id=static_cast<unsigned>(found[0]+1);*size=e.size;return 1;
}
static int read(unsigned id,unsigned offset,void* dst,unsigned size) {
  std::lock_guard lock(mutex);
  try {
    if(!id||id>files.size())return 0;
    const auto& f=files[id-1];if(!serves(f))return 0;
    if(f.merged>=0) {
      const auto& bytes=merged[f.merged].bytes;
      if(offset>bytes.size()||size>bytes.size()-offset)return 0;
      std::memcpy(dst,bytes.data()+offset,size);return 1;
    }
    if(cachePack!=f.pack||cacheIndex!=f.entry){cacheBytes=f.pack->read(f.entry);cachePack=f.pack;cacheIndex=f.entry;}
    if(offset>cacheBytes.size()||size>cacheBytes.size()-offset)return 0;
    std::memcpy(dst,cacheBytes.data()+offset,size); return 1;
  } catch(...){return 0;}
}
static void online(int value) {
  std::lock_guard lock(mutex); auto& c=catalog();
  if(value!=2 && c.online==bool(value))return;
  c.online=value!=0;cacheBytes.clear();cachePack.reset();
  if(!value)download_abandon();   // left online while the in-game modpack dialog was up
  if(!value || value==2) {
    aurora::texture::unregister_replacements(sessionTextures);sessionTextures.registrations.clear();
    for(auto& p:sessionPacks)p->session=false;
    sessionPacks.clear();sessionFiles.clear();
    drop_server_packs();
  }
}
// The packs are ready (installed or downloaded): this session's packs, or 2 when server modpacks need their keys.
static int manifest_ready(std::vector<std::shared_ptr<Pack>>& packs) {
    aurora::texture::unregister_replacements(sessionTextures);sessionTextures.registrations.clear();
    for(auto& p:sessionPacks)p->session=false;
    sessionPacks.clear();sessionFiles.clear();
    drop_server_packs();
    serverpack::KeyRequest request;
    for(auto& p:packs)if(p->is_server_pack())request.packs.push_back(p->server->header.id);
    if(request.packs.empty()){publish(packs);supersede_older(packs);return 1;}
    // Server modpacks: ask this server for their keys with a one-time X25519 key (F2 flag 4, host.c)
    pendingSecret=serverpack::random_array<serverpack::Key>();
    crypto_x25519_public_key(request.client_public.data(),pendingSecret.data());
    pendingRequest=serverpack::write_key_request(request);
    pendingPacks=packs;
    return 2;
}
// The server's mod list (F2 flag 1). 1 ready, 0 refused, 2 server modpacks need keys, 3 (ingame() only) the player is
// asked in the in-game dialog: the exe calls manifest_poll each frame until it says something else.
static int manifest(const void* data,unsigned size) {
  std::lock_guard lock(mutex);
  try {
    if(!catalog().online || !data || size>30000)return 0;
    auto required=parse_manifest(std::string(static_cast<const char*>(data),size));
    std::vector<std::shared_ptr<Pack>> packs;std::string error;
    if(ingame()) {
      const int r=download_begin(required);
      if(r!=1)return r;
      packs=download_take();
      return manifest_ready(packs);
    }
    if(!download_prompt(required,packs,error))return 0;
    return manifest_ready(packs);
  }catch(const std::exception& e) {
    notify("Invalid server modpack list",e.what());return 0;
  }
}
static int manifest_poll() {
  std::lock_guard lock(mutex);
  try {
    const int r=download_poll();
    if(r!=1)return r;
    auto packs=download_take();
    return manifest_ready(packs);
  }catch(const std::exception& e) {
    notify("Server modpacks",e.what());return 0;
  }
}
static unsigned key_request(void* out,unsigned capacity) {
  std::lock_guard lock(mutex);
  if(!out||pendingRequest.empty()||pendingRequest.size()>capacity)return 0;
  std::memcpy(out,pendingRequest.data(),pendingRequest.size());
  return static_cast<unsigned>(pendingRequest.size());
}
// F2 flag 5: the server's signed keys. Each server modpack must pin the replying server and get its key.
static int server_keys(const void* data,unsigned size) {
  std::lock_guard lock(mutex);
  try {
    if(pendingPacks.empty()||!data||size>8192)return 0;
    serverpack::Key client_public;
    crypto_x25519_public_key(client_public.data(),pendingSecret.data());
    auto reply=serverpack::open_key_reply(std::string(static_cast<const char*>(data),size),pendingSecret,client_public);
    crypto_wipe(pendingSecret.data(),pendingSecret.size());
    std::string refused;
    const std::string server=server_name_hook?server_name_hook():"";
    for(auto& p:pendingPacks) {
      if(!p->is_server_pack())continue;
      auto key=reply.keys.find(p->server->header.id);
      if(key==reply.keys.end()||!p->server->header.allows(reply.server_identity)){refused+=p->name+"\n";continue;}
      p->unlock(key->second);
      Catalog::mark_used(*p,server);   // the Mods page's "Server:" line (also when the server name is unknown)
    }
    for(auto& [id,key]:reply.keys)crypto_wipe(key.data(),key.size());
    if(!refused.empty()) {
      drop_server_packs();
      notify("Server modpacks","This server cannot unlock these server modpacks:\n\n"+refused+
          "\nThey were made for a different server, or this server has no key for them.");
      return 0;
    }
    publish(pendingPacks);
    supersede_older(pendingPacks);
    pendingPacks.clear();pendingRequest.clear();
    return 1;
  }catch(const std::exception& e) {
    drop_server_packs();
    notify("Server modpacks",e.what());return 0;
  }
}
} // namespace caelum::mods

/* The in-game modpack dialog (user 2026-11-17): an exe that can wait for the answer calls pso_mod_async(1) once; then
 * manifest() may return 3 and pso_mod_manifest_poll() gives the final answer (1 / 0 / 2 as manifest) - an older exe
 * never calls it and keeps the native windows. */
extern "C" PSO_GFX_API void pso_mod_async(int on) { caelum::mods::set_ingame(on != 0); }
extern "C" PSO_GFX_API int pso_mod_manifest_poll(void) { return caelum::mods::manifest_poll(); }

extern "C" PSO_GFX_API int pso_mod_api_v1(PsoModApi* out,unsigned size) {
  if(!out||size!=sizeof(PsoModApi))return 0;
  *out={caelum::mods::init,caelum::mods::lookup,caelum::mods::read,caelum::mods::online,caelum::mods::manifest,pso_mod_relaunch,
        caelum::mods::key_request,caelum::mods::server_keys};return 1;
}
