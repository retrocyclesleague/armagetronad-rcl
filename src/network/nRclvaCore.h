/*

*************************************************************************

ArmageTron -- Just another Tron Lightcycle Game in 3D.
Copyright (C) 2000  Manuel Moos (manuel@moosnet.de)

**************************************************************************

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.

***************************************************************************

*/

#ifndef ArmageTron_RCLVA_CORE_H
#define ArmageTron_RCLVA_CORE_H

// RCLVA (RCL Verified Authentication), the part that knows nothing of the
// game: encodings, fingerprints, the authorities' signed documents, the Noise
// XX handshake, the datagram cipher with its replay window, and device keys
// with their protection at rest. See RCLVA_SPEC.md and the readings A1 to A14
// in SPEC_CHANGES.md.
//
// Standard C++ (C++11) and OpenSSL 3's libcrypto only, so this file and its
// .cpp build on their own (scripts/rclva-selftest.cpp does) and can be lifted
// into another client line as they are. Every primitive is OpenSSL's, through
// EVP: X25519, ChaCha20-Poly1305, SHA-256, HMAC-SHA256, Ed25519. None is
// written here.
//
// Rules this code keeps:
//   - a signature is verified before what it signs is read as data;
//   - secrets and tags are compared in constant time and wiped after use;
//   - every length that comes from outside is checked before it is used;
//   - nothing here prints or logs, so no secret can reach a log from here.

#include <stddef.h>
#include <stdint.h>
#include <string>
#include <vector>

struct evp_cipher_ctx_st;

namespace rclva
{

typedef std::vector< unsigned char > Bytes;

enum
{
    KeyLen = 32,            //!< X25519 and Ed25519 keys, ChaCha20-Poly1305 keys
    HashLen = 32,           //!< SHA-256
    SigLen = 64,            //!< Ed25519
    TagLen = 16,            //!< Poly1305
    HeaderLen = 5,          //!< FF 52 56 41 and a type byte, at the front of every RCLVA datagram
    CounterLen = 8,         //!< the counter after the header of a protected datagram
    DatagramOverhead = HeaderLen + CounterLen + TagLen, //!< 29: what protection adds to a game datagram
    ReplayWindow = 1024,    //!< counters below the highest that are still taken
    MinHelloDatagram = 512, //!< a message 1 datagram is at least this long

