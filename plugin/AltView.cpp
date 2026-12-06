// The scene list view.
#include "AltView.h"
#include "SafeMatrix.h"

namespace {

const juce::Colour kSelected{0xff3d6478}, kNext{0xff2e9e5b}, kLast{0xff6bb3ff};

struct KindName { snap::Kind kind; const char* label; };
const KindName kindNames[] = { { snap::Kind::Level, "Level" }, { snap::Kind::Pan, "Pan" },
                                { snap::Kind::Send, "Sends" }, { snap::Kind::Mute, "Mute" },
                                { snap::Kind::Solo, "Solo" },
                                { snap::Kind::InsertBypass, "Inserts" },
                                { snap::Kind::Tempo, "Tempo" } };
constexpr int kKindCount = (int) std::size(kindNames);

// Only Logic's link knows the tempo.
bool hasTempo(const std::string& link) { return link == "ax"; }

// As few decimals as say it.
juce::String tempoText(double bpm) {
    if (bpm <= 0) return {};
    return juce::String(bpm, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".");
}

} // namespace

// Rows of this list only, and only when editing is allowed.
bool AltView::List::isInterestedInDragSource(const SourceDetails& d) {
    return d.description.isInt() && mayDrag && mayDrag();
}

// Tracks where the row would land.
void AltView::List::itemDragMove(const SourceDetails& d) {
    marker = getInsertionIndexForPosition(d.localPosition.x, d.localPosition.y);
    repaint();
}

// Removes the marker.
void AltView::List::itemDragExit(const SourceDetails&) {
    marker = -1;
    repaint();
}

// Reports the move.
void AltView::List::itemDropped(const SourceDetails& d) {
    const int at = getInsertionIndexForPosition(d.localPosition.x, d.localPosition.y);
    marker = -1;
    if (at >= 0 && dropped) dropped((int) d.description, at);
    repaint();
}

// The insertion line.
void AltView::List::paintOverChildren(juce::Graphics& g) {
    if (marker < 0) return;
    const int rows = getListBoxModel()->getNumRows();
    const int y = marker < rows ? getRowPosition(marker, true).getY()
                                : getRowPosition(rows - 1, true).getBottom();
    g.setColour(juce::Colours::white);
    g.fillRect(0, y - 1, getWidth(), 3);
}

// Writes the mixer as it is now into several scenes at once.
class AltView::UpdatePanel : public juce::Component {
public:
    UpdatePanel(Processor& p, std::function<void()> done) : proc(p), close(std::move(done)) {
        const juce::ScopedLock sl(proc.lock);
        for (auto& s : proc.show.scenes)
            if (!s.locked) add(scenes, s.id, utf8(s.name), false);
        for (auto& [id, channel] : proc.show.strips) add(channels, id, utf8(channel), true);
        for (int i = 0; i < kKindCount; ++i) add(what, i, kindNames[i].label, kindNames[i].kind == snap::Kind::Level);
        for (auto* column : { &scenes, &what, &channels }) {
            column->view.setViewedComponent(&column->body, false);
            addAndMakeVisible(column->view);
        }
        for (auto* c : std::initializer_list<juce::Component*>{ &title, &apply, &cancel }) addAndMakeVisible(c);
        apply.onClick = [this] {
            std::set<int> ids, strips;
            std::set<snap::Kind> picked;
            for (auto& t : scenes.ticks) if (t->getToggleState()) ids.insert((int) t->getProperties()["id"]);
            for (auto& t : channels.ticks) if (t->getToggleState()) strips.insert((int) t->getProperties()["id"]);
            for (int i = 0; i < kKindCount; ++i)
                if (what.ticks[(size_t) i]->getToggleState()) picked.insert(kindNames[i].kind);
            if (picked.count(snap::Kind::Send)) picked.insert(snap::Kind::SendOn);
            {
                const juce::ScopedLock inner(proc.lock);
                if (!ids.empty() && !proc.show.locked) proc.updateScenes(ids, picked, strips);
            }
            close();
        };
        cancel.onClick = [this] { close(); };
    }

    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour(0xff222a2e));
        g.setColour(juce::Colours::white);
        auto area = getLocalBounds().reduced(16).withTrimmedTop(34).removeFromTop(22);
        const int third = area.getWidth() / 3;
        for (auto* heading : { "Scenes to update", "Parameters", "Channels" })
            g.drawText(heading, area.removeFromLeft(third), juce::Justification::centredLeft);
    }

    void resized() override {
        auto area = getLocalBounds().reduced(16);
        title.setBounds(area.removeFromTop(28));
        area.removeFromTop(30);
        auto buttons = area.removeFromBottom(32);
        apply.setBounds(buttons.removeFromRight(120));
        buttons.removeFromRight(8);
        cancel.setBounds(buttons.removeFromRight(120));
        area.removeFromBottom(10);
        const int third = area.getWidth() / 3;
        for (auto* column : { &scenes, &what, &channels }) {
            column->view.setBounds(area.removeFromLeft(third).reduced(0, 2));
            column->body.setSize(third - 14, (int) column->ticks.size() * 24);
            for (size_t i = 0; i < column->ticks.size(); ++i)
                column->ticks[i]->setBounds(0, (int) i * 24, third - 14, 24);
        }
    }

