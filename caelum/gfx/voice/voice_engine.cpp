// Caelum voice chat: devices, clean-up and timing around voice_session (pso_ep3_caelum_voice_chat.md).
//
// One thread wakes every 20 ms: reads the microphone (SDL3 recording stream, 48 kHz mono), removes noise and evens the
// level (SpeexDSP preprocessor), decides whether to send (push to talk / open mic with a speaking threshold), hands the
// frame to the session, then mixes the voices the session decoded into an SDL3 playback stream (48 kHz stereo float).
// Devices are open only while voice is active (or the microphone test runs), so the system's "microphone in use"
// indicator only shows when it matters. The C interface at the bottom is what pso_gfx.c / the overlay / host use.
#include <SDL3/SDL.h>
#include <speex/speex_preprocess.h>

#include <atomic>
#include <cmath>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "voice_echo.hpp"
#include "voice_engine.h"
#include "voice_session.hpp"

using namespace caelum::voice;

namespace {
pso_voice_cfg_get_fn g_cfg_get = nullptr; // pso_voice_set_host (pso_launcher.cpp); null = in-memory settings
pso_voice_cfg_set_fn g_cfg_set = nullptr;
pso_voice_int_fn g_key = nullptr, g_button = nullptr;
std::map<std::string, std::string> g_memory;
const char* cfg_get(const char* key) {
  if (g_cfg_get) return g_cfg_get(key);
  auto it = g_memory.find(key);
  return it == g_memory.end() ? nullptr : it->second.c_str();
}
void cfg_set(const char* key, const char* value) {
  if (g_cfg_set) g_cfg_set(key, value);
  else g_memory[key] = value;
}
} // namespace

namespace {

// Linux (PulseAudio / PipeWire): name the program and its streams, so the system's volume mixer lists "Caelum" /
// "Voice chat" and the player can move just the voice streams to another device there. Ignored on Windows. The audio
// system reads the program name when it starts, so this runs before every SDL audio start here.
void name_program() {
  if (!SDL_GetHint(SDL_HINT_APP_NAME)) SDL_SetHint(SDL_HINT_APP_NAME, "Caelum");
}

struct Engine {
  std::mutex lock;
  std::deque<std::pair<unsigned, std::vector<uint8_t>>> outgoing; // for the game server (host drains)
  Session session{[this](unsigned flag, std::vector<uint8_t> payload) {
    std::lock_guard g(lock);
    if (outgoing.size() < 256) outgoing.emplace_back(flag, std::move(payload));
  }};
  Settings settings;
  TalkInput talk;
  std::atomic<bool> key_down{false};
  std::atomic<bool> mic_test{false};
  std::atomic<float> level{0};
  std::atomic<bool> transmitting{false};
  Listener listener;
  std::map<uint32_t, Vec3> slot_positions; // by lobby slot (client id), from the game (voice_host.h)
  std::map<uint32_t, std::string> slot_names;
  bool positions_valid = false;
  // the talking icon next to name tags (pso_voice_talk_alpha), by lobby slot
  std::mutex fade_lock;
  TalkFade talk_fade[12];
  std::chrono::steady_clock::time_point fade_seen[12]{};
  std::thread worker;
  std::atomic<bool> running{false};
  // devices (worker thread only)
  SDL_AudioStream* capture = nullptr;
  SDL_AudioStream* playback = nullptr;
  SpeexPreprocessState* preprocess = nullptr;
  // echo cancellation: what the speakers play (game sound from the exe, the voices played here) leaves the microphone
  EchoCanceller echo;
  std::atomic<bool> want_reference{false}; // the microphone is open with echo cancellation on: collect what is played
  bool echo_running = false;               // the canceller is learning (reset when this turns on or a device changes)
  std::string open_input, open_output;
  int hangover = 0; // open mic: frames to keep sending after the level drops
  bool owns_audio = false;

  void load_settings() {
    std::map<std::string, std::string> ini;
    for (const char* key : {"enabled", "send", "mode", "voice_volume", "mic_volume", "open_mic_threshold", "relay_only",
             "attenuation", "echo_cancel", "input_device", "output_device"}) {
      std::string full = std::string("voice.") + key;
      if (const char* v = cfg_get(full.c_str())) ini[key] = v;
    }
    settings = caelum::voice::load_settings(ini);
    session.set_settings(settings);
  }
  void save_settings() {
    for (const auto& [k, v] : caelum::voice::save_settings(settings))
      cfg_set((std::string("voice.") + k).c_str(), v.c_str());
  }

