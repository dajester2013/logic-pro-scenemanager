// The plugin: owns the show, engine and link and drives them from one timer.
#include "Processor.h"
#include "Editor.h"
#if JUCE_MAC
 #include "ax/AxLink.h"
#else
 #include "mcu/McuLink.h"
 #include "osc/OscLink.h"
#endif

namespace {
std::atomic<bool> linkTaken { false };   // one connected instance per host process
}

// Adds the parameters and, for the first instance, connects.
Processor::Processor()
    : AudioProcessor(BusesProperties().withInput("In", juce::AudioChannelSet::stereo())
                                      .withOutput("Out", juce::AudioChannelSet::stereo())),
      engine([this](const snap::ParamId& p, double v) {
          if (link == nullptr) return;
          if (engine.immediate()) link->sendJump(p, v);
          else link->send(p, v);
      })
{
    addParameter(storeNewButton = new TriggerParameter("storeNew", "Store New"));
    addParameter(storeButton = new TriggerParameter("store", "Store"));
    addParameter(goButton = new TriggerParameter("go", "GO"));
    addParameter(previousButton = new TriggerParameter("previous", "Previous"));
    addParameter(nextButton = new TriggerParameter("next", "Next"));
    // New ones go last: hosts may remember a parameter by its position.
    addParameter(tapButton = new TriggerParameter("tapTempo", "Tap Tempo"));
    control.onCommand = [this](ControlPort::Command command, int value) {
        const juce::ScopedLock sl(lock);
        if (scanning() || storing()) return;
        if (command == ControlPort::Command::Go) go();
        else if (command == ControlPort::Command::Previous) fire(show.position - 1);
        else fire(value - 1);
    };
   #if JUCE_MAC
    show.link = "ax";
   #endif
    // A new instance in Ardour starts on Ardour's own OSC; a saved project says otherwise.
    if (juce::PluginHostType().isArdour()) show.link = "ardour";
    owner = !linkTaken.exchange(true);
    reopenPorts();
}

// Stops the timer and link before what they use goes.
Processor::~Processor() {
    stopTimer();
    control.close();
    link.reset();       // before the engine it calls into is destroyed
    if (owner) linkTaken = false;
}

// Reopens the control port and link.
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

// Replaces the link, forgetting what the old one reported.
void Processor::selectLink(const std::string& wantedKind) {
   #if JUCE_MAC
    // On macOS the mixer is reached through Accessibility only; Mackie and OSC are off.
    juce::ignoreUnused(wantedKind);
    const std::string kind = "ax";
   #else
    const std::string kind = wantedKind;
   #endif
    stopTimer();
    std::unique_ptr<Link> old;
    {
        const juce::ScopedLock sl(lock);
        engine.stop();
        engine.live.clear();
        engine.tempo = 0;
        // What the plugin believes may be a moment old: a recall checks every value.
        engine.resendAll = kind == "ax";
        pending = fireAfter = -1;
        old = std::move(link);
        show.link = kind;
        show.strips.clear();
        slots.clear();
        connected = false;
    }
    old.reset();        // without the lock: it waits for its callbacks to finish

    if (owner) {
       #if JUCE_MAC
        std::unique_ptr<Link> next = std::make_unique<AxLink>();
        {
            const juce::ScopedLock sl(lock);
            next->setKnown(show.known);
            next->setPlugins(show.plugins);
        }
       #else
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
       #endif
        next->onEvent = [this](int strip, const snap::LinkEvent& e) { received(strip, e); };
        const bool ok = next->open();
        const juce::ScopedLock sl(lock);
        if (ok) link = std::move(next);
        connected = ok;
    }
    last = 0;
    startTimer(20);
}

