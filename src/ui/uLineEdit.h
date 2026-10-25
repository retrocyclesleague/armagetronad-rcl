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

#ifndef ArmageTron_LINE_EDIT_H
#define ArmageTron_LINE_EDIT_H

// One line of text being typed into on a page that draws its own fields
// (/kb's instant chat messages, the settings page's name): the cursor, a
// selection, the keys that move and select (Shift with them), select all,
// copy, cut and paste (Command on the Mac, Ctrl elsewhere), and the mouse:
// a press places the cursor, a drag selects, a double click takes a word.
// The menus' own text rows (uMenuItemString) do the same with their text.

#include "uClipboard.h"
#include "uMenu.h"

#include "rSDL.h"
#include "tSysTime.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

struct uLineEdit
{
    std::string text;
    int cursor;             //!< 0 to text's length
    int anchor;             //!< the selection's other end, -1 for none
    size_t most;            //!< the longest the text may get
    bool dragging;          //!< the mouse holds a selection being dragged out
    double lastClick;
    int lastClickAt;

    uLineEdit(): cursor( 0 ), anchor( -1 ), most( 180 ), dragging( false ), lastClick( -10 ), lastClickAt( -1 ){}

    void Set( std::string const & t )
    {
        text = t;
        cursor = int( text.size() );
        anchor = -1;
        dragging = false;
    }

    bool HasSelection() const
    {
        return anchor >= 0 && anchor != cursor && anchor <= int( text.size() );
    }

    void Selection( int & from, int & to ) const
    {
        if ( !HasSelection() )
        {
            from = to = cursor;
            return;
        }
        from = std::min( anchor, cursor );
        to = std::max( anchor, cursor );
    }

    void DeleteSelection()
    {
        int from, to;
        Selection( from, to );
        anchor = -1;
        if ( from < to )
        {
            text.erase( from, to - from );
            cursor = from;
        }
    }

    void Insert( std::string const & piece )
    {
        DeleteSelection();
        std::string clean;
        for ( size_t i = 0; i < piece.size(); ++i )
        {
            char const c = piece[i];
            if ( c == '\n' || c == '\r' || c == '\t' )
                clean += ' ';
            else if ( static_cast< unsigned char >( c ) >= 32 )
                clean += c;
        }
        size_t const room = text.size() < most ? most - text.size() : 0;
        if ( clean.size() > room )
            clean.resize( room );
        text.insert( cursor, clean );
        cursor += int( clean.size() );
    }

    void SelectAll()
    {
        anchor = 0;
        cursor = int( text.size() );
    }

    void Copy() const
    {
        int from, to;
        Selection( from, to );
        if ( from < to )
            su_ClipboardSet( text.substr( from, to - from ) );
    }

    void Cut()
    {
        if ( !HasSelection() )
            return;
        Copy();
        DeleteSelection();
    }

    void Paste()
    {
        std::string got;
        if ( su_ClipboardGet( got ) && !got.empty() )
            Insert( got );
    }

    // the word around position at: its first position and the one after it
    void WordAt( int at, int & from, int & to ) const
    {
        int const end = int( text.size() );
        from = to = std::min( std::max( at, 0 ), end );
        if ( from < end && std::isspace( static_cast< unsigned char >( text[ from ] ) ) )
        {
            to = from + 1;
            return;
        }
        while ( from > 0 && !std::isspace( static_cast< unsigned char >( text[ from - 1 ] ) ) )
            --from;
        while ( to < end && !std::isspace( static_cast< unsigned char >( text[ to ] ) ) )
            ++to;
    }

