#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <set>

#include "qtng/eventloop.h"
#include "qtng/utils/platform.h"
#include "qtng/private/eventloop_p.h"
#include "qtng/locks.h"
#include "qtng/utils/logging.h"
#include "stack_pool.h"

using namespace std;

NG_LOGGER("qtng.eventloop");

QTNG_NAMESPACE_BEGIN

namespace {

CurrentLoopStorage *currentLoopStorageInstance()
{
    static CurrentLoopStorage storage;
    return &storage;
}

#ifdef NG_OS_UNIX
class StackSweepFunctor : public Functor
{
public:
    bool operator()() override
    {
        stack_pool::sweep();
        return true;
    }
};
#endif

}  // namespace

CurrentLoopStorage *currentLoop()
{
    return currentLoopStorageInstance();
}

class CoroutineSpawnHelper : public Coroutine
{
public:
    explicit CoroutineSpawnHelper(function<void()> f)
        : f(make_unique<function<void()>>(std::move(f)))
    {
    }
    ~CoroutineSpawnHelper() override = default;
    void run() override
    {
        (*f)();
        f.reset();
    }

private:
    unique_ptr<function<void()>> f;
};

Coroutine *Coroutine::spawn(function<void()> f)
{
    Coroutine *c = new CoroutineSpawnHelper(std::move(f));
    c->start();
    return c;
}

Functor::~Functor() { }

bool DoNothingFunctor::operator()()
{
    return false;
}

YieldCurrentFunctor::YieldCurrentFunctor()
{
    coroutine = BaseCoroutine::current();
}

bool YieldCurrentFunctor::operator()()
{
    if (!coroutine) {
        ngDebug() << "coroutine is deleted while YieldCurrentFunctor called.";
        return false;
    }
    try {
        return coroutine->yield();
    } catch (CoroutineException &e) {
        ngDebug() << "do not send exception to event loop, just delete event loop:" << e.what();
    }
    return false;
}

EventLoopCoroutinePrivate::EventLoopCoroutinePrivate(EventLoopCoroutine *q)
    : q_ptr(q)
    , loopCoroutine(nullptr)
{
}

EventLoopCoroutinePrivate::~EventLoopCoroutinePrivate() { }

EventLoopCoroutine::EventLoopCoroutine(EventLoopCoroutinePrivate *d, size_t stackSize)
    : BaseCoroutine(BaseCoroutine::current(), stackSize)
    , dd_ptr(d)
{
}

EventLoopCoroutine::~EventLoopCoroutine()
{
    delete dd_ptr;
}

EventLoopCoroutine *EventLoopCoroutine::get()
{
    return currentLoopStorageInstance()->getOrCreate().get();
}

void EventLoopCoroutine::run()
{
    EventLoopCoroutinePrivate *d = d_func();
#ifdef NG_OS_UNIX
    // Reclaim stacks that have been idle for more than kStackIdleTimeoutMs. The
    // sweep timer lives for exactly as long as the loop does, so without an
    // event loop the pool is never swept (cached stacks then stay until the
    // thread exits or a capacity limit is hit).
    const int sweepId = callRepeat(static_cast<uint32_t>(stack_pool::kStackIdleTimeoutMs), new StackSweepFunctor());
    d->run();
    cancelCall(sweepId);
#else
    d->run();
#endif
}

int EventLoopCoroutine::createWatcher(EventType event, intptr_t fd, Functor *callback)
{
    return d_func()->createWatcher(event, fd, callback);
}

void EventLoopCoroutine::startWatcher(int watcherId)
{
    d_func()->startWatcher(watcherId);
}

void EventLoopCoroutine::stopWatcher(int watcherId)
{
    d_func()->stopWatcher(watcherId);
}

void EventLoopCoroutine::removeWatcher(int watcherId)
{
    d_func()->removeWatcher(watcherId);
}

void EventLoopCoroutine::triggerIoWatchers(intptr_t fd)
{
    d_func()->triggerIoWatchers(fd);
}

int EventLoopCoroutine::callLater(uint32_t msecs, Functor *callback)
{
    return d_func()->callLater(msecs, callback);
}

