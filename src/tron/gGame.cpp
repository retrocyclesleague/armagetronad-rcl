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


#include "gStuff.h"
#include "eSound.h"
#include "eGrid.h"
#include "eTeam.h"
#include "tSysTime.h"
#include "gGame.h"
#include "rTexture.h"
#include "gWall.h"
#include "rConsole.h"
#include "gCycle.h"
#include "eCoord.h"
#include "eTimer.h"
#include "gAIBase.h"
#include "rSysdep.h"
#include "rFont.h"
#include "uMenu.h"
#include "nConfig.h"
#include "rScreen.h"
#include "rViewport.h"
#include "rModel.h"
#include "uInput.h"
#include "ePlayer.h"
#include "eRclScoreboard.h"
#include "gArena.h"
#include "gSpawn.h"
#include "uInput.h"
#include "uInputQueue.h"
#include "nNetObject.h"
#include "tToDo.h"
#include "gMenus.h"
#include "gCamera.h"
#include "gServerBrowser.h"
#include "gServerFavorites.h"
#include "gFriends.h"
#include "gLogo.h"
#include "gLanguageMenu.h"
#include "nServerInfo.h"
#include "gAICharacter.h"
#include "tDirectories.h"
#include "gTeam.h"
#include "gZone.h"
#include "eVoter.h"
#include "tRecorder.h"
#include "gSvgOutput.h"
#include "rScreen.h"

//HACK RACE
#include "gRace.h"

#include "gParser.h"
#include "tResourceManager.h"
#include "nAuthentication.h"

#include <math.h>
#include <stdlib.h>
#include <algorithm>
#include <string>
#include <fstream>
#include <ctype.h>
#include <time.h>
#include <dirent.h>
#include <sys/stat.h>
#include <vector>
#include <deque>
#include <functional>
#include <sstream>

#include "gRotation.h"
#include "gLeague.h"
#include "gColourStudio.h"
#include "gCurveLab.h"
#include "gServerHistory.h"
#include "gPickupName.h"
#include "gMasterFetch.h"
#include "nSocket.h"

#ifdef KRAWALL_SERVER
#include "nKrawall.h"
#endif


// where a frame's CPU time goes, for the frame log (rGPUTimer.h)
#ifndef DEDICATED
#include "rGPUTimer.h"
typedef rCPUTimer::Scope gStage;
#define sg_STAGE( name ) rCPUTimer::Stage_##name

// the network layer says when a turn leaves (nNetwork.cpp), for the input log
extern void ( *sn_turnSentHook )( int bytes );

// The game's clock now, between two frames' syncs (RCL_INPUT_STAMP): the
// frame's game time and how much real time has gone by since it was set.
static double sg_liveSyncReal = 0;
static REAL sg_liveSyncGame = 0;
static void sg_LiveClockSynced()
{
    sg_liveSyncReal = tRealSysTimeFloat();
    sg_liveSyncGame = se_GameTime();
}
static REAL sg_LiveGameTime()
{
    REAL const speed = se_mainGameTimer ? se_mainGameTimer->speed : 0;
    return sg_liveSyncGame + REAL( ( tRealSysTimeFloat() - sg_liveSyncReal ) * speed );
}
static struct gLiveGameTimeSet
{
    gLiveGameTimeSet(){ su_SetLiveGameTime( &sg_LiveGameTime ); }
} sg_liveGameTimeSet;
static struct gTurnSentHookSet
{
    gTurnSentHookSet(){ if ( rInputLog::Enabled() ) sn_turnSentHook = &rInputLog::TurnSent; }
} sg_turnSentHookSet;
#else
struct gStage { explicit gStage( int ){} };
#define sg_STAGE( name ) 0
#endif

#ifndef DEDICATED
#include "rSDL.h"
#include <SDL_thread.h>

#ifdef DEBUG
#ifndef WIN32
//#include <GL/xmesa>

//static bool fullscreen=1;
#endif
#endif
#endif

#ifdef DEBUG
//#define CONNECTION_STRESS
#endif

tCONFIG_ENUM( gGameType );
tCONFIG_ENUM( gFinishType );

// extra round pause time
static REAL sg_extraRoundTime = 0.0f;
static tSettingItem<REAL> sg_extraRoundTimeConf( "EXTRA_ROUND_TIME", sg_extraRoundTime );

static REAL sg_lastChatBreakTime = -1.0f;
static tSettingItem<REAL> sg_lastChatBreakTimeConf( "LAST_CHAT_BREAK_TIME", sg_lastChatBreakTime );

static tString mapuri("0");
static nSettingItem<tString> conf_mapuri("MAP_URI",mapuri);

#define DEFAULT_MAP "Anonymous/polygon/regular/square-1.0.1.aamap.xml"
tString mapfile(DEFAULT_MAP);

// the server being played on as it names itself, for the scoreboard
static tString sg_rclScoreboardServer;

static bool sg_waitForExternalScript = false;
static tSettingItem< bool > sg_waitForExternalScriptConf( "WAIT_FOR_EXTERNAL_SCRIPT", sg_waitForExternalScript );

static REAL sg_waitForExternalScriptTimeout = 3;
static tSettingItem<REAL> sg_waitForExternalScriptTimeoutConf( "WAIT_FOR_EXTERNAL_SCRIPT_TIMEOUT", sg_waitForExternalScriptTimeout );

static REAL sg_svgOutputFreq = -1;
static tSettingItem<REAL> sg_svgOutputFreqConf( "SVG_OUTPUT_TIMING", sg_svgOutputFreq );

static bool sg_svgOutputScoreDifferences = false;
static tSettingItem<bool> sg_svgOutputScoreDifferencesConf( "SVG_OUTPUT_LOG_SCORE_DIFFERENCES", sg_svgOutputScoreDifferences );

// time in sec before player positioning starts
static REAL sg_playerPositioningStartTime = 5.0;
static tSettingItem<REAL> sg_playerPositioningStartTimeConf( "TACTICAL_POSITION_START_TIME", sg_playerPositioningStartTime );

static nSettingItemWatched<tString> conf_mapfile("MAP_FILE",mapfile, nConfItemVersionWatcher::Group_Breaking, 8 );

#ifdef DEDICATED
static tString sg_defaultMapFile("");
static tSettingItem<tString> sg_defaultMapFileConf( "DEFAULT_MAP_FILE", sg_defaultMapFile );

static bool sg_defaultMapFileOnEmpty = false;
static tSettingItem<bool> sg_defaultMapFileOnEmptyConf( "DEFAULT_MAP_FILE_ON_EMPTY", sg_defaultMapFileOnEmpty );
#endif

static tString sg_revertMapFile("");
static tSettingItem<tString> sg_revertMapFileConf("REVERT_MAP_FILE", sg_revertMapFile);

static tString sg_mapOnChangeInclude("");
static tSettingItem<tString> sg_mapOnChangeIncludeConf("MAP_ONCHANGE_INCLUDE", sg_mapOnChangeInclude);

void LoadMap(tString mapName)
{
    conf_mapfile.Set( mapName );
    conf_mapfile.GetSetting().SetSetLevel( tAccessLevel_Owner );
}

// enable/disable sound, supporting two different pause reasons:
// if fromActivity is set, the pause comes from losing input focus.
// otherwise, it's from game state changes.
static void sg_SoundPause( bool pause, bool fromActivity )
{
    // Neither reason holds at the start: the device runs from when it is
    // opened, and the menus have sounds. (With the game's reason set, the
    // window losing focus once before the first game left them silent.)
    static bool flags[2]={false, false};
    flags[ fromActivity ] = pause;
    se_SoundPause( flags[0] || flags[1] );
}

// bool globalingame=false;

void sg_PrintCurrentTime( char const * szFormat )
{
    con << st_GetCurrentTime(szFormat);
}

void sg_PrintCurrentDate()
{
    sg_PrintCurrentTime( "%Y%m%d");
}

void sg_PrintCurrentTime()
{
    sg_PrintCurrentTime( "%H%M%S" );
}

void sg_Timestamp()
{
#ifdef DEDICATED
    sg_PrintCurrentTime( "Timestamp: %Y/%m/%d %H:%M:%S\n" );
    if ( tRecorder::IsRunning() )
    {
        con << "Uptime: " << int(tSysTimeFloat()) << " seconds.\n";

#ifdef DEBUG_X
        // to set breakpoints at specific round starts
        static double breakTime = 0;
        if ( tSysTimeFloat() > breakTime )
            st_Breakpoint();
#endif
    }
#endif
}

static REAL ded_idle=24;
static tSettingItem<REAL> dedicaded_idle("DEDICATED_IDLE",ded_idle);


static eWavData intro("moviesounds/intro.wav");
static eWavData extro("moviesounds/extro.wav");

#ifndef DEDICATED
// ---- what the game announces, heard ----

static eWavData sg_countWav("sound/count.wav");
static eWavData sg_goWav("sound/go.wav");

// A countdown in the centre of the screen is heard: every number a tick, the
// zero it ends on the start signal. Nothing else there makes a sound. What
// the other centre messages mean the client cannot tell, and a chime for
// some of them and not others would mean nothing either.
// Tells the frame log (RCL_FRAME_LOG) what the frame was for: only frames
// with a player of this machine alive in a round under way are frames that
// input waits for.
static void sg_FrameLogNote()
{
    bool inPlay = false;
    REAL const time = se_GameTime();
    if ( time > 0 )
    {
        for ( int i = se_PlayerNetIDs.Len() - 1; i >= 0; --i )
        {
            ePlayerNetID * p = se_PlayerNetIDs( i );
            if ( p->Owner() == sn_myNetID && p->IsHuman() && p->Object() && p->Object()->Alive() )
                inPlay = true;
        }
    }
    rSysDep::FrameLogNote( time, inPlay );

    // The game is quieter for whoever only watches it. Not at once: a
    // player's own end is still theirs to hear in full. And not before a
    // round is under way, when nobody is alive yet and the countdown is
    // for everyone.
    static double lastInPlay = 0;
    double const now = tSysTimeFloat();
    bool const round = se_mainGameTimer && time > 0 && !uMenu::MenuActive();
    if ( inPlay || !round )
        lastInPlay = now;
    se_SoundWatching( round && now - lastInPlay > 1.2 );
}

static rPerFrameTask sg_frameLogNoteTask( &sg_FrameLogNote );

static void sg_AnnouncementSounds()
{

    static int heard = 0;
    if ( heard == sr_centerMessageCount )
        return;
    heard = sr_centerMessageCount;

    tString const text = tColoredString::RemoveColorsLoose( sr_CenterMessageText() );
    bool number = false, words = false;
    int value = 0;
    for ( int i = 0; i < text.Len(); ++i )
    {
        char const c = text[i];
        if ( c >= '0' && c <= '9' )
        {
            number = true;
            if ( value < 100000 )
                value = value * 10 + ( c - '0' );
        }
        else if ( c != ' ' && c != '\n' && c != '\t' && c != 0 )
        {
            words = true;
            break;
        }
    }

    if ( number && !words )
    {
        if ( value == 0 )
            se_PlaySound( sg_goWav, .8f );
        else
            se_PlaySound( sg_countWav, .6f );
    }
}

static rPerFrameTask sg_announcementSoundTask( &sg_AnnouncementSounds );
#endif


#define MAXAI (gAICharacter::s_Characters.Len())

#define AUTO_AI_MAXFRAC 6
#define AUTO_AI_WIN     3
#define AUTO_AI_LOSE    1

gGameSettings::gGameSettings(int a_scoreWin, int a_scoreDiffWin,
                             int a_limitTime, int a_limitRounds, int a_limitScore, int a_limitSet,
                             int a_limitScoreMinLead, int a_maxBlowout,
                             int a_numAIs,    int a_minPlayers,  int a_AI_IQ,
                             bool a_autoNum, bool a_autoIQ,
                             REAL a_speedFactor, REAL a_sizeFactor,
                             gGameType a_gameType,  gFinishType a_finishType,
                             int a_minTeams,
                             REAL a_winZoneMinRoundTime, REAL a_winZoneMinLastDeath
                            )
        :scoreWin(a_scoreWin), scoreDiffWin(a_scoreDiffWin),
        limitTime(a_limitTime), limitRounds(a_limitRounds), limitScore(a_limitScore), limitSet(a_limitSet),
        limitScoreMinLead(a_limitScoreMinLead), maxBlowout(a_maxBlowout),
        numAIs(a_numAIs),       minPlayers(a_minPlayers),   AI_IQ(a_AI_IQ),
        autoNum(a_autoNum),     autoIQ(a_autoIQ),
        speedFactor(a_speedFactor), sizeFactor(a_sizeFactor),
        winZoneMinRoundTime( a_winZoneMinRoundTime ),winZoneMinLastDeath( a_winZoneMinLastDeath ),
        gameType(a_gameType),   finishType(a_finishType),
        minTeams(a_minTeams)
{
    autoAIFraction = AUTO_AI_MAXFRAC >> 1;

    maxTeams = 16;
    minPlayersPerTeam = 1;
    maxPlayersPerTeam = 10;
    maxTeamImbalance = 1;
    balanceTeamsWithAIs = true;
    enforceTeamRulesOnQuit = false;

    wallsStayUpDelay = 2.0f;
    wallsLength      = -1.0f;
    explosionRadius  = 4.0f;
}

void gGameSettings::AutoAI(bool success){
    if (!autoNum && !autoIQ)
        return;

    if (autoNum)
    {
        if (success)
        {
            autoAIFraction += AUTO_AI_WIN;
            while (autoAIFraction > AUTO_AI_MAXFRAC)
            {
                autoAIFraction -= AUTO_AI_MAXFRAC;
                if (numAIs < MAXAI) numAIs++;
            }
        }
        else
        {
            autoAIFraction -= AUTO_AI_LOSE;
            while (autoAIFraction < 0)
            {
                autoAIFraction += AUTO_AI_MAXFRAC;
                if (numAIs >= 2) numAIs--;
            }
        }
    }


    if (autoIQ)
    {
        if (!autoNum)
            AI_IQ += 4 * (success ? AUTO_AI_WIN : -AUTO_AI_LOSE);
        else
        {
            int total = numAIs * numAIs * AI_IQ;
            // try to keep total around 100: that is either 10 dumb AIs or
            // one smart AI.

            if (success)
                if (total > 100)
                    AI_IQ += AUTO_AI_WIN * 4;
                else
                    AI_IQ += AUTO_AI_WIN;
            else
                if (total < 100)
                    AI_IQ -= AUTO_AI_LOSE * 4;
                else
                    AI_IQ -= AUTO_AI_LOSE;
        }
    }

    if (AI_IQ > 100)
        AI_IQ = 100;
    if (AI_IQ < 0)
        AI_IQ = 0;
}


void gGameSettings::Menu()
{
    uMenu GameSettings("$game_settings_menu_text");

    uMenuItemReal wzmr
    (&GameSettings,
     "$game_menu_wz_mr_text",
     "$game_menu_wz_mr_help",
     winZoneMinRoundTime, (REAL) 0, (REAL) 1000, (REAL) 10 );

    uMenuItemReal wzmld
    (&GameSettings,
     "$game_menu_wz_ld_text",
     "$game_menu_wz_ld_help",
     winZoneMinLastDeath, (REAL) 0 , (REAL) 1000, (REAL) 10 );

    uMenuItemToggle team_et
    (&GameSettings,
     "$game_menu_balance_quit_text",
     "$game_menu_balance_quit_help",
     enforceTeamRulesOnQuit);

    uMenuItemToggle team_bt
    (&GameSettings,
     "$game_menu_balance_ais_text",
     "$game_menu_balance_ais_help",
     balanceTeamsWithAIs);

    uMenuItemInt team_mi
    (&GameSettings,
     "$game_menu_imb_text",
     "$game_menu_imb_help",
     maxTeamImbalance,2,10);

    uMenuItemInt team_maxp
    (&GameSettings,
     "$game_menu_max_players_text",
     "$game_menu_max_players_help",
     maxPlayersPerTeam,1,16);

    uMenuItemInt team_minp
    (&GameSettings,
     "$game_menu_min_players_text",
     "$game_menu_min_players_help",
     minPlayersPerTeam,1,16);

    uMenuItemInt team_max
    (&GameSettings,
     "$game_menu_max_teams_text",
     "$game_menu_max_teams_help",
     maxTeams,1,16);

    uMenuItemInt team_min
    (&GameSettings,
     "$game_menu_min_teams_text",
     "$game_menu_min_teams_help",
     minTeams,1,16);

    uMenuItemSelection<gFinishType> finisht
    (&GameSettings,"$game_menu_finish_text",
     "$game_menu_finish_help",finishType);
    finisht.NewChoice("$game_menu_finish_expr_text",
                      "$game_menu_finish_expr_help",
                      gFINISH_EXPRESS);
    finisht.NewChoice("$game_menu_finish_stop_text",
                      "$game_menu_finish_stop_help",
                      gFINISH_IMMEDIATELY);
    finisht.NewChoice("$game_menu_finish_fast_text",
                      "$game_menu_finish_fast_help",
                      gFINISH_SPEEDUP);
    finisht.NewChoice("$game_menu_finish_normal_text",
                      "$game_menu_finish_normal_help",
                      gFINISH_NORMAL);

    uMenuItemSelection<gGameType> gamet
    (&GameSettings,"$game_menu_mode_text",
     "$game_menu_mode_help",gameType);
    gamet.NewChoice("$game_menu_mode_free_text",
                    "$game_menu_mode_free_help",
                    gFREESTYLE);
    gamet.NewChoice("$game_menu_mode_lms_text",
                    "$game_menu_mode_lms_help",
                    gDUEL);
    /*
    	gamet.NewChoice("$game_menu_mode_team_text",
    					"$game_menu_mode_team_help",
    					gHUMAN_VS_AI);
    */

    uMenuItemReal speedconf
    (&GameSettings,
     "$game_menu_speed_text",
     "$game_menu_speed_help",
     speedFactor,(REAL)-10,(REAL)10,(REAL)0.5);

    uMenuItemReal sizeconf
    (&GameSettings,
     "$game_menu_size_text",
     "$game_menu_size_help",
     sizeFactor,(REAL)-10,(REAL)10,(REAL)0.5);

    uMenuItemSelection<REAL> wsuconf
    (&GameSettings,
     "$game_menu_wallstayup_text",
     "$game_menu_wallstayup_help",
     wallsStayUpDelay);
    wsuconf.NewChoice( "$game_menu_wallstayup_infinite_text",
                       "$game_menu_wallstayup_infinite_help",
                       -1.0f );
    wsuconf.NewChoice( "$game_menu_wallstayup_immediate_text",
                       "$game_menu_wallstayup_immediate_help",
                       0.0f );
    wsuconf.NewChoice( "$game_menu_wallstayup_halfsecond_text",
                       "$game_menu_wallstayup_halfsecond_help",
                       0.5f );
    wsuconf.NewChoice( "$game_menu_wallstayup_second_text",
                       "$game_menu_wallstayup_second_help",
                       1.0f );
    wsuconf.NewChoice( "$game_menu_wallstayup_2second_text",
                       "$game_menu_wallstayup_2second_help",
                       2.0f );
    wsuconf.NewChoice( "$game_menu_wallstayup_4second_text",
                       "$game_menu_wallstayup_4second_help",
                       4.0f );
    wsuconf.NewChoice( "$game_menu_wallstayup_8second_text",
                       "$game_menu_wallstayup_8second_help",
                       8.0f );
    wsuconf.NewChoice( "$game_menu_wallstayup_16second_text",
                       "$game_menu_wallstayup_16second_help",
                       16.0f );
    wsuconf.NewChoice( "$game_menu_wallstayup_32second_text",
                       "$game_menu_wallstayup_32second_help",
                       32.0f );

    uMenuItemSelection<REAL> wlconf
    (&GameSettings,
     "$game_menu_wallslength_text",
     "$game_menu_wallslength_help",
     wallsLength);
    wlconf.NewChoice( "$game_menu_wallslength_infinite_text",
                      "$game_menu_wallslength_infinite_help",
                      -1.0f );
    wlconf.NewChoice( "$game_menu_wallslength_25meter_text",
                      "$game_menu_wallslength_25meter_help",
                      25.0f );
    wlconf.NewChoice( "$game_menu_wallslength_50meter_text",
                      "$game_menu_wallslength_50meter_help",
                      50.0f );
    wlconf.NewChoice( "$game_menu_wallslength_100meter_text",
                      "$game_menu_wallslength_100meter_help",
                      100.0f );
    wlconf.NewChoice( "$game_menu_wallslength_200meter_text",
                      "$game_menu_wallslength_200meter_help",
                      200.0f );
    wlconf.NewChoice( "$game_menu_wallslength_300meter_text",
                      "$game_menu_wallslength_300meter_help",
                      300.0f );
    wlconf.NewChoice( "$game_menu_wallslength_400meter_text",
                      "$game_menu_wallslength_400meter_help",
                      400.0f );
    wlconf.NewChoice( "$game_menu_wallslength_600meter_text",
                      "$game_menu_wallslength_600meter_help",
                      600.0f );
    wlconf.NewChoice( "$game_menu_wallslength_800meter_text",
                      "$game_menu_wallslength_800meter_help",
                      800.0f );
    wlconf.NewChoice( "$game_menu_wallslength_1200meter_text",
                      "$game_menu_wallslength_1200meter_help",
                      1200.0f );
    wlconf.NewChoice( "$game_menu_wallslength_1600meter_text",
                      "$game_menu_wallslength_1600meter_help",
                      1600.0f );

    uMenuItemSelection<REAL> erconf
    (&GameSettings,
     "$game_menu_exrad_text",
     "$game_menu_exrad_help",
     explosionRadius);
    erconf.NewChoice( "$game_menu_exrad_0_text",
                      "$game_menu_exrad_0_help",
                      0.0f );
    erconf.NewChoice( "$game_menu_exrad_2meters_text",
                      "$game_menu_exrad_2meters_help",
                      2.0f );
    erconf.NewChoice( "$game_menu_exrad_4meters_text",
                      "$game_menu_exrad_4meters_help",
                      4.0f );
    erconf.NewChoice( "$game_menu_exrad_8meters_text",
                      "$game_menu_exrad_8meters_help",
                      8.0f );
    erconf.NewChoice( "$game_menu_exrad_16meters_text",
                      "$game_menu_exrad_16meters_help",
                      16.0f );
    erconf.NewChoice( "$game_menu_exrad_32meters_text",
                      "$game_menu_exrad_32meters_help",
                      32.0f );
    erconf.NewChoice( "$game_menu_exrad_64meters_text",
                      "$game_menu_exrad_64meters_help",
                      64.0f );
    erconf.NewChoice( "$game_menu_exrad_128meters_text",
                      "$game_menu_exrad_128meters_help",
                      128.0f );

    uMenuItemToggle autoiqconf
    (&GameSettings,
     "$game_menu_autoiq_text",
     "$game_menu_autoiq_help",
     autoIQ);

    uMenuItemToggle autoaiconf
    (&GameSettings,
     "$game_menu_autoai_text",
     "$game_menu_autoai_help",
     autoNum);


    uMenuItemInt iqconf
    (&GameSettings,
     "$game_menu_iq_text",
     "$game_menu_iq_help",
     AI_IQ, 20, 100, 10);

    uMenuItemInt mpconf
    (&GameSettings,
     "$game_menu_minplayers_text",
     "$game_menu_minplayers_help",
     minPlayers,0,MAXAI);

    uMenuItemInt aiconf
    (&GameSettings,
     "$game_menu_ais_text",
     "$game_menu_ais_help",
     numAIs,0,MAXAI);


    GameSettings.Enter();
}

gGameSettings singlePlayer(10, 1,
                           30, 10, 100000, 1,
                           0, 100000,
                           1,   0, 30,
                           true, true,
                           0  ,  -3,
                           gDUEL, gFINISH_IMMEDIATELY, 1,
                           100000, 1000000);

gGameSettings multiPlayer(10, 1,
                          30, 10, 100, 1,
                          0, 100000,
                          0,   4, 100,
                          false, false,
                          0  ,  -3,
                          gDUEL, gFINISH_IMMEDIATELY, 2,
                          60, 30 );

gGameSettings* sg_currentSettings = &singlePlayer;

static tSettingItem<int> mp_sw("SCORE_WIN"   ,multiPlayer.scoreWin);
static tSettingItem<int> mp_sd("SCORE_DIFF_WIN"   ,multiPlayer.scoreDiffWin);
static tSettingItem<int> mp_lt("LIMIT_TIME"  ,multiPlayer.limitTime);
static tSettingItem<int> mp_lr("LIMIT_ROUNDS",multiPlayer.limitRounds);
static tSettingItem<int> mp_ls("LIMIT_SCORE" ,multiPlayer.limitScore);
static tSettingItem<int> mp_ml("LIMIT_SCORE_MIN_LEAD" ,multiPlayer.limitScoreMinLead);
static tSettingItem<int> mp_mb("LIMIT_ADVANCE" ,multiPlayer.maxBlowout);
static tSettingItem<int> mp_lset("LIMIT_SETS" ,multiPlayer.limitSet);

static tConfItem<int>    mp_na("NUM_AIS"     ,multiPlayer.numAIs);
static tConfItem<int>    mp_mp("MIN_PLAYERS" ,multiPlayer.minPlayers);
static tConfItem<int>    mp_iq("AI_IQ"       ,multiPlayer.AI_IQ);

static tConfItem<bool>   mp_an("AUTO_AIS"    ,multiPlayer.autoNum);
static tConfItem<bool>   mp_aq("AUTO_IQ"     ,multiPlayer.autoIQ);

static tConfItem<REAL>   mp_sf("SPEED_FACTOR",multiPlayer.speedFactor);
static tConfItem<REAL>   mp_zf("SIZE_FACTOR" ,multiPlayer.sizeFactor);

static tConfItem<gGameType>    mp_gt("GAME_TYPE",multiPlayer.gameType);
static tConfItem<gFinishType>  mp_ft("FINISH_TYPE",multiPlayer.finishType);

static tConfItem<REAL>   mp_wzmr("WIN_ZONE_MIN_ROUND_TIME",multiPlayer.winZoneMinRoundTime);
static tConfItem<REAL>   mp_wzld("WIN_ZONE_MIN_LAST_DEATH",multiPlayer.winZoneMinLastDeath);

static tConfItem<int>    mp_tmin	("TEAMS_MIN",					multiPlayer.minTeams);
static tConfItem<int>    mp_tmax	("TEAMS_MAX",					multiPlayer.maxTeams);
static tConfItem<int>    mp_mtp		("TEAM_MIN_PLAYERS",			multiPlayer.minPlayersPerTeam);
static tConfItem<int>    mp_tp		("TEAM_MAX_PLAYERS",			multiPlayer.maxPlayersPerTeam);
static tConfItem<int>    mp_tib		("TEAM_MAX_IMBALANCE",			multiPlayer.maxTeamImbalance);
static tConfItem<bool>   mp_tbai	("TEAM_BALANCE_WITH_AIS",		multiPlayer.balanceTeamsWithAIs);
static tConfItem<bool>   mp_tboq	("TEAM_BALANCE_ON_QUIT",		multiPlayer.enforceTeamRulesOnQuit);

static tConfItem<REAL>   mp_wsu		("WALLS_STAY_UP_DELAY"	,		multiPlayer.wallsStayUpDelay);
static tConfItem<REAL>   mp_wl		("WALLS_LENGTH"		    ,		multiPlayer.wallsLength     );
static tConfItem<REAL>   mp_er		("EXPLOSION_RADIUS"		,		multiPlayer.explosionRadius );

static tSettingItem<int> sp_sw("SP_SCORE_WIN"   ,singlePlayer.scoreWin);
static tSettingItem<int> sp_sd("SP_SCORE_DIFF_WIN"   ,singlePlayer.scoreDiffWin);
static tSettingItem<int> sp_lt("SP_LIMIT_TIME"  ,singlePlayer.limitTime);
static tSettingItem<int> sp_lr("SP_LIMIT_ROUNDS",singlePlayer.limitRounds);
static tSettingItem<int> sp_ls("SP_LIMIT_SCORE" ,singlePlayer.limitScore);
static tSettingItem<int> sp_ml("SP_LIMIT_SCORE_MIN_LEAD" ,singlePlayer.limitScoreMinLead);
static tSettingItem<int> sp_mb("SP_LIMIT_ADVANCE" ,singlePlayer.maxBlowout);
static tSettingItem<int> sp_lset("SP_LIMIT_SETS" ,singlePlayer.limitSet);

static tConfItem<int>    sp_na("SP_NUM_AIS"     ,singlePlayer.numAIs);
static tConfItem<int>    sp_mp("SP_MIN_PLAYERS" ,singlePlayer.minPlayers);
static tConfItem<int>    sp_iq("SP_AI_IQ"       ,singlePlayer.AI_IQ);

static tConfItem<bool>   sp_an("SP_AUTO_AIS"    ,singlePlayer.autoNum);
static tConfItem<bool>   sp_aq("SP_AUTO_IQ"     ,singlePlayer.autoIQ);

static tConfItem<REAL>   sp_sf("SP_SPEED_FACTOR",singlePlayer.speedFactor);
static tConfItem<REAL>   sp_zf("SP_SIZE_FACTOR" ,singlePlayer.sizeFactor);

static tConfItem<gGameType>    sp_gt("SP_GAME_TYPE",singlePlayer.gameType);
static tConfItem<gFinishType>  sp_ft("SP_FINISH_TYPE",singlePlayer.finishType);

static tConfItem<REAL>    sp_wzmr("SP_WIN_ZONE_MIN_ROUND_TIME",singlePlayer.winZoneMinRoundTime);
static tConfItem<REAL>    sp_wzld("SP_WIN_ZONE_MIN_LAST_DEATH",singlePlayer.winZoneMinLastDeath);

static tConfItem<int>    sp_tmin	("SP_TEAMS_MIN",					singlePlayer.minTeams);
static tConfItem<int>    sp_tmax	("SP_TEAMS_MAX",					singlePlayer.maxTeams);
static tConfItem<int>    sp_mtp		("SP_TEAM_MIN_PLAYERS",				singlePlayer.minPlayersPerTeam);
static tConfItem<int>    sp_tp		("SP_TEAM_MAX_PLAYERS",				singlePlayer.maxPlayersPerTeam);
static tConfItem<int>    sp_tib		("SP_TEAM_MAX_IMBALANCE",			singlePlayer.maxTeamImbalance);
static tConfItem<bool>   sp_tbai	("SP_TEAM_BALANCE_WITH_AIS",		singlePlayer.balanceTeamsWithAIs);
static tConfItem<bool>   sp_tboq	("SP_TEAM_BALANCE_ON_QUIT",		singlePlayer.enforceTeamRulesOnQuit);

static tConfItem<REAL>   sp_wsu		("SP_WALLS_STAY_UP_DELAY"	,		singlePlayer.wallsStayUpDelay);
static tConfItem<REAL>   sp_wl		("SP_WALLS_LENGTH"		    ,		singlePlayer.wallsLength     );
static tConfItem<REAL>   sp_er		("SP_EXPLOSION_RADIUS"		,		singlePlayer.explosionRadius );

static void GameSettingsMP(){
    multiPlayer.Menu();
}

static void GameSettingsSP(){
    singlePlayer.Menu();
}

static void GameSettingsCurrent(){
    sg_currentSettings->Menu();
}

static REAL sg_Timeout = 5.0f;
static tConfItem<REAL>   sg_ctimeout("GAME_TIMEOUT"		,		sg_Timeout );

bool sg_TalkToMaster = true;
static tSettingItem<bool> sg_ttm("TALK_TO_MASTER",
                                 sg_TalkToMaster);

extern int ladder_highscore_output;

class gHighscoresBase{
    int id;
    static tList<gHighscoresBase> highscoreList;
protected:
    tArray<tString> highName;

    char const * highscore_file;
    tOutput desc;
    int     maxSize;

    // find the player at position i
    ePlayerNetID *online(int p){
        for (int i=se_PlayerNetIDs.Len()-1;i>=0;i--)
            if (se_PlayerNetIDs(i)->IsHuman() && !strcmp(se_PlayerNetIDs(i)->GetUserName(),highName[p]))
                return se_PlayerNetIDs(i);

        return NULL;
    }

    // i is the active player, j the passive one
    virtual void swap_entries(int i,int j){
        Swap(highName[i],highName[j]);

        // swap: i is now the passive player

        // send the poor guy who just dropped a message
        ePlayerNetID *p=online(i);
        if (p && ladder_highscore_output){
            tColoredString name;
            name << *p << tColoredString::ColorString(1,.5,.5);

            tOutput message;
            message.SetTemplateParameter(1, static_cast<const char *>(name));
            message.SetTemplateParameter(2, static_cast<const char *>(highName[j]));
            message.SetTemplateParameter(3, i+1);
            message.SetTemplateParameter(4, desc);

            if (i<j)
                message <<  "$league_message_rose" ;
            else
                message <<  "$league_message_dropped" ;

            message << "\n";

            tString s;
            s << message;
            sn_ConsoleOut(s,p->Owner());
            // con << message;
        }

    }

    void load_Name(std::istream &s,int i){
        std::ws( s );

        // read name
        highName[i].ReadLine( s );
    }

    void save_Name(std::ostream &s,int i){
        s << highName[i];
    }


public:

    virtual void Save()=0;
    virtual void Load()=0;

    // returns if i should stay above j
    virtual bool inorder(int i,int j)=0;

    void sort(){
        // since single score items travel up the
        // score ladder, this is the most efficient sort algorithm:

        for(int i=1;i<highName.Len();i++)
            for(int j=i;j>=1 && !inorder(j-1,j);j--)
                swap_entries(j,j-1);
    }


    int checkPos(int found){
        // move him up
        int newpos=found;
        while(newpos>0 && !inorder(newpos-1,newpos)){
            swap_entries(newpos,newpos-1);
            newpos--;
        }

        // move him down
        while(newpos<highName.Len()-1 && !inorder(newpos,newpos+1)){
            swap_entries(newpos,newpos+1);
            newpos++;
        }

        //Save();

        return newpos;
    }

    int Find(const char *name,bool force=false){
        int found=highName.Len();
        for(int i=found-1;i>=0 ;i--)
            if(highName[i].Len()<=1 || !strcmp(highName[i],name)){
                found=i;
            }

        if (force && highName[found].Len()<=1)
            highName[found]=name;

        return found;
    }

    gHighscoresBase(char const * name,char const * sd,int max=0)
            :id(-1),highscore_file(name),desc(sd),maxSize(max){
        highscoreList.Add(this,id);
    }

    virtual ~gHighscoresBase(){
        highscoreList.Remove(this,id);
    }

    virtual void greet_this(ePlayerNetID *p,tOutput &o){
        //    tOutput o;

        int f=Find(p->GetUserName())+1;
        int l=highName.Len();

        o.SetTemplateParameter(1, f);
        o.SetTemplateParameter(2, l);
        o.SetTemplateParameter(3, desc);

        if (l>=f)
            o << "$league_message_greet";
        else
            o << "$league_message_greet_new";

        //    s << o;
    }

    static void Greet(ePlayerNetID *p,tOutput &o){
        o << "$league_message_greet_intro";
        for(int i=highscoreList.Len()-1;i>=0;i--){
            highscoreList(i)->greet_this(p,o);
            if (i>1)
                o << "$league_message_greet_sep" << " ";
            if (i==1)
                o << " " << "$league_message_greet_lastsep" << " ";
        }
        o << ".\n";
    }

    static void SaveAll(){
        for(int i=highscoreList.Len()-1;i>=0;i--)
            highscoreList(i)->Save();
    }

    static void LoadAll(){
        for(int i=highscoreList.Len()-1;i>=0;i--)
            highscoreList(i)->Load();
    }
};


tString GreetHighscores()
{
    tOutput o;
    gHighscoresBase::Greet(eCallbackGreeting::Greeted(),o);
    tString s;
    s << o;
    return s;
}

static eCallbackGreeting g(GreetHighscores);

tList<gHighscoresBase> gHighscoresBase::highscoreList;

template<class T>class highscores: public gHighscoresBase{
    protected:
    tArray<T>    high_score;

    virtual void swap_entries(int i,int j){
        Swap(high_score[i],high_score[j]);
        gHighscoresBase::swap_entries(i,j);
    }

    public:
    virtual void Load(){
        tTextFileRecorder stream( tDirectories::Var(), highscore_file );
        int i=0;
        while ( !stream.EndOfFile() )
        {
            std::stringstream s( stream.GetLine() );
            s >> high_score[i];
            load_Name(s,i);
            // con << highName[i] << " " << high_score[i] << '\n';
            i++;
        }
    }

    // returns if i should stay above j
    virtual bool inorder(int i,int j)
    {
        return (highName[j].Len()<=1 || high_score[i]>=high_score[j]);
    }


    virtual void Save(){
        std::ofstream s;

        sort();

        tString filename(highscore_file);
        if ( tRecorder::IsPlayingBack() )
        {
            filename += ".playback";
        }

        if ( tDirectories::Var().Open ( s, filename ) )
        {
            int i=0;
            int max=high_score.Len();
            if (maxSize && max>maxSize)
                max=maxSize;
            while (i<max && highName[i].Len()>1){
                tString mess;
                mess << high_score[i];
                mess.SetPos(10, false );
                s << mess;
                save_Name(s,i);
                s << '\n';
                i++;
                //std::cout << mess;
                //save_Name(std::cout,i);
                //std::cout << '\n';
            }
        }
    }

    void checkPos(int found,const tString &name,T score){
        tOutput message;
        // find the name in the list
        bool isnew=false;

        message.SetTemplateParameter(1, name);
        message.SetTemplateParameter(2, desc);
        message.SetTemplateParameter(3, score);

        if (highName[found].Len()<=1){
            highName[found]=name;
            message << "$highscore_message_entered";
            high_score[found]=score;
            isnew=true;
        }
        else if (score>high_score[found]){
            message << "$highscore_message_improved";
            high_score[found]=score;
        }
        else
            return;

        // move him up
        int newpos=gHighscoresBase::checkPos(found);

        message.SetTemplateParameter(4, newpos + 1);

        if (newpos!=found || isnew)
            if (newpos==0)
                message << "$highscore_message_move_top";
            else
                message << "$highscore_message_move_pos";
        else
            if (newpos==0)
                message << "$highscore_message_stay_top";
            else
                message << "$highscore_message_stay_pos";

        message << "\n";

        ePlayerNetID *p=online(newpos);
        //con << message;
        if (p && ladder_highscore_output)
            sn_ConsoleOut(tString(message),p->Owner());
        //Save();
    }

    void Add( ePlayerNetID* player,T AddScore)
    {
        tASSERT( player );
        tString const & name = player->GetUserName();
        int f=Find(name,true);
        checkPos(f,name,AddScore+high_score[f]);
    }

    void Add( eTeam* team,T AddScore)
    {
        if ( team->NumHumanPlayers() > 0 )
        {
            for ( int i = team->NumPlayers() - 1 ; i>=0; --i )
            {
                ePlayerNetID* player = team->Player( i );
                if ( player->IsHuman() )
                {
                    this->Add( player, AddScore );
                }
            }
        }
    }

    void Check(const ePlayerNetID* player,T score){
        tASSERT( player );
        tString name = player->GetUserName();

        // find the name in the list
        int found=Find(name,true);
        checkPos(found,name,score);
    }

    highscores(char const * name,char const * sd,int max=0)
            :gHighscoresBase(name,sd,max){
        //		Load();
    }

    virtual ~highscores(){
        //		Save();
    }
};



