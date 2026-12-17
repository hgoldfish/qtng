#include "qtng/udp.h"
#include "qtng/utp.h"
#include "qtng/private/udp_p.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "qtng/coroutine.h"
#include "qtng/coroutine_utils.h"
#include "qtng/network_interface.h"
#include "qtng/random.h"
#include "qtng/socket_utils.h"
#include "qtng/utils/datetime.h"
#include "qtng/utils/logging.h"
#include "qtng/utils/string_utils.h"

using namespace std;

NG_LOGGER("qtng.utp_stream");

QTNG_NAMESPACE_BEGIN

namespace {

constexpr std::uint32_t kUtpHeaderSize = 20;
constexpr std::uint8_t kUtpVersion = 1;

constexpr std::uint8_t ST_DATA = 0;
constexpr std::uint8_t ST_FIN = 1;
constexpr std::uint8_t ST_STATE = 2;
constexpr std::uint8_t ST_RESET = 3;
constexpr std::uint8_t ST_SYN = 4;

constexpr std::uint32_t kMinPayloadSize = 150;
constexpr std::uint32_t kDefaultMaxWindow = 256 * 1024;
constexpr float kDefaultDelayTargetMs = 100.0f;
constexpr float kDefaultIdleTimeoutSec = 0.0f;
constexpr std::uint32_t kDefaultPacketSize = 1400;
constexpr std::uint32_t kDefaultReceiveBuffer = 256 * 1024;
constexpr std::uint32_t kInitialTimeoutMs = 1000;
constexpr std::uint32_t kMinRtoMs = 1000;
constexpr std::uint32_t kMaxRtoMs = 60000;
constexpr std::uint32_t kInitialRttVarMs = 800;
constexpr std::uint32_t kDupAcksBeforeResend = 3;
constexpr std::uint32_t kMaxFastResend = 4;
constexpr std::uint32_t kMaxWindowDecayMs = 100;
constexpr std::uint32_t kSackBitmapBytes = 4;
constexpr std::uint32_t kSackExtOverhead = 6;
constexpr std::uint32_t kMaxCwndIncreasePerRtt = 3000;
constexpr int kMaxRetransmits = 5;

inline std::uint64_t currentMicros()
{
    return static_cast<std::uint64_t>(utils::DateTime::currentMSecsSinceEpoch()) * 1000;
}

inline std::uint16_t seqInc(std::uint16_t seq, std::uint16_t delta = 1)
{
    return static_cast<std::uint16_t>(seq + delta);
}

// Signed 16-bit sequence distance: positive when `a` is ahead of `b` within
// half the sequence space, negative when behind. Comparisons like
// seqDiff(x, y) >= 0 are only correct with a signed result.
inline std::int16_t seqDiff(std::uint16_t a, std::uint16_t b)
{
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(a - b));
}

struct UtpWireHeader
{
    std::uint8_t ver_type;
    std::uint8_t ext;
    std::uint16_t connId;
    std::uint32_t timestamp;
    std::uint32_t replyMicro;
    std::uint32_t wndSize;
    std::uint16_t seqNr;
    std::uint16_t ackNr;
};

bool decodeHeader(const char *data, std::int32_t len, UtpWireHeader *hdr)
{
    if (len < static_cast<std::int32_t>(kUtpHeaderSize) || !hdr) {
        return false;
    }
    const std::uint8_t *p = reinterpret_cast<const std::uint8_t *>(data);
    hdr->ver_type = p[0];
    hdr->ext = p[1];
    hdr->connId = ngFromBigEndian<std::uint16_t>(p + 2);
    hdr->timestamp = ngFromBigEndian<std::uint32_t>(p + 4);
    hdr->replyMicro = ngFromBigEndian<std::uint32_t>(p + 8);
    hdr->wndSize = ngFromBigEndian<std::uint32_t>(p + 12);
    hdr->seqNr = ngFromBigEndian<std::uint16_t>(p + 16);
    hdr->ackNr = ngFromBigEndian<std::uint16_t>(p + 18);
    return true;
}

void encodeHeader(const UtpWireHeader &hdr, char *out)
{
    std::uint8_t *p = reinterpret_cast<std::uint8_t *>(out);
    p[0] = hdr.ver_type;
    p[1] = hdr.ext;
    ngToBigEndian(hdr.connId, p + 2);
    ngToBigEndian(hdr.timestamp, p + 4);
    ngToBigEndian(hdr.replyMicro, p + 8);
    ngToBigEndian(hdr.wndSize, p + 12);
    ngToBigEndian(hdr.seqNr, p + 16);
    ngToBigEndian(hdr.ackNr, p + 18);
}

std::uint8_t packetType(std::uint8_t verType)
{
    return static_cast<std::uint8_t>(verType >> 4);
}

std::uint8_t makeVerType(std::uint8_t type)
{
    return static_cast<std::uint8_t>((type << 4) | (kUtpVersion & 0x0f));
}

struct SentPacket
{
    std::string bytes;
    std::uint16_t seq;
    std::uint64_t sentMicros;
    bool needAck;
    bool sacked;
    bool needResend;
    int transmitCount;
    std::uint32_t rto;
};

}  // namespace

class MasterUtpStreamPrivate;

class UtpStreamPrivate
{
public:
    explicit UtpStreamPrivate(UtpStream *q);
    virtual ~UtpStreamPrivate();

    virtual Socket::SocketError getError() const = 0;
    virtual std::string getErrorString() const = 0;
    virtual bool isValid() const = 0;
    virtual UtpStream *accept() = 0;
    virtual UtpStream *accept(const DatagramPath &remote) = 0;
    virtual bool connect(const DatagramPath &remote) = 0;
    virtual bool close(bool force) = 0;
    virtual bool listen(int backlog) = 0;
    virtual int32_t rawSend(const char *data, int32_t size) = 0;

    int32_t send(const char *data, int32_t size, bool all);
    int32_t recv(char *data, int32_t size, bool all);
    int32_t peek(char *data, int32_t size);

    std::uint32_t ackPackets(std::uint16_t ackNrNew);
    bool markPacketAcked(SentPacket &pkt, bool sampleRtt);
    std::uint32_t selectiveAck(std::uint16_t base, const std::uint8_t *mask, std::uint8_t len);
    void updateRtt(std::uint32_t erttMs);
    void refreshRto();
    void maybeDecayWin();
    void applyCongestionControl(std::uint32_t bytesAcked, std::uint32_t ourDelayUs);
    void retransmitPacket(SentPacket &pkt);
    void flushNeedResend();
    void updatePacketHeader(SentPacket &pkt);
    bool handleDatagram(const char *buf, int32_t len, const DatagramPath &remote);
    void doUpdate();
    void updateTimers();
    void flushOutgoing();
    void sendPacket(std::uint8_t type, std::uint16_t seqOverride, const char *payload, int32_t payloadLen,
                    bool advanceSeq);
    void sendAck();
    std::string buildPacket(std::uint8_t type, std::uint16_t seqOverride, const char *payload, int32_t payloadLen,
                            bool advanceSeq);
    void noteActivity();
    void enterConnected();
    std::uint32_t effectivePayloadSize() const;
    std::uint32_t minPacketWindow() const;
    SentPacket *oldestUnacked();

    UtpStream * const q_ptr;
    CoroutineGroup *operations;
    std::string errorString;
    Socket::SocketState state;
    Socket::SocketError error;

    Event sendingQueueNotFull;
    Event sendingQueueEmpty;
    Event receivingQueueNotEmpty;
    Event connectedEvent;
    Gate forceToUpdate;

    std::string receivingBuffer;
    std::deque<SentPacket> sendQueue;
    std::map<std::uint16_t, std::string> outOfOrder;

    DatagramPath remotePath;
    MasterUtpStreamPrivate *parent;

    std::uint16_t seqNr;
    std::uint16_t ackNr;
    std::uint16_t recvConnId;
    std::uint16_t sendConnId;
    std::uint16_t fastResendSeqNr;

    std::uint32_t curWindow;
    std::uint32_t maxWindow;
    std::uint32_t maxWindowCap;
    std::uint32_t packetSize;
    std::uint32_t receiveBufferSize;
    float delayTargetMs;
    float idleTimeoutSec;

    std::uint32_t replyMicro;
    std::uint32_t baseDelay;

    std::uint32_t peerWindow;

    std::uint32_t timeoutMs;
    std::uint32_t rttMs;
    std::uint32_t rttVarMs;
    std::uint32_t ssthresh;
    std::uint32_t retransmitCount;
    std::uint64_t lastWinDecayMs;
    std::uint64_t lastActivityMicros;

    bool slowStart;
    bool fastTimeout;
    bool finSent;
    bool finReceived;
    bool receivingCoroutineStarted = false;
};

class MasterUtpStreamPrivate : public UtpStreamPrivate
{
public:
    MasterUtpStreamPrivate(std::shared_ptr<DatagramLink> link, UtpStream *q);
    ~MasterUtpStreamPrivate() override;

