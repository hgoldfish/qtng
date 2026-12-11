#include "qtng/utils/platform.h"

#include <algorithm>
#include <atomic>
#include <cassert>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#ifdef NG_OS_UNIX
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#ifdef NG_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "qtng/io_utils.h"
#include "qtng/coroutine_utils.h"
#include "qtng/utils/string_utils.h"
#include "qtng/utils/logging.h"

using namespace std;

NG_LOGGER("qtng.io_utils");

QTNG_NAMESPACE_BEGIN

namespace {

#ifdef NG_OS_UNIX
bool setNonBlocking(int fd)
{
    int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags == -1) {
        return false;
    }
    return ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) != -1;
}

int openModeint(const string &mode, bool *append)
{
    *append = false;
    if (mode.empty() || mode == "r") {
        return O_RDONLY;
    }
    if (mode == "w") {
        return O_WRONLY | O_CREAT | O_TRUNC;
    }
    if (mode == "a") {
        *append = true;
        return O_WRONLY | O_CREAT | O_APPEND;
    }
    if (mode == "r+") {
        return O_RDWR;
    }
    if (mode == "w+") {
        return O_RDWR | O_CREAT | O_TRUNC;
    }
    if (mode == "a+") {
        *append = true;
        return O_RDWR | O_CREAT | O_APPEND;
    }
    return -1;
}
#endif

bool isSeparatorChar(char ch)
{
    return ch == '/' || ch == '\\';
}

vector<string> splitPathSkipEmpty(const string &path, char separator)
{
    vector<string> parts;
    size_t start = 0;
    while (start <= path.size()) {
        const size_t pos = path.find(separator, start);
        const size_t end = (pos == string::npos) ? path.size() : pos;
        if (end > start) {
            parts.push_back(path.substr(start, end - start));
        }
        if (pos == string::npos) {
            break;
        }
        start = pos + 1;
    }
    return parts;
}

vector<string> splitPathSkipEmptyEither(const string &path)
{
    vector<string> parts;
    size_t start = 0;
    while (start <= path.size()) {
        size_t pos = string::npos;
        for (size_t i = start; i < path.size(); ++i) {
            if (isSeparatorChar(path[i])) {
                pos = i;
                break;
            }
        }
        const size_t end = (pos == string::npos) ? path.size() : pos;
        if (end > start) {
            parts.push_back(path.substr(start, end - start));
        }
        if (pos == string::npos) {
            break;
        }
        start = pos + 1;
    }
    return parts;
}

vector<string> componentsWithoutDots(const vector<string> &parts)
{
    vector<string> out;
    out.reserve(parts.size());
    for (const string &part : parts) {
        if (part != ".") {
            out.push_back(part);
        }
    }
    return out;
}

string relativeFromComponents(const vector<string> &destIn, const vector<string> &srcIn)
{
    const vector<string> dest = componentsWithoutDots(destIn);
    const vector<string> src = componentsWithoutDots(srcIn);
    if (dest == src) {
        return ".";
    }
    size_t common = 0;
    const size_t minSize = min(dest.size(), src.size());
    while (common < minSize && dest[common] == src[common]) {
        ++common;
    }
    string result;
    for (size_t i = common; i < src.size(); ++i) {
        if (!result.empty()) {
            result += '/';
        }
        result += "..";
    }
    for (size_t i = common; i < dest.size(); ++i) {
        if (!result.empty()) {
            result += '/';
        }
        result += dest[i];
    }
    return result.empty() ? "." : result;
}

bool isProperChildRelative(const string &rel)
{
    if (rel.empty() || rel == ".") {
        return false;
    }
    if (rel == ".." || utils::startsWith(rel, "../")) {
        return false;
    }
    return true;
}

string parentNativePath(const string &path)
{
    if (path.empty()) {
        return string();
    }
    size_t end = path.size();
    while (end > 0 && isSeparatorChar(path[end - 1])) {
        --end;
    }
    if (end == 0) {
        return path.substr(0, 1);
    }
    size_t pos = string::npos;
    for (size_t i = end; i > 0; --i) {
        if (isSeparatorChar(path[i - 1])) {
            pos = i - 1;
            break;
        }
    }
    if (pos == string::npos) {
        return string();
    }
    if (pos == 0) {
        return path.substr(0, 1);
    }
    return path.substr(0, pos);
}

#ifdef NG_OS_UNIX

bool statPath(const string &path, struct stat *st, bool followLink)
{
    return followLink ? ::stat(path.c_str(), st) == 0 : ::lstat(path.c_str(), st) == 0;
}

#endif

#ifdef NG_OS_WIN

bool win32Attributes(const string &path, DWORD *attr)
{
    *attr = GetFileAttributesA(path.c_str());
    return *attr != INVALID_FILE_ATTRIBUTES;
}

#endif

}  // namespace

namespace PathFs {

bool isRegularFile(const string &path)
{
#ifdef NG_OS_UNIX
    struct stat st;
    return statPath(path, &st, true) && S_ISREG(st.st_mode);
#elif defined(NG_OS_WIN)
    DWORD attr = 0;
    return win32Attributes(path, &attr) && !(attr & FILE_ATTRIBUTE_DIRECTORY);
#else
    (void)path;
    return false;
#endif
}

bool isDirectory(const string &path)
{
#ifdef NG_OS_UNIX
    struct stat st;
    return statPath(path, &st, true) && S_ISDIR(st.st_mode);
#elif defined(NG_OS_WIN)
    DWORD attr = 0;
    return win32Attributes(path, &attr) && (attr & FILE_ATTRIBUTE_DIRECTORY);
#else
    (void)path;
    return false;
#endif
}

bool isSymlink(const string &path)
{
#ifdef NG_OS_UNIX
    struct stat st;
    return statPath(path, &st, false) && S_ISLNK(st.st_mode);
#elif defined(NG_OS_WIN)
    DWORD attr = 0;
    return win32Attributes(path, &attr) && (attr & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    (void)path;
    return false;
#endif
}

bool exists(const string &path)
{
    return isRegularFile(path) || isDirectory(path) || isSymlink(path);
}

int64_t fileSize(const string &path)
{
#ifdef NG_OS_UNIX
    struct stat st;
    if (!statPath(path, &st, true)) {
        return -1;
    }
    return static_cast<int64_t>(st.st_size);
#elif defined(NG_OS_WIN)
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &data)) {
        return -1;
    }
    ULARGE_INTEGER size;
    size.HighPart = data.nFileSizeHigh;
    size.LowPart = data.nFileSizeLow;
    return static_cast<int64_t>(size.QuadPart);
#else
    (void)path;
    return -1;
#endif
}

