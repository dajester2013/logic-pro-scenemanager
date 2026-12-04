#pragma once
#include <juce_core/juce_core.h>
#include "../../core/osc/Walker.h"
#include "../Link.h"

// Presents the plugin to Logic as one TouchOSC iPad and walks it along the mixer.
// Advertising ported from rosasynthesiz/logic-pro-mcp (MIT, see THIRD_PARTY.md).
class OscLink : public Link, private juce::Thread {
public:
    OscLink();
    ~OscLink() override;

    bool open() override;
    void send(const snap::ParamId& p, double value) override;   // Level, Pan, Send, Mute, Solo
    void tick(double seconds) override;
    void resync() override;
    bool canReadSends() const override { return true; }         // here: walk the whole mixer
    void readSends(const std::vector<int>&) override;
    bool sendsBusy() const override;

private:
    void run() override;                    // receive loop
    void advertise();
    void deliver(const std::vector<snap::osc::Walker::Event>& events);

    juce::CriticalSection state;
    juce::String address;                   // this machine's network address
    juce::DatagramSocket socket;
    snap::osc::Walker walker;
};
