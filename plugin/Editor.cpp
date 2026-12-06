// The classic view, and the window that holds either view.
#include "Editor.h"
#include "osc/OscPlugin.h"

namespace {

enum Column { CueColumn = 1, SceneColumn, StateColumn, FadeColumn, RecallColumn, NotesColumn };

struct RecallKind { snap::Kind kind; const char* label; };
const RecallKind recallKinds[6] = { { snap::Kind::Level, "Level" }, { snap::Kind::Pan, "Pan" },
                                    { snap::Kind::Send, "Sends" }, { snap::Kind::Mute, "Mute" },
                                    { snap::Kind::Solo, "Solo" },
                                    { snap::Kind::InsertBypass, "Inserts" } };

// The Recalls column.
juce::String recallText(const snap::Scene& s, bool sends) {
    juce::StringArray on;
    int possible = 0;
    for (auto& k : recallKinds) {
        if (k.kind == snap::Kind::Send && !sends) continue;
        if (k.kind == snap::Kind::InsertBypass && !sends) continue;
        ++possible;
        if (!s.exclude.kinds.count(k.kind)) on.add(k.label);
    }
    if (on.size() == possible) return "All";
    return on.isEmpty() ? "Nothing" : on.joinIntoString(", ");
}

// A value as Preview shows it.
juce::String valueText(const snap::ParamId& p, double v) {
    if (p.kind == snap::Kind::InsertBypass) return v >= 0.5 ? "bypassed" : "active";
    if (p.kind == snap::Kind::Mute || p.kind == snap::Kind::Solo || p.kind == snap::Kind::SendOn
        || p.kind == snap::Kind::RecordArm || p.kind == snap::Kind::InputMonitor)
        return v >= 0.5 ? "on" : "off";
    return juce::String(juce::roundToInt(v * 100.0)) + "%";
}

// Channels a scene holds values for that the mixer does not show now.
juce::StringArray hiddenFrom(const snap::Scene& s, const snap::Names& shown) {
    juce::StringArray out;
    for (auto& [id, name] : s.names)
        if (snap::follow(id, s.names, shown) < 0) out.add(utf8(name));
    return out;
}

} // namespace