int64_t lastWriteTimeMsecs(const string &path)
{
#ifdef NG_OS_UNIX
    struct stat st;
    if (!statPath(path, &st, true)) {
        return -1;
    }
    return static_cast<int64_t>(st.st_mtime) * 1000;
#elif defined(NG_OS_WIN)
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &data)) {
        return -1;
    }
    ULARGE_INTEGER ull;
    ull.LowPart = data.ftLastWriteTime.dwLowDateTime;
    ull.HighPart = data.ftLastWriteTime.dwHighDateTime;
    const int64_t windowsEpochOffset = 11644473600000LL;
    return static_cast<int64_t>(ull.QuadPart / 10000) - windowsEpochOffset;
#else
    (void)path;
    return -1;
#endif
}

vector<string> listDirectory(const string &path)
{
    vector<string> result;
#ifdef NG_OS_UNIX
    DIR *dir = ::opendir(path.c_str());
    if (!dir) {
        return result;
    }
    while (dirent *ent = ::readdir(dir)) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        result.push_back(ent->d_name);
    }
    ::closedir(dir);
#elif defined(NG_OS_WIN)
    string pattern = path;
    if (!pattern.empty() && pattern.back() != '/' && pattern.back() != '\\') {
        pattern += '\\';
    }
    pattern += '*';
    WIN32_FIND_DATAA data;
    HANDLE handle = FindFirstFileA(pattern.c_str(), &data);
    if (handle == INVALID_HANDLE_VALUE) {
        return result;
    }
    do {
        if (strcmp(data.cFileName, ".") == 0 || strcmp(data.cFileName, "..") == 0) {
            continue;
        }
        result.push_back(data.cFileName);
    } while (FindNextFileA(handle, &data));
    FindClose(handle);
#else
    (void)path;
#endif
    return result;
}

bool createDirectory(const string &path)
{
#ifdef NG_OS_UNIX
    return ::mkdir(path.c_str(), 0755) == 0 || errno == EEXIST;
#elif defined(NG_OS_WIN)
    return CreateDirectoryA(path.c_str(), nullptr) != 0 || GetLastError() == ERROR_ALREADY_EXISTS;
#else
    (void)path;
    return false;
#endif
}

bool createDirectories(const string &path)
{
    if (path.empty()) {
        return false;
    }
    if (isDirectory(path)) {
        return true;
    }
    const string parent = parentNativePath(path);
    if (!parent.empty() && parent != path && !isDirectory(parent)) {
        if (!createDirectories(parent)) {
            return false;
        }
    }
    return createDirectory(path);
}

string currentPath()
{
#ifdef NG_OS_UNIX
    char buf[PATH_MAX];
    if (!::getcwd(buf, sizeof(buf))) {
        return string();
    }
    return string(buf);
#elif defined(NG_OS_WIN)
    char buf[MAX_PATH];
    const DWORD len = GetCurrentDirectoryA(MAX_PATH, buf);
    if (len == 0 || len >= MAX_PATH) {
        return string();
    }
    return string(buf);
#else
    return string();
#endif
}

}  // namespace PathFs

FileLike::~FileLike() { }

string FileLike::readall(bool *ok)
{
    string data;
    int64_t s = size();
    if (s >= static_cast<int64_t>(INT32_MAX)) {
        if (ok) {
            *ok = false;
        }
        return data;
    }
    if (s > 0) {
        data.reserve(static_cast<size_t>(s));
    }
    char buf[1024 * 8];
    while (true) {
        int32_t readBytes = read(buf, static_cast<int32_t>(sizeof(buf)));
        if (readBytes <= 0) {
            if (ok) {
                *ok = (s < 0 || static_cast<int64_t>(data.size()) == s);
            }
            return data;
        }
        data.append(buf, static_cast<size_t>(readBytes));
    }
}

string FileLike::read(int32_t size)
{
    string buf(static_cast<size_t>(size), '\0');
    int32_t readBytes = this->read(&buf[0], size);
    if (readBytes <= 0) {
        return string();
    }
    if (readBytes < size) {
        buf.resize(static_cast<size_t>(readBytes));
    }
    return buf;
}

int32_t FileLike::write(const string &data)
{
    return this->write(data.data(), static_cast<int32_t>(data.size()));
}

class RawFile : public FileLike
{
public:
    explicit RawFile(int fdIn)
#ifdef NG_OS_UNIX
        : fd(fdIn)
        , useFd(true)
    {
    }
#else
    {
        (void)fdIn;
    }
#endif
    explicit RawFile(unique_ptr<fstream> streamIn)
        : stream(std::move(streamIn))
#ifdef NG_OS_UNIX
        , fd(-1)
        , useFd(false)
#endif
    {
    }
    ~RawFile() override { close(); }

    int32_t read(char *data, int32_t size) override;
    int32_t write(const char *data, int32_t size) override;
    void close() override;
    int64_t size() override;

    static shared_ptr<FileLike> open(const string &filepath, const string &mode);

private:
#ifdef NG_OS_UNIX
    int fd;
    bool useFd;
#endif
    unique_ptr<fstream> stream;
};

int32_t RawFile::read(char *data, int32_t size)
{
#ifdef NG_OS_UNIX
    if (useFd) {
        if (fd <= 0) {
            return -1;
        }
        ScopedIoWatcher watcher(EventLoopCoroutine::Read, fd);
        while (true) {
            ssize_t r = 0;
            do {
                r = ::read(fd, data, static_cast<size_t>(size));
            } while (r < 0 && errno == EINTR);
            if (r < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    if (!watcher.start()) {
                        return -1;
                    }
                    continue;
                }
                return -1;
            }
            return static_cast<int32_t>(r);
        }
    }
#endif
    if (!stream || !stream->good()) {
        return -1;
    }
    stream->read(data, size);
    return static_cast<int32_t>(stream->gcount());
}

int32_t RawFile::write(const char *data, int32_t size)
{
#ifdef NG_OS_UNIX
    if (useFd) {
        if (fd <= 0) {
            return -1;
        }
        ScopedIoWatcher watcher(EventLoopCoroutine::Write, fd);
        int32_t written = 0;
        while (written < size) {
            ssize_t r = 0;
            do {
                r = ::write(fd, data + written, static_cast<size_t>(size - written));
            } while (r < 0 && errno == EINTR);
            if (r > 0) {
                written += static_cast<int32_t>(r);
                continue;
            }
            // r <= 0 is an error, except EAGAIN/EWOULDBLOCK which just means
            // "wait until the fd is writable again" (the fd is non-blocking).
            // this loop honours the FileLike write contract: return the full
            // size or a negative error, never a positive short write.
            if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                if (!watcher.start()) {
                    return -1;
                }
                continue;
            }
            return -1;
        }
        return written;
    }
