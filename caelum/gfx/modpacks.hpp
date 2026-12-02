#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "../shared/mod_protocol.hpp"

#include "../shared/server_pack.hpp"

namespace caelum::mods {
// method: 0 stored, 8 deflate; SEALED|0 / SEALED|8 = a server pack file (crc holds its index number).
struct Entry { std::string path; uint32_t crc, compressed, size, offset; uint16_t method; };
constexpr uint16_t SEALED = 0x100;
// A server modpack (pso_ep3_server_modpacks.md): its files stay sealed until the server's key unlocks it.
struct ServerPackState {
  serverpack::Header header;
  std::vector<Entry> zip_entries;   // the ZIP's own entries (header, index, data/NNNNNN.bin)
  bool unlocked = false;
  serverpack::Key key{};
  std::string from_server;          // the server it was last used on (<file>.server note), for the Mods page
  bool used = false;                // a <file>.server note exists: unlocked on a server at least once
};
struct Pack {
  std::filesystem::path file;
  std::string name, author, website, version, region = "any", error;
  std::vector<Entry> entries;
  // Keep the verified bytes: replacing a ZIP on disk cannot change an active pack.
  std::vector<uint8_t> bytes;
  bool enabled = false, session = false;
  std::shared_ptr<ServerPackState> server;   // set for server modpacks
  bool valid() const { return error.empty(); }
  bool is_server_pack() const { return server != nullptr; }
  std::vector<uint8_t> read(size_t index) const;
  // Server modpacks: unlock decrypts the index into game entries (throws on a wrong key); lock wipes the key and
  // leaves only mod.txt.
  void unlock(const serverpack::Key& key);
  void lock();
  static std::shared_ptr<Pack> open(const std::filesystem::path& file);
};
std::string lower(std::string s);
std::string digest(const std::vector<uint8_t>& bytes);
// Modpack versions from mod.txt: dotted parts compare as numbers when both are numbers ("1.10" > "1.9"), else as text
// (any case). <0, 0, >0 like strcmp.
int compare_versions(const std::string& a, const std::string& b);
// Two modpacks conflict when both replace a file of the same name: the runtime finds pack files by file name
// (pso_mods.cpp lookup: the last path component, any case), so only one of them could win. files: the enabled
// pack's entry paths that the other pack also replaces (mod.txt and folders do not count).
struct Conflict { std::shared_ptr<Pack> pack; std::vector<std::string> files; };
// Card files several enabled modpacks may each carry (2026-11-25): every pack made with the Modkit ships its new cards
// in caelum_cards.bin and its rules in caelum_card_*.txt / caelum_story_chars.txt, so two card packs always shared
// those names. pso_mods.cpp serves them merged (the parts in priority order), and two packs conflict over one only when
// both add or change the same card number (conflicts lists it as "<file> (card N)"). key: the lower-case file name.
bool mergeable_file(const std::string& key);
// The card numbers a mergeable file adds or changes: caelum_cards.bin new cards, patched stock cards and text records
// (runtime/card_merge.h layout); a rule list's first number on each line. Throws on a damaged file.
std::vector<unsigned> merge_cards(const std::string& key, const std::vector<uint8_t>& data);
// One file from several packs' copies (lowest priority first): caelum_cards.bin sections joined under one header, rule
// lists joined line by line. Throws on a damaged part.
std::vector<uint8_t> merge_files(const std::string& key, const std::vector<std::vector<uint8_t>>& parts);
struct Catalog {
  std::filesystem::path root;
  std::string region = "any";
  bool online = false;
  std::vector<std::shared_ptr<Pack>> packs;
  explicit Catalog(std::filesystem::path path);
  void scan();
  bool compatible(const Pack& p) const;
  bool active(const Pack& p) const;
  // The ENABLED offline packs (valid, for this disc's region, not server packs) other than p that replace a file p
  // also replaces. A pack with conflicts cannot be enabled (set_enabled refuses) until those packs are disabled.
  std::vector<Conflict> conflicts(const Pack& p) const;
  bool set_enabled(size_t index, bool value, std::string& error);
  bool remove(size_t index, std::string& error);
  // A pack that conflicts with an enabled pack is still installed, but stays disabled; *found (when given) receives
  // the conflicts so the caller can tell the player which pack and files are in the way.
  bool install(const std::filesystem::path& source, bool enable, std::string& error, std::vector<Conflict>* found = nullptr);

  // Server-provided modpacks (2026-11-20): sealed server modpacks, and server downloads saved under their SHA-256 name
  // (mod_download.cpp). Packs of the same project (same name and author, any case) are older or other versions of one
  // modpack: only one copy stays installed.
  static bool server_provided(const Pack& p);
  static bool same_project(const Pack& a, const Pack& b);
  // The server's copy wins: removes every other server-provided copy of keep's project from the mods folder (not one in
  // use by the session). Its server note and offline enable state carry over to keep. Call only once keep is complete
  // (verified and installed), so a failed update never leaves the player without the pack. Returns the copies removed.
  size_t supersede(const std::shared_ptr<Pack>& keep);
  // Offline clean-up (launch, Mods page): each project's server-provided copies collapse to one, the highest version,
  // then the newest file. Returns the copies removed.
  size_t collapse_duplicates();
  // Remembers that a server modpack was used on a server (<file>.server note; server may be empty when unknown).
  static void mark_used(Pack& p, const std::string& server);
};
} // namespace caelum::mods
