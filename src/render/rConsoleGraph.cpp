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

#include "config.h"

#ifndef DEDICATED

#include "rFont.h"
#include "rRender.h"
#include "tSysTime.h"
#include "rConsole.h"
#include "rSysdep.h"
#include "rScreen.h"
#include "rGL.h"
#include "tConfiguration.h"
#include "rDisplayList.h"

#include <algorithm>
#include <cmath>
#include <vector>

static tString sr_centerString;
static REAL center_r,center_g,center_b,center_fadetime;

static REAL Time;

static rDisplayListAlphaSensitive sr_consoleDisplayList;

// flag memorizing whether the console already has been rendered this frame
static bool sr_alreadyDisplayed = false;

// ---- selecting the console's text ----
// Where every character of the lines on screen was drawn, as the lines were
// last laid out (when the display list was filled: the same until it is
// filled again), and when the console was last on the screen.
static std::vector< rTextField::Placed > sr_consoleLayout;
static double sr_consoleShownWhen = -100;
struct rConsoleMark
{
    int line, index;
    bool operator < ( rConsoleMark const & other ) const
    {
        return line < other.line || ( line == other.line && index < other.index );
    }
};
static rConsoleMark sr_selectAnchor = { -1, -1 }, sr_selectEnd = { -1, -1 };
static bool sr_selecting = false;
static bool sr_selected = false;

// the layout counts while the console is on the screen
static bool sr_ConsoleLayoutLive()
{
    return !sr_consoleLayout.empty() && tSysTimeFloat() - sr_consoleShownWhen < .5;
}

// the mark (a place between characters) nearest x, y; strict: only on a line
static bool sr_ConsoleMarkAt( REAL x, REAL y, rConsoleMark & mark, bool strict )
{
    if ( !sr_ConsoleLayoutLive() )
        return false;
    // the row: the one y is on, or else (not strict) the nearest
    REAL rowTop = 0, bestDistance = 1E30f;
    bool found = false;
    for ( size_t i = 0; i < sr_consoleLayout.size(); ++i )
    {
        rTextField::Placed const & p = sr_consoleLayout[i];
        REAL const distance = y > p.top ? y - p.top : y < p.bottom ? p.bottom - y : 0;
        if ( distance < bestDistance )
        {
            bestDistance = distance;
            rowTop = p.top;
            found = true;
        }
    }
    if ( !found || ( strict && bestDistance > 0 ) )
        return false;
    // the place on it
    rTextField::Placed const * first = NULL, * last = NULL;
    for ( size_t i = 0; i < sr_consoleLayout.size(); ++i )
    {
        rTextField::Placed const & p = sr_consoleLayout[i];
        if ( std::fabs( p.top - rowTop ) > 1E-5f )
            continue;
        if ( !first || p.left < first->left )
            first = &p;
        if ( !last || p.right > last->right )
            last = &p;
        if ( x >= p.left && x < p.right )
        {
            mark.line = p.line;
            mark.index = x < ( p.left + p.right ) * .5f ? p.index : p.index + 1;
            return true;
        }
    }
    if ( !first )
        return false;
    if ( strict && ( x < first->left - .02f || x > last->right + .02f ) )
        return false;
    if ( x < first->left )
    {
        mark.line = first->line;
        mark.index = first->index;
    }
    else
    {
        mark.line = last->line;
        mark.index = last->index + 1;
    }
    return true;
}

bool sr_ConsoleSelectStart( REAL x, REAL y )
{
    rConsoleMark mark;
    if ( !sr_ConsoleMarkAt( x, y, mark, true ) )
        return false;
    sr_selectAnchor = sr_selectEnd = mark;
    sr_selecting = true;
    sr_selected = false;
    return true;
}

void sr_ConsoleSelectDrag( REAL x, REAL y )
{
    rConsoleMark mark;
    if ( sr_selecting && sr_ConsoleMarkAt( x, y, mark, false ) )
    {
        sr_selectEnd = mark;
        sr_selected = sr_selectAnchor < sr_selectEnd || sr_selectEnd < sr_selectAnchor;
    }
}

void sr_ConsoleSelectEnd()
{
    sr_selecting = false;
}

bool sr_ConsoleSelecting()
{
    return sr_selecting;
}

