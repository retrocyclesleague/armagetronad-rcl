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

// RCLVA built into the game. See nRclva.h for where it sits and what it does.

#include "config.h"

#include "nRclva.h"

#include "nNetwork.h"
#include "nSocket.h"
#include "tConfiguration.h"
#include "tConsole.h"
#include "tDirectories.h"
#include "tRecorder.h"

// ---------------------------------------------------------------------------
// settings (section 6). They are there with or without OpenSSL, so a
// configuration file reads the same everywhere. None is saved by the game:
// they belong in a configuration file someone wrote on purpose.
// ---------------------------------------------------------------------------

namespace
{
class nRclvaLine: public tConfItemLine
{
public:
    nRclvaLine( char const * title, tString & value )
        : tConfItemBase( title ), tConfItemLine( title, value ){}
    virtual bool Save(){ return false; }
};

tString sn_rclvaAuthorities;
nRclvaLine sn_rclvaAuthoritiesConf( "RCLVA_AUTHORITIES", sn_rclvaAuthorities );

tString sn_rclvaAuthorityUrl( "https://retrocyclesleague.com" );
nRclvaLine sn_rclvaAuthorityUrlConf( "RCLVA_AUTHORITY_URL", sn_rclvaAuthorityUrl );

bool sn_rclvaRequired = false;
tSettingItem< bool > sn_rclvaRequiredConf( "RCLVA_REQUIRED", sn_rclvaRequired );

tString sn_rclvaAllowGroups;
nRclvaLine sn_rclvaAllowGroupsConf( "RCLVA_ALLOW_GROUPS", sn_rclvaAllowGroups );

bool sn_rclvaRequireBuild = false;
tSettingItem< bool > sn_rclvaRequireBuildConf( "RCLVA_REQUIRE_BUILD", sn_rclvaRequireBuild );

bool sn_rclvaFailClosed = true;
tSettingItem< bool > sn_rclvaFailClosedConf( "RCLVA_FAIL_CLOSED", sn_rclvaFailClosed );

REAL sn_rclvaTimeout = 8;
tSettingItem< REAL > sn_rclvaTimeoutConf( "RCLVA_TIMEOUT", sn_rclvaTimeout );
} // namespace

#ifndef HAVE_RCLVA

// ---------------------------------------------------------------------------
// built without OpenSSL: a stock game
// ---------------------------------------------------------------------------

namespace nRclva
{
int Inbound( sockaddr const *, char *, int len, int, Wire const & ){ return len; }
int Synthetic( sockaddr *, char *, int ){ return -1; }
bool Outbound( sockaddr const *, char const *, int, Wire const &, int & ){ return false; }
void Poll(){}
void SlotClosing( int, sockaddr const * ){}
void NetworkReset(){}
bool Active(){ return false; }
bool PeerIdentity( sockaddr const *, tString & ){ return false; }
void GetDeviceInfo( DeviceInfo & info ){ info = DeviceInfo(); }
void RequestVerification( tString const & ){}
tString ConnectedServer(){ return tString(); }
}

#else // HAVE_RCLVA

#include "nRclvaAgent.h"
#include "nRclvaCore.h"

#ifndef DEDICATED
#include "tHttps.h"
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <chrono>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

using rclva::Bytes;

namespace
{
#ifdef DEDICATED
const bool sn_serverBuild = true;
#else
const bool sn_serverBuild = false;
#endif

// ---------------------------------------------------------------------------
// small things
// ---------------------------------------------------------------------------

// Timers here run on a real clock: this code is called from inside the socket
// calls, between frames and during them, and what it times is the network.
double Clock()
{
    return std::chrono::duration< double >( std::chrono::steady_clock::now().time_since_epoch() ).count();
}

int64_t UnixTime()
{
    return static_cast< int64_t >( time( NULL ) );
}

void Say( std::string const & line )
{
    con << line.c_str() << "\n";
}

// What protection costs, measured where it is spent and not guessed from a
// process's CPU time: with RCLVA_COST_LOG=<seconds> in the environment, the
// time taken in this file is added up and said every so many seconds. The
// sendto of a datagram this file sends in the game's place is counted apart
// and left out, since the game would have paid for that anyway. Off unless set.
struct Cost
{
    unsigned long calls;
    double seconds;
};
Cost sn_costIn = { 0, 0 }, sn_costOut = { 0, 0 }, sn_costPoll = { 0, 0 }, sn_costWire = { 0, 0 };
double sn_costEvery = -1;       // -1: not looked up yet; 0: off

bool CostOn()
{
    if ( sn_costEvery < 0 )
    {
        char const * const every = getenv( "RCLVA_COST_LOG" );
        sn_costEvery = every && atof( every ) > 0 ? atof( every ) : 0;
    }
    return sn_costEvery > 0;
}

class CostTimer
{
public:
    explicit CostTimer( Cost & cost ): cost_( cost ), began_( CostOn() ? Clock() : 0 ){}
    ~CostTimer()
    {
        if ( sn_costEvery > 0 )
        {
            ++cost_.calls;
            cost_.seconds += Clock() - began_;
        }
    }

private:
    Cost & cost_;
    double began_;
};

void SayCost()
{
    static double last = 0;
    if ( !CostOn() )
        return;
    double const now = Clock();
    if ( last == 0 )
        last = now;
    if ( now - last < sn_costEvery )
        return;
    char text[320];
    snprintf( text, sizeof text,
              "RCLVA cost: %.6f s of the last %.1f s (%lu datagrams in, %lu out, %lu polls; "
              "not counted, the sendto of %lu datagrams sent in the game's place: %.6f s)",
              sn_costIn.seconds + sn_costOut.seconds + sn_costPoll.seconds - sn_costWire.seconds, now - last,
              sn_costIn.calls, sn_costOut.calls, sn_costPoll.calls, sn_costWire.calls, sn_costWire.seconds );
    Say( text );
    Cost const none = { 0, 0 };
    sn_costIn = sn_costOut = sn_costPoll = sn_costWire = none;
    last = now;
}

// an IPv4 address and port: what sessions are kept by
struct Peer
{
    uint32_t ip;
    uint16_t port;

    Peer(): ip( 0 ), port( 0 ){}
    bool operator<( Peer const & other ) const { return ip != other.ip ? ip < other.ip : port < other.port; }
    bool operator==( Peer const & other ) const { return ip == other.ip && port == other.port; }

