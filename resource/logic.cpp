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


#include "styles/logic.h"
#include <algorithm>
#include <chrono>
#include <config.h>
#include <pugixml/include.h>
#include <sstream>
#include <stddef.h>
#include <thread>
#include <charconv>
#include <optional>
#include <string_view>
#include <access/bible.h>
#include <client/logic.h>
#include <database/bibles.h>
#include <database/books.h>
#include <database/cache.h>
#include <database/logic.h>
#include <database/logs.h>
#include <database/mappings.h>
#include <database/usfmresources.h>
#include <database/versifications.h>
#include <database/config/bible.h>
#include <database/config/general.h>
#include <database/config/user.h>
#include <demo/logic.h>
#include <developer/logic.h>
#include <filter/diff.h>
#include <filter/google.h>
#include <filter/passage.h>
#include <filter/roles.h>
#include <filter/string.h>
#include <filter/text.h>
#include <filter/url.h>
#include <filter/usfm.h>
#include <lexicon/logic.h>
#include <locale/translate.h>
#include <pugixml/utils.h>
#include <related/logic.h>
#include <resource/external.h>
#include <resource/logic.h>
#include <sword/logic.h>
#include <sync/resources.h>
#include <tasks/enums.h>
#include <tasks/logic.h>
#include <webserver/request.h>
#include "database/sword.h"
#include "filter/string.hpp"
#include "html/text.h"
#include <nlohmann/json.hpp>

#include "filter/date.h"


/*

Stages to retrieve resource content and serve it.
 
 * fetch http: Fetch raw page from the internet through http.
 * fetch sword: Fetch a verse from a SWORD module.
 * fetch cloud: Fetch content from the dedicated or demo Bibledit Cloud.
 * check cache: Fetch http or sword content from the cache.
 * store cache: Store http or sword content in the cache.
 * extract: Extract the desired snipped from the larger page content.
 * postprocess: Postprocessing of the content to fine-tune it.
 * display: Display content to the user.
 * serve: Serve content to the client.
 
 A Bibledit client uses the following sequence to display a resource to the user:
 * check cache or fetch cloud -> store cache -> postprocess -> display.
 
 Bibledit Cloud uses the following sequence to display a resource to the user:
 * fetch http or fetch sword or check cache -> store cache -> extract -> postprocess - display.

 A Bibledit client uses the following sequence to install a resource:
 * check cache -> fetch cloud -> store cache.
 
 Bibledit Cloud uses the following sequence to serve a resource to a client:
 * fetch http or fetch sword or check cache -> store cache -> extract -> serve.
 
 In earlier versions of Bibledit,
 the client would download external resources straight from the Internet.
 To also be able to download content via https (secure http),
 the client needs the cURL library.
 And libcurl has not yet been compiled for all operating systems Bibledit runs on.
 In the current version of Bibledit, it works differently.
 It now requests all external content from Bibledit Cloud.
 An important advantage of this method is that this minimizes data transfer on the Bibledit Client.
 The client no longer fetches the full web page. Bibledit Cloud does that.
 And the Cloud then extracts the small relevant snipped from the web page,
 and serves that to the Client.
 
*/


std::vector<std::string> resource_logic_get_names(Webserver_Request& webserver_request, bool bibles_only)
{
    std::vector<std::string> names{};

    // Bibles the user has read access to.
    std::vector<std::string> bibles = access_bible::bibles(webserver_request);
    names.insert(names.end(), bibles.begin(), bibles.end());

    // USFM resources.
    std::vector<std::string> usfm_resources = database::usfm_resources::get_resources();
    names.insert(names.end(), usfm_resources.begin(), usfm_resources.end());

    // External resources.
    std::vector<std::string> external_resources = resource_external_names();
    names.insert(names.end(), external_resources.begin(), external_resources.end());

    // Lexicon resources.
    if (!bibles_only)
    {
        std::vector<std::string> lexicon_resources = lexicon_logic_resource_names();
        names.insert(names.end(), lexicon_resources.begin(), lexicon_resources.end());
    }

    // SWORD resources.
    std::vector<std::string> sword_resources = sword_logic_get_available();
    names.insert(names.end(), sword_resources.begin(), sword_resources.end());

    // Bible Gateway resources.
    std::vector<std::string> bible_gateway_resources = resource_logic_bible_gateway_module_list_get();
    names.insert(names.end(), bible_gateway_resources.begin(), bible_gateway_resources.end());

    sort(names.begin(), names.end());

    return names;
}


std::string resource_logic_get_html(Webserver_Request& webserver_request,
                                    const std::string& resource, int book, int chapter, int verse,
                                    bool add_verse_numbers)
{
    // Determine the type of the resource.
    const bool is_bible = resource_logic_is_bible(resource);
    const bool is_usfm = resource_logic_is_usfm(resource);
    const bool is_external = resource_logic_is_external(resource);
    const bool is_lexicon = resource_logic_is_lexicon(resource);
    const bool is_sword = resource_logic_is_sword(resource);
    const bool is_bible_gateway = resource_logic_is_biblegateway(resource);
    const bool is_study_light = resource_logic_is_studylight(resource);
    const bool is_you_version = resource_logic_is_youversion(resource);
    const bool is_bible_study_tools = resource_logic_is_bible_study_tools(resource);
    const bool is_bible_server = resource_logic_is_bible_server(resource);
    const bool is_comparative = resource_logic_is_comparative(resource);
    const bool is_translated = resource_logic_is_translated(resource);

    // Handle a comparative resource.
    // This type of resource is special.
    // It is not one resource, but made out of two resources.
    // It fetches data from two resources and combines that into one.
    if (is_comparative)
    {
#if HAVE_CLOUD
        return resource_logic_cloud_get_comparison(webserver_request, resource, book, chapter, verse,
                                                   add_verse_numbers);
#endif
#if !HAVE_CLOUD
        return resource_logic_client_fetch_from_cloud_or_cache(resource, book, chapter, verse);
#endif
    }

    // Handle a translated resource.
    // This type of resource is special.
    // It consists of the other types of resources, as the base resource.
    // It gets that data, and then has that translated.
    if (is_translated)
    {
#if HAVE_CLOUD
        return resource_logic_cloud_get_translation(webserver_request, resource, book, chapter, verse,
                                                    add_verse_numbers);
#endif
#if !HAVE_CLOUD
        return resource_logic_client_fetch_from_cloud_or_cache(resource, book, chapter, verse);
#endif
    }

    Database_Mappings database_mappings;

    // Retrieve versification system of the active Bible.
    std::string bible = webserver_request.database_config_user()->get_bible();
    std::string bible_versification = database::config::bible::get_versification_system(bible);

    // Determine the versification system of the current resource.
    std::string resource_versification;
    if (is_bible or is_usfm)
    {
        resource_versification = database::config::bible::get_versification_system(bible);
    }
    else if (is_external)
    {
        resource_versification = resource_external_mapping(resource);
    }
    else if (is_lexicon)
    {
        resource_versification = database_mappings.original();
        if (resource == KJV_LEXICON_NAME) resource_versification = filter::string::english();
    }
    else if (is_sword)
    {
        resource_versification = filter::string::english();
    }
    else if (is_bible_gateway)
    {
        resource_versification = filter::string::english();
    }
    else if (is_study_light)
    {
        resource_versification = filter::string::english();
    }
    else if (is_you_version)
    {
        resource_versification = filter::string::english();
    }
    else if (is_bible_study_tools)
    {
        resource_versification = filter::string::english();
    }
    else if (is_bible_server)
    {
        resource_versification = filter::string::english();
    }
    else
    {
    }

    // If the resource versification system differs from the Bible's versification system,
    // map the focused verse of the Bible to a verse in the Resource.
    // There are resources without versification system: Do nothing about them.
    std::vector<Passage> passages;
    if ((bible_versification != resource_versification) && !resource_versification.empty())
    {
        passages = database_mappings.translate(bible_versification, resource_versification, book, chapter, verse);
    }
    else
    {
        passages.emplace_back("", book, chapter, std::to_string(verse));
    }

    // If there's been a mapping, the resource should include the verse number for clarity.
    if (passages.size() != 1) add_verse_numbers = true;
    for (const auto& passage : passages)
    {
        if (verse != filter::string::convert_to_int(passage.verse()))
        {
            add_verse_numbers = true;
        }
    }

    // Flag for whether to add the full passage (e.g. Matthew 1:1) to the text of that passage.
    bool add_passages_in_full = false;

    // Deal with user's preference whether to include related passages.
    if (webserver_request.database_config_user()->get_include_related_passages())
    {
        // Take the Bible's active passage and mapping, and translate that to the original mapping.
        std::vector<Passage> related_passages = database_mappings.translate(
            bible_versification, database_mappings.original(), book, chapter, verse);

        // Look for related passages.
        related_passages = related_logic_get_verses(related_passages);

        add_passages_in_full = !related_passages.empty();

        // If there's any related passages, map them to the resource's versification system.
        if (!related_passages.empty())
        {
            if (!resource_versification.empty())
            {
                if (resource_versification != database_mappings.original())
                {
                    passages.clear();
                    for (auto& related_passage : related_passages)
                    {
                        std::vector<Passage> mapped_passages = database_mappings.translate(
                            database_mappings.original(), resource_versification, related_passage.book(),
                            related_passage.chapter(), filter::string::convert_to_int(related_passage.verse()));
                        passages.insert(passages.end(), mapped_passages.begin(), mapped_passages.end());
                    }
                }
            }
        }
    }

    std::string html{};

    for (const auto& passage : passages)
    {
        std::string possible_included_passage;
        if (add_verse_numbers) possible_included_passage = passage.verse() + " ";
        if (add_passages_in_full) possible_included_passage = filter_passage_display(
            passage.book(), passage.chapter(), passage.verse()) + " ";
        html.append(possible_included_passage);
        html.append(resource_logic_get_verse(webserver_request, resource, passage.book(), passage.chapter(),
                                             filter::string::convert_to_int(passage.verse())));
    }

    return html;
}


// This is the most basic version that fetches the text of a $resource.
// It works on server and on client.
// It uses the cache.
std::string resource_logic_get_verse(Webserver_Request& webserver_request, const std::string& resource,
                                     int book, int chapter, int verse)
{
    std::string data{};

    // Determine the type of the current resource.
    const bool is_bible = resource_logic_is_bible(resource);
    const std::vector local_usfms{database::usfm_resources::get_resources()};
    const bool is_local_usfm = filter::string::in_array(resource, local_usfms);
    std::vector<std::string> remote_usfms{};
#if !HAVE_CLOUD
    remote_usfms = client_logic_usfm_resources_get();
#endif
    const bool is_remote_usfm = filter::string::in_array(resource, remote_usfms);
    const bool is_external = resource_logic_is_external(resource);
    const bool is_lexicon = resource_logic_is_lexicon(resource);
    const bool is_sword = resource_logic_is_sword(resource);
    const bool is_bible_gateway = resource_logic_is_biblegateway(resource);
    const bool is_study_light = resource_logic_is_studylight(resource);
    const bool is_you_version = resource_logic_is_youversion(resource);
    const bool is_bible_study_tools = resource_logic_is_bible_study_tools(resource);
    const bool is_bible_server = resource_logic_is_bible_server(resource);

    if (is_bible or is_local_usfm)
    {
        std::string chapter_usfm{};
        if (is_bible)
            chapter_usfm = database::bibles::get_chapter(resource, book, chapter);
        if (is_local_usfm) chapter_usfm = database::usfm_resources::get_usfm(resource, book, chapter);
        std::string verse_usfm = filter::usfm::get_verse_text(chapter_usfm, verse);
        std::string stylesheet = stylesv2::standard_sheet();
        Filter_Text filter_text = Filter_Text(resource);
        filter_text.html_text_standard = new HtmlText("");
        filter_text.add_usfm_code(verse_usfm);
        filter_text.run(stylesheet);
        data = filter_text.html_text_standard->get_inner_html();
    }
    else if (is_remote_usfm)
    {
        data = resource_logic_client_fetch_from_cloud_or_cache(resource, book, chapter, verse);
    }
    else if (is_external)
    {
#if !HAVE_CLOUD
        // A client fetches it from the cache or from the Cloud.
        data = resource_logic_client_fetch_from_cloud_or_cache(resource, book, chapter, verse);
#else
        // The server fetches it from the web, via the http cache.
        data.append(resource_external_cloud_fetch_cache_extract(resource, book, chapter, verse));
#endif
    }
    else if (is_lexicon)
    {
        data = lexicon_logic_get_html(webserver_request, resource, book, chapter, verse);
    }
    else if (is_sword)
    {
        const std::string sword_module = sword_logic_get_remote_module(resource);
        const std::string sword_source = sword_logic_get_source(resource);
        data = sword_logic_get_text(sword_source, sword_module, book, chapter, verse);
    }
    else if (is_bible_gateway)
    {
        data = resource_logic_bible_gateway_get(resource, book, chapter, verse);
    }
    else if (is_study_light)
    {
        data = resource_logic_study_light_get(resource, book, chapter, verse);
    }
    else if (is_you_version)
    {
        data = resource_logic_you_version_get(resource, book, chapter, verse);
    }
    else if (is_bible_study_tools)
    {
        data = resource_logic_bible_study_tools_get(resource, book, chapter, verse);
    }
    else if (is_bible_server)
    {
        data = resource_logic_bible_server_get(resource, book, chapter, verse);
    }
    else
    {
        // Nothing found.
    }

    // Any font size given in a paragraph style may interfere with the font size setting for the resources
    // as given in Bibledit. For that reason remove the class name from a paragraph style.
    for (unsigned int i = 0; i < 5; i++)
    {
        std::string fragment = "p class=\"";
        size_t pos = data.find(fragment);
        if (pos != std::string::npos)
        {
            size_t pos2 = data.find("\"", pos + fragment.length() + 1);
            if (pos2 != std::string::npos)
            {
                data.erase(pos + 1, pos2 - pos);
            }
        }
    }

    // NET Bible updates.
    data = filter::string::replace("<span class=\"s ", "<span class=\"", data);

    return data;
}