    MaxDocBody = 1024,      //!< bytes of a certificate body
    MaxPolicyBody = 1 << 20, //!< bytes of a policy body
    MaxVersionLen = 64,     //!< client version string in message 3
    MaxPlatformLen = 32,    //!< platform string in message 3
    MaxReasonLen = 200,     //!< bytes of the reason text of a result or refusal
    MaxHandshakeMessage = 2048, //!< no Noise message here is longer than this
    MaxDatagram = 8192,     //!< no datagram, game or RCLVA, is longer than this
    MaxAuthorities = 16     //!< entries of a trust list
};

//! the 7 bytes of the Noise prologue
extern const unsigned char Prologue[7];

//! FF 52 56 41: how every RCLVA datagram starts. No game datagram does (a
//! game datagram starts with a 16-bit message id below 400).
extern const unsigned char Magic[4];

enum DatagramKind
{
    Kind_None = 0,      //!< not an RCLVA datagram
    Kind_Hello = 1,     //!< client to server: Noise message 1
    Kind_Offer = 2,     //!< server to client: Noise message 2
    Kind_Proof = 3,     //!< client to server: Noise message 3
    Kind_Result = 4,    //!< server to client, protected: status and reason
    Kind_Data = 5,      //!< both ways, protected: one game datagram
    Kind_Refusal = 6,   //!< server to client, plain: status and reason, before keys exist
    Kind_Close = 7      //!< both ways, protected: this session is over
};

//! the type byte of an RCLVA datagram, or Kind_None for anything else
int DatagramType( const unsigned char * datagram, size_t len );

// ---------------------------------------------------------------------------
// memory
// ---------------------------------------------------------------------------

//! overwrites memory in a way the compiler may not drop (OPENSSL_cleanse)
void Wipe( void * data, size_t len );
void Wipe( Bytes & data );
void Wipe( std::string & data );

//! compares in time that depends on len only (CRYPTO_memcmp)
bool Same( const unsigned char * a, const unsigned char * b, size_t len );

//! random bytes from OpenSSL's generator; false if it has none to give
bool Random( unsigned char * out, size_t len );

// ---------------------------------------------------------------------------
// encodings (RFC 4648). The decoders are strict: any character outside the
// alphabet, wrong padding or stray bits in the last character are refused, so
// one byte string has one spelling. The base64 codec uses no table and no
// branch on the data, so it is safe for key material.
// ---------------------------------------------------------------------------

std::string Base64Encode( const unsigned char * data, size_t len );
std::string Base64Encode( Bytes const & data );
bool Base64Decode( std::string const & text, Bytes & out );

//! base64url without padding, for query strings
std::string Base64UrlEncode( const unsigned char * data, size_t len );

//! upper case, no padding
std::string Base32Encode( const unsigned char * data, size_t len );

//! lower case
std::string HexEncode( const unsigned char * data, size_t len );
//! lower case only, even length
bool HexDecode( std::string const & text, Bytes & out );

//! text from outside made fit to print: every byte that is not printable
//! ASCII becomes '?', and it is cut at most bytes
std::string Printable( std::string const & text, size_t most );

// ---------------------------------------------------------------------------
// hashes and fingerprints
// ---------------------------------------------------------------------------

bool Sha256( const unsigned char * data, size_t len, unsigned char out[HashLen] );

//! "ABCDE-FGHIJ-KLMNO-PQRST": the first 20 characters of the base32 of
//! SHA-256 of a static public key
std::string DeviceFingerprint( const unsigned char publicKey[KeyLen] );

//! SHA-256 of a file's bytes. Reads the whole file: call it off the frame path.
//! Paths here and below are UTF-8 on every platform (on Windows they are
//! opened through the wide calls, so any folder name works).
bool HashFile( std::string const & path, unsigned char out[HashLen] );

//! the whole of a small text file (at most most bytes); false if it is not
//! there, cannot be read or is longer
bool ReadTextFile( std::string const & path, std::string & text, size_t most );
//! writes a small text file through a temporary file beside it
bool WriteTextFile( std::string const & path, std::string const & text );
//! removes a file, if it is there
void RemoveFile( std::string const & path );

//! SHA-256 of the running executable (the build fingerprint). Reads the whole
//! file: call it off the frame path.
bool BuildFingerprint( unsigned char out[HashLen] );

//! "windows-x86_64", "macos-arm64", "linux-x86_64", ...
std::string PlatformString();

// ---------------------------------------------------------------------------
// keys
// ---------------------------------------------------------------------------

//! an X25519 key pair; the private half is wiped when it goes
struct KeyPair
{
    unsigned char priv[KeyLen];
    unsigned char pub[KeyLen];

    KeyPair();
    ~KeyPair();
    KeyPair( KeyPair const & other );
    KeyPair & operator=( KeyPair const & other );
    void Clear();
};

bool GenerateKeyPair( KeyPair & out );

//! fills in pub from priv
bool DerivePublic( KeyPair & pair );

enum KeyFileResult
{
    KeyFile_Ok,
    KeyFile_Missing,        //!< there is no such file
    KeyFile_Unreadable,     //!< it is there, and is not a key this user on this device can open
    KeyFile_Error           //!< reading or writing failed
};

//! Reads a key file. The private key in it is protected at rest: by Windows
//! DPAPI for the current user on Windows, by file mode 0600 elsewhere (a file
//! that others can read is refused).
KeyFileResult LoadKeyFile( std::string const & path, KeyPair & out );

//! Writes a key file, through a temporary file beside it, so there is never a
//! half-written key.
KeyFileResult SaveKeyFile( std::string const & path, KeyPair const & pair );

//! The key in path, made first if there is none. A file that cannot be opened
//! as a key is moved aside to path + ".unreadable" and a new key made; created
//! says whether the key is new. publicPath, when not empty, gets the public
//! key in base64 and a newline.
KeyFileResult LoadOrCreateKeyFile( std::string const & path, std::string const & publicPath,
                                   KeyPair & out, bool & created );

// ---------------------------------------------------------------------------
// trusted authorities
// ---------------------------------------------------------------------------

//! someone whose signature is taken: a name and an Ed25519 public key
struct Authority
{
    std::string name;                   //!< [a-z0-9-]{1,24}
    unsigned char key[KeyLen];

