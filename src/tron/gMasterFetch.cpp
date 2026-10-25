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

#include "gMasterFetch.h"

#include "nNetwork.h"
#include "nServerInfo.h"
#include "tConfiguration.h"
#include "tDirectories.h"
#include "tRecorder.h"
#include "tSysTime.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#include <sys/stat.h>

#ifndef DEDICATED
#include "rSDL.h"
#ifdef WIN32
#include <windows.h>
#else
#include <signal.h>
#include <spawn.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef MACOSX
#include <mach-o/dyld.h>
#endif
extern char ** environ;
#endif
#endif

namespace
{
    // the list as the game reads it, and the one a fetch writes
    char const * const sg_listName = "frommaster.srv";
    char const * const sg_fetchName = "frommaster-fetch.srv";
    char const * const sg_fetchSuffix = "-fetch";

    // The copy writes the list it starts from with this line after it; a
    // list the master servers gave is saved without it. (Reading a list
    // stops at the first line that does not begin a server.)
    char const * const sg_pendingMark = "RclFetchPending";

    // the command line options the copy is given: where the game's files are
    std::vector< std::string > sg_childArguments;

    bool ReadFile( char const * name, std::string & into )
    {
        std::ifstream in;
        if ( !tDirectories::Var().Open( in, name ) )
            return false;
        std::ostringstream all;
        all << in.rdbuf();
        into = all.str();
        return true;
    }

    bool WriteFile( char const * name, std::string const & text )
    {
        std::ofstream out;
        if ( !tDirectories::Var().Open( out, name, std::ios::out | std::ios::binary ) )
            return false;
        out << text;
        out.close();
        return !out.fail();
    }

    bool Pending( std::string const & list )
    {
        return list.find( sg_pendingMark ) != std::string::npos;
    }

    // the most the copy runs, in quarter seconds
    int const sg_childQuarters = 20 * 4;

#ifndef DEDICATED
    long sg_parent = 0;

    // whether the game that started the copy is still there
    bool ParentThere()
    {
        if ( sg_parent <= 0 )
            return true;
#ifdef WIN32
        static HANDLE parent = OpenProcess( SYNCHRONIZE, FALSE, DWORD( sg_parent ) );
        return !parent || WaitForSingleObject( parent, 0 ) != WAIT_OBJECT_0;
#else
        return getppid() == pid_t( sg_parent );
#endif
    }

    // The copy's watch: it ends, there and then and saving nothing, when the
    // game that started it has gone or its time is up.
    int Watchdog( void * )
    {
        for ( int quarter = 0; quarter < sg_childQuarters; ++quarter )
        {
            SDL_Delay( 250 );
            if ( !ParentThere() )
                std::_Exit( 4 );
        }
        std::_Exit( 5 );
        return 0;
    }
#endif
}

int gMasterFetch::RunChild( long parent )
{
#ifndef DEDICATED
    sg_parent = parent;
    SDL_CreateThread( &Watchdog, NULL );
#else
    (void)parent;
#endif
#if !defined( WIN32 ) && !defined( DEDICATED )
    // the game's hang-up handler saves the configuration; the copy saves nothing
    signal( SIGHUP, SIG_DFL );
    // and it gives way: the game's nice is passed on (Windows starts it below normal)
    setpriority( PRIO_PROCESS, 0, 10 );
#endif
    // nothing of the profile is written but the list: the console is not logged
    {
        std::istringstream quiet( "CONSOLE_LOG 0\nCONSOLE_LOG_COLOR 0\n" );
        tConfItemBase::LoadAll( quiet );
    }

    // the list as the game last had it, marked as not fetched
    std::string cached;
    ReadFile( sg_listName, cached );
    if ( !WriteFile( sg_fetchName, cached + "\n" + sg_pendingMark + "\n" ) )
        return 3;

    // what the master servers are told of the client, as the game tells them
    if ( sn_bigBrotherString.Len() <= 1 )
        sn_bigBrotherString = tString( "VER=" ) + sn_programVersion + "\n\n";

    // The master servers, the one a random pick gives first, each asked in
    // turn until one gives the list. (Asked with none named, a master that
    // does not answer is retried with the default file, not this copy's.)
    std::vector< std::pair< tString, unsigned int > > masters;
    for ( nServerInfo * run = nServerInfo::GetMasters(); run; run = run->Next() )
        masters.push_back( std::make_pair( run->GetConnectionName(), run->GetPort() ) );
    nServerInfo * const random = nServerInfo::GetRandomMaster();
    for ( size_t i = 1; random && i < masters.size(); ++i )
        if ( masters[i].first == random->GetConnectionName() && masters[i].second == random->GetPort() )
            std::swap( masters[0], masters[i] );

    for ( size_t i = 0; i < masters.size() && i < 4; ++i )
    {
        // The list in hand goes unsaved: the fetch begins by putting away
        // what it holds, into the file last read (the masters' own list,
        // or this copy's list without its mark).
        nServerInfo::DeleteAll( false );
        nServerInfoRedirect master( masters[i].first, masters[i].second );
        nServerInfo::GetFromMaster( &master, sg_fetchSuffix );

        // saved: the mark is gone
        std::string fetched;
        if ( ReadFile( sg_fetchName, fetched ) && !Pending( fetched ) )
            return 0;
    }
    return 2;
}

