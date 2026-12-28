cmake_minimum_required(VERSION 3.14...3.28 FATAL_ERROR)

project(qtng LANGUAGES C CXX ASM VERSION 2.0.0)

set(CMAKE_AUTOMOC OFF)
set(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTORCC OFF)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(GNUInstallDirs)
include(CheckFunctionExists)
include(CheckSymbolExists)

# Optional protocol modules: off by default; enable with -DQTNG_WITH_*=ON.
option(QTNG_WITH_HTTP2 "Build HTTP/2 client support (still incomplete)" OFF)
option(QTNG_WITH_QUIC "Build QUICv1 transport MVP (still incomplete)" OFF)
option(QTNG_WITH_HTTP3 "Build HTTP/3 support (stub / still incomplete)" OFF)
option(QTNG_WITH_BT "Build BitTorrent download stack (TorrentSession)" OFF)
option(QTNG_WITH_SSH "Build SSH protocol (SshServer/SshClient)" OFF)
# qtng::types (String/ByteArray/containers/Json) is optional and self-contained:
# disabling it drops those sources, install headers and umbrella includes, and
# defines QTNG_NO_TYPES for consumers; the rest of qtng does not use them.
option(QTNG_WITH_TYPES "Build qtng::types value types (String/ByteArray/containers/Json)" ON)
# Force-disable TLS even when LibreSSL/OpenSSL is present (also used for CI/no-crypto builds).
option(QTNG_DISABLE_CRYPTO "Force-disable the crypto/TLS module" OFF)

# C++ namespace for libqtng. Qt binding / remapped consumers set this to qtng_core.
set(QTNG_NAMESPACE "qtng" CACHE STRING "C++ namespace for libqtng")

# TLS/crypto backend: usable bundled LibreSSL, else system OpenSSL.
# If neither is available (or QTNG_DISABLE_CRYPTO=ON), disable the crypto module
# (warning, not a hard error). QUIC/HTTP3 are then forced off.
set(QTNG_HAVE_CRYPTO FALSE)
set(QTNG_SSL_INCLUDE "")
set(QTNG_SSL_LIBRARIES "")

if(QTNG_DISABLE_CRYPTO)
    message(STATUS "QTNG_DISABLE_CRYPTO=ON: skipping LibreSSL/OpenSSL (QTNG_NO_CRYPTO)")
else()
    set(_qtng_libressl_dir "")
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/libressl/CMakeLists.txt")
        set(_qtng_libressl_dir "${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/libressl")
    elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/libressl/CMakeLists.txt")
        set(_qtng_libressl_dir "${CMAKE_CURRENT_SOURCE_DIR}/libressl")
    endif()

    set(_qtng_libressl_ok FALSE)
    if(_qtng_libressl_dir)
        # Portable LibreSSL needs openbsd sources (ssl/*.c). A bare submodule checkout
        # with only CMakeLists/Makefile.am is not usable.
        if(EXISTS "${_qtng_libressl_dir}/ssl/ssl_lib.c"
           AND EXISTS "${_qtng_libressl_dir}/include/openssl/ssl.h")
            set(_qtng_libressl_ok TRUE)
        else()
            message(WARNING
                "Bundled LibreSSL at ${_qtng_libressl_dir} is incomplete "
                "(missing ssl sources or headers); ignoring it. "
                "Run 3rdparty/libressl/update.sh or install system OpenSSL.")
        endif()
    endif()

    if(_qtng_libressl_ok)
        message(STATUS "Found bundled LibreSSL, building it")
        set(LIBRESSL_APPS OFF CACHE BOOL "Build LibreSSL apps" FORCE)
        set(LIBRESSL_TESTS OFF CACHE BOOL "Build LibreSSL self-tests" FORCE)
        add_subdirectory("${_qtng_libressl_dir}")
        set(QTNG_SSL_INCLUDE "${_qtng_libressl_dir}/include")
        set(QTNG_SSL_LIBRARIES crypto ssl)
        set(QTNG_HAVE_CRYPTO TRUE)
    else()
        # 1.1.1+ for X25519 raw keys / ChaCha20-Poly1305 used by Noise
        find_package(OpenSSL 1.1.1 QUIET)
        if(OpenSSL_FOUND)
            message(STATUS "Using system OpenSSL ${OPENSSL_VERSION}")
            set(QTNG_SSL_INCLUDE ${OPENSSL_INCLUDE_DIR})
            set(QTNG_SSL_LIBRARIES OpenSSL::SSL OpenSSL::Crypto)
            set(QTNG_HAVE_CRYPTO TRUE)
        else()
            message(WARNING
                "Neither bundled LibreSSL nor system OpenSSL found; "
                "disabling qtng crypto module (QTNG_NO_CRYPTO). "
                "TLS/SSL, QUIC, and OpenSSL-backed crypto APIs will be unavailable.")
        endif()
    endif()
