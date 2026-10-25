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

#include "uClipboard.h"

#include "defs.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

#ifndef DEDICATED
#include "rSDL.h"
#ifdef WIN32
#include <windows.h>
#include <SDL_syswm.h>
#endif
#endif

namespace
{
    // Windows-1252 at 0x80 to 0x9F; 0 where it has none
    unsigned short const sg_cp1252[32] =
    {
        0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
        0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178
    };

    unsigned int CodePoint( unsigned char c )
    {
        if ( c >= 0x80 && c < 0xA0 )
            return sg_cp1252[ c - 0x80 ] ? sg_cp1252[ c - 0x80 ] : '?';
        return c;
    }

    char GameChar( unsigned int code )
    {
        if ( code == '\r' )
            return 0;                       // line ends as the game has them: \n alone
        if ( code < 0x80 || ( code >= 0xA0 && code <= 0xFF ) )
            return static_cast< char >( code );
        for ( int i = 0; i < 32; ++i )
            if ( sg_cp1252[i] && sg_cp1252[i] == code )
                return static_cast< char >( 0x80 + i );
        if ( code == 0xA0 )
            return ' ';
        return '?';
    }
}

std::string su_GameToUtf8( std::string const & text )
{
    std::string out;
    for ( size_t i = 0; i < text.size(); ++i )
    {
        unsigned int const c = CodePoint( static_cast< unsigned char >( text[i] ) );
        if ( c < 0x80 )
            out += static_cast< char >( c );
        else if ( c < 0x800 )
        {
            out += static_cast< char >( 0xC0 | ( c >> 6 ) );
            out += static_cast< char >( 0x80 | ( c & 0x3F ) );
        }
        else
        {
            out += static_cast< char >( 0xE0 | ( c >> 12 ) );
            out += static_cast< char >( 0x80 | ( ( c >> 6 ) & 0x3F ) );
            out += static_cast< char >( 0x80 | ( c & 0x3F ) );
        }
    }
    return out;
}

std::string su_Utf8ToGame( std::string const & text )
{
    std::string out;
    for ( size_t i = 0; i < text.size(); )
    {
        unsigned char const u = static_cast< unsigned char >( text[i] );
        unsigned int code = '?';
        int more = 0;
        if ( u < 0x80 )
            code = u;
        else if ( ( u & 0xE0 ) == 0xC0 )
        {
            code = u & 0x1F;
            more = 1;
        }
        else if ( ( u & 0xF0 ) == 0xE0 )
        {
            code = u & 0x0F;
            more = 2;
        }
        else if ( ( u & 0xF8 ) == 0xF0 )
        {
            code = u & 0x07;
            more = 3;
        }
        ++i;
        for ( int k = 0; k < more; ++k, ++i )
        {
            if ( i >= text.size() || ( static_cast< unsigned char >( text[i] ) & 0xC0 ) != 0x80 )
            {
                code = '?';
                break;
            }
            code = ( code << 6 ) | ( static_cast< unsigned char >( text[i] ) & 0x3F );
        }
        char const c = GameChar( code );
        if ( c )
            out += c;
    }
    return out;
}

std::wstring su_GameToWide( std::string const & text )
{
    std::wstring out;
    for ( size_t i = 0; i < text.size(); ++i )
    {
        if ( text[i] == '\n' )
            out += L'\r';                   // the system's line ends
        out += static_cast< wchar_t >( CodePoint( static_cast< unsigned char >( text[i] ) ) );
    }
    return out;
}

std::string su_WideToGame( std::wstring const & text )
{
    std::string out;
    for ( size_t i = 0; i < text.size(); ++i )
    {
        unsigned int code = static_cast< unsigned int >( text[i] ) & 0xFFFF;
        if ( code >= 0xD800 && code < 0xDC00 && i + 1 < text.size() )
        {
            ++i;                            // a pair past the basic plane: nothing the game has
            code = '?';
        }
        char const c = GameChar( code );
        if ( c )
            out += c;
    }
    return out;
}

#ifdef DEDICATED

bool su_ClipboardSet( std::string const & ){ return false; }
bool su_ClipboardGet( std::string & ){ return false; }

#elif defined( WIN32 )

namespace
{
    HWND Window()
    {
        SDL_SysWMinfo info;
        SDL_VERSION( &info.version );
        if ( SDL_GetWMInfo( &info ) <= 0 )
            return NULL;
        return info.window;
    }
}

bool su_ClipboardSet( std::string const & text )
{
    std::wstring const wide = su_GameToWide( text );
    HWND const owner = Window();
    if ( !OpenClipboard( owner ) )
        return false;
    bool done = false;
    if ( EmptyClipboard() )
    {
        HGLOBAL memory = GlobalAlloc( GMEM_MOVEABLE, ( wide.size() + 1 ) * sizeof( wchar_t ) );
        if ( memory )
        {
            wchar_t * data = static_cast< wchar_t * >( GlobalLock( memory ) );
            if ( data )
            {
                for ( size_t i = 0; i < wide.size(); ++i )
                    data[i] = wide[i];
                data[ wide.size() ] = 0;
                GlobalUnlock( memory );
                done = SetClipboardData( CF_UNICODETEXT, memory ) != NULL;
            }
            if ( !done )
                GlobalFree( memory );
        }
    }
    CloseClipboard();
    return done;
}

