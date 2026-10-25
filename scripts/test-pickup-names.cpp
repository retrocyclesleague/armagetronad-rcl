// The pickup name reader (src/tron/gPickupName.h) over the real names in
// scripts/pickup-names.txt. Built and run on its own:
//
//   g++ -std=c++11 -I src/tron scripts/test-pickup-names.cpp -o test-pickup-names
//   ./test-pickup-names scripts/pickup-names.txt
//
// Prints each name that reads wrongly and a count; exits 1 on any failure.

#include "gPickupName.h"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

static std::vector< std::string > Split( std::string const & line, char by )
{
    std::vector< std::string > out;
    std::string part;
    for ( size_t i = 0; i <= line.size(); ++i )
    {
        if ( i == line.size() || line[i] == by )
        {
            out.push_back( part );
            part.clear();
        }
        else
            part += line[i];
    }
    return out;
}

int main( int argc, char ** argv )
{
    char const * const path = argc > 1 ? argv[1] : "scripts/pickup-names.txt";
    std::ifstream in( path );
    if ( !in )
    {
        std::cerr << "cannot read " << path << "\n";
        return 2;
    }
    int checked = 0, failed = 0;
    std::string line;
    while ( std::getline( in, line ) )
    {
        if ( !line.empty() && line[ line.size() - 1 ] == '\r' )
            line.erase( line.size() - 1 );
        if ( line.empty() || line[0] == '#' )
            continue;
        std::vector< std::string > const f = Split( line, '\t' );
        if ( f.size() != 4 )
        {
            std::cerr << "bad fixture line: " << line << "\n";
            return 2;
        }
        std::string const wantMode = f[2] == "-" ? "" : f[2];
        std::string const wantHost = f[3] == "-" ? "" : f[3];
        bool const wantIs = f[1] == "1";
        gPickupName::Pickup const got = gPickupName::Read( f[0] );
        ++checked;
        if ( got.is != wantIs || ( wantIs && ( got.mode != wantMode || got.host != wantHost ) ) )
        {
            ++failed;
            std::cout << "WRONG: \"" << f[0] << "\" read as " << ( got.is ? "pickup" : "not a pickup" )
                      << " mode \"" << got.mode << "\" host \"" << got.host << "\"; wanted "
                      << ( wantIs ? "pickup" : "not a pickup" ) << " mode \"" << wantMode << "\" host \"" << wantHost << "\"\n";
        }
    }
    std::cout << checked << " names, " << failed << " wrong\n";
    return failed ? 1 : 0;
}
