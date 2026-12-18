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


#include <algorithm>
#include <cstddef>
#include <exception>
#include <map>
#include <optional>
#include <stddef.h>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <database/logs.h>
#include <filter/string.h>
#include <filter/url.h>
#include <webserver/http.h>
#include <webserver/request.h>


static void http_parse_post_multipart (std::string content, Webserver_Request& webserver_request);
static void http_parse_post_standard (std::string content, Webserver_Request& webserver_request);
static std::vector<std::pair<std::string,std::string>> parse_application_x_www_form_urlencoded(const std::string& post);
static std::vector<std::pair<std::string,std::string>> parse_text_plain(const std::string& post);
static void parse_multipart_form_data(std::string post, std::vector<std::pair<std::string,std::string>>& result);
static void remove_cr_lf_at_start(std::string& post);
static void remove_cr_lf_at_end(std::string& post);


// The http headers from a browser could look as follows:
//
// GET /index/page HTTP/1.1
// Host: localhost:8080
// Connection: keep-alive
// User-Agent: Mozilla/n.0 (X11; Linux x86_64) AppleWebKit/nnn.nn (KHTML, like Gecko) Chrome/3nn.n.nnnn.nnn Safari/nnn.nn
// Accept-Language: sn,en-US;q=0.8,en;q=0.6
// Cookie: Session=abcdefghijklmnopqrstuvwxyz; foo=bar; extra=clutter
//
// The function extracts the relevant information from one line of the headers.
//
// It returns true if a header was (or could have been) parsed.
bool http_parse_header(std::string header, Webserver_Request& webserver_request)
{
    // Clean the header line.
    header = filter::string::trim(header);

    // Handle the request line.
    if (header.starts_with(http::GET) or header.starts_with(http::POST))
    {
        if (const std::vector<std::string> parts = filter::string::explode(header, ' '); parts.size() >= 3)
        {
            http_process_request_line (parts.at(0), parts.at(1), parts.at(2), webserver_request);
            return true;
        }
    }

    // Split the header line on the first colon.
    std::string_view header_view{header};
    std::string_view key{};
    std::string_view value{};
    if (const size_t pos = header_view.find(':'); pos != std::string_view::npos)
    {
        key = header_view.substr(0, pos);
        value = header_view.substr(pos + 1);
        // Remove the optional space before and after the value.
        if (value.starts_with(' '))
            value.remove_prefix(1);
        if (value.ends_with(' '))
            value.remove_suffix(1);
    }

    // Parse the HTTP header.
    http_parse_header(key, value, webserver_request);

    // Something was or could have been parsed if the header contained something.
    return not header.empty();
}


void http_parse_header (const std::string_view key, const std::string_view value, Webserver_Request& webserver_request)
{
    // Extract the User-Agent from a header like this:
    // User-Agent: Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/38.0.2125.104 Safari/537.36
    if (key == "User-Agent")
        webserver_request.user_agent = value;

    // Extract the Accept-Language from a header like this:
    // Accept-Language: sn,en-US;q=0.8,en;q=0.6
    if (key == "Accept-Language")
        webserver_request.accept_language = value;

    // Extract the host from headers like this:
    // Host: 192.168.1.139:8080
    // Host: [::1]:8080
    // Host: localhost:8080
    // Host: <empty>
    if (key == "Host")
        webserver_request.host = http_parse_host(value);

    // Extract the Content-Type from a header like this:
    // Content-Type: application/x-www-form-urlencoded
    if (key == "Content-Type")
        webserver_request.content_type = value;

    // Extract the Content-Length from a header.
    if (key == "Content-Length")
        webserver_request.content_length = filter::string::convert_to_int(value);

    // Extract the ETag from a header.
    if (key == "If-None-Match")
        webserver_request.if_none_match = value;

    // Extract the relevant cookie.
    // When the browser has more than one cookie, it sends them all, e.g.:
    // Cookie: Session=abcdefghijklmnopqrstuvwxyz; foo=bar; extra=clutter
    // Bibledit is only interested in the "Session" one.
    if (key == "Cookie")
    {
        std::string cookie_data (value);
        if (size_t pos = cookie_data.find("Session="); pos != std::string::npos)
        {
            cookie_data.erase(0, pos + 8);
            pos = cookie_data.find(';');
            if (pos != std::string::npos)
                cookie_data.erase(pos);
        }
        webserver_request.session_identifier = cookie_data;
    }
}


