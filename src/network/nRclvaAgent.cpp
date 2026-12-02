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

// RCLVA: the thread that waits. See nRclvaAgent.h. No engine header is
// included here, and none may be.

#include "nRclvaAgent.h"
#include "tJson.h"

#include <stdio.h>
#include <string.h>
#include <time.h>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>

namespace rclva
{

namespace
{
double Clock()
{
    return std::chrono::duration< double >( std::chrono::steady_clock::now().time_since_epoch() ).count();
}

int64_t UnixTime()
{
    return static_cast< int64_t >( time( NULL ) );
}

std::string Join( std::string const & folder, std::string const & file )
{
    if ( folder.empty() )
        return file;
    char const last = folder[ folder.size() - 1 ];
    return ( last == '/' || last == '\\' ) ? folder + file : folder + "/" + file;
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

std::string Number( uint64_t value )
{
    char text[32];
    snprintf( text, sizeof( text ), "%llu", static_cast< unsigned long long >( value ) );
    return text;
}

// what the authority last said about this device
enum Told
{
    Told_Nothing,
    Told_Unknown,
    Told_Pending,
    Told_Revoked
};
} // namespace

bool Agent::Options::operator==( Options const & other ) const
{
    return role == other.role && dir == other.dir && authorities == other.authorities && url == other.url &&
           name == other.name && version == other.version && buildOf == other.buildOf &&
           needBuild == other.needBuild && enrolUnasked == other.enrolUnasked && http == other.http;
}

Agent::State::State()
    : generation( 0 ), trustOk( false ), stage( Stage_Starting ), reachable( false ), asking( false ),
      buildReady( false ), haveCert( false )
{
    memset( build, 0, sizeof( build ) );
}

class AgentWorker
{
public:
    AgentWorker()
        : running_( false ), quit_( false ), optionsGeneration_( 0 ), askNow_( false ), enrolNow_( false ),
          published_( new Agent::State ), takenGeneration_( 0 ), told_( Told_Nothing ), keyTried_( false ),
          buildTried_( false ), certEvaluated_( false ), everAnswered_( false ), askedAgain_( false ),
          nextKey_( 0 ), nextFiles_( 0 ), nextAsk_( 0 ), changed_( false )
    {
    }

    ~AgentWorker()
    {
        Stop();
    }

    void Configure( Agent::Options const & options )
    {
        std::lock_guard< std::mutex > lock( mutex_ );
        if ( optionsGeneration_ > 0 && options == options_ )
            return;
        options_ = options;
        ++optionsGeneration_;
        if ( !running_ )
        {
            running_ = true;
            quit_ = false;
            thread_ = std::thread( &AgentWorker::Run, this );
        }
        wake_.notify_all();
    }

    bool Configured() const
    {
        std::lock_guard< std::mutex > lock( mutex_ );
        return optionsGeneration_ > 0;
    }

    std::shared_ptr< const Agent::State > Get() const
    {
        std::lock_guard< std::mutex > lock( mutex_ );
        return published_;
    }

    void Ask( bool enrol )
    {
        std::lock_guard< std::mutex > lock( mutex_ );
        askNow_ = true;
        enrolNow_ = enrolNow_ || enrol;
        wake_.notify_all();
    }

    std::vector< std::string > TakeLog()
    {
        std::lock_guard< std::mutex > lock( mutex_ );
        std::vector< std::string > out;
        out.swap( log_ );
        return out;
    }

    void Stop()
    {
        {
            std::lock_guard< std::mutex > lock( mutex_ );
            if ( !running_ )
                return;
            quit_ = true;
            wake_.notify_all();
        }
        thread_.join();
        std::lock_guard< std::mutex > lock( mutex_ );
        running_ = false;
    }

private:
    // ---- shared, under mutex_ ----
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::thread thread_;
    bool running_;
    bool quit_;
    Agent::Options options_;
    int optionsGeneration_;
    bool askNow_, enrolNow_;
    std::shared_ptr< const Agent::State > published_;
    std::vector< std::string > log_;

