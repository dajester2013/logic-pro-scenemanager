#pragma once
#include <array>
#include <juce_core/juce_core.h>
#include "../../core/osc/Osc.h"
#include "../Link.h"

// Presents the plugin to Logic as eight TouchOSC iPads, 8 channels each.
// Strip id = device * 8 + channel.
// Ported from rosasynthesiz/logic-pro-mcp (MIT, see THIRD_PARTY.md).
class OscLink : public Link, private juce::Thread {
public:
    OscLink();
    ~OscLink() override;

    bool open() override;
    void send(const snap::ParamId& p, double value) override;   // Level, Pan, Send, Mute, Solo
    void tick(double seconds) override;
    void resync() override;

private:
    struct Unit {
        juce::DatagramSocket socket;
        snap::osc::Device device;
        bool heard = false;                 // has Logic sent anything yet
        double sincePoke = 0;
    };
    void run() override;                    // receive loop
    void advertise(int unit);
    void deliver(int unit, const std::vector<snap::LinkEvent>& events);

    juce::CriticalSection state;
    juce::String address;                   // this machine's network address
    std::array<Unit, snap::osc::kDevices> units;
    double sinceHeard = 0;
    int refreshStep = 0;
};