    Authority();
};

typedef std::vector< Authority > TrustList;

bool IsAuthorityName( std::string const & text );

//! "name=<base64 key>,name=<base64 key>" as in RCLVA_AUTHORITIES. Blanks
//! around entries are forgiven. False, and an empty list, if any entry is
//! malformed, a name or a key appears twice, or there are too many: a list
//! with a mistake in it is no list.
bool ParseTrustList( std::string const & text, TrustList & out );

//! the authority of that name, or NULL
Authority const * FindAuthority( TrustList const & trust, std::string const & name );

// ---------------------------------------------------------------------------
// signed documents
// ---------------------------------------------------------------------------

//! a body and an authority's signature over its exact bytes; nothing is known
//! about either until the signature has been verified
struct SignedDoc
{
    std::string body;
    unsigned char sig[SigLen];

    SignedDoc();
    bool Empty() const { return body.empty(); }
};

//! base64(body) "." base64(signature), as in files and HTTP. White space
//! before and after it is allowed, nothing else.
bool SignedDocFromText( std::string const & text, SignedDoc & out, size_t maxBody );
std::string SignedDocToText( SignedDoc const & doc );

//! u16 big-endian body length | body | 64-byte signature, as in the handshake
void SignedDocToWire( SignedDoc const & doc, Bytes & out );
//! reads one from *at, moving it on; false if it does not fit before end or
//! the body is longer than maxBody. A body of length 0 is read as it is; the
//! caller decides what an empty document means.
bool SignedDocFromWire( const unsigned char * & at, const unsigned char * end, SignedDoc & out,
                        size_t maxBody );

//! true when the signature over the body is this key's (Ed25519)
bool VerifySignedDoc( SignedDoc const & doc, const unsigned char authorityKey[KeyLen] );

enum DocResult
{
    Doc_Ok,
    Doc_BadSignature,       //!< not signed by the authority it names; nothing of it was read
    Doc_UntrustedAuthority, //!< names an authority that is not in the trust list
    Doc_Malformed,          //!< signed, and not what the format asks for
    Doc_WrongKind,
    Doc_NotYetValid,
    Doc_Expired,
    Doc_Revoked,
    Doc_KeyMismatch,        //!< not for the key the handshake authenticated
    Doc_LowerSeq            //!< a policy older than one already taken
};

//! "bad-signature", "malformed", ...: the names the test vectors use
char const * DocResultName( DocResult result );

enum CertKind
{
    Cert_Client,
    Cert_Server
};

struct Certificate
{
    std::string authority;              //!< who signed it
    std::string serial;                 //!< 8 lower case hex digits
    CertKind kind;
    std::string subject;
    unsigned char key[KeyLen];          //!< the static public key it is for
    std::vector< std::string > groups;
    int64_t notBefore;
    int64_t notAfter;

    Certificate();
    bool HasGroup( std::string const & group ) const;
    //! "subject@authority"
    std::string Identity() const;
};

struct TrustedBuild
{
    unsigned char hash[HashLen];
    std::string label;                  //!< printable ASCII
};

struct Policy
{
    std::string authority;              //!< whose it is
    uint32_t seq;
    int64_t issued;
    int64_t expires;
    std::vector< TrustedBuild > builds;
    std::vector< std::string > revoked; //!< serials, sorted

