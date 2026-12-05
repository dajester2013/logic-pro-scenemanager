// Opening MIDI ports by name.
#include "Ports.h"

// Null if there is no such input.
std::unique_ptr<juce::MidiInput> openInput(const juce::String& name, juce::MidiInputCallback* callback) {
    for (auto& device : juce::MidiInput::getAvailableDevices())
        if (device.name == name) return juce::MidiInput::openDevice(device.identifier, callback);
    return nullptr;
}

// Null if there is no such output.
std::unique_ptr<juce::MidiOutput> openOutput(const juce::String& name) {
    for (auto& device : juce::MidiOutput::getAvailableDevices())
        if (device.name == name) return juce::MidiOutput::openDevice(device.identifier);
    return nullptr;
}