// Builds the controls and wires up their actions.
Editor::Editor(Processor& p) : AudioProcessorEditor(p), proc(p) {
    setLookAndFeel(&look);
    look.setColour(juce::TableHeaderComponent::backgroundColourId, juce::Colour(0xff181f22));
    look.setColour(juce::TableHeaderComponent::textColourId, juce::Colours::white);
    look.setColour(juce::TableHeaderComponent::outlineColourId, juce::Colour(0xff4a565c));
    for (auto* c : std::initializer_list<juce::Component*>{ &status, &linkChoice, &lockButton,
             &table, &addCue, &remove, &up, &down, &erase, &sceneGroup, &name, &notes, &fadeLabel, &fade,
             &recallLabel, &store, &update, &preview, &leftOut, &safeGroup, &safeSummary, &safes,
             &prev, &liveBox, &nextBox, &go })
        addAndMakeVisible(c);

    status.setJustificationType(juce::Justification::centredRight);

    // Only what makes sense in the DAW that loaded us; everything if it is not recognised.
    const juce::PluginHostType host;
    linkChoice.addItem("Mackie", 1);
    // Item 1 is Mackie; item n + 2 is OSC plugin n.
    for (int n = 0; n < (int) oscPlugins().size(); ++n)
        if (oscPlugins()[(size_t) n].offered(host))
            linkChoice.addItem(oscPlugins()[(size_t) n].label, n + 2);
    linkChoice.onChange = [this] {
        const int id = linkChoice.getSelectedId();
        const std::string kind = id >= 2 ? oscPlugins()[(size_t) id - 2].id : std::string("mcu");
        bool changed = false;
        {
            const juce::ScopedLock sl(proc.lock);
            changed = proc.show.link != kind;
        }
        if (changed) {
            matrix.reset();   // its columns depend on the link
            proc.selectLink(kind);
        }
    };
    addAndMakeVisible(scan);
    scan.onClick = [this] { proc.startScan(); };
   #if ! JUCE_MAC
    scan.setVisible(false);   // channel types can only be scanned on macOS
   #else
    // Accessibility is the only link here, and it sees channel types by itself.
    linkChoice.setVisible(false);
    scan.setVisible(false);
   #endif
   #if ! JUCE_MAC
    addAndMakeVisible(portsButton);
    portsButton.onClick = [this] { openPorts(); };
   #endif
    lockButton.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff8c2f33));
    lockButton.onClick = [this] {
        {
            const juce::ScopedLock sl(proc.lock);
            proc.show.locked = !proc.show.locked;
        }
        matrix.reset();
        portsWindow.reset();
        timerCallback();
    };

    auto& header = table.getHeader();
    const auto fixed = juce::TableHeaderComponent::visible;
    header.addColumn("Cue", CueColumn, 50, 50, 50, fixed);
    header.addColumn("Scene", SceneColumn, 210, 100, 400, fixed);
    header.addColumn("State", StateColumn, 90, 90, 90, fixed);
    header.addColumn("Fade", FadeColumn, 60, 60, 60, fixed);
    header.addColumn("Recalls", RecallColumn, 150, 80, 250, fixed);
    header.addColumn("Notes", NotesColumn, 220, 80, 400, fixed);
    header.setStretchToFitActive(true);
    table.setModel(this);
    table.setOutlineThickness(1);

    addCue.onClick = [this] { showAddCueMenu(); };
    remove.onClick = [this] {
        const juce::ScopedLock sl(proc.lock);
        proc.show.removeCue(table.getSelectedRow());
        table.deselectAllRows();
        table.updateContent();
    };
    up.onClick = [this] { move(-1); };
    down.onClick = [this] { move(1); };
    erase.onClick = [this] {
        matrix.reset();
        const juce::ScopedLock sl(proc.lock);
        if (auto* s = selected(); s != nullptr && !s->locked) {
            const int id = s->id;   // s dies during the delete
            proc.show.deleteScene(id);
        }
        table.deselectAllRows();
        table.updateContent();
    };

    name.setTextToShowWhenEmpty("Scene name", juce::Colours::grey);
    notes.setTextToShowWhenEmpty("Notes", juce::Colours::grey);
    notes.setMultiLine(true);
    notes.setReturnKeyStartsNewLine(true);
    name.onTextChange = [this] { edit([this](snap::Scene& s) { s.name = name.getText().toStdString(); }); };
    notes.onTextChange = [this] { edit([this](snap::Scene& s) { s.notes = notes.getText().toStdString(); }); };
    fade.setRange(0.0, 10.0, 0.1);
    fade.setTextValueSuffix(" s");
    fade.onValueChange = [this] { edit([this](snap::Scene& s) { s.fadeSeconds = fade.getValue(); }); };
    for (int i = 0; i < 6; ++i) {
        addAndMakeVisible(recall[i]);
        recall[i].setButtonText(recallKinds[i].label);
        recall[i].onClick = [this, i] {
            edit([this, i](snap::Scene& s) {
                if (recall[i].getToggleState()) s.exclude.kinds.erase(recallKinds[i].kind);
                else s.exclude.kinds.insert(recallKinds[i].kind);
            });
        };
    }
    addAndMakeVisible(fadeAll);
    fadeAll.onClick = [this] {
        const juce::ScopedLock sl(proc.lock);
        auto* picked = selected();
        if (picked == nullptr || proc.show.locked) return;
        const double seconds = picked->fadeSeconds;
        for (auto& s : proc.show.scenes) s.fadeSeconds = seconds;
        table.repaint();
    };
    store.onClick = [this] { storeNew(); };
    update.onClick = [this] {
        int id = 0;
        {
            const juce::ScopedLock sl(proc.lock);
            if (auto* s = selected()) id = s->id;
        }
        if (id != 0) proc.store(id);
    };
    preview.onClick = [this] { showPreview(); };
    leftOut.onClick = [this] {
        int id = 0;
        {
            const juce::ScopedLock sl(proc.lock);
            if (auto* s = selected()) id = s->id;
        }
        if (id != 0) openMatrix(id);
    };
    safes.onClick = [this] { openMatrix(0); };

    prev.onClick = [this] {
        const juce::ScopedLock sl(proc.lock);
        proc.fire(proc.show.position - 1);
    };
    go.onClick = [this] {
        const juce::ScopedLock sl(proc.lock);
        proc.go();
    };
    go.setColour(juce::TextButton::buttonColourId, colours::live);
    liveBox.setColour(juce::Label::backgroundColourId, colours::live);
    nextBox.setColour(juce::Label::backgroundColourId, colours::next);
    liveBox.setJustificationType(juce::Justification::centred);
    nextBox.setJustificationType(juce::Justification::centred);

    addAndMakeVisible(altButton);
    altButton.onClick = [this] { setAlt(true); };
    setResizable(true, true);
    setResizeLimits(1110, 580, 3000, 2000);
    setSize(1280, 628);
    bool wantAlt;
    {
        const juce::ScopedLock sl(proc.lock);
        wantAlt = proc.show.altView;
    }
    setAlt(wantAlt);
    timerCallback();
    startTimerHz(10);
}