std::string resource_logic_cloud_get_comparison(Webserver_Request& webserver_request,
                                                std::string resource, int book, int chapter, int verse,
                                                bool add_verse_numbers)
{
    // This function gets passed the resource title only.
    // So get all resources and look for the one with this title.
    // And then get the additional properties belonging to this resource.
    std::string title, base, update, remove, replace;
    bool diacritics = false, casefold = false;
    std::vector<std::string> resources = database::config::general::get_comparative_resources();
    for (const auto& s : resources)
    {
        resource_logic_parse_comparative_resource(s, &title, &base, &update, &remove, &replace, &diacritics, &casefold);
        if (title == resource) break;
    }

    // Get the html of both resources to compare.
    base = resource_logic_get_html(webserver_request, base, book, chapter, verse, add_verse_numbers);
    update = resource_logic_get_html(webserver_request, update, book, chapter, verse, add_verse_numbers);

    // Clean all html elements away from the text to get a better and cleaner comparison.
    base = filter::string::html2text(base);
    update = filter::string::html2text(update);

    // It has been seen that one resource had a normal space, and the updated resource a non-breaking space.
    // In such a situation there was highlighting of differences between the two resources.
    // But with the eye one could not find any differences.
    // So the question would come up like:
    // Why does it highlight a difference while there seems to be no difference?
    // The solution is to convert types of non-breaking spaces to normal ones.
    base = filter::string::any_space_to_standard_space(base);
    update = filter::string::any_space_to_standard_space(update);

    // If characters are given to remove from the resources, handle that situation now.
    if (!remove.empty())
    {
        const std::vector<std::string> bits = filter::string::explode(remove, ' ');
        for (const auto& rem : bits)
        {
            if (rem.empty()) continue;
            base = filter::string::replace(rem, "", base);
            update = filter::string::replace(rem, "", update);
        }
    }

    // If search-and-replace sets are given to be applied to the resources, handle that now.
    if (!replace.empty())
    {
        std::vector<std::string> search_replace_sets = filter::string::explode(replace, ' ');
        for (auto search_replace_set : search_replace_sets)
        {
            std::vector<std::string> search_replace = filter::string::explode(search_replace_set, '=');
            if (search_replace.size() == 2)
            {
                std::string search_item = search_replace[0];
                if (search_item.empty()) continue;
                std::string replace_item = search_replace[1];
                base = filter::string::replace(search_item, replace_item, base);
                update = filter::string::replace(search_item, replace_item, update);
            }
        }
    }

    // When showing the difference between two Greek New Testaments,
    // one with diacritics and the other without diacritics.
    // there's a lot of flagging of difference, just because of the diacritics.
    // To handle such a situation, remove the diacritics.
    // Similarly to not mark small letters versus capitals as a difference, do case folding.
#if HAVE_ICU
    base = filter::string::icu_string_normalize(base, diacritics, casefold);
    update = filter::string::icu_string_normalize(update, diacritics, casefold);
#endif

    // Find the differences.
    std::string html = filter_diff_diff(base, update);
    return html;
}


std::string resource_logic_cloud_get_translation(Webserver_Request& webserver_request,
                                                 const std::string& resource,
                                                 int book, int chapter, int verse,
                                                 bool add_verse_numbers)
{
    // This function gets passed the resource title only.
    // So get all defined translated resources and look for the one with this title.
    // And then get the additional properties belonging to this resource.
    std::string title, original_resource, source_language, target_language;
    std::vector<std::string> resources = database::config::general::get_translated_resources();
    for (const auto& input : resources)
    {
        resource_logic_parse_translated_resource(input, &title, &original_resource, &source_language, &target_language);
        if (title == resource) break;
    }

    // Get the html of the resources to be translated.
    std::string original_text = resource_logic_get_html(webserver_request, original_resource, book, chapter, verse,
                                                        add_verse_numbers);
    // Clean all html elements away from the text to get a better and cleaner translation.
    original_text = filter::string::html2text(original_text);

    // If the original text is empty, do not even send it to Google Translate, for saving resources.
    if (original_text.empty()) return std::string();

    // Run it through Google Translate.
    auto [translation_success, translated_text, translation_error] = filter::google::translate(
        original_text, source_language.c_str(), target_language.c_str());

    // Done.
    if (translation_success) return translated_text;
    database::logs::log(translation_error);
    return "Failed to translate";
}


// This runs on the server.
// It gets the html or text contents for a $resource for serving it to a client.
std::string resource_logic_get_contents_for_client(const std::string& resource, int book, int chapter, int verse)
{
    // Determine the type of the current resource.
    const bool is_external = resource_logic_is_external(resource);
    const bool is_usfm = resource_logic_is_usfm(resource);
    const bool is_sword = resource_logic_is_sword(resource);
    const bool is_bible_gateway = resource_logic_is_biblegateway(resource);
    const bool is_study_light = resource_logic_is_studylight(resource);
    const bool is_you_version = resource_logic_is_youversion(resource);
    const bool is_bible_study_tools = resource_logic_is_bible_study_tools(resource);
    const bool is_bible_server = resource_logic_is_bible_server(resource);
    const bool is_comparative = resource_logic_is_comparative(resource);
    const bool is_translated = resource_logic_is_translated(resource);

    if (is_external)
    {
        // The server fetches it from the web.
        return resource_external_cloud_fetch_cache_extract(resource, book, chapter, verse);
    }

    if (is_usfm)
    {
        // Fetch from database and convert to html.
        std::string chapter_usfm = database::usfm_resources::get_usfm(resource, book, chapter);
        std::string verse_usfm = filter::usfm::get_verse_text(chapter_usfm, verse);
        std::string stylesheet = stylesv2::standard_sheet();
        Filter_Text filter_text = Filter_Text(resource);
        filter_text.html_text_standard = new HtmlText("");
        filter_text.add_usfm_code(verse_usfm);
        filter_text.run(stylesheet);
        return filter_text.html_text_standard->get_inner_html();
    }

    if (is_sword)
    {
        // Fetch it from a SWORD module.
        std::string sword_module = sword_logic_get_remote_module(resource);
        std::string sword_source = sword_logic_get_source(resource);
        return sword_logic_get_text(sword_source, sword_module, book, chapter, verse);
    }

    if (is_bible_gateway)
    {
        // The server fetches it from the web.
        return resource_logic_bible_gateway_get(resource, book, chapter, verse);
    }

    if (is_study_light)
    {
        // The server fetches it from the web.
        return resource_logic_study_light_get(resource, book, chapter, verse);
    }

    if (is_you_version)
    {
        // The server fetches it from the web.
        return resource_logic_you_version_get(resource, book, chapter, verse);
    }

    if (is_bible_study_tools)
    {
        // The server fetches it from the web.
        return resource_logic_bible_study_tools_get(resource, book, chapter, verse);
    }

    if (is_bible_server)
    {
        // The server fetches it from the web.
        return resource_logic_bible_server_get(resource, book, chapter, verse);
    }

    if (is_comparative)
    {
        // Handle a comparative resource.
        // This type of resource is special.
        // It is not one resource, but made out of two resources.
        // It fetches data from two resources and combines that into one.
        Webserver_Request webserver_request{};
        return resource_logic_cloud_get_comparison(webserver_request, resource, book, chapter, verse, false);
    }

    if (is_translated)
    {
        // Handle a translated resource.
        // This passes the resource title only
        Webserver_Request webserver_request;
        return resource_logic_cloud_get_translation(webserver_request, resource, book, chapter, verse, false);
    }

    // Nothing found.
    return translate("Bibledit Cloud could not locate this resource");
}


// The client runs this function to fetch a general resource $name from the Cloud,
// or from its local cache,
// and to update the local cache with the fetched content, if needed,
// and to return the requested content.
std::string resource_logic_client_fetch_from_cloud_or_cache(std::string resource, int book, int chapter, int verse)
{
    // Whether the client should cache this resource.
    bool cache = not filter::string::in_array(resource, client_logic_no_cache_resources_get());

    // Ensure that the cache for this resource exists on the client.
    if (cache && !database::cache::sql::exists(resource, book))
    {
        database::cache::sql::create(resource, book);
    }

    // If content is to be cached and the content exists in the cache, return that content.
    if (cache && database::cache::sql::exists(resource, book, chapter, verse))
    {
        return database::cache::sql::retrieve(resource, book, chapter, verse);
    }

    // Fetch this resource from Bibledit Cloud.
    std::string address = database::config::general::get_server_address();
    int port = database::config::general::get_server_port();
    if (!client_logic_client_enabled())
    {
        // If the client has not been connected to a cloud instance,
        // fetch the resource from the Bibledit Cloud demo.
        address = demo_address();
        port = demo_port();
    }

    const std::string url = filter_url_build_http_query(client_logic_url(address, port, sync_resources_url()), {
                                                            {"r", filter_url_url_encode(resource)},
                                                            {"b", std::to_string(book)},
                                                            {"c", std::to_string(chapter)},
                                                            {"v", std::to_string(verse)},
                                                        });
    std::string error{};
    std::string content = filter_url_http_get(url, error, false);

    // Cache the content under circumstances.
    if (cache)
    {
        if (database::cache::can_cache(error, content))
        {
            database::cache::sql::cache(resource, book, chapter, verse, content);
        }
    }
    if (!error.empty())
    {
        // Error: Log it, and add it to the contents.
        database::logs::log(resource, ":", error);
        content.append(error);
    }

    // Done.
    return content;
}


std::string resource_logic_yellow_divider()
{
    return "Yellow Divider";
}


std::string resource_logic_green_divider()
{
    return "Green Divider";
}


std::string resource_logic_blue_divider()
{
    return "Blue Divider";
}


std::string resource_logic_violet_divider()
{
    return "Violet Divider";
}


std::string resource_logic_red_divider()
{
    return "Red Divider";
}


std::string resource_logic_orange_divider()
{
    return "Orange Divider";
}


std::string resource_logic_rich_divider()
{
    return "Rich Divider";
}


bool resource_logic_parse_rich_divider(const std::string& input, std::string& title, std::string& link,
                                       std::string& foreground, std::string& background)
{
    title.clear();
    link.clear();
    foreground.clear();
    background.clear();
    std::vector<std::string> bits = filter::string::explode(input, '|');
    if (bits.size() != 5) return false;
    if (bits[0] != resource_logic_rich_divider()) return false;
    title = bits[1];
    link = bits[2];
    foreground = bits[3];
    background = bits[4];
    return true;
}


std::string resource_logic_assemble_rich_divider(const std::string &title, const std::string &link, const std::string &foreground,
                                                 const std::string &background)
{
    std::vector<std::string> bits = {resource_logic_rich_divider(), title, link, foreground, background};
    return filter::string::implode(bits, "|");
}


std::string resource_logic_get_divider(const std::string& resource)
{
    std::string title{};
    std::string link{};
    std::string foreground{};
    std::string background{};
    if (resource_logic_parse_rich_divider(resource, title, link, foreground, background))
    {
        // Trim whitespace.
        title = filter::string::trim(title);
        link = filter::string::trim(link);
        // Render a rich divider.
        if (title.empty()) title = link;
        // The $ influences the resource's embedding through Javascript.
        std::string html = "$";
        html.append(R"(<div class="width100 center" style="background-color:)");
        html.append(background);
        html.append(R"(;color:)");
        html.append(foreground);
        html.append(R"(;)");
        html.append(R"(">)");
        html.append(R"(<a href=")");
        html.append(link);
        html.append(R"(" target="_blank">)");
        html.append(title);
        html.append(R"(</a>)");
        html.append(R"()");
        html.append(R"()");
        html.append(R"(</div>)");
        return html;
    }
    else
    {
        // Render the standard fixed dividers.
        std::vector<std::string> bits = filter::string::explode(resource, ' ');
        std::string colour = filter::string::unicode_string_casefold(bits[0]);
        // The $ influences the resource's embedding through Javascript.
        std::string html = R"($<div class="divider" style="background-color:)" + colour + R"(">&nbsp;</div>)";
        return html;
    }
}


// In Cloud mode, this function wraps around http GET.
// It fetches existing content from the cache, and caches new content.
std::string resource_logic_web_or_cache_get(const std::string& url, std::string& error,
                                            const std::vector<std::pair<std::string, std::string>>& headers)
{
#if HAVE_CLOUD
    // On the Cloud, check if the URL is in the cache.
    if (database::cache::file::exists(url))
        return database::cache::file::get(url);
#endif

    // Fetch the URL from the network.
    error.clear();
    std::string html = filter_url_http_get(url, error, false, headers);

#if HAVE_CLOUD
    // In the Cloud, cache the response based on certain criteria.
    if (database::cache::can_cache(error, html))
        database::cache::file::put(url, html);
#endif

    // Done.
    return html;
}


// Returns the page type for the resource selector.
std::string resource_logic_selector_page(Webserver_Request& webserver_request)
{
    std::string page{webserver_request.query["page"]};
    return page;
}


// Returns the page which called the resource selector.
std::string resource_logic_selector_caller(Webserver_Request& webserver_request)
{
    std::string caller = resource_logic_selector_page(webserver_request);
    if (caller == "view") caller = "organize";
    if (caller == "consistency") caller = "../consistency/index";
    if (caller == "print") caller = "print";
    return caller;
}


std::string resource_logic_default_user_url()
{
    return "http://bibledit.org/resource-[book]-[chapter]-[verse].html";
}


// The YouVersion REST API does rate limiting.
// This facilitates backing off in case of rate limiting.
using backoff_clock = std::chrono::steady_clock;
static backoff_clock::time_point most_recent_rate_limit_moment {};
struct YouVersionRateLimitBackoffException {};
constexpr auto backoff_time = std::chrono::hours(4);
static void throw_if_backing_youversion_off () {
    // How long to back off is to be found experimentally.
    // When the backoff time was set to 30 minutes, it would start to cache a large book,
    // e.g. Ezekiel. It would do 38 chapters of Ezekiel, then run into rate limiting again.
    // The same after 30 minutes. The result was that it never would complete Ezekiel.
    // Next the backoff time was set to 1 hour: Made no difference.
    // Next the backoff time was set to 2 hours: Still the rate limit was not fully reset.
    // Set backoff time to 4 hours: ...
    if (backoff_clock::now() - most_recent_rate_limit_moment < backoff_time) {
        throw YouVersionRateLimitBackoffException();
    }
}


