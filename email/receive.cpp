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
#include <database/logs.h>
#include <email/receive.h>
#ifdef HAVE_CLOUD
#include <curl/curl.h>
#endif
#include <config.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>
#include <database/config/general.h>
#include <filter/mail.h>
#include <filter/string.h>
#include <filter/url.h>
#include <notes/logic.h>
#include <webserver/request.h>


namespace email {


[[maybe_unused]] static bool mail_receive_running{false};


class flag_guard
{
    bool& m_flag;
public:
    explicit flag_guard(bool& flag) noexcept : m_flag (flag) {}
    ~flag_guard() { m_flag = false; }
    flag_guard (const flag_guard&) = delete;
    flag_guard& operator= (const flag_guard&) = delete;
    flag_guard (flag_guard&&) = delete;
    flag_guard& operator= (flag_guard&&) = delete;
};

void receive()
{
#ifdef HAVE_CLOUD
    // Bail out when the mail storage host has not been defined, rather than giving an error message.
    if (database::config::general::get_mail_storage_host().empty()) return;

    // One email receiver runs at a time.
    if (mail_receive_running) return;
    flag_guard mail_receiving (mail_receive_running);

    // Email count.
    std::string error;
    const int email_count = receive_count(error);
    // Messages start at number 1 instead of 0.
    for (int i = 1; i <= email_count; i++)
    {
        Webserver_Request webserver_request;
        Notes_Logic notes_logic(webserver_request);

        error.clear();
        const std::string message = receive_message(error);
        if (error.empty())
        {
            // Extract "from" and subject, and clean body.
            std::string from;
            std::string subject;
            std::string body;
            filter_mail_dissect(message, from, subject, body);

            database::logs::log("Processing email from", from, "with subject", subject);

            if (notes_logic.handleEmailComment(from, subject, body))
            {
            }
            else if (notes_logic.handleEmailNew(from, subject, body))
            {
            }
            else
            {
                database::logs::log("Could not allocate email from", from, "subject", subject);
                database::logs::log(body);
            }
        }
        else
        {
            database::logs::log("Error retrieving mail:", error);
        }
    }
#endif
}


struct cstring
{
    char* ptr;
    size_t len;
};


void init_string(cstring* s)
{
    s->len = 0;
    s->ptr = static_cast<char*>(malloc(s->len + 1));
    s->ptr[0] = '\0';
}


size_t writefunc(void* ptr, size_t size, size_t nmemb, cstring* s)
{
    size_t new_len = s->len + size * nmemb;
    char* new_ptr = static_cast<char*>(realloc(s->ptr, new_len + 1));
    if (!new_ptr) return 0;
    s->ptr = new_ptr;
    memcpy(s->ptr + s->len, ptr, size * nmemb);
    s->ptr[new_len] = '\0';
    s->len = new_len;
    return size * nmemb;
}


std::string url()
{
    std::string url;
    const char* pop3s = "POP3S";
    if (database::config::general::get_mail_storage_protocol() == pop3s) url.append(pop3s);
    else url.append("pop3");
    url.append("://");
    url.append(database::config::general::get_mail_storage_host());
    url.append(":");
    url.append(database::config::general::get_mail_storage_port());
    return url;
}


// Returns how many emails are waiting in the mail storage host's POP3 email inbox.
int receive_count(std::string& error, bool verbose)
{
#ifndef HAVE_CLOUD
    error = "Not implemented with embedded http library";
    if (verbose)
    {
    }
    return 0;
#endif

#ifdef HAVE_CLOUD
    CURL* curl;
    CURLcode res = CURLE_OK;

    cstring s;
    init_string(&s);

    curl = curl_easy_init();

    curl_easy_setopt(curl, CURLOPT_USERNAME, database::config::general::get_mail_storage_username ().c_str());
    curl_easy_setopt(curl, CURLOPT_PASSWORD, database::config::general::get_mail_storage_password ().c_str());

    curl_easy_setopt(curl, CURLOPT_URL, url ().c_str());

    curl_easy_setopt(curl, CURLOPT_USE_SSL, CURLUSESSL_ALL);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0);

    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writefunc);

    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &s);

    if (verbose)
    {
        curl_easy_setopt(curl, CURLOPT_DEBUGFUNCTION, filter_url_curl_debug_callback);
        curl_easy_setopt(curl, CURLOPT_VERBOSE, 1L);
    }

    // Some servers need this validation.
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "libcurl-agent/1.0");

    filter_url_curl_set_timeout(curl);

    res = curl_easy_perform(curl);

    int mailcount = 0;

    if (res == CURLE_OK)
    {
        if (s.ptr)
        {
            std::string response = s.ptr;
            response = filter::string::trim(response);
            mailcount = static_cast<int>(filter::string::explode(response, '\n').size());
        }
    }
    else
    {
        error = curl_easy_strerror(res);
    }

    if (s.ptr) free(s.ptr);

    curl_easy_cleanup(curl);

    return mailcount;
#endif
}


std::string receive_message(std::string& error)
{
#ifndef HAVE_CLOUD
    error = "Not implemented with embedded http library";
    return std::string();
#endif

#ifdef HAVE_CLOUD
    CURLcode res = CURLE_OK;

    cstring s{};
    init_string(&s);

    CURL* curl = curl_easy_init();

    curl_easy_setopt(curl, CURLOPT_USERNAME, database::config::general::get_mail_storage_username ().c_str());
    curl_easy_setopt(curl, CURLOPT_PASSWORD, database::config::general::get_mail_storage_password ().c_str());

    std::string message_url = url() + "/1";
    curl_easy_setopt(curl, CURLOPT_URL, message_url.c_str());

    curl_easy_setopt(curl, CURLOPT_USE_SSL, CURLUSESSL_ALL);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0);

    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writefunc);

    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &s);

    // Some servers need this validation.
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "libcurl-agent/1.0");

    filter_url_curl_set_timeout(curl);

    res = curl_easy_perform(curl);

    std::string body{};

    if (res == CURLE_OK)
    {
        if (s.ptr) body = s.ptr;
    }
    else
    {
        error = curl_easy_strerror(res);
    }

    // Set the DELE command.
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "DELE");

    // Do not perform a transfer as DELE returns no data.
    curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);

    // Perform the custom request.
    res = curl_easy_perform(curl);

    if (s.ptr) free(s.ptr);

    curl_easy_cleanup(curl);

    return body;
#endif
}
} // End namespace.