static REAL ladder_min_bet=1;
static tSettingItem<REAL> ldd_mb("LADDER_MIN_BET",
                                 ladder_min_bet);

static REAL ladder_perc_bet=10;
static tSettingItem<REAL> ldd_pb("LADDER_PERCENT_BET",
                                 ladder_perc_bet);

static REAL ladder_tax=1;
static tSettingItem<REAL> ldd_tex("LADDER_TAX",
                                  ladder_tax);

static REAL ladder_lose_perc_on_load=.2;
static tSettingItem<REAL> ldd_lpl("LADDER_LOSE_PERCENT_ON_LOAD",
                                  ladder_lose_perc_on_load);

static REAL ladder_lose_min_on_load=.2;
static tSettingItem<REAL> ldd_lml("LADDER_LOSE_MIN_ON_LOAD",
                                  ladder_lose_min_on_load);

static REAL ladder_gain_extra=1;
static tSettingItem<REAL> ldd_ga("LADDER_GAIN_EXTRA",
                                 ladder_gain_extra);

static float sg_gameTimeInterval=-1;
static tSettingItem<float> sggti("LADDERLOG_GAME_TIME_INTERVAL",
                                 sg_gameTimeInterval);

static float sg_tacticalPositionInterval=5;
static tSettingItem<float> sgtpi("TACTICAL_POSITION_INTERVAL",
                                 sg_tacticalPositionInterval);

static float sg_playerGridPosInterval=1;
static tSettingItem<float> sggpi("PLAYER_GRIDPOS_INTERVAL",
                                 sg_playerGridPosInterval);

static float sg_zoneGridPosInterval=1;
static tSettingItem<float> sggzi("ZONE_GRIDPOS_INTERVAL",
                                 sg_zoneGridPosInterval);

static float sg_onlineStatsInterval=1;
static tSettingItem<float> ssgosi("ONLINE_STATS_INTERVAL",
                                  sg_onlineStatsInterval);


class ladder: public highscores<REAL>{
public:
    virtual void Load(){
        highscores<REAL>::Load();

        sort();

        int end=highName.Len();

        for(int i=highName.Len()-1;i>=0;i--){

            // make them lose some points

            REAL loss=ladder_lose_perc_on_load*high_score[i]*.01;
            if (loss<ladder_lose_min_on_load)
                loss=ladder_lose_min_on_load;
            high_score[i]-=loss;

            if (high_score[i]<0)
                end=i;
        }

        // remove the bugggers with less than 0 points
        highName.SetLen(end);
        high_score.SetLen(end);
    }

    void checkPos(int found,const tString &name,REAL score){
        tOutput message;

        message.SetTemplateParameter(1, name);
        message.SetTemplateParameter(2, desc);
        message.SetTemplateParameter(3, score);

        // find the name in the list
        bool isnew=false;
        if (highName[found].Len()<=1){
            highName[found]=name;
            message << "$ladder_message_entered";
            high_score[found]=score;
            isnew=true;
        }
        else{
            REAL diff=score-high_score[found];
            message.SetTemplateParameter(5, static_cast<float>(fabs(diff)));

            if (diff>0)
                message << "$ladder_message_gained";
            else
                message << "$ladder_message_lost";

            high_score[found]=score;
        }

        // move him up
        int newpos=gHighscoresBase::checkPos(found);

        message.SetTemplateParameter(4, newpos + 1);

        if (newpos!=found || isnew)
            if (newpos==0)
                message << "$ladder_message_move_top";
            else
                message << "$ladder_message_move_pos";
        else
            if (newpos==0)
                message << "$ladder_message_stay_top";
            else
                message << "$ladder_message_stay_pos";

        message << "\n";

        ePlayerNetID *p=online(newpos);
        // con << message;
        if (p && ladder_highscore_output){
            sn_ConsoleOut(tString(message),p->Owner());
        }

        // Save();
    }

    void Add(const tString &name,REAL AddScore){
        int found=Find(name,true);
        checkPos(found,name,AddScore+high_score[found]);
    }

    // ladder mechanics: what happens if someone wins?
    void winner( eTeam *winningTeam ){
        tASSERT( winningTeam );

        // AI won? bail out.
        if ( winningTeam->NumHumanPlayers() <= 0 )
        {
            return;
        }

        // only do something in multiplayer mode
        int i;
        int count=0;

        tArray<ePlayerNetID*> active;

        for(i=se_PlayerNetIDs.Len()-1;i>=0;i--)
        {
            ePlayerNetID* p=se_PlayerNetIDs(i);

            // only take enemies of the current winners (and the winners themselves) into the list
            if (p->IsHuman() && ( p->CurrentTeam() == winningTeam || eTeam::Enemies( winningTeam, p ) ) )
            {
                count++;
                active[active.Len()] = p;
            }
        }

        // only one active player? quit.
        if ( active.Len() <= 1 )
        {
            return;
        }

        // collect the bets
        tArray<int> nums;
        tArray<REAL> bet;

        REAL pot=0;

        for(i=active.Len()-1;i>=0;i--){

            nums[i]=Find(active(i)->GetUserName(),true);

            if (high_score[nums[i]]<0)
                high_score[nums[i]]=0;

            bet[i]=high_score[nums[i]]*ladder_perc_bet*.01;
            if (bet[i]<ladder_min_bet)
                bet[i]=ladder_min_bet;
            pot+=bet[i];
        }

        pot-=pot*ladder_tax*.01; // you have to pay to the bank :-)

        // now bet[i] tells us how much player nums[i] has betted
        // and pot is the overall bet. Add something to it, prop to
        // the winners ping+ping charity:

        // take the bet from the losers and give it to the winner
        for(i=active.Len()-1; i>=0; i--)
        {
            ePlayerNetID* player = active(i);
            if(player->CurrentTeam() == winningTeam )
            {
                REAL pc=player->ping + player->pingCharity*.001;
                if (pc<0)
                    pc=0;
                if (pc>.3) // add sensible bounds
                    pc=1;

                REAL potExtra = pc*ladder_gain_extra;

                if ( player->Object() && player->Object()->Alive() )
                {
                    potExtra *= 2.0f;
                }

                Add(player->GetUserName(), ( pot / winningTeam->NumHumanPlayers() + potExtra ) - bet[i] );
            }
            else
            {
                Add(player->GetUserName(),-bet[i]);
            }
        }
    }

    ladder(char const * name,char const * sd,int max=0)
            :highscores<REAL>(name,sd,max){
        //		Load();
    }

    virtual ~ladder(){
        //		Save();
    }
};


static highscores<int> highscore("highscores.txt","$highscore_description",100);
static highscores<int> highscore_won_rounds("won_rounds.txt",
        "$won_rounds_description");
static highscores<int> highscore_won_matches("won_matches.txt",
        "$won_matches_description");
static ladder highscore_ladder("ladder.txt",
                               "$ladder_description");

// *************************
// ***   delayed commands
// *************************

int gDelayCommand::currentID = 0;
std::map<int, gDelayCommand *> gDelayCommand::delayedCommands_;

gDelayCommand::gDelayCommand(std::string command, REAL time, REAL interval)
{
    currentID++;

    delayId_  = currentID;
    command_  = command;
    time_     = time;
    interval_ = interval;

    delayedCommands_[currentID] = this;
}

void gDelayCommand::Update()
{
    time_ += Interval();
}

void gDelayCommand::Run(REAL currentTime)
{
    if (delayedCommands_.empty()) return;

    std::map<int, gDelayCommand *>::iterator it = delayedCommands_.begin(), itNext = it;
    for (; it != delayedCommands_.end(); it=itNext)
    {
        itNext++;
        gDelayCommand *delayCmd = it->second;
        if (delayCmd && (delayCmd->Time() <= currentTime))
        {
            tCurrentAccessLevel elevator( tAccessLevel_Owner, true );

            std::stringstream st(delayCmd->Command());
            tConfItemBase::LoadAll(st); // run command if it's not too old, otherwise, just skip it ...

            if(delayCmd->Interval() > 0) delayCmd->Update();
            else delayedCommands_.erase(it);
        }
    }
}

static void sg_ClearDelayedCmd(std::istream &s)
{
    gDelayCommand::Clear();
}
static tConfItemFunc sg_ClearDelayedCmd_conf("DELAY_COMMAND_CLEAR",&sg_ClearDelayedCmd);

static void sg_RemoveDelayedCmd(std::istream &s)
{
    tString param;
    param.ReadLine(s);

    int delayCommandID = atoi(param);

    std::map<int, gDelayCommand *>::iterator it = gDelayCommand::delayedCommands_.begin();
    for (; it != gDelayCommand::delayedCommands_.end(); it++)
    {
        if (it->first == delayCommandID)
        {
            gDelayCommand::delayedCommands_.erase(delayCommandID);
            con << "Delay command removed ( " << delayCommandID << " )\n";
            break;
        }
    }
}
static tConfItemFunc sg_RemoveDelayedCmd_conf("DELAY_COMMAND_REMOVE",&sg_RemoveDelayedCmd);

static void sg_AddDelayedCmd(std::istream &s)
{
	tString params;
	params.ReadLine( s, true );

	// first parse the line to get the param : delay or interval
    // if the param start by an r then it means we have the interval
	// if the param start by a +, assume that it's a delay relative to current game time ...
	int pos       = 0;
    REAL interval = 0;
	tString delay_str = params.ExtractNonBlankSubString(pos);

	if (delay_str.SubStr(0, 1) == "r")
    {
		interval = atof(delay_str.SubStr(1));
        delay_str = params.ExtractNonBlankSubString(pos);
	}

    REAL delay = atof(delay_str);

    if (delay_str.SubStr(0, 1) == "+")
    {
		REAL gt = se_GameTime();
		delay += gt;
	}

    // this will make sure it using the command if  start time has passed
    if ((interval > 0) && (se_GameTime() > delay))
    {
        REAL ogt = se_GameTime() - delay;
        int disposition = (ogt/interval)+1;
        delay = disposition*interval+delay;
    }

    tString cmd_name;
    cmd_name= params.ExtractNonBlankSubString(pos);
	std::stringstream cmd_str;
	cmd_str << cmd_name <<"  " << params.SubStr(pos+1);
	if (cmd_str.str().length() == 0) return;

    int cLevel = tConfItemBase::AccessLevel(cmd_str);

	// add extracted command
    if (tCurrentAccessLevel::GetAccessLevel() <= cLevel)
    {
        new gDelayCommand(cmd_str.str(), delay, interval);

        tOutput msg;
        msg.SetTemplateParameter(1, cmd_str.str().c_str());
        msg.SetTemplateParameter(2, delay);
        msg.SetTemplateParameter(3, interval);
        msg << "$delay_command_add";
        sn_ConsoleOut(msg, 0);
    }
    else
    {
        tToUpper( cmd_name );
        con << tOutput( "$access_level_error",
                    cmd_name,
                    tCurrentAccessLevel::GetName( static_cast< tAccessLevel >(cLevel) ),
                    tCurrentAccessLevel::GetName( tCurrentAccessLevel::GetAccessLevel() )
                    );
    }
	//con << "DELAY_COMMAND " << delay << " "<< interval<<" &" << cmd_str.str() << "&\n";
}

static tConfItemFunc sg_AddDelayedCmd_conf("DELAY_COMMAND",&sg_AddDelayedCmd);
static tAccessLevelSetter sg_AddDelayedCmdConfLevel( sg_AddDelayedCmd_conf, tAccessLevel_Owner );

// *****************************
// ***   end delayed commands
// *****************************

#define PREPARE_TIME 4

static bool just_connected=true;
static bool sg_singlePlayer=0;
static int winner=0;
static int absolute_winner=0;
static REAL lastTime_gameloop=0;
static REAL lastTimeTimestep=0;

static int wishWinner = 0;
static char const * wishWinnerMessage = "";

void sg_DeclareWinner( eTeam* team, char const * message )
{
    if ( team && !winner && !wishWinner )
    {
        wishWinner = team->TeamID() + 1;
        wishWinnerMessage = message;
    }
}

void sg_DeclareWinner( eTeam* team )
{
    if ( team && !winner && !wishWinner )
    {
        wishWinner = team->TeamID() + 1;
    }
}

void check_hs(){
    if (sg_singlePlayer)
        if(se_PlayerNetIDs.Len()>0 && se_PlayerNetIDs(0)->IsHuman())
            highscore.Check(se_PlayerNetIDs(0),se_PlayerNetIDs(0)->Score());
}


static tCONTROLLED_PTR(gGame) sg_currentGame;

void sg_OutputOnlinePlayers()
{
    //! Send to /var/online_players.txt
    std::ofstream o;
    if (tDirectories::Var().Open(o, "online_players.txt"))
    {
        if (se_PlayerNetIDs.Len() > 0)
        {
            o << (sg_currentGame?mapfile:tString("NO_MAP")) << "\n";
            for(int pID = 0; pID < se_PlayerNetIDs.Len(); pID++)
            {
                ePlayerNetID *p = se_PlayerNetIDs[pID];
                if (p)
                {
                    o << p->GetUserName() << " ";
                    if (p->Object() && p->Object()->Alive())
                    {
                        o << "1 ";
                    }
                    else
                    {
                        o << "0 ";
                    }
                    o << (p->ping * 1000) << " ";
                    o << p->Score() << " ";
                    o << p->GetAccessLevel() << " ";
                    o << p->GetName() << "\n";
                }
            }
        }
        else o << "Nobody Online.\n";
    }
    o.close();
}

/*
static gCycle *Cycle(int id){
  eGameObject *object=NULL;
  for(int i=se_PlayerNetIDs.Len()-1;i>=0;i--)
    if (se_PlayerNetIDs[i]->pID==id && se_PlayerNetIDs[i]->Object())
      object=se_PlayerNetIDs[i]->Object();

  return dynamic_cast<gCycle *>(object);
}
*/

#ifdef POWERPAK_DEB
#include "PowerPak/poweruInput.h"
#include "PowerPak/joystick.h"
#endif

#include "rRender.h"

gArena Arena;



static bool gridExist = false;

void exit_game_grid(eGrid *grid){
    eSoundLocker soundLocker;

    grid->Clear();

    gridExist = false;
}

extern std::vector<ePolyLine> se_unsplittedRimWalls;

void exit_game_objects(eGrid *grid){
    sr_con.fullscreen=true;

    su_prefetchInput=false;

    eSoundLocker soundLocker;

    int i;
    for(i=ePlayer::Num()-1;i>=0;i--){
        if (ePlayer::PlayerConfig(i))
            tDESTROY(ePlayer::PlayerConfig(i)->cam);
    }

    eGameObject::DeleteAll(grid);

    if (sn_GetNetState()!=nCLIENT)
        for(int i=se_PlayerNetIDs.Len()-1;i>=0;i--)
            if(se_PlayerNetIDs(i))
                se_PlayerNetIDs(i)->ClearObject();

    gNetPlayerWall::Clear();

	se_unsplittedRimWalls.clear();

	gWinZoneHack::SetWinnerPlayer(false);

    exit_game_grid(grid);
}

/*REAL exponent(int i)
{
    int abs = i;
    if ( abs < 0 )
        abs = -abs;

    REAL ret = 1;
    REAL fac = sqrtf(2);

    while (abs > 0)
    {
        if ( 1 == (abs & 1) )
            ret *= fac;

        fac *= fac;
        abs >>= 1;
    }

    if (i < 0)
        ret = 1/ret;

    return ret;
}*/

REAL exponent(REAL i)
{
	return pow(2,(i/2));
}

extern REAL max_player_speed;
extern bool sg_axesIndicator;

void init_game_grid(eGrid *grid, gParser *aParser){
    se_ResetGameTimer();
    se_PauseGameTimer(true, eTIMER_PAUSE_GAME);

    gridExist = true;

    eSoundLocker soundLocker;

#ifndef DEDICATED
    if (sr_glOut){
        sr_ResetRenderState();

        // rSysDep::ClearGL();

        // glViewport (0, 0, static_cast<GLsizei>(sr_screenWidth), static_cast<GLsizei>(sr_screenHeight));

        // rSysDep::SwapGL();
    }
    max_player_speed = 0.0;
#endif

    /*
      if(!speedup)
      SDL_Delay(1000);
    */

    {
        // let settings in the map file be executed with the rights of the person
        // who set the map
        tCurrentAccessLevel level( conf_mapfile.GetSetting().GetSetLevel(), true );

        // and disallow CASACL and script spawning just in case
        tCasaclPreventer preventer;

        Arena.PrepareGrid(grid, aParser);
    }

    absolute_winner=winner=wishWinner=0;
}

int sg_NumHumans()
{
    int humans = 0;
    for (int i = se_PlayerNetIDs.Len()-1; i>=0; i--)
    {
        ePlayerNetID* p = se_PlayerNetIDs(i);
        if (p->IsHuman() && p->IsActive() && ( bool(p->CurrentTeam()) || bool(p->NextTeam()) ) )
            humans++;
    }

    return humans;
}

int sg_NumUsers()
{
    // return se_PlayerNetIDs.Len() ;
#ifdef DEDICATED
    return sn_NumUsers();
#else
    return sn_NumUsers() + 1;
#endif
}

static void sg_copySettings()
{
    eTeam::minTeams					= sg_currentSettings->minTeams;
    eTeam::maxTeams					= sg_currentSettings->maxTeams;
    eTeam::maxPlayers				= (sg_currentSettings->maxPlayersPerTeam)? sg_currentSettings->maxPlayersPerTeam : 1;
    eTeam::minPlayers				= sg_currentSettings->minPlayersPerTeam;
    eTeam::maxImbalance			 	= sg_currentSettings->maxTeamImbalance;
    eTeam::balanceWithAIs			= sg_currentSettings->balanceTeamsWithAIs;
    eTeam::enforceRulesOnQuit		= sg_currentSettings->enforceTeamRulesOnQuit;

    gCycle::SetWallsStayUpDelay	( sg_currentSettings->wallsStayUpDelay 	);
    gCycle::SetWallsLength		( sg_currentSettings->wallsLength	  	);
    gCycle::SetExplosionRadius	( sg_currentSettings->explosionRadius 	);
    gCycle::SetSpeedMultiplier	( exponent( sg_currentSettings->speedFactor ) );
    gArena::SetSizeMultiplier 	( exponent( sg_currentSettings->sizeFactor ) );
}

static bool gamestateWaitEnabled=true;
static tSettingItem<bool> gamestateWaitEnabledConf("GAME_WAIT_PLAYERS_ENABLED", gamestateWaitEnabled);

static int gameSinglePlayerHumans=1;
static tSettingItem<int> gameSinglePlayerHumansConf("GAME_SP_HUMANS", gameSinglePlayerHumans);

static void sg_endChallenge();
void update_settings( bool const * goon )
{
    if (sn_GetNetState()!=nCLIENT)
    {
#ifdef DEDICATED
        // wait for players to join
        if(gamestateWaitEnabled)
        {
            bool restarted = false;

            REAL timeout = tSysTimeFloat() + 3.0f;
            while ( sg_NumHumans() <= 0 && sg_NumUsers() > 0 && ( !goon || *goon ) && uMenu::quickexit == uMenu::QuickExit_Off )
            {
                if(!gamestateWaitEnabled) break;
                
                if ( !restarted && bool(sg_currentGame) )
                {
                    sg_currentGame->StartNewMatch();
                    if (eTeam::ongoingChallenge) sg_endChallenge();
                    restarted = true;
                }

                if ( tSysTimeFloat() > timeout )
                {
                    tOutput o("$gamestate_wait_players");
                    sn_CenterMessage(o);

                    tOutput o2("$gamestate_wait_players_con");
                    sn_ConsoleOut(o2);

                    timeout = tSysTimeFloat() + 10.0f;

                    sg_OutputOnlinePlayers();
                }

                // do tasks
                st_DoToDo();
                nAuthentication::OnBreak();

                // kick spectators and chatbots
                nMachine::KickSpectators();
                ePlayerNetID::RemoveChatbots();

                // wait for network messages
                sn_BasicNetworkSystem.Select( 0.1f );
                gGame::NetSyncIdle();

                // Rename players
                ePlayerNetID::Update();

                // handle console input
                sr_Read_stdin();
            }
        }

        if ( sg_NumUsers() <= 0 && bool( sg_currentGame ) )
        {
            sg_currentGame->NoLongerGoOn();
        }

        // count the active players
        int humans = sg_NumHumans();

        bool newsg_singlePlayer = (humans<=gameSinglePlayerHumans);
#else
        bool newsg_singlePlayer = (sn_GetNetState() == nSTANDALONE);
#endif
        if (sg_singlePlayer != newsg_singlePlayer && bool( sg_currentGame ) )
        {
            sg_currentGame->StartNewMatch();
        }
        sg_singlePlayer=newsg_singlePlayer;

        if (sg_singlePlayer)
            sg_currentSettings = &singlePlayer;
        else
            sg_currentSettings = &multiPlayer;

        sg_copySettings();
    }

    sg_OutputOnlinePlayers();

    // update team properties
    for (int i = eTeam::teams.Len() - 1; i>=0; --i)
        eTeam::teams(i)->UpdateProperties();
}

static bool sg_spawnEnabled = true;
static tSettingItem<bool> sg_spawnEnabledConf( "SPAWN_ENABLED", sg_spawnEnabled);

static int sg_spawnPointGroupSize=0;
static tSettingItem< int > sg_spawnPointGroupSizeConf( "SPAWN_POINT_GROUP_SIZE", sg_spawnPointGroupSize );

// 0 loser first 1 winners first
static int sg_spawnWinnersFirst = 0;
static tSettingItem<int> sg_spawnWinnersFirstConf( "SPAWN_WINNERS_FIRST", sg_spawnWinnersFirst);

static int sg_spawnAlternate = 0;
static tSettingItem<int> sg_spawnAlternateConf( "SPAWN_ALTERNATE", sg_spawnAlternate);

static eLadderLogWriter sg_spawnPositionTeamWriter("SPAWN_POSITION_TEAM", true);

void init_game_objects(eGrid *grid){
    eSoundLocker soundLocker;

    /*
      static REAL r[MAX_PLAYERS]={1,.2,.2,1};
      static REAL g[MAX_PLAYERS]={.2,1,.2,1};
      static REAL b[MAX_PLAYERS]={.2,.2,1,.2};
    */

    if (sn_GetNetState()!=nCLIENT)
    {
        // update team settings
        gAIPlayer::SetNumberOfAIs(sg_currentSettings->numAIs,
                                  sg_currentSettings->minPlayers,
                                  sg_currentSettings->AI_IQ);

        int spawnPointsUsed = 0;

        if( sg_spawnAlternate == 1 )
        {
            eTeam::SortByPosition();
        }

        for(int t=eTeam::teams.Len()-1;t>=0;t--)
        {
            int z;
            if (sg_spawnWinnersFirst == 1 || sg_spawnAlternate == 1){
                z =(-1*t)+ eTeam::teams.Len()-1;
            }
            else
            {
                z =t;
            }
            eTeam *team = eTeam::teams(z);

            if ( sg_spawnAlternate == 1 ) //switch position for next round
            {
                if ( (team->GetPosition() < 0) || (team->GetPosition() > eTeam::teams.Len()-1) ) //first spawn for this team
                {
                    team->SetPosition(z);
                }
                sg_spawnPositionTeamWriter << ePlayerNetID::FilterName( team->Name() );
                sg_spawnPositionTeamWriter << team->GetPosition();
                sg_spawnPositionTeamWriter.write();
                team->SetPosition(((z+1)>(eTeam::teams.Len()-1))?0:(z+1)); //next round
            }


            // reset team color of fresh teams
            if ( team->RoundsPlayed() == 0 )
            {
                team->NameTeamAfterColor( false );
            }

            // update team name

            team->Update();

            // increase round counter
            team->PlayRound();

            gSpawnPoint *spawn = Arena.LeastDangerousSpawnPoint();
            team->SetSpawnPoint(spawn);
            spawnPointsUsed++;

            // if the spawn points are grouped, make sure the last player is not in a group of his
            // own by skipping one spawnpoint
            if ( ( eTeam::teams(0)->IsHuman() || eTeam::teams(0)->NumPlayers() == 1 ) && sg_spawnPointGroupSize > 2 && ( spawnPointsUsed % sg_spawnPointGroupSize == sg_spawnPointGroupSize - 1 ) )
            {
                // the next spawn point is the last of this group. Skip it if
                // either only two players are left (and the one would need to play alone)
                // or we can fill the remaining groups well with one player short.
                if ( z == 2 || ( ( z % ( sg_spawnPointGroupSize - 1 ) ) == 0 && z < ( sg_spawnPointGroupSize - 1 ) * ( sg_spawnPointGroupSize - 1 ) ) )
                {
                    eCoord pos, dir;
                    spawn->Spawn( pos, dir );
                    spawn = Arena.LeastDangerousSpawnPoint();
                    spawnPointsUsed++;
                }
            }

            int numPlayers = team->NumPlayers();
            for (int p = 0; p<numPlayers; ++p)
            {
                ePlayerNetID *pni=team->Player( p );

                if ( !team->IsHuman() )
                {
                    spawn = Arena.LeastDangerousSpawnPoint();
                    spawnPointsUsed++;
                }

                //			bool isHuman = pni->IsHuman();

                // don't give inactive players a cycle
                if (!pni->IsActive())
                    continue;

                eCoord pos,dir;
                gCycle *cycle=NULL;
                if( sg_spawnEnabled && sn_GetNetState() != nCLIENT )
                {
#ifdef DEBUG
                    //                std::cout << "spawning player " << pni->name << '\n';
#endif
                    spawn->Spawn(pos,dir);
                    pni->Greet();
                    cycle = new gCycle(grid, pos, dir, pni);
                    pni->ControlObject(cycle);
                    nNetObject::SyncAll();
                }
                //    int i=se_PlayerNetIDs(p)->pID;

                // se_ResetGameTimer();
                // se_PauseGameTimer(true);
            }
        }

        eTeam::SortByScore(); //sort again by score, so new players will join the losing team.

#ifdef ALLOW_NO_TEAM
        for(int p=se_PlayerNetIDs.Len()-1;p>=0;p--){
            ePlayerNetID *pni=se_PlayerNetIDs(p);

            gSpawnPoint *spawn=Arena.LeastDangerousSpawnPoint();

            if ( NULL == pni->CurrentTeam() )
            {
#ifdef KRAWALL_SERVER
                // don't allow unknown players to play
                if (!pni->IsAuth())
                    continue;
#endif

                // don't give inactive players a cycle
                if (!pni->IsActive())
                    continue;

                eCoord pos,dir;
                gCycle *cycle=NULL;
                if (sn_GetNetState()!=nCLIENT){
#ifdef DEBUG
                    //con << "spawning player " << se_PlayerNetIDs[p]->name << '\n';
#endif
                    st_Breakpoint();

                    spawn->Spawn(pos,dir);
                    pni->Greet();
                    cycle = new gCycle(grid, pos, dir, pni, 0);
                    pni->ControlObject(cycle);
                    nNetObject::SyncAll();
                }
                //    int i=se_PlayerNetIDs(p)->pID;

                // se_ResetGameTimer();
                // se_PauseGameTimer(true);
            }
        }
#endif
    }

    /*
    for(int p=se_PlayerNetIDs.Len()-1;p>=0;p--){
    	ePlayerNetID *pni=se_PlayerNetIDs(p);

    	bool isHuman = pni->IsHuman();

    #ifdef KRAWALL_SERVER
    	// don't allow unknown players to play
    	if (!pni->IsAuth())
    		continue;
    #endif

    	// don't give inactive players a cycle
    	if (!pni->IsActive())
    		continue;

    	eCoord pos,dir;
    	gCycle *cycle=NULL;
    	if (sn_GetNetState()!=nCLIENT){
    #ifdef DEBUG
    		//con << "spawning player " << se_PlayerNetIDs[p]->name << '\n';
    #endif
    		spawn->Spawn(pos,dir);
    		pni->Greet();
    		cycle = new gCycle(grid, pos, dir, pni, 0);
    		pni->ControlObject(cycle);
    		nNetObject::SyncAll();
    	}
    	//    int i=se_PlayerNetIDs(p)->pID;

    	se_ResetGameTimer();
    	se_PauseGameTimer(true);

    	if (sg_currentSettings->gameType==gHUMAN_VS_AI){
    		//      if (Cycle(p))
    		//	Cycle(p)->team=1;
    		if (cycle)
    		{
    			spawn=Arena.LeastDangerousSpawnPoint();
    			if (isHuman)
    				cycle->team=2;
    			else
    			{
    				cycle->team=1;
    			}
    		}
    	}
    	else{
    #ifdef DEBUG
    		//con << "new eSpawnPoint.\n";
    #endif
    		if (cycle)
    		{
    			spawn=Arena.LeastDangerousSpawnPoint();
    			if (isHuman)
    				cycle->team=p + 2;
    			else
    				cycle->team=1;
    		}
    		//      if (Cycle(p))
    		//	Cycle(p)->team=p+1;
    	}
    }
    */

    //	spawn=Arena.LeastDangerousSpawnPoint();

    /*
    static REAL rgb[MAXAI][3]={
      {1,1,.2},
      {1,.2,1},
      {.2,1,1},
      {1,.6,.2},
      {.2,1,.6},
      {.6,.2,1},
      {1,.2,.6},
      {.6,1,.2},
      {1,1,1},
      {.2,.2,.2}
    };
    */


    rITexture::LoadAll();
    // se_ResetGameTimer();
    // se_PauseGameTimer(true);

    su_prefetchInput=true;

    lastTime_gameloop=lastTimeTimestep=0;

    // reset scores, all players that are spawned need to get ladder points
    ePlayerNetID::ResetScoreDifferences();
}

void init_game_camera(eGrid *grid){
#ifndef DEDICATED
    for(int i=ePlayer::Num()-1;i>=0;i--)
        if (ePlayer::PlayerIsInGame(i)){
            ePlayerNetID *p=ePlayer::PlayerConfig(i)->netPlayer;

            if ( sg_currentSettings->finishType == gFINISH_EXPRESS && ( sn_GetNetState() != nCLIENT ) )
                se_ResetGameTimer( -PREPARE_TIME/5 - sg_extraRoundTime );
            else
                se_ResetGameTimer( -PREPARE_TIME - sg_extraRoundTime );

            // se_PauseGameTimer(true);

            ePlayer::PlayerConfig(i)->cam=new gCamera(grid,
                                          ePlayer::PlayerViewport(i),
                                          p,
                                          ePlayer::PlayerConfig(i),
                                          CAMERA_SMART);

            lastTime_gameloop=lastTimeTimestep=0;
        }
#else
    se_ResetGameTimer( -PREPARE_TIME - sg_extraRoundTime );
    se_PauseGameTimer(false, eTIMER_PAUSE_GAME);
#endif
    /*
      for(int p=se_PlayerNetIDs.Len()-1;p>=0;p--){
      int i=se_PlayerNetIDs(p)->pID;

      se_ResetGameTimer(-PREPARE_TIME);
      se_PauseGameTimer(true);

      if (i>=0)
         playerConfig[i]->cam=new eCamera(PlayerViewport(i),
      se_PlayerNetIDs(p),CAMERA_SMART);
      }

    */
}

bool think=1;

#ifdef DEDICATED
static int sg_dedicatedFPS = 40;
static tSettingItem<int> sg_dedicatedFPSConf( "DEDICATED_FPS", sg_dedicatedFPS );

static REAL sg_dedicatedFPSIdleFactor = 2.0;
static tSettingItem<REAL> sg_dedicatedFPSMinstepConf( "DEDICATED_FPS_IDLE_FACTOR", sg_dedicatedFPSIdleFactor );
#endif

void s_Timestep(eGrid *grid, REAL time,bool cam){
    {
        gStage stage( sg_STAGE( CopyGrid ) );
        gNetPlayerWall::s_CopyIntoGrid();
    }
    gStage lockStage( sg_STAGE( AudioLock ) );
    eSoundLocker locker;
    gStage stepStage( sg_STAGE( Sim ) );
    REAL minstep = 0;
#ifdef DEDICATED
    minstep = 0.9/sg_dedicatedFPS;

    // the low possible simulation frequency, together with lazy timesteps, produces
    // this much possible extra time difference between gameobjects
    eGameObject::SetMaxLazyLag( ( 1 + sg_dedicatedFPSIdleFactor )/( sg_dedicatedFPSIdleFactor * sg_dedicatedFPS ) );
#endif
    eGameObject::s_Timestep(grid, time, minstep );

    if (cam)
    {
        gStage stage( sg_STAGE( SimCameras ) );
        eCamera::s_Timestep(grid, time);
    }

    lastTimeTimestep=time;
}

#ifndef DEDICATED
void RenderAllViewports(eGrid *grid){
    rViewportConfiguration *conf=rViewportConfiguration::CurrentViewportConfiguration();

    if(sr_glOut){
        sr_ResetRenderState();

        // From here on the frame shows the arena: names, scores, console and
        // HUD are written straight on it, in ink where it is the pale one.
        if ( sr_cleanArena )
            sr_CleanArenaDrawn();
        else
            sr_cleanInk = false;

        // enable distance based fog
        /*
        glFogi( GL_FOG_MODE, GL_EXP );
        glFogf( GL_FOG_DENSITY, .01/gArena::SizeMultiplier() );
        GLfloat black[3]={0,0,0};
        glFogfv( GL_FOG_COLOR, black );
        glEnable( GL_FOG );
        */

        const tList<eCamera>& cameras = grid->Cameras();

        for(int i=cameras.Len()-1;i>=0;i--){
            int p=sr_viewportBelongsToPlayer[i];
            conf->Select(i);
            rViewport *act=conf->Port(i);
            if (act && ePlayer::PlayerConfig(p))
                ePlayer::PlayerConfig(p)->Render();
            else con << "hey! viewport " << i << " does not exist!\n";
        }

        // glDisable( GL_FOG );
    }

    // render the console and scores so it appears behind the global HUD
    gStage stage( sg_STAGE( Hud ) );
    eRclScoreboard::SetContext( sg_rclScoreboardServer, mapfile );
    ePlayerNetID::DisplayScores();

    // Over the pale arena the console is written in ink. Under a menu that
    // would be lost in the layers that hold the arena back; the menu's
    // background writes the console onto them instead.
    if( sr_con.autoDisplayAtSwap && !( sr_cleanInk && uMenu::MenuActive() ) )
    {
        sr_con.Render();
    }

#ifdef POWERPAK_DEB
    if (pp_out){
        eGameObject::PPDisplayAll();
        PD_ShowDoubleBuffer();
    }
#endif
}
#endif


void Render(eGrid *grid, REAL time, bool swap=true){
#ifdef DEBUG
    //  eFace::UpdateVisAll(10);
#endif
    //  se_debugExt=0;

#ifndef DEDICATED
    if (sr_glOut){
        static bool lastMoviePack=sg_MoviePack();
        if(lastMoviePack!=sg_MoviePack())
        {
            lastMoviePack=sg_MoviePack();
            rDisplayList::ClearAll();
        }

        RenderAllViewports(grid);

        sr_ResetRenderState(true);
        {
            gStage stage( sg_STAGE( Hud ) );
            gLogo::Display();
        }

        if (swap){
            rSysDep::SwapGL();
            rSysDep::ClearGL();
        }
    }
    else
    {
        if ( swap )
            rSysDep::SwapGL();

        tDelay( sn_defaultDelay );
    }
#endif
}

#ifdef DEDICATED
static void cp(){
    std::ofstream s;

    if ( tDirectories::Var().Open(s, "players.txt") ){
        if (se_PlayerNetIDs.Len()>0)
            s << tColoredString::RemoveColors(ePlayerNetID::Ranking( -1, false ));
        else{
            tOutput o;

            int count=0;
            for(int i=MAXCLIENTS;i>0;i--)
                if (sn_Connections[i].socket)
                    count++;
            if (count==0)
                o << "$online_activity_nobody";
            else if (count==1)
                o << "$online_activity_onespec";
            else
            {
                o.SetTemplateParameter(1, count);
                o << "$online_activity_manyspec";
            }
            o << "\n";
            s << o;
        }
    }
}
#endif

static eLadderLogWriter sg_gameEndWriter("GAME_END", true);

static void own_game( nNetState enter_state ){
    tNEW(gGame);
    se_MakeGameTimer();
    max_player_speed = 0.0;
    sg_EnterGame( enter_state );

    // write scores one last time
    ePlayerNetID::LogScoreDifferences();
    ePlayerNetID::UpdateSuspensions();
    ePlayerNetID::UpdateShuffleSpamTesters();
    sg_gameEndWriter << st_GetCurrentTime("%Y-%m-%d %H:%M:%S %Z");
    sg_gameEndWriter.write();

    sg_currentGame=NULL;
    se_KillGameTimer();

    sg_OutputOnlinePlayers();
}

void sg_SinglePlayerGame(){
    sn_SetNetState(nSTANDALONE);

    update_settings();
    ePlayerNetID::CompleteRebuild();

    own_game( nSTANDALONE );
}

void sg_HostGame(){
    {
        // create a game to check map once
        tJUST_CONTROLLED_PTR< gGame > game = tNEW(gGame);
        game->Verify();
    }

    if (sg_TalkToMaster)
    {
        nServerInfo::TellMasterAboutMe( gServerBrowser::CurrentMaster() );
    }

    sn_SetNetState(nSERVER);

    update_settings();
    ePlayerNetID::CompleteRebuild();

    tAdvanceFrame();

    //#ifndef DEBUG
#ifdef DEDICATED
    static double startTime=tSysTimeFloat();

    if ( sg_NumUsers() == 0)
    {
        cp();
        con << tOutput("$online_activity_napping") << "\n";
        sg_Timestamp();

        if (sg_defaultMapFileOnEmpty && sg_defaultMapFile != "")
            mapfile = sg_defaultMapFile;

        int counter = -1;

        int numPlayers = 0;

        while(numPlayers == 0 &&
                (ded_idle <= 0.0f || tSysTimeFloat()<startTime + ded_idle * 3600 ) && !uMenu::quickexit ){
            sr_Read_stdin();
            st_DoToDo();
            gGame::NetSyncIdle();

            sn_BasicNetworkSystem.Select( 1.0f );

            // std::cout the players who are logged in:
            numPlayers = sg_NumUsers();
            /*
            			for (int i = se_PlayerNetIDs.Len()-1; i>=0; i--)
            				if (se_PlayerNetIDs(i)->IsAuth())
            					numPlayers++;
            */

            if (counter <= 0)
            {
                // restart network, just in case we lost the input socket
                sn_BasicNetworkSystem.AccessListener().Listen(false);
                sn_BasicNetworkSystem.AccessListener().Listen(true);
                counter = 50;
            }
        }

        if (sg_NumUsers() <= 0 && ded_idle > 0.0f &&
                tSysTimeFloat()>= startTime + ded_idle * 3600 )
        {
            sg_Timestamp();
            con << "Server exiting due to DEDICATED_IDLE after " << (tSysTimeFloat() - startTime)/3600 << " hours.\n";
            uMenu::quickexit = uMenu::QuickExit_Total;
        }
    }
    cp();

    sg_OutputOnlinePlayers();

    if (!uMenu::quickexit)
#endif
    //#endif
    own_game( nSERVER );

    sn_SetNetState(nSTANDALONE);

    // close listening sockets
    sn_BasicNetworkSystem.AccessListener().Listen(false);
}

static tString sg_roundCenterMessage("");
static tConfItemLine sn_roundCM_ci("ROUND_CENTER_MESSAGE",sg_roundCenterMessage);

