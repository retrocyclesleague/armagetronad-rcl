/*

*************************************************************************

ArmageTron -- Just another Tron Lightcycle Game in 3D.
Copyright (C) 2000  Manuel Moos (manuel@moosnet.de)
Copyright (C) 2004  Armagetron Advanced Team (http://sourceforge.net/projects/armagetronad/)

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

#ifndef ArmageTron_MENU_H
#define ArmageTron_MENU_H

#include "rFont.h"
#include "tList.h"
#include "tString.h"
#include "tCallback.h"
#include "tLocale.h"
#include "uRclTheme.h"

#include "rSDL.h"
#ifndef DEDICATED
#include <SDL_events.h>
#endif

#include <deque>
#include <functional>
#include <vector>

#include "defs.h"

class uMenuItem;
#ifndef DEDICATED
class uMenuMouseGuard;
#endif

enum uMenuStyle
{
    uMenuStyle_Classic = 0,
    uMenuStyle_RclPanel,    //!< a titled page of rows
    uMenuStyle_RclFull,     //!< a table across the window
    uMenuStyle_RclPrompt,   //!< one input row along the bottom
    uMenuStyle_RclHome,     //!< the main menu, with its rail
    uMenuStyle_RclHero,     //!< the main menu: the scene across the window, the menu places its own rows
    uMenuStyle_RclOverlay   //!< a page that draws itself over the game, which is held back behind it (/kb)
};

class uMenu{
    friend class uMenuItem;
#ifndef DEDICATED
    friend class uMenuMouseGuard;
#endif

protected:
    tList<uMenuItem>      items;
    static FUNCPTR       idle;

    REAL menuTop;
    REAL menuBot;
    REAL yOffset;

    bool                 exitFlag;

    REAL                 spaceBelow;
    REAL                 center;

    uMenuStyle           style_;
    int                  selected;
    int                  openOn_;           //!< row to open on at the next Enter(), -1 for the top one
    uMenuItem *          autoExit_;         //!< the row the menu made for itself to leave by, if it did
    int                  hiddenRow_;        //!< index of that row while it is not shown, else -1
    tString              footnote_;         //!< quiet status text at the foot of the menu
    tString              keyHint_;          //!< the keys a table or page names at its foot, if not the usual ones

    virtual REAL YPos(int num);             //!< where a row lies; a menu with rows of its own sizes says so here
#ifndef DEDICATED
    virtual REAL ItemDrawY(int itemIndex);
    virtual REAL ItemRowHalf(int itemIndex);
    //! whether the pointer's x is over the row: rows that share a height stand side by side
    virtual bool ItemContainsX(int itemIndex, REAL mouseX){ (void)itemIndex; (void)mouseX; return true; }
    int ItemAt(REAL mouseX, REAL mouseY);
    void ApplyTheme();                      //!< gives the theme this menu's layout and takes the list's place from it
    void Back();                            //!< what Escape does
    void ActivateSelected();
    void EnterMenuMouseMode();
    void LeaveMenuMouseMode();
    //! the console's text under the menu, selected with the mouse; true if the event was that
    bool ConsoleSelectionEvent( SDL_Event const & event );

    int                  savedCursorState_;
    int                  savedMouseGrab_;
    bool                 menuMouseMode_;
    REAL                 styleEnterTime_;
    int                  mouseSelection_;   //!< row last selected by the mouse, -1 if the keyboard moved it since
    int                  dragItem_;         //!< slider row the mouse is dragging, -1 if none
#endif
public:
    static bool          wrap;

    // different quick exit types
    enum QuickExit
    {
        QuickExit_Off  = 0, // no quick exit, keep going
        QuickExit_Game = 1, // quit to game selection menu
        QuickExit_Total = 2 // quit the program
    };

    static QuickExit     quickexit;
    static bool          exitToMain;

    tOutput              title;

    FUNCPTR IdleFunc(){return idle;}
    static void SetIdle(FUNCPTR idle_func) {idle=idle_func;}

    // poll input, return true if ESC was pressed
    static bool IdleInput( bool processInput );

    void SetCenter(REAL c) {center=c;}
    void SetTop(REAL t) {menuTop=t;}
    void SetBot(REAL b) {menuBot=b;spaceBelow=1+menuBot;}
    REAL GetTop() const {return menuTop;}
    REAL GetBot() const {return menuBot;}
    void SetSelected(int s) {selected = s;}
    //! A menu makes itself a "back" row. In the RCL panels that row is not
    //! shown while the menu has any other row: Escape and the right mouse
    //! button leave a menu, and a list of things to do is shorter without a
    //! way out among them. A menu with nothing else in it keeps the row.
    bool HidesRow(uMenuItem const * item) const {return hiddenRow_ >= 0 && item == autoExit_;}
    //! a menu opens on its top row; this has the next Enter() open on another
    void OpenOn(int s) {openOn_ = s;}
    void SetStyle(uMenuStyle style) {style_ = style;}
    void SetFootnote(tString const & footnote) {footnote_ = footnote;}
    void SetKeyHint(tString const & hint) {keyHint_ = hint;}
    uMenuStyle GetStyle() const {return style_;}
    bool RclStyle() const {return style_ != uMenuStyle_Classic;}
    int  NumItems()         {return items.Len();}
    uMenuItem* Item(int i)  { return items[i]; }
    void AddItem(uMenuItem* item);
    void RemoveItem(uMenuItem* item);

#ifdef SLOPPYLOCALE
    uMenu(const char *t,bool exit_item=true);
#endif
    uMenu(const tOutput &t,bool exit_item=true);
    virtual ~uMenu();

    //! enters the menu; calls idle_func before rendering every frame
    inline void Enter(){OnEnter();}

    void ReverseItems();

    // paints a nice background
    static void GenericBackground(REAL top=1.0);

    // marks the menu for exit
    inline void Exit(){OnExit();}

    void RequestSpaceBelow(REAL x){
        if (spaceBelow<x)
            spaceBelow=x;
    }

    // print a big message and a small interpretation
    static bool Message(const tOutput& message, const tOutput& interpretation, REAL timeout = -1);

    //! draws one frame of a notice while the caller waits on something and polls input; false if the user pressed ESC
    static bool Busy(const tOutput& message, const tOutput& interpretation);

    //! returns whether there is currently an active menu
    static bool MenuActive();

    //! what a menu can be heard doing
    enum Sound
    {
        Sound_Move,     //!< the selection went to another row
        Sound_Activate, //!< a row was entered
        Sound_Back,     //!< the menu was left
        Sound_Adjust    //!< a row's value was stepped
    };
    typedef void SoundFunc( Sound sound );

    //! Sets what plays those. The menus know nothing of audio themselves.
    static void SetSoundFunc( SoundFunc * func );
    //! plays one, for a menu that moves its own selection
    static void MenuSound( Sound sound );
protected:
    //! handles a key press
    virtual void HandleEvent( SDL_Event event );

    //! draws what a menu shows besides its rows, after the theme's chrome
    virtual void RenderExtras( REAL alpha ){ (void)alpha; }

    //! enters the menu; calls idle_func before rendering every frame
    virtual void OnEnter();

    //! marks the menu for exit
    virtual void OnExit();

    int GetNextSelectable(int start);
    int GetPrevSelectable(int start);

    //! Works out whether the menu's own way out is shown this frame (see
    //! HidesRow) and puts the selection on a row that is there.
    void UpdateRows();
    int TopRow() const;      //!< the uppermost row that is shown
    int BottomRow() const;   //!< the lowest row that is shown


    //! called every frame before the menu is rendered
    virtual void OnRender();
};


// *****************************************************

class uMenuItem{
    friend class uMenu;

    int idnum;
    bool primary_;
    uMenuItem():idnum(-1),primary_(false),menu(0){}
protected:
    uMenu  *menu;
    tOutput helpText;

    void DisplayText(REAL x,REAL y,const char *text,bool selected,
                     REAL alpha=1,int center=0,int cursor=0,int cursorPos=0, rTextField::ColorMode colorMode = rTextField::COLOR_USE );
    void DisplayTextSpecial(REAL x,REAL y,const char *text,bool selected,
                            REAL alpha=1,int center=0);
public:
    uMenuItem(uMenu *M,const tOutput &help)
            :idnum(-1),primary_(false),menu(M),helpText(help){
        menu->items.Add(this,idnum);
    }

#ifdef SLOPPYLOCALE
    uMenuItem(uMenu *M,const char *help)
            :idnum(-1),primary_(false),menu(M),helpText(help){
        menu->items.Add(this,idnum);
    }
#endif

    virtual ~uMenuItem()
    {
        if (menu && idnum >= 0)
            menu->items.Remove(this,idnum);
    }

    //! called when the menu item is selected, the incoming parameter says
    //! whether help should be displayed, the function returns true if
    //! the menu code itself should handle the display or whether the menu item
    //! does that.
    virtual bool DisplayHelp( bool display, REAL y, REAL alpha ){return display;}

    virtual tString Help(){return tString(helpText);}
    virtual tString GetLabel(){return tString();}
    // displays the menuitem at position x,y. set selected to true
    // if the item is currently under the cursor
    virtual void Render(REAL ,REAL ,REAL =1,bool =0){}

    virtual void RenderBackground(){
        menu->GenericBackground();
    }

    // Optional presentation drawn after the shared menu shell. Preview-style
    // items use this for viewport diagrams and colour swatches that would
    // otherwise be hidden underneath the RCL panel.
    virtual void RenderForeground(){}

    // if the user presses left/right on menuitem
    virtual void LeftRight(int ){} //lr=-1:left lr=+1: right
    virtual void LeftRightRelease(){}

    virtual void Enter(){} // if the user presses enter/space on menu

    virtual bool Event(SDL_Event &){return false;} // if the key c is
    // pressed,mouse moved ...
    // while menuitem is active; return value: key was used

    virtual REAL SpaceRight(){return 0;}

    int GetID(){return idnum;}

    virtual bool IsSelectable(){return true;};

    //! true for a row that draws its own surface; the menu then leaves the shared one out
    virtual bool OwnsRow(){return false;}

    //! The menu's primary action is its one filled accent row.
    void SetPrimary(bool primary){primary_ = primary;}
    bool IsPrimary() const {return primary_;}

    //! what the row shows next to its label: an uRclTheme::Control
    virtual int Control(){return uRclTheme::Control_None;}
    //! the state of a toggle
    virtual bool ControlOn(){return false;}
    //! where a slider stands, 0 to 1; negative if the row has no range to show
    virtual REAL ControlFraction(){return -1;}
    //! moves a slider there; false if the row has none
    virtual bool SetControlFraction(REAL){return false;}
    //! The mouse clicked the row at x. Returns false to have the row entered
    //! as the enter key would.
    virtual bool Click(REAL){return false;}
    //! The right mouse button was pressed on the row at x, y (field
    //! coordinates). Returns false to have it go back, as it does elsewhere.
    virtual bool RightClick(REAL, REAL){return false;}

protected:
    void SetColor( bool selected, REAL alpha );            //!< Sets the color of text output for this menuitem
};


// *****************************************************
// Menu Exit
// *****************************************************

class uMenuItemExit:public uMenuItem{
    tOutput t;

    static const tOutput& ExitText();
    static const tOutput& ExitHelp();

public:
    uMenuItemExit(uMenu *M,
                  const tOutput &text = ExitText(),
                  const tOutput &help = ExitHelp())
            :uMenuItem(M,help)
    ,t(text){}

    // displays the menuitem at position x,y. set selected to true
    // if the item is currently under the cursor
    virtual void Render(REAL x,REAL y,REAL alpha=1,bool selected=0){
        DisplayTextSpecial(x,y,tString(t),selected,alpha);
    }

    virtual void Enter(){menu->Exit();}
    virtual tString GetLabel(){return tString(t);}
    // if the user presses enter/space on menu

    virtual bool IsSelectable(){return !menu->HidesRow(this);}
};

// *****************************************************
// Selection
// *****************************************************

template<class T> class uSelectItem{
public:
    int idnum;

    tOutput description;
    tOutput helpText;
    T value;

    uSelectItem(const tOutput& desc,const tOutput& help,T val)
            :idnum(-1),description(desc),helpText(help),value(val){}
};

template<class T> class uMenuItemSelection:public uMenuItem{
protected:
    tList<uSelectItem<T> >	choices;
    tOutput               	title;
    int                   	select;
    T *                   	target;
public:
#ifdef SLOPPYLOCALE
    uMenuItemSelection(uMenu *m,
                       const char* tit,const char *help,
                       T &targ)
            :uMenuItem(m,help),title(tit),select(0),target(&targ){}
#endif

    uMenuItemSelection(uMenu *m,
                       const tOutput &tit,const tOutput &help,
                       T &targ)
            :uMenuItem(m,help),title(tit),select(0),target(&targ){}

    ~uMenuItemSelection(){
        Clear();
    }

    void Clear(){
        for(int i=choices.Len()-1;i>=0;i--){
            uSelectItem<T> *x=choices(i);
            choices.Remove(x,x->idnum);
            delete x;
        }
        select=0;
    }

    void NewChoice(uSelectItem<T> *c){
        choices.Add(c,c->idnum);
    }

    void NewChoice(const tOutput& desc,const tOutput& help,T val){
        uSelectItem<T> *x=new uSelectItem<T>(desc,help,val);
        NewChoice(x);
    }

    virtual void LeftRight(int lr){
        select+=lr;
        if(select>=choices.Len())
            select=choices.Len()-1;
        if(select<0)
            select=0;
        if (choices.Len())
            *target=choices(select)->value;
    }

    virtual void Render(REAL x,REAL y,REAL alpha=1,bool selected=0){
        // A value none of the choices stands for (set in a config file, or
        // imported) is left alone and named as what it is.
        bool known=false;
        for(int i=choices.Len()-1;i>=0;i--)
            if (choices(i)->value==*target){
                select=i;
                known=true;
            }

        DisplayText(REAL(x-.02),y,title,selected,alpha,1);
        if (choices.Len()>0)
        {
            if (known || !menu->RclStyle())
                DisplayText(REAL(x+.02),y,choices(select)->description,selected,alpha,-1);
            else
                DisplayText(REAL(x+.02),y,tOutput("$menuitem_custom"),selected,alpha,-1);
        }
    }

    virtual int Control(){return uRclTheme::Control_Selector;}

    // a click steps through the choices and starts over after the last one;
    // on the left arrow, it steps back
    virtual bool Click(REAL x){
        if (choices.Len()<=1)
            return true;
        REAL const arrow = uRclTheme::ValueX();
        if (x >= arrow - uRclTheme::W(8) && x < arrow + uRclTheme::W(20))
            LeftRight(-1);
        else if (select < choices.Len()-1)
            LeftRight(1);
        else
            for(int i=choices.Len()-1;i>0;i--)
                LeftRight(-1);
        return true;
    }

    virtual tString Help(){
        tString ret;
        ret << helpText;
        if (select >= 0 && select < choices.Len())
        {
            ret << "\n";
            ret << choices(select)->helpText;
        }
        return ret;
    }

    virtual tString GetLabel(){return tString(title);}

};

template<class T> class uSelectEntry{
public:
    uSelectEntry(uMenuItemSelection<T> &sel,
                 const char *desc,
                 const char *help,T val){
        sel.NewChoice(desc,help,val);
    }
};

// *****************************************
//               Toggle
// *****************************************

class uMenuItemToggle: public uMenuItemSelection<bool>{
    void NewChoice(uSelectItem<bool> *c);
    void NewChoice(const char *desc,bool val);
public:
#ifdef SLOPPYLOCALE
    uMenuItemToggle(uMenu *m,const char *tit,
                    const char *help,bool &targ);
#endif
    uMenuItemToggle(uMenu *m,const tOutput& title,
                    const tOutput& help,bool &targ);
    ~uMenuItemToggle();

    virtual void LeftRight(int);
    virtual void Enter();

    virtual int Control(){return uRclTheme::Control_Toggle;}
    virtual bool ControlOn(){return *target;}
    virtual bool Click(REAL){return false;}
};


// *****************************************
//               Integer Choose
// *****************************************

class uMenuItemInt:public uMenuItem{
protected:
    tOutput title;
    int &target;
    int Min,Max;
    int Step;
public:
    /*
      uMenuItemInt(uMenu *m,const char *tit,
      const char *help,int &targ,
      int mi,int ma,int step=1);
    */
    uMenuItemInt(uMenu *m,const tOutput &title,
                 const tOutput &help,int &targ,
                 int mi,int ma,int step=1);

    ~uMenuItemInt(){}

    virtual tString GetLabel(){return tString(title);}

    virtual void LeftRight(int);

    virtual int Control(){return uRclTheme::Control_Slider;}
    virtual REAL ControlFraction();
    virtual bool SetControlFraction(REAL fraction);

    virtual void Render(REAL x,REAL y,REAL alpha=1,bool selected=0);
};

