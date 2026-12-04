#include "ControlPort.h"
#include "Ports.h"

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

void ControlPort::handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& m) {
    if (!m.isController() || m.getControllerValue() == 0 || !onCommand) return;
    const int number = m.getControllerNumber();
    if (number >= 80 && number <= 82)
        onCommand((Command) (number - 80), m.getControllerValue());
}