#endif
    if (!stream || !stream->good()) {
        return -1;
    }
    stream->write(data, size);
    if (!stream->good()) {
        return -1;
    }
    return size;
}

void RawFile::close()
{
#ifdef NG_OS_UNIX
    if (useFd && fd > 0) {
        ::close(fd);
        fd = -1;
    }
#endif
    if (stream) {
        stream->close();
        stream.reset();
    }
}

int64_t RawFile::size()
{
#ifdef NG_OS_UNIX
    if (useFd && fd > 0) {
        struct stat st;
        if (::fstat(fd, &st) == 0) {
            return st.st_size;
        }
        return -1;
    }
#endif
    if (!stream) {
        return -1;
    }
    const fstream::pos_type cur = stream->tellg();
    stream->seekg(0, ios::end);
    int64_t s = static_cast<int64_t>(stream->tellg());
    stream->seekg(cur);
    return s;
}

shared_ptr<FileLike> RawFile::open(const string &filepath, const string &mode)
{
#ifdef NG_OS_UNIX
    bool append = false;
    int flags = openModeint(mode, &append);
    if (flags < 0) {
        ngWarning() << "unknown file mode:" << mode;
        return shared_ptr<FileLike>();
    }
    int fd = ::open(filepath.c_str(), flags, 0644);
    if (fd < 0) {
        return shared_ptr<FileLike>();
    }
    if (!setNonBlocking(fd)) {
        ::close(fd);
        return shared_ptr<FileLike>();
    }
    shared_ptr<RawFile> file = make_shared<RawFile>(fd);
    if (append) {
        ::lseek(fd, 0, SEEK_END);
    }
    return file;
#else
    ios::openmode fmode = ios::binary;
    if (mode.empty() || mode == "r") {
        fmode |= ios::in;
    } else if (mode == "w") {
        fmode |= ios::out | ios::trunc;
    } else if (mode == "a") {
        fmode |= ios::out | ios::app;
    } else if (mode == "r+") {
        fmode |= ios::in | ios::out;
    } else if (mode == "w+") {
        fmode |= ios::in | ios::out | ios::trunc;
    } else if (mode == "a+") {
        fmode |= ios::in | ios::out | ios::app;
    } else {
        ngWarning() << "unknown file mode:" << mode;
        return shared_ptr<FileLike>();
    }
    unique_ptr<fstream> stream = make_unique<fstream>(filepath, fmode);
    if (!stream->is_open()) {
        return shared_ptr<FileLike>();
    }
    return make_shared<RawFile>(std::move(stream));
#endif
}

shared_ptr<FileLike> FileLike::open(const string &filepath, const string &mode)
{
    return RawFile::open(filepath, mode);
}

class BytesIOPrivate
{
public:
    explicit BytesIOPrivate(int32_t cursor)
        : writable(nullptr)
        , view(nullptr)
        , viewSize(0)
        , cursor(cursor)
    {
    }

    const char *readPtr() const
    {
        if (writable) {
            return writable->data();
        }
        return view;
    }

    size_t length() const
    {
        if (writable) {
            return writable->size();
        }
        return viewSize;
    }

    bool isWritable() const { return writable != nullptr; }

    string *writable;
    string storage;
    const char *view;
    size_t viewSize;
    int32_t cursor;
};

BytesIO::BytesIO(const char *buf, size_t size, BufferOwnership ownership, int32_t pos)
    : d_ptr(new BytesIOPrivate(pos))
{
    NG_D(BytesIO);
    if (ownership == BufferOwnership::Borrow) {
        d->view = buf;
        d->viewSize = size;
    } else {
        if (buf && size > 0) {
            d->storage.assign(buf, size);
        }
        d->writable = &d->storage;
    }
}

BytesIO::BytesIO(const string &buf, BufferOwnership ownership, int32_t pos)
    : d_ptr(new BytesIOPrivate(pos))
{
    NG_D(BytesIO);
    assert(ownership == BufferOwnership::Copy);
    d->storage = buf;
    d->writable = &d->storage;
}

BytesIO::BytesIO(string *buf, BufferOwnership ownership, int32_t pos)
    : d_ptr(new BytesIOPrivate(pos))
{
    NG_D(BytesIO);
    if (ownership == BufferOwnership::Borrow) {
        d->writable = buf;
    } else {
        if (buf) {
            d->storage = *buf;
        }
        d->writable = &d->storage;
    }
}

BytesIO::BytesIO()
    : d_ptr(new BytesIOPrivate(0))
{
    NG_D(BytesIO);
    d->storage.clear();
    d->writable = &d->storage;
}

BytesIO::~BytesIO()
{
    delete d_ptr;
}

int32_t BytesIO::read(char *data, int32_t size)
{
    NG_D(BytesIO);
    if (!d->writable && !d->view) {
        return -1;
    }
    int32_t available = static_cast<int32_t>(d->length()) - d->cursor;
    if (available <= 0) {
        return 0;
    }
    int32_t toRead = min(size, available);
    memcpy(data, d->readPtr() + d->cursor, static_cast<size_t>(toRead));
    d->cursor += toRead;
    return toRead;
}

int32_t BytesIO::write(const char *data, int32_t size)
{
    NG_D(BytesIO);
    if (!d->isWritable()) {
        return -1;
    }
    if (d->cursor > static_cast<int32_t>(d->writable->size())) {
        d->writable->resize(static_cast<size_t>(d->cursor));
    }
    if (d->cursor + size > static_cast<int32_t>(d->writable->size())) {
        d->writable->resize(static_cast<size_t>(d->cursor + size));
    }
    memcpy(&(*d->writable)[static_cast<size_t>(d->cursor)], data, static_cast<size_t>(size));
    d->cursor += size;
    return size;
}

void BytesIO::close()
{
    // In qtnetworkng 1.0 BytesIO::close() is a no-op: the buffer stays
    // accessible after close(). Keep the same semantics.
}

int64_t BytesIO::size()
{
    NG_D(BytesIO);
    if (!d->writable && !d->view) {
        return -1;
    }
    return static_cast<int64_t>(d->length());
}

string BytesIO::readall(bool *ok)
{
    NG_D(BytesIO);
    if (!d->writable && !d->view) {
        if (ok) {
            *ok = false;
        }
        return string();
    }
    if (ok) {
        *ok = true;
    }
    if (d->cursor >= static_cast<int32_t>(d->length())) {
        return string();
    }
    if (d->writable) {
        return d->writable->substr(static_cast<size_t>(d->cursor));
    }
    return string(d->view + d->cursor, d->viewSize - static_cast<size_t>(d->cursor));
}

string BytesIO::data()
{
    NG_D(BytesIO);
    if (d->writable) {
        return *d->writable;
    }
    if (d->view) {
        return string(d->view, d->viewSize);
    }
    return string();
}

