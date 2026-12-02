// Caelum voice chat: echo cancellation (pso_ep3_caelum_voice_chat.md "Echo cancellation").
//
// With speakers instead of a headset, the microphone also picks up what the speakers play: the other players' voices
// (they would hear themselves a moment later) and the game's music and sound effects. This removes that sound from the
// microphone with the SpeexDSP echo canceller (adaptive filter, one per sound source) before noise suppression.
//
// Two sources ("channels") are played through different paths with different delays, so each gets its own filter:
//   GAME   - the game's own sound mix (exe host_audio.c, through pso_gfx_voice_played), handed over when it is queued
//            for the speakers (about 60 ms before it is heard), any thread
//   VOICES - the voices this engine plays (voice_engine.cpp), handed over when queued, the voice thread
// played() stores what a source is about to play; process() takes one 20 ms microphone frame, takes the same amount from
// every source and removes the echo. Because sources hand their sound over BEFORE it is heard, the copy reaches the
// filter ahead of its echo in the microphone (the filter can only model sound that was played before it is heard).
// The filter covers `tail_ms` of that lead + the room's echo. A short cushion (`cushion_ms`, added once when a source
// starts) absorbs uneven timing; it must stay below the lead (the game's 60 ms of buffers, the voices' sound card
// latency) plus the microphone's own latency. A source that runs dry counts as silence; one that runs more than 120 ms
// ahead is cut back. Checked by tools/voice_echo_check.cpp (simulated room).
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>

struct SpeexEchoState_;

namespace caelum::voice {

class EchoCanceller {
public:
  enum Channel { GAME = 0, VOICES = 1, CHANNELS = 2 };
  explicit EchoCanceller(int frame_samples = 960, int sample_rate = 48000, int cushion_ms = 10, int tail_ms = 300);
  ~EchoCanceller();
  EchoCanceller(const EchoCanceller&) = delete;
  EchoCanceller& operator=(const EchoCanceller&) = delete;

  // What a source plays: interleaved samples with `channels` channels (mixed to mono here). Thread-safe.
  void played(Channel source, const int16_t* samples, size_t frames, int channels);
  void played(Channel source, const float* samples, size_t frames, int channels); // -1..1
  // One microphone frame (frame_samples, mono) in place. Thread-safe against played().
  void process(int16_t* frame);
  // Forget everything learned (device change, echo cancellation turned off and on).
  void reset();
  // The SpeexDSP state for the preprocessor's residual echo suppression (SPEEX_PREPROCESS_SET_ECHO_STATE).
  SpeexEchoState_* state() const { return st; }

private:
  void push(Channel source, float mono);
  int frame, cushion, tail, slack;
  SpeexEchoState_* st = nullptr;
  std::mutex lock;
  std::deque<int16_t> line[CHANNELS];
  bool primed[CHANNELS] = {};
  size_t dry[CHANNELS] = {}; // samples the microphone used as silence since this source last handed anything over
};

} // namespace caelum::voice