    // ---- the thread's own ----
    Agent::Options current_;
    int takenGeneration_;
    Agent::State work_;
    Told told_;
    bool keyTried_, buildTried_, certEvaluated_;
    bool everAnswered_;     //!< the authority has answered about this device in this run
    bool askedAgain_;       //!< asked to be verified once more after finding it withdrawn
    std::string certText_;
    std::map< std::string, std::string > policyText_;
    double nextKey_, nextFiles_, nextAsk_;
    bool changed_;

    bool Quitting() const
    {
        std::lock_guard< std::mutex > lock( mutex_ );
        return quit_;
    }

    void Log( std::string const & line )
    {
        std::lock_guard< std::mutex > lock( mutex_ );
        if ( log_.size() < 200 )
            log_.push_back( "RCLVA: " + line );
    }

    void Publish()
    {
        ++work_.generation;
        std::shared_ptr< const Agent::State > const fresh( new Agent::State( work_ ) );
        std::lock_guard< std::mutex > lock( mutex_ );
        published_ = fresh;
        changed_ = false;
    }

    std::string CertPath() const
    {
        return Join( current_.dir, current_.role == Agent::Role_Server ? "rclva-server.cert" : "rclva-device.cert" );
    }

    std::string PolicyPath( std::string const & authority ) const
    {
        return Join( current_.dir, "rclva-policy." + authority + ".txt" );
    }

    void Reset()
    {
        int const generation = work_.generation;
        work_ = Agent::State();
        work_.generation = generation;
        told_ = Told_Nothing;
        keyTried_ = buildTried_ = certEvaluated_ = false;
        everAnswered_ = false;      // other settings: another authority, perhaps
        certText_.clear();
        policyText_.clear();
        nextKey_ = nextFiles_ = nextAsk_ = 0;
        work_.trustOk = ParseTrustList( current_.authorities, work_.trust.trust ) && !work_.trust.trust.empty();
        if ( !work_.trustOk && !current_.authorities.empty() )
            Log( "the list of trusted authorities cannot be read; nobody is trusted" );
        changed_ = true;
    }

    void LoadKey( double now )
    {
        if ( work_.key || now < nextKey_ )
            return;
        nextKey_ = now + 30;
        bool const server = current_.role == Agent::Role_Server;
        KeyPair pair;
        bool created = false;
        KeyFileResult const result = LoadOrCreateKeyFile(
            Join( current_.dir, server ? "rclva-server.key" : "rclva-device.key" ),
            server ? Join( current_.dir, "rclva-server.pub" ) : std::string(), pair, created );
        if ( result != KeyFile_Ok )
        {
            if ( !keyTried_ )
                Log( server ? "the server key could not be read or made" : "the device key could not be read or made" );
            keyTried_ = true;
            changed_ = true;
            return;
        }
        keyTried_ = true;
        work_.key.reset( new KeyPair( pair ) );
        work_.fingerprint = DeviceFingerprint( pair.pub );
        Log( std::string( created ? "new key made, fingerprint " : "key read, fingerprint " ) + work_.fingerprint );
        changed_ = true;
    }

    void LoadBuild()
    {
        if ( !current_.needBuild || buildTried_ )
            return;
        buildTried_ = true;
        work_.buildReady = current_.buildOf.empty() ? BuildFingerprint( work_.build )
                                                    : HashFile( current_.buildOf, work_.build );
        if ( !work_.buildReady )
            Log( "the build could not be read for its fingerprint" );
        changed_ = true;
    }

