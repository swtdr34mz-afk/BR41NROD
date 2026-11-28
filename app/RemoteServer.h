#pragma once
// Phone remote: a tiny web server on the local network. Any phone on the same Wi-Fi opens the
// page (scan the QR code) and gets big buttons for next/previous song, start/stop, tap, tempo and
// panic, plus the setlist. Nothing to install on the phone.
//
// Every API call needs the secret key that is part of the QR code link. Commands are handed to
// the message thread; the page polls a small JSON state that the app refreshes ten times a second.

#include <juce_core/juce_core.h>

#include <atomic>
#include <map>
#include <memory>

namespace swtd::br41nrod
{
    class RemoteServer : private juce::Thread
    {
    public:
        RemoteServer();
        ~RemoteServer() override;

        bool start (int preferredPort, const juce::String& key);   // tries a few ports upwards
        void stop();
        bool isRunning() const { return running.load(); }
        int port() const { return boundPort.load(); }
        juce::String url() const;               // http://<lan address>:<port>/?k=<key>
        juce::String address() const;           // best LAN IPv4 address, or empty
        int connectedPhones() const;            // phones seen in the last few seconds

        // Message thread: what the phone shows.
        void setState (const juce::String& json);

        // Called on the message thread for each command: action ("next", "prev", "startstop", "tap",
        // "bpm", "nudge", "panic", "song") and an optional number.
        std::function<void (const juce::String& action, double value)> onCommand;

        static juce::String makeKey();          // 6 random digits

    private:
        void run() override;
        void handle (juce::StreamingSocket&);
        static juce::String page();

        juce::StreamingSocket listener;
        std::atomic<bool> running { false };
        std::atomic<int> boundPort { 0 };
        juce::String key;
        std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);

        juce::CriticalSection lock;
        juce::String stateJson { "{}" };
        std::map<juce::String, juce::int64> lastSeen;   // client address -> ms
        int badTries = 0;
        juce::int64 badWindowStart = 0;
    };
}
