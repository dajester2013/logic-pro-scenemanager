// Logic's mixer through macOS Accessibility.
#include "AxLink.h"
#include <libproc.h>
#include <cmath>
#include "../../core/ax/Step.h"

using snap::Kind;
using snap::LinkEvent;
using snap::ParamId;

namespace {

constexpr int kScanEveryMs = 1000;        // how soon changes made in Logic are noticed
constexpr double kForgetAfterMs = 500;    // a slider not written this long is not being faded
constexpr long long kTypeBeyond = 8;      // fader steps; nearer than this, just step

// A value copied from Accessibility, released when it goes.
struct Value {
    Value(AXUIElementRef e, CFStringRef name) {
        if (AXUIElementCopyAttributeValue(e, name, &ref) != kAXErrorSuccess) ref = nullptr;
    }
    ~Value() { if (ref != nullptr) CFRelease(ref); }
    Value(const Value&) = delete;

    juce::String text() const {
        return ref != nullptr && CFGetTypeID(ref) == CFStringGetTypeID()
                   ? juce::String::fromCFString((CFStringRef) ref) : juce::String();
    }
    bool number(double& out) const {
        if (ref == nullptr) return false;
        if (CFGetTypeID(ref) == CFBooleanGetTypeID()) {
            out = CFBooleanGetValue((CFBooleanRef) ref) ? 1 : 0;
            return true;
        }
        return CFGetTypeID(ref) == CFNumberGetTypeID()
               && CFNumberGetValue((CFNumberRef) ref, kCFNumberDoubleType, &out);
    }
    // The elements of a list attribute; only valid while this lives.
    std::vector<AXUIElementRef> elements() const {
        std::vector<AXUIElementRef> out;
        if (ref != nullptr && CFGetTypeID(ref) == CFArrayGetTypeID())
            for (CFIndex i = 0; i < CFArrayGetCount((CFArrayRef) ref); ++i)
                out.push_back((AXUIElementRef) CFArrayGetValueAtIndex((CFArrayRef) ref, i));
        return out;
    }
    CFTypeRef ref = nullptr;
};

juce::String role(AXUIElementRef e) { return Value(e, kAXRoleAttribute).text(); }
juce::String description(AXUIElementRef e) { return Value(e, kAXDescriptionAttribute).text(); }

// Sliders give numbers; buttons "on" or "off"; check boxes 0 or 1. Anything else (such
// as the "mixed" a button can show) is not a state we can set, so it is left alone.
bool read(AXUIElementRef e, Kind kind, double& out) {
    const Value v(e, kAXValueAttribute);
    if (kind == Kind::Mute || kind == Kind::Solo || kind == Kind::RecordArm
        || kind == Kind::InputMonitor) {
        const auto t = v.text();
        if (t != "on" && t != "off") return false;
        out = t == "on" ? 1 : 0;
        return true;
    }
    return v.number(out);
}

bool isSlider(Kind k) { return k == Kind::Level || k == Kind::Pan || k == Kind::Send; }

// How a control's value is reported.
LinkEvent::Type typeOf(Kind k) {
    switch (k) {
        case Kind::Level: return LinkEvent::Type::Level;
        case Kind::Pan: return LinkEvent::Type::Pan;
        case Kind::Send: return LinkEvent::Type::Send;
        case Kind::SendOn: return LinkEvent::Type::SendOn;
        case Kind::InsertBypass: return LinkEvent::Type::Bypass;
        case Kind::Mute: return LinkEvent::Type::Mute;
        case Kind::RecordArm: return LinkEvent::Type::RecordArm;
        case Kind::InputMonitor: return LinkEvent::Type::InputMonitor;
        default: return LinkEvent::Type::Solo;
    }
}

// The process id of Logic, or 0.
int logicProcess() {
    pid_t pids[4096];
    const int count = proc_listallpids(pids, sizeof(pids));
    for (int i = 0; i < count; ++i) {
        char name[256] = {};
        proc_name(pids[i], name, sizeof(name));
        const juce::String n(name);
        if (n.startsWith("Logic Pro") && !n.contains("Thumbnail")) return pids[i];
    }
    return 0;
}

// The largest "Mixer" under `e`: there can be more than one on screen.
void largestMixer(AXUIElementRef e, int depth, AXUIElementRef& best, size_t& size) {
    const Value children(e, kAXChildrenAttribute);
    const auto kids = children.elements();
    if (role(e) == "AXLayoutArea" && description(e) == "Mixer") {
        if (kids.size() > size) {
            if (best != nullptr) CFRelease(best);
            best = (AXUIElementRef) CFRetain(e);
            size = kids.size();
        }
        return;
    }
    if (depth < 12)
        for (auto k : kids) largestMixer(k, depth + 1, best, size);
}

// The control bar's tempo display, which is outside the mixer and the arrange areas.
AXUIElementRef tempoIn(AXUIElementRef e, int depth) {
    const auto r = role(e);
    if (r == "AXLayoutArea") return nullptr;
    if (r == "AXSlider" && description(e) == "Tempo") return (AXUIElementRef) CFRetain(e);
    if (depth < 8) {
        const Value children(e, kAXChildrenAttribute);
        for (auto k : children.elements())
            if (auto found = tempoIn(k, depth + 1)) return found;
    }
    return nullptr;
}

// The Mixer toolbar's Sends on Faders power button. Logic labels it "Snap", so it is told
// by its help text. While it is on the faders show send levels, not volumes.
AXUIElementRef sendsOnFadersIn(AXUIElementRef e, int depth) {
    const auto r = role(e);
    if (r == "AXLayoutArea") return nullptr;
    if (r == "AXCheckBox" && Value(e, kAXHelpAttribute).text().startsWith("Sends on Faders"))
        return (AXUIElementRef) CFRetain(e);
    if (depth < 4) {
        const Value children(e, kAXChildrenAttribute);
        for (auto k : children.elements())
            if (auto found = sendsOnFadersIn(k, depth + 1)) return found;
    }
    return nullptr;
}

// A tab or filter button that is on.
bool checked(AXUIElementRef e) {
    double v = 0;
    return Value(e, kAXValueAttribute).number(v) && v >= 0.5;
}

// The Mixer's tabs and type filters, somewhere beside the strips.
void mixerControls(AXUIElementRef e, int depth, std::vector<AXUIElementRef>& tabs,
                   std::vector<AXUIElementRef>& filters, std::vector<AXUIElementRef>& held) {
    const auto r = role(e);
    if (r == "AXLayoutArea") return;
    const auto d = description(e);
    const bool tab = r == "AXRadioButton" && (d == "Single" || d == "Tracks" || d == "All");
    const bool filter = r == "AXCheckBox" && (d == "Audio" || d == "Inst" || d == "Aux" || d == "Bus"
                        || d == "Input" || d == "Output" || d == "Master/VCA" || d == "MIDI");
    if (tab || filter) {
        held.push_back((AXUIElementRef) CFRetain(e));
        (tab ? tabs : filters).push_back(e);
    }
    if (depth < 4) {
        const Value children(e, kAXChildrenAttribute);
        for (auto k : children.elements()) mixerControls(k, depth + 1, tabs, filters, held);
    }
}

} // namespace

