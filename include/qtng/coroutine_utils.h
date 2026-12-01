#ifndef QTNG_COROUTINE_UTILS_H
#define QTNG_COROUTINE_UTILS_H

#include <atomic>
#include <cassert>
#include <climits>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <vector>

#include "qtng/locks.h"
#include "qtng/private/eventloop_p.h"
#include "qtng/utils/platform.h"

// std::thread is required by the library internally (NgThread is built on top
// of it). waitThread() is only exposed when std::thread is actually available;
// on toolchains without <thread> the helper is simply not provided.
#if defined(__has_include)
#  if __has_include(<thread>)
#    include <thread>
#    define QTNG_HAS_STD_THREAD 1
#  endif
#elif defined(__cplusplus) && __cplusplus >= 201103L
#  include <thread>
#  define QTNG_HAS_STD_THREAD 1
#endif

#include "qtng/config.h"
QTNG_NAMESPACE_BEGIN

template<typename T>
T callInEventLoop(std::function<T()> func)
{
    assert(static_cast<BaseCoroutine *>(EventLoopCoroutine::get()) != BaseCoroutine::current());

    std::shared_ptr<T> result = std::make_shared<T>();
    std::shared_ptr<Event> done = std::make_shared<Event>();

    std::function<void()> wrapper = [result, done, func]() mutable {
        *result = func();
        done->set();
    };

    int callbackId = EventLoopCoroutine::get()->callLater(0, new LambdaFunctor(wrapper));
    try {
        done->tryWait();
        EventLoopCoroutine::get()->cancelCall(callbackId);
    } catch (...) {
        EventLoopCoroutine::get()->cancelCall(callbackId);
        throw;
    }
    return *result;
}

inline void callInEventLoop(std::function<void()> func, std::uint32_t msecs = 0)
{
    assert(static_cast<BaseCoroutine *>(EventLoopCoroutine::get()) != BaseCoroutine::current());

    std::shared_ptr<Event> done = std::make_shared<Event>();

    std::function<void()> wrapper = [done, func]() {
        func();
        done->set();
    };

    int callbackId = EventLoopCoroutine::get()->callLater(msecs, new LambdaFunctor(wrapper));
    try {
        done->tryWait();
        EventLoopCoroutine::get()->cancelCall(callbackId);
    } catch (...) {
        EventLoopCoroutine::get()->cancelCall(callbackId);
        throw;
    }
}

inline void callInEventLoopAsync(std::function<void()> func, std::uint32_t msecs = 0)
{
    EventLoopCoroutine::get()->callLater(msecs, new LambdaFunctor(func));
}

// Run func on the process-wide worker thread pool and return an Event that is
// set when the work completes. The caller yields on the Event (tryWait) so the
// calling coroutine does not block the OS thread. Workers are reused; a burst
// of DNS lookups or other blocking calls does not create and destroy an OS
// thread (LWP) per task. Exceptions are logged, not rethrown; use callInThread
// if the caller needs to see them. Must be called from a coroutine with an
// event loop.
std::shared_ptr<Event> spawnInThread(const std::function<void()> &func);

// Run func on the process-wide worker thread pool and wait for it. Exceptions
// thrown by func are rethrown on the calling coroutine.
void callInThread(const std::function<void()> &func);

template<typename T>
T callInThread(std::function<T()> func)
{
    std::shared_ptr<T> result = std::make_shared<T>();
    callInThread(std::function<void()>([result, func]() { *result = func(); }));
    return *result;
}

template<typename T, typename ARG1, typename... Args>
T callInThread(std::function<T(ARG1, Args...)> func, ARG1 arg1, Args... args)
{
    return callInThread<T>([func, arg1, args...]() -> T { return func(arg1, args...); });
}

#ifdef QTNG_HAS_STD_THREAD
// Wait for a std::thread to finish without blocking the event loop: the join
// is performed on a worker thread (via callInThread) while the calling coroutine
// yields on an Event. Returns true if the thread was joinable and has finished.
// Throws std::runtime_error when called without an event loop on this thread:
// the join would be posted to a loop that is never driven.
bool waitThread(std::thread &thread);
#endif

