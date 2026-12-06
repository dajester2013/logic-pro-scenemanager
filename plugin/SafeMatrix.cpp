// The safe and recall filter matrix.
#include "SafeMatrix.h"

// See SafeMatrix.h.
juce::String pluginName(const snap::Names& plugins, int id) {
    const auto found = plugins.find(id);
    if (found == plugins.end()) return "Plug-in";
    int nth = 1;
    for (auto& [other, name] : plugins) nth += other < id && name == found->second;
    return utf8(found->second) + (nth > 1 ? " " + juce::String(nth) : juce::String());
}

// See SafeMatrix.h.
std::vector<snap::Control> matrixColumns(const Processor& proc) {
    using snap::Kind;
    std::vector<snap::Control> columns{ { Kind::Level, 0 }, { Kind::Pan, 0 } };
    if (proc.show.link == "ax") {          // only the buses in use
        std::set<int> buses;
        auto look = [&](const snap::Values& values) {
            for (auto& entry : values)
                if (entry.first.kind == Kind::Send) buses.insert(entry.first.index);
        };
        look(proc.engine.live);
        for (auto& s : proc.show.scenes) look(s.values);
        for (int i : buses) columns.push_back({ Kind::Send, i });
    } else if (hasSends(proc.show.link))
        for (int i = 0, n = proc.show.sendCount(proc.engine.live); i < n; ++i)
            columns.push_back({ Kind::Send, i });
    columns.push_back({ Kind::Mute, 0 });
    columns.push_back({ Kind::Solo, 0 });
    if (proc.show.link == "ax")
        for (auto k : { Kind::RecordArm, Kind::InputMonitor }) columns.push_back({ k, 0 });
    std::set<int> inserts;                      // a column per plug-in in use
    auto find = [&](const snap::Values& values) {
        for (auto& entry : values)
            if (entry.first.kind == Kind::InsertBypass) inserts.insert(entry.first.index);
    };
    find(proc.engine.live);
    for (auto& s : proc.show.scenes) find(s.values);
    for (int i : inserts) columns.push_back({ Kind::InsertBypass, i });
    return columns;
}

namespace {

constexpr int kRow = 28, kName = 140, kType = 90, kLeft = kName + kType, kCol = 84;

// A column's heading.
juce::String columnName(const snap::Control& c, const snap::Show& show) {
    const auto& link = show.link;
    if (c.kind == snap::Kind::InsertBypass) return pluginName(show.plugins, c.index);
    if (c.kind == snap::Kind::Level) return "Level";
    if (c.kind == snap::Kind::Pan) return "Pan";
    if (c.kind == snap::Kind::Send)
        return link == "ax" ? sendName(link, c.index) : "Send " + sendName(link, c.index);
    if (c.kind == snap::Kind::RecordArm) return "Record";
    if (c.kind == snap::Kind::InputMonitor) return "Monitor";
    return c.kind == snap::Kind::Mute ? "Mute" : "Solo";
}

// What the grid and its heading both need. Read under proc.lock.
struct State {
    Processor& proc;
    int sceneId;
    juce::String typeShown;   // empty: all types

