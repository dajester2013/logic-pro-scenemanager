#include "McuLink.h"

using snap::LinkEvent;

McuLink::McuLink() {
    for (auto& unit : units)
        unit.surface = snap::mcu::Surface([&unit](const snap::mcu::Bytes& b) {
            if (unit.out != nullptr)
                unit.out->sendMessageNow(juce::MidiMessage(b.data(), (int) b.size()));
        });
}

McuLink::~McuLink() { close(); }

bool McuLink::open() {
    bool ok = false;
   #if JUCE_MAC   // virtual ports; elsewhere this is only ever compile-checked
    ok = true;
    for (size_t i = 0; i < units.size(); ++i) {
        const auto portName = "Snapshots " + juce::String((int) i + 1);
        units[i].out = juce::MidiOutput::createNewDevice(portName);
        units[i].in = juce::MidiInput::createNewDevice(portName, this);
        ok = ok && units[i].out != nullptr && units[i].in != nullptr;
    }
   #endif
    if (!ok) { close(); return false; }
    for (auto& unit : units) unit.in->start();
    return true;
}

void McuLink::close() {
    // Inputs first and without the lock: stopping waits for running callbacks.
    for (auto& unit : units) unit.in.reset();
    const juce::ScopedLock sl(state);
    for (auto& unit : units) unit.out.reset();
}

void McuLink::send(const snap::ParamId& p, double value) {
    const int unit = p.strip / snap::mcu::kChannels, channel = p.strip % snap::mcu::kChannels;
    if (p.strip < 0 || unit >= snap::mcu::kUnits) return;
    const juce::ScopedLock sl(state);
    auto& surface = units[(size_t) unit].surface;
    if (p.kind == snap::Kind::Level) surface.setFader(channel, value);
    else if (p.kind == snap::Kind::Pan) surface.setPan(channel, value);
    else if (p.kind == snap::Kind::Mute) surface.setMute(channel, value >= 0.5);
    else if (p.kind == snap::Kind::Solo) surface.setSolo(channel, value >= 0.5);
}

void McuLink::tick(double seconds) {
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
    std::vector<std::string> names;
    for (auto& unit : units)
        for (auto& n : unit.name) names.push_back(n);
    if (scanner.tick(seconds, names, [this](int note) { units[0].surface.press(note); }))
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
