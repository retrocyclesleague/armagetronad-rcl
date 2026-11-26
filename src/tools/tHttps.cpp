/*

*************************************************************************

ArmageTron -- Just another Tron Lightcycle Game in 3D.
Copyright (C) 2000  Manuel Moos (manuel@moosnet.de)

**************************************************************************

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

***************************************************************************

*/

#include "config.h"
#include "tHttps.h"
#include "tHttp.h"

#include <algorithm>
#include <cstdlib>
#include <sstream>
#include <vector>

// The league's site only answers over TLS. Rather than carry a TLS library,
// the client asks the system's own: WinHTTP on Windows, which also uses the
// system's certificate store and proxy settings, and libcurl where it is.

#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>

namespace
{
    std::wstring st_Wide( std::string const & text )
    {
        if ( text.empty() )
            return std::wstring();
        int const n = MultiByteToWideChar( CP_UTF8, 0, text.c_str(), static_cast< int >( text.size() ), NULL, 0 );
        std::wstring wide( n, L'\0' );
        MultiByteToWideChar( CP_UTF8, 0, text.c_str(), static_cast< int >( text.size() ), &wide[0], n );
        return wide;
    }

    // closes a WinHTTP handle when it goes out of scope
    struct st_HttpHandle
    {
        HINTERNET handle;
        explicit st_HttpHandle( HINTERNET h ): handle( h ){}
        ~st_HttpHandle(){ if ( handle ) WinHttpCloseHandle( handle ); }
        operator HINTERNET() const { return handle; }
    };
}

bool st_HttpsAvailable()
{
    return true;
}

void st_HttpsInit()
{
}

int st_HttpsRequest( std::string const & method, std::string const & host, int port,
                     std::string const & path, std::string const & contentType,
                     std::string const & requestBody, std::string & body, int maxlen, double budget )
{
    body.clear();
    if ( budget <= 0 || port <= 0 || port > 65535 )
        return -1;
    int const ms = static_cast< int >( budget * 1000 );

    st_HttpHandle session( WinHttpOpen( L"Retrocycles RCL", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0 ) );
    if ( !session )
        return -1;
    WinHttpSetTimeouts( session, ms, ms, ms, ms );

    st_HttpHandle connection( WinHttpConnect( session, st_Wide( host ).c_str(),
                                              static_cast< INTERNET_PORT >( port ), 0 ) );
    if ( !connection )
        return -1;

    st_HttpHandle request( WinHttpOpenRequest( connection, st_Wide( method ).c_str(), st_Wide( path ).c_str(), NULL,
                                               WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                               WINHTTP_FLAG_SECURE ) );
    if ( !request )
        return -1;

    std::wstring headers = L"Accept: application/json\r\n";
    if ( !contentType.empty() )
        headers += L"Content-Type: " + st_Wide( contentType ) + L"\r\n";
    DWORD const length = static_cast< DWORD >( requestBody.size() );
    if ( !WinHttpSendRequest( request, headers.c_str(), static_cast< DWORD >( -1L ),
                              length ? const_cast< char * >( requestBody.data() ) : WINHTTP_NO_REQUEST_DATA,
                              length, length, 0 ) ||
         !WinHttpReceiveResponse( request, NULL ) )
        return -1;

    DWORD status = 0, size = sizeof( status );
    if ( !WinHttpQueryHeaders( request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                               WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX ) )
        return -1;

    std::vector< char > chunk( 16384 );
    while ( static_cast< int >( body.size() ) < maxlen )
    {
        DWORD got = 0;
        if ( !WinHttpReadData( request, &chunk[0], static_cast< DWORD >( chunk.size() ), &got ) )
            return -1;
        if ( got == 0 )
            break;
        int const room = maxlen - static_cast< int >( body.size() );
        body.append( &chunk[0], std::min( static_cast< int >( got ), room ) );
    }
    return static_cast< int >( status );
}

#elif defined( HAVE_LIBCURL )

#include <curl/curl.h>

namespace
{
    struct st_CurlTarget
    {
        std::string * body;
        size_t maxlen;
    };

    size_t st_CurlWrite( char * data, size_t size, size_t count, void * user )
    {
        st_CurlTarget * const target = static_cast< st_CurlTarget * >( user );
        size_t const n = size * count;
        size_t const room = target->maxlen > target->body->size() ? target->maxlen - target->body->size() : 0;
        target->body->append( data, std::min( n, room ) );
        return n;
    }
}

bool st_HttpsAvailable()
{
    return true;
}

void st_HttpsInit()
{
    static bool done = false;
    if ( !done )
    {
        curl_global_init( CURL_GLOBAL_DEFAULT );
        done = true;
    }
}

