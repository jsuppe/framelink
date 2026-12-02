#pragma once
// Decision 16 (A1): on big.LITTLE Android a thread that copies once per frame
// is placed on a little core at a low clock. Measured on a Mali-G52/MT6768
// tablet, a paced 1080p RGBA copy took 5.3 ms there against 2.5 ms on a big
// core (docs/m6/cpu-path/android-copy-a1-20261129). An APerformanceHint
// session whose target is the copy's own budget lets the system run it fast
// without pinning: 2.45 ms. FrameLink's GStreamer elements open one on the
// thread that does their CPU frame copy (sink copy-in, source copy-out).
//
// The API is NDK level 33 and FrameLink targets 29, so it is loaded at run
// time; on older Android, or where the system refuses a session, this does
// nothing. Elsewhere it compiles to nothing.
#include <cstdint>
#if defined(__ANDROID__)
#include <dlfcn.h>
#include <time.h>
#include <unistd.h>
#endif

struct FlCopyHint {
#if defined(__ANDROID__)
    // Bytes per second the target assumes: the paced big-core rate measured
    // for A1 (8.3 MB in 2.5 ms). The target only tells the system how fast
    // the work should run; it never limits the copy.
    static constexpr double kTargetBytesPerSecond = 3.3e9;
    static constexpr int64_t kMinTargetNs = 500000;

    // Start of one copy, on the copying thread. Returns the start time.
    int64_t begin(uint64_t bytes) {
        const Api& a = api();
        if (!a.ok) return 0;
        const pid_t tid = gettid();
        int64_t target = int64_t(double(bytes) / kTargetBytesPerSecond * 1e9);
        if (target < kMinTargetNs) target = kMinTargetNs;
        if (session && tid != thread) close();          // a session is bound to its thread
        if (!session && !refused) {
            void* manager = a.getManager();
            const int32_t id = tid;
            session = manager ? a.create(manager, &id, 1, target) : nullptr;
            refused = !session;                          // do not retry every frame
            thread = tid;
            this->target = target;
        } else if (session && target != this->target) {
            a.update(session, target);
            this->target = target;
        }
        return session ? now() : 0;
    }
    // End of the copy begun at `started`.
    void end(int64_t started) {
        if (session && started) api().report(session, now() - started);
    }
    void close() {
        if (session) api().close(session);
        session = nullptr;
    }
    ~FlCopyHint() { close(); }

private:
    struct Api {
        void* (*getManager)() = nullptr;
        void* (*create)(void*, const int32_t*, size_t, int64_t) = nullptr;
        int (*update)(void*, int64_t) = nullptr;
        int (*report)(void*, int64_t) = nullptr;
        void (*close)(void*) = nullptr;
        bool ok = false;
    };
    static const Api& api() {
        static const Api loaded = [] {
            Api a;
            void* lib = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
            if (!lib) return a;
            a.getManager = reinterpret_cast<void* (*)()>(dlsym(lib, "APerformanceHint_getManager"));
            a.create = reinterpret_cast<void* (*)(void*, const int32_t*, size_t, int64_t)>(dlsym(lib, "APerformanceHint_createSession"));
            a.update = reinterpret_cast<int (*)(void*, int64_t)>(dlsym(lib, "APerformanceHint_updateTargetWorkDuration"));
            a.report = reinterpret_cast<int (*)(void*, int64_t)>(dlsym(lib, "APerformanceHint_reportActualWorkDuration"));
            a.close = reinterpret_cast<void (*)(void*)>(dlsym(lib, "APerformanceHint_closeSession"));
            a.ok = a.getManager && a.create && a.update && a.report && a.close;
            return a;
        }();
        return loaded;
    }
    static int64_t now() {
        timespec ts{};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        return int64_t(ts.tv_sec) * 1000000000 + ts.tv_nsec;
    }
    void* session = nullptr;
    pid_t thread = 0;
    int64_t target = 0;
    bool refused = false;
#else
    int64_t begin(uint64_t) { return 0; }
    void end(int64_t) {}
    void close() {}
#endif
};