static tString sg_roundConsoleMessage("");
static tConfItemLine sn_roundCcM1_ci("ROUND_CONSOLE_MESSAGE", sg_roundConsoleMessage);



static bool sg_RequestedDisconnection = false;

static bool sg_NetworkError( const tOutput& title, const tOutput& message, REAL timeout )
{
    tOutput message2 ( message );

    if ( sn_DenyReason.Len() > 2 )
    {
        message2.AddLiteral("\n\n");
        message2.AddLocale("network_kill_preface");
        message2.AddLiteral("\n");
        message2.AddLiteral(sn_DenyReason);
    }

    nServerInfoBase * redirect = sn_PeekRedirectTo();
    if ( redirect )
    {
        message2.Append( tOutput( "$network_redirect", redirect->GetConnectionName(), (int)redirect->GetPort() ) );
    }

#ifndef DEDICATED
    con << message2 << "\n\n";
#endif

    return tConsole::Message( title, message2, timeout );
}

// revert settings to defaults in the current scope
class gSettingsReverter
{
public:
    gSettingsReverter()
    {
        // restore default configuration of network settings, saving your settings
        nConfItemBase::s_SaveValues();
        nConfItemBase::s_RevertToDefaults();
    }

    ~gSettingsReverter()
    {
        // restore saved values
        nConfItemBase::s_RevertToSavedValues();
    }
};

// receive network data
void sg_Receive()
{
    sn_Receive();
    if ( sn_GetNetState() == nSERVER )
    {
        // servers should ignore data sent to the control socket. It probably would be better
        // to close the socket altogether, but that opens another can of worms.
        sn_DiscardFromControlSocket();
    }
}

static void sg_StopQuickExit()
{
    st_DoToDo();

    // stop quick exit to game level
    if ( uMenu::quickexit == uMenu::QuickExit_Game )
    {
        uMenu::quickexit = uMenu::QuickExit_Off;
    }
}

// *******************************************************************************
// *
// *	round lag log
// *
// *******************************************************************************
//! What the connection did during each online round, so that a laggy round can
//! be called out with numbers. A line per round goes to var/rcl-lag.log; a round
//! that lagged gets a line on the console; /lag in chat says the line of the
//! round being played, or of the last one, to the server (ePlayerNetID::Chat,
//! through se_rclLagSay). Only the time a local player is
//! alive counts: that is when lag costs something, and it is when the server
//! talks to us often enough for its silence to mean anything.
// *******************************************************************************

#ifndef DEDICATED
static bool sg_rclLagLog = true;
static tSettingItem< bool > sg_rclLagLogConf( "RCL_LAG_LOG", sg_rclLagLog );

static const REAL sg_rclLagFreeze = .3f;   //!< the server silent for at least this long is a freeze
static const REAL sg_rclLagSpike  = .1f;   //!< a message acknowledged this much later than the round's ping is a spike
static const REAL sg_rclLagLate   = .25f;  //!< a cycle's sync this much older than its best is late
static const REAL sg_rclLagHitch  = .1f;   //!< a frame of our own this long is this machine, not the line
static const REAL sg_rclLagLeast  = 1;     //!< seconds of play it takes to say anything about a round
static const long sg_rclLagLogMax = 512*1024; //!< the log starts over at this size; the one before is kept

// *******************************************************************************
// *
// *	round timeline
// *
// *******************************************************************************
//! What happened during an online round, moment by moment, so a death can be
//! put down to the line, to this machine or to the player afterwards ("was it
//! lag or me"). gRclLagLog drives it, under the same conditions as its line a
//! round (online, a local player alive, not playing a recording back). One
//! JSON Lines file a round in var/rcl-rounds: a header; a sample every 50 ms
//! (ping, the longest an acknowledgement was waited for, the server's silence,
//! our frame, rubber, speed); events (turns sent and confirmed, corrections of
//! our position, other cycles' late syncs, freezes, long frames, rubber used,
//! death); at the end what the round came to, with a verdict for a death:
//! "line" (the server silent over 250 ms in the second before, or our last
//! turn unconfirmed), "pc" (a long frame of ours in the last half second) or
//! "clean". Write only: nothing in it goes back into the game. Kept in a
//! buffer and written every few seconds and at the round's end. The folder is
//! kept under 50 MB and to 30 days. round_timeline.py draws a file.
// *******************************************************************************

static const REAL   sg_rclTimelineStep  = .05f;         //!< seconds between samples
static const double sg_rclTimelineWrite = 3;            //!< seconds between writes
static const REAL   sg_rclTimelineMoved = .05f;         //!< corrections of our position from this far are told
static const double sg_rclTimelineMost  = 50.*1024*1024; //!< the folder's limit, bytes
static const double sg_rclTimelineDays  = 30;           //!< and the age its files are kept to

// The round timeline's and the lag log's files are written on a thread of
// their own. In the game's own frame, opening a file (a new one above all,
// which the virus scanner reads first) and tidying the folder took up to 7 ms
// (2026-10-25), and the round's first write fell on its first frame after
// Go. The same is written to the same files in the same order; only not in
// a frame. Where no thread can be had, it is done at once, as before.
class gRclFileThread
{
public:
    gRclFileThread(): mutex_( NULL ), cond_( NULL ), thread_( NULL ), stop_( false ), failed_( false ){}
    ~gRclFileThread(){ Finish(); }

    void Post( std::function< void() > const & job )
    {
        if ( !Start() )
        {
            job();
            return;
        }
        SDL_mutexP( mutex_ );
        jobs_.push_back( job );
        SDL_CondSignal( cond_ );
        SDL_mutexV( mutex_ );
    }

    //! everything posted done, the thread gone (it comes again when needed)
    void Finish()
    {
        if ( !thread_ )
            return;
        SDL_mutexP( mutex_ );
        stop_ = true;
        SDL_CondSignal( cond_ );
        SDL_mutexV( mutex_ );
        SDL_WaitThread( thread_, NULL );
        thread_ = NULL;
        stop_ = false;
    }

private:
    bool Start()
    {
        if ( thread_ )
            return true;
        if ( failed_ )
            return false;
        if ( !mutex_ )
            mutex_ = SDL_CreateMutex();
        if ( !cond_ )
            cond_ = SDL_CreateCond();
        if ( mutex_ && cond_ )
            thread_ = SDL_CreateThread( &gRclFileThread::Main, this );
        failed_ = !thread_;
        return !failed_;
    }

    static int Main( void * self )
    {
        gRclFileThread & files = *static_cast< gRclFileThread * >( self );
        for ( ;; )
        {
            SDL_mutexP( files.mutex_ );
            while ( files.jobs_.empty() && !files.stop_ )
                SDL_CondWait( files.cond_, files.mutex_ );
            if ( files.jobs_.empty() )
            {
                SDL_mutexV( files.mutex_ );
                return 0;
            }
            std::function< void() > const job = files.jobs_.front();
            files.jobs_.pop_front();
            SDL_mutexV( files.mutex_ );
            job();
        }
    }

    SDL_mutex * mutex_;
    SDL_cond * cond_;
    SDL_Thread * thread_;
    bool stop_, failed_;
    std::deque< std::function< void() > > jobs_;
};

static gRclFileThread sg_rclFiles;

class gRclTimeline
{
public:
    gRclTimeline(): open_( false ){}

    bool Open() const { return open_; }

    //! a round begins: its file is named, the folder kept to its limits
    void Begin( tString const & server, int round )
    {
        open_ = false;
        if ( tRecorder::IsPlayingBack() )
            return;

        // Date and time, the server's name cleaned for a file name, the round.
        // The name is the one the server gives itself when it was joined from
        // a list, without its colour codes; joined by address, the address.
        tString const plain = tColoredString::RemoveColors( server );
        std::string clean;
        for ( char const * c = plain; c && *c && clean.size() < 40; ++c )
        {
            unsigned char const ch = static_cast< unsigned char >( *c );
            if ( isalnum( ch ) )
                clean += char( tolower( ch ) );
            else if ( !clean.empty() && clean[ clean.size() - 1 ] != '-' )
                clean += '-';
        }
        while ( !clean.empty() && clean[ clean.size() - 1 ] == '-' )
            clean.erase( clean.size() - 1 );
        if ( clean.empty() )
            clean = "server";
        char name[ 200 ];
        snprintf( name, sizeof( name ), "rcl-rounds/%s-%s-r%d.jsonl",
                  static_cast< char const * >( st_GetCurrentTime( "%Y%m%d-%H%M%S" ) ), clean.c_str(), round );
        path_ = static_cast< char const * >( tDirectories::Var().GetWritePath( name ) );
        Tidy();

        open_ = true;
        start_ = tSysTimeFloat();
        written_ = start_;
        nextSample_ = 0;
        buffer_.clear();
        window_ = Window();
        history_.clear();
        recent_.clear();
        hitches_.clear();
        pending_.clear();
        delays_.clear();
        moveMax_ = correctionMax_ = 0;
        corrections_ = turns_ = 0;
        rubberLast_ = -1;
        rubberUsing_ = false;
        rubberFrom_ = rubberBad_ = rubberElse_ = 0;
        frozenSince_ = -1;
        lastFrame_ = -1;
        lastFrameT_ = 0;
        died_ = false;
        verdict_.clear();
        alive_ = 0;

        std::string line = "{\"type\":\"header\",\"format\":1,\"client\":" + Json( static_cast< char const * >( sn_programVersion ) ) +
                           ",\"server\":" + Json( static_cast< char const * >( plain ) ) + ",\"round\":";
        char more[ 120 ];
        snprintf( more, sizeof( more ), "%d,\"started\":%s}\n", round,
                  Json( static_cast< char const * >( st_GetCurrentTime( "%Y-%m-%d %H:%M:%S" ) ) ).c_str() );
        buffer_ += line + more;
    }

    //! every frame of the round while a local player is alive, from gRclLagLog::Sample
    void Frame( double now, REAL dt, REAL ping, REAL ack, REAL silence, bool frozen, gCycle const * cycle )
    {
        if ( !open_ )
            return;
        REAL const t = se_GameTime();
        alive_ += dt;

        // where we were, for comparing with where the server has us
        if ( cycle )
        {
            History h = { t, cycle->Position() };
            if ( history_.empty() || t > history_.back().t )
                history_.push_back( h );
            while ( history_.size() > 2 && history_.front().t < t - 3 )
                history_.erase( history_.begin() );
        }

        // the window a sample covers
        if ( dt > window_.frame )
            window_.frame = dt;
        if ( ack > window_.ack )
            window_.ack = ack;
        if ( frozen )
            window_.frozen = true;
        lastFrame_ = now;
        lastFrameT_ = t;
        if ( dt > .1f )
        {
            Stretch const h = { t - dt, t };
            hitches_.push_back( h );
            Event( t, now, "long_frame", Field( "ms", dt * 1000, 0 ) );
        }
        if ( frozen && frozenSince_ < 0 )
        {
            frozenSince_ = now;
            Event( t, now, "freeze", "" );
        }
        else if ( !frozen && frozenSince_ >= 0 )
        {
            Event( t, now, "freeze_end", Field( "ms", ( now - frozenSince_ ) * 1000, 0 ) );
            frozenSince_ = -1;
        }

        if ( now < nextSample_ )
            return;
        nextSample_ = now + sg_rclTimelineStep;

        REAL rubber = 0, malus = 0, speed = 0;
        if ( cycle )
        {
            rubber = cycle->GetRubber();
            malus = cycle->GetRubberMalus();
            speed = cycle->Speed();
        }
        bool const spike = window_.ack - ping > std::max( REAL( .1 ), ping * REAL( 1.5 ) );
        bool const bad = window_.frozen || spike;

        // rubber: when it started and stopped being used, and how much went
        // while the line was bad against otherwise
        if ( rubberLast_ >= 0 )
        {
            REAL const used = rubber - rubberLast_;
            if ( used > 1E-4f )
            {
                ( bad ? rubberBad_ : rubberElse_ ) += used;
                if ( !rubberUsing_ )
                {
                    rubberUsing_ = true;
                    rubberFrom_ = rubberLast_;
                    Event( t, now, "rubber_start", Field( "rubber", rubberLast_, 3 ) );
                }
            }
            else if ( rubberUsing_ )
            {
                rubberUsing_ = false;
                Event( t, now, "rubber_stop", Field( "used", rubber - rubberFrom_, 3 ) + "," + Field( "rubber", rubber, 3 ) );
            }
        }
        rubberLast_ = rubber;

        char line[ 300 ];
        snprintf( line, sizeof( line ), "{\"type\":\"s\",\"t\":%.3f,\"r\":%.3f,\"ping\":%d,\"ack\":%d,\"silence\":%d,\"frame\":%.1f,"
                  "\"rubber\":%.3f,\"malus\":%.3f,\"speed\":%.2f%s}\n",
                  double( t ), now - start_, Ms( ping ), Ms( window_.ack ), Ms( silence ), double( window_.frame * 1000 ),
                  double( rubber ), double( malus ), double( speed ), bad ? ",\"bad\":1" : "" );
        buffer_ += line;
        Recent r = { t, silence };
        recent_.push_back( r );
        while ( recent_.size() > 2 && recent_.front().t < t - 1.5f )
            recent_.erase( recent_.begin() );
        window_ = Window();

        if ( now - written_ > sg_rclTimelineWrite )
            Write( now );
    }

    void Late( REAL ms, char const * cycle )
    {
        if ( !open_ )
            return;
        Event( se_GameTime(), tSysTimeFloat(), "late", "\"cycle\":" + Json( cycle ? cycle : "" ) + "," + Field( "late_ms", ms, 0 ) );
    }

    void Turn( int dir, eCoord const & pos, int turns )
    {
        if ( !open_ )
            return;
        double const now = tSysTimeFloat();
        Pending p = { turns, now, pos };
        pending_.push_back( p );
        ++turns_;
        Event( se_GameTime(), now, "turn", Field( "dir", dir, 0 ) + "," + Field( "x", pos.x, 2 ) + "," + Field( "y", pos.y, 2 ) + "," + Field( "turns", turns, 0 ) );
    }

    void OwnSync( REAL time, eCoord const & pos, int turns, eCoord const & lastTurn )
    {
        if ( !open_ )
            return;
        double const now = tSysTimeFloat();
        REAL const t = se_GameTime();

        Confirm( t, now, turns, &lastTurn );

        // where the server has us, against where we had ourselves then
        for ( size_t i = 1; i < history_.size(); ++i )
        {
            History const & a = history_[ i - 1 ], & b = history_[i];
            if ( a.t <= time && time <= b.t )
            {
                REAL const f = b.t > a.t ? ( time - a.t ) / ( b.t - a.t ) : 0;
                eCoord const ours = a.pos + ( b.pos - a.pos ) * f;
                REAL const by = sqrt( ( pos - ours ).NormSquared() );
                if ( by >= sg_rclTimelineMoved )
                {
                    ++corrections_;
                    if ( by > correctionMax_ )
                        correctionMax_ = by;
                    Event( t, now, "correction", Field( "by", by, 3 ) + "," + Field( "at", time, 3 ) );
                }
                break;
            }
        }
    }

    void Death( REAL time, eCoord const & pos, REAL rubber, char const * killer, int turns )
    {
        if ( !open_ || died_ )
            return;
        died_ = true;
        double const now = tSysTimeFloat();

        // the turns the death's sync has were the server's
        Confirm( se_GameTime(), now, turns, 0 );

        // A frame still going on: the network is read at its end, before it
        // is sampled, and the death stops the sampling. If it was long, it is
        // one of ours over the death.
        if ( lastFrame_ >= 0 && now - lastFrame_ > .1 )
        {
            REAL const dt = REAL( now - lastFrame_ );
            Stretch const h = { lastFrameT_, lastFrameT_ + dt };
            hitches_.push_back( h );
            Event( lastFrameT_ + dt, now, "long_frame", Field( "ms", dt * 1000, 0 ) );
        }

        // the server's silence in the second before, our long frames in the half second before
        REAL silence = 0;
        for ( size_t i = 0; i < recent_.size(); ++i )
            if ( recent_[i].t >= time - 1 && recent_[i].t <= time + .05f && recent_[i].silence > silence )
                silence = recent_[i].silence;
        bool hitch = false;
        for ( size_t i = 0; i < hitches_.size(); ++i )
            if ( hitches_[i].to >= time - .5f && hitches_[i].from <= time + .05f )
                hitch = true;
        bool const confirmed = pending_.empty();
        verdict_ = silence > .25f || !confirmed ? "line" : hitch ? "pc" : "clean";

        std::string what = Field( "x", pos.x, 2 ) + "," + Field( "y", pos.y, 2 ) + "," + Field( "rubber", rubber, 3 ) + "," +
                           Field( "silence_ms", silence * 1000, 0 ) + ",\"last_turn_confirmed\":" + ( confirmed ? "true" : "false" ) +
                           ",\"verdict\":" + Json( verdict_.c_str() );
        if ( killer && *killer )
            what += ",\"killer\":" + Json( killer );
        Event( time, now, "death", what );
    }

    //! the round is over or we left: what it came to, and the file closed
    void End( bool left )
    {
        if ( !open_ )
            return;
        std::vector< REAL > sorted( delays_ );
        std::sort( sorted.begin(), sorted.end() );
        char line[ 600 ];
        snprintf( line, sizeof( line ), "{\"type\":\"summary\",\"alive_s\":%.1f,\"turns\":%d,\"turns_confirmed\":%d,"
                  "\"turn_delay_median_ms\":%d,\"turn_delay_max_ms\":%d,\"turn_move_max\":%.3f,\"corrections\":%d,\"correction_max\":%.3f,"
                  "\"rubber_bad_line\":%.3f,\"rubber_otherwise\":%.3f,\"death\":%s,\"verdict\":%s,\"end\":\"%s\"}\n",
                  double( alive_ ), turns_, int( delays_.size() ),
                  sorted.empty() ? 0 : Ms( sorted[ sorted.size() / 2 ] ), sorted.empty() ? 0 : Ms( sorted.back() ),
                  double( moveMax_ ), corrections_, double( correctionMax_ ), double( rubberBad_ ), double( rubberElse_ ),
                  died_ ? "true" : "false", died_ ? Json( verdict_.c_str() ).c_str() : "null", left ? "left" : "over" );
        buffer_ += line;
        Write( tSysTimeFloat() );
        open_ = false;
    }

private:
    struct Window
    {
        REAL frame, ack;
        bool frozen;
        Window(): frame( 0 ), ack( 0 ), frozen( false ){}
    };
    struct History { REAL t; eCoord pos; };
    struct Recent { REAL t, silence; };
    struct Stretch { REAL from, to; };

    // our turns a sync of the server's has: confirmed, with how long each
    // took and, for the last of them when the sync says where it was, how far
    // from ours the server put it
    void Confirm( REAL t, double now, int turns, eCoord const * lastTurn )
    {
        while ( !pending_.empty() && pending_.front().turns <= turns )
        {
            Pending const p = pending_.front();
            pending_.erase( pending_.begin() );
            REAL const delay = REAL( now - p.sent );
            delays_.push_back( delay );
            std::string what = Field( "turns", p.turns, 0 ) + "," + Field( "delay_ms", delay * 1000, 0 );
            if ( lastTurn && p.turns == turns )
            {
                REAL const moved = sqrt( ( *lastTurn - p.pos ).NormSquared() );
                if ( moved > moveMax_ )
                    moveMax_ = moved;
                what += "," + Field( "moved", moved, 3 );
            }
            Event( t, now, "turn_ok", what );
        }
    }
    struct Pending { int turns; double sent; eCoord pos; };

    static int Ms( double seconds ){ return int( seconds * 1000 + .5 ); }

    // a string for JSON: quoted, escaped, its Latin-1 as UTF-8
    static std::string Json( char const * text )
    {
        std::string out = "\"";
        for ( unsigned char const * c = reinterpret_cast< unsigned char const * >( text ); c && *c; ++c )
        {
            if ( *c == '"' || *c == '\\' )
            {
                out += '\\';
                out += char( *c );
            }
            else if ( *c < 32 )
            {
                char code[8];
                snprintf( code, sizeof( code ), "\\u%04x", *c );
                out += code;
            }
            else if ( *c < 128 )
                out += char( *c );
            else
            {
                out += char( 0xC0 | ( *c >> 6 ) );
                out += char( 0x80 | ( *c & 0x3F ) );
            }
        }
        return out + "\"";
    }

    static std::string Field( char const * name, double value, int decimals )
    {
        char text[ 80 ];
        snprintf( text, sizeof( text ), "\"%s\":%.*f", name, decimals, value );
        return text;
    }

    void Event( REAL t, double now, char const * type, std::string const & what )
    {
        char head[ 120 ];
        snprintf( head, sizeof( head ), "{\"type\":\"%s\",\"t\":%.3f,\"r\":%.3f", type, double( t ), now - start_ );
        buffer_ += head;
        if ( !what.empty() )
            buffer_ += "," + what;
        buffer_ += "}\n";
    }

    void Write( double now )
    {
        written_ = now;
        if ( buffer_.empty() || tRecorder::IsPlayingBack() )
            return;
        std::string const path = path_, data = buffer_;
        sg_rclFiles.Post( [path, data]()
        {
            std::ofstream out( path.c_str(), std::ios::app | std::ios::binary );
            if ( out )
                out << data;
        } );
        buffer_.clear();
    }

    // the folder kept to its limits, on the file thread
    void Tidy() const
    {
        std::string const path = path_;
        sg_rclFiles.Post( [path](){ TidyAt( path ); } );
    }

    // the folder of the file at path: files past the age go, then the
    // oldest until the rest are under the size
    static void TidyAt( std::string const & path )
    {
        std::string folder = path;
        std::string::size_type const slash = folder.find_last_of( "/\\" );
        if ( slash == std::string::npos )
            return;
        folder.erase( slash );
        DIR * dir = opendir( folder.c_str() );
        if ( !dir )
            return;
        struct File { std::string path; time_t when; double size; };
        std::vector< File > files;
        while ( dirent * entry = readdir( dir ) )
        {
            std::string const name( entry->d_name );
            if ( name.size() < 7 || name.compare( name.size() - 6, 6, ".jsonl" ) != 0 )
                continue;
            File f;
            f.path = folder + "/" + name;
            struct stat info;
            if ( stat( f.path.c_str(), &info ) != 0 )
                continue;
            f.when = info.st_mtime;
            f.size = double( info.st_size );
            files.push_back( f );
        }
        closedir( dir );

        time_t const now = time( NULL );
        double total = 0;
        std::vector< File > kept;
        for ( size_t i = 0; i < files.size(); ++i )
        {
            if ( difftime( now, files[i].when ) > sg_rclTimelineDays * 86400 )
                remove( files[i].path.c_str() );
            else
            {
                kept.push_back( files[i] );
                total += files[i].size;
            }
        }
        // oldest first
        for ( size_t i = 1; i < kept.size(); ++i )
            for ( size_t j = i; j > 0 && kept[ j - 1 ].when > kept[j].when; --j )
                std::swap( kept[ j - 1 ], kept[j] );
        for ( size_t i = 0; i < kept.size() && total > sg_rclTimelineMost; ++i )
        {
            remove( kept[i].path.c_str() );
            total -= kept[i].size;
        }
    }

    bool open_;
    std::string path_, buffer_, verdict_;
    double start_, written_, nextSample_, frozenSince_, lastFrame_;
    REAL lastFrameT_;                  //!< the game time of the last frame sampled
    Window window_;
    std::vector< History > history_;
    std::vector< Recent > recent_;
    std::vector< Stretch > hitches_;   //!< our long frames, in game time
    std::vector< Pending > pending_;   //!< our turns the server has not had yet
    std::vector< REAL > delays_;       //!< how long each turn took to come back
    REAL moveMax_, correctionMax_, rubberLast_, rubberFrom_, rubberBad_, rubberElse_, alive_;
    int corrections_, turns_;
    bool rubberUsing_, died_;
};

class gRclLagLog
{
public:
    gRclLagLog(): round_( 0 ), active_( false ), lastBad_( false ){}

    //! a server was connected to: its rounds are counted from here, and
    //! nothing measured on the one before is said on this one
    void Connected( tString const & server )
    {
        server_ = tColoredString::RemoveColors( server );
        for ( int i = server_.Len()-2; i >= 0; --i )
            if ( server_[i] == '\t' || server_[i] == '\n' || server_[i] == '\r' )
                server_[i] = ' ';
        round_   = 0;
        active_  = false;
        last_    = "";
        lastBad_ = false;
    }

    //! a round begins
    void Begin()
    {
        active_ = sg_rclLagLog && sn_GetNetState() == nCLIENT && !tRecorder::IsPlayingBack();
        if ( !active_ )
            return;

        ++round_;
        timeline_.Begin( server_, round_ );
        lastSample_ = -1;
        nextOthers_ = 0;
        time_ = pingSum_ = lateSum_ = 0;
        pingPeak_ = silence_ = lateMax_ = frame_ = 0;
        freezes_ = lateCount_ = hitches_ = sent_ = resent_ = 0;
        frozen_ = false;
        others_.clear();
        lates_.clear();
    }

    //! the game loop stood still for a reason that is not lag (a full screen
    //! message from the server): what comes next is a new stretch
    void Skip()
    {
        lastSample_ = -1;
    }

    //! a cycle of another player was synced with data this many seconds old
    void SyncAge( REAL age, int cycle, char const * name )
    {
        if ( !active_ || lastSample_ < 0 )
            return;

        // read late because our own frame was long: that is not the line
        if ( tSysTimeFloat() - lastSample_ > sg_rclLagHitch )
            return;

        // The server keeps every cycle as far behind as its owner's lag, so a
        // sync is never fresh. What counts is how much older than that cycle's
        // best this one is.
        gLate & late = lates_[ cycle ];
        if ( !late.seen || age < late.least )
        {
            late.seen  = true;
            late.least = age;
        }
        REAL over = age - late.least;
        lateSum_ += over;
        ++lateCount_;
        if ( over > lateMax_ )
            lateMax_ = over;
        if ( over > sg_rclLagLate )
            timeline_.Late( over * 1000, name );
    }

    //! once a frame, after the network has been read
    void Sample()
    {
        if ( !active_ )
            return;

        // the countdown is not the round, and neither is watching it dead
        if ( se_GameTime() <= 0 || !LocalAlive() )
        {
            lastSample_ = -1;
            return;
        }

        double now = tSysTimeFloat();
        nPingAverager & ping = sn_Connections[0].ping;
        if ( lastSample_ < 0 )
        {
            // first frame of a stretch: nothing to compare with yet
            lastSample_ = stretch_ = now;
            lastPacket_ = sn_lastServerPacket;
            lastSent_   = sn_reliableMessages;
            lastResent_ = sn_resentMessages;
            gap_        = sg_rclLagFreeze/3;
            frozen_     = false;
            ping.TakePeak();
            return;
        }
        REAL dt = now - lastSample_;
        lastSample_ = now;
        time_ += dt;

        // a long frame of our own
        bool hitch = dt > sg_rclLagHitch;
        if ( dt > frame_ )
            frame_ = dt;
        if ( hitch )
            ++hitches_;

        // the server's usual gap between packets, to know what silence is
        if ( sn_lastServerPacket > lastPacket_ )
        {
            if ( lastPacket_ >= stretch_ )
                gap_ += ( REAL( sn_lastServerPacket - lastPacket_ ) - gap_ ) * .02f;
            lastPacket_ = sn_lastServerPacket;
        }

        // How long it has been silent, counted from no earlier than the start
        // of this stretch: the countdown before it is quiet anyway. The network
        // was read just before this, so a long frame of ours does not show here.
        double heard = sn_lastServerPacket > stretch_ ? sn_lastServerPacket : stretch_;
        REAL silence = now - heard;
        if ( silence > silence_ )
            silence_ = silence;
        if ( silence <= sg_rclLagFreeze || silence <= 3*gap_ )
            frozen_ = false;
        else if ( !frozen_ )
        {
            frozen_ = true;
            ++freezes_;
        }

        // Our ping: the averaged one for the round's level. For its worst, the
        // longest any one message waited for its acknowledgement, less this
        // frame (it may have lain unread that long); nothing from a long frame.
        pingSum_ += ping.GetPingFast() * dt;
        REAL peak = ping.TakePeak() - dt;
        if ( !hitch && peak > pingPeak_ )
            pingPeak_ = peak;

        // the round's timeline, frame by frame
        timeline_.Frame( now, dt, ping.GetPingFast(), hitch ? 0 : peak, silence, frozen_, OwnCycle() );

        sent_   += sn_reliableMessages - lastSent_;
        resent_ += sn_resentMessages - lastResent_;
        lastSent_   = sn_reliableMessages;
        lastResent_ = sn_resentMessages;

        // Everyone else's ping as the server reports it, four times a second.
        // A player's first second is left out: the first value told is a guess.
        if ( now >= nextOthers_ )
        {
            nextOthers_ = now + .25;
            for ( int i = se_PlayerNetIDs.Len()-1; i >= 0; --i )
            {
                ePlayerNetID * p = se_PlayerNetIDs(i);
                if ( !p || !p->IsHuman() || p->Owner() == sn_myNetID || p->ping <= 0 )
                    continue;

                gOther & other = others_[ p->ID() ];
                if ( ++other.looks <= 4 )
                    other.low = other.high = p->ping;
                else if ( p->ping < other.low )
                    other.low = p->ping;
                else if ( p->ping > other.high )
                    other.high = p->ping;
            }
        }
    }

    //! the round is over, or we left it: log it, and keep its line for /lag
    void End( bool left = false )
    {
        if ( !active_ )
            return;
        active_ = false;
        timeline_.End( left );

        if ( time_ < sg_rclLagLeast )
        {
            last_ = "";
            last_ << "r" << round_ << ": too little of it played to measure";
            lastBad_ = false;
            return;
        }

        gFigures f = Figures();
        last_    = Line( f, false );
        lastBad_ = f.bad;

        if ( f.bad )
        {
            tOutput o;
            o.SetTemplateParameter( 1, last_ );
            o << "$rcl_lag_round";
            con << o;
        }
        else if ( hitches_ > 0 )
        {
            // the line was fine and this machine was not: ours to know
            con << last_ << "\n";
        }

        Log( f, left );
    }

    //! The line /lag says, and whether there is lag in it. The round being
    //! played, if it has lagged; if it has not (or has hardly begun), the one
    //! that just ended, if that did: a moment into the next round is when a
    //! round gets called out. With no lag in either, the one being played.
    bool Say( tString & line ) const
    {
        if ( active_ && time_ >= sg_rclLagLeast )
        {
            gFigures f = Figures();
            if ( f.bad || !lastBad_ )
            {
                line = Line( f, true );
                return f.bad;
            }
        }
        line = last_;
        return lastBad_;
    }
private:
    struct gOther
    {
        REAL low, high;
        int looks;
        gOther(): low( 0 ), high( 0 ), looks( 0 ){}
    };

    struct gLate
    {
        REAL least;
        bool seen;
        gLate(): least( 0 ), seen( false ){}
    };

    //! what a round came to, times in milliseconds
    struct gFigures
    {
        int ping, peak, silence, lateAverage, late, others, spiked, frame;
        bool bad;
    };

    static int Ms( double seconds ){ return int( seconds * 1000 + .5 ); }

    //! the first local player's cycle that is alive, for the timeline
    static gCycle const * OwnCycle()
    {
        for ( int i = 0; i < MAX_PLAYERS; ++i )
        {
            ePlayer * p = ePlayer::PlayerConfig( i );
            ePlayerNetID * np = p ? static_cast< ePlayerNetID * >( p->netPlayer ) : 0;
            if ( np && np->Object() && np->Object()->Alive() )
                return dynamic_cast< gCycle const * >( np->Object() );
        }
        return 0;
    }

public:
    //! the timeline's hooks from gCycle
    void Turn( int dir, eCoord const & pos, int turns ){ if ( active_ ) timeline_.Turn( dir, pos, turns ); }
    void OwnSync( REAL time, eCoord const & pos, int turns, eCoord const & lastTurn ){ if ( active_ ) timeline_.OwnSync( time, pos, turns, lastTurn ); }
    void Death( REAL time, eCoord const & pos, REAL rubber, char const * killer, int turns )
    {
        if ( !active_ )
            return;

        // A frame of ours still going on when the death is read: the network
        // is read before a frame is looked at, and the death ends the looking,
        // so Sample never sees it. A long one is counted here, once.
        if ( lastSample_ >= 0 )
        {
            double const now = tSysTimeFloat();
            REAL const dt = REAL( now - lastSample_ );
            if ( dt > sg_rclLagHitch )
            {
                ++hitches_;
                if ( dt > frame_ )
                    frame_ = dt;
                lastSample_ = now;
            }
        }

        timeline_.Death( time, pos, rubber, killer, turns );
    }
private:
    static bool LocalAlive()
    {
        for ( int i = MAX_PLAYERS-1; i >= 0; --i )
        {
            ePlayer * p = ePlayer::PlayerConfig( i );
            if ( !p )
                continue;
            ePlayerNetID * np = p->netPlayer;
            if ( np && np->Object() && np->Object()->Alive() )
                return true;
        }
        return false;
    }

    gFigures Figures() const
    {
        gFigures f;
        f.ping = Ms( pingSum_ / time_ );
        f.peak = Ms( pingPeak_ );
        if ( f.peak < f.ping )
            f.peak = f.ping;
        f.silence     = Ms( silence_ );
        f.lateAverage = Ms( lateCount_ > 0 ? lateSum_ / lateCount_ : 0 );
        f.late        = Ms( lateMax_ );
        f.frame       = Ms( frame_ );
        f.others = f.spiked = 0;
        for ( std::map< unsigned short, gOther >::const_iterator i = others_.begin(); i != others_.end(); ++i )
        {
            if ( i->second.looks <= 4 )
                continue;
            ++f.others;
            if ( i->second.high - i->second.low > sg_rclLagSpike )
                ++f.spiked;
        }

        // One message that waited is a lost packet, which every line has now
        // and then. Two in a round, and well past what a resend alone costs
        // at this ping, is a spike.
        bool spike = resent_ >= 2 && f.peak - f.ping > std::max( Ms( sg_rclLagSpike ), f.ping * 3 / 2 );
        f.bad = freezes_ > 0 || spike || f.late > Ms( sg_rclLagLate );
        return f;
    }

    //! The line: short, with the clauses a server's chat length may cut last.
    //! A stall of this machine is in it whenever there was one.
    tString Line( gFigures const & f, bool running ) const
    {
        tString say;
        say << ( f.bad ? "lag r" : "r" ) << round_ << ( running ? " so far" : "" ) << ( f.bad ? ": ping " : " clean: ping " )
            << f.ping << " avg " << f.peak << " peak";
        if ( freezes_ > 0 )
            say << ", " << freezes_ << ( freezes_ == 1 ? " freeze " : " freezes " ) << f.silence << "ms";
        if ( hitches_ == 1 )
            say << ", my pc stalled " << f.frame << "ms";
        else if ( hitches_ > 1 )
            say << ", my pc stalled " << hitches_ << "x " << f.frame << "ms";
        if ( f.late > Ms( sg_rclLagLate ) )
            say << ", syncs " << f.late << "ms late";
        if ( f.bad && f.spiked > 0 )
            say << ", " << f.spiked << "/" << f.others << " others spiked";
        return say;
    }

    //! one line a round, tab separated; the file work on the file thread
    void Log( gFigures const & f, bool left ) const
    {
        std::ostringstream o;
        o << st_GetCurrentTime("%Y-%m-%d %H:%M:%S") << '\t' << server_ << '\t' << round_ << '\t' << int( time_ + .5 )
          << '\t' << f.ping << '\t' << f.peak << '\t' << sent_ << '\t' << resent_ << '\t' << freezes_ << '\t' << f.silence
          << '\t' << f.lateAverage << '\t' << f.late << '\t' << f.others << '\t' << f.spiked
          << '\t' << hitches_ << '\t' << f.frame << '\t' << ( left ? "left" : "over" )
          << '\t' << ( f.bad ? "lag" : "clean" ) << '\n';
        std::string const line = o.str();
        std::string const now = static_cast< char const * >( tDirectories::Var().GetWritePath( "rcl-lag.log" ) );
        std::string const old = static_cast< char const * >( tDirectories::Var().GetWritePath( "rcl-lag.old.log" ) );
        long const most = sg_rclLagLogMax;
        sg_rclFiles.Post( [line, now, old, most]()
        {
            // how big the log is; past its limit it starts over and the old one is kept
            long size = -1;
            {
                std::ifstream probe( now.c_str(), std::ios::binary );
                if ( probe )
                {
                    probe.seekg( 0, std::ios::end );
                    size = long( probe.tellg() );
                }
            }
            if ( size > most )
            {
                remove( old.c_str() );
                if ( rename( now.c_str(), old.c_str() ) == 0 )
                    size = -1;
            }
            std::ofstream o( now.c_str(), std::ios::app );
            if ( !o )
                return;
            if ( size <= 0 )
                o << "time\tserver\tround\tseconds_alive\tping_avg_ms\tping_peak_ms\tsent\tresent\tfreezes\tlongest_silence_ms"
                     "\tsync_late_avg_ms\tsync_late_max_ms\tothers\tothers_spiked\tlong_frames\tlongest_frame_ms\tend\tverdict\n";
            o << line;
        } );
    }

    tString server_;      //!< the server's name
    int     round_;       //!< rounds seen on it, this one included
    bool    active_;      //!< a round is being measured
    tString last_;        //!< the last finished round's line
    bool    lastBad_;     //!< whether there was lag in it
    double  lastSample_;  //!< when the last frame was looked at; below zero while not playing
    double  stretch_;     //!< when the stretch of play being measured began
    double  lastPacket_;  //!< the server packet last seen
    double  nextOthers_;  //!< when to look at the other players' pings again
    double  time_;        //!< seconds measured
    double  pingSum_, lateSum_;
    REAL    pingPeak_;
    REAL    gap_;         //!< usual time between two packets from the server
    REAL    silence_;     //!< longest time without one
    REAL    lateMax_, frame_;
    int     freezes_, lateCount_, hitches_;
    int     sent_, resent_, lastSent_, lastResent_;
    bool    frozen_;      //!< in a freeze right now
    std::map< unsigned short, gOther > others_; //!< the other players' pings, by network ID
    std::map< int, gLate > lates_;              //!< the freshest sync each cycle has had, by network ID
    gRclTimeline timeline_;                     //!< the round, moment by moment
};

static gRclLagLog sg_rclLag;

void sg_RclLagSyncAge( REAL age, int cycle, char const * name )
{
    sg_rclLag.SyncAge( age, cycle, name );
}

void sg_RclTimelineTurn( int dir, eCoord const & pos, int turns ){ sg_rclLag.Turn( dir, pos, turns ); }
void sg_RclTimelineOwnSync( REAL time, eCoord const & pos, int turns, eCoord const & lastTurn ){ sg_rclLag.OwnSync( time, pos, turns, lastTurn ); }
void sg_RclTimelineDeath( REAL time, eCoord const & pos, REAL rubber, char const * killer, int turns ){ sg_rclLag.Death( time, pos, rubber, killer, turns ); }

static bool sg_RclLagSay( tString & line )
{
    return sg_rclLag.Say( line );
}
static bool sg_rclLagSayHooked = ( se_rclLagSay = &sg_RclLagSay, true );
#else
void sg_RclLagSyncAge( REAL, int, char const * ){}
void sg_RclTimelineTurn( int, eCoord const &, int ){}
void sg_RclTimelineOwnSync( REAL, eCoord const &, int, eCoord const & ){}
void sg_RclTimelineDeath( REAL, eCoord const &, REAL, char const *, int ){}
#endif

