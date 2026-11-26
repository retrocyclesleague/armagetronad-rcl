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

#ifndef ArmageTron_RCLVA_H
#define ArmageTron_RCLVA_H

// RCLVA (RCL Verified Authentication) built into the game: who may join a
// server, and the protection of every datagram of a verified connection.
// RCLVA_SPEC.md says what has to hold (section 8 is this file's contract).
//
// It sits beneath the game's own protocol, at the two places where a
// datagram leaves and enters the program (nSocket::Write and nSocket::Read),
// and the game above it is not changed: a verified connection is, to the
// game, an ordinary one.
//
//   leaving:  to a peer with a session, the datagram goes out protected. A
//             client's first datagram of a join is held back while it asks
//             the server who it is (message 1); with no answer in half a
//             second the server is a stock one and the join goes on plain.
//   entering: RCLVA datagrams are taken here (the handshake) or opened and
//             handed on as the game datagram inside. A plain datagram from a
//             peer with a session is dropped. A server that requires
//             verification lets plain datagrams in only when they ask about
//             the server; a stock client's join is answered with the game's
//             own refusal and the reason, and never reaches the game.
//
// The cryptography and the formats are in nRclvaCore (engine-free), what
// waits (files, hashes, HTTP) in nRclvaAgent on a thread of its own. Without
// OpenSSL (HAVE_RCLVA not defined) all of this compiles to nothing and the
// game is a stock one.

#include "tString.h"

struct sockaddr;

namespace nRclva
{
    //! a way to send a datagram on the socket, to the address, that a hook was called for
    class Wire
    {
    public:
        virtual ~Wire(){}
        virtual int Send( char const * data, int len ) const = 0;
        //! a copy that outlives the call (for sending later, such as a close)
        virtual Wire * Clone() const = 0;
    };

    //! A datagram of len bytes from this address is in buffer (room bytes
    //! large). Returns the length the game is to read: len as it is for a
    //! datagram that is none of RCLVA's business, the length of the game
    //! datagram that was inside a protected one (now in buffer), or -1 for a
    //! datagram that was taken or dropped here.
    int Inbound( sockaddr const * from, char * buffer, int len, int room, Wire const & reply );

    //! Nothing has arrived on the socket. If this code has a datagram of its
    //! own for the game (a refusal it makes up when a join has to end and no
    //! datagram arrives to say so), puts it into buffer and its sender into
    //! from, and returns its length; else -1.
    int Synthetic( sockaddr * from, char * buffer, int room );

    //! A datagram is about to go to this address. True: it was dealt with
    //! here (sent protected, or held back) and sent is what the game is to
    //! be told was sent. False: the caller sends it as it is.
    bool Outbound( sockaddr const * to, char const * buffer, int len, Wire const & wire, int & sent );

    //! Each frame, on the main thread: takes what the agent thread has
    //! finished, ends what has timed out, prints what there is to print.
    //! Never waits.
    void Poll();

    //! the game is dropping the connection in this slot (0: a client's to its server)
    void SlotClosing( int slot, sockaddr const * peer );

    //! the network is being shut down or started afresh: nothing of a session survives
    void NetworkReset();

    //! true when a usable list of trusted authorities is set (RCLVA_AUTHORITIES)
    bool Active();

    // ---- server ----

    //! "subject@authority" of the verified connection with this address; false if it is none
    bool PeerIdentity( sockaddr const * peer, tString & identity );

    // ---- client, for the settings page ----

    enum DeviceState
    {
        Device_Off,         //!< no trusted authorities set
        Device_Starting,    //!< the key is being read or made
        Device_NotVerified, //!< no certificate; one can be asked for
        Device_Pending,     //!< asked for; an admin has to approve the code
        Device_Verified,    //!< holds a certificate in its time
        Device_Revoked,     //!< the authority has withdrawn it
        Device_Error        //!< the key could not be read or made
    };

    struct DeviceInfo
    {
        DeviceState state;
        tString fingerprint;    //!< "ABCDE-FGHIJ-KLMNO-PQRST"
        tString code;           //!< the code to tell the admin, while pending
        tString identity;       //!< "subject@authority", when verified
        tString until;          //!< "2026-12-03", when verified
        bool asking;            //!< the authority is being asked right now
        bool reachable;         //!< it answered the last time

        DeviceInfo(): state( Device_Off ), asking( false ), reachable( false ){}
    };

    void GetDeviceInfo( DeviceInfo & info );

    //! asks the authority to verify this device, claiming this name (the
    //! player's login); where a request is already waiting, asks how it stands
    void RequestVerification( tString const & name );

    //! "subject@authority" of the server this client is connected to through
    //! a verified session; empty when it is not
    tString ConnectedServer();
}

// what the network code gives this file (nNetwork.cpp)

//! true and the slot's number if a connected client has this address
bool sn_RclvaSlotOfAddress( sockaddr const * peer, int & slot );
//! drops the client with this address, telling it why; false if there is none
bool sn_RclvaDropAddress( sockaddr const * peer, char const * reason );
//! "subject@authority" of the client in this slot when its connection is a
//! verified one; false when it is not
bool sn_RclvaIdentityOfSlot( int slot, tString & identity );

#endif
