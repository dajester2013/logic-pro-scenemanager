// Talks to Ardour on this machine over its OSC port.
#include "OscPlugin.h"
#include "../../core/osc/Ardour.h"

namespace {

class ArdourPlugin : public OscPlugin {
public:
    bool open(juce::DatagramSocket& socket) override { return socket.bindToPort(0, "127.0.0.1"); }
    juce::String host() const override { return "127.0.0.1"; }
    int port() const override { return snap::osc::kArdourPort; }
    bool accepts(const juce::String&, int fromPort) const override { return fromPort == snap::osc::kArdourPort; }
    std::unique_ptr<snap::osc::Driver> createDriver(snap::osc::Driver::Send send) override {
        return std::make_unique<snap::osc::Ardour>(std::move(send));
    }
};

} // namespace

std::unique_ptr<OscPlugin> createArdourPlugin() { return std::make_unique<ArdourPlugin>(); }
