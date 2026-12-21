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
#include <iomanip>
#include <sstream>
#include <stddef.h>
#include <assets/external.h>
#include <client/index.h>
#include <client/logic.h>
#include <database/logic.h>
#include <database/logs.h>
#include <database/users.h>
#include <database/usfmresources.h>
#include <database/config/general.h>
#include <filter/roles.h>
#include <filter/string.h>
#include <filter/url.h>
#include <locale/translate.h>
#include <session/logic.h>
#include <sync/setup.h>
#include "filter/string.hpp"


// Returns whether Client mode is enabled.
bool client_logic_client_enabled()
{
#ifdef HAVE_CLOUD
    return false;
#endif
    return database::config::general::get_client_mode();
}


// Sets the Client mode.
// $enable: boolean: true or false.
void client_logic_enable_client(const bool enable)
{
    database::config::general::set_client_mode(enable);
}


// Generates a URL for connecting to Bibledit Cloud.
// $address is the website.
// $port is the port number.
// $path is the path after the website.
std::string client_logic_url(const std::string& address, const int port, const std::string& path)
{
    return address + ":" + std::to_string(port) + "/" + path;
}


// This function does the initial connection from the client to the server.
// It receives settings from the server and applies them to the client.
// It returns the level of the user.
// It returns an empty string in case of failure or the response from the server.
std::string client_logic_connection_setup(std::string user, std::string hash)
{
    if (user.empty())
    {
        const std::vector<std::string> users = database::users::get_users();
        if (users.empty()) return {};
        user = users.at(0);
        hash = database::users::get_md5(user);
    }

    const std::string encoded_user = filter::string::bin2hex(user);

    const std::string address = database::config::general::get_server_address();
    const int port = database::config::general::get_server_port();

    const std::string url = client_logic_url(address, port, sync_setup_url()) + "?user=" + encoded_user + "&pass=" + hash;

    std::string error{};
    std::string response = filter_url_http_get(url, error, true);
    const int i_response = filter::string::convert_to_int(response);

    if (i_response >= roles::guest and i_response <= roles::admin)
    {
        // Set user's role on the client to be the same as on the server.
        // Do this only when it differs, to prevent excessive database writes on the client.
        if (const int level = database::users::get_level(user); i_response != level)
        {
            database::users::set_level(user, i_response);
        }
    }
    else
    {
        database::logs::log<roles::translator>(error);
        // In case Bibledit Cloud requires the client to connect through https,
        // and the client connects through http,
        // it will give a response code 426 plus text.
        // So in such a case clarify the meaning of that to the user.
        // https://github.com/bibledit/cloud/issues/829.
        const std::string upgrade_required = filter_url_http_response_code_text(426);
        const size_t pos = error.find(upgrade_required);
        if (pos != std::string::npos)
        {
            // Since the error code ends without a full stop, add a full stop to it first.
            error.append(". ");
            // Add a good explanation to the error code so the user knows what to do if this error occurs.
            error.append(
                "Bibledit Cloud requires the client to connect via the secure https protocol. The client now tried to connect through the insecure http protocol. If connected, please disconnect from Bibledit Cloud and connect again via https. Use the secure port number instead of the insecure port number. Usually the secure port number is the insecure port number plus one.");
            database::logs::log<roles::translator>(error);
        }
    }

    if (response.empty()) response = error;
    return response;
}


std::string client_logic_create_note_encode(
    const std::string& bible, const int book, const int chapter, const int verse,
    const std::string& summary, const std::string& contents, bool raw)
{
    std::vector<std::string> data{};
    data.push_back(bible);
    data.push_back(std::to_string(book));
    data.push_back(std::to_string(chapter));
    data.push_back(std::to_string(verse));
    data.push_back(summary);
    data.push_back(filter::string::convert_to_string(raw));
    data.push_back(contents);
    return filter::string::implode(data, "\n");
}


