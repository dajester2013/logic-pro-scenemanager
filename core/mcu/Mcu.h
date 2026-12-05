// Mackie Control protocol.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>
#include "../LinkEvent.h"

// Mackie Control protocol, seen from the hardware's side. Written from general
// knowledge of the protocol and NOT yet verified against Logic.
namespace snap::mcu {

constexpr int kUnits = 8;                      // 1 main unit + 7 extenders
constexpr int kChannels = 8;

using Bytes = std::vector<std::uint8_t>;

using Event = LinkEvent;

// One emulated 8-channel unit.
class Surface {
public:
    using Send = std::function<void(const Bytes&)>;
    explicit Surface(Send s = {});

    std::vector<Event> receive(const std::uint8_t* data, std::size_t size);
    // Releases idle faders and reports names that have stopped changing.
    std::vector<Event> tick(double seconds);
    std::vector<Event> snapshot() const;       // everything currently known

    void setFader(int channel, double value);
    void setMute(int channel, bool on);
    void setSolo(int channel, bool on);
    // Turns the V-Pot until the displayed value should match. Needs a known value.
    void setPan(int channel, double value);
    // False while the V-Pots are assigned to something other than pan.
    void setPanMode(bool on);
    void press(int note);
    void button(int note, bool down);

private:
    struct Channel {
        double level = -1;                     // -1: unknown
        int mute = -1, solo = -1;
        std::string name, pending;
        double pendingFor = 0, touchLeft = 0;
        bool nameChanging = false;
        int pan = -1000;                       // -64..63; -1000: unknown
        double panHold = 0;                    // display lags while we are turning
    };
    void emit(std::uint8_t a, std::uint8_t b, std::uint8_t c);
    void readPan(int channel, std::vector<Event>& events);
    bool panMode = true;

    Send send;
    Channel channels[kChannels];
    std::string display = std::string(112, ' ');
};

// The main unit's ninth fader. It has no display, mute or solo.
class MasterFader {
public:
    // True if the message was this fader; level() is then up to date.
    bool receive(const std::uint8_t* data, std::size_t size);
    void set(double value, const Surface::Send& send);
    void tick(double seconds, const Surface::Send& send);   // releases the touch
    double level() const { return value; }                  // -1: not seen yet

private:
    double value = -1, touchLeft = 0;
};

// Finds each channel's type by stepping through Logic's Global View filters.
class Scanner {
public:
    void start();
    bool active() const { return step >= 0; }
    // `names` is what the units show now. `button` holds or releases one on the main unit.
    // Returns true on the call that finishes the scan.
    bool tick(double seconds, const std::vector<std::string>& names,
              const std::function<void(int, bool)>& button);

    std::map<std::string, std::string> types;  // channel name -> type

private:
    int step = -1;
    double waited = 0;
};

} // namespace snap::mcu