    Policy();
    bool IsRevoked( std::string const & serial ) const;
    //! the label of a trusted build, or NULL
    std::string const * BuildLabel( const unsigned char hash[HashLen] ) const;
    bool Expired( int64_t now ) const { return now > expires; }
};

//! seconds a document is taken before its not-before or issued time
enum { ClockGrace = 300 };

//! Verifies the signature, and only then reads the body. The one thing taken
//! from a body before its signature holds is the authority's name on its
//! second line, and that only to choose the key to verify with; the name
//! counts for nothing until the signature under that authority's key has
//! held. out is untouched unless the answer is Doc_Ok.
DocResult ReadCertificate( SignedDoc const & doc, TrustList const & trust, Certificate & out );
DocResult ReadPolicy( SignedDoc const & doc, TrustList const & trust, Policy & out );

//! The validity rules of a certificate that has been read, in the agreed
//! order (A10): its kind, its time window, revocation (when there is a
//! policy; the caller passes the policy of the certificate's authority) and
//! the key the handshake authenticated (peerKey; NULL when there was no
//! handshake). The first that fails is the answer.
DocResult CheckCertificate( Certificate const & cert, CertKind expected, int64_t now,
                            Policy const * policy, const unsigned char * peerKey );

//! The validity rules of a policy that has been read (A3): not older than the
//! highest sequence number already taken from its authority (minSeq, 0 for
//! none), and inside its time window.
DocResult CheckPolicy( Policy const & policy, int64_t now, uint32_t minSeq );

//! one entry of RCLVA_ALLOW_GROUPS: "group", or "group@authority"
struct GroupRule
{
    std::string group;
    std::string authority;              //!< empty: from any trusted authority
};

//! comma list of rules; blanks around entries are forgiven; false if any is malformed
bool ParseGroupRules( std::string const & text, std::vector< GroupRule > & out );

//! true if there are no rules, or the certificate carries a group one of them names
bool GroupAllowed( Certificate const & cert, std::vector< GroupRule > const & rules );

// ---------------------------------------------------------------------------
// handshake payloads (section 5). Each reader takes exactly its bytes: any
// left over are an error (A10).
// ---------------------------------------------------------------------------

enum
{
    ProtocolVersion = 1,
    Flag_Transport = 1      //!< the client protects datagrams; must be set in version 1
};

struct Hello                //!< payload of message 1
{
    unsigned char version;
    unsigned char flags;
};

struct ServerOffer          //!< payload of message 2
{
    SignedDoc cert;
    uint32_t policySeq;
    bool required;
};

struct ClientProof          //!< payload of message 3
{
    SignedDoc cert;
    unsigned char build[HashLen];
    std::string version;    //!< 1 to 64 printable ASCII characters
    std::string platform;   //!< [a-z0-9_.-]{1,32}
};

enum Status                 //!< the result a server gives
{
    Status_Admitted = 0,
    Status_CertInvalid = 1,
    Status_Expired = 2,
    Status_Revoked = 3,
    Status_GroupNotAllowed = 4,
    Status_BuildNotTrusted = 5,
    Status_PolicyUnavailable = 6,
    Status_ProtocolError = 7,
    Status_ServerFull = 8
    // a client treats any other non-zero status as a refusal and shows its reason
};

struct Result               //!< content of a result (type 4) and of a refusal (type 6)
{
    unsigned char status;
    std::string reason;     //!< bytes from the peer: Printable() them before showing them

    Result(): status( Status_ProtocolError ){}
};

//! The payload of message 1 for a datagram of datagramBytes bytes (at least
//! MinHelloDatagram, made even): version, flags, zero bytes, and FF FF as the
//! last two bytes, which makes a stock server drop the datagram unread.
void WriteHello( Hello const & hello, size_t datagramBytes, Bytes & out );
//! requires exactly that padding: zeros, then FF FF at the very end
bool ReadHello( const unsigned char * data, size_t len, Hello & out );
bool WriteServerOffer( ServerOffer const & offer, Bytes & out );
bool ReadServerOffer( const unsigned char * data, size_t len, ServerOffer & out );
//! false without a certificate: a device that holds none never sends message 3
bool WriteClientProof( ClientProof const & proof, Bytes & out );
bool ReadClientProof( const unsigned char * data, size_t len, ClientProof & out );
//! u8 status, then the reason (cut to MaxReasonLen bytes)
void WriteResult( Result const & result, Bytes & out );
bool ReadResult( const unsigned char * data, size_t len, Result & out );

//! a whole type 6 datagram: the header, then a result. It is not
//! authenticated: show it if you like, never act on it.
void WriteRefusal( Result const & result, Bytes & datagram );
bool ReadRefusal( const unsigned char * datagram, size_t len, Result & out );

// ---------------------------------------------------------------------------
// protected datagrams (section 9, A11)
// ---------------------------------------------------------------------------

//! The replay window (A11): the highest counter accepted and one bit for
//! each of the 1024 below it.
class ReplayFilter
{
public:
    ReplayFilter();
    //! would this counter be taken? Changes nothing.
    bool Fresh( uint64_t counter ) const;
    //! records a counter; only for a datagram whose tag has verified
    void Mark( uint64_t counter );
    void Reset();
    bool Any() const { return seenAny_; }
    uint64_t Top() const { return top_; }

private:
    bool seenAny_;
    uint64_t top_;
    uint64_t window_[ ReplayWindow / 64 ];
};

//! Both directions of one protected connection. A protected datagram is
//!   FF 52 56 41 | type | 8-byte little-endian counter | ciphertext | 16-byte tag
//! with the counter as the nonce and the five header bytes as associated
//! data. Types 4, 5 and 7 of one direction share its counter.
class Transport
{
public:
    Transport();
    ~Transport();

