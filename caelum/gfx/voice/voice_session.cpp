#include "voice_session.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>

#include <opus.h>
#include <rtc/rtc.hpp>

namespace caelum::voice {

namespace {
using Clock = std::chrono::steady_clock;

// "stun:host:port" / "turn:host:port?transport=udp" (Teaserv encode_config) -> libdatachannel server
std::optional<rtc::IceServer> ice_server(const IceServer& s) {
  bool turn = s.url.rfind("turn:", 0) == 0;
  std::string rest = s.url.substr(5);
  rest = rest.substr(0, rest.find('?'));
  size_t colon = rest.rfind(':');
  if (colon == std::string::npos || colon == 0) return std::nullopt;
  std::string host = rest.substr(0, colon);
  int port = std::atoi(rest.c_str() + colon + 1);
  if (port <= 0 || port > 65535) return std::nullopt;
  if (turn) {
    if (s.username.empty()) return std::nullopt;
    return rtc::IceServer(host, static_cast<uint16_t>(port), s.username, s.password, rtc::IceServer::RelayType::TurnUdp);
  }
  return rtc::IceServer(host, static_cast<uint16_t>(port));
}
} // namespace

struct Session::Peer {
  uint32_t guild_card = 0;
  std::shared_ptr<rtc::PeerConnection> pc;
  std::shared_ptr<rtc::DataChannel> channel;
  std::mutex audio;  // jitter buffer + decoder (data channel thread pushes, mixer pops)
  JitterBuffer jitter{3};
  OpusDecoder* decoder = nullptr;
  bool connected = false;
  Clock::time_point last_voice{};
  std::vector<std::pair<std::string, std::string>> early_candidates; // arrived before the remote description
  bool has_remote = false;
  ~Peer() {
    if (channel) {
      channel->resetCallbacks();
      channel->close();
    }
    if (pc) {
      pc->resetCallbacks();
      pc->close();
    }
    if (decoder) opus_decoder_destroy(decoder);
  }
};

Session::Session(ServerSend send) : send_to_server(std::move(send)) {
  int error = 0;
  OpusEncoder* enc = opus_encoder_create(SAMPLE_RATE, 1, OPUS_APPLICATION_VOIP, &error);
  if (enc) {
    opus_encoder_ctl(enc, OPUS_SET_BITRATE(24000));
    opus_encoder_ctl(enc, OPUS_SET_INBAND_FEC(1));
    opus_encoder_ctl(enc, OPUS_SET_PACKET_LOSS_PERC(10));
    opus_encoder_ctl(enc, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));
  }
  encoder = enc;
}

Session::~Session() {
  std::map<uint32_t, std::shared_ptr<Peer>> old;
  {
    std::lock_guard g(lock);
    old.swap(peer_map);
  }
  old.clear(); // closes outside the lock: libdatachannel may call back while closing
  if (encoder) opus_encoder_destroy(static_cast<OpusEncoder*>(encoder));
}

void Session::set_settings(const Settings& s) {
  std::lock_guard g(lock);
  current = s;
  reconcile();
  send_state();
}

Settings Session::settings() const {
  std::lock_guard g(lock);
  return current;
}

void Session::set_online(bool on) {
  std::lock_guard g(lock);
  if (online == on) return;
  online = on;
  if (!on) {
    config = {};
    room = {};
    sent_any = false;
    close_all();
  }
}

void Session::close_all() {
  // Peers close on their own threads' callbacks being reset; moving them out keeps the map consistent.
  peer_map.clear();
}

void Session::send_state() {
  if (!online || !config.valid) return;
  bool on = current.enabled;
  bool send = current.enabled && current.send;
  if (sent_any && on == sent_on && send == sent_send) return;
  sent_any = true;
  sent_on = on;
  sent_send = send;
  send_to_server(FLAG_STATE, encode_state(on, send));
}