void EventLoopCoroutine::callLaterThreadSafe(uint32_t msecs, Functor *callback)
{
    d_func()->callLaterThreadSafe(msecs, callback);
}

int EventLoopCoroutine::callRepeat(uint32_t msecs, Functor *callback)
{
    return d_func()->callRepeat(msecs, callback);
}

void EventLoopCoroutine::cancelCall(int callbackId)
{
    d_func()->cancelCall(callbackId);
}

int EventLoopCoroutine::exitCode()
{
    return d_func()->exitCode();
}

bool EventLoopCoroutine::runUntil(BaseCoroutine *coroutine)
{
    return d_func()->runUntil(coroutine);
}

bool EventLoopCoroutine::yield()
{
    EventLoopCoroutinePrivate *d = d_func();
    if (d->loopCoroutine) {
        return d->loopCoroutine->yield();
    }
    return BaseCoroutine::yield();
}

namespace {

EventLoopFactory &defaultEventLoopFactoryInstance()
{
    // Function-local static: std::function's default constructor is not constexpr in C++11, so a
    // namespace-scope factory would be dynamically initialized in an unspecified order relative to
    // the Qt binding's auto-registration. Initializing on first use avoids that ordering trap.
    static EventLoopFactory factory;
    return factory;
}

std::map<int, EventLoopFactory> &eventLoopFactoriesInstance()
{
    static std::map<int, EventLoopFactory> factories;
    return factories;
}

std::atomic<int> &preferredEventLoopTypeInstance()
{
    // 0 == not specified; otherwise a QTNG_NAMESPACE::EventLoopType value.
    static std::atomic<int> type(0);
    return type;
}

}  // namespace

void setEventLoopFactory(EventLoopFactory factory)
{
    defaultEventLoopFactoryInstance() = std::move(factory);
}

void useEventloop(EventLoopType type)
{
    preferredEventLoopTypeInstance().store(static_cast<int>(type), std::memory_order_relaxed);
}

void registerEventLoop(EventLoopType type, EventLoopFactory factory)
{
    eventLoopFactoriesInstance()[static_cast<int>(type)] = std::move(factory);
}

shared_ptr<EventLoopCoroutine> CurrentLoopStorage::getOrCreate()
{
    shared_ptr<EventLoopCoroutine> eventLoop;
    if (storage.hasLocalData()) {
        eventLoop = storage.localData();
        if (eventLoop) {
            return eventLoop;
        }
    }

    // An explicit useEventloop() call wins over the default factory: look up the registered
    // factory for the requested type first (a nullptr result falls back to the default backend,
    // e.g. when a Qt loop is requested from a non-GUI thread).
    EventLoopFactory factory;
    const int preferredType = preferredEventLoopTypeInstance().load(std::memory_order_relaxed);
    if (preferredType != 0) {
        const std::map<int, EventLoopFactory> &factories = eventLoopFactoriesInstance();
        const std::map<int, EventLoopFactory>::const_iterator it = factories.find(preferredType);
        if (it != factories.end()) {
            factory = it->second;
        }
    } else {
        factory = defaultEventLoopFactoryInstance();
    }

    if (factory) {
        eventLoop = factory();
        if (eventLoop) {
            storage.setLocalData(eventLoop);
            return eventLoop;
        }
    }

#if defined(QTNG_USE_EV)
    eventLoop = make_shared<EvEventLoopCoroutine>();
    eventLoop->setObjectName("libev_eventloop_coroutine");
    storage.setLocalData(eventLoop);
#elif defined(QTNG_USE_WIN)
    eventLoop = make_shared<WinEventLoopCoroutine>();
    eventLoop->setObjectName("win_eventloop_coroutine");
    storage.setLocalData(eventLoop);
#else
#  error "No event loop backend configured"
#endif
    return eventLoop;
}

shared_ptr<EventLoopCoroutine> CurrentLoopStorage::get()
{
    if (storage.hasLocalData()) {
        return storage.localData();
    }
    return shared_ptr<EventLoopCoroutine>();
}

void CurrentLoopStorage::set(shared_ptr<EventLoopCoroutine> eventLoop)
{
    storage.setLocalData(eventLoop);
}

void CurrentLoopStorage::clean()
{
    if (storage.hasLocalData()) {
        storage.setLocalData(shared_ptr<EventLoopCoroutine>());
    }
}

