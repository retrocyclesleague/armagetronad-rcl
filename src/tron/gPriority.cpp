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

#include "gPriority.h"

#include "tConfiguration.h"

#include <cstdlib>

#ifndef DEDICATED
#ifdef WIN32
#include <windows.h>
#elif defined( MACOSX ) || defined( __APPLE__ )
#include <pthread.h>
#include <sys/qos.h>
#else
#include <sys/resource.h>
#include <sys/time.h>
#endif
#endif

namespace
{
    int sg_priority = 1;        // 0 normal, 1 above normal, 2 high
    bool sg_started = false;    // only the game, once started, acts on it (not before, and not on a server)

    void Apply();

    // the setting; changed from the settings page or the console, it takes hold at once
    class gPriorityConf: public tConfItem< int >
    {
    public:
        gPriorityConf(): tConfItemBase( "RCL_PRIORITY" ), tConfItem< int >( "RCL_PRIORITY", sg_priority ){}

        virtual void ReadVal( std::istream & s )
        {
            tConfItem< int >::ReadVal( s );
            if ( sg_priority < 0 )
                sg_priority = 0;
            if ( sg_priority > 2 )
                sg_priority = 2;
            Apply();
        }
    };
    gPriorityConf sg_priorityConf;

#if defined( WIN32 ) && !defined( DEDICATED )
    DWORD sg_mainThread = 0;
    HANDLE sg_mmcss = NULL;     // the main thread's place in the "Games" task
    bool sg_timer = false;      // the timer asked for at a millisecond

    typedef HANDLE ( WINAPI * MmcssJoin )( LPCWSTR, LPDWORD );
    typedef BOOL ( WINAPI * MmcssLeave )( HANDLE );
    typedef UINT ( WINAPI * TimerPeriod )( UINT );

    // a function of a system library, looked up when wanted (avrt.dll is
    // not on every Windows; neither library is linked to the game)
    FARPROC Function( wchar_t const * library, char const * name )
    {
        HMODULE module = GetModuleHandleW( library );
        if ( !module )
            module = LoadLibraryW( library );
        return module ? GetProcAddress( module, name ) : NULL;
    }

    // the multimedia scheduler: the main thread joins its "Games" task, or leaves it
    void JoinMmcss( bool join )
    {
        if ( GetCurrentThreadId() != sg_mainThread )
            return;
        if ( join && !sg_mmcss )
        {
            MmcssJoin const set = reinterpret_cast< MmcssJoin >( reinterpret_cast< void * >( Function( L"avrt.dll", "AvSetMmThreadCharacteristicsW" ) ) );
            DWORD task = 0;
            if ( set )
                sg_mmcss = set( L"Games", &task );
        }
        else if ( !join && sg_mmcss )
        {
            MmcssLeave const revert = reinterpret_cast< MmcssLeave >( reinterpret_cast< void * >( Function( L"avrt.dll", "AvRevertMmThreadCharacteristics" ) ) );
            if ( revert )
                revert( sg_mmcss );
            sg_mmcss = NULL;
        }
    }

    void Timer( bool fine )
    {
        if ( fine == sg_timer )
            return;
        TimerPeriod const period = reinterpret_cast< TimerPeriod >( reinterpret_cast< void * >(
            Function( L"winmm.dll", fine ? "timeBeginPeriod" : "timeEndPeriod" ) ) );
        if ( !period )
            return;
        if ( fine )
            sg_timer = period( 1 ) == 0;    // TIMERR_NOERROR
        else
        {
            period( 1 );
            sg_timer = false;
        }
    }
#endif

    void Apply()
    {
#ifndef DEDICATED
        if ( !sg_started )
            return;
#ifdef WIN32
        // never realtime
        DWORD const priorityClass = sg_priority >= 2 ? HIGH_PRIORITY_CLASS :
                                    sg_priority == 1 ? ABOVE_NORMAL_PRIORITY_CLASS : NORMAL_PRIORITY_CLASS;
        SetPriorityClass( GetCurrentProcess(), priorityClass );
        JoinMmcss( sg_priority > 0 );
#elif defined( MACOSX ) || defined( __APPLE__ )
        pthread_set_qos_class_self_np( sg_priority > 0 ? QOS_CLASS_USER_INTERACTIVE : QOS_CLASS_DEFAULT, 0 );
#else
        // a lower nice value needs a right most players do not have: then it stays as it is
        setpriority( PRIO_PROCESS, 0, sg_priority >= 2 ? -10 : sg_priority == 1 ? -5 : 0 );
#endif
#endif
    }

    void AtExit()
    {
        sg_PriorityEnd();
    }
}

void sg_PriorityStart()
{
#ifndef DEDICATED
    if ( sg_started )
        return;
    sg_started = true;
#ifdef WIN32
    sg_mainThread = GetCurrentThreadId();
    Timer( true );
#endif
    Apply();
    atexit( &AtExit );
#endif
}

void sg_PriorityEnd()
{
#if defined( WIN32 ) && !defined( DEDICATED )
    JoinMmcss( false );
    Timer( false );
#endif
}
