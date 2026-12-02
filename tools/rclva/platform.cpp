// rclva-connect: the system layer. See platform.h.

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>
#else
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pwd.h>
#include <signal.h>
#include <spawn.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
extern char ** environ;
#endif

#include "platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <chrono>

namespace plat
{

#ifdef _WIN32
typedef SOCKET Socket;
static const Socket sn_none = INVALID_SOCKET;

static std::wstring Wide( std::string const & utf8 )
{
    if ( utf8.empty() )
        return std::wstring();
    int const n = MultiByteToWideChar( CP_UTF8, 0, utf8.c_str(), static_cast< int >( utf8.size() ), NULL, 0 );
    if ( n <= 0 )
        return std::wstring();
    std::wstring wide( static_cast< size_t >( n ), L' ' );
    MultiByteToWideChar( CP_UTF8, 0, utf8.c_str(), static_cast< int >( utf8.size() ), &wide[0], n );
    return wide;
}

static std::string Narrow( std::wstring const & wide )
{
    if ( wide.empty() )
        return std::string();
    int const n = WideCharToMultiByte( CP_UTF8, 0, wide.c_str(), static_cast< int >( wide.size() ), NULL, 0, NULL, NULL );
    if ( n <= 0 )
        return std::string();
    std::string utf8( static_cast< size_t >( n ), ' ' );
    WideCharToMultiByte( CP_UTF8, 0, wide.c_str(), static_cast< int >( wide.size() ), &utf8[0], n, NULL, NULL );
    return utf8;
}

static volatile LONG sn_interrupted = 0;

static BOOL WINAPI OnConsoleEvent( DWORD )
{
    InterlockedExchange( &sn_interrupted, 1 );
    return TRUE;
}
#else
typedef int Socket;
static const Socket sn_none = -1;

static volatile sig_atomic_t sn_interrupted = 0;

static void OnSignal( int )
{
    sn_interrupted = 1;
}
#endif

bool Start()
{
#ifdef _WIN32
    WSADATA data;
    if ( WSAStartup( MAKEWORD( 2, 2 ), &data ) != 0 )
        return false;
    SetConsoleCtrlHandler( &OnConsoleEvent, TRUE );
    SetConsoleOutputCP( CP_UTF8 );
#else
    signal( SIGINT, &OnSignal );
    signal( SIGTERM, &OnSignal );
    signal( SIGPIPE, SIG_IGN );
#endif
    return true;
}

bool Interrupted()
{
    return sn_interrupted != 0;
}

void Line( std::string const & text )
{
    fputs( text.c_str(), stdout );
    fputc( '\n', stdout );
    fflush( stdout );
}

bool EnvSet( char const * name )
{
    char const * const value = getenv( name );
    return value && *value;
}

// The caller has checked the address: https (or http to this computer) and
// plain characters only. It goes to the system as a document to open, not
// through a shell.
bool OpenUrl( std::string const & url )
{
#ifdef _WIN32
    std::wstring const wide = Wide( url );
    if ( wide.empty() )
        return false;
    HINSTANCE const answer = ShellExecuteW( NULL, L"open", wide.c_str(), NULL, NULL, SW_SHOWNORMAL );
    return reinterpret_cast< INT_PTR >( answer ) > 32;
#else
    (void)url;
    return false;   // not for this system yet: the address is printed for the player
#endif
}

// ---------------------------------------------------------------------------
// addresses
// ---------------------------------------------------------------------------

std::string Address::Text() const
{
    char text[32];
    snprintf( text, sizeof( text ), "%u.%u.%u.%u:%u", static_cast< unsigned >( ip >> 24 ),
              static_cast< unsigned >( ( ip >> 16 ) & 255 ), static_cast< unsigned >( ( ip >> 8 ) & 255 ),
              static_cast< unsigned >( ip & 255 ), static_cast< unsigned >( port ) );
    return text;
}

bool Resolve( std::string const & text, int defaultPort, Address & out )
{
    std::string host = text;
    int port = defaultPort;
    std::string::size_type const colon = text.rfind( ':' );
    if ( colon != std::string::npos )
    {
        std::string const digits = text.substr( colon + 1 );
        if ( digits.empty() || digits.size() > 5 || digits.find_first_not_of( "0123456789" ) != std::string::npos )
            return false;
        port = atoi( digits.c_str() );
        host = text.substr( 0, colon );
    }
    if ( host.empty() || port <= 0 || port > 65535 )
        return false;

    addrinfo hints;
    memset( &hints, 0, sizeof( hints ) );
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo * found = NULL;
    if ( getaddrinfo( host.c_str(), NULL, &hints, &found ) != 0 || !found )
        return false;
    out.ip = ntohl( reinterpret_cast< sockaddr_in const * >( found->ai_addr )->sin_addr.s_addr );
    out.port = static_cast< uint16_t >( port );
    freeaddrinfo( found );
    return true;
}

// ---------------------------------------------------------------------------
// UDP
// ---------------------------------------------------------------------------

Udp::Udp(): handle_( static_cast< intptr_t >( sn_none ) )
{
}

Udp::~Udp()
{
    Close();
}

bool Udp::IsOpen() const
{
    return static_cast< Socket >( handle_ ) != sn_none;
}

void Udp::Close()
{
    if ( !IsOpen() )
        return;
#ifdef _WIN32
    closesocket( static_cast< Socket >( handle_ ) );
#else
    close( static_cast< Socket >( handle_ ) );
#endif
    handle_ = static_cast< intptr_t >( sn_none );
}

bool Udp::Open( uint32_t ip, uint16_t port )
{
    Close();
    Socket const s = socket( AF_INET, SOCK_DGRAM, IPPROTO_UDP );
    if ( s == sn_none )
        return false;

    sockaddr_in address;
    memset( &address, 0, sizeof( address ) );
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl( ip );
    address.sin_port = htons( port );
    bool ok = bind( s, reinterpret_cast< sockaddr * >( &address ), sizeof( address ) ) == 0;
#ifdef _WIN32
    unsigned long nonblocking = 1;
    ok = ok && ioctlsocket( s, FIONBIO, &nonblocking ) == 0;
    // Windows reports an ICMP "port unreachable" for an earlier send as an
    // error on the next receive, which would look like the socket failing
    // each time the other end is not up yet. Turn that off.
    BOOL report = FALSE;
    DWORD ignored = 0;
    WSAIoctl( s, _WSAIOW( IOC_VENDOR, 12 ), &report, sizeof( report ), NULL, 0, &ignored, NULL, NULL );
#else
    ok = ok && fcntl( s, F_SETFL, fcntl( s, F_GETFL, 0 ) | O_NONBLOCK ) == 0;
#endif
    if ( !ok )
    {
#ifdef _WIN32
        closesocket( s );
#else
        close( s );
#endif
        return false;
    }
    handle_ = static_cast< intptr_t >( s );
    return true;
}

Address Udp::Local() const
{
    Address out;
    if ( !IsOpen() )
        return out;
    sockaddr_in address;
    memset( &address, 0, sizeof( address ) );
#ifdef _WIN32
    int len = sizeof( address );
#else
    socklen_t len = sizeof( address );
#endif
    if ( getsockname( static_cast< Socket >( handle_ ), reinterpret_cast< sockaddr * >( &address ), &len ) == 0 )
    {
        out.ip = ntohl( address.sin_addr.s_addr );
        out.port = ntohs( address.sin_port );
    }
    return out;
}

bool Udp::Send( Address const & to, const unsigned char * data, size_t len )
{
    if ( !IsOpen() || len > 65507 )
        return false;
    sockaddr_in address;
    memset( &address, 0, sizeof( address ) );
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl( to.ip );
    address.sin_port = htons( to.port );
    return sendto( static_cast< Socket >( handle_ ), reinterpret_cast< const char * >( data ),
                   static_cast< int >( len ), 0, reinterpret_cast< sockaddr * >( &address ),
                   sizeof( address ) ) == static_cast< int >( len );
}

int Udp::Receive( Address & from, unsigned char * data, size_t room )
{
    if ( !IsOpen() )
        return -1;
    sockaddr_in address;
    memset( &address, 0, sizeof( address ) );
#ifdef _WIN32
    int len = sizeof( address );
#else
    socklen_t len = sizeof( address );
#endif
    int const got = static_cast< int >( recvfrom( static_cast< Socket >( handle_ ), reinterpret_cast< char * >( data ),
                                                  static_cast< int >( room ), 0,
                                                  reinterpret_cast< sockaddr * >( &address ), &len ) );
    if ( got < 0 )
        return -1;
    from.ip = ntohl( address.sin_addr.s_addr );
    from.port = ntohs( address.sin_port );
    return got;
}

void Wait( std::vector< Udp * > const & sockets, int milliseconds )
{
    fd_set readable;
    FD_ZERO( &readable );
    int highest = -1;
    int count = 0;
    for ( size_t i = 0; i < sockets.size(); ++i )
    {
        if ( !sockets[i] || !sockets[i]->IsOpen() || count >= FD_SETSIZE - 1 )
            continue;
        Socket const s = static_cast< Socket >( sockets[i]->Handle() );
        FD_SET( s, &readable );
        ++count;
#ifndef _WIN32
        if ( s > highest )
            highest = s;
#endif
    }
    timeval timeout;
    timeout.tv_sec = milliseconds / 1000;
    timeout.tv_usec = ( milliseconds % 1000 ) * 1000;
    if ( count == 0 )
    {
#ifdef _WIN32
        Sleep( static_cast< DWORD >( milliseconds ) );
#else
        select( 0, NULL, NULL, NULL, &timeout );
#endif
        return;
    }
    select( highest + 1, &readable, NULL, NULL, &timeout );
}

// ---------------------------------------------------------------------------
// time
// ---------------------------------------------------------------------------

double Now()
{
    return std::chrono::duration< double >( std::chrono::steady_clock::now().time_since_epoch() ).count();
}

int64_t UnixTime()
{
    return static_cast< int64_t >( time( NULL ) );
}

std::string Date( int64_t unixTime )
{
    time_t const t = static_cast< time_t >( unixTime );
    struct tm parts;
#ifdef _WIN32
    if ( gmtime_s( &parts, &t ) != 0 )
        return std::string();
#else
    if ( !gmtime_r( &t, &parts ) )
        return std::string();
#endif
    char text[32];
    snprintf( text, sizeof( text ), "%04d-%02d-%02d", parts.tm_year + 1900, parts.tm_mon + 1, parts.tm_mday );
    return text;
}

// ---------------------------------------------------------------------------
// files and folders
// ---------------------------------------------------------------------------

std::string DataDir()
{
#ifdef _WIN32
    wchar_t path[MAX_PATH];
    if ( SHGetFolderPathW( NULL, CSIDL_APPDATA | CSIDL_FLAG_CREATE, NULL, SHGFP_TYPE_CURRENT, path ) != S_OK )
        return std::string();
    return Narrow( path ) + "\\RCLVA";
#else
    char const * home = getenv( "HOME" );
    if ( !home || !*home )
    {
        passwd const * const entry = getpwuid( getuid() );
        home = entry ? entry->pw_dir : NULL;
    }
    return home ? std::string( home ) + "/.rclva" : std::string();
#endif
}

bool FileExists( std::string const & path )
{
#ifdef _WIN32
    DWORD const attributes = GetFileAttributesW( Wide( path ).c_str() );
    return attributes != INVALID_FILE_ATTRIBUTES;
#else
    struct stat info;
    return stat( path.c_str(), &info ) == 0;
#endif
}

void RemoveFile( std::string const & path )
{
#ifdef _WIN32
    DeleteFileW( Wide( path ).c_str() );
#else
    unlink( path.c_str() );
#endif
}

std::vector< std::string > Arguments( int argc, char ** argv )
{
    std::vector< std::string > out;
#ifdef _WIN32
    // the wide command line: what main() is handed has been through the code page
    (void)argc;
    (void)argv;
    int count = 0;
    wchar_t ** const wide = CommandLineToArgvW( GetCommandLineW(), &count );
    if ( wide )
    {
        for ( int i = 1; i < count; ++i )
            out.push_back( Narrow( wide[i] ) );
        LocalFree( wide );
    }
#else
    for ( int i = 1; i < argc; ++i )
        out.push_back( argv[i] );
#endif
    return out;
}

bool MakeDir( std::string const & path )
{
    if ( path.empty() )
        return false;
    // each part in turn, so the folders above are made as well
    for ( std::string::size_type at = 1; at <= path.size(); ++at )
    {
        if ( at != path.size() && path[at] != '/' && path[at] != '\\' )
            continue;
        std::string const part = path.substr( 0, at );
        if ( part.empty() || part[ part.size() - 1 ] == ':' )
            continue;
#ifdef _WIN32
        CreateDirectoryW( Wide( part ).c_str(), NULL );
#else
        mkdir( part.c_str(), 0700 );
#endif
    }
    return FileExists( path );
}

std::string ProgramDir()
{
    std::string path;
#ifdef _WIN32
    std::vector< wchar_t > buffer( 32768 );
    DWORD const n = GetModuleFileNameW( NULL, &buffer[0], static_cast< DWORD >( buffer.size() ) );
    if ( n > 0 && n < buffer.size() )
        path = Narrow( std::wstring( &buffer[0], n ) );
#elif defined( __APPLE__ )
    std::vector< char > buffer( 4096 );
    uint32_t size = static_cast< uint32_t >( buffer.size() );
    if ( _NSGetExecutablePath( &buffer[0], &size ) == 0 )
        path = &buffer[0];
#else
    std::vector< char > buffer( 4096 );
    ssize_t const n = readlink( "/proc/self/exe", &buffer[0], buffer.size() - 1 );
    if ( n > 0 )
        path.assign( &buffer[0], static_cast< size_t >( n ) );
#endif
    std::string::size_type const slash = path.find_last_of( "/\\" );
    return slash == std::string::npos ? std::string() : path.substr( 0, slash + 1 );
}

// ---------------------------------------------------------------------------
// starting a program
// ---------------------------------------------------------------------------

#ifdef _WIN32
// one argument as the Windows C runtime will read it back
static std::wstring Quoted( std::wstring const & argument )
{
    if ( !argument.empty() && argument.find_first_of( L" \t\"" ) == std::wstring::npos )
        return argument;
    // backslashes count double only before a quote, and before the closing one
    std::wstring out = L"\"";
    for ( size_t i = 0;; ++i )
    {
        size_t slashes = 0;
        while ( i < argument.size() && argument[i] == L'\\' )
        {
            ++i;
            ++slashes;
        }
        if ( i == argument.size() )
        {
            out.append( slashes * 2, L'\\' );
            break;
        }
        if ( argument[i] == L'"' )
        {
            out.append( slashes * 2 + 1, L'\\' );
            out += L'"';
        }
        else
        {
            out.append( slashes, L'\\' );
            out += argument[i];
        }
    }
    out += L'"';
    return out;
}
#endif

bool Launch( std::string const & program, std::vector< std::string > const & arguments, Process & out )
{
    std::string::size_type const slash = program.find_last_of( "/\\" );
    std::string const folder = slash == std::string::npos ? std::string() : program.substr( 0, slash );
#ifdef _WIN32
    std::wstring command = Quoted( Wide( program ) );
    for ( size_t i = 0; i < arguments.size(); ++i )
        command += L" " + Quoted( Wide( arguments[i] ) );
    std::vector< wchar_t > mutableCommand( command.begin(), command.end() );
    mutableCommand.push_back( 0 );

    STARTUPINFOW startup;
    memset( &startup, 0, sizeof( startup ) );
    startup.cb = sizeof( startup );
    PROCESS_INFORMATION info;
    memset( &info, 0, sizeof( info ) );
    std::wstring const wideFolder = Wide( folder );
    if ( !CreateProcessW( Wide( program ).c_str(), &mutableCommand[0], NULL, NULL, FALSE, 0, NULL,
                          wideFolder.empty() ? NULL : wideFolder.c_str(), &startup, &info ) )
        return false;
    CloseHandle( info.hThread );
    out.handle = reinterpret_cast< intptr_t >( info.hProcess );
    return true;
#else
    std::vector< char * > argv;
    argv.push_back( const_cast< char * >( program.c_str() ) );
    for ( size_t i = 0; i < arguments.size(); ++i )
        argv.push_back( const_cast< char * >( arguments[i].c_str() ) );
    argv.push_back( NULL );
    pid_t pid = 0;
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init( &actions );
    // (the folder is not changed here: posix_spawn has no portable way to; a
    // game that needs its own folder is given it by a wrapper script)
    (void)folder;
    int const result = posix_spawn( &pid, program.c_str(), &actions, NULL, &argv[0], environ );
    posix_spawn_file_actions_destroy( &actions );
    if ( result != 0 )
        return false;
    out.handle = static_cast< intptr_t >( pid );
    return true;
#endif
}

bool Running( Process const & process )
{
    if ( !process.handle )
        return false;
#ifdef _WIN32
    return WaitForSingleObject( reinterpret_cast< HANDLE >( process.handle ), 0 ) == WAIT_TIMEOUT;
#else
    int status = 0;
    return waitpid( static_cast< pid_t >( process.handle ), &status, WNOHANG ) == 0;
#endif
}

// ---------------------------------------------------------------------------
// who holds a local port
// ---------------------------------------------------------------------------

#ifdef _WIN32
// the user a token belongs to; empty on any failure
static std::vector< unsigned char > UserOfToken( HANDLE token )
{
    std::vector< unsigned char > out;
    DWORD size = 0;
    GetTokenInformation( token, TokenUser, NULL, 0, &size );
    if ( size == 0 || size > 4096 )
        return out;
    std::vector< unsigned char > buffer( size );
    if ( !GetTokenInformation( token, TokenUser, &buffer[0], size, &size ) )
        return out;
    PSID const sid = reinterpret_cast< TOKEN_USER * >( &buffer[0] )->User.Sid;
    if ( !IsValidSid( sid ) )
        return out;
    DWORD const length = GetLengthSid( sid );
    out.assign( reinterpret_cast< unsigned char * >( sid ), reinterpret_cast< unsigned char * >( sid ) + length );
    return out;
}

static bool SameUserAsThis( unsigned long pid )
{
    HANDLE mine = NULL;
    if ( !OpenProcessToken( GetCurrentProcess(), TOKEN_QUERY, &mine ) )
        return false;
    std::vector< unsigned char > const me = UserOfToken( mine );
    CloseHandle( mine );

    HANDLE const process = OpenProcess( PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast< DWORD >( pid ) );
    if ( !process )
        return false;       // another user's, or gone: not ours either way
    HANDLE theirs = NULL;
    bool same = false;
    if ( OpenProcessToken( process, TOKEN_QUERY, &theirs ) )
    {
        std::vector< unsigned char > const them = UserOfToken( theirs );
        same = !me.empty() && me == them;
        CloseHandle( theirs );
    }
    CloseHandle( process );
    return same;
}
#endif

bool CanNameOwners()
{
#if defined( _WIN32 ) || defined( __linux__ )
    return true;
#else
    return false;
#endif
}

Owner OwnerOfUdpPort( uint16_t port )
{
    Owner owner;
#ifdef _WIN32
    ULONG size = 0;
    GetExtendedUdpTable( NULL, &size, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0 );
    if ( size == 0 || size > ( 16u << 20 ) )
        return owner;
    std::vector< unsigned char > buffer( size + 4096 );
    size = static_cast< ULONG >( buffer.size() );
    if ( GetExtendedUdpTable( &buffer[0], &size, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0 ) != NO_ERROR )
        return owner;
    MIB_UDPTABLE_OWNER_PID const * const table = reinterpret_cast< MIB_UDPTABLE_OWNER_PID const * >( &buffer[0] );
    bool found = false;
    DWORD pid = 0;
    for ( DWORD i = 0; i < table->dwNumEntries; ++i )
    {
        MIB_UDPROW_OWNER_PID const & row = table->table[i];
        if ( ntohs( static_cast< u_short >( row.dwLocalPort ) ) != port )
            continue;
        // bound to every address, or to a loopback one: it can send from 127.0.0.1
        uint32_t const address = ntohl( row.dwLocalAddr );
        if ( address != 0 && ( address >> 24 ) != 127 )
            continue;
        if ( found && row.dwOwningPid != pid )
            return owner;   // two holders: nobody is named
        found = true;
        pid = row.dwOwningPid;
    }
    if ( !found || pid == 0 )
        return owner;
    owner.known = true;
    owner.pid = pid;
    owner.sameUser = SameUserAsThis( pid );
#elif defined( __linux__ )
    // /proc/net/udp: "sl local_address rem_address st tx_queue rx_queue tr tm->when retrnsmt uid timeout inode ..."
    FILE * const file = fopen( "/proc/net/udp", "r" );
    if ( !file )
        return owner;
    char line[512];
    bool found = false, clash = false;
    unsigned long uid = 0, inode = 0;
    while ( fgets( line, sizeof( line ), file ) )
    {
        unsigned int address = 0, localPort = 0;
        unsigned long rowUid = 0, rowInode = 0;
        if ( sscanf( line, " %*d: %8X:%4X %*s %*s %*s %*s %*s %*s %*s %lu %*s %lu", &address, &localPort, &rowUid, &rowInode ) != 4 )
            continue;
        if ( localPort != port )
            continue;
        uint32_t const host = ntohl( address );
        if ( host != 0 && ( host >> 24 ) != 127 )
            continue;
        if ( found && rowInode != inode )
            clash = true;
        found = true;
        uid = rowUid;
        inode = rowInode;
    }
    fclose( file );
    if ( !found || clash )
        return owner;
    owner.sameUser = uid == static_cast< unsigned long >( getuid() );
    // which process: the one that has this socket open (only this user's can be looked into)
    char wanted[64];
    snprintf( wanted, sizeof( wanted ), "socket:[%lu]", inode );
    DIR * const proc = opendir( "/proc" );
    if ( !proc )
        return owner;
    unsigned long pid = 0;
    int holders = 0;
    for ( dirent * entry = readdir( proc ); entry; entry = readdir( proc ) )
    {
        char * end = NULL;
        unsigned long const candidate = strtoul( entry->d_name, &end, 10 );
        if ( candidate == 0 || !end || *end )
            continue;
        char path[64];
        snprintf( path, sizeof( path ), "/proc/%lu/fd", candidate );
        DIR * const fds = opendir( path );
        if ( !fds )
            continue;
        bool has = false;
        for ( dirent * fd = readdir( fds ); fd && !has; fd = readdir( fds ) )
        {
            char link[96], target[96];
            snprintf( link, sizeof( link ), "/proc/%lu/fd/%s", candidate, fd->d_name );
            ssize_t const n = readlink( link, target, sizeof( target ) - 1 );
            if ( n > 0 )
            {
                target[n] = 0;
                has = strcmp( target, wanted ) == 0;
            }
        }
        closedir( fds );
        if ( has )
        {
            pid = candidate;
            ++holders;
        }
    }
    closedir( proc );
    // a socket shared by several processes (inherited) names nobody for sure
    if ( holders == 1 )
    {
        owner.known = true;
        owner.pid = pid;
    }
#else
    // not written for this system yet: nobody can be named, so nobody is served
    (void)port;
#endif
    return owner;
}

bool IsOrDescendsFrom( unsigned long pid, Process const & ancestor )
{
    if ( !ancestor.handle || pid == 0 )
        return false;
#ifdef _WIN32
    DWORD const wanted = GetProcessId( reinterpret_cast< HANDLE >( ancestor.handle ) );
    if ( wanted == 0 )
        return false;
    if ( pid == wanted )
        return true;
    HANDLE const snapshot = CreateToolhelp32Snapshot( TH32CS_SNAPPROCESS, 0 );
    if ( snapshot == INVALID_HANDLE_VALUE )
        return false;
    std::vector< std::pair< DWORD, DWORD > > parents;
    PROCESSENTRY32W entry;
    entry.dwSize = sizeof( entry );
    if ( Process32FirstW( snapshot, &entry ) )
        do
            parents.push_back( std::make_pair( entry.th32ProcessID, entry.th32ParentProcessID ) );
        while ( Process32NextW( snapshot, &entry ) );
    CloseHandle( snapshot );
    DWORD at = static_cast< DWORD >( pid );
    for ( int steps = 0; steps < 16; ++steps )
    {
        DWORD parent = 0;
        for ( size_t i = 0; i < parents.size(); ++i )
            if ( parents[i].first == at )
                parent = parents[i].second;
        if ( parent == 0 )
            return false;
        if ( parent == wanted )
            return true;
        at = parent;
    }
    return false;
#else
    unsigned long const wanted = static_cast< unsigned long >( ancestor.handle );
    unsigned long at = pid;
    for ( int steps = 0; steps < 16; ++steps )
    {
        if ( at == wanted )
            return true;
        char path[64];
        snprintf( path, sizeof( path ), "/proc/%lu/stat", at );
        FILE * const file = fopen( path, "r" );
        if ( !file )
            return false;
        char text[512];
        size_t const n = fread( text, 1, sizeof( text ) - 1, file );
        fclose( file );
        text[n] = 0;
        // "pid (name) state ppid ...": the name can hold anything, so from the last ')'
        char const * const close = strrchr( text, ')' );
        unsigned long parent = 0;
        if ( !close || sscanf( close + 1, " %*c %lu", &parent ) != 1 || parent <= 1 )
            return false;
        at = parent;
    }
    return false;
#endif
}

void Forget( Process & process )
{
#ifdef _WIN32
    if ( process.handle )
        CloseHandle( reinterpret_cast< HANDLE >( process.handle ) );
#endif
    process.handle = 0;
}

} // namespace plat