void client_logic_create_note_decode(const std::string& data,
                                     std::string& bible, int& book, int& chapter, int& verse,
                                     std::string& summary, std::string& contents, bool& raw)
{
    std::vector<std::string> lines = filter::string::explode(data, '\n');
    if (!lines.empty())
    {
        bible = lines[0];
        lines.erase(lines.begin());
    }
    if (!lines.empty())
    {
        book = filter::string::convert_to_int(lines[0]);
        lines.erase(lines.begin());
    }
    if (!lines.empty())
    {
        chapter = filter::string::convert_to_int(lines[0]);
        lines.erase(lines.begin());
    }
    if (!lines.empty())
    {
        verse = filter::string::convert_to_int(lines[0]);
        lines.erase(lines.begin());
    }
    if (!lines.empty())
    {
        summary = lines[0];
        lines.erase(lines.begin());
    }
    if (!lines.empty())
    {
        raw = filter::string::convert_to_bool(lines[0]);
        lines.erase(lines.begin());
    }
    contents = filter::string::implode(lines, "\n");
}


// This provides a html link to Bibledit Cloud / $path.
// It displays the $linktext.
std::string client_logic_link_to_cloud(std::string path, std::string linktext)
{
    std::string url{};
    std::string external{};
    if (client_logic_client_enabled())
    {
        std::string address = database::config::general::get_server_address();
        int port = database::config::general::get_server_port();
        url = address + ":" + std::to_string(port);
        if (!path.empty())
        {
            url.append("/");
            url.append(path);
        }
        external = " " + assets_external_logic_link_addon();
    }
    else
    {
        // Client disconnected: Provide the link and the text to connect to the Cloud.
        url = "/" + client_index_url();
        linktext.append(" ");
        linktext.append(translate("You are not yet connected to Bibledit Cloud."));
        linktext.append(" ");
        linktext.append(translate("Connect."));
    }

    if (linktext.empty())
    {
        // Empty link text: Select the link itself as the text to display.
        linktext = url;
    }

    std::stringstream link{};
    link << "<a href=" << std::quoted(url) << external << ">" << linktext << "</a>";
    return link.str();
}


// Path to the file in the client files area that contains a list of USFM resources on the server.
std::string client_logic_usfm_resources_path()
{
    return filter_url_create_root_path({database_logic_databases(), "client", "usfm_resources.txt"});
}


void client_logic_usfm_resources_update()
{
    // The Cloud stores the list of USFM resources.
    // It is stored in the client files area.
    // Clients can access it from there.
    std::string path = client_logic_usfm_resources_path();
    std::vector<std::string> resources = database::usfm_resources::get_resources();
    filter_url_file_put_contents(path, filter::string::implode(resources, "\n"));
}


std::vector<std::string> client_logic_usfm_resources_get()
{
    std::string contents = filter_url_file_get_contents(client_logic_usfm_resources_path());
    return filter::string::explode(contents, '\n');
}


std::string client_logic_get_username()
{
    // Set the user name to the first one in the database.
    // Or if the database has no users, make the user admin.
    // That happens when disconnected from the Cloud.
    std::string user = session_admin_credentials();
    std::vector<std::string> users = database::users::get_users();
    if (!users.empty()) user = users[0];
    return user;
}


std::string client_logic_no_cache_resources_path()
{
    return filter_url_create_root_path({database_logic_databases(), "client", "no_cache_resources.txt"});
}


void client_logic_no_cache_resources_save(std::vector<std::string> resources)
{
    std::string contents = filter::string::implode(resources, "\n");
    std::string path = client_logic_no_cache_resources_path();
    filter_url_file_put_contents(path, contents);
}


void client_logic_no_cache_resource_add(std::string name)
{
    std::vector<std::string> resources = client_logic_no_cache_resources_get();
    if (filter::string::in_array(name, resources)) return;
    resources.push_back(name);
    client_logic_no_cache_resources_save(resources);
}


void client_logic_no_cache_resource_remove(std::string name)
{
    std::vector<std::string> resources = client_logic_no_cache_resources_get();
    if (!filter::string::in_array(name, resources)) return;
    resources = filter::string::array_diff(resources, {name});
    client_logic_no_cache_resources_save(resources);
}


std::vector<std::string> client_logic_no_cache_resources_get()
{
    std::string contents = filter_url_file_get_contents(client_logic_no_cache_resources_path());
    std::vector<std::string> resources = filter::string::explode(contents, "\n");
    return resources;
}