    // A certificate as text: is it this key's, of this role's kind, and a
    // trusted authority's? (Its time window is looked at when it is used.)
    bool TakeCert( std::string const & text, std::string & problem )
    {
        SignedDoc doc;
        Certificate cert;
        if ( !SignedDocFromText( text, doc, MaxDocBody ) )
        {
            problem = "not a certificate";
            return false;
        }
        DocResult const read = ReadCertificate( doc, work_.trust.trust, cert );
        if ( read != Doc_Ok )
        {
            problem = DocResultName( read );
            return false;
        }
        CertKind const kind = current_.role == Agent::Role_Server ? Cert_Server : Cert_Client;
        if ( cert.kind != kind )
        {
            problem = "wrong-kind";
            return false;
        }
        if ( !work_.key || !Same( cert.key, work_.key->pub, KeyLen ) )
        {
            problem = "key-mismatch";
            return false;
        }
        if ( !work_.haveCert || work_.certDoc.body != doc.body )
        {
            work_.haveCert = true;
            work_.certDoc = doc;
            work_.cert = cert;
            work_.certProblem.clear();
            Log( "certificate " + cert.serial + " of " + cert.Identity() + " taken" );
            changed_ = true;
        }
        return true;
    }

    // A policy as text: kept if it is a trusted authority's, the one the file
    // is named for (when it came from a file), and not older than the one held.
    bool TakePolicy( std::string const & text, std::string const & expectAuthority, std::string & authority )
    {
        SignedDoc doc;
        Policy policy;
        if ( !SignedDocFromText( text, doc, MaxPolicyBody ) )
        {
            Log( "a policy" + ( expectAuthority.empty() ? std::string() : " of " + expectAuthority ) + " cannot be read" );
            return false;
        }
        DocResult const read = ReadPolicy( doc, work_.trust.trust, policy );
        if ( read != Doc_Ok || ( !expectAuthority.empty() && policy.authority != expectAuthority ) )
        {
            Log( "a policy" + ( expectAuthority.empty() ? std::string() : " of " + expectAuthority ) + " is not taken: " +
                 ( read != Doc_Ok ? DocResultName( read ) : "it is another authority's" ) );
            return false;
        }
        authority = policy.authority;
        if ( CheckPolicy( policy, UnixTime(), 0 ) == Doc_NotYetValid )
        {
            Log( "the policy of " + policy.authority + " is from the future: check the clock" );
            return false;
        }
        Policy const * const held = work_.trust.PolicyOf( policy.authority );
        if ( held && policy.seq == held->seq )
            return true;
        if ( work_.trust.Keep( policy ) != Doc_Ok )
        {
            Log( "the policy of " + policy.authority + " with seq " + Number( policy.seq ) + " is older than the one held: not taken" );
            return false;
        }
        Log( "policy of " + policy.authority + ": seq " + Number( policy.seq ) + ", " + Number( policy.builds.size() ) +
             " builds, " + Number( policy.revoked.size() ) + " revoked" );
        changed_ = true;
        return true;
    }

    // The files are read again every two seconds and looked into when their
    // text has changed. A file that does not hold never replaces what was
    // good: half-written files and mistakes do no harm.
    void CheckFiles()
    {
        std::string text;
        if ( work_.key && ReadTextFile( CertPath(), text, 8192 ) && ( text != certText_ || !certEvaluated_ ) )
        {
            certText_ = text;
            certEvaluated_ = true;
            std::string problem;
            if ( !TakeCert( text, problem ) && problem != work_.certProblem )
            {
                if ( !work_.haveCert )
                    work_.certProblem = problem;
                Log( "the certificate in the file is not taken: " + problem );
                changed_ = true;
            }
        }
        else if ( work_.key && !certEvaluated_ )
        {
            certEvaluated_ = true;
            work_.certProblem = "no certificate file";
            changed_ = true;
        }

        for ( size_t i = 0; i < work_.trust.trust.size(); ++i )
        {
            std::string const & name = work_.trust.trust[i].name;
            if ( !ReadTextFile( PolicyPath( name ), text, 2 * MaxPolicyBody ) || text == policyText_[name] )
                continue;
            policyText_[name] = text;
            std::string authority;
            TakePolicy( text, name, authority );
        }
    }