private:
    struct Column {
        juce::Component body;
        juce::Viewport view;
        std::vector<std::unique_ptr<juce::ToggleButton>> ticks;
    };
    static void add(Column& c, int id, const juce::String& text, bool on) {
        auto t = std::make_unique<juce::ToggleButton>(text);
        t->getProperties().set("id", id);
        t->setToggleState(on, juce::dontSendNotification);
        c.body.addAndMakeVisible(*t);
        c.ticks.push_back(std::move(t));
    }

    Processor& proc;
    std::function<void()> close;
    Column scenes, what, channels;
    juce::Label title{ {}, "Update scenes with the mixer's current values" };
    juce::TextButton apply{"Update"}, cancel{"Cancel"};
};

// Builds the controls and wires up their actions.
AltView::AltView(Processor& p, std::function<void(int)> openMatrix, std::function<void()> back)
    : proc(p), matrix(std::move(openMatrix)), classic(std::move(back)) {
    for (auto* c : std::initializer_list<juce::Component*>{ &tempoLabel, &tempo, &tap, &list, &allTab, &cueTab, &options, &lockShow,
             &classicButton, &status, &fadeLabel, &fade, &name, &notes, &goButton, &undo, &storeButton,
             &storeNew, &eraseButton, &lockScene, &copy, &pasteButton, &filter, &copyFilter, &update,
             &addCue, &removeCue, &clearCues, &safes, &fadeAll })
        addAndMakeVisible(c);

    list.setModel(this);
    list.setRowHeight(34);
    list.setOutlineThickness(1);
    list.mayDrag = [this] {
        const juce::ScopedLock sl(proc.lock);
        return !proc.show.locked && !proc.storing();
    };
    list.dropped = [this](int from, int insertAt) {
        {
            const juce::ScopedLock sl(proc.lock);
            if (proc.show.locked || proc.storing()) return;
            const int to = insertAt > from ? insertAt - 1 : insertAt;
            if (proc.show.moveItem(from, to) && selectedRow == from) selectedRow = to;
        }
        list.updateContent();
        timerCallback();
    };

    auto tab = [this](bool cues) {
        {
            const juce::ScopedLock sl(proc.lock);
            if (proc.storing()) return;
            proc.show.setUseCues(cues);
        }
        selectedRow = -1;      // found again by id
        list.updateContent();
        timerCallback();
    };
    allTab.onClick = [tab] { tab(false); };
    cueTab.onClick = [tab] { tab(true); };
    allTab.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff4a6a7a));
    cueTab.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff4a6a7a));
    lockShow.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff8c2f33));
    lockShow.onClick = [this] {
        {
            const juce::ScopedLock sl(proc.lock);
            proc.show.locked = !proc.show.locked;
        }
        timerCallback();
    };
    classicButton.onClick = [this] { classic(); };
    options.onClick = [this] { showOptions(); };
    status.setJustificationType(juce::Justification::centredRight);

    fade.setRange(0.0, 10.0, 0.1);
    fade.setTextValueSuffix(" s");
    fade.onValueChange = [this] { edit([this](snap::Scene& s) { s.fadeSeconds = fade.getValue(); }); };
    fadeAll.onClick = [this] {
        const juce::ScopedLock sl(proc.lock);
        const auto* picked = selected();
        if (picked == nullptr || proc.show.locked) return;
        const double seconds = picked->fadeSeconds;
        for (auto& s : proc.show.scenes)
            if (!s.locked) s.fadeSeconds = seconds;
    };
    tempo.setTextToShowWhenEmpty("unchanged", juce::Colours::grey);
    tempo.setInputRestrictions(6, "0123456789.");
    auto typed = [this] {
        const double bpm = tempo.getText().getDoubleValue();
        if (tempo.getText().isNotEmpty() && (bpm < snap::kMinTempo || bpm > snap::kMaxTempo)) return;
        edit([bpm](snap::Scene& s) { s.tempo = bpm; });
    };
    // Taken when the typing is done, so that a half-typed number is never recalled.
    tempo.onReturnKey = [this, typed] { typed(); tempo.giveAwayKeyboardFocus(); };
    tempo.onFocusLost = typed;
    tempo.onEscapeKey = [this] {
        {
            const juce::ScopedLock sl(proc.lock);
            const auto* s = selected();
            tempo.setText(s ? tempoText(s->tempo) : juce::String(), false);
        }
        tempo.giveAwayKeyboardFocus();
    };
    tap.setTriggeredOnMouseDown(true);
    tap.onClick = [this] {
        proc.tap(juce::Time::getMillisecondCounterHiRes() / 1000.0);
        timerCallback();
    };
    name.setTextToShowWhenEmpty("Scene name", juce::Colours::grey);
    name.onTextChange = [this] { edit([this](snap::Scene& s) { s.name = name.getText().toStdString(); }); };
    notes.setTextToShowWhenEmpty("Notes", juce::Colours::grey);
    notes.setMultiLine(true);
    notes.setReturnKeyStartsNewLine(true);
    notes.onTextChange = [this] { edit([this](snap::Scene& s) { s.notes = notes.getText().toStdString(); }); };
    for (int i = 0; i < kKindCount; ++i) {
        addAndMakeVisible(kinds[i]);
        kinds[i].setButtonText(kindNames[i].label);
        kinds[i].onClick = [this, i] {
            edit([this, i](snap::Scene& s) {
                if (kinds[i].getToggleState()) s.exclude.kinds.erase(kindNames[i].kind);
                else s.exclude.kinds.insert(kindNames[i].kind);
            });
        };
    }

    goButton.setColour(juce::TextButton::buttonColourId, kNext);
    goButton.onClick = [this] { go(); };
    undo.onClick = [this] {
        const juce::ScopedLock sl(proc.lock);
        if (!proc.scanning() && !proc.storing()) proc.engine.undo(proc.show);
    };
    storeButton.onClick = [this] { store(); };
    storeNew.onClick = [this] { proc.store(0); };
    eraseButton.onClick = [this] { erase(); };
    lockScene.onClick = [this] {
        {
            const juce::ScopedLock sl(proc.lock);
            if (auto* s = selected(); s != nullptr && !proc.show.locked) s->locked = !s->locked;
        }
        timerCallback();
    };
    copy.onClick = [this] { clipboard = selectedId; timerCallback(); };
    pasteButton.onClick = [this] { paste(); };
    filter.onClick = [this] { if (selectedId != 0) matrix(selectedId); };
    safes.onClick = [this] { matrix(0); };
    copyFilter.onClick = [this] { showCopyFilterMenu(); };
    update.onClick = [this] { showUpdate(); };
    addCue.onClick = [this] {
        const juce::ScopedLock sl(proc.lock);
        if (!proc.show.locked) proc.show.addCue(selectedId);
    };
    removeCue.onClick = [this] {
        {
            const juce::ScopedLock sl(proc.lock);
            if (!proc.show.locked && proc.show.useCues) proc.show.removeCue(selectedRow);
        }
        selectedRow = -1;
        list.updateContent();
        timerCallback();
    };
    clearCues.onClick = [this] {
        confirm(true, "Remove every cue from the list? The scenes are kept.", [this] {
            const juce::ScopedLock sl(proc.lock);
            if (proc.show.locked) return;
            while (!proc.show.cues.empty()) proc.show.removeCue((int) proc.show.cues.size() - 1);
        });
    };

    {
        const juce::ScopedLock sl(proc.lock);
        selectedId = proc.selectedScene;
        if (selectedId == 0) selectedId = proc.show.lastScene;
        proc.selectedScene = selectedId;
    }
    timerCallback();
    startTimerHz(10);
}

