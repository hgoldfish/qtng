#include <QtCore/qobject.h>
#include <QtCore/qprocess.h>
#include <QtCore/qthread.h>
#include <atomic>
#include <exception>
#include <stdexcept>

#include "bridge/core_access.h"
#include "coroutine_utils.h"
#include "coroutine.h"
#include "eventloop.h"
#include "private/eventloop_p.h"

using namespace std;
using namespace QTNETWORKNG_NAMESPACE;
using namespace qtng_bridge;

namespace QTNETWORKNG_NAMESPACE {

DeferCallThread::DeferCallThread(std::function<void()> makeResult, QSharedPointer<Event> done,
                                 EventLoopCoroutine *eventloop)
    : makeResult(std::move(makeResult))
    , done(std::move(done))
    , eventloop(eventloop)
{
}

void DeferCallThread::run()
{
    struct Cleanup
    {
        DeferCallThread *self;
        ~Cleanup()
        {
            QPointer<EventLoopCoroutine> loop = self->eventloop;
            if (loop.isNull()) {
                return;
            }
            DeferCallThread *thread = self;
            QSharedPointer<Event> doneEvent = self->done;
            loop->callLaterThreadSafe(0, new LambdaFunctor([doneEvent]() { doneEvent->set(); }));
            loop->callLaterThreadSafe(0, new LambdaFunctor([thread] {
                thread->wait();
                delete thread;
            }));
        }
    } cleanup{this};
    makeResult();
}

class CoroutineThreadPrivate
{
public:
    explicit CoroutineThreadPrivate(quint32 capacity)
        : core(capacity)
    {
    }

