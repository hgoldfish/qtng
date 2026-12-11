References of qtng
=========================

1. Use Coroutines
-----------------

1.1 The Essential And Examples
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Coroutine is light-weight thread. In other programming languages, it is called *fiber*, *goroutine*, *greenlet*, etc. Coroutine has its own stack. One coroutine can yield(switch) to another coroutine manually.

.. code-block:: c++
    :caption: Example 1: switch between two BaseCoroutine

    // warning: yield() is rarelly used, this is just an example showing the ability of coroutine.
    #include <qtng.h>
    

    using namespace qtng;

    class MyCoroutine: public BaseCoroutine {
    public:
        MyCoroutine()
        :BaseCoroutine(nullptr) {
            // remember the current coroutine which we will switch to.
            old = BaseCoroutine::current();
        }
        void run() {
            ngDebug() << "my coroutine is here.";
            // switch to the main coroutine
            old->yield();
        }
    private:
        BaseCoroutine *old;
    };

    int main() {
        // once a new coroutine is created, the main thread is convert to main corotuine implicitly.
        MyCoroutine m;
        ngDebug() << "main coroutine is here.";
        // switch to new coroutine, yield() function return until switch back.
        m.yield();
        ngDebug() << "return to main coroutine.";
        return 0;
    }

In last example, we define a ``MyCoroutine`` which derived from ``BaseCoroutine`` first, and overwrite its ``run()`` member function. Be convenient, the main thread is converted to Coroutine implicitly. After create ``MyCoroutine`` object, we can yield to it. The example output:

.. code-block:: text
    :caption: output of example 1

    main coroutine is here.
    my coroutine is here.
    return to main coroutine.

Let's keep eyes on those two ``yield()`` function.

There is another ``BaseCoroutine::raise()`` function similar to ``BaseCoroutine::yield()`` function but send a ``CoroutineException`` to another coroutine. The target coroutine will throw that exception from its ``yield()``.

Now we know how to switch coroutine manually, but is useless for real-life programming. The ``yield()`` is rarelly used indeed. Instead, we use ``Coroutine::start()`` and ``Coroutine::kill()`` of ``Coroutine`` class.

qtng's coroutine functions are splited to ``BaseCoroutine`` and ``Coroutine`` classes. The ``BaseCoroutine`` class implements the basic construction and ``yield()`` function to switch between coroutines. The ``Coroutine`` class derives from ``BaseCoroutine``. It use an extra eventloop coroutine, and introduce ``Coroutine::start()`` and ``Coroutine::kill()``.

If ``Coroutine::start()`` is called, the ``Coroutine`` schedules an event in the eventloop coroutine, and returns immediately. Once the current ``Coroutine`` is blocked in somewhere, such as ``Coroutine::join()``, ``Socket::recv()``, ``Socket::send()`` or ``Event::wait()``, the current coroutine will switch to eventloop coroutine. The eventloop coroutine process scheduled events, and start the coroutine which is schduled before.

Here comes an example showing two coroutines output message in turn.

.. code-block:: c++
    :caption: Example 2: switch between two Coroutine.

    #include "qtng.h"

    using namespace qtng;

    struct MyCoroutine: public Coroutine {
        MyCoroutine(const std::string &name)
            : name(name) {}
        void run() override {
            for (int i = 0; i < 3; ++i) {
                ngDebug() << name << i;
                // switch to eventloop coroutine, will switch back in 100 ms.See 1.7 for details.
                msleep(100);
            }
        }
        std::string name;
    };

    int main() {
        MyCoroutine coroutine1("coroutine1");
        MyCoroutine coroutine2("coroutine2");
        coroutine1.start();
        coroutine2.start();
        // switch to the main coroutine
        coroutine1.join();
        // switch to the second coroutine to finish it.
        coroutine2.join();
        return 0;
    }

As you can see, ``join()`` and ``sleep()`` is blocking call, coroutine switching is taking place. This example outputs:

.. code-block:: text
    :caption: output of example 2

    "coroutine1" 0
    "coroutine2" 0
    "coroutine1" 1
    "coroutine2" 1
    "coroutine1" 2
    "coroutine2" 2

1.2 Start Coroutines
^^^^^^^^^^^^^^^^^^^^

.. note::

    Use ``CoroutineGroup::spawn()`` or ``CoroutineGroup::spawnWithName()`` to start and manage new coroutine.

There are many ways to start new coroutine.

* Inherit ``Coroutine`` and override the ``Coroutine::run()`` function which will run in the new coroutine.

.. code-block:: c++
    :caption: Example 3: the first method to start coroutine

    class MyCoroutine: public Coroutine {
    public:
        virtual void run() override {
            // run in the new coroutine.
        }
    };

    void start() {
        MyCoroutine coroutine;
        coroutine.join();
    }

* Pass a function to ``Coroutine::spawn()`` function which returns the new coroutine. The passed function will be called in the new coroutine.

.. code-block:: c++
    :caption: Example 4: the second method to start coroutine

    void sendMessage() {
        // run in the new coroutine.
    }
    Coroutine *coroutine = Corotuine::spawn(sendMessage);

* The ``Coroutine::spawn()`` accepts ``std::function<void()>`` functor, so c++11 lambda is also acceptable.

.. code-block:: c++
    :caption: Example 5: the third method to start coroutine

    std::shared_ptr<Event> event = std::make_shared<Event>();
    std::shared_ptr<Coroutine> coroutine(Coroutine::spawn([event]{
        // run in the new coroutine.
    }));
    // Must own via shared_ptr / CoroutineGroup; discarding the raw pointer leaks the stack.
    coroutine->join();

.. note::

    Captured objects must exists after the coroutine starts. More detail refer to Best Pracice.

1.3 Operate Coroutines
^^^^^^^^^^^^^^^^^^^^^^

Most-used functions posist in ``Coroutine`` class.

.. method:: bool Coroutine::isRunning() const

    Check whether the coroutine is running now, return true or false.

.. method:: bool Coroutine::isFinished() const

    Check whether the coroutine is finished. If the coroutine is not started yet or running, this function returns false, otherwise returns `true`.

.. method:: Coroutine *Coroutine::start(int msecs = 0);

    Schedule the coroutine to start when current coroutine is blocked, and return immediately. The parameter ``msecs`` specifies how many microseconds to wait before the coroutine started, timing from ``start()`` is called. This function returns `this` coroutine object for chained call. For example:

    .. code-block:: c++
        :caption: Example 7: start coroutine

        std::shared_ptr<Coroutine> coroutine(new MyCoroutine);
        coroutine->start()->join();

.. method:: void Coroutine::kill(CoroutineException *e = 0, int msecs = 0)

    Schedule the coroutine to raise exception ``e`` of type ``CoroutineException`` when current coroutine is blocked, and return immediately. The parameter ``msecs`` specifies how many microseconds to wait before the coroutine started, timing from ``kill()`` is called.

    If the parameter ``e`` is not specified, a ``CoroutineExitException`` will be sent to the coroutine.

    If the coroutine is not started yet, calling ``kill()`` may cause the coroutine start and throw an exception. If you don't want this behavior, use ``cancelStart()`` instead.

.. method:: void Coroutine::cancelStart()

    If the coroutine was scheduled to start, ``cancelStart()`` can cancel it. If the coroutine is started, ``cancelStart()`` kill the coroutine. After all, coroutine is set to ``Stop`` state.

.. method:: bool Coroutine::join()

    Block current coroutine and wait for the coroutine to stop. This function switch current coroutine to eventloop coroutine which runs the scheduled tasks, such as start new coroutines, check whether the socket can read/write.

.. method:: virtual void Coroutine::run()

    Override ``run()`` function to create new coroutine. Refer to *1.2 Start Coroutines*

.. method:: static Coroutine *Coroutine::current()

    This static function returns the current coroutine object. Do not save the returned pointer.

.. method:: static void Coroutine::msleep(int msecs)

    This static function block current coroutine, wake up after ``msecs`` microseconds.

.. method:: static void Coroutine::sleep(float secs)

    This static function block current coroutine, wake up after ``secs`` seconds.

.. method:: static Coroutine *Coroutine::spawn(std::function<void()> f)

    This static function start new coroutine from functor ``f``. Refer to *1.2 Start Coroutines*

The ``BaseCoroutine`` has some rarely used functions. Use them at your own risk.

.. method:: State BaseCoroutine::state() const

    Return the current state of coroutine. Can be one of ``Initialized``, ``Started``, ``Stopped`` and ``Joined``. Use this function is not encouraged, you may use `Coroutine::isRunning()` or ``Coroutine::isFinished()`` instead.

.. method:: bool BaseCoroutine::raise(CoroutineException *exception = 0)

    Switch to the coroutine immediately and throw an ``exception`` of type ``CoroutineException``. If the parameter ``exception`` is not specified, a ``CoroutineExitException`` is passed.

    Use the ``Coroutine::kill()`` is more roburst.

.. method:: bool BaseCoroutine::yield()

    Switch to the coroutine immediately.

    Use the ``Coroutine::start()`` is more roburst.

.. method:: std::uintptr_t BaseCoroutine::id() const

    Return an unique imutable id for the coroutine. Basicly, the id is the pointer of coroutine.

.. method:: BaseCoroutine *BaseCoroutine::previous() const

    Return an pointer of ``BaseCoroutine`` which will switch to after this coroutine finished.

.. method:: void BaseCoroutine::setPrevious(BaseCoroutine *previous)

    Set the pointer of ``BaseCoroutine`` which will switch to after this coroutine finished.

.. method:: Deferred<BaseCoroutine*> BaseCoroutine::started`

    This is not a function but ``Deferred`` object. Callbacks can be registered to run after the coroutine is started.

.. method:: Deferred<BaseCoroutine*> BaseCoroutine::finished

    This is not a function but ``Deferred`` object. Callbacks can be registered to run after the coroutine is finished.

1.4 Manage Many Coroutines Using CoroutineGroup
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Creating and deleting coroutine is complicated in C++ programming language, for the complicated memory management in C++. In general, always consider the resource used in coroutine can be deleted outside coroutine, and coroutines must exit before all the resource used are deleted.

Some rules must be followed.

* The immutable object captured by lambda must be passed by value, not pointer nor reference.
* To capture a mutable object for lambda, should use smart pointer such as ``std::shared_ptr<>``.
* If ``this`` pointer is captured, coroutine must take care for the exists of ``this`` object.
* Delete coroutines before all used resource is deleted.

The use pattern of ``CoroutineGroup`` which is a utility class for managing many coroutines, follow these three rules.

* First, create a ``CoroutineGroup`` pointer filed in class, but not a value. Because C++ delete value implicitly.
* Second, delete ``CoroutineGroup`` in the destructor of class. before any other fields.
* The last, always spawn coroutine using ``CoroutineGroup``.

Here comes an example.

.. code-block:: c++
    :caption: using CoroutineGroup

    class WebLoader {
    public:
        WebLoader();
        ~WebLoader();
        const std::string &lastHtml() const { return html; }
    private:
        void loadDataFromWeb();
        std::string html;
        CoroutineGroup *operations; // a pointer, but not a value.
    };

    WebLoader::WebLoader()
        : operations(new CoroutineGroup)
    {
        operations->spawn([this] {
            loadDataFromWeb();
        });
    }

    WebLoader::~WebLoader()
    {
        delete operations;
    }

    void WebLoader::loadDataFromWeb()
    {
        HttpSession session;
        html = session.get("https://news.163.com/").html();
    }

Functions in ``CorotuineGroup``.

.. method:: bool add(std::shared_ptr<Coroutine> coroutine, const std::string &name = std::string())

    Add a coroutine which is specified by a smart pointer to group. If the parameter ``name`` is specified, we can use ``CoroutineGroup::get(name)`` to fetch the coroutine later.

.. method:: bool add(Coroutine *coroutine, const std::string &name = std::string())

    Add a coroutine which is specified by a raw pointer to group. If the parameter ``name`` is specified, we can use ``CoroutineGroup::get(name)`` to fetch the coroutine later.

.. method:: bool start(Coroutine *coroutine, const std::string &name = std::string())

    Start a coroutine, and add it to group. If the parameter ``name`` is specified, we can use ``CoroutineGroup::get(name)`` to fetch the coroutine later.

.. method:: std::shared_ptr<Coroutine> get(const std::string &name)

    Fetch a coroutine by name. If no coroutine match the names, an empty pointer is return.

.. method:: bool kill(const std::string &name, bool join = true)`

    Kill a coroutine by name and return true if coroutine is found. If the parameter ``join`` is true, the coroutine is joined and removed, otherwise this function is return immediately.

.. method:: bool killall(bool join = true)

    Kill all coroutines in group, and return true if any coroutine was killed. If the parameter `join` is true, the coroutine is joined and removed, otherwise this function is return immediately.

.. method:: bool joinall()

    Join all coroutines in group. and return true if any coroutine is joined.

.. method:: int size() const

    Return the number of corouitnes in group.

.. method:: bool isEmpty() const

    Return whether there is any coroutine in the group.

.. method:: std::shared_ptr<Coroutine> spawnWithName(const std::string &name, const std::function<void()> &func, bool replace = false)

    Start a new coroutine to run ``func``, and add it to the group with ``name``. If ``replace`` is false and a coroutine with the same name already exists, that old coroutine is returned and no new one is started. If ``replace`` is true, the old coroutine is killed and the new coroutine joins it **internally** before running ``func`` (so the caller does not nest the event loop, and destroying the ``CoroutineGroup`` owner during join cannot use-after-free the group). Returns the new coroutine.

.. method:: std::shared_ptr<Coroutine> spawn(const std::function<void()> &func)

    Start a new coroutine to run ``func``, and add it to group. This function return the new coroutine.

.. method:: std::shared_ptr<Coroutine> spawnInThreadWithName(const std::string &name, const std::function<void()> &func, bool replace = false)`

    Submit ``func`` to the process-wide worker thread pool. Create a coroutine which waits for the work to finish, and add it to the group with ``name``. If the parameter ``replace`` is false, and there is already a coroutine with the same name exists, no action is taken. Otherwise, if there is already a coroutine with the same name exists, the old one is returned. This function returns the new coroutine.

.. method:: std::shared_ptr<Coroutine> spawnInThread(const std::function<void()> &func)

    Submit ``func`` to the process-wide worker thread pool. Create a coroutine which waits for the work to finish, and add it to the group. This function returns the new coroutine.

.. method:: static std::vector<T> map(std::function<T(S)> func, const std::vector<S> &l)

    Create many coroutines to process the content of ``l``. Each element in ``l`` is passed to ``func`` which run in new coroutine, and the return value of `func` is collected as return value of ``map()``.

    .. code-block:: c++
        :caption: map()

        #include "qtng.h"

        int pow2(int i)
        {
            return i * i;
        }

        int main()
        {
            std::vector<int> range10;
            for (int i = 0; i < 10; ++i)
                range10.push_back(i);

            std::vector<int> result = qtng::CoroutineGroup::map<int,int>(pow2, range10);
            for (int i = 0; i < 10; ++i)
                ngDebug() << result[i];

            return 0;
        }

.. method:: void each(std::function<void(S)> func, const std::vector<S> &l)

    Create many coroutines to process the content of ``l``. Each element in ``l`` is passed to ``func`` which run in new coroutine.

    .. code-block:: c++
        :caption: each()

        #include "qtng.h"

        void output(int i)
        {
            ngDebug() << i;
        }

        int main()
        {
            std::vector<int> range10;
            for (int i = 0; i < 10; ++i)
                range10.push_back(i);
            CoroutineGroup::each<int>(output, range10);
            return 0;
        }


1.5 Communicate Between Two Coroutine
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

The most significant advantage of qtng with respect to `boost::coroutine` is that qtng has a well-established coroutine communication mechanism.

1.5.1 RLock
+++++++++++

`Reentrant Lock` is a mutual exclusion (mutex) device that may be locked multiple times by the same coroutine, without causing a deadlock.

.. _Reentrant Lock: https://en.wikipedia.org/wiki/Reentrant_mutex

``Lock``, ``RLock``, ``Semaphore`` are usually acquired and released using ``ScopedLock<T>`` which releases locks before function returns.

.. code-block:: c++
    :caption: using RLock

    #include "qtng.h"

    using namespace qtng;

    void output(std::shared_ptr<RLock> lock, const std::string &name)
    {
        ScopedLock<RLock> l(*lock);    // acquire lock now, release before function returns. comment out this line and try again later.
        ngDebug() << name << 1;
        Coroutine::sleep(1.0);
        ngDebug() << name << 2;
    }


    int main()
    {
        std::shared_ptr<RLock> lock = std::make_shared<RLock>();
        CoroutineGroup operations;
        operations.spawn([lock]{
            output(lock, "first");
        });
        operations.spawn([lock]{
            output(lock, "second");
        });
        operations.joinall();
        return 0;
    }

The output is

.. code-block:: text
    :caption: output of using RLock

    "first" 1
    "first" 2
    "second" 1
    "second" 2

If you comment out the line ``ScopedLock l(lock);``, the output is:

.. code-block:: text
    :caption: output without RLock

    "first" 1
    "second" 1
    "first" 2
    "second" 2

.. method:: bool acquire(bool blocking = true)

    Acquire the lock. If the lock is acquired by other coroutine, and the paremter ``blocking`` is true, block current coroutine until the lock is released by other coroutine. Otherwise this function returns immediately.

    Return whether the lock is acquired.

.. method:: void release()

    Release the lock. The coroutine waiting at this lock will resume after current coroutine switching to eventloop coroutine later.

.. method:: bool isLocked() const

    Check whether any coroutine hold this lock.

.. method:: bool isOwned() const

    Check whether current coroutine hold this lock.

1.5.2 Event
+++++++++++

An `Event` (also called event semaphore) is a type of synchronization mechanism that is used to indicate to waiting coroutines when a particular condition has become true.

.. _Event: https://en.wikipedia.org/wiki/Event_(synchronization_primitive)

.. method:: bool wait(bool blocking = true)

    Waiting event. If this ``Event`` is not set, and the parameter ``blocking`` is true, block current coroutine until this event is set. Otherwise returns immediately.

    Return whether the event is set.

.. method:: void set()

    Set event. The coroutine waiting at this event will resume after current coroutine switching to eventloop coroutine later.

.. method:: void clear()

    Clear event.

.. method:: bool isSet() const

    Check whether this event is set.

.. method:: int getting() const

    Get the number of coroutines waiting at this event.

1.5.3 ValueEvent<>
++++++++++++++++++

``ValueEvent<>`` extends ``Event``. Two coroutines can use ``ValueEvent<>`` to send value.

.. code-block:: c++
    :caption: use ValueEvent<> to send value.

    
    #include "qtng.h"

    using namespace qtng;

    int main()
    {
        std::shared_ptr<ValueEvent<int>> event = std::make_shared<ValueEvent<int>>();

        CoroutineGroup operations;
        operations.spawn([event]{
            ngDebug() << event->wait();
        });
        operations.spawn([event]{
            event->send(3);
        });
        operations.joinall();
        return 0;
    }

The output is:

.. code-block:: text

    3

.. method:: void send(const Value &value)

    Send a value to other coroutine, and set this event.

    The coroutines waiting at this event will resume after current coroutine switching to eventloop coroutine.

.. method:: Value wait(bool blocking = true)

    Waiting event. If this ``Event`` is not set, and the parameter ``blocking`` is true, block current coroutine until this event is set. Otherwise returns immediately.

    Return the value sent by other coroutine. If failed, construct a value usning default constructor.

.. method:: void set()

    Set event. The coroutines waiting at this event will resume after current coroutine switching to eventloop coroutine.

.. method:: void clear()

    Clear event.

.. method:: bool isSet() const

    Check whether this event is set.

.. method:: int getting() const

    Get the number of coroutines waiting at this event.

1.5.4 Gate
++++++++++

``Gate`` is a special interface to ``Event``. This type can be used to control data transmit rate.

.. method:: bool goThrough(bool blocking = true)

    It is the same as ``Event::wait()``.

.. method:: bool wait(bool blocking = true)

    It is the same as ``Event::wait()``.

.. method:: void open();

    It is the same as ``Event::set()``.

.. method:: void close();

    It is the same as ``Event::clear()``.

.. method:: bool isOpen() const;

    It is the same as ``Event::isSet()``.

1.5.5 Semaphore
+++++++++++++++

A `semaphore` is a variable or abstract data type used to control access to a common resource by multiple coroutines.

.. _semaphore: https://en.wikipedia.org/wiki/Semaphore_(programming)

.. code-block:: c++
    :caption: using Semaphore to control the concurrent number of request.

    #include "qtng.h"

    using namespace qtng;

    void send_request(std::shared_ptr<Semaphore> semaphore)
    {
        ScopedLock<Semaphore> l(semaphore);
        HttpSession session;
        ngDebug() << session.get("https://news.163.com").statusCode();
    }

    int main()
    {
        std::shared_ptr<Semaphore> semaphore = std::make_shared<Semaphore>(5);

        CoroutineGroup operations;
        for (int i = 0; i < 100; ++i) {
            operations.spawn([semaphore]{
                send_request(semaphore);
            });
        }
        return 0;
    }

The last example spawns 100 corotuines, but only 5 coroutines is making request to http server.

.. method:: Semaphore(int value = 1)

    This constructor requires a ``value`` indicating the maximum number of resources.

.. method:: bool acquire(bool blocking = true)

    Acquire the semaphore. If all resouces are used, and the parameter ``blocking`` is true, blocks current coroutine until any other coroutine release a resource. Otherwise this function returns immediately.

    Return whether the semaphore is acquired.

.. method:: void release()

    Release the semaphore. The coroutine waiting at this semaphore will resume after current coroutine switching to eventloop coroutine later.

.. method:: bool isLocked() const

    Check whether this semaphore is hold by any coroutine.

1.5.6 Queue
+++++++++++

A queue between two coroutines.

.. method:: Queue(int capacity)

This constructor requires a ``capacity`` indicating the maximum number of elements can hold.

.. method:: void setCapacity(int capacity)

Set the the maximum number of elements this queue can hold.

.. method:: bool put(const T &e)

Put a element ``e`` to this queue. If the size of queue reaches the capacity, blocks current coroutine until any other coroutine take elements from this queue.

.. method:: bool put(const T &e, std::uint32_t msecs)

Like ``put(const T &e)``, but waits at most ``msecs`` milliseconds for capacity. Returns ``false`` on timeout.
``SizedQueue`` provides the same overloads (capacity is measured in element size units).

.. method:: T get()

Get (take) a element from this queue. If this queue is empty, blocks current coroutine until any other coroutine put elements to this queue. A wakeup that finds the queue still empty -- ``notifyNotEmpty()`` called without enqueuing anything, or another consumer winning the race for the last element -- puts the caller back to waiting instead of making ``get()`` return a default-constructed ``T``; only ``close()`` ends the wait that way.

.. method:: void close()

Close this queue. All coroutines blocked in ``get()`` or ``put()`` are woken: ``get()`` first drains the elements already queued and then returns a default-constructed ``T``; ``put()``/``putForcedly()``/``returns()``/``returnsForcely()`` are rejected and return ``false``. Closing is idempotent and irreversible. The wakeup stays latched, so ``waitNotEmpty()`` returns immediately from then on -- ``isEmpty()`` (or the value ``get()`` returns) is what tells you the queue has been drained. Nothing unlatches it again, so even ``setCapacity()`` cannot make a later ``put()`` block on a closed queue.

.. method:: bool isClosed() const

Check whether this queue has been closed.

.. method:: bool isEmpty() const

Check whether this queue is empty.

.. method:: bool isFull() const

Check whether this queue reaches the maximum size.

.. method:: int getCapacity() const

Get the capacity of this queue.

.. method:: int size() const

Return how many elements in this queue.

.. method:: int getting() const

Return the number of coroutines waiting for elements.

1.5.7 Lock
++++++++++

The ``Lock`` is similar to ``RLock``, but cause dead lock if same corotine locks twice.

1.5.8 Condition
+++++++++++++++

Monitor variable value between coroutines.

.. method:: bool wait()

Block current coroutine until being waked up by ``notify()`` or ``notifyAll()`` by other corotuines.

.. method:: void notify(int value = 1)

Wake up coroutines. The number of coroutines is indicated by ``value``.

.. method:: void notifyAll()

Wake up all coroutines waiting at this condition.

.. method:: int getting() const

Return the number of coroutines waiting at this condition.

1.6 Utilities
^^^^^^^^^^^^^

Several utilities help run work on the internal event loop or in background threads.

*The biggest error* in qtng programming is calling blocking functions such as ``Socket``, ``RLock``, or ``Event`` operations from the event-loop coroutine itself. That leads to undefined behavior. qtng prints a warning when it detects this mistake.

.. method:: T callInEventLoop(std::function<T ()> func)

    Schedule ``func`` on the library event loop and return its result. Use this when non-coroutine code must interact with coroutine-aware APIs on the correct thread.

    .. code-block:: c++

        int value = callInEventLoop<int>([] {
            return 42;
        });

.. method:: void callInEventLoopAsync(std::function<void ()> func, std::uint32_t msecs = 0)

    Asynchronous version of ``callInEventLoop()``. Returns immediately and runs ``func`` after ``msecs`` milliseconds on the event loop.

    .. code-block:: c++

        callInEventLoopAsync([] {
            ngDebug() << "scheduled on event loop";
        });

    ``callInEventLoopAsync()`` is lighter than ``callInEventLoop()`` when the return value is not needed.

.. method:: T callInThread(std::function<T()> func)

    Run ``func`` on the process-wide worker thread pool and return its value.
    Extra arguments may be passed when ``func`` itself takes parameters.
    Exceptions thrown by ``func`` are rethrown on the calling coroutine.
    Workers are reused, so repeated calls (for example DNS in ``Socket::resolve``)
    do not create and destroy an OS thread per task. That churn otherwise
    floods a debugger with ``New LWP`` / ``LWP exited`` lines and can corrupt
    a TUI that shares the terminal.

.. function:: std::shared_ptr<Event> spawnInThread(const std::function<void()> &func)

    Submit ``func`` to the same worker pool and return immediately with an
    ``Event`` that is set when the work completes. The calling coroutine
    should ``tryWait()`` on that event. Exceptions on the worker are logged,
    never rethrown; use ``callInThread()`` when the caller needs to see them.
    Must be called from a coroutine that already has an event loop.


1.7 The Internal: How Coroutines Switch
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

1.7.1 Functor
-------------
Abstract callback interface that defines a unified ``operator()`` method. All concrete callbacks should inherit from this class (e.g., timer callbacks, I/O event callbacks).

.. method:: virtual bool operator()() = 0

    Pure virtual base class; subclasses must implement concrete logic.


1.7.2 DoNothingFunctor
----------------------
No-operation callback that can be used as a placeholder or default callback.

.. method:: bool operator()()

    No-operation callback that directly returns ``false``.


1.7.3 YieldCurrentFunctor
-------------------------
Yields execution rights of the current operation.

.. method:: explicit YieldCurrentFunctor()

    Preserves the pointer to the current coroutine.

.. method:: virtual bool operator()()

    Reawakens the preserved coroutine pointer.


1.7.4 DeleteLaterFunctor<T>
---------------------------
Delays object deletion to avoid direct destruction within callbacks.

.. method:: virtual bool operator()()

    Releases dynamically allocated objects of type ``T``.


1.7.5 LambdaFunctor
-------------------
Wraps a lambda expression to allow it to act as a callback.

.. method:: virtual bool operator()()

    Invokes the stored ``callback()`` to execute user-defined logic.


1.7.6 callInEventLoopCoroutine
------------------------------
Core class of the coroutine event loop, serving as the carrier of the event loop.Responsible for managing I/O event monitoring, timer scheduling, coroutine suspension/resumption, and coordinating interactions between coroutines and the underlying event-driven mechanisms.

Types of I/O operations

    .. code-block:: c++

        enum EventType {
            Read = 1,
            Write = 2,
            ReadWrite = 3,
        };

.. method:: int createWatcher(EventType event, std::intptr_t fd, Functor *callback)

    Creates a read/write event watcher for file descriptor ``fd``, binding the callback function ``callback``.


.. method:: void startWatcher(int watcherId)

    Starts the watcher with specified ID. Used for dynamic event monitoring control.


.. method:: void stopWatcher(int watcherId)

    Stops the watcher with specified ID. Used for dynamic event monitoring control.


.. method:: void removeWatcher(int watcherId)

    Removes the watcher and releases associated resources.


.. method:: void triggerIoWatchers(std::intptr_t fd)

    Manually triggers all registered event callbacks associated with ``fd``. Used for external event notifications.


.. method:: void callLaterThreadSafe(std::uint32_t msecs, Functor *callback)

    Schedules an asynchronous callback to be executed after a delay of ``msecs`` milliseconds in a thread-safe manner.


.. method:: int callLater(std::uint32_t msecs, Functor *callback)

    Executes ``callback`` once after delaying ``msecs`` milliseconds. Returns timer ID.


.. method:: int callRepeat(std::uint32_t msecs, Functor *callback)

    Repeatedly executes ``callback`` every ``msecs`` milliseconds. Returns timer ID.


.. method:: void cancelCall(int callbackId)

    Cancels the timer with specified ID to prevent callback execution.


.. method:: bool runUntil(BaseCoroutine *coroutine)

    Runs event loop until ``coroutine`` completes. Used to block waiting for coroutine finish.


.. method:: bool yield()

    Suspends current coroutine and yields CPU to other coroutines. Typically called while waiting for events.


.. method:: int exitCode()

    Returns event loop's termination status code for judging operation result.


.. method:: static EventLoopCoroutine *get()

    Unified entry point for event loop, manages instance lifecycle via thread-local storage and adapts to multi-platform backends.
    Serves as the core hub for asynchronous programming. Its design philosophy aligns with Python's ``asyncio.get_event_loop()``, but implements lower-level control leveraging C++ features.


1.7.7 ScopedIoWatcher
---------------------
RAII wrapper for IO event watcher that automatically manages resources.
The destructor must not throw (C++11 destructors are ``noexcept``). The libev
backend queues freed watchers into a pre-reserved vector and deletes them in
the prepare callback; if growing that vector fails, it leaks rather than
throwing or deleting on a live libev callback stack.

.. method:: ScopedIoWatcher(EventType event, std::intptr_t fd)

    Creates a watcher for specified event type (read/write) on file descriptor ``fd``.

.. method:: bool start()

    Starts the watcher.


1.7.8 CurrentLoopStorage
------------------------
Abstract base class for event loops that defines platform-dependent interfaces.

.. method:: std::shared_ptr<EventLoopCoroutine> getOrCreate()

    Gets the event loop instance for current thread; creates a new instance if none exists.

.. method:: std::shared_ptr<EventLoopCoroutine> get()

    Only retrieves current thread's event loop instance; returns null pointer if uninitialized.

.. method:: void set(std::shared_ptr<EventLoopCoroutine> eventLoop)

    Explicitly sets current thread's event loop instance (overrides auto-creation logic).

.. method:: void clean()

    Clears current thread's event loop instance, triggering ``std::shared_ptr``'s reference-counted destruction.

2. Basic Network Programming
----------------------------

qtng support IPv4 and IPV6. It is aim to provide an OOP Socket interface as the Python socket module.

In addition to basic socket interface, qtng provide Socks5 proxy support, and a group of classes among `SocketServer` makeing server converently.

2.1 Socket
^^^^^^^^^^

Create socket is very simple, just instantiate ``Socket`` class. Or pass the platform-specific socket descriptor to constructor.

.. code-block:: c++
    :caption: Socket constructor

    Socket(HostAddress::NetworkLayerProtocol protocol = AnyIPProtocol, SocketType type = TcpSocket);

    Socket(std::intptr_t socketDescriptor);

The parameter ``protocol`` can be used to restrict protocol to IPv4 or IPv6. If this parameter is ommited, ``Socket`` will determine the prefered protocol automatically, basically, IPv6 is chosen first. TODO: describe the mehtod.

The parameter ``type`` specify the socket type. Only TCP and UDP is supported now. If this parameter is ommited, TCP is used.

The second form of constructor is useful to convert socket which created by other network programming toolkits to qtng socket. The passed socket must in connected state.

These are the member functions of ``Socket`` type.

.. method:: Socket *accept()

    If the socket is currently listening, ``accept()`` block current coroutine, and return new ``Socket`` object after new client connected. The returned new ``Socket`` object has connected to the new client. This function returns ``0`` to indicate the socket is closed by other coroutine.

.. method:: bool bind(HostAddress &address, std::uint16_t port = 0, BindMode mode = DefaultForPlatform)

    Bind the socket to ``address`` and ``port``. If the parameter ``port`` is ommited, the Operating System choose an unused random port for you. The chosen port can obtained from ``port()`` function later. The parameter ``mode`` is not used now.

    This function returns true if the port is bound successfully.

.. method:: bool bind(std::uint16_t port = 0, BindMode mode = DefaultForPlatform)

    Bind the socket to any address and ``port``. This function overloads ``bind(address, port)``.

.. method:: bool connect(const HostAddress &host, std::uint16_t port)

    Connect to remote host specified by parameters ``host`` and ``port``. Block current coroutine until the connection is established or failed.

    This function returns true if the connection is established.

.. method:: bool connect(const std::string &hostName, std::uint16_t port, HostAddress::NetworkLayerProtocol protocol = AnyIPProtocol)

    Connect to remote host specified by parameters ``hostName`` and ``port``, using ``protocol``. If ``hostName`` is not an IP address, qtng will make a DNS query before connecting. Block current coroutine until the connection is established or failed.

    As the DNS query is a time consuming task, you might use ``setDnsCache()`` to cache query result if you connect few remote host frequently.

    If the parameter ``protocol`` is ommited or specified as ``AnyIPProtocol``, qtng will first try to connect to IPv6 address, then try IPv4 if failed. If the DNS server returns many IPs, qtng will try connecting to those IPs in order.

    This function returns true if the connection is established.

.. method:: bool close()

    Close the socket.

.. method:: bool listen(int backlog)

    The socket is set to listening mode. You can use ``accept()`` to get new client request later. The meaning of parameter ``backlog`` is platform-specific, refer to ``man listen`` please.

.. method:: bool setOption(SocketOption option, int value)

    Set the given ``option`` to the value described by ``value``.

    The options can be  set on a socket.

    +---------------------------------------------------------------------------------------------------------------------------------------------------------------------------+
    | Name                               | Description                                                                                                                          |
    +====================================+======================================================================================================================================+
    | ``BroadcastSocketOption``          | UDP socket send broadcast datagram.                                                                                                  |
    +------------------------------------+--------------------------------------------------------------------------------------------------------------------------------------+
    | ``AddressReusable``                | Indicates that the bind() call should allow reuse of local addresses.                                                                |
    +------------------------------------+--------------------------------------------------------------------------------------------------------------------------------------+
    | ``ReceiveOutOfBandData``           | If this option is enabled, out-of-band data is directly placed into the receive data stream.                                         |
    +------------------------------------+--------------------------------------------------------------------------------------------------------------------------------------+
    | ``ReceivePacketInformation``       | Reserved. Not supported yet.                                                                                                         |
    +------------------------------------+--------------------------------------------------------------------------------------------------------------------------------------+
    | ``ReceiveHopLimit``                | Reserved. Not supported yet.                                                                                                         |
    +------------------------------------+--------------------------------------------------------------------------------------------------------------------------------------+
    | ``LowDelayOption``                 | If set, disable the Nagle algorithm.                                                                                                 |
    +------------------------------------+--------------------------------------------------------------------------------------------------------------------------------------+
    | ``KeepAliveOption``                | Enable sending of keep-alive messages on connection-oriented sockets. Expects an integer boolean flag.                               |
    +------------------------------------+--------------------------------------------------------------------------------------------------------------------------------------+
    | ``MulticastTtlOption``             | Set or read the time-to-live value of outgoing multicast packets for this socket.                                                    |
    +------------------------------------+--------------------------------------------------------------------------------------------------------------------------------------+
    | ``MulticastLoopbackOption``        | Set or read a boolean integer argument that determines whether sent multicast packets should be looped back to the local sockets.    |
    +------------------------------------+--------------------------------------------------------------------------------------------------------------------------------------+
    | ``TypeOfServiceOption``            | Set or receive the Type-Of-Service (TOS) field that is sent with every IP packet originating from this socket.                       |
    +------------------------------------+--------------------------------------------------------------------------------------------------------------------------------------+
    | ``SendBufferSizeSocketOption``     | Sets or gets the maximum socket send buffer in bytes.                                                                                |
    +------------------------------------+--------------------------------------------------------------------------------------------------------------------------------------+
    | ``ReceiveBufferSizeSocketOption``  | Sets or gets the maximum socket receive buffer in bytes.                                                                             |
    +------------------------------------+--------------------------------------------------------------------------------------------------------------------------------------+
    | ``MaxStreamsSocketOption``         | Reserved. STCP is not supported yet.                                                                                                 |
    +------------------------------------+--------------------------------------------------------------------------------------------------------------------------------------+
    | ``NonBlockingSocketOption``        | Reserved. `Socket` internally require that socket is nonblocking.                                                                    |
    +------------------------------------+--------------------------------------------------------------------------------------------------------------------------------------+
    | ``BindExclusively``                | Reserved. Not supported yet.                                                                                                         |
    +------------------------------------+--------------------------------------------------------------------------------------------------------------------------------------+

    Note: On Windows Runtime, Socket::KeepAliveOption must be set before the socket is connected.

.. method:: int option(SocketOption option) const

    Return the value of the option option.

    See also ``setOption()`` for more information.

.. method:: std::int32_t recv(char *data, std::int32_t size)

    Receive not more than ``size`` of data from connection. Blocks current coroutine until some data arrived.

    Return the size of data received. This function returns `0` if connection is closed.

    If some error occured, function returns `-1`. You can use ``error()`` and ``errorString()`` to get the error message.

.. method:: std::int32_t recvall(char *data, std::int32_t size)

    Receive not more than ``size`` of data from connection. Blocks current coroutine until the size of data equals ``size`` or connection is closed.

    This function is similar to ``recv()``, but block current coroutine until all data is received. If you can not be sure the size of data, use ``recv()`` instead. Otherwise that current coroutine might be blocked forever.

    Return the size of data received. Usually the return value is equals to the parameter ``size``, but might be smaller than ``size`` if the connection is closed. You might consider that is an exception.

    If some error occured, this function returns `-1`. You can use ``error()`` and ``errorString()`` to get the error message.

.. method:: std::int32_t send(const char *data, std::int32_t size)

    Send ``size`` of ``data`` to remote host. Block current coroutine until some data sent.

    Return the size of data sent. Usually, the returned value is smaller than the parameter ``size``.

    If some error occured, function returns `-1`. You can use ``error()`` and ``errorString()`` to get the error message.

.. method:: std::int32_t sendall(const char *data, std::int32_t size)

    Send ``size`` of ``data`` to remote host. Block current coroutine until all data sent or the connection closed.

    Return the size of data sent. Usually the return value is equals to the parameter ``size``, but might be smaller than ``size`` if the connection is closed. You might consider that is an exception.

    If some error occured, this function returns `-1`. You can use ``error()`` and ``errorString()`` to get the error message.

.. method:: std::int32_t recvfrom(char *data, std::int32_t size, HostAddress *addr, std::uint16_t *port)

    Receive not more than ``size`` of data from connection. Blocks current coroutine until some data arrived.

    This is used for datagram socket only.

    Return the size of data received.

    If some error occured, function returns `-1`. You can use ``error()`` and ``errorString()`` to get the error message.

.. method:: std::int32_t sendto(const char *data, std::int32_t size, const HostAddress &addr, std::uint16_t port)

    Send ``size`` of ``data`` to remote host specified by ``addr`` and ``port``. Block current coroutine until some data sent.

    This is used for datagram socket only.

    Return the size of data sent. Usually, the returned value is smaller than the parameter ``size``.

    If some error occured, function returns `-1`. You can use ``error()`` and ``errorString()`` to get the error message.

.. method:: std::string recvall(std::int32_t size)

    Receive not more than ``size`` of data from connection. Blocks current coroutine until the size of data equals ``size`` or connection is closed.

    This function is similar to ``recv()``, but block current coroutine until all data is received. If you can not be sure the size of data, use ``recv()`` instead. Otherwise that current coroutine might be blocked forever.

    Return the data received. Usually the size of returned value is equals to the parameter ``size``, but might be smaller than ``size`` if the connection is closed. You might consider that is an exception.

    If some error occured, this function returns `-1`. You can use ``error()`` and ``errorString()`` to get the error message.

    This function overloads ``recvall(char*, std::int32_t)``;

.. method:: std::string recv(std::int32_t size)

    Receive not more than ``size`` of data from connection. Blocks current coroutine until some data arrived.

    Return the data received. This function returns empty ``std::string`` if connection is closed.

    This function can not indicate whether there is any error occured. If this function returns empty data, use ``error()`` to check error, and ``errorString()`` to get the error message.

    This function overloads ``recv(char*, std::int32_t)``.

.. method:: std::int32_t send(const std::string &data)

    Send ``data`` to remote host. Block current coroutine until some data sent.

    Return the size of data sent. Usually, the returned value is smaller than the parameter ``size``.

    If some error occured, this function returns `-1`. You can use ``error()`` and ``errorString()`` to get the error message.

    This function overloads ``send(char*, std::int32_t)``.

.. method:: std::int32_t sendall(const std::string &data)

    Send ``data`` to remote host. Block current coroutine until all data sent or the connection closed.

    Return the size of data sent. Usually the return value is equals to the parameter ``size``, but might be smaller than ``size`` if the connection is closed. You might consider that is an exception.

    If some error occured, this function returns `-1`. You can use ``error()`` and ``errorString()`` to get the error message.

    This function overloads ``sendall(char*, std::int32_t)``.

.. method:: std::string recvfrom(std::int32_t size, HostAddress *addr, std::uint16_t *port)

    Receive not more than ``size`` of data from connection. Blocks current coroutine until some data arrived.

    This is used for datagram socket only.

    Return the data received. This function returns empty ``std::string`` if connection is closed.

    This function can not indicate whether there is any error occured. If this function returns empty data, use ``error()`` to check error, and ``errorString()`` to get the error message.

    This function overloads ``recvfrom(char*, std::int32_t, HostAddress*, std::uint16_t*)``.

.. method:: std::int32_t sendto(const std::string &data, const HostAddress &addr, std::uint16_t port)

    Send ``data`` to remote host specified by ``addr`` and ``port``. Block current coroutine until some data sent.

    This is used for datagram socket only.

    Return the size of data sent. Usually, the returned value is smaller than the parameter ``size``.

    If some error occured, function returns `-1`. You can use ``error()`` and ``errorString()`` to get the error message.

Datagram
^^^^^^^^

``Datagram`` is a value type carrying a single datagram together with its source (on receive) or destination (on send):

.. code-block:: c++

    struct Datagram
    {
        char *data;
        std::int32_t len;
        HostAddress addr;
        std::uint16_t port;
    };

The caller always owns the payload buffer; this type never frees it. For send, fill in ``data``/``len``/``addr``/``port``. For receive, size the vector to the number of datagrams you are willing to take, point each entry's ``data`` at a writable buffer, and set ``len`` to that buffer's capacity in bytes.

.. method:: std::int32_t recvfrom(std::vector<Datagram> *datagrams)

    Receive several datagrams at once. This is used for datagram socket only.

    ``datagrams`` must already be sized and filled by the caller: each entry provides a writable buffer in ``data`` and its capacity in ``len``, and ``datagrams->size()`` is the maximum number of datagrams to receive. The call blocks the current coroutine until at least one datagram is available, then returns every datagram already queued (up to ``datagrams->size()``) without waiting to fill the vector. On return the vector is shrunk to the number received, and each entry's ``len`` holds the bytes received (a datagram larger than its capacity is truncated).

    Return the total number of payload bytes received. If some error occured, function returns `-1`; a partial result with at least one datagram is still a success.

.. method:: std::int32_t sendto(const std::vector<Datagram> &datagrams)

    Send several datagrams at once. This is used for datagram socket only.

    Blocks the current coroutine until every datagram has been handed to the kernel. The payloads are borrowed from the caller for the duration of the call.

    Return the total number of payload bytes sent. If any datagram could not be sent, function returns `-1`; datagrams before the failure may already have gone out. An empty vector returns `0`.

.. method:: SocketError error() const

    Return the type of error that last occurred.

    TODO: A error table.

.. method:: std::string errorString() const

    Return a human-readable description of the last device error that occurred.

.. method:: bool isValid() const

    Return true if the socket is not closed.

.. method:: HostAddress localAddress() const

    Return the host address of the local socket if available; otherwise returns ``HostAddress::Null``.

    This is normally the main IP address of the host, but can be ``HostAddress::LocalHost`` (127.0.0.1) for connections to the local host.

.. method:: std::uint16_t localPort() const

    Return the host port number (in native byte order) of the local socket if available; otherwise returns `0`.

.. method:: HostAddress peerAddress() const

    Return the address of the connected peer if the socket is in ``ConnectedState``; otherwise returns ``HostAddress::Null``.

.. method:: std::string peerName() const

    Return the name of the peer as specified by ``connect()``, or an empty ``std::string`` if ``connect()`` has not been called.

.. method:: std::uint16_t peerPort() const

    Return the port of the connected peer if the socket is in ``ConnectedState``; otherwise returns `0`.

.. method:: std::intptr_t fileno() const

    Return the native socket descriptor of the ``Socket`` object if this is available; otherwise returns `-1`.

    The socket descriptor is not available when ``Socket`` is in ``UnconnectedState``.

.. method:: SocketType type() const

    Return the socket type (TCP, UDP, or other).

.. method:: SocketState state() const

    Return the state of the socket.

    TODO: a state table.

.. method:: NetworkLayerProtocol protocol() const

    Return the protocol of the socket.

.. method:: static std::vector<HostAddress> resolve(const std::string &hostName)

    Make a DNS query to resolve the ``hostName``. If the ``hostName`` is an IP address, return the IP immediately.

    Internationalized domain names (IDN) are converted to Punycode (ACE) via ``utils::toAce()`` before querying the resolver, so hostnames containing non-ASCII characters (e.g. ``"bücher.com"``, ``"中文.com"``) are supported. The conversion is a minimal IDNA shell: pure-ASCII labels pass through unchanged, non-ASCII labels are encoded with the ``xn--`` ACE prefix. Unicode normalization (NFKC), case folding for non-ASCII, and Bidi/Joining checks are **not** performed, so callers should ASCII-lowercase hostnames themselves when needed. Malformed names containing an empty label other than a single trailing dot (e.g. ``"..example.org"``) are rejected: ``utils::toAce()`` returns an empty string for them, matching ``QUrl::toAce``. For standalone validation of arbitrary UTF-8 text, use ``utils::isValidUtf8()``.

.. method:: void setDnsCache(std::shared_ptr<SocketDnsCache> dnsCache)

    Set a ``SocketDnsCache`` to ``Socket`` object. Every call to ``connect(hostName, port)`` will check the cache first.

2.1.1 LocalSocket
+++++++++++++++++

``LocalSocket`` is a stream socket addressed by a local name instead of a host and port: an ``AF_UNIX`` socket file on Unix, a named pipe on Windows. It mirrors the byte-stream part of ``Socket`` (``connect()``, ``accept()``, ``recv()``, ``send()``, ...) but has no ``recvfrom()``/``sendto()``. ``type()`` returns ``Socket::LocalSocket``, ``protocol()`` returns ``UnknownNetworkLayerProtocol``, and ``localAddress()``/``peerAddress()`` are empty, because a local socket has no IP address.

A name is interpreted as follows:

- On Unix, a name containing ``/`` is used as a filesystem path as is. A bare name is placed in the system temporary directory (``$TMPDIR``, or ``/tmp`` when unset) as ``<name>.sock``.
- On Windows, a name containing ``/`` or ``\`` is used as a pipe path as is. A bare name becomes ``\\.\pipe\<name>``.

