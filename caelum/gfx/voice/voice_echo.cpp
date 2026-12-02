// Caelum voice chat: echo cancellation (see voice_echo.hpp).
#include "voice_echo.hpp"

#include <speex/speex_echo.h>

#include <algorithm>
#include <vector>

namespace caelum::voice {

EchoCanceller::EchoCanceller(int frame_samples, int sample_rate, int cushion_ms, int tail_ms)
    : frame(frame_samples), cushion(sample_rate / 1000 * cushion_ms), tail(sample_rate / 1000 * tail_ms),
      slack(sample_rate / 1000 * 120) {
  tail = (tail + frame - 1) / frame * frame; // whole frames suit the block filter best
  st = speex_echo_state_init_mc(frame, tail, 1, CHANNELS);
  if (st) speex_echo_ctl(st, SPEEX_ECHO_SET_SAMPLING_RATE, &sample_rate);
}

EchoCanceller::~EchoCanceller() {
  if (st) speex_echo_state_destroy(st);
}

void EchoCanceller::push(Channel source, float mono) {
  auto& q = line[source];
  if (!primed[source]) { // a source starts (or returns after a pause): a short cushion against uneven timing
    q.assign(size_t(cushion), 0);
    dry[source] = 0;
    primed[source] = true;
  }
  dry[source] = 0;
  const float v = mono > 32767.f ? 32767.f : mono < -32768.f ? -32768.f : mono;
  q.push_back(int16_t(v));
  // A source that keeps handing over more than the microphone uses (clock drift, a burst) makes its copy later and
  // later; past `slack` it is cut back to the cushion (the filter then relearns that source for a moment).
  if (q.size() > size_t(cushion) + size_t(slack)) q.erase(q.begin(), q.end() - cushion);
}

void EchoCanceller::played(Channel source, const int16_t* samples, size_t frames, int channels) {
  if (source < 0 || source >= CHANNELS || !samples || channels < 1) return;
  std::lock_guard g(lock);
  for (size_t i = 0; i < frames; i++) {
    float sum = 0;
    for (int c = 0; c < channels; c++) sum += samples[i * channels + c];
    push(source, sum / channels);
  }
}

void EchoCanceller::played(Channel source, const float* samples, size_t frames, int channels) {
  if (source < 0 || source >= CHANNELS || !samples || channels < 1) return;
  std::lock_guard g(lock);
  for (size_t i = 0; i < frames; i++) {
    float sum = 0;
    for (int c = 0; c < channels; c++) sum += samples[i * channels + c];
    push(source, sum / channels * 32767.f);
  }
}

void EchoCanceller::process(int16_t* mic) {
  if (!st || !mic) return;
  std::vector<int16_t> reference(static_cast<size_t>(frame) * CHANNELS, 0);
  std::vector<int16_t> out(static_cast<size_t>(frame), 0);
  {
    std::lock_guard g(lock);
    for (int c = 0; c < CHANNELS; c++) {
      auto& q = line[c];
      int i = 0;
      for (; i < frame && !q.empty(); i++) {
        reference[size_t(i) * CHANNELS + c] = q.front();
        q.pop_front();
      }
      // Ran dry: the missing part counts as silence (late sound plays late too, so nothing is skipped when it comes).
      // Dry for longer than the filter reaches: the source stopped; it starts with the cushion again when it returns.
      if (primed[c] && i < frame && (dry[c] += size_t(frame - i)) > size_t(tail)) primed[c] = false;
    }
  }
  speex_echo_cancellation(st, mic, reference.data(), out.data());
  std::copy(out.begin(), out.end(), mic);
}

void EchoCanceller::reset() {
  std::lock_guard g(lock);
  if (st) speex_echo_state_reset(st);
  for (int c = 0; c < CHANNELS; c++) {
    line[c].clear();
    primed[c] = false;
    dry[c] = 0;
  }
}

} // namespace caelum::voice
