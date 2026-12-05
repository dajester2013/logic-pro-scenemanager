// The plugin window.
#pragma once
#include "AltView.h"
#include "PortsWindow.h"
#include "SafeMatrix.h"

// Show list on the left, selected scene and global safes on the right, transport below.
class Editor : public juce::AudioProcessorEditor,
               private juce::TableListBoxModel, private juce::Timer {
public:
    explicit Editor(Processor& p);
    ~Editor() override;
    void resized() override;
    void paint(juce::Graphics& g) override;
    void selectCue(int row);

private:
    int getNumRows() override;
    void paintRowBackground(juce::Graphics& g, int row, int w, int h, bool isSelected) override;
    void paintCell(juce::Graphics& g, int row, int column, int w, int h, bool isSelected) override;
    void selectedRowsChanged(int) override;
    void cellClicked(int row, int column, const juce::MouseEvent&) override;
    void cellDoubleClicked(int row, int column, const juce::MouseEvent&) override;
    void timerCallback() override;

    snap::Scene* selected();   // caller must hold proc.lock
    void edit(const std::function<void(snap::Scene&)>& fn);
    void showScene();
    void storeNew();
    void move(int delta);
    void showAddCueMenu();
    void showPreview();
    void openMatrix(int sceneId);
    void openPorts();
    void setAlt(bool on);

    Processor& proc;
    juce::LookAndFeel_V4 look;
    juce::TextEditor name, notes;
    juce::Label status, fadeLabel{ {}, "Fade" }, recallLabel{ {}, "Recall" }, safeSummary;
    juce::ComboBox linkChoice;
    juce::TextButton scan{"Scan channels"}, lockButton{"Show Lock"},
                     addCue{"Add cue..."}, remove{"Remove cue"}, up{"Move up"}, down{"Move down"},
                     erase{"Delete scene"}, store{"Store new"}, update{"Store"},
                     preview{"Preview changes"}, leftOut{"Channels left out of this scene..."},
                     safes{"Open safe matrix..."}, prev{"Previous"}, go{"GO"};
    juce::TableListBox table;
    juce::GroupComponent sceneGroup, safeGroup{ {}, "Global safes" };
    juce::Slider fade{juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight};
    juce::ToggleButton recall[6];
    juce::Label liveBox, nextBox;
    std::unique_ptr<SafeWindow> matrix;
    juce::TextButton fadeAll{"Apply to all"};
    juce::TextButton portsButton{"MIDI Ports..."};   // not shown on macOS
    std::unique_ptr<PortsWindow> portsWindow;
    juce::TextButton altButton{"Scene list"};
    std::unique_ptr<AltView> alt;
};
