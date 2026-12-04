#include "Ports.h"

std::unique_ptr<juce::MidiInput> openInput(const juce::String& name, juce::MidiInputCallback* callback) {
    for (auto& device : juce::MidiInput::getAvailableDevices())
        if (device.name == name) return juce::MidiInput::openDevice(device.identifier, callback);
    return nullptr;
}

std::unique_ptr<juce::MidiOutput> openOutput(const juce::String& name) {
    for (auto& device : juce::MidiOutput::getAvailableDevices())
        if (device.name == name) return juce::MidiOutput::openDevice(device.identifier);
    return nullptr;
}