// With the window shut, no scene counts as selected.
AltView::~AltView() {
    proc.selectedScene = 0;
    list.setModel(nullptr);
}

// Background.
void AltView::paint(juce::Graphics& g) {
    g.fillAll(getLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId));
}

// List on the left, selected scene and its buttons on the right.
void AltView::resized() {
    auto area = getLocalBounds().reduced(12);
    auto top = area.removeFromTop(30);
    allTab.setBounds(top.removeFromLeft(110));
    cueTab.setBounds(top.removeFromLeft(110));
    classicButton.setBounds(top.removeFromRight(110));
    top.removeFromRight(8);
    lockShow.setBounds(top.removeFromRight(96));
    top.removeFromRight(8);
    options.setBounds(top.removeFromRight(96));
    top.removeFromRight(8);
    status.setBounds(top);
    area.removeFromTop(10);

    auto side = area.removeFromRight(420);
    area.removeFromRight(12);
    auto under = area.removeFromBottom(38).reduced(0, 5);
    for (auto* b : { &addCue, &removeCue, &clearCues }) {
        if (!b->isVisible()) continue;
        b->setBounds(under.removeFromLeft(140));
        under.removeFromLeft(8);
    }
    safes.setBounds(under.removeFromRight(140));
    list.setBounds(area);

    auto row = [&side](int height) {
        auto r = side.removeFromTop(height);
        side.removeFromTop(8);
        return r;
    };
    auto three = [](juce::Rectangle<int> r, juce::Component& a, juce::Component& b, juce::Component& c) {
        const int w = (r.getWidth() - 16) / 3;
        a.setBounds(r.removeFromLeft(w));
        r.removeFromLeft(8);
        b.setBounds(r.removeFromLeft(w));
        r.removeFromLeft(8);
        c.setBounds(r);
    };
    auto fadeRow = row(26);
    fadeLabel.setBounds(fadeRow.removeFromLeft(76));
    fadeAll.setBounds(fadeRow.removeFromRight(100));
    fadeRow.removeFromRight(8);
    fade.setBounds(fadeRow);
    auto tempoRow = row(28);
    tempoLabel.setBounds(tempoRow.removeFromLeft(76));
    tap.setBounds(tempoRow.removeFromRight(168));
    tempo.setBounds(tempoRow.removeFromLeft(110));
    name.setBounds(row(28));

    // The buttons keep their place at the bottom; the notes take what is left.
    auto bottom = side.removeFromBottom(26 + 64 + 3 * 32 + 4 * 8);
    notes.setBounds(side.withTrimmedBottom(8));
    side = bottom;
    auto ticks = row(26);
    for (auto& k : kinds) k.setBounds(ticks.removeFromLeft(420 / kKindCount));
    auto recall = row(64);
    undo.setBounds(recall.removeFromRight(130));
    recall.removeFromRight(8);
    goButton.setBounds(recall);
    three(row(32), storeButton, storeNew, eraseButton);
    three(row(32), lockScene, copy, pasteButton);
    three(row(32), filter, copyFilter, update);
    if (updatePanel != nullptr) updatePanel->setBounds(getLocalBounds().reduced(60, 40));
}