  static SDL_AudioDeviceID find_device(bool recording, const std::string& name) {
    if (name.empty()) return recording ? SDL_AUDIO_DEVICE_DEFAULT_RECORDING : SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
    int count = 0;
    SDL_AudioDeviceID* ids = recording ? SDL_GetAudioRecordingDevices(&count) : SDL_GetAudioPlaybackDevices(&count);
    SDL_AudioDeviceID found = recording ? SDL_AUDIO_DEVICE_DEFAULT_RECORDING : SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
    for (int i = 0; ids && i < count; i++) {
      const char* n = SDL_GetAudioDeviceName(ids[i]);
      if (n && name == n) found = ids[i];
    }
    SDL_free(ids);
    return found; // a missing device falls back to the system default
  }
  bool ensure_audio() {
    name_program();
    if (SDL_WasInit(SDL_INIT_AUDIO)) return true;
    owns_audio = SDL_InitSubSystem(SDL_INIT_AUDIO);
    return owns_audio;
  }
  void close_capture() {
    if (capture) SDL_DestroyAudioStream(capture);
    capture = nullptr;
    open_input.clear();
  }
  void close_playback() {
    if (playback) SDL_DestroyAudioStream(playback);
    playback = nullptr;
    open_output.clear();
  }
  void open_devices(bool need_mic, bool need_speaker, const Settings& s) {
    if (!need_mic) close_capture();
    if (!need_speaker) close_playback();
    if ((need_mic || need_speaker) && !ensure_audio()) return;
    if (need_mic && (!capture || open_input != s.input_device)) {
      close_capture();
      SDL_AudioSpec spec{SDL_AUDIO_S16, 1, SAMPLE_RATE};
      SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_NAME, "Voice chat microphone");
      capture = SDL_OpenAudioDeviceStream(find_device(true, s.input_device), &spec, nullptr, nullptr);
      SDL_ResetHint(SDL_HINT_AUDIO_DEVICE_STREAM_NAME);
      if (capture) {
        SDL_ResumeAudioStreamDevice(capture);
        open_input = s.input_device;
      }
    }
    if (need_speaker && (!playback || open_output != s.output_device)) {
      close_playback();
      SDL_AudioSpec spec{SDL_AUDIO_F32, 2, SAMPLE_RATE};
      SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_NAME, "Voice chat");
      playback = SDL_OpenAudioDeviceStream(find_device(false, s.output_device), &spec, nullptr, nullptr);
      SDL_ResetHint(SDL_HINT_AUDIO_DEVICE_STREAM_NAME);
      if (playback) {
        SDL_ResumeAudioStreamDevice(playback);
        open_output = s.output_device;
      }
    }
  }

  void tick() {
    Settings s;
    Listener l;
    std::map<uint32_t, Vec3> pos;
    bool pos_ok;
    {
      std::lock_guard g(lock);
      s = settings;
      talk.update(s.mode, key_down.load());
      l = listener;
      pos_ok = positions_valid;
      // the roster says which lobby slot each person is in
      for (const auto& m : session.roster().members) {
        auto it = slot_positions.find(m.client_id);
        if (it != slot_positions.end()) pos[m.guild_card] = it->second;
      }
    }
    bool active = session.active();
    bool testing = mic_test.load();
    bool mic = (active && s.send && s.enabled) || testing;
    const std::string was_input = open_input, was_output = open_output;
    open_devices(mic, active || testing, s);
    // Echo cancellation runs while the microphone is open and the setting is on. It starts learning afresh whenever it
    // turns on or either device changes; the preprocessor also removes what is left of the echo (residual suppression).
    const bool echo_on = capture && s.echo_cancel;
    if (echo_on && (!echo_running || open_input != was_input || open_output != was_output)) echo.reset();
    if (echo_on != echo_running && preprocess)
      speex_preprocess_ctl(preprocess, SPEEX_PREPROCESS_SET_ECHO_STATE, echo_on ? echo.state() : nullptr);
    echo_running = echo_on;
    want_reference.store(echo_on);

    std::vector<float> monitor; // microphone test: hear yourself
    bool sent = false;
    if (capture) {
      int16_t frame[FRAME_SAMPLES];
      while (SDL_GetAudioStreamAvailable(capture) >= int(sizeof frame)) {
        if (SDL_GetAudioStreamData(capture, frame, sizeof frame) != int(sizeof frame)) break;
        if (echo_on) echo.process(frame);
        if (preprocess) speex_preprocess_run(preprocess, frame);
        for (auto& v : frame) {
          float x = v * s.mic_volume;
          v = int16_t(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
        }
        float rms = rms_level(frame, FRAME_SAMPLES);
        level.store(rms);
        bool want;
        {
          std::lock_guard g(lock);
          want = s.mode == Mode::PushToTalk ? talk.key_down : talk.open_mic_on;
        }
        if (want && s.mode == Mode::OpenMic) { // open mic sends only while speaking (+0.4 s hangover)
          if (rms >= s.open_mic_threshold) hangover = 20;
          else if (hangover > 0) hangover--;
          want = hangover > 0;
        }
        session.send_frame(frame, want);
        transmitting.store(want && may_transmit(s, session.roster(), session.self(), TalkInput{true, true}));
        sent = true;
        if (testing)
          for (int i = 0; i < FRAME_SAMPLES; i++) monitor.push_back(frame[i] / 32768.0f);
      }
      if (SDL_GetAudioStreamAvailable(capture) > 48000 * 2) SDL_ClearAudioStream(capture); // fell behind: drop
    } else {
      level.store(0);
      transmitting.store(false);
    }
    if (!sent) {
      static const int16_t silence[FRAME_SAMPLES] = {};
      session.send_frame(silence, false); // closes a talk spurt if the microphone stopped
    }
    if (playback) {
      float mix[2 * FRAME_SAMPLES] = {};
      session.mix(mix, l, pos, pos_ok);
      for (size_t i = 0; i < monitor.size() && i < FRAME_SAMPLES; i++) {
        mix[2 * i] += monitor[i];
        mix[2 * i + 1] += monitor[i];
      }
      // soft limiter: unchanged up to 0.8, then rounded off towards 1.0 (no harsh clipping when voices are loud)
      for (float& v : mix) {
        const float a = v < 0 ? -v : v;
        if (a > 0.8f) v = (v < 0 ? -1.f : 1.f) * (0.8f + 0.2f * std::tanh((a - 0.8f) / 0.2f));
      }
      // keep at most ~100 ms queued: a stalled device must not build up delay
      if (SDL_GetAudioStreamQueued(playback) < int(sizeof(float) * 2 * SAMPLE_RATE / 10) &&
          SDL_PutAudioStreamData(playback, mix, sizeof mix) && echo_on)
        echo.played(EchoCanceller::VOICES, mix, FRAME_SAMPLES, 2);
    }
  }

  void run() {
    preprocess = speex_preprocess_state_init(FRAME_SAMPLES, SAMPLE_RATE);
    if (preprocess) {
      int on = 1, off = 0;
      float level_target = 12000;
      speex_preprocess_ctl(preprocess, SPEEX_PREPROCESS_SET_DENOISE, &on);
      speex_preprocess_ctl(preprocess, SPEEX_PREPROCESS_SET_AGC, &on);
      speex_preprocess_ctl(preprocess, SPEEX_PREPROCESS_SET_AGC_LEVEL, &level_target);
      speex_preprocess_ctl(preprocess, SPEEX_PREPROCESS_SET_DEREVERB, &off);
    }
    auto next = std::chrono::steady_clock::now();
    while (running.load()) {
      next += std::chrono::milliseconds(20);
      tick();
      std::this_thread::sleep_until(next);
      if (std::chrono::steady_clock::now() - next > std::chrono::milliseconds(200)) next = std::chrono::steady_clock::now();
    }
    close_capture();
    close_playback();
    want_reference.store(false);
    echo_running = false;
    if (preprocess) speex_preprocess_state_destroy(preprocess);
    preprocess = nullptr;
    if (owns_audio) SDL_QuitSubSystem(SDL_INIT_AUDIO);
    owns_audio = false;
  }
  void start() {
    if (running.exchange(true)) return;
    load_settings();
    worker = std::thread([this] { run(); });
  }
  void stop() {
    if (!running.exchange(false)) return;
    if (worker.joinable()) worker.join();
  }
  ~Engine() {
    // pso_gfx_shutdown stops the worker first (pso_voice_stop); never join while the DLL is being unloaded.
    running.store(false);
    if (worker.joinable()) worker.detach();
  }
};

