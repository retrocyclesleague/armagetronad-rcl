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


#include "rSDL.h"

#include "gWall.h"
#include "gStuff.h"
#include "eGrid.h"
#include "eWall.h"
#include "math.h"
#include "gCycle.h"
#include "rTexture.h"
#include "eTimer.h"
#include "gGame.h"
#include "rScreen.h"
#include "rRender.h"
#include "eCamera.h"
#include "tConfiguration.h"
#include "gExplosion.h"
#include "tMath.h"
#include "ePlayer.h"
#include "eTess2.h"
#include "eFloor.h"
#include "nConfig.h"
#include "rPost.h"
#include "tSysTime.h"
#include "rGPUTimer.h"

#include <algorithm>
#include <fstream>
#include <vector>

/* **********************************************
   Wall
   ********************************************** */

#ifndef DEDICATED

// setting items to enable the old style semi-transparency of rim walls
static bool sg_bugTransparency;
static bool sg_bugTransparencyDemand;
static tSettingItem< bool > sgc_bugTransparency( "BUG_TRANSPARENCY", sg_bugTransparency );
static tSettingItem< bool > sgc_bugTransparencyDemand( "BUG_TRANSPARENCY_DEMAND", sg_bugTransparencyDemand );

//texture ArmageTron_invis_eWall("eWall2.png",1,0);
/*
static tString lala_wallRim("Anonymous/original/textures/rim_wall.png");
static nSettingItem<tString> lalala_wallRim("TEXTURE_WALLRIM", lala_wallRim);
rFileTexture gWallRim_text(rTextureGroups::TEX_WALL, lala_wallRim, 1,1);

static tString lala_mp_wallRimA("Anonymous/original/moviepack/rim_wall_a.png");
static nSettingItem<tString> lalala_mp_wallRimA("TEXTURE_MP_WALLRIM_A", lala_mp_wallRimA);
rFileTexture gWallRim_a(rTextureGroups::TEX_WALL, lala_mp_wallRimA, 0,0);

static tString lala_mp_wallRimB("Anonymous/original/moviepack/rim_wall_b.png");
static nSettingItem<tString> lalala_mp_wallRimB("TEXTURE_MP_WALLRIM_B", lala_mp_wallRimB);
rFileTexture gWallRim_b(rTextureGroups::TEX_WALL, lala_mp_wallRimB, 0,0);

static tString lala_mp_wallRimC("Anonymous/original/moviepack/rim_wall_c.png");
static nSettingItem<tString> lalala_mp_wallRimC("TEXTURE_MP_WALLRIM_C", lala_mp_wallRimC);
rFileTexture gWallRim_c(rTextureGroups::TEX_WALL, lala_mp_wallRimC, 0,0);

static tString lala_mp_wallRimD("Anonymous/original/moviepack/rim_wall_d.png");
static nSettingItem<tString> lalala_mp_wallRimD("TEXTURE_MP_WALLRIM_D", lala_mp_wallRimD);
rFileTexture gWallRim_d(rTextureGroups::TEX_WALL, lala_mp_wallRimD, 0,0);
*/

//static rTexture gWallRim_text_moviepack(rTEX_WALL,"moviepack/gWallRim2.png",1,0);
static rFileTexture gWallRim_a(rTextureGroups::TEX_WALL,"moviepack/rim_wall_a.png",0,0);
static rFileTexture gWallRim_b(rTextureGroups::TEX_WALL,"moviepack/rim_wall_b.png",0,0);
static rFileTexture gWallRim_c(rTextureGroups::TEX_WALL,"moviepack/rim_wall_c.png",0,0);
static rFileTexture gWallRim_d(rTextureGroups::TEX_WALL,"moviepack/rim_wall_d.png",0,0);

static rITexture *gWallRim_mp[4]={&gWallRim_a,&gWallRim_b,
                                  &gWallRim_c,&gWallRim_d};

/*
static tString lala_dir_eWall("Anonymous/original/textures/dir_wall.png");
static nSettingItem<tString> lalala_dir_eWall("TEXTURE_DIR_WALL", lala_dir_eWall);
rFileTexture dir_eWall(rTextureGroups::TEX_WALL, lala_dir_eWall, 1,0);

static tString lala_mp_dir_eWall("Anonymous/original/moviepack/dir_wall.png");
static nSettingItem<tString> lalala_mp_dir_eWall("TEXTURE_MP_DIR_WALL", lala_mp_dir_eWall);
rFileTexture dir_eWall_moviepack(rTextureGroups::TEX_WALL, lala_mp_dir_eWall, 1,0);
*/
#endif

static REAL sg_RimStretchX=100;
static tSettingItem<REAL> sg_RimStretchXConf
("RIM_WALL_STRETCH_X",sg_RimStretchX);
static REAL sg_RimStretchY=100;
static tSettingItem<REAL> sg_RimStretchYConf
("RIM_WALL_STRETCH_Y",sg_RimStretchY);

static REAL sg_MPRimStretchX=50;
static tSettingItem<REAL> sg_MPRimStretchXConf
("MOVIEPACK_RIM_WALL_STRETCH_X",sg_MPRimStretchX);
static REAL sg_MPRimStretchY=50;
static tSettingItem<REAL> sg_MPRimStretchYConf
("MOVIEPACK_RIM_WALL_STRETCH_Y",sg_MPRimStretchY);

/* **********************************************
   RimWall
   ********************************************** */

gWallRim::gWallRim(eGrid *grid, REAL h)
        :eWallRim(grid, false, h), renderHeight_(h), lastUpdate_(-100), tBeg_( 0 ), tEnd_( 0 )
{
    // std::cout << "create " << this << "\n";
}

gWallRim::gWallRim(eGrid *grid, REAL tBeg, REAL tEnd, REAL h)
        :eWallRim(grid, false, h), renderHeight_(h), lastUpdate_(-100), tBeg_( tBeg ), tEnd_( tEnd )
{
    // std::cout << "create " << this << "\n";
}

gWallRim::~gWallRim()
{
    // std::cout << "destroy " << this << "\n";
}

bool gWallRim::Splittable() const{return 1;}
void gWallRim::Split(eWall *& w1,eWall *& w2,REAL ratio)
{
    // std::cout << "split " << this << "\n";

    REAL tMid = tEnd_ * ratio + tBeg_ * ( 1 - ratio );
    w1=tNEW(gWallRim(grid, tBeg_, tMid, height));
    w2=tNEW(gWallRim(grid, tMid, tEnd_, height));
}

// do not allow walls to run parallel
bool gWallRim::RunsParallelPassive( eWall* newWall )
{
    return false;
}

// from display.C
extern REAL lower_height,upper_height;

#ifndef DEDICATED


static void gWallRim_helper(eCoord p1,eCoord p2,REAL tBeg,REAL tEnd,REAL h,
                            REAL Z_SCALE,bool sw){

    // draw additional upper line
    /*
    sr_DepthOffset(true);
    glPolygonOffset(-100,10000000);
    glDisable(GL_TEXTURE_2D);
    BeginLines();
    Color(1,1,1);
    Vertex(p1.x,p1.y,1);
    Vertex(p2.x,p2.y,1);
    RenderEnd();
    sr_DepthOffset(false);
    glDisable(GL_POLYGON_OFFSET_LINE);
    glEnable(GL_TEXTURE_2D);
    */

    if (sg_MoviePack()){
        int t=int(floor((tBeg+tEnd)/2));
        tBeg-=t;
        tEnd-=t;
        t=t%4;
        while (t<0)
            t+=4;
        gWallRim_mp[t]->Select();
    }

    if (sw){
        Swap(p1,p2);
        Swap(tBeg,tEnd);
    }


    if (h>lower_height){
        if (sr_upperSky && !sg_MoviePack() && h>upper_height) h=upper_height;
        else if (sr_lowerSky || sg_MoviePack()) h=lower_height;
    }

    BeginQuads();

    TexVertex(p1.x, p1.y, 0,
              tBeg      , 1);

    TexVertex(p1.x, p1.y, h,
              tBeg,       1-h/Z_SCALE);

    TexVertex(p2.x, p2.y, h,
              tEnd,       1-h/Z_SCALE);

    TexVertex(p2.x, p2.y, 0,
              tEnd      , 1);
}

// maximal size of the arena wall shadow compared to the camera height
static REAL sg_arenaWallShadowSize = 0.1;
static tSettingItem<REAL> sg_arenaWallShadowSizeConf("ARENA_WALL_SHADOW_SIZE",sg_arenaWallShadowSize);

// shadows are drawn when the cycle gets closer to the line the wall follows than this
static REAL sg_arenaWallShadowSideDist = 10.0;
static tSettingItem<REAL> sg_arenaWallShadowSideDistConf("ARENA_WALL_SHADOW_SIDEDIST",sg_arenaWallShadowSideDist);

// getting closer to the wall than this distance does not increase the shadow much
static REAL sg_arenaWallShadowNear = 1.0;
static tSettingItem<REAL> sg_arenaWallShadowNearConf("ARENA_WALL_SHADOW_NEAR",sg_arenaWallShadowNear);

// shadows are drawn when the cycle gets closer to the wall than this
static REAL sg_arenaWallShadowDist = 100.0;
static tSettingItem<REAL> sg_arenaWallShadowDistConf("ARENA_WALL_SHADOW_DIST",sg_arenaWallShadowDist);

// The clean arena is an open plane. Its boundary still kills, so it is marked
// on the floor: a fine line, and bold white dashes along it.
void sg_CleanRimMarking( eCoord const & a, eCoord const & b )
{
    eCoord const delta = b - a;
    REAL const length = sqrt( delta.NormSquared() );
    if ( !( length > 0 ) )
        return;

    static const REAL rise = .02f, fine = .06f, bold = .36f, period = 28;
    eCoord const along = delta * ( 1 / length );
    eCoord const across( -along.y, along.x );

    RenderEnd();
    glDisable(GL_TEXTURE_2D);
    // shadows fall over the marking, so it must not hide them
    glDepthMask(GL_FALSE);
    BeginQuads();

    // on black, white at full strength would be the brightest
    // thing in the frame; there the marking is a quiet grey
    REAL const strength = sr_cleanDark ? .45f : 1;

    eCoord side = across * fine;
    glColor4f( .98f, 1, 1, .55f * strength );
    glVertex3f( a.x - side.x, a.y - side.y, rise );
    glVertex3f( b.x - side.x, b.y - side.y, rise );
    glVertex3f( b.x + side.x, b.y + side.y, rise );
    glVertex3f( a.x + side.x, a.y + side.y, rise );

    // as many dashes as fit, as long as the gaps between them
    int const dashes = length > period ? int( length / period + .5f ) : 1;
    REAL const step = length / dashes;
    side = across * bold;
    glColor4f( .98f, 1, 1, strength );
    for ( int i = 0; i < dashes; ++i )
    {
        eCoord const from = a + along * ( ( i + .25f ) * step );
        eCoord const to   = a + along * ( ( i + .75f ) * step );
        glVertex3f( from.x - side.x, from.y - side.y, rise );
        glVertex3f( to.x - side.x,   to.y - side.y,   rise );
        glVertex3f( to.x + side.x,   to.y + side.y,   rise );
        glVertex3f( from.x + side.x, from.y + side.y, rise );
    }

    RenderEnd();
    glDepthMask(GL_TRUE);
}

void gWallRim::RenderReal(const eCamera *cam){
    if ( sr_cleanArena )
    {
        if ( Edge() )
            sg_CleanRimMarking( EndPoint(0), EndPoint(1) );
        return;
    }

    if ( Edge() ){
        const eCoord *p1=&EndPoint(0);
        const eCoord *p2=&EndPoint(1);

        REAL X_SCALE=sg_RimStretchX;
        REAL Z_SCALE=sg_RimStretchY;

        // determine height and transparency
        bool transparency = sg_bugTransparency || ( sg_bugTransparencyDemand && renderHeight_ < height );
        REAL h = transparency ? height : renderHeight_;
        if ( transparency )
            glDisable( GL_DEPTH_TEST );

      if (sg_MoviePack()){
            X_SCALE=sg_MPRimStretchX;
            Z_SCALE=sg_MPRimStretchY;
        }

        if ( tBeg_ == tEnd_ )
        {
            tBeg_=(p1->x+p1->y);
            tEnd_=(p2->x+p2->y);
        }
        REAL tBeg = tBeg_/X_SCALE;
        REAL tEnd = tEnd_/X_SCALE;
        eCoord P1=*p1;
        eCoord P2=*p2;

        // draw "shadow" away from camera
        if ( cam )
        {
            // determine relevant position
            eCoord pos = cam->CenterPos();

            // alternative that does not look so good
            // eCoord pos = cam->CameraGlancePos();

            // calculate normal on wall
            eCoord normal = (P1 - P2).Turn(0,1);
            normal.Normalize();

            // determine distance of the position to the wall's line
            REAL side = -eCoord::F(normal, pos - P1);

            // length scale
            REAL scale = pos.Norm() + 10 + (P1-P2).Norm();

            // add a tiny contribution from the direction to avoid side==zero
            // side += (  20 * EPS * eCoord::F( normal, cam->CenterCamDir() )
            //          +10 * EPS * eCoord::F( normal, cam->CameraDir() ) ) * scale;

            // fallback to camera position in case of doubt
            // if ( fabs(side) < EPS*scale )
            //    side = -eCoord::F( normal, cam->CameraGlancePos() );

            // get absolute value and sign of side
            REAL abs = fabs(side);
            REAL sign = side/abs;

            // if abs is low, override the sign by considering the direction
            if ( abs < EPS*scale*10 )
            {
                // the direction object and camera are facing
                eCoord facing = cam->CenterCamDir() * 2 + cam->CameraDir();

                sign = eCoord::F( normal, facing );
                abs  = fabs( sign );
                if ( abs > EPS )
                {
                    sign/= fabs( sign );
                    abs  = EPS*scale;
                }
                else
                {
                    abs  = 0;
                    sign = 0;
                }
            }

            // driving direction
            eCoord dir = cam->CenterCamDir();

            // the side the camera is on
            REAL camSide = -eCoord::F(normal, cam->CameraGlancePos() - P1);

            // no shadow if camera and vehicle are on different sides
            if ( camSide * sign < -EPS*scale )
                sign = 0;

            // if the camera is closer to the wall than the vehicle, take the abs value from that
            if ( sign * eCoord::F( normal, dir ) > -EPS )
            {
                if ( camSide * sign >= 0 )
                {
                    REAL camAbs = fabs( camSide );
                    if ( camAbs < abs )
                        abs = camAbs;
                }
                else
                {
                    // wall lies between camera and cycle
                    abs = 0;
                }
            }

            // add scaled down distance of the wall and the projected path
            {
                REAL d1 = dir * (pos - P1);
                REAL d2 = dir * (pos - P2);
                if ( d1 * d2 >= 0 )
                {
                    REAL dist = fabs( d1 );
                    d2 = fabs( d2 );
                    if ( d2 < dist )
                        dist = d2;

                    abs += dist * sg_arenaWallShadowSideDist/sg_arenaWallShadowDist;
                }
            }

            // add scaled down distance along the wall's direction
            /*
            {
                REAL a1 = -(pos - P1)*normal;
                REAL a2 =  (pos - P2)*normal;
                if (a1 > 0)
                    abs += a1 * sg_arenaWallShadowSideDist/sg_arenaWallShadowDist;
                if (a2 > 0)
                    abs += a2 * sg_arenaWallShadowSideDist/sg_arenaWallShadowDist;
            }
            */

            if ( sign != 0 && abs < sg_arenaWallShadowSideDist )
            {
                // determine height scale
                REAL heightForShadow = cam->CameraZ()+10;
                if ( this->renderHeight_*4 < heightForShadow )
                    heightForShadow = this->renderHeight_*4;

                // determine shadow extension
                REAL extension = heightForShadow*sg_arenaWallShadowSize * sign/( 1 + abs/sg_arenaWallShadowNear );
                extension *= ( 1 - abs/sg_arenaWallShadowSideDist );

                // get two more vertices for teh shadow
                eCoord P3=P1+normal*extension;
                eCoord P4=P2+normal*extension;

                // render shadow
                Color(0,0,0);
                BeginQuads();
                Vertex(P1.x, P1.y, 0);
                Vertex(P2.x, P2.y, 0);
                Vertex(P4.x, P4.y, 0);
                Vertex(P3.x, P3.y, 0);
            }
        }

        {
            eCoord vec = P1-P2;
            REAL xs = vec.x*vec.x;
            REAL ys = vec.y*vec.y;
            REAL intensity = .7 + .3 * xs/(xs+ys+1E-30);
            RenderEnd( true );
            Color(intensity, intensity, intensity);
        }

        if (sg_MoviePack()){
            bool sw=false;

            if (tBeg>tEnd){
                Swap(P1,P2);
                Swap(tBeg,tEnd);
                //sw=true;
            }

            REAL ta=tBeg;
            eCoord ca=P1;
            for (int i=int(ceil(tBeg));i<tEnd;i++){
                eCoord cb=P1+(P2-P1)*((i-tBeg)/(tEnd-tBeg));
                gWallRim_helper(ca,cb,ta,i,h,Z_SCALE,sw);
                ca=cb;
                ta=i;
            }
            gWallRim_helper(ca,P2,ta,tEnd,h,Z_SCALE,sw);
        }
        else{
            // wrap manually in y-direction, some graphics card are bad at it
            REAL offset = 0;
            if (tBeg>tEnd)
                offset = -floor(tEnd);
            else
                offset = -floor(tBeg);

            tBeg += offset;
            tEnd += offset;

            gWallRim_helper(*p1,*p2,tBeg,tEnd,h,Z_SCALE,false);
        }

        //eWall::Render_helper(edge,(p1->x+p1->y)/SCALE,(p2->x+p2->y)/SCALE,40,height);

        if ( transparency )
            glEnable( GL_DEPTH_TEST );
    }

    // grow the wall again
    if ( se_mainGameTimer )
    {
        REAL time = se_mainGameTimer->Time();
        REAL ts = time - lastUpdate_;
        if ( ts > 0 )
        {
            lastUpdate_ = time;

            if ( renderHeight_ < .25 )
            {
                renderHeight_ = .25;
            }
            renderHeight_ *= 1 + 10 * ts;
            renderHeight_ += 5 * ts;
            if ( renderHeight_ > height )
            {
                renderHeight_ = height;
            }
        }
    }

    if ( renderHeight_ < height )
    {
        DestroyDisplayList();
    }
}

// *******************************************************************************************
// *
// *   OnBlocksCamera
// *
// *******************************************************************************************
//!
//! @param cam the camera that is blocked
//! @param height the maximal height the wall would be allowed to have without blocking the view
//!
// *******************************************************************************************

void gWallRim::OnBlocksCamera( eCamera * camera, REAL height ) const
{
    DestroyDisplayList();

    // lower the wall so it now longer blocks the view
    if ( renderHeight_ < .25 )
    {
        renderHeight_ = .25;
    }
    if ( height < renderHeight_ )
    {
        renderHeight_ = height;
   }

   // do not grow too soon
   if ( se_mainGameTimer )
   {
        lastUpdate_ = se_mainGameTimer->Time() + .2;
   }
}

#endif

// *******************************************************************************************
// *
// *   Height
// *
// *******************************************************************************************
//!
//!        @return
//!
// *******************************************************************************************

REAL gWallRim::Height( void ) const
{
    return renderHeight_;
}

// *******************************************************************************************
// *
// *   SeeHeight
// *
// *******************************************************************************************
//!
//!        @return
//!
// *******************************************************************************************

REAL gWallRim::SeeHeight( void ) const
{
    return renderHeight_ * 2;
}

/* **********************************************
   PlayerWall
   ********************************************** */

#ifdef DEBUG
#define CHECKWALL this->Check();
#else
#define CHECKWALL
#endif

gPlayerWall::gPlayerWall(gNetPlayerWall*w, gCycle *p)
        :eWall(p->grid),cycle_(p),netWall_(w),begDist_(w->Pos(0)),endDist_(w->Pos(1))
{
    CHECKWALL;

    if (cycle_)
        windingNumber_ = cycle_->WindingNumber();

#ifdef DEBUG
    if (!cycle_)
    {
        //		st_Breakpoint();
    }
#endif
}

gPlayerWall::~gPlayerWall(){
    CHECKWALL;
}

//ArmageTron_eWalltype gPlayerWall::type(){return ArmageTron_PLAYERWALL;}

void gPlayerWall::Flip(){
    CHECKWALL;

    eWall::Flip();
    Swap( this->begDist_, this->endDist_ );

    CHECKWALL;
}

static void clamp01(REAL &c){
    if (!std::isfinite(c))
        c = 0.5;

    if (c<0)
        c = 0;

    if (c>1)
        c = 1;
}

