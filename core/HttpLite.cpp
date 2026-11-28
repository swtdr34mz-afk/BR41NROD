#include "HttpLite.h"

#include <cstdio>

namespace swtd::br41nrod
{
    static int hexVal (char c)
    {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    std::string urlDecode (const std::string& s)
    {
        std::string out;
        out.reserve (s.size());
        for (size_t i = 0; i < s.size(); ++i)
        {
            if (s[i] == '+') out += ' ';
            else if (s[i] == '%' && i + 2 < s.size() && hexVal (s[i + 1]) >= 0 && hexVal (s[i + 2]) >= 0)
            {
                out += (char) (hexVal (s[i + 1]) * 16 + hexVal (s[i + 2]));
                i += 2;
            }
            else out += s[i];
        }
        return out;
    }

    HttpRequest parseHttpRequest (const std::string& head)
    {
        HttpRequest r;
        const auto lineEnd = head.find ("\r\n");
        const std::string line = head.substr (0, lineEnd);
        const auto sp1 = line.find (' ');
        if (sp1 == std::string::npos) return r;
        const auto sp2 = line.find (' ', sp1 + 1);
        if (sp2 == std::string::npos) return r;
        if (line.compare (sp2 + 1, 5, "HTTP/") != 0) return r;

        r.method = line.substr (0, sp1);
        std::string target = line.substr (sp1 + 1, sp2 - sp1 - 1);
        if (target.empty() || target[0] != '/' || target.size() > 2048) return r;

        const auto q = target.find ('?');
        r.path = urlDecode (target.substr (0, q));
        if (q != std::string::npos)
        {
            const std::string qs = target.substr (q + 1);
            size_t start = 0;
            while (start <= qs.size())
            {
                auto amp = qs.find ('&', start);
                if (amp == std::string::npos) amp = qs.size();
                const std::string part = qs.substr (start, amp - start);
                if (! part.empty())
                {
                    const auto eq = part.find ('=');
                    r.query[urlDecode (part.substr (0, eq))] = eq == std::string::npos ? "" : urlDecode (part.substr (eq + 1));
                }
                start = amp + 1;
            }
        }
        r.ok = r.path.find ("..") == std::string::npos;
        return r;
    }

    std::string jsonEscape (const std::string& s)
    {
        std::string out;
        for (const unsigned char c : s)
        {
            switch (c)
            {
                case '"':  out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                default:
                    if (c < 0x20) { char buf[8]; std::snprintf (buf, sizeof buf, "\\u%04x", c); out += buf; }
                    else out += (char) c;
            }
        }
        return out;
    }

    bool sameSecret (const std::string& a, const std::string& b)
    {
        unsigned diff = (unsigned) (a.size() ^ b.size());
        for (size_t i = 0; i < a.size(); ++i) diff |= (unsigned) (a[i] ^ (i < b.size() ? b[i] : 0));
        return diff == 0;
    }
}
