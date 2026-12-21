/*
 Copyright (©) 2003-2026 Teus Benschop.
 
 This program is free software; you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation; either version 3 of the License, or
 (at your option) any later version.
 
 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.
 
 You should have received a copy of the GNU General Public License
 along with this program; if not, write to the Free Software
 Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */


#include <map>
#include <access/logic.h>
#include <ipc/notes.h>
#include <notes/poll.h>
#include <webserver/request.h>


std::string notes_poll_url ()
{
  return "notes/poll";
}


bool notes_poll_acl (Webserver_Request& webserver_request)
{
  return access_logic::privilege_view_notes (webserver_request);
}


std::string notes_poll (Webserver_Request& webserver_request)
{
  const std::string action = webserver_request.query ["action"];
  if (action == "alive") {
    ipc_notes::alive (webserver_request, true, true);
    const int identifier = ipc_notes::get (webserver_request);
    if (identifier) {
      ipc_notes::erase (webserver_request);
      const std::string url = "note?id=" + std::to_string (identifier);
      return url;
    }
  } else if (action == "unload") {
    ipc_notes::alive (webserver_request, true, false);
  }
  return std::string();
}
