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
#include <optional>
#include <sstream>
#include <vector>
#include <access/bible.h>
#include <assets/header.h>
#include <assets/page.h>
#include <assets/view.h>
#include <database/config/user.h>
#include <dialog/select.h>
#include <filter/passage.h>
#include <filter/roles.h>
#include <filter/string.h>
#include <locale/translate.h>
#include <search/index.h>
#include <search/logic.h>
#include <webserver/request.h>


std::string search_index_url ()
{
  return "search/index";
}


bool search_index_acl (Webserver_Request& webserver_request)
{
  if (roles::access_control (webserver_request, roles::consultant)) 
    return true;
  auto [ read, write ] = access_bible::any (webserver_request);
  return read;
}


std::string search_index (Webserver_Request& webserver_request)
{
  std::string bible = webserver_request.database_config_user()->get_bible ();
  if (webserver_request.query.count ("b")) {
    bible = webserver_request.query ["b"];
  }
 

  const bool q_is_set = webserver_request.query.count ("q");
  const std::string q = webserver_request.query ["q"];
  

  if (webserver_request.query.contains("id")) {
    const std::string id = webserver_request.query ["id"];

    // Get the Bible and passage for this identifier.
    const Passage passage = filter_passage_decode (id);
    const std::string bible2 = passage.bible();
    const int book = passage.book();
    const int chapter = passage.chapter();
    const std::string verse = passage.verse();
    
    // Get the plain text.
    std::string text = search_logic_get_bible_verse_text (bible2, book, chapter, filter::string::convert_to_int (verse));
    
    // Format it.
    const std::string link = filter_passage_link_for_opening_editor_at (book, chapter, verse);
    text = filter::string::markup_words ({q}, text);
    const std::string output = "<div>" + link + " " + text + "</div>";
    
    // Output to browser.
    return output;
  }
  

  if (q_is_set) {
    // Search in the active Bible.
    const std::vector <Passage> passages = search_logic_search_bible_text (bible, q);
    // Output results.
    std::string output;
    for (const auto& passage : passages) {
      if (!output.empty ())
        output.append ("\n");
      output.append (filter_passage_encode(passage));
    }
    return output;
  }
  
  
  Assets_View view{};
  

  // Handle Bible selector.
  {
    constexpr const char* identification {"bibleselect"};
    if (webserver_request.post_count(identification)) {
      bible = webserver_request.post_get(identification);
      webserver_request.database_config_user()->set_bible (bible);
    }
    dialog::select::Settings settings {
      .identification = identification,
      .values = access_bible::bibles (webserver_request),
      .selected = bible,
    };
    dialog::select::Form form { .auto_submit = true };
    view.set_variable(identification, dialog::select::form(settings, form));
  }

  
  std::string page{};

  Assets_Header header = Assets_Header (translate("Search"), webserver_request);
  page = header.run ();
  
  std::stringstream script {};
  script << "var searchBible = " << std::quoted(bible) << ";";
  view.set_variable ("script", script.str());
  
  page += view.render ("search", "index");
  
  page += assets_page::footer ();
  
  return page;
}
