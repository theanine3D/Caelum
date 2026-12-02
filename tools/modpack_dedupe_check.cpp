// Server-provided modpack updates (2026-11-20, pso_ep3_server_modpacks.md "Updates and duplicates"): the catalog code
// alone (modpacks.cpp), no network, no dialogs, Windows and Linux.
//   pso_modpack_dedupe_check <empty scratch folder>
// Checks: version compare; which packs count as server-provided; supersede (the server's copy replaces older copies of
// the same name + author, carries the "used on a server" note and offline enable, leaves other projects and manual
// installs alone, never removes a copy in use or before the new copy is on disk); collapse of an existing duplicate
// set (highest version, then newest file); the usage note survives re-opening.
#include "../caelum/gfx/modpacks.hpp"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <zlib.h>

using namespace caelum::mods;
namespace fs = std::filesystem;

static unsigned checks;
static void check(bool ok, const std::string& why) {
  ++checks;std::printf("%s: %s\n", ok ? "PASS" : "FAIL", why.c_str());std::fflush(stdout);
  if (!ok) throw std::runtime_error(why);
}
// A stored (method 0) ZIP: enough for Pack::open.
static std::vector<uint8_t> zip(const std::vector<std::pair<std::string, std::string>>& files) {
  std::vector<uint8_t> out, dir;
  auto u16 = [](std::vector<uint8_t>& b, unsigned v) { b.push_back(uint8_t(v)); b.push_back(uint8_t(v >> 8)); };
  auto u32 = [&](std::vector<uint8_t>& b, uint32_t v) { u16(b, v & 0xFFFF); u16(b, v >> 16); };
  for (const auto& [name, data] : files) {
    const uint32_t crc = crc32(0, reinterpret_cast<const Bytef*>(data.data()), static_cast<uInt>(data.size()));
    const uint32_t local = static_cast<uint32_t>(out.size());
    u32(out, 0x04034b50); u16(out, 20); u16(out, 0); u16(out, 0); u16(out, 0); u16(out, 0);
    u32(out, crc); u32(out, uint32_t(data.size())); u32(out, uint32_t(data.size())); u16(out, unsigned(name.size())); u16(out, 0);
    out.insert(out.end(), name.begin(), name.end()); out.insert(out.end(), data.begin(), data.end());
    u32(dir, 0x02014b50); u16(dir, 20); u16(dir, 20); u16(dir, 0); u16(dir, 0); u16(dir, 0); u16(dir, 0);
    u32(dir, crc); u32(dir, uint32_t(data.size())); u32(dir, uint32_t(data.size())); u16(dir, unsigned(name.size()));
    u16(dir, 0); u16(dir, 0); u16(dir, 0); u16(dir, 0); u32(dir, 0); u32(dir, local);
    dir.insert(dir.end(), name.begin(), name.end());
  }
  const uint32_t at = static_cast<uint32_t>(out.size());
  out.insert(out.end(), dir.begin(), dir.end());
  u32(out, 0x06054b50); u16(out, 0); u16(out, 0); u16(out, unsigned(files.size())); u16(out, unsigned(files.size()));
  u32(out, uint32_t(dir.size())); u32(out, at); u16(out, 0);
  return out;
}
static std::string mod_txt(const std::string& name, const std::string& author, const std::string& version) {
  return "name=" + name + "\nauthor=" + author + "\nversion=" + version + "\nregion=any\n";
}
// Saved like mod_download.cpp save_download: <sha256>.zip. sealed: a server modpack header (never unlocked here).
static fs::path save(const fs::path& root, const std::string& name, const std::string& author, const std::string& version,
                     const std::string& payload, bool sealed, const std::string& file = "") {
  std::vector<std::pair<std::string, std::string>> files{{"mod.txt", mod_txt(name, author, version)}};
  if (sealed) files.push_back({"caelum_server_pack.txt", "CSPK1\nid=" + std::string(32, '1') + "\nservers=" + std::string(64, 'a') + "\n"});
  files.push_back({sealed ? "data/000000.bin" : "lobby/payload.txt", payload});
  const auto bytes = zip(files);
  const fs::path path = root / (file.empty() ? digest(bytes) + ".zip" : file);
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
  return path;
}
static size_t zips(const fs::path& root) {
  size_t n = 0;
  for (const auto& f : fs::directory_iterator(root)) n += f.path().extension() == ".zip";
  return n;
}
static std::shared_ptr<Pack> find(Catalog& c, const fs::path& file) {
  for (auto& p : c.packs) if (p->file == file) return p;
  return nullptr;
}
static void age(const fs::path& file, int minutes) {
  fs::last_write_time(file, fs::file_time_type::clock::now() - std::chrono::minutes(minutes));
}

