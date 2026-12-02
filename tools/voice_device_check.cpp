// Checks the Caelum voice engine's audio device path (caelum/gfx/voice/voice_engine.cpp) on Windows and Linux
// without real hardware: SDL3's "disk" audio driver reads the microphone from a file and writes the speakers to a file.
// Built by caelum/gfx/CMakeLists.txt (voice_device_check, Windows) and tools/voice_check/CMakeLists.txt (Linux,
// when an SDL3 build is found: -DCMAKE_PREFIX_PATH=<SDL3 install>).
//   voice_device_check <work folder>            (file driver, Windows and Linux)
//   voice_device_check <work folder> --pulse    (Linux: the real PulseAudio server, see pulse_check)
// What it covers: device lists, opening the microphone and speakers through the same calls the panel uses (microphone
// test: you hear yourself), the level meter, echo cancellation running on that path, picking a device by name, a
// missing device falling back to the system default, and closing the devices when the test stops. --pulse: the same
// engine on PulseAudio with real recorded sound and the stream names shown in the volume mixer.
// Not covered: PipeWire's native API and ALSA directly, and a person listening.
#include <SDL3/SDL.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "voice_engine.h"

static int failures = 0;
#define CHECK(x)                                                         \
  do {                                                                   \
    if (!(x)) {                                                          \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);           \
      failures++;                                                        \
    }                                                                    \
  } while (0)

static void wait_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

static std::vector<std::string> split(const char* list) {
  std::vector<std::string> out;
  std::string s = list, cur;
  for (char c : s) {
    if (c == '\n') {
      if (!cur.empty()) out.push_back(cur);
      cur.clear();
    } else cur += c;
  }
  if (!cur.empty()) out.push_back(cur);
  return out;
}

// the highest microphone level seen within `ms`
static float max_level(int ms) {
  float best = 0;
  for (int t = 0; t < ms; t += 20) {
    best = std::fmax(best, pso_voice_mic_level());
    wait_ms(20);
  }
  return best;
}

static uintmax_t bytes_of(const std::filesystem::path& p) {
  std::error_code ec;
  const auto n = std::filesystem::file_size(p, ec);
  return ec ? 0 : n;
}

#ifndef _WIN32
// ---- Linux, real PulseAudio (voice_device_check --pulse) ----
// Needs SDL3 built with PulseAudio (SDL_PULSEAUDIO), a running PulseAudio server (WSLg has one: RDPSink / RDPSource)
// and pactl / pacat. The microphone is set to the speakers' monitor (what the speakers play), pacat plays noise bursts
// into the speakers, so the level meter must move from real recorded sound. pactl must list the engine's two streams
// under the names the volume mixer shows.
static std::string run(const std::string& cmd) {
  std::string out;
  if (FILE* p = popen(cmd.c_str(), "r")) {
    char b[512];
    while (fgets(b, sizeof b, p)) out += b;
    pclose(p);
  }
  return out;
}

static int pulse_check(const std::filesystem::path& work) {
  SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "pulseaudio");
  SDL_SetHint(SDL_HINT_AUDIO_INCLUDE_MONITORS, "1"); // test only: SDL hides "Monitor of ..." inputs from players
  char buf[8192];
  const unsigned nin = pso_voice_devices(1, buf, sizeof buf);
  const auto inputs = split(buf);
  const unsigned nout = pso_voice_devices(0, buf, sizeof buf);
  const auto outputs = split(buf);
  SDL_InitSubSystem(SDL_INIT_AUDIO);
  const char* driver = SDL_GetCurrentAudioDriver();
  std::printf("audio driver %s: %u microphone(s), %u speaker(s)\n", driver ? driver : "(none)", nin, nout);
  for (const auto& n : inputs) std::printf("  microphone: %s\n", n.c_str());
  for (const auto& n : outputs) std::printf("  speakers:   %s\n", n.c_str());
  CHECK(driver && std::string(driver) == "pulseaudio");
  CHECK(nin >= 1 && nout >= 1);
  std::string monitor;
  for (const auto& n : inputs)
    if (n.find("Monitor") != std::string::npos) monitor = n;
  CHECK(!monitor.empty());
  if (failures) return 1;

  // noise bursts into the default speakers for a few seconds (pacat, raw s16le mono 48 kHz)
  const auto noise = work / "noise.raw";
  {
    std::mt19937 rng(11);
    std::normal_distribution<double> nd(0, 7000);
    std::vector<int16_t> pcm(48000 * 6);
    for (size_t i = 0; i < pcm.size(); i++)
      pcm[i] = (i / 9600) % 3 != 2 ? int16_t(std::fmax(-32768.0, std::fmin(32767.0, nd(rng)))) : 0;
    std::ofstream f(noise, std::ios::binary);
    f.write(reinterpret_cast<const char*>(pcm.data()), std::streamsize(pcm.size() * 2));
  }
  pso_voice_set_device(1, monitor.c_str()); // the microphone hears the speakers
  pso_voice_mic_test(1);
  wait_ms(500);
  const std::string inputs_list = run("pactl list sink-inputs 2>&1"), outputs_list = run("pactl list source-outputs 2>&1");
  const bool voice_stream = inputs_list.find("\"Voice chat\"") != std::string::npos;
  const bool mic_stream = outputs_list.find("\"Voice chat microphone\"") != std::string::npos;
  const bool app_named = inputs_list.find("application.name = \"Caelum\"") != std::string::npos;
  std::printf("pactl: speakers stream \"Voice chat\" %s, microphone stream \"Voice chat microphone\" %s, program \"Caelum\" %s\n",
              voice_stream ? "yes" : "no", mic_stream ? "yes" : "no", app_named ? "yes" : "no");
  CHECK(voice_stream && mic_stream && app_named);
  const float quiet = max_level(600);
  const std::string play = "pacat --raw --format=s16le --channels=1 --rate=48000 '" + noise.string() + "' &";
  std::system(play.c_str());
  const float loud = max_level(3000);
  std::printf("level: before %.3f, while the speakers play noise %.3f\n", quiet, loud);
  CHECK(loud > 0.02f && loud > quiet * 2);
  pso_voice_mic_test(0);
  pso_voice_set_device(1, "");
  wait_ms(600);
  const std::string after = run("pactl list sink-inputs 2>&1") + run("pactl list source-outputs 2>&1");
  CHECK(after.find("Voice chat") == std::string::npos); // both streams closed with the test
  pso_voice_stop();
  std::printf(failures ? "voice_device_check --pulse: %d FAILED\n" : "voice_device_check --pulse: all passed\n", failures);
  return failures ? 1 : 0;
}
#endif

