// Ported from rosasynthesiz/logic-pro-mcp (MIT, see THIRD_PARTY.md).
#include "OscLink.h"

#if JUCE_MAC
 #include <spawn.h>
 extern char** environ;
#endif

namespace {

constexpr int kLogicPort = 7000;        // Logic's OSC receiver
constexpr int kOurPort = 9000;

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

OscLink::OscLink()
    : juce::Thread("Snapshots OSC"),
      walker([this](const snap::osc::Bytes& b) { socket.write(address, kLogicPort, b.data(), (int) b.size()); }) {}

OscLink::~OscLink() {
    signalThreadShouldExit();
    stopThread(1000);
    socket.shutdown();
    // The Bonjour advertisement is deliberately left running: see advertise().
}

bool OscLink::open() {
    address = networkAddress();
    if (address.isEmpty() || !socket.bindToPort(kOurPort)) return false;
    advertise();
    startThread();
    return true;
}

// Registers the service Logic looks for, in a separate process. It must outlive the
// plugin: the original project measured Logic crashing when the service of a connected
// device disappears. So it is never stopped here.
void OscLink::advertise() {
   #if JUCE_MAC
    const std::string n = "1";
    const std::string check = "/usr/bin/pgrep -f 'dns-sd -P Snapshots" + n + " ' >/dev/null";
    if (std::system(check.c_str()) == 0) return;
    const std::string name = "Snapshots" + n + " [iPad] (TouchOSC)",
                      host = "snapshots" + n + ".local",
                      port = std::to_string(kOurPort),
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
   #endif
}

void OscLink::send(const snap::ParamId& p, double value) {
    const juce::ScopedLock sl(state);
    walker.set(p, value);
}

void OscLink::tick(double seconds) {
    std::vector<snap::osc::Walker::Event> events;
    {
        const juce::ScopedLock sl(state);
        events = walker.tick(seconds);
    }
    deliver(events);
}

void OscLink::resync() {
    std::vector<snap::osc::Walker::Event> events;
    {
        const juce::ScopedLock sl(state);
        events = walker.snapshot();
    }
    deliver(events);
}

void OscLink::readSends(const std::vector<int>&) {
    const juce::ScopedLock sl(state);
    walker.refresh();
}

bool OscLink::sendsBusy() const {
    const juce::ScopedLock sl(state);
    return walker.heard() && walker.busy();
}

void OscLink::run() {
    juce::HeapBlock<std::uint8_t> buffer(65536);
    while (!threadShouldExit()) {
        if (socket.waitUntilReady(true, 20) != 1) continue;
        juce::String from;
        int fromPort = 0;
        const int size = socket.read(buffer.get(), 65536, false, from, fromPort);
        // Only Logic on this machine, which sends from the advertised address.
        if (size <= 0 || from != address) continue;
        std::vector<snap::osc::Walker::Event> events;
        {
            const juce::ScopedLock sl(state);
            events = walker.receive(buffer.get(), (size_t) size);
        }
        deliver(events);
    }
}

void OscLink::deliver(const std::vector<snap::osc::Walker::Event>& events) {
    if (onEvent)
        for (auto& e : events) onEvent(e.first, e.second);
}
