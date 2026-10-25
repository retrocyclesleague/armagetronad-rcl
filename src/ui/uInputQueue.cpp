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

#include "uInputQueue.h"
#include "rScreen.h"
#include "tConfiguration.h"
#include <iostream>

#ifndef DEDICATED
#include "rSDL.h"
#endif

#include  "tRecorder.h"

#include  "uMenu.h"

#ifdef WIN32
#include <windows.h>
#endif

#ifndef DEDICATED
#include "rGPUTimer.h"
#endif

static su_TimerCallback *timer=NULL;

su_TimerCallback::su_TimerCallback(){
    timer = this;
}

su_TimerCallback::~su_TimerCallback(){
    if (timer == this)
        timer = NULL;
}

static inline REAL Time(){
    if (timer)
        return timer->GetTime();
    else
        return 0;
}

bool su_prefetchInput=false;
bool su_contInput=true;

#define MAX_PENDING_INPUT 100

static REAL times[MAX_PENDING_INPUT];
static SDL_Event tEvents[MAX_PENDING_INPUT];

static int   currentIn=0,current_out=0,next_in=1;


static inline void increase(int &i){
    i++;
    if (i>=MAX_PENDING_INPUT)
        i=0;
}


static bool input_get=false;

// RCL_INPUT_STAMP 1 (Windows): a key's time is when it reached the game.
// The game reads its input once a frame, at the start, and acts on every
// key there with the world as the frame before left it: a key pressed
// during a frame was taken at that frame's start, up to a frame before it
// was pressed, and all keys of one long frame at the same moment. With
// this on, the game looks all through the frame (from the places that call
// su_FetchAndStoreSDLInput, and while it waits for the swap) whether a key
// came in, at most every tenth of a millisecond, and notes the game time;
// at the next frame's start every key event gets the time its key came in,
// and the game moves the world on to that time before it acts on the key,
// so the turn is made where the cycle was then. When the count of keys and
// of times noted do not agree (several keys between two looks, repeats
// that SDL drops), that frame's keys go as before. Only the time of a turn
// changes; what the server gets is a turn with its time and place, as from
// any client. On by default (Jamie: "turn on input stamp"); 0 is the game as
// it was ("turn timing: frame" on the settings page's controls).
static int su_inputStamp = 1;
static tConfItem< int > su_inputStampConf( "RCL_INPUT_STAMP", su_inputStamp );

static REAL ( *su_liveTime )() = NULL;

static void su_Look( bool always );

#ifndef DEDICATED
// rSysdep.cpp looks for keys around the swap through this, every time
extern void ( *sr_lookForKeys )();
static void su_LookAlways()
{
    su_Look( true );
}
static struct suLookForKeysSet
{
    suLookForKeysSet(){ sr_lookForKeys = &su_LookAlways; }
} su_lookForKeysSet;
#endif

void su_SetLiveGameTime( REAL ( *liveTime )() )
{
    su_liveTime = liveTime;
}

static REAL su_arrived[32];
static int su_arrivedCount = 0;
static bool su_arrivedOverflow = false;
static bool su_arrivedUp = false;     // the queue said "new input" at the last look

static bool su_Stamping()
{
#if defined( WIN32 ) && !defined( DEDICATED )
    return su_inputStamp > 0 && su_liveTime && !tRecorder::IsPlayingBack();
#else
    return false;
#endif
}

void su_LookForKeys()
{
    su_Look( false );
}

static void su_Look( bool always )
{
    (void)always;
#if defined( WIN32 ) && !defined( DEDICATED )
    if ( !su_Stamping() )
        return;
    // at most every tenth of a millisecond from all over the frame: looking
    // costs a call into the system; always around the swap and at the end
    static LARGE_INTEGER frequency = { { 0, 0 } };
    static LONGLONG last = 0;
    if ( !frequency.QuadPart )
        QueryPerformanceFrequency( &frequency );
    LARGE_INTEGER now;
    QueryPerformanceCounter( &now );
    if ( !always && frequency.QuadPart > 0 && now.QuadPart - last < frequency.QuadPart / 10000 )
        return;
    last = now.QuadPart;

    // What came in since SDL last read the queue: keys from the keyboard,
    // and keys posted to the window. The flag for posted messages stays up
    // until the queue is read, so a key is taken to have come when the flag
    // comes up; a second key while it is up is not seen, and the frame's keys
    // then go as before (the counts do not agree).
    DWORD const status = GetQueueStatus( QS_KEY | QS_POSTMESSAGE );
    bool const up = ( HIWORD( status ) & ( QS_KEY | QS_POSTMESSAGE ) ) != 0;
    if ( up && !su_arrivedUp )
    {
        if ( su_arrivedCount < 32 )
            su_arrived[ su_arrivedCount++ ] = su_liveTime();
        else
            su_arrivedOverflow = true;
    }
    su_arrivedUp = up;
#endif
}

