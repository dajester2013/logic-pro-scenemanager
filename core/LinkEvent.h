// What links report.
#pragma once
#include <string>

namespace snap {

// What a link reports about one channel.
struct LinkEvent {
    // Bypass: 1 is bypassed. Gone: a send or plug-in that is no longer on the channel,
    // `value` holding its snap::Kind.
    enum class Type { Level, Mute, Solo, Name, Pan, Send, SendOn, Bypass, Gone };
    Type type;
    int channel;                // position within the reporting unit or device
    double value = 0;
    std::string name;           // Name events; empty means no channel here
    int index = 0;              // send number, or plug-in id (Show::plugins)
};

} // namespace snap
