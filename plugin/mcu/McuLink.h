#pragma once
#include <array>
#include <juce_audio_devices/juce_audio_devices.h>
#include "../../core/mcu/Mcu.h"
#include "../Link.h"

// Virtual Mackie Control units: "Snapshots 1" (main) to "Snapshots 8" (extenders).
// Strip id = unit * 8 + channel.
class McuLink : public Link, private juce::MidiInputCallback {
public:
    McuLink();
    ~McuLink() override;

    bool open() override;
    void send(const snap::ParamId& p, double value) override;   // Level, Pan, Mute, Solo
    void tick(double seconds) override;
    void resync() override;
    bool canScan() const override { return true; }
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
    void deliver(int unit, const std::vector<snap::LinkEvent>& events);

    juce::CriticalSection state;
    std::array<Unit, snap::mcu::kUnits> units;
    snap::mcu::Scanner scanner;
    bool scanDone = false;
};
