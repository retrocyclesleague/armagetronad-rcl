// RCLVA self-test: the engine-free core (src/network/nRclvaCore) against the
// authority side's test vectors, byte for byte, and against itself where the
// vectors cannot reach (key files, loss and reordering, random garbage).
//
// Built on its own, never into the game (tools/rclva/build.sh does it):
//
//   g++ -std=c++11 -DRCLVA_SELFTEST -Isrc/network -Isrc/tools tools/rclva/selftest.cpp
//       src/network/nRclvaCore.cpp src/tools/tJson.cpp -o rclva-selftest -lcrypto
//   ./rclva-selftest tools/rclva/vectors.json
//
// RCLVA_SELFTEST opens the two seams the vectors need, fixed ephemeral keys
// and a chosen send counter. No game binary is compiled with it.
//
// Every key in the vectors is a published test key.

#ifndef RCLVA_SELFTEST
#error "build the self-test with -DRCLVA_SELFTEST"
#endif

#include "nRclvaCore.h"
#include "tJson.h"

#include <openssl/evp.h>
#include <openssl/kdf.h>
#include <openssl/core_names.h>
#include <openssl/params.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace rclva;

// ---------------------------------------------------------------------------
// the smallest test frame that will do
// ---------------------------------------------------------------------------

static int st_checks = 0, st_failures = 0, st_sectionChecks = 0, st_sectionFailures = 0;
static std::string st_section, st_case;

static void Section( char const * name )
{
    if ( !st_section.empty() )
        printf( "  %-26s %5d checks%s\n", st_section.c_str(), st_sectionChecks,
                st_sectionFailures ? "  FAILED" : "" );
    st_section = name ? name : "";
    st_sectionChecks = st_sectionFailures = 0;
    st_case.clear();
}

static bool Check( bool ok, char const * what, int line )
{
    ++st_checks;
    ++st_sectionChecks;
    if ( !ok )
    {
        ++st_failures;
        ++st_sectionFailures;
        printf( "FAIL [%s] %s: %s (line %d)\n", st_section.c_str(), st_case.c_str(), what, line );
    }
    return ok;
}

#define CHECK( cond ) Check( ( cond ), #cond, __LINE__ )

// ---------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------

static Bytes Hex( tJson const & j )
{
    Bytes out;
    if ( !HexDecode( j.Str(), out ) )
    {
        printf( "FAIL [%s] %s: a vector is not hex\n", st_section.c_str(), st_case.c_str() );
        ++st_failures;
    }
    return out;
}

static std::string Text( Bytes const & b )
{
    return std::string( b.begin(), b.end() );
}

static const unsigned char * Ptr( Bytes const & b )
{
    static const unsigned char nothing = 0;
    return b.empty() ? &nothing : &b[0];
}

static std::string HexOf( Bytes const & b )
{
    return HexEncode( Ptr( b ), b.size() );
}

static uint64_t Counter( tJson const & j )
{
    return strtoull( j.Str().c_str(), NULL, 10 );
}

static KeyPair Key( tJson const & privateHex )
{
    KeyPair pair;
    Bytes raw = Hex( privateHex );
    if ( raw.size() == KeyLen )
    {
        memcpy( pair.priv, &raw[0], KeyLen );
        DerivePublic( pair );
    }
    return pair;
}

static SignedDoc DocOf( tJson const & c )
{
    SignedDoc doc;
    doc.body = Text( Hex( c["body"] ) );
    Bytes sig = Hex( c["signature"] );
    if ( sig.size() == SigLen )
        memcpy( doc.sig, &sig[0], SigLen );
    return doc;
}

static SignedDoc DocFromWire( Bytes const & wire )
{
    SignedDoc doc;
    const unsigned char * at = Ptr( wire );
    SignedDocFromWire( at, Ptr( wire ) + wire.size(), doc, MaxDocBody );
    return doc;
}

// the policies a verifier holds, from their text forms, read without the expiry check
static void Hold( TrustState & state, tJson const & policies, bool textForms )
{
    for ( size_t i = 0; i < policies.Size(); ++i )
    {
        SignedDoc doc;
        if ( textForms )
            SignedDocFromText( policies[i].Str(), doc, MaxPolicyBody );
        else
            SignedDocFromText( policies[i]["text_form"].Str(), doc, MaxPolicyBody );
        Policy policy;
        if ( ReadPolicy( doc, state.trust, policy ) == Doc_Ok )
            state.Keep( policy );
    }
}

// Ed25519 by seed, for the documents this file makes itself
static bool Sign( Bytes const & seed, std::string const & body, unsigned char sig[SigLen] )
{
    EVP_PKEY * const key = EVP_PKEY_new_raw_private_key( EVP_PKEY_ED25519, NULL, Ptr( seed ), seed.size() );
    EVP_MD_CTX * const ctx = EVP_MD_CTX_new();
    size_t len = SigLen;
    bool const ok = key && ctx && EVP_DigestSignInit( ctx, NULL, NULL, NULL, key ) == 1 &&
                    EVP_DigestSign( ctx, sig, &len, reinterpret_cast< const unsigned char * >( body.data() ),
                                    body.size() ) == 1 && len == SigLen;
    EVP_MD_CTX_free( ctx );
    EVP_PKEY_free( key );
    return ok;
}

static uint32_t st_seed = 0x9E3779B9u;
static uint32_t Rand()
{
    // a small fixed generator: the tests have to do the same thing every run
    st_seed ^= st_seed << 13;
    st_seed ^= st_seed >> 17;
    st_seed ^= st_seed << 5;
    return st_seed;
}

// ---------------------------------------------------------------------------
// encodings and fingerprints
// ---------------------------------------------------------------------------

static void TestEncodings( tJson const & v )
{
    Section( "encodings" );
    tJson const & list = v["encodings"];
    CHECK( list.Size() > 0 );
    for ( size_t i = 0; i < list.Size(); ++i )
    {
        st_case = list[i]["data"].Str();
        Bytes data = Hex( list[i]["data"] );
        CHECK( Base64Encode( data ) == list[i]["base64"].Str() );
        CHECK( Base64UrlEncode( Ptr( data ), data.size() ) == list[i]["base64url"].Str() );
        CHECK( Base32Encode( Ptr( data ), data.size() ) == list[i]["base32"].Str() );
        CHECK( HexEncode( Ptr( data ), data.size() ) == list[i]["data"].Str() );
        Bytes back;
        CHECK( Base64Decode( list[i]["base64"].Str(), back ) && back == data );
    }

    // one spelling for one byte string: everything else is refused
    st_case = "strictness";
    Bytes out;
    CHECK( Base64Decode( "", out ) && out.empty() );
    CHECK( Base64Decode( "AA==", out ) && out.size() == 1 && out[0] == 0 );
    CHECK( !Base64Decode( "AB==", out ) );      // stray bits
    CHECK( !Base64Decode( "AAB=", out ) );      // stray bits
    CHECK( !Base64Decode( "AA=", out ) );       // length
    CHECK( !Base64Decode( "AAA", out ) );       // no padding
    CHECK( !Base64Decode( "A===", out ) );
    CHECK( !Base64Decode( "====", out ) );
    CHECK( !Base64Decode( "AA=A", out ) );      // padding inside
    CHECK( !Base64Decode( "AA A", out ) );      // blank
    CHECK( !Base64Decode( "AA-_", out ) );      // the other alphabet
    CHECK( !Base64Decode( "AAAA\n", out ) );
    CHECK( !Base64Decode( std::string( "AA\0A", 4 ), out ) );
    CHECK( !Base64Decode( "\xff\xff\xff\xff", out ) );
    CHECK( HexDecode( "00ff", out ) && out.size() == 2 );
    CHECK( !HexDecode( "00FF", out ) );
    CHECK( !HexDecode( "0", out ) );
    CHECK( !HexDecode( "0g", out ) );

    // every byte value through base64 and back, at every length up to 64
    st_case = "round trip";
    bool all = true;
    for ( size_t len = 0; len <= 64 && all; ++len )
    {
        Bytes data( len );
        for ( size_t i = 0; i < len; ++i )
            data[i] = static_cast< unsigned char >( Rand() >> 11 );
        Bytes back;
        all = Base64Decode( Base64Encode( data ), back ) && back == data;
    }
    CHECK( all );
    Bytes every( 256 );
    for ( int i = 0; i < 256; ++i )
        every[i] = static_cast< unsigned char >( i );
    Bytes back;
    CHECK( Base64Decode( Base64Encode( every ), back ) && back == every );

    st_case = "printable";
    CHECK( Printable( "ok\x01\xff\n", 10 ) == "ok???" );
    CHECK( Printable( "abcdef", 3 ) == "abc" );
}

static void TestFingerprints( tJson const & v )
{
    Section( "fingerprints" );
    tJson const & prints = v["fingerprints"];
    CHECK( prints.Size() > 0 );
    for ( size_t i = 0; i < prints.Size(); ++i )
    {
        st_case = prints[i]["fingerprint"].Str();
        Bytes key = Hex( prints[i]["public_key"] );
        unsigned char hash[HashLen];
        CHECK( key.size() == KeyLen && Sha256( &key[0], KeyLen, hash ) );
        CHECK( HexEncode( hash, HashLen ) == prints[i]["sha256"].Str() );
        CHECK( DeviceFingerprint( &key[0] ) == prints[i]["fingerprint"].Str() );
    }

    tJson const & builds = v["build_fingerprints"];
    CHECK( builds.Size() > 0 );
    for ( size_t i = 0; i < builds.Size(); ++i )
    {
        st_case = builds[i]["fingerprint"].Str();
        Bytes data = Hex( builds[i]["data"] );
        unsigned char hash[HashLen];
        CHECK( Sha256( Ptr( data ), data.size(), hash ) );
        CHECK( HexEncode( hash, HashLen ) == builds[i]["fingerprint"].Str() );

        // and the same bytes as a file, the way a build is hashed
        std::string const path = "rclva-selftest-build.tmp";
        {
            std::ofstream file( path.c_str(), std::ios::binary );
            file.write( reinterpret_cast< const char * >( Ptr( data ) ), data.size() );
        }
        unsigned char fileHash[HashLen];
        CHECK( HashFile( path, fileHash ) && memcmp( hash, fileHash, HashLen ) == 0 );
        remove( path.c_str() );
    }

    st_case = "this executable";
    unsigned char self[HashLen], again[HashLen];
    CHECK( BuildFingerprint( self ) && BuildFingerprint( again ) && memcmp( self, again, HashLen ) == 0 );
    CHECK( !HashFile( "no-such-file-for-the-rclva-selftest", again ) );
    CHECK( !PlatformString().empty() );
}

