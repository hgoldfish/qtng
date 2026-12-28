#ifndef QTNG_STP_H
#define QTNG_STP_H

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "qtng/socket.h"
#include "qtng/udp.h"
#include "qtng/utils/platform.h"

#include "qtng/config.h"
QTNG_NAMESPACE_BEGIN

struct StpPacketHeader
{
    std::function<std::string()> encode;
    std::function<std::int32_t(const char *data, std::int32_t size)> prefixLength;
};

class StpStreamPrivate;
class StpStream
{
public:
    explicit StpStream(std::shared_ptr<DatagramLink> link);
    virtual ~StpStream();
public:
    std::shared_ptr<DatagramLink> link() const;

    void setPacketSize(std::uint32_t bytes);
    std::uint32_t packetSize() const;
    std::uint32_t payloadSizeHint() const;
    void setTimeout(int milliseconds);
    int timeout() const;
    void setPacketHeader(const StpPacketHeader &header);
    StpPacketHeader packetHeader() const;

    Socket::SocketError error() const;
    std::string errorString() const;
    bool isValid() const;
    Socket::SocketState state() const;

    void close();
    void abort();

    std::int32_t peek(char *data, std::int32_t size);
    std::int32_t recv(char *data, std::int32_t size);
    std::int32_t recvall(char *data, std::int32_t size);
    std::int32_t send(const char *data, std::int32_t size);
    std::int32_t sendall(const char *data, std::int32_t size);
    std::string recv(std::int32_t size);
    std::string recvall(std::int32_t size);
    std::int32_t send(const std::string &data);
    std::int32_t sendall(const std::string &data);

private:
    StpStreamPrivate * const d_ptr;
    NG_DECLARE_PRIVATE(StpStream)
    NG_DISABLE_COPY_MOVE(StpStream)
};

QTNG_NAMESPACE_END
#endif  // QTNG_STP_H