    //! A key while the text has the keyboard: true if it was the text's
    //! (Enter and Escape never are).
    bool Key( SDL_keysym const & key )
    {
        SDLMod const mod = key.mod;
#if defined( MACOSX )
        bool const command = ( mod & KMOD_META ) != 0;
#else
        bool const command = ( mod & KMOD_CTRL ) != 0 && !( mod & KMOD_ALT );
#endif
        if ( command )
        {
            switch ( key.sym )
            {
            case SDLK_a: SelectAll(); return true;
            case SDLK_c: Copy(); return true;
            case SDLK_x: Cut(); return true;
            case SDLK_v: Paste(); return true;
            default: break;
            }
        }
        bool const shift = ( mod & KMOD_SHIFT ) != 0;
        int const end = int( text.size() );
        int to = -1;
        switch ( key.sym )
        {
        case SDLK_LEFT:
            if ( !shift && HasSelection() )
            {
                int from, upto;
                Selection( from, upto );
                cursor = from;
                anchor = -1;
                return true;
            }
            to = std::max( 0, cursor - 1 );
            break;
        case SDLK_RIGHT:
            if ( !shift && HasSelection() )
            {
                int from, upto;
                Selection( from, upto );
                cursor = upto;
                anchor = -1;
                return true;
            }
            to = std::min( end, cursor + 1 );
            break;
        case SDLK_HOME:
            to = 0;
            break;
        case SDLK_END:
            to = end;
            break;
        case SDLK_BACKSPACE:
            if ( HasSelection() )
                DeleteSelection();
            else if ( cursor > 0 )
            {
                text.erase( cursor - 1, 1 );
                --cursor;
            }
            return true;
        case SDLK_DELETE:
            if ( HasSelection() )
                DeleteSelection();
            else if ( cursor < end )
                text.erase( cursor, 1 );
            return true;
        default:
            break;
        }
        if ( to >= 0 )
        {
            if ( shift )
            {
                if ( anchor < 0 || !HasSelection() )
                    anchor = cursor;
            }
            else
                anchor = -1;
            cursor = to;
            if ( anchor == cursor )
                anchor = -1;
            return true;
        }
        if ( key.unicode >= 32 && key.unicode < 256 && !command )
        {
            Insert( std::string( 1, char( key.unicode ) ) );
            return true;
        }
        return false;
    }

    //! the position nearest x, the text starting at left, width measuring a piece of it
    int IndexAt( float x, float left, std::function< float( std::string const & ) > const & width ) const
    {
        int best = 0;
        float bestDistance = 1E30f;
        for ( int i = 0; i <= int( text.size() ); ++i )
        {
            float const at = left + ( i ? width( text.substr( 0, i ) ) : 0 );
            float const distance = at > x ? at - x : x - at;
            if ( distance < bestDistance )
            {
                bestDistance = distance;
                best = i;
            }
            else if ( at > x )
                break;
        }
        return best;
    }

    //! a press at position at: places the cursor, or on a second one soon at the same place takes the word
    void Press( int at )
    {
        double const now = tSysTimeFloat();
        if ( now - lastClick < .35 && std::abs( at - lastClickAt ) <= 1 )
        {
            int from, to;
            WordAt( at, from, to );
            anchor = from;
            cursor = to;
            lastClick = -10;
            dragging = false;
            return;
        }
        lastClick = now;
        lastClickAt = at;
        cursor = at;
        anchor = at;
        dragging = true;
    }

    //! the mouse dragged to position at
    void Drag( int at )
    {
        if ( !dragging )
            return;
        if ( anchor < 0 )
            anchor = cursor;
        cursor = at;
    }

    //! The right-click menu, its top left at x, y (field coordinates): cut,
    //! copy, paste and select all, those that do not apply greyed. The page
    //! hands it every event while it is open (uContextMenu).
    void OpenMenu( float x, float y )
    {
        bool const some = HasSelection();
        std::vector< uContextMenu::Entry > entries( 4 );
        entries[0].label = "cut";
        entries[0].enabled = some;
        entries[0].action = [this]() { Cut(); };
        entries[1].label = "copy";
        entries[1].enabled = some;
        entries[1].action = [this]() { Copy(); };
        entries[2].label = "paste";
        entries[2].enabled = true;
        entries[2].action = [this]() { Paste(); };
        entries[3].label = "select all";
        entries[3].enabled = !text.empty();
        entries[3].action = [this]() { SelectAll(); };
        dragging = false;
        uContextMenu::Open( x, y, entries );
    }
};

#endif