// One row per playlist item.
int AltView::getNumRows() {
    const juce::ScopedLock sl(proc.lock);
    return (int) proc.show.playlist().size();
}

// Scene name and its badges.
void AltView::paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool) {
    const juce::ScopedLock sl(proc.lock);
    const auto ids = proc.show.playlist();
    if (row < 0 || row >= (int) ids.size()) return;
    const auto* s = proc.show.find(ids[(size_t) row]);
    if (s == nullptr) return;

    const bool isSelected = row == selectedRow, isNext = row == proc.show.nextCue();
    if (row % 2) g.fillAll(juce::Colours::white.withAlpha(0.03f));
    if (isSelected) { g.setColour(kSelected); g.fillRect(0, 1, w, h - 2); }

    g.setColour(juce::Colours::white);
    g.setFont(juce::Font(juce::FontOptions(16.0f, juce::Font::bold)));
    g.drawText(utf8(s->name), 12, 0, w - 260, h, juce::Justification::centredLeft);

    int right = w - 8;
    auto badge = [&](const juce::String& text, juce::Colour colour) {
        const int width = 8 + text.length() * 7;
        right -= width + 4;
        g.setColour(juce::Colour(0xff181f22));
        g.fillRoundedRectangle((float) right, 7.0f, (float) width, (float) h - 14, 3.0f);
        g.setColour(colour);
        g.setFont(juce::Font(juce::FontOptions(11.0f, juce::Font::bold)));
        g.drawText(text, right, 0, width, h, juce::Justification::centred);
    };
    if (s->locked) badge("LOCK", juce::Colours::salmon);
    if (!s->exclude.kinds.empty() || !s->exclude.strips.empty() || !s->exclude.params.empty())
        badge("FILTER", juce::Colours::violet);
    if (s->fadeSeconds > 0) badge(juce::String(s->fadeSeconds, 1) + " s", juce::Colours::white);
    if (s->tempo > 0) badge(tempoText(s->tempo) + " BPM", juce::Colours::white);
    if (s->id == proc.show.lastScene) badge("LAST", kLast);
    if (isNext) badge("NEXT", juce::Colour(0xff6fe39b));
}