    Socket::SocketError getError() const override;
    std::string getErrorString() const override;
    bool isValid() const override;
    UtpStream *accept() override;
    UtpStream *accept(const DatagramPath &remote) override;
    bool connect(const DatagramPath &remote) override;
    bool close(bool force) override;
    bool listen(int backlog) override;
    int32_t rawSend(const char *data, int32_t size) override;

    void doReceive();
    void doAccept();
    bool startReceivingCoroutine();
    UtpStream *findSlave(const DatagramPath &remote, std::uint16_t connId);
    void registerSlave(const std::string &pathKey, UtpStream *slave);
    void unregisterSlave(UtpStream *slave);
    void pumpDatagram();

    std::shared_ptr<DatagramLink> link;
    Queue<UtpStream *> pendingSlaves;
    std::map<std::string, UtpStream *> slavesByPath;
};

class SlaveUtpStreamPrivate : public UtpStreamPrivate
{
public:
    SlaveUtpStreamPrivate(MasterUtpStreamPrivate *parent, const DatagramPath &remote, UtpStream *q,
                          std::uint16_t synConnId, std::uint16_t synSeq);
    ~SlaveUtpStreamPrivate() override;

    Socket::SocketError getError() const override;
    std::string getErrorString() const override;
    bool isValid() const override;
    UtpStream *accept() override;
    UtpStream *accept(const DatagramPath &remote) override;
    bool connect(const DatagramPath &remote) override;
    bool close(bool force) override;
    bool listen(int backlog) override;
    int32_t rawSend(const char *data, int32_t size) override;

    std::string pathKey;
};

UtpStreamPrivate::UtpStreamPrivate(UtpStream *q)
    : q_ptr(q)
    , operations(new CoroutineGroup)
    , state(Socket::UnconnectedState)
    , error(Socket::NoError)
    , parent(nullptr)
    , seqNr(1)
    , ackNr(0)
    , recvConnId(0)
    , sendConnId(0)
    , fastResendSeqNr(1)
    , curWindow(0)
    , maxWindow(kDefaultPacketSize)
    , maxWindowCap(kDefaultMaxWindow)
    , packetSize(kDefaultPacketSize)
    , receiveBufferSize(kDefaultReceiveBuffer)
    , delayTargetMs(kDefaultDelayTargetMs)
    , idleTimeoutSec(kDefaultIdleTimeoutSec)
    , replyMicro(0)
    , baseDelay(0)
    , peerWindow(kDefaultMaxWindow)
    , timeoutMs(kInitialTimeoutMs)
    , rttMs(0)
    , rttVarMs(kInitialRttVarMs)
    , ssthresh(kDefaultMaxWindow)
    , retransmitCount(0)
    , lastWinDecayMs(0)
    , lastActivityMicros(currentMicros())
    , slowStart(true)
    , fastTimeout(false)
    , finSent(false)
    , finReceived(false)
{
    sendingQueueEmpty.set();
    sendingQueueNotFull.set();
    receivingQueueNotEmpty.clear();
    connectedEvent.clear();
    q_ptr->busy.clear();
    q_ptr->notBusy.set();
}

UtpStreamPrivate::~UtpStreamPrivate()
{
    delete operations;
}

std::uint32_t UtpStreamPrivate::effectivePayloadSize() const
{
    if (packetSize <= kUtpHeaderSize + kMinPayloadSize) {
        return kMinPayloadSize;
    }
    return packetSize - kUtpHeaderSize;
}

std::uint32_t UtpStreamPrivate::minPacketWindow() const
{
    return packetSize;
}

SentPacket *UtpStreamPrivate::oldestUnacked()
{
    for (SentPacket &pkt : sendQueue) {
        if (!pkt.sacked) {
            return &pkt;
        }
    }
    return nullptr;
}

void UtpStreamPrivate::noteActivity()
{
    lastActivityMicros = currentMicros();
}

void UtpStreamPrivate::enterConnected()
{
    if (state == Socket::ConnectedState) {
        return;
    }
    state = Socket::ConnectedState;
    connectedEvent.set();
    receivingQueueNotEmpty.set();
    operations->spawnWithName("update_utp", [this] { doUpdate(); }, false);
}

void UtpStreamPrivate::updateRtt(std::uint32_t erttMs)
{
    if (rttMs == 0) {
        rttMs = erttMs;
        rttVarMs = erttMs / 2;
    } else {
        const int delta = static_cast<int>(rttMs) - static_cast<int>(erttMs);
        const int absDelta = delta >= 0 ? delta : -delta;
        rttVarMs = rttVarMs + static_cast<std::uint32_t>(absDelta - static_cast<int>(rttVarMs)) / 4;
        rttMs = rttMs - rttMs / 8 + erttMs / 8;
    }
    refreshRto();
}

void UtpStreamPrivate::refreshRto()
{
    if (rttMs == 0) {
        return;
    }
    timeoutMs = max(rttMs + rttVarMs * 4, kMinRtoMs);
    if (timeoutMs > kMaxRtoMs) {
        timeoutMs = kMaxRtoMs;
    }
}

void UtpStreamPrivate::maybeDecayWin()
{
    const std::uint64_t nowMs = currentMicros() / 1000;
    if (lastWinDecayMs != 0 && nowMs - lastWinDecayMs < kMaxWindowDecayMs) {
        return;
    }
    lastWinDecayMs = nowMs;
    maxWindow = max(maxWindow / 2, minPacketWindow());
    slowStart = false;
    ssthresh = max(maxWindow, minPacketWindow() * 16);
}

void UtpStreamPrivate::applyCongestionControl(std::uint32_t bytesAcked, std::uint32_t ourDelayUs)
{
    if (bytesAcked == 0) {
        return;
    }
    const std::uint32_t targetUs = static_cast<std::uint32_t>(delayTargetMs * 1000.0f);
    const double windowFactor =
            static_cast<double>(min(bytesAcked, maxWindow)) / static_cast<double>(max(maxWindow, bytesAcked));
    const double offTarget = static_cast<double>(targetUs) - static_cast<double>(ourDelayUs);
    const double delayFactor = targetUs > 0 ? offTarget / static_cast<double>(targetUs) : 0.0;
    const double scaledGain = static_cast<double>(kMaxCwndIncreasePerRtt) * windowFactor * delayFactor;
    std::int64_t ledbatCwnd = static_cast<std::int64_t>(maxWindow) + static_cast<std::int64_t>(scaledGain);
    if (ledbatCwnd < static_cast<std::int64_t>(minPacketWindow())) {
        ledbatCwnd = minPacketWindow();
    }

    if (slowStart) {
        const std::uint32_t ssCwnd =
                maxWindow + static_cast<std::uint32_t>(windowFactor * static_cast<double>(packetSize));
        if (ssCwnd > ssthresh) {
            slowStart = false;
            maxWindow = static_cast<std::uint32_t>(ledbatCwnd);
        } else if (ourDelayUs > static_cast<std::uint32_t>(targetUs * 0.9f)) {
            slowStart = false;
            ssthresh = maxWindow;
            maxWindow = static_cast<std::uint32_t>(ledbatCwnd);
        } else {
            maxWindow = max(ssCwnd, static_cast<std::uint32_t>(ledbatCwnd));
        }
    } else {
        maxWindow = static_cast<std::uint32_t>(ledbatCwnd);
    }

    if (maxWindow < minPacketWindow()) {
        maxWindow = minPacketWindow();
    }
    if (maxWindow > maxWindowCap) {
        maxWindow = maxWindowCap;
    }
}

void UtpStreamPrivate::updatePacketHeader(SentPacket &pkt)
{
    if (pkt.bytes.size() < kUtpHeaderSize) {
        return;
    }
    char *p = &pkt.bytes[0];
    const std::uint32_t nowStamp = static_cast<std::uint32_t>(currentMicros() & 0xffffffffu);
    const std::uint32_t recvAvail = receiveBufferSize > receivingBuffer.size()
            ? static_cast<std::uint32_t>(receiveBufferSize - receivingBuffer.size())
            : 0;
    ngToBigEndian(nowStamp, reinterpret_cast<std::uint8_t *>(p + 4));
    ngToBigEndian(replyMicro, reinterpret_cast<std::uint8_t *>(p + 8));
    ngToBigEndian(recvAvail, reinterpret_cast<std::uint8_t *>(p + 12));
    ngToBigEndian(ackNr, reinterpret_cast<std::uint8_t *>(p + 18));
}

void UtpStreamPrivate::retransmitPacket(SentPacket &pkt)
{
    pkt.transmitCount++;
    if (pkt.transmitCount > kMaxRetransmits) {
        error = Socket::SocketTimeoutError;
        errorString = "uTP retransmit timeout";
        close(true);
        return;
    }
    if (pkt.needResend) {
        curWindow += static_cast<std::uint32_t>(pkt.bytes.size());
        pkt.needResend = false;
    }
    pkt.rto = timeoutMs;
    pkt.sentMicros = currentMicros();
    updatePacketHeader(pkt);
    rawSend(pkt.bytes.data(), static_cast<int32_t>(pkt.bytes.size()));
}

