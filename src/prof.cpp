#include "prof.h"
#ifdef SYMBIAN_BUILD
#include <e32std.h>
#include <hal.h>
#else
#include <time.h>
#endif

void npsx_log(const char* fmt, ...);

static unsigned g_hz = 0;
static bool g_up = true;
static unsigned long long g_sum[PROF_N];
static unsigned g_cnt[PROF_N];
static unsigned g_frames = 0, g_start = 0, g_last = 0;

static unsigned ticks() {
#ifdef SYMBIAN_BUILD
    if (!g_hz) {
        TInt hz = 0, up = 1;
        HAL::Get(HAL::EFastCounterFrequency, hz);
        HAL::Get(HAL::EFastCounterCountsUp, up);
        g_hz = hz > 0 ? (unsigned)hz : 1000000u;
        g_up = up != 0;
    }
    const unsigned t = User::FastCounter();
    return g_up ? t : 0u - t;
#else
    g_hz = 1000000u;
    timespec s; clock_gettime(CLOCK_MONOTONIC, &s);
    return (unsigned)(s.tv_sec * 1000000u + s.tv_nsec / 1000);
#endif
}

extern "C" unsigned npsx_prof_enter(void) { return ticks(); }
extern "C" void npsx_prof_add(int id, unsigned t0) {
    if (id < 0 || id >= PROF_N) return;
    g_sum[id] += ticks() - t0;
    ++g_cnt[id];
}

// Dipakai patch core (__attribute__((cleanup))): id 1 = GPU, 2 = SPU
struct npsx_prof_mark { int id; unsigned t0; };
extern "C" void npsx_prof_leave(struct npsx_prof_mark* m) { npsx_prof_add(m->id, m->t0); }

static unsigned g_vw = 0, g_vh = 0, g_vn = 0, g_vnull = 0;
void npsx_prof_video(const void* d, unsigned w, unsigned h) {
    if (!d) { ++g_vnull; return; }
    ++g_vn; g_vw = w; g_vh = h;
}

static void reset(unsigned now) {
    g_vn = g_vnull = 0;
    for (int i = 0; i < PROF_N; ++i) { g_sum[i] = 0; g_cnt[i] = 0; }
    g_frames = 0; g_start = now;
}

// ms x 10 per frame emulasi (tanpa printf float)
static int per(unsigned long long t) { return (int)(t * 10000ull / g_hz / g_frames); }
#define F(v) (v) / 10, (v) % 10

void npsx_prof_frame() {
    const unsigned now = ticks();
    if (!g_start || now - g_last > g_hz / 2) { reset(now); g_last = now; return; }   // baru mulai / habis jeda menu
    g_last = now;
    if (++g_frames < 120) return;
    const int wall = per(now - g_start), run = per(g_sum[PROF_RUN]);
    const int gpu = per(g_sum[PROF_GPU]), spu = per(g_sum[PROF_SPU]);
    const int vid = per(g_sum[PROF_VIDEO]), aud = per(g_sum[PROF_AUDIO]);
    const int draw = per(g_sum[PROF_DRAW]), swap = per(g_sum[PROF_SWAP]);
    int cpu = run - gpu - spu - vid - aud; if (cpu < 0) cpu = 0;
    int rest = wall - run - draw - swap; if (rest < 0) rest = 0;
    npsx_log("PROF ms/frame: total=%d.%d | cpu=%d.%d gpu=%d.%d spu=%d.%d konversi=%d.%d audio=%d.%d | tampil=%d.%d swap=%d.%d sisa=%d.%d | gambar=%u/120 panggilanGPU=%u timer=%uHz video=%ux%u salin=%u kosong=%u",
             F(wall), F(cpu), F(gpu), F(spu), F(vid), F(aud), F(draw), F(swap), F(rest),
             g_cnt[PROF_DRAW], g_cnt[PROF_GPU], g_hz, g_vw, g_vh, g_vn, g_vnull);
    reset(now);
}