// return code: false if there was an error or abort
bool ConnectToServerCore(nServerInfoBase *server)
{
    tASSERT( server );

    ePlayerNetID::ClearAll();

    // revert to default settings, restore current vlaues on exit
    gSettingsReverter reverter;

    sn_bigBrotherString = renderer_identification;

    nNetObject::ClearAll();

    just_connected=true;

    rViewport::Update(MAX_PLAYERS);
    // ePlayerNetID::Update();

    bool to=sr_textOut;

    {
#ifndef DEDICATED
    rSysDep::SwapGL();
    rSysDep::ClearGL();
    rSysDep::SwapGL();
    rSysDep::ClearGL();
    eSoundLocker locker;
#endif

    sr_con.autoDisplayAtNewline=true;
    sr_con.fullscreen=true;

    sr_textOut=true;

    tOutput o;

    nConnectError error = nOK;

    nNetObject::ClearAll();

    o.SetTemplateParameter(1, server->GetName());
    o << "$network_connecting_to_server";
    con << o;
#ifndef DEDICATED
    sg_rclLag.Connected( server->GetName() );
#endif
    sg_rclScoreboardServer = server->GetName();
    error = server->Connect();

    switch (error)
    {
    case nABORT:
        return false;
        break;
    case nOK:
        break;
    case nTIMEOUT:
        sg_NetworkError("$network_message_timeout_title", "$network_message_timeout_inter", 20);
        return false;
        break;

    case nDENIED:
        sg_NetworkError("$network_message_denied_title", sn_DenyReason.Len() > 2 ? "$network_message_denied_inter2" : "$network_message_denied_inter", 20);
        return false;
        break;
    }
    }

    // ePlayerNetID::CompleteRebuild();

    if (sn_GetNetState()==nCLIENT){
        REAL endTime=tSysTimeFloat()+30;
        con << tOutput("$network_connecting_gamestate");
        while (!sg_currentGame && tSysTimeFloat()<endTime && (sn_GetNetState() != nSTANDALONE)){
            tAdvanceFrame();
            sg_Receive();
            nNetObject::SyncAll();
            tAdvanceFrame();
            sn_SendPlanned();
            st_DoToDo();

#ifndef DEDICATED
            rSysDep::SwapGL();
            rSysDep::ClearGL();
#endif

            sn_Delay();
        }
        if (sg_currentGame){
            sr_con.autoDisplayAtNewline=false;
            sr_con.fullscreen=false;

            con << tOutput("$network_syncing_gamestate");
#ifndef DEDICATED
            // what the session was on, taken now: the server info may not
            // outlive the game
            tString const host = server->GetConnectionName();
            unsigned int const port = server->GetPort();
            tString const name = server->GetName();
            tString address;
            if ( server->GetAddress().IsSet() )
                address << server->GetAddress().GetAddress() << ":" << port;
            double const entered = tSysTimeFloat();
#endif
            sg_EnterGame( nCLIENT );
#ifndef DEDICATED
            // the player's own record of where they play; it stays on this PC
            gServerHistory::Played( host, port, name, address, tSysTimeFloat() - entered );
#endif
        }
        else{
            //con << "Timeout. Try again!\n";
            sg_NetworkError("$network_message_lateto_title", "$network_message_lateto_inter", 20);
        }
    }

    bool ret = true;

    sn_SetNetState(nSTANDALONE);
    sg_rclScoreboardServer = "";

    sg_currentGame = NULL;
    nNetObject::ClearAll();
    ePlayerNetID::ClearAll();

    if (!sg_RequestedDisconnection && uMenu::quickexit != uMenu::QuickExit_Total )
    {
        sg_StopQuickExit();

        switch (sn_GetLastError())
        {
        case nOK:
            ret = sg_NetworkError("$network_message_abortconn_title",
                                  "$network_message_abortconn_inter", 20);
            break;
        default:
            ret = sg_NetworkError("$network_message_lostconn_title",
                                  "$network_message_lostconn_inter", 20);
            break;
        }
    }

    sr_con.autoDisplayAtNewline=false;
    sr_con.fullscreen=false;

    sr_textOut=to;

    return ret;
}

void ConnectToServer(nServerInfoBase *server)
{
    bool to = sr_textOut;

    bool okToRedirect = ConnectToServerCore( server );

    // REAL redirections = 0;
    // double lastTime = tSysTimeFloat();

    // check for redirection
    while( okToRedirect )
    {
        auto redirectTo = sn_GetRedirectTo();

        // abort loop
        if ( !redirectTo.get() )
        {
            break;
        }

        okToRedirect = ConnectToServerCore( redirectTo.get() );

        /*
        // redirection spam chain protection, allow one redirection every 30 seconds. Should
        // be short enough to allow hacky applications (server-to-server teleport), but
        // long enough to allow players to escape via the menu or at least shift-esc.
        static const REAL timeout = 30;
        static const REAL maxRedirections = 5;

        redirections = redirections + 1;
        if ( redirections > maxRedirections )
        {
            break;
        }

        // decay spam protection
        double newTime = tSysTimeFloat();
        REAL dt = newTime - lastTime;
        lastTime = newTime;
        redirections *= 1/(1 + dt * maxRedirections * timeout );
        */
    }

    sr_con.autoDisplayAtNewline=false;
    sr_con.fullscreen=false;

    sn_SetNetState(nSTANDALONE);

    sg_currentGame = NULL;
    nNetObject::ClearAll();
    ePlayerNetID::ClearAll();

    sr_textOut=to;

    sg_StopQuickExit();
}

static tConfItem<int> mor("MAX_OUT_RATE",sn_maxRateOut);
static tConfItem<int> mir("MAX_IN_RATE",sn_maxRateIn);

static tConfItem<int> mxp("PORT_MAX", gServerBrowser::highPort);
static tConfItem<int> mip("PORT_MIN", gServerBrowser::lowPort);

static tConfItem<int> pc("PING_CHARITY",pingCharity);


uMenu *sg_IngameMenu=NULL;
uMenu *sg_HostMenu  =NULL;

void ret_to_MainMenu(){
    sg_RequestedDisconnection = true;

    if (sg_HostMenu)
        sg_HostMenu->Exit();

    if (sg_IngameMenu)
        sg_IngameMenu->Exit();

    sr_con.fullscreen=true;
    sr_con.autoDisplayAtNewline=true;

    if(sg_currentGame)
        sg_currentGame->NoLongerGoOn();

    sn_SetNetState(nSTANDALONE);
    max_player_speed = 0.0;

    uMenu::SetIdle(NULL);
}



void net_options(){
    uMenu net_menu("$network_opts_text");

    uMenuItemInt high_port
    (&net_menu,"$network_opts_maxport_text",
     "$network_opts_maxport_help",
     gServerBrowser::highPort,1024,65536);

    uMenuItemInt low_port
    (&net_menu,"$network_opts_minport_text",
     "$network_opts_minport_help",
     gServerBrowser::lowPort,1024,65536);

    /*
    	uMenuItemFunction delpw(&net_menu,
    							"$network_opts_deletepw_text",
    							"$network_opts_deletepw_help",
    							&se_DeletePasswords);

    	uMenuItemSelection<int> storepw(&net_menu,
    									"$login_storepw_text",
    									"$login_storepw_help",
    									se_PasswordStorageMode);
    	storepw.NewChoice("$login_storepw_dont_text",
    					  "$login_storepw_dont_help",
    					  -1);
    	storepw.NewChoice("$login_storepw_mem_text",
    					  "$login_storepw_mem_help",
    					  0);
    	storepw.NewChoice("$login_storepw_disk_text",
    					  "$login_storepw_disk_help",
    					  1);
    */

    /*
      uMenuItemToggle master
      (&net_menu,"$network_opts_master_text",
      "$network_opts_master_help",
      sg_TalkToMaster);
    */


    uMenuItemInt out_rate
    (&net_menu,"$network_opts_outrate_text",
     "$network_opts_outrate_help",
     sn_maxRateOut,2,32);


    uMenuItemInt in_rate
    (&net_menu,"$network_opts_inrate_text",
     "$network_opts_inrate_help",
     sn_maxRateIn,3,64);


    uMenuItemToggle po2
    (&net_menu,"$network_opts_predict_text",
     "$network_opts_predict_help",
     sr_predictObjects);

    uMenuItemToggle lm2
    (&net_menu,"$network_opts_lagometer_text",
     "$network_opts_lagometer_help",
     sr_laggometer);

    uMenuItemToggle ai
    (&net_menu,"$network_opts_axesindicator_text",
     "$network_opts_axesindicator_help",
     sg_axesIndicator);


    uMenuItemInt p_s
    (&net_menu,"$network_opts_pingchar_text",
     "$network_opts_pingchar_help",
     pingCharity,0,300,20);

    net_menu.Enter();

    if (gServerBrowser::lowPort > gServerBrowser::highPort)
        gServerBrowser::highPort = gServerBrowser::lowPort;
}

void sg_HostGameMenu(){
    uMenu net_menu("$network_host_text");

    sg_HostMenu = &net_menu;

    uMenuItemInt port(&net_menu, "$network_host_port_text",
                      "$network_host_port_help"
                      ,reinterpret_cast<int &>(sn_serverPort), gServerBrowser::lowPort, gServerBrowser::highPort);

    uMenuItemString serverName
    (&net_menu,"$network_host_name_text",
     "$network_host_name_help",
     sn_serverName);

    uMenuItemFunction settings1
    (&net_menu,
     "$game_settings_menu_text",
     "$game_settings_menu_help",
     &GameSettingsMP);

    uMenuItemFunction serv
    (&net_menu,"$network_host_host_text",
     "$network_host_host_help",&sg_HostGame);

    net_menu.ReverseItems();
    net_menu.SetSelected(0);
    net_menu.Enter();

    sg_HostMenu = NULL;
}

#ifndef DEDICATED
class gNetIdler: public rSysDep::rNetIdler
{
public:
    virtual bool Wait() //!< wait for something to do, return true if there is work
    {
        return sn_BasicNetworkSystem.Select( 0.1 );
    }
    virtual void Do()  //!< do the work.
    {
        tAdvanceFrame();
        sg_Receive();
        sn_SendPlanned();
    }
};
#endif

void net_game(){
#ifndef DEDICATED
    uMenu net_menu("$rcl_network_text");

    uMenuItemFunction cust
    (&net_menu,"$network_custjoin_text",
     "$network_custjoin_help",&gServerFavorites::CustomConnectMenu);

    uMenuItemFunction mas
    (&net_menu,"$masters_menu",
     "$masters_menu_help",&gServerFavorites::AlternativesMenu);

    uMenuItemFunction fav
    (&net_menu,"$bookmarks_menu",
     "$bookmarks_menu_help",&gServerFavorites::FavoritesMenu);

    uMenuItemFunction bud
    (&net_menu,"$friends_menu",
     "$friends_menu_help",&gFriends::FriendsMenu);

    uMenuItemFunction opt
    (&net_menu,"$network_opts_text",
     "$network_opts_help",&net_options);

    /*
      uMenuItemFunction serv
      (&net_menu,"$network_host_text",
      "$network_host_help",&sg_HostGameMenu);
    */

    uMenuItemFunction lan
    (&net_menu,"$network_menu_lan_text",
     "$network_menu_lan_help",&gServerBrowser::BrowseLAN);

    uMenuItemFunction inter
    (&net_menu,"$network_menu_internet_text",
     "$network_menu_internet_help",&gServerBrowser::BrowseMaster);

    gNetIdler idler;
    // rSysDep::StartNetSyncThread( &idler );
    net_menu.Enter();
    rSysDep::StopNetSyncThread();
#endif
}

#ifndef DEDICATED
namespace
{
struct gRclPlayNowMode
{
    const char * name;      // what a server of this kind has in its name
    unsigned int port;
    unsigned int port2;     // where a region runs two of the kind, the second one's; else 0
    const char * label;     // what to call it to the player, where the name will not do
};

static bool sg_rclQueueOnJoin = false;
static double sg_rclQueueConnectStart = 0.0;

// seconds between our password answer leaving and /add following it
static const double sg_rclQueueAnswerDelay = 1.0;
// seconds to wait for the server to ask for the password at all
static const double sg_rclQueueTimeout = 45.0;

// servers within this much of the best ping count as the same region
static const REAL sg_rclPlayNowPingBucket = .06f;
// seconds the lobby probe may take before we go with what has answered
static const double sg_rclPlayNowProbeBudget = 3.0;

// The regional fleet entry points. Each mode listens on its own fixed port on
// every one of them; there is no directory service to ask yet.
static const char * sg_rclPlayNowHosts[] =
{
    "retrocyclesleague.com",
    "us.retrocyclesleague.com",
    "sc.retrocyclesleague.com",
    "mtl.retrocyclesleague.com",
    // where the European servers are moving; no answer from here until they have
    "de.retrocyclesleague.com"
};

static bool sg_RclServerNameMatches( tString const & serverName, char const * mode )
{
    // without its colours: some names change colour with every letter
    std::string name( static_cast< char const * >( tColoredString::RemoveColors( serverName ) ) );
    std::transform( name.begin(), name.end(), name.begin(), ::tolower );

    if ( std::string( mode ) == "sumo" )
    {
        return name.find( "sumo" ) != std::string::npos ||
               name.find( "sbt" ) != std::string::npos;
    }

    return name.find( mode ) != std::string::npos;
}

// whether a league sign-in is set up; queueing needs one
static bool sg_RclHasIdentity()
{
    tString const identity = ePlayer::RclIdentity();
    return identity.Len() > 1 && identity != "@rcl";
}

static void sg_RclPlayNow( gRclPlayNowMode const & mode, bool queueOnJoin = false )
{
    if ( queueOnJoin && !sg_RclHasIdentity() )
    {
        ePlayer::RclLogin();
        if ( !sg_RclHasIdentity() )
        {
            return;
        }
    }

    char const * const called = mode.label ? mode.label : mode.name;
    con << tOutput( "$rcl_play_now_finding", called );

    nServerInfo * best = 0;
    nServerInfo::DeleteAll( false );
    for ( unsigned int i = 0; i < sizeof( sg_rclPlayNowHosts ) / sizeof( sg_rclPlayNowHosts[0] ); ++i )
    {
        nServerInfo * candidate = tNEW( nServerInfo );
        candidate->SetConnectionName( tString( sg_rclPlayNowHosts[i] ) );
        candidate->SetPort( mode.port );
        if ( mode.port2 )
        {
            candidate = tNEW( nServerInfo );
            candidate->SetConnectionName( tString( sg_rclPlayNowHosts[i] ) );
            candidate->SetPort( mode.port2 );
        }
    }

    // Keep drawing and reading input while the probes are out; Esc cancels,
    // and regions that have not answered in time are simply left out.
    bool cancelled = false;
    double const probeDeadline = tSysTimeFloat() + sg_rclPlayNowProbeBudget;
    nServerInfo::StartQueryAll( nServerInfo::QUERY_ALL );
    while ( nServerInfo::DoQueryAll( 4 ) && tSysTimeFloat() < probeDeadline )
    {
        if ( !uMenu::Busy( tOutput( "$rcl_play_now_finding_title" ),
                           tOutput( "$rcl_play_now_finding_text", called ) ) )
        {
            cancelled = true;
            break;
        }
        tAdvanceFrame( 10000 );
        st_DoToDo();
    }

    if ( cancelled )
    {
        sg_rclQueueOnJoin = false;
        nServerInfo::DeleteAll( false );
        return;
    }

    // Region first: only lobbies about as close as the closest one compete.
    // Among those, fill an active lobby before opening another one, and let
    // latency settle equal player counts (including an all-empty fleet).
    REAL bestPing = -1;
    for ( int pass = 0; pass < 2; ++pass )
    {
        for ( nServerInfo * candidate = nServerInfo::GetFirstServer(); candidate; candidate = candidate->Next() )
        {
            int users = candidate->Users();
            int maxUsers = candidate->MaxUsers();
            bool full = maxUsers > 0 && users >= maxUsers;

            if ( !candidate->Reachable() || full || !sg_RclServerNameMatches( candidate->GetName(), mode.name ) )
            {
                continue;
            }

            if ( pass == 0 )
            {
                if ( bestPing < 0 || candidate->Ping() < bestPing )
                {
                    bestPing = candidate->Ping();
                }
                continue;
            }

            if ( candidate->Ping() > bestPing + sg_rclPlayNowPingBucket )
            {
                continue;
            }

            if ( !best || users > best->Users() ||
                 ( users == best->Users() && candidate->Ping() < best->Ping() ) )
            {
                best = candidate;
            }
        }
    }

    if ( !best )
    {
        sg_rclQueueOnJoin = false;
        nServerInfo::DeleteAll( false );
        uMenu::Message( tOutput( "$rcl_play_now_unavailable_title" ),
                        tOutput( "$rcl_play_now_unavailable", called ), 20 );
        return;
    }

    tString connectionName = best->GetConnectionName();
    unsigned int port = best->GetPort();
    tString serverName = best->GetName();
    int users = best->Users();
    int maxUsers = best->MaxUsers();

    nServerInfo::DeleteAll( false );

    con << tOutput( "$rcl_play_now_connecting", serverName, users, maxUsers );
    gLogo::SetDisplayed( false );
    sg_rclQueueOnJoin = queueOnJoin;
    sg_rclQueueConnectStart = tSysTimeFloat();
    // the connection knows the server only by its address
    gServerHistory::NameHint( connectionName, port, serverName );
    nServerInfoRedirect target( connectionName, port );
    ConnectToServer( &target );
    sg_rclQueueOnJoin = false;
}

static void sg_RclPlayFort()
{
    static const gRclPlayNowMode mode = { "fort", 4554 };
    sg_RclPlayNow( mode );
}

static void sg_RclPlaySumobar()
{
    static const gRclPlayNowMode mode = { "sumo", 4534 };
    sg_RclPlayNow( mode );
}

static void sg_RclPlayTst()
{
    static const gRclPlayNowMode mode = { "tst", 4551 };
    sg_RclPlayNow( mode );
}

// ---- the practice servers: one kind each, open to walk into ----
static const gRclPlayNowMode sg_rclPractice[] = {
    { "fort",   4595, 0, "Fort practice" },    // six a side, bots fill the teams
    { "sumo",   4552, 0, "Sumobar" },          // the beginners' sumobar
    { "dojo",   4543, 0, "Sumo bot dojo" },    // sumo against bots
    { "mazing", 4547, 4548, "Mazing" },
    { "trap",   4546, 4549, "Trap survival" },
    { "maze r", 4558, 0, "Maze runner" }       // "Maze Runner", and not "Mazing"
};
static const gRclPlayNowMode sg_rclPickup[] = {
    { "tst",  4551, 0, 0 },
    { "sumo", 4534, 0, 0 },
    { "fort", 4554, 0, 0 }
};

// how many people are on one kind of server, over every region that answered
struct gRclLobbyCount
{
    int players, servers;
};

// every region's servers of the given kinds, for the Play page to have asked
static void sg_RclLobbyTargets( gRclPlayNowMode const * modes, int count,
                                std::vector< gServerHistory::Target > & targets )
{
    for ( unsigned int i = 0; i < sizeof( sg_rclPlayNowHosts ) / sizeof( sg_rclPlayNowHosts[0] ); ++i )
        for ( int m = 0; m < count; ++m )
            for ( int second = 0; second < 2; ++second )
            {
                unsigned int const port = second ? modes[m].port2 : modes[m].port;
                if ( port )
                    targets.push_back( gServerHistory::Target( tString( sg_rclPlayNowHosts[i] ), port ) );
            }
}

// What has been heard so far from one kind's servers, every region's. Never
// waits: the Play page's asking fills it in. A server two names lead to
// counts once; one that calls itself something else (another kind on that
// port) not at all.
static gRclLobbyCount sg_RclHeardLobbies( gRclPlayNowMode const & mode )
{
    gRclLobbyCount count = { 0, 0 };
    std::vector< std::string > counted;
    for ( unsigned int i = 0; i < sizeof( sg_rclPlayNowHosts ) / sizeof( sg_rclPlayNowHosts[0] ); ++i )
        for ( int second = 0; second < 2; ++second )
        {
            unsigned int const port = second ? mode.port2 : mode.port;
            if ( !port )
                continue;
            gServerHistory::Heard const heard = gServerHistory::Counted( tString( sg_rclPlayNowHosts[i] ), port );
            std::string const address( static_cast< char const * >( heard.address ) );
            if ( !heard.Fresh() || heard.live != gServerHistory::Live_Answered ||
                 !sg_RclServerNameMatches( heard.name, mode.name ) ||
                 std::find( counted.begin(), counted.end(), address ) != counted.end() )
                continue;
            counted.push_back( address );
            count.players += heard.users;
            ++count.servers;
        }
    return count;
}

// ---- pickups wherever they run ----
// Jamie: "the thing with pickup is that it doesnt always run in the server
// rcl says it should run in ... the fort showed as empty when in fact we are
// playing here on desos ny". The pickups the community calls in Discord run
// on The Grid's servers as often as on the league's lobbies, named
// "- The Grid | discord #pickup | Fort | NY -" (gPickupName.h). The Play
// page finds them in the list of servers the browser keeps from the master
// servers (var/frommaster.srv, as it last listed and named them), asks them
// who is on along with the lobbies, and a mode's card shows the busiest of
// them while one is live. What one plays is read from the name it answers
// with, so a server that changes mode is counted for the new one.

// a server the browser's list names as a pickup, by what it is connected by
static std::vector< gServerHistory::Target > sg_rclPickupServers;

// every pickup in the browser's list, any mode
static void sg_RclFindPickups()
{
    sg_rclPickupServers.clear();
    std::ifstream in;
    if ( !tDirectories::Var().Open( in, "frommaster.srv" ) )
        return;
    std::string line, connection, name;
    unsigned int port = 0;
    while ( std::getline( in, line ) )
    {
        // the file writes "ServerEnd" with a tab after it, and line ends as the system has them
        while ( !line.empty() && ( line[ line.size() - 1 ] == '\r' || line[ line.size() - 1 ] == '\t' || line[ line.size() - 1 ] == ' ' ) )
            line.erase( line.size() - 1 );
        if ( line == "ServerBegin" )
        {
            connection.clear();
            name.clear();
            port = 0;
            continue;
        }
        if ( line == "ServerEnd" )
        {
            std::string const plain( static_cast< char const * >( tColoredString::RemoveColors( tString( name.c_str() ) ) ) );
            if ( !connection.empty() && port > 0 && port <= 65535 && gPickupName::Read( plain ).is )
                sg_rclPickupServers.push_back( gServerHistory::Target( tString( connection.c_str() ), port ) );
            continue;
        }
        std::string::size_type const tab = line.find( '\t' );
        if ( tab == std::string::npos )
            continue;
        std::string const key = line.substr( 0, tab ), value = line.substr( tab + 1 );
        if ( key == "connection" )
            connection = value;
        else if ( key == "port" )
            port = static_cast< unsigned int >( atoi( value.c_str() ) );
        else if ( key == "name" )
            name = value;
    }
}

// what is going on in one mode's pickups, from what they last answered
struct gRclPickupLive
{
    int players;            //!< on all of them
    tString host;           //!< the busiest, by what it is connected by
    unsigned int port;
    std::string label;      //!< its host as its name has it ("NY")
    int users, maxUsers;    //!< on the busiest
    tString name;           //!< its name, colour codes kept

    gRclPickupLive(): players( 0 ), port( 0 ), users( 0 ), maxUsers( 0 ){}

    //! two or more on one of them: a pickup is on
    bool Live() const { return users >= 2; }
};

static gRclPickupLive sg_RclLivePickup( char const * mode )
{
    gRclPickupLive live;
    std::vector< std::string > counted;
    for ( size_t i = 0; i < sg_rclPickupServers.size(); ++i )
    {
        gServerHistory::Target const & target = sg_rclPickupServers[i];
        gServerHistory::Heard const heard = gServerHistory::Counted( target.host, target.port );
        if ( !heard.Fresh() || heard.live != gServerHistory::Live_Answered )
            continue;
        std::string const plain( static_cast< char const * >( tColoredString::RemoveColors( heard.name ) ) );
        gPickupName::Pickup const pickup = gPickupName::Read( plain );
        std::string const address( static_cast< char const * >( heard.address ) );
        if ( !pickup.is || pickup.mode != mode ||
             std::find( counted.begin(), counted.end(), address ) != counted.end() )
            continue;
        counted.push_back( address );
        live.players += heard.users;
        if ( heard.users > live.users )
        {
            live.host = target.host;
            live.port = target.port;
            live.label = pickup.host.empty() ? plain : pickup.host;
            live.users = heard.users;
            live.maxUsers = heard.maxUsers;
            live.name = heard.name;
        }
    }
    return live;
}

static void sg_RclMaybeAutoQueue()
{
    if ( !sg_rclQueueOnJoin || sn_GetNetState() != nCLIENT )
    {
        return;
    }

    // /add is only worth sending once this connection's password answer is on
    // its way: before that the server has nobody to queue. That answer may be
    // automatic (stored credential) or typed into the prompt just now.
    double const now = tSysTimeFloat();
    bool aborted = false;
    double const answered = nAuthentication::PasswordAnswerTime( &aborted );
    if ( answered < sg_rclQueueConnectStart )
    {
        // not asked yet, or the prompt is still open; the player may take as
        // long as they like over the prompt
        if ( !nAuthentication::PasswordRequestPending() &&
             now > sg_rclQueueConnectStart + sg_rclQueueTimeout )
        {
            con << tOutput( "$rcl_queue_now_failed" );
            sg_rclQueueOnJoin = false;
        }
        return;
    }

    if ( aborted )
    {
        con << tOutput( "$rcl_queue_now_failed" );
        sg_rclQueueOnJoin = false;
        return;
    }

    if ( now < answered + sg_rclQueueAnswerDelay )
    {
        return;
    }

    for ( int i = 0; i < MAX_PLAYERS; ++i )
    {
        ePlayer * local = ePlayer::PlayerConfig( i );
        if ( !local || !local->netPlayer )
        {
            continue;
        }

        ePlayerNetID * player = local->netPlayer;
        if ( player->Owner() == sn_myNetID )
        {
            // Our answer has had a moment to reach the server, but the server
            // still has to check it with the authority. The bridge covers that
            // gap: it holds the request briefly and releases it only when
            // PLAYER_LOGIN confirms this screen name's Global ID.
            con << tOutput( "$rcl_queue_now_authenticated", local->globalID );
            // The optional argument is a presentation marker, not queue
            // authority. The fleet still waits for PLAYER_LOGIN and uses the
            // verified Global ID; the marker lets pickup chat credit the RCL
            // Game Client without changing the network protocol.
            player->Chat( tString( "/add rcl-client" ) );
            sg_rclQueueOnJoin = false;
            return;
        }
    }
}
}

bool sg_RclServerFacts( tString const & host, unsigned int port, tString & kind, tString & mode, tString & region )
{
    std::string name( static_cast< char const * >( host ) );
    std::transform( name.begin(), name.end(), name.begin(), ::tolower );

    // The league's entry points and their cities. A server that gives the
    // master servers no name of its own is listed by its number, so each
    // entry point's number is looked up once and counts as well.
    struct gRclHome
    {
        char const * host;
        char const * region;
        std::string address;
    };
    static gRclHome homes[] =
    {
        { "retrocyclesleague.com",    "london",    std::string() },
        { "de.retrocyclesleague.com", "frankfurt", std::string() },
        { "us.retrocyclesleague.com", "new york",  std::string() },
        { "au.retrocyclesleague.com", "sydney",    std::string() }
    };
    static bool looked = false;
    if ( !looked )
    {
        looked = true;
        for ( size_t i = 0; i < sizeof( homes ) / sizeof( homes[0] ); ++i )
        {
            nAddress address;
            address.SetHostname( homes[i].host );
            std::string const number( static_cast< char const * >( address.GetAddress() ) );
            if ( !number.empty() && number != "0.0.0.0" )
                homes[i].address = number;
        }
    }

    int found = -1;
    for ( size_t i = 0; i < sizeof( homes ) / sizeof( homes[0] ) && found < 0; ++i )
        if ( name == homes[i].host || ( !homes[i].address.empty() && name == homes[i].address ) )
            found = int( i );
    if ( found >= 0 )
    {
        region = homes[ found ].region;
    }
    else
    {
        // any other name under the league's; its city is not known here
        static const std::string home( ".retrocyclesleague.com" );
        if ( name.size() <= home.size() || name.compare( name.size() - home.size(), home.size(), home ) != 0 )
            return false;
    }

    for ( size_t i = 0; i < sizeof( sg_rclPractice ) / sizeof( sg_rclPractice[0] ); ++i )
    {
        if ( port == sg_rclPractice[i].port || ( sg_rclPractice[i].port2 && port == sg_rclPractice[i].port2 ) )
        {
            kind = "practice";
            std::string label( sg_rclPractice[i].label );
            std::transform( label.begin(), label.end(), label.begin(), ::tolower );
            mode = label.c_str();
        }
    }
    for ( size_t i = 0; i < sizeof( sg_rclPickup ) / sizeof( sg_rclPickup[0] ); ++i )
    {
        if ( port == sg_rclPickup[i].port )
        {
            kind = "pickup";
            mode = sg_rclPickup[i].name;
        }
    }
    return true;
}
#endif



static void StartNewMatch(){
    if (sg_currentGame)
        sg_currentGame->StartNewMatch();
    if (sn_GetNetState()!=nCLIENT){
    	if (eTeam::ongoingChallenge) {
    		int sets = sg_currentSettings->limitSet;
    		if (sets < 1) sets = 1;
            tOutput message;
            message.SetTemplateParameter(1, sets*2-1 );
            message << "$gamestate_reset_challenge";
            sn_CenterMessage(message);
    	} else {
	        sn_CenterMessage("$gamestate_reset_center");
	        sn_ConsoleOut("$gamestate_reset_console");
    	}
    }
}

static void StartNewMatch_conf(std::istream &){
    StartNewMatch();
}

static tConfItemFunc snm("START_NEW_MATCH",&StartNewMatch_conf);

// ************************************
// Challenge management
// ************************************

// start a challenge : store current game state, lock teams, and reset game ...
// end a challenge : restore previous game state and open team
static int previous_limitSet;
static void sg_startChallenge(int sets=2) {
	if (!(eTeam::ongoingChallenge)) {
		// no ongoing challenge, let start one ...
		eTeam::ongoingChallenge = true;
		previous_limitSet = sg_currentSettings->limitSet;
		sg_currentSettings->limitSet = sets;
		// lock all teams
	    for ( int i = eTeam::teams.Len()-1; i>=0; --i )
	    {
	        (eTeam::teams(i))->SetLocked( true );
	    }
	    // start the challenge
	    StartNewMatch();
	} else {
		// there's already a challenge running ...
	}
}

static eLadderLogWriter sg_startChallengeWriter("START_CHALLENGE", true);
static eLadderLogWriter sg_endChallengeWriter("END_CHALLENGE", true);

static void sg_endChallenge() {
	if (eTeam::ongoingChallenge) {
       	sg_endChallengeWriter << st_GetCurrentTime("%Y-%m-%d %H:%M:%S");
       	sg_endChallengeWriter.write();
		// end the current challenge ...
		eTeam::ongoingChallenge = false;
		sg_currentSettings->limitSet = previous_limitSet;
		// unlock all teams
	    for ( int i = eTeam::teams.Len()-1; i>=0; --i )
	    {
	        (eTeam::teams(i))->SetLocked( false );
	    }
	} else {
		// no challenge to end ...
	}
}

static void StartChallenge_conf(std::istream &s){
    // read nb sets
    REAL sets;
    s >> sets;

	if (sets<1) sets=1;

    sg_startChallenge(sets);
}

static tConfItemFunc ssc("START_CHALLENGE",&StartChallenge_conf);

static void EndChallenge_conf(std::istream &s){
    sg_endChallenge();
}

static tConfItemFunc sec("END_CHALLENGE",&EndChallenge_conf);

static eLadderLogWriter sg_ShutdownLadderLog("SHUTDOWN", true);
#ifdef DEDICATED
static void Quit_conf(std::istream &){

    if ( sg_currentGame )
    {
        sg_currentGame->NoLongerGoOn();
    }

    // mark end of recording
    tRecorder::Playback("END");
    tRecorder::Record("END");
    uMenu::quickexit = uMenu::QuickExit_Total;



    // write to ladderlog.txt the time of server shutdown
    sg_ShutdownLadderLog << st_GetCurrentTime("%Y-%m-%d %H:%M:%S %Z");
    sg_ShutdownLadderLog.write();
}

static tConfItemFunc quit_conf("QUIT",&Quit_conf);
static tConfItemFunc exit_conf("EXIT",&Quit_conf);
#endif

//  SHUTDOWN HACK BEGIN
ShutDownCounter::ShutDownCounter()
{
    isActive_ = false;
    timeout_  = 10;
}

void ShutDownCounter::Start()
{
    if (!isActive_)
        isActive_ = true;
}

void ShutDownCounter::Stop()
{
    if (isActive_)
        isActive_ = false;
}

void ShutDownCounter::Execute()
{
    if ( sg_currentGame )
    {
        sg_currentGame->NoLongerGoOn();
    }

    // mark end of recording
    tRecorder::Playback("END");
    tRecorder::Record("END");
    uMenu::quickexit = uMenu::QuickExit_Total;

    // write to ladderlog.txt the time of server shutdown
    sg_ShutdownLadderLog << st_GetCurrentTime("%Y-%m-%d %H:%M:%S %Z");
    sg_ShutdownLadderLog.write();
}

ShutDownCounter *sg_ShutDown = new ShutDownCounter();

int sg_shutdownTimeout = 10;
static tSettingItem<int> sg_shutdownTimeoutConf("SHUTDOWN_TIMEOUT", sg_shutdownTimeout);

static void sg_ShutDownParse(std::istream &s)
{
    if ( sg_currentGame )
    {
        tString params;
        s >> params;

        int timeout = sg_shutdownTimeout;
        if (params != "")
            if ((atoi(params) >= 0) && (atoi(params) != sg_shutdownTimeout))
                timeout = atoi(params);

        sg_ShutDown->SetTimeout(timeout);
        sg_ShutDown->Start();
        sn_ConsoleOut(tOutput("$shutdown_started", timeout));
    }
    else
    {
        sn_ConsoleOut(tOutput("$shutdown_failed"), 0);
    }
}
static tConfItemFunc sg_ShutDownConf("SHUTDOWN", &sg_ShutDownParse);

static void sg_ShutDownStop(std::istream &s)
{
    if (sg_ShutDown->IsActive())
    {
        sg_ShutDown->Stop();
        sn_ConsoleOut(tOutput("$shutdown_stopped"));
    }
    else
    {
        sn_ConsoleOut(tOutput("$shutdown_inactive"), 0);
    }
}
static tConfItemFunc sg_ShutDownStopConf("SHUTDOWN_STOP", &sg_ShutDownStop);
//  SHUTDOWN HACK END

void st_PrintPathInfo(tOutput &buf);

static void PlayerLogIn()
{
    ePlayer::LogIn();

    if ( sg_IngameMenu )
    {
        sg_IngameMenu->Exit();
    }

    con << tOutput( "$player_authenticate_action" );
}

void sg_DisplayVersionInfo() {
    // What support asks for, and who made this: the exact build, where the
    // player's settings are, what draws the picture. (The list of every
    // directory the engine searches used to be here too.)
    tOutput versionInfo;
    versionInfo.SetTemplateParameter( 1, sn_programVersion );
    versionInfo << "$version_info_version" << "\n";
    versionInfo << "$path_info_user_cfg" << " " << tDirectories::Var().GetReadPath("user.cfg") << "\n";
    versionInfo << "$rcl_about_graphics" << " " << gl_renderer << "\n\n";
    versionInfo << "$rcl_about_credits";

    sg_ClientFullscreenMessage("$version_info_title", versionInfo, 1000);
}

void sg_StartupPlayerMenu();

// Puts a menu's rows into the given order, top row first. Rows that are not
// named keep their order below the named ones; null entries are skipped.
static void sg_OrderMenu( uMenu & menu, std::vector< uMenuItem * > const & topToBottom )
{
    std::vector< uMenuItem * > rest;
    for ( int i = menu.NumItems()-1; i >= 0; --i )
    {
        uMenuItem * item = menu.Item(i);
        if ( std::find( topToBottom.begin(), topToBottom.end(), item ) == topToBottom.end() )
            rest.push_back( item );
    }

    while ( menu.NumItems() > 0 )
        menu.RemoveItem( menu.Item( menu.NumItems()-1 ) );

    // a menu stores its rows bottom first
    for ( int i = static_cast< int >( rest.size() )-1; i >= 0; --i )
        menu.AddItem( rest[i] );
    for ( int i = static_cast< int >( topToBottom.size() )-1; i >= 0; --i )
        if ( topToBottom[i] )
            menu.AddItem( topToBottom[i] );
}

#ifndef DEDICATED
// The quiet line at the foot of the main menu: client version and who is
// signed in. Names and tiers are shown as their owners wrote them.
static tString sg_RclStatusLine()
{
    tString status;

    tString version( sn_programVersion );
    int const rcl = version.StrPos( "rcl." );
    if ( rcl > 0 )
        version = version.SubStr( rcl );
    int const build = version.StrPos( "_" );
    if ( build > 0 )
        version = version.SubStr( 0, build );
    status << version << "  \xb7  ";

    tString const identity = ePlayer::RclIdentity();
    if ( ePlayer::RclAuthenticated() && ePlayer::RclProfileLoaded() )
    {
        tString name = ePlayer::RclDisplayName();
        if ( name.Len() <= 1 )
            name = identity.SubStr( 0, identity.StrPos( "@" ) );
        status << name << "  \xb7  ";

        tString const tier = ePlayer::RclTier();
        if ( tier.Len() > 1 )
            status << tier;
        else
            status << "#" << ePlayer::RclRank();
        status << "  \xb7  " << tOutput( "$rcl_status_elo", ePlayer::RclElo() );
    }
    else if ( ePlayer::RclAuthenticated() )
        status << tOutput( "$rcl_status_signed_in", identity );
    else if ( ePlayer::RclLoginPending() )
        // the saved sign-in is being checked while the menu is already there
        status << tOutput( "$rcl_status_signing_in", identity );
    else if ( ePlayer::RclLoginTrouble() == ePlayer::eRclLogin_Refused )
        status << tOutput( "$rcl_status_refused", identity );
    else if ( ePlayer::RclLoginTrouble() == ePlayer::eRclLogin_Unanswered )
        status << tOutput( "$rcl_status_unanswered", identity );
    else
        status << tOutput( "$rcl_status_signed_out" );

    return status;
}

// One of the player's own servers: its name and how many are on it now.
// Choosing it joins it. On the first screen it is the chip under Play, there
// only while people are on it; on the Play page it is a card.
class gRclYourServerItem: public uMenuItem
{
public:
    enum Shape
    {
        Shape_Chip,     //!< under Play on the first screen
        Shape_Card      //!< on the Play page
    };

    gRclYourServerItem( uMenu * menu, Shape shape )
    : uMenuItem( menu, tOutput() ), shape_( shape )
    {
    }

    void Show( gServerHistory::Server const & server ){ server_ = server; }
    gServerHistory::Server const & Shown() const { return server_; }

    virtual tString GetLabel(){ return Label(); }
    virtual bool OwnsRow(){ return menu->RclStyle(); }