void UtpStreamPrivate::flushNeedResend()
{
    std::uint32_t congLimit = maxWindow;
    if (congLimit < minPacketWindow()) {
        congLimit = minPacketWindow();
    }
    for (SentPacket &pkt : sendQueue) {
        if (!pkt.needResend || pkt.sacked) {
            continue;
        }
        if (curWindow >= congLimit) {
            return;
        }
        retransmitPacket(pkt);
        if (error != Socket::NoError) {
            return;
        }
    }
}

std::string UtpStreamPrivate::buildPacket(std::uint8_t type, std::uint16_t seqOverride, const char *payload,
                                          int32_t payloadLen, bool advanceSeq)
{
    const bool withSack = (type == ST_STATE && !outOfOrder.empty());
    UtpWireHeader hdr;
    hdr.ver_type = makeVerType(type);
    hdr.ext = withSack ? 1 : 0;
    hdr.connId = (type == ST_SYN) ? recvConnId : sendConnId;
    hdr.timestamp = static_cast<std::uint32_t>(currentMicros() & 0xffffffffu);
    hdr.replyMicro = replyMicro;
    const std::uint32_t recvAvail = receiveBufferSize > receivingBuffer.size()
            ? static_cast<std::uint32_t>(receiveBufferSize - receivingBuffer.size())
            : 0;
    hdr.wndSize = recvAvail;
    if (seqOverride != 0) {
        hdr.seqNr = seqOverride;
    } else {
        hdr.seqNr = seqNr;
        if (advanceSeq && type != ST_STATE && type != ST_SYN) {
            seqNr = seqInc(seqNr);
        }
    }
    hdr.ackNr = ackNr;

    const size_t extBytes = withSack ? kSackExtOverhead : 0;
    std::string packet(kUtpHeaderSize + extBytes + static_cast<size_t>(payloadLen > 0 ? payloadLen : 0), '\0');
    encodeHeader(hdr, &packet[0]);
    if (withSack) {
        std::uint8_t *ext = reinterpret_cast<std::uint8_t *>(&packet[kUtpHeaderSize]);
        ext[0] = 0;
        ext[1] = static_cast<std::uint8_t>(kSackBitmapBytes);
        std::uint32_t mask = 0;
        for (std::uint32_t i = 0; i < kSackBitmapBytes * 8; ++i) {
            if (outOfOrder.find(seqInc(ackNr, static_cast<std::uint16_t>(i + 2))) != outOfOrder.end()) {
                mask |= (1u << i);
            }
        }
        ext[2] = static_cast<std::uint8_t>(mask);
        ext[3] = static_cast<std::uint8_t>(mask >> 8);
        ext[4] = static_cast<std::uint8_t>(mask >> 16);
        ext[5] = static_cast<std::uint8_t>(mask >> 24);
    }
    if (payloadLen > 0 && payload) {
        memcpy(&packet[kUtpHeaderSize + extBytes], payload, static_cast<size_t>(payloadLen));
    }
    return packet;
}

void UtpStreamPrivate::sendPacket(std::uint8_t type, std::uint16_t seqOverride, const char *payload, int32_t payloadLen,
                                  bool advanceSeq)
{
    const std::string packet = buildPacket(type, seqOverride, payload, payloadLen, advanceSeq);
    if (type == ST_DATA || type == ST_FIN) {
        SentPacket sp;
        sp.bytes = packet;
        sp.seq = ngFromBigEndian<std::uint16_t>(packet.data() + 16);
        sp.sentMicros = currentMicros();
        sp.needAck = true;
        sp.sacked = false;
        sp.needResend = false;
        sp.transmitCount = 1;
        sp.rto = timeoutMs;
        curWindow += static_cast<std::uint32_t>(packet.size());
        sendQueue.push_back(sp);
        sendingQueueEmpty.clear();
        q_ptr->busy.set();
        q_ptr->notBusy.clear();
    }
    rawSend(packet.data(), static_cast<int32_t>(packet.size()));
}

void UtpStreamPrivate::sendAck()
{
    sendPacket(ST_STATE, 0, nullptr, 0, false);
}

bool UtpStreamPrivate::markPacketAcked(SentPacket &pkt, bool sampleRtt)
{
    if (pkt.sacked) {
        return false;
    }
    pkt.sacked = true;
    if (sampleRtt && pkt.transmitCount == 1) {
        const std::uint64_t now = currentMicros();
        if (now >= pkt.sentMicros) {
            updateRtt(static_cast<std::uint32_t>((now - pkt.sentMicros) / 1000));
        }
    }
    if (!pkt.needResend) {
        const std::uint32_t bytes = static_cast<std::uint32_t>(pkt.bytes.size());
        curWindow = curWindow > bytes ? curWindow - bytes : 0;
    }
    pkt.needResend = false;
    return true;
}

std::uint32_t UtpStreamPrivate::ackPackets(std::uint16_t ackNrNew)
{
    std::uint32_t bytesAcked = 0;
    while (!sendQueue.empty() && seqDiff(ackNrNew, sendQueue.front().seq) >= 0) {
        SentPacket &pkt = sendQueue.front();
        if (!pkt.sacked) {
            bytesAcked += static_cast<std::uint32_t>(pkt.bytes.size());
            markPacketAcked(pkt, true);
        }
        sendQueue.pop_front();
    }

    if (seqDiff(seqInc(ackNrNew), fastResendSeqNr) >= 0) {
        fastResendSeqNr = seqInc(ackNrNew);
    }

    refreshRto();
    retransmitCount = 0;

    if (fastTimeout) {
        SentPacket *oldest = oldestUnacked();
        if (!oldest || oldest->seq != fastResendSeqNr) {
            fastTimeout = false;
        } else if (oldest->transmitCount > 0) {
            fastResendSeqNr = seqInc(oldest->seq);
            retransmitPacket(*oldest);
        }
    }

    if (sendQueue.empty()) {
        sendingQueueNotFull.set();
        sendingQueueEmpty.set();
        q_ptr->busy.clear();
        q_ptr->notBusy.set();
        fastTimeout = false;
    } else {
        const std::uint32_t effectiveWindow = min(maxWindow, peerWindow);
        if (curWindow < effectiveWindow) {
            sendingQueueNotFull.set();
        }
        flushNeedResend();
    }
    return bytesAcked;
}

std::uint32_t UtpStreamPrivate::selectiveAck(std::uint16_t base, const std::uint8_t *mask, std::uint8_t len)
{
    if (sendQueue.empty() || !mask || len == 0) {
        return 0;
    }

    const int bits = static_cast<int>(len) * 8 - 1;
    int count = 0;
    std::uint32_t bytesAcked = 0;
    std::vector<std::uint16_t> resends;
    resends.reserve(kMaxFastResend + 1);

    const std::uint16_t oldestSeq = sendQueue.front().seq;
    const std::int16_t outstanding = seqDiff(seqNr, oldestSeq);
    const std::uint16_t windowPackets = outstanding > 0 ? static_cast<std::uint16_t>(outstanding) : 0;

    for (int b = bits; b >= 0; --b) {
        const std::uint16_t v = seqInc(base, static_cast<std::uint16_t>(b));
        const std::uint16_t dist = static_cast<std::uint16_t>(seqNr - v - 1);
        if (windowPackets == 0 || dist >= static_cast<std::uint16_t>(windowPackets - 1)) {
            continue;
        }

        const bool bitSet = (mask[b >> 3] & (1 << (b & 7))) != 0;
        if (bitSet) {
            count++;
        }

        SentPacket *pkt = nullptr;
        for (SentPacket &candidate : sendQueue) {
            if (candidate.seq == v) {
                pkt = &candidate;
                break;
            }
        }
        if (!pkt || pkt->transmitCount == 0) {
            continue;
        }

        if (bitSet) {
            if (!pkt->sacked) {
                bytesAcked += static_cast<std::uint32_t>(pkt->bytes.size());
            }
            markPacketAcked(*pkt, true);
            continue;
        }

        const std::uint16_t sinceFast = static_cast<std::uint16_t>(v - fastResendSeqNr);
        if (sinceFast <= 1024 && static_cast<std::uint32_t>(count) >= kDupAcksBeforeResend) {
            resends.push_back(v);
        }
    }

    {
        const std::uint16_t hole = static_cast<std::uint16_t>(base - 1);
        const std::uint16_t sinceFast = static_cast<std::uint16_t>(hole - fastResendSeqNr);
        if (sinceFast <= 1024 && static_cast<std::uint32_t>(count) >= kDupAcksBeforeResend) {
            resends.push_back(hole);
        }
    }

    bool decayed = false;
    std::uint32_t resent = 0;
    for (auto it = resends.rbegin(); it != resends.rend(); ++it) {
        SentPacket *pkt = nullptr;
        for (SentPacket &candidate : sendQueue) {
            if (candidate.seq == *it) {
                pkt = &candidate;
                break;
            }
        }
        if (!pkt || pkt->sacked) {
            continue;
        }
        retransmitPacket(*pkt);
        if (error != Socket::NoError) {
            return bytesAcked;
        }
        fastResendSeqNr = seqInc(*it);
        decayed = true;
        if (++resent >= kMaxFastResend) {
            break;
        }
    }
    if (decayed) {
        maybeDecayWin();
    }
    if (bytesAcked > 0) {
        const std::uint32_t effectiveWindow = min(maxWindow, peerWindow);
        if (curWindow < effectiveWindow) {
            sendingQueueNotFull.set();
        }
    }
    return bytesAcked;
}