// Closes child windows first.
Editor::~Editor() {
    proc.selectedScene = 0;
    alt.reset();
    matrix.reset();
    portsWindow.reset();
    table.setModel(nullptr);
    setLookAndFeel(nullptr);
}

// The classic view works on the cue list; the scene list view fills the window over it.
void Editor::setAlt(bool on) {
    matrix.reset();
    {
        const juce::ScopedLock sl(proc.lock);
        proc.show.altView = on;
        if (!on) proc.show.setUseCues(true);
    }
    if (on && alt == nullptr) {
        alt = std::make_unique<AltView>(proc, [this](int sceneId) { openMatrix(sceneId); },
                                        [this] { setAlt(false); });
        addAndMakeVisible(*alt);
        alt->setBounds(getLocalBounds());
    } else if (!on && alt != nullptr) {
        // The button that asked for this is inside the view, so let its click finish first.
        alt->setVisible(false);
        juce::MessageManager::callAsync([old = std::shared_ptr<AltView>(std::move(alt))] {});
        table.deselectAllRows();
        table.updateContent();
    }
}

// Cue list left, selected scene right, transport below.
void Editor::resized() {
    if (alt != nullptr) alt->setBounds(getLocalBounds());
    auto area = getLocalBounds().reduced(12);

    auto top = area.removeFromTop(30);
    lockButton.setBounds(top.removeFromRight(96));
    top.removeFromRight(8);
    altButton.setBounds(top.removeFromRight(110));
    top.removeFromRight(8);
    if (scan.isVisible()) {
        scan.setBounds(top.removeFromRight(110));
        top.removeFromRight(8);
    }
    linkChoice.setBounds(top.removeFromRight(150));
    top.removeFromRight(8);
    if (portsButton.isVisible()) {
        portsButton.setBounds(top.removeFromRight(110));
        top.removeFromRight(12);
    }
    status.setBounds(top);
    area.removeFromTop(12);

    auto transport = area.removeFromBottom(76);
    prev.setBounds(transport.removeFromLeft(200));
    transport.removeFromLeft(10);
    liveBox.setBounds(transport.removeFromLeft(190));
    transport.removeFromLeft(10);
    nextBox.setBounds(transport.removeFromLeft(190));
    transport.removeFromLeft(10);
    go.setBounds(transport);
    area.removeFromBottom(12);

    auto left = area.removeFromLeft(area.getWidth() - 496);   // the list takes the extra width
    auto buttons = left.removeFromBottom(38).reduced(0, 5);
    erase.setBounds(buttons.removeFromRight(110));
    for (auto* b : { &addCue, &remove, &up, &down }) {
        b->setBounds(buttons.removeFromLeft(110));
        buttons.removeFromLeft(8);
    }
    table.setBounds(left);

    area.removeFromLeft(12);
    auto safeArea = area.removeFromBottom(124);
    safeGroup.setBounds(safeArea);
    safeArea.reduce(16, 14);
    safes.setBounds(safeArea.removeFromBottom(36));
    safeSummary.setBounds(safeArea.removeFromBottom(36).withTrimmedTop(6));

    area.removeFromBottom(10);
    sceneGroup.setBounds(area);
    auto inner = area.reduced(16, 12);
    inner.removeFromTop(8);
    name.setBounds(inner.removeFromTop(28));
    inner.removeFromTop(8);
    auto bottom = inner.removeFromBottom(28);
    leftOut.setBounds(bottom);
    inner.removeFromBottom(8);
    auto actions = inner.removeFromBottom(28);
    const int third = (actions.getWidth() - 16) / 3;
    store.setBounds(actions.removeFromLeft(third));
    actions.removeFromLeft(8);
    update.setBounds(actions.removeFromLeft(third));
    actions.removeFromLeft(8);
    preview.setBounds(actions);
    inner.removeFromBottom(8);
    auto ticks = inner.removeFromBottom(26);
    recallLabel.setBounds(ticks.removeFromLeft(54));
    for (auto& r : recall) r.setBounds(ticks.removeFromLeft(64));
    inner.removeFromBottom(8);
    auto fadeRow = inner.removeFromBottom(26);
    fadeLabel.setBounds(fadeRow.removeFromLeft(50));
    fadeAll.setBounds(fadeRow.removeFromRight(100));
    fadeRow.removeFromRight(8);
    fade.setBounds(fadeRow);
    inner.removeFromBottom(8);
    notes.setBounds(inner);
}

