// Server modpacks, client side end to end without network (pso_ep3_server_modpacks.md): the real mod API of
// pso_gfx.dll's code (pso_mods.cpp) takes a server mod list naming an installed server modpack, asks for its key
// (F2 flag 4 bytes), accepts the server's reply made by the same code Teaserv runs (F2 flag 5), serves the pack's
// files byte-identical to the plain pack, refuses offline use, and locks the pack again offline.
//   pso_server_pack_client_check <mods folder holding only the server pack> <plain.zip> <pack key hex> <identity seed hex>
// The folder's pack must be sealed for that identity. No dialog may open: run with a watchdog (a block = FAIL).
#include "../caelum/gfx/mod_download.hpp"
#include "../caelum/gfx/pso_mods.hpp"
#include "../caelum/runtime/pso_mod_api.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <stdexcept>

extern "C" int pso_mod_api_v1(PsoModApi* out, unsigned size);

static unsigned checks;
static void check(bool ok, const char* why) {
  ++checks;std::printf("%s: %s\n", ok ? "PASS" : "FAIL", why);std::fflush(stdout);
  if (!ok) throw std::runtime_error(why);
}

int main(int argc, char** argv) {
  if (argc != 5) return 2;
  namespace sp = caelum::serverpack;
  try {
    _putenv_s("PSO_MODS", argv[1]);
    PsoModApi api{};
    check(pso_mod_api_v1(&api, sizeof api) && api.key_request && api.server_keys, "mod API has the server modpack calls");
    // An .enabled sidecar must not enable a server pack offline
    for (const auto& f : std::filesystem::directory_iterator(argv[1]))
      if (f.path().extension() == ".zip") { auto s = f.path(); s += ".enabled"; std::ofstream(s) << "enabled\n"; }
    api.init("pal");
    auto& c = caelum::mods::catalog();
    check(c.packs.size() == 1 && c.packs[0]->valid() && c.packs[0]->is_server_pack(), "the folder's pack is a valid server modpack");
    auto pack = c.packs[0];
    check(!pack->enabled && !c.active(*pack), "a server modpack is never enabled offline (sidecar ignored)");
    std::string error;
    check(!c.set_enabled(0, true, error) && error.find("only on the server") != std::string::npos, "Enable is refused");
    unsigned id = 0, size = 0;
    check(!api.lookup("caelum_lobbies.txt", &id, &size), "offline: no file of the server modpack is served");
    check(pack->entries.size() == 1, "locked: only mod.txt is visible");

    api.online(1);
    const std::string sha = caelum::mods::digest(pack->bytes);
    const std::string manifest = "CMOD1\n" + sha + "\tServer pack\thttp://127.0.0.1:1/never.zip\n";
    const bool late=std::getenv("PSO_TEST_PACK_LATE")!=nullptr;
    if(late) {
      // Reproduce an archive added to the on-disk download cache after the startup catalog scan.
      auto target=c.root/(sha+".zip");
      if(pack->file!=target)std::filesystem::rename(pack->file,target);
      c.packs.clear();
    }
    check(api.manifest(manifest.data(), static_cast<unsigned>(manifest.size())) == 2, "manifest: keys needed (no dialog, pack installed)");
    unsigned char request[640];
    const unsigned n = api.key_request(request, sizeof request);
    check(n > 0, "F2 flag 4 request made");
    const auto parsed = sp::parse_key_request(std::string(reinterpret_cast<char*>(request), n));
    check(parsed.packs.size() == 1 && parsed.packs[0] == pack->server->header.id, "request names the server modpack");
    check(!api.lookup("caelum_lobbies.txt", &id, &size), "still locked while the keys are on their way");

    const auto identity = sp::Identity::from_seed(sp::unhex<sp::Key>(argv[4], "identity seed"));
    const sp::Key key = sp::unhex<sp::Key>(argv[3], "pack key");
    const std::string reply = sp::make_key_reply(identity, parsed, {{pack->server->header.id, key}}) + std::string(2, '\0');
    check(api.server_keys(reply.data(), static_cast<unsigned>(reply.size())) == 1, "F2 flag 5 reply unlocks the pack");
    if(late){check(c.packs.size()==1,"downloaded pack retained for rejoin");pack=c.packs[0];}
    check(pack->server->unlocked && c.active(*pack), "unlocked and active in the session");

    auto plain = caelum::mods::Pack::open(argv[2]);
    check(plain->valid(), "plain pack opens");
    size_t compared = 0;
    for (size_t i = 0; i < plain->entries.size(); i++) {
      const auto& e = plain->entries[i];
      if (caelum::mods::lower(e.path) == "mod.txt" || caelum::mods::lower(e.path).starts_with("texturepack/")) continue;
      const std::string base = e.path.substr(e.path.find_last_of('/') + 1);
      if (!api.lookup(base.c_str(), &id, &size)) throw std::runtime_error("not served: " + e.path);
      std::vector<uint8_t> got(size);
      if (size != e.size || !api.read(id, 0, got.data(), size) || got != plain->read(i)) throw std::runtime_error("differs: " + e.path);
      compared++;
    }
    std::printf("  %zu files served byte-identical\n", compared);
    check(compared > 0, "server modpack files served byte-identical to the plain pack");

    const unsigned old_id=id, old_size=size;
    api.online(2);   // title screen: discard the session, keep offline gameplay files excluded
    check(c.online, "title keeps a clean online data context");
    check(!pack->server->unlocked && !pack->session, "title revokes the grant and wipes the key");
    std::vector<uint8_t> old_bytes(old_size);
    check(!api.read(old_id,0,old_bytes.data(),old_size), "old sealed file handle is blocked at title");
    check(!api.lookup("caelum_lobbies.txt", &id, &size), "title serves no sealed session file");
    caelum::mods::refresh();
    check(c.packs.size()==1 && c.packs[0]==pack, "opening Mods preserves the file identity");
    check(api.manifest(manifest.data(), static_cast<unsigned>(manifest.size())) == 2, "rejoin requests a fresh key");
    const unsigned again=api.key_request(request,sizeof request);
    const auto next=sp::parse_key_request(std::string(reinterpret_cast<char*>(request),again));
    const std::string next_reply=sp::make_key_reply(identity,next,{{pack->server->header.id,key}});
    check(api.server_keys(next_reply.data(),static_cast<unsigned>(next_reply.size()))==1, "rejoin authorizes the pack again");
    check(api.read(old_id,0,old_bytes.data(),old_size), "rejoin preserves the original file handle");
    unsigned repeat_id=0,repeat_size=0;
    // The old handle names the last file compared above; it must not become a different file on rejoin.
    for(size_t i=0;i<plain->entries.size();++i) {
      const auto& e=plain->entries[i];
      if(caelum::mods::lower(e.path)=="mod.txt" || caelum::mods::lower(e.path).starts_with("texturepack/"))continue;
      const std::string base=e.path.substr(e.path.find_last_of('/')+1);
      check(api.lookup(base.c_str(),&repeat_id,&repeat_size), "rejoined file lookup succeeds");
      if(repeat_id==old_id)check(old_bytes==plain->read(i), "old handle still reads the same bytes");
    }
    api.online(0);
    check(!pack->server->unlocked && pack->entries.size() == 1, "offline again: the key is wiped, the pack locked");
    check(!api.lookup("caelum_lobbies.txt", &id, &size), "offline again: nothing served");
    std::printf("PASS: %u server modpack client checks\n", checks);
    return 0;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "FAIL after %u checks: %s\n", checks, e.what());
    return 1;
  }
}
