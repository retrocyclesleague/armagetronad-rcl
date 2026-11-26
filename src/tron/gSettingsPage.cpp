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

#include "gMenus.h"

// DEDICATED comes from config.h
#include "defs.h"

#ifdef DEDICATED

void sg_RclSettings(){}
void sg_RclSettingsAdvanced( uMenu * ){}

#else

#include "rSDL.h"

#include "eCamera.h"
#include "eFloor.h"
#include "ePlayer.h"
#include "eSound.h"
#include "gCamera.h"
#include "gCameraPreview.h"
#include "gColourStudio.h"
#include "gCycle.h"
#include "gHud.h"
#include "gWall.h"
#include "nNetwork.h"
#include "nRclva.h"
#include "rGL.h"
#include "rGPUTimer.h"
#include "rPost.h"
#include "rRender.h"
#include "rScreen.h"
#include "tConfiguration.h"
#include "tSysTime.h"
#include "uInput.h"
#include "uMenu.h"
#include "uRclTheme.h"
#include "uLineEdit.h"
#include "uClipboard.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

// Settings as one page of tabs. Jamie: "id love better settings still. to
// easily go between player settings and camera settings and visual and
// audio. then have more visual options to enable/disable the rounded corners
// and have more choices between quality/performance"; on the first mock:
// "too much subtext and explanation stuff that means the UI UX isnt
// intuitive enough". So there is none: the tabs carry [ and ] keycaps,
// choices are chips, choices that are shapes are drawn as shapes, rows that
// cannot apply are greyed, and the preview beside the visual tab shows what
// the selected row changes. The mock: rcl-cfg/client-ui/settings-mock.png.
//
// Every value is a setting saved in user.cfg as before; the page only gives
// them a place. Tabs: player, controls, camera, visual, audio, account,
// advanced; [ and ] go between them (or a click), Escape leaves; each tab
// keeps the row it was on.

static uMenu * sg_settingsAdvanced = 0;
static int sg_settingsTab = 3;      // the tab the page opens on: the last one shown, the visual one at first

void sg_RclSettingsAdvanced( uMenu * advanced )
{
    sg_settingsAdvanced = advanced;
}

namespace
{
using namespace uRclTheme;

uRclTheme::Color const sg_setCanvas  = { 20 / 255.f, 21 / 255.f, 22 / 255.f };
uRclTheme::Color const sg_setChip    = { 46 / 255.f, 48 / 255.f, 50 / 255.f };
uRclTheme::Color const sg_setChipHot = { 60 / 255.f, 62 / 255.f, 65 / 255.f };
uRclTheme::Color const sg_setRow     = { 36 / 255.f, 37 / 255.f, 39 / 255.f };
uRclTheme::Color const sg_setQuiet   = { 122 / 255.f, 124 / 255.f, 126 / 255.f };
uRclTheme::Color const sg_setRule    = { 44 / 255.f, 45 / 255.f, 47 / 255.f };
uRclTheme::Color const sg_setPanel   = { 30 / 255.f, 31 / 255.f, 33 / 255.f };

// ---- settings by name: the page reads and sets them as the console would ----

tConfItemBase * Setting( char const * name )
{
    tConfItemBase::tConfItemMap const & map = tConfItemBase::GetConfItemMap();
    tConfItemBase::tConfItemMap::const_iterator found = map.find( tString( name ) );
    return found == map.end() ? 0 : found->second;
}

double Number( char const * name )
{
    tConfItemBase * item = Setting( name );
    if ( !item )
        return 0;
    tString value;
    item->FetchVal( value );
    return atof( value );
}

void SetNumber( char const * name, double value )
{
    tConfItemBase * item = Setting( name );
    if ( !item )
        return;
    std::ostringstream text;
    text << value << "\n";
    std::istringstream in( text.str() );
    bool const print = tConfItemBase::printChange;
    tConfItemBase::printChange = false;
    item->ReadVal( in );
    tConfItemBase::printChange = print;
}

// ---- the page's rows ----

enum Tab { Tab_Player, Tab_Controls, Tab_Camera, Tab_Visual, Tab_Audio, Tab_Account, Tab_Advanced, Tab_Count };
char const * const sg_tabName[ Tab_Count ] = { "player", "controls", "camera", "visual", "audio", "account", "advanced" };

enum Kind { Kind_Section, Kind_Chips, Kind_Step, Kind_Text, Kind_Action, Kind_Presets, Kind_Slider };

// what the preview shows while the row is selected
enum Show { Show_Scene, Show_Bike, Show_Detail, Show_Corner, Show_WallStart, Show_Glow, Show_Shadow, Show_Floor, Show_Arena,
            // the camera tab's: what the game's camera is filmed doing
            Show_CamChase, Show_CamTurn, Show_CamGlance, Show_CamGlanceTurn };

// the shapes some choices are drawn with
enum Icon { Icon_None, Icon_Sharp, Icon_Subtle, Icon_Round };

struct Choice
{
    std::string label;
    int icon;
    Choice( std::string const & l, int i = Icon_None ): label( l ), icon( i ){}
};

struct Row
{
    Kind kind;
    std::string key;                    // presets name rows by it
    std::string label;
    int column;
    std::vector< Choice > choices;
    std::function< int() > get;         // chips: the choice that holds, -1 none
    std::function< void( int ) > set;   // chips: take that choice
    std::function< bool() > enabled;    // greyed when false
    std::function< bool( int ) > choiceEnabled;     // chips: one choice greyed when false
    std::function< std::string() > value;   // step and action rows: what shows on the right
    std::function< void( int ) > step;  // step rows: one down or up
    std::function< void() > action;     // action rows: what Enter does
    tString * text;                     // text rows
    int textMax;
    Show show;
    // sliders: the value and what sets it, its range, a step and a fine step
    // (Shift), and how it reads
    std::function< double() > number;
    std::function< void( double ) > setNumber;
    double low, high, by, fine;
    std::function< std::string( double ) > format;

    Row(): kind( Kind_Section ), column( 0 ), text( 0 ), textMax( 16 ), show( Show_Scene ), low( 0 ), high( 1 ), by( .1 ), fine( .01 ){}

    bool Selectable() const { return kind != Kind_Section; }
    bool Enabled() const { return !enabled || enabled(); }
    bool CanChoose( int i ) const { return !choiceEnabled || choiceEnabled( i ); }
};

// a row of chips over one setting: one value a choice; the choice that holds
// is the one whose value the setting has (none, if it has another)
Row Chips( char const * key, char const * label, char const * setting, std::vector< Choice > const & choices,
           std::vector< double > const & values, Show show = Show_Scene )
{
    Row row;
    row.kind = Kind_Chips;
    row.key = key;
    row.label = label;
    row.choices = choices;
    row.show = show;
    std::string const name( setting );
    row.get = [name, values]() -> int
    {
        double const now = Number( name.c_str() );
        for ( size_t i = 0; i < values.size(); ++i )
            if ( std::fabs( now - values[i] ) < 1E-3 )
                return int( i );
        return -1;
    };
    row.set = [name, values]( int i )
    {
        if ( i >= 0 && i < int( values.size() ) )
            SetNumber( name.c_str(), values[i] );
    };
    return row;
}

Row Section( char const * label, int column = 0 )
{
    Row row;
    row.kind = Kind_Section;
    row.label = label;
    row.column = column;
    return row;
}

Row Action( char const * label, std::function< void() > const & action, std::function< std::string() > const & value = std::function< std::string() >() )
{
    Row row;
    row.kind = Kind_Action;
    row.label = label;
    row.action = action;
    row.value = value;
    return row;
}

Row Step( char const * label, std::function< std::string() > const & value, std::function< void( int ) > const & step )
{
    Row row;
    row.kind = Kind_Step;
    row.label = label;
    row.value = value;
    row.step = step;
    return row;
}

std::string Fixed( double value, int decimals )
{
    char text[32];
    snprintf( text, sizeof( text ), "%.*f", decimals, value );
    return text;
}

// a slider over a value: from low to high, by a step, or a fine one with Shift
Row SliderRow( char const * key, char const * label, double low, double high, double by, double fine,
            std::function< double() > const & number, std::function< void( double ) > const & setNumber,
            std::function< std::string( double ) > const & format, Show show )
{
    Row row;
    row.kind = Kind_Slider;
    row.key = key;
    row.label = label;
    row.low = low;
    row.high = high;
    row.by = by;
    row.fine = fine;
    row.number = number;
    row.setNumber = setNumber;
    row.format = format;
    row.show = show;
    return row;
}

// a whole number, or with a tenth where it has one
std::string Distance( double v )
{
    return std::fabs( v - std::floor( v + .5 ) ) < .05 ? Fixed( v, 0 ) : Fixed( v, 1 );
}

// A distance setting (the camera's back and rise), as it is
Row DistanceSlider( char const * key, char const * label, char const * setting, double low, double high, Show show )
{
    std::string const name( setting );
    return SliderRow( key, label, low, high, 1, .1,
                   [name]() { return Number( name.c_str() ); },
                   [name]( double v ) { SetNumber( name.c_str(), v ); },
                   Distance, show );
}

// A pitch setting: kept as the slope the camera looks along (-.75 is down
// at 37 degrees), set and read in degrees down from level
Row PitchSlider( char const * key, char const * label, char const * setting, Show show )
{
    std::string const name( setting );
    static const double toDegrees = 57.29577951308232;
    return SliderRow( key, label, 5, 70, 1, .2,
                   [name]() { return std::atan( -Number( name.c_str() ) ) * toDegrees; },
                   [name]( double degrees ) { SetNumber( name.c_str(), -std::tan( degrees / toDegrees ) ); },
                   []( double degrees ) { return Distance( degrees ) + "\xb0"; }, show );
}

// ---- presets: the rows they set (the look choices are never theirs) ----

struct Preset
{
    char const * name;
    int renderer, aa, bloom, shadows, floor, detail, reflections;
};
Preset const sg_presets[] =
{
    //               renderer aa bloom shadows floor detail reflections
    { "performance", 1,       0, 0,    1,      0,    1,     0 },
    { "balanced",    0,       1, 1,    1,      0,    1,     1 },
    { "quality",     0,       2, 1,    2,      0,    0,     1 },
    { "max",         0,       3, 2,    2,      2,    0,     1 },
};
int const sg_presetCount = int( sizeof( sg_presets ) / sizeof( sg_presets[0] ) );
char const * const sg_presetKeys[7] = { "renderer", "aa", "bloom", "shadows", "floor", "detail", "reflections" };

int PresetChoice( Preset const & p, int k )
{
    int const all[7] = { p.renderer, p.aa, p.bloom, p.shadows, p.floor, p.detail, p.reflections };
    return all[k];
}

// the strong bloom: brighter and wider than "on", still letting the trail's colour through
REAL const sg_bloomStrong = 1.8f;

// ---- the page ----

class gSettingsRow: public uMenuItem
{
public:
    gSettingsRow( uMenu * menu ): uMenuItem( menu, tOutput() ){}
    virtual bool OwnsRow(){ return true; }
    virtual tString Help(){ return tString(); }
};

struct Hit
{
    REAL left, top, right, bottom;
    int what, row, choice;
};
enum { Hit_Tab, Hit_Chip, Hit_Row, Hit_Step, Hit_Slider };

class gSettingsPage: public uMenu
{
public:
    gSettingsPage();
    ~gSettingsPage();

protected:
    virtual void RenderExtras( REAL alpha );
    virtual void HandleEvent( SDL_Event event );

private:
    void Build();
    void Move( int by );
    void Choose( int row, int choice );
    void Adjust( int row, int by );
    void Activate( int row );
    void SetTab( int tab );
    void Settle();      // what has to be done once a change is made: display, sound
    void StopTyping( bool keep );

