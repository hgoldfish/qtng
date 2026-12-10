#include <algorithm>
#include <cstring>
#include <memory>
#include <string>

#include "qtng/zstd.h"
#include "qtng/utils/logging.h"

extern "C" {
#include <zstd.h>
}

using namespace std;

NG_LOGGER("qtng.zstd");

QTNG_NAMESPACE_BEGIN

class ZstdFilePrivate
{
public:
    ZstdFilePrivate(shared_ptr<FileLike> backend, ZstdFile::IOMode mode, int level)
        : backend(backend)
        , mode(mode)
        , processedBytes(0)
        , level(level < 0 ? ZSTD_CLEVEL_DEFAULT : min(level, ZSTD_maxCLevel()))
        , cstream(nullptr)
        , dstream(nullptr)
        , hasError(false)
        , inited(false)
        , eof(false)
        , frameComplete(false)
        , finished(false)
        , aborted(false)
        , readOffset(0)
    {
    }
public:
    bool initCStream();
    bool initDStream();
public:
    shared_ptr<FileLike> backend;
    ZstdFile::IOMode mode;
    int64_t processedBytes;
    string buf;
    int level;
    ZSTD_CStream *cstream;
    ZSTD_DStream *dstream;
    bool hasError;
    bool inited;
    bool eof;
    bool frameComplete;
    bool finished;
    bool aborted;
    size_t readOffset;
};

bool ZstdFilePrivate::initCStream()
{
    if (cstream) {
        ZSTD_freeCStream(cstream);
    }
    cstream = ZSTD_createCStream();
    if (!cstream) {
        return false;
    }
    size_t ret = ZSTD_initCStream(cstream, level);
    inited = !ZSTD_isError(ret);
    return inited;
}

bool ZstdFilePrivate::initDStream()
{
    if (!dstream) {
        dstream = ZSTD_createDStream();
        if (!dstream) {
            return false;
        }
    }
    size_t ret = ZSTD_initDStream(dstream);
    inited = !ZSTD_isError(ret);
    return inited;
}

ZstdFile::ZstdFile(shared_ptr<FileLike> backend, ZstdFile::IOMode mode, int level)
    : d_ptr(new ZstdFilePrivate(backend, mode, level))
{
    if (mode == ZstdFile::Compress) {
        d_ptr->initCStream();
    } else {
        d_ptr->initDStream();
    }
}

ZstdFile::~ZstdFile()
{
    NG_D(ZstdFile);
    close();
    if (d->cstream) {
        ZSTD_freeCStream(d->cstream);
    }
    if (d->dstream) {
        ZSTD_freeDStream(d->dstream);
    }
    delete d_ptr;
}

int32_t ZstdFile::read(char *data, int32_t size)
{
    NG_D(ZstdFile);
    if (d->hasError || !d->inited || d->mode != Decompress) {
        return -1;
    }
    const int InputBufferSize = 1024 * 8;
    const size_t OutputBufferSize = ZSTD_DStreamOutSize();
    string inBuf(InputBufferSize, '\0');
    string outBuf(OutputBufferSize, '\0');

    const size_t target = static_cast<size_t>(size);
    while (d->buf.size() - d->readOffset < target && !d->eof) {
        if (d->readOffset > 0) {
            d->buf.erase(0, d->readOffset);
            d->readOffset = 0;
        }
        int32_t readBytes = d->backend->read(&inBuf[0], static_cast<int32_t>(inBuf.size()));
        if (readBytes <= 0) {
            if (d->frameComplete) {
                d->eof = true;
            }
            if (d->buf.empty()) {
                return d->eof ? 0 : -1;
            }
            break;
        }
        d->processedBytes += readBytes;
        ZSTD_inBuffer in = { inBuf.data(), static_cast<size_t>(readBytes), 0 };
        while (true) {
            ZSTD_outBuffer out = { &outBuf[0], outBuf.size(), 0 };
            size_t ret = ZSTD_decompressStream(d->dstream, &out, &in);
            if (ZSTD_isError(ret)) {
                ngWarning() << "zstd report decompression error:" << ZSTD_getErrorName(ret);
                d->hasError = true;
                return -1;
            }
            if (out.pos > 0) {
                d->buf.append(outBuf.data(), out.pos);
            }
            if (ret == 0) {
                if (in.pos < in.size) {
                    if (!d->initDStream()) {
                        return -1;
                    }
                    continue;
                }
                d->frameComplete = true;
                break;
            }
            d->frameComplete = false;
            if (out.pos < out.size) {
                break;
            }
        }
    }
    if (d->buf.size() - d->readOffset == 0) {
        if (d->eof) {
            return 0;
        }
        return -1;
    }
    const int32_t bytesToRead = static_cast<int32_t>(min(target, d->buf.size() - d->readOffset));
    memcpy(data, d->buf.data() + d->readOffset, static_cast<size_t>(bytesToRead));
    d->readOffset += static_cast<size_t>(bytesToRead);
    return bytesToRead;
}

