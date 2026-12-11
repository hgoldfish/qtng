Qt5/Qt6 可选兼容层
==================

**qtng 核心库**（``libqtng``）不依赖 Qt。若 Qt 应用需要旧版 **qtnetworkng** API（``QString``、
``QByteArray``、``startQtLoop()``、``qAwait()`` 等），请使用 ``qt/`` 下的可选兼容层。

构建集成
--------

在工程中 ``include(qt/CMakeLists.txt)`` 并链接 ``qtnetworkng``::

    include(/path/to/qtng/qt/CMakeLists.txt)
    target_link_libraries(myapp PRIVATE qtnetworkng)

该目标：

* **PUBLIC**：``qt/include`` 与 Qt5/6::Core
* **PRIVATE**：``qtng`` 核心（**不会**向消费者传播核心头文件路径）

核心与 Qt API 的命名空间
~~~~~~~~~~~~~~~~~~~~~~~~

Qt API 位于 ``QTNETWORKNG_NAMESPACE``（默认 ``qtng``，见 ``qt/include/config.h``）。
核心库使用独立宏 ``QTNG_NAMESPACE``（默认 ``qtng``，见 ``include/qtng/config.h``）。
binding 源码只通过 ``QTNG_NAMESPACE`` 引用核心类型，不硬编码命名空间名。``qt/CMakeLists.txt``
自己引入核心时，会在 ``add_subdirectory`` 之前把 CMake 缓存 ``QTNG_NAMESPACE`` 钉为
``qtng_core``，避免与 Qt API 的符号冲突。**不要**再用 ``#define qtng ...`` 或
``target_compile_definitions(... qtng=...)`` 去劫持核心命名空间。

若工程里已经存在 ``qtng`` 目标（别的检出，或父工程先加了核心），binding 直接复用它、不改动父
工程的 ``QTNG_NAMESPACE``，但要求该目标按 ``qtng_core`` 编译：已编译的目标无法改名，其它取值
（包括默认的 ``qtng``）都会让 configure 直接报错。

单独构建核心时默认仍是 ``qtng``；若要改名，在 configure 时传入
``-DQTNG_NAMESPACE=<name>``。

兼容层支持 **Qt 5.6 及以上**（Qt 5.x 系列）与 Qt 6。

通过 ``add_subdirectory`` 引入时，兼容层会把选定的 Qt 主版本号 ``QTNG_QT_VERSION_MAJOR``
（值为 ``5`` 或 ``6``）经 ``PARENT_SCOPE`` 导出给父工程；父工程可直接据此选择自己的 Qt 组件，
无需重复探测::

    find_package(Qt${QTNG_QT_VERSION_MAJOR}Core CONFIG REQUIRED)

当系统同时安装了 Qt5 与 Qt6 时，可用 CMake 缓存选项 ``QTNG_QT_VERSION`` 选择使用哪一个：

* ``auto``（默认）—— 找到 Qt5 则优先使用 Qt5，否则用 Qt6
* ``5`` —— 强制 Qt5
* ``6`` —— 强制 Qt6

示例（强制 Qt6）::

    cmake -S /path/to/qtng/qt/examples/fetch_web_content -B build-fetch -DQTNG_QT_VERSION=6

Windows XP（Qt 5.6）
~~~~~~~~~~~~~~~~~~~

Qt 5.6 是最后一个支持 Windows XP 的 Qt 版本。在 Windows 上以 Qt 5.6 构建兼容层时，检测到的 Qt
版本会替你选定 XP API 级别：只要 ``Qt5Core_VERSION`` 低于 5.7，就把核心与兼容层目标的
``WINVER`` 与 ``_WIN32_WINNT`` 固定为 ``0x0501``，从而让系统头文件隐藏 Vista 及更高版本的 API，
并把 qtng 的 XP 回退路径（``GetTickCount()``、``CancelIo()``）编译进去。无需任何选项。这些定义按
目标（per-target）施加而非全局，因此不会与外带的 LibreSSL 冲突——后者在自己的翻译单元里固定
``_WIN32_WINNT=0x0600``。

