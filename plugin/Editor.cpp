#include "Editor.h"

namespace {

const char* kindName(snap::Kind k) {
    static const char* names[snap::kNumKinds] = { "Level", "Pan", "Send", "Plugin param",
                                                  "Mute", "Solo", "Insert bypass", "Instrument on" };
    return names[(int) k];
}

template <typename Set, typename T> void flip(Set& set, const T& item) {
    if (!set.erase(item)) set.insert(item);
}

} // namespace

Editor::Editor(Processor& p) : AudioProcessorEditor(p), proc(p) {
    for (auto* c : std::initializer_list<juce::Component*>{ &list, &store, &update, &addCue, &remove,
             &erase, &up, &down, &prev, &go, &safes, &scope, &scan, &name, &notes, &fade, &status, &linkChoice })
        addAndMakeVisible(c);
    list.setModel(this);
    name.setTextToShowWhenEmpty("Scene name", juce::Colours::grey);
    notes.setTextToShowWhenEmpty("Notes", juce::Colours::grey);
    notes.setMultiLine(true);
    notes.setReturnKeyStartsNewLine(true);
    fade.setRange(0.0, 30.0, 0.1);
    fade.setTextValueSuffix(" s fade");

    linkChoice.addItem("Mackie Control (64 channels)", 1);
    linkChoice.addItem("OSC (64 channels, experimental)", 2);
    linkChoice.onChange = [this] {
        const std::string kind = linkChoice.getSelectedId() == 2 ? "osc" : "mcu";
        bool changed = false;
        {
            const juce::ScopedLock sl(proc.lock);
            changed = proc.show.link != kind;
        }
        if (changed) proc.selectLink(kind);
    };
    store.onClick = [this] { storeNew(); };
    update.onClick = [this] {
        const juce::ScopedLock sl(proc.lock);
        // With no mixer data this would wipe the scene.
        if (auto* s = selected(); s != nullptr && !proc.engine.live.empty())
            proc.show.capture(*s, proc.engine.live);
    };
    addCue.onClick = [this] { showAddCueMenu(); };
    remove.onClick = [this] {
        const juce::ScopedLock sl(proc.lock);
        proc.show.removeCue(list.getSelectedRow());
        list.deselectAllRows();
        list.updateContent();
    };
    erase.onClick = [this] {
        const juce::ScopedLock sl(proc.lock);
        if (auto* s = selected()) {
            const int id = s->id;   // s dies during the delete
            proc.show.deleteScene(id);
        }
        list.deselectAllRows();
        list.updateContent();
    };
    up.onClick = [this] { move(-1); };
    down.onClick = [this] { move(1); };
    go.onClick = [this] {
        const juce::ScopedLock sl(proc.lock);
        if (!proc.scanning()) proc.engine.go(proc.show);
    };
    prev.onClick = [this] {
        const juce::ScopedLock sl(proc.lock);
        if (!proc.scanning()) proc.engine.previous(proc.show);
    };
    scan.onClick = [this] { proc.startScan(); };
    safes.onClick = [this] { showFilterMenu(0, safes); };
    scope.onClick = [this] {
        int id = 0;
        {
            const juce::ScopedLock sl(proc.lock);
            if (auto* s = selected()) id = s->id;
        }
        if (id != 0) showFilterMenu(id, scope);
    };

    name.onTextChange = [this] { edit([this](snap::Scene& s) { s.name = name.getText().toStdString(); }); };
    notes.onTextChange = [this] { edit([this](snap::Scene& s) { s.notes = notes.getText().toStdString(); }); };
    fade.onValueChange = [this] { edit([this](snap::Scene& s) { s.fadeSeconds = fade.getValue(); }); };
    setSize(760, 480);
    startTimerHz(10);
}

