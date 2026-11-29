#pragma once
// Interface language. The English text is the key; other languages look it up in a table.
// Missing translations fall back to English, so nothing ever shows up empty.
//
//   TR ("Next song")                          plain text
//   TRF ("Song {0} / {1}", a, b)              with values
//   TRN (n, "{0} held note", "{0} held notes") singular/plural (Russian has three forms)

#include <juce_core/juce_core.h>

namespace swtd::br41nrod
{
    namespace lang
    {
        enum class Language { english, russian };

        void set (Language);
        Language get();
        juce::String code();                                  // "en", "ru"
        Language fromCode (const juce::String& code);         // "" = follow the computer's language
        juce::String nativeName (Language);                   // "English", "Русский"
    }

    juce::String TR (const char* english);
    juce::String TRN (int n, const char* englishOne, const char* englishMany);

    namespace lang_detail { juce::String fill (juce::String, const juce::StringArray&); }

    template <typename... Args>
    juce::String TRF (const char* english, const Args&... args)
    {
        juce::StringArray a;
        (a.add (juce::String (args)), ...);
        return lang_detail::fill (TR (english), a);
    }
}