AxLink::AxLink() : juce::Thread("Snapshots mixer") {}

AxLink::~AxLink() { stopThread(5000); }

// Asks for permission if needed and starts the thread.
bool AxLink::open() {
    // Shows macOS's permission request if we do not have it yet.
    const void* keys[] = { kAXTrustedCheckOptionPrompt };
    const void* flags[] = { kCFBooleanTrue };
    auto options = CFDictionaryCreate(nullptr, keys, flags, 1, &kCFTypeDictionaryKeyCallBacks,
                                      &kCFTypeDictionaryValueCallBacks);
    AXIsProcessTrustedWithOptions(options);
    CFRelease(options);
    startThread();
    return true;
}

void AxLink::send(const ParamId& p, double value) { want(p, value, false); }

// Queues a value; a newer one for the same control replaces it.
void AxLink::want(const ParamId& p, double value, bool jump) {
    const juce::ScopedLock sl(state);
    if (p.kind == Kind::Tempo) {
        tempoWanted = value;
        notify();
        return;
    }
    wanted[p] = { value, jump };
    sent = juce::Time::getMillisecondCounter();
    notify();
}

// Delivers queued events on the processor's timer.
void AxLink::tick(double) {
    std::vector<std::pair<int, LinkEvent>> arrived;
    {
        const juce::ScopedLock sl(state);
        arrived.swap(events);
        if (!scanWanted) storeReading = false;
    }
    if (onEvent)
        for (auto& e : arrived) onEvent(e.first, e.second);
}