void gMasterFetch::SetCommandLine( int argc, char ** argv )
{
    sg_childArguments.clear();
    static char const * const withValue[] =
    { "--datadir", "--userdatadir", "--configdir", "--userconfigdir", "--vardir", "--resourcedir", "--autoresourcedir" };
    for ( int i = 1; i < argc; ++i )
    {
        std::string const arg = argv[i] ? argv[i] : "";
        if ( arg == "--path-no-absolutecheck" )
        {
            sg_childArguments.push_back( arg );
            continue;
        }
        for ( size_t k = 0; k < sizeof( withValue ) / sizeof( withValue[0] ); ++k )
        {
            if ( arg == withValue[k] && i + 1 < argc )
            {
                sg_childArguments.push_back( arg );
                sg_childArguments.push_back( argv[ ++i ] );
                break;
            }
        }
    }
}

double gMasterFetch::Age()
{
    struct stat info;
    tString const path = tDirectories::Var().GetReadPath( sg_listName );
    if ( path.Len() <= 1 || stat( static_cast< char const * >( path ), &info ) != 0 )
        return 1E30;
    return difftime( time( NULL ), info.st_mtime );
}

#ifdef DEDICATED

bool gMasterFetch::Possible(){ return false; }
bool gMasterFetch::Start(){ return false; }
void gMasterFetch::StartIfOlder( double ){}
bool gMasterFetch::Running(){ return false; }
void gMasterFetch::Frame(){}
int gMasterFetch::Generation(){ return 0; }

#else

namespace
{
    // one fetch: the thread that waits for the copy, and what it ended with
    struct Fetch
    {
        SDL_Thread * thread;
        SDL_mutex * lock;
        bool done;
        int result;             //!< the copy's exit code; -1 when it did not start or was stopped
#ifdef WIN32
        HANDLE process;         //!< while it runs, for stopping it when the game ends
#else
        pid_t process;
#endif
    };

    Fetch * sg_fetch = NULL;
    int sg_generation = 0;
    bool sg_atExit = false;

    // the most a fetch may take before the copy is stopped from here; it
    // stops by itself after 20 seconds
    int const sg_mostSeconds = 25;

#ifdef WIN32
    // The job the copies run in: closed when the game ends, however it
    // ends, and the copies with it.
    HANDLE Job()
    {
        static HANDLE job = NULL;
        static bool made = false;
        if ( !made )
        {
            made = true;
            job = CreateJobObjectW( NULL, NULL );
            if ( job )
            {
                JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits;
                ZeroMemory( &limits, sizeof( limits ) );
                limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
                if ( !SetInformationJobObject( job, JobObjectExtendedLimitInformation, &limits, sizeof( limits ) ) )
                {
                    CloseHandle( job );
                    job = NULL;
                }
            }
        }
        return job;
    }
#endif

#ifdef WIN32
    // a command line argument as CommandLineToArgvW reads it back
    std::wstring Quoted( std::wstring const & arg )
    {
        std::wstring out( 1, L'"' );
        size_t slashes = 0;
        for ( size_t i = 0; i < arg.size(); ++i )
        {
            wchar_t const c = arg[i];
            if ( c == L'\\' )
            {
                ++slashes;
                continue;
            }
            if ( c == L'"' )
                out.append( slashes * 2 + 1, L'\\' );
            else
                out.append( slashes, L'\\' );
            slashes = 0;
            out += c;
        }
        out.append( slashes * 2, L'\\' );
        out += L'"';
        return out;
    }

    std::wstring Wide( std::string const & text )
    {
        if ( text.empty() )
            return std::wstring();
        int const length = MultiByteToWideChar( CP_ACP, 0, text.c_str(), int( text.size() ), NULL, 0 );
        std::wstring out( length > 0 ? length : 0, L'\0' );
        if ( length > 0 )
            MultiByteToWideChar( CP_ACP, 0, text.c_str(), int( text.size() ), &out[0], length );
        return out;
    }
#endif

