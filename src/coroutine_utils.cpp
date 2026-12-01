#include "qtng/utils/platform.h"

#include <atomic>
#include <cassert>
#include <condition_variable>
#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <unordered_set>

#ifdef NG_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/wait.h>
#endif

#include "qtng/coroutine_utils.h"
#include "qtng/coroutine.h"
#include "qtng/private/coroutine_utils_p.h"
#include "qtng/eventloop.h"
#include "qtng/utils/logging.h"

using namespace std;

NG_LOGGER("qtng.coroutine");

QTNG_NAMESPACE_BEGIN

void ngThreadEntry(NgThread *self)
{
    self->run();
    self->finished.store(true);
    self->notifyFinished();
}

NgThread::~NgThread()
{
    if (thread.joinable()) {
        // Joining the current thread would self-deadlock (EDEADLK); detach
        // instead. Callers must not destroy a still-running NgThread from another
        // thread without joining first (ThreadPool joins its workers in its
        // destructor; CoroutineThread joins in wait()).
        if (thread.get_id() == std::this_thread::get_id()) {
            thread.detach();
        } else {
            thread.join();
        }
    }
}

void NgThread::start()
{
    if (started.exchange(true)) {
        return;
    }
    finished.store(false);
    thread = std::thread(ngThreadEntry, this);
}

void NgThread::wait()
{
    if (thread.joinable()) {
        thread.join();
    }
}

void NgThread::addFinishedCallback(const function<void()> &callback)
{
    {
        lock_guard<mutex> lock(finishedCallbacksMutex);
        if (!finished.load()) {
            finishedCallbacks.push_back(callback);
            return;
        }
    }
    // The thread has already finished; invoke the callback inline so the waiter
    // never observes a missing notification due to a TOCTOU race with isFinished().
    callback();
}

void NgThread::notifyFinished()
{
    vector<function<void()>> callbacks;
    {
        lock_guard<mutex> lock(finishedCallbacksMutex);
        callbacks.swap(finishedCallbacks);
    }
    for (const function<void()> &callback : callbacks) {
        callback();
    }
}

bool LambdaFunctor::operator()()
{
    callback();
    return true;
}

class MarkDoneFunctor : public Functor
{
public:
    explicit MarkDoneFunctor(const shared_ptr<Event> &done)
        : done(done)
    {
    }
    bool operator()() override;

    shared_ptr<Event> done;
};

bool MarkDoneFunctor::operator()()
{
    done->set();
    return true;
}

ThreadPool &sharedThreadPool()
{
    // Process-lifetime pool: never destroyed, so workers are not joined during
    // static teardown (the event loop is already gone by then).
    static ThreadPool *const pool = new ThreadPool;
    return *pool;
}

shared_ptr<Event> spawnInThread(const function<void()> &func)
{
    return sharedThreadPool().spawn(func);
}

void callInThread(const function<void()> &func)
{
    sharedThreadPool().call(func);
}

class CoroutineThreadPrivate : public NgThread
{
public:
    explicit CoroutineThreadPrivate(uint32_t capacity)
        : tasks(capacity)
    {
    }
    void run() override
    {
        shared_ptr<EventLoopCoroutine> loop = currentLoop()->getOrCreate();
        shared_ptr<Coroutine> worker(Coroutine::spawn([this] {
            CoroutineGroup operations;
            while (true) {
                function<void()> f = tasks.get();
                if (!f) {
                    return;
                }
                operations.spawn(f);
            }
        }));
        loop->runUntil(worker.get());
    }
    void apply(const function<void()> &f) { tasks.put(f); }

private:
    ThreadQueue<function<void()>> tasks;
};

CoroutineThread::CoroutineThread(uint32_t capacity)
    : dd_ptr(new CoroutineThreadPrivate(capacity))
{
}

CoroutineThread::~CoroutineThread()
{
    delete dd_ptr;
}

void CoroutineThread::start()
{
    dd_ptr->start();
}

void CoroutineThread::wait()
{
    dd_ptr->wait();
}

bool CoroutineThread::isFinished() const
{
    return dd_ptr->isFinished();
}

void CoroutineThread::apply(const function<void()> &f)
{
    dd_ptr->apply(f);
}

bool waitThread(std::thread &thread)
{
    if (!thread.joinable()) {
        return true;
    }
    // std::thread has no "finished" notification, so perform the join on a
    // dedicated worker thread (via callInThread) while the calling coroutine
    // yields on an Event. This keeps the event loop responsive instead of
    // blocking the OS thread on thread.join().
    return callInThread<bool>([&thread] {
        thread.join();
        return true;
    });
}

