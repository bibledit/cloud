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
#include <vector>
#include <assets/header.h>
#include <assets/page.h>
#include <assets/view.h>
#include <filter/roles.h>
#include <filter/string.h>
#include <filter/url.h>
#include <locale/translate.h>
#include <resource/logic.h>
#include <resource/youversion.h>
#include <webserver/request.h>

#include "database/config/general.h"


std::string resource_youversion_url()
{
    return "resource/youversion";
}


bool resource_youversion_acl(Webserver_Request& webserver_request)
{
    return roles::access_control(webserver_request, roles::consultant);
}


std::string resource_youversion(Webserver_Request& webserver_request)
{
    std::string page;
    Assets_Header header(translate("Resources"), webserver_request);
    page = header.run();
    Assets_View view;


    if (webserver_request.post_count("delete_key"))
    {
        database::config::general::set_you_version_api_key({});
    }
    else if (webserver_request.post_count("key"))
    {
        const std::string key = webserver_request.post_get("key");
        if (!key.empty())
            database::config::general::set_you_version_api_key(key);
    }
    const bool key_configured = !database::config::general::get_you_version_api_key().empty();
    view.set_variable("key_status", key_configured ? translate("Configured") : translate("Not configured"));


    if (webserver_request.query.contains("refresh"))
    {
        const std::string error = resource_logic_you_version_module_list_refresh();
        if (error.empty())
            view.set_variable("success", translate("The list was updated"));
        view.set_variable("error", error);
    }

    std::string path = resource_logic_you_version_module_list_path();
    std::string moduleblock = filter_url_file_get_contents(path);
    std::vector<std::string> lines = filter::string::explode(moduleblock, '\n');
    moduleblock.clear();
    for (const auto& line : lines)
    {
        moduleblock.append("<p>");
        moduleblock.append(line);
        moduleblock.append("</p>\n");
    }
    view.set_variable("moduleblock", moduleblock);

    page += view.render("resource", "youversion");
    page += assets_page::footer();
    return page;
}
