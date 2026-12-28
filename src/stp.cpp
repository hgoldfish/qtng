#include "qtng/stp.h"
#include "qtng/private/stp_p.h"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "qtng/coroutine.h"
#include "qtng/coroutine_utils.h"
#include "qtng/utils/datetime.h"
#include "qtng/utils/string_utils.h"

using namespace std;

QTNG_NAMESPACE_BEGIN

namespace {

constexpr std::int32_t kRecvBufferSize = static_cast<std::int32_t>(stp::kMaxPacketSize) + 1;

inline std::uint64_t currentMs()
{
    return static_cast<std::uint64_t>(utils::DateTime::currentMSecsSinceEpoch());
}

std::string makePrefix(const StpPacketHeader &header)
{
    if (!header.encode) {
        return std::string();
    }
    return header.encode();
}

}  // namespace

class StpStreamPrivate
{
public:
    explicit StpStreamPrivate(std::shared_ptr<DatagramLink> link);
    ~StpStreamPrivate();

    Socket::SocketError getError() const;
    std::string getErrorString() const;
    bool isValid() const;
    int32_t rawSend(const char *data, int32_t size);

    int32_t send(const char *data, int32_t size, bool all);
    int32_t recv(char *data, int32_t size, bool all);
    std::string readString(int32_t size, bool all);
    int32_t peek(char *data, int32_t size);

    void abort();
    void close(bool force);
    void closeGracefully();
    void doReceive();
    void doUpdate();

    bool isActive() const;
    void setError(Socket::SocketError code, const char *message);
    void handleDatagram(const char *data, std::int32_t len);
    bool queueFinPacket();
    bool sendAckPacket();
    bool sendWireBytes(const std::string &wire);
    void appendUnacked(std::uint32_t seq, const std::string &wire);
    void noteRecent(std::uint32_t seq);
    void processData(std::uint32_t seq, const char *payload, std::int32_t len);
    void processFin(std::uint32_t seq);
    void drainInOrder();

    struct Unacked
    {
        std::string wire;
        std::uint64_t lastSentMs;
    };

    std::shared_ptr<DatagramLink> link;
    CoroutineGroup *operations;
    std::string errorString;
    Socket::SocketState state;
    Socket::SocketError error;

    std::uint32_t packetSize;
    int timeoutMs;
    StpPacketHeader packetHeader;

    std::uint32_t nextSeq;
    std::map<std::uint32_t, Unacked> unacked;

    std::uint32_t recvNext;
    utils::ByteBuffer receivingBuffer;
    std::map<std::uint32_t, std::string> outOfOrder;
    bool haveFin;
    std::uint32_t finSeq;
    bool finReceived;
    bool finQueued;
    bool resetReceived;

    std::deque<std::uint32_t> recentSns;

    Event receivingQueueNotEmpty;
    Event updateWake;
};

StpStreamPrivate::StpStreamPrivate(std::shared_ptr<DatagramLink> link)
    : link(std::move(link))
    , operations(new CoroutineGroup)
    , state(this->link ? Socket::ConnectedState : Socket::UnconnectedState)
    , error(Socket::NoError)
    , packetSize(stp::kDefaultPacketSize)
    , timeoutMs(stp::kDefaultTimeoutMs)
    , nextSeq(1)
    , recvNext(1)
    , haveFin(false)
    , finSeq(0)
    , finReceived(false)
    , finQueued(false)
    , resetReceived(false)
{
    receivingQueueNotEmpty.clear();
    updateWake.clear();
    if (this->link) {
        operations->spawnWithName("receiving", [this] { doReceive(); }, true);
        operations->spawnWithName("update", [this] { doUpdate(); }, true);
    }
}

StpStreamPrivate::~StpStreamPrivate()
{
    close(true);
    delete operations;
}

Socket::SocketError StpStreamPrivate::getError() const
{
    if (error != Socket::NoError) {
        return error;
    }
    return link ? link->error() : Socket::SocketAccessError;
}

std::string StpStreamPrivate::getErrorString() const
{
    if (!errorString.empty()) {
        return errorString;
    }
    return link ? link->errorString() : std::string();
}