shared_ptr<FileLike> FileLike::bytes(const char *data, size_t size)
{
    return make_shared<BytesIO>(data, size);
}

shared_ptr<FileLike> FileLike::bytes(string *data)
{
    return make_shared<BytesIO>(data);
}

bool sendfile(shared_ptr<FileLike> inputFile, shared_ptr<FileLike> outputFile, int64_t bytesToCopy, int suitableBlockSize)
{
    if (!inputFile || !outputFile) {
        return false;
    }
    if (suitableBlockSize <= 0) {
        suitableBlockSize = 1024 * 8;
    }
    vector<char> buf(static_cast<size_t>(suitableBlockSize));
    int64_t copied = 0;
    while (bytesToCopy < 0 || copied < bytesToCopy) {
        int32_t toRead = suitableBlockSize;
        if (bytesToCopy >= 0) {
            toRead = static_cast<int32_t>(min<int64_t>(suitableBlockSize, bytesToCopy - copied));
        }
        int32_t readBytes = inputFile->read(&buf[0], toRead);
        if (readBytes < 0) {
            // a negative read is an error (e.g. a decompression failure), not EOF.
            return false;
        }
        if (readBytes == 0) {
            // clean EOF.
            break;
        }
        if (readBytes > toRead) {
            // defensive: FileLike::read is contracted to return at most `size`
            // bytes. a larger return means the implementation wrote past the
            // buffer we handed it; treat it as a hard error instead of feeding
            // the bogus length to the writer.
            return false;
        }
        int32_t written = outputFile->write(buf.data(), readBytes);
        if (written != readBytes) {
            return false;
        }
        copied += readBytes;
    }
    if (bytesToCopy >= 0 && copied != bytesToCopy) {
        // the input ended before bytesToCopy bytes could be copied.
        return false;
    }
    return true;
}

class PipePrivate : public enable_shared_from_this<PipePrivate>
{
public:
    explicit PipePrivate(int32_t maxBufferSize)
        : queue(static_cast<uint32_t>(maxBufferSize))
        , closed(false)
        , debugLevel(0)
        , maxBufferSize(maxBufferSize)
    {
    }

    bool readMore(string &localBuffer, size_t &offset);
    int32_t takeBytes(string &localBuffer, size_t &offset, char *data, int32_t size, bool force);
    size_t flushThreshold() const
    {
        // accumulate writes until a reasonable chunk forms; avoids per-byte queue ops
        // while keeping the streaming pipeline deep enough for block writers
        // (64KB blocks flush 1:1, so the reader never starves).
        return min(static_cast<size_t>(maxBufferSize), static_cast<size_t>(64 * 1024));
    }

    // ThreadQueue: thread-safe queue (ThreadEvent + SharedReadWriteLock). The Pipe is used
    // for inter-thread data transfer (e.g. hugeload serializes in a pool thread while the
    // reader runs in a coroutine), so the queue must be safe for concurrent access from
    // both plain threads and coroutines.
    ThreadQueue<string> queue;
    // closed is touched from both the reader and the writer side, so it must be atomic.
    std::atomic<bool> closed;
    int8_t debugLevel;
    const int32_t maxBufferSize;
    function<void()> readyReadCallback;
    function<void(int64_t)> bytesWrittenCallback;
};

bool PipePrivate::readMore(string &localBuffer, size_t &offset)
{
    int64_t bytesWritten = 0;
    bool reachedEof = false;
    do {
        string packet = queue.get();
        if (packet.empty()) {
            // empty result after Queue::close() (or a drained closed queue) is EOF.
            // note: PipePrivate::closed may not be set yet (writer closes the queue
            // before flipping the flag), so the reader must track EOF itself.
            reachedEof = true;
            break;
        }
        bytesWritten += packet.size();
        if (offset > 0) {
            localBuffer.erase(0, offset);
            offset = 0;
        }
        localBuffer.append(packet.data(), packet.size());
    } while (!queue.isEmpty());

    if (bytesWrittenCallback && bytesWritten > 0) {
        bytesWrittenCallback(bytesWritten);
    }
    return reachedEof;
}

int32_t PipePrivate::takeBytes(string &localBuffer, size_t &offset, char *data, int32_t size, bool force)
{
    const size_t available = localBuffer.size() - offset;
    int32_t bytesToRead = static_cast<int32_t>(min(static_cast<size_t>(size), available));
    if (bytesToRead >= size || (bytesToRead > 0 && force)) {
        memcpy(data, localBuffer.data() + offset, static_cast<size_t>(bytesToRead));
        offset += static_cast<size_t>(bytesToRead);
        return bytesToRead;
    }
    return 0;
}

Pipe::Pipe(int32_t maxBufferSize)
    : d(make_shared<PipePrivate>(maxBufferSize))
{
}

void Pipe::setDebugLevel(int8_t debugLevel)
{
    d->debugLevel = debugLevel;
}

void Pipe::setReadyReadCallback(function<void()> callback)
{
    d->readyReadCallback = std::move(callback);
}

void Pipe::setBytesWrittenCallback(function<void(int64_t)> callback)
{
    d->bytesWrittenCallback = std::move(callback);
}

class FileToRead : public FileLike
{
public:
    explicit FileToRead(shared_ptr<PipePrivate> pp)
        : pp(std::move(pp))
        , offset(0)
        , eof(false)
    {
        localBuffer.reserve(this->pp->maxBufferSize);
    }
    virtual ~FileToRead() override { close(); }

    int32_t read(char *data, int32_t size) override
    {
        shared_ptr<PipePrivate> pp = this->pp;
        if (!pp) {
            return -1;
        }
        if (size <= 0) {
            return -1;
        }

        // try to satisfy the request from the local buffer first; this makes
        // byte-by-byte reads cheap (no queue round-trip and no O(n^2) substr).
        int32_t bytesToRead = pp->takeBytes(localBuffer, offset, data, size, false);
        if (bytesToRead > 0) {
            return bytesToRead;
        }

        // buffer is empty: pull more data. readMore() blocks while the writer is
        // still open (every putForcedly wakes it) and stops once the queue is closed.
        // once eof is set we never touch the queue again, so this cannot deadlock
        // regardless of the order in which the writer flips its closed flag.
        if (!eof && localBuffer.size() - offset <= 0) {
            if (pp->readMore(localBuffer, offset)) {
                eof = true;
            }
        }

        bytesToRead = pp->takeBytes(localBuffer, offset, data, size, true);
        if (bytesToRead == 0) {
            // the pipe is closed in the other peer and all data has been consumed
            this->pp.reset();
        }
        return bytesToRead;
    }