以上只覆盖编译期。要让产出的可执行文件真正能在 Windows XP 上加载，其 PE 子系统版本还必须设为
5.1（MinGW 默认盖 5.2，即 XP x64 / Server 2003），并且最好把 pthread 运行时静态链接。这两项属于
工具链文件而非本处，因为正确的子系统版本对 XP x64 与非 XP 目标并不相同；可参考
``examples/joker/cmake/toolchain-mingw-win32.cmake``。

XP 二进制应使用 Qt 5.6 自带的 MinGW 工具链（GCC 4.9.2）构建。MSVC 2013 不可用：qtng 使用了
``constexpr`` 与 ``std::make_unique``，MSVC 2013 并不提供。仅核心库（不含 Qt）的 XP 构建不在
此处范围内；这种场景请直接在工具链里设置 ``_WIN32_WINNT``，核心 ``CMakeLists.txt`` 已不再对它
暴露选项。

编译器要求
----------

Qt5 目标以 C++11 编译，Qt6 目标以 C++17 编译（``qtnetworkng`` 目标通过
``target_compile_features`` 声明该标准，因此会传播给使用方，而不会改动宿主项目的
``CMAKE_CXX_STANDARD``）。Qt6 头文件使用了 ``<filesystem>``，因此编译 Qt6 版本需要
C++17 编译器（GCC 8+、Clang 7+ 或等效）；仅编译 Qt5 版本时 C++11 编译器（如 GCC 7）
即可。

Qt5 版本需要支持 ``constexpr`` 与 ``std::make_unique`` 的 C++11 编译器（GCC 4.9+、
Clang 3.4+、MSVC 2015+），因此 MSVC 2013 不可用；XP 构建应使用 Qt 5.6 自带的 MinGW 4.9.2。
``qt/tests/`` 下的测试套件依赖 Catch2 v3 与 C++17，不属于 XP 构建的一部分。

最小示例
--------

.. code-block:: c++

    #include <qtnetworkng.h>
    #include <QCoreApplication>

    int main(int argc, char **argv)
    {
        QCoreApplication app(argc, argv);
        qtng::HttpSession session;
        qtng::HttpResponse r = session.get(QStringLiteral("http://example.com/"));
        return qtng::startQtLoop();
    }

完整 CMake 示例见 ``qt/examples/fetch_web_content/``。请手动配置并构建::

    cmake -S /path/to/qtng/qt/examples/fetch_web_content -B build-fetch
    cmake --build build-fetch

Include 隔离验证：``qt/examples/include_isolation/`` 尝试 ``#include <qtng/socket.h>`` 应编译失败（核心头未传播）。

Qt 事件循环
-----------

在 GUI 线程（拥有 ``QCoreApplication`` 的线程）上，协程默认使用 **Qt 后端**事件循环：I/O 就绪用
``QSocketNotifier`` 监视，定时器用 ``QObject::startTimer()``，因此 ``QCoreApplication::exec()`` 驱动
所有已派生的协程。该设计复刻自 qtnetworkng 1.0，不再在 Qt 事件循环之外单独跑 libev/Win 循环。

Qt 后端事件循环由 binding 注册的工厂在首次使用协程时懒创建，无需先调用
``startQtLoop()`` 协程即可运行。调用 ``qtng::startQtLoop()`` 在它之上运行
``QCoreApplication::exec()``::

    int main(int argc, char **argv)
    {
        QCoreApplication app(argc, argv);
        // 用 CoroutineGroup（或 shared_ptr）托管 spawn，勿丢弃裸指针。
        CoroutineGroup jobs;
        jobs.spawn([]() { /* 协程工作，由 Qt 事件循环驱动 */ });
        return qtng::startQtLoop();
    }

若当前 core 循环**不是** Qt 后端——例如协程先在非 GUI 线程被使用（该线程保持默认的
libev/Win 循环），或调用了 ``useEventloop(EventLoopType::Ev)`` 在 GUI 线程强制 libev——
``startQtLoop()`` 返回 ``-1``。

选择事件循环后端
----------------

每个线程创建何种事件循环由 qtng 决定，可用两个公开 API 控制：

