#ifndef QTNG_QT_COROUTINE_UTILS_H
#define QTNG_QT_COROUTINE_UTILS_H
#include <exception>
#include <functional>
#include <memory>
#include <stdexcept>
#include <QtCore/qobject.h>
#include <QtCore/qvariant.h>
#include <QtCore/qthread.h>
#include <QtCore/qsharedpointer.h>
#include <QtCore/qset.h>
#include <QtCore/qmutex.h>
#include <QtCore/qwaitcondition.h>
#include "locks.h"
#include "private/eventloop_p.h"

QTNETWORKNG_NAMESPACE_BEGIN

template<typename T>
T callInEventLoop(std::function<T()> func)
{
    Q_ASSERT(static_cast<BaseCoroutine *>(EventLoopCoroutine::get()) != BaseCoroutine::current());

    QSharedPointer<T> result(new T());
    QSharedPointer<Event> done(new Event());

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

inline void callInEventLoop(std::function<void()> func, quint32 msecs = 0)
{
    Q_ASSERT(static_cast<BaseCoroutine *>(EventLoopCoroutine::get()) != BaseCoroutine::current());

    QSharedPointer<Event> done(new Event());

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

inline void callInEventLoopAsync(std::function<void()> func, quint32 msecs = 0)
{
    //    Q_ASSERT(static_cast<QBaseCoroutine*>(EventLoopCoroutine::get()) != QBaseCoroutine::current());
    EventLoopCoroutine::get()->callLater(msecs, new LambdaFunctor(func));
}

template<typename EventLoop>
void runLocalLoop(EventLoop *loop)
{
    callInEventLoop([loop]() { loop->exec(); });
}

struct QAwaitHelper0 : public QObject
{
    void call() { event.set(); }
    Event event;
};

template<typename Func1>
void qAwait(const typename QtPrivate::FunctionPointer<Func1>::Object *obj, Func1 signal)
{
    QAwaitHelper0 helper;
    const QMetaObject::Connection connection =
            QObject::connect(obj, signal, &helper, &QAwaitHelper0::call, Qt::DirectConnection);
    try {
        helper.event.tryWait();
        QObject::disconnect(connection);
    } catch (...) {
        QObject::disconnect(connection);
        throw;
    }
}

template<typename ARG1, typename... ARGS>
struct QAwaitHelper1 : QObject
{
    QAwaitHelper1(QSharedPointer<ValueEvent<ARG1>> event)
        : event(event)
    {
    }
    void call(ARG1 arg1, ARGS...) { event->send(arg1); }
    QSharedPointer<ValueEvent<ARG1>> event;
};

template<typename Obj, typename ARG1>
ARG1 qAwait(const Obj *obj, const typename QtPrivate::FunctionPointer<void (Obj::*)(ARG1 arg1)>::Function signal)
{
    QSharedPointer<ValueEvent<ARG1>> event(new ValueEvent<ARG1>());
    QAwaitHelper1<ARG1> helper(event);
    const QMetaObject::Connection connection =
            QObject::connect(obj, signal, &helper, &QAwaitHelper1<ARG1>::call, Qt::DirectConnection);
    try {
        ARG1 result = event->tryWait();
        QObject::disconnect(connection);
        return result;
    } catch (...) {
        QObject::disconnect(connection);
        throw;
    }
}

template<typename... ARGS>
struct QAwaitHelper : QObject
{
    QAwaitHelper(QSharedPointer<ValueEvent<std::tuple<ARGS...>>> event)
        : event(event)
    {
    }
    void call(ARGS... args) { event->send(std::tuple<ARGS...>(args...)); }
    QSharedPointer<ValueEvent<std::tuple<ARGS...>>> event;
};

template<typename Obj, typename ARG1, typename ARG2, typename... ARGS>
std::tuple<ARG1, ARG2, ARGS...>
qAwait(const Obj *obj, const typename QtPrivate::FunctionPointer<void (Obj::*)(ARG1, ARG2, ARGS...)>::Function signal)
{
    QSharedPointer<ValueEvent<std::tuple<ARG1, ARG2, ARGS...>>> event(
            new ValueEvent<std::tuple<ARG1, ARG2, ARGS...>>());
    QAwaitHelper<ARG1, ARG2, ARGS...> helper(event);
    const QMetaObject::Connection connection =
            QObject::connect(obj, signal, &helper, &QAwaitHelper<ARG1, ARG2, ARGS...>::call, Qt::DirectConnection);
    try {
        std::tuple<ARG1, ARG2, ARGS...> result = event->tryWait();
        QObject::disconnect(connection);
        return result;
    } catch (...) {
        QObject::disconnect(connection);
        throw;
    }
}

// XXX DO NOT DELETE ANYTHING IN CHILD THREADS.
class DeferCallThread : public QThread
{
public:
    DeferCallThread(std::function<void()> makeResult, QSharedPointer<Event> done, EventLoopCoroutine *eventloop);
    virtual void run() override;
private:
    std::function<void()> makeResult;
    QSharedPointer<Event> done;
    QPointer<EventLoopCoroutine> eventloop;
};

inline QSharedPointer<Event> spawnInThread(const std::function<void()> &func)
{
    QSharedPointer<Event> done = QSharedPointer<Event>::create();
    DeferCallThread *thread = new DeferCallThread(func, done, EventLoopCoroutine::get());
    thread->start();
    return done;
}

template<typename T>
T callInThread(std::function<T()> func)
{
    QSharedPointer<T> result = QSharedPointer<T>::create();
    spawnInThread([result, func]() mutable { *result = func(); })->tryWait();
    return *result;
}

template<typename T, typename ARG1, typename... Args>
T callInThread(std::function<T(ARG1, Args...)> func, ARG1 arg1, Args... args)
{
    return callInThread<T>([func, arg1, args...]() -> T { return func(arg1, args...); });
}

inline void callInThread(const std::function<void()> &func)
{
    spawnInThread(func)->tryWait();
}

class CoroutineThreadPrivate;
class CoroutineThread : public QThread
{
public:
    explicit CoroutineThread(quint32 capacity = UINT_MAX);
    virtual ~CoroutineThread() override;
    virtual void run() override;
public:
    void apply(const std::function<void()> &f);
private:
    CoroutineThreadPrivate * const dd_ptr;
    Q_DECLARE_PRIVATE_D(dd_ptr, CoroutineThread)
    Q_DISABLE_COPY(CoroutineThread)
    CoroutineThread(CoroutineThread &&) = delete;
    CoroutineThread &operator=(CoroutineThread &&) = delete;
};

// Blocking join helpers. When the current thread has no event loop they fall back to
// callInThread(), and then throw std::runtime_error instead of returning false: submitting
// without a loop would post the completion to a loop that is never driven.
bool waitThread(QThread *thread);
bool waitProcess(class QProcess *process);

inline QSharedPointer<Deferred<QSharedPointer<Coroutine>>> waitForAny()
{
    return QSharedPointer<Deferred<QSharedPointer<Coroutine>>>::create();
}

template<typename... CS>
QSharedPointer<Deferred<QSharedPointer<Coroutine>>> waitForAny(QSharedPointer<Coroutine> c1, CS... cs)
{
    QSharedPointer<Deferred<QSharedPointer<Coroutine>>> df = waitForAny(cs...);
    QWeakPointer<Coroutine> c1w = c1.toWeakRef();
    int callbackId = c1->finished.addCallback([c1w, df](BaseCoroutine *) {
        Q_ASSERT(!c1w.isNull());
        df->callback(c1w.toStrongRef());
    });

    df->addCallback([c1w, callbackId](QSharedPointer<Coroutine>) {
        if (!c1w.isNull()) {
            c1w.toStrongRef()->finished.remove(callbackId);
        }
    });
    return df;
}

template<typename... CS>
QSharedPointer<Coroutine> any(CS... cs)
{
    QSharedPointer<Deferred<QSharedPointer<Coroutine>>> df = waitForAny(cs...);
    QSharedPointer<ValueEvent<QSharedPointer<Coroutine>>> event =
            QSharedPointer<ValueEvent<QSharedPointer<Coroutine>>>::create();
    df->addCallback([event](QSharedPointer<Coroutine> c) { event->send(c); });
    try {
        return event->tryWait();
    } catch (...) {
        df->callback(QSharedPointer<Coroutine>());
        throw;
    }
}

class Coroutine;
class CoroutineGroup : public QObject
{
public:
    CoroutineGroup();
    virtual ~CoroutineGroup();
public:
    bool add(QSharedPointer<Coroutine> coroutine, const QString &name = QString());
    bool add(Coroutine *coroutine, const QString &name = QString())
    {
        return add(QSharedPointer<Coroutine>(coroutine), name);
    }
    bool start(Coroutine *coroutine, const QString &name = QString()) { return add(coroutine->start(), name); }
    QSharedPointer<Coroutine> get(const QString &name);
    bool has(const QString &name);
    bool isCurrent(const QString &name);
    bool kill(const QString &name, bool join = true);
    bool killall(bool join = true);
    bool join(const QString &name);
    bool joinall();
    int size() const { return coroutines.size(); }
    bool isEmpty() const { return coroutines.isEmpty(); }
    QSharedPointer<Coroutine> any();

    inline QSharedPointer<Coroutine> spawnWithName(const QString &name, const std::function<void()> &func,
                                                   bool replace = false);
    inline QSharedPointer<Coroutine> spawn(const std::function<void()> &func);
    //    inline QSharedPointer<Coroutine> spawnInThread(const std::function<void()> &func);
    //    inline QSharedPointer<Coroutine> spawnInThreadWithName(const QString &name, const std::function<void()> &func,
    //    bool replace = false);

    template<typename T, typename S>
    static QList<T> map(std::function<T(S)> func, const QList<S> &l, int chunk = INT16_MAX)
    {
        CoroutineGroup operations;
        QSharedPointer<QList<T>> result(new QList<T>());
        QSharedPointer<std::exception_ptr> error(new std::exception_ptr());
        QSharedPointer<Semaphore> semaphore(new Semaphore(chunk));
        for (int i = 0; i < l.size(); ++i) {
            result->append(T());
            S s = l[i];
            semaphore->tryAcquire();   // ALWAYS return true
            operations.spawn([func, s, result, error, i, semaphore]{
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
    static void each(std::function<void(S)> func, const QList<S> &l, int chunk = INT16_MAX)
    {
        CoroutineGroup operations;
        QSharedPointer<std::exception_ptr> error(new std::exception_ptr());
        QSharedPointer<Semaphore> semaphore(new Semaphore(chunk));
        for (int i = 0; i < l.size(); ++i) {
            semaphore->tryAcquire();   // ALWAYS return true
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
        QSharedPointer<T> result(new T);
        QSharedPointer<Coroutine> t = spawn([func, result, s] { (*result) = func(s); });
        t->join();
        return *result;
    }
private:
    void deleteCoroutine(BaseCoroutine *coroutine);
private:
    QSet<QSharedPointer<Coroutine>> coroutines;
    Q_DISABLE_COPY(CoroutineGroup)
    CoroutineGroup(CoroutineGroup &&) = delete;
    CoroutineGroup &operator=(CoroutineGroup &&) = delete;
};

QSharedPointer<Coroutine> CoroutineGroup::spawnWithName(const QString &name, const std::function<void()> &func,
                                                        bool replace)
{
    QSharedPointer<Coroutine> old = get(name);
    if (!old.isNull() && !(replace || old->isFinished())) {
        return old;
    }
    // Join any replaced coroutine inside the new one. Joining on the caller can
    // nest QEventLoop::exec() without a bound and use-after-free this
    // CoroutineGroup if the owner is destroyed during join.
    QSharedPointer<Coroutine> coroutine;
    if (!old.isNull()) {
        old->kill();
        coroutines.remove(old);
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

QSharedPointer<Coroutine> CoroutineGroup::spawn(const std::function<void()> &func)
{
    QSharedPointer<Coroutine> coroutine(Coroutine::spawn(func));
    add(coroutine);
    return coroutine;
}

// QSharedPointer<Coroutine> CoroutineGroup::spawnInThread(const std::function<void ()> &func)
//{
//     QSharedPointer<Coroutine> coroutine(QTNETWORKNG_NAMESPACE::spawnInThread(func));
//     add(coroutine);
//     return coroutine;
// }

// QSharedPointer<Coroutine> CoroutineGroup::spawnInThreadWithName(const QString &name, const std::function<void()>
// &func, bool replace)
//{
//     QSharedPointer<Coroutine> old = get(name);
//     if (!old.isNull()) {
//         if (replace) {
//             old->kill();
//             coroutines.removeOne(old);
//             old->join();
//         } else {
//             return old;
//         }
//     }
//     QSharedPointer<Coroutine> coroutine(QTNETWORKNG_NAMESPACE::spawnInThread(func));
//     add(coroutine, name);
//     return coroutine;
// }

namespace detail {
// see
// https://stackoverflow.com/questions/2097811/c-syntax-for-explicit-specialization-of-a-template-function-in-a-template-clas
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

class ThreadPoolPrivate;
class ThreadPool : public QObject
{
public:
    ThreadPool(int threads = 0);
    virtual ~ThreadPool() override;
public:
    // map / each / apply / call / spawn must be invoked from a thread that has an event loop,
    // and never from the loop coroutine itself: completion is posted back to the submitting
    // loop. call / map / each / apply throw std::runtime_error on violation; spawn logs it and
    // returns an already-set Event.
    //
    // map() / each() run every submitted item, then rethrow the first exception a task threw, if
    // any. Previously such a failure disappeared into the coroutine runner's catch-all and the
    // caller got T() back with no error.
    template<typename T, typename S>
    QList<T> map(std::function<T(S)> func, const QList<S> &l, int chunk = INT16_MAX);

    template<typename S>
    void each(std::function<void(S)> func, const QList<S> &l, int chunk = INT16_MAX);

    template<typename T, typename Func, typename... ARGS>
    T apply(Func func, ARGS... s);

    template<typename T>
    T call(std::function<T()> func);

    void call(std::function<void()> func);

    // Dispatch asynchronously: returns an Event immediately, set once the task
    // completes. Exceptions on the worker are logged, never rethrown; use call()
    // when the caller needs to see them.
    QSharedPointer<Event> spawn(const std::function<void()> &func);
private:
    struct SubmitResult
    {
        QSharedPointer<Event> done;
        std::shared_ptr<std::exception_ptr> error;
    };
    SubmitResult submit(std::function<void()> func);
    static const char *loopViolation();
    template<typename T, typename Func, typename... ARGS>
    T apply_dispatch(Func func, detail::NormalType, ARGS... args);
    template<typename T, typename Func, typename... ARGS>
    T apply_dispatch(Func func, detail::VoidType, ARGS... args);
private:
    Q_DISABLE_COPY(ThreadPool)
    ThreadPool(ThreadPool &&) = delete;
    ThreadPool &operator=(ThreadPool &&) = delete;
    Q_DECLARE_PRIVATE(ThreadPool)
    ThreadPoolPrivate * const d_ptr;
};

template<typename T, typename S>
QList<T> ThreadPool::map(std::function<T(S)> func, const QList<S> &l, int chunk/* = INT16_MAX*/)
{
    if (const char *why = loopViolation()) {
        throw std::runtime_error(why);
    }
    std::function<T(S)> f = [this, func] (S s) -> T {
        std::function<T()> wrapped = [s, func] () -> T { return func(s); };
        return call(wrapped);
    };
    return CoroutineGroup::map(f, l, chunk);
}

template<typename S>
void ThreadPool::each(std::function<void(S)> func, const QList<S> &l, int chunk/* = INT16_MAX*/)
{
    if (const char *why = loopViolation()) {
        throw std::runtime_error(why);
    }
    std::function<void(S)> f = [this, func] (S s) {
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
    QSharedPointer<T> result(new T());
    std::function<void()> wrapped = [func, result, args...] { *result = func(args...); };
    call(wrapped);
    return *result;
}

template<typename T, typename Func, typename... ARGS>
T ThreadPool::apply_dispatch(Func func, detail::VoidType, ARGS... args)
{
    std::function<void()> wrapped = [func, args...] { func(args...); };
    call(wrapped);
}

template<typename T>
T ThreadPool::call(std::function<T()> func)
{
    QSharedPointer<T> result(new T());
    std::function<void()> wrapped = [result, func] { *result = func(); };
    call(wrapped);
    return *result;
}

QTNETWORKNG_NAMESPACE_END

#endif  // QTNG_QT_COROUTINE_UTILS_H
