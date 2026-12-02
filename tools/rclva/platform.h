// rclva-connect: what it needs from the system, behind one thin layer, so the
// rest is the same on Windows, macOS and Linux. UDP over IPv4 (the game speaks
// nothing else), a clock, a folder for the device's files, starting a program.
// Paths and text are UTF-8 on every platform.

#ifndef RCLVA_CONNECT_PLATFORM_H
#define RCLVA_CONNECT_PLATFORM_H

#include <stddef.h>
#include <stdint.h>
#include <string>
#include <vector>

namespace plat
{
    //! call first; false if the system's sockets cannot be had
    bool Start();

    //! an IPv4 address and port
    struct Address
    {
        uint32_t ip;        //!< host byte order
        uint16_t port;

        Address(): ip( 0 ), port( 0 ){}
        bool operator==( Address const & other ) const { return ip == other.ip && port == other.port; }
        bool operator!=( Address const & other ) const { return !( *this == other ); }
        bool operator<( Address const & other ) const { return ip != other.ip ? ip < other.ip : port < other.port; }
        bool Loopback() const { return ( ip >> 24 ) == 127; }
        std::string Text() const;   //!< "203.0.113.5:4534"
    };

    //! "host:port" or "host" (then the port given) to an address; looks the name up
    bool Resolve( std::string const & text, int defaultPort, Address & out );

    //! one UDP socket, never blocking
    class Udp
    {
    public:
        Udp();
        ~Udp();

        //! binds to ip:port (port 0: any free one)
        bool Open( uint32_t ip, uint16_t port );
        void Close();
        bool IsOpen() const;
        Address Local() const;

        bool Send( Address const & to, const unsigned char * data, size_t len );
        //! one datagram, or -1 when there is none (or it was longer than room)
        int Receive( Address & from, unsigned char * data, size_t room );

        intptr_t Handle() const { return handle_; }

    private:
        Udp( Udp const & );
        Udp & operator=( Udp const & );
        intptr_t handle_;
    };

    //! waits until one of the sockets has something to read, or for the time given
    void Wait( std::vector< Udp * > const & sockets, int milliseconds );

    //! seconds on a clock that only goes forward
    double Now();
    //! unix time
    int64_t UnixTime();
    //! "2026-12-03" for a unix time, in UTC
    std::string Date( int64_t unixTime );

    //! where this user's RCLVA files live: %APPDATA%\RCLVA, or ~/.rclva
    std::string DataDir();
    //! makes a folder (and those above it); true if it is there afterwards
    bool MakeDir( std::string const & path );
    //! the folder of the running program, with a separator at the end
    std::string ProgramDir();
    bool FileExists( std::string const & path );
    void RemoveFile( std::string const & path );
    //! the program's arguments as UTF-8 (without its own name)
    std::vector< std::string > Arguments( int argc, char ** argv );

    //! a program that was started
    struct Process
    {
        intptr_t handle;
        Process(): handle( 0 ){}
    };

    //! Starts a program with arguments (each one argument, quoted as needed), in its own folder.
    bool Launch( std::string const & program, std::vector< std::string > const & arguments, Process & out );
    bool Running( Process const & process );
    void Forget( Process & process );

    //! who holds a local UDP port
    struct Owner
    {
        bool known;         //!< false: it could not be found out, and so counts as nobody of ours
        unsigned long pid;
        bool sameUser;      //!< it is a process of the user running this program

        Owner(): known( false ), pid( 0 ), sameUser( false ){}
    };

    //! false where OwnerOfUdpPort is not written yet (then nobody could be served)
    bool CanNameOwners();

    //! The process whose socket is bound to this local UDP port. Looked up in
    //! the system's own tables; anything unclear (two holders, a process that
    //! cannot be opened) comes back as not known.
    Owner OwnerOfUdpPort( uint16_t port );

    //! true if pid is that process, or was started by it or by one it started
    bool IsOrDescendsFrom( unsigned long pid, Process const & ancestor );

    //! true if that environment variable is set to anything but nothing
    bool EnvSet( char const * name );
    //! hands an address to the system to open in the player's browser; true if it took it
    bool OpenUrl( std::string const & url );

    //! Ctrl-C or the window's close button was used: time to end
    bool Interrupted();
    //! prints a line of UTF-8 text and flushes
    void Line( std::string const & text );
}

#endif
