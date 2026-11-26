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

#include "tHttp.h"

#include <ostream>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#ifdef _WIN32
#include <winsock.h>
typedef SOCKET st_HttpSocket;
typedef int st_HttpLength;
#else
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <netdb.h>
#include <unistd.h>
#include <fcntl.h>
typedef int st_HttpSocket;
typedef socklen_t st_HttpLength;
#endif

namespace
{
    // tSysTimeFloat() only moves when the main loop advances a frame, which
    // does not happen while a request blocks; budgets need a real clock.
    double st_HttpTime()
    {
        return std::chrono::duration< double >(
                   std::chrono::steady_clock::now().time_since_epoch() ).count();
    }

    void st_HttpClose( st_HttpSocket s )
    {
#ifdef _WIN32
        closesocket( s );
#else
        close( s );
#endif
    }

    // wait until the socket is readable/writable, has failed, time is up or
    // the idle callback gives up. With a callback, the wait is cut into short
    // slices so the caller can draw a frame and read input in between.
    bool st_HttpWait( st_HttpSocket s, bool write, double deadline, tHttpIdle * idle )
    {
        while ( true )
        {
            double left = deadline - st_HttpTime();
            if ( left <= 0 )
                return false;
            if ( idle && left > .02 )
                left = .02;

            fd_set ready, failed;
            FD_ZERO( &ready );
            FD_SET( s, &ready );
            failed = ready;
            timeval timeout;
            timeout.tv_sec = static_cast< long >( left );
            timeout.tv_usec = static_cast< long >( ( left - timeout.tv_sec ) * 1000000 );
            int const selected = select( static_cast< int >( s ) + 1, write ? NULL : &ready,
                                         write ? &ready : NULL, &failed, &timeout );
            if ( selected != 0 )
                return selected > 0;
            if ( idle && !(*idle)() )
                return false;
        }
    }

    void st_HttpStartup()
    {
#ifdef _WIN32
        static bool started = false;
        if ( !started )
        {
            WSADATA data;
            WSAStartup( MAKEWORD( 1, 1 ), &data );
            started = true;
        }
#endif
    }

    // This is also called from threads of its own (the sign-in check at
    // startup, the main menu's server lookups), so the lookup must not share
    // a buffer with other callers.
    bool st_HttpLookup( std::string const & host, in_addr & found )
    {
#ifdef _WIN32
        // Winsock keeps gethostbyname's answer per thread
        hostent const * entry = gethostbyname( host.c_str() );
        if ( !entry || entry->h_addrtype != AF_INET || !entry->h_addr_list[0] )
            return false;
        memcpy( &found, entry->h_addr_list[0], sizeof( found ) );
#else
        addrinfo hints;
        memset( &hints, 0, sizeof( hints ) );
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        addrinfo * answer = NULL;
        if ( getaddrinfo( host.c_str(), NULL, &hints, &answer ) != 0 || !answer )
            return false;
        found = reinterpret_cast< sockaddr_in const * >( answer->ai_addr )->sin_addr;
        freeaddrinfo( answer );
#endif
        return true;
    }
}

std::string st_LookupHost( std::string const & host )
{
    st_HttpStartup();

    in_addr found;
    if ( host.empty() || !st_HttpLookup( host, found ) )
        return std::string();

    unsigned char const * const b = reinterpret_cast< unsigned char const * >( &found );
    char dotted[ 16 ];
    snprintf( dotted, sizeof( dotted ), "%u.%u.%u.%u", b[0], b[1], b[2], b[3] );
    return dotted;
}

int st_PlainHttpGet( std::string host, std::string const & path, std::ostream & target, int maxlen,
                 double budget, tHttpIdle * idle )
{
    return st_PlainHttpRequest( "GET", host, path, std::string(), std::string(), target, maxlen,
                                budget, idle );
}

