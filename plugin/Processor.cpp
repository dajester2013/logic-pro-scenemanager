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
        if (scanning() || storing()) return;
        if (command == ControlPort::Command::Go) engine.go(show);
        else if (command == ControlPort::Command::Previous) engine.previous(show);
        else engine.fire(show, value - 1);
    };
    // A new instance in Ardour starts on Ardour's own OSC; a saved project says otherwise.
    if (juce::PluginHostType().isArdour()) show.link = "ardour";
    owner = !linkTaken.exchange(true);
    reopenPorts();
}

Processor::~Processor() {
    stopTimer();
    control.close();
    link.reset();       // before the engine it calls into is destroyed
    if (owner) linkTaken = false;
}

void Processor::reopenPorts() {
    std::string kind, controlName;
    {
        const juce::ScopedLock sl(lock);
        kind = show.link;
        controlName = show.port("control");
    }
    if (owner) control.open(juce::String::fromUTF8(controlName.c_str()));
    selectLink(kind);
}

void Processor::selectLink(const std::string& kind) {
    stopTimer();
    std::unique_ptr<Link> old;
    {
        const juce::ScopedLock sl(lock);
        engine.stop();
        engine.live.clear();
        pending = -1;
        old = std::move(link);
        show.link = kind;
        show.strips.clear();
        connected = false;
    }
    old.reset();        // without the lock: it waits for its callbacks to finish

    if (owner) {
        std::unique_ptr<Link> next;
        for (auto& info : oscPlugins())
            if (info.id == kind) next = std::make_unique<OscLink>(info.create());
        if (next == nullptr) {
            snap::Show ports;
            {
                const juce::ScopedLock sl(lock);
                ports.ports = show.ports;
            }
            next = std::make_unique<McuLink>(ports);
        }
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
                    : e.type == Type::SendOn ? snap::Kind::SendOn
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

void Processor::store(int sceneId) {
    const juce::ScopedLock sl(lock);
    // With no mixer data this would wipe the scene.
    if (engine.live.empty() || storing() || (link != nullptr && link->sendsBusy())) return;
    engine.stop();
    if (link == nullptr || !link->canReadSends()) {
        capture(sceneId);
        return;
    }
    std::vector<int> strips;
    for (auto& entry : show.strips) strips.push_back(entry.first);
    pending = sceneId;
    link->readSends(strips);
}

void Processor::capture(int sceneId) {
    const bool read = link != nullptr && link->canReadSends() && !link->sendsNotFound();
    if (sceneId != 0) {
        for (auto& s : show.scenes)
            if (s.id == sceneId) {
                show.capture(s, engine.live);
                s.sendsKnown = read;
            }
        return;
    }
    int id = 1;
    for (auto& s : show.scenes) id = juce::jmax(id, s.id + 1);
    show.store(id, "Scene " + std::to_string(id), engine.live);
    show.scenes.back().sendsKnown = read;
    show.addCue(id);
    storedCue = (int) show.cues.size() - 1;
}

void Processor::getStateInformation(juce::MemoryBlock& dest) {
    const juce::ScopedLock sl(lock);
    const auto s = snap::save(show);
    dest.replaceAll(s.data(), s.size());
}

void Processor::setStateInformation(const void* data, int size) {
    snap::Show loaded;
    bool portsChanged = false;
    // Loading never recalls: opening a project must not move the mixer.
    if (!snap::load(std::string(static_cast<const char*>(data), (size_t) size), loaded)) return;
    {
        const juce::ScopedLock sl(lock);
        engine.stop();
        pending = -1;
        const auto current = show.strips;
        const auto kind = show.link;
        const auto wanted = loaded.link;
        portsChanged = show.ports != loaded.ports;
        show = loaded;
        show.strips = current;      // what the mixer shows now, not what was saved
        show.link = kind;
        if (wanted == kind && !portsChanged) return;
        show.link = wanted;
    }
    if (portsChanged) reopenPorts();
    else selectLink(loaded.link);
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
    if (pending >= 0 && !link->sendsBusy()) {   // the readings arrived in link->tick
        capture(pending);
        pending = -1;
    }
    if (link->takeMoved()) {            // fire the current cue again, by the new positions
        engine.stop();
        engine.live.clear();
        link->resync();
        replay = false;
        if (show.position >= 0 && show.position < (int) show.cues.size())
            if (const auto* scene = show.find(show.cues[(size_t) show.position]))
                engine.recall(*scene, show.safes, show.strips);
    }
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