// Examples:
// GET /index.html HTTP/1.1
// POST /api/data HTTP/1.1
// GET /css/stylesheet.css?1.0.1 HTTP/1.1
// POST /session/login?request= HTTP/1.1
void http_process_request_line(const std::string_view method, const std::string_view url,
                               [[maybe_unused]] std::string_view version, Webserver_Request& webserver_request)
{
    webserver_request.is_post = method == http::POST;

    webserver_request.get = url;

    // The GET or POST value may be, for example: stylesheet.css?1.0.1.
    // Split it up into two parts: The part before the ?, and the part after the ?.
    std::string query_data{};
    if (const auto pos = webserver_request.get.find('?'); pos != std::string::npos)
    {
        query_data = webserver_request.get.substr(pos + 1);
        webserver_request.get.resize(pos);
    }

    // Read and parse the GET data.
    if (not query_data.empty())
    {
        try
        {
            // Example input data: key1=value1&key2=value2#fragment
            // Remove the optional fragment.
            // Explode the data on the ampersand ( & ) and then on the equal sign ( = ).
            if (const size_t pos = query_data.find('#'); pos != std::string::npos)
                query_data.erase(pos);
            for (const auto& fragment : filter::string::explode(query_data, '&'))
            {
                std::vector<std::string> key_value = filter::string::explode(fragment, '=');
                // Handle situation that only the key is given.
                std::string value{};
                // Handle normal situation: Both key and value are given.
                if (key_value.size() == 2)
                    value = filter_url_url_decode(key_value.back());
                webserver_request.query.insert_or_assign(std::move(key_value.front()), std::move(value));
            }
        }
        catch (...)
        {
        }
    }
}


// Takes data POSTed from the browser, and parses it.
void http_parse_post (std::string content, Webserver_Request& webserver_request)
{
  // If there's no content, there's nothing to parse: Done.
  if (content.empty ())
    return;
  
  // Parse multipart data in a special way, and other data in the standard way.
  const bool multipart = webserver_request.content_type.find ("multipart") != std::string::npos;
  if (multipart) {
    http_parse_post_multipart (std::move(content), webserver_request);
  } else {
    http_parse_post_standard (std::move(content), webserver_request);
  }
}