// Touching a scene selects it and makes it Next, as on the desk.
void AltView::listBoxItemClicked(int row, const juce::MouseEvent& e) {
    if (e.mouseWasDraggedSinceMouseDown()) return;
    select(row);
    bool touch;
    {
        const juce::ScopedLock sl(proc.lock);
        if (!proc.storing()) proc.show.cued = row;
        touch = proc.show.options.goOnTouch;
    }
    if (touch) go();
    timerCallback();
}

// The dragged row's number.
juce::var AltView::getDragSourceDescription(const juce::SparseSet<int>& rows) {
    return rows.isEmpty() ? juce::var() : juce::var(rows[0]);
}

// The selected scene, or null.
snap::Scene* AltView::selected() {
    for (auto& s : proc.show.scenes)
        if (s.id == selectedId) return &s;
    return nullptr;
}

// Moves the highlight.
void AltView::select(int row) {
    const juce::ScopedLock sl(proc.lock);
    const auto ids = proc.show.playlist();
    if (row < 0 || row >= (int) ids.size()) return;
    selectedRow = row;
    // Leaving the tempo box first, so what was typed goes to the scene it was typed for.
    tempo.giveAwayKeyboardFocus();
    selectedId = ids[(size_t) row];
    proc.selectedScene = selectedId;
    // Leaving the text boxes, so they show the newly picked scene.
    name.giveAwayKeyboardFocus();
    notes.giveAwayKeyboardFocus();
}

// Changes the selected scene unless it or the show is locked.
void AltView::edit(const std::function<void(snap::Scene&)>& fn) {
    const juce::ScopedLock sl(proc.lock);
    if (auto* s = selected(); s != nullptr && !s->locked && !proc.show.locked) fn(*s);
}

// Runs `then`, after asking if `needed`.
void AltView::confirm(bool needed, const juce::String& question, std::function<void()> then) {
    if (!needed) { then(); return; }
    juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::QuestionIcon, "Snapshots", question,
        "OK", "Cancel", this, juce::ModalCallbackFunction::create(
            [safe = juce::Component::SafePointer<AltView>(this), then](int ok) {
                if (ok != 0 && safe != nullptr) then();
            }));
}

// GO, with the optional confirmation.
void AltView::go() {
    bool ask;
    juce::String next;
    {
        const juce::ScopedLock sl(proc.lock);
        const auto ids = proc.show.playlist();
        const int n = proc.show.nextCue();
        if (n < 0 || n >= (int) ids.size()) return;
        const auto* s = proc.show.find(ids[(size_t) n]);
        if (s == nullptr) return;
        next = utf8(s->name);
        ask = proc.show.options.confirmRecall;
    }
    confirm(ask, "Recall \"" + next + "\"?", [this] {
        const juce::ScopedLock sl(proc.lock);
        proc.go();
    });
}

// Store into the selected scene.
void AltView::store() {
    bool ask;
    int id;
    juce::String what;
    {
        const juce::ScopedLock sl(proc.lock);
        auto* s = selected();
        if (s == nullptr || s->locked || proc.show.locked) return;
        id = s->id;
        what = utf8(s->name);
        ask = proc.show.options.confirmStore;
    }
    confirm(ask, "Store the mixer into \"" + what + "\"?", [this, id] { proc.store(id); });
}

