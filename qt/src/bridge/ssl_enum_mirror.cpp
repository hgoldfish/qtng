#include "crypto.h"
#include "ssl.h"

#include "qtng/crypto.h"
#include "qtng/ssl.h"

// The Qt binding keeps its own copy of the core Ssl enums (qt/include/*.h) and converts
// between the copies with static_cast, so a value that drifts on one side silently maps
// to the wrong enumerator at runtime. A revoked certificate surfaced as
// SslError::CertificateExpired instead of SslError::CertificateRevoked is a security
// diagnosis no test would notice, and the user only sees the enum name through
// SslSocket::sslErrors().
//
// This is one global invariant, not a property of the file that happens to cast, so it is
// checked in its own translation unit and compiled unconditionally. Putting it in a header
// would make the guard depend on every casting file remembering to include it, and a
// routine "remove unused include" cleanup would then delete the check without a word.
//
// No QTNG_NO_CRYPTO guard on purpose: the core headers declare these enums in every
// configuration (bridge/core_access.h is what hides them from the crypto-disabled build),
// so enum drift stays visible even when TLS itself is compiled out.
//
// C++17 cannot count enumerators, so a value added to one header only is never compared
// here; adding the comparison stays a manual step. The set is driven by what both headers
// expose, not by which casts exist today: SslOption is asserted even though nothing casts
// it yet, because it is public API in both headers and a drift would be just as silent.
//
// What this file cannot check: the container types differ on purpose (Qt builds SslOptions
// from Q_DECLARE_FLAGS, core aliases it to int). The enumerator values are asserted, the
// wrapper types are not comparable with static_assert.
//
// Scope: Ssl enums only, matching the file name. The binding mirrors and casts many other
// core enums with the same unguarded pattern -- Socket::SocketError, Socket::SocketOption,
// Socket::BindFlag, HostAddress::NetworkLayerProtocol and others -- and none of them are
// checked here. Widening the guard is a separate change (another translation unit, or a
// rename of this one); do not read a passing build as "every mirrored enum agrees".

