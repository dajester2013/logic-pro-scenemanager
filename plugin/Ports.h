// MIDI port helpers.
#pragma once
#include <juce_audio_devices/juce_audio_devices.h>

// Off macOS there are no virtual ports, so open ones made beforehand (loopMIDI), by name.
// Both return nullptr if there is no such port or it is already taken.
std::unique_ptr<juce::MidiInput> openInput(const juce::String& name, juce::MidiInputCallback* callback);
std::unique_ptr<juce::MidiOutput> openOutput(const juce::String& name);
