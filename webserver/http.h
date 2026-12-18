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
#include <vector>
#include <string_view>
class Webserver_Request;

namespace http {
constexpr const char* GET {"GET"};
constexpr const char* POST {"POST"};
constexpr const char* application_x_www_form_urlencoded {"application/x-www-form-urlencoded"};
constexpr const char* text_plain {"text/plain"};
constexpr const char* multipart_form_data {"multipart/form-data"};
constexpr const char* Location {"Location"};
constexpr const char* Accept_Ranges {"Accept-Ranges"};
constexpr const char* Content_Length {"Content-Length"};
constexpr const char* Content_Type {"Content-Type"};
constexpr const char* Cache_Control {"Cache-Control"};
constexpr const char* ETag {"ETag"};
constexpr const char* Set_Cookie {"Set-Cookie"};

}

bool http_parse_header (std::string header, Webserver_Request& webserver_request);
void http_parse_header (std::string_view key, std::string_view value, Webserver_Request& webserver_request);
void http_process_request_line (std::string_view method, std::string_view url, std::string_view version, Webserver_Request& webserver_request);
void http_parse_post (std::string content, Webserver_Request& webserver_request);
void http_assemble_response (Webserver_Request& webserver_request, std::vector<std::pair<std::string,std::string>>* mhd_headers = nullptr);
void http_stream_file (Webserver_Request& webserver_request, bool enable_cache);
std::string http_parse_host (std::string_view line);
