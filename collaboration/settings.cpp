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
#include <assets/header.h>
#include <assets/page.h>
#include <assets/view.h>
#include <collaboration/link.h>
#include <collaboration/settings.h>
#include <database/jobs.h>
#include <database/config/bible.h>
#include <filter/roles.h>
#include <filter/url.h>
#include <jobs/index.h>
#include <locale/translate.h>
#include <tasks/enums.h>
#include <tasks/logic.h>
#include <webserver/request.h>


std::string collaboration_settings_url()
{
    return "collaboration/settings";
}


bool collaboration_settings_acl(Webserver_Request& webserver_request)
{
    return roles::access_control(webserver_request, roles::admin);
}


std::string collaboration_settings(Webserver_Request& webserver_request)
{
    std::string page;
    auto header = Assets_Header(translate("Collaboration"), webserver_request);
    page = header.run();
    Assets_View view;


    std::string object = webserver_request.query["object"];
    view.set_variable("object", object);


    if (webserver_request.post_count("url"))
    {
        if (!object.empty())
        {
            std::string url = webserver_request.post_get("url");
            database::config::bible::set_remote_repository_url(object, url);
            std::string source = webserver_request.post_get("source");
            std::string readwrite = webserver_request.post_get("readwrite");
            database::config::bible::set_read_from_git(object, readwrite == "sendreceive");
            const int job_id = database_jobs::get_new_id();
            database_jobs::set_level(job_id, roles::admin);
            database_jobs::set_start(job_id, collaboration_link_header());
            tasks::tasks_logic_queue(tasks::enums::task::link_git_repository, {object, std::to_string(job_id), source});
            redirect_browser(webserver_request, jobs_index_url() + "?id=" + std::to_string(job_id));
            return {};
        }
    }
    std::string url = database::config::bible::get_remote_repository_url(object);
    view.set_variable("url", url);


    page += view.render("collaboration", "settings");
    page += assets_page::footer();
    return page;
}
