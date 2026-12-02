// Two Caelum voice sessions (caelum/gfx/voice/voice_session) in one process, wired through a fake server that
// relays signals exactly as Teaserv does (sender rewritten). Real libdatachannel connections over this machine's
// interfaces, real Opus audio. Checks: a player hears a player; spectators are heard by nobody but hear players;
// muting; a quiet room makes no connections. Build target voice_loopback_check (caelum/gfx/CMakeLists.txt).
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>

#include "voice_session.hpp"

using namespace caelum::voice;
using namespace std::chrono_literals;

static int failures = 0;
#define CHECK(x)                                                                     \
  do {                                                                               \
    if (!(x)) {                                                                      \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);                       \
      failures++;                                                                    \
    }                                                                                \
  } while (0)

struct Wire {
  std::mutex lock;
  std::deque<std::tuple<int, unsigned, std::vector<uint8_t>>> queue; // (from, flag, payload)
};

struct Pair {
  Wire wire;
  uint32_t gc[2] = {1001, 2002};
  std::unique_ptr<Session> s[2];
  int states = 0;
  Pair() {
    for (int i = 0; i < 2; i++)
      s[i] = std::make_unique<Session>([this, i](unsigned flag, std::vector<uint8_t> payload) {
        std::lock_guard g(wire.lock);
        wire.queue.emplace_back(i, flag, std::move(payload));
      });
  }
  // The fake server: relays signals to the other session with the sender's Guild Card, counts state reports.
  void pump() {
    for (;;) {
      std::tuple<int, unsigned, std::vector<uint8_t>> m;
      {
        std::lock_guard g(wire.lock);
        if (wire.queue.empty()) return;
        m = std::move(wire.queue.front());
        wire.queue.pop_front();
      }
      auto& [from, flag, payload] = m;
      if (flag == FLAG_STATE) {
        states++;
        continue;
      }
      if (flag != FLAG_SIGNAL) continue;
      auto sig = parse_signal(payload.data(), payload.size());
      if (!sig || sig->peer != gc[1 - from]) continue;
      sig->peer = gc[from];
      auto out = encode_signal(*sig);
      s[1 - from]->on_server(FLAG_SIGNAL, out.data(), out.size());
    }
  }
  // what arrives through the game: the server's text padded with zeros to a multiple of 4 bytes
  static std::string padded(std::string text) {
    while (text.size() % 4) text += '\0';
    return text;
  }
  void start(std::string roster, bool send0, bool send1) {
    roster = padded(roster + "\n");
    for (int i = 0; i < 2; i++) {
      // no ICE servers: this machine's own addresses. A relay entry checks the password survives the padding.
      std::string config = padded("v=1\nself=" + std::to_string(gc[i]) + "\nice=turn:127.0.0.1:9?transport=udp user pass1");
      s[i]->on_server(FLAG_CONFIG, reinterpret_cast<const uint8_t*>(config.data()), config.size());
      CHECK(parse_config(std::string_view(config.data(), strnlen(config.data(), config.size()))).ice.at(0).password == "pass1");
      Settings st;
      st.send = i == 0 ? send0 : send1;
      s[i]->set_settings(st);
    }
    for (int i = 0; i < 2; i++) s[i]->on_server(FLAG_ROSTER, reinterpret_cast<const uint8_t*>(roster.data()), roster.size());
  }
  bool wait_connected(std::chrono::milliseconds limit) {
    auto end = std::chrono::steady_clock::now() + limit;
    while (std::chrono::steady_clock::now() < end) {
      pump();
      auto a = s[0]->peers(), b = s[1]->peers();
      if (!a.empty() && !b.empty() && a[0].connected && b[0].connected) return true;
      std::this_thread::sleep_for(10ms);
    }
    return false;
  }
  // `from` talks for `frames` x 20 ms (a 440 Hz tone); returns the RMS the other side mixed.
  double talk(int from, int frames) {
    int16_t tone[FRAME_SAMPLES];
    static int phase = 0;
    double sum = 0;
    size_t count = 0;
    Listener l;
    for (int f = 0; f < frames + 10; f++) {
      for (int i = 0; i < FRAME_SAMPLES; i++, phase++) tone[i] = int16_t(12000 * std::sin(phase * 2 * 3.14159265 * 440 / SAMPLE_RATE));
      s[from]->send_frame(tone, f < frames);
      std::this_thread::sleep_for(20ms);
      pump();
      float mix[2 * FRAME_SAMPLES] = {};
      s[1 - from]->mix(mix, l, {}, false);
      for (float v : mix) {
        sum += double(v) * v;
        count++;
      }
    }
    return std::sqrt(sum / count);
  }
};

int main() {
  {
    Pair p;
    p.start("v=1\nroom=L1\nquiet=0\nbattle=0\npeer=1001 P 0\npeer=2002 P 1\n", true, false); // 2002: listen only (default)
    CHECK(p.wait_connected(15s));
    CHECK(p.states >= 2); // both told the server "voice on"
    double heard = p.talk(0, 100);
    std::printf("player -> player: %llu frames received, output RMS %.4f\n", (unsigned long long)p.s[1]->frames_received(), heard);
    CHECK(p.s[1]->frames_received() >= 80);
    CHECK(heard > 0.05);
    p.s[1]->set_muted(1001, true);
    double muted = p.talk(0, 50);
    CHECK(muted < 0.001);
    p.s[1]->set_muted(1001, false);
    // the listener with "Send my voice" off never sends, even if asked to
    double back = p.talk(1, 30);
    p.pump();
    CHECK(back < 0.001);
  }
  {
    Pair p; // 2002 is a spectator: hears the player, is never heard
    p.start("v=1\nroom=G5\nquiet=0\nbattle=1\npeer=1001 P 0\npeer=2002 S 4\n", true, true);
    CHECK(p.wait_connected(15s));
    double spectator_hears = p.talk(0, 60);
    CHECK(spectator_hears > 0.05);
    double player_hears = p.talk(1, 60);
    std::printf("spectator: hears %.4f, is heard %.4f\n", spectator_hears, player_hears);
    CHECK(player_hears < 0.001);
  }
  {
    Pair p; // quiet lobby: no connections at all
    p.start("v=1\nroom=L3\nquiet=1\nbattle=0\npeer=1001 P 0\npeer=2002 P 1\n", true, true);
    CHECK(!p.wait_connected(3s));
    CHECK(!p.s[0]->active() && !p.s[1]->active());
  }
  std::printf(failures ? "voice_loopback_check: %d FAILED\n" : "voice_loopback_check: all passed\n", failures);
  return failures ? 1 : 0;
}
