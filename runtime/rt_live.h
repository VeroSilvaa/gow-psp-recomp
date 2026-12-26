/* Numbers and settings shared between the game's thread and the outside while the game runs: the performance overlay
 * and the menu of the Android app (rt_android.c). Everything here may be read and written from any thread. */
#ifndef RT_LIVE_H
#define RT_LIVE_H
#include <stdatomic.h>
#include <stdint.h>

typedef struct {
    /* totals since the start */
    _Atomic uint64_t frames;      /* pictures shown */
    _Atomic uint64_t work_us;     /* the game's thread at work: not asleep, not waiting for a picture to draw into */
    _Atomic uint64_t acquire_us;  /* waiting for that picture (the graphics chip or the display is behind) */
    _Atomic uint64_t gpu_us;      /* the graphics chip at work (by fences) */
    _Atomic uint64_t disc_us, movie_us, events_us, sleep_us;  /* the game's thread: reading the disc, waiting for a movie's picture, in SDL's events, ahead of time */
    _Atomic uint64_t behind_us;   /* how late pictures came because there was too much to do */
    _Atomic uint64_t dry;         /* times the sound device ran dry */
    _Atomic uint64_t pipelines;   /* pipelines made while playing (each one can be a stutter) */
    /* now */
    _Atomic int sound_ms;         /* sound waiting in the device's queue */
    _Atomic int sound_least_ms;   /* the least since the reader last stored 9999 here */
    _Atomic int rate;             /* pictures per second aimed at */
    _Atomic int scale;            /* internal resolution */
    _Atomic int renderer;         /* 0 not yet, 1 Vulkan, 2 the software renderer */
    char level[64];               /* the level the game is in (text, read without a lock: only for logs) */
    _Atomic int worst_us;         /* the longest picture since the reader last stored 0 here */
    /* asked for from outside; 0: nothing to change */
    _Atomic int want_rate;        /* pictures per second, or -1: the best this device holds (automatic) */
    _Atomic int want_scale;
    _Atomic int want_screen;      /* 1: the PSP's shape with bars, 2: the whole window with a wider view, 3: stretched over it */
    /* the controls on the screen: PSP buttons, sticks -1000..1000 */
    _Atomic uint32_t touch_buttons;
    _Atomic int touch_lx, touch_ly, touch_rx, touch_ry;
} RtLive;
extern RtLive rt_live;

#endif
