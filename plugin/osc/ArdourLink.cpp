#include "ArdourLink.h"

ArdourLink::ArdourLink()
    : juce::Thread("Snapshots Ardour"),
      ardour([this](const snap::osc::Bytes& b) {
          socket.write("127.0.0.1", snap::osc::kArdourPort, b.data(), (int) b.size());
      }) {}

ArdourLink::~ArdourLink() {
    signalThreadShouldExit();
    stopThread(1000);
    socket.shutdown();
}

bool ArdourLink::open() {
    if (!socket.bindToPort(0, "127.0.0.1")) return false;
    startThread();
    return true;
}

void ArdourLink::send(const snap::ParamId& p, double value) {
    const juce::ScopedLock sl(state);
    ardour.set(p, value);
}

void ArdourLink::tick(double seconds) {
    const juce::ScopedLock sl(state);
    ardour.tick(seconds);
}

void ArdourLink::resync() {
    std::vector<snap::osc::Ardour::Event> events;
    {
        const juce::ScopedLock sl(state);
        events = ardour.snapshot();
    }
    deliver(events);
}

void ArdourLink::readSends(const std::vector<int>&) {
    const juce::ScopedLock sl(state);
    ardour.readSends();
}

bool ArdourLink::sendsBusy() const {
    const juce::ScopedLock sl(state);
    return ardour.reading();
}

void ArdourLink::run() {
    juce::HeapBlock<std::uint8_t> buffer(65536);
    while (!threadShouldExit()) {
        if (socket.waitUntilReady(true, 20) != 1) continue;
        juce::String from;
        int fromPort = 0;
        const int size = socket.read(buffer.get(), 65536, false, from, fromPort);
        if (size <= 0 || fromPort != snap::osc::kArdourPort) continue;
        std::vector<snap::osc::Ardour::Event> events;
        {
            const juce::ScopedLock sl(state);
            events = ardour.receive(buffer.get(), (size_t) size);
        }
        deliver(events);
    }
}

void ArdourLink::deliver(const std::vector<snap::osc::Ardour::Event>& events) {
    if (onEvent)
        for (auto& e : events) onEvent(e.first, e.second);
}
