qtng 参考文档
====================

1. 使用协程
-----------

1.1 基础与示例
^^^^^^^^^^^^^^

协程是轻量级线程。在其他编程语言中，也被称为 *fiber* 、 *goroutine* 、 *greenlet* 等。协程拥有独立的栈空间，可以手动切换（yield）到其他协程。

.. code-block:: c++
    :caption: 示例 1: 在两个协程间进行切换

    // 警告: yield() 通常不直接使用, 这里只是为了展示协程的切换
    #include <qtng.h>
    
    
    using namespace qtng;
    
    class MyCoroutine: public BaseCoroutine {
    public:
        MyCoroutine()
        :BaseCoroutine(nullptr) {
            // 保存协程上下文
            old = BaseCoroutine::current();
        }
        void run() {
            ngDebug() << "我的协程在这里";
            // 切换回主协程
            old->yield();
        }
    private:
        BaseCoroutine *old;
    };
    
    int main() {
        // 一旦创建了一个新的协程，主线程就会隐式地转换为主协程。
        MyCoroutine m;
        ngDebug() << "主协程在这里";
        // 切换到新的协程，yield（）函数返回直到切换回来。
        m.yield();
        ngDebug() << "返回主协程";
        return 0;
    }

上述示例中，我们首先定义继承自``BaseCoroutine``的``MyCoroutine``，并重写其``run()``成员函数。程序输出：

.. code-block:: text
    :caption: 示例1的输出

    主协程在这里
    我的协程在这里
    返回主协程
``BaseCoroutine::raise()`` 与 ``BaseCoroutine::yield()`` 类似，但会向目标协程发送``CoroutineException``异常。

实际开发中更常用的是``Coroutine::start()``和``Coroutine::kill()``。qtng 将协程功能分为``BaseCoroutine``和``Coroutine``两个类：

- ``BaseCoroutine``：提供基础切换功能
- ``Coroutine``：通过事件循环协程实现调度

示例2:展示两个协程交替执行

