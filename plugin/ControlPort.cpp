// The control MIDI port: CC 80 GO, 81 Previous, 82 fire.
#include "ControlPort.h"
#include "Ports.h"

// Creates the port, or opens the chosen one off macOS.
void ControlPort::open(const juce::String& portName) {
    close();
   #if JUCE_MAC
    juce::ignoreUnused(portName);
    in = juce::MidiInput::createNewDevice("Snapshots Control", this);
   #else
    in = openInput(portName, this);
   #endif
    if (in != nullptr) in->start();
}

void ControlPort::close() { in.reset(); }

// Controller presses only.
void ControlPort::handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& m) {
    if (!m.isController() || m.getControllerValue() == 0 || !onCommand) return;
    const int number = m.getControllerNumber();
    if (number >= 80 && number <= 82)
        onCommand((Command) (number - 80), m.getControllerValue());
}
