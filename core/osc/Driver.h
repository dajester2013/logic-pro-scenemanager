#pragma once
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>
#include "Osc.h"
#include "../LinkEvent.h"
#include "../Model.h"

namespace snap::osc {

// How one DAW's mixer is reached over OSC. Knows the messages, not the network.
class Driver {
public:
    using Send = std::function<void(const Bytes&)>;
    using Event = std::pair<int, LinkEvent>;     // strip, event

    virtual ~Driver() = default;
    virtual std::vector<Event> receive(const std::uint8_t* data, std::size_t size) = 0;
    virtual std::vector<Event> tick(double seconds) = 0;
    virtual void set(const ParamId& p, double value) = 0;
    // Go and look at whatever is not reported by itself, before a Store.
    virtual void refresh() = 0;
    virtual bool busy() const = 0;               // true while still looking or sending
    virtual std::vector<Event> snapshot() const = 0;
    // True once after channels were found to have moved and have been looked up again.
    // Whatever was being sent was dropped, so the recall has to be repeated.
    virtual bool takeMoved() { return false; }
};

} // namespace snap::osc
