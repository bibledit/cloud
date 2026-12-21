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
#include <checks/logic.h>
#include <database/bibles.h>
#include <database/config/bible.h>
#include <tasks/enums.h>
#include <tasks/logic.h>


namespace checks::logic {
void start_all()
{
    for (const auto& bible : database::bibles::get_bibles())
    {
        if (database::config::bible::get_daily_checks_enabled(bible))
            start(bible);
    }
}


void start(const std::string& bible)
{
    tasks::tasks_logic_queue(tasks::enums::task::check_bible, {bible});
}
} // Namespace.
