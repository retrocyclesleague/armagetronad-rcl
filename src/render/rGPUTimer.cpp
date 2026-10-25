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

#include "rGLExt.h"
#include "rGPUTimer.h"

#ifndef DEDICATED

#include "rFont.h"
#include "rScreen.h"
#include "tConfiguration.h"
#include "tSysTime.h"

#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

#include <cstring>

#ifdef WIN32
#include <windows.h>
#include <dwmapi.h>
#endif

namespace
{
    // a frame's answers are read this many frames later at the earliest;
    // when the GPU is further behind than that, frames go unmeasured
    int const sr_frames = 4;

    struct gMark
    {
        int pass;
        GLuint query;
    };

    struct gFrame
    {
        std::vector< gMark > marks;
        bool closed;
        int serial;
        gFrame(): closed( false ), serial( 0 ){}
    };

    gFrame sr_frame[ sr_frames ];
    int sr_current = -1;            // the frame being measured; -1 none
    int sr_next = 0;                // where the next one goes
    int sr_serial = 0;
    int sr_active = -1;             // the pass whose query runs; -1 none
    int sr_waiting[8];              // passes stopped by one begun inside them, innermost last
    int sr_waitingCount = 0;
    std::vector< GLuint > sr_free;  // queries not in use

    double sr_last[ rGPUTimer::Pass_Count ];
    double sr_sum[ rGPUTimer::Pass_Count ];
    double sr_average[ rGPUTimer::Pass_Count ];
    int sr_counted = 0;
    double sr_countedSince = 0;
    int sr_lastSerial = -1;
    bool sr_haveLast = false, sr_haveAverage = false;

    bool sr_FrameLogOn()
    {
        static int on = -1;
        if ( on < 0 )
        {
            char const * const name = getenv( "RCL_FRAME_LOG" );
            on = ( name && *name ) ? 1 : 0;
        }
        return on > 0;
    }

#ifdef RGL_EXT_AVAILABLE
    GLuint sr_Query()
    {
        if ( sr_free.empty() )
        {
            GLuint ids[16];
            glGenQueries( 16, ids );
            for ( int i = 15; i >= 0; --i )
                if ( ids[i] )
                    sr_free.push_back( ids[i] );
            if ( sr_free.empty() )
                return 0;
        }
        GLuint const query = sr_free.back();
        sr_free.pop_back();
        return query;
    }

    void sr_Start( int pass )
    {
        if ( sr_current < 0 )
            return;
        GLuint const query = sr_Query();
        if ( !query )
            return;
        glBeginQuery( RGL_TIME_ELAPSED, query );
        gMark const mark = { pass, query };
        sr_frame[ sr_current ].marks.push_back( mark );
        sr_active = pass;
    }

    void sr_Stop()
    {
        if ( sr_active < 0 )
            return;
        glEndQuery( RGL_TIME_ELAPSED );
        sr_active = -1;
    }

    // Reads the answers of closed frames, oldest first, as far as they are in.
    // Queries finish in order, so a frame's last one says for all of it.
    void sr_Collect()
    {
        for ( ;; )
        {
            int oldest = -1;
            for ( int i = 0; i < sr_frames; ++i )
                if ( sr_frame[i].closed && ( oldest < 0 || sr_frame[i].serial < sr_frame[ oldest ].serial ) )
                    oldest = i;
            if ( oldest < 0 )
                return;

            gFrame & frame = sr_frame[ oldest ];
            if ( !frame.marks.empty() )
            {
                GLint available = 0;
                glGetQueryObjectiv( frame.marks.back().query, RGL_QUERY_RESULT_AVAILABLE, &available );
                if ( !available )
                    return;
            }

            double ms[ rGPUTimer::Pass_Count ];
            for ( int p = 0; p < rGPUTimer::Pass_Count; ++p )
                ms[p] = 0;
            for ( size_t m = 0; m < frame.marks.size(); ++m )
            {
                ms[ frame.marks[m].pass ] += static_cast< double >( rGLExt::QueryTime( frame.marks[m].query ) ) * 1E-6;
                sr_free.push_back( frame.marks[m].query );
            }
            frame.marks.clear();
            frame.closed = false;

            for ( int p = 0; p < rGPUTimer::Pass_Count; ++p )
            {
                sr_last[p] = ms[p];
                sr_sum[p] += ms[p];
            }
            sr_haveLast = true;
            sr_lastSerial = frame.serial;
            ++sr_counted;

            // the averages are published twice a second, so they can be read
            double const now = tRealSysTimeFloat();
            if ( now - sr_countedSince > .5 && sr_counted > 0 )
            {
                for ( int p = 0; p < rGPUTimer::Pass_Count; ++p )
                {
                    sr_average[p] = sr_sum[p] / sr_counted;
                    sr_sum[p] = 0;
                }
                sr_counted = 0;
                sr_countedSince = now;
                sr_haveAverage = true;
            }
        }
    }
#endif