endif()

# SSL_get_negotiated_group() is OpenSSL 3.0+; LibreSSL has no public equivalent.
if(QTNG_HAVE_CRYPTO)
    set(CMAKE_REQUIRED_INCLUDES ${QTNG_SSL_INCLUDE})
    set(CMAKE_REQUIRED_LIBRARIES ${QTNG_SSL_LIBRARIES})
    check_symbol_exists(SSL_get_negotiated_group "openssl/ssl.h" QTNG_HAVE_SSL_GET_NEGOTIATED_GROUP)
    unset(CMAKE_REQUIRED_INCLUDES)
    unset(CMAKE_REQUIRED_LIBRARIES)
endif()

# QUIC needs AEAD/TLS from the crypto module; HTTP/3 needs QUIC.
if(QTNG_WITH_QUIC AND NOT QTNG_HAVE_CRYPTO)
    message(STATUS "QUIC requires crypto/TLS; disabling QTNG_WITH_QUIC for this build")
    set(QTNG_WITH_QUIC OFF)
endif()
if(QTNG_WITH_HTTP3 AND NOT QTNG_WITH_QUIC)
    message(STATUS "HTTP/3 requires QUIC; disabling QTNG_WITH_HTTP3 for this build")
    set(QTNG_WITH_HTTP3 OFF)
endif()
if(QTNG_WITH_SSH AND NOT QTNG_HAVE_CRYPTO)
    message(STATUS "SSH requires crypto/TLS; disabling QTNG_WITH_SSH for this build")
    set(QTNG_WITH_SSH OFF)
endif()

set(QTNG_HAVE_ZSTD FALSE)
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(_qtng_zstd QUIET libzstd)
endif()
find_path(ZSTD_INCLUDE_DIR zstd.h HINTS ${_qtng_zstd_INCLUDE_DIRS})
find_library(ZSTD_LIBRARY NAMES zstd HINTS ${_qtng_zstd_LIBRARY_DIRS})
if(NOT ZSTD_INCLUDE_DIR)
    foreach(_qtng_include_dir IN LISTS CMAKE_C_IMPLICIT_INCLUDE_DIRECTORIES
                                     CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES)
        if(NOT ZSTD_INCLUDE_DIR AND EXISTS "${_qtng_include_dir}/zstd.h")
            set(ZSTD_INCLUDE_DIR "${_qtng_include_dir}")
        endif()
    endforeach()
endif()
if(ZSTD_INCLUDE_DIR AND ZSTD_LIBRARY AND EXISTS "${ZSTD_INCLUDE_DIR}/zstd.h"
   AND EXISTS "${ZSTD_LIBRARY}")
    set(QTNG_HAVE_ZSTD TRUE)
endif()

message(STATUS "qtng features: CRYPTO=${QTNG_HAVE_CRYPTO} HTTP2=${QTNG_WITH_HTTP2} "
               "QUIC=${QTNG_WITH_QUIC} HTTP3=${QTNG_WITH_HTTP3} BT=${QTNG_WITH_BT} SSH=${QTNG_WITH_SSH} "
               "TYPES=${QTNG_WITH_TYPES} ZSTD=${QTNG_HAVE_ZSTD}")
if(NOT QTNG_HAVE_ZSTD)
    message(STATUS "zstd not found: building without Zstandard support (gzip only)")
endif()

# ---------------------------------------------------------------------------
# zlib (required: gzip support, see src/gzip.cpp).
#
# FindZLIB knows the usual locations and honours -DZLIB_INCLUDE_DIR/-DZLIB_LIBRARY,
# but not the layouts where a toolchain keeps its own zlib: openSUSE's mingw64
# (<sysroot>/mingw) and Qt's bundled mingw64 (<toolchain>/x86_64-w64-mingw32).
# Ask the compiler where it looks for headers instead of guessing paths: if zlib.h
# sits in one of its implicit include dirs, ZLIB_ROOT is that directory's parent.
# ---------------------------------------------------------------------------
find_package(ZLIB QUIET)