// This creates a resource database cache and runs in the Cloud.
void resource_logic_create_cache() {

    // Because clients usually request caches in a quick sequence,
    // the Cloud would start to cache several books in parallel.
    // This is undesired.
    // Here's some logic to ensure there's only one book at a time being cached.
    // It handles this by using an atomic flag to ensure only one cache creation is running at a time.
    static std::atomic<bool> resource_logic_create_cache_running {false};
    if (resource_logic_create_cache_running.exchange(true))
        return;
    struct FlagGuard {
        std::atomic<bool> &flag;
        ~FlagGuard() { flag = false; } // Guard out of scope: Flag is cleared.
    } guard{resource_logic_create_cache_running};

    // Get the signatures of the resources to cache.
    std::vector<std::string> signatures = database::config::general::get_resources_to_cache();

    try {
        // If there's nothing to cache, bail out.
        if (signatures.empty())
            return;

        // A signature is the resource title, then a space, and then the book number.
        // Remove this signature and store the remainder back into the configuration.
        std::string signature = signatures[0];
        signatures.erase(signatures.begin());
        database::config::general::set_resources_to_cache(signatures);
        const size_t pos = signature.find_last_of(' ');
        std::string resource = signature.substr(0, pos);
        int book = filter::string::convert_to_int(signature.substr(pos + 1));
        std::string bookname = database::books::get_english_from_id(static_cast<book_id>(book));

        // The YouVersion API does rate limiting, so do special handling for it.
        const bool is_you_version {resource_logic_is_youversion(resource)};
        if (is_you_version)
            throw_if_backing_youversion_off();

        // In case of a SWORD module, ensure it has been extracted.
        {
            const std::string sword_source = sword_logic_get_source(resource);
            const std::string sword_module = sword_logic_get_remote_module(resource);
            if (not sword_source.empty() and not sword_module.empty())
                if (not database::sword::exists(sword_module))
                    sword_logic_run_scheduled_module_extract(sword_source, sword_module);
        }

        // Database layout is per book: Create a database for this book.
        // An existing YouVersion database is kept, so its already cached content is not lost.
        if (not is_you_version or not database::cache::sql::exists(resource, book)) {
            database::cache::sql::remove(resource, book);
            database::cache::sql::create(resource, book);
        }

        Database_Versifications database_versifications;
        const std::vector<int> chapters = database_versifications.getMaximumChapters(book);
        for (const auto &chapter: chapters) {
            // The YouVersion REST API does not provide chapter 0, it gives an error, so skip it.
            if (is_you_version and chapter == 0)
                continue;
            database::logs::log<roles::consultant>("Caching", resource, " ", bookname, " ", chapter);

            // The verse numbers in the chapter.
            std::vector<int> verses = database_versifications.getMaximumVerses(book, chapter);

            // Iterate over the verses.
            for (auto &verse: verses) {
                // Special handling for YouVersion because of rate limiting.
                // If the verse is already cached, skip it.
                if (is_you_version)
                    if (database::cache::sql::exists(resource, book, chapter, verse))
                        continue;
                // Fetch the text for the passage.
                bool server_is_installing_module = false;
                bool server_is_updating = false;
                bool server_is_unavailable = false;
                int wait_iterations = 0;
                std::string html, error;
                do {
                    // Fetch the resource data.
                    html = resource_logic_get_contents_for_client(resource, book, chapter, verse);
                    // Check on errors.
                    server_is_installing_module = (html == sword_logic_installing_module_text());
                    if (server_is_installing_module) {
                        database::logs::log("Waiting while installing SWORD module:", resource);
                    }
                    server_is_updating = html.find("... upgrading ...") != std::string::npos;
                    if (server_is_updating) {
                        database::logs::log("Waiting while Cloud is upgrading itself");
                    }
                    // In case of server unavailability, wait a while, then try again.
                    server_is_unavailable = server_is_installing_module || server_is_updating;
                    if (server_is_unavailable) {
                        std::this_thread::sleep_for(std::chrono::seconds(60));
                        wait_iterations++;
                    }
                } while (server_is_unavailable && (wait_iterations < 5));

                // Cache the verse data, even if there's an error.
                // If it were not cached at, say, Leviticus, then the caching mechanism,
                // after restart, would always continue from that same book, from Leviticus,
                // and never finish. Therefore, something should be cached, even if it's an empty string.
                if (server_is_installing_module) html.clear();
                database::cache::sql::cache(resource, book, chapter, verse, html);
            }
        }

        // Done.
        database::cache::sql::ready(resource, book, true);
        database::logs::log<roles::consultant>("Completed caching", resource, " ", bookname);
    }
    catch (const YouVersionRateLimitBackoffException&) {
    }

    // If there's another resource database waiting to be cached, schedule it for caching.
    if (not signatures.empty())
        tasks::tasks_logic_queue(tasks::enums::task::cache_resources);
}


// Returns true if the resource can be installed locally.
bool resource_logic_can_cache(const std::string& resource)
{
    // Bibles are local already, cannot be installed.
    if (resource_logic_is_bible(resource)) return false;

    // Lexicons are local already, cannot be installed.
    if (resource_logic_is_lexicon(resource)) return false;

    // Dividers are local already, cannot be installed.
    if (resource_logic_is_divider(resource)) return false;

    // Remaining resources can be installed locally.
    return true;
}


// The path to the list of BibleGateway resources.
// It is stored in the client files area.
// Clients will download it from there.
std::string resource_logic_bible_gateway_module_list_path()
{
    return filter_url_create_root_path({database_logic_databases(), "client", "bible_gateway_modules.txt"});
}


// Refreshes the list of resources available from BibleGateway.
std::string resource_logic_bible_gateway_module_list_refresh()
{
    database::logs::log("Refresh BibleGateway resources");
    std::string path = resource_logic_bible_gateway_module_list_path();
    std::string error{};
    std::string html = filter_url_http_get("https://www.biblegateway.com/versions/", error, false);
    if (error.empty())
    {
        std::vector<std::string> resources{};
        html = filter::string::html_get_element(html, "select");
        pugi::xml_document document;
        document.load_string(html.c_str());
        pugi::xml_node select_node = document.first_child();
        for (pugi::xml_node option_node : select_node.children())
        {
            std::string cls = option_node.attribute("class").value();
            if (cls == "lang") continue;
            if (cls == "spacer") continue;
            std::string name = option_node.text().get();
            resources.push_back(name);
        }
        filter_url_file_put_contents(path, filter::string::implode(resources, "\n"));
        database::logs::log("Modules:", resources.size());
    }
    else
    {
        database::logs::log(error);
    }
    return error;
}


// Get the list of BibleGateway resources.
std::vector<std::string> resource_logic_bible_gateway_module_list_get()
{
    const std::string path = resource_logic_bible_gateway_module_list_path();
    const std::string contents = filter_url_file_get_contents(path);
    return filter::string::explode(contents, '\n');
}


std::string resource_logic_bible_gateway_book(int book)
{
    // Map Bibledit books to biblegateway.com books as used at the web service.
    std::map<int, std::string> mapping = {
        std::pair(1, "Genesis"),
        std::pair(2, "Exodus"),
        std::pair(3, "Leviticus"),
        std::pair(4, "Numbers"),
        std::pair(5, "Deuteronomy"),
        std::pair(6, "Joshua"),
        std::pair(7, "Judges"),
        std::pair(8, "Ruth"),
        std::pair(9, "1 Samuel"),
        std::pair(10, "2 Samuel"),
        std::pair(11, "1 Kings"),
        std::pair(12, "2 Kings"),
        std::pair(13, "1 Chronicles"),
        std::pair(14, "2 Chronicles"),
        std::pair(15, "Ezra"),
        std::pair(1, "Genesis"),
        std::pair(1, "Genesis"),
        std::pair(1, "Genesis"),
        std::pair(16, "Nehemiah"),
        std::pair(17, "Esther"),
        std::pair(18, "Job"),
        std::pair(19, "Psalms"),
        std::pair(20, "Proverbs"),
        std::pair(21, "Ecclesiastes"),
        std::pair(22, "Song of Solomon"),
        std::pair(23, "Isaiah"),
        std::pair(24, "Jeremiah"),
        std::pair(25, "Lamentations"),
        std::pair(26, "Ezekiel"),
        std::pair(27, "Daniel"),
        std::pair(28, "Hosea"),
        std::pair(29, "Joel"),
        std::pair(30, "Amos"),
        std::pair(31, "Obadiah"),
        std::pair(32, "Jonah"),
        std::pair(33, "Micah"),
        std::pair(34, "Nahum"),
        std::pair(35, "Habakkuk"),
        std::pair(36, "Zephaniah"),
        std::pair(37, "Haggai"),
        std::pair(38, "Zechariah"),
        std::pair(39, "Malachi"),
        std::pair(40, "Matthew"),
        std::pair(41, "Mark"),
        std::pair(42, "Luke"),
        std::pair(43, "John"),
        std::pair(44, "Acts"),
        std::pair(45, "Romans"),
        std::pair(46, "1 Corinthians"),
        std::pair(47, "2 Corinthians"),
        std::pair(48, "Galatians"),
        std::pair(49, "Ephesians"),
        std::pair(50, "Philippians"),
        std::pair(51, "Colossians"),
        std::pair(52, "1 Thessalonians"),
        std::pair(53, "2 Thessalonians"),
        std::pair(54, "1 Timothy"),
        std::pair(55, "2 Timothy"),
        std::pair(56, "Titus"),
        std::pair(57, "Philemon"),
        std::pair(58, "Hebrews"),
        std::pair(59, "James"),
        std::pair(60, "1 Peter"),
        std::pair(61, "2 Peter"),
        std::pair(62, "1 John"),
        std::pair(63, "2 John"),
        std::pair(64, "3 John"),
        std::pair(65, "Jude"),
        std::pair(66, "Revelation")
    };
    return filter_url_url_encode(mapping[book]);
}


std::string resource_external_convert_book_studylight(int book)
{
    // Map Bibledit books to biblehub.com books.
    std::map<int, std::string> mapping = {
        std::pair(1, "genesis"),
        std::pair(2, "exodus"),
        std::pair(3, "leviticus"),
        std::pair(4, "numbers"),
        std::pair(5, "deuteronomy"),
        std::pair(6, "joshua"),
        std::pair(7, "judges"),
        std::pair(8, "ruth"),
        std::pair(9, "1-samuel"),
        std::pair(10, "2-samuel"),
        std::pair(11, "1-kings"),
        std::pair(12, "2-kings"),
        std::pair(13, "1-chronicles"),
        std::pair(14, "2-chronicles"),
        std::pair(15, "ezra"),
        std::pair(16, "nehemiah"),
        std::pair(17, "esther"),
        std::pair(18, "job"),
        std::pair(19, "psalms"),
        std::pair(20, "proverbs"),
        std::pair(21, "ecclesiastes"),
        std::pair(22, "song-of-solomon"),
        std::pair(23, "isaiah"),
        std::pair(24, "jeremiah"),
        std::pair(25, "lamentations"),
        std::pair(26, "ezekiel"),
        std::pair(27, "daniel"),
        std::pair(28, "hosea"),
        std::pair(29, "joel"),
        std::pair(30, "amos"),
        std::pair(31, "obadiah"),
        std::pair(32, "jonah"),
        std::pair(33, "micah"),
        std::pair(34, "nahum"),
        std::pair(35, "habakkuk"),
        std::pair(36, "zephaniah"),
        std::pair(37, "haggai"),
        std::pair(38, "zechariah"),
        std::pair(39, "malachi"),
        std::pair(40, "matthew"),
        std::pair(41, "mark"),
        std::pair(42, "luke"),
        std::pair(43, "john"),
        std::pair(44, "acts"),
        std::pair(45, "romans"),
        std::pair(46, "1-corinthians"),
        std::pair(47, "2-corinthians"),
        std::pair(48, "galatians"),
        std::pair(49, "ephesians"),
        std::pair(50, "philippians"),
        std::pair(51, "colossians"),
        std::pair(52, "1-thessalonians"),
        std::pair(53, "2-thessalonians"),
        std::pair(54, "1-timothy"),
        std::pair(55, "2-timothy"),
        std::pair(56, "titus"),
        std::pair(57, "philemon"),
        std::pair(58, "hebrews"),
        std::pair(59, "james"),
        std::pair(60, "1-peter"),
        std::pair(61, "2-peter"),
        std::pair(62, "1-john"),
        std::pair(63, "2-john"),
        std::pair(64, "3-john"),
        std::pair(65, "jude"),
        std::pair(66, "revelation")
    };
    return mapping[book];
}


struct bible_gateway_walker : pugi::xml_tree_walker
{
    bool skip_next_text = false;
    bool parsing = true;
    std::string text{};
    std::vector<std::string> footnotes{};

    bool for_each(pugi::xml_node& node) override
    {
        // Details of the current node.
        std::string classname = node.attribute("class").value();
        std::string nodename = node.name();

        // At the end of the verse, there's this:
        // Read full chapter.
        if (classname == "full-chap-link")
        {
            parsing = false;
            return true;
        }

        // Do not include the verse number with the Bible text.
        if (classname == "versenum")
        {
            skip_next_text = true;
            return true;
        }

        // Add spaces instead of new lines.
        if (nodename == "p") if (parsing) text.append(" ");
        if (nodename == "br") if (parsing) text.append(" ");

        // Include node's text content.
        if (parsing)
        {
            if (!skip_next_text)
            {
                text.append(node.value());
            }
            skip_next_text = false;
        }

        // Fetch the foonote(s) relevant to this verse.
        // <sup data-fn='#fen-TLB-20531a' class='footnote' data-link=......
        if (parsing && (classname == "footnote"))
        {
            std::string data_fn = node.attribute("data-fn").value();
            footnotes.push_back(data_fn);
        }

        // Continue parsing.
        return true;
    }
};


