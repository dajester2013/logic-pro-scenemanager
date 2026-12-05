// The Mackie Control protocol, as a surface unit, the master fader and the type scanner.
#include "Mcu.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace snap::mcu {
namespace {

constexpr int kSoloNote = 0x08, kMuteNote = 0x10, kTouchNote = 0x68;
constexpr double kTouchHold = 0.2, kNameSettle = 0.3, kScanWait = 1.0;

struct Step { int note; const char* type; };
const Step kSteps[] = {
    { 0x3E, "MIDI" }, { 0x3F, "Input" }, { 0x40, "Audio" }, { 0x41, "Instrument" },
    { 0x42, "Aux" }, { 0x43, "Bus" }, { 0x44, "Output" },
};
// Length of the table above.
constexpr int kNumSteps = (int) (sizeof(kSteps) / sizeof(kSteps[0]));

double panToValue(int pan) { return (pan + 64) / 127.0; }

// Accepts only a whole number in pan range, such as "-64", "0" or "+63".
bool parsePan(const std::string& text, int& pan) {
    std::size_t i = (!text.empty() && (text[0] == '+' || text[0] == '-')) ? 1 : 0;
    if (i >= text.size() || text.size() - i > 2) return false;
    int n = 0;
    for (; i < text.size(); ++i) {
        if (text[i] < '0' || text[i] > '9') return false;
        n = n * 10 + (text[i] - '0');
    }
    if (text[0] == '-') n = -n;
    if (n < -64 || n > 63) return false;
    pan = n;
    return true;
}

// Without the padding spaces of a display cell.
std::string trimmed(const std::string& s) {
    const auto a = s.find_first_not_of(' ');
    if (a == std::string::npos) return {};
    return s.substr(a, s.find_last_not_of(' ') - a + 1);
}

} // namespace

Surface::Surface(Send s) : send(std::move(s)) {}

// Decodes faders, buttons and the display.
std::vector<Event> Surface::receive(const std::uint8_t* d, std::size_t size) {
    std::vector<Event> events;
    if (size == 0) return events;

    if (size == 3 && (d[0] & 0xF0) == 0xE0 && (d[0] & 0x0F) < kChannels) {      // fader
        const int ch = d[0] & 0x0F;
        const double v = ((d[2] << 7) | d[1]) / 16383.0;
        channels[ch].level = v;
        events.push_back({ Event::Type::Level, ch, v, {} });
    } else if (size == 3 && d[0] == 0x90 && (d[2] == 0 || d[2] == 127)) {       // button LED
        // Velocity 1 is a flashing LED (e.g. muted by another solo): not our state.
        const bool on = d[2] == 127;
        if (d[1] >= kSoloNote && d[1] < kSoloNote + kChannels) {
            channels[d[1] - kSoloNote].solo = on;
            events.push_back({ Event::Type::Solo, d[1] - kSoloNote, on ? 1.0 : 0.0, {} });
        } else if (d[1] >= kMuteNote && d[1] < kMuteNote + kChannels) {
            channels[d[1] - kMuteNote].mute = on;
            events.push_back({ Event::Type::Mute, d[1] - kMuteNote, on ? 1.0 : 0.0, {} });
        }
    } else if (size > 8 && d[0] == 0xF0 && d[1] == 0 && d[2] == 0 && d[3] == 0x66   // display
               && (d[4] == 0x14 || d[4] == 0x15) && d[5] == 0x12 && d[size - 1] == 0xF7) {
        std::size_t pos = d[6];
        for (std::size_t i = 7; i + 1 < size && pos < display.size(); ++i, ++pos)
            display[pos] = (char) d[i];
        for (int ch = 0; ch < kChannels; ++ch) {       // top row: 7 characters each
            readPan(ch, events);                       // bottom row
            auto& c = channels[ch];
            const auto text = trimmed(display.substr((std::size_t) ch * 7, 7));
            // Logic puts "Volume" where the name was while a fader is being moved. Taking
            // that for a rename would drop the channel out of its crossfade.
            if (text == c.name || text == "Volume") c.nameChanging = false;
            else if (!c.nameChanging || text != c.pending) {
                c.pending = text;
                c.pendingFor = 0;
                c.nameChanging = true;
            }
        }
    }
    return events;
}

// Releases touched faders and reports names once they settle.
std::vector<Event> Surface::tick(double seconds) {
    std::vector<Event> events;
    for (int ch = 0; ch < kChannels; ++ch) {
        auto& c = channels[ch];
        if (c.touchLeft > 0 && (c.touchLeft -= seconds) <= 0)
            emit(0x90, (std::uint8_t) (kTouchNote + ch), 0);
        if (c.panHold > 0 && (c.panHold -= seconds) <= 0) readPan(ch, events);
        if (c.nameChanging && (c.pendingFor += seconds) >= kNameSettle) {
            c.name = c.pending;
            c.nameChanging = false;
            events.push_back({ Event::Type::Name, ch, 0, c.name });
        }
    }
    return events;
}

// Everything known, to replay.
std::vector<Event> Surface::snapshot() const {
    std::vector<Event> events;
    for (int ch = 0; ch < kChannels; ++ch) {
        const auto& c = channels[ch];
        events.push_back({ Event::Type::Name, ch, 0, c.name });
        if (c.level >= 0) events.push_back({ Event::Type::Level, ch, c.level, {} });
        if (c.mute >= 0) events.push_back({ Event::Type::Mute, ch, (double) c.mute, {} });
        if (c.solo >= 0) events.push_back({ Event::Type::Solo, ch, (double) c.solo, {} });
        if (c.pan > -1000) events.push_back({ Event::Type::Pan, ch, panToValue(c.pan), {} });
    }
    return events;
}