#ifdef NG_OS_UNIX
bool waitProcessPid(std::int64_t pid)
{
    if (pid <= 0) {
        return false;
    }
    const int nativePid = static_cast<int>(pid);
    return callInThread<bool>([nativePid] {
        int wstatus = 0;
        return waitpid(nativePid, &wstatus, 0) == nativePid;
    });
}
#elif defined(NG_OS_WIN)
bool waitProcessPid(std::int64_t pid)
{
    if (pid <= 0) {
        return false;
    }
    HANDLE handle = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid));
    if (!handle) {
        return false;
    }
    return callInThread<bool>([handle] {
        const bool exited = WaitForSingleObject(handle, INFINITE) == WAIT_OBJECT_0;
        CloseHandle(handle);
        return exited;
    });
}
#endif

CoroutineGroup::CoroutineGroup()
    : alive(make_shared<atomic<bool>>(true))
{
}

CoroutineGroup::~CoroutineGroup()
{
    alive->store(false);
    killall(true);
}

bool CoroutineGroup::add(shared_ptr<Coroutine> coroutine, const string &name)
{
    if (!name.empty()) {
        if (get(name)) {
            return false;
        }
        coroutine->setObjectName(name);
    }
    shared_ptr<atomic<bool>> token = alive;
    coroutine->finished.addCallback([token, this](BaseCoroutine *coroutine) {
        if (!token->load()) {
            return;
        }
        deleteCoroutine(coroutine);
    });
    coroutines.insert(coroutine);
    return true;
}

shared_ptr<Coroutine> CoroutineGroup::get(const string &name)
{
    for (const shared_ptr<Coroutine> &coroutine : coroutines) {
        if (coroutine->objectName() == name) {
            return coroutine;
        }
    }
    return shared_ptr<Coroutine>();
}

bool CoroutineGroup::has(const string &name)
{
    return static_cast<bool>(get(name));
}

bool CoroutineGroup::isCurrent(const string &name)
{
    for (const shared_ptr<Coroutine> &coroutine : coroutines) {
        if (coroutine->objectName() == name && coroutine.get() == Coroutine::current()) {
            return true;
        }
    }
    return false;
}

bool CoroutineGroup::kill(const string &name, bool join)
{
    shared_ptr<Coroutine> found = get(name);
    if (found) {
        if (found.get() == Coroutine::current()) {
            ngWarning() << "killing current coroutine?";
        } else {
            if (join) {
                if (found->isRunning()) {
                    found->setPrevious(BaseCoroutine::current());
                    found->raise(new CoroutineExitException());
                } else {
                    found->kill();
                }
            } else {
                found->kill();
            }
            return true;
        }
    }
    return false;
}

bool CoroutineGroup::killall(bool join)
{
    bool done = false;
    unordered_set<shared_ptr<Coroutine>> copy = coroutines;
    if (join) {
        BaseCoroutine *current = BaseCoroutine::current();
        for (shared_ptr<Coroutine> coroutine : copy) {
            if (coroutine.get() == Coroutine::current()) {
                continue;
            }
            if (coroutine->isRunning()) {
                coroutine->setPrevious(current);
                coroutine->raise(new CoroutineExitException());
            } else {
                coroutine->kill();
            }
            done = true;
        }
    } else {
        for (shared_ptr<Coroutine> coroutine : copy) {
            if (coroutine.get() == Coroutine::current()) {
                continue;
            }
            coroutine->kill();
            done = true;
        }
    }
    return done;
}

bool CoroutineGroup::join(const string &name)
{
    shared_ptr<Coroutine> found = get(name);
    if (found) {
        if (found.get() == Coroutine::current()) {
            ngWarning() << "joining current coroutine?";
        } else {
            found->join();
            return true;
        }
    }
    return false;
}

bool CoroutineGroup::joinall()
{
    bool hasCoroutines = !coroutines.empty();
    unordered_set<shared_ptr<Coroutine>> copy = coroutines;
    for (shared_ptr<Coroutine> coroutine : copy) {
        if (coroutine.get() == Coroutine::current()) {
            continue;
        }
        coroutine->join();
    }
    return hasCoroutines;
}