int st_HttpsRequest( std::string const & method, std::string const & host, int port,
                     std::string const & path, std::string const & contentType,
                     std::string const & requestBody, std::string & body, int maxlen, double budget )
{
    body.clear();
    if ( budget <= 0 || port <= 0 || port > 65535 )
        return -1;

    CURL * curl = curl_easy_init();
    if ( !curl )
        return -1;

    std::ostringstream url;
    url << "https://" << host << ":" << port << path;
    std::string const urlText = url.str();
    st_CurlTarget target = { &body, static_cast< size_t >( maxlen ) };
    curl_slist * headers = curl_slist_append( NULL, "Accept: application/json" );
    if ( !contentType.empty() )
        headers = curl_slist_append( headers, ( "Content-Type: " + contentType ).c_str() );
    curl_easy_setopt( curl, CURLOPT_URL, urlText.c_str() );
    curl_easy_setopt( curl, CURLOPT_HTTPHEADER, headers );
    curl_easy_setopt( curl, CURLOPT_USERAGENT, "Retrocycles RCL" );
    curl_easy_setopt( curl, CURLOPT_FOLLOWLOCATION, 1L );
    curl_easy_setopt( curl, CURLOPT_MAXREDIRS, 3L );
    curl_easy_setopt( curl, CURLOPT_PROTOCOLS, static_cast< long >( CURLPROTO_HTTPS ) );
    curl_easy_setopt( curl, CURLOPT_NOSIGNAL, 1L );
    curl_easy_setopt( curl, CURLOPT_TIMEOUT_MS, static_cast< long >( budget * 1000 ) );
    curl_easy_setopt( curl, CURLOPT_WRITEFUNCTION, &st_CurlWrite );
    curl_easy_setopt( curl, CURLOPT_WRITEDATA, &target );
    if ( method != "GET" )
    {
        curl_easy_setopt( curl, CURLOPT_CUSTOMREQUEST, method.c_str() );
        curl_easy_setopt( curl, CURLOPT_POSTFIELDS, requestBody.data() );
        curl_easy_setopt( curl, CURLOPT_POSTFIELDSIZE, static_cast< long >( requestBody.size() ) );
    }

    long status = -1;
    if ( curl_easy_perform( curl ) == CURLE_OK )
        curl_easy_getinfo( curl, CURLINFO_RESPONSE_CODE, &status );
    else
        status = -1;

    curl_slist_free_all( headers );
    curl_easy_cleanup( curl );
    return static_cast< int >( status );
}

#else

bool st_HttpsAvailable()
{
    return false;
}

void st_HttpsInit()
{
}

int st_HttpsRequest( std::string const &, std::string const &, int, std::string const &,
                     std::string const &, std::string const &, std::string & body, int, double )
{
    body.clear();
    return -1;
}

#endif

int st_HttpsGet( std::string const & host, std::string const & path, std::string & body,
                 int maxlen, double budget )
{
    return st_HttpsRequest( "GET", host, 443, path, std::string(), std::string(), body, maxlen, budget );
}

namespace
{
    // "https://host[:port][/base]" or "http://..." taken apart; false for anything else
    struct st_Url
    {
        bool secure;
        std::string host;
        int port;
        std::string base;   // "" or "/something", never ending in '/'
    };

    bool st_ParseUrl( std::string const & url, st_Url & out )
    {
        std::string rest;
        if ( url.compare( 0, 8, "https://" ) == 0 )
        {
            out.secure = true;
            rest = url.substr( 8 );
        }
        else if ( url.compare( 0, 7, "http://" ) == 0 )
        {
            out.secure = false;
            rest = url.substr( 7 );
        }
        else
            return false;

        std::string::size_type const slash = rest.find( '/' );
        std::string authority = rest.substr( 0, slash );
        out.base = slash == std::string::npos ? std::string() : rest.substr( slash );
        while ( !out.base.empty() && out.base[ out.base.size() - 1 ] == '/' )
            out.base.erase( out.base.size() - 1 );

        // no user names, no query, no blanks, nothing odd in the host
        if ( authority.empty() || out.base.find_first_of( "?# \r\n" ) != std::string::npos )
            return false;
        out.port = out.secure ? 443 : 80;
        std::string::size_type const colon = authority.rfind( ':' );
        if ( colon != std::string::npos )
        {
            std::string const digits = authority.substr( colon + 1 );
            if ( digits.empty() || digits.size() > 5 ||
                 digits.find_first_not_of( "0123456789" ) != std::string::npos )
                return false;
            out.port = atoi( digits.c_str() );
            authority.erase( colon );
        }
        if ( out.port <= 0 || out.port > 65535 || authority.empty() )
            return false;
        for ( std::string::size_type i = 0; i < authority.size(); ++i )
        {
            char const c = authority[i];
            if ( !( ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' ) ||
                    c == '.' || c == '-' ) )
                return false;
        }
        out.host = authority;
        return true;
    }

    // the address of a host if it is this machine (127.x.x.x), else ""
    std::string st_LoopbackAddress( std::string const & host )
    {
        std::string const address = st_LookupHost( host );
        return address.compare( 0, 4, "127." ) == 0 ? address : std::string();
    }
}

bool st_HttpUrlAllowed( std::string const & url )
{
    st_Url parsed;
    if ( !st_ParseUrl( url, parsed ) )
        return false;
    return parsed.secure ? st_HttpsAvailable() : !st_LoopbackAddress( parsed.host ).empty();
}

int st_HttpRequest( std::string const & method, std::string const & url, std::string const & path,
                    std::string const & contentType, std::string const & requestBody,
                    std::string & body, int maxlen, double budget )
{
    body.clear();
    st_Url parsed;
    if ( !st_ParseUrl( url, parsed ) || path.empty() || path[0] != '/' ||
         path.find_first_of( " \r\n" ) != std::string::npos )
        return -1;

    if ( parsed.secure )
        return st_HttpsRequest( method, parsed.host, parsed.port, parsed.base + path, contentType,
                                requestBody, body, maxlen, budget );

    // Plain HTTP is spoken to this machine and to nothing else: the address
    // the name stands for is looked up once, has to be a loopback one, and is
    // what the request then goes to.
    std::string const address = st_LoopbackAddress( parsed.host );
    if ( address.empty() )
        return -1;
    std::ostringstream host, target;
    host << address << ":" << parsed.port;
    int const status = st_PlainHttpRequest( method, host.str(), parsed.base + path, contentType,
                                            requestBody, target, maxlen, budget, NULL );
    body = target.str();
    return status;
}