// Reports everything known again.
void AxLink::resync() {
    const juce::ScopedLock sl(state);
    for (auto& [strip, name] : names) report(strip, { LinkEvent::Type::Name, strip, 0, name });
    for (auto& [p, v] : values) report(p.strip, { typeOf(p.kind), p.strip, v, {}, p.index });
    report(-1, { LinkEvent::Type::Tempo, -1, tempo });
}

// A Store: reads the whole mixer afresh.
void AxLink::readSends(const std::vector<int>&) {
    const juce::ScopedLock sl(state);
    wanted.clear();              // a Store takes the mixer as it stands; a tapped tempo
                                 // still goes first
    scanWanted = storeReading = true;
    notify();
}

// True until that reading has been delivered.
bool AxLink::sendsBusy() const {
    const juce::ScopedLock sl(state);
    return scanWanted || (!events.empty() && storeReading);
}

// Why Logic cannot be reached, or empty.
std::string AxLink::status() const {
    const juce::ScopedLock sl(state);
    return problem;
}

// Channel types, when they change.
bool AxLink::takeTypes(std::map<std::string, std::string>& out) {
    const juce::ScopedLock sl(state);
    if (!typesChanged) return false;
    typesChanged = false;
    out = types;
    return true;
}

// Strip ids from a loaded project.
void AxLink::setKnown(const snap::Names& saved) {
    const juce::ScopedLock sl(state);
    if (saved == known) return;
    // A project was loaded: drop what was reported under other ids and read again.
    for (auto& [id, name] : names) events.push_back({ id, { LinkEvent::Type::Name, id, 0, {} } });
    names.clear();
    values.clear();
    wanted.clear();
    types.clear();
    known = saved;
    scanWanted = true;
    notify();
}

// Strip ids, when new ones were given.
bool AxLink::takeKnown(snap::Names& out) {
    const juce::ScopedLock sl(state);
    if (!knownChanged) return false;
    knownChanged = false;
    out = known;
    return true;
}

// The n-th channel of a name always gets the same id. Duplicated names can only be told
// apart by their order, so hiding one of them moves the others.
int AxLink::idFor(const std::string& name, int occurrence) {
    const juce::ScopedLock sl(state);
    int seen = 0, next = 0;
    for (auto& [id, n] : known) {
        if (n == name && seen++ == occurrence) return id;
        next = id + 1;
    }
    known[next] = name;
    knownChanged = true;
    return next;
}

// Plug-in ids from a loaded project.
void AxLink::setPlugins(const snap::Names& saved) {
    const juce::ScopedLock sl(state);
    if (saved == plugins) return;
    // What was read under other ids is dropped; setKnown() or the next scan reads again.
    for (auto it = values.begin(); it != values.end();)
        it = it->first.kind == Kind::InsertBypass ? values.erase(it) : std::next(it);
    plugins = saved;
    scanWanted = true;
    notify();
}

// Plug-in ids, when new ones were given.
bool AxLink::takePlugins(snap::Names& out) {
    const juce::ScopedLock sl(state);
    if (!pluginsChanged) return false;
    pluginsChanged = false;
    out = plugins;
    return true;
}

// The id of the n-th plug-in of a name on a channel.
int AxLink::pluginId(const std::string& name, int occurrence) {
    const juce::ScopedLock sl(state);
    int seen = 0, next = 0;
    for (auto& [id, n] : plugins) {
        if (n == name && seen++ == occurrence) return id;
        next = id + 1;
    }
    plugins[next] = name;
    pluginsChanged = true;
    return next;
}

// The strips in the mixer now.
std::vector<std::string> AxLink::stripNames() const {
    std::vector<std::string> out;
    if (mixer.ref == nullptr) return out;
    const Value strips(mixer.ref, kAXChildrenAttribute);
    for (auto e : strips.elements()) out.push_back(description(e).toStdString());
    return out;
}

