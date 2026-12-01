#ifndef ARCADE_ANDROID_DISPLAY_H
#define ARCADE_ANDROID_DISPLAY_H

#ifdef __cplusplus
extern "C" {
#endif

/* Request 60 or 120 Hz. Pass 0 to query the active refresh rate only. */
int arcade_android_display_rate(int requested_rate);

#ifdef __cplusplus
}
#endif

#endif
