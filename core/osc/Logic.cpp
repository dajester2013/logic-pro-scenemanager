#include "Logic.h"
#include <algorithm>

namespace snap::osc {
namespace {

// How long Logic gets after a button. Guesses: nothing here has been timed against Logic.
constexpr double kBetweenPresses = 0.05, kPageWait = 0.4, kPokeEvery = 1.5;
constexpr double kHomeAfter = 1.0;      // quiet time before going back to the first bank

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

Logic::Logic(Send send) : device(send), output(send) {
    for (int b = 0; b < kMaxBanks; ++b) starts[b] = b * kStrips;
}

std::vector<Logic::Event> Logic::receive(const std::uint8_t* data, std::size_t size) {
    connected = true;
    auto events = device.receive(data, size);
    std::vector<Event> out;
    readMaster(out);                             // it does not move with the bank
    // While the bank is moving, what arrives cannot be placed; it is read on arrival.
    if (state != State::Idle || !homed) return out;
    for (auto& e : events) {
        const int strip = starts[bank] + e.channel;
        remember(strip, e);
        out.push_back({ strip, e });
    }
    return out;
}

void Logic::readMaster(std::vector<Event>& out) {
    double level = 0;
    if (!device.master(level)) return;
    if (!names.count(kMaster)) {
        // Always "Master", so scenes follow it between this link and the others.
        const LinkEvent name{ LinkEvent::Type::Name, 0, 0, "Master" };
        remember(kMaster, name);
        out.push_back({ kMaster, name });
    }
    const auto known = values.find({ kMaster, Kind::Level, 0 });
    if (known != values.end() && known->second == level) return;
    const LinkEvent e{ LinkEvent::Type::Level, 0, level, {} };
    remember(kMaster, e);
    out.push_back({ kMaster, e });
}

void Logic::remember(int strip, const LinkEvent& e) {
    if (e.type == LinkEvent::Type::Name) {
        if (e.name.empty()) names.erase(strip);
        else names[strip] = e.name;
    } else if (names.count(strip))
        values[{ strip, kindOf(e.type), e.index }] = e.value;
}

void Logic::set(const ParamId& p, double value) {
    if (p.strip == kMaster) {
        if (p.kind == Kind::Level) masterWanted = value;
        return;
    }
    if (p.kind == Kind::SendOn) return;          // TouchOSC has no message for it
    if (p.strip < 0 || p.strip >= kMaxBanks * kStrips || !names.count(p.strip)) return;
    quiet = 0;
    pending[p] = value;
}

void Logic::refresh() { wantWalk = true; }

bool Logic::busy() const { return connected && (wantWalk || walking || !pending.empty() || masterWanted >= 0
    || state != State::Idle); }

void Logic::moveTo(int wanted) {
    // Going down from a last bank that overlaps the one before, Logic's steps no longer
    // line up with ours: go all the way to the start and count up again.
    if (count > 0 && bank == count - 1 && wanted < bank && starts[bank] != bank * kStrips) {
        homing = true;
        bank = kMaxBanks;
    }
    target = wanted;
    state = State::Moving;
    wait = 0;
}

// Writes are fired without waiting to see what Logic shows: down to the first bank, then
// up one channel at a time, trusting that every press is taken.
void Logic::apply() {
    if (homeLeft > 0) {
        device.showPage(1);
        device.press("/1/bank-");
        --homeLeft;
        wait = kBetweenPresses;
        return;
    }
    writeMaster();
    for (auto it = pending.begin(); it != pending.end();) {
        const ParamId p = it->first;
        const int ch = p.strip - at;
        if (ch < 0 || ch >= kStrips) { ++it; continue; }
        const double v = it->second;
        const auto known = values.find(p);
        const bool flip = known == values.end() || (known->second >= 0.5) != (v >= 0.5);
        if (p.kind == Kind::Level) device.setLevel(ch, v);
        else if (p.kind == Kind::Pan) device.setPan(ch, v);
        else if (p.kind == Kind::Send) device.setSend(ch, p.index, v);
        else if (p.kind == Kind::Mute && flip) device.flip("mute", ch);
        else if (p.kind == Kind::Solo && flip) device.flip("solo", ch);
        values[p] = v;
        it = pending.erase(it);
    }
    if (pending.empty()) {                // let a fade or late replies arrive first
        state = State::Settle;
        wait = kPageWait;
        return;
    }
    if (pending.begin()->first.strip < at) {       // behind us: start over
        homeLeft = count;
        at = 0;
        return;
    }
    device.showPage(1);
    device.press("/1/track+");
    ++at;
    wait = kBetweenPresses;
}

void Logic::writeMaster() {
    if (masterWanted < 0) return;
    device.setMaster(masterWanted);
    values[{ kMaster, Kind::Level, 0 }] = masterWanted;
    masterWanted = -1;
}

void Logic::arrived(std::vector<Event>& out) {
    const auto window = device.snapshot();       // everything Logic is showing now
    if (walking) {
        // Where this bank starts, if Logic says something that makes sense: after the
        // one before and not beyond it. Otherwise banks are taken to be 8 apart.
        const int reported = device.firstTrack();
        if (bank == 0) starts[0] = 0;
        else if (reported > starts[bank - 1] && reported <= starts[bank - 1] + kStrips) starts[bank] = reported;
        else starts[bank] = starts[bank - 1] + kStrips;
    }
    const int start = starts[bank];
    if (!walking) {
        for (auto& e : window) {
            remember(start + e.channel, e);
            out.push_back({ start + e.channel, e });
        }
        return;
    }
    std::string shown[kStrips];
    for (auto& e : window)
        if (e.type == LinkEvent::Type::Name) shown[e.channel] = e.name;
    // The same names again means the bank would not move: the end was already seen.
    bool same = bank > 0, any = false, gap = false;
    for (int ch = 0; ch < kStrips; ++ch) {
        auto before = names.find((bank > 0 ? starts[bank - 1] : 0) + ch);
        same = same && before != names.end() && before->second == shown[ch];
        any = any || !shown[ch].empty();
        gap = gap || shown[ch].empty();
    }
    if (!same && any) {
        for (auto& e : window) {
            remember(start + e.channel, e);
            out.push_back({ start + e.channel, e });
        }
        count = bank + 1;
        // A bank that starts early is the last one: it overlaps the one before.
        const bool overlaps = bank > 0 && start < starts[bank - 1] + kStrips;
        if (!gap && !overlaps && count < kMaxBanks) {
            moveTo(bank + 1);
            return;
        }
    } else
        count = bank;
    walking = false;
    // Forget channels that are no longer there.
    const int total = count > 0 ? starts[count - 1] + kStrips : 0;
    for (auto it = names.lower_bound(total); it != names.end() && it->first < kMaster; it = names.erase(it))
        out.push_back({ it->first, { LinkEvent::Type::Name, it->first % kStrips, 0, {} } });
}

std::vector<Logic::Event> Logic::tick(double seconds) {
    std::vector<Event> out;
    if (!connected) {
        // A button press from the advertised address raises Logic's "wants to connect"
        // alert. A Logic that already knows us may say nothing until something changes,
        // and bank down changes nothing at the first bank, so go up and down in turn.
        if ((poke += seconds) >= kPokeEvery) {
            poke = 0;
            device.press((pokeUp = !pokeUp) ? "/1/bank+" : "/1/bank-");
        }
        return out;
    }
    if (startIn > 0 && (startIn -= seconds) <= 0) wantWalk = true;
    if (startIn > 0) return out;
    if (state == State::Settle && !pending.empty()) wait = 0;
    if (state != State::Idle && (wait -= seconds) > 0) return out;

    switch (state) {
        case State::Idle:
            writeMaster();
            if (wantWalk) {
                wantWalk = false;
                walking = true;
                // Down past the start from anywhere: Logic moves the bank by itself when
                // the user picks a channel, so where we left it cannot be trusted.
                homed = true;
                bank = kMaxBanks;
                away = true;
                moveTo(0);
            } else if (!pending.empty()) {
                // Start from the first bank, wherever the user left it. One press for
                // every known bank is enough to get there.
                homeLeft = count;
                at = 0;
                state = State::Applying;
                wait = 0;
            } else {
                quiet += seconds;
                if (away && quiet >= kHomeAfter) {
                    away = false;                // once: the user may move it afterwards
                    if (bank != 0) moveTo(0);
                } else
                    device.tick(seconds);        // alternate pages so changes are reported
            }
            break;
        case State::Applying:
            apply();
            break;
        case State::Settle:
            if (pending.empty()) {       // done: back to the first bank, and read it
                bank = count;
                away = false;
                moveTo(0);
            } else {                               // a fade carrying on, or another recall
                state = State::Applying;
                wait = 0;
            }
            break;
        case State::Moving:
            if (homing && bank == 0) homing = false;
            if (bank != (homing ? 0 : target)) {
                const bool up = !homing && bank < target;
                device.showPage(1);              // dropped while page 2 is showing
                device.press(up ? "/1/bank+" : "/1/bank-");
                bank += up ? 1 : -1;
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

std::vector<Logic::Event> Logic::snapshot() const {
    std::vector<Event> out;
    for (auto& [strip, name] : names)
        out.push_back({ strip, { LinkEvent::Type::Name, strip % kStrips, 0, name } });
    for (auto& [p, v] : values)
        out.push_back({ p.strip, { typeOf(p.kind), p.strip % kStrips, v, {}, p.index } });
    return out;
}

} // namespace snap::osc