    // the queries belong to the context, which may go with the screen mode
    void sr_GPUTimerRelease()
    {
        rGPUTimer::Release();
    }
    rCallbackBeforeScreenModeChange sr_gpuTimerRelease( &sr_GPUTimerRelease );
}

// RCL_RENDER_STATS 1: the overlay with the GPU time of every pass (drawn by
// rPost, which knows what the renderer is doing as well)
static int sr_renderStats = 0;
static tSettingItem< int > sr_renderStatsConf( "RCL_RENDER_STATS", sr_renderStats );

char const * rGPUTimer::Name( int pass )
{
    static char const * const names[ Pass_Count ] = { "world", "cycles", "resolve", "bloom", "tonemap", "other" };
    return pass >= 0 && pass < Pass_Count ? names[ pass ] : "?";
}

static bool sr_gpuTimerWanted = false;

void rGPUTimer::Want( bool want )
{
    sr_gpuTimerWanted = want;
}

bool rGPUTimer::Enabled()
{
    // RCL_FRAME_GPU=0: a logged run without the queries, whose own cost
    // (two calls at every pass's start and end) is then left out
    static int logged = -1;
    if ( logged < 0 )
    {
        char const * const gpu = getenv( "RCL_FRAME_GPU" );
        logged = sr_FrameLogOn() && !( gpu && gpu[0] == '0' ) ? 1 : 0;
    }
    return rGLExt::TimerQueries() && ( sr_renderStats > 0 || logged > 0 || sr_gpuTimerWanted );
}

double rGPUTimer::FrameMs()
{
    double sum = 0;
    bool any = false;
    for ( int pass = 0; pass < Pass_Count; ++pass )
    {
        double const ms = Average( pass );
        if ( ms >= 0 )
        {
            sum += ms;
            any = true;
        }
    }
    return any ? sum : -1;
}

bool rGPUTimer::OverlayWanted()
{
    return sr_renderStats > 0;
}

static char const * ( *sr_renderStatus )() = 0;

void rGPUTimer::SetStatus( char const * ( *status )() )
{
    sr_renderStatus = status;
}

// lines others add to the overlay (the mesh cycles' counts); constant
// initialised, so they can be added from static constructors
static char const * ( *sr_overlayLines[4] )() = { 0, 0, 0, 0 };

void rGPUTimer::AddLine( char const * ( *line )() )
{
    for ( int i = 0; i < 4; ++i )
        if ( !sr_overlayLines[i] || sr_overlayLines[i] == line )
        {
            sr_overlayLines[i] = line;
            return;
        }
}

