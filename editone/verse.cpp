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
#include <access/bible.h>
#include <editone/verse.h>
#include <filter/roles.h>
#include <filter/string.h>
#include <ipc/focus.h>
#include <webserver/request.h>


std::string editone_verse_url ()
{
  return "editone/verse";
}


bool editone_verse_acl (Webserver_Request& webserver_request)
{
  if (roles::access_control (webserver_request, roles::translator))
    return true;
  auto [ read, write ] = access_bible::any (webserver_request);
  return read;
}


std::string editone_verse (Webserver_Request& webserver_request)
{
  // Only act if a verse was found
  std::string sverse = webserver_request.query ["verse"];
  if (!sverse.empty ()) {
    
    
    // Only update navigation in case the verse changed.
    // This avoids unnecessary focus operations in the clients.
    int iverse = filter::string::convert_to_int (sverse);
    if (iverse != ipc_focus::get_verse (webserver_request)) {
      int book = ipc_focus::get_book (webserver_request);
      int chapter = ipc_focus::get_chapter (webserver_request);
      ipc_focus::set_passage (webserver_request, book, chapter, iverse);
    }
  }
  
  
  return std::string();
}
