#include "McuLink.h"
#include "../Ports.h"

using snap::LinkEvent;

namespace {
// The master fader comes after the last channel.
constexpr int kMasterStrip = snap::mcu::kUnits * snap::mcu::kChannels;
}

#if ! JUCE_MAC
namespace {
// Temporary, for bringing up Windows hosts: what arrives, in %TEMP%\snapshots-midi.log.
// Meters are left out, and it stops after 3000 lines.
std::atomic<int> logged { 0 };
juce::File logFile() {
    return juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("snapshots-midi.log");
}
void logMidi(const juce::String& line) {
    if (logged++ < 20000)
        logFile().appendText(juce::String(juce::Time::getMillisecondCounter()) + " " + line + "\n");
}
void restartLog() {
    logFile().deleteFile();
    logged = 0;
}
} // namespace
#endif

McuLink::McuLink(const snap::Show& ports) {
    chosen.ports = ports.ports;
    for (auto& unit : units)
        unit.surface = snap::mcu::Surface([&unit](const snap::mcu::Bytes& b) {
            if (unit.out != nullptr)
                unit.out->sendMessageNow(juce::MidiMessage(b.data(), (int) b.size()));
        });
}

McuLink::~McuLink() { close(); }

bool McuLink::open() {
    bool ok = false;
   #if JUCE_MAC   // virtual ports
    ok = true;
    for (size_t i = 0; i < units.size(); ++i) {
        const auto portName = "Snapshots " + juce::String((int) i + 1);
        units[i].out = juce::MidiOutput::createNewDevice(portName);
        units[i].in = juce::MidiInput::createNewDevice(portName, this);
        ok = ok && units[i].out != nullptr && units[i].in != nullptr;
    }
   #else
    // Every unit that has both its ports. Two each, because a loopback port would hand
    // us back our own messages.
    for (size_t i = 0; i < units.size(); ++i) {
        const auto key = std::to_string(i + 1);
        const auto sendTo = juce::String::fromUTF8(chosen.port(key + ".send").c_str()),
                   receiveFrom = juce::String::fromUTF8(chosen.port(key + ".receive").c_str());
        if (sendTo.isEmpty() || sendTo == receiveFrom) continue;
        auto out = openOutput(sendTo);
        auto in = openInput(receiveFrom, this);
        if (out == nullptr || in == nullptr) continue;
        units[i].out = std::move(out);
        units[i].in = std::move(in);
        ok = true;
        logMidi("opened unit " + juce::String((int) i + 1));
    }
   #endif
    if (!ok) { close(); return false; }
    for (auto& unit : units)
        if (unit.in != nullptr) unit.in->start();
    return true;
}

void McuLink::close() {
    // Inputs first and without the lock: stopping waits for running callbacks.
    for (auto& unit : units) unit.in.reset();
    const juce::ScopedLock sl(state);
    for (auto& unit : units) unit.out.reset();
}

// Sends are collected and set together once writing has stopped, so a crossfade ends
// before the surface is switched over. Anything else waits while it is switched.
void McuLink::send(const snap::ParamId& p, double value) {
    const juce::ScopedLock sl(state);
    quiet = 0;
    if (p.kind == snap::Kind::Send) {
        if (canReadSends() && p.strip >= 0 && p.strip < kMasterStrip && p.index < snap::mcu::kSendSlots)
            waiting[p.strip][p.index] = value;
    }
    else if (session.active()) held[p] = value;
    else write(p, value);
}

void McuLink::write(const snap::ParamId& p, double value) {
    if (p.strip == kMasterStrip) {
        if (p.kind == snap::Kind::Level)
            master.set(value, [this](const snap::mcu::Bytes& b) { emitMain(b); });
        return;
    }
    const int unit = p.strip / snap::mcu::kChannels, channel = p.strip % snap::mcu::kChannels;
    if (p.strip < 0 || unit >= snap::mcu::kUnits) return;
    auto& surface = units[(size_t) unit].surface;
    if (p.kind == snap::Kind::Level) surface.setFader(channel, value);
    else if (p.kind == snap::Kind::Pan) surface.setPan(channel, value);
    else if (p.kind == snap::Kind::Mute) surface.setMute(channel, value >= 0.5);
    else if (p.kind == snap::Kind::Solo) surface.setSolo(channel, value >= 0.5);
}

void McuLink::emitTo(int unit, const snap::mcu::Bytes& b) {
   #if ! JUCE_MAC
    logMidi("out " + juce::String(unit + 1) + ": " + juce::String::toHexString(b.data(), (int) b.size()));
   #endif
    if (unit >= 0 && unit < snap::mcu::kUnits && units[(size_t) unit].out != nullptr)
        units[(size_t) unit].out->sendMessageNow(juce::MidiMessage(b.data(), (int) b.size()));
}

void McuLink::readSends(const std::vector<int>& strips) {
    const juce::ScopedLock sl(state);
    if (session.active()) return;
    std::vector<int> channels;
    for (int s : strips)
        if (s >= 0 && s < kMasterStrip) channels.push_back(s);
    waiting.clear();
   #if ! JUCE_MAC
    restartLog();
    logMidi("read sends on " + juce::String((int) channels.size()) + " channels");
   #endif
    session.read(channels);
}

bool McuLink::sendsBusy() const {
    const juce::ScopedLock sl(state);
    return session.active() || !waiting.empty();
}

