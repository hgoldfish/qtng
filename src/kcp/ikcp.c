//=====================================================================
//
// KCP - A Better ARQ Protocol Implementation
// skywind3000 (at) gmail.com, 2010-2011
//  
// Features:
// + Average RTT reduce 30% - 40% vs traditional ARQ like tcp.
// + Maximum RTT reduce three times vs tcp.
// + Lightweight, distributed as a single source file.
//
//=====================================================================
#include "ikcp.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdio.h>

#define IKCP_FASTACK_CONSERVE

//=====================================================================
// KCP BASIC
//=====================================================================
const IUINT32 IKCP_RTO_NDL = 30;		// no delay min rto
const IUINT32 IKCP_RTO_MIN = 100;		// normal min rto
const IUINT32 IKCP_RTO_DEF = 200;
const IUINT32 IKCP_RTO_MAX = 60000;
const IUINT32 IKCP_CMD_PUSH = 81;		// cmd: push data
const IUINT32 IKCP_CMD_ACK  = 82;		// cmd: ack
const IUINT32 IKCP_CMD_WASK = 83;		// cmd: window probe (ask)
const IUINT32 IKCP_CMD_WINS = 84;		// cmd: window size (tell)
const IUINT32 IKCP_ASK_SEND = 1;		// need to send IKCP_CMD_WASK
const IUINT32 IKCP_ASK_TELL = 2;		// need to send IKCP_CMD_WINS
const IUINT32 IKCP_WND_SND = 32;
const IUINT32 IKCP_WND_RCV = 128;       // must >= max fragment size
const IUINT32 IKCP_MTU_DEF = 1400;
const IUINT32 IKCP_ACK_FAST	= 3;
const IUINT32 IKCP_INTERVAL	= 100;
const IUINT32 IKCP_OVERHEAD = 24;
const IUINT32 IKCP_DEADLINK = 10;
const IUINT32 IKCP_THRESH_INIT = 2;
const IUINT32 IKCP_THRESH_MIN = 2;
const IUINT32 IKCP_PROBE_INIT = 7000;		// 7 secs to probe window size
const IUINT32 IKCP_PROBE_LIMIT = 120000;	// up to 120 secs to probe window
const IUINT32 IKCP_FASTACK_LIMIT = 5;		// max times to trigger fastack


//---------------------------------------------------------------------
// encode / decode
//---------------------------------------------------------------------

/* encode 8 bits unsigned int */
static inline char *ikcp_encode8u(char *p, unsigned char c)
{
	*(unsigned char*)p++ = c;
	return p;
}

/* decode 8 bits unsigned int */
static inline const char *ikcp_decode8u(const char *p, unsigned char *c)
{
	*c = *(unsigned char*)p++;
	return p;
}

/* encode 16 bits unsigned int (lsb) */
static inline char *ikcp_encode16u(char *p, unsigned short w)
{
#if IWORDS_BIG_ENDIAN || IWORDS_MUST_ALIGN
	*(unsigned char*)(p + 0) = (w & 255);
	*(unsigned char*)(p + 1) = (w >> 8);
#else
	memcpy(p, &w, 2);
#endif
	p += 2;
	return p;
}

/* decode 16 bits unsigned int (lsb) */
static inline const char *ikcp_decode16u(const char *p, unsigned short *w)
{
#if IWORDS_BIG_ENDIAN || IWORDS_MUST_ALIGN
	*w = *(const unsigned char*)(p + 1);
	*w = *(const unsigned char*)(p + 0) + (*w << 8);
#else
	memcpy(w, p, 2);
#endif
	p += 2;
	return p;
}

/* encode 32 bits unsigned int (lsb) */
static inline char *ikcp_encode32u(char *p, IUINT32 l)
{
#if IWORDS_BIG_ENDIAN || IWORDS_MUST_ALIGN
	*(unsigned char*)(p + 0) = (unsigned char)((l >>  0) & 0xff);
	*(unsigned char*)(p + 1) = (unsigned char)((l >>  8) & 0xff);
	*(unsigned char*)(p + 2) = (unsigned char)((l >> 16) & 0xff);
	*(unsigned char*)(p + 3) = (unsigned char)((l >> 24) & 0xff);
#else
	memcpy(p, &l, 4);
#endif
	p += 4;
	return p;
}

/* decode 32 bits unsigned int (lsb) */
static inline const char *ikcp_decode32u(const char *p, IUINT32 *l)
{
#if IWORDS_BIG_ENDIAN || IWORDS_MUST_ALIGN
	*l = *(const unsigned char*)(p + 3);
	*l = *(const unsigned char*)(p + 2) + (*l << 8);
	*l = *(const unsigned char*)(p + 1) + (*l << 8);
	*l = *(const unsigned char*)(p + 0) + (*l << 8);
#else 
	memcpy(l, p, 4);
#endif
	p += 4;
	return p;
}

static inline IUINT32 _imin_(IUINT32 a, IUINT32 b) {
	return a <= b ? a : b;
}

static inline IUINT32 _imax_(IUINT32 a, IUINT32 b) {
	return a >= b ? a : b;
}

static inline IUINT32 _ibound_(IUINT32 lower, IUINT32 middle, IUINT32 upper) 
{
	return _imin_(_imax_(lower, middle), upper);
}

static inline long _itimediff(IUINT32 later, IUINT32 earlier) 
{
	return ((IINT32)(later - earlier));
}

//---------------------------------------------------------------------
// manage segment
//---------------------------------------------------------------------
typedef struct IKCPSEG IKCPSEG;

static void* (*ikcp_malloc_hook)(size_t) = NULL;
static void (*ikcp_free_hook)(void *) = NULL;

// internal malloc
static void* ikcp_malloc(size_t size) {
	if (ikcp_malloc_hook) 
		return ikcp_malloc_hook(size);
	return malloc(size);
}

// internal free
static void ikcp_free(void *ptr) {
	if (ikcp_free_hook) {
		ikcp_free_hook(ptr);
	}	else {
		free(ptr);
	}
}

// redefine allocator
void ikcp_allocator(void* (*new_malloc)(size_t), void (*new_free)(void*))
{
	ikcp_malloc_hook = new_malloc;
	ikcp_free_hook = new_free;
}

// allocate a new kcp segment
static IKCPSEG* ikcp_segment_new(ikcpcb *kcp, int size)
{
	if (kcp->seg_alloc) {
		return (IKCPSEG*)kcp->seg_alloc(kcp->seg_alloc_user, sizeof(IKCPSEG) + (size_t)size);
	}
	return (IKCPSEG*)ikcp_malloc(sizeof(IKCPSEG) + size);
}

// delete a segment
static void ikcp_segment_delete(ikcpcb *kcp, IKCPSEG *seg)
{
	if (kcp->seg_free) {
		kcp->seg_free(kcp->seg_alloc_user, seg);
		return;
	}
	ikcp_free(seg);
}

// write log
void ikcp_log(ikcpcb *kcp, int mask, const char *fmt, ...)
{
	char buffer[1024];
	va_list argptr;
	if ((mask & kcp->logmask) == 0 || kcp->writelog == 0) return;
	va_start(argptr, fmt);
	vsnprintf(buffer, sizeof(buffer), fmt, argptr);
	va_end(argptr);
	kcp->writelog(buffer, kcp, kcp->user);
}

// check log mask
static int ikcp_canlog(const ikcpcb *kcp, int mask)
{
	if ((mask & kcp->logmask) == 0 || kcp->writelog == NULL) return 0;
	return 1;
}

// output segment
static int ikcp_output(ikcpcb *kcp, const void *data, int size)
{
	assert(kcp);
	assert(kcp->output);
	if (ikcp_canlog(kcp, IKCP_LOG_OUTPUT)) {
		ikcp_log(kcp, IKCP_LOG_OUTPUT, "[RO] %ld bytes", (long)size);
	}
	if (size == 0) return 0;
	return kcp->output((const char*)data, size, kcp, kcp->user);
}

// output queue
void ikcp_qprint(const char *name, const struct IQUEUEHEAD *head)
{
#if 0
	const struct IQUEUEHEAD *p;
	printf("<%s>: [", name);
	for (p = head->next; p != head; p = p->next) {
		const IKCPSEG *seg = iqueue_entry(p, const IKCPSEG, node);
		printf("(%lu %d)", (unsigned long)seg->sn, (int)(seg->ts % 10000));
		if (p->next != head) printf(",");
	}
	printf("]\n");
#else
    (void) name;
    (void) head;
#endif
}


