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

#include "gRclHud.h"

#include "defs.h"
#include "tConfiguration.h"

#include <math.h>
#include <sstream>
#include <string>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

// The RCL HUD. Jamie, 2026-10-25: "lets do the ingame UI i want the rubber and
// speed to be like weakaura bars around the cycle that are editable with /ui
// to move blocks around"; then, on the mock (rcl-cfg/client-ui/hud-mock),
// "build the hud bars and /ui". The look and the numbers are the mock's
// (hud_mock.py), in logical pixels (a 1080-line window's pixels; the theme's
// unit): the ring's radius 54, its arcs 6 wide with a dark track and a soft
// glow, the speed beside it, chips at the top right, the map in a panel at
// the bottom right, the chat lines at the top left without a band.
//
// Fairness: the ring shows the player's own cycle only. Another cycle's
// rubber is shown only to a spectator (on no team) and only with
// RCL_HUD_WATCHED 1; it is off by default. Nothing here changes play: it
// reads the cycle and draws.

namespace
{
using namespace gRclHud;

// ---------------------------------------------------------------- settings

int  sg_rclHud = 1;         // 1 the RCL HUD, 0 the classic one
bool sg_rclHudWatched = false;
bool sg_rclHudSnap = true;

struct BlockInfo
{
    char const * name;
    Layout layout;          // the default
};

// screen blocks: x, y are from the screen's edge (or middle) to the block's
BlockInfo const sg_info[ Block_Count ] =
{
    //              shown  bike   ax  ay   x     y     size  bar    team
    { "rubber",   { true,  true,   0,  0,   0,    0,   1,    false, false } },
    { "speed",    { true,  true,   0,  0,   0,    0,   1,    false, false } },
    { "brakes",   { true,  true,   0,  0,   0,    0,   1,    false, false } },
    { "chat",     { true,  false, -1, -1,  36,   21,   1,    false, false } },
    { "score",    { true,  false,  1, -1, 206,   24,   1,    false, false } },
    { "alive",    { true,  false,  1, -1, 128,   24,   1,    false, false } },
    { "ping",     { true,  false,  1, -1,  42,   24,   1,    false, false } },
    { "fastest",  { false, false,  1, -1,  42,  100,   1,    false, false } },
    { "fps",      { true,  false,  1, -1, 292,   24,   1,    false, false } },
    { "minimap",  { true,  false,  1,  1,  24,   24,   1,    false, false } },
};

// a chip's width (logical px at size 1); the text is centred in it
REAL ChipWidth( int block )
{
    switch ( block )
    {
    case Block_Score:   return 78;
    case Block_Alive:   return 70;
    case Block_Ping:    return 78;
    case Block_Fps:     return 86;
    case Block_Fastest: return 170;
    default:            return 80;
    }
}

REAL const sg_ringRadius = 54;      // the mock's 66 px at 1320 lines
REAL const sg_chipHeight = 30;
REAL const sg_chipText   = 18;
REAL const sg_chatText   = 18;
REAL const sg_chatWidth  = 600;
REAL const sg_mapSide    = 256;

Layout sg_layout[ Block_Count ];
tString sg_line[ Block_Count ];

tString Format( int block, Layout const & l )
{
    std::ostringstream s;
    s << ( l.shown ? "on" : "off" ) << ' ' << ( l.bike ? "bike" : "screen" ) << ' ';
    char buffer[64];
    if ( l.bike )
        snprintf( buffer, sizeof( buffer ), "%.1f %.1f", l.x, l.y );
    else
        snprintf( buffer, sizeof( buffer ), "%c%.1f %c%.1f",
                  l.alignX < 0 ? 'l' : l.alignX > 0 ? 'r' : 'c', l.x,
                  l.alignY < 0 ? 't' : l.alignY > 0 ? 'b' : 'm', l.y );
    s << buffer;
    snprintf( buffer, sizeof( buffer ), " %.2f", l.size );
    s << buffer;
    if ( IsGauge( block ) )
        s << ' ' << ( l.bar ? "bar" : "arc" ) << ' ' << ( l.team ? "team" : "fade" );
    return tString( s.str().c_str() );
}

// a coordinate: a plain number, or for the screen an edge's letter before it
bool ReadCoordinate( std::string const & token, char const * letters, int & align, REAL & value )
{
    if ( token.empty() )
        return false;
    size_t start = 0;
    char const * at = strchr( letters, token[0] );
    if ( at && *at )
    {
        align = int( at - letters ) - 1;
        start = 1;
    }
    char * end = 0;
    double const v = strtod( token.c_str() + start, &end );
    if ( !end || *end != '\0' || end == token.c_str() + start || !( v == v ) )
        return false;
    value = REAL( v );
    return true;
}

void Parse( int block )
{
    Layout l = sg_info[ block ].layout;
    std::istringstream s( std::string( static_cast< char const * >( sg_line[ block ] ) ) );
    std::string token;
    bool ok = true;
    if ( s >> token )
        l.shown = !( token == "off" || token == "0" || token == "hide" );
    if ( ok && s >> token )
    {
        if ( token == "bike" )
            l.bike = true;
        else if ( token == "screen" )
            l.bike = false;
        else
            ok = false;
    }
    if ( ok && s >> token )
    {
        int align = l.bike ? 0 : -1;
        ok = ReadCoordinate( token, "lcr", align, l.x );
        if ( !l.bike )
            l.alignX = align;
    }
    if ( ok && s >> token )
    {
        int align = l.bike ? 0 : -1;
        ok = ReadCoordinate( token, "tmb", align, l.y );
        if ( !l.bike )
            l.alignY = align;
    }
    if ( ok && s >> token )
    {
        REAL size = 1;
        int dummy = 0;
        if ( ReadCoordinate( token, "", dummy, size ) && size > .2f && size < 6 )
            l.size = size;
    }
    if ( ok && s >> token )
        l.bar = token == "bar";
    if ( ok && s >> token )
        l.team = token == "team";
    if ( !ok )
        l = sg_info[ block ].layout;
    sg_layout[ block ] = l;
}

// One setting a block: "on bike 0.0 0.0 1.00 arc fade",
// "on screen r42.0 t24.0 1.00". Read whole lines; an empty one changes nothing.
class gHudBlockConf: public tConfItemLine
{
public:
    gHudBlockConf( char const * title, tString & line, int block )
        : tConfItemBase( title ), tConfItemLine( title, line ), block_( block )
    {
        sg_layout[ block ] = sg_info[ block ].layout;
        line = Format( block, sg_layout[ block ] );
    }

