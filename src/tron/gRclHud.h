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

#ifndef ArmageTron_RCL_HUD_H
#define ArmageTron_RCL_HUD_H

#include "defs.h"
#include "tString.h"
#include "uRclTheme.h"

class gCycle;
class eCamera;
class eCoord;

// The RCL HUD (RCL_HUD 1, the default; 0 is the classic one in gHud.cpp).
// Rubber and speed are arcs around the player's own cycle, anchored to where
// the cycle is on the screen; brakes a thin arc under them. Score, alive and
// ping are chips, the map sits in a panel, the chat lines are plain. Every
// block can be moved, resized, hidden and anchored to the cycle or to the
// screen with /ui (gHudEditPage.cpp). Each block is one setting in user.cfg
// (RCL_HUD_RUBBER and so on), so the layout is the player's and survives a
// restart.
namespace gRclHud
{
    enum Block
    {
        Block_Rubber, Block_Speed, Block_Brakes,
        Block_Chat, Block_Score, Block_Alive, Block_Ping, Block_Fastest, Block_Fps,
        Block_Minimap,
        Block_Count
    };

    //! where a block is and how it looks
    struct Layout
    {
        bool shown;
        bool bike;      //!< anchored to the cycle, else to the screen
        int  alignX;    //!< screen: -1 left edge, 0 centre, 1 right edge
        int  alignY;    //!< screen: -1 top, 0 middle, 1 bottom
        REAL x, y;      //!< logical px, y down. bike: the block's point from the cycle's;
                        //!< screen: from the screen's align point to the block's
        REAL size;      //!< 1 is the default size
        bool bar;       //!< gauges: straight bars beside the cycle instead of arcs
        bool team;      //!< gauges: the cycle's colour instead of their own
    };

    //! a box in logical px, y down
    struct Box
    {
        REAL l, t, r, b;
    };

    bool Enabled();                         //!< RCL_HUD 1

    char const * Name( int block );         //!< short, lowercase
    bool IsGauge( int block );              //!< rubber, speed, brakes: they have shapes and colours
    Layout & Get( int block );
    Layout Default( int block );
    void Changed( int block );              //!< writes the block's setting after an edit
    void ResetAll();
    bool & Snap();                          //!< /ui's snap, kept with the layout

    //! Where a block is drawn this frame, in logical px. anchorX/Y is the
    //! cycle's point (for a bike block). ref is the block's own point: the
    //! ring's centre for a gauge, the box's centre for the others.
    Box BoxAt( int block, Layout const & layout, REAL anchorX, REAL anchorY, REAL & refX, REAL & refY );
    //! the layout that puts the block's point at refX, refY (logical px) as it is anchored
    void PlaceAt( int block, Layout & layout, REAL refX, REAL refY, REAL anchorX, REAL anchorY );
    //! the block's box around its own point
    Box Relative( int block, Layout const & layout );

    //! The cycle's point on the screen for the first local player this
    //! frame, in logical px: false (and a stand-in point) when it has none.
    bool Anchor( REAL & x, REAL & y );

    //! from gCycle::Render, while the world is drawn: where a cycle the HUD
    //! may follow is on the screen
    void NoteCycle( gCycle const * cycle, eCamera const * cam, eCoord const & pos );

    //! the HUD over the game, once a frame (gHud.cpp's per-frame task)
    void Draw();
    //! the same for /ui: every block, hidden ones faint, with stand-in values
    //! where there is no cycle
    void DrawForEdit();
    //! after a frame's HUD (either of the above)
    void EndFrame();
    //! tells the console where the chat block is (every frame, either HUD)
    void PlaceConsole();

#ifndef DEDICATED
    // shapes for /ui, in logical px, with soft edges
    void RoundRect( Box const & b, REAL radius, uRclTheme::Color const & c, REAL alpha );
    void Dashed( Box const & b, uRclTheme::Color const & c, REAL alpha );
    void Solid( Box const & b, REAL thickness, uRclTheme::Color const & c, REAL alpha );
    void LineTo( REAL x0, REAL y0, REAL x1, REAL y1, REAL thickness, uRclTheme::Color const & c, REAL alpha );
    void Ring( REAL x, REAL y, REAL radius, REAL thickness, uRclTheme::Color const & c, REAL alpha );
#endif
}

#endif
