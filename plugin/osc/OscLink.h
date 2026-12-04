#pragma once
#include <juce_core/juce_core.h>
#include "OscPlugin.h"
#include "../Link.h"

// The link for any OSC plugin: socket, receive thread and locking.
class OscLink : public Link, private juce::Thread {
public:
    explicit OscLink(std::unique_ptr<OscPlugin> plugin);
    ~OscLink() override;

    bool open() override;
    void send(const snap::ParamId& p, double value) override;
    void tick(double seconds) override;
    void resync() override;
    bool takeMoved() override;
    bool canReadSends() const override { return true; }
    void readSends(const std::vector<int>&) override;
    bool sendsBusy() const override;

private:
    void run() override;                    // receive loop
    void deliver(const std::vector<snap::osc::Driver::Event>& events);

    juce::CriticalSection state;            // guards the driver
    std::unique_ptr<OscPlugin> plugin;
    juce::DatagramSocket socket;
    std::unique_ptr<snap::osc::Driver> driver;
};
