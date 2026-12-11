#include "modpacks.hpp"
#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <zlib.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace caelum::mods {
namespace {
constexpr uint64_t maxArchive = 1024ull * 1024 * 1024;
constexpr uint64_t maxEntry = 256ull * 1024 * 1024;
constexpr uint64_t maxExpanded = 4ull * 1024 * 1024 * 1024;
uint16_t u16(const std::vector<uint8_t>& b, size_t o) {
  if (o > b.size() || b.size()-o < 2) throw std::runtime_error("Truncated ZIP");
  return b[o] | (b[o+1]<<8);
}
uint32_t u32(const std::vector<uint8_t>& b, size_t o) { return u16(b,o) | (uint32_t(u16(b,o+2))<<16); }
void require(bool ok, const char* error) { if (!ok) throw std::runtime_error(error); }
std::string trim(std::string s) {
  const auto a=s.find_first_not_of(" \t\r\n"), z=s.find_last_not_of(" \t\r\n");
  return a==std::string::npos ? "" : s.substr(a,z-a+1);
}
std::string safe_path(std::string s) {
  require(!s.empty() && s.size()<1024, "Invalid ZIP filename");
  std::replace(s.begin(),s.end(),'\\','/');
  require(s.front()!='/', "Absolute ZIP path");
  for (unsigned char c:s) require(c>=32 && c!=':' && c!=127, "Invalid ZIP path");
  std::istringstream parts(s); std::string part;
  while(std::getline(parts,part,'/')) require(!part.empty() && part!="." && part!=".." && part.back()!='.' && part.back()!=' ', "Unsafe ZIP path");
  return s;
}
}
std::string lower(std::string s) { for(char& c:s) if(c>='A'&&c<='Z')c+=32; return s; }
std::string digest(const std::vector<uint8_t>& bytes) {
#ifdef _MSC_VER   /* MinGW's bcrypt.h has no BCRYPT_SHA256_ALG_HANDLE: MinGW builds use the portable code below */
  uint8_t hash[32];
  require(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,const_cast<PUCHAR>(bytes.data()),static_cast<ULONG>(bytes.size()),hash,32)>=0,"SHA256 failed");
  const char* hex="0123456789abcdef"; std::string s;
  for(auto c:hash){s+=hex[c>>4];s+=hex[c&15];} return s;
