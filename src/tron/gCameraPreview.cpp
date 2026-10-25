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

#include "gCameraPreview.h"

#ifdef DEDICATED

void sg_CameraPreview( gCameraShow, REAL, REAL, REAL, REAL ){}
void sg_CameraPreviewClose(){}

#else

#include "rSDL.h"

#include "eCamera.h"
#include "eCoord.h"
#include "eFloor.h"
#include "eGameObject.h"
#include "eGrid.h"
#include "ePlayer.h"
#include "gCurveLabSim.h"
#include "gCycle.h"
#include "gWall.h"
#include "rGL.h"
#include "rPost.h"
#include "rRender.h"
#include "rScreen.h"
#include "rViewport.h"
#include "tSysTime.h"
#include "uRclTheme.h"

#include <algorithm>
#include <cmath>
#include <vector>

// Jamie: "camera settings can be improved to have sliders for the custom
// back rise and pitch with previews for glancing and turning". The preview
// is the game's own camera: an eCamera in custom mode, stepped by its own
// Timestep with the settings as they are, watching a stand-in for the cycle
// that the curve lab's rider (gCurveLabSim.h) moves along a scripted ride,
// and put on the screen as eCamera::Render puts the full screen. It has a
// grid of its own, which nothing else sees, and draws its walls and bike
// with the clean arena's own drawing (as the visual tab's preview does).
//
// What it leaves out of the game's camera: the walls it lowers or the rim it
// keeps to (eCamera::Bound), the wobble of an in-cycle camera, the lag the
// game predicts ahead by, and the mouse. Nothing here touches the game.

// eGrid.cpp: the grid made last, which the game takes for the arena's; the
// preview's own grid must not take its place
extern eGrid * currentGrid;

namespace
{
using namespace uRclTheme;

// ---- the stand-in for the cycle ----

// A game object that says where the bike is and where it is going, and
// nothing else: no list, no face, nothing to hit.
class gPreviewRider: public eGameObject
{
public:
    gPreviewRider( eGrid * grid )
        : eGameObject( grid, eCoord( 0, 0 ), eCoord( 1, 0 ), NULL, false ), refs_( 0 ), speed_( 30 ), drive_( 1, 0 ), last_( 1, 0 )
    {
        z = 0;
        deathTime = 0;
    }

    virtual void AddRef(){ ++refs_; }
    virtual void Release(){ --refs_; }
    virtual bool Alive() const { return true; }
    virtual REAL Speed() const { return speed_; }
    virtual eCoord LastDirection() const { return last_; }
    virtual eCoord PredictPosition() const { return pos; }
    virtual bool Timestep( REAL ){ return false; }

    //! where it is from the start, going that way
    void Snap( eCoord const & at, eCoord const & drive, REAL speed )
    {
        pos = at;
        dir = drive_ = last_ = drive;
        speed_ = speed;
    }

    //! where it is now, going that way, dt after the last
    void Place( eCoord const & at, eCoord const & drive, REAL speed, REAL dt )
    {
        if ( eCoord::F( drive, drive_ ) < .99f )
        {
            last_ = drive_;
            drive_ = drive;
        }
        pos = at;
        speed_ = speed;

        // its direction follows the driving one as gCycle animates its own
        // (dir, which the camera follows): a bit closer every step, never
        // more than .8 away
        dir = dir + drive_ * ( dt * speed * 3 );
        eCoord const away = dir - drive_;
        REAL const distance = away.NormSquared();
        static const REAL most = .8f;
        if ( distance > most )
            dir = drive_ + away * ( 1 / sqrt( distance / most ) );
        dir = dir * ( 1 / sqrt( dir.NormSquared() ) );
    }

private:
    int refs_;
    REAL speed_;
    eCoord drive_, last_;
};

// ---- the game's camera, watching it ----

class gPreviewCamera: public eCamera
{
public:
    gPreviewCamera( eGrid * grid, gPreviewRider * rider )
        // no player: a camera with one would take its cycle (Timestep)
        : eCamera( grid, &rViewport::s_viewportFullscreen, NULL, NULL, CAMERA_CUSTOM, false )
    {
        ePlayer * const player = ePlayer::PlayerConfig( 0 );
        fov = player ? player->startFOV : 90;

        // as MyInit starts a custom camera on the object it watches
        center = rider;
        centerPos = rider->PredictPosition();
        centerSpeedSmooth = rider->Speed();
        pos = centerPos;
        dir = rider->Direction();
        centerPosSmooth = pos;
        centerDirLast = centerDirSmooth = dir;
        lastPos = centerPosLast = pos;
        z = 10;
        rise = 0;
    }

