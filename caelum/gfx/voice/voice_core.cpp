#include "voice_core.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#undef near // windows.h defines near/far as empty macros (Attenuation has members of those names)
#undef far
#else
#include <iconv.h>
#endif

namespace caelum::voice {

namespace {
std::vector<std::string_view> lines(std::string_view text) {
  std::vector<std::string_view> out;
  text = text.substr(0, text.find('\0')); // game packets arrive padded with zeros to 4 bytes
  while (!text.empty()) {
    size_t n = text.find('\n');
    std::string_view line = text.substr(0, n);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    out.push_back(line);
    if (n == std::string_view::npos) break;
    text.remove_prefix(n + 1);
  }
  return out;
}
bool to_u32(std::string_view s, uint32_t& out) {
  if (s.empty() || s.size() > 10) return false;
  uint64_t v = 0;
  for (char c : s) {
    if (c < '0' || c > '9') return false;
    v = v * 10 + (c - '0');
  }
  if (v > 0xFFFFFFFFull) return false;
  out = static_cast<uint32_t>(v);
  return true;
}
std::vector<std::string_view> words(std::string_view s) {
  std::vector<std::string_view> out;
  size_t i = 0;
  while (i < s.size()) {
    while (i < s.size() && s[i] == ' ') i++;
    size_t j = i;
    while (j < s.size() && s[j] != ' ') j++;
    if (j > i) out.push_back(s.substr(i, j - i));
    i = j;
  }
  return out;
}
} // namespace

ServerConfig parse_config(std::string_view text) {
  ServerConfig c;
  bool version = false;
  for (auto line : lines(text)) {
    size_t eq = line.find('=');
    if (eq == std::string_view::npos) continue;
    auto key = line.substr(0, eq), value = line.substr(eq + 1);
    if (key == "v") version = value == "1";
    else if (key == "self") {
      if (!to_u32(value, c.self)) return {};
    } else if (key == "ice") {
      auto w = words(value);
      if (w.size() != 1 && w.size() != 3) return {};
      if (w[0].rfind("stun:", 0) != 0 && w[0].rfind("turn:", 0) != 0) return {};
      c.ice.push_back({std::string(w[0]), w.size() == 3 ? std::string(w[1]) : "", w.size() == 3 ? std::string(w[2]) : ""});
    }
  }
  c.valid = version && c.self != 0 && c.ice.size() <= 8;
  return c.valid ? c : ServerConfig{};
}

const Member* Roster::find(uint32_t guild_card) const {
  for (const auto& m : members)
    if (m.guild_card == guild_card) return &m;
  return nullptr;
}

Roster parse_roster(std::string_view text) {
  Roster r;
  bool version = false;
  for (auto line : lines(text)) {
    size_t eq = line.find('=');
    if (eq == std::string_view::npos) continue;
    auto key = line.substr(0, eq), value = line.substr(eq + 1);
    if (key == "v") version = value == "1";
    else if (key == "room") r.room = std::string(value.substr(0, 32));
    else if (key == "quiet") r.quiet = value == "1";
    else if (key == "battle") r.battle = value == "1";
    else if (key == "peer") {
      auto w = words(value);
      uint32_t gc = 0, id = 0;
      if (w.size() != 3 || !to_u32(w[0], gc) || w[1].size() != 1 || (w[1][0] != 'P' && w[1][0] != 'S') || !to_u32(w[2], id) ||
          id > 255)
        return {};
      if (r.members.size() >= 24 || r.find(gc)) return {};
      r.members.push_back({gc, w[1][0], static_cast<uint8_t>(id)});
    }
  }
  r.valid = version && !r.room.empty();
  return r.valid ? r : Roster{};
}

std::optional<Signal> parse_signal(const uint8_t* data, size_t size) {
  if (size < 8) return std::nullopt;
  Signal s;
  s.peer = data[0] | (data[1] << 8) | (data[2] << 16) | (uint32_t(data[3]) << 24);
  if (data[4] < 1 || data[4] > 4) return std::nullopt;
  s.kind = static_cast<SignalKind>(data[4]);
  // The game's packets are padded to 4 bytes: the payload is text, so trailing zeros are padding.
  size_t end = size;
  while (end > 8 && data[end - 1] == 0) end--;
  if (end - 8 > MAX_SIGNAL_PAYLOAD) return std::nullopt;
  s.payload.assign(reinterpret_cast<const char*>(data + 8), end - 8);
  return s;
}

std::vector<uint8_t> encode_signal(const Signal& s) {
  std::vector<uint8_t> out(8);
  out[0] = s.peer & 0xFF;
  out[1] = (s.peer >> 8) & 0xFF;
  out[2] = (s.peer >> 16) & 0xFF;
  out[3] = s.peer >> 24;
  out[4] = static_cast<uint8_t>(s.kind);
  out.insert(out.end(), s.payload.begin(), s.payload.begin() + std::min(s.payload.size(), MAX_SIGNAL_PAYLOAD));
  while (out.size() % 4) out.push_back(0);
  return out;
}

std::vector<uint8_t> encode_state(bool voice_on, bool may_send) {
  return {static_cast<uint8_t>((voice_on ? 1 : 0) | (may_send ? 2 : 0))};
}

// ---- settings ----
namespace {
float clampf(float v, float lo, float hi) { return std::isfinite(v) ? std::min(hi, std::max(lo, v)) : lo; }
bool truthy(const std::string& v) { return v == "1" || v == "true" || v == "on"; }
} // namespace

Settings load_settings(const std::map<std::string, std::string>& ini) {
  Settings s;
  auto get = [&](const char* key) -> const std::string* {
    auto it = ini.find(key);
    return it == ini.end() ? nullptr : &it->second;
  };
  if (auto v = get("enabled")) s.enabled = truthy(*v);
  if (auto v = get("send")) s.send = truthy(*v);
  if (auto v = get("mode")) s.mode = *v == "open" ? Mode::OpenMic : Mode::PushToTalk;
  if (auto v = get("voice_volume")) s.voice_volume = clampf(std::strtof(v->c_str(), nullptr), 0, 2);
  if (auto v = get("mic_volume")) s.mic_volume = clampf(std::strtof(v->c_str(), nullptr), 0, 2);
  if (auto v = get("open_mic_threshold")) s.open_mic_threshold = clampf(std::strtof(v->c_str(), nullptr), 0.001f, 0.5f);
  if (auto v = get("relay_only")) s.relay_only = truthy(*v);
  if (auto v = get("attenuation")) s.attenuation = truthy(*v);
  if (auto v = get("echo_cancel")) s.echo_cancel = truthy(*v);
  if (auto v = get("input_device")) s.input_device = v->substr(0, 200);
  if (auto v = get("output_device")) s.output_device = v->substr(0, 200);
  return s;
}

std::map<std::string, std::string> save_settings(const Settings& s) {
  auto f = [](float v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.3f", v);
    return std::string(b);
  };
  return {{"enabled", s.enabled ? "1" : "0"},
      {"send", s.send ? "1" : "0"},
      {"mode", s.mode == Mode::OpenMic ? "open" : "ptt"},
      {"voice_volume", f(s.voice_volume)},
      {"mic_volume", f(s.mic_volume)},
      {"open_mic_threshold", f(s.open_mic_threshold)},
      {"relay_only", s.relay_only ? "1" : "0"},
      {"attenuation", s.attenuation ? "1" : "0"},
      {"echo_cancel", s.echo_cancel ? "1" : "0"},
      {"input_device", s.input_device},
      {"output_device", s.output_device}};
}

// ---- who talks to whom ----
std::vector<uint32_t> wanted_peers(const Roster& roster, uint32_t self, const Settings& settings) {
  std::vector<uint32_t> out;
  if (!roster.valid || roster.quiet || !settings.enabled) return out;
  const Member* me = roster.find(self);
  if (!me) return out;
  for (const auto& m : roster.members) {
    if (m.guild_card == self) continue;
    if (me->role == 'S' && m.role == 'S') continue; // spectators neither speak nor need each other
    out.push_back(m.guild_card);
  }
  return out;
}

void TalkInput::update(Mode mode, bool down) {
  if (mode == Mode::OpenMic && down && !key_down) open_mic_on = !open_mic_on;
  key_down = down;
}

bool may_transmit(const Settings& settings, const Roster& roster, uint32_t self, const TalkInput& input) {
  if (!settings.enabled || !settings.send || !roster.valid || roster.quiet) return false;
  const Member* me = roster.find(self);
  if (!me || me->role != 'P') return false; // spectators listen only
  return settings.mode == Mode::PushToTalk ? input.key_down : input.open_mic_on;
}

bool may_play(const Settings& settings, const Roster& roster, uint32_t peer, const std::set<uint32_t>& muted) {
  if (!settings.enabled || !roster.valid || roster.quiet || muted.count(peer)) return false;
  const Member* m = roster.find(peer);
  return m && m->role == 'P';
}

// ---- distance ----
float distance_gain(float d, const Attenuation& a) {
  if (!(d >= 0)) return 0;
  if (d <= a.near) return 1;
  if (d >= a.far) return 0;
  float g = a.near / (a.near + a.rolloff * (d - a.near));
  // fade the last fifth to zero so a voice never cuts off at `far`
  float fade_start = a.far - (a.far - a.near) * 0.2f;
  if (d > fade_start) g *= (a.far - d) / (a.far - fade_start);
  return g;
}

StereoGain spatial_gain(const Listener& l, const Vec3& s, bool battle, bool enabled, const Attenuation& a) {
  if (battle || !enabled) return {1, 1};
  float dx = s.x - l.position.x, dy = s.y - l.position.y, dz = s.z - l.position.z;
  float d = std::sqrt(dx * dx + dy * dy + dz * dz);
  float g = distance_gain(d, a);
  float pan = 0; // -1 left .. +1 right
  float rl = std::sqrt(l.right.x * l.right.x + l.right.y * l.right.y + l.right.z * l.right.z);
  if (d > 1e-3f && rl > 1e-6f) pan = (dx * l.right.x + dy * l.right.y + dz * l.right.z) / (d * rl);
  pan = std::max(-1.0f, std::min(1.0f, pan)) * a.max_pan;
  // balance: the near ear keeps the full level, the far ear is turned down. Never above 1.0, so loud voices do not
  // run into the output limiter, which would flatten the left/right (and near/far) difference.
  // (The view matrix's first row is screen-right: the game's 3D projection is a plain MTXPerspective, 0x80384BB4.)
  return {g * (pan > 0 ? 1 - pan : 1), g * (pan < 0 ? 1 + pan : 1)};
}

// ---- audio packets ----
std::vector<uint8_t> encode_packet(const AudioPacket& p) {
  std::vector<uint8_t> out{static_cast<uint8_t>(p.sequence & 0xFF), static_cast<uint8_t>(p.sequence >> 8),
      static_cast<uint8_t>(p.last ? 1 : 0), 0};
  out.insert(out.end(), p.opus.begin(), p.opus.end());
  return out;
}

std::optional<AudioPacket> parse_packet(const uint8_t* data, size_t size) {
  if (size < 4 || size > 4 + 1275 || data[3] != 0 || (data[2] & ~1)) return std::nullopt; // 1275: largest Opus frame
  AudioPacket p;
  p.sequence = data[0] | (data[1] << 8);
  p.last = data[2] & 1;
  p.opus.assign(data + 4, data + size);
  return p;
}

JitterBuffer::JitterBuffer(int target_frames, int max_frames) : target(target_frames), max(max_frames) {}

void JitterBuffer::push(AudioPacket packet) {
  if (playing) {
    int16_t behind = static_cast<int16_t>(packet.sequence - next);
    if (behind < 0) return; // too late: already played or concealed
  }
  packets[packet.sequence] = std::move(packet);
  while (static_cast<int>(packets.size()) > max) { // far behind: drop the oldest and skip ahead
    packets.erase(packets.begin());
    if (playing) next = packets.begin()->first;
  }
}

JitterBuffer::Result JitterBuffer::pop(AudioPacket& out) {
  if (!playing) {
    if (static_cast<int>(packets.size()) < target) return Result::Empty;
    // start from the oldest in wrap-around order
    uint16_t first = packets.begin()->first;
    for (const auto& [seq, p] : packets)
      if (static_cast<int16_t>(seq - first) < 0) first = seq;
    next = first;
    playing = true;
  }
  auto it = packets.find(next);
  if (it != packets.end()) {
    out = std::move(it->second);
    packets.erase(it);
    next++;
    underruns = 0;
    if (out.last && packets.empty()) playing = false; // end of a talk spurt: rebuffer for the next one
    return Result::Frame;
  }
  if (packets.empty()) {
    if (++underruns > 5) playing = false; // speaker stopped without a last packet
    return underruns > 5 ? Result::Empty : Result::Lost;
  }
  next++; // a hole with later packets waiting: conceal this one
  return Result::Lost;
}

void TalkFade::step(bool talking, float dt, float fade_in, float fade_out) {
  if (!(dt > 0)) return;
  dt = std::min(dt, 1.0f);
  level = talking ? std::min(1.0f, level + dt / fade_in) : std::max(0.0f, level - dt / fade_out);
}

int TalkFade::alpha() const {
  const float s = level * level * (3 - 2 * level);
  return static_cast<int>(s * 255 + 0.5f);
}

float rms_level(const int16_t* samples, size_t count) {
  if (!count) return 0;
  double sum = 0;
  for (size_t i = 0; i < count; i++) sum += double(samples[i]) * samples[i];
  return static_cast<float>(std::sqrt(sum / count) / 32768.0);
}

// ---- names ----
namespace {
void append_utf8(std::string& out, uint32_t cp) {
  if (cp < 0x80) out += char(cp);
  else if (cp < 0x800) {
    out += char(0xC0 | (cp >> 6));
    out += char(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    out += char(0xE0 | (cp >> 12));
    out += char(0x80 | ((cp >> 6) & 0x3F));
    out += char(0x80 | (cp & 0x3F));
  } else {
    out += char(0xF0 | (cp >> 18));
    out += char(0x80 | ((cp >> 12) & 0x3F));
    out += char(0x80 | ((cp >> 6) & 0x3F));
    out += char(0x80 | (cp & 0x3F));
  }
}
// One Shift-JIS character (1 or 2 bytes) as UTF-8 through the system converter; false when it does not decode.
bool sjis_char(const unsigned char* c, int n, std::string& out) {
#ifdef _WIN32
  wchar_t w[4];
  const int m = MultiByteToWideChar(932, MB_ERR_INVALID_CHARS, reinterpret_cast<const char*>(c), n, w, 4);
  if (m <= 0) return false;
  std::string part;
  for (int i = 0; i < m; i++) {
    uint32_t cp = static_cast<uint16_t>(w[i]);
    if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < m)
      cp = 0x10000 + ((cp - 0xD800) << 10) + (static_cast<uint16_t>(w[++i]) - 0xDC00);
    // U+FFFD = replacement; U+30FB is what Windows gives unassigned double-byte codes (the real one is 0x81 0x45)
    if (cp == 0xFFFD || (cp == 0x30FB && !(n == 2 && c[0] == 0x81 && c[1] == 0x45))) return false;
    append_utf8(part, cp);
  }
  out += part;
  return true;
#else
  static iconv_t cd = [] {
    iconv_t d = iconv_open("UTF-8", "CP932");
    return d == (iconv_t)-1 ? iconv_open("UTF-8", "SHIFT_JIS") : d;
  }();
  if (cd == (iconv_t)-1) return false;
  char in[2] = {char(c[0]), char(n > 1 ? c[1] : 0)}, buf[16];
  char* ip = in;
  char* op = buf;
  size_t il = size_t(n), ol = sizeof buf;
  iconv(cd, nullptr, nullptr, nullptr, nullptr);
  if (iconv(cd, &ip, &il, &op, &ol) == size_t(-1) || il) return false;
  out.append(buf, size_t(op - buf));
  return true;
#endif
}
} // namespace

std::string name_to_utf8(const char* raw, size_t max_bytes) {
  std::string out;
  if (!raw) return out;
  size_t len = 0;
  while (len < max_bytes && raw[len]) len++;
  const auto* s = reinterpret_cast<const unsigned char*>(raw);
  bool japanese = false;
  for (size_t i = 0; i < len;) {
    const unsigned char c = s[i];
    if (c == '\t' && i + 1 < len) { // language mark
      japanese = s[i + 1] == 'J';
      i += 2;
      continue;
    }
    if (c < 0x20 || c == 0x7F) {
      i++;
      continue;
    }
    if (!japanese) {
      append_utf8(out, c); // ISO-8859-1 maps straight to the first 256 code points
      i++;
      continue;
    }
    if (c < 0x80) { // ASCII
      out += char(c);
      i++;
      continue;
    }
    const bool lead = (c >= 0x81 && c <= 0x9F) || (c >= 0xE0 && c <= 0xFC);
    if (lead) {
      const unsigned char t = i + 1 < len ? s[i + 1] : 0;
      const bool trail = (t >= 0x40 && t <= 0x7E) || (t >= 0x80 && t <= 0xFC);
      if (trail && sjis_char(s + i, 2, out)) i += 2;
      else {
        out += '?';
        i += trail ? 2 : 1;
      }
      continue;
    }
    if (!(c >= 0xA1 && c <= 0xDF) || !sjis_char(s + i, 1, out)) out += '?'; // half-width katakana, else invalid
    i++;
  }
  return out;
}

} // namespace caelum::voice