.. code-block:: c++
    :caption: 示例 2: 两个协程交替运行.
    
    #include "qtng.h"
    
    using namespace qtng;
    
    struct MyCoroutine: public Coroutine {
        MyCoroutine(const std::string &name)
            : name(name) {}
        void run() override {
            for (int i = 0; i < 3; ++i) {
                ngDebug() << name << i;
                // 进入事件循环，将在100 ms后切换回来。详情参见1.7.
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
        // 切换回主协程
        coroutine1.join();
        // 切换到第二个协程来完成它
        coroutine2.join();
        return 0;
    }

输出结果：

.. code-block:: text
    :caption: 示例2的输出
    
    "coroutine1" 0
    "coroutine2" 0
    "coroutine1" 1
    "coroutine2" 1
    "coroutine1" 2
    "coroutine2" 2

1.2 启动协程
^^^^^^^^^^^^

.. note:: 

    使用 ``CoroutineGroup::spawn()`` 或 ``CoroutineGroup::spawnWithName()`` 来启动和管理新协程。

有多种方式可以启动新协程：

* 继承 ``Coroutine`` 并重写 ``Coroutine::run()`` 函数，该函数将在新协程中运行。
        
.. code-block:: c++
    :caption: 示例3: 启动协程的第一种方法
    
    class MyCoroutine: public Coroutine {
    public:
        virtual void run() override {
            // 在新协程中运行
        }
    };
    
    void start() {
        MyCoroutine coroutine;
        coroutine.join();
    }
    
* 将函数传递给 ``Coroutine::spawn()`` 函数，该函数会返回新协程。传递的函数将在新协程中被调用。

.. code-block:: c++
    :caption: 示例4: 启动协程的第二种方法
    
    void sendMessage() {
        // 在新协程中运行
    }
    Coroutine *coroutine = Corotuine::spawn(sendMessage);
    
* ``Coroutine::spawn()`` 接受 ``std::function<void()>`` 函数对象，因此也支持 C++11 lambda 表达式。

.. code-block:: c++
    :caption: 示例5: 启动协程的第三种方法
    
    std::shared_ptr<Event> event = std::make_shared<Event>();
    std::shared_ptr<Coroutine> coroutine(Coroutine::spawn([event]{
        // 在新协程中运行
    }));
    // 必须用 shared_ptr / CoroutineGroup 托管；丢弃裸指针会泄漏协程栈。
    coroutine->join();
    
.. note::

    捕获的对象必须在协程启动后继续存在。更多细节参考《最佳实践》。

.. method:: Deferred<BaseCoroutine*> BaseCoroutine::started`

和

.. method:: Deferred<BaseCoroutine*> BaseCoroutine::finished


1.3 操作协程
^^^^^^^^^^^^^^^^^^^^^^

最常用的函数位于 ``Coroutine`` 类中。

.. method:: bool Coroutine::isRunning() const

    检查协程是否正在运行，返回 true 或 false。

.. method:: bool Coroutine::isFinished() const

    检查协程是否已完成。若协程未启动或仍在运行则返回 false，否则返回 `true`。

.. method:: Coroutine *Coroutine::start(int msecs = 0);

    调度协程在当前协程阻塞时启动，并立即返回。参数 ``msecs`` 指定协程启动前的等待微秒数（从 ``start()`` 调用时开始计时）。返回 `this` 协程对象以支持链式调用。例如：

    .. code-block:: c++
        :caption: 示例7: 启动协程
        
        std::shared_ptr<Coroutine> coroutine(new MyCoroutine);
        coroutine->start()->join();

.. method:: void Coroutine::kill(CoroutineException *e = 0, int msecs = 0)

    调度协程在当前协程阻塞时抛出 ``CoroutineException`` 类型异常 ``e``，并立即返回。参数 ``msecs`` 指定操作执行前的等待微秒数（从 ``kill()`` 调用时开始计时）。

    若未指定参数 ``e``，将发送 ``CoroutineExitException``。

    若协程尚未启动，调用 ``kill()`` 可能导致协程启动后立即抛出异常。若需避免此行为，请改用 ``cancelStart()``。

.. method:: void Coroutine::cancelStart()

    若协程已被调度启动，本函数可取消该调度。若协程已启动，本函数将终止协程。最终协程状态会被设为 ``Stop``。

.. method:: bool Coroutine::join()

    阻塞当前协程直至目标协程停止。本函数将切换当前协程至事件循环协程，后者负责执行调度任务（如启动新协程、检查套接字可读/写状态）。

.. method:: virtual void Coroutine::run()

    重写本函数以定义协程逻辑。参考 *1.2 启动协程*。

.. method:: static Coroutine *Coroutine::current()

    静态函数返回当前协程对象指针。请勿保存该指针。

.. method:: static void Coroutine::msleep(int msecs)

    静态函数阻塞当前协程 ``msecs`` 微秒后唤醒。

.. method:: static void Coroutine::sleep(float secs)

    静态函数阻塞当前协程 ``secs`` 秒后唤醒。

.. method:: static Coroutine *Coroutine::spawn(std::function<void()> f)

    静态函数通过函数对象 ``f`` 启动新协程。参考 *1.2 启动协程*。

``BaseCoroutine`` 包含一些较少使用的函数，使用时需谨慎。

.. method:: State BaseCoroutine::state() const

    返回协程当前状态（``Initialized``, ``Started``, ``Stopped``, ``Joined``）。建议优先使用 `Coroutine::isRunning()` 或 ``Coroutine::isFinished()``。

.. method:: bool BaseCoroutine::raise(CoroutineException *exception = 0)

    立即切换至目标协程并抛出 ``CoroutineException`` 类型异常。若未指定 ``exception``，默认抛出 ``CoroutineExitException``。
    
    建议优先使用 ``Coroutine::kill()``。

.. method:: bool BaseCoroutine::yield()

    立即切换至目标协程。
    
    建议优先使用 ``Coroutine::start()``。

.. method:: std::uintptr_t BaseCoroutine::id() const

    返回协程唯一不可变 ID（通常为协程指针值）。

.. method:: BaseCoroutine *BaseCoroutine::previous() const

    返回本协程结束后将切换到的 ``BaseCoroutine`` 指针。

.. method:: void BaseCoroutine::setPrevious(BaseCoroutine *previous)

    设置本协程结束后将切换到的 ``BaseCoroutine`` 指针。

.. attribute:: Deferred<BaseCoroutine*> BaseCoroutine::started

    本属性为 ``Deferred`` 对象，可注册回调在协程启动后执行操作。

.. attribute:: Deferred<BaseCoroutine*> BaseCoroutine::finished

    本属性为 ``Deferred`` 对象，可注册回调在协程结束后执行操作。

1.4 使用 CoroutineGroup 管理多个协程
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

在 C++ 中创建和删除协程较为复杂，主要由于内存管理问题。通常需确保协程使用的资源在外部删除前协程已退出，并遵循以下规则：

• Lambda 捕获的不可变对象必须通过值传递（非指针或引用）
• 捕获可变对象时应使用智能指针（如 ``std::shared_ptr<>``）
• 若捕获 ``this`` 指针，需确保对象生命周期
• 在所有资源删除前删除协程

``CoroutineGroup`` 的使用模式遵循三条原则：

• 在类中声明 ``CoroutineGroup`` 指针（非值类型），避免隐式析构
• 在类析构函数中优先删除 ``CoroutineGroup``
• 始终通过 ``CoroutineGroup`` 启动协程

示例：

.. code-block:: c++
    :caption: 使用 CoroutineGroup
    
    class WebLoader {
    public:
        WebLoader();
        ~WebLoader();
        const std::string &lastHtml() const { return html; }
    private:
        void loadDataFromWeb();
        std::string html;
        CoroutineGroup *operations;  // 声明为指针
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

``CoroutineGroup`` 方法列表：

.. method:: bool add(std::shared_ptr<Coroutine> coroutine, const std::string &name = std::string())

    通过智能指针添加协程到组。指定 ``name`` 后可后续通过 ``get()`` 获取
    
.. method:: bool add(Coroutine *coroutine, const std::string &name = std::string())

    通过裸指针添加协程到组。指定 ``name`` 后可后续通过 ``get()`` 获取
    
.. method:: bool start(Coroutine *coroutine, const std::string &name = std::string())

    启动协程并添加到组。指定 ``name`` 后可后续通过 ``get()`` 获取

.. method:: std::shared_ptr<Coroutine> get(const std::string &name)

    按名称获取协程。未找到返回空指针
    
.. method:: bool kill(const std::string &name, bool join = true)

    按名称终止协程。``join=true`` 时等待协程结束，``join=false`` 立即返回

.. method:: bool killall(bool join = true)

    终止组内所有协程。``join=true`` 时等待所有协程结束

.. method:: bool joinall()

    等待组内所有协程结束

.. method:: int size() const

    返回组内协程数量

.. method:: bool isEmpty() const

    判断组是否为空

.. method:: std::shared_ptr<Coroutine> spawnWithName(const std::string &name, const std::function<void()> &func, bool replace = false)

    启动名为 ``name`` 的协程执行 ``func``。``replace=false`` 时若同名协程已存在则返回旧协程；``replace=true`` 时先 ``kill`` 旧协程，并在**新协程内部** ``join`` 旧协程后再跑 ``func``（避免调用方嵌套事件循环，以及持有 ``CoroutineGroup`` 的对象在 ``join`` 期间析构导致的 use-after-free）。返回新协程。

.. method:: std::shared_ptr<Coroutine> spawn(const std::function<void()> &func)

    启动新协程执行 ``func`` 并添加到组

.. method:: std::shared_ptr<Coroutine> spawnInThreadWithName(const std::string &name, const std::function<void()> &func, bool replace = false)

    把 ``func`` 提交到进程级工作线程池，创建等待其完成的协程并命名。同名处理逻辑同 ``spawnWithName``

.. method:: std::shared_ptr<Coroutine> spawnInThread(const std::function<void()> &func)

    把 ``func`` 提交到进程级工作线程池，创建等待其完成的协程并添加到组

.. method:: static std::vector<T> map(std::function<T(S)> func, const std::vector<S> &l)

    并行处理列表元素，返回结果列表：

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

    并行处理列表元素无返回值：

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

1.5 协程间通信
^^^^^^^^^^^^^^

相较于 `boost::coroutine`，qtng 最显著的优势在于其完善的协程通信机制。

1.5.1 RLock
+++++++++++

`可重入锁` 是一种互斥（mutex）机制，允许同一协程多次加锁而不会引发死锁。

.. _可重入锁: https://en.wikipedia.org/wiki/Reentrant_mutex

``Lock``、``RLock``、``Semaphore`` 通常通过 ``ScopedLock<T>`` 在函数返回前自动释放锁：

.. code-block:: c++
    :caption: 使用 RLock
    
    #include "qtng.h"

    using namespace qtng;

    void output(std::shared_ptr<RLock> lock, const std::string &name)
    {
        ScopedLock<RLock> l(*lock);    // 立即获取锁，函数返回前自动释放。注释此行可观察不同效果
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
    
输出结果：

.. code-block:: text
    :caption: 带 RLock 的输出
    
    "first" 1
    "first" 2
    "second" 1
    "second" 2

若注释 ``ScopedLock l(lock);`` 行，输出变为：

.. code-block:: text
    :caption: 无 RLock 的输出
    
    "first" 1
    "second" 1
    "first" 2
    "second" 2

.. method:: bool acquire(bool blocking = true)

    获取锁。若锁被其他协程持有且 ``blocking=true``，则阻塞当前协程直至锁释放；否则立即返回。
    
    返回是否成功获取锁。
    
.. method:: void release()

    释放锁。等待此锁的协程将在当前协程切换至事件循环协程后恢复执行。
    
.. method:: bool isLocked() const

    检测是否有协程持有此锁。
    
.. method:: bool isOwned() const

1.5.2 Event
+++++++++++

`Event` (事件信号量)是用于通知等待协程特定条件已触发的同步机制。

.. _Event: https://en.wikipedia.org/wiki/Event_(synchronization_primitive)

.. method:: bool wait(bool blocking = true)

    等待事件。若事件未触发且 ``blocking=true``，阻塞当前协程直至事件触发；否则立即返回。
    
    返回事件是否已触发。
    
.. method:: void set()

    触发事件。等待此事件的协程将在当前协程切换至事件循环协程后恢复。
    
.. method:: void clear()

    重置事件状态。
    
.. method:: bool isSet() const

    检测事件是否已触发。
    
.. method:: int getting() const

    获取当前等待此事件的协程数量。
    
1.5.3 ValueEvent<>
++++++++++++++++++

``ValueEvent<>`` 继承自 ``Event``，支持协程间传递数据。

.. code-block:: c++
    :caption: 使用 ValueEvent<> 传递值
    
    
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

输出结果：

.. code-block:: text

    3

.. method:: void send(const Value &value)
    
    发送数据并触发事件。等待协程将在当前协程切换至事件循环协程后恢复。
    
.. method:: Value wait(bool blocking = true)
    
    等待事件。若事件未触发且 ``blocking=true``，阻塞当前协程直至触发。返回发送的数据，失败时返回默认构造值。
    
.. method:: void set()

    触发事件（与 ``send()`` 等效）。
    
.. method:: void clear()

    重置事件状态。
    
.. method:: bool isSet() const

    检测事件是否已触发。
    
.. method:: int getting() const

1.5.4 Gate
++++++++++

``Gate`` 是 ``Event`` 的特殊接口，用于控制数据传输速率。

.. method:: bool goThrough(bool blocking = true)

    等效于 ``Event::wait()``。
    
.. method:: bool wait(bool blocking = true)

    等效于 ``Event::wait()``。
    
.. method:: void open();

    等效于 ``Event::set()``。
    
.. method:: void close();

    等效于 ``Event::clear()``。
    
.. method:: bool isOpen() const;

    等效于 ``Event::isSet()``。
    
1.5.5 Semaphore
+++++++++++++++

`信号量` 是用于控制多协程共享资源访问的变量或抽象数据类型。

.. _信号量: https://en.wikipedia.org/wiki/Semaphore_(programming)

.. code-block:: c++
    :caption: 使用 Semaphore 控制请求并发数
    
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

该示例启动 100 个协程，但仅有 5 个协程同时向 HTTP 服务器发起请求。

.. method:: Semaphore(int value = 1)
    :no-index:

    构造函数指定最大资源数 ``value``。
    
.. method:: bool acquire(bool blocking = true)

    获取信号量。若资源耗尽且 ``blocking=true``，阻塞当前协程直至其他协程释放资源；否则立即返回。
    
    返回是否成功获取信号量。
    
.. method:: void release()

    释放信号量。等待此信号量的协程将在当前协程切换至事件循环协程后恢复。

.. method:: bool isLocked() const
    
    检测信号量是否被任一协程占用。

1.5.6 Queue
+++++++++++

协程间队列。

.. method:: Queue(int capacity)
    :no-index:

构造函数指定队列容量 ``capacity``。

.. method:: void setCapacity(int capacity)

设置队列最大容量。

.. method:: bool put(const T &e)

插入元素 ``e``。若队列已满，阻塞当前协程直至其他协程取出元素。

.. method:: bool put(const T &e, std::uint32_t msecs)

与 ``put(const T &e)`` 相同，但最多等待 ``msecs`` 毫秒；超时返回 ``false``。
``SizedQueue`` 提供同样的重载（容量按元素大小计量）。

.. method:: T get()

取出元素。若队列为空，阻塞当前协程直至其他协程插入元素。唤醒后发现队列仍为空时（``notifyNotEmpty()`` 但并未插入数据，或另一个消费者抢先取走了最后一个元素），调用方会继续等待，而不是让 ``get()`` 返回默认构造的 ``T``；只有 ``close()`` 才会以这种方式结束等待。

.. method:: void close()

关闭队列。所有阻塞在 ``get()`` 或 ``put()`` 的协程都会被唤醒：``get()`` 先排空已入队的元素，随后返回默认构造的 ``T``；``put()``/``putForcedly()``/``returns()``/``returnsForcely()`` 一律被拒绝并返回 ``false``。关闭是幂等且不可逆的。唤醒信号会一直保持置位，因此此后 ``waitNotEmpty()`` 立即返回 true —— 想知道队列是否已排空，要看 ``isEmpty()`` 或 ``get()`` 的返回值。此后没有任何路径会再清除它，连 ``setCapacity()`` 也不能让后续的 ``put()`` 在已关闭的队列上阻塞。

.. method:: bool isClosed() const

检测队列是否已关闭。

.. method:: bool isEmpty() const

检测队列是否为空。

.. method:: bool isFull() const

检测队列是否已满。

.. method:: int getCapacity() const

获取队列容量。

.. method:: int size() const

返回队列当前元素数量。

.. method:: int getting() const

返回当前等待元素的协程数量。

1.5.7 Lock
++++++++++

``Lock`` 类似 ``RLock``，但同一协程重复加锁会导致死锁。

1.5.8 Condition
+++++++++++++++

协程间变量值监控。

.. method:: bool wait()

阻塞当前协程直至被其他协程的 ``notify()`` 或 ``notifyAll()`` 唤醒。

.. method:: void notify(int value = 1)

唤醒指定数量（``value``）的等待协程。

.. method:: void notifyAll()

唤醒所有等待协程。

.. method:: int getting() const

返回当前等待此条件的协程数量。

1.6 实用工具
^^^^^^^^^^^^^

提供在内部事件循环或后台线程上运行任务的实用函数。

qtng 编程中**最严重的错误**是在事件循环协程中调用阻塞函数（如 ``Socket``、``RLock``、``Event`` 相关函数），这将导致未定义行为。若检测到此错误，qtng 会输出警告信息。

.. method:: T callInEventLoop(std::function<T ()> func)

    在库的事件循环中调度 ``func`` 并返回结果。当非协程代码需要在正确线程上与协程 API 交互时使用。

    .. code-block:: c++
    
        int value = callInEventLoop<int>([] {
            return 42;
        });

.. method:: void callInEventLoopAsync(std::function<void ()> func, std::uint32_t msecs = 0)

    ``callInEventLoop()`` 的异步版本，立即返回并在 ``msecs`` 毫秒后在事件循环上执行 ``func``。

    .. code-block:: c++
    
        callInEventLoopAsync([] {
            ngDebug() << "scheduled on event loop";
        });
    
    若不关心返回值，``callInEventLoopAsync()`` 通常比 ``callInEventLoop()`` 更轻量。
    
    
.. method:: T callInThread(std::function<T()> func)

    在进程级工作线程池中执行函数并返回结果。若 ``func`` 本身带参数，可在其后继续传入。
    ``func`` 抛出的异常会在调用方协程上重新抛出。
    工作线程会被复用，因此反复调用（例如 ``Socket::resolve`` 里的 DNS）不会为每个任务
    创建再销毁一条 OS 线程。那种 churn 会让调试器不断刷 ``New LWP`` / ``LWP exited``，
    并打乱与终端共用的 TUI。

.. function:: std::shared_ptr<Event> spawnInThread(const std::function<void()> &func)

    把 ``func`` 提交到同一线程池并立即返回一个 ``Event``，任务完成时该事件被 set。
    调用方协程应对该事件 ``tryWait()``。工作线程上的异常只记日志、不重新抛出；
    需要看到异常时用 ``callInThread()``。必须在已有事件循环的协程中调用。
    

1.7 内部机制：协程如何切换
^^^^^^^^^^^^^^^^^^^^^^^^^^
1.7.1 Iterator
+++++++++++++++
实现协程间的数据分块传输，支持批量处理数据（如分页读取文件或网络流）。

.. method:: bool next(T &result)

    从缓冲区获取下一个元素，若空则挂起调用方协程（callee->yield()），等待数据生成。

.. method:: void yield(const T &t)

    向缓冲区添加元素，达到batchSize时挂起当前协程，切换回调用方。

1.7.2 IteratorCoroutin
+++++++++++++++++++++++
继承自BaseCoroutine，实际执行用户传入的生成函数（func），通过yield()分批次返回数据。

.. method:: virtual void run()

   执行生成函数，填充数据到chunk，触发协程切换。 

2. 基础网络编程
----------------------------

qtng 支持 IPv4 和 IPv6，旨在提供类似 Python socket 模块的面向对象套接字接口。

除基础套接字接口外，qtng 还支持 Socks5 代理，并提供 ``SocketServer`` 相关类简化服务器开发。

2.1 Socket
^^^^^^^^^^

创建套接字非常简单，只需实例化 ``Socket`` 类或将平台特定的套接字描述符传递给构造函数。

.. code-block:: c++
    :caption: Socket 构造函数
    
    Socket(HostAddress::NetworkLayerProtocol protocol = AnyIPProtocol, SocketType type = TcpSocket);
    
    Socket(std::intptr_t socketDescriptor);

参数 ``protocol`` 可用于限制协议为 IPv4 或 IPv6。若省略此参数，``Socket`` 将自动选择首选协议（通常优先选择 IPv6）。TODO: 描述具体方法。

参数 ``type`` 指定套接字类型，目前仅支持 TCP 和 UDP。若省略此参数，默认使用 TCP。

第二种构造函数形式适用于将其他网络编程工具创建的套接字转换为 qtng 套接字。传入的套接字必须处于已连接状态。

以下是 ``Socket`` 类型的成员函数：

.. method:: Socket *accept()

    若套接字处于监听状态，``accept()`` 将阻塞当前协程，并在新客户端连接后返回新的 ``Socket`` 对象。该对象已与新客户端建立连接。若套接字被其他协程关闭，函数返回 ``0``。

.. method:: bool bind(HostAddress &address, std::uint16_t port = 0, BindMode mode = DefaultForPlatform)

    将套接字绑定到 ``address`` 和 ``port``。若省略 ``port`` 参数，操作系统将自动分配未使用的随机端口（可通过 ``port()`` 函数获取）。参数 ``mode`` 当前未使用。
    
    成功绑定端口时返回 true。

.. method:: bool bind(std::uint16_t port = 0, BindMode mode = DefaultForPlatform)

    将套接字绑定到任意地址和 ``port``。此函数为 ``bind(address, port)`` 的重载形式。

.. method:: bool connect(const HostAddress &host, std::uint16_t port)

    连接到 ``host`` 和 ``port`` 指定的远程主机。阻塞当前协程直至连接建立或失败。
    
    连接成功时返回 true。

.. method:: bool connect(const std::string &hostName, std::uint16_t port, HostAddress::NetworkLayerProtocol protocol = AnyIPProtocol)

    使用 ``protocol`` 连接到 ``hostName`` 和 ``port`` 指定的远程主机。若 ``hostName`` 非 IP 地址，qtng 将在连接前执行 DNS 查询。阻塞当前协程直至连接建立或失败。
    
    由于 DNS 查询耗时较长，建议对频繁连接的远程主机使用 ``setDnsCache()`` 缓存查询结果。
    
    若省略 ``protocol`` 或指定为 ``AnyIPProtocol``，qtng 将优先尝试 IPv6 连接，失败后尝试 IPv4。DNS 返回多个 IP 时按顺序尝试连接。
    
    连接成功时返回 true。

.. method:: bool close()

    关闭套接字。

.. method:: bool listen(int backlog)

    将套接字设为监听模式，后续可通过 ``accept()`` 获取新客户端请求。参数 ``backlog`` 的具体含义与平台相关，请参考 ``man listen`` 手册。

.. method:: bool setOption(SocketOption option, int value)

    将指定 ``option`` 设置为 ``value`` 描述的值。该函数用于配置套接字选项。

套接字选项可通过以下表格配置：

.. list-table:: Socket 选项说明
   :header-rows: 1
   :widths: 30 70

   * - 选项名称
     - 描述
   * - ``BroadcastSocketOption``
     - UDP套接字发送广播数据报
   * - ``AddressReusable``
     - 允许bind()调用重用本地地址
   * - ``ReceiveOutOfBandData``
     - 启用时将带外数据直接放入接收数据流
   * - ``ReceivePacketInformation``
     - 保留选项，暂不支持
   * - ``ReceiveHopLimit``
     - 保留选项，暂不支持
   * - ``LowDelayOption``
     - 禁用Nagle算法
   * - ``KeepAliveOption``
     - 在面向连接的套接字上启用保活报文发送
   * - ``MulticastTtlOption``
     - 设置/读取组播报文的生存时间(TTL)
   * - ``MulticastLoopbackOption``
     - 控制是否回环发送的组播报文
   * - ``TypeOfServiceOption``
     - 设置/读取IP报文的服务类型字段(TOS)
   * - ``SendBufferSizeSocketOption``
     - 设置/获取发送缓冲区最大字节数
   * - ``ReceiveBufferSizeSocketOption``
     - 设置/获取接收缓冲区最大字节数
   * - ``MaxStreamsSocketOption``
     - 保留选项，暂不支持STCP协议
   * - ``NonBlockingSocketOption``
     - 保留选项，Socket内部要求非阻塞模式
   * - ``BindExclusively``
     - 保留选项，暂不支持

注意：Windows Runtime中必须在连接前设置Socket::KeepAliveOption

.. method:: int option(SocketOption option) const

    返回指定选项的当前值
    
.. method:: std::int32_t recv(char *data, std::int32_t size)

    接收最多size字节数据，阻塞当前协程直至有数据到达。返回实际接收字节数（0表示连接关闭，-1表示错误）

.. method:: std::int32_t recvall(char *data, std::int32_t size)

    接收确切size字节数据，阻塞当前协程直至全部接收或连接关闭。建议在明确数据长度时使用

.. method:: std::int32_t send(const char *data, std::int32_t size)

    发送最多size字节数据，返回实际发送字节数（可能小于size）

.. method:: std::int32_t sendall(const char *data, std::int32_t size)

    发送全部size字节数据，阻塞直至完成或连接中断

.. method:: std::int32_t recvfrom(char *data, std::int32_t size, HostAddress *addr, std::uint16_t *port)

    (仅数据报套接字)接收数据并获取发送方地址

.. method:: std::int32_t sendto(const char *data, std::int32_t size, const HostAddress &addr, std::uint16_t port)

    (仅数据报套接字)向指定地址发送数据

.. method:: std::string recvall(std::int32_t size)

    std::string版本的全量接收方法

.. method:: std::string recv(std::int32_t size)

    std::string版本的接收方法

.. method:: std::int32_t send(const std::string &data)

    std::string版本的发送方法

.. method:: std::int32_t sendall(const std::string &data)

    std::string版本的全量发送方法

.. method:: std::string recvfrom(std::int32_t size, HostAddress *addr, std::uint16_t *port)

    std::string版本的数据报接收方法

.. method:: std::int32_t sendto(const std::string &data, const HostAddress &addr, std::uint16_t port)

    std::string版本的数据报发送方法

Datagram
^^^^^^^^

``Datagram`` 是一个值类型，承载单个数据报及其来源（接收时）或目标（发送时）地址：

.. code-block:: c++

    struct Datagram
    {
        char *data;
        std::int32_t len;
        HostAddress addr;
        std::uint16_t port;
    };

负载缓冲区始终由调用方拥有，本类型不会释放它。发送时填好 ``data``/``len``/``addr``/``port``；接收时先把 vector 调整为愿意接收的个数，每个条目的 ``data`` 指向可写缓冲、``len`` 为该缓冲的容量（字节）。

.. method:: std::int32_t recvfrom(std::vector<Datagram> *datagrams)

    一次性接收多个数据报，仅用于数据报套接字。

    ``datagrams`` 须由调用方先调整好尺寸并填好参数：每个条目在 ``data`` 提供可写缓冲、在 ``len`` 提供其容量，``datagrams->size()`` 即最多接收的数据报个数。阻塞当前协程直到至少有一个数据报可用，随后把已排队的、至多 ``datagrams->size()`` 个数据报全部取走，不会为凑满而等待。返回前 vector 会收缩为实际收到的个数，每个条目的 ``len`` 为实际收到的字节数（超过容量的数据报按容量截断）。

    返回收到的负载总字节数。出错返回 `-1`；只要已收到至少一个数据报，部分成功仍算成功。

.. method:: std::int32_t sendto(const std::vector<Datagram> &datagrams)

    一次性发送多个数据报，仅用于数据报套接字。

    阻塞当前协程直到所有数据报都已交给内核；负载在调用期间由调用方借用。

    返回发出的负载总字节数。只要有数据报未能发出就返回 `-1`，此时前面的数据报可能已经发出。空 vector 返回 `0`。

状态与信息查询
^^^^^^^^^^^^^^
.. method:: SocketError error() const

    返回最后一次错误类型
    
.. method:: std::string errorString() const

    返回最后一次错误描述
    
.. method:: bool isValid() const

    检测套接字是否有效
    
.. method:: HostAddress localAddress() const

    获取本地绑定地址
    
.. method:: std::uint16_t localPort() const

    获取本地绑定端口
    
.. method:: HostAddress peerAddress() const

    获取对端地址（仅连接状态有效）
    
.. method:: std::string peerName() const

    获取对端主机名
    
.. method:: std::uint16_t peerPort() const

    获取对端端口
    
.. method:: std::intptr_t fileno() const

    获取原生套接字描述符
    
协议与类型
^^^^^^^^^^
.. method:: SocketType type() const

    返回套接字类型(TCP/UDP)
    
.. method:: SocketState state() const

    返回当前状态
    
.. method:: NetworkLayerProtocol protocol() const

    返回网络层协议
    
DNS相关
^^^^^^^
.. method:: static std::vector<HostAddress> resolve(const std::string &hostName)

    执行DNS解析。若 ``hostName`` 为 IP 地址，则直接返回该 IP。

    国际化域名（IDN）会先经 ``utils::toAce()`` 转为 Punycode（ACE）再查询解析器，因此包含非 ASCII 字符的主机名（如 ``"bücher.com"``、``"中文.com"``）可用。该转换为最小 IDNA 外壳：纯 ASCII 标签原样通过，非 ASCII 标签以 ``xn--`` ACE 前缀编码。**不**做 Unicode 归一化（NFKC）、非 ASCII 大小写折叠及 Bidi/Joining 检查，需要 ASCII 小写归一化的调用方应自行处理。含空标签（除单个尾部点外，如 ``"..example.org"``）的畸形域名会被拒绝：``utils::toAce()`` 对其返回空字符串，与 ``QUrl::toAce`` 一致。若需独立校验任意 UTF-8 文本，可使用 ``utils::isValidUtf8()``。
    
.. method:: void setDnsCache(std::shared_ptr<SocketDnsCache> dnsCache)

    设置DNS缓存

2.1.1 LocalSocket
+++++++++++++++++

``LocalSocket`` 是以本地名字寻址的流式套接字：Unix 上是 ``AF_UNIX`` 套接字文件，Windows 上是命名管道。它镜像 ``Socket`` 的字节流部分（``connect()``、``accept()``、``recv()``、``send()`` 等），但没有 ``recvfrom()``/``sendto()``。``type()`` 返回 ``Socket::LocalSocket``，``protocol()`` 返回 ``UnknownNetworkLayerProtocol``，``localAddress()``/``peerAddress()`` 为空——本地套接字没有 IP 地址。

名字的解析规则：

- Unix：含 ``/`` 的名字按原样当作文件系统路径；不含 ``/`` 的裸名字放在系统临时目录（``$TMPDIR``，未设置时用 ``/tmp``）下，形如 ``<name>.sock``。
- Windows：含 ``/`` 或 ``\`` 的名字按原样当作管道路径；裸名字变成 ``\\.\pipe\<name>``。

.. method:: LocalSocket::LocalSocket()

    创建一个未连接的本地套接字。

.. method:: LocalSocket::LocalSocket(std::intptr_t socketDescriptor)

    接管一个已连接的平台句柄：Unix 上是已连接的 ``AF_UNIX`` 套接字 fd，Windows 上是管道句柄。

.. method:: static LocalSocket *createConnection(const std::string &name, Socket::SocketError *error = nullptr)

    连接到名为 ``name`` 的服务器。阻塞当前协程，直到连接成功或失败。失败返回 ``nullptr``，并在 ``error`` 非空时把原因写入 ``*error``。返回的套接字由调用方拥有。

.. method:: static LocalSocket *createServer(const std::string &name, int backlog = 50)

    一步完成创建、绑定并监听 ``name``。``backlog`` 为 ``0`` 时只创建并绑定，不调用 ``listen()``。失败返回 ``nullptr``。返回的套接字由调用方拥有。

.. method:: bool bind(const std::string &name, Socket::BindMode mode = Socket::DefaultForPlatform)

    绑定到本地名字 ``name``。Unix 上，默认会回收已停止运行的服务器遗留的套接字文件，因此同名重启服务器可直接成功；传入 ``Socket::DontShareAddress`` 则不回收该遗留文件，``bind()`` 会以 ``Socket::AddressInUseError`` 失败。回收只针对套接字文件：若该名字指向的是普通文件等其它东西，文件原样保留，``bind()`` 同样以 ``Socket::AddressInUseError`` 失败。Windows 命名管道本身不存在名字共享问题，``mode`` 被忽略。

.. method:: bool connect(const std::string &name)

    连接到名为 ``name`` 的服务器。

.. method:: bool listen(int backlog = 50)

    开始接受连接。``backlog`` 在 Unix 上会传给 ``::listen()``；Windows 命名管道没有 accept 队列，该参数无效。

.. method:: LocalSocket *accept()

    阻塞当前协程直到有客户端连接，返回新建立的、已连接的 ``LocalSocket``。若套接字已被其他协程关闭则返回 ``nullptr``。返回的套接字由调用方拥有。

.. method:: std::string serverName() const

    返回传给 ``bind()`` 或 ``connect()`` 的名字。

.. method:: std::string fullServerName() const

    返回解析后的平台名字：Unix 上是套接字文件路径，Windows 上是管道路径。

.. method:: std::string peerName() const

    返回对端的名字：本套接字所连接的服务器名，或本服务套接字所绑定的名字。本地连接两端的会合点是同一个，所以这里返回 ``serverName()``。

.. method:: std::string localAddressURI() const

    返回描述本地端的 URI，例如 Unix 上的 ``unix:///tmp/echo.sock`` 或 Windows 上的 ``pipe://echo``。

.. method:: std::string peerAddressURI() const

    返回描述对端的 URI（与 ``localAddressURI()`` 相同）。

其余方法——``isValid()``、``state()``、``error()``、``errorString()``、``fileno()``、``close()``、``abort()``、``peek()``、``peekRaw()``、``recv()``、``recvall()``、``send()``、``sendall()``——行为与 ``Socket`` 对应方法一致。``localPort()`` 和 ``peerPort()`` 返回 ``0``。本地套接字没有套接字选项，``setOption()`` 始终返回 ``false``，``option()`` 始终返回 ``-1``。

.. function:: std::shared_ptr<SocketLike> asSocketLike(std::shared_ptr<LocalSocket> s)

    把 ``s`` 包装成 ``SocketLike``，以便用于任何接受 ``SocketLike`` 的地方（httpd、``Exchanger`` 等）。``s`` 为空时返回空指针。

.. function:: std::shared_ptr<SocketLike> asSocketLike(LocalSocket *s)

    同上，接管 ``s`` 的所有权。

.. function:: std::shared_ptr<LocalSocket> convertSocketLikeToLocalSocket(std::shared_ptr<SocketLike> socket)

    取回 ``socket`` 背后的 ``LocalSocket``。若 ``socket`` 并非由 ``LocalSocket`` 支撑则返回空指针。

.. code-block:: c++
    :caption: 示例：LocalSocket 客户端

    #include "qtng.h"
    using namespace qtng;

    std::shared_ptr<SocketLike> client = asSocketLike(LocalSocket::createConnection("echo"));

2.2 SslSocket
^^^^^^^^^^^^^

``SslSocket`` 设计类似 ``Socket``，继承大部分函数如 ``connect()``、``recv()``、``send()``、``peerName()`` 等，但排除仅用于 UDP 套接字的 ``recvfrom()`` 和 ``sendto()``。

构造函数提供三种形式：

.. code-block:: c++
    :caption: SslSocket 构造函数
    
    SslSocket(HostAddress::NetworkLayerProtocol protocol = Socket::AnyIPProtocol,
            const SslConfiguration &config = SslConfiguration());
    
    SslSocket(std::intptr_t socketDescriptor, const SslConfiguration &config = SslConfiguration());
    
    SslSocket(std::shared_ptr<Socket> rawSocket, const SslConfiguration &config = SslConfiguration());

信息获取相关方法：

.. method:: bool handshake(bool asServer, const std::string &verificationPeerName = std::string())

    与对端进行握手协商。参数 ``asServer=true`` 时本端作为 SSL 服务器。仅当基于原生套接字创建时需手动调用此函数。
    
.. method:: Certificate localCertificate() const

    返回本地证书链的顶层证书，通常与 ``SslConfiguration::localCertificate()`` 一致。
    
.. method:: std::vector<Certificate> localCertificateChain() const

    返回本地完整证书链，包含 ``SslConfiguration::localCertificateChain()`` 及部分 ``SslConfiguration::caCertificates``。
    
.. method:: std::string nextNegotiatedProtocol() const

    返回 SSL 连接协商的下一层协议（如 HTTP/2 需 ALPN 扩展）。
    
    .. _The Application-Layer Protocol Negotiation: https://en.wikipedia.org/wiki/Application-Layer_Protocol_Negotiation

.. method:: NextProtocolNegotiationStatus nextProtocolNegotiationStatus() const

    返回协议协商状态。
    
.. method:: SslMode mode() const

    返回 SSL 连接模式（服务端/客户端）。
    
.. method:: Certificate peerCertificate() const

    返回对端证书链顶层证书。
    
.. method:: std::vector<Certificate> peerCertificateChain() const

    返回对端完整证书链。
    
.. method:: int peerVerifyDepth() const

    返回证书验证深度限制。若对端证书链层级超过此值则验证失败。
    
.. method:: Ssl::PeerVerifyMode peerVerifyMode() const

    返回对端验证模式：

 .. list-table:: SslSocket 对等验证模式说明
   :header-rows: 1
   :widths: 30 70

   * - PeerVerifyMode
     - 描述
   * - ``VerifyNone``
     - 不要求对端提供证书，连接仍加密但身份验证关闭
   * - ``QueryPeer``
     - 请求对端证书但不强制验证（服务端默认模式）
   * - ``VerifyPeer``
     - 强制验证对端证书有效性（客户端默认模式）
   * - ``AutoVerifyPeer``
     - 自动模式：服务端用 QueryPeer，客户端用 VerifyPeer


.. method:: std::string peerVerifyName() const

    返回对端验证名称
    
.. method:: PrivateKey privateKey() const

    返回本端私钥（与 ``SslConfiguration::privateKey()`` 一致）
    
.. method:: SslCipher cipher() const

    返回当前加密套件（握手完成后生效，无效时 ``Cipher::isNull()==true``）
    
.. method:: Ssl::SslProtocol sslProtocol() const

    返回使用的 SSL/TLS 协议版本。TLS 1.3 连接会正确返回 ``Ssl::TlsV1_3``。

.. method:: std::string negotiatedGroup() const

    返回握手实际选定的密钥交换组（仅在链接的后端提供该接口时，即 OpenSSL 3.0+）。
    内置 LibreSSL 没有 TLS 1.3 实际协商组的公开接口，此时返回空字符串，而不是猜测。
    握手完成前同样返回空。

.. method:: bool isPostQuantum() const

    当 ``negotiatedGroup()`` 返回后量子或混合组名（例如 ``X25519MLKEM768``）时返回 true。
    组名未知时返回 false，语义是"未证明确为后量子"，而不是"已证明为经典算法"。

.. method:: SslConfiguration sslConfiguration() const

    返回当前 SSL 配置
    
.. method:: std::vector<SslError> sslErrors() const

    返回握手及通信期间发生的错误列表
    
.. method:: void setSslConfiguration(const SslConfiguration &configuration)

    设置 SSL 配置（必须在握手前调用）

2.3 Socks5 代理
^^^^^^^^^^^^^^^^

``Socks5Proxy`` 提供 SOCKS5 客户端支持，支持通过代理服务器连接远程主机。

构造函数：

.. code-block:: c++
    :caption: Socks5Proxy 构造函数
    
    Socks5Proxy();  // 创建空代理对象
    
    Socks5Proxy(const std::string &hostName, std::uint16_t port,
                 const std::string &user = std::string(), const std::string &password = std::string());  // 带认证信息的代理

核心方法：

.. method:: std::shared_ptr<Socket> connect(const std::string &remoteHost, std::uint16_t port)

    通过代理连接域名型目标（代理端执行DNS解析），阻塞协程直至连接成功/失败，失败时抛出 ``Socks5Exception``
    
.. method:: std::shared_ptr<Socket> connect(const HostAddress &remoteHost, std::uint16_t port)

    通过代理连接IP型目标，无DNS解析过程，失败时抛出 ``Socks5Exception``
    
.. method:: std::shared_ptr<SocketLike> listen(std::uint16_t port)

    请求代理服务器监听指定端口，返回监听对象
    
.. method:: bool isNull() const
    
    检测代理配置是否有效（hostName/port是否为空）
    
.. method:: Capabilities capabilities() const

    获取代理服务器支持的能力
    
属性访问器：

.. method:: std::string hostName() const

    代理服务器主机名
    
.. method:: std::uint16_t port() const

    代理服务器端口
    
.. method:: std::string user() const

    代理认证用户名
    
.. method:: std::string password() const

    代理认证密码
    
属性设置器：

.. method:: void setCapabilities(Socks5Proxy::Capabilities capabilities)

    设置代理能力标识
    
.. method:: void setHostName(const std::string &hostName)
    
    设置代理主机名
    
.. method:: void setPort(std::uint16_t port)

    设置代理端口
    
.. method:: void setUser(const std::string &user)

    设置认证用户
    
.. method:: void setPassword(const std::string &password)

    设置认证密码

.. class:: Socks5Exception

    由 ``Socks5Proxy::connect()`` 在经代理连接失败时抛出。失败原因用 ``error()``
    分类，用 ``errorString()`` 描述。

    .. method:: Error error() const

        返回错误分类：

        - ``ProxyConnectionRefusedError`` -- 与代理服务器的连接被拒绝。
        - ``ProxyConnectionClosedError`` -- 代理服务器提前关闭连接。
        - ``ProxyConnectionTimeoutError`` -- 与代理服务器的连接超时。
        - ``ProxyNotFoundError`` -- 代理服务器主机名无法解析。
        - ``ProxyProtocolError`` -- SOCKS5 协议错误。
        - ``ProxyAuthenticationRequiredError`` -- 代理认证失败。
        - ``SocksFailure``、``ConnectionNotAllowed``、``NetworkUnreachable``、
          ``HostUnreachable``、``ConnectionRefused``、``TTLExpired``、
          ``CommandNotSupported``、``AddressTypeNotSupported`` -- 代理服务器返回了
          对应的 CONNECT 回复错误码。

    .. method:: std::string errorString() const

        返回可读的错误描述。``what()`` 返回相同字符串。

2.4 SocketServer
^^^^^^^^^^^^^^^^

2.4.1 BaseStreamServer
+++++++++++++++++++++++
 ``BaseStreamServer`` 是构建其他SocketServer基础核心类，提供了一些Socket服务器基础方法，以及保留了一些接口，用于进一步实现 ``TcpServer`` 和 ``KcpServer`` 等类型

.. method:: BaseStreamServer(const HostAddress &serverAddress, std::uint16_t serverPort);

    初始化服务器监听的地址和端口，默认使用 HostAddress::Any 绑定到所有网络接口，同时初始化事件对象 started 和 stopped，用于跟踪服务器状态。

.. method:: bool serveForever()

    阻塞式运行服务器，循环接受客户端连接并处理请求。

.. method:: bool start()

    非阻塞式启动服务器，在后台协程中运行服务。

.. method:: void stop()

    立即关闭服务器套接字，终止所有连接

.. method:: bool wait()

    阻塞当前线程,直到服务器完全停止

.. method:: void setAllowReuseAddress(bool b)

    设置是否允许端口复用（SO_REUSEADDR）。

.. method:: bool isSecure()

    标识服务器是否使用加密协议（如SSL）。默认返回：false，子类（如 WithSsl）覆盖后返回 true。

.. method:: std::shared_ptr<SocketLike> serverSocket()

    获取底层服务器套接字对象，首次调用会触发 serverCreate() 创建套接字。

.. method:: std::uint16_t serverPort()

    获取服务器绑定的端口号

.. method:: HostAddress serverAddress()

    获取服务器绑定的ip地址

.. method:: virtual bool serverBind()

    绑定服务器到指定地址和端口，默认实现：设置 SO_REUSEADDR 选项（若允许复用地址），调用 Socket::bind() 完成系统调用。

.. method:: virtual bool serverActivate()

    将套接字置为监听状态,默认实现：调用 Socket::listen()，设置最大连接队列长度。

.. method:: virtual std::shared_ptr<SocketLike> prepareRequest(std::shared_ptr<SocketLike> request);

    预处理请求（如SSL握手）。

.. method:: virtual bool verifyRequest(std::shared_ptr<SocketLike> request);

    验证请求是否合法（如IP黑名单），默认实现：直接返回 true，接受所有连接。

2.4.2 WithSsl 
++++++++++++++
通过模板组合，为任意流式服务器无缝添加 SSL/TLS 加密功能。

.. method:: WithSsl(const HostAddress &serverAddress, std::uint16_t serverPort, const SslConfiguration &configuration);
    
    初始化 SSL 服务器，继承自 ServerType，还有几个其他类似方法

    .. code-block:: c++

        WithSsl(const HostAddress &serverAddress, std::uint16_t serverPort);
        WithSsl(std::uint16_t serverPort);
        WithSsl(std::uint16_t serverPort, const SslConfiguration &configuration);
    
.. method:: void setSslConfiguration(const SslConfiguration &configuration);

    动态设置SSL配置。

.. method:: SslConfiguration sslConfiguration() const;

    获取SSL配置。

.. method:: void setSslHandshakeTimeout(float sslHandshakeTimeout)

    控制SSL握手阶段的时间，防止客户端恶意占用

.. method:: float sslHandshakeTimeout()

    获取当前设置SSL握手的超时时长

.. method:: virtual bool isSecure()

    标识服务器使用加密协议，供外部代码检查。

.. method:: prepareRequest()
    :no-index:

    将原始 TCP 连接升级为 SSL 连接。


2.4.3 BaseRequestHandler
+++++++++++++++++++++++++
请求处理逻辑的基类，用户需继承并实现具体逻辑。

.. method:: void run()

    请求处理的主流程控制器，确保 setup → handle → finish 顺序执行。

.. method:: void setup()

    初始化请求处理环境（如验证权限、加载配置）。

.. method:: void handle()

    实现核心业务逻辑（如读取请求、处理数据、返回响应）。

.. method:: void finish()

    清理资源（如关闭连接、记录日志、释放内存），即使业务逻辑失败，finish() 也应确保资源释放。

.. method:: void userData()

    安全获取服务器关联的自定义数据（如数据库连接池、配置对象）。

2.4.4 Socks5RequestHandler
+++++++++++++++++++++++++++
``Socks5RequestHandler`` 是 SOCKS5 代理协议的具体实现，继承自 ``BaseRequestHandler``，用于处理客户端通过 SOCKS5 代理发起的连接请求。其核心功能包括协议握手、目标地址解析、连接建立和数据转发。

.. method:: virtual void handle()

    处理客户端 SOCKS5 请求的主入口。 

.. method:: bool handshake()

    处理 SOCKS5 握手与认证协商,返回值：true 表示握手成功，false 表示失败

.. method:: bool parseAddress(std::string *hostName, HostAddress *addr, std::uint16_t *port)

    解析客户端请求中的目标地址和端口。

.. method:: virtual std::shared_ptr<SocketLike> makeConnection(const std::string &hostName, const HostAddress &hostAddress,std::uint16_t port, HostAddress *forwardAddress)

    建立到目标服务器的连接。hostName：目标域名(如 ATYP=0x03),hostAddress：目标 IP 地址(如 ATYP=0x01 或 0x04),port：目标端口,forwardAddress：输出参数，记录实际连接的服务器地址。

.. method:: bool sendConnectReply(const HostAddress &hostAddress, std::uint16_t port)

    向客户端发送连接成功响应。

.. method:: bool sendFailedReply()

    发送连接失败响应。

.. method:: virtual void exchange(std::shared_ptr<SocketLike> request, std::shared_ptr<SocketLike> forward)

    在客户端和目标服务器之间双向转发数据。

.. method:: doConnect()
    :no-index:

    供子类扩展连接成功的行为。

.. method:: doFailed()
    :no-index:

    供子类扩展连接失败时的行为。

.. method:: virtual void logProxy(const std::string &hostName, const HostAddress &hostAddress, std::uint16_t port,const HostAddress &forwardAddress, bool success)

    记录代理请求的详细日志。 

2.4.5 TcpServer
++++++++++++++++
封装 TCP 服务器的创建、绑定、监听,通过模板参数 RequestHandler 实现业务逻辑解耦,基于协程的并发模型,支持高并发连接。

.. method:: TcpServer(const HostAddress &serverAddress, std::uint16_t serverPort);

    初始化TCP服务器，绑定到指定地址和端口，直接调用 ``BaseStreamServer`` 的构造函数，若未指定地址则默认绑定所有网络接口(HostAddress::Any)

.. method:: virtual std::shared_ptr<SocketLike> serverCreate();

    创建底层 TCP 服务器套接字。

.. method:: virtual void processRequest(std::shared_ptr<SocketLike> request)

    处理单个客户端连接请求。

.. code-block:: c++
    :caption: 示例 : 简单的Tcp服务器

        
        #include "qtng.h"
        using namespace  qtng;
        class EchoHandler : public BaseRequestHandler
        //需要继承BaseRequestHandle并重写handle方法
        {
        protected:
            void handle()  {
                ngDebug()<<"收到消息";
                std::int32_t size=1024;
                std::string data=request->recvall(size);
                ngDebug()<<std::string(data);
            }
        };
        int main()
        {
            // 创建服务器，监听 8080 端口
            TcpServer<EchoHandler> server(8080);
            // 配置服务器参数
            server.setRequestQueueSize(100); // 设置连接队列长度
            server.setAllowReuseAddress(true); // 允许端口复用
            // 启动服务器（阻塞式运行）
            if (!server.serveForever()) {
                ngDebug() << "服务器启动失败!";
                return 1;
            }
            return 0;
        }

2.4.6 KcpServer
++++++++++++++++
KCP 协议的服务器实现。

.. method:: KcpServer(const HostAddress &serverAddress, std::uint16_t serverPort)
    :no-index:

    初始化KCP服务器，绑定到指定地址和端口，直接调用 ``BaseStreamServer`` 的构造函数，若未指定地址则默认绑定所有网络接口(HostAddress::Any)

.. method:: virtual std::shared_ptr<SocketLike> serverCreate()

    调用KcpSocket::createServer(),创建KCP服务器，底层通过KcpSocket类实现。此方法会初始化KCP会话，绑定到指定地址和端口，并设置默认参数（如MTU大小、窗口大小等）。

.. method:: virtual void processRequest(std::shared_ptr<SocketLike> request)

    接收客户端连接后，实例化用户定义的RequestHandler，将KCP会话封装为SocketLike对象传递给业务逻辑处理模块。

3. HTTP 客户端
--------------

``HttpSession`` 是支持 HTTP 1.0/1.1 与 HTTP/2 的客户端（HTTPS 经 ALPN 协商 ``h2``；不支持 Server Push，亦不提供 HTTP/2 服务端），具备自动 Cookie 管理和自动重定向功能。HTTP/2 路径支持多路复用、流控（connection/stream WINDOW_UPDATE）、``MAX_CONCURRENT_STREAMS``、HEADERS/CONTINUATION 分片、trailers 消费，以及 ``streamResponse`` 下流式读取。核心方法 ``HttpSession::send()`` 用于发送请求并解析响应，同时提供快捷方法如 ``get()``、 ``post()``、 ``query()``、 ``head()`` 等实现单行代码发起 HTTP 请求。

该组件支持 SOCKS5 代理（默认未启用），目前暂不支持 HTTP 代理。Cookie 管理通过 ``HttpSession::cookieJar()`` 实现，响应缓存使用 ``HttpSession::cacheManager()``（默认无缓存）。qtng 提供内存缓存组件 ``HttpMemoryCacheManager``。

.. code-block:: c++
    :caption: HTTP 请求示例
    
    HttpSession session;
    
    // 使用 send() 方法
    HttpRequest request;
    request.setUrl("https://qtng.org/");
    request.setMethod("GET");
    request.setTimeout(10.0f);
    HttpResponse response = session.send(request);
    ngDebug() << response.statusCode() << request.statusText() << response.isOk() << response.body().size();

    // 使用快捷方法
    HttpResponse response = session.get("https://qtng.org/");
    ngDebug() << response.statusCode() << request.statusText() << response.isOk() << response.body().size();
    
    std::map<std::string, std::string> query;
    query.insert("username", "panda");
    query.insert("password", "xoxoxoxox");
    HttpResponse response = session.post("https://qtng.org/login/", query);
    ngDebug() << response.statusCode() << request.statusText() << response.isOk() << response.body().size();
    
    // 启用缓存管理
    session.setCacheManager(std::shared_ptr<HttpCacheManager>::create());

3.1 HttpSession
^^^^^^^^^^^^^^^

.. method:: HttpResponse send(HttpRequest &request)

    发送 HTTP 请求至服务器并解析响应
    
.. method:: std::shared_ptr<HttpCookieJar> cookieJar()

    返回 cookie 管理器
    
    注意：设置方法 ``setCookieJar(...)`` 暂未实现
    
.. method:: HttpCookie cookie(const std::string &url, const std::string &name)

    获取指定 URL 的特定 cookie
    
    cookie 始终与 URL 关联，需同时提供 ``url`` 和 ``name`` 参数
    
.. method:: void setMaxConnectionsPerServer(int maxConnectionsPerServer)

    设置单服务器最大连接数（默认10），超过该限制的请求将被阻塞
    
    若 ``maxConnectionsPerServer < 0`` 则禁用限制
    
.. method:: int maxConnectionsPerServer()

    返回当前单服务器最大连接数
    
.. method:: void setDebugLevel(int level)

    调试级别控制：
    ◦ >0：打印请求/响应摘要
    ◦ >1：打印完整内容（可能导致大量输出）
    
.. method:: void disableDebug()

    禁用调试输出
    
.. method:: void setDefaultUserAgent(const std::string &userAgent)

    设置默认 User-Agent（默认值为 Firefox 52 Linux 版）
    
.. method:: std::string defaultUserAgent() const

    获取默认 User-Agent
    
    单个请求可通过 ``HttpRequest::setUserAgent()`` 覆盖
    
.. method:: HttpVersion defaultVersion() const

    返回默认 HTTP 版本（默认 1.1）
    
.. method:: void setDefaultConnectionTimeout(float timeout)

    设置默认连接超时（单位：秒，默认10秒）
    
    仅影响连接建立阶段
    
.. method:: float defaultConnnectionTimeout() const

    获取默认连接超时
    
.. method:: void setSocks5Proxy(std::shared_ptr<Socks5Proxy> proxy)

    设置 SOCKS5 代理
    
.. method:: std::shared_ptr<Socks5Proxy> socks5Proxy() const

    获取 SOCKS5 代理
    
.. method:: void setProxySwitcher(HttpSession *session, std::shared_ptr<BaseProxySwitcher> switcher)

    为会话安装代理切换器。每个请求通过 ``selectSocketProxy()`` / ``selectHttpProxy()`` 询问切换器使用哪个代理（若无则直连），因此自定义 ``BaseProxySwitcher`` 子类能真正参与每次请求的选路。传入空切换器时将会话恢复为默认的 ``SimpleProxySwitcher``。
    
.. method:: void setCacheManager(std::shared_ptr<HttpCacheManager> cacheManager)

    设置缓存管理器
    
.. method:: std::shared_ptr<HttpCacheManager> cacheManager() const

    获取缓存管理器
    
.. method:: HttpResponse get(const std::string &url)

    发送 HTTP GET 请求
    
    支持多种参数形式：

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

    使用POST方法向web服务器发送HTTP请求。

    类似的函数有很多：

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

    使用 QUERY 方法向 web 服务器发送 HTTP 请求，规范见 `RFC 10008 <https://www.rfc-editor.org/rfc/rfc10008.html>`_。

    QUERY 是一种安全（safe）且幂等（idempotent）的方法：线上格式与 POST 相同
    （输入作为请求体传输），但语义与 GET 相同，因此缓存与自动重试可以安全对待。
    当查询参数过长、难以编码进 URI，或希望查询内容不进访问日志与浏览器历史时，
    QUERY 是正确的选择。

    按 RFC 10008，服务器必须拒绝缺失 ``Content-Type`` 的 QUERY 请求，因此发送
    原始 body 时需显式设置该头。重定向时，QUERY 在 301/302/307/308 下保持方法与
    请求体，仅在 303 下降级为普通 GET。

    类似的函数还有很多：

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

    返回 ``HttpSession::ws(...)`` 最近一次握手失败的错误码。
    最近一次握手成功时返回 ``0``（``WebSocketConnection::NoError``）。
    若因 HTTP 响应状态码不是 101 而失败，返回该 HTTP 状态码。
    若因握手头/Accept 校验失败，返回 ``1002``（``WebSocketConnection::ProtocolError``）。
    若属于传输/请求错误且没有可用 HTTP 状态码，返回 ``-1``。

.. method:: std::string webSocketErrorReason() const

    返回 ``HttpSession::ws(...)`` 最近一次握手失败的错误原因文本。
    空字符串表示无错误。

.. method:: std::shared_ptr<SslConfiguration> sslConfiguration()

    返回 ``HttpSession`` 在 HTTPS 连接中使用的 SSL 配置。

.. method:: void setSslConfiguration(const std::shared_ptr<SslConfiguration> &configuration)

    设置 ``HttpSession`` 在 HTTPS 连接中使用的 SSL 配置。

.. method:: std::shared_ptr<WebSocketConfiguration> webSocketConfiguration()

    返回 ``HttpSession`` 在 WebSocket 连接中使用的配置。

.. method:: void setWebSocketConfiguration(const std::shared_ptr<WebSocketConfiguration> &configuration)

    设置 ``HttpSession`` 在 WebSocket 连接中使用的配置。

3.2 HttpResponse
^^^^^^^^^^^^^^^^

.. method:: qtng::utils::Url url() const

    返回响应 URL。通常与请求 URL 一致，若存在重定向则为最终 URL
    
.. method:: void setUrl(const std::string &url)

    设置响应 URL（由 ``HttpSession`` 内部调用）
    
.. method:: int statusCode() const

    返回 HTTP 状态码（如 200 成功，404 未找到，500 服务器错误）
    
.. method:: void setStatusCode(int statusCode)

    设置状态码（由 ``HttpSession`` 内部调用）
    
.. method:: std::string statusText() const

    返回状态描述文本（如 "OK"、"Not Found"）

.. method:: void setStatusText(const std::string &statusText)

    设置状态描述文本（由 ``HttpSession`` 内部调用）
    
.. method:: std::vector<HttpCookie> cookies() const

    返回响应携带的 cookies
    
.. method:: void setCookies(const std::vector<HttpCookie> &cookies)

    设置 cookies（由 ``HttpSession`` 内部调用）
    
.. method:: HttpRequest request() const

    返回关联的请求对象（重定向时为最新请求）
    
.. method:: std::int64_t elapsed() const

    返回请求总耗时（毫秒），从发起请求到完成解析/出错
    
.. method:: void setElapsed(std::int64_t elapsed)

    设置耗时（由 ``HttpSession`` 内部调用）
    
.. method:: std::vector<HttpResponse> history() const

    返回重定向历史记录（若无重定向则为空列表）
    
.. method:: void setHistory(const std::vector<HttpResponse> &history)

    设置重定向历史（由 ``HttpSession`` 内部调用）
    
.. method:: HttpVersion version() const

    返回 HTTP 版本（当前支持 1.0/1.1）
    
.. method:: void setVersion(HttpVersion version)

    设置 HTTP 版本（由 ``HttpSession`` 内部调用）
    
.. method:: std::string body() const

    以字节数组形式返回响应体。与 ``bodyAsFile()`` 共用同一条路径：若已通过
    ``setBody(std::shared_ptr<FileLike>)`` 设置了流，则读入内存并缓存；再次调用
    直接返回缓存。读完后流被清空，后续 ``bodyFile()`` 返回 ``nullptr``。

    禁止携带响应体的状态码（``1xx``、``204``、``205``、``304``）返回空字符串：
    线上本来就没有响应体，去读只会一直阻塞到对端关闭 keep-alive 连接。``HEAD``
    请求的响应也一样——不管 ``Content-Length`` 声明了多少，线上都没有响应体。

.. method:: void setBody(std::shared_ptr<FileLike> bodyFile)

    把响应体设置为流而不缓冲。服务端 handler 会用 ``sendfile()`` 写出；
    ``size()`` 为负的流会以 chunked 传输编码发送（对没有 chunked 编码的
    ``HTTP/1.0`` 对端则改为连接关闭定界）。``body()`` / ``bodyAsFile()``
    都能看到该流。

.. method:: std::shared_ptr<FileLike> bodyFile() const

    返回 ``setBody(std::shared_ptr<FileLike>)`` 设置的流；响应体在内存中时返回 ``nullptr`` 表示无流。

.. method:: static HttpResponse json(const std::string &json, HttpStatus status = OK)
.. method:: static HttpResponse plain(const std::string &text, HttpStatus status = OK)
.. method:: static HttpResponse redirect(const std::string &location, HttpStatus status = MovedPermanently)
.. method:: static HttpResponse status(HttpStatus status)
.. method:: static HttpResponse file(const Path &path)

    服务端 handler 使用的响应工厂。``json()`` 与 ``plain()`` 会设置对应的
    ``Content-Type`` 与 ``Content-Length`` 头，``redirect()`` 设置 ``Location``
    并留空响应体，``status()`` 生成空响应，``file()`` 打开文件并让响应体成为
    流，从而用 ``sendfile()`` 写出，不会把整个文件读进内存。文件不存在、是目录
    或不可读时返回 404。


    将响应体解析为 JSON 文档
    
.. method:: std::string text()

    将响应体解码为 UTF-8 字符串
    
.. method:: std::string html()

    根据 HTTP 头/HTML 文档检测编码并返回字符串（暂未实现，功能同 text()）
    
.. method:: bool isOk() const

    检测请求是否成功（应首先调用此方法）
    
.. method:: bool hasNetworkError() const

    检测是否发生网络错误
    
.. method:: bool hasHttpError() const

    检测是否发生 HTTP 错误（状态码 >= 400）

.. method:: std::shared_ptr<RequestError> error() const

    返回错误详情对象
    
.. method:: void setError(std::shared_ptr<RequestError> error)

    设置错误对象（由 ``HttpSession`` 内部调用）

.. method:: std::shared_ptr<SocketLike> takeStream(std::string *readBytes)

    当启用流式响应时（``HttpRequest::streamResponse(true)``），获取原始连接对象

3.3 HttpRequest
^^^^^^^^^^^^^^^

.. method:: std::string method() const

    返回 HTTP 方法（GET/POST 等）
    
.. method:: void setMethod(const std::string &method)

    设置 HTTP 方法（支持标准方法及自定义方法）
    
.. method:: qtng::utils::Url url() const

    返回请求 URL
    
.. method:: void setUrl(const std::string &url)

    设置请求 URL（qtng::utils::Url 格式）
    
.. method:: void setUrl(const std::string &url)

    设置请求 URL（字符串格式）
    
.. method:: qtng::utils::UrlQuery query() const

    返回 URL 查询参数
    
.. method:: void setQuery(const std::map<std::string, std::string> &query)

    通过 std::map 设置查询参数
    
.. method:: void setQuery(const qtng::utils::UrlQuery &query)

    通过 qtng::utils::UrlQuery 设置查询参数
    
.. method:: std::vector<HttpCookie> cookies() const

    返回请求携带的 cookies
    
.. method:: void setCookies(const std::vector<HttpCookie> &cookies)

    设置请求 cookies
    
.. method:: std::string body() const

    返回请求体数据

    .. method:: std::string bodyAsString() const

    以内存字符串形式返回请求体。

    内容直接从请求体的 ``FileLike`` 取出,不额外保存副本:只有 ``BytesIO``
    (``setBody(std::string)`` 及其 map/UrlQuery/FormData 辅助构造的正是它)
    无视读取位置、能提供完整内容。其他 ``FileLike`` 流在首次发送时即被消耗,
    这里返回空字符串,调用方需自行倒回流位置后再重试。该方法使会话在跟随
    重定向时能够重新发送 QUERY/POST 请求体。

    .. method:: std::string readBodyAsString(bool *ok = nullptr) const

    读取并返回完整请求体。与 ``bodyAsString()`` 不同，它也会消耗流式请求体，
    因此适合在 ``HttpJunction`` handler 里调用。读取流失败时把 ``ok`` 置为 false。

    .. method:: void setBody(const char *body, size_t size)
    .. method:: void setBody(const std::string &body)

    设置请求的正文。``std::string`` 重载转发到指针/长度形式。
    
    包含多个重载函数：
    
    .. code-block:: c++
        
        void setBody(const FormData &formData);
        void setBody(const std::map<std::string, std::string> form);
        void setBody(const qtng::utils::UrlQuery &form);

.. method:: std::string userAgent() const

    返回请求的用户代理字符串。
    
.. method:: void setUserAgent(const std::string &userAgent)

    设置请求的用户代理字符串。
    
.. method:: int maxBodySize() const

    返回响应的最大正文大小。
    
    注意：此限制应用于响应而非请求。若服务器返回超过此大小的响应，``HttpSession`` 将报告 ``UnrewindableBodyError`` 错误。
    
.. method:: void setMaxBodySize(int maxBodySize)

    设置响应的最大正文大小。
    
    注意：请参考 ``maxBodySize()``。
    
.. method:: int maxRedirects() const

    返回允许的最大重定向次数。设为0将禁用HTTP重定向。
    
    注意：超出此限制时，``HttpSession`` 将报告 ``TooManyRedirects`` 错误。
    
.. method:: void setMaxRedirects(int maxRedirects)

    设置允许的最大重定向次数。
    
    注意：请参考 ``maxRedirects()``。
    
.. method:: HttpVersion version() const

    返回请求的HTTP版本。默认为 ``Unkown``，表示使用 ``HttpSession::defaultVersion()``。
    
    注意：``HttpSession::defaultVersion()`` 默认使用 HTTP 1.1
    
.. method:: void setVersion(HttpVersion version)

    设置请求的HTTP版本。 
    
    注意：请参考 ``version()``。
    
.. method:: bool streamResponse() const

    若为true，表示返回的 ``HttpResponse`` 未读取HTTP内容。
    
    注意：请参考 ``HttpResponse::takeStream()``。
    
.. method:: void setStreamResponse(bool streamResponse)

    设为true以使 ``HttpSession`` 返回未读取HTTP内容的 ``HttpResponse``。
    
    注意：请参考 ``HttpResponse::takeStream()``。
    
.. method:: float tiemout() const

    返回连接超时时间（单位：秒）。
    
    注意：此限制仅作用于连接阶段。可使用 ``qtng::Timeout`` 管理整个请求的超时。
    
.. method:: void setTimeout(float timeout);

    设置连接超时时间。
    
    注意：请参考 ``timeout()``。


3.4 FormData
^^^^^^^^^^^^

``FormData`` 是用于POST的HTTP表单，用于文件上传。

注意：请参考 ``void HttpRequest::setBody(const FormData &formData)``。

.. method:: void addFile(const std::string &name, const std::string &filename, const char *data, size_t dataSize, const std::string &contentType = std::string())
.. method:: void addFile(const std::string &name, const std::string &filename, const std::string &data, const std::string &contentType = std::string())
    
    向表单的 ``name`` 字段添加文件。
    
.. method:: void addQuery(const std::string &key, const std::string &value)

    设置表单 ``name`` 字段的值为 ``value``。

.. method:: static std::string makeBoundary()

    生成随机的 multipart boundary。构造函数调用它以初始化 ``boundary`` 成员。

3.4 HTTP errors
^^^^^^^^^^^^^^^

使用 ``HttpResponse`` 前应检查 ``HttpResonse::isOk()``。若返回false，则响应异常。此时 ``HttpResponse::error()`` 返回以下类型实例：

* RequestError

    所有错误均为请求错误。

* HTTPError

    服务器返回HTTP错误，错误码为 ``HTTPError::statusCode()``。

* ConnectionError

    读写数据时连接中断。

* ProxyError

    无法通过代理连接服务器。

* SSLError

    SSL连接失败（握手错误）。

* RequestTimeout

    读写数据超时。

    ``RequestTimeout`` 同样属于 ``ConnectionError``。

* ConnectTimeout

    连接服务器超时。

    ``ConnectTimeout`` 同时属于 ``ConnectionError`` 和 ``RequestTimeout``。

* ReadTimeout

    读取超时。

    ``ReadTimeout`` 同样属于 ``RequestTimeout``。

* URLRequired

    请求中缺少URL。

* TooManyRedirects

    服务器返回过多重定向响应。

* MissingSchema

    请求URL缺少协议头。

    注意：``HttpSession`` 仅支持 ``http`` 和 ``https``。

* InvalidScheme

    请求URL包含不支持的协议（非 ``http``/``https``）。

* UnsupportedVersion

    不支持的HTTP版本。

    注意：``HttpSession`` 支持 HTTP 1.0、1.1 与 HTTP/2 客户端。HTTP/3 尚未实现。不支持 Server Push。

* InvalidURL

    请求的URL无效。

* InvalidHeader

    服务器返回无效标头。

* ChunkedEncodingError

    服务器返回的分块编码正文错误。

* ContentDecodingError

    无法解码响应正文。

* StreamConsumedError

    读取正文时流已被消耗。

* UnrewindableBodyError

    正文过大无法回卷。

4. Http 服务器
--------------

4.1 Basic Http Server
^^^^^^^^^^^^^^^^^^^^^

4.1.1 BaseHttpRequestHandler
++++++++++++++++++++++++++++++
处理 HTTP 请求的基础类，提供 HTTP 协议解析、响应生成、错误处理等核心功能。

.. method:: BaseHttpRequestHandler()
    :no-index:

    初始化默认参数，HTTP 版本默认为 Http1_1，请求超时时间 requestTimeout 默认 1 小时，最大请求体大小 maxBodySize 默认 32MB，连接状态 closeConnection 初始为 Maybe

.. method:: virtual void handle()

    循环处理请求，直到 closeConnection 标记为 Yes，调用 handleOneRequest() 处理单个请求

.. method:: virtual void handleOneRequest()

    设置超时限制（Timeout timeout(requestTimeout);）,调用 parseRequest() 解析请求头,调用 doMethod() 分发到具体 HTTP 方法处理器

.. method:: virtual bool parseRequest()

    解析请求行（如 GET /path HTTP/1.1）,提取 method、path、version,解析请求头并存储到 headers,处理 Connection 头决定是否保持连接,返回值: true 表示解析成功，false 表示失败（自动发送 400 错误）

.. method:: void doMethod

    http方法分发，所有方法默认返回 501 Not implemented，以下方法都需要子类进行重写具体实现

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

    生成标准错误页面（HTML 格式）,发送错误响应头（状态码、Content-Type 等）,记录错误日志（logError()）

.. method:: void sendCommandLine(HttpStatus status, const std::string &shortMessage)

    发送状态行（如 HTTP/1.1 200 OK）

.. method:: void sendHeader(const std::string &name, const std::string &value)

    添加响应头（自动处理 Connection 逻辑）

.. method:: void sendHeader(KnownHeader name, const std::string &value)

    同sendHeader功能

.. method:: bool endHeader()

    结束头部并发送 \r\n，返回 true 表示成功

.. method:: std::shared_ptr<FileLike> bodyAsFile(bool processEncoding = true)

    根据 Content-Length 或 Transfer-Encoding 读取请求体,自动处理 GZIP/DEFLATE 解压缩（需启用 QTNG_HAVE_ZLIB）,支持分块传输（Chunked Encoding,返回值: 返回可读的 FileLike 对象，包含请求体内容。

.. method:: bool readBody()

    将完整请求体读入 ``body`` 成员，遵循 ``Content-Length`` / ``Transfer-Encoding``、``maxBodySize`` 限制与内容解码（见 ``bodyAsFile()``）。成功返回 true，失败（例如请求体超过配置上限）返回 false。

.. method:: bool writeServerResponse(const HttpResponse &response)

    把响应值写到连接上：状态行、响应头、cookie，最后是响应体。``Content-Length``、传输分帧与 ``Connection`` 头都由响应体和状态码推导得出，因此 body 文件会用 ``sendfile()`` 流式发送，长度未知的流以 chunked 发送（对没有 chunked 编码的 ``HTTP/1.0`` 对端则改为连接关闭定界）。``1xx``/``204``/``304`` 既不带长度也不带响应体，``205`` 显式声明 ``Content-Length: 0``，``HEAD`` 请求不写响应体。写出失败返回 false。

.. method:: static std::string normalizePath(const std::string &path)

    使用严格 URL 解析规范化请求路径：折叠 ``.`` / ``..`` 路径段并保留查询串。例如 ``/a/../b`` 变为 ``/b``，``/a?x=1`` 保持 ``/a?x=1``。

.. method:: bool switchToWebSocket()

    验证 Upgrade: websocket 和 Connection 首部包含 "Upgrade" token（大小写不敏感）,然后返回 101 Switching Protocols 并按 RFC6455 计算 ``Sec-WebSocket-Accept``（``base64(SHA1(sec-websocket-key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"))``）,标记连接升级为 WebSocket

.. method:: virtual void logRequest(HttpStatus status, int bodySize);

    打印客户端地址、请求方法、状态码和响应体大小

.. method:: virtual void logError(HttpStatus status, const std::string &shortMessage, const std::string &longMessage);

    记录错误状态和消息

4.1.2 StaticHttpRequestHandler
+++++++++++++++++++++++++++++++
继承 ``BaseHttpRequestHandler``，处理静态资源请求，支持文件传输、目录列表、自动索引文件检测等功能,内置路径遍历防护、MIME类型自动识别、XSS防护

.. method:: std::shared_ptr<FileLike> serveStaticFiles(const Path &dir, const std::string &subPath)

    根据给定的目录和子路径，返回对应的文件内容或目录列表。 

.. method:: std::shared_ptr<FileLike> listDirectory(const Path &dir, const std::string &displayDir)

    生成目录列表的HTML页面。遍历目录中的文件和子目录，生成带有链接的HTML列表。

.. method:: Path getIndexFile(const Path &dir)

    检查目录中是否存在`index.html`或`index.htm`，如果存在则返回该文件的信息，否则返回空,这决定了当访问目录时是否显示默认索引文件。

.. method:: virtual bool loadMissingFile(const Path &fileInfo);

    默认返回false，子类可以重写这个方法，尝试生成或获取缺失的文件。

4.1.3 SimpleHttpRequestHandler
+++++++++++++++++++++++++++++++
继承 ``StaticHttpRequestHandler``，预配置的静态文件服务器，提供开箱即用的基本 HTTP 文件服务功能。

.. method:: void setRootDir(const Path &rootDir)

    设置允许修改的目录,应确保运行进程对目标目录有读取权限,建议在服务器启动前设置，避免运行时修改导致竞态条件

.. method:: virtual void doGET() override;

    响应Get请求，调用父类的serveStaticFiles方法，进行文件处理

.. method:: virtual void doHEAD() override;

    响应HEAD请求，调用父类的serveStaticFiles方法，进行文件处理

4.1.4 BaseHttpProxyRequestHandler

    实现 HTTP 代理的核心逻辑，支持正向代理和隧道代理（如 HTTPS CONNECT 方法）

.. method:: virtual void logRequest(qtng::HttpStatus status, int bodySize)

    用于记录请求日志,这里是空实现，需要子类进行具体实现

.. method:: virtual void logError(qtng::HttpStatus status, const std::string &shortMessage, const std::string &longMessage)

    用于记录错误日志,这里是空实现，需要子类进行具体实现

.. method:: virtual void logProxy(const std::string &remoteHostName, std::uint16_t remotePort, const HostAddress &forwardAddress,bool success)

    提供代理专用日志接口 logProxy(),默认关闭常规请求日志（避免重复记录）

.. method:: virtual void doMethod()

    HTTP 请求分发入口，根据请求方法决定处理逻辑。检查 method 是否为 CONNECT,其他方法（GET/POST等）走普通代理流程

.. method:: virtual void doCONNECT()

    处理 CONNECT 隧道请求，建立客户端与目标服务器的双向通道。

.. method:: virtual void doProxy()

    处理普通HTTP代理请求，转发客户端请求到目标服务器并返回响应。

.. method:: virtual std::shared_ptr<SocketLike> makeConnection(const std::string &remoteHostName, std::uint16_t remotePort,HostAddress *forwardAddress)

    负责根据传入的remoteHostName（目标主机名）和remotePort（目标端口），创建并初始化一个到目标服务器的Socket连接。此连接将用于后续的HTTP请求转发或HTTPS隧道代理（如CONNECT方法）。

4.2 HttpJunction
^^^^^^^^^^^^^^^^

``HttpJunction`` 是 HTTP 服务的路由表。不必再继承 ``BaseHttpRequestHandler``
并手写路径分支，按「方法 + 路径」注册 handler，直接返回响应值：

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

``JunctionRequestHandler`` 不绑定传输层，可配合 ``TcpServer``、``KcpServer``、
``UtpServer`` 或 ``SslServer`` 使用；它通过 ``server->userData()`` 找到
junction。``dispatch()`` 只读路由表并运行 handler，不依赖 socket，因此 junction
可以直接做单元测试。

匹配规则：

* 方法与路径精确匹配，没有路径参数语法。
* 未注册 ``HEAD`` 时会回落到 ``GET`` handler。此时只写响应头，不写响应体，
  但保留 ``Content-Length`` 头；长度无法预先知道（未知大小的流）时直接省略该头，
  而不是宣告 chunked 却一个块也不写。
* 每个响应都按规则分帧，而不是靠惯例。``1xx`` 与 ``204`` 禁止携带
  ``Content-Length``（RFC 7230 §3.3.2），``304`` 本身没有响应体，因此这三种
  状态既不写长度头也不写 chunked 分帧，合规的客户端只凭状态行就能分帧。
  ``205 Reset Content`` 则会写 ``Content-Length: 0``，这是 RFC 7231 §6.3.6 的要求。
* 只注册了 ``/notes`` 却请求 ``/notes/`` 或反之，返回 301 并保留查询串；
  翻转只在同一方法内判定，两种写法都没有该方法 handler 时返回 405/404，
  而不是把请求重定向到同一个答案。
* 本 junction 上的字面路由优先于同路径的挂载组。
* 路径存在但方法不匹配时返回 405，``Allow`` 头会列出所有可用方法；其余情况
  返回 404。
* 没有 ``Content-Type`` 的 ``QUERY`` 请求返回 400（RFC 10008）。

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

    注册 handler。路径必须以 ``/`` 开头。``all()`` 为所有方法注册同一个
    handler。重复注册会覆盖旧 handler 并打印警告。

.. method:: void use(Middleware middleware)

    添加中间件。中间件由外向内组合：同一 junction 上第一个 ``use()`` 最先执行，
    父 junction 的中间件先于被挂载 junction 的中间件。不调用 ``next`` 直接返回
    响应即可短路。

.. method:: void group(const std::string &prefix, HttpJunction *sub)

    把另一个 junction 挂载到 ``prefix`` 下。子 junction 不被持有，生命周期必须
    覆盖所有 dispatch。``/api/``、``/api`` 与 ``api`` 是同一个前缀。同一个
    junction 可以挂到多个前缀下，路由 handler 看到的是相对挂载点的路径，而
    404/405 handler 看到的是完整请求路径。把 junction 挂到自身会被拒绝，挂载环
    超过 32 层时返回 ``500``。

.. method:: void setNotFoundHandler(Handler handler)
.. method:: void setMethodNotAllowedHandler(Handler handler)
.. method:: void setExceptionHandler(ExceptionHandler handler)

    覆盖默认响应。两个自定义 handler 都会沿挂载链从最深的 junction 向外查找，
    因此一个 API 分组可以自带 404/405 响应体。handler 或中间件抛出的异常会交给
    最深的、设置了异常处理的 junction；都没有设置时 ``dispatch()`` 返回 ``500``。

.. method:: HttpResponse dispatch(const HttpRequest &request)

    解析并执行请求。

.. method:: std::vector<std::string> allowedMethods(const std::string &path) const
.. method:: std::vector<std::string> routes() const

    自省接口。``routes()`` 以 ``"METHOD /完整路径"`` 形式列出所有路由，包含挂载
    的 junction。

.. method:: virtual HttpJunction *junction() const
.. method:: virtual bool writeResponse(const HttpResponse &response)

    ``JunctionRequestHandler`` 的钩子。``junction()`` 默认取
    ``userData<HttpJunction>()``。默认的 ``writeResponse()`` 直接把响应交给
    ``BaseHttpRequestHandler::writeServerResponse()``：响应体文件用 ``sendfile()``
    流式写出，大小未知的流会以 chunked 编码并附带 ``Connection: close``
    （``HTTP/1.0`` 对端没有 chunked 编码，则改为连接关闭定界）。

请求体是流式的：``JunctionRequestHandler`` 把 socket 上的请求体作为
``FileLike`` 交给 handler，因此 ``request.body()`` 可以边读边处理，
``request.readBodyAsString()`` 则一次性读完。handler 没有读完的请求体会在下一个
keep-alive 请求之前被排空。

``HttpResponse::file()`` 与 ``setBody(std::shared_ptr<FileLike>)`` 让静态文件走
流式路径：handler 不需要把文件读进内存。

中间件与挂载可以组合，因此一个 API 分组可以自带鉴权：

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

响应体也可以边生成边发送。``size()`` 为负的流会以 chunked 传输编码发送：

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
^^^^^^^^^^^^^^^^^^^^^^^
SimpleHttpServer : public TcpServer<SimpleHttpRequestHandler>
++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
暂无具体实现

SimpleHttpsServer : public SslServer<SimpleHttpRequestHandler>
++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
暂无具体实现

5. 密码学
---------------

5.1 密码哈希表
^^^^^^^^^^^^^^^^
MessageDigest
++++++++++++++
提供消息摘要（哈希）功能，支持多种哈希算法，允许分块处理数据。``Algorithm`` 枚举为：

* ``Md5`` — MD5，用于校验和与遗留协议（不抗碰撞）
* ``Sha1`` — SHA-1，仅为 WebSocket、BitTorrent、Kademlia 等协议兼容而保留
* ``Sha224``、``Sha256``、``Sha384``、``Sha512`` — SHA-2
* ``Sha3_224``、``Sha3_256``、``Sha3_384``、``Sha3_512`` — SHA-3
* ``Ripemd160`` — RIPEMD-160，用于比特币 HASH160（``RIPEMD160(SHA256(data))``）
* ``Sha512_224``、``Sha512_256`` — 截断的 SHA-512
* ``Blake2s_256``、``Blake2b_512`` — BLAKE2
* ``Sm3`` — SM3

不提供 MD4、Whirlpool。SHA-3、SHA-512/224、SHA-512/256、BLAKE2、SM3、RIPEMD-160 是否可用取决于链接的 OpenSSL/LibreSSL 构建；若算法不可用，构造会失败，``result()`` 返回空字符串。无 OpenSSL/LibreSSL（``QTNG_NO_CRYPTO``）时，软件实现提供 MD5、SHA-1、SHA-224、SHA-256。

.. method:: MessageDigest(Algoritim algo)
    :no-index:

    初始化指定哈希算法的上下文

.. method:: addData(const char *data, size_t len)
.. method:: addData(const std::string &data)
    :no-index:

    将原始字节数据添加到哈希计算，调用 EVP_DigestUpdate 更新上下文，失败则标记错误。
    ``std::string`` 重载转发到指针/长度形式。

.. method:: std::string result()

    结束哈希计算并返回最终摘要，若首次调用，调用 EVP_DigestFinal_ex 结束计算，缓存结果，后续调用直接返回缓存结果，失败返回空 std::string。

.. method:: void update(const char *data, size_t len)
.. method:: void update(const std::string &data)

    同 addData，提供兼容常见哈希接口的方法。
    ``std::string`` 重载转发到指针/长度形式。

.. method:: std::string hexDigest()

    同 result()，返回原始摘要。    

.. method:: std::string digest()

    返回十六进制字符串形式的摘要。

.. method:: static std::string hash(const char *data, size_t dataSize, Algorithm algo)
.. method:: static std::string hash(const std::string &data, Algorithm algo)

    一次性计算数据的哈希值（十六进制）。``std::string`` 重载转发到指针/长度形式。

.. method:: static std::string digest(const char *data, size_t dataSize, Algorithm algo)
.. method:: static std::string digest(const std::string &data, Algorithm algo)

    一次性计算数据的哈希值（原始字节）。``std::string`` 重载转发到指针/长度形式。

.. method:: std::string PBKDF2_HMAC(int keylen, const std::string &password, const std::string &salt,  const MessageDigest::Algorithm hashAlgo = MessageDigest::Sha256, int i = 10000)

    调用 OpenSSL 的 PKCS5_PBKDF2_HMAC 函数生成密钥。

.. function:: std::string hmac(const MessageDigest::Algorithm hashAlgo, const char *key, size_t keySize, const char *data, size_t dataSize)
.. function:: std::string hmac(const MessageDigest::Algorithm hashAlgo, const std::string &key, const std::string &data)

    使用指定摘要算法计算 ``data`` 的 HMAC（RFC 2104）。失败时（摘要不受支持或密钥为空）返回空字符串。需要 OpenSSL/LibreSSL；``QTNG_NO_CRYPTO`` 软件实现中不可用。
    ``std::string`` 重载转发到指针/长度形式。

5.2 对称加密和解密
^^^^^^^^^^^^^^^^^^^^
Clipher
+++++++
提供对称加密/解密功能，支持多种算法（如 AES、DES、ChaCha20 等）和模式（如 CBC、CTR、ECB 等），支持密码派生、填充控制。

.. method:: Cipher(Algorithm alog, Mode mode, Operation operation)
    :no-index:

    初始化加密上下文，通过 getOpenSSL_CIPHER() 获取对应的 OpenSSL EVP_CIPHER。创建 EVP_CIPHER_CTX 上下文，默认启用填充，失败时标记 hasError

.. method:: Cipher *copy(Operation operation)

    以相同算法与模式、指定的操作方向创建新的 Cipher 实例，并深拷贝 key、IV 与填充设置，副本可立即用于加解密。若源 Cipher 无效（未初始化），返回 ``nullptr``。

.. method:: bool isValid()

    检查上下文是否有效,条件：OpenSSL 上下文存在、未发生错误且已初始化。

.. method:: bool isStream()
    
    判断当前加密上下文是否使用流加密模式（如 CFB、OFB、CTR 等）。

.. method:: bool isBlock()
    
    判断是否使用分组加密模式（如 ECB、CBC 等），直接返回 !isStream()。

.. method:: bool setKey(const char *key, size_t keySize)
.. method:: bool setKey(const std::string &key)

    设置原始密钥。``std::string`` 重载转发到指针/长度形式。

.. method:: std::string key()

    返回当前密钥

.. method:: bool setInitialVector(const char *iv, size_t ivSize)
.. method:: bool setInitialVector(const std::string &iv)
    :no-index:

    设置初始化向量（IV）,存储 IV 并初始化上下文。
    ``std::string`` 重载转发到指针/长度形式。

.. method:: std::string initialVector()

    返回当前IV

.. method:: std::string iv()

    同initialVector方法

.. method:: bool setPassword(const std::string &password, const std::string &salt,const MessageDigest::Algorithm hashAlgo = MessageDigest::Sha256, int i = 100000 )

    通过密码派生密钥（PBKDF2-HMAC）,参数：密码、盐值、哈希算法、迭代次数。生成随机盐（可选），调用 PBKDF2_HMAC 派生密钥和 IV。

.. method:: bool setOpensslPassword(const std::string &password, const std::string &salt,const MessageDigest::Algorithm hashAlgo = MessageDigest::Md5,int i = 1)

    兼容 OpenSSL 的密钥派生（EVP_BytesToKey）。参数：密码、盐值（必须 8 字节）、哈希算法、迭代次数。使用传统方法生成密钥，适合解密历史上 ``openssl enc`` 加密的数据（默认 MD5）。OpenSSL 3 命令行默认已改为 SHA-256，需要时传入 ``MessageDigest::Sha256``。

.. method:: std::string addData(const char *data, size_t len)
.. method:: std::string addData(const std::string &data)

    分块处理数据，返回加密/解密后的结果。``std::string`` 重载转发到指针/长度形式。

.. method:: std::string update(const char *data, size_t len)
.. method:: std::string update(const std::string &data)

    分块处理数据，返回加密/解密后的结果。``std::string`` 重载转发到指针/长度形式。

.. method:: std::string finalData();

    结束加密/解密，返回剩余数据。

.. method:: std::string final()

    结束加密/解密，返回剩余数据。

.. method:: std::string saltHeader()

    生成 OpenSSL 格式的盐值头部（Salted__ + 8字节盐）,加密时保存盐值，供解密时使用。

.. method:: static std::pair<std::string, std::string> parseSalt(const char *header, size_t headerSize)
.. method:: static std::pair<std::string, std::string> parseSalt(const std::string &header)

    从 OpenSSL ``Salted__`` 头部解析盐值，返回 ``(盐值, 剩余数据)``。
    ``std::string`` 重载转发到指针/长度形式。

.. method:: bool setPadding(bool padding)

    启用或禁用 PKCS#7 填充：用于控制分组加密算法（如 AES-CBC、DES-ECB）在数据末尾自动添加填充字节的行为,仅对分组加密有效：在流加密模式（如 CTR、CFB）中自动忽略填充设置。

.. method:: bool padding()

    获取启用或禁用 PKCS#7 填充

.. method:: int keySize()

    获取密钥长度

.. method:: int ivSize()

    获取iv长度

.. method:: int blockSize()

    获取block长度

5.3 公钥算法
^^^^^^^^^^^^^^

``PublicKey`` / ``PrivateKey`` 提供两层与“加密/解密”相关的 API。

**``encrypt()`` / ``decrypt()``：面向算法的简便接口**

实现常见的*保密*方向：公钥加密、私钥解密。内部通过对象持有的 ``EVP_PKEY_CTX`` 调用 OpenSSL 的 ``EVP_PKEY_encrypt`` / ``EVP_PKEY_decrypt``。对 RSA 密钥，二者是固定填充的快捷方式：始终使用 ``PKCS1_PADDING``（PKCS#1 v1.5 加密块 type 2），分别等价于 ``rsaPublicEncrypt(data, PKCS1_PADDING)`` 与 ``rsaPrivateDecrypt(data, PKCS1_PADDING)``。对其他支持非对称加密的密钥类型，填充与参数由 OpenSSL 默认行为决定。

若只需标准的公钥加密、且不需要选择填充方式，优先使用 ``encrypt()`` / ``decrypt()``。

**``rsaPublicEncrypt`` 等四个 ``rsa*`` 方法：RSA 专用、语义完整**

RSA 在数学上允许四种不同的原始运算（对应旧版 ``RSA_public_encrypt`` / ``RSA_private_decrypt`` / ``RSA_private_encrypt`` / ``RSA_public_decrypt``）。除常规公钥加密、私钥解密外，还存在*反向*运算——私钥“加密”、公钥“解密/恢复”——用于旧协议兼容、无摘要的原始 PKCS#1 块（与高层 ``sign()`` / ``verify()`` 不同），或从私钥运算结果中恢复明文。PKCS#1 对加密（type 2）与签名（type 1）使用不同的填充格式；部分场景还需要 OAEP 或无填充。

因此单独提供 RSA 专用接口：

- ``rsaPublicEncrypt`` / ``rsaPrivateDecrypt``：保密方向。在 ``PKCS1_PADDING`` 下与 ``encrypt()`` / ``decrypt()`` 相同，但可选择 ``PKCS1_OAEP_PADDING``、``NO_PADDING`` 等填充。
- ``rsaPrivateEncrypt`` / ``rsaPublicDecrypt``：反向方向，分别基于 ``EVP_PKEY_sign`` / ``EVP_PKEY_verify_recover``（不计算摘要）。二者成对使用，不能替代 ``encrypt()`` / ``decrypt()``。

这些方法仅适用于 RSA；对 DSA/EC 密钥调用会失败。

对照一览：

- ``encrypt()`` → 公钥、保密方向，RSA 上固定 ``PKCS1_PADDING``
- ``decrypt()`` → 私钥、保密方向，RSA 上固定 ``PKCS1_PADDING``
- ``rsaPublicEncrypt`` / ``rsaPrivateDecrypt`` → 与上同向，填充可配置
- ``rsaPrivateEncrypt`` / ``rsaPublicDecrypt`` → 反向运算，用于旧版签名/恢复，不是保密加密

5.3.1 PublicKey
++++++++++++++++
加密体系中的核心类，用于管理公钥操作。

.. method:: PublicKey()
    :no-index:

    创建空公钥对象，内部初始化OpenSSL的EVP_PKEY结构

.. method:: PublicKey(const PublicKey &other)
    :no-index:

    深拷贝底层OpenSSL密钥对象（通过EVP_PKEY_dup）,避免多个对象共享同一密钥内存，保证线程安全

.. method:: static PublicKey load(const std::string &data, Ssl::EncodingFormat format = Ssl::Pem)

    创建BIO内存对象读取密钥数据,调用PEM_read_bio_PUBKEY解析PEM格式,生成EVP_PKEY结构并存入PublicKeyPrivate

.. method:: std::string save(Ssl::EncodingFormat format = Ssl::Pem)

    通过PEM_write_bio_PUBKEY将密钥写入BIO对象

.. method:: std::string encrypt(const char *data, size_t dataSize) const
.. method:: std::string encrypt(const std::string &data) const

    使用对象内的 ``EVP_PKEY_CTX`` 做公钥加密（``EVP_PKEY_encrypt``）。RSA 上固定 ``PKCS1_PADDING``（PKCS#1 v1.5 type 2），与默认的 ``rsaPublicEncrypt`` 语义相同。
    ``std::string`` 重载转发到指针/长度形式。

.. method:: std::string rsaPublicEncrypt(const char *data, size_t dataSize, RsaPadding padding = PKCS1_PADDING) const
.. method:: std::string rsaPublicEncrypt(const std::string &data, RsaPadding padding = PKCS1_PADDING) const
    :no-index:

    使用 RSA 公钥加密（``EVP_PKEY_encrypt``），复用对象内的 ``EVP_PKEY_CTX``。``PKCS1_PADDING`` 兼容性最好（默认）；``PKCS1_OAEP_PADDING`` 更安全，推荐新协议使用；``NO_PADDING`` 需自行处理填充。
    ``std::string`` 重载转发到指针/长度形式。

.. method:: std::string rsaPublicDecrypt(const char *data, size_t dataSize, RsaPadding padding = PKCS1_PADDING) const
.. method:: std::string rsaPublicDecrypt(const std::string &data, RsaPadding padding = PKCS1_PADDING) const
    :no-index:

    使用 RSA 公钥做原始解密/恢复（``EVP_PKEY_verify_recover``），复用对象内的 ``EVP_PKEY_CTX``。对应旧版 ``RSA_public_decrypt``，以及私钥侧的 ``rsaPrivateEncrypt``。``PKCS1_PADDING`` 是签名用的 PKCS#1 v1.5 **type 1**（``00 01 FF..00``），不是加密用的 type 2；未设置 ``signature_md``，因此不会封装或剥离 DigestInfo。支持 ``PKCS1_PADDING``（默认）与 ``NO_PADDING``。
    ``std::string`` 重载转发到指针/长度形式。

.. method:: bool verify(const char *data, size_t dataSize, const char *hash, size_t hashSize, MessageDigest::Algorithm hashAlgo)
.. method:: bool verify(const std::string &data, const std::string &hash, MessageDigest::Algorithm hashAlgo)

    使用指定哈希算法（如SHA256）处理数据,对比签名哈希值与计算值,返回true表示验证通过。
    ``std::string`` 重载转发到指针/长度形式。

.. method:: Algorithm algorithm()

    枚举类型标识密钥类型（RSA/DSA/EC）

.. method:: int bits()

    返回密钥长度，2048位RSA密钥返回2048

.. method:: PublicKey &operator=(const PublicKey &other)

    重载=,约等于拷贝构造函数

.. method:: bool operator==(const PublicKey &other) 

    重载==

.. method:: bool operator==(const PrivateKey &)

    重载==

.. method:: bool operator!=(const PublicKey &other)

    重载!=

.. method:: bool operator!=(const PrivateKey &)

    重载!=

.. method:: std::string digest(MessageDigest::Algorithm algorithm = MessageDigest::Sha256)

    生成唯一指纹（如SHA256哈希）用于密钥校验

.. method:: bool isNull()

    密钥判空检验

.. method:: bool isValid()

    密钥有效性检验

5.3.2 PrivateKey
+++++++++++++++++
封装私钥操作，包括密钥生成、签名、解密及特定于私钥的加密操作。

.. method:: PrivateKey()    
    :no-index:

    默认构造函数

.. method:: PrivateKey(const PrivateKey &other)
    :no-index:

    拷贝构造函数

.. method:: PrivateKey(PrivateKey &&other)
    :no-index:

    移动构造函数

.. method:: PrivateKey &operator=(const PublicKey &other)

    拷贝构造函数

.. method:: PrivateKey &operator=(const PrivateKey &other)

    拷贝构造函数
.. method:: bool operator==(const PrivateKey &other) 

    重载==运算符

.. method:: bool operator==(const PublicKey &) 

    重载==运算符

.. method:: bool operator!=(const PrivateKey &other) 

    重载!=运算符

.. method:: bool operator!=(const PublicKey &)

    重载!=运算符

.. method:: PublicKey publicKey()

    提取当前私钥对应的公钥。

.. method:: std::string sign(const char *data, size_t dataSize, MessageDigest::Algorithm hashAlgo)
.. method:: std::string sign(const std::string &data, MessageDigest::Algorithm hashAlgo)

    使用私钥对数据进行签名。``std::string`` 重载转发到指针/长度形式。

.. method:: std::string decrypt(const char *data, size_t dataSize) const
.. method:: std::string decrypt(const std::string &data) const

    使用私钥解密数据。初始化解密上下文：EVP_PKEY_decrypt_init。RSA 上固定 ``PKCS1_PADDING``，对应 ``encrypt()``。
    ``std::string`` 重载转发到指针/长度形式。

.. method:: std::string rsaPrivateEncrypt(const char *data, size_t dataSize, RsaPadding padding = PKCS1_PADDING) const
.. method:: std::string rsaPrivateEncrypt(const std::string &data, RsaPadding padding = PKCS1_PADDING) const
    :no-index:

    使用 RSA 私钥做原始加密（``EVP_PKEY_sign``，无摘要），复用对象内的 ``EVP_PKEY_CTX``。对应旧版 ``RSA_private_encrypt``，以及公钥侧的 ``rsaPublicDecrypt``。支持 ``PKCS1_PADDING``（默认）与 ``NO_PADDING``。
    ``std::string`` 重载转发到指针/长度形式。

.. method:: std::string rsaPrivateDecrypt(const char *data, size_t dataSize, RsaPadding padding = PKCS1_PADDING) const
.. method:: std::string rsaPrivateDecrypt(const std::string &data, RsaPadding padding = PKCS1_PADDING) const
    :no-index:

    使用 RSA 私钥解密（``EVP_PKEY_decrypt``），复用对象内的 ``EVP_PKEY_CTX``。支持 ``PKCS1_PADDING``（默认）、``PKCS1_OAEP_PADDING`` 与 ``NO_PADDING``。
    ``std::string`` 重载转发到指针/长度形式。

.. method:: static PrivateKey generate(Algorithm algo, int bits)

    通过 ``EVP_PKEY_keygen`` 生成指定算法和长度的私钥（RSA/DSA）。

.. method:: static PrivateKey load(const std::string &data, Ssl::EncodingFormat format = Ssl::Pem,const std::string &password = std::string())

    从 PEM/DER 格式加载私钥，支持密码解密

.. method:: std::string save(Ssl::EncodingFormat format = Ssl::Pem, const std::string &password = std::string())

    核心功能是序列化私钥，支持密码加密（需配合有效加密算法）,依赖 PrivateKeyWriter 处理 OpenSSL 底层细节，需完善 DER 格式和默认加密逻辑。

.. method:: std::string savePublic(Ssl::EncodingFormat format = Ssl::Pem)

    直接复用公钥的保存逻辑，确保输出仅包含公钥信息，无需处理密码，始终以明文形式保存。

5.3.3 PasswordCallback
+++++++++++++++++++++++
加密解密进度获取

.. method:: virtual std::string get(bool writing) = 0;

    获取加密解密进度，需子类进行重写实现

5.3.4 PrivateKeyWriter
+++++++++++++++++++++++
非对称加密密钥（如 RSA、DSA 密钥）序列化为特定格式（PEM/DER），支持加密私钥并保存到文件或内存。其核心职责是提供灵活的配置选项（加密算法、密码、是否仅保存公钥）并调用 OpenSSL 函数完成序列化。

.. method:: PrivateKeyWriter(const PrivateKey &key)
    :no-index:

    拷贝构造函数，通过私钥构造

.. method:: PrivateKeyWriter(const PublicKey &key)
    :no-index:

    拷贝构造函数，通过公钥构造

.. method:: PrivateKeyWriter &setCipher(Cipher::Algorithm algo, Cipher::Mode mode)

    指定加密私钥的算法（如 AES-256-CBC）,若不调用此方法，默认不加密（Cipher::Null）。

.. method:: PrivateKeyWriter &setPassword(const std::string &password)

    提供加密私钥所需的密码，直接传递获取。

.. method:: PrivateKeyWriter &setPassword(std::shared_ptr<PasswordCallback> callback)

    提供加密私钥所需的密码，通过回调动态获取。

.. method:: PrivateKeyWriter &setPublicOnly(bool publicOnly)

    强制仅保存公钥，即使传入的是私钥,从私钥提取公钥并保存。

.. method:: std::string asPem()

    将密钥序列化为 PEM 格式，支持加密私钥。

.. method:: std::string asDer()

    未完全实现，返回空数据,将密钥序列化为 DER 格式，支持 PKCS#8 加密。

.. method:: bool save(const std::string &filePath)

    将密钥保存到文件，默认使用 PEM 格式。

5.3.5 PrivateKeyReader
+++++++++++++++++++++++
负责从文件或内存数据中加载私钥或公钥，支持处理加密的私钥文件（通过密码或回调函数）。

.. method:: PrivateKeyReader()
    :no-index:

    初始化,生成PrivateKey对象

.. method:: ethod:: PrivateKeyReader &setPassword(const std::string &password)

    设置直接密码，用于解密加密的私钥。

.. method:: PrivateKeyReader &setPassword(std::shared_ptr<PasswordCallback> callback)

    设置密码回调对象，用于动态获取密码（例如 GUI 输入）。

.. method:: PrivateKeyReader &setFormat(Ssl::EncodingFormat format)

    指定输入数据的编码格式。``readPublic()`` 同时支持 ``Ssl::Pem`` 与 ``Ssl::Der``；私钥读取仍仅支持 PEM。

.. method:: PrivateKey read(const char *data, size_t dataSize)
.. method:: PrivateKey read(const std::string &data)

    从内存中的字节数组读取私钥（PEM）。``std::string`` 重载转发到指针/长度形式。

.. method:: PublicKey readPublic(const char *data, size_t dataSize)
.. method:: PublicKey readPublic(const std::string &data)

    从内存中的字节数组读取公钥（PEM 或 DER）。``std::string`` 重载转发到指针/长度形式。

.. method:: PrivateKey read(const std::string &filePath)

    从文件读取私钥。

.. method:: PublicKey readPublic(const std::string &filePath)

    从文件读取公钥。

5.4 证书和证书请求
^^^^^^^^^^^^^^^^^^^
5.4.1 Certificate
++++++++++++++++++
封装证书操作，提供接口如加载/保存证书、获取证书信息、生成证书等。

.. method:: Certificate()
    :no-index:

    构造函数，进行初始化操作

.. method:: Certificate(const Certificate &other)
    :no-index:

    复制构造函数，进行初始化操作

.. method:: Certificate(Certificate &&other)
    :no-index:

    移动构造函数，进行初始化操作

.. method:: static Certificate load(const std::string &data, Ssl::EncodingFormat format = Ssl::Pem)

    从PEM或DER格式的字节流加载证书。

.. method:: static Certificate generate(const PublicKey &publickey, const PrivateKey &caKey, MessageDigest::Algorithm signAlgo,long serialNumber, const qtng::utils::DateTime &effectiveDate, const qtng::utils::DateTime &expiryDate,const std::multimap<SubjectInfo, std::string> &subjectInfoes)

    生成新的X.509证书，用CA私钥签名。

.. method:: static Certificate selfSign(const PrivateKey &key, MessageDigest::Algorithm signAlgo, long serialNumber,const qtng::utils::DateTime &effectiveDate, const qtng::utils::DateTime &expiryDate,const std::multimap<Certificate::SubjectInfo, std::string> &subjectInfoes)

    自签名快捷方法，作用是调用generate方法

.. method:: std::string save(Ssl::EncodingFormat format = Ssl::Pem)

    将证书保存为PEM或DER格式。

.. method:: std::string digest(MessageDigest::Algorithm algorithm = MessageDigest::Sha256)

    计算证书DER数据的哈希值（如SHA-256）。

.. method:: qtng::utils::DateTime effectiveDate() const

    在 CertificatePrivate::init 中解析 X509_get0_notBefore 和 X509_get0_notAfter。

.. method:: qtng::utils::DateTime expiryDate() const

    在 CertificatePrivate::init 中解析 X509_get0_notBefore 和 X509_get0_notAfter。

.. method::  std::stringList subjectInfo(SubjectInfo subject)

    通过 X509_get_subject_name 和 X509_get_issuer_name 获取 X509_NAME，解析为键值对。

.. method:: std::stringList subjectInfo(const std::string &attribute)

    通过 X509_get_subject_name 和 X509_get_issuer_name 获取 X509_NAME，解析为键值对。    

.. method::PublicKey publicKey()

    获取公钥

.. method::std::string serialNumber()

    获取序列号

.. method:: bool isBlacklisted()

    检查证书是否在预定义的黑名单中（如Comodo事件中的恶意证书）。

.. method:: bool isNull()

    检查证书是否为空

.. method:: bool isValid()

    检查证书的有效性（是否为空或者在预定义的黑名单内）

.. method:: std::string toString()

    将证书以字符串的方式进行返回

.. method:: std::string version()

    返回当前证书版本

.. method:: bool isSelfSigned()

    调用 X509_check_issued 检查证书是否由自身签发。

5.4.2 CertificateRequest
+++++++++++++++++++++++++
请求证书

.. method:: certificate()
    :no-index:

    返回与证书请求关联的 Certificate 对象。

5.5 TLS密码套件
^^^^^^^^^^^^^^^^^
5.5.1 SslCipher
++++++++++++++++
SSL/TLS 连接中使用的加密套件（Cipher Suite），包含加密算法、协议版本、密钥交换方法等详细信息。
.. method:: SslCipher();

    默认构造函数

.. method:: SslCipher(const std::string &name);

    构造函数，通过名称进行构造

.. method:: SslCipher(const std::string &name, Ssl::SslProtocol protocol);

    构造函数，通过名称和协议进行构造

.. method:: SslCipher(const SslCipher &other);

    拷贝构造函数

.. method:: std::string authenticationMethod()

    返回密钥认证方法（如 RSA）。

.. method:: std::string encryptionMethod()

    返回具体加密算法。

.. method:: bool isNull()

    判断对象是否有效（如构造函数未找到匹配项时返回 true）。

.. method:: std::string keyExchangeMethod()

    返回密钥交换方法（如 ECDHE）。

.. method:: std::string name()

    直接返回私有类中存储的名称。

.. method:: Ssl::SslProtocol protocol()

    直接返回私有类中存储的协议枚举值。

.. method:: std::string protocolString()

    直接返回私有类中存储的协议字符串。

.. method:: int supportedBits()

    返回加密位数。

.. method:: int usedBits()

    返回加密位数。

.. method:: inline bool operator!=(const SslCipher &other)

    通过名称和协议判断两个加密套件是否相同，而非比较所有属性。

.. method:: SslCipher &operator=(SslCipher &&other)

    通过名称和协议判断两个加密套件是否相同，而非比较所有属性。

.. method:: SslCipher &operator=(const SslCipher &other)

    通过名称和协议判断两个加密套件是否相同，而非比较所有属性。

.. method:: void swap(SslCipher &other)

    交换两个加密套件

.. method:: bool operator==(const SslCipher &other)

    通过名称和协议判断两个加密套件是否相同，而非比较所有属性。

5.5.2 SslConfiguration
++++++++++++++++++++++

``SslConfiguration`` 保存 TLS 上下文设置。除证书、校验模式与 ALPN 外，它还暴露协议版本、
密钥交换组列表和后量子策略，便于应用查看并改变实际协商的内容。

.. method:: static std::vector<SslCipher> supportedCiphers()

    返回链接后端支持的全部加密套件。结果来自一个临时上下文，与任何活动连接无关。

.. method:: Ssl::SslProtocol sslProtocol() const
.. method:: void setSslProtocol(Ssl::SslProtocol protocol)

    读取或设置协议版本策略。默认 ``Ssl::UnknownProtocol`` 保持既有行为（吃后端默认值，
    同时禁用 TLS 1.0，安全模式下再禁用 TLS 1.1）。显式取值会映射为
    ``SSL_CTX_set_min_proto_version()`` / ``SSL_CTX_set_max_proto_version()``：

    +----------------------------+-------------------------------------------------------------+
    | 取值                       | 效果                                                        |
    +============================+=============================================================+
    | ``UnknownProtocol``        | 后端默认，不覆盖 min/max。                                  |
    +----------------------------+-------------------------------------------------------------+
    | ``TlsV1_0`` .. ``TlsV1_3`` | 精确版本：min = max = 该版本。                              |
    +----------------------------+-------------------------------------------------------------+
    | ``TlsV1_0OrLater`` 等      | 只设下限，上限交给后端。                                    |
    +----------------------------+-------------------------------------------------------------+
    | ``AnyProtocol``            | 清除 min/max 上下限；SSLv2/SSLv3 仍保持禁用。               |
    +----------------------------+-------------------------------------------------------------+
    | ``SecureProtocols``        | 下限为 TLS 1.2。                                            |
    +----------------------------+-------------------------------------------------------------+
    | ``SslV2`` / ``SslV3`` /    | 直接拒绝：这些版本在所有受支持的后端里都被编译移除，因此不  |
    | ``TlsV1SslV3``             | 创建上下文，握手失败，而不是静默升级到更高版本。            |
    +----------------------------+-------------------------------------------------------------+

    .. note::

        ``Ssl::TlsV1_1`` 过去与 ``TlsV1_0OrLater`` 数值相同：一个弃用别名夹在枚举中间，
        导致后续隐式取值错位。别名已移到末尾，``TlsV1_1`` 及其后所有取值的数值都加了 1，
        保存过旧整数值的代码需要重新编译。

.. method:: std::vector<std::string> groups() const
.. method:: void setGroups(const std::vector<std::string> &groups)

    读取或设置密钥交换组偏好，使用后端的组名（例如 ``X25519MLKEM768``、``X25519``、
    ``P-256``）。后端不认识的组名会被丢弃并写调试日志，因此部分有效的列表仍可正常工作。
    若整个列表一个都不被支持，则视为配置错误、不创建上下文：静默放宽到后端默认值会
    放行调用方本想排除的组。
    该列表非空时优先于 ``postQuantumPolicy()``。

.. method:: Ssl::PostQuantumPolicy postQuantumPolicy() const
.. method:: void setPostQuantumPolicy(Ssl::PostQuantumPolicy policy)

    常见场景的便捷策略，仅在 ``groups()`` 为空时生效：

    +---------------------------+-------------------------------------------------------------+
    | 策略                      | 行为                                                        |
    +===========================+=============================================================+
    | ``PreferPostQuantum``     | 默认值。后端认识 ``X25519MLKEM768`` 时优先提供，并以经典组  |
    |                           | 兜底；否则完全不设置，保留后端默认值。                      |
    +---------------------------+-------------------------------------------------------------+
    | ``RequirePostQuantum``    | 只提供 ``X25519MLKEM768``。后端不支持或对端没有 PQ 组时，   |
    |                           | 握手直接失败，不回退。                                      |
    +---------------------------+-------------------------------------------------------------+
    | ``DisablePostQuantum``    | 只提供经典组（``X25519``、``P-256`` 等）。                  |
    +---------------------------+-------------------------------------------------------------+

    默认 ``PreferPostQuantum``：对端支持混合组时，可抵御"先存后解"；否则退化为经典密钥
    交换。注意证书与签名仍是经典算法，后量子化的只是密钥交换。

5.6 Noise 协议
^^^^^^^^^^^^^^

提供 Noise Protocol Framework 的精简实现，支持 ``XX`` / ``IK`` / ``XK`` / ``KK`` 握手，以及
``psk0``–``psk3`` 修饰符。AEAD 可选 ``ChaCha20-Poly1305``（默认，协议名分量 ``ChaChaPoly``）
或 ``AES-256-GCM``（``AESGCM``；头文件 ``qtng/noise.h``，经 ``Aead`` 实现）。哈希由
``NoiseHash`` 选择：``SHA256``（默认）、``SHA512``、``BLAKE2s``、``BLAKE2b``。协议名为
``Noise_<pattern>[pskN]_25519_<cipher>_<hash>``。

握手模式（X25519）：

* ``XX``（``Noise_XX_25519_*_*``）— 3 条消息；双方事先无需对端静态公钥，握手中互相认证静态密钥。
* ``IK``（``Noise_IK_25519_*_*``）— 2 条消息；发起方必须事先提供响应方静态公钥。
* ``XK``（``Noise_XK_25519_*_*``）— 3 条消息；发起方必须事先提供响应方静态公钥，发起方静态钥在第 3 条消息中给出。
* ``KK``（``Noise_KK_25519_*_*``）— 2 条消息；双方都必须事先提供对端静态公钥。

哈希是 ``NoiseConfig::hash()``（默认 ``Sha256``）：

* ``Sha256``（HASHLEN 32）与 ``Sha512``（HASHLEN 64）— 协议名后缀 ``SHA256`` / ``SHA512``。
* ``Blake2s``（HASHLEN 32）与 ``Blake2b``（HASHLEN 64）— 后缀 ``BLAKE2s`` / ``BLAKE2b``。
  是否可用取决于链接的 OpenSSL/LibreSSL 构建；若摘要不可用，``initialize()`` 立即失败，
  ``errorString()`` 说明该哈希不可用（不要带着空握手哈希继续）。
* 密码密钥仍为 32 字节（HASHLEN 为 64 时 Truncate-32）。``handshakeHash()`` 长度为 HASHLEN。

PSK 不是独立 pattern，而是 ``NoisePskModifier``（``None`` / ``Psk0``–``Psk3``）：

* 协议名变为 ``Noise_<pattern>pskN_25519_*_*``（例如 ``Noise_XXpsk0_...``、``Noise_IKpsk2_...``）。
* 完整协议名由 ``noiseProtocolName()`` / ``parseNoiseProtocolName()`` /
  ``applyNoiseProtocolName()`` 处理：``Noise_XXpsk0_25519_ChaChaPoly_SHA256``。
  ``parseNoiseProtocolName()`` 匹配 ``noiseProtocolName()`` 且 ``initialize()`` 允许的组合
  （非法 PSK 槽位拒绝）；``applyNoiseProtocolName()`` 把结果写入 ``NoiseConfig``
  （pattern、PSK 修饰符、cipher、hash）。
* ``psk0`` 在第 1 条握手消息的 token 之前做 ``MixKeyAndHash``；``pskN``（N>0）在第 N 条消息其余 token 之后、payload AEAD 之前。
* 2 条消息的 pattern（``IK`` / ``KK``）允许 ``psk0``–``psk2``；3 条消息的（``XX`` / ``XK``）允许 ``psk0``–``psk3``。
* PSK 必须恰好 32 字节；非空 PSK 必须带修饰符，带修饰符则 PSK 不得为空。
* 使用 PSK 时，``e`` token 在 ``MixHash`` 之后额外 ``MixKey(e.public_key)``（Noise 规范）。

* ``NoiseKey`` — X25519 密钥对生成、从私钥导入、DH。
* ``NoiseConfig`` — ``initialize()`` 的握手选项。``NoiseConfig()`` / ``NoiseConfig("")``
  会生成本地静态密钥（不支持无本地静态钥的 N 模式）。``NoiseConfig(NoiseKey)`` 原样拷贝密钥对，
  含空/无效。默认：``XX`` / 发起方 / ChaCha20-Poly1305 / ``Sha256`` / 无 PSK。
  按需设置 ``remoteStaticPublic``、``psk`` + ``pskModifier``、``prologue``、``cipher``、``hash``。
* ``NoiseCipherState`` — 通过 ``Aead`` 做 AEAD（``ChaCha20Poly1305`` 或 ``Aes256Gcm``），Noise 风格 12 字节 nonce
  （4 字节零 + 8 字节计数器：ChaChaPoly 小端，AESGCM 大端）。``split()`` 后 send / recv 各持独立计数器。
  ``encryptWithAd`` 始终从计数器取号并在成功后自增（无显式 nonce 加密重载）；``outNonce`` 返回所用值供
  线上包头（``NoiseDatagram`` / WireGuard 式 UDP：发送端单调递增、counter 写入包内）。两参数
  ``decryptWithAd`` 顺序使用并递增计数器（握手 / ``NoiseSocket``）。重载
  ``decryptWithAd(ad, ciphertext, nonce)`` 用包内 nonce 解密，
  **不**推进该计数器（UDP 接收 / 乱序）；本层不做防重放。
  传输 nonce 范围为 ``0 .. MaxNonce``（``2^64-2``）；``n`` 超过 ``MaxNonce`` 后
  ``EncryptWithAd`` / ``DecryptWithAd`` 失败。``setNonce(n)`` 仅接受 ``n <= MaxNonce``，
  超出时忽略并记录 warning。``2^64-1`` 保留给 ``rekey()``
  （``ENCRYPT(k, 2^64-1, zerolen, zeros)``），不用作传输 nonce。
  ``rekey()`` 按 Noise 规范替换密钥，并将 nonce 重置为 0（Noise 规范 ``Rekey``）。
* ``NoiseHandshakeState`` — XX / IK / XK / KK 握手状态机；``initialize(const NoiseConfig &)``
  对 ``prologue`` 做 ``MixHash``（含空 prologue），仅接受 32 字节密钥的 ``ChaCha20Poly1305`` /
  ``Aes256Gcm``（拒绝 AES-128-GCM）；若选择 ``Blake2s`` / ``Blake2b`` 而 OpenSSL/LibreSSL 未提供
  则立即失败。完成后调用 ``split()`` 得到传输层收发密码状态；``handshakeHash()`` 可用于通道绑定。
  IK/XK 发起方以及 KK 的两端必须提供对端静态公钥；若预先提供了期望的远端静态公钥且握手中解密出的不符，握手失败。
* ``NoiseDatagram`` — 同一套握手与传输，但是编解码器：调用方自己持有套接字（UDP 等），
  只把报文字节送进取出。``writeHandshake`` / ``readHandshake`` 处理 Noise 握手消息；
  完成后 ``encrypt`` / ``decrypt`` 使用 ``[8 字节大端 nonce][密文||tag]``。接收方用包内
  nonce 做 AEAD（允许乱序到达），再按 WireGuard / RFC 6479 的 8192 位滑动窗口拒绝重放
  和已滑出窗口的 nonce。未通过认证的包不会改窗口。收发在 WireGuard 的
  ``REJECT_AFTER_MESSAGES``（``2^64 - 8129``）处停止。
  本类不调用 ``Socket``、``DatagramLink`` 或任何其它 I/O 类型。会话对象不可拷贝：拷贝会
  复制 nonce 计数器，导致密钥流重用。可以移动，以便把已完成握手的会话交给另一个对象。
  可运行示例见 ``examples/noise-udp/``（由 ``CoroutineGroup`` 启动的两个 worker
  协程各自持有 UDP ``Socket``，由 ``performNoiseHandshake()`` 辅助函数驱动握手消息交换）。
* ``NoiseSocket`` — 与 ``SslSocket`` 同类：在可靠流（TCP 等）上跑 Noise。握手由
  ``NoiseHandshakeState`` 完成；传输层用顺序 ``NoiseCipherState``（自增 nonce，线上不传 nonce，
  不做防重放）。每个 Noise 消息在 backend 上加 2 字节大端长度前缀（传输为 ``密文||tag``，
  握手为原始 Noise 握手字节）。``send`` / ``sendall`` / ``recv`` / ``recvall`` 为字节流接口。
  它本身不是 ``SocketLike``；需要 ``SocketLike`` 时用 ``asSocketLike()`` 包装。

.. code-block:: c++

    NoiseKey alice = NoiseKey::generate();
    NoiseKey bob = NoiseKey::generate();
    auto client = make_shared<NoiseSocket>(asSocketLike(tcpClient));
    auto server = make_shared<NoiseSocket>(asSocketLike(tcpServer));
    NoiseConfig clientCfg(alice.privateKey());  // XX 发起方，SHA-256，ChaChaPoly
    NoiseConfig serverCfg(bob.privateKey());
    serverCfg.role = NoiseRole::Responder;
    client->initialize(clientCfg);
    server->initialize(serverCfg);
    // 两端分别调用 handshake() 后即可 sendall / recv
    // 需要 SocketLike 时：asSocketLike(client)

    NoiseDatagram udpClient;
    NoiseDatagram udpServer;
    udpClient.initialize(clientCfg);
    udpServer.initialize(serverCfg);
    udpClient.writeHandshake("hello", &packet);
    udpSocket.sendto(packet, peerAddr, peerPort);  // I/O 由调用方完成
    packet = udpSocket.recvfrom(65535, &from, &fromPort);
    udpServer.readHandshake(packet, &payload);
    // 握手完成后：sendto(udpClient.encrypt(plain), ...)

5.7 AEAD 与 HKDF 辅助接口
^^^^^^^^^^^^^^^^^^^^^^^^^^

头文件 ``qtng/aead.h`` 提供可复用的加密原语（供 QUIC 使用，也可直接给应用调用）：

* ``Aead`` — AES-128-GCM、AES-256-GCM、ChaCha20-Poly1305 的 seal/open（含 AAD）；
  密文布局为 ``ciphertext || tag``。``NoiseCipherState`` 使用其中的 AES-256-GCM 与
  ChaCha20-Poly1305（Noise 规范要求 32 字节密钥，不使用 AES-128-GCM）。
* ``hkdfExtract`` / ``hkdfExpand`` / ``hkdf`` — RFC 5869 HKDF。
* ``hkdfExpandLabel`` — TLS 1.3 / QUIC 的 ``HKDF-Expand-Label``（带 ``tls13 `` 前缀）。
* ``aesEcbEncryptBlock`` — 单块 AES-ECB，用于 QUIC header protection mask。

6. 配置和构建
--------------
6.1 事件循环（Unix 上使用 libev）
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

在 Unix 系统上，qtng 使用 libev 作为事件循环后端。CMake 会自动选择最佳机制：

1. **操作系统判断**：Linux、macOS 等非 Windows Unix 目标启用 libev 后端。

2. **后端选择**：检测 ``epoll_ctl`` 或 ``kqueue``。

   * Linux（epoll）：``EV_USE_EPOLL=1``、``EV_USE_EVENTFD=1``
   * BSD（kqueue）：``EV_USE_KQUEUE=1``
   * 否则回退到 ``poll()``

   宏 ``QTNG_USE_EV`` 表示正在使用 libev。

3. **源码集成**：libev 位于 ``src/ev/``；Unix 上由 ``src/eventloop_ev.cpp`` 实现事件循环。

4. **Windows**：使用独立的 Windows 事件循环实现。在 Windows 上以 Qt 5.6（最后一个支持 XP 的 Qt）构建 Qt 兼容层时，检测到的 Qt 版本会自动选定 XP API 级别：它把核心与兼容层目标的 ``WINVER`` 与 ``_WIN32_WINNT`` 固定为 ``0x0501``，从而使头文件隐藏 Vista 及更高版本的 API，并把 XP 回退路径（``GetTickCount()``、``CancelIo()``）编译进去。这只是编译期的选择；要让可执行文件能在 XP 上加载，还需由工具链把 PE 子系统版本设为 5.1（32 位 XP）。


6.2 SSL/TLS 配置
^^^^^^^^^^^^^^^^

6.2.1 构建时的 TLS 库选择
+++++++++++++++++++++++++

CMake 按如下顺序选择 TLS/加密库：

* 若 ``QTNG_DISABLE_CRYPTO=ON``，跳过加密并定义 ``QTNG_NO_CRYPTO``。
* 否则若已初始化含可用源码的 ``3rdparty/libressl`` git 子模块，自动构建并链接内置 LibreSSL。在 Linux 上静态链接时，``qtnetworkng`` 目标会通过 ``--exclude-libs`` 向最终链接传播，隐藏 ``libcrypto.a`` / ``libssl.a`` 的导出符号，避免 ``dlopen`` 加载的插件（例如 Qt 平台主题经 ``libssh``）误绑定到内嵌副本而非系统 ``libcrypto``。
* 否则调用 ``find_package(OpenSSL 1.1.1 QUIET)``；找到则链接系统 OpenSSL（Noise 需要 1.1.1+ 的 X25519 raw key API）。
* 若 LibreSSL 与 OpenSSL 皆不可用，CMake 发出警告并继续构建（``QTNG_NO_CRYPTO``）：不编译 TLS/SSL、Noise、AEAD、QUIC。``MessageDigest`` 仍通过软件实现支持 MD5/SHA-1/SHA-224/SHA-256。

可选协议模块（默认关闭；用 ``-DQTNG_WITH_*=ON`` 开启）：

* ``QTNG_WITH_HTTP2`` — HTTP/2 客户端与 HPACK
* ``QTNG_WITH_QUIC`` — QUICv1 传输层 MVP（无加密时强制关闭）
* ``QTNG_WITH_HTTP3`` — HTTP/3 占位实现（无 QUIC 时强制关闭）
* ``QTNG_WITH_BT`` — BitTorrent 下载栈（``TorrentSession``；bencode 与 DHT 仍在默认构建中）
* ``QTNG_WITH_SSH`` — SSH 协议（``SshServer``/``SshClient``；无加密时强制关闭）

未使用内置 LibreSSL 时，Debian/Ubuntu 可安装 ``libssl-dev`` 开发包。

OpenSSL 和 LibreSSL 会在首次使用时自行初始化，并在整个进程生命周期内保持可用。应用程序无需调用 qtng 专用的初始化或清理函数。


6.3 安装 qtng
^^^^^^^^^^^^^

构建完成后，使用 CMake 安装头文件与静态库：

.. code-block:: bash

    cmake --install . --prefix /usr/local

典型目录布局：

* ``${prefix}/include/qtng.h`` — 总头文件（``#include <qtng.h>``）
* ``${prefix}/include/qtng/`` — 各模块头文件（``coroutine.h``、``socket.h``、``private/``、``utils/`` 等）
* ``${prefix}/lib/libqtng.a`` — 静态库（部分 64 位 Linux 发行版为 ``lib64/``；MSVC 上为 ``qtng.lib``）

应用链接时使用 ``-lqtng``（并确保库搜索路径包含安装前缀）。使用 ``#include <qtng.h>`` 或 ``#include <qtng/coroutine.h>``（``#include <qtng/qtng.h>`` 与总头文件等价）。通过 ``add_subdirectory()`` 嵌入时写法相同。


6.2.2 直接使用基础Socket类
++++++++++++++++++++++++++
如果不需要任何加密，可直接使用基础的Socket类而非SslSocket类，直接使用 Socket 绕过了所有SSL/TLS层，数据以明文传输。
下面是一个简单的示例

.. code-block:: c++
    :caption: 示例 : 使用基础的TcpServer而非SslServer实现一个简单的http服务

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

7. 其他辅助类
-------------
7.1 IO操作
^^^^^^^^^^
该模块提供了一套跨平台的文件和内存IO抽象，结合协程友好的非阻塞操作，以及安全的POSIX路径管理工具，适用于需要高效、安全文件处理的网络应用。

核心函数：

.. method:: bool sendfile(std::shared_ptr<FileLike> inputFile, std::shared_ptr<FileLike> outputFile, std::int64_t bytesToCopy = -1, int suitableBlockSize = 1024 * 8)

    输入文件内容复制到输出文件，支持大文件传输。参数：inputFile/outputFile：输入输出文件对象,bytesToCopy：要复制的字节数（-1 表示全部）,suitableBlockSize：缓冲区大小（默认8KB）。

    读取失败（例如 ``GzipFile`` 解压错误返回负值）或输入在复制满 ``bytesToCopy`` 字节前
    提前结束（EOF）时返回 ``false``，否则返回 ``true``。

7.1.1 FileLike
+++++++++++++++
抽象基类，定义文件操作的通用接口，支持读写、关闭、获取大小等操作。所有流均为二进制，且所有函数不抛异常。

所有实现共享以下契约：

* ``read()`` 返回实际读取的字节数，范围 ``[0, size]``；``0`` 表示干净的 EOF（不再有数据到来），负值表示错误；允许短读——调用方必须循环读取。read 的返回值不得超过 ``size``。
* ``write()`` 必须写满整个缓冲区：成功返回 ``size``，错误返回负值。不支持"正数短写"，调用方（如 ``sendfile()``）会将其视为错误。

.. method:: virtual std::int32_t read(char *data, std::int32_t size)

    从文件中读取数据到缓冲区，返回实际读取的字节数（纯虚函数）。

.. method:: virtual std::int32_t write(const char *data, std::int32_t size)

    将缓冲区数据写入文件，返回实际写入的字节数（纯虚函数）。

.. method:: virtual void close()

    关闭文件（纯虚函数）。

.. method:: virtual std::int64_t size()

    获取文件大小（纯虚函数）。

.. method:: virtual std::string readall(bool *ok);

    读取文件全部内容，通过 ok 返回是否成功。

.. method:: std::string read(std::int32_t size)

    读取指定大小的数据，返回 std::string。

.. method:: std::int32_t write(const std::string &data)

    写入 std::string 数据。

.. method:: static std::shared_ptr<FileLike> open(const std::string &filepath, const std::string &mode = std::string())

    打开文件并返回 FileLike 实例。

.. method:: static std::shared_ptr<FileLike> bytes(const char *data, size_t size)
.. method:: static std::shared_ptr<FileLike> bytes(const std::string &data)

    创建基于内存的 BytesIO 实例。``std::string`` 重载转发到指针/长度形式。

.. method:: static std::shared_ptr<FileLike> bytes(std::string *data)

    创建基于内存的 BytesIO 实例。

7.1.2 BytesIO
++++++++++++++
内存中的字节流，模拟文件操作。
    
.. method:: virtual std::int32_t read(char *data, std::int32_t size)

    从内存缓冲区读数据。

.. method:: virtual std::int32_t write(const char *data, std::int32_t size)

    从内存缓冲区写数据。

.. method:: virtual void close()

    暂无操作，内存流无需关闭

.. method:: virtual std::int64_t size()

    返回缓冲区大小

.. method:: virtual std::string readall(bool *ok)

    返回缓冲区全部内容

.. method:: std::string data()

    获取底层的std::string

7.1.3 GzipFile
++++++++++++++

把 ``FileLike`` 后端包装成透明 gzip/deflate 流的适配器。

.. method:: GzipFile(std::shared_ptr<FileLike> backend, IOMode mode, int level = -1)

    用 gzip 流包装 backend。``mode`` 取 ``Decompress``、``Compress``、``Inflate``（raw deflate 读）或 ``Deflate``（raw deflate 写）之一。

.. method:: void abort()

    中止当前流。此后的 ``close()``（含析构时自动调用）将不再写入 gzip 尾块：压缩被中断时，后端上留下的文件会明显残缺，而不是"结构完整但内容被悄悄截断"的伪成品。``qGzipCompress()`` 在输入中途失败时会自动调用它。

.. method:: std::int64_t processedBytes() const

    至今与后端交换的原始（压缩后）字节数。

.. method:: bool qGzipCompress(std::shared_ptr<FileLike> input, std::shared_ptr<FileLike> output, int level = -1, int blockSize = 1024 * 8)

    将 ``input`` 压缩为 gzip 流写入 ``output``。输入失败或提前结束时返回 ``false``；失败时已写出的字节仍留在 ``output`` 上，但缺少 gzip 尾块，可被识别为截断——清理残留文件的责任在调用方。

    注意：复制长度由复制开始前的 ``size()`` 快照决定。若压缩期间输入仍在增长（例如正在写入的日志文件），新增数据会被静默忽略；调用期间应保持输入稳定。

7.1.4 ZstdFile
++++++++++++++

把 ``FileLike`` 后端包装成透明 zstd 压缩/解压流的适配器。只在 CMake 找到 libzstd 时才编译；找不到时 ``<qtng.h>`` 不会包含 ``qtng/zstd.h``，库里也没有任何 zstd 符号。

.. method:: ZstdFile(std::shared_ptr<FileLike> backend, IOMode mode, int level = -1)

    用 zstd 流包装 backend。``mode`` 取 ``Compress`` 或 ``Decompress``。``level`` 是 zstd 压缩级别，``-1`` 表示使用库默认值，超过 ``ZSTD_maxCLevel()`` 的取值会被夹紧。

.. method:: void abort()

    中止当前流。此后的 ``close()``（含析构时自动调用）将不再写入帧尾：压缩被中断时，后端上留下的文件会明显残缺，而不是"结构完整但内容被悄悄截断"的伪成品。``qZstdCompress()`` 在输入中途失败时会自动调用它。

.. method:: std::int64_t processedBytes() const

    至今与后端交换的原始（压缩后）字节数。

.. method:: bool qZstdCompress(std::shared_ptr<FileLike> input, std::shared_ptr<FileLike> output, int level = -1, int blockSize = 1024 * 8)

    将 ``input`` 压缩为 zstd 流写入 ``output``。输入失败或提前结束时返回 ``false``；失败时已写出的字节仍留在 ``output`` 上，但缺少帧尾，可被识别为截断——清理残留文件的责任在调用方。

    注意：复制长度由复制开始前的 ``size()`` 快照决定。若压缩期间输入仍在增长（例如正在写入的日志文件），新增数据会被静默忽略；调用期间应保持输入稳定。

.. method:: bool qZstdDecompress(std::shared_ptr<FileLike> input, std::shared_ptr<FileLike> output, int blockSize = 1024 * 8)

    将 ``input`` 解压写入 ``output``。多个串接的帧会依次解出；流被截断或损坏时返回 ``false``。

7.1.5 PosixPath
++++++++++++++++
POSIX 路径类，仅接受 unix 风格路径（``/`` 分隔）。构造时若传入 Windows
路径（含 ``\``、盘符 ``C:``、或 ``//`` / ``\\\\`` UNC 前缀），会打警告并把对象置为
null；定义了 ``QTNG_STRICT_POSIX_PATH`` 时还会 ``assert``。静态成员
``separator`` 恒为 ``'/'``。``cwd()`` 在 Windows 上返回 null；``toAbsolute()``
对已是绝对的路径做纯字符串规范化，相对路径在非 POSIX 平台上返回空串。路径语法
算法不依赖 ``std::filesystem``，因此也可用来表示 URL 路径。

.. method:: PosixPath operator/(const std::string &path)

    直接拼接路径，可能包含 .. 或 .（需手动处理安全）。

.. method:: PosixPath operator|(const std::string &path)

    与 ``operator/`` 相同：直接拼接，不折叠 ``.`` / ``..``。

.. method:: bool isNull()

    判断文件是否为空

.. method:: bool isFile()

    判断是否为文件

.. method:: bool isDir()

    判断是否为目录

.. method:: bool isSymLink()

    判断是否为符号链接

.. method:: bool isAbsolute()

    判断是否为绝对路径

.. method:: bool isExecutable()

    判断是否为可执行文件

.. method:: bool isReadable() 

    判断文件是否可读

.. method:: bool isRelative()

    判断文件路径是否是相对的

.. method:: bool isRoot()

    判断文件是否指向根目录

.. method:: bool isWritable()

    判断文件是否可写

.. method:: bool exists()

    判断文件是否存在

.. method:: std::int64_t size()

    返回文件大小；路径不存在时返回 0

.. method:: std::string path() 

    返回文件路径

.. method:: std::string parentDir() const

    返回父目录路径

.. method:: PosixPath parentPath() const

    返回父目录 PosixPath 对象

.. method:: std::string name() const

    返回路径最后一段（文件名，含扩展名）

.. method:: std::string baseName() const

    返回去掉最后一级扩展名的文件名（如 ``"archive.tar.bz"`` → ``"archive"``）

.. method:: std::string suffix() const

    返回最后一级扩展名（不含前导点，如 ``"bz"``）

.. method:: std::string completeBaseName() const

    返回去掉最后一级扩展名的完整文件名（如 ``"archive.tar"``）

.. method:: std::string completeSuffix() const

    返回第一个点之后的所有扩展名段拼接（如 ``"tar.bz"``）

.. method:: std::string toAbsolute() const

    转换为绝对路径

.. method:: std::string relativePath(const std::string &other) const

    返回 ``other`` 相对当前路径的结果（字符串版本）

.. method:: std::string relativePath(const PosixPath &other) const

    返回 ``other`` 相对当前路径的结果（对象版本），语义与
    ``QDir::relativeFilePath`` 一致（向上级时保留尾斜杠，如 ``"../"``）

.. method:: bool isChildOf(const PosixPath &other) const

    判断当前路径是否位于 ``other`` 之内；路径是自身的子路径，也是 null 的子路径

.. method:: bool hasChildOf(const PosixPath &other) const

    判断是否包含子路径

.. method:: std::int64_t createdMsecsSinceEpoch() const

    返回文件创建时间（Unix 毫秒时间戳）

.. method:: std::int64_t lastModifiedMsecsSinceEpoch() const

    返回最后修改时间（Unix 毫秒时间戳）

.. method:: std::int64_t lastReadMsecsSinceEpoch() const

    返回最后访问时间（Unix 毫秒时间戳）

.. method:: std::vector<std::string> listdir() const

    列出目录内容

.. method:: std::vector<PosixPath> children() const

    返回子项的 PosixPath 对象

.. method:: bool mkdir(bool createParents = false)

    创建目录；``createParents=true`` 时递归创建父目录。

.. method:: bool touch()

    未实现：恒返回 ``false`` 且不创建文件

.. method:: std::shared_ptr<FileLike> open(const std::string &mode = std::string()) const

    以指定模式打开路径，返回 ``FileLike``（如 ``"rw+"``）。

.. method:: std::string readall(bool *ok) const

    读取整个文件内容。

.. method:: static PosixPath cwd()

    获取当前工作目录。Windows 上返回 null。

.. method:: static const char separator

    路径分隔符，恒为 ``'/'``。

7.1.6 Path
+++++++++++
跨平台路径类。构造时拆出 root（``""`` / ``"/"`` / ``"C:"`` / ``"C:/"`` /
``"//server/share"`` / ``"\\\\?\\C:\\"`` 等）并判定分隔符，组件运算与
``PosixPath`` 共用同一套私有表示。API 与 ``PosixPath`` 对齐，额外提供：

.. method:: std::string posixPath() const

    强制以 ``/`` 重组路径，供 ``safeJoinPath`` 与 URL 拼接使用。

.. method:: std::string nativePath() const

    按平台分隔符重组（Windows 为 ``\``，其他为 ``/``）。文件系统操作一律走此形式。

.. method:: char separator() const

    返回**本实例**解析时认定的分隔符（不是编译期常量）：``C:\\Users\\foo``
    为 ``'\\'``，``C:/Users/foo`` 与 ``/a/b`` 为 ``'/'``；root 内混用时取 root
    出现的第一个；无分隔符（``""`` / ``"C:"``）时回退 ``'/'``。

.. method:: std::string rootName() const

    返回 root 字段。

.. method:: static Path cwd()

    当前工作目录；Windows 上返回原生形式的路径。

构造时会折叠 ``.`` / ``..``（因此 ``Path("a/../b")`` 存成 ``"b"``）。
``\\?\`` verbatim 前缀下 ``..`` 不折叠。不要用 ``operator/`` 拼接不可信段——
可能爬出基目录；请用 ``safeJoinPath``。``httpd`` / ``HttpResponse::file`` /
``HttpDiskCacheManager`` 使用 ``Path`` 以便在 Windows 上工作。

7.1.7 其他函数
+++++++++++++++
.. method:: std::pair<std::string, std::string> safeJoinPath(const std::string &parentDir, const std::string &subPath)

    安全地将 ``subPath`` 拼到 ``parentDir`` 下。``subPath`` 开头的分隔符会被去掉，
    按相对父目录处理（与 HTTP URL 路径一致）。``.`` 段会被丢弃，``..`` 段弹出前一段，
    因此结果不会逃出 ``parentDir``。返回拼接后的完整路径与规范化后的安全子路径。

7.2 Bencode
^^^^^^^^^^^

BitTorrent **bencode** 是一种紧凑的二进制序列化格式，贯穿整个 BitTorrent 生态：
``.torrent`` 文件、HTTP tracker 响应、扩展协议载荷，以及全部 DHT（BEP-5）UDP 报文。
qtng 在 ``qtng/bencode.h`` 中提供与 ``MsgPackStream`` 对齐的两套 API：

* ``BencodeStream`` — 基于 ``FileLike`` 或 ``std::string`` 的流式编解码
* ``Bencode`` — 内存中的值树（整数 / 字符串 / 列表 / 字典）

DHT（``DhtNode``）与 BitTorrent 下载栈（§8.4 ``TorrentSession``）共用本模块。

7.2.1 线格式
++++++++++++

Bencode 只有四种类型：

=========== =================================================== =======================
类型        编码                                                示例
=========== =================================================== =======================
整数        ``i`` *十进制* ``e``                                ``i42e``、``i-3e``、``i0e``
字节串      *长度* ``:`` *原始字节*                             ``4:spam``、``3:\\x00\\x01\\xff``
列表        ``l`` *元素…* ``e``                                 ``l4:spami42ee``
字典        ``d`` *键* *值* … ``e``                             ``d3:bar4:spam3:fooi42ee``
=========== =================================================== =======================

互通时需注意：

* 整数**不能有前导零**（``0`` 本身除外）；``-0`` 非法。
* 字符串是**任意字节**，不是 UTF-8。节点 ID、infohash、``pieces`` 位图都以字符串编码。
* 字典的**键必须是字节串**；*编码*时按**原始字节序**（字典序）输出。规范键序是
  ``info`` 字典的硬性要求：``infohash = SHA1(bencode(info))``。
* *解码*时 qtng 接受未排序键（部分实现对端较松）；``encode()`` / ``std::map`` 始终产出有序结果。

7.2.2 Stream 与 Value 的选择
++++++++++++++++++++++++++++

* 模式在编译期已知时用 ``BencodeStream``（类型化 ``operator<<`` / ``>>`` 写入
  ``std::map``、``std::vector`` 等），或从文件增量读取。
* 结构动态时用 ``Bencode``（DHT 可选字段、未知扩展键）。组装
  ``std::map<std::string, Bencode>`` / ``std::vector<Bencode>``，用 ``Bencode``
  构造函数包装后调用 ``encode()``。

7.2.3 BencodeStream
+++++++++++++++++++

.. class:: BencodeStream

    .. method:: BencodeStream()
    .. method:: BencodeStream(FileLike *d)
    .. method:: BencodeStream(std::string *a, bool writeMode = false)
    .. method:: BencodeStream(const char *a, size_t size)
    .. method:: BencodeStream(const std::string &a)

        构造空流、绑定设备，或以字符串为后端。
        ``writeMode=true`` 向 ``*a`` 追加；const 字符串为只读输入。

    .. method:: void setDevice(FileLike *d)
    .. method:: FileLike *device() const
    .. method:: std::string data() const

        流持有字符串设备时返回当前缓冲。

    .. method:: bool atEnd() const
    .. method:: Status status() const
    .. method:: bool isOk() const
    .. method:: void resetStatus()
    .. method:: void setStatus(Status status)

        ``Status`` 为 ``Ok``、``ReadPastEnd``、``ReadCorruptData`` 或 ``WriteFailed``。

    .. method:: void setLengthLimit(std::uint32_t limit)
    .. method:: std::uint32_t lengthLimit() const

        解码字符串 / 嵌套预算上限（默认 ``16 MiB``），防止恶意包无限分配。

    .. method:: BencodeStream &operator>>(std::int64_t &i)
    .. method:: BencodeStream &operator>>(std::string &str)
    .. method:: BencodeStream &operator>>(Bencode &v)
    .. method:: bool readBytes(char *data, std::int64_t len)
    .. method:: bool peekByte(std::uint8_t *b) const

        ``peekByte`` 对任意 ``FileLike`` 最多预读一个字节，后续读取会消费同一字节
        （用于判断下一类型标签）。

    .. method:: bool readArrayHeader(std::uint32_t &len)
    .. method:: bool readMapHeader(std::uint32_t &len)
    .. method:: bool readArrayEnd()
    .. method:: bool readMapEnd()
    .. method:: bool peekContainerEnd() const

        容器头辅助函数对齐 ``MsgPackStream``（``Array`` / ``Map`` 命名及 ``len`` 参数）。
        Bencode **没有长度前缀**，因此 ``read*Header`` 将 ``len`` 设为 ``UINT32_MAX``
        （不定长）。用 ``peekContainerEnd()`` 迭代，再以 ``readArrayEnd()`` /
        ``readMapEnd()`` 结束。

    .. method:: BencodeStream &operator<<(std::int64_t i)
    .. method:: BencodeStream &operator<<(const std::string &str)
    .. method:: BencodeStream &operator<<(const Bencode &v)
    .. method:: bool writeBytes(const char *data, std::int64_t len)
    .. method:: bool writeArrayHeader(std::uint32_t len)
    .. method:: bool writeMapHeader(std::uint32_t len)
    .. method:: bool writeArrayEnd()
    .. method:: bool writeMapEnd()

        ``write*Header`` 接受 ``len`` 仅为 API 一致，实际只写入 ``l`` / ``d`` 标记；
        写完后必须配对 ``writeArrayEnd()`` / ``writeMapEnd()``。

    模板 ``operator<<`` / ``operator>>`` 还支持 ``std::vector``、``std::list``、
    ``std::set``、``std::unordered_set``（编码为列表）以及 ``std::map``、
    ``std::unordered_map``（编码为字典）。需要规范编码（如 infohash）时请使用
    ``std::map``。``std::unordered_map`` **不保证**键序。

7.2.4 Bencode 值树
++++++++++++++++++

.. class:: Bencode

    动态 bencode 值。列表/字典内容通过 ``toList()`` / ``toMap()`` 取得
    ``std::vector<Bencode>`` / ``std::map<std::string, Bencode>``；在标准容器上组装后，
    再用 ``Bencode`` 构造函数包装。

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

        空容器。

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

        类型不匹配时返回空 / 默认值。

    .. method:: std::string encode() const

        序列化，字典键已排序。

    .. method:: static Bencode decode(const char *data, size_t size, std::string *error = nullptr, std::uint32_t lengthLimit = 16 * 1024 * 1024)
    .. method:: static Bencode decode(const std::string &data, std::string *error = nullptr, std::uint32_t lengthLimit = 16 * 1024 * 1024)
    .. method:: static Bencode decode(FileLike *device, std::string *error = nullptr, std::uint32_t lengthLimit = 16 * 1024 * 1024)

        解析完整值。失败返回无效 ``Bencode``，并可写入 ``*error``。
        值之后若有多余字节视为错误。

7.2.5 示例
++++++++++

类型化 map 的流式往返::

    qtng::BencodeStream stream;
    std::map<std::string, std::int64_t> payload{{"spam", 42}};
    stream << payload;
    std::string wire = stream.data();  // "d4:spami42ee"

    qtng::Bencode back = qtng::Bencode::decode(wire);
    std::int64_t n = back.toMap().at("spam").toInteger();

    qtng::BencodeStream parsed(wire);
    std::map<std::string, std::int64_t> roundTrip;
    parsed >> roundTrip;

用动态树构造 DHT 风格查询::

    std::map<std::string, qtng::Bencode> args;
    args["id"] = qtng::Bencode(std::string(20, '\\x01'));
    std::map<std::string, qtng::Bencode> msg;
    msg["a"] = qtng::Bencode(args);
    msg["q"] = "ping";
    msg["t"] = "aa";
    msg["y"] = "q";
    std::string encoded = qtng::Bencode(std::move(msg)).encode();

手动列表/字典标记（MsgPack 风格控制流）::

    qtng::BencodeStream s;
    s.writeMapHeader(0);
    s << std::string("foo") << std::int64_t(1);
    s.writeMapEnd();
    // "d3:fooi1ee"

7.3 MQTT 客户端
^^^^^^^^^^^^^^^

``qtng/mqtt.h`` 在 ``SocketLike``（TCP 或 TLS）之上提供 **MQTT 3.1.1** 客户端。
API 对齐 ``WebSocketConnection``：协程阻塞式 ``publish`` / ``subscribe`` / ``recv``，
内部使用收发与 keepalive 协程。

本版本支持：

* QoS 0 / 1 / 2
* Clean Session、Will、用户名密码
* Keep Alive ``PINGREQ`` / ``PINGRESP``
* ``MqttClient::connect``（TCP，默认端口 1883）与 ``MqttClient::connectTls``（TLS，默认 8883）

不包含：broker/服务端、MQTT 5.0、MQTT over WebSocket。

明文示例::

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

注入已连接的 ``SocketLike``（代理、自定义 TLS 等）::

    auto raw = qtng::asSocketLike(qtng::Socket::createConnection("broker.local", 1883));
    qtng::MqttClient client(raw, config);
    if (!client.isConnected()) {
        // 查看 client.error() / errorString()
    }

.. method:: std::shared_ptr<MqttClient> MqttClient::connect(const std::string &host, std::uint16_t port = 1883, const MqttConfiguration &config = MqttConfiguration())

    建立 TCP 连接，发送 ``CONNECT`` 并等待 ``CONNACK``。失败时返回空 ``shared_ptr``。

.. method:: std::shared_ptr<MqttClient> MqttClient::connectTls(const std::string &host, std::uint16_t port = 8883, const MqttConfiguration &config = MqttConfiguration(), const SslConfiguration &ssl = SslConfiguration())

    与 ``connect`` 相同，内部使用 ``SslSocket::createConnection``。

.. method:: explicit MqttClient::MqttClient(std::shared_ptr<SocketLike> connection, const MqttConfiguration &config = MqttConfiguration())

    在已有字节流上完成 MQTT 握手。之后检查 ``isConnected()``。

.. method:: bool MqttClient::publish(const MqttMessage &msg)

    发布并等待对应 QoS 握手完成（QoS 0：写出后即成功）。

.. method:: bool MqttClient::publishAsync(const MqttMessage &msg)

    仅将发布请求入队，不等待完成。

.. method:: bool MqttClient::subscribe(const std::string &topic, MqttQos qos = MqttQos::AtMostOnce)
.. method:: bool MqttClient::unsubscribe(const std::string &topic)

    订阅 / 取消订阅，并等待 ``SUBACK`` / ``UNSUBACK``。

.. method:: MqttMessage MqttClient::recv()

    阻塞直到收到下一条入站 ``PUBLISH``（已完成 QoS 处理）。连接关闭时返回空消息。

.. method:: void MqttClient::disconnect()

    发送 ``DISCONNECT`` 后关闭连接。

.. method:: void MqttClient::abort()

    不发送优雅 ``DISCONNECT``，直接中止。

``MqttConfiguration`` 主要项：``clientId``、``cleanSession``（默认 true）、
``keepAlive``（秒）、``username`` / ``password``、``setWill(MqttMessage)``、
队列容量、``maxPacketSize``、``connectTimeout``。


8. 高级编程
-----------

本章介绍通常只在特殊场景中使用的高级功能。

8.0 DataChannel
^^^^^^^^^^^^^^^

``DataChannel`` / ``SocketChannel`` / ``VirtualChannel`` 在一条连接上多路复用逻辑通道。
对端创建、尚未被 ``takeChannel()`` 取走的通道会进入 pending 队列。
``CHANNEL_MADE`` 只在 pending 通道被取走时发送，而不是在收到 ``MAKE_CHANNEL`` 时立刻发送；
``VirtualChannel::waitPeerReady()`` 会阻塞到该握手完成（或对端取走你用 ``makeChannel()``
创建的通道）。

``VirtualChannel`` 只持有创建它的 ``DataChannel`` 的裸指针，因此父通道（以及持有它的连接
处理协程）必须比从它取出的每一个通道活得更久，包括那些仍阻塞在 ``sendPacket()`` /
``recvPacket()`` 里的协程。若无法保证，请用「每条连接一个 ``CoroutineGroup``，``abort()``
后 ``joinall()``」的写法。

.. method:: bool VirtualChannel::waitPeerReady(std::uint32_t msecs = UINT_MAX)

    等待对端确认通道就绪。对 ``makeChannel()`` 创建的通道，即对端调用 ``takeChannel()``
    且 ``CHANNEL_MADE`` 到达之时；对 ``takeChannel()`` 取到的通道，事件已置位。超时、等待被
    取消，或通道在对端确认前被中止时返回 ``false``。

.. method:: bool DataChannel::sendPacket(const char *packet, size_t size, bool waitSent = true)
.. method:: bool DataChannel::sendPacket(const std::string &packet, bool waitSent = true)
.. method:: bool DataChannel::sendPacketAsync(const char *packet, size_t size)
.. method:: bool DataChannel::sendPacketAsync(const std::string &packet)

    发送一个数据包。``std::string`` 重载转发到指针/长度形式。
    另有右值 ``std::string&&`` 重载。

.. method:: void DataChannel::abort()

    以 ``UserShutdown`` 中止本通道，并关闭它的两个队列：阻塞中的 ``sendPacket()`` 立即失败，
    而不是一直等到发送超时；阻塞中的 ``recvPacket()`` 被唤醒；已进入接收队列的包仍可读出；
    此后所有 ``sendPacket()`` 都返回 ``false``。通道进入「接收终态」：中止之后对端发来的
    数据会被丢弃，不会追加到已可读数据之后。

.. method:: void DataChannel::setMaxPendingChannels(std::uint32_t count)
.. method:: std::uint32_t DataChannel::maxPendingChannels() const

    未取走的 pending 通道数量上限。超出时丢弃最旧的 pending 通道，并以
    ``PendingChannelLimitError`` 中止。``0`` 表示不限制。默认 ``8``。

.. method:: void DataChannel::setSendingTimeout(float timeout)
.. method:: float DataChannel::sendingTimeout() const

    ``goThrough`` 等待与阻塞式 ``sendPacket`` 的超时（秒）。
    ``timeout <= 0`` 表示一直等待。默认 ``30`` 秒。

8.1 MultiStream
^^^^^^^^^^^^^^^

``MultiStream`` 是基于一条 ``SocketLike`` 连接的扁平多路复用工具。与 ``VirtualChannel`` 不同，它只有两层：

* ``MultiStreamMaster`` — 持有物理连接，只负责管理 Slave（不收发业务数据）。
* ``MultiStreamSlave`` — 一条逻辑流；支持包接口，并可通过 ``asSocketLike()`` 适配为字节流。

连接两端各自持有一个 ``MultiStreamMaster``。任意一端都可调用 ``makeSlave()``，对端用 ``takeSlave()`` 接受。Slave 不能再创建下层流。

**队头阻塞（HOL）。** MultiStream 保证的是*逻辑*多路（独立流号、每流队列、信贷流控与优先级调度），
**不**保证跨流独立时延：所有 Slave 共享底层连接上的有序字节流。TCP 丢包或延迟会卡住所有流。选型建议：

* **TCP**（或 TLS over TCP）：需要可靠有序、能容忍 HOL 时——批量传输、控制面、或并发流较少的场景。
* **KCP**（或其他抗丢包传输）：多流共享同一路径，且某一流的丢包/延迟不能拖死其它流时——交互或时延敏感场景。

发送调度：命令流优先级最高；业务流按加权轮询，``priority()`` 越大优先级越高（默认 ``0``，WRR 权重为
``priority + 1``）。同一批会尽量合并多个包，直到更高优先级工作排空，或批量大小达到 ``maxPacketSize()``。

线上帧格式（大端）::

    [payloadSize: u32][streamNumber: u32][payload]

流号 ``0`` 为命令通道。业务数据使用双编号空间分配流号
（``MultiStreamPositivePole`` 从 ``1`` 递增；``MultiStreamNegativePole`` 从 ``0xffffffff`` 递减），因此双方可同时创建 Slave 而不会冲突。

流 ``0`` 上的命令 payload（大端）::

    MAKE_SLAVE / SLAVE_MADE  [u8=1|2][u32 streamNumber][u32 initialWindow]
    RESET                   [u8=3][u32 streamNumber][u32 resetCode]
    WINDOW_UPDATE           [u8=4][u32 streamNumber][u32 creditIncrement]
    KEEPALIVE               [u8=6]

``resetCode``：``0`` 正常关闭，``1`` abort，``2`` 协议错误，``3`` 拒绝。
流控为信贷模型：``MAKE``/``SLAVE_MADE`` 通告初始接收窗口；``recvPacket()`` 通过 ``WINDOW_UPDATE`` 归还信贷。

.. code-block:: c++
    :caption: 双向创建 Slave 并交换数据包

    MultiStreamMaster local(clientSocket, MultiStreamPositivePole);
    MultiStreamMaster remote(serverSocket, MultiStreamNegativePole);

    // 对端接受传入的 Slave。
    std::shared_ptr<Coroutine> acceptor = Coroutine::spawn([&] {
        std::shared_ptr<MultiStreamSlave> incoming = remote.takeSlave();
        std::string packet = incoming->recvPacket();
        incoming->sendPacket("pong");
    });

    std::shared_ptr<MultiStreamSlave> outgoing = local.makeSlave();
    outgoing->sendPacket("ping");
    std::string reply = outgoing->recvPacket();  // "pong"

    // 字节流用法：
    std::shared_ptr<SocketLike> stream = asSocketLike(outgoing);
    stream->sendall("hello");

8.1.1 设计动机：为什么设计 MultiStream
++++++++++++++++++++++++++++++++++++++

MultiStream 与 HTTP/2 的多路复用回答同一个问题——在一条可靠连接上并发承载多条逻辑流——但面向的是不同需求。
HTTP/2 的多流是为 Web 设计的：由客户端发起、一次请求一条流、``END_STREAM`` 即结束，头部压缩与优先级树都服务于
浏览器页面加载。MultiStream 则服务于**通用通道复用**：隧道、代理、RPC 这类场景没有固定的客户端/服务端，也没有
“请求”生命周期。需求分叉带来了以下设计取舍：

* **传输无关，可架在非 TCP/TLS 的传输上。** HTTP/2 绑定 TLS/TCP、ALPN 协商与 HPACK 状态机；MultiStream 只要求
  一条 ``SocketLike`` 连接，因此可以架在 ``KcpSocket`` / ``UtpSocket`` 等抗丢包传输之上
  （``examples/kcptun`` 即把 MultiStream 叠在 KCP 上做隧道）。这些传输上 HTTP/2 无从落地，而 MultiStream 的
  目标就是“任意可靠有序连接上的复用层”。

* **对称双向建流，没有固定发起方。** HTTP/2 假定单一客户端发起、服务器响应，流 ID 单空间由发起方递增分配。
  MultiStream 两端各自持有一个 ``MultiStreamMaster``，任意一端都可 ``makeSlave()``；配合正负双编号空间
  （``MultiStreamPositivePole`` 从 ``1`` 递增、``MultiStreamNegativePole`` 从 ``0xffffffff`` 递减），双方可
  同时建流而不冲突——这是 P2P / 代理隧道场景的硬需求。

* **控制面永远不会被数据饿死。** ``MAKE_SLAVE`` / ``RESET`` / ``WINDOW_UPDATE`` / ``KEEPALIVE`` 等命令走独立
  的命令队列，发送时绝对优先于所有业务流。控制面延迟的代价远高于让数据流等一等：``WINDOW_UPDATE`` 被延迟会卡死
  对端的发送窗口，``KEEPALIVE`` 被延迟会被对端误判超时、断开整条连接。这是相对上一代 ``DataChannel``（控制帧
  与业务数据共用 FIFO、无优先级）的关键改进；HTTP/2 同样没有内建“命令帧优先于数据帧”的发送优先级。

* **显式、简单的每流优先级。** 每条 Slave 一个 ``priority()``，发送端按加权轮询（WRR，权重 ``priority + 1``）
  调度，语义直白、可预测、可调。HTTP/2 规范定义的优先级依赖树过于复杂，多数实现选择忽略——qtng 自己的 HTTP/2
  客户端同样忽略优先级帧。

* **长命双向通道，保留消息边界。** 一条 Slave 可以反复 ``sendPacket`` / ``recvPacket``，跨越整个连接生命周期
  （例如 aceproxy 用一条 Slave 承载一路 TCP 转发）；包接口保留消息边界，天然贴合 RPC / 隧道这类“一帧一消息”
  的载荷。HTTP/2 的流是“一次请求一条流”，``END_STREAM`` 后即关闭；body 是无边界的字节流，消息边界要靠上层
  HTTP 解析重新给出。

* **显式握手与可编程的失败语义。** ``MAKE_SLAVE`` / ``SLAVE_MADE`` 两段握手让对端有机会拒绝未知或意外的流
  （``RESET(Refused)``）；``resetCode`` 区分正常关闭 / ``abort`` / 协议错误 / 拒绝，上层可据此决定重试策略
  （例如 ``abort`` 可重试、正常关闭不可重试）。

* **零协商、零附加状态。** 没有 SETTINGS 握手、HPACK 动态表、ALPN 等状态机，收发参数（窗口、容量、优先级）就地
  携带或本地配置，实现与排障成本低。HTTP/2 的大部分复杂度（头部压缩、Server Push、多帧状态机、优先级树）对
  隧道 / 代理场景没有价值，因此被 MultiStream 整体舍去。

**非目标。** 相应地，MultiStream 不追求 Web 语义：无头部压缩、无 Server Push、无请求-响应模型，也不与浏览器
互操作。优先级是尽力而为的加权轮询，不做抢占也不保证带宽。它同样不消除队头阻塞——所有 Slave 共享底层有序字节流，
抗 HOL 需要靠选择抗丢包传输（如 KCP），见上文的选型建议。

.. class:: MultiStreamMaster

    使用已连接的 ``Socket``、``SslSocket``、``KcpSocket`` 或 ``SocketLike``，并指定 ``MultiStreamPole`` 构造。

.. method:: std::shared_ptr<MultiStreamSlave> MultiStreamMaster::makeSlave()

    立即在本地创建 Slave 并通知对端。不等待对端确认。

.. method:: std::shared_ptr<MultiStreamSlave> MultiStreamMaster::takeSlave()

    阻塞直到对端创建 Slave 后返回。若 Master 已断开则返回空指针。

.. method:: std::shared_ptr<MultiStreamSlave> MultiStreamMaster::takeSlave(std::uint32_t streamNumber)

    非阻塞：返回指定流号的 pending Slave；若不在 pending 队列中则返回空指针。

.. method:: void MultiStreamMaster::setMaxPacketSize(std::uint32_t size)
.. method:: void MultiStreamMaster::setPayloadSizeHint(std::uint32_t payloadSizeHint)
.. method:: void MultiStreamMaster::setSlaveReceivingCapacity(std::uint32_t bytes)
.. method:: std::uint32_t MultiStreamMaster::slaveReceivingCapacity() const
.. method:: void MultiStreamMaster::setSlaveSendingCapacity(std::uint32_t bytes)
.. method:: std::uint32_t MultiStreamMaster::slaveSendingCapacity() const
.. method:: void MultiStreamMaster::setKeepaliveTimeout(float timeout)
.. method:: void MultiStreamMaster::setKeepaliveInterval(float keepaliveInterval)

    配置分帧、新建 Slave 的默认收发队列容量，以及保活参数。保活仅在 Master 连接上运行。
    容量变更只影响之后新建的 Slave。``slaveReceivingCapacity`` 同时作为 ``MAKE``/``SLAVE_MADE`` 通告的初始窗口。

    ``setPayloadSizeHint`` 设置传输层单个数据报的载荷预算（例如一个 KCP 段载荷）：它会被夹到
    ``maxPayloadSize()``，并约束线上单个帧的大小（含帧头）。``payloadSizeHint()`` 返回单帧可用的
    应用净载荷——即该预算减去本流自己的帧头——调用方据此决定读写块大小，正好落在一个数据报上。
    setter 传 ``0`` 表示使用默认值 1400 字节。

.. method:: void MultiStreamMaster::abort()

    关闭 Master。所有 Slave 变为 broken，正在等待的 ``takeSlave()`` 会以空指针唤醒。

.. class:: MultiStreamSlave

    只能通过 ``makeSlave()`` / ``takeSlave()`` 获得。没有 ``makeSlave`` API（强制两层结构）。

.. method:: bool MultiStreamSlave::sendPacket(const std::string &packet, bool waitSent = true)
.. method:: bool MultiStreamSlave::sendPacket(std::string &&packet, bool waitSent = true)
.. method:: bool MultiStreamSlave::sendPacketAsync(const std::string &packet)
.. method:: bool MultiStreamSlave::sendPacketAsync(std::string &&packet)
.. method:: std::string MultiStreamSlave::recvPacket()

    保留消息边界的包接口。``recvPacket()`` 返回空字符串表示 Slave 已关闭或出错。
    传入临时字符串或使用 ``std::move(packet)`` 会选择右值重载，将 payload 的缓冲区直接转移到发送队列，
    避免复制字节内容。左值重载维持原有的不消费调用方数据语义；队列内部传递和接收返回同样使用移动语义。
    ``sendPacket`` 会等待发送信贷；``sendPacketAsync`` 在信贷不足时立即失败。
    ``recvPacket`` 通过对端 ``WINDOW_UPDATE`` 归还信贷。

.. method:: void MultiStreamSlave::setReceivingCapacity(std::uint32_t bytes)
.. method:: std::uint32_t MultiStreamSlave::receivingCapacity() const

    单条 Slave 的接收队列容量。增大容量时会发送 ``WINDOW_UPDATE`` 通告增量。

.. method:: void MultiStreamSlave::setPriority(int priority)
.. method:: int MultiStreamSlave::priority() const

    加权轮询的调度优先级。数值越大越优先；默认 ``0``。有效 WRR 权重为 ``priority + 1``
    （负优先级仍至少为权重 ``1``）。

.. method:: MultiStreamResetCode MultiStreamSlave::resetCode() const

    当 ``error()`` 为 ``RemotePeerClosedError`` 时，表示对端 RESET 原因：
    ``MultiStreamResetNormalClose``、``MultiStreamResetAbort``、``MultiStreamResetProtocolError``、
    ``MultiStreamResetRefused``。可用于上层重试策略（例如 abort 可重试，正常关闭不重试）。

.. method:: void MultiStreamSlave::close()

    优雅关闭。进入 ``closing`` 状态（拒绝新的发送），先排空本 Slave 已入队的发送数据，再发送 ``RESET(NormalClose)``，
    保证对端先收完数据再看到关闭。``close()`` 会阻塞直到 RESET 写入底层连接。
    待发送数据不会被丢弃，在线路顺序中仍位于 RESET 之前；接收数据同样不会被丢弃 ——
    已经入队的 payload 仍可读，``recvPacket()`` 要等队列排空后才返回空结果（「先排空、再 EOF」，
    与 TCP 半关后继续可读、``DataChannel::abort()`` 的行为一致）。阻塞中的 ``recvPacket()``
    在队列排空时被唤醒。流注销之后再到达的包一律丢弃。

.. method:: void MultiStreamSlave::abort()

    快速拆除。丢弃本 Slave 待发送数据并立即发送 ``RESET(Abort)``。
    适用于不需要等待在途数据、直接丢弃该流的场景。已收到的 payload 仍保留可读（与 ``close()``
    及 ``DataChannel::abort()`` 一致）：先把接收队列排空，之后 ``recvPacket()`` 才返回空结果。

.. method:: bool MultiStreamSlave::isClosing() const

    若正在执行优雅 ``close()``（发送队列尚未排空）则返回 true。

.. function:: std::shared_ptr<SocketLike> asSocketLike(std::shared_ptr<MultiStreamSlave> slave)

    将 Slave 适配为 ``SocketLike`` 字节流（发送按 ``maxPayloadSize`` 自动分包；接收将多个包拼接）。

8.1.2 Exchanger
+++++++++++++++

``Exchanger``（头文件 ``qtng/socket_utils.h``）在两个 ``SocketLike`` 之间双向搬运字节，
每个方向一个协程，直到某一侧关闭或出错（出错时两侧都 abort）。它是 ``DataChannel::exchange()``
在字节流上的对应物。

.. class:: Exchanger

.. method:: Exchanger(std::shared_ptr<SocketLike> request, std::shared_ptr<SocketLike> forward, std::uint32_t suitableBlockSize = 1024 * 8)

    ``suitableBlockSize`` **不是**上限：它是每轮 read/write 拷贝的分块大小，会原样传给
    ``sendfile()``。应当按传输层单个数据报的载荷来取（例如
    ``MultiStreamMaster::payloadSizeHint()``；没有有意义的值时用这里的默认 8 KiB），
    让每轮正好搬走一个数据报而不是拆成多个；取太小只会增加每轮开销。

8.2 KcpStream 与 DatagramLink
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

``KcpStream``（头文件 ``qtng/kcp.h``）是传输无关的 KCP 会话核心：连接管理、
listen/connect/accept、keepalive，以及自适应发送队列水位。它只做可靠字节流，不实现
``SocketLike``，也不暴露 bind / 组播 / DNS / 原始 UDP 收发。

底层通过精简的 ``DatagramLink``（``recvfrom`` / ``sendto`` / ``close`` / ``abort``）收发报文；
对端身份用 ``DatagramPath`` 表示——它只是不透明路径键（``key()``），与 IP/端口无关，因此同一套
会话逻辑可以跑在 UDP、ICMP 或其它自定义报文通道上。

* ``setSendBufferLimit`` / ``sendBufferLimit`` — 以**字节**计的内存预算
  （经 ``mss+72`` 换算为段数）；生效发送窗口为 ``min(Tuner 额度, 该上限, rmt_wnd)``。
  冷启动预算为 256 段。Tuner 按 BBRv1 风格控制律确定预算：容量由
  ``btlBw * srttMin * gain`` 得出，丢包绝不作为容量信号。应用未填满窗口
  （``waitsnd == 0``，或本拍发送量远小于窗口）时不更新带宽估计，也不收缩窗口。
* ``setTunerEnabled`` / ``tunerEnabled`` — 为 true（默认，``KcpSocket`` 使用）时，
  每拍运行发送预算 Tuner，且 ikcp ``fastresend`` 初值为 16（Tuner 可按乱序调整）。
  为 false 时 Tuner 不再改写 ``sendBudgetSegs``，``fastresend`` 保持 0：乱序不触发
  快重传。SLOW 多路径将其设为 false，并由外部写入预算。``accept()`` 得到的 slave
  在创建时快照该标志，与 MTU 相同。
  Tuner 遵循 BBRv1：带宽取最近一个窗口内交付速率的**最大值**，传播时延取 10s 窗口内
  srtt 的最小值。Startup / Drain / ProbeBW / ProbeRTT 状态机据此确定窗口目标：Startup
  以 ``btlBw * srttMin * gain`` 为目标倍增，直到带宽估计不再增长；Drain 在该过冲后
  把在途数据压回 BDP；ProbeBW 跟随一个**上探测上限**；ProbeRTT 每 10s 至多一次、排空到
  8 段下限并持续 200ms，用于重新测量时延下限。窗口始终受 ``setSendBufferLimit`` 封顶。
  丢包完全不参与窗口大小：既不是门限，也不是乘性降窗，也不是每拍扣除；上探测亦完全
  忽略丢包。这一点很关键——预算的目标本身取自实测速率，而实测速率又由窗口决定，于是
  任何"因丢包而缩窗"的行为都会同时压小那个用来定窗的估计；在高带宽 + 随机丢包
  （WiFi 型）链路上，这个反馈会直接把窗口和吞吐一起压到地板。因此 ProbeBW 改为抬高一个
  **独立于该估计**的上限（管道满且无排队时每拍 ×5/4，出现排队时 ×9/10，且不低于 BDP）
  并直接跟随它。pacing 仍未实现，故探测的突发行为尚不理想。
  实测对比见 ``examples/kcp-bench/README.md`` 的 P5 节。
* ``setSendBudgetSegs`` — 写入 ``sendBudgetSegs`` 并 ``applySendWindow()``。仅当
  Tuner 已关闭时返回 true；否则返回 false，避免外部预算被下一拍 Tuner 覆盖。
  允许 ``0``（路径 cwnd 耗尽 → ``snd_wnd=0``）。此时 ``send`` / ``sendall``
  让出协程等待，直到窗口重新打开、连接关闭，或满 ``tearDownTime``；
  不会在水位事件仍置位时占住线程空转。SLOW 传入
  ``Σ 路径 availableSendBytes / wireSeg``。
* ``setPacketSize`` / ``packetSize`` / ``payloadSizeHint`` — ikcp MTU。
  ``accept()`` 得到的 slave 在**创建时**快照 master 的 MTU；之后在 master 上
  ``setPacketSize()`` 不会回灌到已有 slave。``waitsnd()>0`` 时拒绝修改。
* ``setTearDownTime`` / ``tearDownTime`` — 空闲 / 排空超时。
* ``stats()`` — 只读 ``KcpStreamStats``（sndWnd、sendBudgetSegs、memoryCapSegs、
  waitsnd、sndUna、sndNxt、sentSegs、rmtWnd、rcvWnd、rxSrtt、srttMin、mss、重传计数、
  lossRate、deliveryBps）。
* ``plaintextLooksCritical(data, size)`` — 静态辅助函数，供多路径/冗余发送层使用：
  当 DatagramLink 明文为 CLOSE、KEEPALIVE、原生 ikcp ACK（``0x52``）、紧凑 ACKN
  （``0x55``），或旧版 ``DATA``（``0x01``）包装且偏移 5 处 ikcp cmd 为 ACK/ACKN
  时返回 true。

当某段重传次数达到 ``dead_link`` 时，``kcp->state`` 置为 ``-1``，``KcpStream``
以 ``SocketTimeoutError``（``"KcpStream dead link."``）关闭。``ikcp_wndsize``
将窗口钳制到 ``0xFFFF``；段/ACK 分配失败返回错误而不再 ``abort``。

``DatagramLink::sendto`` 的返回值约定：等于 ``size`` 表示已发出，或按 UDP 语义
主动丢弃。``KcpStream`` 把其它返回值——``0``、短写或负数——一律当成硬失败并
关闭会话。眼下发不出去、但仍希望段留在 ``snd_buf`` 等下次 RTO 的调用方，必须
仍然返回 ``size``。

``DatagramLink`` 另有批量的 ``recvfrom`` 重载，与 ``Socket`` 一样返回字节数。
基类实现只通过单包 ``recvfrom`` 读一个数据报——该调用允许阻塞到有数据为止，
否则在会阻塞的链路上「循环收」会在中途卡死。``UdpDatagramLink`` 覆盖它，
转交给底层 ``Socket``，并对每个数据报应用 filter。``KcpStream`` 从每个数据报的地址
取对端身份；``DatagramPath`` 键为不透明键（无法转成 ``HostAddress``+端口）的链路
退回 ``connect()`` 时记录的路径，因此监听（``accept()``）侧的流仍要求地址形态的路径。
没有批量 ``sendto``：``KcpStream`` 每个 ``rawSend`` 只发一个数据报（基准测试未测出
批量发送的吞吐收益，反而引入一次额外拷贝）。

优雅 ``close()`` 最多等待 3 秒排空发送队列。``CLOSE`` 控制包仅在源 ``DatagramPath`` 与已记录
对端路径一致时生效；其它路径发来的伪造关闭会被忽略。

日常 UDP 场景请使用公开的 ``KcpSocket``（``qtng/kcp.h``）。``KcpSocket`` 内部用私有
``UdpDatagramLink`` / ``UdpDatagramPath`` 把 ``HostAddress``+端口映射为 ``DatagramPath``。
``asSocketLike`` 仅针对 ``KcpSocket``，不适用于 ``KcpStream``。

线协议与历史 ``KcpSocket`` 实现兼容（帧类型 DATA / MULTIPATH / CLOSE / KEEPALIVE）。

线成帧统一为：

* DatagramLink 投递 ``[1 字节 cmd][payload...]``，不含前导 ikcp ``conv``。
  接收缓冲区在线载荷前预留 4 字节 headroom，使原生 ikcp 命令（0x51–0x55；
  其中 0x55 为 mKCP 紧凑 ACK 帧）无需拷贝即可交给 ``ikcp_input``（conv 置零）；
  旧版 ``DATA``（0x01）则原地清零叠加的 conversation 字段。
* KcpStream 控制包（CREATE_MULTIPATH / CLOSE / KEEPALIVE）始终在字节 1–4 携带
  4 字节大端 ``sessionId``。构造时传入，或使用 ``setSessionId()``。
* ``protocolVersion`` 选择 ikcp 输出格式：版本 1（``KcpSocket`` 默认）将段包装为
  ``DATA`` 并在 conv 上叠加 ``sessionId``；版本 2（``SlowSocket`` 默认）剥掉
  4 字节 ``conv``，直接发送 ``[cmd][payload...]``。对端按入站线格式协商为
  ``min(local, peer)``。

mKCP 式 ACK 优化（在版本 2 线格式下启用）：当两端协商为 ``protocolVersion`` 2 时，
ACK 打包进紧凑的 ``0x55`` ACKN 帧——``[conv(4)][cmd(1)=0x55][count(2)][wnd(2)][una(4)]``
后接每个 ACK 的 ``[sn(4) + ts(4)]``——而不是每个数据包一个 24 字节 ACK 段。
待发送批次每次 flush 都会清空，因此丢失的 ACKN 帧由发送端的数据 RTO 恢复，
与丢失普通 ACK 时一致。``src/kcp/ikcp.c`` 暴露 ``ikcp_ackn_mode()``；
该优化默认关闭，关闭时线格式与上游 ikcp 逐字节一致。

每个 ``KcpStream`` 持有本会话的 ikcp 段池（经 ``ikcp_set_segment_allocator()`` 装载），
使 ``ikcp_segment_new``/``delete`` 复用 mss 大小的段，而不是每个包调用两次
``malloc``/``free``。该池严格 per-kcp 且无锁。``kcpSegmentOsAllocationCount()``
返回进程内为段做出的真实堆分配次数（池未命中的次数），是供基准使用的诊断接口，
正常使用无需关心。

``wrapKcpStreamAsSocket`` 为公开 API：可将任意 ``DatagramLink`` 上的 ``KcpStream``
包装为 ``KcpSocket``；底层非 UDP 时，仅 UDP 相关方法会失败或空操作。
包装不会在共享链路上安装 UDP 接收 ``filter``（``accept`` 得到的 slave 与 master
共用 ``UdpDatagramLink``）；若需过滤报文，请在持有套接字的监听端 ``KcpSocket``
上重写 ``filter``。

8.2.1 UtpStream 与 UtpSocket
+++++++++++++++++++++++++++

``UtpStream``（头文件 ``qtng/utp.h``）在同样的 ``DatagramLink`` / ``DatagramPath``
抽象上对齐 ``KcpStream`` 会话形态：由 link 构造，然后 ``markBound`` / ``listen`` /
``accept`` 或 ``connect``，以及字节流 ``peek`` / ``recv`` / ``recvall`` / ``send`` /
``sendall``、``busy`` / ``notBusy``、``peerPath``。

它**不**提供 KCP 专有 API（``setSendBufferLimit``、``stats``、``setTearDownTime``、
ikcp MTU 相关接口），而是使用 BEP-29 / LEDBAT 参数：

* ``setDelayTarget`` / ``delayTarget`` — LEDBAT 目标单向时延（默认 100 ms）
* ``setMaxWindow`` / ``maxWindow`` — 拥塞窗口上限
* ``setPacketSize`` / ``packetSize`` / ``payloadSizeHint`` — DATA 载荷大小
* ``setReceiveBufferSize`` / ``receiveBufferSize`` — 通告接收窗口
* ``setIdleTimeout`` / ``idleTimeout`` — 可选空闲断开（0 表示禁用）
* ``plaintextLooksCritical(data, size)`` — 静态辅助函数，供多路径/冗余发送层使用：
  当 µTP v1 首字节编码为 ``ST_FIN`` / ``ST_STATE`` / ``ST_RESET`` 时返回 true。

线协议为 µTP v1（``ST_DATA`` / ``ST_FIN`` / ``ST_STATE`` / ``ST_RESET`` / ``ST_SYN``），
按 ``connection_id`` 解复用。运行时不依赖 libutp。

``connect()`` 在 ``ConnectingState`` 下执行 SYN/SYN-ACK 握手，带 10 秒硬超时：对端
无应答时返回失败并回到 ``UnconnectedState``（错误为 ``SocketTimeoutError``），不会无限
阻塞。连接建立后，内部更新协程以 50 ms 为周期睡眠并让出事件循环，活跃的 uTP 会话不会
忙循环占用调度器。

``UtpSocket``（``qtng/utp.h``）是 ``UdpDatagramLink`` + ``UtpStream`` 的薄 UDP 门面，用法对齐
``KcpSocket``。可用 ``wrapUtpStreamAsSocket``、``asSocketLike`` 与 ``UtpServer``。工厂
``UtpSocket::createConnection`` / ``createServer`` 不接受 KCP 相关的 mode 参数。

8.2.2 QuicConnection 与 QuicStream（QUIC 传输层 MVP）
++++++++++++++++++++++++++++++++++++++++++++++++++++

头文件 ``qtng/quic.h`` 提供 **QUIC v1 传输层 MVP**（RFC 9000/9001/9002 子集）。
**不包含** HTTP/3。

* ``QuicConfiguration`` — ALPN、空闲超时、是否校验对端证书、服务端证书/私钥、流控窗口。
* ``QuicConnection`` — ``connect``（UDP 地址、主机名或 ``DatagramPath``）、``serve``
  （在已绑定链路上完成单连接服务端握手）、``openStream`` / ``acceptStream``、
  ``close`` / ``abort``、``handshakeDone()`` 事件。
* ``QuicStream`` — 协程阻塞式 ``recv`` / ``send`` / ``close`` / ``reset``；
  ``asSocketLike(shared_ptr<QuicStream>)`` 可接入需要 ``SocketLike`` 的组件。

与 ``KcpSocket`` / ``UtpSocket``（每会话一条可靠字节流）不同，QUIC 以**连接**多路复用流。
收发包走 ``DatagramLink``（UDP 内部适配，或测试用自定义链路）。

MVP 能力：``TLS_AES_128_GCM_SHA256`` + X25519 的 TLS 1.3 握手，Initial / Handshake /
1-RTT 包保护（含合并包与客户端 Initial ≥1200 字节），CRYPTO / STREAM 帧（支持乱序
重组），多区间 ACK + 延迟 ACK，RFC 9002 丢包检测（包阈值 + 时间阈值）与 PTO 重传
（指数退避），RFC 9002 Reno 拥塞控制（``QuicCongestionControl`` 可插拔接口，默认
``QuicRenoCongestionControl``），发送侧/接收侧流控（``MAX_DATA`` /
``MAX_STREAM_DATA`` / ``MAX_STREAMS``），``CONNECTION_CLOSE``。还支持：0-RTT 会话
恢复（``takeSessionTicket`` / ``setSessionTicket``），连接迁移与多 CID
（``NEW_CONNECTION_ID`` / ``RETIRE_CONNECTION_ID`` + 路径验证），服务端 RETRY 地址
验证（``setRequireAddressValidation``），无状态重置，密钥更新（``updateKeys``），
``HANDSHAKE_DONE`` / ``NEW_TOKEN``。可选通过 ``qtng_test_quic_picoquic`` 与
``picoquicdemo`` 做进程级互通（见 ``3rdparty/README.md``）。
本阶段不含：HTTP/3。

8.2.3 Http3Connection 与 Http3Stream（HTTP/3）
++++++++++++++++++++++++++++++++++++++++++++++++

头文件 ``qtng/http3.h`` 提供基于本库 QUIC 的 HTTP/3（RFC 9114）客户端/服务端骨架：

* ``Http3Connection`` — 包装 ``QuicConnection``，自动创建单向控制流并发送
  ``SETTINGS``；``openStream`` / ``acceptStream`` 提供请求/响应流。
* ``Http3Stream`` — 在 QUIC 双向流上收发 HTTP/3 帧（``DATA`` / ``HEADERS`` /
  ``SETTINGS`` / ``GOAWAY`` 等）。
* ``qpackEncodeHeaders`` / ``qpackDecodeHeaders`` — QPACK（RFC 9204）头部编码/解码，
  使用静态表 + 字面量（无动态表）。

可选通过 ``QTNG_HTTP3_SERVER`` 环境变量指向外部 HTTP/3 服务器（如 nghttpx / h2o /
quiche）运行互操作测试（``qtng_test_http3_interop``）。本阶段不含：QPACK 动态表、
服务端完整 HTTP 状态机、PUSH。

8.3 Kademlia / BitTorrent DHT（BEP-5）
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

``DhtNode``（头文件 ``qtng/kademlia.h``）实现 `BEP-5 <http://www.bittorrent.org/beps/bep_0005.html>`_
规定的 **BitTorrent DHT** 节点。报文使用 bencode（见 §7.2），经**普通 UDP 数据报**传输——
不是 µTP。µTP（BEP-29）只用于后续 peer 传片，不在本模块范围内。

节点支持四个标准 RPC：``ping``、``find_node``、``get_peers``、``announce_peer``。
热数据在内存中；持久化走可插拔的 ``DhtStore``。

8.3.1 概念
++++++++++

**节点 ID / infohash。** 二者都是 20 字节 SHA-1，由 ``NodeId`` 表示。距离为按位 XOR：
``d(a,b) = a XOR b``。公共前缀越长，在键空间中越近。

**路由表。** 最多 160 个 k-bucket（``k = 8``）。桶 *i* 存放与本机 id 的 XOR 距离落在
对应比特区间的联系人。成功 RPC 会刷新联系人；桶满且出现新节点时，对最久未见节点
发 ping，无应答则替换。

**迭代查找。** ``find_node`` / ``get_peers`` 共用 α 并行搜索（``α = 3``）：查询当前
已知的最近联系人，合并返回的 ``nodes`` / ``nodes6``，直到最近集合稳定，再返回最多
``k`` 个联系人（``get_peers`` 时还可能带 ``values`` peer 列表）。

**Token。** ``get_peers`` 响应含短时 token，与请求方 IP 绑定。``announce_peer`` 必须
携带有效 token；qtng 的 token 为 ``SHA1(secret || IP || time_slot)[:8]``，时间槽约
10 分钟。

**Peer 与 DHT 节点。** ``DhtNodeInfo`` 是 DHT 联系人（id + UDP 端点）。``DhtPeer`` 是
torrent peer（IP + 下载端口），由 ``get_peers`` 返回、由 ``announce_peer`` 写入。

实现常量（私有）：RPC 超时 3 秒，peer TTL 约 30 分钟，token TTL 约 10 分钟。

8.3.2 Compact 编码
++++++++++++++++++

BEP-5 将联系人打包进 bencode 字段 ``nodes``、``nodes6``、``values`` 的不透明字节串：

==================== ===========================================
字段                 每条布局
==================== ===========================================
``nodes``（IPv4）    20 字节 id + 4 字节 IP + 2 字节大端端口（26）
``nodes6``（IPv6）   20 字节 id + 16 字节 IP + 2 字节大端端口（38）
``values`` peer v4   4 字节 IP + 2 字节大端端口（6）
``values`` peer v6   16 字节 IP + 2 字节大端端口（18）
==================== ===========================================

辅助函数：``encodeCompactNodes`` / ``decodeCompactNodes``（以及 ``*6`` / ``*Peers`` 变体）。

8.3.3 NodeId
++++++++++++

.. class:: NodeId

    .. attribute:: static const int Size

        固定为 ``20``。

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

        相对 ``*this`` 的桶下标为 ``0..159``；相等时为 ``-1``。

8.3.4 联系人与 Peer
+++++++++++++++++++

.. class:: DhtEndpoint

    DHT 节点的 UDP ``HostAddress`` + 端口。``isValid()`` 要求地址非空且端口非 0。

.. class:: DhtNodeInfo

    ``NodeId`` 加 ``DhtEndpoint``——路由表 / ``find_node`` 联系人。

.. class:: DhtPeer

    ``get_peers`` / ``announce_peer`` 中的 torrent peer 地址与端口。

8.3.5 DhtStore
++++++++++++++

.. class:: DhtStore

    持久化抽象。``DhtNode`` 在 ``open()`` 时加载，并在维护与查找过程中保存路由 /
    peer 变更。

    .. class:: DhtStore::StoredPeer

        ``DhtPeer peer`` 与 ``expireUnix``（Unix 秒；``<= now`` 时删除）。

    .. method:: virtual bool loadMeta(NodeId *id, std::string *tokenSecret) = 0
    .. method:: virtual bool saveMeta(const NodeId &id, const char *tokenSecret, size_t size) = 0
    .. method:: bool saveMeta(const NodeId &id, const std::string &tokenSecret)

        本机节点 id 与用于签发 announce token 的密钥。首次启动（尚无数据）时
        ``loadMeta`` 返回 false。

    .. method:: virtual std::vector<DhtNodeInfo> loadNodes() = 0
    .. method:: virtual bool saveNodes(const std::vector<DhtNodeInfo> &nodes) = 0

    .. method:: virtual std::vector<StoredPeer> loadPeers(const NodeId &infoHash) = 0
    .. method:: virtual bool putPeer(const NodeId &infoHash, const DhtPeer &peer, std::int64_t expireUnix) = 0
    .. method:: virtual bool removeExpiredPeers(std::int64_t nowUnix) = 0

    .. method:: virtual std::string errorString() const = 0

.. class:: MemoryDhtStore

    进程内 map。``DhtNode::open()`` 传入空 store 时自动使用。适合测试与临时节点。

.. class:: LmdbDhtStore

    基于 LMDB，命名库为 ``meta``、``nodes``、``peers``。构造路径经 ``LmdbBuilder``，
    默认 ``MDB_NOSUBDIR``（通常是单个文件而非目录）。

    .. method:: explicit LmdbDhtStore(const std::string &dirPath)
    .. method:: bool isOpen() const

8.3.6 DhtNode
+++++++++++++

协程阻塞式 API。``open()`` 绑定 UDP，并启动收包与定期维护协程（peer 过期清理、
经 ``find_node(self)`` 刷新桶）。请在协程上下文中调用 DHT 方法（与其它 qtng 网络
API 相同）。

.. class:: DhtNode

    .. method:: explicit DhtNode(const NodeId &id = NodeId())

        若 ``id`` 无效，``open()`` 从 store 加载或生成随机 id 并持久化。

    .. method:: bool open(std::uint16_t bindPort, std::shared_ptr<DhtStore> store = std::shared_ptr<DhtStore>(), HostAddress::NetworkLayerProtocol proto = HostAddress::IPv4Protocol)

        绑定 UDP（``0`` = 临时端口）。空 ``store`` 会创建 ``MemoryDhtStore``。
        绑定失败返回 false，见 ``errorString()``。

    .. method:: void close()
    .. method:: bool isOpen() const

    .. method:: NodeId id() const
    .. method:: std::uint16_t localPort() const
    .. method:: std::shared_ptr<DhtStore> store() const

        返回节点正在使用的 store。``open()`` 未显式传 store 时，返回节点内部创建的默认 ``MemoryDhtStore``。

    .. method:: bool bootstrap(const std::vector<DhtEndpoint> &seeds)

        对每个 seed 发 ping，再迭代 ``find_node(self)`` 填充路由表。
        结束后表非空则返回 true。

    .. method:: std::vector<DhtNodeInfo> findNode(const NodeId &target)

        迭代 ``find_node``；最多 ``k`` 个最近联系人。

    .. method:: std::vector<DhtPeer> getPeers(const NodeId &infoHash)

        迭代 ``get_peers``，并与本地已存的该 infohash peer 合并（去重）。

    .. method:: bool announcePeer(const NodeId &infoHash, std::uint16_t peerPort, const char *token, size_t tokenSize)
    .. method:: bool announcePeer(const NodeId &infoHash, std::uint16_t peerPort, const std::string &token = std::string())

        为 ``infoHash`` 宣告 ``peerPort``。``token`` 为空时，通过对最近节点的
        ``get_peers`` 获取 token。同时写入本地 peer，供后续 ``getPeers`` 使用。

    .. method:: int routingTableSize() const
    .. method:: std::string errorString() const

8.3.7 示例
++++++++++

持久化节点、bootstrap 与 peer 查找::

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
    node.announcePeer(info, /*torrent 监听端口*/ 51413);

本地双节点（测试）::

    qtng::DhtNode a, b;
    a.open(0);
    b.open(0);
    std::vector<qtng::DhtEndpoint> seeds;
    seeds.push_back(qtng::DhtEndpoint(qtng::HostAddress::LocalHost, b.localPort()));
    a.bootstrap(seeds);
    auto contacts = a.findNode(b.id());

8.3.8 范围与非目标
++++++++++++++++++

本模块**不**实现：

* BitTorrent peer 线协议或分片下载（见 §8.4 ``TorrentSession``）
* BEP-32 IPv6 DHT 扩展的完整矩阵（已支持基础 ``nodes6`` / IPv6 绑定）
* BEP-44 / BEP-46 可变 DHT 存储

µTP 见 §8.2.1（``UtpSocket``）。本模块的 peer 发现结果供给 §8.4 使用。

8.4 BitTorrent 下载栈
---------------------

``TorrentSession`` / ``TorrentHandle`` / ``TorrentMeta`` / ``MagnetLink``（头文件
``qtng/bt.h``，实现 ``src/bt.cpp``）提供面向网络程序的 **BitTorrent 核心下载栈**：
加载 ``.torrent`` 或 magnet URI、发现 peer、经 peer wire 传片、SHA-1 校验并写盘。
需用 ``-DQTNG_WITH_BT=ON`` 启用（默认关闭；关闭时定义 ``QTNG_NO_BT``）。

本栈**复用**已有 qtng 组件，不重复实现：

* §7.2 ``Bencode``：``.torrent`` / tracker / 扩展协议报文
* §8.3 ``DhtNode``：``get_peers`` / ``announce_peer``（默认开启；
  可向构造函数或 ``setDhtNode()`` 传入 ``shared_ptr<DhtNode>`` 以共享同一节点；
  无 tracker 的 magnet 依赖 DHT）
* §8.2.1 ``UtpSocket`` 与 TCP ``Socket``，均经 ``SocketLike`` 接入 peer 传输
  （出站优先 µTP，失败回退 TCP；入站尽可能同时监听）
* ``HttpSession``：HTTP(S) tracker；UDP tracker 遵循 BEP-15
* ``MessageDigest::Sha1``：infohash 与分片哈希
* ``InfoHash`` 是 ``NodeId`` 的类型别名（20 字节 SHA-1）

**Magnet（BEP-9）。** ``MagnetLink::parse`` 支持 v1 magnet（``xt=urn:btih:``，
40 位十六进制或 32 位 base32 infohash，可选 ``dn`` / ``tr`` / ``x.pe``）。
``TorrentSession::addMagnet`` / ``addMagnetUri`` 先以 infohash 入群，再经 BEP-10
扩展握手与 BEP-9 ``ut_metadata`` 拉取 info 字典，随后开盘下载。该阶段对应
``TorrentStats::Metadata``。尚不支持 BitTorrent v2 magnet（``urn:btmh``）。

第一期支持多文件种子、rarest-first 选片、简单 endgame，以及 magnet 元数据交换。
尚未包含：MSE 协议加密、PEX、webseed、BitTorrent v2。

**按需读。** ``TorrentHandle::hasPiece`` / ``prioritizePieces`` / ``waitPiece`` /
``readFile`` 供虚拟文件系统等场景在协程内按偏移拉片：``PiecePicker`` 优先调度高
优先级 piece，``waitPiece`` 在 ``commitPiece`` 后唤醒。须在协程中调用。

示例::

    auto dht = std::make_shared<qtng::DhtNode>();
    qtng::TorrentSession session(dht);  // 或默认构造后再 session.setDhtNode(dht)
    session.setDownloadDir("/tmp/downloads");
    session.setDhtEnabled(true);
    session.setUtpEnabled(true);
    qtng::TorrentHandle h = session.addMagnetUri(
        "magnet:?xt=urn:btih:0123456789abcdef0123456789abcdef01234567");
    // 或: session.addTorrentFile("ubuntu.torrent");
    session.start();
    h.wait();  // 协程内阻塞直至完成或出错

    qtng::TorrentStats st = h.stats();
    // st.progress(), st.peersConnected(), st.state(), ...

Qt Widgets 演示见 ``examples/btclient/``（支持 ``.torrent`` 路径或 magnet URI）。

8.5 SSH 协议
------------

``SshServer`` / ``SshClient`` / ``SshChannel``（头文件 ``qtng/ssh.h``，实现
``src/ssh.cpp``）提供 SSH 协议实现，用于托管交互式终端应用，或连接 SSH 服务器。
需用 ``-DQTNG_WITH_SSH=ON`` 启用（默认关闭；关闭时定义 ``QTNG_NO_SSH``，无加密时强制关闭）。

**服务器**端托管交互式 "session" 通道。与完整的 ``sshd`` 不同，它不会 fork/exec
shell：``SshApplication`` 回调收到终端字节流以及 resize/信号通知，因此 TUI 在进程内运行。

* ``SshServer`` — ``BaseStreamServer`` 子类。用 ``setHostKey()`` 配置主机密钥，
  用 ``setAuthenticator()`` 配置认证（密码和/或公钥），用 ``setApplication()`` 设置
  交互式应用，用 ``setBanner()`` 设置认证阶段的 ``SSH_MSG_USERAUTH_BANNER``，
  用 ``setMaxAuthTries()`` / ``setLoginTimeout()`` 限制认证阶段。
  ``processRequest(shared_ptr<SocketLike>)`` 是公开的：既可由 ``serveForever()`` /
  ``start()`` 的 accept 循环调用，也可手动传入已连接的 ``SocketLike``（KCP、Noise、
  DataChannel、TLS 等），以便在任意底层传输上托管 SSH。
* ``SshChannel`` — 单个 session 通道。``send()`` / ``recv()`` / ``sendall()`` /
  ``recvall()`` 传输终端字节流，重载签名对齐 ``Socket`` / ``QuicStream``
  （``char*`` 与 ``std::string``）；``sendStderr()`` / ``recvStderr()`` /
  ``sendallStderr()`` / ``recvallStderr()`` 传输 ``SSH_MSG_CHANNEL_EXTENDED_DATA``
  type 1。客户端通道请求：``requestPty()`` / ``requestShell()`` /
  ``requestExec()`` / ``requestSubsystem()`` / ``setEnv()`` /
  ``requestWindowChange()`` / ``sendSignal()``。``requestWindowChange()`` 与
  ``sendSignal()`` 使用 ``want_reply=false``（RFC 4254 §6.7 / §6.9）。``sendExitStatus()`` 上报退出状态；
  ``hasExitStatus()`` / ``exitStatus()`` 读取对端 ``exit-status``。服务器在
  ``SshApplication::run()`` 返回后会自动发送 ``exit-status`` 0。
* ``SshChannelCallback`` — 连接读循环投递的 resize / 信号 / 关闭 / stderr /
  exit-status / exit-signal 通知（通过 ``SshChannel::setCallback()`` 安装）。
* ``SshAuthenticator`` — ``checkPassword()`` 和/或 ``checkPublicKey()``
  （后者接收原始 SSH 公钥 blob，如 ``"ssh-rsa" || e || n`` 或
  ``"ssh-ed25519" || key``）。

**客户端**是协议客户端（非 TUI）：``SshClient::connect(host, port)`` /
``connect(HostAddress, port)`` 建立 TCP 连接；也可 ``connect(shared_ptr<SocketLike>)``
接管已连接的任意 ``SocketLike``（KCP、Noise、DataChannel、TLS 等）。
版本交换遵循 RFC 4253 §5.1：对端标识 ``SSH-2.0-...`` 以及兼容形式 ``SSH-1.99-...``
都按 SSH 协议 2 协商（单独的 ``SSH-1.x`` 会被拒绝）。
``SshHostKeyVerifier`` 进行 known_hosts 式主机密钥校验；``authenticate()`` 先尝试
``password``，若失败且服务器提供 ``keyboard-interactive`` 则按 RFC 4256 回退；
``authenticateWithPublicKey()`` 用 RSA 或 Ed25519 公钥登录；``openSessionChannel()``
返回 session 通道（成功 userauth 之后不再发第二次 ``SERVICE_REQUEST``）。
传输选项：``setServerAliveInterval()`` / ``setServerAliveCountMax()``（OpenSSH 风格
``keepalive@openssh.com``）、``setRekeyLimit(bytes, intervalSeconds)``（``0`` 关闭对应
触发条件）、``setCompression(true)`` 以提供 ``zlib@openssh.com``（认证成功后延迟启用）。

协商算法优先现代默认值并保留旧对端兼容：``curve25519-sha256`` KEX（含
``ext-info-c`` / ``kex-strict-*`` 信号）、主机密钥 ``ssh-ed25519`` 再 RSA SHA-2、
密码套件 ``chacha20-poly1305@openssh.com`` 再 AES-GCM 再 AES-CTR、MAC
``hmac-sha2-256-etm@openssh.com`` / ``hmac-sha2-256`` / ``hmac-sha1``
（AEAD 密码套件下不使用 MAC）。非目标：mux / ControlPersist、主机名 canonicalize、
端口转发。

可运行示例见 ``examples/ssh-bbs/``——一个基于 SSH 的 BBS 式服务器端终端应用，
演示了 PTY 分配、窗口尺寸变更与信号投递::

    SshServer server(HostAddress::Any, 2222);
    server.setHostKey(hostKey);                        // PrivateKey
    server.setAuthenticator(std::make_shared<DemoAuthenticator>());
    server.setApplication(std::make_shared<BbsApplication>());
    server.setBanner("Welcome to the qtng SSH BBS.\r\n");
    server.setMaxAuthTries(3);
    server.setLoginTimeout(60.0f);
    server.serveForever();                             // 协程内阻塞


9. NAT 穿透：STUN / TURN / mDNS
-------------------------------

本章介绍三个用于 NAT 穿透与局域网服务发现的 UDP 协议。三者默认编译（无 CMake
开关），与 qtng 其余部分一样采用协程模型：每个对端由后台 ``recvLoop`` 协程
收发报文，请求/应答通过 transaction id 等待表匹配。

* **STUN**（RFC 8489）—— ``StunClient`` 探测本地套接字的 server-reflexive
  （NAT 映射）地址；``StunServer`` 用 ``XOR-MAPPED-ADDRESS`` 应答 Binding 请求。
* **TURN**（RFC 8656）—— ``TurnClient`` 在 ``TurnServer`` 上分配中继地址，
  通过中继与任意对端交换数据报，在对称 NAT 后也能工作。认证使用长期凭证
  （``MD5(username:realm:password)``），按对端的权限（permission）与通道
  （channel）绑定降低每包开销。
* **mDNS**（RFC 6762/6763）—— ``MdnsBrowser`` 通过 224.0.0.251 / ff02::fb
  多播组浏览 ``.local`` 服务实例并解析主机名；``MdnsResponder`` 注册本地服务
  与主机记录并应答查询。

头文件：``qtng/stun.h``、``qtng/turn.h``、``qtng/mdns.h``。报文级编解码
（``StunMessage`` 与 DNS 编解码）位于私有头 ``qtng/private/stun_p.h`` /
``qtng/private/turn_p.h`` / ``qtng/private/mdns_p.h``，并经过 RFC 5769 测试
向量验证。

9.1 STUN
^^^^^^^^

``StunClient`` 绑定临时 UDP 套接字（``open()``），用 ``query()`` 发送 Binding
请求：:

    StunServer server;                    // 服务端
    if (server.open(HostAddress::AnyIPv4, 3478)) {
        // ... 在后台 recvLoop 中提供服务 ...
    }

    StunClient client;
    client.open();
    StunClientInfo info = client.query("stun.example.com", 3478, 3.0f);
    if (info.ok()) {
        ngDebug() << "mapped address:" << info.mappedAddress()
                  << "port:" << info.mappedPort() << "rtt:" << info.rtt();
    }

``StunServer`` 以 XOR 编码的 ``XOR-MAPPED-ADDRESS``（RFC 8489 §15.2）应答
Binding 请求；非 Binding 请求返回 400。服务端同样提供 ``localPort()``，
方便测试绑定 0（临时端口）。

9.2 TURN
^^^^^^^^

TURN 服务器为每个客户端 5 元组分配一个中继 UDP 套接字，并为每个分配运行一个
转发协程：来自已授权对端的数据报，在客户端为该对端绑定通道时以
``ChannelData`` 帧投递，否则以 ``DATA`` indication 投递。

客户端示例：::

    TurnServer server;                    // 服务端
    server.open(HostAddress::AnyIPv4, 3478, "qtng",
                [](const std::string &user, const std::string &) {
                    return user == "alice" ? std::string("secret") : std::string();
                });

    TurnClient client;
    if (client.open("turn.example.com", 3478, "alice", "secret", 5.0f)) {
        HostAddress peer("192.0.2.7");
        client.sendTo(peer, 5000, "hello via relay");
        // 或 client.sendIndication(peer, 5000, "...");  // Send indication 路径
        HostAddress from;
        std::uint16_t fromPort = 0;
        std::string data = client.recvFrom(&from, &fromPort, 5.0f);
    }

* ``open()`` 完成 Allocate 并自动处理 401 长期凭证质询（realm/nonce）。
  username/password 为空表示"无需认证"，要求服务端未配置 auth 回调。
* ``sendTo()`` 首次使用时自动创建权限并绑定通道，之后以 ``ChannelData``
  中继；``sendIndication()`` 始终走 Send indication。
* ``permit()`` 为对端地址创建 CreatePermission；只有接收方持有发送方地址的
  权限后，对端回程流量才会被投递（RFC 8656 §9）。
* ``refresh()`` 续期分配；服务端 ``setDefaultLifetime()`` 控制授予的存活
  时间。过期分配由维护协程清理。

9.3 mDNS
^^^^^^^^

``MdnsResponder`` 注册服务实例与主机记录；``MdnsBrowser`` 负责发现。为了测试
确定性，两端可在环回上通过 ``MdnsBrowser::setServer()`` 定向单播查询；不设置
时查询发往多播组（IPv4 为 224.0.0.251）。::

    MdnsResponder responder;
    responder.open(HostAddress::AnyIPv4, 5353);
    responder.setHostName("printer.local");
    responder.registerHost("printer.local", { HostAddress("192.168.1.5") });
    responder.registerService("MyPrinter", "_http._tcp.local", 8080,
                              { { "path", "/print" } });

    MdnsBrowser browser;
    browser.open();  // 绑定 5353 并加入多播组
    std::vector<MdnsService> services = browser.browse("_http._tcp.local", 3.0f);
    for (const MdnsService &svc : services) {
        ngDebug() << svc.instance << svc.host << svc.port << svc.txt["path"];
    }
    std::vector<HostAddress> addrs = browser.lookup("printer.local", 3.0f);

对 PTR 查询的应答会在同一个报文中打包 PTR 记录及对应的 SRV、TXT 和 A/AAAA
记录（RFC 6762 additional records），因此一次 ``browse()`` 往返即可拿到实例、
端口、TXT 属性与地址。``resolve()`` 在需要时对 SRV 目标重新查询 A/AAAA。


10. 缓冲区工具
---------------

qtng 在网络代码中用到的两个字节缓冲区都位于命名空间 ``qtng::utils``,
二者服务不同的需求。

10.1 ByteBuffer(游标式,面向流解码器)
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

``ByteBuffer``(位于 ``qtng/utils/string_utils.h``)是一个游标式的字节缓冲区,
面向那些需要"peek 一段区域而不消费它、之后再消费前缀"的流解码器。消费前缀
只是推进读游标(O(1));只有当消费前缀累积超过阈值时,才进行一次把未消费窗口
搬到前端的 compact,因此摊还成本为 O(1)/字节。它是 e.g. SSH 帧缓冲所采用的
"最少移动"形态。

.. code-block:: c++

    qtng::utils::ByteBuffer buf(4096);
    buf.append("hello", 5);
    buf.consume(2);
    char out[4];
    buf.read(0, out, 3);   // peek 而不消费
    std::size_t avail = buf.available();

10.2 SliceRingBuffer(双映射字节双端队列)
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

``SliceRingBuffer``(位于 ``qtng/utils/slice_ring_buffer.h``)是一个字节级别
的双端队列,底层由虚拟内存双映射支撑:两块相邻的虚拟内存区映射到同一块物理
页,因此无论环形在物理上绕了多远,有效数据窗口在虚拟地址空间里始终是连续的。
它是 ``ByteBuffer`` 的互补:它维护一个字节 deque,并通过 ``data()`` 交出一整段
连续滑动窗口,非常适合零拷贝地把数据喂给 fd(``writev``/``readv``),也适合
希望整帧作为单一内存块的解码器。``push_front``/``push_back`` 会自动扩容。

.. code-block:: c++

    qtng::utils::SliceRingBuffer rb(4096);
    rb.push_back("hello", 5);
    rb.push_front(">>", 2);
    // 即使 push 让环形在物理上绕界,data() 仍然是一段连续的 size() 字节。
    const char *p = rb.data();
    std::size_t n = rb.size();
    // 无需拷贝即可喂给 fd:
    // write(fd, p, n);
    rb.pop_front(3);
    rb.push_back('!');

关键成员:

* ``size()`` -- 活跃字节数。
* ``data()`` -- 指向活跃窗口头部;前 ``size()`` 字节是单一连续区域。
* ``capacity()`` -- 已映射的物理容量(向下对齐到页)。
* ``push_back(data, n)`` / ``push_front(data, n)`` -- 追加/前置,自动扩容。
* ``pop_front(n)`` / ``pop_back(n)`` -- 从任一端丢弃(自动钳制)。
* ``clear()`` -- 丢弃所有字节,保留映射。
* 别名 ``append``/``prepend``/``consume`` 与 ``ByteBuffer`` 的流解码词汇对应。

该类可移动但不可拷贝,且不是线程安全的(单线程使用,同 ``ByteBuffer``)。
扩容时的 rehoming 与反别名 recenter 都是内部实现;公开接口稳定。


11. 值类型
-----------

``qtng::String`` 与 ``qtng::ByteArray``(位于 ``qtng/types/string.h`` 与
``qtng/types/bytes.h``)是隐式共享的值类
型:拷贝只增加一次原子引用计数,内容不可变(没有 ``detach()``,也没有可写的
``operator[]``)。增量构建字符串用 ``StringBuilder``;拼接固定的若干片段用
``operator+``,它只分配一次。

两者共享同一套存储布局,但语义不同:

* ``String`` 是**文本**;``ByteArray`` 是**字节**。两者之间没有隐式转换;显式转换用
  ``String::fromUtf8(const ByteArray &)`` 与 ``String::toUtf8()``。由于 ``String``
  本身就以 UTF-8 存储,这两个转换既不做转码也不做校验,只是把内容按字节原样重解释;
  内容超过内联容量时两个句柄共享同一块存储(O(1),不复制)。
* ``String::size()``、``length()``、``count()`` 以及所有下标与切片长度都按
  **UTF-8 code point** 计数(同 ``QString``)。``String("héllo").size()`` 为 5。
  字节数用 ``byteSize()``(供 ``data()``/``toUtf8String()``/序列化使用)。非法
  UTF-8 被容忍:一段非法或被截断的序列按一个 code point 计,因此恒有
  ``size() <= byteSize()``,且不会越界读取。
* ``ByteArray`` 的方法按字节操作(同 ``QByteArray``)。

两者都可直接用 ``MsgPackStream`` 序列化:``operator<<``/``operator>>`` 把
``String`` 按 MessagePack **str** 读写,把 ``ByteArray`` 按 **bin** 读写,wire
类型由 C++ 类型决定,不必再从裸 ``std::string`` 去猜。这两个运算符声明在类型头里
(包含 ``qtng/types/string.h`` 或 ``qtng/types/bytes.h`` 即可),内部用
``byteSize()``,因此内嵌的 ``'\0'`` 与非 ASCII 内容都能原样往返。

两者都不保证 NUL 结尾,也没有 ``c_str()``;内容可以包含 ``'\0'``,只有
``size()``/``byteSize()`` 定义长度。

所有值类型都支持 ``std::ostream`` 输出,因此可以直接交给 qtng 的日志辅助函数:

.. code-block:: c++

    qtng::String name = "qtng";
    qtng::Vector<int> ids{2, 1};
    ngDebug() << "name:" << name << "ids:" << ids;

``String``、``ByteArray`` 与 ``StringBuilder`` 按原样写出字节(不加引号、不做转义,
与 ``std::string`` 一致)。顺序容器输出为 ``[a, b]``,集合为 ``{a, b}``,映射为
``{key: value, ...}``;每个元素都调用自身的 ``operator<<``,因此嵌套类型可用。
``StringConcat``(``a + b`` 的类型)会先物化为 ``String`` 再输出;
``CaseSensitivity`` / ``CodecError`` / ``CodecStatus`` 输出枚举名。这些运算符都定义在
类型头里,包含对应类型即可使用。

日志辅助函数还额外接受 STL 容器,输出括号与 qtng 容器相同:``std::vector`` /
``std::list`` / ``std::deque`` / ``std::array`` 为 ``[a, b]``,``std::set`` /
``std::unordered_set`` 为 ``{a, b}``,``std::map`` / ``std::unordered_map`` 为
``{key: value, ...}``。元素会递归格式化,因此
``std::map<std::string, std::vector<int>>`` 输出为 ``{a: [1, 2]}``。
``StringList`` 不需要任何特例:它就是一个普通序列,输出为 ``[a, b, c]``。

.. code-block:: c++

    qtng::StringList args{"a", "b", "c"};
    ngDebug() << "args:" << args;                        // args: [a, b, c]
    ngDebug() << std::map<std::string, int>{{"a", 1}};   // {a: 1}

这段格式化实现在 ``qtng/utils/logging.h`` 的 ``LogStream`` 内部,而不是靠
``operator<<``:给 ``std`` 类型定义运算符必须写进 ``std`` 命名空间,那是不允许的。
由此产生的限制是 STL 容器只能通过 ``ngDebug()`` 等日志辅助函数使用;裸
``std::ostream`` 仍然拒绝它们。

.. code-block:: c++

    qtng::String s = "héllo";                        // 5 个 code point,6 字节
    s.size();                                        // 5
    s.byteSize();                                    // 6
    s.toUpper();                                     // "HÉLLO"
    s.contains("é");                                 // true
    s.indexOf("llo");                                // 2(code point 下标)
    qtng::StringList parts = s.split('l');           // ["hé", "", "o"]
    qtng::String joined = parts.join("-");           // "hé--o"

String 接口要点(全部非变异,均返回新的 String):

* 长度与元素:``size()``/``length()``/``count()``、``byteSize()``、
  ``at()``/``operator[]``/``front()``/``back()``(返回 code point;越界得到 0)、
  ``constData()``。
* 切片:``left()``、``right()``、``mid()``、``sliced()``、``chopped()``。
* 搜索:``indexOf()``/``lastIndexOf()``(返回 code point 下标或
  ``String::npos``)、``contains()``、``startsWith()``、``endsWith()``、
  ``count(needle)``/``count(char)``。
* 变换:``trimmed()``、``simplified()``、``toLower()``、``toUpper()``
  (ASCII、Latin-1、希腊字母与西里尔字母)、``replaced()``、``repeated()``。
* 拆分与连接:``split()`` 返回 ``StringList``,其成员 ``join()`` 负责连接。
* 数值:``String::number()`` 与 ``toInt()``/``toUInt()``/``toLongLong()``/
  ``toULongLong()``/``toDouble()``/``toFloat()``,可选 ``bool *ok``。
* 字节:``String::fromUtf8(ba)`` 与 ``toUtf8()``——把 UTF-8 字节显式、零拷贝地重解释为
  ``ByteArray`` 并转回(不做转码、不做校验;长内容共享同一块存储)。
* 字符集转码:``fromEncoded`` / ``toEncoded``(以及薄包装 ``fromGbk`` / ``toGbk``、
  ``fromLatin1`` / ``toLatin1``、``fromLocal8Bit`` / ``toLocal8Bit``)走操作系统——
  Linux/BSD 运行时解析 ``iconv``,macOS 使用系统 ``libiconv``,Windows 使用 code page。
  库内不带码表。结果写入 out 参数,返回 ``CodecStatus``(``Ok``、``Unavailable``、
  ``UnknownEncoding``、``InvalidInput``),不抛异常。``CodecError`` 选择非法序列的处理
  方式(``Strict``、``Ignore``、``Replace``、``BackslashReplace``、
  ``XmlCharRefReplace``),语义对齐 Python。声明见 ``qtng/types/text_codec.h``。
* 比较:``==``、``!=``、``<``、``<=``、``>``、``>=``。
* 大小写:``compare()``、``contains(needle, cs)``、``replaced(before, after, cs)``
  接受 ``CaseSensitivity``(``CaseSensitive`` / ``CaseInsensitive``)。折叠是
  1:1 的,覆盖 ASCII、Latin-1、希腊字母与西里尔字母。

``StringList`` 是 ``Vector<String>`` 再加上非容器通用的 ``QStringList`` 词汇:
``join()``(``String`` 或 ``char`` 分隔符)、``filter()``、``sort(cs)``、
``replaceInStrings(before, after, cs)``、``removeDuplicates()``(返回删除的个数;
先排序再去掉相邻重复,因此保留下来的元素顺序会变),以及 ``contains()`` /
``indexOf()`` / ``lastIndexOf()`` 的大小写不敏感重载。因为它就是 ``Vector<String>``,
所以流输出与日志输出都是序列形式(``[a, b]``)。容器通用方法
(``isEmpty`` / ``first`` / ``last`` / ``value`` / ``takeFirst`` / ``removeAll`` …)
全部继承自 ``Vector``;「未找到」用 ``npos``(``size_type(-1)``),不是 Qt 的
``int -1``。

COW 容器
^^^^^^^^

``qtng::Vector``、``Deque``、``List``、``Map``、``Set``、``UnorderedMap`` 与
``UnorderedSet``(位于 ``qtng/types/containers.h``)是隐式共享的包装类型,分别包住对应的
STL 容器:拷贝只增加一次原子引用计数,首次写入时才 detach 出一份私有副本。在 STL 的交集
之上,它们补了一层 Qt 容器惯用 API:

* ``isEmpty()``——``empty()`` 的 Qt 写法。
* 序列容器(``Vector``/``Deque``/``List``):``removeAll()``、``removeOne()``、
  ``removeFirst()``/``removeLast()``、``takeFirst()``/``takeLast()``、
  ``prepend()``/``append()``、``contains()``/``count()``、``indexOf()``/``lastIndexOf()``
  (返回下标或 ``npos``)、``first()``/``last()``、``startsWith()``/``endsWith()``、
  ``removeIf()``、``fill()``,以及反向迭代(``rbegin()``/``rend()``)。
* ``Vector`` 与 ``Deque`` 另有按下标操作的一批:``removeAt()``/``takeAt()``/
  ``insert(i, v)``/``replace()``/``value()``/``swapItemsAt()``/``move()``;``Vector``
  还有 ``squeeze()``。``List`` 故意不提供这些:``std::list`` 没有随机访问,给了也只是
  O(n) 陷阱。
* ``Map``/``UnorderedMap``:``remove()``、``take()``、``value()``、``keys()``、
  ``values()``、``key()``、``insert(k, v)``(覆盖同 key)、``unite()``、``removeIf()``;
  有序的 ``Map`` 还有 ``firstKey()``/``lastKey()``/``first()``/``last()``。
* ``Set``/``UnorderedSet``:``remove()``、``removeIf()``、``unite()``、``intersect()``、
  ``subtract()`` 与 ``values()``。

这些方法遵循同一条 COW 规则:const 重载(``indexOf``、``contains``、``count``、
``value``、``keys``、``values``、各只读 ``first()``/``last()`` 等)只读、绝不 detach;
变异重载先 detach。"未找到"是 ``npos``(``size_type(-1)``),而不是 Qt 的整型 ``-1``。
越界下标与缺失的 key 都有定义——返回哨兵值(如 ``T()``)或按无操作处理——不产生未定义
行为。``Map`` 的 ``firstKey()``/``lastKey()``/``first()``/``last()`` 要求 map 非空。

JSON
^^^^

``qtng/types/json.h`` 提供 Qt 风格的 JSON:``JsonValue``(不可变变体,容纳 null、
bool、double、string、array 或 object)、``JsonArray``(``Vector<JsonValue>``)与
``JsonObject``(``Map<String, JsonValue>``),以及负责解析/序列化的
``JsonDocument`` 和用于诊断的 ``JsonParseError``。API 与 ``QJsonValue`` /
``QJsonArray`` / ``QJsonObject`` / ``QJsonDocument`` 对齐,Qt 侧代码可以机械迁移;
唯一放宽之处是文档顶层允许任意 JSON 值(``isArray()``/``isObject()`` 仍只对相应类型
为真)。

.. code-block:: c++

    qtng::JsonObject object;
    object.insert("name", qtng::JsonValue("qtng"));
    object.insert("version", qtng::JsonValue(1));          // 精确整数
    object.insert("nested", qtng::JsonValue(qtng::JsonArray{qtng::JsonValue(true)}));

    qtng::JsonDocument doc(object);
    qtng::String compact = doc.toJson(qtng::JsonDocument::Compact);
    qtng::String indented = doc.toJson(qtng::JsonDocument::Indented);

    qtng::JsonParseError error;
    qtng::JsonDocument parsed = qtng::JsonDocument::fromJson(compact, &error);
    if (error.error != qtng::JsonParseError::NoError) {
        // error.error 是枚举,error.offset 是字节位置
    }

``JsonValue`` 是**不可变快照**:构造时把输入复制进一份共享且永不修改的值,因此之后
修改原来的 ``JsonArray``/``JsonObject`` 不会影响它。所有取值函数都不抛异常:类型不符
或 key/下标缺失时返回传入的默认值(或 null 值)。

实现与测试共同遵循的契约:

* **语法**:严格 RFC 8259。不接受注释、尾随逗号、单引号、``NaN``/``Infinity``、
  BOM,字符串内不接受裸控制字符;顶层值之后只允许空白。
* **对象键**:有序(按字节比较),重复键保留后出现的值。
* **数字**:能放进 ``std::int64_t`` 的整数字面量按整数精确保存并原样输出;带小数
  或指数、或超出该范围的整数按 ``double`` 保存。序列化使用能 bit-exact 回读的最短
  十进制表示(保留 ``-0.0``);非有限 double 输出 ``null``。解析与格式化都不依赖
  ``LC_NUMERIC``。``operator==`` 在整数域判定整数与浮点是否相等,因此 2^53 以上
  不会被 double 的舍入误判为相等。
* **字符串**:内容必须是合法 UTF-8;裸控制字符与未配对 UTF-16 代理项
  (``\uD800``-``\uDFFF``)被拒绝。非 ASCII 原样输出 UTF-8,``/`` 不转义。
* **限制**:嵌套深度默认 512(超限报 ``DeepNesting``,而不是栈溢出),输入大小默认
  64 MiB(``DocumentTooLarge``)。两者都是每次调用的参数。
* **偏移**:``JsonParseError::offset`` 是以 ``String::byteSize()`` 为坐标系的
  0 起**字节**偏移;``NoError`` 时为 -1。

``JsonParseError::ParseError`` 与其触发条件:

* ``MissingObject`` —— 对象键缺失,或对象键不是字符串。
* ``UnterminatedObject`` —— 对象内部遇到输入结束。
* ``UnterminatedArray`` —— 数组内部遇到输入结束。
* ``MissingNameSeparator`` —— 对象键后没有 ``:``。
* ``MissingValueSeparator`` —— 成员/元素后既没有 ``,`` 也没有闭合括号。
* ``IllegalValue`` —— 需要值,但该字节无法开始一个值(空文档与纯空白文档也归入此类)。
* ``IllegalNumber`` —— 数字格式错误(前导零、缺数字、溢出)。
* ``TerminationByNumber`` —— 数字后紧跟了不能合法跟随它的字符。
* ``IllegalEscapeSequence`` —— 未知转义,或 ``\u`` 后不是十六进制数字。
* ``IllegalUTF8String`` —— 非法 UTF-8、裸控制字符,或未配对代理项。
* ``UnterminatedString`` —— 字符串内部遇到输入结束。
* ``DeepNesting`` —— 嵌套超过深度限制。
* ``DocumentTooLarge`` —— 输入超过大小限制。
* ``GarbageAtEnd`` —— 顶层值之后还有非空白内容。

除非传入 ``-DQTNG_WITH_TYPES=OFF``,该模块都会被编译。关闭后 ``qtng::types``
(``String``、``ByteArray``、容器与 JSON)既不编译、也不安装,``<qtng.h>`` 也不再
引入它;qtng 的其它部分不受影响,使用方会看到 ``QTNG_NO_TYPES``。单元测试是
``tests/test_json.cpp``(通过 ctest 运行 ``qtng_test_json``),并与 Python ``json``
模块离线生成的 2000 条结构指纹交叉比对。传入
``-DQTNG_JSON_TESTSUITE_DIR=<解压后的 nst/JSONTestSuite>`` 会额外启用 RFC 8259
一致性语料:所有 ``y_`` 用例必须解析成功且往返稳定,所有 ``n_`` 用例必须被拒绝,
``i_`` 用例(实现定义)跳过。语料不入库,未传该选项时该用例显示为 skipped。
``-DQTNG_BUILD_FUZZERS=ON`` 可构建仅支持 clang 的 libFuzzer harness。