// *****************************************
//               Float Choose
// *****************************************

class uMenuItemReal:public uMenuItem{
protected:
    tOutput title;
    REAL &target;
    REAL Min,Max;
    REAL Step;
public:
    /*
      uMenuItemInt(uMenu *m,const char *tit,
      const char *help,int &targ,
      int mi,int ma,int step=1);
    */
    uMenuItemReal(uMenu *m,const tOutput &title,
                 const tOutput &help,REAL &targ,
                 REAL mi,REAL ma,REAL step=1);

    ~uMenuItemReal(){}

    virtual tString GetLabel(){return tString(title);}

    virtual void LeftRight(int);

    virtual int Control(){return uRclTheme::Control_Slider;}
    virtual REAL ControlFraction();
    virtual bool SetControlFraction(REAL fraction);

    virtual void Render(REAL x,REAL y,REAL alpha=1,bool selected=0);
};

// *****************************************************
//  String query
// *****************************************************


class uMenuItemString: public uMenuItem{
protected:
    tOutput  description;
    tString *content;
    int      cursorPos;
    int		maxLength_;

    // color mode used for rendering
    rTextField::ColorMode colorMode_;

    // A selection: from selectAnchor_ to the cursor, either way round;
    // -1 for none. The mouse drags one out, double-clicks a word; Shift with
    // the keys that move the cursor makes one too.
    int      selectAnchor_;
    bool     dragging_;                 //!< the left button holds a selection being dragged out
    double   lastClick_;                //!< when the left button last went down on the text
    int      lastClickAt_;              //!< and where
    uRclTheme::EditedField field_;      //!< where the text was drawn last, for the mouse

