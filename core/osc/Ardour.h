// Ardour over OSC.
#pragma once
#include <map>
#include <string>
#include <set>
#include "Driver.h"

namespace snap::osc {

constexpr int kArdourPort = 3819;
constexpr int kArdourMaster = 1000;      // strip id of the master bus

// Ardour's own OSC: every strip addressed directly, no banks. Strip id = ssid - 1.
// From Ardour 8.12's source; not yet tried against a running Ardour.
class Ardour : public Driver {
public:
    explicit Ardour(Send send);

    std::vector<Event> receive(const std::uint8_t* data, std::size_t size) override;
    std::vector<Event> tick(double seconds) override;
    void set(const ParamId& p, double value) override;
    // Ardour does not report send changes, so they have to be asked for.
    void refresh() override;
    bool busy() const override { return !awaiting.empty(); }
    std::vector<Event> snapshot() const override;

private:
    void hello();
    void ask(int ssid);
    void emit(std::vector<Event>& out, int strip, LinkEvent::Type type, double value, int index = 0);
    void name(std::vector<Event>& out, int strip, const std::string& text);

    Send send;
    double silent = 1e9, poll = 0, readTime = 0;
    int next = 0;                        // strip whose sends are polled next
    std::map<int, std::string> names;
    std::map<ParamId, double> values;
    std::set<int> listed, awaiting;
};

} // namespace snap::osc
