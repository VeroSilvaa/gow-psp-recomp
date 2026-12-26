/* Quick save: see rt_state.h. */
#include "rt_state.h"

#include <elf.h>
#include <link.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <zlib.h>

#include "rt_frames.h"
#include "rt_kernel.h"
#include "rt_live.h"
#include "rt_audio.h"
#include "rt_host.h"

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

extern char __start_gow_state_bss[], __stop_gow_state_bss[], __start_gow_state_data[], __stop_gow_state_data[];

/* --- memory at fixed places ------------------------------------------------------------------ */
static int g_moved;  /* a place was taken: no quick save in this run */

void *rt_st_map(uint64_t at, size_t size) {
    void *want = (void *)(uintptr_t)at;
    void *p = mmap(want, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
    if (p == want) return p;
    if (p != MAP_FAILED) munmap(p, size);  /* a kernel older than the flag takes the address as a hint */
    g_moved = 1;
    printf("[state] %llx is taken: no quick save in this run\n", (unsigned long long)at);
    p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    return p == MAP_FAILED ? NULL : p;
}

#define OBJ_ROOM (64u << 20)
#define CLASSES 24
typedef struct { uint64_t used; void *spare[CLASSES]; } Objects;  /* at the start of the room, so that it is saved with it */
static Objects *g_objects;

void *rt_st_alloc(size_t n, size_t size) {
    if (!g_objects) {
        g_objects = rt_st_map(RT_FIXED_OBJ, OBJ_ROOM);
        if (!g_objects) { fprintf(stderr, "rt: no memory for the kernel's objects\n"); exit(1); }
        g_objects->used = (sizeof(Objects) + 63) & ~63ull;
    }
    size_t need = n * size + 16;
    int k = 6;
    while (((size_t)1 << k) < need) k++;
    if (k >= CLASSES + 6) { fprintf(stderr, "rt: an object too big\n"); exit(1); }
    uint8_t *p = g_objects->spare[k - 6];
    if (p) memcpy(&g_objects->spare[k - 6], p + 16, sizeof(void *));
    else {
        if (g_objects->used + ((size_t)1 << k) > OBJ_ROOM) { fprintf(stderr, "rt: no room for the kernel's objects\n"); exit(1); }
        p = (uint8_t *)g_objects + g_objects->used;
        g_objects->used += (uint64_t)1 << k;
    }
    memset(p, 0, (size_t)1 << k);
    *(int *)p = k;
    return p + 16;
}

void rt_st_free(void *q) {
    if (!q) return;
    uint8_t *p = (uint8_t *)q - 16;
    int k = *(int *)p;
    memcpy(p + 16, &g_objects->spare[k - 6], sizeof(void *));
    g_objects->spare[k - 6] = p;
}

/* --- this program: where it is, and which build ------------------------------------------------ */
typedef struct { uint64_t lo, hi; uint8_t build[24]; } Program;

static int find_program(struct dl_phdr_info *i, size_t size, void *arg) {
    (void)size;
    Program *p = arg;
    uint64_t lo = UINT64_MAX, hi = 0, me = (uint64_t)(uintptr_t)&find_program;
    for (int k = 0; k < i->dlpi_phnum; k++) {
        const ElfW(Phdr) *h = &i->dlpi_phdr[k];
        if (h->p_type != PT_LOAD) continue;
        uint64_t a = i->dlpi_addr + h->p_vaddr;
        if (a < lo) lo = a;
        if (a + h->p_memsz > hi) hi = a + h->p_memsz;
    }
    if (me < lo || me >= hi) return 0;
    p->lo = lo;
    p->hi = hi;
    for (int k = 0; k < i->dlpi_phnum; k++) {
        const ElfW(Phdr) *h = &i->dlpi_phdr[k];
        if (h->p_type != PT_NOTE) continue;
        const uint8_t *n = (const uint8_t *)(uintptr_t)(i->dlpi_addr + h->p_vaddr), *end = n + h->p_memsz;
        while (n + 12 <= end) {
            uint32_t w[3];
            memcpy(w, n, 12);
            const uint8_t *desc = n + 12 + ((w[0] + 3) & ~3u);
            if (w[2] == 3 && w[0] == 4 && !memcmp(n + 12, "GNU", 4)) memcpy(p->build, desc, w[1] < 24 ? w[1] : 24);
            n = desc + ((w[1] + 3) & ~3u);
        }
    }
    return 1;
}

/* --- the file ---------------------------------------------------------------------------------- */
typedef struct {
    char magic[8];
    uint8_t build[24];
    char game[16];
    char level[64];       /* read by the app's window (GameActivity) at offset 48 */
    uint64_t program;     /* where the program was */
    uint64_t now;
    uint32_t blocks, zero;
} Head;
enum { K_GUEST = 1, K_BSS, K_DATA, K_OBJECTS, K_STACK };
typedef struct { uint32_t kind, raw, packed, crc; uint64_t at; } Block;  /* at: a guest or native address, or an offset */

#define PIECE (1u << 20)
static const struct { uint32_t at, size; } k_guest[] = { { 0x00010000u, 0x4000u }, { 0x04000000u, 0x200000u }, { 0x08000000u, 0x2000000u } };

static FILE *g_f;
static uint8_t *g_packed;
static int g_bad;
static uint32_t g_nblocks;

static void put(uint32_t kind, uint64_t at, const void *mem, size_t size) {
    for (size_t o = 0; o < size && !g_bad; o += PIECE) {
        size_t n = size - o < PIECE ? size - o : PIECE;
        const uint8_t *p = (const uint8_t *)mem + o;
        uLongf packed = compressBound(PIECE);
        if (compress2(g_packed, &packed, p, n, 1) != Z_OK) { g_bad = 1; return; }
        Block b = { kind, (uint32_t)n, (uint32_t)packed, (uint32_t)crc32(0, p, (uInt)n), at + o };
        if (fwrite(&b, sizeof(b), 1, g_f) != 1 || fwrite(g_packed, 1, packed, g_f) != packed) g_bad = 1;
        g_nblocks++;
    }
}
static void put_stack(void *lo, size_t size) { put(K_STACK, (uint64_t)(uintptr_t)lo, lo, size); }

static int save(const char *path) {
    if (g_moved) return RT_STATE_PLACE;
    if (rt_io_state_busy() || rt_mpeg_state_busy()) return RT_STATE_BUSY;
    char part[1100];
    snprintf(part, sizeof(part), "%s.part", path);
    g_f = fopen(part, "wb");
    if (!g_f) return RT_STATE_FILE;
    if (!g_packed) g_packed = malloc(compressBound(PIECE));
    Program me = { 0 };
    dl_iterate_phdr(find_program, &me);
    Head h = { .magic = "GOWST01", .program = me.lo, .now = k_now };
    memcpy(h.build, me.build, sizeof(h.build));
    snprintf(h.game, sizeof(h.game), "%s", RT_GAME_ID);
    memcpy(h.level, rt_live.level, sizeof(h.level) - 1);
    g_bad = fwrite(&h, sizeof(h), 1, g_f) != 1;
    g_nblocks = 0;
    for (size_t i = 0; i < sizeof(k_guest) / sizeof(k_guest[0]); i++) put(K_GUEST, k_guest[i].at, rt_ptr(k_guest[i].at), k_guest[i].size);
    put(K_BSS, 0, __start_gow_state_bss, (size_t)(__stop_gow_state_bss - __start_gow_state_bss));
    put(K_DATA, 0, __start_gow_state_data, (size_t)(__stop_gow_state_data - __start_gow_state_data));
    put(K_OBJECTS, 0, g_objects, g_objects->used);
    rt_fiber_state_stacks(put_stack);
    h.blocks = g_nblocks;
    if (fseek(g_f, 0, SEEK_SET) || fwrite(&h, sizeof(h), 1, g_f) != 1) g_bad = 1;
    if (fclose(g_f)) g_bad = 1;
    if (g_bad || rename(part, path)) { remove(part); return RT_STATE_FILE; }
    return 1;
}

/* Everything is read and checked before the first byte of the running game changes. */
static int load(const char *path) {
    if (g_moved) return RT_STATE_PLACE;
    FILE *f = fopen(path, "rb");
    if (!f) return RT_STATE_FILE;
    Program me = { 0 };
    dl_iterate_phdr(find_program, &me);
    Head h;
    int result = RT_STATE_FILE;
    Block *b = NULL;
    uint8_t **data = NULL;
    size_t bss = (size_t)(__stop_gow_state_bss - __start_gow_state_bss), var = (size_t)(__stop_gow_state_data - __start_gow_state_data);
    if (fread(&h, sizeof(h), 1, f) != 1 || memcmp(h.magic, "GOWST01", 8) || !h.blocks || h.blocks > 100000) { fclose(f); return RT_STATE_FILE; }
    if (memcmp(h.build, me.build, sizeof(h.build)) || strcmp(h.game, RT_GAME_ID)) { fclose(f); return RT_STATE_OTHER_BUILD; }
    b = calloc(h.blocks, sizeof(*b));
    data = calloc(h.blocks, sizeof(*data));
    uint8_t *packed = malloc(compressBound(PIECE));
    uint64_t span = me.hi - me.lo, moved = me.lo - h.program;
    if (!b || !data || !packed) goto out;
    for (uint32_t i = 0; i < h.blocks; i++) {
        Block *k = &b[i];
        if (fread(k, sizeof(*k), 1, f) != 1 || k->raw > PIECE || k->packed > compressBound(PIECE) || fread(packed, 1, k->packed, f) != k->packed) goto out;
        uint64_t lo = 0, room = 0;  /* where a block of this kind may go */
        switch (k->kind) {
        case K_GUEST: room = RT_ARENA_SIZE; break;
        case K_BSS: room = bss; break;
        case K_DATA: room = var; break;
        case K_OBJECTS: room = OBJ_ROOM; break;
        case K_STACK: lo = RT_FIXED_STACK; room = 1ull << 36; break;
        default: goto out;
        }
        if (k->at < lo || k->at - lo + k->raw > room) goto out;
        uLongf n = k->raw;
        data[i] = malloc(k->raw + 8);
        if (!data[i] || uncompress(data[i], &n, packed, k->packed) != Z_OK || n != k->raw || crc32(0, data[i], (uInt)n) != k->crc) goto out;
        if (k->kind != K_GUEST)
            for (size_t o = 0; o + 8 <= n; o += 8) {
                uint64_t v;
                memcpy(&v, data[i] + o, 8);
                if (v - h.program < span) { v += moved; memcpy(data[i] + o, &v, 8); }
            }
    }
    uint64_t frames = rt_display_state_frames();
    double hz = rt_display_hz();
    rt_mpeg_state_drop();
    rt_atrac_state(0);
    rt_fiber_state_drop();
    for (uint32_t i = 0; i < h.blocks; i++) {
        const Block *k = &b[i];
        uint8_t *to = k->kind == K_GUEST ? rt_ptr((uint32_t)k->at) : k->kind == K_BSS ? (uint8_t *)__start_gow_state_bss + k->at
                    : k->kind == K_DATA ? (uint8_t *)__start_gow_state_data + k->at : k->kind == K_OBJECTS ? (uint8_t *)g_objects + k->at
                    : (uint8_t *)(uintptr_t)k->at;
        memcpy(to, data[i], k->raw);
    }
    rt_atrac_state(1);
    rt_display_state_loaded(frames, hz);
    rt_ge_state_loaded();
    rt_gpu_state_loaded();
    result = 1;
out:
    for (uint32_t i = 0; data && i < h.blocks; i++) free(data[i]);
    free(data);
    free(b);
    free(packed);
    fclose(f);
    return result;
}

/* --- asked for from outside --------------------------------------------------------------------- */
static _Atomic int g_want, g_result, g_pause;
static char g_path[1024];

void rt_state_ask(int what, const char *path) {
    if (atomic_load(&g_want)) return;
    snprintf(g_path, sizeof(g_path), "%s", path);
    atomic_store(&g_result, 0);
    atomic_store(&g_want, what);
}
int rt_state_result(void) { return atomic_exchange(&g_result, 0); }
void rt_state_pause(int on) { atomic_store(&g_pause, on); }

void rt_state_poll(void) {
    if (!atomic_load_explicit(&g_want, memory_order_relaxed) && !atomic_load_explicit(&g_pause, memory_order_relaxed)) return;
    int silent = 0;
    for (;;) {
        int what = atomic_load(&g_want);
        if (what) {
            uint64_t t0 = rt_frames_host_us();
            int r = what == RT_STATE_SAVE ? save(g_path) : load(g_path);
            rt_log("[state] %s %s: %s (%d), %.0f ms, %u blocks\n", what == RT_STATE_SAVE ? "save" : "load", g_path, r == 1 ? "done" : "failed", r,
                   (rt_frames_host_us() - t0) / 1000.0, g_nblocks);
            atomic_store(&g_result, r);
            atomic_store(&g_want, 0);
        }
        if (!atomic_load(&g_pause)) break;
        if (!silent) { rt_audio_pause(1); silent = 1; }
        if (rt_host_state_wait()) break;
        usleep(10000);
    }
    if (silent) rt_audio_pause(0);
    rt_host_state_resume();
}