    // drawn by the menu it is in, which knows where it goes (below)
    virtual void Render( REAL x, REAL y, REAL alpha, bool selected );

    virtual tString Help()
    {
        tOutput help;
        help.SetTemplateParameter( 1, PlayedText() );
        help.SetTemplateParameter( 2, WhenText() );
        help.SetTemplateParameter( 3, NowText() );
        help << "$rcl_your_server_help";
        return tString( help );
    }

    virtual void Enter()
    {
        // as Play Now joins: by the name the player played it under
        tString const host = server_.host;
        unsigned int const port = server_.port;
        con << tOutput( "$rcl_your_server_joining", Label() );
        gLogo::SetDisplayed( false );
        nServerInfoRedirect target( host, port );
        ConnectToServer( &target );
    }

    bool Answered() const
    {
        return server_.Fresh() && server_.live == gServerHistory::Live_Answered;
    }

    bool Populated() const
    {
        return Answered() && server_.users > 0;
    }

    // the name without its colours, as the browser lists it; the address while it has none
    tString Label() const
    {
        tString label( tColoredString::RemoveColors( server_.name, false ) );
        if ( label.Len() <= 1 )
        {
            label = server_.host;
            if ( server_.port != sn_defaultPort )
                label << ":" << server_.port;
        }
        return label;
    }

    tString Count() const
    {
        tString count;
        if ( !Answered() )
            count << "-";
        else if ( server_.users <= 0 )
            count << "empty";
        else if ( server_.maxUsers > 0 )
            count << server_.users << " / " << server_.maxUsers;
        else
            count << server_.users;
        return count;
    }

    tString PlayedText() const
    {
        double const minutes = server_.seconds / 60;
        char number[ 32 ];
        if ( minutes < 1 )
            return tString( tOutput( "$rcl_your_server_moments" ) );
        if ( minutes < 60 )
            return tString( tOutput( "$rcl_your_server_minutes", int( minutes + .5 ) ) );
        snprintf( number, sizeof( number ), minutes < 600 ? "%.1f" : "%.0f", minutes / 60 );
        return tString( tOutput( "$rcl_your_server_hours", number ) );
    }

private:
    tString WhenText() const
    {
        long long const ago = std::max( 0LL, static_cast< long long >( time( NULL ) ) - server_.last );
        int const hours = int( ago / 3600 ), days = int( ago / 86400 );
        if ( hours < 1 )
            return tString( tOutput( "$rcl_your_server_just_now" ) );
        if ( hours < 24 )
            return tString( tOutput( "$rcl_your_server_hours_ago", hours ) );
        if ( days < 2 )
            return tString( tOutput( "$rcl_your_server_yesterday" ) );
        if ( days < 14 )
            return tString( tOutput( "$rcl_your_server_days_ago", days ) );
        if ( days < 60 )
            return tString( tOutput( "$rcl_your_server_weeks_ago", days / 7 ) );
        return tString( tOutput( "$rcl_your_server_months_ago", days / 30 ) );
    }

    tString NowText() const
    {
        if ( !server_.Fresh() || server_.live == gServerHistory::Live_Unknown )
            return tString( tOutput( "$rcl_your_server_asking" ) );
        if ( server_.live == gServerHistory::Live_Silent )
            return tString( tOutput( "$rcl_your_server_silent" ) );
        if ( server_.users <= 0 )
            return tString( tOutput( "$rcl_your_server_empty" ) );
        if ( server_.maxUsers > 0 )
            return tString( tOutput( "$rcl_your_server_playing", server_.users, server_.maxUsers ) );
        return tString( tOutput( "$rcl_your_server_playing_open", server_.users ) );
    }

    Shape shape_;
    gServerHistory::Server server_;
};

// ---- cards, as the server browser draws its own ----
namespace
{
// logical pixels
REAL const sg_rclCardHeight = 100;
REAL const sg_rclCardLeast  = 280;      // narrower than this, a row holds one card fewer
REAL const sg_rclCardGap    = 14;
REAL const sg_rclCardRowGap = 12;
REAL const sg_rclHeadingPx  = 36;       // a section's heading
REAL const sg_rclHeadingGap = 22;       // over a heading that follows cards
REAL const sg_rclSpacerPx   = 14;

uRclTheme::Color const sg_rclCardColor = { .165f, .172f, .180f };   // a card at rest, between the page and a control
uRclTheme::Color const sg_rclQuietText = { .470f, .478f, .486f };

// One card: its title, under it how many are on (lit while anyone is) and on
// the right a quiet note. The edges are field coordinates.
void sg_RclCard( REAL left, REAL top, REAL right, REAL bottom, char const * title, char const * count,
                 bool lit, char const * note, bool selected, REAL alpha )
{
    uRclTheme::FillRect( left, top, right, bottom, selected ? uRclTheme::surfaceRaised : sg_rclCardColor, alpha, 6 );
    if ( selected )
        uRclTheme::FrameRect( left, top, right, bottom, 2, uRclTheme::accent, alpha );

    REAL const textLeft = left + uRclTheme::W( 18 ), textRight = right - uRclTheme::W( 18 );
    uRclTheme::Text( textLeft, top - uRclTheme::H( 30 ), 16, 500, uRclTheme::textPrimary, alpha, title,
                     -1, textRight - textLeft );

    REAL const lineY = bottom + uRclTheme::H( 32 );
    REAL used = 0;
    if ( count && *count )
    {
        uRclTheme::Text( textLeft, lineY, 14.5f, 500, lit ? uRclTheme::accent : uRclTheme::textSecondary,
                         alpha, count );
        used = uRclTheme::TextWidth( count, 14.5f, 500 ) + uRclTheme::W( 16 );
    }
    REAL const room = textRight - textLeft - used;
    if ( note && *note && room > uRclTheme::W( 40 ) )
        uRclTheme::Text( textRight, lineY, 12.5f, 400, sg_rclQuietText, alpha, note, 1, room );
}
}

// The Play page: every way into a game, as cards under four headings. It is
// there at once; how many are on each fills in as the servers answer, asked
// the way the main menu asks after the player's favourites and never waited
// on. Choosing a card does what the old Play Now and Queue Now rows did.
class gRclPlayMenu: public uMenu
{
public:
    gRclPlayMenu()
    : uMenu( tOutput( "$rcl_play_text" ), false ), shownFor_( -1 ), listFor_( -1 )
    {
        SetStyle( uMenuStyle_RclFull );
        SetKeyHint( tString( "enter join  \xb7  arrows move  \xb7  esc back" ) );

        // the pickups are found in the browser's list: a new one is asked
        // for when that is a few minutes old, and taken in when it comes
        gMasterFetch::Frame();
        gMasterFetch::StartIfOlder( 300 );
        FindTargets();
    }

    ~gRclPlayMenu()
    {
        // what was being asked is given up, and the shared server list left empty
        gServerHistory::CountLeaves();
    }

    //! where the card of row index is with its middle at y; false for a row that is no card
    bool CardEdges( int index, REAL y, REAL & left, REAL & top, REAL & right, REAL & bottom ) const;

    //! how much of a card with these edges shows: it thins out as it leaves the list
    REAL CardShows( REAL top, REAL bottom ) const;

protected:
    virtual REAL YPos( int num );
    virtual REAL ItemRowHalf( int index );
    virtual bool ItemContainsX( int index, REAL mouseX );
    virtual void OnRender();
    virtual void RenderExtras( REAL alpha );
    virtual void HandleEvent( SDL_Event event );

private:
    //! where a row lies and what it is
    struct Slot
    {
        REAL top, height;   // from the top of the list's content, in field units
        REAL left, right;
        int row, col;       // for the arrow keys
        bool card;
    };

    void Layout();                      //!< places every row, in this frame's units
    bool Step( int rows, int cols );    //!< moves the selection over the cards; false if there is none that way
    void ShowYours();                   //!< what was last heard, onto the player's own servers' cards

    std::vector< Slot > slots_;         //!< one for every row, by its index
    std::vector< gServerHistory::Target > targets_;
    int shownFor_;                      //!< the history's generation the cards of the player's servers show
    int listFor_;                       //!< the master servers' list (gMasterFetch) the pickups were found in

    void FindTargets();                 //!< the servers to ask who is on: pickups wherever they run, then the lobbies
};

// a heading over a stretch of cards (or, without words, room under the last); never selected
class gRclPlayHeading: public uMenuItem
{
public:
    gRclPlayHeading( uMenu * menu, char const * label )
    : uMenuItem( menu, tOutput() ), label_( label ? label : "" )
    {
    }

    bool Spacer() const { return label_.empty(); }

    virtual bool IsSelectable(){ return false; }
    virtual bool OwnsRow(){ return true; }

    virtual void Render( REAL x, REAL y, REAL alpha, bool selected )
    {
        (void)selected;
        if ( Spacer() )
            return;
        // where the menu slid the row to as it entered
        REAL const slide = x - uRclTheme::LabelX();
        uRclTheme::Text( uRclTheme::RowLeft() + slide, y - uRclTheme::H( 4 ), 13, 500, uRclTheme::textSecondary,
                         alpha, tString( tOutput( label_.c_str() ) ) );
    }

private:
    std::string label_;     //!< the name of its language string
};

// One kind of the league's servers, counted over every region: a practice
// server to walk into, or a pickup lobby to queue in. Choosing it joins the
// fullest of the kind among the nearest, as Play Now and Queue Now did.
class gRclLobbyCard: public uMenuItem
{
public:
    gRclLobbyCard( uMenu * menu, gRclPlayNowMode const & mode, bool queue, char const * title,
                   char const * help, char const * note )
    : uMenuItem( menu, tOutput( help ) ), mode_( mode ), queue_( queue ), title_( title ),
      note_( note ? note : "" )
    {
    }

    virtual tString GetLabel(){ return tString( title_ ); }
    virtual bool OwnsRow(){ return true; }

    // while a pickup is on, what choosing the card joins: that server, by its name
    virtual tString Help()
    {
        if ( queue_ )
        {
            gRclPickupLive const live = sg_RclLivePickup( mode_.name );
            if ( live.Live() )
                return tColoredString::RemoveColors( live.name );
        }
        return uMenuItem::Help();
    }

    virtual void Render( REAL x, REAL y, REAL alpha, bool selected )
    {
        gRclPlayMenu * const page = dynamic_cast< gRclPlayMenu * >( menu );
        REAL left, top, right, bottom;
        if ( !page || !page->CardEdges( GetID(), y, left, top, right, bottom ) )
            return;
        alpha *= page->CardShows( top, bottom );
        if ( alpha <= .01f )
            return;
        REAL const slide = x - uRclTheme::LabelX();

        // a pickup on wherever it runs: where, and how many are on it
        if ( queue_ )
        {
            gRclPickupLive const live = sg_RclLivePickup( mode_.name );
            if ( live.Live() )
            {
                tString where( live.label.c_str() );
                where << " \xb7 " << live.users;
                if ( live.maxUsers > 0 )
                    where << "/" << live.maxUsers;
                sg_RclCard( left + slide, top, right + slide, bottom, tString( title_ ), where, true,
                            tString(), selected, alpha );
                return;
            }
        }

        gRclLobbyCount const count = sg_RclHeardLobbies( mode_ );
        tString counted;
        if ( count.servers <= 0 )
            counted << "-";
        else if ( count.players <= 0 )
            counted << tOutput( "$rcl_play_empty" );
        else
            counted << tOutput( "$rcl_play_playing", count.players );

        // a pickup says first what it needs; Queue Now asks for a sign-in before it joins
        tString note;
        if ( queue_ && !sg_RclHasIdentity() )
            note << tOutput( "$rcl_play_needs_sign_in" );
        else if ( !note_.empty() )
            note << tOutput( note_.c_str() );

        sg_RclCard( left + slide, top, right + slide, bottom, tString( title_ ), counted, count.players > 0,
                    note, selected, alpha );
    }

    virtual void Enter()
    {
        // a pickup that is on: that server, to play or to watch
        if ( queue_ )
        {
            gRclPickupLive const live = sg_RclLivePickup( mode_.name );
            if ( live.Live() )
            {
                con << tOutput( "$rcl_play_now_connecting", live.name, live.users, live.maxUsers );
                gServerHistory::CountLeaves();
                gLogo::SetDisplayed( false );
                gServerHistory::NameHint( live.host, live.port, live.name );
                nServerInfoRedirect target( live.host, live.port );
                ConnectToServer( &target );
                return;
            }
        }
        sg_RclPlayNow( mode_, queue_ );
    }

private:
    gRclPlayNowMode mode_;
    bool queue_;            //!< a pickup: joining asks for its draft queue
    tOutput title_;
    std::string note_;      //!< the name of its language string, if it has a note
};

// a way into a game that is not a server: a local one, or the list of every server
class gRclPlayCard: public uMenuItem
{
public:
    gRclPlayCard( uMenu * menu, char const * title, char const * help, char const * note, FUNCPTR func )
    : uMenuItem( menu, tOutput( help ) ), title_( title ), note_( note ), func_( func )
    {
    }

    virtual tString GetLabel(){ return tString( title_ ); }
    virtual bool OwnsRow(){ return true; }

    virtual void Render( REAL x, REAL y, REAL alpha, bool selected )
    {
        gRclPlayMenu * const page = dynamic_cast< gRclPlayMenu * >( menu );
        REAL left, top, right, bottom;
        if ( !page || !page->CardEdges( GetID(), y, left, top, right, bottom ) )
            return;
        alpha *= page->CardShows( top, bottom );
        if ( alpha <= .01f )
            return;
        REAL const slide = x - uRclTheme::LabelX();
        sg_RclCard( left + slide, top, right + slide, bottom, tString( title_ ), NULL, false,
                    tString( note_ ), selected, alpha );
    }

    virtual void Enter()
    {
        (*func_)();
    }

private:
    tOutput title_, note_;
    FUNCPTR func_;
};

void gRclPlayMenu::Layout()
{
    int const count = items.Len();
    slots_.resize( count );

    // as many cards side by side as fit, five at most, all as wide
    REAL const left = uRclTheme::RowLeft(), right = uRclTheme::RowRight();
    REAL const gap = uRclTheme::W( sg_rclCardGap );
    int const columns = std::max( 1, std::min( 5, int( ( right - left + gap ) / ( uRclTheme::W( sg_rclCardLeast ) + gap ) ) ) );
    REAL const width = ( right - left - ( columns - 1 ) * gap ) / columns;
    REAL const cardHeight = uRclTheme::H( sg_rclCardHeight );

    // top to bottom (rows are stored bottom first): a heading across the
    // page, then its cards in rows
    REAL cursor = 0;
    int row = -1, col = columns;
    bool cards = false;
    for ( int i = count - 1; i >= 0; --i )
    {
        Slot & slot = slots_[i];
        gRclPlayHeading * const heading = dynamic_cast< gRclPlayHeading * >( items(i) );
        if ( heading )
        {
            if ( cards )
                cursor += cardHeight + ( heading->Spacer() ? 0 : uRclTheme::H( sg_rclHeadingGap ) );
            cards = false;
            slot.top = cursor;
            slot.height = uRclTheme::H( heading->Spacer() ? sg_rclSpacerPx : sg_rclHeadingPx );
            slot.left = left;
            slot.right = right;
            slot.row = ++row;
            slot.col = 0;
            slot.card = false;
            cursor += slot.height;
            col = columns;
            continue;
        }

        if ( col >= columns )
        {
            if ( cards )
                cursor += cardHeight + uRclTheme::H( sg_rclCardRowGap );
            ++row;
            col = 0;
        }
        slot.top = cursor;
        slot.height = cardHeight;
        slot.left = left + col * ( width + gap );
        slot.right = slot.left + width;
        slot.row = row;
        slot.col = col++;
        slot.card = true;
        cards = true;
    }
}

REAL gRclPlayMenu::YPos( int num )
{
    if ( num >= 0 && num < int( slots_.size() ) && int( slots_.size() ) == items.Len() )
    {
        Slot const & slot = slots_[ num ];
        return yOffset - uRclTheme::RowPitch() * .5f - slot.top - slot.height * .5f;
    }
    return uMenu::YPos( num );
}

REAL gRclPlayMenu::ItemRowHalf( int index )
{
    if ( index >= 0 && index < int( slots_.size() ) )
        return slots_[ index ].height * .5f;
    return uMenu::ItemRowHalf( index );
}

bool gRclPlayMenu::ItemContainsX( int index, REAL mouseX )
{
    if ( index < 0 || index >= int( slots_.size() ) )
        return true;
    return mouseX >= slots_[ index ].left && mouseX <= slots_[ index ].right;
}

bool gRclPlayMenu::CardEdges( int index, REAL y, REAL & left, REAL & top, REAL & right, REAL & bottom ) const
{
    if ( index < 0 || index >= int( slots_.size() ) || !slots_[ index ].card )
        return false;
    Slot const & slot = slots_[ index ];
    left = slot.left;
    right = slot.right;
    top = y + slot.height * .5f;
    bottom = y - slot.height * .5f;
    return true;
}

REAL gRclPlayMenu::CardShows( REAL top, REAL bottom ) const
{
    // by its edge and not its middle, as the browser's cards do
    REAL const band = uRclTheme::RowPitch() * .5f;
    REAL shows = 1;
    if ( top > menuTop )
        shows *= std::max( 0.0f, 1 - ( top - menuTop ) / band );
    if ( bottom < menuBot )
        shows *= std::max( 0.0f, 1 - ( menuBot - bottom ) / band );
    return shows;
}

bool gRclPlayMenu::Step( int rows, int cols )
{
    if ( selected < 0 || selected >= int( slots_.size() ) || int( slots_.size() ) != items.Len() )
        return false;
    Slot const & at = slots_[ selected ];

    int best = -1;
    if ( cols )
    {
        for ( int i = items.Len() - 1; i >= 0; --i )
            if ( slots_[i].row == at.row && slots_[i].col == at.col + cols && items(i)->IsSelectable() )
                best = i;
    }
    else
    {
        // the nearest row that way with a card in it, and in it the column nearest this one
        int nearRow = 1 << 30, nearCol = 1 << 30;
        for ( int i = items.Len() - 1; i >= 0; --i )
        {
            if ( !items(i)->IsSelectable() )
                continue;
            int const away = ( slots_[i].row - at.row ) * rows;
            if ( away <= 0 )
                continue;
            int const aside = slots_[i].col > at.col ? slots_[i].col - at.col : at.col - slots_[i].col;
            if ( away < nearRow || ( away == nearRow && aside < nearCol ) )
            {
                best = i;
                nearRow = away;
                nearCol = aside;
            }
        }
    }
    if ( best < 0 )
        return false;

    selected = best;
    mouseSelection_ = -1;
    MenuSound( Sound_Move );
    return true;
}

void gRclPlayMenu::ShowYours()
{
    if ( gServerHistory::Generation() == shownFor_ )
        return;
    shownFor_ = gServerHistory::Generation();

    // the cards stay where they were when the page opened; only what they say changes
    std::vector< gServerHistory::Server > const servers = gServerHistory::Favourites();
    for ( int i = items.Len() - 1; i >= 0; --i )
    {
        gRclYourServerItem * const card = dynamic_cast< gRclYourServerItem * >( items(i) );
        if ( !card )
            continue;
        for ( size_t k = 0; k < servers.size(); ++k )
            if ( servers[k].port == card->Shown().port && servers[k].host == card->Shown().host )
                card->Show( servers[k] );
    }
}

void gRclPlayMenu::FindTargets()
{
    // The pickups the browser's list knows of wherever they run, then
    // every region's pickup lobbies and practice servers. In this order:
    // an asking that runs out of time before the end of a long list has
    // asked the pickups first.
    listFor_ = gMasterFetch::Generation();
    sg_RclFindPickups();
    targets_ = sg_rclPickupServers;
    sg_RclLobbyTargets( sg_rclPickup, sizeof( sg_rclPickup ) / sizeof( sg_rclPickup[0] ), targets_ );
    sg_RclLobbyTargets( sg_rclPractice, sizeof( sg_rclPractice ) / sizeof( sg_rclPractice[0] ), targets_ );
}

void gRclPlayMenu::OnRender()
{
    uMenu::OnRender();

    // a new list of servers from the master servers: the pickups in it are asked too
    gMasterFetch::Frame();
    if ( listFor_ != gMasterFetch::Generation() )
        FindTargets();

    gServerHistory::CountFrame( gServerHistory::Asker_PlayPage, targets_ );
    ShowYours();

    // the rows are measured in the window's own units, so they are placed every frame
    Layout();

    // A card is taller than the room the menu keeps for a row: the one the
    // keys chose is brought into the list whole.
    if ( mouseSelection_ != selected && selected >= 0 && selected < int( slots_.size() ) )
    {
        REAL const margin = uRclTheme::H( 10 );
        REAL const y = YPos( selected ), half = slots_[ selected ].height * .5f;
        if ( y - half < menuBot + margin )
            yOffset += menuBot + margin - ( y - half );
        else if ( y + half > menuTop - margin )
            yOffset -= ( y + half ) - ( menuTop - margin );
    }
}

void gRclPlayMenu::RenderExtras( REAL alpha )
{
    // the chosen card's help over the keys; a page across the window has no
    // help of the theme's at its foot
    if ( selected < 0 || selected >= items.Len() )
        return;
    tString const help = items[ selected ]->Help();
    uRclTheme::Paragraph( uRclTheme::X( uRclTheme::MarginPx() ), uRclTheme::Y( uRclTheme::LogicalHeight() - 76 ),
                          uRclTheme::W( std::min( REAL( 900 ), uRclTheme::ColumnPx() ) ), 14, 400,
                          uRclTheme::textSecondary, alpha, help, 2 );
}

void gRclPlayMenu::HandleEvent( SDL_Event event )
{
    if ( event.type == SDL_KEYDOWN )
    {
        switch ( event.key.keysym.sym )
        {
        case SDLK_LEFT:
        case SDLK_RIGHT:
            Step( 0, event.key.keysym.sym == SDLK_RIGHT ? 1 : -1 );
            return;
        case SDLK_UP:
        case SDLK_DOWN:
            Step( event.key.keysym.sym == SDLK_DOWN ? 1 : -1, 0 );
            return;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
        case SDLK_SPACE:
            // a card may hand the network to Play Now, the browser or a
            // game: the shared server list is theirs first
            gServerHistory::CountLeaves();
            break;
        default:
            break;
        }
    }
    else if ( event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT &&
              sr_screenWidth > 0 && sr_screenHeight > 0 &&
              ItemAt( 2.0f * event.button.x / sr_screenWidth - 1.0f,
                      1.0f - 2.0f * event.button.y / sr_screenHeight ) >= 0 )
        gServerHistory::CountLeaves();

    uMenu::HandleEvent( event );
}

static void sg_RclServers();

// Play, from the first screen
static void sg_RclPlayPage()
{
    gRclPlayMenu page;

    // top to bottom here; the menu keeps its rows the other way round, so
    // they are turned at the end

    std::vector< gServerHistory::Server > const yours = gServerHistory::Favourites();
    if ( !yours.empty() )
    {
        tNEW( gRclPlayHeading )( &page, "$rcl_play_section_yours" );
        for ( size_t i = 0; i < yours.size(); ++i )
        {
            gRclYourServerItem * const card = tNEW( gRclYourServerItem )( &page, gRclYourServerItem::Shape_Card );
            card->Show( yours[i] );
        }
    }

    // the practice servers (not the sumo bot dojo: retired on 2026-10-07)
    struct Practice
    {
        int kind;   // in sg_rclPractice
        char const * title, * help, * note;
    };
    static Practice const practice[] =
    {
        { 0, "$rcl_practice_fort_text",    "$rcl_practice_fort_help",    "$rcl_practice_fort_note" },
        { 1, "$rcl_practice_sumobar_text", "$rcl_practice_sumobar_help", "$rcl_practice_sumobar_note" },
        { 3, "$rcl_practice_mazing_text",  "$rcl_practice_mazing_help",  NULL },
        { 4, "$rcl_practice_trap_text",    "$rcl_practice_trap_help",    NULL },
        { 5, "$rcl_practice_maze_text",    "$rcl_practice_maze_help",    NULL }
    };
    tNEW( gRclPlayHeading )( &page, "$rcl_play_section_practice" );
    for ( size_t i = 0; i < sizeof( practice ) / sizeof( practice[0] ); ++i )
        tNEW( gRclLobbyCard )( &page, sg_rclPractice[ practice[i].kind ], false,
                               practice[i].title, practice[i].help, practice[i].note );

    // the pickup lobbies: joining one asks for its draft queue
    tNEW( gRclPlayHeading )( &page, "$rcl_play_section_pickups" );
    tNEW( gRclLobbyCard )( &page, sg_rclPickup[0], true, "$rcl_play_now_tst_text", "$rcl_queue_now_tst_help", NULL );
    tNEW( gRclLobbyCard )( &page, sg_rclPickup[1], true, "$rcl_play_now_sumobar_text", "$rcl_queue_now_sumobar_help", NULL );
    tNEW( gRclLobbyCard )( &page, sg_rclPickup[2], true, "$rcl_play_now_fort_text", "$rcl_queue_now_fort_help", NULL );

    tNEW( gRclPlayHeading )( &page, "$rcl_play_section_more" );
    tNEW( gRclPlayCard )( &page, "$rcl_play_local_text", "$rcl_practice_help", "$rcl_play_local_note",
                          &sg_SinglePlayerGame );
    tNEW( gRclPlayCard )( &page, "$rcl_play_browser_text", "$network_menu_help", "$rcl_play_browser_note",
                          &sg_RclServers );
    // curved trails, tried on a floor of their own
    tNEW( gRclPlayCard )( &page, "$rcl_curve_lab_text", "$rcl_curve_lab_help", "$rcl_curve_lab_note",
                          &sg_CurveLab );

    // room under the last row, so the last cards clear the end of the list
    tNEW( gRclPlayHeading )( &page, NULL );

    page.ReverseItems();
    page.Enter();
}

// the signed-in player's own page on the league's site; there only while someone is signed in
class gRclPlayerPageItem: public uMenuItemFunction
{
public:
    explicit gRclPlayerPageItem( uMenu * menu )
    : uMenuItemFunction( menu, "$rcl_player_page_text", "$rcl_player_page_help", &gLeague::OpenPlayerPage )
    {
    }

    virtual bool IsSelectable(){ return gLeague::HasPlayerPage(); }

    virtual void Render( REAL x, REAL y, REAL alpha, bool selected )
    {
        if ( gLeague::HasPlayerPage() )
            uMenuItemFunction::Render( x, y, alpha, selected );
    }
};

// League, from the first screen: the ladders, the events and the player's own page
static void sg_RclLeaguePage()
{
    uMenu page( "$rcl_league_text" );
    page.SetStyle( uMenuStyle_RclPanel );

    std::vector< uMenuItem * > rows;
    rows.push_back( tNEW( uMenuItemFunction )( &page, "$rcl_leaderboards_text", "$rcl_leaderboards_help",
                                               &gLeague::LeaderboardMenu ) );
    rows.push_back( tNEW( uMenuItemFunction )( &page, "$rcl_events_text", "$rcl_events_help",
                                               &gLeague::EventsMenu ) );
    rows.push_back( tNEW( gRclPlayerPageItem )( &page ) );
    sg_OrderMenu( page, rows );
    page.Enter();
}

// A server's name short enough for a line of copy: without its colours,
// without the league's "RCL" in front, and without a short last part after a
// bar, which is where names keep their city ("RCL Fort Practice | Frankfurt"
// is "Fort Practice"). The rest stays as its owner wrote it.
static tString sg_RclShortServerName( tString const & name )
{
    std::string const plain( static_cast< char const * >( tColoredString::RemoveColors( name, false ) ) );
    std::string text( plain );
    auto const trim = []( std::string & s )
    {
        while ( !s.empty() && ( s[0] == ' ' || s[0] == '|' ) )
            s.erase( 0, 1 );
        while ( !s.empty() && ( s[ s.size() - 1 ] == ' ' || s[ s.size() - 1 ] == '|' ) )
            s.erase( s.size() - 1 );
    };
    trim( text );

    std::string lower( text );
    std::transform( lower.begin(), lower.end(), lower.begin(), ::tolower );
    if ( lower.compare( 0, 4, "rcl " ) == 0 || lower.compare( 0, 4, "rcl|" ) == 0 )
    {
        text.erase( 0, 3 );
        trim( text );
    }

    std::string::size_type const bar = text.rfind( '|' );
    if ( bar != std::string::npos && bar > 0 )
    {
        std::string last( text.substr( bar + 1 ) ), first( text.substr( 0, bar ) );
        trim( last );
        trim( first );
        if ( !last.empty() && last.size() <= 12 && !first.empty() )
            text = first;
    }

    return tString( text.empty() ? plain.c_str() : text.c_str() );
}

// the first screen, in logical pixels
namespace
{
REAL const sg_heroPlayWidth    = 400;
REAL const sg_heroPlayHeight   = 104;
REAL const sg_heroPlayFromFoot = 252;   // from the window's foot to Play's
REAL const sg_heroChipHeight   = 40;
REAL const sg_heroChipPad      = 16;
REAL const sg_heroChipText     = 15;
REAL const sg_heroWordSize     = 21;
REAL const sg_heroWordGap      = 40;
REAL const sg_heroWordReach    = 20;    // over and under a word, for the mouse
}

// The first screen, out of a game, has no rail. The scene goes across the
// window, the league stands on the right, and low on the left is a line of
// what is going on, one big Play button and a short row of words. While one
// of the player's own servers has people on it, a chip under Play joins it.
// In a game the main menu is the plain panel it always was.
class gMainMenu: public uMenu
{
public:
    gMainMenu( const tOutput & title, bool status )
    : uMenu( title, false ), status_( status ), play_( NULL ), chip_( NULL ),
      shownFor_( -1 ), chipShown_( false ), lastWord_( 0 ),
      left_( 0 ), liveY_( 0 ), playTop_( 0 ), playBottom_( 0 ), chipTop_( 0 ), chipBottom_( 0 ),
      chipRight_( 0 ), wordsY_( 0 )
    {
    }

    ~gMainMenu()
    {
        if ( status_ )
            gServerHistory::MainMenuLeaves();

        // the menu deletes the rows it has; the chip is not among them while it is hidden
        if ( chip_ && chip_->GetID() < 0 )
            delete chip_;
    }

    //! The first screen's rows, top to bottom: Play, the chip, then the
    //! words. The chip is in the menu only while it has a server to show.
    void SetHero( std::vector< uMenuItem * > const & rows, gRclYourServerItem * chip )
    {
        rows_ = rows;
        chip_ = chip;
        play_ = rows.empty() ? NULL : rows.front();
        words_.clear();
        for ( size_t i = 1; i < rows.size(); ++i )
            if ( rows[i] != chip )
                words_.push_back( rows[i] );
        chipShown_ = chip_ && chip_->GetID() >= 0;
        shownFor_ = -1;
        SyncChip();
        Measure();
    }

    //! where one of the first screen's rows is this frame, in field coordinates
    void Edges( uMenuItem const * item, REAL & left, REAL & top, REAL & right, REAL & bottom ) const
    {
        left = right = top = bottom = 0;
        if ( item == play_ )
        {
            left = uRclTheme::X( left_ );
            right = uRclTheme::X( left_ + sg_heroPlayWidth );
            top = uRclTheme::Y( playTop_ );
            bottom = uRclTheme::Y( playBottom_ );
        }
        else if ( item && item == chip_ )
        {
            left = uRclTheme::X( left_ );
            right = uRclTheme::X( chipRight_ );
            top = uRclTheme::Y( chipTop_ );
            bottom = uRclTheme::Y( chipBottom_ );
        }
        else
        {
            // a word, with half the gap on either side so the row has no holes for the mouse
            int const word = Word( item );
            if ( word < 0 || word >= int( wordLeft_.size() ) )
                return;
            left = uRclTheme::X( wordLeft_[ word ] - sg_heroWordGap * .5f );
            right = uRclTheme::X( wordRight_[ word ] + sg_heroWordGap * .5f );
            top = uRclTheme::Y( wordsY_ - sg_heroWordReach );
            bottom = uRclTheme::Y( wordsY_ + sg_heroWordReach );
        }
    }

    //! Draws one of the first screen's rows. slide is how far the menu slid
    //! it as it entered.
    void DrawHero( uMenuItem * item, REAL slide, REAL alpha, bool selected )
    {
        if ( item == play_ )
            DrawPlay( slide, alpha, selected );
        else if ( item && item == chip_ )
            DrawChip( slide, alpha, selected );
        else
            DrawWord( Word( item ), slide, alpha, selected );
    }

protected:
    virtual REAL YPos( int num )
    {
        if ( !Hero() || num < 0 || num >= items.Len() )
            return uMenu::YPos( num );
        REAL left, top, right, bottom;
        Edges( items[ num ], left, top, right, bottom );
        return ( top + bottom ) * .5f;
    }

    virtual REAL ItemRowHalf( int index )
    {
        if ( !Hero() || index < 0 || index >= items.Len() )
            return uMenu::ItemRowHalf( index );
        REAL left, top, right, bottom;
        Edges( items[ index ], left, top, right, bottom );
        return ( top - bottom ) * .5f;
    }

    virtual bool ItemContainsX( int index, REAL mouseX )
    {
        if ( !Hero() || index < 0 || index >= items.Len() )
            return true;
        REAL left, top, right, bottom;
        Edges( items[ index ], left, top, right, bottom );
        return mouseX >= left && mouseX <= right;
    }

    virtual void OnRender()
    {
        uMenu::OnRender();
        if ( status_ )
        {
            SetFootnote( sg_RclStatusLine() );
            gLeague::Poll();
            gServerHistory::MainMenuFrame();
        }
        if ( Hero() )
        {
            SyncChip();
            Measure();
            live_ = LiveLine();
            int const word = selected >= 0 && selected < items.Len() ? Word( items[ selected ] ) : -1;
            if ( word >= 0 )
                lastWord_ = word;
            // the rows are placed, not scrolled: the list's offset is not left to wander
            yOffset = menuTop;
        }
    }

    virtual void RenderExtras( REAL alpha )
    {
        if ( status_ )
            gLeague::DrawHome( alpha );
        if ( Hero() && live_.Len() > 1 )
            uRclTheme::Text( uRclTheme::X( left_ ), uRclTheme::Y( liveY_ ), 17, 400, uRclTheme::textSecondary,
                             alpha, live_, -1, uRclTheme::W( uRclTheme::ColumnPx() ) );
    }

    virtual void HandleEvent( SDL_Event event )
    {
        if ( status_ )
        {
            // Whatever may choose a row (or a card beside them) may hand the
            // network to the browser or Play Now: the servers' list is left
            // to them first.
            bool const click = event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT;
            bool const key = event.type == SDL_KEYDOWN &&
                             ( event.key.keysym.sym == SDLK_RETURN || event.key.keysym.sym == SDLK_KP_ENTER ||
                               event.key.keysym.sym == SDLK_SPACE );
            if ( click || key )
                gServerHistory::MainMenuLeaves();

            if ( click && sr_screenWidth > 0 && sr_screenHeight > 0 &&
                 gLeague::HomeClick( 2.0f * event.button.x / sr_screenWidth - 1.0f,
                                     1.0f - 2.0f * event.button.y / sr_screenHeight ) )
                return;
        }
        if ( Hero() && event.type == SDL_KEYDOWN && HeroKey( event.key.keysym.sym ) )
            return;
        uMenu::HandleEvent( event );
    }

private:
    bool Hero() const { return play_ != NULL; }

    // a row's place in the row of words; -1 for any other row
    int Word( uMenuItem const * item ) const
    {
        for ( size_t i = 0; i < words_.size(); ++i )
            if ( words_[i] == item )
                return int( i );
        return -1;
    }

    // The arrows: up and down between Play, the chip and the row of words,
    // left and right along the words. False for any other key.
    bool HeroKey( int key )
    {
        if ( key != SDLK_UP && key != SDLK_DOWN && key != SDLK_LEFT && key != SDLK_RIGHT )
            return false;

        uMenuItem * const at = selected >= 0 && selected < items.Len() ? items[ selected ] : NULL;
        int const word = Word( at );
        bool const chip = chipShown_ && chip_ && chip_->GetID() >= 0;
        uMenuItem * const back = words_.empty() ? NULL : words_[ std::min( lastWord_, int( words_.size() ) - 1 ) ];
        uMenuItem * to = NULL;
        switch ( key )
        {
        case SDLK_UP:
            if ( word >= 0 )
                to = chip ? chip_ : play_;
            else if ( at && at == chip_ )
                to = play_;
            break;
        case SDLK_DOWN:
            if ( at == play_ )
                to = chip ? chip_ : back;
            else if ( at && at == chip_ )
                to = back;
            break;
        default:
            if ( word >= 0 )
            {
                int const next = word + ( key == SDLK_RIGHT ? 1 : -1 );
                if ( next >= 0 && next < int( words_.size() ) )
                    to = words_[ next ];
            }
            break;
        }

        if ( to && to != at && to->GetID() >= 0 )
        {
            selected = to->GetID();
            mouseSelection_ = -1;
            MenuSound( Sound_Move );
        }
        return true;
    }

    // Shows the chip while one of the player's servers has people on it, for
    // the one with the most; the selection stays on the row it was on, or
    // goes to Play when the chip it was on leaves.
    void SyncChip()
    {
        if ( !chip_ || gServerHistory::Generation() == shownFor_ )
            return;
        shownFor_ = gServerHistory::Generation();

        // the favourites come with those that have players first
        std::vector< gServerHistory::Server > const servers = gServerHistory::Favourites();
        bool const populated = !servers.empty() && servers[0].Fresh() &&
                               servers[0].live == gServerHistory::Live_Answered && servers[0].users > 0;
        if ( populated )
            chip_->Show( servers[0] );
        if ( populated == chipShown_ )
            return;

        uMenuItem * const was = selected >= 0 && selected < items.Len() ? items[ selected ] : NULL;
        std::vector< uMenuItem * > rows( rows_ );
        if ( !populated )
        {
            if ( chip_->GetID() >= 0 )
                RemoveItem( chip_ );
            std::replace( rows.begin(), rows.end(), static_cast< uMenuItem * >( chip_ ),
                          static_cast< uMenuItem * >( NULL ) );
        }
        sg_OrderMenu( *this, rows );
        chipShown_ = populated;
        mouseSelection_ = -1;
        if ( was && was->GetID() >= 0 )
            selected = was->GetID();
        else if ( play_ )
            selected = play_->GetID();
    }

    // the chip's words and how wide each is, in logical pixels; the name gets what room is left
    void ChipText( tString & join, tString & name, tString & tail, REAL & joinW, REAL & nameW, REAL & tailW ) const
    {
        REAL const unit = uRclTheme::W( 1 );
        join = tString( tOutput( "$rcl_home_join" ) );
        name = chip_ ? chip_->Label() : tString();
        tail = tString( "  \xb7  " );
        if ( chip_ )
            tail << chip_->Count();
        joinW = uRclTheme::TextWidth( join, sg_heroChipText, 500 ) / unit;
        tailW = uRclTheme::TextWidth( tail, sg_heroChipText, 500 ) / unit;
        REAL const room = uRclTheme::ColumnPx() - 2 * sg_heroChipPad - joinW - 8 - tailW;
        nameW = std::max( REAL( 24 ), std::min( room, uRclTheme::TextWidth( name, sg_heroChipText, 500 ) / unit ) );
    }

