// rclva-connect: the small program a player is handed (RCLVA_SPEC.md, 9.1).
//
// It holds this device's key, asks an authority to verify the device, shows
// the code to tell the admin, keeps the certificate fresh, and listens on
// 127.0.0.1. Whatever game client the player uses connects to that local
// address, and every datagram it sends travels to the server inside the
// protected RCLVA tunnel; the game client itself is not changed at all. It can
// also start the client and reports that program's SHA-256 as the build.
//
// Built from the engine-free parts (src/network/nRclvaCore, nRclvaAgent) and
// nothing else of the game: tools/rclva/build.sh. One exe, no DLL beside it.
//
//   rclva-connect --server <host:port> --authorities <name=key,...> --authority-url <url>
//                 [--listen <port>] [--dir <folder>] [--name <login>]
//                 [--client <program> [--client-arg <argument>]...]
//                 [--build-of <program>]
//
// The same options, one "key value" a line, are read from rclva-connect.cfg
// beside the program first; the command line wins. In a client argument
// {port} and {address} stand for the local port and "127.0.0.1:<port>".
// --client starts that game client and ends with it; --build-of only names
// the client the player starts themselves, so its SHA-256 can be reported.
// With neither, the build reported is this program's own.
//
// Whom it serves: one game client at a time. With --client only the program
// it started (and what that program starts); without, only programs of the
// user who runs it. Anything else that sends to its port is refused, in the
// game's own words when it tries to join, and gets no tunnel. Who holds a
// local port is asked of the system; when that cannot be found out, the
// sender counts as not ours.
//
// What it says is a few plain lines: the device's fingerprint, its state (and
// the code while it waits to be verified), the server, the local address.

#include "nRclvaAgent.h"
#include "nRclvaCore.h"
#include "platform.h"
#include "tHttps.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <deque>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using rclva::Bytes;

namespace
{

char const * const sn_version = "rclva-connect/1";

// ---------------------------------------------------------------------------
// options
// ---------------------------------------------------------------------------

struct Options
{
    std::string server;
    std::string authorities;
    std::string authorityUrl;
    std::string linkUrl;    // the page where a signed-in player confirms this device (C8)
    double linkWait;        // how long the game it starts is held back for that, in seconds (C9)
    int listen;
    std::string dir;
    std::string name;
    std::string client;
    std::vector< std::string > clientArgs;
    std::string buildOf;
    double runSeconds;      // for tests: end by itself after this long; 0: never
    bool verbose;           // also say what the agent thread logs