// Queues an event for tick().
void AxLink::report(int strip, const LinkEvent& e) {
    const juce::ScopedLock sl(state);
    events.push_back({ strip, e });
}

// Finds the Mixer's view tabs and filter buttons.
AxLink::Header AxLink::header() const {
    Header out;
    if (mixer.ref == nullptr) return out;
    const Value parent(mixer.ref, kAXParentAttribute);
    if (parent.ref == nullptr) return out;
    std::vector<AXUIElementRef> tabs, filters, held;
    mixerControls((AXUIElementRef) parent.ref, 0, tabs, filters, held);
    for (auto t : tabs) {
        if (description(t) == "All") out.all = Element(t);
        if (checked(t)) out.tab = Element(t);
    }
    for (auto f : filters)
        if (!checked(f)) out.off.push_back(Element(f));
    if (auto faders = sendsOnFadersIn((AXUIElementRef) parent.ref, 0)) {
        out.faders = Element(faders);
        CFRelease(faders);
    }
    for (auto e : held) CFRelease(e);
    return out;
}

// All tab chosen and no filter off.
bool AxLink::showingAll() const {
    const auto now = header();
    // Without the tabs there is no telling, and nothing to switch.
    const bool faders = now.faders.ref != nullptr && checked(now.faders.ref);
    return !faders && (now.all.ref == nullptr || (checked(now.all.ref) && now.off.empty()));
}

// Waits for Logic to finish redrawing the strips.
void AxLink::settle() {
    std::vector<std::string> last;
    for (int i = 0; i < 20 && !threadShouldExit(); ++i) {
        wait(60);
        const auto now = stripNames();
        if (i > 2 && !now.empty() && now == last) return;
        last = now;
    }
}

// Switches to that, remembering what was there.
void AxLink::showAll() {
    if (!findMixer() || showingAll()) return;
    const auto now = header();
    if (!switched) {
        before = now;
        before.faders = Element();       // set below, if we turn it off
    }
    switched = true;
    // Sends on Faders off, so that the faders are the volumes.
    if (now.faders.ref != nullptr && checked(now.faders.ref)) {
        before.faders = now.faders;
        AXUIElementPerformAction(now.faders.ref, kAXPressAction);
        settle();
    }
    if (now.all.ref != nullptr && !checked(now.all.ref)) {
        AXUIElementPerformAction(now.all.ref, kAXPressAction);
        settle();
    }
    // The filters only exist in some views, so look again once All is showing.
    for (auto& f : header().off) {
        AXUIElementPerformAction(f.ref, kAXPressAction);
        bool listed = false;
        for (auto& o : before.off) listed = listed || CFEqual(o.ref, f.ref);
        if (!listed) before.off.push_back(f);
    }
    settle();
    findMixer();
}

// Puts the user's view back.
void AxLink::restoreView() {
    if (!switched) return;
    switched = false;
    // Only set when we turned it off.
    if (before.faders.ref != nullptr && !checked(before.faders.ref))
        AXUIElementPerformAction(before.faders.ref, kAXPressAction);
    for (auto& f : before.off)
        if (checked(f.ref)) AXUIElementPerformAction(f.ref, kAXPressAction);
    if (before.tab.ref != nullptr && !checked(before.tab.ref))
        AXUIElementPerformAction(before.tab.ref, kAXPressAction);
    before = {};
}

// Logic moves every selected channel along with the one that is written, so leave at most
// one selected. False while more than that still are.
bool AxLink::selectOne() {
    if (mixer.ref == nullptr) return true;
    const Value selected(mixer.ref, kAXSelectedChildrenAttribute);
    const auto strips = selected.elements();
    if (strips.size() <= 1) return true;
    const void* first[] = { strips.front() };
    auto one = CFArrayCreate(nullptr, first, 1, &kCFTypeArrayCallBacks);
    AXUIElementSetAttributeValue(mixer.ref, kAXSelectedChildrenAttribute, one);
    CFRelease(one);
    return false;
}