// Get the clean text of a passage of a BibleGateway resource.
std::string resource_logic_bible_gateway_get(std::string resource, int book, int chapter, int verse)
{
    std::string result{};
#if HAVE_CLOUD
    // Convert the resource name to a resource abbreviation for biblegateway.com.
    size_t pos = resource.find_last_of('(');
    if (pos != std::string::npos)
    {
        pos++;
        resource.erase(0, pos);
        pos = resource.find_last_of(')');
        if (pos != std::string::npos)
        {
            resource.erase(pos);
            // Assemble the URL to fetch the chapter.
            std::string bookname = resource_logic_bible_gateway_book(book);
            std::string url = "https://www.biblegateway.com/passage/?search=" + bookname + "+" + std::to_string(chapter)
                + ":" + std::to_string(verse) + "&version=" + resource;
            // Fetch the html.
            std::string error{};
            std::string html = resource_logic_web_or_cache_get(url, error);
            // Remove the html that precedes the relevant verses content.
            pos = html.find("<div class=\"passage-text\">");
            if (pos != std::string::npos)
            {
                html.erase(0, pos);
                // Load the remaining html into the XML parser.
                // The parser will given an error about Start-end tags mismatch.
                // The parser will also give the location where this mismatch occurs first.
                // The location where the mismatch occurs indicates the end of the relevant verses content.
                {
                    pugi::xml_document document;
                    pugi::xml_parse_result parse_result = document.load_string(
                        html.c_str(), pugi::parse_default | pugi::parse_fragment);
                    if (parse_result.offset > 10)
                    {
                        const auto pos2 = static_cast<size_t>(parse_result.offset - 2);
                        html.erase(pos2);
                    }
                }
                // Parse the html fragment into a DOM.
                std::string verse_s = std::to_string(verse);
                pugi::xml_document document;
                document.load_string(html.c_str());
                // There can be cross-references in the html.
                // These result in e.g. "A" or "B" scattered through the final text.
                // So remove these.
                // Sample cross-reference XML:
                // <sup class='crossreference' data-cr='#cen-NASB-30388A'  data-link='(&lt;a href=&quot;#cen-NASB-30388A&quot; title=&quot;See cross-reference A&quot;&gt;A&lt;/a&gt;)'>(<a href="#cen-NASB-30388A" title="See cross-reference A">A</a>)</sup>
                {
                    std::string selector = "//sup[@class='crossreference']";
                    pugi::xpath_node_set nodeset = document.select_nodes(selector.c_str());
                    for (auto xrefnode : nodeset) xrefnode.node().parent().remove_child(xrefnode.node());
                }
                // Start parsing for actual text.
                pugi::xml_node passage_text_node = document.first_child();
                pugi::xml_node passage_wrap_node = passage_text_node.first_child();
                pugi::xml_node passage_content_node = passage_wrap_node.first_child();
                bible_gateway_walker walker{};
                passage_content_node.traverse(walker);
                result.append(walker.text);
                // Adding text of the footnote(s) if any.
                for (auto footnote_id : walker.footnotes)
                {
                    if (footnote_id.empty()) continue;
                    // Example footnote ID is: #fen-TLB-20531a
                    // Remove the #.
                    footnote_id.erase(0, 1);
                    // XPath selector.
                    // <li id="fen-TLB-20531a"><a href="#en-TLB-20531" title="Go to Matthew 1:17">Matthew 1:17</a> <span class='footnote-text'><i>These are fourteen,</i> literally, “So all the generations from Abraham unto David are fourteen.”</span></li>
                    std::string selector = "//li[@id='" + footnote_id + "']/span[@class='footnote-text']";
                    pugi::xpath_node xpath = document.select_node(selector.c_str());
                    if (xpath)
                    {
                        std::stringstream ss{};
                        xpath.node().print(ss, "", pugi::format_raw);
                        std::string selected_html = ss.str();
                        std::string footnote_text = filter::string::html2text(selected_html);
                        result.append("<br>Note: ");
                        result.append(footnote_text);
                    }
                }
            }
        }
    }
    result = filter::string::replace(filter::string::unicode_non_breaking_space_entity(), " ", result);
    result = filter::string::replace(" ", " ", result); // Make special space visible.
    result = filter::string::collapse_whitespace(result);
    result = filter::string::trim(result);
#endif
#if !HAVE_CLOUD
    result = resource_logic_client_fetch_from_cloud_or_cache(resource, book, chapter, verse);
#endif
    return result;
}


// The path to the list of StudyLight resources.
// It is stored in the client files area.
// Clients will download it from there.
std::string resource_logic_study_light_module_list_path()
{
    return filter_url_create_root_path({database_logic_databases(), "client", "study_light_modules.txt"});
}


// Refreshes the list of resources available from StudyLight.
std::string resource_logic_study_light_module_list_refresh()
{
    database::logs::log("Refresh StudyLight resources");
    std::string path{resource_logic_study_light_module_list_path()};
    std::string error{};
    std::string html = filter_url_http_get("https://www.studylight.org/commentaries/eng.html", error, false);
    if (error.empty())
    {
        std::vector<std::string> resources;
        // Example commentary fragment:
        // <a href="//www.studylight.org/commentaries/eng/nlp.html"><desktop>Neale and Littledale's Commentary on the Psalms from Primitive and Mediaeval Writers</desktop><mobile>Neale &amp; Littledale on the Psalms</mobile></a>
        // Match on the link itself, not on CSS classes, which change when the website is redesigned.
        // The protocol-relative "//www..." prefix skips the menu links, which look like "/commentaries/eng/...".
        const std::string start = R"(<a href="//www.studylight.org/commentaries/eng/)";
        const std::string middle = R"(.html">)";
        const std::string end = "</a>";
        size_t pos = 0;
        while ((pos = html.find(start, pos)) != std::string::npos)
        {
            pos += start.size();
            const size_t middle_pos = html.find(middle, pos);
            if (middle_pos == std::string::npos) break;
            const std::string abbreviation = html.substr(pos, middle_pos - pos);
            pos = middle_pos + middle.size();
            const size_t end_pos = html.find(end, pos);
            if (end_pos == std::string::npos) break;
            std::string name = html.substr(pos, end_pos - pos);
            pos = end_pos + end.size();
            // Keep the short (mobile) name.
            filter::string::replace_between(name, "<desktop>", "</desktop>", std::string());
            name = filter::string::replace("<mobile>", {}, name);
            name = filter::string::replace("</mobile>", {}, name);
            name = filter::string::replace("&amp;", "&", name);
            resources.push_back(name + " (studylight-" + abbreviation + ")");
        }
        // Store the resources in a file.
        // If nothing was found, the page layout has changed: keep the existing list.
        if (resources.empty())
            error = "No StudyLight commentaries found";
        else
            filter_url_file_put_contents(path, filter::string::implode(resources, "\n"));
        // Done.
        database::logs::log("Modules:", resources.size());
    }
    if (not error.empty())
    {
        database::logs::log(error);
    }
    return error;
}


// Get the list of StudyLight resources.
std::vector<std::string> resource_logic_study_light_module_list_get()
{
    std::string path = resource_logic_study_light_module_list_path();
    std::string contents = filter_url_file_get_contents(path);
    return filter::string::explode(contents, '\n');
}


// Get the slightly formatted of a passage of a StudyLight resource.
std::string resource_logic_study_light_get(std::string resource, int book, int chapter, int verse)
{
    std::string result{};

#if HAVE_CLOUD
    // Transform the full name to the abbreviation for the website, e.g.:
    // "Adam Clarke Commentary (acc)" becomes "acc".
    size_t pos = resource.find_last_of('(');
    if (pos == std::string::npos) return std::string();
    resource.erase(0, pos + 1);
    pos = resource.find(')');
    if (pos == std::string::npos) return std::string();
    resource.erase(pos);

    // The resource abbreviation might look like this:
    // studylight-eng/bnb
    // Also remove that "studylight-" bit.
    resource.erase(0, 11);

    // Example URL: https://www.studylight.org/commentaries/eng/acc/revelation-1.html
    std::string url{};
    url.append("https://www.studylight.org/commentaries/");
    url.append(resource + "/");
    url.append(resource_external_convert_book_studylight(book));
    url.append("-" + std::to_string(chapter) + ".html");

    // Get the html from the server.
    std::string error{};
    std::string html = resource_logic_web_or_cache_get(url, error);

    // It appears that the html from this website is not well-formed.
    // It cannot be loaded as an XML document without errors and missing text.
    // Therefore, the html is tidied first.
    //  html = filter::string::fix_invalid_html_gumbo (html);
    html = filter::string::fix_invalid_html_tidy(html);

    // Where to start (updated over time).
    //  std::string start_key = R"(<div class="ptb10">)";
    //  start_key = R"(<h3 class="commentaries-entry-number">)";
    //  start_key = R"(<body )";
    //  const std::vector <int> class_lightgrey_book {
    //    23, // Isaiah
    //    27, // Daniel
    //    52, // 1 Thessalonians
    //    53, // 2 Thessalonians
    //    54, // 1 Timothy
    //    58, // Hebrews
    //  };
    //  if (filter::string::in_array(book, class_lightgrey_book)) {
    //    start_key = R"(<div class="tl-lightgrey ptb10">)";
    //  }
    //  pos = html.find(start_key);
    //  if (pos != std::string::npos) html.erase (0, pos);

    // Parse the html into a DOM.
    std::string verse_s{std::to_string(verse)};
    pugi::xml_document document{};
    pugi::xml_parse_result parse_result = document.load_string(html.c_str());
    pugixml_utils_error_logger(&parse_result, html);

    // Example verse indicator within the XML:
    // <a name="verses-2-10"></a>
    // <a name="verse-2"></a>
    std::string selector1 = "//a[contains(@name,'verses-" + std::to_string(verse) + "-')]";
    std::string selector2 = "//a[@name='verse-" + std::to_string(verse) + "']";
    std::string selector = selector1 + "|" + selector2;
    pugi::xpath_node_set nodeset = document.select_nodes(selector.c_str());
    nodeset.sort();
    for (pugi::xpath_node xpathnode : nodeset)
    {
        pugi::xml_node h3_node = xpathnode.node().parent();
        pugi::xml_node div_node = h3_node.parent();
        std::stringstream ss{};
        div_node.print(ss, "", pugi::format_raw);
        result.append(ss.str());
    }
#endif

#if !HAVE_CLOUD
    result = resource_logic_client_fetch_from_cloud_or_cache(resource, book, chapter, verse);
#endif

    return result;
}


std::string resource_logic_easy_english_bible_name()
{
    return "Easy English Bible Commentary";
}


