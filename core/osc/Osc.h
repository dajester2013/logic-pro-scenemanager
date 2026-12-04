#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>
#include "../LinkEvent.h"

// Logic's TouchOSC "LogicPad" surface, seen from the device's side.
// Ported from rosasynthesiz/logic-pro-mcp (MIT, see THIRD_PARTY.md). The behaviour it
// relies on is that project's measurement; this port has NOT been tried against Logic.
namespace snap::osc {

constexpr int kStrips = 8;              // one device shows one bank of 8
constexpr int kDevices = 8;             // grouped side by side, as Mackie extenders are
constexpr int kSends = 3;

using Bytes = std::vector<std::uint8_t>;

struct Message {
    std::string address;
    bool hasNumber = false, hasText = false;
    float number = 0;
    std::string text;
};

Bytes encode(const std::string& address);                   // no argument
Bytes encode(const std::string& address, float value);
// Bundles are flattened. Malformed input yields nothing for the bad part.
std::vector<Message> decode(const std::uint8_t* data, std::size_t size);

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

private:
    void showPage(int page);
    void write(int page, const std::string& address, double value);
    void toggle(const char* what, int channel, bool on);

    Send send;
    int page = 0;                       // 0: unknown
    double idle = 0;
    std::map<std::string, float> numbers;
    std::string names[kStrips];
};

} // namespace snap::osc
