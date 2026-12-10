# Qt binding for qtng 2.0 — include from parent projects:
#   include(/path/to/qtng/qt/CMakeLists.txt)
#   target_link_libraries(myapp PRIVATE qtnetworkng)

cmake_minimum_required(VERSION 3.14)

set(QTNG_QT_DIR "${CMAKE_CURRENT_LIST_DIR}")
set(QTNG_ROOT "${QTNG_QT_DIR}/..")

# Core is only linked privately by qtnetworkng; bridge TUs name core types through
# QTNG_NAMESPACE, so both sides must agree on the same mangled symbols. Pin the CACHE before
# add_subdirectory so the core we add is built as qtng_core; the binding's own TUs receive the
# macro from that target's INTERFACE definitions.
if(NOT TARGET qtng)
    set(QTNG_NAMESPACE "qtng_core" CACHE STRING "C++ namespace for libqtng" FORCE)
    add_subdirectory("${QTNG_ROOT}" "${CMAKE_BINARY_DIR}/qtng-core" EXCLUDE_FROM_ALL)
else()
    # Core was added by someone else: it is already compiled, so it cannot be renamed here and
    # the parent's QTNG_NAMESPACE must stay untouched. Only verify it is the namespace this
    # binding is built for; the macro reaches our TUs through the target's INTERFACE
    # definitions because qtng is linked privately.
    get_target_property(_qtng_ns_defs qtng INTERFACE_COMPILE_DEFINITIONS)
    set(_qtng_existing_namespace "")
    foreach(_qtng_ns_def IN LISTS _qtng_ns_defs)
        if(_qtng_ns_def MATCHES "^QTNG_NAMESPACE=(.+)$")
            set(_qtng_existing_namespace "${CMAKE_MATCH_1}")
        endif()
    endforeach()
    unset(_qtng_ns_defs)
    unset(_qtng_ns_def)
    if(NOT _qtng_existing_namespace STREQUAL "qtng_core")
        message(FATAL_ERROR
            "Target 'qtng' already exists with QTNG_NAMESPACE='${_qtng_existing_namespace}' "
            "(an empty value means it propagates no such definition), but this Qt binding is "
            "built as 'qtng_core' and an existing core target cannot be renamed. Configure the "
            "project that adds that core with -DQTNG_NAMESPACE=qtng_core, or drop it and let "
            "qt/CMakeLists.txt add core itself (see docs/qt_integration.rst).")
    endif()
    unset(_qtng_existing_namespace)
endif()

# QTNG_QT_VERSION: auto (prefer Qt5, else Qt6), 5, or 6.
set(QTNG_QT_VERSION "auto" CACHE STRING "Qt major version for qtnetworkng: auto, 5, or 6")
set_property(CACHE QTNG_QT_VERSION PROPERTY STRINGS auto 5 6)

if(QTNG_QT_VERSION STREQUAL "5")
    find_package(Qt5 REQUIRED COMPONENTS Core)
    set(QTNG_QT_VERSION_MAJOR 5)
elseif(QTNG_QT_VERSION STREQUAL "6")
    find_package(Qt6 REQUIRED COMPONENTS Core)
    set(QTNG_QT_VERSION_MAJOR 6)
elseif(QTNG_QT_VERSION STREQUAL "auto")
    find_package(Qt5 COMPONENTS Core QUIET)
    if(Qt5_FOUND)
        set(QTNG_QT_VERSION_MAJOR 5)
    else()
        find_package(Qt6 REQUIRED COMPONENTS Core)
        set(QTNG_QT_VERSION_MAJOR 6)
    endif()
else()
    message(FATAL_ERROR "QTNG_QT_VERSION must be auto, 5, or 6 (got \"${QTNG_QT_VERSION}\")")
endif()

if(QTNG_QT_VERSION_MAJOR EQUAL 5)
    set(QTNG_QT_LIB Qt5::Core)
    set(QTNG_QT_CXX_STANDARD 11)
else()
    set(QTNG_QT_LIB Qt6::Core)
    set(QTNG_QT_CXX_STANDARD 17)
endif()

message(STATUS "qtnetworkng: using Qt${QTNG_QT_VERSION_MAJOR} (QTNG_QT_VERSION=${QTNG_QT_VERSION})")

if(UNIX AND NOT CMAKE_SYSTEM_NAME STREQUAL "Android")
    set(QTNG_QT_EXTRA_LIBS pthread)
endif()

if(WIN32)
    set(QTNG_QT_EXTRA_LIBS ws2_32)
endif()

if(UNIX AND NOT WIN32)
    set(QTNG_QT_COMPILE_DEFS QTNETWOKRNG_USE_EV=1)
elseif(WIN32)
    set(QTNG_QT_COMPILE_DEFS QTNETWORKNG_USE_WIN=1)
endif()

