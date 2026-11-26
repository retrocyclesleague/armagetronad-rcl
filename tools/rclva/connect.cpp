// rclva-connect: the small program a player is handed (RCLVA_SPEC.md, 9.1).
//
// It holds this device's key, asks an authority to verify the device, shows
// the code to tell the admin, keeps the certificate fresh, and listens on
// 127.0.0.1. Whatever game client the player uses connects to that local
// address, and every datagram it sends travels to the server inside the
// protected RCLVA tunnel; the game client itself is not changed at all. It can
// also start the client and reports that program's SHA-256 as the build.
//
// Built from the engine-free core (src/network/nRclvaCore) and nothing else of
// the game: tools/rclva/build.sh. One exe, no DLL beside it.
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
// What it says is a few plain lines: the device's fingerprint, its state (and
// the code while it waits to be verified), the server, the local address.

#include "nRclvaCore.h"
#include "platform.h"
#include "tHttps.h"
#include "tJson.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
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
    int listen;
    std::string dir;
    std::string name;
    std::string client;
    std::vector< std::string > clientArgs;
    std::string buildOf;
    double runSeconds;      // for tests: end by itself after this long; 0: never

    Options(): listen( 0 ), runSeconds( 0 ){}
};

bool SetOption( Options & options, std::string const & key, std::string const & value )
{
    if ( key == "server" )
        options.server = value;
    else if ( key == "authorities" )
        options.authorities = value;
    else if ( key == "authority-url" )
        options.authorityUrl = value;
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

bool ReadArguments( std::vector< std::string > const & arguments, Options & options )
{
    for ( size_t i = 0; i < arguments.size(); ++i )
    {
        std::string const & arg = arguments[i];
        if ( arg.compare( 0, 2, "--" ) != 0 || i + 1 >= arguments.size() ||
             !SetOption( options, arg.substr( 2 ), arguments[i + 1] ) )
        {
            plat::Line( "usage: rclva-connect --server <host:port> --authorities <name=key,...> --authority-url <url>" );
            plat::Line( "       [--listen <port>] [--dir <folder>] [--name <login>]" );
            plat::Line( "       [--client <program> [--client-arg <argument>]...] [--build-of <program>]" );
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

std::string Join( std::string const & folder, std::string const & file )
{
    if ( folder.empty() )
        return file;
    char const last = folder[ folder.size() - 1 ];
    return ( last == '/' || last == '\\' ) ? folder + file : folder + "/" + file;
}

// ---------------------------------------------------------------------------
// the game's own datagrams, as far as they have to be known here
// (STOCK_PROTOCOL_NOTES.md): big-endian 16-bit words; a datagram is messages
// (id, message number, length, data) and then the sender's slot.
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
// what the authority thread and the main loop share
// ---------------------------------------------------------------------------

enum Stage
{
    Stage_Asking,       // nothing known yet
    Stage_NotVerified,  // the authority does not know this device, or cannot be reached
    Stage_Pending,      // asked; an admin has to approve the code
    Stage_Verified,     // holds a certificate
    Stage_Revoked
};

struct Shared
{
    std::mutex mutex;
    bool quit;
    bool askNow;

    Stage stage;
    std::string code;
    rclva::SignedDoc cert;
    rclva::Certificate certInfo;
    rclva::TrustState trust;        // the trust list, and the policies read so far
    bool reachable;
    int generation;                 // goes up whenever any of the above changes

    Shared(): quit( false ), askNow( false ), stage( Stage_Asking ), reachable( false ), generation( 0 ){}
};

struct Device
{
    Options options;
    rclva::KeyPair key;
    std::string fingerprint;
    unsigned char build[rclva::HashLen];
    std::string version;
    std::string certPath;
    Shared shared;
};

std::string PolicyPath( Device const & device, std::string const & authority )
{
    return Join( device.options.dir, "rclva-policy." + authority + ".txt" );
}

std::string JsonText( std::string const & text )
{
    std::string out = "\"";
    for ( size_t i = 0; i < text.size(); ++i )
    {
        char const c = text[i];
        if ( c == '"' || c == '\\' )
            out += '\\';
        out += c;
    }
    return out + "\"";
}

// A certificate as text: is it this device's, from someone trusted, and in its time?
bool TakeCertificate( Device & device, std::string const & text, bool save )
{
    rclva::SignedDoc doc;
    rclva::Certificate cert;
    rclva::TrustList trust;
    {
        std::lock_guard< std::mutex > lock( device.shared.mutex );
        trust = device.shared.trust.trust;
    }
    if ( !rclva::SignedDocFromText( text, doc, rclva::MaxDocBody ) ||
         rclva::ReadCertificate( doc, trust, cert ) != rclva::Doc_Ok ||
         rclva::CheckCertificate( cert, rclva::Cert_Client, plat::UnixTime(), NULL, device.key.pub ) != rclva::Doc_Ok )
        return false;

    std::lock_guard< std::mutex > lock( device.shared.mutex );
    bool const changed = device.shared.stage != Stage_Verified || device.shared.cert.body != doc.body;
    if ( changed )
    {
        device.shared.cert = doc;
        device.shared.certInfo = cert;
        device.shared.stage = Stage_Verified;
        device.shared.code.clear();
        ++device.shared.generation;
        if ( save )
            rclva::WriteTextFile( device.certPath, rclva::SignedDocToText( doc ) + "\n" );
    }
    return true;
}

// A policy as text: kept if it is a trusted authority's and not older than the one held.
bool TakePolicy( Device & device, std::string const & text, bool save )
{
    rclva::SignedDoc doc;
    rclva::Policy policy;
    std::lock_guard< std::mutex > lock( device.shared.mutex );
    if ( !rclva::SignedDocFromText( text, doc, rclva::MaxPolicyBody ) ||
         rclva::ReadPolicy( doc, device.shared.trust.trust, policy ) != rclva::Doc_Ok )
        return false;
    rclva::Policy const * const held = device.shared.trust.PolicyOf( policy.authority );
    bool const newer = !held || policy.seq > held->seq;
    // not from the future; one that has run out is still kept for its revoked list
    if ( rclva::CheckPolicy( policy, plat::UnixTime(), 0 ) == rclva::Doc_NotYetValid ||
         device.shared.trust.Keep( policy ) != rclva::Doc_Ok )
        return false;
    if ( newer )
    {
        ++device.shared.generation;
        if ( save )
            rclva::WriteTextFile( PolicyPath( device, policy.authority ), rclva::SignedDocToText( doc ) + "\n" );
    }
    return true;
}

void SetStage( Device & device, Stage stage, std::string const & code )
{
    std::lock_guard< std::mutex > lock( device.shared.mutex );
    if ( device.shared.stage == stage && device.shared.code == code )
        return;
    device.shared.stage = stage;
    device.shared.code = code;
    if ( stage != Stage_Verified )
    {
        device.shared.cert = rclva::SignedDoc();
        device.shared.certInfo = rclva::Certificate();
    }
    ++device.shared.generation;
}

void SetReachable( Device & device, bool reachable )
{
    std::lock_guard< std::mutex > lock( device.shared.mutex );
    if ( device.shared.reachable != reachable )
    {
        device.shared.reachable = reachable;
        ++device.shared.generation;
    }
}

// one answer of the authority about this device; false when there was none
bool HandleAnswer( Device & device, int status, std::string const & body, bool & unknown )
{
    unknown = false;
    tJson answer;
    if ( status != 200 || !tJson::Parse( body, answer ) )
        return false;
    std::string const state = answer["status"].Str();
    if ( state == "active" || state == "pending" || state == "revoked" || state == "unknown" )
        SetReachable( device, true );
    if ( state == "active" )
    {
        // a certificate that does not hold is as good as none: say nothing new
        if ( !answer["cert"].IsNull() )
            TakeCertificate( device, answer["cert"].Str(), true );
    }
    else if ( state == "pending" )
        SetStage( device, Stage_Pending, rclva::Printable( answer["code"].Str(), 16 ) );
    else if ( state == "revoked" )
    {
        SetStage( device, Stage_Revoked, std::string() );
        plat::RemoveFile( device.certPath );
    }
    else if ( state == "unknown" )
    {
        unknown = true;
        SetStage( device, Stage_NotVerified, std::string() );
    }
    else
        return false;
    return true;
}

// The thread that talks to the authority: asks for this device's certificate,
// enrols when the authority does not know it, fetches the policy. HTTP waits
// here and nowhere else.
void AuthorityThread( Device * device )
{
    std::string const & url = device->options.authorityUrl;
    std::string const keyQuery = rclva::Base64UrlEncode( device->key.pub, rclva::KeyLen );
    double next = 0;
    for ( ;; )
    {
        {
            std::lock_guard< std::mutex > lock( device->shared.mutex );
            if ( device->shared.quit )
                return;
            if ( device->shared.askNow )
            {
                device->shared.askNow = false;
                next = 0;
            }
        }
        if ( plat::Now() < next || url.empty() )
        {
            std::this_thread::sleep_for( std::chrono::milliseconds( 100 ) );
            continue;
        }

        std::string body;
        bool unknown = false;
        int status = st_HttpRequest( "GET", url, "/rclva/v1/cert?key=" + keyQuery, std::string(), std::string(),
                                     body, 16384, 6 );
        bool answered = HandleAnswer( *device, status, body, unknown );
        if ( answered && unknown )
        {
            // not known there: ask to be verified. Only public things are sent.
            std::string const request =
                std::string( "{\"kind\":\"client\",\"key\":" ) + JsonText( rclva::Base64Encode( device->key.pub, rclva::KeyLen ) ) +
                ",\"build\":" + JsonText( rclva::HexEncode( device->build, rclva::HashLen ) ) +
                ",\"version\":" + JsonText( device->version ) +
                ",\"platform\":" + JsonText( rclva::PlatformString() ) +
                ",\"name\":" + JsonText( device->options.name ) + "}";
            status = st_HttpRequest( "POST", url, "/rclva/v1/enrol", "application/json", request, body, 16384, 6 );
            answered = HandleAnswer( *device, status, body, unknown );
        }
        SetReachable( *device, answered );

        if ( answered )
        {
            status = st_HttpRequest( "GET", url, "/rclva/v1/policy", std::string(), std::string(), body,
                                     rclva::MaxPolicyBody * 2, 6 );
            if ( status == 200 )
                TakePolicy( *device, body, true );
        }

        Stage stage;
        int64_t left = 0;
        {
            std::lock_guard< std::mutex > lock( device->shared.mutex );
            stage = device->shared.stage;
            left = device->shared.certInfo.notAfter - plat::UnixTime();
        }
        // While waiting for the admin ask often; with a certificate now and
        // then (it is renewed there), and often again when it is about to run out.
        double wait = 20;
        if ( !answered )
            wait = 15;
        else if ( stage == Stage_Pending )
            wait = 4;
        else if ( stage == Stage_Verified )
            wait = left < 3600 ? 30 : 300;
        next = plat::Now() + wait;
    }
}

// ---------------------------------------------------------------------------
// tunnels: one per local game client (its address and port)
// ---------------------------------------------------------------------------

struct Tunnel
{
    plat::Address local;
    plat::Udp remote;
    rclva::ClientSession * session;
    bool up;
    bool down;
    std::string why;            // what to tell the game client while down
    double started, lastSent, lastLocal, lastRemote, downSince, lastDeny;
    int generation;             // of the device's state it was made with
    std::deque< Bytes > waiting;

    Tunnel(): session( NULL ), up( false ), down( false ), started( 0 ), lastSent( 0 ), lastLocal( 0 ),
              lastRemote( 0 ), downSince( 0 ), lastDeny( 0 ), generation( -1 ){}
    ~Tunnel(){ delete session; }

private:
    Tunnel( Tunnel const & );
    Tunnel & operator=( Tunnel const & );
};

struct Connector
{
    Device * device;
    plat::Address server;
    plat::Udp listener;
    plat::Udp info;                 // plain server-info questions go out here
    std::map< plat::Address, Tunnel * > tunnels;
    std::vector< std::pair< plat::Address, double > > askers;   // who asked for server info, and when
    Tunnel * probe;                 // the look at the server made at the start
    double probeAgain;
    std::string serverLine;
    int listenPort;
};

rclva::ClientSession * NewSession( Device & device, bool withCertificate, int & generation )
{
    rclva::ClientSession::Setup setup;
    setup.key = device.key;
    memcpy( setup.build, device.build, rclva::HashLen );
    setup.version = device.version;
    setup.platform = rclva::PlatformString();
    {
        std::lock_guard< std::mutex > lock( device.shared.mutex );
        setup.trust = device.shared.trust;
        if ( withCertificate && device.shared.stage == Stage_Verified )
            setup.cert = device.shared.cert;
        generation = device.shared.generation;
    }
    rclva::ClientSession * const session = new rclva::ClientSession( setup );
    if ( !session->Start() )
    {
        delete session;
        return NULL;
    }
    return session;
}

std::string NotVerifiedText( Device & device )
{
    std::lock_guard< std::mutex > lock( device.shared.mutex );
    switch ( device.shared.stage )
    {
    case Stage_Pending:
        return "not verified - code " + device.shared.code;
    case Stage_Revoked:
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
    tunnel.session = NewSession( *connector.device, withCertificate, tunnel.generation );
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
            std::lock_guard< std::mutex > lock( connector.device->shared.mutex );
            connector.device->shared.askNow = true;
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
                std::string const line = "server     " + tunnel.session->Server().Identity() +
                                         ( tunnel.session->ServerRequired() ? " verified, required" : " verified" );
                if ( line != connector.serverLine )
                    plat::Line( connector.serverLine = line );
                connector.probeAgain = now + 120;
            }
            BringDown( tunnel, NotVerifiedText( *connector.device ), now );
            break;
        case rclva::ClientSession::State_Unverified:
        {
            std::string const why = FaultText( tunnel.session->ServerFault() );
            std::string const line = "server     " + why.substr( 7 );
            if ( line != connector.serverLine )
                plat::Line( connector.serverLine = line );
            if ( &tunnel == connector.probe )
                connector.probeAgain = now + 30;
            BringDown( tunnel, why, now );
            break;
        }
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

// what the local game client sent
void FromClient( Connector & connector, plat::Address const & from, const unsigned char * data, size_t len, double now )
{
    int const descriptor = StockDescriptor( data, len );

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

    Tunnel * & slot = connector.tunnels[from];
    if ( !slot )
    {
        if ( connector.tunnels.size() > 16 )
        {
            connector.tunnels.erase( from );
            return;
        }
        slot = new Tunnel;
        slot->local = from;
        Begin( connector, *slot, true, now );
    }
    Tunnel & tunnel = *slot;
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
        int generation;
        {
            std::lock_guard< std::mutex > lock( connector.device->shared.mutex );
            generation = connector.device->shared.generation;
        }
        if ( generation != tunnel.generation || now - tunnel.downSince > 3 )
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
                if ( &tunnel == connector.probe )
                {
                    std::string const line = "server     no answer";
                    if ( line != connector.serverLine )
                        plat::Line( connector.serverLine = line );
                    connector.probeAgain = now + 10;
                }
                BringDown( tunnel, tunnel.why.compare( 0, 12, "server says:" ) == 0 ? tunnel.why : std::string( "no answer from the server" ), now );
            }
            else if ( now - tunnel.lastSent >= 0.25 )
            {
                tunnel.remote.Send( connector.server, &(*pending)[0], pending->size() );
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

std::string StateLine( Device & device )
{
    std::lock_guard< std::mutex > lock( device.shared.mutex );
    switch ( device.shared.stage )
    {
    case Stage_Asking:
        return "state      asking";
    case Stage_Pending:
        return "state      not verified - code " + device.shared.code;
    case Stage_Verified:
        return "state      verified " + device.shared.certInfo.Identity() + " until " +
               plat::Date( device.shared.certInfo.notAfter );
    case Stage_Revoked:
        return "state      verification withdrawn";
    default:
        return device.shared.reachable ? "state      not verified" : "state      not verified - authority not reached";
    }
}

int Run( Options const & options )
{
    Device device;
    device.options = options;

    // --- this device ---
    if ( device.options.dir.empty() )
        device.options.dir = plat::DataDir();
    if ( device.options.dir.empty() || !plat::MakeDir( device.options.dir ) )
    {
        plat::Line( "error      no folder for the device key" );
        return 2;
    }
    if ( !rclva::ParseTrustList( device.options.authorities, device.shared.trust.trust ) ||
         device.shared.trust.trust.empty() )
    {
        plat::Line( "error      authorities" );
        return 2;
    }
    if ( !device.options.authorityUrl.empty() && !st_HttpUrlAllowed( device.options.authorityUrl ) )
    {
        // https, or plain http to this computer only
        plat::Line( "error      authority-url" );
        return 2;
    }
    Connector connector;
    connector.device = &device;
    connector.probe = NULL;
    connector.probeAgain = 0;
    if ( !plat::Resolve( device.options.server, 4534, connector.server ) )
    {
        plat::Line( "error      server" );
        return 2;
    }

    bool created = false;
    if ( rclva::LoadOrCreateKeyFile( Join( device.options.dir, "rclva-device.key" ), std::string(), device.key, created ) != rclva::KeyFile_Ok )
    {
        plat::Line( "error      device key" );
        return 2;
    }
    device.fingerprint = rclva::DeviceFingerprint( device.key.pub );
    device.certPath = Join( device.options.dir, "rclva-device.cert" );
    if ( device.options.name.empty() )
        device.options.name = plat::UserName();
    device.options.name = rclva::Printable( device.options.name, 32 );
    if ( device.options.name.empty() )
        device.options.name = "player";

    // the build that is reported: the program this connector starts, else itself
    device.version = sn_version;
    std::string const & program = device.options.client.empty() ? device.options.buildOf : device.options.client;
    bool hashed;
    if ( !program.empty() )
    {
        hashed = rclva::HashFile( program, device.build );
        std::string::size_type const slash = program.find_last_of( "/\\" );
        std::string const file = rclva::Printable( program.substr( slash == std::string::npos ? 0 : slash + 1 ), 40 );
        device.version += " " + file;
    }
    else
        hashed = rclva::BuildFingerprint( device.build );
    if ( !hashed )
    {
        plat::Line( program.empty() ? "error      build" : "error      client" );
        return 2;
    }

    plat::Line( sn_version );
    plat::Line( "device     " + device.fingerprint );
    plat::Line( "build      " + rclva::HexEncode( device.build, rclva::HashLen ) );

    // what was kept from last time
    {
        std::string text;
        if ( rclva::ReadTextFile( device.certPath, text, 8192 ) )
            TakeCertificate( device, text, false );
        for ( size_t i = 0; i < device.shared.trust.trust.size(); ++i )
            if ( rclva::ReadTextFile( PolicyPath( device, device.shared.trust.trust[i].name ), text, rclva::MaxPolicyBody * 2 ) )
                TakePolicy( device, text, false );
    }

    // --- the local end ---
    connector.listenPort = device.options.listen > 0 ? device.options.listen : connector.server.port;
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

    st_HttpsInit();
    std::thread authority( &AuthorityThread, &device );

    plat::Process client;
    if ( !device.options.client.empty() )
    {
        std::ostringstream port, address;
        port << connector.listenPort;
        address << "127.0.0.1:" << connector.listenPort;
        std::vector< std::string > arguments;
        for ( size_t i = 0; i < device.options.clientArgs.size(); ++i )
            arguments.push_back( Replaced( Replaced( device.options.clientArgs[i], "{port}", port.str() ), "{address}", address.str() ) );
        if ( !plat::Launch( device.options.client, arguments, client ) )
            plat::Line( "error      client" );
    }

    // --- the loop ---
    std::string stateLine;
    std::vector< unsigned char > buffer( rclva::MaxDatagram + 64 );
    double const begun = plat::Now();
    int lastGeneration = -1;
    bool clientSeen = client.handle != 0;
    while ( !plat::Interrupted() )
    {
        double const now = plat::Now();
        if ( device.options.runSeconds > 0 && now - begun > device.options.runSeconds )
            break;
        if ( clientSeen && !plat::Running( client ) )
            break;      // the game it started has ended

        // say what has changed
        int generation;
        {
            std::lock_guard< std::mutex > lock( device.shared.mutex );
            generation = device.shared.generation;
        }
        if ( generation != lastGeneration )
        {
            lastGeneration = generation;
            std::string const line = StateLine( device );
            if ( line != stateLine )
                plat::Line( stateLine = line );
        }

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
    {
        std::lock_guard< std::mutex > lock( device.shared.mutex );
        device.shared.quit = true;
    }
    authority.join();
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
        plat::Line( "usage: rclva-connect --server <host:port> --authorities <name=key,...> --authority-url <url>" );
        return 2;
    }
    return Run( options );
}