// The function assembles the response to be given to the browser.
// code: an integer response code, normally this is 200.
// header: An extra header to be sent with the response. May be empty.
// contents: the response body to be sent.
// The function inserts the correct headers,
// and creates the entire result to be sent to the browser.
// In case parameter mhd_headers is given, instead of adding the headers to the response body,
// it now adds the relevant headers for the micro http daemon.
void http_assemble_response(Webserver_Request& webserver_request,
                            std::vector<std::pair<std::string, std::string>>* mhd_headers)
{
    const auto get_content_length = [&]
    {
        // Serving data: Take the length from the size of the reply.
        if (webserver_request.stream_file.empty())
            return webserver_request.reply.size();
        // Streaming a file: Take the file size as the length.
        return static_cast<std::size_t>(filter_url_filesize(webserver_request.stream_file));
    };

    // Assemble the HTTP response code fragment.
    const std::string http_response_code_fragment = filter_url_http_response_code_text(webserver_request.response_code);

    // Assemble the Content-Type.
    const auto get_content_type = [&]() -> std::string
    {
        // If already defined, take that.
        if (not webserver_request.response_content_type.empty())
            return webserver_request.response_content_type;
        // Content derived from extension.
        const std::string extension = filter::string::unicode_string_casefold(filter_url_get_extension(webserver_request.get));
        if (extension == "usfm")
            return "text/plain";
        if (extension.empty())
            return "text/html";
        if (extension == "sh")
            return "application/octet-stream";
        if (extension == "sqlite")
            return "application/octet-stream";
        if (extension == "download")
            return "application/octet-stream";
        // Nothing found: Derive from MIME type.
        if (const std::string ct = filter_url_get_mime_type(extension); not ct.empty())
            return ct;
        // No content type found: Take the default binary content type.
        return "application/octet-stream";
    };

    // Assemble the complete response for the browser.
    // The embedded web server needs all the headers.
    // The micro HTTP daemon needs fewer headers as it adds some on its own.
    std::vector<std::string> response{};
    const auto add_header_fn = [&](std::string_view key, std::string_view value)
    {
        if (mhd_headers)
            mhd_headers->emplace_back(key, value);
        else
        {
            std::string header;
            header.append(key).append(": ").append(value);
            response.emplace_back(std::move(header));
        }
    };
    if (not mhd_headers)
        response.push_back("HTTP/1.1 " + http_response_code_fragment);
    add_header_fn(http::Accept_Ranges, "bytes");
    if (not mhd_headers)
        add_header_fn(http::Content_Length, std::to_string(get_content_length()));
    add_header_fn(http::Content_Type, get_content_type());
    if (not webserver_request.etag.empty())
    {
        add_header_fn(http::Cache_Control, "max-age=120");
        add_header_fn(http::ETag, webserver_request.etag);
    }
    if (webserver_request.session_identifier.empty() or webserver_request.resend_cookie)
    {
        // If the browser did not send a cookie to the server, the server sends a new one to the browser.
        // Once a day, it resends the existing one, to refresh it in the browser.

        // The cookie consists of the following components:
        // * Name
        // * Value
        // * Zero or more attributes

        // Create a new identifier, and stores it in the cookie as name "Session".
        // The identifier is a long string of random letters and numbers.

        // The Path is given as / because typically the client connects to e.g. bibledit.org:8080/.
        // It would be good if the port number can be used with cookies also,
        // but it can't, see https://tools.ietf.org/html/rfc6265.

        // The Max-Age attribute is used to set the cookie’s expiration
        // as an interval of seconds in the future,
        // relative to the time the browser received the cookie.
        // If the expiry information were omitted from the cookie, closing the browser would remove the cookie.

        // The Secure attribute is set.
        // It is meant to keep cookie communication limited to encrypted transmission,
        // directing browsers to use cookies only via secure/encrypted connections.
        // Cookies with the Secure attribute should only be set over a secure connection.
        // If the Secure attribute is set and the connection is over http,
        // then the browser indicates:
        // This attempt to set a cookie via a Set-Cookie header was blocked
        // because it had the "Secure" attribute but was not received over a secure connection.
        // The result of this is that a user cannot login to Bibledit Cloud over a plain connection.
        // The localhost binding works because most browsers have special-case code
        // to treat connections to that host name as "secure", even if they don't use HTTPS.

        // The HttpOnly attribute means that the cookie can be accessed by the HTTP API only,
        // and not by for example JavaScript running in the browser.
        // This provides extra security.

        // The setting "SameSite" is set to "None" to enable cookies while embedded in e.g. NextCloud,
        // which works via an iframe on a different origin.
        // If set to "None", this only works on a secure connection.
        // On a plain connection, the browser says:
        // This attempt to set a cookie via a Set-Cookie header was blocked
        // because it had the "SameSite=None" attribute but did not have the "Secure" attribute,
        // which is required in order to use "SameSite=None".

        // If a user het logged into Bibledit via https,
        // and then next logs in via http, a plain connection,
        // then login fails.
        // The browser says this:
        // This attempt to set a cookie via a Set-Cookie header was blocked
        // because it was not sent over a secure connection
        // and would have overwritten a cookie with the Secure attribute.
        std::string identifier = webserver_request.session_identifier;
        if (identifier.empty())
            identifier = filter::string::get_new_random_string();
        std::string cookie = "Session=" + identifier + "; Path=/; Max-Age=2678400; HttpOnly";
        if (webserver_request.secure)
            cookie.append("; SameSite=None; Secure");
        add_header_fn(http::Set_Cookie, cookie);
    }
    if (webserver_request.header)
        add_header_fn(webserver_request.header.value().first, webserver_request.header.value().second);
    if (not mhd_headers)
        response.emplace_back();
    if (webserver_request.stream_file.empty())
    {
        // Serving data: Add the data from the "reply" property.
        response.push_back(webserver_request.reply);
    }
    else
    {
        // Streaming a file: Add empty string.
        // This triggers adding the new line between headers and body.
        if (not mhd_headers)
            response.emplace_back();
    }

    if (not mhd_headers)
    {
        std::string assembly{};
        for (unsigned int i = 0; i < response.size(); ++i)
        {
            if (i) assembly += '\n';
            assembly.append(response[i]);
        }
        webserver_request.reply = std::move(assembly);
    }
}