    virtual void ReadVal( std::istream & s )
    {
        tString const before( sg_line[ block_ ] );
        tConfItemLine::ReadVal( s );
        if ( sg_line[ block_ ].Len() <= 1 )
            sg_line[ block_ ] = before;
        Parse( block_ );
    }

private:
    int block_;
};

#ifndef DEDICATED
static tConfItem< int >  sg_rclHudConf( "RCL_HUD", sg_rclHud );
static tConfItem< bool > sg_rclHudWatchedConf( "RCL_HUD_WATCHED", sg_rclHudWatched );
static tConfItem< bool > sg_rclHudSnapConf( "RCL_HUD_SNAP", sg_rclHudSnap );
static gHudBlockConf sg_rubberConf( "RCL_HUD_RUBBER", sg_line[ Block_Rubber ], Block_Rubber );
static gHudBlockConf sg_speedConf( "RCL_HUD_SPEED", sg_line[ Block_Speed ], Block_Speed );
static gHudBlockConf sg_brakesConf( "RCL_HUD_BRAKES", sg_line[ Block_Brakes ], Block_Brakes );
static gHudBlockConf sg_chatConf( "RCL_HUD_CHAT", sg_line[ Block_Chat ], Block_Chat );
static gHudBlockConf sg_scoreConf( "RCL_HUD_SCORE", sg_line[ Block_Score ], Block_Score );
static gHudBlockConf sg_aliveConf( "RCL_HUD_ALIVE", sg_line[ Block_Alive ], Block_Alive );
static gHudBlockConf sg_pingConf( "RCL_HUD_PING", sg_line[ Block_Ping ], Block_Ping );
static gHudBlockConf sg_fastestConf( "RCL_HUD_FASTEST", sg_line[ Block_Fastest ], Block_Fastest );
static gHudBlockConf sg_fpsConf( "RCL_HUD_FPS", sg_line[ Block_Fps ], Block_Fps );
static gHudBlockConf sg_minimapConf( "RCL_HUD_MINIMAP", sg_line[ Block_Minimap ], Block_Minimap );
#endif
}

// ------------------------------------------------------------ the model

bool gRclHud::Enabled() { return sg_rclHud != 0; }

char const * gRclHud::Name( int block )
{
    return block >= 0 && block < Block_Count ? sg_info[ block ].name : "";
}

bool gRclHud::IsGauge( int block )
{
    return block == Block_Rubber || block == Block_Speed || block == Block_Brakes;
}

gRclHud::Layout & gRclHud::Get( int block ) { return sg_layout[ block ]; }
gRclHud::Layout gRclHud::Default( int block ) { return sg_info[ block ].layout; }
bool & gRclHud::Snap() { return sg_rclHudSnap; }

void gRclHud::Changed( int block )
{
    sg_line[ block ] = Format( block, sg_layout[ block ] );
}

void gRclHud::ResetAll()
{
    for ( int i = 0; i < Block_Count; ++i )
    {
        sg_layout[ i ] = sg_info[ i ].layout;
        Changed( i );
    }
}

#ifndef DEDICATED

#include "eCamera.h"
#include "ePlayer.h"
#include "eTimer.h"
#include "gCycle.h"
#include "gHud.h"
#include "gHudMap.h"
#include "rConsole.h"
#include "rDisplayList.h"
#include "rFont.h"
#include "rGL.h"
#include "rRender.h"
#include "rScreen.h"
#include "rUiFont.h"
#include "rViewport.h"
#include "tRecorder.h"
#include "tSysTime.h"
#include "uRclTheme.h"

#include <time.h>

extern bool stc_forbidHudMap;

int sg_HudMapMode();                // gHud.cpp: HUD_MAP

// /ui (gHudEditPage.cpp): what the chat line opens
void sg_HudEditPage();
static struct gHudEditPageHook
{
    gHudEditPageHook(){ se_hudEditPage = &sg_HudEditPage; }
} sg_hudEditPageHook;

namespace
{
using namespace uRclTheme;
using gRclHud::Layout;  // not the theme's
using gRclHud::Box;
typedef uRclTheme::Color Colour;

// ---------------------------------------------------------- the palette

Colour const sg_lime    = { 238 / 255.f, 1, 65 / 255.f };
Colour const sg_amber   = { 250 / 255.f, 178 / 255.f, 25 / 255.f };
Colour const sg_red     = { 230 / 255.f, 70 / 255.f, 60 / 255.f };
Colour const sg_blue    = { 130 / 255.f, 220 / 255.f, 1 };
Colour const sg_blueInk = { 200 / 255.f, 240 / 255.f, 1 };
Colour const sg_brake   = { 190 / 255.f, 190 / 255.f, 200 / 255.f };
Colour const sg_black   = { 0, 0, 0 };

// ---------------------------------------------- where the cycle is drawn

// Noted while the world is drawn, for each local player: their own cycle
// and the one their camera follows, where on the screen (0..1 from the top
// left) and in which HUD frame.
struct Seen
{
    gCycle const * cycle;
    unsigned frame;
    REAL fx, fy;
};
Seen sg_own[ MAX_PLAYERS ], sg_watched[ MAX_PLAYERS ];
unsigned sg_frame = 1;

bool Fresh( Seen const & seen, gCycle const * cycle )
{
    return cycle && seen.cycle == cycle && seen.frame == sg_frame;
}

// where the ring stands in /ui when there is no cycle to put it round
REAL const sg_standInX = .5f, sg_standInY = .584f;

// ------------------------------------------------- values, eased a little

// A single frame's jump (a sync from the server) is softened, not followed
// for long: the eased value is less than two frames behind at 120 Hz.
REAL const sg_easeTime = .010f;

struct Eased
{
    gCycle const * cycle;
    double at;
    REAL rubber, speed, brakes;
};
Eased sg_eased[ MAX_PLAYERS ];

void Ease( Eased & e, gCycle const * cycle, REAL rubber, REAL speed, REAL brakes, REAL speedRange )
{
    double const now = tSysTimeFloat();
    if ( e.cycle != cycle || now - e.at > .25 || now < e.at )
    {
        e.cycle = cycle;
        e.rubber = rubber;
        e.speed = speed;
        e.brakes = brakes;
        e.at = now;
        return;
    }
    REAL const k = 1 - expf( -REAL( now - e.at ) / sg_easeTime );
    e.at = now;
    // a big change (a new round, a respawn) is taken at once
    e.rubber = fabsf( rubber - e.rubber ) > .3f ? rubber : e.rubber + ( rubber - e.rubber ) * k;
    e.brakes = fabsf( brakes - e.brakes ) > .3f ? brakes : e.brakes + ( brakes - e.brakes ) * k;
    e.speed = fabsf( speed - e.speed ) > .3f * speedRange ? speed : e.speed + ( speed - e.speed ) * k;
}

// ------------------------------------------------------- one draw batch

// The other shapes (the map's panel, /ui's outlines) go into one vertex array
// and out in one call: triangles with a colour at each corner, in field
// coordinates.
struct HudVertex
{
    float x, y, r, g, b, a;
};
std::vector< HudVertex > sg_batch;

inline void Put( REAL lx, REAL ly, Colour const & c, REAL alpha )
{
    HudVertex const v = { float( X( lx ) ), float( Y( ly ) ), c.r, c.g, c.b, float( alpha ) };
    sg_batch.push_back( v );
}

void Flush()
{
    if ( sg_batch.empty() )
        return;
    RenderEnd();
    glDisable( GL_TEXTURE_2D );
    glShadeModel( GL_SMOOTH );
    glEnableClientState( GL_VERTEX_ARRAY );
    glEnableClientState( GL_COLOR_ARRAY );
    glVertexPointer( 2, GL_FLOAT, sizeof( HudVertex ), &sg_batch[0].x );
    glColorPointer( 4, GL_FLOAT, sizeof( HudVertex ), &sg_batch[0].r );
    glDrawArrays( GL_TRIANGLES, 0, GLsizei( sg_batch.size() ) );
    glDisableClientState( GL_COLOR_ARRAY );
    glDisableClientState( GL_VERTEX_ARRAY );
    // as sr_ResetRenderState left it (asking GL would wait for the driver)
    glShadeModel( sr_smoothShading ? GL_SMOOTH : GL_FLAT );
    sg_batch.clear();
}

// one real pixel, in logical px
inline REAL OnePixel() { return 1 / Scale(); }

// a quad from four corners, each with its alpha
void Quad( REAL x0, REAL y0, REAL a0, REAL x1, REAL y1, REAL a1,
           REAL x2, REAL y2, REAL a2, REAL x3, REAL y3, REAL a3, Colour const & c )
{
    Put( x0, y0, c, a0 ); Put( x1, y1, c, a1 ); Put( x2, y2, c, a2 );
    Put( x0, y0, c, a0 ); Put( x2, y2, c, a2 ); Put( x3, y3, c, a3 );
}

void Rect( REAL l, REAL t, REAL r, REAL b, Colour const & c, REAL alpha )
{
    Quad( l, t, alpha, r, t, alpha, r, b, alpha, l, b, alpha, c );
}

// A line along which a gauge runs: an arc (angles in degrees, counter-
// clockwise from the right, y up as on paper) or a straight piece.
struct Path
{
    bool arc;
    REAL cx, cy, r, a0, a1;
    REAL x0, y0, x1, y1;

