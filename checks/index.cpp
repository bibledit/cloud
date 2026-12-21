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


#include <functional>
#include <iomanip>
#include <map>
#include <ranges>
#include <set>
#include <sstream>
#include <utility>
#include <vector>
#include <access/bible.h>
#include <assets/header.h>
#include <assets/page.h>
#include <assets/view.h>
#include <checks/index.h>
#include <checks/issues.h>
#include <checks/settings.h>
#include <database/bibles.h>
#include <database/check.h>
#include <filter/passage.h>
#include <filter/roles.h>
#include <filter/string.h>
#include <filter/string.hpp>
#include <locale/translate.h>
#include <pugixml/include.h>
#include <webserver/request.h>


std::string checks_index_url()
{
    return "checks/index";
}


bool checks_index_acl(Webserver_Request& webserver_request)
{
    return roles::access_control(webserver_request, roles::translator);
}


std::string checks_index(Webserver_Request& webserver_request)
{
    Assets_Header header(translate("Checks"), webserver_request);
    std::string page = header.run();
    Assets_View view{};


    if (webserver_request.query.contains("approve"))
    {
        const int approve = filter::string::convert_to_int(webserver_request.query["approve"]);
        database::check::approve(approve);
        view.set_variable("success", translate("The entry was suppressed."));
    }


    if (webserver_request.query.contains("delete"))
    {
        const int id = filter::string::convert_to_int(webserver_request.query["delete"]);
        database::check::delete_id(id);
        view.set_variable("success", translate("The entry was deleted for just now."));
    }


    if (webserver_request.query.contains("deleteall"))
    {
        database::check::delete_output(std::string());
    }


    // Get the Bibles the user has write-access to.
    std::vector<std::string> bibles{};
    {
        const auto has_write_access = [&](const auto& bible)
        {
            return access_bible::write(webserver_request, bible);
        };
        auto range = database::bibles::get_bibles() | std::views::filter(has_write_access);
        bibles = filter::string::range2vector(range);
    }


    if (webserver_request.query.contains("deletegroup"))
    {
        const int group = filter::string::convert_to_int(webserver_request.query.at("deletegroup"));
        using namespace checks::issues;
        if (group > static_cast<int>(issue::start_boundary) and group < static_cast<int>(issue::stop_boundary))
        {
            const auto fragment = text(static_cast<issue>(group));
            for (const database::check::Hit& hit : database::check::get_hits())
            {
                if (std::ranges::find(bibles, hit.bible) == bibles.cend())
                    continue;
                if (hit.data.find(fragment) != std::string::npos)
                {
                    const int id = hit.rowid;
                    database::check::delete_id(id);
                }
            }
            view.set_variable("success", translate("The matching entries were deleted for just now."));
        }
        else
        {
            view.set_variable("error", translate("This group of issues is not known."));
        }
    }


    {
        pugi::xml_document document{};
        for (const database::check::Hit& hit : database::check::get_hits())
        {
            std::string bible = hit.bible;
            if (std::ranges::find(bibles, bible) == bibles.cend())
                continue;
            const int id = hit.rowid;
            bible = filter::string::escape_special_xml_characters(bible);
            const int book = hit.book;
            const int chapter = hit.chapter;
            const int verse = hit.verse;
            const std::string information = filter::string::escape_special_xml_characters(hit.data);
            pugi::xml_node p = document.append_child("p");
            // Add the Bible.
            p.append_child("span").text().set(bible.c_str());
            // Add space.
            p.append_child("span").text().set(" ");
            // Add the link to open the passage in a Bible editor.
            filter_passage_link_for_opening_editor_at(p, book, chapter, std::to_string(verse));
            // Add space.
            p.append_child("span").text().set(" ");
            // Add the checking info.
            p.append_child("span").text().set(information.c_str());
            {
                // Add link to approve this checking result.
                pugi::xml_node a = p.append_child("a");
                const std::string href = "index?approve=" + std::to_string(id);
                a.append_attribute("href") = href.c_str();
                const std::string text = " [" + translate("approve") + "]";
                a.text().set(text.c_str());
            }
            {
                // Add link to delete this checking result.
                pugi::xml_node a = p.append_child("a");
                const std::string href = "index?delete=" + std::to_string(id);
                a.append_attribute("href") = href.c_str();
                const std::string text = " [" + translate("delete") + "] ";
                a.text().set(text.c_str());
            }
        }
        {
            std::stringstream ss{};
            document.print(ss, "", pugi::format_raw);
            view.set_variable("resultblock", std::move(ss).str());
        }
    }


    // Assemble a block with zero or more fragments of checking results to delete all in one go.
    {
        const auto get_fragments = [&bibles]()
        {
            std::set<std::string> fragments{};
            for (const database::check::Hit& hit : database::check::get_hits())
            {
                if (std::ranges::find(bibles, hit.bible) == bibles.cend())
                    continue;
                fragments.insert(hit.data);
            }
            return fragments;
        };
        const std::set fragments{get_fragments()};
        pugi::xml_document document{};
        using namespace checks::issues;
        constexpr auto start{static_cast<int>(issue::start_boundary)};
        constexpr auto stop{static_cast<int>(issue::stop_boundary)};
        for (int i{start + 1}; i < stop; i++)
        {
            const auto issue = static_cast<enum issue>(i);
            const auto translation = text(issue);
            const auto is_among_fragments = [&fragments](const auto& translat)
            {
                for (const auto& fragment : fragments)
                    if (fragment.find(translat) != std::string::npos)
                        return true;
                return false;
            };
            if (not is_among_fragments(translation))
                continue;
            pugi::xml_node p = document.append_child("p");
            pugi::xml_node a = p.append_child("a");
            const std::string href = "?deletegroup=" + std::to_string(i);
            a.append_attribute("href") = href.c_str();
            std::stringstream text{};
            text << translate("Delete items with") << " " << std::quoted(translation);
            a.text().set(text.str().c_str());
        }
        {
            std::stringstream ss{};
            document.print(ss, "", pugi::format_raw);
            view.set_variable("deleteblock", std::move(ss).str());
        }
    }


    if (checks_settings_acl(webserver_request))
    {
        view.enable_zone("can_enable");
    }
    else
    {
        view.enable_zone("cannot_enable");
    }


    page += view.render("checks", "index");
    page += assets_page::footer();
    return page;
}