.. method:: LocalSocket::LocalSocket()

    Create an unconnected local socket.

.. method:: LocalSocket::LocalSocket(std::intptr_t socketDescriptor)

    Adopt an already connected platform handle: a connected ``AF_UNIX`` socket fd on Unix, a pipe handle on Windows.

.. method:: static LocalSocket *createConnection(const std::string &name, Socket::SocketError *error = nullptr)

    Connect to the server named ``name``. Blocks the current coroutine until the connection is made or fails. Return ``nullptr`` on failure, and store the reason in ``*error`` when ``error`` is not null. The caller owns the returned socket.

.. method:: static LocalSocket *createServer(const std::string &name, int backlog = 50)

    Create, bind and listen on ``name`` in one step. When ``backlog`` is ``0``, the socket is only created and bound, without ``listen()``. Return ``nullptr`` on failure. The caller owns the returned socket.

.. method:: bool bind(const std::string &name, Socket::BindMode mode = Socket::DefaultForPlatform)

    Bind to the local name ``name``. On Unix, a socket file left behind by a server that is no longer running is reclaimed by default, so restarting a server on the same name just works; pass ``Socket::DontShareAddress`` to leave that leftover alone and make ``bind()`` fail with ``Socket::AddressInUseError``. Only a socket file is ever reclaimed: when the name resolves to something else, such as a regular file, it is left untouched and ``bind()`` fails with ``Socket::AddressInUseError`` as well. Windows named pipes never share their name, so ``mode`` is ignored there.

.. method:: bool connect(const std::string &name)

    Connect to the server named ``name``.

.. method:: bool listen(int backlog = 50)

    Start accepting connections. ``backlog`` reaches ``::listen()`` on Unix; Windows named pipes have no accept queue, so it has no effect there.

.. method:: LocalSocket *accept()

    Block the current coroutine until a client connects, then return the new connected ``LocalSocket``. Return ``nullptr`` when the socket is closed by another coroutine. The caller owns the returned socket.

.. method:: std::string serverName() const

    Return the name passed to ``bind()`` or ``connect()``.

.. method:: std::string fullServerName() const

    Return the resolved platform name: the socket file path on Unix, the pipe path on Windows.

.. method:: std::string peerName() const

    Return the name of the peer: the name this socket connected to, or the name the serving socket was bound to. A local connection has the same rendezvous point on both ends, so this is ``serverName()``.

.. method:: std::string localAddressURI() const

    Return a descriptive URI for the local end, e.g. ``unix:///tmp/echo.sock`` on Unix or ``pipe://echo`` on Windows.

.. method:: std::string peerAddressURI() const

    Return a descriptive URI for the peer end (the same as ``localAddressURI()``).

The remaining methods -- ``isValid()``, ``state()``, ``error()``, ``errorString()``, ``fileno()``, ``close()``, ``abort()``, ``peek()``, ``peekRaw()``, ``recv()``, ``recvall()``, ``send()`` and ``sendall()`` -- behave like their ``Socket`` counterparts. ``localPort()`` and ``peerPort()`` return ``0``. A local socket carries no socket options, so ``setOption()`` always returns ``false`` and ``option()`` always returns ``-1``.

.. function:: std::shared_ptr<SocketLike> asSocketLike(std::shared_ptr<LocalSocket> s)

    Wrap ``s`` into a ``SocketLike`` so that it can be used wherever a ``SocketLike`` is expected (httpd, ``Exchanger``, ...). Return a null pointer when ``s`` is null.

.. function:: std::shared_ptr<SocketLike> asSocketLike(LocalSocket *s)

    The same as above, taking ownership of ``s``.

.. function:: std::shared_ptr<LocalSocket> convertSocketLikeToLocalSocket(std::shared_ptr<SocketLike> socket)

    Recover the ``LocalSocket`` behind ``socket``. Return a null pointer when ``socket`` is not backed by a ``LocalSocket``.

.. code-block:: c++
    :caption: Example: a LocalSocket client

    #include "qtng.h"
    using namespace qtng;

    std::shared_ptr<SocketLike> client = asSocketLike(LocalSocket::createConnection("echo"));

2.2 SslSocket
^^^^^^^^^^^^^

The ``SslSocket`` is designed to be similar to ``Socket``. It take most functions of ``Socket`` such as ``connect()``, ``recv()``, ``send()``, ``peerName()``, etc.. But exclude ``recvfrom()`` and ``sendto()`` which are only used for UDP socket.

There are three constructors to create ``SslSocket``.

.. code-block:: c++
    :caption: the constructors of SslSocket

    SslSocket(HostAddress::NetworkLayerProtocol protocol = Socket::AnyIPProtocol,
            const SslConfiguration &config = SslConfiguration());

    SslSocket(std::intptr_t socketDescriptor, const SslConfiguration &config = SslConfiguration());

    SslSocket(std::shared_ptr<Socket> rawSocket, const SslConfiguration &config = SslConfiguration());

In addition, there are many function provided for obtain information from SslSocket.

.. method:: bool handshake(bool asServer, const std::string &verificationPeerName = std::string())

    Do handshake to other peer. If the parameter ``asServer`` is true, this ``SslSocket`` acts as SSL server.

    Use this function only if the ``SslSocket`` is created from plain socket.

.. method:: Certificate localCertificate() const

    Return the the topest certificate of local peer.

    Usually this function returns the same certificate as ``SslConfiguration::localCertificate()``.

.. method:: std::vector<Certificate> localCertificateChain() const

    Return the certificate chain of local peer.

    Usually this function returns the same certificate as ``SslConfiguration::localCertificate()`` and ``localCertificateChain``, plus some CA certificates from ``SslConfiguration::caCertificates``.

.. method:: std::string nextNegotiatedProtocol() const

    Return the next negotiated protocol used by the ssl connection.

    `The Application-Layer Protocol Negotiation` is needed by HTTP/2.

    .. _The Application-Layer Protocol Negotiation: https://en.wikipedia.org/wiki/Application-Layer_Protocol_Negotiation

.. method:: NextProtocolNegotiationStatus nextProtocolNegotiationStatus() const

    Return the status of the next protocol negotiation.

.. method:: SslMode mode() const

    Return the mode the ssl connection. (Server or client)

.. method:: Certificate peerCertificate() const

    Return the topest certificate of remote peer.

.. method:: std::vector<Certificate> peerCertificateChain() const

    Return the certificate chain of remote peer.

.. method:: int peerVerifyDepth() const

    Return the depth of verification. If the certificate chain of remote peer is longer than depth, the verification is failed.

.. method:: Ssl::PeerVerifyMode peerVerifyMode() const

    Return the mode of verification.

    +----------------------+--------------------------------------------------------------------------------------+
    | PeerVerifyMode       | Description                                                                          |
    +======================+======================================================================================+
    | ``VerifyNone``       | ``SslSocket`` will not request a certificate from the peer. You can set this mode    |
    |                      | if you are not interested in the identity of the other side of the connection.       |
    |                      | The connection will still be encrypted, and your socket will still send its          |
    |                      | local certificate to the peer if it's requested.                                     |
    +----------------------+--------------------------------------------------------------------------------------+
    | ``QueryPeer``        | ``SslSocket`` will request a certificate from the peer, but does not require this    |
    |                      | certificate to be valid. This is useful when you want to display peer certificate    |
    |                      | details to the user without affecting the actual SSL handshake. This mode is         |
    |                      | the default for servers.                                                             |
    +----------------------+--------------------------------------------------------------------------------------+
    | ``VerifyPeer``       | ``SslSocket`` will request a certificate from the peer during the SSL handshake      |
    |                      | phase, and requires that this certificate is valid.                                  |
    +----------------------+--------------------------------------------------------------------------------------+
    | ``AutoVerifyPeer``   | ``SslSocket`` will automatically use QueryPeer for server sockets and                |
    |                      | VerifyPeer for client sockets.                                                       |
    +----------------------+--------------------------------------------------------------------------------------+

.. method:: std::string peerVerifyName() const

    Return the name of remote peer.

.. method:: PrivateKey privateKey() const

    Return the private key used by this connection.

    This function returns the same private key to ``SslConfiguration::privateKey()``.

.. method:: SslCipher cipher() const

    Get the cipher used by this connection. If there is no cipher used, this function returns empty cipher. ``Cipher::isNull()`` returns true in that case.

    The cipher is available only after handshaking.

.. method:: Ssl::SslProtocol sslProtocol() const

    Return the ssl protocol used by this connection. TLS 1.3 connections are reported
    as ``Ssl::TlsV1_3``.

.. method:: std::string negotiatedGroup() const

    Return the key-exchange group selected by the handshake, when the linked backend
    exposes it (OpenSSL 3.0+). The bundled LibreSSL has no public accessor for the group
    chosen in TLS 1.3, so this function returns an empty string there instead of
    guessing. It is also empty before the handshake completes.

.. method:: bool isPostQuantum() const

    Return true when ``negotiatedGroup()`` names a post-quantum or hybrid group (for
    example ``X25519MLKEM768``). Returns false when the group is unknown, so treat it as
    "not proven post-quantum" rather than "proven classical".

.. method:: SslConfiguration sslConfiguration() const

    Return the configuration used by this connection.

.. method:: std::vector<SslError> sslErrors() const

    Return the errors occured while handshaking and communication.

.. method:: void setSslConfiguration(const SslConfiguration &configuration)

    Set the configuration to use. This function must called before ``handshake()`` is called.

2.3 Socks5 Proxy
^^^^^^^^^^^^^^^^

``Socks5Proxy`` provides SOCKS5 client support. You can use it to make connection to remote host via SOCKS5 proxy.

There are two constructors.

.. code-block:: c++
    :caption: the constructors of Socks5Proxy

    Socks5Proxy();

    Socks5Proxy(const std::string &hostName, std::uint16_t port,
                 const std::string &user = std::string(), const std::string &password = std::string());

The first construct an empty ``Socks5Proxy``. The address of proxy server is needed to connect to remote host.

The second constructor use the ``hostName`` and ``port`` to create a valid Socks5 Proxy.

.. method:: std::shared_ptr<Socket> connect(const std::string &remoteHost, std::uint16_t port);

    Use this function to connect to ``remoteHost`` at ``port`` via this proxy.

    Return new ``Socket`` connect to ``remoteHost`` if success.

    This function block current coroutine until the connection is made, or failed.

    The DNS query of ``remoteHost`` is made at the proxy server.

    If the connection cannot be made, a ``Socks5Exception`` is thrown (see below).

.. method:: std::shared_ptr<Socket> connect(const HostAddress &remoteHost, std::uint16_t port)

    Connect to ``remoteHost`` at ``port`` via this proxy.

    Return new ``Socket`` connect to ``remoteHost`` if success.

    This function block current coroutine until the connection is made, or failed.

    This function is similar to ``connect(std::string, std::uint16_t)`` except that there is no DNS query made.

    If the connection cannot be made, a ``Socks5Exception`` is thrown (see below).

.. method:: std::shared_ptr<SocketLike> listen(std::uint16_t port)

    Tell the Socks5 proxy to Listen at ``port``.

    Return a ``SocketLike`` object if success, otherwise returns zero pointer.

    You can call ``SocketLike::accept()`` to obtain new requests to that ``port``.

    This function block current coroutine until the server returns whether success or failed.

    The ``SocketLike::accept()`` is blocked until new request arrived.

.. method:: bool isNull() const

    Return true if there is no ``hostName`` or ``port`` of proxy server is provided.

.. method:: Capabilities capabilities() const

    Return the capabilities of proxy server.

.. method:: std::string hostName() const

    Return the ``hostName`` of proxy server.

.. method:: std::uint16_t port() const;

    Return the ``port`` of proxy server.

.. method:: std::string user() const

    Return the ``user`` used for autherication of proxy server.

.. method:: std::string password() const

    Return the ``password`` used for autherication of proxy server.

.. method:: void setCapabilities(Socks5Proxy::Capabilities capabilities)

    Set the capabilities of proxy server.

.. method:: void setHostName(const std::string &hostName)

    Set the ``hostName`` of proxy server.

.. method:: void setPort(std::uint16_t port)

    Set the ``port`` of proxy server.

.. method:: void setUser(const std::string &user)

    Set the ``user`` used for autherication of proxy server.

.. method:: void setPassword(const std::string &password)

    Set the ``password`` used for autherication of proxy server.

.. class:: Socks5Exception

    Thrown by ``Socks5Proxy::connect()`` when the connection through the proxy
    fails. The failure is classified with ``error()`` and described by
    ``errorString()``.

    .. method:: Error error() const

        Return the error classification:

        - ``ProxyConnectionRefusedError`` -- the connection to the proxy server was refused.
        - ``ProxyConnectionClosedError`` -- the proxy server closed the connection.
        - ``ProxyConnectionTimeoutError`` -- the connection to the proxy server timed out.
        - ``ProxyNotFoundError`` -- the proxy host name could not be resolved.
        - ``ProxyProtocolError`` -- SOCKS version 5 protocol error.
        - ``ProxyAuthenticationRequiredError`` -- proxy authentication failed.
        - ``SocksFailure``, ``ConnectionNotAllowed``, ``NetworkUnreachable``,
          ``HostUnreachable``, ``ConnectionRefused``, ``TTLExpired``,
          ``CommandNotSupported``, ``AddressTypeNotSupported`` -- the proxy server
          replied the corresponding CONNECT error code.

    .. method:: std::string errorString() const

        Return a human-readable message describing the error. ``what()`` returns
        the same string.

2.4 SocketServer
^^^^^^^^^^^^^^^^

2.4.1 BaseStreamServer
+++++++++++++++++++++++

BaseStreamServer is the foundational core class for building other SocketServers, providing basic socket server methods and reserving interfaces for further implementation of server types like TcpServer and KcpServer.

.. method:: BaseStreamServer(const HostAddress &serverAddress, std::uint16_t serverPort);

    Initializes the server's listening address and port, defaults to binding all network interfaces using HostAddress::Any. Also initializes event objects started and stopped to track server status.

.. method:: bool serveForever()

    Blocks to run the server, cyclically accepting client connections and processing requests.

.. method:: bool start()

    Starts the server non-blockingly, running the service in background coroutine.

.. method:: void stop()

    Immediately closes server socket and terminates all connections.

.. method:: bool wait()

    Blocks current thread until server completely stops.

.. method:: void setAllowReuseAddress(bool b)

    Sets whether to allow port reuse (SO_REUSEADDR).

.. method:: bool isSecure()

    Identifies if the server uses encrypted protocols (e.g. SSL). Default returns: false, subclasses (e.g. WithSsl) override to return true.

.. method:: std::shared_ptr<SocketLike> serverSocket()

    Gets underlying server socket object. First call will trigger serverCreate() to create socket.

.. method:: std::uint16_t serverPort()

    Gets port number bound by the server.

.. method:: HostAddress serverAddress()

    Gets IP address bound by the server.

.. method:: virtual bool serverBind()

    Binds the server to specified address and port. Default implementation: sets SO_REUSEADDR option (if allowing address reuse), calls Socket::bind() for system call.

.. method:: virtual bool serverActivate()

    Sets socket to listening state. Default implementation: calls Socket::listen(), sets maximum connection queue length.

.. method:: virtual std::shared_ptr<SocketLike> prepareRequest(std::shared_ptr<SocketLike> request);

    Preprocesses requests (e.g. SSL handshake).

.. method:: virtual bool verifyRequest(std::shared_ptr<SocketLike> request);

    Verifies request validity (e.g. IP blacklist). Default implementation: directly returns true, accepting all connections.

2.4.2 WithSsl
++++++++++++++
Adds SSL/TLS encryption to any streaming server seamlessly through template composition.

.. method:: WithSsl(const HostAddress &serverAddress, std::uint16_t serverPort, const SslConfiguration &configuration);

    Initializes SSL server, inherits from ServerType, with several other similar constructors:

.. code-block:: c++

    WithSsl(const HostAddress &serverAddress, std::uint16_t serverPort);
    WithSsl(std::uint16_t serverPort);
    WithSsl(std::uint16_t serverPort, const SslConfiguration &configuration);
.. method:: void setSslConfiguration(const SslConfiguration &configuration);

    Dynamically sets SSL configuration.

.. method:: SslConfiguration sslConfiguration() const;

    Gets SSL configuration.

.. method:: void setSslHandshakeTimeout(float sslHandshakeTimeout)

    Controls SSL handshake phase duration to prevent client-side malicious occupation.

.. method:: float sslHandshakeTimeout()

    Gets current SSL handshake timeout setting.