bool StpStreamPrivate::isValid() const
{
    return state == Socket::ConnectedState && link;
}

bool StpStreamPrivate::isActive() const
{
    return state == Socket::ConnectedState || state == Socket::ClosingState;
}

void StpStreamPrivate::setError(Socket::SocketError code, const char *message)
{
    if (error == Socket::NoError) {
        error = code;
        errorString = message;
    }
}

int32_t StpStreamPrivate::rawSend(const char *data, int32_t size)
{
    if (!link) {
        return -1;
    }
    return link->sendto(data, size, DatagramPath());
}

void StpStreamPrivate::abort()
{
    if (isActive() && !resetReceived) {
        const std::string wire = makePrefix(packetHeader) + stp::encodePacket(stp::TypeRst, 0, nullptr, 0);
        if (wire.size() <= packetSize) {
            rawSend(wire.data(), static_cast<int32_t>(wire.size()));
        }
    }
    close(true);
}

void StpStreamPrivate::appendUnacked(std::uint32_t seq, const std::string &wire)
{
    Unacked u;
    u.wire = wire;
    u.lastSentMs = currentMs();
    unacked[seq] = std::move(u);
    updateWake.set();
}

bool StpStreamPrivate::sendWireBytes(const std::string &wire)
{
    const int32_t size = static_cast<int32_t>(wire.size());
    if (rawSend(wire.data(), size) != size) {
        setError(Socket::SocketResourceError, "StpStream can not send packet.");
        return false;
    }
    return true;
}

bool StpStreamPrivate::queueFinPacket()
{
    if (finQueued) {
        return true;
    }
    const std::string prefix = makePrefix(packetHeader);
    if (prefix.size() + stp::kHeaderSize > packetSize) {
        setError(Socket::DatagramTooLargeError, "StpStream packet header exceeds packet size.");
        return false;
    }
    const std::uint32_t seq = nextSeq++;
    const std::string wire = prefix + stp::encodePacket(stp::TypeFin, seq, nullptr, 0);
    if (!sendWireBytes(wire)) {
        return false;
    }
    finQueued = true;
    appendUnacked(seq, wire);
    return true;
}

bool StpStreamPrivate::sendAckPacket()
{
    const std::string prefix = makePrefix(packetHeader);
    const std::vector<std::uint32_t> sns(recentSns.begin(), recentSns.end());
    const std::string wire = prefix + stp::encodeAck(sns);
    if (wire.size() > packetSize) {
        setError(Socket::DatagramTooLargeError, "StpStream ACK exceeds packet size.");
        return false;
    }
    return sendWireBytes(wire);
}

void StpStreamPrivate::closeGracefully()
{
    if (!isActive()) {
        return;
    }
    state = Socket::ClosingState;
    if (!finQueued && !queueFinPacket()) {
        return;
    }
    const std::int64_t waitMs =
            max<std::int64_t>(500, min<std::int64_t>(3000, static_cast<std::int64_t>(timeoutMs) * 10));
    const std::uint64_t deadline = currentMs() + static_cast<std::uint64_t>(waitMs);
    while (!unacked.empty() && state == Socket::ClosingState) {
        const std::uint64_t now = currentMs();
        if (now >= deadline) {
            break;
        }
        updateWake.set();
        const std::uint64_t remaining = deadline - now;
        const std::uint32_t slice = static_cast<std::uint32_t>(min<std::uint64_t>(10, remaining));
        Coroutine::msleep(slice == 0 ? 1 : slice);
    }
}

void StpStreamPrivate::close(bool force)
{
    if (!force) {
        closeGracefully();
    }
    state = Socket::UnconnectedState;
    operations->killall();
    unacked.clear();
    receivingQueueNotEmpty.set();
    updateWake.set();
}