bool sr_ConsoleHasSelection()
{
    return sr_selected && sr_ConsoleLayoutLive();
}

bool sr_ConsoleOverText( REAL x, REAL y )
{
    rConsoleMark mark;
    return sr_ConsoleMarkAt( x, y, mark, true );
}

void sr_ConsoleSelectAll()
{
    if ( !sr_ConsoleLayoutLive() )
        return;
    rConsoleMark from = { 1 << 30, 0 }, to = { -1, 0 };
    for ( size_t i = 0; i < sr_consoleLayout.size(); ++i )
    {
        rTextField::Placed const & p = sr_consoleLayout[i];
        rConsoleMark const at = { p.line, p.index }, after = { p.line, p.index + 1 };
        if ( at < from )
            from = at;
        if ( to < after )
            to = after;
    }
    sr_selectAnchor = from;
    sr_selectEnd = to;
    sr_selected = from < to;
    sr_selecting = false;
}

void sr_ConsoleSelectClear()
{
    sr_selected = false;
    sr_selecting = false;
}

// the selection's ends, in order
static void sr_ConsoleSelection( rConsoleMark & from, rConsoleMark & to )
{
    from = sr_selectAnchor < sr_selectEnd ? sr_selectAnchor : sr_selectEnd;
    to = sr_selectAnchor < sr_selectEnd ? sr_selectEnd : sr_selectAnchor;
}

// draws the selection under the console's text, as text fields draw theirs
static void sr_ConsoleDrawSelection()
{
    if ( !sr_selected || sr_consoleLayout.empty() )
        return;
    rConsoleMark from, to;
    sr_ConsoleSelection( from, to );
    RenderEnd();
    glDisable( GL_TEXTURE_2D );
    glColor4f( .933f, 1.0f, .255f, .38f );     // the interface's accent, as a band
    BeginQuads();
    for ( size_t i = 0; i < sr_consoleLayout.size(); ++i )
    {
        rTextField::Placed const & p = sr_consoleLayout[i];
        rConsoleMark const at = { p.line, p.index };
        if ( at < from || !( at < to ) )
            continue;
        glVertex2f( p.left, p.bottom );
        glVertex2f( p.right, p.bottom );
        glVertex2f( p.right, p.top );
        glVertex2f( p.left, p.top );
    }
    RenderEnd();
}

static void sr_ConsolePerFrame(){
    if (sr_con.autoDisplayAtSwap)
    {
        sr_con.Render();
    }
    sr_alreadyDisplayed = false;
}

static rPerFrameTask console_pf(&sr_ConsolePerFrame);

void rConsole::DisplayAtNewline(){
    bool sw=autoDisplayAtSwap;
    autoDisplayAtSwap=true;
    if (sr_glOut){
        rSysDep::SwapGL();
        rSysDep::ClearGL();
    }
    autoDisplayAtSwap=sw;
}

REAL centerMessageY=0;

static tConfItem<REAL> cmlocy("CM_LOCY",centerMessageY);

static int sr_columns = 0;
static tConfItem<int> sr_columnsConf("CONSOLE_COLUMNS",sr_columns);

static int sr_indent = 3;
static tConfItem<int> sr_indentConf("CONSOLE_INDENT",sr_indent);

float sr_chatLayer = 0.5;
static tConfItem<float> sr_chatLayerConf("CHAT_LAYER",sr_chatLayer);

rConsolePlacement sr_consolePlacement = { false, false, -.95f, .99f, 1.9f, 0, 0 };

static bool sr_SamePlacement( rConsolePlacement const & a, rConsolePlacement const & b )
{
    return a.on == b.on && a.hidden == b.hidden && a.left == b.left && a.top == b.top &&
           a.width == b.width && a.cwidth == b.cwidth && a.cheight == b.cheight;
}

namespace
{
static tConfigMigration migrate([](tString const &savedInVersion){
    // default for sr_columns changed from 78 to 0 (fixed pixel size) on 0.2.9.1
    if(sr_columns == 78 && tConfigMigration::SavedBefore(savedInVersion, "0.2.9.1_alpha"))
    {
        sr_columns = 0;
    }
});
}

