#ifndef ARCADE_ANDROID_FRAME_PERFORMANCE_H
#define ARCADE_ANDROID_FRAME_PERFORMANCE_H

#include <stdint.h>

void arcade_frame_performance_start(void);
void arcade_frame_performance_report(uint64_t work_ticks, uint64_t tick_frequency);
void arcade_frame_performance_stop(void);
void arcade_frame_wait_until(uint64_t deadline, uint64_t tick_frequency);

#endif