// Given a book number and a chapter,
// this returns 0 to 2 parts of the URL that will contain the relevant text.
std::vector<std::string> resource_logic_easy_english_bible_pages(int book, int chapter)
{
    switch (book)
    {
    case 1: return {"genesis-lbw", "genesis-mwks-lbw"}; // Genesis.
    case 2: // Exodus.
        if (chapter <= 11) return {"exodus-1-13-im-lbw", "exodus-1-18-lbw"};
        if (chapter <= 18) return {"exodus-14-18-im-lbw", "exodus-1-18-lbw"};
        if (chapter <= 31) return {"exodus-19-31-im-lbw", "exodus-19-40-lbw"};
        if (chapter <= 40) return {"exodus-32-40-im-lbw", "exodus-19-40-lbw"};
        break;
    case 3: return {"leviticus-lbw"}; // Leviticus.
    case 4: return {"numbers-lbw"}; // Numbers.
    case 5: return {"deuteronomy-im-lbw", "deuteronomy-lbw"}; // Deuteronomy.
    case 6: return {"joshua-lbw"}; // Joshua.
    case 7: return {"judges-lbw"}; // Judges.
    case 8: return {"ruth-law", "ruth-lbw"}; // Ruth.
    case 9: return {"1sam-lbw"}; // 1 Samuel.
    case 10: return {"2samuel-lbw"}; // 2 Samuel.
    case 11: return {"1kings-lbw"}; // 1 Kings.
    case 12: return {"2kings-lbw"}; // 2 Kings.
    case 13: return {"1chronicles-lbw"}; // 1 Chronicles.
    case 14: // 2 Chronicles.
        if (chapter <= 9) return {"2chronicles-1-9-lbw"};
        return {"2chronicles-10-36-lbw"};
    case 15: return {"ezra-lbw"}; // Ezra.
    case 16: return {"nehemiah-lbw"}; // Nehemiah.
    case 17: return {"esther-lbw"}; // Esther.
    case 18: return {"job-lbw"}; // Job.
    case 19: // Psalms.
        {
            std::string number = filter::string::fill(std::to_string(chapter), 3, '0');
            return {"psalm" + number + "-taw"};
        }
    case 20: return {"proverbs-lbw"}; // Proverbs.
    case 21: return {"ecclesiastes-lbw"}; // Ecclesiastes.
    case 22: return {
            "song-of-songs-lbw",
            "songsolomon-lbw",
            "songsolomon-mk-lbw",
            "song-of-songs-sr-law"
        }; // Song of Solomon.
    case 23: // Isaiah.
        if (chapter <= 6) return {"isaiah1-6-gc-lbw", "isaiah1-9-lbw-nh"};
        if (chapter <= 9) return {"isaiah7-12-gc-lbw", "isaiah1-9-lbw-nh"};
        if (chapter <= 12) return {"isaiah7-12-gc-lbw", "isaiah10-20-lbw-nh"};
        if (chapter <= 20) return {"isaiah13-23-gc-lbw", "isaiah10-20-lbw-nh"};
        if (chapter <= 23) return {"isaiah13-23-gc-lbw", "isaiah21-30-lbw-nh"};
        if (chapter <= 27) return {"isaiah24-27-gc-lbw", "isaiah21-30-lbw-nh"};
        if (chapter <= 30) return {"isaiah28-33-gc-lbw", "isaiah21-30-lbw-nh"};
        if (chapter <= 33) return {"isaiah28-33-gc-lbw", "isaiah31-39-lbw-nh"};
        if (chapter <= 39) return {"isaiah34-40-gc-lbw", "isaiah31-39-lbw-nh"};
        if (chapter <= 40) return {"isaiah34-40-gc-lbw", "isaiah40-48-lbw-nh"};
        if (chapter <= 48) return {"isaiah41-55-gc-lbw", "isaiah40-48-lbw-nh"};
        if (chapter <= 55) return {"isaiah41-55-gc-lbw", "isaiah49-57-lbw-nh"};
        if (chapter <= 57) return {"isaiah56-66-gc-lbw", "isaiah49-57-lbw-nh"};
        return {"isaiah56-66-gc-lbw", "isaiah58-66-lbw-nh"};
    case 24: // Jeremiah.
        if (chapter <= 10) return {"jeremiah1-10-lbw"};
        if (chapter <= 20) return {"jeremiah11-20-lbw"};
        if (chapter <= 33) return {"jeremiah21-33-lbw"};
        if (chapter <= 39) return {"jeremiah34-39-lbw"};
        if (chapter <= 44) return {"jeremiah40-44-lbw"};
        return {"jeremiah45-52-lbw"};
    case 25: return {"lam-lbw"}; // Lamentations.
    case 26: // Ezekiel.
        if (chapter <= 24) return {"ezekiel1-24-lbw"};
        if (chapter <= 39) return {"ezekiel25-39-lbw"};
        return {"ezekiel40-48-lbw", "ezekiel40-48-ks-lbw"};
    case 27: return {"dan-lbw"}; // Daniel.
    case 28: return {"hosea-lbw"}; // Hosea.
    case 29: return {"joel-lbw"}; // Joel.
    case 30: return {"amos-lbw"}; // Amos.
    case 31: return {"obad-lbw"}; // Obadiah.
    case 32: return {"jonah-lbw"}; // Jonah.
    case 33: return {"micah-lbw"}; // Micah.
    case 34: return {"nahum-lbw"}; // Nahum.
    case 35: return {"habakkuk-gc"}; // Habakkuk.
    case 36: return {"zephaniah-gc"}; // Zephaniah.
    case 37: return {"haggai-law"}; // Haggai.
    case 38: return {"zechariah-lbw"}; // Zechariah.
    case 39: return {"malachi-lbw"}; // Malachi.
    case 40: // Matthew.
        if (chapter <= 4) return {"matthew1-4-im-lbw", "matthew-lbw"};
        if (chapter <= 13) return {"matthew4-13-im-lbw", "matthew-lbw"};
        if (chapter <= 20) return {"matthew14-20-im-lbw", "matthew-lbw"};
        return {"matthew21-28-im-lbw", "matthew-lbw"};
    case 41: return {"mark-ks", "mark-lbw"}; // Mark.
    case 42: // Luke.
        if (chapter <= 4) return {"luke1-4-im-lbw", "luke4-9-im-lbw", "luke-lbw"};
        if (chapter <= 9) return {"luke4-9-im-lbw", "luke9-19-im-lbw", "luke-lbw"};
        if (chapter <= 19) return {"luke9-19-im-lbw", "luke19-21-im-lbw", "luke-lbw"};
        if (chapter <= 21) return {"luke19-21-im-lbw", "luke-lbw"};
        return {"luke22-24-im-lbw", "luke-lbw"};
    case 43: return {"john-ma-lbw"}; // John.
    case 44: return {"acts-lbw"}; // Acts.
    case 45: return {"romans-lbw"}; // Romans.
    case 46: return {"1-corinthians-lbw"}; // 1 Corinthians.
    case 47: return {"2corinthians-lbw"}; // 2 Corinthians.
    case 48: return {"galatians-rr-lbw", "galatians-lbw"}; // Galatians.
    case 49: return {"eph-lbw"}; // Ephesians.
    case 50: return {"philippians-lbw"}; // Philippians.
    case 51: return {"col-lbw"}; // Colossians.
    case 52: return {"1thess-lbw"}; // 1 Thessalonians.
    case 53: return {"2thess-lbw"}; // 2 Thessalonians.
    case 54: return {"1tim-lbw"}; // 1 Timothy.
    case 55: return {"2tim-lbw"}; // 2 Timothy.
    case 56: return {"titus-lbw"}; // Titus.
    case 57: return {"phm-lbw"}; // Philemon.
    case 58: return {"hebrews-lbw"}; // Hebrews.
    case 59: return {"james-lbw"}; // James.
    case 60: return {"1peter-lbw"}; // 1 Peter.
    case 61: return {"2peter-lbw"}; // 2 Peter.
    case 62: return {"1john-lbw"}; // 1 John.
    case 63: return {"2john-lbw"}; // 2 John.
    case 64: return {"3john-lbw"}; // 3 John.
    case 65: return {"jude-lbw", "jude-nh-lbw"}; // Jude.
    case 66: return {"revelation-lbw"}; // Revelation.
    default: return {};
    }
    return {};
}


struct easy_english_bible_walker : pugi::xml_tree_walker
{
    std::string text{};

    bool for_each(pugi::xml_node& node) override
    {
        // Handle this node if it's a text node.
        if (node.type() == pugi::node_pcdata)
        {
            std::string fragment = node.value();
            fragment = filter::string::replace("\n", " ", fragment);
            text.append(fragment);
        }
        // Continue parsing.
        return true;
    }
};


// Get the slightly formatted of a passage of a Easy English Bible Commentary.
std::string resource_logic_easy_english_bible_get(int book, int chapter, int verse)
{
    // First handle the easier part:
    // The client will fetch the data from the Cloud.
#if !HAVE_CLOUD
    std::string resource = resource_logic_easy_english_bible_name();
    return resource_logic_client_fetch_from_cloud_or_cache(resource, book, chapter, verse);
#endif

    // Now handle the Cloud part: Fetch and parse the text.
#if HAVE_CLOUD

    // The combined text result taken from the commentary.
    std::string result{};

    // This resource may have one or more commentaries per book.
    // This means that the URLs may be one or more.
    std::vector<std::string> urls{};
    {
        std::vector<std::string> pages = resource_logic_easy_english_bible_pages(book, chapter);
        for (const auto& page : pages)
        {
            // Example URL: https://www.easyenglish.bible/bible-commentary/matthew-lbw.htm
            std::string url = "https://www.easyenglish.bible/bible-commentary/";
            // Handle the special URL for the Psalms:
            if (book == 19) url = "https://www.easyenglish.bible/psalms/";
            url.append(page);
            url.append(".htm");
            urls.push_back(url);
        }
    }

    // Handle the possible URLs.
    for (const auto& url : urls)
    {
        // Flag for whether the current paragraph contains the desired passage.
        bool near_passage{false};
        // Flag for whether the current paragraph is for the exact verse number.
        bool at_passage{false};

        // Get the html from the server.
        std::string error{};
        std::string html = resource_logic_web_or_cache_get(url, error);

        // It appears that the html from this website is not well-formed.
        // It cannot be loaded as an XML document without errors and missing text.
        // Therefore, the html is tidied first.
        html = filter::string::fix_invalid_html_gumbo(html);

        // The html from this website requires further cleaning.
        // One issue is that instead of  class="Section1"  it has  class=Section1
        // Notice the missing quotes around the class name.
        // Call libtidy to further tidy this heml up.
        html = filter::string::fix_invalid_html_tidy(html);

        // The document has one main div like this:
        // <div class="Section1">
        // Or: <div class="WordSection1"> like in Exodus.
        size_t pos = html.find(R"(<div class="Section1">)");
        if (pos == std::string::npos)
        {
            pos = html.find(R"(<div class="WordSection1">)");
        }
        if (pos != std::string::npos) html.erase(0, pos);

        // Parse the html into a DOM.
        pugi::xml_document document{};
        document.load_string(html.c_str());

        // The document has one main div like this:
        // <div class="Section1">
        // Or: <div class="WordSection1"> like in Exodus.
        // That secion has many children all containing one paragraph of text.
        std::string selector = "//div[contains(@class, 'Section1')]";
        pugi::xpath_node xnode = document.select_node(selector.c_str());
        pugi::xml_node div_node = xnode.node();

        // Iterate over the paragraphs of text and process them.
        for (auto paragraph_node : div_node.children())
        {
            // Assemble the text by iterating over all child text nodes.
            easy_english_bible_walker tree_walker{};
            paragraph_node.traverse(tree_walker);

            // Clean the text and skip empty text.
            std::string paragraph = filter::string::trim(tree_walker.text);
            if (paragraph.empty()) continue;

            // Check for whether the chapter indicates that
            // the parser is now at the chapter that may contain the passage to look for.

            // Special case for the Psalms: There's one chapter per URL.
            // So it's always "near the passage" so to say.
            // Same for the one-chapter books.
            if ((book == 19) || (book == 57) || (book == 63) || (book == 64) || (book == 65))
            {
                near_passage = true;
            }
            else
            {
                // Handle e.g. "Chapter 1" all on one line.
                if (resource_logic_easy_english_bible_handle_chapter_heading(
                    paragraph, chapter, near_passage, at_passage))
                {
                    // It was handled, skip any further processing of this line.
                    continue;
                }

                // Handle a heading that contains the passages it covers.
                if (resource_logic_easy_english_bible_handle_passage_heading(
                    paragraph, chapter, verse, near_passage, at_passage))
                {
                    // It was handled, skip any further processing of this line.
                    continue;
                }
            }

            // Handle the situation that this paragraph contains the passage to be looked for.
            if (near_passage)
            {
                // Check whether the parser is right at the desired passage.
                resource_logic_easy_english_bible_handle_verse_marker(paragraph, verse, at_passage);

                // If at the correct verse, check whether the paragraph starts with "v".
                // Like in "v20".
                // Such text is canonical text, and is not part of the commentary.
                if (at_passage)
                {
                    if (paragraph.find('v') == 0) at_passage = false;
                }

                // Another situation occurs in Judges and likely other books.
                // That book does not have paragraphs starting with "Verse".
                // In that case the verse is found if e.g. "v12" is in the text.
                // But in Psalms this confuses things again.
                if (!at_passage)
                {
                    if (book != 19)
                    {
                        std::string tag = "v" + std::to_string(verse);
                        if (paragraph.find(tag) != std::string::npos)
                        {
                            at_passage = true;
                            continue;
                        }
                    }
                }

                // If still at the correct verse, add the contents.
                if (at_passage)
                {
                    // The html from this website is encoded as charset=windows-1252.
                    // Convert that to UTF0-8.
                    paragraph = filter::string::convert_windows1252_to_utf8(paragraph);
                    // Add this paragraph to the resulting text.
                    result.append("<p>");
                    result.append(paragraph);
                    result.append("</p>");
                }
            }
        }
    }

    // Done.
    return result;

#endif
}


bool resource_logic_easy_english_bible_handle_chapter_heading(const std::string& paragraph,
                                                              int chapter,
                                                              bool& near_passage,
                                                              bool& at_passage)
{
    // Handle one type of commentary structure.
    // An example is Genesis.
    // That book is divided up into chapters.
    // It has headings like "Chapter 1", and so on.
    // There may be paragraph with normal text that also have "Chapter " at the start.
    // Skip those as these are not the desired markers.
    // In the book of Proverbs, the chapters are marked like this:
    // Proverbs chapter 30
    // The above is 19 characters long, so set the limit slightly higher.
    if (paragraph.length() <= 25)
    {
        if (paragraph.find("Proverbs chapter") == 0)
        {
            std::string tag = "Proverbs chapter " + std::to_string(chapter);
            near_passage = (paragraph == tag);
            if (near_passage)
            {
                // If this paragraph contains a passage, it likely is a heading.
                // Skip those, do not include them.
                // And clear any flag that the exact current verse is there.
                at_passage = false;
                // The heading was handled.
                return true;
            }
        }
        if (paragraph.find("Chapter ") == 0)
        {
            std::string tag = "Chapter " + std::to_string(chapter);
            near_passage = (paragraph == tag);
            if (near_passage)
            {
                // If this paragraph contains a passage, it likely is a heading.
                // Skip those, do not include them.
                // And clear any flag that the exact current verse is there.
                at_passage = false;
                // The heading was handled.
                return true;
            }
        }
    }
    // The heading was not handled.
    return false;
}


bool resource_logic_easy_english_bible_handle_passage_heading(const std::string& paragraph,
                                                              int chapter, int verse,
                                                              bool& near_passage,
                                                              bool& at_passage)
{
    // A heading contains information about chapter(s) and verses.
    // Possible formats:
    // 1 Jesus, son of God, greater than all 1:1-2:18
    // The greatness of the son 1:1-3
    // So look for the last complete word in the line.
    // That last word consists of digits, one or two colons, and one hyphen.
    // No other characters are in that last word.
    size_t space_pos = paragraph.find_last_of(' ');
    if (space_pos == std::string::npos) return false;
    std::string last_word = paragraph.substr(space_pos + 1);

    // There's also situations that the last bit is surrounded by round bracket.
    // Example: Greetings from Paul to Timothy (1:1-2)
    last_word = filter::string::replace("(", std::string(), last_word);
    last_word = filter::string::replace(")", std::string(), last_word);

    // Look for the first colon and the first hyphen.
    // This will obtain the starting chapter and verse numbers.
    size_t colon_pos = last_word.find(':');
    if (colon_pos == std::string::npos) return false;
    size_t hyphen_pos = last_word.find('-');
    if (hyphen_pos == std::string::npos) return false;
    std::string ch_fragment = last_word.substr(0, colon_pos);
    int starting_chapter = filter::string::convert_to_int(ch_fragment);
    std::string check = std::to_string(starting_chapter);
    if (ch_fragment != check) return false;

    // Look for the first hyphen.
    // This will provide the starting verse number.
    std::string vs_fragment = last_word.substr(colon_pos + 1, hyphen_pos - colon_pos - 1);
    int starting_verse = filter::string::convert_to_int(vs_fragment);
    check = std::to_string(starting_verse);
    if (vs_fragment != check) return false;
    last_word.erase(0, hyphen_pos + 1);

    // A second chapter number can be given, or can be omitted.
    // In this example it is given:
    // 1:1-2:18
    // If a second colon can be found in the fragment,
    // it means that the figure following the hyphen and before the colon,
    // is that last chapter number.
    int ending_chapter = starting_chapter;
    colon_pos = last_word.find(':');
    if (colon_pos != std::string::npos)
    {
        std::string chapter_fragment = last_word.substr(0, colon_pos);
        ending_chapter = filter::string::convert_to_int(chapter_fragment);
        check = std::to_string(ending_chapter);
        if (chapter_fragment != check) return false;
        last_word.erase(0, colon_pos + 1);
    }

    // The last bit of the fragment will now be the second verse number.
    int ending_verse = filter::string::convert_to_int(last_word);
    check = std::to_string(ending_verse);
    if (check != last_word) return false;

    // Set a flag if the passage that is to be obtained is within the current lines of text.
    near_passage = ((chapter >= starting_chapter)
        && (chapter <= ending_chapter)
        && (verse >= starting_verse)
        && (verse <= ending_verse));

    // If this paragraph contains a passage, it likely is a heading.
    // Skip those, do not include them.
    // Clear any flag that the exact current verse is there.
    at_passage = false;

    // Heading parsed.
    return true;
}