// Background.
void Editor::paint(juce::Graphics& g) {
    g.fillAll(getLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId));
}

// Selects a row from outside.
void Editor::selectCue(int row) {
    table.updateContent();
    table.selectRow(row);
    timerCallback();
}

// One row per cue.
int Editor::getNumRows() {
    const juce::ScopedLock sl(proc.lock);
    return (int) proc.show.cues.size();
}

// Live, Next and selected rows.
void Editor::paintRowBackground(juce::Graphics& g, int row, int w, int h, bool isSelected) {
    const juce::ScopedLock sl(proc.lock);
    if (row == proc.show.position) g.fillAll(colours::live);
    else if (row == proc.show.nextCue()) g.fillAll(colours::next);
    else if (row % 2) g.fillAll(juce::Colours::white.withAlpha(0.03f));
    if (isSelected) {
        g.setColour(juce::Colours::white.withAlpha(0.8f));
        g.drawRect(0, 0, w, h, 1);
    }
}

// One cell of the cue list.
void Editor::paintCell(juce::Graphics& g, int row, int column, int w, int h, bool) {
    const juce::ScopedLock sl(proc.lock);
    if (row < 0 || row >= (int) proc.show.cues.size()) return;
    const auto* s = proc.show.find(proc.show.cues[(size_t) row]);
    if (s == nullptr) return;
    juce::String text;
    if (column == CueColumn) text = juce::String(row + 1);
    else if (column == SceneColumn) text = utf8(s->name);
    else if (column == StateColumn)
        text = juce::String(row == proc.show.position ? "LIVE " : "")
             + (row == proc.show.nextCue() ? "NEXT" : "");
    else if (column == FadeColumn) text = juce::String(s->fadeSeconds, 1) + " s";
    else if (column == RecallColumn) text = recallText(*s, hasSends(proc.show.link));
    else text = utf8(s->notes).replaceCharacter('\n', ' ');
    g.setColour(juce::Colours::white);
    g.setFont(juce::Font(juce::FontOptions(14.0f, column == StateColumn ? juce::Font::bold : juce::Font::plain)));
    g.drawText(text, 8, 0, w - 10, h, juce::Justification::centredLeft);
}

// Tells the processor which scene Store means.
void Editor::selectedRowsChanged(int) {
    {
        const juce::ScopedLock sl(proc.lock);
        const auto* s = selected();
        proc.selectedScene = s != nullptr ? s->id : 0;
    }
    showScene();
}

// Picking a cue makes it what GO fires, including the live one.
void Editor::cellClicked(int row, int, const juce::MouseEvent&) {
    {
        const juce::ScopedLock sl(proc.lock);
        if (!proc.storing()) proc.show.cued = row;
    }
    timerCallback();
}

// Fires the cue.
void Editor::cellDoubleClicked(int row, int, const juce::MouseEvent&) {
    const juce::ScopedLock sl(proc.lock);
    if (!proc.show.locked) proc.fire(row);
}

// Fills the selected-scene panel.
void Editor::showScene() {
    const juce::ScopedLock sl(proc.lock);
    auto* s = selected();
    sceneGroup.setText(s ? "Selected scene (cue " + juce::String(table.getSelectedRow() + 1) + ")"
                         : juce::String("No scene selected"));
    // Leave whatever is being typed in alone.
    if (!name.hasKeyboardFocus(true)) name.setText(s ? utf8(s->name) : juce::String(), false);
    if (!notes.hasKeyboardFocus(true)) notes.setText(s ? utf8(s->notes) : juce::String(), false);
    if (!fade.isMouseButtonDown(true))
        fade.setValue(s ? s->fadeSeconds : 0.0, juce::dontSendNotification);
    for (int i = 0; i < 6; ++i)
        recall[i].setToggleState(s != nullptr && !s->exclude.kinds.count(recallKinds[i].kind)
                                     && (recallKinds[i].kind != snap::Kind::Send || hasSends(proc.show.link))
                                     && (recallKinds[i].kind != snap::Kind::InsertBypass || hasInserts(proc.show.link)),
                                 juce::dontSendNotification);
}

