// Server modpack update, client end to end (2026-11-20, pso_ep3_server_modpacks.md "Updates and duplicates"): the real
// mod API (pso_mods.cpp) installs a server modpack, the server changes the pack, the client downloads the new copy over
// HTTP (the in-game dialog flow, answered by this tool) and unlocks it: exactly one copy may stay, still marked as used
// on the server. Then an old duplicate set left by earlier builds collapses at launch.
//   pso_modpack_update_client_check <mods folder holding only v1> <v2.zip> <v2 url> <v1 key hex> <v2 key hex> <identity seed hex>
// v1 and v2: the same name and author, sealed for the identity. No native dialog may open: run with a watchdog.
#include "../caelum/gfx/mod_download.hpp"
#include "../caelum/gfx/pso_mods.hpp"
#include "../caelum/runtime/pso_mod_api.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <thread>

extern "C" int pso_mod_api_v1(PsoModApi* out, unsigned size);
extern "C" void pso_mod_async(int on);
extern "C" int pso_mod_manifest_poll(void);

namespace fs = std::filesystem;
namespace sp = caelum::serverpack;
static unsigned checks;
static void check(bool ok, const std::string& why) {
  ++checks;std::printf("%s: %s\n", ok ? "PASS" : "FAIL", why.c_str());std::fflush(stdout);
  if (!ok) throw std::runtime_error(why);
}
static std::string server_name = "127.0.0.1";
static size_t zips(const fs::path& root) {
  size_t n = 0;
  for (const auto& f : fs::directory_iterator(root)) n += f.path().extension() == ".zip";
  return n;
}
static std::vector<uint8_t> bytes_of(const fs::path& file) {
  std::ifstream in(file, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}
// One connection: mod list -> (download) -> F2 flag 4 -> the server's F2 flag 5 -> published.
static void connect(PsoModApi& api, const std::string& sha, const std::string& url, const sp::Key& key,
                    const sp::Identity& identity, bool expect_download) {
  api.online(1);
  const std::string manifest = "CMOD1\n" + sha + "\tBeach Lobby\t" + url + "\n";
  int r = api.manifest(manifest.data(), static_cast<unsigned>(manifest.size()));
  check(expect_download ? r == 3 : r == 2, expect_download ? "changed pack: the in-game dialog asks to download" : "pack installed: keys requested at once");
  for (int i = 0; r == 3 && i < 3000; ++i) { std::this_thread::sleep_for(std::chrono::milliseconds(10)); r = pso_mod_manifest_poll(); }
  check(r == 2, "pack ready: keys needed");
  unsigned char request[640];
  const unsigned n = api.key_request(request, sizeof request);
  const auto parsed = sp::parse_key_request(std::string(reinterpret_cast<char*>(request), n));
  check(parsed.packs.size() == 1, "key request names one server modpack");
  const std::string reply = sp::make_key_reply(identity, parsed, {{parsed.packs[0], key}});
  check(api.server_keys(reply.data(), static_cast<unsigned>(reply.size())) == 1, "the server's keys unlock the pack");
}
static std::vector<std::shared_ptr<caelum::mods::Pack>> beach(caelum::mods::Catalog& c) {
  std::vector<std::shared_ptr<caelum::mods::Pack>> out;
  for (auto& p : c.packs) if (p->valid() && p->name == "Beach Lobby") out.push_back(p);
  return out;
}

int main(int argc, char** argv) {
  if (argc != 7) return 2;
  try {
    const fs::path root = argv[1];
    _putenv_s("PSO_MODS", argv[1]);
    caelum::mods::server_name_hook = [] { return server_name; };
    // The in-game dialog, answered OK (Download) at once.
    caelum::mods::dialog_hooks.show = [](const char*, const char*, const char*, const char*) {};
    caelum::mods::dialog_hooks.text = [](const char*) {};
    caelum::mods::dialog_hooks.result = [] { return 1; };
    caelum::mods::dialog_hooks.close = [] {};
    pso_mod_async(1);
    PsoModApi api{};
    check(pso_mod_api_v1(&api, sizeof api) != 0, "mod API");
    const auto identity = sp::Identity::from_seed(sp::unhex<sp::Key>(argv[6], "identity seed"));
    const sp::Key key1 = sp::unhex<sp::Key>(argv[4], "v1 key"), key2 = sp::unhex<sp::Key>(argv[5], "v2 key");
    const fs::path v2_source = argv[2];
    const std::string v2_sha = caelum::mods::digest(bytes_of(v2_source));

    api.init("pal");
    auto& c = caelum::mods::catalog();
    check(beach(c).size() == 1 && beach(c)[0]->is_server_pack(), "v1 installed");
    const auto v1 = beach(c)[0];
    const fs::path v1_file = v1->file;
    check(!v1->server->used, "v1 not used yet");

    // 1. First connection: v1 is used on the server.
    connect(api, caelum::mods::digest(v1->bytes), "http://127.0.0.1:1/never.zip", key1, identity, false);
    check(v1->server->used && v1->server->from_server == "127.0.0.1", "v1 marked as used on 127.0.0.1");
    api.online(2);

    // 2. The server changes the pack (version still 1.0); the server name is unknown this time (DNS-only setup).
    server_name.clear();
    connect(api, v2_sha, argv[3], key2, identity, true);
    check(zips(root) == 1, "exactly one modpack file in the mods folder");
    check(!fs::exists(v1_file) && fs::exists(root / (v2_sha + ".zip")), "the server's new copy replaced the old one");
    check(beach(c).size() == 1, "exactly one Beach Lobby entry");
    const auto v2 = beach(c)[0];
    check(v2->server->unlocked && c.active(*v2), "the new copy is in use");
    check(v2->server->used && v2->server->from_server == "127.0.0.1", "usage note kept across the update");
    unsigned id = 0, size = 0;
    check(api.lookup("payload.txt", &id, &size) != 0, "the new copy's files are served");
    std::string got(size, '\0');
    check(api.read(id, 0, got.data(), size) && got.find("second build") != std::string::npos, "served bytes are v2's");
    api.online(2);

    // 3. Reconnect: same pack, no download, still one.
    connect(api, v2_sha, argv[3], key2, identity, false);
    check(zips(root) == 1 && beach(c).size() == 1, "reconnect: still exactly one entry");
    api.online(0);

    // 4. A duplicate set left by older builds: v1 back beside v2 (older file) -> launch collapses it.
    {
      std::ofstream out(v1_file, std::ios::binary);
      out.write(reinterpret_cast<const char*>(v1->bytes.data()), std::streamsize(v1->bytes.size()));
    }
    fs::last_write_time(v1_file, fs::file_time_type::clock::now() - std::chrono::hours(48));
    check(zips(root) == 2, "duplicate set prepared (two Beach Lobby copies)");
    api.init("pal");
    check(zips(root) == 1 && fs::exists(root / (v2_sha + ".zip")), "launch: the newest copy stays, the duplicate is removed");
    check(beach(c).size() == 1 && beach(c)[0]->server->used, "launch: one entry, still marked as used on a server");

    std::printf("PASS: %u modpack update client checks\n", checks);
    return 0;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "FAIL after %u checks: %s\n", checks, e.what());
    return 1;
  }
}