void su_FetchAndStoreSDLInput()
{
    su_LookForKeys();
#ifndef DEDICATED
#ifndef WIN32
#ifndef MACOSX
    if (!tRecorder::IsRunning() )
        SDL_PumpEvents();
#endif
#endif
#endif
}


bool su_StoreSDLEvent(const SDL_Event &tEvent){
    if (next_in!=current_out && !input_get){
        //con << "Extra input!\n";
        tEvents[currentIn]=tEvent;
        times[currentIn]=Time();
        increase(currentIn);
        next_in=currentIn;
        increase(next_in);
        return false;
    }
    return true;
}

void su_StampFrameInput()
{
#ifndef DEDICATED
    if ( !su_Stamping() )
    {
        su_arrivedCount = 0;
        return;
    }
    // what came in since the last look, now
    su_Look( true );

    // Let SDL read the system's queue, until it has nothing twice
    // (sdl12-compat holds a key-down back for one read, for text that may
    // come with it). While a round is on, the game's event filter takes
    // every event into the input queue as SDL reads it (su_prefetchInput);
    // what SDL hands back itself goes there too, behind them.
    SDL_Event events[ MAX_PENDING_INPUT ];
    int count = 0;
    sr_LockSDL();
    for ( int pass = 0; pass < 2; ++pass )
        while ( count < MAX_PENDING_INPUT - 2 && SDL_PollEvent( &events[ count ] ) )
            ++count;
    sr_UnlockSDL();
    // the system's queue is read: what comes now is new
    su_arrivedUp = false;
    for ( int i = 0; i < count && next_in != current_out; ++i )
    {
        tEvents[currentIn] = events[i];
        times[currentIn] = Time();
        increase(currentIn);
        next_in=currentIn;
        increase(next_in);
    }

    // the key events waiting, against the times keys were seen to come
    int keys = 0, waiting = 0;
    for ( int i = current_out; i != currentIn; increase( i ) )
    {
        ++waiting;
        if ( tEvents[i].type == SDL_KEYDOWN || tEvents[i].type == SDL_KEYUP )
            ++keys;
    }
    bool const stamps = keys > 0 && keys == su_arrivedCount && !su_arrivedOverflow;
    if ( keys > 0 || su_arrivedCount > 0 )
        rInputLog::Stamps( waiting, keys, su_arrivedOverflow ? -1 : su_arrivedCount, stamps );
    if ( stamps )
    {
        int key = 0;
        for ( int i = current_out; i != currentIn; increase( i ) )
            if ( tEvents[i].type == SDL_KEYDOWN || tEvents[i].type == SDL_KEYUP )
                times[i] = su_arrived[ key++ ];
    }
    su_arrivedCount = 0;
    su_arrivedOverflow = false;
#endif
}

#ifndef DEDICATED
// read and write operators for keysyms
tRECORDING_ENUM( SDLKey );
tRECORDING_ENUM( SDLMod );
#endif

static char const * recordingSection = "INPUT";

//! Read or write event data
template< class Archiver > class EventArchiver
{
public:
#ifndef DEDICATED
    static void ArchiveKey( Archiver & archive, SDL_KeyboardEvent & key )
    {
        archive.Archive(key.state).Archive(key.keysym.scancode).Archive(key.keysym.sym).Archive(key.keysym.mod).Archive(key.keysym.unicode);
    }
#endif

    static bool Archive( SDL_Event & event, REAL & time, bool & ret )
    {
        // start archive block if archiving is active
        Archiver archive;
        if ( archive.Initialize( recordingSection ) )
        {
#ifndef DEDICATED
            archive.Archive( ret );
            if ( !ret )
                return false;

            // write or read data
            archive.Archive(time).Archive(event.type);
            switch ( event.type )
            {
            case SDL_ACTIVEEVENT:
            {
                SDL_ActiveEvent & active = event.active;

                archive.Archive(active.gain).Archive(active.state);
            }
            break;
            case SDL_KEYDOWN:
            case SDL_KEYUP:
            {
                SDL_KeyboardEvent & key = event.key;
                ArchiveKey( archive, key );
            }
            break;
            case SDL_MOUSEMOTION:
            {
                SDL_MouseMotionEvent & motion = event.motion;

                archive.Archive(motion.state).Archive(motion.x).Archive(motion.y).Archive(motion.xrel).Archive(motion.yrel);
            }
            break;
            case SDL_MOUSEBUTTONUP:
            case SDL_MOUSEBUTTONDOWN:
            {
                SDL_MouseButtonEvent & button = event.button;

                archive.Archive(button.button).Archive(button.state).Archive(button.x).Archive(button.y);
            }
            break;
            default:
                // do nothing
                break;
            }

#endif  // DEDICATED

            return true;
        }

        return false;
    }
};