    //! takes the two keys of Split(); the caller wipes its copies afterwards
    bool Init( const unsigned char sendKey[KeyLen], const unsigned char recvKey[KeyLen] );
    bool Ready() const { return send_ && recv_; }

    //! Protects len bytes of plain as a datagram of this type into out (room
    //! for len + DatagramOverhead). False when the type is not a protected
    //! one, the counter is used up (the connection has to close) or there is
    //! no room; nothing is to be sent then.
    bool Seal( int type, const unsigned char * plain, size_t len, unsigned char * out, size_t room,
               size_t & outLen );
    bool Seal( int type, const unsigned char * plain, size_t len, Bytes & out );

    //! Opens a protected datagram into out (room for len - DatagramOverhead).
    //! False for anything that is not a fresh, authentic one: not a protected
    //! type, too short, older than the window, seen before, or failing
    //! authentication. out holds nothing of it then. type gets the datagram's
    //! type; counter, when not NULL, its counter.
    bool Open( const unsigned char * datagram, size_t len, unsigned char * out, size_t room,
               size_t & outLen, int & type, uint64_t * counter = NULL );
    bool Open( const unsigned char * datagram, size_t len, Bytes & out, int & type,
               uint64_t * counter = NULL );

    //! datagrams sealed so far; also the next counter
    uint64_t Sent() const { return sendCounter_; }
    //! true once the send counter is so high that the connection must close
    bool Exhausted() const;

    // what was dropped and taken, for logs and tests
    uint64_t droppedShort, droppedReplay, droppedOld, droppedAuth, opened;

#ifdef RCLVA_SELFTEST
    //! Test vectors seal with chosen counters. Self-test only.
    void SetSendCounterForTest( uint64_t counter ) { sendCounter_ = counter; }
#endif

private:
    Transport( Transport const & );
    Transport & operator=( Transport const & );

    evp_cipher_ctx_st * send_;
    evp_cipher_ctx_st * recv_;
    uint64_t sendCounter_;
    ReplayFilter window_;
};

// ---------------------------------------------------------------------------
// the handshake: Noise_XX_25519_ChaChaPoly_SHA256, prologue "RCLVA/1"
// (Noise Protocol Framework revision 34)
// ---------------------------------------------------------------------------

class Handshake
{
public:
    //! initiator: the client. The static key is copied and wiped with the state.
    Handshake( bool initiator, KeyPair const & staticKey );
    ~Handshake();

    //! Writes the next handshake message with this payload. False (and the
    //! handshake is over) if it is not this side's turn or anything fails.
    bool Write( const unsigned char * payload, size_t payloadLen, Bytes & message );
    bool Write( Bytes const & payload, Bytes & message );

    //! Reads the next handshake message, giving its payload. False if it is
    //! not the peer's turn, the message is malformed or does not authenticate.
    //! A message that fails leaves the handshake exactly as it was, so a
    //! forged datagram cannot end a handshake the real peer is in the middle
    //! of: the caller may go on waiting for the real one.
    bool Read( const unsigned char * message, size_t len, Bytes & payload );

    //! Gives up: wipes the secrets; nothing works after this.
    void Abort();

    //! Remembers the handshake as it stands; Rollback() puts it back there. A
    //! message can read as a Noise message and still not be the peer's (anyone
    //! can answer message 1 with a message 2 of their own): whoever finds that
    //! out after Read() goes back to before it and waits for the real one.
    void Checkpoint();
    void Rollback();