void rConsole::Render(){
    if( sr_alreadyDisplayed )
    {
        return;
    }

    sr_alreadyDisplayed = true;

    if (!sr_glOut)
        return;

    static REAL lastBottom = -1.0;

    sr_ResetRenderState(true);

    REAL W=sr_screenWidth;
    REAL H=sr_screenHeight;

    // previous logic
    //REAL MW=400;
    //REAL MH=(MW*3)/4;
    //if(W>MW)
    //    W=MW;
    //if(H>MH)
    //    H=MH;
    // rCWIDTH_CON=10/W;
    // rCHEIGHT_CON=18/H;

    auto columns = sr_columns;
    if(columns == 0 && (W < 1280 || H < 720))
        columns = 78; // the old default for small screens

    if(columns > 0)
    {
        // the text field has an openGL coordinate with of 1.9; cram the specified number
        // of columns in it
        rCWIDTH_CON=1.9/columns;

        // get corresponding character height
        rCHEIGHT_CON=rCWIDTH_CON*W*9/(5*H);
    }
    else
    {
        // show big font in its native pixel size
        //rCHEIGHT_CON=31*2.0/H;
        //nelg: with +ap's font, the narrower font was very noticeable. Tweaked below.
        rCHEIGHT_CON=31*1.75/H;
        rCWIDTH_CON=15*2.0/W;

        // but don't make it more than MAX_ROWS of text rows for the whole screen, more may be too small for hires small screens
        constexpr auto MAX_ROWS = 47;
        if(columns == 0 && rCHEIGHT_CON * MAX_ROWS < 2)
        {
            auto clamped_CHEIGHT = 2.0f/MAX_ROWS;
            rCWIDTH_CON *= clamped_CHEIGHT / rCHEIGHT_CON;
            rCHEIGHT_CON = clamped_CHEIGHT;
        }
    }

    if (sr_screen){
        Time=tSysTimeFloat();

        if (Time-center_fadetime<2){
            REAL alpha=center_fadetime-Time+1;
            if (alpha>1) alpha=1;
            if (alpha<0) alpha=0;
            rTextField::SetDefaultColor(tColor(center_r,center_g,center_b));
            rTextField::SetBlendColor(tColor(1,1,1,alpha));

            REAL space = 1.6;
            REAL needed = rCWIDTH_CON * 4 * tColoredString::RemoveColorsLoose(sr_centerString).Len();
            REAL fak = 1;
            if (needed > space)
                fak = space/needed;

            DisplayText(0,centerMessageY,rCWIDTH_CON*4*fak,rCHEIGHT_CON*4*fak,sr_centerString);
            RenderEnd();
            rTextField::SetDefaultColor(tColor(1,1,1));
            sr_ResetRenderState(true);
        }

        if (sr_textOut || rForceTextCallback::ForceText()){
            if (lastCustomTimeout<Time-5 &&
                    lastTimeout+timeout<Time && currentTop<currentIn){
                currentTop++;
                lastTimeout=Time;
            }

            // (RCL) the HUD's chat block: the lines where it is, as large as
            // it is, with no band behind them
            rConsolePlacement const place = sr_consolePlacement;
            bool const placed = place.on && place.cwidth > 0 && place.cheight > 0;
            if ( placed && place.hidden )
            {
                rTextField::SetDefaultColor( tColor(1,1,1) );
                return;
            }

            rTextField out(rTextField::Pixelize(placed ? place.left : -.95f,W),rTextField::Pixelize(placed ? place.top : .99f,H),
                           placed ? place.cwidth : rCWIDTH_CON,placed ? place.cheight : rCHEIGHT_CON);//,&rFont::s_defaultFontSmall);
            out.SetWidth(static_cast<int>((placed ? place.width : 1.9f)/out.GetCWidth()));

            static int lastTop = currentTop;
            static int lastIn  = currentIn;
            REAL predictBottom = lastBottom - ( lastTop - currentTop + currentIn - lastIn ) * out.GetCHeight();

            // the list holds the text in the colours it was first drawn in,
            // where it was first drawn
            static bool lastInk = sr_cleanInk;
            static rConsolePlacement lastPlace = place;
            if ( lastTop != currentTop || lastIn != currentIn || lastInk != sr_cleanInk || !sr_SamePlacement( lastPlace, place ) )
            {
                lastTop = currentTop;
                lastIn  = currentIn;
                lastInk = sr_cleanInk;
                lastPlace = place;
                sr_consoleDisplayList.Clear();
            }

            rTextField::SetDefaultColor( tColor(1,1,1) );
            sr_consoleShownWhen = Time;

            if ( sr_consoleDisplayList.Call() )
            {
                sr_ConsoleDrawSelection();
                return;
            }
            sr_consoleLayout.clear();
            {
            rDisplayListFiller filler( sr_consoleDisplayList );

            out.SetIndent(sr_indent);

            // ink on the clean arena's pale sky needs no plate behind it
            if( !placed && sr_alphaBlend && sr_chatLayer > 0 && !sr_cleanInk && predictBottom < out.GetTop() )
            {
                RenderEnd();
                glColor4f(0, 0, 0, sr_chatLayer);
                glRectf(-1,predictBottom-.4*out.GetCHeight(),1,1);
            }

            bool const softWas = rTextField::GetSoftShadow();
            rTextField::SetSoftShadow( placed );
            int i;
            for (i=currentTop;i<=currentIn && i<=currentTop+MaxHeight();i++)
                if (lines[i].Len()>1){
                    rTextField::SetDefaultColor( tColor(1,1,1) );
                    rTextField::Capture( &sr_consoleLayout, i );
                    out << lines[i];
                    out.ResetColor();
                    rTextField::Capture( NULL, -1 );
                }
            if (i<currentIn){
                // rTextField::SetDefaultColor( tColor(1,.8,.5) );
                out << tColoredString::ColorString( 1,.8,.5) << "       v   v   v   v   v   v   v   v   v\n";
            }
            rTextField::SetSoftShadow( softWas );


            int over=out.Lines()-Height();
            if (over>0 && (rSmallConsoleCallback::SmallColsole() || lastCustomTimeout<tSysTimeFloat()-15)){
                lastTimeout=Time;
                currentTop+=(over+1)/2;
            }

            // check for mispredictions of console height
            lastBottom = out.GetBottom();
            if( fabs(predictBottom - lastBottom) > .0001 )
            {
                sr_consoleDisplayList.Clear();
            }
            }
            sr_ConsoleDrawSelection();

        }

        rTextField::SetDefaultColor( tColor(1,1,1) );
    }
}