// ---------------------------------------------------------------------------
// trust lists, certificates, policies, group rules
// ---------------------------------------------------------------------------

static void TestTrustLists( tJson const & v )
{
    Section( "trust lists" );
    char const * const names[] = { "one", "two", "with_spaces", "empty" };
    for ( size_t n = 0; n < 4; ++n )
    {
        st_case = names[n];
        tJson const & c = v["trust_lists"][ names[n] ];
        TrustList list;
        CHECK( ParseTrustList( c["text"].Str(), list ) );
        CHECK( list.size() == c["authorities"].Size() );
        for ( size_t i = 0; i < list.size() && i < c["authorities"].Size(); ++i )
        {
            CHECK( list[i].name == c["authorities"][i]["name"].Str() );
            CHECK( HexEncode( list[i].key, KeyLen ) == c["authorities"][i]["key"].Str() );
        }
    }
    tJson const & bad = v["trust_lists_invalid"];
    CHECK( bad.Size() > 0 );
    for ( size_t i = 0; i < bad.Size(); ++i )
    {
        st_case = bad[i]["name"].Str();
        TrustList list;
        CHECK( !ParseTrustList( bad[i]["text"].Str(), list ) && list.empty() );
    }

    // not in the vectors: a key that is a low-order point would let anyone sign for it
    st_case = "low-order authority key";
    TrustList list;
    CHECK( !ParseTrustList( "weak=AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=", list ) );  // (0, ...): order 4
    CHECK( !ParseTrustList( "weak=AQAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=", list ) );  // the identity
    st_case = "the same key twice";
    std::string const key = v["keys"]["authority"]["public_base64"].Str();
    CHECK( !ParseTrustList( "a=" + key + ",b=" + key, list ) );
    CHECK( ParseTrustList( " a=" + key + " ", list ) && list.size() == 1 );
}

static void TestCertificates( tJson const & v )
{
    Section( "certificates" );
    for ( int pass = 0; pass < 2; ++pass )
    {
        tJson const & list = v["certificates"][ pass == 0 ? "valid" : "invalid" ];
        CHECK( list.Size() > 0 );
        for ( size_t i = 0; i < list.Size(); ++i )
        {
            tJson const & c = list[i];
            st_case = c["name"].Str();

            // the three forms of one document say the same
            SignedDoc const doc = DocOf( c );
            SignedDoc fromText;
            CHECK( SignedDocFromText( c["text_form"].Str(), fromText, MaxDocBody ) );
            CHECK( fromText.body == doc.body && memcmp( fromText.sig, doc.sig, SigLen ) == 0 );
            CHECK( SignedDocToText( doc ) == c["text_form"].Str() );
            Bytes wire;
            SignedDocToWire( doc, wire );
            CHECK( HexOf( wire ) == c["handshake_form"].Str() );
            SignedDoc const fromWire = DocFromWire( wire );
            CHECK( fromWire.body == doc.body && memcmp( fromWire.sig, doc.sig, SigLen ) == 0 );

            // the verifier's inputs
            tJson const & check = c["check"];
            TrustList trust;
            CHECK( ParseTrustList( check["trust"].Str(), trust ) );
            int64_t const now = static_cast< int64_t >( check["now"].Number() );
            CertKind const kind = check["expect_kind"].Str() == "server" ? Cert_Server : Cert_Client;
            Bytes peer = Hex( check["peer_key"] );

            Certificate cert;
            DocResult result = ReadCertificate( doc, trust, cert );
            if ( result == Doc_Ok )
            {
                // the revoked list of the certificate's own authority, as a policy holds it
                Policy policy;
                policy.authority = cert.authority;
                tJson const & revoked = check["revoked"][ cert.authority.c_str() ];
                for ( size_t r = 0; r < revoked.Size(); ++r )
                    policy.revoked.push_back( revoked[r].Str() );
                std::sort( policy.revoked.begin(), policy.revoked.end() );
                result = CheckCertificate( cert, kind, now, &policy, peer.size() == KeyLen ? &peer[0] : NULL );
            }

            std::string const expect = c["expect"].Str();
            if ( !CHECK( ( expect == "valid" ? std::string( "ok" ) : expect ) == DocResultName( result ) ) )
                printf( "     expected %s, got %s\n", expect.c_str(), DocResultName( result ) );

            if ( expect == "valid" && result == Doc_Ok )
            {
                tJson const & f = c["fields"];
                CHECK( cert.authority == f["authority"].Str() );
                CHECK( cert.serial == f["serial"].Str() );
                CHECK( ( cert.kind == Cert_Server ? "server" : "client" ) == f["kind"].Str() );
                CHECK( cert.subject == f["subject"].Str() );
                CHECK( HexEncode( cert.key, KeyLen ) == f["key"].Str() );
                CHECK( cert.groups.size() == f["groups"].Size() );
                for ( size_t g = 0; g < cert.groups.size() && g < f["groups"].Size(); ++g )
                    CHECK( cert.groups[g] == f["groups"][g].Str() );
                CHECK( cert.notBefore == static_cast< int64_t >( f["not_before"].Number() ) );
                CHECK( cert.notAfter == static_cast< int64_t >( f["not_after"].Number() ) );
                CHECK( cert.Identity() == f["subject"].Str() + "@" + f["authority"].Str() );
            }

            // whatever it is, nothing of a document is taken on a bad signature:
            // flip each of a few bits of the body and it must not read as Doc_Ok
            if ( expect == "valid" )
            {
                bool refused = true;
                for ( int flips = 0; flips < 24 && refused; ++flips )
                {
                    SignedDoc damaged = doc;
                    size_t const at = Rand() % damaged.body.size();
                    damaged.body[at] = static_cast< char >( damaged.body[at] ^ ( 1 << ( Rand() % 8 ) ) );
                    Certificate none;
                    refused = ReadCertificate( damaged, trust, none ) != Doc_Ok;
                }
                CHECK( refused );
            }
        }
    }

    st_case = "text form framing";
    std::string const good = v["certificates"]["valid"][0]["text_form"].Str();
    SignedDoc doc;
    CHECK( SignedDocFromText( good + "\r\n", doc, MaxDocBody ) );    // a file's line end
    CHECK( SignedDocFromText( "  " + good + " \n", doc, MaxDocBody ) );
    CHECK( !SignedDocFromText( good + ".", doc, MaxDocBody ) );
    CHECK( !SignedDocFromText( good.substr( 0, good.find( '.' ) ), doc, MaxDocBody ) );
    CHECK( !SignedDocFromText( "." + good.substr( good.find( '.' ) + 1 ), doc, MaxDocBody ) );
    CHECK( !SignedDocFromText( good, doc, 16 ) );                   // longer than allowed
    CHECK( !SignedDocFromText( "", doc, MaxDocBody ) );
    std::string swapped = good;
    swapped[ good.find( '.' ) ] = ',';
    CHECK( !SignedDocFromText( swapped, doc, MaxDocBody ) );

    st_case = "handshake form framing";
    Bytes wire = Hex( v["certificates"]["valid"][0]["handshake_form"] );
    for ( size_t cut = 0; cut < wire.size(); cut += 7 )
    {
        SignedDoc none;
        const unsigned char * at = Ptr( wire );
        CHECK( !SignedDocFromWire( at, Ptr( wire ) + cut, none, MaxDocBody ) );
    }
    {
        SignedDoc none;
        const unsigned char * at = Ptr( wire );
        CHECK( !SignedDocFromWire( at, Ptr( wire ) + wire.size(), none, 16 ) );
    }
}

static void TestPolicies( tJson const & v )
{
    Section( "policies" );
    for ( int pass = 0; pass < 2; ++pass )
    {
        tJson const & list = v["policies"][ pass == 0 ? "valid" : "invalid" ];
        CHECK( list.Size() > 0 );
        for ( size_t i = 0; i < list.Size(); ++i )
        {
            tJson const & c = list[i];
            st_case = c["name"].Str();
            SignedDoc const doc = DocOf( c );
            SignedDoc fromText;
            CHECK( SignedDocFromText( c["text_form"].Str(), fromText, MaxPolicyBody ) );
            CHECK( fromText.body == doc.body && memcmp( fromText.sig, doc.sig, SigLen ) == 0 );

            tJson const & check = c["check"];
            TrustList trust;
            CHECK( ParseTrustList( check["trust"].Str(), trust ) );
            int64_t const now = static_cast< int64_t >( check["now"].Number() );

            Policy policy;
            DocResult result = ReadPolicy( doc, trust, policy );
            if ( result == Doc_Ok )
            {
                uint32_t const minSeq = static_cast< uint32_t >( check["min_seq"][ policy.authority.c_str() ].Number( 0 ) );
                result = CheckPolicy( policy, now, minSeq );
            }
            std::string const expect = c["expect"].Str();
            if ( !CHECK( ( expect == "valid" ? std::string( "ok" ) : expect ) == DocResultName( result ) ) )
                printf( "     expected %s, got %s\n", expect.c_str(), DocResultName( result ) );

            if ( expect == "valid" && result == Doc_Ok )
            {
                tJson const & f = c["fields"];
                CHECK( policy.authority == f["authority"].Str() );
                CHECK( policy.seq == static_cast< uint32_t >( f["seq"].Number() ) );
                CHECK( policy.issued == static_cast< int64_t >( f["issued"].Number() ) );
                CHECK( policy.expires == static_cast< int64_t >( f["expires"].Number() ) );
                CHECK( policy.builds.size() == f["builds"].Size() );
                for ( size_t b = 0; b < policy.builds.size() && b < f["builds"].Size(); ++b )
                {
                    CHECK( HexEncode( policy.builds[b].hash, HashLen ) == f["builds"][b]["hash"].Str() );
                    CHECK( policy.builds[b].label == f["builds"][b]["label"].Str() );
                    std::string const * const label = policy.BuildLabel( policy.builds[b].hash );
                    CHECK( label != NULL );
                }
                CHECK( policy.revoked.size() == f["revoked"].Size() );
                for ( size_t r = 0; r < f["revoked"].Size(); ++r )
                    CHECK( policy.IsRevoked( f["revoked"][r].Str() ) );
                CHECK( !policy.IsRevoked( "ffffffff" ) );
            }
        }
    }

    // a verifier keeps the newest and never goes back
    st_case = "keeping the newest";
    tJson const & first = v["policies"]["valid"][0];
    TrustState state;
    CHECK( ParseTrustList( first["check"]["trust"].Str(), state.trust ) );
    Policy policy;
    CHECK( ReadPolicy( DocOf( first ), state.trust, policy ) == Doc_Ok );
    CHECK( state.Keep( policy ) == Doc_Ok && state.PolicyOf( policy.authority ) != NULL );
    Policy older = policy;
    --older.seq;
    CHECK( state.Keep( older ) == Doc_LowerSeq && state.PolicyOf( policy.authority )->seq == policy.seq );
    Policy same = policy;
    CHECK( state.Keep( same ) == Doc_Ok );
    Policy stranger = policy;
    stranger.authority = "nobody";
    CHECK( state.Keep( stranger ) == Doc_UntrustedAuthority && state.policies.size() == 1 );
}

