#ifndef KONG_AUDIO_H
#define KONG_AUDIO_H

#include <stdint.h>

/* Only consulted by the verified cartridge's native sound driver. */
uint8_t kong_audio_background_request(uint8_t request);

#endif