if(NOT ZLIB_FOUND)
    # No break(): it needs CMake 3.17, this project supports 3.14.
    foreach(_qtng_include_dir IN LISTS CMAKE_C_IMPLICIT_INCLUDE_DIRECTORIES
                                     CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES)
        if(NOT ZLIB_ROOT AND EXISTS "${_qtng_include_dir}/zlib.h")
            get_filename_component(ZLIB_ROOT "${_qtng_include_dir}" DIRECTORY)
        endif()
    endforeach()
    if(ZLIB_ROOT)
        find_package(ZLIB QUIET)
    endif()
endif()

if(NOT ZLIB_FOUND)
    message(FATAL_ERROR
        "zlib not found. qtng needs zlib for gzip support (src/gzip.cpp).\n"
        "Install the zlib development package for the target platform, e.g.:\n"
        "  openSUSE cross mingw64 : zypper install mingw64-zlib-devel\n"
        "  Debian/Ubuntu mingw-w64: apt install libz-mingw-w64-dev\n"
        "  MSYS2                  : pacman -S mingw-w64-x86_64-zlib\n"
        "  Fedora mingw           : dnf install mingw64-zlib\n"
        "or pass -DZLIB_ROOT=<prefix> (or -DZLIB_INCLUDE_DIR=<dir> -DZLIB_LIBRARY=<libz>).")
endif()

set(UTILS_SRC
    src/utils/logging.cpp
    src/utils/string_utils.cpp
    src/utils/punycode.cpp
    src/utils/datetime.cpp
    src/utils/url.cpp
    src/utils/mime.cpp
    src/utils/slice_ring_buffer.cpp
)

set(QTNG_SRC
    ${UTILS_SRC}
    src/socket.cpp
    src/local_socket.cpp
    src/eventloop.cpp
    src/coroutine.cpp
    src/stack_pool.cpp
    src/locks.cpp
    src/coroutine_utils.cpp
    src/socket_utils.cpp
    src/io_utils.cpp
    src/http.cpp
    src/http1.cpp
    src/http_utils.cpp
    src/http_proxy.cpp
    src/http_cookie.cpp
    src/socks5_proxy.cpp
    src/msgpack.cpp
    src/data_channel.cpp
    src/multi_stream.cpp
    src/hostaddress.cpp
    src/gzip.cpp
    src/socket_server.cpp
    src/httpd.cpp
    src/httpd2.cpp
    src/junction.cpp
    src/socks5_server.cpp
    src/websocket.cpp
    src/mqtt.cpp
    src/bencode.cpp
    src/kademlia.cpp
    src/udp.cpp
    src/kcp.cpp
    src/kcp/ikcp.c
    src/kcp/ikcp.h
    src/utp.cpp
    src/stp.cpp
    src/stun.cpp
    src/turn.cpp
    src/mdns.cpp
    src/network_interface/network_interface.cpp
    # Non-OpenSSL fallback exists; needed by http/kcp/websocket even without crypto.
    src/random.cpp
)

if(QTNG_HAVE_ZSTD)
    list(APPEND QTNG_SRC src/zstd.cpp)
endif()

if(QTNG_WITH_HTTP2)
    list(APPEND QTNG_SRC
        src/http2.cpp
        src/hpack.cpp
    )
endif()

# MessageDigest is required by HTTP/WebSocket/BT/Kademlia even without TLS.
if(QTNG_HAVE_CRYPTO)
    list(APPEND QTNG_SRC src/md.cpp)
else()
    list(APPEND QTNG_SRC src/md_fallback.cpp)
endif()

set(QTNG_PUBLIC_INCLUDE
    include/qtng.h
    include/qtng/coroutine.h
    include/qtng/socket.h
    include/qtng/local_socket.h
    include/qtng/eventloop.h
    include/qtng/locks.h
    include/qtng/coroutine_utils.h
    include/qtng/http.h
    include/qtng/httpd.h
    include/qtng/socket_utils.h
    include/qtng/io_utils.h
    include/qtng/socket_server.h
    include/qtng/http_utils.h
    include/qtng/http_proxy.h
    include/qtng/http_cookie.h
    include/qtng/socks5_proxy.h
    include/qtng/deferred.h
    include/qtng/qtng.h
    include/qtng/msgpack.h
    include/qtng/bencode.h
    include/qtng/kademlia.h
    include/qtng/data_channel.h
    include/qtng/multi_stream.h
    include/qtng/udp.h
    include/qtng/kcp.h
    include/qtng/utp.h
    include/qtng/stp.h
    include/qtng/hostaddress.h
    include/qtng/network_interface.h
    include/qtng/stun.h
    include/qtng/turn.h
    include/qtng/mdns.h
    include/qtng/gzip.h
    include/qtng/websocket.h
    include/qtng/mqtt.h
)