    std::string Text() const
    {
        char text[32];
        snprintf( text, sizeof( text ), "%u.%u.%u.%u:%u", static_cast< unsigned >( ip >> 24 ),
                  static_cast< unsigned >( ( ip >> 16 ) & 255 ), static_cast< unsigned >( ( ip >> 8 ) & 255 ),
                  static_cast< unsigned >( ip & 255 ), static_cast< unsigned >( port ) );
        return text;
    }
};

bool PeerOf( sockaddr const * address, Peer & out )
{
    if ( !address || address->sa_family != AF_INET )
        return false;
    sockaddr_in const * const in = reinterpret_cast< sockaddr_in const * >( address );
    out.ip = ntohl( in->sin_addr.s_addr );
    out.port = ntohs( in->sin_port );
    return true;
}

void ToSockaddr( Peer const & peer, sockaddr_in & out )
{
    memset( &out, 0, sizeof( out ) );
    out.sin_family = AF_INET;
    out.sin_addr.s_addr = htonl( peer.ip );
    out.sin_port = htons( peer.port );
}

// so many a second, with a little saved up
class Bucket
{
public:
    Bucket( double perSecond, double burst ): rate_( perSecond ), burst_( burst ), tokens_( burst ), at_( 0 ){}

    bool Take( double now )
    {
        tokens_ += ( now - at_ ) * rate_;
        if ( tokens_ > burst_ )
            tokens_ = burst_;
        at_ = now;
        if ( tokens_ < 1 )
            return false;
        tokens_ -= 1;
        return true;
    }

private:
    double rate_, burst_, tokens_, at_;
};

// What was dropped at the door of a session, for the log: datagrams that came
// plain from its address, and ones that did not open (altered, made up, sent
// again, too old). The game never saw any of them.
std::string DropText( unsigned long plain, unsigned long bad, unsigned long taken )
{
    char text[160];
    snprintf( text, sizeof text, "%lu plain, %lu not authentic or seen before (%lu taken)", plain, bad, taken );
    return text;
}

// The game's own datagrams, as far as they have to be known here (16-bit
// big-endian words; messages, then the sender's slot). Only the number of
// the first message is ever looked at.
enum
{
    Stock_LoginDeny = 3,
    Stock_LoginOld = 6,
    Stock_Login = 11,
    Stock_SmallRequest = 52,
    Stock_BigRequest = 53
};

int StockDescriptor( char const * data, int len )
{
    if ( len < 8 || len % 2 != 0 )
        return -1;
    return ( static_cast< unsigned char >( data[0] ) << 8 ) | static_cast< unsigned char >( data[1] );
}

void PutWord( Bytes & out, unsigned value )
{
    out.push_back( static_cast< unsigned char >( value >> 8 ) );
    out.push_back( static_cast< unsigned char >( value ) );
}

// The game's login refusal with this reason: what sn_DisconnectUserNoWarn
// sends, and what makes a client show "Login denied" and the reason.
Bytes StockDeny( std::string const & reason )
{
    std::string const text = rclva::Printable( reason, 180 );
    Bytes data;
    // a string: its length with the terminating zero, then two characters a
    // word, the first in the low byte
    PutWord( data, static_cast< unsigned >( text.size() + 1 ) );
    for ( size_t i = 0; i < text.size() + 1; i += 2 )
    {
        unsigned const low = i < text.size() ? static_cast< unsigned char >( text[i] ) : 0;
        unsigned const high = i + 1 < text.size() ? static_cast< unsigned char >( text[i + 1] ) : 0;
        PutWord( data, ( high << 8 ) | low );
    }
    PutWord( data, 0 );     // no redirection
    PutWord( data, 0 );     // its port, low half
    PutWord( data, 0 );     // and high half

    Bytes out;
    PutWord( out, Stock_LoginDeny );
    PutWord( out, 0 );      // message number 0: not acknowledged
    PutWord( out, static_cast< unsigned >( data.size() / 2 ) );
    out.insert( out.end(), data.begin(), data.end() );
    PutWord( out, 0 );      // from slot 0: the server
    return out;
}

void Send( nRclva::Wire const & wire, Bytes const & datagram )
{
    CostTimer const timer( sn_costWire );
    if ( !datagram.empty() )
        wire.Send( reinterpret_cast< char const * >( &datagram[0] ), static_cast< int >( datagram.size() ) );
}

// a path of the game's (the system's code page on Windows) as the core wants it: UTF-8
std::string PathToUtf8( char const * path )
{
#ifdef _WIN32
    int const wideLen = MultiByteToWideChar( CP_ACP, 0, path, -1, NULL, 0 );
    if ( wideLen <= 0 )
        return path;
    std::vector< wchar_t > wide( static_cast< size_t >( wideLen ) );
    MultiByteToWideChar( CP_ACP, 0, path, -1, &wide[0], wideLen );
    int const len = WideCharToMultiByte( CP_UTF8, 0, &wide[0], -1, NULL, 0, NULL, NULL );
    if ( len <= 0 )
        return path;
    std::vector< char > utf8( static_cast< size_t >( len ) );
    WideCharToMultiByte( CP_UTF8, 0, &wide[0], -1, &utf8[0], len, NULL, NULL );
    return &utf8[0];
#else
    return path;
#endif
}

// ---------------------------------------------------------------------------
// the settings as they are now, and the agent that reads the files
// ---------------------------------------------------------------------------

// The agent is made once and never destroyed: at the end of the program its
// thread simply ends with it, mid-request or not.
rclva::Agent & TheAgent()
{
    static rclva::Agent * const agent = new rclva::Agent;
    return *agent;
}

struct Settings
{
    std::string authorities, groups, url, name;
    bool configured;                        // a trust list is set
    std::vector< rclva::GroupRule > allow;
    bool allowOk;
    std::string dir;

