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

#ifndef ArmageTron_GPUTIMER_H
#define ArmageTron_GPUTIMER_H

#include "config.h"

#include <cstdio>

#ifndef DEDICATED

// How long the GPU spends on each pass of a frame, from timer queries. Only
// one such query can run at a time, so a pass begun inside another stops it
// and it goes on when the inner one ends (the cycles inside the world): each
// pass counts only its own time. Whatever is drawn outside the named passes
// (the clear, HUD, console, menus) is counted as "other", so the passes add
// up to the frame.
// The answers come a few frames late; nothing ever waits for them. Queries
// are only made while someone looks: the stats overlay (RCL_RENDER_STATS 1)
// or the frame log (RCL_FRAME_LOG).
namespace rGPUTimer
{
    enum Pass
    {
        Pass_World = 0,     //!< the 3D scenes: arena, walls, zones, mirror, shadows; the rest of the cycles
        Pass_Cycles,        //!< the light cycle meshes (RCL_CYCLE_MODEL 2), inside the world
        Pass_Resolve,       //!< multisampled scene to a single sample
        Pass_Bloom,         //!< the glow, down and up
        Pass_Tonemap,       //!< the scene onto the screen
        Pass_Other,         //!< everything else up to the swap
        Pass_Count
    };

    char const * Name( int pass );

    //! whether queries are made this frame
    bool Enabled();
    //! runs the timer while something shows what it measures (a settings
    //! page's frame time), as RCL_RENDER_STATS or the frame log would
    void Want( bool want );
    //! the GPU's milliseconds for a whole frame: every pass, averaged; below
    //! zero while there is nothing yet
    double FrameMs();
    //! whether the stats overlay is asked for (RCL_RENDER_STATS)
    bool OverlayWanted();
    //! where the overlay's first line, what the renderer is doing, comes from
    void SetStatus( char const * ( *status )() );
    //! A line more for the overlay, under the others: line is asked for it
    //! once a frame while the overlay shows (at most four such lines).
    void AddLine( char const * ( *line )() );

    void FrameBegin();      //!< after the swap
    void FrameEnd();        //!< before the swap
    void Begin( Pass pass );
    void End( Pass pass );

    //! milliseconds, averaged over the last second or so; negative if nothing measured yet
    double Average( int pass );
    //! milliseconds of the newest frame whose answers are in; negative if none
    double Last( int pass );
    //! how many frames late Last() is
    int Lag();

    //! deletes the queries; the context must still be there
    void Release();
    //! drops them without deleting: the context is gone
    void Forget();
}

// Where the CPU's time of a frame goes, for the frame log (RCL_FRAME_LOG)
// only. Every stretch of a frame, from one swap to the next, is counted to
// the stage that is innermost at the time, so the stages add up to the
// frame's work; the mirrored pass is counted as a whole as well, across the
// stages it holds. RCL_FRAME_STAGES=0 leaves them out of a logged run.
namespace rCPUTimer
{
    enum Stage
    {
        Stage_Other = 0,    //!< what no stage below holds
        Stage_Input,        //!< SDL's events, read and acted on
        Stage_Sim,          //!< the game's time steps, zones, cameras
        Stage_Net,          //!< receiving, syncing, sending
        Stage_Floor,        //!< sky, floor and glint
        Stage_Rim,          //!< the arena's rim walls
        Stage_Walls,        //!< the cycles' walls
        Stage_Sheen,        //!< what the floor mirrors of the walls
        Stage_Shadows,      //!< the walls' shadows, gathered
        Stage_Bikes,        //!< the cycles themselves
        Stage_Objects,      //!< the other game objects
        Stage_Post,         //!< the new renderer's post chain
        Stage_Hud,          //!< names, HUD, scores, console, menus
        Stage_SimObjects,   //!< in the time steps: the game objects'
        Stage_SimCameras,   //!< in the time steps: the cameras'
        Stage_Simplify,     //!< the grid tidied
        Stage_LagLog,       //!< the round's lag log and timeline
        Stage_Probe,        //!< whatever is being looked into (GL state read back)
        Stage_CopyGrid,     //!< in the time steps: walls copied into the grid
        Stage_AudioLock,    //!< in the time steps: waiting for the sound mixer's lock
        Stage_Corners,      //!< in the walls: the round corners worked out (once a frame a cycle)
        Stage_WallsClassic, //!< in the walls: the classic passes, kept for the lists' bookkeeping
        Stage_State,        //!< the game's state machine (round changes)
        Stage_ToDo,         //!< jobs left for between frames (st_DoToDo)
        Stage_Clock,        //!< the game clock's sync
        Stage_TexLoad,      //!< a texture read from its file and given to GL (at its first use)
        Stage_Count
    };

    enum Counter
    {
        Count_Bikes = 0,    //!< mesh cycles drawn
        Count_Events,       //!< SDL events taken
        Count_Lists,        //!< display lists filled
        Count_Culled,       //!< mesh cycles left out, outside the view
        Count_Count
    };

    bool Enabled();
    char const * Name( int stage );
    void Begin( Stage stage );
    void End( Stage stage );
    void MirrorBegin();
    void MirrorEnd();
    void Add( Counter counter );
    //! the longest single game object's time step of the frame, in ms (a probe)
    void ObjectStep( double ms, bool cycle );
    void FrameEnd();        //!< before the swap
    void FrameBegin();      //!< after it

    //! the frame log's fields for the frame that just ended
    void Write( FILE * log );

    //! microseconds on the performance counter, which test harnesses can read too
    long long Now();

    class Scope
    {
    public:
        explicit Scope( Stage stage ): stage_( stage ), on_( Enabled() ){ if ( on_ ) Begin( stage_ ); }
        ~Scope(){ if ( on_ ) End( stage_ ); }
    private:
        Stage stage_;
        bool on_;
    };

    class MirrorScope
    {
    public:
        MirrorScope(): on_( Enabled() ){ if ( on_ ) MirrorBegin(); }
        ~MirrorScope(){ if ( on_ ) MirrorEnd(); }
    private:
        bool on_;
    };
}

// What input waits for, for measured runs only: with RCL_INPUT_LOG naming a
// file, the client writes there, with the time on the performance counter in
// microseconds, every key it takes, every turn of its own cycle, every packet
// that carries a turn to the server, and for every frame when its swap was
// asked for and returned, how many frames were still on their way to the
// screen, and when the GPU was done with it.
namespace rInputLog
{
    bool Enabled();
    void Key( int sym, bool down );
    //! our own cycle turned, at this game time
    void Turn( int dir, double gameTime );
    //! the game's clock was set for the frame: what it said, and when (to
    //! put a turn's game time on the performance counter)
    void GameTimeSynced( double gameTime );
    void TurnSent( int bytes );
    //! what the key stamping (RCL_INPUT_STAMP) made of a frame's input
    void Stamps( int events, int keys, int arrivals, bool used );
    //! the frame being made, counted by swaps
    int Frame();
    //! around the swap
    void BeforeSwap();
    void AfterSwap();
}

// How frames are paced after the swap, for less time between reading input
// and the picture reaching the screen. All off by default; see rGPUTimer.cpp.
//   RCL_LOW_LATENCY 1  wait until the GPU is through with the frame just
//                      swapped (none queued behind it); 2 with the one before
//                      (one may be queued)
//   RCL_FRAME_DELAY    for vsync on: this many milliseconds after the swap
//                      before the next frame reads its input
//   RCL_FPS_CAP        at most this many frames a second (for vsync off)
namespace rPacing
{
    void AfterSwap();
}

#endif // DEDICATED

#endif