void UtpStreamPrivate::flushOutgoing()
{
    flushNeedResend();
    if (error != Socket::NoError || sendQueue.empty()) {
        return;
    }

    SentPacket *oldest = oldestUnacked();
    if (!oldest) {
        return;
    }

    const std::uint64_t now = currentMicros();
    const std::uint64_t elapsedMs = (now - oldest->sentMicros) / 1000;
    if (elapsedMs <= oldest->rto) {
        return;
    }

    if (oldest->transmitCount >= kMaxRetransmits) {
        error = Socket::SocketTimeoutError;
        errorString = "uTP retransmit timeout";
        close(true);
        return;
    }

    timeoutMs = min(timeoutMs * 2, kMaxRtoMs);
    // Collapse cwnd and re-enter slow start, but only retransmit the oldest
    // packet. Marking the entire soft-inflated flight as lost (classic libutp)
    // interacts badly with our soft window and causes RTO thrash under loss.
    maxWindow = minPacketWindow();
    slowStart = true;
    ssthresh = max(maxWindowCap / 2, minPacketWindow() * 16);
    retransmitCount++;

    fastTimeout = true;
    fastResendSeqNr = oldest->seq;
    retransmitPacket(*oldest);
}

void UtpStreamPrivate::updateTimers()
{
    const std::uint64_t now = currentMicros();
    if (idleTimeoutSec > 0 && state == Socket::ConnectedState) {
        const std::int64_t deltaUs =
                static_cast<std::int64_t>(now) - static_cast<std::int64_t>(lastActivityMicros);
        if (deltaUs > 0) {
            const float idleSec = static_cast<float>(deltaUs / 1000000.0);
            if (idleSec > idleTimeoutSec) {
                error = Socket::SocketTimeoutError;
                errorString = "uTP idle timeout";
                close(true);
                return;
            }
        }
    }
    flushOutgoing();
}

bool UtpStreamPrivate::handleDatagram(const char *buf, int32_t len, const DatagramPath &remote)
{
    UtpWireHeader hdr;
    if (!decodeHeader(buf, len, &hdr)) {
        return true;
    }
    const std::uint8_t type = packetType(hdr.ver_type);

    if (type != ST_SYN && recvConnId != 0 && hdr.connId != recvConnId) {
        return true;
    }

    const std::uint8_t *cursor = reinterpret_cast<const std::uint8_t *>(buf) + kUtpHeaderSize;
    const std::uint8_t *end = reinterpret_cast<const std::uint8_t *>(buf) + len;
    std::uint8_t extension = hdr.ext;
    const std::uint8_t *selackPtr = nullptr;
    std::uint8_t selackLen = 0;
    while (extension != 0) {
        if (end - cursor < 2) {
            return true;
        }
        const std::uint8_t next = cursor[0];
        const std::uint8_t extLen = cursor[1];
        cursor += 2;
        if (end - cursor < extLen) {
            return true;
        }
        if (extension == 1) {
            selackPtr = cursor;
            selackLen = extLen;
        }
        cursor += extLen;
        extension = next;
    }
    const int32_t headerBytes = static_cast<int32_t>(cursor - reinterpret_cast<const std::uint8_t *>(buf));

    noteActivity();
    remotePath = remote;
    replyMicro = hdr.timestamp;
    peerWindow = hdr.wndSize;

    std::uint32_t ourDelayUs = 0;
    bool haveDelay = false;
    if (hdr.replyMicro > 0) {
        const std::uint32_t nowUs = static_cast<std::uint32_t>(currentMicros() & 0xffffffffu);
        const std::uint32_t rtt = nowUs - hdr.replyMicro;
        if (rtt <= 10000000) {
            if (baseDelay == 0 || rtt < baseDelay) {
                baseDelay = rtt;
            }
            ourDelayUs = rtt > baseDelay ? rtt - baseDelay : 0;
            haveDelay = true;
        }
    }

    if (type == ST_SYN) {
        recvConnId = static_cast<std::uint16_t>(hdr.connId + 1);
        sendConnId = hdr.connId;
        ackNr = hdr.seqNr;
        sendAck();
        enterConnected();
        return true;
    }

    if (state == Socket::ConnectingState && type == ST_STATE) {
        ackNr = static_cast<std::uint16_t>(hdr.seqNr - 1);
        enterConnected();
        return true;
    }

    if (type == ST_RESET) {
        error = Socket::RemoteHostClosedError;
        errorString = "uTP reset";
        close(true);
        return false;
    }

    if (state != Socket::ConnectedState && state != Socket::ConnectingState) {
        return true;
    }

    std::uint32_t bytesAcked = 0;
    if (seqDiff(hdr.ackNr, ackNr) > 0 || hdr.ackNr == ackNr) {
        bytesAcked += ackPackets(hdr.ackNr);
    }
    if (selackPtr && selackLen > 0) {
        bytesAcked += selectiveAck(seqInc(hdr.ackNr, 2), selackPtr, selackLen);
    }
    if (bytesAcked > 0) {
        applyCongestionControl(bytesAcked, haveDelay ? ourDelayUs : 0);
    }

    if (type == ST_DATA || type == ST_FIN) {
        const int32_t payloadLen = len - headerBytes;
        const std::uint16_t expected = seqInc(ackNr);
        if (hdr.seqNr == expected) {
            if (payloadLen > 0) {
                receivingBuffer.append(buf + headerBytes, static_cast<size_t>(payloadLen));
            }
            ackNr = hdr.seqNr;
            while (!outOfOrder.empty()) {
                std::map<std::uint16_t, std::string>::iterator it = outOfOrder.find(seqInc(ackNr));
                if (it == outOfOrder.end()) {
                    break;
                }
                receivingBuffer.append(it->second);
                ackNr = it->first;
                outOfOrder.erase(it);
            }
            receivingQueueNotEmpty.set();
            sendAck();
        } else if (seqDiff(hdr.seqNr, expected) > 0) {
            outOfOrder[hdr.seqNr] = std::string(buf + headerBytes, static_cast<size_t>(max(payloadLen, 0)));
            sendAck();
        } else if (payloadLen > 0) {
            sendAck();
        }
        if (type == ST_FIN) {
            finReceived = true;
        }
    }

    return true;
}

void UtpStreamPrivate::doUpdate()
{
    while (state == Socket::ConnectedState || state == Socket::ConnectingState) {
        updateTimers();
        // forceToUpdate is a Gate: a Gate starts open and Gate::tryWait() returns
        // immediately on an open gate without consuming it, so the wait above would
        // never yield and doUpdate would spin on the event loop forever. Close the
        // gate first so tryWait(50) actually sleeps (same pattern as KCP doUpdate).
        forceToUpdate.close();
        forceToUpdate.tryWait(50);
    }
}

int32_t UtpStreamPrivate::send(const char *data, int32_t size, bool all)
{
    if (size <= 0 || !isValid()) {
        return -1;
    }
    if (state != Socket::ConnectedState) {
        error = Socket::SocketAccessError;
        errorString = "UtpStream is not connected.";
        return -1;
    }

    int count = 0;
    while (count < size) {
        flushNeedResend();
        if (error != Socket::NoError) {
            return count > 0 ? count : -1;
        }
        // Soft congestion window: yield when full so ACKs can land, then keep
        // sending. Hard blocking deadlocks transferOneWay (sendall before
        // recvall) and bidirectional sendall pairs. Flight size is still
        // bounded in practice by LEDBAT/slow-start growth and RTO handling.
        std::uint32_t congLimit = maxWindow;
        if (congLimit < minPacketWindow()) {
            congLimit = minPacketWindow();
        }
        if (curWindow >= congLimit) {
            flushOutgoing();
            if (error != Socket::NoError) {
                return count > 0 ? count : -1;
            }
            Coroutine::msleep(0);
        }
        const int32_t chunk = min<int32_t>(static_cast<int32_t>(effectivePayloadSize()), size - count);
        sendPacket(ST_DATA, 0, data + count, chunk, true);
        count += chunk;
        if (!all) {
            return count;
        }
    }
    return isValid() ? count : -1;
}

int32_t UtpStreamPrivate::recv(char *data, int32_t size, bool all)
{
    while (true) {
        if (finReceived && receivingBuffer.empty()) {
            return 0;
        }
        if (state != Socket::ConnectedState && !(finReceived && !receivingBuffer.empty())) {
            error = Socket::SocketAccessError;
            errorString = "UtpStream is not connected.";
            return -1;
        }
        if (!receivingBuffer.empty()) {
            if (!all || static_cast<int32_t>(receivingBuffer.size()) >= size) {
                const int32_t len = min<int32_t>(size, static_cast<int32_t>(receivingBuffer.size()));
                memcpy(data, receivingBuffer.data(), static_cast<size_t>(len));
                receivingBuffer.erase(0, static_cast<size_t>(len));
                return len;
            }
        }
        // Passive slaves rely on the master's pumpDatagram loop; calling it here
        // would block on DatagramLink::recvfrom and stall if the master already
        // consumed the packet that filled receivingBuffer.
        receivingQueueNotEmpty.clear();
        receivingQueueNotEmpty.tryWait(10);
    }
}

