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

// RCLVA core. See nRclvaCore.h for what this is and the rules it keeps.
// No engine header is included here, and none may be.

#include "nRclvaCore.h"

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/params.h>
#include <openssl/core_names.h>
#include <openssl/rand.h>

#include <stdio.h>
#include <string.h>
#include <algorithm>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincrypt.h>
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

namespace rclva
{

const unsigned char Prologue[7] = { 'R', 'C', 'L', 'V', 'A', '/', '1' };
const unsigned char Magic[4] = { 0xFF, 0x52, 0x56, 0x41 };

// the Noise protocol name; exactly HashLen bytes, so it is the first h as it stands
static const char sn_protocolName[] = "Noise_XX_25519_ChaChaPoly_SHA256";

// ---------------------------------------------------------------------------
// memory
// ---------------------------------------------------------------------------

void Wipe( void * data, size_t len )
{
    if ( data && len )
        OPENSSL_cleanse( data, len );
}

void Wipe( Bytes & data )
{
    if ( !data.empty() )
        OPENSSL_cleanse( &data[0], data.size() );
}

void Wipe( std::string & data )
{
    if ( !data.empty() )
        OPENSSL_cleanse( &data[0], data.size() );
}

bool Same( const unsigned char * a, const unsigned char * b, size_t len )
{
    return CRYPTO_memcmp( a, b, len ) == 0;
}

bool Random( unsigned char * out, size_t len )
{
    if ( len > 0x7fffffff )
        return false;
    return RAND_bytes( out, static_cast< int >( len ) ) == 1;
}

// ---------------------------------------------------------------------------
// encodings
// ---------------------------------------------------------------------------

namespace
{
// Comparisons of two values in 0..255 that give 0xFF for true and 0 for
// false without a branch (the way libsodium's codecs do it).
inline unsigned Eq( unsigned x, unsigned y ) { return ( ( ( 0U - ( x ^ y ) ) >> 8 ) & 0xFF ) ^ 0xFF; }
inline unsigned Gt( unsigned x, unsigned y ) { return ( ( y - x ) >> 8 ) & 0xFF; }
inline unsigned Ge( unsigned x, unsigned y ) { return Gt( y, x ) ^ 0xFF; }
inline unsigned Lt( unsigned x, unsigned y ) { return Gt( y, x ); }
inline unsigned Le( unsigned x, unsigned y ) { return Ge( y, x ); }

// six bits to a base64 character
inline char B64Char( unsigned x, bool url )
{
    unsigned const c62 = url ? '-' : '+';
    unsigned const c63 = url ? '_' : '/';
    return static_cast< char >(
        ( Lt( x, 26 ) & ( x + 'A' ) ) |
        ( Ge( x, 26 ) & Lt( x, 52 ) & ( x + ( 'a' - 26 ) ) ) |
        ( Ge( x, 52 ) & Lt( x, 62 ) & ( x + ( '0' - 52 ) ) ) |
        ( Eq( x, 62 ) & c62 ) |
        ( Eq( x, 63 ) & c63 ) );
}

// a base64 character to six bits, or 0xFF for anything else
inline unsigned B64Value( unsigned c )
{
    unsigned const x =
        ( Ge( c, 'A' ) & Le( c, 'Z' ) & ( c - 'A' ) ) |
        ( Ge( c, 'a' ) & Le( c, 'z' ) & ( c - ( 'a' - 26 ) ) ) |
        ( Ge( c, '0' ) & Le( c, '9' ) & ( c - ( '0' - 52 ) ) ) |
        ( Eq( c, '+' ) & 62 ) |
        ( Eq( c, '/' ) & 63 );
    return x | ( Eq( x, 0 ) & ( Eq( c, 'A' ) ^ 0xFF ) );
}

std::string B64Encode( const unsigned char * data, size_t len, bool url )
{
    std::string out;
    out.reserve( ( len + 2 ) / 3 * 4 );
    size_t i = 0;
    for ( ; i + 3 <= len; i += 3 )
    {
        unsigned const v = ( static_cast< unsigned >( data[i] ) << 16 ) |
                           ( static_cast< unsigned >( data[i + 1] ) << 8 ) | data[i + 2];
        out += B64Char( ( v >> 18 ) & 63, url );
        out += B64Char( ( v >> 12 ) & 63, url );
        out += B64Char( ( v >> 6 ) & 63, url );
        out += B64Char( v & 63, url );
    }
    if ( len - i == 1 )
    {
        unsigned const v = static_cast< unsigned >( data[i] ) << 16;
        out += B64Char( ( v >> 18 ) & 63, url );
        out += B64Char( ( v >> 12 ) & 63, url );
        if ( !url )
            out += "==";
    }
    else if ( len - i == 2 )
    {
        unsigned const v = ( static_cast< unsigned >( data[i] ) << 16 ) |
                           ( static_cast< unsigned >( data[i + 1] ) << 8 );
        out += B64Char( ( v >> 18 ) & 63, url );
        out += B64Char( ( v >> 12 ) & 63, url );
        out += B64Char( ( v >> 6 ) & 63, url );
        if ( !url )
            out += '=';
    }
    return out;
}
} // namespace

std::string Base64Encode( const unsigned char * data, size_t len )
{
    return B64Encode( data, len, false );
}

std::string Base64Encode( Bytes const & data )
{
    return B64Encode( data.empty() ? NULL : &data[0], data.size(), false );
}

std::string Base64UrlEncode( const unsigned char * data, size_t len )
{
    return B64Encode( data, len, true );
}

bool Base64Decode( std::string const & text, Bytes & out )
{
    Wipe( out );
    out.clear();

    size_t const n = text.size();
    if ( n % 4 != 0 )
        return false;
    if ( n == 0 )
        return true;

    // padding is at the very end only, and is not secret
    size_t pad = 0;
    if ( text[n - 1] == '=' )
    {
        pad = 1;
        if ( text[n - 2] == '=' )
            pad = 2;
    }

    size_t const groups = n / 4;
    out.resize( groups * 3 - pad );
    unsigned bad = 0;
    size_t o = 0;
    for ( size_t g = 0; g < groups; ++g )
    {
        bool const last = ( g + 1 == groups );
        unsigned v[4];
        for ( size_t i = 0; i < 4; ++i )
        {
            if ( last && i >= 4 - pad )
                v[i] = 0;
            else
            {
                v[i] = B64Value( static_cast< unsigned char >( text[g * 4 + i] ) );
                bad |= v[i];
            }
        }
        unsigned const triple = ( ( v[0] & 63 ) << 18 ) | ( ( v[1] & 63 ) << 12 ) |
                                ( ( v[2] & 63 ) << 6 ) | ( v[3] & 63 );
        if ( !last || pad == 0 )
        {
            out[o++] = static_cast< unsigned char >( triple >> 16 );
            out[o++] = static_cast< unsigned char >( triple >> 8 );
            out[o++] = static_cast< unsigned char >( triple );
        }
        else if ( pad == 1 )
        {
            out[o++] = static_cast< unsigned char >( triple >> 16 );
            out[o++] = static_cast< unsigned char >( triple >> 8 );
            // the bits that fall off the end have to be zero
            bad |= ( ( v[2] & 3u ) + 0x7Fu ) & 0x80u;
        }
        else
        {
            out[o++] = static_cast< unsigned char >( triple >> 16 );
            bad |= ( ( v[1] & 15u ) + 0x7Fu ) & 0x80u;
        }
    }

    // a value of 0xFF (not in the alphabet) or a flagged tail sets bit 7
    if ( bad & 0x80u )
    {
        Wipe( out );
        out.clear();
        return false;
    }
    return true;
}

std::string Base32Encode( const unsigned char * data, size_t len )
{
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
    std::string out;
    out.reserve( ( len * 8 + 4 ) / 5 );
    unsigned buffer = 0;
    int bits = 0;
    for ( size_t i = 0; i < len; ++i )
    {
        buffer = ( buffer << 8 ) | data[i];
        bits += 8;
        while ( bits >= 5 )
        {
            out += alphabet[ ( buffer >> ( bits - 5 ) ) & 31 ];
            bits -= 5;
        }
        buffer &= ( 1u << bits ) - 1;
    }
    if ( bits > 0 )
        out += alphabet[ ( buffer << ( 5 - bits ) ) & 31 ];
    return out;
}

std::string HexEncode( const unsigned char * data, size_t len )
{
    static const char digits[] = "0123456789abcdef";
    std::string out;
    out.reserve( len * 2 );
    for ( size_t i = 0; i < len; ++i )
    {
        out += digits[ data[i] >> 4 ];
        out += digits[ data[i] & 15 ];
    }
    return out;
}

namespace
{
inline int HexValue( char c )
{
    if ( c >= '0' && c <= '9' )
        return c - '0';
    if ( c >= 'a' && c <= 'f' )
        return c - 'a' + 10;
    return -1;
}
} // namespace

bool HexDecode( std::string const & text, Bytes & out )
{
    out.clear();
    if ( text.size() % 2 != 0 )
        return false;
    out.reserve( text.size() / 2 );
    for ( size_t i = 0; i < text.size(); i += 2 )
    {
        int const hi = HexValue( text[i] );
        int const lo = HexValue( text[i + 1] );
        if ( hi < 0 || lo < 0 )
        {
            out.clear();
            return false;
        }
        out.push_back( static_cast< unsigned char >( ( hi << 4 ) | lo ) );
    }
    return true;
}

std::string Printable( std::string const & text, size_t most )
{
    std::string out;
    for ( size_t i = 0; i < text.size() && out.size() < most; ++i )
    {
        unsigned char const c = static_cast< unsigned char >( text[i] );
        out += ( c < 0x20 || c > 0x7E ) ? '?' : static_cast< char >( c );
    }
    return out;
}

// ---------------------------------------------------------------------------
// files. Paths are UTF-8 everywhere. On Windows they are turned into wide
// strings and only wide calls are used, so a profile under a folder with
// letters outside the system's code page still opens.
// ---------------------------------------------------------------------------

namespace
{
#ifdef _WIN32
std::wstring Wide( std::string const & utf8 )
{
    if ( utf8.empty() )
        return std::wstring();
    int const n = MultiByteToWideChar( CP_UTF8, MB_ERR_INVALID_CHARS, utf8.c_str(),
                                       static_cast< int >( utf8.size() ), NULL, 0 );
    if ( n <= 0 )
        return std::wstring();
    std::wstring wide( static_cast< size_t >( n ), L'\0' );
    MultiByteToWideChar( CP_UTF8, MB_ERR_INVALID_CHARS, utf8.c_str(), static_cast< int >( utf8.size() ),
                         &wide[0], n );
    return wide;
}
#endif

FILE * OpenForReading( std::string const & path )
{
#ifdef _WIN32
    std::wstring const wide = Wide( path );
    return wide.empty() ? NULL : _wfopen( wide.c_str(), L"rb" );
#else
    return fopen( path.c_str(), "rb" );
#endif
}
} // namespace

// ---------------------------------------------------------------------------
// primitives, each one OpenSSL's
// ---------------------------------------------------------------------------

bool Sha256( const unsigned char * data, size_t len, unsigned char out[HashLen] )
{
    unsigned int n = 0;
    static const unsigned char nothing = 0;
    return EVP_Digest( data ? data : &nothing, len, out, &n, EVP_sha256(), NULL ) == 1 &&
           n == HashLen;
}

namespace
{
// SHA-256 of a || b
bool Sha256Two( const unsigned char * a, size_t alen, const unsigned char * b, size_t blen,
                unsigned char out[HashLen] )
{
    EVP_MD_CTX * const ctx = EVP_MD_CTX_new();
    if ( !ctx )
        return false;
    unsigned int n = 0;
    bool const ok = EVP_DigestInit_ex( ctx, EVP_sha256(), NULL ) == 1 &&
                    ( alen == 0 || EVP_DigestUpdate( ctx, a, alen ) == 1 ) &&
                    ( blen == 0 || EVP_DigestUpdate( ctx, b, blen ) == 1 ) &&
                    EVP_DigestFinal_ex( ctx, out, &n ) == 1 && n == HashLen;
    EVP_MD_CTX_free( ctx );
    return ok;
}

// HMAC-SHA256 of a || b under key
bool Hmac( const unsigned char key[HashLen], const unsigned char * a, size_t alen,
           const unsigned char * b, size_t blen, unsigned char out[HashLen] )
{
    EVP_MAC * const mac = EVP_MAC_fetch( NULL, "HMAC", NULL );
    if ( !mac )
        return false;
    EVP_MAC_CTX * const ctx = EVP_MAC_CTX_new( mac );
    bool ok = false;
    if ( ctx )
    {
        char digest[] = "SHA256";
        OSSL_PARAM params[2];
        params[0] = OSSL_PARAM_construct_utf8_string( OSSL_MAC_PARAM_DIGEST, digest, 0 );
        params[1] = OSSL_PARAM_construct_end();
        size_t n = 0;
        ok = EVP_MAC_init( ctx, key, HashLen, params ) == 1 &&
             ( alen == 0 || EVP_MAC_update( ctx, a, alen ) == 1 ) &&
             ( blen == 0 || EVP_MAC_update( ctx, b, blen ) == 1 ) &&
             EVP_MAC_final( ctx, out, &n, HashLen ) == 1 && n == HashLen;
        EVP_MAC_CTX_free( ctx );
    }
    EVP_MAC_free( mac );
    return ok;
}

// Noise's HKDF with two outputs: temp = HMAC(ck, ikm); out1 = HMAC(temp, 0x01);
// out2 = HMAC(temp, out1 || 0x02). (This is RFC 5869 HKDF with salt ck, no
// info and 64 bytes of output; the self-test checks it against OpenSSL's.)
bool Hkdf2( const unsigned char ck[HashLen], const unsigned char * ikm, size_t ikmLen,
            unsigned char out1[HashLen], unsigned char out2[HashLen] )
{
    unsigned char temp[HashLen];
    static const unsigned char one = 1, two = 2;
    bool const ok = Hmac( ck, ikm, ikmLen, NULL, 0, temp ) &&
                    Hmac( temp, &one, 1, NULL, 0, out1 ) &&
                    Hmac( temp, out1, HashLen, &two, 1, out2 );
    Wipe( temp, sizeof( temp ) );
    return ok;
}

// X25519. False for a failure and for a peer key that gives the all-zero
// secret (a low-order point), which Noise lets an implementation refuse.
bool Dh( const unsigned char priv[KeyLen], const unsigned char pub[KeyLen],
         unsigned char out[KeyLen] )
{
    bool ok = false;
    EVP_PKEY * const mine = EVP_PKEY_new_raw_private_key( EVP_PKEY_X25519, NULL, priv, KeyLen );
    EVP_PKEY * const theirs = EVP_PKEY_new_raw_public_key( EVP_PKEY_X25519, NULL, pub, KeyLen );
    EVP_PKEY_CTX * const ctx = mine ? EVP_PKEY_CTX_new( mine, NULL ) : NULL;
    if ( mine && theirs && ctx )
    {
        size_t n = KeyLen;
        ok = EVP_PKEY_derive_init( ctx ) == 1 &&
             EVP_PKEY_derive_set_peer( ctx, theirs ) == 1 &&
             EVP_PKEY_derive( ctx, out, &n ) == 1 && n == KeyLen;
    }
    EVP_PKEY_CTX_free( ctx );
    EVP_PKEY_free( theirs );
    EVP_PKEY_free( mine );

    if ( ok )
    {
        static const unsigned char zero[KeyLen] = { 0 };
        if ( Same( out, zero, KeyLen ) )
            ok = false;
    }
    if ( !ok )
        Wipe( out, KeyLen );
    return ok;
}

// the 96-bit nonce of a counter: four zero bytes, then the counter little-endian
void Nonce( uint64_t counter, unsigned char out[12] )
{
    out[0] = out[1] = out[2] = out[3] = 0;
    for ( int i = 0; i < 8; ++i )
        out[4 + i] = static_cast< unsigned char >( counter >> ( 8 * i ) );
}

// a ChaCha20-Poly1305 context with its key set; each use gives it a nonce
EVP_CIPHER_CTX * NewAead( const unsigned char key[KeyLen], bool encrypt )
{
    EVP_CIPHER_CTX * ctx = EVP_CIPHER_CTX_new();
    if ( !ctx )
        return NULL;
    if ( EVP_CipherInit_ex( ctx, EVP_chacha20_poly1305(), NULL, NULL, NULL, encrypt ? 1 : 0 ) != 1 ||
         EVP_CIPHER_CTX_ctrl( ctx, EVP_CTRL_AEAD_SET_IVLEN, 12, NULL ) != 1 ||
         EVP_CipherInit_ex( ctx, NULL, NULL, key, NULL, encrypt ? 1 : 0 ) != 1 )
    {
        EVP_CIPHER_CTX_free( ctx );
        return NULL;
    }
    return ctx;
}

// plain to cipher || tag; out has room for len + TagLen
bool AeadSeal( EVP_CIPHER_CTX * ctx, uint64_t counter, const unsigned char * ad, size_t adLen,
               const unsigned char * plain, size_t len, unsigned char * out )
{
    if ( len > 0x7fffff00 || adLen > 0x7fffff00 )
        return false;
    unsigned char nonce[12];
    Nonce( counter, nonce );
    int n = 0;
    if ( EVP_EncryptInit_ex( ctx, NULL, NULL, NULL, nonce ) != 1 )
        return false;
    if ( adLen && EVP_EncryptUpdate( ctx, NULL, &n, ad, static_cast< int >( adLen ) ) != 1 )
        return false;
    int written = 0;
    if ( len )
    {
        if ( EVP_EncryptUpdate( ctx, out, &n, plain, static_cast< int >( len ) ) != 1 )
            return false;
        written = n;
    }
    if ( EVP_EncryptFinal_ex( ctx, out + written, &n ) != 1 )
        return false;
    written += n;
    if ( static_cast< size_t >( written ) != len )
        return false;
    return EVP_CIPHER_CTX_ctrl( ctx, EVP_CTRL_AEAD_GET_TAG, TagLen, out + len ) == 1;
}

// cipher || tag (len bytes in all) to plain; out has room for len - TagLen.
// The tag is checked by OpenSSL (in constant time); on failure out is wiped.
bool AeadOpen( EVP_CIPHER_CTX * ctx, uint64_t counter, const unsigned char * ad, size_t adLen,
               const unsigned char * cipher, size_t len, unsigned char * out )
{
    if ( len < TagLen || len > 0x7fffff00 || adLen > 0x7fffff00 )
        return false;
    size_t const plainLen = len - TagLen;
    unsigned char nonce[12];
    Nonce( counter, nonce );
    unsigned char tag[TagLen];
    memcpy( tag, cipher + plainLen, TagLen );

    int n = 0;
    bool ok = EVP_DecryptInit_ex( ctx, NULL, NULL, NULL, nonce ) == 1 &&
              EVP_CIPHER_CTX_ctrl( ctx, EVP_CTRL_AEAD_SET_TAG, TagLen, tag ) == 1;
    if ( ok && adLen )
        ok = EVP_DecryptUpdate( ctx, NULL, &n, ad, static_cast< int >( adLen ) ) == 1;
    int written = 0;
    if ( ok && plainLen )
    {
        ok = EVP_DecryptUpdate( ctx, out, &n, cipher, static_cast< int >( plainLen ) ) == 1;
        written = n;
    }
    unsigned char dummy[TagLen];
    if ( ok )
        ok = EVP_DecryptFinal_ex( ctx, plainLen ? out + written : dummy, &n ) == 1;
    if ( ok )
        ok = static_cast< size_t >( written + n ) == plainLen;
    if ( !ok && plainLen )
        Wipe( out, plainLen );
    return ok;
}

// Ed25519: is sig the signature of data under key?
bool Ed25519Verify( const unsigned char key[KeyLen], const unsigned char * data, size_t len,
                    const unsigned char sig[SigLen] )
{
    EVP_PKEY * const pkey = EVP_PKEY_new_raw_public_key( EVP_PKEY_ED25519, NULL, key, KeyLen );
    if ( !pkey )
        return false;
    EVP_MD_CTX * const ctx = EVP_MD_CTX_new();
    static const unsigned char nothing = 0;
    bool const ok = ctx &&
                    EVP_DigestVerifyInit( ctx, NULL, NULL, NULL, pkey ) == 1 &&
                    EVP_DigestVerify( ctx, sig, SigLen, data ? data : &nothing, len ) == 1;
    EVP_MD_CTX_free( ctx );
    EVP_PKEY_free( pkey );
    return ok;
}
} // namespace

// ---------------------------------------------------------------------------
// fingerprints
// ---------------------------------------------------------------------------

std::string DeviceFingerprint( const unsigned char publicKey[KeyLen] )
{
    unsigned char hash[HashLen];
    if ( !Sha256( publicKey, KeyLen, hash ) )
        return std::string();
    std::string const all = Base32Encode( hash, HashLen );
    std::string out;
    for ( size_t i = 0; i < 20; ++i )
    {
        if ( i && i % 5 == 0 )
            out += '-';
        out += all[i];
    }
    return out;
}

namespace
{
bool HashStream( FILE * file, unsigned char out[HashLen] )
{
    EVP_MD_CTX * const ctx = EVP_MD_CTX_new();
    if ( !ctx )
        return false;
    bool ok = EVP_DigestInit_ex( ctx, EVP_sha256(), NULL ) == 1;
    std::vector< unsigned char > chunk( 1 << 16 );
    while ( ok )
    {
        size_t const got = fread( &chunk[0], 1, chunk.size(), file );
        if ( got > 0 )
            ok = EVP_DigestUpdate( ctx, &chunk[0], got ) == 1;
        if ( got < chunk.size() )
        {
            if ( ferror( file ) )
                ok = false;
            break;
        }
    }
    unsigned int n = 0;
    ok = ok && EVP_DigestFinal_ex( ctx, out, &n ) == 1 && n == HashLen;
    EVP_MD_CTX_free( ctx );
    return ok;
}
} // namespace

bool HashFile( std::string const & path, unsigned char out[HashLen] )
{
    FILE * const file = OpenForReading( path );
    if ( !file )
        return false;
    bool const ok = HashStream( file, out );
    fclose( file );
    return ok;
}

bool BuildFingerprint( unsigned char out[HashLen] )
{
#ifdef _WIN32
    std::vector< wchar_t > path( 32768 );
    DWORD const n = GetModuleFileNameW( NULL, &path[0], static_cast< DWORD >( path.size() ) );
    if ( n == 0 || n >= path.size() )
        return false;
    FILE * const file = _wfopen( &path[0], L"rb" );
#elif defined( __APPLE__ )
    std::vector< char > path( 4096 );
    uint32_t size = static_cast< uint32_t >( path.size() );
    if ( _NSGetExecutablePath( &path[0], &size ) != 0 )
    {
        path.resize( size + 1 );
        if ( _NSGetExecutablePath( &path[0], &size ) != 0 )
            return false;
    }
    FILE * const file = fopen( &path[0], "rb" );
#else
    FILE * const file = fopen( "/proc/self/exe", "rb" );
#endif
    if ( !file )
        return false;
    bool const ok = HashStream( file, out );
    fclose( file );
    return ok;
}

std::string PlatformString()
{
#if defined( _WIN32 )
    std::string out( "windows-" );
#elif defined( __APPLE__ )
    std::string out( "macos-" );
#elif defined( __linux__ )
    std::string out( "linux-" );
#else
    std::string out( "other-" );
#endif
#if defined( __x86_64__ ) || defined( _M_X64 )
    out += "x86_64";
#elif defined( __aarch64__ ) || defined( _M_ARM64 )
    out += "arm64";
#elif defined( __i386__ ) || defined( _M_IX86 )
    out += "x86";
#else
    out += "other";
#endif
    return out;
}

// ---------------------------------------------------------------------------
// keys
// ---------------------------------------------------------------------------

KeyPair::KeyPair()
{
    memset( priv, 0, sizeof( priv ) );
    memset( pub, 0, sizeof( pub ) );
}

KeyPair::~KeyPair()
{
    Clear();
}

KeyPair::KeyPair( KeyPair const & other )
{
    memcpy( priv, other.priv, sizeof( priv ) );
    memcpy( pub, other.pub, sizeof( pub ) );
}

KeyPair & KeyPair::operator=( KeyPair const & other )
{
    if ( this != &other )
    {
        memcpy( priv, other.priv, sizeof( priv ) );
        memcpy( pub, other.pub, sizeof( pub ) );
    }
    return *this;
}

void KeyPair::Clear()
{
    Wipe( priv, sizeof( priv ) );
    memset( pub, 0, sizeof( pub ) );
}

bool GenerateKeyPair( KeyPair & out )
{
    out.Clear();
    EVP_PKEY * const pkey = EVP_PKEY_Q_keygen( NULL, NULL, "X25519" );
    if ( !pkey )
        return false;
    size_t privLen = KeyLen, pubLen = KeyLen;
    bool const ok = EVP_PKEY_get_raw_private_key( pkey, out.priv, &privLen ) == 1 &&
                    privLen == KeyLen &&
                    EVP_PKEY_get_raw_public_key( pkey, out.pub, &pubLen ) == 1 &&
                    pubLen == KeyLen;
    EVP_PKEY_free( pkey );
    if ( !ok )
        out.Clear();
    return ok;
}

bool DerivePublic( KeyPair & pair )
{
    EVP_PKEY * const pkey = EVP_PKEY_new_raw_private_key( EVP_PKEY_X25519, NULL, pair.priv, KeyLen );
    if ( !pkey )
        return false;
    size_t pubLen = KeyLen;
    bool const ok = EVP_PKEY_get_raw_public_key( pkey, pair.pub, &pubLen ) == 1 && pubLen == KeyLen;
    EVP_PKEY_free( pkey );
    return ok;
}

// ---------------------------------------------------------------------------
// key files
//
//   rclva-key 1
//   protection dpapi            (Windows)   |   protection mode-0600   (elsewhere)
//   data <base64>
//
// With dpapi the data is what CryptProtectData made of the 32 private bytes
// for the current user; nobody else, and no other machine, can open it. With
// mode-0600 the data is the 32 private bytes and the file's mode is the
// protection, so a file that group or others can touch is not taken.
// ---------------------------------------------------------------------------

namespace
{
const char sn_keyMagic[] = "rclva-key 1";
#ifdef _WIN32
const char sn_keyProtection[] = "dpapi";
// says what the blob is for; not a secret
const char sn_keyEntropy[] = "RCLVA/1 key file";
#else
const char sn_keyProtection[] = "mode-0600";
#endif

enum { MaxKeyFile = 8192 };

// the whole of a small file; text is wiped by the caller
KeyFileResult ReadSmallFile( std::string const & path, std::string & text )
{
    text.clear();
#ifdef _WIN32
    std::wstring const wide = Wide( path );
    if ( wide.empty() )
        return KeyFile_Error;
    int const fd = _wopen( wide.c_str(), _O_RDONLY | _O_BINARY );
    if ( fd < 0 )
        return errno == ENOENT ? KeyFile_Missing : KeyFile_Error;
#else
    int const fd = open( path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC );
    if ( fd < 0 )
        return errno == ENOENT ? KeyFile_Missing : KeyFile_Error;

    // the mode is the protection: ours alone, and a plain file
    struct stat info;
    if ( fstat( fd, &info ) != 0 )
    {
        close( fd );
        return KeyFile_Error;
    }
    if ( !S_ISREG( info.st_mode ) || info.st_uid != geteuid() || ( info.st_mode & 077 ) != 0 )
    {
        close( fd );
        return KeyFile_Unreadable;
    }
#endif

    KeyFileResult result = KeyFile_Ok;
    char chunk[1024];
    for ( ;; )
    {
#ifdef _WIN32
        int const got = _read( fd, chunk, sizeof( chunk ) );
#else
        ssize_t const got = read( fd, chunk, sizeof( chunk ) );
#endif
        if ( got < 0 )
        {
            result = KeyFile_Error;
            break;
        }
        if ( got == 0 )
            break;
        if ( text.size() + static_cast< size_t >( got ) > MaxKeyFile )
        {
            result = KeyFile_Unreadable;
            break;
        }
        text.append( chunk, static_cast< size_t >( got ) );
    }
    Wipe( chunk, sizeof( chunk ) );
#ifdef _WIN32
    _close( fd );
#else
    close( fd );
#endif
    if ( result != KeyFile_Ok )
    {
        Wipe( text );
        text.clear();
    }
    return result;
}

// writes a small file through a temporary one beside it; mode 0600 where modes exist
KeyFileResult WriteSmallFile( std::string const & path, std::string const & text, bool secret )
{
    std::string const temp = path + ".tmp";
#ifdef _WIN32
    (void)secret;
    std::wstring const wideTemp = Wide( temp ), widePath = Wide( path );
    if ( widePath.empty() )
        return KeyFile_Error;
    int const fd = _wopen( wideTemp.c_str(), _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY,
                           _S_IREAD | _S_IWRITE );
    if ( fd < 0 )
        return KeyFile_Error;
    bool ok = _write( fd, text.data(), static_cast< unsigned >( text.size() ) ) ==
              static_cast< int >( text.size() );
    ok = _commit( fd ) == 0 && ok;
    ok = _close( fd ) == 0 && ok;
    if ( ok )
        ok = MoveFileExW( wideTemp.c_str(), widePath.c_str(),
                          MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH ) != 0;
    if ( !ok )
        DeleteFileW( wideTemp.c_str() );
    return ok ? KeyFile_Ok : KeyFile_Error;
#else
    unlink( temp.c_str() );
    mode_t const mode = secret ? 0600 : 0644;
    int const fd = open( temp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, mode );
    if ( fd < 0 )
        return KeyFile_Error;
    // whatever the umask said
    bool ok = fchmod( fd, mode ) == 0;
    size_t done = 0;
    while ( ok && done < text.size() )
    {
        ssize_t const put = write( fd, text.data() + done, text.size() - done );
        if ( put < 0 )
        {
            if ( errno == EINTR )
                continue;
            ok = false;
        }
        else
            done += static_cast< size_t >( put );
    }
    ok = fsync( fd ) == 0 && ok;
    ok = close( fd ) == 0 && ok;
    if ( ok )
        ok = rename( temp.c_str(), path.c_str() ) == 0;
    if ( !ok )
        unlink( temp.c_str() );
    return ok ? KeyFile_Ok : KeyFile_Error;
#endif
}

#ifdef _WIN32
// DPAPI, for the current user, never with a prompt
bool Protect( const unsigned char * plain, size_t len, Bytes & out )
{
    DATA_BLOB in, entropy, sealed;
    in.pbData = const_cast< BYTE * >( plain );
    in.cbData = static_cast< DWORD >( len );
    entropy.pbData = reinterpret_cast< BYTE * >( const_cast< char * >( sn_keyEntropy ) );
    entropy.cbData = sizeof( sn_keyEntropy ) - 1;
    sealed.pbData = NULL;
    sealed.cbData = 0;
    if ( !CryptProtectData( &in, L"RCLVA key", &entropy, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN,
                            &sealed ) )
        return false;
    out.assign( sealed.pbData, sealed.pbData + sealed.cbData );
    LocalFree( sealed.pbData );
    return true;
}

bool Unprotect( Bytes const & sealed, Bytes & out )
{
    Wipe( out );
    out.clear();
    if ( sealed.empty() )
        return false;
    DATA_BLOB in, entropy, plain;
    in.pbData = const_cast< BYTE * >( &sealed[0] );
    in.cbData = static_cast< DWORD >( sealed.size() );
    entropy.pbData = reinterpret_cast< BYTE * >( const_cast< char * >( sn_keyEntropy ) );
    entropy.cbData = sizeof( sn_keyEntropy ) - 1;
    plain.pbData = NULL;
    plain.cbData = 0;
    if ( !CryptUnprotectData( &in, NULL, &entropy, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &plain ) )
        return false;
    out.assign( plain.pbData, plain.pbData + plain.cbData );
    SecureZeroMemory( plain.pbData, plain.cbData );
    LocalFree( plain.pbData );
    return true;
}
#endif

// one "key value" line off the front of text; false at the end or for a line without an end
bool TakeLine( std::string const & text, size_t & at, std::string & key, std::string & value )
{
    if ( at >= text.size() )
        return false;
    size_t const end = text.find( '\n', at );
    if ( end == std::string::npos )
        return false;
    size_t const space = text.find( ' ', at );
    if ( space == std::string::npos || space > end )
    {
        key.assign( text, at, end - at );
        value.clear();
    }
    else
    {
        key.assign( text, at, space - at );
        value.assign( text, space + 1, end - space - 1 );
    }
    at = end + 1;
    return true;
}
} // namespace

KeyFileResult LoadKeyFile( std::string const & path, KeyPair & out )
{
    out.Clear();

    std::string text;
    KeyFileResult const read = ReadSmallFile( path, text );
    if ( read != KeyFile_Ok )
        return read;

    // three lines, exactly
    KeyFileResult result = KeyFile_Unreadable;
    std::string key, value, data;
    size_t at = 0;
    bool ok = TakeLine( text, at, key, value ) && key + " " + value == sn_keyMagic;
    ok = ok && TakeLine( text, at, key, value ) && key == "protection" && value == sn_keyProtection;
    ok = ok && TakeLine( text, at, key, data ) && key == "data" && at == text.size();

    Bytes raw;
    if ( ok && Base64Decode( data, raw ) )
    {
#ifdef _WIN32
        Bytes plain;
        if ( Unprotect( raw, plain ) && plain.size() == KeyLen )
        {
            memcpy( out.priv, &plain[0], KeyLen );
            result = KeyFile_Ok;
        }
        Wipe( plain );
#else
        if ( raw.size() == KeyLen )
        {
            memcpy( out.priv, &raw[0], KeyLen );
            result = KeyFile_Ok;
        }
#endif
    }
    Wipe( raw );
    Wipe( data );
    Wipe( value );
    Wipe( text );

    if ( result == KeyFile_Ok && !DerivePublic( out ) )
        result = KeyFile_Unreadable;
    if ( result != KeyFile_Ok )
        out.Clear();
    return result;
}

KeyFileResult SaveKeyFile( std::string const & path, KeyPair const & pair )
{
    std::string data;
#ifdef _WIN32
    Bytes sealed;
    if ( !Protect( pair.priv, KeyLen, sealed ) )
        return KeyFile_Error;
    data = Base64Encode( sealed );
#else
    data = Base64Encode( pair.priv, KeyLen );
#endif
    std::string text( sn_keyMagic );
    text += "\nprotection ";
    text += sn_keyProtection;
    text += "\ndata ";
    text += data;
    text += "\n";
    KeyFileResult const result = WriteSmallFile( path, text, true );
    Wipe( data );
    Wipe( text );
    return result;
}

KeyFileResult LoadOrCreateKeyFile( std::string const & path, std::string const & publicPath,
                                   KeyPair & out, bool & created )
{
    created = false;
    KeyFileResult result = LoadKeyFile( path, out );
    if ( result == KeyFile_Error )
        return result;

    if ( result == KeyFile_Unreadable )
    {
        // not ours to open (another user's, another machine's, or damaged):
        // keep it for whoever wants to look, and start again
        std::string const aside = path + ".unreadable";
#ifdef _WIN32
        if ( !MoveFileExW( Wide( path ).c_str(), Wide( aside ).c_str(), MOVEFILE_REPLACE_EXISTING ) )
            return KeyFile_Error;
#else
        if ( rename( path.c_str(), aside.c_str() ) != 0 )
            return KeyFile_Error;
#endif
        result = KeyFile_Missing;
    }

    if ( result == KeyFile_Missing )
    {
        if ( !GenerateKeyPair( out ) )
            return KeyFile_Error;
        result = SaveKeyFile( path, out );
        if ( result != KeyFile_Ok )
        {
            out.Clear();
            return result;
        }
        created = true;
    }

    if ( !publicPath.empty() )
    {
        std::string const text = Base64Encode( out.pub, KeyLen ) + "\n";
        std::string existing;
        bool same = false;
        FILE * const file = OpenForReading( publicPath );
        if ( file )
        {
            char buffer[128];
            size_t const got = fread( buffer, 1, sizeof( buffer ), file );
            fclose( file );
            same = got == text.size() && memcmp( buffer, text.data(), got ) == 0;
        }
        if ( !same && WriteSmallFile( publicPath, text, false ) != KeyFile_Ok )
            return KeyFile_Error;
    }
    return KeyFile_Ok;
}

bool ReadTextFile( std::string const & path, std::string & text, size_t most )
{
    text.clear();
    FILE * const file = OpenForReading( path );
    if ( !file )
        return false;
    bool ok = true;
    char chunk[4096];
    for ( ;; )
    {
        size_t const got = fread( chunk, 1, sizeof( chunk ), file );
        if ( got > 0 )
        {
            if ( text.size() + got > most )
            {
                ok = false;
                break;
            }
            text.append( chunk, got );
        }
        if ( got < sizeof( chunk ) )
        {
            if ( ferror( file ) )
                ok = false;
            break;
        }
    }
    fclose( file );
    if ( !ok )
        text.clear();
    return ok;
}

bool WriteTextFile( std::string const & path, std::string const & text )
{
    return WriteSmallFile( path, text, false ) == KeyFile_Ok;
}

void RemoveFile( std::string const & path )
{
#ifdef _WIN32
    DeleteFileW( Wide( path ).c_str() );
#else
    unlink( path.c_str() );
#endif
}

// ---------------------------------------------------------------------------
// trusted authorities
// ---------------------------------------------------------------------------

Authority::Authority()
{
    memset( key, 0, sizeof( key ) );
}

// [a-z0-9-]{1,24}
bool IsAuthorityName( std::string const & text )
{
    if ( text.empty() || text.size() > 24 )
        return false;
    for ( size_t i = 0; i < text.size(); ++i )
    {
        char const c = text[i];
        if ( !( ( c >= 'a' && c <= 'z' ) || ( c >= '0' && c <= '9' ) || c == '-' ) )
            return false;
    }
    return true;
}

namespace
{
std::string Trimmed( std::string const & text )
{
    size_t begin = 0, end = text.size();
    while ( begin < end && ( text[begin] == ' ' || text[begin] == '\t' || text[begin] == '\r' || text[begin] == '\n' ) )
        ++begin;
    while ( end > begin && ( text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r' || text[end - 1] == '\n' ) )
        --end;
    return text.substr( begin, end - begin );
}

// the parts of a comma list, each trimmed; an empty text has no parts
std::vector< std::string > CommaParts( std::string const & text )
{
    std::vector< std::string > parts;
    if ( Trimmed( text ).empty() )
        return parts;
    size_t at = 0;
    for ( ;; )
    {
        size_t const comma = text.find( ',', at );
        parts.push_back( Trimmed( text.substr( at, comma == std::string::npos ? std::string::npos : comma - at ) ) );
        if ( comma == std::string::npos )
            break;
        at = comma + 1;
    }
    return parts;
}

// An Ed25519 key of small order would let anyone "sign" for it: with such a
// key the signature (identity point, zero) verifies for one message in eight
// or more. No honest key has that property, so a key under which that
// signature verifies for any of these messages is refused as a trust anchor.
// (OpenSSL does the arithmetic; this only asks it the question.)
bool UsableAuthorityKey( const unsigned char key[KeyLen] )
{
    unsigned char sig[SigLen];
    memset( sig, 0, sizeof( sig ) );
    sig[0] = 1; // the identity point; the scalar half stays zero
    for ( unsigned char i = 0; i < 128; ++i )
    {
        unsigned char message[2] = { 'p', i };
        if ( Ed25519Verify( key, message, sizeof( message ), sig ) )
            return false;
    }
    return true;
}
} // namespace

bool ParseTrustList( std::string const & text, TrustList & out )
{
    out.clear();
    TrustList list;
    std::vector< std::string > const parts = CommaParts( text );
    if ( parts.size() > MaxAuthorities )
        return false;
    for ( size_t i = 0; i < parts.size(); ++i )
    {
        size_t const equals = parts[i].find( '=' );
        if ( equals == std::string::npos )
            return false;
        Authority entry;
        entry.name = parts[i].substr( 0, equals );
        Bytes key;
        if ( !IsAuthorityName( entry.name ) || !Base64Decode( parts[i].substr( equals + 1 ), key ) ||
             key.size() != KeyLen )
            return false;
        memcpy( entry.key, &key[0], KeyLen );
        if ( !UsableAuthorityKey( entry.key ) )
            return false;
        for ( size_t j = 0; j < list.size(); ++j )
            if ( list[j].name == entry.name || memcmp( list[j].key, entry.key, KeyLen ) == 0 )
                return false;
        list.push_back( entry );
    }
    out.swap( list );
    return true;
}

Authority const * FindAuthority( TrustList const & trust, std::string const & name )
{
    for ( size_t i = 0; i < trust.size(); ++i )
        if ( trust[i].name == name )
            return &trust[i];
    return NULL;
}

// ---------------------------------------------------------------------------
// signed documents
// ---------------------------------------------------------------------------

SignedDoc::SignedDoc()
{
    memset( sig, 0, sizeof( sig ) );
}

bool SignedDocFromText( std::string const & text, SignedDoc & out, size_t maxBody )
{
    out = SignedDoc();

    // line ends and blanks around it are not part of it
    size_t begin = 0, end = text.size();
    while ( begin < end && ( text[begin] == ' ' || text[begin] == '\t' || text[begin] == '\r' || text[begin] == '\n' ) )
        ++begin;
    while ( end > begin && ( text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r' || text[end - 1] == '\n' ) )
        --end;

    size_t const dot = text.find( '.', begin );
    if ( dot == std::string::npos || dot >= end || text.find( '.', dot + 1 ) < end )
        return false;

    // base64 grows by a third; refuse what cannot fit before decoding it
    if ( dot - begin > ( maxBody + 2 ) / 3 * 4 )
        return false;

    Bytes body, sig;
    if ( !Base64Decode( text.substr( begin, dot - begin ), body ) ||
         !Base64Decode( text.substr( dot + 1, end - dot - 1 ), sig ) )
        return false;
    if ( body.empty() || body.size() > maxBody || sig.size() != SigLen )
        return false;

    out.body.assign( reinterpret_cast< const char * >( &body[0] ), body.size() );
    memcpy( out.sig, &sig[0], SigLen );
    return true;
}

std::string SignedDocToText( SignedDoc const & doc )
{
    return Base64Encode( reinterpret_cast< const unsigned char * >( doc.body.data() ), doc.body.size() ) +
           "." + Base64Encode( doc.sig, SigLen );
}

void SignedDocToWire( SignedDoc const & doc, Bytes & out )
{
    size_t const len = doc.body.size() > 0xFFFF ? 0xFFFF : doc.body.size();
    out.push_back( static_cast< unsigned char >( len >> 8 ) );
    out.push_back( static_cast< unsigned char >( len ) );
    out.insert( out.end(), doc.body.begin(), doc.body.begin() + len );
    out.insert( out.end(), doc.sig, doc.sig + SigLen );
}

bool SignedDocFromWire( const unsigned char * & at, const unsigned char * end, SignedDoc & out,
                        size_t maxBody )
{
    out = SignedDoc();
    if ( end < at || end - at < 2 )
        return false;
    size_t const len = ( static_cast< size_t >( at[0] ) << 8 ) | at[1];
    at += 2;
    if ( len > maxBody || static_cast< size_t >( end - at ) < len + SigLen )
        return false;
    out.body.assign( reinterpret_cast< const char * >( at ), len );
    at += len;
    memcpy( out.sig, at, SigLen );
    at += SigLen;
    return true;
}

bool VerifySignedDoc( SignedDoc const & doc, const unsigned char authorityKey[KeyLen] )
{
    if ( doc.body.empty() )
        return false;
    return Ed25519Verify( authorityKey, reinterpret_cast< const unsigned char * >( doc.body.data() ),
                          doc.body.size(), doc.sig );
}

namespace
{
typedef std::vector< std::pair< std::string, std::string > > Lines;

// Well-formed UTF-8 and nothing else: no overlong forms, no surrogates,
// nothing above U+10FFFF, no sequence cut short (Unicode's table 3-7).
bool IsUtf8( std::string const & text )
{
    size_t i = 0;
    size_t const n = text.size();
    while ( i < n )
    {
        unsigned char const c = static_cast< unsigned char >( text[i] );
        size_t more = 0;
        unsigned char low = 0x80, high = 0xBF; // bounds of the second byte
        if ( c <= 0x7F )
            more = 0;
        else if ( c >= 0xC2 && c <= 0xDF )
            more = 1;
        else if ( c == 0xE0 )
        {
            more = 2;
            low = 0xA0;
        }
        else if ( c == 0xED )
        {
            more = 2;
            high = 0x9F;
        }
        else if ( c >= 0xE1 && c <= 0xEF )
            more = 2;
        else if ( c == 0xF0 )
        {
            more = 3;
            low = 0x90;
        }
        else if ( c >= 0xF1 && c <= 0xF3 )
            more = 3;
        else if ( c == 0xF4 )
        {
            more = 3;
            high = 0x8F;
        }
        else
            return false;
        if ( n - i <= more )
            return false;
        for ( size_t j = 1; j <= more; ++j )
        {
            unsigned char const d = static_cast< unsigned char >( text[i + j] );
            if ( j == 1 ? ( d < low || d > high ) : ( d < 0x80 || d > 0xBF ) )
                return false;
        }
        i += more + 1;
    }
    return true;
}

// The line grammar (A1). The body is UTF-8 without control characters other
// than \n and ends with \n; its first line is exactly firstLine; every other
// line is a key of [a-z0-9-]+, one space, and a value that is the rest of the
// line and may be empty. There are no empty lines. Gives the lines after the
// first.
bool BodyLines( std::string const & body, char const * firstLine, Lines & out )
{
    out.clear();
    if ( body.empty() || body[ body.size() - 1 ] != '\n' || !IsUtf8( body ) )
        return false;
    for ( size_t i = 0; i < body.size(); ++i )
    {
        unsigned char const c = static_cast< unsigned char >( body[i] );
        if ( ( c < 0x20 && c != '\n' ) || c == 0x7F )
            return false;
    }

    size_t end = body.find( '\n' );
    if ( body.compare( 0, end, firstLine ) != 0 )
        return false;
    size_t at = end + 1;
    while ( at < body.size() )
    {
        end = body.find( '\n', at ); // there is one: the body ends with it
        size_t const space = body.find( ' ', at );
        if ( space == std::string::npos || space >= end || space == at )
            return false;
        for ( size_t i = at; i < space; ++i )
        {
            char const c = body[i];
            if ( !( ( c >= 'a' && c <= 'z' ) || ( c >= '0' && c <= '9' ) || c == '-' ) )
                return false;
        }
        out.push_back( std::make_pair( body.substr( at, space - at ),
                                       body.substr( space + 1, end - space - 1 ) ) );
        at = end + 1;
    }
    return true;
}

// The authority a body says it is from: its second line, when the body
// starts with firstLine, a line end, "authority ", a name and a line end.
// This is the only look at a body before its signature has held, and what it
// gives is used for one thing: choosing the key to verify the signature with.
bool PeekAuthority( std::string const & body, char const * firstLine, std::string & name )
{
    std::string const start = std::string( firstLine ) + "\nauthority ";
    if ( body.compare( 0, start.size(), start ) != 0 )
        return false;
    size_t const end = body.find( '\n', start.size() );
    if ( end == std::string::npos || end - start.size() > 24 )
        return false;
    name = body.substr( start.size(), end - start.size() );
    return IsAuthorityName( name );
}

// Finds the authority a document names and verifies its signature under that
// authority's key. Doc_Ok means the body is that authority's and may be read.
DocResult Authenticate( SignedDoc const & doc, char const * firstLine, TrustList const & trust,
                        std::string & authority )
{
    // A15: no name where it has to be is malformed; a name nobody here
    // trusts is untrusted; then the signature under that authority's key
    if ( !PeekAuthority( doc.body, firstLine, authority ) )
        return Doc_Malformed;
    Authority const * const who = FindAuthority( trust, authority );
    if ( !who )
        return Doc_UntrustedAuthority;
    return VerifySignedDoc( doc, who->key ) ? Doc_Ok : Doc_BadSignature;
}

// the value of a key that has to be there exactly once
bool One( Lines const & lines, char const * key, std::string & value )
{
    bool found = false;
    for ( size_t i = 0; i < lines.size(); ++i )
    {
        if ( lines[i].first == key )
        {
            if ( found )
                return false;
            found = true;
            value = lines[i].second;
        }
    }
    return found;
}

// A number (A2): decimal digits only, no sign, no leading zero except the
// single digit 0, at most 12 digits; and within least..most.
bool Number( std::string const & text, uint64_t least, uint64_t most, uint64_t & out )
{
    if ( text.empty() || text.size() > 12 )
        return false;
    if ( text.size() > 1 && text[0] == '0' )
        return false;
    uint64_t value = 0;
    for ( size_t i = 0; i < text.size(); ++i )
    {
        if ( text[i] < '0' || text[i] > '9' )
            return false;
        value = value * 10 + static_cast< uint64_t >( text[i] - '0' );
    }
    if ( value < least || value > most )
        return false;
    out = value;
    return true;
}

// unix seconds
bool Time( std::string const & text, int64_t & out )
{
    uint64_t value = 0;
    if ( !Number( text, 0, 999999999999ULL, value ) )
        return false;
    out = static_cast< int64_t >( value );
    return true;
}

bool IsSerial( std::string const & text )
{
    if ( text.size() != 8 )
        return false;
    for ( size_t i = 0; i < 8; ++i )
        if ( HexValue( text[i] ) < 0 )
            return false;
    return true;
}

// [a-z0-9_.-]{1,32}
bool IsSubject( std::string const & text )
{
    if ( text.empty() || text.size() > 32 )
        return false;
    for ( size_t i = 0; i < text.size(); ++i )
    {
        char const c = text[i];
        if ( !( ( c >= 'a' && c <= 'z' ) || ( c >= '0' && c <= '9' ) || c == '_' || c == '.' || c == '-' ) )
            return false;
    }
    return true;
}

// [a-z0-9_-]{1,24}
bool IsGroup( std::string const & text )
{
    if ( text.empty() || text.size() > 24 )
        return false;
    for ( size_t i = 0; i < text.size(); ++i )
    {
        char const c = text[i];
        if ( !( ( c >= 'a' && c <= 'z' ) || ( c >= '0' && c <= '9' ) || c == '_' || c == '-' ) )
            return false;
    }
    return true;
}

// "a,b,c" (or nothing) to its parts, each a group name
bool Groups( std::string const & text, std::vector< std::string > & out )
{
    out.clear();
    if ( text.empty() )
        return true;
    size_t at = 0;
    for ( ;; )
    {
        size_t const comma = text.find( ',', at );
        std::string const part = text.substr( at, comma == std::string::npos ? std::string::npos : comma - at );
        if ( !IsGroup( part ) )
            return false;
        out.push_back( part );
        if ( comma == std::string::npos )
            break;
        at = comma + 1;
    }
    return true;
}
} // namespace

Certificate::Certificate(): kind( Cert_Client ), notBefore( 0 ), notAfter( 0 )
{
    memset( key, 0, sizeof( key ) );
}

bool Certificate::HasGroup( std::string const & group ) const
{
    return std::find( groups.begin(), groups.end(), group ) != groups.end();
}

Policy::Policy(): seq( 0 ), issued( 0 ), expires( 0 )
{
}

bool Policy::IsRevoked( std::string const & serial ) const
{
    return std::binary_search( revoked.begin(), revoked.end(), serial );
}

std::string const * Policy::BuildLabel( const unsigned char hash[HashLen] ) const
{
    for ( size_t i = 0; i < builds.size(); ++i )
        if ( memcmp( builds[i].hash, hash, HashLen ) == 0 )
            return &builds[i].label;
    return NULL;
}

std::string Certificate::Identity() const
{
    return subject + "@" + authority;
}

char const * DocResultName( DocResult result )
{
    switch ( result )
    {
    case Doc_Ok:                 return "ok";
    case Doc_BadSignature:       return "bad-signature";
    case Doc_UntrustedAuthority: return "untrusted-authority";
    case Doc_Malformed:          return "malformed";
    case Doc_WrongKind:          return "wrong-kind";
    case Doc_NotYetValid:        return "not-yet-valid";
    case Doc_Expired:            return "expired";
    case Doc_Revoked:            return "revoked";
    case Doc_KeyMismatch:        return "key-mismatch";
    case Doc_LowerSeq:           return "lower-seq";
    }
    return "unknown";
}

static const char sn_certFirstLine[] = "rclva-cert 1";
static const char sn_policyFirstLine[] = "rclva-policy 1";

DocResult ReadCertificate( SignedDoc const & doc, TrustList const & trust, Certificate & out )
{
    // the signature first; until it holds, the body is not read
    std::string authority;
    DocResult const authentic = Authenticate( doc, sn_certFirstLine, trust, authority );
    if ( authentic != Doc_Ok )
        return authentic;

    Lines lines;
    if ( !BodyLines( doc.body, sn_certFirstLine, lines ) )
        return Doc_Malformed;

    // every one of these has to be there exactly once; other keys are ignored
    Certificate cert;
    std::string kind, key, groups, notBefore, notAfter;
    if ( !One( lines, "authority", cert.authority ) || cert.authority != authority ||
         !One( lines, "serial", cert.serial ) || !IsSerial( cert.serial ) ||
         !One( lines, "kind", kind ) ||
         !One( lines, "subject", cert.subject ) || !IsSubject( cert.subject ) ||
         !One( lines, "key", key ) ||
         !One( lines, "groups", groups ) || !Groups( groups, cert.groups ) ||
         !One( lines, "not-before", notBefore ) || !Time( notBefore, cert.notBefore ) ||
         !One( lines, "not-after", notAfter ) || !Time( notAfter, cert.notAfter ) )
        return Doc_Malformed;

    if ( kind == "client" )
        cert.kind = Cert_Client;
    else if ( kind == "server" )
        cert.kind = Cert_Server;
    else
        return Doc_Malformed;

    Bytes raw;
    if ( !Base64Decode( key, raw ) || raw.size() != KeyLen )
        return Doc_Malformed;
    memcpy( cert.key, &raw[0], KeyLen );

    out = cert;
    return Doc_Ok;
}

DocResult ReadPolicy( SignedDoc const & doc, TrustList const & trust, Policy & out )
{
    std::string authority;
    DocResult const authentic = Authenticate( doc, sn_policyFirstLine, trust, authority );
    if ( authentic != Doc_Ok )
        return authentic;

    Lines lines;
    if ( !BodyLines( doc.body, sn_policyFirstLine, lines ) )
        return Doc_Malformed;

    Policy policy;
    std::string seq, issued, expires;
    uint64_t seqValue = 0;
    if ( !One( lines, "authority", policy.authority ) || policy.authority != authority ||
         !One( lines, "seq", seq ) || !Number( seq, 1, 0xFFFFFFFFULL, seqValue ) ||
         !One( lines, "issued", issued ) || !Time( issued, policy.issued ) ||
         !One( lines, "expires", expires ) || !Time( expires, policy.expires ) )
        return Doc_Malformed;
    policy.seq = static_cast< uint32_t >( seqValue );

    for ( size_t i = 0; i < lines.size(); ++i )
    {
        std::string const & value = lines[i].second;
        if ( lines[i].first == "build" )
        {
            // 64 lower case hex digits, a space, a label of 1 to 64 printable characters
            if ( value.size() < 66 || value.size() > 64 + 1 + 64 || value[64] != ' ' )
                return Doc_Malformed;
            Bytes hash;
            if ( !HexDecode( value.substr( 0, 64 ), hash ) || hash.size() != HashLen )
                return Doc_Malformed;
            TrustedBuild build;
            memcpy( build.hash, &hash[0], HashLen );
            build.label = value.substr( 65 );
            for ( size_t j = 0; j < build.label.size(); ++j )
            {
                unsigned char const c = static_cast< unsigned char >( build.label[j] );
                if ( c < 0x20 || c > 0x7E )
                    return Doc_Malformed;
            }
            policy.builds.push_back( build );
        }
        else if ( lines[i].first == "revoked" )
        {
            if ( !IsSerial( value ) )
                return Doc_Malformed;
            policy.revoked.push_back( value );
        }
    }
    std::sort( policy.revoked.begin(), policy.revoked.end() );

    out = policy;
    return Doc_Ok;
}

DocResult CheckCertificate( Certificate const & cert, CertKind expected, int64_t now,
                            Policy const * policy, const unsigned char * peerKey )
{
    if ( cert.kind != expected )
        return Doc_WrongKind;
    if ( now < cert.notBefore - ClockGrace )
        return Doc_NotYetValid;
    if ( now > cert.notAfter )
        return Doc_Expired;
    // a policy speaks for its own authority's certificates only
    if ( policy && policy->authority == cert.authority && policy->IsRevoked( cert.serial ) )
        return Doc_Revoked;
    if ( peerKey && !Same( cert.key, peerKey, KeyLen ) )
        return Doc_KeyMismatch;
    return Doc_Ok;
}

DocResult CheckPolicy( Policy const & policy, int64_t now, uint32_t minSeq )
{
    if ( policy.seq < minSeq )
        return Doc_LowerSeq;
    if ( now < policy.issued - ClockGrace )
        return Doc_NotYetValid;
    if ( now > policy.expires )
        return Doc_Expired;
    return Doc_Ok;
}

bool ParseGroupRules( std::string const & text, std::vector< GroupRule > & out )
{
    out.clear();
    std::vector< GroupRule > rules;
    std::vector< std::string > const parts = CommaParts( text );
    for ( size_t i = 0; i < parts.size(); ++i )
    {
        GroupRule rule;
        size_t const at = parts[i].find( '@' );
        rule.group = parts[i].substr( 0, at );
        if ( at != std::string::npos )
        {
            rule.authority = parts[i].substr( at + 1 );
            if ( !IsAuthorityName( rule.authority ) )
                return false;
        }
        if ( !IsGroup( rule.group ) )
            return false;
        rules.push_back( rule );
    }
    out.swap( rules );
    return true;
}

bool GroupAllowed( Certificate const & cert, std::vector< GroupRule > const & rules )
{
    if ( rules.empty() )
        return true;
    for ( size_t i = 0; i < rules.size(); ++i )
        if ( ( rules[i].authority.empty() || rules[i].authority == cert.authority ) &&
             cert.HasGroup( rules[i].group ) )
            return true;
    return false;
}

// ---------------------------------------------------------------------------
// handshake payloads
// ---------------------------------------------------------------------------

namespace
{
// printable ASCII: what goes into logs and onto screens has to be
bool IsPlainText( std::string const & text )
{
    for ( size_t i = 0; i < text.size(); ++i )
    {
        unsigned char const c = static_cast< unsigned char >( text[i] );
        if ( c < 0x20 || c > 0x7E )
            return false;
    }
    return true;
}

// u8 length and that many bytes
bool TakeShortString( const unsigned char * & at, const unsigned char * end, std::string & out )
{
    if ( end - at < 1 )
        return false;
    size_t const len = *at++;
    if ( static_cast< size_t >( end - at ) < len )
        return false;
    out.assign( reinterpret_cast< const char * >( at ), len );
    at += len;
    return true;
}

// 1 to 64 printable ASCII characters
bool IsVersionString( std::string const & text )
{
    return !text.empty() && text.size() <= MaxVersionLen && IsPlainText( text );
}

// [a-z0-9_.-]{1,32}
bool IsPlatform( std::string const & text )
{
    return text.size() <= MaxPlatformLen && IsSubject( text );
}
} // namespace

int DatagramType( const unsigned char * datagram, size_t len )
{
    if ( !datagram || len < HeaderLen || memcmp( datagram, Magic, sizeof( Magic ) ) != 0 )
        return Kind_None;
    return datagram[4];
}

void WriteHello( Hello const & hello, size_t datagramBytes, Bytes & out )
{
    // the datagram is the header, the 32 bytes of e and this payload
    size_t const before = HeaderLen + KeyLen;
    if ( datagramBytes < MinHelloDatagram )
        datagramBytes = MinHelloDatagram;
    if ( datagramBytes % 2 )
        ++datagramBytes;
    size_t const len = datagramBytes - before;

    size_t const at = out.size();
    out.resize( at + len, 0 );
    out[at] = hello.version;
    out[at + 1] = hello.flags;
    out[at + len - 2] = 0xFF;
    out[at + len - 1] = 0xFF;
}

bool ReadHello( const unsigned char * data, size_t len, Hello & out )
{
    // version, flags, zeros, FF FF: nothing else is version 1
    if ( len < 4 || data[0] != ProtocolVersion )
        return false;
    if ( data[len - 2] != 0xFF || data[len - 1] != 0xFF )
        return false;
    unsigned char other = 0;
    for ( size_t i = 2; i + 2 < len; ++i )
        other |= data[i];
    if ( other != 0 )
        return false;
    out.version = data[0];
    out.flags = data[1];
    // bit 0 has to be set; the other bits are reserved and not looked at
    return ( out.flags & Flag_Transport ) != 0;
}

bool WriteServerOffer( ServerOffer const & offer, Bytes & out )
{
    if ( offer.cert.body.empty() || offer.cert.body.size() > MaxDocBody )
        return false;
    SignedDocToWire( offer.cert, out );
    out.push_back( static_cast< unsigned char >( offer.policySeq >> 24 ) );
    out.push_back( static_cast< unsigned char >( offer.policySeq >> 16 ) );
    out.push_back( static_cast< unsigned char >( offer.policySeq >> 8 ) );
    out.push_back( static_cast< unsigned char >( offer.policySeq ) );
    out.push_back( offer.required ? 1 : 0 );
    return true;
}

bool ReadServerOffer( const unsigned char * data, size_t len, ServerOffer & out )
{
    const unsigned char * at = data;
    const unsigned char * const end = data + len;
    if ( !SignedDocFromWire( at, end, out.cert, MaxDocBody ) || out.cert.body.empty() )
        return false;
    if ( end - at != 5 )
        return false;
    out.policySeq = ( static_cast< uint32_t >( at[0] ) << 24 ) | ( static_cast< uint32_t >( at[1] ) << 16 ) |
                    ( static_cast< uint32_t >( at[2] ) << 8 ) | at[3];
    if ( at[4] > 1 )
        return false;
    out.required = at[4] == 1;
    return true;
}

bool WriteClientProof( ClientProof const & proof, Bytes & out )
{
    // without a certificate there is no message 3
    if ( proof.cert.body.empty() || proof.cert.body.size() > MaxDocBody ||
         !IsVersionString( proof.version ) || !IsPlatform( proof.platform ) )
        return false;
    SignedDocToWire( proof.cert, out );
    out.insert( out.end(), proof.build, proof.build + HashLen );
    out.push_back( static_cast< unsigned char >( proof.version.size() ) );
    out.insert( out.end(), proof.version.begin(), proof.version.end() );
    out.push_back( static_cast< unsigned char >( proof.platform.size() ) );
    out.insert( out.end(), proof.platform.begin(), proof.platform.end() );
    return true;
}

bool ReadClientProof( const unsigned char * data, size_t len, ClientProof & out )
{
    const unsigned char * at = data;
    const unsigned char * const end = data + len;
    // a certificate of length 0 is a protocol error
    if ( !SignedDocFromWire( at, end, out.cert, MaxDocBody ) || out.cert.body.empty() )
        return false;
    if ( end - at < HashLen )
        return false;
    memcpy( out.build, at, HashLen );
    at += HashLen;
    if ( !TakeShortString( at, end, out.version ) || !TakeShortString( at, end, out.platform ) )
        return false;
    return at == end && IsVersionString( out.version ) && IsPlatform( out.platform );
}

void WriteResult( Result const & result, Bytes & out )
{
    out.push_back( result.status );
    size_t const len = std::min< size_t >( result.reason.size(), MaxReasonLen );
    out.insert( out.end(), result.reason.begin(), result.reason.begin() + len );
}

bool ReadResult( const unsigned char * data, size_t len, Result & out )
{
    if ( len < 1 || len > 1 + MaxReasonLen )
        return false;
    out.status = data[0];
    out.reason.assign( reinterpret_cast< const char * >( data + 1 ), len - 1 );
    return true;
}

namespace
{
void PutHeader( int type, Bytes & out )
{
    out.insert( out.end(), Magic, Magic + sizeof( Magic ) );
    out.push_back( static_cast< unsigned char >( type ) );
}
} // namespace

void WriteRefusal( Result const & result, Bytes & datagram )
{
    datagram.clear();
    PutHeader( Kind_Refusal, datagram );
    WriteResult( result, datagram );
}

bool ReadRefusal( const unsigned char * datagram, size_t len, Result & out )
{
    if ( DatagramType( datagram, len ) != Kind_Refusal )
        return false;
    return ReadResult( datagram + HeaderLen, len - HeaderLen, out );
}

// ---------------------------------------------------------------------------
// protected datagrams
// ---------------------------------------------------------------------------

// a connection closes before its counter gets here
static const uint64_t sn_counterLimit = static_cast< uint64_t >( 1 ) << 62;

// The window: top_ is the highest counter taken so far; bit (c mod 1024)
// says whether counter c, one of the 1024 below top_, was taken.
ReplayFilter::ReplayFilter()
{
    Reset();
}

void ReplayFilter::Reset()
{
    seenAny_ = false;
    top_ = 0;
    memset( window_, 0, sizeof( window_ ) );
}

bool ReplayFilter::Fresh( uint64_t counter ) const
{
    if ( counter >= sn_counterLimit )
        return false;
    if ( !seenAny_ || counter > top_ )
        return true;
    if ( counter == top_ )
        return false;
    if ( top_ - counter > ReplayWindow )
        return false;
    return ( window_[ ( counter % ReplayWindow ) / 64 ] & ( static_cast< uint64_t >( 1 ) << ( counter % 64 ) ) ) == 0;
}

void ReplayFilter::Mark( uint64_t counter )
{
    if ( !seenAny_ )
    {
        seenAny_ = true;
        top_ = counter;
        memset( window_, 0, sizeof( window_ ) );
        return;
    }
    if ( counter > top_ )
    {
        uint64_t const jump = counter - top_;
        if ( jump > ReplayWindow )
            memset( window_, 0, sizeof( window_ ) );
        else
        {
            // the counters skipped over have not been seen; the old top has
            for ( uint64_t c = top_ + 1; c < counter; ++c )
                window_[ ( c % ReplayWindow ) / 64 ] &= ~( static_cast< uint64_t >( 1 ) << ( c % 64 ) );
            window_[ ( top_ % ReplayWindow ) / 64 ] |= static_cast< uint64_t >( 1 ) << ( top_ % 64 );
        }
        top_ = counter;
    }
    else if ( counter < top_ )
        window_[ ( counter % ReplayWindow ) / 64 ] |= static_cast< uint64_t >( 1 ) << ( counter % 64 );
}

Transport::Transport()
    : droppedShort( 0 ), droppedReplay( 0 ), droppedOld( 0 ), droppedAuth( 0 ), opened( 0 ),
      send_( NULL ), recv_( NULL ), sendCounter_( 0 )
{
}

Transport::~Transport()
{
    // EVP_CIPHER_CTX_free wipes the key the context holds
    EVP_CIPHER_CTX_free( send_ );
    EVP_CIPHER_CTX_free( recv_ );
}

bool Transport::Init( const unsigned char sendKey[KeyLen], const unsigned char recvKey[KeyLen] )
{
    EVP_CIPHER_CTX_free( send_ );
    EVP_CIPHER_CTX_free( recv_ );
    send_ = NewAead( sendKey, true );
    recv_ = NewAead( recvKey, false );
    sendCounter_ = 0;
    window_.Reset();
    if ( !send_ || !recv_ )
    {
        EVP_CIPHER_CTX_free( send_ );
        EVP_CIPHER_CTX_free( recv_ );
        send_ = recv_ = NULL;
        return false;
    }
    return true;
}

bool Transport::Exhausted() const
{
    return sendCounter_ >= sn_counterLimit;
}

namespace
{
bool IsProtectedType( int type )
{
    return type == Kind_Result || type == Kind_Data || type == Kind_Close;
}
} // namespace

bool Transport::Seal( int type, const unsigned char * plain, size_t len, unsigned char * out,
                      size_t room, size_t & outLen )
{
    outLen = 0;
    if ( !send_ || !IsProtectedType( type ) || Exhausted() || room < DatagramOverhead ||
         len > room - DatagramOverhead )
        return false;

    memcpy( out, Magic, sizeof( Magic ) );
    out[4] = static_cast< unsigned char >( type );
    uint64_t const counter = sendCounter_;
    for ( int i = 0; i < 8; ++i )
        out[HeaderLen + i] = static_cast< unsigned char >( counter >> ( 8 * i ) );
    // the header is what the tag also covers: a datagram cannot be turned into another type
    if ( !AeadSeal( send_, counter, out, HeaderLen, plain, len, out + HeaderLen + CounterLen ) )
        return false;

    // the counter is spent whether or not the datagram arrives
    ++sendCounter_;
    outLen = len + DatagramOverhead;
    return true;
}

bool Transport::Seal( int type, const unsigned char * plain, size_t len, Bytes & out )
{
    out.resize( len + DatagramOverhead );
    size_t outLen = 0;
    static const unsigned char nothing = 0;
    if ( !Seal( type, plain ? plain : &nothing, len, &out[0], out.size(), outLen ) )
    {
        out.clear();
        return false;
    }
    out.resize( outLen );
    return true;
}

bool Transport::Open( const unsigned char * datagram, size_t len, unsigned char * out, size_t room,
                      size_t & outLen, int & type, uint64_t * counterOut )
{
    outLen = 0;
    type = DatagramType( datagram, len );
    if ( !recv_ || !IsProtectedType( type ) || len < DatagramOverhead || len - DatagramOverhead > room )
    {
        ++droppedShort;
        return false;
    }

    uint64_t counter = 0;
    for ( int i = 0; i < 8; ++i )
        counter |= static_cast< uint64_t >( datagram[HeaderLen + i] ) << ( 8 * i );
    if ( counterOut )
        *counterOut = counter;

    // The counter is not secret and not yet trusted: it only decides whether
    // the datagram is worth authenticating. The window itself moves only for
    // a datagram that did authenticate.
    if ( !window_.Fresh( counter ) )
    {
        if ( window_.Any() && counter < window_.Top() && window_.Top() - counter > ReplayWindow )
            ++droppedOld;
        else
            ++droppedReplay;
        return false;
    }

    if ( !AeadOpen( recv_, counter, datagram, HeaderLen, datagram + HeaderLen + CounterLen,
                    len - HeaderLen - CounterLen, out ) )
    {
        ++droppedAuth;
        return false;
    }

    window_.Mark( counter );
    ++opened;
    outLen = len - DatagramOverhead;
    return true;
}

bool Transport::Open( const unsigned char * datagram, size_t len, Bytes & out, int & type,
                      uint64_t * counter )
{
    out.clear();
    if ( len < DatagramOverhead )
    {
        type = DatagramType( datagram, len );
        ++droppedShort;
        return false;
    }
    out.resize( len - DatagramOverhead + 1 );
    size_t outLen = 0;
    if ( !Open( datagram, len, &out[0], out.size(), outLen, type, counter ) )
    {
        out.clear();
        return false;
    }
    out.resize( outLen );
    return true;
}

// ---------------------------------------------------------------------------
// the handshake
//
//   XX:
//     -> e
//     <- e, ee, s, es
//     -> s, se
// ---------------------------------------------------------------------------

Handshake::Handshake( bool initiator, KeyPair const & staticKey )
    : initiator_( initiator ), step_( 0 ), failed_( false ), s_( staticKey ), haveE_( false ),
      haveRs_( false ), haveRe_( false ), haveK_( false ), n_( 0 )
#ifdef RCLVA_SELFTEST
      , fixedE_( false )
#endif
{
    memset( rs_, 0, sizeof( rs_ ) );
    memset( re_, 0, sizeof( re_ ) );
    memset( k_, 0, sizeof( k_ ) );
    memset( &saved_, 0, sizeof( saved_ ) );

    // InitializeSymmetric: the name is exactly HashLen long, so h is the name
    memcpy( h_, sn_protocolName, HashLen );
    memcpy( ck_, h_, HashLen );

    // MixHash(prologue); XX has no pre-messages
    if ( !MixHash( Prologue, sizeof( Prologue ) ) )
        Fail();
}

Handshake::~Handshake()
{
    WipeSecrets();
}

void Handshake::WipeSecrets()
{
    s_.Clear();
    e_.Clear();
    Wipe( ck_, sizeof( ck_ ) );
    Wipe( k_, sizeof( k_ ) );
    Wipe( &saved_, sizeof( saved_ ) );
    haveK_ = false;
    haveE_ = false;
}

void Handshake::Checkpoint()
{
    saved_.have = !failed_;
    saved_.step = step_;
    memcpy( saved_.rs, rs_, KeyLen );
    memcpy( saved_.re, re_, KeyLen );
    memcpy( saved_.ck, ck_, HashLen );
    memcpy( saved_.h, h_, HashLen );
    memcpy( saved_.k, k_, KeyLen );
    saved_.haveRs = haveRs_;
    saved_.haveRe = haveRe_;
    saved_.haveK = haveK_;
    saved_.n = n_;
}

void Handshake::Rollback()
{
    if ( !saved_.have || failed_ )
        return;
    step_ = saved_.step;
    memcpy( rs_, saved_.rs, KeyLen );
    memcpy( re_, saved_.re, KeyLen );
    memcpy( ck_, saved_.ck, HashLen );
    memcpy( h_, saved_.h, HashLen );
    memcpy( k_, saved_.k, KeyLen );
    haveRs_ = saved_.haveRs;
    haveRe_ = saved_.haveRe;
    haveK_ = saved_.haveK;
    n_ = saved_.n;
    Wipe( &saved_, sizeof( saved_ ) );
}

bool Handshake::Fail()
{
    failed_ = true;
    WipeSecrets();
    return false;
}

void Handshake::Abort()
{
    Fail();
}

bool Handshake::MixHash( const unsigned char * data, size_t len )
{
    unsigned char next[HashLen];
    if ( !Sha256Two( h_, HashLen, data, len, next ) )
        return false;
    memcpy( h_, next, HashLen );
    return true;
}

bool Handshake::MixKey( const unsigned char * ikm, size_t len )
{
    unsigned char ck[HashLen], k[HashLen];
    if ( !Hkdf2( ck_, ikm, len, ck, k ) )
        return false;
    memcpy( ck_, ck, HashLen );
    memcpy( k_, k, KeyLen );
    Wipe( ck, sizeof( ck ) );
    Wipe( k, sizeof( k ) );
    haveK_ = true;
    n_ = 0;
    return true;
}

bool Handshake::DhMix( const unsigned char priv[KeyLen], const unsigned char pub[KeyLen] )
{
    unsigned char shared[KeyLen];
    bool const ok = Dh( priv, pub, shared ) && MixKey( shared, KeyLen );
    Wipe( shared, sizeof( shared ) );
    return ok;
}

bool Handshake::EncryptAndHash( const unsigned char * plain, size_t len, Bytes & out )
{
    size_t const at = out.size();
    if ( !haveK_ )
    {
        if ( len )
            out.insert( out.end(), plain, plain + len );
        return MixHash( plain, len );
    }

    out.resize( at + len + TagLen );
    EVP_CIPHER_CTX * const ctx = NewAead( k_, true );
    bool const ok = ctx && AeadSeal( ctx, n_, h_, HashLen, plain, len, &out[at] );
    EVP_CIPHER_CTX_free( ctx );
    if ( !ok )
        return false;
    ++n_;
    return MixHash( &out[at], len + TagLen );
}

bool Handshake::DecryptAndHash( const unsigned char * cipher, size_t len, Bytes & out )
{
    out.clear();
    if ( !haveK_ )
    {
        if ( len )
            out.assign( cipher, cipher + len );
        return MixHash( cipher, len );
    }

    if ( len < TagLen )
        return false;
    out.resize( len - TagLen );
    unsigned char none = 0;
    EVP_CIPHER_CTX * const ctx = NewAead( k_, false );
    bool const ok = ctx && AeadOpen( ctx, n_, h_, HashLen, cipher, len, out.empty() ? &none : &out[0] );
    EVP_CIPHER_CTX_free( ctx );
    if ( !ok )
    {
        out.clear();
        return false;
    }
    ++n_;
    return MixHash( cipher, len );
}

bool Handshake::MakeEphemeral()
{
#ifdef RCLVA_SELFTEST
    if ( fixedE_ )
    {
        haveE_ = DerivePublic( e_ );
        return haveE_;
    }
#endif
    haveE_ = GenerateKeyPair( e_ );
    return haveE_;
}

bool Handshake::Write( Bytes const & payload, Bytes & message )
{
    static const unsigned char nothing = 0;
    return Write( payload.empty() ? &nothing : &payload[0], payload.size(), message );
}

bool Handshake::Write( const unsigned char * payload, size_t payloadLen, Bytes & message )
{
    message.clear();
    if ( failed_ || step_ > 2 )
        return Fail();

    // the initiator writes the first and the third message, the responder the second
    bool const myTurn = initiator_ ? ( step_ == 0 || step_ == 2 ) : ( step_ == 1 );
    if ( !myTurn || payloadLen > MaxHandshakeMessage )
        return Fail();

    bool ok = true;
    if ( step_ == 0 )
    {
        // -> e
        ok = MakeEphemeral();
        if ( ok )
        {
            message.insert( message.end(), e_.pub, e_.pub + KeyLen );
            ok = MixHash( e_.pub, KeyLen );
        }
    }
    else if ( step_ == 1 )
    {
        // <- e, ee, s, es
        ok = haveRe_ && MakeEphemeral();
        if ( ok )
        {
            message.insert( message.end(), e_.pub, e_.pub + KeyLen );
            ok = MixHash( e_.pub, KeyLen ) &&
                 DhMix( e_.priv, re_ ) &&
                 EncryptAndHash( s_.pub, KeyLen, message ) &&
                 DhMix( s_.priv, re_ );
        }
    }
    else
    {
        // -> s, se
        ok = haveRe_ && haveRs_ &&
             EncryptAndHash( s_.pub, KeyLen, message ) &&
             DhMix( s_.priv, re_ );
    }
    ok = ok && EncryptAndHash( payload, payloadLen, message );

    if ( !ok || message.size() > MaxHandshakeMessage )
    {
        message.clear();
        return Fail();
    }
    ++step_;
    return true;
}

bool Handshake::Read( const unsigned char * message, size_t len, Bytes & payload )
{
    payload.clear();
    if ( failed_ || step_ > 2 )
        return false;

    bool const peersTurn = initiator_ ? ( step_ == 1 ) : ( step_ == 0 || step_ == 2 );
    if ( !peersTurn || !message || len > MaxHandshakeMessage )
        return false;

    // A message that does not hold leaves the handshake as it was, so that a
    // forged datagram cannot end a handshake the real peer is in the middle
    // of. What is changed below is put back if anything fails.
    unsigned char ck[HashLen], h[HashLen], k[KeyLen], rs[KeyLen], re[KeyLen];
    memcpy( ck, ck_, HashLen );
    memcpy( h, h_, HashLen );
    memcpy( k, k_, KeyLen );
    memcpy( rs, rs_, KeyLen );
    memcpy( re, re_, KeyLen );
    bool const haveK = haveK_, haveRs = haveRs_, haveRe = haveRe_;
    uint64_t const n = n_;

    const unsigned char * at = message;
    const unsigned char * const end = message + len;
    Bytes part;
    bool ok = true;

    if ( step_ == 0 )
    {
        // -> e
        ok = end - at >= KeyLen;
        if ( ok )
        {
            memcpy( re_, at, KeyLen );
            haveRe_ = true;
            at += KeyLen;
            ok = MixHash( re_, KeyLen );
        }
    }
    else if ( step_ == 1 )
    {
        // <- e, ee, s, es
        ok = haveE_ && end - at >= KeyLen + KeyLen + TagLen;
        if ( ok )
        {
            memcpy( re_, at, KeyLen );
            haveRe_ = true;
            at += KeyLen;
            ok = MixHash( re_, KeyLen ) &&
                 DhMix( e_.priv, re_ ) &&
                 DecryptAndHash( at, KeyLen + TagLen, part ) && part.size() == KeyLen;
        }
        if ( ok )
        {
            memcpy( rs_, &part[0], KeyLen );
            haveRs_ = true;
            at += KeyLen + TagLen;
            ok = DhMix( e_.priv, rs_ );
        }
    }
    else
    {
        // -> s, se
        ok = haveE_ && end - at >= KeyLen + TagLen;
        if ( ok )
            ok = DecryptAndHash( at, KeyLen + TagLen, part ) && part.size() == KeyLen;
        if ( ok )
        {
            memcpy( rs_, &part[0], KeyLen );
            haveRs_ = true;
            at += KeyLen + TagLen;
            ok = DhMix( e_.priv, rs_ );
        }
    }
    ok = ok && DecryptAndHash( at, static_cast< size_t >( end - at ), payload );

    if ( !ok )
    {
        memcpy( ck_, ck, HashLen );
        memcpy( h_, h, HashLen );
        memcpy( k_, k, KeyLen );
        memcpy( rs_, rs, KeyLen );
        memcpy( re_, re, KeyLen );
        haveK_ = haveK;
        haveRs_ = haveRs;
        haveRe_ = haveRe;
        n_ = n;
        Wipe( payload );
        payload.clear();
    }
    else
        ++step_;

    Wipe( ck, sizeof( ck ) );
    Wipe( k, sizeof( k ) );
    return ok;
}

bool Handshake::Split( Transport & transport )
{
    if ( !Complete() )
        return false;

    // Split(): two keys from the chaining key and nothing; the initiator
    // sends with the first
    unsigned char first[KeyLen], second[KeyLen];
    bool ok = Hkdf2( ck_, NULL, 0, first, second );
    if ( ok )
        ok = initiator_ ? transport.Init( first, second ) : transport.Init( second, first );
    Wipe( first, sizeof( first ) );
    Wipe( second, sizeof( second ) );

    // the handshake's own secrets are of no further use
    WipeSecrets();
    if ( !ok )
        failed_ = true;
    return ok;
}

#ifdef RCLVA_SELFTEST
void Handshake::SetEphemeralForTest( const unsigned char priv[KeyLen] )
{
    memcpy( e_.priv, priv, KeyLen );
    fixedE_ = true;
}

bool Handshake::SplitKeysForTest( unsigned char first[KeyLen], unsigned char second[KeyLen] )
{
    if ( !Complete() )
        return false;
    return Hkdf2( ck_, NULL, 0, first, second );
}
#endif

// ---------------------------------------------------------------------------
// who is let in
// ---------------------------------------------------------------------------

Policy const * TrustState::PolicyOf( std::string const & authority ) const
{
    for ( size_t i = 0; i < policies.size(); ++i )
        if ( policies[i].authority == authority )
            return &policies[i];
    return NULL;
}

DocResult TrustState::Keep( Policy const & policy )
{
    if ( !FindAuthority( trust, policy.authority ) )
        return Doc_UntrustedAuthority;
    for ( size_t i = 0; i < policies.size(); ++i )
    {
        if ( policies[i].authority == policy.authority )
        {
            if ( policy.seq < policies[i].seq )
                return Doc_LowerSeq;
            policies[i] = policy;
            return Doc_Ok;
        }
    }
    policies.push_back( policy );
    return Doc_Ok;
}

Verdict Admit( SignedDoc const & doc, const unsigned char clientStatic[KeyLen],
               const unsigned char build[HashLen], TrustState const & state,
               ServerRules const & rules, int64_t now )
{
    Verdict verdict;

    // whose it is, and that it is what it should be
    if ( doc.body.empty() )
    {
        verdict.status = Status_ProtocolError;
        verdict.reason = "protocol error";
        return verdict;
    }
    DocResult const read = ReadCertificate( doc, state.trust, verdict.cert );
    if ( read != Doc_Ok )
    {
        verdict.status = Status_CertInvalid;
        verdict.reason = read == Doc_UntrustedAuthority
                             ? "certificate from an authority this server does not trust"
                             : "certificate invalid";
        return verdict;
    }
    verdict.known = true;

    // the policy of the authority that issued it has to be at hand
    Policy const * const policy = state.PolicyOf( verdict.cert.authority );
    if ( !policy || ( rules.failClosed && policy->Expired( now ) ) )
    {
        verdict.status = Status_PolicyUnavailable;
        verdict.reason = "policy unavailable";
        return verdict;
    }

    switch ( CheckCertificate( verdict.cert, Cert_Client, now, policy, clientStatic ) )
    {
    case Doc_Ok:
        break;
    case Doc_NotYetValid:
        verdict.status = Status_CertInvalid;
        verdict.reason = "certificate not yet valid; check the clock";
        return verdict;
    case Doc_Expired:
        verdict.status = Status_Expired;
        verdict.reason = "certificate expired; renew it, or check the clock";
        return verdict;
    case Doc_Revoked:
        verdict.status = Status_Revoked;
        verdict.reason = "certificate revoked";
        return verdict;
    default:
        verdict.status = Status_CertInvalid;
        verdict.reason = "certificate invalid";
        return verdict;
    }

    if ( !GroupAllowed( verdict.cert, rules.allow ) )
    {
        verdict.status = Status_GroupNotAllowed;
        verdict.reason = "group not allowed";
        return verdict;
    }

    // builds count by the list of the certificate's own authority (A18)
    std::string const * const label = policy->BuildLabel( build );
    if ( label )
        verdict.buildLabel = *label;
    if ( rules.requireBuild && !label )
    {
        verdict.status = Status_BuildNotTrusted;
        verdict.reason = "build not trusted";
        return verdict;
    }

    verdict.status = Status_Admitted;
    verdict.reason = "admitted";
    return verdict;
}

// ---------------------------------------------------------------------------
// the client's end
// ---------------------------------------------------------------------------

ClientSession::Setup::Setup(): helloBytes( MinHelloDatagram )
{
    memset( build, 0, sizeof( build ) );
}

ClientSession::ClientSession( Setup const & setup )
    : setup_( setup ), handshake_( new Handshake( true, setup.key ) ), state_( State_New ),
      serverFault_( Doc_Ok ), suspectOffers_( 0 ), suspectSinceSent_( 0 ), serverRequired_( false ),
      serverPolicySeq_( 0 )
{
    // the handshake has its own copy of the key; this one is not needed again
    setup_.key.Clear();
}

ClientSession::~ClientSession()
{
    delete handshake_;
}

bool ClientSession::Start()
{
    if ( state_ != State_New )
        return false;

    Hello hello;
    hello.version = ProtocolVersion;
    hello.flags = Flag_Transport;
    Bytes payload, message;
    WriteHello( hello, setup_.helloBytes, payload );
    if ( !handshake_->Write( payload, message ) )
    {
        state_ = State_Failed;
        return false;
    }
    pending_.clear();
    PutHeader( Kind_Hello, pending_ );
    pending_.insert( pending_.end(), message.begin(), message.end() );
    state_ = State_Hello;
    return true;
}

Bytes const * ClientSession::Pending() const
{
    return ( state_ == State_Hello || state_ == State_Proof ) && !pending_.empty() ? &pending_ : NULL;
}

void ClientSession::Transmitted()
{
    suspectSinceSent_ = 0;
}

ClientSession::Event ClientSession::Receive( const unsigned char * datagram, size_t len, int64_t now,
                                             Bytes & out )
{
    out.clear();
    int const type = DatagramType( datagram, len );
    if ( type == Kind_None || len > MaxDatagram )
        return Event_None;

    if ( type == Kind_Refusal )
    {
        // Not authenticated: worth showing while nothing better is known,
        // never a reason to stop.
        if ( state_ != State_Hello && state_ != State_Proof )
            return Event_None;
        Result refusal;
        if ( !ReadRefusal( datagram, len, refusal ) )
            return Event_None;
        refusal_ = refusal;
        return Event_Refusal;
    }

    if ( type == Kind_Offer )
    {
        if ( state_ != State_Hello || suspectSinceSent_ >= MaxSuspectOffers )
            return Event_None;

        // A datagram that is not an authentic message 2 changes nothing.
        handshake_->Checkpoint();
        Bytes payload;
        if ( !handshake_->Read( datagram + HeaderLen, len - HeaderLen, payload ) )
            return Event_None;

        // From here on it is the answer of whoever holds the static key in
        // it, and that can be anyone: message 1 goes out in the clear, and
        // whoever sees it can answer with a key of their own. Is that key a
        // verified server's? Nothing about this device is sent before that is
        // settled, and an answer that fails it is no answer at all.
        ServerOffer offer;
        Certificate cert;
        DocResult fault = Doc_Malformed;
        if ( ReadServerOffer( payload.empty() ? NULL : &payload[0], payload.size(), offer ) )
        {
            fault = ReadCertificate( offer.cert, setup_.trust.trust, cert );
            if ( fault == Doc_Ok )
                // its authority's revoked list counts, fresh or not (4.2)
                fault = CheckCertificate( cert, Cert_Server, now,
                                          setup_.trust.PolicyOf( cert.authority ),
                                          handshake_->RemoteStatic() );
        }
        if ( fault != Doc_Ok )
        {
            // Not the server, or not a verified one: dropped, the handshake
            // as it was before, still waiting for a message 2 that holds.
            handshake_->Rollback();
            serverFault_ = fault;
            ++suspectOffers_;
            ++suspectSinceSent_;
            return Event_None;
        }

        server_ = cert;
        serverRequired_ = offer.required;
        serverPolicySeq_ = offer.policySeq;

        // a device without a certificate stops here: it never sends message 3
        if ( setup_.cert.body.empty() )
        {
            handshake_->Abort();
            pending_.clear();
            state_ = State_NoCertificate;
            return Event_Server;
        }

        ClientProof proof;
        proof.cert = setup_.cert;
        memcpy( proof.build, setup_.build, HashLen );
        proof.version = setup_.version;
        proof.platform = setup_.platform;
        Bytes proofPayload, message;
        if ( !WriteClientProof( proof, proofPayload ) ||
             !handshake_->Write( proofPayload, message ) ||
             !handshake_->Split( transport_ ) )
        {
            handshake_->Abort();
            pending_.clear();
            state_ = State_Failed;
            return Event_Server;
        }
        pending_.clear();
        PutHeader( Kind_Proof, pending_ );
        pending_.insert( pending_.end(), message.begin(), message.end() );
        state_ = State_Proof;
        return Event_Server;
    }

    if ( type == Kind_Result || type == Kind_Data || type == Kind_Close )
    {
        if ( state_ != State_Proof && state_ != State_Admitted )
            return Event_None;

        int opened = Kind_None;
        Bytes plain;
        if ( !transport_.Open( datagram, len, plain, opened ) )
            return Event_None;

        if ( opened == Kind_Result )
        {
            Result result;
            if ( !ReadResult( plain.empty() ? NULL : &plain[0], plain.size(), result ) )
                return Event_None;
            // the first result stands; a server sends one only
            if ( state_ != State_Proof )
                return Event_None;
            result_ = result;
            pending_.clear();
            state_ = result.status == Status_Admitted ? State_Admitted : State_Refused;
            return Event_Result;
        }
        if ( opened == Kind_Data )
        {
            // A server sends game datagrams to an admitted client only, so
            // one that arrives before the result says the result was 0 (E2).
            if ( state_ == State_Proof )
            {
                result_.status = Status_Admitted;
                result_.reason.clear();
                pending_.clear();
                state_ = State_Admitted;
            }
            out.swap( plain );
            return Event_Data;
        }
        // close
        pending_.clear();
        state_ = State_Closed;
        return Event_Closed;
    }

    return Event_None;
}

void ClientSession::TimedOut()
{
    if ( state_ != State_Hello && state_ != State_Proof )
        return;
    state_ = ( state_ == State_Hello && serverFault_ != Doc_Ok ) ? State_Unverified : State_Failed;
    handshake_->Abort();
    pending_.clear();
}

bool ClientSession::Seal( const unsigned char * game, size_t len, Bytes & out )
{
    if ( state_ != State_Admitted || len > MaxDatagram )
    {
        out.clear();
        return false;
    }
    return transport_.Seal( Kind_Data, game, len, out );
}

bool ClientSession::SealClose( Bytes & out )
{
    if ( state_ != State_Admitted && state_ != State_Proof )
    {
        out.clear();
        return false;
    }
    bool const ok = transport_.Seal( Kind_Close, NULL, 0, out );
    pending_.clear();
    state_ = State_Closed;
    return ok;
}

// ---------------------------------------------------------------------------
// the server's end
// ---------------------------------------------------------------------------

ServerSession::ServerSession( Setup const & setup )
    : setup_( setup ), handshake_( new Handshake( false, setup.key ) ), state_( State_New ),
      proofReadable_( false )
{
    setup_.key.Clear();
    memset( clientStatic_, 0, sizeof( clientStatic_ ) );
}

ServerSession::~ServerSession()
{
    delete handshake_;
}

bool ServerSession::SameHello( const unsigned char * datagram, size_t len ) const
{
    return !hello_.empty() && len == hello_.size() && memcmp( datagram, &hello_[0], len ) == 0;
}

ServerSession::Event ServerSession::Receive( const unsigned char * datagram, size_t len, Bytes & out )
{
    out.clear();
    int const type = DatagramType( datagram, len );
    if ( type == Kind_None || len > MaxDatagram )
        return Event_None;

    if ( type == Kind_Hello )
    {
        if ( state_ == State_Offered )
        {
            // a repeat is answered with the same message 2, and only a repeat
            if ( !SameHello( datagram, len ) )
                return Event_None;
            out = offer_;
            return Event_Offer;
        }
        if ( state_ != State_New )
            return Event_None;

        // Shorter than 512 bytes, of odd length, or not ending in FF FF: not
        // answered. (The size rule keeps the answer from being larger than
        // the question; the ending is what stock servers drop unread.)
        if ( len < MinHelloDatagram || len % 2 != 0 )
            return Event_None;

        Bytes payload;
        Hello hello;
        if ( !handshake_->Read( datagram + HeaderLen, len - HeaderLen, payload ) )
            return Event_None;
        if ( !ReadHello( payload.empty() ? NULL : &payload[0], payload.size(), hello ) )
        {
            handshake_->Abort();
            state_ = State_Failed;
            return Event_None;
        }

        ServerOffer offer;
        offer.cert = setup_.cert;
        offer.policySeq = setup_.policySeq;
        offer.required = setup_.required;
        Bytes offerPayload, message;
        if ( !WriteServerOffer( offer, offerPayload ) || !handshake_->Write( offerPayload, message ) ||
             message.size() + HeaderLen > len )
        {
            // never more bytes back than came in from an address not yet verified
            handshake_->Abort();
            state_ = State_Failed;
            return Event_None;
        }
        hello_.assign( datagram, datagram + len );
        offer_.clear();
        PutHeader( Kind_Offer, offer_ );
        offer_.insert( offer_.end(), message.begin(), message.end() );
        state_ = State_Offered;
        out = offer_;
        return Event_Offer;
    }

    if ( type == Kind_Proof )
    {
        if ( state_ == State_Admitted || state_ == State_Refused )
        {
            // a repeat of the message 3 that was judged gets the same result
            if ( proofDatagram_.empty() || len != proofDatagram_.size() ||
                 memcmp( datagram, &proofDatagram_[0], len ) != 0 || resultDatagram_.empty() )
                return Event_None;
            out = resultDatagram_;
            return Event_Result;
        }
        if ( state_ != State_Offered )
            return Event_None;

        // A datagram that is not an authentic message 3 changes nothing.
        Bytes payload;
        if ( !handshake_->Read( datagram + HeaderLen, len - HeaderLen, payload ) )
            return Event_None;

        // The peer holds the static key it showed. Keys for the result exist
        // from here on, whatever the verdict.
        memcpy( clientStatic_, handshake_->RemoteStatic(), KeyLen );
        proofReadable_ = ReadClientProof( payload.empty() ? NULL : &payload[0], payload.size(), proof_ );
        if ( !handshake_->Split( transport_ ) )
        {
            state_ = State_Failed;
            return Event_None;
        }
        proofDatagram_.assign( datagram, datagram + len );
        state_ = State_Judging;
        return Event_Proof;
    }

    if ( type == Kind_Data || type == Kind_Close )
    {
        // nothing is taken from a client that was not admitted
        if ( state_ != State_Admitted )
            return Event_None;
        int opened = Kind_None;
        Bytes plain;
        if ( !transport_.Open( datagram, len, plain, opened ) )
            return Event_None;
        if ( opened == Kind_Data )
        {
            out.swap( plain );
            return Event_Data;
        }
        if ( opened == Kind_Close )
        {
            state_ = State_Closed;
            return Event_Closed;
        }
        // a result from a client means nothing
        return Event_None;
    }

    return Event_None;
}

Verdict ServerSession::Judge( TrustState const & state, ServerRules const & rules, int64_t now ) const
{
    if ( !proofReadable_ )
    {
        Verdict verdict;
        verdict.status = Status_ProtocolError;
        verdict.reason = "protocol error";
        return verdict;
    }
    return Admit( proof_.cert, clientStatic_, proof_.build, state, rules, now );
}

bool ServerSession::Conclude( unsigned char status, std::string const & reason, Bytes & out )
{
    out.clear();
    if ( state_ != State_Judging )
        return false;
    Result result;
    result.status = status;
    result.reason = reason;
    Bytes plain;
    WriteResult( result, plain );
    if ( !transport_.Seal( Kind_Result, &plain[0], plain.size(), resultDatagram_ ) )
    {
        state_ = State_Failed;
        return false;
    }
    state_ = status == Status_Admitted ? State_Admitted : State_Refused;
    out = resultDatagram_;
    return true;
}

bool ServerSession::Seal( const unsigned char * game, size_t len, Bytes & out )
{
    if ( state_ != State_Admitted || len > MaxDatagram )
    {
        out.clear();
        return false;
    }
    return transport_.Seal( Kind_Data, game, len, out );
}

bool ServerSession::SealClose( Bytes & out )
{
    if ( state_ != State_Admitted )
    {
        out.clear();
        return false;
    }
    bool const ok = transport_.Seal( Kind_Close, NULL, 0, out );
    state_ = State_Closed;
    return ok;
}

} // namespace rclva