    QTNG_NAMESPACE::CoroutineThread core;
};

CoroutineThread::CoroutineThread(quint32 capacity)
    : dd_ptr(new CoroutineThreadPrivate(capacity))
{
}

CoroutineThread::~CoroutineThread()
{
    delete dd_ptr;
}

void CoroutineThread::run()
{
    dd_ptr->core.start();
    dd_ptr->core.wait();
}

void CoroutineThread::apply(const std::function<void()> &f)
{
    dd_ptr->core.apply(f);
}

namespace {

bool qtEventLoopIsRunning()
{
    // The current thread's core loop is Qt-backed if and only if a Qt event loop (the one driven
    // by startQtLoop()) is scheduling coroutines here. Use the non-creating accessor: this
    // predicate must not allocate an event loop just to answer "is it running?".
    const std::shared_ptr<QTNG_NAMESPACE::EventLoopCoroutine> core = QTNG_NAMESPACE::currentLoop()->get();
    return core && dynamic_cast<QTNG_NAMESPACE::QtEventLoopCoroutine *>(core.get()) != nullptr;
}

struct DisconnectGuard {
    QMetaObject::Connection a;
    QMetaObject::Connection b;
    ~DisconnectGuard()
    {
        QObject::disconnect(a);
        QObject::disconnect(b);
    }
};

}  // namespace

bool waitThread(QThread *thread)
{
    if (!thread) {
        return false;
    }
    if (!thread->isRunning() || thread->isFinished()) {
        return true;
    }
    if (qtEventLoopIsRunning()) {
        QSharedPointer<ThreadEvent> event = QSharedPointer<ThreadEvent>::create();
        DisconnectGuard guard{
            QObject::connect(thread, &QThread::finished, [event] { event->set(); }),
            QObject::connect(thread, &QThread::destroyed, [event] { event->set(); }),
        };
        if (thread->isFinished()) {
            event->set();
        }
        return event->tryWait();
    }
    return QTNG_NAMESPACE::callInThread<bool>([thread]() { return thread->wait(); });
}

bool waitProcess(QProcess *process)
{
    if (!process) {
        return false;
    }
    if (!qtEventLoopIsRunning()) {
        // QProcess does not observe child exit unless a Qt loop is pumping.
        return QTNG_NAMESPACE::waitProcessPid(process->processId());
    }
    if (process->state() == QProcess::NotRunning) {
        return true;
    }
    QSharedPointer<ThreadEvent> event = QSharedPointer<ThreadEvent>::create();
    // static_cast disambiguates finished(int, ExitStatus) from finished(int); it works on every Qt the
    // binding supports, so QOverload (Qt 5.7+) is not needed here.
    DisconnectGuard guard{
        QObject::connect(process, static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
                         [event](int, QProcess::ExitStatus) { event->set(); }),
        QObject::connect(process, &QProcess::destroyed, [event] { event->set(); }),
    };
    if (process->state() == QProcess::NotRunning) {
        event->set();
    }
    return event->tryWait();
}

CoroutineGroup::CoroutineGroup() { }

CoroutineGroup::~CoroutineGroup()
{
    killall(true);
}

bool CoroutineGroup::add(QSharedPointer<Coroutine> coroutine, const QString &name)
{
    if (!name.isEmpty()) {
        if (get(name)) {
            return false;
        }
        coroutine->setObjectName(name);
    }
    QWeakPointer<Coroutine> weak = coroutine.toWeakRef();
    coroutine->finished.addCallback([this, weak](BaseCoroutine *) {
        // finished fires synchronously on the coroutine's own stack; dropping the last reference
        // here would destroy the still-running coroutine. deleteCoroutine defers the removal to
        // the event loop instead.
        if (QSharedPointer<Coroutine> c = weak.toStrongRef()) {
            deleteCoroutine(c.data());
        }
    });
    coroutines.insert(coroutine);
    return true;
}

QSharedPointer<Coroutine> CoroutineGroup::get(const QString &name)
{
    for (const QSharedPointer<Coroutine> &coroutine : coroutines) {
        if (coroutine->objectName() == name) {
            return coroutine;
        }
    }
    return QSharedPointer<Coroutine>();
}

bool CoroutineGroup::has(const QString &name)
{
    return !get(name).isNull();
}

bool CoroutineGroup::isCurrent(const QString &name)
{
    for (const QSharedPointer<Coroutine> &coroutine : coroutines) {
        if (coroutine->objectName() == name && coroutine.data() == Coroutine::current()) {
            return true;
        }
    }
    return false;
}

bool CoroutineGroup::kill(const QString &name, bool join)
{
    QSharedPointer<Coroutine> found = get(name);
    if (found.isNull()) {
        return false;
    }
    if (found.data() == Coroutine::current()) {
        return false;
    }
    if (join) {
        if (found->isRunning()) {
            found->kill(new CoroutineExitException());
        } else {
            found->kill();
        }
    } else {
        found->kill();
    }
    return true;
}

bool CoroutineGroup::killall(bool join)
{
    bool done = false;
    const QSet<QSharedPointer<Coroutine>> copy = coroutines;
    for (const QSharedPointer<Coroutine> &coroutine : copy) {
        if (coroutine.data() == Coroutine::current()) {
            continue;
        }
        if (join && coroutine->isRunning()) {
            coroutine->kill(new CoroutineExitException());
        } else {
            coroutine->kill();
        }
        done = true;
    }
    if (join) {
        // kill() only schedules a deferred KillCoroutineFunctor, so we must wait until the coroutine
        // actually finishes; otherwise the coroutine object may be destroyed before the kill timer fires,
        // leading to dangling-pointer crashes (e.g. when CoroutineGroup's QSet releases still-running
        // coroutines on destruction).
        for (const QSharedPointer<Coroutine> &coroutine : copy) {
            if (coroutine.data() == Coroutine::current()) {
                continue;
            }
            if (!coroutine->isFinished()) {
                try {
                    coroutine->join();
                } catch (CoroutineException &) {
                }
            }
        }
    }
    return done;
}

bool CoroutineGroup::join(const QString &name)
{
    QSharedPointer<Coroutine> found = get(name);
    if (found.isNull() || found.data() == Coroutine::current()) {
        return false;
    }
    found->join();
    return true;
}

bool CoroutineGroup::joinall()
{
    const bool hasCoroutines = !coroutines.isEmpty();
    const QSet<QSharedPointer<Coroutine>> copy = coroutines;
    for (const QSharedPointer<Coroutine> &coroutine : copy) {
        if (coroutine.data() == Coroutine::current()) {
            continue;
        }
        coroutine->join();
    }
    return hasCoroutines;
}

QSharedPointer<Coroutine> CoroutineGroup::any()
{
    QSharedPointer<ValueEvent<QSharedPointer<Coroutine>>> event =
            QSharedPointer<ValueEvent<QSharedPointer<Coroutine>>>::create();
    QList<QPair<QWeakPointer<Coroutine>, int>> toRemove;
    for (const QSharedPointer<Coroutine> &c : coroutines) {
        QWeakPointer<Coroutine> cw = c.toWeakRef();
        const int callbackId = c->finished.addCallback([event, cw](BaseCoroutine *) {
            event->send(cw.toStrongRef());
        });
        toRemove.append(qMakePair(cw, callbackId));
    }
    try {
        QSharedPointer<Coroutine> result = event->tryWait();
        for (const QPair<QWeakPointer<Coroutine>, int> &item : toRemove) {
            if (QSharedPointer<Coroutine> cc = item.first.toStrongRef()) {
                cc->finished.remove(item.second);
            }
        }
        return result;
    } catch (...) {
        for (const QPair<QWeakPointer<Coroutine>, int> &item : toRemove) {
            if (QSharedPointer<Coroutine> cc = item.first.toStrongRef()) {
                cc->finished.remove(item.second);
            }
        }
        throw;
    }
}

namespace {

class DeleteCoroutineFunctor : public Functor
{
public:
    bool operator()() override { return true; }
    QSharedPointer<Coroutine> coroutine;
};

}  // namespace

void CoroutineGroup::deleteCoroutine(BaseCoroutine *coroutine)
{
    Coroutine *c = dynamic_cast<Coroutine *>(coroutine);
    if (!c) {
        return;
    }
    // Hold the last strong reference until the event loop runs this functor, so the coroutine
    // object is destroyed only after the core coroutine has fully exited its own stack.
    QSharedPointer<Coroutine> keep = c->sharedFromThis();
    DeleteCoroutineFunctor *callback = new DeleteCoroutineFunctor();
    callback->coroutine = keep;
    EventLoopCoroutine::get()->callLater(0, callback);
    coroutines.remove(keep);
}

struct ThreadPoolWorkItem
{
    function<void()> makeResult;
    function<void()> onRan;
    function<void()> onDropped;
    QSharedPointer<Event> done;
    shared_ptr<exception_ptr> error;
    QPointer<EventLoopCoroutine> eventloop;
};

class ThreadPoolWorkThread : public QThread
{
public:
    bool call(ThreadPoolWorkItem item)
    {
        {
            QMutexLocker locker(&mutex);
            if (!exiting) {
                queue.push_back(std::move(item));
                cond.wakeOne();
                return true;
            }
        }
        abandon(item, "thread pool is shutting down");
        return false;
    }

