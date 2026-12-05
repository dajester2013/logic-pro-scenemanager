// Per-DAW OSC set-up.
#pragma once
#include <memory>
#include <string>
#include <juce_audio_processors/juce_audio_processors.h>
#include "../../core/osc/Driver.h"

// One DAW's OSC support: how to reach it on the network, and its driver. To add a DAW,
// write one of these and list it in OscPlugins.cpp; its id also goes in Serialize.cpp.
class OscPlugin {
public:
    virtual ~OscPlugin() = default;
    // Bind the socket and do whatever makes the DAW notice us.
    virtual bool open(juce::DatagramSocket& socket) = 0;
    virtual juce::String host() const = 0;       // where to send
    virtual int port() const = 0;
    virtual bool accepts(const juce::String& from, int fromPort) const = 0;
    virtual std::unique_ptr<snap::osc::Driver> createDriver(snap::osc::Driver::Send send) = 0;
};

// One entry in the list of DAWs.
struct OscPluginInfo {
    std::string id;                              // saved with the show
    const char* label;
    bool (*offered)(const juce::PluginHostType&);
    std::unique_ptr<OscPlugin> (*create)();
};

const std::vector<OscPluginInfo>& oscPlugins();

std::unique_ptr<OscPlugin> createArdourPlugin();
