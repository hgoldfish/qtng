#ifndef QTNG_UDP_H
#define QTNG_UDP_H

#include <cstdint>
#include <string>
#include <vector>

#include "qtng/socket.h"

#include "qtng/config.h"
QTNG_NAMESPACE_BEGIN

// Opaque peer identity for a datagram transport. Not tied to IP/port —
// ICMP / multipath / custom links may use any non-empty key string.
class DatagramPath
{
public:
    DatagramPath();
    explicit DatagramPath(const std::string &key);

    std::string key() const;
    bool isNull() const;

    bool operator==(const DatagramPath &other) const;
    bool operator!=(const DatagramPath &other) const { return !(*this == other); }
    bool operator<(const DatagramPath &other) const;
private:
    std::string m_key;
};

class DatagramLink
{
public:
    virtual ~DatagramLink();
    virtual std::int32_t recvfrom(char *data, std::int32_t size, DatagramPath *who) = 0;
    // Return size if the datagram was queued or intentionally dropped.
    // 0, a short write, or any other negative value is a hard failure: KcpStream
    // closes the session. UDP-style drop-on-full must still return size.
    // WouldBlock means nothing was sent and the link has no room right now;
    // KcpStream keeps the segments and retries on its next flush without
    // counting a retransmission. Only return it to a KcpStream; other streams
    // treat it as a hard failure.
    static const std::int32_t WouldBlock = -2;
    virtual std::int32_t sendto(const char *data, std::int32_t size, const DatagramPath &who) = 0;

    // Batch receive, mirroring Socket's: returns the number of bytes handled,
    // not the number of datagrams. The caller sizes and fills *datagrams
    // (buffer in data, capacity in len); see Datagram in socket.h.
    //
    // KcpStream drains several datagrams per call. Datagram only holds
    // addr/port, so a link whose DatagramPath key is opaque (not convertible to
    // HostAddress + port) cannot report the peer identity here; KcpStream then
    // keeps the path recorded at connect() time. A link that needs per-datagram
    // peer identity with KcpStream must carry address-shaped paths.
    //
    // The default implementation reads exactly one datagram through the
    // single-datagram recvfrom(), which may block until one is available; a
    // looping default would stall mid-batch. Links that can do better
    // (UdpDatagramLink backed by Socket) override it to reach recvmmsg.
    virtual std::int32_t recvfrom(std::vector<Datagram> *datagrams);

    virtual void close() = 0;
    virtual void abort() = 0;
    virtual bool isValid() const = 0;
    virtual Socket::SocketError error() const;
    virtual std::string errorString() const;
};

QTNG_NAMESPACE_END
#endif  // QTNG_UDP_H