    void Measure();
    REAL PX( REAL px ) const { return X( px ); }
    REAL PY( REAL px ) const { return Y( px ); }
    void DrawTabs( REAL alpha );
    void DrawRows( REAL alpha );
    REAL DrawChips( Row const & row, int index, REAL x, REAL y, REAL alpha, bool enabled );
    void DrawIcon( int icon, REAL x, REAL y, uRclTheme::Color const & color, REAL alpha );
    void DrawPreview( REAL alpha );
    void DrawScene( Show show, REAL left, REAL top, REAL right, REAL bottom );
    int Preset() const;     // the preset the marked rows hold, -1 none
    int RowOf( char const * key ) const;

    std::vector< Row > rows_;
    int tab_;
    int at_[ Tab_Count ];   // the row each tab is on
    int typing_;            // the text row being typed into, -1 none
    uLineEdit edit_;        // what it holds while it is typed into
    REAL editLeft_, editTop_, editRight_, editBottom_;  // the field being typed into, and where its text starts
    REAL TypedWidth( std::string const & piece ) const;  //!< in the page's units, as the field draws it
    int TypedAt( REAL x ) const;                         //!< the position in the field nearest x
    bool OnTyped( REAL x, REAL y ) const;                //!< over the field being typed into
    bool displayChanged_, soundChanged_, nameChanged_;
    int soundQuality_, soundBuffer_;
    bool hudWas_;
    std::vector< Hit > hits_;
    REAL mouseX_, mouseY_;
    int dragging_;          // the slider row the mouse drags, -1 none
    bool fine_;             // Shift held at the key that moves a slider
    void SlideTo( int row, REAL x );
    gSettingsRow row_;