# Qt 5.6 is the last Qt release that runs on Windows XP. Detect it from the Qt version and
# select the XP API level: the headers then hide Vista+ APIs and qtng's XP fallbacks
# (GetTickCount, CancelIo) are compiled in. Compilation only - an executable XP will load
# further needs the PE subsystem version in the toolchain (MinGW defaults to 5.2, XP is 5.1).
set(QTNG_QT_XP_COMPILE_DEFS)
if(WIN32 AND QTNG_QT_VERSION_MAJOR EQUAL 5 AND Qt5Core_VERSION VERSION_LESS 5.7)
    set(QTNG_QT_XP_COMPILE_DEFS WINVER=0x0501 _WIN32_WINNT=0x0501)
    target_compile_definitions(qtng PRIVATE ${QTNG_QT_XP_COMPILE_DEFS})
endif()

set(QTNG_QT_PUBLIC_HEADERS
    ${QTNG_QT_DIR}/include/config.h
    ${QTNG_QT_DIR}/include/qtnetworkng.h
    ${QTNG_QT_DIR}/include/qtng.h
    ${QTNG_QT_DIR}/include/coroutine.h
    ${QTNG_QT_DIR}/include/deferred.h
    ${QTNG_QT_DIR}/include/eventloop.h
    ${QTNG_QT_DIR}/include/locks.h
    ${QTNG_QT_DIR}/include/coroutine_utils.h
    ${QTNG_QT_DIR}/include/hostaddress.h
    ${QTNG_QT_DIR}/include/network_interface.h
    ${QTNG_QT_DIR}/include/socket.h
    ${QTNG_QT_DIR}/include/local_socket.h
    ${QTNG_QT_DIR}/include/socket_utils.h
    ${QTNG_QT_DIR}/include/io_utils.h
    ${QTNG_QT_DIR}/include/http_utils.h
    ${QTNG_QT_DIR}/include/http_cookie.h
    ${QTNG_QT_DIR}/include/http.h
    ${QTNG_QT_DIR}/include/http_proxy.h
    ${QTNG_QT_DIR}/include/socks5_proxy.h
    ${QTNG_QT_DIR}/include/httpd.h
    ${QTNG_QT_DIR}/include/socket_server.h
    ${QTNG_QT_DIR}/include/websocket.h
    ${QTNG_QT_DIR}/include/data_channel.h
    ${QTNG_QT_DIR}/include/msgpack.h
    ${QTNG_QT_DIR}/include/bencode.h
    ${QTNG_QT_DIR}/include/kademlia.h
    ${QTNG_QT_DIR}/include/multi_stream.h
    ${QTNG_QT_DIR}/include/udp.h
    ${QTNG_QT_DIR}/include/kcp.h
    ${QTNG_QT_DIR}/include/utp.h
    ${QTNG_QT_DIR}/include/lmdb.h
    ${QTNG_QT_DIR}/include/gzip.h
    ${QTNG_QT_DIR}/include/pool.h
    ${QTNG_QT_DIR}/include/qtcrypto.h
    ${QTNG_QT_DIR}/include/crypto.h
    ${QTNG_QT_DIR}/include/ssl.h
    ${QTNG_QT_DIR}/include/random.h
    ${QTNG_QT_DIR}/include/md.h
    ${QTNG_QT_DIR}/include/cipher.h
    ${QTNG_QT_DIR}/include/pkey.h
    ${QTNG_QT_DIR}/include/certificate.h
    ${QTNG_QT_DIR}/include/noise.h
)

set(QTNG_QT_SOURCES
    ${QTNG_QT_DIR}/src/bridge/coroutine_registry.cpp
    ${QTNG_QT_DIR}/src/bridge/ssl_enum_mirror.cpp
    ${QTNG_QT_DIR}/src/bridge/stream_bridge.cpp
    ${QTNG_QT_DIR}/src/bridge/io_bridge.cpp
    ${QTNG_QT_DIR}/src/coroutine.cpp
    ${QTNG_QT_DIR}/src/eventloop.cpp
    ${QTNG_QT_DIR}/src/eventloop_qt.cpp
    ${QTNG_QT_DIR}/src/locks.cpp
    ${QTNG_QT_DIR}/src/hostaddress.cpp
    ${QTNG_QT_DIR}/src/network_interface.cpp
    ${QTNG_QT_DIR}/src/socket.cpp
    ${QTNG_QT_DIR}/src/local_socket.cpp
    ${QTNG_QT_DIR}/src/socket_utils.cpp
    ${QTNG_QT_DIR}/src/io_utils.cpp
    ${QTNG_QT_DIR}/src/coroutine_utils.cpp
    ${QTNG_QT_DIR}/src/http_utils.cpp
    ${QTNG_QT_DIR}/src/http_cookie.cpp
    ${QTNG_QT_DIR}/src/http.cpp
    ${QTNG_QT_DIR}/src/http_proxy.cpp
    ${QTNG_QT_DIR}/src/socks5_proxy.cpp
    ${QTNG_QT_DIR}/src/httpd.cpp
    ${QTNG_QT_DIR}/src/socket_server.cpp
    ${QTNG_QT_DIR}/src/websocket.cpp
    ${QTNG_QT_DIR}/src/data_channel.cpp
    ${QTNG_QT_DIR}/src/msgpack.cpp
    ${QTNG_QT_DIR}/src/bencode.cpp
    ${QTNG_QT_DIR}/src/kademlia.cpp
    ${QTNG_QT_DIR}/src/multi_stream.cpp
    ${QTNG_QT_DIR}/src/udp.cpp
    ${QTNG_QT_DIR}/src/kcp.cpp
    ${QTNG_QT_DIR}/src/utp.cpp
    ${QTNG_QT_DIR}/src/lmdb.cpp
    ${QTNG_QT_DIR}/src/gzip.cpp
    ${QTNG_QT_DIR}/src/pool.cpp
    ${QTNG_QT_DIR}/src/ssl.cpp
    ${QTNG_QT_DIR}/src/random.cpp
    ${QTNG_QT_DIR}/src/md.cpp
    ${QTNG_QT_DIR}/src/cipher.cpp
    ${QTNG_QT_DIR}/src/pkey.cpp
    ${QTNG_QT_DIR}/src/certificate.cpp
    ${QTNG_QT_DIR}/src/noise.cpp
)