static void TestGroupRules( tJson const & v )
{
    Section( "group rules" );
    tJson const & list = v["group_rules"];
    CHECK( list.Size() > 0 );
    for ( size_t i = 0; i < list.Size(); ++i )
    {
        st_case = list[i]["name"].Str();
        std::vector< GroupRule > rules;
        CHECK( ParseGroupRules( list[i]["allow"].Str(), rules ) );
        Certificate cert;
        cert.authority = list[i]["authority"].Str();
        for ( size_t g = 0; g < list[i]["groups"].Size(); ++g )
            cert.groups.push_back( list[i]["groups"][g].Str() );
        CHECK( GroupAllowed( cert, rules ) == ( list[i]["expect"].Str() == "allow" ) );
    }
    st_case = "malformed rules";
    std::vector< GroupRule > rules;
    CHECK( !ParseGroupRules( "Staff", rules ) && rules.empty() );
    CHECK( !ParseGroupRules( "staff,,tester", rules ) );
    CHECK( !ParseGroupRules( "staff@", rules ) );
    CHECK( !ParseGroupRules( "@rcl", rules ) );
    CHECK( !ParseGroupRules( "staff@RCL", rules ) );
    CHECK( !ParseGroupRules( "staff@a@b", rules ) );
    CHECK( ParseGroupRules( " staff , tester@rcl ", rules ) && rules.size() == 2 && rules[1].authority == "rcl" );
}

// ---------------------------------------------------------------------------
// the handshake
// ---------------------------------------------------------------------------

static void TestHkdf()
{
    Section( "hkdf" );
    // Noise's HKDF is RFC 5869 with the chaining key as salt and no info;
    // Split() of a finished handshake has to agree with OpenSSL's own HKDF.
    st_case = "split against OpenSSL's HKDF";
    KeyPair a, b;
    CHECK( GenerateKeyPair( a ) && GenerateKeyPair( b ) );
    Handshake client( true, a ), server( false, b );
    Bytes m1, m2, m3, p;
    Bytes const none;
    CHECK( client.Write( none, m1 ) && server.Read( Ptr( m1 ), m1.size(), p ) );
    CHECK( server.Write( none, m2 ) && client.Read( Ptr( m2 ), m2.size(), p ) );
    CHECK( client.Write( none, m3 ) && server.Read( Ptr( m3 ), m3.size(), p ) );
    CHECK( client.Complete() && server.Complete() );
    CHECK( memcmp( client.Hash(), server.Hash(), HashLen ) == 0 );
    unsigned char first[KeyLen], second[KeyLen], other1[KeyLen], other2[KeyLen];
    CHECK( client.SplitKeysForTest( first, second ) && server.SplitKeysForTest( other1, other2 ) );
    CHECK( memcmp( first, other1, KeyLen ) == 0 && memcmp( second, other2, KeyLen ) == 0 );
    CHECK( memcmp( first, second, KeyLen ) != 0 );

    unsigned char okm[64];
    EVP_KDF * const kdf = EVP_KDF_fetch( NULL, "HKDF", NULL );
    EVP_KDF_CTX * const ctx = kdf ? EVP_KDF_CTX_new( kdf ) : NULL;
    char digest[] = "SHA256";
    unsigned char empty = 0;
    OSSL_PARAM params[5];
    params[0] = OSSL_PARAM_construct_utf8_string( OSSL_KDF_PARAM_DIGEST, digest, 0 );
    params[1] = OSSL_PARAM_construct_octet_string( OSSL_KDF_PARAM_SALT,
                                                   const_cast< unsigned char * >( client.ChainingKeyForTest() ), HashLen );
    params[2] = OSSL_PARAM_construct_octet_string( OSSL_KDF_PARAM_KEY, &empty, 0 );
    params[3] = OSSL_PARAM_construct_octet_string( OSSL_KDF_PARAM_INFO, &empty, 0 );
    params[4] = OSSL_PARAM_construct_end();
    bool const derived = ctx && EVP_KDF_derive( ctx, okm, sizeof( okm ), params ) == 1;
    EVP_KDF_CTX_free( ctx );
    EVP_KDF_free( kdf );
    if ( derived )
        CHECK( memcmp( okm, first, KeyLen ) == 0 && memcmp( okm + 32, second, KeyLen ) == 0 );
    else
        printf( "     (OpenSSL's HKDF would not take an empty key here; comparison skipped)\n" );
}