if(QTNG_HAVE_ZSTD)
    list(APPEND QTNG_PUBLIC_INCLUDE include/qtng/zstd.h)
endif()

set(QTNG_PRIVATE_INCLUDE
    include/qtng/private/eventloop_p.h
    include/qtng/private/coroutine_p.h
    include/qtng/private/coroutine_utils_p.h
    include/qtng/private/socket_p.h
    include/qtng/private/local_socket_p.h
    include/qtng/private/udp_p.h
    include/qtng/private/stp_p.h
    include/qtng/private/kademlia_p.h
    include/qtng/private/stun_p.h
    include/qtng/private/turn_p.h
    include/qtng/private/mdns_p.h
    include/qtng/private/http_p.h
    include/qtng/private/hostaddress_p.h
    include/qtng/private/network_interface_p.h
)

set(QTNG_CRYPTO_SRC
    src/ssl.cpp
    src/pkey.cpp
    src/cipher.cpp
    src/certificate.cpp
    src/qasn1element.cpp
    src/noise.cpp
    src/aead.cpp
)

set(QTNG_QUIC_SRC
    src/quic_varint.cpp
    src/quic_packet.cpp
    src/quic_frame.cpp
    src/quic_crypto.cpp
    src/quic_tls.cpp
    src/quic_recovery.cpp
    src/quic_cc.cpp
    src/quic.cpp
)

set(QTNG_CRYPTO_INCLUDE
    include/qtcrypto.h
    include/qtng/qtcrypto.h
    include/qtng/crypto.h
    include/qtng/ssl.h
    include/qtng/cipher.h
    include/qtng/pkey.h
    include/qtng/certificate.h
    include/qtng/noise.h
    include/qtng/aead.h
)

set(QTNG_QUIC_INCLUDE
    include/qtng/quic.h
)

set(QTNG_SSH_SRC
    src/ssh.cpp
)

set(QTNG_SSH_INCLUDE
    include/qtng/ssh.h
)

set(QTNG_SSH_PRIVATE_INCLUDE
    include/qtng/private/ssh_p.h
)

set(QTNG_CRYPTO_PRIVATE_INCLUDE
    include/qtng/private/crypto_p.h
    include/qtng/private/qasn1element.h
)

set(QTNG_QUIC_PRIVATE_INCLUDE
    include/qtng/private/quic_p.h
    include/qtng/private/quic_tls.h
)

# md.h is always available (OpenSSL or software fallback).
list(APPEND QTNG_PUBLIC_INCLUDE include/qtng/md.h)
# random.h (randomBytes + RandomGenerator) has a non-OpenSSL fallback and is
# needed by http/kcp/websocket even without crypto.
list(APPEND QTNG_PUBLIC_INCLUDE include/qtng/random.h)

set(QTNG_LMDB_SRC
    src/lmdb.cpp
    src/liblmdb/midl.c
    src/liblmdb/midl.h
    src/liblmdb/mdb.c
    src/liblmdb/lmdb.h
)

set(QTNG_LMDB_INCLUDE
    include/qtng/lmdb.h
)

set(QTNG_UTILS_INCLUDE
    include/qtng/utils/platform.h
    include/qtng/utils/logging.h
    include/qtng/utils/string_utils.h
    include/qtng/utils/punycode.h
    include/qtng/utils/datetime.h
    include/qtng/utils/url.h
    include/qtng/utils/mime.h
    include/qtng/utils/shared_mutex_compat.h
    include/qtng/utils/thread_local.h
    include/qtng/utils/slice_ring_buffer.h
)

# Value types (implicitly shared String / ByteArray / COW containers).
# Header-only except StringBuilder. Themselves they need only the C++11 standard
# library, but string.h and bytes.h declare MsgPackStream operators and so include
# qtng/msgpack.h (which brings in io_utils.h).
set(QTNG_TYPES_SRC
    src/types/string_builder.cpp
    src/types/text_codec.cpp
    src/types/json.cpp
)

set(QTNG_TYPES_INCLUDE
    include/qtng/types/cow.h
    include/qtng/types/string.h
    include/qtng/types/bytes.h
    include/qtng/types/string_builder.h
    include/qtng/types/text_codec.h
    include/qtng/types/containers.h
    include/qtng/types/json.h
    include/qtng/types/private/string_data.h
)

if(${CMAKE_SYSTEM_NAME} STREQUAL "Windows")
    set(OS_DEPENDENDED_SRC
        src/socket_win.cpp
        src/local_socket_win.cpp
        src/coroutine_win.cpp
        src/network_interface/network_interface_win.cpp
    )