int32_t ZstdFile::write(const char *data, int32_t size)
{
    NG_D(ZstdFile);
    if (d->hasError || !d->inited || d->mode != Compress) {
        return -1;
    }
    const size_t OutputBufferSize = ZSTD_CStreamOutSize();
    string outBuf(OutputBufferSize, '\0');

    ZSTD_inBuffer in = { data, static_cast<size_t>(size), 0 };
    while (true) {
        ZSTD_outBuffer out = { &outBuf[0], outBuf.size(), 0 };
        size_t ret = ZSTD_compressStream2(d->cstream, &out, &in, ZSTD_e_continue);
        if (ZSTD_isError(ret)) {
            ngWarning() << "zstd report compression error:" << ZSTD_getErrorName(ret);
            d->hasError = true;
            return -1;
        }
        if (out.pos > 0) {
            d->buf.append(outBuf.data(), out.pos);
        }
        if (in.pos == in.size && out.pos < out.size) {
            break;
        }
    }
    if (d->buf.empty()) {
        return size;
    }

    int32_t bytesWritten = d->backend->write(d->buf);
    d->processedBytes += bytesWritten;
    bool success = (static_cast<size_t>(bytesWritten) == d->buf.size());
    d->buf.clear();
    return success ? size : -1;
}

void ZstdFile::close()
{
    NG_D(ZstdFile);
    if (d->aborted || d->finished || !d->inited || d->mode != Compress) {
        return;
    }
    const size_t OutputBufferSize = ZSTD_CStreamOutSize();
    string outBuf(OutputBufferSize, '\0');
    ZSTD_inBuffer in = { nullptr, 0, 0 };
    size_t ret = 0;
    do {
        ZSTD_outBuffer out = { &outBuf[0], outBuf.size(), 0 };
        ret = ZSTD_compressStream2(d->cstream, &out, &in, ZSTD_e_end);
        if (ZSTD_isError(ret)) {
            ngWarning() << "zstd report compression error:" << ZSTD_getErrorName(ret);
            d->hasError = true;
            return;
        }
        if (out.pos > 0) {
            d->buf.append(outBuf.data(), out.pos);
        }
        if (d->buf.empty()) {
            continue;
        }
        int32_t bytesWritten = d->backend->write(d->buf);
        d->processedBytes += bytesWritten;
        bool success = (static_cast<size_t>(bytesWritten) == d->buf.size());
        d->buf.clear();
        if (!success) {
            d->hasError = true;
            return;
        }
    } while (ret != 0);
    d->finished = true;
}

void ZstdFile::abort()
{
    NG_D(ZstdFile);
    d->aborted = true;
}

int64_t ZstdFile::processedBytes() const
{
    NG_D(const ZstdFile);
    return d->processedBytes;
}

bool qZstdCompress(shared_ptr<FileLike> input, shared_ptr<FileLike> output, int level, int blockSize)
{
    if (!input || !output) {
        return false;
    }
    shared_ptr<ZstdFile> zstd = make_shared<ZstdFile>(output, ZstdFile::Compress, level);
    bool success = sendfile(input, zstd, input->size(), blockSize);
    if (!success) {
        zstd->abort();
    }
    return success;
}

bool qZstdDecompress(shared_ptr<FileLike> input, shared_ptr<FileLike> output, int blockSize)
{
    if (!input || !output) {
        return false;
    }
    shared_ptr<ZstdFile> zstd = make_shared<ZstdFile>(input, ZstdFile::Decompress);
    return sendfile(zstd, output, zstd->size(), blockSize);
}

QTNG_NAMESPACE_END
