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

#ifndef ArmageTron_HTTPS_H
#define ArmageTron_HTTPS_H

#include <string>

//! Whether this build can make HTTPS requests at all: always on Windows
//! (WinHTTP), elsewhere when it was built with libcurl.
bool st_HttpsAvailable();

//! Call once on the main thread before the first request from any thread.
void st_HttpsInit();

//! GET https://host path. The system checks the certificate; redirects are
//! followed. Writes at most maxlen body bytes to body and returns the HTTP
//! status, or -1 when there was no answer within budget seconds. Blocks, so
//! it is for threads of their own; it shares nothing between calls.
int st_HttpsGet( std::string const & host, std::string const & path, std::string & body,
                 int maxlen, double budget );

//! The same for any method and port: "POST" sends requestBody with the given
//! content type.
int st_HttpsRequest( std::string const & method, std::string const & host, int port,
                     std::string const & path, std::string const & contentType,
                     std::string const & requestBody, std::string & body, int maxlen, double budget );

//! A request to path under a base URL: "https://host[:port][/base]", or
//! "http://..." when, and only when, the host is this machine (it resolves
//! to 127.x.x.x): plain HTTP is for a stand-in on the same computer, never
//! for the network. Returns the HTTP status, or -1 for no answer, a URL that
//! is not one of those, or plain HTTP to anywhere else.
int st_HttpRequest( std::string const & method, std::string const & url, std::string const & path,
                    std::string const & contentType, std::string const & requestBody,
                    std::string & body, int maxlen, double budget );

//! whether st_HttpRequest would speak to this base URL at all
bool st_HttpUrlAllowed( std::string const & url );

#endif