#define QTNG_ASSERT_MIRRORED(enumScope, name)                                   \
    static_assert(static_cast<int>(QTNETWORKNG_NAMESPACE::enumScope::name)      \
                          == static_cast<int>(QTNG_NAMESPACE::enumScope::name), \
                  #enumScope "::" #name " does not match the qtng core enumerator")

QTNG_ASSERT_MIRRORED(Ssl, Pem);
QTNG_ASSERT_MIRRORED(Ssl, Der);

QTNG_ASSERT_MIRRORED(Ssl, UnknownProtocol);
QTNG_ASSERT_MIRRORED(Ssl, SslV2);
QTNG_ASSERT_MIRRORED(Ssl, SslV3);
QTNG_ASSERT_MIRRORED(Ssl, TlsV1_0);
QTNG_ASSERT_MIRRORED(Ssl, TlsV1_0OrLater);
QTNG_ASSERT_MIRRORED(Ssl, TlsV1_1);
QTNG_ASSERT_MIRRORED(Ssl, TlsV1_1OrLater);
QTNG_ASSERT_MIRRORED(Ssl, TlsV1_2);
QTNG_ASSERT_MIRRORED(Ssl, TlsV1_2OrLater);
QTNG_ASSERT_MIRRORED(Ssl, TlsV1_3);
QTNG_ASSERT_MIRRORED(Ssl, AnyProtocol);
QTNG_ASSERT_MIRRORED(Ssl, TlsV1SslV3);
QTNG_ASSERT_MIRRORED(Ssl, SecureProtocols);
QTNG_ASSERT_MIRRORED(Ssl, TlsV1);

QTNG_ASSERT_MIRRORED(Ssl, VerifyNone);
QTNG_ASSERT_MIRRORED(Ssl, QueryPeer);
QTNG_ASSERT_MIRRORED(Ssl, VerifyPeer);
QTNG_ASSERT_MIRRORED(Ssl, AutoVerifyPeer);

QTNG_ASSERT_MIRRORED(Ssl, PreferPostQuantum);
QTNG_ASSERT_MIRRORED(Ssl, RequirePostQuantum);
QTNG_ASSERT_MIRRORED(Ssl, DisablePostQuantum);

QTNG_ASSERT_MIRRORED(Ssl, SslOptionDisableEmptyFragments);
QTNG_ASSERT_MIRRORED(Ssl, SslOptionDisableSessionTickets);
QTNG_ASSERT_MIRRORED(Ssl, SslOptionDisableCompression);
QTNG_ASSERT_MIRRORED(Ssl, SslOptionDisableServerNameIndication);
QTNG_ASSERT_MIRRORED(Ssl, SslOptionDisableLegacyRenegotiation);
QTNG_ASSERT_MIRRORED(Ssl, SslOptionDisableSessionSharing);
QTNG_ASSERT_MIRRORED(Ssl, SslOptionDisableSessionPersistence);
QTNG_ASSERT_MIRRORED(Ssl, SslOptionDisableServerCipherPreference);

QTNG_ASSERT_MIRRORED(SslError, NoError);
QTNG_ASSERT_MIRRORED(SslError, UnableToGetIssuerCertificate);
QTNG_ASSERT_MIRRORED(SslError, UnableToDecryptCertificateSignature);
QTNG_ASSERT_MIRRORED(SslError, UnableToDecodeIssuerPublicKey);
QTNG_ASSERT_MIRRORED(SslError, CertificateSignatureFailed);
QTNG_ASSERT_MIRRORED(SslError, CertificateNotYetValid);
QTNG_ASSERT_MIRRORED(SslError, CertificateExpired);
QTNG_ASSERT_MIRRORED(SslError, InvalidNotBeforeField);
QTNG_ASSERT_MIRRORED(SslError, InvalidNotAfterField);
QTNG_ASSERT_MIRRORED(SslError, SelfSignedCertificate);
QTNG_ASSERT_MIRRORED(SslError, SelfSignedCertificateInChain);
QTNG_ASSERT_MIRRORED(SslError, UnableToGetLocalIssuerCertificate);
QTNG_ASSERT_MIRRORED(SslError, UnableToVerifyFirstCertificate);
QTNG_ASSERT_MIRRORED(SslError, CertificateRevoked);
QTNG_ASSERT_MIRRORED(SslError, InvalidCaCertificate);
QTNG_ASSERT_MIRRORED(SslError, PathLengthExceeded);
QTNG_ASSERT_MIRRORED(SslError, InvalidPurpose);
QTNG_ASSERT_MIRRORED(SslError, CertificateUntrusted);
QTNG_ASSERT_MIRRORED(SslError, CertificateRejected);
QTNG_ASSERT_MIRRORED(SslError, SubjectIssuerMismatch);
QTNG_ASSERT_MIRRORED(SslError, AuthorityIssuerSerialNumberMismatch);
QTNG_ASSERT_MIRRORED(SslError, NoPeerCertificate);
QTNG_ASSERT_MIRRORED(SslError, HostNameMismatch);
QTNG_ASSERT_MIRRORED(SslError, NoSslSupport);
QTNG_ASSERT_MIRRORED(SslError, CertificateBlacklisted);
QTNG_ASSERT_MIRRORED(SslError, UnspecifiedError);

QTNG_ASSERT_MIRRORED(SslSocket, UnencryptedMode);
QTNG_ASSERT_MIRRORED(SslSocket, SslClientMode);
QTNG_ASSERT_MIRRORED(SslSocket, SslServerMode);
QTNG_ASSERT_MIRRORED(SslSocket, NextProtocolNegotiationNone);
QTNG_ASSERT_MIRRORED(SslSocket, NextProtocolNegotiationNegotiated);
QTNG_ASSERT_MIRRORED(SslSocket, NextProtocolNegotiationUnsupported);

#undef QTNG_ASSERT_MIRRORED
