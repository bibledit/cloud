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
#include <config.h>
#include <exception>
#include <functional>
#include <iomanip>
#include <map>
#include <sstream>
#include <stdlib.h>
#include <config/logic.h>
#include <database/logs.h>
#include <filter/google.h>
#include <filter/shell.h>
#include <filter/string.h>
#include <filter/url.h>
#include <nlohmann/json.hpp>


namespace filter::google {
std::pair<std::string, std::string> get_json_key_value_error()
{
    const std::string path = config::logic::google_translate_json_key_path();

    if (not file_or_dir_exists(path))
    {
        return {{}, "Cannot find the JSON key to access Google Translate while looking for file " + path};
    }

    std::string error;
    std::string value = filter_url_file_get_contents(path);
    if (value.empty())
        error = "The key at " + path + " is empty";

    return {value, error};
}


// This runs $ gcloud auth activate-service-account --key-file=key.json.
// It returns whether activation was successful,
// plus the resulting output of the command.
std::pair<bool, std::string> activate_service_account()
{
    std::ostringstream command;
    command << filter::shell::get_executable_name(filter::shell::Executable::gcloud);
    command << " auth activate-service-account --quiet --key-file=";
    command << std::quoted(config::logic::google_translate_json_key_path());
    std::string out_err;
    const int result = filter::shell::run(command.str(), out_err);
    return {(result == 0), out_err};
}


static std::string google_access_token{};

// This runs $ gcloud auth application-default print-access-token.
// It returns whether the command was successful,
// plus the resulting output of the command.
std::pair<bool, std::string> print_store_access_token()
{
    // Set the path to the JSON key in the environment for gcloud to use.
#ifdef HAVE_CLOUD
    setenv("GOOGLE_APPLICATION_CREDENTIALS", config::logic::google_translate_json_key_path().c_str(), 1);
#endif
    // Print the access token.
    const std::string command{
        std::string(shell::get_executable_name(shell::Executable::gcloud)) +
        " auth application-default print-access-token"
    };
    std::string out_err;
    const int result = shell::run(command, out_err);
    // Check on success.
    bool success = result == 0;
    // Store the token if it was received, else clear it.
    // Trim the token to remove any new line it likely contains.
    if (success)
        google_access_token = string::trim(out_err);
    else
        google_access_token.clear();
    // Done.
    return {success, out_err};
}


// Refreshes the Google access token.
void refresh_access_token()
{
    // Check whether the JSON keys exists, if not, bail out.
    if (not file_or_dir_exists(config::logic::google_translate_json_key_path()))
        return;

    // Refresh the token.
    const auto [success, token] = print_store_access_token();

    database::logs::log("Google access token:", token);
}


// This makes an authenticated call to the Google Translate API.
// Pass the text to be translated.
// Pass the source language code and the target language code.
// It returns whether the call was successful, plus the translated text, plus the error
std::tuple<bool, std::string, std::string> translate(const std::string& text, const char* source, const char* target)
{
    // From the shell, run these two commands to translate a string.
    // $ export GOOGLE_APPLICATION_CREDENTIALS=`pwd`"/googletranslate.json"
    // $ curl -s -X POST -H "Content-Type: application/json" -H "Authorization: Bearer "$(gcloud auth application-default print-access-token) --data "{ 'q': 'The quick brown fox jumps over the lazy dog', 'source': 'en', 'target': 'fr', 'format': 'text' }" "https://translation.googleapis.com/language/translate/v2"

    // The URL of the translation REST API.
    const std::string url{"https://translation.googleapis.com/language/translate/v2"};

    // Create the JSON data and POST it.
    const nlohmann::json translation_data {
        {"q", text},
        {"source", source},
        {"target", target},
        {"format", "text"},
    };
    std::string post_data = nlohmann::to_string(translation_data);
    std::string error;
    bool burst{false};
    bool check_certificate{false};
    const std::vector<std::pair<std::string, std::string>> headers{
        {"Content-Type", "application/json"},
        {"Authorization", "Bearer " + google_access_token}
    };
    std::string translation = filter_url_http_post(url, post_data, {}, error, burst, check_certificate, headers);
    bool success{error.empty()};

    // Parse the translation JSON.
    // Example:
    // {
    //   "data": {
    //     "translations": [
    //       {
    //       "translatedText": "Ιησούς ο Χριστός ο Μεσσίας"
    //       }
    //     ]
    //   }
    // }
    if (error.empty())
    {
        try
        {
            nlohmann::json j_object = nlohmann::json::parse(translation);
            translation = j_object.at("data").at("translations").at(0).at("translatedText");
        }
        catch (const std::exception& exception)
        {
            error = exception.what();
            error.append(" - ");
            error.append(translation);
            success = false;
            translation.clear();
        }
    }

    if (not error.empty())
        database::logs::log("Error while translating text:", error);

    // Done.
    return {success, translation, error};
}


// This asks the Google Translate API for the list of supported languages.
// It returns a container with a pair of <language code, language name>.
// The language name is given in the $target language.
std::vector<std::pair<std::string, std::string>> get_languages(const std::string& target)
{
    // From the shell, run these two commands to translate a string.
    // $ export GOOGLE_APPLICATION_CREDENTIALS=`pwd`"/googletranslate.json"
    // $ curl -s -X POST -H "Content-Type: application/json; charset=utf-8" -H "Authorization: Bearer "$(gcloud auth application-default print-access-token) --data "{ 'target': 'en' }" "https://translation.googleapis.com/language/translate/v2/languages"

    // The URL of the translation REST API.
    const std::string url{"https://translation.googleapis.com/language/translate/v2/languages"};

    // Create the JSON data to post.
    const nlohmann::json request_data {
        {"target", target}
    };
    const std::string post_data = nlohmann::to_string(request_data);

    std::string error;
    bool burst{false};
    bool check_certificate{false};
    const std::vector<std::pair<std::string, std::string>> headers{
        {"Content-Type", "application/json; charset=utf-8"},
        {"Authorization", "Bearer " + google_access_token}
    };
    std::string result_json = filter_url_http_post(url, post_data, {}, error, burst, check_certificate, headers);

    // Parse the resulting JSON.
    // Example:
    // {
    //   "data": {
    //     "languages": [
    //       {
    //         "language": "zh-CN",
    //         "name": "Chinese (Simplified)"
    //       },
    //       {
    //         "language": "he",
    //         "name": "Hebrew"
    //       },
    //       {
    //         "language": "zu",
    //         "name": "Zulu"
    //       }
    //     ]
    //   }
    // }
    std::vector<std::pair<std::string, std::string>> language_codes_names;
    if (error.empty())
    {
        try
        {
            nlohmann::json json_object = nlohmann::json::parse(result_json);
            nlohmann::json languages = json_object.at("data").at("languages");
            std::ranges::for_each(languages, [&language_codes_names](const auto& pair)
            {
                std::string language = pair.at("language");
                std::string name = pair.at("name");
                language_codes_names.emplace_back(std::move(language), std::move(name));
            });
        }
        catch (const std::exception& exception)
        {
            error = exception.what();
            error.append(" - ");
            error.append(result_json);
            language_codes_names.clear();
        }
    }

    if (!error.empty())
    {
        database::logs::log("Error while getting Google Translate supported languages:", error);
        language_codes_names.clear();
    }

    // Done.
    return language_codes_names;
}
}
