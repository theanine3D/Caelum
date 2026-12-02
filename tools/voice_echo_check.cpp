// Checks the Caelum voice chat echo canceller (caelum/gfx/voice/voice_echo) in a simulated room, Windows and Linux.
// Built by caelum/gfx/CMakeLists.txt (voice_echo_check) and tools/voice_check/CMakeLists.txt.
//
// The "room": the speakers play game sound and voices, each reaching the microphone through its own delay and echo
// path (a few decaying reflections), plus a little room noise. The game copy is handed over 10 ms at a time well ahead
// of time (like host_audio.c's waveOut buffers), the voice copy 20 ms at a time just before it plays (like
// voice_engine.cpp). After a few seconds of learning the echo must be much quieter, while a local talker who speaks
// over it must still come through.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <random>
#include <vector>

#include <speex/speex_preprocess.h>

#include "voice_echo.hpp"

using caelum::voice::EchoCanceller;

static int failures = 0;
#define CHECK(x)                                                         \
  do {                                                                   \
    if (!(x)) {                                                          \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);           \
      failures++;                                                        \
    }                                                                    \
  } while (0)

namespace {
constexpr int RATE = 48000, FRAME = 960;
constexpr double kPi = 3.14159265358979323846;

// speech-like test signal: noise through a slowly moving resonance, switched on and off in syllables
struct Talker {
  std::mt19937 rng;
  double phase = 0, f = 0, y1 = 0, y2 = 0;
  int n = 0;
  explicit Talker(unsigned seed, double base) : rng(seed), f(base) {}
  float next(float level) {
    std::normal_distribution<double> nd(0, 1);
    n++;
    const double env = 0.5 + 0.5 * std::sin(2 * kPi * n / (RATE * 0.23));   // syllables
    const double fc = f * (1 + 0.3 * std::sin(2 * kPi * n / (RATE * 0.9))); // moving formant
    const double r = 0.97, w = 2 * kPi * fc / RATE;
    const double y = nd(rng) * 0.2 + 2 * r * std::cos(w) * y1 - r * r * y2;
    y2 = y1;
    y1 = y;
    return float(y * env * level * 0.08); // about level / 3 RMS, peaks about 2.5 x level
  }
};

// an echo path: a delay and a few reflections
struct Path {
  std::vector<std::pair<size_t, float>> taps; // (delay in samples, gain)
  std::vector<float> hist;
  size_t pos = 0;
  Path(int delay, std::initializer_list<std::pair<int, float>> list) {
    size_t len = 0;
    for (auto& t : list) {
      taps.emplace_back(size_t(delay + t.first), t.second);
      len = std::max(len, size_t(delay + t.first) + 1);
    }
    hist.assign(len, 0);
  }
  float run(float x) {
    hist[pos] = x;
    double y = 0;
    for (auto& [k, g] : taps) y += g * hist[(pos + hist.size() - k) % hist.size()];
    pos = (pos + 1) % hist.size();
    return float(y);
  }
};

double energy(const std::vector<float>& v, size_t from, size_t to) {
  double e = 0;
  for (size_t i = from; i < to && i < v.size(); i++) e += double(v[i]) * v[i];
  return e / double(to - from);
}
double db(double ratio) { return 10 * std::log10(ratio > 1e-12 ? ratio : 1e-12); }


struct Scenario {
  bool cancel = true;
  bool suppress = false;      // also the preprocessor (noise removal + residual echo suppression), as voice_engine.cpp
  int game_lead_ms = 60;      // handed over this long before it is heard (host_audio.c: six 10 ms buffers)
  int voice_lead_ms = 30;     // voice_engine.cpp: queued in SDL + the sound card's own buffer
  bool game_pause = false;    // the game sound stops for 1 s (seconds 6..7) and comes back
  bool game_only = false;     // no voices playing
};
struct Result {
  double learned = 0;   // echo reduction in dB before the local talker speaks (seconds 9..12)
  double talker = 0;    // the local talker's level change while speaking over the echo (seconds 12..14), dB
  double after = 0;     // echo reduction after the talker stopped (seconds 14.5..16): no lasting harm from double talk
};

// 16 seconds: echo only (learning, an optional pause), the local talker speaks over it in 12..14, echo only again.
Result simulate(const Scenario& sc) {
  EchoCanceller ec;
  SpeexPreprocessState* pre = speex_preprocess_state_init(FRAME, RATE);
  int on = 1, off = 0;
  speex_preprocess_ctl(pre, SPEEX_PREPROCESS_SET_DENOISE, &on); // residual echo suppression works only with this on
  speex_preprocess_ctl(pre, SPEEX_PREPROCESS_SET_AGC, &off);    // levels must stay measurable
  speex_preprocess_ctl(pre, SPEEX_PREPROCESS_SET_DEREVERB, &off);
  speex_preprocess_ctl(pre, SPEEX_PREPROCESS_SET_ECHO_STATE, ec.state());
  Talker game(1, 700), voices(2, 1200), local(3, 450);
  // the speakers' sound reaches the microphone through the room: a direct sound and a few reflections
  Path game_path(48 * 2, {{0, 0.5f}, {48 * 7, -0.25f}, {48 * 19, 0.12f}, {48 * 33, -0.06f}});
  Path voice_path(48 * 2, {{0, 0.6f}, {48 * 5, 0.3f}, {48 * 23, -0.1f}});
  std::mt19937 noise_rng(9);
  std::normal_distribution<double> noise(0, 30);

  const int total = 16 * RATE / FRAME;
  const long game_lead = RATE / 1000 * sc.game_lead_ms, voice_lead = RATE / 1000 * sc.voice_lead_ms;
  // what each source plays (sample s is handed over at time s and heard at s + lead)
  std::vector<int16_t> game_out(size_t(total * FRAME)), voice_out(size_t(total * FRAME));
  for (size_t i = 0; i < game_out.size(); i++) {
    const bool paused = sc.game_pause && i >= size_t(6 * RATE) && i < size_t(7 * RATE);
    game_out[i] = paused ? 0 : int16_t(std::lround(game.next(3000)));
    voice_out[i] = sc.game_only ? 0 : int16_t(std::lround(voices.next(2500)));
  }

  std::vector<float> echo_only, after, near_in;
  size_t game_given = 0, voice_given = 0;
  for (int f = 0; f < total; f++) {
    const size_t t = size_t(f) * FRAME;
    while (game_given < t + FRAME) { // game: 10 ms stereo blocks; nothing at all while paused
      int16_t st[480 * 2];
      for (int i = 0; i < 480; i++) st[2 * i] = st[2 * i + 1] = game_out[game_given + size_t(i)];
      const bool paused = sc.game_pause && game_given >= size_t(6 * RATE) && game_given < size_t(7 * RATE);
      if (!paused) ec.played(EchoCanceller::GAME, st, 480, 2);
      game_given += 480;
    }
    while (voice_given < t + FRAME) { // voices: 20 ms float stereo frames
      float st[FRAME * 2];
      for (int i = 0; i < FRAME; i++) st[2 * i] = st[2 * i + 1] = voice_out[voice_given + size_t(i)] / 32767.f;
      ec.played(EchoCanceller::VOICES, st, FRAME, 2);
      voice_given += FRAME;
    }
    int16_t mic[FRAME];
    const bool talking = t >= size_t(12 * RATE) && t < size_t(14 * RATE);
    for (int i = 0; i < FRAME; i++) {
      const long at = long(t) + i;
      const float g = at >= game_lead ? game_out[size_t(at - game_lead)] : 0.f;
      const float v = at >= voice_lead ? voice_out[size_t(at - voice_lead)] : 0.f;
      const float e = game_path.run(g) + voice_path.run(v);
      const float n = talking ? local.next(3500) : 0.f;
      echo_only.push_back(e);
      near_in.push_back(n);
      mic[i] = int16_t(std::lround(std::fmax(-32768.f, std::fmin(32767.f, e + n + float(noise(noise_rng))))));
    }
    if (sc.cancel) ec.process(mic);
    if (sc.cancel && sc.suppress) speex_preprocess_run(pre, mic);
    for (int i = 0; i < FRAME; i++) after.push_back(mic[i]);
  }
  speex_preprocess_state_destroy(pre);
  auto erle = [&](double from, double to) {
    return db(energy(echo_only, size_t(from * RATE), size_t(to * RATE)) / energy(after, size_t(from * RATE), size_t(to * RATE)));
  };
  Result r;
  r.learned = erle(9, 12);
  const size_t a = size_t(12.25 * RATE), b = size_t(14 * RATE);
  r.talker = db(energy(after, a, b) / energy(near_in, a, b)); // about 0 dB = the talker kept at full level
  r.after = erle(14.5, 16);
  return r;
}

void report(const char* name, const Result& r) {
  std::printf("%-34s echo reduction %5.1f dB, talker %5.1f dB, after talking %5.1f dB\n", name, r.learned, r.talker, r.after);
}
} // namespace