#else
  // FIPS 180-4 SHA-256 (no system crypto library needed on Linux).
  static const uint32_t k[64]={
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,
    0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,
    0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,
    0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
  uint32_t h[8]={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
  auto rotr=[](uint32_t x,int n){return (x>>n)|(x<<(32-n));};
  auto block=[&](const uint8_t* p){
    uint32_t w[64];
    for(int i=0;i<16;++i)w[i]=uint32_t(p[i*4])<<24|uint32_t(p[i*4+1])<<16|uint32_t(p[i*4+2])<<8|p[i*4+3];
    for(int i=16;i<64;++i){
      const uint32_t s0=rotr(w[i-15],7)^rotr(w[i-15],18)^(w[i-15]>>3),s1=rotr(w[i-2],17)^rotr(w[i-2],19)^(w[i-2]>>10);
      w[i]=w[i-16]+s0+w[i-7]+s1;
    }
    uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
    for(int i=0;i<64;++i){
      const uint32_t t1=hh+(rotr(e,6)^rotr(e,11)^rotr(e,25))+((e&f)^(~e&g))+k[i]+w[i];
      const uint32_t t2=(rotr(a,2)^rotr(a,13)^rotr(a,22))+((a&b)^(a&c)^(b&c));
      hh=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;
    }
    h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=hh;
  };
  const size_t full=bytes.size()/64*64;
  for(size_t i=0;i<full;i+=64)block(bytes.data()+i);
  uint8_t tail[128]={};const size_t rest=bytes.size()-full;
  std::copy_n(bytes.data()+full,rest,tail);tail[rest]=0x80;
  const size_t tail_size=rest<56?64:128;const uint64_t bits=uint64_t(bytes.size())*8;
  for(int i=0;i<8;++i)tail[tail_size-1-i]=uint8_t(bits>>(8*i));
  for(size_t i=0;i<tail_size;i+=64)block(tail+i);
  const char* hex="0123456789abcdef"; std::string s;
  for(uint32_t v:h)for(int i=28;i>=0;i-=4)s+=hex[(v>>i)&15];
  return s;
#endif
}
namespace {
std::vector<uint8_t> inflate_raw(const uint8_t* data,size_t size,uint32_t expected) {
  std::vector<uint8_t> out(std::max(1u,expected));
  z_stream z{}; require(inflateInit2(&z,-MAX_WBITS)==Z_OK,"ZIP inflate initialization failed");
  z.next_in=const_cast<Bytef*>(data); z.avail_in=static_cast<uInt>(size);
  z.next_out=out.data(); z.avail_out=static_cast<uInt>(out.size());
  const int result=inflate(&z,Z_FINISH);
  const bool ok=result==Z_STREAM_END && z.total_out==expected && z.total_in==size;
  inflateEnd(&z); require(ok,"Corrupt compressed data");
  out.resize(expected); return out;
}
}
std::vector<uint8_t> Pack::read(size_t index) const {
  const auto& e=entries.at(index);
  require(uint64_t(e.offset)+e.compressed<=bytes.size(),"Truncated ZIP entry");
  if(e.method&SEALED) {   // server modpack file: authenticated decryption, then the inner method
    require(server&&server->unlocked,"Server modpack is locked");
    const std::string plain=serverpack::open(server->key,server->header.id,std::to_string(e.crc),bytes.data()+e.offset,e.compressed);
    std::vector<uint8_t> out;
    if((e.method&0xFF)==8)out=inflate_raw(reinterpret_cast<const uint8_t*>(plain.data()),plain.size(),e.size);
    else out.assign(plain.begin(),plain.end());
    require(out.size()==e.size,"Server modpack file size mismatch");
    return out;
  }
  std::vector<uint8_t> out(std::max(1u,e.size));
  if(e.method==0) {
    require(e.size==e.compressed,"Invalid stored ZIP size");
    std::copy_n(bytes.data()+e.offset,e.size,out.data());
  } else {
    z_stream z{}; require(inflateInit2(&z,-MAX_WBITS)==Z_OK,"ZIP inflate initialization failed");
    z.next_in=const_cast<Bytef*>(bytes.data()+e.offset); z.avail_in=e.compressed;
    z.next_out=out.data(); z.avail_out=static_cast<uInt>(out.size());
    const int result=inflate(&z,Z_FINISH);
    const bool ok=result==Z_STREAM_END && z.total_out==e.size && z.total_in==e.compressed;
    inflateEnd(&z); require(ok,"Corrupt ZIP compressed data");
  }
  require(crc32(0,out.data(),e.size)==e.crc,"ZIP CRC mismatch");
  out.resize(e.size); return out;
}
std::shared_ptr<Pack> Pack::open(const std::filesystem::path& file) {
  auto p=std::make_shared<Pack>(); p->file=file; p->name=file.filename().string();
  try {
    std::ifstream f(file,std::ios::binary|std::ios::ate);
    require(bool(f),"Cannot read ZIP"); const auto length=f.tellg();
    require(length>=22 && uint64_t(length)<=maxArchive,"ZIP size must be between 22 bytes and 1 GiB");
    p->bytes.resize(static_cast<size_t>(length)); f.seekg(0); f.read(reinterpret_cast<char*>(p->bytes.data()),length);
    require(bool(f),"Cannot read ZIP"); const auto& b=p->bytes;
    size_t end=b.size()-22, minimum=b.size()>65557 ? b.size()-65557 : 0;
    while(u32(b,end)!=0x06054b50 || end+22+u16(b,end+20)!=b.size()) { require(end>minimum,"Missing ZIP directory"); --end; }
    require(u16(b,end+4)==0 && u16(b,end+6)==0 && u16(b,end+8)==u16(b,end+10),"Multipart ZIPs unsupported");
    const uint32_t count=u16(b,end+10), dirSize=u32(b,end+12), dir=u32(b,end+16);
    require(count>0 && count<65535 && uint64_t(dir)+dirSize==end,"Invalid ZIP directory (ZIP64 unsupported)");
    size_t pos=dir; uint64_t total=0; std::set<std::string> paths; int metadata=-1;
    for(uint32_t i=0;i<count;++i) {
      require(pos+46<=end && u32(b,pos)==0x02014b50,"Invalid ZIP directory entry");
      const auto flags=u16(b,pos+8), method=u16(b,pos+10), nameLen=u16(b,pos+28), extra=u16(b,pos+30), comment=u16(b,pos+32);
      const uint32_t size=u32(b,pos+24), compressed=u32(b,pos+20), local=u32(b,pos+42);
      require(!(flags&0x2041) && (method==0||method==8),"Encrypted or unsupported ZIP method");
      require(u16(b,pos+34)==0,"Multipart ZIP entry unsupported");
      require(size<=maxEntry && compressed<=maxArchive && (total+=size)<=maxExpanded,"ZIP exceeds expanded size limit");
      require(pos+46ull+nameLen+extra+comment<=end && local+30ull<=dir,"Invalid ZIP entry bounds");
      require((u32(b,pos+38)>>16 & 0170000)!=0120000,"ZIP symlinks unsupported");
      std::string name(reinterpret_cast<const char*>(b.data()+pos+46),nameLen); name=safe_path(name);
      require(paths.insert(lower(name)).second,"Duplicate ZIP filename");
      require(u32(b,local)==0x04034b50 && u16(b,local+8)==method && u16(b,local+6)==flags,"Invalid ZIP local header");
      const auto ln=u16(b,local+26), le=u16(b,local+28); const uint64_t offset=uint64_t(local)+30+ln+le;
      require(offset+compressed<=dir && ln==nameLen,"Invalid ZIP data bounds");
      require(std::equal(b.begin()+local+30,b.begin()+local+30+ln,b.begin()+pos+46),"ZIP filename mismatch");
      if(!(flags&8))require(u32(b,local+14)==u32(b,pos+16)&&u32(b,local+18)==compressed&&u32(b,local+22)==size,"ZIP local sizes or CRC disagree with directory");
      if(name.back()!='/') {
        if(lower(name)=="mod.txt") { require(size<=16384,"mod.txt exceeds 16 KiB"); metadata=static_cast<int>(p->entries.size()); }
        p->entries.push_back({name,u32(b,pos+16),compressed,size,static_cast<uint32_t>(offset),method});
      } else {
        require(size==0,"ZIP directory contains file data");
        p->entries.push_back({name,u32(b,pos+16),compressed,size,static_cast<uint32_t>(offset),method});
        p->read(p->entries.size()-1);p->entries.pop_back();
      }
      pos+=46+nameLen+extra+comment;
    }
    require(pos==end,"Invalid ZIP directory size"); require(metadata>=0,"Not a valid modpack: root mod.txt is missing");
    for(size_t i=0;i<p->entries.size();++i) { auto data=p->read(i); if(int(i)!=metadata)continue;
      require(std::find(data.begin(),data.end(),0)==data.end(),"Invalid mod.txt");
      std::string text(data.begin(),data.end()); if(text.starts_with("\xEF\xBB\xBF"))text.erase(0,3);
      std::istringstream lines(text); std::string line; std::map<std::string,std::string> fields;
      while(std::getline(lines,line)) {
        line=trim(line); if(line.empty()||line[0]=='#'||line[0]==';')continue;
        auto eq=line.find('='); if(eq==std::string::npos)eq=line.find(':');
        require(eq!=std::string::npos,"mod.txt expects key=value lines");
        auto key=lower(trim(line.substr(0,eq))), value=trim(line.substr(eq+1));
        require(value.size()<=512 && fields.emplace(key,value).second,"Duplicate or oversized mod.txt field");
      }
      require(!fields["name"].empty()&&!fields["author"].empty()&&!fields["version"].empty(),"mod.txt requires name, author and version");
      p->name=fields["name"]; p->author=fields["author"]; p->version=fields["version"]; p->website=fields["website"];
      if(!fields["region"].empty())p->region=lower(fields["region"]);
      require(p->region=="any"||p->region=="pal"||p->region=="usa"||p->region=="japan","region must be any, pal, usa or japan");
      // game: the Modkit writes game=ep12 / ep12plus for Episode I&II packs (same ZIP format); Caelum runs Episode III.
      { auto game=lower(fields["game"]);
        require(game.empty()||game=="ep3",game.starts_with("ep12")?"This modpack is for Phantasy Star Online Episode I&II, not Episode III"
                                                                  :"This modpack is for another game, not Episode III"); }
    }
    // Server modpack: keep the ZIP's own entries aside; the game sees only mod.txt until the server's key unlocks it.
    for(const auto& e:p->entries)
      if(lower(e.path)==serverpack::HEADER_FILE) {
        auto state=std::make_shared<ServerPackState>();
        auto text=p->read(&e-p->entries.data());
        state->header=serverpack::parse_header(std::string(text.begin(),text.end()));
        state->zip_entries=p->entries;
        p->server=state;
        p->lock();
        auto note=file;note+=".server";
        std::error_code ec;
        if(std::filesystem::is_regular_file(note,ec)&&std::filesystem::file_size(note,ec)<=512) {
          std::ifstream in(note,std::ios::binary);std::getline(in,state->from_server);state->from_server=trim(state->from_server);
          state->used=true;
        }
        break;
      }
  } catch(const std::exception& e) { p->error=e.what(); p->bytes.clear(); p->entries.clear(); p->server.reset(); }
  return p;
}
void Pack::lock() {
  if(!server)return;
  crypto_wipe(server->key.data(),server->key.size());
  server->unlocked=false;
  entries.clear();
  for(const auto& e:server->zip_entries)if(lower(e.path)=="mod.txt")entries.push_back(e);
}
void Pack::unlock(const serverpack::Key& key) {
  require(server!=nullptr,"Not a server modpack");
  const auto& zip=server->zip_entries;
  auto find=[&](const std::string& name)->const Entry& {
    for(const auto& e:zip)if(e.path==name)return e;
    throw std::runtime_error("Damaged server modpack: "+name+" is missing");
  };
  const Entry& idx=find(serverpack::INDEX_FILE);
  require(idx.method==0,"Damaged server modpack index");
  const auto index=serverpack::parse_index(serverpack::open(key,server->header.id,"index",bytes.data()+idx.offset,idx.compressed));
  std::vector<Entry> unlocked;std::set<std::string> paths;uint64_t total=0;
  for(const auto& e:zip)if(lower(e.path)=="mod.txt"){unlocked.push_back(e);paths.insert("mod.txt");}
  for(const auto& item:index) {
    const Entry& blob=find(serverpack::entry_name(item.number));
    require(blob.method==0,"Damaged server modpack file");
    const std::string path=safe_path(item.path);
    require(paths.insert(lower(path)).second,"Duplicate file in server modpack");
    require(item.size<=maxEntry&&(total+=item.size)<=maxExpanded,"Server modpack exceeds expanded size limit");
    unlocked.push_back({path,item.number,blob.compressed,item.size,blob.offset,static_cast<uint16_t>(SEALED|item.method)});
  }
  server->key=key;server->unlocked=true;entries=std::move(unlocked);
}
Catalog::Catalog(std::filesystem::path path):root(std::move(path)){}
int compare_versions(const std::string& a,const std::string& b) {
  auto parts=[](const std::string& s){
    std::vector<std::string> out;std::string part;std::istringstream in(trim(s));
    while(std::getline(in,part,'.'))out.push_back(trim(part));
    return out;
  };
  const auto x=parts(a),y=parts(b);
  auto number=[](const std::string& s){return !s.empty()&&s.size()<=18&&s.find_first_not_of("0123456789")==std::string::npos;};
  for(size_t i=0;i<std::max(x.size(),y.size());++i) {
    const std::string p=i<x.size()?x[i]:"0",q=i<y.size()?y[i]:"0";
    if(number(p)&&number(q)){const auto m=std::stoull(p),n=std::stoull(q);if(m!=n)return m<n?-1:1;continue;}
    const auto lp=lower(p),lq=lower(q);if(lp!=lq)return lp<lq?-1:1;
  }
  return 0;
}
bool Catalog::server_provided(const Pack& p) {
  if(p.is_server_pack())return true;
  const std::string stem=p.file.stem().string();   // mod_download.cpp save_download: <sha256>.zip
  return lower(p.file.extension().string())==".zip"&&stem.size()==64&&stem.find_first_not_of("0123456789abcdef")==std::string::npos;
}
bool Catalog::same_project(const Pack& a,const Pack& b) {
  return a.valid()&&b.valid()&&lower(trim(a.name))==lower(trim(b.name))&&lower(trim(a.author))==lower(trim(b.author));
}
void Catalog::mark_used(Pack& p,const std::string& server) {
  if(!p.server||(p.server->used&&p.server->from_server==server)||(p.server->used&&server.empty()))return;
  auto note=p.file;note+=".server";
  std::ofstream out(note,std::ios::binary|std::ios::trunc);out<<server<<"\n";
  if(!out)return;
  p.server->from_server=server;p.server->used=true;
}
size_t Catalog::supersede(const std::shared_ptr<Pack>& keep) {
  if(!keep||!keep->valid()||!server_provided(*keep))return 0;
  std::error_code ec;
  if(!std::filesystem::is_regular_file(keep->file,ec))return 0;   // never remove the old copy before the new one is on disk
  size_t removed=0;
  for(size_t i=0;i<packs.size();) {
    auto old=packs[i];
    if(old==keep||old->file==keep->file||old->session||!server_provided(*old)||!same_project(*old,*keep)){++i;continue;}
    // Carry what the player had over to the copy that stays: where it was used, and (ordinary packs) offline enable.
    // (keep may already be marked used with an unknown server name: the old copy's known name still counts)
    if(old->server&&old->server->used&&keep->server&&(!keep->server->used||keep->server->from_server.empty())) {
      if(!keep->server->used||!old->server->from_server.empty()){keep->server->used=false;mark_used(*keep,old->server->from_server);}
    }
    if(old->enabled&&!keep->is_server_pack()&&!keep->enabled) {
      auto state=keep->file;state+=".enabled";std::ofstream out(state);out<<"enabled\n";if(out)keep->enabled=true;
    }
    auto note=old->file;note+=".server";auto state=old->file;state+=".enabled";
    std::filesystem::remove(state,ec);
    if(!std::filesystem::remove(old->file,ec)&&std::filesystem::exists(old->file)){++i;continue;}   // locked: try next time
    std::filesystem::remove(note,ec);
    packs.erase(packs.begin()+static_cast<std::ptrdiff_t>(i));++removed;
  }
  return removed;
}
size_t Catalog::collapse_duplicates() {
  std::vector<std::shared_ptr<Pack>> winners;
  auto mtime=[](const Pack& p){std::error_code ec;return std::filesystem::last_write_time(p.file,ec);};
  for(const auto& p:packs) {
    if(!p->valid()||!server_provided(*p))continue;
    auto w=std::find_if(winners.begin(),winners.end(),[&](const auto& q){return same_project(*p,*q);});
    if(w==winners.end()){winners.push_back(p);continue;}
    // the copy in use by the session always stays; else the highest version, then the newest download
    if((*w)->session)continue;
    const int v=compare_versions(p->version,(*w)->version);
    if(p->session||v>0||(v==0&&mtime(*p)>mtime(**w)))*w=p;
  }
  size_t removed=0;
  for(const auto& w:winners)removed+=supersede(w);
  return removed;
}
bool Catalog::compatible(const Pack& p) const { return p.region=="any"||p.region==region; }
// A server modpack is used only in the session of the server that unlocked it, never offline.
bool Catalog::active(const Pack& p) const {
  if(p.is_server_pack())return p.valid()&&compatible(p)&&online&&p.session&&p.server->unlocked;
  return p.valid()&&compatible(p)&&(online?p.session:p.enabled);
}
void Catalog::scan() {
  packs.clear(); std::error_code ec; std::filesystem::create_directories(root,ec);
  for(const auto& f:std::filesystem::directory_iterator(root)) {
    if(!f.is_regular_file()||lower(f.path().extension().string())!=".zip")continue;
    auto p=Pack::open(f.path()); auto state=f.path();state+=".enabled";
    p->enabled=!p->is_server_pack()&&std::filesystem::is_regular_file(state); packs.push_back(std::move(p));
  }
  std::sort(packs.begin(),packs.end(),[](const auto& a,const auto& b){return lower(a->file.filename().string())<lower(b->file.filename().string());});
}
static std::string file_key(const std::string& path) {
  std::string key=lower(path);std::replace(key.begin(),key.end(),'\\','/');
  if(key.starts_with("caelum_modkit/"))return {};
  key=key.substr(key.find_last_of('/')+1);
  return key=="caelum_modkit_metadata.json" ? std::string{} : key;
}
static const char* const MERGEABLE[]={"caelum_cards.bin","caelum_card_alias.txt","caelum_card_skin.txt","caelum_card_sound.txt",
                                      "caelum_story_chars.txt"};
bool mergeable_file(const std::string& key){for(const char* m:MERGEABLE)if(key==m)return true;return false;}
namespace {
uint32_t le16(const uint8_t* p){return uint32_t(p[0])|uint32_t(p[1])<<8;}
uint32_t le32(const uint8_t* p){return le16(p)|le16(p+2)<<16;}
constexpr size_t CARD_RECORD=0x128, CARD_TEXT=0x400;
// caelum_cards.bin cut into its records: new cards (8-byte head + record), patches (8-byte head + bytes padded to 4),
// texts (4-byte head + TextCard record), as runtime/card_merge.h reads them.
struct CardFile { std::vector<std::vector<uint8_t>> news, patches, texts; };
CardFile cut_cards(const std::vector<uint8_t>& d) {
  require(d.size()>=20&&std::equal(d.begin(),d.begin()+4,"CCMG")&&le16(&d[4])==1,"caelum_cards.bin is not a version-1 card merge file");
  const uint32_t n=le32(&d[8]),p=le32(&d[12]),t=le32(&d[16]);
  require(n<=0x400&&p<=0x10000&&t<=0x4000,"caelum_cards.bin is damaged");
  CardFile out; size_t at=20;
  auto take=[&](std::vector<std::vector<uint8_t>>& into,size_t size){
    require(size<=d.size()-at,"caelum_cards.bin is damaged");into.emplace_back(d.begin()+at,d.begin()+at+size);at+=size;};
  for(uint32_t i=0;i<n;++i)take(out.news,8+CARD_RECORD);
  for(uint32_t i=0;i<p;++i){
    require(at+8<=d.size(),"caelum_cards.bin is damaged");
    const uint32_t offset=le16(&d[at+2]),size=le16(&d[at+4]);
    require(size&&offset+size<=CARD_RECORD,"caelum_cards.bin is damaged");
    take(out.patches,8+size+((4-size%4)%4));
  }
  for(uint32_t i=0;i<t;++i)take(out.texts,4+CARD_TEXT);
  require(at==d.size(),"caelum_cards.bin is damaged");
  return out;
}
// the first number of each rule line (decimal or 0x hex), comments and blank lines skipped
std::vector<unsigned> rule_cards(const std::vector<uint8_t>& d) {
  std::vector<unsigned> out; std::string line;
  auto flush=[&]{
    size_t i=line.find_first_not_of(" \t\r");
    if(i!=std::string::npos&&line[i]!='#'){
      unsigned long v=0; char* end=nullptr; v=std::strtoul(line.c_str()+i,&end,0);
      if(end!=line.c_str()+i)out.push_back(static_cast<unsigned>(v));
    }
    line.clear();};
  for(uint8_t c:d){if(c=='\n')flush();else line.push_back(static_cast<char>(c));}
  flush(); return out;
}
}
std::vector<unsigned> merge_cards(const std::string& key, const std::vector<uint8_t>& data) {
  if(key!="caelum_cards.bin")return rule_cards(data);
  const auto f=cut_cards(data); std::vector<unsigned> out;
  for(const auto& r:f.news)out.push_back(uint32_t(r[8])<<24|uint32_t(r[9])<<16|uint32_t(r[10])<<8|r[11]);   // record id, big-endian
  for(const auto& r:f.patches)out.push_back(le16(r.data()));
  for(const auto& r:f.texts)out.push_back(le16(r.data()));
  std::sort(out.begin(),out.end());out.erase(std::unique(out.begin(),out.end()),out.end());
  return out;
}
std::vector<uint8_t> merge_files(const std::string& key, const std::vector<std::vector<uint8_t>>& parts) {
  std::vector<uint8_t> out;
  if(key!="caelum_cards.bin") {
    for(const auto& p:parts){out.insert(out.end(),p.begin(),p.end());if(!p.empty()&&p.back()!='\n')out.push_back('\n');}
    return out;
  }
  CardFile all;
  for(const auto& p:parts){auto f=cut_cards(p);for(auto* v:{&f.news,&f.patches,&f.texts}){
    auto& into=v==&f.news?all.news:v==&f.patches?all.patches:all.texts;into.insert(into.end(),v->begin(),v->end());}}
  out={'C','C','M','G',1,0,0,0};
  for(size_t n:{all.news.size(),all.patches.size(),all.texts.size()})
    for(int s=0;s<32;s+=8)out.push_back(static_cast<uint8_t>(n>>s));
  for(const auto* v:{&all.news,&all.patches,&all.texts})for(const auto& r:*v)out.insert(out.end(),r.begin(),r.end());
  return out;
}
std::vector<Conflict> Catalog::conflicts(const Pack& p) const {
  std::vector<Conflict> out;
  if(!p.valid()||p.is_server_pack())return out;
  std::set<std::string> mine;
  for(const auto& e:p.entries){const auto key=file_key(e.path);if(!key.empty()&&key!="mod.txt")mine.insert(key);}
  // the card numbers p's mergeable files add or change (a damaged file counts as every card: it cannot be merged)
  auto cards_of=[](const Pack& pack,size_t i,const std::string& key)->std::vector<unsigned>{
    try{return merge_cards(key,pack.read(i));}catch(const std::exception&){return {~0u};}};
  std::map<std::string,std::vector<unsigned>> my_cards;
  for(size_t i=0;i<p.entries.size();++i){const auto key=file_key(p.entries[i].path);if(mergeable_file(key))my_cards[key]=cards_of(p,i,key);}
  for(const auto& q:packs) {
    if(q.get()==&p||q->file==p.file||!q->valid()||q->is_server_pack()||!q->enabled||!compatible(*q))continue;
    Conflict c{q,{}};
    for(size_t i=0;i<q->entries.size();++i){
      const auto& e=q->entries[i];const auto key=file_key(e.path);
      if(key.empty()||key=="mod.txt"||!mine.count(key))continue;
      if(mergeable_file(key)) {   // merged when served: a conflict only over the same card number
        const auto theirs=cards_of(*q,i,key);const auto& ours=my_cards[key];std::vector<unsigned> both;
        std::set_intersection(ours.begin(),ours.end(),theirs.begin(),theirs.end(),std::back_inserter(both));
        if(both.empty())continue;
        std::string what=e.path+" (card";
        for(size_t k=0;k<both.size()&&k<6;++k)what+=(k?", ":" ")+(both[k]==~0u?std::string("data damaged"):std::to_string(both[k]));
        c.files.push_back(what+(both.size()>6?", ...)":")"));
        continue;
      }
      c.files.push_back(e.path);
    }
    if(!c.files.empty()){std::sort(c.files.begin(),c.files.end());out.push_back(std::move(c));}
  }
  return out;
}
bool Catalog::set_enabled(size_t index,bool value,std::string& error) {
  try {
    auto p=packs.at(index); if(value)require(p->valid()&&compatible(*p),"Modpack is invalid or incompatible with the selected disc");
    if(value)require(!p->is_server_pack(),"Server modpacks work only on the server that provides them");
    if(value) {   // two enabled packs may not replace the same file: the older one has to be disabled first
      const auto found=conflicts(*p);
      if(!found.empty()) {
        std::string text=p->name+" cannot be enabled: it changes files that the enabled modpack "+found[0].pack->name+" already changes (";
        for(size_t i=0;i<found[0].files.size()&&i<5;++i)text+=(i?", ":"")+found[0].files[i];
        text+=found[0].files.size()>5?", ...). ":"). ";
        throw std::runtime_error(text+"Disable that modpack first.");
      }
    }
    auto state=p->file;state+=".enabled";
    if(value){std::ofstream out(state);out<<"enabled\n"; require(bool(out),"Cannot save mod preference");}
    else std::filesystem::remove(state);
    p->enabled=value; return true;
  } catch(const std::exception& e){error=e.what();return false;}
}
bool Catalog::remove(size_t index,std::string& error) {
  try {
    auto p=packs.at(index); require(!p->session,"A modpack in use by the current server session cannot be removed");
    // Disable first: if deleting the ZIP fails, the pack is left off rather than half removed.
    if(!set_enabled(index,false,error))return false;
    std::filesystem::remove(p->file);
    {auto note=p->file;note+=".server";std::error_code ec;std::filesystem::remove(note,ec);}
    scan(); return true;
  } catch(const std::exception& e){error=e.what();return false;}
}
bool Catalog::install(const std::filesystem::path& source,bool enable,std::string& error,std::vector<Conflict>* found) {
  try {
    if(found)found->clear();
    auto p=Pack::open(source); require(p->valid(),p->error.c_str());
    require(lower(source.extension().string())==".zip","Select a ZIP file");
    std::filesystem::create_directories(root); auto target=root/source.filename();
    require(!std::filesystem::exists(target),"A modpack with that filename is already installed");
    // CREATE_NEW prevents overwriting any existing file, even if it appeared during validation.
#ifdef _WIN32
    HANDLE h=CreateFileW(target.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    require(h!=INVALID_HANDLE_VALUE,"Cannot install ZIP (file exists or folder is not writable)");
    DWORD written=0; bool ok=WriteFile(h,p->bytes.data(),static_cast<DWORD>(p->bytes.size()),&written,nullptr)&&written==p->bytes.size();
    CloseHandle(h); if(!ok){std::filesystem::remove(target);throw std::runtime_error("Cannot write installed ZIP");}
#else
    // O_EXCL: the same never-overwrite rule as CREATE_NEW.
    const int fd=::open(target.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0644);
    require(fd>=0,"Cannot install ZIP (file exists or folder is not writable)");
    size_t done=0;
    while(done<p->bytes.size()){const ssize_t n=::write(fd,p->bytes.data()+done,p->bytes.size()-done);if(n<0&&errno==EINTR)continue;if(n<=0)break;done+=size_t(n);}
    const bool ok=done==p->bytes.size()&&::close(fd)==0;
    if(!ok){std::error_code ec;std::filesystem::remove(target,ec);throw std::runtime_error("Cannot write installed ZIP");}
#endif
    scan();
    for(size_t i=0;i<packs.size();++i) {
      if(packs[i]->file!=target)continue;
      // a pack that replaces files an enabled pack already replaces is installed but stays disabled
      auto clash=conflicts(*packs[i]);
      if(!clash.empty()){if(found)*found=std::move(clash);return true;}
      if(enable)return set_enabled(i,true,error);
    }
    return true;
  }catch(const std::exception& e){error=e.what();return false;}
}
} // namespace caelum::mods