// The overlay, bottom left: what the renderer is doing, the GPU's
// milliseconds per pass and their sum, averaged twice a second, and the frame
// time the CPU sees, so it shows which of the two holds a frame up.
static void sr_RenderStats()
{
    if ( sr_renderStats <= 0 || !sr_glOut )
        return;

    static double last = 0, sum = 0, since = 0, frameMs = -1;
    static int frames = 0;
    double const now = tRealSysTimeFloat();
    if ( last > 0 && now > last )
    {
        sum += now - last;
        ++frames;
    }
    last = now;
    if ( now - since > .5 && frames > 0 )
    {
        frameMs = sum * 1000 / frames;
        sum = 0;
        frames = 0;
        since = now;
    }

    std::ostringstream gpu;
    gpu.setf( std::ios::fixed );
    gpu.precision( 3 );
    if ( !rGLExt::TimerQueries() )
        gpu << "gpu ms: no timer queries on this driver";
    else if ( rGPUTimer::Average( 0 ) < 0 )
        gpu << "gpu ms: measuring";
    else
    {
        double total = 0;
        gpu << "gpu ms:";
        for ( int p = 0; p < rGPUTimer::Pass_Count; ++p )
        {
            double const ms = rGPUTimer::Average( p );
            total += ms;
            gpu << "  " << rGPUTimer::Name( p ) << ' ' << ms;
        }
        gpu << "  = " << total;
    }

    std::ostringstream cpu;
    cpu.setf( std::ios::fixed );
    cpu.precision( 2 );
    cpu << "frame " << frameMs << " ms";
    if ( frameMs > 0 )
        cpu << " (" << static_cast< int >( 1000 / frameMs + .5 ) << " fps)";
    cpu << ", " << rGLExt::Describe() << ", " << static_cast< char const * >( gl_renderer );

    std::string const status = sr_renderStatus ? sr_renderStatus() : "classic renderer";

    sr_ResetRenderState( true );
    REAL const size = .15f;
    REAL const w = .15f * size * rTextField::AspectWidthMultiplier(), h = .3f * size;
    rTextField text( -.97f, -.52f, w, h );
    text << "0xffffff" << status.c_str() << "\n";
    text << "0xffffff" << gpu.str().c_str() << "\n";
    text << "0xffffff" << cpu.str().c_str() << "\n";
    for ( int i = 0; i < 4; ++i )
    {
        char const * const line = sr_overlayLines[i] ? sr_overlayLines[i]() : 0;
        if ( line && *line )
            text << "0xffffff" << line << "\n";
    }
}
static rPerFrameTask sr_renderStatsTask( &sr_RenderStats );

void rGPUTimer::FrameBegin()
{
#ifdef RGL_EXT_AVAILABLE
    if ( sr_current >= 0 )
        FrameEnd();
    sr_Stop();
    sr_current = -1;
    if ( !Enabled() )
        return;

    // the slot must have been read; a GPU that far behind goes unmeasured for now
    sr_Collect();
    gFrame & frame = sr_frame[ sr_next ];
    if ( frame.closed )
        return;

    frame.marks.clear();
    frame.serial = ++sr_serial;
    sr_current = sr_next;
    sr_next = ( sr_next + 1 ) % sr_frames;
    sr_waitingCount = 0;
    sr_Start( Pass_Other );
#endif
}

void rGPUTimer::FrameEnd()
{
#ifdef RGL_EXT_AVAILABLE
    if ( sr_current < 0 )
        return;
    sr_Stop();
    sr_waitingCount = 0;
    sr_frame[ sr_current ].closed = true;
    sr_current = -1;
    sr_Collect();
#endif
}

void rGPUTimer::Begin( Pass pass )
{
#ifdef RGL_EXT_AVAILABLE
    if ( sr_current < 0 || sr_active == pass )
        return;
    // the pass this one is begun in waits for it to end
    if ( sr_active >= 0 && sr_waitingCount < 8 )
        sr_waiting[ sr_waitingCount++ ] = sr_active;
    sr_Stop();
    sr_Start( pass );
#else
    (void)pass;
#endif
}

void rGPUTimer::End( Pass pass )
{
#ifdef RGL_EXT_AVAILABLE
    if ( sr_current < 0 || sr_active != pass )
        return;
    sr_Stop();
    sr_Start( sr_waitingCount > 0 ? sr_waiting[ --sr_waitingCount ] : Pass_Other );
#else
    (void)pass;
#endif
}

double rGPUTimer::Average( int pass )
{
    return sr_haveAverage && pass >= 0 && pass < Pass_Count ? sr_average[ pass ] : -1;
}

double rGPUTimer::Last( int pass )
{
    return sr_haveLast && pass >= 0 && pass < Pass_Count ? sr_last[ pass ] : -1;
}

int rGPUTimer::Lag()
{
    return sr_haveLast ? sr_serial - sr_lastSerial : 0;
}

void rGPUTimer::Release()
{
#ifdef RGL_EXT_AVAILABLE
    if ( rGLExt::TimerQueries() )
    {
        sr_Stop();
        for ( int i = 0; i < sr_frames; ++i )
            for ( size_t m = 0; m < sr_frame[i].marks.size(); ++m )
                sr_free.push_back( sr_frame[i].marks[m].query );
        if ( !sr_free.empty() )
            glDeleteQueries( static_cast< GLsizei >( sr_free.size() ), &sr_free[0] );
    }
#endif
    Forget();
}