void Editor::resized() {
    auto area = getLocalBounds().reduced(10);
    status.setBounds(area.removeFromBottom(22));
    auto transport = area.removeFromBottom(50);
    prev.setBounds(transport.removeFromLeft(120).reduced(4));
    go.setBounds(transport.reduced(4));

    auto left = area.removeFromLeft(460);
    auto row2 = left.removeFromBottom(30);
    auto row1 = left.removeFromBottom(30);
    for (auto* b : { &store, &update, &erase, &addCue })
        b->setBounds(row1.removeFromLeft(115).reduced(2));
    for (auto* b : { &remove, &up, &down })
        b->setBounds(row2.removeFromLeft(115).reduced(2));
    list.setBounds(left);

    area.removeFromLeft(10);
    name.setBounds(area.removeFromTop(26));
    notes.setBounds(area.removeFromTop(120).withTrimmedTop(4));
    fade.setBounds(area.removeFromTop(32));
    scope.setBounds(area.removeFromTop(30).reduced(0, 2));
    safes.setBounds(area.removeFromTop(30).reduced(0, 2));
    area.removeFromTop(12);
    scan.setBounds(area.removeFromTop(30));
    linkChoice.setBounds(area.removeFromTop(30).withTrimmedTop(4));
}

void Editor::paint(juce::Graphics& g) {
    g.fillAll(getLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId));
}

int Editor::getNumRows() {
    const juce::ScopedLock sl(proc.lock);
    return (int) proc.show.cues.size();
}

void Editor::paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool isSelected) {
    const juce::ScopedLock sl(proc.lock);
    if (row < 0 || row >= (int) proc.show.cues.size()) return;
    if (row == proc.show.position) g.fillAll(juce::Colours::darkgreen);
    else if (isSelected) g.fillAll(juce::Colours::darkslateblue);
    if (auto* s = proc.show.find(proc.show.cues[row])) {
        g.setColour(juce::Colours::white);
        g.drawText(juce::String(row + 1) + "   " + juce::String::fromUTF8(s->name.c_str())
                       + "   (" + juce::String(s->fadeSeconds, 1) + " s)",
                   8, 0, w - 8, h, juce::Justification::centredLeft);
    }
}

void Editor::selectedRowsChanged(int) {
    const juce::ScopedLock sl(proc.lock);
    auto* s = selected();
    name.setText(s ? juce::String::fromUTF8(s->name.c_str()) : juce::String(), false);
    notes.setText(s ? juce::String::fromUTF8(s->notes.c_str()) : juce::String(), false);
    fade.setValue(s ? s->fadeSeconds : 0.0, juce::dontSendNotification);
}

void Editor::listBoxItemDoubleClicked(int row, const juce::MouseEvent&) {
    const juce::ScopedLock sl(proc.lock);
    if (!proc.scanning()) proc.engine.fire(proc.show, row);
}

void Editor::timerCallback() {
    {
        const juce::ScopedLock sl(proc.lock);
        juce::String text = juce::String((int) proc.show.strips.size()) + " channels";
        if (!proc.connected) text = "Not connected: another instance is connected, or the ports could not be opened";
        else if (proc.engine.live.empty()) text = "Ports open, no mixer data yet: nothing to store";
        if (proc.scanning()) text = "Scanning channel types...";
        status.setText(text, juce::dontSendNotification);
        const bool ready = !proc.engine.live.empty() && !proc.scanning();
        store.setEnabled(ready);
        update.setEnabled(ready);
        scan.setEnabled(proc.connected && !proc.scanning() && proc.link->canScan());
        linkChoice.setSelectedId(proc.show.link == "osc" ? 2 : 1, juce::dontSendNotification);
    }
    list.updateContent();
    list.repaint();
}

snap::Scene* Editor::selected() {
    const int r = list.getSelectedRow();
    if (r < 0 || r >= (int) proc.show.cues.size()) return nullptr;
    for (auto& s : proc.show.scenes)
        if (s.id == proc.show.cues[r]) return &s;
    return nullptr;
}

void Editor::edit(const std::function<void(snap::Scene&)>& fn) {
    const juce::ScopedLock sl(proc.lock);
    if (auto* s = selected()) fn(*s);
}

void Editor::storeNew() {
    const juce::ScopedLock sl(proc.lock);
    if (proc.engine.live.empty()) return;
    int id = 1;
    for (auto& s : proc.show.scenes) id = juce::jmax(id, s.id + 1);
    proc.show.store(id, "Scene " + std::to_string(id), proc.engine.live);
    proc.show.addCue(id);
    list.updateContent();
    list.selectRow((int) proc.show.cues.size() - 1);
}

