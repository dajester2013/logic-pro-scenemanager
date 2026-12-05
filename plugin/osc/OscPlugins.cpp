// The list of OSC DAWs.
#include "OscPlugin.h"

// Which DAWs there are, and which hosts offer them.
const std::vector<OscPluginInfo>& oscPlugins() {
    static const std::vector<OscPluginInfo> all{
        { "ardour", "Ardour OSC (untested)",
          [](const juce::PluginHostType& h) { return !h.isLogic(); }, createArdourPlugin },
    };
    return all;
}
