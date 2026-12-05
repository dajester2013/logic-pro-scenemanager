// Ported from rosasynthesiz/logic-pro-mcp (MIT, see THIRD_PARTY.md).
#include "TouchOsc.h"
#include <algorithm>

namespace snap::osc {
namespace {

constexpr double kPageDwell = 1.0;

// "/1/volume3" with prefix "/1/volume" gives channel 2.
int channelAfter(const std::string& address, const std::string& prefix) {
    if (address.size() != prefix.size() + 1 || address.compare(0, prefix.size(), prefix) != 0) return -1;
    const int n = address.back() - '1';
    return n >= 0 && n < kStrips ? n : -1;
}

std::string at(const std::string& prefix, int channel) { return prefix + std::to_string(channel + 1); }

} // namespace

Device::Device(Send s) : send(std::move(s)) {}

std::vector<LinkEvent> Device::receive(const std::uint8_t* data, std::size_t size) {
    using Type = LinkEvent::Type;
    std::vector<LinkEvent> events;
    for (auto& m : decode(data, size)) {
        if (m.address.size() < 4 || (m.address[1] != '1' && m.address[1] != '2')) continue;
        const std::string page = m.address.substr(0, 2), rest = m.address.substr(2);

        if (const int ch = channelAfter(rest, "/trackname"); ch >= 0 && m.hasText) {
            const auto text = m.text == "-" ? std::string() : m.text;
            if (text != names[ch]) {
                names[ch] = text;
                events.push_back({ Type::Name, ch, 0, text });
            }
            continue;
        }
        if (m.address == "/1/track#1") {
            // Text or number: the format is not documented, so take the digits.
            int n = 0;
            if (m.hasNumber) n = (int) m.number;
            else
                for (char c : m.text)
                    if (c >= '0' && c <= '9' && n < 100000) n = n * 10 + (c - '0');
            first = n > 0 ? n - 1 : -1;
            continue;
        }
        if (!m.hasNumber) continue;
        numbers[m.address] = m.number;
        const double v = m.number;
        if (const int ch = channelAfter(m.address, "/1/volume"); ch >= 0)
            events.push_back({ Type::Level, ch, v });
        else if (const int p = channelAfter(m.address, "/2/pan"); p >= 0)
            events.push_back({ Type::Pan, p, v });
        else if (const int mute = channelAfter(rest, "/mute/1/"); mute >= 0)
            events.push_back({ Type::Mute, mute, v >= 0.5 ? 1.0 : 0.0 });
        else if (const int solo = channelAfter(rest, "/solo/1/"); solo >= 0)
            events.push_back({ Type::Solo, solo, v >= 0.5 ? 1.0 : 0.0 });
        else if (page == "/2" && rest.size() == 7 && rest.compare(0, 5, "/send") == 0) {
            const int s = rest[5] - '1', ch2 = rest[6] - '1';      // /2/send<send><strip>
            if (s >= 0 && s < kSends && ch2 >= 0 && ch2 < kStrips)
                events.push_back({ Type::Send, ch2, v, {}, s });
        }
    }
    return events;
}

void Device::tick(double seconds) {
    if ((idle += seconds) >= kPageDwell) showPage(page == 1 ? 2 : 1);
}

std::vector<LinkEvent> Device::snapshot() const {
    using Type = LinkEvent::Type;
    std::vector<LinkEvent> events;
    auto add = [&](const std::string& address, Type type, int ch, int index) {
        if (auto it = numbers.find(address); it != numbers.end())
            events.push_back({ type, ch, it->second, {}, index });
    };
    for (int ch = 0; ch < kStrips; ++ch) {
        events.push_back({ Type::Name, ch, 0, names[ch] });
        add(at("/1/volume", ch), Type::Level, ch, 0);
        add(at("/2/pan", ch), Type::Pan, ch, 0);
        // Mute and solo exist on both pages; page 1 is reported last and wins.
        for (const char* p : { "/2", "/1" }) {
            add(at(std::string(p) + "/mute/1/", ch), Type::Mute, ch, 0);
            add(at(std::string(p) + "/solo/1/", ch), Type::Solo, ch, 0);
        }
        for (int s = 0; s < kSends; ++s)
            add(at("/2/send" + std::to_string(s + 1), ch), Type::Send, ch, s);
    }
    return events;
}

void Device::setLevel(int ch, double value) {
    if (ch >= 0 && ch < kStrips) write(1, at("/1/volume", ch), value);
}

bool Device::master(double& value) const {
    const auto it = numbers.find("/1/mastervolume");
    if (it == numbers.end()) return false;
    value = it->second;
    return true;
}

void Device::setMaster(double value) { write(1, "/1/mastervolume", value); }

void Device::setPan(int ch, double value) {
    if (ch >= 0 && ch < kStrips) write(2, at("/2/pan", ch), value);
}

void Device::setSend(int ch, int s, double value) {
    if (ch >= 0 && ch < kStrips && s >= 0 && s < kSends)
        write(2, at("/2/send" + std::to_string(s + 1), ch), value);
}

void Device::setMute(int ch, bool on) { toggle("mute", ch, on); }

void Device::setSolo(int ch, bool on) { toggle("solo", ch, on); }

void Device::flip(const char* what, int ch) {
    if (ch < 0 || ch >= kStrips) return;
    showPage(1);
    press("/1/" + std::string(what) + "/1/" + std::to_string(ch + 1));
}

void Device::press(const std::string& address) {
    if (send) send(encode(address, 1.0f));
}

// Logic drops messages addressed to a page that is not showing.
void Device::showPage(int wanted) {
    idle = 0;
    if (page == wanted) return;
    page = wanted;
    if (send) send(encode("/" + std::to_string(wanted)));
}

void Device::write(int wanted, const std::string& address, double value) {
    showPage(wanted);
    const float v = (float) std::min(1.0, std::max(0.0, value));
    numbers[address] = v;
    if (send) send(encode(address, v));
}

// Buttons toggle, so press only when the known state differs.
void Device::toggle(const char* what, int ch, bool on) {
    if (ch < 0 || ch >= kStrips) return;
    const int current = page == 2 ? 2 : 1;
    const std::string tail = "/" + std::string(what) + "/1/" + std::to_string(ch + 1);
    auto known = numbers.find("/" + std::to_string(current) + tail);
    if (known == numbers.end()) known = numbers.find("/" + std::to_string(3 - current) + tail);
    if (known != numbers.end() && (known->second >= 0.5f) == on) return;
    showPage(current);
    numbers["/1" + tail] = numbers["/2" + tail] = on ? 1.0f : 0.0f;
    press("/" + std::to_string(current) + tail);
}

} // namespace snap::osc
