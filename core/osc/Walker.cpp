#include "Walker.h"

namespace snap::osc {
namespace {

// How long Logic gets after a button. Guesses: nothing here has been timed against Logic.
constexpr double kBetweenPresses = 0.05, kPageWait = 0.4, kPokeEvery = 1.5;

Kind kindOf(LinkEvent::Type t) {
    return t == LinkEvent::Type::Level ? Kind::Level : t == LinkEvent::Type::Pan ? Kind::Pan
         : t == LinkEvent::Type::Send ? Kind::Send : t == LinkEvent::Type::Mute ? Kind::Mute : Kind::Solo;
}

LinkEvent::Type typeOf(Kind k) {
    using Type = LinkEvent::Type;
    return k == Kind::Level ? Type::Level : k == Kind::Pan ? Type::Pan
         : k == Kind::Send ? Type::Send : k == Kind::Mute ? Type::Mute : Type::Solo;
}

} // namespace

Walker::Walker(Device::Send send) : device(send), output(send) {}

std::vector<Walker::Event> Walker::receive(const std::uint8_t* data, std::size_t size) {
    connected = true;
    auto events = device.receive(data, size);
    std::vector<Event> out;
    // While the bank is moving, what arrives cannot be placed; it is read on arrival.
    if (state != State::Idle || !homed) return out;
    for (auto& e : events) {
        const int strip = bank * kStrips + e.channel;
        remember(strip, e);
        out.push_back({ strip, e });
    }
    return out;
}

void Walker::remember(int strip, const LinkEvent& e) {
    if (e.type == LinkEvent::Type::Name) {
        if (e.name.empty()) names.erase(strip);
        else names[strip] = e.name;
    } else if (names.count(strip))
        values[{ strip, kindOf(e.type), e.index }] = e.value;
}

void Walker::set(const ParamId& p, double value) {
    if (p.strip >= 0 && p.strip < kMaxBanks * kStrips) pending[p] = value;
}

void Walker::refresh() { wantWalk = true; }

bool Walker::busy() const { return wantWalk || walking || !pending.empty() || state != State::Idle; }

void Walker::moveTo(int wanted) {
    target = wanted;
    state = State::Moving;
    wait = 0;
}

void Walker::arrived(std::vector<Event>& out) {
    const auto window = device.snapshot();       // everything Logic is showing now
    if (!walking) {
        for (auto& e : window) {
            remember(bank * kStrips + e.channel, e);
            out.push_back({ bank * kStrips + e.channel, e });
        }
        return;
    }
    std::string shown[kStrips];
    for (auto& e : window)
        if (e.type == LinkEvent::Type::Name) shown[e.channel] = e.name;
    // The same names again means the bank would not move: the end was already seen.
    bool same = bank > 0, any = false, gap = false;
    for (int ch = 0; ch < kStrips; ++ch) {
        auto before = names.find((bank - 1) * kStrips + ch);
        same = same && before != names.end() && before->second == shown[ch];
        any = any || !shown[ch].empty();
        gap = gap || shown[ch].empty();
    }
    if (!same && any) {
        for (auto& e : window) {
            remember(bank * kStrips + e.channel, e);
            out.push_back({ bank * kStrips + e.channel, e });
        }
        count = bank + 1;
        if (!gap && count < kMaxBanks) {
            moveTo(bank + 1);
            return;
        }
    } else
        count = bank;
    walking = false;
    // Forget channels that are no longer there.
    for (auto it = names.lower_bound(count * kStrips); it != names.end(); it = names.erase(it))
        out.push_back({ it->first, { LinkEvent::Type::Name, it->first % kStrips, 0, {} } });
}

std::vector<Walker::Event> Walker::tick(double seconds) {
    std::vector<Event> out;
    if (!connected) {
        // A button press from the advertised address raises Logic's "wants to connect"
        // alert. Bank down does nothing at the first bank.
        if ((poke += seconds) >= kPokeEvery) {
            poke = 0;
            device.press("/1/bank-");
        }
        return out;
    }
    if (startIn > 0 && (startIn -= seconds) <= 0) wantWalk = true;
    if (startIn > 0) return out;
    if (state != State::Idle && (wait -= seconds) > 0) return out;

    switch (state) {
        case State::Idle:
            if (wantWalk) {
                wantWalk = false;
                walking = true;
                if (!homed) {                    // bank down past the start from anywhere
                    homed = true;
                    bank = kMaxBanks;
                }
                moveTo(0);
            } else if (!pending.empty()) {
                bool here = false;
                for (auto it = pending.begin(); it != pending.end();) {
                    const ParamId p = it->first;
                    if (p.strip / kStrips != bank) {
                        ++it;
                        continue;
                    }
                    here = true;
                    const int ch = p.strip % kStrips;
                    const double v = it->second;
                    if (p.kind == Kind::Level) device.setLevel(ch, v);
                    else if (p.kind == Kind::Pan) device.setPan(ch, v);
                    else if (p.kind == Kind::Send) device.setSend(ch, p.index, v);
                    else if (p.kind == Kind::Mute) device.setMute(ch, v >= 0.5);
                    else if (p.kind == Kind::Solo) device.setSolo(ch, v >= 0.5);
                    values[p] = v;
                    it = pending.erase(it);
                }
                if (!here) moveTo(pending.begin()->first.strip / kStrips);
            } else
                device.tick(seconds);            // alternate pages so changes are reported
            break;
        case State::Moving:
            if (bank != target) {
                device.press(bank < target ? "/1/bank+" : "/1/bank-");
                bank += bank < target ? 1 : -1;
                wait = kBetweenPresses;
            } else {
                device.showPage(1);
                state = State::Page1;
                wait = kPageWait;
            }
            break;
        case State::Page1:
            device.showPage(2);
            state = State::Page2;
            wait = kPageWait;
            break;
        case State::Page2:
            state = State::Idle;
            arrived(out);
            break;
    }
    return out;
}

std::vector<Walker::Event> Walker::snapshot() const {
    std::vector<Event> out;
    for (auto& [strip, name] : names)
        out.push_back({ strip, { LinkEvent::Type::Name, strip % kStrips, 0, name } });
    for (auto& [p, v] : values)
        out.push_back({ p.strip, { typeOf(p.kind), p.strip % kStrips, v, {}, p.index } });
    return out;
}

} // namespace snap::osc
