// Ardour's OSC messages.
#include "Ardour.h"
#include <algorithm>
#include <iterator>

namespace snap::osc {
namespace {

// Audio and MIDI tracks and busses. The master is reported separately.
constexpr int kStripTypes = 1 + 2 + 4 + 8;
// Buttons, faders and pans, heartbeat, master. Strip numbers are arguments.
constexpr int kFeedback = 1 + 2 + 8 + 16;
constexpr int kFaderMode = 2;            // fader positions, leaving names alone
constexpr double kHelloAfter = 5.0, kPollEvery = 0.05, kReadTimeout = 2.0;

double clamp(double v) { return std::min(1.0, std::max(0.0, v)); }

} // namespace

Ardour::Ardour(Send s) : send(std::move(s)) {}

// Asks Ardour to report this surface's strips.
void Ardour::hello() {
    // Port 0: reply to wherever this came from.
    send(encodeList("/set_surface", { i32(0), i32(kStripTypes), i32(kFeedback), i32(kFaderMode),
                                      i32(0), i32(0), i32(0) }));
    send(encode("/strip/list"));
}

// Reconnects after silence and polls sends.
std::vector<Ardour::Event> Ardour::tick(double seconds) {
    // The heartbeat stops if Ardour closes or restarts; introduce ourselves again.
    if ((silent += seconds) >= kHelloAfter) {
        silent = 0;
        hello();
    }
    if (!awaiting.empty() && (readTime += seconds) >= kReadTimeout) awaiting.clear();
    if ((poll += seconds) < kPollEvery) return {};
    poll = 0;
    auto it = names.lower_bound(next);
    if (it == names.end() || it->first >= kArdourMaster) it = names.begin();
    if (it == names.end() || it->first >= kArdourMaster) return {};
    ask(it->first + 1);
    next = it->first + 1;
    return {};
}

void Ardour::ask(int ssid) { send(encodeList("/strip/sends", { i32(ssid) })); }

// Asks for every strip's sends.
void Ardour::refresh() {
    awaiting.clear();
    readTime = 0;
    for (auto& [strip, text] : names)
        if (strip < kArdourMaster) {
            awaiting.insert(strip);
            ask(strip + 1);
        }
}

// Writes one control.
void Ardour::set(const ParamId& p, double value) {
    const double v = clamp(value);
    values[p] = v;
    const int on = v >= 0.5 ? 1 : 0;
    if (p.strip == kArdourMaster) {
        if (p.kind == Kind::Level) send(encodeList("/master/fader", { f32(v) }));
        else if (p.kind == Kind::Pan) send(encodeList("/master/pan_stereo_position", { f32(v) }));
        else if (p.kind == Kind::Mute) send(encodeList("/master/mute", { i32(on) }));
        return;
    }
    if (p.strip < 0) return;
    const Value ssid = i32(p.strip + 1);
    if (p.kind == Kind::Level) send(encodeList("/strip/fader", { ssid, f32(v) }));
    else if (p.kind == Kind::Pan) send(encodeList("/strip/pan_stereo_position", { ssid, f32(v) }));
    else if (p.kind == Kind::Send) send(encodeList("/strip/send/fader", { ssid, i32(p.index + 1), f32(v) }));
    else if (p.kind == Kind::SendOn)
        send(encodeList("/strip/send/enable", { ssid, i32(p.index + 1), f32(on) }));
    else if (p.kind == Kind::Mute) send(encodeList("/strip/mute", { ssid, i32(on) }));
    else if (p.kind == Kind::Solo) send(encodeList("/strip/solo", { ssid, i32(on) }));
}

// Records a value and adds its event.
void Ardour::emit(std::vector<Event>& out, int strip, LinkEvent::Type type, double value, int index) {
    using Type = LinkEvent::Type;
    const Kind kind = type == Type::Level ? Kind::Level : type == Type::Pan ? Kind::Pan
                    : type == Type::Send ? Kind::Send : type == Type::SendOn ? Kind::SendOn
                    : type == Type::Mute ? Kind::Mute : Kind::Solo;
    values[{ strip, kind, index }] = value;
    out.push_back({ strip, { type, strip, value, {}, index } });
}

// Records a strip name.
void Ardour::name(std::vector<Event>& out, int strip, const std::string& text) {
    const bool empty = text.empty() || text == " ";
    if (empty) names.erase(strip);
    else names[strip] = text;
    out.push_back({ strip, { LinkEvent::Type::Name, strip, 0, empty ? std::string() : text } });
}

// Decodes Ardour's messages.
std::vector<Ardour::Event> Ardour::receive(const std::uint8_t* data, std::size_t size) {
    using Type = LinkEvent::Type;
    std::vector<Event> out;
    for (auto& m : decode(data, size)) {
        silent = 0;
        const auto& a = m.args;
        if (m.address == "#reply" || m.address == "/reply") {
            if (a.empty()) continue;
            if (a[0].isText && a[0].text == "end_route_list") {
                for (auto it = names.begin(); it != names.end();) {
                    const int strip = (it++)->first;
                    if (strip < kArdourMaster && !listed.count(strip)) name(out, strip, {});
                }
                listed.clear();
            } else if (a.size() >= 7 && a[0].isText && a[1].isText) {
                // type, name, inputs, outputs, mute, solo, ssid
                const int strip = (int) a[6].number - 1;
                if (strip < 0 || strip >= kArdourMaster) continue;
                listed.insert(strip);
                name(out, strip, a[1].text);
            }
        } else if (m.address == "/strip/list") {
            if (a.empty()) send(encode("/strip/list"));      // the strips changed
        } else if (m.address == "/strip/sends") {
            if (a.empty()) continue;
            // ssid, then for each send: bus ssid, name, number, fader position, active
            const int strip = (int) a[0].number - 1;
            awaiting.erase(strip);
            if (!names.count(strip)) continue;
            for (std::size_t i = 1; i + 4 < a.size(); i += 5) {
                const int index = (int) a[i + 2].number - 1;
                emit(out, strip, Type::Send, a[i + 3].number, index);
                emit(out, strip, Type::SendOn, a[i + 4].number >= 0.5f ? 1.0 : 0.0, index);
            }
        } else if (m.address.compare(0, 7, "/strip/") == 0 && a.size() >= 2) {
            const int strip = (int) a[0].number - 1;
            const std::string what = m.address.substr(7);
            if (strip < 0 || strip >= kArdourMaster) continue;
            if (what == "name" && a[1].isText) name(out, strip, a[1].text);
            else if (what == "fader") emit(out, strip, Type::Level, a[1].number);
            else if (what == "pan_stereo_position") emit(out, strip, Type::Pan, a[1].number);
            else if (what == "mute") emit(out, strip, Type::Mute, a[1].number >= 0.5f ? 1.0 : 0.0);
            else if (what == "solo") emit(out, strip, Type::Solo, a[1].number >= 0.5f ? 1.0 : 0.0);
        } else if (m.address.compare(0, 8, "/master/") == 0 && !a.empty()) {
            const std::string what = m.address.substr(8);
            if (what == "name" && a[0].isText) name(out, kArdourMaster, a[0].text);
            else if (what == "fader") emit(out, kArdourMaster, Type::Level, a[0].number);
            else if (what == "pan_stereo_position") emit(out, kArdourMaster, Type::Pan, a[0].number);
            else if (what == "mute") emit(out, kArdourMaster, Type::Mute, a[0].number >= 0.5f ? 1.0 : 0.0);
        }
    }
    return out;
}

// Everything known, to replay.
std::vector<Ardour::Event> Ardour::snapshot() const {
    using Type = LinkEvent::Type;
    std::vector<Event> out;
    for (auto& [strip, text] : names) out.push_back({ strip, { Type::Name, strip, 0, text } });
    for (auto& [p, v] : values) {
        const Type type = p.kind == Kind::Level ? Type::Level : p.kind == Kind::Pan ? Type::Pan
                        : p.kind == Kind::Send ? Type::Send : p.kind == Kind::SendOn ? Type::SendOn
                        : p.kind == Kind::Mute ? Type::Mute : Type::Solo;
        out.push_back({ p.strip, { type, p.strip, v, {}, p.index } });
    }
    return out;
}

} // namespace snap::osc