    // where this device stands, from what it holds and what it was told
    void Judge()
    {
        Agent::Stage stage = Agent::Stage_Starting;
        if ( !work_.key )
            stage = keyTried_ ? Agent::Stage_NoKey : Agent::Stage_Starting;
        else if ( told_ == Told_Revoked )
            stage = Agent::Stage_Revoked;
        else if ( work_.haveCert && UnixTime() <= work_.cert.notAfter )
            stage = Agent::Stage_Verified;
        else if ( told_ == Told_Pending )
            stage = Agent::Stage_Pending;
        else if ( certEvaluated_ )
            stage = Agent::Stage_NotVerified;
        if ( stage != work_.stage )
        {
            work_.stage = stage;
            changed_ = true;
        }
    }

    // one answer of the authority about this device; false when it was none
    bool Answer( int status, std::string const & body, bool & unknown )
    {
        unknown = false;
        tJson answer;
        if ( status != 200 || !tJson::Parse( body, answer ) )
            return false;
        std::string const state = answer["status"].Str();
        if ( state == "active" )
        {
            told_ = Told_Nothing;
            std::string const text = answer["cert"].Str();
            std::string problem;
            if ( text.empty() || !TakeCert( text, problem ) )
            {
                if ( !text.empty() )
                    Log( "the certificate the authority sent is not taken: " + problem );
            }
            else if ( text + "\n" != certText_ )
            {
                // kept for the next start, and for anything else that reads the file
                if ( WriteTextFile( CertPath(), text + "\n" ) )
                    certText_ = text + "\n";
            }
        }
        else if ( state == "pending" )
        {
            told_ = Told_Pending;
            std::string const code = Printable( answer["code"].Str(), 16 );
            if ( code != work_.code )
            {
                work_.code = code;
                Log( "asked to be verified: the code is " + code );
                changed_ = true;
            }
        }
        else if ( state == "revoked" )
        {
            if ( told_ != Told_Revoked )
                Log( "the authority has withdrawn this device's verification" );
            told_ = Told_Revoked;
            if ( work_.haveCert )
            {
                work_.haveCert = false;
                work_.certDoc = SignedDoc();
                work_.cert = Certificate();
                changed_ = true;
            }
            RemoveFile( CertPath() );
            certText_.clear();
        }
        else if ( state == "unknown" )
        {
            unknown = true;
            told_ = Told_Unknown;
        }
        else
            return false;
        if ( told_ != Told_Pending && !work_.code.empty() )
        {
            work_.code.clear();
            changed_ = true;
        }
        return true;
    }