    // The game's own switches (RCL_...: the frame and input logs, the audio
    // dump, test settings) stay the game's: the copy gets the environment
    // without them, so it opens none of their files.
#ifdef WIN32
    std::vector< wchar_t > CopyEnvironment()
    {
        std::vector< wchar_t > block;
        wchar_t * const all = GetEnvironmentStringsW();
        if ( all )
        {
            for ( wchar_t const * at = all; *at; at += wcslen( at ) + 1 )
            {
                if ( _wcsnicmp( at, L"RCL_", 4 ) == 0 )
                    continue;
                block.insert( block.end(), at, at + wcslen( at ) + 1 );
            }
            FreeEnvironmentStringsW( all );
        }
        // the block ends with an empty entry; an empty block is two
        if ( block.empty() )
            block.push_back( 0 );
        block.push_back( 0 );
        return block;
    }
#else
    bool OwnSwitch( char const * entry )
    {
        return strncmp( entry, "RCL_", 4 ) == 0 || strncmp( entry, "rcl_", 4 ) == 0;
    }

    std::vector< char * > CopyEnvironment()
    {
        std::vector< char * > entries;
        for ( char ** at = environ; at && *at; ++at )
            if ( !OwnSwitch( *at ) )
                entries.push_back( *at );
        entries.push_back( NULL );
        return entries;
    }
#endif

    void SetProcess( Fetch * fetch, bool running,
#ifdef WIN32
                     HANDLE process
#else
                     pid_t process
#endif
                     )
    {
        SDL_mutexP( fetch->lock );
        fetch->process = running ? process : 0;
        SDL_mutexV( fetch->lock );
    }

    // the thread: the copy started and waited for
    int FetchThread( void * data )
    {
        Fetch * const fetch = static_cast< Fetch * >( data );
        int result = -1;
#ifdef WIN32
        std::vector< wchar_t > exe( 32768 );
        DWORD const length = GetModuleFileNameW( NULL, &exe[0], DWORD( exe.size() ) );
        if ( length > 0 && length < exe.size() )
        {
            std::wstring const program( &exe[0], length );
            std::wstring line = Quoted( program ) + L" --rcl-fetch-master " + std::to_wstring( unsigned( GetCurrentProcessId() ) );
            for ( size_t i = 0; i < sg_childArguments.size(); ++i )
                line += L" " + Quoted( Wide( sg_childArguments[i] ) );
            std::vector< wchar_t > writable( line.begin(), line.end() );
            writable.push_back( 0 );

            STARTUPINFOW startup;
            ZeroMemory( &startup, sizeof( startup ) );
            startup.cb = sizeof( startup );
            PROCESS_INFORMATION process;
            ZeroMemory( &process, sizeof( process ) );
            // started held, put in the job, then let go: it never runs outside it
            std::vector< wchar_t > environment = CopyEnvironment();
            if ( CreateProcessW( program.c_str(), &writable[0], NULL, NULL, FALSE,
                                 CREATE_SUSPENDED | CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS | CREATE_UNICODE_ENVIRONMENT,
                                 &environment[0], NULL, &startup, &process ) )
            {
                HANDLE const job = Job();
                if ( job )
                    AssignProcessToJobObject( job, process.hProcess );
                ResumeThread( process.hThread );
                CloseHandle( process.hThread );
                SetProcess( fetch, true, process.hProcess );
                if ( WaitForSingleObject( process.hProcess, sg_mostSeconds * 1000 ) == WAIT_OBJECT_0 )
                {
                    DWORD code = 1;
                    if ( GetExitCodeProcess( process.hProcess, &code ) )
                        result = int( code );
                }
                else
                {
                    TerminateProcess( process.hProcess, 1 );
                    WaitForSingleObject( process.hProcess, 5000 );
                }
                SetProcess( fetch, false, NULL );
                CloseHandle( process.hProcess );
            }
        }
#else
        std::string program;
#ifdef MACOSX
        {
            uint32_t size = 0;
            _NSGetExecutablePath( NULL, &size );
            std::vector< char > path( size + 1, 0 );
            if ( _NSGetExecutablePath( &path[0], &size ) == 0 )
                program = &path[0];
        }
#else
        {
            std::vector< char > path( 4096, 0 );
            ssize_t const length = readlink( "/proc/self/exe", &path[0], path.size() - 1 );
            if ( length > 0 )
                program.assign( &path[0], length );
        }
#endif
        if ( !program.empty() )
        {
            std::vector< std::string > arguments;
            arguments.push_back( program );
            arguments.push_back( "--rcl-fetch-master" );
            {
                std::ostringstream pid;
                pid << long( getpid() );
                arguments.push_back( pid.str() );
            }
            arguments.insert( arguments.end(), sg_childArguments.begin(), sg_childArguments.end() );
            std::vector< char * > argv;
            for ( size_t i = 0; i < arguments.size(); ++i )
                argv.push_back( const_cast< char * >( arguments[i].c_str() ) );
            argv.push_back( NULL );

            pid_t child = 0;
            std::vector< char * > environment = CopyEnvironment();
            if ( posix_spawn( &child, program.c_str(), NULL, NULL, &argv[0], &environment[0] ) == 0 )
            {
                SetProcess( fetch, true, child );
                int status = 0;
                bool ended = false;
                for ( int waited = 0; waited < sg_mostSeconds * 10 && !ended; ++waited )
                {
                    pid_t const got = waitpid( child, &status, WNOHANG );
                    if ( got == child || got < 0 )
                        ended = true;
                    else
                        SDL_Delay( 100 );
                }
                if ( !ended )
                {
                    kill( child, SIGKILL );
                    waitpid( child, &status, 0 );
                }
                else if ( WIFEXITED( status ) )
                    result = WEXITSTATUS( status );
                SetProcess( fetch, false, 0 );
            }
        }
#endif
        SDL_mutexP( fetch->lock );
        fetch->result = result;
        fetch->done = true;
        SDL_mutexV( fetch->lock );
        return 0;
    }

