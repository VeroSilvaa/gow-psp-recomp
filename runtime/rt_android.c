/* The Android app's native side (android/): starts the game's program on SDL's thread, takes the controls drawn on the
 * screen and the settings changed while playing, writes the log, and measures what the overlay shows.
 *
 * Once a second: pictures per second, the processor by thread, the graphics chip (by fences, rt_gpu.c), memory, sound,
 * and what holds the game back ("gargalo"), as a text for the overlay, a line in the log and a row of a CSV file. */
#define _GNU_SOURCE  /* cpu_set_t */
#include <SDL3/SDL.h>
#include <android/log.h>
#include <dirent.h>
#include <jni.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <sys/system_properties.h>

#include "psp_rt.h"
#include "rt_gpu.h"
#include "rt_live.h"
#include "rt_state.h"

int gow_main(int argc, char **argv);  /* rt_main.c */

static char g_text[512];
static pthread_mutex_t g_text_lock = PTHREAD_MUTEX_INITIALIZER;
static _Atomic int g_graphics_kb = -1, g_thermal = -1, g_battery = -1, g_auto_shown;
static int g_game_tid;
static char g_csv_path[512];

/* --- log: stdout and stderr go to the file and to logcat --------------------------------- */
static FILE *g_log;
static int g_log_fd;
static void *log_main(void *arg) {
    (void)arg;
    pthread_setname_np(pthread_self(), "gow log");
    FILE *in = fdopen(g_log_fd, "r");
    char line[1024];
    while (in && fgets(line, sizeof(line), in)) {
        if (g_log) { fputs(line, g_log); fflush(g_log); }
        __android_log_write(ANDROID_LOG_INFO, "GoWPSP", line);
    }
    return NULL;
}
static void start_log(const char *path) {
    char old[600];
    snprintf(old, sizeof(old), "%s.old", path);
    rename(path, old);  /* the run before stays readable: a crash is reported after the fact */
    g_log = fopen(path, "w");
    int p[2];
    if (pipe(p)) return;
    setvbuf(stdout, NULL, _IOLBF, 1024);
    setvbuf(stderr, NULL, _IOLBF, 1024);
    dup2(p[1], 1);
    dup2(p[1], 2);
    close(p[1]);
    g_log_fd = p[0];
    pthread_t t;
    pthread_create(&t, NULL, log_main, NULL);
}

static int read_text(const char *path, char *buf, size_t size) {
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    size_t n = fread(buf, 1, size - 1, f);
    buf[n] = 0;
    fclose(f);
    return n > 0;
}

/* --- cores ---------------------------------------------------------------------------------
 * The game's code runs on one thread; on the small cores it takes two to three times as long. */
static void prefer_fast_cores(int tid) {
    long n = sysconf(_SC_NPROCESSORS_CONF), cap[64], top = 0, low = 1L << 40;
    char path[128], text[64];
    if (n > 64) n = 64;
    for (long i = 0; i < n; i++) {
        cap[i] = 0;
        snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%ld/cpu_capacity", i);
        if (!read_text(path, text, sizeof(text))) {
            snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%ld/cpufreq/cpuinfo_max_freq", i);
            if (!read_text(path, text, sizeof(text))) { printf("[android] cores unknown: Android places the game's thread\n"); return; }
        }
        cap[i] = atol(text);
        if (cap[i] > top) top = cap[i];
        if (cap[i] < low) low = cap[i];
    }
    if (top <= low) { printf("[android] all cores alike\n"); return; }
    cpu_set_t set;
    CPU_ZERO(&set);
    int used = 0;
    for (long i = 0; i < n; i++) if (cap[i] * 10 >= top * 6) { CPU_SET(i, &set); used++; }  /* big and middle cores */
    int ok = used > 0 && !sched_setaffinity(tid, sizeof(set), &set);
    printf("[android] game's thread on the %d fast cores of %ld: %s\n", used, n, ok ? "yes" : "refused");
}

