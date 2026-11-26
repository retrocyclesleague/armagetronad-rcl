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

#ifndef ArmageTron_RCLVA_AGENT_H
#define ArmageTron_RCLVA_AGENT_H

// RCLVA: everything that waits. One thread of its own keeps what a device or
// a server holds: its key, its certificate, the policies of the authorities
// it trusts, and (for a client) its standing with its authority, which it
// asks over HTTP. Files are read, signatures verified and the executable
// hashed here, never on the thread that draws frames or moves datagrams; that
// thread only ever takes the latest finished picture (Agent::Get), which is
// never changed once it is handed out.
//
// Engine-free like the core: standard C++ and the core only. HTTP is not in
// here; whoever uses the agent hands it a function for it (the game's own
// st_HttpRequest), or none, and then no authority is ever asked (a server).

#include "nRclvaCore.h"

#include <memory>
#include <string>
#include <vector>

namespace rclva
{

//! one HTTP request to a path under a base URL; the HTTP status, or -1
typedef int HttpFunction( std::string const & method, std::string const & url, std::string const & path,
                          std::string const & contentType, std::string const & requestBody,
                          std::string & body, int maxlen, double budget );

class AgentWorker;

class Agent
{
public:
    enum Role
    {
        Role_Client,    //!< rclva-device.key, rclva-device.cert
        Role_Server     //!< rclva-server.key, rclva-server.pub, rclva-server.cert
    };

    struct Options
    {
        Role role;
        std::string dir;            //!< folder of the files (UTF-8)
        std::string authorities;    //!< the trust list, as in RCLVA_AUTHORITIES
        std::string url;            //!< the authority's base URL (a client's); empty: none
        std::string name;           //!< the name to claim when asking to be verified
        std::string version;        //!< what to call this program there
        std::string buildOf;        //!< the file whose SHA-256 is the build; empty: the running program
        bool needBuild;             //!< hash the build at all (a client)
        bool enrolUnasked;          //!< ask to be verified as soon as the authority says it does not know this device
        HttpFunction * http;        //!< how to reach the authority; NULL: never

        Options(): role( Role_Client ), needBuild( true ), enrolUnasked( false ), http( NULL ){}
        bool operator==( Options const & other ) const;
    };

    enum Stage
    {
        Stage_Starting,     //!< nothing is known yet
        Stage_NotVerified,  //!< no certificate
        Stage_Pending,      //!< asked; an admin has to approve the code
        Stage_Verified,     //!< holds a certificate that is its own and its authority's
        Stage_Revoked,      //!< the authority has withdrawn it
        Stage_NoKey         //!< the key could not be read or made
    };

    //! what is held at one moment; a new one is made for every change
    struct State
    {
        int generation;                         //!< goes up with every change
        bool trustOk;                           //!< the trust list could be read and is not empty
        Stage stage;
        std::string code;                       //!< the code to tell the admin, while pending
        bool reachable;                         //!< the authority answered the last time it was asked
        bool asking;                            //!< it is being asked right now

        std::shared_ptr< const KeyPair > key;   //!< this side's static key; NULL until it is read or made
        std::string fingerprint;                //!< the device fingerprint of that key
        bool buildReady;
        unsigned char build[HashLen];

        bool haveCert;                          //!< cert is this key's, of the role's kind, signed by a trusted authority
        SignedDoc certDoc;
        Certificate cert;
        std::string certProblem;                //!< when there is none: why, for a log

        TrustState trust;                       //!< the trust list and the newest policy of each authority

        State();
    };

    Agent();
    ~Agent();

    //! Starts the thread, or tells it of new options. Cheap to call again
    //! with the same ones.
    void Configure( Options const & options );
    bool Configured() const;

    //! the latest picture; never NULL
    std::shared_ptr< const State > Get() const;

    //! a client: ask the authority now where this device stands; with enrol,
    //! ask to be verified if it does not know the device
    void Ask( bool enrol );

    //! lines for a log that have gathered since the last call (no key is ever in one)
    std::vector< std::string > TakeLog();

    //! ends the thread; the destructor does it too
    void Stop();

private:
    Agent( Agent const & );
    Agent & operator=( Agent const & );

    AgentWorker * worker_;
};

} // namespace rclva

#endif