    static Path Arc( REAL cx, REAL cy, REAL r, REAL a0, REAL a1 )
    {
        Path p = { true, cx, cy, r, a0, a1, 0, 0, 0, 0 };
        return p;
    }
    static Path Line( REAL x0, REAL y0, REAL x1, REAL y1 )
    {
        Path p = { false, 0, 0, 0, 0, 0, x0, y0, x1, y1 };
        return p;
    }

    int Steps( REAL t0, REAL t1 ) const
    {
        if ( !arc )
            return 1;
        int const n = int( fabsf( ( a1 - a0 ) * ( t1 - t0 ) ) / 2.5f ) + 1;
        return n < 2 ? 2 : n;
    }

    // the point at t (0..1) and the way out from the line there
    void At( REAL t, REAL & x, REAL & y, REAL & nx, REAL & ny ) const
    {
        if ( arc )
        {
            REAL const a = ( a0 + ( a1 - a0 ) * t ) * REAL( M_PI / 180 );
            nx = cosf( a );
            ny = -sinf( a );
            x = cx + r * nx;
            y = cy + r * ny;
            return;
        }
        x = x0 + ( x1 - x0 ) * t;
        y = y0 + ( y1 - y0 ) * t;
        REAL const len = sqrtf( ( x1 - x0 ) * ( x1 - x0 ) + ( y1 - y0 ) * ( y1 - y0 ) );
        nx = len > 0 ? -( y1 - y0 ) / len : 0;
        ny = len > 0 ? ( x1 - x0 ) / len : 1;
    }
};

// a band along a path from d0 to d1 away from it, from t0 to t1 along it,
// its alpha going from alpha0 at d0 to alpha1 at d1
void Ribbon( Path const & path, REAL t0, REAL t1, REAL d0, REAL d1, Colour const & c, REAL alpha0, REAL alpha1 )
{
    int const n = path.Steps( t0, t1 );
    REAL px = 0, py = 0, pnx = 0, pny = 0;
    path.At( t0, px, py, pnx, pny );
    for ( int i = 1; i <= n; ++i )
    {
        REAL x, y, nx, ny;
        path.At( t0 + ( t1 - t0 ) * i / n, x, y, nx, ny );
        Quad( px + pnx * d0, py + pny * d0, alpha0, x + nx * d0, y + ny * d0, alpha0,
              x + nx * d1, y + ny * d1, alpha1, px + pnx * d1, py + pny * d1, alpha1, c );
        px = x; py = y; pnx = nx; pny = ny;
    }
}

// a solid stroke halfWidth either side of the path, its long edges soft by a pixel
void Stroke( Path const & path, REAL t0, REAL t1, REAL halfWidth, Colour const & c, REAL alpha )
{
    REAL const f = OnePixel() * .5f;
    if ( !sr_alphaBlend )
    {
        Ribbon( path, t0, t1, -halfWidth, halfWidth, c, 1, 1 );
        return;
    }
    Ribbon( path, t0, t1, -halfWidth + f, halfWidth - f, c, alpha, alpha );
    Ribbon( path, t0, t1, halfWidth - f, halfWidth + f, c, alpha, 0 );
    Ribbon( path, t0, t1, -halfWidth + f, -halfWidth - f, c, alpha, 0 );
}

// a convex shape from its outline (clockwise or not) with soft edges
void Convex( std::vector< REAL > const & xs, std::vector< REAL > const & ys,
             std::vector< REAL > const & nxs, std::vector< REAL > const & nys,
             REAL cx, REAL cy, Colour const & c, REAL alpha )
{
    size_t const n = xs.size();
    REAL const f = sr_alphaBlend ? OnePixel() * .5f : 0;
    for ( size_t i = 0; i < n; ++i )
    {
        size_t const j = ( i + 1 ) % n;
        REAL const ix = xs[i] - nxs[i] * f, iy = ys[i] - nys[i] * f;
        REAL const jx = xs[j] - nxs[j] * f, jy = ys[j] - nys[j] * f;
        Put( cx, cy, c, alpha ); Put( ix, iy, c, alpha ); Put( jx, jy, c, alpha );
        if ( f > 0 )
            Quad( ix, iy, alpha, jx, jy, alpha, xs[j] + nxs[j] * f, ys[j] + nys[j] * f, 0,
                  xs[i] + nxs[i] * f, ys[i] + nys[i] * f, 0, c );
    }
}

void Rounded( REAL l, REAL t, REAL r, REAL b, REAL radius, Colour const & c, REAL alpha )
{
    REAL const most = ( r - l < b - t ? r - l : b - t ) * .5f;
    if ( radius > most )
        radius = most;
    if ( radius < 0 )
        radius = 0;
    std::vector< REAL > xs, ys, nxs, nys;
    // the corners' centres, clockwise on the screen from the top right
    REAL const ccx[4] = { r - radius, r - radius, l + radius, l + radius };
    REAL const ccy[4] = { t + radius, b - radius, b - radius, t + radius };
    REAL const start[4] = { -90, 0, 90, 180 };
    int const steps = 6;
    for ( int k = 0; k < 4; ++k )
        for ( int i = 0; i <= steps; ++i )
        {
            REAL const a = ( start[k] + 90.f * i / steps ) * REAL( M_PI / 180 );
            REAL const nx = cosf( a ), ny = sinf( a );
            xs.push_back( ccx[k] + radius * nx );
            ys.push_back( ccy[k] + radius * ny );
            nxs.push_back( nx );
            nys.push_back( ny );
        }
    Convex( xs, ys, nxs, nys, ( l + r ) * .5f, ( t + b ) * .5f, c, alpha );
}

// ---------------------------------------------------------- text

void Write( REAL x, REAL y, REAL size, int weight, Colour const & c, REAL alpha, char const * text, int align, bool shadow )
{
    Flush();
    bool const was = rTextField::GetSoftShadow();
    rTextField::SetSoftShadow( shadow );
    Text( X( x ), Y( y ), size, weight, c, alpha, text, align );
    rTextField::SetSoftShadow( was );
}

REAL Width( char const * text, REAL size, int weight )
{
    return TextWidth( text, size, weight ) / W( 1 );
}

// ----------------------------------------------------------- the blocks

Box RelativeBox( int block, Layout const & l )
{
    REAL const s = l.size;
    REAL const R = sg_ringRadius * s;
    Box b = { 0, 0, 0, 0 };
    switch ( block )
    {
    case Block_Rubber:
        if ( l.bar ) { b.l = -R - 10 * s; b.t = -.8f * R - 8 * s; b.r = -R + 10 * s; b.b = .8f * R + 8 * s; }
        else         { b.l = -R - 10 * s; b.t = -R - 5 * s;       b.r = -8 * s;      b.b = R + 5 * s; }
        break;
    case Block_Speed:
        if ( l.bar ) { b.l = R - 10 * s; b.t = -.8f * R - 8 * s; b.r = R + 52 * s; b.b = .8f * R + 8 * s; }
        else         { b.l = 8 * s;      b.t = -R - 5 * s;       b.r = R + 52 * s; b.b = R + 5 * s; }
        break;
    case Block_Brakes:
        if ( l.bar ) { b.l = -30 * s; b.r = 30 * s; }
        else         { b.l = -28 * s; b.r = 28 * s; }
        b.t = R + 2 * s; b.b = R + 18 * s;
        break;
    case Block_Chat:
    {
        // as many lines as the console shows
        int lines = sr_con.Height();
        lines = lines < 3 ? 3 : lines > 12 ? 12 : lines;
        REAL const w = sg_chatWidth * s, h = ( lines * sg_chatText / rUiFont::emPerCell + 12 ) * s;
        b.l = -w * .5f; b.r = w * .5f; b.t = -h * .5f; b.b = h * .5f;
        break;
    }
    case Block_Minimap:
        b.l = b.t = -sg_mapSide * .5f * s;
        b.r = b.b = sg_mapSide * .5f * s;
        break;
    default:
        b.l = -ChipWidth( block ) * .5f * s; b.r = -b.l;
        b.t = -sg_chipHeight * .5f * s; b.b = -b.t;
        break;
    }
    return b;
}

// ------------------------------------------- what the chips and gauges show

gCycle * Subject( ePlayer * player, bool & own )
{
    own = false;
    if ( !player || !player->netPlayer )
        return 0;
    ePlayerNetID * me = player->netPlayer;
    gCycle * mine = dynamic_cast< gCycle * >( me->Object() );
    if ( mine && mine->Alive() )
    {
        own = true;
        return mine;
    }
    // only a spectator, and only when asked for, sees another cycle's gauges
    if ( sg_rclHudWatched && !me->CurrentTeam() && player->cam )
    {
        gCycle * watched = dynamic_cast< gCycle * >( player->cam->Center() );
        if ( watched && watched->Alive() )
            return watched;
    }
    return 0;
}

Colour Lifted( gRealColor const & c )
{
    Colour out = { c.r, c.g, c.b };
    for ( int i = 0; i < 12 && .2126f * out.r + .7152f * out.g + .0722f * out.b < .35f; ++i )
    {
        out.r += ( 1 - out.r ) * .15f;
        out.g += ( 1 - out.g ) * .15f;
        out.b += ( 1 - out.b ) * .15f;
    }
    return out;
}

Colour Fade( REAL value, Colour const & plenty )
{
    if ( value < .2f )
        return sg_red;
    if ( value < .5f )
        return sg_amber;
    return plenty;
}

struct Values
{
    REAL rubber, speed, brakes, speedRange;
    Colour team;
};

// ------------------------------------------- what is drawn the same again

// Building the ring's shapes and laying out text every frame cost a fifth of
// a millisecond. So a gauge's shape is made once for its size (Mesh) and
// moved to where the cycle is; text and chips are kept in display lists
// that are made again only when what they show, or where, changes.

// A display list and what it was made for: a plain struct of values, set to
// zero before it is filled so that it compares byte for byte. (Writing the
// values out as text to compare them cost more than drawing.)
struct Kept
{
    rDisplayListInkSensitive list;
    std::vector< char > made;