#if defined(NG_OS_UNIX) || defined(NG_OS_WIN)
// Same event-loop precondition as waitThread(); throws std::runtime_error otherwise.
bool waitProcessPid(std::int64_t pid);
#endif

class CoroutineThreadPrivate;
// A CoroutineThread runs its own event loop on a dedicated OS thread and
// dispatches submitted functors as coroutines on that loop. NgThread is no
// longer part of the public API, so CoroutineThread exposes start()/wait()/
// isFinished() through composition instead of inheritance.
class CoroutineThread
{
public:
    explicit CoroutineThread(std::uint32_t capacity = UINT_MAX);
    ~CoroutineThread();
    void start();
    void wait();
    bool isFinished() const;
    void apply(const std::function<void()> &f);

private:
    CoroutineThreadPrivate * const dd_ptr;
    NG_DECLARE_PRIVATE_D(dd_ptr, CoroutineThread)
    NG_DISABLE_COPY_MOVE(CoroutineThread)
};

inline std::shared_ptr<Deferred<std::shared_ptr<Coroutine>>> waitForAny()
{
    return std::make_shared<Deferred<std::shared_ptr<Coroutine>>>();
}

template<typename... CS>
std::shared_ptr<Deferred<std::shared_ptr<Coroutine>>> waitForAny(std::shared_ptr<Coroutine> c1, CS... cs)
{
    std::shared_ptr<Deferred<std::shared_ptr<Coroutine>>> df = waitForAny(cs...);
    std::weak_ptr<Coroutine> c1w = c1;
    int callbackId = c1->finished.addCallback([c1w, df](BaseCoroutine *) {
        assert(!c1w.expired());
        df->callback(c1w.lock());
    });

    df->addCallback([c1w, callbackId](std::shared_ptr<Coroutine>) {
        if (std::shared_ptr<Coroutine> c = c1w.lock()) {
            c->finished.remove(callbackId);
        }
    });
    return df;
}

template<typename... CS>
std::shared_ptr<Coroutine> any(CS... cs)
{
    std::shared_ptr<Deferred<std::shared_ptr<Coroutine>>> df = waitForAny(cs...);
    std::shared_ptr<ValueEvent<std::shared_ptr<Coroutine>>> event =
            std::make_shared<ValueEvent<std::shared_ptr<Coroutine>>>();
    df->addCallback([event](std::shared_ptr<Coroutine> c) { event->send(c); });
    try {
        return event->tryWait();
    } catch (...) {
        df->callback(std::shared_ptr<Coroutine>());
        throw;
    }
}

class Coroutine;
class CoroutineGroup
{
public:
    CoroutineGroup();
    ~CoroutineGroup();
public:
    bool add(std::shared_ptr<Coroutine> coroutine, const std::string &name = std::string());
    bool add(Coroutine *coroutine, const std::string &name = std::string())
    {
        return add(std::shared_ptr<Coroutine>(coroutine), name);
    }
    bool start(Coroutine *coroutine, const std::string &name = std::string()) { return add(coroutine->start(), name); }
    std::shared_ptr<Coroutine> get(const std::string &name);
    bool has(const std::string &name);
    bool isCurrent(const std::string &name);
    bool kill(const std::string &name, bool join = true);
    bool killall(bool join = true);
    bool join(const std::string &name);
    bool joinall();
    int size() const { return static_cast<int>(coroutines.size()); }
    bool isEmpty() const { return coroutines.empty(); }
    std::shared_ptr<Coroutine> any();

    inline std::shared_ptr<Coroutine> spawnWithName(const std::string &name, const std::function<void()> &func,
                                                   bool replace = false);
    inline std::shared_ptr<Coroutine> spawn(const std::function<void()> &func);

