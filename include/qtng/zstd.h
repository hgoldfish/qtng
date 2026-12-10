#ifndef QTNG_ZSTD_H
#define QTNG_ZSTD_H

#include <cstdint>
#include <memory>

#include "qtng/io_utils.h"
#include "qtng/utils/platform.h"

#include "qtng/config.h"
QTNG_NAMESPACE_BEGIN

class ZstdFilePrivate;
class ZstdFile : public FileLike
{
public:
    enum IOMode
    {
        Decompress = 0, Compress = 1
    };
public:
    ZstdFile(std::shared_ptr<FileLike> backend, IOMode mode, int level = -1);
    virtual ~ZstdFile() override;
public:
    virtual std::int32_t read(char *data, std::int32_t size) override;
    virtual std::int32_t write(const char *data, std::int32_t size) override;
    virtual void close() override;
    virtual std::int64_t size() override { return -1; }
public:
    void abort();
public:
    std::int64_t processedBytes() const;
private:
    ZstdFilePrivate * const d_ptr;
    NG_DECLARE_PRIVATE(ZstdFile);
    NG_DISABLE_COPY_MOVE(ZstdFile)
};

bool qZstdCompress(std::shared_ptr<FileLike> input, std::shared_ptr<FileLike> output, int level = -1, int blockSize = 1024 * 8);
bool qZstdDecompress(std::shared_ptr<FileLike> input, std::shared_ptr<FileLike> output, int blockSize = 1024 * 8);

QTNG_NAMESPACE_END
#endif  // QTNG_ZSTD_H
