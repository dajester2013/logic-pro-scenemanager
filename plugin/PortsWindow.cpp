// Choosing MIDI ports (not used on macOS).
#include "PortsWindow.h"

namespace {

constexpr int kRows = 8;

class Panel : public juce::Component {
public:
    Panel(Processor& p, std::function<void()> done) : proc(p), finished(std::move(done)) {
        juce::StringArray outputs, inputs;
        for (auto& d : juce::MidiOutput::getAvailableDevices()) outputs.add(d.name);
        for (auto& d : juce::MidiInput::getAvailableDevices()) inputs.add(d.name);

        const juce::ScopedLock sl(proc.lock);
        for (int i = 0; i < kRows; ++i) {
            const auto unit = std::to_string(i + 1);
            add(unit + ".send", i == 0 ? "Unit 1 (main)" : "Unit " + juce::String(i + 1), outputs);
            add(unit + ".receive", {}, inputs);
        }
        add("control", "GO / cue control", inputs);

        for (auto* c : std::initializer_list<juce::Component*>{ &sendHead, &receiveHead, &note, &apply, &cancel })
            addAndMakeVisible(c);
        note.setText("Each unit is 8 channels. Applying reconnects; restart the DAW's control surface afterwards.",
                     juce::dontSendNotification);
        apply.onClick = [this] { save(); };
        cancel.onClick = [this] { finished(); };
        setSize(720, 410);
    }

    void resized() override {
        auto area = getLocalBounds().reduced(12);
        auto head = area.removeFromTop(24);
        head.removeFromLeft(130);
        sendHead.setBounds(head.removeFromLeft(283));
        receiveHead.setBounds(head);
        auto buttons = area.removeFromBottom(30);
        apply.setBounds(buttons.removeFromRight(100));
        buttons.removeFromRight(8);
        cancel.setBounds(buttons.removeFromRight(100));
        note.setBounds(area.removeFromBottom(30));

        size_t n = 0;
        for (int row = 0; row <= kRows; ++row) {
            auto line = area.removeFromTop(32).reduced(0, 3);
            labels[row]->setBounds(line.removeFromLeft(130));
            if (row == kRows) {          // control only receives
                line.removeFromLeft(283);
                boxes[(int) n++]->setBounds(line);
            } else {
                boxes[(int) n++]->setBounds(line.removeFromLeft(275));
                line.removeFromLeft(8);
                boxes[(int) n++]->setBounds(line);
            }
        }
    }

private:
    // Item 1 is "none". A chosen port that is not there now stays selectable.
    void add(const std::string& key, const juce::String& label, juce::StringArray names) {
        if (label.isNotEmpty()) addAndMakeVisible(labels.add(new juce::Label({}, label)));
        const auto current = juce::String::fromUTF8(proc.show.port(key).c_str());
        const bool missing = current.isNotEmpty() && !names.contains(current);
        if (missing) names.add(current);
        auto* box = boxes.add(new juce::ComboBox());
        box->addItem("(none)", 1);
        for (int i = 0; i < names.size(); ++i)
            box->addItem(missing && i == names.size() - 1 ? names[i] + "  (not found)" : names[i], i + 2);
        box->setSelectedId(current.isEmpty() ? 1 : names.indexOf(current) + 2, juce::dontSendNotification);
        addAndMakeVisible(box);
        keys.add(key);
        choices.push_back(names);
        before.add(current);
    }

    void save() {
        {
            const juce::ScopedLock sl(proc.lock);
            if (proc.show.locked) return;
            // Only what was changed is recorded, so the rest keep following the default names.
            for (int i = 0; i < boxes.size(); ++i) {
                const int id = boxes[i]->getSelectedId();
                const auto name = id >= 2 ? choices[(size_t) i][id - 2] : juce::String();
                if (name != before[i]) proc.show.ports[keys[i].toStdString()] = name.toStdString();
            }
        }
        proc.reopenPorts();
        finished();
    }

    Processor& proc;
    std::function<void()> finished;
    juce::OwnedArray<juce::Label> labels;
    juce::OwnedArray<juce::ComboBox> boxes;
    juce::StringArray keys, before;
    std::vector<juce::StringArray> choices;
    juce::Label sendHead{ {}, "Send to DAW" }, receiveHead{ {}, "Receive from DAW" }, note;
    juce::TextButton apply{ "Apply" }, cancel{ "Cancel" };
};

} // namespace

// Shows the window.
PortsWindow::PortsWindow(Processor& p, std::function<void()> onClose)
    : DocumentWindow("MIDI Ports",
                     juce::LookAndFeel::getDefaultLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId),
                     juce::DocumentWindow::closeButton),
      close(std::move(onClose)) {
    // The panel is destroyed by closing, so its buttons must not close from inside a click.
    setContentOwned(new Panel(p, [this] { closeButtonPressed(); }), true);
    setAlwaysOnTop(true);
    centreWithSize(getWidth(), getHeight());
    setVisible(true);
}

// Closed after the click has finished.
void PortsWindow::closeButtonPressed() {
    setVisible(false);
    juce::MessageManager::callAsync(close);
}