    //! messages done so far, 0 to 3
    int Step() const { return step_; }
    bool Failed() const { return failed_; }
    bool Complete() const { return step_ == 3 && !failed_; }

    //! the peer's static public key, once the message that carries it was read
    bool HasRemoteStatic() const { return haveRs_; }
    const unsigned char * RemoteStatic() const { return rs_; }

    //! the handshake hash, for whoever wants to bind something to this session
    const unsigned char * Hash() const { return h_; }

    //! After the third message: makes the datagram cipher and wipes the
    //! handshake's secrets. The client sends with the first key.
    bool Split( Transport & transport );

#ifdef RCLVA_SELFTEST
    //! Test vectors need fixed ephemeral keys. This exists in the self-test
    //! only; no game binary is built with RCLVA_SELFTEST.
    void SetEphemeralForTest( const unsigned char priv[KeyLen] );
    //! the raw keys of Split(), for comparison with the vectors
    bool SplitKeysForTest( unsigned char first[KeyLen], unsigned char second[KeyLen] );
    const unsigned char * ChainingKeyForTest() const { return ck_; }
#endif

private:
    Handshake( Handshake const & );
    Handshake & operator=( Handshake const & );

    bool MixHash( const unsigned char * data, size_t len );
    bool MixKey( const unsigned char * ikm, size_t len );
    bool DhMix( const unsigned char priv[KeyLen], const unsigned char pub[KeyLen] );
    bool EncryptAndHash( const unsigned char * plain, size_t len, Bytes & out );
    bool DecryptAndHash( const unsigned char * cipher, size_t len, Bytes & out );
    bool MakeEphemeral();
    bool Fail();
    void WipeSecrets();

    bool initiator_;
    int step_;
    bool failed_;
    KeyPair s_;
    KeyPair e_;
    bool haveE_;
    unsigned char rs_[KeyLen];
    bool haveRs_;
    unsigned char re_[KeyLen];
    bool haveRe_;
    unsigned char ck_[HashLen];
    unsigned char h_[HashLen];
    unsigned char k_[KeyLen];
    bool haveK_;
    uint64_t n_;
#ifdef RCLVA_SELFTEST
    bool fixedE_;
#endif

    // Checkpoint()'s copy of what reading a message changes
    struct Saved
    {
        bool have;
        int step;
        unsigned char rs[KeyLen], re[KeyLen], ck[HashLen], h[HashLen], k[KeyLen];
        bool haveRs, haveRe, haveK;
        uint64_t n;
    };
    Saved saved_;
};

// ---------------------------------------------------------------------------
// who is let in (section 6)
// ---------------------------------------------------------------------------

//! what a verifier holds: whom it trusts, and the newest policy of each
struct TrustState
{
    TrustList trust;
    std::vector< Policy > policies;     //!< at most one per authority, each read by ReadPolicy

    Policy const * PolicyOf( std::string const & authority ) const;

    //! Keeps a policy that ReadPolicy gave, in place of the one held from the
    //! same authority, unless it is older (a verifier never goes back to a
    //! lower seq). Doc_Ok, Doc_LowerSeq, or Doc_UntrustedAuthority.
    DocResult Keep( Policy const & policy );
};

//! a server's settings, as far as they decide who gets in
struct ServerRules
{
    bool required;                      //!< RCLVA_REQUIRED
    std::vector< GroupRule > allow;     //!< RCLVA_ALLOW_GROUPS
    bool requireBuild;                  //!< RCLVA_REQUIRE_BUILD
    bool failClosed;                    //!< RCLVA_FAIL_CLOSED

    ServerRules(): required( false ), requireBuild( false ), failClosed( true ){}
};

struct Verdict
{
    unsigned char status;               //!< a Status
    std::string reason;                 //!< a few plain words for the player and the log
    bool known;                         //!< the certificate is its authority's and was read: cert is filled in
    Certificate cert;
    std::string buildLabel;             //!< the policy's name for the reported build, if it has one