shared_ptr<Coroutine> CoroutineGroup::any()
{
    shared_ptr<ValueEvent<shared_ptr<Coroutine>>> event = make_shared<ValueEvent<shared_ptr<Coroutine>>>();

    vector<pair<weak_ptr<Coroutine>, int>> toRemove;
    for (shared_ptr<Coroutine> c : coroutines) {
        weak_ptr<Coroutine> cw = c;
        int callbackId = c->finished.addCallback([event, cw](BaseCoroutine *) { event->send(cw.lock()); });
        toRemove.emplace_back(cw, callbackId);
    }
    try {
        shared_ptr<Coroutine> c = event->tryWait();
        for (const pair<weak_ptr<Coroutine>, int> &item : toRemove) {
            if (shared_ptr<Coroutine> cc = item.first.lock()) {
                cc->finished.remove(item.second);
            }
        }
        return c;
    } catch (...) {
        for (const pair<weak_ptr<Coroutine>, int> &item : toRemove) {
            if (shared_ptr<Coroutine> cc = item.first.lock()) {
                cc->finished.remove(item.second);
            }
        }
        throw;
    }
}

class DeleteCoroutineFunctor : public Functor
{
public:
    ~DeleteCoroutineFunctor() override = default;
    bool operator()() override;
    shared_ptr<BaseCoroutine> coroutine;
};

bool DeleteCoroutineFunctor::operator()()
{
    return true;
}

void CoroutineGroup::deleteCoroutine(BaseCoroutine *baseCoroutine)
{
    Coroutine *coroutine = dynamic_cast<Coroutine *>(baseCoroutine);
    assert(coroutine != nullptr);
    shared_ptr<Coroutine> c = coroutine->shared_from_this();
    DeleteCoroutineFunctor *callback = new DeleteCoroutineFunctor();
    callback->coroutine = c;
    EventLoopCoroutine::get()->callLater(0, callback);
    coroutines.erase(c);
}

class ThreadPoolWorkItem
{
public:
    ThreadPoolWorkItem()
        : done(make_shared<Event>())
        , error(make_shared<exception_ptr>())
    {
    }
    function<void()> makeResult;
    function<void()> onRan;
    function<void()> onDropped;
    shared_ptr<Event> done;
    weak_ptr<EventLoopCoroutine> eventloop;
    shared_ptr<exception_ptr> error;
};

class ThreadPool::WorkThread : public NgThread
{
public:
    WorkThread() = default;
    ThreadPool::SubmitResult enqueue(function<void()> func, function<void()> onRan, function<void()> onDropped);
    void kill();

private:
    void run() override;
    static void abandon(ThreadPoolWorkItem &item, const char *reason);

    deque<ThreadPoolWorkItem> queue;
    mutex queueMutex;
    condition_variable hasWork;
    atomic<bool> exiting{false};
};

ThreadPool::SubmitResult ThreadPool::WorkThread::enqueue(function<void()> func, function<void()> onRan,
                                                         function<void()> onDropped)
{
    ThreadPoolWorkItem item;
    item.makeResult = std::move(func);
    item.onRan = std::move(onRan);
    item.onDropped = std::move(onDropped);
    item.eventloop = currentLoop()->get();
    SubmitResult result;
    result.done = item.done;
    result.error = item.error;
    {
        lock_guard<mutex> lock(queueMutex);
        if (!exiting.load()) {
            queue.push_back(std::move(item));
            hasWork.notify_all();
            return result;
        }
    }
    abandon(item, "thread pool is shutting down");
    return result;
}

void ThreadPool::WorkThread::kill()
{
    deque<ThreadPoolWorkItem> dropped;
    {
        lock_guard<mutex> lock(queueMutex);
        exiting.store(true);
        dropped.swap(queue);
    }
    hasWork.notify_all();
    wait();
    // Queued-but-not-started work is dropped on shutdown instead of being drained forever.
    for (ThreadPoolWorkItem &item : dropped) {
        abandon(item, "thread pool is shutting down");
    }
}

// Report the dropped task as failed and wake its waiter. Event::set() must run on the
// submitting loop; calling it from here would post the notification to this thread's
// lazily created, never driven loop. Only the semaphore slot is released: the worker that
// rejected the task is on its way out, so recycling it would hand a dead thread to the next
// submitter and strand its task.
void ThreadPool::WorkThread::abandon(ThreadPoolWorkItem &item, const char *reason)
{
    *item.error = make_exception_ptr(runtime_error(reason));
    shared_ptr<EventLoopCoroutine> loop = item.eventloop.lock();
    function<void()> onDropped = std::move(item.onDropped);
    shared_ptr<Event> done = item.done;
    if (!loop) {
        onDropped();
        done->set();
        return;
    }
    loop->callLaterThreadSafe(0, new LambdaFunctor([onDropped, done]() {
        onDropped();
        done->set();
    }));
}