elseif(${CMAKE_SYSTEM_NAME} STREQUAL "Android")
    if(${CMAKE_ANDROID_ARCH_ABI} STREQUAL "arm64-v8a")
        set(OS_DEPENDENDED_SRC
            src/context/asm/jump_arm64_aapcs_elf_gas.S
            src/context/asm/make_arm64_aapcs_elf_gas.S
        )
    elseif(${CMAKE_ANDROID_ARCH_ABI} STREQUAL "armeabi-v7a")
        set(OS_DEPENDENDED_SRC
            src/context/asm/jump_arm_aapcs_elf_gas.S
            src/context/asm/make_arm_aapcs_elf_gas.S
        )
    elseif(${CMAKE_ANDROID_ARCH_ABI} STREQUAL "mips")
        set(OS_DEPENDENDED_SRC
            src/context/asm/jump_mips32_o32_elf_gas.S
            src/context/asm/make_mips32_o32_elf_gas.S
        )
    elseif(${CMAKE_ANDROID_ARCH_ABI} STREQUAL "mips64")
        message(FATAL_ERROR "Android for mips64 is not supported.")
    elseif(${CMAKE_ANDROID_ARCH_ABI} STREQUAL "x86")
        set(OS_DEPENDENDED_SRC
            src/context/asm/jump_i386_sysv_elf_gas.S
            src/context/asm/make_i386_sysv_elf_gas.S
        )
    elseif(${CMAKE_ANDROID_ARCH_ABI} STREQUAL "x86_64")
        set(OS_DEPENDENDED_SRC
            src/context/asm/jump_x86_64_sysv_elf_gas.S
            src/context/asm/make_x86_64_sysv_elf_gas.S
        )
    else()
        message(FATAL_ERROR "Android for ${CMAKE_ANDROID_ARCH_ABI} is not supported.")
    endif()
    list(APPEND OS_DEPENDENDED_SRC
        src/socket_unix.cpp
        src/local_socket_unix.cpp
        src/coroutine_fcontext.cpp
        src/network_interface/network_interface_unix.cpp
    )
elseif(${CMAKE_SYSTEM_NAME} STREQUAL "Darwin")
    if(NOT CMAKE_OSX_ARCHITECTURES STREQUAL "")
        set(CMAKE_SYSTEM_PROCESSOR "${CMAKE_OSX_ARCHITECTURES}")
    endif()
    if(CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64" OR CMAKE_SYSTEM_PROCESSOR STREQUAL "amd64")
        set(OS_DEPENDENDED_SRC
            src/context/asm/jump_x86_64_sysv_macho_gas.S
            src/context/asm/make_x86_64_sysv_macho_gas.S
        )
    elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "i386" OR CMAKE_SYSTEM_PROCESSOR STREQUAL "i686")
        set(OS_DEPENDENDED_SRC
            src/context/asm/jump_i386_sysv_macho_gas.S
            src/context/asm/make_i386_sysv_macho_gas.S
        )
    elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64" OR CMAKE_SYSTEM_PROCESSOR STREQUAL "arm64")
        set(OS_DEPENDENDED_SRC
            src/context/asm/jump_arm64_aapcs_macho_gas.S
            src/context/asm/make_arm64_aapcs_macho_gas.S
        )
    elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "armv7" OR CMAKE_SYSTEM_PROCESSOR STREQUAL "arm")
        set(OS_DEPENDENDED_SRC
            src/context/asm/jump_arm_aapcs_macho_gas.S
            src/context/asm/make_arm_aapcs_macho_gas.S
        )
    else()
        message(FATAL_ERROR "${CMAKE_SYSTEM_NAME} is not supported.")
    endif()
    list(APPEND OS_DEPENDENDED_SRC
        src/socket_unix.cpp
        src/local_socket_unix.cpp
        src/coroutine_fcontext.cpp
        src/network_interface/network_interface_unix.cpp
    )