// Delete, which always asks.
void AltView::erase() {
    int id;
    juce::String what;
    {
        const juce::ScopedLock sl(proc.lock);
        auto* s = selected();
        if (s == nullptr || s->locked || proc.show.locked) return;
        id = s->id;
        what = utf8(s->name);
    }
    confirm(true, "Delete \"" + what + "\"?", [this, id] {
        {
            const juce::ScopedLock sl(proc.lock);
            if (!proc.show.locked && !proc.storing()) proc.show.deleteScene(id);
            selectedId = 0;
            proc.selectedScene = 0;
        }
        selectedRow = -1;
        list.updateContent();
    });
}

// Paste over the selected scene.
void AltView::paste() {
    bool ask;
    int id;
    juce::String what;
    {
        const juce::ScopedLock sl(proc.lock);
        auto* s = selected();
        if (s == nullptr || s->locked || proc.show.locked || proc.show.find(clipboard) == nullptr) return;
        id = s->id;
        what = utf8(s->name);
        ask = proc.show.options.confirmStore;
    }
    confirm(ask, "Paste over the contents of \"" + what + "\"?", [this, id, from = clipboard] {
        const juce::ScopedLock sl(proc.lock);
        if (!proc.show.locked) proc.show.copyContent(from, id);
    });
}

// Copies the selected scene's recall filter to others.
void AltView::showCopyFilterMenu() {
    juce::PopupMenu menu;
    const int from = selectedId;
    auto apply = [safe = juce::Component::SafePointer<AltView>(this), from](int to) {
        if (safe == nullptr) return;
        const juce::ScopedLock sl(safe->proc.lock);
        auto& show = safe->proc.show;
        const auto* source = show.find(from);
        if (source == nullptr || show.locked) return;
        const auto copied = source->exclude;
        for (auto& s : show.scenes)
            if (s.id != from && !s.locked && (to == 0 || s.id == to)) s.exclude = copied;
    };
    menu.addItem("All other scenes", [apply] { apply(0); });
    menu.addSeparator();
    {
        const juce::ScopedLock sl(proc.lock);
        for (auto& s : proc.show.scenes)
            if (s.id != from && !s.locked) menu.addItem(utf8(s.name), [apply, id = s.id] { apply(id); });
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(copyFilter));
}

// The options menu.
void AltView::showOptions() {
    juce::PopupMenu menu;
    const juce::ScopedLock sl(proc.lock);
    auto add = [&](const char* text, bool snap::Options::* option) {
        menu.addItem(text, !proc.show.locked, proc.show.options.*option,
            [safe = juce::Component::SafePointer<AltView>(this), option] {
                if (safe == nullptr) return;
                const juce::ScopedLock inner(safe->proc.lock);
                safe->proc.show.options.*option = !(safe->proc.show.options.*option);
            });
    };
    add("Confirm before Store", &snap::Options::confirmStore);
    add("Confirm before GO", &snap::Options::confirmRecall);
    add("Auto Store the last scene before recalling another", &snap::Options::autoStore);
    add("Auto Increment Next after a recall", &snap::Options::autoIncrement);
    add("GO on touch", &snap::Options::goOnTouch);
    menu.addSeparator();
    menu.addItem("Learn mode (controller presses do nothing)", true, proc.learning(),
        [safe = juce::Component::SafePointer<AltView>(this)] {
            if (safe != nullptr) safe->proc.setLearning(!safe->proc.learning());
        });
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(options));
}

// Opens the Update scenes panel.
void AltView::showUpdate() {
    updatePanel = std::make_unique<UpdatePanel>(proc, [safe = juce::Component::SafePointer<AltView>(this)] {
        // Called from the panel's own button, so it goes once that has returned.
        juce::MessageManager::callAsync([safe] { if (safe != nullptr) safe->updatePanel.reset(); });
    });
    addAndMakeVisible(*updatePanel);
    updatePanel->setBounds(getLocalBounds().reduced(60, 40));
}