set(QTNG_QT_MOC_HEADERS
    ${QTNG_QT_DIR}/include/io_utils.h
    ${QTNG_QT_DIR}/src/bridge/eventloop_qt_core_p.h
)

get_target_property(_qtng_core_defs qtng INTERFACE_COMPILE_DEFINITIONS)
if(_qtng_core_defs MATCHES "QTNG_HAVE_ZSTD")
    list(APPEND QTNG_QT_PUBLIC_HEADERS ${QTNG_QT_DIR}/include/zstd.h)
    list(APPEND QTNG_QT_SOURCES ${QTNG_QT_DIR}/src/zstd.cpp)
    set(QTNG_QT_HAVE_ZSTD ON)
endif()
unset(_qtng_core_defs)
if(QTNG_QT_VERSION_MAJOR EQUAL 5)
    qt5_wrap_cpp(QTNG_QT_MOC_SOURCES ${QTNG_QT_MOC_HEADERS})
else()
    qt6_wrap_cpp(QTNG_QT_MOC_SOURCES ${QTNG_QT_MOC_HEADERS})
endif()

add_library(qtnetworkng STATIC
    ${QTNG_QT_PUBLIC_HEADERS}
    ${QTNG_QT_SOURCES}
    ${QTNG_QT_MOC_SOURCES}
    ${QTNG_QT_DIR}/src/bridge/eventloop_qt_core_p.h
)
set_target_properties(qtnetworkng PROPERTIES AUTOMOC OFF)

target_include_directories(qtnetworkng
    PUBLIC
        "${QTNG_QT_DIR}/include"
    PRIVATE
        "${QTNG_QT_DIR}/src"
        "${QTNG_ROOT}/include"
)

target_compile_definitions(qtnetworkng
    PUBLIC
        QTNG_HAVE_ZLIB
        ${QTNG_QT_COMPILE_DEFS}
    PRIVATE
        ${QTNG_QT_XP_COMPILE_DEFS}
)
if(QTNG_QT_HAVE_ZSTD)
    target_compile_definitions(qtnetworkng PUBLIC QTNG_HAVE_ZSTD)
endif()

target_link_libraries(qtnetworkng
    PUBLIC ${QTNG_QT_LIB}
    PRIVATE qtng ${QTNG_QT_EXTRA_LIBS}
)

# Bundled static LibreSSL exports OpenSSL symbols; hide them from the dynamic
# symbol table so dlopen'd plugins (e.g. libssh) use system libcrypto instead.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND TARGET crypto)
    get_target_property(_qtng_crypto_type crypto TYPE)
    if(_qtng_crypto_type STREQUAL "STATIC_LIBRARY")
        target_link_options(qtnetworkng INTERFACE
            "LINKER:--exclude-libs,libcrypto.a"
            "LINKER:--exclude-libs,libssl.a")
    endif()
    unset(_qtng_crypto_type)
endif()

target_compile_features(qtnetworkng PUBLIC cxx_std_${QTNG_QT_CXX_STANDARD})

# Only propagate the Qt major version back through PARENT_SCOPE when qt/ is pulled in via
# add_subdirectory (CMAKE_CURRENT_SOURCE_DIR == CMAKE_CURRENT_LIST_DIR). When included, those
# variables already live in the caller's scope, and PARENT_SCOPE would warn about missing scope
# (e.g. when qt/examples is built as a top-level project).
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_CURRENT_LIST_DIR)
    set(HAS_QTNETWORKNG ON PARENT_SCOPE)
    set(QTNG_QT_VERSION_MAJOR ${QTNG_QT_VERSION_MAJOR} PARENT_SCOPE)
endif()