Engine& engine() {
  static Engine e;
  return e;
}

void copy_out(const std::string& s, char* out, unsigned cap) {
  if (!out || !cap) return;
  std::snprintf(out, cap, "%s", s.c_str());
}

} // namespace

// ---- C interface (voice_engine.h) ----
extern "C" {

void pso_voice_set_host(pso_voice_cfg_get_fn get, pso_voice_cfg_set_fn set_and_save, pso_voice_int_fn scancode,
                        pso_voice_int_fn gamepad_button) {
  g_cfg_get = get;
  g_cfg_set = set_and_save;
  g_key = scancode;
  g_button = gamepad_button;
}
int pso_voice_key_scancode(void) { return g_key ? g_key() : SDL_SCANCODE_V; }
int pso_voice_key_button(void) { return g_button ? g_button() : -1; }

void pso_voice_start(void) { engine().start(); }
void pso_voice_stop(void) {
  engine().session.set_online(false);
  engine().stop();
}

void pso_voice_server(unsigned flag, const void* data, unsigned size) {
  engine().start();
  engine().session.on_server(flag, static_cast<const uint8_t*>(data), size);
}
void pso_voice_online(int online) { engine().session.set_online(online != 0); }

unsigned pso_voice_take(unsigned* flag, void* out, unsigned cap) {
  auto& e = engine();
  std::lock_guard g(e.lock);
  if (e.outgoing.empty()) return 0;
  auto& [f, payload] = e.outgoing.front();
  if (payload.size() > cap) { // cannot fit: drop it (signals are small; this is a programming error)
    e.outgoing.pop_front();
    return 0;
  }
  *flag = f;
  std::memcpy(out, payload.data(), payload.size());
  unsigned n = static_cast<unsigned>(payload.size());
  e.outgoing.pop_front();
  return n;
}

void pso_voice_set_talk_key(int down) { engine().key_down.store(down != 0); }

// The game's sound mix as it goes to the speakers (exe host_audio.c), for echo cancellation. Cheap when unused: only
// kept while the microphone is open with echo cancellation on.
void pso_voice_played(const short* stereo, unsigned frames) {
  auto& e = engine();
  if (stereo && frames && e.want_reference.load())
    e.echo.played(EchoCanceller::GAME, reinterpret_cast<const int16_t*>(stereo), frames, 2);
}

void pso_voice_set_positions(const float* listener6, const unsigned* slots, const float* xyz, const char* names24,
                             unsigned count, int valid) {
  auto& e = engine();
  std::lock_guard g(e.lock);
  e.positions_valid = valid && listener6;
  if (!e.positions_valid) return;
  e.listener.position = {listener6[0], listener6[1], listener6[2]};
  e.listener.right = {listener6[3], listener6[4], listener6[5]};
  e.slot_positions.clear();
  e.slot_names.clear();
  for (unsigned i = 0; i < count && i < 32; i++) {
    e.slot_positions[slots[i]] = {xyz[3 * i], xyz[3 * i + 1], xyz[3 * i + 2]};
    if (names24) e.slot_names[slots[i]] = caelum::voice::name_to_utf8(names24 + 24 * i, 24); // Latin-1 or Shift-JIS
  }
}

// settings (the overlay panel and the launcher's Audio page)
int pso_voice_get(const char* key) {
  auto& e = engine();
  e.start();
  std::lock_guard g(e.lock);
  const Settings& s = e.settings;
  std::string k = key ? key : "";
  if (k == "enabled") return s.enabled;
  if (k == "send") return s.send;
  if (k == "open_mic") return s.mode == Mode::OpenMic;
  if (k == "relay_only") return s.relay_only;
  if (k == "attenuation") return s.attenuation;
  if (k == "echo_cancel") return s.echo_cancel;
  if (k == "voice_volume") return int(s.voice_volume * 100 + 0.5f);
  if (k == "mic_volume") return int(s.mic_volume * 100 + 0.5f);
  return 0;
}
void pso_voice_set(const char* key, int value) {
  auto& e = engine();
  e.start();
  Settings s;
  {
    std::lock_guard g(e.lock);
    std::string k = key ? key : "";
    Settings& t = e.settings;
    if (k == "enabled") t.enabled = value != 0;
    else if (k == "send") t.send = value != 0;
    else if (k == "open_mic") t.mode = value ? Mode::OpenMic : Mode::PushToTalk;
    else if (k == "relay_only") t.relay_only = value != 0;
    else if (k == "attenuation") t.attenuation = value != 0;
    else if (k == "echo_cancel") t.echo_cancel = value != 0;
    else if (k == "voice_volume") t.voice_volume = value < 0 ? 0 : value > 200 ? 2.0f : value / 100.0f;
    else if (k == "mic_volume") t.mic_volume = value < 0 ? 0 : value > 200 ? 2.0f : value / 100.0f;
    else return;
    if (t.mode == Mode::PushToTalk) e.talk.open_mic_on = false;
    s = t;
  }
  e.session.set_settings(s);
  e.save_settings();
}
void pso_voice_set_device(int input, const char* name) {
  auto& e = engine();
  e.start();
  {
    std::lock_guard g(e.lock);
    (input ? e.settings.input_device : e.settings.output_device) = name ? std::string(name).substr(0, 200) : "";
  }
  e.save_settings();
}
unsigned pso_voice_devices(int input, char* out, unsigned cap) {
  // newline-separated device names (empty when the audio system is unavailable)
  if (!out || !cap) return 0;
  out[0] = 0;
  bool owned = false;
  if (!SDL_WasInit(SDL_INIT_AUDIO)) {
    name_program();
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return 0;
    owned = true;
  }
  int count = 0;
  SDL_AudioDeviceID* ids = input ? SDL_GetAudioRecordingDevices(&count) : SDL_GetAudioPlaybackDevices(&count);
  std::string list;
  for (int i = 0; ids && i < count; i++)
    if (const char* n = SDL_GetAudioDeviceName(ids[i])) list += std::string(n) + "\n";
  SDL_free(ids);
  if (owned) SDL_QuitSubSystem(SDL_INIT_AUDIO);
  copy_out(list, out, cap);
  return count > 0 ? unsigned(count) : 0;
}
void pso_voice_device_name(int input, char* out, unsigned cap) {
  auto& e = engine();
  std::lock_guard g(e.lock);
  copy_out(input ? e.settings.input_device : e.settings.output_device, out, cap);
}

void pso_voice_mic_test(int on) {
  engine().start();
  engine().mic_test.store(on != 0);
}
float pso_voice_mic_level(void) { return engine().level.load(); }
int pso_voice_transmitting(void) { return engine().transmitting.load(); }

// The room: 1 voice active, 0 not in a voice room, -1 the server turned voice off here (quiet lobby)
int pso_voice_room_state(void) {
  Roster r = engine().session.roster();
  if (r.valid && r.quiet) return -1;
  return engine().session.active() ? 1 : 0;
}
int pso_voice_server_supported(void) { return engine().session.server_supported() ? 1 : 0; }
int pso_voice_is_spectator(void) {
  auto& s = engine().session;
  Roster r = s.roster();
  const Member* m = r.find(s.self());
  return m && m->role == 'S';
}
unsigned pso_voice_peers(PsoVoicePeer* out, unsigned cap) {
  auto peers = engine().session.peers();
  unsigned n = 0;
  for (const auto& p : peers) {
    if (n >= cap) break;
    out[n++] = PsoVoicePeer{p.guild_card, p.client_id, p.role == 'S', p.connected, p.speaking, p.muted};
  }
  return n;
}
void pso_voice_mute(unsigned guild_card, int muted) { engine().session.set_muted(guild_card, muted != 0); }
void pso_voice_slot_name(unsigned slot, char* out, unsigned cap) {
  auto& e = engine();
  std::lock_guard g(e.lock);
  auto it = e.slot_names.find(slot);
  copy_out(it == e.slot_names.end() ? std::string() : it->second, out, cap);
}

// The talking icon next to a lobby name tag (port/render/text.c): 0..255 for the player in lobby slot `slot`, fading in
// while they are heard and out after. The local player's own tag shows it while their voice goes out. Muted people and
// spectators show nothing (they are not played). Test aid: PSO_VOICE_TALK_TEST=<hex slot mask> makes those slots talk
// for 2 s, then pause for 2 s, over and over.
int pso_voice_talk_alpha(unsigned slot) {
  if (slot >= 12) return 0;
  auto& e = engine();
  const auto now = std::chrono::steady_clock::now();
  static const unsigned test_mask = [] {
    const char* t = std::getenv("PSO_VOICE_TALK_TEST");
    return t ? static_cast<unsigned>(std::strtoul(t, nullptr, 16)) : 0u;
  }();
  static const auto test_start = now;
  bool on = false;
  if (test_mask) {
    on = ((test_mask >> slot) & 1) &&
         std::chrono::duration_cast<std::chrono::milliseconds>(now - test_start).count() % 4000 < 2000;
  } else if (e.session.active()) {
    const Roster r = e.session.roster();
    const Member* me = r.find(e.session.self());
    if (me && me->client_id == slot) on = e.transmitting.load();
    else
      for (const auto& p : e.session.peers())
        if (p.client_id == slot && p.role == 'P' && p.speaking && !p.muted) { on = true; break; }
  }
  std::lock_guard g(e.fade_lock);
  float dt = 0;
  if (e.fade_seen[slot].time_since_epoch().count() != 0)
    dt = std::chrono::duration<float>(now - e.fade_seen[slot]).count();
  e.fade_seen[slot] = now;
  e.talk_fade[slot].step(on, dt);
  return e.talk_fade[slot].alpha();
}

} // extern "C"