void resource_logic_easy_english_bible_handle_verse_marker(const std::string& paragraph,
                                                           int verse,
                                                           bool& at_passage)
{
    // If the paragraph starts with "Verse" or with "Verses",
    // then investigate whether this paragraph belongs to the current verse,
    // that it is now looking for.
    // This way of working makes it possible to handle a situation
    // where a verse contains multiple paragraphs.
    // Because the flag for whether the current verse is found,
    // will only be affected by paragraph starting with this "Verse" tag.
    if (paragraph.find("Verse") != 0) return;

    // Look for e.g. "Verse 13 " at the start of the paragraph.
    // The space at the end is to prevent it from matching more verses.
    // Like when looking for "Verse 1", it would be found in "Verse 10" too.
    // Hence the space.
    std::string tag = "Verse " + std::to_string(verse) + " ";
    at_passage = paragraph.find(tag) == 0;
    // If it's at the passage, then it's done parsing.
    if (at_passage) return;

    // If no verse is found yet, look for e.g. "Verse 13:".
    tag = "Verse " + std::to_string(verse) + ":";
    at_passage = paragraph.find(tag) == 0;
    //If it's at the passage, then it's done parsing.
    if (at_passage) return;

    // If no verse is found yet, look for the same tag but without the space at the end.
    // Then the entire paragraph should consist of this tag.
    // This occurs in Genesis 1 for example.
    tag = "Verse " + std::to_string(verse);
    at_passage = (paragraph == tag);
    //If it's at the passage, then it's done parsing.
    if (at_passage) return;

    // If no verse is found yet, then look for a variation of the markup that occurs too.
    // Example: Verse 8-11 ...
    tag = "Verse ";
    if (paragraph.find(tag) == 0)
    {
        std::string fragment = paragraph.substr(tag.size(), 10);
        std::vector<std::string> bits = filter::string::explode(fragment, '-');
        if (bits.size() >= 2)
        {
            int begin = filter::string::convert_to_int(bits[0]);
            int end = filter::string::convert_to_int(bits[1]);
            at_passage = (verse >= begin) && (verse <= end);
        }
    }

    // If no verse is found yet, then look for the type of markup as below.
    // Example: Verses 15-17 ...
    // Example: Verses 3 4: ...
    // Example: Verses 3 – 4: ...
    // The above case is from content that is in an unknown encoding:
    // $ file -bi out.txt
    // text/html; charset=unknown-8bit
    // So the special hyphen (–) is rendered as a space or another character.
    // So use another technique: To iterate over the string to find numeric characters.
    // And to dedice the starting and ending verse from that.
    tag = "Verses ";
    if (paragraph.find(tag) == 0)
    {
        std::string fragment = paragraph.substr(tag.size(), 10);
        std::vector<int> digits;
        int digit = 0;
        for (size_t i = 0; i < fragment.size(); i++)
        {
            int d = filter::string::convert_to_int(fragment.substr(i, 1));
            if (d)
            {
                digit *= 10;
                digit += d;
            }
            else
            {
                if (digit) digits.push_back(digit);
                digit = 0;
            }
        }
        if (digits.size() >= 2)
        {
            at_passage = (verse >= digits[0]) && (verse <= digits[1]);
        }
    }
    if (at_passage) return;
}


// The path to the list of YouVersion resources.
// It is stored in the client files area.
// Clients will download it from there.
std::string resource_logic_you_version_module_list_path()
{
    return filter_url_create_root_path({database_logic_databases(), "client", "you_version_modules.txt"});
}


constexpr auto you_version_api_address {"https://api.youversion.com/v1/bibles"};
constexpr auto you_version_app_key_header {"X-YVP-App-Key"};

// Refreshes the list of resources available from YouVersion.
std::string resource_logic_you_version_module_list_refresh()
{
    try
    {
        database::logs::log("Refresh YouVersion resources");
        const auto url = []() -> std::string
        {
            const std::vector<std::pair<std::string, std::string>> query{
                {"language_ranges[]", "*"},
                {"fields[]", "id"},
                {"fields[]", "title"},
                {"page_size", "*"},
            };
            return filter_url_build_http_query(you_version_api_address, query);
        };
        if (database::config::general::get_you_version_api_key().empty())
            throw std::runtime_error("No YouVersion API key found");
        const std::vector<std::pair<std::string, std::string>> headers{
            {you_version_app_key_header, database::config::general::get_you_version_api_key()},
        };
        std::string error{};
        std::string json = filter_url_http_get(url(), error, false, headers);
        if (not error.empty())
            throw std::runtime_error(error);
        // Will throw on invalid input.
        const nlohmann::json document = nlohmann::json::parse(json, nullptr);
        if (not document.is_object())
            throw std::runtime_error("JSON document is not an object");
        std::vector<std::string> resources;
        for (const auto& item : document.at("data"))
        {
            const int id = item.at("id").get<int>();
            const std::string name = item.at("title").get<std::string>();
            resources.push_back(name + " (youversion-" + std::to_string(id) + ")");
        }
        // If nothing was found, the API has changed: keep the existing list.
        if (resources.empty())
            throw std::runtime_error("No YouVersion resources found");
        // Store the resources in a file.
        std::string path{resource_logic_you_version_module_list_path()};
        filter_url_file_put_contents(path, filter::string::implode(resources, "\n"));
        // Done.
        database::logs::log("Modules:", resources.size());
    }
    catch (const std::exception& exception)
    {
        database::logs::log(exception.what());
        return exception.what();
    }
    // All's OK.
    return {};

}


// Get the cached list of YouVersion resources.
std::vector<std::string> resource_logic_you_version_module_list_get()
{
    const std::string path = resource_logic_you_version_module_list_path();
    const std::string contents = filter_url_file_get_contents(path);
    return filter::string::explode(contents, '\n');
}


// Get the slightly formatted of a passage of a YouVersion resource.
std::string resource_logic_you_version_get(std::string resource, int book, int chapter, int verse)
{
    try
    {
#if HAVE_CLOUD
        // Transform the full name to the identifier for the REST API, e.g.:
        // "The Word of God (youversion-2230)" becomes 2230.
        int you_version_id{};
        {
            constexpr std::string_view prefix{"(youversion-"};
            const auto pos = resource.find(prefix);
            if (pos == std::string::npos)
                throw std::runtime_error("Cannot find the YouVersion prefix in the Resource name");;
            const char* first = resource.data() + pos + prefix.size();
            const char* last = resource.data() + resource.size();
            const auto [ptr, ec] = std::from_chars(first, last, you_version_id);
            // There must be a number, directly followed by the closing parenthesis.
            if (ec != std::errc{} or ptr == last or *ptr != ')')
                throw std::runtime_error("Cannot fetch the YouVersion ID from the Resource name");
        }

        if (database::config::general::get_you_version_api_key().empty())
            throw std::runtime_error("No YouVersion API key found");

        // Get text of one chapter like this.
        // curl -sS -H "X-YVP-App-Key: your-key" "https://api.youversion.com/v1/bibles/2230/passages/JHN.3?format=html"
        const auto url = [&]() -> std::string
        {
            std::ostringstream oss;
            oss << you_version_api_address;
            oss << "/" << you_version_id;
            oss << "/passages";
            oss << "/" << database::books::get_usfm_from_id(static_cast<book_id>(book)) << "." << chapter;
            oss << "?format=html";
            return std::move(oss).str();
        };
        const std::vector<std::pair<std::string, std::string>> headers{
            {you_version_app_key_header, database::config::general::get_you_version_api_key()},
        };

        // Before getting the HTML from the server, and triggering another rate limited operation,
        // check if we are rate limited.
        throw_if_backing_youversion_off();

        // Get the html from the server.
        std::string error{};
        std::string json = resource_logic_web_or_cache_get(url(), error, headers);

        // Check on rate limiting, set global flag to track it.
        if (json.find("http code 429") != std::string::npos) {
            database::logs::log("Ran into YouVersion API rate limiter, backing off for", std::chrono::duration_cast<std::chrono::hours>(backoff_time).count(), "hours");
            most_recent_rate_limit_moment = backoff_clock::now();
            throw YouVersionRateLimitBackoffException();
        }

        // The JSON holds the response body from the endpoint.
        // Will throw on invalid input or if "content" is missing or not a string.
        const nlohmann::json json_document = nlohmann::json::parse(json);
        const std::string html = json_document.at("content").get<std::string>();

        // Parse the HTML to get one verse from it.
        pugi::xml_document document;
        // Keep whitespace between elements, and allow more than one top-level element.
        const unsigned int options = pugi::parse_default | pugi::parse_ws_pcdata | pugi::parse_fragment;
        if (!document.load_buffer(html.data(), html.size(), options, pugi::encoding_utf8))
            return {};

        struct Collector
        {
            int verse;
            std::string text{};
            bool in_verse = false;

            static bool has_class(const pugi::xml_node& node, const std::string& name)
            {
                const std::string classes = std::string(" ") + node.attribute("class").value() + " ";
                return classes.find(" " + name + " ") != std::string::npos;
            }

            // Visit the document in reading order.
            void visit(const pugi::xml_node& node)
            {
                if (node.type() == pugi::node_pcdata or node.type() == pugi::node_cdata)
                {
                    if (in_verse) text += node.value();
                    return;
                }

                // A verse marker starts a new verse, which runs until the next marker.
                if (has_class(node, "yv-v"))
                {
                    const char* number = node.attribute("v").value();
                    if (*number)
                    {
                        const int first = std::atoi(number);
                        const char* dash = std::strchr(number, '-');
                        const int last = dash ? std::atoi(dash + 1) : first;
                        in_verse = first <= verse && verse <= last;
                    }
                }

                // Skip verse labels, footnotes and headings.
                if (has_class(node, "yv-vlbl") or has_class(node, "yv-n") or has_class(node, "yv-h"))
                    return;

                // Keep words apart across paragraphs and poetry lines.
                const std::string_view name = node.name();
                const bool block = name == "div" or name == "p" or name == "br";

                if (block and in_verse)
                    text += ' ';
                for (const pugi::xml_node& child : node.children())
                    visit(child);
                if (block and in_verse)
                    text += ' ';
            }
        };

        Collector collector{verse};
        collector.visit(document);
        return collector.text;
#endif

#if !HAVE_CLOUD
        return resource_logic_client_fetch_from_cloud_or_cache(resource, book, chapter, verse);
#endif
    }
    catch (const std::exception& exception)
    {
        database::logs::log("Error getting a verse from YouVersion", exception.what());
    }
    return {};
}


std::vector <std::string> resource_logic_bible_study_tools_module_list_get ()
{
    return {
        "Holman Christian Standard Bible (biblestudytools-csb)",
        "English Standard Version (biblestudytools-esv)",
        "King James Version (biblestudytools-kjv)",
        "The Message Bible (biblestudytools-msg)",
        "New American Standard Bible 1995 (biblestudytools-nasb95)",
        "New International Version (biblestudytools-niv)",
        "New King James Version (biblestudytools-nkjv)",
        "New Living Translation (biblestudytools-nlt)",
        "New Revised Standard (biblestudytools-nrs)",
        "The Bible in Basic English (biblestudytools-bbe)",
        "Berean Standard Bible (biblestudytools-bsb)",
        "Common English Bible (biblestudytools-ceb)",
        "The Complete Jewish Bible (biblestudytools-cjb)",
        "Good News Translation (biblestudytools-gnt)",
        "GOD'S WORD Translation (biblestudytools-gw)",
        "Hebrew Names Version (biblestudytools-hnv)",
        "Jubilee Bible 2000 (biblestudytools-jub)",
        "Lexham English Bible (biblestudytools-leb)",
        "New Century Version (biblestudytools-ncv)",
        "New International Reader's Version (biblestudytools-nirv)",
        "Orthodox Jewish Bible (biblestudytools-ojb)",
        "Third Millennium Bible (biblestudytools-tmb)",
        "World English Bible (biblestudytools-web)",
        "Young's Literal Translation (biblestudytools-ylt)",
        "American Standard Version (biblestudytools-asv)",
        "The Darby Translation (biblestudytools-dby)",
        "Douay-Rheims Catholic Bible (biblestudytools-rhe)",
        "Revised Standard Version (biblestudytools-rsv)",
        "Tyndale (biblestudytools-tyn)",
        "The Latin Vulgate (biblestudytools-vul)",
        "The Webster Bible (biblestudytools-wbt)",
        "Wycliffe (biblestudytools-wyc)",
        "SBL Greek New Testament (biblestudytools-sblgnt)",
        "Weymouth New Testament (biblestudytools-wnt)",
        "La Biblia de las Américas (Español) (biblestudytools-lbla)",
        "La Biblia del Jubileo 2000 (biblestudytools-jbs)",
        "Nueva Traducción Viviente (biblestudytools-ntv)",
        "Nueva Versión Internacional (biblestudytools-nvi)",
        "La Biblia Reina-Valera (Español) (biblestudytools-rvr)",
        "Sagradas Escrituras (1569) (Español) (biblestudytools-sev)",
        "Almeida Atualizada (Portuguese) (biblestudytools-aa)",
        "Nova Versão Internacional (biblestudytools-nvi-pt)",
        "Louis Segond 1910 (French) (biblestudytools-lsg)",
        "Ostervald (French) (biblestudytools-ost)",
        "Elberfelder 1905 (German) (biblestudytools-elb)",
        "Luther Bible 1912 (German) (biblestudytools-lut)",
        "Giovanni Diodati 1649 (Italian) (biblestudytools-gdb)",
        "Riveduta 1927 (Italian) (biblestudytools-riv)",
        "Statenvertaling (Dutch) (biblestudytools-svv)",
        "Chinese Union Version - Traditional (biblestudytools-cuv)",
        "Chinese Union Version - Pinyin (biblestudytools-cuvp)",
        "Chinese Union Version - Simplified (biblestudytools-cuvs)",
    };
}