.. method:: virtual bool isSecure()

    Indicates server uses encrypted protocol for external code inspection.

.. method:: prepareRequest()

    Upgrades raw TCP connection to SSL connection.

2.4.3 BaseRequestHandler
+++++++++++++++++++++++++
Base class for request handling logic, users should inherit and implement concrete logic.

.. method:: void run()

    Main flow controller ensuring execution order: setup → handle → finish.

.. method:: void setup()

    Initializes request handling environment (e.g. verifying permissions, loading configurations).

.. method:: void handle()

    Implements core business logic (e.g. reading requests, processing data, returning responses).

.. method:: void finish()

    Cleans up resources (e.g. closing connections, logging, memory release). finish() should ensure resource cleanup even if business logic fails.

.. method:: void userData()

    Safely retrieves server-associated custom data (e.g. database connection pools, configuration objects).

2.4.4 Socks5RequestHandler
+++++++++++++++++++++++++++
Socks5RequestHandler implements SOCKS5 proxy protocol, inheriting from BaseRequestHandler to handle client connection requests through SOCKS5 proxy. Core features include protocol handshake, target address resolution, connection establishment, and data forwarding.

.. method:: virtual void handle()

    Main entry point for handling client SOCKS5 requests.

.. method:: bool handshake()

    Handles SOCKS5 handshake and authentication negotiation. Return value: true indicates successful handshake, false indicates failure.

.. method:: bool parseAddress(std::string *hostName, HostAddress *addr, std::uint16_t *port)

    Parses target address and port from client request.

.. method:: virtual std::shared_ptr<SocketLike> makeConnection(const std::string &hostName, const HostAddress &hostAddress,std::uint16_t port, HostAddress *forwardAddress)

    Establishes connection to target server. hostName: Target domain name (e.g. ATYP=0x03), hostAddress: Target IP address (e.g. ATYP=0x01 or 0x04), port: Target port, forwardAddress: Output parameter recording actual connected server address.

.. method:: bool sendConnectReply(const HostAddress &hostAddress, std::uint16_t port)

    Sends connection success response to client.

.. method:: bool sendFailedReply()

    Sends connection failure response.

.. method:: virtual void exchange(std::shared_ptr<SocketLike> request, std::shared_ptr<SocketLike> forward)

    Bidirectionally forwards data between client and target server.

.. method:: doConnect()

    Allows subclass extension for connection success behavior.

.. method:: doFailed()

    Allows subclass extension for connection failure behavior.

.. method:: virtual void logProxy(const std::string &hostName, const HostAddress &hostAddress, std::uint16_t port,const HostAddress &forwardAddress, bool success)

    Logs detailed proxy request information.

2.4.5 TcpServer
++++++++++++++++

Encapsulates the creation, binding, and listening of TCP servers. Implements business logic decoupling through the template parameter RequestHandler. Supports high-concurrency connections based on coroutine concurrency model.

.. method:: TcpServer(const HostAddress &serverAddress, std::uint16_t serverPort);

    Initialize the TCP server, bind to the specified address and port. Directly calls the constructor of ``BaseStreamServer``. If no address is specified, it defaults to binding all network interfaces (HostAddress::Any).

.. method:: virtual std::shared_ptr<SocketLike> serverCreate();

    Create the underlying TCP server socket.

.. method:: virtual void processRequest(std::shared_ptr<SocketLike> request)

    Handle a single client connection request.

.. code-block:: c++
    :caption: Example: Simple TCP Server

    
    #include "qtng.h"
    using namespace  qtng;
    class EchoHandler : public BaseRequestHandler // Inherit BaseRequestHandler and override handle()
    {
    protected:
        void handle()  {
            ngDebug()<<"Received message";
            std::int32_t size=1024;
            std::string data=request->recvall(size);
            ngDebug()<<std::string(data);
        }
    };
    int main()
    {
        // Create the server, listen on port 8080
        TcpServer<EchoHandler> server(8080);
        // Configure server parameters
        server.setRequestQueueSize(100); // Set connection queue length
        server.setAllowReuseAddress(true); // Allow port reuse
        // Start the server (blocking operation)
        if (!server.serveForever()) {
            ngDebug() << "Server startup failed!";
            return 1;
        }
        return 0;
    }

2.4.6 KcpServer
++++++++++++++++
KCP protocol server implementation.

.. method:: KcpServer(const HostAddress &serverAddress, std::uint16_t serverPort)

    Initialize the KCP server, bind to the specified address and port. Directly calls the constructor of ``BaseStreamServer``. If no address is specified, it defaults to binding all network interfaces (HostAddress::Any).

.. method:: virtual std::shared_ptr<SocketLike> serverCreate()

    Call ``KcpSocket::createServer()`` to create the KCP server, implemented via the KcpSocket class. This method initializes KCP sessions, binds to the specified address/port, and sets default parameters (e.g., MTU size, window size).

.. method:: virtual void processRequest(std::shared_ptr<SocketLike> request)

    After accepting a client connection, instantiate the user-defined RequestHandler and pass the KCP session (encapsulated as a SocketLike object) to the business logic processing module.

3. Http Client
--------------

``HttpSession`` is an HTTP 1.0/1.1 and HTTP/2 client (HTTPS negotiates ``h2`` via ALPN; Server Push is not supported, and there is no HTTP/2 server). The HTTP/2 path supports multiplexing, connection/stream flow control, ``MAX_CONCURRENT_STREAMS``, HEADERS/CONTINUATION fragmentation, trailer consumption, and streaming reads via ``streamResponse``. It has automatic cookie management and automatic redirection. ``HttpSession::send()`` is the core function, which sends request to web server, then parses the response. Other than these, ``HttpSession`` provides many shortcut function, such as ``get()``, ``post()``, ``query()``, ``head()``, etc. Those functions help you to make http request in one line code.

``HttpSession`` can use Socks5 proxy which is default to none. However the support for HTTP proxy has not been implemented yet.

Cookies are parsed and stored using ``HttpSession::cookieJar()``. All response can be stored using ``HttpSession::cacheManager()`` which default to none. qtng provides a ``HttpMemoryCacheManager`` which stores all cacheable responses in memory.

.. code-block:: c++
    :caption: examples to send http request

    HttpSession session;

    // use send()
    HttpRequest request;
    request.setUrl("https://qtng.org/");
    request.setMethod("GET");
    request.setTimeout(10.0f);
    HttpResponse response = session.send(request);
    ngDebug() << response.statusCode() << request.statusText() << response.isOk() << response.body().size();

    // use shortcuts
    HttpResponse response = session.get("https://qtng.org/");
    ngDebug() << response.statusCode() << request.statusText() << response.isOk() << response.body().size();

    std::map<std::string, std::string> query;
    query.insert("username", "panda");
    query.insert("password", "xoxoxoxox");
    HttpResponse response = session.post("https://qtng.org/login/", query);
    ngDebug() << response.statusCode() << request.statusText() << response.isOk() << response.body().size();

    // use cache cache manager
    session.setCacheManager(std::shared_ptr<HttpCacheManager>::create());

The ``HttpRequest`` provides a number of functions for fine-grained control of requests to the web server. The most used functions are ``setMethod()``, ``setUrl()``, ``setBody()``, ``setTimeout()``.

The ``HttpResponse`` provides functions to parse HTTP response. If some error occured, such as connection timout, HTTP 500 error, and others, ``HttpResonse::isOk()`` returns false. So, always check it before use ``HttpResonse``. The detail of errors is ``HttpResonse::error()``.

There is a special function ``HttpRequest::setStreamResponse()`` which indicate that ``HttpResponse`` do not parse the response body. Then, you can take the HTTP connection as plain Socket using ``HttpResponse::takeStream()``.


3.1 HttpSession
^^^^^^^^^^^^^^^

.. method:: HttpResponse send(HttpRequest &request)

    Send http request to web server, and parses the response.

.. method:: std::shared_ptr<HttpCookieJar> cookieJar()

    Return the cookie manager.

    Note: the setter ``setCookieJar(...)`` has not been implemented yet.

.. method:: HttpCookie cookie(const std::string &url, const std::string &name)

    Return the specified cookie of ``url``.

    Cookies are always associated with a URL. So you should provide two parameters ``url`` and ``name`` together.

.. method:: void setMaxConnectionsPerServer(int maxConnectionsPerServer)

    Set the max connections per server to connect. The default value is 10, means that if you make more than 10 requests to a web server, some requests would be blocked untils the first 10 requests finished.

    If ``maxConnectionsPerServer`` less than 0, ``HttpSession`` omit the limit.

.. method:: int maxConnectionsPerServer()

    Return the current max connections per server to connect.

.. method:: void setDebugLevel(int level)

    If debug level is more than 0, ``HttpSession`` will print the digest sent to or received from web server.

    If debug level is more than 1, ``HttpSession`` will print the full content sent to or received from web server, especially the full response body. This can lead to a lot of screen scrolling.

.. method:: void disableDebug()

    Disable printing debug information.

.. method:: void setDefaultUserAgent(const std::string &userAgent)

    Set the default user agent string.

    The default value is "Mozilla/5.0 (X11; Linux x86_64; rv:52.0) Gecko/20100101 Firefox/52.0", which is my favourite browser.

.. method:: std::string defaultUserAgent() const

    Return the default user agent string.

    Each individual ``HttpRequest`` can set its own user agent string using ``HttpRequest::setUserAgent()``

.. method:: HttpVersion defaultVersion() const

    Return the default HTTP version to use.

    The default value is Http 1.1

    Each individual ``HttpRequest`` can set its own http version using ``HttpRequest::setVersion()``

.. method:: HttpVersion defaultVersion() const

    Return the default http version.

.. method:: void setDefaultConnectionTimeout(float timeout)

    Set the default connection timeout, which default to 10 seconds.

    This limit only apply before connection established. If the ``HttpSession`` can not connect to web server, a ``ConnectTimeout`` error is set to ``HttpResponse``.

    Each individual ``HttpRequest`` can set its own timeout.

.. method:: float defaultConnnectionTimeout() const

    Return the default connection timeout.

.. method:: void setSocks5Proxy(std::shared_ptr<Socks5Proxy> proxy)

    Set the SOCKS5 proxy.

.. method:: std::shared_ptr<Socks5Proxy> socks5Proxy() const

    Return the SOCKS5 proxy.

.. method:: void setProxySwitcher(HttpSession *session, std::shared_ptr<BaseProxySwitcher> switcher)

    Installs a proxy switcher on the session. Each request asks the switcher through ``selectSocketProxy()`` / ``selectHttpProxy()`` which proxy (if any) to use, so a custom ``BaseProxySwitcher`` subclass really participates in per-request routing. Passing a null switcher resets the session to a default ``SimpleProxySwitcher``.

.. method:: void setCacheManager(std::shared_ptr<HttpCacheManager> cacheManager)

    Set the cache manager.

.. method:: std::shared_ptr<HttpCacheManager> cacheManager() const

    Return the cache manager.

.. method:: HttpResponse get(const std::string &url)

    Send HTTP request to web server using GET method.

    There are many similar functions:

    .. code-block:: c++

        HttpResponse get(const std::string &url, const std::map<std::string, std::string> &query);
        HttpResponse get(const std::string &url, const std::map<std::string, std::string> &query, const std::map<std::string, std::string> &headers);
        HttpResponse get(const std::string &url, const qtng::utils::UrlQuery &query);
        HttpResponse get(const std::string &url, const qtng::utils::UrlQuery &query, const std::map<std::string, std::string> &headers);
        HttpResponse get(const std::string &url, const std::map<std::string, std::string> &query);
        HttpResponse get(const std::string &url, const std::map<std::string, std::string> &query, const std::map<std::string, std::string> &headers);
        HttpResponse get(const std::string &url, const qtng::utils::UrlQuery &query);
        HttpResponse get(const std::string &url, const qtng::utils::UrlQuery &query, const std::map<std::string, std::string> &headers);

        HttpResponse head(const std::string &url, const std::map<std::string, std::string> &query);
        HttpResponse head(const std::string &url, const std::map<std::string, std::string> &query, const std::map<std::string, std::string> &headers);
        HttpResponse head(const std::string &url, const qtng::utils::UrlQuery &query);
        HttpResponse head(const std::string &url, const qtng::utils::UrlQuery &query, const std::map<std::string, std::string> &headers);
        HttpResponse head(const std::string &url, const std::map<std::string, std::string> &query);
        HttpResponse head(const std::string &url, const std::map<std::string, std::string> &query, const std::map<std::string, std::string> &headers);
        HttpResponse head(const std::string &url, const qtng::utils::UrlQuery &query);
        HttpResponse head(const std::string &url, const qtng::utils::UrlQuery &query, const std::map<std::string, std::string> &headers);

        HttpResponse options(const std::string &url, const std::map<std::string, std::string> &query);
        HttpResponse options(const std::string &url, const std::map<std::string, std::string> &query, const std::map<std::string, std::string> &headers);
        HttpResponse options(const std::string &url, const qtng::utils::UrlQuery &query);
        HttpResponse options(const std::string &url, const qtng::utils::UrlQuery &query, const std::map<std::string, std::string> &headers);
        HttpResponse options(const std::string &url, const std::map<std::string, std::string> &query);
        HttpResponse options(const std::string &url, const std::map<std::string, std::string> &query, const std::map<std::string, std::string> &headers);
        HttpResponse options(const std::string &url, const qtng::utils::UrlQuery &query);
        HttpResponse options(const std::string &url, const qtng::utils::UrlQuery &query, const std::map<std::string, std::string> &headers);

        HttpResponse delete_(const std::string &url, const std::map<std::string, std::string> &query);
        HttpResponse delete_(const std::string &url, const std::map<std::string, std::string> &query, const std::map<std::string, std::string> &headers);
        HttpResponse delete_(const std::string &url, const qtng::utils::UrlQuery &query);
        HttpResponse delete_(const std::string &url, const qtng::utils::UrlQuery &query, const std::map<std::string, std::string> &headers);
        HttpResponse delete_(const std::string &url, const std::map<std::string, std::string> &query);
        HttpResponse delete_(const std::string &url, const std::map<std::string, std::string> &query, const std::map<std::string, std::string> &headers);
        HttpResponse delete_(const std::string &url, const qtng::utils::UrlQuery &query);
        HttpResponse delete_(const std::string &url, const qtng::utils::UrlQuery &query, const std::map<std::string, std::string> &headers);

.. method:: HttpResponse post(const std::string &url, const std::string &body)

    Send HTTP request to web server using POST method.

    There are many similar functions:

    .. code-block:: c++

        HttpResponse post(const std::string &url, const std::string &body);
        HttpResponse post(const std::string &url, const std::map<std::string, std::string> &body);
        HttpResponse post(const std::string &url, const qtng::utils::UrlQuery &body);
        HttpResponse post(const std::string &url, const FormData &body);
        HttpResponse post(const std::string &url, const std::string &body, const std::map<std::string, std::string> &headers);
        HttpResponse post(const std::string &url, const std::map<std::string, std::string> &body, const std::map<std::string, std::string> &headers);
        HttpResponse post(const std::string &url, const qtng::utils::UrlQuery &body, const std::map<std::string, std::string> &headers);
        HttpResponse post(const std::string &url, const FormData &body, const std::map<std::string, std::string> &headers);
        HttpResponse post(const std::string &url, const std::string &body);
        HttpResponse post(const std::string &url, const std::map<std::string, std::string> &body);
        HttpResponse post(const std::string &url, const qtng::utils::UrlQuery &body);
        HttpResponse post(const std::string &url, const FormData &body);
        HttpResponse post(const std::string &url, const std::string &body, const std::map<std::string, std::string> &headers);
        HttpResponse post(const std::string &url, const std::map<std::string, std::string> &body, const std::map<std::string, std::string> &headers);
        HttpResponse post(const std::string &url, const qtng::utils::UrlQuery &body, const std::map<std::string, std::string> &headers);
        HttpResponse post(const std::string &url, const FormData &body, const std::map<std::string, std::string> &headers);

        HttpResponse query(const std::string &url, const std::string &body);
        HttpResponse query(const std::string &url, std::shared_ptr<FileLike> body);
        HttpResponse query(const std::string &url, const std::map<std::string, std::string> &body);
        HttpResponse query(const std::string &url, const qtng::utils::UrlQuery &body);
        HttpResponse query(const std::string &url, const FormData &body);
        HttpResponse query(const std::string &url, const std::string &body, const std::map<std::string, std::string> &headers);
        HttpResponse query(const std::string &url, std::shared_ptr<FileLike> body, const std::map<std::string, std::string> &headers);
        HttpResponse query(const std::string &url, const std::map<std::string, std::string> &body, const std::map<std::string, std::string> &headers);
        HttpResponse query(const std::string &url, const qtng::utils::UrlQuery &body, const std::map<std::string, std::string> &headers);
        HttpResponse query(const std::string &url, const FormData &body, const std::map<std::string, std::string> &headers);

        HttpResponse patch(const std::string &url, const std::string &body);
        HttpResponse patch(const std::string &url, const std::map<std::string, std::string> &body);
        HttpResponse patch(const std::string &url, const qtng::utils::UrlQuery &body);
        HttpResponse patch(const std::string &url, const FormData &body);
        HttpResponse patch(const std::string &url, const std::string &body, const std::map<std::string, std::string> &headers);
        HttpResponse patch(const std::string &url, const std::map<std::string, std::string> &body, const std::map<std::string, std::string> &headers);
        HttpResponse patch(const std::string &url, const qtng::utils::UrlQuery &body, const std::map<std::string, std::string> &headers);
        HttpResponse patch(const std::string &url, const FormData &body, const std::map<std::string, std::string> &headers);
        HttpResponse patch(const std::string &url, const std::string &body);
        HttpResponse patch(const std::string &url, const std::map<std::string, std::string> &body);
        HttpResponse patch(const std::string &url, const qtng::utils::UrlQuery &body);
        HttpResponse patch(const std::string &url, const FormData &body);
        HttpResponse patch(const std::string &url, const std::string &body, const std::map<std::string, std::string> &headers);
        HttpResponse patch(const std::string &url, const std::map<std::string, std::string> &body, const std::map<std::string, std::string> &headers);
        HttpResponse patch(const std::string &url, const qtng::utils::UrlQuery &body, const std::map<std::string, std::string> &headers);
        HttpResponse patch(const std::string &url, const FormData &body, const std::map<std::string, std::string> &headers);

        HttpResponse put(const std::string &url, const std::string &body);
        HttpResponse put(const std::string &url, const std::map<std::string, std::string> &body);
        HttpResponse put(const std::string &url, const qtng::utils::UrlQuery &body);
        HttpResponse put(const std::string &url, const FormData &body);
        HttpResponse put(const std::string &url, const std::string &body, const std::map<std::string, std::string> &headers);
        HttpResponse put(const std::string &url, const std::map<std::string, std::string> &body, const std::map<std::string, std::string> &headers);
        HttpResponse put(const std::string &url, const qtng::utils::UrlQuery &body, const std::map<std::string, std::string> &headers);
        HttpResponse put(const std::string &url, const FormData &body, const std::map<std::string, std::string> &headers);
        HttpResponse put(const std::string &url, const std::string &body);
        HttpResponse put(const std::string &url, const std::map<std::string, std::string> &body);
        HttpResponse put(const std::string &url, const qtng::utils::UrlQuery &body);
        HttpResponse put(const std::string &url, const FormData &body);
        HttpResponse put(const std::string &url, const std::string &body, const std::map<std::string, std::string> &headers);
        HttpResponse put(const std::string &url, const std::map<std::string, std::string> &body, const std::map<std::string, std::string> &headers);
        HttpResponse put(const std::string &url, const qtng::utils::UrlQuery &body, const std::map<std::string, std::string> &headers);
        HttpResponse put(const std::string &url, const FormData &body, const std::map<std::string, std::string> &headers);


.. method:: HttpResponse query(const std::string &url, const std::string &body)

    Send HTTP request to web server using the QUERY method, defined by `RFC 10008 <https://www.rfc-editor.org/rfc/rfc10008.html>`_.

    QUERY is a safe and idempotent method: on the wire it looks like POST
    (the input travels as request content), but it carries GET semantics, so
    caches and automatic retries may treat it as harmless. This is the right
    tool when the query parameters are too long for a URI, hard to encode as a
    URI, or should stay out of access logs and browser history.

    Per RFC 10008 the server must reject a QUERY request that lacks a
    ``Content-Type`` header, so pass one explicitly when sending a raw body.
    On redirects, QUERY keeps its method and content for 301/302/307/308 and
    only degrades to a plain GET on 303.

    There are many similar functions:

    .. code-block:: c++

        HttpResponse query(const std::string &url, const std::string &body);
        HttpResponse query(const std::string &url, std::shared_ptr<FileLike> body);
        HttpResponse query(const std::string &url, const std::map<std::string, std::string> &body);
        HttpResponse query(const std::string &url, const qtng::utils::UrlQuery &body);
        HttpResponse query(const std::string &url, const FormData &body);
        HttpResponse query(const std::string &url, const std::string &body, const std::map<std::string, std::string> &headers);
        HttpResponse query(const std::string &url, std::shared_ptr<FileLike> body, const std::map<std::string, std::string> &headers);
        HttpResponse query(const std::string &url, const std::map<std::string, std::string> &body, const std::map<std::string, std::string> &headers);
        HttpResponse query(const std::string &url, const qtng::utils::UrlQuery &body, const std::map<std::string, std::string> &headers);
        HttpResponse query(const std::string &url, const FormData &body, const std::map<std::string, std::string> &headers);

.. method:: int webSocketErrorCode() const

    Return the last WebSocket handshake error code from ``HttpSession::ws(...)``.
    Returns ``0`` (``WebSocketConnection::NoError``) when the last handshake succeeds.
    Returns the HTTP status code when the handshake fails due to non-101 HTTP response.
    Returns ``1002`` (``WebSocketConnection::ProtocolError``) for header/accept validation failures.
    Returns ``-1`` for transport/request errors where no valid HTTP response status is available.

.. method:: std::string webSocketErrorReason() const

    Return the last WebSocket handshake error reason from ``HttpSession::ws(...)``.
    Empty string means no error.

.. method:: std::shared_ptr<SslConfiguration> sslConfiguration()

    Return the SSL configuration used by ``HttpSession`` for HTTPS connections.

.. method:: void setSslConfiguration(const std::shared_ptr<SslConfiguration> &configuration)

    Set the SSL configuration used by ``HttpSession`` for HTTPS connections.

.. method:: std::shared_ptr<WebSocketConfiguration> webSocketConfiguration()

    Return the WebSocket configuration used by ``HttpSession`` for WebSocket connections.

.. method:: void setWebSocketConfiguration(const std::shared_ptr<WebSocketConfiguration> &configuration)

    Set the WebSocket configuration used by ``HttpSession`` for WebSocket connections.

3.2 HttpResponse
^^^^^^^^^^^^^^^^

.. method:: qtng::utils::Url url() const

    Return the url of response. In most cases, it is the url of request. If there are redirections, it is the url of last response.

.. method:: void setUrl(const std::string &url)

    Set the url of response. This function is called by ``HttpSession``.

.. method:: int statusCode() const

    Return the status code of response, such as 200 for success, 404 for not found, and 500 for internal error of server.

.. method:: void setStatusCode(int statusCode)

    Set the status code of response. This function is called by ``HttpSession``.

.. method:: std::string statusText() const

    Return the status text of response, such as ``OK`` for success, ``Not Found`` or ``Bad Gateway`` for failed.

.. method:: void setStatusText(const std::string &statusText)

    Set the status text of response. This function is called by ``HttpSession``.

.. method:: std::vector<HttpCookie> cookies() const

    Return the cookies of repsonse.

.. method:: void setCookies(const std::vector<HttpCookie> &cookies)

    Set the cookies of response. This function is called by ``HttpSession``.

.. method:: HttpRequest request() const

    Return the request sent to server. In most cases, it is the request you sent. If there are redirections, it is the new request made by ``HttpSession``.

.. method:: std::int64_t elapsed() const

    The elapsed time in milliseconds, which started from ``HttpSession`` getting request, end at error occured or finished parsing.

.. method:: void setElapsed(std::int64_t elapsed)

    Set the elapsed time. This function is called by ``HttpSession``.

.. method:: std::vector<HttpResponse> history() const

    The previous responses. In most cases, it is an empty list. If there are redirections, it is not empty.

.. method:: void setHistory(const std::vector<HttpResponse> &history)

    Set the previous response. This function is called by ``HttpSession``.

.. method:: HttpVersion version() const

    Return the HTTP version of response. The value can be HTTP 1.0 or HTTP 1.1.

    Note: HTTP 2.0 is not supported yet.

.. method:: void setVersion(HttpVersion version)

    Set the HTTP version of response. This function is called by ``HttpSession``.

.. method:: std::string body() const

    Return the content of response as ``std::string``. Shares the same path as
    ``bodyAsFile()``: if a stream was set with ``setBody(std::shared_ptr<FileLike>)``,
    it is read into memory and cached; later calls return the cache. After the
    read, the stream is cleared and ``bodyFile()`` returns ``nullptr``.

    A status that forbids a payload (``1xx``, ``204``, ``205``, ``304``) yields
    an empty string: there is no body to read on the wire, and reading would
    otherwise block until the peer closes a kept-alive connection. The same
    holds for any response to a ``HEAD`` request, which never carries a body
    regardless of what its ``Content-Length`` announces.

.. method:: void setBody(std::shared_ptr<FileLike> bodyFile)

    Set the body as a stream instead of buffering it. Server handlers write the
    stream with ``sendfile()``; a stream whose ``size()`` is negative is sent
    with chunked transfer encoding (closed-delimited for an ``HTTP/1.0`` peer,
    which has no chunked encoding). Both ``body()`` and ``bodyAsFile()`` see
    this stream.

.. method:: std::shared_ptr<FileLike> bodyFile() const

    Return the stream set by ``setBody(std::shared_ptr<FileLike>)``, or
    ``nullptr`` when the body is held in memory.

.. method:: static HttpResponse json(const std::string &json, HttpStatus status = OK)
.. method:: static HttpResponse plain(const std::string &text, HttpStatus status = OK)
.. method:: static HttpResponse redirect(const std::string &location, HttpStatus status = MovedPermanently)
.. method:: static HttpResponse status(HttpStatus status)
.. method:: static HttpResponse file(const Path &path)

    Response factories for server handlers. ``json()`` and ``plain()`` set the
    matching ``Content-Type`` and ``Content-Length``; ``redirect()`` sets
    ``Location`` and an empty body; ``status()`` creates an empty response.
    ``file()`` opens the file and returns a response whose body is the stream,
    so the file is written with ``sendfile()`` and never loaded into memory. A
    missing file, a directory or an unreadable path yields ``404 Not Found``.



.. method:: std::string text()

    Return the content of response as UTF-8 string.

.. method:: std::string html()

    Return the content of response as string. The encoding is detected from HTTP header and HTML document.

    Note: This function has not been implemented and is currently equivalent to text.

.. method:: bool isOk() const

    Return false if some error occured.

    Note: This function should always be called first before using other functions.

.. method:: bool hasNetworkError() const

    Return true if some network error occured.

.. method:: bool hasHttpError() const

    Return true if an HTTP error occured.

.. method:: std::shared_ptr<RequestError> error() const

    Return the error.

.. method:: void setError(std::shared_ptr<RequestError> error)

    Set the error. This function is called by ``HttpSession``.

.. method:: std::shared_ptr<SocketLike> takeStream(std::string *readBytes)

    In most cases, ``HttpSession`` returns ``HttpResponse`` only if it read all headers and content from server. But you can set ``HttpRequest::streamResponse()`` to ``true``, ``HttpSession`` will return ``HttpResonse`` immediately after reading the HTTP headers.

    ``takeStream()`` returns the http connection.

3.3 HttpRequest
^^^^^^^^^^^^^^^

.. method:: std::string method() const

    Return the method of request.

.. method:: void setMethod(const std::string &method)

    Set the method of request. Can be ``GET``, ``POST``, ``PUT``, etc.

.. method:: qtng::utils::Url url() const

    Return the url of request.

.. method:: void setUrl(const std::string &url)

    Set the url of request.

.. method:: void setUrl(const std::string &url)

    Set the url of request.

.. method:: qtng::utils::UrlQuery query() const

    Return the query string of request.

.. method:: void setQuery(const std::map<std::string, std::string> &query)

    Set the query string of request.

.. method:: void setQuery(const qtng::utils::UrlQuery &query)

    Set the query string of request.

.. method:: std::vector<HttpCookie> cookies() const

    Set the cookies of request.

.. method:: void setCookies(const std::vector<HttpCookie> &cookies)

    Set the cookies of request.

.. method:: std::string body() const

    Return the body of request.

.. method:: std::string bodyAsString() const

    Return the body of request as an in-memory string.

    The content is extracted from the body ``FileLike`` itself, so no separate
    copy is kept: only ``BytesIO`` (what ``setBody(std::string)`` and its
    map/UrlQuery/FormData helpers construct) exposes its full content
    regardless of the read position, and returns it here. Any other
    ``FileLike`` stream is consumed by the first send attempt and yields an
    empty string, in which case the caller must rewind the stream itself
    before retrying. This lets the session re-send a QUERY/POST body when
    following a redirect.

.. method:: std::string readBodyAsString(bool *ok = nullptr) const

    Read the whole body and return it. Unlike ``bodyAsString()``, this also
    consumes a streaming body, so it is the right call inside an
    ``HttpJunction`` handler. ``ok`` is set to false when reading the stream
    failed.

.. method:: void setBody(const char *body, size_t size)
.. method:: void setBody(const std::string &body)

    Set the body of request. The ``std::string`` overload forwards to the
    pointer/size form.

    There are serveral variant functions:

    .. code-block:: c++

        void setBody(const FormData &formData);
        void setBody(const std::map<std::string, std::string> form);
        void setBody(const qtng::utils::UrlQuery &form);

.. method:: std::string userAgent() const

    Return the user agent string of request.

.. method:: void setUserAgent(const std::string &userAgent)

    Set the user agent string of request.

.. method:: int maxBodySize() const

    Return the max body size of response.

    Note: this limit apply to response, not request. If server returns a response larger that this size, ``HttpSession`` will report an ``UnrewindableBodyError`` error.

.. method:: void setMaxBodySize(int maxBodySize)

    Set the max body size of response.

    Note: see ``maxBodySize()``.

.. method:: int maxRedirects() const

    Return the max redirections allow. Set to 0 will disable HTTP redirection.

    Note: When this limit is exceeded, ``HttpSession`` will report an ``TooManyRedirects`` error.

.. method:: void setMaxRedirects(int maxRedirects)

    Set the max redirections allow.

    Note: see ``maxRedirects()``.

.. method:: HttpVersion version() const

    Return the HTTP version of request. Default to ``Unkown``, means that ``HttpSession::defaultVersion()`` is used instead.

    Note:: ``HttpSession::defaultVersion()`` is default to HTTP 1.1

.. method:: void setVersion(HttpVersion version)

    Set the HTTP version of request.

    Note:: see ``version()``.

.. method:: bool streamResponse() const

    If true, indicate that ``HttpResponse`` is returned without reading HTTP content.

    Note: see ``HttpResponse::takeStream()``.

.. method:: void setStreamResponse(bool streamResponse)

    Set true to let ``HttpSession`` return ``HttpResponse`` without reading HTTP content.

    Note: see ``HttpResponse::takeStream()``.

.. method:: float tiemout() const

    Return the connection timeout.

    Note: this restriction only apply in connecting phase. You could use ``qtng::Timeout`` to manage the timeout over the entire request.

.. method:: void setTimeout(float timeout);

    Set the connection timeut.

    Note: see ``timeout()``.


3.4 FormData
^^^^^^^^^^^^

``FormData`` is the HTTP form for POST. It is needed for uploading files.

Note: see ``void HttpRequest::setBody(const FormData &formData)``.

.. method:: void addFile(const std::string &name, const std::string &filename, const char *data, size_t dataSize, const std::string &contentType = std::string())
.. method:: void addFile(const std::string &name, const std::string &filename, const std::string &data, const std::string &contentType = std::string())

    Add a file to the field in ``name`` of form.

.. method:: void addQuery(const std::string &key, const std::string &value)

    Set the field in ``name`` of form to ``value``.

