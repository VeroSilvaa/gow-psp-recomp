/* Quick save (Android): the whole game written to a file and put back, also in a later run of the same build.
 *
 * Suspended threads of the game live on native stacks, full of native addresses. So everything they can point to has a
 * fixed place: guest memory, the fibers' stacks, and the kernel's objects (rt_st_alloc). The runtime's own variables that
 * belong to the game stand in two sections (RT_STATE_BEGIN .. RT_STATE_END); addresses into the program itself, which is
 * loaded elsewhere every time, are moved by the difference when a state is loaded. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __ANDROID__
#define RT_STATE_BEGIN _Pragma("clang section bss=\"gow_state_bss\" data=\"gow_state_data\"")
#define RT_STATE_END _Pragma("clang section bss=\"\" data=\"\"")
#define RT_FIXED_MEM 0x2000000000ull     /* guest memory */
#define RT_FIXED_OBJ 0x2100000000ull     /* objects */
#define RT_FIXED_STACK 0x2200000000ull   /* stacks, 16 MB each */
void *rt_st_alloc(size_t n, size_t size);  /* zeroed, as calloc */
void rt_st_free(void *p);
void *rt_st_map(uint64_t at, size_t size); /* memory at that address, or elsewhere if it is taken (then no quick save) */
/* between two threads of the game, on the scheduler's stack: does what was asked for from outside */
void rt_state_poll(void);

/* from any thread */
enum { RT_STATE_SAVE = 1, RT_STATE_LOAD = 2 };
void rt_state_ask(int what, const char *path);
int rt_state_result(void);               /* 0 not yet; 1 done; <0: an error below. Taken: 0 again after it */
void rt_state_pause(int on);
enum { RT_STATE_BUSY = -1, RT_STATE_OTHER_BUILD = -2, RT_STATE_FILE = -3, RT_STATE_PLACE = -4 };

/* what the parts of the runtime do for it */
void rt_fiber_state_stacks(void (*each)(void *lo, size_t size));  /* the used part of every suspended stack */
void rt_fiber_state_drop(void);
int rt_io_state_busy(void);
int rt_mpeg_state_busy(void);
void rt_mpeg_state_drop(void);
void rt_atrac_state(int loaded);         /* 0: before a load, 1: after it */
uint64_t rt_display_state_frames(void);
void rt_display_state_loaded(uint64_t frames, double hz);
void rt_gpu_state_loaded(void);
void rt_ge_state_loaded(void);
int rt_host_state_wait(void);            /* paused: the window's events; nonzero: quit */
void rt_host_state_resume(void);
#else
#include <stdlib.h>
#define RT_STATE_BEGIN
#define RT_STATE_END
#define rt_st_alloc calloc
#define rt_st_free free
#endif
