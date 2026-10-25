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

#ifndef ArmageTron_MASTER_FETCH_H
#define ArmageTron_MASTER_FETCH_H

// The list of servers from the master servers, fetched without holding up a
// frame. The game's network code is one set of globals the frame owns (the
// browser asks servers with it while the list is shown), so the fetch runs
// in a second copy of the program, started with --rcl-fetch-master <pid>:
// it does what the browser did before it opened (nServerInfo::GetFromMaster)
// into var/frommaster-fetch.srv and ends. It opens no window, writes nothing
// else (no configuration, no console log), ends by itself after 20 seconds,
// and dies with the game that started it (on Windows a job object that kills
// it when the game's handle closes; elsewhere it watches the game's pid).
// One runs at a time. A thread here waits for it, and the frame puts its
// list in place of var/frommaster.srv once it is done (Frame()), written
// beside it and moved over it; a fetch that fails leaves the old list as it
// was, quietly. The browser and the Play page take it from there
// (Generation() counts the lists put in place).
//
// Not while recording or playing back: what a fetch brings is not in the
// recording, so then the browser fetches as it always did, before it opens.

namespace gMasterFetch
{
    //! whether a fetch may run in the background here (not while recording or playing back)
    bool Possible();

    //! starts one if none is running; false if it could not, or may not
    bool Start();

    //! starts one if the list on disk is older than seconds, or there is none
    void StartIfOlder( double seconds );

    //! whether one is running
    bool Running();

    //! Each frame of a page that shows what the list holds: the list a
    //! finished fetch brought is put in place of var/frommaster.srv.
    void Frame();

    //! counts up whenever Frame() put a new list in place
    int Generation();

    //! seconds since var/frommaster.srv was written; very large without one
    double Age();

    //! the program's own command line, for the copy that fetches (its directories)
    void SetCommandLine( int argc, char ** argv );

    //! The copy's side: the whole of one fetch for the game whose process id
    //! is parent. Returns the program's exit code: 0 when the list was
    //! fetched and saved.
    int RunChild( long parent );
}

#endif