void rGPUTimer::Forget()
{
    for ( int i = 0; i < sr_frames; ++i )
    {
        sr_frame[i].marks.clear();
        sr_frame[i].closed = false;
    }
    sr_free.clear();
    sr_current = -1;
    sr_active = -1;
    sr_waitingCount = 0;
    sr_next = 0;
}

// ---- the CPU's stages ----

namespace
{
    double sr_cpuMs[ rCPUTimer::Stage_Count ];          // this frame so far
    double sr_cpuLastMs[ rCPUTimer::Stage_Count ];      // the frame that ended
    double sr_mirrorMs = 0, sr_mirrorLastMs = 0;
    int sr_counts[ rCPUTimer::Count_Count ], sr_countsLast[ rCPUTimer::Count_Count ];
    int sr_stack[16];
    int sr_depth = 0;
    long long sr_mark = 0, sr_mirrorStart = 0;
    int sr_mirrorDepth = 0;
    bool sr_cpuHave = false;
    double sr_objectMax = 0, sr_objectMaxLast = 0;
    int sr_objectMaxCycle = 0, sr_objectMaxCycleLast = 0;

    void sr_Charge( long long now )
    {
        int const stage = sr_depth > 0 ? sr_stack[ sr_depth - 1 ] : rCPUTimer::Stage_Other;
        sr_cpuMs[ stage ] += ( now - sr_mark ) * 1E-3;
        sr_mark = now;
    }
}

long long rCPUTimer::Now()
{
#ifdef WIN32
    static LARGE_INTEGER frequency = { { 0, 0 } };
    if ( !frequency.QuadPart )
        QueryPerformanceFrequency( &frequency );
    LARGE_INTEGER now;
    QueryPerformanceCounter( &now );
    // whole seconds and the rest apart, so nothing overflows
    long long const f = frequency.QuadPart > 0 ? frequency.QuadPart : 1;
    return ( now.QuadPart / f ) * 1000000 + ( ( now.QuadPart % f ) * 1000000 ) / f;
#else
    return static_cast< long long >( tRealSysTimeFloat() * 1E6 );
#endif
}

bool rCPUTimer::Enabled()
{
    static int on = -1;
    if ( on < 0 )
    {
        char const * const stages = getenv( "RCL_FRAME_STAGES" );
        on = sr_FrameLogOn() && !( stages && stages[0] == '0' ) ? 1 : 0;
    }
    return on > 0;
}

char const * rCPUTimer::Name( int stage )
{
    static char const * const names[ Stage_Count ] =
    { "other", "input", "sim", "net", "floor", "rim", "walls", "sheen", "shadows", "bikes", "objects", "post", "hud",
      "simobj", "simcam", "simplify", "laglog", "probe", "copygrid", "audiolock", "corners", "wallsclassic",
      "state", "todo", "clock", "texload" };
    return stage >= 0 && stage < Stage_Count ? names[ stage ] : "?";
}

void rCPUTimer::Begin( Stage stage )
{
    if ( !Enabled() )
        return;
    sr_Charge( Now() );
    if ( sr_depth < 16 )
        sr_stack[ sr_depth++ ] = stage;
}

void rCPUTimer::End( Stage stage )
{
    if ( !Enabled() )
        return;
    sr_Charge( Now() );
    // the stage and whatever was left open inside it
    for ( int d = sr_depth - 1; d >= 0; --d )
        if ( sr_stack[d] == stage )
        {
            sr_depth = d;
            break;
        }
}

void rCPUTimer::MirrorBegin()
{
    if ( !Enabled() || sr_mirrorDepth++ > 0 )
        return;
    sr_mirrorStart = Now();
}

void rCPUTimer::MirrorEnd()
{
    if ( !Enabled() || sr_mirrorDepth <= 0 || --sr_mirrorDepth > 0 )
        return;
    sr_mirrorMs += ( Now() - sr_mirrorStart ) * 1E-3;
}

void rCPUTimer::Add( Counter counter )
{
    if ( Enabled() && counter >= 0 && counter < Count_Count )
        ++sr_counts[ counter ];
}

void rCPUTimer::ObjectStep( double ms, bool cycle )
{
    if ( ms > sr_objectMax )
    {
        sr_objectMax = ms;
        sr_objectMaxCycle = cycle ? 1 : 0;
    }
}