tString sr_ConsoleSelectedText()
{
    tString text;
    if ( !sr_ConsoleHasSelection() )
        return text;
    rConsoleMark from, to;
    sr_ConsoleSelection( from, to );
    for ( int line = from.line; line <= to.line; ++line )
    {
        tString const whole = sr_con.Line( line );
        int const end = whole.Len() - 1;
        int const a = line == from.line ? std::max( 0, std::min( end, from.index ) ) : 0;
        int const b = line == to.line ? std::max( a, std::min( end, to.index ) ) : end;
        tString piece = tColoredString::RemoveColors( whole.SubStr( a, b - a ) );
        // the console's own line ends are kept once
        while ( piece.Len() > 1 && ( piece[ piece.Len() - 2 ] == '\n' || piece[ piece.Len() - 2 ] == '\r' ) )
            piece = piece.SubStr( 0, piece.Len() - 2 );
        if ( line > from.line )
            text << "\n";
        text << piece;
    }
    return text;
}

int sr_centerMessageCount = 0;

tString const & sr_CenterMessageText()
{
    return sr_centerString;
}

void CenterDisplay(const tString &s,REAL timeout,REAL r,REAL g,REAL b){
    rCenterDisplayCallback::CenterDisplay();

    ++sr_centerMessageCount;
    sr_centerString=s;
    center_fadetime=timeout+tSysTimeFloat();
    center_r=r;
    center_g=g;
    center_b=b;
}

void rConsole::DoCenterDisplay(const tString &s,REAL timeout,REAL r,REAL g,REAL b){
    rCenterDisplayCallback::CenterDisplay();

    ++sr_centerMessageCount;
    sr_centerString=s;
    center_fadetime=timeout+tSysTimeFloat();
    center_r=r;
    center_g=g;
    center_b=b;
}

bool rConsole::CenterDisplayActive()
{
    return tSysTimeFloat() - center_fadetime < 1.5;
}


// passes ladderlog output to external scripts (do nothing here)
void sr_InputForScripts( char const * input )
{}

#else
#include "rConsoleCout.cpp"
#endif
