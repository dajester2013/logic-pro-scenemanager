#include "Processor.h"
#include "Editor.h"
#include "mcu/McuLink.h"
#include "osc/OscLink.h"

namespace {
std::atomic<bool> linkTaken { false };   // one connected instance per host process
}

Processor::Processor()
    : AudioProcessor(BusesProperties().withInput("In", juce::AudioChannelSet::stereo())
                                      .withOutput("Out", juce::AudioChannelSet::stereo())),
      engine([this](const snap::ParamId& p, double v) { if (link != nullptr) link->send(p, v); })
{
    control.onCommand = [this](ControlPort::Command command, int value) {
        const juce::ScopedLock sl(lock);
        if (scanning()) return;
        if (command == ControlPort::Command::Go) engine.go(show);
        else if (command == ControlPort::Command::Previous) engine.previous(show);
        else engine.fire(show, value - 1);
    };
    owner = !linkTaken.exchange(true);
    if (owner) control.open();
    selectLink(show.link);
}

Processor::~Processor() {
    stopTimer();
    control.close();
    link.reset();       // before the engine it calls into is destroyed
    if (owner) linkTaken = false;
}

void Processor::selectLink(const std::string& kind) {
    stopTimer();
    std::unique_ptr<Link> old;
    {
        const juce::ScopedLock sl(lock);
        engine.stop();
        engine.live.clear();
        old = std::move(link);
        show.link = kind;
        show.strips.clear();
        connected = false;
    }
    old.reset();        // without the lock: it waits for its callbacks to finish

    if (owner) {
        std::unique_ptr<Link> next;
        if (kind == "osc") next = std::make_unique<OscLink>();
        else next = std::make_unique<McuLink>();
        next->onEvent = [this](int strip, const snap::LinkEvent& e) { received(strip, e); };
        const bool ok = next->open();
        const juce::ScopedLock sl(lock);
        if (ok) link = std::move(next);
        connected = ok;
    }
    last = 0;
    startTimer(20);
}

void Processor::received(int strip, const snap::LinkEvent& e) {
    const juce::ScopedLock sl(lock);
    if (scanning()) return;     // the surface is showing a filtered view
    using Type = snap::LinkEvent::Type;
    if (e.type == Type::Name) {
        auto it = show.strips.find(strip);
        if (it != show.strips.end() && it->second == e.name) return;
        engine.forget(strip);
        if (e.name.empty()) show.strips.erase(strip);
        else show.strips[strip] = e.name;
        // Values may have arrived before the name did.
        replay = true;
        return;
    }
    const auto kind = e.type == Type::Level ? snap::Kind::Level
                    : e.type == Type::Pan ? snap::Kind::Pan
                    : e.type == Type::Send ? snap::Kind::Send
                    : e.type == Type::Mute ? snap::Kind::Mute : snap::Kind::Solo;
    if (show.strips.count(strip)) engine.touched({ strip, kind, e.index }, e.value);
}

bool Processor::scanning() const { return link != nullptr && link->scanning(); }

void Processor::startScan() {
    const juce::ScopedLock sl(lock);
    if (link == nullptr || !link->canScan()) return;
    engine.stop();
    link->startScan();
}

void Processor::getStateInformation(juce::MemoryBlock& dest) {
    const juce::ScopedLock sl(lock);
    const auto s = snap::save(show);
    dest.replaceAll(s.data(), s.size());
}

void Processor::setStateInformation(const void* data, int size) {
    snap::Show loaded;
    // Loading never recalls: opening a project must not move the mixer.
    if (!snap::load(std::string(static_cast<const char*>(data), (size_t) size), loaded)) return;
    {
        const juce::ScopedLock sl(lock);
        engine.stop();
        const auto current = show.strips;
        const auto kind = show.link;
        const auto wanted = loaded.link;
        show = loaded;
        show.strips = current;      // what the mixer shows now, not what was saved
        show.link = kind;
        if (wanted == kind) return;
        loaded.link = wanted;
    }
    selectLink(loaded.link);
}

void Processor::hiResTimerCallback() {
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const double seconds = last > 0 ? (now - last) / 1000.0 : 0.0;
    last = now;
    // `link` only changes while this timer is stopped.
    if (link != nullptr) link->tick(seconds);     // takes `lock` itself, through onEvent
    const juce::ScopedLock sl(lock);
    engine.tick(seconds);
    if (link == nullptr) return;
    std::map<std::string, std::string> types;
    if (link->takeScan(types)) {
        show.types = types;
        show.strips.clear();
        engine.live.clear();
        replay = true;
    }
    if (replay && !link->scanning()) {
        replay = false;
        link->resync();
    }
}

juce::AudioProcessorEditor* Processor::createEditor() { return new Editor(*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Processor(); }