    bool HasSelection() const;
    void Selection( int & from, int & to ) const;   //!< from <= to
    void DeleteSelection();
    tString Selected() const;
    void Insert( tString const & text );            //!< over the selection, at the cursor
    void SelectAll();
    void Copy();
    void Cut();
    void Paste();
    bool OverField( REAL x, REAL y ) const;         //!< field coordinates
    int IndexAt( REAL x ) const;
    bool MouseEvent( SDL_Event &e );
    void OpenContextMenu( REAL x, REAL y );
public:
    uMenuItemString(uMenu *M,const tOutput& desc,
                    const tOutput& help,tString &c, int maxLength = 1024 );
    virtual ~uMenuItemString(){}

    virtual tString GetLabel(){return tString(description);}

    virtual void Render(REAL x,REAL y,REAL alpha=1,bool selected=0);

    virtual bool Event(SDL_Event &e);

    //! whether what is typed may be copied out (a password's may not)
    virtual bool Copyable() const { return true; }

    virtual bool Click(REAL x);
    virtual bool RightClick(REAL x, REAL y);

    virtual int Control(){return uRclTheme::Control_Text;}

    uMenu *MyMenu(){return menu;}

    void SetColorMode( rTextField::ColorMode colorMode )
    {
        colorMode_ = colorMode;
    }

