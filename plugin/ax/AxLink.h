// The Accessibility link.
#pragma once
#include <ApplicationServices/ApplicationServices.h>
#include <juce_core/juce_core.h>
#include <map>
#include <string>
#include <vector>
#include "../Link.h"

// Logic's mixer through macOS Accessibility: every strip the Mixer window holds, scrolled
// into view or not. Strip ids are given to channels by name and kept (Show::known); a
// send's index is its bus number less one, so a scene follows the bus and not the slot.
//
// All talk with Logic happens on this link's own thread: a call waits for Logic, and so
// must not be made while holding the processor's lock.
class AxLink : public Link, private juce::Thread {
public:
    AxLink();
    ~AxLink() override;

    bool open() override;
    void sendJump(const snap::ParamId& p, double value) override { want(p, value, true); }
    void send(const snap::ParamId& p, double value) override;
    void tick(double seconds) override;
    void resync() override;
    // A Store waits for a fresh reading of the whole mixer.
    bool canReadSends() const override { return true; }
    void readSends(const std::vector<int>&) override;
    bool sendsBusy() const override;
    std::string status() const override;
    bool takeTypes(std::map<std::string, std::string>&) override;
    void setKnown(const snap::Names& saved) override;
    bool takeKnown(snap::Names& out) override;
    void setPlugins(const snap::Names& saved) override;
    bool takePlugins(snap::Names& out) override;

private:
    // Holds one reference to an Accessibility element.
    struct Element {
        Element() = default;
        explicit Element(AXUIElementRef e) : ref(e) { if (ref != nullptr) CFRetain(ref); }
        Element(const Element& o) : Element(o.ref) {}
        Element& operator=(Element o) { std::swap(ref, o.ref); return *this; }
        ~Element() { if (ref != nullptr) CFRelease(ref); }
        AXUIElementRef ref = nullptr;
    };
    struct Control { Element element, strip; double max = 1, min = 0; };
    struct Target { double value; bool jump = false; int stalls = 0; bool typed = false; };

    void run() override;
    // The Mixer's All tab with its type filters on lists every channel, stacks included.
    // Store and recall switch to it, and put the user's view back afterwards.
    struct Header { Element all, tab, faders; std::vector<Element> off; };
    Header header() const;       // `all`: the All tab; `tab`: the chosen one; `off`: filters off; `faders`: Sends on Faders
    bool showingAll() const;
    void showAll();
    void restoreView();
    bool selectOne();
    void want(const snap::ParamId&, double value, bool jump);
    void typeLevel(const Control&, long long raw);
    void settle();
    void scan();
    bool findMixer();
    std::vector<std::string> stripNames() const;
    int idFor(const std::string& name, int occurrence);   // takes `state`
    int pluginId(const std::string& name, int occurrence);   // takes `state`
    void readStrip(int strip, AXUIElementRef e, std::map<int, std::string>& names,
                   std::map<std::string, std::string>& types);
    void write();
    void readTempo();
    void writeTempo();
    void report(int strip, const snap::LinkEvent& e);     // takes `state`

    // Worker thread only.
    Element app, mixer;
    int logicPid = 0;
    std::map<snap::ParamId, Control> controls;
    std::vector<std::string> layout;              // the strips the controls were read from
    bool switched = false;                        // the view is ours until restoreView()
    Header before;                                // what to put back
    std::map<snap::ParamId, long long> left;      // where our last step left a slider
    std::map<snap::ParamId, double> leftAt;       // and when
    Element tempoSlider;                          // in the control bar
    juce::uint32 tempoSought = 0;                 // when we last had to look for it

    juce::CriticalSection state;                  // guards everything below
    std::map<snap::ParamId, Target> wanted;
    double tempoWanted = 0, tempo = 0;            // BPM; 0 for none, or not seen
    juce::uint32 sent = 0;                        // when the last value was asked for
    std::map<int, std::string> names;             // the strips showing now
    snap::Names known;                            // every id handed out, hidden or not
    bool knownChanged = false;
    snap::Names plugins;                          // plug-in ids by name
    bool pluginsChanged = false;
    snap::Values values;
    std::vector<std::pair<int, snap::LinkEvent>> events;
    std::map<std::string, std::string> types;
    bool typesChanged = false, scanWanted = false;
    bool storeReading = false;                    // a Store is waiting for that reading
    std::string problem = "Looking for Logic's mixer";
};