//---------------------------------------------------------------------
// create a new kcpcb
//---------------------------------------------------------------------
ikcpcb* ikcp_create(IUINT32 conv, void *user)
{
	ikcpcb *kcp = (ikcpcb*)ikcp_malloc(sizeof(struct IKCPCB));
	if (kcp == NULL) return NULL;
	kcp->conv = conv;
	kcp->user = user;
	kcp->snd_una = 0;
	kcp->snd_nxt = 0;
	kcp->rcv_nxt = 0;
	kcp->ts_recent = 0;
	kcp->ts_lastack = 0;
	kcp->ts_probe = 0;
	kcp->probe_wait = 0;
	kcp->snd_wnd = IKCP_WND_SND;
	kcp->rcv_wnd = IKCP_WND_RCV;
	kcp->rmt_wnd = IKCP_WND_RCV;
	kcp->cwnd = 0;
	kcp->incr = 0;
	kcp->probe = 0;
	kcp->mtu = IKCP_MTU_DEF;
	kcp->mss = kcp->mtu - IKCP_OVERHEAD;
	kcp->stream = 0;

	kcp->buffer = (char*)ikcp_malloc((kcp->mtu + IKCP_OVERHEAD) * 3);
	if (kcp->buffer == NULL) {
		ikcp_free(kcp);
		return NULL;
	}

	iqueue_init(&kcp->snd_queue);
	iqueue_init(&kcp->rcv_queue);
	iqueue_init(&kcp->snd_buf);
	iqueue_init(&kcp->rcv_buf);
	kcp->nrcv_buf = 0;
	kcp->nsnd_buf = 0;
	kcp->snd_buf_limit = 0;
	kcp->nrcv_que = 0;
	kcp->nsnd_que = 0;
	kcp->snd_queue_bytes = 0;
	kcp->snd_buf_unsent_bytes = 0;
	kcp->state = 0;
	kcp->acklist = NULL;
	kcp->ackblock = 0;
	kcp->ackcount = 0;
	kcp->last_ack = NULL;
	kcp->last_ack_len = 0;
	kcp->last_ack_cap = 0;
	kcp->last_ack_ts = 0;
	kcp->rcv_slots = NULL;
	kcp->rcv_slot_cap = 0;
	kcp->rcv_live_span = 0;
	kcp->snd_slots = NULL;
	kcp->snd_slot_cap = 0;
	kcp->rx_srtt = 0;
	kcp->rx_rttval = 0;
	kcp->rx_rto = IKCP_RTO_DEF;
	kcp->rx_minrto = IKCP_RTO_MIN;
	kcp->current = 0;
	kcp->interval = IKCP_INTERVAL;
	kcp->ts_flush = IKCP_INTERVAL;
	kcp->nodelay = 0;
	kcp->updated = 0;
	kcp->logmask = 0;
	kcp->ssthresh = IKCP_THRESH_INIT;
	kcp->fastresend = 0;
	kcp->fastlimit = IKCP_FASTACK_LIMIT;
	kcp->nocwnd = 0;
	kcp->xmit = 0;
	kcp->xmit_fast = 0;
	kcp->loss_rto = 0;
	kcp->reorder_retire = 0;
	kcp->reorder_us_max = 0;
	kcp->reorder_samples = 0;
	kcp->sent_segs = 0;
	kcp->reo_gate = 0;
	kcp->reo_wnd = 0;
	kcp->ack_split = 0;
	kcp->ack_dup = 1;
	kcp->out_blocked = 0;
	kcp->xmit_blocked = 0;
	kcp->dead_link = IKCP_DEADLINK;
	kcp->output = NULL;
	kcp->writelog = NULL;

	kcp->seg_alloc_user = NULL;
	kcp->seg_alloc = NULL;
	kcp->seg_free = NULL;

	return kcp;
}


//---------------------------------------------------------------------
// release a new kcpcb
//---------------------------------------------------------------------
void ikcp_release(ikcpcb *kcp)
{
	assert(kcp);
	if (kcp) {
		IKCPSEG *seg;
		while (!iqueue_is_empty(&kcp->snd_buf)) {
			seg = iqueue_entry(kcp->snd_buf.next, IKCPSEG, node);
			iqueue_del(&seg->node);
			ikcp_segment_delete(kcp, seg);
		}
		while (!iqueue_is_empty(&kcp->rcv_buf)) {
			seg = iqueue_entry(kcp->rcv_buf.next, IKCPSEG, node);
			iqueue_del(&seg->node);
			ikcp_segment_delete(kcp, seg);
		}
		while (!iqueue_is_empty(&kcp->snd_queue)) {
			seg = iqueue_entry(kcp->snd_queue.next, IKCPSEG, node);
			iqueue_del(&seg->node);
			ikcp_segment_delete(kcp, seg);
		}
		while (!iqueue_is_empty(&kcp->rcv_queue)) {
			seg = iqueue_entry(kcp->rcv_queue.next, IKCPSEG, node);
			iqueue_del(&seg->node);
			ikcp_segment_delete(kcp, seg);
		}
		if (kcp->buffer) {
			ikcp_free(kcp->buffer);
		}
		if (kcp->acklist) {
			ikcp_free(kcp->acklist);
		}
		if (kcp->last_ack) {
			ikcp_free(kcp->last_ack);
			kcp->last_ack = NULL;
			kcp->last_ack_len = 0;
			kcp->last_ack_cap = 0;
		}
		if (kcp->rcv_slots) {
			ikcp_free(kcp->rcv_slots);
			kcp->rcv_slots = NULL;
			kcp->rcv_slot_cap = 0;
		}
		if (kcp->snd_slots) {
			ikcp_free(kcp->snd_slots);
			kcp->snd_slots = NULL;
			kcp->snd_slot_cap = 0;
		}

		kcp->nrcv_buf = 0;
		kcp->nsnd_buf = 0;
		kcp->nrcv_que = 0;
		kcp->nsnd_que = 0;
		kcp->snd_queue_bytes = 0;
		kcp->snd_buf_unsent_bytes = 0;
		kcp->ackcount = 0;
		kcp->buffer = NULL;
		kcp->acklist = NULL;
		ikcp_free(kcp);
	}
}


//---------------------------------------------------------------------
// set output callback, which will be invoked by kcp
//---------------------------------------------------------------------
void ikcp_setoutput(ikcpcb *kcp, int (*output)(const char *buf, int len,
	ikcpcb *kcp, void *user))
{
	kcp->output = output;
}


static void ikcp_rcv_drain(ikcpcb *kcp);

//---------------------------------------------------------------------
// user/upper level recv: returns size, returns below zero for EAGAIN
//---------------------------------------------------------------------
int ikcp_recv(ikcpcb *kcp, char *buffer, int len)
{
	struct IQUEUEHEAD *p;
	int ispeek = (len < 0)? 1 : 0;
	int peeksize;
	int recover = 0;
	IKCPSEG *seg;
	assert(kcp);

	if (iqueue_is_empty(&kcp->rcv_queue))
		return -1;

	if (len < 0) len = -len;

	peeksize = ikcp_peeksize(kcp);

	if (peeksize < 0) 
		return -2;

	if (peeksize > len) 
		return -3;

	if (kcp->nrcv_que >= kcp->rcv_wnd)
		recover = 1;

	// merge fragment
	for (len = 0, p = kcp->rcv_queue.next; p != &kcp->rcv_queue; ) {
		int fragment;
		seg = iqueue_entry(p, IKCPSEG, node);
		p = p->next;

		if (buffer) {
			memcpy(buffer, seg->data, seg->len);
			buffer += seg->len;
		}

		len += seg->len;
		fragment = seg->frg;

		if (ikcp_canlog(kcp, IKCP_LOG_RECV)) {
			ikcp_log(kcp, IKCP_LOG_RECV, "recv sn=%lu", (unsigned long)seg->sn);
		}

		if (ispeek == 0) {
			iqueue_del(&seg->node);
			ikcp_segment_delete(kcp, seg);
			kcp->nrcv_que--;
		}

		if (fragment == 0) 
			break;
	}

	assert(len == peeksize);

	ikcp_rcv_drain(kcp);

	// fast recover
	if (kcp->nrcv_que < kcp->rcv_wnd && recover) {
		// ready to send back IKCP_CMD_WINS in ikcp_flush
		// tell remote my window size
		kcp->probe |= IKCP_ASK_TELL;
	}

	return len;
}