int32_t StpStreamPrivate::send(const char *data, int32_t size, bool all)
{
    if (!data || size <= 0) {
        return -1;
    }
    if (state != Socket::ConnectedState) {
        setError(Socket::SocketAccessError, "StpStream is not connected.");
        return -1;
    }
    int32_t count = 0;
    while (count < size) {
        const std::string prefix = makePrefix(packetHeader);
        const std::int32_t room = static_cast<std::int32_t>(packetSize)
                - static_cast<std::int32_t>(prefix.size()) - stp::kHeaderSize;
        if (room <= 0) {
            setError(Socket::DatagramTooLargeError, "StpStream packet header exceeds packet size.");
            return count > 0 ? count : -1;
        }
        const int32_t chunk = min<int32_t>(room, size - count);
        const std::uint32_t seq = nextSeq++;
        const std::string wire = prefix + stp::encodePacket(stp::TypeData, seq, data + count, chunk);
        if (!sendWireBytes(wire)) {
            close(true);
            return count > 0 ? count : -1;
        }
        appendUnacked(seq, wire);
        count += chunk;
        if (!all) {
            break;
        }
    }
    return count;
}

int32_t StpStreamPrivate::recv(char *data, int32_t size, bool all)
{
    while (true) {
        if (finReceived && receivingBuffer.empty()) {
            return 0;
        }
        if (state != Socket::ConnectedState && !(finReceived && !receivingBuffer.empty())) {
            setError(Socket::SocketAccessError,
                     state == Socket::ClosingState ? "StpStream is closing." : "StpStream is not connected.");
            return -1;
        }
        if (size < 0) {
            return -1;
        }
        if (size == 0) {
            return 0;
        }
        if (!data) {
            return -1;
        }
        const std::size_t available = receivingBuffer.available();
        if (available > 0) {
            const int32_t len = min<int32_t>(size, static_cast<int32_t>(available));
            if (!all || available >= static_cast<std::size_t>(size) || finReceived) {
                receivingBuffer.read(0, data, static_cast<std::size_t>(len));
                receivingBuffer.consume(static_cast<std::size_t>(len));
                return len;
            }
        }
        receivingQueueNotEmpty.clear();
        receivingQueueNotEmpty.tryWait(10);
    }
}

int32_t StpStreamPrivate::peek(char *data, int32_t size)
{
    const std::size_t available = receivingBuffer.available();
    if (!data || size <= 0 || available == 0) {
        return 0;
    }
    const int32_t len = min<int32_t>(size, static_cast<int32_t>(available));
    receivingBuffer.read(0, data, static_cast<std::size_t>(len));
    return len;
}

std::string StpStreamPrivate::readString(int32_t size, bool all)
{
    std::string bs(static_cast<std::size_t>(size > 0 ? size : 0), '\0');
    const int32_t bytes = recv(size > 0 ? &bs[0] : nullptr, size, all);
    if (bytes <= 0) {
        return std::string();
    }
    bs.resize(static_cast<std::size_t>(bytes));
    return bs;
}

void StpStreamPrivate::noteRecent(std::uint32_t seq)
{
    for (std::deque<std::uint32_t>::iterator it = recentSns.begin(); it != recentSns.end(); ++it) {
        if (*it == seq) {
            recentSns.erase(it);
            break;
        }
    }
    recentSns.push_front(seq);
    while (recentSns.size() > static_cast<std::size_t>(stp::kAckSnCount)) {
        recentSns.pop_back();
    }
}

void StpStreamPrivate::drainInOrder()
{
    while (true) {
        std::map<std::uint32_t, std::string>::iterator it = outOfOrder.find(recvNext);
        if (it != outOfOrder.end()) {
            receivingBuffer.append(it->second.data(), it->second.size());
            outOfOrder.erase(it);
            ++recvNext;
            receivingQueueNotEmpty.set();
            continue;
        }
        if (haveFin && !finReceived && stp::seqDiff(recvNext, finSeq) == 0) {
            finReceived = true;
            ++recvNext;
            receivingQueueNotEmpty.set();
        }
        break;
    }
}

void StpStreamPrivate::processData(std::uint32_t seq, const char *payload, std::int32_t len)
{
    if (finReceived) {
        return;
    }
    if (stp::seqDiff(seq, recvNext) == 0) {
        if (payload && len > 0) {
            receivingBuffer.append(payload, static_cast<std::size_t>(len));
        }
        ++recvNext;
        drainInOrder();
        receivingQueueNotEmpty.set();
    } else if (stp::seqDiff(seq, recvNext) > 0) {
        if (haveFin && stp::seqDiff(seq, finSeq) >= 0) {
            return;
        }
        if (outOfOrder.find(seq) == outOfOrder.end()) {
            const std::string data = payload ? std::string(payload, static_cast<std::size_t>(len > 0 ? len : 0))
                                             : std::string();
            outOfOrder.insert(std::make_pair(seq, data));
        }
    }
}