    Options(): linkWait( 600 ), listen( 0 ), runSeconds( 0 ), verbose( false ){}
};

bool SetOption( Options & options, std::string const & key, std::string const & value )
{
    if ( key == "server" )
        options.server = value;
    else if ( key == "authorities" )
        options.authorities = value;
    else if ( key == "authority-url" )
        options.authorityUrl = value;
    else if ( key == "link-url" )
        options.linkUrl = value;
    else if ( key == "link-wait" )
        options.linkWait = atof( value.c_str() );
    else if ( key == "listen" )
        options.listen = atoi( value.c_str() );
    else if ( key == "dir" )
        options.dir = value;
    else if ( key == "name" )
        options.name = value;
    else if ( key == "client" )
        options.client = value;
    else if ( key == "client-arg" )
        options.clientArgs.push_back( value );
    else if ( key == "build-of" )
        options.buildOf = value;
    else if ( key == "run-seconds" )
        options.runSeconds = atof( value.c_str() );
    else if ( key == "verbose" )
        options.verbose = value != "0";
    else
        return false;
    return true;
}

std::string Trim( std::string const & text )
{
    std::string::size_type begin = 0, end = text.size();
    while ( begin < end && ( text[begin] == ' ' || text[begin] == '\t' || text[begin] == '\r' || text[begin] == '\n' ) )
        ++begin;
    while ( end > begin && ( text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r' || text[end - 1] == '\n' ) )
        --end;
    return text.substr( begin, end - begin );
}

// "key value" lines; '#' starts a comment line
void ReadConfig( std::string const & path, Options & options )
{
    std::string text;
    if ( !rclva::ReadTextFile( path, text, 65536 ) )
        return;
    std::istringstream lines( text );
    std::string line;
    while ( std::getline( lines, line ) )
    {
        line = Trim( line );
        if ( line.empty() || line[0] == '#' )
            continue;
        std::string::size_type const space = line.find_first_of( " \t" );
        std::string const key = line.substr( 0, space );
        std::string const value = space == std::string::npos ? std::string() : Trim( line.substr( space ) );
        if ( !SetOption( options, key, value ) )
            plat::Line( "config     unknown: " + rclva::Printable( key, 40 ) );
    }
}

void Usage()
{
    plat::Line( "usage: rclva-connect --server <host:port> --authorities <name=key,...> --authority-url <url>" );
    plat::Line( "       [--listen <port>] [--dir <folder>] [--name <login>]" );
    plat::Line( "       [--client <program> [--client-arg <argument>]...] [--build-of <program>]" );
}

bool ReadArguments( std::vector< std::string > const & arguments, Options & options )
{
    for ( size_t i = 0; i < arguments.size(); ++i )
    {
        std::string const & arg = arguments[i];
        if ( arg.compare( 0, 2, "--" ) != 0 || i + 1 >= arguments.size() ||
             !SetOption( options, arg.substr( 2 ), arguments[i + 1] ) )
        {
            Usage();
            return false;
        }
        ++i;
    }
    return true;
}

std::string Replaced( std::string text, std::string const & what, std::string const & with )
{
    std::string::size_type at = 0;
    while ( ( at = text.find( what, at ) ) != std::string::npos )
    {
        text.replace( at, what.size(), with );
        at += with.size();
    }
    return text;
}

// ---------------------------------------------------------------------------
// the game's own datagrams, as far as they have to be known here
// (STOCK_PROTOCOL_NOTES.md): big-endian 16-bit words; a datagram is messages
// (number of the message kind, message number, length, data) and then the
// sender's slot.
// ---------------------------------------------------------------------------

enum
{
    Stock_LoginDeny = 3,
    Stock_LoginOld = 6,
    Stock_Login = 11,
    Stock_SmallServer = 50,
    Stock_BigServer = 51,
    Stock_SmallRequest = 52,
    Stock_BigRequest = 53
};

int StockDescriptor( const unsigned char * data, size_t len )
{
    if ( len < 8 || len % 2 != 0 )
        return -1;
    return ( data[0] << 8 ) | data[1];
}

void PutWord( Bytes & out, unsigned value )
{
    out.push_back( static_cast< unsigned char >( value >> 8 ) );
    out.push_back( static_cast< unsigned char >( value ) );
}

// The login refusal a game client shows, with this reason: what a server
// sends when it turns a client away.
Bytes StockDeny( std::string const & reason )
{
    std::string const text = rclva::Printable( reason, 180 );
    Bytes data;
    // the reason: its length with the terminating zero, then two characters a
    // word, the first in the low byte
    PutWord( data, static_cast< unsigned >( text.size() + 1 ) );
    for ( size_t i = 0; i < text.size() + 1; i += 2 )
    {
        unsigned const low = i < text.size() ? static_cast< unsigned char >( text[i] ) : 0;
        unsigned const high = i + 1 < text.size() ? static_cast< unsigned char >( text[i + 1] ) : 0;
        PutWord( data, ( high << 8 ) | low );
    }
    PutWord( data, 0 );     // no redirection
    PutWord( data, 0 );     // port 0, low half
    PutWord( data, 0 );     // and high half

    Bytes out;
    PutWord( out, Stock_LoginDeny );
    PutWord( out, 0 );      // message number 0: not to be acknowledged
    PutWord( out, static_cast< unsigned >( data.size() / 2 ) );
    out.insert( out.end(), data.begin(), data.end() );
    PutWord( out, 0 );      // from slot 0: the server
    return out;
}

// ---------------------------------------------------------------------------
// tunnels: one per local game client (its address and port)
// ---------------------------------------------------------------------------

typedef std::shared_ptr< const rclva::Agent::State > StatePtr;

// what of the device's standing a tunnel was made with: when it differs, a
// tunnel that is down is worth trying again at once
std::string Standing( rclva::Agent::State const & state )
{
    return std::string( 1, static_cast< char >( '0' + state.stage ) ) + state.cert.serial + state.code;
}

struct Tunnel
{
    plat::Address local;
    unsigned long owner;        // the process that holds the local socket
    plat::Udp remote;
    rclva::ClientSession * session;
    bool up;
    bool down;
    std::string why;            // what to tell the game client while down
    double started, lastSent, lastLocal, lastRemote, downSince, lastDeny;
    std::string standing;       // the device's, when the tunnel was begun
    std::deque< Bytes > waiting;

    Tunnel(): owner( 0 ), session( NULL ), up( false ), down( false ), started( 0 ), lastSent( 0 ), lastLocal( 0 ),
              lastRemote( 0 ), downSince( 0 ), lastDeny( 0 ){}
    ~Tunnel(){ delete session; }

private:
    Tunnel( Tunnel const & );
    Tunnel & operator=( Tunnel const & );
};

struct Connector
{
    rclva::Agent agent;
    std::string version;
    plat::Address server;
    plat::Udp listener;
    plat::Udp info;                 // plain server-info questions go out here
    std::map< plat::Address, Tunnel * > tunnels;
    std::vector< std::pair< plat::Address, double > > askers;   // who asked for server info, and when
    Tunnel * probe;                 // the look at the server made at the start
    double probeAgain;
    std::string serverLine;
    int listenPort;

    // whom it serves
    plat::Process child;            // the game client it started, if it did
    bool onlyChild;
    bool linked;                    // there is a page to confirm this device on (link-url)
    struct Seen
    {
        bool ours;
        unsigned long pid;
        double checked;
    };
    std::map< uint16_t, Seen > seen;    // local source ports, and who holds them
    double lastForeignDeny;

    Connector(): probe( NULL ), probeAgain( 0 ), listenPort( 0 ), onlyChild( false ), linked( false ), lastForeignDeny( 0 ){}
};

// Is the sender of a local datagram the game client this connector serves?
// The system is asked who holds the source port, once for a new port and
// again every few seconds (a port can pass to another program).
bool Ours( Connector & connector, plat::Address const & from, double now, unsigned long & pid )
{
    std::map< uint16_t, Connector::Seen >::iterator found = connector.seen.find( from.port );
    if ( found == connector.seen.end() || now - found->second.checked > 5 )
    {
        plat::Owner const owner = plat::OwnerOfUdpPort( from.port );
        Connector::Seen seen;
        seen.pid = owner.pid;
        seen.checked = now;
        seen.ours = owner.known && ( connector.onlyChild ? plat::IsOrDescendsFrom( owner.pid, connector.child )
                                                         : owner.sameUser );
        if ( connector.seen.size() > 512 )
            connector.seen.clear();
        connector.seen[from.port] = seen;
        found = connector.seen.find( from.port );
    }
    pid = found->second.pid;
    return found->second.ours;
}

void Refuse( Connector & connector, plat::Address const & to, int descriptor, std::string const & why, double now );

rclva::ClientSession * NewSession( Connector & connector, bool withCertificate, std::string & standing )
{
    StatePtr const state = connector.agent.Get();
    standing = Standing( *state );
    if ( !state->key )
        return NULL;
    rclva::ClientSession::Setup setup;
    setup.key = *state->key;
    memcpy( setup.build, state->build, rclva::HashLen );
    setup.version = connector.version;
    setup.platform = rclva::PlatformString();
    setup.trust = state->trust;
    if ( withCertificate && state->stage == rclva::Agent::Stage_Verified )
        setup.cert = state->certDoc;
    rclva::ClientSession * const session = new rclva::ClientSession( setup );
    if ( !session->Start() )
    {
        delete session;
        return NULL;
    }
    return session;
}

std::string NotVerifiedText( Connector & connector )
{
    StatePtr const state = connector.agent.Get();
    switch ( state->stage )
    {
    case rclva::Agent::Stage_Pending:
        // with a page to confirm on, the player types nothing: the browser has the code
        if ( connector.linked )
            return "not verified - confirm in your browser (code " + state->code + ")";
        return "not verified - code " + state->code;
    case rclva::Agent::Stage_Revoked:
        return "verification withdrawn";
    default:
        return "not verified";
    }
}

std::string FaultText( rclva::DocResult fault )
{
    switch ( fault )
    {
    case rclva::Doc_Expired:
    case rclva::Doc_NotYetValid:
        return "server not verified - check the clock";
    case rclva::Doc_Revoked:
        return "server not verified - certificate revoked";
    default:
        return "server not verified";
    }
}

void BringDown( Tunnel & tunnel, std::string const & why, double now )
{
    tunnel.up = false;
    tunnel.down = true;
    tunnel.why = why;
    tunnel.downSince = now;
    tunnel.waiting.clear();
    delete tunnel.session;
    tunnel.session = NULL;
}

bool Begin( Connector & connector, Tunnel & tunnel, bool withCertificate, double now )
{
    delete tunnel.session;
    tunnel.session = NewSession( connector, withCertificate, tunnel.standing );
    tunnel.up = tunnel.down = false;
    tunnel.started = now;
    tunnel.lastSent = 0;
    tunnel.lastRemote = now;
    // a new socket for each attempt: the server sees a new address, a new session
    if ( !tunnel.session || !tunnel.remote.Open( 0, 0 ) )
    {
        BringDown( tunnel, "could not start", now );
        return false;
    }
    return true;
}

void SendClose( Tunnel & tunnel, plat::Address const & server )
{
    Bytes close;
    if ( tunnel.session && tunnel.session->SealClose( close ) )
        for ( int i = 0; i < 3; ++i )
            tunnel.remote.Send( server, &close[0], close.size() );
}

void SayServer( Connector & connector, std::string const & line )
{
    if ( line != connector.serverLine )
        plat::Line( connector.serverLine = line );
}

// what came in from the server on a tunnel's socket
void FromServer( Connector & connector, Tunnel & tunnel, const unsigned char * data, size_t len, double now )
{
    if ( !tunnel.session )
        return;
    Bytes out;
    rclva::ClientSession::Event const event = tunnel.session->Receive( data, len, plat::UnixTime(), out );
    if ( event == rclva::ClientSession::Event_None )
        return;
    tunnel.lastRemote = now;

    switch ( event )
    {
    case rclva::ClientSession::Event_Data:
        if ( !tunnel.up )
        {
            tunnel.up = true;
            plat::Line( "client     connected" );
        }
        if ( &tunnel != connector.probe && !out.empty() )
            connector.listener.Send( tunnel.local, &out[0], out.size() );
        break;

    case rclva::ClientSession::Event_Result:
        if ( tunnel.session->Established() )
        {
            tunnel.up = true;
            plat::Line( "client     connected" );
            while ( !tunnel.waiting.empty() )
            {
                Bytes sealed;
                Bytes const & game = tunnel.waiting.front();
                if ( tunnel.session->Seal( &game[0], game.size(), sealed ) )
                    tunnel.remote.Send( connector.server, &sealed[0], sealed.size() );
                tunnel.waiting.pop_front();
            }
        }
        else
        {
            std::string const why = rclva::Printable( tunnel.session->GetResult().reason, 120 );
            plat::Line( "refused    " + why );
            BringDown( tunnel, why.empty() ? std::string( "refused" ) : why, now );
            // the authority may know more by now (a renewed certificate, or that it was withdrawn)
            connector.agent.Ask( false );
        }
        break;

    case rclva::ClientSession::Event_Server:
        switch ( tunnel.session->GetState() )
        {
        case rclva::ClientSession::State_Proof:
            break;      // verified; message 3 goes out with the next tick
        case rclva::ClientSession::State_NoCertificate:
            if ( &tunnel == connector.probe )
            {
                SayServer( connector, "server     " + tunnel.session->Server().Identity() +
                                      ( tunnel.session->ServerRequired() ? " verified, required" : " verified" ) );
                connector.probeAgain = now + 120;
            }
            BringDown( tunnel, NotVerifiedText( connector ), now );
            break;
        default:
            BringDown( tunnel, "could not start", now );
            break;
        }
        break;

    case rclva::ClientSession::Event_Closed:
        plat::Line( "client     closed by the server" );
        BringDown( tunnel, "closed by the server", now );
        break;

    case rclva::ClientSession::Event_Refusal:
        // anyone can send one of these: it is passed on and changes nothing
        tunnel.why = "server says: " + rclva::Printable( tunnel.session->Refusal().reason, 100 );
        break;

    default:
        break;
    }
}

// A sender that is not served is told so when it asks to join, in the game's
// own words, and not too often; nothing else is said to it.
void Refuse( Connector & connector, plat::Address const & to, int descriptor, std::string const & why, double now )
{
    if ( ( descriptor != Stock_Login && descriptor != Stock_LoginOld ) || now - connector.lastForeignDeny < 0.2 )
        return;
    connector.lastForeignDeny = now;
    Bytes const deny = StockDeny( why );
    connector.listener.Send( to, &deny[0], deny.size() );
}

// what the local game client sent
void FromClient( Connector & connector, plat::Address const & from, const unsigned char * data, size_t len, double now )
{
    int const descriptor = StockDescriptor( data, len );

    // only the game client this connector serves
    unsigned long pid = 0;
    if ( !Ours( connector, from, now, pid ) )
    {
        Refuse( connector, from, descriptor, "this connector serves another program", now );
        return;
    }

    // Questions about the server go to it as they are and need no session: a
    // gate answers them for anyone, so the server shows in the client's list.
    if ( descriptor == Stock_SmallRequest || descriptor == Stock_BigRequest )
    {
        connector.info.Send( connector.server, data, len );
        connector.askers.push_back( std::make_pair( from, now ) );
        if ( connector.askers.size() > 32 )
            connector.askers.erase( connector.askers.begin() );
        return;
    }

    if ( connector.tunnels.find( from ) == connector.tunnels.end() )
    {
        // One game client at a time. A new socket of the same program takes
        // the place of its old one (the game opens a new socket for every
        // join); another program waits until this one has gone.
        for ( std::map< plat::Address, Tunnel * >::iterator i = connector.tunnels.begin(); i != connector.tunnels.end(); )
        {
            if ( i->second->owner != pid )
            {
                Refuse( connector, from, descriptor, "this connector is in use", now );
                return;
            }
            if ( i->second->up )
                SendClose( *i->second, connector.server );
            delete i->second;
            connector.tunnels.erase( i++ );
        }
        Tunnel * const fresh = new Tunnel;
        fresh->local = from;
        fresh->owner = pid;
        connector.tunnels[from] = fresh;
        Begin( connector, *fresh, true, now );
    }
    Tunnel & tunnel = *connector.tunnels[from];
    tunnel.lastLocal = now;

    if ( tunnel.up && tunnel.session )
    {
        Bytes sealed;
        if ( tunnel.session->Seal( data, len, sealed ) )
            tunnel.remote.Send( connector.server, &sealed[0], sealed.size() );
        return;
    }

    if ( tunnel.down )
    {
        // tell the game client why, the way a server would, when it asks to join
        if ( ( descriptor == Stock_Login || descriptor == Stock_LoginOld ) && now - tunnel.lastDeny > 0.2 )
        {
            Bytes const deny = StockDeny( tunnel.why );
            connector.listener.Send( from, &deny[0], deny.size() );
            tunnel.lastDeny = now;
        }
        // and try again: at once when something about this device has changed, else after a while
        if ( Standing( *connector.agent.Get() ) != tunnel.standing || now - tunnel.downSince > 3 )
            Begin( connector, tunnel, true, now );
        return;
    }

    // the handshake is under way: keep the last few datagrams for when it is done
    tunnel.waiting.push_back( Bytes( data, data + len ) );
    if ( tunnel.waiting.size() > 12 )
        tunnel.waiting.pop_front();
}

// timers of one tunnel; false when it is to be forgotten
bool Tick( Connector & connector, Tunnel & tunnel, double now )
{
    if ( tunnel.session && !tunnel.down )
    {
        // message 1, then message 3, every 250 ms until answered
        Bytes const * const pending = tunnel.session->Pending();
        if ( pending )
        {
            if ( now - tunnel.started > 8 )
            {
                // Time is up. Something that answered and was not a verified
                // server is only now called that: until here the real server
                // could still have answered (a forged answer costs an
                // attacker nothing, and must not be able to stop a join).
                rclva::DocResult const fault = tunnel.session->ServerFault();
                tunnel.session->TimedOut();
                bool const unverified = tunnel.session->GetState() == rclva::ClientSession::State_Unverified;
                std::string why = unverified ? FaultText( fault ) : std::string( "no answer from the server" );
                if ( !unverified && tunnel.why.compare( 0, 12, "server says:" ) == 0 )
                    why = tunnel.why;
                if ( unverified )
                    SayServer( connector, "server     " + why.substr( 7 ) );
                else if ( &tunnel == connector.probe )
                    SayServer( connector, "server     no answer" );
                if ( &tunnel == connector.probe )
                    connector.probeAgain = now + ( unverified ? 30 : 10 );
                BringDown( tunnel, why, now );
            }
            else if ( now - tunnel.lastSent >= 0.25 )
            {
                tunnel.remote.Send( connector.server, &(*pending)[0], pending->size() );
                tunnel.session->Transmitted();
                tunnel.lastSent = now;
            }
        }
        else if ( tunnel.up && now - tunnel.lastRemote > 30 && now - tunnel.lastLocal < 5 )
        {
            // the game client still talks and the server has gone quiet
            plat::Line( "client     server stopped answering" );
            BringDown( tunnel, "server stopped answering", now );
        }
    }

    // a game client that has gone away
    if ( &tunnel != connector.probe && now - tunnel.lastLocal > 45 )
    {
        if ( tunnel.up )
        {
            SendClose( tunnel, connector.server );
            plat::Line( "client     gone" );
        }
        return false;
    }
    return true;
}

// A code as the authority makes them: letters, digits and a dash, nothing a
// URL or a shell could read as anything else.
bool CodeIsPlain( std::string const & code )
{
    if ( code.empty() || code.size() > 16 )
        return false;
    for ( size_t i = 0; i < code.size(); ++i )
    {
        char const c = code[i];
        if ( !( ( c >= 'A' && c <= 'Z' ) || ( c >= 'a' && c <= 'z' ) || ( c >= '0' && c <= '9' ) || c == '-' ) )
            return false;
    }
    return true;
}

// The page a player confirms this device on: https (or http to this
// computer, for tests), a host and a path of plain characters, no query,
// no fragment, nothing to escape.
bool LinkUrlAllowed( std::string const & url )
{
    if ( url.size() > 200 || !st_HttpUrlAllowed( url ) )
        return false;
    for ( size_t i = 0; i < url.size(); ++i )
    {
        char const c = url[i];
        if ( !( ( c >= 'A' && c <= 'Z' ) || ( c >= 'a' && c <= 'z' ) || ( c >= '0' && c <= '9' ) ||
                c == ':' || c == '/' || c == '.' || c == '-' || c == '_' || c == '~' ) )
            return false;
    }
    return true;
}

std::string StateLine( rclva::Agent::State const & state );

// Waiting to be verified, and there is a page for it: open it once per
// code, with the code behind '#', which a browser keeps to itself (it is
// not sent to the site's server or written to its log). The player
// confirms there with one click; nothing is typed.
void OpenLinkOnce( Options const & options, rclva::Agent::State const & state, std::string & linkedCode )
{
    if ( options.linkUrl.empty() || state.stage != rclva::Agent::Stage_Pending || state.code == linkedCode || !CodeIsPlain( state.code ) )
        return;
    linkedCode = state.code;
    std::string const url = options.linkUrl + "#code=" + state.code;
    bool const opened = !plat::EnvSet( "RCLVA_NO_BROWSER" ) && plat::OpenUrl( url );
    plat::Line( std::string( opened ? "browser    opened " : "browser    not opened " ) + url );
}

// Before the game is started: a device that is not verified yet opens the
// page and waits for the player's click there, so that the game opens on
// the server and never on a refusal. It does not wait for ever: after
// link-wait seconds, or when there is nothing to wait for (withdrawn, the
// authority silent), the game starts and is told how things stand.
void AwaitVerification( Connector & connector, Options const & options, std::string & stateLine, std::string & linkedCode )
{
    double const begun = plat::Now();
    double patience = 8;        // for the authority's first word
    bool said = false;
    std::vector< plat::Udp * > none;
    while ( !plat::Interrupted() )
    {
        StatePtr const state = connector.agent.Get();
        std::string const line = StateLine( *state );
        if ( line != stateLine )
            plat::Line( stateLine = line );
        if ( state->stage == rclva::Agent::Stage_Verified || state->stage == rclva::Agent::Stage_Revoked ||
             state->stage == rclva::Agent::Stage_NoKey )
            return;
        if ( state->stage == rclva::Agent::Stage_Pending )
        {
            OpenLinkOnce( options, *state, linkedCode );
            patience = options.linkWait;
            if ( !said )
                plat::Line( "waiting    for the click in the browser before the game starts" );
            said = true;
        }
        if ( plat::Now() - begun > patience )
            return;
        plat::Wait( none, 200 );
    }
}

std::string StateLine( rclva::Agent::State const & state )
{
    switch ( state.stage )
    {
    case rclva::Agent::Stage_Starting:
        return "state      asking";
    case rclva::Agent::Stage_Pending:
        return "state      not verified - code " + state.code;
    case rclva::Agent::Stage_Verified:
        return "state      verified " + state.cert.Identity() + " until " + plat::Date( state.cert.notAfter );
    case rclva::Agent::Stage_Revoked:
        return "state      verification withdrawn";
    case rclva::Agent::Stage_NoKey:
        return "state      no device key";
    default:
        return state.reachable || state.asking ? "state      not verified" : "state      not verified - authority not reached";
    }
}

int Run( Options options )
{
    // --- what was asked for ---
    if ( options.dir.empty() )
        options.dir = plat::DataDir();
    if ( options.dir.empty() || !plat::MakeDir( options.dir ) )
    {
        plat::Line( "error      no folder for the device key" );
        return 2;
    }
    rclva::TrustList trust;
    if ( !rclva::ParseTrustList( options.authorities, trust ) || trust.empty() )
    {
        plat::Line( "error      authorities" );
        return 2;
    }
    if ( !options.authorityUrl.empty() && !st_HttpUrlAllowed( options.authorityUrl ) )
    {
        // https, or plain http to this computer only
        plat::Line( "error      authority-url" );
        return 2;
    }
    if ( !options.linkUrl.empty() && !LinkUrlAllowed( options.linkUrl ) )
    {
        // as authority-url, and nothing in it but a plain address: it is handed to the system to open
        plat::Line( "error      link-url" );
        return 2;
    }
    if ( !plat::CanNameOwners() )
    {
        // it serves only programs it can name the owner of, and here it cannot yet: said, not hidden
        plat::Line( "error      not for this system yet" );
        return 2;
    }
    Connector connector;
    if ( !plat::Resolve( options.server, 4534, connector.server ) )
    {
        plat::Line( "error      server" );
        return 2;
    }
    // The name claimed when asking to be verified is what the player chose
    // (--name), never anything of this computer's: no account name, no host
    // name, no path or file name goes to an authority or a server (C5).
    options.name = rclva::Printable( options.name, 32 );
    if ( options.name.empty() )
        options.name = "player";

    // the build that is reported: the program this connector starts or was
    // told of, else itself. Its fingerprint says which program; its name on
    // this computer is nobody's business.
    std::string const & program = options.client.empty() ? options.buildOf : options.client;
    connector.version = sn_version;

    // --- this device: its key, its files, its standing with the authority ---
    rclva::Agent::Options agent;
    agent.role = rclva::Agent::Role_Client;
    agent.dir = options.dir;
    agent.authorities = options.authorities;
    agent.url = options.authorityUrl;
    agent.name = options.name;
    agent.version = connector.version;
    agent.buildOf = program;
    agent.needBuild = true;
    agent.enrolUnasked = true;     // this program is run in order to be verified
    agent.http = &st_HttpRequest;
    st_HttpsInit();
    connector.agent.Configure( agent );

    plat::Line( sn_version );
    StatePtr state = connector.agent.Get();
    for ( double const until = plat::Now() + 20; plat::Now() < until && !plat::Interrupted(); state = connector.agent.Get() )
    {
        if ( ( state->key && state->buildReady ) || state->stage == rclva::Agent::Stage_NoKey )
            break;
        std::vector< plat::Udp * > none;
        plat::Wait( none, 20 );
    }
    if ( !state->key )
    {
        plat::Line( "error      device key" );
        return 2;
    }
    if ( !state->buildReady )
    {
        plat::Line( program.empty() ? "error      build" : "error      client" );
        return 2;
    }
    plat::Line( "device     " + state->fingerprint );
    plat::Line( "build      " + rclva::HexEncode( state->build, rclva::HashLen ) );

    // --- the local end ---
    connector.listenPort = options.listen > 0 ? options.listen : connector.server.port;
    if ( !connector.listener.Open( 0x7F000001u, static_cast< uint16_t >( connector.listenPort ) ) || !connector.info.Open( 0, 0 ) )
    {
        plat::Line( "error      listen" );
        return 2;
    }
    {
        std::ostringstream line;
        line << "listen     127.0.0.1:" << connector.listenPort;
        plat::Line( line.str() );
    }

    std::string stateLine;
    std::string linkedCode;     // the code the browser was last opened for
    connector.linked = !options.linkUrl.empty();
    if ( connector.linked && !options.client.empty() && options.linkWait > 0 )
        AwaitVerification( connector, options, stateLine, linkedCode );

    plat::Process & client = connector.child;
    connector.onlyChild = !options.client.empty();
    if ( !options.client.empty() && !plat::Interrupted() )
    {
        std::ostringstream port, address;
        port << connector.listenPort;
        address << "127.0.0.1:" << connector.listenPort;
        std::vector< std::string > arguments;
        for ( size_t i = 0; i < options.clientArgs.size(); ++i )
            arguments.push_back( Replaced( Replaced( options.clientArgs[i], "{port}", port.str() ), "{address}", address.str() ) );
        if ( !plat::Launch( options.client, arguments, client ) )
            plat::Line( "error      client" );
    }

    // --- the loop ---
    std::vector< unsigned char > buffer( rclva::MaxDatagram + 64 );
    double const begun = plat::Now();
    bool const clientStarted = client.handle != 0;
    while ( !plat::Interrupted() )
    {
        double const now = plat::Now();
        if ( options.runSeconds > 0 && now - begun > options.runSeconds )
            break;
        if ( clientStarted && !plat::Running( client ) )
            break;      // the game it started has ended

        // say what has changed
        state = connector.agent.Get();
        std::string const line = StateLine( *state );
        if ( line != stateLine )
            plat::Line( stateLine = line );

        OpenLinkOnce( options, *state, linkedCode );
        std::vector< std::string > const log = connector.agent.TakeLog();
        if ( options.verbose )
            for ( size_t i = 0; i < log.size(); ++i )
                plat::Line( log[i] );

        // a look at the server now and then while nobody plays: who it is, whether it answers
        if ( !connector.probe && now >= connector.probeAgain && connector.tunnels.empty() )
        {
            connector.probe = new Tunnel;
            connector.probeAgain = now + 120;
            Begin( connector, *connector.probe, false, now );
        }

        std::vector< plat::Udp * > sockets;
        sockets.push_back( &connector.listener );
        sockets.push_back( &connector.info );
        if ( connector.probe )
            sockets.push_back( &connector.probe->remote );
        for ( std::map< plat::Address, Tunnel * >::iterator i = connector.tunnels.begin(); i != connector.tunnels.end(); ++i )
            sockets.push_back( &i->second->remote );
        plat::Wait( sockets, 20 );

        plat::Address from;
        int got;
        double const then = plat::Now();

        // from the game client: only ever this computer
        for ( int n = 0; n < 256 && ( got = connector.listener.Receive( from, &buffer[0], rclva::MaxDatagram ) ) >= 0; ++n )
            if ( from.Loopback() && got >= 2 )
                FromClient( connector, from, &buffer[0], static_cast< size_t >( got ), then );

        // answers to plain questions about the server: back to who asked lately
        for ( int n = 0; n < 64 && ( got = connector.info.Receive( from, &buffer[0], rclva::MaxDatagram ) ) >= 0; ++n )
        {
            if ( from != connector.server || got < 10 )
                continue;
            int const descriptor = StockDescriptor( &buffer[0], static_cast< size_t >( got ) );
            if ( descriptor != Stock_BigServer && descriptor != Stock_SmallServer )
                continue;
            // the port in the answer is the one the game client asked: ours
            buffer[6] = static_cast< unsigned char >( connector.listenPort >> 8 );
            buffer[7] = static_cast< unsigned char >( connector.listenPort );
            buffer[8] = buffer[9] = 0;
            std::vector< plat::Address > sent;
            for ( size_t a = 0; a < connector.askers.size(); ++a )
            {
                plat::Address const & asker = connector.askers[a].first;
                bool already = false;
                for ( size_t s = 0; s < sent.size(); ++s )
                    already = already || sent[s] == asker;
                if ( !already && then - connector.askers[a].second < 5 )
                {
                    connector.listener.Send( asker, &buffer[0], static_cast< size_t >( got ) );
                    sent.push_back( asker );
                }
            }
            connector.askers.clear();
        }

        // from the server, on each tunnel's own socket; nothing from anyone else
        if ( connector.probe )
        {
            for ( int n = 0; n < 16 && connector.probe->session &&
                             ( got = connector.probe->remote.Receive( from, &buffer[0], rclva::MaxDatagram ) ) >= 0; ++n )
                if ( from == connector.server )
                    FromServer( connector, *connector.probe, &buffer[0], static_cast< size_t >( got ), then );
            if ( connector.probe->down || !Tick( connector, *connector.probe, then ) )
            {
                delete connector.probe;
                connector.probe = NULL;
            }
        }
        for ( std::map< plat::Address, Tunnel * >::iterator i = connector.tunnels.begin(); i != connector.tunnels.end(); )
        {
            Tunnel & tunnel = *i->second;
            for ( int n = 0; n < 256 && ( got = tunnel.remote.Receive( from, &buffer[0], rclva::MaxDatagram ) ) >= 0; ++n )
                if ( from == connector.server )
                    FromServer( connector, tunnel, &buffer[0], static_cast< size_t >( got ), then );
            if ( !Tick( connector, tunnel, then ) )
            {
                delete i->second;
                connector.tunnels.erase( i++ );
            }
            else
                ++i;
        }
    }

    // --- the end ---
    for ( std::map< plat::Address, Tunnel * >::iterator i = connector.tunnels.begin(); i != connector.tunnels.end(); ++i )
    {
        if ( i->second->up )
            SendClose( *i->second, connector.server );
        delete i->second;
    }
    delete connector.probe;
    connector.agent.Stop();
    plat::Forget( client );
    return 0;
}

} // namespace

int main( int argc, char ** argv )
{
    if ( !plat::Start() )
        return 2;
    Options options;
    ReadConfig( plat::ProgramDir() + "rclva-connect.cfg", options );
    if ( !ReadArguments( plat::Arguments( argc, argv ), options ) )
        return 2;
    if ( options.server.empty() || options.authorities.empty() )
    {
        Usage();
        return 2;
    }
    return Run( options );
}
