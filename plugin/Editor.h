#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "Processor.h"

// Show list on the left; selected scene, safes and channel scan on the right.
class Editor : public juce::AudioProcessorEditor,
               private juce::ListBoxModel, private juce::Timer {
public:
    explicit Editor(Processor& p);
    void resized() override;
    void paint(juce::Graphics& g) override;

private:
    int getNumRows() override;
    void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool isSelected) override;
    void selectedRowsChanged(int) override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override;
    void timerCallback() override;

    snap::Scene* selected();   // caller must hold proc.lock
    void edit(const std::function<void(snap::Scene&)>& fn);
    void storeNew();
    void move(int delta);
    void showAddCueMenu();
    // sceneId 0 edits the global safes, otherwise that scene's recall scope.
    void showFilterMenu(int sceneId, juce::Component& target);
    void toggle(int sceneId, const std::function<void(snap::Filter&)>& fn);

    Processor& proc;
    juce::ListBox list;
    juce::TextButton store{"Store new"}, update{"Update"}, addCue{"Add cue..."}, remove{"Remove cue"},
                     erase{"Delete scene"}, up{"Up"}, down{"Down"}, prev{"Previous"}, go{"GO"},
                     safes{"Global safes..."}, scope{"Scene recall scope..."}, scan{"Scan channels"};
    juce::TextEditor name, notes;
    juce::Slider fade{juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight};
    juce::Label status;
    juce::ComboBox linkChoice;
};
