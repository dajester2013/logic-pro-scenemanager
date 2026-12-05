#include "OscPlugin.h"

const std::vector<OscPluginInfo>& oscPlugins() {
    static const std::vector<OscPluginInfo> all{
        { "ardour", "Ardour OSC (untested)",
          [](const juce::PluginHostType& h) { return !h.isLogic(); }, createArdourPlugin },
    };
    return all;
}
