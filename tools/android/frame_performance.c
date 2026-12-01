#include "frame_performance.h"

#include <SDL.h>
#include <android/performance_hint.h>
#include <dlfcn.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>

static void *library;
static APerformanceHintSession *session;
static int (*report_duration)(APerformanceHintSession *, int64_t);
static void (*close_session)(APerformanceHintSession *);

void arcade_frame_performance_start(void)
{
    library = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
    if (!library) return;

    /* ADPF is optional. Resolve it at runtime to support older Android versions. */
    APerformanceHintManager *(*manager)(void) = dlsym(library, "APerformanceHint_getManager");
    APerformanceHintSession *(*create)(APerformanceHintManager *, const int32_t *, size_t, int64_t) =
        dlsym(library, "APerformanceHint_createSession");
    report_duration = dlsym(library, "APerformanceHint_reportActualWorkDuration");
    close_session = dlsym(library, "APerformanceHint_closeSession");

    if (manager && create && report_duration && close_session) {
        APerformanceHintManager *service = manager();
        const int32_t thread = gettid();
        /* Leave room in the 60 Hz period for presentation and scheduling. */
        if (service) session = create(service, &thread, 1, INT64_C(15000000));
    }
    if (!session) arcade_frame_performance_stop();
}

void arcade_frame_performance_report(uint64_t work_ticks, uint64_t tick_frequency)
{
    if (!session || !tick_frequency || !work_ticks) return;
    const int64_t elapsed_ns = (int64_t)((double)work_ticks * 1.0e9 / (double)tick_frequency);
    if (elapsed_ns > 0 && report_duration(session, elapsed_ns) != 0)
        arcade_frame_performance_stop();
}

void arcade_frame_performance_stop(void)
{
    if (session) close_session(session);
    if (library) dlclose(library);
    session = NULL;
    library = NULL;
}

void arcade_frame_wait_until(uint64_t deadline, uint64_t tick_frequency)
{
    if (!tick_frequency) return;
    const uint64_t spin_guard = tick_frequency * 3 / 4000;
    for (;;) {
        const uint64_t now = SDL_GetPerformanceCounter();
        if (now >= deadline) return;
        if (deadline - now <= spin_guard) break;

        /* SDL2 may use MONOTONIC_RAW. Use a relative sleep and check SDL's
         * original deadline again after a wake or an interrupt. */
        const uint64_t sleep_ns = (uint64_t)((double)(deadline - now - spin_guard) *
                                             1.0e9 / (double)tick_frequency);
        const struct timespec sleep_time = {
            (time_t)(sleep_ns / UINT64_C(1000000000)),
            (long)(sleep_ns % UINT64_C(1000000000))
        };
        if (nanosleep(&sleep_time, NULL) != 0 && errno != EINTR) break;
    }
    while (SDL_GetPerformanceCounter() < deadline) {}
}