// This function serves a file and enables caching by the browser.
// It enables streaming the file straight from disk to the network connection,
// without loading it in memory first.
// By doing so, it uses little memory, independent of the size of the file it serves.
// $enable_cache: Whether to enable caching by the browser.
void http_stream_file (Webserver_Request& webserver_request, const bool enable_cache)
{
  // Full path to the file.
  const std::string url = filter_url_url_decode (webserver_request.get);
  // The URL likely starts with a slash, like this: /css/mouse.css
  // When creating a path out of that, the path will become this: /css/mouse.css
  // Such a path does not exist.
  // The path that is wanted is something like this:
  // /home/foo/bar/bibledit/css/mouse.css
  // So remove that starting slash.
  const std::string filename = filter_url_create_root_path ({url});
  
  // File size for browser caching.
  if (enable_cache) {
    const int size = filter_url_filesize (filename);
    webserver_request.etag = "\"" + std::to_string (size) + "\"";
  }
  
  // Deal with situation that the file in the browser's cache is up to date.
  // https://developers.google.com/web/fundamentals/performance/optimizing-content-efficiency/http-caching
  if (enable_cache) {
    if (webserver_request.etag == webserver_request.if_none_match) {
      webserver_request.response_code = 304;
      return;
    }
  }
  
  // Store the file name as a flag for processing the streaming.
  webserver_request.stream_file = filename;
}


// Obtain the host name from lines like this:
// 192.168.1.139:8080
// localhost:8080
// [::1]:8080
// [fe80::601:25ff:fe07:6801]:8080
std::string http_parse_host(std::string_view line)
{
    const auto ipv6_opener = line.find('[');
    const auto ipv6_closer = line.find(']');
    if (ipv6_opener != std::string_view::npos and ipv6_closer != std::string_view::npos)
    {
        // Square brackets? That's IPv6. Keep the brackets, drop the port.
        return std::string{line.substr(0, ipv6_closer + 1)};
    }

    // IPv4 or host name: Drop the port, if any.
    return std::string{line.substr(0, line.find(':'))};
}


// Parser for POSTed multipart data. It splits the multiple parts up, and then runs the standard parser.
static void http_parse_post_multipart (std::string content, Webserver_Request& webserver_request)
{
  // Get the boundary string from the content type.
  // Example content type:
  // multipart/form-data; boundary=----WebKitFormBoundarye9wsWKTf5zcLAGUn
  // The boundary, as used in the posted body, starts with two extra hyphens.
  const std::string content_type {webserver_request.content_type};
  constexpr std::string_view boundary_is {"boundary="};
  size_t pos = content_type.find(boundary_is);
  if (pos == std::string::npos)
    return;
  const std::string boundary = "--" + content_type.substr(pos + boundary_is.size());
  // Iterate over the posted body while it's longer than the boundary.
  while (content.size() > boundary.size()) {
    // The first boundary is expected to be located at position 0.
    // If it's not there, stop parsing right away.
    pos = content.find(boundary);
    if (pos)
      return;
    // Remove the first boundary plus any following carriage return or line feed after that boundary.
    content.erase(0, boundary.size());
    remove_cr_lf_at_start(content);
    // Find the boundary following the posted data fragment.
    pos = content.find(boundary);
    if (pos == std::string::npos)
      return;
    // Parse this chunk of data and then remove it.
    http_parse_post_standard (content.substr(0, pos), webserver_request);
    content.erase(0, pos);
  }
}


// Takes data POSTed from the browser, and parses it.
static void http_parse_post_standard (std::string content, Webserver_Request& webserver_request)
{
  // Read and parse the POST data.
  try {
    if (webserver_request.content_type.find(http::application_x_www_form_urlencoded) != std::string::npos) {
      webserver_request.post = parse_application_x_www_form_urlencoded(content);
      return;
    }
    if (webserver_request.content_type == http::text_plain) {
      webserver_request.post = parse_text_plain(content);
      return;
    }
    if (webserver_request.content_type.find(http::multipart_form_data) != std::string::npos) {
      parse_multipart_form_data(content, webserver_request.post);
      return;
    }
    throw std::runtime_error("Cannot parse content type " + webserver_request.content_type);
  }
  catch (const std::exception& exception) {
    database::logs::log(http::POST, "parsing error:", exception.what());
  }
}


static std::vector<std::pair<std::string,std::string>> parse_application_x_www_form_urlencoded(const std::string& post)
{
  // Example input data: key1=value1&key2=value2
  
  std::vector<std::pair<std::string,std::string>> result;
  
  // First explode the data on the ampersand ( & ).
  const std::vector<std::string> keys_values = filter::string::explode(post, '&');

  // Next explode each fragment on the equal sign ( = ).
  for (const auto& fragment : keys_values) {
    const std::vector<std::string> key_value = filter::string::explode(fragment, '=');
    // Handle situation that only the key is given.
    if (key_value.size() == 1)
      result.emplace_back(key_value.at(0), std::string());
    // Handle normal situation: Both key and value are given.
    if (key_value.size() == 2)
      result.emplace_back(key_value.at(0), filter_url_url_decode(key_value.at(1)));
  }

  return result;
}