//---------------------------------------------------------------------
// peek data size
//---------------------------------------------------------------------
int ikcp_peeksize(const ikcpcb *kcp)
{
	struct IQUEUEHEAD *p;
	IKCPSEG *seg;
	int length = 0;

	assert(kcp);

	if (iqueue_is_empty(&kcp->rcv_queue)) return -1;

	seg = iqueue_entry(kcp->rcv_queue.next, IKCPSEG, node);
	if (seg->frg == 0) return seg->len;

	if (kcp->nrcv_que < seg->frg + 1) return -1;

	for (p = kcp->rcv_queue.next; p != &kcp->rcv_queue; p = p->next) {
		seg = iqueue_entry(p, IKCPSEG, node);
		length += seg->len;
		if (seg->frg == 0) break;
	}

	return length;
}


//---------------------------------------------------------------------
// user/upper level send, returns below zero for error
//---------------------------------------------------------------------
int ikcp_send(ikcpcb *kcp, const char *buffer, int len)
{
	IKCPSEG *seg;
	int count, i;
	int sent = 0;

	assert(kcp->mss > 0);
	if (len < 0) return -1;

	// append to previous segment in streaming mode (if possible)
	if (kcp->stream != 0) {
		if (!iqueue_is_empty(&kcp->snd_queue)) {
			IKCPSEG *old = iqueue_entry(kcp->snd_queue.prev, IKCPSEG, node);
			if (old->len < kcp->mss) {
				int capacity = kcp->mss - old->len;
				int extend = (len < capacity)? len : capacity;
				seg = ikcp_segment_new(kcp, old->len + extend);
				assert(seg);
				if (seg == NULL) {
					return -2;
				}
				iqueue_add_tail(&seg->node, &kcp->snd_queue);
				memcpy(seg->data, old->data, old->len);
				if (buffer) {
					memcpy(seg->data + old->len, buffer, extend);
					buffer += extend;
				}
				seg->len = old->len + extend;
				seg->frg = 0;
				kcp->snd_queue_bytes += (IUINT64)extend;
				len -= extend;
				iqueue_del_init(&old->node);
				ikcp_segment_delete(kcp, old);
				sent = extend;
			}
		}
		if (len <= 0) {
			return sent;
		}
	}

	if (len <= (int)kcp->mss) count = 1;
	else count = (len + kcp->mss - 1) / kcp->mss;

	if (count >= (int)IKCP_WND_RCV) {
		if (kcp->stream != 0 && sent > 0) 
			return sent;
		return -2;
	}

	if (count == 0) count = 1;

	// fragment
	for (i = 0; i < count; i++) {
		int size = len > (int)kcp->mss ? (int)kcp->mss : len;
		seg = ikcp_segment_new(kcp, size);
		assert(seg);
		if (seg == NULL) {
			return -2;
		}
		if (buffer && len > 0) {
			memcpy(seg->data, buffer, size);
		}
		seg->len = size;
		seg->frg = (kcp->stream == 0)? (count - i - 1) : 0;
		iqueue_init(&seg->node);
		iqueue_add_tail(&seg->node, &kcp->snd_queue);
		kcp->nsnd_que++;
		kcp->snd_queue_bytes += (IUINT64)size;
		if (buffer) {
			buffer += size;
		}
		len -= size;
		sent += size;
	}

	return sent;
}


//---------------------------------------------------------------------
// parse ack
//---------------------------------------------------------------------
static void ikcp_update_ack(ikcpcb *kcp, IINT32 rtt)
{
	IINT32 rto = 0;
	if (kcp->rx_srtt == 0) {
		kcp->rx_srtt = rtt;
		kcp->rx_rttval = rtt / 2;
	}	else {
		long delta = rtt - kcp->rx_srtt;
		if (delta < 0) delta = -delta;
		kcp->rx_rttval = (3 * kcp->rx_rttval + delta) / 4;
		kcp->rx_srtt = (7 * kcp->rx_srtt + rtt) / 8;
		if (kcp->rx_srtt < 1) kcp->rx_srtt = 1;
	}
	rto = kcp->rx_srtt + _imax_(kcp->interval, 4 * kcp->rx_rttval);
	kcp->rx_rto = _ibound_(kcp->rx_minrto, rto, IKCP_RTO_MAX);
}

static void ikcp_shrink_buf(ikcpcb *kcp)
{
	struct IQUEUEHEAD *p = kcp->snd_buf.next;
	if (p != &kcp->snd_buf) {
		IKCPSEG *seg = iqueue_entry(p, IKCPSEG, node);
		kcp->snd_una = seg->sn;
	}	else {
		kcp->snd_una = kcp->snd_nxt;
	}
}

// Reorder window for the time-gated fast retransmit, in ms. Floor keeps a
// single-path stream close to classic fast retransmit; the srtt cap leaves
// anything slower to the RTO.
static IUINT32 ikcp_reo_wnd(const ikcpcb *kcp)
{
	IUINT32 lo = _imax_(2 * kcp->interval, (IUINT32)kcp->rx_srtt / 8);
	IUINT32 hi = _imax_(lo, (IUINT32)kcp->rx_srtt * 2);
	return _ibound_(lo, kcp->reo_wnd, hi);
}

// Upper-quantile tracker: rises fast (1/4) toward longer holes, decays slowly
// (1/32). A sample is how long a hole lasted after a later segment was acked,
// for a segment whose first copy did arrive: either never resent (genuine
// reorder) or resent and then acked by the original's timestamp (spurious
// resend). The second kind is what pushes the window up; without it the gate
// would only ever see holes shorter than itself and shrink forever.
static void ikcp_reo_sample(ikcpcb *kcp, const IKCPSEG *seg)
{
	IUINT32 d;
	if (!kcp->reo_gate || seg->hole_ts == 0) return;
	if (_itimediff(kcp->current, seg->hole_ts) <= 0) return;
	d = (IUINT32)_itimediff(kcp->current, seg->hole_ts);
	if (d > kcp->reo_wnd) {
		kcp->reo_wnd += (d - kcp->reo_wnd + 3) / 4;
	} else {
		kcp->reo_wnd -= (kcp->reo_wnd - d) / 32;
	}
	if (kcp->rx_srtt > 0 && kcp->reo_wnd > (IUINT32)kcp->rx_srtt * 2) {
		kcp->reo_wnd = (IUINT32)kcp->rx_srtt * 2;
	}
}

// Multipath reorders by the RTT spread between paths (tens of ms), during
// which hundreds of later segments get acked, so a fastack count alone flags
// nearly every segment on the slower path. The hole must also outlive the
// reorder window; a resent segment additionally waits a full srtt + window
// since its last send, since acks of segments sent before the resend say
// nothing about the resend itself.
//
// When IKCP_FASTACK_CONSERVE is defined, hole_ts is only set when the ACK
// timestamp is at least as new as the segment's last send. Peers that do not
// echo the sent timestamp (ACK ts always 0) therefore never open the gate and
// fall back to RTO-only recovery. qtng endpoints always echo ts.
static int ikcp_fast_gate_open(const ikcpcb *kcp, const IKCPSEG *seg, IUINT32 reo)
{
	if (!kcp->reo_gate) return 1;
	if (seg->hole_ts == 0) return 0;
	if (_itimediff(kcp->current, seg->hole_ts) < (IINT32)reo) return 0;
	if (seg->xmit >= 2 && _itimediff(kcp->current, seg->ts) < kcp->rx_srtt + (IINT32)reo) return 0;
	return 1;
}

static void ikcp_note_seg_retired(ikcpcb *kcp, const IKCPSEG *seg)
{
	if (seg->xmit >= 2) {
		kcp->loss_rto++;
	} else if (seg->xmit == 1 && seg->fastack > 0 && seg->first_fastack_ts != 0) {
		IINT32 delay_ms = _itimediff(kcp->current, seg->first_fastack_ts);
		IUINT32 delay_us;
		kcp->reorder_retire++;
		if (delay_ms < 0) delay_ms = 0;
		delay_us = (IUINT32)delay_ms * 1000u;
		if (delay_us > kcp->reorder_us_max) {
			kcp->reorder_us_max = delay_us;
		}
		kcp->reorder_samples++;
	}
}