void Editor::move(int delta) {
    const juce::ScopedLock sl(proc.lock);
    const int row = list.getSelectedRow();
    if (proc.show.moveCue(row, delta)) list.selectRow(row + delta);
}

void Editor::showAddCueMenu() {
    juce::PopupMenu menu;
    const juce::ScopedLock sl(proc.lock);
    for (auto& s : proc.show.scenes) {
        const int id = s.id;
        menu.addItem(juce::String::fromUTF8(s.name.c_str()),
                     [safeThis = juce::Component::SafePointer<Editor>(this), id] {
                         if (safeThis == nullptr) return;
                         const juce::ScopedLock inner(safeThis->proc.lock);
                         safeThis->proc.show.addCue(id);
                     });
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(addCue));
}

void Editor::toggle(int sceneId, const std::function<void(snap::Filter&)>& fn) {
    const juce::ScopedLock sl(proc.lock);
    // Edit in current positions, then record the names the entries refer to.
    auto apply = [&](snap::Filter& filter) {
        filter = filter.followed(proc.show.strips);
        fn(filter);
        filter.remember(proc.show.strips);
    };
    if (sceneId == 0) { apply(proc.show.safes); return; }
    for (auto& s : proc.show.scenes)
        if (s.id == sceneId) apply(s.exclude);
}

void Editor::showFilterMenu(int sceneId, juce::Component& target) {
    const juce::ScopedLock sl(proc.lock);
    const snap::Filter* source = &proc.show.safes;
    if (sceneId != 0) {
        auto* scene = proc.show.find(sceneId);
        if (scene == nullptr) return;
        source = &scene->exclude;
    }
    const snap::Filter shown = source->followed(proc.show.strips);
    const snap::Filter* filter = &shown;
    const juce::Component::SafePointer<Editor> safeThis(this);
    auto item = [&](juce::PopupMenu& menu, const juce::String& label, bool ticked,
                    std::function<void(snap::Filter&)> change) {
        menu.addItem(label, true, ticked, [safeThis, sceneId, change] {
            if (safeThis != nullptr) safeThis->toggle(sceneId, change);
        });
    };

    juce::PopupMenu menu;
    menu.addSectionHeader(sceneId == 0 ? "Ticked = never recalled" : "Ticked = this scene leaves it alone");
    for (auto kind : { snap::Kind::Level, snap::Kind::Pan, snap::Kind::Send, snap::Kind::Mute, snap::Kind::Solo })
        item(menu, "All: " + juce::String(kindName(kind)), filter->kinds.count(kind) > 0,
             [kind](snap::Filter& f) { flip(f.kinds, kind); });

    // Whole channel types, as found by the last scan.
    std::map<std::string, std::vector<int>> byType;
    for (auto& [id, label] : proc.show.strips)
        if (auto found = proc.show.types.find(label); found != proc.show.types.end())
            byType[found->second].push_back(id);
    for (auto& entry : byType) {
        const auto ids = entry.second;
        bool all = true;
        for (int id : ids) all = all && filter->strips.count(id) > 0;
        item(menu, "Type: " + juce::String(entry.first), all, [ids, all](snap::Filter& f) {
            for (int id : ids) {
                if (all) f.strips.erase(id);
                else f.strips.insert(id);
            }
        });
    }
    menu.addSeparator();

    for (auto& [id, label] : proc.show.strips) {
        const int strip = id;
        juce::PopupMenu sub;
        item(sub, "Whole channel", filter->strips.count(strip) > 0,
             [strip](snap::Filter& f) { flip(f.strips, strip); });
        sub.addSeparator();
        for (auto& [param, value] : proc.engine.live) {
            if (param.strip != strip) continue;
            const auto p = param;
            item(sub, juce::String(kindName(p.kind))
                          + (p.kind == snap::Kind::Send ? " " + juce::String(p.index + 1) : juce::String()),
                 filter->params.count(p) > 0, [p](snap::Filter& f) { flip(f.params, p); });
        }
        menu.addSubMenu(juce::String::fromUTF8(label.c_str()), sub);
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(target));
}