// execute cycles that violate the rules of topology. To hell with them!
void sg_TopologyPoliceKill( gCycle* cycle )
{
    if ( sn_GetNetState() != nCLIENT && cycle->Alive() )
    {
        tOutput message;
        tString name;
        if ( cycle->Player() )
            name = cycle->Player()->GetName();
        else
            cycle->PrintName( name );
        message.SetTemplateParameter(1, name );
        message << "$player_topologypolice";
        sn_ConsoleOut( message );

        cycle->Kill("TOPOLOGY_POLICE");
    }
}

static short sg_topologyPolice = false;
static tSettingItem< short > sg_topologyPoliceCofig( "TOPOLOGY_POLICE", sg_topologyPolice );

static short sg_topologyPoliceParallel = true;
static tSettingItem< short > sg_topologyPoliceParallelCofig( "TOPOLOGY_POLICE_PARALLEL", sg_topologyPoliceParallel );

class gTopologyPoliceConsoleFiler: public tConsoleFilter
{
    virtual void DoFilterLine( tString& line )
    {
        tString oldLine = line;
        tOutput message;
        message.SetTemplateParameter(1, oldLine );
        message << "$player_topologypolice";
        line = message;
    }
};

extern bool sg_gnuplotDebug; // from gCycle.cpp

// called on a post-insert collision of two walls
// oldWall is the wall that was in place first, newWall is the wall just drawn, and point
// is a point of collision between the two.
void sg_TopologyPoliceCheck( gCycle* cycle, eWall* oldWall, gPlayerWall* newWall, const eCoord& point, bool split )
{
    // test if topology police is enabled
    if ( !sg_topologyPolice && !sg_gnuplotDebug )
        return;

    // locate point on both edges
    REAL oldAlpha = oldWall->Edge()->Ratio( point );
    REAL newAlpha = newWall->Edge()->Ratio( point );
    clamp01( newAlpha );
    clamp01( oldAlpha );

    // calculate time of passage
    REAL time = newWall->Time( newAlpha );

    // if the old wall does not lie in a hole of the new wall, don't go on.
    // this test overestimates the time ( instead of "se_GameTime()", it should
    // read just "time" ) to test wheter the wall is dangerous NOW
    // to avoid innocent victims. A wall never gets more dangerous with time.
    if ( !newWall->IsDangerous( newAlpha, se_GameTime() ) )
        return;

    // the same logic for the old wall
    gPlayerWall* oldPlayerWall = dynamic_cast< gPlayerWall* >( oldWall );
    if ( oldPlayerWall && !oldPlayerWall->IsDangerous( oldAlpha, se_GameTime() ) )
        return;

    // log collision for gnuplot
#ifdef DEBUG
    if ( sg_gnuplotDebug )
    {
        std::stringstream filename;
        if ( cycle && cycle->Player() )
        {
            filename << cycle->Player()->GetUserName() << "_";
        }
        filename << "topology";
        std::ofstream f( filename.str().c_str(), std::ios::app );
        f << point.x << " " << point.y << "\n";
    }
#endif

    // last chance to exit
    if ( !sg_topologyPolice || ( !split && !sg_topologyPoliceParallel ) )
        return;

    gTopologyPoliceConsoleFiler filter;

    // treat the crossing as if the cycle just went through the old wall.
    try
    {
        cycle->PassEdge( oldWall, time, oldAlpha );
    }
    catch ( gCycleDeath const & death )
    {
        cycle->KillAt( death.pos_ );
    }
}

// collision hooks
void gPlayerWall::SplitByActive( eWall * oldWall )
{
    if ( oldWall )
    {
        // pretend our cycle crossed the old wall just now
        eCoord intersection = oldWall->Edge()->IntersectWithCareless( Edge() );
        sg_TopologyPoliceCheck( Cycle(), oldWall, this, intersection, true );
    }
    else
    {
        sg_TopologyPoliceKill( Cycle() );
    }

    eWall::SplitByActive( oldWall );
}

// hook called when walls are really parallel on the grid
bool gPlayerWall::RunsParallelActive( eWall* oldWall )
{
    if ( oldWall )
    {

        // collision point: center of gravity
        eCoord collision = ( oldWall->Point(.5f) + this->Point(.5f) ) *.5f;

        sg_TopologyPoliceCheck( Cycle(), oldWall, this, collision, false );
    }
    else
    {
        sg_TopologyPoliceKill( Cycle() );
    }

    return eWall::RunsParallelPassive( oldWall );
}

bool gPlayerWall::Splittable() const{return 1;}

bool gPlayerWall::Deletable() const{
    CHECKWALL;

    // a wall without a cycle can clearly be deleted
    if ( !cycle_ )
        return true;

    return !IsDangerousAnywhere( se_GameTime() - 1.0f );
}

/*
static void S_Mix( const gPlayerWallCoord source[2], REAL alpha, gPlayerWallCoord& target )
{
	REAL diff  = ( source[1].Alpha - source[0].Alpha );
	REAL ralpha = 0;
	if ( diff > 0 )
		ralpha     = ( alpha - source[0].Alpha ) / diff;

	target.Alpha = alpha;
	target.Pos   = source[0].Pos  + ralpha * ( source[1].Pos  - source[0].Pos  );
	target.Pos   = source[0].Time + ralpha * ( source[1].Time - source[0].Time );
}
*/

void gPlayerWall::Split(eWall *& w1,eWall *& w2,REAL a){
    CHECKWALL;

    gPlayerWall *W1, *W2;

    W1=tNEW(gPlayerWall(netWall_,cycle_));
    W2=tNEW(gPlayerWall(netWall_,cycle_));
    W1->windingNumber_ = windingNumber_;
    W2->windingNumber_ = windingNumber_;
    W1->begDist_ = begDist_;
    W2->endDist_ = endDist_;
    W1->endDist_ = W2->begDist_ = begDist_ + ( endDist_ - begDist_ ) * a;

    /*
    	int divindex = IndexPos( mp );
    	int i;

    	// transfer front points
    	W1->coords_.SetLen( divindex + 2 );
    	for ( i = divindex+1; i>=0; --i )
    		W1->coords_(i) = coords_(i);

    	W1->coords_(divindex+1).Pos  = mp;
    	W1->coords_(divindex+1).Time = mt;

    	// transfer rear points
    	W2->coords_.SetLen( coords_.Len() - divindex );
    	for ( i = coords_.Len() - divindex - 1 ; i>=0; --i )
    		W2->coords_(i) = coords_( divindex + i );

    	W2->coords_(0).Pos  = mp;
    	W2->coords_(0).Time = mt;

    	if ( flipped )
    		Swap( W1, W2 );
    */

    // store wall pointers
    w1 = W1;
    w2 = W2;

#ifdef DEBUG
    W1->Check();
    W2->Check();
#endif

    CHECKWALL;
}

//#define gBEG_LEN 2
//#define gBEG_LEN .25
//#define gCYCLE_LEN .95
//#define gCYCLE_LEN 1.6
#define gCYCLE_LEN 1.5
#define gBEG_OFFSET .25
#define gBEG_LEN 2
#define gBEG_LEN_GIVEUP .4
//#define gCYCLE_LEN 3.8
//#define gBEG_OFFSET 1

#ifndef DEDICATED
void gPlayerWall::Render(const eCamera *cam){
    // no direct rendering
    tASSERT(false);
}

/*
void gNetPlayerWall::Render(const eCamera *cam ){
    // no direct rendering
    tASSERT(false);
}

class gPerformanceCounter
{
public:
    gPerformanceCounter(): count_(0){ tRealSysTimeFloat(); }
    unsigned int Count(){ return count_++; }
    ~gPerformanceCounter()
    {
        double time = tRealSysTimeFloat();
        std::stringstream s;
        s << count_ << " walls in " << time << " seconds: " << count_ / time << " wps.\n";
#ifdef WIN32
        MessageBox (NULL, s.str().c_str() , "Performance", MB_OK);
#else
        std::cout << s.str();
#endif
    }
private:
    unsigned int count_;
};
*/

 /*
void gPlayerWall::RenderList(bool list)
{
    netWall_->RenderList( list );
}
 */

bool sg_simpleTrail = false;
static tConfItem< bool > sgc_simpleTrail( "SIMPLE_TRAIL", sg_simpleTrail );

// Client-side presentation only. The dangerous wall coordinates and the crisp
// textured wall pass remain unchanged; this controls a later additive pass.
static bool sg_trailGlow = true;
static REAL sg_trailGlowIntensity = 1.0f;
static tConfItem< bool > sgc_trailGlow( "RCL_TRAIL_GLOW", sg_trailGlow );
static tConfItem< REAL > sgc_trailGlowIntensity( "RCL_TRAIL_GLOW_INTENSITY", sg_trailGlowIntensity );

// With the new renderer (rPost), how brightly what gives off light along a
// trail glows, as rEmissive takes it: the clean arena's line along the top of
// every wall, and the classic arena's glow shell (RCL_TRAIL_GLOW). At 1 or
// less there is no glow, and the clean arena does not draw the line at all.
static REAL sg_glowTrail = 3;
static tConfItem< REAL > sg_glowTrailConf( "RCL_GLOW_TRAIL", sg_glowTrail );

REAL sg_CleanTrailGlow()
{
    // finite and sane; NaN compares false and turns it off
    if ( !( sg_glowTrail > 0 ) )
        return 0;
    return sg_glowTrail > 64 ? 64 : sg_glowTrail;
}


// The clean arena draws the corners of every cycle's wall as circles' arcs
// of this radius, as far as half of each straight beside a corner allows; 0
// draws them sharp. Drawing only: the walls the game plays with, and every
// other way they are drawn (the classic arena, the map), keep their corners.
// Looks like Jamie's curved trails, plays like the classic game.
static REAL sg_trailRound = .4f;
static tConfItem< REAL > sg_trailRoundConf( "RCL_TRAIL_ROUND", sg_trailRound );

REAL sg_CleanTrailRound()
{
    // finite and sane; NaN compares false and turns it off
    if ( !( sg_trailRound > 0 ) )
        return 0;
    return sg_trailRound > 16 ? 16 : sg_trailRound;
}

bool gNetPlayerWall::TrailGlowEnabled()
{
    return sg_trailGlow && sr_alphaBlend && TrailGlowIntensity() > 0;
}

REAL gNetPlayerWall::TrailGlowIntensity()
{
    // A finite positive range keeps malformed configuration from washing out
    // the arena. NaN compares false and therefore disables the pass.
    if ( !( sg_trailGlowIntensity > 0 ) )
        return 0;
    if ( sg_trailGlowIntensity > 4 )
        return 4;
    return sg_trailGlowIntensity;
}