elseif(UNIX)
    if(CMAKE_SYSTEM_NAME MATCHES "CYGWIN")
        # Cygwin targets PE/COFF with the Windows x64 ABI; the SysV ELF fcontext
        # assembly cannot be assembled there. Fall back to POSIX ucontext.
        set(OS_DEPENDENDED_SRC src/coroutine_unix.cpp)
    elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64" OR CMAKE_SYSTEM_PROCESSOR STREQUAL "amd64")
        set(OS_DEPENDENDED_SRC
            src/context/asm/jump_x86_64_sysv_elf_gas.S
            src/context/asm/make_x86_64_sysv_elf_gas.S
            src/coroutine_fcontext.cpp
        )
    elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "i386" OR CMAKE_SYSTEM_PROCESSOR STREQUAL "i686")
        set(OS_DEPENDENDED_SRC
            src/context/asm/jump_i386_sysv_elf_gas.S
            src/context/asm/make_i386_sysv_elf_gas.S
            src/coroutine_fcontext.cpp
        )
    elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64" OR CMAKE_SYSTEM_PROCESSOR STREQUAL "arm64")
        set(OS_DEPENDENDED_SRC
            src/context/asm/jump_arm64_aapcs_elf_gas.S
            src/context/asm/make_arm64_aapcs_elf_gas.S
            src/coroutine_fcontext.cpp
        )
    elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "armv7" OR CMAKE_SYSTEM_PROCESSOR STREQUAL "arm")
        set(OS_DEPENDENDED_SRC
            src/context/asm/jump_arm_aapcs_elf_gas.S
            src/context/asm/make_arm_aapcs_elf_gas.S
            src/coroutine_fcontext.cpp
        )
    elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "mips")
        set(OS_DEPENDENDED_SRC
            src/context/asm/jump_mips32_o32_elf_gas.S
            src/context/asm/make_mips32_o32_elf_gas.S
            src/coroutine_fcontext.cpp
        )
    else()
        set(OS_DEPENDENDED_SRC src/coroutine_unix.cpp)
    endif()
    list(APPEND OS_DEPENDENDED_SRC
        src/socket_unix.cpp
        src/local_socket_unix.cpp
    )
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        list(APPEND OS_DEPENDENDED_SRC src/network_interface/network_interface_linux.cpp)
    else()
        list(APPEND OS_DEPENDENDED_SRC src/network_interface/network_interface_unix.cpp)
    endif()
else()
    message(FATAL_ERROR "${CMAKE_SYSTEM_NAME} is not supported.")
endif()

set(QTNG_LIB_SOURCES
    ${QTNG_SRC}
    ${QTNG_PUBLIC_INCLUDE}
    ${QTNG_PRIVATE_INCLUDE}
    ${QTNG_UTILS_INCLUDE}
    ${OS_DEPENDENDED_SRC}
    ${QTNG_LMDB_SRC}
    ${QTNG_LMDB_INCLUDE}
)
# qtng::types is an optional module. Nothing else in the library (or in the Qt
# binding / rpc sublibrary) includes qtng/types/, so leaving it out only removes
# those value types.
if(QTNG_WITH_TYPES)
    list(APPEND QTNG_LIB_SOURCES
        ${QTNG_TYPES_SRC}
        ${QTNG_TYPES_INCLUDE}
    )
endif()
if(QTNG_HAVE_CRYPTO)
    list(APPEND QTNG_LIB_SOURCES
        ${QTNG_CRYPTO_SRC}
        ${QTNG_CRYPTO_INCLUDE}
        ${QTNG_CRYPTO_PRIVATE_INCLUDE}
    )
endif()
if(QTNG_WITH_QUIC)
    list(APPEND QTNG_LIB_SOURCES
        ${QTNG_QUIC_SRC}
        ${QTNG_QUIC_INCLUDE}
        ${QTNG_QUIC_PRIVATE_INCLUDE}
    )
endif()
if(QTNG_WITH_SSH)
    list(APPEND QTNG_LIB_SOURCES
        ${QTNG_SSH_SRC}
        ${QTNG_SSH_INCLUDE}
        ${QTNG_SSH_PRIVATE_INCLUDE}
    )
endif()
if(QTNG_WITH_BT)
    list(APPEND QTNG_LIB_SOURCES
        src/bt.cpp
        include/qtng/bt.h
        include/qtng/private/bt_p.h
    )
endif()
if(QTNG_WITH_HTTP3 AND QTNG_WITH_QUIC)
    list(APPEND QTNG_LIB_SOURCES
        src/http3.cpp
        include/qtng/http3.h
    )
endif()

add_library(qtng STATIC ${QTNG_LIB_SOURCES})

# Source layout above; build configuration below
set_target_properties(qtng PROPERTIES
    VERSION ${PROJECT_VERSION}
    CXX_STANDARD 11
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE ON
)
target_compile_features(qtng PUBLIC cxx_std_11)

