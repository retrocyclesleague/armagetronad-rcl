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

#ifndef ArmageTron_CONSOLE_H
#define ArmageTron_CONSOLE_H

#include "defs.h"
#include "tString.h"
#include "tConsole.h"
#include "tCallback.h"


extern REAL rCWIDTH_CON;
extern REAL rCHEIGHT_CON;

extern float sr_chatLayer;

#ifndef DEDICATED
//! How many centre messages have been shown so far, and the text of the
//! latest: lets the game give a new one a sound.
extern int sr_centerMessageCount;
tString const & sr_CenterMessageText();

//! (RCL) Where the RCL HUD's chat block puts the console's lines
//! (gRclHud::PlaceConsole sets it every frame): their top left corner and
//! width in field coordinates and the cell size of their text. Placed lines
//! have no dark band behind them but a soft shadow under them; hidden leaves
//! them out (the centre message stays). Not on: the console as it always was.
struct rConsolePlacement
{
    bool on, hidden;
    REAL left, top, width, cwidth, cheight;
};
extern rConsolePlacement sr_consolePlacement;
#endif

class rConsole:public tConsole{
    tArray<tString> lines;

    int currentTop; // the line currently at top of the screen
    int currentIn;  // the line currently written into

    double lastTimeout; // the time the last message dissapeared
    double lastCustomTimeout; // the time the last custom key was pressed

    // the following Variables are only of interest in non-fullscreen mode:
    int height; // the maximum height of the console in lines
    REAL timeout;  // the time until one message dissapears

    static int MaxHeight(); // max height

    void DisplayAtNewline();
public:
    bool fullscreen; // should the con be displayed fullscreen or
    // be limited to the upper edge of the screen?

    bool autoDisplayAtSwap; // do we need to call GL_Display manually?
    bool autoDisplayAtNewline;

    rConsole();

    int Height();
    REAL Timeout();

    void SetHeight(int h,bool stop_scroll=true);
    void SetTimeout(REAL to);

    void Render();

    //  rConsole & operator<<(const tString &s);
    virtual tConsole & DoPrint( const tString& s );

    //! scrolls up or down
    void Scroll(int dir);

    //! moves to the end, showing the last lines
    void End(int last);

    //! a line as it was written, colour codes and all; empty past the ends
    tString Line( int i ) { return i >= 0 && i < lines.Len() ? lines( i ) : tString(); }

    virtual void DoCenterDisplay(const tString &s,REAL timeout=2,REAL r=1,REAL g=1,REAL b=1);

    virtual tString ColorString(REAL r, REAL g, REAL b) const;

    //! returns whether a center display is currently in progress
    static bool CenterDisplayActive();
};


extern rConsole sr_con; // where all the output is directed to

// The console's text, selected with the mouse over the lines it shows (field
// coordinates): a press starts a selection on a character, a drag extends
// it, across lines; it is drawn under the text and copied without colour
// codes, a line end between lines. The menus pass the mouse on (uMenu), so
// it is only ever there when the pointer is free.
bool sr_ConsoleSelectStart( REAL x, REAL y );   //!< false where there is no text
void sr_ConsoleSelectDrag( REAL x, REAL y );
void sr_ConsoleSelectEnd();
bool sr_ConsoleSelecting();                     //!< a drag is going on
bool sr_ConsoleHasSelection();
bool sr_ConsoleOverText( REAL x, REAL y );      //!< over a line of the console's text
void sr_ConsoleSelectAll();                     //!< every line shown
void sr_ConsoleSelectClear();
tString sr_ConsoleSelectedText();               //!< colour codes out, a line end between lines

#ifdef DEDICATED
void sr_Read_stdin();
#endif

// passes ladderlog output to external scripts
void sr_InputForScripts( char const * input );

class rForceTextCallback:public tCallbackOr{
public:
    rForceTextCallback(BOOLRETFUNC *f);
    static bool ForceText();
};

class rSmallConsoleCallback:public tCallbackOr{
public:
    rSmallConsoleCallback(BOOLRETFUNC *f);
    static bool SmallColsole();
};

class rCenterDisplayCallback:public tCallback{
public:
    rCenterDisplayCallback(VOIDFUNC *f);
    static void CenterDisplay();
};

// if one of those callbacks returns true, auto display at newline is disabled.
class rNoAutoDisplayAtNewlineCallback:public tCallbackOr{
public:
    rNoAutoDisplayAtNewlineCallback(BOOLRETFUNC *f);
    static bool NoAutoDisplayAtNewline();
};

#endif