namespace
{
static const REAL sg_trailGlowHalfWidth = .035f;
static const REAL sg_trailGlowBaseRise = .012f;
static const REAL sg_trailGlowTopRise = .10f;

bool sg_TrailGlowSide( const eCoord &p1, const eCoord &p2, eCoord &side )
{
    eCoord delta = p2 - p1;
    REAL lengthSquared = delta.NormSquared();
    if ( !( lengthSquared > 0 ) )
        return false;

    REAL scale = sg_trailGlowHalfWidth / sqrt( lengthSquared );
    side = eCoord( -delta.y * scale, delta.x * scale );
    return true;
}

// ---- clean arena: solid trails, their shadows and their sheen on the floor ----

// Half the drawn thickness. Collision stays on the centre plane, so keep this
// well below the distances players grind at.
static const REAL sg_cleanWallHalfWidth = .07f;

// Which ends of the straight piece drawn next join a round corner (1 its
// start, 2 its end; RenderList): there it neither runs past its end nor
// closes it, so the corner's strips meet it point for point, no seam.
static int sg_cleanOpenEnds = 0;

// the share of that width the pieces drawn next have (sg_CleanWallWidthShare)
REAL sg_cleanWidthShare = 1;
static const REAL sg_cleanShadowAlpha = .15f;
static const REAL sg_cleanShadowRise = .012f;
// the share of its reach over which a shadow is even, before it thins out
static const REAL sg_cleanShadowCore = .68f;
// How much of a wall the floor mirrors at its foot, and how far down the
// mirrored wall can still be made out, in wall heights. The mirror shows one
// face at any spot now (see sg_CleanGroundSheen in gCycle.cpp); while a
// wall's two faces still showed through each other, .30 each came to about
// this much.
static const REAL sg_cleanSheen = .48f;
static const REAL sg_cleanSheenDepth = .8f;
// faces turned away from the sun, against those turned towards it
static const REAL sg_cleanShade = .68f;

// how brightly a face with the given outward direction is lit
REAL sg_CleanFaceLight( const eCoord &outward )
{
    eCoord toSun;
    REAL reach;
    se_CleanArenaSun( toSun, reach );
    REAL const length = sqrt( outward.NormSquared() );
    if ( !( length > 0 ) )
        return sg_cleanShade;

    // two tones with a short blend between them: a face either catches the
    // low sun or it does not
    REAL facing = eCoord::F( outward, toSun ) / length;
    facing = ( facing + .05f ) / .30f;
    if ( facing < 0 ) facing = 0;
    if ( facing > 1 ) facing = 1;
    return sg_cleanShade + ( 1 - sg_cleanShade ) * facing;
}

// How a wall is toned up its height. On the pale floor it is paint in
// daylight: a little darker at the foot, where less of the sky reaches, and
// its top catches the sky as well as the sun. On the dark floor it is a light
// with nothing around it to shade it, and a maze of them, one wall behind the
// other, ran together into one slab of colour. There each wall dims towards
// its foot and pales towards its top, so the top of one stands out against
// the foot of the one behind it. Both are gradients and neither is strong:
// the light on this floor is soft, and a hard pale line along every wall was
// louder than anything else on it.
static REAL sg_cleanDarkFoot = .72f;
static tConfItem< REAL > sg_cleanDarkFootConf( "RCL_ARENA_DARK_WALL_FOOT", sg_cleanDarkFoot );
static REAL sg_cleanDarkEdge = .24f;
static tConfItem< REAL > sg_cleanDarkEdgeConf( "RCL_ARENA_DARK_WALL_EDGE", sg_cleanDarkEdge );
static REAL sg_cleanDarkEdgeHeight = .40f;
static tConfItem< REAL > sg_cleanDarkEdgeHeightConf( "RCL_ARENA_DARK_WALL_EDGE_HEIGHT", sg_cleanDarkEdgeHeight );

struct gCleanTone
{
    REAL foot;      // how bright a face is at the floor, against higher up
    REAL edgeFrom;  // the share of a face's height from which it pales towards the top; 1 for not at all
    REAL edge;      // how far towards white it has gone at the top
    REAL sky;       // and how far the top does
};

REAL sg_CleanShare( REAL share )
{
    return share > 0 ? ( share < 1 ? share : 1 ) : 0;
}

gCleanTone sg_CleanTone()
{
    gCleanTone tone = { .88f, 1, 0, .10f };
    if ( sr_cleanDark )
    {
        tone.foot = sg_CleanShare( sg_cleanDarkFoot );
        tone.edge = sg_CleanShare( sg_cleanDarkEdge );
        if ( tone.edge > 0 )
            tone.edgeFrom = 1 - sg_CleanShare( sg_cleanDarkEdgeHeight );
        if ( tone.sky < tone.edge )
            tone.sky = tone.edge;
    }
    return tone;
}

// One face of a wall: from the floor under two points up to the height the
// wall has at each of them, in the paint it has there, lit as the face is
// turned there (a bend is shaded smoothly) and as solid as each end says
// (the newest stretch out of the mesh cycle fills in).
void sg_CleanFaceLit( gCleanTone const & look, REAL light1, REAL light2, REAL alpha1, REAL alpha2,
                      REAL x1, REAL y1, REAL h1, REAL const * paint1,
                      REAL x2, REAL y2, REAL h2, REAL const * paint2 )
{
    REAL const low1 = light1 * look.foot, low2 = light2 * look.foot;
    REAL const m1 = h1 * look.edgeFrom, m2 = h2 * look.edgeFrom;

    glColor4f( paint1[0] * low1, paint1[1] * low1, paint1[2] * low1, alpha1 );
    glVertex3f( x1, y1, 0 );
    glColor4f( paint1[0] * light1, paint1[1] * light1, paint1[2] * light1, alpha1 );
    glVertex3f( x1, y1, m1 );
    glColor4f( paint2[0] * light2, paint2[1] * light2, paint2[2] * light2, alpha2 );
    glVertex3f( x2, y2, m2 );
    glColor4f( paint2[0] * low2, paint2[1] * low2, paint2[2] * low2, alpha2 );
    glVertex3f( x2, y2, 0 );

    if ( !( look.edgeFrom < 1 ) )
        return;

    // paler from there to the top, which the shade takes less of than the
    // face under it
    REAL const lit1 = ( 1 + light1 ) * REAL( .5 ), lit2 = ( 1 + light2 ) * REAL( .5 );
    glColor4f( paint1[0] * light1, paint1[1] * light1, paint1[2] * light1, alpha1 );
    glVertex3f( x1, y1, m1 );
    glColor4f( ( paint1[0] + ( 1 - paint1[0] ) * look.edge ) * lit1, ( paint1[1] + ( 1 - paint1[1] ) * look.edge ) * lit1,
               ( paint1[2] + ( 1 - paint1[2] ) * look.edge ) * lit1, alpha1 );
    glVertex3f( x1, y1, h1 );
    glColor4f( ( paint2[0] + ( 1 - paint2[0] ) * look.edge ) * lit2, ( paint2[1] + ( 1 - paint2[1] ) * look.edge ) * lit2,
               ( paint2[2] + ( 1 - paint2[2] ) * look.edge ) * lit2, alpha2 );
    glVertex3f( x2, y2, h2 );
    glColor4f( paint2[0] * light2, paint2[1] * light2, paint2[2] * light2, alpha2 );
    glVertex3f( x2, y2, m2 );
}

// a flat face, as solid as each end says
void sg_CleanFace( gCleanTone const & look, REAL light, REAL alpha1, REAL alpha2,
                   REAL x1, REAL y1, REAL h1, REAL const * paint1,
                   REAL x2, REAL y2, REAL h2, REAL const * paint2 )
{
    sg_CleanFaceLit( look, light, light, alpha1, alpha2, x1, y1, h1, paint1, x2, y2, h2, paint2 );
}

// the same, as solid all along
void sg_CleanFace( gCleanTone const & look, REAL light, REAL alpha,
                   REAL x1, REAL y1, REAL h1, REAL const * paint1,
                   REAL x2, REAL y2, REAL h2, REAL const * paint2 )
{
    sg_CleanFace( look, light, alpha, alpha, x1, y1, h1, paint1, x2, y2, h2, paint2 );
}

// Soft shadows. A wall's shadow used to be one flat sheet with hard corners,
// even over two thirds of its reach: seen from above, a second set of shapes
// on the floor. Soft, it is darkest at the wall's foot and thins out all the
// way, it fades past the ends of the wall instead of stopping there, and a
// narrow dark band hugs the foot on both sides, which is what sets a wall on
// the floor. All of that overlaps from piece to piece, so it is only drawn in
// a frame whose shadows are gathered and laid once (sr_cleanShadowsOnce).
// RCL_SHADOW_SOFT (sr_cleanShadowSoft) turns it off.

// at the foot it is this much darker than the flat sheet was
static const REAL sg_softFoot = 1.3f;
// the share of the reach where the first, steeper stretch ends, and what is left of it there
static const REAL sg_softNear = .36f, sg_softNearLeft = .5f;
// how far past a wall's end it fades, and how wide the band at the foot is, in wall heights
static const REAL sg_softEnd = .55f, sg_softContact = .34f;
// the band at the foot, against the sheet at the foot
static const REAL sg_softContactShare = .8f;

bool sg_CleanShadowIsSoft()
{
    return sr_cleanShadowSoft && sr_cleanShadowsOnce;
}

// the soft sheet of one stretch of wall, and the band at its foot
void sg_CleanSoftShadow( const eCoord &p1, const eCoord &p2, REAL h1, REAL h2, REAL a, REAL const * shade, bool ends )
{
    eCoord toSun;
    REAL reach;
    se_CleanArenaSun( toSun, reach );
    eCoord const delta = p2 - p1;
    REAL const length = sqrt( delta.NormSquared() );
    if ( !( length > 0 ) )
        return;
    eCoord const along = delta * ( 1 / length );
    eCoord const across( -along.y, along.x );

    REAL const a0 = a * sg_softFoot, a1 = a0 * sg_softNearLeft;
    eCoord const o1 = toSun * ( -reach * h1 ), o2 = toSun * ( -reach * h2 );
    eCoord const c1 = p1 + o1 * sg_softNear, c2 = p2 + o2 * sg_softNear;
    eCoord const e1 = p1 + o1, e2 = p2 + o2;
    REAL const z = sg_cleanShadowRise;

    // the sheet: steeply thinner at first, then gently out to nothing
    glColor4f( shade[0], shade[1], shade[2], a0 );
    glVertex3f( p1.x, p1.y, z );
    glVertex3f( p2.x, p2.y, z );
    glColor4f( shade[0], shade[1], shade[2], a1 );
    glVertex3f( c2.x, c2.y, z );
    glVertex3f( c1.x, c1.y, z );

    glVertex3f( c1.x, c1.y, z );
    glVertex3f( c2.x, c2.y, z );
    glColor4f( shade[0], shade[1], shade[2], 0 );
    glVertex3f( e2.x, e2.y, z );
    glVertex3f( e1.x, e1.y, z );

    // past the two ends, fading along the wall. Level pieces only: padded, a
    // sloping sheet's far edge would bend.
    if ( ends )
    {
        for ( int end = 0; end < 2; ++end )
        {
            REAL const h = end ? h2 : h1;
            eCoord const u = along * ( ( end ? 1 : -1 ) * sg_softEnd * h );
            eCoord const & p = end ? p2 : p1;
            eCoord const & c = end ? c2 : c1;
            eCoord const & e = end ? e2 : e1;

            glColor4f( shade[0], shade[1], shade[2], a0 );
            glVertex3f( p.x, p.y, z );
            glColor4f( shade[0], shade[1], shade[2], a1 );
            glVertex3f( c.x, c.y, z );
            glColor4f( shade[0], shade[1], shade[2], 0 );
            glVertex3f( c.x + u.x, c.y + u.y, z );
            glVertex3f( p.x + u.x, p.y + u.y, z );

            glColor4f( shade[0], shade[1], shade[2], a1 );
            glVertex3f( c.x, c.y, z );
            glColor4f( shade[0], shade[1], shade[2], 0 );
            glVertex3f( e.x, e.y, z );
            glVertex3f( e.x + u.x, e.y + u.y, z );
            glVertex3f( c.x + u.x, c.y + u.y, z );
        }
    }

    // the band at the foot, on both sides
    REAL const band = a0 * sg_softContactShare;
    for ( int sign = -1; sign <= 1; sign += 2 )
    {
        eCoord const w1 = across * ( sign * sg_softContact * h1 ), w2 = across * ( sign * sg_softContact * h2 );
        glColor4f( shade[0], shade[1], shade[2], band );
        glVertex3f( p1.x, p1.y, z );
        glVertex3f( p2.x, p2.y, z );
        glColor4f( shade[0], shade[1], shade[2], 0 );
        glVertex3f( p2.x + w2.x, p2.y + w2.y, z );
        glVertex3f( p1.x + w1.x, p1.y + w1.y, z );
    }
}

void sg_CleanShadow( const eCoord &p1, const eCoord &p2, REAL h1, REAL h2, REAL alpha )
{
    eCoord toSun;
    REAL reach;
    se_CleanArenaSun( toSun, reach );
    REAL const a = sg_cleanShadowAlpha * sr_CleanShadowStrength() * alpha;
    REAL const * const shade = sr_CleanShadowColor();

    if ( sg_CleanShadowIsSoft() )
    {
        sg_CleanSoftShadow( p1, p2, h1, h2, a, shade, h1 == h2 );
        return;
    }

    eCoord const o1 = toSun * ( -reach * h1 ), o2 = toSun * ( -reach * h2 );
    eCoord const c1 = p1 + o1 * sg_cleanShadowCore, c2 = p2 + o2 * sg_cleanShadowCore;
    eCoord const e1 = p1 + o1, e2 = p2 + o2;

    // even over most of its reach, thinning out towards the far edge
    glColor4f( shade[0], shade[1], shade[2], a );
    glVertex3f( p1.x, p1.y, sg_cleanShadowRise );
    glVertex3f( p2.x, p2.y, sg_cleanShadowRise );
    glVertex3f( c2.x, c2.y, sg_cleanShadowRise );
    glVertex3f( c1.x, c1.y, sg_cleanShadowRise );

    glVertex3f( c1.x, c1.y, sg_cleanShadowRise );
    glVertex3f( c2.x, c2.y, sg_cleanShadowRise );
    glColor4f( shade[0], shade[1], shade[2], 0 );
    glVertex3f( e2.x, e2.y, sg_cleanShadowRise );
    glVertex3f( e1.x, e1.y, sg_cleanShadowRise );
}

// The wall as the glossy floor mirrors it: its two faces again, under the
// floor, fading with depth. The floor is drawn without depth, so this shows
// through it.
void sg_CleanSheen( const eCoord &p1, const eCoord &p2, REAL h1, REAL h2,
                    REAL r, REAL g, REAL b, REAL alpha )
{
    eCoord const delta = p2 - p1;
    REAL const length = sqrt( delta.NormSquared() );
    if ( !( length > 0 ) || !( h1 > 0 || h2 > 0 ) )
        return;
    eCoord const along = delta * ( sg_cleanWallHalfWidth * sg_cleanWidthShare / length );
    eCoord const side( -along.y, along.x );
    sr_CleanPaint( r, g, b );

    // what the floor shows first is the wall's foot, as dim as that is; the
    // brighter wall above it lies deeper, where the mirror has faded
    REAL const foot = sg_CleanTone().foot;

    for ( int sign = -1; sign <= 1; sign += 2 )
    {
        eCoord const o = side * REAL( sign );
        REAL const light = sg_CleanFaceLight( o );
        glColor4f( r * light * foot, g * light * foot, b * light * foot, sg_cleanSheen * alpha );
        glVertex3f( p1.x + o.x, p1.y + o.y, 0 );
        glVertex3f( p2.x + o.x, p2.y + o.y, 0 );
        glColor4f( r * light, g * light, b * light, 0 );
        glVertex3f( p2.x + o.x, p2.y + o.y, -h2 * sg_cleanSheenDepth );
        glVertex3f( p1.x + o.x, p1.y + o.y, -h1 * sg_cleanSheenDepth );
    }
}

// a straight wall piece as a box: two faces, two ends and the top
void sg_CleanSolid( const eCoord &p1, const eCoord &p2, REAL h1, REAL h2,
                    REAL r, REAL g, REAL b, REAL alpha )
{
    eCoord const delta = p2 - p1;
    REAL const length = sqrt( delta.NormSquared() );
    if ( !( length > 0 ) || !( h1 > 0 || h2 > 0 ) )
        return;
    eCoord const along = delta * ( sg_cleanWallHalfWidth * sg_cleanWidthShare / length );
    eCoord const side( -along.y, along.x );
    sr_CleanPaint( r, g, b );

    // run past both ends by the half width, so corners close up; not where
    // a round corner goes on from it
    eCoord const a = ( sg_cleanOpenEnds & 1 ) ? p1 : p1 - along;
    eCoord const c = ( sg_cleanOpenEnds & 2 ) ? p2 : p2 + along;

    gCleanTone const look = sg_CleanTone();
    REAL const paint[3] = { r, g, b };

    for ( int sign = -1; sign <= 1; sign += 2 )
    {
        eCoord const o = side * REAL( sign );
        sg_CleanFace( look, sg_CleanFaceLight( o ), alpha,
                      a.x + o.x, a.y + o.y, h1, paint, c.x + o.x, c.y + o.y, h2, paint );
    }

    // ends
    for ( int end = 0; end < 2; ++end )
    {
        if ( sg_cleanOpenEnds & ( 1 << end ) )
            continue;
        eCoord const & at = end ? c : a;
        REAL const height = end ? h2 : h1;
        sg_CleanFace( look, sg_CleanFaceLight( end ? along : along * REAL( -1 ) ), alpha,
                      at.x - side.x, at.y - side.y, height, paint, at.x + side.x, at.y + side.y, height, paint );
    }

    REAL const sky = look.sky;
    glColor4f( r + ( 1 - r ) * sky, g + ( 1 - g ) * sky, b + ( 1 - b ) * sky, alpha );
    glVertex3f( a.x - side.x, a.y - side.y, h1 );
    glVertex3f( a.x + side.x, a.y + side.y, h1 );
    glVertex3f( c.x + side.x, c.y + side.y, h2 );
    glVertex3f( c.x - side.x, c.y - side.y, h2 );
}

// A trail's colour as a light, the way the light cycle's lights take the
// bike's: as it is, not painted, and brought up where so little of it would
// show that it could be missed.
void sg_CleanLightColour( REAL & r, REAL & g, REAL & b )
{
    REAL * const channel[3] = { &r, &g, &b };
    for ( int i = 0; i < 3; ++i )
        *channel[i] = *channel[i] > 1 ? 1 : ( *channel[i] > 0 ? *channel[i] : 0 );
    static const REAL least = .22f;
    REAL const seen = .299f * r + .587f * g + .114f * b;
    if ( seen < least )
        for ( int i = 0; i < 3; ++i )
            *channel[i] += ( 1 - *channel[i] ) * ( least - seen ) / ( 1 - seen );
}

// The line along a wall's top, for the new renderer to draw as light over
// the wall (gWallRenderMode_Top, between BeginLines() and RenderEnd()). It is
// only drawn in a scene that can glow; the wall itself is unchanged.
void sg_CleanTop( const eCoord &p1, const eCoord &p2, REAL h1, REAL h2,
                  REAL r, REAL g, REAL b, REAL alpha )
{
    if ( !( h1 > 0 || h2 > 0 ) )
        return;
    sg_CleanLightColour( r, g, b );
    glColor4f( r, g, b, alpha );
    glVertex3f( p1.x, p1.y, h1 );
    glVertex3f( p2.x, p2.y, h2 );
}

// The last stretch of a wall, behind its cycle: a few points along it, each
// with the height and the width the wall has there (the width as a share of
// the full one), how much of the arrow's lighter paint it still has, how
// much of the arrow's line is left on its top and how solid its faces are.
// Straight like the rest of the wall.
struct gCleanTipPoint
{
    eCoord at;
    REAL height, width, fresh, line, fill;
};

enum { sg_cleanTipPoints = 24 };

// Where its fill is whole a wall is solid: drawn as the box it is, writing
// depth. Before that, a single sheet in the wall's middle (sg_CleanTip); the
// sheet is whole where it ends, so nothing changes in how solid it looks.
static const REAL sg_cleanSolidFill = 1;

// From there the box grows out of the sheet to its full width over this much
// of the trail, so it has no end to show: the sheet goes on as its two faces.
// Over half a unit its top and its foot bent out at the join, close up.
static const REAL sg_cleanBoxGrow = 1;

// Where the eye is over the floor, in the frame of what is being drawn: the
// one point projection times modelview sends to x = y = w = 0, the point
// everything is drawn as seen from. The game keeps its camera in the
// projection (eCamera), the studio, the lab and the menu replay keep theirs
// in the modelview; this reads either. Called while quads are being drawn:
// GL answers no questions between glBegin and glEnd (it leaves the answer
// unwritten), so what is being drawn is closed for the question and opened
// again.
eCoord sg_CleanEyeOverFloor()
{
    RenderEnd();
    GLfloat p[16], m[16];
    glGetFloatv( GL_PROJECTION_MATRIX, p );
    glGetFloatv( GL_MODELVIEW_MATRIX, m );
    BeginQuads();

    // rows x, y and w of projection times modelview (GL stores by columns)
    double r[3][4];
    static const int rows[3] = { 0, 1, 3 };
    for ( int i = 0; i < 3; ++i )
        for ( int c = 0; c < 4; ++c )
        {
            double sum = 0;
            for ( int k = 0; k < 4; ++k )
                sum += double( p[k * 4 + rows[i]] ) * m[c * 4 + k];
            r[i][c] = sum;
        }

    // that point's coordinates are the three by three minors, signs alternating
    double minor[4];
    for ( int skip = 0; skip < 4; ++skip )
    {
        int c[3], n = 0;
        for ( int k = 0; k < 4; ++k )
            if ( k != skip )
                c[n++] = k;
        minor[skip] = r[0][c[0]] * ( r[1][c[1]] * r[2][c[2]] - r[1][c[2]] * r[2][c[1]] )
                    - r[0][c[1]] * ( r[1][c[0]] * r[2][c[2]] - r[1][c[2]] * r[2][c[0]] )
                    + r[0][c[2]] * ( r[1][c[0]] * r[2][c[1]] - r[1][c[1]] * r[2][c[0]] );
    }
    double const w = -minor[3];
    double const size = fabs( minor[0] ) + fabs( minor[1] ) + fabs( minor[2] );
    if ( fabs( w ) > 1E-9 * size && size > 0 )
        return eCoord( minor[0] / w, -minor[1] / w );

    // no single point (a parallel view): where the modelview alone puts it
    return eCoord( -( m[0] * m[12] + m[1] * m[13] + m[2] * m[14] ), -( m[4] * m[12] + m[5] * m[13] + m[6] * m[14] ) );
}

// How far behind the cycle the fill is solid (sg_cleanSolidFill): where the
// sheet ends and the box starts to grow (the fill's ease, undone)
REAL sg_CleanWallSolidAt( gCleanWallTip const & tip )
{
    if ( !( tip.fill > 0 ) )
        return tip.leaves;
    REAL const eased = ( sg_cleanSolidFill - .05f ) / .95f;
    REAL const at = 1 - 2 * eased;
    REAL const f = .5f - sin( asin( at < -1 ? -1 : ( at > 1 ? 1 : at ) ) / 3 );
    return tip.leaves + tip.fill * f;
}

// A point of a wall's last stretch, `back` along the trail behind its cycle:
// how high (of `full`), how wide and how much in the arrow's paint it is
// there (gCleanWallTip). Eased at both ends of the rise, so it leaves the
// cycle level and arrives level.
void sg_CleanTipShape( gCleanWallTip const & tip, REAL back, REAL full, gCleanTipPoint & point )
{
    static const REAL arrowTint = .30f;         // the arrow's top, against its paint
    REAL rise = tip.rise > 0 ? ( back - tip.leaves ) / tip.rise : 1;
    if ( rise > 1 ) rise = 1;
    if ( rise < 0 ) rise = 0;
    REAL const eased = rise * rise * ( 3 - 2 * rise );
    point.height = full * ( tip.low + ( 1 - tip.low ) * eased );
    point.width = tip.narrow + ( 1 - tip.narrow ) * eased;
    point.fresh = tip.arrow ? arrowTint * ( 1 - rise ) * ( 1 - rise ) : 0;
    point.line = tip.arrow ? ( 1 - eased ) * ( 1 - eased ) : 0;
    point.fill = ::sg_CleanWallFill( tip, back );
    // where it fills in, a sheet; past that the box grows out of it
    if ( tip.fill > 0 )
    {
        REAL grow = ( back - sg_CleanWallSolidAt( tip ) ) / sg_cleanBoxGrow;
        grow = grow < 0 ? 0 : ( grow > 1 ? 1 : grow );
        point.width *= grow * grow * ( 3 - 2 * grow );
    }
}

void sg_CleanTip( gCleanTipPoint * point, int points, REAL r, REAL g, REAL b, REAL alpha, int mode )
{
    if ( points > sg_cleanTipPoints )
        points = sg_cleanTipPoints;
    if ( points < 2 )
        return;
    eCoord const delta = point[points - 1].at - point[0].at;
    REAL const length = sqrt( delta.NormSquared() );
    if ( !( length > 0 ) )
        return;
    eCoord const along = delta * ( sg_cleanWallHalfWidth / length );
    eCoord const side( -along.y, along.x );

    if ( mode & gNetPlayerWall::gWallRenderMode_Top )
    {
        // the line along the top as it comes up out of the cycle, as light
        REAL lr = r, lg = g, lb = b;
        sg_CleanLightColour( lr, lg, lb );
        RenderEnd();
        BeginLineStrip();
        for ( int i = 0; i < points; ++i )
        {
            glColor4f( lr, lg, lb, alpha );
            glVertex3f( point[i].at.x, point[i].at.y, point[i].height );
        }
        RenderEnd();
        return;
    }

    if ( mode & gNetPlayerWall::gWallRenderMode_Shadow )
    {
        eCoord toSun;
        REAL reach;
        se_CleanArenaSun( toSun, reach );
        REAL const a = sg_cleanShadowAlpha * sr_CleanShadowStrength() * alpha;
        REAL const * const c = sr_CleanShadowColor();
        for ( int i = 0; i + 1 < points; ++i )
        {
            gCleanTipPoint const & p = point[i];
            gCleanTipPoint const & q = point[i + 1];
            // as solid as the wall that throws it
            REAL const ap = a * p.fill, aq = a * q.fill;
            if ( sg_CleanShadowIsSoft() )
            {
                sg_CleanSoftShadow( p.at, q.at, p.height, q.height, ( ap + aq ) * .5f, c, false );
                continue;
            }
            eCoord const o1 = toSun * ( -reach * p.height ), o2 = toSun * ( -reach * q.height );
            eCoord const c1 = p.at + o1 * sg_cleanShadowCore, c2 = q.at + o2 * sg_cleanShadowCore;
            eCoord const e1 = p.at + o1, e2 = q.at + o2;

            // even over most of its reach, thinning out towards the far edge
            glColor4f( c[0], c[1], c[2], ap );
            glVertex3f( p.at.x, p.at.y, sg_cleanShadowRise );
            glColor4f( c[0], c[1], c[2], aq );
            glVertex3f( q.at.x, q.at.y, sg_cleanShadowRise );
            glVertex3f( c2.x, c2.y, sg_cleanShadowRise );
            glColor4f( c[0], c[1], c[2], ap );
            glVertex3f( c1.x, c1.y, sg_cleanShadowRise );

            glVertex3f( c1.x, c1.y, sg_cleanShadowRise );
            glColor4f( c[0], c[1], c[2], aq );
            glVertex3f( c2.x, c2.y, sg_cleanShadowRise );
            glColor4f( c[0], c[1], c[2], 0 );
            glVertex3f( e2.x, e2.y, sg_cleanShadowRise );
            glVertex3f( e1.x, e1.y, sg_cleanShadowRise );
        }
        return;
    }

    bool const sheen = ( mode & gNetPlayerWall::gWallRenderMode_Sheen ) != 0;

    // The wall itself runs past both ends by the half width it has there, so
    // corners close up. Its shadow and its sheen end where the pieces next to
    // it begin theirs: laid over each other, they would show as a darker line.
    // Where it is still filling in, its pieces meet end to end too (round
    // corners, the lab's curves): see-through, overlapping ends would show.
    if ( !sheen )
    {
        if ( !( point[0].fill < sg_cleanSolidFill ) && !( sg_cleanOpenEnds & 1 ) )
            point[0].at = point[0].at - along * point[0].width;
        if ( !( point[points - 1].fill < sg_cleanSolidFill ) && !( sg_cleanOpenEnds & 2 ) )
            point[points - 1].at = point[points - 1].at + along * point[points - 1].width;
    }

    // Where it is still filling in it is one sheet in its middle, lit as the
    // side facing the eye is: see-through, the box's two faces of every
    // piece, drawn without depth, blended over each other in one order here
    // and the other there, and showed as stripes. Past that the box grows out
    // of the sheet, its face towards the eye drawn last, so that where the
    // two faces are still all but one the eye sees its own. Which side faces
    // the eye:
    bool young = false;
    for ( int i = 0; i < points; ++i )
        young = young || point[i].fill < 1 || point[i].width < 1;
    eCoord facing = side;
    int eyeSide = 1;
    if ( young )
    {
        eCoord const middle = ( point[0].at + point[points - 1].at ) * .5f;
        if ( eCoord::F( side, sg_CleanEyeOverFloor() - middle ) < 0 )
        {
            facing = side * REAL( -1 );
            eyeSide = -1;
        }
    }

    // the paint at each point: the wall's own, and towards the cycle more and
    // more of the lighter tint the arrow has on top
    REAL base[3] = { r, g, b };
    sr_CleanPaint( base[0], base[1], base[2] );
    REAL paint[sg_cleanTipPoints][3];
    for ( int i = 0; i < points; ++i )
        for ( int c = 0; c < 3; ++c )
            paint[i][c] = base[c] + ( 1 - base[c] ) * point[i].fresh;

    gCleanTone const look = sg_CleanTone();
    REAL const sky = look.sky;
    // Where the faces are not yet solid they write no depth, so a nearly
    // clear face never hides what lies behind it (looking along the wall
    // into the cycle's tail); they still hide behind what is in front.
    bool clear = false;
    for ( int i = 0; i + 1 < points; ++i )
    {
        gCleanTipPoint const * const end[2] = { &point[i], &point[i + 1] };
        REAL const * const tone[2] = { paint[i], paint[i + 1] };
        bool const sheet = end[0]->fill < sg_cleanSolidFill || end[1]->fill < sg_cleanSolidFill;
        if ( !sheen && sheet != clear )
        {
            clear = !clear;
            RenderEnd();
            glDepthMask( clear ? GL_FALSE : GL_TRUE );
            BeginQuads();
        }

        if ( sheet )
        {
            // one face in the middle: the mirror of it, or it
            REAL const light = sg_CleanFaceLight( facing );
            if ( sheen )
            {
                REAL const low = light * look.foot;
                for ( int k = 0; k < 2; ++k )
                {
                    glColor4f( tone[k][0] * low, tone[k][1] * low, tone[k][2] * low, sg_cleanSheen * alpha * end[k]->fill );
                    glVertex3f( end[k]->at.x, end[k]->at.y, 0 );
                }
                for ( int k = 1; k >= 0; --k )
                {
                    glColor4f( tone[k][0] * light, tone[k][1] * light, tone[k][2] * light, 0 );
                    glVertex3f( end[k]->at.x, end[k]->at.y, -end[k]->height * sg_cleanSheenDepth );
                }
            }
            else
                sg_CleanFace( look, light, alpha * end[0]->fill, alpha * end[1]->fill, end[0]->at.x, end[0]->at.y,
                              end[0]->height, tone[0], end[1]->at.x, end[1]->at.y, end[1]->height, tone[1] );
            continue;
        }

        for ( int face = 0; face < 2; ++face )
        {
            // the face away from the eye first
            int const sign = face ? eyeSide : -eyeSide;
            eCoord const o = side * REAL( sign );
            REAL const light = sg_CleanFaceLight( o );
            eCoord const at[2] = { end[0]->at + o * end[0]->width, end[1]->at + o * end[1]->width };

            if ( sheen )
            {
                // the face again, under the floor, fading with depth: its
                // foot first, as dim as that is
                REAL const low = light * look.foot;
                for ( int k = 0; k < 2; ++k )
                {
                    glColor4f( tone[k][0] * low, tone[k][1] * low, tone[k][2] * low, sg_cleanSheen * alpha * end[k]->fill );
                    glVertex3f( at[k].x, at[k].y, 0 );
                }
                for ( int k = 1; k >= 0; --k )
                {
                    glColor4f( tone[k][0] * light, tone[k][1] * light, tone[k][2] * light, 0 );
                    glVertex3f( at[k].x, at[k].y, -end[k]->height * sg_cleanSheenDepth );
                }
                continue;
            }

            sg_CleanFace( look, light, alpha * end[0]->fill, alpha * end[1]->fill, at[0].x, at[0].y, end[0]->height,
                          tone[0], at[1].x, at[1].y, end[1]->height, tone[1] );
        }

        if ( sheen )
            continue;

        for ( int k = 0; k < 2; ++k )
        {
            glColor4f( tone[k][0] + ( 1 - tone[k][0] ) * sky, tone[k][1] + ( 1 - tone[k][1] ) * sky,
                       tone[k][2] + ( 1 - tone[k][2] ) * sky, alpha * end[k]->fill );
            eCoord const o = side * ( ( k ? -1 : 1 ) * end[k]->width );
            glVertex3f( end[k]->at.x + o.x, end[k]->at.y + o.y, end[k]->height );
            glVertex3f( end[k]->at.x - o.x, end[k]->at.y - o.y, end[k]->height );
        }
    }

    if ( sheen )
        return;

    if ( clear )
    {
        RenderEnd();
        glDepthMask( GL_TRUE );
        BeginQuads();
    }

    // the two ends: a turn made while this stretch is still coming up leaves
    // one of them in the open. Only where the wall is a box of its width: in
    // the stretch still filling in an end is a joint between two sheets, or
    // the start, where the wall is all but clear; where the box grows out of
    // the sheet it has no end.
    for ( int e = 0; e < 2; ++e )
    {
        gCleanTipPoint const & p = point[e ? points - 1 : 0];
        if ( p.fill < sg_cleanSolidFill || p.width < 1 || ( sg_cleanOpenEnds & ( 1 << e ) ) )
            continue;
        REAL const * const tone = paint[e ? points - 1 : 0];
        eCoord const o = side * p.width;
        sg_CleanFace( look, sg_CleanFaceLight( e ? along : along * REAL( -1 ) ), alpha,
                      p.at.x - o.x, p.at.y - o.y, p.height, tone, p.at.x + o.x, p.at.y + o.y, p.height, tone );
    }

    // The pale line down the spine of the arrow the cycle is drawn as runs on
    // along the top of the wall and is gone by the time the wall has its
    // width: where the wall is thinner than a line on the screen, the line is
    // what is seen of it. It leaves the arrow as pale as it is there and
    // takes on the wall's paint on the way. Where none of it is left (a round
    // corner's piece, grown), there is nothing to draw.
    bool anyLine = false;
    for ( int i = 0; i < points; ++i )
        anyLine = anyLine || point[i].line > 0;
    if ( !anyLine )
        return;
    static const REAL spine = .85f;
    RenderEnd();
    sr_DepthOffset( true );
    BeginLineStrip();
    for ( int i = 0; i < points; ++i )
    {
        REAL const pale = spine * sqrtf( point[i].line );
        glColor4f( paint[i][0] + ( 1 - paint[i][0] ) * pale, paint[i][1] + ( 1 - paint[i][1] ) * pale,
                   paint[i][2] + ( 1 - paint[i][2] ) * pale, alpha * point[i].line );
        glVertex3f( point[i].at.x, point[i].at.y, point[i].height );
    }
    RenderEnd();
    sr_DepthOffset( false );
}

// The most points a bending stretch of wall (sg_CleanCurve) is drawn through.
enum { sg_cleanCurvePoints = 66 };

// A stretch of wall that bends (a round corner): points along it, each with
// the wall's shape there (gCleanTipPoint) and which way its left side faces
// there (`normal`, of length 1). Each face is one strip through all the
// points, lit point by point by the way the face is turned there and blended
// between, so the bend is shaded smoothly; nothing runs past an end or closes
// it: the straight walls it joins meet it point for point, in the same light
// (their faces face as its ends do). Where it is still filling in it is one
// sheet in its middle, as sg_CleanTip draws it. Between BeginQuads() and
// RenderEnd(); its top line as a strip of its own. `tones`, if given, is how
// brightly each point's faces are lit instead, [0] the one its normal points
// out of and [1] the other.
void sg_CleanCurve( gCleanTipPoint const * point, eCoord const * normal, int points, REAL r, REAL g, REAL b,
                    REAL alpha, int mode, REAL const ( * tones )[2] = NULL )
{
    if ( points > sg_cleanCurvePoints )
        points = sg_cleanCurvePoints;
    if ( points < 2 )
        return;

    if ( mode & gNetPlayerWall::gWallRenderMode_Top )
    {
        REAL lr = r, lg = g, lb = b;
        sg_CleanLightColour( lr, lg, lb );
        RenderEnd();
        BeginLineStrip();
        for ( int i = 0; i < points; ++i )
        {
            glColor4f( lr, lg, lb, alpha );
            glVertex3f( point[i].at.x, point[i].at.y, point[i].height );
        }
        RenderEnd();
        return;
    }

    if ( mode & gNetPlayerWall::gWallRenderMode_Shadow )
    {
        // as the straight stretch's shadow, piece by piece: shadows have no light to shade
        REAL const a = sg_cleanShadowAlpha * sr_CleanShadowStrength() * alpha;
        REAL const * const c = sr_CleanShadowColor();
        eCoord toSun;
        REAL reach;
        se_CleanArenaSun( toSun, reach );
        for ( int i = 0; i + 1 < points; ++i )
        {
            gCleanTipPoint const & p = point[i];
            gCleanTipPoint const & q = point[i + 1];
            REAL const ap = a * p.fill, aq = a * q.fill;
            if ( sg_CleanShadowIsSoft() )
            {
                sg_CleanSoftShadow( p.at, q.at, p.height, q.height, ( ap + aq ) * .5f, c, false );
                continue;
            }
            eCoord const o1 = toSun * ( -reach * p.height ), o2 = toSun * ( -reach * q.height );
            eCoord const c1 = p.at + o1 * sg_cleanShadowCore, c2 = q.at + o2 * sg_cleanShadowCore;
            eCoord const e1 = p.at + o1, e2 = q.at + o2;
            glColor4f( c[0], c[1], c[2], ap );
            glVertex3f( p.at.x, p.at.y, sg_cleanShadowRise );
            glColor4f( c[0], c[1], c[2], aq );
            glVertex3f( q.at.x, q.at.y, sg_cleanShadowRise );
            glVertex3f( c2.x, c2.y, sg_cleanShadowRise );
            glColor4f( c[0], c[1], c[2], ap );
            glVertex3f( c1.x, c1.y, sg_cleanShadowRise );
            glVertex3f( c1.x, c1.y, sg_cleanShadowRise );
            glColor4f( c[0], c[1], c[2], aq );
            glVertex3f( c2.x, c2.y, sg_cleanShadowRise );
            glColor4f( c[0], c[1], c[2], 0 );
            glVertex3f( e2.x, e2.y, sg_cleanShadowRise );
            glVertex3f( e1.x, e1.y, sg_cleanShadowRise );
        }
        return;
    }

    bool const sheen = ( mode & gNetPlayerWall::gWallRenderMode_Sheen ) != 0;

    REAL base[3] = { r, g, b };
    sr_CleanPaint( base[0], base[1], base[2] );
    REAL paint[ sg_cleanCurvePoints ][3];
    bool young = false;
    for ( int i = 0; i < points; ++i )
    {
        for ( int c = 0; c < 3; ++c )
            paint[i][c] = base[c] + ( 1 - base[c] ) * point[i].fresh;
        young = young || point[i].fill < 1 || point[i].width < 1;
    }
    // where it is a sheet or the box grows out of it, the side facing the eye
    eCoord const eye = young ? sg_CleanEyeOverFloor() : eCoord();

    gCleanTone const look = sg_CleanTone();
    REAL const sky = look.sky;
    REAL const half = sg_cleanWallHalfWidth;
    bool clear = false;
    for ( int i = 0; i + 1 < points; ++i )
    {
        int const k0 = i, k1 = i + 1;
        bool const sheet = point[k0].fill < sg_cleanSolidFill || point[k1].fill < sg_cleanSolidFill;
        if ( !sheen && sheet != clear )
        {
            clear = !clear;
            RenderEnd();
            glDepthMask( clear ? GL_FALSE : GL_TRUE );
            BeginQuads();
        }

        if ( sheet )
        {
            REAL light[2];
            int const at[2] = { k0, k1 };
            for ( int e = 0; e < 2; ++e )
            {
                eCoord const & n = normal[ at[e] ];
                bool const away = eCoord::F( n, eye - point[ at[e] ].at ) < 0;
                light[e] = tones ? tones[ at[e] ][ away ? 1 : 0 ] : sg_CleanFaceLight( away ? n * REAL( -1 ) : n );
            }
            if ( sheen )
            {
                for ( int e = 0; e < 2; ++e )
                {
                    REAL const low = light[e] * look.foot;
                    REAL const * const tone = paint[ at[e] ];
                    glColor4f( tone[0] * low, tone[1] * low, tone[2] * low, sg_cleanSheen * alpha * point[ at[e] ].fill );
                    glVertex3f( point[ at[e] ].at.x, point[ at[e] ].at.y, 0 );
                }
                for ( int e = 1; e >= 0; --e )
                {
                    REAL const * const tone = paint[ at[e] ];
                    glColor4f( tone[0] * light[e], tone[1] * light[e], tone[2] * light[e], 0 );
                    glVertex3f( point[ at[e] ].at.x, point[ at[e] ].at.y, -point[ at[e] ].height * sg_cleanSheenDepth );
                }
            }
            else
                sg_CleanFaceLit( look, light[0], light[1], alpha * point[k0].fill, alpha * point[k1].fill,
                                 point[k0].at.x, point[k0].at.y, point[k0].height, paint[k0],
                                 point[k1].at.x, point[k1].at.y, point[k1].height, paint[k1] );
            continue;
        }

        // the face away from the eye first, so that where the box is all but
        // the sheet the eye sees its own
        int eyeSide = 1;
        if ( young && eCoord::F( normal[k0] + normal[k1], eye - ( point[k0].at + point[k1].at ) * .5f ) < 0 )
            eyeSide = -1;
        for ( int face = 0; face < 2; ++face )
        {
            int const sign = face ? eyeSide : -eyeSide;
            // each point's face, out from the middle the way the wall faces there
            eCoord const n0 = normal[k0] * REAL( sign ), n1 = normal[k1] * REAL( sign );
            eCoord const a0 = point[k0].at + n0 * ( half * point[k0].width );
            eCoord const a1 = point[k1].at + n1 * ( half * point[k1].width );
            REAL const l0 = tones ? tones[k0][ sign > 0 ? 0 : 1 ] : sg_CleanFaceLight( n0 );
            REAL const l1 = tones ? tones[k1][ sign > 0 ? 0 : 1 ] : sg_CleanFaceLight( n1 );
            if ( sheen )
            {
                glColor4f( paint[k0][0] * l0 * look.foot, paint[k0][1] * l0 * look.foot, paint[k0][2] * l0 * look.foot,
                           sg_cleanSheen * alpha * point[k0].fill );
                glVertex3f( a0.x, a0.y, 0 );
                glColor4f( paint[k1][0] * l1 * look.foot, paint[k1][1] * l1 * look.foot, paint[k1][2] * l1 * look.foot,
                           sg_cleanSheen * alpha * point[k1].fill );
                glVertex3f( a1.x, a1.y, 0 );
                glColor4f( paint[k1][0] * l1, paint[k1][1] * l1, paint[k1][2] * l1, 0 );
                glVertex3f( a1.x, a1.y, -point[k1].height * sg_cleanSheenDepth );
                glColor4f( paint[k0][0] * l0, paint[k0][1] * l0, paint[k0][2] * l0, 0 );
                glVertex3f( a0.x, a0.y, -point[k0].height * sg_cleanSheenDepth );
                continue;
            }
            sg_CleanFaceLit( look, l0, l1, alpha * point[k0].fill, alpha * point[k1].fill,
                             a0.x, a0.y, point[k0].height, paint[k0], a1.x, a1.y, point[k1].height, paint[k1] );
        }

        if ( sheen )
            continue;

        // the strip along the top, point by point
        for ( int e = 0; e < 2; ++e )
        {
            int const k = e ? k1 : k0;
            REAL const * const tone = paint[k];
            glColor4f( tone[0] + ( 1 - tone[0] ) * sky, tone[1] + ( 1 - tone[1] ) * sky, tone[2] + ( 1 - tone[2] ) * sky,
                       alpha * point[k].fill );
            eCoord const o = normal[k] * ( ( e ? -1 : 1 ) * half * point[k].width );
            glVertex3f( point[k].at.x + o.x, point[k].at.y + o.y, point[k].height );
            glVertex3f( point[k].at.x - o.x, point[k].at.y - o.y, point[k].height );
        }
    }
    if ( clear )
    {
        RenderEnd();
        glDepthMask( GL_TRUE );
        BeginQuads();
    }
}

void sg_TrailGlowPlane( const eCoord &p1, const eCoord &p2,
                        const eCoord &offset, REAL bottom, REAL top,
                        REAL r, REAL g, REAL b, REAL alpha )
{
    glColor4f( r, g, b, alpha );
    glVertex3f( p1.x + offset.x, p1.y + offset.y, bottom );
    glVertex3f( p1.x + offset.x, p1.y + offset.y, top );
    glVertex3f( p2.x + offset.x, p2.y + offset.y, top );
    glVertex3f( p2.x + offset.x, p2.y + offset.y, bottom );
}
}