bool su_ClipboardGet( std::string & text )
{
    text.clear();
    if ( !IsClipboardFormatAvailable( CF_UNICODETEXT ) || !OpenClipboard( Window() ) )
        return false;
    bool got = false;
    HANDLE const memory = GetClipboardData( CF_UNICODETEXT );
    if ( memory )
    {
        wchar_t const * data = static_cast< wchar_t const * >( GlobalLock( memory ) );
        if ( data )
        {
            text = su_WideToGame( std::wstring( data ) );
            got = true;
            GlobalUnlock( memory );
        }
    }
    CloseClipboard();
    return got;
}

#else

// macOS and Linux: the system's programs, each on a thread of its own
namespace
{
    std::string CopyProgram()
    {
#ifdef MACOSX
        return "pbcopy";
#else
        // the first of them there is: Wayland's own, then X's two (which XWayland serves too)
        std::string const x = "xclip -selection clipboard -i 2>/dev/null || xsel --clipboard --input 2>/dev/null";
        return getenv( "WAYLAND_DISPLAY" ) ? "wl-copy 2>/dev/null || " + x : x;
#endif
    }

    std::string PasteProgram()
    {
#ifdef MACOSX
        return "pbpaste";
#else
        std::string const x = "xclip -selection clipboard -o 2>/dev/null || xsel --clipboard --output 2>/dev/null";
        return getenv( "WAYLAND_DISPLAY" ) ? "wl-paste --no-newline 2>/dev/null || " + x : x;
#endif
    }

    // One program run on a thread of its own: a copy hands it the text, a
    // paste reads what it prints. The jobs belong to this side; their thread
    // only says when it is done, and a done job is cleared away on the next
    // call (a paste that took too long is left to finish, and its text goes).
    struct Job
    {
        std::string program;
        bool copy;
        std::string text;           //!< what a copy writes, what a paste read
        bool ok;
        bool done;
        SDL_mutex * lock;
        SDL_cond * ready;
        SDL_Thread * thread;
    };
    std::vector< Job * > su_jobs;

    int RunJob( void * data )
    {
        Job * const job = static_cast< Job * >( data );
        std::string got;
        bool ok = false;
        FILE * pipe = popen( job->program.c_str(), job->copy ? "w" : "r" );
        if ( pipe )
        {
            if ( job->copy )
                ok = fwrite( job->text.data(), 1, job->text.size(), pipe ) == job->text.size();
            else
            {
                char buffer[512];
                size_t n;
                while ( ( n = fread( buffer, 1, sizeof( buffer ), pipe ) ) > 0 && got.size() < 65536 )
                    got.append( buffer, n );
            }
            int const status = pclose( pipe );
            if ( !job->copy )
                ok = status == 0 || !got.empty();
        }
        SDL_mutexP( job->lock );
        if ( !job->copy )
            job->text.swap( got );
        job->ok = ok;
        job->done = true;
        SDL_CondSignal( job->ready );
        SDL_mutexV( job->lock );
        return 0;
    }

    bool Done( Job * job )
    {
        SDL_mutexP( job->lock );
        bool const done = job->done;
        SDL_mutexV( job->lock );
        return done;
    }

    void Forget( Job * job )
    {
        SDL_WaitThread( job->thread, NULL );
        SDL_DestroyCond( job->ready );
        SDL_DestroyMutex( job->lock );
        delete job;
    }

    // the jobs whose program has finished
    void ClearDone()
    {
        for ( size_t i = 0; i < su_jobs.size(); )
        {
            if ( Done( su_jobs[i] ) )
            {
                Forget( su_jobs[i] );
                su_jobs.erase( su_jobs.begin() + i );
            }
            else
                ++i;
        }
    }

    Job * Start( std::string const & program, bool copy, std::string const & text )
    {
        ClearDone();
        if ( su_jobs.size() > 8 )
            return NULL;                    // programs that never finish: no more of them
        Job * const job = new Job;
        job->program = program;
        job->copy = copy;
        job->text = text;
        job->ok = false;
        job->done = false;
        job->lock = SDL_CreateMutex();
        job->ready = SDL_CreateCond();
        job->thread = NULL;
        if ( job->lock && job->ready )
            job->thread = SDL_CreateThread( &RunJob, job );
        if ( !job->thread )
        {
            if ( job->ready )
                SDL_DestroyCond( job->ready );
            if ( job->lock )
                SDL_DestroyMutex( job->lock );
            delete job;
            return NULL;
        }
        su_jobs.push_back( job );
        return job;
    }
}

bool su_ClipboardSet( std::string const & text )
{
    return Start( CopyProgram(), true, su_GameToUtf8( text ) ) != NULL;
}

bool su_ClipboardGet( std::string & text )
{
    text.clear();
    Job * const job = Start( PasteProgram(), false, std::string() );
    if ( !job )
        return false;

    // a quarter of a second at most
    Uint32 const until = SDL_GetTicks() + 250;
    SDL_mutexP( job->lock );
    while ( !job->done )
    {
        Uint32 const now = SDL_GetTicks();
        if ( now >= until || SDL_CondWaitTimeout( job->ready, job->lock, until - now ) == -1 )
            break;
    }
    bool const got = job->done && job->ok;
    if ( got )
        text = su_Utf8ToGame( job->text );
    SDL_mutexV( job->lock );
    return got;
}

#endif
