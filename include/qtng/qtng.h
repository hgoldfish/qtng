#ifndef QTNG_QTNG_H
#define QTNG_QTNG_H

#include "qtng/coroutine.h"
#include "qtng/locks.h"
#include "qtng/eventloop.h"
#include "qtng/socket.h"
#include "qtng/local_socket.h"
#include "qtng/socket_utils.h"
#include "qtng/http.h"
#include "qtng/http_proxy.h"
#include "qtng/http_utils.h"
#include "qtng/http_cookie.h"
#include "qtng/socks5_proxy.h"
#include "qtng/msgpack.h"
#include "qtng/bencode.h"
#include "qtng/httpd.h"
#include "qtng/junction.h"
#include "qtng/udp.h"
#include "qtng/kcp.h"
#include "qtng/utp.h"
#include "qtng/stp.h"
#include "qtng/socket_server.h"
#include "qtng/network_interface.h"
#include "qtng/websocket.h"
#include "qtng/mqtt.h"
#include "qtng/lmdb.h"
#include "qtng/kademlia.h"
#include "qtng/stun.h"
#include "qtng/turn.h"
#include "qtng/mdns.h"
#ifndef QTNG_NO_BT
#  include "qtng/bt.h"
#endif
#include "qtng/random.h"

#ifndef QTNG_NO_CRYPTO
#  ifndef QTNG_NO_QUIC
#    include "qtng/quic.h"
#  endif
#  include "qtng/ssl.h"
#  include "qtng/cipher.h"
#  include "qtng/pkey.h"
#  include "qtng/certificate.h"
#  include "qtng/noise.h"
#  include "qtng/aead.h"
#  ifndef QTNG_NO_SSH
#    include "qtng/ssh.h"
#  endif
#endif
#include "qtng/md.h"

#include "qtng/utils/slice_ring_buffer.h"

#ifdef QTNG_HAVE_ZLIB
#  include "qtng/gzip.h"
#endif
#ifdef QTNG_HAVE_ZSTD
#  include "qtng/zstd.h"
#endif

#include "qtng/data_channel.h"
#include "qtng/multi_stream.h"

#ifndef QTNG_NO_TYPES
// The installed tree of a QTNG_WITH_TYPES=OFF build has no types headers, and a
// non-CMake consumer would not get the QTNG_NO_TYPES definition. __has_include keeps
// the umbrella header self-consistent in that case; an explicit QTNG_NO_TYPES still
// wins for in-tree consumption.
#  if defined(__has_include)
#    if __has_include("qtng/types/json.h")
#      include "qtng/types/string.h"
#      include "qtng/types/bytes.h"
#      include "qtng/types/string_builder.h"
#      include "qtng/types/json.h"
#    endif
#  else
#    include "qtng/types/string.h"
#    include "qtng/types/bytes.h"
#    include "qtng/types/string_builder.h"
#    include "qtng/types/json.h"
#  endif
#endif

#endif  // QTNG_QTNG_H
