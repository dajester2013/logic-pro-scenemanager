#pragma once
#include <functional>
#include <map>
#include <string>
#include "Osc.h"
#include "../LinkEvent.h"

// Logic's TouchOSC "LogicPad" surface, seen from the device's side.
// Ported from rosasynthesiz/logic-pro-mcp (MIT, see THIRD_PARTY.md). The behaviour it
// relies on is that project's measurement; this port has NOT been tried against Logic.
// The master fader address is from that project's address map and was never measured.
namespace snap::osc {

constexpr int kStrips = 8;              // one device shows one bank of 8
constexpr int kSends = 3;

class Device {
public:
    using Send = std::function<void(const Bytes&)>;
    explicit Device(Send s = {});

    std::vector<LinkEvent> receive(const std::uint8_t* data, std::size_t size);
    // Alternates pages while idle: Logic only reports the page being shown.
    void tick(double seconds);
    std::vector<LinkEvent> snapshot() const;

    void setLevel(int channel, double value);               // page 1
    void setPan(int channel, double value);                 // page 2
    void setSend(int channel, int send, double value);      // page 2
    void setMute(int channel, bool on);
    void setSolo(int channel, bool on);
    void press(const std::string& address);
    void flip(const char* what, int channel);    // press mute or solo regardless of state
    void showPage(int page);
    // The master fader is outside the bank. False until Logic has reported it.
    // Mixer position (from 0) of the first channel in the bank, as Logic reports it on
    // /1/track#1; -1 if it has not, or not as a number.
    int firstTrack() const { return first; }
    bool master(double& value) const;
    void setMaster(double value);                           // page 1

private:
    void write(int page, const std::string& address, double value);
    void toggle(const char* what, int channel, bool on);

    Send send;
    int page = 0;                       // 0: unknown
    double idle = 0;
    std::map<std::string, float> numbers;
    std::string names[kStrips];
    int first = -1;
};

} // namespace snap::osc
