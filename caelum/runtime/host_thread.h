/* host_thread.h - the few OS services of the render thread (host_gfx.c, main.c), for Windows and POSIX/Linux:
 * an auto-reset event, a thread with a large stack, and guest RAM with write tracking (Windows MEM_WRITE_WATCH;
 * elsewhere there is no tracking and the caller copies all of RAM, which gives the same result). Header-only. */
#ifndef HOST_THREAD_H
#define HOST_THREAD_H

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* Flags that publish data to another thread (the render hand-over, the audio ring): a release store after the
 * data is written, an acquire load before it is read. x86 orders plain moves this way anyway (these compile to the
 * same instructions there); arm64 does not (ldar / stlr). GCC builtins: the runtime is built with GCC (MinGW / Linux).
 * pso_ep3_linux_arm64_plan.md R5. */
#define HT_LOAD_ACQ(p) __atomic_load_n((p), __ATOMIC_ACQUIRE)
#define HT_STORE_REL(p, v) __atomic_store_n((p), (v), __ATOMIC_RELEASE)

#ifdef _WIN32
#include <windows.h>
typedef HANDLE ht_event;
static inline int ht_event_init(ht_event* e) { *e = CreateEventA(NULL, FALSE, FALSE, NULL); return *e != NULL; }
static inline void ht_event_set(ht_event* e) { SetEvent(*e); }
/* 1 = signalled (and reset), 0 = timed out; ms < 0 waits forever */
static inline int ht_event_wait(ht_event* e, int ms) {
    return WaitForSingleObject(*e, ms < 0 ? INFINITE : (DWORD)ms) == WAIT_OBJECT_0;
}
typedef HANDLE ht_thread;
typedef struct { int (*fn)(void*); void* arg; } ht_start_;
static DWORD WINAPI ht_trampoline_(LPVOID p) { ht_start_ s = *(ht_start_*)p; free(p); s.fn(s.arg); return 0; }
static inline int ht_thread_start(ht_thread* t, int (*fn)(void*), void* arg, size_t stack) {
    ht_start_* s = (ht_start_*)malloc(sizeof *s);
    if (!s) return 0;
    s->fn = fn; s->arg = arg;
    *t = CreateThread(NULL, stack, ht_trampoline_, s, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!*t) free(s);
    return *t != NULL;
}
static inline void ht_thread_join(ht_thread* t) { WaitForSingleObject(*t, INFINITE); CloseHandle(*t); }
static inline unsigned long long ht_ticks_ms(void) { return GetTickCount64(); }
static inline void ht_sleep_ms(unsigned ms) { Sleep(ms); }
/* A render-thread-owned timer. Waiting also wakes for posted game/UI work. */
typedef HANDLE ht_timer;
static inline void ht_timer_init(ht_timer* timer) {
    *timer=CreateWaitableTimerExW(NULL,NULL,0x00000002u,TIMER_ALL_ACCESS); /* high resolution */
    if(!*timer)*timer=CreateWaitableTimerExW(NULL,NULL,0,TIMER_ALL_ACCESS);
}
static inline int ht_timer_wait(ht_timer* timer,ht_event* event,unsigned us) {
    if(*timer){
        LARGE_INTEGER due;due.QuadPart=-(LONGLONG)(us?us:1)*10;
        if(SetWaitableTimer(*timer,&due,0,NULL,NULL,FALSE)){
            HANDLE handles[2]={*event,*timer};
            return WaitForMultipleObjects(2,handles,FALSE,INFINITE)==WAIT_OBJECT_0;
        }
    }
    return ht_event_wait(event,(int)((us+999)/1000));
}
static inline void ht_timer_destroy(ht_timer* timer) { if(*timer)CloseHandle(*timer);*timer=NULL; }
static inline long ht_atomic_inc(volatile long* v) { return InterlockedIncrement(v); }   /* full barrier */

