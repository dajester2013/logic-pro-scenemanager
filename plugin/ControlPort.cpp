#include "ControlPort.h"

void ControlPort::open() {
   #if JUCE_MAC
    in = juce::MidiInput::createNewDevice("Snapshots Control", this);
    if (in != nullptr) in->start();
   #endif
}

void ControlPort::close() { in.reset(); }

void ControlPort::handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& m) {
    if (!m.isController() || m.getControllerValue() == 0 || !onCommand) return;
    const int number = m.getControllerNumber();
    if (number >= 80 && number <= 82)
        onCommand((Command) (number - 80), m.getControllerValue());
}