// A fader's dB box. It opens, a moment after it is given focus, into a text field which
// moves the fader straight to what is typed. Focus only leaves it again when another
// channel is selected, so one is selected before and after. If the box does not open,
// the caller's stepping does the whole move instead.
void AxLink::typeLevel(const Control& c, long long raw) {
    if (mixer.ref == nullptr || c.strip.ref == nullptr) return;
    auto field = [&c]() {
        const Value children(c.strip.ref, kAXChildrenAttribute);
        for (auto k : children.elements())
            if (role(k) == "AXTextField" && description(k).startsWith("volume")) return Element(k);
        return Element();
    };
    auto open = [](const Element& e) {
        Boolean settable = false;
        return e.ref != nullptr
               && AXUIElementIsAttributeSettable(e.ref, kAXValueAttribute, &settable) == kAXErrorSuccess
               && settable;
    };
    auto select = [this](AXUIElementRef strip) {
        const void* one[] = { strip };
        auto list = CFArrayCreate(nullptr, one, 1, &kCFTypeArrayCallBacks);
        AXUIElementSetAttributeValue(mixer.ref, kAXSelectedChildrenAttribute, list);
        CFRelease(list);
    };

    const Value selected(mixer.ref, kAXSelectedChildrenAttribute);
    const auto chosen = selected.elements();
    const Element was(chosen.empty() ? nullptr : chosen.front());
    const Value strips(mixer.ref, kAXChildrenAttribute);
    AXUIElementRef other = nullptr;
    for (auto s : strips.elements())
        if (role(s) == "AXLayoutItem" && !CFEqual(s, c.strip.ref)) { other = s; break; }
    if (other == nullptr) return;

    select(other);
    const auto box = field();
    if (box.ref != nullptr) AXUIElementSetAttributeValue(box.ref, kAXFocusedAttribute, kCFBooleanTrue);
    for (int i = 0; i < 30 && !threadShouldExit(); ++i) {
        const auto editor = field();
        if (open(editor)) {
            const auto text = juce::String(snap::ax::faderText(raw)).toCFString();
            AXUIElementSetAttributeValue(editor.ref, kAXValueAttribute, text);
            AXUIElementPerformAction(editor.ref, kAXConfirmAction);
            CFRelease(text);
            break;
        }
        wait(5);
    }
    select(c.strip.ref);
    select(was.ref != nullptr ? was.ref : other);
}

// The thread's loop; see docs/architecture.md.
void AxLink::run() {
    juce::uint32 scanned = 0, checked = 0;
    while (!threadShouldExit()) {
        bool writing, asked, fading, unread;
        {
            const juce::ScopedLock sl(state);
            writing = !wanted.empty();
            asked = scanWanted;
            unread = names.empty();
            // Reading takes long enough to stall a fade, so not between its steps.
            fading = juce::Time::getMillisecondCounter() - sent < kForgetAfterMs;
        }
        writeTempo();
        const bool due = juce::Time::getMillisecondCounter() - scanned >= kScanEveryMs;
        // Everything has to be in view to Store, to write, and to learn the mixer at first.
        if (((writing && !switched) || asked || (unread && due)) && findMixer() && !showingAll()) {
            showAll();
            scan();
            scanned = juce::Time::getMillisecondCounter();
        } else if (switched && !writing && !asked && !fading) {
            restoreView();
            settle();
        } else if (asked || (!writing && !fading && due)) {
            scan();
            scanned = juce::Time::getMillisecondCounter();
        } else if (writing) {
            if (!selectOne()) {
                wait(30);
                continue;
            }
            // A stack opened or closed mid-fade moves the strips under us.
            if (juce::Time::getMillisecondCounter() - checked >= 100) {
                checked = juce::Time::getMillisecondCounter();
                if (stripNames() != layout) {
                    scan();
                    continue;
                }
            }
            write();
        } else
            wait(10);
    }
    restoreView();
}