static void TestHandshakes( tJson const & v )
{
    Section( "handshakes" );
    tJson const & list = v["handshakes"];
    CHECK( list.Size() >= 3 );
    for ( size_t i = 0; i < list.Size(); ++i )
    {
        tJson const & h = list[i];
        st_case = h["name"].Str();
        CHECK( h["protocol_name"].Str() == "Noise_XX_25519_ChaChaPoly_SHA256" );
        CHECK( Hex( h["prologue"] ) == Bytes( Prologue, Prologue + sizeof( Prologue ) ) );

        KeyPair const cs = Key( h["initiator"]["static_private"] );
        KeyPair const ce = Key( h["initiator"]["ephemeral_private"] );
        KeyPair const ss = Key( h["responder"]["static_private"] );
        KeyPair const se = Key( h["responder"]["ephemeral_private"] );
        CHECK( HexEncode( cs.pub, KeyLen ) == h["initiator"]["static_public"].Str() );
        CHECK( HexEncode( ce.pub, KeyLen ) == h["initiator"]["ephemeral_public"].Str() );
        CHECK( HexEncode( ss.pub, KeyLen ) == h["responder"]["static_public"].Str() );
        CHECK( HexEncode( se.pub, KeyLen ) == h["responder"]["ephemeral_public"].Str() );
        CHECK( DeviceFingerprint( cs.pub ) == h["client_device_fingerprint"].Str() );

        // --- the Noise layer on its own: every message and every hash ---
        Handshake client( true, cs ), server( false, ss );
        client.SetEphemeralForTest( ce.priv );
        server.SetEphemeralForTest( se.priv );
        CHECK( HexEncode( client.Hash(), HashLen ) == h["h_after_prologue"].Str() );
        CHECK( HexEncode( server.Hash(), HashLen ) == h["h_after_prologue"].Str() );

        Bytes const p1 = Hex( h["payload_1"] ), p2 = Hex( h["payload_2"] ), p3 = Hex( h["payload_3"] );
        Bytes m, got;
        CHECK( client.Write( p1, m ) && HexOf( m ) == h["message_1"].Str() );
        CHECK( HexEncode( client.Hash(), HashLen ) == h["h_after_message_1"].Str() );
        CHECK( server.Read( Ptr( m ), m.size(), got ) && got == p1 );
        CHECK( HexEncode( server.Hash(), HashLen ) == h["h_after_message_1"].Str() );

        CHECK( server.Write( p2, m ) && HexOf( m ) == h["message_2"].Str() );
        CHECK( HexEncode( server.Hash(), HashLen ) == h["h_after_message_2"].Str() );
        CHECK( client.Read( Ptr( m ), m.size(), got ) && got == p2 );
        CHECK( HexEncode( client.Hash(), HashLen ) == h["h_after_message_2"].Str() );
        CHECK( client.HasRemoteStatic() && memcmp( client.RemoteStatic(), ss.pub, KeyLen ) == 0 );

        CHECK( client.Write( p3, m ) && HexOf( m ) == h["message_3"].Str() );
        CHECK( server.Read( Ptr( m ), m.size(), got ) && got == p3 );
        CHECK( HexEncode( client.Hash(), HashLen ) == h["h_after_message_3"].Str() );
        CHECK( HexEncode( server.Hash(), HashLen ) == h["h_after_message_3"].Str() );
        CHECK( server.HasRemoteStatic() && memcmp( server.RemoteStatic(), cs.pub, KeyLen ) == 0 );

        unsigned char first[KeyLen], second[KeyLen];
        CHECK( client.SplitKeysForTest( first, second ) );
        CHECK( HexEncode( first, KeyLen ) == h["split"]["client_to_server"].Str() );
        CHECK( HexEncode( second, KeyLen ) == h["split"]["server_to_client"].Str() );
        CHECK( server.SplitKeysForTest( first, second ) );
        CHECK( HexEncode( first, KeyLen ) == h["split"]["client_to_server"].Str() );
        CHECK( HexEncode( second, KeyLen ) == h["split"]["server_to_client"].Str() );

        // nothing more can be written or read
        CHECK( !client.Write( p1, m ) );
        CHECK( !server.Read( Ptr( m ), m.size(), got ) );

        // --- the payloads ---
        Hello hello;
        CHECK( ReadHello( Ptr( p1 ), p1.size(), hello ) );
        CHECK( hello.version == h["payload_1_fields"]["version"].Int() && hello.flags == h["payload_1_fields"]["flags"].Int() );
        Bytes made;
        WriteHello( hello, HeaderLen + KeyLen + 2 + static_cast< size_t >( h["payload_1_fields"]["padding"].Int() ), made );
        CHECK( made == p1 );

        ServerOffer offer;
        CHECK( ReadServerOffer( Ptr( p2 ), p2.size(), offer ) );
        CHECK( offer.policySeq == static_cast< uint32_t >( h["payload_2_fields"]["policy_seq"].Number() ) );
        CHECK( offer.required == ( h["payload_2_fields"]["required"].Int() == 1 ) );
        made.clear();
        SignedDocToWire( offer.cert, made );
        CHECK( HexOf( made ) == h["payload_2_fields"]["certificate"].Str() );
        made.clear();
        CHECK( WriteServerOffer( offer, made ) && made == p2 );

        ClientProof proof;
        bool const proofReads = ReadClientProof( Ptr( p3 ), p3.size(), proof );
        bool const noCertificate = h["payload_3_fields"]["certificate"].Str().compare( 0, 4, "0000" ) == 0;
        CHECK( proofReads == !noCertificate );   // a zero-length certificate is a protocol error
        if ( proofReads )
        {
            CHECK( HexEncode( proof.build, HashLen ) == h["payload_3_fields"]["build"].Str() );
            CHECK( proof.version == h["payload_3_fields"]["version"].Str() );
            CHECK( proof.platform == h["payload_3_fields"]["platform"].Str() );
            made.clear();
            CHECK( WriteClientProof( proof, made ) && made == p3 );
        }

        // --- the same exchange through the sessions, as datagrams ---
        TrustState trust;
        CHECK( ParseTrustList( h["trust"].Str(), trust.trust ) );
        int64_t const now = static_cast< int64_t >( h["now"].Number() );

        ClientSession::Setup csetup;
        csetup.key = cs;
        if ( proofReads )
        {
            csetup.cert = proof.cert;
            memcpy( csetup.build, proof.build, HashLen );
            csetup.version = proof.version;
            csetup.platform = proof.platform;
        }
        csetup.trust = trust;
        csetup.helloBytes = Hex( h["datagram_1"] ).size();

        ServerSession::Setup ssetup;
        ssetup.key = ss;
        ssetup.cert = offer.cert;
        ssetup.policySeq = offer.policySeq;
        ssetup.required = offer.required;

        ClientSession c( csetup );
        ServerSession s( ssetup );
        c.HandshakeForTest().SetEphemeralForTest( ce.priv );
        s.HandshakeForTest().SetEphemeralForTest( se.priv );

        Bytes out;
        CHECK( c.Start() && c.Pending() && HexOf( *c.Pending() ) == h["datagram_1"].Str() );
        Bytes const d1 = *c.Pending();
        CHECK( d1.size() >= MinHelloDatagram && d1.size() % 2 == 0 && d1[ d1.size() - 1 ] == 0xFF && d1[ d1.size() - 2 ] == 0xFF );
        CHECK( s.Receive( Ptr( d1 ), d1.size(), out ) == ServerSession::Event_Offer );
        CHECK( HexOf( out ) == h["datagram_2"].Str() && out.size() <= d1.size() );
        Bytes const d2 = out;
        // a repeated message 1 gets the same message 2
        CHECK( s.Receive( Ptr( d1 ), d1.size(), out ) == ServerSession::Event_Offer && out == d2 );

        TrustState held = trust;
        Hold( held, h["server_settings"]["policies"], true );
        ServerRules rules;
        rules.required = offer.required;
        CHECK( ParseGroupRules( h["server_settings"]["allow_groups"].Str(), rules.allow ) );
        rules.requireBuild = h["server_settings"]["require_build"].Int() == 1;
        rules.failClosed = h["server_settings"]["fail_closed"].Int() == 1;
        int const status = h["result"]["status"].Int();

        if ( proofReads )
        {
            CHECK( c.Receive( Ptr( d2 ), d2.size(), now, out ) == ClientSession::Event_Server );
            CHECK( c.GetState() == ClientSession::State_Proof );
            CHECK( c.Server().Identity().find( '@' ) != std::string::npos );
            CHECK( c.ServerRequired() == offer.required && c.ServerPolicySeq() == offer.policySeq );
            CHECK( c.Pending() && HexOf( *c.Pending() ) == h["datagram_3"].Str() );
            // message 2 again changes nothing
            CHECK( c.Receive( Ptr( d2 ), d2.size(), now, out ) == ClientSession::Event_None );
        }
        Bytes const d3 = Hex( h["datagram_3"] );
        CHECK( s.Receive( Ptr( d3 ), d3.size(), out ) == ServerSession::Event_Proof );
        CHECK( s.ProofReadable() == proofReads );
        CHECK( memcmp( s.ClientStatic(), cs.pub, KeyLen ) == 0 );
        Verdict const verdict = s.Judge( held, rules, now );
        CHECK( verdict.status == status );
        // the reason text is the server's own; sealed with the vector's it has to give the vector's bytes
        Bytes result;
        CHECK( s.Conclude( static_cast< unsigned char >( status ), h["result"]["reason"].Str(), result ) );
        CHECK( HexOf( result ) == h["result"]["datagram"].Str() );
        CHECK( h["result"]["type"].Int() == Kind_Result && h["result"]["counter"].Str() == "0" );
        // a repeated message 3 gets the same result
        CHECK( s.Receive( Ptr( d3 ), d3.size(), out ) == ServerSession::Event_Result && out == result );
        CHECK( s.Established() == ( status == 0 ) );

        if ( proofReads )
        {
            CHECK( c.Receive( Ptr( result ), result.size(), now, out ) == ClientSession::Event_Result );
            CHECK( c.GetResult().status == status && c.GetResult().reason == h["result"]["reason"].Str() );
            Bytes plain = Hex( h["result"]["plaintext"] );
            Result read;
            CHECK( ReadResult( Ptr( plain ), plain.size(), read ) && read.status == status );
            CHECK( c.Established() == ( status == 0 ) );
            CHECK( c.Pending() == NULL );
            // the result again is a replay
            CHECK( c.Receive( Ptr( result ), result.size(), now, out ) == ClientSession::Event_None );

            // and game datagrams go both ways
            if ( status == 0 )
            {
                Bytes const game = Hex( v["transport"]["datagrams"][0]["plaintext"] );
                Bytes sealed, opened;
                CHECK( c.Seal( Ptr( game ), game.size(), sealed ) && sealed.size() == game.size() + DatagramOverhead );
                CHECK( s.Receive( Ptr( sealed ), sealed.size(), opened ) == ServerSession::Event_Data && opened == game );
                CHECK( s.Receive( Ptr( sealed ), sealed.size(), opened ) == ServerSession::Event_None );
                CHECK( s.Seal( Ptr( game ), game.size(), sealed ) );
                CHECK( c.Receive( Ptr( sealed ), sealed.size(), now, opened ) == ClientSession::Event_Data && opened == game );
                CHECK( c.SealClose( sealed ) );
                CHECK( s.Receive( Ptr( sealed ), sealed.size(), opened ) == ServerSession::Event_Closed );
                CHECK( !s.Seal( Ptr( game ), game.size(), sealed ) );
            }
            else
            {
                Bytes sealed;
                CHECK( !c.Seal( Ptr( d1 ), 10, sealed ) && !s.Seal( Ptr( d1 ), 10, sealed ) );
            }
        }
    }
}

static ClientSession::Setup ClientSetup( tJson const & h )
{
    ClientSession::Setup setup;
    setup.key = Key( h["initiator"]["static_private"] );
    Bytes const p3 = Hex( h["payload_3"] );
    ClientProof proof;
    if ( ReadClientProof( Ptr( p3 ), p3.size(), proof ) )
    {
        setup.cert = proof.cert;
        memcpy( setup.build, proof.build, HashLen );
        setup.version = proof.version;
        setup.platform = proof.platform;
    }
    ParseTrustList( h["trust"].Str(), setup.trust.trust );
    setup.helloBytes = Hex( h["datagram_1"] ).size();
    return setup;
}

static ServerSession::Setup ServerSetup( tJson const & h )
{
    ServerSession::Setup setup;
    setup.key = Key( h["responder"]["static_private"] );
    Bytes const p2 = Hex( h["payload_2"] );
    ServerOffer offer;
    if ( ReadServerOffer( Ptr( p2 ), p2.size(), offer ) )
    {
        setup.cert = offer.cert;
        setup.policySeq = offer.policySeq;
        setup.required = offer.required;
    }
    return setup;
}

static void TestHandshakesInvalid( tJson const & v )
{
    Section( "handshakes, invalid" );
    tJson const & h0 = v["handshakes"][0];
    int64_t const now = static_cast< int64_t >( h0["now"].Number() );
    KeyPair const ce = Key( h0["initiator"]["ephemeral_private"] );
    KeyPair const se = Key( h0["responder"]["ephemeral_private"] );

    tJson const & list = v["handshakes_invalid"];
    CHECK( list.Size() > 0 );
    for ( size_t i = 0; i < list.Size(); ++i )
    {
        tJson const & c = list[i];
        st_case = c["name"].Str();
        std::string const expect = c["expect"].Str();
        Bytes const d1 = Hex( c["datagram_1"] );
        Bytes out;

        if ( c["side"].Str() == "responder" )
        {
            ServerSession s( ServerSetup( h0 ) );
            s.HandshakeForTest().SetEphemeralForTest( se.priv );
            if ( c["datagram_3"].IsNull() )
            {
                // handed a bad message 1: fails, and sends nothing
                CHECK( s.Receive( Ptr( d1 ), d1.size(), out ) == ServerSession::Event_None && out.empty() );
                CHECK( s.GetState() == ServerSession::State_New || s.GetState() == ServerSession::State_Failed );
            }
            else
            {
                Bytes const d3 = Hex( c["datagram_3"] );
                CHECK( s.Receive( Ptr( d1 ), d1.size(), out ) == ServerSession::Event_Offer );
                CHECK( HexOf( out ) == c["datagram_2"].Str() );
                CHECK( s.Receive( Ptr( d3 ), d3.size(), out ) == ServerSession::Event_None && out.empty() );
                // the handshake is as it was: the real message 3 still works
                Bytes const real = Hex( h0["datagram_3"] );
                CHECK( s.Receive( Ptr( real ), real.size(), out ) == ServerSession::Event_Proof );
            }
        }
        else
        {
            ClientSession client( ClientSetup( h0 ) );
            client.HandshakeForTest().SetEphemeralForTest( ce.priv );
            CHECK( client.Start() && client.Pending() && *client.Pending() == d1 );
            Bytes const d2 = Hex( c["datagram_2"] );
            ClientSession::Event const event = client.Receive( Ptr( d2 ), d2.size(), now, out );
            if ( expect == "decrypt" || expect == "protocol" )
            {
                // not an authentic message 2: nothing changes, nothing is sent
                CHECK( event == ClientSession::Event_None );
                CHECK( client.GetState() == ClientSession::State_Hello && client.Pending() && *client.Pending() == d1 );
                Bytes const real = Hex( h0["datagram_2"] );
                CHECK( client.Receive( Ptr( real ), real.size(), now, out ) == ClientSession::Event_Server );
                CHECK( client.GetState() == ClientSession::State_Proof );
            }
            else
            {
                // It reads as a Noise message and is not a verified server's:
                // no message 3, ever. It is dropped like a forgery (anyone who
                // sees message 1 can make one), the fault is remembered, and
                // the handshake waits on as it was (C2).
                CHECK( event == ClientSession::Event_None );
                CHECK( client.GetState() == ClientSession::State_Hello );
                if ( !CHECK( expect == DocResultName( client.ServerFault() ) ) )
                    printf( "     expected %s, got %s\n", expect.c_str(), DocResultName( client.ServerFault() ) );
                CHECK( client.Pending() && *client.Pending() == d1 );
                Bytes sealed;
                CHECK( !client.Seal( Ptr( d1 ), 10, sealed ) );
                // the real server's message 2 still completes the step
                Bytes const real = Hex( h0["datagram_2"] );
                CHECK( client.Receive( Ptr( real ), real.size(), now, out ) == ClientSession::Event_Server );
                CHECK( client.GetState() == ClientSession::State_Proof );
                CHECK( client.Pending() && HexOf( *client.Pending() ) == h0["datagram_3"].Str() );

                // and with no real one, running out of time is what says "not verified"
                ClientSession alone( ClientSetup( h0 ) );
                alone.HandshakeForTest().SetEphemeralForTest( ce.priv );
                CHECK( alone.Start() );
                CHECK( alone.Receive( Ptr( d2 ), d2.size(), now, out ) == ClientSession::Event_None );
                alone.TimedOut();
                CHECK( alone.GetState() == ClientSession::State_Unverified && alone.Pending() == NULL );
                CHECK( expect == DocResultName( alone.ServerFault() ) );
                CHECK( alone.Receive( Ptr( real ), real.size(), now, out ) == ClientSession::Event_None );
            }
        }
    }

    Section( "handshakes, recover" );
    tJson const & recover = v["handshakes_recover"];
    CHECK( recover.Size() > 0 );
    TrustState held;
    ParseTrustList( h0["trust"].Str(), held.trust );
    Hold( held, h0["server_settings"]["policies"], true );
    ServerRules rules;
    ParseGroupRules( h0["server_settings"]["allow_groups"].Str(), rules.allow );
    rules.requireBuild = h0["server_settings"]["require_build"].Int() == 1;
    rules.failClosed = h0["server_settings"]["fail_closed"].Int() == 1;
    for ( size_t i = 0; i < recover.Size(); ++i )
    {
        tJson const & c = recover[i];
        st_case = c["name"].Str();
        Bytes out, last;
        if ( c["side"].Str() == "initiator" )
        {
            ClientSession client( ClientSetup( h0 ) );
            client.HandshakeForTest().SetEphemeralForTest( ce.priv );
            CHECK( client.Start() );
            for ( size_t d = 0; d < c["deliver"].Size(); ++d )
            {
                Bytes const datagram = Hex( c["deliver"][d] );
                ClientSession::Event const event = client.Receive( Ptr( datagram ), datagram.size(), now, out );
                CHECK( ( event == ClientSession::Event_Server ) == ( d + 1 == c["deliver"].Size() ) );
            }
            CHECK( client.Pending() && HexOf( *client.Pending() ) == c["expect_datagram"].Str() );
        }
        else
        {
            ServerSession s( ServerSetup( h0 ) );
            s.HandshakeForTest().SetEphemeralForTest( se.priv );
            for ( size_t d = 0; d < c["deliver"].Size(); ++d )
            {
                Bytes const datagram = Hex( c["deliver"][d] );
                ServerSession::Event const event = s.Receive( Ptr( datagram ), datagram.size(), out );
                if ( d == 0 )
                    CHECK( event == ServerSession::Event_Offer );
                else
                    CHECK( ( event == ServerSession::Event_Proof ) == ( d + 1 == c["deliver"].Size() ) );
            }
            Verdict const verdict = s.Judge( held, rules, now );
            CHECK( verdict.status == Status_Admitted );
            CHECK( s.Conclude( verdict.status, h0["result"]["reason"].Str(), last ) );
            CHECK( HexOf( last ) == c["expect_datagram"].Str() );
        }
    }
}