    int32_t write(const char *, int32_t) override { return -1; }
    void close() override
    {
        shared_ptr<PipePrivate> pp = this->pp;
        if (!pp) {
            return;
        }
        // drain the unread queue and report it as written. the writer may still be
        // waiting on the bytesWritten callback to confirm its data was consumed;
        // discarding silently would leave it hanging. this mirrors qtnetworkng 1.0.
        int64_t bytesWritten = 0;
        while (!pp->queue.isEmpty()) {
            bytesWritten += pp->queue.get().size();
        }
        pp->queue.clear();
        pp->closed.store(true);
        localBuffer.clear();
        offset = 0;
        if (pp->bytesWrittenCallback && bytesWritten > 0) {
            pp->bytesWrittenCallback(bytesWritten);
        }
    }
    int64_t size() override { return -1; }

    shared_ptr<PipePrivate> pp;
    string localBuffer;
    size_t offset;
    bool eof;
};

class FileToWrite : public FileLike
{
public:
    explicit FileToWrite(shared_ptr<PipePrivate> pp)
        : pp(std::move(pp))
    {
        localBuffer.reserve(this->pp->maxBufferSize);
    }
    virtual ~FileToWrite() override { close(); }

    int32_t read(char *, int32_t) override { return -1; }
    int32_t write(const char *data, int32_t size) override
    {
        shared_ptr<PipePrivate> pp = this->pp;
        if (!pp || pp->closed.load() || size <= 0) {
            return -1;
        }
        // aggregate small writes into one chunk before hitting the queue; a
        // byte-by-byte writer otherwise performs one locked queue put per byte.
        localBuffer.append(data, static_cast<size_t>(size));
        if (localBuffer.size() < pp->flushThreshold()) {
            return size;
        }
        if (!pp->queue.put(std::move(localBuffer))) {
            return -1;
        }
        // after move the capacity is gone; only reserve what the aggregation needs,
        // not the full pipe capacity (that would reallocate 64MB on every flush).
        localBuffer.clear();
        localBuffer.reserve(pp->flushThreshold());
        if (pp->readyReadCallback) {
            pp->readyReadCallback();
        }
        return size;
    }
    void close() override
    {
        shared_ptr<PipePrivate> pp = this->pp;
        if (!pp || pp->closed.load()) {
            return;
        }
        // enqueue the remaining bytes and close the queue BEFORE setting closed.
        // otherwise a reader that checks the condition between closed=true and the
        // enqueue would skip readMore and lose this tail chunk.
        if (!localBuffer.empty()) {
            pp->queue.putForcedly(std::move(localBuffer));
            localBuffer.clear();
        }
        pp->queue.close();
        pp->closed.store(true);
        if (pp->readyReadCallback) {
            pp->readyReadCallback();
        }
    }
    int64_t size() override { return -1; }

    shared_ptr<PipePrivate> pp;
    string localBuffer;
};

shared_ptr<FileLike> Pipe::fileToRead(bool)
{
    return make_shared<FileToRead>(d);
}

shared_ptr<FileLike> Pipe::fileToWrite(bool)
{
    return make_shared<FileToWrite>(d);
}

namespace {

bool looksLikeWindowsPath(const string &path)
{
    if (path.find('\\') != string::npos) {
        return true;
    }
    if (path.size() >= 2 && ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z'))
        && path[1] == ':') {
        return true;
    }
    if (path.size() >= 2 && path[0] == '/' && path[1] == '/') {
        return true;
    }
    return false;
}

char detectSeparator(const string &path, const string &root)
{
    for (char ch : root) {
        if (isSeparatorChar(ch)) {
            return ch;
        }
    }
    for (char ch : path) {
        if (isSeparatorChar(ch)) {
            return ch;
        }
    }
    return '/';
}

char defaultPlatformSeparator()
{
#ifdef NG_OS_WIN
    return '\\';
#else
    return '/';
#endif
}

struct RootParse
{
    string root;
    string remainder;
    char separator;
    bool foldDotDot;
};

RootParse parseRoot(const string &path)
{
    RootParse result;
    result.separator = detectSeparator(path, string());
    result.foldDotDot = true;
    if (path.empty()) {
        return result;
    }

    if (path.size() >= 4 && path[0] == '\\' && path[1] == '\\'
        && (path[2] == '?' || path[2] == '.') && path[3] == '\\') {
        result.foldDotDot = (path[2] != '?');
        result.separator = '\\';
        if (path[2] == '?' && path.size() >= 7
            && ((path[4] >= 'A' && path[4] <= 'Z') || (path[4] >= 'a' && path[4] <= 'z'))
            && path[5] == ':' && path[6] == '\\') {
            result.root = path.substr(0, 7);
            result.remainder = path.substr(7);
            return result;
        }
        result.root = path.substr(0, 4);
        result.remainder = path.substr(4);
        return result;
    }

    if (path.size() >= 2 && path[0] == '\\' && path[1] == '\\') {
        result.separator = '\\';
        const size_t serverEnd = path.find('\\', 2);
        if (serverEnd == string::npos || serverEnd == 2) {
            result.root = path;
            return result;
        }
        const size_t shareEnd = path.find('\\', serverEnd + 1);
        if (shareEnd == string::npos) {
            result.root = path;
            return result;
        }
        result.root = path.substr(0, shareEnd);
        result.remainder = path.substr(shareEnd + 1);
        return result;
    }

    if (path.size() >= 2 && path[0] == '/' && path[1] == '/') {
        result.separator = '/';
        const size_t serverEnd = path.find('/', 2);
        if (serverEnd == string::npos || serverEnd == 2) {
            result.root = path;
            return result;
        }
        const size_t shareEnd = path.find('/', serverEnd + 1);
        if (shareEnd == string::npos) {
            result.root = path;
            return result;
        }
        result.root = path.substr(0, shareEnd);
        result.remainder = path.substr(shareEnd + 1);
        return result;
    }

    if (path.size() >= 2
        && ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z'))
        && path[1] == ':') {
        if (path.size() >= 3 && isSeparatorChar(path[2])) {
            result.separator = path[2];
            result.root = path.substr(0, 3);
            result.root[2] = result.separator;
            result.remainder = path.substr(3);
        } else {
            result.root = path.substr(0, 2);
            result.remainder = path.substr(2);
            result.separator = detectSeparator(path, result.root);
        }
        return result;
    }

    if (isSeparatorChar(path[0])) {
        result.separator = path[0];
        result.root = string(1, path[0]);
        result.remainder = path.substr(1);
        return result;
    }

    result.separator = detectSeparator(path, string());
    result.remainder = path;
    return result;
}

string rebuildPath(const string &root, char separator, const vector<string> &parts)
{
    if (parts.empty()) {
        return root;
    }
    string result = root;
    const bool driveRelative = root.size() == 2 && root[1] == ':';
    for (size_t i = 0; i < parts.size(); ++i) {
        if (driveRelative && i == 0 && result.size() == 2) {
            result += parts[i];
            continue;
        }
        if (result.empty() || isSeparatorChar(result.back())) {
            result += parts[i];
        } else {
            result += separator;
            result += parts[i];
        }
    }
    return result;
}

string toSeparatorForm(const string &root, const vector<string> &parts, char separator)
{
    string outRoot = root;
    for (size_t i = 0; i < outRoot.size(); ++i) {
        if (isSeparatorChar(outRoot[i])) {
            outRoot[i] = separator;
        }
    }
    return rebuildPath(outRoot, separator, parts);
}

}  // namespace

