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


#pragma once

#include <string>
#include <utility>
#include <vector>
#include <config.h>

#ifdef HAVE_CLOUD

class Database_Statistics
{
public:
  static void create ();
  static void optimize ();
  static void store_changes (int timestamp, std::string user, int count);
  static std::vector <std::string> get_users ();
  static std::vector <std::pair <int, int>> get_changes (std::string user);
private:
  static const char * name ();
  static int year_ago ();
};

#endif