// Finds Logic and its Mixer, or sets the status.
bool AxLink::findMixer() {
    auto fail = [this](const char* why) {
        mixer = Element();
        controls.clear();
        const juce::ScopedLock sl(state);
        problem = why;
        wanted.clear();          // not to be sprung on the mixer when it comes back
        tempoWanted = 0;
        return false;
    };
    if (!AXIsProcessTrusted()) return fail("Allow Accessibility access, then restart Logic");
    if (mixer.ref != nullptr && !Value(mixer.ref, kAXChildrenAttribute).elements().empty()
        && description(mixer.ref) == "Mixer")
        return true;
    const int pid = logicProcess();
    if (pid == 0) return fail("Logic not found");
    if (pid != logicPid || app.ref == nullptr) {
        auto made = AXUIElementCreateApplication(pid);
        app = Element(made);
        CFRelease(made);
        AXUIElementSetMessagingTimeout(app.ref, 1.0f);
        logicPid = pid;
    }
    AXUIElementRef best = nullptr;
    size_t size = 0;
    const Value windows(app.ref, kAXWindowsAttribute);
    for (auto w : windows.elements()) largestMixer(w, 0, best, size);
    if (best == nullptr) return fail("Open Logic's Mixer");
    mixer = Element(best);
    CFRelease(best);
    return true;
}

// Notes the project tempo, finding its display again if need be.
void AxLink::readTempo() {
    double bpm = 0;
    if (tempoSlider.ref == nullptr || !Value(tempoSlider.ref, kAXValueAttribute).number(bpm)) {
        tempoSlider = Element();
        const auto now = juce::Time::getMillisecondCounter();
        // Looking is slow, and the control bar may simply not be showing it.
        if (app.ref != nullptr && (tempoSought == 0 || now - tempoSought >= 5000)) {
            tempoSought = now;
            const Value windows(app.ref, kAXWindowsAttribute);
            for (auto w : windows.elements())
                if (auto found = tempoIn(w, 0)) {
                    tempoSlider = Element(found);
                    CFRelease(found);
                    Value(found, kAXValueAttribute).number(bpm);
                    break;
                }
        }
    }
    const juce::ScopedLock sl(state);
    // Always told again for a Store.
    if (bpm != tempo || scanWanted) events.push_back({ -1, { LinkEvent::Type::Tempo, -1, bpm } });
    tempo = bpm;
}

// Moves the tempo display to the wanted whole BPM. A write moves it one step towards the
// value written, and increment and decrement move it ten.
void AxLink::writeTempo() {
    double target;
    {
        const juce::ScopedLock sl(state);
        target = tempoWanted;
        tempoWanted = 0;
    }
    if (target <= 0 || tempoSlider.ref == nullptr) return;
    const long long goal = std::llround(juce::jlimit(snap::kMinTempo, snap::kMaxTempo, target));
    auto number = CFNumberCreate(nullptr, kCFNumberLongLongType, &goal);
    double bpm = 0, last = -1;
    int stalls = 0;
    for (int i = 0; i < 200 && stalls < 20 && !threadShouldExit(); ++i) {
        if (!Value(tempoSlider.ref, kAXValueAttribute).number(bpm)) break;
        const double gap = (double) goal - bpm;
        if (std::abs(gap) < 1.0) break;          // a fraction cannot be stepped away
        if (bpm == last) {                       // the last step has not shown yet
            ++stalls;
            wait(10);
            if (stalls % 5 != 0) continue;
        } else stalls = 0;
        last = bpm;
        if (std::abs(gap) >= 10.0)
            AXUIElementPerformAction(tempoSlider.ref, gap > 0 ? kAXIncrementAction : kAXDecrementAction);
        else
            AXUIElementSetAttributeValue(tempoSlider.ref, kAXValueAttribute, number);
    }
    CFRelease(number);
}