void StpStreamPrivate::processFin(std::uint32_t seq)
{
    if (finReceived || stp::seqDiff(seq, recvNext) < 0) {
        return;
    }
    if (!haveFin) {
        haveFin = true;
        finSeq = seq;
        for (std::map<std::uint32_t, std::string>::iterator it = outOfOrder.begin(); it != outOfOrder.end();) {
            if (stp::seqDiff(it->first, finSeq) >= 0) {
                outOfOrder.erase(it++);
            } else {
                ++it;
            }
        }
    }
    drainInOrder();
}

void StpStreamPrivate::handleDatagram(const char *data, std::int32_t len)
{
    if (len <= 0 || len > static_cast<std::int32_t>(stp::kMaxPacketSize)) {
        return;
    }
    std::int32_t offset = 0;
    if (packetHeader.prefixLength) {
        offset = packetHeader.prefixLength(data, len);
        if (offset < 0 || offset > len) {
            return;
        }
    }
    if (offset >= len) {
        return;
    }
    stp::Header hdr;
    if (!stp::decodeHeader(data + offset, len - offset, &hdr)) {
        return;
    }
    if (hdr.type == stp::TypeAck) {
        std::vector<std::uint32_t> sns;
        if (!stp::decodeAck(data + offset, len - offset, &sns)) {
            return;
        }
        if (isActive()) {
            for (std::size_t i = 0; i < sns.size(); ++i) {
                unacked.erase(sns[i]);
            }
        }
        return;
    }
    if (hdr.type == stp::TypeRst) {
        if (isActive()) {
            resetReceived = true;
            setError(Socket::RemoteHostClosedError, "StpStream reset.");
            close(true);
            receivingQueueNotEmpty.set();
        }
        return;
    }
    if (!isActive()) {
        return;
    }
    noteRecent(hdr.seq);
    if (hdr.type == stp::TypeData) {
        const char *payload = data + offset + stp::kHeaderSize;
        const std::int32_t payloadLen = len - offset - stp::kHeaderSize;
        processData(hdr.seq, payload, payloadLen);
    } else {
        processFin(hdr.seq);
    }
    if (!sendAckPacket() && error == Socket::SocketResourceError) {
        close(true);
        receivingQueueNotEmpty.set();
    }
}

void StpStreamPrivate::doReceive()
{
    char buf[kRecvBufferSize];
    while (isActive()) {
        DatagramPath who;
        const int32_t len = link->recvfrom(buf, kRecvBufferSize, &who);
        if (len < 0) {
            if (link->error() == Socket::NoError) {
                setError(Socket::NetworkError, "StpStream can not receive packet.");
            }
            close(true);
            return;
        }
        if (len == 0) {
            Coroutine::msleep(0);
            continue;
        }
        handleDatagram(buf, len);
    }
}

void StpStreamPrivate::doUpdate()
{
    while (isActive()) {
        updateWake.clear();
        const std::uint64_t now = currentMs();
        bool failed = false;
        for (std::map<std::uint32_t, Unacked>::iterator it = unacked.begin(); it != unacked.end(); ++it) {
            if (it->second.lastSentMs + static_cast<std::uint64_t>(timeoutMs) <= now) {
                if (!sendWireBytes(it->second.wire)) {
                    failed = true;
                    break;
                }
                it->second.lastSentMs = now;
            }
        }
        if (failed) {
            close(true);
            return;
        }
        if (!isActive()) {
            return;
        }
        if (unacked.empty()) {
            updateWake.tryWait();
            continue;
        }
        std::uint64_t earliest = unacked.begin()->second.lastSentMs;
        for (std::map<std::uint32_t, Unacked>::const_iterator it = unacked.begin(); it != unacked.end(); ++it) {
            if (it->second.lastSentMs < earliest) {
                earliest = it->second.lastSentMs;
            }
        }
        const std::uint64_t expiry = earliest + static_cast<std::uint64_t>(timeoutMs);
        const std::uint64_t current = currentMs();
        if (expiry <= current) {
            continue;
        }
        const std::uint64_t wait = min<std::uint64_t>(expiry - current, 0x7FFFFFFFULL);
        updateWake.tryWait(static_cast<std::uint32_t>(wait));
    }
}

