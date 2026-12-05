#include "OscLink.h"

namespace {
// Logic loses messages that arrive back to back, so each one is given a moment.
constexpr int kSendGapMs = 5;

// Temporary, to see what the DAW really sends: ~/snapshots-osc.log, started afresh each
// time the link opens. Meters and the clock are left out, and it stops at 5 MB.
juce::File oscLog() {
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("snapshots-osc.log");
}
void logOsc(const char* direction, const std::uint8_t* data, std::size_t size) {
    juce::String lines;
    const auto now = juce::String(juce::Time::getMillisecondCounter());
    for (auto& m : snap::osc::decode(data, size)) {
        const juce::String address(juce::CharPointer_UTF8(m.address.c_str()));
        if (address.contains("level") && !address.contains("send")) continue;
        if (address.endsWith("/time") || address.endsWith("/bar")) continue;
        lines << now << ' ' << direction << ' ' << address;
        for (auto& a : m.args)
            if (a.isText) lines << " \"" << juce::String::fromUTF8(a.text.c_str()) << '"';
            else lines << ' ' << juce::String(a.number);
        lines << '\n';
    }
    const auto file = oscLog();
    if (lines.isNotEmpty() && file.getSize() < 5000000) file.appendText(lines);
}
} // namespace

OscLink::OscLink(std::unique_ptr<OscPlugin> p)
    : juce::Thread("Snapshots OSC"), plugin(std::move(p)),
      driver(plugin->createDriver([this](const snap::osc::Bytes& b) {
          logOsc("out", b.data(), b.size());
          socket.write(plugin->host(), plugin->port(), b.data(), (int) b.size());
          juce::Thread::sleep(kSendGapMs);   // on the timer thread: slows a fade, not the audio
      })) {}

OscLink::~OscLink() {
    signalThreadShouldExit();
    stopThread(1000);
    socket.shutdown();
}

bool OscLink::open() {
    oscLog().deleteFile();
    if (!plugin->open(socket)) return false;
    startThread();
    return true;
}

void OscLink::send(const snap::ParamId& p, double value) {
    const juce::ScopedLock sl(state);
    driver->set(p, value);
}

void OscLink::tick(double seconds) {
    std::vector<snap::osc::Driver::Event> events;
    {
        const juce::ScopedLock sl(state);
        events = driver->tick(seconds);
    }
    deliver(events);
}

void OscLink::resync() {
    std::vector<snap::osc::Driver::Event> events;
    {
        const juce::ScopedLock sl(state);
        events = driver->snapshot();
    }
    deliver(events);
}

bool OscLink::takeMoved() {
    const juce::ScopedLock sl(state);
    return driver->takeMoved();
}

void OscLink::readSends(const std::vector<int>&) {
    const juce::ScopedLock sl(state);
    driver->refresh();
}

bool OscLink::sendsBusy() const {
    const juce::ScopedLock sl(state);
    return driver->busy();
}

void OscLink::run() {
    juce::HeapBlock<std::uint8_t> buffer(65536);
    while (!threadShouldExit()) {
        if (socket.waitUntilReady(true, 20) != 1) continue;
        juce::String from;
        int fromPort = 0;
        const int size = socket.read(buffer.get(), 65536, false, from, fromPort);
        if (size <= 0 || !plugin->accepts(from, fromPort)) continue;
        logOsc("in ", buffer.get(), (size_t) size);
        std::vector<snap::osc::Driver::Event> events;
        {
            const juce::ScopedLock sl(state);
            events = driver->receive(buffer.get(), (size_t) size);
        }
        deliver(events);
    }
}

void OscLink::deliver(const std::vector<snap::osc::Driver::Event>& events) {
    if (onEvent)
        for (auto& e : events) onEvent(e.first, e.second);
}