// Touches the fader and moves it.
void Surface::setFader(int ch, double value) {
    if (ch < 0 || ch >= kChannels) return;
    auto& c = channels[ch];
    if (c.touchLeft <= 0) emit(0x90, (std::uint8_t) (kTouchNote + ch), 127);
    c.touchLeft = kTouchHold;
    c.level = std::min(1.0, std::max(0.0, value));
    const int v = (int) std::lround(c.level * 16383.0);
    emit((std::uint8_t) (0xE0 + ch), (std::uint8_t) (v & 127), (std::uint8_t) (v >> 7));
}

// Mute and solo are toggle buttons: press only if the state needs to change.
void Surface::setMute(int ch, bool on) {
    if (ch < 0 || ch >= kChannels || channels[ch].mute == (int) on) return;
    channels[ch].mute = on;
    press(kMuteNote + ch);
}

// Presses only if the state differs.
void Surface::setSolo(int ch, bool on) {
    if (ch < 0 || ch >= kChannels || channels[ch].solo == (int) on) return;
    channels[ch].solo = on;
    press(kSoloNote + ch);
}

// Turns the V-Pot by the difference from the shown value.
void Surface::setPan(int ch, double value) {
    if (ch < 0 || ch >= kChannels || !panMode) return;
    auto& c = channels[ch];
    if (c.pan <= -1000) return;
    const int target = (int) std::lround(std::min(1.0, std::max(0.0, value)) * 127.0) - 64;
    const int delta = target - c.pan;
    if (delta == 0) return;
    // Single-step messages, so that V-Pot acceleration cannot scale them.
    for (int i = 0; i < std::abs(delta); ++i)
        emit(0xB0, (std::uint8_t) (0x10 + ch), delta > 0 ? 0x01 : 0x41);
    c.pan = target;
    c.panHold = kTouchHold;
}

void Surface::setPanMode(bool on) { panMode = on; }

// Takes pan from the display's lower row.
void Surface::readPan(int ch, std::vector<Event>& events) {
    auto& c = channels[ch];
    int pan = 0;
    if (!panMode || c.panHold > 0 || !parsePan(trimmed(display.substr(56 + (std::size_t) ch * 7, 7)), pan)
        || pan == c.pan)
        return;
    c.pan = pan;
    events.push_back({ Event::Type::Pan, ch, panToValue(pan), {} });
}

// Button down then up.
void Surface::press(int note) {
    button(note, true);
    button(note, false);
}

// One edge of a button, for chords.
void Surface::button(int note, bool down) {
    emit(0x90, (std::uint8_t) note, down ? 127 : 0);
}

// Sends one three-byte message.
void Surface::emit(std::uint8_t a, std::uint8_t b, std::uint8_t c) {
    if (send) send({ a, b, c });
}

// True if the message was the master fader moving.
bool MasterFader::receive(const std::uint8_t* d, std::size_t size) {
    if (size != 3 || d[0] != 0xE0 + kChannels) return false;
    value = ((d[2] << 7) | d[1]) / 16383.0;
    return true;
}

// Moves the master fader.
void MasterFader::set(double wanted, const Surface::Send& send) {
    if (touchLeft <= 0) send({ 0x90, kTouchNote + kChannels, 127 });
    touchLeft = kTouchHold;
    value = std::min(1.0, std::max(0.0, wanted));
    const int v = (int) std::lround(value * 16383.0);
    send({ 0xE0 + kChannels, (std::uint8_t) (v & 127), (std::uint8_t) (v >> 7) });
}

// Releases the fader after a pause.
void MasterFader::tick(double seconds, const Surface::Send& send) {
    if (touchLeft > 0 && (touchLeft -= seconds) <= 0) send({ 0x90, kTouchNote + kChannels, 0 });
}

// Begins finding each channel's type.
void Scanner::start() {
    types.clear();
    step = 0;
    waited = -1;                 // first button not pressed yet
}

// Steps through the type filters; true once finished.
bool Scanner::tick(double seconds, const std::vector<std::string>& names,
                   const std::function<void(int, bool)>& button) {
    if (step < 0) return false;
    auto press = [&](int note) { button(note, true); button(note, false); };
    if (waited < 0) {
        if (step < kNumSteps) press(kSteps[step].note);
        else {
            // Logic keeps the last filter, so show every type again: holding one type
            // button and pressing others adds them to the view.
            button(kSteps[0].note, true);
            for (int i = 1; i < kNumSteps; ++i) press(kSteps[i].note);
            button(kSteps[0].note, false);
        }
        waited = 0;
        return false;
    }
    if ((waited += seconds) < kScanWait) return false;
    if (step < kNumSteps)
        for (auto& n : names) {
            if (n.empty()) continue;
            const char* type = kSteps[step].type;
            auto [it, added] = types.emplace(n, type);
            if (!added && it->second != type) it->second = "Mixed";    // duplicate names
        }
    waited = -1;
    if (++step <= kNumSteps) return false;
    step = -1;
    return true;
}

} // namespace snap::mcu
