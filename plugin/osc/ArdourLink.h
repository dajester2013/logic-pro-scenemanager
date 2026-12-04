#pragma once
#include <juce_core/juce_core.h>
#include "../../core/osc/Ardour.h"
#include "../Link.h"

// Talks to Ardour on this machine over its OSC port.
class ArdourLink : public Link, private juce::Thread {
public:
    ArdourLink();
    ~ArdourLink() override;

    bool open() override;
    void send(const snap::ParamId& p, double value) override;
    void tick(double seconds) override;
    void resync() override;
    bool canReadSends() const override { return true; }
    void readSends(const std::vector<int>&) override;
    bool sendsBusy() const override;

private:
    void run() override;
    void deliver(const std::vector<snap::osc::Ardour::Event>& events);

    juce::CriticalSection state;
    juce::DatagramSocket socket;
    snap::osc::Ardour ardour;
};
