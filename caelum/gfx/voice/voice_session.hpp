// Caelum voice chat: the peer mesh of one player (pso_ep3_caelum_voice_chat.md).
//
// Takes the server's voice messages (config, roster, relayed signals), keeps one libdatachannel peer connection per
// wanted peer (voice_core::wanted_peers), sends Opus frames over an unordered, no-retransmit data channel and decodes
// what arrives into per-peer jitter buffers. No audio devices: voice_engine feeds 20 ms microphone frames in and pulls
// the mixed stereo voice out. tools/voice_loopback_check.cpp runs two sessions against each other.
#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "voice_core.hpp"

namespace caelum::voice {

struct PeerInfo {
  uint32_t guild_card = 0;
  char role = 'P';
  uint8_t client_id = 0;
  bool connected = false;
  bool speaking = false; // a voice frame played within the last 300 ms
  bool muted = false;
};

class Session {
public:
  // Called (from any thread) with a message for the game server: F2 flag + payload.
  using ServerSend = std::function<void(unsigned flag, std::vector<uint8_t> payload)>;
  explicit Session(ServerSend send);
  ~Session();
  Session(const Session&) = delete;
  Session& operator=(const Session&) = delete;

  void set_settings(const Settings& settings);
  Settings settings() const;
  void set_online(bool online); // leaving the server ends every connection
  void on_server(unsigned flag, const uint8_t* data, size_t size);

  // One 20 ms mono frame (960 samples, 48 kHz) from the microphone, already cleaned up. Sent to every connected peer
  // when `transmit`; the frame after a transmitting stretch carries the end-of-spurt mark.
  void send_frame(const int16_t* pcm, bool transmit);
  // Adds 20 ms of every audible peer into `stereo` (960 interleaved L/R float pairs), with distance and pan.
  // `positions`: room members' positions by Guild Card (lobby/city); ignored in battles.
  void mix(float* stereo, const Listener& listener, const std::map<uint32_t, Vec3>& positions, bool positions_valid);

  void set_muted(uint32_t guild_card, bool muted);
  std::vector<PeerInfo> peers() const;
  Roster roster() const;
  uint32_t self() const;
  bool active() const; // online, voice on, in a room with voice
  // Online on a server that supports voice chat: it sent its voice configuration (F2 0x10) on this connection
  bool server_supported() const;
  uint64_t frames_received() const;

private:
  struct Peer;
  void reconcile();                 // with the lock held
  void send_state();                // with the lock held
  std::shared_ptr<Peer> open_peer(uint32_t guild_card, bool offer); // with the lock held
  void close_all();                 // with the lock held

  mutable std::mutex lock;
  ServerSend send_to_server;
  Settings current;
  ServerConfig config;
  Roster room;
  std::set<uint32_t> muted;
  std::map<uint32_t, std::shared_ptr<Peer>> peer_map;
  bool online = false;
  bool sent_on = false, sent_send = false, sent_any = false;
  uint16_t sequence = 0;
  bool was_transmitting = false;
  void* encoder = nullptr; // OpusEncoder
  std::atomic<uint64_t> received{0};
};

} // namespace caelum::voice