    // Places the first screen's rows for this frame, in logical pixels: Play
    // low on the left, the chip under it while it is there, the row of words
    // under that, the live line over Play.
    void Measure()
    {
        REAL const height = uRclTheme::LogicalHeight();
        left_ = uRclTheme::MarginPx();
        playBottom_ = height - sg_heroPlayFromFoot;
        playTop_ = playBottom_ - sg_heroPlayHeight;
        liveY_ = playTop_ - 34;
        chipTop_ = playBottom_ + 18;
        chipBottom_ = chipTop_ + sg_heroChipHeight;
        wordsY_ = chipShown_ ? chipBottom_ + 36 : playBottom_ + 50;

        tString join, name, tail;
        REAL joinW, nameW, tailW;
        ChipText( join, name, tail, joinW, nameW, tailW );
        chipRight_ = left_ + sg_heroChipPad + joinW + 8 + nameW + tailW + sg_heroChipPad;

        REAL const unit = uRclTheme::W( 1 );
        wordLeft_.resize( words_.size() );
        wordRight_.resize( words_.size() );
        REAL x = left_;
        for ( size_t i = 0; i < words_.size(); ++i )
        {
            tString const label = words_[i]->GetLabel();
            REAL const width = uRclTheme::TextWidth( label, sg_heroWordSize, 500 ) / unit;
            wordLeft_[i] = x;
            wordRight_[i] = x + width;
            x += width + sg_heroWordGap;
        }
    }

    // What is going on, in a few words, where it is known: people on the
    // player's own server, and the league's next event.
    tString LiveLine() const
    {
        tString line;
        if ( chipShown_ && chip_ && chip_->Populated() )
            line << tOutput( "$rcl_home_playing_on", chip_->Shown().users, sg_RclShortServerName( chip_->Label() ) );
        tString const event = gLeague::NextEventLine();
        if ( event.Len() > 1 )
        {
            if ( line.Len() > 1 )
                line << "  \xb7  ";
            line << event;
        }
        return line;
    }

    // the primary action: lime, always, with a white outline while it has the focus
    void DrawPlay( REAL slide, REAL alpha, bool selected )
    {
        REAL const left = uRclTheme::X( left_ ) + slide;
        REAL const right = uRclTheme::X( left_ + sg_heroPlayWidth ) + slide;
        REAL const top = uRclTheme::Y( playTop_ ), bottom = uRclTheme::Y( playBottom_ );
        REAL const middle = ( top + bottom ) * .5f;
        uRclTheme::FillRect( left, top, right, bottom, uRclTheme::accent, alpha, 6 );
        if ( selected )
            uRclTheme::FrameRect( left - uRclTheme::W( 4 ), top + uRclTheme::H( 4 ),
                                  right + uRclTheme::W( 4 ), bottom - uRclTheme::H( 4 ), 2, uRclTheme::textPrimary, alpha );
        tString const label = play_->GetLabel();
        uRclTheme::Text( left + uRclTheme::W( 30 ), middle, 56, 600, uRclTheme::onAccent, alpha, label,
                         -1, right - left - uRclTheme::W( 90 ), -.02f );
        uRclTheme::Text( right - uRclTheme::W( 30 ), middle, 34, 500, uRclTheme::onAccent, alpha, "\x9b", 1 );
    }

    // "join  RCL Fort Practice | Frankfurt  ·  6 / 24"
    void DrawChip( REAL slide, REAL alpha, bool selected )
    {
        REAL const left = uRclTheme::X( left_ ) + slide;
        REAL const right = uRclTheme::X( chipRight_ ) + slide;
        REAL const top = uRclTheme::Y( chipTop_ ), bottom = uRclTheme::Y( chipBottom_ );
        REAL const middle = ( top + bottom ) * .5f;
        uRclTheme::FillRect( left, top, right, bottom, selected ? uRclTheme::surfaceRaised : sg_rclCardColor,
                             .94f * alpha, 6 );
        if ( selected )
            uRclTheme::FrameRect( left, top, right, bottom, 2, uRclTheme::accent, alpha );

        tString join, name, tail;
        REAL joinW, nameW, tailW;
        ChipText( join, name, tail, joinW, nameW, tailW );
        REAL x = left + uRclTheme::W( sg_heroChipPad );
        uRclTheme::Text( x, middle, sg_heroChipText, 500, uRclTheme::textSecondary, alpha, join );
        x += uRclTheme::W( joinW + 8 );
        uRclTheme::Text( x, middle, sg_heroChipText, 500, uRclTheme::textPrimary, alpha, name, -1, uRclTheme::W( nameW ) );
        x += uRclTheme::W( nameW );
        uRclTheme::Text( x, middle, sg_heroChipText, 500, uRclTheme::accent, alpha, tail );
    }

    // a word in the row: lime and underlined while it has the focus; the last (quit) quieter
    void DrawWord( int word, REAL slide, REAL alpha, bool selected )
    {
        if ( word < 0 || word >= int( wordLeft_.size() ) )
            return;
        REAL const left = uRclTheme::X( wordLeft_[ word ] ) + slide;
        REAL const right = uRclTheme::X( wordRight_[ word ] ) + slide;
        uRclTheme::Color const & color = selected ? uRclTheme::accent
                                       : word == int( words_.size() ) - 1 ? uRclTheme::textSecondary
                                       : uRclTheme::textPrimary;
        tString const label = words_[ word ]->GetLabel();
        uRclTheme::Text( left, uRclTheme::Y( wordsY_ ), sg_heroWordSize, 500, color, alpha, label );
        if ( selected )
            uRclTheme::FillRect( left, uRclTheme::Y( wordsY_ + 15 ), right, uRclTheme::Y( wordsY_ + 18 ),
                                 uRclTheme::accent, alpha );
    }

    bool status_;
    std::vector< uMenuItem * > rows_;       //!< the first screen's, top to bottom, the chip among them
    uMenuItem * play_;
    gRclYourServerItem * chip_;
    std::vector< uMenuItem * > words_;
    int shownFor_;                          //!< the history's generation the chip shows
    bool chipShown_;                        //!< whether it is in the menu
    int lastWord_;                          //!< the word last chosen, for the way back down

    // this frame's places, in logical pixels from the window's top left
    REAL left_, liveY_, playTop_, playBottom_, chipTop_, chipBottom_, chipRight_, wordsY_;
    std::vector< REAL > wordLeft_, wordRight_;
    tString live_;                          //!< the line over Play
};

// A row of the first screen: the Play button, or one of the words under it.
// The main menu draws it where it goes.
class gRclHomeItem: public uMenuItem
{
public:
    gRclHomeItem( uMenu * menu, char const * label, char const * help, FUNCPTR func, uMenu * submenu = NULL )
    : uMenuItem( menu, tOutput( help ) ), label_( label ), func_( func ), submenu_( submenu )
    {
    }

    virtual tString GetLabel(){ return tString( label_ ); }
    virtual bool OwnsRow(){ return true; }

    virtual void Render( REAL x, REAL y, REAL alpha, bool selected )
    {
        (void)y;
        gMainMenu * const home = dynamic_cast< gMainMenu * >( menu );
        if ( home )
            home->DrawHero( this, x - uRclTheme::LabelX(), alpha, selected );
    }

    virtual void Enter()
    {
        if ( submenu_ )
            submenu_->Enter();
        else if ( func_ )
            (*func_)();
        else
            menu->Exit();   // the word that quits: the main menu's end is the program's
    }

private:
    tOutput label_;
    FUNCPTR func_;
    uMenu * submenu_;
};

void gRclYourServerItem::Render( REAL x, REAL y, REAL alpha, bool selected )
{
    if ( !menu->RclStyle() )
    {
        DisplayTextSpecial( x, y, Label(), selected, alpha );
        return;
    }

    REAL const slide = x - uRclTheme::LabelX();
    if ( shape_ == Shape_Chip )
    {
        gMainMenu * const home = dynamic_cast< gMainMenu * >( menu );
        if ( home )
            home->DrawHero( this, slide, alpha, selected );
        return;
    }

    gRclPlayMenu * const page = dynamic_cast< gRclPlayMenu * >( menu );
    REAL left, top, right, bottom;
    if ( !page || !page->CardEdges( GetID(), y, left, top, right, bottom ) )
        return;
    alpha *= page->CardShows( top, bottom );
    if ( alpha <= .01f )
        return;
    tString const note( tOutput( "$rcl_play_you", PlayedText() ) );
    sg_RclCard( left + slide, top, right + slide, bottom, Label(), Count(), Populated(), note, selected, alpha );
}

// the account row explains itself with whatever is known about the account
class gRclAccountItem: public uMenuItemFunction
{
public:
    explicit gRclAccountItem( uMenu * menu )
    : uMenuItemFunction( menu, "$rcl_profile_text", "$rcl_profile_help", &ePlayer::RclLogin )
    {
    }

    virtual tString Help()
    {
        if ( !ePlayer::RclAuthenticated() || !ePlayer::RclProfileLoaded() )
            return uMenuItemFunction::Help();

        tOutput help;
        help.SetTemplateParameter( 1, ePlayer::RclIdentity() );
        help.SetTemplateParameter( 2, ePlayer::RclRank() );
        help.SetTemplateParameter( 3, ePlayer::RclMatches() );
        help << "$rcl_profile_summary_help";
        return tString( help );
    }
};
#else
typedef uMenu gMainMenu;
#endif

// the long display pages, as one row under Advanced
static void sg_AllDisplayOptions()
{
    sg_screenMenu.Enter();
}

// The list of servers, straight from the main menu. (The page that used to
// stand before it, with LAN games, connecting by address, bookmarks and the
// rest, is net_game, and Advanced has it as Network.)
static void sg_RclServers()
{
#ifndef DEDICATED
    gServerBrowser::BrowseMaster();
    rSysDep::StopNetSyncThread();
#endif
}

void MainMenu(bool ingame){
    //	update_settings();

    if (ingame)
    {
        sr_con.SetHeight(2);
        se_UserShowScores( false );
    }

    gLogo::SetDisplayed(true);

    bool const online = ( sn_GetNetState() == nCLIENT );
    bool const local  = ( sn_GetNetState() == nSTANDALONE );

    // The tree is short on purpose. Out of a game the main menu is Play (the
    // page with every way into a game), the league, the server list, settings
    // and the way out. Settings is six rows, each one page of what a
    // player sets (gMenus.cpp, sg_Rcl*Page). Everything else the client ever
    // had a menu for is still there, one level down under Advanced, on the
    // pages it always had. Rows made with new belong to their menu, which
    // deletes them; the others are declared after it and go first. The
    // colour studio sits on Settings under Player.

    tOutput title;
    if (!ingame)
        title << "$rcl_main_menu_text";
    else
        title << "$ingame_menu_text";

#ifndef DEDICATED
    gMainMenu MainMenu(title,!ingame);
#else
    gMainMenu MainMenu(title,false);
#endif
    MainMenu.SetStyle(ingame ? uMenuStyle_RclPanel : uMenuStyle_RclHero);

    if (ingame)
        sg_IngameMenu = &MainMenu;

    uMenu Settings("$system_settings_menu_text");
    uMenu advanced("$rcl_advanced_menu_text");
    uMenu misc("$misc_menu_text");
    uMenu game_menu("$game_menu_ingame_text");
    sg_screenMenu.SetStyle(uMenuStyle_RclPanel);

    // ---- interface: under Advanced ----
    uMenuItemFunction first_setup
    (&misc,"$misc_initial_menu_title",
     "$misc_initial_menu_help",
     &sg_StartupPlayerMenu);

    uMenuItemFunction language
    (&misc,"$language_menu_title",
     "$language_menu_help",
     &sg_LanguageMenu);

    uMenuItemToggle wrap
    (&misc,"$misc_menuwrap_text",
     "$misc_menuwrap_help",
     uMenu::wrap);

    uMenuItemToggle to2
    (&misc,"$misc_textout_text",
     "$misc_textout_help",sr_textOut);

    uMenuItemToggle mp
    (&misc,"$misc_moviepack_text",
     "$misc_moviepack_help",sg_moviepackUse);

    // ---- advanced ----
    std::vector< uMenuItem * > advancedRows;
    if ( !ingame )
        advancedRows.push_back( tNEW( uMenuItemFunction )( &advanced,
                                "$rcl_practice_settings_text",
                                "$rcl_practice_settings_help",
                                &GameSettingsSP ) );
    if ( !ingame )
        advancedRows.push_back( tNEW( uMenuItemFunction )( &advanced,
                                "$rcl_network_text",
                                "$rcl_network_help",
                                &net_game ) );
    advancedRows.push_back( tNEW( uMenuItemFunction )( &advanced,
                            "$rcl_all_players_text",
                            "$rcl_all_players_help",
                            &sg_PlayerMenu ) );
    advancedRows.push_back( tNEW( uMenuItemFunction )( &advanced,
                            "$rcl_all_display_text",
                            "$display_settings_menu_help",
                            &sg_AllDisplayOptions ) );
    advancedRows.push_back( tNEW( uMenuItemSubmenu )( &advanced, &misc,
                            "$misc_menu_help" ) );
#ifndef DEDICATED
    advancedRows.push_back( tNEW( uMenuItemFunction )( &advanced,
                            "$special_setup_menu_text",
                            "$special_setup_menu_help",
                            &sg_SpecialMenu ) );
    advancedRows.push_back( tNEW( uMenuItemFunction )( &advanced,
                            "$config_setup_menu_text",
                            "$config_setup_menu_help",
                            &sg_ConfigMenu ) );
#endif
    advancedRows.push_back( tNEW( uMenuItemFunction )( &advanced,
                            "$main_menu_about_text",
                            "$main_menu_about_help",
                            &sg_DisplayVersionInfo ) );
    sg_OrderMenu( advanced, advancedRows );

    // ---- settings ----
    std::vector< uMenuItem * > settingsRows;
#ifndef DEDICATED
    // The arena's look comes first. It is the setting people open this
    // page for, and it was three levels down where nobody found it.
    settingsRows.push_back( sg_NewArenaLookItem( &Settings ) );
    // who is signed in is told by the status line at the main menu's foot
    if ( !ingame )
        settingsRows.push_back( tNEW( gRclAccountItem )( &Settings ) );
    settingsRows.push_back( tNEW( uMenuItemFunction )( &Settings,
                            "$rcl_player_menu_text",
                            "$rcl_player_menu_help",
                            &sg_RclPlayerPage ) );
    // the bike and trail colours, with the game's own preview
    settingsRows.push_back( tNEW( uMenuItemFunction )( &Settings,
                            "$rcl_colour_studio_text",
                            "$rcl_colour_studio_help",
                            &sg_ColourStudio ) );
    settingsRows.push_back( tNEW( uMenuItemFunction )( &Settings,
                            "$rcl_controls_menu_text",
                            "$rcl_controls_menu_help",
                            &sg_RclControlsPage ) );
    settingsRows.push_back( tNEW( uMenuItemFunction )( &Settings,
                            "$rcl_camera_menu_text",
                            "$rcl_camera_menu_help",
                            &sg_RclCameraPage ) );
    settingsRows.push_back( tNEW( uMenuItemFunction )( &Settings,
                            "$rcl_display_menu_text",
                            "$rcl_display_menu_help",
                            &sg_RclDisplayPage ) );
#endif
    settingsRows.push_back( tNEW( uMenuItemFunction )( &Settings,
                            "$sound_menu_text",
                            "$sound_menu_help",
                            &se_SoundMenu ) );
    settingsRows.push_back( tNEW( uMenuItemSubmenu )( &Settings, &advanced,
                            "$rcl_advanced_menu_help" ) );
    sg_OrderMenu( Settings, settingsRows );
    // the page of tabs lists the advanced rows as its last tab
    sg_RclSettingsAdvanced( &advanced );

    // ---- a local game's own page, from its pause menu ----
    if ( ingame && !online )
    {
        std::vector< uMenuItem * > gameRows;
        gameRows.push_back( tNEW( uMenuItemFunction )( &game_menu,
                            "$game_settings_menu_text",
                            "$game_settings_menu_help",
                            &GameSettingsCurrent ) );
        gameRows.push_back( tNEW( uMenuItemFunction )( &game_menu,
                            "$game_menu_reset_text",
                            "$game_menu_reset_help",
                            &StartNewMatch ) );
        sg_OrderMenu( game_menu, gameRows );
    }

    // ---- the main menu: top to bottom ----
    // Out of a game the way into one comes first and is the primary action;
    // in a game that is going back to it, and leaving sits at the far end.
    std::vector< uMenuItem * > rows;
#ifndef DEDICATED
    gRclYourServerItem * chip = NULL;
#endif
    if (ingame)
    {
        uMenuItemExit * const back = tNEW( uMenuItemExit )( &MainMenu, "$ingame_menu_exit_text",
                                                            "$ingame_menu_exit_help" );
        back->SetPrimary( true );
        rows.push_back( back );

        rows.push_back( tNEW( uMenuItemFunction )( &MainMenu,
                        "$team_menu_title",
                        "$team_menu_help",
                        &gTeam::TeamMenu ) );

        if ( !local )
        {
            if ( eVoter::VotingPossible() )
                rows.push_back( tNEW( uMenuItemFunction )( &MainMenu, "$voting_menu_text", "$voting_menu_help", eVoter::VotingMenu ) );
            rows.push_back( tNEW( uMenuItemFunction )( &MainMenu, "$player_police_text", "$player_police_help", ePlayerNetID::PoliceMenu ) );
        }

        if ( !online )
            rows.push_back( tNEW( uMenuItemSubmenu )( &MainMenu, &game_menu, "$game_menu_ingame_help" ) );

#ifndef DEDICATED
        rows.push_back( tNEW( uMenuItemFunction )( &MainMenu, "$system_settings_menu_text", "$system_settings_menu_help",
                                                   &sg_RclSettings ) );
#else
        rows.push_back( tNEW( uMenuItemSubmenu )( &MainMenu, &Settings, "$system_settings_menu_help" ) );
#endif

        // asking a server to sign this player in by hand, where it can
        static nVersionFeature authentication( 15 );
        if ( online && authentication.Supported(0) )
            rows.push_back( tNEW( uMenuItemFunction )( &MainMenu,
                            "$player_authenticate_text",
                            "$player_authenticate_help",
                            &PlayerLogIn ) );

        char const * leave = local ? "$game_menu_exit_text" : online ? "$game_menu_disconnect_text" : "$game_menu_shutdown_text";
        char const * leaveHelp = local ? "$game_menu_exit_help" : online ? "$game_menu_disconnect_help" : "$game_menu_shutdown_help";
        rows.push_back( tNEW( uMenuItemFunction )( &MainMenu, leave, leaveHelp, &ret_to_MainMenu ) );
    }
    else
    {
#ifndef DEDICATED
        // One big way in and a short row of words. Every way into a game is
        // on the Play page behind Play; the league's tables are on its own.
        gRclHomeItem * const play = tNEW( gRclHomeItem )( &MainMenu, "$rcl_play_text", "$rcl_play_help",
                                                          &sg_RclPlayPage );
        play->SetPrimary( true );
        rows.push_back( play );
        // one of the player's servers with people on it, while there is one
        chip = tNEW( gRclYourServerItem )( &MainMenu, gRclYourServerItem::Shape_Chip );
        rows.push_back( chip );
        rows.push_back( tNEW( gRclHomeItem )( &MainMenu, "$rcl_league_text", "$rcl_league_help",
                                              &sg_RclLeaguePage ) );
        rows.push_back( tNEW( gRclHomeItem )( &MainMenu, "$network_menu_text", "$network_menu_help",
                                              &sg_RclServers ) );
        rows.push_back( tNEW( gRclHomeItem )( &MainMenu, "$system_settings_menu_text", "$system_settings_menu_help",
                                              &sg_RclSettings ) );
        rows.push_back( tNEW( gRclHomeItem )( &MainMenu, "$main_menu_exit_text", "$main_menu_exit_help", NULL ) );
#else
        rows.push_back( tNEW( uMenuItemFunction )( &MainMenu, "$network_menu_text", "$network_menu_help",
                                                   &sg_RclServers ) );
        rows.push_back( tNEW( uMenuItemSubmenu )( &MainMenu, &Settings, "$system_settings_menu_help" ) );
        rows.push_back( tNEW( uMenuItemExit )( &MainMenu, "$main_menu_exit_text", "$main_menu_exit_help" ) );
#endif

        rViewport::Update(MAX_PLAYERS);
    }
    sg_OrderMenu( MainMenu, rows );
#ifndef DEDICATED
    if ( !ingame )
        MainMenu.SetHero( rows, chip );

    // RCL_CURVE_LAB_START 1: the curve lab, as the main menu first shows
    if ( !ingame && sg_CurveLabAtStart() )
        st_ToDo( &sg_CurveLab );
#endif

    MainMenu.Enter();

    if (ingame)
        sg_IngameMenu=NULL;

    if (ingame)
    {
        gLogo::SetDisplayed(false);
        sr_con.SetHeight(7);
    }
}



// Game states:

#define GS_CREATED 0        // newborn baby
#define GS_TRANSFER_SETTINGS	7
#define GS_CREATE_GRID			10
#define GS_CREATE_OBJECTS		20
#define GS_TRANSFER_OBJECTS		30
#define GS_CAMERA				35
#define GS_SYNCING				40
#define GS_SYNCING2				41
#define GS_SYNCING3				42
#define GS_PLAY					50
#define GS_DELETE_OBJECTS		60
#define GS_DELETE_GRID			70
#define GS_STATE_MAX			80

static bool sg_AbeforeB( int stateA, int stateB )
{
    return ( ( GS_STATE_MAX + stateA - stateB ) % GS_STATE_MAX > GS_STATE_MAX >> 2 );
}

#ifndef DEDICATED
static void ingame_menu_cleanup();
static void ingame_menu()
{
    //    globalingame=true;
    try
    {
        se_ChatState( ePlayerNetID::ChatFlags_Menu, true );
        if (sn_GetNetState()==nSTANDALONE)
            se_PauseGameTimer(true, eTIMER_PAUSE_MENU);
        MainMenu(true);
    }
    catch( ... )
    {
        ingame_menu_cleanup();
        ret_to_MainMenu();
        sg_IngameMenu=NULL;
        sg_HostMenu=NULL;
        throw;
    }
    ingame_menu_cleanup();
}

static void ingame_menu_cleanup()
{
    if (sn_GetNetState()==nSTANDALONE)
        se_PauseGameTimer(false, eTIMER_PAUSE_MENU);
    se_ChatState(ePlayerNetID::ChatFlags_Menu, false);
    if ((bool(sg_currentGame) && sg_currentGame->GetState()!=GS_PLAY))
        //      || se_PlayerNetIDs.Len()==0)
    {
        rViewport::Update(MAX_PLAYERS);
        ePlayerNetID::Update();
    }
    //    globalingame=false;
}
#endif


static nNOInitialisator<gGame> game_init(310,"game");

nDescriptor &gGame::CreatorDescriptor() const{
    return game_init;
}


void gGame::Init(){
    grid = tNEW(eGrid());
    state=GS_CREATED;
    stateNext=GS_TRANSFER_SETTINGS;
    goon=true;

    sg_currentGame=this;
#ifdef DEBUG
    // con << "Game created.\n";
#endif
    aParser = tNEW(gParser)(&Arena, grid);

    rounds = 0;
    StartNewMatchNow();
}


void gGame::NoLongerGoOn(){
    goon=false;
    //	stateNext=GS_DELETE_OBJECTS;
    if (sn_GetNetState()==nSERVER)
        RequestSync();
}

// console with filter for remote admin output redirection
class gMapLoadConsoleFilter:public tConsoleFilter{
public:
    gMapLoadConsoleFilter()
    {
    }

    ~gMapLoadConsoleFilter()
    {
    }

    tColoredString message_; // the console log for the error message
private:
    // we want to come first
    virtual int DoGetPriority() const{ return -100; }

    // don't actually filter; take line and add it to the potential error message
    virtual void DoFilterLine( tString &line )
    {
        message_ << line << "\n";
    }
};

static void sg_ParseMap ( gParser * aParser, tString mapfile )
{
    FILE* mapFD = NULL;

    gMapLoadConsoleFilter consoleLog;
#ifdef DEBUG
    /*
      con << "Message stats:\n";
      for(int i=0;i<40;i++){
      con << i << ":" << sent_per_messid[i] << '\n';
      sent_per_messid[i]=0;
      }
    */

    con << tOutput( "$map_file_loading", mapfile );
#endif
    mapFD = tResourceManager::openResource(mapuri, mapfile);

    if (!mapFD || !aParser->LoadAndValidateMapXML("", mapFD, mapfile))
    {
        if (mapFD)
            fclose(mapFD);

        tOutput errorMessage( sn_GetNetState() == nCLIENT ? "$map_file_load_failure_server" : "$map_file_load_failure_self", mapfile );

#ifndef DEDICATED
        errorMessage << "\nLog:\n" << consoleLog.message_;
#endif

        tOutput errorTitle("$map_file_load_failure_title");

        if ( sn_GetNetState() != nSTANDALONE )
        {
            throw tGenericException( errorMessage, errorTitle );
        }

        mapFD = tResourceManager::openResource("", DEFAULT_MAP);
        if (!mapFD || !aParser->LoadAndValidateMapXML("", mapFD, DEFAULT_MAP))
        {
            if (mapFD)
                fclose(mapFD);

            errorMessage << "$map_file_load_failure_default";
            throw tGenericException( errorMessage, errorTitle );
        }
    }

    if (mapFD)
        fclose(mapFD);
}

static void sg_ParseMap ( gParser * aParser )
{
    sg_ParseMap(aParser, mapfile);
}

void gGame::Verify()
{
    std::map<int, gDelayCommand *>::iterator it = gDelayCommand::delayedCommands_.end(), itNext;
    
    // test map and load map settings
    sg_ParseMap( aParser );
    init_game_grid(grid, aParser);
    Arena.LeastDangerousSpawnPoint();
    exit_game_grid(grid);
    
    // clear extra delayed commands
    if(!gDelayCommand::delayedCommands_.empty()) itNext = (--it);
    for (; it != gDelayCommand::delayedCommands_.end(); it=itNext)
    {
        itNext++;
        gDelayCommand::delayedCommands_.erase(it);
    }
}

bool * sg_GetSpecs()
{
    static bool isSpec[ MAXCLIENTS + 1 ]; std::fill_n(isSpec, MAXCLIENTS + 1, true);
    
    for (int i=se_PlayerNetIDs.Len()-1;i>=0;--i)
    {
        ePlayerNetID * player = se_PlayerNetIDs(i);
        if( isSpec[ player->Owner() ] )
            isSpec[ player->Owner() ] = !( player->CurrentTeam() || ( player->NextTeam() && player->NextTeam()->PlayerMayJoin( player ) ) );
    }
    
    return isSpec;
}

gGame::gGame(){
    synced_ = true;
    gLogo::SetDisplayed(false);
    if (sn_GetNetState()!=nCLIENT)
        RequestSync();
    Init();
}

gGame::gGame(nMessage &m):nNetObject(m){
    synced_ = false;
    Init();
}


gGame::~gGame(){
#ifdef DEBUG
    //con << "deleting game...\n";
#endif
    //stateNext=GS_CREATE_GRID;
    //StateUpdate();

    tASSERT( sg_currentGame != this );

    exit_game_objects(grid);
    grid->Clear();
    ePlayerNetID::ThrowOutDisconnected();

    delete aParser;
}


void gGame::WriteSync(nMessage &m){
    nNetObject::WriteSync(m);
    m.Write(stateNext);
#ifdef DEBUG
    //con << "Wrote game state " << stateNext << ".\n";
#endif
}

void gGame::ReadSync(nMessage &m){
    nNetObject::ReadSync(m);

    unsigned short newState;
    m.Read(newState);

#ifdef DEBUG
    con << "Read gamestate " << newState << ".\n";
#endif

    // only update the state if it does not go back a few steps
    if ( sg_AbeforeB( stateNext, newState ) )
        stateNext = newState;

#ifdef DEBUG
    //con << "Read game state " << stateNext << ".\n";
#endif
}


void gGame::NetSync(){
    // find end of recording in playback
    if ( tRecorder::Playback("END") )
    {
        tRecorder::Record("END");
        uMenu::quickexit=uMenu::QuickExit_Total;
    }

#ifdef DEDICATED
    if (!sr_glOut && ePlayer::PlayerConfig(0)->cam)
        tERR_ERROR_INT("Someone messed with the camera!");
#endif
    sg_Receive();
    nNetObject::SyncAll();
    tAdvanceFrame();
    sn_SendPlanned();
}

void gGame::NetSyncIdle(){
    NetSync();
    sn_Delay();
}

unsigned short client_gamestate[MAXCLIENTS+2];

static void client_gamestate_handler(nMessage &m){
    unsigned short state;
    m.Read( state );
    client_gamestate[m.SenderID()] = state;
	#ifdef DEBUG
    //	con << "User " << m.SenderID() << " is in Mode " << state << '\n';
	#endif
}

static nDescriptor client_gs(311,client_gamestate_handler,"client_gamestate");



void gGame::SyncState(unsigned short state){
    if (sn_GetNetState()==nSERVER){
        
        //bool * isSpec = sg_GetSpecs();

        bool firsttime=true;
        bool goon=true;
        REAL timeout=tSysTimeFloat()+sg_Timeout*.1;

        sn_Sync(sg_Timeout*.1,true);
        NetSyncIdle();

        while(goon && tSysTimeFloat()<timeout){
            /*
              if (sg_currentGame)
              sg_currentGame->RequestSync();
            */

            sn_Sync(sg_Timeout*.1,true);
            NetSyncIdle();

            goon=false;
            for(int i=MAXCLIENTS;i>0;i--)
                if ( sn_Connections[i].socket )
                {
                    int clientState = client_gamestate[i];
                    if ( sg_AbeforeB( clientState, state ) )
                    {
                        goon=true;
                    }
                }
            if (goon && firsttime){
                firsttime=false;
#ifdef DEBUG
                con << "Waiting for users to enter gamestate " << state << '\n';
                if (sn_Connections[1].ackPending>2)
                    con << "Ack_pending=" << sn_Connections[1].ackPending << ".\n";
#endif
            }
        }
    }
}


void gGame::SetState(unsigned short act,unsigned short next){
    state=act;
#ifdef DEBUG
    //con << "Entering gamestate " << state
    //<< ", next state: " << next << '\n';
#endif

    if (sn_GetNetState()==nSERVER){
        RequestSync();
        NetSyncIdle();
        SyncState(state);
    }

    if (stateNext!=next){
        if (sn_GetNetState()!=nCLIENT || goon==false){

            stateNext=next;

            if (sn_GetNetState()==nSERVER){
                RequestSync();
                NetSyncIdle();
            }
        }
    }
}

// from nNetwork.C
extern REAL planned_rate_control[MAXCLIENTS+2];
extern REAL sent_per_messid[100];

static REAL lastdeath=0;
static bool roundOver=false;   // flag set when the round winner is declared

static void sg_VoteMenuIdle()
{
    if ( !uMenu::MenuActive() )
    {
        se_ChatState( ePlayerNetID::ChatFlags_Menu, true );
        eVoter::VotingMenu();
        se_ChatState( ePlayerNetID::ChatFlags_Menu, false );
    }
}

static eLadderLogWriter sg_newRoundWriter("NEW_ROUND", true);
static eLadderLogWriter sg_newSetWriter("NEW_SET", true);
static eLadderLogWriter sg_newMatchWriter("NEW_MATCH", true);
static eLadderLogWriter sg_waitForExternalScriptWriter("WAIT_FOR_EXTERNAL_SCRIPT", true);
static eLadderLogWriter sg_nextRoundWriter("NEXT_ROUND", false);
static eLadderLogWriter sg_roundCommencingWriter("ROUND_COMMENCING", false);
static SvgOutput sg_svgOutput;

static eLadderLogWriter sg_roundFinishedWriter("ROUND_FINISHED", true);
static eLadderLogWriter sg_roundEndedWriter("ROUND_ENDED", true);
static eLadderLogWriter sg_roundStartedWriter("ROUND_STARTED", true);

// **********************************************************************
// *
// *	Map Display Settings
// *
// **********************************************************************

static eLadderLogWriter sg_currentMapWriter("CURRENT_MAP", false);

static bool sg_showMapDetails = false;
static tSettingItem<bool> sg_showMapDetailsConf("SHOW_MAP_DETAILS", sg_showMapDetails);

static bool sg_showMapCreation = true;
static tSettingItem<bool> sg_showMapCreationConf("SHOW_MAP_CREATION", sg_showMapCreation);

static bool sg_showMapAxes = true;
static tSettingItem<bool> sg_showMapAxesConf("SHOW_MAP_AXES", sg_showMapAxes);


