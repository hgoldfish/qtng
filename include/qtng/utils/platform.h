#ifndef QTNG_UTILS_PLATFORM_H
#define QTNG_UTILS_PLATFORM_H

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>

// MSVC's <memory> always provides std::make_unique (since VS 2015) regardless
// of the C++ language version (it does not gate the stdlib on /std:), and
// MSVC reports __cplusplus as 199711L unless /Zc:__cplusplus is passed. The
// shim below would therefore collide with the stdlib's own definition on
// MSVC, producing ambiguous-call errors. Only enable the shim on non-MSVC
// compilers in pre-C++14 mode.
#if !defined(_MSC_VER) && (__cplusplus < 201402L)

namespace std {

template<typename T, typename... Args>
inline unique_ptr<T> make_unique(Args &&... args)
{
    return unique_ptr<T>(new T(std::forward<Args>(args)...));
}

}  // namespace std

#endif

#if defined(_WIN32)
#  define NG_OS_WIN
#elif defined(__ANDROID__)
#  define NG_OS_ANDROID
#elif defined(__APPLE__) && (defined(__GNUC__) || defined(__xlC__) || defined(__xlc__))
#  include <TargetConditionals.h>
#  if TARGET_OS_IPHONE
#    define NG_OS_IOS
#  elif TARGET_OS_MAC
#    define NG_OS_MACOS
#  endif
#elif defined(__linux__)
#  define NG_OS_LINUX
#elif defined(__FreeBSD__)
#  define NG_OS_FREEBSD
#elif defined(__NetBSD__)
#  define NG_OS_NETBSD
#elif defined(__OpenBSD__)
#  define NG_OS_OPENBSD
#elif defined(__unix__) || defined(__unix)
#  define NG_OS_UNIX
#endif

#if defined(NG_OS_LINUX) || defined(NG_OS_FREEBSD) || defined(NG_OS_NETBSD) || defined(NG_OS_OPENBSD) || defined(NG_OS_MACOS) || defined(NG_OS_ANDROID)
#  ifndef NG_OS_UNIX
#    define NG_OS_UNIX
#  endif
#endif

#ifdef NG_OS_WIN
#  define NG_SOCKLEN_T int
#  define NG_SOCKOPTLEN_T int
#else
#  include <sys/types.h>
#  define NG_SOCKLEN_T socklen_t
#  define NG_SOCKOPTLEN_T socklen_t
#endif

/* Android bionic (and some other libcs) omit these historic typedefs. */
#  ifndef uint
typedef unsigned int uint;
#  endif
#  ifndef ushort
typedef unsigned short ushort;
#  endif
#  ifndef ulong
typedef unsigned long ulong;
#  endif

#define NG_DECLARE_OPERATORS_FOR_FLAGS(Flags) \
    inline Flags operator|(Flags f1, Flags f2) noexcept { return Flags(int(f1) | int(f2)); } \
    inline Flags operator&(Flags f1, Flags f2) noexcept { return Flags(int(f1) & int(f2)); } \
    inline Flags operator^(Flags f1, Flags f2) noexcept { return Flags(int(f1) ^ int(f2)); } \
    inline Flags operator~(Flags f) noexcept { return Flags(~int(f)); } \
    inline Flags &operator|=(Flags &f1, Flags f2) noexcept { return f1 = (f1 | f2); } \
    inline Flags &operator&=(Flags &f1, Flags f2) noexcept { return f1 = (f1 & f2); } \
    inline Flags &operator^=(Flags &f1, Flags f2) noexcept { return f1 = (f1 ^ f2); }

#if defined(_MSC_VER)
// MSVC has no __builtin_unreachable; __assume(0) is the documented equivalent
// (tells the optimizer the branch is unreachable). NG_UNLIKELY degrades to a
// no-op since MSVC's __builtin_expect (available since 17.2) is best left to
// the optimizer's own branch prediction anyway.
#  define NG_UNLIKELY(x) (x)
#  define NG_UNREACHABLE() __assume(0)
#else
#  define NG_UNLIKELY(x) __builtin_expect(!!(x), 0)
#  define NG_UNREACHABLE() __builtin_unreachable()
#endif


template<typename T>
inline T ngFromBigEndian(const void *src)
{
    T result = 0;
    const unsigned char *s = static_cast<const unsigned char *>(src);
    for (size_t i = 0; i < sizeof(T); ++i) {
        result = static_cast<T>((static_cast<std::uint64_t>(result) << 8) | s[i]);
    }
    return result;
}

template<typename T>
inline void ngToBigEndian(T src, void *dest)
{
    static_assert(sizeof(T) <= sizeof(std::uint64_t), "ngToBigEndian supports up to 8-byte types");
    unsigned char *d = static_cast<unsigned char *>(dest);
    // Promote through uint64_t so the >>= 8 below is well-defined for 1-byte T
    // (e.g. uint8_t), which would otherwise trigger -Wshift-count-overflow.
    std::uint64_t value = static_cast<std::uint64_t>(src);
    for (int i = static_cast<int>(sizeof(T)) - 1; i >= 0; --i) {
        d[i] = static_cast<unsigned char>(value & 0xFFu);
        value >>= 8;
    }
}

template<typename T>
inline T ngToBigEndian(T src)
{
    T result = 0;
    ngToBigEndian(src, &result);
    return result;
}