// Where the top line leaves the mesh cycle's tail, the emission point: a
// soft node of light, this many times as bright as the line (RCL_GLOW_TRAIL),
// into the glow; 0: none. Across, a 90th of the view's height and at least
// 6 pixels, times RCL_TRAIL_POINT_SIZE (Jamie's picture has a clear node of
// about a 60th; a 360th was a speck).
static REAL sg_trailPoint = 3;
static tConfItem< REAL > sg_trailPointConf( "RCL_TRAIL_POINT", sg_trailPoint );
static REAL sg_trailPointSize = 1;
static tConfItem< REAL > sg_trailPointSizeConf( "RCL_TRAIL_POINT_SIZE", sg_trailPointSize );

void sg_CleanEmissionPoint( eCoord const & at, REAL height, REAL r, REAL g, REAL b )
{
    REAL const strength = sg_trailPoint > 0 ? ( sg_trailPoint < 16 ? sg_trailPoint : 16 ) : 0;
    if ( !( strength > 0 ) || !rPost::Glows() )
        return;
    sg_CleanLightColour( r, g, b );
    // a hot core: half way to white
    r += ( 1 - r ) * .5f;
    g += ( 1 - g ) * .5f;
    b += ( 1 - b ) * .5f;

    // A few pixels across whatever the distance, facing the eye: from the
    // high camera it marks where the bike is. The camera's own axes and the
    // size of a pixel there come from what GL draws with.
    RenderEnd();
    GLfloat view[16], projection[16];
    GLint viewport[4];
    glGetFloatv( GL_MODELVIEW_MATRIX, view );
    glGetFloatv( GL_PROJECTION_MATRIX, projection );
    glGetIntegerv( GL_VIEWPORT, viewport );
    float const depth = -( view[2] * at.x + view[6] * at.y + view[10] * height + view[14] );
    if ( !( depth > 1E-3f ) || !( projection[5] > 0 ) || viewport[3] <= 0 )
        return;
    float const scale = sg_trailPointSize > 0 ? ( sg_trailPointSize < 8 ? float( sg_trailPointSize ) : 8.f ) : 0.f;
    float const across = std::max( 6.f, viewport[3] / 90.f ) * scale;
    if ( !( across > 0 ) )
        return;
    float const radius = across * .5f * depth * 2 / ( projection[5] * viewport[3] );
    float const right[3] = { view[0] * radius, view[4] * radius, view[8] * radius };
    float const up[3] = { view[1] * radius, view[5] * radius, view[9] * radius };

    // A soft node: whole in the middle, falling off fast through a third of
    // the way out, then slowly to nothing at the rim, as a glow does.
    rEmissive hot( sg_CleanTrailGlow() * strength );
    static const int segments = 16;
    static const float rings[4] = { 0, .3f, .6f, 1 };
    static const float glow[4] = { 1, .55f, .18f, 0 };
    for ( int ring = 0; ring < 3; ++ring )
    {
        float const inner = rings[ ring ], outer = rings[ ring + 1 ];
        BeginQuadStrip();
        for ( int i = 0; i <= segments; ++i )
        {
            float const angle = i * 6.2831853f / segments;
            float const c = cosf( angle ), s = sinf( angle );
            for ( int edge = 0; edge < 2; ++edge )
            {
                float const f = edge ? outer : inner;
                glColor4f( r, g, b, glow[ ring + edge ] );
                glVertex3f( at.x + ( right[0] * c + up[0] * s ) * f, at.y + ( right[1] * c + up[1] * s ) * f,
                            height + ( right[2] * c + up[2] * s ) * f );
            }
        }
        RenderEnd();
    }
}

void sg_CleanWallTipPiece( eCoord const & from, eCoord const & to, REAL fromBack, REAL toBack,
                           gCleanWallTip const & tip, REAL full, REAL r, REAL g, REAL b, int pass, bool emit )
{
    REAL const span = fromBack - toBack;
    if ( !( span > 0 ) || !( full > 0 ) )
        return;
    int const mode = pass == 0 ? gNetPlayerWall::gWallRenderMode_Shadow :
                     pass == 1 ? gNetPlayerWall::gWallRenderMode_Sheen :
                     pass == 3 ? gNetPlayerWall::gWallRenderMode_Top : gNetPlayerWall::gWallRenderMode_Solid;

    // the points it is drawn through, as RenderBegin has them: its ends, and
    // those the newest stretch needs in between (sg_CleanWallTipBacks)
    REAL steps[ sg_cleanTipPoints ];
    int const count = sg_CleanWallTipBacks( tip, steps, sg_cleanTipPoints - 2 );
    REAL back[ sg_cleanTipPoints ];
    int points = 0;
    back[ points++ ] = fromBack;
    for ( int i = count - 1; i >= 0; --i )
        if ( steps[i] < fromBack && steps[i] > toBack )
            back[ points++ ] = steps[i];
    back[ points++ ] = toBack;

    gCleanTipPoint point[ sg_cleanTipPoints ];
    for ( int i = 0; i < points; ++i )
    {
        point[i].at = from + ( to - from ) * ( ( fromBack - back[i] ) / span );
        sg_CleanTipShape( tip, back[i], full, point[i] );
    }
    if ( !( mode & gNetPlayerWall::gWallRenderMode_Top ) )
        BeginQuads();
    sg_CleanTip( point, points, r, g, b, 1, mode );

    // where the top line leaves the mesh cycle's tail
    if ( emit && !tip.arrow && ( mode & gNetPlayerWall::gWallRenderMode_Top ) && toBack <= tip.leaves + 1E-4f )
        sg_CleanEmissionPoint( point[ points - 1 ].at, point[ points - 1 ].height, r, g, b );
}

