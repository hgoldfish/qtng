#ifndef QTNG_QT_ZSTD_H
#define QTNG_QT_ZSTD_H

#include <QtCore/qbytearray.h>
#include "io_utils.h"

QTNETWORKNG_NAMESPACE_BEGIN

class ZstdFilePrivate;
class ZstdFile : public FileLike
{
public:
    enum IOMode
    {
        Decompress = 0, Compress = 1
    };
public:
    ZstdFile(QSharedPointer<FileLike> backend, IOMode mode, int level = -1);
    virtual ~ZstdFile() override;
public:
    virtual qint32 read(char *data, qint32 size) override;
    virtual qint32 write(const char *data, qint32 size) override;
    virtual void close() override;
    virtual qint64 size() override { return -1; }
public:
    void abort();
public:
    qint64 processedBytes() const;
private:
    ZstdFilePrivate * const d_ptr;
    Q_DECLARE_PRIVATE(ZstdFile);
    Q_DISABLE_COPY(ZstdFile)
    ZstdFile(ZstdFile &&) = delete;
    ZstdFile &operator=(ZstdFile &&) = delete;
};

bool qZstdCompress(QSharedPointer<FileLike> input, QSharedPointer<FileLike> output, int level = -1, int blockSize = 1024 * 8);
bool qZstdDecompress(QSharedPointer<FileLike> input, QSharedPointer<FileLike> output, int blockSize = 1024 * 8);

QTNETWORKNG_NAMESPACE_END

#endif  // QTNG_QT_ZSTD_H