    //! there is no arena here to keep to (the game's custom camera only
    //! keeps to it where walls are not lowered for it, CAMERA_VISIBILITY_LOWER_WALL 0)
    virtual bool KeepsInArena() const { return false; }

    void SetGlance( bool back, bool left, bool right )
    {
        glancingBack = back;
        glancingLeft = left;
        glancingRight = right;
        glancingForward = false;
    }

    //! where the eye is, glance and all
    eCoord Eye() const { return Glance( pos, glanceDir_ ); }
    REAL Height() const { return std::max( REAL( 0 ), std::min( REAL( 300 ), z ) ); }

    //! the view as eCamera::Render sets it for the full screen: the
    //! perspective, then the look and the eye in the projection
    void Load()
    {
        eCoord const eye = Eye();
        eCoord const looking = dir.Turn( glanceDir_ );
        REAL const pitch = std::max( REAL( -100 ), std::min( REAL( 100 ), rise ) );

        ProjMatrix();
        IdentityMatrix();
        ModelMatrix();
        IdentityMatrix();
        vp->Perspective( fov, zNear, 1E+20 );     // leaves the projection current
        gluLookAt( 0, 0, 0, looking.x, looking.y, pitch, top.x, top.y, 1 );
        glTranslatef( -eye.x, -eye.y, -Height() );
        ModelMatrix();
    }
};

// ---- the ride ----

double const sg_warm = 1.5;        // ridden before it shows, so the camera is settled

double Length( gCameraShow show )
{
    switch ( show )
    {
    case gCameraShow_Turn:
        return 10.5;
    case gCameraShow_Glance:
        return 9.5;
    case gCameraShow_GlanceTurn:
        return 7.5;
    default:
        return 11;
    }
}

// the bike's speed: steady, but riding straight it takes off and comes back
double SpeedAt( gCameraShow show, double t )
{
    if ( show != gCameraShow_Chase )
        return 32;
    static const double slow = 25, fast = 70;
    if ( t < 4 )
        return slow;
    if ( t < 5.5 )
        return slow + ( fast - slow ) * ( t - 4 ) / 1.5;
    if ( t < 8.5 )
        return fast;
    if ( t < 10 )
        return fast + ( slow - fast ) * ( t - 8.5 ) / 1.5;
    return slow;
}

// the turns, +1 right, -1 left
void Turns( gCameraShow show, gCurveLab::Rider & rider )
{
    if ( show == gCameraShow_Turn )
        for ( int k = 0; k < 4; ++k )
            rider.Press( 2.6 + 2.0 * k, k % 2 ? -1 : 1 );
    else if ( show == gCameraShow_GlanceTurn )
        rider.Press( 3.8, 1 );
}

// the glance keys held
void GlanceAt( gCameraShow show, double t, bool & back, bool & left, bool & right )
{
    back = left = right = false;
    if ( show == gCameraShow_Glance )
    {
        back = t >= 3.0 && t < 4.6;
        left = t >= 5.6 && t < 6.6;
        right = t >= 7.4 && t < 8.4;
    }
    else if ( show == gCameraShow_GlanceTurn )
        back = t >= 2.6 && t < 5.6;
}

void SetUp( gCurveLab::Rider & rider, gCameraShow show )
{
    rider.Reset( 0, 0, 0 );
    rider.speed = SpeedAt( show, 0 );
    rider.delay = .02;
    rider.roundness = 0;
    rider.rule = gCurveLab::Rule_Rounded;
    rider.yawEase = sg_CycleTurnEase();
    Turns( show, rider );
}

void Advance( gCurveLab::Rider & rider, gCameraShow show, double dt )
{
    double left = dt;
    while ( left > 1E-9 )
    {
        double const step = std::min( left, 1.0 / 240 );
        rider.speed = SpeedAt( show, rider.time );
        rider.Step( step );
        left -= step;
    }
}

// ---- the walls ----

typedef std::vector< eCoord > Path;

// A path with its corners drawn round, as the game draws its walls' corners
// (RCL_TRAIL_ROUND): a quarter circle no wider than half either side
Path Rounded( Path const & path, REAL radius )
{
    if ( path.size() < 3 || !( radius > 1E-3f ) )
        return path;
    Path out;
    out.push_back( path.front() );
    for ( size_t i = 1; i + 1 < path.size(); ++i )
    {
        eCoord const a = path[ i - 1 ], b = path[i], c = path[ i + 1 ];
        eCoord in = b - a, onward = c - b;
        REAL const inLength = sqrt( in.NormSquared() ), onLength = sqrt( onward.NormSquared() );
        if ( inLength < 1E-4f || onLength < 1E-4f )
            continue;
        in = in * ( 1 / inLength );
        onward = onward * ( 1 / onLength );
        REAL const cross = in.x * onward.y - in.y * onward.x;
        REAL const turn = atan2( fabs( cross ), in.x * onward.x + in.y * onward.y );
        if ( turn < 1E-3f )
        {
            out.push_back( b );
            continue;
        }
        REAL r = std::min( radius, std::min( inLength, onLength ) * .5f );
        REAL const cut = r * tan( turn * .5f );
        eCoord const start = b - in * cut;
        REAL const sense = cross > 0 ? 1 : -1;
        eCoord const middle = start + eCoord( -in.y, in.x ) * ( sense * r );
        eCoord const spoke = start - middle;
        static const int pieces = 12;
        for ( int k = 0; k <= pieces; ++k )
        {
            REAL const a = sense * turn * k / pieces;
            REAL const cs = cos( a ), sn = sin( a );
            out.push_back( middle + eCoord( spoke.x * cs - spoke.y * sn, spoke.x * sn + spoke.y * cs ) );
        }
    }
    out.push_back( path.back() );
    return out;
}

// how far along a path each point is
std::vector< REAL > Along( Path const & path )
{
    std::vector< REAL > along( path.size(), 0 );
    for ( size_t i = 1; i < path.size(); ++i )
        along[i] = along[ i - 1 ] + sqrt( ( path[i] - path[ i - 1 ] ).NormSquared() );
    return along;
}

// A trail, oldest first, its head where the bike is: drawn as the game draws
// a cycle's wall, out of the bike's tail (sg_CleanWallTip), in one of
// sg_CleanWallPiece's passes
void DrawTrail( Path const & path, REAL const colour[3], int pass )
{
    if ( path.size() < 2 )
        return;
    std::vector< REAL > const along = Along( path );
    REAL const head = along.back();
    gCleanWallTip const tip = sg_CleanWallTip();
    REAL const full = sg_CleanWallHeight();
    REAL steps[ 32 ];
    int const count = sg_CleanWallTipBacks( tip, steps, 32 );

    std::vector< eCoord > at;
    std::vector< REAL > back;
    REAL const end = head - tip.leaves;
    for ( size_t i = 0; i + 1 < path.size(); ++i )
    {
        if ( along[i] >= end )
            break;
        at.push_back( path[i] );
        back.push_back( head - along[i] );
        REAL const next = std::min( along[ i + 1 ], end );
        for ( int k = count - 1; k >= 0; --k )
        {
            REAL const where = head - steps[k];
            if ( where > along[i] && where < next && along[ i + 1 ] > along[i] )
            {
                REAL const f = ( where - along[i] ) / ( along[ i + 1 ] - along[i] );
                at.push_back( path[i] + ( path[ i + 1 ] - path[i] ) * f );
                back.push_back( head - where );
            }
        }
        if ( along[ i + 1 ] >= end )
        {
            REAL const f = along[ i + 1 ] > along[i] ? ( end - along[i] ) / ( along[ i + 1 ] - along[i] ) : 1;
            at.push_back( path[i] + ( path[ i + 1 ] - path[i] ) * f );
            back.push_back( tip.leaves );
            break;
        }
    }
    if ( at.size() < 2 )
        return;
    BeginQuads();
    sg_CleanWallCurve( &at[0], &back[0], int( at.size() ), tip, full, colour[0], colour[1], colour[2], pass, true );
    RenderEnd();
}

// a wall no bike is at the end of: whole all along
void DrawWall( Path const & path, REAL const colour[3], int pass )
{
    if ( path.size() < 2 )
        return;
    std::vector< REAL > const along = Along( path );
    std::vector< REAL > back( path.size() );
    for ( size_t i = 0; i < path.size(); ++i )
        back[i] = 1000 + along.back() - along[i];
    gCleanWallTip const tip = sg_CleanWallTip();
    BeginQuads();
    sg_CleanWallCurve( &path[0], &back[0], int( path.size() ), tip, sg_CleanWallHeight(), colour[0], colour[1], colour[2], pass, false );
    RenderEnd();
}

// ---- the preview's world ----

struct World
{
    tJUST_CONTROLLED_PTR< eGrid > grid;
    gPreviewRider * rider;
    gPreviewCamera * camera;
    gCurveLab::Rider bike;
    gCameraShow show;
    double t, last;
    std::vector< Path > walls;

