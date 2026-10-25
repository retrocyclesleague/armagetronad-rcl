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

#ifndef ArmageTron_PICKUP_NAME_H
#define ArmageTron_PICKUP_NAME_H

// What a server's name says of a pickup. Jamie: "the thing with pickup is
// that it doesnt always run in the server rcl says it should run in ... the
// fort showed as empty when in fact we are playing here on desos ny". The
// pickups the community runs from Discord name their servers
//
//   - The Grid | discord #pickup | <MODE> | <HOST> -
//
// (Fort | NY, TST | Deli's UK, SBT | RCL Frankfurt, 4 Team Fort | NY, ...).
// This reads such a name, its colour codes already taken out: whether it is
// a pickup, the kind of game (fort, tst, sumo, 2s, wst, or nothing for one it
// does not know) and the host's label as the name gives it ("NY",
// "Deli's UK"). Plain C++ with nothing of the game in it, so the tests can
// build it on their own (scripts/test-pickup-names.cpp, over the real names).

#include <cctype>
#include <string>
#include <vector>

namespace gPickupName
{
    struct Pickup
    {
        bool is;            //!< a pickup's server
        std::string mode;   //!< fort, tst, sumo, 2s, wst; empty for a kind not known
        std::string host;   //!< the host as the name has it, empty if it gives none
    };

    inline std::string Lower( std::string s )
    {
        for ( size_t i = 0; i < s.size(); ++i )
            s[i] = char( std::tolower( static_cast< unsigned char >( s[i] ) ) );
        return s;
    }

    //! the text without spaces and dashes at either end
    inline std::string Trim( std::string const & s )
    {
        size_t from = 0, to = s.size();
        while ( from < to && ( std::isspace( static_cast< unsigned char >( s[ from ] ) ) || s[ from ] == '-' ) )
            ++from;
        while ( to > from && ( std::isspace( static_cast< unsigned char >( s[ to - 1 ] ) ) || s[ to - 1 ] == '-' ) )
            --to;
        return s.substr( from, to - from );
    }

    //! the kind of game a pickup's mode part names
    inline std::string Mode( std::string const & part )
    {
        std::string const m = Lower( Trim( part ) );
        if ( m.find( "fort" ) != std::string::npos )
            return "fort";                  // Fort, 4 Team Fort
        if ( m == "tst" )
            return "tst";
        if ( m == "sbt" || m.find( "sumo" ) != std::string::npos )
            return "sumo";                  // SBT, Sumobar
        if ( m == "2s" )
            return "2s";
        if ( m.compare( 0, 3, "wst" ) == 0 )
            return "wst";                   // WST, WST Classic
        return std::string();
    }

    //! what the name says, colour codes already out
    inline Pickup Read( std::string const & name )
    {
        Pickup pickup;
        pickup.is = false;
        std::vector< std::string > parts;
        std::string part;
        for ( size_t i = 0; i <= name.size(); ++i )
        {
            if ( i == name.size() || name[i] == '|' )
            {
                parts.push_back( Trim( part ) );
                part.clear();
            }
            else
                part += name[i];
        }
        // the part that says it is a pickup; the mode and the host follow it
        for ( size_t i = 0; i < parts.size(); ++i )
        {
            std::string const p = Lower( parts[i] );
            if ( p.find( "#pickup" ) == std::string::npos )
                continue;
            pickup.is = true;
            if ( i + 1 < parts.size() )
                pickup.mode = Mode( parts[ i + 1 ] );
            if ( i + 2 < parts.size() )
                pickup.host = parts[ i + 2 ];
            else if ( i + 1 < parts.size() && pickup.mode.empty() )
                pickup.host = parts[ i + 1 ];   // "discord #pickup | Deso's NY": a host and no mode
            break;
        }
        return pickup;
    }
}

#endif
