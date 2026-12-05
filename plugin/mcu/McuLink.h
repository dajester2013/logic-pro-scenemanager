// The Mackie Control link.
#pragma once
#include <array>
#include <juce_audio_devices/juce_audio_devices.h>
#include "../../core/Model.h"
#include "../../core/mcu/SendSession.h"
#include "../Link.h"

// Virtual Mackie Control units: "Snapshots 1" (main) to "Snapshots 8" (extenders).
// Strip id = unit * 8 + channel. Off macOS: existing ports "Snapshots N to DAW" and
// "Snapshots N from DAW" (docs/windows.md).
class McuLink : public Link, private juce::MidiInputCallback {
public:
    explicit McuLink(const snap::Show& ports);   // only the port choices are read
    ~McuLink() override;

    bool open() override;
    void send(const snap::ParamId& p, double value) override;   // Level, Pan, Mute, Solo, Send
   #if ! JUCE_MAC    // sends follow Ardour's behaviour, not Logic's
    bool canReadSends() const override { return true; }
   #endif
    void readSends(const std::vector<int>& strips) override;
    bool sendsBusy() const override;
    bool sendsNotFound() const override;
    void tick(double seconds) override;
    void resync() override;
    // The scan presses Logic's Global View buttons, so it is only offered on macOS.
   #if JUCE_MAC
    bool canScan() const override { return true; }
   #else
    bool canScan() const override { return false; }
   #endif
    void startScan() override;
    bool scanning() const override;
    bool takeScan(std::map<std::string, std::string>& types) override;

private:
    struct Unit {
        snap::mcu::Surface surface;
        std::unique_ptr<juce::MidiOutput> out;
        std::unique_ptr<juce::MidiInput> in;
        std::string name[snap::mcu::kChannels];
    };
    void close();
    void handleIncomingMidiMessage(juce::MidiInput* source, const juce::MidiMessage& m) override;
    void emitTo(int unit, const snap::mcu::Bytes& b);
    void write(const snap::ParamId& p, double value);   // holds `state`
    void emitMain(const snap::mcu::Bytes& b);
    void deliverMaster(double level);
    void deliver(int unit, const std::vector<snap::LinkEvent>& events);

    snap::Show chosen;
    juce::CriticalSection state;
    std::array<Unit, snap::mcu::kUnits> units;
    snap::mcu::Scanner scanner;
    snap::mcu::SendSession session{ [this](int unit, const snap::mcu::Bytes& b) { emitTo(unit, b); } };
    snap::mcu::SendSession::Levels waiting;      // sends to set once faders are quiet
    std::map<snap::ParamId, double> held;        // other changes made during a session
    double quiet = 0;
    snap::mcu::MasterFader master;      // used off macOS only
    bool scanDone = false;
};
