#pragma once
#include "modpacks.hpp"
#include <atomic>
namespace caelum::mods {
std::string drive_confirm_url(const std::string& page);
std::vector<uint8_t> download(const std::string& link,std::atomic<unsigned>& progress,std::atomic<bool>& cancel);
bool download_prompt(const std::vector<Requirement>& required,std::vector<std::shared_ptr<Pack>>& packs,std::string& error);
// The same steps in the in-game dialog (ingame(), pso_mods.hpp), one step per call while the game keeps running:
// begin: 1 ready (nothing to download), 0 refused, 3 the player is being asked; poll: 3 still asking or downloading,
// 1 ready, 0 refused or cancelled; take: the packs once ready.
int download_begin(const std::vector<Requirement>& required);
int download_poll();
std::vector<std::shared_ptr<Pack>> download_take();
// The connection ended while the player was asked: stop a download and take the dialog away.
void download_abandon();
}
