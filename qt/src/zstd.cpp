#include "bridge/core_access.h"
#include "bridge/io_bridge.h"
#include "zstd.h"

using namespace std;
using namespace QTNETWORKNG_NAMESPACE;
using namespace qtng_bridge;

namespace QTNETWORKNG_NAMESPACE {

class ZstdFilePrivate
{
public:
    shared_ptr<QTNG_NAMESPACE::ZstdFile> core;
};

ZstdFile::ZstdFile(QSharedPointer<FileLike> backend, IOMode mode, int level)
    : d_ptr(new ZstdFilePrivate)
{
    Q_D(ZstdFile);
    d->core = make_shared<QTNG_NAMESPACE::ZstdFile>(toCoreFileLike(backend),
                                               static_cast<QTNG_NAMESPACE::ZstdFile::IOMode>(mode), level);
}

ZstdFile::~ZstdFile()
{
    delete d_ptr;
}

qint32 ZstdFile::read(char *data, qint32 size)
{
    Q_D(ZstdFile);
    return d->core->read(data, size);
}

qint32 ZstdFile::write(const char *data, qint32 size)
{
    Q_D(ZstdFile);
    return d->core->write(data, size);
}

void ZstdFile::close()
{
    Q_D(ZstdFile);
    d->core->close();
}

void ZstdFile::abort()
{
    Q_D(ZstdFile);
    d->core->abort();
}

qint64 ZstdFile::processedBytes() const
{
    Q_D(const ZstdFile);
    return d->core->processedBytes();
}

bool qZstdCompress(QSharedPointer<FileLike> input, QSharedPointer<FileLike> output, int level, int blockSize)
{
    return QTNG_NAMESPACE::qZstdCompress(toCoreFileLike(input), toCoreFileLike(output), level, blockSize);
}

bool qZstdDecompress(QSharedPointer<FileLike> input, QSharedPointer<FileLike> output, int blockSize)
{
    return QTNG_NAMESPACE::qZstdDecompress(toCoreFileLike(input), toCoreFileLike(output), blockSize);
}

}  // namespace QTNETWORKNG_NAMESPACE
