// Ported from rosasynthesiz/logic-pro-mcp (MIT, see THIRD_PARTY.md).
#include "OscLink.h"

#if JUCE_MAC
 #include <spawn.h>
 extern char** environ;
#endif

namespace {

constexpr int kLogicPort = 7000;        // Logic's OSC receiver
constexpr int kFirstPort = 9000;        // one port per device
constexpr double kPokeEvery = 1.5;

// Logic ignores devices on loopback, so we need a real network address.
juce::String networkAddress() {
    for (auto& ip : juce::IPAddress::getAllAddresses(false)) {
        const auto text = ip.toString();
        if (!text.startsWith("127.") && !text.startsWith("169.254.") && text != "0.0.0.0")
            return text;
    }
    return {};
}

} // namespace

OscLink::OscLink() : juce::Thread("Snapshots OSC") {
    for (auto& unit : units)
        unit.device = snap::osc::Device([this, &unit](const snap::osc::Bytes& b) {
            unit.socket.write(address, kLogicPort, b.data(), (int) b.size());
        });
}

OscLink::~OscLink() {
    signalThreadShouldExit();
    stopThread(1000);
    for (auto& unit : units) unit.socket.shutdown();
    // The Bonjour advertisements are deliberately left running: see advertise().
}

bool OscLink::open() {
    address = networkAddress();
    if (address.isEmpty()) return false;
    for (int i = 0; i < snap::osc::kDevices; ++i)
        if (!units[(size_t) i].socket.bindToPort(kFirstPort + i)) return false;
    for (int i = 0; i < snap::osc::kDevices; ++i) advertise(i);
    startThread();
    return true;
}

// Registers the service Logic looks for, in a separate process. It must outlive the
// plugin: the original project measured Logic crashing when the service of a connected
// device disappears. So it is never stopped here.
void OscLink::advertise(int unit) {
   #if JUCE_MAC
    const std::string n = std::to_string(unit + 1);
    const std::string check = "/usr/bin/pgrep -f 'dns-sd -P Snapshots" + n + " ' >/dev/null";
    if (std::system(check.c_str()) == 0) return;
    const std::string name = "Snapshots" + n + " [iPad] (TouchOSC)",
                      host = "snapshots" + n + ".local",
                      port = std::to_string(kFirstPort + unit),
                      ip = address.toStdString();
    const char* args[] = { "/usr/bin/dns-sd", "-P", name.c_str(), "_osc._udp", "local",
                           port.c_str(), host.c_str(), ip.c_str(), nullptr };
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSID | POSIX_SPAWN_CLOEXEC_DEFAULT);
    pid_t pid = 0;
    posix_spawn(&pid, args[0], nullptr, &attributes, const_cast<char* const*>(args), environ);
    posix_spawnattr_destroy(&attributes);
   #else
    juce::ignoreUnused(unit);
   #endif
}

void OscLink::send(const snap::ParamId& p, double value) {
    const int unit = p.strip / snap::osc::kStrips, channel = p.strip % snap::osc::kStrips;
    if (p.strip < 0 || unit >= snap::osc::kDevices) return;
    const juce::ScopedLock sl(state);
    auto& device = units[(size_t) unit].device;
    if (p.kind == snap::Kind::Level) device.setLevel(channel, value);
    else if (p.kind == snap::Kind::Pan) device.setPan(channel, value);
    else if (p.kind == snap::Kind::Send) device.setSend(channel, p.index, value);
    else if (p.kind == snap::Kind::Mute) device.setMute(channel, value >= 0.5);
    else if (p.kind == snap::Kind::Solo) device.setSolo(channel, value >= 0.5);
}

void OscLink::tick(double seconds) {
    const juce::ScopedLock sl(state);
    for (auto& unit : units) {
        if (unit.heard) {
            if (refreshStep >= 2) unit.device.tick(seconds);
        } else if ((unit.sincePoke += seconds) >= kPokeEvery) {
            // A button press from the advertised address raises Logic's "wants to
            // connect" alert. Bank down does nothing at the first bank.
            unit.sincePoke = 0;
            unit.device.press("/1/bank-");
        }
    }
    // Logic only sends values that change: step the bank away and back once to get
    // them. Grouped devices bank together, so only the first one does this.
    if (units[0].heard && refreshStep < 2 && (sinceHeard += seconds) >= 3.0) {
        sinceHeard = 2.0;
        units[0].device.press(refreshStep++ == 0 ? "/1/bank+" : "/1/bank-");
    }
}

void OscLink::resync() {
    for (int i = 0; i < snap::osc::kDevices; ++i) {
        std::vector<snap::LinkEvent> events;
        {
            const juce::ScopedLock sl(state);
            events = units[(size_t) i].device.snapshot();
        }
        deliver(i, events);
    }
}

void OscLink::run() {
    juce::HeapBlock<std::uint8_t> buffer(65536);
    while (!threadShouldExit()) {
        bool idle = true;
        for (int i = 0; i < snap::osc::kDevices; ++i) {
            auto& unit = units[(size_t) i];
            if (unit.socket.waitUntilReady(true, 0) != 1) continue;
            idle = false;
            juce::String from;
            int fromPort = 0;
            const int size = unit.socket.read(buffer.get(), 65536, false, from, fromPort);
            // Only Logic on this machine, which sends from the advertised address.
            if (size <= 0 || from != address) continue;
            std::vector<snap::LinkEvent> events;
            {
                const juce::ScopedLock sl(state);
                unit.heard = true;
                events = unit.device.receive(buffer.get(), (size_t) size);
            }
            deliver(i, events);
        }
        if (idle) wait(5);
    }
}

void OscLink::deliver(int unit, const std::vector<snap::LinkEvent>& events) {
    if (onEvent)
        for (auto& e : events) onEvent(unit * snap::osc::kStrips + e.channel, e);
}