    template<typename T, typename S>
    static std::vector<T> map(std::function<T(S)> func, const std::vector<S> &l, int chunk = INT16_MAX)
    {
        CoroutineGroup operations;
        std::shared_ptr<std::vector<T>> result = std::make_shared<std::vector<T>>();
        std::shared_ptr<std::exception_ptr> error = std::make_shared<std::exception_ptr>();
        std::shared_ptr<Semaphore> semaphore = std::make_shared<Semaphore>(chunk);
        for (size_t i = 0; i < l.size(); ++i) {
            result->push_back(T());
            S s = l[i];
            semaphore->tryAcquire();
            operations.spawn([func, s, result, error, i, semaphore] {
                try {
                    (*result)[i] = func(s);
                } catch (const CoroutineException &) {
                    // A killed child is not a failed task: hand the kill signal back to the runner,
                    // which is the only place that knows how to stop a coroutine. Carrying it out
                    // to the caller would make an unrelated coroutine look killed.
                    semaphore->release();
                    throw;
                } catch (...) {
                    if (!*error) {
                        *error = std::current_exception();
                    }
                }
                semaphore->release();
            });
        }
        operations.joinall();
        // A coroutine runner swallows whatever escapes a coroutine, so a rethrow in here would
        // vanish and leave the caller with T(). Carry the first failure out instead; the rest of
        // the items still run.
        if (*error) {
            std::rethrow_exception(*error);
        }
        return *result;
    }

    template<typename S>
    static void each(std::function<void(S)> func, const std::vector<S> &l, int chunk = INT16_MAX)
    {
        CoroutineGroup operations;
        std::shared_ptr<std::exception_ptr> error = std::make_shared<std::exception_ptr>();
        std::shared_ptr<Semaphore> semaphore = std::make_shared<Semaphore>(chunk);
        for (size_t i = 0; i < l.size(); ++i) {
            semaphore->tryAcquire();
            S s = l[i];
            operations.spawn([func, s, error, semaphore] {
                try {
                    func(s);
                } catch (const CoroutineException &) {
                    // Same as map(): a killed child belongs to the runner, not to the caller.
                    semaphore->release();
                    throw;
                } catch (...) {
                    if (!*error) {
                        *error = std::current_exception();
                    }
                }
                semaphore->release();
            });
        }
        operations.joinall();
        if (*error) {
            std::rethrow_exception(*error);
        }
    }

    template<typename T, typename S>
    T apply(std::function<T(S)> func, S s)
    {
        std::shared_ptr<T> result = std::make_shared<T>();
        std::shared_ptr<Coroutine> t = spawn([func, result, s] { (*result) = func(s); });
        t->join();
        return *result;
    }

private:
    void deleteCoroutine(BaseCoroutine *coroutine);
    std::unordered_set<std::shared_ptr<Coroutine>> coroutines;
    std::shared_ptr<std::atomic<bool>> alive;
    NG_DISABLE_COPY_MOVE(CoroutineGroup)
};

std::shared_ptr<Coroutine> CoroutineGroup::spawnWithName(const std::string &name, const std::function<void()> &func,
                                                        bool replace)
{
    std::shared_ptr<Coroutine> old = get(name);
    if (old && !replace) {
        return old;
    }
    // Join any replaced coroutine inside the new one. Joining on the caller can
    // nest the event loop (e.g. from a Qt slot) and use-after-free this
    // CoroutineGroup if the owner is destroyed during join.
    std::shared_ptr<Coroutine> coroutine;
    if (old) {
        old->kill();
        coroutines.erase(old);
        coroutine.reset(Coroutine::spawn([old, func] {
            old->join();
            func();
        }));
    } else {
        coroutine.reset(Coroutine::spawn(func));
    }
    add(coroutine, name);
    return coroutine;
}

std::shared_ptr<Coroutine> CoroutineGroup::spawn(const std::function<void()> &func)
{
    std::shared_ptr<Coroutine> coroutine(Coroutine::spawn(func));
    add(coroutine);
    return coroutine;
}

namespace detail {
struct NormalType
{
};
struct VoidType
{
};
template<typename T>
struct ApplyDispatchTag
{
    using Tag = NormalType;
};
template<>
struct ApplyDispatchTag<void>
{
    using Tag = VoidType;
};
}  // namespace detail

class ThreadPool
{
public:
    ThreadPool(int threads = 0);
    ~ThreadPool();

