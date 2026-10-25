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

#ifndef ArmageTron_CLIPBOARD_H
#define ArmageTron_CLIPBOARD_H

#include <string>

// The system's clipboard, in the game's own encoding: Windows-1252 (Latin-1
// with the extra marks at 0x80 to 0x9F the interface font draws). Windows
// takes it as Unicode (CF_UNICODETEXT); macOS through pbcopy and pbpaste,
// Linux through wl-copy and wl-paste under Wayland or xclip otherwise, as
// UTF-8. A character the game cannot hold comes in as '?'.
//
// Neither call holds a frame for long: Windows' clipboard answers at once;
// the programs elsewhere run on a thread of their own, a copy without waiting
// for it and a paste for at most a quarter of a second, after which it gives
// up (and comes back empty).

//! puts text on the clipboard; false if it could not
bool su_ClipboardSet( std::string const & text );

//! what is on the clipboard as text; false if there is none (or it took too long)
bool su_ClipboardGet( std::string & text );

// ---- the conversions, for the tests ----

//! the game's text (Windows-1252) as UTF-8
std::string su_GameToUtf8( std::string const & text );
//! UTF-8 as the game's text; what it cannot hold becomes '?'
std::string su_Utf8ToGame( std::string const & text );
//! the game's text as UTF-16
std::wstring su_GameToWide( std::string const & text );
//! UTF-16 as the game's text; what it cannot hold becomes '?'
std::string su_WideToGame( std::wstring const & text );

#endif
