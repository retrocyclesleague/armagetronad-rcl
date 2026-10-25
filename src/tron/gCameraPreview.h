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

#ifndef ArmageTron_CAMERA_PREVIEW_H
#define ArmageTron_CAMERA_PREVIEW_H

#include "defs.h"

//! What the camera preview plays, over and over.
enum gCameraShow
{
    gCameraShow_Chase,      //!< riding straight, then at speed and back
    gCameraShow_Turn,       //!< turns, one way and the other
    gCameraShow_Glance,     //!< a glance back, then left, then right
    gCameraShow_GlanceTurn  //!< a turn while glancing back
};

//! The settings page's camera preview: a bike riding a corridor of walls,
//! filmed by the game's own camera (eCamera, custom mode) with the settings
//! as they are now, drawn into the given part of the screen (field
//! coordinates) as the game draws the full screen. Call it every frame the
//! preview shows; it plays on by the real clock.
void sg_CameraPreview( gCameraShow show, REAL left, REAL top, REAL right, REAL bottom );

//! lets the preview's world go (the page closed)
void sg_CameraPreviewClose();

#endif