void rCPUTimer::FrameEnd()
{
    if ( !Enabled() )
        return;
    sr_Charge( Now() );
    sr_objectMaxLast = sr_objectMax;
    sr_objectMaxCycleLast = sr_objectMaxCycle;
    sr_objectMax = 0;
    sr_objectMaxCycle = 0;
    for ( int s = 0; s < Stage_Count; ++s )
    {
        sr_cpuLastMs[s] = sr_cpuMs[s];
        sr_cpuMs[s] = 0;
    }
    for ( int c = 0; c < Count_Count; ++c )
    {
        sr_countsLast[c] = sr_counts[c];
        sr_counts[c] = 0;
    }
    sr_mirrorLastMs = sr_mirrorMs;
    sr_mirrorMs = 0;
    sr_depth = 0;
    sr_mirrorDepth = 0;
    sr_cpuHave = true;
}

void rCPUTimer::FrameBegin()
{
    if ( !Enabled() )
        return;
    sr_mark = Now();
}

void rCPUTimer::Write( FILE * log )
{
    if ( !Enabled() || !sr_cpuHave || !log )
        return;
    fprintf( log, " cpu" );
    for ( int s = 0; s < Stage_Count; ++s )
        fprintf( log, " %s=%.3f", Name( s ), sr_cpuLastMs[s] );
    fprintf( log, " mirror=%.3f nbikes=%d nevents=%d nlists=%d nculled=%d", sr_mirrorLastMs,
             sr_countsLast[ Count_Bikes ], sr_countsLast[ Count_Events ], sr_countsLast[ Count_Lists ],
             sr_countsLast[ Count_Culled ] );
    fprintf( log, " objmax=%.3f objmaxcycle=%d", sr_objectMaxLast, sr_objectMaxCycleLast );
}

// ---- what input waits for ----

namespace
{
#ifdef WIN32
    // the compositor's timing, the desktop's (Windows no longer says it for
    // one window): the last refresh and the time between two, in microseconds
    // on the performance counter
    bool sr_DwmTiming( long long & vblank, long long & period, long long & compose,
                       unsigned long long & refresh, unsigned long long & frame )
    {
        typedef HRESULT ( WINAPI * gTiming )( HWND, DWM_TIMING_INFO * );
        static gTiming timing = 0;
        static bool looked = false;
        if ( !looked )
        {
            looked = true;
            HMODULE const dwm = LoadLibraryA( "dwmapi.dll" );
            if ( dwm )
                timing = reinterpret_cast< gTiming >( reinterpret_cast< void * >( GetProcAddress( dwm, "DwmGetCompositionTimingInfo" ) ) );
        }
        static LARGE_INTEGER frequency = { { 0, 0 } };
        if ( !frequency.QuadPart )
            QueryPerformanceFrequency( &frequency );
        DWM_TIMING_INFO info;
        std::memset( &info, 0, sizeof( info ) );
        info.cbSize = sizeof( info );
        if ( !timing || frequency.QuadPart <= 0 || !SUCCEEDED( timing( NULL, &info ) ) )
            return false;
        long long const f = frequency.QuadPart;
        vblank = static_cast< long long >( ( info.qpcVBlank / f ) * 1000000 + ( ( info.qpcVBlank % f ) * 1000000 ) / f );
        period = static_cast< long long >( ( info.qpcRefreshPeriod * 1000000 ) / f );
        compose = static_cast< long long >( ( info.qpcCompose / f ) * 1000000 + ( ( info.qpcCompose % f ) * 1000000 ) / f );
        refresh = static_cast< unsigned long long >( info.cRefresh );
        frame = static_cast< unsigned long long >( info.cFrame );
        return period > 0;
    }
#endif
    FILE * sr_inputLog = 0;
    int sr_inputLogOn = -1;
    int sr_frameSerial = 0;
    long long sr_beforeSwap = 0;

#ifdef HAVE_GLEW
    // the frames whose way to the screen is followed: a fence after the swap
    // says when the GPU was through with it, a time stamp query when exactly
    struct gFlight
    {
        int serial;
        GLsync fence;
        GLuint stamp;
        long long asked, returned, fenceSeen;
    };
    int const sr_flights = 8;
    gFlight sr_flight[ sr_flights ];
    int sr_flightNext = 0;
    bool sr_flightInit = false;

