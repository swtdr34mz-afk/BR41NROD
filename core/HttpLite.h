#pragma once
// The few bits of HTTP the phone remote needs: parse a request line, decode a query, escape JSON.

#include <map>
#include <string>

namespace swtd::br41nrod
{
    struct HttpRequest
    {
        bool ok = false;
        std::string method, path;
        std::map<std::string, std::string> query;
    };

    std::string urlDecode (const std::string& s);
    HttpRequest parseHttpRequest (const std::string& head);   // head = everything up to the blank line
    std::string jsonEscape (const std::string& s);            // without the surrounding quotes
    bool sameSecret (const std::string& a, const std::string& b);   // compare without early exit
}