    snap::Filter* filter() const {
        if (sceneId == 0) return &proc.show.safes;
        for (auto& s : proc.show.scenes)
            if (s.id == sceneId) return &s.exclude;
        return nullptr;
    }
    juce::String typeOf(const std::string& name) const {
        auto it = proc.show.types.find(name);
        return it == proc.show.types.end() ? juce::String() : utf8(it->second);
    }
    std::vector<int> allStrips() const {
        std::vector<int> out;
        for (auto& entry : proc.show.strips) out.push_back(entry.first);
        return out;
    }
    std::vector<int> rows() const {
        std::vector<int> out;
        for (auto& [id, name] : proc.show.strips)
            if (typeShown.isEmpty() || typeOf(name) == typeShown) out.push_back(id);
        return out;
    }
    snap::Filter shown() const {
        auto* f = filter();
        return f != nullptr ? f->followed(proc.show.strips) : snap::Filter{};
    }
    // Edit in current positions, then record the names the entries refer to.
    void edit(const std::function<void(snap::Filter&)>& fn) {
        const juce::ScopedLock sl(proc.lock);
        auto* f = filter();
        if (f == nullptr || proc.show.locked) return;
        *f = f->followed(proc.show.strips);
        fn(*f);
        f->remember(proc.show.strips);
    }
};

// One tick box.
void drawBox(juce::Graphics& g, juce::Rectangle<float> box, bool on, juce::Colour outline) {
    if (on) {
        g.setColour(colours::safe);
        g.fillRoundedRectangle(box, 4.0f);
        juce::Path tick;
        tick.startNewSubPath(box.getX() + 5, box.getCentreY());
        tick.lineTo(box.getX() + 8.5f, box.getCentreY() + 4);
        tick.lineTo(box.getRight() - 4.5f, box.getCentreY() - 4.5f);
        g.setColour(juce::Colours::white);
        g.strokePath(tick, juce::PathStrokeType(2.4f));
    } else {
        g.setColour(outline);
        g.drawRoundedRectangle(box, 4.0f, 1.0f);
    }
}

// True if every column of the channel is ticked.
bool wholeRow(const snap::Filter& f, int strip, const std::vector<snap::Control>& columns) {
    for (auto& c : columns)
        if (!f.matches({ strip, c.kind, c.index })) return false;
    return true;
}

// The cells. One component, so dragging across it can paint.
class Grid : public juce::Component {
public:
    explicit Grid(State& s) : state(s) {}

    void paint(juce::Graphics& g) override {
        const juce::ScopedLock sl(state.proc.lock);
        const auto rows = state.rows();
        const auto columns = matrixColumns(state.proc);
        const auto filter = state.shown();
        const auto outline = getLookAndFeel().findColour(juce::ToggleButton::tickDisabledColourId);
        const auto clip = g.getClipBounds();
        for (int r = clip.getY() / kRow; r < (int) rows.size() && r * kRow < clip.getBottom(); ++r) {
            const int strip = rows[(size_t) r], y = r * kRow;
            if (r % 2) {
                g.setColour(juce::Colours::white.withAlpha(0.03f));
                g.fillRect(0, y, getWidth(), kRow);
            }
            const auto& name = state.proc.show.strips[strip];
            g.setColour(juce::Colours::white);
            g.drawText(utf8(name), 10, y, kName - 12, kRow, juce::Justification::centredLeft);
            g.setColour(juce::Colours::white.withAlpha(0.65f));
            g.drawText(state.typeOf(name), kName, y, kType - 4, kRow, juce::Justification::centredLeft);
            for (int c = 0; c <= (int) columns.size(); ++c) {
                const bool on = c == (int) columns.size()
                    ? wholeRow(filter, strip, columns)
                    : filter.matches({ strip, columns[(size_t) c].kind, columns[(size_t) c].index });
                drawBox(g, juce::Rectangle<int>(kLeft + c * kCol + kCol / 2 - 10, y + 4, 20, 20).toFloat(),
                        on, outline);
            }
        }
    }

    void mouseDown(const juce::MouseEvent& e) override {
        painting = false;
        const juce::ScopedLock sl(state.proc.lock);
        const auto rows = state.rows();
        const auto columns = matrixColumns(state.proc);
        const int r = e.y / kRow;
        if (r < 0 || r >= (int) rows.size()) return;
        const int strip = rows[(size_t) r];
        const int c = e.x >= kLeft ? (e.x - kLeft) / kCol : -1;
        const auto filter = state.shown();
        if (c < 0 || c == (int) columns.size()) {   // channel name or ALL
            const bool on = !wholeRow(filter, strip, columns);
            const auto all = state.allStrips();
            state.edit([&](snap::Filter& f) { f.setStrip(strip, on, all, columns); });
        } else if (c < (int) columns.size()) {
            painting = true;
            paintOn = !filter.matches({ strip, columns[(size_t) c].kind, columns[(size_t) c].index });
            paintAt(e.getPosition());
        }
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override {
        if (painting) paintAt(e.getPosition());
    }

private:
    void paintAt(juce::Point<int> at) {
        const juce::ScopedLock sl(state.proc.lock);
        const auto rows = state.rows();
        const auto columns = matrixColumns(state.proc);
        const int r = at.y / kRow, c = (at.x - kLeft) / kCol;
        if (at.y < 0 || at.x < kLeft || r >= (int) rows.size() || c >= (int) columns.size()) return;
        const snap::ParamId id{ rows[(size_t) r], columns[(size_t) c].kind, columns[(size_t) c].index };
        const auto all = state.allStrips();
        state.edit([&](snap::Filter& f) { f.setCell(id, paintOn, all, columns); });
        repaint();
    }

    State& state;
    bool painting = false, paintOn = false;
};

// Column names; clicking one sets it for every channel shown.
class Heading : public juce::Component {
public:
    explicit Heading(State& s) : state(s) {}