// ---------------------------------------------------------------------------
// admission
// ---------------------------------------------------------------------------

static void TestAdmission( tJson const & v )
{
    Section( "admission" );
    tJson const & list = v["admission"];
    CHECK( list.Size() > 0 );
    for ( size_t i = 0; i < list.Size(); ++i )
    {
        tJson const & c = list[i];
        st_case = c["name"].Str();
        TrustState state;
        CHECK( ParseTrustList( c["trust"].Str(), state.trust ) );
        Hold( state, c["policies"], false );
        ServerRules rules;
        rules.required = true;
        CHECK( ParseGroupRules( c["allow_groups"].Str(), rules.allow ) );
        rules.requireBuild = c["require_build"].Int() == 1;
        rules.failClosed = c["fail_closed"].Int() == 1;

        SignedDoc const cert = DocFromWire( Hex( c["certificate"] ) );
        Bytes const peer = Hex( c["client_static"] ), build = Hex( c["build"] );
        CHECK( peer.size() == KeyLen && build.size() == HashLen );
        Verdict const verdict = Admit( cert, Ptr( peer ), Ptr( build ), state, rules,
                                       static_cast< int64_t >( c["now"].Number() ) );
        if ( !CHECK( verdict.status == c["expect_status"].Int() ) )
            printf( "     expected status %d, got %d (%s)\n", c["expect_status"].Int(), verdict.status, verdict.reason.c_str() );
        std::string const identity = verdict.status == Status_Admitted ? verdict.cert.Identity() : std::string();
        CHECK( identity == c["expect_identity"].Str() );
        CHECK( !verdict.reason.empty() && verdict.reason.size() <= MaxReasonLen && Printable( verdict.reason, 500 ) == verdict.reason );
        if ( verdict.status == Status_Admitted && rules.requireBuild )
            CHECK( !verdict.buildLabel.empty() );
    }
}

// ---------------------------------------------------------------------------
// protected datagrams and the replay window
// ---------------------------------------------------------------------------

// what a session lets through: a server takes game data and close, a client the result as well
static bool Takes( bool server, int type )
{
    return type == Kind_Data || type == Kind_Close || ( !server && type == Kind_Result );
}

static void TestTransport( tJson const & v )
{
    Section( "transport" );
    tJson const & t = v["transport"];
    CHECK( Hex( t["magic"] ) == Bytes( Magic, Magic + sizeof( Magic ) ) );
    Bytes const c2s = Hex( t["client_to_server_key"] ), s2c = Hex( t["server_to_client_key"] );
    CHECK( c2s.size() == KeyLen && s2c.size() == KeyLen );
    CHECK( HexOf( c2s ) == v["handshakes"][0]["split"]["client_to_server"].Str() );

    tJson const & good = t["datagrams"];
    CHECK( good.Size() > 0 );
    for ( size_t i = 0; i < good.Size(); ++i )
    {
        tJson const & c = good[i];
        std::ostringstream name;
        name << c["direction"].Str() << " type " << c["type"].Int() << " counter " << c["counter"].Str();
        st_case = name.str();
        bool const toServer = c["direction"].Str() == "client_to_server";
        Bytes const plain = Hex( c["plaintext"] ), datagram = Hex( c["datagram"] );
        int const type = c["type"].Int();
        uint64_t const counter = Counter( c["counter"] );
        CHECK( HexOf( Bytes( datagram.begin(), datagram.begin() + HeaderLen ) ) == c["header"].Str() );
        CHECK( DatagramType( Ptr( datagram ), datagram.size() ) == type );

        // the sender of this direction seals; a fresh receiver opens
        Transport sender, receiver;
        CHECK( toServer ? sender.Init( Ptr( c2s ), Ptr( s2c ) ) : sender.Init( Ptr( s2c ), Ptr( c2s ) ) );
        CHECK( toServer ? receiver.Init( Ptr( s2c ), Ptr( c2s ) ) : receiver.Init( Ptr( c2s ), Ptr( s2c ) ) );
        sender.SetSendCounterForTest( counter );
        Bytes sealed;
        CHECK( sender.Seal( type, Ptr( plain ), plain.size(), sealed ) && sealed == datagram );
        CHECK( sealed.size() == plain.size() + DatagramOverhead );
        CHECK( sender.Sent() == counter + 1 );

        Bytes opened;
        int openedType = 0;
        uint64_t openedCounter = ~static_cast< uint64_t >( 0 );
        CHECK( receiver.Open( Ptr( datagram ), datagram.size(), opened, openedType, &openedCounter ) );
        CHECK( opened == plain && openedType == type && openedCounter == counter );
        CHECK( Takes( toServer, openedType ) );
        // a second time it is a replay
        CHECK( !receiver.Open( Ptr( datagram ), datagram.size(), opened, openedType ) && opened.empty() );
        CHECK( receiver.droppedReplay == 1 && receiver.opened == 1 );

        // every single bit of it matters
        bool allDropped = true;
        for ( size_t bit = 0; bit < datagram.size() * 8 && allDropped; ++bit )
        {
            Bytes damaged = datagram;
            damaged[bit / 8] = static_cast< unsigned char >( damaged[bit / 8] ^ ( 1 << ( bit % 8 ) ) );
            Transport fresh;
            toServer ? fresh.Init( Ptr( s2c ), Ptr( c2s ) ) : fresh.Init( Ptr( c2s ), Ptr( s2c ) );
            int damagedType = 0;
            allDropped = !fresh.Open( Ptr( damaged ), damaged.size(), opened, damagedType ) && opened.empty();
        }
        CHECK( allDropped );
    }

    tJson const & bad = t["invalid"];
    CHECK( bad.Size() > 0 );
    for ( size_t i = 0; i < bad.Size(); ++i )
    {
        tJson const & c = bad[i];
        st_case = c["name"].Str();
        bool const toServer = c["direction"].Str() == "client_to_server";
        Bytes const datagram = Hex( c["datagram"] );
        Transport receiver;
        CHECK( toServer ? receiver.Init( Ptr( s2c ), Ptr( c2s ) ) : receiver.Init( Ptr( c2s ), Ptr( s2c ) ) );
        Bytes opened;
        int type = 0;
        bool const taken = receiver.Open( Ptr( datagram ), datagram.size(), opened, type ) && Takes( toServer, type );
        CHECK( !taken );
        CHECK( c["expect"].Str() == "drop" );
    }

    tJson const & refusals = t["refusals"];
    CHECK( refusals.Size() > 0 );
    for ( size_t i = 0; i < refusals.Size(); ++i )
    {
        st_case = "refusal " + refusals[i]["reason"].Str();
        Result result;
        result.status = static_cast< unsigned char >( refusals[i]["status"].Int() );
        result.reason = refusals[i]["reason"].Str();
        Bytes datagram;
        WriteRefusal( result, datagram );
        CHECK( HexOf( datagram ) == refusals[i]["datagram"].Str() );
        Result read;
        CHECK( ReadRefusal( Ptr( datagram ), datagram.size(), read ) && read.status == result.status && read.reason == result.reason );
        CHECK( DatagramType( Ptr( datagram ), datagram.size() ) == Kind_Refusal );
    }

    st_case = "the counter runs out";
    Transport sender;
    CHECK( sender.Init( Ptr( c2s ), Ptr( s2c ) ) );
    sender.SetSendCounterForTest( ( static_cast< uint64_t >( 1 ) << 62 ) - 1 );
    Bytes sealed;
    unsigned char byte = 0;
    CHECK( !sender.Exhausted() && sender.Seal( Kind_Data, &byte, 1, sealed ) );
    CHECK( sender.Exhausted() && !sender.Seal( Kind_Data, &byte, 1, sealed ) && sealed.empty() );

    st_case = "types and sizes";
    Transport plainSender;
    CHECK( plainSender.Init( Ptr( c2s ), Ptr( s2c ) ) );
    CHECK( !plainSender.Seal( Kind_Hello, &byte, 1, sealed ) && !plainSender.Seal( Kind_Refusal, &byte, 1, sealed ) );
    CHECK( !plainSender.Seal( 8, &byte, 1, sealed ) && !plainSender.Seal( 0, &byte, 1, sealed ) );
    unsigned char small[DatagramOverhead];
    size_t n = 0;
    CHECK( !plainSender.Seal( Kind_Data, &byte, 1, small, sizeof( small ), n ) );   // no room for the byte
    CHECK( plainSender.Seal( Kind_Data, &byte, 0, small, sizeof( small ), n ) && n == DatagramOverhead );
    Transport unready;
    int type = 0;
    Bytes opened;
    CHECK( !unready.Seal( Kind_Data, &byte, 1, sealed ) && !unready.Open( small, sizeof( small ), opened, type ) );
}