// Brings the view up to date.
void Editor::timerCallback() {
    if (alt != nullptr) return;      // it looks after itself
    int stored = -1;
    {
        const juce::ScopedLock sl(proc.lock);
        std::swap(stored, proc.storedCue);
    }
    if (stored >= 0) {
        table.updateContent();
        table.selectRow(stored);
    }
    {
        const juce::ScopedLock sl(proc.lock);
        const auto& show = proc.show;
        const bool locked = show.locked || proc.storing(), scanning = proc.scanning();
        if (proc.storing()) {
            matrix.reset();
            portsWindow.reset();
        }
        lockButton.setEnabled(!proc.storing());
        const bool busy = proc.link != nullptr && proc.link->sendsBusy();
        const bool ready = !proc.engine.live.empty() && !scanning && !busy
                           && (proc.link == nullptr || proc.link->status().empty());
        const bool have = selected() != nullptr;

        juce::String text = "Connected, " + juce::String((int) show.strips.size()) + " channels";
        if (!proc.connected) text = "Not connected";
        else if (proc.engine.live.empty()) text = "Waiting for mixer data";
        if (scanning) text = "Scanning channel types...";
        if (busy) text = proc.storing() ? "Storing: reading the mixer..." : "Sending to the mixer...";
        else if (proc.link != nullptr && proc.link->sendsNotFound())
            text << ", no sends found";
        // Say so when the next scene has channels the mixer is not showing.
        if (const int next = show.nextCue(); next >= 0 && next < (int) show.cues.size())
            if (const auto* s = show.find(show.cues[(size_t) next]))
                if (const int n = (int) hiddenFrom(*s, show.strips).size(); n > 0)
                    text << " (next scene: " << n << " not found)";
        if (proc.link != nullptr && !proc.link->status().empty()) text = utf8(proc.link->status());
        status.setText(text, juce::dontSendNotification);

        lockButton.setToggleState(locked, juce::dontSendNotification);
        int item = 1;
        for (int n = 0; n < (int) oscPlugins().size(); ++n)
            if (oscPlugins()[(size_t) n].id == show.link) item = n + 2;
        linkChoice.setSelectedId(item, juce::dontSendNotification);

        name.setReadOnly(locked || !have);
        notes.setReadOnly(locked || !have);
        linkChoice.setEnabled(!locked);
        portsButton.setEnabled(!locked && show.link == "mcu");
        scan.setEnabled(!locked && proc.connected && !scanning && proc.link->canScan());
        go.setEnabled(!proc.storing());
        prev.setEnabled(!proc.storing());
        for (auto* b : { &remove, &up, &down, &erase, &leftOut }) b->setEnabled(!locked && have);
        addCue.setEnabled(!locked && !show.scenes.empty());
        store.setEnabled(!locked && ready);
        update.setEnabled(!locked && ready && have);
        preview.setEnabled(ready && have && !proc.storing());
        safes.setEnabled(!locked);
        fade.setEnabled(!locked && have);
        fadeAll.setEnabled(!locked && have);
        for (int i = 0; i < 6; ++i)
            recall[i].setEnabled(!locked && have
                                 && (recallKinds[i].kind != snap::Kind::Send || hasSends(show.link))
                                 && (recallKinds[i].kind != snap::Kind::InsertBypass || hasInserts(show.link)));

        const auto filter = show.safes.followed(show.strips);
        int controls = 0, channels = 0;
        for (auto& entry : show.strips) {
            int here = 0;
            for (auto& c : matrixColumns(proc))
                here += filter.matches({ entry.first, c.kind, c.index });
            controls += here;
            channels += here > 0;
        }
        safeSummary.setText(juce::String(controls) + " controls safed on " + juce::String(channels) + " channels",
                            juce::dontSendNotification);

        auto cueName = [&](int cue) -> juce::String {
            if (cue < 0 || cue >= (int) show.cues.size()) return "-";
            const auto* s = show.find(show.cues[(size_t) cue]);
            return s ? juce::String(cue + 1) + "  " + utf8(s->name) : juce::String("-");
        };
        liveBox.setText("LIVE\n" + cueName(show.position), juce::dontSendNotification);
        nextBox.setText("NEXT\n" + cueName(show.nextCue()), juce::dontSendNotification);
    }
    showScene();
    table.updateContent();
    table.repaint();
}