// Converts e.g. "Holman Christian Standard Bible (biblestudytools-csb)" to "csb".
// Returns an empty string_view if the input doesn't have that form.
// The result points into the input, so keep the input alive while using it.
static constexpr std::string_view get_bible_study_tools_resource_abbreviation (const std::string_view resource)
{
    const auto open = resource.rfind('(');
    if (open == std::string_view::npos)
        return {};
    const auto close = resource.find(')', open);
    if (close == std::string_view::npos)
        return {};
    const auto inside = resource.substr(open + 1, close - open - 1);
    const auto hyphen = inside.find('-');
    if (hyphen == std::string_view::npos)
        return {};
    return inside.substr(hyphen + 1);
}
static_assert(get_bible_study_tools_resource_abbreviation("Holman Christian Standard Bible (biblestudytools-csb)") == "csb");


// Book names as used in the URLs, e.g. https://www.biblestudytools.com/csb/genesis/
// Returns an empty string_view for IDs that have no name here.
static constexpr std::string_view get_bible_study_tools_book_name(const book_id id) {
    switch (id) {
        case book_id::_genesis: return "genesis";
        case book_id::_exodus: return "exodus";
        case book_id::_leviticus: return "leviticus";
        case book_id::_numbers: return "numbers";
        case book_id::_deuteronomy: return "deuteronomy";
        case book_id::_joshua: return "joshua";
        case book_id::_judges: return "judges";
        case book_id::_ruth: return "ruth";
        case book_id::_1_samuel: return "1-samuel";
        case book_id::_2_samuel: return "2-samuel";
        case book_id::_1_kings: return "1-kings";
        case book_id::_2_kings: return "2-kings";
        case book_id::_1_chronicles: return "1-chronicles";
        case book_id::_2_chronicles: return "2-chronicles";
        case book_id::_ezra: return "ezra";
        case book_id::_nehemiah: return "nehemiah";
        case book_id::_esther: return "esther";
        case book_id::_job: return "job";
        case book_id::_psalms: return "psalms";
        case book_id::_proverbs: return "proverbs";
        case book_id::_ecclesiastes: return "ecclesiastes";
        case book_id::_song_of_solomon: return "song-of-songs";
        case book_id::_isaiah: return "isaiah";
        case book_id::_jeremiah: return "jeremiah";
        case book_id::_lamentations: return "lamentations";
        case book_id::_ezekiel: return "ezekiel";
        case book_id::_daniel: return "daniel";
        case book_id::_hosea: return "hosea";
        case book_id::_joel: return "joel";
        case book_id::_amos: return "amos";
        case book_id::_obadiah: return "obadiah";
        case book_id::_jonah: return "jonah";
        case book_id::_micah: return "micah";
        case book_id::_nahum: return "nahum";
        case book_id::_habakkuk: return "habakkuk";
        case book_id::_zephaniah: return "zephaniah";
        case book_id::_haggai: return "haggai";
        case book_id::_zechariah: return "zechariah";
        case book_id::_malachi: return "malachi";
        case book_id::_matthew: return "matthew";
        case book_id::_mark: return "mark";
        case book_id::_luke: return "luke";
        case book_id::_john: return "john";
        case book_id::_acts: return "acts";
        case book_id::_romans: return "romans";
        case book_id::_1_corinthians: return "1-corinthians";
        case book_id::_2_corinthians: return "2-corinthians";
        case book_id::_galatians: return "galatians";
        case book_id::_ephesians: return "ephesians";
        case book_id::_philippians: return "philippians";
        case book_id::_colossians: return "colossians";
        case book_id::_1_thessalonians: return "1-thessalonians";
        case book_id::_2_thessalonians: return "2-thessalonians";
        case book_id::_1_timothy: return "1-timothy";
        case book_id::_2_timothy: return "2-timothy";
        case book_id::_titus: return "titus";
        case book_id::_philemon: return "philemon";
        case book_id::_hebrews: return "hebrews";
        case book_id::_james: return "james";
        case book_id::_1_peter: return "1-peter";
        case book_id::_2_peter: return "2-peter";
        case book_id::_1_john: return "1-john";
        case book_id::_2_john: return "2-john";
        case book_id::_3_john: return "3-john";
        case book_id::_jude: return "jude";
        case book_id::_revelation: return "revelation";
        case book_id::_unknown:
        case book_id::_front_matter:
        case book_id::_back_matter:
        case book_id::_other_material:
        case book_id::_tobit:
        case book_id::_judith:
        case book_id::_esther_greek:
        case book_id::_wisdom_of_solomon:
        case book_id::_sirach:
        case book_id::_baruch:
        case book_id::_letter_of_jeremiah:
        case book_id::_song_of_the_three_children:
        case book_id::_susanna:
        case book_id::_bel_and_the_dragon:
        case book_id::_1_maccabees:
        case book_id::_2_maccabees:
        case book_id::_1_esdras_greek:
        case book_id::_prayer_of_manasses:
        case book_id::_psalm_151:
        case book_id::_3_maccabees:
        case book_id::_2_esdras_latin:
        case book_id::_4_maccabees:
        case book_id::_daniel_greek:
        case book_id::_odes:
        case book_id::_psalms_of_solomon:
        case book_id::_ezra_apocalypse:
        case book_id::_5_ezra:
        case book_id::_6_ezra:
        case book_id::_psalms_152_155:
        case book_id::_2_baruch_apocalypse:
        case book_id::_letter_of_baruch:
        case book_id::_jubilees:
        case book_id::_enoch:
        case book_id::_1_meqabyan_mekabis:
        case book_id::_2_meqabyan_mekabis:
        case book_id::_3_meqabyan_mekabis:
        case book_id::_reproof:
        case book_id::_4_baruch:
        case book_id::_letter_to_the_laodiceans:
        case book_id::_introduction_matter:
        case book_id::_concordance:
        case book_id::_glossary_wordlist:
        case book_id::_topical_index:
        case book_id::_names_index:
        default: return {};
    }
}


std::string resource_logic_bible_study_tools_get (const std::string& resource, int book, int chapter, int verse)
{
    const std::string_view abbreviation = get_bible_study_tools_resource_abbreviation (resource);

    const std::string_view bookname = get_bible_study_tools_book_name(static_cast<book_id>(book));

    std::ostringstream link;
    link << "https://www.biblestudytools.com/" << abbreviation << "/" << bookname << "/" << chapter << "-" << verse << ".html";

    pugi::xml_document document;

    // The BibleStudyTools website prevents embedding and extraction.
    // So open them in a separate reusable window.
    // The target has a fixed name.
    // Later clicks reuse that window or tab rather than opening a new one each time.
    pugi::xml_node a = document.append_child("a");
    a.append_attribute("class").set_value("external");
    a.append_attribute("href").set_value(std::move(link).str().c_str());
    a.append_attribute("target").set_value(std::string(abbreviation).c_str());
    a.text().set(resource.c_str());

    std::ostringstream oss;
    document.print(oss, "", pugi::format_raw | pugi::format_no_declaration);

    return std::move(oss).str();
}


// This fixed list is generated from this page:
// https://www.bibleserver.com/webmasters
std::vector<std::string> resource_logic_bible_server_module_list_get() // Todo
{
    return {
        "English Standard Version (bibleserver-ESV)",
        "New International Version (bibleserver-NIV)",
        "New International Reader’s Version (bibleserver-NIRV)",
        "King James Version (bibleserver-KJV)",
        "Lutherbibel 2017 (bibleserver-LUT)",
        "Elberfelder Bibel (bibleserver-ELB)",
        "Hoffnung für alle (bibleserver-HFA)",
        "Schlachter 2000 (bibleserver-SLT)",
        "Zürcher Bibel (bibleserver-ZB)",
        "Gute Nachricht Bibel 2018 (bibleserver-GNB)",
        "Neue Genfer Übersetzung (bibleserver-NGÜ)",
        "Einheitsübersetzung 2016 (bibleserver-EU)",
        "Neues Leben. Die Bibel (bibleserver-NLB)",
        "Neue evangelistische Übersetzung (bibleserver-NeÜ)",
        "Menge Bibel (bibleserver-MENG)",
        "Das Buch (bibleserver-DBU)",
        "VOLXBIBEL (bibleserver-VXB)",
        "La Bible du Semeur (bibleserver-BDS)",
        "La Parola è Vita (bibleserver-PEV)",
        "Segond 21 (bibleserver-S21)",
        "Louis Segond 1910 (bibleserver-LSG)",
        "Nuova Riveduta 2006 (bibleserver-NRS)",
        "Het Boek (bibleserver-HET)",
        "Nueva Versión Internacional (Castellano) (bibleserver-NVIC)",
        "O Livro (bibleserver-OL)",
        "Nova Versão Internacional (bibleserver-NVIP)",
        "Nueva Versión Internacional (bibleserver-NVI)",
        "Nueva Biblia Viva (bibleserver-NBV)",
        "La Biblia Textual (bibleserver-BTX)",
        "En Levende Bok (bibleserver-NOR)",
        "Nya Levande Bibeln (bibleserver-BSV)",
        "nuBibeln (bibleserver-NUB)",
        "Bibelen på hverdagsdansk (bibleserver-BPH)",
        "Słowo Życia (bibleserver-PSZ)",
        "Pismo Święte Starego i Nowego Przymierza (dosłowny) (bibleserver-SNPD4)",
        "Pismo Święte Starego i Nowego Przymierza (literacki) (bibleserver-SNP)",
        "Český ekumenický překlad (bibleserver-CEP)",
        "Slovo na cestu (bibleserver-SNC)",
        "Bible, překlad 21. století (bibleserver-B21)",
        "Bible Kralická (bibleserver-BKR)",
        "Nádej pre kazdého (bibleserver-NPK)",
        "IBS-fordítás (Új Károli) (bibleserver-KAR)",
        "Újszövetség: élet, igazság és világosság (bibleserver-EIV)",
        "Noua Traducere Românească (bibleserver-NTR)",
        "Верен (bibleserver-BGV)",
        "Съвременен български превод (bibleserver-CBT)",
        "Библия, ревизирано издание (bibleserver-BPB)",
        "Библия, синодално издание (bibleserver-BOB)",
        "Knjiga O Kristu (bibleserver-CKK)",
        "Новый Русский Перевод (bibleserver-NRT)",
        "Священное Писание, Восточный перевод (bibleserver-CARS)",
        "Синодальный перевод (bibleserver-RST)",
        "Kutsal Kitap Yeni Çeviri (bibleserver-TR)",
        "الكتاب المقدس (bibleserver-NAV)",
        "کتاب مقدس، ترجمۀ معاصر (bibleserver-PCB)",
        "中文和合本（简体） (bibleserver-CUVS)",
        "聖經當代譯本修訂版 (bibleserver-CCBT)",
        "圣经当代译本修订版 (bibleserver-CCB)",
        "Новий Переклад Українською (bibleserver-NPU)",
        "Українська Біблія LXX УБТ (bibleserver-UTT)",
    };
}