// Reads every strip and queues what changed.
void AxLink::scan() {
    if (!findMixer()) {
        const juce::ScopedLock sl(state);
        scanWanted = false;
        return;
    }
    readTempo();
    // With Sends on Faders on, the faders do not show volumes: wait for it to be switched off.
    if (const auto now = header(); now.faders.ref != nullptr && checked(now.faders.ref)) {
        wait(50);
        return;
    }
    controls.clear();
    std::map<int, std::string> found;
    std::map<std::string, std::string> foundTypes;
    std::map<std::string, int> occurrences;
    const bool full = showingAll();
    auto duplicated = [this](const std::string& name) {
        const juce::ScopedLock sl(state);
        int n = 0;
        for (auto& entry : known) n += entry.second == name;
        return n > 1;
    };
    const Value strips(mixer.ref, kAXChildrenAttribute);
    layout.clear();
    for (auto e : strips.elements()) {
        if (threadShouldExit()) return;
        const auto name = description(e).toStdString();
        layout.push_back(name);
        // Namesakes cannot be told apart with some of them hidden.
        if (role(e) == "AXLayoutItem" && !name.empty() && (full || !duplicated(name)))
            readStrip(idFor(name, occurrences[name]++), e, found, foundTypes);
    }

    snap::Values now;
    for (auto& [p, c] : controls) {
        double raw = 0;
        if (!read(c.element.ref, p.kind, raw)) continue;
        // A send's check box is its bypass.
        now[p] = p.kind == Kind::SendOn ? (raw >= 0.5 ? 0.0 : 1.0)
               : isSlider(p.kind) ? juce::jlimit(0.0, 1.0, (raw - c.min) / (c.max - c.min)) : raw;
    }

    bool asked;
    {
        const juce::ScopedLock sl(state);
        asked = scanWanted;
        // Sends and plug-ins taken off a channel that was just read.
        for (auto& [p, v] : values)
            if ((p.kind == Kind::Send || p.kind == Kind::SendOn || p.kind == Kind::InsertBypass)
                && found.count(p.strip) && !now.count(p))
                events.push_back({ p.strip, { LinkEvent::Type::Gone, p.strip, (double) (int) p.kind, {}, p.index } });
        if (!full) {          // what is hidden is still there, as last seen
            found.insert(names.begin(), names.end());
            now.insert(values.begin(), values.end());
            foundTypes.insert(types.begin(), types.end());
        }
        for (auto& [id, name] : names)
            if (!found.count(id)) events.push_back({ id, { LinkEvent::Type::Name, id, 0, {} } });
        for (auto& [id, name] : found)
            if (auto old = names.find(id); old == names.end() || old->second != name)
                events.push_back({ id, { LinkEvent::Type::Name, id, 0, name } });
        const bool renamed = names != found;
        names = found;
        for (auto& [p, v] : now) {
            const auto old = values.find(p);
            // Everything is reported after a rename, and for a Store.
            if (!renamed && !asked && old != values.end() && old->second == v) continue;
            events.push_back({ p.strip, { typeOf(p.kind), p.strip, v, {}, p.index } });
        }
        values = now;
        if (types != foundTypes) {
            types = foundTypes;
            typesChanged = true;
        }
        problem = found.empty() ? "Open Logic's Mixer" : "";
        scanWanted = false;
    }
}

// Finds one strip's controls and works out its type.
void AxLink::readStrip(int strip, AXUIElementRef e, std::map<int, std::string>& found,
                       std::map<std::string, std::string>& foundTypes) {
    const auto name = description(e).toStdString();
    found[strip] = name;

    auto add = [&](Kind kind, int index, AXUIElementRef element) {
        Control c;
        c.element = Element(element);
        c.strip = Element(e);
        if (isSlider(kind)) {
            if (!Value(element, kAXMinValueAttribute).number(c.min)
                || !Value(element, kAXMaxValueAttribute).number(c.max) || c.max <= c.min)
                return;
        }
        controls[{ strip, kind, index }] = c;
    };

    bool record = false, midi = false, bounce = false, dim = false;
    std::map<std::string, int> loaded;          // plug-ins of each name so far
    const Value children(e, kAXChildrenAttribute);
    AXUIElementRef sendBox = nullptr;           // the group before a send's knob
    for (auto k : children.elements()) {
        const auto r = role(k);
        const auto d = description(k);
        if (r == "AXSlider" && d == "volume fader") add(Kind::Level, 0, k);
        else if (r == "AXSlider" && d == "pan") add(Kind::Pan, 0, k);
        else if (r == "AXButton" && d == "mute") add(Kind::Mute, 0, k);
        else if (r == "AXButton" && d == "solo") add(Kind::Solo, 0, k);
        else if (r == "AXButton" && d == "record") add(Kind::RecordArm, 0, k);
        else if (r == "AXButton" && d == "monitoring") add(Kind::InputMonitor, 0, k);
        else if (r == "AXSlider" && d == "send knob" && sendBox != nullptr) {
            const auto label = description(sendBox);          // "B 24"
            const int bus = label.startsWith("B ") ? label.substring(2).getIntValue() : 0;
            if (bus > 0) {
                add(Kind::Send, bus - 1, k);
                const Value boxed(sendBox, kAXChildrenAttribute);
                for (auto b : boxed.elements())
                    if (description(b) == "bypass") add(Kind::SendOn, bus - 1, b);
            }
        }
        // A loaded plug-in is a group named after it, with bypass and open buttons. We
        // never switch ourselves off.
        else if (r == "AXGroup" && d.isNotEmpty() && d != "Snapshots") {
            AXUIElementRef bypass = nullptr;
            bool opens = false;
            const Value parts(k, kAXChildrenAttribute);
            for (auto part : parts.elements()) {
                if (description(part) == "bypass") bypass = part;
                opens = opens || description(part) == "open";
            }
            if (bypass != nullptr && opens)
                add(Kind::InsertBypass, pluginId(d.toStdString(), loaded[d.toStdString()]++), bypass);
        }
        record = record || d == "record";
        midi = midi || d == "MIDI plug-in";
        bounce = bounce || d == "bounce";
        dim = dim || d == "dim";
        sendBox = r == "AXGroup" ? k : nullptr;
    }
    // Told apart by what the strip has on it.
    foundTypes[name] = dim ? "Master" : bounce ? "Output" : midi ? "Inst" : record ? "Audio" : "Aux";
}

