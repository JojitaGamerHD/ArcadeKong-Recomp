#ifndef ARCADE_NATIVE_TITLE_AUDIO_H
#define ARCADE_NATIVE_TITLE_AUDIO_H

#include <stdint.h>
#include <SDL_audio.h>

void arcade_title_audio_restart(void);
const uint32_t *arcade_title_audio_update(int enabled, int volume, int show_demo);
void arcade_title_audio_stop(void);
SDL_AudioDeviceID arcade_title_audio_take_device(SDL_AudioSpec *spec);

#endif