    // the GPU's clock against the performance counter, made anew now and then
    long long sr_gpuOffset = 0;     // performance counter microseconds minus GPU microseconds
    long long sr_gpuOffsetAt = 0;
    bool sr_gpuOffsetHave = false;

    bool sr_Fences()
    {
        return rGLExt::Loaded() && glFenceSync && glClientWaitSync && glDeleteSync;
    }

    bool sr_Stamps()
    {
        return rGLExt::Loaded() && rGLExt::TimerQueries() && glQueryCounter && glGetQueryObjectui64v && glGetInteger64v;
    }

    void sr_FlightClear( gFlight & f )
    {
        if ( f.fence )
            glDeleteSync( f.fence );
        f.fence = 0;
        f.serial = -1;
    }

    // what is in of the frames on their way; returns how many are still on it
    int sr_FlightCollect( long long now )
    {
        int pending = 0;
        for ( int i = 0; i < sr_flights; ++i )
        {
            gFlight & f = sr_flight[i];
            if ( f.serial < 0 )
                continue;
            if ( f.fence && !f.fenceSeen )
            {
                GLenum const r = glClientWaitSync( f.fence, 0, 0 );
                if ( r == GL_ALREADY_SIGNALED || r == GL_CONDITION_SATISFIED )
                    f.fenceSeen = now;
            }
            bool stampIn = !f.stamp;
            long long done = -1;
            if ( f.stamp )
            {
                GLint available = 0;
                glGetQueryObjectiv( f.stamp, RGL_QUERY_RESULT_AVAILABLE, &available );
                if ( available )
                {
                    GLuint64 ns = 0;
                    glGetQueryObjectui64v( f.stamp, RGL_QUERY_RESULT, &ns );
                    if ( sr_gpuOffsetHave )
                        done = static_cast< long long >( ns / 1000 ) + sr_gpuOffset;
                    stampIn = true;
                }
            }
            if ( f.fenceSeen && stampIn )
            {
                if ( sr_inputLog )
                    fprintf( sr_inputLog, "done %d %lld %lld %lld %lld\n", f.serial, f.asked, f.returned, done, f.fenceSeen );
                sr_FlightClear( f );
            }
            else
                ++pending;
        }
        return pending;
    }
#endif
}

bool rInputLog::Enabled()
{
    if ( sr_inputLogOn < 0 )
    {
        sr_inputLogOn = 0;
        char const * const name = getenv( "RCL_INPUT_LOG" );
        if ( name && *name )
        {
            sr_inputLog = fopen( name, "w" );
            sr_inputLogOn = sr_inputLog ? 1 : 0;
        }
    }
    return sr_inputLogOn > 0;
}

int rInputLog::Frame()
{
    return sr_frameSerial;
}

void rInputLog::Key( int sym, bool down )
{
    if ( Enabled() )
        fprintf( sr_inputLog, "key %lld %d %d %d\n", rCPUTimer::Now(), sr_frameSerial, sym, down ? 1 : 0 );
}

namespace
{
    long long sr_syncAt = 0;
    double sr_syncGameTime = 0;
}

void rInputLog::GameTimeSynced( double gameTime )
{
    if ( !Enabled() )
        return;
    sr_syncAt = rCPUTimer::Now();
    sr_syncGameTime = gameTime;
}

void rInputLog::Turn( int dir, double gameTime )
{
    if ( Enabled() )
        fprintf( sr_inputLog, "turn %lld %d %d %.6f %lld %.6f\n", rCPUTimer::Now(), sr_frameSerial, dir, gameTime,
                 sr_syncAt, sr_syncGameTime );
}

void rInputLog::Stamps( int events, int keys, int arrivals, bool used )
{
    if ( Enabled() )
        fprintf( sr_inputLog, "stamps %lld %d %d %d %d %d\n", rCPUTimer::Now(), sr_frameSerial, events, keys, arrivals,
                 used ? 1 : 0 );
}

void rInputLog::TurnSent( int bytes )
{
    if ( Enabled() )
        fprintf( sr_inputLog, "sent %lld %d %d\n", rCPUTimer::Now(), sr_frameSerial, bytes );
}

void rInputLog::BeforeSwap()
{
    if ( !Enabled() )
        return;
    sr_beforeSwap = rCPUTimer::Now();
}