static IUINT32 ikcp_slot_cap_for(IUINT32 wnd);

static void ikcp_snd_slots_drop(ikcpcb *kcp)
{
	if (kcp->snd_slots != NULL) {
		ikcp_free(kcp->snd_slots);
		kcp->snd_slots = NULL;
	}
	kcp->snd_slot_cap = 0;
}

static int ikcp_snd_slots_ensure(ikcpcb *kcp)
{
	IUINT32 need = kcp->snd_wnd;
	IUINT32 span;
	IUINT32 cap;
	IKCPSEG **slots;
	struct IQUEUEHEAD *p;
	if (kcp->snd_buf_limit > need) {
		need = kcp->snd_buf_limit;
	}
	span = kcp->snd_nxt - kcp->snd_una;
	if (span > need) {
		need = span;
	}
	if (kcp->nsnd_buf > need) {
		need = kcp->nsnd_buf;
	}
	cap = ikcp_slot_cap_for(need);
	if (kcp->snd_slots != NULL && kcp->snd_slot_cap >= cap) {
		return 0;
	}
	slots = (IKCPSEG**)ikcp_malloc(sizeof(IKCPSEG*) * cap);
	if (slots == NULL) {
		return -1;
	}
	memset(slots, 0, sizeof(IKCPSEG*) * cap);
	for (p = kcp->snd_buf.next; p != &kcp->snd_buf; p = p->next) {
		IKCPSEG *seg = iqueue_entry(p, IKCPSEG, node);
		slots[seg->sn & (cap - 1)] = seg;
	}
	if (kcp->snd_slots != NULL) {
		ikcp_free(kcp->snd_slots);
	}
	kcp->snd_slots = slots;
	kcp->snd_slot_cap = cap;
	return 0;
}

static IKCPSEG *ikcp_snd_slot_get(const ikcpcb *kcp, IUINT32 sn)
{
	IKCPSEG *seg;
	if (kcp->snd_slots == NULL || kcp->snd_slot_cap == 0) {
		return NULL;
	}
	seg = kcp->snd_slots[sn & (kcp->snd_slot_cap - 1)];
	if (seg != NULL && seg->sn == sn) {
		return seg;
	}
	return NULL;
}

static void ikcp_snd_slot_clear(ikcpcb *kcp, const IKCPSEG *seg)
{
	if (kcp->snd_slots != NULL && kcp->snd_slot_cap > 0) {
		IUINT32 idx = seg->sn & (kcp->snd_slot_cap - 1);
		if (kcp->snd_slots[idx] == seg) {
			kcp->snd_slots[idx] = NULL;
		}
	}
}

static void ikcp_parse_ack(ikcpcb *kcp, IUINT32 sn, IUINT32 ts)
{
	IKCPSEG *seg = NULL;

	if (_itimediff(sn, kcp->snd_una) < 0 || _itimediff(sn, kcp->snd_nxt) >= 0)
		return;

	if (ikcp_snd_slots_ensure(kcp) == 0) {
		seg = ikcp_snd_slot_get(kcp, sn);
	}	else {
		struct IQUEUEHEAD *p, *next;
		ikcp_snd_slots_drop(kcp);
		for (p = kcp->snd_buf.next; p != &kcp->snd_buf; p = next) {
			IKCPSEG *cur = iqueue_entry(p, IKCPSEG, node);
			next = p->next;
			if (sn == cur->sn) {
				seg = cur;
				break;
			}
			if (_itimediff(sn, cur->sn) < 0) {
				break;
			}
		}
	}
	if (seg != NULL) {
		if (seg->xmit == 1 || _itimediff(ts, seg->ts) < 0) {
			ikcp_reo_sample(kcp, seg);
		}
		if (seg->xmit == 0) kcp->snd_buf_unsent_bytes -= seg->len;
		ikcp_snd_slot_clear(kcp, seg);
		iqueue_del(&seg->node);
		ikcp_note_seg_retired(kcp, seg);
		ikcp_segment_delete(kcp, seg);
		kcp->nsnd_buf--;
	}
}

static void ikcp_parse_una(ikcpcb *kcp, IUINT32 una)
{
	struct IQUEUEHEAD *p, *next;
	for (p = kcp->snd_buf.next; p != &kcp->snd_buf; p = next) {
		IKCPSEG *seg = iqueue_entry(p, IKCPSEG, node);
		next = p->next;
		if (_itimediff(una, seg->sn) > 0) {
			if (seg->xmit == 0) kcp->snd_buf_unsent_bytes -= seg->len;
			ikcp_snd_slot_clear(kcp, seg);
			iqueue_del(p);
			ikcp_note_seg_retired(kcp, seg);
			ikcp_segment_delete(kcp, seg);
			kcp->nsnd_buf--;
		}	else {
			break;
		}
	}
}

static void ikcp_fastack_seg(ikcpcb *kcp, IKCPSEG *seg, IUINT32 ts)
{
#ifdef IKCP_FASTACK_CONSERVE
	if (_itimediff(ts, seg->ts) < 0) {
		return;
	}
#endif
	if (seg->fastack == 0) {
		seg->first_fastack_ts = kcp->current;
	}
	if (seg->hole_ts == 0) {
		seg->hole_ts = kcp->current;
	}
	seg->fastack++;
}

static void ikcp_parse_fastack(ikcpcb *kcp, IUINT32 sn, IUINT32 ts)
{
	struct IQUEUEHEAD *p, *next;

	if (_itimediff(sn, kcp->snd_una) < 0 || _itimediff(sn, kcp->snd_nxt) >= 0)
		return;

	for (p = kcp->snd_buf.next; p != &kcp->snd_buf; p = next) {
		IKCPSEG *seg = iqueue_entry(p, IKCPSEG, node);
		next = p->next;
		if (_itimediff(sn, seg->sn) <= 0) {
			break;
		}
		ikcp_fastack_seg(kcp, seg, ts);
	}
}


//---------------------------------------------------------------------
// ack append
//---------------------------------------------------------------------
// Returns 0 on success, -1 if acklist allocation failed (caller should
// skip this ACK rather than abort the process).
static int ikcp_ack_push(ikcpcb *kcp, IUINT32 sn, IUINT32 ts)
{
	IUINT32 newsize = kcp->ackcount + 1;
	IUINT32 *ptr;

	if (newsize > kcp->ackblock) {
		IUINT32 *acklist;
		IUINT32 newblock;

		for (newblock = 8; newblock < newsize; newblock <<= 1);
		acklist = (IUINT32*)ikcp_malloc(newblock * sizeof(IUINT32) * 2);

		if (acklist == NULL) {
			return -1;
		}

		if (kcp->acklist != NULL) {
			IUINT32 x;
			for (x = 0; x < kcp->ackcount; x++) {
				acklist[x * 2 + 0] = kcp->acklist[x * 2 + 0];
				acklist[x * 2 + 1] = kcp->acklist[x * 2 + 1];
			}
			ikcp_free(kcp->acklist);
		}

		kcp->acklist = acklist;
		kcp->ackblock = newblock;
	}

	ptr = &kcp->acklist[kcp->ackcount * 2];
	ptr[0] = sn;
	ptr[1] = ts;
	kcp->ackcount++;
	return 0;
}

static void ikcp_ack_get(const ikcpcb *kcp, int p, IUINT32 *sn, IUINT32 *ts)
{
	if (sn) sn[0] = kcp->acklist[p * 2 + 0];
	if (ts) ts[0] = kcp->acklist[p * 2 + 1];
}


//---------------------------------------------------------------------
// parse data
//---------------------------------------------------------------------
static IUINT32 ikcp_slot_cap_for(IUINT32 wnd)
{
	IUINT32 cap = 256;
	if (wnd < IKCP_WND_RCV) {
		wnd = IKCP_WND_RCV;
	}
	while (cap < wnd) {
		cap <<= 1;
	}
	return cap;
}