void Session::on_server(unsigned flag, const uint8_t* data, size_t size) {
  std::lock_guard g(lock);
  if (flag == FLAG_CONFIG) {
    online = true;
    // game packets are padded to 4 bytes: the zeros after the text must not end up in the last relay password
    config = parse_config(std::string_view(reinterpret_cast<const char*>(data), strnlen(reinterpret_cast<const char*>(data), size)));
    sent_any = false;
    close_all(); // new ICE servers: start over
    send_state();
    return;
  }
  if (!online || !config.valid) return;
  if (flag == FLAG_ROSTER) {
    // trailing zero padding of the game packet is harmless to the line parser
    room = parse_roster(std::string_view(reinterpret_cast<const char*>(data), strnlen(reinterpret_cast<const char*>(data), size)));
    reconcile();
    return;
  }
  if (flag != FLAG_SIGNAL) return;
  auto signal = parse_signal(data, size);
  if (!signal) return;
  auto wanted = wanted_peers(room, config.self, current);
  if (std::find(wanted.begin(), wanted.end(), signal->peer) == wanted.end()) return; // not someone we talk to
  auto it = peer_map.find(signal->peer);
  std::shared_ptr<Peer> peer = it == peer_map.end() ? nullptr : it->second;
  try {
    switch (signal->kind) {
      case SignalKind::Offer:
        if (makes_offer(config.self, signal->peer)) return; // we offer to this peer, not the other way round
        if (peer) peer_map.erase(signal->peer);            // a new offer replaces an old connection
        peer = open_peer(signal->peer, false);
        peer->pc->setRemoteDescription(rtc::Description(signal->payload, "offer"));
        peer->has_remote = true;
        for (auto& [cand, mid] : peer->early_candidates) peer->pc->addRemoteCandidate(rtc::Candidate(cand, mid));
        peer->early_candidates.clear();
        break;
      case SignalKind::Answer:
        if (!peer || !makes_offer(config.self, signal->peer)) return;
        peer->pc->setRemoteDescription(rtc::Description(signal->payload, "answer"));
        peer->has_remote = true;
        for (auto& [cand, mid] : peer->early_candidates) peer->pc->addRemoteCandidate(rtc::Candidate(cand, mid));
        peer->early_candidates.clear();
        break;
      case SignalKind::Candidate: {
        if (!peer) return;
        size_t nl = signal->payload.find('\n');
        std::string mid = nl == std::string::npos ? "" : signal->payload.substr(0, nl);
        std::string cand = nl == std::string::npos ? signal->payload : signal->payload.substr(nl + 1);
        if (!peer->has_remote) {
          if (peer->early_candidates.size() < 32) peer->early_candidates.emplace_back(cand, mid);
        } else {
          peer->pc->addRemoteCandidate(rtc::Candidate(cand, mid));
        }
        break;
      }
      case SignalKind::Bye:
        if (peer) peer_map.erase(signal->peer);
        if (makes_offer(config.self, signal->peer)) reconcile(); // offer again
        break;
    }
  } catch (const std::exception&) {
    peer_map.erase(signal->peer); // malformed description or candidate: drop this connection
  }
}

std::shared_ptr<Session::Peer> Session::open_peer(uint32_t gc, bool offer) {
  auto peer = std::make_shared<Peer>();
  peer->guild_card = gc;
  int error = 0;
  peer->decoder = opus_decoder_create(SAMPLE_RATE, 1, &error);
  rtc::Configuration cfg;
  for (const auto& s : config.ice)
    if (auto server = ice_server(s)) cfg.iceServers.push_back(*server);
  if (current.relay_only) cfg.iceTransportPolicy = rtc::TransportPolicy::Relay;
  peer->pc = std::make_shared<rtc::PeerConnection>(cfg);
  std::weak_ptr<Peer> weak = peer;
  ServerSend send = send_to_server;
  peer->pc->onLocalDescription([send, gc](rtc::Description d) {
    Signal s{gc, d.typeString() == "offer" ? SignalKind::Offer : SignalKind::Answer, std::string(d)};
    send(FLAG_SIGNAL, encode_signal(s));
  });
  peer->pc->onLocalCandidate([send, gc](rtc::Candidate c) {
    Signal s{gc, SignalKind::Candidate, c.mid() + "\n" + c.candidate()};
    send(FLAG_SIGNAL, encode_signal(s));
  });
  peer->pc->onStateChange([weak](rtc::PeerConnection::State state) {
    if (auto p = weak.lock()) {
      std::lock_guard g(p->audio);
      p->connected = state == rtc::PeerConnection::State::Connected;
    }
  });
  auto attach = [this, weak](std::shared_ptr<rtc::DataChannel> dc) {
    if (auto p = weak.lock()) {
      std::lock_guard g(p->audio);
      p->channel = dc;
    }
    dc->onMessage(
        [this, weak](rtc::binary data) {
          auto p = weak.lock();
          if (!p) return;
          auto packet = parse_packet(reinterpret_cast<const uint8_t*>(data.data()), data.size());
          if (!packet) return;
          std::lock_guard g(p->audio);
          p->jitter.push(std::move(*packet));
          received++;
        },
        [](rtc::string) {});
  };
  if (offer) {
    rtc::DataChannelInit init;
    init.reliability.unordered = true;
    init.reliability.maxRetransmits = 0u;
    attach(peer->pc->createDataChannel("voice", init)); // creating it starts the offer (onLocalDescription)
  } else {
    peer->pc->onDataChannel([attach](std::shared_ptr<rtc::DataChannel> dc) { attach(dc); });
  }
  peer_map[gc] = peer;
  return peer;
}

void Session::reconcile() {
  if (!online || !config.valid) {
    close_all();
    return;
  }
  auto wanted = wanted_peers(room, config.self, current);
  for (auto it = peer_map.begin(); it != peer_map.end();) {
    if (std::find(wanted.begin(), wanted.end(), it->first) == wanted.end()) it = peer_map.erase(it);
    else ++it;
  }
  for (uint32_t gc : wanted) {
    if (!peer_map.count(gc) && makes_offer(config.self, gc)) {
      try {
        open_peer(gc, true);
      } catch (const std::exception&) {
        peer_map.erase(gc);
      }
    }
  }
}