void rInputLog::AfterSwap()
{
    if ( !Enabled() )
        return;
    // RCL_INPUT_LOG_FRAMES=0: keys, turns and packets only, nothing a frame (for long runs)
    static int frames = -1;
    if ( frames < 0 )
    {
        char const * const want = getenv( "RCL_INPUT_LOG_FRAMES" );
        frames = ( want && want[0] == '0' ) ? 0 : 1;
    }
    if ( !frames )
    {
        ++sr_frameSerial;
        return;
    }
    long long const now = rCPUTimer::Now();
    int pending = -1;
#ifdef HAVE_GLEW
    if ( !sr_flightInit )
    {
        sr_flightInit = true;
        for ( int i = 0; i < sr_flights; ++i )
        {
            sr_flight[i].serial = -1;
            sr_flight[i].fence = 0;
            sr_flight[i].stamp = 0;
        }
    }
    if ( sr_Fences() )
    {
        // the clock pair, once a second (asking the GPU's time waits for it to answer)
        if ( sr_Stamps() && ( !sr_gpuOffsetHave || now - sr_gpuOffsetAt > 1000000 ) )
        {
            long long const a = rCPUTimer::Now();
            GLint64 gpu = 0;
            glGetInteger64v( GL_TIMESTAMP, &gpu );
            long long const b = rCPUTimer::Now();
            sr_gpuOffset = ( a + b ) / 2 - static_cast< long long >( gpu / 1000 );
            sr_gpuOffsetAt = b;
            sr_gpuOffsetHave = true;
            fprintf( sr_inputLog, "clock %lld %lld\n", b - a, sr_gpuOffset );
        }

        pending = sr_FlightCollect( now );
        gFlight & f = sr_flight[ sr_flightNext ];
        if ( f.serial >= 0 )
        {
            // it never came in: dropped from the count
            fprintf( sr_inputLog, "lost %d\n", f.serial );
            sr_FlightClear( f );
        }
        sr_flightNext = ( sr_flightNext + 1 ) % sr_flights;
        f.serial = sr_frameSerial;
        f.asked = sr_beforeSwap;
        f.returned = now;
        f.fenceSeen = 0;
        f.fence = glFenceSync( GL_SYNC_GPU_COMMANDS_COMPLETE, 0 );
        if ( sr_Stamps() )
        {
            if ( !f.stamp )
                glGenQueries( 1, &f.stamp );
            glQueryCounter( f.stamp, GL_TIMESTAMP );
        }
    }
#endif
    fprintf( sr_inputLog, "swap %d %lld %lld %d\n", sr_frameSerial, sr_beforeSwap, now, pending );
#ifdef WIN32
    // where the display's refreshes fall, as the compositor has them (the
    // whole desktop's: Windows no longer says it for one window)
    {
        long long vblank, period, compose;
        unsigned long long refresh, frame;
        if ( sr_DwmTiming( vblank, period, compose, refresh, frame ) )
            fprintf( sr_inputLog, "dwm %lld %lld %llu %lld %llu\n", vblank, period, refresh, compose, frame );
    }
#endif
    ++sr_frameSerial;
    static int lines = 0;
    if ( ( ++lines & 255 ) == 0 )
        fflush( sr_inputLog );
}

// ---- pacing ----

// RCL_LOW_LATENCY: 0 lets the driver queue frames as it will. 1 waits after
// each swap until the GPU is through with that frame, so the next one reads
// its input only once this one is on its way; 2 waits for the frame before
// it, so one may be queued. In a window with vsync on (measured 2026-10-24,
// RTX 3090, 120 Hz) the swap already waits for the frame before, so no more
// than one is ever on its way and this changes nothing; a full screen, where
// drivers may queue up to three, was not measured. The game plays the same.
static int sr_lowLatency = 0;
static tConfItem< int > sr_lowLatencyConf( "RCL_LOW_LATENCY", sr_lowLatency );

// RCL_FRAME_DELAY: milliseconds to wait after each swap (and the low latency
// wait, if that is on) before the next frame reads its input. With vsync on
// the swap comes back at the refresh, and a frame begun later is shown at
// the same refresh with fresher input in it, as long as it is still done in
// time; too long a delay misses the refresh, and a frame is shown twice.
// With vsync off it only slows the game down.
static REAL sr_frameDelay = 0;
static tConfItem< REAL > sr_frameDelayConf( "RCL_FRAME_DELAY", sr_frameDelay );