    Verdict(): status( Status_ProtocolError ), known( false ){}
};

//! The server's verdict on the certificate of message 3, in the agreed order
//! (E9): the named authority is trusted and its signature holds (1), the body
//! parses (1), that authority's policy is at hand and, when failing closed,
//! unexpired (6), kind (1), not yet valid (1), expired (2), revoked (3), the
//! key is the one the handshake authenticated (1), group (4), build (5).
Verdict Admit( SignedDoc const & cert, const unsigned char clientStatic[KeyLen],
               const unsigned char build[HashLen], TrustState const & state,
               ServerRules const & rules, int64_t now );

// ---------------------------------------------------------------------------
// whole sessions: datagrams in, datagrams out (sections 5 and 9). Nothing
// here touches a socket or a clock: the caller sends what it is given, feeds
// in what arrives, repeats Pending() every 250 ms and gives up when it has
// waited long enough. A client, a server, a connector and a gate are all
// this with a socket around it.
// ---------------------------------------------------------------------------

//! the client's end of one connection
class ClientSession
{
public:
    struct Setup
    {
        KeyPair key;                    //!< the device key
        SignedDoc cert;                 //!< this device's certificate; empty when it holds none
        TrustState trust;               //!< whose servers it believes, and their revoked lists
        unsigned char build[HashLen];   //!< the build fingerprint to report
        std::string version;            //!< 1 to 64 printable ASCII characters
        std::string platform;           //!< PlatformString()
        size_t helloBytes;              //!< size of the message 1 datagram

        Setup();
    };

    enum State
    {
        State_New,
        State_Hello,            //!< message 1 is out
        State_Proof,            //!< the server is a verified one; message 3 is out
        State_Admitted,         //!< the server let this device in
        State_Refused,          //!< the server's result was not 0: GetResult()
        State_NoCertificate,    //!< the server is a verified one; this device has no certificate to show
        State_Unverified,       //!< time ran out, and what answered did not prove it is a verified server: ServerFault()
        State_Closed,           //!< the server ended the session
        State_Failed            //!< time ran out with no answer, or something on this side failed
    };

    enum Event
    {
        Event_None,             //!< dropped: not RCLVA, not authentic, a repeat, out of turn
        Event_Server,           //!< message 2 was authentic: see GetState()
        Event_Result,           //!< the result arrived: Admitted or Refused
        Event_Data,             //!< out holds a game datagram
        Event_Closed,           //!< the server closed the session
        Event_Refusal           //!< a plain refusal arrived: Refusal(). Anyone could have sent it.
    };

    explicit ClientSession( Setup const & setup );
    ~ClientSession();

    //! makes message 1; Pending() has it afterwards
    bool Start();

    //! the datagram to send, and to send again every 250 ms while nothing
    //! answers it: message 1, then message 3. NULL when nothing is waited for.
    Bytes const * Pending() const;

    //! The caller has just sent Pending() (the first time, or again). The
    //! count of doubtful answers that are worked on starts afresh with it.
    void Transmitted();

    //! A datagram from the server's address. now is unix time, for the
    //! server's certificate. For Event_Data, out is the game datagram.
    //!
    //! A message 2 is the server's only when the certificate in it verifies
    //! and is for the key the handshake authenticated. One that reads as a
    //! Noise message and fails that is dropped like one whose tag fails, the
    //! handshake put back as it was (anyone who sees message 1 can make one):
    //! Event_None, and ServerFault() says what was wrong with the last one.
    //! At most MaxSuspectOffers of them are worked on between two
    //! transmissions of message 1 (Transmitted()), which bounds the work
    //! without letting eight early forgeries end the attempt.
    Event Receive( const unsigned char * datagram, size_t len, int64_t now, Bytes & out );

    //! The caller has waited long enough for an answer (the handshake is the
    //! caller's to time). Ends it: State_Unverified when something answered
    //! that was not a verified server, State_Failed when nothing did.
    void TimedOut();

    enum { MaxSuspectOffers = 8 };

    //! a game datagram, protected for the server; false unless admitted
    bool Seal( const unsigned char * game, size_t len, Bytes & out );
    //! tells the server the session is over (send it a few times) and ends it here
    bool SealClose( Bytes & out );

