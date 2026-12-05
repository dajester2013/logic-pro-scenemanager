// The control MIDI port.
#pragma once
#include <juce_audio_devices/juce_audio_devices.h>

// "Snapshots Control" virtual MIDI port, used with either link:
// CC 80 GO, CC 81 Previous, CC 82 fire cue number <value>.
class ControlPort : private juce::MidiInputCallback {
public:
    enum class Command { Go, Previous, Fire };
    std::function<void(Command, int)> onCommand;   // called on the MIDI thread

    void open(const juce::String& portName);   // the name is ignored on macOS
    void close();

private:
    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& m) override;
    std::unique_ptr<juce::MidiInput> in;
};
