Qt5/Qt6 optional binding
========================

The **qtng core** library (``libqtng``) has no Qt dependency. For Qt applications that want the
legacy **qtnetworkng** API (``QString``, ``QByteArray``, ``startQtLoop()``, ``qAwait()``, etc.),
use the optional binding under ``qt/``.

Build integration
-----------------

Include ``qt/CMakeLists.txt`` from your project and link ``qtnetworkng``::

    include(/path/to/qtng/qt/CMakeLists.txt)
    target_link_libraries(myapp PRIVATE qtnetworkng)

The binding target:

* **PUBLIC**: ``qt/include`` and Qt5/6::Core
* **PRIVATE**: ``qtng`` core (headers are **not** propagated to consumers)

Core vs Qt API namespaces
~~~~~~~~~~~~~~~~~~~~~~~~~

The Qt API lives in ``QTNETWORKNG_NAMESPACE`` (default ``qtng``, see ``qt/include/config.h``).
The core library uses a separate macro ``QTNG_NAMESPACE`` (default ``qtng``, see
``include/qtng/config.h``). The binding sources name core types only through
``QTNG_NAMESPACE`` and never hard-code a namespace name. When ``qt/CMakeLists.txt`` adds core
itself, it pins the CMake cache ``QTNG_NAMESPACE`` to ``qtng_core`` before
``add_subdirectory`` so mangled core symbols do not collide with the Qt API. Do **not** remap
core with ``#define qtng ...`` or ``target_compile_definitions(... qtng=...)``.

If a ``qtng`` target already exists in the project (another checkout, or the parent added core
first), the binding reuses it, leaves the parent's ``QTNG_NAMESPACE`` untouched, and requires
that target to be built as ``qtng_core``: a compiled target cannot be renamed, so any other
value (including the default ``qtng``) stops configuration with an explicit error.

Standalone core builds keep the default ``qtng`` namespace unless you pass
``-DQTNG_NAMESPACE=<name>`` at configure time.

The binding supports Qt **5.6 or newer** on the Qt5 line, as well as Qt 6.

When pulled in via ``add_subdirectory``, the binding exports the chosen Qt major
version as ``QTNG_QT_VERSION_MAJOR`` (``5`` or ``6``) into the parent scope, so parent
projects can select their own Qt components without re-detecting::

    find_package(Qt${QTNG_QT_VERSION_MAJOR}Core CONFIG REQUIRED)

When both Qt5 and Qt6 are installed, CMake cache option ``QTNG_QT_VERSION`` selects which one
to use:

* ``auto`` (default) — prefer Qt5 if found, otherwise Qt6
* ``5`` — require Qt5
* ``6`` — require Qt6

Example (force Qt6)::

    cmake -S /path/to/qtng/qt/examples/fetch_web_content -B build-fetch -DQTNG_QT_VERSION=6

Windows XP (Qt 5.6)
~~~~~~~~~~~~~~~~~~~

Qt 5.6 is the last Qt release that supports Windows XP. When the binding is built against Qt 5.6
on Windows, the detected Qt version selects the XP API level for you: with ``Qt5Core_VERSION``
older than 5.7 it pins ``WINVER=0x0501`` and ``_WIN32_WINNT=0x0501`` on the core and binding
targets, so the system headers hide Vista-and-later APIs and qtng's XP fallbacks
(``GetTickCount()``, ``CancelIo()``) are compiled in. No option to set. The definitions are
per-target rather than global, so they do not clash with the bundled LibreSSL, which pins
``_WIN32_WINNT=0x0600`` in its own translation units.

That covers compilation only. For the produced executable to actually load on Windows XP its PE
subsystem version must also be set to 5.1 (MinGW stamps new binaries with 5.2, which is XP x64 /
Server 2003), and it is worth linking the pthread runtime statically. Both belong in the
toolchain file, not here, since the correct subsystem version differs for XP x64 and for
non-XP targets; see ``examples/joker/cmake/toolchain-mingw-win32.cmake`` for a worked example.

Build XP binaries with the MinGW toolchain that ships with Qt 5.6 (GCC 4.9.2). The MSVC 2013
package is not usable: qtng uses ``constexpr`` and ``std::make_unique``, which MSVC 2013 does
not provide. A core-only (no Qt) XP build is out of scope here; for that, set ``_WIN32_WINNT``
in the toolchain as the core ``CMakeLists.txt`` no longer exposes an option for it.

Toolchain requirements
~~~~~~~~~~~~~~~~~~~~~~