int32_t UtpStreamPrivate::peek(char *data, int32_t size)
{
    if (receivingBuffer.empty()) {
        return 0;
    }
    const int32_t len = min<int32_t>(size, static_cast<int32_t>(receivingBuffer.size()));
    memcpy(data, receivingBuffer.data(), static_cast<size_t>(len));
    return len;
}

MasterUtpStreamPrivate::MasterUtpStreamPrivate(std::shared_ptr<DatagramLink> link, UtpStream *q)
    : UtpStreamPrivate(q)
    , link(std::move(link))
{
}

MasterUtpStreamPrivate::~MasterUtpStreamPrivate()
{
    close(true);
}

Socket::SocketError MasterUtpStreamPrivate::getError() const
{
    return error != Socket::NoError ? error : link->error();
}

std::string MasterUtpStreamPrivate::getErrorString() const
{
    return !errorString.empty() ? errorString : link->errorString();
}

bool MasterUtpStreamPrivate::isValid() const
{
    return state == Socket::ConnectedState || state == Socket::BoundState || state == Socket::ListeningState
            || state == Socket::ConnectingState;
}

bool MasterUtpStreamPrivate::listen(int backlog)
{
    if (state != Socket::BoundState || backlog <= 0) {
        return false;
    }
    state = Socket::ListeningState;
    pendingSlaves.setCapacity(static_cast<std::uint32_t>(backlog));
    if (!startReceivingCoroutine()) {
        return false;
    }
    return true;
}

bool MasterUtpStreamPrivate::startReceivingCoroutine()
{
    if (receivingCoroutineStarted) {
        return true;
    }
    if (state == Socket::ConnectedState || state == Socket::ConnectingState) {
        receivingCoroutineStarted = true;
        operations->spawnWithName("receiving", [this] { doReceive(); }, false);
        return true;
    }
    if (state == Socket::ListeningState) {
        receivingCoroutineStarted = true;
        operations->spawnWithName("receiving", [this] { doAccept(); }, false);
        return true;
    }
    return false;
}

bool MasterUtpStreamPrivate::connect(const DatagramPath &remote)
{
    if (state != Socket::BoundState && state != Socket::UnconnectedState) {
        return false;
    }
    remotePath = remote;
    state = Socket::ConnectingState;

    const string rnd = randomBytes(2);
    memcpy(&recvConnId, rnd.data(), 2);
    if (recvConnId == 0) {
        recvConnId = 1;
    }
    sendConnId = static_cast<std::uint16_t>(recvConnId + 1);

    const string seqRnd = randomBytes(2);
    std::uint16_t synSeq = 0;
    memcpy(&synSeq, seqRnd.data(), 2);
    if (synSeq == 0) {
        synSeq = 1;
    }
    sendPacket(ST_SYN, synSeq, nullptr, 0, false);
    seqNr = seqInc(synSeq);
    std::uint64_t lastSynSentMs = utils::DateTime::currentMSecsSinceEpoch();
    std::uint64_t synTimeoutMs = 1000;
    Coroutine::msleep(0);

    // Do not block on link->recvfrom() in a loop: the receive is unbounded (the UDP
    // socket waits for a readable fd forever), so the deadline check below would never
    // be reached and connect() would hang when the SYN goes unanswered. Instead hand
    // the link over to the receiving coroutine (doReceive pumps while ConnectingState)
    // and wait on connectedEvent, which enterConnected() sets on SYN-ACK.
    startReceivingCoroutine();

    const std::uint64_t deadlineMs = utils::DateTime::currentMSecsSinceEpoch() + 10000;
    while (state == Socket::ConnectingState) {
        const std::uint64_t nowMs = utils::DateTime::currentMSecsSinceEpoch();
        if (nowMs >= deadlineMs) {
            break;
        }
        // The SYN (or its SYN-ACK) can be lost on a lossy path; retransmit it
        // with exponential backoff so connect() survives packet loss.
        if (nowMs > lastSynSentMs && nowMs - lastSynSentMs >= synTimeoutMs) {
            sendPacket(ST_SYN, synSeq, nullptr, 0, false);
            lastSynSentMs = nowMs;
            synTimeoutMs = min<std::uint64_t>(synTimeoutMs * 2, 5000);
        }
        connectedEvent.clear();
        connectedEvent.tryWait(static_cast<std::uint32_t>(min<std::uint64_t>(deadlineMs - nowMs, 50)));
    }

    if (state == Socket::ConnectedState) {
        startReceivingCoroutine();
    }

    if (state != Socket::ConnectedState) {
        error = Socket::SocketTimeoutError;
        errorString = "uTP connect timeout";
        close(true);
        return false;
    }
    return true;
}

int32_t MasterUtpStreamPrivate::rawSend(const char *data, int32_t size)
{
    return link->sendto(data, size, remotePath);
}

void MasterUtpStreamPrivate::doReceive()
{
    while (state == Socket::ConnectedState || state == Socket::ConnectingState) {
        pumpDatagram();
        if (state != Socket::ConnectedState && state != Socket::ConnectingState) {
            return;
        }
        Coroutine::msleep(1);
    }
}

void MasterUtpStreamPrivate::doAccept()
{
    while (state == Socket::ListeningState) {
        pumpDatagram();
        Coroutine::msleep(1);
    }
}

UtpStream *MasterUtpStreamPrivate::findSlave(const DatagramPath &remote, std::uint16_t connId)
{
    std::map<std::string, UtpStream *>::iterator it = slavesByPath.find(remote.key());
    if (it != slavesByPath.end()) {
        return it->second;
    }
    (void) connId;
    return nullptr;
}

void MasterUtpStreamPrivate::registerSlave(const std::string &pathKey, UtpStream *slave)
{
    slavesByPath[pathKey] = slave;
}

void MasterUtpStreamPrivate::unregisterSlave(UtpStream *slave)
{
    if (!slave) {
        return;
    }
    for (std::map<std::string, UtpStream *>::iterator it = slavesByPath.begin(); it != slavesByPath.end();) {
        if (it->second == slave) {
            it = slavesByPath.erase(it);
        } else {
            ++it;
        }
    }
}

void MasterUtpStreamPrivate::pumpDatagram()
{
    if (!link) {
        return;
    }
    string buf(64 * 1024, '\0');
    DatagramPath who;
    const int32_t len = link->recvfrom(&buf[0], static_cast<int32_t>(buf.size()), &who);
    if (len <= 0 || who.isNull()) {
        return;
    }
    UtpWireHeader hdr;
    if (!decodeHeader(buf.data(), len, &hdr)) {
        return;
    }
    const std::uint8_t type = packetType(hdr.ver_type);
    UtpStream *target = findSlave(who, hdr.connId);
    if (target) {
        target->feedDatagram(buf.data(), len, who);
        return;
    }
    if (state == Socket::ListeningState) {
        if (type != ST_SYN || pendingSlaves.size() >= pendingSlaves.capacity()) {
            return;
        }
        // A retransmitted SYN (connect() retries on loss) must not create a
        // duplicate slave: feed it to the existing one, which replies with
        // another SYN-ACK.
        UtpStream *existing = findSlave(who, hdr.connId);
        if (existing) {
            existing->feedDatagram(buf.data(), len, who);
            return;
        }
        UtpStream *stream =
                new UtpStream(static_cast<UtpStreamPrivate *>(this), who, hdr.connId, hdr.seqNr);
        registerSlave(who.key(), stream);
        pendingSlaves.put(stream);
        return;
    }
    if (state == Socket::ConnectedState || state == Socket::ConnectingState) {
        handleDatagram(buf.data(), len, who);
    }
}

UtpStream *MasterUtpStreamPrivate::accept()
{
    if (state != Socket::ListeningState) {
        return nullptr;
    }
    startReceivingCoroutine();
    return pendingSlaves.get();
}

UtpStream *MasterUtpStreamPrivate::accept(const DatagramPath &remote)
{
    while (true) {
        UtpStream *s = accept();
        if (!s) {
            return nullptr;
        }
        if (s->peerPath() == remote) {
            return s;
        }
        pendingSlaves.put(s);
    }
}

