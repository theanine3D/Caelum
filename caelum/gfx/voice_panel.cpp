/* voice_panel.cpp - the Voice Chat settings panel (pso_ep3_caelum_voice_chat.md), shown by the in-game overlay (Voice
 * Chat button, top left) and by the launcher (Options > Audio > Voice Chat Settings...). It builds its RML into a
 * container the host owns and handles the clicks of its "vc-" buttons; the host rebuilds it while it is open (speaking
 * lights, microphone level). Every label is its own text node, so i18n::translate_tree translates it. */
#include "voice_panel.h"

#include <SDL3/SDL_keyboard.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "voice/voice_engine.h"

namespace voice_panel {
namespace {

std::string esc(const std::string& s) {
  std::string out;
  for (char c : s) {
    if (c == '&') out += "&amp;";
    else if (c == '<') out += "&lt;";
    else if (c == '>') out += "&gt;";
    else if (c == '"') out += "&quot;";
    else out += c;
  }
  return out;
}

std::vector<std::string> devices(int input) {
  char buf[4096];
  pso_voice_devices(input, buf, sizeof buf);
  std::vector<std::string> out{""}; // "" = the system default
  std::string all = buf;
  size_t at = 0;
  while (at < all.size()) {
    size_t nl = all.find('\n', at);
    if (nl == std::string::npos) nl = all.size();
    if (nl > at) out.push_back(all.substr(at, nl - at));
    at = nl + 1;
  }
  return out;
}

std::string current_device(int input) {
  char buf[256];
  pso_voice_device_name(input, buf, sizeof buf);
  return buf;
}

std::string row_toggle(const char* id, const char* label, bool on, const char* note) {
  std::string r = "<div class=\"vc-row\"><span class=\"vc-label\">" + std::string(label) +
                  "</span><button class=\"vc-btn\" id=\"" + id + "\">" + (on ? "On" : "Off") + "</button></div>";
  if (note) r += "<div class=\"vc-note\">" + std::string(note) + "</div>";
  return r;
}

std::string row_step(const char* id, const char* label, int percent) {
  return "<div class=\"vc-row\"><span class=\"vc-label\">" + std::string(label) + "</span><button class=\"vc-step\" id=\"" +
         id + "-dec\">-</button><span class=\"vc-value\">" + std::to_string(percent) + "%</span><button class=\"vc-step\" id=\"" +
         id + "-inc\">+</button></div>";
}

bool g_test = false;

} // namespace

std::string rml() {
  const bool enabled = pso_voice_get("enabled"), send = pso_voice_get("send"), open = pso_voice_get("open_mic");
  std::string r;

  // left column: where the player is and the people in the room (always visible next to the settings)
  r += "<div class=\"vc-people\"><div class=\"vc-head\">People in this room</div>";
  const int room = pso_voice_room_state();
  const char* status = room < 0 ? "Voice chat is turned off in this lobby."
                     : room == 0 ? "You are not in a room with voice chat right now."
                     : pso_voice_is_spectator() ? "You are watching this battle: you can hear the players, but they cannot hear you."
                                                : "You are in voice chat.";
  r += "<div class=\"vc-status\">" + std::string(status) + "</div>";
  if (pso_voice_transmitting()) r += "<div class=\"vc-talking\">Your microphone is on.</div>";
  PsoVoicePeer peers[24];
  const unsigned n = pso_voice_peers(peers, 24);
  if (!n) r += "<div class=\"vc-note\">Nobody else here is using voice chat.</div>";
  for (unsigned i = 0; i < n; i++) {
    const PsoVoicePeer& p = peers[i];
    char name[64];
    pso_voice_slot_name(p.client_id, name, sizeof name);
    const char* state = p.spectator ? "Watching (cannot speak)" : p.speaking ? "Talking" : p.connected ? "Connected" : "Connecting...";
    r += "<div class=\"vc-person\"><span class=\"vc-name notr\">" +
         esc(name[0] ? name : "Guild Card " + std::to_string(p.guild_card)) + "</span><span class=\"vc-state" +
         (p.speaking ? " on" : "") + "\">" + state + "</span>";
    if (!p.spectator)
      r += "<button class=\"vc-btn\" id=\"vc-mute-" + std::to_string(p.guild_card) + "\">" + (p.muted ? "Unmute" : "Mute") + "</button>";
    r += "</div>";
  }
  r += "</div>";

  // right column: the settings
  r += "<div class=\"vc-settings\"><div class=\"vc-head\">Settings</div>";
  r += row_toggle("vc-enabled", "Voice chat", enabled, "Turn this off to stop hearing other players and to stop sending your voice.");
  r += row_toggle("vc-send", "Send my voice", send,
                  "Turn this off to only listen. Other players will not hear you; you can still answer with text chat.");
  r += "<div class=\"vc-row\"><span class=\"vc-label\">Microphone mode</span><button class=\"vc-btn wide\" id=\"vc-mode\">" +
       std::string(open ? "Open mic" : "Push to talk") + "</button></div>";
  const char* key = SDL_GetScancodeName(static_cast<SDL_Scancode>(pso_voice_key_scancode()));
  r += "<div class=\"vc-note\">" +
       std::string(open ? "Open mic: press the Voice Chat button once to turn your microphone on, and again to turn it off. "
                          "While it is on, your voice is sent whenever you speak."
                        : "Push to talk: hold the Voice Chat button while you speak. Your voice is sent only while you hold it.") +
       "</div><div class=\"vc-note\"><span>Voice Chat button:</span> <span class=\"notr\">" + esc(key && key[0] ? key : "V") +
       "</span> <span>(change it in Controller Setup)</span></div>";
  r += row_step("vc-vvol", "Voice volume", pso_voice_get("voice_volume"));
  r += row_step("vc-mvol", "Microphone volume", pso_voice_get("mic_volume"));
  for (int input = 1; input >= 0; input--) {
    const std::string name = current_device(input);
    r += "<div class=\"vc-row\"><span class=\"vc-label\">" + std::string(input ? "Microphone" : "Speakers") +
         "</span><button class=\"vc-btn wide\" id=\"" + (input ? "vc-in" : "vc-out") + "\">" +
         (name.empty() ? std::string("System default") : "<span class=\"notr\">" + esc(name) + "</span>") + "</button></div>";
  }
  r += "<div class=\"vc-note\">Click the device to switch to the next one.</div>";
  const int level = static_cast<int>(pso_voice_mic_level() * 400);
  r += "<div class=\"vc-row\"><span class=\"vc-label\">Test microphone</span><button class=\"vc-btn\" id=\"vc-test\">" +
       std::string(g_test ? "Stop" : "Start") + "</button><div class=\"vc-meter\"><div class=\"vc-meter-fill\" style=\"width:" +
       std::to_string(level > 100 ? 100 : level) + "%\"></div></div></div>";
  r += "<div class=\"vc-note\">While the test runs you hear yourself, so you can check your microphone and its volume.</div>";
  r += row_toggle("vc-echo", "Remove echo", pso_voice_get("echo_cancel"),
                  "If you use speakers instead of a headset, your microphone also picks up the other players' voices and "
                  "the game's sound, so they would hear themselves. This removes that sound before your voice is sent. "
                  "With a headset you can turn it off.");
  r += row_toggle("vc-fade", "Quieter with distance", pso_voice_get("attenuation"),
                  "In lobbies, players who are farther away from you sound quieter. In battles everyone sounds the same.");
  r += row_toggle("vc-relay", "Hide my address", pso_voice_get("relay_only"),
                  "Voices normally travel directly between players, so the other players' computers learn your internet address. "
                  "Turn this on to send voice through the server instead (only works if the server offers this).");
  r += "</div>";
  return r;
}

bool click(const std::string& id) {
  if (id.rfind("vc-", 0) != 0) return false;
  auto flip = [](const char* key) { pso_voice_set(key, !pso_voice_get(key)); };
  auto step = [](const char* key, int by) {
    int v = pso_voice_get(key) + by;
    pso_voice_set(key, v < 0 ? 0 : v > 200 ? 200 : v);
  };
  auto next_device = [](int input) {
    auto list = devices(input);
    const std::string now = current_device(input);
    size_t i = 0;
    while (i < list.size() && list[i] != now) i++;
    pso_voice_set_device(input, list[(i + 1) % list.size()].c_str());
  };
  if (id == "vc-enabled") flip("enabled");
  else if (id == "vc-send") flip("send");
  else if (id == "vc-mode") flip("open_mic");
  else if (id == "vc-fade") flip("attenuation");
  else if (id == "vc-echo") flip("echo_cancel");
  else if (id == "vc-relay") flip("relay_only");
  else if (id == "vc-vvol-dec") step("voice_volume", -10);
  else if (id == "vc-vvol-inc") step("voice_volume", 10);
  else if (id == "vc-mvol-dec") step("mic_volume", -10);
  else if (id == "vc-mvol-inc") step("mic_volume", 10);
  else if (id == "vc-in") next_device(1);
  else if (id == "vc-out") next_device(0);
  else if (id == "vc-test") {
    g_test = !g_test;
    pso_voice_mic_test(g_test);
  } else if (id.rfind("vc-mute-", 0) == 0) {
    const unsigned gc = static_cast<unsigned>(std::strtoul(id.c_str() + 8, nullptr, 10));
    PsoVoicePeer peers[24];
    const unsigned n = pso_voice_peers(peers, 24);
    for (unsigned i = 0; i < n; i++)
      if (peers[i].guild_card == gc) pso_voice_mute(gc, !peers[i].muted);
  } else return false;
  return true;
}

void closed() {
  if (g_test) pso_voice_mic_test(0);
  g_test = false;
}

} // namespace voice_panel