* ``qtng::useEventloop(qtng::EventLoopType)`` —— 显式选择后端。在 ``main()`` 的最前面、
  任何协程/网络 API 之前调用一次。内置类型为 ``EventLoopType::Ev``（1）与
  ``EventLoopType::Qt``（2）；第三方后端（io_uring、gtk、kqueue 等）经
  ``registerEventLoop()`` 以 ≥100 的值注册。
* ``qtng::useQtEventloop()`` —— 等价于 ``useEventloop(EventLoopType::Qt)`` 的简写。

不显式调用时使用默认后端：GUI 线程为 Qt 后端，其余线程为 libev/Win。
``useEventloop(EventLoopType::Ev)`` 即使在 GUI 线程也强制使用 libev（即旧版
qtnetworkng 1.0 的 ``preferLibev()``）。

``waitThread(QThread *)`` 与 ``waitProcess(QProcess *)`` 在协程中等待 Qt 对象结束，而不会阻塞事件循环：

* 若当前事件循环是 Qt 后端，则监视 ``QThread::finished`` / ``QProcess::finished`` 信号，调用方协程在事件上 yield。
* 否则（libev/Win 后端，或尚未启动 Qt 事件循环），改在工作线程上执行 ``QThread::wait()`` 或 ``waitpid`` / ``WaitForSingleObject``。没有 Qt 事件循环时 ``QProcess`` 状态不会更新，因此不能只连接信号。

Include 隔离
------------

链接 ``qtnetworkng`` 的应用**不得** ``#include <qtng/socket.h>`` 等核心头文件；Qt 用户仅应使用
``qt/include/`` 下的公开头（如 ``qtnetworkng.h``、``qtng.h``）。

API 覆盖
--------

兼容层以 Qt 类型暴露 qtng 2.0 全部公开 API，并向后兼容 1.0（``qtnetworkng.h``、``pool.h`` 等）。
头文件划分与 core 一致：``udp.h`` 是 ``DatagramLink`` / ``DatagramPath``；``kcp.h`` 是
``KcpStream`` / ``KcpSocket``（及 ``createKcpConnection``）；``utp.h`` 是 ``UtpStream`` /
``UtpSocket``（及 ``createUtpConnection``）。
2.0 新增模块包括 ``bencode``、``kademlia``、``noise``、``multi_stream``、``udp``。

``qt/include/io_utils.h`` 提供 Qt 风格的 ``qtng::PosixPath``（仅 POSIX）与 ``qtng::Path``
（跨平台，额外提供 ``posixPath()`` / ``nativePath()`` / ``separator()`` / ``rootName()``），
均以 ``QString`` 接口封装 core 的路径实现；``displayPath()`` 也位于同一头文件。Qt 应用应直接
使用这两个类型，不要自行实现路径拆分或规范化。

``Socket`` 同样提供 core 的批量数据报 API，但用 Qt 的 ``Datagram`` 值类型（负载为 ``QByteArray``，
由其自身管理内存）：``recvfrom(QList<Datagram> *)`` 接收调用方先调整好尺寸并填好的列表（每个条目的
``QByteArray`` 就是可写缓冲），阻塞等待首个数据报后把已排队的取走；``sendto(const QList<Datagram> &)``
则要等所有数据报都交给内核才返回。两者都返回处理的字节数，与单包重载一致。``DatagramLink`` 也增加了
对应的批量方法。

binding 的 ``HttpResponse`` 补齐了与 core 相同的服务端辅助接口：``bodyFile()``、
``setBody(QSharedPointer<FileLike>)``（``size()`` 为负的流以 chunked 发送，对 ``HTTP/1.0``
对端则改为连接关闭定界），以及
``json()`` / ``plain()`` / ``redirect()`` / ``status()`` / ``file()`` 工厂；解析响应体的实例方法
``json()`` 仍与同名工厂并存。``HttpRequest`` 增加了 ``readBodyAsString()``，把流式请求体一次读入内存，
读失败时通过 ``ok`` 参数报告。``BaseHttpRequestHandler`` 也新增了 ``writeServerResponse()``，
它负责把响应值（状态行、响应头、cookie、分帧、响应体）写到连接上，实现与 core 共用同一份，
所以 Qt 侧处理器不可能与 core 侧分帧不一致。