static void ikcp_rcv_slots_drop(ikcpcb *kcp)
{
	if (kcp->rcv_slots != NULL) {
		ikcp_free(kcp->rcv_slots);
		kcp->rcv_slots = NULL;
	}
	kcp->rcv_slot_cap = 0;
}

static int ikcp_rcv_slots_ensure(ikcpcb *kcp)
{
	IUINT32 need = kcp->rcv_wnd;
	IUINT32 cap;
	IKCPSEG **slots;
	struct IQUEUEHEAD *p;
	if (kcp->nrcv_buf > need) {
		need = kcp->nrcv_buf;
	}
	if (kcp->rcv_live_span > need) {
		need = kcp->rcv_live_span;
	}
	cap = ikcp_slot_cap_for(need);
	if (kcp->rcv_slots != NULL && kcp->rcv_slot_cap >= cap) {
		return 0;
	}
	slots = (IKCPSEG**)ikcp_malloc(sizeof(IKCPSEG*) * cap);
	if (slots == NULL) {
		return -1;
	}
	memset(slots, 0, sizeof(IKCPSEG*) * cap);
	for (p = kcp->rcv_buf.next; p != &kcp->rcv_buf; p = p->next) {
		IKCPSEG *seg = iqueue_entry(p, IKCPSEG, node);
		slots[seg->sn & (cap - 1)] = seg;
	}
	if (kcp->rcv_slots != NULL) {
		ikcp_free(kcp->rcv_slots);
	}
	kcp->rcv_slots = slots;
	kcp->rcv_slot_cap = cap;
	return 0;
}

static IKCPSEG *ikcp_rcv_slot_get(const ikcpcb *kcp, IUINT32 sn)
{
	IKCPSEG *seg;
	if (kcp->rcv_slots == NULL || kcp->rcv_slot_cap == 0) {
		return NULL;
	}
	seg = kcp->rcv_slots[sn & (kcp->rcv_slot_cap - 1)];
	if (seg != NULL && seg->sn == sn) {
		return seg;
	}
	return NULL;
}

static IKCPSEG *ikcp_rcv_buf_find(const ikcpcb *kcp, IUINT32 sn)
{
	struct IQUEUEHEAD *p;
	for (p = kcp->rcv_buf.next; p != &kcp->rcv_buf; p = p->next) {
		IKCPSEG *seg = iqueue_entry(p, IKCPSEG, node);
		if (seg->sn == sn) {
			return seg;
		}
	}
	return NULL;
}

static void ikcp_rcv_drain(ikcpcb *kcp)
{
	int slotted = (ikcp_rcv_slots_ensure(kcp) == 0);
	if (!slotted) {
		ikcp_rcv_slots_drop(kcp);
	}
	while (kcp->nrcv_que < kcp->rcv_wnd) {
		IKCPSEG *seg = slotted ? ikcp_rcv_slot_get(kcp, kcp->rcv_nxt)
			: ikcp_rcv_buf_find(kcp, kcp->rcv_nxt);
		if (seg == NULL) {
			break;
		}
		if (slotted) {
			kcp->rcv_slots[seg->sn & (kcp->rcv_slot_cap - 1)] = NULL;
		}
		iqueue_del(&seg->node);
		kcp->nrcv_buf--;
		iqueue_add_tail(&seg->node, &kcp->rcv_queue);
		kcp->nrcv_que++;
		kcp->rcv_nxt++;
		if (kcp->nrcv_buf == 0) {
			kcp->rcv_live_span = 0;
		} else if (kcp->rcv_live_span > 0) {
			kcp->rcv_live_span--;
		}
	}
}

void ikcp_parse_data(ikcpcb *kcp, IKCPSEG *newseg)
{
	IUINT32 sn = newseg->sn;
	IKCPSEG *held;
	IINT32 ahead;
	int slotted;

	if (_itimediff(sn, kcp->rcv_nxt + kcp->rcv_wnd) >= 0 ||
		_itimediff(sn, kcp->rcv_nxt) < 0) {
		ikcp_segment_delete(kcp, newseg);
		return;
	}

	slotted = (ikcp_rcv_slots_ensure(kcp) == 0);
	if (!slotted) {
		ikcp_rcv_slots_drop(kcp);
	}
	held = slotted ? ikcp_rcv_slot_get(kcp, sn) : ikcp_rcv_buf_find(kcp, sn);
	if (held == NULL) {
		iqueue_init(&newseg->node);
		iqueue_add_tail(&newseg->node, &kcp->rcv_buf);
		if (slotted) {
			kcp->rcv_slots[sn & (kcp->rcv_slot_cap - 1)] = newseg;
		}
		kcp->nrcv_buf++;
		ahead = _itimediff(sn, kcp->rcv_nxt);
		if (ahead >= 0 && (IUINT32)ahead + 1 > kcp->rcv_live_span) {
			kcp->rcv_live_span = (IUINT32)ahead + 1;
		}
	}	else {
		ikcp_segment_delete(kcp, newseg);
	}

	ikcp_rcv_drain(kcp);

#if 0
	ikcp_qprint("queue", &kcp->rcv_queue);
	printf("rcv_nxt=%lu\n", kcp->rcv_nxt);
#endif

#if 1
//	printf("snd(buf=%d, queue=%d)\n", kcp->nsnd_buf, kcp->nsnd_que);
//	printf("rcv(buf=%d, queue=%d)\n", kcp->nrcv_buf, kcp->nrcv_que);
#endif
}


//---------------------------------------------------------------------
// input data
//---------------------------------------------------------------------
static int ikcp_ack_datagram_dup(ikcpcb *kcp, const char *raw, long raw_size,
	IUINT32 rto)
{
	if (kcp->last_ack != NULL && kcp->last_ack_len == (IUINT32)raw_size
		&& memcmp(kcp->last_ack, raw, (size_t)raw_size) == 0
		&& _itimediff(kcp->current, kcp->last_ack_ts) >= 0
		&& _itimediff(kcp->current, kcp->last_ack_ts) < (IINT32)rto) {
		return 1;
	}
	if (raw_size > 0 && kcp->last_ack_cap < (IUINT32)raw_size) {
		char *grown = (char*)ikcp_malloc((size_t)raw_size);
		if (grown == NULL) {
			kcp->last_ack_len = 0;
			return 0;
		}
		if (kcp->last_ack != NULL) {
			ikcp_free(kcp->last_ack);
		}
		kcp->last_ack = grown;
		kcp->last_ack_cap = (IUINT32)raw_size;
	}
	if (kcp->last_ack != NULL && raw_size > 0) {
		memcpy(kcp->last_ack, raw, (size_t)raw_size);
		kcp->last_ack_len = (IUINT32)raw_size;
		kcp->last_ack_ts = kcp->current;
	} else {
		kcp->last_ack_len = 0;
	}
	return 0;
}

