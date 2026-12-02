/* Caelum voice chat: the C interface of the voice engine inside pso_gfx (pso_ep3_caelum_voice_chat.md).
 * Game thread (host, through pso_gfx.h exports): server messages in, messages for the server out, positions.
 * Render thread (overlay / launcher): settings, devices, the people in the room, mute. */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif

typedef struct PsoVoicePeer {
  unsigned guild_card;
  unsigned char client_id; /* lobby slot: names come from the game's member table */
  unsigned char spectator; /* listens only */
  unsigned char connected;
  unsigned char speaking;
  unsigned char muted;
} PsoVoicePeer;

/* The launcher's settings store and the Voice Chat input binding (pso_launcher.cpp registers them at start-up;
 * without them settings live in memory and the key is V). */
typedef const char* (*pso_voice_cfg_get_fn)(const char* key);
typedef void (*pso_voice_cfg_set_fn)(const char* key, const char* value);
typedef int (*pso_voice_int_fn)(void);
void pso_voice_set_host(pso_voice_cfg_get_fn get, pso_voice_cfg_set_fn set_and_save, pso_voice_int_fn scancode,
                        pso_voice_int_fn gamepad_button);
int pso_voice_key_scancode(void);  /* SDL scancode of the Voice Chat key */
int pso_voice_key_button(void);    /* SDL gamepad button, -1 none */

void pso_voice_start(void);
void pso_voice_stop(void);

/* F2 flags 0x10 config, 0x12 roster, 0x13 signal from the server; online 0 when leaving the server */
void pso_voice_server(unsigned flag, const void* data, unsigned size);
void pso_voice_online(int online);
/* next message for the server (F2 flag + payload); 0 when none */
unsigned pso_voice_take(unsigned* flag, void* out, unsigned cap);

void pso_voice_set_talk_key(int down);
/* the game's sound as it goes to the speakers (48 kHz stereo 16-bit), for echo cancellation; any thread */
void pso_voice_played(const short* stereo, unsigned frames);
/* listener6: position xyz, camera right xyz; player positions by lobby slot (client id); valid = in a field */
void pso_voice_set_positions(const float* listener6, const unsigned* slots, const float* xyz, const char* names24,
                             unsigned count, int valid);
/* the character name of a lobby slot (UTF-8; "" when unknown) */
void pso_voice_slot_name(unsigned slot, char* out, unsigned cap);

/* settings: enabled, send, open_mic, relay_only, attenuation, echo_cancel (0/1); voice_volume, mic_volume (0..200 percent) */
int pso_voice_get(const char* key);
void pso_voice_set(const char* key, int value);
unsigned pso_voice_devices(int input, char* out, unsigned cap); /* newline-separated names */
void pso_voice_device_name(int input, char* out, unsigned cap);  /* "" = system default */
void pso_voice_set_device(int input, const char* name);
void pso_voice_mic_test(int on);
float pso_voice_mic_level(void);
int pso_voice_transmitting(void);
int pso_voice_room_state(void); /* 1 active, 0 none, -1 quiet lobby */
/* 1 while online on a server that supports voice chat (it sent its voice configuration); 0 offline or otherwise */
int pso_voice_server_supported(void);
int pso_voice_is_spectator(void);
unsigned pso_voice_peers(PsoVoicePeer* out, unsigned cap);
void pso_voice_mute(unsigned guild_card, int muted);
/* the talking icon over a lobby name tag: 0..255 (fading) for lobby slot `slot` */
int pso_voice_talk_alpha(unsigned slot);

#ifdef __cplusplus
}
#endif