bool MasterUtpStreamPrivate::close(bool force)
{
    if (state == Socket::UnconnectedState) {
        return true;
    }
    if (state == Socket::ConnectedState || state == Socket::ConnectingState) {
        if (!force && error == Socket::NoError && !finSent) {
            sendPacket(ST_FIN, 0, nullptr, 0, true);
            finSent = true;
        }
        state = Socket::UnconnectedState;
    } else if (state == Socket::ListeningState) {
        state = Socket::UnconnectedState;
        vector<UtpStream *> slaves;
        for (const pair<const std::string, UtpStream *> &item : slavesByPath) {
            if (item.second) {
                slaves.push_back(item.second);
            }
        }
        slavesByPath.clear();
        if (force) {
            // force-close is called from destructors and must not block (CoroutineGroup::each
            // joins; joining from a killed coroutine raises CoroutineExitException out of a
            // destructor -> terminate). SlaveUtpStreamPrivate::close(true) is non-blocking.
            for (UtpStream *s : slaves) {
                if (s) {
                    s->abort();
                }
            }
        } else {
            try {
                CoroutineGroup::each<UtpStream *>([](UtpStream *s) {
                    if (s) {
                        s->close();
                    }
                }, slaves, 10);
            } catch (...) {
                // close() can run from a destructor while the current coroutine is being killed.
                // each() joins, and joining raises the kill exception out of the destructor. The
                // streams are aborted non-blockingly instead; abort() is idempotent.
                for (UtpStream *s : slaves) {
                    if (s) {
                        s->abort();
                    }
                }
            }
        }
    } else {
        state = Socket::UnconnectedState;
    }

    pendingSlaves.close();
    while (!pendingSlaves.isEmpty()) {
        delete pendingSlaves.get();
    }
    operations->killall();
    link->abort();
    receivingQueueNotEmpty.set();
    sendingQueueEmpty.set();
    sendingQueueNotFull.set();
    q_ptr->notBusy.set();
    q_ptr->busy.set();
    return true;
}

SlaveUtpStreamPrivate::SlaveUtpStreamPrivate(MasterUtpStreamPrivate *p, const DatagramPath &remote, UtpStream *q,
                                           std::uint16_t synConnId, std::uint16_t synSeq)
    : UtpStreamPrivate(q)
    , pathKey(remote.key())
{
    parent = p;
    remotePath = remote;
    recvConnId = static_cast<std::uint16_t>(synConnId + 1);
    sendConnId = synConnId;
    ackNr = synSeq;
    sendAck();
    enterConnected();
}

SlaveUtpStreamPrivate::~SlaveUtpStreamPrivate()
{
    close(true);
}

Socket::SocketError SlaveUtpStreamPrivate::getError() const
{
    if (error != Socket::NoError) {
        return error;
    }
    return parent ? parent->getError() : Socket::UnknownSocketError;
}

std::string SlaveUtpStreamPrivate::getErrorString() const
{
    if (!errorString.empty()) {
        return errorString;
    }
    return parent ? parent->getErrorString() : string();
}

bool SlaveUtpStreamPrivate::isValid() const
{
    return state == Socket::ConnectedState;
}

UtpStream *SlaveUtpStreamPrivate::accept()
{
    return nullptr;
}

UtpStream *SlaveUtpStreamPrivate::accept(const DatagramPath &)
{
    return nullptr;
}

bool SlaveUtpStreamPrivate::connect(const DatagramPath &)
{
    return false;
}

bool SlaveUtpStreamPrivate::listen(int)
{
    return false;
}

int32_t SlaveUtpStreamPrivate::rawSend(const char *data, int32_t size)
{
    if (!parent) {
        return -1;
    }
    return parent->link->sendto(data, size, remotePath);
}

bool SlaveUtpStreamPrivate::close(bool force)
{
    if (state == Socket::UnconnectedState) {
        return true;
    }
    if (state == Socket::ConnectedState && !force && error == Socket::NoError && !finSent) {
        sendPacket(ST_FIN, 0, nullptr, 0, true);
        finSent = true;
    }
    state = Socket::UnconnectedState;
    operations->killall();
    if (parent) {
        parent->unregisterSlave(q_ptr);
        parent = nullptr;
    }
    receivingQueueNotEmpty.set();
    sendingQueueEmpty.set();
    sendingQueueNotFull.set();
    q_ptr->notBusy.set();
    q_ptr->busy.set();
    return true;
}

UtpStream::UtpStream(std::shared_ptr<DatagramLink> link)
    : d_ptr(new MasterUtpStreamPrivate(std::move(link), this))
{
}

UtpStream::UtpStream(UtpStreamPrivate *parent, const DatagramPath &remote, std::uint16_t synConnId,
                     std::uint16_t synSeq)
    : d_ptr(new SlaveUtpStreamPrivate(static_cast<MasterUtpStreamPrivate *>(parent), remote, this, synConnId, synSeq))
{
}

UtpStream::~UtpStream()
{
    delete d_ptr;
}

std::shared_ptr<DatagramLink> UtpStream::link() const
{
    NG_D(const UtpStream);
    const MasterUtpStreamPrivate *master = dynamic_cast<const MasterUtpStreamPrivate *>(d);
    if (master) {
        return master->link;
    }
    const SlaveUtpStreamPrivate *slave = dynamic_cast<const SlaveUtpStreamPrivate *>(d);
    if (slave && slave->parent) {
        return slave->parent->link;
    }
    return std::shared_ptr<DatagramLink>();
}

void UtpStream::setDelayTarget(float milliseconds)
{
    NG_D(UtpStream);
    if (milliseconds > 0) {
        d->delayTargetMs = milliseconds;
    }
}

float UtpStream::delayTarget() const
{
    NG_D(const UtpStream);
    return d->delayTargetMs;
}

void UtpStream::setMaxWindow(std::uint32_t bytes)
{
    NG_D(UtpStream);
    if (bytes >= kMinPayloadSize) {
        d->maxWindowCap = bytes;
        if (d->maxWindow > bytes) {
            d->maxWindow = bytes;
        }
        if (d->ssthresh > bytes) {
            d->ssthresh = bytes;
        }
    }
}

std::uint32_t UtpStream::maxWindow() const
{
    NG_D(const UtpStream);
    return d->maxWindow;
}

void UtpStream::setPacketSize(std::uint32_t bytes)
{
    NG_D(UtpStream);
    if (bytes > kUtpHeaderSize + kMinPayloadSize) {
        const bool stillInitial = (d->maxWindow == d->packetSize && d->slowStart);
        d->packetSize = bytes;
        if (stillInitial) {
            d->maxWindow = bytes;
        }
    }
}

std::uint32_t UtpStream::packetSize() const
{
    NG_D(const UtpStream);
    return d->packetSize;
}

std::uint32_t UtpStream::payloadSizeHint() const
{
    NG_D(const UtpStream);
    return d->effectivePayloadSize();
}

void UtpStream::setReceiveBufferSize(std::uint32_t bytes)
{
    NG_D(UtpStream);
    d->receiveBufferSize = bytes;
}

std::uint32_t UtpStream::receiveBufferSize() const
{
    NG_D(const UtpStream);
    return d->receiveBufferSize;
}

void UtpStream::setIdleTimeout(float seconds)
{
    NG_D(UtpStream);
    if (seconds > 0) {
        d->idleTimeoutSec = seconds;
    }
}

float UtpStream::idleTimeout() const
{
    NG_D(const UtpStream);
    return d->idleTimeoutSec;
}

Socket::SocketError UtpStream::error() const
{
    NG_D(const UtpStream);
    return d->getError();
}

std::string UtpStream::errorString() const
{
    NG_D(const UtpStream);
    return d->getErrorString();
}

bool UtpStream::isValid() const
{
    NG_D(const UtpStream);
    return d->isValid();
}

DatagramPath UtpStream::peerPath() const
{
    NG_D(const UtpStream);
    return d->remotePath;
}

Socket::SocketState UtpStream::state() const
{
    NG_D(const UtpStream);
    return d->state;
}

UtpStream *UtpStream::accept()
{
    NG_D(UtpStream);
    return d->accept();
}

UtpStream *UtpStream::accept(const DatagramPath &remote)
{
    NG_D(UtpStream);
    return d->accept(remote);
}

bool UtpStream::connect(const DatagramPath &remote)
{
    NG_D(UtpStream);
    return d->connect(remote);
}

bool UtpStream::markBound()
{
    NG_D(UtpStream);
    if (d->state != Socket::UnconnectedState) {
        return false;
    }
    d->state = Socket::BoundState;
    return true;
}

void UtpStream::close()
{
    NG_D(UtpStream);
    d->close(false);
}

void UtpStream::abort()
{
    NG_D(UtpStream);
    d->close(true);
}

bool UtpStream::listen(int backlog)
{
    NG_D(UtpStream);
    return d->listen(backlog);
}

int32_t UtpStream::peek(char *data, int32_t size)
{
    NG_D(UtpStream);
    return d->peek(data, size);
}

int32_t UtpStream::recv(char *data, int32_t size)
{
    NG_D(UtpStream);
    return d->recv(data, size, false);
}

int32_t UtpStream::recvall(char *data, int32_t size)
{
    NG_D(UtpStream);
    return d->recv(data, size, true);
}

int32_t UtpStream::send(const char *data, int32_t size)
{
    NG_D(UtpStream);
    const int32_t n = d->send(data, size, false);
    return (n == 0 && !d->isValid()) ? -1 : n;
}

