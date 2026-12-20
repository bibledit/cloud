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


#include <iomanip>
#include <sstream>
#include <vector>
#include <assets/header.h>
#include <assets/page.h>
#include <assets/view.h>
#include <database/noteassignment.h>
#include <database/notes.h>
#include <filter/roles.h>
#include <locale/translate.h>
#include <navigation/passage.h>
#include <notes/assign-n.h>
#include <session/logic.h>
#include <webserver/request.h>


std::string notes_assign_n_url ()
{
  return "notes/assign-n";
}


bool notes_assign_n_acl (Webserver_Request& webserver_request)
{
  return roles::access_control (webserver_request, roles::manager);
}


std::string notes_assign_n (Webserver_Request& webserver_request)
{
  Database_Notes database_notes (webserver_request);
  Database_NoteAssignment database_noteassignment;

  
  std::string page{};
  Assets_Header header = Assets_Header (translate("Assign notes"), webserver_request);
  page += header.run ();
  Assets_View view;

  
  const std::string& user = webserver_request.session_logic()->get_username();
 
  
  // Notes can be assigned to the assignees.
  std::stringstream userblock{};
  const std::vector <std::string> assignees = database_noteassignment.assignees (user);
  for (const auto& assignee : assignees) {
    userblock << "<li><a href=" << std::quoted ("bulk?assign=" + assignee) << ">" << assignee << "</a></li>" << std::endl;
  }
  view.set_variable ("userblock", userblock.str());
  
  
  page += view.render ("notes", "assign-n");
  page += assets_page::footer ();
  return page;
}