void ThreadPool::WorkThread::run()
{
    while (true) {
        ThreadPoolWorkItem item;
        {
            unique_lock<mutex> lock(queueMutex);
            hasWork.wait(lock, [this] { return exiting.load() || !queue.empty(); });
            if (queue.empty()) {
                return;
            }
            item = std::move(queue.front());
            queue.pop_front();
        }
        shared_ptr<EventLoopCoroutine> loop = item.eventloop.lock();
        if (!loop) {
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
        function<void()> onRan = std::move(item.onRan);
        shared_ptr<Event> done = item.done;
        loop->callLaterThreadSafe(0, new LambdaFunctor([onRan, done]() {
            onRan();
            done->set();
        }));
    }
}

ThreadPool::ThreadPool(int threads)
    : alive(make_shared<atomic<bool>>(true))
{
    if (threads <= 0) {
        unsigned int n = thread::hardware_concurrency();
        if (n == 0) {
            n = 4;
        }
        semaphore = make_shared<Semaphore>(static_cast<int>(n * 2 + 1));
    } else {
        semaphore = make_shared<Semaphore>(threads);
    }
}

ThreadPool::~ThreadPool()
{
    alive->store(false);
    for (shared_ptr<WorkThread> &thread : workers) {
        thread->kill();
    }
}

// Returns nullptr when the caller may use the pool, otherwise the reason to report.
//
// Checked up front, and not only inside submit(), because map() and each() run every task in a
// spawned coroutine and the coroutine runner swallows whatever is thrown there (run_stub's
// catch-all). A per-task rejection would leave the caller with default-constructed results and
// no error at all.
//
// Both rejected cases used to end in a silent hang rather than a diagnosable failure. Without a
// loop on this thread, EventLoopCoroutine::get() lazily creates one that is never driven, so the
// completion wakeup is posted to a loop that never runs it and the waiter never wakes. Waiting
// from the loop coroutine itself leaves nobody to drive the loop.
//
// Only "a loop exists and we are not it" is checked: idle / workers are mutated without a lock,
// so the stricter rule -- every submit comes from the single loop that owns this pool -- remains
// a caller precondition, not something enforced here.
const char *ThreadPool::loopViolation()
{
    const shared_ptr<EventLoopCoroutine> coreLoop = currentLoop()->get();
    if (!coreLoop) {
        return "ThreadPool must be called from a coroutine event loop";
    }
    if (coreLoop.get() == BaseCoroutine::current()) {
        return "ThreadPool must not be called from the event loop coroutine";
    }
    return nullptr;
}

ThreadPool::SubmitResult ThreadPool::submit(function<void()> func)
{
    auto rejected = [](const char *why) {
        SubmitResult result;
        result.done = make_shared<Event>();
        result.error = make_shared<exception_ptr>();
        *result.error = make_exception_ptr(runtime_error(why));
        result.done->set();
        return result;
    };
    shared_ptr<Semaphore> sem = semaphore;
    if (const char *why = loopViolation()) {
        return rejected(why);
    }
    if (!sem->tryAcquire()) {
        return rejected("thread pool semaphore is invalid");
    }
    if (!alive->load()) {
        sem->release();
        return rejected("thread pool is shutting down");
    }
    shared_ptr<WorkThread> thread;
    if (idle.empty()) {
        thread = make_shared<WorkThread>();
        thread->start();
        workers.push_back(thread);
    } else {
        thread = idle.front();
        idle.erase(idle.begin());
    }
    shared_ptr<atomic<bool>> token = alive;
    function<void()> onRan = [this, thread, token, sem]() {
        sem->release();
        // ~ThreadPool kills every worker in `workers`; do not join from here.
        if (token->load()) {
            idle.push_back(thread);
        }
    };
    function<void()> onDropped = [sem]() {
        sem->release();
    };
    return thread->enqueue(std::move(func), std::move(onRan), std::move(onDropped));
}

void ThreadPool::call(function<void()> func)
{
    SubmitResult result = submit(std::move(func));
    result.done->tryWait();
    if (*result.error) {
        rethrow_exception(*result.error);
    }
}

shared_ptr<Event> ThreadPool::spawn(const function<void()> &func)
{
    SubmitResult result = submit([func] {
        try {
            func();
        } catch (const exception &e) {
            ngWarning() << "thread pool task threw std::exception:" << e.what();
        } catch (...) {
            ngWarning() << "thread pool task threw an unknown exception";
        }
    });
    // spawn() never throws to the caller, but a rejected submit must not vanish either: the task
    // never ran, yet the caller is handed an already-set Event. Log the actual reason.
    if (*result.error) {
        try {
            rethrow_exception(*result.error);
        } catch (const exception &e) {
            ngWarning() << "thread pool rejected a task:" << e.what();
        } catch (...) {
            ngWarning() << "thread pool rejected a task";
        }
    }
    return result.done;
}

QTNG_NAMESPACE_END