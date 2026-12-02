// Checks caelum/gfx/voice/voice_core (Caelum voice chat) on Windows and Linux:
//   g++ -std=c++20 -O1 -I caelum/gfx/voice tools/voice_core_check.cpp caelum/gfx/voice/voice_core.cpp
// The message texts match Teaserv's encoders (src/CaelumVoice.cc, StaticTests "Caelum voice chat").
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "voice_core.hpp"

using namespace caelum::voice;

static int failures = 0;
#define CHECK(x)                                                         \
  do {                                                                   \
    if (!(x)) {                                                          \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);           \
      failures++;                                                        \
    }                                                                    \
  } while (0)

int main() {
  // server config (Teaserv encode_config)
  auto c = parse_config("v=1\nself=42\nice=stun:h:1\nice=turn:h:1?transport=udp u p\n");
  CHECK(c.valid && c.self == 42 && c.ice.size() == 2);
  CHECK(c.ice[1].url == "turn:h:1?transport=udp" && c.ice[1].username == "u" && c.ice[1].password == "p");
  // as it arrives through the game: padded with zeros to 4 bytes; the last password must not keep them
  const char padded_raw[] = "v=1\nself=42\nice=turn:h:1?transport=udp u pw\0\0";
  auto pc = parse_config(std::string_view(padded_raw, sizeof padded_raw)); // includes the zeros
  CHECK(pc.valid && pc.ice.size() == 1 && pc.ice[0].password == "pw");
  CHECK(!parse_config("v=2\nself=42\n").valid);
  CHECK(!parse_config("v=1\nself=x\n").valid);
  CHECK(!parse_config("v=1\nself=1\nice=http://evil\n").valid);
  CHECK(!parse_config("v=1\nself=1\nice=turn:a b\n").valid);

  // roster (Teaserv encode_roster)
  auto r = parse_roster("v=1\nroom=G7\nquiet=0\nbattle=1\npeer=10 P 0\npeer=20 S 4\npeer=30 P 1\n");
  CHECK(r.valid && r.room == "G7" && r.battle && !r.quiet && r.members.size() == 3);
  CHECK(r.find(20) && r.find(20)->role == 'S' && r.find(20)->client_id == 4);
  CHECK(!parse_roster("v=1\nroom=L1\npeer=10 X 0\n").valid);
  CHECK(!parse_roster("v=1\nroom=L1\npeer=10 P 0\npeer=10 P 1\n").valid); // duplicate
  CHECK(!parse_roster("v=1\npeer=10 P 0\n").valid);                       // no room

  // signals: padded to 4 bytes like every game packet, padding removed on read
  Signal s{0x01020304, SignalKind::Candidate, "candidate:1 1 UDP 1 10.0.0.1 5000 typ host"};
  auto wire = encode_signal(s);
  CHECK(wire.size() % 4 == 0 && wire[0] == 0x04 && wire[4] == 3);
  auto back = parse_signal(wire.data(), wire.size());
  CHECK(back && back->peer == s.peer && back->kind == s.kind && back->payload == s.payload);
  uint8_t bad[8] = {1, 0, 0, 0, 9, 0, 0, 0};
  CHECK(!parse_signal(bad, 8));
  CHECK(encode_state(true, false) == std::vector<uint8_t>{1});
  CHECK(encode_state(true, true) == std::vector<uint8_t>{3});

  // settings: user defaults (2026-11-16): listen on, send off, push to talk
  Settings def = load_settings({});
  CHECK(def.enabled && !def.send && def.mode == Mode::PushToTalk && def.attenuation && !def.relay_only && def.echo_cancel);
  auto saved = save_settings(Settings{true, true, Mode::OpenMic, 1.5f, 0.5f, 0.05f, true, false, false, "Mic", ""});
  Settings loaded = load_settings(saved);
  CHECK(loaded.send && loaded.mode == Mode::OpenMic && std::fabs(loaded.voice_volume - 1.5f) < 1e-3 && loaded.relay_only &&
        !loaded.attenuation && !loaded.echo_cancel && loaded.input_device == "Mic");
  CHECK(load_settings({{"echo_cancel", "1"}}).echo_cancel && !load_settings({{"echo_cancel", "0"}}).echo_cancel);

  // names for the people list (2026-11-18): tab+J = Shift-JIS, tab+E / no mark = ISO-8859-1
  CHECK(name_to_utf8("\tEAlice", 24) == "Alice");
  CHECK(name_to_utf8("Ren\xE9", 24) == "Ren\xC3\xA9");                       // é without a mark
  CHECK(name_to_utf8("\tER\xE9mi", 24) == "R\xC3\xA9mi");
  CHECK(name_to_utf8("\tJ\x83\x65\x83\x58\x83\x67", 24) == "\xE3\x83\x86\xE3\x82\xB9\xE3\x83\x88"); // テスト
  CHECK(name_to_utf8("\tJ\x8E\x52\x93\x63", 24) == "\xE5\xB1\xB1\xE7\x94\xB0");                     // 山田
  CHECK(name_to_utf8("\tJAB\xB1", 24) == "AB\xEF\xBD\xB1");                                          // half-width ｱ
  CHECK(name_to_utf8("\tJ\x82\xA0\x81\x45", 24) == "\xE3\x81\x82\xE3\x83\xBB");                     // あ・
  CHECK(name_to_utf8("\tJ\x83", 24) == "?");             // a lead byte cut off by the end
  CHECK(name_to_utf8("\tJ\x85\x40", 24) == "?");         // unassigned code
  CHECK(name_to_utf8("\tJ\xFF" "A", 24) == "?A");        // not Shift-JIS
  CHECK(name_to_utf8("\tJ\x83\x65\tEx", 24) == "\xE3\x83\x86x"); // mark switches mid-name
  CHECK(name_to_utf8("\tJ\x83\x65\x83\x58", 3) == "?");  // max_bytes cuts the pair
  CHECK(name_to_utf8("A\x01" "B", 24) == "AB" && name_to_utf8(nullptr, 24).empty());
  CHECK(load_settings({{"voice_volume", "99"}}).voice_volume == 2.0f);
  CHECK(load_settings({{"voice_volume", "nan"}}).voice_volume == 0.0f);

  // who connects: players to everyone, spectators to players only
  Settings on = def;
  auto peers = wanted_peers(r, 10, on);
  CHECK(peers.size() == 2);
  auto spectator_peers = wanted_peers(parse_roster("v=1\nroom=G7\npeer=10 P 0\npeer=20 S 4\npeer=21 S 5\n"), 20, on);
  CHECK(spectator_peers.size() == 1 && spectator_peers[0] == 10);
  CHECK(wanted_peers(r, 99, on).empty()); // not in the roster (voice off)
  Roster quiet = parse_roster("v=1\nroom=L3\nquiet=1\npeer=10 P 0\npeer=30 P 1\n");
  CHECK(wanted_peers(quiet, 10, on).empty());
  Settings off = def;
  off.enabled = false;
  CHECK(wanted_peers(r, 10, off).empty());
  CHECK(makes_offer(10, 30) && !makes_offer(30, 10));

  // sending: push to talk holds, open mic toggles; spectators, listen-only and quiet rooms never send
  Settings talk = def;
  talk.send = true;
  TalkInput in;
  in.update(Mode::PushToTalk, true);
  CHECK(may_transmit(talk, r, 10, in));
  in.update(Mode::PushToTalk, false);
  CHECK(!may_transmit(talk, r, 10, in));
  talk.mode = Mode::OpenMic;
  TalkInput open;
  open.update(Mode::OpenMic, true);
  open.update(Mode::OpenMic, false);
  CHECK(may_transmit(talk, r, 10, open)); // toggled on and stays on after release
  open.update(Mode::OpenMic, true);
  open.update(Mode::OpenMic, false);
  CHECK(!may_transmit(talk, r, 10, open)); // second press: off
  in.update(Mode::PushToTalk, true);
  talk.mode = Mode::PushToTalk;
  CHECK(!may_transmit(talk, r, 20, in));   // spectator
  CHECK(!may_transmit(def, r, 10, in));    // "Send my voice" off (default)
  CHECK(!may_transmit(talk, quiet, 10, in));

  // playing: spectators are never heard, muted people are never heard
  CHECK(may_play(def, r, 30, {}));
  CHECK(!may_play(def, r, 20, {}));    // spectator: refused even if a modified client sends audio
  CHECK(!may_play(def, r, 30, {30}));  // muted
  CHECK(!may_play(off, r, 30, {}));    // voice chat off
  CHECK(!may_play(def, r, 77, {}));    // not in the room

  // distance: full inside near, silent beyond far, monotonic between; battles never fade
  Attenuation a;
  CHECK(distance_gain(0, a) == 1 && distance_gain(a.near, a) == 1 && distance_gain(a.far, a) == 0);
  float prev = 1;
  for (float d = a.near; d <= a.far; d += 5) {
    float g = distance_gain(d, a);
    CHECK(g <= prev + 1e-6f);
    prev = g;
  }
  // user live tests 2026-11-16: players next to each other at full volume; clearly quieter farther away, still
  // audible across a lobby (~650 units)
  CHECK(distance_gain(100, a) == 1.0f);
  CHECK(distance_gain(240, a) > 0.3f && distance_gain(240, a) < 0.55f);
  CHECK(distance_gain(650, a) > 0.08f && distance_gain(650, a) < 0.25f);
  Listener l{{0, 0, 0}, {1, 0, 0}};
  auto centre = spatial_gain(l, {0, 0, 10}, false, true);
  CHECK(std::fabs(centre.left - centre.right) < 1e-4);
  CHECK(centre.left <= 1.0f && centre.right <= 1.0f);
  auto right = spatial_gain(l, {30, 0, 0}, false, true);
  CHECK(right.right > right.left && right.left > 0); // panned, never fully to one ear
  CHECK(right.right <= 1.0f && right.right >= 4 * right.left); // at least 12 dB louder in the near ear, never boosted
  auto left = spatial_gain(l, {-30, 0, 0}, false, true);
  CHECK(std::fabs(left.left - right.right) < 1e-5f && std::fabs(left.right - right.left) < 1e-5f); // mirror image
  auto front_right = spatial_gain(l, {30, 0, 30}, false, true);
  CHECK(front_right.right == 1.0f && front_right.left > right.left && front_right.left < 1.0f); // 45 degrees: partly
  auto far_voice = spatial_gain(l, {0, 0, 1000}, false, true);
  CHECK(far_voice.left == 0 && far_voice.right == 0);
  auto battle = spatial_gain(l, {0, 0, 1000}, true, true);
  CHECK(battle.left == 1 && battle.right == 1);
  auto disabled = spatial_gain(l, {0, 0, 1000}, false, false);
  CHECK(disabled.left == 1 && disabled.right == 1);

  // audio packets and the jitter buffer: reorder, conceal a gap, rebuffer after a talk spurt
  AudioPacket p{65534, false, {1, 2, 3}};
  auto bytes = encode_packet(p);
  auto parsed = parse_packet(bytes.data(), bytes.size());
  CHECK(parsed && parsed->sequence == 65534 && parsed->opus.size() == 3);
  uint8_t junk[4] = {0, 0, 2, 0};
  CHECK(!parse_packet(junk, 4));
  JitterBuffer jb(3);
  AudioPacket out;
  CHECK(jb.pop(out) == JitterBuffer::Result::Empty);
  for (uint16_t seq : {65535, 65534, 1}) jb.push({seq, false, {uint8_t(seq & 0xFF)}}); // 0 is lost, wraps around
  CHECK(jb.pop(out) == JitterBuffer::Result::Frame && out.sequence == 65534);
  CHECK(jb.pop(out) == JitterBuffer::Result::Frame && out.sequence == 65535);
  CHECK(jb.pop(out) == JitterBuffer::Result::Lost); // 0 missing, 1 waiting
  jb.push({2, true, {2}});
  CHECK(jb.pop(out) == JitterBuffer::Result::Frame && out.sequence == 1);
  CHECK(jb.pop(out) == JitterBuffer::Result::Frame && out.sequence == 2 && out.last);
  CHECK(jb.pop(out) == JitterBuffer::Result::Empty); // talk spurt over
  jb.push({0, false, {}}); // after a talk spurt ends, the next packet starts a new spurt (buffered, not dropped)
  CHECK(jb.buffered() == 1);

  // the talking icon: in over 0.15 s, out over 0.3 s, eased, never outside 0..255
  TalkFade fade;
  CHECK(fade.alpha() == 0);
  fade.step(true, 0); // first call: no time has passed
  CHECK(fade.alpha() == 0);
  fade.step(true, 0.075f);
  CHECK(fade.alpha() > 100 && fade.alpha() < 155);
  fade.step(true, 0.2f);
  CHECK(fade.alpha() == 255);
  fade.step(false, 0.15f);
  CHECK(fade.alpha() > 100 && fade.alpha() < 155);
  fade.step(false, 5.0f);
  CHECK(fade.alpha() == 0);
  fade.step(true, 1e9f); // a long gap (tag off screen) is one second at most
  CHECK(fade.alpha() == 255);

  int16_t loud[4] = {32767, -32767, 32767, -32767};
  CHECK(rms_level(loud, 4) > 0.99f && rms_level(loud, 0) == 0);

  std::printf(failures ? "voice_core_check: %d FAILED\n" : "voice_core_check: all passed\n", failures);
  return failures ? 1 : 0;
}
