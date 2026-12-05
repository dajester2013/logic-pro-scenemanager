// The OSC link: the socket and its thread.
#include "OscLink.h"

// Gives the driver a way to send.
OscLink::OscLink(std::unique_ptr<OscPlugin> p)
    : juce::Thread("Snapshots OSC"), plugin(std::move(p)),
      driver(plugin->createDriver([this](const snap::osc::Bytes& b) {
          socket.write(plugin->host(), plugin->port(), b.data(), (int) b.size());
      })) {}

// Stops reading before the socket goes.
OscLink::~OscLink() {
    signalThreadShouldExit();
    stopThread(1000);
    socket.shutdown();
}

// Binds the socket and starts reading.
bool OscLink::open() {
    if (!plugin->open(socket)) return false;
    startThread();
    return true;
}

// One control, through the driver.
void OscLink::send(const snap::ParamId& p, double value) {
    const juce::ScopedLock sl(state);
    driver->set(p, value);
}

// Lets the driver do timed work.
void OscLink::tick(double seconds) {
    std::vector<snap::osc::Driver::Event> events;
    {
        const juce::ScopedLock sl(state);
        events = driver->tick(seconds);
    }
    deliver(events);
}

// Reports everything known again.
void OscLink::resync() {
    std::vector<snap::osc::Driver::Event> events;
    {
        const juce::ScopedLock sl(state);
        events = driver->snapshot();
    }
    deliver(events);
}

// Asks the DAW for sends.
void OscLink::readSends(const std::vector<int>&) {
    const juce::ScopedLock sl(state);
    driver->refresh();
}

// Still waiting for them.
bool OscLink::sendsBusy() const {
    const juce::ScopedLock sl(state);
    return driver->busy();
}

// Receives packets.
void OscLink::run() {
    juce::HeapBlock<std::uint8_t> buffer(65536);
    while (!threadShouldExit()) {
        if (socket.waitUntilReady(true, 20) != 1) continue;
        juce::String from;
        int fromPort = 0;
        const int size = socket.read(buffer.get(), 65536, false, from, fromPort);
        if (size <= 0 || !plugin->accepts(from, fromPort)) continue;
        std::vector<snap::osc::Driver::Event> events;
        {
            const juce::ScopedLock sl(state);
            events = driver->receive(buffer.get(), (size_t) size);
        }
        deliver(events);
    }
}

// Passes events on.
void OscLink::deliver(const std::vector<snap::osc::Driver::Event>& events) {
    if (onEvent)
        for (auto& e : events) onEvent(e.first, e.second);
}
