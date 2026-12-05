// The MIDI ports window.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "Processor.h"

// Windows: which existing MIDI port each unit sends to and receives from.
class PortsWindow : public juce::DocumentWindow {
public:
    PortsWindow(Processor& p, std::function<void()> onClose);
    void closeButtonPressed() override;

private:
    std::function<void()> close;
};