.. method:: static std::string makeBoundary()

    Generate a random multipart boundary. The constructor calls it to initialize the ``boundary`` member.


3.4 HTTP errors
^^^^^^^^^^^^^^^

Before using the ``HttpResponse``, you should check ``HttpResonse::isOk()``. If the function returns false,  the response is bad. At this point, ``HttpResponse::error()`` returns an instance of following types:

* RequestError

    All error is request error.

* HTTPError

    Web server returns an HTTP error. The error code is ``HTTPError::statusCode()``.

* ConnectionError

    Connection is broken while reading or sending data.

* ProxyError

    Can not connect to web server through proxy.

* SSLError

    Can not make SSL connection, handshake failed.

* RequestTimeout

    Timeout while reading or sending data.

    ``RequestTimeout`` is also a ``ConnectionError``.

* ConnectTimeout

    Timeout while conneting to server.

    ``ConnectTimeout`` is also a ``ConnectionError`` and a ``RequestTimeout``.

* ReadTimeout

    Timeout while reading.

    ``ReadTimeout`` is also a ``RequestTimeout``.

* URLRequired

    There is not url in request.

* TooManyRedirects

    Web server return too many redirection responses.

* MissingSchema

    The url of request misses schema.

    Note: ``HttpSession`` only supports ``http`` and ``https``.

* InvalidScheme

    The url of request has an unsupported schema other than ``http`` and ``https``.

* UnsupportedVersion

    The HTTP version is not supported.

    Note: ``HttpSession`` supports HTTP 1.0, 1.1, and HTTP/2 as a client. HTTP/3 is not implemented. Server Push is not supported.

* InvalidURL

    The url of request is invalid.

* InvalidHeader

    The server returns invalid header.

* ChunkedEncodingError

    The server returns bad chuncked encoding body.

* ContentDecodingError

    Can not decode the body of response.

* StreamConsumedError

    The stream is consumed while reading body.

* UnrewindableBodyError

    The body is too large.


4. Http Server
--------------

4.1 Basic Http Server
^^^^^^^^^^^^^^^^^^^^^

4.1.1 BaseHttpRequestHandler
++++++++++++++++++++++++++++

Base class for handling HTTP requests, providing core functionality for HTTP protocol parsing, response generation, and error handling.

.. method:: BaseHttpRequestHandler()

    Initializes default parameters: HTTP version defaults to Http1_1, request timeout (requestTimeout) defaults to 1 hour, maximum request body size (maxBodySize) defaults to 32MB, connection state (closeConnection) initially set to Maybe.

.. method:: virtual void handle()

    Processes requests in a loop until closeConnection is marked as Yes, calls handleOneRequest() to process individual requests.

.. method:: virtual void handleOneRequest()

    Sets timeout limit (Timeout timeout(requestTimeout)), calls parseRequest() to parse request headers, dispatches to specific HTTP method handlers via doMethod().

.. method:: virtual bool parseRequest()

    Parses request line (e.g. GET /path HTTP/1.1), extracts method/path/version, parses and stores headers, handles Connection header to determine keep-alive, returns true on success or false on failure (automatically sends 400 error).

.. method:: void doMethod

    HTTP method dispatcher. All methods return 501 Not implemented by default. The following methods require subclass implementation:

    .. code-block:: c++

        virtual void doGET();
        virtual void doPOST();
        virtual void doQUERY();  // RFC 10008
        virtual void doPUT();
        virtual void doDELETE();
        virtual void doPATCH();
        virtual void doHEAD();
        virtual void doOPTIONS();
        virtual void doTRACE();
        virtual void doCONNECT();

.. method:: bool sendError(HttpStatus status, const std::string &message = std::string())

    Generates standard error page (HTML format), sends error response headers (status code, Content-Type, etc.), logs error via logError().

.. method:: void sendCommandLine(HttpStatus status, const std::string &shortMessage)

    Sends status line (e.g. HTTP/1.1 200 OK).

.. method:: void sendHeader(const std::string &name, const std::string &value)

    Adds response header (automatically handles Connection logic).

.. method:: void sendHeader(KnownHeader name, const std::string &value)

    Same functionality as sendHeader.

.. method:: bool endHeader()

    Finalizes headers with \r\n, returns true on success.

.. method:: std::shared_ptr<FileLike> bodyAsFile(bool processEncoding = true)

    Reads request body via Content-Length or Transfer-Encoding, handles GZIP/DEFLATE decompression (requires QTNG_HAVE_ZLIB), supports chunked encoding. Returns readable FileLike object containing request body.

.. method:: bool readBody()

    Reads the complete request body into the ``body`` member, honoring ``Content-Length`` / ``Transfer-Encoding``, the ``maxBodySize`` limit and content decoding (see ``bodyAsFile()``). Returns true on success, false on error (for example when the body exceeds the configured limit).

.. method:: bool writeServerResponse(const HttpResponse &response)

    Serializes a response value onto the wire: status line, headers, cookies, then the body. ``Content-Length``, transfer framing and the ``Connection`` header are derived from the body and the status code, so a body file is streamed with ``sendfile()`` and a stream of unknown size is sent chunked (or, for an ``HTTP/1.0`` peer which has no chunked encoding, closed-delimited). ``1xx``/``204``/``304`` carry no length and no body, ``205`` announces ``Content-Length: 0``, and a ``HEAD`` never writes a body. Returns false when the write failed.

.. method:: static std::string normalizePath(const std::string &path)

    Normalizes a request path using strict URL parsing: collapses ``.`` / ``..`` path segments and keeps the query string. For example ``/a/../b`` becomes ``/b`` and ``/a?x=1`` stays ``/a?x=1``.