int ikcp_input(ikcpcb *kcp, const char *data, long size)
{
	const char *raw = data;
	long raw_size = size;
	IUINT32 prev_una = kcp->snd_una;
	IUINT32 ack_rto = kcp->rx_rto;
	IUINT32 maxack = 0, latest_ts = 0;
	int flag = 0;
	int oom = 0;
	int dup_ack = 0;

	if (ikcp_canlog(kcp, IKCP_LOG_INPUT)) {
		ikcp_log(kcp, IKCP_LOG_INPUT, "[RI] %d bytes", (int)size);
	}

	if (data == NULL || (int)size < (int)IKCP_OVERHEAD) return -1;

	while (1) {
		IUINT32 ts, sn, len, una, conv;
		IUINT16 wnd;
		IUINT8 cmd, frg;
		IKCPSEG *seg;

		if (size < (int)IKCP_OVERHEAD) break;

		data = ikcp_decode32u(data, &conv);
		if (conv != kcp->conv) return -1;

		data = ikcp_decode8u(data, &cmd);
		data = ikcp_decode8u(data, &frg);
		data = ikcp_decode16u(data, &wnd);
		data = ikcp_decode32u(data, &ts);
		data = ikcp_decode32u(data, &sn);
		data = ikcp_decode32u(data, &una);
		data = ikcp_decode32u(data, &len);

		size -= IKCP_OVERHEAD;

		if ((long)size < (long)len || (int)len < 0) return -2;

		if (cmd != IKCP_CMD_PUSH && cmd != IKCP_CMD_ACK &&
			cmd != IKCP_CMD_WASK && cmd != IKCP_CMD_WINS) 
			return -3;

		kcp->rmt_wnd = wnd;
		// Sample RTT before parse_una. In-order ACKs carry una=sn+1, so
		// parse_una would delete the segment first and a later parse_ack
		// match would never see it — leaving rx_srtt at 0 on clean paths.
		// Late duplicates have sn < snd_una and are skipped here.
		if (cmd == IKCP_CMD_ACK
			&& _itimediff(sn, kcp->snd_una) >= 0 && _itimediff(sn, kcp->snd_nxt) < 0
			&& _itimediff(kcp->current, ts) >= 0) {
			ikcp_update_ack(kcp, _itimediff(kcp->current, ts));
		}
		ikcp_parse_una(kcp, una);
		ikcp_shrink_buf(kcp);

		if (cmd == IKCP_CMD_ACK) {
			ikcp_parse_ack(kcp, sn, ts);
			ikcp_shrink_buf(kcp);
			if (flag == 0) {
				flag = 1;
				maxack = sn;
				latest_ts = ts;
			} else {
				if (_itimediff(sn, maxack) > 0) {
				#ifndef IKCP_FASTACK_CONSERVE
					maxack = sn;
					latest_ts = ts;
				#else
					if (_itimediff(ts, latest_ts) > 0) {
						maxack = sn;
						latest_ts = ts;
					}
				#endif
				}
			}
			if (ikcp_canlog(kcp, IKCP_LOG_IN_ACK)) {
				ikcp_log(kcp, IKCP_LOG_IN_ACK, 
					"input ack: sn=%lu rtt=%ld rto=%ld reo=%lu", (unsigned long)sn, 
					(long)_itimediff(kcp->current, ts),
					(long)kcp->rx_rto, (unsigned long)ikcp_reo_wnd(kcp));
			}
		}
		else if (cmd == IKCP_CMD_PUSH) {
			if (ikcp_canlog(kcp, IKCP_LOG_IN_DATA)) {
				ikcp_log(kcp, IKCP_LOG_IN_DATA, 
					"input psh: sn=%lu ts=%lu", (unsigned long)sn, (unsigned long)ts);
			}
			if (_itimediff(sn, kcp->rcv_nxt + kcp->rcv_wnd) < 0) {
				/* Ignore ack_push OOM: drop this ACK rather than abort. */
				(void)ikcp_ack_push(kcp, sn, ts);
				if (_itimediff(sn, kcp->rcv_nxt) >= 0) {
					seg = ikcp_segment_new(kcp, len);
					if (seg == NULL) {
						oom = 1;
					} else {
						seg->conv = conv;
						seg->cmd = cmd;
						seg->frg = frg;
						seg->wnd = wnd;
						seg->ts = ts;
						seg->sn = sn;
						seg->una = una;
						seg->len = len;

						if (len > 0) {
							memcpy(seg->data, data, len);
						}

						ikcp_parse_data(kcp, seg);
					}
				}
			}
		}
		else if (cmd == IKCP_CMD_WASK) {
			// ready to send back IKCP_CMD_WINS in ikcp_flush
			// tell remote my window size
			kcp->probe |= IKCP_ASK_TELL;
			if (ikcp_canlog(kcp, IKCP_LOG_IN_PROBE)) {
				ikcp_log(kcp, IKCP_LOG_IN_PROBE, "input probe");
			}
		}
		else if (cmd == IKCP_CMD_WINS) {
			if (ikcp_canlog(kcp, IKCP_LOG_IN_WINS)) {
				ikcp_log(kcp, IKCP_LOG_IN_WINS,
					"input wins: %lu", (unsigned long)(kcp->rmt_wnd));
			}
		}
		else {
			return -3;
		}

		data += len;
		size -= len;
	}

	if (flag != 0) {
		dup_ack = ikcp_ack_datagram_dup(kcp, raw, raw_size, ack_rto);
		if (!dup_ack) {
			ikcp_parse_fastack(kcp, maxack, latest_ts);
		}
	}

	if (_itimediff(kcp->snd_una, prev_una) > 0) {
		if (kcp->cwnd < kcp->rmt_wnd) {
			IUINT32 mss = kcp->mss;
			if (kcp->cwnd < kcp->ssthresh) {
				kcp->cwnd++;
				kcp->incr += mss;
			}	else {
				if (kcp->incr < mss) kcp->incr = mss;
				kcp->incr += (mss * mss) / kcp->incr + (mss / 16);
				if ((kcp->cwnd + 1) * mss <= kcp->incr) {
				#if 1
					kcp->cwnd = (kcp->incr + mss - 1) / ((mss > 0)? mss : 1);
				#else
					kcp->cwnd++;
				#endif
				}
			}
			if (kcp->cwnd > kcp->rmt_wnd) {
				kcp->cwnd = kcp->rmt_wnd;
				kcp->incr = kcp->rmt_wnd * mss;
			}
		}
	}

	return oom ? -2 : 0;
}

//---------------------------------------------------------------------
// encode segment (static)
//---------------------------------------------------------------------
static char *ikcp_encode_seg(char *ptr, const IKCPSEG *seg)
{
	ptr = ikcp_encode32u(ptr, seg->conv);
	ptr = ikcp_encode8u(ptr, (IUINT8)seg->cmd);
	ptr = ikcp_encode8u(ptr, (IUINT8)seg->frg);
	ptr = ikcp_encode16u(ptr, (IUINT16)seg->wnd);
	ptr = ikcp_encode32u(ptr, seg->ts);
	ptr = ikcp_encode32u(ptr, seg->sn);
	ptr = ikcp_encode32u(ptr, seg->una);
	ptr = ikcp_encode32u(ptr, seg->len);
	return ptr;
}

static int ikcp_wnd_unused(const ikcpcb *kcp)
{
	if (kcp->nrcv_que < kcp->rcv_wnd) {
		return (int)(kcp->rcv_wnd - kcp->nrcv_que);
	}
	return 0;
}

//---------------------------------------------------------------------
// flush bookkeeping for IKCP_OUTPUT_WOULDBLOCK
//---------------------------------------------------------------------
#define IKCP_SENT_FIRST		0
#define IKCP_SENT_RTO		1
#define IKCP_SENT_FAST		2
// Segments that may share one output buffer; a full table forces an output.
#define IKCP_PENDING_MAX	64

typedef struct IKCPPENDING {
	IKCPSEG *seg;
	IUINT32 xmit, resendts, rto, fastack, ts, wnd, una;
	int kind;
} IKCPPENDING;

static void ikcp_pending_rollback(ikcpcb *kcp, const IKCPPENDING *pend)
{
	IKCPSEG *seg = pend->seg;
	seg->xmit = pend->xmit;
	seg->resendts = pend->resendts;
	seg->rto = pend->rto;
	seg->fastack = pend->fastack;
	seg->ts = pend->ts;
	seg->wnd = pend->wnd;
	seg->una = pend->una;
	if (pend->kind == IKCP_SENT_FIRST) {
		kcp->sent_segs--;
		kcp->snd_buf_unsent_bytes += seg->len;
	}
	else if (pend->kind == IKCP_SENT_RTO) kcp->xmit--;
	else kcp->xmit_fast--;
}

// Outputs the buffer; on IKCP_OUTPUT_WOULDBLOCK rolls back every segment in
// it. Returns non-zero when the link refused the buffer.
static int ikcp_output_pending(ikcpcb *kcp, const char *buffer, int size,
	IKCPPENDING *pend, int *npend)
{
	int i, blocked;
	blocked = (ikcp_output(kcp, buffer, size) == IKCP_OUTPUT_WOULDBLOCK);
	if (blocked) {
		for (i = 0; i < *npend; i++) ikcp_pending_rollback(kcp, &pend[i]);
		kcp->out_blocked = 1;
		kcp->xmit_blocked++;
	}
	*npend = 0;
	return blocked;
}

// Returns non-zero when the link refused the control datagram. Caller must
// keep any unacked control state (e.g. ackcount) so the next flush can retry.
static int ikcp_flush_control(ikcpcb *kcp, char **pptr, char *buffer)
{
	int size = (int)(*pptr - buffer);
	if (size <= 0) return 0;
	if (ikcp_output(kcp, buffer, size) == IKCP_OUTPUT_WOULDBLOCK) {
		*pptr = buffer;
		return 1;
	}
	*pptr = buffer;
	return 0;
}


