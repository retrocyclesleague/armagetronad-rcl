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

#ifndef ArmageTron_PRIORITY_H
#define ArmageTron_PRIORITY_H

// How much of the machine the game asks for (RCL_PRIORITY, saved with the
// settings): 0 normal (the game as it was), 1 above normal (the default),
// 2 high; never realtime. On Windows that is the process's priority class,
// and above normal the game's main thread (the one that draws) also joins
// the multimedia scheduler's "Games" task (MMCSS). The system timer runs at
// a millisecond while the game runs, whatever the setting. On macOS the main
// thread's QoS is user-interactive above normal; on Linux the process asks
// for a lower nice value, and keeps the one it has when that is not allowed.
// The dedicated server and the programs the game starts keep their own.

//! the game has started (its settings read): the setting takes hold, and the timer
void sg_PriorityStart();

//! the game ends: what was asked for is given back
void sg_PriorityEnd();

#endif