void sg_CleanWallCurve( eCoord const * at, REAL const * back, int count, gCleanWallTip const & tip, REAL full,
                        REAL r, REAL g, REAL b, int pass, bool emit )
{
    if ( count < 2 || !( full > 0 ) )
        return;
    int const mode = pass == 0 ? gNetPlayerWall::gWallRenderMode_Shadow :
                     pass == 1 ? gNetPlayerWall::gWallRenderMode_Sheen :
                     pass == 3 ? gNetPlayerWall::gWallRenderMode_Top : gNetPlayerWall::gWallRenderMode_Solid;

    // Each point's facing: its left side faces left of the way it runs
    // there, from the points either side. And how brightly its faces are
    // lit: by that, except on a bend, where the light goes over from the
    // stretch before's to the stretch after's, eased in and out, as the
    // game's round corners do (RenderRoundCorner); more than a quarter turn
    // (a circle), a quarter at a time. Lit point by point, the sun's two
    // tones met in a short blend somewhere on every bend: a crease.
    static std::vector< eCoord > normals, ways;
    static std::vector< REAL > tones, turns;
    normals.resize( count );
    tones.resize( 2 * count );
    ways.resize( count - 1 );
    turns.assign( count, 0 );
    eCoord facing( 0, 1 ), way( 1, 0 );
    for ( int i = 0; i < count; ++i )
    {
        eCoord across = at[ i + 1 < count ? i + 1 : i ] - at[ i > 0 ? i - 1 : i ];
        REAL const length = sqrt( across.NormSquared() );
        if ( length > 1E-6f )
            facing = eCoord( -across.y / length, across.x / length );
        normals[i] = facing;
        tones[ 2 * i ] = sg_CleanFaceLight( facing );
        tones[ 2 * i + 1 ] = sg_CleanFaceLight( facing * REAL( -1 ) );
        if ( i + 1 < count )
        {
            eCoord const piece = at[ i + 1 ] - at[i];
            REAL const pieceLength = sqrt( piece.NormSquared() );
            if ( pieceLength > 1E-6f )
                way = piece * ( 1 / pieceLength );
            ways[i] = way;
        }
    }
    for ( int i = 1; i + 1 < count; ++i )
        turns[i] = atan2( ways[ i - 1 ].x * ways[i].y - ways[ i - 1 ].y * ways[i].x,
                          ways[ i - 1 ].x * ways[i].x + ways[ i - 1 ].y * ways[i].y );

    // a bend: points that turn, with no more than a piece of an arc between
    // them that doesn't (where the newest stretch puts points on a chord)
    static const REAL straight = 1E-4f, gap = .75f;
    for ( int first = 1; first + 1 < count; )
    {
        if ( !( fabs( turns[ first ] ) > straight ) )
        {
            ++first;
            continue;
        }
        int last = first;
        for ( int next = first + 1; next + 1 < count; ++next )
        {
            if ( !( fabs( turns[ next ] ) > straight ) )
                continue;
            REAL between = 0;
            for ( int k = last; k < next; ++k )
                between += sqrt( ( at[ k + 1 ] - at[k] ).NormSquared() );
            if ( between > gap )
                break;
            last = next;
        }
        REAL total = 0;
        for ( int k = first; k <= last; ++k )
            total += turns[k];
        // one point alone is a sharp corner: it keeps its facing's light
        if ( last > first && fabs( total ) > 1E-3f )
        {
            int const parts = int( ceil( fabs( total ) / ( M_PI * .5 + .05 ) ) );
            REAL const share = total / parts;
            eCoord const in( -ways[ first - 1 ].y, ways[ first - 1 ].x );
            REAL turned = 0;
            for ( int k = first; k <= last; ++k )
            {
                // how far the way has turned there: 0 where the bend starts,
                // all of it where it ends, the way across in between
                REAL const angle = k == first ? 0 : ( k == last ? total : turned + turns[k] * .5f );
                turned += turns[k];
                REAL const quarters = angle / share;
                int part = int( floor( quarters ) );
                part = part < 0 ? 0 : ( part > parts - 1 ? parts - 1 : part );
                REAL f = quarters - part;
                f = f < 0 ? 0 : ( f > 1 ? 1 : f );
                REAL const ease = f * f * ( 3 - 2 * f );
                REAL const a0 = share * part, a1 = share * ( part + 1 );
                eCoord const n0( in.x * cos( a0 ) - in.y * sin( a0 ), in.x * sin( a0 ) + in.y * cos( a0 ) );
                eCoord const n1( in.x * cos( a1 ) - in.y * sin( a1 ), in.x * sin( a1 ) + in.y * cos( a1 ) );
                for ( int side = 0; side < 2; ++side )
                {
                    REAL const flip = side ? -1 : 1;
                    REAL const from = sg_CleanFaceLight( n0 * flip ), to = sg_CleanFaceLight( n1 * flip );
                    tones[ 2 * k + side ] = from + ( to - from ) * ease;
                }
            }
        }
        first = last + 1;
    }

    // in stretches of as many points as a bend is drawn through, each
    // starting where the one before ends
    gCleanTipPoint point[ sg_cleanCurvePoints ];
    eCoord normal[ sg_cleanCurvePoints ];
    REAL light[ sg_cleanCurvePoints ][2];
    for ( int first = 0; first + 1 < count; first += sg_cleanCurvePoints - 1 )
    {
        int const n = count - first < sg_cleanCurvePoints ? count - first : sg_cleanCurvePoints;
        for ( int k = 0; k < n; ++k )
        {
            int const i = first + k;
            point[k].at = at[i];
            sg_CleanTipShape( tip, back[i], full, point[k] );
            normal[k] = normals[i];
            light[k][0] = tones[ 2 * i ];
            light[k][1] = tones[ 2 * i + 1 ];
        }
        if ( !( mode & gNetPlayerWall::gWallRenderMode_Top ) )
            BeginQuads();
        sg_CleanCurve( point, normal, n, r, g, b, 1, mode, light );
    }

    // where the top line leaves the mesh cycle's tail
    if ( emit && !tip.arrow && ( mode & gNetPlayerWall::gWallRenderMode_Top ) && back[ count - 1 ] <= tip.leaves + 1E-4f )
    {
        gCleanTipPoint last;
        sg_CleanTipShape( tip, back[ count - 1 ], full, last );
        sg_CleanEmissionPoint( at[ count - 1 ], last.height, r, g, b );
    }
}

REAL sg_CleanWallBoxGrow()
{
    return sg_cleanBoxGrow;
}

int sg_CleanWallTipBacks( gCleanWallTip const & tip, REAL * back, int most )
{
    // steps over the rise, the fill and the box growing, whichever reaches furthest
    static const int steps = 12;
    REAL reach = tip.fill > tip.rise ? tip.fill : tip.rise;
    REAL const solid = sg_CleanWallSolidAt( tip );
    if ( tip.fill > 0 && solid - tip.leaves + sg_cleanBoxGrow > reach )
        reach = solid - tip.leaves + sg_cleanBoxGrow;
    int n = 0;
    for ( int i = 0; i <= steps && n < most; ++i )
        back[ n++ ] = tip.leaves + reach * i / steps;
    // and exactly where the sheet ends and the box has grown
    if ( tip.fill > 0 )
    {
        REAL const more[3] = { solid, solid + sg_cleanBoxGrow * .5f, solid + sg_cleanBoxGrow };
        for ( int i = 0; i < 3 && n < most; ++i )
            back[ n++ ] = more[i];
    }
    std::sort( back, back + n );
    return n;
}

REAL sg_CleanWallFill( gCleanWallTip const & tip, REAL back )
{
    // from nearly clear where it leaves to solid, eased at both ends
    if ( !( tip.fill > 0 ) )
        return 1;
    REAL f = ( back - tip.leaves ) / tip.fill;
    if ( !( f < 1 ) )
        return 1;
    if ( f < 0 )
        f = 0;
    return .05f + .95f * f * f * ( 3 - 2 * f );
}

void sg_CleanWallWidthShare( REAL share )
{
    sg_cleanWidthShare = share > 0 ? ( share < 1 ? share : 1 ) : 0;
}

void sg_CleanWallPiece( eCoord const & p1, eCoord const & p2, REAL h1, REAL h2,
                        REAL r, REAL g, REAL b, REAL alpha, int pass )
{
    switch ( pass )
    {
    case 0:
        sg_CleanShadow( p1, p2, h1, h2, alpha );
        break;
    case 1:
        sg_CleanSheen( p1, p2, h1, h2, r, g, b, alpha );
        break;
    case 3:
        BeginLines();
        sg_CleanTop( p1, p2, h1, h2, r, g, b, alpha );
        break;
    default:
        sg_CleanSolid( p1, p2, h1, h2, r, g, b, alpha );
        break;
    }
}

void gNetPlayerWall::RenderList(bool list, gWallRenderMode renderMode ){
    if ( !cycle_ )
    {
        return;
    }

#ifdef DEBUG_X
    if ( cycle_->Player()->GetName().StartsWith("B") && dbegin < .1 )
    {
        int x;
        x = 1;
    }
#endif

    // clear list if walls are vanishing
    // or if the wall end was reached
    // or this is the cycle's first wall
    // nor is a wall cached that the server has yet to confirm: it is about to
    // be replaced, and what replaces it must be all that is left on screen
    if ( gWallRenderMode_Lines == renderMode )
    {
        if ( gCycleWallsDisplayListManager::CannotHaveList( dbegin, cycle_ ) ||
             this == cycle_->currentWall || preliminary )
        {
            ClearDisplayList(2);
        }
        else if ( displayListInhibition_ > 0  )
        {
            displayListInhibition_--;
        }
    }

    {
        REAL r,g,b;
        if (cycle_){
            r=cycle_->trailColor_.r;
            g=cycle_->trailColor_.g;
            b=cycle_->trailColor_.b;
        }
        else
            r=g=b=1;

        eCoord P1=EndPoint(0);
        eCoord P2=EndPoint(1);

        {
            eCoord vec = P2-P1;
            REAL xs = vec.x*vec.x;
            REAL ys = vec.y*vec.y;
            REAL denom = xs+ys;
            if( denom <= 0 )
            {
                // zero length wall
                return;
            }

            // the clean arena lights its walls by the sun instead
            if ( !( renderMode & gWallRenderMode_Clean ) )
            {
                REAL intensity = .7 + .3 * xs/denom;
                r *= intensity;
                g *= intensity;
                b *= intensity;
            }
        }

        REAL a=1;

#define SEGLEN 2.5
        // The clean arena's round corners (RoundCorners): this wall leaves
        // what its ends give to them, and draws the one at its start.
        bool const clean = ( renderMode & gWallRenderMode_Clean ) != 0;
        REAL const roundLow = clean ? BegPos() + roundCut_[0] : -1E30f;
        REAL const roundHigh = clean ? EndPos() - roundCut_[1] : 1E30f;
        if ( clean && roundCut_[0] > 0 && coords_(0).IsDangerous )
            RenderRoundCorner( r, g, b, a, renderMode );

        //REAL ta=startTime*3;
        //REAL te=endTime*3;
        for ( int i = coords_.Len()-2; i>=0; --i )
        {
            const gPlayerWallCoord* coord = &coords_(i);

            if ( !coord[0].IsDangerous )
                continue;

            REAL pa = coord[0].Pos;
            REAL pe = coord[1].Pos;
            if ( roundCut_[0] > 0 || roundCut_[1] > 0 )
            {
                pa = pa < roundLow ? roundLow : ( pa > roundHigh ? roundHigh : pa );
                pe = pe < roundLow ? roundLow : ( pe > roundHigh ? roundHigh : pe );
                if ( !( pe > pa ) && !( pa > pe ) )
                    continue;
            }

            REAL aa = Alpha( pa );
            REAL ae = Alpha( pe );

            eCoord p1 = P1 + ( P2 - P1 ) * aa;
            eCoord p2 = P1 + ( P2 - P1 ) * ae;

            REAL ta=pa/SEGLEN;
            REAL te=pe/SEGLEN;
            //REAL shift=REAL(floor((ta+te)/20)*10);

            //REAL time=ArmageTronTimer*3;
            REAL time;
            if (cycle_)
            {
                if ( cycle_->currentWall )
                    time = cycle_->currentWall->EndPos()/SEGLEN;
                else
                    time=cycle_->GetDistance()/SEGLEN;
                if ( !cycle_->Alive() )
                    time += se_GameTime() - cycle_->deathTime;
            }
            else
                time=0;

            //ta-=shift;
            //te-=shift;
            //time-=shift;

            if (ta>te){
                Swap(ta,te);
                Swap(p1,p2);
                Swap(pa,pe);
            }

            // the ends that join a round corner
            int openEnds = 0;
            if ( clean && roundCut_[0] > 0 && !( pa > roundLow + 1E-4f ) )
                openEnds |= 1;
            if ( clean && roundCut_[1] > 0 && !( pe < roundHigh - 1E-4f ) )
                openEnds |= 2;

            // cut the end of the wall
            if ( bool(cycle_) && gCycle::WallsLength() > 0 )
            {
                REAL denom = pa-pe;
                if( denom > 0 )
                {
                    continue;
                }

                REAL cut = (cycle_->GetDistance() - cycle_->ThisWallsLength() - pe) / denom;
                if ( cut < 0 )
                    continue;

                if ( cut < 1 )
                {
                    p1 = p2 + (p1-p2)*cut;
                    ta = te + (ta-te)*cut;
                    openEnds &= ~1;
                }
            }

            if(sg_simpleTrail)
            {
                if (te+gBEG_LEN_GIVEUP <= time)
                {
                    sg_cleanOpenEnds = openEnds;
                    RenderNormal(p1,p2,ta,te,r,g,b,a,renderMode);
                }
                else if( ta+gBEG_LEN_GIVEUP <= time )
                {
                    REAL denom = te - ta;
                    if( denom <= 0 )
                    {
                        continue;
                    }

                    REAL s=((time-gBEG_LEN_GIVEUP)-ta)/denom;
                    eCoord pm=p1+(p2-p1)*s;
                    sg_cleanOpenEnds = openEnds & 1;
                    RenderNormal(p1,pm,ta,ta+(te-ta)*s,r,g,b,a,renderMode);
                }
                sg_cleanOpenEnds = 0;
            }
            else if (te+gBEG_LEN<=time){
                sg_cleanOpenEnds = openEnds;
                RenderNormal(p1,p2,ta,te,r,g,b,a,renderMode);
                sg_cleanOpenEnds = 0;
            }
            else{ // complicated
                // can't squeeze that into a display list
                // Cache invalidation belongs to the original core passes. The
                // cosmetic glow is rendered after the core and must not reset
                // display-list inhibition every frame for the live tip.
                if ( !( renderMode & gWallRenderMode_Overlay ) )
                    ClearDisplayList();

                if (ta+gBEG_LEN>=time){
                    sg_cleanOpenEnds = openEnds;
                    RenderBegin(p1,p2,ta,te,
                                1+(ta-time)/gBEG_LEN,
                                1+(te-time)/gBEG_LEN,
                                r,g,b,a,renderMode);
                    sg_cleanOpenEnds = 0;
                }
                else
                {
                    REAL denom = te - ta;
                    if( denom <= 0 )
                    {
                        continue;
                    }

                    REAL s=((time-gBEG_LEN)-ta)/denom;
                    eCoord pm=p1+(p2-p1)*s;
                    sg_cleanOpenEnds = openEnds & 2;
                    RenderBegin(pm,p2,
                                ta+(te-ta)*s,te,0,
                                1+(te-time)/gBEG_LEN,
                                r,g,b,a,renderMode);
                    sg_cleanOpenEnds = openEnds & 1;
                    RenderNormal(p1,pm,ta,ta+(te-ta)*s,r,g,b,a,renderMode);
                    sg_cleanOpenEnds = 0;
                }
            }
        }
    }
}


inline bool upperlinecolor(REAL r,REAL g,REAL b, REAL a){
    if (rTextureGroups::TextureMode[rTextureGroups::TEX_WALL]<0)
        glColor4f(1,1,1,a);
    else{
        /*
          REAL upperline_alpha=fabs(se_cameraRise*2);
          upperline_alpha-=1;
          if (upperline_alpha>.5)
          upperline_alpha=1;
          if (upperline_alpha<=.5)
          return false;
          glColor4f(r,g,b,upperline_alpha);
        */
        //glDisable(GL_TEXTURE);
        glColor4f(r,g,b,a);
    }
    return true;
}

#ifdef DEBUG_X
static bool sg_renderBeginLines = true;
static bool sg_renderBeginQuads = true;
static bool sg_renderBulkLines = true;
static bool sg_renderBulkQuads = true;

static tSettingItem< bool > sgc_renderBeginLines( "RENDER_BEGIN_LINES", sg_renderBeginLines );
static tSettingItem< bool > sgc_renderBeginQuads( "RENDER_BEGIN_QUADS", sg_renderBeginQuads );
static tSettingItem< bool > sgc_renderBulkLines( "RENDER_BULK_LINES", sg_renderBulkLines );
static tSettingItem< bool > sgc_renderBulkQuads( "RENDER_BULK_QUADS", sg_renderBulkQuads );
#else
static const bool sg_renderBeginLines = true;
static const bool sg_renderBeginQuads = true;
static const bool sg_renderBulkLines = true;
static const bool sg_renderBulkQuads = true;
#endif

void gNetPlayerWall::RenderNormal(const eCoord &p1,const eCoord &p2,REAL ta,REAL te,REAL r,REAL g,REAL b,REAL a, gWallRenderMode mode ){
    REAL hfrac=1;

    if (bool(cycle_) && !cycle_->Alive() && gCycle::WallsStayUpDelay() >= 0 ){
        REAL dt=(se_GameTime()-cycle_->deathTime-gCycle::WallsStayUpDelay())*2;

        if (dt>1)
        {
            // remove from rendering lists
            // The original line/quad pass owns list mutation. Glow traversal
            // is deliberately read-only so cached/live list membership cannot
            // change between the core and cosmetic passes.
            if ( !( mode & gWallRenderMode_Overlay ) )
                Remove();
            return;
        }

        if (dt>=0)
        {
            REAL ca=REAL(.5/(dt+.5));
            REAL alpha=1-dt;
            if (alpha>1) alpha=1;
            hfrac=1-dt;

            r+=ca;
            b+=ca;
            g+=ca;

            a*=alpha;
        }
    }
    // the clean arena's walls as tall as the bike (RCL_TRAIL_HEIGHT)
    REAL h = ( mode & gWallRenderMode_Clean ) ? sg_CleanWallHeight() : 1;

    if ( mode & gWallRenderMode_Clean )
    {
        if ( hfrac > 0 && ( mode & gWallRenderMode_Top ) )
        {
            BeginLines();
            sg_CleanTop( p1, p2, h * hfrac, h * hfrac, r, g, b, a );
        }
        else if ( hfrac > 0 )
        {
            BeginQuads();
            if ( mode & gWallRenderMode_Shadow )
                sg_CleanShadow( p1, p2, h * hfrac, h * hfrac, a );
            else if ( mode & gWallRenderMode_Sheen )
                sg_CleanSheen( p1, p2, h * hfrac, h * hfrac, r, g, b, a );
            else
                sg_CleanSolid( p1, p2, h * hfrac, h * hfrac, r, g, b, a );
        }
        return;
    }

    if ( mode & gWallRenderMode_Glow )
    {
        if ( hfrac > 0 && TrailGlowEnabled() )
        {
            eCoord side;
            if ( sg_TrailGlowSide( p1, p2, side ) )
            {
                REAL glow = a * TrailGlowIntensity();
                REAL bottom = sg_trailGlowBaseRise * hfrac;
                REAL top = h * hfrac + sg_trailGlowTopRise * hfrac;
                eCoord opposite( -side.x, -side.y );

                BeginQuads();

                // Two narrow offset planes and a top ribbon form the visible
                // shell. There is intentionally no center plane: drawing one
                // over the depth-writing core made cached and immediate-mode
                // copies alternate at sub-pixel precision and visibly flash.
                // The width is deliberately smaller than gameplay-scale
                // distances so it cannot suggest a different collision wall.
                sg_TrailGlowPlane( p1, p2, side, bottom, top,
                                   r, g, b, glow * .10f );
                sg_TrailGlowPlane( p1, p2, opposite, bottom, top,
                                   r, g, b, glow * .10f );

                glColor4f( r, g, b, glow * .16f );
                glVertex3f( p1.x + opposite.x, p1.y + opposite.y, top );
                glVertex3f( p1.x + side.x, p1.y + side.y, top );
                glVertex3f( p2.x + side.x, p2.y + side.y, top );
                glVertex3f( p2.x + opposite.x, p2.y + opposite.y, top );
            }
        }
        return;
    }

    // the clean arena draws its own walls in place of the core
    if ( sr_cleanArena )
        return;

    if (hfrac>0){
        if ( ( mode & gWallRenderMode_Lines && sg_renderBulkLines  ) ){

            BeginLines();

            upperlinecolor(r,g,b,a);
            glVertex3f(p1.x,p1.y,h*hfrac);
            upperlinecolor(r,g,b,a);
            glVertex3f(p2.x,p2.y,h*hfrac);
        }

        //glColor4f(r,g,b,a);

#ifdef XDEBUG
        REAL extrarise = 0;
        if ( this->id >= 0 )
        {
            extrarise = 1;
        }
#else
        static const REAL extrarise = 0;
#endif
        if ( mode & gWallRenderMode_Quads && sg_renderBulkQuads )
        {
            BeginQuads();

            glColor4f(r,g,b,1);
            glTexCoord2f(ta,hfrac);
            glVertex3f(p1.x,p1.y,extrarise);

            glColor4f(r,g,b,1);
            glTexCoord2f(ta,0);
            glVertex3f(p1.x,p1.y,extrarise + h*hfrac);

            glColor4f(r,g,b,1);
            glTexCoord2f(te,0);
            glVertex3f(p2.x,p2.y,extrarise + h*hfrac);

            glColor4f(r,g,b,1);
            glTexCoord2f(te,hfrac);
            glVertex3f(p2.x,p2.y,extrarise);
        }
    }
}