int main() {
  Scenario sc;
  sc.cancel = false;
  const Result none = simulate(sc);
  report("not cancelling:", none);
  CHECK(std::fabs(none.learned) < 1.0);

  sc = Scenario{};
  const Result game = simulate([] { Scenario s; s.game_only = true; return s; }());
  report("game sound only:", game);
  CHECK(game.learned > 15.0);

  const Result both = simulate(sc);
  report("game + voices:", both);
  CHECK(both.learned > 10.0);               // the echo filter alone takes off at least 10 dB
  CHECK(std::fabs(both.talker) < 3.0);      // the local talker keeps (nearly) their level
  CHECK(both.after > 8.0);                  // talking over the echo did not wreck what was learned

  sc.suppress = true;
  const Result full = simulate(sc);
  report("game + voices, with suppression:", full);
  CHECK(full.learned > 18.0);               // what Caelum sends: the filter plus residual suppression
  CHECK(full.talker > -6.0);                // the talker stays clearly audible
  CHECK(full.after > 15.0);

  sc = Scenario{};
  sc.game_lead_ms = 140;
  sc.voice_lead_ms = 100;
  const Result late = simulate(sc);
  report("slow sound cards (140/100 ms):", late);
  CHECK(late.learned > 8.0);
  CHECK(std::fabs(late.talker) < 3.0);

  sc = Scenario{};
  sc.game_pause = true;
  const Result paused = simulate(sc);
  report("game sound pauses for 1 s:", paused);
  CHECK(paused.learned > 8.0);              // picks up again after the pause
  CHECK(paused.after > 8.0);

  // nothing playing: the microphone passes through at its own level (the canceller removes only what was played)
  EchoCanceller ec;
  Talker alone(7, 500);
  double in_e = 0, out_e = 0;
  for (int k = 0; k < 100; k++) {
    int16_t mic[FRAME];
    for (auto& s : mic) s = int16_t(std::lround(alone.next(3500)));
    if (k >= 25)
      for (auto s : mic) in_e += double(s) * s;
    ec.process(mic);
    if (k >= 25)
      for (auto s : mic) out_e += double(s) * s;
  }
  std::printf("nothing playing: level change %.2f dB\n", db(out_e / in_e));
  CHECK(std::fabs(db(out_e / in_e)) < 1.0);
  ec.reset();
  CHECK(ec.state() != nullptr);

  std::printf(failures ? "voice_echo_check: %d FAILED\n" : "voice_echo_check: all passed\n", failures);
  return failures ? 1 : 0;
}
