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
#include <map>
#include <sstream>
#include <vector>
#include <assets/header.h>
#include <assets/page.h>
#include <assets/view.h>
#include <consistency/index.h>
#include <database/config/user.h>
#include <filter/roles.h>
#include <filter/string.hpp>
#include <locale/translate.h>
#include <webserver/request.h>


std::string consistency_index_url()
{
  return "consistency/index";
}


bool consistency_index_acl(Webserver_Request& webserver_request)
{
  return roles::access_control(webserver_request, roles::translator);
}


std::string consistency_index(Webserver_Request& webserver_request)
{
  std::string page;
  Assets_Header header = Assets_Header (translate("Consistency"), webserver_request);
  page = header.run ();
  Assets_View view;


  if (const std::string add = webserver_request.query["add"];
      !add.empty ()) {
    std::vector<std::string> resources = webserver_request.database_config_user()->get_consistency_resources ();
    resources.push_back(add);
    webserver_request.database_config_user()->set_consistency_resources (resources);
  }
  
  
  if (const std::string remove = webserver_request.query["remove"];
      !remove.empty ()) {
    std::vector<std::string> resources = webserver_request.database_config_user()->get_consistency_resources ();
    resources = filter::string::array_diff(resources, {remove});
    webserver_request.database_config_user()->set_consistency_resources (resources);
  }
  
  
  std::stringstream resourceblock;
  std::vector <std::string> resources = webserver_request.database_config_user()->get_consistency_resources ();
  for (const auto& resource : resources) {
    resourceblock << resource;
    resourceblock << "\n";
    resourceblock << "<a href=" << std::quoted("?remove=" + resource) << ">[" << translate("remove") << "]</a>";
    resourceblock << " | ";
  }
  view.set_variable ("resourceblock", resourceblock.str());

  
  page += view.render ("consistency", "index");
  page += assets_page::footer ();
  return page;
}