// Brings the view up to date with the show and the mixer.
void AltView::timerCallback() {
    int stored = -1;
    {
        const juce::ScopedLock sl(proc.lock);
        std::swap(stored, proc.storedCue);
    }
    list.updateContent();
    if (stored >= 0) select(stored);
    {
        const juce::ScopedLock sl(proc.lock);
        const auto& show = proc.show;
        const auto ids = show.playlist();
        // Keep the yellow pointer on its scene as the list changes under it.
        if (selectedRow < 0 || selectedRow >= (int) ids.size() || ids[(size_t) selectedRow] != selectedId) {
            selectedRow = -1;
            for (int i = 0; i < (int) ids.size() && selectedRow < 0; ++i)
                if (ids[(size_t) i] == selectedId) selectedRow = i;
        }
        auto* s = selected();
        const bool busy = proc.link != nullptr && proc.link->sendsBusy();
        const bool problem = proc.link != nullptr && !proc.link->status().empty();
        const bool ready = !proc.engine.live.empty() && !busy && !problem && !proc.storing();
        const bool editable = !show.locked && !proc.storing();
        const bool open = s != nullptr && editable && !s->locked;

        juce::String text = "Connected, " + juce::String((int) show.strips.size()) + " channels";
        if (proc.learning()) text = "LEARN MODE: controller presses do nothing";
        else if (!proc.connected) text = "Not connected";
        else if (problem) text = utf8(proc.link->status());
        else if (proc.storing()) text = "Storing: reading the mixer...";
        else if (proc.engine.live.empty()) text = "Waiting for mixer data";
        else if (proc.engine.fading()) text = "Fading...";
        status.setText(text, juce::dontSendNotification);

        allTab.setToggleState(!show.useCues, juce::dontSendNotification);
        cueTab.setToggleState(show.useCues, juce::dontSendNotification);
        lockShow.setToggleState(show.locked, juce::dontSendNotification);
        lockShow.setEnabled(!proc.storing());

        if (!name.hasKeyboardFocus(true)) name.setText(s ? utf8(s->name) : juce::String(), false);
        if (!notes.hasKeyboardFocus(true)) notes.setText(s ? utf8(s->notes) : juce::String(), false);
        if (!fade.isMouseButtonDown(true)) fade.setValue(s ? s->fadeSeconds : 0.0, juce::dontSendNotification);
        if (!tempo.hasKeyboardFocus(true)) tempo.setText(s ? tempoText(s->tempo) : juce::String(), false);
        tempo.setReadOnly(!open);
        // Works whatever is locked, as it leaves the show alone. Shows the live tempo.
        tap.setEnabled(!proc.storing() && proc.engine.tempo > 0);
        tap.setButtonText(proc.engine.tempo > 0 ? "Tap tempo (" + tempoText(proc.engine.tempo) + ")"
                                                : juce::String("Tap tempo"));
        name.setReadOnly(!open);
        notes.setReadOnly(!open);
        fade.setEnabled(open);
        fadeAll.setEnabled(editable && s != nullptr);
        for (int i = 0; i < kKindCount; ++i) {
            const bool available = (kindNames[i].kind != snap::Kind::Tempo || hasTempo(show.link))
                && (kindNames[i].kind != snap::Kind::Send || hasSends(show.link))
                && (kindNames[i].kind != snap::Kind::InsertBypass || hasInserts(show.link));
            kinds[i].setToggleState(s != nullptr && available && !s->exclude.kinds.count(kindNames[i].kind),
                                    juce::dontSendNotification);
            kinds[i].setEnabled(open && available);
        }

        goButton.setEnabled(!proc.storing() && show.nextCue() >= 0 && show.nextCue() < (int) ids.size());
        undo.setEnabled(!proc.storing() && proc.engine.canUndo());
        storeButton.setEnabled(open && ready);
        storeNew.setEnabled(editable && ready);
        eraseButton.setEnabled(open);
        lockScene.setEnabled(s != nullptr && editable);
        lockScene.setButtonText(s != nullptr && s->locked ? "Unlock scene" : "Lock scene");
        copy.setEnabled(s != nullptr);
        pasteButton.setEnabled(open && show.find(clipboard) != nullptr && clipboard != selectedId);
        filter.setEnabled(open);
        copyFilter.setEnabled(s != nullptr && editable);
        update.setEnabled(editable && ready && !show.scenes.empty() && updatePanel == nullptr);
        safes.setEnabled(editable);

        const bool cues = show.useCues;
        const bool moved = removeCue.isVisible() != cues || addCue.isVisible() == cues;
        addCue.setVisible(!cues);
        removeCue.setVisible(cues);
        clearCues.setVisible(cues);
        addCue.setEnabled(editable && s != nullptr);
        removeCue.setEnabled(editable && selectedRow >= 0);
        clearCues.setEnabled(editable && !show.cues.empty());
        if (moved) resized();
    }
    list.repaint();
}