static inline REAL hfunc(REAL x){return 1-(x*x)/2;}
//static inline REAL hfunc(REAL x){return 1-(x*x);}
static inline REAL cfunc(REAL x){return (x*x);}
//static inline REAL afunc(REAL x){return 1-(x*x)/2;}
static inline REAL afunc(REAL x){return 1-(x*x);}
static inline REAL sfunc(REAL x){return (x*x);}
//static inline REAL xfunc(REAL x){return (x+x*x)/2;}
static inline REAL xfunc(REAL x){return REAL((x*.2+x*x)/2);}

void gNetPlayerWall::RenderBegin(const eCoord &p1,const eCoord &pp2,REAL ta,REAL te,REAL ra,REAL re,REAL r,REAL g,REAL b,REAL a, gWallRenderMode mode ){
    if ( !cycle_ )
    {
        return;
    }

    REAL hfrac=1;

    eCoord p2 = pp2;

    if (re > 1){
        if (re > 2 || re <= ra)
            return;

        REAL ratio = (1-ra)/(re-ra);
        p2 = p1 + (pp2-p1)*ratio;
        te = ta + (te-ta)*ratio;
        re= 1;
    }

    if (bool(cycle_) && !cycle_->Alive()){
        REAL dt=(se_GameTime()-cycle_->deathTime-gCycle::WallsStayUpDelay())*2;
        if (dt>1) dt=1;
        if (dt>0)
        {
            REAL ca=REAL(.5/(dt+.5));
            REAL alpha=1-dt;
            if (alpha>1) alpha=1;
            hfrac=1-dt;

            r+=ca;
            b+=ca;
            g+=ca;
        }
        //a*=alpha;
    }

    REAL h = ( mode & gWallRenderMode_Clean ) ? sg_CleanWallHeight() : 1;

    eCoord ppos=cycle_->PredictPosition() - cycle_->dir*REAL(gCYCLE_LEN);

    if( !good(ppos.x) || !good(ppos.y) ||
        !good(p1.x)   || !good(p1.y) ||
        !good(p2.x)   || !good(p2.y) ||
        !good(ra)   || !good(re) ||
        !good(ta)   || !good(te) ||
        !good(h)   || !good(hfrac) ||
        !good(cycle_->dir.x)   || !good(cycle_->dir.y) ||
        !good(cycle_->skew) ||
        !good(r)   || !good(g) || !good(b) || !good(a)
        )
    {
#ifdef DEBUG
        con << "Bad wall data!\n";
        st_Breakpoint();
#endif
        return;
    }

    if ( mode & gWallRenderMode_Clean )
    {
        // The last stretch behind the cycle is drawn exactly where the wall
        // is: the corner of a turn is there, square, in the frame the turn is
        // made. (The core bends this stretch towards the cycle's tail. Drawn
        // solid, that is a corner that takes a moment to straighten after
        // every turn.) What gives way towards the cycle is the wall's size.
        // It leaves the notch in the tail of the arrow the cycle is drawn as
        // as a point, level with the arrow there and in the arrow's paint,
        // and over the next few lengths comes up to its height and out to its
        // width: a blade drawn out of the arrow, not a wall that stops behind
        // it. The measure is the way back along the trail, so the stretch
        // before a corner goes on growing after the turn. That stretch is
        // also the part the server has yet to agree to over a network: its
        // end still moves when the server puts the cycle elsewhere or a
        // predicted enemy turns out to have turned, and it should not look
        // more settled than it is.
        static const REAL stretch = gBEG_LEN * SEGLEN;  // what ra and re count in
        // where the wall leaves the cycle behind it: the arrow's notch, or
        // the mesh cycle's rear axle (sg_CleanWallTip); how high and wide it
        // is there, and the way from there to the full wall. What lies nearer
        // the cycle along the trail is not drawn, in any of the passes: wall,
        // top line, mirror image, shadow.
        gCleanWallTip const tip = sg_CleanWallTip();
        REAL const notchBack = tip.leaves;

        // how far behind the cycle, along the trail, the piece begins and ends
        REAL const backBegin = ( 1 - ra ) * stretch;
        REAL backEnd = ( 1 - re ) * stretch;
        REAL const span = backBegin - backEnd;
        if ( backEnd < notchBack )
            backEnd = notchBack;

        if ( hfrac > 0 && span > EPS && backBegin > backEnd )
        {
            // the points it is drawn through: its ends, and in between enough
            // of them for the rise to be a curve
            REAL steps[ sg_cleanTipPoints ];
            int const count = sg_CleanWallTipBacks( tip, steps, sg_cleanTipPoints - 2 );
            REAL back[sg_cleanTipPoints];
            int points = 0;
            back[points++] = backBegin;
            for ( int i = count - 1; i >= 0; --i )
                if ( steps[i] < backBegin && steps[i] > backEnd )
                    back[points++] = steps[i];
            back[points++] = backEnd;

            gCleanTipPoint point[sg_cleanTipPoints];
            for ( int i = 0; i < points; ++i )
            {
                point[i].at = p1 + ( p2 - p1 ) * ( ( backBegin - back[i] ) / span );
                sg_CleanTipShape( tip, back[i], h * hfrac, point[i] );
            }

            BeginQuads();
            sg_CleanTip( point, points, r, g, b, a, mode );

            // where the top line leaves the mesh cycle's tail: the emission point
            if ( ( mode & gWallRenderMode_Top ) && !tip.arrow && cycle_->Alive() && ( 1 - re ) * stretch <= notchBack )
                sg_CleanEmissionPoint( point[points - 1].at, point[points - 1].height, r, g, b );
        }
        return;
    }

    if ( mode & gWallRenderMode_Glow )
    {
        if ( hfrac > 0 && TrailGlowEnabled() )
        {
            eCoord side;
            if ( !sg_TrailGlowSide( p1, p2, side ) )
            {
                // A just-created tip can briefly have coincident endpoints.
                // Cycle direction is unit length and provides the same wall
                // normal without changing the tip's simulated position.
                side = eCoord( -cycle_->dir.y * sg_trailGlowHalfWidth,
                                cycle_->dir.x * sg_trailGlowHalfWidth );
            }

            static const int glowSegments = 5;
            static const REAL glowSegmentInverse = 1.0f / glowSegments;
            REAL glow = a * TrailGlowIntensity();

            // Offset sides follow the same five-segment live-tip curve.
            for ( int sign = -1; sign <= 1; sign += 2 )
            {
                eCoord offset = side * REAL( sign );
                BeginQuadStrip();
                for ( int i = 0; i <= glowSegments; ++i )
                {
                    REAL frag = i * glowSegmentInverse;
                    REAL rat = ra + frag * ( re - ra );
                    REAL x = ( p1.x + frag * ( p2.x - p1.x ) ) * ( 1 - xfunc( rat ) ) + ppos.x * xfunc( rat );
                    REAL y = ( p1.y + frag * ( p2.y - p1.y ) ) * ( 1 - xfunc( rat ) ) + ppos.y * xfunc( rat );
                    REAL H = h * hfrac * hfunc( rat );
                    REAL bottom = sg_trailGlowBaseRise * hfrac * afunc( rat );
                    REAL rise = sg_trailGlowTopRise * hfrac * afunc( rat );
                    REAL alpha = glow * afunc( rat ) * .10f;

                    glColor4f( r + cfunc( rat ), g + cfunc( rat ), b + cfunc( rat ), alpha );
                    glVertex3f( x + offset.x, y + offset.y, bottom );
                    glVertex3f( x + H * cycle_->skew * sfunc( rat ) * cycle_->dir.y + offset.x,
                                y - H * cycle_->skew * sfunc( rat ) * cycle_->dir.x + offset.y,
                                H + rise );
                }
                RenderEnd();
            }

            // Top ribbon completes the shell and is especially visible from
            // the classic raised cameras.
            BeginQuadStrip();
            for ( int i = 0; i <= glowSegments; ++i )
            {
                REAL frag = i * glowSegmentInverse;
                REAL rat = ra + frag * ( re - ra );
                REAL x = ( p1.x + frag * ( p2.x - p1.x ) ) * ( 1 - xfunc( rat ) ) + ppos.x * xfunc( rat );
                REAL y = ( p1.y + frag * ( p2.y - p1.y ) ) * ( 1 - xfunc( rat ) ) + ppos.y * xfunc( rat );
                REAL H = h * hfrac * hfunc( rat );
                REAL rise = sg_trailGlowTopRise * hfrac * afunc( rat );
                REAL topX = x + H * cycle_->skew * sfunc( rat ) * cycle_->dir.y;
                REAL topY = y - H * cycle_->skew * sfunc( rat ) * cycle_->dir.x;
                REAL alpha = glow * afunc( rat ) * .16f;

                glColor4f( r + cfunc( rat ), g + cfunc( rat ), b + cfunc( rat ), alpha );
                glVertex3f( topX - side.x, topY - side.y, H + rise );
                glVertex3f( topX + side.x, topY + side.y, H + rise );
            }
            RenderEnd();
        }
        return;
    }

    // the clean arena draws its own walls in place of the core
    if ( sr_cleanArena )
        return;

    if ( hfrac>0 ){
        if( mode & gWallRenderMode_Lines && sg_renderBeginLines )
        {
        //REAL H=h*hfrac;
#define segs 5
#define seginv (1/float(segs))
            BeginLineStrip();

            // upperlinecolor(r,g,b,a);//a*afunc(rat));

            for (int i=0;i<=segs;i++){
                REAL frag=i*seginv;
                REAL rat=ra+frag*(re-ra);
                REAL x=(p1.x+frag*(p2.x-p1.x))*(1-xfunc(rat))+ppos.x*xfunc(rat);
                REAL y=(p1.y+frag*(p2.y-p1.y))*(1-xfunc(rat))+ppos.y*xfunc(rat);

                REAL H=h*hfrac*hfunc(rat);
                upperlinecolor(r,g,b,a*afunc(rat));
                glVertex3f(x+H*cycle_->skew*sfunc(rat)*cycle_->dir.y,
                           y-H*cycle_->skew*sfunc(rat)*cycle_->dir.x,
                           H);//+se_cameraZ*.005);
            }
        }
    }

    if( mode & gWallRenderMode_Quads && sg_renderBeginQuads )
    {
        BeginQuadStrip();

        for (int i=0;i<=segs;i++){
            REAL frag=i*seginv;
            REAL rat=ra+frag*(re-ra);
            REAL x=(p1.x+frag*(p2.x-p1.x))*(1-xfunc(rat))+ppos.x*xfunc(rat);
            REAL y=(p1.y+frag*(p2.y-p1.y))*(1-xfunc(rat))+ppos.y*xfunc(rat);

            // bottom
            glColor4f(r+cfunc(rat),g+cfunc(rat),b+cfunc(rat),a*afunc(rat));
            glTexCoord2f(ta+(te-ta)*frag,hfrac);
            glVertex3f(x,y,0);

            // top
            //glTexCoord2f(ta+(te-ta)*frag,hfrac*(1-hfunc(rat)));
            glColor4f(r+cfunc(rat),g+cfunc(rat),b+cfunc(rat),a*afunc(rat));
            glTexCoord2f(ta+(te-ta)*frag,0);
            REAL H=h*hfrac*hfunc(rat);
            glVertex3f(x+H*cycle_->skew*sfunc(rat)*cycle_->dir.y,
                       y-H*cycle_->skew*sfunc(rat)*cycle_->dir.x,
                       H);
        }
    }

    // don't mix strips of different wall segments
    RenderEnd();
}

// ---- clean arena: round corners (RCL_TRAIL_ROUND) ----

namespace
{
    // an arc's points are no further apart than this, and turn no more than
    // this (6 degrees: at least 8 for a quarter turn, so it reads round)
    static const REAL sg_roundPiece = .5f;
    static const REAL sg_roundPieceTurn = .10472f;

    // a wall of a cycle, with what its ends give to round corners this frame
    struct gRoundWall
    {
        gNetPlayerWall * wall;
        bool cached;        // drawn from the cycle's display lists
        REAL cut[2];
        eCoord from;
        eCoord at;          // where its line and the one before cross
        REAL arc;           // how far the arc reaches from there
    };

    bool sg_RoundEarlier( gRoundWall const & a, gRoundWall const & b )
    {
        return a.wall->BegPos() < b.wall->BegPos();
    }
}

REAL gNetPlayerWall::SolidUntil( bool fromEnd ) const
{
    // stretch i runs from coords_(i) to coords_(i+1), a wall where coords_(i) says so
    int const last = coords_.Len() - 2;
    if ( last < 0 )
        return fromEnd ? EndPos() : BegPos();
    if ( fromEnd )
    {
        int i = last;
        while ( i > 0 && coords_(i - 1).IsDangerous )
            --i;
        return coords_(i).Pos;
    }
    int i = 0;
    while ( i < last && coords_(i + 1).IsDangerous )
        ++i;
    return coords_(i + 1).Pos;
}

// Where two walls of a cycle meet, the corner is drawn as a circle's arc
// that touches both, of the radius asked for or less: what it takes from
// each wall is never more than half of the unbroken stretch beside it, so
// two corners never overlap. The newest corner grows round with the wall
// drawn past it, from nothing: it is never round ahead of what is there,
// and never turns from sharp to round all at once (it did, a little behind
// the cycle at every turn: one of the flickers Jamie saw). Everything else
// about the walls, what the game plays with, the map and the classic arena
// keep the corners.
void gNetPlayerWall::RoundCorners( gCycle * cycle )
{
    if ( !cycle )
        return;
    gCycleWallsDisplayListManager & lists = cycle->displayList_;
    double const frame = tSysTimeFloat();
    if ( lists.roundedAt_ == frame )
        return;
    lists.roundedAt_ = frame;
    rCPUTimer::Scope stage( rCPUTimer::Stage_Corners );

    // the walls in the cycle's lists were drawn at one height; at another
    // (the mesh cycle read, the setting or the model changed) they are drawn anew
    REAL const height = sr_cleanArena ? sg_CleanWallHeight() : 1;
    if ( height != lists.wallHeight_ )
    {
        lists.wallHeight_ = height;
        lists.Clear( 0 );
    }

    static std::vector< gRoundWall > walls;
    walls.clear();
    for ( int list = 0; list < 2; ++list )
        for ( gNetPlayerWall * run = list ? lists.wallList_ : lists.wallsWithDisplayList_; run; run = run->Next() )
        {
            gRoundWall const wall = { run, list == 0, { 0, 0 }, eCoord(), eCoord(), 0 };
            walls.push_back( wall );
        }

    REAL const round = sr_cleanArena ? sg_CleanTrailRound() : 0;
    if ( round > 0 && walls.size() >= 2 )
    {
        std::sort( walls.begin(), walls.end(), sg_RoundEarlier );

        // how far the wall is drawn, as RenderList has it: from where a
        // wall of limited length is cut, to where it leaves the cycle
        REAL time = cycle->currentWall ? cycle->currentWall->EndPos() : cycle->GetDistance();
        if ( !cycle->Alive() )
            time += ( se_GameTime() - cycle->deathTime ) * SEGLEN;
        REAL const drawnEnd = time - ( sg_simpleTrail ? REAL( gBEG_LEN_GIVEUP * SEGLEN ) : sg_CleanWallStart() );
        REAL const drawnStart = gCycle::WallsLength() > 0 ? cycle->GetDistance() - cycle->ThisWallsLength() : -1E30f;

        // How far apart a wall's end and the next one's start may be and
        // still make one corner. Right after a turn the client's own walls
        // can disagree for a round trip: the old one already reaches where
        // the server had the turn, the new one starts where the client had
        // it, a little before. The corner was sharp for that moment (the old
        // wall poking past the new one) and turned round all at once.
        static const REAL apart = .5f;
        for ( size_t i = 0; i < walls.size(); ++i )
        {
            gNetPlayerWall * const a = walls[i].wall;
            if ( a->coords_.Len() < 2 || !a->coords_( a->coords_.Len() - 2 ).IsDangerous )
                continue;
            REAL const inLength = sqrt( a->dir.NormSquared() );
            if ( !( inLength > 0 ) )
                continue;
            eCoord const in = a->dir * ( 1 / inLength );
            // what of it is drawn up to the corner, unbroken
            REAL const before = a->EndPos() - std::max( a->SolidUntil( true ), drawnStart );

            // the walls that start where it ends
            for ( size_t j = i + 1; j < walls.size() && walls[j].wall->BegPos() <= a->EndPos() + apart; ++j )
            {
                gNetPlayerWall * const b = walls[j].wall;
                if ( fabs( b->BegPos() - a->EndPos() ) > apart || ( b->beg - a->end ).NormSquared() > apart * apart ||
                     b->coords_.Len() < 2 || !b->coords_( 0 ).IsDangerous )
                    continue;
                REAL const outLength = sqrt( b->dir.NormSquared() );
                if ( !( outLength > 0 ) )
                    continue;
                eCoord const out = b->dir * ( 1 / outLength );
                REAL const cross = in.x * out.y - in.y * out.x;
                REAL const turn = atan2( fabs( cross ), in.x * out.x + in.y * out.y );
                // no corner to speak of, or a turn right round
                if ( turn < .02f || turn > 3.12f )
                    continue;

                // The corner is where the two walls' lines cross; the old wall
                // may reach a little past it (or stop short), the new one start
                // a little before it (or after), when they disagree as above.
                REAL const s = ( ( b->beg.x - a->end.x ) * out.y - ( b->beg.y - a->end.y ) * out.x ) / cross;
                if ( fabs( s ) > 2 * apart )
                    continue;
                eCoord const at = a->end + in * s;
                REAL const pastA = -s;
                REAL const startB = eCoord::F( at - b->beg, out );
                if ( fabs( startB ) > 2 * apart )
                    continue;

                REAL cut = round * tan( turn * .5f );
                cut = std::min( cut, ( before - pastA ) * .5f );
                // half of what there is of the wall after it so far, which
                // for the newest grows as it is laid
                cut = std::min( cut, ( b->SolidUntil( false ) - b->BegPos() - startB ) * .5f );
                // and half of what is drawn of it past the corner: it grows
                // round as the drawn wall comes out of the cycle
                cut = std::min( cut, ( drawnEnd - b->BegPos() - startB ) * .5f );
                if ( !( cut > 1E-3f ) || cut + pastA < -1E-3f || cut + startB < -1E-3f )
                    continue;

                // what each wall leaves out: up to the arc's ends (a little
                // more than nothing, which would read as a sharp corner)
                walls[i].cut[1] = std::max( cut + pastA, REAL( 1E-4f ) );
                walls[j].cut[0] = std::max( cut + startB, REAL( 1E-4f ) );
                walls[j].from = in;
                walls[j].at = at;
                walls[j].arc = cut;
            }
        }
    }

    // what changed; a wall whose drawing is cached needs the lists made again
    bool stale = false;
    for ( size_t i = 0; i < walls.size(); ++i )
    {
        gRoundWall const & w = walls[i];
        gNetPlayerWall * const wall = w.wall;
        bool const differs = fabs( wall->roundCut_[0] - w.cut[0] ) > 1E-4f || fabs( wall->roundCut_[1] - w.cut[1] ) > 1E-4f ||
                             ( w.cut[0] > 0 && ( ( wall->roundFrom_ - w.from ).NormSquared() > 1E-8f ||
                                                 ( wall->roundAt_ - w.at ).NormSquared() > 1E-8f || fabs( wall->roundArc_ - w.arc ) > 1E-4f ) );
        if ( !differs )
            continue;
        wall->roundCut_[0] = w.cut[0];
        wall->roundCut_[1] = w.cut[1];
        wall->roundFrom_ = w.from;
        wall->roundAt_ = w.at;
        wall->roundArc_ = w.arc;
        stale = stale || w.cached;
    }
    if ( stale )
        lists.Clear( 0 );
}