/* --- measuring ------------------------------------------------------------------------------ */
enum { T_GAME, T_SOUND, T_DRIVER, T_OTHER, T_ALL };
typedef struct { int tid; uint64_t ticks; } Seen;
static Seen g_seen[256];
static int g_nseen;

static void thread_loads(double seconds, double load[T_ALL]) {
    static Seen now[256];
    int n = 0;
    memset(load, 0, sizeof(double) * T_ALL);
    DIR *d = opendir("/proc/self/task");
    if (!d) return;
    double tick = 100.0 / (double)sysconf(_SC_CLK_TCK) / seconds;
    for (struct dirent *e; (e = readdir(d)) && n < 256;) {
        int tid = atoi(e->d_name);
        char path[64], text[512];
        if (tid <= 0) continue;
        snprintf(path, sizeof(path), "/proc/self/task/%d/stat", tid);
        if (!read_text(path, text, sizeof(text))) continue;
        char *open = strchr(text, '('), *end = strrchr(text, ')');
        unsigned long long ut = 0, st = 0;
        if (!open || !end || sscanf(end + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu", &ut, &st) != 2) continue;
        *end = 0;
        uint64_t before = 0;
        for (int i = 0; i < g_nseen; i++) if (g_seen[i].tid == tid) before = g_seen[i].ticks;
        now[n].tid = tid;
        now[n++].ticks = ut + st;
        const char *name = open + 1;
        int who = tid == g_game_tid ? T_GAME
                : strstr(name, "udio") || strstr(name, "AAudio") ? T_SOUND
                : strstr(name, "mali") || strstr(name, "gow gpu") || strstr(name, "vk") || strstr(name, "Vulkan") ? T_DRIVER : T_OTHER;
        load[who] += (double)(ut + st - before) * tick;
    }
    closedir(d);
    memcpy(g_seen, now, sizeof(Seen) * (size_t)n);
    g_nseen = n;
}

static double status_mb(const char *file, const char *key) {
    char text[4096];
    char *at = read_text(file, text, sizeof(text)) ? strstr(text, key) : NULL;
    return at ? strtod(at + strlen(key), NULL) / 1024.0 : -1.0;
}

static uint64_t mono_us(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000 + (uint64_t)t.tv_nsec / 1000;
}

/* logs/gargalos.csv: one line for every second in which something held the game back, kept from one session to the next
 * so that a slow spot met while playing can be found again later (level, picture, settings, every measure). Past
 * HELD_MAX bytes the file becomes gargalos_antigo.csv and a new one begins: two files at most. */
#define HELD_MAX (1024 * 1024)
static char g_held_path[512];
static FILE *held_open(void) {
    if (!g_held_path[0]) return NULL;
    FILE *f = fopen(g_held_path, "a");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    if (ftell(f) > HELD_MAX) {
        char old[560];
        snprintf(old, sizeof(old), "%.*s_antigo.csv", (int)(strlen(g_held_path) - 4), g_held_path);
        fclose(f);
        rename(g_held_path, old);
        if (!(f = fopen(g_held_path, "a"))) return NULL;
        fseek(f, 0, SEEK_END);
    }
    if (ftell(f) == 0)
        fprintf(f, "data_hora,jogo,aparelho,fase,tempo_s,quadro,gargalo,anterior,fps,alvo,automatico,escala,tela,msaa,renderizador,cpu_quadro_ms,"
                   "gpu_quadro_ms,pior_quadro_ms,gpu_pct,gpu_mhz,cpu_jogo_pct,cpu_som_pct,cpu_driver_pct,cpu_outros_pct,ram_mb,livre_mb,"
                   "graficos_mb,som_min_ms,som_falhas,atraso_ms,pipelines,termico,bateria_c\n");
    return f;
}

static void *perf_main(void *arg) {
    (void)arg;
    pthread_setname_np(pthread_self(), "gow perf");
    FILE *csv = g_csv_path[0] ? fopen(g_csv_path, "w") : NULL;
    if (csv) fprintf(csv, "tempo_s,fps,alvo,escala,cpu_quadro_ms,gpu_quadro_ms,pior_quadro_ms,gpu_pct,cpu_jogo_pct,cpu_som_pct,cpu_driver_pct,"
                          "cpu_outros_pct,ram_mb,graficos_mb,som_min_ms,som_falhas,atraso_ms,pipelines,termico,bateria_c,gargalo\n");
    uint64_t start = mono_us(), last = start, f0 = 0, w0 = 0, g0 = 0, b0 = 0, d0 = 0, p0 = 0;
    double load[T_ALL];
    char model[PROP_VALUE_MAX] = "", before[16] = "inicio";
    __system_property_get("ro.product.model", model);
    thread_loads(1.0, load);
    uint64_t in0[5] = { 0 };
    for (;;) {
        usleep(1000000);
        uint64_t now = mono_us();
        double sec = (double)(now - last) / 1e6;
        last = now;
        uint64_t f = atomic_load(&rt_live.frames), w = atomic_load(&rt_live.work_us), g = atomic_load(&rt_live.gpu_us);
        uint64_t b = atomic_load(&rt_live.behind_us), d = atomic_load(&rt_live.dry), p = atomic_load(&rt_live.pipelines);
        double n = (double)(f - f0), fps = n / sec, cpu = n > 0 ? (double)(w - w0) / 1000.0 / n : 0, gpu = n > 0 ? (double)(g - g0) / 1000.0 / n : 0;
        double gpct = (double)(g - g0) / 1e4 / sec, late = (double)(b - b0) / 1000.0;
        int dry = (int)(d - d0), pipes = (int)(p - p0);
        f0 = f; w0 = w; g0 = g; b0 = b; d0 = d; p0 = p;
        if (gpct > 100) gpct = 100;
        thread_loads(sec, load);
        int worst = atomic_exchange(&rt_live.worst_us, 0), least = atomic_exchange(&rt_live.sound_least_ms, 9999);
        if (least == 9999) least = atomic_load(&rt_live.sound_ms);
        int rate = atomic_load(&rt_live.rate), scale = atomic_load(&rt_live.scale), hot = atomic_load(&g_thermal);
        double ram = status_mb("/proc/self/status", "VmRSS:"), freemb = status_mb("/proc/meminfo", "MemAvailable:");
        double bat = atomic_load(&g_battery) / 10.0, gfx = atomic_load(&g_graphics_kb) / 1024.0;
        /* what held the game back: it lost time against the clock, or the sound ran dry */
        const char *held = "nenhum";
        if (n < 1) held = "parado";
        else if (late > 20.0 * sec)
            held = gpct >= 85 ? "GPU" : load[T_GAME] >= 80 ? "CPU-jogo" : pipes ? "pipelines" : gpu > cpu ? "GPU-provavel" : "misto";
        else if (dry) held = "som";
        char text[512];
        snprintf(text, sizeof(text),
                 "%.1f fps  alvo %d%s  %dx\nquadro: CPU %.1f  GPU %.1f  pior %.0f ms\nCPU jogo %.0f%%  som %.0f%%  outros %.0f%%\nGPU %.0f%%%s\n"
                 "RAM %.0f MB  livre %.0f MB\nsom %d ms  falhas %d\ngargalo: %s%s",
                 fps, rate, atomic_load(&g_auto_shown) ? " (auto)" : "", scale, cpu, gpu, worst / 1000.0, load[T_GAME], load[T_SOUND],
                 load[T_DRIVER] + load[T_OTHER], gpct, atomic_load(&rt_live.renderer) == 2 ? " (desenho por software)" : "", ram, freemb, least, dry, held,
                 hot >= 2 ? "  QUENTE" : "");
        pthread_mutex_lock(&g_text_lock);
        memcpy(g_text, text, sizeof(g_text));
        pthread_mutex_unlock(&g_text_lock);
        uint64_t in[5] = { atomic_load(&rt_live.disc_us), atomic_load(&rt_live.movie_us), atomic_load(&rt_live.events_us), atomic_load(&rt_live.acquire_us),
                           atomic_load(&rt_live.sleep_us) };
        if (g_csv_path[0]) printf("[esperas] disco %.0f ms, filme %.0f, eventos %.0f, tela %.0f, adiantado %.0f\n", (in[0] - in0[0]) / 1e3, (in[1] - in0[1]) / 1e3,
                                  (in[2] - in0[2]) / 1e3, (in[3] - in0[3]) / 1e3, (in[4] - in0[4]) / 1e3);
        memcpy(in0, in, sizeof(in));
        if (g_csv_path[0]) printf("[perf1s] %.1f fps alvo %d, %dx, CPU %.1f ms, GPU %.1f ms (%.0f%%), pior %.0f ms, jogo %.0f%%, som min %d ms falhas %d, atraso %.0f ms, pipelines %d, gargalo %s\n",
               fps, rate, scale, cpu, gpu, gpct, worst / 1000.0, load[T_GAME], least, dry, late, pipes, held);
        if (csv) {
            fprintf(csv, "%.1f,%.1f,%d,%d,%.2f,%.2f,%.1f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%d,%d,%.0f,%d,%d,%.1f,%s\n", (double)(now - start) / 1e6, fps,
                    rate, scale, cpu, gpu, worst / 1000.0, gpct, load[T_GAME], load[T_SOUND], load[T_DRIVER], load[T_OTHER], ram, gfx, least, dry, late,
                    pipes, hot, bat, held);
            fflush(csv);
        }
        /* no picture and an idle game is a pause, not a bottleneck */
        if (strcmp(held, "nenhum") && !(n < 1 && load[T_GAME] < 20)) {
            FILE *h = held_open();
            if (h) {
                char when[32], clock[32], level[64];
                time_t t = time(NULL);
                struct tm tm;
                strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", localtime_r(&t, &tm));
                memcpy(level, rt_live.level, sizeof(level));
                level[sizeof(level) - 1] = 0;
                long mhz = read_text("/sys/kernel/gpu/gpu_clock", clock, sizeof(clock)) ? atol(clock) / 1000 : -1;
                fprintf(h, "%s,%s,%s,%s,%.1f,%llu,%s,%s,%.1f,%d,%d,%d,%s,%d,%s,%.2f,%.2f,%.1f,%.0f,%ld,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%d,%d,%.0f,%d,%d,%.1f\n",
                        when, RT_GAME_ID, model, level, (double)(now - start) / 1e6, (unsigned long long)f, held, before, fps, rate,
                        atomic_load(&g_auto_shown), scale, rt_gpu_opt.stretch ? "esticada" : rt_gpu_opt.aspect > 0 ? "cheia" : "original",
                        rt_gpu_opt.msaa, atomic_load(&rt_live.renderer) == 2 ? "software" : "vulkan", cpu, gpu, worst / 1000.0, gpct, mhz,
                        load[T_GAME], load[T_SOUND], load[T_DRIVER], load[T_OTHER], ram, freemb, gfx, least, dry, late, pipes, hot, bat);
                fclose(h);
            }
        }
        snprintf(before, sizeof(before), "%s", held);
    }
    return NULL;
}

/* --- start: argv[1] is the log file, argv[2] the CSV file ("" none), the rest rt_main.c's options --------- */
__attribute__((visibility("default"))) int SDL_main(int argc, char **argv) {
    if (argc < 3) return 2;
    if (argv[1][0]) start_log(argv[1]);  /* "": no records at all, as in the published version */
    snprintf(g_csv_path, sizeof(g_csv_path), "%s", argv[2]);
    const char *cut = strrchr(argv[1], '/');
    if (cut) snprintf(g_held_path, sizeof(g_held_path), "%.*s/gargalos.csv", (int)(cut - argv[1]), argv[1]);
    printf("[android] args:");
    for (int i = 3; i < argc; i++) printf(" %s", argv[i]);
    printf("\n");
    for (int i = 3; i + 1 < argc; i++) if (!strcmp(argv[i], "--fps")) atomic_store(&g_auto_shown, !strcmp(argv[i + 1], "auto"));
    atomic_store(&rt_live.sound_least_ms, 9999);
    g_game_tid = gettid();
    pthread_t t;
    pthread_create(&t, NULL, perf_main, NULL);  /* before the affinity: a new thread takes its maker's */
    pthread_detach(t);
    prefer_fast_cores(g_game_tid);
    argv[2] = argv[0];
    int r = gow_main(argc - 2, argv + 2);
    printf("[android] the game returned %d\n", r);
    usleep(100000);  /* the log's thread writes the last lines */
    return r;
}

/* --- called from Java ------------------------------------------------------------------------- */
#define JAVA(name) JNIEXPORT JNICALL Java_com_gowpsp_android_GameActivity_##name
static int axis(jfloat v) { return v < -1 ? -1000 : v > 1 ? 1000 : (int)(v * 1000); }

/* quick save: what 1 saves, 2 loads; the result comes from nativeStateResult (0: not yet) */
void JAVA(nativeState)(JNIEnv *env, jclass c, jint what, jstring path) {
    (void)c;
    const char *p = (*env)->GetStringUTFChars(env, path, NULL);
    if (!p) return;
    rt_state_ask(what, p);
    (*env)->ReleaseStringUTFChars(env, path, p);
}
jint JAVA(nativeStateResult)(JNIEnv *env, jclass c) { (void)env; (void)c; return rt_state_result(); }
void JAVA(nativePause)(JNIEnv *env, jclass c, jboolean on) { (void)env; (void)c; rt_state_pause(on); }

void JAVA(nativeTouch)(JNIEnv *env, jclass c, jint buttons, jfloat lx, jfloat ly, jfloat rx, jfloat ry) {
    (void)env; (void)c;
    atomic_store(&rt_live.touch_buttons, (uint32_t)buttons);
    atomic_store(&rt_live.touch_lx, axis(lx));
    atomic_store(&rt_live.touch_ly, axis(ly));
    atomic_store(&rt_live.touch_rx, axis(rx));
    atomic_store(&rt_live.touch_ry, axis(ry));
}
jint JAVA(nativeRenderer)(JNIEnv *env, jclass c) { (void)env; (void)c; return atomic_load(&rt_live.renderer); }
jstring JAVA(nativePerfText)(JNIEnv *env, jclass c) {
    (void)c;
    char text[512];
    pthread_mutex_lock(&g_text_lock);
    memcpy(text, g_text, sizeof(text));
    pthread_mutex_unlock(&g_text_lock);
    return (*env)->NewStringUTF(env, text);
}
/* fps: pictures per second, 0 automatic; screen: 0 the PSP's shape, 1 full with a wider view, 2 stretched */
void JAVA(nativeVideo)(JNIEnv *env, jclass c, jint scale, jint fps, jint screen) {
    (void)env; (void)c;
    atomic_store(&rt_live.want_screen, screen + 1);
    if (scale > 0) atomic_store(&rt_live.want_scale, scale);
    atomic_store(&g_auto_shown, fps == 0);
    atomic_store(&rt_live.want_rate, fps == 0 ? -1 : fps);
}
void JAVA(nativeDevice)(JNIEnv *env, jclass c, jint graphics_kb, jint thermal, jint battery) {
    (void)env; (void)c;
    atomic_store(&g_graphics_kb, graphics_kb);
    atomic_store(&g_thermal, thermal);
    atomic_store(&g_battery, battery);
}