ScopedIoWatcher::ScopedIoWatcher(EventLoopCoroutine::EventType event, intptr_t fd)
    : event(event)
    , fd(fd)
    , watcherId(0)
{
}

bool ScopedIoWatcher::start()
{
    shared_ptr<EventLoopCoroutine> eventLoop = currentLoopStorageInstance()->getOrCreate();
    if (watcherId <= 0) {
        watcherId = eventLoop->createWatcher(event, fd, new YieldCurrentFunctor());
    }
    eventLoop->startWatcher(watcherId);
    return eventLoop->yield();
}

ScopedIoWatcher::~ScopedIoWatcher()
{
    if (watcherId > 0) {
        shared_ptr<EventLoopCoroutine> eventLoop = currentLoopStorageInstance()->getOrCreate();
        eventLoop->removeWatcher(watcherId);
    }
}

struct KillCoroutineFunctor;
struct StartCoroutineFunctor;

class CoroutinePrivate
{
public:
    explicit CoroutinePrivate(Coroutine *q)
        : q_ptr(q)
        , callbackId(0)
    {
        q->finished.addCallback([this](BaseCoroutine *) { finishedEvent.set(); });
    }
    ~CoroutinePrivate();

    Coroutine *q_func() { return q_ptr; }
    const Coroutine *q_func() const { return q_ptr; }

    Coroutine * const q_ptr;
    Event finishedEvent;
    int callbackId;
    std::set<KillCoroutineFunctor *> pendingKills;
    std::set<StartCoroutineFunctor *> pendingStarts;

    friend struct StartCoroutineFunctor;
    friend struct KillCoroutineFunctor;
};

struct StartCoroutineFunctor : public Functor
{
    explicit StartCoroutineFunctor(CoroutinePrivate *cp)
        : cp(cp)
    {
        if (cp) {
            cp->pendingStarts.insert(this);
        }
    }
    ~StartCoroutineFunctor() override
    {
        if (cp) {
            cp->pendingStarts.erase(this);
        }
    }
    CoroutinePrivate *cp;
    bool operator()() override
    {
        if (!cp) {
            return false;
        }
        cp->callbackId = 0;
        if (cp->q_func()->state() != BaseCoroutine::Initialized) {
            return false;
        }
        cp->q_func()->yield();
        return true;
    }
};

struct KillCoroutineFunctor : public Functor
{
    KillCoroutineFunctor(CoroutinePrivate *cp, CoroutineException *e)
        : cp(cp)
        , e(e)
    {
        if (cp) {
            cp->pendingKills.insert(this);
        }
    }
    ~KillCoroutineFunctor() override
    {
        if (cp) {
            cp->pendingKills.erase(this);
        }
        if (e) {
            delete e;
        }
    }
    CoroutinePrivate *cp;
    CoroutineException *e;
    bool operator()() override
    {
        if (!cp) {
            delete e;
            e = nullptr;
            return false;
        }
        if (cp->q_func()->state() != BaseCoroutine::Started) {
            delete e;
        } else {
            cp->q_func()->raise(e);
        }
        e = nullptr;
        return true;
    }
};

CoroutinePrivate::~CoroutinePrivate()
{
    for (KillCoroutineFunctor *functor : pendingKills) {
        functor->cp = nullptr;
    }
    for (StartCoroutineFunctor *functor : pendingStarts) {
        functor->cp = nullptr;
    }
}

Coroutine::Coroutine(size_t stackSize)
    : BaseCoroutine(nullptr, stackSize)
    , d_ptr(new CoroutinePrivate(this))
{
}

Coroutine::~Coroutine()
{
    delete d_ptr;
}

Coroutine *Coroutine::start(uint32_t msecs)
{
    CoroutinePrivate *d = d_func();
    if (d->callbackId > 0 || isRunning() || isFinished()) {
        return this;
    }
    d->callbackId = EventLoopCoroutine::get()->callLater(msecs, new StartCoroutineFunctor(d));
    return this;
}