static std::vector<std::pair<std::string,std::string>> parse_text_plain(const std::string& post)
{
  // Example input data:
  //   key1=value1\r\n
  //   key2=value2\r\n
  
  std::vector<std::pair<std::string,std::string>> result;
  
  // First explode the data on the carriage return and line feed ( \r\n ).
  std::vector<std::string> keys_values = filter::string::explode(post, "\r\n");
  for (auto & key_value : keys_values) {
    key_value = filter::string::replace ("\r", "", std::move(key_value));
    key_value = filter::string::replace ("\n", "", std::move(key_value));
  }
  
  // Next explode each fragment on the equal sign ( = ).
  for (const auto& fragment : keys_values) {
    std::vector<std::string> key_value = filter::string::explode(fragment, '=');
    // Handle situation that only the key is given.
    if (key_value.size() == 1)
      result.emplace_back(std::move(key_value.at(0)), std::string());
    // Handle normal situation: Both key and value are given.
    if (key_value.size() == 2)
      result.emplace_back(std::move(key_value.at(0)), std::move(key_value.at(1)));
  }
  
  return result;
}


void parse_multipart_form_data(std::string post, std::vector<std::pair<std::string,std::string>>& result)
{
  //const bool urlencoded = content_type.find ("urlencoded") != std::string::npos;

  // The first line looks similar to this:
  // Content-Disposition: form-data; name="data"; filename="file.txt"
  // Remove it from the input data.
  std::string content_disposition_line;
  {
    constexpr const std::string_view content_disposition {"Content-Disposition:"};
    if (post.find(content_disposition) != 0)
      throw std::runtime_error (std::string(content_disposition) + " not found right at the start of the POSTed data");
    const size_t pos = post.find_first_of("\r\n");
    content_disposition_line = post.substr(0, pos);
    post.erase(0, pos);
    remove_cr_lf_at_start(post);
  }

  // Special case: Extract the filename in case of a file upload.
  {
    constexpr const std::string_view filename_is {"filename="};
    std::string line {content_disposition_line};
    if (line.find (filename_is) != std::string::npos) {
      const size_t pos = line.find (filename_is);
      if (pos != std::string::npos) {
        line = line.substr (pos + filename_is.size() + 1);
        line = filter::string::trim (line);
        line.pop_back ();
        result.emplace_back("filename", line);
      }
    }
  }

  // Standard case: Extract the name, that is the "key" of the posted data.
  std::string name {content_disposition_line};
  constexpr const std::string_view name_is {"name="};
  if (const size_t pos1 = name.find (name_is); pos1 != std::string::npos) {
    name.erase(0, pos1 + name_is.size());
    if (const size_t pos2 = name.find(R"(")"); pos2 != std::string::npos) {
      name.erase(0, pos2 + 1);
      if (const size_t pos3 = name.find(R"(")"); pos3 != std::string::npos) {
        name.erase(pos3);
      }
    }
  }
  
  // The next, now first, line looks similar to this:
  // Content-Type: text/plain
  // It may be there, it also may be omitted.
  // Remove it from the input data if it's there.
  std::string content_type_line;
  {
    constexpr const std::string_view content_type {"Content-Type:"};
    if (post.find(content_type) == 0) {
      if (const size_t pos1 = post.find_first_of("\r\n"); pos1 != std::string::npos) {
        content_type_line = post.substr(0, pos1);
        post.erase(0, pos1);
        remove_cr_lf_at_start(post);
      }
    }
  }

  // Having removed the initial headers,
  // now remove the cr and lf that is between those headers and the posted payload.
  remove_cr_lf_at_start(post);

  // The posted data ends with cr lf. Remove those two.
  remove_cr_lf_at_end(post);

  // Store the data.
  result.emplace_back(name, post);
}


static void remove_cr_lf_at_start(std::string& post)
{
  for (int i{0}; i < 2; i++) {
    if (post.empty())
      continue;
    if (post.find_first_of("\r\n") == 0)
      post.erase(0, 1);
  }
}


static void remove_cr_lf_at_end(std::string& post)
{
  for (int i{0}; i < 2; i++) {
    if (post.empty())
      continue;
    if (const size_t pos = post.find_last_of("\r\n"); pos == post.size()-1)
      post.erase(pos, 1);
  }
}
