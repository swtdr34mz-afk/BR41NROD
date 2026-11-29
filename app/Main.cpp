// SWTD AUDIO · BR41NROD
// Standalone app entry point: one window, settings stored in the user's app-data folder.

#include <juce_gui_basics/juce_gui_basics.h>

#include "MainComponent.h"

namespace swtd::br41nrod
{
    class MainWindow : public juce::DocumentWindow
    {
    public:
        MainWindow (const juce::String& name, juce::PropertiesFile& s)
            : DocumentWindow (name, colours::background, DocumentWindow::allButtons), settings (s)
        {
            setUsingNativeTitleBar (true);
            buildContent();
            setResizable (true, true);
            setResizeLimits (1180, 620, 10000, 10000);

            const auto saved = settings.getValue ("windowState");
            if (saved.isEmpty() || ! restoreWindowStateFromString (saved))
                centreWithSize (1280, 820);

            setVisible (true);
        }

        ~MainWindow() override
        {
            settings.setValue ("windowState", getWindowStateAsString());
            settings.saveIfNeeded();
        }

        // Remember size and position as soon as they change, so a crash or forced quit keeps them.
        void moved() override   { DocumentWindow::moved();   rememberState(); }
        void resized() override { DocumentWindow::resized(); rememberState(); }

        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }

    private:
        void buildContent()
        {
            auto* content = new MainComponent (settings);
            content->onLanguageChanged = [this]
            {
                const auto bounds = getBounds();
                clearContentComponent();   // closes the old interface (saves the setlist) before the new one opens the ports
                buildContent();
                setBounds (bounds);
            };
            setContentOwned (content, false);
        }

        void rememberState()
        {
            if (isVisible() && ! isMinimised())
                settings.setValue ("windowState", getWindowStateAsString());
        }

        juce::PropertiesFile& settings;
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
    };

    class Application : public juce::JUCEApplication
    {
    public:
        const juce::String getApplicationName() override    { return JUCE_APPLICATION_NAME_STRING; }
        const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
        bool moreThanOneInstanceAllowed() override          { return false; }

        void initialise (const juce::String&) override
        {
            juce::PropertiesFile::Options o;
            o.applicationName = "BR41NROD";
            o.folderName = "SWTD AUDIO";
            o.filenameSuffix = ".settings";
            o.osxLibrarySubFolder = "Application Support";
            o.storageFormat = juce::PropertiesFile::storeAsXML;
            properties.setStorageParameters (o);

            auto* settings = properties.getUserSettings();
            if (settings == nullptr || ! settings->isValidFile())
            {
                // Damaged settings: keep a copy, start fresh, tell the user.
                auto file = o.getDefaultFile();
                if (file.existsAsFile())
                    file.copyFileTo (file.withFileExtension (".broken"));
                file.deleteFile();
                properties.closeFiles();
                properties.setStorageParameters (o);
                settings = properties.getUserSettings();
                lang::set (lang::fromCode ({}));
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, TR ("Settings reset"),
                    TR ("Your BR41NROD settings could not be read, so the defaults are used. A copy was kept next to the settings file."));
            }

            lang::set (lang::fromCode (settings->getValue ("language")));
           #if BR41NROD_SELFTEST
            if (auto lng = juce::SystemStats::getEnvironmentVariable ("BR41NROD_LANG", {}); lng.isNotEmpty()) lang::set (lang::fromCode (lng));
            if (auto scale = juce::SystemStats::getEnvironmentVariable ("BR41NROD_SCALE", {}).getFloatValue(); scale > 0.5f)
                juce::Desktop::getInstance().setGlobalScaleFactor (scale);
           #endif
            window = std::make_unique<MainWindow> (getApplicationName(), *settings);
        }

        void shutdown() override
        {
            window = nullptr;
            properties.saveIfNeeded();
        }

        void systemRequestedQuit() override { quit(); }
        void anotherInstanceStarted (const juce::String&) override
        {
            if (window != nullptr) window->toFront (true);
        }

    private:
        juce::ApplicationProperties properties;
        std::unique_ptr<MainWindow> window;
    };
}

START_JUCE_APPLICATION (swtd::br41nrod::Application)
