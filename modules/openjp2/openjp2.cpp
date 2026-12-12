// SPDX-License-Identifier: BSD-2-Clause
// Copyright (c) 2026, Anne Skydancer (neo-j2k)
//
// The openjp2 module: OpenJPEG's API as a library a viewer already loads (openjp2.dll, libopenjp2.so.7),
// with neo-j2k inside. A viewer that talks to OpenJPEG keeps talking to it, unchanged; the module is the
// adapter between its calls and neo-j2k's.
//
// What an OpenJPEG caller meets here:
//  - every function of OpenJPEG 2.5.4's openjpeg.h (and the fork's decoder limits API) under its name.
//    Most call their neo-j2k twin with the same arguments (opj_forward.inc, generated: neo-j2k's structures
//    have OpenJPEG's layout, and the generator checks that every signature matches openjpeg.h's);
//  - opj_codec_set_threads starts the threads OpenJPEG would, which neo-j2k's core never does (it starts
//    none and takes an executor from its host): the module is that host. A codec gets a pool of its own,
//    lent to it as the executor, and opj_destroy_codec joins it, as OpenJPEG does;
//  - opj_version says "nj2k" (a viewer prints it after "Runtime:", in a field that holds five characters);
//  - a codec is refused on a processor the library does not run on (opj_create_* give NULL), where the
//    core's own callers check nj2k_cpu_supported() first.
//
// This file is built for baseline x86-64 whatever the core's instruction set is, so that the CPU check can
// run before any instruction of the core's does.
#include <neoj2k/neoj2k.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <new>
#include <thread>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#define OPJ_EXPORT extern "C" __declspec(dllexport)
#else
#if defined(__linux__)
#include <pthread.h>
#endif
#define OPJ_EXPORT extern "C" __attribute__((visibility("default")))
#endif

#define NJ2K_XSTR(x) #x
#define NJ2K_STR(x) NJ2K_XSTR(x)

// the forwarders, and the declarations of the functions below
#include "opj_forward.inc"

namespace {

#if !defined(_WIN32)
// The name the pool's threads carry on Linux (at most 15 characters).
void name_this_thread() noexcept
{
#if defined(__linux__)
    pthread_setname_np(pthread_self(), "openjp2-worker");
#endif
}
#endif

// A decode is cut into at most 64 parts (doc/api.md, threads in one image), so more threads would idle.
constexpr int kMaxThreads = 64;

// Shared lazy worker pool for opj_codec_set_threads:
//  - opj_codec_set_threads stores only the requested concurrency on the codec's executor (zero thread spawn).
//  - Small images that stay serial inside neo-j2k never spawn or wake workers.
//  - On Windows, parallel_for submits work to the OS thread pool (WaitForThreadpoolWorkCallbacks finishes
//    before parallel_for returns: zero DllMain loader-lock join, zero FreeLibrary race, zero heap globals).
//  - On POSIX, a module-static SharedPool grows joinable workers lazily and joins them in ~SharedPool() on
//    dlclose or process exit (zero LeakSanitizer leaks, zero dlclose unmap race).
class SharedPool {
public:
    static nj2k_executor_t make_executor(std::uint32_t total_threads) noexcept
    {
        return nj2k_executor_t{sizeof(nj2k_executor_t), total_threads, &SharedPool::run,
                               reinterpret_cast<void*>(static_cast<std::uintptr_t>(total_threads))};
    }

#if !defined(_WIN32)
    ~SharedPool()
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stop_ = true;
        }
        wake_.notify_all();
        for (std::thread& t : threads_) {
            t.join();
        }
    }
#endif

private:
    SharedPool() = default;

    struct Batch {
        Batch(nj2k_job_fn j, void* c, std::uint32_t n) noexcept : job(j), ctx(c), count(n) {}
        nj2k_job_fn job;
        void* ctx;
        std::uint32_t count;
        std::atomic<std::uint32_t> next{0};
#if !defined(_WIN32)
        std::uint32_t users = 0;  // workers between picking the batch and leaving it (under mutex_)
#endif
    };

    static void drain(Batch& b) noexcept
    {
        for (std::uint32_t i = b.next.fetch_add(1, std::memory_order_relaxed); i < b.count;
             i = b.next.fetch_add(1, std::memory_order_relaxed)) {
            b.job(b.ctx, i);
        }
    }

    static void run(void* user, NJ2K_UINT32 count, nj2k_job_fn job, void* ctx)
    {
        const auto max_threads = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(user));
        if (count <= 1 || max_threads <= 1) {
            for (std::uint32_t i = 0; i < count; ++i) {
                job(ctx, i);
            }
            return;
        }