// The selected cue's scene, or null.
snap::Scene* Editor::selected() {
    const int r = table.getSelectedRow();
    if (r < 0 || r >= (int) proc.show.cues.size()) return nullptr;
    for (auto& s : proc.show.scenes)
        if (s.id == proc.show.cues[(size_t) r]) return &s;
    return nullptr;
}

// Changes the selected scene unless it or the show is locked.
void Editor::edit(const std::function<void(snap::Scene&)>& fn) {
    const juce::ScopedLock sl(proc.lock);
    if (proc.show.locked) return;
    if (auto* s = selected(); s != nullptr && !s->locked) fn(*s);
}

void Editor::storeNew() { proc.store(0); }

// Move up and Move down.
void Editor::move(int delta) {
    const juce::ScopedLock sl(proc.lock);
    const int row = table.getSelectedRow();
    if (proc.show.moveCue(row, delta)) table.selectRow(row + delta);
}

// Scenes to add to the cue list.
void Editor::showAddCueMenu() {
    juce::PopupMenu menu;
    const juce::ScopedLock sl(proc.lock);
    for (auto& s : proc.show.scenes) {
        const int id = s.id;
        menu.addItem(utf8(s.name), [safeThis = juce::Component::SafePointer<Editor>(this), id] {
            if (safeThis == nullptr) return;
            const juce::ScopedLock inner(safeThis->proc.lock);
            if (!safeThis->proc.show.locked) safeThis->proc.show.addCue(id);
        });
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(addCue));
}

// What firing the selected scene would move.
void Editor::showPreview() {
    juce::String text;
    {
        const juce::ScopedLock sl(proc.lock);
        auto* s = selected();
        if (s == nullptr) return;
        const auto list = proc.engine.changes(*s, proc.show.safes, proc.show.strips);
        for (auto& c : list) {
            auto found = proc.show.strips.find(c.id.strip);
            text << (found != proc.show.strips.end() ? utf8(found->second)
                                                     : "Channel " + juce::String(c.id.strip + 1))
                 << "   ";
            for (auto& k : recallKinds)
                if (k.kind == c.id.kind) text << k.label;
            if (c.id.kind == snap::Kind::Send) text << " " << sendName(proc.show.link, c.id.index);
            if (c.id.kind == snap::Kind::InsertBypass) text << " " << pluginName(proc.show.plugins, c.id.index);
            if (c.id.kind == snap::Kind::SendOn)
                text << "Send " << sendName(proc.show.link, c.id.index) << " on/off";
            text << "   " << (c.known ? valueText(c.id, c.from) : juce::String("?"))
                 << " -> " << valueText(c.id, c.to) << "\n";
        }
        if (list.empty()) text = "Nothing would change.";
        if (const auto hidden = hiddenFrom(*s, proc.show.strips); !hidden.isEmpty())
            text = "Not found in the mixer, so left alone (renamed or removed?):\n  "
                 + hidden.joinIntoString(", ") + "\n\n" + text;
    }
    auto view = std::make_unique<juce::TextEditor>();
    view->setMultiLine(true);
    view->setReadOnly(true);
    view->setText(text, false);
    view->setSize(420, 300);
    juce::CallOutBox::launchAsynchronously(std::move(view),
                                           getLocalArea(&preview, preview.getLocalBounds()), this);
}

// The MIDI ports window.
void Editor::openPorts() {
    portsWindow = std::make_unique<PortsWindow>(proc,
        [safeThis = juce::Component::SafePointer<Editor>(this)] {
            if (safeThis != nullptr) safeThis->portsWindow.reset();
        });
}

// Global safes (0) or a scene's recall filter.
void Editor::openMatrix(int sceneId) {
    matrix = std::make_unique<SafeWindow>(proc, sceneId,
        [safeThis = juce::Component::SafePointer<Editor>(this)] {
            if (safeThis != nullptr) safeThis->matrix.reset();
        });
}