// Takes names and values from the link.
void Processor::received(int strip, const snap::LinkEvent& e) {
    const juce::ScopedLock sl(lock);
    if (scanning()) return;     // the surface is showing a filtered view
    using Type = snap::LinkEvent::Type;
    if (e.type == Type::Tempo) {
        engine.tempo = e.value;
        return;
    }
    if (e.type == Type::Name) {
        auto it = slots.find(strip);
        // A blank slot that was already blank is no news. Treating it as news replays
        // everything, which reports the blank again, without end.
        if (it == slots.end() ? e.name.empty() : it->second == e.name) return;
        if (e.name.empty()) slots.erase(strip);
        else slots[strip] = e.name;
       #if JUCE_MAC
        const auto next = slots;
       #else
        const auto next = show.link == "mcu" ? snap::withoutMirrors(slots, snap::mcu::kChannels) : slots;
       #endif
        // Forget every channel whose name changed, appeared or went.
        for (auto& [id, name] : show.strips)
            if (auto now = next.find(id); now == next.end() || now->second != name) engine.forget(id);
        for (auto& entry : next)
            if (!show.strips.count(entry.first)) engine.forget(entry.first);
        show.strips = next;
        // Values may have arrived before the name did.
        replay = true;
        return;
    }
    if (e.type == Type::Gone) {
        engine.gone({ strip, (snap::Kind) (int) e.value, e.index });
        return;
    }
    const auto kind = e.type == Type::Level ? snap::Kind::Level
                    : e.type == Type::Pan ? snap::Kind::Pan
                    : e.type == Type::Send ? snap::Kind::Send
                    : e.type == Type::SendOn ? snap::Kind::SendOn
                    : e.type == Type::Bypass ? snap::Kind::InsertBypass
                    : e.type == Type::RecordArm ? snap::Kind::RecordArm
                    : e.type == Type::InputMonitor ? snap::Kind::InputMonitor
                    : e.type == Type::Mute ? snap::Kind::Mute : snap::Kind::Solo;
    if (show.strips.count(strip)) engine.touched({ strip, kind, e.index }, e.value);
}

bool Processor::scanning() const { return link != nullptr && link->scanning(); }

// Channel type scan, for links that need one.
void Processor::startScan() {
    const juce::ScopedLock sl(lock);
    if (link == nullptr || !link->canScan()) return;
    engine.stop();
    link->startScan();
}

// Store (scene id) or Store New (0).
void Processor::store(int sceneId) {
    const juce::ScopedLock sl(lock);
    // With no mixer data this would wipe the scene.
    if (engine.live.empty() || storing() || (link != nullptr && link->sendsBusy())) return;
    if (link != nullptr && !link->status().empty()) return;      // what we have is old
    if (const auto* s = show.find(sceneId); s != nullptr && s->locked) return;
    startReading(sceneId);
}

// Update scenes, after a fresh reading.
void Processor::updateScenes(std::set<int> scenes, std::set<snap::Kind> kinds, std::set<int> strips) {
    if (engine.live.empty() || storing() || (link != nullptr && link->sendsBusy())) return;
    if (link != nullptr && !link->status().empty()) return;
    updateIds = std::move(scenes);
    updateKinds = std::move(kinds);
    updateStrips = std::move(strips);
    startReading(-2);
}

// Asks the link to look at the mixer; capture() follows.
void Processor::startReading(int what) {
    engine.stop();
    if (link == nullptr || !link->canReadSends()) {
        capture(what);
        return;
    }
    std::vector<int> strips;
    for (auto& entry : show.strips) strips.push_back(entry.first);
    pending = what;
    link->readSends(strips);
}

// Recalls, storing the last scene first if Auto Store is on.
void Processor::fire(int index) {
    if (scanning() || storing()) return;
    const auto list = show.playlist();
    if (index < 0 || index >= (int) list.size()) return;
    // Recalling the last scene again is how changes are thrown away, so that one is not stored.
    const auto* last = show.find(show.lastScene);
    if (show.options.autoStore && !show.locked && last != nullptr && !last->locked
        && list[(size_t) index] != show.lastScene) {
        store(show.lastScene);
        if (storing()) {
            fireAfter = index;
            return;
        }
    }
    engine.fire(show, index);
}

// Writes the reading into the show.
void Processor::capture(int sceneId) {
    const bool read = link != nullptr && link->canReadSends() && !link->sendsNotFound();
    if (sceneId == -2) {
        show.update(updateIds, updateKinds, updateStrips, engine.live);
        if (updateKinds.count(snap::Kind::Tempo) && engine.tempo > 0)
            for (auto& s : show.scenes)
                if (updateIds.count(s.id) && !s.locked) s.tempo = engine.tempo;
        return;
    }
    if (sceneId != 0) {
        for (auto& s : show.scenes)
            if (s.id == sceneId) {
                show.capture(s, engine.live);
                if (engine.tempo > 0) s.tempo = engine.tempo;   // else keep what it had
                s.sendsKnown = read;
            }
        return;
    }
    int id = 1;
    for (auto& s : show.scenes) id = juce::jmax(id, s.id + 1);
    show.store(id, "Scene " + std::to_string(id), engine.live);
    show.scenes.back().sendsKnown = read;
    show.scenes.back().tempo = engine.tempo;
    if (show.useCues) show.addCue(id);
    storedCue = (int) show.playlist().size() - 1;
}

