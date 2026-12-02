// Caelum voice chat: platform-independent core (pso_ep3_caelum_voice_chat.md).
//
// No devices, sockets or threads here: server message formats (Teaserv src/CaelumVoice.hh, F2 flags 0x10-0x13), who
// connects to whom, when the microphone may send and whose voice may play (spectators listen only), distance fading,
// the audio packet format and the jitter buffer. voice_engine.cpp drives these with libdatachannel, Opus and SDL3.
// Checked by tools/voice_core_check.cpp on Windows and Linux.
#pragma once

#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace caelum::voice {

// ---- server messages (F2 flags) ----
constexpr unsigned FLAG_CONFIG = 0x10;
constexpr unsigned FLAG_STATE = 0x11;
constexpr unsigned FLAG_ROSTER = 0x12;
constexpr unsigned FLAG_SIGNAL = 0x13;
constexpr size_t MAX_SIGNAL_PAYLOAD = 2048;

struct IceServer {
  std::string url, username, password;
};
struct ServerConfig {
  bool valid = false;
  uint32_t self = 0;          // this player's Guild Card number
  std::vector<IceServer> ice; // STUN/TURN servers
};
ServerConfig parse_config(std::string_view text);

struct Member {
  uint32_t guild_card = 0;
  char role = 'P'; // 'P' player (may speak), 'S' spectator (listens only)
  uint8_t client_id = 0;
};
struct Roster {
  bool valid = false;
  std::string room;
  bool quiet = false;  // the server turned voice off in this room
  bool battle = false; // a battle room: no distance fading
  std::vector<Member> members; // members with voice on (this player included when on)
  const Member* find(uint32_t guild_card) const;
};
Roster parse_roster(std::string_view text);

enum class SignalKind : uint8_t { Offer = 1, Answer = 2, Candidate = 3, Bye = 4 };
struct Signal {
  uint32_t peer = 0;
  SignalKind kind = SignalKind::Offer;
  std::string payload;
};
std::optional<Signal> parse_signal(const uint8_t* data, size_t size);
std::vector<uint8_t> encode_signal(const Signal& signal); // padded to a multiple of 4 (game packet rule)
std::vector<uint8_t> encode_state(bool voice_on, bool may_send);

// ---- settings (caelum.ini [voice]) ----
enum class Mode { PushToTalk, OpenMic };
struct Settings {
  bool enabled = true;  // Voice chat on (hear others). Off = no connections at all.
  bool send = false;    // Send my voice (default off: listen only until the player chooses)
  Mode mode = Mode::PushToTalk;
  float voice_volume = 1.0f; // all voices, 0..2
  float mic_volume = 1.0f;   // 0..2
  float open_mic_threshold = 0.02f; // RMS level that counts as speaking in Open mic mode
  bool relay_only = false;   // connect only through the server's relay (hides your address from other players)
  bool attenuation = true;   // lobby/city: quieter with distance
  bool echo_cancel = true;   // remove the speakers' sound (voices, game) from the microphone; headsets do not need it
  std::string input_device;  // empty = system default
  std::string output_device;
};
Settings load_settings(const std::map<std::string, std::string>& ini);   // keys without the "voice." prefix
std::map<std::string, std::string> save_settings(const Settings& s);

// ---- who talks to whom ----
// Peers to keep a connection with: players connect to everyone in the room; spectators only to players (they hear
// players, nobody hears them). Empty when voice is off, the room is quiet or this player is not in the roster.
std::vector<uint32_t> wanted_peers(const Roster& roster, uint32_t self, const Settings& settings);
inline bool makes_offer(uint32_t self, uint32_t peer) { return self < peer; }

// The input state: push-to-talk holds the key; open mic toggles with a press.
struct TalkInput {
  bool open_mic_on = false; // toggled by presses in Open mic mode
  bool key_down = false;
  void update(Mode mode, bool down);
};
// The talking icon next to a lobby name tag: fades in while someone talks, out after they stop.
struct TalkFade {
  float level = 0; // 0..1
  void step(bool talking, float dt, float fade_in = 0.15f, float fade_out = 0.3f); // dt in seconds
  int alpha() const; // 0..255, eased (smoothstep)
};
// May the microphone go out right now? (also needs voice activity in Open mic mode)
bool may_transmit(const Settings& settings, const Roster& roster, uint32_t self, const TalkInput& input);
// May a peer's voice play? (spectators never; muted people never)
bool may_play(const Settings& settings, const Roster& roster, uint32_t peer, const std::set<uint32_t>& muted);

// ---- distance (lobby and city) ----
struct Vec3 {
  float x = 0, y = 0, z = 0;
};
struct Listener {
  Vec3 position;
  Vec3 right{1, 0, 0}; // the camera's right direction (stereo side)
};
struct Attenuation {
  // Lobbies are about 650-680 game units across (map_lobby_01n / map_cardlobby01n collision, 10 units per metre).
  // User live tests 2026-11-16: 40 / 500 / 1.0 faded too soon; 120 / 900 / 0.5 (with a 1.6x boost into the limiter)
  // sounded equally loud everywhere. Now: full volume within about 10 m, about -8 dB at 24 m, about -16 dB across a
  // whole lobby, fading out by 80 m.
  float near = 100.0f;  // game units: full volume inside this distance (players standing together)
  float far = 800.0f;   // silent beyond this distance (farther than a lobby is wide)
  float rolloff = 1.0f; // inverse-distance rolloff between near and far
  float max_pan = 0.8f; // 0 = mono, 1 = fully to one side (0.8: the far ear still hears 20%)
};
struct StereoGain {
  float left = 1, right = 1;
};
StereoGain spatial_gain(const Listener& listener, const Vec3& speaker, bool battle, bool enabled, const Attenuation& a = {});
float distance_gain(float distance, const Attenuation& a = {});

// ---- audio packets on the data channel ----
// u16 LE sequence, u8 flags (bit 0: last packet of a talk spurt), u8 0, then one Opus frame (20 ms at 48 kHz).
constexpr int SAMPLE_RATE = 48000;
constexpr int FRAME_SAMPLES = 960;
struct AudioPacket {
  uint16_t sequence = 0;
  bool last = false;
  std::vector<uint8_t> opus;
};
std::vector<uint8_t> encode_packet(const AudioPacket& p);
std::optional<AudioPacket> parse_packet(const uint8_t* data, size_t size);

// Reorders packets, waits a little for late ones and reports gaps (decoded as packet-loss concealment).
class JitterBuffer {
public:
  enum class Result { Frame, Lost, Empty };
  explicit JitterBuffer(int target_frames = 3, int max_frames = 25);
  void push(AudioPacket packet);
  Result pop(AudioPacket& out); // call once per 20 ms of output
  int buffered() const { return static_cast<int>(packets.size()); }

private:
  std::map<uint16_t, AudioPacket> packets;
  bool playing = false;
  uint16_t next = 0;
  int target, max;
  int underruns = 0;
};

// Root-mean-square level of 16-bit samples, 0..1.
float rms_level(const int16_t* samples, size_t count);

// A PSO character name (at most max_bytes, stops at the first zero) as UTF-8 for the people list. Language marks switch
// the encoding: tab + 'J' = Shift-JIS (Japanese), tab + 'E' (or any other letter) = ISO-8859-1. Text before any mark is
// ISO-8859-1. Control characters are dropped; a byte pair that is not valid Shift-JIS becomes "?". Uses the system's
// code page 932 converter (Windows) or iconv CP932 (Linux).
std::string name_to_utf8(const char* raw, size_t max_bytes);

} // namespace caelum::voice