// The corner at this wall's start, with the wall before it: a circle's arc
// that touches both, in pieces, in the given pass. Each point of it counts as
// lying as far along the trail as on the sharp corner, from where the wall
// before stops to where this one starts, so that near the cycle it comes up
// out of it and grows to its width as the walls beside it do.
void gNetPlayerWall::RenderRoundCorner( REAL r, REAL g, REAL b, REAL a, gWallRenderMode mode )
{
    REAL const cut = roundArc_;
    REAL const fromLength = sqrt( roundFrom_.NormSquared() ), toLength = sqrt( dir.NormSquared() );
    if ( !( cut > 0 ) || !( fromLength > 0 ) || !( toLength > 0 ) || !cycle_ )
        return;
    eCoord const in = roundFrom_ * ( 1 / fromLength ), out = dir * ( 1 / toLength );
    REAL const cross = in.x * out.y - in.y * out.x;
    REAL const turn = atan2( fabs( cross ), in.x * out.x + in.y * out.y );
    REAL const half = tan( turn * .5f );
    if ( !( half > 1E-3f ) )
        return;
    REAL const radius = cut / half;

    // a dead cycle's walls sink and pale, as RenderNormal has them
    REAL hfrac = 1;
    if ( !cycle_->Alive() && gCycle::WallsStayUpDelay() >= 0 )
    {
        REAL const dt = ( se_GameTime() - cycle_->deathTime - gCycle::WallsStayUpDelay() ) * 2;
        if ( dt > 1 )
            return;
        if ( dt >= 0 )
        {
            REAL const ca = REAL( .5 / ( dt + .5 ) );
            r += ca;
            g += ca;
            b += ca;
            a *= 1 - dt;
            hfrac = 1 - dt;
        }
    }
    if ( !( hfrac > 0 ) )
        return;

    // how far behind the cycle each point is, as RenderList measures it
    REAL time = cycle_->currentWall ? cycle_->currentWall->EndPos() : cycle_->GetDistance();
    if ( !cycle_->Alive() )
        time += ( se_GameTime() - cycle_->deathTime ) * SEGLEN;
    // as RenderBegin comes out of the cycle
    gCleanWallTip const tip = sg_CleanWallTip();
    REAL const h = sg_CleanWallHeight();

    // From where the wall before stops, round the inside of the turn, as one
    // bending stretch (sg_CleanCurve): a point every 6 degrees or half unit,
    // each with its own facing, so it reads round and is shaded smoothly,
    // with no joints and no stripes (Jamie: "the corners are jagged").
    eCoord const inside = cross > 0 ? eCoord( -in.y, in.x ) : eCoord( in.y, -in.x );
    eCoord const start = roundAt_ - in * cut;
    eCoord const centre = start + inside * radius;
    eCoord const spoke = start - centre;
    REAL const sense = cross > 0 ? 1 : -1;
    int pieces = int( ceil( turn / sg_roundPieceTurn ) );
    int const byLength = int( ceil( radius * turn / sg_roundPiece ) );
    if ( pieces < byLength )
        pieces = byLength;
    if ( pieces < 2 )
        pieces = 2;
    if ( pieces > sg_cleanCurvePoints - 1 )
        pieces = sg_cleanCurvePoints - 1;
    // where the corner lies along the trail: this wall leaves out the arc's
    // reach past it and what it starts before it
    REAL const corner = BegPos() + roundCut_[0] - cut;

    gCleanTipPoint point[ sg_cleanCurvePoints ];
    eCoord normal[ sg_cleanCurvePoints ];
    for ( int k = 0; k <= pieces; ++k )
    {
        REAL const f = REAL( k ) / pieces;
        REAL const angle = sense * turn * f;
        REAL const c = cos( angle ), s = sin( angle );
        gCleanTipPoint & p = point[k];
        p.at = centre + eCoord( spoke.x * c - spoke.y * s, spoke.x * s + spoke.y * c );
        // its left side faces left of the way it runs there
        eCoord const way( in.x * c - in.y * s, in.x * s + in.y * c );
        normal[k] = eCoord( -way.y, way.x );
        // a simple trail has no rise: as far back as can be
        REAL const back = sg_simpleTrail ? 1E30f : time - ( corner - cut + 2 * cut * f );
        sg_CleanTipShape( tip, back, h * hfrac, p );
    }
    // Its light goes over from the one wall's to the other's as it turns,
    // eased in and out, so the corner is one smooth sweep from tone to tone.
    // By the way each point faces, the sun's two tones (sg_CleanFaceLight)
    // met in a short blend somewhere on the arc: a crease across the corner.
    REAL tones[ sg_cleanCurvePoints ][2];
    for ( int side = 0; side < 2; ++side )
    {
        REAL const flip = side ? -1 : 1;
        REAL const from = sg_CleanFaceLight( normal[0] * flip ), to = sg_CleanFaceLight( normal[pieces] * flip );
        for ( int k = 0; k <= pieces; ++k )
        {
            REAL const f = REAL( k ) / pieces;
            tones[k][side] = from + ( to - from ) * f * f * ( 3 - 2 * f );
        }
    }

    // the line along the top is a strip of its own
    if ( !( mode & gWallRenderMode_Top ) )
        BeginQuads();
    sg_CleanCurve( point, normal, pieces + 1, r, g, b, a, mode, tones );
}
#endif

void gNetPlayerWall::SetEndTime(REAL t){
    CHECKWALL;

    REAL BegTime = coords_( coords_.Len() -2 ).Time;
    if ( t < BegTime )
    {
        t = BegTime;
    }

    coords_(coords_.Len()-1).Time = t;

    CHECKWALL;

}

void gNetPlayerWall::SetEndPos(REAL ep){
    CHECKWALL;

    REAL BegPos = coords_( coords_.Len() -2 ).Pos;
    if ( ep < BegPos )
    {
        ep = BegPos;
    }

    coords_(coords_.Len()-1).Pos = ep;

    CHECKWALL;
}

REAL gPlayerWall::BlockHeight() const{
    if (bool(cycle_) && cycle_->Alive()==1)
        return 1;
    else
        return 0;
}

REAL gPlayerWall::SeeHeight() const{
    return BlockHeight();
}


gCycle *gPlayerWall::Cycle() const {return cycle_;}
gCycleMovement *gPlayerWall::CycleMovement() const {return cycle_;}
gNetPlayerWall *gPlayerWall::NetWall() const {return netWall_;}

void gPlayerWall::Insert()
{
    CHECKWALL;

    eWall::Insert();
}

void gPlayerWall::Check() const
{
    netWall_->Check();
#ifdef DEBUG
    REAL range = 5 * fabs(begDist_) + fabs(endDist_) * EPS;
    tASSERT( begDist_ <= endDist_ + range );
    tASSERT( begDist_ >= netWall_->Pos( 0 ) - range );
    tASSERT( endDist_ <= netWall_->Pos( 1 ) + range );
#endif
}

REAL gPlayerWall::LocalToGlobal( REAL a ) const
{
    CHECKWALL;

    tASSERT( good( a ) );

    REAL dist = begDist_ + a * ( endDist_ - begDist_ );
    REAL ret = netWall_->Alpha( dist );

    tASSERT( good( ret ) );

    return ret;
}

void gNetPlayerWall::ClearDisplayList( int inhibitThis, int inhibitCycle )
{
#ifndef DEDICATED
    if ( CanHaveDisplayList() && cycle_ && inhibitCycle >= 0 )
    {
        cycle_->displayList_.Clear( inhibitCycle );
    }
    displayListInhibition_ = inhibitThis;
#endif
}

REAL gPlayerWall::GlobalToLocal( REAL a ) const
{
    CHECKWALL;

    tASSERT( good( a ) );

    REAL dist = netWall_->Pos( a );

    REAL div = ( endDist_ - begDist_ );
    if ( div == 0 )
    {
        return .5f;
    }
    else
    {
        REAL ret = ( dist - begDist_ ) / div;

        tASSERT( good( ret ) );

        return ret;
    }
}

REAL gPlayerWall::Time(REAL a) const
{
    tASSERT( good( a ) );

    return netWall_->Time( LocalToGlobal( a ) );
}

REAL gPlayerWall::Pos(REAL a) const
{
    CHECKWALL;

    tASSERT( good( a ) );

    return begDist_ + ( endDist_ - begDist_ ) * a;
}

namespace
{
// return a in [0,1] so that begin + (end - begin)*a == inBetween, or as close as possible
inline REAL GetAlpha(REAL begin, REAL end, REAL inBetween)
{
    REAL diff = ( end - begin );

    if ( diff > 0 )
    {
        REAL a = (inBetween - begin) / diff;

        // can happen from time to time due to numeric instabilities, especially in HR.
        // tASSERT ( -.001 < a );
        // tASSERT ( 1.001 > a );

        clamp01(a);
        return a;
    }

    if(inBetween < begin)
        return 0;
    if(inBetween > end)
        return 1;

    return 0.5;
}
}

REAL gPlayerWall::Alpha(REAL pos) const
{
    CHECKWALL;

    return ::GetAlpha(begDist_, endDist_, pos);
}

bool gPlayerWall::IsDangerousAnywhere( REAL time ) const
{
    CHECKWALL;

    return netWall_->IsDangerousAnywhere( time );
}

bool gPlayerWall::IsDangerous( REAL a, REAL time ) const
{
    CHECKWALL;

    return netWall_->IsDangerous( LocalToGlobal( a ), time );
}

// returns the guy who holed here
gExplosion * gPlayerWall::Holer( REAL a, REAL time ) const
{
    CHECKWALL;

    return netWall_->Holer( LocalToGlobal( a ), time );
}

REAL gPlayerWall::EndPos() const
{
    CHECKWALL;

    return this->endDist_;
}

REAL gPlayerWall::BegPos() const
{
    CHECKWALL;

    return this->begDist_;
}

REAL gPlayerWall::EndTime() const
{
    CHECKWALL;

    return netWall_->Time( netWall_->Alpha( this->endDist_ ) );
}

REAL gPlayerWall::BegTime() const
{
    CHECKWALL;

    return netWall_->Time( netWall_->Alpha( this->begDist_ ) );
}

void gPlayerWall::BlowHole	( REAL beg, REAL end, gExplosion * holer )
{
    CHECKWALL;

    this->netWall_->BlowHole( beg, end, holer );
}

/*
void gPlayerWall::Clamp	(  )
{
	tASSERT( coords.Len() >= 2 );

	// clamp beginning
	int begin = IndexAlpha(0.0f);
	gPlayerWallCoord* bcoord = &coords[begin];
	S_Mix( bcoord, 0.0f, bcoord[0] );

	// clamp end
	int end = IndexAlpha(1.0f);
	gPlayerWallCoord* ecoord = &coords[end];
	S_Mix( ecoord, 1.0f, ecoord[1] );

	// useful coordinates now lie between begin and end+1

	// throw away junk at the beginning
	if ( begin > 0 )
	{
		for ( int i = 0; i <= end + 1 - begin; ++i )
			coords[i] = coords[ i + begin ];
	}

	// throw away junk at the end
	coords.SetLen( end - begin + 2 );
}
*/

// ************************************************
// ************************************************


tList<gNetPlayerWall> sg_netPlayerWalls;
tList<gNetPlayerWall> sg_netPlayerWallsGridded;


void gNetPlayerWall::CreateEdge()
{
    if ( this->edge_ )
        return;

    if (this->cycle_)
    {
        gPlayerWall* w = tNEW(gPlayerWall)(this,
                                           this->cycle_);

        this->edge_=tNEW(eTempEdge)(beg,
                                    end,
                                    w );
    }
    else
    {
        this->edge_ = NULL;
        return;
    }
}

void gNetPlayerWall::InitAfterCreation()
{
    nNetObject::InitAfterCreation();
    MyInitAfterCreation();
}

void gNetPlayerWall::InitArray()
{
    REAL ep = dbegin+sqrt((beg-end).NormSquared());
    REAL sp = dbegin;

    if ( ep < sp )
    {
        ep = sp;
    }

    if ( tEnd < tBeg )
    {
        tEnd = tBeg;
    }

    coords_.SetLen(2);
    coords_[0].Pos   		= sp;
    coords_[0].Time  		= tBeg;
    coords_[0].IsDangerous   = true;
    coords_[1].Pos   		= ep;
    coords_[1].Time  		= tEnd;
    coords_[1].IsDangerous   = true;
}

void gNetPlayerWall::MyInitAfterCreation()
{
#ifndef DEDICATED
    // put yourself into rendering list
    if ( cycle_ )
    {
        Insert( cycle_->displayList_.wallList_ );
    }
#endif

    //w=
#ifdef DEBUG
    if (!std::isfinite(end.x) || !std::isfinite(end.y))
        st_Breakpoint();

    if (!std::isfinite(beg.x) || !std::isfinite(beg.y))
        st_Breakpoint();
#endif

    if ( coords_.Len() < 2 )
    {
        InitArray();
    }

    CreateEdge();

    id=-1;
    griddedid=-1;
    sg_netPlayerWalls.Add(this,id);

    if ( !Wall() )
        return;
    tASSERT( Wall()->Splittable() );

    for (int i=MAX_VIEWERS-1;i>=0;i--)
        Wall()->SetVisHeight(i,0);

    Wall()->Remove();

    ClearDisplayList();
}



gNetPlayerWall::gNetPlayerWall(gCycle *cyc,
                               const eCoord &begi,const eCoord &d,
                               REAL tBegi, REAL dbeg)
        :nNetObject(cyc->Owner()),
        id(-1),griddedid(-1),
        cycle_(cyc),lastWall_(NULL),dir(d),dbegin(dbeg),
        beg(begi),end(begi),tBeg(tBegi),tEnd(tBegi),
        inGrid(false){
    preliminary=(sn_GetNetState()==nCLIENT);
    obsoleted_=-100;
    gridding=1E+20;
    displayListInhibition_=2;
#ifndef DEDICATED
    roundCut_[0] = roundCut_[1] = 0;
    roundArc_ = 0;
#endif
    MyInitAfterCreation();
}

/*
void gNetPlayerWall::Update(REAL Tend,REAL dend){
	if (!inGrid){
		tEnd=Tend;
		end=beg + dir*(dend-dbegin);

#ifdef DEBUG
		if (!std::isfinite(end.x) || !std::isfinite(end.y))
			st_Breakpoint();
#endif

		if (e)
			e->Coord(1) = end;

		gPlayerWall *w = Wall();
		if (w){
			w->SetEndTime(tEnd);
			w->SetEndPos(dend);
			w->CalcLen();
		}
	}
}
*/

void gNetPlayerWall::Update(REAL Tend,const eCoord &pend)
{
    CHECKWALL;

    if (!inGrid && ( preliminary || sn_GetNetState() != nCLIENT ) )
    {
        real_Update( Tend, pend, false );
    }

    CHECKWALL;
}

void gNetPlayerWall::real_Update(REAL Tend,const eCoord &pend, bool force )
{
    // duplicate last coords entry if its dangerousness disagrees with the previous entry.
    if ( coords_.Len() >= 2 && coords_[ coords_.Len()-2 ].IsDangerous != coords_[ coords_.Len()-1 ].IsDangerous )
    {
        Checkpoint();
    }

    tEnd=Tend;
    end=pend;

    // make sure the wall points forward
    REAL forward = eCoord::F( end-beg, dir )/dir.NormSquared();
    if ( forward < 0 )
    {
        end = beg;
        tEnd = tBeg;
    }

#ifdef DEBUG
    if (!std::isfinite(end.x) || !std::isfinite(end.y))
        st_Breakpoint();
#endif

    eCoord odir=dir.Turn(0,1);
    REAL x=eCoord::F(odir,(end-beg))/dir.NormSquared();
    beg=beg+odir*x;

    if (bool( this->edge_ ) && this->edge_->Point(0) && this->edge_->Point(1)){
        this->edge_->Coord(1) = end;
        if ( !lastWall_ )
            this->edge_->Coord(0) = beg;
    }

    // determine the correct end position
    REAL endPos = 0;
    //if ( bool( this->cycle_ ) && !force )
    //{
    //    endPos =  this->cycle_->GetDistance();
    //}
    //else
    {
        endPos = dbegin + eCoord::F(dir, end - beg )/dir.NormSquared();
    }

    // delete coords_ entries that lie after the last one according to their distance; they're invalidated.
    {
        int len = coords_.Len();
        while ( len >= 3 && coords_[len-2].IsDangerous == coords_[len-1].IsDangerous && coords_[len-2].Pos > endPos )
        {
            coords_[len-2] = coords_[len-1];
            coords_.SetLen(len - 1);
            len = coords_.Len();
        }
    }

    // set end position and time
    SetEndTime(tEnd);
    SetEndPos(endPos);


    gPlayerWall *w = Wall();

    if ( w )
    {
        w->CalcLen();
        if ( !lastWall_ )
            w->begDist_ = dbegin;
        w->endDist_ = EndPos();
#ifdef DEBUG
        w->Check();
#endif
    }
}

void gNetPlayerWall::Checkpoint()
{
    CHECKWALL;

    // copy the last coordinate entry
    int len = coords_.Len();

#ifdef DEBUG
    if ( len > 100 )
    {
        st_Breakpoint();
    }
#endif

    // temporary is required to compensate for growing array nightmare
    coords_[len] = gPlayerWallCoord( coords_[len-1] );

    CHECKWALL;
}

void gNetPlayerWall::CopyIntoGrid(eGrid * grid, bool force){
    tJUST_CONTROLLED_PTR< gNetPlayerWall > keep( this );

    if (!inGrid && (force ||
                    (sn_GetNetState()!=nCLIENT || preliminary))){
        inGrid=true;
        gridding=REAL(se_GameTime()+1.0);
        if (sn_GetNetState()==nCLIENT)
        {
            // leave the wall lingering around for some time on the client
            gridding=se_GameTime()+40*sn_Connections[0].ping+10;

            // unless it is already obsoleted by a final wall or IS a final wall. Delete/grid it immediately then.
            if ( obsoleted_ > tEnd - .003f || !preliminary )
            {
                if ( grid )
                    real_CopyIntoGrid( grid );
                else
                    gridding=REAL(se_GameTime()+.000001);
            }
        }
        else
        {
            // copy it into the grid at the next opportunity for server/standalone mode
            RequestSync();
            if ( grid )
                real_CopyIntoGrid( grid );
            else
                gridding=REAL(se_GameTime()+.000001);
        }
    }
}

void gNetPlayerWall::real_CopyIntoGrid(eGrid *grid){
    //  con << "Gridding " << ID() << " : ";
    //con << "from " << *e->Point(0) << " to " << *e->Point(1) << '\n';

    tJUST_CONTROLLED_PTR< gNetPlayerWall > keep( this );

#ifdef DEBUG
    grid->Check();
#endif

    if (griddedid<0){
        if ( this->cycle_ )
        {
            tASSERT( static_cast< bool >(this->edge_) );
            tASSERT(Wall());
            tASSERT(Wall()->Splittable());

            if (preliminary){
                //delete this; // get rid of it
                tControlledPTR< nNetObject > bounce( this );

                sg_netPlayerWalls.Remove(this,id);
                sg_netPlayerWallsGridded.Add(this,griddedid);
                Wall()->Insert();
                this->ReleaseData();
                ClearDisplayList();
            }
            else{
                sg_netPlayerWallsGridded.Add(this,griddedid);
                sg_netPlayerWalls.Remove(this,id);
                if ( this->edge_ ){
                    Wall()->Insert();
                    this->edge_->CopyIntoGrid(this->cycle_->Grid());
                    this->edge_ = NULL;
                }
            }
        }
    }

#ifdef DEBUG
    grid->Check();
#endif

}

void gNetPlayerWall::PartialCopyIntoGrid(eGrid *grid){
    //  con << "Gridding " << ID() << " : ";
    //con << "from " << *e->Point(0) << " to " << *e->Point(1) << '\n';

    tJUST_CONTROLLED_PTR< gNetPlayerWall > keep( this );

#ifdef DEBUG
    grid->Check();
#endif

    if (griddedid<0 && bool(this->cycle_) && !preliminary ){

        // just copy the current edge into the grid
        if ( this->edge_ ){
            lastWall_ = Wall();
            Wall()->Insert();
            this->edge_->CopyIntoGrid(grid);
            this->edge_ = NULL;
        }

        // and create a new one just at the end bit
        gPlayerWall* w = tNEW(gPlayerWall)(this,
                                           this->cycle_);
        this->edge_=tNEW(eTempEdge)(end,
                                    end,
                                    w );

        // insert it into the list of not yet gridded walls
        w->Remove();

        // hack the beginning distance to be the same as the starting distance
        w->begDist_ = w->endDist_;
    }

    // add a new segment as a copy of the current one
    // int newCoord = coords_.Len();
    // coords_[newCoord]=coords_[newCoord-1];

#ifdef DEBUG
    grid->Check();
#endif

}

void gNetPlayerWall::s_CopyIntoGrid()
{
#ifdef DEBUG
    static int maxw=20;
    if (sg_netPlayerWalls.Len()>maxw)
        con << "Many walls: " << (maxw=sg_netPlayerWalls.Len()) << '\n';
#endif

    for (int i=sg_netPlayerWalls.Len()-1;i>=0;i--){
        gNetPlayerWall *w=sg_netPlayerWalls(i);
        if (w->inGrid && w->griddedid<0 && se_GameTime()>w->gridding)
            w->real_CopyIntoGrid(w->cycle_->Grid());
    }
}