static void TestReplay( tJson const & v )
{
    Section( "replay window" );
    tJson const & list = v["replay"];
    CHECK( list.Size() > 0 );
    for ( size_t i = 0; i < list.Size(); ++i )
    {
        st_case = list[i]["name"].Str();
        ReplayFilter window;
        tJson const & steps = list[i]["steps"];
        for ( size_t s = 0; s < steps.Size(); ++s )
        {
            uint64_t const counter = Counter( steps[s]["counter"] );
            bool const accept = window.Fresh( counter );
            if ( !CHECK( accept == ( steps[s]["expect"].Str() == "accept" ) ) )
                printf( "     step %d, counter %s\n", static_cast< int >( s ), steps[s]["counter"].Str().c_str() );
            if ( accept )
                window.Mark( counter );
        }
    }

    // against the rule written out the slow way, over a long random walk
    st_case = "random walk against the plain rule";
    ReplayFilter window;
    std::set< uint64_t > taken;
    uint64_t top = 0, base = 5000;
    bool any = false, agree = true;
    for ( int step = 0; step < 200000 && agree; ++step )
    {
        uint32_t const r = Rand();
        uint64_t counter;
        if ( r % 97 == 0 )
            counter = base + ( Rand() % 6000 );             // far ahead or far behind
        else
            counter = base + 2000 + ( Rand() % 1200 );      // around the top
        if ( r % 5000 == 0 )
            base += 3000;
        bool expect;
        if ( !any || counter > top )
            expect = true;
        else if ( counter == top || top - counter > 1024 )
            expect = false;
        else
            expect = taken.count( counter ) == 0;
        agree = window.Fresh( counter ) == expect;
        if ( expect )
        {
            window.Mark( counter );
            taken.insert( counter );
            if ( !any || counter > top )
                top = counter;
            any = true;
        }
    }
    CHECK( agree );
    CHECK( window.Top() == top );

    st_case = "edges";
    ReplayFilter edge;
    edge.Mark( 2000 );
    CHECK( edge.Fresh( 976 ) && !edge.Fresh( 975 ) && !edge.Fresh( 2000 ) && edge.Fresh( 2001 ) );
    CHECK( !edge.Fresh( static_cast< uint64_t >( 1 ) << 62 ) && edge.Fresh( ( static_cast< uint64_t >( 1 ) << 62 ) - 1 ) );
    edge.Mark( 976 );
    CHECK( !edge.Fresh( 976 ) );
    edge.Mark( 2001 );      // 976 falls out of the window, 977 is the last one in
    CHECK( !edge.Fresh( 976 ) && edge.Fresh( 977 ) );
}

// ---------------------------------------------------------------------------
// what the vectors cannot reach
// ---------------------------------------------------------------------------

static void TestKeyFiles()
{
    Section( "key files" );
    std::string const path = "rclva-selftest.key", pub = "rclva-selftest.pub";
    remove( path.c_str() );
    remove( pub.c_str() );
    remove( ( path + ".unreadable" ).c_str() );

    st_case = "make, save, load";
    KeyPair made, loaded;
    bool created = false;
    CHECK( LoadKeyFile( path, loaded ) == KeyFile_Missing );
    CHECK( LoadOrCreateKeyFile( path, pub, made, created ) == KeyFile_Ok && created );
    CHECK( LoadKeyFile( path, loaded ) == KeyFile_Ok );
    CHECK( memcmp( made.priv, loaded.priv, KeyLen ) == 0 && memcmp( made.pub, loaded.pub, KeyLen ) == 0 );
    KeyPair again;
    CHECK( LoadOrCreateKeyFile( path, pub, again, created ) == KeyFile_Ok && !created );
    CHECK( memcmp( made.priv, again.priv, KeyLen ) == 0 );

    st_case = "the public file";
    std::string text;
    {
        std::ifstream file( pub.c_str(), std::ios::binary );
        std::getline( file, text );
    }
    CHECK( text == Base64Encode( made.pub, KeyLen ) );

    st_case = "at rest";
    std::string stored;
    {
        std::ifstream file( path.c_str(), std::ios::binary );
        std::ostringstream all;
        all << file.rdbuf();
        stored = all.str();
    }
    CHECK( stored.compare( 0, 12, "rclva-key 1\n" ) == 0 );
    // the private key is not in the file as it is, in base64 or in hex
#ifdef _WIN32
    CHECK( stored.find( "protection dpapi\n" ) != std::string::npos );
    CHECK( stored.find( Base64Encode( made.priv, KeyLen ) ) == std::string::npos );
    CHECK( stored.find( std::string( reinterpret_cast< const char * >( made.priv ), KeyLen ) ) == std::string::npos );
#else
    CHECK( stored.find( "protection mode-0600\n" ) != std::string::npos );
#endif
    CHECK( stored.find( HexEncode( made.priv, KeyLen ) ) == std::string::npos );

    st_case = "a damaged file is not a key";
    {
        // near the end of the data: on Windows that is inside what DPAPI
        // authenticates (the front of its blob is a header it does not check)
        std::string damaged = stored;
        size_t const at = damaged.size() - 14;
        damaged[at] = damaged[at] == 'A' ? 'B' : 'A';
        std::ofstream file( path.c_str(), std::ios::binary | std::ios::trunc );
        file << damaged;
    }
#ifndef _WIN32
    // (elsewhere the data is the key itself: any 32 bytes are a key, so damage shows as another key)
    CHECK( LoadKeyFile( path, loaded ) == KeyFile_Ok && memcmp( made.priv, loaded.priv, KeyLen ) != 0 );
#else
    CHECK( LoadKeyFile( path, loaded ) == KeyFile_Unreadable );
    KeyPair fresh;
    CHECK( LoadOrCreateKeyFile( path, pub, fresh, created ) == KeyFile_Ok && created );
    CHECK( memcmp( made.priv, fresh.priv, KeyLen ) != 0 );
    KeyPair kept;
    CHECK( LoadKeyFile( path + ".unreadable", kept ) == KeyFile_Unreadable );   // moved aside, not lost
#endif
    {
        std::ofstream file( path.c_str(), std::ios::binary | std::ios::trunc );
        file << "rclva-key 2\nprotection none\ndata AAAA\n";
    }
    CHECK( LoadKeyFile( path, loaded ) == KeyFile_Unreadable );
    {
        std::ofstream file( path.c_str(), std::ios::binary | std::ios::trunc );
        file << std::string( 20000, 'A' );
    }
    CHECK( LoadKeyFile( path, loaded ) == KeyFile_Unreadable );
    {
        std::ofstream file( path.c_str(), std::ios::binary | std::ios::trunc );
    }
    CHECK( LoadKeyFile( path, loaded ) == KeyFile_Unreadable );
    static const unsigned char zero[KeyLen] = { 0 };
    CHECK( memcmp( loaded.priv, zero, KeyLen ) == 0 );     // nothing is left in a key that did not load

    st_case = "keys";
    KeyPair a, b;
    CHECK( GenerateKeyPair( a ) && GenerateKeyPair( b ) && memcmp( a.priv, b.priv, KeyLen ) != 0 );
    KeyPair copy = a;
    memset( copy.pub, 0, KeyLen );
    CHECK( DerivePublic( copy ) && memcmp( copy.pub, a.pub, KeyLen ) == 0 );
    a.Clear();
    CHECK( memcmp( a.priv, zero, KeyLen ) == 0 );

    remove( path.c_str() );
    remove( pub.c_str() );
    remove( ( path + ".unreadable" ).c_str() );
    remove( ( path + ".tmp" ).c_str() );
}

// one admitted pair of sessions from the first handshake's keys, with random ephemerals
struct Pair
{
    ClientSession * client;
    ServerSession * server;
    int64_t now;

    explicit Pair( tJson const & v ): client( NULL ), server( NULL ), now( 0 )
    {
        tJson const & h = v["handshakes"][0];
        now = static_cast< int64_t >( h["now"].Number() );
        client = new ClientSession( ClientSetup( h ) );
        server = new ServerSession( ServerSetup( h ) );
        Bytes out, result;
        TrustState held;
        ParseTrustList( h["trust"].Str(), held.trust );
        Hold( held, h["server_settings"]["policies"], true );
        ServerRules rules;
        bool ok = client->Start();
        Bytes const d1 = *client->Pending();
        ok = ok && server->Receive( Ptr( d1 ), d1.size(), out ) == ServerSession::Event_Offer;
        Bytes const d2 = out;
        ok = ok && client->Receive( Ptr( d2 ), d2.size(), now, out ) == ClientSession::Event_Server;
        Bytes const d3 = *client->Pending();
        ok = ok && server->Receive( Ptr( d3 ), d3.size(), out ) == ServerSession::Event_Proof;
        Verdict const verdict = server->Judge( held, rules, now );
        ok = ok && server->Conclude( verdict.status, verdict.reason, result );
        ok = ok && client->Receive( Ptr( result ), result.size(), now, out ) == ClientSession::Event_Result;
        if ( !ok || !client->Established() || !server->Established() )
        {
            printf( "FAIL: could not set up a pair of sessions\n" );
            ++st_failures;
        }
    }
    ~Pair()
    {
        delete client;
        delete server;
    }
};