    int scroll = 0;                      // how far the grid is scrolled sideways

    void paint(juce::Graphics& g) override {
        const juce::ScopedLock sl(state.proc.lock);
        const auto columns = matrixColumns(state.proc);
        g.fillAll(juce::Colour(0xff181f22));
        g.setOrigin(-scroll, 0);
        g.setColour(juce::Colours::white);
        g.setFont(juce::Font(juce::FontOptions(14.0f, juce::Font::bold)));
        g.drawText("Channel", 10, 0, kName, getHeight(), juce::Justification::centredLeft);
        g.drawText("Type", kName, 0, kType, getHeight(), juce::Justification::centredLeft);
        for (int c = 0; c <= (int) columns.size(); ++c)
            g.drawText(c == (int) columns.size() ? juce::String("All") : columnName(columns[(size_t) c], state.proc.show),
                       kLeft + c * kCol, 0, kCol, getHeight(), juce::Justification::centred);
    }

    void mouseDown(const juce::MouseEvent& e) override {
        const int x = e.x + scroll;
        if (x < kLeft) return;
        const juce::ScopedLock sl(state.proc.lock);
        const auto columns = matrixColumns(state.proc);
        const int clicked = (x - kLeft) / kCol;
        if (clicked > (int) columns.size()) return;
        const auto rows = state.rows();
        const auto all = state.allStrips();
        const auto filter = state.shown();
        const std::vector<snap::Control> targets = clicked == (int) columns.size()
            ? columns : std::vector<snap::Control>{ columns[(size_t) clicked] };
        bool on = false;
        for (int strip : rows)
            for (auto& c : targets) on = on || !filter.matches({ strip, c.kind, c.index });
        state.edit([&](snap::Filter& f) {
            for (auto& c : targets) {
                if (state.typeShown.isEmpty()) f.setColumn(c, on, all, columns);
                else
                    for (int strip : rows) f.setCell({ strip, c.kind, c.index }, on, all, columns);
            }
        });
        getParentComponent()->repaint();
    }

private:
    State& state;
};

struct ScrollingView : juce::Viewport {
    std::function<void(int x)> moved;
    void visibleAreaChanged(const juce::Rectangle<int>& area) override {
        if (moved) moved(area.getX());
    }
};

class Panel : public juce::Component, private juce::Timer {
public:
    Panel(Processor& p, int sceneId, std::function<void()> done)
        : state{ p, sceneId, {} }, heading(state), grid(state) {
        for (auto* c : std::initializer_list<juce::Component*>{ &heading, &viewport, &clear, &finish, &summary })
            addAndMakeVisible(c);
        addChildComponent(tempo);
        {
            const juce::ScopedLock sl(p.lock);
            tempo.setVisible(p.show.link == "ax");      // only Logic's link knows the tempo
        }
        // The tempo is on no channel, so it has no cell in the grid.
        tempo.onClick = [this] {
            const bool on = tempo.getToggleState();
            state.edit([on](snap::Filter& f) {
                if (on) f.kinds.insert(snap::Kind::Tempo);
                else f.kinds.erase(snap::Kind::Tempo);
            });
        };
        viewport.setViewedComponent(&grid, false);
        viewport.setScrollBarsShown(true, true);
        viewport.moved = [this](int x) {
            heading.scroll = x;
            heading.repaint();
        };
        clear.onClick = [this] {
            state.edit([](snap::Filter& f) { f = {}; });
            repaint();
        };
        finish.onClick = std::move(done);
        setSize(940, 620);
        timerCallback();
        startTimerHz(5);
    }