    void stop()
    {
        QList<ThreadPoolWorkItem> dropped;
        {
            QMutexLocker locker(&mutex);
            exiting = true;
            dropped.swap(queue);
        }
        cond.wakeAll();
        wait();
        // Queued but never-started work is dropped instead of drained, so shutdown cannot be
        // dragged out by long tasks.
        for (ThreadPoolWorkItem &item : dropped) {
            abandon(item, "thread pool is shutting down");
        }
    }

protected:
    void run() override
    {
        while (true) {
            ThreadPoolWorkItem item;
            {
                QMutexLocker locker(&mutex);
                while (queue.isEmpty() && !exiting) {
                    cond.wait(&mutex);
                }
                if (queue.isEmpty()) {
                    return;
                }
                item = queue.takeFirst();
            }
            QPointer<EventLoopCoroutine> loop = item.eventloop;
            if (loop.isNull()) {
                // The submitting loop is gone: the task was never started, and neither the waiters
                // nor the idle list can be touched through it. Report the drop and free the slot.
                abandon(item, "the submitting event loop was destroyed before the task started");
                return;
            }
            try {
                item.makeResult();
            } catch (...) {
                *item.error = current_exception();
            }
            QSharedPointer<Event> done = item.done;
            function<void()> onRan = std::move(item.onRan);
            loop->callLaterThreadSafe(0, new LambdaFunctor([done, onRan]() {
                onRan();
                done->set();
            }));
        }
    }

private:
    // Drop a task that never ran: record why and wake its waiter. Event::set() has to run on the
    // submitting loop, otherwise the wakeup lands in another thread's lazily created, never
    // driven loop. Only the semaphore slot is released here: the worker that rejected the task is
    // on its way out, so putting it back on the idle list would hand a dead thread to the next
    // submitter and strand its task.
    static void abandon(ThreadPoolWorkItem &item, const char *reason)
    {
        *item.error = make_exception_ptr(std::runtime_error(reason));
        QSharedPointer<Event> done = item.done;
        QPointer<EventLoopCoroutine> loop = item.eventloop;
        if (loop.isNull()) {
            item.onDropped();
            done->set();
            return;
        }
        function<void()> onDropped = std::move(item.onDropped);
        loop->callLaterThreadSafe(0, new LambdaFunctor([done, onDropped]() {
            onDropped();
            done->set();
        }));
    }