struct PathPrivate
{
    string raw;
    string root;
    char separator;
    vector<string> parts;
    bool foldDotDot;

    PathPrivate()
        : separator(defaultPlatformSeparator())
        , foldDotDot(true)
    {
    }

    explicit PathPrivate(const string &pathIn, bool posixOnly)
        : raw(pathIn)
        , separator('/')
        , foldDotDot(true)
    {
        if (posixOnly) {
            if (pathIn.empty()) {
                return;
            }
            if (pathIn[0] == '/') {
                root = "/";
                parts = splitPathSkipEmpty(pathIn.substr(1), '/');
            } else {
                parts = splitPathSkipEmpty(pathIn, '/');
            }
            separator = '/';
            return;
        }

        const RootParse parsed = parseRoot(pathIn);
        root = parsed.root;
        separator = parsed.separator;
        foldDotDot = parsed.foldDotDot;
        parts = splitPathSkipEmptyEither(parsed.remainder);
        if (foldDotDot) {
            vector<string> folded;
            for (const string &part : parts) {
                if (part == ".") {
                    continue;
                }
                if (part == "..") {
                    if (!folded.empty() && folded.back() != "..") {
                        folded.pop_back();
                    } else if (root.empty() || (root.size() == 2 && root[1] == ':')) {
                        folded.push_back("..");
                    }
                } else {
                    folded.push_back(part);
                }
            }
            parts.swap(folded);
        }
        raw = rebuildPath(root, separator, parts);
        if (raw.empty() && !pathIn.empty()) {
            raw = ".";
        }
    }

    bool isAbsolute() const
    {
        if (root.empty()) {
            return false;
        }
        if (root.size() == 2 && root[1] == ':') {
            return false;
        }
        return true;
    }

    bool isRoot() const
    {
        if (parts.empty() && !root.empty() && !(root.size() == 2 && root[1] == ':')) {
            return true;
        }
        return false;
    }

    string parentDirString() const
    {
        if (parts.empty()) {
            return root;
        }
        vector<string> parentParts = parts;
        parentParts.pop_back();
        return rebuildPath(root, separator, parentParts);
    }

    string nameString() const
    {
        if (parts.empty()) {
            return string();
        }
        return parts.back();
    }

    string baseNameString() const
    {
        const string n = nameString();
        if (n.empty()) {
            return string();
        }
        const vector<string> l = utils::split(n, ".");
        if (l.empty()) {
            return string();
        }
        if (!n.empty() && n[0] == '.') {
            return string(1, '.') + l.front();
        }
        return l.front();
    }

    string suffixString() const
    {
        const vector<string> l = utils::split(nameString(), ".");
        if (l.size() <= 1) {
            return string();
        }
        return l.back();
    }

    string completeBaseNameString() const
    {
        const string n = nameString();
        vector<string> l = utils::split(n, ".");
        if (l.empty()) {
            return string();
        }
        if (l.size() == 1) {
            if (!n.empty() && n[0] == '.') {
                return string(1, '.') + l.front();
            }
            return l.front();
        }
        l.pop_back();
        return utils::join(l, ".");
    }

    string completeSuffixString() const
    {
        vector<string> l = utils::split(nameString(), ".");
        if (l.size() <= 1) {
            return string();
        }
        l.erase(l.begin());
        return utils::join(l, ".");
    }

    string posixForm() const
    {
        if (root.empty() && parts.empty()) {
            return raw;
        }
        return toSeparatorForm(root, parts, '/');
    }

    string nativeForm() const
    {
        if (root.empty() && parts.empty()) {
            return raw;
        }
#ifdef NG_OS_WIN
        return toSeparatorForm(root, parts, '\\');
#else
        return toSeparatorForm(root, parts, '/');
#endif
    }

    string absoluteForm() const
    {
        if (isAbsolute()) {
            return rebuildPath(root, separator, parts);
        }
#ifdef NG_OS_WIN
        const string relative = nativeForm();
        if (relative.empty()) {
            return string();
        }
        char buf[MAX_PATH];
        const DWORD n = GetFullPathNameA(relative.c_str(), MAX_PATH, buf, nullptr);
        if (n == 0 || n >= MAX_PATH) {
            return string();
        }
        return PathPrivate(string(buf), false).nativeForm();
#else
        const string cwd = PathFs::currentPath();
        if (cwd.empty()) {
            return string();
        }
        const string relative = nativeForm();
        if (relative.empty() || relative == ".") {
            return PathPrivate(cwd, false).nativeForm();
        }
        string joined = cwd;
        if (!isSeparatorChar(joined.back())) {
            joined += '/';
        }
        joined += relative;
        return PathPrivate(joined, false).nativeForm();
#endif
    }

    shared_ptr<PathPrivate> joined(const string &sub) const
    {
        if (!sub.empty() && isSeparatorChar(sub[0])) {
            return make_shared<PathPrivate>(sub, false);
        }
        if (sub.size() >= 2
            && ((sub[0] >= 'A' && sub[0] <= 'Z') || (sub[0] >= 'a' && sub[0] <= 'z'))
            && sub[1] == ':') {
            return make_shared<PathPrivate>(sub, false);
        }
        string joined = rebuildPath(root, separator, parts);
        if (!joined.empty() && !isSeparatorChar(joined.back())
            && !(joined.size() == 2 && joined[1] == ':')) {
            joined += separator;
        }
        joined += sub;
        return make_shared<PathPrivate>(joined, false);
    }

    shared_ptr<PathPrivate> joinedPosix(const string &sub) const
    {
        if (!sub.empty() && sub[0] == '/') {
            return make_shared<PathPrivate>(sub, true);
        }
        string joined = rebuildPath(root, '/', parts);
        if (!joined.empty() && joined.back() != '/') {
            joined += '/';
        }
        joined += sub;
        return make_shared<PathPrivate>(joined, true);
    }
};

const char PosixPath::point = '.';
const char *PosixPath::pointpoint = "..";
const char PosixPath::separator = '/';

PosixPath::PosixPath()
    : d(nullptr)
{
}