int main(int argc, char** argv) {
  try {
    if (argc != 2) { std::fprintf(stderr, "usage: pso_modpack_dedupe_check <empty scratch folder>\n"); return 2; }
    const fs::path base = argv[1];
    fs::create_directories(base);
    check(fs::is_empty(base), "scratch folder is empty");

    check(compare_versions("1.0", "1.0") == 0 && compare_versions("1.0", "1") == 0, "1.0 == 1.0 == 1");
    check(compare_versions("1.10", "1.9") > 0 && compare_versions("1.9", "1.10") < 0, "1.10 > 1.9 (numeric parts)");
    check(compare_versions("2.0b", "2.0a") > 0 && compare_versions("V2", "v2") == 0, "text parts compare as text, any case");

    // 1. Server modpack update (the user's bug): v1 installed and used, the server changes the pack (same version 1.0).
    {
      const fs::path root = base / "update_sealed";fs::create_directories(root);
      const auto v1 = save(root, "Beach Lobby", "Theanine3D", "1.0", "first build", true);
      Catalog c(root);c.scan();
      Catalog::mark_used(*find(c, v1), "127.0.0.1");
      check(fs::exists(fs::path(v1) += ".server"), "use on a server writes the note");
      Catalog::mark_used(*find(c, v1), "");
      { std::ifstream in(fs::path(v1) += ".server"); std::string s; std::getline(in, s); check(s == "127.0.0.1", "unknown server name keeps the known one"); }
      // the download of the changed pack is saved under its new SHA-256 name, then published
      const auto v2 = save(root, "Beach Lobby", "theanine3d", "1.0", "second build", true);
      auto p2 = Pack::open(v2);c.packs.push_back(p2);p2->session = true;   // publish(): the session's copy
      check(zips(root) == 2, "before the fix's supersede: two copies (the bug's state)");
      check(c.supersede(p2) == 1, "the server's copy supersedes the old copy");
      check(zips(root) == 1 && fs::exists(v2) && !fs::exists(v1), "exactly one copy left: the server's");
      check(!fs::exists(fs::path(v1) += ".server"), "old note removed with the old copy");
      check(p2->server->used && p2->server->from_server == "127.0.0.1", "usage note carried to the new copy");
      Catalog again(root);again.scan();
      check(again.packs.size() == 1 && again.packs[0]->server->used && again.packs[0]->server->from_server == "127.0.0.1",
            "after relaunch: one entry, still used on 127.0.0.1");
      // reconnect with the same pack: nothing to do
      check(again.supersede(again.packs[0]) == 0 && zips(root) == 1, "same pack again: no change");
    }

    // 2. Ordinary server downloads (hash names): enable state carries over; other projects and manual installs stay.
    {
      const fs::path root = base / "update_plain";fs::create_directories(root);
      const auto v1 = save(root, "Beach Lobby", "Theanine3D", "1.0", "one", false);
      const auto other_author = save(root, "Beach Lobby", "Someone Else", "1.0", "x", false);
      const auto manual = save(root, "Beach Lobby", "Theanine3D", "0.9", "manual", false, "beach_lobby_manual.zip");
      const auto unrelated = save(root, "Forest Lobby", "Theanine3D", "1.0", "y", false);
      Catalog c(root);c.scan();
      std::string error;
      for (size_t i = 0; i < c.packs.size(); ++i) if (c.packs[i]->file == v1) check(c.set_enabled(i, true, error), "enable v1 offline");
      const auto v2 = save(root, "Beach Lobby", "Theanine3D", "1.1", "two", false);
      // a failed download leaves no new file: nothing is removed
      auto missing = Pack::open(v2);missing->file = root / (std::string(64, 'f') + ".zip");
      check(c.supersede(missing) == 0 && fs::exists(v1), "no new copy on disk: the old copy stays");
      auto p2 = Pack::open(v2);c.packs.push_back(p2);
      check(c.supersede(p2) == 1, "one older copy removed");
      check(!fs::exists(v1) && !fs::exists(fs::path(v1) += ".enabled"), "old copy and its sidecar gone");
      check(p2->enabled && fs::exists(fs::path(v2) += ".enabled"), "offline enable carried over");
      check(fs::exists(other_author) && fs::exists(manual) && fs::exists(unrelated), "other author, manual install, other project kept");
    }

    // 3. A copy in use by the session is never removed.
    {
      const fs::path root = base / "in_use";fs::create_directories(root);
      const auto v1 = save(root, "Beach Lobby", "Theanine3D", "1.0", "one", true);
      const auto v2 = save(root, "Beach Lobby", "Theanine3D", "1.0", "two", true);
      Catalog c(root);c.scan();
      find(c, v1)->session = true;
      check(c.supersede(find(c, v2)) == 0 && zips(root) == 2, "in-use copy kept");
    }

    // 4. An existing duplicate set (the user's mods folder): collapse at launch.
    {
      const fs::path root = base / "collapse";fs::create_directories(root);
      const auto a = save(root, "Beach Lobby", "Theanine3D", "1.0", "a", true);
      const auto b = save(root, "Beach Lobby", "Theanine3D", "1.0", "b", true);
      const auto d = save(root, "Beach Lobby", "Theanine3D", "1.0", "d", true);
      age(a, 300);age(b, 30);age(d, 200);   // b is the newest download
      std::ofstream(fs::path(a) += ".server") << "127.0.0.1\n";   // only the oldest copy remembers its server
      const auto x = save(root, "Moon Lobby", "Theanine3D", "1.2", "x", false);
      const auto y = save(root, "Moon Lobby", "Theanine3D", "1.10", "y", false);
      age(x, 1);age(y, 100);   // y is older but has the higher version
      Catalog c(root);c.scan();
      check(c.packs.size() == 5, "five server-provided copies before");
      check(c.collapse_duplicates() == 3, "three duplicates removed");
      check(zips(root) == 2 && fs::exists(b) && fs::exists(y), "newest same-version copy and highest version stay");
      check(find(c, b)->server->used && find(c, b)->server->from_server == "127.0.0.1", "the kept copy inherits the usage note");
      Catalog again(root);again.scan();
      check(again.collapse_duplicates() == 0 && again.packs.size() == 2, "relaunch: nothing more to collapse");
    }

    std::printf("PASS: %u modpack update/dedupe checks\n", checks);
    return 0;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "FAIL after %u checks: %s\n", checks, e.what());
    return 1;
  }
}