    // true when the caller has to draw, into the list
    bool Draw( void const * what, size_t size )
    {
        char const * const bytes = static_cast< char const * >( what );
        if ( made.size() != size || memcmp( &made[0], bytes, size ) != 0 )
        {
            made.assign( bytes, bytes + size );
            list.Clear();
        }
        return !list.Call();
    }
    void Forget()
    {
        made.clear();
    }
};

// the shading sr_ResetRenderState leaves, put back after the HUD's shapes
// (asking GL for it would wait for the driver)
void RestoreShading()
{
    glShadeModel( sr_smoothShading ? GL_SMOOTH : GL_FLAT );
}

// Drawing in logical px round a point put on a whole pixel; translation
// only, for text, or scaled too, for the shapes made in logical px.
void BeginAt( REAL x, REAL y, bool scaled )
{
    Flush();
    RenderEnd();
    REAL const k = Scale();
    REAL const px = floorf( x * k + .5f ) / k, py = floorf( y * k + .5f ) / k;
    ModelMatrix();
    glPushMatrix();
    glTranslatef( W( px ), -H( py ), 0 );
    if ( scaled )
    {
        glTranslatef( -1, 1, 0 );
        glScalef( W( 1 ), -H( 1 ), 1 );
    }
}

void EndAt()
{
    RenderEnd();
    ModelMatrix();
    glPopMatrix();
}

// A band along a path, made once: at each of its steps, vertices at the same
// offsets across it, in logical px round the gauge's point.
struct Strip
{
    std::vector< float > xy, rgba;
    std::vector< unsigned short > index;
    int across, steps;
    Colour colour;      // what rgba was written for
    REAL alpha;
    Strip(): across( 0 ), steps( 0 ), alpha( -1 ) { colour.r = colour.g = colour.b = -1; }
};

void BuildStrip( Strip & s, Path const & path, int steps, REAL const * offsets, int across )
{
    s.xy.clear();
    s.index.clear();
    s.rgba.clear();
    s.across = across;
    s.steps = steps;
    s.alpha = -1;
    for ( int i = 0; i <= steps; ++i )
    {
        REAL x, y, nx, ny;
        path.At( REAL( i ) / steps, x, y, nx, ny );
        for ( int k = 0; k < across; ++k )
        {
            s.xy.push_back( float( x + nx * offsets[k] ) );
            s.xy.push_back( float( y + ny * offsets[k] ) );
        }
    }
    for ( int i = 0; i < steps; ++i )
        for ( int k = 0; k + 1 < across; ++k )
        {
            unsigned short const a = static_cast< unsigned short >( i * across + k );
            unsigned short const quad[6] = { a, static_cast< unsigned short >( a + 1 ), static_cast< unsigned short >( a + across + 1 ),
                                             a, static_cast< unsigned short >( a + across + 1 ), static_cast< unsigned short >( a + across ) };
            s.index.insert( s.index.end(), quad, quad + 6 );
        }
}

// its colours, written again only when they change: per offset a colour and an alpha
void ColourStrip( Strip & s, Colour const * colours, REAL const * weights, REAL alpha )
{
    if ( s.alpha == alpha && s.colour.r == colours[0].r && s.colour.g == colours[0].g && s.colour.b == colours[0].b )
        return;
    s.alpha = alpha;
    s.colour = colours[0];
    s.rgba.resize( size_t( s.steps + 1 ) * s.across * 4 );
    float * out = &s.rgba[0];
    for ( int i = 0; i <= s.steps; ++i )
        for ( int k = 0; k < s.across; ++k )
        {
            *out++ = colours[k].r;
            *out++ = colours[k].g;
            *out++ = colours[k].b;
            *out++ = float( weights[k] * alpha );
        }
}

// the first steps of it
void DrawStrip( Strip const & s, int steps )
{
    if ( steps > s.steps )
        steps = s.steps;
    if ( steps <= 0 || s.rgba.empty() )
        return;
    glVertexPointer( 2, GL_FLOAT, 0, &s.xy[0] );
    glColorPointer( 4, GL_FLOAT, 0, &s.rgba[0] );
    glDrawElements( GL_TRIANGLES, steps * ( s.across - 1 ) * 6, GL_UNSIGNED_SHORT, &s.index[0] );
}

// a gauge's shape: its track the whole way, and its fill, drawn as far as it
// goes; each kept in a display list until its colour or its length changes
struct GaugeMesh
{
    bool built, bar;
    REAL size, scale;
    Strip track, fill;
    Kept trackList, fillList;
    GaugeMesh(): built( false ), bar( false ), size( 0 ), scale( 0 ) {}
};
GaugeMesh sg_meshes[3];
Kept sg_speedNumber;

// the line a gauge runs along, round its point, in logical px
Path GaugePath( int block, bool bar, REAL s )
{
    REAL const R = sg_ringRadius * s;
    switch ( block )
    {
    case Block_Rubber:
        return bar ? Path::Line( -R, -.8f * R, -R, .8f * R ) : Path::Arc( 0, 0, R, 115, 245 );
    case Block_Speed:
        return bar ? Path::Line( R, -.8f * R, R, .8f * R ) : Path::Arc( 0, 0, R, 65, -65 );
    default:
        return bar ? Path::Line( -26 * s, R + 10 * s, 26 * s, R + 10 * s ) : Path::Arc( 0, 0, R + 10 * s, 250, 290 );
    }
}

GaugeMesh & Mesh( int block, Layout const & l )
{
    GaugeMesh & m = sg_meshes[ block - Block_Rubber ];
    if ( m.built && m.bar == l.bar && m.size == l.size && m.scale == Scale() )
        return m;
    m.built = true;
    m.bar = l.bar;
    m.size = l.size;
    m.scale = Scale();
    m.trackList.Forget();
    m.fillList.Forget();

    REAL const s = l.size;
    bool const brakes = block == Block_Brakes;
    REAL const half = ( brakes ? 1.25f : 3 ) * s, glow = ( brakes ? 3 : 5 ) * s;
    REAL const f = OnePixel() * .5f;     // a soft edge, a pixel wide
    REAL const unit = half / 3;
    REAL edge = 1.7f * ( unit > .34f ? unit : .34f );
    if ( edge < 2.5f * f )
        edge = 2.5f * f;
    Path const path = GaugePath( block, l.bar, s );
    int const steps = l.bar ? 100 : int( fabsf( path.a1 - path.a0 ) + .5f );   // a degree a step
    // the track: a dark band round a pale core
    REAL const track[8] = { -half - edge - f, -half - edge + f, -half - f, -half + f, half - f, half + f, half + edge - f, half + edge + f };
    BuildStrip( m.track, path, steps, track, 8 );
    // the fill: solid, its edges soft, a glow outside them
    REAL const fill[6] = { -half - glow, -half - f, -half + f, half - f, half + f, half + glow };
    BuildStrip( m.fill, path, steps, fill, 6 );
    return m;
}

void DrawGauge( int block, Layout const & l, REAL cx, REAL cy, Values const & v, REAL alpha )
{
    REAL fraction = 0;
    Colour c = sg_blue;
    switch ( block )
    {
    case Block_Rubber:
        c = l.team ? v.team : Fade( v.rubber, sg_lime );
        fraction = v.rubber;
        break;
    case Block_Speed:
        c = l.team ? v.team : sg_blue;
        fraction = v.speedRange > 0 ? v.speed / v.speedRange : 0;
        break;
    default:
        c = l.team ? v.team : Fade( v.brakes, sg_brake );
        fraction = v.brakes;
        break;
    }
    fraction = fraction < 0 ? 0 : fraction > 1 ? 1 : fraction;

    GaugeMesh & m = Mesh( block, l );
    int const steps = int( fraction * m.fill.steps + .5f );

    BeginAt( cx, cy, true );
    glDisable( GL_TEXTURE_2D );
    glShadeModel( GL_SMOOTH );
    // without blending, the soft parts are left out rather than drawn solid
    if ( !sr_alphaBlend )
    {
        glEnable( GL_ALPHA_TEST );
        glAlphaFunc( GL_GREATER, .5f );
    }
    // the track: black with a pale core over it (.15 white over .55 black)
    float const trackKey = float( alpha );
    if ( m.trackList.Draw( &trackKey, sizeof( trackKey ) ) )
    {
        rDisplayListFiller filler( m.trackList.list );
        Colour const grey = { .243f, .243f, .243f };
        Colour const colours[8] = { sg_black, sg_black, sg_black, grey, grey, sg_black, sg_black, sg_black };
        REAL const weights[8] = { 0, .55f, .55f, .62f, .62f, .55f, .55f, 0 };
        ColourStrip( m.track, colours, weights, alpha );
        glEnableClientState( GL_VERTEX_ARRAY );
        glEnableClientState( GL_COLOR_ARRAY );
        DrawStrip( m.track, m.track.steps );
        glDisableClientState( GL_COLOR_ARRAY );
        glDisableClientState( GL_VERTEX_ARRAY );
    }
    // the fill, as far as it goes
    struct { int steps; float r, g, b, alpha; } fillKey;
    memset( &fillKey, 0, sizeof( fillKey ) );
    fillKey.steps = steps;
    fillKey.r = c.r;
    fillKey.g = c.g;
    fillKey.b = c.b;
    fillKey.alpha = float( alpha );
    if ( m.fillList.Draw( &fillKey, sizeof( fillKey ) ) )
    {
        rDisplayListFiller filler( m.fillList.list );
        Colour const colours[6] = { c, c, c, c, c, c };
        REAL const weights[6] = { 0, .27f, 1, 1, .27f, 0 };
        ColourStrip( m.fill, colours, weights, alpha );
        glEnableClientState( GL_VERTEX_ARRAY );
        glEnableClientState( GL_COLOR_ARRAY );
        DrawStrip( m.fill, steps );
        glDisableClientState( GL_COLOR_ARRAY );
        glDisableClientState( GL_VERTEX_ARRAY );
    }
    if ( !sr_alphaBlend )
        glDisable( GL_ALPHA_TEST );
    RestoreShading();
    EndAt();

    if ( block == Block_Speed )
    {
        // the number beside it, kept until it or its look changes
        REAL const s = l.size, R = sg_ringRadius * s;
        REAL const dx = R + 12 * s, dy = l.bar ? -.8f * R + 10 * s : -12 * s;
        Colour const ink = l.team ? v.team : sg_blueInk;
        struct { int number; float dx, dy, size, r, g, b, alpha, scale; } key;
        memset( &key, 0, sizeof( key ) );
        key.number = int( v.speed + .5f );
        key.dx = float( dx );
        key.dy = float( dy );
        key.size = float( s );
        key.r = ink.r;
        key.g = ink.g;
        key.b = ink.b;
        key.alpha = float( alpha );
        key.scale = float( Scale() );
        BeginAt( cx, cy, false );
        if ( sg_speedNumber.Draw( &key, sizeof( key ) ) )
        {
            rDisplayListFiller filler( sg_speedNumber.list );
            char number[16];
            snprintf( number, sizeof( number ), "%d", key.number );
            Write( dx, dy, 21 * s, 600, ink, alpha, number, -1, true );
        }
        EndAt();
    }
}

Kept sg_chips[ Block_Count ];

void DrawChip( int block, Box const & b, REAL size, char const * text, Colour const & ink, REAL alpha )
{
    struct { char text[96]; float l, t, r, b, size, ir, ig, ib, alpha, scale; } key;
    memset( &key, 0, sizeof( key ) );
    strncpy( key.text, text, sizeof( key.text ) - 1 );
    key.l = float( b.l );
    key.t = float( b.t );
    key.r = float( b.r );
    key.b = float( b.b );
    key.size = float( size );
    key.ir = ink.r;
    key.ig = ink.g;
    key.ib = ink.b;
    key.alpha = float( alpha );
    key.scale = float( Scale() );
    Flush();
    if ( !sg_chips[ block ].Draw( &key, sizeof( key ) ) )
        return;
    rDisplayListFiller filler( sg_chips[ block ].list );
    REAL const textSize = sg_chipText * size;
    REAL w = Width( text, textSize, 600 ) + 24 * size;
    REAL l = b.l, r = b.r;
    if ( w > r - l )
    {
        REAL const grow = ( w - ( r - l ) ) * .5f;
        l -= grow;
        r += grow;
    }
    Pill( X( l ), Y( b.t ), X( r ), Y( b.b ), canvas, .86f * alpha );
    // on its own dark pill: light even over the pale arena, where text is written in ink
    bool const inked = sr_cleanInk;
    sr_cleanInk = false;
    Write( ( l + r ) * .5f, ( b.t + b.b ) * .5f, textSize, 600, ink, alpha, text, 0, false );
    sr_cleanInk = inked;
}

// the fastest cycle of the round, as the classic HUD keeps it
REAL sg_fastest = 0;
tString sg_fastestName;

void TrackFastest()
{
    if ( se_GameTime() < 0 )
    {
        sg_fastest = 0;
        sg_fastestName = "";
    }
    for ( int i = 0; i < se_PlayerNetIDs.Len(); ++i )
    {
        ePlayerNetID * p = se_PlayerNetIDs[i];
        gCycle * c = dynamic_cast< gCycle * >( p->Object() );
        if ( c && c->Alive() && c->Speed() > sg_fastest )
        {
            sg_fastest = c->Speed();
            sg_fastestName = tColoredString::RemoveColors( p->GetName() );
        }
    }
}

bool ChipText( int block, ePlayerNetID * me, bool edit, char * text, size_t room, Colour & ink )
{
    ink = textPrimary;
    switch ( block )
    {
    case Block_Score:
    {
        if ( !me )
            return false;
        int top = 0;
        for ( int i = 0; i < se_PlayerNetIDs.Len(); ++i )
            if ( se_PlayerNetIDs[i]->TotalScore() > top )
                top = se_PlayerNetIDs[i]->TotalScore();
        snprintf( text, room, "%d  \xb7  %d", me->TotalScore(), top );
        ink = accent;
        return true;
    }
    case Block_Alive:
    {
        if ( !me )
            return false;
        int enemies = 0, friends = 0;
        for ( int i = 0; i < se_PlayerNetIDs.Len(); ++i )
        {
            ePlayerNetID * p = se_PlayerNetIDs[i];
            if ( p->Object() && p->Object()->Alive() )
            {
                if ( p->CurrentTeam() != me->CurrentTeam() )
                    ++enemies;
                else
                    ++friends;
            }
        }
        snprintf( text, room, "%d  v  %d", enemies, friends );
        return true;
    }
    case Block_Ping:
        if ( !me )
            return false;
        snprintf( text, room, "%d ms", int( me->ping * 1000 + .5f ) );
        ink = textSecondary;
        return true;
    case Block_Fastest:
        TrackFastest();
        if ( sg_fastestName.Len() <= 1 )
        {
            if ( !edit )
                return false;
            snprintf( text, room, "fastest" );
        }
        else
            snprintf( text, room, "fastest %s %.1f", static_cast< char const * >( sg_fastestName ), sg_fastest );
        ink = textSecondary;
        return true;
    case Block_Fps:
    {
        // the frame rate, the clock and the recording's time, as the
        // classic corner has them, as far as they are switched on
        std::string line;
        char part[48];
        if ( sr_RecordingTimeOut && tRecorder::IsRunning() )
        {
            snprintf( part, sizeof( part ), "T %.1f", tSysTimeFloat() );
            line += part;
        }
        if ( showTime )
        {
            time_t raw;
            time( &raw );
            struct tm * now = localtime( &raw );
            if ( now )
            {
                if ( show24hour )
                    snprintf( part, sizeof( part ), "%d:%02d", now->tm_hour, now->tm_min );
                else
                    snprintf( part, sizeof( part ), "%d:%02d %s", now->tm_hour % 12 ? now->tm_hour % 12 : 12, now->tm_min, now->tm_hour >= 12 ? "pm" : "am" );
                if ( !line.empty() )
                    line += "  \xb7  ";
                line += part;
            }
        }
        if ( sr_FPSOut || ( edit && line.empty() ) )
        {
            snprintf( part, sizeof( part ), "%d fps", se_FPS() );
            if ( !line.empty() )
                line += "  \xb7  ";
            line += part;
        }
        if ( line.empty() )
            return false;
        snprintf( text, room, "%s", line.c_str() );
        ink = textSecondary;
        return true;
    }
    default:
        return false;
    }
}

bool MinimapOn()
{
    return ( sg_HudMapMode() & 1 ) && !stc_forbidHudMap;
}

Kept sg_mapPanel;

void DrawMinimap( Box const & b, REAL size, REAL alpha )
{
    // the panel, kept until it moves
    float const key[7] = { float( b.l ), float( b.t ), float( b.r ), float( b.b ), float( size ), float( alpha ), float( Scale() ) };
    Flush();
    if ( sg_mapPanel.Draw( key, sizeof( key ) ) )
    {
        rDisplayListFiller filler( sg_mapPanel.list );
        Rounded( b.l, b.t, b.r, b.b, 14 * size, canvas, .86f * alpha );
        Flush();
    }
    REAL const pad = 8 * size;
    gHudMapDrawConf c;
    c.cycleSize = 6;
    c.border = 10;
    c.x = X( b.l + pad );
    c.y = Y( b.b - pad );
    c.w = X( b.r - pad ) - X( b.l + pad );
    c.h = Y( b.t + pad ) - Y( b.b - pad );
    // the box in real pixels: a cycle is cycleSize of them
    c.rw = c.rh = ( b.r - b.l - 2 * pad ) * Scale();
    c.ix = c.iy = .5;
    // brighter than the classic map: lines a little wider, colours lifted
    c.gain = 1.2f;
    c.lift = .12f;
    c.rimAlpha = .18f;
    c.lineWidth = 1.6f * Scale() * size;
    sr_ResetRenderState( true );
    DrawMap( c );
    sr_ResetRenderState( true );
}

// The cycle's place this frame for a local player, in logical px.
bool AnchorOf( ePlayer * player, gCycle const * subject, bool own, REAL & x, REAL & y )
{
    x = sg_standInX * LogicalWidth();
    y = sg_standInY * LogicalHeight();
    if ( !player || !subject )
        return false;
    int const id = player->ID();
    if ( id < 0 || id >= MAX_PLAYERS )
        return false;
    Seen const & seen = own ? sg_own[ id ] : sg_watched[ id ];
    // not drawn this frame (the cockpit camera): the blocks stay where the
    // stand-in point is, so the gauges are still there
    if ( !Fresh( seen, subject ) )
        return false;
    // a cycle beside or behind the picture keeps its blocks on the screen's edge
    REAL const fx = seen.fx < .06f ? .06f : seen.fx > .94f ? .94f : seen.fx;
    REAL const fy = seen.fy < .08f ? .08f : seen.fy > .92f ? .92f : seen.fy;
    x = fx * LogicalWidth();
    y = fy * LogicalHeight();
    return true;
}

bool GameShown()
{
    return se_mainGameTimer && se_mainGameTimer->speed > .9 && se_mainGameTimer->speed < 1.1 &&
           se_mainGameTimer->IsSynced();
}


// One player's HUD. edit: /ui is open: every block, hidden ones faint, the
// gauges round a stand-in point with stand-in values when there is no cycle.
void DrawPlayer( ePlayer * player, bool first, bool edit )
{
    bool own = false;
    gCycle * subject = Subject( player, own );
    REAL ax = 0, ay = 0;
    AnchorOf( player, subject, own, ax, ay );
    ePlayerNetID * me = player ? static_cast< ePlayerNetID * >( player->netPlayer ) : 0;

    // the gauges
    // The speed arc's scale: the classic gauge's (the most walls can make of
    // a cycle), but no more than three times the speed it settles at, which
    // is as fast as play goes: RCL's settings give 180 for 30, where cruising
    // would fill a sixth of the arc; this way it fills a third, as in the mock.
    Values v;
    v.speedRange = gCycleMovement::MaximalSpeed();
    REAL const base = gCycleMovement::BaseSpeed();
    if ( base > 0 && v.speedRange > 3 * base )
        v.speedRange = 3 * base;
    if ( !( v.speedRange > 0 ) )
        v.speedRange = 1;
    if ( subject )
    {
        REAL const rubberMax = sg_rubberCycle;
        REAL rubber = rubberMax > 0 ? 1 - subject->GetRubber() / rubberMax : 0;
        rubber = rubber < 0 ? 0 : rubber > 1 ? 1 : rubber;
        REAL brakes = subject->GetBrakingReservoir();
        brakes = brakes < 0 ? 0 : brakes > 1 ? 1 : brakes;
        Eased & e = sg_eased[ player->ID() >= 0 && player->ID() < MAX_PLAYERS ? player->ID() : 0 ];
        Ease( e, subject, rubber, subject->Speed(), brakes, v.speedRange );
        v.rubber = e.rubber;
        v.speed = e.speed;
        v.brakes = e.brakes;
        v.team = Lifted( subject->color_ );
    }
    else
    {
        v.rubber = .62f;
        v.speed = 30 < v.speedRange ? 30 : v.speedRange * .3f;
        v.brakes = 1;
        v.team = accent;
    }

    bool const hudOn = subby_ShowHUD || edit;
    if ( ( subject && hudOn ) || ( edit && first ) )
    {
        for ( int block = Block_Rubber; block <= Block_Brakes; ++block )
        {
            Layout const & l = sg_layout[ block ];
            if ( !l.shown && !edit )
                continue;
            REAL cx, cy;
            BoxAt( block, l, ax, ay, cx, cy );
            DrawGauge( block, l, cx, cy, v, l.shown ? 1 : .25f );
        }
        Flush();
    }

    // the chips: the first local player's
    if ( !first )
        return;
    for ( int block = Block_Score; block <= Block_Fps; ++block )
    {
        Layout const & l = sg_layout[ block ];
        if ( !l.shown && !edit )
            continue;
        if ( block != Block_Fps && !hudOn )
            continue;
        char text[96];
        Colour ink;
        // in /ui a chip that would not show in play (fps without SHOW_FPS) is faint
        bool const live = ChipText( block, me, false, text, sizeof( text ), ink );
        if ( !live && !( edit && ChipText( block, me, true, text, sizeof( text ), ink ) ) )
            continue;
        REAL cx, cy;
        Box const b = BoxAt( block, l, ax, ay, cx, cy );
        DrawChip( block, b, l.size, text, ink, l.shown && live ? 1 : .3f );
    }
}

void DrawShared( bool edit )
{
    Layout const & l = sg_layout[ Block_Minimap ];
    bool const on = MinimapOn();
    if ( ( l.shown && on ) || edit )
    {
        REAL ax, ay;
        gRclHud::Anchor( ax, ay );
        REAL cx, cy;
        Box const b = BoxAt( Block_Minimap, l, ax, ay, cx, cy );
        DrawMinimap( b, l.size, l.shown && on ? 1 : .3f );
    }
}
}

