#pragma once
#include <set>
#include <utility>
#include "Osc.h"
#include "../Model.h"

namespace snap::osc {

// Logic over one TouchOSC surface, which shows 8 channels at a time. Learns the mixer by
// stepping the bank along it, and moves the bank to whatever has to be changed.
// Changes made in Logic outside the visible bank are only seen at the next refresh().
// NOT tried against Logic.
class Walker {
public:
    using Event = std::pair<int, LinkEvent>;     // strip, event
    static constexpr int kMaxBanks = 16;

    explicit Walker(Device::Send send);

    std::vector<Event> receive(const std::uint8_t* data, std::size_t size);
    std::vector<Event> tick(double seconds);
    void set(const ParamId& p, double value);    // sent when its bank is showing
    void refresh();                              // walk the whole mixer again
    bool busy() const;
    bool heard() const { return connected; }
    std::vector<Event> snapshot() const;

private:
    enum class State { Idle, Moving, Page1, Page2 };
    void moveTo(int bank);
    void arrived(std::vector<Event>& out);
    void remember(int strip, const LinkEvent& e);

    Device device;
    Device::Send output;
    State state = State::Idle;
    bool connected = false, walking = false, wantWalk = false, homed = false;
    int bank = 0, target = 0, count = 0;         // count: banks known to exist
    double wait = 0, startIn = 1.0, poke = 0;
    std::map<ParamId, double> pending;
    std::map<int, std::string> names;
    std::map<ParamId, double> values;
};

} // namespace snap::osc