// The show, for the host to save.
void Processor::getStateInformation(juce::MemoryBlock& dest) {
    const juce::ScopedLock sl(lock);
    const auto s = snap::save(show);
    dest.replaceAll(s.data(), s.size());
}

// Loads a saved show without moving the mixer.
void Processor::setStateInformation(const void* data, int size) {
    snap::Show loaded;
    bool portsChanged = false;
    // Loading never recalls: opening a project must not move the mixer.
    if (!snap::load(std::string(static_cast<const char*>(data), (size_t) size), loaded)) return;
    {
        const juce::ScopedLock sl(lock);
        engine.stop();
        pending = fireAfter = -1;
        const auto current = show.strips;
        const auto kind = show.link;
        const auto wanted = loaded.link;
        portsChanged = show.ports != loaded.ports;
       #if JUCE_MAC
        loaded.link = "ax";           // projects saved with Mackie or OSC move over
       #endif
        show = loaded;
        show.strips = current;      // what the mixer shows now, not what was saved
        show.link = kind;
        if (link != nullptr) {
            link->setPlugins(show.plugins);
            link->setKnown(show.known);
        }
       #if JUCE_MAC
        if (kind == "ax") return;
       #endif
        if (wanted == kind && !portsChanged) return;
        show.link = wanted;
    }
    if (portsChanged) reopenPorts();
    else selectLink(loaded.link);
}

void Processor::tap(double seconds) {
    const juce::ScopedLock sl(lock);
    const double bpm = taps.tap(seconds);
    if (bpm > 0 && !storing()) engine.setTempo(bpm);
}

void Processor::setLearning(bool on) {
    learnUntil = on ? juce::Time::getMillisecondCounterHiRes() + 5 * 60 * 1000.0 : 0.0;
}

bool Processor::learning() const { return juce::Time::getMillisecondCounterHiRes() < learnUntil; }

// Store New, Store and GO are the editor's buttons; Previous and Next only move the Next
// pointer. Store writes the scene picked in the editor, or the last recalled one when
// nothing is picked. Show Lock blocks both stores.
void Processor::handleTriggers() {
    auto pressed = [](TriggerParameter* p) {
        if (!p->takePress()) return false;
        p->setValueNotifyingHost(0.0f);      // off again, so the next press is a rise
        return true;
    };
    const bool storeNew = pressed(storeNewButton), overwrite = pressed(storeButton);
    if (learning()) {                        // taken and dropped
        for (auto* p : { previousButton, nextButton, goButton, tapButton }) pressed(p);
        return;
    }
    if (pressed(tapButton)) tap(tapButton->pressedAt());
    if (pressed(previousButton)) show.step(-1);
    if (pressed(nextButton)) show.step(1);
    if (pressed(goButton)) go();
    if (show.locked) return;
    if (storeNew) store(0);
    else if (overwrite) {
        const int picked = selectedScene;
        const int id = picked != 0 ? picked : show.lastScene;
        if (show.find(id) != nullptr) store(id);
    }
}

// Every 20 ms: link events, button parameters, fades and pending stores.
void Processor::hiResTimerCallback() {
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const double seconds = last > 0 ? (now - last) / 1000.0 : 0.0;
    last = now;
    // `link` only changes while this timer is stopped.
    if (link != nullptr) link->tick(seconds);     // takes `lock` itself, through onEvent
    const juce::ScopedLock sl(lock);
    handleTriggers();
    engine.tick(seconds);
    if (link == nullptr) return;
    snap::Names ids;
    if (link->takeKnown(ids)) show.known = ids;
    if (link->takePlugins(ids)) show.plugins = ids;
    std::map<std::string, std::string> seen;
    if (link->takeTypes(seen)) show.types = seen;
    if (storing() && !link->sendsBusy()) {      // the readings arrived in link->tick
        const bool ok = link->status().empty();
        if (ok) capture(pending);
        pending = -1;
        if (ok && fireAfter >= 0) engine.fire(show, fireAfter);
        fireAfter = -1;
    }
    std::map<std::string, std::string> types;
    if (link->takeScan(types)) {
        show.types = types;
        show.strips.clear();
        slots.clear();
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