void gRclHud::NoteCycle( gCycle const * cycle, eCamera const * cam, eCoord const & pos )
{
    if ( !cam || !cam->RenderingMain() || !cycle )
        return;
    ePlayer const * local = cam->LocalPlayer();
    if ( !local )
        return;
    int const id = local->ID();
    if ( id < 0 || id >= MAX_PLAYERS )
        return;
    ePlayerNetID const * owner = cam->Player();
    bool const own = owner && owner->Object() == cycle;
    bool const watched = cam->Center() == cycle;
    if ( !own && !watched )
        return;

    // where the cycle's middle, half a unit up, is in the picture
    GLfloat m[16], p[16];
    GLint vp[4];
    glGetFloatv( GL_MODELVIEW_MATRIX, m );
    glGetFloatv( GL_PROJECTION_MATRIX, p );
    glGetIntegerv( GL_VIEWPORT, vp );
    REAL const wx = pos.x, wy = pos.y, wz = .5f;
    REAL e[4];
    for ( int i = 0; i < 4; ++i )
        e[i] = m[i] * wx + m[4 + i] * wy + m[8 + i] * wz + m[12 + i];
    REAL c[4];
    for ( int i = 0; i < 4; ++i )
        c[i] = p[i] * e[0] + p[4 + i] * e[1] + p[8 + i] * e[2] + p[12 + i] * e[3];
    if ( !( c[3] > 1E-4f ) || sr_renderWidth <= 0 || sr_renderHeight <= 0 )
        return;
    REAL const nx = c[0] / c[3], ny = c[1] / c[3];
    Seen seen;
    seen.cycle = cycle;
    seen.frame = sg_frame;
    seen.fx = ( vp[0] + ( nx + 1 ) * .5f * vp[2] ) / sr_renderWidth;
    seen.fy = 1 - ( vp[1] + ( ny + 1 ) * .5f * vp[3] ) / sr_renderHeight;
    if ( own )
        sg_own[ id ] = seen;
    if ( watched )
        sg_watched[ id ] = seen;
}