// One step of everything that is waiting, so that they all travel together.
void AxLink::write() {
    std::map<ParamId, Target> todo;
    {
        const juce::ScopedLock sl(state);
        todo = wanted;
    }
    const double now = juce::Time::getMillisecondCounterHiRes();
    for (auto& [p, target] : todo) {
        if (threadShouldExit()) return;
        const auto found = controls.find(p);
        bool more = false, taken = false;
        double raw = 0;
        if (found != controls.end() && read(found->second.element.ref, p.kind, raw)) {
            auto element = found->second.element.ref;
            const auto& c = found->second;
            if (isSlider(p.kind)) {
                // Moved since our last step: someone has taken hold of it.
                const auto was = left.find(p);
                const long long slack = p.kind == Kind::Send ? 1000 : 0;
                taken = was != left.end() && now - leftAt[p] < kForgetAfterMs
                        && std::llabs((long long) raw - was->second) > slack;
                if (!taken) {
                    const auto goal = (long long) std::llround(c.min + target.value * (c.max - c.min));
                    auto get = [&] {
                        double v = raw;
                        read(element, p.kind, v);
                        return (long long) v;
                    };
                    auto set = [&](long long v) {
                        auto number = CFNumberCreate(nullptr, kCFNumberLongLongType, &v);
                        AXUIElementSetAttributeValue(element, kAXValueAttribute, number);
                        CFRelease(number);
                    };
                    if (p.kind == Kind::Level && target.jump && !target.typed && c.max == 233
                        && std::llabs(goal - (long long) raw) > kTypeBeyond) {
                        target.typed = true;
                        typeLevel(c, goal);
                    }
                    more = snap::ax::stepToward(goal, get, set, target.stalls);
                    left[p] = get();
                    leftAt[p] = now;
                }
            } else {
                // Buttons toggle, so press only if it differs. A send's box is its bypass.
                const bool on = target.value >= 0.5;
                if ((raw >= 0.5) != (p.kind == Kind::SendOn ? !on : on))
                    AXUIElementPerformAction(element, kAXPressAction);
            }
        }

        const juce::ScopedLock sl(state);
        const auto still = wanted.find(p);
        const bool replaced = still == wanted.end() || still->second.value != target.value;
        if (taken) {
            left.erase(p);
            if (still != wanted.end()) wanted.erase(still);
        } else if (!replaced) {
            if (more) still->second = target;
            else wanted.erase(still);
        }
        // What is there now, so our own steps are not taken for changes made in Logic.
        // Only a change someone else made is reported.
        double after = 0;
        if (found != controls.end() && read(found->second.element.ref, p.kind, after)) {
            const auto& c = found->second;
            const double v = p.kind == Kind::SendOn ? (after >= 0.5 ? 0.0 : 1.0)
                           : isSlider(p.kind) ? juce::jlimit(0.0, 1.0, (after - c.min) / (c.max - c.min))
                                              : after;
            values[p] = v;
            if (taken)
                events.push_back({ p.strip, { typeOf(p.kind), p.strip, v, {}, p.index } });
        }
    }
}
