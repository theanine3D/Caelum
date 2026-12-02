#pragma once
#include "modpacks.hpp"
namespace caelum::mods {
Catalog& catalog();
void refresh();
std::string pick_install();
// The text telling the player a pack conflicts with enabled packs (which packs, which of their files), in the
// launcher's language; installed: the pack was just installed and stays disabled.
std::string conflict_message(const std::string& name, const std::vector<Conflict>& found, bool installed);
// One or two lines for the Mods page (its message line has a fixed height), and the native error window with the
// whole text (which packs, which files).
std::string conflict_summary(const std::string& name, const std::vector<Conflict>& found, bool installed);
void show_conflicts(const std::string& name, const std::vector<Conflict>& found, bool installed);
// The server the game connects to (launcher setting), noted beside a server modpack it unlocks; set by the launcher.
extern std::string (*server_name_hook)();
// The launcher's translation of a text (i18n::tr), set by the launcher; null: English.
extern std::string (*translate_hook)(const std::string&);
// The in-game dialog (pso_overlay.cpp registers it): Caelum's own menu box, used with the gamepad, while the game keeps
// running. show: title, text, OK label, Cancel label ("" = no such button); text: new text while it is shown (download
// progress); result: -1 open, 0 Cancel (or B / Esc when there is a Cancel), 1 OK, read once; close: take it away.
struct DialogHooks {
  void (*show)(const char* title, const char* text, const char* ok, const char* cancel) = nullptr;
  void (*text)(const char* text) = nullptr;
  int (*result)() = nullptr;
  void (*close)() = nullptr;
};
extern DialogHooks dialog_hooks;
// The exe waits for in-game answers (pso_mod_async): server modpack questions, progress and errors go to the in-game
// dialog instead of native windows (user 2026-11-17: those need a mouse or keyboard).
void set_ingame(bool on);
bool ingame();
// An error or a notice: the in-game dialog (OK) when ingame(), else the native window. Never waits.
void notify(const std::string& title, const std::string& text);
}