    Settings(): configured( false ), allowOk( true ){}
};

Settings sn_settings;
std::string sn_claimedName;
bool sn_playback = false;

std::shared_ptr< const rclva::Agent::State > sn_state;  // the agent's latest picture, taken in Poll

// Looks at the settings; tells the agent when one it cares about has changed.
void ReadSettings()
{
    // a recording played back has its datagrams in it as the game saw them: RCLVA has nothing to do
    sn_playback = tRecorder::IsPlayingBack();

    std::string const authorities( static_cast< char const * >( sn_rclvaAuthorities ) );
    std::string const groups( static_cast< char const * >( sn_rclvaAllowGroups ) );
    std::string const url( static_cast< char const * >( sn_rclvaAuthorityUrl ) );
    if ( authorities == sn_settings.authorities && groups == sn_settings.groups && url == sn_settings.url &&
         sn_claimedName == sn_settings.name && ( sn_settings.configured || authorities.empty() ) )
        return;

    sn_settings.authorities = authorities;
    sn_settings.groups = groups;
    sn_settings.url = url;
    sn_settings.name = sn_claimedName;
    sn_settings.allowOk = rclva::ParseGroupRules( groups, sn_settings.allow );
    if ( !sn_settings.allowOk )
        Say( "RCLVA: RCLVA_ALLOW_GROUPS cannot be read; nobody will be let in until it can" );

    sn_settings.configured = false;
    for ( size_t i = 0; i < authorities.size(); ++i )
        if ( authorities[i] != ' ' && authorities[i] != '\t' )
            sn_settings.configured = true;
    if ( !sn_settings.configured || sn_playback )
        return;

    if ( sn_settings.dir.empty() )
    {
        tString const path = tDirectories::Var().GetWritePath( "rclva-device.key" );
        std::string folder = PathToUtf8( path );
        std::string::size_type const slash = folder.find_last_of( "/\\" );
        sn_settings.dir = slash == std::string::npos ? std::string( "." ) : folder.substr( 0, slash );
    }

    rclva::Agent::Options options;
    options.role = sn_serverBuild ? rclva::Agent::Role_Server : rclva::Agent::Role_Client;
    options.dir = sn_settings.dir;
    options.authorities = authorities;
    options.version = rclva::Printable( std::string( static_cast< char const * >( sn_programVersion ) ), rclva::MaxVersionLen );
    if ( options.version.empty() )
        options.version = "unknown";
    options.needBuild = !sn_serverBuild;
#ifndef DEDICATED
    // a server never asks anyone anything: its files are brought to it
    options.url = url;
    options.name = sn_claimedName.empty() ? std::string( "player" ) : sn_claimedName;
    options.http = &st_HttpRequest;
    st_HttpsInit();
#endif
    TheAgent().Configure( options );
}

bool Ready()
{
    return sn_settings.configured && !sn_playback && sn_state && sn_state->trustOk;
}

// ---------------------------------------------------------------------------
// the server's side
// ---------------------------------------------------------------------------

struct ServerPeer
{
    rclva::ServerSession * session;
    nRclva::Wire * wire;
    double created, lastSeen;
    bool admitted;
    rclva::Certificate cert;        // of an admitted client
    std::string fingerprint;
    unsigned long taken, plain, bad;    // datagrams of the session: opened; dropped (see DropText)
    unsigned long saidPlain, saidBad;