    World(): rider( 0 ), camera( 0 ), show( gCameraShow_Chase ), t( 0 ), last( -1 ){}

    ~World()
    {
        delete camera;
        delete rider;
        camera = 0;
        rider = 0;
        eGrid * const was = currentGrid;
        grid = 0;
        if ( currentGrid != was )
            currentGrid = was;
    }

    // The walls along the ride: a corridor 16 wide round where the bike will
    // go, from a little behind its start to well past where it is at the end,
    // and short walls off its sides every 40, so moving reads as moving.
    void Corridor()
    {
        walls.clear();
        gCurveLab::Rider route;
        SetUp( route, show );
        Advance( route, show, Length( show ) + 1 );
        Path line;
        line.push_back( eCoord( -60, 0 ) );
        for ( size_t i = 1; i < route.trail.size(); ++i )
            line.push_back( eCoord( REAL( route.trail[i].x ), REAL( route.trail[i].y ) ) );
        eCoord const heading( REAL( cos( route.heading ) ), REAL( sin( route.heading ) ) );
        line.push_back( eCoord( REAL( route.x ), REAL( route.y ) ) + heading * 300 );

        static const REAL half = 8, post = 5, every = 40;
        for ( int side = -1; side <= 1; side += 2 )
        {
            Path wall;
            for ( size_t i = 0; i < line.size(); ++i )
            {
                eCoord const before = i > 0 ? line[i] - line[ i - 1 ] : line[ i + 1 ] - line[i];
                eCoord const after = i + 1 < line.size() ? line[ i + 1 ] - line[i] : before;
                eCoord in = before * ( 1 / sqrt( before.NormSquared() ) );
                eCoord out = after * ( 1 / sqrt( after.NormSquared() ) );
                // to the left of the way, or the right; at a square corner both sides' sum
                eCoord const nIn( -in.y, in.x ), nOut( -out.y, out.x );
                eCoord offset = nIn * half;
                if ( fabs( eCoord::F( in, out ) ) < .5f )
                    offset = ( nIn + nOut ) * half;
                wall.push_back( line[i] + offset * REAL( side ) );
            }
            walls.push_back( wall );

            // the posts, outwards from the wall
            for ( size_t i = 0; i + 1 < line.size(); ++i )
            {
                eCoord way = line[ i + 1 ] - line[i];
                REAL const length = sqrt( way.NormSquared() );
                way = way * ( 1 / length );
                eCoord const n( -way.y, way.x );
                for ( REAL s = every * .5f; s < length - half * 2; s += every )
                {
                    Path p;
                    eCoord const foot = line[i] + way * s + n * ( half * side );
                    p.push_back( foot );
                    p.push_back( foot + n * ( post * side ) );
                    walls.push_back( p );
                }
            }
        }
    }