    rTextField::ColorMode GetColorMode() const
    {
        return colorMode_;
    }
};

// A few things to do, at the pointer: what a right click on text offers
// (cut, copy, paste, select all). The menu it was opened from draws it over
// itself and hands it every event while it is open; a choice, Escape or a
// click elsewhere closes it. Entries that do not apply are shown greyed.
class uContextMenu
{
public:
    struct Entry
    {
        tString label;
        bool enabled;
        std::function< void() > action;
    };
    //! opens it with its top left at x, y (field coordinates), kept on the screen
    static void Open( REAL x, REAL y, std::vector< Entry > const & entries );
    static bool IsOpen();
    static void Close();
    static void HandleEvent( SDL_Event const & event );
    static void Render();
};

//  does not cound for the existance of color codes within string
class uMenuItemColorLine: public uMenuItemString
{
    public:
        uMenuItemColorLine(uMenu *M, tString &c, int maxLength = 1024 ):
                        uMenuItemString(M,"$player_name_text","$player_name_help",c, maxLength) {}
        virtual ~uMenuItemColorLine(){}
};

class uMenuItemStringWithHistory : protected uMenuItemString {
protected:
    std::deque<tString> &m_History;
    unsigned int m_HistoryPos;
    unsigned int m_HistoryLimit;
public:
    uMenuItemStringWithHistory(uMenu *M,const tOutput& desc, const tOutput& help,tString &c, int maxLength, std::deque<tString> &history, int limit );