//---------------------------------------------------------------------
// ikcp_flush
//---------------------------------------------------------------------
void ikcp_flush(ikcpcb *kcp)
{
	IUINT32 current = kcp->current;
	char *buffer = kcp->buffer;
	char *ptr = buffer;
	int count, size, i;
	IUINT32 resent, cwnd;
	IUINT32 rtomin, reo;
	struct IQUEUEHEAD *p;
	int change = 0;
	int lost = 0;
	int blocked = 0;
	int npend = 0;
	IKCPPENDING pend[IKCP_PENDING_MAX];
	IKCPSEG seg;

	// 'ikcp_update' haven't been called. 
	if (kcp->updated == 0) return;

	kcp->out_blocked = 0;

	seg.conv = kcp->conv;
	seg.cmd = IKCP_CMD_ACK;
	seg.frg = 0;
	seg.wnd = (IUINT32)ikcp_wnd_unused(kcp);
	seg.una = kcp->rcv_nxt;
	seg.len = 0;
	seg.sn = 0;
	seg.ts = 0;

	count = kcp->ackcount;
	{
	int ack_blocked = 0;
	int copies = 1;
	int copy;
	int isolate_ack = kcp->ack_split || copies > 1;
	for (copy = 0; copy < copies && !ack_blocked; copy++) {
		if (copy > 0) {
			ptr = buffer;
		}
		for (i = 0; i < count; i++) {
			size = (int)(ptr - buffer);
			if (size + (int)IKCP_OVERHEAD > (int)kcp->mtu) {
				if (isolate_ack) {
					if (ikcp_flush_control(kcp, &ptr, buffer)) {
						ack_blocked = 1;
						break;
					}
				} else {
					ikcp_output(kcp, buffer, size);
					ptr = buffer;
				}
			}
			ikcp_ack_get(kcp, i, &seg.sn, &seg.ts);
			ptr = ikcp_encode_seg(ptr, &seg);
		}
		if (ack_blocked) {
			break;
		}
		if (isolate_ack) {
			if (ikcp_flush_control(kcp, &ptr, buffer)) {
				ack_blocked = 1;
			}
		}
	}
	if (!ack_blocked) {
		kcp->ackcount = 0;
	}
	}

	// probe window size (if remote window size equals zero)
	if (kcp->rmt_wnd == 0) {
		if (kcp->probe_wait == 0) {
			kcp->probe_wait = IKCP_PROBE_INIT;
			kcp->ts_probe = kcp->current + kcp->probe_wait;
		}	
		else {
			if (_itimediff(kcp->current, kcp->ts_probe) >= 0) {
				if (kcp->probe_wait < IKCP_PROBE_INIT) 
					kcp->probe_wait = IKCP_PROBE_INIT;
				kcp->probe_wait += kcp->probe_wait / 2;
				if (kcp->probe_wait > IKCP_PROBE_LIMIT)
					kcp->probe_wait = IKCP_PROBE_LIMIT;
				kcp->ts_probe = kcp->current + kcp->probe_wait;
				kcp->probe |= IKCP_ASK_SEND;
			}
		}
	}	else {
		kcp->ts_probe = 0;
		kcp->probe_wait = 0;
	}

	// flush window probing commands
	if (kcp->probe & IKCP_ASK_SEND) {
		seg.cmd = IKCP_CMD_WASK;
		size = (int)(ptr - buffer);
		if (size + (int)IKCP_OVERHEAD > (int)kcp->mtu) {
			ikcp_output(kcp, buffer, size);
			ptr = buffer;
		}
		ptr = ikcp_encode_seg(ptr, &seg);
	}

	// flush window probing commands
	if (kcp->probe & IKCP_ASK_TELL) {
		seg.cmd = IKCP_CMD_WINS;
		seg.wnd = (IUINT32)ikcp_wnd_unused(kcp);
		seg.len = 0;
		size = (int)(ptr - buffer);
		if (size + (int)IKCP_OVERHEAD > (int)kcp->mtu) {
			ikcp_output(kcp, buffer, size);
			ptr = buffer;
		}
		ptr = ikcp_encode_seg(ptr, &seg);
	}

	if (kcp->ack_split) {
		if (!ikcp_flush_control(kcp, &ptr, buffer)) {
			kcp->probe = 0;
		}
	} else {
		kcp->probe = 0;
	}

	// calculate window size
	cwnd = _imin_(kcp->snd_wnd, kcp->rmt_wnd);
	if (kcp->nocwnd == 0) cwnd = _imin_(kcp->cwnd, cwnd);

	// move data from snd_queue to snd_buf
	while (_itimediff(kcp->snd_nxt, kcp->snd_una + cwnd) < 0) {
		IKCPSEG *newseg;
		if (iqueue_is_empty(&kcp->snd_queue)) break;
		if (kcp->snd_buf_limit > 0 && kcp->nsnd_buf >= kcp->snd_buf_limit) break;

		newseg = iqueue_entry(kcp->snd_queue.next, IKCPSEG, node);

		iqueue_del(&newseg->node);
		iqueue_add_tail(&newseg->node, &kcp->snd_buf);
		kcp->nsnd_que--;
		kcp->nsnd_buf++;

		newseg->conv = kcp->conv;
		newseg->cmd = IKCP_CMD_PUSH;
		newseg->wnd = seg.wnd;
		newseg->ts = current;
		newseg->sn = kcp->snd_nxt++;
		if (ikcp_snd_slots_ensure(kcp) == 0) {
			kcp->snd_slots[newseg->sn & (kcp->snd_slot_cap - 1)] = newseg;
		}	else {
			ikcp_snd_slots_drop(kcp);
		}
		newseg->una = kcp->rcv_nxt;
		newseg->resendts = current;
		newseg->rto = kcp->rx_rto;
		newseg->fastack = 0;
		newseg->xmit = 0;
		kcp->snd_queue_bytes -= newseg->len;
		kcp->snd_buf_unsent_bytes += newseg->len;
		newseg->first_fastack_ts = 0;
		newseg->hole_ts = 0;
	}

	// calculate resent
	resent = (kcp->fastresend > 0)? (IUINT32)kcp->fastresend : 0xffffffff;
	rtomin = (kcp->nodelay == 0)? (kcp->rx_rto >> 3) : 0;
	reo = kcp->reo_gate ? ikcp_reo_wnd(kcp) : 0;

	// flush data segments
	{
	int lost_at_buf = lost;
	int change_at_buf = change;
	int buf_dead = 0;
	for (p = kcp->snd_buf.next; p != &kcp->snd_buf; p = p->next) {
		IKCPSEG *segment = iqueue_entry(p, IKCPSEG, node);
		IKCPPENDING cur;
		int needsend = 0;
		cur.seg = segment;
		cur.xmit = segment->xmit;
		cur.resendts = segment->resendts;
		cur.rto = segment->rto;
		cur.fastack = segment->fastack;
		cur.ts = segment->ts;
		cur.wnd = segment->wnd;
		cur.una = segment->una;
		cur.kind = IKCP_SENT_FIRST;
		if (segment->xmit == 0) {
			needsend = 1;
			segment->xmit++;
			kcp->snd_buf_unsent_bytes -= segment->len;
			kcp->sent_segs++;
			segment->rto = kcp->rx_rto;
			segment->resendts = current + segment->rto + rtomin;
		}
		else if (_itimediff(current, segment->resendts) >= 0) {
			needsend = 1;
			cur.kind = IKCP_SENT_RTO;
			segment->xmit++;
			kcp->xmit++;
			if (kcp->nodelay == 0) {
				segment->rto += _imax_(segment->rto, (IUINT32)kcp->rx_rto);
			}	else {
				IINT32 step = (kcp->nodelay < 2)? 
					((IINT32)(segment->rto)) : kcp->rx_rto;
				segment->rto += step / 2;
			}
			segment->resendts = current + segment->rto;
			lost = 1;
		}
		else if (segment->fastack >= resent
				&& ((int)segment->xmit <= kcp->fastlimit || kcp->fastlimit <= 0)
				&& ikcp_fast_gate_open(kcp, segment, reo)) {
			needsend = 1;
			cur.kind = IKCP_SENT_FAST;
			segment->xmit++;
			kcp->xmit_fast++;
			segment->fastack = 0;
			segment->resendts = current + segment->rto;
			change++;
		}

		if (needsend) {
			int need;
			segment->ts = current;
			segment->wnd = seg.wnd;
			segment->una = kcp->rcv_nxt;

			size = (int)(ptr - buffer);
			need = IKCP_OVERHEAD + segment->len;

			if (size + need > (int)kcp->mtu || npend == IKCP_PENDING_MAX) {
				blocked = ikcp_output_pending(kcp, buffer, size, pend, &npend);
				ptr = buffer;
				if (blocked) {
					lost = lost_at_buf;
					change = change_at_buf;
					ikcp_pending_rollback(kcp, &cur);
					buf_dead = 0;
					break;
				}
				if (buf_dead) {
					kcp->state = (IUINT32)-1;
					buf_dead = 0;
				}
				lost_at_buf = lost;
				change_at_buf = change;
			}

			ptr = ikcp_encode_seg(ptr, segment);

			if (segment->len > 0) {
				memcpy(ptr, segment->data, segment->len);
				ptr += segment->len;
			}
			pend[npend++] = cur;
			if (segment->xmit >= kcp->dead_link) {
				buf_dead = 1;
			}
		}
	}

	// flash remain segments
	size = (int)(ptr - buffer);
	if (size > 0) {
		blocked = ikcp_output_pending(kcp, buffer, size, pend, &npend);
		if (blocked) {
			lost = lost_at_buf;
			change = change_at_buf;
		} else if (buf_dead) {
			kcp->state = (IUINT32)-1;
		}
	}
	}

	// update ssthresh
	if (change) {
		IUINT32 inflight = kcp->snd_nxt - kcp->snd_una;
		kcp->ssthresh = inflight / 2;
		if (kcp->ssthresh < IKCP_THRESH_MIN)
			kcp->ssthresh = IKCP_THRESH_MIN;
		kcp->cwnd = kcp->ssthresh + resent;
		kcp->incr = kcp->cwnd * kcp->mss;
	}

	if (lost) {
		kcp->ssthresh = cwnd / 2;
		if (kcp->ssthresh < IKCP_THRESH_MIN)
			kcp->ssthresh = IKCP_THRESH_MIN;
		kcp->cwnd = 1;
		kcp->incr = kcp->mss;
	}

	if (kcp->cwnd < 1) {
		kcp->cwnd = 1;
		kcp->incr = kcp->mss;
	}
}


