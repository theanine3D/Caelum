// caelum_pack_tool - server modpacks (pso_ep3_server_modpacks.md).
//   caelum_pack_tool identity-new <file>      new server identity (seed file for Teaserv's system/caelum-server-identity.key)
//   caelum_pack_tool identity-show <file>     print an identity's public key (give it to modpack creators)
//   caelum_pack_tool seal <plain.zip> <out.zip> --server <public key>[,<public key>...]
//       turn a valid modpack into a server modpack for those servers; prints the line for Teaserv's
//       system/caelum-server-keys.txt and the SHA-256 for its caelum-modpacks.txt
//   caelum_pack_tool check <server.zip> <pack key>   unlock with the key and read every file
// Windows and Linux; uses the game's own ZIP reader (gfx/modpacks.cpp) and zlib.
#include "../caelum/gfx/modpacks.hpp"
#include <zlib.h>
#include <fstream>
#include <iostream>

using namespace caelum;
namespace sp = caelum::serverpack;

static std::string read_text(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary);
  if (!in) throw std::runtime_error("Cannot read " + file.string());
  std::string text((std::istreambuf_iterator<char>(in)), {});
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) text.pop_back();
  return text;
}
static sp::Identity load_identity(const std::filesystem::path& file) {
  return sp::Identity::from_seed(sp::unhex<sp::Key>(read_text(file), "identity file (64 hex digits)"));
}
static std::string deflate_raw(const std::vector<uint8_t>& data) {
  z_stream z{};
  if (deflateInit2(&z, 9, Z_DEFLATED, -MAX_WBITS, 9, Z_DEFAULT_STRATEGY) != Z_OK) throw std::runtime_error("deflate init failed");
  std::string out(deflateBound(&z, static_cast<uLong>(data.size())), '\0');
  z.next_in = const_cast<Bytef*>(data.data());
  z.avail_in = static_cast<uInt>(data.size());
  z.next_out = reinterpret_cast<Bytef*>(out.data());
  z.avail_out = static_cast<uInt>(out.size());
  const int result = deflate(&z, Z_FINISH);
  out.resize(z.total_out);
  deflateEnd(&z);
  if (result != Z_STREAM_END) throw std::runtime_error("deflate failed");
  return out;
}
// A ZIP of stored entries (the payloads are compressed and encrypted already).
static std::string write_zip(const std::vector<std::pair<std::string, std::string>>& files) {
  std::string zip, dir;
  auto u16 = [](std::string& s, uint32_t v) { s.push_back(char(v)); s.push_back(char(v >> 8)); };
  auto u32 = [&](std::string& s, uint32_t v) { u16(s, v); u16(s, v >> 16); };
  for (const auto& [name, data] : files) {
    if (zip.size() + data.size() > 0xF0000000u) throw std::runtime_error("Server modpack too large");
    const uint32_t crc = crc32(0, reinterpret_cast<const Bytef*>(data.data()), static_cast<uInt>(data.size()));
    const uint32_t local = static_cast<uint32_t>(zip.size());
    u32(zip, 0x04034B50); u16(zip, 20); u16(zip, 0); u16(zip, 0); u16(zip, 0); u16(zip, 0x21);
    u32(zip, crc); u32(zip, data.size()); u32(zip, data.size()); u16(zip, name.size()); u16(zip, 0);
    zip += name; zip += data;
    u32(dir, 0x02014B50); u16(dir, 20); u16(dir, 20); u16(dir, 0); u16(dir, 0); u16(dir, 0); u16(dir, 0x21);
    u32(dir, crc); u32(dir, data.size()); u32(dir, data.size()); u16(dir, name.size());
    u16(dir, 0); u16(dir, 0); u16(dir, 0); u16(dir, 0); u32(dir, 0); u32(dir, local);
    dir += name;
  }
  const uint32_t dir_offset = static_cast<uint32_t>(zip.size());
  zip += dir;
  u32(zip, 0x06054B50); u16(zip, 0); u16(zip, 0); u16(zip, files.size()); u16(zip, files.size());
  u32(zip, dir.size()); u32(zip, dir_offset); u16(zip, 0);
  return zip;
}