.. method:: bool switchToWebSocket()

    Validates Upgrade: websocket and the Connection header containing an "Upgrade" token (case-insensitive), then responds with 101 Switching Protocols and ``Sec-WebSocket-Accept`` computed per RFC6455 as ``base64(SHA1(sec-websocket-key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"))``, marking the connection upgraded to WebSocket.

.. method:: virtual void logRequest(HttpStatus status, int bodySize);

    Logs client address, request method, status code, and response body size.

.. method:: virtual void logError(HttpStatus status, const std::string &shortMessage, const std::string &longMessage);

    Logs error status and messages.

4.1.2 StaticHttpRequestHandler
++++++++++++++++++++++++++++++
Inherits ``BaseHttpRequestHandler``. Handles static resource requests with file transfer, directory listing, auto-index file detection. Includes path traversal protection, automatic MIME type detection, and XSS protection.

.. method:: std::shared_ptr<FileLike> serveStaticFiles(const Path &dir, const std::string &subPath)

    Returns file content or directory listing based on given directory and subpath.

.. method:: std::shared_ptr<FileLike> listDirectory(const Path &dir, const std::string &displayDir)

    Generates HTML directory listing page with clickable links for files/subdirectories.

.. method:: Path getIndexFile(const Path &dir)

    Checks for index.html/index.htm in directory. Returns file info if exists, otherwise empty. Determines whether to display default index file when accessing directories.

.. method:: virtual bool loadMissingFile(const Path &fileInfo);

    Returns false by default. Subclasses can override to generate/retrieve missing files.

4.1.3 SimpleHttpRequestHandler
+++++++++++++++++++++++++++++++
Inherits ``StaticHttpRequestHandler``. Preconfigured static file server with out-of-the-box basic HTTP file serving.

.. method:: void setRootDir(const Path &rootDir)

    Sets accessible root directory. Ensure process has read permissions. Recommended to set before server startup to avoid race conditions.

.. method:: virtual void doGET() override;

    Handles GET requests using parent class's serveStaticFiles method.

.. method:: virtual void doHEAD() override;

    Handles HEAD requests using parent class's serveStaticFiles method.

4.1.4 BaseHttpProxyRequestHandler
++++++++++++++++++++++++++++++++++
Implements core logic for HTTP proxy, supporting forward proxy and tunnel proxy (e.g. HTTPS CONNECT method).

.. method:: virtual void logRequest(qtng::HttpStatus status, int bodySize)

    Empty implementation for request logging. Requires subclass implementation.

.. method:: virtual void logError(qtng::HttpStatus status, const std::string &shortMessage, const std::string &longMessage)

    Empty implementation for error logging. Requires subclass implementation.

.. method:: virtual void logProxy(const std::string &remoteHostName, std::uint16_t remotePort, const HostAddress &forwardAddress,bool success)

    Provides proxy-specific logging via logProxy(). Disables regular request logging by default to avoid duplication.

.. method:: virtual void doMethod()

    HTTP request dispatcher. Checks if method is CONNECT for tunnel handling, routes other methods (GET/POST/etc.) through standard proxy flow.

.. method:: virtual void doCONNECT()

    Handles CONNECT tunnel requests by establishing bidirectional client-target server channels.

.. method:: virtual void doProxy()

    Handles standard HTTP proxy requests by forwarding client requests to target servers and returning responses.

.. method:: virtual std::shared_ptr<SocketLike> makeConnection(const std::string &remoteHostName, std::uint16_t remotePort,HostAddress *forwardAddress)

    It is responsible for creating and initializing a Socket connection to the target server, given the passed remoteHostName and remotePort. This connection will be used for subsequent HTTP request forwarding or HTTPS tunnel proxy (such as CONNECT method).

4.2 HttpJunction
^^^^^^^^^^^^^^^^

``HttpJunction`` is a routing table for HTTP servers. Instead of subclassing
``BaseHttpRequestHandler`` and dispatching on the path by hand, register one
handler per method and path and return a response value:

.. code-block:: c++

    HttpJunction junction;
    junction.get("/notes", [](const HttpRequest &request) {
        return HttpResponse::json(R"({"notes":[]})");
    });
    junction.post("/notes", [](const HttpRequest &request) {
        return HttpResponse::json(request.readBodyAsString(), HttpStatus::Created);
    });

    TcpServer<JunctionRequestHandler> server(HostAddress::LocalHost, 8000);
    server.setUserData(&junction);
    server.serveForever();

``JunctionRequestHandler`` does not own a transport. Use it with ``TcpServer``,
``KcpServer``, ``UtpServer`` or ``SslServer``; it looks the junction up through
``server->userData()``. ``dispatch()`` needs no socket — it only reads the route
table and runs the handlers — so a junction can be unit tested directly.

Matching rules:

* Method and path are matched exactly. There is no path-parameter syntax.
* ``HEAD`` falls back to the ``GET`` handler when ``HEAD`` is not registered.
  The body is not written, but ``Content-Length`` is kept; when the length cannot
  be known up front (a stream of unknown size) the header is omitted rather than
  advertising chunked with no chunks to follow.
* Every response is framed by rule, not by convention. ``1xx`` and ``204`` must
  not carry ``Content-Length`` (RFC 7230 §3.3.2) and a ``304`` has no body, so
  those are sent with neither a length nor chunked framing; a compliant client
  frames them from the status line alone. ``205 Reset Content`` does announce
  ``Content-Length: 0``, as RFC 7231 §6.3.6 requires.
* Requesting ``/notes/`` when only ``/notes`` is registered for that method (and
  the reverse) answers ``301 Moved Permanently`` with the query string
  preserved. The flip is method-scoped on purpose: a method that has no handler
  on either form gets ``405``/``404`` instead of a redirect to the same answer.
* A literal route on a junction wins over a mounted group that would match the
  same path.
* A path that exists for other methods answers ``405 Method Not Allowed`` with
  an aggregated ``Allow`` header; anything else is ``404 Not Found``.
* A ``QUERY`` request without ``Content-Type`` answers ``400 Bad Request``
  (RFC 10008).

.. code-block:: c++

    using Handler = std::function<HttpResponse(const HttpRequest &)>;
    using Middleware = std::function<HttpResponse(const HttpRequest &, const Handler &)>;
    using ExceptionHandler = std::function<HttpResponse(const HttpRequest &, const std::exception_ptr &)>;

.. method:: void get(const std::string &path, Handler handler)
.. method:: void head(const std::string &path, Handler handler)
.. method:: void post(const std::string &path, Handler handler)
.. method:: void put(const std::string &path, Handler handler)
.. method:: void patch(const std::string &path, Handler handler)
.. method:: void delete_(const std::string &path, Handler handler)
.. method:: void options(const std::string &path, Handler handler)
.. method:: void query(const std::string &path, Handler handler)
.. method:: void all(const std::string &path, Handler handler)
.. method:: void handle(const std::string &method, const std::string &path, Handler handler)

    Register a handler. The path must start with ``/``. ``all()`` registers the
    same handler for every method. A duplicate registration replaces the
    previous handler and logs a warning.

.. method:: void use(Middleware middleware)

    Add a middleware. Middlewares compose from the outside in: the first
    ``use()`` on a junction runs first, and a parent junction's middleware runs
    before a mounted junction's. A middleware short-circuits by returning a
    response without calling ``next``.

.. method:: void group(const std::string &prefix, HttpJunction *sub)

    Mount another junction under ``prefix``. The sub-junction is not owned and
    must outlive the dispatches. ``/api/``, ``/api`` and ``api`` are the same
    prefix. The same junction can be mounted under several prefixes; route
    handlers see paths relative to their mount point, while the not-found and
    method-not-allowed handlers see the full request path. Mounting a junction
    into itself is rejected, and a mount cycle deeper than 32 levels answers
    ``500``.

.. method:: void setNotFoundHandler(Handler handler)
.. method:: void setMethodNotAllowedHandler(Handler handler)
.. method:: void setExceptionHandler(ExceptionHandler handler)

    Override the default responses. Both custom handlers are looked up along the
    mount chain from the deepest junction outwards, so an API group can own its
    own 404/405 body. An exception thrown by a handler or a middleware is passed
    to the deepest junction that installed an exception handler; when none is
    installed, ``dispatch()`` answers ``500``.

.. method:: HttpResponse dispatch(const HttpRequest &request)

    Resolve and run the request.

.. method:: std::vector<std::string> allowedMethods(const std::string &path) const
.. method:: std::vector<std::string> routes() const

    Introspection. ``routes()`` lists ``"METHOD /full/path"`` entries, including
    mounted junctions.

.. method:: virtual HttpJunction *junction() const
.. method:: virtual bool writeResponse(const HttpResponse &response)

    ``JunctionRequestHandler`` hooks. ``junction()`` defaults to
    ``userData<HttpJunction>()``. The default ``writeResponse()`` hands the
    response to ``BaseHttpRequestHandler::writeServerResponse()``, so a body
    file is streamed with ``sendfile()`` and a stream of unknown size is sent
    chunked (closed-delimited for an ``HTTP/1.0`` peer) together with
    ``Connection: close``.

The request body is streamed. ``JunctionRequestHandler`` hands the socket body
to the handler as a ``FileLike``, so ``request.body()`` can be read
incrementally while ``request.readBodyAsString()`` buffers it. A body the
handler did not read is drained before the next keep-alive request.

``HttpResponse::file()`` and ``setBody(std::shared_ptr<FileLike>)`` keep static
files on the streaming path: the handler never loads the file into memory.

Middlewares and mounts compose, so an API group can carry its own authentication:

.. code-block:: c++

    HttpJunction api;
    api.use([](const HttpRequest &request, const HttpJunction::Handler &next) {
        if (request.header("Authorization") != "Bearer secret") {
            return HttpResponse::status(HttpStatus::Unauthorized);
        }
        return next(request);
    });
    api.get("/notes", [](const HttpRequest &) { return HttpResponse::json("[]"); });

    HttpJunction main;
    main.group("/api", &api);

A body can also be generated on the fly. A stream whose ``size()`` is negative
is sent with chunked transfer encoding:

.. code-block:: c++

    class Generator : public FileLike
    {
    public:
        std::int32_t read(char *data, std::int32_t size) override
        {
            const std::int32_t n = remaining < size ? remaining : size;
            memset(data, 'x', static_cast<size_t>(n));
            remaining -= n;
            return n;
        }
        std::int32_t write(const char *, std::int32_t) override { return -1; }
        void close() override { }
        std::int64_t size() override { return -1; }
        std::int32_t remaining = 1024;
    };

    junction.get("/stream", [](const HttpRequest &) {
        HttpResponse response;
        response.setStatusCode(200);
        response.setContentType("text/plain");
        response.setBody(std::make_shared<Generator>());
        return response;
    });

4.3 Application Server
^^^^^^^^^^^^^^^^^^^^^^
SimpleHttpServer : public TcpServer<SimpleHttpRequestHandler>
++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
There is no specific implementation yet

SimpleHttpsServer : public SslServer<SimpleHttpRequestHandler>
++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
There is no specific implementation yet

5. Cryptography
---------------

5.1 Password Hash Table
^^^^^^^^^^^^^^^^^^^^^^^
MessageDigest
++++++++++++++
Provides message digest (hash) functionality, supporting multiple hash algorithms, allowing data to be processed in chunks. The ``Algorithm`` enumeration is:

* ``Md5`` — MD5, kept for checksums and legacy protocols (not collision-resistant)
* ``Sha1`` — SHA-1, retained only for WebSocket, BitTorrent, and Kademlia protocol compatibility
* ``Sha224``, ``Sha256``, ``Sha384``, ``Sha512`` — SHA-2
* ``Sha3_224``, ``Sha3_256``, ``Sha3_384``, ``Sha3_512`` — SHA-3
* ``Ripemd160`` — RIPEMD-160, for Bitcoin HASH160 (``RIPEMD160(SHA256(data))``)
* ``Sha512_224``, ``Sha512_256`` — truncated SHA-512
* ``Blake2s_256``, ``Blake2b_512`` — BLAKE2
* ``Sm3`` — SM3

MD4 and Whirlpool are not provided. SHA-3, SHA-512/224, SHA-512/256, BLAKE2, SM3, and RIPEMD-160 depend on the linked OpenSSL/LibreSSL build; if an algorithm is unavailable, construction fails and ``result()`` returns an empty string. Without OpenSSL/LibreSSL (``QTNG_NO_CRYPTO``), a software fallback implements MD5, SHA-1, SHA-224, and SHA-256.

.. method:: MessageDigest(Algoritim algo)

    Initializes the context with the specified hash algorithm.

.. method:: addData(const char *data, size_t len)
.. method:: addData(const std::string &data)

    Adds raw byte data to the hash calculation. Calls EVP_DigestUpdate to update the context. Marks error on failure.
    The ``std::string`` overload forwards to the pointer/size form.

.. method:: std::string result()

    Finalizes the hash calculation and returns the final digest. If called for the first time, calls EVP_DigestFinal_ex to finalize the calculation and caches the result. Subsequent calls return the cached result directly. Returns empty std::string on failure.

.. method:: void update(const char *data, size_t len)
.. method:: void update(const std::string &data)

    Same as addData, provides compatibility with common hash interfaces.
    The ``std::string`` overload forwards to the pointer/size form.

.. method:: std::string hexDigest()

    Same as result(), returns the raw digest.

.. method:: std::string digest()

    Returns the digest in hexadecimal string form.

.. method:: static std::string hash(const char *data, size_t dataSize, Algorithm algo)
.. method:: static std::string hash(const std::string &data, Algorithm algo)

    One-time calculation of the hash value (hexadecimal) of the data.
    The ``std::string`` overload forwards to the pointer/size form.

.. method:: static std::string digest(const char *data, size_t dataSize, Algorithm algo)
.. method:: static std::string digest(const std::string &data, Algorithm algo)

    One-time calculation of the hash value (raw bytes) of the data.
    The ``std::string`` overload forwards to the pointer/size form.

.. method:: std::string PBKDF2_HMAC(int keylen, const std::string &password, const std::string &salt, const MessageDigest::Algorithm hashAlgo = MessageDigest::Sha256, int i = 10000)

    Calls OpenSSL's PKCS5_PBKDF2_HMAC function to generate the key.

.. function:: std::string hmac(const MessageDigest::Algorithm hashAlgo, const char *key, size_t keySize, const char *data, size_t dataSize)
.. function:: std::string hmac(const MessageDigest::Algorithm hashAlgo, const std::string &key, const std::string &data)

    Computes an HMAC (RFC 2104) of ``data`` with the given ``key`` using the specified digest. Returns an empty string on failure (unsupported digest or empty key). Requires OpenSSL/LibreSSL; not available in the ``QTNG_NO_CRYPTO`` software fallback.
    The ``std::string`` overload forwards to the pointer/size form.

5.2 Symmetric Encryption and Decryption
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
Cipher
+++++++
Provides symmetric encryption/decryption functionality. Supports multiple algorithms (e.g. AES, DES, ChaCha20) and modes (e.g. CBC, CTR, ECB). Supports password derivation and padding control.

.. method:: Cipher(Algorithm alog, Mode mode, Operation operation)

    Initializes the encryption context. Obtains the corresponding OpenSSL EVP_CIPHER via getOpenSSL_CIPHER(). Creates EVP_CIPHER_CTX context. Enables padding by default. Marks hasError on failure.

.. method:: Cipher *copy(Operation operation)

    Creates a new Cipher with the same algorithm and mode, but the given operation. Deep-copies the key, IV and padding settings, so the copy is immediately usable for encryption/decryption. Returns ``nullptr`` if the source cipher is not valid (not initialized).

.. method:: bool isValid()

    Checks if the context is valid. Conditions: OpenSSL context exists, no errors occurred, and it has been initialized.

.. method:: bool isStream()

    Determines if the current encryption context uses stream cipher mode (e.g. CFB, OFB, CTR).

.. method:: bool isBlock()

    Determines if block cipher mode is used (e.g. ECB, CBC). Directly returns !isStream().

.. method:: bool setKey(const char *key, size_t keySize)
.. method:: bool setKey(const std::string &key)

    Sets the raw key. The ``std::string`` overload forwards to the pointer/size form.

.. method:: std::string key()

    Returns the current key.

.. method:: bool setInitialVector(const char *iv, size_t ivSize)
.. method:: bool setInitialVector(const std::string &iv)

    Sets the initialization vector (IV). Stores the IV and initializes the context.
    The ``std::string`` overload forwards to the pointer/size form.

.. method:: std::string initialVector()

    Returns the current IV.

.. method:: std::string iv()

    Same as initialVector method.

.. method:: bool setPassword(const std::string &password, const std::string &salt, const MessageDigest::Algorithm hashAlgo = MessageDigest::Sha256, int i = 100000)

    Derives key via password using PBKDF2-HMAC. Parameters: password, salt, hash algorithm, iteration count. Generates random salt (optional), calls PBKDF2_HMAC to derive key and IV.

.. method:: bool setOpensslPassword(const std::string &password, const std::string &salt, const MessageDigest::Algorithm hashAlgo = MessageDigest::Md5, int i = 1)

    Compatible with OpenSSL's key derivation (EVP_BytesToKey). Parameters: password, salt (must be 8 bytes), hash algorithm, iteration count. Uses the legacy method to generate keys, suitable for decrypting data produced by historic ``openssl enc`` (MD5 by default). OpenSSL 3's CLI default is SHA-256; pass ``MessageDigest::Sha256`` for that.

.. method:: std::string addData(const char *data, size_t len)
.. method:: std::string addData(const std::string &data)

    Processes data in chunks and returns encrypted/decrypted result.
    The ``std::string`` overload forwards to the pointer/size form.

.. method:: std::string update(const char *data, size_t len)
.. method:: std::string update(const std::string &data)

    Processes data in chunks and returns encrypted/decrypted result.
    The ``std::string`` overload forwards to the pointer/size form.

.. method:: std::string finalData()

    Finalizes encryption/decryption and returns remaining data.

.. method:: std::string final()

    Finalizes encryption/decryption and returns remaining data.

.. method:: std::string saltHeader()

    Generates OpenSSL-style salt header ("Salted__" + 8-byte salt). Saves salt during encryption for decryption use.

.. method:: static std::pair<std::string, std::string> parseSalt(const char *header, size_t headerSize)
.. method:: static std::pair<std::string, std::string> parseSalt(const std::string &header)

    Parses salt value from OpenSSL ``Salted__`` header. Returns ``(salt, remaining data)``.
    The ``std::string`` overload forwards to the pointer/size form.

.. method:: bool setPadding(bool padding)

    Enables or disables PKCS#7 padding: Controls the automatic addition of padding bytes at the end of data for block cipher algorithms (e.g. AES-CBC, DES-ECB). Only effective for block ciphers: automatically ignores padding settings in stream cipher modes (e.g. CTR, CFB).

.. method:: bool padding()

    Gets enable/disable status of PKCS#7 padding.

.. method:: int keySize()

    Gets key length.

.. method:: int ivSize()

    Gets IV length.

.. method:: int blockSize()

    Gets block length.

5.3 Public Key Algorithms
^^^^^^^^^^^^^^^^^^^^^^^^^

``PublicKey`` and ``PrivateKey`` expose two layers of encryption-related API.

**``encrypt()`` / ``decrypt()`` — algorithm-agnostic convenience**

These implement the usual *confidentiality* direction: encrypt with the public key, decrypt with the private key. They call OpenSSL ``EVP_PKEY_encrypt`` / ``EVP_PKEY_decrypt`` on the object's ``EVP_PKEY_CTX``. For RSA keys they are fixed-padding shortcuts: always ``PKCS1_PADDING`` (PKCS#1 v1.5 encryption block, type 2), equivalent to ``rsaPublicEncrypt(data, PKCS1_PADDING)`` and ``rsaPrivateDecrypt(data, PKCS1_PADDING)`` respectively. For other key types that support asymmetric encryption, padding and parameters follow OpenSSL defaults.

Prefer ``encrypt()`` / ``decrypt()`` when you only need standard public-key encryption and do not need to choose padding.

**``rsaPublicEncrypt`` / ``rsaPrivateDecrypt`` / ``rsaPrivateEncrypt`` / ``rsaPublicDecrypt`` — RSA-specific, full semantics**

RSA supports four distinct raw operations (the legacy ``RSA_public_encrypt``, ``RSA_private_decrypt``, ``RSA_private_encrypt``, and ``RSA_public_decrypt`` family). Besides the normal confidentiality path, RSA also has a *reverse* path—private-key "encrypt" and public-key "decrypt/recover"—used for legacy protocols, raw PKCS#1 v1.5 blocks without a digest (distinct from high-level ``sign()`` / ``verify()``), or recovering data produced by private-key operations. PKCS#1 uses different padding for encryption (type 2) and signing (type 1); some protocols also require OAEP or unpadded blocks.

The ``rsa*`` methods expose that full surface:

- ``rsaPublicEncrypt`` / ``rsaPrivateDecrypt``: confidentiality path. Same as ``encrypt()`` / ``decrypt()`` when padding is ``PKCS1_PADDING``, but padding is selectable (including ``PKCS1_OAEP_PADDING`` and ``NO_PADDING``).
- ``rsaPrivateEncrypt`` / ``rsaPublicDecrypt``: reverse path via ``EVP_PKEY_sign`` / ``EVP_PKEY_verify_recover`` (no digest). Pair with each other; not interchangeable with ``encrypt()`` / ``decrypt()``.

These methods are RSA-only; calling them on DSA/EC keys fails.

At a glance:

- ``encrypt()`` → public key, confidentiality, fixed ``PKCS1_PADDING`` on RSA
- ``decrypt()`` → private key, confidentiality, fixed ``PKCS1_PADDING`` on RSA
- ``rsaPublicEncrypt`` / ``rsaPrivateDecrypt`` → same direction as above, configurable padding
- ``rsaPrivateEncrypt`` / ``rsaPublicDecrypt`` → reverse direction; legacy signing/recovery, not confidentiality encryption

5.3.1 PublicKey
++++++++++++++++
Core class in the encryption system, used for managing public key operations.

.. method:: PublicKey()

    Creates an empty public key object. Initializes OpenSSL's EVP_PKEY structure internally.

.. method:: PublicKey(const PublicKey &other)

    Deep copies the underlying OpenSSL key object (via EVP_PKEY_dup). Prevents multiple objects sharing the same key memory, ensuring thread safety.

.. method:: static PublicKey load(const std::string &data, Ssl::EncodingFormat format = Ssl::Pem)

    Creates BIO memory object to read key data. Calls PEM_read_bio_PUBKEY to parse PEM format. Generates EVP_PKEY structure and stores it in PublicKeyPrivate.

.. method:: std::string save(Ssl::EncodingFormat format = Ssl::Pem)

    Writes the key to BIO object via PEM_write_bio_PUBKEY.

.. method:: std::string encrypt(const char *data, size_t dataSize) const
.. method:: std::string encrypt(const std::string &data) const

    Public-key encrypt via the object's ``EVP_PKEY_CTX`` (``EVP_PKEY_encrypt``). For RSA this always uses ``PKCS1_PADDING`` (PKCS#1 v1.5 type 2), matching default ``rsaPublicEncrypt``.
    The ``std::string`` overload forwards to the pointer/size form.

.. method:: std::string rsaPublicEncrypt(const char *data, size_t dataSize, RsaPadding padding = PKCS1_PADDING) const
.. method:: std::string rsaPublicEncrypt(const std::string &data, RsaPadding padding = PKCS1_PADDING) const

    Encrypt with an RSA public key (``EVP_PKEY_encrypt``), reusing the object's ``EVP_PKEY_CTX``. ``PKCS1_PADDING`` has the best compatibility (default); ``PKCS1_OAEP_PADDING`` is preferred for new protocols; ``NO_PADDING`` requires manual padding.
    The ``std::string`` overload forwards to the pointer/size form.

.. method:: std::string rsaPublicDecrypt(const char *data, size_t dataSize, RsaPadding padding = PKCS1_PADDING) const
.. method:: std::string rsaPublicDecrypt(const std::string &data, RsaPadding padding = PKCS1_PADDING) const

    Raw public-key decrypt/recover (``EVP_PKEY_verify_recover``), reusing the object's ``EVP_PKEY_CTX``. Equivalent to legacy ``RSA_public_decrypt`` and matching ``rsaPrivateEncrypt`` on the private side. ``PKCS1_PADDING`` is PKCS#1 v1.5 **type 1** (signature block ``00 01 FF..00``), not encryption type 2; ``signature_md`` is not set, so DigestInfo is neither wrapped nor stripped. Supports ``PKCS1_PADDING`` (default) and ``NO_PADDING``.
    The ``std::string`` overload forwards to the pointer/size form.

.. method:: bool verify(const char *data, size_t dataSize, const char *hash, size_t hashSize, MessageDigest::Algorithm hashAlgo)
.. method:: bool verify(const std::string &data, const std::string &hash, MessageDigest::Algorithm hashAlgo)

    Processes data with specified hash algorithm (e.g. SHA256). Compares signature hash value with computed value. Returns true if verification passes.
    The ``std::string`` overload forwards to the pointer/size form.

.. method:: Algorithm algorithm()

    Enum type identifying key type (RSA/DSA/EC).

.. method:: int bits()

    Returns key length. 2048-bit RSA key returns 2048.

.. method:: PublicKey &operator=(const PublicKey &other)

    Overloaded = operator. Functionally equivalent to copy constructor.

.. method:: bool operator==(const PublicKey &other)

    Overloaded == operator.

.. method:: bool operator==(const PrivateKey &)

    Overloaded == operator.

.. method:: bool operator!=(const PublicKey &other)

    Overloaded != operator.

.. method:: bool operator!=(const PrivateKey &)

    Overloaded != operator.

.. method:: std::string digest(MessageDigest::Algorithm algorithm = MessageDigest::Sha256)

    Generates unique fingerprint (e.g. SHA256 hash) for key verification.

.. method:: bool isNull()

    Checks if key is empty.

.. method:: bool isValid()

    Checks key validity.

5.3.2 PrivateKey
+++++++++++++++++
Encapsulates private key operations including key generation, signing, decryption, and private key-specific encryption operations.

.. method:: PrivateKey()

    Default constructor.

.. method:: PrivateKey(const PrivateKey &other)

    Copy constructor.

.. method:: PrivateKey(PrivateKey &&other)

    Move constructor.

.. method:: PrivateKey &operator=(const PublicKey &other)

    Copy assignment operator.

.. method:: PrivateKey &operator=(const PrivateKey &other)

    Copy assignment operator.

.. method:: bool operator==(const PrivateKey &other)

    Overloaded == operator.

.. method:: bool operator==(const PublicKey &)

    Overloaded == operator.

.. method:: bool operator!=(const PrivateKey &other)

    Overloaded != operator.

.. method:: bool operator!=(const PublicKey &)

    Overloaded != operator.

.. method:: PublicKey publicKey()

    Extracts the public key corresponding to current private key.

.. method:: std::string sign(const char *data, size_t dataSize, MessageDigest::Algorithm hashAlgo)
.. method:: std::string sign(const std::string &data, MessageDigest::Algorithm hashAlgo)

    Signs data using private key. The ``std::string`` overload forwards to the pointer/size form.

.. method:: std::string decrypt(const char *data, size_t dataSize) const
.. method:: std::string decrypt(const std::string &data) const

    Decrypts with the private key (``EVP_PKEY_decrypt``). For RSA this always uses ``PKCS1_PADDING``, matching ``encrypt()``.
    The ``std::string`` overload forwards to the pointer/size form.

.. method:: std::string rsaPrivateEncrypt(const char *data, size_t dataSize, RsaPadding padding = PKCS1_PADDING) const
.. method:: std::string rsaPrivateEncrypt(const std::string &data, RsaPadding padding = PKCS1_PADDING) const

    Raw private-key encrypt (``EVP_PKEY_sign`` without digest), reusing the object's ``EVP_PKEY_CTX``. Equivalent to legacy ``RSA_private_encrypt`` and matching ``rsaPublicDecrypt`` on the public side. Supports ``PKCS1_PADDING`` (default) and ``NO_PADDING``.
    The ``std::string`` overload forwards to the pointer/size form.

.. method:: std::string rsaPrivateDecrypt(const char *data, size_t dataSize, RsaPadding padding = PKCS1_PADDING) const
.. method:: std::string rsaPrivateDecrypt(const std::string &data, RsaPadding padding = PKCS1_PADDING) const

    Decrypt with an RSA private key (``EVP_PKEY_decrypt``), reusing the object's ``EVP_PKEY_CTX``. Supports ``PKCS1_PADDING`` (default), ``PKCS1_OAEP_PADDING``, and ``NO_PADDING``.
    The ``std::string`` overload forwards to the pointer/size form.

.. method:: static PrivateKey generate(Algorithm algo, int bits)

    Generates a private key of the given algorithm and bit length via ``EVP_PKEY_keygen`` (RSA/DSA).

.. method:: static PrivateKey load(const std::string &data, Ssl::EncodingFormat format = Ssl::Pem, const std::string &password = std::string())

    Loads private key from PEM/DER format with password decryption support.

.. method:: std::string save(Ssl::EncodingFormat format = Ssl::Pem, const std::string &password = std::string())

    Core functionality serializes private key. Supports password encryption (requires valid encryption algorithm). Relies on PrivateKeyWriter to handle OpenSSL low-level details. Needs DER format and default encryption logic improvement.

.. method:: std::string savePublic(Ssl::EncodingFormat format = Ssl::Pem)

    Directly reuses public key saving logic. Ensures output contains only public key information. No password handling required, always saves in plaintext.

5.3.3 PasswordCallback
+++++++++++++++++++++++
Encryption/decryption progress tracking.

.. method:: virtual std::string get(bool writing) = 0;

    Gets encryption/decryption progress. Must be implemented by subclass.

5.3.4 PrivateKeyWriter
+++++++++++++++++++++++
Serializes asymmetric encryption keys (e.g. RSA, DSA keys) to specific formats (PEM/DER). Supports encrypting private keys and saving to files or memory. Core responsibility: Provides flexible configuration options (encryption algorithm, password, public-only saving) and calls OpenSSL functions for serialization.

.. method:: PrivateKeyWriter(const PrivateKey &key)

    Copy constructor via private key.

.. method:: PrivateKeyWriter(const PublicKey &key)

    Copy constructor via public key.

.. method:: PrivateKeyWriter &setCipher(Cipher::Algorithm algo, Cipher::Mode mode)

    Specifies encryption algorithm for private key (e.g. AES-256-CBC). If not called, defaults to no encryption (Cipher::Null).

.. method:: PrivateKeyWriter &setPassword(const std::string &password)

    Provides password for private key encryption via direct input.

.. method:: PrivateKeyWriter &setPassword(std::shared_ptr<PasswordCallback> callback)

    Provides password for private key encryption via dynamic callback.

.. method:: PrivateKeyWriter &setPublicOnly(bool publicOnly)

    Forces saving public key only, even when private key is passed. Extracts public key from private key and saves.

.. method:: std::string asPem()

    Serializes key to PEM format. Supports encrypted private keys.

.. method:: std::string asDer()

    Not fully implemented, returns empty data. Serializes key to DER format. Supports PKCS#8 encryption.

.. method:: bool save(const std::string &filePath)

    Saves key to file. Uses PEM format by default.

5.3.5 PrivateKeyReader
+++++++++++++++++++++++
Responsible for loading private/public keys from files or memory data. Supports handling encrypted private key files (via password or callback).

.. method:: PrivateKeyReader()

    Initialization. Generates PrivateKey object.

.. method:: PrivateKeyReader &setPassword(const std::string &password)

    Sets direct password for decrypting encrypted private keys.

.. method:: PrivateKeyReader &setPassword(std::shared_ptr<PasswordCallback> callback)

    Sets password callback object for dynamic password retrieval (e.g. GUI input).

.. method:: PrivateKeyReader &setFormat(Ssl::EncodingFormat format)

    Specifies the input data encoding format. ``readPublic()`` accepts both ``Ssl::Pem`` and ``Ssl::Der``; private-key reads remain PEM-only.

.. method:: PrivateKey read(const char *data, size_t dataSize)
.. method:: PrivateKey read(const std::string &data)

    Reads private key from in-memory byte array (PEM).
    The ``std::string`` overload forwards to the pointer/size form.

.. method:: PublicKey readPublic(const char *data, size_t dataSize)
.. method:: PublicKey readPublic(const std::string &data)

    Reads public key from in-memory byte array (PEM or DER).
    The ``std::string`` overload forwards to the pointer/size form.

.. method:: PrivateKey read(const std::string &filePath)

    Reads private key from file.

.. method:: PublicKey readPublic(const std::string &filePath)

    Reads public key from file.

5.4 Certificates and Certificate Requests
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
5.4.1 Certificate
++++++++++++++++++
Encapsulates certificate operations. Provides interfaces like load/save certificate, retrieve certificate information, generate certificates.

.. method:: Certificate()

    Constructor. Performs initialization.

.. method:: Certificate(const Certificate &other)

    Copy constructor. Performs initialization.

.. method:: Certificate(Certificate &&other)

    Move constructor. Performs initialization.

.. method:: static Certificate load(const std::string &data, Ssl::EncodingFormat format = Ssl::Pem)

    Loads certificate from PEM or DER formatted byte stream.

.. method:: static Certificate generate(const PublicKey &publickey, const PrivateKey &caKey, MessageDigest::Algorithm signAlgo, long serialNumber, const qtng::utils::DateTime &effectiveDate, const qtng::utils::DateTime &expiryDate, const std::multimap<SubjectInfo, std::string> &subjectInfoes)

    Generates new X.509 certificate. Signs with CA private key.

.. method:: static Certificate selfSign(const PrivateKey &key, MessageDigest::Algorithm signAlgo, long serialNumber, const qtng::utils::DateTime &effectiveDate, const qtng::utils::DateTime &expiryDate, const std::multimap<Certificate::SubjectInfo, std::string> &subjectInfoes)

    Self-sign shortcut method. Calls generate method internally.

.. method:: std::string save(Ssl::EncodingFormat format = Ssl::Pem)

    Saves certificate in PEM or DER format.

.. method:: std::string digest(MessageDigest::Algorithm algorithm = MessageDigest::Sha256)

    Computes hash value (e.g. SHA-256) of certificate DER data.

.. method:: qtng::utils::DateTime effectiveDate() const

    Parses X509_get0_notBefore and X509_get0_notAfter in CertificatePrivate::init.

.. method:: qtng::utils::DateTime expiryDate() const

    Parses X509_get0_notBefore and X509_get0_notAfter in CertificatePrivate::init.

.. method:: std::stringList subjectInfo(SubjectInfo subject)

    Retrieves X509_NAME via X509_get_subject_name and X509_get_issuer_name. Parses into key-value pairs.

.. method:: std::stringList subjectInfo(const std::string &attribute)

    Retrieves X509_NAME via X509_get_subject_name and X509_get_issuer_name. Parses into key-value pairs.

.. method:: PublicKey publicKey()

    Gets public key.

.. method:: std::string serialNumber()

    Gets serial number.

.. method:: bool isBlacklisted()

    Checks if certificate is in predefined blacklist (e.g. malicious certificates from Comodo incident).

.. method:: bool isNull()

    Checks if certificate is empty.

.. method:: bool isValid()

    Checks certificate validity (non-empty and not blacklisted).

.. method:: std::string toString()

    Returns certificate as string representation.

.. method:: std::string version()

    Returns current certificate version.

.. method:: bool isSelfSigned()

    Calls X509_check_issued to check if certificate is self-signed.

5.4.2 CertificateRequest
+++++++++++++++++++++++++
Certificate request operations.

.. method:: certificate()

    Returns Certificate object associated with the certificate request.

5.5 TLS Cipher Suites
^^^^^^^^^^^^^^^^^^^^^^
5.5.1 SslCipher
++++++++++++++++
Encryption cipher suite used in SSL/TLS connections. Contains detailed information like encryption algorithm, protocol version, key exchange method.

.. method:: SslCipher()

    Default constructor.

.. method:: SslCipher(const std::string &name)

    Constructor via name.

.. method:: SslCipher(const std::string &name, Ssl::SslProtocol protocol)

    Constructor via name and protocol.

.. method:: SslCipher(const SslCipher &other)

    Copy constructor.

.. method:: std::string authenticationMethod()

    Returns key authentication method (e.g. RSA).

.. method:: std::string encryptionMethod()

    Returns specific encryption algorithm.

.. method:: bool isNull()

    Determines if object is valid (returns true if constructor found no match).

.. method:: std::string keyExchangeMethod()

    Returns key exchange method (e.g. ECDHE).

.. method:: std::string name()

    Directly returns name stored in private class.

.. method:: Ssl::SslProtocol protocol()

    Directly returns protocol enum value stored in private class.

.. method:: std::string protocolString()

    Directly returns protocol string stored in private class.

.. method:: int supportedBits()

    Returns supported encryption bits.

.. method:: int usedBits()

    Returns used encryption bits.

.. method:: inline bool operator!=(const SslCipher &other)

    Determines cipher equality via name and protocol comparison, not all attributes.

.. method:: SslCipher &operator=(SslCipher &&other)

    Move assignment operator.

.. method:: SslCipher &operator=(const SslCipher &other)

    Copy assignment operator.

.. method:: void swap(SslCipher &other)

    Swaps two cipher suites.

.. method:: bool operator==(const SslCipher &other)

    Determines cipher equality via name and protocol comparison, not all attributes.

5.5.2 SslConfiguration
++++++++++++++++++++++

``SslConfiguration`` holds the TLS context settings. Besides certificates, verification
mode, and ALPN, it exposes the protocol version, the key-exchange group list, and the
post-quantum policy so applications can inspect and change what gets negotiated.

.. method:: static std::vector<SslCipher> supportedCiphers()

    Return every cipher suite the linked backend offers. Built from a throwaway context,
    so the result does not depend on any live connection.

.. method:: Ssl::SslProtocol sslProtocol() const
.. method:: void setSslProtocol(Ssl::SslProtocol protocol)

    Read or set the protocol version policy. The default ``Ssl::UnknownProtocol`` keeps
    the historical behavior (backend defaults with TLS 1.0, and in secure mode TLS 1.1,
    disabled). Explicit values are translated to ``SSL_CTX_set_min_proto_version()`` and
    ``SSL_CTX_set_max_proto_version()``:

    +----------------------------+-------------------------------------------------------------+
    | Value                      | Effect                                                      |
    +============================+=============================================================+
    | ``UnknownProtocol``        | Backend default; no min/max override.                       |
    +----------------------------+-------------------------------------------------------------+
    | ``TlsV1_0`` .. ``TlsV1_3`` | Exact version: min = max = that version.                    |
    +----------------------------+-------------------------------------------------------------+
    | ``TlsV1_0OrLater`` etc.    | Minimum version only; the backend picks the upper bound.    |
    +----------------------------+-------------------------------------------------------------+
    | ``AnyProtocol``            | Clear both min/max bounds; SSLv2/SSLv3 stay disabled.       |
    +----------------------------+-------------------------------------------------------------+
    | ``SecureProtocols``        | Minimum TLS 1.2.                                            |
    +----------------------------+-------------------------------------------------------------+
    | ``SslV2`` / ``SslV3`` /    | Rejected: these versions are compiled out of every supported|
    | ``TlsV1SslV3``             | backend, so the context is not created and the handshake    |
    |                            | fails instead of silently upgrading.                        |
    +----------------------------+-------------------------------------------------------------+

    .. note::

        ``Ssl::TlsV1_1`` used to share its numeric value with ``TlsV1_0OrLater`` because a
        deprecated alias sat in the middle of the enum and shifted the implicit values.
        The alias now sits last, so ``TlsV1_1`` and everything after it moved up by one:
        recompile anything that stored the old integer values.

.. method:: std::vector<std::string> groups() const
.. method:: void setGroups(const std::vector<std::string> &groups)

    Read or set the key-exchange group preference, using the backend's group names
    (for example ``X25519MLKEM768``, ``X25519``, ``P-256``). Names the backend does not
    recognize are dropped with a debug log; a partially valid list therefore still works.
    A list where nothing survives is treated as a configuration error and the context is
    not created, because silently widening it to the backend default would allow groups
    the caller meant to exclude.
    When this list is non-empty it takes precedence over ``postQuantumPolicy()``.

.. method:: Ssl::PostQuantumPolicy postQuantumPolicy() const
.. method:: void setPostQuantumPolicy(Ssl::PostQuantumPolicy policy)

    Convenience policy for the common case, applied only when ``groups()`` is empty:

    +---------------------------+-------------------------------------------------------------+
    | Policy                    | Behavior                                                    |
    +===========================+=============================================================+
    | ``PreferPostQuantum``     | Default. If the backend knows ``X25519MLKEM768``, offer it  |
    |                           | first with classical groups as fallback; otherwise leave    |
    |                           | the backend default untouched.                              |
    +---------------------------+-------------------------------------------------------------+
    | ``RequirePostQuantum``    | Offer only ``X25519MLKEM768``. If the backend does not      |
    |                           | support it, or the peer has no PQ group, the handshake      |
    |                           | fails instead of falling back.                              |
    +---------------------------+-------------------------------------------------------------+
    | ``DisablePostQuantum``    | Offer only classical groups (``X25519``, ``P-256``, ...).   |
    +---------------------------+-------------------------------------------------------------+

    The default is ``PreferPostQuantum``: it protects against store-now-decrypt-later
    when the peer supports a hybrid group, and degrades to classical key exchange
    otherwise. Note that certificates and signatures are still classical; only the key
    exchange is post-quantum.

5.6 Noise Protocol
^^^^^^^^^^^^^^^^^^

Minimal Noise Protocol Framework support for ``XX`` / ``IK`` / ``XK`` / ``KK``, plus
``psk0``–``psk3`` modifiers. AEAD may be ``ChaCha20-Poly1305`` (default, protocol-name
component ``ChaChaPoly``) or ``AES-256-GCM`` (``AESGCM``; header ``qtng/noise.h``,
implemented via ``Aead``). Hash may be ``SHA256`` (default), ``SHA512``, ``BLAKE2s``,
or ``BLAKE2b`` via ``NoiseHash``. Protocol names are
``Noise_<pattern>[pskN]_25519_<cipher>_<hash>``.

Handshake patterns (X25519):

* ``XX`` (``Noise_XX_25519_*_*``) — three messages; neither side needs the peer
  static public key in advance; both authenticate with static keys.
* ``IK`` (``Noise_IK_25519_*_*``) — two messages; the initiator must already
  know the responder static public key.
* ``XK`` (``Noise_XK_25519_*_*``) — three messages; the initiator must already
  know the responder static public key; the initiator static is sent in message 3.
* ``KK`` (``Noise_KK_25519_*_*``) — two messages; both sides must already know
  each other's static public keys.

Hash is ``NoiseConfig::hash()`` (default ``Sha256``):

* ``Sha256`` (HASHLEN 32) and ``Sha512`` (HASHLEN 64) — protocol-name suffixes
  ``SHA256`` / ``SHA512``.
* ``Blake2s`` (HASHLEN 32) and ``Blake2b`` (HASHLEN 64) — suffixes ``BLAKE2s`` /
  ``BLAKE2b``. These depend on the linked OpenSSL/LibreSSL build; if the digest
  is missing, ``initialize()`` fails immediately and ``errorString()``
  reports that the hash is unavailable (do not continue with an empty handshake hash).
* Cipher keys remain 32 bytes (Truncate-32 when HASHLEN is 64). ``handshakeHash()``
  is HASHLEN bytes.

PSK is a ``NoisePskModifier`` (``None`` / ``Psk0``–``Psk3``), not a separate pattern:

* Protocol names become ``Noise_<pattern>pskN_25519_*_*`` (e.g. ``Noise_XXpsk0_...``,
  ``Noise_IKpsk2_...``).
* Full protocol names are ``noiseProtocolName()`` / ``parseNoiseProtocolName()`` /
  ``applyNoiseProtocolName()``: ``Noise_XXpsk0_25519_ChaChaPoly_SHA256``.
  ``parseNoiseProtocolName()`` matches ``noiseProtocolName()`` for combinations
  ``initialize()`` allows (invalid PSK slots rejected); ``applyNoiseProtocolName()`` writes the
  result into ``NoiseConfig`` (pattern, PSK modifier, cipher, hash).
* ``psk0`` is ``MixKeyAndHash`` at the start of handshake message 1; ``pskN`` (N>0) is at
  the end of message N, before payload AEAD.
* Two-message patterns (``IK`` / ``KK``) allow ``psk0``–``psk2``; three-message patterns
  (``XX`` / ``XK``) allow ``psk0``–``psk3``.
* The PSK must be exactly 32 bytes; a non-empty PSK requires a modifier, and a modifier
  requires a PSK.
* When a PSK is used, ``e`` tokens also ``MixKey(e.public_key)`` after ``MixHash`` (Noise spec).

* ``NoiseKey`` — X25519 keypair generation, private-key import, and DH.
* ``NoiseConfig`` — handshake options for ``initialize()``. ``NoiseConfig()`` /
  ``NoiseConfig("")`` generates a local static key (N patterns are not supported).
  ``NoiseConfig(NoiseKey)`` copies the keypair as-is, including empty/invalid.
  Defaults: ``XX`` / Initiator / ChaCha20-Poly1305 / ``Sha256`` / no PSK.
  Set ``remoteStaticPublic``, ``psk`` + ``pskModifier``, ``prologue``, ``cipher``,
  and ``hash`` as needed.
* ``NoiseCipherState`` — AEAD via ``Aead`` (``ChaCha20Poly1305`` or ``Aes256Gcm``) with a
  Noise-style 12-byte nonce (4 zero bytes + 8-byte counter: little-endian for ChaChaPoly,
  big-endian for AESGCM). After ``split()``, send and recv each keep a separate counter.
  ``encryptWithAd`` always takes the counter and increments on success (no explicit-nonce
  encrypt overload); ``outNonce`` returns the value for on-wire headers (``NoiseDatagram`` /
  WireGuard-style UDP: sender monotonic, counter in packet). Sequential two-arg
  ``decryptWithAd`` uses and increments the counter (handshake / ``NoiseSocket``). The
  overload ``decryptWithAd(ad, ciphertext, nonce)`` opens with a caller-supplied packet
  nonce and does **not** advance that counter (UDP receive / reordering); replay filtering
  is not done here. Transport nonces are ``0 .. MaxNonce``
  (``2^64-2``); ``EncryptWithAd`` / ``DecryptWithAd`` fail once ``n`` exceeds
  ``MaxNonce``. ``setNonce(n)`` accepts only ``n <= MaxNonce``; larger values are
  ignored with a warning. ``2^64-1`` is reserved for ``rekey()``
  (``ENCRYPT(k, 2^64-1, zerolen, zeros)``) and is never used as a transport nonce.
  ``rekey()`` replaces the key and resets the nonce to ``0`` (Noise spec ``Rekey``).
* ``NoiseHandshakeState`` — XX / IK / XK / KK handshake state machine;
  ``initialize(const NoiseConfig &)`` applies MixHash to ``prologue`` (including empty),
  accepts only 32-byte-key ``ChaCha20Poly1305`` / ``Aes256Gcm`` (AES-128-GCM is rejected),
  and fails immediately if ``Blake2s`` / ``Blake2b`` are selected but OpenSSL/LibreSSL
  does not provide them;
  call ``split()`` after completion to obtain
  transport send/recv cipher states; ``handshakeHash()`` is available for channel
  binding. IK/XK initiators and both KK roles must supply the remote static public key;
  if an expected remote static was provided and the decrypted key differs, the handshake fails.
* ``NoiseDatagram`` — the same handshake and transport as a codec: the caller
  owns the socket (UDP or otherwise) and passes packet bytes in and out.
  ``writeHandshake`` / ``readHandshake`` consume and produce Noise handshake
  messages; after completion, ``encrypt`` / ``decrypt`` use
  ``[8-byte big-endian nonce][ciphertext||tag]``. The receiver uses the packet
  nonce for AEAD (packets may arrive reordered), then a WireGuard / RFC 6479
  8192-bit sliding window rejects replays and nonces that have slid out of the
  window. Unauthenticated packets do not update the window. Send and receive
  stop at WireGuard's ``REJECT_AFTER_MESSAGES`` (``2^64 - 8129``).
  This class does not call ``Socket``, ``DatagramLink``, or any other I/O type.
  The session is not copyable: a copy would duplicate nonce counters and reuse the
  keystream. It is movable so a completed handshake can be handed to another object.
  A runnable example lives under ``examples/noise-udp/`` (two worker coroutines
  spawned by a ``CoroutineGroup`` each own a UDP ``Socket``; a
  ``performNoiseHandshake()`` helper drives the message exchange).
* ``NoiseSocket`` — analogous to ``SslSocket``: Noise over a reliable stream
  (TCP, ...). Handshake uses ``NoiseHandshakeState``; transport uses sequential
  ``NoiseCipherState`` (implicit incrementing nonce, no on-wire nonce or replay
  window). Each Noise message is length-prefixed on the backend (2-byte
  big-endian length + ``ciphertext||tag`` for transport, raw handshake bytes
  for handshake). ``send`` / ``sendall`` / ``recv`` / ``recvall`` are the
  byte-stream API. It is not a ``SocketLike``; wrap with ``asSocketLike()`` when
  one is required.

.. code-block:: c++

    NoiseKey alice = NoiseKey::generate();
    NoiseKey bob = NoiseKey::generate();
    auto client = make_shared<NoiseSocket>(asSocketLike(tcpClient));
    auto server = make_shared<NoiseSocket>(asSocketLike(tcpServer));
    NoiseConfig clientCfg(alice.privateKey());  // XX initiator, SHA-256, ChaChaPoly
    NoiseConfig serverCfg(bob.privateKey());
    serverCfg.role = NoiseRole::Responder;
    client->initialize(clientCfg);
    server->initialize(serverCfg);
    // call handshake() on both sides, then sendall / recv
    // wrap with asSocketLike(client) when a SocketLike is required

    NoiseDatagram udpClient;
    NoiseDatagram udpServer;
    udpClient.initialize(clientCfg);
    udpServer.initialize(serverCfg);
    udpClient.writeHandshake("hello", &packet);
    udpSocket.sendto(packet, peerAddr, peerPort);  // caller owns I/O
    packet = udpSocket.recvfrom(65535, &from, &fromPort);
    udpServer.readHandshake(packet, &payload);
    // after handshake: sendto(udpClient.encrypt(plain), ...)

5.7 AEAD and HKDF helpers
^^^^^^^^^^^^^^^^^^^^^^^^^

Header ``qtng/aead.h`` provides reusable primitives used by QUIC (and available to
applications):

* ``Aead`` — AES-128-GCM, AES-256-GCM, and ChaCha20-Poly1305 seal/open with AAD;
  ciphertext layout is ``ciphertext || tag``. ``NoiseCipherState`` uses AES-256-GCM
  and ChaCha20-Poly1305 (Noise requires a 32-byte key, so AES-128-GCM is not used).
* ``hkdfExtract`` / ``hkdfExpand`` / ``hkdf`` — RFC 5869 HKDF.
* ``hkdfExpandLabel`` — TLS 1.3 / QUIC ``HKDF-Expand-Label`` (``tls13 `` prefix).
* ``aesEcbEncryptBlock`` — single-block AES-ECB for QUIC header-protection masks.

6. Configuration and Building
------------------------------
6.1 Event loop (libev on Unix)
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

On Unix systems, qtng uses libev as its event loop backend. CMake selects the best available mechanism automatically:

1. **OS judgment**: On Linux, macOS, and other non-Windows Unix targets, the libev backend is enabled.

2. **Backend selection**: CMake checks for ``epoll_ctl`` or ``kqueue``.

   * Linux with epoll: ``EV_USE_EPOLL=1`` and ``EV_USE_EVENTFD=1``
   * BSD with kqueue: ``EV_USE_KQUEUE=1``
   * Otherwise: fall back to ``poll()``

   The macro ``QTNG_USE_EV`` indicates that libev is in use.

3. **Source integration**: libev sources live under ``src/ev/``; ``src/eventloop_ev.cpp`` implements the event loop on Unix.

4. **Windows**: Uses a separate Windows-specific event loop implementation. When the Qt binding is built against Qt 5.6 (the last XP-capable Qt) on Windows, the detected Qt version selects the XP API level automatically: it pins ``WINVER`` and ``_WIN32_WINNT`` to ``0x0501`` on the core and binding targets, so the headers hide Vista-and-later APIs and the XP fallbacks (``GetTickCount()``, ``CancelIo()``) are compiled in. This is a compile-time choice only; making the executable load on XP also needs the PE subsystem version (5.1 for 32-bit XP) from the toolchain.


6.2 SSL/TLS configuration
^^^^^^^^^^^^^^^^^^^^^^^^^

6.2.1 TLS library selection during build
++++++++++++++++++++++++++++++++++++++++

CMake chooses the TLS/crypto library as follows:

* If ``QTNG_DISABLE_CRYPTO=ON``, crypto is skipped and ``QTNG_NO_CRYPTO`` is defined.
* Else if the ``3rdparty/libressl`` git submodule is initialized and contains usable sources, bundled LibreSSL is built and linked automatically. On Linux, when linked statically, the ``qtnetworkng`` target propagates ``--exclude-libs`` for ``libcrypto.a`` / ``libssl.a`` to the final link so ``dlopen``-loaded plugins (for example Qt platform themes via ``libssh``) resolve system ``libcrypto`` instead of the embedded copy.
* Else ``find_package(OpenSSL 1.1.1 QUIET)`` is used; when found, system OpenSSL is linked (Noise needs the X25519 raw-key API from 1.1.1+).
* If neither LibreSSL nor OpenSSL is available, CMake emits a warning and continues with ``QTNG_NO_CRYPTO`` (TLS/SSL, Noise, AEAD, and QUIC are not built). ``MessageDigest`` still supports MD5/SHA-1/SHA-224/SHA-256 via a software fallback.

Optional protocol modules (default OFF; enable with ``-DQTNG_WITH_*=ON``):

* ``QTNG_WITH_HTTP2`` — HTTP/2 client + HPACK
* ``QTNG_WITH_QUIC`` — QUICv1 transport MVP (forced off without crypto)
* ``QTNG_WITH_HTTP3`` — HTTP/3 stub (forced off without QUIC)
* ``QTNG_WITH_BT`` — BitTorrent download stack (``TorrentSession``; bencode and DHT stay in the default build)
* ``QTNG_WITH_SSH`` — SSH protocol (``SshServer``/``SshClient``; forced off without crypto)

Install development packages on Debian/Ubuntu with ``libssl-dev`` when not using bundled LibreSSL.

OpenSSL and LibreSSL initialize themselves on first use and remain available for the process lifetime. Applications do not need to call qtng-specific initialization or cleanup functions.


6.3 Installing qtng
^^^^^^^^^^^^^^^^^^^^^

After building, install headers and the static library with CMake:

.. code-block:: bash

    cmake --install . --prefix /usr/local

Typical layout:

* ``${prefix}/include/qtng.h`` — umbrella header (``#include <qtng.h>``)
* ``${prefix}/include/qtng/`` — module headers (``coroutine.h``, ``socket.h``, ``private/``, ``utils/``, …)
* ``${prefix}/lib/libqtng.a`` — static library (``lib64/`` on some 64-bit Linux distributions; ``qtng.lib`` on MSVC)

Link your application with ``-lqtng`` (and ensure the install prefix is on the library path). Use ``#include <qtng.h>`` or ``#include <qtng/coroutine.h>`` (``#include <qtng/qtng.h>`` is equivalent to the umbrella). The same forms work when embedding via ``add_subdirectory()``.


6.2.2 Using Base Socket Classes Directly
+++++++++++++++++++++++++++++++++++++++++
If encryption is not required, use base Socket classes instead of SslSocket. Using Socket directly bypasses all SSL/TLS layers, transmitting data in plaintext.
A simple example:

.. code-block:: c++
    :caption: Example: Implementing a simple HTTP server using base TcpServer instead of SslServer

        #include "qtng.h"
        using namespace qtng;
        class HelloRequestHandler: public SimpleHttpRequestHandler
        {
        public:
            virtual void doGET() override
            {
                if (path == "/hello/") {
                    sendResponse(HttpStatus::OK);
                    sendHeader("Content-Type", "text/plain");
                    std::string body = "hello";
                    sendHeader("Content-Length", std::to_string(body.size()));
                    endHeader();
                    request->sendall(body);
                }
            }
        };
        class HelloHttpServer: public TcpServer<HelloRequestHandler>
        {
        public:
            HelloHttpServer(const HostAddress &serverAddress, std::uint16_t serverPort)
                : TcpServer(serverAddress, serverPort) {}
        };
        int main()
        {
            HelloHttpServer httpd(HostAddress::Any, 8443);
            httpd.serveForever();
            return 0;
        }

7. Other Auxiliary Classes
---------------------------

7.1 IO Operations
^^^^^^^^^^^^^^^^^^

This module provides cross-platform file and memory I/O abstractions with coroutine-friendly non-blocking operations and secure POSIX path management utilities, suitable for network applications requiring efficient and safe file handling.

Core Functions:

.. method:: bool sendfile(std::shared_ptr<FileLike> inputFile, std::shared_ptr<FileLike> outputFile, std::int64_t bytesToCopy = -1, int suitableBlockSize = 1024 * 8)

    Copies content between files with large file support. Parameters:

    * inputFile/outputFile: File objects for I/O
    * bytesToCopy: Bytes to copy (-1 for full content)
    * suitableBlockSize: Buffer size (default 8KB).

    Returns ``false`` if a read fails (e.g. a decompression error reported by a
    ``GzipFile``, or any negative read) or if the input ends before ``bytesToCopy``
    bytes have been copied; ``true`` otherwise.

7.1.1 FileLike
+++++++++++++++

Abstract base class defining common file operation interfaces with read/write/close/size capabilities. All streams are binary and none of the functions throw.

Every implementation honours the same contracts:

* ``read()`` returns the number of bytes read in ``[0, size]``; ``0`` means a clean EOF (no more data will ever arrive), a negative value means an error, and a short read is allowed -- callers must loop. A read must never return more than ``size``.
* ``write()`` writes the whole buffer: it returns ``size`` on success and a negative value on error. Positive short writes are not supported and are treated as errors by callers such as ``sendfile()``.

.. method:: virtual std::int32_t read(char *data, std::int32_t size)

    Read data to buffer (pure virtual).

.. method:: virtual std::int32_t write(const char *data, std::int32_t size)

    Write buffer data (pure virtual).

.. method:: virtual void close()

    Close file (pure virtual).

.. method:: virtual std::int64_t size()

    Get file size (pure virtual).

.. method:: virtual std::string readall(bool *ok);

    Read entire file, returns success via 'ok'.

.. method:: std::string read(std::int32_t size)

    Read specified data size.

.. method:: std::int32_t write(const std::string &data)

    Write std::string data.

.. method:: static std::shared_ptr<FileLike> open(const std::string &filepath, const std::string &mode = std::string())

    Open file as FileLike instance.

.. method:: static std::shared_ptr<FileLike> bytes(const char *data, size_t size)
.. method:: static std::shared_ptr<FileLike> bytes(const std::string &data)

    Create memory-based BytesIO. The ``std::string`` overload forwards to the
    pointer/size form.

.. method:: static std::shared_ptr<FileLike> bytes(std::string *data)

    Create BytesIO with existing data.


7.1.2 BytesIO
+++++++++++++++

In-memory byte stream simulating file operations.

.. method:: virtual std::int32_t read(char *data, std::int32_t size)

    Read from memory buffer.

.. method:: virtual std::int32_t write(const char *data, std::int32_t size)

    Write to memory buffer.

.. method:: virtual void close()

    No-op (no close needed for memory).

.. method:: virtual std::int64_t size()

    Get buffer size.

.. method:: virtual std::string readall(bool *ok)

    Return entire buffer content.

.. method:: std::string data()

    Access underlying std::string.

7.1.3 GzipFile
++++++++++++++

Gzip/deflate adapter that wraps a ``FileLike`` backend with transparent zlib compression/decompression.

.. method:: GzipFile(std::shared_ptr<FileLike> backend, IOMode mode, int level = -1)

    Wrap backend in a gzip stream. ``mode`` is one of ``Decompress``, ``Compress``, ``Inflate`` (raw deflate reading) or ``Deflate`` (raw deflate writing).

.. method:: void abort()

    Abort the current stream. Subsequent ``close()`` -- including the one issued by the destructor -- skips writing the gzip trailer, so an interrupted compression leaves an obviously truncated file on the backend instead of one that looks structurally complete but silently ends early. ``qGzipCompress()`` calls this automatically when its input fails midway.

.. method:: std::int64_t processedBytes() const

    Number of raw (compressed) bytes exchanged with the backend so far.

.. method:: bool qGzipCompress(std::shared_ptr<FileLike> input, std::shared_ptr<FileLike> output, int level = -1, int blockSize = 1024 * 8)

    Compress ``input`` into a gzip stream written to ``output``. Returns ``false`` if the input fails or ends early; on failure the bytes already written stay on ``output`` but without a gzip trailer, so they are detectable as truncated -- the caller is responsible for discarding or truncating the leftover.

    Note: the copied length is fixed by a ``size()`` snapshot taken before the copy starts. If the input keeps growing while the compression runs (for example an active log file), the appended data is silently not included; keep the input stable for the duration of the call.

7.1.4 ZstdFile
++++++++++++++

Zstandard adapter that wraps a ``FileLike`` backend with transparent zstd compression/decompression. Only built when CMake finds libzstd; without it ``qtng/zstd.h`` is not included by ``<qtng.h>`` and no zstd symbol exists in the library.

.. method:: ZstdFile(std::shared_ptr<FileLike> backend, IOMode mode, int level = -1)

    Wrap backend in a zstd stream. ``mode`` is ``Compress`` or ``Decompress``. ``level`` is the zstd compression level; ``-1`` selects the library default and values above ``ZSTD_maxCLevel()`` are clamped.

.. method:: void abort()

    Abort the current stream. Subsequent ``close()`` -- including the one issued by the destructor -- skips writing the frame epilogue, so an interrupted compression leaves an obviously truncated file on the backend instead of one that looks structurally complete but silently ends early. ``qZstdCompress()`` calls this automatically when its input fails midway.

.. method:: std::int64_t processedBytes() const

    Number of raw (compressed) bytes exchanged with the backend so far.

.. method:: bool qZstdCompress(std::shared_ptr<FileLike> input, std::shared_ptr<FileLike> output, int level = -1, int blockSize = 1024 * 8)

    Compress ``input`` into a zstd stream written to ``output``. Returns ``false`` if the input fails or ends early; on failure the bytes already written stay on ``output`` but without the frame epilogue, so they are detectable as truncated -- the caller is responsible for discarding or truncating the leftover.

    Note: the copied length is fixed by a ``size()`` snapshot taken before the copy starts. If the input keeps growing while the compression runs (for example an active log file), the appended data is silently not included; keep the input stable for the duration of the call.

.. method:: bool qZstdDecompress(std::shared_ptr<FileLike> input, std::shared_ptr<FileLike> output, int blockSize = 1024 * 8)

    Decompress ``input`` into ``output``. Concatenated frames are decoded in sequence; a truncated or corrupt stream makes the call return ``false``.

7.1.5 PosixPath
+++++++++++++++++

POSIX path class. Accepts only unix-style paths (``/`` separators). Feeding a
Windows path (``\``, a drive letter ``C:``, or a ``//`` / ``\\\\`` UNC prefix)
logs a warning and nulls the object; with ``QTNG_STRICT_POSIX_PATH`` it also
``assert``\ s. The static ``separator`` is always ``'/'``. ``cwd()`` returns
null on Windows; ``toAbsolute()`` normalizes absolute paths as pure strings and
returns empty for relative paths on non-POSIX platforms. Path syntax does not
use ``std::filesystem``, so the type can also represent URL paths.

.. method:: PosixPath operator/(const std::string &path)

    Path concatenation (may contain ../.).

.. method:: PosixPath operator|(const std::string &path)

    Same as ``operator/``: concatenates without folding ``.`` / ``..``.

.. method:: bool isNull()

    Check empty path.

.. method:: bool isFile()

    Check regular file.

.. method:: bool isDir()

    Check directory.

.. method:: bool isSymLink()

    Check symbolic link.

.. method:: bool isAbsolute()

    Check absolute path.

.. method:: bool isExecutable()

    Check executable flag.

.. method:: bool isReadable()

    Check read permission.

.. method:: bool isRelative()

    Check relative path.

.. method:: bool isRoot()

    Check root directory.

.. method:: bool isWritable()

    Check write permission.

.. method:: bool exists()

    Check path existence.

.. method:: std::int64_t size()

    Get file size; returns 0 for a non-existent path.

.. method:: std::string path()

    Get full path string.

.. method:: std::int64_t createdMsecsSinceEpoch() const

    Get creation time as milliseconds since Unix epoch.

.. method:: std::int64_t lastModifiedMsecsSinceEpoch() const

    Get last modification time as milliseconds since Unix epoch.

.. method:: std::int64_t lastReadMsecsSinceEpoch() const

    Get last access time as milliseconds since Unix epoch.

.. method:: std::vector<std::string> listdir() const

    List directory contents.

.. method:: std::vector<PosixPath> children() const

.. method:: std::string parentDir() const

    Get parent directory path.

.. method:: PosixPath parentPath() const

    Get parent as PosixPath.

.. method:: std::string name() const

    Get the last path component (the file name, including any extension).

.. method:: std::string baseName() const

    Get the file name without its last extension (e.g. ``"archive"`` for ``"archive.tar.bz"``).

.. method:: std::string suffix() const

    Get the last extension without the leading dot (e.g. ``"bz"``).

.. method:: std::string completeBaseName() const

    Get the file name with all but the last extension segment (e.g. ``"archive.tar"``).

.. method:: std::string completeSuffix() const

    Get all extension segments after the first dot, joined (e.g. ``"tar.bz"``).

.. method:: std::string toAbsolute() const

    Convert to absolute path.

.. method:: std::string relativePath(const std::string &other) const

    Get ``other`` relative to this path (string version).

.. method:: std::string relativePath(const PosixPath &other) const

    Get ``other`` relative to this path (object version), with
    ``QDir::relativeFilePath`` semantics (up-levels keep a trailing slash, e.g. ``"../"``).

.. method:: bool isChildOf(const PosixPath &other) const

    Check whether this path is inside ``other``. A path is a child of itself and of a
    null path.

.. method:: bool hasChildOf(const PosixPath &other) const

    Check ancestor relationship.

.. method:: bool mkdir(bool createParents = false)

    Create directory (with parent creation if enabled).

.. method:: bool touch()

    Not implemented: always returns ``false`` and never creates the file.

.. method:: std::shared_ptr<FileLike> open(const std::string &mode = std::string()) const

    Open the path as a ``FileLike`` with a mode string (e.g. ``"rw+"``).

.. method:: std::string readall(bool *ok) const

    Read entire file content.

.. method:: static PosixPath cwd()

    Current working directory. Returns null on Windows.

.. method:: static const char separator

    Path separator; always ``'/'``.

7.1.6 Path
+++++++++++

Cross-platform path class. Construction splits out the root (``""``, ``"/"``,
``"C:"``, ``"C:/"``, ``"//server/share"``, ``"\\\\?\\C:\\"``, …) and detects the
separator; component logic shares the same private representation as
``PosixPath``. The method set mirrors ``PosixPath``, with these additions:

.. method:: std::string posixPath() const

    Rebuild with ``/`` separators for ``safeJoinPath`` and URL joining.

.. method:: std::string nativePath() const

    Rebuild with the platform separator (``\`` on Windows, ``/`` elsewhere).
    All filesystem operations use this form.

.. method:: char separator() const

    Separator detected for **this instance** (not a compile-time constant):
    ``C:\\Users\\foo`` yields ``'\\'``, ``C:/Users/foo`` and ``/a/b`` yield
    ``'/'``; mixed roots take the first separator in the root; no separator
    (``""`` / ``"C:"``) falls back to ``'/'``.

.. method:: std::string rootName() const

    Return the root field.

.. method:: static Path cwd()

    Current working directory in native form, including on Windows.

Construction folds ``.`` / ``..`` into the stored path (so ``Path("a/../b")``
becomes ``"b"``). Under a ``\\?\`` verbatim prefix, ``..`` is not folded.
Do not join untrusted segments with ``operator/`` — that can climb out of a
base directory; use ``safeJoinPath`` instead. ``httpd``,
``HttpResponse::file``, and ``HttpDiskCacheManager`` use ``Path`` so they work
on Windows.

7.1.7 Additional Functions
+++++++++++++++++++++++++++

.. method:: std::pair<std::string, std::string> safeJoinPath(const std::string &parentDir, const std::string &subPath)

    Safely join ``subPath`` under ``parentDir`` (leading separators in ``subPath`` are
    treated as relative to the parent, as with HTTP URL paths). ``.`` segments are
    dropped and ``..`` segments pop the previous segment, so the result never escapes
    ``parentDir``. Returns the joined path and the normalized safe sub-path.

7.2 Bencode
^^^^^^^^^^^

BitTorrent **bencode** is a compact binary serialization used throughout the BitTorrent
ecosystem: ``.torrent`` files, HTTP tracker responses, extension-protocol payloads, and
every DHT (BEP-5) UDP message. qtng exposes it in ``qtng/bencode.h`` as two complementary
APIs that mirror ``MsgPackStream`` / dynamic values:

* ``BencodeStream`` — streaming encode/decode over a ``FileLike`` or ``std::string``
* ``Bencode`` — in-memory value tree (integer / string / list / dict)

DHT (`DhtNode`) and the BitTorrent download stack (§8.4 ``TorrentSession``) share this module.

7.2.1 Wire format
+++++++++++++++++

Bencode has exactly four types:

=========== =================================================== =======================
Type        Encoding                                            Example
=========== =================================================== =======================
Integer     ``i`` *decimal* ``e``                               ``i42e``, ``i-3e``, ``i0e``
Byte string *length* ``:`` *raw bytes*                          ``4:spam``, ``3:\\x00\\x01\\xff``
List        ``l`` *values…* ``e``                               ``l4:spami42ee``
Dictionary  ``d`` *key* *value* … ``e``                         ``d3:bar4:spam3:fooi42ee``
=========== =================================================== =======================

Rules that matter for interoperability:

* Integers have **no leading zeros** (except ``0`` itself). ``-0`` is invalid.
* Strings are **arbitrary bytes**, not UTF-8. Node ids, infohashes, and ``pieces``
  bitfields are encoded as strings.
* Dictionary **keys must be byte strings**, and when *encoding* they are emitted in
  **raw byte order** (lexicographic). Canonical key order is required for
  ``info`` dictionaries: ``infohash = SHA1(bencode(info))``.
* On *decode*, qtng accepts unsorted keys (some peers are lax); ``encode()`` /
  ``std::map`` always produce sorted output.

7.2.2 Choosing Stream vs Value
++++++++++++++++++++++++++++++

* Use ``BencodeStream`` when the schema is known at compile time (typed
  ``operator<<`` / ``>>`` into ``std::map``, ``std::vector``, …), or when reading
  from a file incrementally.
* Use ``Bencode`` when the shape is dynamic (DHT messages with optional fields,
  unknown extension keys). Build a ``std::map<std::string, Bencode>`` /
  ``std::vector<Bencode>``, wrap with a ``Bencode`` constructor, then ``encode()``.

7.2.3 BencodeStream
+++++++++++++++++++

.. class:: BencodeStream

    .. method:: BencodeStream()
    .. method:: BencodeStream(FileLike *d)
    .. method:: BencodeStream(std::string *a, bool writeMode = false)
    .. method:: BencodeStream(const char *a, size_t size)
    .. method:: BencodeStream(const std::string &a)

        Construct empty, bound to a device, or backed by a string.
        ``writeMode=true`` appends into ``*a``; a const string is read-only input.

    .. method:: void setDevice(FileLike *d)
    .. method:: FileLike *device() const
    .. method:: std::string data() const

        Current buffer when the stream owns a string device.

    .. method:: bool atEnd() const
    .. method:: Status status() const
    .. method:: bool isOk() const
    .. method:: void resetStatus()
    .. method:: void setStatus(Status status)

        ``Status`` is ``Ok``, ``ReadPastEnd``, ``ReadCorruptData``, or ``WriteFailed``.

    .. method:: void setLengthLimit(std::uint32_t limit)
    .. method:: std::uint32_t lengthLimit() const

        Cap on decoded string / nesting budget (default ``16 MiB``). Rejects hostile
        inputs that would otherwise allocate unbounded memory.

    .. method:: BencodeStream &operator>>(std::int64_t &i)
    .. method:: BencodeStream &operator>>(std::string &str)
    .. method:: BencodeStream &operator>>(Bencode &v)
    .. method:: bool readBytes(char *data, std::int64_t len)
    .. method:: bool peekByte(std::uint8_t *b) const

        ``peekByte`` read-aheads at most one byte from any ``FileLike`` so later
        reads consume the same octet (needed to decide the next type tag).

    .. method:: bool readArrayHeader(std::uint32_t &len)
    .. method:: bool readMapHeader(std::uint32_t &len)
    .. method:: bool readArrayEnd()
    .. method:: bool readMapEnd()
    .. method:: bool peekContainerEnd() const

        Header helpers mirror ``MsgPackStream`` (``Array`` / ``Map`` naming and a
        ``len`` argument). Bencode has **no length prefix**, so ``read*Header`` sets
        ``len`` to ``UINT32_MAX`` (indefinite). Iterate with ``peekContainerEnd()``
        then finish with ``readArrayEnd()`` / ``readMapEnd()``.

    .. method:: BencodeStream &operator<<(std::int64_t i)
    .. method:: BencodeStream &operator<<(const std::string &str)
    .. method:: BencodeStream &operator<<(const Bencode &v)
    .. method:: bool writeBytes(const char *data, std::int64_t len)
    .. method:: bool writeArrayHeader(std::uint32_t len)
    .. method:: bool writeMapHeader(std::uint32_t len)
    .. method:: bool writeArrayEnd()
    .. method:: bool writeMapEnd()

        ``write*Header`` accepts ``len`` for API parity but only writes the ``l`` /
        ``d`` marker; always pair with ``writeArrayEnd()`` / ``writeMapEnd()``.

    Template ``operator<<`` / ``operator>>`` also support ``std::vector``,
    ``std::list``, ``std::set``, ``std::unordered_set`` (as bencode lists) and
    ``std::map``, ``std::unordered_map`` (as bencode dictionaries). Prefer
    ``std::map`` when encoding must be canonical (e.g. infohash).
    ``std::unordered_map`` does **not** guarantee key order.

7.2.4 Bencode value tree
++++++++++++++++++++++++

.. class:: Bencode

    Dynamic bencode value. List/dict contents are accessed via ``toList()`` /
    ``toMap()`` returning ``std::vector<Bencode>`` / ``std::map<std::string, Bencode>``;
    build containers with those standard types, then wrap with a ``Bencode`` constructor.

    .. method:: Bencode()
    .. method:: Bencode(std::int64_t i)
    .. method:: Bencode(const char *s, size_t size)
    .. method:: Bencode(const std::string &s)
    .. method:: Bencode(const char *s)
    .. method:: Bencode(const std::vector<Bencode> &list)
    .. method:: Bencode(std::vector<Bencode> &&list)
    .. method:: Bencode(const std::map<std::string, Bencode> &dict)
    .. method:: Bencode(std::map<std::string, Bencode> &&dict)

    .. method:: static Bencode dict()
    .. method:: static Bencode list()

        Empty containers.

    .. method:: Type type() const
    .. method:: bool isValid() const
    .. method:: bool isInteger() const
    .. method:: bool isString() const
    .. method:: bool isList() const
    .. method:: bool isDict() const

    .. method:: std::int64_t toInteger(std::int64_t defaultValue = 0) const
    .. method:: std::string toString() const
    .. method:: const std::vector<Bencode> &toList() const
    .. method:: const std::map<std::string, Bencode> &toMap() const

        Accessors return empty / default when the type does not match.

    .. method:: std::string encode() const

        Serialize with sorted dictionary keys.

    .. method:: static Bencode decode(const char *data, size_t size, std::string *error = nullptr, std::uint32_t lengthLimit = 16 * 1024 * 1024)
    .. method:: static Bencode decode(const std::string &data, std::string *error = nullptr, std::uint32_t lengthLimit = 16 * 1024 * 1024)
    .. method:: static Bencode decode(FileLike *device, std::string *error = nullptr, std::uint32_t lengthLimit = 16 * 1024 * 1024)

        Parse a complete value. On failure returns an invalid ``Bencode`` and may
        fill ``*error``. Trailing bytes after the value are an error.

7.2.5 Examples
++++++++++++++

Stream round-trip with a typed map::

    qtng::BencodeStream stream;
    std::map<std::string, std::int64_t> payload{{"spam", 42}};
    stream << payload;
    std::string wire = stream.data();  // "d4:spami42ee"

    qtng::Bencode back = qtng::Bencode::decode(wire);
    std::int64_t n = back.toMap().at("spam").toInteger();

    qtng::BencodeStream parsed(wire);
    std::map<std::string, std::int64_t> roundTrip;
    parsed >> roundTrip;

Build a DHT-style query with a dynamic tree::

    std::map<std::string, qtng::Bencode> args;
    args["id"] = qtng::Bencode(std::string(20, '\\x01'));
    std::map<std::string, qtng::Bencode> msg;
    msg["a"] = qtng::Bencode(args);
    msg["q"] = "ping";
    msg["t"] = "aa";
    msg["y"] = "q";
    std::string encoded = qtng::Bencode(std::move(msg)).encode();

Manual list/dict markers (MsgPack-like control flow)::

    qtng::BencodeStream s;
    s.writeMapHeader(0);
    s << std::string("foo") << std::int64_t(1);
    s.writeMapEnd();
    // "d3:fooi1ee"

7.3 MQTT Client
^^^^^^^^^^^^^^^

``qtng/mqtt.h`` provides an **MQTT 3.1.1** client on top of ``SocketLike`` (TCP or TLS).
The API mirrors ``WebSocketConnection``: blocking coroutine-style ``publish`` / ``subscribe`` /
``recv``, with internal send/receive/keepalive coroutines.

Supported in this release:

* QoS 0 / 1 / 2
* Clean session, Will message, username/password
* Keep Alive ``PINGREQ`` / ``PINGRESP``
* ``MqttClient::connect`` (TCP, default port 1883) and ``MqttClient::connectTls`` (TLS, default 8883)

Not included: broker/server, MQTT 5.0, MQTT over WebSocket.

Example (plaintext)::

    #include "qtng/mqtt.h"
    #include <iostream>

    int main()
    {
        qtng::MqttConfiguration config;
        config.setClientId("sensor-1");
        config.setKeepAlive(60);

        std::shared_ptr<qtng::MqttClient> client =
            qtng::MqttClient::connect("127.0.0.1", 1883, config);
        if (!client) {
            return 1;
        }

        client->subscribe("sensors/#", qtng::MqttQos::AtLeastOnce);
        client->publish(qtng::MqttMessage("sensors/temp", "22.5", qtng::MqttQos::AtLeastOnce));

        qtng::MqttMessage msg = client->recv();
        std::cout << msg.topic() << ": " << msg.payload() << std::endl;
        client->disconnect();
        return 0;
    }

Inject an already-connected ``SocketLike`` (proxy, custom TLS, etc.)::

    auto raw = qtng::asSocketLike(qtng::Socket::createConnection("broker.local", 1883));
    qtng::MqttClient client(raw, config);
    if (!client.isConnected()) {
        // inspect client.error() / errorString()
    }

.. method:: std::shared_ptr<MqttClient> MqttClient::connect(const std::string &host, std::uint16_t port = 1883, const MqttConfiguration &config = MqttConfiguration())

    Open a TCP connection, send ``CONNECT``, wait for ``CONNACK``. Returns an empty
    ``shared_ptr`` on failure.

.. method:: std::shared_ptr<MqttClient> MqttClient::connectTls(const std::string &host, std::uint16_t port = 8883, const MqttConfiguration &config = MqttConfiguration(), const SslConfiguration &ssl = SslConfiguration())

    Same as ``connect``, using ``SslSocket::createConnection``.

.. method:: explicit MqttClient::MqttClient(std::shared_ptr<SocketLike> connection, const MqttConfiguration &config = MqttConfiguration())

    Run the MQTT handshake on an existing stream. Check ``isConnected()`` afterwards.

.. method:: bool MqttClient::publish(const MqttMessage &msg)

    Publish and wait until the QoS handshake completes (QoS 0: after the packet is written).

.. method:: bool MqttClient::publishAsync(const MqttMessage &msg)

    Enqueue a publish without waiting for completion.

.. method:: bool MqttClient::subscribe(const std::string &topic, MqttQos qos = MqttQos::AtMostOnce)
.. method:: bool MqttClient::unsubscribe(const std::string &topic)

    Subscribe / unsubscribe and wait for ``SUBACK`` / ``UNSUBACK``.

.. method:: MqttMessage MqttClient::recv()

    Block until the next inbound ``PUBLISH`` (after QoS handling). Returns an empty
    message when the connection is closed.

.. method:: void MqttClient::disconnect()

    Send ``DISCONNECT`` then close the connection.

.. method:: void MqttClient::abort()

    Abort without a graceful ``DISCONNECT``.

Configuration highlights (``MqttConfiguration``): ``clientId``, ``cleanSession`` (default
true), ``keepAlive`` seconds, ``username`` / ``password``, ``setWill(MqttMessage)``,
queue capacities, ``maxPacketSize``, ``connectTimeout``.


8. Advanced Programming
-----------------------

This chapter covers advanced features that are only needed in specialized scenarios.

8.0 DataChannel
^^^^^^^^^^^^^^^

``DataChannel`` / ``SocketChannel`` / ``VirtualChannel`` multiplex logical channels over one
connection. Untaken channels created by the peer sit in a pending queue until ``takeChannel()``.
``CHANNEL_MADE`` is sent only when the pending channel is taken, not when ``MAKE_CHANNEL`` arrives;
``VirtualChannel::waitPeerReady()`` blocks until that handshake completes (or the peer takes the
channel you created with ``makeChannel()``).

A ``VirtualChannel`` holds only a raw pointer to the ``DataChannel`` it came from: the parent (and
any connection handler coroutine that owns it) must outlive every channel taken from it, including
coroutines still parked in their ``sendPacket()`` / ``recvPacket()``. Use a per-connection
``CoroutineGroup`` and ``joinall()`` after ``abort()`` if the handlers cannot be sure of that.

.. method:: bool VirtualChannel::waitPeerReady(std::uint32_t msecs = UINT_MAX)

    Wait until the peer acknowledges the channel. For a channel from ``makeChannel()``, that is
    when the peer calls ``takeChannel()`` and the ``CHANNEL_MADE`` command arrives. For a channel
    from ``takeChannel()``, the event is already set. Returns ``false`` on timeout, cancellation,
    or if the channel is aborted before the peer acknowledges it.

.. method:: bool DataChannel::sendPacket(const char *packet, size_t size, bool waitSent = true)
.. method:: bool DataChannel::sendPacket(const std::string &packet, bool waitSent = true)
.. method:: bool DataChannel::sendPacketAsync(const char *packet, size_t size)
.. method:: bool DataChannel::sendPacketAsync(const std::string &packet)

    Send one packet. The ``std::string`` overloads forward to the pointer/size form.
    Rvalue ``std::string&&`` overloads are also available.

.. method:: void DataChannel::abort()

    Abort this channel with ``UserShutdown``. Both of its queues are closed: blocked
    ``sendPacket()`` waits fail at once instead of running into their sending timeout, blocked
    ``recvPacket()`` waits are woken, packets already in the receiving queue stay readable, and any
    later ``sendPacket()`` returns ``false``. The channel is receive-terminal: data the peer sends
    after the abort is dropped rather than appended behind what is already readable.

.. method:: void DataChannel::setMaxPendingChannels(std::uint32_t count)
.. method:: std::uint32_t DataChannel::maxPendingChannels() const

    Maximum number of untaken pending channels. When exceeded, the oldest pending channel is
    aborted with ``PendingChannelLimitError``. ``0`` means unlimited. Default is ``8``.

.. method:: void DataChannel::setSendingTimeout(float timeout)
.. method:: float DataChannel::sendingTimeout() const

    Bound for ``goThrough`` wait and blocking ``sendPacket`` waits (seconds).
    ``timeout <= 0`` waits forever. Default is ``30`` seconds.

8.1 MultiStream
^^^^^^^^^^^^^^^

``MultiStream`` is a flat multiplexor over one ``SocketLike`` connection. Unlike ``VirtualChannel``, it has only two layers:

* ``MultiStreamMaster`` — owns the physical connection and only manages slaves (no application payload I/O).
* ``MultiStreamSlave`` — one logical stream; supports packet I/O and ``asSocketLike()`` byte-stream adaptation.

Both endpoints hold a ``MultiStreamMaster``. Either side may call ``makeSlave()``; the peer accepts with ``takeSlave()``. Slaves cannot create further nested streams.

**Head-of-line (HOL) blocking.** MultiStream guarantees *logical* multiplexing (independent stream
numbers, per-stream queues, credit flow control, and priority scheduling). It does **not** guarantee
independent latency across streams: all slaves share one ordered byte stream on the underlying
connection. A lost or delayed TCP segment stalls every stream. Prefer:

* **TCP** (or TLS over TCP) when you need reliable, ordered delivery and can tolerate HOL — bulk
  transfer, control channels, or a small number of concurrent streams.
* **KCP** (or another loss-tolerant transport) when many streams share one path and one stream's
  loss/latency must not freeze the others — interactive or latency-sensitive workloads.

Outbound scheduling: the command stream has highest priority; slave data uses weighted round-robin
with per-slave ``priority()`` (larger value = higher priority; default ``0``; WRR weight =
``priority + 1``). Packets are coalesced into one write until higher-priority work is drained or the
batch reaches ``maxPacketSize()``.

Wire frame format (big-endian)::

    [payloadSize: u32][streamNumber: u32][payload]

Stream ``0`` is the command channel. Application data uses stream numbers allocated from dual spaces
(``MultiStreamPositivePole`` starts at ``1`` and increments; ``MultiStreamNegativePole`` starts at ``0xffffffff`` and decrements) so both sides can create slaves concurrently without collisions.

Command payloads on stream ``0`` (big-endian)::

    MAKE_SLAVE / SLAVE_MADE  [u8=1|2][u32 streamNumber][u32 initialWindow]
    RESET                   [u8=3][u32 streamNumber][u32 resetCode]
    WINDOW_UPDATE           [u8=4][u32 streamNumber][u32 creditIncrement]
    KEEPALIVE               [u8=6]

``resetCode`` values: ``0`` normal close, ``1`` abort, ``2`` protocol error, ``3`` refused.
Flow control is credit-based: ``MAKE``/``SLAVE_MADE`` advertise the peer's initial receive window;
``recvPacket()`` returns credit via ``WINDOW_UPDATE``.

.. code-block:: c++
    :caption: Bidirectional slave creation and packet exchange

    MultiStreamMaster local(clientSocket, MultiStreamPositivePole);
    MultiStreamMaster remote(serverSocket, MultiStreamNegativePole);

    // Peer accepts incoming slaves.
    std::shared_ptr<Coroutine> acceptor = Coroutine::spawn([&] {
        std::shared_ptr<MultiStreamSlave> incoming = remote.takeSlave();
        std::string packet = incoming->recvPacket();
        incoming->sendPacket("pong");
    });

    std::shared_ptr<MultiStreamSlave> outgoing = local.makeSlave();
    outgoing->sendPacket("ping");
    std::string reply = outgoing->recvPacket();  // "pong"

    // Byte-stream style:
    std::shared_ptr<SocketLike> stream = asSocketLike(outgoing);
    stream->sendall("hello");

8.1.1 Why MultiStream? Design rationale
++++++++++++++++++++++++++++++++++++++++

MultiStream and HTTP/2 multiplexing answer the same question — carrying many logical
streams over one reliable connection — but for different needs. HTTP/2 streams are
designed for the Web: a client initiates, each request gets one stream, ``END_STREAM``
ends it, and header compression and the priority tree exist to speed up page loads.
MultiStream targets **generic channel reuse** — tunneling, proxying, RPC — where there
is no fixed client/server and no request lifecycle. That divergence drives the design
trade-offs below:

* **Transport-agnostic: it runs on non-TCP/TLS transports.** HTTP/2 is tied to
  TLS/TCP, ALPN negotiation and the HPACK state machine. MultiStream only requires one
  ``SocketLike`` connection, so it can sit on top of loss-tolerant transports such as
  ``KcpSocket`` / ``UtpSocket`` (``examples/kcptun`` layers MultiStream over KCP as a
  tunnel). HTTP/2 cannot exist on those transports at all; MultiStream aims to be a
  multiplexing layer for *any* reliable ordered connection.

* **Symmetric, bidirectional stream creation with no fixed initiator.** HTTP/2 assumes
  one client initiates and the server responds; stream IDs come from a single space
  allocated by the initiator. In MultiStream both endpoints hold a ``MultiStreamMaster``
  and either side may call ``makeSlave()``. The dual numbering spaces
  (``MultiStreamPositivePole`` increments from ``1``; ``MultiStreamNegativePole``
  decrements from ``0xffffffff``) let both sides create slaves concurrently without
  collisions — a hard requirement for P2P / proxy-tunnel scenarios.

* **The control plane can never be starved by data.** Commands (``MAKE_SLAVE`` /
  ``RESET`` / ``WINDOW_UPDATE`` / ``KEEPALIVE``) go through a dedicated command queue
  that is strictly prioritized over all data streams. Control-plane latency costs far
  more than making data wait: a delayed ``WINDOW_UPDATE`` stalls the peer's send window;
  a delayed ``KEEPALIVE`` makes the peer misjudge the connection as dead and tear it
  down. This is a key fix over the previous ``DataChannel`` (whose control frames shared
  one FIFO with data and had no priority); HTTP/2 has no built-in send priority that
  puts control frames ahead of ``DATA`` either.

* **Explicit, simple per-stream priority.** Each slave has one ``priority()``; the
  sender schedules with weighted round-robin (WRR, weight ``priority + 1``), which is
  straightforward, predictable and tunable. The HTTP/2 priority dependency tree is so
  complex that most implementations ignore it — qtng's own HTTP/2 client does too.

* **Long-lived bidirectional channels that preserve message boundaries.** One slave can
  ``sendPacket`` / ``recvPacket`` repeatedly for the whole life of a connection
  (aceproxy, for instance, carries one TCP forward per slave); the packet interface
  keeps message boundaries, matching "one message per frame" payloads in RPC / tunnels.
  An HTTP/2 stream exists for exactly one request and dies at ``END_STREAM``; its body
  is an unbounded byte stream whose boundaries must be re-derived by HTTP parsing.

* **Explicit handshake and programmable failure semantics.** The ``MAKE_SLAVE`` /
  ``SLAVE_MADE`` handshake gives the peer a chance to refuse an unknown or unexpected
  stream (``RESET(Refused)``); ``resetCode`` distinguishes normal close / ``abort`` /
  protocol error / refusal, so upper layers can decide retry policy (e.g. ``abort`` is
  retryable, a normal close is not).

* **Zero negotiation, zero extra state.** There is no SETTINGS handshake, HPACK dynamic
  table or ALPN state machine; transfer parameters (window, capacity, priority) travel
  in-band or are configured locally, keeping the implementation and debugging cost low.
  Most of HTTP/2's complexity (header compression, Server Push, multi-frame state
  machines, the priority tree) has no value for tunnel / proxy workloads, so MultiStream
  drops it wholesale.

**Non-goals.** Correspondingly, MultiStream does not pursue Web semantics: no header
compression, no Server Push, no request-response model, and no browser interop.
Priority is best-effort weighted round-robin — no preemption, no bandwidth guarantees.
It also does not remove head-of-line blocking: all slaves share the underlying ordered
byte stream, so resisting HOL means choosing a loss-tolerant transport (e.g. KCP), as
recommended above.

.. class:: MultiStreamMaster

    Constructed with a connected ``Socket``, ``SslSocket``, ``KcpSocket``, or ``SocketLike`` plus a ``MultiStreamPole``.

.. method:: std::shared_ptr<MultiStreamSlave> MultiStreamMaster::makeSlave()

    Create a local slave immediately and notify the peer. Does not wait for the peer's acknowledgement.

.. method:: std::shared_ptr<MultiStreamSlave> MultiStreamMaster::takeSlave()

    Block until the peer creates a slave, then return it. Returns null if the master is broken.

.. method:: std::shared_ptr<MultiStreamSlave> MultiStreamMaster::takeSlave(std::uint32_t streamNumber)

    Non-blocking: return a pending slave with the given stream number, or null if it is not pending yet.

.. method:: void MultiStreamMaster::setMaxPacketSize(std::uint32_t size)
.. method:: void MultiStreamMaster::setPayloadSizeHint(std::uint32_t payloadSizeHint)
.. method:: void MultiStreamMaster::setSlaveReceivingCapacity(std::uint32_t bytes)
.. method:: std::uint32_t MultiStreamMaster::slaveReceivingCapacity() const
.. method:: void MultiStreamMaster::setSlaveSendingCapacity(std::uint32_t bytes)
.. method:: std::uint32_t MultiStreamMaster::slaveSendingCapacity() const
.. method:: void MultiStreamMaster::setKeepaliveTimeout(float timeout)
.. method:: void MultiStreamMaster::setKeepaliveInterval(float keepaliveInterval)

    Configure framing, default receive/send queue capacity for new slaves, and keepalive.
    Keepalive runs only on the master connection. Capacity changes apply to slaves created afterward.
    ``slaveReceivingCapacity`` is also the initial receive window advertised in ``MAKE``/``SLAVE_MADE``.

    ``setPayloadSizeHint`` sets the transport datagram payload budget (for example a KCP segment
    payload): it is clamped to ``maxPayloadSize()`` and bounds a single frame on the wire, frame
    header included. ``payloadSizeHint()`` reports the usable application payload of one frame --
    that budget minus this stream's own frame header -- so callers can size read/write blocks to
    land exactly on one datagram. Pass ``0`` to the setter for the default of 1400 bytes.

.. method:: void MultiStreamMaster::abort()

    Shut down the master. All slaves become broken and pending ``takeSlave()`` waiters wake with null.

.. class:: MultiStreamSlave

    Obtained only via ``makeSlave()`` / ``takeSlave()``. Has no ``makeSlave`` API (two-layer limit).

.. method:: bool MultiStreamSlave::sendPacket(const std::string &packet, bool waitSent = true)
.. method:: bool MultiStreamSlave::sendPacket(std::string &&packet, bool waitSent = true)
.. method:: bool MultiStreamSlave::sendPacketAsync(const std::string &packet)
.. method:: bool MultiStreamSlave::sendPacketAsync(std::string &&packet)
.. method:: std::string MultiStreamSlave::recvPacket()

    Packet-oriented I/O with message boundaries preserved. Empty ``recvPacket()`` means the slave is closed or broken.
    Passing a temporary string or using ``std::move(packet)`` selects the rvalue overload and transfers the
    payload into the send queue without copying its byte buffer. Lvalue overloads keep their original
    non-consuming behavior. Queue transfers and receive returns also use move semantics internally.
    ``sendPacket`` waits for send credit; ``sendPacketAsync`` fails immediately when credit is insufficient.
    ``recvPacket`` returns credit to the peer via ``WINDOW_UPDATE``.

.. method:: void MultiStreamSlave::setReceivingCapacity(std::uint32_t bytes)
.. method:: std::uint32_t MultiStreamSlave::receivingCapacity() const

    Per-slave receive queue capacity. Increasing capacity sends a ``WINDOW_UPDATE`` for the delta.

.. method:: void MultiStreamSlave::setPriority(int priority)
.. method:: int MultiStreamSlave::priority() const

    Scheduling priority for weighted round-robin. Larger values are preferred; default is ``0``.
    Effective WRR weight is ``priority + 1`` (negative priorities still get weight ``1``).

.. method:: MultiStreamResetCode MultiStreamSlave::resetCode() const

    When ``error()`` is ``RemotePeerClosedError``, the peer's RESET reason:
    ``MultiStreamResetNormalClose``, ``MultiStreamResetAbort``, ``MultiStreamResetProtocolError``,
    or ``MultiStreamResetRefused``. Use this for retry policy (e.g. retry on abort, do not retry on
    normal close).

.. method:: void MultiStreamSlave::close()

    Graceful close. Enter the ``closing`` state (new sends are rejected), flush packets already
    queued for this slave, then send ``RESET(NormalClose)`` so the peer receives all prior data first.
    ``close()`` blocks until the RESET has been written to the connection.
    Pending sends are not discarded: they remain ahead of RESET in wire order. Receive data is not
    discarded either -- payloads that already arrived stay readable, and ``recvPacket()`` returns an
    empty result only once the queue has been drained ("drain, then EOF", the same contract as reading
    a half-closed TCP stream and as ``DataChannel::abort()``). Blocked ``recvPacket()`` calls wake when
    the queue is drained. Packets arriving after the stream is unregistered are dropped.

.. method:: void MultiStreamSlave::abort()

    Hard teardown. Drop this slave's pending send packets and send ``RESET(Abort)`` immediately. Use
    this when discarding the stream without waiting for in-flight data. Payloads already received are
    still kept readable, exactly like ``close()`` and ``DataChannel::abort()``: the receive queue is
    drained first and ``recvPacket()`` returns an empty result afterwards.

.. method:: bool MultiStreamSlave::isClosing() const

    Return true while a graceful ``close()`` is flushing outbound packets and has not finished yet.

.. function:: std::shared_ptr<SocketLike> asSocketLike(std::shared_ptr<MultiStreamSlave> slave)

    Adapt a slave to ``SocketLike`` byte-stream semantics (auto-split on ``maxPayloadSize`` for send; concatenate packets for recv).

8.1.2 Exchanger
+++++++++++++++

``Exchanger`` (header ``qtng/socket_utils.h``) pumps bytes in both directions between two
``SocketLike`` peers, one coroutine per direction, until either side closes or fails (in which
case both are aborted). It is the byte-stream twin of ``DataChannel::exchange()``.

.. class:: Exchanger

.. method:: Exchanger(std::shared_ptr<SocketLike> request, std::shared_ptr<SocketLike> forward, std::uint32_t suitableBlockSize = 1024 * 8)

    ``suitableBlockSize`` is **not** an upper bound: it is the chunk size copied per read/write
    iteration, passed straight to ``sendfile()``. Size it to the transport's single-datagram
    payload (for example ``MultiStreamMaster::payloadSizeHint()``, falling back to this default of
    8 KiB when there is no meaningful hint) so each iteration moves exactly one datagram instead of
    splitting into several; too small a value just adds per-iteration overhead.

  4294|8.2 KcpStream and DatagramLink
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

``KcpStream`` (header ``qtng/kcp.h``) is the transport-agnostic KCP session core:
connection management, listen/connect/accept, keepalive, and adaptive send-queue
watermarks. It is a reliable byte stream only — no ``SocketLike`` adapter, and no
bind / multicast / DNS / raw UDP I/O.

I/O goes through a minimal ``DatagramLink`` (``recvfrom`` / ``sendto`` / ``close`` / ``abort``).
Peers are identified by ``DatagramPath``, an opaque path key (``key()``) not tied to IP/port, so the
same session logic can run over UDP, ICMP, or other custom datagram transports.

Public knobs:

* ``setSendBufferLimit`` / ``sendBufferLimit`` — memory budget in **bytes**
  (converted to segments via ``mss+72``); effective send window is
  ``min(Tuner budget, this limit, rmt_wnd)``. Cold-start budget is 256 segments.
  The Tuner sizes the budget from a BBRv1-style controller: capacity is
  ``btlBw * srttMin * gain`` and loss is never read as a capacity signal. An
  app-limited period (``waitsnd == 0``, or this period sent far less than the
  window) does not update the bandwidth estimate and never shrinks the window.
* ``setTunerEnabled`` / ``tunerEnabled`` — when true (default, used by
  ``KcpSocket``), the send-budget Tuner runs each period and ikcp
  ``fastresend`` starts at 16 (Tuner may adapt it from reorder). When false,
  the Tuner does not rewrite ``sendBudgetSegs`` and ``fastresend`` stays 0:
  reordering is not a fast retransmit. SLOW multipath sets this to false and
  drives the budget from outside. ``accept()`` slaves snapshot the flag at
  construction, like MTU.
  The Tuner follows BBRv1. Bandwidth is the **maximum** delivery-rate sample
  over a recent window, and the propagation delay is the minimum srtt over a
  10s window. A Startup/Drain/ProbeBW/ProbeRTT state machine turns those
  estimates into a window target: Startup doubles toward
  ``btlBw * srttMin * gain`` until the bandwidth estimate stops growing, Drain
  pulls in-flight back down to the BDP after that overshoot, ProbeBW follows an
  up-probe ceiling, and ProbeRTT drains to the 8-segment floor for 200ms at most
  once per 10s to re-measure the delay floor. The window stays bounded by
  ``setSendBufferLimit``.
  Loss does not size the window at all: it is neither a threshold, nor a
  multiplicative shrink, nor a per-period deduction, and the up-probe ignores it
  entirely. This matters because the budget's own target is derived from the
  achieved rate, which the window itself sets -- anything that shrinks the window
  on loss also shrinks the estimate that sizes it, and on a high-bandwidth path
  with random loss (a WiFi-shaped link) that feedback otherwise collapses the
  window to its floor and throughput with it. ProbeBW instead raises a ceiling
  that is independent of that estimate (x5/4 per period while the pipe is full
  and the queue empty, x9/10 when a queue stands, never below the BDP) and
  follows it directly. Pacing is still not implemented, so the probe's burst
  behaviour is not yet ideal.
  ``examples/kcp-bench/README.md`` (section P5) holds the measured comparison.
* ``setSendBudgetSegs`` — write ``sendBudgetSegs`` and ``applySendWindow()``.
  Returns true only when the Tuner is disabled; otherwise returns false so an
  external budget is not overwritten by the next Tuner period. ``0`` is allowed
  (path cwnd exhausted → ``snd_wnd=0``). ``send`` / ``sendall`` then yield until
  the window reopens, the connection closes, or ``tearDownTime`` elapses;
  a latched not-full event does not busy-spin the thread. SLOW passes
  ``Σ path availableSendBytes / wireSeg``.
* ``setPacketSize`` / ``packetSize`` / ``payloadSizeHint`` — ikcp MTU.
  Accept()-ed slaves **snapshot** the master's MTU at construction; later
  ``setPacketSize()`` on the master does not propagate to existing slaves.
  Refused while ``waitsnd()>0``.
* ``setTearDownTime`` / ``tearDownTime`` — idle / drain timeout.
* ``stats()`` — read-only ``KcpStreamStats`` (sndWnd, sendBudgetSegs,
  memoryCapSegs, waitsnd, sndUna, sndNxt, sentSegs, rmtWnd, rcvWnd, rxSrtt,
  srttMin, mss, resend counters, lossRate, deliveryBps).
* ``plaintextLooksCritical(data, size)`` — static helper for multipath /
  redundant-send layers: true when the DatagramLink plaintext is CLOSE,
  KEEPALIVE, native ikcp ACK (``0x52``), compact ACKN (``0x55``), or a legacy
  ``DATA`` (``0x01``) wrapper whose ikcp cmd at offset 5 is ACK/ACKN.

When a segment hits ``dead_link`` retransmits, ``kcp->state`` becomes ``-1`` and
``KcpStream`` closes with ``SocketTimeoutError`` (``"KcpStream dead link."``).
``ikcp_wndsize`` clamps windows to ``0xFFFF``; OOM on segment/ACK allocation
returns an error instead of aborting.

``DatagramLink::sendto`` return values: ``size`` means the datagram was queued
or intentionally dropped (UDP-style). ``KcpStream`` treats any other return —
``0``, a short write, or negative — as a hard failure and closes the session.
Callers that cannot send now, but still want the segment kept in ``snd_buf``
for a later RTO, must return ``size``.

``DatagramLink`` also has a batch ``recvfrom`` overload that, like ``Socket``'s,
returns a byte count. The base implementation reads exactly one datagram through
the single-datagram ``recvfrom``, which is allowed to block until one is
available; a looping default would stall mid-batch on such a link.
``UdpDatagramLink`` overrides it to delegate to the underlying ``Socket`` (and
applies its filter per datagram). ``KcpStream`` takes the peer identity from each
datagram's address; a link whose ``DatagramPath`` key is opaque (not convertible
to ``HostAddress``+port) falls back to the path recorded by ``connect()``, so a
listening (``accept()``) stream still requires address-shaped paths. There is no
batch ``sendto``: ``KcpStream``
sends one datagram per ``rawSend`` (the benchmark found no throughput gain from
batching sends, and it forced an extra copy).

Graceful ``close()`` waits up to 3 seconds for the send queue to drain. A ``CLOSE`` control
packet is accepted only when its source ``DatagramPath`` matches the recorded peer path;
spoofed closes from other paths are ignored.

For ordinary UDP use ``KcpSocket`` (``qtng/kcp.h``). Internally it maps ``HostAddress``+port to
``DatagramPath`` via private ``UdpDatagramLink`` / ``UdpDatagramPath``.
``asSocketLike`` applies to ``KcpSocket`` only, not ``KcpStream``.

The wire protocol is compatible with the historical ``KcpSocket`` framing
(DATA / MULTIPATH / CLOSE / KEEPALIVE).

Wire framing is unified:

* DatagramLink delivers ``[1-byte cmd][payload...]`` with no leading ikcp ``conv``.
  The receive path reserves four bytes of headroom before the wire payload so
  native ikcp commands (0x51–0x55; 0x55 is the mKCP compact ACK frame) can be
  passed to ``ikcp_input`` with a zero ``conv`` without copying; legacy ``DATA``
  (0x01) zeroes the overlaid conversation field in place.
* KcpStream control packets (CREATE_MULTIPATH / CLOSE / KEEPALIVE) always carry a
  4-byte big-endian ``sessionId`` at bytes 1–4. Pass the id to the constructor or
  use ``setSessionId()``.
* ``protocolVersion`` selects the ikcp output format: version 1 (``KcpSocket``
  default) wraps segments as ``DATA`` with ``sessionId`` on the conv field;
  version 2 (``SlowSocket`` default) strips the four-byte ``conv`` and sends
  ``[cmd][payload...]``. Peers negotiate to ``min(local, peer)`` from the wire
  format of incoming packets.

mKCP-style ACK optimization (enabled on the version-2 wire): when both peers
settle on ``protocolVersion`` 2, ACKs are packed into compact ``0x55`` ACKN
frames — ``[conv(4)][cmd(1)=0x55][count(2)][wnd(2)][una(4)]`` followed by
``[sn(4) + ts(4)]`` per ack — instead of one 24-byte ACK segment per data
packet. The pending batch is drained on every flush, so a lost ACKN frame is
recovered by the sender's data RTO exactly as a lost plain ACK would be.
``src/kcp/ikcp.c`` exposes ``ikcp_ackn_mode()``; the optimization stays off by
default, so the wire format is byte-identical to upstream ikcp when it is
disabled.

Each ``KcpStream`` owns a per-session pool of ikcp segments (installed through
``ikcp_set_segment_allocator()``), so ``ikcp_segment_new``/``delete`` recycle
mss-sized segments instead of calling ``malloc``/``free`` twice per packet. The
pool is strictly per-kcp and lock-free. ``kcpSegmentOsAllocationCount()`` returns
the process-wide number of real heap allocations made for segments (pool
misses); it is a diagnostic used by benchmarks and is unnecessary in normal use.

``wrapKcpStreamAsSocket`` is public: wrap any ``KcpStream`` (any ``DatagramLink``)
as a ``KcpSocket``. UDP-only methods fail or no-op when the link is not UDP.
Wrapping does not install a UDP recv ``filter`` on the shared link (accepted slave
streams share the master's ``UdpDatagramLink``); override ``filter`` on the
listening ``KcpSocket`` that owns the socket instead.

8.2.1 UtpStream and UtpSocket
++++++++++++++++++++++++++++

``UtpStream`` (header ``qtng/utp.h``) mirrors the ``KcpStream`` session
shape on top of the same ``DatagramLink`` / ``DatagramPath`` abstractions: construct from a
link, then ``markBound`` / ``listen`` / ``accept`` or ``connect``, plus byte-stream
``peek`` / ``recv`` / ``recvall`` / ``send`` / ``sendall``, ``busy`` / ``notBusy``, and
``peerPath``.

It does **not** expose KCP-specific APIs (``setSendBufferLimit``, ``stats``,
``setTearDownTime``, ikcp MTU helpers). Instead it provides BEP-29 / LEDBAT parameters:

* ``setDelayTarget`` / ``delayTarget`` — LEDBAT target one-way delay (default 100 ms)
* ``setMaxWindow`` / ``maxWindow`` — congestion window ceiling
* ``setPacketSize`` / ``packetSize`` / ``payloadSizeHint`` — DATA payload sizing
* ``setReceiveBufferSize`` / ``receiveBufferSize`` — advertised receive window
* ``setIdleTimeout`` / ``idleTimeout`` — optional idle disconnect (0 disables)
* ``plaintextLooksCritical(data, size)`` — static helper for multipath /
  redundant-send layers: true when the µTP v1 first byte encodes ``ST_FIN``,
  ``ST_STATE``, or ``ST_RESET``.

Wire protocol is µTP v1 (``ST_DATA`` / ``ST_FIN`` / ``ST_STATE`` / ``ST_RESET`` / ``ST_SYN``)
with connection-id demultiplexing. Runtime does not depend on libutp.

``connect()`` performs a SYN/SYN-ACK handshake under a hard 10-second deadline: an
unanswered SYN fails with ``SocketTimeoutError`` and returns to ``UnconnectedState``
instead of blocking forever. Once a session is established, the internal update
coroutine sleeps between ticks (50 ms) and yields the event loop, so an active uTP
session never stalls the scheduler.

``UtpSocket`` (``qtng/utp.h``) is the thin UDP façade around ``UdpDatagramLink`` + ``UtpStream``,
analogous to ``KcpSocket``. Use ``wrapUtpStreamAsSocket``, ``asSocketLike``, and
``UtpServer`` the same way as the KCP counterparts. Factory helpers
``UtpSocket::createConnection`` / ``createServer`` take no KCP-specific mode argument.

8.2.2 QuicConnection and QuicStream (QUIC transport MVP)
++++++++++++++++++++++++++++++++++++++++++++++++++++++++

Header ``qtng/quic.h`` provides a **QUIC v1 transport-layer MVP** (RFC 9000/9001/9002
subset). It does **not** implement HTTP/3.

* ``QuicConfiguration`` — ALPN list, idle timeout, peer verification flag, server
  certificate / private key, flow-control windows.
* ``QuicConnection`` — ``connect`` (UDP address, hostname, or ``DatagramPath``),
  ``serve`` (single-connection server handshake on a bound link), ``openStream`` /
  ``acceptStream``, ``close`` / ``abort``, ``handshakeDone()`` event.
* ``QuicStream`` — blocking coroutine ``recv`` / ``send`` / ``close`` / ``reset``;
  ``asSocketLike(shared_ptr<QuicStream>)`` for adapters that expect ``SocketLike``.

Unlike ``KcpSocket`` / ``UtpSocket`` (one reliable byte stream per session), QUIC
exposes a **connection** that multiplexes streams. Packet I/O uses ``DatagramLink``
(UDP via an internal socket adapter, or a custom link in tests).

MVP coverage: TLS 1.3 handshake with ``TLS_AES_128_GCM_SHA256`` + X25519, Initial /
Handshake / 1-RTT packet protection (including coalesced packets and the 1200-byte
client Initial minimum), CRYPTO and STREAM frames (with out-of-order reassembly),
multi-range ACK with delayed-ACK aggregation, RFC 9002 loss detection (packet and
time thresholds) with exponential-backoff PTO retransmission, RFC 9002 Reno
congestion control behind the pluggable ``QuicCongestionControl`` interface
(default ``QuicRenoCongestionControl``), send- and receive-side flow control
(``MAX_DATA`` / ``MAX_STREAM_DATA`` / ``MAX_STREAMS``), ``CONNECTION_CLOSE``.
Also included: 0-RTT session resumption (``takeSessionTicket`` /
``setSessionTicket``), connection migration with multiple CIDs
(``NEW_CONNECTION_ID`` / ``RETIRE_CONNECTION_ID`` plus path validation), server
RETRY address validation (``setRequireAddressValidation``), stateless reset, key
update (``updateKeys``), ``HANDSHAKE_DONE`` / ``NEW_TOKEN``.
Optional process-level interop against
``picoquicdemo`` is available via ``qtng_test_quic_picoquic`` (see
``3rdparty/README.md``). Not in this MVP: HTTP/3.

8.2.3 Http3Connection and Http3Stream (HTTP/3)
++++++++++++++++++++++++++++++++++++++++++++++

Header ``qtng/http3.h`` provides an HTTP/3 (RFC 9114) client/server skeleton on
top of the library's QUIC:

* ``Http3Connection`` — wraps a ``QuicConnection``, creates the unidirectional
  control stream and sends ``SETTINGS``; ``openStream`` / ``acceptStream``
  provide request/response streams.
* ``Http3Stream`` — sends and receives HTTP/3 frames (``DATA`` / ``HEADERS`` /
  ``SETTINGS`` / ``GOAWAY`` etc.) on a QUIC bidirectional stream.
* ``qpackEncodeHeaders`` / ``qpackDecodeHeaders`` — QPACK (RFC 9204) header
  encoding/decoding using the static table plus literals (no dynamic table).

Point ``QTNG_HTTP3_SERVER`` at an external HTTP/3 server (e.g. nghttpx / h2o /
quiche) to run the optional interop test (``qtng_test_http3_interop``).
Not included yet: QPACK dynamic table, a full server-side HTTP state machine,
and PUSH.

8.3 Kademlia / BitTorrent DHT (BEP-5)
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

``DhtNode`` (header ``qtng/kademlia.h``) implements a **BitTorrent DHT** node as
specified by `BEP-5 <http://www.bittorrent.org/beps/bep_0005.html>`_. Messages are
bencoded (see §7.2) and carried in **plain UDP datagrams** — not µTP. µTP (BEP-29)
is only used later for peer piece transfer, which is out of scope here.

The node speaks the four standard RPCs: ``ping``, ``find_node``, ``get_peers``,
and ``announce_peer``. Hot state lives in memory; durable state goes through the
pluggable ``DhtStore`` interface.

8.3.1 Concepts
++++++++++++++

**Node id / infohash.** Both are 20-byte SHA-1 digests represented by ``NodeId``.
Distance is bitwise XOR: ``d(a,b) = a XOR b``. Nodes that share a longer common
prefix are closer in the key space.

**Routing table.** Up to 160 k-buckets (``k = 8``). Bucket *i* holds contacts whose
XOR distance from the local id falls in that bit range. Contacts are refreshed on
successful RPC; when a full bucket sees a new contact, the least-recently-seen
node is pinged and replaced if unresponsive.

**Iterative lookup.** ``find_node`` / ``get_peers`` share an α-parallel search
(``α = 3``): query the closest known contacts, merge returned ``nodes`` /
``nodes6``, repeat until the closest set stabilizes, then return up to ``k``
contacts (and any ``values`` peers for ``get_peers``).

**Tokens.** ``get_peers`` responses include a short-lived token bound to the
requester's IP. ``announce_peer`` must present a valid token; qtng mints tokens as
``SHA1(secret || IP || time_slot)[:8]`` with a ~10 minute slot.

**Peers vs DHT nodes.** ``DhtNodeInfo`` is a DHT contact (id + UDP endpoint).
``DhtPeer`` is a torrent peer (IP + download port) returned by ``get_peers`` /
stored by ``announce_peer``.

Implementation constants (private): RPC timeout 3 s, peer TTL ~30 min,
token TTL ~10 min.

8.3.2 Compact encodings
+++++++++++++++++++++++

BEP-5 packs contacts into opaque byte strings inside bencode fields ``nodes``,
``nodes6``, and ``values``:

==================== ===========================================
Field                Layout per entry
==================== ===========================================
``nodes`` (IPv4)     20-byte id + 4-byte IP + 2-byte BE port (26)
``nodes6`` (IPv6)    20-byte id + 16-byte IP + 2-byte BE port (38)
``values`` peer v4   4-byte IP + 2-byte BE port (6)
``values`` peer v6   16-byte IP + 2-byte BE port (18)
==================== ===========================================

Helpers: ``encodeCompactNodes`` / ``decodeCompactNodes`` (and ``*6`` /
``*Peers`` variants).

8.3.3 NodeId
++++++++++++

.. class:: NodeId

    .. attribute:: static const int Size

        Always ``20``.

    .. method:: static NodeId random()
    .. method:: static NodeId fromBytes(const char *raw20, size_t size)
    .. method:: static NodeId fromBytes(const std::string &raw20)
    .. method:: static NodeId fromHex(const std::string &hex40)

    .. method:: bool isValid() const
    .. method:: std::string toBytes() const
    .. method:: std::string toHex() const

    .. method:: NodeId operator^(const NodeId &other) const
    .. method:: int commonPrefixLength(const NodeId &other) const
    .. method:: int bucketIndex(const NodeId &other) const

        ``bucketIndex`` is ``0..159`` relative to ``*this``, or ``-1`` if equal.

8.3.4 Contacts and peers
++++++++++++++++++++++++

.. class:: DhtEndpoint

    UDP ``HostAddress`` + port for a DHT node. ``isValid()`` requires a non-null
    address and non-zero port.

.. class:: DhtNodeInfo

    ``NodeId`` plus ``DhtEndpoint`` — a routing-table / ``find_node`` contact.

.. class:: DhtPeer

    Torrent peer address + port from ``get_peers`` / ``announce_peer``.

8.3.5 DhtStore
++++++++++++++

.. class:: DhtStore

    Abstract persistence. ``DhtNode`` loads on ``open()`` and saves routing /
    peer changes during maintenance and lookups.

    .. class:: DhtStore::StoredPeer

        ``DhtPeer peer`` and ``expireUnix`` (unix seconds; drop when ``<= now``).

    .. method:: virtual bool loadMeta(NodeId *id, std::string *tokenSecret) = 0
    .. method:: virtual bool saveMeta(const NodeId &id, const char *tokenSecret, size_t size) = 0
    .. method:: bool saveMeta(const NodeId &id, const std::string &tokenSecret)

        Local node id and secret used to mint announce tokens. ``loadMeta``
        returns false on first boot (nothing stored yet).

    .. method:: virtual std::vector<DhtNodeInfo> loadNodes() = 0
    .. method:: virtual bool saveNodes(const std::vector<DhtNodeInfo> &nodes) = 0

    .. method:: virtual std::vector<StoredPeer> loadPeers(const NodeId &infoHash) = 0
    .. method:: virtual bool putPeer(const NodeId &infoHash, const DhtPeer &peer, std::int64_t expireUnix) = 0
    .. method:: virtual bool removeExpiredPeers(std::int64_t nowUnix) = 0

    .. method:: virtual std::string errorString() const = 0

.. class:: MemoryDhtStore

    In-process maps. Used automatically when ``DhtNode::open()`` receives a null
    store. Suitable for tests and ephemeral nodes.

.. class:: LmdbDhtStore

    LMDB-backed store with named databases ``meta``, ``nodes``, and ``peers``.
    The constructor path uses ``LmdbBuilder`` with ``MDB_NOSUBDIR`` by default
    (typically a single file, not a directory).

    .. method:: explicit LmdbDhtStore(const std::string &dirPath)
    .. method:: bool isOpen() const

8.3.6 DhtNode
+++++++++++++

Coroutine-blocking API. ``open()`` binds UDP and starts background coroutines for
receive and periodic maintenance (peer expiry, bucket refresh via
``find_node(self)``). Call DHT methods from a coroutine context (same as other
qtng network APIs).

.. class:: DhtNode

    .. method:: explicit DhtNode(const NodeId &id = NodeId())

        If ``id`` is invalid, ``open()`` loads from the store or generates a
        random id and persists it.

    .. method:: bool open(std::uint16_t bindPort, std::shared_ptr<DhtStore> store = std::shared_ptr<DhtStore>(), HostAddress::NetworkLayerProtocol proto = HostAddress::IPv4Protocol)

        Bind UDP (``0`` = ephemeral). Null ``store`` creates a ``MemoryDhtStore``.
        Returns false on bind failure; see ``errorString()``.

    .. method:: void close()
    .. method:: bool isOpen() const

    .. method:: NodeId id() const
    .. method:: std::uint16_t localPort() const
    .. method:: std::shared_ptr<DhtStore> store() const

        Returns the store in use. When ``open()`` was called without an explicit
        store, this is the ``MemoryDhtStore`` created internally by the node.

    .. method:: bool bootstrap(const std::vector<DhtEndpoint> &seeds)

        Ping each seed, then iterative ``find_node(self)`` to populate the table.
        Returns true if the routing table is non-empty afterward.

    .. method:: std::vector<DhtNodeInfo> findNode(const NodeId &target)

        Iterative ``find_node``; up to ``k`` closest contacts.

    .. method:: std::vector<DhtPeer> getPeers(const NodeId &infoHash)

        Iterative ``get_peers``, merged with any locally stored peers for that
        infohash (deduplicated).

    .. method:: bool announcePeer(const NodeId &infoHash, std::uint16_t peerPort, const char *token, size_t tokenSize)
    .. method:: bool announcePeer(const NodeId &infoHash, std::uint16_t peerPort, const std::string &token = std::string())

        Announce ``peerPort`` for ``infoHash``. If ``token`` is empty, tokens are
        obtained via ``get_peers`` against closest nodes. Also stores a local peer
        entry for subsequent ``getPeers``.

    .. method:: int routingTableSize() const
    .. method:: std::string errorString() const

8.3.7 Example
+++++++++++++

Persistent node, bootstrap, and peer lookup::

    auto store = std::make_shared<qtng::LmdbDhtStore>("/var/lib/myapp/dht.mdb");
    qtng::DhtNode node;
    if (!node.open(6881, store)) {
        std::cerr << node.errorString() << std::endl;
        return 1;
    }

    std::vector<qtng::DhtEndpoint> seeds;
    seeds.push_back(qtng::DhtEndpoint(qtng::HostAddress("87.98.162.88"), 6881));
    node.bootstrap(seeds);

    qtng::NodeId info = qtng::NodeId::fromHex("0123456789abcdef0123456789abcdef01234567");
    std::vector<qtng::DhtPeer> peers = node.getPeers(info);
    node.announcePeer(info, /*torrent listen port*/ 51413);

Two local nodes (tests)::

    qtng::DhtNode a, b;
    a.open(0);
    b.open(0);
    std::vector<qtng::DhtEndpoint> seeds;
    seeds.push_back(qtng::DhtEndpoint(qtng::HostAddress::LocalHost, b.localPort()));
    a.bootstrap(seeds);
    auto contacts = a.findNode(b.id());

8.3.8 Scope and non-goals
+++++++++++++++++++++++++

This module does **not** implement:

* BitTorrent peer wire or piece download (see §8.4 ``TorrentSession``)
* BEP-32 IPv6 DHT extensions in full (basic ``nodes6`` / IPv6 bind are supported)
* BEP-44 / BEP-46 mutable DHT storage

µTP lives in §8.2.1 (``UtpSocket``). Peer discovery from this module feeds §8.4.

8.4 BitTorrent download stack
-----------------------------

``TorrentSession`` / ``TorrentHandle`` / ``TorrentMeta`` / ``MagnetLink`` (header
``qtng/bt.h``, implementation ``src/bt.cpp``) provide a **core BitTorrent download
stack** for network programs: load a ``.torrent`` or magnet URI, discover peers,
transfer pieces over the peer wire protocol, verify SHA-1, and write files.
Enable with ``-DQTNG_WITH_BT=ON`` (off by default; defines ``QTNG_NO_BT`` when disabled).

The stack **reuses** existing qtng building blocks and does not reimplement them:

* §7.2 ``Bencode`` for ``.torrent`` / tracker bodies / extension payloads
* §8.3 ``DhtNode`` for ``get_peers`` / ``announce_peer`` (enabled by default;
  pass a ``shared_ptr<DhtNode>`` to the constructor or ``setDhtNode()`` to share one node;
  trackerless magnets rely on DHT)
* §8.2.1 ``UtpSocket`` plus TCP ``Socket``, both exposed as ``SocketLike``, for peer
  transport (µTP preferred on outbound, TCP fallback; inbound listen on both when possible)
* ``HttpSession`` for HTTP(S) trackers; UDP trackers follow BEP-15
* ``MessageDigest::Sha1`` for infohash and piece hashes
* ``InfoHash`` is a typedef of ``NodeId`` (20-byte SHA-1)

**Magnet links (BEP-9).** ``MagnetLink::parse`` accepts v1 magnets
(``xt=urn:btih:`` with 40-char hex or 32-char base32 infohash, optional ``dn`` /
``tr`` / ``x.pe``). ``TorrentSession::addMagnet`` / ``addMagnetUri`` join the swarm
with the infohash, then fetch the info dictionary via BEP-10 extension handshake +
BEP-9 ``ut_metadata`` before opening storage. ``TorrentStats::Metadata`` covers that
phase. BitTorrent v2 magnets (``urn:btmh``) are not supported yet.

First-phase scope includes multi-file torrents, rarest-first picking, a simple
endgame, and magnet metadata exchange. Not included yet: MSE encryption, PEX,
webseeds, or BitTorrent v2.

**On-demand reads.** ``TorrentHandle::hasPiece`` / ``prioritizePieces`` /
``waitPiece`` / ``readFile`` let a VFS pull pieces by offset from a coroutine:
the picker prefers higher-priority pieces, and ``waitPiece`` wakes after
``commitPiece``. Call these APIs only from a coroutine.

Example::

    auto dht = std::make_shared<qtng::DhtNode>();
    qtng::TorrentSession session(dht);  // or default ctor + session.setDhtNode(dht)
    session.setDownloadDir("/tmp/downloads");
    session.setDhtEnabled(true);
    session.setUtpEnabled(true);
    qtng::TorrentHandle h = session.addMagnetUri(
        "magnet:?xt=urn:btih:0123456789abcdef0123456789abcdef01234567");
    // or: session.addTorrentFile("ubuntu.torrent");
    session.start();
    h.wait();  // coroutine-blocking until finished or error

    qtng::TorrentStats st = h.stats();
    // st.progress(), st.peersConnected(), st.state(), ...

A Qt Widgets demo lives under ``examples/btclient/`` (accepts ``.torrent`` paths or
magnet URIs).

8.5 SSH protocol
----------------

``SshServer`` / ``SshClient`` / ``SshChannel`` (header ``qtng/ssh.h``, implementation
``src/ssh.cpp``) provide an SSH protocol implementation for hosting interactive
terminal applications and for connecting to SSH servers. Enable with
``-DQTNG_WITH_SSH=ON`` (off by default; defines ``QTNG_NO_SSH`` when disabled and
is forced off without crypto).

The **server** side hosts interactive "session" channels. Unlike a full ``sshd``
it does not fork/exec a shell: an ``SshApplication`` callback receives the
terminal byte stream plus resize/signal notifications, so a TUI runs in-process.

* ``SshServer`` — a ``BaseStreamServer`` subclass. Configure the host key with
  ``setHostKey()``, authentication with ``setAuthenticator()`` (password and/or
  public key), the interactive application with ``setApplication()``, an optional
  ``SSH_MSG_USERAUTH_BANNER`` with ``setBanner()``, and the auth-phase limits with
  ``setMaxAuthTries()`` / ``setLoginTimeout()``.
  ``processRequest(shared_ptr<SocketLike>)`` is public: the accept loop from
  ``serveForever()`` / ``start()`` calls it, and callers may also feed an
  already-connected ``SocketLike`` (KCP, Noise, DataChannel, TLS, ...) to host
  SSH over an arbitrary transport.
* ``SshChannel`` — one session channel. ``send()`` / ``recv()`` / ``sendall()`` /
  ``recvall()`` carry the terminal byte stream with the same overload set as
  ``Socket`` / ``QuicStream`` (``char*`` and ``std::string``);
  ``sendStderr()`` / ``recvStderr()`` / ``sendallStderr()`` / ``recvallStderr()``
  carry ``SSH_MSG_CHANNEL_EXTENDED_DATA`` type 1. Client channel requests:
  ``requestPty()`` / ``requestShell()`` / ``requestExec()`` /
  ``requestSubsystem()`` / ``setEnv()`` / ``requestWindowChange()`` /
  ``sendSignal()``. ``requestWindowChange()`` and ``sendSignal()`` send
  ``want_reply=false`` (RFC 4254 §6.7 / §6.9). ``sendExitStatus()`` reports the session exit status;
  ``hasExitStatus()`` / ``exitStatus()`` observe a peer ``exit-status``.
  The server sends ``exit-status`` 0 automatically when
  ``SshApplication::run()`` returns.
* ``SshChannelCallback`` — resize / signal / close / stderr / exit-status /
  exit-signal notifications from the connection read loop (install via
  ``SshChannel::setCallback()``).
* ``SshAuthenticator`` — ``checkPassword()`` and/or ``checkPublicKey()`` (the raw
  SSH key blob, e.g. ``"ssh-rsa" || e || n`` or ``"ssh-ed25519" || key``).

The **client** side is a protocol client (not a TUI): ``SshClient::connect(host,
port)`` / ``connect(HostAddress, port)`` open a TCP connection; alternatively
``connect(shared_ptr<SocketLike>)`` takes over an already-connected
``SocketLike`` (KCP, Noise, DataChannel, TLS, ...). Version exchange follows
RFC 4253 §5.1: peer identification ``SSH-2.0-...`` and the compatibility form
``SSH-1.99-...`` both negotiate SSH protocol 2 (``SSH-1.x`` alone is rejected).
``SshHostKeyVerifier`` performs known_hosts-style host-key verification,
``authenticate()`` tries the ``password`` method and, on failure, falls back to
``keyboard-interactive`` when the server offers it (RFC 4256),
``authenticateWithPublicKey()`` logs in with an RSA or Ed25519 key, and
``openSessionChannel()`` returns a session channel (no second
``SERVICE_REQUEST`` after a successful userauth). Transport options:
``setServerAliveInterval()`` / ``setServerAliveCountMax()`` (OpenSSH-style
``keepalive@openssh.com``), ``setRekeyLimit(bytes, intervalSeconds)`` (``0``
disables that trigger), and ``setCompression(true)`` to offer
``zlib@openssh.com`` (delayed until after userauth).

Negotiated algorithms prefer modern defaults while keeping older peers working:
``curve25519-sha256`` KEX (with ``ext-info-c`` / ``kex-strict-*`` signals),
host keys ``ssh-ed25519`` then RSA SHA-2, ciphers
``chacha20-poly1305@openssh.com`` then AES-GCM then AES-CTR, and
``hmac-sha2-256-etm@openssh.com`` / ``hmac-sha2-256`` / ``hmac-sha1`` MACs
(ignored for AEAD ciphers). Non-goals of this implementation: mux /
ControlPersist, hostname canonicalize, and port forwarding.

A runnable example lives under ``examples/ssh-bbs/`` — a BBS-style server-side
terminal application over SSH that exercises PTY allocation, window-change
resizing and signal delivery::

    SshServer server(HostAddress::Any, 2222);
    server.setHostKey(hostKey);                        // PrivateKey
    server.setAuthenticator(std::make_shared<DemoAuthenticator>());
    server.setApplication(std::make_shared<BbsApplication>());
    server.setBanner("Welcome to the qtng SSH BBS.\r\n");
    server.setMaxAuthTries(3);
    server.setLoginTimeout(60.0f);
    server.serveForever();                             // coroutine-blocking


9. NAT Traversal: STUN / TURN / mDNS
------------------------------------

This chapter covers three UDP protocols for NAT traversal and local service
discovery. All of them are always built (no CMake switch) and follow the same
coroutine model as the rest of qtng: each peer runs a background ``recvLoop``
coroutine and request/reply matching uses transaction-id waiters.

* **STUN** (RFC 8489) — ``StunClient`` discovers the server-reflexive
  (NAT-mapped) address of the local socket; ``StunServer`` answers Binding
  requests with ``XOR-MAPPED-ADDRESS``.
* **TURN** (RFC 8656) — ``TurnClient`` allocates a relay on ``TurnServer`` and
  exchanges datagrams with arbitrary peers through it, which also works behind
  symmetric NATs. Authentication uses long-term credentials
  (``MD5(username:realm:password)``), and per-peer permissions plus channel
  bindings reduce the per-packet overhead.
* **mDNS** (RFC 6762/6763) — ``MdnsBrowser`` browses ``.local`` service
  instances and resolves host names over the 224.0.0.251 / ff02::fb multicast
  groups; ``MdnsResponder`` registers local services and host records and
  answers queries.

Headers: ``qtng/stun.h``, ``qtng/turn.h``, ``qtng/mdns.h``. The message-level
codec (``StunMessage``, the DNS codec) lives in the private headers
``qtng/private/stun_p.h`` / ``qtng/private/turn_p.h`` / ``qtng/private/mdns_p.h``
and is validated against the RFC 5769 test vectors.

9.1 STUN
^^^^^^^^

``StunClient`` binds an ephemeral UDP socket (``open()``) and sends Binding
requests with ``query()``::

    StunServer server;                    // run the server side
    if (server.open(HostAddress::AnyIPv4, 3478)) {
        // ... serve in the background recvLoop ...
    }

    StunClient client;
    client.open();
    StunClientInfo info = client.query("stun.example.com", 3478, 3.0f);
    if (info.ok()) {
        ngDebug() << "mapped address:" << info.mappedAddress()
                  << "port:" << info.mappedPort() << "rtt:" << info.rtt();
    }

``StunServer`` replies to Binding requests with the source address XOR-encoded
in ``XOR-MAPPED-ADDRESS`` (RFC 8489 §15.2); non-Binding requests receive a 400
error response. The server also exposes ``localPort()`` for tests that bind port
0 (ephemeral).

9.2 TURN
^^^^^^^^

The TURN server allocates one relay UDP socket per client 5-tuple and runs a
forwarding coroutine for each allocation: datagrams from permitted peers are
delivered to the client either as ``DATA`` indications or as ``ChannelData``
frames when the client bound a channel to the peer.

Client example::

    TurnServer server;                    // server side
    server.open(HostAddress::AnyIPv4, 3478, "qtng",
                [](const std::string &user, const std::string &) {
                    return user == "alice" ? std::string("secret") : std::string();
                });

    TurnClient client;
    if (client.open("turn.example.com", 3478, "alice", "secret", 5.0f)) {
        HostAddress peer("192.0.2.7");
        client.sendTo(peer, 5000, "hello via relay");
        // or client.sendIndication(peer, 5000, "...");  // Send indication path
        HostAddress from;
        std::uint16_t fromPort = 0;
        std::string data = client.recvFrom(&from, &fromPort, 5.0f);
    }

* ``open()`` performs Allocate and handles the 401 long-term-credential
  challenge (realm/nonce) automatically. Empty username/password means "no
  authentication" and requires a server opened without an auth callback.
* ``sendTo()`` creates the permission and binds a channel on first use, then
  relays via ``ChannelData``. ``sendIndication()`` always uses Send indications.
* ``permit()`` creates a CreatePermission for a peer address; the peer's return
  traffic is only delivered once the receiving client holds a permission for
  the sender's address (RFC 8656 §9).
* ``refresh()`` renews the allocation; ``setDefaultLifetime()`` on the server
  controls the granted lifetime. Expired allocations are reaped by a
  maintenance coroutine.

9.3 mDNS
^^^^^^^^

``MdnsResponder`` registers service instances and host records; ``MdnsBrowser``
discovers them. For deterministic tests both sides can run on loopback with
directed unicast queries via ``MdnsBrowser::setServer()``; without it queries go
to the multicast group (224.0.0.251 for IPv4).::

    MdnsResponder responder;
    responder.open(HostAddress::AnyIPv4, 5353);
    responder.setHostName("printer.local");
    responder.registerHost("printer.local", { HostAddress("192.168.1.5") });
    responder.registerService("MyPrinter", "_http._tcp.local", 8080,
                              { { "path", "/print" } });

    MdnsBrowser browser;
    browser.open();  // binds 5353 and joins the multicast group
    std::vector<MdnsService> services = browser.browse("_http._tcp.local", 3.0f);
    for (const MdnsService &svc : services) {
        ngDebug() << svc.instance << svc.host << svc.port << svc.txt["path"];
    }
    std::vector<HostAddress> addrs = browser.lookup("printer.local", 3.0f);

A PTR query is answered with the PTR records plus the corresponding SRV, TXT and
A/AAAA records packed in the same response (RFC 6762 additional records), so one
``browse()`` round-trip yields instance, port, TXT attributes and addresses.
``resolve()`` re-queries A/AAAA for the SRV target when needed.


10. Buffer Utilities
--------------------

qtng ships two byte buffers for network code, both in namespace ``qtng::utils``.
They serve different needs.

10.1 ByteBuffer (cursor-based, for stream decoders)
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

``ByteBuffer`` (in ``qtng/utils/string_utils.h``) is a cursor-based byte buffer
for stream decoders that need to "peek" a region without consuming it, then
consume a prefix later. Consuming a prefix only advances a read offset (O(1)); a
compact (which moves the unconsumed window to the front) runs lazily, only when
the consumed prefix has grown past a threshold, so the amortized cost is O(1)
per byte. It is the "least-move" form used by e.g. an SSH frame buffer.

.. code-block:: c++

    qtng::utils::ByteBuffer buf(4096);
    buf.append("hello", 5);
    buf.consume(2);
    char out[4];
    buf.read(0, out, 3);   // peek without consuming
    std::size_t avail = buf.available();

10.2 SliceRingBuffer (double-mapped byte deque)
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

``SliceRingBuffer`` (in ``qtng/utils/slice_ring_buffer.h``) is a byte-level
double-ended queue backed by a virtual-memory double mapping: two adjacent
virtual regions each map the same physical page, so the live data window is
always CONTIGUOUS in virtual address space no matter how far the ring has
wrapped. It is the complement of ``ByteBuffer``: it keeps a deque of bytes and
hands out a single contiguous slice via ``data()``, making it a natural fit for
zero-copy feeding of an fd (``writev``/``readv``) and for decoders that want a
whole frame as one memory block. ``push_front``/``push_back`` grow the mapping
automatically.

.. code-block:: c++

    qtng::utils::SliceRingBuffer rb(4096);
    rb.push_back("hello", 5);
    rb.push_front(">>", 2);
    // data() is one contiguous region of size() bytes, even after pushes that
    // made the ring wrap physically.
    const char *p = rb.data();
    std::size_t n = rb.size();
    // feed to an fd without any copy:
    // write(fd, p, n);
    rb.pop_front(3);
    rb.push_back('!');

Key members:

* ``size()`` -- number of live bytes.
* ``data()`` -- pointer to the head of the live window; the first ``size()``
  bytes are one contiguous region.
* ``capacity()`` -- mapped physical capacity (rounded down to a page).
* ``push_back(data, n)`` / ``push_front(data, n)`` -- append/prepend, growing
  the mapping automatically.
* ``pop_front(n)`` / ``pop_back(n)`` -- drop from either end (clamped).
* ``clear()`` -- discard all bytes, retaining the mapping.
* Aliases ``append``/``prepend``/``consume`` mirror ``ByteBuffer``'s
  stream-decoder vocabulary.

The class is movable but not copyable, and is not thread-safe (single-threaded
use, like ``ByteBuffer``). Growth rehoming and the aliasing-safe recenter are
internal; the public interface is stable.


11. Value Types
---------------

``qtng::String`` and ``qtng::ByteArray`` (in ``qtng/types/string.h`` and
``qtng/types/bytes.h``) are implicitly
shared value types: copying one only bumps an atomic reference count, and the
content is immutable (there is no ``detach()`` and no writable ``operator[]``).
Build strings incrementally with ``StringBuilder``; join a fixed set of pieces
with ``operator+``, which materializes in a single allocation.

The two share the same storage layout but not their semantics:

* ``String`` is **text**; ``ByteArray`` is **bytes**, and there is no implicit
  conversion in either direction. The explicit conversions are
  ``String::fromUtf8(const ByteArray &)`` and ``String::toUtf8()``. Because
  ``String`` is stored as UTF-8 these do not transcode or validate the bytes:
  the content is reinterpreted byte-for-byte, and for content longer than the
  inline capacity the two handles share one block (O(1), no copy).
* ``String::size()``, ``length()``, ``count()``, every index and every slicing
  length count **UTF-8 code points**, like ``QString``.
  ``String("héllo").size()`` is 5. Use ``byteSize()`` for the number of bytes
  (what ``data()``/``toUtf8String()``/serialization need). Malformed UTF-8 is
  tolerated: an invalid or truncated sequence counts as one code point, so
  ``size() <= byteSize()`` always holds and nothing reads past the end.
* ``ByteArray`` methods are byte-oriented, like ``QByteArray``.

Both are directly serializable with ``MsgPackStream``: ``operator<<``/``operator>>``
write and read a ``String`` as a MessagePack **str** and a ``ByteArray`` as
**bin**, so the wire type is decided by the C++ type instead of being guessed
from a bare ``std::string``. The operators are declared in the type headers
(include ``qtng/types/string.h`` or ``qtng/types/bytes.h``) and use
``byteSize()``, so embedded ``'\0'`` and non-ASCII survive a round-trip.

Neither guarantees NUL termination, and neither has ``c_str()``; the content may
contain ``'\0'``, so only ``size()``/``byteSize()`` define the length.

All value types also stream to ``std::ostream``, so the qtng logging helpers
accept them directly:

.. code-block:: c++

    qtng::String name = "qtng";
    qtng::Vector<int> ids{2, 1};
    ngDebug() << "name:" << name << "ids:" << ids;

``String``, ``ByteArray`` and ``StringBuilder`` write their bytes as-is (no
quoting or escaping, like ``std::string``). The sequence containers print as
``[a, b]``, sets as ``{a, b}`` and maps as ``{key: value, ...}``; each element
is formatted with its own ``operator<<``, so nested values work. ``StringConcat``
(the type of ``a + b``) materializes and prints as a ``String``, and
``CaseSensitivity`` / ``CodecError`` / ``CodecStatus`` print their enumerator
names. The operators are defined in the type headers, so including the type is
all it takes.

The **logging helpers** also accept **STL containers**, formatted with the same
brackets as the qtng ones: ``std::vector``/``std::list``/``std::deque``/
``std::array`` as ``[a, b]``, ``std::set``/``std::unordered_set`` as
``{a, b}``, and ``std::map``/``std::unordered_map`` as
``{key: value, ...}``. Elements are formatted recursively, so a
``std::map<std::string, std::vector<int>>`` prints as ``{a: [1, 2]}``.
``StringList`` needs no special case: it is a sequence like any other and
prints as ``[a, b, c]``.

.. code-block:: c++

    qtng::StringList args{"a", "b", "c"};
    ngDebug() << "args:" << args;                        // args: [a, b, c]
    ngDebug() << std::map<std::string, int>{{"a", 1}};   // {a: 1}

This lives in ``qtng/utils/logging.h`` (inside ``LogStream``) rather than in an
``operator<<``: an operator for a ``std`` type would have to be declared in
namespace ``std``, which is not allowed. The consequence is that STL containers
work only through ``ngDebug()`` and the other logging helpers; a bare
``std::ostream`` still rejects them.

.. code-block:: c++

    qtng::String s = "héllo";                        // 5 code points, 6 bytes
    s.size();                                        // 5
    s.byteSize();                                    // 6
    s.toUpper();                                     // "HÉLLO"
    s.contains("é");                                 // true
    s.indexOf("llo");                                // 2 (code point index)
    qtng::StringList parts = s.split('l');           // ["hé", "", "o"]
    qtng::String joined = parts.join("-");           // "hé--o"

String API highlights (all non-mutating, each returns a new String):

* Length and elements: ``size()``/``length()``/``count()``, ``byteSize()``,
  ``at()``/``operator[]``/``front()``/``back()`` (a code point value; out of
  range yields 0), ``constData()``.
* Slicing: ``left()``, ``right()``, ``mid()``, ``sliced()``, ``chopped()``.
* Search: ``indexOf()``/``lastIndexOf()`` (return a code point index or
  ``String::npos``), ``contains()``, ``startsWith()``, ``endsWith()``,
  ``count(needle)``/``count(char)``.
* Transforms: ``trimmed()``, ``simplified()``, ``toLower()``, ``toUpper()``
  (ASCII, Latin-1, Greek and Cyrillic), ``replaced()``, ``repeated()``.
* Split and join: ``split()`` returning a ``StringList``, and its member
  ``join()``.
* Numbers: ``String::number()`` and ``toInt()``/``toUInt()``/``toLongLong()``/
  ``toULongLong()``/``toDouble()``/``toFloat()``, each with an optional
  ``bool *ok``.
* Bytes: ``String::fromUtf8(ba)`` and ``toUtf8()`` -- explicit, zero-copy
  reinterpretation of the UTF-8 bytes as a ``ByteArray`` and back (no
  transcoding, no validation; long content shares one block).
* Charset conversion: ``fromEncoded`` / ``toEncoded`` (and thin wrappers
  ``fromGbk`` / ``toGbk``, ``fromLatin1`` / ``toLatin1``,
  ``fromLocal8Bit`` / ``toLocal8Bit``) convert through the OS -- ``iconv``
  resolved at runtime on Linux/BSD, the system ``libiconv`` on macOS, and
  Win32 code pages on Windows. There are no built-in mapping tables. These
  APIs write into an out-parameter and return a ``CodecStatus``
  (``Ok``, ``Unavailable``, ``UnknownEncoding``, ``InvalidInput``); they never
  throw. ``CodecError`` selects Python-style handling of illegal sequences
  (``Strict``, ``Ignore``, ``Replace``, ``BackslashReplace``,
  ``XmlCharRefReplace``). Declared in ``qtng/types/text_codec.h``.
* Ordering: ``==``, ``!=``, ``<``, ``<=``, ``>``, ``>=``.
* Case sensitivity: ``compare()``, ``contains(needle, cs)`` and
  ``replaced(before, after, cs)`` take a ``CaseSensitivity``
  (``CaseSensitive`` / ``CaseInsensitive``). Folding is 1:1 and covers ASCII,
  Latin-1, Greek and Cyrillic.

``StringList`` is ``Vector<String>`` plus the ``QStringList`` vocabulary that is
not container generic: ``join()`` (``String`` or ``char`` separator), ``filter()``,
``sort(cs)``, ``replaceInStrings(before, after, cs)``, ``removeDuplicates()``
(returns the number removed; it sorts and then drops adjacent duplicates, so the
surviving elements are reordered), and the case-insensitive overloads of
``contains()`` / ``indexOf()`` / ``lastIndexOf()``. Being a ``Vector<String>``,
it streams and logs as a sequence (``[a, b]``). The container-generic methods
(``isEmpty`` / ``first`` / ``last`` / ``value`` / ``takeFirst`` / ``removeAll`` …)
are inherited from ``Vector``, and "not found" is ``npos`` (``size_type(-1)``),
not Qt's ``int -1``.

COW containers
^^^^^^^^^^^^^^

``qtng::Vector``, ``Deque``, ``List``, ``Map``, ``Set``, ``UnorderedMap`` and
``UnorderedSet`` (in ``qtng/types/containers.h``) are implicitly shared wrappers around the
matching STL containers: a copy only bumps an atomic reference count, and the first write
detaches a private copy. On top of the STL intersection they expose the Qt container
vocabulary:

* ``isEmpty()`` -- the Qt spelling of ``empty()``.
* Sequence containers (``Vector`` / ``Deque`` / ``List``): ``removeAll()``,
  ``removeOne()``, ``removeFirst()``/``removeLast()``, ``takeFirst()``/``takeLast()``,
  ``prepend()``/``append()``, ``contains()``/``count()``, ``indexOf()``/``lastIndexOf()``
  (return an index or ``npos``), ``first()``/``last()``, ``startsWith()``/``endsWith()``,
  ``removeIf()``, ``fill()``, plus reverse iteration (``rbegin()``/``rend()``).
* ``Vector`` and ``Deque`` additionally offer the index-based ``removeAt()`` /
  ``takeAt()`` / ``insert(i, v)`` / ``replace()`` / ``value()`` / ``swapItemsAt()`` /
  ``move()``; ``Vector`` also has ``squeeze()``. ``List`` deliberately omits them:
  ``std::list`` has no random access, so those would be O(n) traps dressed up as O(1)
  calls.
* ``Map`` / ``UnorderedMap``: ``remove()``, ``take()``, ``value()``, ``keys()``,
  ``values()``, ``key()``, ``insert(k, v)`` (overwrites an existing key), ``unite()``,
  ``removeIf()``. The ordered ``Map`` also has ``firstKey()``/``lastKey()``/``first()``/
  ``last()``.
* ``Set`` / ``UnorderedSet``: ``remove()``, ``removeIf()``, ``unite()``, ``intersect()``,
  ``subtract()`` and ``values()``.

The COW rule applies to every one of them: the const overloads (``indexOf``,
``contains``, ``count``, ``value``, ``keys``, ``values``, every read-only ``first()`` /
``last()``, ...) read through a const reference and never detach, while the mutating
overloads detach first. "Not found" is ``npos`` (``size_type(-1)``), not Qt's integer
``-1``. Out-of-range indices and missing keys are always defined -- a sentinel such as
``T()`` or a no-op -- never undefined behaviour. ``Map::firstKey()``/``lastKey()``/
``first()``/``last()`` require a non-empty map.

JSON
^^^^

``qtng/types/json.h`` provides Qt-style JSON: ``JsonValue`` (an immutable variant
holding null, bool, double, string, array or object), ``JsonArray`` (a
``Vector<JsonValue>``) and ``JsonObject`` (a ``Map<String, JsonValue>``), plus
``JsonDocument`` for parsing and serializing, and ``JsonParseError`` for
diagnostics. The API mirrors ``QJsonValue`` / ``QJsonArray`` / ``QJsonObject`` /
``QJsonDocument`` so Qt-facing code ports mechanically; the one widening is that
a document may hold any JSON value at the top level (``isArray()``/``isObject()``
still answer only for those two).

.. code-block:: c++

    qtng::JsonObject object;
    object.insert("name", qtng::JsonValue("qtng"));
    object.insert("version", qtng::JsonValue(1));          // exact integer
    object.insert("nested", qtng::JsonValue(qtng::JsonArray{qtng::JsonValue(true)}));

    qtng::JsonDocument doc(object);
    qtng::String compact = doc.toJson(qtng::JsonDocument::Compact);
    qtng::String indented = doc.toJson(qtng::JsonDocument::Indented);

    qtng::JsonParseError error;
    qtng::JsonDocument parsed = qtng::JsonDocument::fromJson(compact, &error);
    if (error.error != qtng::JsonParseError::NoError) {
        // error.error is the enum, error.offset the byte position
    }

``JsonValue`` is an **immutable snapshot**: constructing one copies its input into a
shared, never-mutated value, so mutating the original ``JsonArray``/``JsonObject``
afterwards cannot change what the value sees. Accessors never throw: a type
mismatch or a missing key/index returns the supplied default (or a null value).

Decisions the implementation and the tests are written against:

* **Grammar**: strict RFC 8259. No comments, trailing commas, single quotes,
  ``NaN``/``Infinity``, BOM, or bare control characters in strings; only
  whitespace may follow the top-level value.
* **Object keys**: ordered (byte-wise), duplicate keys keep the last value.
* **Numbers**: an integer literal that fits ``std::int64_t`` is stored exactly and
  printed exactly; anything with a fraction/exponent, or an integer outside that
  range, is stored as a ``double``. Serialization uses the shortest decimal that
  reads back as the same bit pattern (``-0.0`` is preserved); a non-finite double
  is written as ``null``. Parsing and formatting do not consult ``LC_NUMERIC``.
  ``operator==`` compares an integer with a double in the integer domain, so values
  above 2^53 are not declared equal just because a double rounds them together.
* **Strings**: content must be valid UTF-8; raw control characters and unpaired
  UTF-16 surrogates (``\uD800``-``\uDFFF``) are rejected. Non-ASCII is emitted as
  raw UTF-8; ``/`` is not escaped.
* **Limits**: nesting depth defaults to 512 (``DeepNesting`` instead of a stack
  overflow) and the input size to 64 MiB (``DocumentTooLarge``). Both are
  per-call parameters.
* **Offsets**: ``JsonParseError::offset`` is a 0-based **byte** offset in the
  ``String::byteSize()`` coordinate system, or -1 for ``NoError``.

``JsonParseError::ParseError`` and its trigger conditions:

* ``MissingObject`` -- an object key is missing or is not a string.
* ``UnterminatedObject`` -- end of input while inside an object.
* ``UnterminatedArray`` -- end of input while inside an array.
* ``MissingNameSeparator`` -- no ``:`` after an object key.
* ``MissingValueSeparator`` -- no ``,`` (or closing bracket) after a member/element.
* ``IllegalValue`` -- a value was expected but the byte cannot start one (this includes
  an empty or whitespace-only document).
* ``IllegalNumber`` -- malformed number (leading zero, missing digits, overflow).
* ``TerminationByNumber`` -- a number followed by a character that cannot follow it.
* ``IllegalEscapeSequence`` -- unknown escape or a non-hex ``\u`` digit.
* ``IllegalUTF8String`` -- bad UTF-8, a raw control character, or an unpaired surrogate.
* ``UnterminatedString`` -- end of input inside a string.
* ``DeepNesting`` -- nesting past the depth limit.
* ``DocumentTooLarge`` -- input longer than the size limit.
* ``GarbageAtEnd`` -- non-whitespace text after the top-level value.

The module is compiled unless ``-DQTNG_WITH_TYPES=OFF`` is passed. With the switch
off, ``qtng::types`` (``String``, ``ByteArray``, the containers and JSON) is not
built, not installed, and not included by ``<qtng.h>``; the rest of qtng is
unaffected and consumers see ``QTNG_NO_TYPES``. The unit tests are
``tests/test_json.cpp`` (run through ctest as ``qtng_test_json``), cross-checked
against 2000 structural fingerprints generated offline by Python's ``json``
module. Passing ``-DQTNG_JSON_TESTSUITE_DIR=<extracted nst/JSONTestSuite>`` adds
the RFC 8259 conformance corpus: every ``y_`` case must parse and round-trip,
every ``n_`` case must be rejected, and the ``i_`` cases (implementation
defined) are skipped. The corpus is not vendored, and without the option the case
reports itself as skipped. A clang-only libFuzzer harness is available with
``-DQTNG_BUILD_FUZZERS=ON``.