    void Restart( gCameraShow which )
    {
        show = which;
        SetUp( bike, show );
        Corridor();
        delete camera;
        camera = 0;
        rider->Snap( eCoord( 0, 0 ), eCoord( 1, 0 ), REAL( bike.speed ) );
        camera = tNEW( gPreviewCamera )( grid, rider );
        t = 0;
        // ridden a moment before it shows, as the game's camera would be by then
        while ( t < sg_warm )
            Step( 1.0 / 60 );
    }

    void Step( double dt )
    {
        bike.yawEase = sg_CycleTurnEase();
        Advance( bike, show, dt );
        t += dt;
        eCoord const drive( REAL( cos( bike.heading ) ), REAL( sin( bike.heading ) ) );
        rider->Place( eCoord( REAL( bike.x ), REAL( bike.y ) ), drive, REAL( bike.speed ), REAL( dt ) );
        bool back, left, right;
        GlanceAt( show, t, back, left, right );
        camera->SetGlance( back, left, right );
        camera->Timestep( REAL( dt ) );
    }

    // on by the real clock, from the start again at the end
    void Play( gCameraShow which )
    {
        double const now = tSysTimeFloat();
        double dt = last < 0 ? 0 : now - last;
        last = now;
        if ( which != show || !camera || dt > .5 )
        {
            Restart( which );
            return;
        }
        while ( dt > 1E-6 )
        {
            double const step = std::min( dt, 1.0 / 60 );
            Step( step );
            dt -= step;
        }
        if ( t >= Length( show ) )
            Restart( show );
    }
};

World * sg_world = 0;

// the player's colours, as the visual tab's preview takes them
void Colours( REAL bike[3], REAL trail[3] )
{
    ePlayer * const p = ePlayer::PlayerConfig( 0 );
    for ( int k = 0; k < 3; ++k )
        bike[k] = trail[k] = p ? p->rgb[k] / 15.0f : 1;
}

} // namespace