void Coroutine::kill(CoroutineException *e, uint32_t msecs)
{
    CoroutinePrivate *d = d_func();
    if (!e) {
        e = new CoroutineExitException();
    }
    EventLoopCoroutine *c = EventLoopCoroutine::get();
    if (state() == Coroutine::Initialized) {
        if (dynamic_cast<CoroutineExitException *>(e)) {
            if (d->callbackId > 0) {
                EventLoopCoroutine::get()->cancelCall(d->callbackId);
                d->callbackId = 0;
            }
            setState(Coroutine::Stopped);
            delete e;
            finished.callback(this);
        } else {
            if (d->callbackId == 0) {
                d->callbackId = c->callLater(msecs, new StartCoroutineFunctor(d));
            }
            c->callLater(msecs, new KillCoroutineFunctor(d, e));
        }
    } else if (isFinished()) {
        delete e;
    } else if (isRunning()) {
        c->callLater(msecs, new KillCoroutineFunctor(d, e));
    } else {
        ngWarning() << "invalid state while kiling coroutine.";
        delete e;
    }
}

void Coroutine::run()
{
    CoroutinePrivate *d = d_func();
    d->callbackId = 0;
}

void Coroutine::cleanup()
{
    if (previous()) {
        previous()->yield();
    } else {
        EventLoopCoroutine::get()->yield();
    }
}

bool Coroutine::join()
{
    CoroutinePrivate *d = d_func();
    if (state() == BaseCoroutine::Initialized || state() == BaseCoroutine::Started) {
        bool ok;
        if (!dynamic_cast<Coroutine *>(BaseCoroutine::current())) {
            ok = EventLoopCoroutine::get()->runUntil(this);
        } else {
            ok = d->finishedEvent.tryWait();
        }
        if (ok) {
            setState(Joined);
        }
        return ok;
    }
    return true;
}

Coroutine *Coroutine::current()
{
    BaseCoroutine *c = BaseCoroutine::current();
    return dynamic_cast<Coroutine *>(c);
}

struct ScopedCallLater
{
    explicit ScopedCallLater(int callbackId)
        : callbackId(callbackId)
    {
    }
    ~ScopedCallLater() { EventLoopCoroutine::get()->cancelCall(callbackId); }
    int callbackId;
};

void Coroutine::msleep(uint32_t msecs)
{
    int callbackId = EventLoopCoroutine::get()->callLater(msecs, new YieldCurrentFunctor());
    ScopedCallLater scl(callbackId);
    (void)scl;
    EventLoopCoroutine::get()->yield();
}

struct TimeoutFunctor : public Functor
{
    TimeoutFunctor(Timeout *out, BaseCoroutine *coroutine)
        : out(out)
        , coroutine(coroutine)
    {
    }
    ~TimeoutFunctor() override = default;
    Timeout *out;
    BaseCoroutine *coroutine;
    bool operator()() override
    {
        if (!out || !coroutine) {
            ngDebug() << "triggerTimeout is called while timeout or coroutine is deleted.";
            return false;
        }
        coroutine->raise(new TimeoutException());
        return true;
    }
};

TimeoutException::TimeoutException() { }

string TimeoutException::what() const
{
    return "coroutine had set timeout.";
}

void TimeoutException::raise()
{
    throw *this;
}

CoroutineException *TimeoutException::clone() const
{
    return new TimeoutException();
}

Timeout::Timeout(float secs)
    : msecs(static_cast<uint32_t>((secs > 0.0f ? secs : 0.0f) * 1000))
    , timeoutId(0)
{
    if (msecs) {
        restart();
    }
}

Timeout::Timeout(uint32_t msecs, int)
    : msecs(msecs)
    , timeoutId(0)
{
    if (msecs) {
        restart();
    }
}

Timeout::~Timeout()
{
    if (timeoutId) {
        EventLoopCoroutine::get()->cancelCall(timeoutId);
    }
}

void Timeout::cancel()
{
    if (timeoutId) {
        EventLoopCoroutine::get()->cancelCall(timeoutId);
        timeoutId = 0;
    }
}

void Timeout::restart()
{
    if (timeoutId) {
        EventLoopCoroutine::get()->cancelCall(timeoutId);
    }
    timeoutId = EventLoopCoroutine::get()->callLater(msecs, new TimeoutFunctor(this, BaseCoroutine::current()));
}

QTNG_NAMESPACE_END