// RCL_FPS_CAP: at most this many frames a second, 0 as many as can be made.
// For vsync off: without a cap the game makes frames it cannot show.
static int sr_fpsCap = 0;
static tConfItem< int > sr_fpsCapConf( "RCL_FPS_CAP", sr_fpsCap );

namespace
{
#ifdef WIN32
    // a timer that keeps to well under a millisecond (Windows 10 1803 on)
    HANDLE sr_Timer()
    {
        static HANDLE timer = 0;
        static bool tried = false;
        if ( !tried )
        {
            tried = true;
            timer = CreateWaitableTimerExW( NULL, NULL, 0x00000002 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */,
                                            TIMER_ALL_ACCESS );
        }
        return timer;
    }
#endif

    // until the performance counter says so: slept to near it, then spun
    void sr_WaitUntil( long long until )
    {
        for ( ;; )
        {
            long long const now = rCPUTimer::Now();
            long long const left = until - now;
            if ( left <= 0 )
                return;
#ifdef WIN32
            if ( left > 1200 )
            {
                HANDLE const timer = sr_Timer();
                if ( timer )
                {
                    LARGE_INTEGER due;
                    due.QuadPart = -( left - 600 ) * 10;    // relative, in 100 ns
                    if ( SetWaitableTimer( timer, &due, 0, NULL, NULL, FALSE ) )
                    {
                        WaitForSingleObject( timer, 1000 );
                        continue;
                    }
                }
                Sleep( left > 3000 ? 1 : 0 );
                continue;
            }
            YieldProcessor();
#else
            if ( left > 1200 )
                tDelay( static_cast< int >( left - 600 ) );
#endif
        }
    }

#ifdef HAVE_GLEW
    GLsync sr_pacingFence = 0;
#endif
    long long sr_capNext = 0;
}

void rPacing::AfterSwap()
{
    long long fenceWait = 0, delayWait = 0, capWait = 0;

#ifdef HAVE_GLEW
    if ( sr_lowLatency > 0 && rGLExt::Loaded() && glFenceSync && glClientWaitSync && glDeleteSync )
    {
        GLsync const fence = glFenceSync( GL_SYNC_GPU_COMMANDS_COMPLETE, 0 );
        GLsync wait = fence;
        if ( sr_lowLatency >= 2 )
        {
            // the frame before this one; this one's is kept for the next swap
            wait = sr_pacingFence;
            sr_pacingFence = fence;
        }
        else if ( sr_pacingFence )
        {
            glDeleteSync( sr_pacingFence );
            sr_pacingFence = 0;
        }
        if ( wait )
        {
            long long const start = rCPUTimer::Now();
            // a tenth of a second at most: a GPU that never answers does not hang the game
            glClientWaitSync( wait, GL_SYNC_FLUSH_COMMANDS_BIT, 100000000 );
            fenceWait = rCPUTimer::Now() - start;
            glDeleteSync( wait );
        }
    }
    else if ( sr_pacingFence )
    {
        glDeleteSync( sr_pacingFence );
        sr_pacingFence = 0;
    }
#endif

    if ( sr_frameDelay > 0 )
    {
        long long const start = rCPUTimer::Now();
        REAL const ms = sr_frameDelay < 50 ? sr_frameDelay : 50;
        sr_WaitUntil( start + static_cast< long long >( ms * 1000 ) );
        delayWait = rCPUTimer::Now() - start;
    }

    if ( sr_fpsCap > 0 )
    {
        long long const period = 1000000 / ( sr_fpsCap > 10 ? sr_fpsCap : 10 );
        long long const now = rCPUTimer::Now();
        // a frame late by more than one of them starts the count anew
        if ( sr_capNext <= 0 || now - sr_capNext > period )
            sr_capNext = now;
        else
        {
            sr_WaitUntil( sr_capNext );
            capWait = rCPUTimer::Now() - now;
        }
        sr_capNext += period;
    }
    else
        sr_capNext = 0;

    if ( rInputLog::Enabled() && ( fenceWait || delayWait || capWait ) )
        fprintf( sr_inputLog, "wait %d %lld %lld %lld\n", sr_frameSerial - 1, fenceWait, delayWait, capWait );
}

#endif // DEDICATED