    ServerPeer(): session( NULL ), wire( NULL ), created( 0 ), lastSeen( 0 ), admitted( false ),
                  taken( 0 ), plain( 0 ), bad( 0 ), saidPlain( 0 ), saidBad( 0 ){}
    ~ServerPeer()
    {
        delete session;
        delete wire;
    }

private:
    ServerPeer( ServerPeer const & );
    ServerPeer & operator=( ServerPeer const & );
};

typedef std::map< Peer, ServerPeer * > PeerMap;
PeerMap sn_sessions;                    // admitted clients
PeerMap sn_pending;                     // handshakes under way, and refused ones until they time out
std::map< Peer, double > sn_gone;       // sessions that have ended: nothing goes there plain (until then)
std::map< Peer, double > sn_upstream;   // addresses this server itself logs in to (master servers)
std::vector< std::pair< Peer, std::string > > sn_toDrop;    // clients the game is to drop at the next Poll
int sn_seenGeneration = -1;

Bucket sn_newHandshakes( 20, 40 );      // a flood of message 1 buys this much work and no more
Bucket sn_repeats( 100, 200 );
Bucket sn_refusals( 5, 10 );
Bucket sn_notes( 0.2, 3 );

enum { MaxPending = 256, MaxSessions = MAXCLIENTS + 8 };

void Erase( PeerMap & map, Peer const & peer )
{
    PeerMap::iterator const found = map.find( peer );
    if ( found != map.end() )
    {
        delete found->second;
        map.erase( found );
    }
}

void SendClose( ServerPeer & peer )
{
    Bytes close;
    if ( peer.session && peer.wire && peer.session->SealClose( close ) )
        for ( int i = 0; i < 3; ++i )
            Send( *peer.wire, close );
}

// why this server cannot take verified clients right now; empty: it can
std::string ServerProblem( rclva::Agent::State const & state, rclva::ServerSession::Setup * setup )
{
    if ( !state.key )
        return "no server key yet";
    if ( !state.haveCert )
        return "no usable server certificate (rclva-server.cert): " + state.certProblem;
    rclva::Policy const * const policy = state.trust.PolicyOf( state.cert.authority );
    rclva::DocResult const check = rclva::CheckCertificate( state.cert, rclva::Cert_Server, UnixTime(), policy, state.key->pub );
    if ( check != rclva::Doc_Ok )
        return std::string( "the server certificate is " ) + rclva::DocResultName( check );
    // message 2 has to fit into the smallest message 1 it may answer
    if ( 172 + state.certDoc.body.size() > rclva::MinHelloDatagram )
        return "the server certificate is too long for the handshake";
    if ( setup )
    {
        setup->key = *state.key;
        setup->cert = state.certDoc;
        setup->policySeq = policy ? policy->seq : 0;
        setup->required = sn_rclvaRequired;
    }
    return std::string();
}

std::string BuildText( rclva::ServerSession const & session, rclva::Verdict const & verdict )
{
    std::string const hash = rclva::HexEncode( session.Proof().build, rclva::HashLen );
    return verdict.buildLabel.empty() ? hash : rclva::Printable( verdict.buildLabel, 64 ) + " (" + hash.substr( 0, 12 ) + ")";
}

// Message 3 was authentic: the verdict, the result, and one line in the log
// either way: who, which device, which build, why. Never a key.
void Judge( Peer const & from, ServerPeer & peer, nRclva::Wire const & reply, double now )
{
    rclva::ServerRules rules;
    rules.required = sn_rclvaRequired;
    rules.allow = sn_settings.allow;
    rules.requireBuild = sn_rclvaRequireBuild;
    rules.failClosed = sn_rclvaFailClosed;

    rclva::Verdict verdict = peer.session->Judge( sn_state->trust, rules, UnixTime() );
    if ( !sn_settings.allowOk && verdict.status == rclva::Status_Admitted )
    {
        verdict.status = rclva::Status_GroupNotAllowed;
        verdict.reason = "server not set up";
    }
    // (whether the game itself has room it says in its own words, through the
    // session; this is the end of the table of sessions)
    if ( verdict.status == rclva::Status_Admitted && sn_sessions.size() >= MaxSessions && sn_sessions.find( from ) == sn_sessions.end() )
    {
        verdict.status = rclva::Status_ServerFull;
        verdict.reason = "server full";
    }
    if ( verdict.status == rclva::Status_Admitted && !sn_rclvaFailClosed )
    {
        rclva::Policy const * const policy = sn_state->trust.PolicyOf( verdict.cert.authority );
        if ( policy && policy->Expired( UnixTime() ) && sn_notes.Take( now ) )
            Say( "RCLVA: warning: the policy of " + verdict.cert.authority + " has expired; the last one is still used (RCLVA_FAIL_CLOSED 0)" );
    }

    peer.fingerprint = rclva::DeviceFingerprint( peer.session->ClientStatic() );
    std::string who = "device " + peer.fingerprint;
    if ( verdict.known )
        who = verdict.cert.Identity() + " serial " + verdict.cert.serial + " " + who;
    if ( peer.session->ProofReadable() )
        who += " build " + BuildText( *peer.session, verdict ) + " version \"" +
               rclva::Printable( peer.session->Proof().version, rclva::MaxVersionLen ) + "\" " + peer.session->Proof().platform;
    who += " from " + from.Text();

    Bytes result;
    if ( !peer.session->Conclude( verdict.status, verdict.reason, result ) )
        return;
    Send( reply, result );

    if ( verdict.status == rclva::Status_Admitted )
    {
        Say( "RCLVA admit: " + who );
        peer.admitted = true;
        peer.cert = verdict.cert;
    }
    else
    {
        char status[16];
        snprintf( status, sizeof( status ), "%d", static_cast< int >( verdict.status ) );
        Say( "RCLVA refuse: " + verdict.reason + " (status " + status + "): " + who );
    }
}

// The session with this address is over, for a reason of this side's. The
// game is asked to drop its connection; until it has, nothing goes to that
// address plain.
void EndSession( Peer const & at, char const * why, bool tell, double now )
{
    PeerMap::iterator const found = sn_sessions.find( at );
    if ( found == sn_sessions.end() )
        return;
    if ( tell )
    {
        // while the session still stands the game's own words go through it
        sockaddr_in address;
        ToSockaddr( at, address );
        if ( sn_RclvaDropAddress( reinterpret_cast< sockaddr const * >( &address ), why ) )
            return;     // SlotClosing has done the rest
        SendClose( *found->second );
    }
    Erase( sn_sessions, at );
    sn_gone[at] = now + 120;
    sn_toDrop.push_back( std::make_pair( at, std::string( why ) ) );
}

int ServerInbound( Peer const & from, char * buffer, int len, int room, nRclva::Wire const & reply )
{
    double const now = Clock();
    const unsigned char * const data = reinterpret_cast< const unsigned char * >( buffer );
    int const type = rclva::DatagramType( data, static_cast< size_t >( len ) );
    PeerMap::iterator const session = sn_sessions.find( from );

    if ( type == rclva::Kind_None )
    {
        // rule 8.4: nothing plain from an address that has a session
        if ( session != sn_sessions.end() )
        {
            ++session->second->plain;
            return -1;
        }
        if ( sn_playback || !sn_rclvaRequired )
            return len;     // anyone may join; this one is a stock client
        // (required it stays, also with no trusted authorities set or none
        // readable: then nobody gets in, which is what a typo should do)

        // Only verified clients may join. A stranger's plain datagram gets
        // through only when it asks about the server (so it shows in server
        // lists) or comes from where this server itself logged in (a master).
        int const descriptor = StockDescriptor( buffer, len );
        if ( descriptor == Stock_SmallRequest || descriptor == Stock_BigRequest )
            return len;
        std::map< Peer, double >::const_iterator const up = sn_upstream.find( from );
        if ( up != sn_upstream.end() && up->second > now )
            return len;
        if ( ( descriptor == Stock_Login || descriptor == Stock_LoginOld ) && sn_refusals.Take( now ) )
        {
            // rule 8.1: told at once, in the game's own words; the game never hears of it
            Send( reply, StockDeny( "verified RCL clients only" ) );
            if ( sn_notes.Take( now ) )
                Say( "RCLVA refuse: verified RCL clients only: a stock client from " + from.Text() );
        }
        return -1;
    }

    // an RCLVA datagram
    if ( !Ready() )
        return -1;

    if ( type == rclva::Kind_Data || type == rclva::Kind_Close )
    {
        if ( session == sn_sessions.end() )
            return -1;
        Bytes out;
        rclva::ServerSession::Event const event = session->second->session->Receive( data, static_cast< size_t >( len ), out );
        if ( event == rclva::ServerSession::Event_Data )
        {
            if ( out.size() > static_cast< size_t >( room ) )
                return -1;
            session->second->lastSeen = now;
            ++session->second->taken;
            if ( !out.empty() )
                memcpy( buffer, &out[0], out.size() );
            return static_cast< int >( out.size() );
        }
        if ( event == rclva::ServerSession::Event_Closed )
            EndSession( from, "$network_kill_logout", false, now );
        else
            ++session->second->bad;
        return -1;
    }

    if ( type == rclva::Kind_Hello )
    {
        PeerMap::iterator pending = sn_pending.find( from );
        if ( pending != sn_pending.end() && pending->second->session->SameHello( data, static_cast< size_t >( len ) ) )
        {
            // a repeat: the same message 2 again
            Bytes out;
            if ( sn_repeats.Take( now ) &&
                 pending->second->session->Receive( data, static_cast< size_t >( len ), out ) == rclva::ServerSession::Event_Offer )
                Send( reply, out );
            return -1;
        }

        rclva::ServerSession::Setup setup;
        std::string const problem = ServerProblem( *sn_state, &setup );
        if ( !problem.empty() )
        {
            if ( sn_notes.Take( now ) )
                Say( "RCLVA: cannot take verified clients: " + problem );
            if ( sn_rclvaRequired && sn_refusals.Take( now ) )
            {
                // before keys exist only this can be said, and anyone could say it
                rclva::Result result;
                result.status = rclva::Status_PolicyUnavailable;
                result.reason = "server not ready";
                Bytes refusal;
                rclva::WriteRefusal( result, refusal );
                Send( reply, refusal );
            }
            return -1;
        }

        // a new handshake: so many a second and no more, and a bounded number under way
        if ( !sn_newHandshakes.Take( now ) )
            return -1;
        if ( pending != sn_pending.end() )
            Erase( sn_pending, from );
        if ( sn_pending.size() >= MaxPending )
        {
            PeerMap::iterator oldest = sn_pending.begin();
            for ( PeerMap::iterator i = sn_pending.begin(); i != sn_pending.end(); ++i )
                if ( i->second->created < oldest->second->created )
                    oldest = i;
            delete oldest->second;
            sn_pending.erase( oldest );
        }

        ServerPeer * const peer = new ServerPeer;
        peer->session = new rclva::ServerSession( setup );
        peer->created = peer->lastSeen = now;
        Bytes out;
        if ( peer->session->Receive( data, static_cast< size_t >( len ), out ) != rclva::ServerSession::Event_Offer )
        {
            delete peer;    // not a message 1 as it has to be: not answered
            return -1;
        }
        sn_pending[from] = peer;
        Send( reply, out );
        return -1;
    }

    if ( type == rclva::Kind_Proof )
    {
        PeerMap::iterator const pending = sn_pending.find( from );
        if ( pending == sn_pending.end() )
            return -1;
        ServerPeer & peer = *pending->second;
        Bytes out;
        rclva::ServerSession::Event const event = peer.session->Receive( data, static_cast< size_t >( len ), out );
        if ( event == rclva::ServerSession::Event_Result )
        {
            if ( sn_repeats.Take( now ) )
                Send( reply, out );
        }
        else if ( event == rclva::ServerSession::Event_Proof )
        {
            Judge( from, peer, reply, now );
            if ( peer.admitted )
            {
                // In: from here on this address has a session. One it had
                // before (the same device, back from the same port) ends.
                EndSession( from, "$network_kill_logout", true, now );
                sn_gone.erase( from );
                for ( size_t i = 0; i < sn_toDrop.size(); )
                    if ( sn_toDrop[i].first == from )
                        sn_toDrop.erase( sn_toDrop.begin() + i );
                    else
                        ++i;
                peer.wire = reply.Clone();
                peer.lastSeen = now;
                sn_sessions[from] = &peer;
                sn_pending.erase( pending );
            }
        }
        return -1;
    }

    // types a client never sends, and unknown ones
    return -1;
}

bool ServerOutbound( Peer const & to, char const * buffer, int len, nRclva::Wire const & wire, int & sent )
{
    PeerMap::iterator const session = sn_sessions.find( to );
    if ( session != sn_sessions.end() )
    {
        Bytes sealed;
        if ( session->second->session->Seal( reinterpret_cast< const unsigned char * >( buffer ), static_cast< size_t >( len ), sealed ) )
            Send( wire, sealed );
        else if ( session->second->session->Channel().Exhausted() )
            sn_toDrop.push_back( std::make_pair( to, std::string( "connection used up" ) ) );
        sent = len;
        return true;
    }

    // a session that has ended: the game may not know yet, and nothing goes there plain
    if ( sn_gone.find( to ) != sn_gone.end() )
    {
        sent = len;
        return true;
    }

    if ( sn_playback || !sn_rclvaRequired )
        return false;

    // Verified clients only: no connected client is ever written to in the
    // clear. (Answers about the server, and this server's own talk to a
    // master server, go to addresses that are no client's.)
    sockaddr_in address;
    ToSockaddr( to, address );
    int slot = 0;
    if ( sn_RclvaSlotOfAddress( reinterpret_cast< sockaddr const * >( &address ), slot ) )
    {
        sent = len;
        return true;
    }
    int const descriptor = StockDescriptor( buffer, len );
    if ( descriptor == Stock_Login || descriptor == Stock_LoginOld )
        sn_upstream[to] = Clock() + 120;
    return false;
}

void ServerPoll( double now )
{
    // handshakes that did not finish in time (and refused ones, kept to answer repeats)
    for ( PeerMap::iterator i = sn_pending.begin(); i != sn_pending.end(); )
    {
        if ( now - i->second->created > sn_rclvaTimeout )
        {
            if ( i->second->session->GetState() == rclva::ServerSession::State_Offered && sn_notes.Take( now ) )
                Say( "RCLVA: handshake from " + i->first.Text() + " not finished in time" );
            delete i->second;
            sn_pending.erase( i++ );
        }
        else
            ++i;
    }

    for ( std::map< Peer, double >::iterator i = sn_gone.begin(); i != sn_gone.end(); )
        if ( i->second < now )
            sn_gone.erase( i++ );
        else
            ++i;
    for ( std::map< Peer, double >::iterator i = sn_upstream.begin(); i != sn_upstream.end(); )
        if ( i->second < now )
            sn_upstream.erase( i++ );
        else
            ++i;

    // a new policy: sessions whose certificate it revokes end now
    if ( sn_state && sn_state->generation != sn_seenGeneration )
    {
        sn_seenGeneration = sn_state->generation;
        std::vector< Peer > revoked;
        for ( PeerMap::iterator i = sn_sessions.begin(); i != sn_sessions.end(); ++i )
        {
            rclva::Policy const * const policy = sn_state->trust.PolicyOf( i->second->cert.authority );
            if ( policy && policy->IsRevoked( i->second->cert.serial ) )
                revoked.push_back( i->first );
        }
        for ( size_t i = 0; i < revoked.size(); ++i )
        {
            PeerMap::iterator const found = sn_sessions.find( revoked[i] );
            if ( found != sn_sessions.end() )
                Say( "RCLVA: certificate revoked, session ended: " + found->second->cert.Identity() + " serial " +
                     found->second->cert.serial + " device " + found->second->fingerprint );
            EndSession( revoked[i], "certificate revoked", true, now );
        }
    }

    // sessions nobody has used for a long while (the game drops silent clients much sooner)
    std::vector< Peer > silent;
    for ( PeerMap::iterator i = sn_sessions.begin(); i != sn_sessions.end(); ++i )
    {
        ServerPeer & peer = *i->second;
        if ( now - peer.lastSeen > 180 )
            silent.push_back( i->first );
        // what was dropped at its door is said, now and then
        if ( ( peer.plain != peer.saidPlain || peer.bad != peer.saidBad ) && sn_notes.Take( now ) )
        {
            peer.saidPlain = peer.plain;
            peer.saidBad = peer.bad;
            Say( "RCLVA dropped: " + DropText( peer.plain, peer.bad, peer.taken ) + ": " + peer.cert.Identity() +
                 " at " + i->first.Text() );
        }
    }
    for ( size_t i = 0; i < silent.size(); ++i )
        EndSession( silent[i], "$network_kill_timeout", true, now );

    // what the game is to drop
    std::vector< std::pair< Peer, std::string > > drop;
    drop.swap( sn_toDrop );
    for ( size_t i = 0; i < drop.size(); ++i )
    {
        sockaddr_in address;
        ToSockaddr( drop[i].first, address );
        sn_RclvaDropAddress( reinterpret_cast< sockaddr const * >( &address ), drop[i].second.c_str() );
    }
}

// ---------------------------------------------------------------------------
// the client's side
// ---------------------------------------------------------------------------

struct Link
{
    enum Mode
    {
        Mode_Asking,    // message 1 is out: is this an RCLVA server?
        Mode_Tunnel,    // it is, and it is a verified one: handshake or session
        Mode_Plain,     // it is a stock server, or one where verification is optional and did not happen
        Mode_Denied     // the game was told why not; nothing more goes out
    };

