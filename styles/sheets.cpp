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


#include <vector>
#include <database/logs.h>
#include <database/styles.h>
#include <filter/url.h>
#include <styles/css.h>
#include <styles/sheets.h>
#include <tasks/enums.h>
#include <tasks/logic.h>


namespace styles::sheets {


// Recreates all stylesheet.css files through a background process.
// The advantage of this is that the user interface will be more responsive.
void create_all ()
{
    tasks::tasks_logic_queue (tasks::enums::task::create_css);
}


void create_all_run ()
{
    database::logs::log ("Creating stylesheet.css files");
    recreate ();
}


std::string get_location (const std::string& sheet, const bool editor)
{
    std::string path;
    if (editor) path = "editor";
    else path = "basic";
    path.append (sheet);
    path.append (".css");
    path = filter_url_create_root_path ({"dyncss", path});
    return path;
}


void create (const std::string& stylesheet, const std::string& path, const bool editor, const std::string& export_bible)
{
    Styles_Css styles_css (stylesheet);
    if (editor) {
        styles_css.editor ();
    }
    if (not export_bible.empty()) {
        styles_css.exports ();
        styles_css.customize (export_bible);
        styles_css.customize (std::string());
    }
    styles_css.generate();
    // Save to file.
    const auto _ = styles_css.css(path);
}


// Recreates the various stylesheets.css files.
void recreate()
{
    for (const auto & stylesheet : database::styles::get_sheets ()) {
        std::string path = get_location (stylesheet, false);
        create (stylesheet, path, false, std::string());
        path = get_location (stylesheet, true);
        create (stylesheet, path, true, std::string());
    }
}


}