    // the game is ending: a copy still fetching is stopped
    void StopAtExit()
    {
        Fetch * const fetch = sg_fetch;
        if ( !fetch )
            return;
        SDL_mutexP( fetch->lock );
        if ( fetch->process )
        {
#ifdef WIN32
            TerminateProcess( fetch->process, 1 );
#else
            kill( fetch->process, SIGKILL );
#endif
        }
        SDL_mutexV( fetch->lock );
    }

    // the fetched list in place of the one the game reads
    bool Install()
    {
        std::string fetched;
        if ( !ReadFile( sg_fetchName, fetched ) || Pending( fetched ) || fetched.find( "ServerBegin" ) == std::string::npos )
            return false;

        // written beside it and moved over it, so nothing reads half a list
        std::string const temporary = std::string( sg_listName ) + ".new";
        if ( !WriteFile( temporary.c_str(), fetched ) )
            return false;
        tString const from = tDirectories::Var().GetWritePath( temporary.c_str() );
        tString const to = tDirectories::Var().GetWritePath( sg_listName );
#ifdef WIN32
        return MoveFileExA( static_cast< char const * >( from ), static_cast< char const * >( to ),
                            MOVEFILE_REPLACE_EXISTING ) != 0;
#else
        return rename( static_cast< char const * >( from ), static_cast< char const * >( to ) ) == 0;
#endif
    }
}

bool gMasterFetch::Possible()
{
    return !tRecorder::IsRunning();
}

bool gMasterFetch::Start()
{
    if ( sg_fetch || !Possible() )
        return false;

    Fetch * const fetch = new Fetch;
    fetch->done = false;
    fetch->result = -1;
    fetch->process = 0;
    fetch->thread = NULL;
    fetch->lock = SDL_CreateMutex();
    if ( fetch->lock )
        fetch->thread = SDL_CreateThread( &FetchThread, fetch );
    if ( !fetch->thread )
    {
        if ( fetch->lock )
            SDL_DestroyMutex( fetch->lock );
        delete fetch;
        return false;
    }
    sg_fetch = fetch;
    if ( !sg_atExit )
    {
        atexit( &StopAtExit );
        sg_atExit = true;
    }
    return true;
}

void gMasterFetch::StartIfOlder( double seconds )
{
    if ( !sg_fetch && Age() > seconds )
        Start();
}

bool gMasterFetch::Running()
{
    return sg_fetch != NULL;
}

void gMasterFetch::Frame()
{
    Fetch * const fetch = sg_fetch;
    if ( !fetch )
        return;
    SDL_mutexP( fetch->lock );
    bool const done = fetch->done;
    int const result = fetch->result;
    SDL_mutexV( fetch->lock );
    if ( !done )
        return;

    SDL_WaitThread( fetch->thread, NULL );
    SDL_DestroyMutex( fetch->lock );
    delete fetch;
    sg_fetch = NULL;

    // a fetch that failed leaves the list as it was
    if ( result == 0 && Install() )
        ++sg_generation;
}

int gMasterFetch::Generation()
{
    return sg_generation;
}

#endif