int main(int argc, char** argv) {
#ifndef _WIN32
  if (argc == 3 && std::string(argv[2]) == "--pulse") {
    std::filesystem::create_directories(argv[1]);
    return pulse_check(argv[1]);
  }
#endif
  if (argc != 2) {
    std::printf("usage: voice_device_check <new work folder> [--pulse (Linux: real PulseAudio)]\n");
    return 2;
  }
  const std::filesystem::path work = argv[1];
  std::filesystem::create_directories(work);
  const auto in = work / "mic_in.raw", out = work / "speakers_out.raw";
  std::filesystem::remove(out);
  {
    // 20 s of speech-like bursts (noise in 200 ms syllables): 48 kHz mono 16-bit, the format the engine asks for
    std::mt19937 rng(5);
    std::normal_distribution<double> nd(0, 6000);
    std::vector<int16_t> pcm(48000 * 20);
    for (size_t i = 0; i < pcm.size(); i++) {
      const bool on = (i / 9600) % 3 != 2;
      const double v = on ? nd(rng) : 0;
      pcm[i] = int16_t(std::fmax(-32768.0, std::fmin(32767.0, v)));
    }
    std::ofstream f(in, std::ios::binary);
    f.write(reinterpret_cast<const char*>(pcm.data()), std::streamsize(pcm.size() * 2));
  }
  SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "disk");
  SDL_SetHint(SDL_HINT_AUDIO_DISK_INPUT_FILE, in.string().c_str());
  SDL_SetHint(SDL_HINT_AUDIO_DISK_OUTPUT_FILE, out.string().c_str());

  // device lists (what the panel cycles through)
  char buf[4096];
  const unsigned nin = pso_voice_devices(1, buf, sizeof buf);
  const auto inputs = split(buf);
  const unsigned nout = pso_voice_devices(0, buf, sizeof buf);
  const auto outputs = split(buf);
  std::printf("audio driver disk: %u microphone(s) [%s], %u speaker(s) [%s]\n", nin, inputs.empty() ? "" : inputs[0].c_str(),
              nout, outputs.empty() ? "" : outputs[0].c_str());
  CHECK(nin >= 1 && inputs.size() == nin);
  CHECK(nout >= 1 && outputs.size() == nout);

  // the microphone test opens both devices: the level meter moves and the speakers play the microphone back
  CHECK(pso_voice_get("echo_cancel") == 1); // echo cancellation runs on this path too
  pso_voice_mic_test(1);
  const float level = max_level(2000);
  std::printf("microphone test: level %.3f, speakers file %ju bytes\n", level, bytes_of(out));
  CHECK(level > 0.02f);
  CHECK(bytes_of(out) > 48000u * 8 / 4); // more than 250 ms of float stereo written
  // a chosen device by its name, and a device that is gone (falls back to the system default)
  if (!inputs.empty()) {
    pso_voice_set_device(1, inputs[0].c_str());
    pso_voice_device_name(1, buf, sizeof buf);
    CHECK(std::string(buf) == inputs[0]);
    CHECK(max_level(1000) > 0.02f); // reopened on the named device: the meter still moves
  }
  pso_voice_set_device(1, "A microphone that is not plugged in");
  pso_voice_set_device(0, "Speakers that are not plugged in");
  wait_ms(400); // the speakers reopen on the default device (the disk driver starts its file again)
  const uintmax_t before = bytes_of(out);
  wait_ms(800);
  std::printf("missing devices: speakers file grew by %ju bytes\n", bytes_of(out) - before);
  CHECK(bytes_of(out) > before); // still playing on the default device
  pso_voice_set_device(1, "");
  pso_voice_set_device(0, "");

  // stopping the test closes the devices: the speakers file stops growing
  pso_voice_mic_test(0);
  wait_ms(400);
  const uintmax_t closed = bytes_of(out);
  wait_ms(800);
  std::printf("after the test: speakers file grew by %ju bytes\n", bytes_of(out) - closed);
  CHECK(bytes_of(out) == closed);
  CHECK(pso_voice_mic_level() == 0.0f);
  {   // what the speakers played (read once closed: Windows keeps the file locked while it is open)
    std::ifstream f(out, std::ios::binary);
    std::vector<float> s(48000);
    f.read(reinterpret_cast<char*>(s.data()), std::streamsize(s.size() * sizeof(float)));
    double e = 0;
    for (size_t i = 0; i < size_t(f.gcount()) / sizeof(float); i++) e += double(s[i]) * s[i];
    std::printf("speakers: energy %.2f in the first %zd samples\n", e, size_t(f.gcount()) / sizeof(float));
    CHECK(e > 0.5); // you hear yourself
  }


  pso_voice_stop();
  std::printf(failures ? "voice_device_check: %d FAILED\n" : "voice_device_check: all passed\n", failures);
  return failures ? 1 : 0;
}
