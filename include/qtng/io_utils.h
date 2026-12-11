#ifndef QTNG_IO_UTILS_H
#define QTNG_IO_UTILS_H

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "qtng/utils/platform.h"

#include "qtng/config.h"
QTNG_NAMESPACE_BEGIN

class FileLike
{
public:
    virtual ~FileLike();
    // Contracts shared by every FileLike implementation:
    //
    // read(data, size):
    //   * returns the number of bytes actually read, in [0, size];
    //   * returns 0 only on a clean EOF (no more data will ever arrive);
    //   * returns a negative value on error (e.g. a decompression failure);
    //   * a short read (0 < n < size) is allowed and simply means "no more
    //     data is available right now" -- callers must loop.
    //   Implementations must never return more than `size`.
    //
    // write(data, size):
    //   * must write the whole buffer: it returns `size` on success and a
    //     negative value on error. A positive short write is not supported:
    //     callers (e.g. sendfile()) treat it as an error.
    //
    // All streams are binary; none of the functions throw.
    virtual std::int32_t read(char *data, std::int32_t size) = 0;
    virtual std::int32_t write(const char *data, std::int32_t size) = 0;
    virtual void close() = 0;
    virtual std::int64_t size() = 0;
    virtual std::string readall(bool *ok);
public:
    std::string read(std::int32_t size);
    std::int32_t write(const std::string &data);
public:
    static std::shared_ptr<FileLike> open(const std::string &filepath, const std::string &mode = std::string());
    static std::shared_ptr<FileLike> bytes(const char *data, size_t size);
    inline static std::shared_ptr<FileLike> bytes(const std::string &data)
    {
        return bytes(data.data(), data.size());
    }
    static std::shared_ptr<FileLike> bytes(std::string *data);
};

class BytesIOPrivate;
class BytesIO : public FileLike
{
public:
    BytesIO(const char *buf, size_t size, BufferOwnership ownership = BufferOwnership::Copy, std::int32_t pos = 0);
    BytesIO(const std::string &buf, BufferOwnership ownership = BufferOwnership::Copy, std::int32_t pos = 0);
    BytesIO(std::string *buf, BufferOwnership ownership = BufferOwnership::Borrow, std::int32_t pos = 0);
    BytesIO();
    virtual ~BytesIO() override;
    virtual std::int32_t read(char *data, std::int32_t size) override;
    virtual std::int32_t write(const char *data, std::int32_t size) override;
    virtual void close() override;
    virtual std::int64_t size() override;
    virtual std::string readall(bool *ok) override;
    std::string data();
private:
    BytesIOPrivate * const d_ptr;
    NG_DECLARE_PRIVATE(BytesIO)
    NG_DISABLE_COPY_MOVE(BytesIO)
};

bool sendfile(std::shared_ptr<FileLike> inputFile, std::shared_ptr<FileLike> outputFile, std::int64_t bytesToCopy = -1,
              int suitableBlockSize = 1024 * 8);

class PipePrivate;
class Pipe : public std::enable_shared_from_this<Pipe>
{
public:
    explicit Pipe(std::int32_t maxBufferSize = 1024 * 64);
public:
    void setDebugLevel(std::int8_t debugLevel);
    void setReadyReadCallback(std::function<void()> callback);
    void setBytesWrittenCallback(std::function<void(std::int64_t)> callback);
    std::shared_ptr<FileLike> fileToRead(bool takePipe = false);
    std::shared_ptr<FileLike> fileToWrite(bool takePipe = false);
private:
    // Intentional: copyable. Copies share PipePrivate via shared_ptr (multiplex hub).
    // 有意可拷贝：拷贝通过 shared_ptr 共享 PipePrivate（多路复用中枢）。
    const std::shared_ptr<PipePrivate> d;
};