void sg_CameraPreview( gCameraShow show, REAL left, REAL top, REAL right, REAL bottom )
{
    if ( !sr_glOut )
        return;

    if ( !sg_world )
    {
        sg_world = new World;
        eGrid * const was = currentGrid;
        sg_world->grid = tNEW( eGrid )();
        currentGrid = was;
        sg_world->rider = new gPreviewRider( sg_world->grid );
        sg_world->Restart( show );
    }
    World & world = *sg_world;
    world.Play( show );

    GLint viewport[4];
    glGetIntegerv( GL_VIEWPORT, viewport );
    int const x0 = viewport[0] + static_cast< int >( ( left + 1 ) * .5f * viewport[2] + .5f );
    int const x1 = viewport[0] + static_cast< int >( ( right + 1 ) * .5f * viewport[2] + .5f );
    int const y0 = viewport[1] + static_cast< int >( ( bottom + 1 ) * .5f * viewport[3] + .5f );
    int const y1 = viewport[1] + static_cast< int >( ( top + 1 ) * .5f * viewport[3] + .5f );
    int const width = x1 - x0, height = y1 - y0;
    if ( width < 16 || height < 16 )
        return;

    RenderEnd();
    ProjMatrix();
    PushMatrix();
    ModelMatrix();
    PushMatrix();
    glPushAttrib( GL_ALL_ATTRIB_BITS );

    glViewport( x0, y0, width, height );
    glScissor( x0, y0, width, height );
    glEnable( GL_SCISSOR_TEST );
    glDepthMask( GL_TRUE );
    glClear( GL_DEPTH_BUFFER_BIT );

    rPost::BeginScene();

    REAL bike[3], trail[3];
    Colours( bike, trail );
    REAL const others[3] = { .30f, .80f, 1 };

    gPreviewCamera & camera = *world.camera;
    camera.Load();
    eCoord const eye = camera.Eye();
    se_CleanArenaBackdrop( eye, camera.Height() );

    glDisable( GL_TEXTURE_2D );
    glDisable( GL_LIGHTING );
    glDisable( GL_CULL_FACE );
    glDisable( GL_ALPHA_TEST );
    glEnable( GL_BLEND );
    glBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
    glEnable( GL_DEPTH_TEST );
    glDepthFunc( GL_LEQUAL );

    // the bike's trail, its corners round as the game draws them
    REAL const round = sg_CleanTrailRound();
    Path own;
    for ( size_t i = 0; i < world.bike.trail.size(); ++i )
        own.push_back( eCoord( REAL( world.bike.trail[i].x ), REAL( world.bike.trail[i].y ) ) );
    eCoord const at( REAL( world.bike.x ), REAL( world.bike.y ) );
    own.push_back( at );
    own = Rounded( own, round );
    std::vector< Path > walls;
    for ( size_t i = 0; i < world.walls.size(); ++i )
        walls.push_back( Rounded( world.walls[i], round ) );
    eCoord const drawn( REAL( cos( world.bike.yaw ) ), REAL( sin( world.bike.yaw ) ) );

    if ( sr_alphaBlend )
    {
        // what the floor mirrors, as the game's setting says
        if ( sr_floorMirror >= rMIRROR_OBJECTS )
        {
            ModelMatrix();
            glPushMatrix();
            glScalef( 1, 1, -1 );
            glFrontFace( GL_CW );
            sg_RenderCleanCycleAt( at, drawn, bike[0], bike[1], bike[2] );
            ModelMatrix();
            glPopMatrix();
            glFrontFace( GL_CCW );

            glDepthRange( 1, 1 );
            glDepthFunc( GL_GREATER );
            glDepthMask( GL_FALSE );
            REAL const * const floor = sr_CleanFloorColor();
            glColor4f( floor[0], floor[1], floor[2], .7f );
            REAL const around = 400;
            BeginQuads();
            glVertex3f( at.x - around, at.y - around, 0 );
            glVertex3f( at.x + around, at.y - around, 0 );
            glVertex3f( at.x + around, at.y + around, 0 );
            glVertex3f( at.x - around, at.y + around, 0 );
            RenderEnd();
            glDepthRange( 0, 1 );
            glDepthFunc( GL_LEQUAL );
            glDepthMask( GL_TRUE );
            glClear( GL_DEPTH_BUFFER_BIT );
        }
        if ( sr_floorMirror >= rMIRROR_WALLS )
        {
            for ( int pass = 0; pass < 2; ++pass )
            {
                sg_CleanSheenBegin( pass );
                DrawTrail( own, trail, 1 );
                for ( size_t i = 0; i < walls.size(); ++i )
                    DrawWall( walls[i], others, 1 );
                sg_CleanSheenEnd();
            }
        }

        // the shadows, laid once, as the game's setting says
        if ( sr_cleanShadows )
        {
            REAL const reach = 300;
            if ( sg_CleanShadowsBegin() )
            {
                DrawTrail( own, trail, 0 );
                for ( size_t i = 0; i < walls.size(); ++i )
                    DrawWall( walls[i], others, 0 );
                sg_CleanShadowsEnd( at.x - reach, at.y - reach, at.x + reach, at.y + reach );
            }
            sg_RenderCleanCycleShadowAt( at, drawn );
        }
    }

    glEnable( GL_DEPTH_TEST );
    glDepthMask( GL_TRUE );
    glEnable( GL_BLEND );
    glBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
    glDisable( GL_CULL_FACE );
    for ( size_t i = 0; i < walls.size(); ++i )
        DrawWall( walls[i], others, 2 );
    DrawTrail( own, trail, 2 );
    sg_RenderCleanCycleAt( at, drawn, bike[0], bike[1], bike[2] );

    // the lines along the walls' tops, as light, where the scene can glow
    if ( rPost::Glows( sg_CleanTrailGlow() ) )
    {
        rEmissive glow( sg_CleanTrailGlow() );
        glDepthMask( GL_FALSE );
        sr_DepthOffset( true );
        for ( size_t i = 0; i < walls.size(); ++i )
            DrawWall( walls[i], others, 3 );
        DrawTrail( own, trail, 3 );
        sr_DepthOffset( false );
        glDepthMask( GL_TRUE );
    }

    rPost::EndScene();

    glPopAttrib();
    ProjMatrix();
    PopMatrix();
    ModelMatrix();
    PopMatrix();
}

void sg_CameraPreviewClose()
{
    delete sg_world;
    sg_world = 0;
}

#endif