    void resized() override {
        auto area = getLocalBounds().reduced(12);
        auto top = area.removeFromTop(30);
        finish.setBounds(top.removeFromRight(100));
        top.removeFromRight(8);
        clear.setBounds(top.removeFromRight(100));
        int x = top.getX();
        for (auto* tab : tabs) {
            tab->setBounds(x, top.getY(), 75, 30);
            x += 76;
        }
        area.removeFromTop(10);
        auto foot = area.removeFromBottom(24);
        if (tempo.isVisible()) tempo.setBounds(foot.removeFromRight(100));
        summary.setBounds(foot);
        heading.setBounds(area.removeFromTop(32));
        viewport.setBounds(area);
        sizeGrid();
    }

private:
    void sizeGrid() {
        int rows = 0, columns = 0;
        {
            const juce::ScopedLock sl(state.proc.lock);
            rows = (int) state.rows().size();
            columns = (int) matrixColumns(state.proc).size() + 1;     // and "All"
        }
        grid.setSize(juce::jmax(viewport.getMaximumVisibleWidth(), kLeft + columns * kCol), rows * kRow);
    }

    // Tabs follow the channel types the last scan found.
    void timerCallback() override {
        juce::StringArray types{ "All" };
        int controls = 0;
        std::set<int> channels;
        bool locked = false;
        {
            const juce::ScopedLock sl(state.proc.lock);
            for (auto& [id, name] : state.proc.show.strips)
                if (auto t = state.typeOf(name); t.isNotEmpty()) types.addIfNotAlreadyThere(t);
            const auto filter = state.shown();
            for (int strip : state.allStrips())
                for (auto& c : matrixColumns(state.proc))
                    if (filter.matches({ strip, c.kind, c.index })) {
                        ++controls;
                        channels.insert(strip);
                    }
            locked = state.proc.show.locked;
            tempo.setToggleState(filter.matches(snap::kTempo), juce::dontSendNotification);
        }
        tempo.setEnabled(!locked);
        if (types != tabNames) {
            tabNames = types;
            tabs.clear();
            if (!types.contains(state.typeShown)) state.typeShown.clear();
            for (auto& type : types) {
                auto* tab = tabs.add(new juce::TextButton(type));
                addAndMakeVisible(tab);
                tab->setRadioGroupId(1);
                tab->setClickingTogglesState(true);
                const auto wanted = type == "All" ? juce::String() : type;
                tab->setToggleState(wanted == state.typeShown, juce::dontSendNotification);
                tab->onClick = [this, wanted] {
                    state.typeShown = wanted;
                    sizeGrid();
                    repaint();
                };
            }
            resized();
        }
        clear.setEnabled(!locked);
        summary.setText(juce::String(state.sceneId == 0 ? "Ticked = never recalled." : "Ticked = this scene leaves it alone.")
                            + (locked ? "  Show is locked." : "  Click or drag; click a channel or column heading for the whole line.")
                            + "     " + juce::String(controls) + " on " + juce::String((int) channels.size()) + " channels",
                        juce::dontSendNotification);
        sizeGrid();
        repaint();
    }

    State state;
    Heading heading;
    Grid grid;
    ScrollingView viewport;
    juce::OwnedArray<juce::TextButton> tabs;
    juce::StringArray tabNames;
    juce::TextButton clear{ "Clear all" }, finish{ "Done" };
    juce::Label summary;
    juce::ToggleButton tempo{ "Tempo" };
};

} // namespace

// Shows the matrix on top of the host's windows.
SafeWindow::SafeWindow(Processor& p, int sceneId, std::function<void()> onClose)
    : DocumentWindow(sceneId == 0 ? "Global Safes" : "Left out of this scene",
                     juce::LookAndFeel::getDefaultLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId),
                     juce::DocumentWindow::closeButton),
      close(std::move(onClose)) {
    // The panel is destroyed by closing, so Done must not close from inside its own click.
    setContentOwned(new Panel(p, sceneId, [this] { closeButtonPressed(); }), true);
    setResizable(true, false);
    setAlwaysOnTop(true);   // otherwise it can drop behind the host's windows
    centreWithSize(getWidth(), getHeight());
    setVisible(true);
}

// Closed after the click has finished.
void SafeWindow::closeButtonPressed() {
    setVisible(false);
    juce::MessageManager::callAsync(close);
}