bool gRclHud::Anchor( REAL & x, REAL & y )
{
    ePlayer * player = ePlayer::PlayerConfig( sr_viewportBelongsToPlayer[0] );
    bool own = false;
    gCycle * subject = Subject( player, own );
    return AnchorOf( player, subject, own, x, y );
}

gRclHud::Box gRclHud::BoxAt( int block, Layout const & l, REAL anchorX, REAL anchorY, REAL & refX, REAL & refY )
{
    Box const rel = RelativeBox( block, l );
    if ( l.bike )
    {
        refX = anchorX + l.x;
        refY = anchorY + l.y;
    }
    else
    {
        REAL const w = rel.r - rel.l, h = rel.b - rel.t;
        REAL const W = LogicalWidth(), H = LogicalHeight();
        REAL const left = l.alignX < 0 ? l.x : l.alignX > 0 ? W - l.x - w : W * .5f + l.x - w * .5f;
        REAL const top = l.alignY < 0 ? l.y : l.alignY > 0 ? H - l.y - h : H * .5f + l.y - h * .5f;
        refX = left - rel.l;
        refY = top - rel.t;
    }
    Box b = { refX + rel.l, refY + rel.t, refX + rel.r, refY + rel.b };
    return b;
}

gRclHud::Box gRclHud::Relative( int block, Layout const & l )
{
    return RelativeBox( block, l );
}

