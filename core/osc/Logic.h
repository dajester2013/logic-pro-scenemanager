#pragma once
#include <map>
#include <string>
#include "Driver.h"
#include "TouchOsc.h"

namespace snap::osc {

// Logic over one TouchOSC surface, which shows 8 channels at a time. Learns the mixer by
// stepping the bank along it, and moves the bank to whatever has to be changed.
// Changes made in Logic outside the visible bank are only seen at the next refresh().
// NOT tried against Logic.
class Logic : public Driver {
public:
    static constexpr int kMaxBanks = 16;
    static constexpr int kMaster = 1000;         // strip id of the master; level only

    explicit Logic(Send send);

    std::vector<Event> receive(const std::uint8_t* data, std::size_t size) override;
    std::vector<Event> tick(double seconds) override;
    void set(const ParamId& p, double value) override;   // sent when its bank is showing
    void refresh() override;                     // walk the whole mixer again
    bool busy() const override;                  // false until Logic has answered
    std::vector<Event> snapshot() const override;

private:
    enum class State { Idle, Moving, Page1, Page2, Applying, Settle };
    void readMaster(std::vector<Event>& out);
    void apply();
    void writeMaster();
    void moveTo(int bank);
    void arrived(std::vector<Event>& out);
    void remember(int strip, const LinkEvent& e);

    Device device;
    Send output;
    State state = State::Idle;
    bool connected = false, walking = false, wantWalk = false, homed = false;
    bool homing = false;                         // pressing down to the first bank on the way
    int starts[kMaxBanks];                       // first strip shown by each bank
    int bank = 0, target = 0, count = 0;         // count: banks known to exist
    double wait = 0, startIn = 1.0, poke = 0;
    bool away = false;                           // we have moved the bank or written since
    double quiet = 0;                            // time since there was anything to send
    int at = 0;                                  // while applying: first strip showing
    int homeLeft = 0;                            // presses still to make on the way there
    bool pokeUp = false;                         // which way the last poke went
    std::map<ParamId, double> pending;
    double masterWanted = -1;                    // level still to be sent; -1: none
    std::map<int, std::string> names;
    std::map<ParamId, double> values;
};

} // namespace snap::osc