# Include directories: `include/` is on the CXX include path so both library
# sources and consumers use `#include "qtng/coroutine.h"` (or `#include "qtng.h"`).
target_include_directories(qtng
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        ${ZLIB_INCLUDE_DIRS}
)
if(QTNG_HAVE_CRYPTO AND QTNG_SSL_INCLUDE)
    target_include_directories(qtng PRIVATE "${QTNG_SSL_INCLUDE}")
endif()
if(QTNG_HAVE_ZSTD)
    target_include_directories(qtng PRIVATE "${ZSTD_INCLUDE_DIR}")
endif()

# Compile definitions
target_compile_definitions(qtng PUBLIC QTNG_NAMESPACE=${QTNG_NAMESPACE})
target_compile_definitions(qtng PUBLIC QTNG_HAVE_ZLIB)
if(QTNG_HAVE_ZSTD)
    target_compile_definitions(qtng PUBLIC QTNG_HAVE_ZSTD)
endif()
if(NOT QTNG_HAVE_CRYPTO)
    target_compile_definitions(qtng PUBLIC QTNG_NO_CRYPTO)
elseif(QTNG_HAVE_SSL_GET_NEGOTIATED_GROUP)
    target_compile_definitions(qtng PRIVATE QTNG_HAVE_SSL_GET_NEGOTIATED_GROUP=1)
endif()
if(NOT QTNG_WITH_HTTP2)
    target_compile_definitions(qtng PUBLIC QTNG_NO_HTTP2)
endif()
if(NOT QTNG_WITH_QUIC)
    target_compile_definitions(qtng PUBLIC QTNG_NO_QUIC)
endif()
if(NOT QTNG_WITH_HTTP3)
    target_compile_definitions(qtng PUBLIC QTNG_NO_HTTP3)
endif()
if(NOT QTNG_WITH_BT)
    target_compile_definitions(qtng PUBLIC QTNG_NO_BT)
endif()
if(NOT QTNG_WITH_SSH)
    target_compile_definitions(qtng PUBLIC QTNG_NO_SSH)
endif()
if(NOT QTNG_WITH_TYPES)
    target_compile_definitions(qtng PUBLIC QTNG_NO_TYPES)
endif()

# Platform-specific compile definitions
if(${CMAKE_SYSTEM_NAME} STREQUAL "Windows")
    target_compile_definitions(qtng PRIVATE QTNG_USE_WIN=1)
    # Suppress windows.h min/max macros so std::min/std::max in headers (this
    # target and downstream consumers via the PUBLIC propagation below) keep
    # parsing correctly. PUBLIC so aceproxy et al. inherit it through qtng.
    target_compile_definitions(qtng PUBLIC NOMINMAX)
    target_sources(qtng PRIVATE src/eventloop_win.cpp)
elseif(UNIX)
    target_compile_definitions(qtng PRIVATE QTNG_USE_EV=1)
    target_compile_definitions(qtng PRIVATE EV_USE_4HEAP=1 EV_VERIFY=0 QTNG_EV_ASSERT=0)
    check_function_exists(kqueue HAVE_KQUEUE)
    check_function_exists(epoll_ctl HAVE_EPOLL)
    # recvmmsg/sendmmsg are Linux/BSD extensions guarded by _GNU_SOURCE on glibc.
    # Probe for them instead of guessing from the OS: their availability varies
    # between libc and FreeBSD versions. QTNG_HAVE_* gates the fast path in
    # src/socket_unix.cpp; every other platform falls back to a plain loop.
    set(CMAKE_REQUIRED_DEFINITIONS -D_GNU_SOURCE)
    check_symbol_exists(recvmmsg "sys/socket.h" QTNG_HAVE_RECVMMSG)
    check_symbol_exists(sendmmsg "sys/socket.h" QTNG_HAVE_SENDMMSG)
    unset(CMAKE_REQUIRED_DEFINITIONS)
    if(QTNG_HAVE_RECVMMSG)
        message(STATUS "recvmmsg() available: batch UDP receive uses it")
        target_compile_definitions(qtng PRIVATE QTNG_HAVE_RECVMMSG=1)
    endif()
    if(QTNG_HAVE_SENDMMSG)
        message(STATUS "sendmmsg() available: batch UDP send uses it")
        target_compile_definitions(qtng PRIVATE QTNG_HAVE_SENDMMSG=1)
    endif()
    if(HAVE_EPOLL)
        message(STATUS "Use linux epoll() for libev.")
        target_compile_definitions(qtng PRIVATE EV_USE_EPOLL=1 EV_USE_EVENTFD=1 EV_USE_KQUEUE=0 EV_USE_POLL=0)
    elseif(HAVE_KQUEUE AND NOT CMAKE_SYSTEM_NAME STREQUAL "NetBSD")
        message(STATUS "Use bsd kqueue() for libev.")
        target_compile_definitions(qtng PRIVATE EV_USE_EPOLL=0 EV_USE_EVENTFD=0 EV_USE_KQUEUE=1 EV_USE_POLL=0)
    else()
        message(STATUS "Use unix poll() for libev.")
        target_compile_definitions(qtng PRIVATE EV_USE_EPOLL=0 EV_USE_EVENTFD=0 EV_USE_KQUEUE=0 EV_USE_POLL=1)
    endif()
    target_sources(qtng PRIVATE src/ev/ev.c src/ev/ev.h src/eventloop_ev.cpp)