void gRclHud::PlaceAt( int block, Layout & l, REAL refX, REAL refY, REAL anchorX, REAL anchorY )
{
    if ( l.bike )
    {
        l.x = refX - anchorX;
        l.y = refY - anchorY;
        return;
    }
    Box const rel = RelativeBox( block, l );
    Box const b = { refX + rel.l, refY + rel.t, refX + rel.r, refY + rel.b };
    REAL const W = LogicalWidth(), H = LogicalHeight();
    REAL const cx = ( b.l + b.r ) * .5f, cy = ( b.t + b.b ) * .5f;
    // held from the nearest side, so it keeps its place on another window
    l.alignX = cx < W / 3 ? -1 : cx > W * 2 / 3 ? 1 : 0;
    l.alignY = cy < H / 3 ? -1 : cy > H * 2 / 3 ? 1 : 0;
    l.x = l.alignX < 0 ? b.l : l.alignX > 0 ? W - b.r : cx - W * .5f;
    l.y = l.alignY < 0 ? b.t : l.alignY > 0 ? H - b.b : cy - H * .5f;
}

void gRclHud::Draw()
{
    if ( !sr_glOut )
        return;
    rViewport::s_viewportFullscreen.Select();
    sr_ResetRenderState( true );
    if ( GameShown() )
    {
        rViewportConfiguration * config = rViewportConfiguration::CurrentViewportConfiguration();
        for ( int viewport = config->num_viewports - 1; viewport >= 0; --viewport )
            DrawPlayer( ePlayer::PlayerConfig( sr_viewportBelongsToPlayer[ viewport ] ), viewport == 0, false );
    }
    DrawShared( false );
    Flush();
    sr_ResetRenderState( true );
}