// On bibleserver.com, Genesis is "1.Mose", Exodus is "2.Mose", and so on.
// Returns an empty string_view for books without a mapping.
[[maybe_unused]] constexpr std::string_view resource_external_convert_book_bibleserver(const book_id book)
{
    switch (book) {
        case book_id::_genesis:         return "1.Mose";
        case book_id::_exodus:          return "2.Mose";
        case book_id::_leviticus:       return "3.Mose";
        case book_id::_numbers:         return "4.Mose";
        case book_id::_deuteronomy:     return "5.Mose";
        case book_id::_joshua:          return "Josua";
        case book_id::_judges:          return "Richter";
        case book_id::_ruth:            return "Rut";
        case book_id::_1_samuel:        return "1.Samuel";
        case book_id::_2_samuel:        return "2.Samuel";
        case book_id::_1_kings:         return "1.Könige";
        case book_id::_2_kings:         return "2.Könige";
        case book_id::_1_chronicles:    return "1.Chronik";
        case book_id::_2_chronicles:    return "2.Chronik";
        case book_id::_ezra:            return "Esra";
        case book_id::_nehemiah:        return "Nehemia";
        case book_id::_esther:          return "Esther";
        case book_id::_job:             return "Hiob";
        case book_id::_psalms:          return "Psalm";
        case book_id::_proverbs:        return "Sprüche";
        case book_id::_ecclesiastes:    return "Prediger";
        case book_id::_song_of_solomon: return "Hoheslied";
        case book_id::_isaiah:          return "Jesaja";
        case book_id::_jeremiah:        return "Jeremia";
        case book_id::_lamentations:    return "Klagelieder";
        case book_id::_ezekiel:         return "Hesekiel";
        case book_id::_daniel:          return "Daniel";
        case book_id::_hosea:           return "Hosea";
        case book_id::_joel:            return "Joel";
        case book_id::_amos:            return "Amos";
        case book_id::_obadiah:         return "Obadja";
        case book_id::_jonah:           return "Jona";
        case book_id::_micah:           return "Micha";
        case book_id::_nahum:           return "Nahum";
        case book_id::_habakkuk:        return "Habakuk";
        case book_id::_zephaniah:       return "Zefanja";
        case book_id::_haggai:          return "Haggai";
        case book_id::_zechariah:       return "Sacharja";
        case book_id::_malachi:         return "Maleachi";
        case book_id::_matthew:         return "Matthäus";
        case book_id::_mark:            return "Markus";
        case book_id::_luke:            return "Lukas";
        case book_id::_john:            return "Johannes";
        case book_id::_acts:            return "Apostelgeschichte";
        case book_id::_romans:          return "Römer";
        case book_id::_1_corinthians:   return "1.Korinther";
        case book_id::_2_corinthians:   return "2.Korinther";
        case book_id::_galatians:       return "Galater";
        case book_id::_ephesians:       return "Epheser";
        case book_id::_philippians:     return "Philipper";
        case book_id::_colossians:      return "Kolosser";
        case book_id::_1_thessalonians: return "1.Thessalonicher";
        case book_id::_2_thessalonians: return "2.Thessalonicher";
        case book_id::_1_timothy:       return "1.Timotheus";
        case book_id::_2_timothy:       return "2.Timotheus";
        case book_id::_titus:           return "Titus";
        case book_id::_philemon:        return "Philemon";
        case book_id::_hebrews:         return "Hebräer";
        case book_id::_james:           return "Jakobus";
        case book_id::_1_peter:         return "1.Petrus";
        case book_id::_2_peter:         return "2.Petrus";
        case book_id::_1_john:          return "1.Johannes";
        case book_id::_2_john:          return "2.Johannes";
        case book_id::_3_john:          return "3.Johannes";
        case book_id::_jude:            return "Judas";
        case book_id::_revelation:      return "Offenbarung";
        // Books without a mapping.
        case book_id::_unknown:
        case book_id::_front_matter:
        case book_id::_back_matter:
        case book_id::_other_material:
        case book_id::_tobit:
        case book_id::_judith:
        case book_id::_esther_greek:
        case book_id::_wisdom_of_solomon:
        case book_id::_sirach:
        case book_id::_baruch:
        case book_id::_letter_of_jeremiah:
        case book_id::_song_of_the_three_children:
        case book_id::_susanna:
        case book_id::_bel_and_the_dragon:
        case book_id::_1_maccabees:
        case book_id::_2_maccabees:
        case book_id::_1_esdras_greek:
        case book_id::_prayer_of_manasses:
        case book_id::_psalm_151:
        case book_id::_3_maccabees:
        case book_id::_2_esdras_latin:
        case book_id::_4_maccabees:
        case book_id::_daniel_greek:
        case book_id::_odes:
        case book_id::_psalms_of_solomon:
        case book_id::_ezra_apocalypse:
        case book_id::_5_ezra:
        case book_id::_6_ezra:
        case book_id::_psalms_152_155:
        case book_id::_2_baruch_apocalypse:
        case book_id::_letter_of_baruch:
        case book_id::_jubilees:
        case book_id::_enoch:
        case book_id::_1_meqabyan_mekabis:
        case book_id::_2_meqabyan_mekabis:
        case book_id::_3_meqabyan_mekabis:
        case book_id::_reproof:
        case book_id::_4_baruch:
        case book_id::_letter_to_the_laodiceans:
        case book_id::_introduction_matter:
        case book_id::_concordance:
        case book_id::_glossary_wordlist:
        case book_id::_topical_index:
        case book_id::_names_index:
        default: return {};
    }
}


std::string resource_logic_bible_server_get (const std::string& resource, const int book, const int chapter, const int verse) // Todo
{
#if HAVE_CLOUD
    // Converts e.g. "Elberfelder Bibel (bibleserver-ELB)" to "ELB".
    // Returns an empty string_view if the pattern isn't found.
    constexpr auto extract_bibleserver_abbreviation = [] (const std::string_view name) -> std::string_view
    {
        constexpr std::string_view prefix = "(bibleserver-";
        const auto start = name.rfind(prefix);
        if (start == std::string_view::npos)
            return {};
        const auto code_start = start + prefix.size();
        const auto end = name.find(')', code_start);
        if (end == std::string_view::npos)
            return {};
        return name.substr(code_start, end - code_start);
    };
    static_assert(extract_bibleserver_abbreviation("Elberfelder Bibel (bibleserver-ELB)") == "ELB");

    // The directory on bibleserver.com.
    const std::string_view directory = extract_bibleserver_abbreviation(resource);

    const std::string_view bookname = resource_external_convert_book_bibleserver(static_cast<book_id>(book));

    std::ostringstream url;
    url << "https://www.bibleserver.com/text/" << directory << "/" << bookname << chapter;

    std::string error;
    std::string text = resource_logic_web_or_cache_get(std::move(url).str(), error);

    text = filter::string::html_tidy(std::move(text));

    // The canonical text starts after the second, that is, the last occurrence of "</header>".
    for (int i{0}; i < 3; i++)
    {
        constexpr const std::string_view header{"</header>"};
        const size_t pos = text.find(header);
        if (pos == std::string::npos)
            break;
        text.erase(0, pos + header.length());
    }

    // Remove footnotes.
    filter::string::replace_between(text, "<sup", "</sup>", std::string());

    // Removing cross-references was not done just now because it was not that simple.
    //  filter::string::replace_between(tidy, "<a", "</a>", std::string());

    // Remove some weird cruft.
    text = filter::string::replace("<!--[-->", "", std::move(text));
    text = filter::string::replace("<!---->", "", std::move(text));

    // No new lines anymore.
    text = filter::string::replace("\n", "", std::move(text));

    // The canonical text ends at the location of this string: <footer
    if (const size_t pos = text.find("<footer"); pos != std::string::npos)
        text.erase(pos);

    // The text having been cleaned up above, a verse starts like this: <span>1</span>
    // So take the text between the verse marker and the next verse marker, if available.
    const std::string start_markup = "<span>" + std::to_string(verse) + "</span>";
    if (const size_t pos1 = text.find(start_markup); pos1 != std::string::npos)
    {
        text.erase(0, pos1);
        const std::string end_markup = "<span>" + std::to_string(verse + 1) + "</span>";
        if (const size_t pos2 = text.find(end_markup); pos2 != std::string::npos)
        {
            text.erase(pos2);
        }
    }

    return text;
#endif

#if !HAVE_CLOUD
    return resource_logic_client_fetch_from_cloud_or_cache(resource, book, chapter, verse);
#endif
}


bool resource_logic_is_bible(const std::string& resource)
{
    const std::vector<std::string> names = database::bibles::get_bibles();
    return filter::string::in_array(resource, names);
}


bool resource_logic_is_usfm(const std::string& resource)
{
    const std::vector<std::string> names
#if !HAVE_CLOUD
    = client_logic_usfm_resources_get();
#else
    = database::usfm_resources::get_resources();
#endif
    return filter::string::in_array(resource, names);
}


bool resource_logic_is_external(const std::string& resource)
{
    const std::vector<std::string> names = resource_external_names();
    return filter::string::in_array(resource, names);
}


bool resource_logic_is_lexicon(const std::string& resource)
{
    const std::vector<std::string> names = lexicon_logic_resource_names();
    return filter::string::in_array(resource, names);
}


bool resource_logic_is_sword(const std::string& resource)
{
    const std::string module = sword_logic_get_remote_module(resource);
    const std::string source = sword_logic_get_source(resource);
    return (not source.empty() and not module.empty());
}


bool resource_logic_is_divider(const std::string& resource)
{
    if (resource == resource_logic_yellow_divider()) return true;
    if (resource == resource_logic_green_divider()) return true;
    if (resource == resource_logic_blue_divider()) return true;
    if (resource == resource_logic_violet_divider()) return true;
    if (resource == resource_logic_red_divider()) return true;
    if (resource == resource_logic_orange_divider()) return true;
    if (resource.find(resource_logic_rich_divider()) == 0) return true;
    return false;
}


bool resource_logic_is_biblegateway(const std::string& resource)
{
    const std::vector<std::string> names = resource_logic_bible_gateway_module_list_get();
    return filter::string::in_array(resource, names);
}


bool resource_logic_is_studylight(const std::string& resource)
{
    const std::vector<std::string> names = resource_logic_study_light_module_list_get();
    return filter::string::in_array(resource, names);
}


bool resource_logic_is_youversion(const std::string& resource)
{
    const std::vector<std::string> names = resource_logic_you_version_module_list_get();
    return filter::string::in_array(resource, names);
}


bool resource_logic_is_bible_study_tools (const std::string& resource)
{
    const std::vector<std::string> names = resource_logic_bible_study_tools_module_list_get();
    return filter::string::in_array(resource, names);
}


bool resource_logic_is_bible_server (const std::string& resource)
{
    const std::vector<std::string> names = resource_logic_bible_server_module_list_get();
    return filter::string::in_array(resource, names);
}


bool resource_logic_is_comparative(const std::string& resource)
{
    return resource_logic_parse_comparative_resource(resource);
}


std::string resource_logic_comparative_resource()
{
    return "Comparative ";
}


bool resource_logic_parse_comparative_resource(const std::string& input,
                                               std::string* title,
                                               std::string* base,
                                               std::string* update,
                                               std::string* remove,
                                               std::string* replace,
                                               bool* diacritics,
                                               bool* casefold,
                                               bool* cache)
{
    // The definite check whether this is a comparative resource
    // is to check that "Comparative " is the first part of the input.
    if (input.find(resource_logic_comparative_resource()) != 0) return false;

    // Do a forgiving parsing of the properties of this resource.
    if (title) title->clear();
    if (base) base->clear();
    if (update) update->clear();
    if (remove) remove->clear();
    if (replace) replace->clear();
    if (diacritics) *diacritics = false;
    if (casefold) *casefold = false;
    if (cache) *cache = false;
    std::vector<std::string> bits = filter::string::explode(input, '|');
    if (bits.size() > 0) if (title) title->assign(bits[0]);
    if (bits.size() > 1) if (base) base->assign(bits[1]);
    if (bits.size() > 2) if (update) update->assign(bits[2]);
    if (bits.size() > 3) if (remove) remove->assign(bits[3]);
    if (bits.size() > 4) if (replace) replace->assign(bits[4]);
    if (bits.size() > 5) if (diacritics) *diacritics = filter::string::convert_to_bool(bits[5]);
    if (bits.size() > 6) if (casefold) *casefold = filter::string::convert_to_bool(bits[6]);
    if (bits.size() > 7) if (cache) *cache = filter::string::convert_to_bool(bits[7]);

    // Done.
    return true;
}


std::string resource_logic_assemble_comparative_resource(std::string title,
                                                         std::string base,
                                                         std::string update,
                                                         std::string remove,
                                                         std::string replace,
                                                         bool diacritics,
                                                         bool casefold,
                                                         bool cache)
{
    // Check whether the "Comparative " flag already is included in the given $title.
    size_t pos = title.find(resource_logic_comparative_resource());
    if (pos != std::string::npos)
    {
        title.erase(pos, resource_logic_comparative_resource().length());
    }
    // Ensure the "Comparative " flag is always included right at the start.
    std::vector<std::string> bits = {
        resource_logic_comparative_resource() + title, base, update, remove, replace,
        filter::string::convert_to_true_false(diacritics), filter::string::convert_to_true_false(casefold),
        filter::string::convert_to_true_false(cache)
    };
    return filter::string::implode(bits, "|");
}


std::string resource_logic_comparative_resources_list_path()
{
    return filter_url_create_root_path({database_logic_databases(), "client", "comparative_resources.txt"});
}


// Get the list of comparative resources on a client device.
std::vector<std::string> resource_logic_comparative_resources_get_list_on_client()
{
    std::string path = resource_logic_comparative_resources_list_path();
    std::string contents = filter_url_file_get_contents(path);
    return filter::string::explode(contents, '\n');
}


bool resource_logic_is_translated(const std::string& resource)
{
    return resource_logic_parse_translated_resource(resource);
}


std::string resource_logic_translated_resource()
{
    return "Translated ";
}


bool resource_logic_parse_translated_resource(const std::string& input,
                                              std::string* title,
                                              std::string* original_resource,
                                              std::string* source_language,
                                              std::string* target_language,
                                              bool* cache)
{
    // The definite check whether this is a translated resource
    // is to check that "Translated " is the first part of the input.
    if (input.find(resource_logic_translated_resource()) != 0) return false;

    // Do a forgiving parsing of the properties of this resource.
    if (title) title->clear();
    if (original_resource) original_resource->clear();
    if (source_language) source_language->clear();
    if (target_language) target_language->clear();
    if (cache) *cache = false;
    std::vector<std::string> bits = filter::string::explode(input, '|');
    if (bits.size() > 0) if (title) title->assign(bits[0]);
    if (bits.size() > 1) if (original_resource) original_resource->assign(bits[1]);
    if (bits.size() > 2) if (source_language) source_language->assign(bits[2]);
    if (bits.size() > 3) if (target_language) target_language->assign(bits[3]);
    if (bits.size() > 4) if (cache) *cache = filter::string::convert_to_bool(bits[4]);

    // Done.
    return true;
}


std::string resource_logic_assemble_translated_resource(std::string title,
                                                        std::string original_resource,
                                                        std::string source_language,
                                                        std::string target_language,
                                                        bool cache)
{
    // Check whether the "Translated " flag already is included in the given $title.
    size_t pos = title.find(resource_logic_translated_resource());
    if (pos != std::string::npos)
    {
        title.erase(pos, resource_logic_translated_resource().length());
    }
    // Ensure the "Translated " flag is always included right at the start.
    std::vector<std::string> bits = {
        resource_logic_translated_resource() + title, original_resource, source_language, target_language,
        filter::string::convert_to_true_false(cache)
    };
    return filter::string::implode(bits, "|");
}


std::string resource_logic_translated_resources_list_path()
{
    return filter_url_create_root_path({database_logic_databases(), "client", "translated_resources.txt"});
}


// Get the list of translated resources on a client device.
std::vector<std::string> resource_logic_translated_resources_get_list_on_client()
{
    std::string path = resource_logic_translated_resources_list_path();
    std::string contents = filter_url_file_get_contents(path);
    return filter::string::explode(contents, '\n');
}