    ~uMenuItemStringWithHistory();

    virtual void RenderBackground(){
        menu->GenericBackground(menu->GetTop());
    }

    virtual bool Event(SDL_Event &e);
};


// *****************************************************
//  Submenu
// *****************************************************


class uMenuItemSubmenu: public uMenuItem{
    uMenu *submenu;
public:
    uMenuItemSubmenu(uMenu *M,uMenu *s,
                     const tOutput& help);
    virtual ~uMenuItemSubmenu(){}

    virtual tString GetLabel(){return tString(submenu->title);}

    virtual void Render(REAL x,REAL y,REAL alpha=1,bool selected=0);

    virtual void Enter();
};


// *****************************************************
//  generic action
// *****************************************************

class uMenuItemAction: public uMenuItem{
public:
    uMenuItemAction(uMenu *M,const tOutput& name,
                    const tOutput& help );

    virtual ~uMenuItemAction(){}

    virtual tString GetLabel(){return tString(name_);}

    virtual void Render(REAL x,REAL y,REAL alpha=1,bool selected=0);

    virtual void Enter() = 0;
protected:
    tOutput  name_;
};

// *****************************************************
//  Execute function
// *****************************************************


class uMenuItemFunction: public uMenuItemAction{
    FUNCPTR  func;
public:
    uMenuItemFunction(uMenu *M,const tOutput& name,
                      const tOutput& help,FUNCPTR f);

