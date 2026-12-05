#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "../core/Engine.h"
#include "../core/Serialize.h"
#include "ControlPort.h"
#include "Link.h"

// Pass-through audio effect that owns the show. All access to show/engine is under `lock`.
class Processor : public juce::AudioProcessor, private juce::HighResolutionTimer {
public:
    Processor();
    ~Processor() override;

    juce::CriticalSection lock;
    snap::Show show;
    std::unique_ptr<Link> link;
    ControlPort control;
    snap::Engine engine;
    void startScan();
    // Saves the mixer into a scene (0: a new one, added to the show). Links that have to
    // visit each channel for its sends do that first, so this may finish later.
    void store(int sceneId);
    bool storing() const { return pending >= 0; }   // caller holds `lock`
    int storedCue = -1;                             // cue a new scene landed on, for the editor
    bool scanning() const;                      // caller holds `lock`
    void selectLink(const std::string& kind);   // message thread, without `lock`
    void reopenPorts();                          // after show.ports changes; without `lock`
    bool connected = false;   // false: no virtual ports for this instance

    void getStateInformation(juce::MemoryBlock& dest) override;
    void setStateInformation(const void* data, int size) override;

    const juce::String getName() const override { return "Snapshots"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

private:
    void hiResTimerCallback() override;
    void received(int strip, const snap::LinkEvent& e);
    void capture(int sceneId);                  // caller holds `lock`
    bool owner = false, replay = false;
    snap::Names slots;                          // every named slot, mirrored ones included
    int pending = -1;                           // scene waiting for the sends to be read
    double last = 0;
};