/* guest RAM with write tracking; ht_ram_free releases it */
static inline unsigned char* ht_ram_alloc_tracked(size_t n) {
    return (unsigned char*)VirtualAlloc(NULL, n, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
}
static inline void ht_ram_free(unsigned char* p, size_t n) { (void)n; VirtualFree(p, 0, MEM_RELEASE); }
/* the pages written since the last call (and resets the tracking): their count, -1 = unknown (copy everything) */
static inline long ht_ram_written(unsigned char* ram, size_t n, void** pages, size_t max, size_t* page_size) {
    ULONG_PTR count = max;
    ULONG gran = 0;
    if (GetWriteWatch(WRITE_WATCH_FLAG_RESET, ram, n, pages, &count, &gran) != 0 || count >= max) {
        ResetWriteWatch(ram, n);
        return -1;
    }
    *page_size = gran;
    return (long)count;
}
static inline void ht_ram_reset(unsigned char* ram, size_t n) { ResetWriteWatch(ram, n); }
#else
#include <pthread.h>
#include <time.h>
#include <errno.h>
#include <sys/mman.h>
typedef struct { pthread_mutex_t m; pthread_cond_t c; int set; } ht_event;
static inline int ht_event_init(ht_event* e) {
    e->set = 0;
    return pthread_mutex_init(&e->m, NULL) == 0 && pthread_cond_init(&e->c, NULL) == 0;
}
static inline void ht_event_set(ht_event* e) {
    pthread_mutex_lock(&e->m); e->set = 1; pthread_cond_signal(&e->c); pthread_mutex_unlock(&e->m);
}
static inline int ht_event_wait(ht_event* e, int ms) {
    int r = 1;
    pthread_mutex_lock(&e->m);
    if (ms < 0) {
        while (!e->set) pthread_cond_wait(&e->c, &e->m);
    } else {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += ms / 1000;
        ts.tv_nsec += (long)(ms % 1000) * 1000000L;
        if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
        while (!e->set && r) if (pthread_cond_timedwait(&e->c, &e->m, &ts) == ETIMEDOUT) r = 0;
        r = e->set;
    }
    e->set = 0;
    pthread_mutex_unlock(&e->m);
    return r;
}
typedef pthread_t ht_thread;
typedef struct { int (*fn)(void*); void* arg; } ht_start_;
static void* ht_trampoline_(void* p) { ht_start_ s = *(ht_start_*)p; free(p); s.fn(s.arg); return NULL; }
static inline int ht_thread_start(ht_thread* t, int (*fn)(void*), void* arg, size_t stack) {
    ht_start_* s = (ht_start_*)malloc(sizeof *s);
    pthread_attr_t a;
    if (!s) return 0;
    s->fn = fn; s->arg = arg;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, stack);
    const int ok = pthread_create(t, &a, ht_trampoline_, s) == 0;
    pthread_attr_destroy(&a);
    if (!ok) free(s);
    return ok;
}
static inline void ht_thread_join(ht_thread* t) { pthread_join(*t, NULL); }
static inline void ht_sleep_ms(unsigned ms) {
    struct timespec ts = { (time_t)(ms / 1000), (long)(ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
}
typedef struct { int unused; } ht_timer;
static inline void ht_timer_init(ht_timer* timer) { timer->unused=0; }
static inline int ht_timer_wait(ht_timer* timer,ht_event* event,unsigned us) {
    (void)timer;
    struct timespec until;clock_gettime(CLOCK_REALTIME,&until);
    until.tv_sec+=us/1000000u;until.tv_nsec+=(long)(us%1000000u)*1000L;
    if(until.tv_nsec>=1000000000L){until.tv_sec++;until.tv_nsec-=1000000000L;}
    pthread_mutex_lock(&event->m);
    int status=0;
    while(!event->set&&status==0)status=pthread_cond_timedwait(&event->c,&event->m,&until);
    const int ready=event->set;event->set=0;
    pthread_mutex_unlock(&event->m);return ready;
}
static inline void ht_timer_destroy(ht_timer* timer) { (void)timer; }
static inline long ht_atomic_inc(volatile long* v) { return __atomic_add_fetch(v, 1, __ATOMIC_SEQ_CST); }
static inline unsigned long long ht_ticks_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long)ts.tv_sec * 1000ull + (unsigned long long)ts.tv_nsec / 1000000ull;
}
/* no write tracking here: plain zeroed pages, and every hand-over copies all of RAM */
static inline unsigned char* ht_ram_alloc_tracked(size_t n) {
    void* p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return p == MAP_FAILED ? NULL : (unsigned char*)p;
}
static inline void ht_ram_free(unsigned char* p, size_t n) { munmap(p, n); }
static inline long ht_ram_written(unsigned char* ram, size_t n, void** pages, size_t max, size_t* page_size) {
    (void)ram; (void)n; (void)pages; (void)max; (void)page_size;
    return -1;
}
static inline void ht_ram_reset(unsigned char* ram, size_t n) { (void)ram; (void)n; }
#endif

#endif
