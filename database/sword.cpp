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

#include <filesystem>
#include <map>
#include <string>
#include <system_error>
#include <vector>
#include <database/sqlite.h>
#include <database/sword.h>
#include <filter/string.h>
#include <filter/url.h>

// Databases resilience:
// They contain cached data.
// Rarely written to.
// Often read from.

namespace database::sword {

static std::string database_path()
{
    return filter_url_create_root_path({"databases"});
}

constexpr auto sword_ {"sword_"};
constexpr auto dot_sqlite {".sqlite"};

static std::string module_path (const std::string& module)
{
    return filter_url_create_path({database_path(), sword_ + module + dot_sqlite});
}

bool exists(const std::string& module)
{
    return file_or_dir_exists(module_path(module));
}

void store_all(const std::string& module, const std::vector<VerseText>& data)
{
    if (exists(module))
        remove(module);

    SqliteDatabase sql(module_path(module));

    // Greatly speed up data insertion.
    sql.add("PRAGMA synchronous=OFF;");
    sql.execute();

    sql.clear();

    // The primary key speeds up verse text retrieval.
    sql.add("CREATE TABLE verses (book INTEGER, chapter INTEGER, verse INTEGER, text TEXT, PRIMARY KEY (book, chapter, verse));");
    sql.execute();

    sql.clear();

    // Use transaction to speed insertion up a lot.
    sql.add("BEGIN;");
    sql.execute();

    for (const auto& [book, chapter, verse, text] : data)
    {
        sql.clear();
        sql.add("INSERT INTO verses (book, chapter, verse, text) VALUES (");
        sql.add(book);
        sql.add(",");
        sql.add(chapter);
        sql.add(",");
        sql.add(verse);
        sql.add(",");
        sql.add(text);
        sql.add(");");
        sql.execute();
    }

    sql.clear();

    sql.add("COMMIT;");
    sql.execute();
}

std::string get_verse(const std::string& module, const int book, const int chapter, const int verse)
{
    SqliteDatabase sql(module_path(module));
    sql.add("SELECT text FROM verses WHERE book =");
    sql.add(book);
    sql.add("AND chapter =");
    sql.add(chapter);
    sql.add("AND verse =");
    sql.add(verse);
    sql.add(";");
    if (const std::vector<std::string> result = sql.query()["text"]; not result.empty())
        return result.front();
    return {};
}

void remove(const std::string& module)
{
    filter_url_unlink(module_path(module));
}

void remove_all()
{
    std::vector<std::filesystem::path> matches;

    // Collect the files matching sword_*.sqlite.
    std::error_code ec;
    for (std::filesystem::directory_iterator it(database_path(), ec), end; not ec && it != end; it.increment(ec)) {
        if (std::error_code type_ec; it->is_directory(type_ec))
            continue;
        if (const std::string name = it->path().filename().string();
            name.starts_with(sword_) and name.ends_with(dot_sqlite))
            matches.push_back(it->path());
    }

    // Remove after iterating, so the directory is not modified during the scan.
    for (const auto& match : matches) {
        std::error_code remove_ec;
        std::filesystem::remove(match, remove_ec);
    }
}

}