void gGame::StateUpdate(){

    //	if (state==GS_CREATED)
    //		stateNext=GS_CREATE_GRID;

    while ( sg_AbeforeB( state, stateNext ) && goon )
    {
	#ifdef CONNECTION_STRESS
        if ( sg_ConnectionStress )
        {
            tRandomizer & randomizer = tRandomizer::GetInstance();
            int random = randomizer.Get( 16 );
            if ( random == 0 )
            {
                sg_RequestedDisconnection = true;
                //sn_SetNetState( nSTANDALONE );
                goon = false;
            }

            se_ChatState( ePlayerNetID::ChatFlags_Away, 1 );
        }
	#endif

        // unsigned short int mes1 = 1, mes2 = 1, mes3 = 1, mes4 = 1, mes5 = 1;

        switch(state){
        case GS_DELETE_GRID:
            // sr_con.autoDisplayAtNewline=true;

#ifdef DEBUG
            con << tOutput("$gamestate_deleting_grid");
#endif
            //				sn_ConsoleOut(sg_roundCenterMessage + "\n");
            if(sn_GetNetState() != nCLIENT)
                sn_CenterMessage(sg_roundCenterMessage);

            //				for (unsigned short int mycy = 0; mycy > sg_roundConsoleMessage5.Len(); c++)

            exit_game_objects(grid);
            nNetObject::ClearAllDeleted();

            if (goon)
                SetState(GS_TRANSFER_SETTINGS,GS_CREATE_GRID);
            else
                state=GS_CREATE_GRID;
            break;
        case GS_CREATED:
        case GS_TRANSFER_SETTINGS:
            // sr_con.autoDisplayAtNewline=true;

            // transfer game settings
            if ( nCLIENT != sn_GetNetState() )
            {
                update_settings( &goon );
                ePlayerNetID::RemoveChatbots();
            }

            ePlayerNetID::ApplySubstitutions();

            // log scores before players get renamed
            ePlayerNetID::LogScoreDifferences();

            gRotation::HandleNewRound(rounds);

            rViewport::Update(MAX_PLAYERS);

            ePlayerNetID::UpdateSuspensions();
            ePlayerNetID::UpdateShuffleSpamTesters();

            sg_newRoundWriter << st_GetCurrentTime("%Y-%m-%d %H:%M:%S %Z");
            sg_newRoundWriter.write();
            if ( rounds < 0 )
            {
                sg_newMatchWriter << st_GetCurrentTime("%Y-%m-%d %H:%M:%S %Z");
                sg_newMatchWriter.write();
            }

            // kick spectators
            nMachine::KickSpectators();

            // rename players as per request
            if ( synced_ && sn_GetNetState() != nSERVER )
                ePlayerNetID::Update();

            // delete game objects again (in case new ones were spawned)
            exit_game_objects(grid);

            // if the map has changed on the server side, verify it
            static tString lastMapfile( DEFAULT_MAP );
            if ( nCLIENT != sn_GetNetState() && mapfile != lastMapfile )
            {
                if(sg_mapOnChangeInclude != "") st_Include(sg_mapOnChangeInclude);
                try
                {
                    Verify();
                }
                catch (tException const & e)
                {
                    // clean up
                    exit_game_grid( grid );

                    // inform user of generic errors
                    tConsole::Message( e.GetName(), e.GetDescription(), 120000 );

                    // revert map
                    con << tOutput( "$map_file_reverting", lastMapfile );
                    conf_mapfile.Set( lastMapfile );
                }
                lastMapfile = mapfile;
                if(sg_revertMapFile != "") lastMapfile = sg_revertMapFile;
            }

            nConfItemBase::s_SendConfig(false);
            // wait extra long for the clients to delete the grid; they really need to be
            // synced this time
            sn_Sync( sg_Timeout*.4, true );

            SetState(GS_CREATE_GRID,GS_CAMERA);
            break;

        case GS_CREATE_GRID:
            // sr_con.autoDisplayAtNewline=true;

            //  reset ingame timer
            gGameSpawnTimer::Reset();

            // reset queue stuff
            gQueuePlayers::Reset();

            try{
            sg_ParseMap( aParser );
            }catch(tException const & e)
            {
                // this should never happen unless someone is
                // messing around with the raw map files
                con << tOutput("$map_file_reverting",tString(DEFAULT_MAP));
                conf_mapfile.Set(tString(DEFAULT_MAP));
                sg_ParseMap(aParser);
            }

            sg_currentMapWriter << sg_currentSettings->sizeFactor << gArena::SizeMultiplier() << mapfile;
            sg_currentMapWriter.write();

            //HACK RACE begin
            if ( sg_RaceTimerEnabled )
            {
                gRace::Reset();
            }
            //HACK RACE end

            sn_Statistics();
            sg_Timestamp();

#ifdef DEBUG
            con << tOutput("$gamestate_creating_grid");
#endif

            tAdvanceFrame();

            exit_game_grid(grid);
            init_game_grid(grid, aParser);

            nNetObject::ClearAllDeleted();

            if (sg_svgOutputFreq >= 0) sg_svgOutput.Create();

            SetState(GS_CREATE_OBJECTS,GS_CAMERA);
            break;
        case GS_CREATE_OBJECTS:
            // con << "Creating objects...\n";

            lastdeath = -100;
            roundOver = false;

            // rename players as per request
            if ( synced_ )
                ePlayerNetID::Update();

            init_game_objects(grid);

            ePlayerNetID::RankingLadderLog();
            eTeam::WriteLaunchPositions();

            // do round begin stuff
            {
                const tList<eGameObject>& gameObjects = Grid()->GameObjects();
                for (int i=gameObjects.Len()-1;i>=0;i--)
                {
                    eGameObject * e = gameObjects(i);
                    if ( e )
                    {
                        e->OnRoundBegin();
                    }
                }
            }

            // do the first analysis of the round, now is the time to get it used to the number of teams
            Analysis( -1000 );

            s_Timestep(grid, se_GameTime(), false);
            SetState(GS_TRANSFER_OBJECTS,GS_CAMERA);

            if (sn_GetNetState() == nCLIENT && just_connected){
                sn_Sync(sg_Timeout*.1,true);
                sn_Sync(sg_Timeout*.1,true);
            }
            just_connected=false;

            break;
        case GS_TRANSFER_OBJECTS:
            // con << "Transferring objects...\n";
            rITexture::LoadAll();
#ifndef DEDICATED
            // and the arena's textures not yet read: now, between rounds,
            // not in the first frame that draws them
            eWallRim::PreloadTexture();
            sg_PreloadWallTexture();
#endif
            // se_ResetGameTimer();
            // se_PauseGameTimer(true);


            // push all data
            if(sn_GetNetState()==nSERVER){
                
                // first determine which clients have players which are playing
                bool * isSpec = sg_GetSpecs();
                
                bool goon=true;
                double timeout=tSysTimeFloat()+sg_Timeout*.4;
                while(goon && tSysTimeFloat()<timeout){
                    NetSyncIdle();
                    goon=false;
                    for(int i=MAXCLIENTS;i>0;i--)
                        if( sn_Connections[i].socket && !isSpec[i] )
                            for(int j=sn_netObjects.Len()-1;j>=0;j--)
                                if (sn_netObjects(j) &&
                                        !sn_netObjects(j)->HasBeenTransmitted(i) &&
                                        sn_netObjects(j)->syncRequested(i))
                                    goon=true;
                }
                if (tSysTimeFloat()<timeout)
                    con << tOutput("$gamestate_done");
                else{
                    con << tOutput("$gamestate_timeout_intro");
                    for(int i=MAXCLIENTS;i>0;i--)
                        if (sn_Connections[i].socket)
                            for(int j=sn_netObjects.Len()-1;j>=0;j--)
                                if (sn_netObjects(j) && !sn_netObjects(j)->HasBeenTransmitted(i))
                                {
                                    tOutput o;
                                    tString name;
                                    sn_netObjects(j)->PrintName( name );
                                    o.SetTemplateParameter(1, i);
                                    o.SetTemplateParameter(2, j);
                                    o.SetTemplateParameter(3, name);
                                    o << "$gamestate_timeout_message";
                                    con << o;
                                }
                    con << "\n\n\n";
                }
            }

            // wait for players to ready
            if ( sn_GetNetState() == nSERVER )
                while ( ePlayerNetID::WaitToLeaveChat() )
                {
                    NetSyncIdle();
                    se_SyncGameTimer();
                }

            SetState(GS_CAMERA,GS_SYNCING);
            break;
        case GS_CAMERA:
            // con << "Setting camera position...\n";
            rITexture::LoadAll();
#ifndef DEDICATED
            eWallRim::PreloadTexture();
            sg_PreloadWallTexture();
#endif
            // se_ResetGameTimer(-PREPARE_TIME);
            // se_PauseGameTimer(true);
            init_game_camera(grid);
            SetState(GS_SYNCING,GS_PLAY);
            break;
        case GS_SYNCING:
            // con << "Syncing timer...\n";
            rITexture::LoadAll();
            SetState(GS_PLAY,GS_PLAY);
            if (sn_GetNetState()!=nCLIENT){
                if (rounds<=0){
                    sn_ConsoleOut("$gamestate_resetnow_console");
                    int setsPlayed = eTeam::SetsPlayed ( );
                    // first challenge log message if needed
                    if (eTeam::ongoingChallenge && setsPlayed==0) {
                    	sg_startChallengeWriter << st_GetCurrentTime("%Y-%m-%d %H:%M:%S %Z");
                    	sg_startChallengeWriter.write();
                    }
                    // second match log message if needed
                    StartNewMatchNow();
                    if (setsPlayed==0)
                    	se_SaveToScoreFile("$gamestate_resetnow_log");
                    // third set log message if needed
                    if (sg_currentSettings->limitSet>1) {
                       	tOutput mess;
                       	mess.SetTemplateParameter(1, setsPlayed+1);
                       	mess << "$gamestate_set_start_console";
						se_SaveToScoreFile(mess);
				        sg_newSetWriter << (setsPlayed+1) << st_GetCurrentTime("%Y-%m-%d %H:%M:%S %Z");
				        sg_newSetWriter.write();
                    }
                    // finally, center message
                    if ((sg_currentSettings->limitSet>1) && (setsPlayed>0)) {
                    	sn_CenterMessage("$gamestate_set_start_center");
                    } else {
                    	sn_CenterMessage("$gamestate_resetnow_center");
                    }
                }

                tOutput mess;
                if (rounds < sg_currentSettings->limitRounds)
                {
                    mess.SetTemplateParameter(1, rounds+1);
                    mess.SetTemplateParameter(2, sg_currentSettings->limitRounds);
                    mess << "$gamestate_newround_console";

				    sg_nextRoundWriter << rounds+1 << sg_currentSettings->limitRounds << mapfile << sg_roundCenterMessage;
				    sg_nextRoundWriter.write();
                }
                else
                    mess << "$gamestate_newround_goldengoal";
                sn_ConsoleOut(mess);

                se_SaveToScoreFile("$gamestate_newround_log");

                if (sg_showMapDetails)
                {
                    tColoredString Output;
                    if (sg_showMapCreation)
                    {
                        if (rotationtype == gROTATION_COUNTER)
                            Output << tOutput("$show_map_details_with_rotation", pz_mapName, pz_mapAuthor, gRotation::Counter(), sg_rotationMax);
                        else Output << tOutput("$show_map_details", pz_mapName, pz_mapAuthor);
                    }
                    if (sg_showMapAxes)
                        Output << tOutput("$show_map_axes", pz_mapAxes);

                    if (Output != "")
                        sn_ConsoleOut(Output);
                }

                sg_roundStartedWriter << st_GetCurrentTime("%Y-%m-%d %H:%M:%S %Z");
                sg_roundStartedWriter.write();

                if (sg_RaceTimerEnabled)
                {
                    gRaceScores::OutputStart();
                }


                if (strlen(sg_roundConsoleMessage) > 2)
                    sn_ConsoleOut(sg_roundConsoleMessage + "\n");
            }
            //con << ePlayerNetID::Ranking();

            se_PauseGameTimer(false, eTIMER_PAUSE_GAME);
            sg_SoundPause( false, false );
            se_SyncGameTimer();
            sr_con.fullscreen=false;
            sr_con.autoDisplayAtNewline=false;
#ifndef DEDICATED
            sg_rclLag.Begin();
#endif

            break;
        case GS_PLAY:
            sg_SoundPause( true, false );
            sr_con.autoDisplayAtNewline=false;
#ifndef DEDICATED
            sg_rclLag.End();
#endif
#ifdef DEDICATED
            {
                // save current players into a file
                cp();

                //! Send to /var/online_players.txt
                sg_OutputOnlinePlayers();

                if ( sg_NumUsers() <= 0 )
                    goon = 0;

                Analysis(0);

                gDelayCommand::Clear();
                gZone::ClearDelay();

                // log scores before players get renamed
                //ePlayerNetID::LogScoreDifferences();

                //ePlayerNetID::RankingLadderLog();
                sg_roundCommencingWriter << (rounds <= 0 ? 1 : rounds+1) << sg_currentSettings->limitRounds;
                sg_roundCommencingWriter.write();

/*                tOutput Message;
                Message << "The rounds: " << rounds << "\n";
                sn_ConsoleOut(Message);
*/
                // wait for external script to end its work if needed
                REAL timeout = tSysTimeFloat() + sg_waitForExternalScriptTimeout;
                if ( sg_waitForExternalScript )
                {
                    sg_waitForExternalScriptWriter.write();
                    // REAL waitingSince = tSysTimeFloat();
                }
                while ( sg_waitForExternalScript && timeout > tSysTimeFloat())
                {
                    sr_Read_stdin();

                    // wait for network messages
                    sn_BasicNetworkSystem.Select( 0.1f );
                    gGame::NetSyncIdle();
                }

                {
                    // default include files are executed at owner level
                    tCurrentAccessLevel level( tAccessLevel_Owner, true );

                    std::ifstream s;

                    // load contents of everytime.cfg for real
                    static const tString everytime("everytime.cfg");
                    if ( tConfItemBase::OpenFile(s, everytime, tConfItemBase::Config ) )
                        tConfItemBase::ReadFile(s);
                    s.close();

                    if(tConfItemBase::Config != tConfItemBase::Var) // So we don't load the same file twice
                    {
                    if ( tConfItemBase::OpenFile(s, everytime, tConfItemBase::Var ) )
                        tConfItemBase::ReadFile(s);
                    s.close();
                    }
                }
            }
#endif
            // pings should not count as much in the between-round phase
            nPingAverager::SetWeight(1E-20);

            // se_UserShowScores(false);

            //con.autoDisplayAtNewline=true;
            sr_con.fullscreen=true;
            SetState(GS_DELETE_OBJECTS,GS_DELETE_GRID);
            break;
        case GS_DELETE_OBJECTS:

            sg_roundEndedWriter << st_GetCurrentTime("%Y-%m-%d %H:%M:%S %Z");
            sg_roundEndedWriter.write();

            winDeathZone_ = NULL;

            rViewport::Update(MAX_PLAYERS);
            if ( synced_ && sn_GetNetState() != nSERVER )
                ePlayerNetID::Update();

            // sr_con.autoDisplayAtNewline=true;

            gHighscoresBase::SaveAll();
            //HACK RACE begin
            if ( sg_RaceTimerEnabled )
            {
                gRaceScores::Write();
            }
            //HACK RACE end

#ifdef DEBUG
            con << tOutput("$gamestate_deleting_objects");
#endif

            exit_game_objects(grid);
            st_ToDo( sg_VoteMenuIdle );
            nNetObject::ClearAllDeleted();
            SetState(GS_DELETE_GRID,GS_TRANSFER_SETTINGS);

            break;
        default:
            break;
        }

        // now would be a good time to tend for pending tasks
        if( state != GS_PLAY )
        {
            nAuthentication::OnBreak();
        }

        if (sn_GetNetState()==nSERVER){
            NetSyncIdle();
            RequestSync();
            NetSyncIdle();
        }
        else if (sn_GetNetState()==nCLIENT){ // inform the server of our progress
            NetSyncIdle();
            nMessage *m=new nMessage(client_gs);
            m->Write(state);
            m->Send(0);
#ifdef DEBUG
            //			con << "sending gamestate " << state << '\n';
#endif
            NetSyncIdle();
        }
    }
}

static float sg_respawnTime = -1;
static tSettingItem<float> sg_respawnTimeConfig( "RESPAWN_TIME", sg_respawnTime );

extern void sg_DetermineSpawnPoint(ePlayerNetID *p,eCoord &pos,eCoord &dir);

static bool respawn_all=false;

static void respawnallenable(std::istream &s)
{
    respawn_all = true;
}
static tConfItemFunc sg_respawnall_conf("RESPAWN_ALL", &respawnallenable);
static tAccessLevelSetter sg_respawnallConfLevel( sg_respawnall_conf, tAccessLevel_Moderator );

// uncomment to activate respawning
#define RESPAWN_HACK

#ifdef RESPAWN_HACK
// Respawns cycles (crude test)
static void sg_Respawn( REAL time, eGrid *grid, gArena & arena )
{
    if (sg_respawnTime < 0)
    {
        return;
    }

    for ( int i = se_PlayerNetIDs.Len()-1; i >= 0; --i )
    {
        ePlayerNetID *p = se_PlayerNetIDs(i);

        if ( !p->CanRespawn() )
            continue;

        eGameObject *e=p->Object();

        if ( ( (!e) || ((!e->Alive()) && (e->DeathTime() < (time - sg_respawnTime)) ) && (sn_GetNetState() != nCLIENT )))
        {
            eCoord pos,dir;
#if 0
            if ( e )
            {
                dir = e->Direction();
                pos = e->Position();
                eWallRim::Bound( pos, 1 );
                eCoord displacement = pos - e->Position();
                if ( displacement.NormSquared() > .01 )
                {
                    dir = displacement;
                    dir.Normalize();
                }
            }
            else
#endif
                sg_DetermineSpawnPoint(p,pos,dir);
#ifdef DEBUG
            //                std::cout << "spawning player " << pni->name << "\n";
#endif
            gCycle * cycle = new gCycle( grid, pos, dir, p );
            p->ControlObject(cycle);

            sg_Timestamp();
        }
    }
}
#endif

#ifdef RESPAWN_HACK
// Respawns all cycles (crude test)
static void sg_RespawnAll(eGrid *grid, gArena & arena, bool respawn_all)
{
    if (respawn_all == false)
    {
        return;
    }

    for ( int i = se_PlayerNetIDs.Len()-1; i >= 0; --i )
    {
        ePlayerNetID *p = se_PlayerNetIDs(i);

        //  don't spawn spectators
        if ( !p->CanRespawn() )
            continue;

        eGameObject *e=p->Object();

        if ((p && !p->IsActive()) || (!e || !e->Alive()))
        {
            eCoord pos,dir;
            if ( e )
            {
                dir = e->Direction();
                pos = e->Position();
                eWallRim::Bound( pos, 1 );
                eCoord displacement = pos - e->Position();
                if ( displacement.NormSquared() > .01 )
                {
                    dir = displacement;
                    dir.Normalize();
                }
            }
            else
                arena.LeastDangerousSpawnPoint()->Spawn( pos, dir );
#ifdef DEBUG
            //                std::cout << "spawning player " << pni->name << "\n";
#endif
            p->ClearRespawn();

            gCycle * cycle = new gCycle( grid, pos, dir, p );
            p->ControlObject(cycle);

            sg_Timestamp();
        }
    }
}
#endif

static REAL sg_timestepMax = .2;
static tSettingItem<REAL> sg_timestepMaxConf( "TIMESTEP_MAX", sg_timestepMax );
static int sg_timestepMaxCount = 10;
static tSettingItem<int> sg_timestepMaxCountConf( "TIMESTEP_MAX_COUNT", sg_timestepMaxCount );

void gGame::Timestep(REAL time,bool cam){
    gStage stage( sg_STAGE( Sim ) );
#ifdef DEBUG
    tMemManBase::Check();
#endif

#ifdef RESPAWN_HACK
    // Only respawn when the round is in play mode and while the deathzone is not active.
    if( state == GS_PLAY && time > 0 && winner == 0 && !winDeathZone_ )
    {
        sg_Respawn(time,grid,Arena);
    }
    // if respawn_all command is activated
    if(respawn_all == true)
    {
        sg_RespawnAll(grid,Arena,respawn_all);
        respawn_all = false;
    }
#endif

    // chop timestep into small, managable bits
    REAL dt = time - lastTimeTimestep;
    if ( dt < 0 )
        return;
    REAL lt = lastTimeTimestep;

    // determine the number of bits
    int number_of_steps=int(fabs((dt)/sg_timestepMax));
    if (number_of_steps<1)
        number_of_steps=1;
    if ( number_of_steps > sg_timestepMaxCount )
    {
        number_of_steps = sg_timestepMaxCount;
    }

    // chop
    for(int i=1;i<=number_of_steps;i++)
    {
        REAL stepTime = lt + i * dt/number_of_steps;
        s_Timestep(grid, stepTime, cam);
    }
}

// check if team has any enemies currently
static bool sg_EnemyExists( int team )
{
    // check if the win was legitimate: at least one enemy team needs to bo online
    for ( int i = eTeam::teams.Len()-1; i>= 0; --i )
    {
        if ( i != team && eTeam::Enemies( eTeam::teams[i], eTeam::teams[team] ) )
            return true;
    }

    return false;
}

static REAL sg_winZoneRandomness = .8;
static tSettingItem< REAL > sg_winZoneSpreadConf( "WIN_ZONE_RANDOMNESS", sg_winZoneRandomness );

static eLadderLogWriter sg_roundWinnerWriter("ROUND_WINNER", true);
static eLadderLogWriter sg_setWinnerWriter("SET_WINNER", true);
static eLadderLogWriter sg_matchWinnerWriter("MATCH_WINNER", true);

static eLadderLogWriter sg_matchEndedWriter("MATCH_ENDED", true);

// *******************************************************************************
// *
// *    gGameSpawnTimer
// *
// *******************************************************************************

REAL gGameSpawnTimer::startTimer_ = 0.0;
REAL gGameSpawnTimer::launchTime_ = 0.0;
REAL gGameSpawnTimer::targetTime_ = 0.0;
bool gGameSpawnTimer::timerActive = false;
int gGameSpawnTimer::countDown_ = 0;

static void sg_TimerStart(std::istream &s)
{
    int seconds, target;

    s >> seconds;
    s >> target;

    if (seconds == target) return;

    gGameSpawnTimer::SetTimerActive(true);
    gGameSpawnTimer::SetStartTimer(seconds);
    gGameSpawnTimer::SetLaunchTime(se_GameTime());
    gGameSpawnTimer::SetTargetTime(target);

    gGameSpawnTimer::SetCountdown(seconds + 1);
}
static tConfItemFunc sg_TimerStartConf("TIMER_START", &sg_TimerStart);

static void sg_TimerStop(std::istream &s)
{
    if (gGameSpawnTimer::Active())
        gGameSpawnTimer::SetTimerActive(false);
}
static tConfItemFunc sg_TimerStopConf("TIMER_STOP", &sg_TimerStop);

static void sg_TimerResume(std::istream &s)
{
    if (!gGameSpawnTimer::Active() && (gGameSpawnTimer::GetLaunchTime() != 0) && (gGameSpawnTimer::GetTargetTime() != 0) && (gGameSpawnTimer::GetCountdown() != 0))
    {
        gGameSpawnTimer::SetTimerActive(true);
    }
}
static tConfItemFunc sg_TimerResumeConf("TIMER_RESUME", &sg_TimerResume);

static void sg_TimerReset(std::istream &s)
{
    gGameSpawnTimer::Reset();
}
static tConfItemFunc sg_TimerResetConf("TIMER_RESET", &sg_TimerReset);

bool restrictTimerType(const int &newType)
{
    if ((newType < 0) || (newType > 3))
        return false;

    return true;
}
int sg_TimerMode = 2;
int sg_TimerType = 2;
static tSettingItem<int> sg_TimerModeConf("TIMER_MODE", sg_TimerMode, &restrictTimerType);
static tSettingItem<int> sg_TimerTypeConf("TIMER_TYPE", sg_TimerType, &restrictTimerType);

REAL sg_TimerMin = 0;
REAL sg_TimerMax = 80;
static tSettingItem<REAL> sg_TimerMinConf("TIMER_MIN", sg_TimerMin);
static tSettingItem<REAL> sg_TimerMaxConf("TIMER_MAX", sg_TimerMax);

void gGameSpawnTimer::Sync(int alive, int ai_alive, int humans)
{
    eGrid *grid = eGrid::CurrentGrid();
    if (!grid) return;

    if ((alive == 0) && (ai_alive == 0))
    {
        timerActive = false;
    }
    else if ((alive == 0) && (ai_alive > 0))
    {
        //  kill all active players
        for(int i = 0; i < se_PlayerNetIDs.Len(); i++)
        {
            ePlayerNetID *p = se_PlayerNetIDs[i];
            if (p && p->Object())
            {
                p->Object()->Kill();
            }
        }

        //  vanish all zones
        const tList<eGameObject>& gameObjects = grid->GameObjects();
        for (int i = 0; i < gameObjects.Len(); i++)
        {
            gZone *Zone = dynamic_cast<gZone *>(gameObjects[i]);
            if (Zone)
            {
                //  0.5 fot smooth collapse
                Zone->Vanish(0.5f);
            }
        }

        timerActive = false;
        return;
    }

    //  dont do it if timer is no longer active
    if (!timerActive) return;

    //  do countdown
    if (sg_TimerMode == 0)
        countDown_--;
    else if (sg_TimerMode == 1)
        countDown_++;
    else
    {
        if (targetTime_ < startTimer_)
            countDown_--;
        else if (targetTime_ > startTimer_)
            countDown_++;
    }

    //  confirm the reaching time
    int limit = targetTime_;
    if (sg_TimerMode == 0)
        limit = sg_TimerMin;
    else if (sg_TimerMode == 1)
        limit = sg_TimerMax;

    //  do the things once limit is hit
    if (countDown_ == limit)
    {
        if (sg_TimerType == 1)
        {
            //  kill all active players
            for(int i = 0; i < se_PlayerNetIDs.Len(); i++)
            {
                ePlayerNetID *p = se_PlayerNetIDs[i];
                if (p && p->Object())
                {
                    gCycle *c = dynamic_cast<gCycle *>(p->Object());
                    if(c) c->Kill("TIMER");
                }
            }
        }

        if (sg_TimerType == 2)
        {
            //  vanish all zones
            const tList<eGameObject>& gameObjects = grid->GameObjects();
            for (int i = 0; i < gameObjects.Len(); i++)
            {
                gZone *Zone = dynamic_cast<gZone *>(gameObjects[i]);
                if (Zone)
                {
                    //  0.5 fot smooth collapse
                    Zone->Vanish(0.5f);
                }
            }
        }

        timerActive = false;
    }
    else
    {
        tOutput message;
        message.SetTemplateParameter(1, countDown_);
        message << "$timer_countdown";
        sn_CenterMessage( message );
    }
}

//  reset the spawned timer
void gGameSpawnTimer::Reset()
{
    launchTime_ = 0.0;
    targetTime_ = 0.0;
    timerActive = false;
    countDown_  = 0;
}

bool sg_LogTurns = false;
bool sg_LogTurnsTimestamps = false;
static tSettingItem<bool> sg_LogTurnsConf("LOG_TURNS", sg_LogTurns);
static tSettingItem<bool> sg_LogTurnsTimestampsConf("LOG_TURNS_TIMESTAMP", sg_LogTurnsTimestamps);

bool sg_LogTurnsWinner = false;
static tSettingItem<bool> sg_LogTurnsWinnerConf("LOG_TURNS_WINNER", sg_LogTurnsWinner);

void LogPlayersCycleTurns(gCycle *cycle, tString msg)
{
    if (sg_LogTurns && cycle->Player())
    {
        tString logTurnsFile;
        logTurnsFile << "log_turns/" << htmlentities(cycle->Player()->GetUserName()) << ".txt";

        std::ofstream o;
        if ( tDirectories::Var().Open(o, logTurnsFile, std::ios::app) )
        {
            if (sg_LogTurnsTimestamps)
                o << st_GetCurrentTime("%Y/%m/%d-%H:%M:%S ");
            o << msg << "\n";
        }
        o.close();
    }
}

void LogWinnerCycleTurns(gCycle *winner)
{
    if (sg_LogTurnsWinner && winner->Player() && winner->Player()->IsActive())
    {
        tString mapFileSrc = mapfile;
        int pos = mapFileSrc.StrPos(0, "(");
        if (pos > 0)
            mapFileSrc = mapFileSrc.SubStr(0, pos);

        tString logTurnsWinnerFile;
        logTurnsWinnerFile << "log_turns/winner/" << mapFileSrc << ".txt";

        std::ofstream o;
        if ( tDirectories::Var().Open(o, logTurnsWinnerFile) )
        {
            o << winner->Player()->GetUserName() << "\n";

            eCoord pos = winner->turnedPositions[0];
            eCoord dir = winner->turnedDirections[0];
            o << "spawned " << pos.x << " " << pos.y << " " << dir.x << " " << dir.y << "\n";

            for (int i = 1; i < static_cast<signed>(winner->turnedPositions.size()); i++)
            {
                pos = winner->turnedPositions[i];
                dir = winner->turnedDirections[i];

                o << pos.x << " " << pos.y << " " << dir.x << " " << dir.y << "\n";
            }

            o << "finished " << winner->Position().x << " " << winner->Position().y << " " << winner->Direction().x << " " << winner->Direction().y << "\n";
        }
        o.close();
    }
}

static bool sg_RoundWait = false;
static tSettingItem<bool> sg_RoundWaitConf("ROUND_WAIT", sg_RoundWait);

void gGame::Analysis(REAL time){
    if ( nCLIENT == sn_GetNetState() )
        return;

    static REAL wintimer=0;

    // only do this expensive stuff once a second
    {
        static double nextTime = -1;
        if ( tSysTimeFloat() > nextTime || time < -10 )
        {
            nextTime = tSysTimeFloat() + 1.0;
        }
        else
        {
            return;
        }
    }

    // send timeout warnings


    if (tSysTimeFloat()-startTime>10){
        if ((startTime+sg_currentSettings->limitTime*60)-tSysTimeFloat()<10 && warning<6){
            tOutput o("$gamestate_tensecond_warn");
            sn_CenterMessage(o);
            sn_ConsoleOut(o);
            warning=6;
        }


        if ((startTime+sg_currentSettings->limitTime*60)-tSysTimeFloat()<30 && warning<5){
            tOutput o("$gamestate_30seconds_warn");
            sn_CenterMessage(o);
            sn_ConsoleOut(o);
            warning=5;
        }

        if ((startTime+sg_currentSettings->limitTime*60)-tSysTimeFloat()<60 && warning<4){
            tOutput o("$gamestate_minute_warn");
            sn_CenterMessage(o);
            sn_ConsoleOut(o);
            warning=4;
        }

        if ((startTime+sg_currentSettings->limitTime*60)-tSysTimeFloat()<2*60 && warning<3){
            tOutput o("$gamestate_2minutes_warn");
            sn_ConsoleOut(o);
            warning=3;
        }

        if ((startTime+sg_currentSettings->limitTime*60)-tSysTimeFloat()<5*60 && warning<2){
            tOutput o("$gamestate_5minutes_warn");
            sn_ConsoleOut(o);
            warning=2;
        }

        if ((startTime+sg_currentSettings->limitTime*60)-tSysTimeFloat()<10*60 && warning<1){
            tOutput o("$gamestate_10minutes_warn");
            sn_ConsoleOut(o);
            warning=1;
        }
    }

    // count active players
    int active = 0;
    int i;
    for(i=se_PlayerNetIDs.Len()-1;i>=0;i--){
        ePlayerNetID *pni=se_PlayerNetIDs(i);
        if (pni->IsActive())
            active ++;
    }

    // count other statistics
    int alive_and_not_disconnected = 0;
    int alive=0;
    int ai_alive=0;
    int human_teams=0;
    int teams_alive=0;
    // int last_alive=-1;
    int last_team_alive=-1;
    // int last_alive_and_not_disconnected=-1;
    int humans = 0;
    int active_humans = 0;
    int ais    = 0;
    REAL deathTime=0;

    bool notyetloggedin = true;  // are all current users not yet logged in?

    for(i=eTeam::teams.Len()-1;i>=0;i--){
        eTeam *t = eTeam::teams(i);

        humans += t->NumHumanPlayers();
        ais    += t->NumAIPlayers();

        if ( t->Alive() )
        {
            teams_alive++;
            last_team_alive = i;
        }

        if ( t->NumHumanPlayers() > 0 )
        { // human players
            human_teams++;

            for (int j=t->NumPlayers()-1; j>=0; --j)
            {
                ePlayerNetID* p = t->Player(j);
                if (p->IsActive())
                    active_humans++;

                gCycle *g=dynamic_cast<gCycle *>(p->Object());
                if(g){
                    notyetloggedin = false;

                    if(g->Alive())
                    {

                        if ( p->IsHuman() )
                        {
                            alive++;
                            if (p->IsActive())
                            {
                                // last_alive_and_not_disconnected=i;
                                alive_and_not_disconnected++;
                            }
                        }
                        else
                            ai_alive++;

                        // last_alive=i;
                    }
                    else
                    {
                        REAL dt=g->DeathTime();
                        if (dt>deathTime)
                            deathTime=dt;
                    }
                }
#ifdef KRAWALL_SERVER
                else if (p->IsAuthenticated())
                    notyetloggedin = false;
#endif
            }
        }
        else
        {
            for (int j=t->NumPlayers()-1; j>=0; --j)
            {
                ePlayerNetID* p = t->Player(j);

                gCycle *g=dynamic_cast<gCycle *>(p->Object());
                if(g){
                    if(g->Alive())
                    {
                        ai_alive++;
                    }
                }
            }
        }
    }

#ifdef DEDICATED
    //activeHumans
    if (sg_NumUsers() <= 0)
        goon = false;
#endif

    /*
    if (last_alive_and_not_disconnected >= 0)
        last_alive = last_alive_and_not_disconnected;
    */

    // kill all disconnected players if they are the only reason the round goes on:
    if ( alive_and_not_disconnected <= 1 && alive > alive_and_not_disconnected )
    {
        for(int i=se_PlayerNetIDs.Len()-1;i>=0;i--)
        {
            gCycle *g=dynamic_cast<gCycle *>(se_PlayerNetIDs(i)->Object());
            if(g && !se_PlayerNetIDs(i)->IsActive())
            {
                g->Kill();
            }

            //			alive = alive_and_not_disconnected;
        }
    }

    // keep the game running when there are only login processes running
    if (notyetloggedin && humans > 0 && ais == 0)
        alive++;


    static int all_alive_last=0;
    {
        int all_alive = ai_alive+alive;
        if (all_alive != all_alive_last)
        {
            all_alive_last = ai_alive+alive;
            lastdeath = time;
        }
    }

    static nVersionFeature winZone(2);

    // activate instant win zone
    if ( winZone.Supported() && !bool( winDeathZone_ ) && winner == 0 && time - lastdeath > sg_currentSettings->winZoneMinLastDeath && time > sg_currentSettings->winZoneMinRoundTime )
    {
        winDeathZone_ = sg_CreateWinDeathZone( grid, Arena.GetRandomPos( sg_winZoneRandomness ) );
    }

    bool holdBackNextRound = false;

    // start a new match if the number of teams changes from 1 to 2 or from 2 to 1
    {
        static int lastTeams = 0; // the number of teams when this was last called.

        // check for relevant status change, from 0 to 1 or 1 to 2 or 2 to 1 or 1 to 0 human teams.
        int humanTeamsClamp = human_teams;
        if ( humanTeamsClamp > 2 )
            humanTeamsClamp = 2;
        if ( humanTeamsClamp != lastTeams )
        {
            StartNewMatch();
            if (eTeam::ongoingChallenge) sg_endChallenge();
            // if this is the beginning of a round, just start the match now
            if ( time < -100 )
            {
                StartNewMatchNow();
            }
            else
            {
                // start a new round and match.
                winner=-1;
                wintimer=time;
            }
        }

        lastTeams=humanTeamsClamp; // update last team count
    }

    //! Send to /var/online_players.txt
    sg_OutputOnlinePlayers();

    //  do the normal process of things when shutdown is inactive
    if (!sg_ShutDown->IsActive())
    {
        if (sg_RoundWait) return;

        //  get the queue data working
        gQueuePlayers::Timestep(time);

        //! Do the count down with ingame timer
        if (gGameSpawnTimer::Active())
        {
            gGameSpawnTimer::Sync(alive, ai_alive, sg_NumHumans());
            return;
        }

        //HACK RACE begin
        if ( sg_RaceTimerEnabled )
        {
            if ( !gRace::Done() )
            {
                gRace::Sync( alive, ai_alive, sg_NumHumans(), time );
                return;
            }
            else    // time to close the round
            {
                gRace::DeclareWinner();
            }
        }
        //HACK RACE end
    }
    else    //  begin countdown to shutdown
    {
        int shutdown_countdown = sg_ShutDown->Timeout();
        if (shutdown_countdown > 0)
        {
            tString msg;
            msg << shutdown_countdown << "\n";
            sn_ConsoleOut(msg);
            sn_CenterMessage(msg);

            sg_ShutDown->SetTimeout(sg_ShutDown->Timeout() - 1);
        }
        else
        {
            sg_ShutDown->Execute();
            return;
        }
    }

    // who is alive?
    if ( time-lastdeath < 1.0f )
    {
        holdBackNextRound = true;
    }
    else if (winner==0 && absolute_winner==0 ){
        if( teams_alive <= 1 )
        {
            if ( sg_currentSettings->gameType!=gFREESTYLE )
            {
                if ( eTeam::teams.Len()>1 && teams_alive<=1 ){
                    winner=last_team_alive+1;
                    wintimer=time;
                }
            }
            else
            {
                if ( teams_alive < 1 )
                    winner=-1;
                wintimer=time;
            }
        }

        const char* survivor="$player_win_survivor";
        const char* messagetype = survivor;

        if ( wishWinner )
        {
            wintimer=time;
            winner = wishWinner;
            wishWinner = 0;
            messagetype	= wishWinnerMessage;
        }

        if (winner <= 0 && alive <= 0 && ai_alive <= 0 && teams_alive <= 0){
            if ( se_mainGameTimer )
                se_mainGameTimer->speed = 1;

            // emergency
            winner=-1;
            wintimer=time;
        }
        else
            if (winner){
                if ( se_mainGameTimer )
                    se_mainGameTimer->speed = 1;
                lastdeath = time;

                if ( last_team_alive >= 0 )
                    sg_currentSettings->AutoAI( eTeam::teams( last_team_alive )->NumHumanPlayers() > 0 );

                if ( sg_currentSettings->gameType!=gFREESTYLE && winner > 0 )
                {
                    // check if the win was legitimate: at least one enemy team needs to bo online
                    //if ( sg_EnemyExists( winner-1 ) )
                    {
#ifdef KRAWALL_SERVER_LEAGUE
                        // send the result to the master server
                        if (!dynamic_cast<gAIPlayer*>(eTeam::teams(winner-1)))
                        {
                            tArray<tString> players;
                            for (int i = eTeam::teams.Len()-1; i>=0; i--)
                                if (i != winner-1 &&
                                        eTeam::teams(i)->Alive() &&
                                        eTeam::teams(i)->IsHuman() )
                                {
                                    players[players.Len()] = eTeam::teams(i)->Name();
                                }

                            players[players.Len()] = eTeam::teams(winner-1)->Name();
                            if (players.Len() > 1)
                                nKrawall::ServerRoundEnd(&players(0), players.Len());
                        }
#endif

                        // scoring
                        if (sg_RaceTimerEnabled) eTeam::teams[winner-1]->AddScore(sg_scoreRaceComplete,messagetype, tOutput());
                        else eTeam::teams[winner-1]->AddScore(sg_currentSettings->scoreWin,messagetype, tOutput());
                        if (!sg_singlePlayer &&
                                eTeam::teams(winner-1)->NumHumanPlayers() >= 1 &&
                                eTeam::teams(winner-1)->NumPlayers() >= 1 )
                        {
                            highscore_won_rounds.Add(eTeam::teams[winner-1] ,1);
                            highscore_ladder.winner(eTeam::teams(winner-1));
                        }

                        // print winning message
                        if( sg_currentSettings->scoreWin != 0 )
                        {
                            tOutput message;
                            message << "$gamestate_winner_winner";
                            message.AddSpace();
                            message << eTeam::teams[winner-1]->Name();
                            sn_CenterMessage(message);
                            message << '\n';
                            se_SaveToScoreFile(message);
                        }

                        sg_roundWinnerWriter << ePlayerNetID::FilterName( eTeam::teams[winner-1]->Name() );
                        eTeam::WritePlayers( sg_roundWinnerWriter, eTeam::teams[winner-1] );
                        sg_roundWinnerWriter.write();

                        /*if (sg_RaceTimerEnabled)
                            gRace::End();*/
                    }
                }
                check_hs();
                winner = -1;
            }
    }

    int winnerExtraRound = ( winner != 0 || alive == 0 ) ? 1 : 0;


    // do round end stuff one second after a winner was declared
    if ( winner && !roundOver && time-lastdeath >= 2.0f )
    {
        roundOver = true;

        const tList<eGameObject>& gameObjects = Grid()->GameObjects();
        for (int i=gameObjects.Len()-1;i>=0;i--)
        {
            eGameObject * e = gameObjects(i);
            if ( e )
            {
                e->OnRoundEnd();
            }
        }

        sg_roundFinishedWriter << st_GetCurrentTime("%Y-%m-%d %H:%M:%S %Z");
        sg_roundFinishedWriter.write();
    }

    // analyze the ranking list
    if ( time-lastdeath < 2.0f )
    {
        holdBackNextRound = true;
    }
    else if (absolute_winner==0 &&
             sn_GetNetState()!=nCLIENT && se_PlayerNetIDs.Len()){
        ePlayerNetID::SortByScore();
        eTeam::SortByScore();
        if ( eTeam::teams.Len() > 0 ) {
            if (eTeam::teams.Len() <= 1
                    || ( eTeam::teams(0)->Score() > eTeam::teams(1)->Score()/* && sg_EnemyExists(0)*/)){

                // only then we can have a true winner:
                if (
                        (
                        // the score limit is hit
                        eTeam::teams(0)->Score() >= sg_currentSettings->limitScore
                            // and the minimum lead is achieved (unless only one team is present)
                            && ( eTeam::teams.Len() < 2
                                 || eTeam::teams(0)->Score()
                                    >= sg_currentSettings->limitScoreMinLead + eTeam::teams(1)->Score()
                            )
                        )
                        ||
                        rounds + winnerExtraRound >= sg_currentSettings->limitRounds ||     // or the round limit
                        tSysTimeFloat()>=startTime+sg_currentSettings->limitTime*60 ||      // or the time limit
                        (active <= 1 && eTeam::teams.Len() > 1)								// or all but one players must have disconnected.
                        || // or the mercy limit is hit
                        ( sg_currentSettings->maxBlowout && eTeam::teams.Len() > 1 && eTeam::teams(0)->Score() >= eTeam::teams(1)->Score() + sg_currentSettings->maxBlowout)
                   )
                {
                    bool declareChampion = true;
                    if ( winner!=0 && wintimer > time - ( sg_currentSettings->finishType==gFINISH_EXPRESS ? 2.0f : 4.0 ) )
                    {
                        declareChampion = false;
                        holdBackNextRound= true;
                    }

                    if ( declareChampion )
                    {
						// handle sets before declaring the winner ...
						bool flagSets=false; // true is this is the end of a set instead of a match ...
						int setsPlayed=0;
                    	if (sg_currentSettings->limitSet>1) {
							eTeam::teams(0)->IncrementSets();
							setsPlayed = eTeam::SetsPlayed();
							flagSets= eTeam::teams(0)->SetsWon()<sg_currentSettings->limitSet ? true : false;
                    	}

                        lastdeath = time + ( sg_currentSettings->finishType==gFINISH_EXPRESS ? 2.0f : 6.0f );

                        tOutput message;
                        tColoredString name;
                        name << eTeam::teams[0]->Name();
                        name << tColoredString::ColorString(1,1,1);

						if (flagSets) {
	                        {
	                            tOutput message;
	                            message.SetTemplateParameter(1, setsPlayed );
	                            message.SetTemplateParameter(2, name );
	                            message << "$gamestate_set_center";
	                            sn_CenterMessage(message);
	                        }

	                        sg_setWinnerWriter << ePlayerNetID::FilterName( eTeam::teams[0]->Name() );
	                        sg_setWinnerWriter.write();

                            message.SetTemplateParameter(1, setsPlayed );
                            message.SetTemplateParameter(2, name );
	                        message << "$gamestate_set_console";
						} else {
	                        {
	                            tOutput message;
	                            message.SetTemplateParameter(1, eTeam::teams[0]->Name() );
	                            message << "$gamestate_champ_center";
	                            sn_CenterMessage(message);
	                        }

	                        sg_matchWinnerWriter << ePlayerNetID::FilterName( eTeam::teams[0]->Name() );
                            eTeam::WritePlayers( sg_matchWinnerWriter, eTeam::teams[0] );
                            sg_matchWinnerWriter.write();

	                        message.SetTemplateParameter(1, name);
	                        message << "$gamestate_champ_console" << " ";
						}

                        if (eTeam::teams(0)->Score() >=sg_currentSettings->limitScore)
                        {
                            message.SetTemplateParameter(1, eTeam::teams(0)->Score());
                            message.SetTemplateParameter(2, sg_currentSettings->limitScore);
                            message << "$gamestate_champ_scorehit";
                        }
                        else if ( tSysTimeFloat()>=startTime+sg_currentSettings->limitTime*60)
                        {
                            message.SetTemplateParameter(1, sg_currentSettings->limitTime);
                            message << "$gamestate_champ_timehit";
                        }
                        else if ( sg_currentSettings->maxBlowout && eTeam::teams.Len() > 1 && eTeam::teams(0)->Score() >= eTeam::teams(1)->Score() + sg_currentSettings->maxBlowout )
                        {
                            message.SetTemplateParameter(1, eTeam::teams(0)->Score() - eTeam::teams(1)->Score());
                            message << "$gamestate_champ_blowout";
                        }
                        else
                        {
                            message.SetTemplateParameter(1, rounds + 1);
                            message << "$gamestate_champ_default";
                        }

						ePlayerNetID::LogMatchScores();

                        se_SaveToScoreFile(message);

                        if (flagSets) {
                        	tOutput mess;
                        	mess.SetTemplateParameter(1, setsPlayed);
                        	mess << "$gamestate_set_scores";
                        	se_SaveToScoreFile(mess);
                        } else {
                        	se_SaveToScoreFile("$gamestate_champ_finalscores");
                    		eTeam::ResetAllSets();
                    		if (eTeam::ongoingChallenge) {
								sg_endChallenge();
                    		}
                        }
                        se_SaveToScoreFile(eTeam::Ranking( -1, false ));
                        se_SaveToScoreFile(ePlayerNetID::Ranking( -1, false ));
                        se_SaveToScoreFile(st_GetCurrentTime( "Time: %Y/%m/%d %H:%M:%S\n" ));
                        se_SaveToScoreFile("\n\n");

                        eTeam* winningTeam = eTeam::teams(0);
                        if (!sg_singlePlayer && winningTeam->NumHumanPlayers() > 0 )
                        {
                            highscore_won_matches.Add( winningTeam, 1 );
                        }

                        sn_ConsoleOut(message);
                        wintimer=time;
                        absolute_winner=1;

                        if ( se_mainGameTimer )
                            se_mainGameTimer->speed = 1;

                        sg_matchEndedWriter << st_GetCurrentTime("%Y-%m-%d %H:%M:%S %Z");
                        sg_matchEndedWriter.write();

                        gRotation::HandleNewMatch();

                        StartNewMatch();
                    }
                }
            }
        }
    }


    // time to wait after last death til we start a new round
    REAL fintime=6;

    if (sg_currentSettings->finishType==gFINISH_EXPRESS)
        fintime=2.5;

    if(( ( winner || absolute_winner ) && wintimer+fintime < time)
            || (((alive==0 && eTeam::teams.Len()>=
#ifndef DEDICATED
                  1
#else
                  0
#endif
                 )) && time-lastdeath >fintime-2
#ifndef DEDICATED
                && humans > 0
#else
                && (gamestateWaitEnabled || humans > 0) 
#endif
               )){
#ifdef DEBUG
        //con << "winner=" << winner << ' ';
        //con << "wintimer=" << wintimer << ' ';
        //con << "time=" << time << ' ';
        //con << "dt=" << deathTime << '\n';
#endif
        if (!holdBackNextRound &&
                (
                    ( sg_currentSettings->finishType==gFINISH_IMMEDIATELY ||
                      sg_currentSettings->finishType==gFINISH_EXPRESS ||
                      absolute_winner || ( teams_alive <= 1 && time-lastdeath>4.0f ) ) ||
                    ( winner && time - wintimer> 4.0f )
                )
           )
        {
            rounds++;
            SetState(GS_PLAY,GS_DELETE_OBJECTS);
        }

        if ( !winner && !absolute_winner && sg_currentSettings->finishType==gFINISH_SPEEDUP && se_mainGameTimer)
        {
            se_mainGameTimer->speed*=1.41;
            if(se_mainGameTimer->speed>16)
                se_mainGameTimer->speed=16;
        }

    }
}

