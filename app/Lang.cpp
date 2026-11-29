#include "Lang.h"

#include <string>
#include <unordered_map>

namespace swtd::br41nrod
{
    namespace
    {
        lang::Language current = lang::Language::english;

        struct Entry { const char* en; const char* tr; };

        // Russian. Plural entries hold three forms separated by '|': 1 / 2-4 / 5+.
        const Entry russian[] = {
           #include "Lang_ru.inc"
        };

        const std::unordered_map<std::string, const char*>& russianMap()
        {
            static const auto m = []
            {
                std::unordered_map<std::string, const char*> r;
                for (const auto& e : russian) r.emplace (e.en, e.tr);
                return r;
            }();
            return m;
        }

        const char* lookup (const char* en)
        {
            if (current != lang::Language::russian) return nullptr;
            const auto& m = russianMap();
            const auto it = m.find (en);
            return it == m.end() ? nullptr : it->second;
        }
    }

    namespace lang
    {
        void set (Language l) { current = l; }
        Language get() { return current; }
        juce::String code() { return current == Language::russian ? "ru" : "en"; }

        Language fromCode (const juce::String& c)
        {
            if (c == "ru") return Language::russian;
            if (c == "en") return Language::english;
            const auto sys = juce::SystemStats::getUserLanguage().toLowerCase();
            const auto region = juce::SystemStats::getDisplayLanguage().toLowerCase();
            return sys.startsWith ("ru") || region.startsWith ("ru") ? Language::russian : Language::english;
        }

        juce::String nativeName (Language l)
        {
            return l == Language::russian ? juce::String::fromUTF8 ("Русский") : juce::String ("English");
        }
    }

    juce::String TR (const char* en)
    {
        if (const char* t = lookup (en)) return juce::String::fromUTF8 (t);
        return juce::String::fromUTF8 (en);
    }

    juce::String TRN (int n, const char* one, const char* many)
    {
        juce::String form;
        if (const char* t = lookup (one))
        {
            const auto forms = juce::StringArray::fromTokens (juce::String::fromUTF8 (t), "|", "");
            const int a = std::abs (n) % 100, b = a % 10;
            const int idx = (a >= 11 && a <= 14) ? 2 : (b == 1 ? 0 : (b >= 2 && b <= 4 ? 1 : 2));
            form = forms[juce::jmin (idx, forms.size() - 1)];
        }
        else form = juce::String::fromUTF8 (n == 1 ? one : many);
        return form.replace ("{0}", juce::String (n));
    }

    namespace lang_detail
    {
        juce::String fill (juce::String s, const juce::StringArray& a)
        {
            for (int i = 0; i < a.size(); ++i) s = s.replace ("{" + juce::String (i) + "}", a[i]);
            return s;
        }
    }
}
