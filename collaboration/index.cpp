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


#include <config.h>
#include <map>
#include <optional>
#include <vector>
#include <assets/header.h>
#include <assets/page.h>
#include <assets/view.h>
#include <collaboration/index.h>
#include <database/bibles.h>
#include <database/config/bible.h>
#include <dialog/select.h>
#include <filter/git.h>
#include <filter/roles.h>
#include <filter/shell.h>
#include <filter/url.h>
#include <locale/translate.h>
#include <webserver/request.h>


std::string collaboration_index_url ()
{
  return "collaboration/index";
}


bool collaboration_index_acl (Webserver_Request& webserver_request)
{
  return roles::access_control (webserver_request, roles::admin);
}


std::string collaboration_index (Webserver_Request& webserver_request)
{
  std::string page {};
  auto header = Assets_Header (translate("Repository"), webserver_request);
  page = header.run ();
  Assets_View view;

  
#ifdef HAVE_CLOUD


  // The selected Bible to set collaboration up for.
  std::string object = webserver_request.query ["object"];
  {
    constexpr auto identification {"selectbible"};
    if (webserver_request.post_count(identification)) {
      object = webserver_request.post_get(identification);
    }
    dialog::select::Settings settings {
      .identification = identification,
      .values = database::bibles::get_bibles(),
      .selected = object,
      .parameters = { {"object", object} },
    };
    dialog::select::Form form { .auto_submit = false };
    view.set_variable(identification, dialog::select::form(settings, form));
  }
  view.set_variable ("object", object);
  if (!object.empty ())
    view.enable_zone ("objectactive");


  const std::string& repository_folder = filter_git_directory (object);

  
  if (webserver_request.query.contains ("disable")) {
    database::config::bible::set_remote_repository_url (object, "");
    filter_url_rmdir (repository_folder);
  }
  const std::string& url = database::config::bible::get_remote_repository_url (object);
  view.set_variable ("url", url);
  if (url.empty ()) {
    view.enable_zone ("urlinactive");
  } else {
    view.enable_zone ("urlactive");
  }
  
  
  // Get the status of the git repository.
  // This could have been done through the following:
  // std::vector <std::string> statuslines = filter_git_status (repositoryfolder);
  // But this function does not capture standard error.
  // And the standard error output is needed in case of failures.
  // So the following is used instead.
  if (!object.empty ()) {
    std::string status_output, status_error;
    filter::shell::run (repository_folder, filter::shell::get_executable_name(filter::shell::Executable::git), {"status"}, &status_output, &status_error);
    view.set_variable ("status", status_output + " " + status_error);
  }

  
#endif

  
  page += view.render ("collaboration", "index");
  page += assets_page::footer ();
  return page;
}