//---------------------------------------------------------------------
// update state (call it repeatedly, every 10ms-100ms), or you can ask 
// ikcp_check when to call it again (without ikcp_input/_send calling).
// 'current' - current timestamp in millisec. 
//---------------------------------------------------------------------
void ikcp_update(ikcpcb *kcp, IUINT32 current)
{
	IINT32 slap;

	kcp->current = current;

	if (kcp->updated == 0) {
		kcp->updated = 1;
		kcp->ts_flush = kcp->current;
	}

	slap = _itimediff(kcp->current, kcp->ts_flush);

	if (slap >= 10000 || slap < -10000) {
		kcp->ts_flush = kcp->current;
		slap = 0;
	}

	if (slap >= 0) {
		kcp->ts_flush += kcp->interval;
		if (_itimediff(kcp->current, kcp->ts_flush) >= 0) {
			kcp->ts_flush = kcp->current + kcp->interval;
		}
		ikcp_flush(kcp);
	}
}


//---------------------------------------------------------------------
// Determine when should you invoke ikcp_update:
// returns when you should invoke ikcp_update in millisec, if there 
// is no ikcp_input/_send calling. you can call ikcp_update in that
// time, instead of call update repeatly.
// Important to reduce unnacessary ikcp_update invoking. use it to 
// schedule ikcp_update (eg. implementing an epoll-like mechanism, 
// or optimize ikcp_update when handling massive kcp connections)
//---------------------------------------------------------------------
IUINT32 ikcp_check(const ikcpcb *kcp, IUINT32 current)
{
	IUINT32 ts_flush = kcp->ts_flush;
	IINT32 tm_flush = 0x7fffffff;
	IINT32 tm_packet = 0x7fffffff;
	IUINT32 minimal = 0;
	struct IQUEUEHEAD *p;

	if (kcp->updated == 0) {
		return current;
	}

	if (_itimediff(current, ts_flush) >= 10000 ||
		_itimediff(current, ts_flush) < -10000) {
		ts_flush = current;
	}

	if (_itimediff(current, ts_flush) >= 0) {
		return current;
	}

	tm_flush = _itimediff(ts_flush, current);

	// Segments left behind by a refused output are due already; retry them on
	// the flush cadence instead of asking to be called again immediately.
	if (kcp->out_blocked) {
		minimal = (IUINT32)tm_flush;
		if (minimal >= kcp->interval) minimal = kcp->interval;
		return current + minimal;
	}

	for (p = kcp->snd_buf.next; p != &kcp->snd_buf; p = p->next) {
		const IKCPSEG *seg = iqueue_entry(p, const IKCPSEG, node);
		IINT32 diff = _itimediff(seg->resendts, current);
		if (diff <= 0) {
			return current;
		}
		if (diff < tm_packet) tm_packet = diff;
	}

	minimal = (IUINT32)(tm_packet < tm_flush ? tm_packet : tm_flush);
	if (minimal >= kcp->interval) minimal = kcp->interval;

	return current + minimal;
}



int ikcp_setmtu(ikcpcb *kcp, int mtu)
{
	char *buffer;
	if (mtu < 50 || mtu < (int)IKCP_OVERHEAD) 
		return -1;
	buffer = (char*)ikcp_malloc((mtu + IKCP_OVERHEAD) * 3);
	if (buffer == NULL) 
		return -2;
	kcp->mtu = mtu;
	kcp->mss = kcp->mtu - IKCP_OVERHEAD;
	ikcp_free(kcp->buffer);
	kcp->buffer = buffer;
	return 0;
}

int ikcp_interval(ikcpcb *kcp, int interval)
{
	if (interval > 5000) interval = 5000;
	else if (interval < 10) interval = 10;
	kcp->interval = interval;
	return 0;
}

int ikcp_nodelay(ikcpcb *kcp, int nodelay, int interval, int resend, int nc)
{
	if (nodelay >= 0) {
		kcp->nodelay = nodelay;
		if (nodelay) {
			kcp->rx_minrto = IKCP_RTO_NDL;	
		}	
		else {
			kcp->rx_minrto = IKCP_RTO_MIN;
		}
	}
	if (interval >= 0) {
		if (interval > 5000) interval = 5000;
		else if (interval < 10) interval = 10;
		kcp->interval = interval;
	}
	if (resend >= 0) {
		kcp->fastresend = resend;
	}
	if (nc >= 0) {
		kcp->nocwnd = nc;
	}
	return 0;
}


int ikcp_wndsize(ikcpcb *kcp, int sndwnd, int rcvwnd)
{
	if (kcp) {
		IUINT32 maxwnd = 0xFFFFu;
		if (sndwnd > 0) {
			kcp->snd_wnd = _imin_((IUINT32)sndwnd, maxwnd);
		}
		if (rcvwnd > 0) {   // must >= max fragment size
			kcp->rcv_wnd = _imax_(_imin_((IUINT32)rcvwnd, maxwnd), IKCP_WND_RCV);
			if (ikcp_rcv_slots_ensure(kcp) != 0) {
				ikcp_rcv_slots_drop(kcp);
			}
		}
	}
	return 0;
}

int ikcp_waitsnd(const ikcpcb *kcp)
{
	return kcp->nsnd_buf + kcp->nsnd_que;
}


// read conv
IUINT32 ikcp_getconv(const void *ptr)
{
	IUINT32 conv;
	ikcp_decode32u((const char*)ptr, &conv);
	return conv;
}

void ikcp_set_segment_allocator(ikcpcb *kcp, void *user,
	void *(*alloc_fn)(void *, size_t),
	void (*free_fn)(void *, void *))
{
	if (kcp == NULL) return;
	kcp->seg_alloc_user = user;
	kcp->seg_alloc = alloc_fn;
	kcp->seg_free = free_fn;
}