int32_t UtpStream::sendall(const char *data, int32_t size)
{
    NG_D(UtpStream);
    return d->send(data, size, true);
}

std::string UtpStream::recv(int32_t size)
{
    NG_D(UtpStream);
    string bs(size, '\0');
    const int32_t bytes = d->recv(&bs[0], bs.size(), false);
    if (bytes > 0) {
        bs.resize(static_cast<size_t>(bytes));
        return bs;
    }
    return string();
}

std::string UtpStream::recvall(int32_t size)
{
    NG_D(UtpStream);
    string bs(size, '\0');
    const int32_t bytes = d->recv(&bs[0], bs.size(), true);
    if (bytes > 0) {
        bs.resize(static_cast<size_t>(bytes));
        return bs;
    }
    return string();
}

int32_t UtpStream::send(const std::string &data)
{
    NG_D(UtpStream);
    const int32_t n = d->send(data.data(), static_cast<int32_t>(data.size()), false);
    return (n == 0 && !d->isValid()) ? -1 : n;
}

int32_t UtpStream::sendall(const std::string &data)
{
    NG_D(UtpStream);
    return d->send(data.data(), static_cast<int32_t>(data.size()), true);
}

bool UtpStream::feedDatagram(const char *data, int32_t len, const DatagramPath &remote)
{
    NG_D(UtpStream);
    return d->handleDatagram(data, len, remote);
}

bool UtpStream::plaintextLooksCritical(const char *data, int32_t size)
{
    if (!data || size < 1) {
        return false;
    }
    const uint8_t t = static_cast<uint8_t>(data[0]);
    // First byte: [type:4][version:4]. Only version 1 is on the wire.
    if ((t & 0x0f) != kUtpVersion) {
        return false;
    }
    const uint8_t type = packetType(t);
    return type == ST_FIN || type == ST_STATE || type == ST_RESET;
}

class UtpSocketPrivate
{
public:
    UtpSocketPrivate(shared_ptr<DatagramLink> link, shared_ptr<UdpDatagramLink> udp, shared_ptr<UtpStream> stream)
        : link(std::move(link))
        , udp(std::move(udp))
        , stream(std::move(stream))
    {
    }

    shared_ptr<DatagramLink> link;
    shared_ptr<UdpDatagramLink> udp;
    shared_ptr<UtpStream> stream;
    bool ownsFilter = false;
};

static void installUtpFilter(UtpSocket *socket, UtpSocketPrivate *d)
{
    UdpDatagramLink *udp = d->udp.get();
    if (!udp) {
        return;
    }
    udp->setFilter([socket](char *data, int32_t *len, HostAddress *addr, uint16_t *port) {
        return socket->filter(data, len, addr, port);
    });
    d->ownsFilter = true;
}

static void uninstallUtpFilter(UtpSocketPrivate *d)
{
    if (!d->ownsFilter || !d->udp) {
        return;
    }
    d->udp->setFilter({});
    d->ownsFilter = false;
}

static UtpSocketPrivate *makeUtpPrivateRaw(shared_ptr<UdpDatagramLink> udp)
{
    shared_ptr<UtpStream> stream = make_shared<UtpStream>(udp);
    return new UtpSocketPrivate(udp, udp, stream);
}

UtpSocket::UtpSocket(HostAddress::NetworkLayerProtocol protocol)
    : d_ptr(makeUtpPrivateRaw(make_shared<UdpDatagramLink>(protocol)))
{
    installUtpFilter(this, d_ptr);
}

UtpSocket::UtpSocket(intptr_t socketDescriptor)
    : d_ptr(makeUtpPrivateRaw(make_shared<UdpDatagramLink>(socketDescriptor)))
{
    installUtpFilter(this, d_ptr);
}

UtpSocket::UtpSocket(shared_ptr<Socket> rawSocket)
    : d_ptr(makeUtpPrivateRaw(make_shared<UdpDatagramLink>(rawSocket)))
{
    installUtpFilter(this, d_ptr);
}

UtpSocket::UtpSocket(shared_ptr<UtpStream> stream)
    : d_ptr(new UtpSocketPrivate(stream->link(), dynamic_pointer_cast<UdpDatagramLink>(stream->link()), stream))
{
}

UtpSocket *wrapUtpStreamAsSocket(shared_ptr<UtpStream> stream)
{
    if (!stream) {
        return nullptr;
    }
    return new UtpSocket(std::move(stream));
}

UtpSocket::~UtpSocket()
{
    uninstallUtpFilter(d_ptr);
    delete d_ptr;
}

void UtpSocket::setDelayTarget(float milliseconds)
{
    d_ptr->stream->setDelayTarget(milliseconds);
}

float UtpSocket::delayTarget() const
{
    return d_ptr->stream->delayTarget();
}

void UtpSocket::setMaxWindow(uint32_t bytes)
{
    d_ptr->stream->setMaxWindow(bytes);
}

uint32_t UtpSocket::maxWindow() const
{
    return d_ptr->stream->maxWindow();
}

void UtpSocket::setPacketSize(uint32_t bytes)
{
    d_ptr->stream->setPacketSize(bytes);
}

uint32_t UtpSocket::packetSize() const
{
    return d_ptr->stream->packetSize();
}

uint32_t UtpSocket::payloadSizeHint() const
{
    return d_ptr->stream->payloadSizeHint();
}

void UtpSocket::setReceiveBufferSize(uint32_t bytes)
{
    d_ptr->stream->setReceiveBufferSize(bytes);
}

uint32_t UtpSocket::receiveBufferSize() const
{
    return d_ptr->stream->receiveBufferSize();
}

void UtpSocket::setIdleTimeout(float seconds)
{
    d_ptr->stream->setIdleTimeout(seconds);
}

float UtpSocket::idleTimeout() const
{
    return d_ptr->stream->idleTimeout();
}

Socket::SocketError UtpSocket::error() const
{
    return d_ptr->stream->error();
}

string UtpSocket::errorString() const
{
    return d_ptr->stream->errorString();
}

bool UtpSocket::isValid() const
{
    return d_ptr->stream->isValid();
}

HostAddress UtpSocket::localAddress() const
{
    return d_ptr->udp ? d_ptr->udp->localAddress() : HostAddress();
}

uint16_t UtpSocket::localPort() const
{
    return d_ptr->udp ? d_ptr->udp->localPort() : 0;
}

HostAddress UtpSocket::peerAddress() const
{
    return UdpDatagramPath(d_ptr->stream->peerPath()).address();
}

string UtpSocket::peerName() const
{
    return UdpDatagramPath(d_ptr->stream->peerPath()).address().toString();
}

uint16_t UtpSocket::peerPort() const
{
    return UdpDatagramPath(d_ptr->stream->peerPath()).port();
}

Socket::SocketType UtpSocket::type() const
{
    return Socket::UtpSocket;
}

Socket::SocketState UtpSocket::state() const
{
    return d_ptr->stream->state();
}

HostAddress::NetworkLayerProtocol UtpSocket::protocol() const
{
    return d_ptr->udp ? d_ptr->udp->protocol() : HostAddress::UnknownNetworkLayerProtocol;
}

string UtpSocket::localAddressURI() const
{
    const HostAddress &addr = localAddress();
    string host = (addr.protocol() == HostAddress::IPv6Protocol)
            ? utils::formatMessage("[%1]", {addr.toString()})
            : addr.toString();
    return utils::formatMessage("%1:%2", {host, utils::number(localPort())});
}

string UtpSocket::peerAddressURI() const
{
    const HostAddress &addr = peerAddress();
    string host = (addr.protocol() == HostAddress::IPv6Protocol)
            ? utils::formatMessage("[%1]", {addr.toString()})
            : addr.toString();
    return utils::formatMessage("%1:%2", {host, utils::number(peerPort())});
}

UtpSocket *UtpSocket::accept()
{
    return wrapUtpStreamAsSocket(shared_ptr<UtpStream>(d_ptr->stream->accept()));
}

UtpSocket *UtpSocket::accept(const HostAddress &addr, uint16_t port)
{
    return wrapUtpStreamAsSocket(
            shared_ptr<UtpStream>(d_ptr->stream->accept(UdpDatagramPath(addr, port).toPath())));
}

UtpSocket *UtpSocket::accept(const string &hostName, uint16_t port, shared_ptr<SocketDnsCache> dnsCache)
{
    vector<HostAddress> addresses;
    HostAddress t;
    if (t.setAddress(hostName)) {
        addresses.push_back(t);
    } else if (!dnsCache) {
        addresses = Socket::resolve(hostName);
    } else {
        addresses = dnsCache->resolve(hostName);
    }
    const HostAddress::NetworkLayerProtocol prefer = protocol();
    for (const HostAddress &addr : addresses) {
        if (prefer == HostAddress::IPv4Protocol && addr.protocol() == HostAddress::IPv6Protocol) {
            continue;
        }
        if (prefer == HostAddress::IPv6Protocol && addr.protocol() == HostAddress::IPv4Protocol) {
            continue;
        }
        return accept(addr, port);
    }
    return nullptr;
}