    virtual ~uMenuItemFunction(){}

    virtual void Enter();
};


class uMenuItemFunctionInt: public uMenuItemAction{
    INTFUNCPTR  func;
    int         arg;
public:
    uMenuItemFunctionInt(uMenu *M,const tOutput& name,
                         const tOutput& help,INTFUNCPTR f,int arg);

    virtual ~uMenuItemFunctionInt(){}

    virtual void Enter();
};

// *****************************************************
//  File Selection (added by k)
// *****************************************************

class uMenuItemFileSelection: public uMenuItemSelection<tString>
{
    void NewChoice( uSelectItem<bool> * );
    void NewChoice( char *, bool );
protected:
    tString dir_;
    tString fileSpec_;
    int     getFilesFlag_;
    bool    formatName_;
    tString defaultFileName_;
    tString defaultFilePath_;
public:
    uMenuItemFileSelection( uMenu *m, char *tit, const char *help, tString& targ,
                            const char *dir, const char *fileSpec, int getFilesFlag = 0, bool formatName = true )
            :uMenuItemSelection<tString>( m, tit, help, targ )
    {
        SetParams( dir, fileSpec, getFilesFlag, formatName, "", "" );
        Reload();
    }

    uMenuItemFileSelection( uMenu *m, char *tit, const char *help, tString& targ,
                            const char *dir, const char *fileSpec,
                            const char *defaultFileName, const char *defaultFilePath,
                            int getFilesFlag = 0, bool formatName = true )
            :uMenuItemSelection<tString>( m, tit, help, targ )
    {
        SetParams( dir, fileSpec, getFilesFlag, formatName, defaultFileName, defaultFilePath );
        Reload();
    }

    virtual ~uMenuItemFileSelection() {}

    void SetDir( const char *dir ) { dir_ = dir; }
    void SetFileSpec( const char *fileSpec ) { fileSpec_ = fileSpec; }
    void SetFormatName( bool formatName ) { formatName_ = formatName; }
    void SetGetFilesFlag( int getFilesFlag ) { getFilesFlag_ = getFilesFlag; }
    void SetDefaultFileName( const char *defaultFileName ) { defaultFileName_ = defaultFileName; }
    void SetDefaultFilePath( const char *defaultFilePath ) { defaultFilePath_ = defaultFilePath; }

    void SetParams( const char *dir, const char *fileSpec, int getFilesFlag,
                    bool formatName, const char *defaultFileName, const char *defaultFilePath )
    {
        SetDir( dir );
        SetFileSpec( fileSpec );
        SetGetFilesFlag( getFilesFlag );
        SetFormatName( formatName );
        SetDefaultFileName( defaultFileName );
        SetDefaultFilePath( defaultFilePath );
    }

    void Reload();

    void LoadDirectory( const char *dir, const char *fileSpec, bool formatName = true );

    void AddFile( const char *fileName, const char *filePath, bool formatName = true );
};

// *****************************************************
// Menu Enter/Leave-Callback
// *****************************************************

class uCallbackMenuEnter: public tCallback{
public:
    uCallbackMenuEnter(VOIDFUNC *f);
    static void MenuEnter();
};

class uCallbackMenuLeave: public tCallback{
public:
    uCallbackMenuLeave(VOIDFUNC *f);
    static void MenuLeave();
};

class uCallbackMenuBackground: public tCallback{
public:
    uCallbackMenuBackground(VOIDFUNC *f);
    static void MenuBackground();
};


inline void uMenu::AddItem(uMenuItem* item)     { items.Add(item, item->idnum); }
inline void uMenu::RemoveItem(uMenuItem* item)  { items.Remove(item, item->idnum); }

#endif
