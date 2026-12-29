/* (longshot) The controller speaker on the PS5: the game's mixer (host/nn_audio.c) hands the sounds of the routes sent there (host/audio_source.c) to
   hos_pad_speaker_write, mono at 48 kHz, and host/pad_speaker.c plays them through the console's port for the controller's speaker. */
#pragma once
#include <stdint.h>

enum { HOS_PAD_SPEAKER_RATE = 48000 };
enum { HOS_PAD_SPEAKER_OFF = 0, HOS_PAD_SPEAKER_ONLY = 1, HOS_PAD_SPEAKER_BOTH = 2 };
enum { HOS_PAD_HEADPHONES_OFF = 0, HOS_PAD_HEADPHONES_SOUNDS = 1, HOS_PAD_HEADPHONES_ALL = 2 };

int hos_pad_speaker_active(void);                          /* 1 while the pad speaker port is open */
int hos_pad_speaker_mode(int route);                       /* HOS_PAD_SPEAKER_* for a route */
int hos_pad_speaker_route_rumble(int route);               /* the pad's vibration while its sounds play there, percent */
void hos_pad_speaker_write(const float *mono, int frames); /* the mixer thread: 48 kHz samples, -1 to 1 */
int hos_pad_speaker_tv_delay(void);                        /* samples the TV's Controller + TV copy is held back */
int hos_pad_speaker_headphones_all(void);                  /* 0 on PS5 (the console's pad port handles the speaker) */
void hos_pad_speaker_write_stereo(const int16_t *pcm, int frames, int channels);
void hos_pad_speaker_quiet_seen(int percent);
int hos_pad_speaker_rumble_percent(void);
void hos_pad_speaker_shutdown(void);
int hos_pad_speaker_row(void);                             /* the menu's Controller speaker: 0 off, 1 the controller, 2 the TV too */
