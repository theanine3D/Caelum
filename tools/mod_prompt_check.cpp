// Server modpack prompt (mod_download.cpp download_prompt): a pack the server requires that is already in the mods
// folder - under its SHA-256 name or any other, enabled or not - is used without a dialog, as the catalog's own entry,
// with its offline enable state unchanged. A dialog would block this check: run it with a watchdog (a block = FAIL).
//   pso_mod_prompt_check <mods folder holding a.zip> <sha256 of a.zip>
#include "../caelum/gfx/mod_download.hpp"
#include "../caelum/gfx/pso_mods.hpp"
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>

static unsigned checks;
static void check(bool ok, const char* why) {
  ++checks;std::printf("%s: %s\n", ok ? "PASS" : "FAIL", why);std::fflush(stdout);
  if (!ok) throw std::runtime_error(why);
}

int main(int argc, char** argv) {
  if (argc != 3) return 2;
  try {
    _putenv_s("PSO_MODS", argv[1]);
    auto& c = caelum::mods::catalog();
    c.region = "pal";   // the test pack is region=pal; the game sets the disc's region
    c.scan();
    check(c.packs.size() == 1 && c.packs[0]->valid(), "one valid pack in the folder");
    const std::vector<caelum::mods::Requirement> required{{argv[2], "Test pack", "http://127.0.0.1:1/never.zip"}};
    for (int enabled = 0; enabled < 2; ++enabled) {
      std::string error;
      check(c.set_enabled(0, enabled != 0, error), "set the offline enable state");
      std::vector<std::shared_ptr<caelum::mods::Pack>> packs;
      check(caelum::mods::download_prompt(required, packs, error), "installed pack: accepted without a dialog");
      check(packs.size() == 1 && packs[0] == c.packs[0], "the catalog's own entry is used");
      check(packs[0]->session && packs[0]->enabled == (enabled != 0), "in the session, enable state unchanged");
      packs[0]->session = false;
    }
    std::printf("PASS: %u server prompt checks\n", checks);
    return 0;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "FAIL after %u checks: %s\n", checks, e.what());
    return 1;
  }
}
