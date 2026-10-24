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

#ifndef gMenus_H
#define gMenus_H

#include "uMenu.h"

extern void  sg_PlayerMenu(), sg_SpecialMenu(), sg_ConfigMenu();
//! the short settings pages: what a player sets, and nothing else (the long
//! ones stay, one level down under Advanced)
extern void  sg_RclPlayerPage(), sg_RclControlsPage(), sg_RclDisplayPage(), sg_RclCameraPage();
//! /kb: the keyboard, to see and change binds (gKeyboardPage.cpp)
extern void  sg_KeyboardPage();
//! what the instant chat keys say, a page of their own
extern void  sg_RclInstantChatPage();
//! Settings: one page of tabs (gSettingsPage.cpp). Its advanced tab lists
//! the rows of the menu given here, which the main menu builds.
extern void  sg_RclSettings();
class uMenu;
extern void  sg_RclSettingsAdvanced( uMenu * advanced );
//! The arena's look (light, dark, classic grid) as a row for a menu. It is on
//! the Display page and, so nobody has to look for it, first on Settings.
uMenuItem *  sg_NewArenaLookItem( uMenu * menu );
extern uMenu sg_screenMenu;
void         sg_ConsoleInput(); // let the player enter one line of console input

#endif