StpStream::StpStream(std::shared_ptr<DatagramLink> link)
    : d_ptr(new StpStreamPrivate(std::move(link)))
{
}

StpStream::~StpStream()
{
    delete d_ptr;
}

std::shared_ptr<DatagramLink> StpStream::link() const
{
    NG_D(const StpStream);
    return d->link;
}

void StpStream::setPacketSize(std::uint32_t bytes)
{
    NG_D(StpStream);
    if (bytes >= stp::kMinPacketSize && bytes <= stp::kMaxPacketSize) {
        d->packetSize = bytes;
    }
}

std::uint32_t StpStream::packetSize() const
{
    NG_D(const StpStream);
    return d->packetSize;
}

std::uint32_t StpStream::payloadSizeHint() const
{
    NG_D(const StpStream);
    std::uint32_t prefix = 0;
    if (d->packetHeader.encode) {
        prefix = static_cast<std::uint32_t>(d->packetHeader.encode().size());
    }
    if (prefix + static_cast<std::uint32_t>(stp::kHeaderSize) >= d->packetSize) {
        return 0;
    }
    return d->packetSize - prefix - static_cast<std::uint32_t>(stp::kHeaderSize);
}

void StpStream::setTimeout(int milliseconds)
{
    NG_D(StpStream);
    if (milliseconds > 0) {
        d->timeoutMs = milliseconds;
        d->updateWake.set();
    }
}

int StpStream::timeout() const
{
    NG_D(const StpStream);
    return d->timeoutMs;
}

void StpStream::setPacketHeader(const StpPacketHeader &header)
{
    NG_D(StpStream);
    d->packetHeader = header;
}

StpPacketHeader StpStream::packetHeader() const
{
    NG_D(const StpStream);
    return d->packetHeader;
}

Socket::SocketError StpStream::error() const
{
    NG_D(const StpStream);
    return d->getError();
}

std::string StpStream::errorString() const
{
    NG_D(const StpStream);
    return d->getErrorString();
}

bool StpStream::isValid() const
{
    NG_D(const StpStream);
    return d->isValid();
}

Socket::SocketState StpStream::state() const
{
    NG_D(const StpStream);
    return d->state;
}

void StpStream::close()
{
    NG_D(StpStream);
    d->close(false);
}

void StpStream::abort()
{
    NG_D(StpStream);
    d->abort();
}

std::int32_t StpStream::peek(char *data, std::int32_t size)
{
    NG_D(StpStream);
    return d->peek(data, size);
}

std::int32_t StpStream::recv(char *data, std::int32_t size)
{
    NG_D(StpStream);
    return d->recv(data, size, false);
}

std::int32_t StpStream::recvall(char *data, std::int32_t size)
{
    NG_D(StpStream);
    return d->recv(data, size, true);
}

std::int32_t StpStream::send(const char *data, std::int32_t size)
{
    NG_D(StpStream);
    return d->send(data, size, false);
}

std::int32_t StpStream::sendall(const char *data, std::int32_t size)
{
    NG_D(StpStream);
    return d->send(data, size, true);
}

std::string StpStream::recv(std::int32_t size)
{
    NG_D(StpStream);
    return d->readString(size, false);
}

std::string StpStream::recvall(std::int32_t size)
{
    NG_D(StpStream);
    return d->readString(size, true);
}

std::int32_t StpStream::send(const std::string &data)
{
    NG_D(StpStream);
    return d->send(data.data(), static_cast<int32_t>(data.size()), false);
}

std::int32_t StpStream::sendall(const std::string &data)
{
    NG_D(StpStream);
    return d->send(data.data(), static_cast<int32_t>(data.size()), true);
}

QTNG_NAMESPACE_END