bool UtpSocket::bind(const HostAddress &address, uint16_t port, Socket::BindMode mode)
{
    if (!d_ptr->udp || !d_ptr->udp->bind(address, port, mode)) {
        return false;
    }
    return d_ptr->stream->markBound();
}

bool UtpSocket::bind(uint16_t port, Socket::BindMode mode)
{
    if (!d_ptr->udp || !d_ptr->udp->bind(port, mode)) {
        return false;
    }
    return d_ptr->stream->markBound();
}

bool UtpSocket::connect(const HostAddress &addr, uint16_t port)
{
    return d_ptr->stream->connect(UdpDatagramPath(addr, port).toPath());
}

bool UtpSocket::connect(const string &hostName, uint16_t port, shared_ptr<SocketDnsCache> dnsCache)
{
    vector<HostAddress> addresses;
    HostAddress t;
    if (t.setAddress(hostName)) {
        addresses.push_back(t);
    } else if (!dnsCache) {
        addresses = Socket::resolve(hostName);
    } else {
        addresses = dnsCache->resolve(hostName);
    }
    const HostAddress::NetworkLayerProtocol prefer = protocol();
    for (const HostAddress &addr : addresses) {
        if (prefer == HostAddress::IPv4Protocol && addr.protocol() == HostAddress::IPv6Protocol) {
            continue;
        }
        if (prefer == HostAddress::IPv6Protocol && addr.protocol() == HostAddress::IPv4Protocol) {
            continue;
        }
        if (connect(addr, port)) {
            return true;
        }
    }
    return false;
}

void UtpSocket::close()
{
    d_ptr->stream->close();
}

void UtpSocket::abort()
{
    d_ptr->stream->abort();
}

bool UtpSocket::listen(int backlog)
{
    return d_ptr->stream->listen(backlog);
}

bool UtpSocket::setOption(Socket::SocketOption option, int value)
{
    return d_ptr->udp ? d_ptr->udp->setOption(option, value) : false;
}

int UtpSocket::option(Socket::SocketOption option) const
{
    return d_ptr->udp ? d_ptr->udp->option(option) : -1;
}

bool UtpSocket::joinMulticastGroup(const HostAddress &groupAddress, const NetworkInterface &iface)
{
    return d_ptr->udp ? d_ptr->udp->joinMulticastGroup(groupAddress, iface) : false;
}

bool UtpSocket::leaveMulticastGroup(const HostAddress &groupAddress, const NetworkInterface &iface)
{
    return d_ptr->udp ? d_ptr->udp->leaveMulticastGroup(groupAddress, iface) : false;
}

NetworkInterface UtpSocket::multicastInterface() const
{
    return d_ptr->udp ? d_ptr->udp->multicastInterface() : NetworkInterface();
}

bool UtpSocket::setMulticastInterface(const NetworkInterface &iface)
{
    return d_ptr->udp ? d_ptr->udp->setMulticastInterface(iface) : false;
}

int32_t UtpSocket::peek(char *data, int32_t size)
{
    return d_ptr->stream->peek(data, size);
}

int32_t UtpSocket::peekRaw(char *data, int32_t size)
{
    return d_ptr->udp ? d_ptr->udp->peek(data, size) : -1;
}

int32_t UtpSocket::recv(char *data, int32_t size)
{
    return d_ptr->stream->recv(data, size);
}

int32_t UtpSocket::recvall(char *data, int32_t size)
{
    return d_ptr->stream->recvall(data, size);
}

int32_t UtpSocket::send(const char *data, int32_t size)
{
    return d_ptr->stream->send(data, size);
}

int32_t UtpSocket::sendall(const char *data, int32_t size)
{
    return d_ptr->stream->sendall(data, size);
}

string UtpSocket::recv(int32_t size)
{
    return d_ptr->stream->recv(size);
}

string UtpSocket::recvall(int32_t size)
{
    return d_ptr->stream->recvall(size);
}

int32_t UtpSocket::send(const string &data)
{
    return d_ptr->stream->send(data);
}

int32_t UtpSocket::sendall(const string &data)
{
    return d_ptr->stream->sendall(data);
}

bool UtpSocket::filter(char *data, int32_t *len, HostAddress *addr, uint16_t *port)
{
    (void) data;
    (void) len;
    (void) addr;
    (void) port;
    return false;
}

int32_t UtpSocket::udpSend(const char *data, int32_t size, const HostAddress &addr, uint16_t port)
{
    return d_ptr->udp ? d_ptr->udp->sendto(data, size, UdpDatagramPath(addr, port).toPath()) : -1;
}

UtpSocket *UtpSocket::createConnection(const HostAddress &host, uint16_t port, Socket::SocketError *error,
                                       int allowProtocol)
{
    return QTNG_NAMESPACE::createConnection<UtpSocket>(host, port, error, allowProtocol, MakeSocketType<UtpSocket>);
}

UtpSocket *UtpSocket::createConnection(const string &hostName, uint16_t port, Socket::SocketError *error,
                                       shared_ptr<SocketDnsCache> dnsCache, int allowProtocol)
{
    return QTNG_NAMESPACE::createConnection<UtpSocket>(hostName, port, error, dnsCache, allowProtocol, MakeSocketType<UtpSocket>);
}

UtpSocket *UtpSocket::createServer(const HostAddress &host, uint16_t port, int backlog)
{
    return QTNG_NAMESPACE::createServer<UtpSocket>(host, port, backlog, MakeSocketType<UtpSocket>);
}

class UtpSocketLikeImpl : public SocketLike
{
public:
    UtpSocketLikeImpl(shared_ptr<UtpSocket> s)
        : s(s)
    {
    }

    virtual Socket::SocketError error() const override { return s->error(); }
    virtual string errorString() const override { return s->errorString(); }
    virtual bool isValid() const override { return s->isValid(); }
    virtual HostAddress localAddress() const override { return s->localAddress(); }
    virtual uint16_t localPort() const override { return s->localPort(); }
    virtual HostAddress peerAddress() const override { return s->peerAddress(); }
    virtual string peerName() const override { return s->peerName(); }
    virtual uint16_t peerPort() const override { return s->peerPort(); }
    virtual intptr_t fileno() const override { return -1; }
    virtual Socket::SocketType type() const override { return s->type(); }
    virtual Socket::SocketState state() const override { return s->state(); }
    virtual HostAddress::NetworkLayerProtocol protocol() const override { return s->protocol(); }
    virtual string localAddressURI() const override { return s->localAddressURI(); }
    virtual string peerAddressURI() const override { return s->peerAddressURI(); }
    virtual Socket *acceptRaw() override { return nullptr; }
    virtual shared_ptr<SocketLike> accept() override { return asSocketLike(s->accept()); }
    virtual bool bind(const HostAddress &address, uint16_t port, Socket::BindMode mode) override
    {
        return s->bind(address, port, mode);
    }
    virtual bool bind(uint16_t port, Socket::BindMode mode) override { return s->bind(port, mode); }
    virtual bool connect(const HostAddress &addr, uint16_t port) override { return s->connect(addr, port); }
    virtual bool connect(const string &hostName, uint16_t port, shared_ptr<SocketDnsCache> dnsCache) override
    {
        return s->connect(hostName, port, dnsCache);
    }
    virtual void close() override { s->close(); }
    virtual void abort() override { s->abort(); }
    virtual bool listen(int backlog) override { return s->listen(backlog); }
    virtual bool setOption(Socket::SocketOption option, int value) override { return s->setOption(option, value); }
    virtual int option(Socket::SocketOption option) const override { return s->option(option); }
    virtual int32_t peek(char *data, int32_t size) override { return s->peek(data, size); }
    virtual int32_t peekRaw(char *data, int32_t size) override { return s->peekRaw(data, size); }
    virtual int32_t recv(char *data, int32_t size) override { return s->recv(data, size); }
    virtual int32_t recvall(char *data, int32_t size) override { return s->recvall(data, size); }
    virtual int32_t send(const char *data, int32_t size) override { return s->send(data, size); }
    virtual int32_t sendall(const char *data, int32_t size) override { return s->sendall(data, size); }
    virtual string recv(int32_t size) override { return s->recv(size); }
    virtual string recvall(int32_t size) override { return s->recvall(size); }
    virtual int32_t send(const string &data) override { return s->send(data); }
    virtual int32_t sendall(const string &data) override { return s->sendall(data); }

    shared_ptr<UtpSocket> s;
};

shared_ptr<SocketLike> asSocketLike(shared_ptr<UtpSocket> s)
{
    if (!s) {
        return shared_ptr<SocketLike>();
    }
    return make_shared<UtpSocketLikeImpl>(s);
}

shared_ptr<UtpSocket> convertSocketLikeToUtpSocket(shared_ptr<SocketLike> socket)
{
    shared_ptr<UtpSocketLikeImpl> impl = dynamic_pointer_cast<UtpSocketLikeImpl>(socket);
    if (impl) {
        return impl->s;
    }
    return shared_ptr<UtpSocket>();
}

QTNG_NAMESPACE_END