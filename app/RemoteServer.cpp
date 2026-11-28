#include "RemoteServer.h"

#include <juce_events/juce_events.h>

#include "BinaryData.h"
#include "HttpLite.h"

#include <cstring>

namespace swtd::br41nrod
{
    static juce::int64 msNow() { return (juce::int64) juce::Time::getMillisecondCounter(); }

    RemoteServer::RemoteServer() : juce::Thread ("BR41NROD remote") {}

    RemoteServer::~RemoteServer() { alive->store (false); stop(); }

    juce::String RemoteServer::makeKey()
    {
        juce::Random r (juce::Time::getHighResolutionTicks() ^ (juce::int64) juce::Time::currentTimeMillis());
        juce::String k;
        for (int i = 0; i < 6; ++i) k << juce::String (r.nextInt (10));
        return k;
    }

    bool RemoteServer::start (int preferredPort, const juce::String& secret)
    {
        stop();
        key = secret;
        for (int p = preferredPort; p < preferredPort + 10; ++p)
        {
            if (listener.createListener (p))
            {
                boundPort = p;
                running = true;
                startThread();
                return true;
            }
        }
        return false;
    }

    void RemoteServer::stop()
    {
        if (! running.exchange (false)) return;
        signalThreadShouldExit();
        listener.close();          // wakes up waitForNextConnection()
        stopThread (3000);
        boundPort = 0;
        const juce::ScopedLock sl (lock);
        lastSeen.clear();
    }

    juce::String RemoteServer::address() const
    {
       #if BR41NROD_SELFTEST
        if (auto fake = juce::SystemStats::getEnvironmentVariable ("BR41NROD_DEMO_IP", {}); fake.isNotEmpty()) return fake;
       #endif
        juce::Array<juce::IPAddress> all;
        juce::IPAddress::findAllAddresses (all, false);
        juce::String fallback;
        for (const auto& a : all)
        {
            const auto s = a.toString();
            if (s.startsWith ("127.") || s.startsWith ("169.254.") || s == "0.0.0.0") continue;
            const auto b = s.upToFirstOccurrenceOf (".", false, false).getIntValue();
            const auto c = s.fromFirstOccurrenceOf (".", false, false).upToFirstOccurrenceOf (".", false, false).getIntValue();
            if (s.startsWith ("192.168.") || b == 10 || (b == 172 && c >= 16 && c <= 31)) return s;   // home / venue Wi-Fi
            if (fallback.isEmpty()) fallback = s;
        }
        return fallback;
    }

    juce::String RemoteServer::url() const
    {
        const auto a = address();
        if (! running.load() || a.isEmpty()) return {};
        return "http://" + a + ":" + juce::String (boundPort.load()) + "/?k=" + key;
    }

    int RemoteServer::connectedPhones() const
    {
        const juce::ScopedLock sl (lock);
        const auto t = msNow();
        int n = 0;
        for (const auto& [addr, seen] : lastSeen) if (t - seen < 4000) ++n;
       #if BR41NROD_SELFTEST
        if (juce::SystemStats::getEnvironmentVariable ("BR41NROD_DEMO_IP", {}).isNotEmpty()) n = juce::jmax (n, 1);
       #endif
        return n;
    }

    void RemoteServer::setState (const juce::String& json)
    {
        const juce::ScopedLock sl (lock);
        stateJson = json;
    }

    juce::String RemoteServer::page()
    {
        return juce::String::fromUTF8 (BinaryData::RemotePage_html, BinaryData::RemotePage_htmlSize);
    }

    void RemoteServer::run()
    {
        while (! threadShouldExit())
        {
            std::unique_ptr<juce::StreamingSocket> client (listener.waitForNextConnection());
            if (client == nullptr)
            {
                if (threadShouldExit()) break;
                wait (50);
                continue;
            }
            handle (*client);
        }
    }

    static void respond (juce::StreamingSocket& s, int code, const char* type, const juce::String& body)
    {
        const char* reason = code == 200 ? "OK" : code == 403 ? "Forbidden" : code == 429 ? "Too Many Requests" : "Not Found";
        const auto utf8 = body.toRawUTF8();
        const auto len = (int) std::strlen (utf8);
        juce::String head;
        head << "HTTP/1.1 " << code << " " << reason << "\r\n"
             << "Content-Type: " << type << "\r\n"
             << "Content-Length: " << len << "\r\n"
             << "Cache-Control: no-store\r\n"
             << "X-Content-Type-Options: nosniff\r\n"
             << "Connection: close\r\n\r\n";
        s.write (head.toRawUTF8(), (int) std::strlen (head.toRawUTF8()));
        if (len > 0) s.write (utf8, len);
    }

    void RemoteServer::handle (juce::StreamingSocket& s)
    {
        // Read the request head (a phone sends a few hundred bytes).
        std::string head;
        char buf[2048];
        const auto deadline = msNow() + 2000;
        while (head.find ("\r\n\r\n") == std::string::npos && head.size() < 8192 && msNow() < deadline)
        {
            if (s.waitUntilReady (true, 200) != 1) continue;
            const int n = s.read (buf, (int) sizeof (buf), false);
            if (n <= 0) break;
            head.append (buf, (size_t) n);
        }
        const auto req = parseHttpRequest (head);
        if (! req.ok || req.method != "GET") { respond (s, 404, "text/plain", "Not found"); return; }

        if (req.path == "/" || req.path == "/index.html")
        {
            respond (s, 200, "text/html; charset=utf-8", page());
            return;
        }
        if (req.path == "/favicon.ico") { respond (s, 404, "text/plain", ""); return; }
        if (! req.path.starts_with ("/api/")) { respond (s, 404, "text/plain", "Not found"); return; }

        // API: needs the key. Too many wrong keys in a minute: refuse for a while.
        {
            const juce::ScopedLock sl (lock);
            const auto t = msNow();
            if (t - badWindowStart > 60000) { badWindowStart = t; badTries = 0; }
            if (badTries > 30) { respond (s, 429, "text/plain", "Slow down"); return; }
            const auto it = req.query.find ("k");
            if (it == req.query.end() || ! sameSecret (it->second, key.toStdString()))
            {
                ++badTries;
                respond (s, 403, "text/plain", "Wrong key");
                return;
            }
            lastSeen[s.getHostName()] = t;
        }

        if (req.path == "/api/state")
        {
            juce::String json;
            { const juce::ScopedLock sl (lock); json = stateJson; }
            respond (s, 200, "application/json", json);
            return;
        }
        if (req.path == "/api/cmd")
        {
            const auto a = req.query.find ("a");
            const auto v = req.query.find ("v");
            const juce::String action = a == req.query.end() ? juce::String() : juce::String (a->second);
            const double value = v == req.query.end() ? 0.0 : juce::String (v->second).getDoubleValue();
            static const juce::StringArray allowed { "next", "prev", "startstop", "tap", "bpm", "nudge", "panic", "song" };
            if (! allowed.contains (action)) { respond (s, 404, "application/json", "{\"ok\":false}"); return; }
            juce::MessageManager::callAsync ([this, alive = alive, action, value]
            {
                if (alive->load() && onCommand) onCommand (action, value);
            });
            respond (s, 200, "application/json", "{\"ok\":true}");
            return;
        }
        respond (s, 404, "text/plain", "Not found");
    }
}