The binding compiles Qt5 targets with C++11 and Qt6 targets with C++17 (the ``qtnetworkng``
target requests that level through ``target_compile_features``, so it propagates to consumers
without changing the parent project's ``CMAKE_CXX_STANDARD``). Qt6 headers use
``<filesystem>``, so building the Qt6 variant needs a C++17 compiler (GCC 8+, Clang 7+ or
equivalent); a C++11 compiler such as GCC 7 is only sufficient for the Qt5 variant.

The Qt5 variant needs a C++11 compiler with ``constexpr`` and ``std::make_unique``
(GCC 4.9+, Clang 3.4+, MSVC 2015+). This rules out MSVC 2013, so an XP build must use the
MinGW 4.9.2 toolchain bundled with Qt 5.6. The test suites under ``qt/tests/`` require
Catch2 v3 and C++17 and are not part of an XP build.

Minimal example
---------------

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

See ``qt/examples/fetch_web_content/`` for a complete CMake project. Build it manually::

    cmake -S /path/to/qtng/qt/examples/fetch_web_content -B build-fetch
    cmake --build build-fetch

The ``qt/examples/include_isolation/`` target must **fail** to compile when including ``<qtng/socket.h>`` (core headers are not propagated).

Qt event loop
-------------

On the GUI thread (the thread owning ``QCoreApplication``), coroutines use a **Qt-backed** event loop
by default: I/O readiness is watched with ``QSocketNotifier`` and timers with ``QObject::startTimer()``,
so ``QCoreApplication::exec()`` drives all spawned coroutines. This mirrors the qtnetworkng 1.0 design
instead of running a separate libev/Win loop.

The Qt-backed loop is created lazily on first coroutine use via a factory registered by the
binding; no ``startQtLoop()`` call is needed for coroutines to run. Calling
``qtng::startQtLoop()`` then runs ``QCoreApplication::exec()`` on top of it::

    int main(int argc, char **argv)
    {
        QCoreApplication app(argc, argv);
        // Own spawn via CoroutineGroup (or shared_ptr); do not discard the raw pointer.
        CoroutineGroup jobs;
        jobs.spawn([]() { /* coroutine work, driven by the Qt event loop */ });
        return qtng::startQtLoop();
    }

``startQtLoop()`` returns ``-1`` if the current core loop is **not** the Qt backend — e.g. when
coroutines were first used on a non-GUI thread (that thread keeps its default libev/Win loop),
or when ``useEventloop(EventLoopType::Ev)`` forced libev on the GUI thread.

Selecting the event loop backend
--------------------------------

qtng decides which event loop to create on each thread; two public APIs control this:

* ``qtng::useEventloop(qtng::EventLoopType)`` — select the backend explicitly. Call it once at the
  very beginning of ``main()``, before any coroutine/network API. Built-in types are
  ``EventLoopType::Ev`` (1) and ``EventLoopType::Qt`` (2); third-party backends (io_uring, gtk,
  kqueue, ...) register under values >= 100 via the core ``registerEventLoop()``.
* ``qtng::useQtEventloop()`` — shortcut for ``useEventloop(EventLoopType::Qt)``.

Without an explicit call the default backend is used: the Qt backend on the GUI thread,
libev/Win elsewhere. ``useEventloop(EventLoopType::Ev)`` forces libev even on the GUI thread
(the former qtnetworkng 1.0 ``preferLibev()``).

``waitThread(QThread *)`` and ``waitProcess(QProcess *)`` wait for a Qt object from a coroutine without blocking the event loop:

* If the current loop is the Qt backend, they watch ``QThread::finished`` / ``QProcess::finished`` and yield the caller on an event.
* Otherwise (libev/Win backend, or the Qt event loop is not running) they join on a worker thread via ``QThread::wait()`` or ``waitpid`` / ``WaitForSingleObject``. ``QProcess`` does not update its state without a Qt event loop, so connecting to the signal alone is not enough.

Include isolation
-----------------

Applications linked against ``qtnetworkng`` must **not** include core headers such as
``#include <qtng/socket.h>``. Only headers under ``qt/include/`` (e.g. ``qtnetworkng.h``,
``qtng.h``) are supported for Qt users.

API coverage
------------

The binding exposes the full qtng 2.0 public surface with Qt types, plus 1.0 compatibility
(``qtnetworkng.h``, ``pool.h``, etc.). Header layout matches core: ``udp.h`` is
``DatagramLink`` / ``DatagramPath``; ``kcp.h`` is ``KcpStream`` / ``KcpSocket`` (and
``createKcpConnection``); ``utp.h`` is ``UtpStream`` / ``UtpSocket`` (and
``createUtpConnection``). New 2.0 modules include
``bencode``, ``kademlia``, ``noise``, ``multi_stream``, and ``udp``.

``qt/include/io_utils.h`` provides the Qt-style ``qtng::PosixPath`` (POSIX only) and
``qtng::Path`` (cross-platform, adding ``posixPath()`` / ``nativePath()`` / ``separator()`` /
``rootName()``), both wrapping the core path implementation with ``QString`` signatures;
``displayPath()`` lives in the same header. Qt applications should use these types instead of
rolling their own path splitting or normalization.

``Socket`` mirrors the core batch datagram API with a Qt ``Datagram`` value type whose payload is a
``QByteArray`` (which owns its memory): ``recvfrom(QList<Datagram> *)`` takes a list already sized and
filled by the caller (each entry's ``QByteArray`` is the writable buffer), blocks for the first datagram
and then drains what is queued, while ``sendto(const QList<Datagram> &)`` returns only after every
datagram has been handed to the kernel. Both return the number of bytes handled, matching the
single-datagram overloads. ``DatagramLink`` gains the same batch pair.

``HttpResponse`` in the binding gains the same server-side helpers as core: ``bodyFile()``,
``setBody(QSharedPointer<FileLike>)`` (a stream whose ``size()`` is negative is sent chunked, or
closed-delimited for an HTTP/1.0 peer), and
the ``json()`` / ``plain()`` / ``redirect()`` / ``status()`` / ``file()`` factories; the instance
``json()`` that parses the body still exists next to the factory of the same name. ``HttpRequest``
gains ``readBodyAsString()``, which buffers a streamed request body and reports read failures
through its ``ok`` argument. ``BaseHttpRequestHandler``
also gains ``writeServerResponse()``, which serializes a response value — status line, headers, cookies,
framing, body — from one implementation shared with the core, so a Qt handler cannot frame a response
differently from a core one.