    State GetState() const { return state_; }
    bool Established() const { return state_ == State_Admitted; }
    Result const & GetResult() const { return result_; }
    Result const & Refusal() const { return refusal_; }
    DocResult ServerFault() const { return serverFault_; }
    //! how many answers to message 1 were dropped for not being a verified server's, in all
    int SuspectOffers() const { return suspectOffers_; }
    //! the server's certificate, once it verified
    Certificate const & Server() const { return server_; }
    bool ServerRequired() const { return serverRequired_; }
    uint32_t ServerPolicySeq() const { return serverPolicySeq_; }
    Transport const & Channel() const { return transport_; }

#ifdef RCLVA_SELFTEST
    Handshake & HandshakeForTest() { return *handshake_; }
    Transport & ChannelForTest() { return transport_; }
#endif

private:
    ClientSession( ClientSession const & );
    ClientSession & operator=( ClientSession const & );

    Setup setup_;
    Handshake * handshake_;
    Transport transport_;
    State state_;
    Bytes pending_;
    Result result_;
    Result refusal_;
    DocResult serverFault_;
    int suspectOffers_;
    int suspectSinceSent_;
    Certificate server_;
    bool serverRequired_;
    uint32_t serverPolicySeq_;
};

//! the server's end of one connection (one per client address and port)
class ServerSession
{
public:
    struct Setup
    {
        KeyPair key;                    //!< the server's key
        SignedDoc cert;                 //!< the server's certificate
        uint32_t policySeq;             //!< seq of the policy of that certificate's authority, 0 for none
        bool required;                  //!< only verified clients are let in

        Setup(): policySeq( 0 ), required( true ){}
    };

    enum State
    {
        State_New,
        State_Offered,          //!< message 2 is out
        State_Judging,          //!< message 3 was authentic: Conclude() has to be called
        State_Admitted,
        State_Refused,
        State_Closed,
        State_Failed
    };

    enum Event
    {
        Event_None,             //!< dropped
        Event_Offer,            //!< out holds message 2 (for a first or a repeated message 1)
        Event_Proof,            //!< message 3 was authentic: judge it and call Conclude()
        Event_Result,           //!< out holds the result again (message 3 was repeated)
        Event_Data,             //!< out holds a game datagram from an admitted client
        Event_Closed            //!< the client closed the session
    };

    explicit ServerSession( Setup const & setup );
    ~ServerSession();

    //! A datagram from this session's address.
    Event Receive( const unsigned char * datagram, size_t len, Bytes & out );

    //! true if this is the message 1 this session began with (a repeat), false
    //! for another one (the client started again: begin a new session)
    bool SameHello( const unsigned char * datagram, size_t len ) const;

    // after Event_Proof:
    //! false when message 3's payload was not what the format asks for (the verdict is status 7)
    bool ProofReadable() const { return proofReadable_; }
    ClientProof const & Proof() const { return proof_; }
    //! the client's static public key, which the handshake has authenticated
    const unsigned char * ClientStatic() const { return clientStatic_; }
    //! the verdict by the rules; Conclude() still has to be called with it
    Verdict Judge( TrustState const & state, ServerRules const & rules, int64_t now ) const;
    //! Seals the result (once; a repeat of message 3 is answered with the same
    //! bytes) and gives it in out. With status 0 the client is in.
    bool Conclude( unsigned char status, std::string const & reason, Bytes & out );

    //! a game datagram, protected for the client; false unless it was admitted
    bool Seal( const unsigned char * game, size_t len, Bytes & out );
    bool SealClose( Bytes & out );

    State GetState() const { return state_; }
    bool Established() const { return state_ == State_Admitted; }
    Transport const & Channel() const { return transport_; }

#ifdef RCLVA_SELFTEST
    Handshake & HandshakeForTest() { return *handshake_; }
    Transport & ChannelForTest() { return transport_; }
#endif

private:
    ServerSession( ServerSession const & );
    ServerSession & operator=( ServerSession const & );

    Setup setup_;
    Handshake * handshake_;
    Transport transport_;
    State state_;
    Bytes hello_;
    Bytes offer_;
    Bytes proofDatagram_;
    Bytes resultDatagram_;
    bool proofReadable_;
    ClientProof proof_;
    unsigned char clientStatic_[KeyLen];
};

} // namespace rclva

#endif
