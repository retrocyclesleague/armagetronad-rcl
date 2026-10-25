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

#include "defs.h"

#ifndef DEDICATED

#include "rSDL.h"

#include "ePlayer.h"
#include "gHud.h"
#include "gRclHud.h"
#include "rScreen.h"
#include "tConfiguration.h"
#include "tSysTime.h"
#include "uInput.h"
#include "uMenu.h"
#include "uRclTheme.h"

#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <string>
#include <vector>

// /ui: the HUD's edit mode over the game. Jamie: "editable with /ui to move
// blocks around"; the look is the mock's (rcl-cfg/client-ui/hud-mock/
// hud-mock-b-ui.png). Typed in chat (ePlayer.cpp keeps it from the server).
// Every block has a dashed outline and its name; the selected one an
// outline, handles and an inspector beside it. Drag a block to move it, a
// handle to resize it; the arrows nudge it (Shift for bigger steps), Tab
// selects the next. The bar along the top: snap (to a grid and to other
// blocks' edges), reset, hide (or show, for a hidden block) and done. Esc or
// done leaves, and the layout is saved with the rest of the settings.

namespace
{
using namespace uRclTheme;
using gRclHud::Box;
using gRclHud::Layout;

Color const sg_uiQuiet  = { 122 / 255.f, 124 / 255.f, 126 / 255.f };
Color const sg_uiDashed = { 200 / 255.f, 205 / 255.f, 210 / 255.f };
Color const sg_uiChip   = { 59 / 255.f, 61 / 255.f, 63 / 255.f };

REAL const sg_sizeLeast = .5f, sg_sizeMost = 2.5f;

enum Spot
{
    Spot_Block, Spot_Handle, Spot_Snap, Spot_Reset, Spot_Hide, Spot_Done,
    Spot_Anchor, Spot_Shape, Spot_Colour, Spot_Size, Spot_Panel
};

struct Hit
{
    Box box;
    int spot;
    int value;
};

enum Drag
{
    Drag_None, Drag_Move, Drag_Resize, Drag_Slider
};

class gHudEditPage;

// the page's one row: it draws nothing; its background is the game, held back a little
class gHudEditRow: public uMenuItem
{
public:
    gHudEditRow( uMenu * menu, gHudEditPage * page ): uMenuItem( menu, tOutput() ), page_( page ){}
    virtual bool OwnsRow(){ return true; }
    virtual tString Help(){ return tString(); }
    virtual void RenderBackground();
private:
    gHudEditPage * page_;
};

class gHudEditPage: public uMenu
{
public:
    gHudEditPage();
    virtual ~gHudEditPage();

    void Background();

protected:
    virtual void RenderExtras( REAL alpha );
    virtual void HandleEvent( SDL_Event event );

private:
    // drawing
    REAL Chip( REAL x, REAL top, REAL height, REAL textSize, char const * text, bool on, REAL alpha, int spot, int value );
    void DrawBar( REAL alpha );
    void DrawInspector( REAL alpha );
    void DrawTag( int block, Box const * boxes, std::vector< Box > & placed, REAL alpha );
    void AddHit( Box const & b, int spot, int value );

    // editing
    Hit const * HitAt( REAL x, REAL y ) const;
    void Press( REAL x, REAL y );
    void DragTo( REAL x, REAL y );
    void Release();
    void Nudge( REAL dx, REAL dy );
    void MoveTo( int block, REAL refX, REAL refY );
    void Resize( int block, REAL size, bool aboutCorner );
    void SnapMove( int block, REAL & refX, REAL & refY ) const;
    Box BoxOf( int block, REAL & refX, REAL & refY ) const;