int st_PlainHttpRequest( std::string const & method, std::string host, std::string const & path,
                         std::string const & contentType, std::string const & requestBody,
                         std::ostream & target, int maxlen, double budget, tHttpIdle * idle )
{
    if ( budget <= 0 )
        return -1;

    // nothing but a plain method name, a path and a host go into the request
    for ( std::string::size_type i = 0; i < method.size(); ++i )
        if ( method[i] < 'A' || method[i] > 'Z' )
            return -1;
    if ( method.empty() || path.find_first_of( "\r\n" ) != std::string::npos ||
         host.find_first_of( "\r\n" ) != std::string::npos ||
         contentType.find_first_of( "\r\n" ) != std::string::npos )
        return -1;
    // (a GET is sent as it always was; what is new is held to more)
    if ( method != "GET" && ( path.empty() || path[0] != '/' ||
                              path.find( ' ' ) != std::string::npos ||
                              host.find_first_of( " /" ) != std::string::npos ) )
        return -1;

    st_HttpStartup();

    // what the request names as its host: with the port, if one was given
    std::string const hostHeader = host;

    int port = 80;
    std::string::size_type const colon = host.find( ':' );
    if ( colon != std::string::npos )
    {
        port = atoi( host.c_str() + colon + 1 );
        host.erase( colon );
    }

    sockaddr_in address;
    memset( &address, 0, sizeof( address ) );
    address.sin_family = AF_INET;
    address.sin_port = htons( static_cast< unsigned short >( port ) );
    if ( !st_HttpLookup( host, address.sin_addr ) )
        return -1;

    st_HttpSocket s = socket( AF_INET, SOCK_STREAM, 0 );
#ifdef _WIN32
    if ( s == INVALID_SOCKET )
        return -1;
    unsigned long nonblocking = 1;
    ioctlsocket( s, FIONBIO, &nonblocking );
#else
    if ( s < 0 )
        return -1;
    fcntl( s, F_SETFL, fcntl( s, F_GETFL, 0 ) | O_NONBLOCK );
#endif

    double const deadline = st_HttpTime() + budget;
    connect( s, reinterpret_cast< sockaddr * >( &address ), sizeof( address ) );

    int error = 0;
    st_HttpLength errorLength = sizeof( error );
    if ( !st_HttpWait( s, true, deadline, idle ) ||
         getsockopt( s, SOL_SOCKET, SO_ERROR, reinterpret_cast< char * >( &error ), &errorLength ) != 0 ||
         error != 0 )
    {
        st_HttpClose( s );
        return -1;
    }

    std::string request = method + " " + path + " HTTP/1.0\r\nHost: " + hostHeader +
        "\r\nUser-Agent: armagetronad-rcl\r\nAccept: */*\r\nConnection: close\r\n";
    if ( method != "GET" )
    {
        char length[32];
        snprintf( length, sizeof( length ), "%lu", static_cast< unsigned long >( requestBody.size() ) );
        if ( !contentType.empty() )
            request += "Content-Type: " + contentType + "\r\n";
        request += std::string( "Content-Length: " ) + length + "\r\n";
    }
    request += "\r\n";
    if ( method != "GET" )
        request += requestBody;
    std::string::size_type sent = 0;
    while ( sent < request.size() )
    {
        int const count = st_HttpWait( s, true, deadline, idle )
            ? send( s, request.data() + sent, static_cast< int >( request.size() - sent ), 0 )
            : -1;
        if ( count <= 0 )
        {
            st_HttpClose( s );
            return -1;
        }
        sent += count;
    }

    std::string response;
    std::string::size_type const cap = static_cast< std::string::size_type >( maxlen > 0 ? maxlen : 0 ) + 16384;
    char buffer[2048];
    bool closed = false;    // the server ended the transfer itself
    while ( response.size() < cap && st_HttpWait( s, false, deadline, idle ) )
    {
        int const count = recv( s, buffer, sizeof( buffer ), 0 );
        if ( count <= 0 )
        {
            closed = ( count == 0 );
            break;
        }
        response.append( buffer, count );
    }
    st_HttpClose( s );

    // "HTTP/1.1 200 OK", headers, blank line, body
    std::string::size_type const space = response.find( ' ' );
    std::string::size_type body = response.find( "\r\n\r\n" );
    if ( response.compare( 0, 5, "HTTP/" ) != 0 || space == std::string::npos ||
         body == std::string::npos || space > body )
        return -1;
    body += 4;

    // A transfer that was cut short (time up, connection lost, more than is
    // taken) is not the resource: half a map, once saved, is found in the
    // cache for ever after. It is whole when it has the length the server
    // named, or, where it named none, when the server ended it itself.
    {
        std::string head = response.substr( 0, body );
        for ( std::string::size_type i = 0; i < head.size(); ++i )
            head[i] = static_cast< char >( tolower( static_cast< unsigned char >( head[i] ) ) );
        std::string const name = "\r\ncontent-length:";
        std::string::size_type const at = head.find( name );
        if ( at != std::string::npos )
        {
            long const named = atol( head.c_str() + at + name.size() );
            if ( named < 0 || response.size() - body < static_cast< std::string::size_type >( named ) )
                return -1;
        }
        else if ( !closed )
            return -1;
    }

    std::string::size_type length = response.size() - body;
    if ( maxlen < 0 )
        maxlen = 0;
    if ( length > static_cast< std::string::size_type >( maxlen ) )
        length = maxlen;
    target.write( response.data() + body, length );
    return atoi( response.c_str() + space + 1 );
}