    Mode mode;
    rclva::ClientSession * session;
    nRclva::Wire * wire;
    double started, lastSent, lastUsed;
    Bytes held;                     // the game's latest datagram while the handshake runs (its login, repeated)
    Bytes deny;                     // a refusal made up here, waiting to be handed to the game
    std::string server;             // who it proved to be
    unsigned long taken, plain, bad;    // datagrams of the session: opened; dropped (see DropText)
    unsigned long saidPlain, saidBad;

    Link(): mode( Mode_Asking ), session( NULL ), wire( NULL ), started( 0 ), lastSent( 0 ), lastUsed( 0 ),
            taken( 0 ), plain( 0 ), bad( 0 ), saidPlain( 0 ), saidBad( 0 ){}
    ~Link()
    {
        delete session;
        delete wire;
    }

private:
    Link( Link const & );
    Link & operator=( Link const & );
};

typedef std::map< Peer, Link * > LinkMap;
LinkMap sn_links;
std::map< Peer, double > sn_requires;   // servers known to require verification: never joined plain

void EraseLink( Peer const & peer )
{
    LinkMap::iterator const found = sn_links.find( peer );
    if ( found != sn_links.end() )
    {
        delete found->second;
        sn_links.erase( found );
    }
}

std::string NotVerifiedText()
{
    if ( sn_state && sn_state->stage == rclva::Agent::Stage_Pending && !sn_state->code.empty() )
        return "not verified - code " + sn_state->code;
    if ( sn_state && sn_state->stage == rclva::Agent::Stage_Revoked )
        return "verification withdrawn";
    return "not verified";
}

// The join cannot go on. The game is told so in its own words: a login
// refusal with the reason, as if the server had sent it.
int Deny( Link & link, std::string const & reason, char * buffer, int room )
{
    link.mode = Link::Mode_Denied;
    link.held.clear();
    delete link.session;
    link.session = NULL;
    Say( "RCLVA: " + reason );
    Bytes const deny = StockDeny( reason );
    if ( deny.size() > static_cast< size_t >( room ) )
        return -1;
    memcpy( buffer, &deny[0], deny.size() );
    return static_cast< int >( deny.size() );
}

// verification is optional there and did not happen, or the server is a
// stock one: the join goes on as a stock client's
void GoPlain( Link & link, nRclva::Wire const * resend )
{
    link.mode = Link::Mode_Plain;
    delete link.session;
    link.session = NULL;
    if ( resend )
        Send( *resend, link.held );
    link.held.clear();
}

int ClientInbound( Peer const & from, char * buffer, int len, int room, nRclva::Wire const & reply )
{
    LinkMap::iterator const found = sn_links.find( from );
    if ( found == sn_links.end() )
        return len;
    Link & link = *found->second;
    const unsigned char * const data = reinterpret_cast< const unsigned char * >( buffer );
    int const type = rclva::DatagramType( data, static_cast< size_t >( len ) );

    if ( link.mode == Link::Mode_Plain )
        return type == rclva::Kind_None ? len : -1;
    if ( link.mode == Link::Mode_Denied || !link.session )
        return -1;
    // while asking, and through a session, nothing plain is taken from that server
    if ( type == rclva::Kind_None )
    {
        if ( link.session->Established() )
            ++link.plain;
        return -1;
    }

    double const now = Clock();
    Bytes out;
    bool const established = link.session->Established();
    rclva::ClientSession::Event const event = link.session->Receive( data, static_cast< size_t >( len ), UnixTime(), out );
    if ( established && event == rclva::ClientSession::Event_None )
        ++link.bad;
    switch ( event )
    {
    case rclva::ClientSession::Event_Data:
        if ( out.size() > static_cast< size_t >( room ) )
            return -1;
        link.lastUsed = now;
        ++link.taken;
        if ( !out.empty() )
            memcpy( buffer, &out[0], out.size() );
        return static_cast< int >( out.size() );

    case rclva::ClientSession::Event_Server:
        switch ( link.session->GetState() )
        {
        case rclva::ClientSession::State_Proof:
            // a verified server; only now does it learn who this is
            link.mode = Link::Mode_Tunnel;
            link.server = link.session->Server().Identity();
            if ( link.session->ServerRequired() )
                sn_requires[from] = now + 3600;
            if ( link.session->Pending() )
            {
                Send( reply, *link.session->Pending() );
                link.session->Transmitted();
            }
            link.lastSent = now;
            Say( "RCLVA: server verified: " + link.server );
            return -1;
        case rclva::ClientSession::State_NoCertificate:
            link.server = link.session->Server().Identity();
            if ( link.session->ServerRequired() )
            {
                sn_requires[from] = now + 3600;
                return Deny( link, NotVerifiedText(), buffer, room );
            }
            GoPlain( link, &reply );
            return -1;
        default:
            return Deny( link, "verification failed", buffer, room );
        }

    case rclva::ClientSession::Event_Result:
        if ( link.session->Established() )
        {
            // in: what the game wanted to send goes now, protected
            if ( !link.held.empty() )
            {
                Bytes sealed;
                if ( link.session->Seal( &link.held[0], link.held.size(), sealed ) )
                    Send( reply, sealed );
                link.held.clear();
            }
            link.lastUsed = now;
            Say( "RCLVA: verified connection" );
            return -1;
        }
        {
            std::string reason = rclva::Printable( link.session->GetResult().reason, 120 );
            if ( reason.empty() )
                reason = "refused";
            // the authority may know more by now: a renewed certificate, or that it was withdrawn
            TheAgent().Ask( false );
            if ( !link.session->ServerRequired() )
            {
                Say( "RCLVA: not verified there (" + reason + "); joining as anyone may" );
                GoPlain( link, &reply );
                return -1;
            }
            return Deny( link, reason, buffer, room );
        }

    case rclva::ClientSession::Event_Closed:
        return Deny( link, "the server closed the connection", buffer, room );

    default:
        // a plain refusal is not proof of anything, and nothing else matters
        return -1;
    }
}

bool ClientOutbound( Peer const & to, char const * buffer, int len, nRclva::Wire const & wire, int & sent )
{
    double const now = Clock();
    LinkMap::iterator found = sn_links.find( to );
    if ( found == sn_links.end() )
    {
        // Only a join starts anything: questions to servers and master
        // servers go as they always did.
        int const descriptor = StockDescriptor( buffer, len );
        if ( ( descriptor != Stock_Login && descriptor != Stock_LoginOld ) || !Ready() || !sn_state->key )
            return false;

        rclva::ClientSession::Setup setup;
        setup.key = *sn_state->key;
        if ( sn_state->stage == rclva::Agent::Stage_Verified )
            setup.cert = sn_state->certDoc;
        setup.trust = sn_state->trust;
        if ( sn_state->buildReady )
            memcpy( setup.build, sn_state->build, rclva::HashLen );
        setup.version = rclva::Printable( std::string( static_cast< char const * >( sn_programVersion ) ), rclva::MaxVersionLen );
        if ( setup.version.empty() )
            setup.version = "unknown";
        setup.platform = rclva::PlatformString();

        Link * const link = new Link;
        link->session = new rclva::ClientSession( setup );
        if ( !link->session->Start() )
        {
            delete link;
            return false;
        }
        link->wire = wire.Clone();
        link->started = link->lastUsed = now;
        found = sn_links.insert( std::make_pair( to, link ) ).first;
    }

    Link & link = *found->second;
    link.lastUsed = now;
    switch ( link.mode )
    {
    case Link::Mode_Plain:
        return false;

    case Link::Mode_Denied:
        sent = len;     // the game is on its way out of this join; nothing more is said
        return true;

    default:
        break;
    }

    if ( link.session && link.session->Established() )
    {
        Bytes sealed;
        if ( link.session->Seal( reinterpret_cast< const unsigned char * >( buffer ), static_cast< size_t >( len ), sealed ) )
            Send( wire, sealed );
        sent = len;
        return true;
    }

    if ( link.mode == Link::Mode_Asking && link.session )
    {
        // Has anything answered message 1 that reads as an RCLVA server and
        // is not a verified one? Such an answer is dropped where it is read
        // (anyone who sees message 1 can make one, and must not be able to
        // stop a join with it), and only running out of time turns it into
        // "server not verified".
        rclva::DocResult const fault = link.session->ServerFault();
        std::map< Peer, double >::const_iterator const known = sn_requires.find( to );
        bool const required = known != sn_requires.end() && known->second > now;

        // No message 2 within half a second, from a server not known to
        // require verification: a stock server. The join goes on plain, as a
        // stock client's would, with this very datagram.
        if ( fault == rclva::Doc_Ok && !required && now - link.started > 0.5 )
        {
            GoPlain( link, NULL );
            return false;
        }

        // Something RCLVA is there and four seconds have brought no verified
        // answer: the game is told, in its own words, before it gives up by itself.
        if ( fault != rclva::Doc_Ok && now - link.started > 4 )
        {
            std::string const reason = fault == rclva::Doc_Expired || fault == rclva::Doc_NotYetValid
                                           ? "server not verified - check the clock" : "server not verified";
            link.session->TimedOut();
            link.mode = Link::Mode_Denied;
            link.held.clear();
            delete link.session;
            link.session = NULL;
            link.deny = StockDeny( reason );
            Say( "RCLVA: " + reason );
            sent = len;
            return true;
        }
    }

    // the handshake is under way: the game's datagram waits, and each one it
    // tries to send is the tick on which message 1 or 3 goes out again
    link.held.assign( buffer, buffer + len );
    if ( link.session && link.session->Pending() && now - link.lastSent >= 0.25 )
    {
        Send( wire, *link.session->Pending() );
        link.session->Transmitted();
        link.lastSent = now;
    }
    sent = len;
    return true;
}

void ClientPoll( double now )
{
    for ( LinkMap::iterator i = sn_links.begin(); i != sn_links.end(); )
    {
        Link & link = *i->second;

        // Message 1, then message 3, every 250 ms until answered, by the
        // clock alone: not by when the game next sends, and not by what
        // arrives. Nothing a datagram from outside does moves lastSent, so a
        // steady run of forged answers cannot hold the repeat back, and each
        // repeat starts the count of doubtful answers afresh (C2a).
        if ( link.session && link.wire && link.session->Pending() && now - link.lastSent >= 0.25 &&
             ( link.mode == Link::Mode_Asking || link.mode == Link::Mode_Tunnel ) )
        {
            Send( *link.wire, *link.session->Pending() );
            link.session->Transmitted();
            link.lastSent = now;
        }

        // what was dropped at the door of the session is said, now and then
        static Bucket notes( 0.1, 2 );
        if ( ( link.plain != link.saidPlain || link.bad != link.saidBad ) && notes.Take( now ) )
        {
            link.saidPlain = link.plain;
            link.saidBad = link.bad;
            Say( "RCLVA dropped: " + DropText( link.plain, link.bad, link.taken ) + ": from the address of " + link.server );
        }

        // joins that were given up without the game closing a connection
        if ( now - link.lastUsed > 120 )
        {
            delete i->second;
            sn_links.erase( i++ );
        }
        else
            ++i;
    }
}

} // namespace

