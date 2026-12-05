// Sends over Mackie.
#pragma once
#include "Mcu.h"
#include <set>

namespace snap::mcu {

constexpr int kSendSlots = kChannels;   // sends per channel: one Sends view, no paging

// Reads or sets sends the way Ardour's Mackie surface offers them: select a channel,
// press Send, press Flip, and that channel's sends are on the main unit's faders.
// (Seen working in Ardour 8.) Nothing is written unless the surface
// has lit both the Send and Flip LEDs, so faders are never moved in the wrong mode.
class SendSession {
public:
    using Output = std::function<void(int unit, const Bytes&)>;
    using Levels = std::map<int, std::map<int, double>>;   // channel -> slot -> level
    struct Reading { int channel, slot; double value; };

    explicit SendSession(Output out);
    void read(const std::vector<int>& channels);   // channel = unit * 8 + strip
    void write(const Levels& levels);
    bool active() const { return step >= 0; }
    bool reading() const { return active() && isRead; }
    void receive(int unit, const std::uint8_t* data, std::size_t size);
    std::vector<Reading> tick(double seconds);
    int skipped() const { return missed; }         // channels with no Sends view
    // Every channel was skipped: more likely a fault than a mixer without sends.
    bool foundNone() const { return !queue.empty() && (std::size_t) missed == queue.size(); }

private:
    void begin();
    void press(int unit, int note);

    Output output;
    Levels wanted;
    std::vector<int> queue;
    std::size_t at = 0;
    int step = -1, missed = 0;
    double wait = 0;
    bool isRead = false, sendLit = false, flipLit = false;
    std::set<int> selected;            // channels with a lit Select button
    std::string display;               // both display rows of the main unit, 56 characters each
    double fader[kChannels] = {};
};

} // namespace snap::mcu