endif()

# Platform-specific link libraries
set(OS_EXTRA_LINK "")
if(UNIX AND NOT CMAKE_SYSTEM_NAME STREQUAL "Android")
    list(APPEND OS_EXTRA_LINK pthread)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Android")
    list(APPEND OS_EXTRA_LINK android)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    list(APPEND OS_EXTRA_LINK ws2_32)
endif()
# text_codec: macOS links the SDK libiconv; Linux/BSD resolve iconv at runtime (no link).
if(QTNG_WITH_TYPES)
    if(APPLE)
        list(APPEND OS_EXTRA_LINK iconv)
    endif()
    # dlopen for dynamic iconv on Linux/BSD when symbols are not in the main executable.
    if(UNIX AND NOT APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "Android")
        include(CheckFunctionExists)
        set(CMAKE_REQUIRED_LIBRARIES "")
        check_function_exists(dlopen QTNG_DLOPEN_IN_LIBC)
        if(NOT QTNG_DLOPEN_IN_LIBC)
            list(APPEND OS_EXTRA_LINK dl)
        endif()
    endif()
endif()

if(QTNG_HAVE_CRYPTO)
    target_link_libraries(qtng PUBLIC ${QTNG_SSL_LIBRARIES} ZLIB::ZLIB PRIVATE ${OS_EXTRA_LINK})
else()
    target_link_libraries(qtng PUBLIC ZLIB::ZLIB PRIVATE ${OS_EXTRA_LINK})
endif()
if(QTNG_HAVE_ZSTD)
    target_link_libraries(qtng PUBLIC "${ZSTD_LIBRARY}")
endif()

# Library configuration above; installation below
if(NOT CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(HAS_QTNG ON PARENT_SCOPE)
endif()

install(TARGETS qtng
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
# Umbrella headers: #include "qtng.h" / #include "qtcrypto.h"
if(QTNG_HAVE_CRYPTO)
    install(FILES include/qtng.h include/qtcrypto.h
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
else()
    install(FILES include/qtng.h
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
endif()
# Module headers: #include "qtng/coroutine.h", #include "qtng/utils/...", etc.
# qtng::types and zstd.h are skipped as a whole when the module is disabled.
if(QTNG_WITH_TYPES)
    install(DIRECTORY include/qtng
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
        FILES_MATCHING PATTERN "*.h" PATTERN "zstd.h" EXCLUDE)
else()
    install(DIRECTORY include/qtng
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
        FILES_MATCHING PATTERN "*.h" PATTERN "types" EXCLUDE PATTERN "zstd.h" EXCLUDE)
endif()
if(QTNG_HAVE_ZSTD)
    install(FILES include/qtng/zstd.h
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/qtng)
endif()

# Optional qtng/rpc sublibrary (wire-compatible with the legacy lafrpc/cpp).
# Configured before tests so tests/ can depend on the qtng_rpc target.
option(QTNG_BUILD_RPC "Build the qtng/rpc sublibrary" OFF)
if(QTNG_BUILD_RPC)
    add_subdirectory(rpc)
endif()

# Test configuration for internal development.
option(QTNG_BUILD_TESTS "Build unit tests (requires a C++17 compiler)" OFF)
option(QTNG_BUILD_FUZZERS "Build clang libFuzzer harnesses (requires clang + -fsanitize=fuzzer)" OFF)
if(QTNG_BUILD_TESTS)
    if(cxx_std_17 IN_LIST CMAKE_CXX_COMPILE_FEATURES)
        enable_testing()
        add_subdirectory(tests)
    else()
        message(WARNING
            "QTNG_BUILD_TESTS is ON but the compiler does not support C++17 "
            "(cxx_std_17 not in CMAKE_CXX_COMPILE_FEATURES); skipping unit tests. "
            "The qtng library itself only requires C++11.")
    endif()
endif()