PosixPath::PosixPath(shared_ptr<PathPrivate> priv)
    : d(std::move(priv))
{
}

PosixPath::PosixPath(const string &path)
    : d(nullptr)
{
    if (looksLikeWindowsPath(path)) {
        ngWarning() << "PosixPath rejected Windows-style path:" << path;
#if defined(QTNG_STRICT_POSIX_PATH)
        assert(false && "PosixPath only accepts POSIX paths");
#endif
        return;
    }
    d = make_shared<PathPrivate>(path, true);
}

PosixPath::PosixPath(const PosixPath &other) = default;

PosixPath::PosixPath(PosixPath &&other) noexcept
    : d(std::move(other.d))
{
}

PosixPath::~PosixPath() = default;

PosixPath &PosixPath::operator=(const PosixPath &other) = default;

PosixPath &PosixPath::operator=(PosixPath &&other) noexcept
{
    d = std::move(other.d);
    return *this;
}

bool PosixPath::operator==(const PosixPath &other) const
{
    if (!d && !other.d) {
        return true;
    }
    if (!d || !other.d) {
        return false;
    }
    return d->raw == other.d->raw;
}

PosixPath PosixPath::operator/(const string &sub) const
{
    if (isNull()) {
        return PosixPath();
    }
    return PosixPath(d->joinedPosix(sub));
}

PosixPath PosixPath::operator|(const string &sub) const
{
    return *this / sub;
}

bool PosixPath::isNull() const
{
    return !d || d->raw.empty();
}

bool PosixPath::isFile() const
{
    return !isNull() && PathFs::isRegularFile(d->raw);
}

bool PosixPath::isDir() const
{
    return !isNull() && PathFs::isDirectory(d->raw);
}

bool PosixPath::isSymLink() const
{
    return !isNull() && PathFs::isSymlink(d->raw);
}

bool PosixPath::isAbsolute() const
{
    return !isNull() && d->isAbsolute();
}

bool PosixPath::isExecutable() const
{
#ifdef NG_OS_UNIX
    return !isNull() && ::access(d->raw.c_str(), X_OK) == 0;
#else
    return false;
#endif
}

bool PosixPath::isReadable() const
{
#ifdef NG_OS_UNIX
    return !isNull() && ::access(d->raw.c_str(), R_OK) == 0;
#else
    return !isNull() && isFile();
#endif
}

bool PosixPath::isRelative() const
{
    return !isNull() && !isAbsolute();
}

bool PosixPath::isRoot() const
{
    return !isNull() && d->isRoot();
}

bool PosixPath::isWritable() const
{
#ifdef NG_OS_UNIX
    return !isNull() && ::access(d->raw.c_str(), W_OK) == 0;
#else
    return false;
#endif
}

bool PosixPath::exists() const
{
    return !isNull() && PathFs::exists(d->raw);
}

int64_t PosixPath::size() const
{
    if (isNull()) {
        return 0;
    }
    const int64_t s = PathFs::fileSize(d->raw);
    return s < 0 ? 0 : s;
}

string PosixPath::path() const
{
    return d ? d->raw : string();
}

string PosixPath::parentDir() const
{
    return isNull() ? string() : d->parentDirString();
}

PosixPath PosixPath::parentPath() const
{
    if (isNull()) {
        return PosixPath();
    }
    return PosixPath(d->parentDirString());
}

string PosixPath::name() const
{
    return isNull() ? string() : d->nameString();
}

string PosixPath::baseName() const
{
    return isNull() ? string() : d->baseNameString();
}

string PosixPath::suffix() const
{
    return isNull() ? string() : d->suffixString();
}

string PosixPath::completeBaseName() const
{
    return isNull() ? string() : d->completeBaseNameString();
}

string PosixPath::completeSuffix() const
{
    return isNull() ? string() : d->completeSuffixString();
}

string PosixPath::toAbsolute() const
{
    if (isNull()) {
        return string();
    }
    if (d->isAbsolute()) {
        return d->raw;
    }
#ifdef NG_OS_UNIX
    return d->absoluteForm();
#else
    return string();
#endif
}

string PosixPath::relativePath(const string &other) const
{
    return relativePath(PosixPath(other));
}

string PosixPath::relativePath(const PosixPath &other) const
{
    if (isNull() || other.isNull()) {
        return string();
    }
    if (d->root != other.d->root) {
        return string();
    }
    return relativeFromComponents(other.d->parts, d->parts);
}

bool PosixPath::isChildOf(const PosixPath &other) const
{
    if (isNull() || other.isNull()) {
        return false;
    }
    return isProperChildRelative(other.relativePath(*this));
}

bool PosixPath::hasChildOf(const PosixPath &other) const
{
    return other.isChildOf(*this);
}

int64_t PosixPath::createdMsecsSinceEpoch() const
{
    if (isNull() || !exists()) {
        return -1;
    }
    return PathFs::lastWriteTimeMsecs(d->raw);
}

int64_t PosixPath::lastModifiedMsecsSinceEpoch() const
{
    return createdMsecsSinceEpoch();
}

int64_t PosixPath::lastReadMsecsSinceEpoch() const
{
    return createdMsecsSinceEpoch();
}

vector<string> PosixPath::listdir() const
{
    if (isNull() || !isDir()) {
        return vector<string>();
    }
    return PathFs::listDirectory(d->raw);
}

vector<PosixPath> PosixPath::children() const
{
    vector<PosixPath> result;
    for (const string &name : listdir()) {
        result.push_back(*this / name);
    }
    return result;
}

bool PosixPath::mkdir(bool createParents)
{
    if (isNull()) {
        return false;
    }
    if (isDir()) {
        return true;
    }
    if (exists()) {
        return false;
    }
    if (createParents) {
        return PathFs::createDirectories(d->raw);
    }
    return PathFs::createDirectory(d->raw);
}

bool PosixPath::touch()
{
    return false;
}

shared_ptr<FileLike> PosixPath::open(const string &mode) const
{
    if (isNull()) {
        return shared_ptr<FileLike>();
    }
    return FileLike::open(d->raw, mode);
}

string PosixPath::readall(bool *ok) const
{
    shared_ptr<FileLike> f = open("r");
    if (!f) {
        if (ok) {
            *ok = false;
        }
        return string();
    }
    return f->readall(ok);
}

PosixPath PosixPath::cwd()
{
#ifdef NG_OS_UNIX
    const string p = PathFs::currentPath();
    if (p.empty()) {
        return PosixPath();
    }
    return PosixPath(p);
#else
    return PosixPath();
#endif
}

const char Path::point = '.';
const char *Path::pointpoint = "..";

Path::Path()
    : d(nullptr)
{
}

Path::Path(shared_ptr<PathPrivate> priv)
    : d(std::move(priv))
{
}