#if defined(_WIN32)
        Batch b{job, ctx, count};
        const std::uint32_t need = std::min(max_threads, count) - 1;
        PTP_WORK tp = CreateThreadpoolWork(
            [](PTP_CALLBACK_INSTANCE, PVOID p, PTP_WORK) noexcept { drain(*static_cast<Batch*>(p)); }, &b, nullptr);
        if (tp) {
            for (std::uint32_t i = 0; i < need; ++i) {
                SubmitThreadpoolWork(tp);
            }
        }
        drain(b);
        if (tp) {
            WaitForThreadpoolWorkCallbacks(tp, FALSE);
            CloseThreadpoolWork(tp);
        }
#else
        static SharedPool pool;
        pool.parallel_for(max_threads, count, job, ctx);
#endif
    }

#if !defined(_WIN32)
    void parallel_for(std::uint32_t max_threads, std::uint32_t count, nj2k_job_fn job, void* ctx)
    {
        Batch b{job, ctx, count};
        const std::uint32_t need = std::min<std::uint32_t>(std::min(max_threads, count) - 1, kMaxThreads - 1);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            open_.push_back(&b);
            while (threads_.size() < need) {
                try {
                    threads_.emplace_back([this] { work(); });
                } catch (...) {
                    break;
                }
            }
        }
        wake_.notify_all();
        drain(b);
        std::unique_lock<std::mutex> lock(mutex_);
        open_.erase(std::remove(open_.begin(), open_.end(), &b), open_.end());
        left_.wait(lock, [&] { return b.users == 0; });
    }

    void work()
    {
        name_this_thread();
        std::unique_lock<std::mutex> lock(mutex_);
        for (;;) {
            Batch* b = nullptr;
            wake_.wait(lock, [&] {
                for (Batch* o : open_) {
                    if (o->next.load(std::memory_order_relaxed) < o->count) {
                        b = o;
                        return true;
                    }
                }
                return stop_;
            });
            if (!b) {
                return;
            }
            ++b->users;
            lock.unlock();
            drain(*b);
            lock.lock();
            if (--b->users == 0) {
                left_.notify_all();
            }
        }
    }

    std::mutex mutex_;
    std::condition_variable wake_, left_;
    std::vector<Batch*> open_;
    bool stop_ = false;
    std::vector<std::thread> threads_;
#endif
};

// What opj_version() returns, which a viewer prints after "Runtime:" and keys its texture cache on. FIVE
// CHARACTERS AT MOST: Firestorm stores "OpenJPEG: 2.5.4, Runtime: <this>" in a 32-byte field of its texture
// cache header (sHeaderEncoderStringSize in lltexturecache.h) and stops with a fatal error when it does not fit
// ("Version string doesn't fit in header", lltexturecache.cpp). OpenJPEG's own "2.5.4" is exactly five, and the
// text before it takes 26 of the 31 characters. A longer string made the viewer crash at start (v0.1.1).
// "nj2k" names neo-j2k where the viewer shows it; the full name and the version are in the file's version
// resource (modules/openjp2/openjp2.rc.in) and in the zip's instructions.
constexpr char kVersion[] = "nj2k";
static_assert(sizeof(kVersion) - 1 <= 5, "opj_version() must fit what Firestorm's texture cache header holds");

}  // namespace

OPJ_EXPORT const char* opj_version(void)
{
    return kVersion;
}

OPJ_EXPORT NJ2K_BOOL opj_has_thread_support(void)
{
    return NJ2K_TRUE;
}

OPJ_EXPORT nj2k_codec_t* opj_create_decompress(NJ2K_CODEC_FORMAT format)
{
    if (!nj2k_cpu_supported()) {
        return nullptr;
    }
    return nj2k_create_decompress(format);
}

OPJ_EXPORT nj2k_codec_t* opj_create_compress(NJ2K_CODEC_FORMAT format)
{
    if (!nj2k_cpu_supported()) {
        return nullptr;
    }
    return nj2k_create_compress(format);
}

// OpenJPEG gives the codec a pool of num_threads workers, replacing the one it had, and answers true. The
// same here, with these differences, none of which changes a sample or a byte:
//  - the calling thread works too while it waits, so the codec runs on num_threads threads in all, not
//    num_threads plus a waiting caller; 0 and 1 run on the calling thread;
//  - at most 64 threads (the most a decode or encode stage is cut into).
OPJ_EXPORT NJ2K_BOOL opj_codec_set_threads(nj2k_codec_t* p_codec, int num_threads)
{
    if (!p_codec || num_threads < 0) {
        return NJ2K_FALSE;
    }
    const int total = std::min(num_threads, kMaxThreads);
    const nj2k_executor_t executor = SharedPool::make_executor(static_cast<std::uint32_t>(total));
    const nj2k_executor_t* ptr = total >= 2 ? &executor : nullptr;
    if (nj2k_decoder_set_executor(p_codec, ptr) != 0) {
        return NJ2K_TRUE;
    }
    return nj2k_encoder_set_executor(p_codec, ptr) != 0 ? NJ2K_TRUE : NJ2K_FALSE;
}

OPJ_EXPORT void opj_destroy_codec(nj2k_codec_t* p_codec)
{
    nj2k_destroy_codec(p_codec);
}