static void TestSessions( tJson const & v )
{
    Section( "sessions" );
    tJson const & h = v["handshakes"][0];
    int64_t const now = static_cast< int64_t >( h["now"].Number() );

    st_case = "loss, reordering and duplicates";
    {
        Pair pair( v );
        // 4000 game datagrams each way through a bad line: a fifth lost, the rest
        // delivered in a shuffled order within 40, one in ten twice
        for ( int direction = 0; direction < 2; ++direction )
        {
            std::vector< Bytes > sent, wire;
            for ( int i = 0; i < 4000; ++i )
            {
                Bytes game( 4 + Rand() % 300 );
                for ( size_t b = 0; b < game.size(); ++b )
                    game[b] = static_cast< unsigned char >( Rand() >> 9 );
                game[0] = static_cast< unsigned char >( i );
                game[1] = static_cast< unsigned char >( i >> 8 );
                Bytes sealed;
                bool const ok = direction == 0 ? pair.client->Seal( Ptr( game ), game.size(), sealed )
                                               : pair.server->Seal( Ptr( game ), game.size(), sealed );
                if ( !ok )
                    CHECK( ok );
                sent.push_back( game );
                wire.push_back( sealed );
            }
            std::vector< size_t > order;
            for ( size_t i = 0; i < wire.size(); ++i )
            {
                if ( Rand() % 5 == 0 )
                    continue;
                order.push_back( i );
                if ( Rand() % 10 == 0 )
                    order.push_back( i );
            }
            for ( size_t i = 0; i + 1 < order.size(); ++i )
                std::swap( order[i], order[ i + Rand() % std::min< size_t >( 40, order.size() - i ) ] );

            std::set< size_t > arrived;
            bool right = true;
            size_t duplicates = 0;
            for ( size_t i = 0; i < order.size() && right; ++i )
            {
                Bytes const & datagram = wire[ order[i] ];
                Bytes out;
                bool const data = direction == 0
                    ? pair.server->Receive( Ptr( datagram ), datagram.size(), out ) == ServerSession::Event_Data
                    : pair.client->Receive( Ptr( datagram ), datagram.size(), now, out ) == ClientSession::Event_Data;
                if ( arrived.count( order[i] ) )
                {
                    right = !data;      // a duplicate is never delivered twice
                    ++duplicates;
                }
                else
                {
                    right = data && out == sent[ order[i] ];    // everything else is, whole
                    arrived.insert( order[i] );
                }
            }
            CHECK( right );
            CHECK( arrived.size() > 3000 && duplicates > 200 );
        }
    }

    st_case = "what the other side sealed for itself does not open";
    {
        Pair pair( v );
        Bytes game( 50, 7 ), sealed, out;
        CHECK( pair.client->Seal( Ptr( game ), game.size(), sealed ) );
        // reflected back at the client
        CHECK( pair.client->Receive( Ptr( sealed ), sealed.size(), now, out ) == ClientSession::Event_None );
        CHECK( pair.server->Seal( Ptr( game ), game.size(), sealed ) );
        CHECK( pair.server->Receive( Ptr( sealed ), sealed.size(), out ) == ServerSession::Event_None );
        // one session's datagram into another session
        Pair other( v );
        CHECK( pair.client->Seal( Ptr( game ), game.size(), sealed ) );
        CHECK( other.server->Receive( Ptr( sealed ), sealed.size(), out ) == ServerSession::Event_None );
        CHECK( pair.server->Receive( Ptr( sealed ), sealed.size(), out ) == ServerSession::Event_Data );
    }

    st_case = "a game datagram before the result means admitted";
    {
        ClientSession client( ClientSetup( h ) );
        ServerSession server( ServerSetup( h ) );
        Bytes out, result, sealed;
        CHECK( client.Start() );
        Bytes const d1 = *client.Pending();
        CHECK( server.Receive( Ptr( d1 ), d1.size(), out ) == ServerSession::Event_Offer );
        Bytes const d2 = out;
        CHECK( client.Receive( Ptr( d2 ), d2.size(), now, out ) == ClientSession::Event_Server );
        Bytes const d3 = *client.Pending();
        CHECK( server.Receive( Ptr( d3 ), d3.size(), out ) == ServerSession::Event_Proof );
        // nothing is taken or given before the verdict
        Bytes game( 20, 1 );
        CHECK( !server.Seal( Ptr( game ), game.size(), sealed ) );
        CHECK( server.Conclude( Status_Admitted, "admitted", result ) );
        CHECK( server.Seal( Ptr( game ), game.size(), sealed ) );
        // the result is lost; the game datagram arrives
        CHECK( client.Receive( Ptr( sealed ), sealed.size(), now, out ) == ClientSession::Event_Data && out == game );
        CHECK( client.Established() && client.GetResult().status == Status_Admitted && client.Pending() == NULL );
        // the late result changes nothing
        CHECK( client.Receive( Ptr( result ), result.size(), now, out ) == ClientSession::Event_None );
        CHECK( client.Established() );
    }

    st_case = "refused: nothing flows";
    {
        ClientSession client( ClientSetup( h ) );
        ServerSession server( ServerSetup( h ) );
        Bytes out, result, sealed;
        client.Start();
        Bytes const d1 = *client.Pending();
        server.Receive( Ptr( d1 ), d1.size(), out );
        Bytes const d2 = out;
        client.Receive( Ptr( d2 ), d2.size(), now, out );
        Bytes const d3 = *client.Pending();
        CHECK( server.Receive( Ptr( d3 ), d3.size(), out ) == ServerSession::Event_Proof );
        CHECK( server.Conclude( Status_GroupNotAllowed, "group not allowed", result ) );
        CHECK( server.GetState() == ServerSession::State_Refused );
        Bytes game( 20, 1 );
        CHECK( !server.Seal( Ptr( game ), game.size(), sealed ) );
        CHECK( client.Receive( Ptr( result ), result.size(), now, out ) == ClientSession::Event_Result );
        CHECK( client.GetState() == ClientSession::State_Refused && client.GetResult().status == Status_GroupNotAllowed );
        CHECK( client.GetResult().reason == "group not allowed" );
        CHECK( !client.Seal( Ptr( game ), game.size(), sealed ) && client.Pending() == NULL );
        // and a refused client's "game data" is not taken, even well sealed (it has the keys)
        CHECK( server.Receive( Ptr( d3 ), d3.size(), out ) == ServerSession::Event_Result && out == result );
    }

    st_case = "a device without a certificate stops after message 2";
    {
        ClientSession::Setup setup = ClientSetup( h );
        setup.cert = SignedDoc();
        ClientSession client( setup );
        ServerSession server( ServerSetup( h ) );
        Bytes out;
        CHECK( client.Start() );
        Bytes const d1 = *client.Pending();
        CHECK( server.Receive( Ptr( d1 ), d1.size(), out ) == ServerSession::Event_Offer );
        Bytes const d2 = out;
        CHECK( client.Receive( Ptr( d2 ), d2.size(), now, out ) == ClientSession::Event_Server );
        CHECK( client.GetState() == ClientSession::State_NoCertificate );
        CHECK( client.ServerRequired() && client.Server().kind == Cert_Server );
        CHECK( client.Pending() == NULL );      // no message 3, ever
        Bytes sealed;
        CHECK( !client.Seal( Ptr( d1 ), 10, sealed ) );
        ClientProof none;
        Bytes payload;
        CHECK( !WriteClientProof( none, payload ) );
    }

    st_case = "a revoked server is not a verified server";
    {
        ClientSession::Setup setup = ClientSetup( h );
        // a policy of the server's authority that revokes the server's serial
        ServerSession::Setup ssetup = ServerSetup( h );
        Certificate serverCert;
        CHECK( ReadCertificate( ssetup.cert, setup.trust.trust, serverCert ) == Doc_Ok );
        SignedDoc policyDoc;
        policyDoc.body = "rclva-policy 1\nauthority " + serverCert.authority + "\nseq 9000\nissued 1764003000\nexpires 1764006600\nrevoked " +
                         serverCert.serial + "\n";
        CHECK( Sign( Hex( v["keys"]["authority"]["seed"] ), policyDoc.body, policyDoc.sig ) );
        Policy policy;
        CHECK( ReadPolicy( policyDoc, setup.trust.trust, policy ) == Doc_Ok );
        CHECK( setup.trust.Keep( policy ) == Doc_Ok );

        ClientSession client( setup );
        ServerSession server( ssetup );
        Bytes out;
        client.Start();
        Bytes const d1 = *client.Pending();
        server.Receive( Ptr( d1 ), d1.size(), out );
        Bytes const d2 = out;
        CHECK( client.Receive( Ptr( d2 ), d2.size(), now, out ) == ClientSession::Event_None );
        CHECK( client.GetState() == ClientSession::State_Hello && client.ServerFault() == Doc_Revoked );
        client.TimedOut();
        CHECK( client.GetState() == ClientSession::State_Unverified && client.Pending() == NULL );
        // the same list, long expired, still counts for the server's certificate (4.2)
        CHECK( policy.Expired( now + 100000 ) );
        ClientSession later( setup );
        ServerSession server2( ssetup );
        later.Start();
        Bytes const e1 = *later.Pending();
        server2.Receive( Ptr( e1 ), e1.size(), out );
        Bytes const e2 = out;
        CHECK( later.Receive( Ptr( e2 ), e2.size(), now + 1000, out ) == ClientSession::Event_None );
        CHECK( later.ServerFault() == Doc_Revoked && later.Pending() != NULL );
    }

    st_case = "a plain refusal is shown, not obeyed";
    {
        ClientSession client( ClientSetup( h ) );
        ServerSession server( ServerSetup( h ) );
        Bytes out, refusal;
        client.Start();
        Result result;
        result.status = Status_PolicyUnavailable;
        result.reason = "go away";
        WriteRefusal( result, refusal );
        CHECK( client.Receive( Ptr( refusal ), refusal.size(), now, out ) == ClientSession::Event_Refusal );
        CHECK( client.Refusal().status == Status_PolicyUnavailable && client.Refusal().reason == "go away" );
        CHECK( client.GetState() == ClientSession::State_Hello && client.Pending() != NULL );
        // the handshake still completes
        Bytes const d1 = *client.Pending();
        CHECK( server.Receive( Ptr( d1 ), d1.size(), out ) == ServerSession::Event_Offer );
        Bytes const d2 = out;
        CHECK( client.Receive( Ptr( d2 ), d2.size(), now, out ) == ClientSession::Event_Server );
        CHECK( client.GetState() == ClientSession::State_Proof );
        // a server never takes one
        CHECK( server.Receive( Ptr( refusal ), refusal.size(), out ) == ServerSession::Event_None );
    }

    st_case = "another message 1 from the same address";
    {
        ClientSession first( ClientSetup( h ) ), second( ClientSetup( h ) );
        ServerSession server( ServerSetup( h ) );
        Bytes out;
        first.Start();
        second.Start();
        Bytes const a = *first.Pending(), b = *second.Pending();
        CHECK( a != b );
        CHECK( server.Receive( Ptr( a ), a.size(), out ) == ServerSession::Event_Offer );
        CHECK( server.SameHello( Ptr( a ), a.size() ) && !server.SameHello( Ptr( b ), b.size() ) );
        // this session does not answer the other one; whoever holds it starts a new session
        CHECK( server.Receive( Ptr( b ), b.size(), out ) == ServerSession::Event_None && out.empty() );
    }

    st_case = "message 2 never longer than message 1";
    {
        // a server whose certificate would make message 2 longer than the 512 bytes it was sent
        ServerSession::Setup setup = ServerSetup( h );
        std::string groups;
        for ( int g = 0; g < 16; ++g )
            groups += std::string( g ? "," : "" ) + "group-number-" + static_cast< char >( 'a' + g ) + "-padding";
        setup.cert.body = "rclva-cert 1\nauthority rcl\nserial 00000999\nkind server\nsubject big\nkey " +
                          Base64Encode( setup.key.pub, KeyLen ) + "\ngroups " + groups +
                          "\nnot-before 1764000000\nnot-after 1764604800\n";
        CHECK( Sign( Hex( v["keys"]["authority"]["seed"] ), setup.cert.body, setup.cert.sig ) );
        ClientSession small( ClientSetup( h ) );
        ServerSession server( setup );
        Bytes out;
        small.Start();
        Bytes const d1 = *small.Pending();
        CHECK( server.Receive( Ptr( d1 ), d1.size(), out ) == ServerSession::Event_None && out.empty() );
        // with room, it answers, and the client verifies that certificate
        ClientSession::Setup bigger = ClientSetup( h );
        bigger.helloBytes = 1200;
        ClientSession large( bigger );
        ServerSession server2( setup );
        large.Start();
        Bytes const e1 = *large.Pending();
        CHECK( e1.size() == 1200 );
        CHECK( server2.Receive( Ptr( e1 ), e1.size(), out ) == ServerSession::Event_Offer && out.size() > 512 && out.size() <= 1200 );
        Bytes const e2 = out;
        CHECK( large.Receive( Ptr( e2 ), e2.size(), now, out ) == ClientSession::Event_Server );
        CHECK( large.GetState() == ClientSession::State_Proof && large.Server().subject == "big" );
    }

    st_case = "forged message 2s, then the real one";
    {
        // Someone who sees message 1 answers it first, with a key and a
        // certificate of their own (here: the client's, which is a real
        // certificate of the wrong kind for the wrong key). Each is dropped
        // and the real server's still gets through; only so many are looked at.
        ClientSession client( ClientSetup( h ) );
        ServerSession server( ServerSetup( h ) );
        Bytes out;
        CHECK( client.Start() );
        Bytes const d1 = *client.Pending();
        int dropped = 0;
        for ( int i = 0; i < ClientSession::MaxSuspectOffers - 1; ++i )
        {
            ServerSession::Setup forged = ServerSetup( h );
            forged.key = Key( h["initiator"]["static_private"] );
            forged.cert = ClientSetup( h ).cert;
            ServerSession impostor( forged );
            Bytes fake;
            if ( impostor.Receive( Ptr( d1 ), d1.size(), fake ) == ServerSession::Event_Offer &&
                 client.Receive( Ptr( fake ), fake.size(), now, out ) == ClientSession::Event_None )
                ++dropped;
        }
        CHECK( dropped == ClientSession::MaxSuspectOffers - 1 );
        CHECK( client.GetState() == ClientSession::State_Hello && client.ServerFault() == Doc_WrongKind );
        CHECK( client.Pending() && *client.Pending() == d1 );
        CHECK( server.Receive( Ptr( d1 ), d1.size(), out ) == ServerSession::Event_Offer );
        Bytes const d2 = out;
        CHECK( client.Receive( Ptr( d2 ), d2.size(), now, out ) == ClientSession::Event_Server );
        CHECK( client.GetState() == ClientSession::State_Proof && client.Server().kind == Cert_Server );

        // Past the limit nothing more is worked on until message 1 has gone
        // out again; then the count starts afresh (C2a): eight forgeries that
        // win the race once do not end the attempt.
        ClientSession flooded( ClientSetup( h ) );
        ServerSession server2( ServerSetup( h ) );
        CHECK( flooded.Start() );
        Bytes const e1 = *flooded.Pending();
        flooded.Transmitted();
        for ( int round = 0; round < 3; ++round )
        {
            for ( int i = 0; i < ClientSession::MaxSuspectOffers + 2; ++i )
            {
                ServerSession::Setup forged = ServerSetup( h );
                forged.key = Key( h["initiator"]["static_private"] );
                forged.cert = ClientSetup( h ).cert;
                ServerSession impostor( forged );
                Bytes fake;
                impostor.Receive( Ptr( e1 ), e1.size(), fake );
                flooded.Receive( Ptr( fake ), fake.size(), now, out );
            }
            CHECK( flooded.SuspectOffers() == ( round + 1 ) * ClientSession::MaxSuspectOffers );
            if ( round < 2 )
                flooded.Transmitted();
        }
        CHECK( server2.Receive( Ptr( e1 ), e1.size(), out ) == ServerSession::Event_Offer );
        Bytes const e2 = out;
        // the real answer, while the count is used up: not looked at
        CHECK( flooded.Receive( Ptr( e2 ), e2.size(), now, out ) == ClientSession::Event_None );
        CHECK( flooded.GetState() == ClientSession::State_Hello && flooded.Pending() && *flooded.Pending() == e1 );
        // message 1 goes out again, the server answers again: now it counts
        flooded.Transmitted();
        CHECK( flooded.Receive( Ptr( e2 ), e2.size(), now, out ) == ClientSession::Event_Server );
        CHECK( flooded.GetState() == ClientSession::State_Proof );

        // and with nothing real ever arriving, time is what ends it
        ClientSession lost( ClientSetup( h ) );
        CHECK( lost.Start() );
        Bytes const f1 = *lost.Pending();
        ServerSession::Setup forged = ServerSetup( h );
        forged.key = Key( h["initiator"]["static_private"] );
        forged.cert = ClientSetup( h ).cert;
        ServerSession impostor( forged );
        Bytes fake;
        impostor.Receive( Ptr( f1 ), f1.size(), fake );
        CHECK( lost.Receive( Ptr( fake ), fake.size(), now, out ) == ClientSession::Event_None );
        lost.TimedOut();
        CHECK( lost.GetState() == ClientSession::State_Unverified && lost.SuspectOffers() == 1 );
    }

    st_case = "garbage";
    {
        // nothing random may get anywhere, at any stage, or crash anything
        Pair pair( v );
        ClientSession waiting( ClientSetup( h ) );
        ServerSession fresh( ServerSetup( h ) );
        waiting.Start();
        bool nothing = true;
        for ( int i = 0; i < 60000 && nothing; ++i )
        {
            Bytes junk( Rand() % 700 );
            for ( size_t b = 0; b < junk.size(); ++b )
                junk[b] = static_cast< unsigned char >( Rand() >> 7 );
            if ( junk.size() >= 5 && i % 2 )
            {
                // most of it dressed as an RCLVA datagram of some type
                memcpy( &junk[0], Magic, 4 );
                junk[4] = static_cast< unsigned char >( Rand() % 9 );
            }
            if ( junk.size() >= 5 && junk[4] == Kind_Refusal && memcmp( &junk[0], Magic, 4 ) == 0 )
                continue;   // a plain refusal is the one thing anyone can make
            Bytes out;
            nothing = pair.client->Receive( Ptr( junk ), junk.size(), now, out ) == ClientSession::Event_None &&
                      pair.server->Receive( Ptr( junk ), junk.size(), out ) == ServerSession::Event_None &&
                      waiting.Receive( Ptr( junk ), junk.size(), now, out ) == ClientSession::Event_None &&
                      fresh.Receive( Ptr( junk ), junk.size(), out ) == ServerSession::Event_None && out.empty();
        }
        CHECK( nothing );
        CHECK( pair.client->Established() && pair.server->Established() );
        CHECK( waiting.GetState() == ClientSession::State_Hello );
        // and the sessions still work afterwards
        Bytes game( 30, 9 ), sealed, out;
        CHECK( pair.client->Seal( Ptr( game ), game.size(), sealed ) );
        CHECK( pair.server->Receive( Ptr( sealed ), sealed.size(), out ) == ServerSession::Event_Data && out == game );
    }

    st_case = "no plaintext on the wire";
    {
        Pair pair( v );
        std::string const secret = "this chat line must not be readable on the wire 0123456789";
        Bytes sealed;
        CHECK( pair.client->Seal( reinterpret_cast< const unsigned char * >( secret.data() ), secret.size(), sealed ) );
        std::string const wire( sealed.begin(), sealed.end() );
        CHECK( wire.find( secret.substr( 0, 8 ) ) == std::string::npos );
        Bytes again;
        CHECK( pair.client->Seal( reinterpret_cast< const unsigned char * >( secret.data() ), secret.size(), again ) );
        // the same plaintext twice is two unrelated datagrams
        CHECK( memcmp( &sealed[HeaderLen + CounterLen], &again[HeaderLen + CounterLen], secret.size() ) != 0 );
    }
}

