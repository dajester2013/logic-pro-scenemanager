// Runs the real editor on made-up data, to look at it without Logic.
// `--shot <folder>` saves pictures of both windows and quits.
#include <juce_gui_basics/juce_gui_basics.h>
#include "../plugin/Editor.h"

namespace {

// Made-up scenes and channels.
void fill(Processor& proc) {
    using snap::Kind;
    const char* names[] = { "Kick", "Snare", "Hat", "Bass", "Gtr L", "Gtr R", "Keys", "Pad",
                            "Lead", "BV 1", "BV 2", "Host", "Click", "Talkbk", "Verb", "Main" };
    const char* types[] = { "Audio", "Audio", "Audio", "Audio", "Audio", "Audio", "Inst", "Inst",
                            "Audio", "Audio", "Audio", "Audio", "Inst", "Input", "Aux", "Output" };
    const juce::ScopedLock sl(proc.lock);
    auto& show = proc.show;
    for (int i = 0; i < 16; ++i) {
        show.strips[i] = names[i];
        show.types[names[i]] = types[i];
        proc.engine.live[{ i, Kind::Level, 0 }] = 0.7;
        proc.engine.live[{ i, Kind::Mute, 0 }] = 0.0;
    }
    const char* scenes[] = { "Pre-show", "Welcome", "Opening song", "Verse (down)", "Big chorus",
                             "Spoken word", "Announcements", "Closer", "Walk-out" };
    const double fades[] = { 0, 2, 1.5, 4, 0.5, 3, 2, 1, 6 };
    for (int i = 0; i < 9; ++i) {
        show.store(i + 1, scenes[i], proc.engine.live);
        show.scenes.back().fadeSeconds = fades[i];
        show.addCue(i + 1);
    }
    for (int i = 1; i < 9; ++i) show.scenes[i].tempo = i < 4 ? 78 : i < 7 ? 96.5 : 120;
    show.scenes[3].notes = "Watch BV 2. Keys come down under the vocal.";
    show.scenes[3].exclude.kinds = { Kind::Mute, Kind::Solo };
    show.scenes[3].values[{ 6, Kind::Level, 0 }] = 0.4;
    show.position = 2;
    show.safes.params = { { 11, Kind::Level, 0 }, { 11, Kind::Mute, 0 }, { 14, Kind::Level, 0 },
                          { 15, Kind::Level, 0 } };
    show.safes.strips = { 13 };
    show.safes.remember(show.strips);
}

// Saves a picture of a component.
void snapshot(juce::Component& c, const juce::File& file) {
    file.deleteFile();
    juce::FileOutputStream out(file);
    juce::PNGImageFormat().writeImageToStream(c.createComponentSnapshot(c.getLocalBounds()), out);
}

class Window : public juce::DocumentWindow {
public:
    Window() : DocumentWindow("Snapshots preview", juce::Colour(0xff323e44), allButtons) {}
    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
};

class App : public juce::JUCEApplication {
public:
    const juce::String getApplicationName() override { return "Snapshots Preview"; }
    const juce::String getApplicationVersion() override { return "0.1"; }

    void initialise(const juce::String&) override {
        proc = std::make_unique<Processor>();
        fill(*proc);
        auto editor = std::make_unique<Editor>(*proc);
        editor->selectCue(3);

        const auto args = getCommandLineParameterArray();
        if (args.size() == 2 && args[0] == "--shot") {
            const juce::File folder(args[1].unquoted());
            {
                const juce::ScopedLock sl(proc->lock);
                proc->show.altView = false;
            }
            Editor classic(*proc);
            classic.selectCue(3);
            snapshot(classic, folder.getChildFile("editor.png"));
            {
                const juce::ScopedLock sl(proc->lock);
                proc->show.altView = true;
                proc->show.useCues = false;
                proc->show.lastScene = 3;
                proc->show.cued = 3;
                proc->show.scenes[3].locked = true;
            }
            proc->selectedScene = 6;
            Editor other(*proc);
            snapshot(other, folder.getChildFile("alt.png"));
            SafeWindow safes(*proc, 0, [] {});
            snapshot(safes, folder.getChildFile("safes.png"));
            PortsWindow ports(*proc, [] {});
            snapshot(ports, folder.getChildFile("ports.png"));
            quit();
            return;
        }
        window = std::make_unique<Window>();
        window->setContentOwned(editor.release(), true);
        window->centreWithSize(window->getWidth(), window->getHeight());
        window->setVisible(true);
    }

    void shutdown() override {
        window.reset();     // the editor goes before its processor
        proc.reset();
    }

private:
    std::unique_ptr<Processor> proc;
    std::unique_ptr<Window> window;
};

} // namespace

START_JUCE_APPLICATION(App)