static int seal_pack(const std::filesystem::path& in, const std::filesystem::path& out, const std::string& servers) {
  auto plain = mods::Pack::open(in);
  if (!plain->valid()) throw std::runtime_error(plain->error);
  if (plain->is_server_pack()) throw std::runtime_error("This is already a server modpack");
  if (std::filesystem::exists(out)) throw std::runtime_error(out.string() + " exists; choose a new file name");
  sp::Header header;
  header.id = sp::random_array<sp::PackId>();
  std::string list = servers;
  for (size_t start = 0; start <= list.size();) {
    const size_t end = std::min(list.find(',', start), list.size());
    if (end > start) header.servers.push_back(sp::unhex<sp::Key>(list.substr(start, end - start), "server public key"));
    start = end + 1;
  }
  if (header.servers.empty()) throw std::runtime_error("Give at least one --server public key");
  sp::Key key = sp::random_array<sp::Key>();
  std::vector<std::pair<std::string, std::string>> files;
  std::vector<sp::IndexEntry> index;
  for (size_t i = 0; i < plain->entries.size(); i++) {
    const auto bytes = plain->read(i);
    const std::string& path = plain->entries[i].path;
    if (mods::lower(path) == "mod.txt") { files.emplace_back("mod.txt", std::string(bytes.begin(), bytes.end())); continue; }
    sp::IndexEntry e;
    e.number = static_cast<uint32_t>(index.size());
    e.size = static_cast<uint32_t>(bytes.size());
    e.path = path;
    std::string payload = deflate_raw(bytes);
    if (payload.size() < bytes.size()) e.method = 8;
    else payload.assign(bytes.begin(), bytes.end());
    files.emplace_back(sp::entry_name(e.number), sp::seal(key, header.id, std::to_string(e.number), payload));
    index.push_back(std::move(e));
  }
  files.emplace(files.begin(), sp::HEADER_FILE, sp::write_header(header));
  files.emplace_back(sp::INDEX_FILE, sp::seal(key, header.id, "index", sp::write_index(index)));
  const std::string zip = write_zip(files);
  { std::ofstream f(out, std::ios::binary); f.write(zip.data(), zip.size()); if (!f) throw std::runtime_error("Cannot write " + out.string()); }
  // Prove the result opens with the game's reader and the key before handing out the key.
  auto check = mods::Pack::open(out);
  if (!check->valid() || !check->is_server_pack()) throw std::runtime_error("Written pack does not open: " + check->error);
  check->unlock(key);
  if (check->entries.size() != plain->entries.size()) throw std::runtime_error("Written pack lost files");
  for (size_t i = 0; i < check->entries.size(); i++) {
    bool same = false;
    for (size_t j = 0; j < plain->entries.size(); j++)
      if (plain->entries[j].path == check->entries[i].path) same = plain->read(j) == check->read(i);
    if (!same) throw std::runtime_error("Written pack differs from the original: " + check->entries[i].path);
  }
  std::cout << "Server modpack: " << out.string() << " (" << index.size() << " files)\n";
  std::cout << "SHA-256 (for caelum-modpacks.txt): " << mods::digest(check->bytes) << "\n";
  std::cout << "Line for Teaserv system/caelum-server-keys.txt (keep it secret; without it the pack is lost):\n";
  std::cout << sp::hex(header.id) << " " << sp::hex(key) << " " << plain->name << "\n";
  crypto_wipe(key.data(), key.size());
  return 0;
}

int main(int argc, char** argv) {
  try {
    const std::vector<std::string> a(argv + 1, argv + argc);
    if (a.size() == 2 && a[0] == "identity-new") {
      if (std::filesystem::exists(a[1])) throw std::runtime_error(a[1] + " exists; an identity is never overwritten");
      sp::Key seed = sp::random_array<sp::Key>();
      { std::ofstream f(a[1], std::ios::binary); f << sp::hex(seed) << "\n"; if (!f) throw std::runtime_error("Cannot write " + a[1]); }
      std::cout << "Server identity written to " << a[1] << " (back it up; keep it secret)\npublic key: "
                << sp::hex(sp::Identity::from_seed(seed).public_key) << "\n";
      crypto_wipe(seed.data(), seed.size());
      return 0;
    }
    if (a.size() == 2 && a[0] == "identity-show") {
      std::cout << sp::hex(load_identity(a[1]).public_key) << "\n";
      return 0;
    }
    if (a.size() == 5 && a[0] == "seal" && a[3] == "--server") return seal_pack(a[1], a[2], a[4]);
    if (a.size() == 3 && a[0] == "check") {
      auto p = mods::Pack::open(a[1]);
      if (!p->valid()) throw std::runtime_error(p->error);
      if (!p->is_server_pack()) throw std::runtime_error("Not a server modpack");
      p->unlock(sp::unhex<sp::Key>(a[2], "pack key"));
      uint64_t total = 0;
      for (size_t i = 0; i < p->entries.size(); i++) total += p->read(i).size();
      std::cout << p->name << ": " << p->entries.size() << " files, " << total << " bytes, all read\n";
      return 0;
    }
    std::cerr << "usage: caelum_pack_tool identity-new <file> | identity-show <file> | seal <plain.zip> <out.zip> --server <key>[,<key>...] | check <server.zip> <key>\n";
    return 2;
  } catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 1;
  }
}