// ---------------------------------------------------------------------------

int main( int argc, char ** argv )
{
    char const * const path = argc > 1 ? argv[1] : "tools/rclva/vectors.json";
    std::ifstream file( path, std::ios::binary );
    if ( !file )
    {
        printf( "cannot read %s\n", path );
        return 2;
    }
    std::ostringstream all;
    all << file.rdbuf();
    tJson v;
    if ( !tJson::Parse( all.str(), v ) )
    {
        printf( "%s is not JSON\n", path );
        return 2;
    }
    printf( "RCLVA self-test, vectors layout %d (%s)\n", v["layout"].Int(), path );
    if ( v["layout"].Int() != 4 )
    {
        printf( "this self-test reads layout 4\n" );
        return 2;
    }

    TestEncodings( v );
    TestFingerprints( v );
    TestTrustLists( v );
    TestCertificates( v );
    TestPolicies( v );
    TestGroupRules( v );
    TestHkdf();
    TestHandshakes( v );
    TestHandshakesInvalid( v );
    TestAdmission( v );
    TestTransport( v );
    TestReplay( v );
    TestKeyFiles();
    TestSessions( v );
    Section( NULL );

    printf( "not covered here (authority side, not in the game's core): enrol_codes, enrol_code_input, log\n" );
    printf( "%d checks, %d failed\n", st_checks, st_failures );
    return st_failures ? 1 : 0;
}
