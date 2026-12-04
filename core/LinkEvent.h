#pragma once
#include <string>

namespace snap {

// What a link (Mackie or OSC) reports about one channel.
struct LinkEvent {
    enum class Type { Level, Mute, Solo, Name, Pan, Send, SendOn };
    Type type;
    int channel;                // position within the reporting unit or device
    double value = 0;
    std::string name;           // Name events; empty means no channel here
    int index = 0;              // send number
};

} // namespace snap