bool McuLink::sendsNotFound() const {
    const juce::ScopedLock sl(state);
    return session.foundNone();
}

void McuLink::tick(double seconds) {
    std::vector<snap::mcu::SendSession::Reading> readings;
    {
        const juce::ScopedLock sl(state);
        if (session.active()) {
            readings = session.tick(seconds);
            if (!session.active()) {
               #if ! JUCE_MAC
                logMidi("send session done, skipped " + juce::String(session.skipped()));
               #endif
                for (auto& entry : held) write(entry.first, entry.second);
                held.clear();
            }
        } else if (!waiting.empty() && (quiet += seconds) >= 0.4) {
            session.write(waiting);
            waiting.clear();
        }
    }
    if (onEvent)
        for (auto& r : readings)
            onEvent(r.channel, { LinkEvent::Type::Send, r.channel % snap::mcu::kChannels, r.value, {}, r.slot });

    for (int i = 0; i < snap::mcu::kUnits; ++i) {
        std::vector<LinkEvent> events;
        {
            const juce::ScopedLock sl(state);
            auto& unit = units[(size_t) i];
            events = unit.surface.tick(seconds);
            const auto settled = events;
            const auto known = unit.surface.snapshot();
            // A newly settled name: replay that channel's values after it.
            for (auto& e : settled) {
                if (e.type != LinkEvent::Type::Name) continue;
                unit.name[e.channel] = e.name;
                for (auto& k : known)
                    if (k.channel == e.channel && k.type != LinkEvent::Type::Name)
                        events.push_back(k);
            }
        }
        deliver(i, events);
    }

    const juce::ScopedLock sl(state);
    master.tick(seconds, [this](const snap::mcu::Bytes& b) { emitMain(b); });
    std::vector<std::string> names;
    for (auto& unit : units)
        for (auto& n : unit.name) names.push_back(n);
    if (scanner.tick(seconds, names, [this](int note, bool down) { units[0].surface.button(note, down); }))
        scanDone = true;
}

void McuLink::resync() {
    for (int i = 0; i < snap::mcu::kUnits; ++i) {
        std::vector<LinkEvent> events;
        {
            const juce::ScopedLock sl(state);
            events = units[(size_t) i].surface.snapshot();
        }
        deliver(i, events);
    }
    double level;
    {
        const juce::ScopedLock sl(state);
        level = master.level();
    }
    if (level >= 0) deliverMaster(level);
}

void McuLink::emitMain(const snap::mcu::Bytes& b) {
    if (units[0].out != nullptr)
        units[0].out->sendMessageNow(juce::MidiMessage(b.data(), (int) b.size()));
}

// The name goes first: values for unnamed channels are ignored.
void McuLink::deliverMaster(double level) {
    if (!onEvent) return;
    onEvent(kMasterStrip, { LinkEvent::Type::Name, 0, 0, "Master" });
    onEvent(kMasterStrip, { LinkEvent::Type::Level, 0, level, {} });
}

void McuLink::startScan() {
    const juce::ScopedLock sl(state);
    scanner.start();
}

bool McuLink::scanning() const {
    const juce::ScopedLock sl(state);
    return scanner.active();
}

bool McuLink::takeScan(std::map<std::string, std::string>& types) {
    const juce::ScopedLock sl(state);
    if (!scanDone) return false;
    scanDone = false;
    types = scanner.types;
    return true;
}

void McuLink::deliver(int unit, const std::vector<LinkEvent>& events) {
    if (onEvent)
        for (auto& e : events) onEvent(unit * snap::mcu::kChannels + e.channel, e);
}

void McuLink::handleIncomingMidiMessage(juce::MidiInput* source, const juce::MidiMessage& m) {
    for (int i = 0; i < snap::mcu::kUnits; ++i) {
        if (units[(size_t) i].in.get() != source) continue;
       #if ! JUCE_MAC
        if ((m.getRawData()[0] & 0xF0) != 0xD0)
            logMidi(juce::String(i + 1) + ": "
                    + juce::String::toHexString(m.getRawData(), m.getRawDataSize()));
       #endif
       #if ! JUCE_MAC   // Logic already shows its outputs as channels
        if (i == 0) {
            double level = -1;
            {
                const juce::ScopedLock sl(state);
                if (master.receive(m.getRawData(), (size_t) m.getRawDataSize())) level = master.level();
            }
            if (level >= 0) {
                deliverMaster(level);
                return;
            }
        }
       #endif
        {
            // While the surface is switched to sends, nothing on it means what it usually does.
            const juce::ScopedLock sl(state);
            session.receive(i, m.getRawData(), (size_t) m.getRawDataSize());
            if (session.active()) return;
        }
        std::vector<LinkEvent> events;
        {
            const juce::ScopedLock sl(state);
            // Main unit assignment LEDs: lit Track, Send, Plug-in, EQ or Instrument
            // (not Pan, 0x2A) means the V-Pots no longer show pan.
            const auto* d = m.getRawData();
            if (i == 0 && m.getRawDataSize() == 3 && d[0] == 0x90 && d[1] >= 0x28 && d[1] <= 0x2D
                && d[2] == 127)
                for (auto& unit : units) unit.surface.setPanMode(d[1] == 0x2A);
            events = units[(size_t) i].surface.receive(m.getRawData(), (size_t) m.getRawDataSize());
        }
        deliver(i, events);
        return;
    }
}
