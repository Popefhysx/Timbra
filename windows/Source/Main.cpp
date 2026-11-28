#include "MainComponent.h"

namespace timbra { int runSelfTest (const juce::File& log); }

class TimbraApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "Timbra"; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise (const juce::String& commandLine) override
    {
        // `Timbra --selftest <log>`: headless acceptance checks; exit code 0 when all pass.
        auto args = juce::StringArray::fromTokens (commandLine, true);
        args.trim();
        auto i = args.indexOf ("--selftest");
        if (i >= 0)
        {
            auto log = juce::File::getCurrentWorkingDirectory().getChildFile (args[i + 1].unquoted().isEmpty() ? "timbra-selftest.txt" : args[i + 1].unquoted());
            setApplicationReturnValue (timbra::runSelfTest (log));
            quit();
            return;
        }
        // `Timbra --screenshot <png> [dark]`: draws the main window to an image (for checks and docs).
        auto shot = args.indexOf ("--screenshot");
        if (shot >= 0)
        {
            timbra::MainComponent main;
            if (args.contains ("dark")) main.session.setDark (true);
            main.session.edit ([] (timbra::Project& p)
            {
                timbra::Track t2; t2.name = "Guest"; t2.monitor = true; p.tracks.push_back (t2);
                timbra::Track t3; t3.name = "Music Bed"; t3.stereo = true; t3.eq.enabled = true; p.tracks.push_back (t3);
                p.tracks[0].name = "Host (Voice)"; p.tracks[0].armed = true; p.tracks[0].boost = 12;
            });
            main.setSize (1400, 840);
            main.refresh();
            auto image = main.createComponentSnapshot (main.getLocalBounds(), true, 1.0f);
            auto file = juce::File::getCurrentWorkingDirectory().getChildFile (args[shot + 1].unquoted());
            file.deleteFile();
            juce::FileOutputStream out (file);
            juce::PNGImageFormat().writeImageToStream (image, out);
            if (args.contains ("dark")) main.session.setDark (false);     // don't change the saved setting
            quit();
            return;
        }
        window = std::make_unique<MainWindow>();
    }

    void shutdown() override { window = nullptr; }
    void systemRequestedQuit() override { quit(); }

    class MainWindow : public juce::DocumentWindow
    {
    public:
        MainWindow() : DocumentWindow ("Timbra", juce::Colours::white, DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new timbra::MainComponent(), true);
            setResizable (true, true);
            setResizeLimits (1100, 650, 10000, 10000);
            centreWithSize (1400, 840);
            setVisible (true);
        }
        void closeButtonPressed() override { JUCEApplication::getInstance()->systemRequestedQuit(); }
    };

private:
    std::unique_ptr<MainWindow> window;
};

START_JUCE_APPLICATION (TimbraApplication)
