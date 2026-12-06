// The scene list view.
#pragma once
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "../core/TapTempo.h"
#include "Processor.h"

// The default editor, working the way a desk's scene manager does: a list of scenes (or
// the cue list) with a selected scene (highlighted) that editing acts on and a Next scene
// (tagged) that GO recalls. Rows are reordered by dragging. Previous and Next have no buttons here:
// they are plugin parameters.
class AltView : public juce::Component, public juce::DragAndDropContainer,
                private juce::ListBoxModel, private juce::Timer {
public:
    AltView(Processor& p, std::function<void(int sceneId)> openMatrix, std::function<void()> classic);
    ~AltView() override;
    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    class List : public juce::ListBox, public juce::DragAndDropTarget {
    public:
        std::function<bool()> mayDrag;
        std::function<void(int from, int insertAt)> dropped;
        bool isInterestedInDragSource(const SourceDetails& d) override;
        void itemDragMove(const SourceDetails& d) override;
        void itemDragExit(const SourceDetails&) override;
        void itemDropped(const SourceDetails& d) override;
        void paintOverChildren(juce::Graphics& g) override;
    private:
        int marker = -1;
    };
    class UpdatePanel;

    int getNumRows() override;
    void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool) override;
    void listBoxItemClicked(int row, const juce::MouseEvent&) override;
    juce::var getDragSourceDescription(const juce::SparseSet<int>& rows) override;
    void timerCallback() override;

    snap::Scene* selected();          // caller holds proc.lock
    void select(int row);
    void edit(const std::function<void(snap::Scene&)>& fn);
    void confirm(bool needed, const juce::String& question, std::function<void()> then);
    void go();
    void store();
    void erase();
    void paste();
    void showCopyFilterMenu();
    void showOptions();
    void showUpdate();

    Processor& proc;
    std::function<void(int)> matrix;
    std::function<void()> classic;
    int selectedRow = -1, selectedId = 0, clipboard = 0;

    List list;
    juce::TextButton allTab{"All scenes"}, cueTab{"Cue list"}, options{"Options..."},
                     lockShow{"Show Lock"}, classicButton{"Classic view"};
    juce::Label status, fadeLabel{ {}, "Crossfade" };
    juce::Slider fade{juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight};
    juce::TextEditor name, notes, tempo;
    juce::Label tempoLabel{ {}, "Tempo" };
    juce::TextButton tap{"Tap tempo"};
    snap::TapTempo taps;
    juce::ToggleButton kinds[7];
    juce::TextButton goButton{"GO"}, undo{"Undo GO"}, storeButton{"Store"}, storeNew{"Store New"},
                     eraseButton{"Delete"}, lockScene{"Lock scene"}, copy{"Copy"}, pasteButton{"Paste"},
                     filter{"Recall filter..."}, copyFilter{"Copy filter to..."}, update{"Update scenes..."},
                     addCue{"Add to cue list"}, removeCue{"Remove from list"}, clearCues{"Clear list"},
                     safes{"Global safes..."}, fadeAll{"Apply to all"};
    std::unique_ptr<UpdatePanel> updatePanel;
};