class PathPrivate;
class Path;
class PosixPath
{
public:
    PosixPath();
    PosixPath(const std::string &path);
    PosixPath(const PosixPath &other);
    PosixPath(PosixPath &&other) noexcept;
    ~PosixPath();
    PosixPath &operator=(const PosixPath &other);
    PosixPath &operator=(PosixPath &&other) noexcept;
    bool operator==(const PosixPath &other) const;
    inline bool operator!=(const PosixPath &other) const { return !(*this == other); }
public:
    PosixPath operator/(const std::string &path) const;
    PosixPath operator|(const std::string &path) const;
public:
    bool isNull() const;

    bool isFile() const;
    bool isDir() const;
    bool isSymLink() const;
    bool isAbsolute() const;
    bool isExecutable() const;
    bool isReadable() const;
    bool isRelative() const;
    bool isRoot() const;
    bool isWritable() const;
    bool exists() const;
    std::int64_t size() const;

    std::string path() const;
    std::string parentDir() const;
    PosixPath parentPath() const;
    std::string name() const;
    std::string baseName() const;
    std::string suffix() const;
    std::string completeBaseName() const;
    std::string completeSuffix() const;
    std::string toAbsolute() const;
    std::string relativePath(const std::string &other) const;
    std::string relativePath(const PosixPath &other) const;
    bool isChildOf(const PosixPath &other) const;
    bool hasChildOf(const PosixPath &other) const;

    std::int64_t createdMsecsSinceEpoch() const;
    std::int64_t lastModifiedMsecsSinceEpoch() const;
    std::int64_t lastReadMsecsSinceEpoch() const;

    std::vector<std::string> listdir() const;
    std::vector<PosixPath> children() const;

    bool mkdir(bool createParents = false);
    bool touch();
    std::shared_ptr<FileLike> open(const std::string &mode = std::string()) const;
    std::string readall(bool *ok) const;

    static PosixPath cwd();
    static const char point;
    static const char *pointpoint;
    static const char separator;
private:
    friend class Path;
    explicit PosixPath(std::shared_ptr<PathPrivate> d);
    std::shared_ptr<PathPrivate> d;
};

class Path
{
public:
    Path();
    Path(const std::string &path);
    Path(const Path &other);
    Path(Path &&other) noexcept;
    ~Path();
    Path &operator=(const Path &other);
    Path &operator=(Path &&other) noexcept;
    bool operator==(const Path &other) const;
    inline bool operator!=(const Path &other) const { return !(*this == other); }
public:
    Path operator/(const std::string &path) const;
    Path operator|(const std::string &path) const;
public:
    bool isNull() const;

    bool isFile() const;
    bool isDir() const;
    bool isSymLink() const;
    bool isAbsolute() const;
    bool isExecutable() const;
    bool isReadable() const;
    bool isRelative() const;
    bool isRoot() const;
    bool isWritable() const;
    bool exists() const;
    std::int64_t size() const;

    std::string path() const;
    std::string posixPath() const;
    std::string nativePath() const;
    char separator() const;
    std::string rootName() const;
    std::string parentDir() const;
    Path parentPath() const;
    std::string name() const;
    std::string baseName() const;
    std::string suffix() const;
    std::string completeBaseName() const;
    std::string completeSuffix() const;
    std::string toAbsolute() const;
    std::string relativePath(const std::string &other) const;
    std::string relativePath(const Path &other) const;
    bool isChildOf(const Path &other) const;
    bool hasChildOf(const Path &other) const;

    std::int64_t createdMsecsSinceEpoch() const;
    std::int64_t lastModifiedMsecsSinceEpoch() const;
    std::int64_t lastReadMsecsSinceEpoch() const;

    std::vector<std::string> listdir() const;
    std::vector<Path> children() const;

    bool mkdir(bool createParents = false);
    bool touch();
    std::shared_ptr<FileLike> open(const std::string &mode = std::string()) const;
    std::string readall(bool *ok) const;

    static Path cwd();
    static const char point;
    static const char *pointpoint;
private:
    explicit Path(std::shared_ptr<PathPrivate> d);
    std::shared_ptr<PathPrivate> d;
};

std::pair<std::string, std::string> safeJoinPath(const std::string &parentDir, const std::string &subPath);

QTNG_NAMESPACE_END
#endif  // QTNG_IO_UTILS_H