Path::Path(const string &path)
    : d(make_shared<PathPrivate>(path, false))
{
}

Path::Path(const Path &other) = default;

Path::Path(Path &&other) noexcept
    : d(std::move(other.d))
{
}

Path::~Path() = default;

Path &Path::operator=(const Path &other) = default;

Path &Path::operator=(Path &&other) noexcept
{
    d = std::move(other.d);
    return *this;
}

bool Path::operator==(const Path &other) const
{
    if (!d && !other.d) {
        return true;
    }
    if (!d || !other.d) {
        return false;
    }
    return d->raw == other.d->raw;
}

Path Path::operator/(const string &sub) const
{
    if (isNull()) {
        return Path();
    }
    return Path(d->joined(sub));
}

Path Path::operator|(const string &sub) const
{
    return *this / sub;
}

bool Path::isNull() const
{
    return !d || d->raw.empty();
}

bool Path::isFile() const
{
    return !isNull() && PathFs::isRegularFile(d->nativeForm());
}

bool Path::isDir() const
{
    return !isNull() && PathFs::isDirectory(d->nativeForm());
}

bool Path::isSymLink() const
{
    return !isNull() && PathFs::isSymlink(d->nativeForm());
}

bool Path::isAbsolute() const
{
    return !isNull() && d->isAbsolute();
}

bool Path::isExecutable() const
{
#ifdef NG_OS_UNIX
    return !isNull() && ::access(d->nativeForm().c_str(), X_OK) == 0;
#else
    return false;
#endif
}

bool Path::isReadable() const
{
#ifdef NG_OS_UNIX
    return !isNull() && ::access(d->nativeForm().c_str(), R_OK) == 0;
#else
    return !isNull() && isFile();
#endif
}

bool Path::isRelative() const
{
    return !isNull() && !isAbsolute();
}

bool Path::isRoot() const
{
    return !isNull() && d->isRoot();
}

bool Path::isWritable() const
{
#ifdef NG_OS_UNIX
    return !isNull() && ::access(d->nativeForm().c_str(), W_OK) == 0;
#else
    return false;
#endif
}

bool Path::exists() const
{
    return !isNull() && PathFs::exists(d->nativeForm());
}

int64_t Path::size() const
{
    if (isNull()) {
        return 0;
    }
    const int64_t s = PathFs::fileSize(d->nativeForm());
    return s < 0 ? 0 : s;
}

string Path::path() const
{
    return d ? d->raw : string();
}

string Path::posixPath() const
{
    return isNull() ? string() : d->posixForm();
}

string Path::nativePath() const
{
    return isNull() ? string() : d->nativeForm();
}

char Path::separator() const
{
    if (isNull()) {
        return defaultPlatformSeparator();
    }
    return d->separator;
}

string Path::rootName() const
{
    return isNull() ? string() : d->root;
}

string Path::parentDir() const
{
    return isNull() ? string() : d->parentDirString();
}

Path Path::parentPath() const
{
    if (isNull()) {
        return Path();
    }
    return Path(d->parentDirString());
}

string Path::name() const
{
    return isNull() ? string() : d->nameString();
}

string Path::baseName() const
{
    return isNull() ? string() : d->baseNameString();
}

string Path::suffix() const
{
    return isNull() ? string() : d->suffixString();
}

string Path::completeBaseName() const
{
    return isNull() ? string() : d->completeBaseNameString();
}

string Path::completeSuffix() const
{
    return isNull() ? string() : d->completeSuffixString();
}

string Path::toAbsolute() const
{
    if (isNull()) {
        return string();
    }
    return d->absoluteForm();
}

string Path::relativePath(const string &other) const
{
    return relativePath(Path(other));
}

string Path::relativePath(const Path &other) const
{
    if (isNull() || other.isNull()) {
        return string();
    }
    if (d->root != other.d->root) {
        return string();
    }
    return relativeFromComponents(other.d->parts, d->parts);
}

bool Path::isChildOf(const Path &other) const
{
    if (isNull() || other.isNull()) {
        return false;
    }
    return isProperChildRelative(other.relativePath(*this));
}

bool Path::hasChildOf(const Path &other) const
{
    return other.isChildOf(*this);
}

int64_t Path::createdMsecsSinceEpoch() const
{
    if (isNull() || !exists()) {
        return -1;
    }
    return PathFs::lastWriteTimeMsecs(d->nativeForm());
}

int64_t Path::lastModifiedMsecsSinceEpoch() const
{
    return createdMsecsSinceEpoch();
}

int64_t Path::lastReadMsecsSinceEpoch() const
{
    return createdMsecsSinceEpoch();
}

vector<string> Path::listdir() const
{
    if (isNull() || !isDir()) {
        return vector<string>();
    }
    return PathFs::listDirectory(d->nativeForm());
}

vector<Path> Path::children() const
{
    vector<Path> result;
    for (const string &name : listdir()) {
        result.push_back(*this / name);
    }
    return result;
}

bool Path::mkdir(bool createParents)
{
    if (isNull()) {
        return false;
    }
    if (isDir()) {
        return true;
    }
    if (exists()) {
        return false;
    }
    const string native = d->nativeForm();
    if (createParents) {
        return PathFs::createDirectories(native);
    }
    return PathFs::createDirectory(native);
}

bool Path::touch()
{
    return false;
}

shared_ptr<FileLike> Path::open(const string &mode) const
{
    if (isNull()) {
        return shared_ptr<FileLike>();
    }
    return FileLike::open(d->nativeForm(), mode);
}

string Path::readall(bool *ok) const
{
    shared_ptr<FileLike> f = open("r");
    if (!f) {
        if (ok) {
            *ok = false;
        }
        return string();
    }
    return f->readall(ok);
}

Path Path::cwd()
{
    const string p = PathFs::currentPath();
    if (p.empty()) {
        return Path();
    }
    return Path(p);
}

namespace {

string makeSafePath(const string &subPath)
{
    const vector<string> parts = splitPathSkipEmpty(subPath, '/');
    vector<string> result;
    for (const string &part : parts) {
        if (part == ".") {
            continue;
        } else if (part == "..") {
            if (!result.empty()) {
                result.pop_back();
            }
        } else {
            result.push_back(part);
        }
    }
    return utils::join(result, "/");
}

}  // namespace

pair<string, string> safeJoinPath(const string &parentDir, const string &subPath)
{
    const string safeSubPath = makeSafePath(subPath);
    string joined = parentDir;
    if (!joined.empty() && joined.back() == PosixPath::separator) {
        joined += safeSubPath;
    } else {
        joined += PosixPath::separator + safeSubPath;
    }
    return make_pair(joined, safeSubPath);
}

QTNG_NAMESPACE_END