void Session::send_frame(const int16_t* pcm, bool transmit) {
  std::vector<std::shared_ptr<rtc::DataChannel>> channels;
  AudioPacket packet;
  {
    std::lock_guard g(lock);
    transmit = transmit && may_transmit(current, room, config.self, TalkInput{true, true}) && encoder;
    if (!transmit && !was_transmitting) return;
    packet.sequence = sequence++;
    packet.last = !transmit;
    was_transmitting = transmit;
    unsigned char out[1275];
    static const int16_t silence[FRAME_SAMPLES] = {};
    int n = opus_encode(static_cast<OpusEncoder*>(encoder), transmit ? pcm : silence, FRAME_SAMPLES, out, sizeof out);
    if (n < 0) return;
    packet.opus.assign(out, out + n);
    for (auto& [gc, p] : peer_map) {
      std::lock_guard a(p->audio);
      if (p->channel && p->channel->isOpen()) channels.push_back(p->channel);
    }
  }
  auto bytes = encode_packet(packet);
  for (auto& c : channels) {
    try {
      c->send(reinterpret_cast<const std::byte*>(bytes.data()), bytes.size());
    } catch (const std::exception&) {
    }
  }
}

void Session::mix(float* stereo, const Listener& listener, const std::map<uint32_t, Vec3>& positions, bool positions_valid) {
  std::vector<std::shared_ptr<Peer>> list;
  Settings s;
  Roster r;
  std::set<uint32_t> mutes;
  {
    std::lock_guard g(lock);
    for (auto& [gc, p] : peer_map) list.push_back(p);
    s = current;
    r = room;
    mutes = muted;
  }
  int16_t pcm[FRAME_SAMPLES];
  for (auto& p : list) {
    AudioPacket packet;
    JitterBuffer::Result result;
    {
      std::lock_guard g(p->audio);
      result = p->jitter.pop(packet);
      if (result == JitterBuffer::Result::Empty || !p->decoder) continue;
      int n = result == JitterBuffer::Result::Frame
          ? opus_decode(p->decoder, packet.opus.data(), static_cast<opus_int32>(packet.opus.size()), pcm, FRAME_SAMPLES, 0)
          : opus_decode(p->decoder, nullptr, 0, pcm, FRAME_SAMPLES, 0); // packet-loss concealment
      if (n != FRAME_SAMPLES) continue;
      if (result == JitterBuffer::Result::Frame && rms_level(pcm, FRAME_SAMPLES) > 0.01f) p->last_voice = Clock::now();
    }
    // Spectators are never played, even if a modified client sends audio; muted people neither.
    if (!may_play(s, r, p->guild_card, mutes)) continue;
    StereoGain gain{1, 1};
    if (!r.battle) {
      auto it = positions.find(p->guild_card);
      if (positions_valid && it != positions.end()) gain = spatial_gain(listener, it->second, false, s.attenuation);
    }
    // 1.6: voices came out quieter than the game at "100%" (user live test); voice_engine's soft limiter keeps the sum clean
    float volume = 1.25f * s.voice_volume / 32768.0f;   /* 1.6 pushed nearby voices into the limiter (2026-11-16) */
    for (int i = 0; i < FRAME_SAMPLES; i++) {
      stereo[2 * i] += pcm[i] * volume * gain.left;
      stereo[2 * i + 1] += pcm[i] * volume * gain.right;
    }
  }
}

void Session::set_muted(uint32_t gc, bool m) {
  std::lock_guard g(lock);
  if (m) muted.insert(gc);
  else muted.erase(gc);
}

std::vector<PeerInfo> Session::peers() const {
  std::lock_guard g(lock);
  std::vector<PeerInfo> out;
  auto now = Clock::now();
  for (const auto& m : room.members) {
    if (m.guild_card == config.self) continue;
    PeerInfo info{m.guild_card, m.role, m.client_id, false, false, muted.count(m.guild_card) > 0};
    auto it = peer_map.find(m.guild_card);
    if (it != peer_map.end()) {
      std::lock_guard a(it->second->audio);
      info.connected = it->second->connected;
      info.speaking = now - it->second->last_voice < std::chrono::milliseconds(300);
    }
    out.push_back(info);
  }
  return out;
}

Roster Session::roster() const {
  std::lock_guard g(lock);
  return room;
}

uint32_t Session::self() const {
  std::lock_guard g(lock);
  return config.self;
}

bool Session::server_supported() const {
  std::lock_guard g(lock);
  return online && config.valid;
}

bool Session::active() const {
  std::lock_guard g(lock);
  return online && config.valid && current.enabled && room.valid && !room.quiet && room.find(config.self);
}

uint64_t Session::frames_received() const {
  std::lock_guard g(lock);
  return received.load();
}

} // namespace caelum::voice