void gRclHud::DrawForEdit()
{
    if ( !sr_glOut )
        return;
    sr_ResetRenderState( true );
    DrawPlayer( ePlayer::PlayerConfig( sr_viewportBelongsToPlayer[0] ), true, true );
    DrawShared( true );
    Flush();
}

void gRclHud::EndFrame()
{
    ++sg_frame;
}

void gRclHud::PlaceConsole()
{
    rConsolePlacement & place = sr_consolePlacement;
    if ( !Enabled() )
    {
        place.on = false;
        return;
    }
    Layout const & l = sg_layout[ Block_Chat ];
    REAL ax, ay;
    Anchor( ax, ay );
    REAL cx, cy;
    Box const b = BoxAt( Block_Chat, l, ax, ay, cx, cy );
    REAL const s = l.size;
    REAL const cellPixels = sg_chatText * s * Scale() / rUiFont::emPerCell;
    place.on = true;
    place.hidden = !l.shown;
    place.left = X( b.l + 8 * s );
    place.top = Y( b.t + 6 * s );
    place.width = W( b.r - b.l - 16 * s );
    place.cheight = 2 * cellPixels / ( sr_renderHeight > 0 ? sr_renderHeight : 1080 );
    place.cwidth = cellPixels / ( sr_renderWidth > 0 ? sr_renderWidth : 1920 );
}

void gRclHud::RoundRect( Box const & b, REAL radius, uRclTheme::Color const & c, REAL alpha )
{
    Rounded( b.l, b.t, b.r, b.b, radius, c, alpha );
    Flush();
}

void gRclHud::Dashed( Box const & b, uRclTheme::Color const & c, REAL alpha )
{
    REAL const t = 1.5f * OnePixel() * ( Scale() > 1.2f ? 1.4f : 1 );
    REAL const dash = 8, gap = 6;
    for ( REAL x = b.l; x < b.r; x += dash + gap )
    {
        REAL const e = x + dash < b.r ? x + dash : b.r;
        Rect( x, b.t - t, e, b.t + t, c, alpha );
        Rect( x, b.b - t, e, b.b + t, c, alpha );
    }
    for ( REAL y = b.t; y < b.b; y += dash + gap )
    {
        REAL const e = y + dash < b.b ? y + dash : b.b;
        Rect( b.l - t, y, b.l + t, e, c, alpha );
        Rect( b.r - t, y, b.r + t, e, c, alpha );
    }
    Flush();
}

void gRclHud::Solid( Box const & b, REAL thickness, uRclTheme::Color const & c, REAL alpha )
{
    REAL const t = thickness * .5f;
    Rect( b.l - t, b.t - t, b.r + t, b.t + t, c, alpha );
    Rect( b.l - t, b.b - t, b.r + t, b.b + t, c, alpha );
    Rect( b.l - t, b.t + t, b.l + t, b.b - t, c, alpha );
    Rect( b.r - t, b.t + t, b.r + t, b.b - t, c, alpha );
    Flush();
}

void gRclHud::LineTo( REAL x0, REAL y0, REAL x1, REAL y1, REAL thickness, uRclTheme::Color const & c, REAL alpha )
{
    Stroke( Path::Line( x0, y0, x1, y1 ), 0, 1, thickness * .5f, c, alpha );
    Flush();
}

void gRclHud::Ring( REAL x, REAL y, REAL radius, REAL thickness, uRclTheme::Color const & c, REAL alpha )
{
    Stroke( Path::Arc( x, y, radius, 0, 360 ), 0, 1, thickness * .5f, c, alpha );
    Flush();
}

#else   // DEDICATED: nothing to draw

void gRclHud::NoteCycle( gCycle const *, eCamera const *, eCoord const & ) {}
bool gRclHud::Anchor( REAL & x, REAL & y ) { x = y = 0; return false; }
gRclHud::Box gRclHud::BoxAt( int, Layout const &, REAL, REAL, REAL & x, REAL & y ) { x = y = 0; Box b = { 0, 0, 0, 0 }; return b; }
void gRclHud::PlaceAt( int, Layout &, REAL, REAL, REAL, REAL ) {}
gRclHud::Box gRclHud::Relative( int, Layout const & ) { Box b = { 0, 0, 0, 0 }; return b; }
void gRclHud::Draw() {}
void gRclHud::DrawForEdit() {}
void gRclHud::EndFrame() {}
void gRclHud::PlaceConsole() {}

#endif