    // where things are this frame (logical pixels)
    REAL width_, previewLeft_, previewTop_, previewRight_, previewBottom_, column2_;
    REAL first_;            // the first row's top
};

gSettingsPage::gSettingsPage()
    : uMenu( tOutput( "$system_settings_menu_text" ), false ), tab_( Tab_Visual ), typing_( -1 ),
      editLeft_( 0 ), editTop_( 0 ), editRight_( 0 ), editBottom_( 0 ),
      displayChanged_( false ), soundChanged_( false ), nameChanged_( false ), hudWas_( false ),
      soundQuality_( int( Number( "SOUND_QUALITY" ) ) ), soundBuffer_( int( Number( "SOUND_BUFFER_SHIFT" ) ) ),
      mouseX_( -1 ), mouseY_( -1 ), dragging_( -1 ), fine_( false ), row_( this ),
      width_( 1920 ), previewLeft_( 0 ), previewTop_( 0 ), previewRight_( 0 ), previewBottom_( 0 ), column2_( 640 ), first_( 300 )
{
    SetStyle( uMenuStyle_RclOverlay );
    SetKeyHint( tString( " " ) );
    for ( int i = 0; i < Tab_Count; ++i )
        at_[i] = -1;
    tab_ = std::max( 0, std::min( int( Tab_Count ) - 1, sg_settingsTab ) );
    Build();
    rGPUTimer::Want( true );
    // the page has the screen: the HUD waits
    hudWas_ = sg_hudHeld;
    sg_hudHeld = true;
}

gSettingsPage::~gSettingsPage()
{
    sg_CameraPreviewClose();
    rGPUTimer::Want( false );
    sg_hudHeld = hudWas_;
    sg_settingsTab = tab_;
}

int gSettingsPage::RowOf( char const * key ) const
{
    for ( size_t i = 0; i < rows_.size(); ++i )
        if ( rows_[i].key == key )
            return int( i );
    return -1;
}

void gSettingsPage::Build()
{
    rows_.clear();
    ePlayer * const p = ePlayer::PlayerConfig( 0 );
    std::function< bool() > const newRenderer = []() { return Number( "RCL_RENDER" ) > 0; };
    std::function< bool() > const meshBike = []() { return Number( "RCL_RENDER" ) > 0 && int( Number( "RCL_CYCLE_MODEL" ) ) == 2; };
    // the D2 bike is drawn by the new renderer only
    std::function< bool( int ) > const newRendererChoice = []( int i ) { return i != 0 || Number( "RCL_RENDER" ) > 0; };

    switch ( tab_ )
    {
    case Tab_Player:
    {
        if ( !p )
            break;
        Row name;
        name.kind = Kind_Text;
        name.label = "name";
        name.text = &p->name;
        name.textMax = 16;
        rows_.push_back( name );
        rows_.push_back( Action( "colours", []() { sg_ColourStudio(); } ) );
        Row camera = Chips( "camera", "camera", "", std::vector< Choice >{ Choice( "custom" ), Choice( "server" ), Choice( "smart" ),
                            Choice( "in" ), Choice( "follow" ), Choice( "free" ) }, std::vector< double >() );
        static eCamMode const modes[6] = { CAMERA_CUSTOM, CAMERA_SERVER_CUSTOM, CAMERA_SMART, CAMERA_IN, CAMERA_FOLLOW, CAMERA_FREE };
        camera.get = [p]() -> int { for ( int i = 0; i < 6; ++i ) if ( p->startCamera == modes[i] ) return i; return -1; };
        camera.set = [p]( int i ) { if ( i >= 0 && i < 6 ) p->startCamera = modes[i]; };
        rows_.push_back( camera );
        rows_.push_back( Step( "field of view", [p]() { return Fixed( p->startFOV, 0 ); },
                               [p]( int by ) { p->startFOV = std::max( 30, std::min( 160, p->startFOV + 5 * by ) ); } ) );
        break;
    }
    case Tab_Controls:
        rows_.push_back( Action( "keyboard", []() { sg_KeyboardPage(); } ) );
        rows_.push_back( Action( "cycle keys", []() { su_InputConfig( 0 ); } ) );
        rows_.push_back( Action( "spectator keys", []() { su_InputConfigSpectator(); } ) );
        rows_.push_back( Action( "camera keys", []() { su_InputConfigCamera( 0 ); } ) );
        rows_.push_back( Action( "general keys", []() { su_InputConfigGlobal(); } ) );
        rows_.push_back( Action( "instant chat", []() { sg_RclInstantChatPage(); } ) );
#ifdef WIN32
        // a turn taken when its key came in, or at the start of the frame (RCL_INPUT_STAMP)
        rows_.push_back( Chips( "turn timing", "turn timing", "RCL_INPUT_STAMP",
                                std::vector< Choice >{ Choice( "stamped" ), Choice( "frame" ) }, std::vector< double >{ 1, 0 } ) );
#endif
        break;
    case Tab_Camera:
    {
        // the camera behind the bike: how far back, how high, how far down
        // it looks, and how much further off it goes with speed (both
        // distances' share of the speed, scaled together: 100% is the
        // shipped .5 back and .4 up for every unit of speed)
        rows_.push_back( Section( "chase" ) );
        rows_.push_back( DistanceSlider( "back", "back", "CAMERA_CUSTOM_BACK", 2, 40, Show_CamChase ) );
        rows_.push_back( DistanceSlider( "rise", "rise", "CAMERA_CUSTOM_RISE", 1, 40, Show_CamChase ) );
        rows_.push_back( PitchSlider( "pitch", "pitch", "CAMERA_CUSTOM_PITCH", Show_CamChase ) );
        rows_.push_back( SliderRow( "speed pull", "speed pull", 0, 200, 10, 1,
                                 []() { return Number( "CAMERA_CUSTOM_BACK_FROMSPEED" ) / .5 * 100; },
                                 []( double percent )
        {
            SetNumber( "CAMERA_CUSTOM_BACK_FROMSPEED", .5 * percent / 100 );
            SetNumber( "CAMERA_CUSTOM_RISE_FROMSPEED", .4 * percent / 100 );
        }, []( double percent ) { return Fixed( percent, 0 ) + "%"; }, Show_CamChase ) );

        rows_.push_back( Section( "turns" ) );
        Row turn = Chips( "turn", "after a turn", "CAMERA_CUSTOM_TURN_SPEED",
                          std::vector< Choice >{ Choice( "slow" ), Choice( "smooth" ), Choice( "quick" ), Choice( "with the bike" ) },
                          std::vector< double >{ 4, 12, 40, 1000 } );
        turn.get = []() -> int { REAL const v = se_CameraTurnSpeed(); REAL const all[4] = { 4, 12, 40, 1000 };
                                 for ( int i = 0; i < 4; ++i ) if ( std::fabs( v - all[i] ) < 1E-3f ) return i; return -1; };
        turn.set = []( int i ) { REAL const all[4] = { 4, 12, 40, 1000 }; if ( i >= 0 && i < 4 ) se_CameraTurnSpeed() = all[i]; };
        turn.show = Show_CamTurn;
        rows_.push_back( turn );
        Row bike = Chips( "bike turn", "bike's turn", "", std::vector< Choice >{ Choice( "smooth" ), Choice( "instant" ) }, std::vector< double >() );
        bike.show = Show_CamTurn;
        bike.get = []() -> int { return sg_CycleTurnEase() > 0 ? 0 : 1; };
        bike.set = []( int i ) { sg_CycleTurnEase() = i == 0 ? .02f : 0; };
        rows_.push_back( bike );

        rows_.push_back( Section( "glance" ) );
        Row snap = Chips( "glance move", "glancing", "", std::vector< Choice >{ Choice( "swings" ), Choice( "snaps" ) }, std::vector< double >() );
        snap.show = Show_CamGlance;
        snap.get = []() -> int { return se_CameraGlanceSnap() ? 1 : 0; };
        snap.set = []( int i ) { se_CameraGlanceSnap() = i == 1; };
        rows_.push_back( snap );
        Row hold = Chips( "glance turns", "turning while glancing", "", std::vector< Choice >{ Choice( "follows" ), Choice( "keeps" ) }, std::vector< double >() );
        hold.show = Show_CamGlanceTurn;
        hold.get = []() -> int { return se_CameraGlanceHold() ? 1 : 0; };
        hold.set = []( int i ) { se_CameraGlanceHold() = i == 1; };
        rows_.push_back( hold );
        Row like = Chips( "glance view", "glance camera", "", std::vector< Choice >{ Choice( "own" ), Choice( "as playing" ) }, std::vector< double >() );
        like.get = []() -> int { return se_CameraGlanceLikePlay() ? 1 : 0; };
        like.set = []( int i ) { se_CameraGlanceLikePlay() = i == 1; };
        like.show = Show_CamGlance;
        rows_.push_back( like );
        // the glance camera's own place; "as playing" glances from the chase camera's
        std::function< bool() > const ownGlance = []() { return !se_CameraGlanceLikePlay(); };
        Row glanceBack = DistanceSlider( "glance back", "back", "CAMERA_GLANCE_BACK", 2, 40, Show_CamGlance );
        glanceBack.enabled = ownGlance;
        rows_.push_back( glanceBack );
        Row glanceRise = DistanceSlider( "glance rise", "rise", "CAMERA_GLANCE_RISE", 1, 40, Show_CamGlance );
        glanceRise.enabled = ownGlance;
        rows_.push_back( glanceRise );
        Row glancePitch = PitchSlider( "glance pitch", "pitch", "CAMERA_GLANCE_PITCH", Show_CamGlance );
        glancePitch.enabled = ownGlance;
        rows_.push_back( glancePitch );

        rows_.push_back( Section( "watching" ) );
        Row views = Chips( "views", "switching views", "", std::vector< Choice >{ Choice( "glide" ), Choice( "cut" ) }, std::vector< double >() );
        views.show = Show_CamChase;
        views.get = []() -> int { return sg_SpectatorViewGlide() ? 0 : 1; };
        views.set = []( int i ) { sg_SpectatorViewGlide() = i == 0; };
        rows_.push_back( views );
        break;
    }
    case Tab_Visual:
    {
        Row presets;
        presets.kind = Kind_Presets;
        presets.key = "presets";
        for ( int i = 0; i < sg_presetCount; ++i )
            presets.choices.push_back( Choice( sg_presets[i].name ) );
        rows_.push_back( presets );

        // the left column
        rows_.push_back( Section( "picture" ) );
        rows_.push_back( Chips( "renderer", "renderer", "RCL_RENDER", std::vector< Choice >{ Choice( "new" ), Choice( "classic" ) },
                                std::vector< double >{ 1, 0 } ) );
        rows_.push_back( Chips( "aa", "anti-aliasing", "RCL_ANTIALIAS", std::vector< Choice >{ Choice( "off" ), Choice( "2\xd7" ), Choice( "4\xd7" ), Choice( "8\xd7" ) },
                                std::vector< double >{ 0, 2, 4, 8 } ) );
        Row bloom = Chips( "bloom", "bloom", "RCL_BLOOM", std::vector< Choice >{ Choice( "off" ), Choice( "on" ), Choice( "strong" ) },
                           std::vector< double >() , Show_Glow );
        bloom.get = []() -> int
        {
            if ( Number( "RCL_BLOOM" ) <= 0 )
                return 0;
            return Number( "RCL_BLOOM_STRENGTH" ) > 1.25 ? 2 : 1;
        };
        bloom.set = []( int i )
        {
            SetNumber( "RCL_BLOOM", i > 0 ? 1 : 0 );
            if ( i > 0 )
                SetNumber( "RCL_BLOOM_STRENGTH", i == 2 ? sg_bloomStrong : 1 );
        };
        bloom.enabled = newRenderer;
        rows_.push_back( bloom );
        Row colours = Chips( "colours", "colours", "RCL_TONEMAP", std::vector< Choice >{ Choice( "game" ), Choice( "filmic" ) },
                             std::vector< double >{ 2, 1 } );
        colours.enabled = newRenderer;
        rows_.push_back( colours );

        rows_.push_back( Section( "bike" ) );
        Row model = Chips( "bike", "bike", "RCL_CYCLE_MODEL", std::vector< Choice >{ Choice( "D2" ), Choice( "light cycle" ), Choice( "classic" ) },
                           std::vector< double >{ 2, 1, 0 }, Show_Bike );
        model.choiceEnabled = newRendererChoice;
        rows_.push_back( model );
        Row detail = Chips( "detail", "detail", "RCL_CYCLE_DETAIL", std::vector< Choice >{ Choice( "full" ), Choice( "auto" ) },
                            std::vector< double >{ 0, 1 }, Show_Detail );
        detail.enabled = meshBike;
        rows_.push_back( detail );
        Row env = Chips( "reflections", "reflections", "RCL_CYCLE_ENV", std::vector< Choice >{ Choice( "off" ), Choice( "on" ) },
                         std::vector< double >{ 0, 1 }, Show_Bike );
        env.enabled = meshBike;
        rows_.push_back( env );

        rows_.push_back( Section( "walls" ) );
        rows_.push_back( Chips( "corners", "rounded corners", "RCL_TRAIL_ROUND",
                                std::vector< Choice >{ Choice( "off", Icon_Sharp ), Choice( "subtle", Icon_Subtle ), Choice( "round", Icon_Round ) },
                                std::vector< double >{ 0, .4, .8 }, Show_Corner ) );
        rows_.push_back( Chips( "wall start", "wall start", "RCL_TRAIL_FILL", std::vector< Choice >{ Choice( "fade in" ), Choice( "solid" ) },
                                std::vector< double >{ 1.6, 0 }, Show_WallStart ) );
        Row glow = Chips( "glow", "glow", "RCL_TRAIL_GLOW", std::vector< Choice >{ Choice( "off" ), Choice( "on" ) },
                          std::vector< double >{ 0, 1 }, Show_Glow );
        glow.enabled = newRenderer;
        rows_.push_back( glow );

        // the right column
        rows_.push_back( Section( "light", 1 ) );
        Row shadows = Chips( "shadows", "shadows", "", std::vector< Choice >{ Choice( "off" ), Choice( "hard" ), Choice( "soft" ) },
                             std::vector< double >(), Show_Shadow );
        shadows.get = []() -> int { return !sr_cleanShadows ? 0 : sr_cleanShadowSoft ? 2 : 1; };
        shadows.set = []( int i ) { sr_cleanShadows = i > 0; if ( i > 0 ) sr_cleanShadowSoft = i == 2; };
        shadows.column = 1;
        rows_.push_back( shadows );
        Row floor = Chips( "floor", "floor reflection", "FLOOR_MIRROR", std::vector< Choice >{ Choice( "off" ), Choice( "bikes" ), Choice( "bikes + walls" ) },
                           std::vector< double >{ rMIRROR_OFF, rMIRROR_OBJECTS, rMIRROR_WALLS }, Show_Floor );
        floor.column = 1;
        rows_.push_back( floor );
        Row arena = Chips( "arena", "arena", "", std::vector< Choice >{ Choice( "pale" ), Choice( "night" ) }, std::vector< double >(), Show_Arena );
        arena.get = []() -> int { return !sr_cleanArena ? -1 : sr_cleanDark ? 1 : 0; };
        arena.set = []( int i ) { sr_cleanArena = true; sr_cleanDark = i == 1; };
        arena.column = 1;
        rows_.push_back( arena );

        rows_.push_back( Section( "screen", 1 ) );
        Row window = Chips( "window", "window", "", std::vector< Choice >{ Choice( "fullscreen" ), Choice( "window" ) }, std::vector< double >() );
        window.get = []() -> int { return currentScreensetting.fullscreen ? 0 : 1; };
        window.set = [this]( int i ) { currentScreensetting.fullscreen = i == 0; displayChanged_ = true; };
        window.column = 1;
        rows_.push_back( window );
        Row size = Step( "resolution", []() -> std::string
        {
            rScreenSize const & s = currentScreensetting.fullscreen ? currentScreensetting.res : currentScreensetting.windowSize;
            if ( s.width <= 0 || s.height <= 0 )
                return "desktop";
            char text[32];
            snprintf( text, sizeof( text ), "%d \xd7 %d", s.width, s.height );
            return text;
        }, [this]( int by )
        {
            // the sizes the screen has, smallest first
            std::set< std::pair< int, int > > sizes;
            SDL_Rect ** modes = SDL_ListModes( NULL, SDL_FULLSCREEN | SDL_OPENGL );
            if ( modes && modes != ( SDL_Rect ** ) -1 )
                for ( int i = 0; modes[i]; ++i )
                    if ( modes[i]->w >= 800 && modes[i]->h >= 600 )
                        sizes.insert( std::make_pair( int( modes[i]->w ), int( modes[i]->h ) ) );
            if ( sizes.empty() )
                return;
            rScreenSize & s = currentScreensetting.fullscreen ? currentScreensetting.res : currentScreensetting.windowSize;
            std::pair< int, int > const now( s.width, s.height );
            std::set< std::pair< int, int > >::iterator at = sizes.lower_bound( now );
            if ( by > 0 )
            {
                if ( at != sizes.end() && *at == now )
                    ++at;
                if ( at == sizes.end() )
                    return;
            }
            else
            {
                if ( at == sizes.begin() )
                    return;
                --at;
            }
            s = rScreenSize( at->first, at->second );
            displayChanged_ = true;
        } );
        size.column = 1;
        rows_.push_back( size );
        Row vsync = Chips( "vsync", "vsync", "", std::vector< Choice >{ Choice( "off" ), Choice( "on" ), Choice( "driver" ) }, std::vector< double >() );
        vsync.get = []() -> int
        {
            switch ( currentScreensetting.vSync )
            {
            case ArmageTron_VSync_Off: return 0;
            case ArmageTron_VSync_On: return 1;
            case ArmageTron_VSync_Default: return 2;
            default: return -1;
            }
        };
        vsync.set = [this]( int i )
        {
            rVSync const all[3] = { ArmageTron_VSync_Off, ArmageTron_VSync_On, ArmageTron_VSync_Default };
            if ( i >= 0 && i < 3 )
            {
                currentScreensetting.vSync = all[i];
                displayChanged_ = true;
            }
        };
        vsync.column = 1;
        rows_.push_back( vsync );
        Row fps = Chips( "fps", "fps", "", std::vector< Choice >{ Choice( "off" ), Choice( "on" ) }, std::vector< double >() );
        fps.get = []() -> int { return sr_FPSOut ? 1 : 0; };
        fps.set = []( int i ) { sr_FPSOut = i == 1; };
        fps.column = 1;
        rows_.push_back( fps );
        // what the game asks of the machine (RCL_PRIORITY; gPriority.h)
        Row priority = Chips( "priority", "priority", "RCL_PRIORITY",
                              std::vector< Choice >{ Choice( "normal" ), Choice( "above normal" ), Choice( "high" ) }, std::vector< double >{ 0, 1, 2 } );
        priority.column = 1;
        rows_.push_back( priority );

        // The new renderer takes anti-aliasing as it goes (its scene picture is
        // made again); the classic one draws into the window, whose samples
        // are chosen when the display starts.
        int const aa = RowOf( "aa" );
        if ( aa >= 0 )
        {
            std::function< void( int ) > const plain = rows_[ aa ].set;
            rows_[ aa ].set = [this, plain]( int i )
            {
                plain( i );
                if ( Number( "RCL_RENDER" ) <= 0 )
                    displayChanged_ = true;
            };
        }
        break;
    }
    case Tab_Audio:
        rows_.push_back( Step( "volume", []() { return Fixed( Number( "SOUND_VOLUME" ) * 100, 0 ) + "%"; },
                               []( int by ) { SetNumber( "SOUND_VOLUME", std::max( 0.0, std::min( 1.5, Number( "SOUND_VOLUME" ) + .05 * by ) ) ); } ) );
        rows_.push_back( Step( "watching", []() { return Fixed( Number( "SOUND_VOLUME_WATCHING" ) * 100, 0 ) + "%"; },
                               []( int by ) { SetNumber( "SOUND_VOLUME_WATCHING", std::max( 0.0, std::min( 1.0, Number( "SOUND_VOLUME_WATCHING" ) + .05 * by ) ) ); } ) );
        rows_.push_back( Chips( "quality", "quality", "SOUND_QUALITY", std::vector< Choice >{ Choice( "off" ), Choice( "low" ), Choice( "medium" ), Choice( "high" ) },
                                std::vector< double >{ 0, 1, 2, 3 } ) );
        rows_.push_back( Step( "sources", []() { return Fixed( Number( "SOUND_SOURCES" ), 0 ); },
                               []( int by ) { SetNumber( "SOUND_SOURCES", std::max( 2.0, std::min( 20.0, Number( "SOUND_SOURCES" ) + 2 * by ) ) ); } ) );
        rows_.push_back( Chips( "buffer", "buffer", "SOUND_BUFFER_SHIFT", std::vector< Choice >{ Choice( "very small" ), Choice( "small" ), Choice( "medium" ),
                                Choice( "large" ), Choice( "very large" ) }, std::vector< double >{ -2, -1, 0, 1, 2 } ) );
        break;
    case Tab_Account:
        rows_.push_back( Action( "account", []() { ePlayer::RclLogin(); }, []() -> std::string
        {
            if ( ePlayer::RclAuthenticated() )
                return std::string( static_cast< char const * >( tColoredString::RemoveColors( ePlayer::RclIdentity() ) ) );
            return "sign in";
        } ) );

        // (RCLVA) this device as a verified client: its fingerprint, where it
        // stands, and the one thing to do about it. There only when trusted
        // authorities are set.
        {
            nRclva::DeviceInfo device;
            nRclva::GetDeviceInfo( device );
            if ( device.state != nRclva::Device_Off )
            {
                rows_.push_back( Section( "verified client" ) );
                // Enter puts the fingerprint on the clipboard, to send to whoever verifies
                rows_.push_back( Action( "device", []()
                {
                    nRclva::DeviceInfo now;
                    nRclva::GetDeviceInfo( now );
                    if ( now.fingerprint.Len() > 1 )
                        su_ClipboardSet( std::string( static_cast< char const * >( now.fingerprint ) ) );
                }, []() -> std::string
                {
                    nRclva::DeviceInfo now;
                    nRclva::GetDeviceInfo( now );
                    return now.fingerprint.Len() > 1 ? std::string( static_cast< char const * >( now.fingerprint ) ) : std::string( "..." );
                } ) );
                // Enter asks to be verified (or how a request stands), under the
                // name signed in with, else the player's
                rows_.push_back( Action( "verify", []()
                {
                    tString name;
                    if ( ePlayer::RclAuthenticated() )
                        name = tColoredString::RemoveColors( ePlayer::RclIdentity() );
                    else if ( ePlayer::PlayerConfig( 0 ) )
                        name = tColoredString::RemoveColors( ePlayer::PlayerConfig( 0 )->Name() );
                    int const at = name.StrPos( "@" );
                    if ( at > 0 )
                        name = name.SubStr( 0, at );
                    nRclva::RequestVerification( name );
                }, []() -> std::string
                {
                    nRclva::DeviceInfo now;
                    nRclva::GetDeviceInfo( now );
                    switch ( now.state )
                    {
                    case nRclva::Device_Verified:
                        return std::string( "verified " ) + static_cast< char const * >( now.identity ) + " until " +
                               static_cast< char const * >( now.until );
                    case nRclva::Device_Pending:
                        return std::string( "code " ) + static_cast< char const * >( now.code );
                    case nRclva::Device_Revoked:
                        return "withdrawn";
                    case nRclva::Device_Error:
                        return "no device key";
                    case nRclva::Device_Starting:
                        return "...";
                    default:
                        return now.asking ? "asking" : "not verified";
                    }
                } ) );
            }
        }
        break;
    case Tab_Advanced:
        if ( sg_settingsAdvanced )
        {
            // the old Advanced page's rows, top first, each opening what it opened
            uMenu * const advanced = sg_settingsAdvanced;
            for ( int i = advanced->NumItems() - 1; i >= 0; --i )
            {
                uMenuItem * const item = advanced->Item( i );
                // not the way back: Escape is that
                if ( !item || advanced->HidesRow( item ) || !item->IsSelectable() ||
                     dynamic_cast< uMenuItemExit * >( item ) )
                    continue;
                tString const label = tColoredString::RemoveColors( item->GetLabel() );
                if ( label.Len() <= 1 )
                    continue;
                std::string name( static_cast< char const * >( label ) );
                for ( size_t k = 0; k < name.size(); ++k )
                    name[k] = char( tolower( static_cast< unsigned char >( name[k] ) ) );
                rows_.push_back( Action( name.c_str(), [item]() { item->Enter(); } ) );
            }
        }
        break;
    default:
        break;
    }

    // the row the tab was on, or its first
    int & at = at_[ tab_ ];
    if ( at < 0 || at >= int( rows_.size() ) || !rows_[ at ].Selectable() )
    {
        at = -1;
        for ( size_t i = 0; i < rows_.size() && at < 0; ++i )
            if ( rows_[i].Selectable() )
                at = int( i );
    }
}

void gSettingsPage::SetTab( int tab )
{
    tab = ( tab + Tab_Count ) % Tab_Count;
    if ( tab == tab_ )
        return;
    StopTyping( true );
    Settle();
    tab_ = tab;
    Build();
    MenuSound( Sound_Move );
}

void gSettingsPage::Move( int by )
{
    int & at = at_[ tab_ ];
    // reading order: the left column, then the right
    std::vector< int > order;
    for ( int column = 0; column < 2; ++column )
        for ( size_t i = 0; i < rows_.size(); ++i )
            if ( rows_[i].column == column && rows_[i].Selectable() )
                order.push_back( int( i ) );
    if ( order.empty() )
        return;
    int place = 0;
    for ( size_t i = 0; i < order.size(); ++i )
        if ( order[i] == at )
            place = int( i );
    place = std::max( 0, std::min( int( order.size() ) - 1, place + by ) );
    if ( order[ place ] != at )
    {
        at = order[ place ];
        MenuSound( Sound_Move );
    }
}

int gSettingsPage::Preset() const
{
    for ( int p = 0; p < sg_presetCount; ++p )
    {
        bool all = true;
        for ( int k = 0; k < 7 && all; ++k )
        {
            int const row = RowOf( sg_presetKeys[k] );
            if ( row >= 0 && rows_[ row ].get && rows_[ row ].get() != PresetChoice( sg_presets[p], k ) )
                all = false;
        }
        if ( all )
            return p;
    }
    return -1;
}

void gSettingsPage::Choose( int row, int choice )
{
    if ( row < 0 || row >= int( rows_.size() ) )
        return;
    Row & r = rows_[ row ];
    if ( !r.Enabled() )
        return;
    if ( r.kind == Kind_Presets )
    {
        if ( choice < 0 || choice >= sg_presetCount )
            return;
        for ( int k = 0; k < 7; ++k )
        {
            int const target = RowOf( sg_presetKeys[k] );
            if ( target >= 0 && rows_[ target ].set )
                rows_[ target ].set( PresetChoice( sg_presets[ choice ], k ) );
        }
        MenuSound( Sound_Adjust );
        return;
    }
    if ( r.kind != Kind_Chips || choice < 0 || choice >= int( r.choices.size() ) || !r.set || !r.CanChoose( choice ) )
        return;
    if ( r.get && r.get() == choice )
        return;
    r.set( choice );
    if ( r.key == "quality" || r.key == "buffer" )
        soundChanged_ = true;
    MenuSound( Sound_Adjust );
}

void gSettingsPage::Adjust( int row, int by )
{
    if ( row < 0 || row >= int( rows_.size() ) )
        return;
    Row & r = rows_[ row ];
    if ( !r.Enabled() )
        return;
    if ( r.kind == Kind_Step && r.step )
    {
        r.step( by );
        MenuSound( Sound_Adjust );
        return;
    }
    if ( r.kind == Kind_Slider && r.number && r.setNumber )
    {
        // by whole steps from where it is, so a step there and back leaves
        // it as it was (the shipped pitch is not on the steps' grid)
        double const step = fine_ ? r.fine : r.by;
        double v = r.number() + by * step;
        v = std::max( r.low, std::min( r.high, v ) );
        r.setNumber( v );
        MenuSound( Sound_Adjust );
        return;
    }
    if ( r.kind == Kind_Presets )
    {
        int const now = Preset();
        int const next = now < 0 ? ( by > 0 ? 0 : sg_presetCount - 1 ) : std::max( 0, std::min( sg_presetCount - 1, now + by ) );
        Choose( row, next );
        return;
    }
    if ( r.kind == Kind_Chips && r.get )
    {
        int const now = r.get();
        int const count = int( r.choices.size() );
        int next = now < 0 ? ( by > 0 ? 0 : count - 1 ) : now + by;
        while ( next >= 0 && next < count && !r.CanChoose( next ) )
            next += by > 0 ? 1 : -1;
        if ( next >= 0 && next < count )
            Choose( row, next );
    }
}

void gSettingsPage::Activate( int row )
{
    if ( row < 0 || row >= int( rows_.size() ) )
        return;
    Row & r = rows_[ row ];
    if ( !r.Enabled() )
        return;
    switch ( r.kind )
    {
    case Kind_Action:
        if ( r.action )
        {
            MenuSound( Sound_Activate );
            Settle();
            r.action();
        }
        break;
    case Kind_Text:
        if ( r.text )
        {
            typing_ = row;
            edit_.Set( static_cast< char const * >( *r.text ) );
            edit_.most = r.textMax + 64;
            edit_.SelectAll();
            MenuSound( Sound_Activate );
        }
        break;
    case Kind_Chips:
    {
        // Enter goes round the choices
        int const now = r.get ? r.get() : -1;
        int const count = int( r.choices.size() );
        int next = ( now + 1 ) % count;
        for ( int k = 0; k < count && !r.CanChoose( next ); ++k )
            next = ( next + 1 ) % count;
        Choose( row, next );
        break;
    }
    case Kind_Presets:
    {
        int const now = Preset();
        Choose( row, ( now + 1 ) % sg_presetCount );
        break;
    }
    default:
        break;
    }
}

void gSettingsPage::StopTyping( bool keep )
{
    if ( typing_ >= 0 && typing_ < int( rows_.size() ) && keep && rows_[ typing_ ].text )
    {
        tString const now( edit_.text.c_str() );
        if ( now != *rows_[ typing_ ].text )
        {
            *rows_[ typing_ ].text = now;
            nameChanged_ = true;
        }
    }
    typing_ = -1;
    edit_.Set( "" );
}

REAL gSettingsPage::TypedWidth( std::string const & piece ) const
{
    return TextWidth( piece.c_str(), 16, 500 ) / W( 1 );
}

int gSettingsPage::TypedAt( REAL x ) const
{
    return edit_.IndexAt( x, editLeft_, [this]( std::string const & piece ) { return float( TypedWidth( piece ) ); } );
}

bool gSettingsPage::OnTyped( REAL x, REAL y ) const
{
    return typing_ >= 0 && x >= editLeft_ - 12 && x <= editRight_ && y >= editTop_ && y <= editBottom_;
}


// What a change asks of the rest of the game, done once it is made: the
// display started again for the window, its size, vsync and anti-aliasing;
// the sound for its quality and buffer; servers told of a new name.
void gSettingsPage::Settle()
{
    if ( displayChanged_ )
    {
        displayChanged_ = false;
        sr_ReinitDisplay();
    }
    if ( soundChanged_ )
    {
        soundChanged_ = false;
        int const quality = int( Number( "SOUND_QUALITY" ) ), buffer = int( Number( "SOUND_BUFFER_SHIFT" ) );
        if ( quality != soundQuality_ || buffer != soundBuffer_ )
        {
            soundQuality_ = quality;
            soundBuffer_ = buffer;
            se_SoundExit();
            se_SoundInit();
        }
    }
    if ( nameChanged_ )
    {
        nameChanged_ = false;
        static nVersionFeature inGameRenames( 5 );
        if ( inGameRenames.Supported() )
        {
            ePlayerNetID::Update();
            ePlayer::SendAuthNames();
        }
    }
    st_SaveConfig();
}

// ---- drawing ----

void gSettingsPage::Measure()
{
    width_ = LogicalWidth();
    previewRight_ = width_ - 80;
    previewLeft_ = std::max( width_ * .6f, previewRight_ - 660 );
    previewTop_ = 206;
    previewBottom_ = previewTop_ + std::min( REAL( 560 ), ( previewRight_ - previewLeft_ ) * .85f );
    column2_ = 80 + ( previewLeft_ - 40 - 80 ) * .5f + 20;
    first_ = tab_ == Tab_Visual ? 300 : 206;
    if ( tab_ == Tab_Camera )
    {
        // One column of rows; the camera's picture beside it as the screen
        // has it, the same shape, so what shows is what the game shows.
        previewLeft_ = 760;
        REAL const inner = previewRight_ - previewLeft_ - 24;
        REAL const shape = sr_renderWidth > 0 && sr_renderHeight > 0 ? REAL( sr_renderHeight ) / REAL( sr_renderWidth ) : 9 / 16.f;
        previewBottom_ = previewTop_ + inner * shape + 24;
        column2_ = previewLeft_;
        first_ = 224;
    }
}

void gSettingsPage::DrawTabs( REAL alpha )
{
    Text( X( 80 ), Y( 80 ), 40, 600, textPrimary, alpha, "settings" );

    // [ the tabs ]
    REAL const y = 137;
    REAL x = 80;
    FillRect( X( x ), Y( y - 15 ), X( x + 31 ), Y( y + 15 ), sg_setChip, alpha, 4 );
    Text( X( x + 15.5f ), Y( y ), 18, 500, textSecondary, alpha, "[", 0 );
    x += 31 + 20;
    for ( int t = 0; t < Tab_Count; ++t )
    {
        bool const on = t == tab_;
        REAL const w = TextWidth( sg_tabName[t], 22, 500 ) / W( 1 );
        bool const over = mouseX_ >= x - 10 && mouseX_ <= x + w + 10 && mouseY_ >= y - 22 && mouseY_ <= y + 22;
        Text( X( x ), Y( y ), 22, 500, on ? textPrimary : over ? textSecondary : sg_setQuiet, alpha, sg_tabName[t] );
        if ( on )
            FillRect( X( x ), Y( y + 24 ), X( x + w ), Y( y + 28 ), accent, alpha, 2 );
        Hit hit = { x - 10, y - 22, x + w + 10, y + 22, Hit_Tab, t, 0 };
        hits_.push_back( hit );
        x += w + 44;
    }
    x -= 24;
    FillRect( X( x ), Y( y - 15 ), X( x + 31 ), Y( y + 15 ), sg_setChip, alpha, 4 );
    Text( X( x + 15.5f ), Y( y ), 18, 500, textSecondary, alpha, "]", 0 );

    FillRect( X( 80 ), Y( 174 ), X( width_ - 80 ), Y( 175 ), sg_setRule, alpha );
}

// the shapes: a corner, sharp or round, as the walls are drawn
void gSettingsPage::DrawIcon( int icon, REAL x, REAL y, uRclTheme::Color const & c, REAL alpha )
{
    if ( icon == Icon_None )
        return;
    // an L from the bottom up and along to the right, 14 across, 2 thick
    REAL const size = 14, thick = 2;
    REAL const radius = icon == Icon_Sharp ? 0 : icon == Icon_Subtle ? 4 : 9;
    REAL const left = x, top = y - size * .5f, bottom = y + size * .5f, right = x + size;
    // the upright and the top, short of the arc
    FillRect( X( left ), Y( top + radius ), X( left + thick ), Y( bottom ), c, alpha );
    FillRect( X( left + radius ), Y( top ), X( right ), Y( top + thick ), c, alpha );
    if ( radius <= 0 )
    {
        FillRect( X( left ), Y( top ), X( left + thick ), Y( top + thick ), c, alpha );
        return;
    }
    // the arc, a quarter circle as small squares
    int const steps = int( radius * 3 );
    for ( int i = 0; i <= steps; ++i )
    {
        REAL const a = 1.5707963f * i / steps;
        REAL const cx = left + radius - ( radius - thick * .5f ) * cosf( a );
        REAL const cy = top + radius - ( radius - thick * .5f ) * sinf( a );
        FillRect( X( cx - thick * .5f ), Y( cy - thick * .5f ), X( cx + thick * .5f ), Y( cy + thick * .5f ), c, alpha );
    }
}

REAL gSettingsPage::DrawChips( Row const & row, int index, REAL x, REAL y, REAL alpha, bool enabled )
{
    int const now = row.kind == Kind_Presets ? Preset() : row.get ? row.get() : -1;
    bool const big = row.kind == Kind_Presets;
    REAL const size = big ? 18 : 14, half = big ? 22 : 16, pad = big ? 14 : 14;
    for ( size_t i = 0; i < row.choices.size(); ++i )
    {
        Choice const & choice = row.choices[i];
        REAL const icon = choice.icon != Icon_None ? 22 : 0;
        REAL const w = TextWidth( choice.label.c_str(), size, 600 ) / W( 1 ) + 2 * pad + icon;
        bool const on = int( i ) == now;
        bool const can = enabled && row.CanChoose( int( i ) );
        bool const over = can && mouseX_ >= x && mouseX_ <= x + w && mouseY_ >= y - half && mouseY_ <= y + half;
        REAL const a = can ? alpha : alpha * .35f;
        Pill( X( x ), Y( y - half ), X( x + w ), Y( y + half ), on ? accent : over ? sg_setChipHot : sg_setChip, a );
        uRclTheme::Color const & ink = on ? onAccent : textPrimary;
        if ( icon > 0 )
            DrawIcon( choice.icon, x + pad, y, ink, a );
        Text( X( x + pad + icon ), Y( y ), size, 600, ink, a, choice.label.c_str() );
        if ( can )
        {
            Hit hit = { x, y - half, x + w, y + half, Hit_Chip, index, int( i ) };
            hits_.push_back( hit );
        }
        x += w + ( big ? 8 : 5 );
    }
    return x;
}

void gSettingsPage::DrawRows( REAL alpha )
{
    bool const camera = tab_ == Tab_Camera;
    REAL const pitch = camera ? 43 : 46, sectionGap = camera ? 20 : 28, sectionHigh = camera ? 33 : 37;
    REAL y[2] = { first_, first_ };
    REAL const left[2] = { 80, column2_ };
    REAL const room[2] = { column2_ - 40 - 80, previewLeft_ - 40 - column2_ };
    int const at = at_[ tab_ ];
    bool const visual = tab_ == Tab_Visual;
    REAL const chipsAt = visual ? 165 : 260;

    for ( size_t i = 0; i < rows_.size(); ++i )
    {
        Row const & row = rows_[i];
        int const c = row.column;
        REAL const x = left[c];
        bool const enabled = row.Enabled();
        REAL const a = enabled ? alpha : alpha * .35f;

        if ( row.kind == Kind_Presets )
        {
            if ( int( i ) == at )
            {
                REAL const end = previewLeft_ - 40;
                FillRect( X( 66 ), Y( 228 - 31 ), X( end ), Y( 228 + 31 ), sg_setRow, alpha, 4 );
                FillRect( X( 66 ), Y( 228 - 31 ), X( 70 ), Y( 228 + 31 ), accent, alpha );
            }
            Hit hit = { 66, 228 - 31, previewLeft_ - 40, 228 + 31, Hit_Row, int( i ), 0 };
            hits_.push_back( hit );
            DrawChips( row, int( i ), 80, 228, alpha, true );
            continue;
        }
        if ( row.kind == Kind_Section )
        {
            if ( y[c] > first_ )
                y[c] += sectionGap - 6;
            Text( X( x ), Y( y[c] ), 15, 500, sg_setQuiet, alpha, row.label.c_str() );
            y[c] += sectionHigh;
            continue;
        }

        REAL const ry = y[c];
        bool const selected = int( i ) == at;
        if ( selected )
        {
            FillRect( X( x - 14 ), Y( ry - 23 ), X( x + room[c] ), Y( ry + 23 ), sg_setRow, alpha, 4 );
            FillRect( X( x - 14 ), Y( ry - 23 ), X( x - 10 ), Y( ry + 23 ), accent, alpha );
        }
        Hit hit = { x - 14, ry - 23, x + room[c], ry + 23, Hit_Row, int( i ), 0 };
        hits_.push_back( hit );
        Text( X( x ), Y( ry ), 17, 500, enabled ? textPrimary : sg_setQuiet, a, row.label.c_str(), -1, W( chipsAt - 14 ) );

        REAL const vx = x + chipsAt;
        switch ( row.kind )
        {
        case Kind_Chips:
            DrawChips( row, int( i ), vx, ry, alpha, enabled );
            break;
        case Kind_Step:
        {
            // < value >
            std::string const value = row.value ? row.value() : std::string();
            REAL const w = std::max( REAL( 90 ), TextWidth( value.c_str(), 15, 600 ) / W( 1 ) + 28 );
            Dot( X( vx + 15 ), Y( ry ), 32, sg_setChip, a );
            Text( X( vx + 15 ), Y( ry ), 16, 600, textPrimary, a, "\x8b", 0 );
            Text( X( vx + 30 + w * .5f ), Y( ry ), 15, 600, textPrimary, a, value.c_str(), 0 );
            Dot( X( vx + 45 + w ), Y( ry ), 32, sg_setChip, a );
            Text( X( vx + 45 + w ), Y( ry ), 16, 600, textPrimary, a, "\x9b", 0 );
            Hit down = { vx, ry - 16, vx + 30, ry + 16, Hit_Step, int( i ), -1 };
            Hit up = { vx + 30 + w, ry - 16, vx + 60 + w, ry + 16, Hit_Step, int( i ), 1 };
            hits_.push_back( down );
            hits_.push_back( up );
            break;
        }
        case Kind_Slider:
        {
            // the track, filled to the value, the knob; the value after it
            static const REAL length = 300;
            double const v = row.number ? row.number() : row.low;
            REAL const f = REAL( ( v - row.low ) / ( row.high - row.low ) );
            bool const hot = enabled && ( dragging_ == int( i ) || selected ||
                                          ( mouseX_ >= vx - 12 && mouseX_ <= vx + length + 12 && mouseY_ >= ry - 16 && mouseY_ <= ry + 16 ) );
            uRclTheme::Slider( X( vx + 9 ), X( vx + length - 9 ), Y( ry ), f, sg_setChip, accent, a, hot );
            std::string const shown = row.format ? row.format( v ) : Fixed( v, 1 );
            Text( X( vx + length + 22 ), Y( ry ), 16, 600, enabled ? textPrimary : sg_setQuiet, a, shown.c_str() );
            if ( enabled )
            {
                Hit hit = { vx - 4, ry - 16, vx + length + 4, ry + 16, Hit_Slider, int( i ), 0 };
                hits_.push_back( hit );
            }
            break;
        }
        case Kind_Text:
        {
            REAL const w = 320;
            FillRect( X( vx ), Y( ry - 17 ), X( vx + w ), Y( ry + 17 ), sg_setPanel, a, 6 );
            if ( typing_ == int( i ) )
            {
                FrameRect( X( vx ), Y( ry - 17 ), X( vx + w ), Y( ry + 17 ), 2, accent, a );
                // the selection under the text, the cursor where it is
                editLeft_ = vx + 12;
                editTop_ = ry - 17;
                editRight_ = vx + w;
                editBottom_ = ry + 17;
                std::string const & shown = edit_.text;
                int from, to;
                edit_.Selection( from, to );
                if ( from < to )
                    FillRect( X( editLeft_ + TypedWidth( shown.substr( 0, from ) ) ), Y( ry - 11 ),
                              X( editLeft_ + TypedWidth( shown.substr( 0, to ) ) ), Y( ry + 11 ), accent, .38f * a, 0 );
                if ( fmod( tSysTimeFloat(), 1.0 ) < .55 )
                {
                    REAL const at = editLeft_ + TypedWidth( shown.substr( 0, edit_.cursor ) );
                    FillRect( X( at ), Y( ry - 11 ), X( at + 2 ), Y( ry + 11 ), textPrimary, a, 0 );
                }
                if ( !shown.empty() )
                    Text( X( editLeft_ ), Y( ry ), 16, 500, textPrimary, a, shown.c_str(), -1, W( w - 24 ) );
            }
            else if ( row.text )
                Text( X( vx + 12 ), Y( ry ), 16, 500, textPrimary, a, ReadableOn( *row.text, sg_setPanel ), -1, W( w - 24 ) );
            break;
        }
        case Kind_Action:
        {
            std::string const value = row.value ? row.value() : std::string();
            if ( !value.empty() )
                Text( X( vx ), Y( ry ), 16, 500, textSecondary, a, value.c_str() );
            Text( X( x + room[c] - 12 ), Y( ry ), 16, 600, sg_setQuiet, a, ">", 1 );
            break;
        }
        default:
            break;
        }
        y[c] += pitch;
    }
}

// ---- the preview ----

// the camera, from the eye towards a target, the sky up
void LookAt( float ex, float ey, float ez, float tx, float ty, float tz )
{
    float fx = tx - ex, fy = ty - ey, fz = tz - ez;
    float const length = sqrtf( fx * fx + fy * fy + fz * fz );
    fx /= length;
    fy /= length;
    fz /= length;
    float sx = fy, sy = -fx;
    float const across = sqrtf( sx * sx + sy * sy );
    sx /= across;
    sy /= across;
    float const ux = sy * fz, uy = -sx * fz, uz = sx * fy - sy * fx;
    GLfloat const matrix[16] = { sx, ux, -fx, 0,
                                 sy, uy, -fy, 0,
                                 0,  uz, -fz, 0,
                                 0,  0,  0,   1 };
    ModelMatrix();
    IdentityMatrix();
    glMultMatrixf( matrix );
    glTranslatef( -ex, -ey, -ez );
}

// A trail laid along a path ending at the bike: from far behind, a corner,
// and on to where it leaves the bike; the corner drawn round as the game
// draws its corners (RCL_TRAIL_ROUND), and the wall out of the bike as the
// game draws it (sg_CleanWallCurve). In one of sg_CleanWallPiece's passes.
void DrawTrail( eCoord const & corner, eCoord const & in, eCoord const & out, REAL afterCorner,
                REAL const colour[3], int pass )
{
    // the path, oldest first: along `in` to the corner, round it, along `out`
    REAL const before = 26;
    REAL const radius = std::min( sg_CleanTrailRound(), afterCorner * .5f );
    std::vector< eCoord > path;
    path.push_back( corner - in * before );
    if ( radius > 1E-3f )
    {
        // a quarter circle (or the turn there is) from `radius` before the
        // corner to `radius` after it
        REAL const cross = in.x * out.y - in.y * out.x;
        REAL const turn = atan2f( std::fabs( cross ), in.x * out.x + in.y * out.y );
        REAL const cut = radius * tanf( turn * .5f );
        eCoord const start = corner - in * cut;
        REAL const sense = cross > 0 ? 1 : -1;
        eCoord const centre = start + eCoord( -in.y, in.x ) * ( sense * radius );
        eCoord const spoke = start - centre;
        int const pieces = 16;
        for ( int k = 0; k <= pieces; ++k )
        {
            REAL const a = sense * turn * k / pieces;
            REAL const cs = cosf( a ), sn = sinf( a );
            path.push_back( centre + eCoord( spoke.x * cs - spoke.y * sn, spoke.x * sn + spoke.y * cs ) );
        }
    }
    else
        path.push_back( corner );
    path.push_back( corner + out * afterCorner );

    // how far back along the trail each point is, from the head
    std::vector< REAL > along( path.size(), 0 );
    for ( size_t i = 1; i < path.size(); ++i )
        along[i] = along[ i - 1 ] + sqrtf( ( path[i] - path[ i - 1 ] ).NormSquared() );
    REAL const head = along.back();

    gCleanWallTip const tip = sg_CleanWallTip();
    REAL const full = sg_CleanWallHeight();
    REAL steps[ 32 ];
    int const count = sg_CleanWallTipBacks( tip, steps, 32 );

    // the points up to where the wall leaves the bike, and more over its newest stretch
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
            if ( where > along[i] && where < next )
            {
                REAL const f = ( where - along[i] ) / ( along[ i + 1 ] - along[i] );
                at.push_back( path[i] + ( path[ i + 1 ] - path[i] ) * f );
                back.push_back( head - where );
            }
        }
        if ( along[ i + 1 ] >= end )
        {
            REAL const f = ( end - along[i] ) / ( along[ i + 1 ] - along[i] );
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

// the bikes of the scene: where they are, and their trails
struct Bike
{
    eCoord pos, dir;        // the bike
    eCoord corner, in;      // the corner of its trail, the way it came into it
    REAL after;             // how far it has gone since the corner
};

void gSettingsPage::DrawScene( Show show, REAL left, REAL top, REAL right, REAL bottom )
{
    if ( !sr_glOut )
        return;

    GLint viewport[4];
    glGetIntegerv( GL_VIEWPORT, viewport );
    int const x0 = viewport[0] + static_cast< int >( ( X( left ) + 1 ) * .5f * viewport[2] + .5f );
    int const x1 = viewport[0] + static_cast< int >( ( X( right ) + 1 ) * .5f * viewport[2] + .5f );
    int const y0 = viewport[1] + static_cast< int >( ( Y( bottom ) + 1 ) * .5f * viewport[3] + .5f );
    int const y1 = viewport[1] + static_cast< int >( ( Y( top ) + 1 ) * .5f * viewport[3] + .5f );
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

    // the player's colours
    REAL bike[3] = { 1, 1, .4f }, trail[3] = { 1, 1, .53f };
    ePlayer * const p = ePlayer::PlayerConfig( 0 );
    if ( p )
        for ( int k = 0; k < 3; ++k )
            bike[k] = trail[k] = p->rgb[k] / 15.0f;

    // The scene: a bike that turned a little while ago, its trail coming
    // round the corner behind it; for detail, a second one far off.
    static const float pi = 3.14159265f;
    double const time = tSysTimeFloat();
    std::vector< Bike > bikes;
    Bike one;
    one.dir = eCoord( 1, 0 );
    one.after = 5;
    one.pos = eCoord( 0, 0 );
    one.corner = one.pos - one.dir * one.after;
    one.in = eCoord( 0, 1 );
    bikes.push_back( one );

    // The camera for what the row changes, each framed so the bike and what
    // the row is about stay whole in the panel at 16:9 and 16:10. It swings a
    // little about what it looks at; it holds still where sizes are judged.
    float ex = 0, ey = 0, ez = 0, tx = 0, ty = 0, tz = 0, fov = 38;
    float swing = static_cast< float >( sin( time * 2 * pi / 30 ) ) * .12f;
    switch ( show )
    {
    case Show_Corner:
        // the corner close up, from above the outside of the turn
        ex = -7.6f; ey = 2.6f; ez = 2.6f;
        tx = -5.0f; ty = -.5f; tz = .3f;
        fov = 40;
        break;
    case Show_Bike:
        ex = 2.2f; ey = -3.6f; ez = 1.2f;
        tx = -.4f; ty = 0; tz = .45f;
        fov = 34;
        break;
    case Show_Detail:
    {
        // one near, one far off: what "auto" draws in less detail
        Bike distant = one;
        distant.pos = eCoord( -32, 17 );
        distant.corner = distant.pos - distant.dir * distant.after;
        bikes.push_back( distant );
        ex = 5.5f; ey = -4.5f; ez = 1.8f;
        tx = -30; ty = 16; tz = .4f;
        fov = 30;
        swing = 0;
        break;
    }
    case Show_WallStart:
        // from the side, where the wall leaves the bike
        ex = -.4f; ey = -6.6f; ez = 1.4f;
        tx = -1.5f; ty = 0; tz = .5f;
        fov = 40;
        break;
    case Show_Shadow:
        // from above the inside of the turn, where the shadows fall
        ex = 3.5f; ey = -10; ez = 5.5f;
        tx = -2.0f; ty = -2.4f; tz = 0;
        fov = 40;
        break;
    case Show_Floor:
        // low over the floor
        ex = 6.5f; ey = 3.0f; ez = .55f;
        tx = -2.0f; ty = -.5f; tz = .3f;
        fov = 34;
        break;
    case Show_Arena:
        ex = 9; ey = 8; ez = 6;
        tx = -4; ty = -4; tz = 0;
        fov = 44;
        break;
    default:
        // the bike coming on, its wall back to the corner and away
        ex = 3.6f; ey = 2.9f; ez = 2.0f;
        tx = -2.4f; ty = -1.6f; tz = .25f;
        fov = 40;
        break;
    }
    {
        float const dx = ex - tx, dy = ey - ty, cs = cosf( swing ), sn = sinf( swing );
        ex = tx + dx * cs - dy * sn;
        ey = ty + dx * sn + dy * cs;
    }

    float const nearPlane = .1f, farPlane = 40000;
    float const t = nearPlane * tanf( fov * pi / 360 ), r = t * width / height;
    ProjMatrix();
    IdentityMatrix();
    glFrustum( -r, r, -t, t, nearPlane, farPlane );
    LookAt( ex, ey, ez, tx, ty, tz );

    se_CleanArenaBackdrop( eCoord( ex, ey ), ez );

    glDisable( GL_TEXTURE_2D );
    glDisable( GL_LIGHTING );
    glDisable( GL_CULL_FACE );
    glDisable( GL_ALPHA_TEST );
    glEnable( GL_BLEND );
    glBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
    glEnable( GL_DEPTH_TEST );
    glDepthFunc( GL_LEQUAL );

    if ( sr_alphaBlend )
    {
        // what the floor mirrors, as the game's setting says
        if ( sr_floorMirror >= rMIRROR_OBJECTS )
        {
            ModelMatrix();
            glPushMatrix();
            glScalef( 1, 1, -1 );
            glFrontFace( GL_CW );
            for ( size_t i = 0; i < bikes.size(); ++i )
                sg_RenderCleanCycleAt( bikes[i].pos, bikes[i].dir, bike[0], bike[1], bike[2] );
            ModelMatrix();
            glPopMatrix();
            glFrontFace( GL_CCW );

            glDepthRange( 1, 1 );
            glDepthFunc( GL_GREATER );
            glDepthMask( GL_FALSE );
            REAL const * const floor = sr_CleanFloorColor();
            glColor4f( floor[0], floor[1], floor[2], .7f );
            static const REAL around = 200;
            BeginQuads();
            glVertex3f( -around, -around, 0 );
            glVertex3f( around, -around, 0 );
            glVertex3f( around, around, 0 );
            glVertex3f( -around, around, 0 );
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
                for ( size_t i = 0; i < bikes.size(); ++i )
                    DrawTrail( bikes[i].corner, bikes[i].in, bikes[i].dir, bikes[i].after, trail, 1 );
                sg_CleanSheenEnd();
            }
        }

        // the shadows, laid once, as the game's setting says
        if ( sr_cleanShadows )
        {
            static const REAL reach = 120;
            if ( sg_CleanShadowsBegin() )
            {
                for ( size_t i = 0; i < bikes.size(); ++i )
                    DrawTrail( bikes[i].corner, bikes[i].in, bikes[i].dir, bikes[i].after, trail, 0 );
                sg_CleanShadowsEnd( -reach, -reach, reach, reach );
            }
            for ( size_t i = 0; i < bikes.size(); ++i )
                sg_RenderCleanCycleShadowAt( bikes[i].pos, bikes[i].dir );
        }
    }

    glEnable( GL_DEPTH_TEST );
    glDepthMask( GL_TRUE );
    glEnable( GL_BLEND );
    glBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
    glDisable( GL_CULL_FACE );
    for ( size_t i = 0; i < bikes.size(); ++i )
    {
        DrawTrail( bikes[i].corner, bikes[i].in, bikes[i].dir, bikes[i].after, trail, 2 );
        sg_RenderCleanCycleAt( bikes[i].pos, bikes[i].dir, bike[0], bike[1], bike[2] );
    }

    // the line along the trail's top, as light, where the scene can glow
    if ( rPost::Glows( sg_CleanTrailGlow() ) )
    {
        rEmissive glow( sg_CleanTrailGlow() );
        glDepthMask( GL_FALSE );
        sr_DepthOffset( true );
        for ( size_t i = 0; i < bikes.size(); ++i )
            DrawTrail( bikes[i].corner, bikes[i].in, bikes[i].dir, bikes[i].after, trail, 3 );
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

void gSettingsPage::DrawPreview( REAL alpha )
{
    REAL const l = previewLeft_, t = previewTop_, r = previewRight_, b = previewBottom_;
    FillRect( X( l ), Y( t ), X( r ), Y( b ), sg_setPanel, alpha, 18 );
    Show show = tab_ == Tab_Camera ? Show_CamChase : Show_Scene;
    int const at = at_[ tab_ ];
    if ( at >= 0 && at < int( rows_.size() ) )
        show = rows_[ at ].show;
    if ( tab_ == Tab_Camera )
    {
        gCameraShow const plays = show == Show_CamTurn ? gCameraShow_Turn : show == Show_CamGlance ? gCameraShow_Glance :
                                  show == Show_CamGlanceTurn ? gCameraShow_GlanceTurn : gCameraShow_Chase;
        sg_CameraPreview( plays, X( l + 12 ), Y( t + 12 ), X( r - 12 ), Y( b - 12 ) );
    }
    else
        DrawScene( show, l + 12, t + 12, r - 12, b - 12 );
    sr_ResetRenderState( true );

    // the frame's time on the GPU, the game's own measure, bare
    double const ms = rGPUTimer::FrameMs();
    if ( ms >= 0 )
        Text( X( r - 12 ), Y( b + 24 ), 15, 500, sg_setQuiet, alpha, ( Fixed( ms, 2 ) + " ms" ).c_str(), 1 );
}

void gSettingsPage::RenderExtras( REAL alpha )
{
    Measure();
    hits_.clear();
    sr_ResetRenderState( true );
    FillRect( -1, 1, 1, -1, sg_setCanvas, alpha );

    if ( tab_ == Tab_Visual || tab_ == Tab_Camera )
        DrawPreview( alpha );
    DrawTabs( alpha );
    DrawRows( alpha );
}

// ---- events ----

void gSettingsPage::HandleEvent( SDL_Event event )
{
    // an open right-click menu has every event until it closes
    if ( uContextMenu::IsOpen() )
    {
        uContextMenu::HandleEvent( event );
        return;
    }

    REAL const scale = Scale();
    switch ( event.type )
    {
    case SDL_MOUSEMOTION:
        mouseX_ = event.motion.x / scale;
        mouseY_ = event.motion.y / scale;
        // a selection dragged out over the field being typed into
        if ( typing_ >= 0 && edit_.dragging )
        {
            if ( event.motion.state & SDL_BUTTON( SDL_BUTTON_LEFT ) )
                edit_.Drag( TypedAt( mouseX_ ) );
            else
                edit_.dragging = false;
        }
        if ( dragging_ >= 0 )
        {
            if ( event.motion.state & SDL_BUTTON( SDL_BUTTON_LEFT ) )
                SlideTo( dragging_, mouseX_ );
            else
                dragging_ = -1;
        }
        return;

    case SDL_MOUSEBUTTONUP:
        if ( event.button.button == SDL_BUTTON_LEFT )
        {
            dragging_ = -1;
            edit_.dragging = false;
        }
        return;

    case SDL_KEYDOWN:
    {
        SDL_keysym const & key = event.key.keysym;
        if ( typing_ >= 0 )
        {
            if ( key.sym == SDLK_ESCAPE )
                StopTyping( false );
            else if ( key.sym == SDLK_RETURN || key.sym == SDLK_KP_ENTER || key.sym == SDLK_TAB )
                StopTyping( true );
            else if ( !edit_.Key( key ) )
                su_GlobalKey( key.sym );        // the screenshot key still takes a picture
            return;
        }
        switch ( key.sym )
        {
        case SDLK_ESCAPE:
            Settle();
            Exit();
            MenuSound( Sound_Back );
            return;
        case SDLK_LEFTBRACKET:
            SetTab( tab_ - 1 );
            return;
        case SDLK_RIGHTBRACKET:
            SetTab( tab_ + 1 );
            return;
        case SDLK_UP:
            Move( -1 );
            return;
        case SDLK_DOWN:
            Move( 1 );
            return;
        case SDLK_LEFT:
        case SDLK_RIGHT:
            fine_ = ( key.mod & KMOD_SHIFT ) != 0;
            Adjust( at_[ tab_ ], key.sym == SDLK_LEFT ? -1 : 1 );
            fine_ = false;
            return;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
        case SDLK_SPACE:
            Activate( at_[ tab_ ] );
            return;
        default:
            // the screenshot key still takes a picture
            if ( key.sym > 0 && key.sym < SDLK_NEWLAST && keymap[ key.sym ] && keymap[ key.sym ]->act &&
                 std::string( static_cast< char const * >( keymap[ key.sym ]->act->internalName ) ) == "SCREENSHOT" )
                su_HandleEvent( event, false );
            return;
        }
    }

    case SDL_MOUSEBUTTONDOWN:
    {
        REAL const x = event.button.x / scale, y = event.button.y / scale;
        mouseX_ = x;
        mouseY_ = y;
        // the field being typed into: the right button opens its menu, the left places the cursor
        if ( OnTyped( x, y ) && event.button.button == SDL_BUTTON_RIGHT )
        {
            edit_.OpenMenu( X( x ), Y( y ) );
            return;
        }
        if ( OnTyped( x, y ) && event.button.button == SDL_BUTTON_LEFT )
        {
            edit_.Press( TypedAt( x ) );
            return;
        }
        if ( event.button.button == SDL_BUTTON_RIGHT )
        {
            Settle();
            Exit();
            MenuSound( Sound_Back );
            return;
        }
        if ( event.button.button == SDL_BUTTON_WHEELUP || event.button.button == SDL_BUTTON_WHEELDOWN )
        {
            Move( event.button.button == SDL_BUTTON_WHEELUP ? -1 : 1 );
            return;
        }
        if ( event.button.button != SDL_BUTTON_LEFT )
            return;
        if ( typing_ >= 0 )
            StopTyping( true );
        // the topmost thing under the pointer: chips and steppers lie on their rows
        for ( size_t i = hits_.size(); i-- > 0; )
        {
            Hit const & hit = hits_[i];
            if ( x < hit.left || x > hit.right || y < hit.top || y > hit.bottom )
                continue;
            switch ( hit.what )
            {
            case Hit_Tab:
                SetTab( hit.row );
                break;
            case Hit_Chip:
                if ( rows_[ hit.row ].kind != Kind_Presets )
                    at_[ tab_ ] = hit.row;
                Choose( hit.row, hit.choice );
                break;
            case Hit_Step:
                at_[ tab_ ] = hit.row;
                Adjust( hit.row, hit.choice );
                break;
            case Hit_Slider:
                // a click puts the value there, and holding drags it
                at_[ tab_ ] = hit.row;
                dragging_ = hit.row;
                SlideTo( hit.row, x );
                break;
            case Hit_Row:
                if ( at_[ tab_ ] != hit.row )
                {
                    at_[ tab_ ] = hit.row;
                    MenuSound( Sound_Move );
                }
                else if ( rows_[ hit.row ].kind == Kind_Action || rows_[ hit.row ].kind == Kind_Text )
                    Activate( hit.row );
                break;
            default:
                break;
            }
            return;
        }
        return;
    }

    default:
        return;
    }
}
}

void gSettingsPage::SlideTo( int row, REAL x )
{
    if ( row < 0 || row >= int( rows_.size() ) )
        return;
    Row & r = rows_[ row ];
    if ( r.kind != Kind_Slider || !r.setNumber || !r.Enabled() )
        return;
    // where the track lies: as DrawRows lays the row out
    static const REAL length = 300;
    REAL const vx = 80 + ( tab_ == Tab_Visual ? 165 : 260 );
    double v = r.low + ( r.high - r.low ) * SliderAt( vx + 9, vx + length - 9, x );
    v = std::floor( v / r.fine + .5 ) * r.fine;
    v = std::max( r.low, std::min( r.high, v ) );
    if ( r.number && std::fabs( r.number() - v ) < r.fine * .5 )
        return;
    r.setNumber( v );
}

void sg_RclSettings()
{
    gSettingsPage page;
    page.Enter();
}

#endif