#ifndef DEDICATED
//! Read or write event data
template<>
void EventArchiver< tRecordingBlock >::ArchiveKey( tRecordingBlock & archive, SDL_KeyboardEvent & orig )
{
    SDL_KeyboardEvent key = orig;
    if ( uInputScrambler::Scrambled() )
    {
        switch( key.keysym.sym )
        {
        case SDLK_ESCAPE:
        case SDLK_SPACE:
        case SDLK_KP_ENTER:
        case SDLK_RETURN:
        case SDLK_UP:
        case SDLK_DOWN:
        case SDLK_LEFT:
        case SDLK_RIGHT:
        case SDLK_BACKSPACE:
        case SDLK_DELETE:
            break;
        default:
            key.keysym.mod = KMOD_NONE;
            key.keysym.sym = SDLK_x;
            key.keysym.scancode = 0;
            key.keysym.unicode = '*';
        }
    }

    archive.Archive(key.state).Archive(key.keysym.scancode).Archive(key.keysym.sym).Archive(key.keysym.mod).Archive(key.keysym.unicode);
}
#endif

static const char * su_end = "END";
static const char * su_endInput = "ENDINPUT";

// flag indicating input was made and an input start marker is needed for the next input loop
static bool su_markerRequired = false;

void su_EndGetSDLInput()
{
    if ( su_markerRequired )
    {
        // record end of input fetching
        tRecorder::Playback(su_endInput);
        tRecorder::Record(su_endInput);
        su_markerRequired = false;
    }
}

uInputProcessGuard::uInputProcessGuard()
{}
uInputProcessGuard::~uInputProcessGuard()
{
    su_EndGetSDLInput();
}

int uInputScrambler::scrambled_ = 0;

uInputScrambler::uInputScrambler()
{
    scrambled_ ++;
}

uInputScrambler::~uInputScrambler()
{
    --scrambled_;
}

bool uInputScrambler::Scrambled()
{
    return scrambled_ > 0;
}

bool su_GetSDLInput(SDL_Event &tEvent,REAL &time){
    bool ret=false;

    // clear out data
    memset( &tEvent, 0, sizeof( SDL_Event ) );

    // find end of recording in playback
    if ( tRecorder::Playback(su_end) )
    {
        tRecorder::Record(su_end);
        uMenu::quickexit=uMenu::QuickExit_Total;
    }

    // try to fetch event from playback
    if ( !EventArchiver< tPlaybackBlock >::Archive( tEvent, time, ret ) )
    {
        // get real event
        sr_LockSDL();
        input_get=true;
        if (current_out!=currentIn){
            time=times[current_out];
            tEvent=tEvents[current_out];
            increase(current_out);
            ret=true;
        }
        else{
            time=Time();
            ret=
#ifndef DEDICATED
                SDL_PollEvent(&tEvent);
#else
                false;
#endif
        }
        sr_UnlockSDL();
        input_get=false;
    }

    su_markerRequired |= ret;

    // store event in recording
    if ( ret )
        EventArchiver< tRecordingBlock >::Archive( tEvent, time, ret );

#ifndef DEDICATED
    // filter bogus events. Some keys cause key events with wrong keysyms.
    static unsigned short blockedScancode = 0xffff;
    static SDLKey blockedKeysym = SDLK_LAST;

    if( tEvent.type == SDL_KEYDOWN )
    {
        // you can spot them by zero unicode; control keys are allowed to have that,
        // but not letter and number and sign keys
        if( tEvent.key.keysym.unicode == 0 )
        {
            if ( tEvent.key.keysym.sym >= SDLK_ESCAPE && 
                 tEvent.key.keysym.sym <= SDLK_z )
            {
                ret = false;

                blockedScancode = tEvent.key.keysym.scancode;
                blockedKeysym = tEvent.key.keysym.sym;
            }
        }
    }
    else if ( tEvent.type == SDL_KEYUP )
    {
        if( blockedScancode == tEvent.key.keysym.scancode && 
            blockedKeysym == tEvent.key.keysym.sym )
        {
            ret = false;

            blockedScancode = 0xffff;
            blockedKeysym = SDLK_LAST;
        }
    }
#endif

    return ret;
}

/*
int su_InputThread(void *){
    while (su_contInput){
        if (sr_screen && su_prefetchInput){
            sr_LockSDL();
#ifndef DEDICATED
            SDL_PumpEvents();
#endif
            sr_UnlockSDL();
        }
#ifndef WIN32
        usleep(100000);
#endif
    }
    return 0;
}
*/