template<typename T>
inline T ngFromLittleEndian(const void *src)
{
    std::uint64_t result = 0;
    const unsigned char *s = static_cast<const unsigned char *>(src);
    for (size_t i = 0; i < sizeof(T); ++i) {
        result |= static_cast<std::uint64_t>(s[i]) << (i * 8);
    }
    return static_cast<T>(result);
}

template<typename T>
inline void ngToLittleEndian(T src, void *dest)
{
    static_assert(sizeof(T) <= sizeof(std::uint64_t), "ngToLittleEndian supports up to 8-byte types");
    unsigned char *d = static_cast<unsigned char *>(dest);
    std::uint64_t value = static_cast<std::uint64_t>(src);
    for (size_t i = 0; i < sizeof(T); ++i) {
        d[i] = static_cast<unsigned char>(value & 0xFFu);
        value >>= 8;
    }
}

template<typename T>
inline T ngToLittleEndian(T src)
{
    T result = 0;
    ngToLittleEndian(src, &result);
    return result;
}

// Bounds-checked reader: advances *offset on success and returns false when
// the buffer is too short (leaving *offset untouched in that case).
template<typename T>
inline bool ngFromBigEndian(const char *data, std::size_t size, std::size_t *offset, T *v)
{
    if (*offset + sizeof(T) > size) {
        return false;
    }
    *v = ngFromBigEndian<T>(data + *offset);
    *offset += sizeof(T);
    return true;
}

// 24-bit (three-octet) values have no native integer type, so they need
// dedicated helpers (TLS/QUIC/SSH framing uses them for length fields).
inline void ngToBigEndian24(std::uint32_t src, void *dest)
{
    unsigned char *d = static_cast<unsigned char *>(dest);
    d[0] = static_cast<unsigned char>((src >> 16) & 0xFFu);
    d[1] = static_cast<unsigned char>((src >> 8) & 0xFFu);
    d[2] = static_cast<unsigned char>(src & 0xFFu);
}

inline std::uint32_t ngFromBigEndian24(const void *src)
{
    const unsigned char *s = static_cast<const unsigned char *>(src);
    return (static_cast<std::uint32_t>(s[0]) << 16) | (static_cast<std::uint32_t>(s[1]) << 8) | s[2];
}

inline bool ngFromBigEndian24(const char *data, std::size_t size, std::size_t *offset, std::uint32_t *v)
{
    if (*offset + 3 > size) {
        return false;
    }
    *v = ngFromBigEndian24(data + *offset);
    *offset += 3;
    return true;
}

#define NG_DISABLE_COPY(Class) \
    Class(const Class &) = delete; \
    Class &operator=(const Class &) = delete;

#define NG_DISABLE_COPY_MOVE(Class) \
    NG_DISABLE_COPY(Class) \
    Class(Class &&) = delete; \
    Class &operator=(Class &&) = delete;

// NG_DECLARE_PRIVATE is used with both raw pimpl pointers and std::shared_ptr.
// The smart-pointer overload lets a pimpl be kept alive across a coroutine
// yield (Condition/Event need that: their owner may be destroyed while a
// waiter is parked) without every other class paying for a shared_ptr.
template<typename T, typename U>
inline T *ngGetPtrHelper(U *p)
{
    // reinterpret_cast, not static_cast: subclasses such as VirtualChannel keep
    // a DataChannelPrivate * and downcast it, just as the old macro did.
    return reinterpret_cast<T *>(p);
}

template<typename T, typename U>
inline T *ngGetPtrHelper(const std::shared_ptr<U> &p)
{
    return reinterpret_cast<T *>(p.get());
}

#define NG_DECLARE_PRIVATE(Class) \
    friend class Class##Private; \
    inline Class##Private *d_func() \
    { \
        return ngGetPtrHelper<Class##Private>(d_ptr); \
    } \
    inline const Class##Private *d_func() const \
    { \
        return ngGetPtrHelper<Class##Private>(d_ptr); \
    }

#define NG_D(Class) Class##Private * const d = d_func();
#define NG_Q(Class) Class * const q = q_func();

#define NG_DECLARE_PRIVATE_D(Ptr, Class) \
    inline Class##Private *d_func() \
    { \
        return reinterpret_cast<Class##Private *>(Ptr); \
    } \
    inline const Class##Private *d_func() const \
    { \
        return reinterpret_cast<const Class##Private *>(Ptr); \
    }

#if defined(_MSC_VER)
#  define NG_DEPRECATED __declspec(deprecated)
#elif defined(__GNUC__) || defined(__clang__)
#  define NG_DEPRECATED __attribute__((deprecated))
#else
#  define NG_DEPRECATED
#endif

#define NG_DECLARE_PUBLIC(Class) \
    inline Class *q_func() \
    { \
        return static_cast<Class *>(q_ptr); \
    } \
    inline const Class *q_func() const \
    { \
        return static_cast<const Class *>(q_ptr); \
    }

#define NG_GLOBAL_STATIC(TYPE, NAME) \
    static TYPE &NAME() \
    { \
        static TYPE instance; \
        return instance; \
    }

#define NG_GLOBAL_STATIC_WITH_ARGS(TYPE, NAME, ARGS) \
    static TYPE &NAME() \
    { \
        static TYPE instance ARGS; \
        return instance; \
    }

#include "qtng/config.h"
QTNG_NAMESPACE_BEGIN

enum class BufferOwnership { Copy, Borrow };

QTNG_NAMESPACE_END
#endif  // QTNG_UTILS_PLATFORM_H