// ---------------------------------------------------------------------------
// what the rest of the game sees
// ---------------------------------------------------------------------------

namespace nRclva
{

bool Active()
{
    return Ready();
}

// The bookkeeping: the settings, the agent's latest picture and its log, the
// timers. Poll is called on every pass of the game's network loop; this is
// done fifty times a second on a client (the timers of its one join want
// that grain) and ten times on a server, which is plenty and costs next to
// nothing (measured with RCLVA_COST_LOG: done on every pass it was most of
// what this file took).
static void sn_Bookkeeping( bool force )
{
    static double last = -1;
    double const now = Clock();
    if ( !force && last >= 0 && now - last < ( sn_serverBuild ? 0.1 : 0.02 ) )
        return;
    last = now;

    ReadSettings();
    if ( sn_serverBuild && sn_rclvaRequired && !sn_playback && sn_GetNetState() == nSERVER )
    {
        // required and not able to verify anyone: closed to all, and said so
        // (not in the first seconds, while the files are still being read;
        // looked at every two seconds, said once a minute)
        static double said = 0, first = 0, looked = 0;
        if ( first == 0 )
            first = now;
        if ( now - first > 5 && now - said > 60 && now - looked > 2 )
        {
            looked = now;
            std::string problem;
            if ( !sn_settings.configured )
                problem = "RCLVA_AUTHORITIES is empty";
            else if ( sn_state && !sn_state->trustOk )
                problem = "RCLVA_AUTHORITIES cannot be read";
            else if ( sn_state )
                problem = ServerProblem( *sn_state, NULL );
            if ( !problem.empty() )
            {
                said = now;
                Say( "RCLVA: RCLVA_REQUIRED is 1 and nobody can be verified (" + problem + "): every join is refused" );
            }
        }
    }
    if ( !sn_settings.configured || sn_playback )
        return;

    sn_state = TheAgent().Get();
    std::vector< std::string > const lines = TheAgent().TakeLog();
    for ( size_t i = 0; i < lines.size(); ++i )
        Say( lines[i] );

    if ( sn_serverBuild )
        ServerPoll( now );
    else
        ClientPoll( now );
}

void Poll()
{
    SayCost();
    CostTimer const timer( sn_costPoll );
    sn_Bookkeeping( false );
}

int Inbound( sockaddr const * from, char * buffer, int len, int room, Wire const & reply )
{
    CostTimer const timer( sn_costIn );
    Peer peer;
    if ( len <= 0 || !PeerOf( from, peer ) )
        return len;
    if ( sn_serverBuild )
        return sn_GetNetState() == nSERVER ? ServerInbound( peer, buffer, len, room, reply ) : len;
    return sn_links.empty() ? len : ClientInbound( peer, buffer, len, room, reply );
}

int Synthetic( sockaddr * from, char * buffer, int room )
{
    if ( sn_serverBuild || sn_links.empty() || !from )
        return -1;
    for ( LinkMap::iterator i = sn_links.begin(); i != sn_links.end(); ++i )
    {
        Bytes & deny = i->second->deny;
        if ( deny.empty() || deny.size() > static_cast< size_t >( room ) )
            continue;
        memcpy( buffer, &deny[0], deny.size() );
        int const len = static_cast< int >( deny.size() );
        deny.clear();
        sockaddr_in address;
        ToSockaddr( i->first, address );
        memcpy( from, &address, sizeof( address ) );
        return len;
    }
    return -1;
}

bool Outbound( sockaddr const * to, char const * buffer, int len, Wire const & wire, int & sent )
{
    CostTimer const timer( sn_costOut );
    Peer peer;
    if ( len <= 0 || !PeerOf( to, peer ) )
        return false;
    if ( sn_serverBuild )
        return sn_GetNetState() == nSERVER && ServerOutbound( peer, buffer, len, wire, sent );
    if ( sn_GetNetState() != nCLIENT || sn_playback || !sn_settings.configured )
        return false;
    return ClientOutbound( peer, buffer, len, wire, sent );
}

void SlotClosing( int slot, sockaddr const * address )
{
    Peer peer;
    if ( !PeerOf( address, peer ) )
        return;
    if ( sn_serverBuild )
    {
        if ( slot <= 0 )
            return;
        PeerMap::iterator const found = sn_sessions.find( peer );
        if ( found != sn_sessions.end() )
        {
            // the game has said its last words to it; this is the tunnel's
            SendClose( *found->second );
            Erase( sn_sessions, peer );
        }
        sn_gone.erase( peer );
    }
    else if ( slot == 0 )
    {
        LinkMap::iterator const found = sn_links.find( peer );
        if ( found != sn_links.end() )
        {
            Bytes close;
            if ( found->second->session && found->second->wire && found->second->session->Established() &&
                 found->second->session->SealClose( close ) )
                for ( int i = 0; i < 3; ++i )
                    Send( *found->second->wire, close );
            EraseLink( peer );
        }
    }
}

void NetworkReset()
{
    // whoever still has a session is told it is over (the sockets are still open here)
    for ( PeerMap::iterator i = sn_sessions.begin(); i != sn_sessions.end(); ++i )
        SendClose( *i->second );
    for ( LinkMap::iterator i = sn_links.begin(); i != sn_links.end(); ++i )
    {
        Bytes close;
        Link & link = *i->second;
        if ( link.session && link.wire && link.session->Established() && link.session->SealClose( close ) )
            for ( int n = 0; n < 3; ++n )
                Send( *link.wire, close );
    }

    for ( PeerMap::iterator i = sn_sessions.begin(); i != sn_sessions.end(); ++i )
        delete i->second;
    sn_sessions.clear();
    for ( PeerMap::iterator i = sn_pending.begin(); i != sn_pending.end(); ++i )
        delete i->second;
    sn_pending.clear();
    for ( LinkMap::iterator i = sn_links.begin(); i != sn_links.end(); ++i )
        delete i->second;
    sn_links.clear();
    sn_gone.clear();
    sn_upstream.clear();
    sn_toDrop.clear();
}

bool PeerIdentity( sockaddr const * address, tString & identity )
{
    Peer peer;
    if ( !PeerOf( address, peer ) )
        return false;
    PeerMap::const_iterator const found = sn_sessions.find( peer );
    if ( found == sn_sessions.end() || !found->second->admitted )
        return false;
    identity = found->second->cert.Identity().c_str();
    return true;
}

void GetDeviceInfo( DeviceInfo & info )
{
    info = DeviceInfo();
    Poll();
    if ( !sn_settings.configured || sn_playback || !sn_state )
        return;
    rclva::Agent::State const & state = *sn_state;
    info.fingerprint = state.fingerprint.c_str();
    info.asking = state.asking;
    info.reachable = state.reachable;
    switch ( state.stage )
    {
    case rclva::Agent::Stage_Starting:
        info.state = Device_Starting;
        break;
    case rclva::Agent::Stage_NotVerified:
        info.state = Device_NotVerified;
        break;
    case rclva::Agent::Stage_Pending:
        info.state = Device_Pending;
        info.code = state.code.c_str();
        break;
    case rclva::Agent::Stage_Verified:
    {
        info.state = Device_Verified;
        info.identity = state.cert.Identity().c_str();
        time_t const until = static_cast< time_t >( state.cert.notAfter );
        struct tm const * const parts = gmtime( &until );
        if ( parts )
        {
            char text[32];
            snprintf( text, sizeof( text ), "%04d-%02d-%02d", parts->tm_year + 1900, parts->tm_mon + 1, parts->tm_mday );
            info.until = text;
        }
        break;
    }
    case rclva::Agent::Stage_Revoked:
        info.state = Device_Revoked;
        break;
    default:
        info.state = state.trustOk ? Device_Error : Device_Off;
        break;
    }
    if ( !state.trustOk )
        info.state = Device_Off;
}

void RequestVerification( tString const & name )
{
    sn_claimedName = rclva::Printable( std::string( static_cast< char const * >( name ) ), 32 );
    sn_Bookkeeping( true );     // the settings as they are now, and the agent told of the name
    if ( sn_settings.configured && !sn_playback )
        TheAgent().Ask( true );
}

tString ConnectedServer()
{
    for ( LinkMap::const_iterator i = sn_links.begin(); i != sn_links.end(); ++i )
        if ( i->second->session && i->second->session->Established() )
            return tString( i->second->server.c_str() );
    return tString();
}

} // namespace nRclva

#ifndef DEDICATED
// RCLVA_VERIFY <name>: what the settings page's "verify" does, for the
// console and for a configuration file
static void sn_RclvaVerify( std::istream & s )
{
    tString name;
    name.ReadLine( s );
    nRclva::RequestVerification( name );
}
static tConfItemFunc sn_rclvaVerifyConf( "RCLVA_VERIFY", &sn_RclvaVerify );
#endif

#endif // HAVE_RCLVA