void gGame::StartNewMatch(){
    check_hs();
    rounds=-100;

}

void gGame::StartNewMatchNow(){
    rounds=0;
    warning=0;
    startTime=tSysTimeFloat()-10;

    ePlayerNetID::ThrowOutDisconnected();
    ePlayerNetID::ResetScore();
}

#ifdef DEBUG
extern bool debug_grid;
// from display.cpp
bool simplify_grid=1;
#endif

#ifndef DEDICATED
// mouse grab toggling
static uActionGlobal togglemousegrab( "TOGGLE_MOUSEGRAB" );
static bool togglemousegrab_func(REAL x){
    if (x>0){
        su_mouseGrab = !su_mouseGrab;
    }

    return true;
}
static uActionGlobalFunc togglemousegrab_action(&togglemousegrab,&togglemousegrab_func, true );

// pause game
static uActionGlobal pausegame( "PAUSE_GAME" );
static bool pausegame_func(REAL x){
    static bool paused=false;

    if (x>0){
        paused=!paused;
        se_PauseGameTimer(paused, eTIMER_PAUSE_BUTTON);
    }

    return true;
}
static uActionGlobalFunc pausegame_action(&pausegame,&pausegame_func, true );

// texture reloading
static uActionGlobal reloadtextures( "RELOAD_TEXTURES" );
static bool reloadtextures_func(REAL x){
    if (x>0){
        rITexture::UnloadAll();
    }

    return true;
}
static uActionGlobalFunc reloadtextures_action(&reloadtextures,&reloadtextures_func, true );

// menu
static uActionGlobal ingamemenu( "INGAME_MENU" );
static bool ingamemenu_func(REAL x){
    if (x>0){
        st_ToDo(&ingame_menu);
    }

    return true;
}
static uActionGlobalFunc ingamemenu_action(&ingamemenu,&ingamemenu_func, true );
static uActionTooltip ingamemenuTooltip( ingamemenu, 1 );
#endif // dedicated

static eLadderLogWriter sg_gameTimeWriter("GAME_TIME", true);

bool gGame::GameLoop(bool input){
    nNetState netstate = sn_GetNetState();

#ifdef DEBUG
    grid->Check();
    if (simplify_grid)
#endif
    {
        gStage stage( sg_STAGE( Simplify ) );
        grid->SimplifyAll(10);
    }

#ifdef DEBUG
    grid->Check();
#endif

    //if (std::cin.good() && !std::cin.underflow())
    //tConfItemBase::LoadAll(std::cin);
    // network syncing
    REAL gtime=0;
    REAL time=0;
    {
        gStage stage( sg_STAGE( Clock ) );
        se_SyncGameTimer();
    }
#ifndef DEDICATED
    rInputLog::GameTimeSynced( se_GameTime() );
    sg_LiveClockSynced();
#endif
    if (state==GS_PLAY){
        if ( netstate != sn_GetNetState() )
        {
            return false;
        }
        gtime=se_GameTime();
        time=gtime;

        if (sn_GetNetState()==nSTANDALONE && sg_IngameMenu)
            se_PauseGameTimer(true, eTIMER_PAUSE_MENU);

        static int lastcountdown=0;
        int cd=int(floor(-time))+1;
        if (cd>=0 && cd<PREPARE_TIME && cd!=lastcountdown && se_mainGameTimer && se_mainGameTimer->IsSynced() ){
		    if (cd==1)
            {
                ePlayerNetID::GridPosLadderLog();
                gZone::GridPosLadderLog();
            }

            lastcountdown=cd;
            tString s;
            s << cd;
            con.CenterDisplay(s,0);
        }
    }
    //con << sg_netPlayerWalls.Len() << '\n';

#ifndef DEDICATED
    if (input){
        gStage stage( sg_STAGE( Input ) );
        su_HandleDelayedEvents();
        // keys stamped with when they came in (RCL_INPUT_STAMP)
        if ( state == GS_PLAY )
            su_StampFrameInput();

        SDL_Event tEvent;

        uInputProcessGuard inputProcessGuard;
        while(su_GetSDLInput(tEvent,time)){
            rCPUTimer::Add( rCPUTimer::Count_Events );
            if ( tEvent.type == SDL_KEYDOWN || tEvent.type == SDL_KEYUP )
                rInputLog::Key( tEvent.key.keysym.sym, tEvent.type == SDL_KEYDOWN );
            if (time>gtime) time=gtime;
            if(time>lastTime_gameloop){
                Timestep(time);
                lastTime_gameloop=time;
            }


            // the watcher's saved views take their keys first (gCamera.cpp)
            if ( sg_SpectatorViewEvent( grid, tEvent ) )
                continue;

            if (!su_HandleEvent(tEvent, false))
                switch (tEvent.type){
                case SDL_MOUSEBUTTONDOWN:
                    break;
                case SDL_KEYDOWN:
                    switch (tEvent.key.keysym.sym){

                    case(27):
                                    //                                case('q'):
                                    st_ToDo(&ingame_menu);
                        break;
#ifdef DEBUG
                    case('d'):
                                    debug_grid=!debug_grid;
                        break;

                    case('a'):
                                    simplify_grid=!simplify_grid;
                        break;

                    case('l'):
                                    sr_glOut=!sr_glOut;
                        break;

                    case('b'):
                                    st_Breakpoint();
                        break;

                    case('t'):
                                    think=!think;
                        break;
                        /* #ifndef WIN32
                           case('f'):
                           fullscreen=(!fullscreen);
                           con << fullscreen << "x!\n";
                           XMesaSetFXmode(fullscreen ? XMESA_FX_FULLSCREEN : XMESA_FX_WINDOW);
                           break;
                           #endif */
#endif

                    default:
                        break;
                    }
                    break;

                default:
                    break;
                }
        }

        su_InputSync();
    }
#endif

    if ( netstate != sn_GetNetState() )
    {
        return false;
    }

    // do basic network receiving and sending. This pushes out all input the player makes as fast as possible.
    {
        gStage stage( sg_STAGE( Net ) );
        sg_Receive();
        sn_SendPlanned();
    }

    if ( netstate != sn_GetNetState() )
    {
        return false;
    }

    bool synced = se_mainGameTimer && ( se_mainGameTimer->IsSynced() || ( stateNext >= GS_DELETE_OBJECTS || stateNext <= GS_CREATE_GRID ) );

    if  (!synced)
    {
        // see if there is a game object owned by this client, if so, declare emergency sync
        for (int pi = MAX_PLAYERS-1; pi >= 0; --pi )
        {
            ePlayer * p = ePlayer::PlayerConfig(pi);
            if ( !p )
                break;
            ePlayerNetID * np = p->netPlayer;
            if ( !np )
                break;
            if ( np->Object() )
            {
                synced = true;
                break;
            }
        }
    }
    else if ( !synced_ )
    {
        // synced finally. Send our player info over so we can join the game.
        ePlayerNetID::Update();

        // and trigger the scheduled auto-logons.
        ePlayer::SendAuthNames();

        synced_ = true;
    }

#ifndef DEDICATED
    // Queue Now emits /add once this client has answered the server's
    // password request. This works for @rcl and linked legacy IDs.
    sg_RclMaybeAutoQueue();

    // the round lag log looks at the connection once a frame, after it was read
    if ( state == GS_PLAY )
    {
        gStage stage( sg_STAGE( LagLog ) );
        sg_rclLag.Sample();
    }
#endif

    {
    gStage simStage( sg_STAGE( Sim ) );
	gDelayCommand::Run(gtime);
	gZone::Timesteps(gtime);

    {
        static float lastTime = 1e42;
        if(sg_gameTimeInterval >= 0 && (gtime >= lastTime + sg_gameTimeInterval || gtime < lastTime)) {
            double time;
            if (sg_gameTimeInterval >0){
                time = (floor(gtime/sg_gameTimeInterval))*sg_gameTimeInterval;
            } else{
                time = gtime;
            }
            sg_gameTimeWriter << time << gtime;
            sg_gameTimeWriter.write();
            lastTime = time;
        }
    } {
        static float lastTime = 1e42;
        if((gtime > sg_playerPositioningStartTime) && (sg_tacticalPositionInterval >= 0) && (gtime >= lastTime + sg_tacticalPositionInterval || gtime < lastTime)) {
            gCycle::TacticalPositioning(gtime);
            lastTime = gtime;
        }
    } {
        static float lastTime = 1e42;
        if((sg_playerGridPosInterval >= 0) && (gtime > sg_playerGridPosInterval) && (gtime >= lastTime + sg_playerGridPosInterval || gtime < lastTime)) {
            ePlayerNetID::GridPosLadderLog();
            lastTime = gtime;
        }
    } {
        static float lastTime = 1e42;
        if((sg_zoneGridPosInterval >= 0) && (gtime > sg_zoneGridPosInterval) && (gtime >= lastTime + sg_zoneGridPosInterval || gtime < lastTime)) {
            gZone::GridPosLadderLog();
            lastTime = gtime;
        }
    } {
        static float lastTime = 1e42;
        if((sg_onlineStatsInterval >= 0) && (gtime > sg_onlineStatsInterval) && (gtime >= lastTime + sg_onlineStatsInterval || gtime < lastTime)) {
            ePlayerNetID::OnlineStatsLadderLog();
            lastTime = gtime;
        }
    } {
        static float lastTime = 1e42;
        if(sg_svgOutputFreq >= 0 && (gtime >= lastTime + sg_svgOutputFreq || gtime < lastTime)) {
            sg_svgOutput.Create();
            if(sg_svgOutputScoreDifferences) {
                ePlayerNetID::LogScoreDifferences();
            }
            lastTime = gtime;
        }
    }
    }

    if (state==GS_PLAY){
        if (gtime<0 && gtime>-PREPARE_TIME+.3)
            eCamera::s_Timestep(grid, gtime);
        else{
            // keep ping weight high while playing, that gives the best meassurements
            nPingAverager::SetWeight(1);

            if (gtime>=lastTime_gameloop){

 				#ifdef CONNECTION_STRESS
                if ( sg_ConnectionStress )
                {
                    tRandomizer & randomizer = tRandomizer::GetInstance();
                    int random = randomizer.Get( 1000 );
                    if ( random == 0 )
                    {
                        sg_RequestedDisconnection = true;
                        //sn_SetNetState( nSTANDALONE );
                        goon = false;
                    }
                }
				#endif


                Timestep(gtime,true);
                lastTime_gameloop=gtime;
            }
            lastTime_gameloop=gtime;
        }
        //    else if (lastTime_gameloop>gtime+10)
        // lastTime_gameloop=gtime;



        if (sn_GetNetState()!=nCLIENT)
        {
            // simulate IAs
            for(int i=se_PlayerNetIDs.Len()-1;i>=0;i--)
            {
                gAIPlayer *ai = dynamic_cast<gAIPlayer*>(se_PlayerNetIDs(i));
                if (ai && think)
                    ai->Timestep(gtime);
            }

            Analysis(gtime);

            // wait for chatting players
            if ( sn_GetNetState()==nSERVER && gtime < sg_lastChatBreakTime + 1 )
                se_PauseGameTimer( gtime < sg_lastChatBreakTime && ePlayerNetID::WaitToLeaveChat(), eTIMER_PAUSE_GAME );
        }

        // send game object updates
        {
            gStage stage( sg_STAGE( Net ) );
            nNetObject::SyncAll();
            sn_SendPlanned();
        }

        if ( gtime<=-PREPARE_TIME+.5 || !goon || !synced )
        {
#ifndef DEDICATED
            if (input)
            {
                if ( !synced )
                {
                    con.CenterDisplay(tString(tOutput("$network_login_sync")),0);
                }

                if ( sr_glOut )
                    rSysDep::ClearGL();
            }

            if ( input )
                rSysDep::SwapGL();
#endif
        }
        else
            Render(grid, gtime, input);

        if ( netstate != sn_GetNetState() )
        {
            return false;
        }

        return goon;
    }
    else{
        // between rounds, assume we're synced
        //if ( !synced_ && sn_GetNetState() != nSERVER )
        //    ePlayerNetID::Update();
        // synced_ = true;

#ifndef DEDICATED
        // send game object updates
        nNetObject::SyncAll();
        sn_SendPlanned();

        if (input)
        {
            if (sr_glOut)
                rSysDep::ClearGL();
            rSysDep::SwapGL();
        }
#endif
        tDelay( 10000 );
        return goon;
    }
}


bool gGame::GridIsReady(int client){
    return HasBeenTransmitted(client) &&
           (client_gamestate[client]>=GS_TRANSFER_OBJECTS &&
            client_gamestate[client]<=GS_DELETE_OBJECTS);
}

bool SafeToSpawnObject()
{
    return gridExist;
}

#include <fcntl.h>
#include <stdio.h>
#include <errno.h>

bool GameLoop(bool input=true){
    /*
      int oldflags = fcntl (fileno(stdin), F_GETFD, 0);
      if (oldflags<0)
      std::cout << errno << '\n';

      if (fcntl(fileno(stdin), F_SETFL, oldflags | O_NONBLOCK)<0)
      std::cout << errno << '\n';

    //if (std::cin && std::cin.good() && !std::cin.eof() && !std::cin.fail() && !std::cin.bad()){
    //if (std::cin.rdbuf()->overflow()!=EOF){
    //if (std::cin.rdbuf()->in_avail()>0){

    char c[10];
    int in=0;
    in=read (fileno(stdin),c,9);
    for (int i=0;i<in;i++)
    std::cout << c;
     */

    // see if pings have dramatically changed
    if(sn_GetNetState()==nSERVER){
        REAL t=tSysTimeFloat();
        for(int i=se_PlayerNetIDs.Len()-1;i>=0;i--){
            ePlayerNetID *p=se_PlayerNetIDs(i);

            // get average and variance (increased a bit) of this player's ping
            nPingAverager const & averager = sn_Connections[p->Owner()].ping;
            REAL realping = averager.GetPing();
            REAL pingvariance = averager.GetSlowAverager().GetDataVariance() + realping * realping * .01;

            // deviation of real ping and synced ping
            REAL deviation = realping - p->ping;

            // measured against the variance, this player's ping deviates this much
            // from the communicated value
            REAL relativedeviation = deviation * deviation / pingvariance;

            if (0 == p->Owner())
                realping = 0;

            if ( ( t - p->lastSync - 5 ) * relativedeviation > 5 ){
                // if yes, send a message about it
                p->ping = realping;
                p->RequestSync(false);
            }
        }
    }

    bool goon=false;
    if(sg_currentGame){
        tControlledPTR< nNetObject > keep( sg_currentGame );
        {
            gStage stage( sg_STAGE( State ) );
            sg_currentGame->StateUpdate();
        }
        goon=!uMenu::quickexit && bool(sg_currentGame) && sg_currentGame->GameLoop(input);
    }
    return goon;
}

void gameloop_idle()
{
    // se_UserShowScores( false );
    sg_Receive();
    nNetObject::SyncAll();
    sn_SendPlanned();
    GameLoop(false);
}

static eSoundPlayer introPlayer(intro);
static eSoundPlayer extroPlayer(extro);

static void sg_EnterGameCleanup();

void sg_EnterGameCore( nNetState enter_state ){
    se_UserShowScores( false );

    sg_RequestedDisconnection = false;

    sr_con.SetHeight(7);

    extroPlayer.End();
    introPlayer.MakeGlobal();
    introPlayer.Reset();

    sg_SoundPause( true, false );

    //  exit_game_objects(grid);

    // enter single player settings
    if ( sn_GetNetState() != nCLIENT )
    {
        sg_currentSettings = &singlePlayer;
        sg_copySettings();
    }

    gHighscoresBase::LoadAll();
    gQueuePlayers::Load();

    uMenu::SetIdle(gameloop_idle);
    sr_con.autoDisplayAtSwap=true;
    bool goon=true;
    while (bool(sg_currentGame) && goon && sn_GetNetState()==enter_state){
#ifdef DEDICATED // read input
        sr_Read_stdin();
        if ( sn_BasicNetworkSystem.Select( 1.0 / ( sg_dedicatedFPSIdleFactor * sg_dedicatedFPS )  ) )
        {
            // new network data arrived, do the most urgent work now
            tAdvanceFrame();
            sg_Receive();
            se_SyncGameTimer();
            sg_currentGame->StateUpdate();
            REAL time=se_GameTime();
            if ( time > 0 )
            {
                // only simulate the objects that have pending events to execute
                eGameObject::s_Timestep(sg_currentGame->Grid(), time, 1E+10 );

                // send out updates immediately
                nNetObject::SyncAll();
                tAdvanceFrame();
                sn_SendPlanned();
            }
        }
#endif

        // do the regular simulation
        tAdvanceFrame();

        goon=GameLoop() && sn_GetNetState() == enter_state;

        gStage stage( sg_STAGE( ToDo ) );
        st_DoToDo();
    }

    sg_SoundPause( false, false );

    extroPlayer.MakeGlobal();
    extroPlayer.Reset();

    sg_EnterGameCleanup();
}

void sg_EnterGameCleanup()
{
#ifndef DEDICATED
    // a round we are leaving in the middle of (or were thrown out of) is logged as far as it got
    sg_rclLag.End( true );
    // and on the disk before the game goes on
    sg_rclFiles.Finish();
#endif

    gHighscoresBase::SaveAll();
    gQueuePlayers::Save();
    //HACK RACE begin
    if ( sg_RaceTimerEnabled )
    {
        gRaceScores::Write();
    }
    //HACK RACE end

    gQueuePlayers::Reset();

    sn_SetNetState( nSTANDALONE );

    // delete all AI players
    gAIPlayer::ClearAll();
    // gAIPlayer::SetNumberOfAIs(0, 0, 0, -1);
    // gAITeam::BalanceWithAIs( false );
    // gAIPlayer::ClearAll();

    gLogo::SetDisplayed(true);
    uMenu::SetIdle(NULL);
    sr_con.autoDisplayAtSwap=false;
    sr_con.fullscreen=false;

    //  exit_game_objects(grid);
    nNetObject::ClearAll();
    ePlayerNetID::ClearAll();
    sg_currentGame = NULL;
    uMenu::exitToMain = false;

    rModel::ClearCache();
}

void sg_EnterGame( nNetState enter_state )
{
    try
    {
        // enter the game
        sg_EnterGameCore( enter_state );
    }
    catch (tException const & e)
    {
        // cleanup
        sg_EnterGameCleanup();

        // inform user of generic errors
        tConsole::Message( e.GetName(), e.GetDescription(), 120000 );
    }
    // again: VC6 does not catch tGenericException with above statement
#ifdef _MSC_VER
#pragma warning ( disable : 4286 )
    catch (tGenericException const & e)
    {
        // cleanup
        sg_EnterGameCleanup();

        // inform user of generic errors
        tConsole::Message( e.GetName(), e.GetDescription(), 120000 );
    }
#endif

    // bounce teams
    for ( int i = eTeam::teams.Len()-1; i>=0; --i )
    {
        tJUST_CONTROLLED_PTR< eTeam > t = eTeam::teams(i);
    }
}

bool GridIsReady(int c){
    return bool(sg_currentGame) && sg_currentGame->GridIsReady(c);
}


// avoid transfer of game objects if the grid is not yes constructed
static bool notrans(){
    return !GridIsReady(eTransferInhibitor::User());
}

static eTransferInhibitor inh(&notrans);

// are we active?
void Activate(bool act){
#ifdef DEBUG
    return;
#endif

// another fullscreen fix ammendmend: avoid the short screen flicker
// by ignoring deactivation events in fullscreen mode completely.
#ifndef WIN32
#ifndef MACOSX
    if ( currentScreensetting.fullscreen && !act )
    {
        return;
    }
#endif
#endif

    sr_Activate( act );

    if (!sr_keepWindowActive || act)
    {
        sg_SoundPause( !act, true );
    }

    if ( !tRecorder::IsRunning() )
    {
        if (sn_GetNetState()==nSTANDALONE)
        {
            se_PauseGameTimer(!act, eTIMER_PAUSE_INACTIVE);
        }

        se_ChatState( ePlayerNetID::ChatFlags_Away, !act);
    }
}

// ************************************
// full screen messages from the server
// ************************************

static nVersionFeature sg_fullscreenMessages(14);

static void sg_FullscreenIdle()
{
    tAdvanceFrame();
    se_SyncGameTimer();
    gGame::NetSync();
    if ( sg_currentGame )
        sg_currentGame->StateUpdate();
}

void sg_ClientFullscreenMessage( tOutput const & title, tOutput const & message, REAL timeout ){
    // keep syncing the network
    rPerFrameTask idle( sg_FullscreenIdle );

#ifndef DEDICATED
    // the game loop stands still for as long as the message is up: not a long frame
    sg_rclLag.Skip();
#endif

    // stop the game
    bool paused = se_mainGameTimer && se_mainGameTimer->speed < .0001;
    if( sn_GetNetState() != nCLIENT )
    {
        se_PauseGameTimer(true, eTIMER_PAUSE_GAME);
    }

    // put players into idle mode
    ePlayerNetID::SpectateAll();
    se_ChatState( ePlayerNetID::ChatFlags_Menu, true );

    // remove scores
    se_UserShowScores( false );

    // show message
    uMenu::Message( title, message, timeout );

    // and print it to the console
#ifndef DEDICATED
    con <<  title << "\n" << message << "\n";
#endif


    // continue the game
    if( sn_GetNetState() != nCLIENT )
    {
        se_PauseGameTimer(paused, eTIMER_PAUSE_GAME);
    }

    // get players out of idle mode again
    ePlayerNetID::SpectateAll(false);
    se_ChatState( ePlayerNetID::ChatFlags_Menu, false );
}

static tString sg_fullscreenMessageTitle;
static tString sg_fullscreenMessageMessage;
static REAL sg_fullscreenMessageTimeout = 0.0;
static void sg_TodoClientFullscreenMessage()
{
    sg_ClientFullscreenMessage( sg_fullscreenMessageTitle, sg_fullscreenMessageMessage, sg_fullscreenMessageTimeout );
}

static void sg_ClientFullscreenMessage(nMessage &m){
    if (sn_GetNetState()!=nSERVER){
        // to test timeouts during fullscreen message display:
        // m.Send( m.SenderID() );

        sg_fullscreenMessageTimeout = 60;

        m >> sg_fullscreenMessageTitle;
        m >> sg_fullscreenMessageMessage;
        m >> sg_fullscreenMessageTimeout;

        st_ToDo( sg_TodoClientFullscreenMessage );
    }
}

static nDescriptor sg_clientFullscreenMessage(312,sg_ClientFullscreenMessage,"client_fsm");

void sg_FullscreenMessageWait()
{
    if( sn_GetNetState() != nSERVER )
    {
        return;
    }

    // wait for the clients to have seen the message
    {
        // stop the game
        bool paused = se_mainGameTimer && se_mainGameTimer->speed < .0001;
        se_PauseGameTimer(true, eTIMER_PAUSE_GAME);
        gGame::NetSyncIdle();

        REAL waitTo = tSysTimeFloat() + sg_fullscreenMessageTimeout;
        REAL waitToMin = tSysTimeFloat() + 1.0;

        // wait for players to see it
        bool goon = true;
        while( goon && waitTo > tSysTimeFloat() )
        {
            sg_FullscreenIdle();
            gameloop_idle();
            if ( se_GameTime() > sg_lastChatBreakTime )
                se_PauseGameTimer(true, eTIMER_PAUSE_GAME);

            // give the clients a second to enter chat state
            if ( tSysTimeFloat() > waitToMin )
            {
                goon = false;
                for ( int i = se_PlayerNetIDs.Len()-1; i>=0; --i )
                {
                    ePlayerNetID* player = se_PlayerNetIDs(i);
                    if ( player->IsChatting() )
                        goon = true;
                }
            }
        }

        // continue the game
        se_PauseGameTimer(paused, eTIMER_PAUSE_GAME);
        gGame::NetSyncIdle();
    }
}

// causes the connected clients to break and print a fullscreen message
void sg_FullscreenMessage(tOutput const & title, tOutput const & message, REAL timeout, int client){
    tJUST_CONTROLLED_PTR< nMessage > m=new nMessage(sg_clientFullscreenMessage);
    *m << title;
    *m << message;
    *m << timeout;

    tString complete( title );
    complete << "\n" << message << "\n";

    if (client <= 0){
        if ( sg_fullscreenMessages.Supported() )
            m->BroadCast();
        else
        {
            for(int c = MAXCLIENTS; c > 0; --c)
            {
                if ( sn_Connections[c].socket )
                {
                    if ( sg_fullscreenMessages.Supported(c) )
                    {
                        m->Send(c);
                    }
                    else
                    {
                        sn_ConsoleOut(complete, c);
                    }
                }
            }
        }

        double before = tSysTimeFloat();
        sg_ClientFullscreenMessage( title, message, timeout );
        double after = tSysTimeFloat();

        // store rest of timeout and wait for the clients.
        sg_fullscreenMessageTimeout = timeout - (after-before);
        st_ToDo( sg_FullscreenMessageWait );
    }
    else
    {
        if ( sg_fullscreenMessages.Supported(client) )
            m->Send(client);
        else
            sn_ConsoleOut(complete, client);
    }
}

static void sg_FullscreenMessageConf(std::istream &s)
{
    // read the timeout
    REAL timeout;
    s >> timeout;

    if ( !s.good() || s.eof() )
    {
        con << "Usage: FULLSCREEN_MESSAGE <timeout> <message>\n";
        return;
    }

    // read the message
    tString message;
    message.ReadLine( s, true );

    message += "\n";

    // display it
    sg_FullscreenMessage( "$fullscreen_message_title", message , timeout );
}

static tConfItemFunc sg_fullscreenMessageConf("FULLSCREEN_MESSAGE",&sg_FullscreenMessageConf);

// **************
// Login callback
// **************

// message of day presented to clients logging in
tString sg_greeting("");
static tConfItemLine a_mod("MESSAGE_OF_DAY",sg_greeting);

tString sg_greetingTitle("");
static tConfItemLine a_tod("TITLE_OF_DAY",sg_greetingTitle);

REAL sg_greetingTimeout=60;
static tSettingItem< REAL > a_modt("MESSAGE_OF_DAY_TIMEOUT",sg_greetingTimeout);

static void LoginCallback(){
    client_gamestate[nCallbackLoginLogout::User()]=0;
    if ( nCallbackLoginLogout::Login() && nCallbackLoginLogout::User() > 0 )
    {
        if ( sg_greeting.Len()>1 )
        {
            if ( sg_greetingTitle.Len() <= 1 )
                sg_greetingTitle = "Server message";

            sg_FullscreenMessage( sg_greetingTitle, sg_greeting, sg_greetingTimeout, nCallbackLoginLogout::User() );
        }
    }

    // flag indicating wether we were in client bode
    static bool wasClient = false;

    // lost connection to server/disconnected
    if( wasClient && !nCallbackLoginLogout::Login() && sn_GetNetState() == nSTANDALONE )
    {
        // drop all menu activity
        if ( !uMenu::quickexit )
        {
            uMenu::quickexit = uMenu::QuickExit_Game;
        }
    }

    wasClient = nCallbackLoginLogout::Login() && nCallbackLoginLogout::User() == 0;
}

static nCallbackLoginLogout lc(LoginCallback);

static void sg_FillServerSettings()
{
    nServerInfo::SettingsDigest & digest = *nCallbackFillServerInfo::ToFill();

    digest.SetFlag( nServerInfo::SettingsDigest::Flags_NondefaultMap,
                    mapfile != DEFAULT_MAP );
    digest.SetFlag( nServerInfo::SettingsDigest::Flags_TeamPlay,
                    multiPlayer.maxPlayersPerTeam > 1 );

    digest.wallsLength_ = multiPlayer.wallsLength/gCycleMovement::MaximalSpeed();
}

static nCallbackFillServerInfo sg_fillServerSettings(sg_FillServerSettings);

static void sg_DeclareRoundWinner(std::istream &s)
{
	tString params;
    params.ReadLine( s, true );
    int pos = 0;
    ePlayerNetID *winningPlayer = NULL;
    eTeam *winningTeam = NULL;

    tString winnerName = params.ExtractNonBlankSubString(pos);
    winningPlayer = ePlayerNetID::FindPlayerByName(winnerName);

    if (winningPlayer)
        winningTeam = winningPlayer->CurrentTeam();
    else
        winningTeam = eTeam::FindTeamByName(winnerName);

    if (!winningTeam) return;

    sg_DeclareWinner(winningTeam, tOutput("$player_win_command"));
}

static tConfItemFunc sg_DeclareRoundWinner_conf("DECLARE_ROUND_WINNER",&sg_DeclareRoundWinner);

static void sg_KillAllPlayers(std::istream &s)
{
    if (se_PlayerNetIDs.Len()>0){
        int max = se_PlayerNetIDs.Len();
        for(int i=0;i<max;i++){
            ePlayerNetID *p=se_PlayerNetIDs(i);
            if (p->IsActive() && p->Object() && p->Object()->Alive() )
            {
                gCycle *c = dynamic_cast<gCycle *>(p->Object());
                if(c) c->Kill("KILL_ALL");
            }
        }
    }
}

static tConfItemFunc sg_KillAllPlayers_conf("KILL_ALL", &sg_KillAllPlayers);
static tAccessLevelSetter sg_KillAllPlayers_confLevel( sg_KillAllPlayers_conf, tAccessLevel_Moderator );

static void sg_CustomMessage(std::istream &s)
{
    int pos = 0;
    {
        std::ostringstream str;
        tString language_string_command;
        s >> language_string_command;
        str << "$" << language_string_command.Filter();

        tOutput output;
        while(!s.eof())
        {
            tColoredString msg;
            s >> msg;
            output.SetTemplateParameter(++pos,msg);
        }
        output << str.str().c_str();

        sn_ConsoleOut(tColoredString(output));
    }
}
static tConfItemFunc sg_CustomMessageConf("CUSTOM_MESSAGE", &sg_CustomMessage);

static void sg_CustomPlayerMessage(std::istream &s)
{
    int pos = 0;
    {
        ePlayerNetID *receiver, *sender = 0;
        tString player_name;
        s >> player_name;
        receiver = ePlayerNetID::FindPlayerByName(player_name);

        if (receiver)
        {
            std::ostringstream str;
            tString language_string_command;
            s >> language_string_command;
            str << "$" << language_string_command.Filter();

            tOutput output;
            while(!s.eof())
            {
                tColoredString msg;
                s >> msg;
                output.SetTemplateParameter(++pos,msg);
            }
            output << str.str().c_str();

            sn_ConsoleOut(tColoredString(output), receiver->Owner());
            con << output;
        }
    }
}
static tConfItemFunc sg_CustomPlayerMessageConf("CUSTOM_PLAYER_MESSAGE", &sg_CustomPlayerMessage);

static void sg_CustomCenterMessage(std::istream &s)
{
    int pos = 0;
    {
        std::ostringstream str;
        tString language_string_command;
        s >> language_string_command;
        str << "$" << language_string_command.Filter();

        tOutput output;
        while(!s.eof())
        {
            tColoredString msg;
            s >> msg;
            output.SetTemplateParameter(++pos,msg);
        }
        output << str.str().c_str();
        
        sn_CenterMessage(tColoredString(output));
    }
}
static tConfItemFunc sg_CustomCenterMessageConf("CUSTOM_CENTER_MESSAGE", &sg_CustomCenterMessage);

static void sg_CustomCenterPlayerMessage(std::istream &s)
{
    int pos = 0;
    {
        ePlayerNetID *receiver, *sender = 0;
        tString player_name;
        s >> player_name;
        receiver = ePlayerNetID::FindPlayerByName(player_name);

        if (receiver)
        {
            std::ostringstream str;
            tString language_string_command;
            s >> language_string_command;
            str << "$" << language_string_command.Filter();

            tOutput output;
            while(!s.eof())
            {
                tColoredString msg;
                s >> msg;
                output.SetTemplateParameter(++pos,msg);
            }
            output << str.str().c_str();

            sn_CenterMessage(tColoredString(output), receiver->Owner());
            con << output;
        }
    }
}
static tConfItemFunc sg_CustomPlayerCenterMessageConf("CUSTOM_PLAYER_CENTER_MESSAGE", &sg_CustomCenterPlayerMessage);
static tConfItemFunc sg_CustomCenterPlayerMessageConf("CUSTOM_CENTER_PLAYER_MESSAGE", &sg_CustomCenterPlayerMessage);

static void sg_getCurrentMap(std::istream &s)
{
    if (mapfile != "")
    {
        //  send the ladderlog string
        sg_currentMapWriter << sg_currentSettings->sizeFactor << gArena::SizeMultiplier() << mapfile;
        sg_currentMapWriter.write();

        //  send the message to the caller
        con << "Currently the loaded map is: " << mapfile << "\n";
    }
}
static tConfItemFunc sg_getCurrentMapConf("GET_CURRENT_MAP", &sg_getCurrentMap);

static void sg_ladderlogClear(std::istream &s)
{
    std::ofstream o;
    if ( tDirectories::Var().Open(o, "ladderlog.txt", std::ios::trunc) ) {}
    o.close();
}
static tConfItemFunc sg_ladderlogClearConf("CLEAR_LADDERLOG", &sg_ladderlogClear);
static tAccessLevelSetter sg_ladderlogClearLevel(sg_ladderlogClearConf, tAccessLevel_Owner);

static void sg_chatlogClear(std::istream &s)
{
    std::ofstream o;
    if ( tDirectories::Var().Open(o, "chatlog.txt", std::ios::trunc) ){}
    o.close();
    if ( tDirectories::Var().Open(o, "chatlog_colors.txt", std::ios::trunc) ){}
    o.close();
}
static tConfItemFunc sg_chatlogClearConf("CLEAR_CHATLOG", &sg_chatlogClear);
static tAccessLevelSetter sg_chatlogClearConfLevel(sg_chatlogClearConf, tAccessLevel_Owner);

static void sg_scorelogClear(std::istream &s)
{
    std::ofstream o;
    if ( tDirectories::Var().Open(o, "scorelog.txt", std::ios::trunc) ) {}
    o.close();
}
static tConfItemFunc sg_scorelogClearConf("CLEAR_SCORELOG", &sg_scorelogClear);
static tAccessLevelSetter sg_scorelogClearConfLevel(sg_scorelogClearConf, tAccessLevel_Owner);

static void sg_reportsClear(std::istream &s)
{
    std::ofstream o;
    if ( tDirectories::Var().Open(o, "reports.txt", std::ios::trunc) ) {}
    o.close();
}
static tConfItemFunc sg_reportsClearConf("CLEAR_REPORTS", &sg_reportsClear);
static tAccessLevelSetter sg_reportsClearConfLevel(sg_reportsClearConf, tAccessLevel_Owner);

// FORCE_TURN <player> <direction>
// Directly turns a player's cycle. direction: -1 = left, 1 = right.
// Enables external AI scripts to control cycles via SPAWN_SCRIPT.
static void sg_ForceTurn(std::istream &s)
{
    if ( se_NeedsServer( "FORCE_TURN", s, false ) )
        return;

    ePlayerNetID * p = ePlayerNetID::ReadPlayer( s );
    if ( !p || !p->Object() || !p->Object()->Alive() )
        return;

    int dir = 0;
    s >> dir;

    if ( dir != 1 && dir != -1 )
        return;

    gCycle * cycle = dynamic_cast<gCycle *>( p->Object() );
    if ( cycle )
    {
        cycle->Turn( dir );
    }
}

static tConfItemFunc sg_forceTurnConf("FORCE_TURN", &sg_ForceTurn);
static tAccessLevelSetter sg_forceTurnConfLevel(sg_forceTurnConf, tAccessLevel_Moderator);

// FORCE_BRAKE <player> <0|1>
// Sets braking state for a player's cycle. 0 = off, 1 = on.
static void sg_ForceBrake(std::istream &s)
{
    if ( se_NeedsServer( "FORCE_BRAKE", s, false ) )
        return;

    ePlayerNetID * p = ePlayerNetID::ReadPlayer( s );
    if ( !p || !p->Object() || !p->Object()->Alive() )
        return;

    int braking = 0;
    s >> braking;

    gCycle * cycle = dynamic_cast<gCycle *>( p->Object() );
    if ( cycle )
    {
        cycle->SetBraking( braking ? 1 : 0 );
    }
}

static tConfItemFunc sg_forceBrakeConf("FORCE_BRAKE", &sg_ForceBrake);
static tAccessLevelSetter sg_forceBrakeConfLevel(sg_forceBrakeConf, tAccessLevel_Moderator);