void gNetPlayerWall::RealWallReceived( gNetPlayerWall* realWall )
{
    if (this->cycle_ )
    {
        tASSERT( realWall );
        tASSERT( preliminary && !realWall->preliminary );

        // accelerate gridding if the real wall is newer than this
        if ( tBeg + tEnd < 2 * realWall->tEnd )
        {
            REAL maxGridding=se_GameTime() + 2*sn_Connections[0].ping;
            if ( gridding > maxGridding )
                gridding = maxGridding;
        }

        // calculate the overlap between the real wall and this wall
        REAL overlap = 0;
        {
            REAL tEndThis = tEnd;
            // cut from the end if we're in prediction mode and this is an enemy wall
            if ( sr_predictObjects && this->cycle_->currentWall == this && Owner() != sn_myNetID )
            {
                tEndThis -= this->cycle_->Lag();
            }

            REAL tBegMin = tBeg;
            REAL tBegMax = realWall->tBeg;
            if ( tBegMin > tBegMax )
            {
                tBegMin = realWall->tBeg;
                tBegMax = tBeg;
            }

            REAL tEndMin = tEndThis;

            REAL tEndMax = realWall->tEnd;
            if ( tEndMin > tEndMax )
            {
                tEndMin = realWall->tEnd;
                tEndMax = tEndThis;
            }

            REAL denominator = tEndMax - tBegMin;
            if ( denominator > 0 )
                overlap = ( tEndMin - tBegMax ) / denominator;
        }

        // no overlap if directions don't match
        if ( overlap > 0 && fabs( dir * realWall->dir ) > 10 * EPS )
            overlap = 0;

        // no good overlap? Go home.
        if ( overlap < .8 )
            return;

        // mark current walls as to be deleted immediately after the cycle does no longer need it
        obsoleted_ = realWall->tEnd;

        // copy non-current walls into the grid immediately
        if (this->cycle_->currentWall!=this )
        {
            // replace pointer in cycle
            if (this->cycle_->lastWall==this)
            {
                this->cycle_->lastWall=realWall;

                /*
                // close seams (does not help, deactivated)
                if ( this->cycle_->currentWall && this->cycle_->currentWall->preliminary )
                {
                    this->cycle_->currentWall->tBeg   = realWall->tEnd;
                    this->cycle_->currentWall->coords_[0].Time   = realWall->tEnd;
                    this->cycle_->currentWall->dbegin = realWall->EndPos();
                }
                */
            }

            // delete this wall, it is no longer needed
            this->real_CopyIntoGrid( this->cycle_->Grid() );
        }
    }
}


void gNetPlayerWall::WriteCreate(nMessage &m)
{
    tASSERT( this->cycle_ );

    nNetObject::WriteCreate(m);
    m.Write(this->cycle_->ID());
    m << beg;
    m << dir;
    m << dbegin;
    m << tBeg;
    m << static_cast<int>(preliminary);
}

gNetPlayerWall::gNetPlayerWall(nMessage &m)
        :nNetObject(m),
        id(-1),griddedid(-1),
        cycle_(NULL),edge_(NULL), lastWall_(NULL),
        dir(0,0),dbegin(0),
        beg(0,0),end(0,0),
        tBeg(0),tEnd(0),
        inGrid(0)
{
    unsigned short cid;
    gridding=1E+20;
    displayListInhibition_=2;
#ifndef DEDICATED
    roundCut_[0] = roundCut_[1] = 0;
    roundArc_ = 0;
#endif
    m.Read(cid);
    cycle_=static_cast<gCycle *>(Object(cid));

    m >> beg;
    end=beg;
    m >> dir;
    m >> dbegin;

    m >> tBeg;
    {
        int preliminary;
        m >> preliminary;
        this->preliminary = preliminary;
    }

    obsoleted_=-100;

    this->InitArray();
}

eCoord gNetPlayerWall::Vec()
{
    if ( edge_ ) return edge_->Vec();
    else return eCoord();
}

gPlayerWall *gNetPlayerWall::Wall(){
    if (this->edge_)
    {
        eWall *w = this->edge_->Wall();

        return reinterpret_cast<gPlayerWall *>(w);
    }
    else
        return NULL;
}

void gNetPlayerWall::ReleaseData()
{
#ifndef DEDICATED
    // If the cycle's cached display list holds this wall, it has to be made
    // anew: the wall would stay on screen until something else changed it.
    if ( this->cycle_ )
    {
        for ( gNetPlayerWall * run = this->cycle_->displayList_.wallsWithDisplayList_; run; run = run->Next() )
        {
            if ( run == this )
            {
                this->cycle_->displayList_.Clear( 0 );
                break;
            }
        }
    }
#endif

    Remove();

    if (this->cycle_){
        if (this->cycle_->currentWall==this)
            this->cycle_->currentWall=NULL;
        if (this->cycle_->lastWall==this)
            this->cycle_->lastWall=NULL;
        if (this->cycle_->lastNetWall==this)
            this->cycle_->lastNetWall=NULL;
    }

    // tDESTROY(w);

    if (this->edge_)
    {
        if ( this->edge_->Wall() )
            this->edge_->Wall()->Insert();

        this->edge_ = NULL;  // w will be deleted with e
        //    tDESTROY_PTR(p1);
        //    tDESTROY_PTR(p2);
    }

    this->cycle_=NULL;
    this->edge_=NULL;
    //w=NULL;

    sg_netPlayerWalls.Remove(this,id);
    sg_netPlayerWallsGridded.Remove(this,griddedid);
}

gNetPlayerWall::~gNetPlayerWall()
{
    ReleaseData();
    ClearDisplayList();
}

bool gNetPlayerWall::ActionOnQuit()
{
    if ( sn_GetNetState() == nSERVER )
    {
        TakeOwnership();
        return false;
    }
    else
    {
        ReleaseData();

        return true;
    }
}

bool gNetPlayerWall::ClearToTransmit(int user) const{
#ifdef DEBUG
    if (nNetObject::DoDebugPrint() && bool( this->cycle_ ) )
    {
        if (!GridIsReady(user))
            con << "Not transfering gNetPlayerWall " << ID()
            << " for user " << user << " because the grid is not ready yet.\n";
        else if (!this->cycle_)
            con << "Not transfering gNetPlayerWall " << ID()
            << " for user " << user << " because it has no cycle!\n";
        else if (!this->cycle_->HasBeenTransmitted(user))
        {
            tString s;
            s << "No transfering gNetPlayerWall " << ID()
            << " for user " << user << " because ";
            this->cycle_->PrintName(s);
            s << " has not been transmitted.\n";
            con << s;
        }
    }
#endif

    return GridIsReady(user) && nNetObject::ClearToTransmit(user)
           && bool(this->cycle_) && this->cycle_->HasBeenTransmitted(user) && inGrid
           && this->IsDangerousAnywhere( se_GameTime() - 1.f );
}

void gNetPlayerWall::WriteSync(nMessage &m){
    nNetObject::WriteSync(m);

    if (inGrid){
        m << end; // the far end of the eWall
        m << tEnd; // the endTime
    }
    else{
        m << beg;
        m << tBeg;
    }
    m.Write(inGrid);

    if ( coords_.Len() > 2 || !coords_(0).IsDangerous || !coords_(1).IsDangerous )
    {
        unsigned short len = coords_.Len();
        m.Write( len );
        for ( int i = len-1; i>=0; --i )
        {
            const gPlayerWallCoord& coord = coords_(i);
            m << coord.IsDangerous;
            m << coord.Pos;
            m << coord.Time;
        }
    }
}

bool gNetPlayerWall::SyncIsNew(nMessage &m)
{
    //	return (nNetObject::SyncIsNew(m) && !inGrid);
    return nNetObject::SyncIsNew(m);
}

static bool sg_ServerSentHoles = false;

void gNetPlayerWall::ReadSync(nMessage &m){
    nNetObject::ReadSync(m);

    ClearDisplayList();

    REAL tEnd_new;
    eCoord end_new;

    m >> end_new;
    m >> tEnd_new;

    if ( tEnd_new < tBeg )
    {
        tEnd_new = tBeg;
    }

    unsigned short new_inGrid;
    m.Read(new_inGrid);

    if ( griddedid < 0 )
        CreateEdge();

    if ( ! m.End() )
    {
        unsigned short len;
        m.Read( len );

        coords_.SetLen( len );

        for ( int i = len-1; i>=0; --i )
        {
            gPlayerWallCoord& coord = coords_(i);
            m >> coord.IsDangerous;
            m >> coord.Pos;
            m >> coord.Time;
        }

        sg_ServerSentHoles = true;
    }

    real_Update(tEnd_new,end_new, true);

    if (Wall() && new_inGrid && !inGrid)
    {
        /*
        		if ( ( beg - end ).NormSquared() > 0.01f )
        		{
        			gExplosion::OnNewWall( Wall() );
        		}
        */

        CopyIntoGrid( NULL, true );

        if (!preliminary)
        {
            // inform preliminary walls
            for (int i=sg_netPlayerWalls.Len()-1;i>=0;i--)
            {
                gNetPlayerWall *o=sg_netPlayerWalls[i];
                if ( o != this && o->preliminary && o->cycle_ == this->cycle_ )
                {
                    o->RealWallReceived( this );
                }
            }

            // test whether this wall is newer than the last received wall in the cycle
            if ( ( 0 != this->cycle_ ) && ( !this->cycle_->lastNetWall || this->cycle_->lastNetWall->tBeg < this->tBeg ) )
            {
                this->cycle_->lastNetWall = this;
            }
        }
    }
    else
    {
        //		st_Breakpoint();
    }

#ifdef DEBUG
    if ( Wall() )
        Wall()->Check();
#endif
}

static nNOInitialisator<gNetPlayerWall> gNetPlayerWall_init(300,"gNetPlayerWall");

nDescriptor &gNetPlayerWall::CreatorDescriptor() const
{
    return gNetPlayerWall_init;
}

void gNetPlayerWall::PrintName(tString &s) const
{
    s << "gNetPlayerWall nr. " << id;
    if ( this->cycle_ )
    {
        s	<< " owned by ";
        this->cycle_->PrintName( s );
    }
}

gCycleMovement *gNetPlayerWall::CycleMovement() const {
    return cycle_;
}

void gNetPlayerWall::Clear()
{
    //	if( nCLIENT == sn_GetNetState() )
    //	return;

    int i;
    for (i=sg_netPlayerWalls.Len()-1;i>=0;i--){
        // sg_netPlayerWalls(i)->owner=sn_myNetID;
        //delete sg_netPlayerWalls(i);
        gNetPlayerWall* w = sg_netPlayerWalls(i);
        tControlledPTR< nNetObject > bounce( w );
        w->ReleaseData();

        sg_netPlayerWalls.Remove( w, w->id );

        if ( w->edge_ )
            w->edge_->Wall()->Insert();

    }
    for (i=sg_netPlayerWallsGridded.Len()-1;i>=0;i--){
        // sg_netPlayerWallsGridded(i)->owner=sn_myNetID;
        gNetPlayerWall* w = sg_netPlayerWallsGridded(i);
        tControlledPTR< nNetObject > bounce( w );
        w->ReleaseData();

        sg_netPlayerWallsGridded.Remove( w, w->griddedid );
    }
}


void gNetPlayerWall::Check() const
{
#ifdef DEBUG
    int i;
    for ( i = coords_.Len() -2 ; i>=0; --i )
    {
        gPlayerWallCoord* coords = &( coords_( i ) );
        tASSERT( coords[0].Pos <= coords[1].Pos );
        tASSERT( coords[0].Time <= coords[1].Time );
    }

    for ( i = coords_.Len() -1 ; i>=0; --i )
    {
        gPlayerWallCoord* coords = &( coords_( i ) );
        tASSERT( std::isfinite( coords[0].Pos ) );
        tASSERT( std::isfinite( coords[0].Time ) );
    }
#endif
}

int gNetPlayerWall::IndexPos(REAL d) const
{
    CHECKWALL;


    // get the first coord with smaller alpha than a
    int i = coords_.Len() - 2;
    while ( i >= 1 && coords_(i).Pos >= d)
        --i;

#ifdef DEBUG
    if (!( i >= 0 && i < coords_.Len() - 1 ))
    {
        st_Breakpoint();
    }
#endif

    return i;
}

int gNetPlayerWall::IndexAlpha(REAL a) const
{
    CHECKWALL;

    REAL d = Pos( a );

    return IndexPos( d );
}

REAL gNetPlayerWall::Time(REAL a) const
{
    tASSERT( good( a ) );

    CHECKWALL;

    const gPlayerWallCoord* coord = &coords_(IndexAlpha(a));
    REAL div = ( coord[1].Pos - coord[0].Pos );
    REAL alpha = 0.0f;
    if ( div > 0 )
    {
        alpha = ( Pos(a) - coord[0].Pos ) / div;
    }

    REAL ret = coord[0].Time + alpha*(coord[1].Time-coord[0].Time);

    tASSERT( good( ret ) );

    return ret;
}

REAL gNetPlayerWall::Pos(REAL a) const
{
    CHECKWALL;

    tASSERT( good( a ) );

    REAL ret = BegPos() + a * ( EndPos()  - BegPos() );

    tASSERT( good( ret ) );

    return ret;
}

REAL gNetPlayerWall::Alpha(REAL pos) const
{
    CHECKWALL;

    return ::GetAlpha(BegPos(), EndPos(), pos);
}

bool gNetPlayerWall::IsDangerousAnywhere( REAL time ) const
{
    CHECKWALL;

    if ( !cycle_ )
        return false;

    // is the player dead?
    if ( gCycle::WallsStayUpDelay() >= 0 )
    {
        if ( !cycle_->Alive() && time - cycle_->deathTime > .2f + gCycle::WallsStayUpDelay() )
            return false;
    }

    // is the wall behind the wall end?
    if ( gCycle::WallsLength() > 0 )
    {
        tASSERT( cycle_->MaxWallsLength() >= cycle_->ThisWallsLength() );
        REAL maxDist = cycle_->GetDistance() - cycle_->MaxWallsLength();
        if ( maxDist > EndPos()  && maxDist > BegPos() )
        {
            return false;
        }
    }

    return true;
}

bool gNetPlayerWall::IsDangerousApartFromHoles( REAL a, REAL time ) const
{
    CHECKWALL;

    // test for disappearing after death
    if ( gCycle::WallsStayUpDelay() >= 0.0f )
    {
        // walls disappeear after death
        if (!cycle_ || ( !cycle_->Alive() && cycle_->deathTime + gCycle::WallsStayUpDelay()+0.2f <= time ) )
            return false;
    }

    // the time from the last simulation to the time the query shall be made;
    // cycleDistance is valid at cycle_->lastTime, we need it at time.
    REAL dt = ( time - cycle_->lastTime );

    // the distance value at the spot we hit
    REAL wallDistance = Pos( a );

    // test for finite wall length
    if ( gCycle::WallsLength() > 0 )
    {
        // the distance the cycle traveled so far
        REAL cycleDistance = cycle_->GetDistance();

        // extrapolate it, taking rubber slowdown into account
        if ( cycle_->Alive() )
        {
            // cycle movement
            cycleDistance += cycle_->WallEndSpeed() * dt;
        }

        if ( wallDistance + cycle_->ThisWallsLength() < cycleDistance )
            return false;	// hit was after the wall length
    }

    // check whether it is an extrapolated bit
    {
        // the distance the cycle traveled so far
        REAL cycleDistance = cycle_->GetDistance();

        // extrapolate it if the test time lies in the cycle's future.
        if ( cycle_->Alive() && dt > 0 )
        {
            // cycle movement
            cycleDistance += cycle_->Speed() * cycle_->rubberSpeedFactor * dt;
        }

        // is the wall ahead of the cycle?
        if ( wallDistance > cycleDistance )
            return false;
    }

    return true;
}

bool gNetPlayerWall::IsDangerous( REAL a, REAL time ) const
{
    CHECKWALL;

    if ( !IsDangerousApartFromHoles( a, time ) )
    {
        return false;
    }

    const gPlayerWallCoord* coord = &coords_(IndexAlpha(a));
    return coord->IsDangerous;
}

// returns the guy who holed here
gExplosion * gNetPlayerWall::Holer( REAL a, REAL time ) const
{
    CHECKWALL;

    // it does not count as a hole if the wall has expired already
    // for other reasons
    if ( !IsDangerousApartFromHoles( a, time ) )
    {
        return NULL;
    }

    const gPlayerWallCoord* coord = &coords_(IndexAlpha(a));
    return coord->holer;
}

REAL gNetPlayerWall::EndPos() const
{
    CHECKWALL;

    return coords_(coords_.Len()-1).Pos;
}

REAL gNetPlayerWall::BegPos() const
{
    CHECKWALL;

    return coords_(0).Pos;
}

REAL gNetPlayerWall::EndTime() const
{
    CHECKWALL;

    return coords_(coords_.Len()-1).Time;
}

REAL gNetPlayerWall::BegTime() const
{
    CHECKWALL;

    return coords_(0).Time;
}

void gNetPlayerWall::BlowHole	( REAL beg, REAL end, gExplosion * holer )
{
    CHECKWALL;

#ifndef DEDICATED
    ClearDisplayList(60);
#endif

#ifdef DEBUG
    /*
    for ( int i = 0; i < coords_.Len(); ++i )
    {
        std::cout << "[" << coords_(i).IsDangerous << ',' << coords_(i).Pos << "]";
    }

    static int count=0;
    ++count;

    std::cout << " hole " << count << " : " << beg << ',' << end << '(' << BegPos() << ',' << EndPos() << ")\n";
    */
#endif

    // don't touch anything if the server concluded it is his business
    if ( sn_GetNetState() != nSERVER && sg_ServerSentHoles && !preliminary )
    {
        return;
    }

#ifdef DEBUG
    tASSERT (coords_.Len() < 1000 );
#endif

    // find the last index that will stay before the hole:
    int begind = IndexPos( beg );

    // skip ahead if the holing would create redunant non-dangerous blocks
    while ( begind >= 1 && !coords_[begind].IsDangerous )
    {
        beg = coords_[begind].Pos;
        begind--;
    }

    // find the last index in the hole:
    int endind = IndexPos( end );

    // skip ahead if the holing would create redunant non-dangerous blocks
    while ( endind < coords_.Len() - 2 && !coords_[endind].IsDangerous )
    {
        endind++;
        end = coords_[endind].Pos;
    }

    if ( beg < BegPos() )
    {
        begind = -1;

        beg = BegPos();
    }

    if ( end > EndPos() )
    {
        if ( bool(cycle_) && ( EndPos() < cycle_->GetDistance()-10 || this != cycle_->currentWall ) )
            endind = coords_.Len() - 1;

        end = EndPos();
    }

    // out of range
    if ( end < beg )
    {
        return;
    }

    if ( sn_GetNetState() != nCLIENT )
    {
        this->RequestSync();
    }

    // find the alpha at the hole begin and end:
    REAL begalph = Alpha( beg );
    REAL endalph = Alpha( end );

    // find the time at the hole begin and end:
    REAL begtime = Time( begalph );
    REAL endtime = Time( endalph );

    int insert = begind + 2 - endind;

#ifdef DEBUG
    tASSERT (insert < 40 );
#endif

    // remove positions inside the hole:
    if ( insert < 0 )
    {
        for ( int i = begind+1; i - insert < coords_.Len(); ++i )
            coords_(i) = coords_( i - insert );
        coords_.SetLen( coords_.Len() + insert );
    }

    // make room for the new points of the hole:
    else if ( insert > 0 )
    {
        coords_.SetLen( coords_.Len() + insert );

        for ( int i = coords_.Len() - 1; i >= begind + insert && i >= insert ; --i )
            coords_( i ) = coords_( i - insert );
    }

    // clamp times
    {
        if ( begind >= 0 )
        {
            REAL beforetime = coords_(begind).Time;
            if ( begtime < beforetime )
            {
                begtime = beforetime;
            }
        }

        if ( begind +3 < coords_.Len() )
        {
            REAL afttime = coords_(begind + 3).Time;
            if ( endtime > afttime )
            {
                endtime = afttime;
            }
        }
    }

    // enter the hole
    coords_(begind+1).IsDangerous = false;
    coords_(begind+1).Time        = begtime;
    coords_(begind+1).holer       = holer;
    coords_(begind+1).Pos         = beg;
    coords_(begind+2).Time        = endtime;
    coords_(begind+2).Pos         = end;

#ifdef DEBUG
    /*
    for ( int i = 0; i < coords_.Len(); ++i )
    {
        std::cout << "[" << coords_(i).IsDangerous << ',' << coords_(i).Pos << "]";
    }
    std::cout << "\n";
    */
#endif

    CHECKWALL;
}

static void login_callback(){
    sg_ServerSentHoles = false;
}

static nCallbackLoginLogout sg_LoginLogout(&login_callback);