    // map / each / apply / call / spawn must be invoked from a thread that has an event loop,
    // and never from the loop coroutine itself: completion is posted back to the submitting
    // loop. call / map / each / apply throw std::runtime_error on violation; spawn logs it and
    // returns an already-set Event.
    //
    // map() / each() run every submitted item, then rethrow the first exception a task threw, if
    // any. Previously such a failure disappeared into the coroutine runner's catch-all and the
    // caller got T() back with no error.
    template<typename T, typename S>
    std::vector<T> map(std::function<T(S)> func, const std::vector<S> &l, int chunk = INT16_MAX);

    template<typename S>
    void each(std::function<void(S)> func, const std::vector<S> &l, int chunk = INT16_MAX);

    template<typename T, typename Func, typename... ARGS>
    T apply(Func func, ARGS... s);

    template<typename T>
    T call(std::function<T()> func);

    void call(std::function<void()> func);

    // Dispatch asynchronously: returns an Event immediately, set once the task
    // completes. Exceptions on the worker are logged, never rethrown; use call()
    // when the caller needs to see them.
    std::shared_ptr<Event> spawn(const std::function<void()> &func);

private:
    struct SubmitResult
    {
        std::shared_ptr<Event> done;
        std::shared_ptr<std::exception_ptr> error;
    };
    SubmitResult submit(std::function<void()> func);
    static const char *loopViolation();
    template<typename T, typename Func, typename... ARGS>
    T apply_dispatch(Func func, detail::NormalType, ARGS... args);
    template<typename T, typename Func, typename... ARGS>
    T apply_dispatch(Func func, detail::VoidType, ARGS... args);

    class WorkThread;
    std::vector<std::shared_ptr<WorkThread>> idle;
    std::vector<std::shared_ptr<WorkThread>> workers;
    std::shared_ptr<Semaphore> semaphore;
    std::shared_ptr<std::atomic<bool>> alive;
    NG_DISABLE_COPY_MOVE(ThreadPool)
};

// Process-wide worker thread pool used by spawnInThread / callInThread.
// Prefer ThreadPool::map / each / call / spawn over the free helpers when the
// caller needs to batch work or keep an explicit pool handle.
ThreadPool &sharedThreadPool();

template<typename T, typename S>
std::vector<T> ThreadPool::map(std::function<T(S)> func, const std::vector<S> &l, int chunk)
{
    if (const char *why = loopViolation()) {
        throw std::runtime_error(why);
    }
    std::function<T(S)> f = [this, func](S s) -> T {
        std::function<T()> wrapped = [s, func]() -> T { return func(s); };
        return call(wrapped);
    };
    return CoroutineGroup::map(f, l, chunk);
}

template<typename S>
void ThreadPool::each(std::function<void(S)> func, const std::vector<S> &l, int chunk)
{
    if (const char *why = loopViolation()) {
        throw std::runtime_error(why);
    }
    std::function<void(S)> f = [this, func](S s) {
        std::function<void()> wrapped = [s, func] { func(s); };
        call(wrapped);
    };
    CoroutineGroup::each(f, l, chunk);
}

template<typename T, typename Func, typename... ARGS>
T ThreadPool::apply(Func func, ARGS... args)
{
    return apply_dispatch<T, Func, ARGS...>(func, typename detail::ApplyDispatchTag<T>::Tag{}, args...);
}

template<typename T, typename Func, typename... ARGS>
T ThreadPool::apply_dispatch(Func func, detail::NormalType, ARGS... args)
{
    std::shared_ptr<T> result = std::make_shared<T>();
    std::function<void()> wrapped = [func, result, args...] { *result = func(args...); };
    call(wrapped);
    return *result;
}

template<typename T, typename Func, typename... ARGS>
T ThreadPool::apply_dispatch(Func func, detail::VoidType, ARGS... args)
{
    std::function<void()> wrapped = [func, args...] { func(args...); };
    call(wrapped);
    return T();
}

template<typename T>
T ThreadPool::call(std::function<T()> func)
{
    std::shared_ptr<T> result = std::make_shared<T>();
    std::function<void()> wrapped = [result, func] { *result = func(); };
    call(wrapped);
    return *result;
}

QTNG_NAMESPACE_END
#endif  // QTNG_COROUTINE_UTILS_H