    QMutex mutex;
    QWaitCondition cond;
    QList<ThreadPoolWorkItem> queue;
    bool exiting = false;
};

class ThreadPoolPrivate
{
public:
    QList<QSharedPointer<ThreadPoolWorkThread>> idle;
    QList<QSharedPointer<ThreadPoolWorkThread>> workers;
    QSharedPointer<Semaphore> semaphore;
    shared_ptr<atomic<bool>> alive;
};

ThreadPool::ThreadPool(int threads)
    : d_ptr(new ThreadPoolPrivate())
{
    Q_D(ThreadPool);
    d->semaphore = QSharedPointer<Semaphore>::create(
            threads <= 0 ? static_cast<int>(QThread::idealThreadCount() * 2 + 1) : threads);
    d->alive = make_shared<atomic<bool>>(true);
}

ThreadPool::~ThreadPool()
{
    Q_D(ThreadPool);
    d->alive->store(false);
    for (const QSharedPointer<ThreadPoolWorkThread> &thread : d->workers) {
        thread->stop();
    }
    delete d_ptr;
}

// Returns nullptr when the caller may use the pool, otherwise the reason to report.
//
// Checked up front, and not only inside submit(), because map() and each() run every task in a
// spawned coroutine and the coroutine runner swallows whatever is thrown there (run_stub's
// catch-all). A per-task rejection would leave the caller with default-constructed results and
// no error at all.
//
// Both rejected cases used to end in a silent hang rather than a diagnosable failure. With no
// loop on this thread, EventLoopCoroutine::get() lazily creates one that is never driven, so the
// completion wakeup is posted to a loop that never runs it and the waiter never wakes. Waiting
// from the loop coroutine itself leaves nobody to drive it.
//
// The core loop is probed with its non-creating accessor: the Qt-level currentLoop() is only
// populated once getOrCreate() registered it, so testing that would reject valid submissions.
// The old Q_ASSERT was compiled out in RelWithDebInfo (-DNDEBUG), and it called get() before
// asserting -- creating the very loop it meant to guard against.
//
// Only "a loop exists and we are not it" is checked: d->idle / d->workers are mutated without a
// lock, so the stricter rule -- every submit comes from the single loop that owns this pool --
// remains a caller precondition, not something enforced here.
const char *ThreadPool::loopViolation()
{
    const std::shared_ptr<QTNG_NAMESPACE::EventLoopCoroutine> coreLoop = QTNG_NAMESPACE::currentLoop()->get();
    if (!coreLoop) {
        return "ThreadPool must be called from a coroutine event loop";
    }
    if (coreLoop.get() == QTNG_NAMESPACE::BaseCoroutine::current()) {
        return "ThreadPool must not be called from the event loop coroutine";
    }
    return nullptr;
}

ThreadPool::SubmitResult ThreadPool::submit(std::function<void()> func)
{
    Q_D(ThreadPool);
    SubmitResult result;
    result.done = QSharedPointer<Event>::create();
    result.error = make_shared<exception_ptr>();

    auto reject = [&result](const char *why) {
        *result.error = make_exception_ptr(std::runtime_error(why));
        result.done->set();
        return result;
    };

    if (const char *why = loopViolation()) {
        return reject(why);
    }

    if (!d->semaphore->tryAcquire(UINT_MAX)) {
        return reject("thread pool semaphore is invalid");
    }
    if (!d->alive->load()) {
        d->semaphore->release();
        return reject("thread pool is shutting down");
    }
    QSharedPointer<ThreadPoolWorkThread> thread;
    if (d->idle.isEmpty()) {
        thread = QSharedPointer<ThreadPoolWorkThread>::create();
        thread->start();
        d->workers.push_back(thread);
    } else {
        thread = d->idle.takeFirst();
    }

    ThreadPoolWorkItem item;
    item.makeResult = std::move(func);
    item.done = result.done;
    item.error = result.error;
    item.eventloop = EventLoopCoroutine::get();

    QSharedPointer<Semaphore> sem = d->semaphore;
    shared_ptr<atomic<bool>> token = d->alive;
    QList<QSharedPointer<ThreadPoolWorkThread>> *idle = &d->idle;
    item.onDropped = [sem]() {
        sem->release();
    };
    item.onRan = [idle, thread, token, sem]() {
        sem->release();
        if (token->load()) {
            idle->push_back(thread);
        }
    };
    thread->call(std::move(item));
    return result;
}

void ThreadPool::call(std::function<void()> func)
{
    SubmitResult result = submit(std::move(func));
    result.done->tryWait();
    if (*result.error) {
        rethrow_exception(*result.error);
    }
}

QSharedPointer<Event> ThreadPool::spawn(const std::function<void()> &func)
{
    SubmitResult result = submit([func] {
        try {
            func();
        } catch (const exception &e) {
            qWarning("thread pool task threw std::exception: %s", e.what());
        } catch (...) {
            qWarning("thread pool task threw an unknown exception");
        }
    });
    // spawn() never throws to the caller, but a rejected submit must not vanish either: the task
    // never ran, yet the caller is handed an already-set Event. Log the actual reason.
    if (*result.error) {
        try {
            rethrow_exception(*result.error);
        } catch (const exception &e) {
            qWarning("thread pool rejected a task: %s", e.what());
        } catch (...) {
            qWarning("thread pool rejected a task");
        }
    }
    return result.done;
}

}  // namespace QTNETWORKNG_NAMESPACE