    std::vector< Hit > hits_;
    int selected_;
    int drag_;
    int corner_;            // the handle being dragged: 0 top left, then clockwise
    REAL grabX_, grabY_;    // the pointer from the block's point at the press
    REAL fixedX_, fixedY_;  // the corner that stays, or the point the block grows about
    REAL startSize_, startReach_;
    REAL mouseX_, mouseY_;
    REAL pressX_, pressY_;  // where the button went down
    bool moved_;            // and whether the pointer has left it since: a click alone changes nothing
    REAL anchorX_, anchorY_;
    Box slider_;
    bool hudWas_;
    gHudEditRow row_;

};

void gHudEditRow::RenderBackground()
{
    page_->Background();
}

gHudEditPage::gHudEditPage()
    : uMenu( tOutput(), false ), selected_( gRclHud::Block_Rubber ), drag_( Drag_None ), corner_( 0 ),
      grabX_( 0 ), grabY_( 0 ), fixedX_( 0 ), fixedY_( 0 ), startSize_( 1 ), startReach_( 1 ),
      mouseX_( -1 ), mouseY_( -1 ), pressX_( 0 ), pressY_( 0 ), moved_( false ), anchorX_( 0 ), anchorY_( 0 ),
      hudWas_( sg_hudHeld ), row_( this, this )
{
    Box const none = { 0, 0, 0, 0 };
    slider_ = none;
    gRclHud::Anchor( anchorX_, anchorY_ );
    // over the game, which goes on behind; the HUD is drawn by the page
    SetStyle( uMenuStyle_RclOverlay );
    sg_hudHeld = true;
    SetKeyHint( tString( " " ) );
}

gHudEditPage::~gHudEditPage()
{
    sg_hudHeld = hudWas_;
    for ( int i = 0; i < gRclHud::Block_Count; ++i )
        gRclHud::Changed( i );
    st_SaveConfig();
}

void gHudEditPage::Background()
{
    // the game without the chat layer's darkening, held back a quarter
    GenericBackground( -1 );
    if ( idle )
        NoteSceneBehind( .25f );
}

// ---- drawing ----

void gHudEditPage::AddHit( Box const & b, int spot, int value )
{
    Hit const hit = { b, spot, value };
    hits_.push_back( hit );
}

// a pill with a word in it, from x; returns where the next one goes
REAL gHudEditPage::Chip( REAL x, REAL top, REAL height, REAL textSize, char const * text, bool on, REAL alpha, int spot, int value )
{
    REAL const w = TextWidth( text, textSize, 600 ) / W( 1 ) + textSize * 1.6f;
    Box const b = { x, top, x + w, top + height };
    Pill( X( b.l ), Y( b.t ), X( b.r ), Y( b.b ), on ? accent : sg_uiChip, alpha );
    Text( X( ( b.l + b.r ) * .5f ), Y( ( b.t + b.b ) * .5f ), textSize, 600, on ? onAccent : textPrimary, alpha, text, 0 );
    AddHit( b, spot, value );
    return b.r + 7;
}

void gHudEditPage::DrawBar( REAL alpha )
{
    Layout const & sel = gRclHud::Get( selected_ );
    char const * const words[4] = { "snap", "reset", sel.shown ? "hide" : "show", "done" };
    bool const on[4] = { gRclHud::Snap(), false, false, true };
    int const spots[4] = { Spot_Snap, Spot_Reset, Spot_Hide, Spot_Done };
    REAL const titleW = TextWidth( "/ui", 21, 600 ) / W( 1 );
    REAL width = 20 + titleW + 22;
    for ( int i = 0; i < 4; ++i )
        width += TextWidth( words[i], 14, 600 ) / W( 1 ) + 14 * 1.6f + 7;
    width += 7;
    REAL const left = ( LogicalWidth() - width ) * .5f, top = 98, height = 42;
    Box const bar = { left, top, left + width, top + height };
    Pill( X( bar.l ), Y( bar.t ), X( bar.r ), Y( bar.b ), canvas, .94f * alpha );
    AddHit( bar, Spot_Panel, 0 );
    Text( X( left + 20 ), Y( top + height * .5f ), 21, 600, accent, alpha, "/ui" );
    REAL x = left + 20 + titleW + 22;
    for ( int i = 0; i < 4; ++i )
        x = Chip( x, top + 8, 26, 14, words[i], on[i], alpha, spots[i], 0 );
}

namespace
{
bool Overlap( Box const & a, Box const & b )
{
    return a.l < b.r && b.l < a.r && a.t < b.b && b.t < a.b;
}
}

// A block's name: above it, or below, at its left or right end, wherever it
// covers no other block and no other name; on the block when there is no room.
void gHudEditPage::DrawTag( int block, Box const * boxes, std::vector< Box > & placed, REAL alpha )
{
    Box const & b = boxes[ block ];
    bool const sel = block == selected_;
    char const * name = gRclHud::Name( block );
    REAL const w = TextWidth( name, 12, 600 ) / W( 1 ) + 14, h = 18;
    bool const belowFirst = block == gRclHud::Block_Brakes;
    Box candidates[4];
    for ( int k = 0; k < 4; ++k )
    {
        bool const below = ( k < 2 ) == belowFirst;
        REAL const left = k % 2 ? b.r - w : b.l;
        REAL const top = below ? b.b + 5 : b.t - 5 - h;
        Box const c = { left, top, left + w, top + h };
        candidates[k] = c;
    }
    Box tag = { b.l + 3, b.t + 3, b.l + 3 + w, b.t + 3 + h };
    for ( int k = 0; k < 4; ++k )
    {
        Box const & c = candidates[k];
        bool free = c.l >= 2 && c.t >= 2 && c.r <= LogicalWidth() - 2 && c.b <= LogicalHeight() - 2;
        for ( int other = 0; free && other < gRclHud::Block_Count; ++other )
            free = other == block || !Overlap( c, boxes[ other ] );
        for ( size_t i = 0; free && i < placed.size(); ++i )
            free = !Overlap( c, placed[i] );
        if ( free )
        {
            tag = c;
            break;
        }
    }
    placed.push_back( tag );
    gRclHud::RoundRect( tag, 5, sel ? accent : canvas, ( sel ? 1 : .9f ) * alpha );
    Text( X( tag.l + 7 ), Y( ( tag.t + tag.b ) * .5f ), 12, 600, sel ? onAccent : textPrimary, alpha, name );
}

void gHudEditPage::DrawInspector( REAL alpha )
{
    int const block = selected_;
    Layout const & l = gRclHud::Get( block );
    REAL rx, ry;
    Box const b = BoxOf( block, rx, ry );
    bool const gauge = gRclHud::IsGauge( block );
    int const rows = gauge ? 3 : 1;
    REAL const w = 252, h = 46 + rows * 34 + 34 + 8;
    // beside the block, left, right, below or above, on the screen under
    // the bar: wherever it covers least of the other blocks
    REAL const lefts[4] = { b.l - 26 - w, b.r + 26, b.l, b.l };
    REAL const tops[4] = { b.t - 6, b.t - 6, b.b + 30, b.t - 30 - h };
    Box panel = { 0, 0, 0, 0 };
    REAL least = 1E30f;
    for ( int k = 0; k < 4; ++k )
    {
        REAL left = lefts[k], top = tops[k];
        left = left < 16 ? 16 : left + w > LogicalWidth() - 16 ? LogicalWidth() - 16 - w : left;
        top = top + h > LogicalHeight() - 16 ? LogicalHeight() - 16 - h : top;
        top = top < 150 ? 150 : top;
        Box const c = { left, top, left + w, top + h };
        REAL covered = 0;
        for ( int other = 0; other < gRclHud::Block_Count; ++other )
        {
            REAL ox, oy;
            Box const o = other == block ? b : BoxOf( other, ox, oy );
            REAL const cw = std::min( c.r, o.r ) - std::max( c.l, o.l ), ch = std::min( c.b, o.b ) - std::max( c.t, o.t );
            if ( cw > 0 && ch > 0 )
                covered += cw * ch * ( other == block ? 4 : 1 );
        }
        if ( covered < least )
        {
            least = covered;
            panel = c;
        }
    }
    REAL const left = panel.l, top = panel.t;
    gRclHud::RoundRect( panel, 12, canvas, .96f * alpha );
    AddHit( panel, Spot_Panel, 0 );
    Text( X( left + 16 ), Y( top + 23 ), 17, 600, textPrimary, alpha, gRclHud::Name( block ) );

    REAL y = top + 46;
    struct Row { char const * label; char const * a; char const * b; bool secondOn; int spot; };
    Row const all[3] =
    {
        { "anchor", "bike", "screen", !l.bike, Spot_Anchor },
        { "shape", "arc", "bar", l.bar, Spot_Shape },
        { "colour", "fade", "team", l.team, Spot_Colour },
    };
    for ( int i = 0; i < rows; ++i, y += 34 )
    {
        Row const & row = all[i];
        Text( X( left + 16 ), Y( y + 13 ), 13, 500, sg_uiQuiet, alpha, row.label );
        REAL x = Chip( left + 86, y, 26, 12.5f, row.a, !row.secondOn, alpha, row.spot, 0 );
        Chip( x, y, 26, 12.5f, row.b, row.secondOn, alpha, row.spot, 1 );
    }
    Text( X( left + 16 ), Y( y + 13 ), 13, 500, sg_uiQuiet, alpha, "size" );
    Box const track = { left + 92, y + 3, left + w - 22, y + 23 };
    slider_ = track;
    REAL const fraction = ( l.size - sg_sizeLeast ) / ( sg_sizeMost - sg_sizeLeast );
    Slider( X( track.l ), X( track.r ), Y( y + 13 ), fraction, sg_uiChip, accent, alpha, drag_ == Drag_Slider );
    AddHit( track, Spot_Size, 0 );
}

void gHudEditPage::RenderExtras( REAL alpha )
{

    hits_.clear();
    sr_ResetRenderState( true );

    // the HUD itself, as it is drawn in play
    gRclHud::DrawForEdit();
    gRclHud::Anchor( anchorX_, anchorY_ );
    gRclHud::PlaceConsole();
    gRclHud::EndFrame();

    // every block: outlined, named; the selected one with its handles
    bool bikeBlocks = false;
    Box boxes[ gRclHud::Block_Count ];
    for ( int block = 0; block < gRclHud::Block_Count; ++block )
    {
        Layout const & l = gRclHud::Get( block );
        REAL rx, ry;
        Box const b = boxes[ block ] = BoxOf( block, rx, ry );
        bool const sel = block == selected_;
        if ( l.bike )
        {
            bikeBlocks = true;
            REAL const dx = rx - anchorX_, dy = ry - anchorY_;
            if ( dx * dx + dy * dy > 16 )
                gRclHud::LineTo( anchorX_, anchorY_, rx, ry, 1.2f, sel ? accent : sg_uiDashed, .6f * alpha );
        }
        if ( sel )
            gRclHud::Solid( b, 2, accent, alpha );
        else
            gRclHud::Dashed( b, sg_uiDashed, ( l.shown ? .85f : .4f ) * alpha );
        AddHit( b, Spot_Block, block );
    }
    std::vector< Box > tags;
    for ( int block = 0; block < gRclHud::Block_Count; ++block )
        DrawTag( block, boxes, tags, alpha );
    if ( bikeBlocks )
        gRclHud::Ring( anchorX_, anchorY_, 5, 2, accent, alpha );

    // the selected block's handles
    {
        REAL rx, ry;
        Box const b = BoxOf( selected_, rx, ry );
        REAL const cx[4] = { b.l, b.r, b.r, b.l }, cy[4] = { b.t, b.t, b.b, b.b };
        for ( int k = 0; k < 4; ++k )
        {
            Box const handle = { cx[k] - 5, cy[k] - 5, cx[k] + 5, cy[k] + 5 };
            FillRect( X( handle.l ), Y( handle.t ), X( handle.r ), Y( handle.b ), accent, alpha );
            Box const grip = { cx[k] - 9, cy[k] - 9, cx[k] + 9, cy[k] + 9 };
            AddHit( grip, Spot_Handle, k );
        }
    }

    DrawBar( alpha );
    DrawInspector( alpha );

}

// ---- editing ----

Box gHudEditPage::BoxOf( int block, REAL & refX, REAL & refY ) const
{
    return gRclHud::BoxAt( block, gRclHud::Get( block ), anchorX_, anchorY_, refX, refY );
}

Hit const * gHudEditPage::HitAt( REAL x, REAL y ) const
{
    // the bar's and the inspector's controls and the handles lie on top;
    // then the panels, which take a click that misses their controls; then
    // the smallest block under the pointer, the selected one among equals
    Hit const * panel = 0;
    Hit const * block = 0;
    REAL blockArea = 1E30f;
    for ( size_t i = hits_.size(); i-- > 0; )
    {
        Hit const & h = hits_[i];
        if ( x < h.box.l || x > h.box.r || y < h.box.t || y > h.box.b )
            continue;
        if ( h.spot == Spot_Panel )
        {
            if ( !panel )
                panel = &h;
            continue;
        }
        if ( h.spot != Spot_Block )
            return &h;
        REAL const area = ( h.box.r - h.box.l ) * ( h.box.b - h.box.t ) * ( h.value == selected_ ? .999f : 1 );
        if ( area < blockArea )
        {
            block = &h;
            blockArea = area;
        }
    }
    return panel ? panel : block;
}

void gHudEditPage::MoveTo( int block, REAL refX, REAL refY )
{
    Layout & l = gRclHud::Get( block );
    gRclHud::PlaceAt( block, l, refX, refY, anchorX_, anchorY_ );
    gRclHud::Changed( block );
}

void gHudEditPage::Resize( int block, REAL size, bool aboutCorner )
{
    if ( size < sg_sizeLeast )
        size = sg_sizeLeast;
    if ( size > sg_sizeMost )
        size = sg_sizeMost;
    if ( gRclHud::Snap() )
        size = floorf( size * 20 + .5f ) / 20;
    Layout & l = gRclHud::Get( block );
    REAL rx, ry;
    BoxOf( block, rx, ry );
    l.size = size;
    if ( aboutCorner )
    {
        // the corner across from the handle stays where it is
        Box const rel = gRclHud::Relative( block, l );
        int const opposite = ( corner_ + 2 ) % 4;
        REAL const ox = opposite == 0 || opposite == 3 ? rel.l : rel.r;
        REAL const oy = opposite < 2 ? rel.t : rel.b;
        rx = fixedX_ - ox;
        ry = fixedY_ - oy;
    }
    MoveTo( block, rx, ry );
}

void gHudEditPage::SnapMove( int block, REAL & refX, REAL & refY ) const
{
    Layout const & l = gRclHud::Get( block );
    REAL const reach = 6;
    if ( l.bike )
    {
        // on the cycle, or on a grid of four from it
        REAL dx = refX - anchorX_, dy = refY - anchorY_;
        dx = fabsf( dx ) < reach ? 0 : floorf( dx / 4 + .5f ) * 4;
        dy = fabsf( dy ) < reach ? 0 : floorf( dy / 4 + .5f ) * 4;
        refX = anchorX_ + dx;
        refY = anchorY_ + dy;
        return;
    }
    Box const rel = gRclHud::Relative( block, l );
    // the edges and middles of the other screen blocks and of the screen
    std::vector< REAL > xs, ys;
    xs.push_back( 0 ); xs.push_back( LogicalWidth() ); xs.push_back( LogicalWidth() * .5f );
    ys.push_back( 0 ); ys.push_back( LogicalHeight() ); ys.push_back( LogicalHeight() * .5f );
    for ( int other = 0; other < gRclHud::Block_Count; ++other )
    {
        Layout const & o = gRclHud::Get( other );
        if ( other == block || o.bike )
            continue;
        REAL ox, oy;
        Box const b = BoxOf( other, ox, oy );
        xs.push_back( b.l ); xs.push_back( b.r ); xs.push_back( ( b.l + b.r ) * .5f );
        ys.push_back( b.t ); ys.push_back( b.b ); ys.push_back( ( b.t + b.b ) * .5f );
    }
    // which of the block's edges or middle comes nearest to one of those
    REAL const mineX[3] = { rel.l, rel.r, ( rel.l + rel.r ) * .5f };
    REAL const mineY[3] = { rel.t, rel.b, ( rel.t + rel.b ) * .5f };
    REAL bestX = reach, bestY = reach, shiftX = 0, shiftY = 0;
    for ( int k = 0; k < 3; ++k )
    {
        for ( size_t i = 0; i < xs.size(); ++i )
        {
            REAL const d = xs[i] - ( refX + mineX[k] );
            if ( fabsf( d ) < bestX ) { bestX = fabsf( d ); shiftX = d; }
        }
        for ( size_t i = 0; i < ys.size(); ++i )
        {
            REAL const d = ys[i] - ( refY + mineY[k] );
            if ( fabsf( d ) < bestY ) { bestY = fabsf( d ); shiftY = d; }
        }
    }
    // else on a grid of eight
    if ( bestX < reach )
        refX += shiftX;
    else
        refX = floorf( ( refX + rel.l ) / 8 + .5f ) * 8 - rel.l;
    if ( bestY < reach )
        refY += shiftY;
    else
        refY = floorf( ( refY + rel.t ) / 8 + .5f ) * 8 - rel.t;
}

void gHudEditPage::Press( REAL x, REAL y )
{
    pressX_ = x;
    pressY_ = y;
    moved_ = false;
    Hit const * hit = HitAt( x, y );
    if ( !hit )
        return;
    switch ( hit->spot )
    {
    case Spot_Block:
    {
        if ( selected_ != hit->value )
            uMenu::MenuSound( uMenu::Sound_Move );
        selected_ = hit->value;
        REAL rx, ry;
        BoxOf( selected_, rx, ry );
        grabX_ = x - rx;
        grabY_ = y - ry;
        drag_ = Drag_Move;
        break;
    }
    case Spot_Handle:
    {
        REAL rx, ry;
        Box const b = BoxOf( selected_, rx, ry );
        corner_ = hit->value;
        REAL const hx = corner_ == 0 || corner_ == 3 ? b.l : b.r;
        REAL const hy = corner_ < 2 ? b.t : b.b;
        startSize_ = gRclHud::Get( selected_ ).size;
        if ( gRclHud::IsGauge( selected_ ) )
        {
            // a ring grows about its middle, so the rings stay one
            fixedX_ = rx;
            fixedY_ = ry;
        }
        else
        {
            fixedX_ = corner_ == 0 || corner_ == 3 ? b.r : b.l;
            fixedY_ = corner_ < 2 ? b.b : b.t;
        }
        startReach_ = sqrtf( ( hx - fixedX_ ) * ( hx - fixedX_ ) + ( hy - fixedY_ ) * ( hy - fixedY_ ) );
        if ( startReach_ < 1 )
            startReach_ = 1;
        drag_ = Drag_Resize;
        break;
    }
    case Spot_Size:
        drag_ = Drag_Slider;
        DragTo( x, y );
        break;
    case Spot_Snap:
        gRclHud::Snap() = !gRclHud::Snap();
        uMenu::MenuSound( uMenu::Sound_Adjust );
        break;
    case Spot_Reset:
        gRclHud::ResetAll();
        uMenu::MenuSound( uMenu::Sound_Adjust );
        break;
    case Spot_Hide:
    {
        Layout & l = gRclHud::Get( selected_ );
        l.shown = !l.shown;
        gRclHud::Changed( selected_ );
        uMenu::MenuSound( uMenu::Sound_Adjust );
        break;
    }
    case Spot_Done:
        Exit();
        uMenu::MenuSound( uMenu::Sound_Back );
        break;
    case Spot_Anchor:
    {
        Layout & l = gRclHud::Get( selected_ );
        bool const bike = hit->value == 0;
        if ( l.bike != bike )
        {
            // it stays where it is on the screen
            REAL rx, ry;
            BoxOf( selected_, rx, ry );
            l.bike = bike;
            MoveTo( selected_, rx, ry );
            uMenu::MenuSound( uMenu::Sound_Adjust );
        }
        break;
    }
    case Spot_Shape:
    case Spot_Colour:
    {
        Layout & l = gRclHud::Get( selected_ );
        bool & value = hit->spot == Spot_Shape ? l.bar : l.team;
        if ( value != ( hit->value == 1 ) )
        {
            REAL rx, ry;
            BoxOf( selected_, rx, ry );
            value = hit->value == 1;
            MoveTo( selected_, rx, ry );
            uMenu::MenuSound( uMenu::Sound_Adjust );
        }
        break;
    }
    default:
        break;
    }
}

void gHudEditPage::DragTo( REAL x, REAL y )
{
    if ( !moved_ && ( x - pressX_ ) * ( x - pressX_ ) + ( y - pressY_ ) * ( y - pressY_ ) < 4 && drag_ != Drag_Slider )
        return;
    moved_ = true;
    switch ( drag_ )
    {
    case Drag_Move:
    {
        REAL rx = x - grabX_, ry = y - grabY_;
        if ( gRclHud::Snap() )
            SnapMove( selected_, rx, ry );
        MoveTo( selected_, rx, ry );
        break;
    }
    case Drag_Resize:
    {
        REAL const reach = sqrtf( ( x - fixedX_ ) * ( x - fixedX_ ) + ( y - fixedY_ ) * ( y - fixedY_ ) );
        Resize( selected_, startSize_ * reach / startReach_, !gRclHud::IsGauge( selected_ ) );
        break;
    }
    case Drag_Slider:
    {
        REAL const f = slider_.r > slider_.l ? ( x - slider_.l ) / ( slider_.r - slider_.l ) : 0;
        REAL const size = sg_sizeLeast + ( sg_sizeMost - sg_sizeLeast ) * ( f < 0 ? 0 : f > 1 ? 1 : f );
        Resize( selected_, size, false );
        break;
    }
    default:
        break;
    }
}

void gHudEditPage::Release()
{
    drag_ = Drag_None;
}

void gHudEditPage::Nudge( REAL dx, REAL dy )
{
    REAL rx, ry;
    BoxOf( selected_, rx, ry );
    MoveTo( selected_, rx + dx, ry + dy );
}

void gHudEditPage::HandleEvent( SDL_Event event )
{
    REAL const scale = Scale();
    switch ( event.type )
    {
    case SDL_MOUSEMOTION:
        mouseX_ = event.motion.x / scale;
        mouseY_ = event.motion.y / scale;
        if ( drag_ != Drag_None )
            DragTo( mouseX_, mouseY_ );
        return;

    case SDL_MOUSEBUTTONDOWN:
        mouseX_ = event.button.x / scale;
        mouseY_ = event.button.y / scale;
        if ( event.button.button == SDL_BUTTON_LEFT )
            Press( mouseX_, mouseY_ );
        else if ( event.button.button == SDL_BUTTON_RIGHT && drag_ == Drag_None )
        {
            Exit();
            uMenu::MenuSound( uMenu::Sound_Back );
        }
        return;

    case SDL_MOUSEBUTTONUP:
        if ( event.button.button == SDL_BUTTON_LEFT )
            Release();
        return;

    case SDL_KEYDOWN:
    {
        SDL_keysym const & key = event.key.keysym;
        REAL const step = ( key.mod & KMOD_SHIFT ) ? 10 : 1;
        switch ( key.sym )
        {
        case SDLK_ESCAPE:
            Exit();
            uMenu::MenuSound( uMenu::Sound_Back );
            return;
        case SDLK_LEFT:  Nudge( -step, 0 ); return;
        case SDLK_RIGHT: Nudge( step, 0 ); return;
        case SDLK_UP:    Nudge( 0, -step ); return;
        case SDLK_DOWN:  Nudge( 0, step ); return;
        case SDLK_TAB:
            selected_ = ( selected_ + ( ( key.mod & KMOD_SHIFT ) ? gRclHud::Block_Count - 1 : 1 ) ) % gRclHud::Block_Count;
            uMenu::MenuSound( uMenu::Sound_Move );
            return;
        default:
            break;
        }
        // the screenshot key still takes a picture
        if ( key.sym > 0 && key.sym < SDLK_NEWLAST && keymap[ key.sym ] && keymap[ key.sym ]->act &&
             std::string( static_cast< char const * >( keymap[ key.sym ]->act->internalName ) ) == "SCREENSHOT" )
            su_HandleEvent( event, false );
        return;
    }

    default:
        return;
    }
}

}

// what /ui in chat opens (ePlayer.cpp; gRclHud.cpp hands it over, so this
// file is linked)
void sg_HudEditPage()
{
    gHudEditPage page;
    page.Enter();
}

#endif