    // Asks the authority where this device stands, asks to be verified when
    // that is wanted, and fetches the policy. Only public things are sent.
    void AskAuthority( bool enrol, double & wait )
    {
        std::string const & url = current_.url;
        work_.asking = true;
        Publish();

        std::string body;
        bool unknown = false;
        int status = (*current_.http)( "GET", url,
                                       "/rclva/v1/cert?key=" + Base64UrlEncode( work_.key->pub, KeyLen ),
                                       std::string(), std::string(), body, 16384, 6 );
        bool answered = Answer( status, body, unknown );
        // A device that finds its verification withdrawn when it starts asks
        // once more: the authority lets a device back that its own player
        // removed, and says "revoked" again to one an admin revoked. Once per
        // run, and not when the withdrawal arrives while it is running.
        bool const again = answered && told_ == Told_Revoked && !everAnswered_ && !askedAgain_;
        if ( answered )
            everAnswered_ = true;
        if ( answered && ( unknown || again ) && !Quitting() && ( enrol || current_.enrolUnasked ) &&
             ( work_.buildReady || !current_.needBuild ) )
        {
            if ( again )
                askedAgain_ = true;
            std::string const request =
                std::string( "{\"kind\":" ) + ( current_.role == Agent::Role_Server ? "\"server\"" : "\"client\"" ) +
                ",\"key\":" + JsonText( Base64Encode( work_.key->pub, KeyLen ) ) +
                ",\"build\":" + JsonText( HexEncode( work_.build, HashLen ) ) +
                ",\"version\":" + JsonText( Printable( current_.version, MaxVersionLen ) ) +
                ",\"platform\":" + JsonText( PlatformString() ) +
                ",\"name\":" + JsonText( Printable( current_.name, 32 ) ) + "}";
            status = (*current_.http)( "POST", url, "/rclva/v1/enrol", "application/json", request, body, 16384, 6 );
            answered = Answer( status, body, unknown );
        }
        if ( answered && !Quitting() )
        {
            status = (*current_.http)( "GET", url, "/rclva/v1/policy", std::string(), std::string(), body,
                                       2 * MaxPolicyBody, 6 );
            std::string authority;
            if ( status == 200 && TakePolicy( body, std::string(), authority ) )
            {
                if ( body + "\n" != policyText_[authority] && WriteTextFile( PolicyPath( authority ), body + "\n" ) )
                    policyText_[authority] = body + "\n";
            }
        }

        if ( answered != work_.reachable )
            Log( answered ? "the authority answers" : "the authority does not answer" );
        work_.reachable = answered;
        work_.asking = false;
        changed_ = true;
        Judge();

        // While waiting for the admin ask often; with a certificate now and
        // then (it is renewed there), and often again when it is about to run
        // out; where nothing is expected, seldom.
        if ( !answered )
            wait = 20;
        else if ( work_.stage == Agent::Stage_Pending )
            wait = 4;
        else if ( work_.stage == Agent::Stage_Verified )
            wait = work_.cert.notAfter - UnixTime() < 3600 ? 30 : 300;
        else if ( work_.haveCert )
            wait = 30;      // it has run out: a new one is due
        else
            wait = current_.enrolUnasked ? 20 : 300;
    }

    void Run()
    {
        for ( ;; )
        {
            bool ask = false, enrol = false;
            {
                std::unique_lock< std::mutex > lock( mutex_ );
                if ( quit_ )
                    return;
                if ( optionsGeneration_ != takenGeneration_ )
                {
                    current_ = options_;
                    takenGeneration_ = optionsGeneration_;
                    lock.unlock();
                    Reset();
                    lock.lock();
                }
                ask = askNow_;
                enrol = enrolNow_;
                askNow_ = enrolNow_ = false;
            }

            double const now = Clock();
            if ( work_.trustOk )
            {
                LoadKey( now );
                LoadBuild();
                if ( now >= nextFiles_ )
                {
                    CheckFiles();
                    nextFiles_ = now + 2;
                }
                Judge();
                if ( current_.http && !current_.url.empty() && work_.key && ( ask || now >= nextAsk_ ) )
                {
                    double wait = 20;
                    AskAuthority( enrol, wait );
                    nextAsk_ = Clock() + wait;
                }
            }
            if ( changed_ )
                Publish();

            std::unique_lock< std::mutex > lock( mutex_ );
            if ( quit_ )
                return;
            if ( !askNow_ && optionsGeneration_ == takenGeneration_ )
                wake_.wait_for( lock, std::chrono::milliseconds( 250 ) );
        }
    }
};

Agent::Agent(): worker_( new AgentWorker )
{
}

Agent::~Agent()
{
    delete worker_;
}

void Agent::Configure( Options const & options )
{
    worker_->Configure( options );
}

bool Agent::Configured() const
{
    return worker_->Configured();
}

std::shared_ptr< const Agent::State > Agent::Get() const
{
    return worker_->Get();
}

void Agent::Ask( bool enrol )
{
    worker_->Ask( enrol );
}

std::vector< std::string > Agent::TakeLog()
{
    return worker_->TakeLog();
}

void Agent::Stop()
{
    worker_->Stop();
}

} // namespace rclva
