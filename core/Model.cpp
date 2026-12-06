// The show model: scenes, the cue list and scene list, safes, and following renamed channels.
#include "Model.h"
#include <algorithm>
#include <iterator>
#include <tuple>
#include <utility>

namespace snap {

bool isContinuous(Kind k) { return k <= Kind::PluginParam; }

bool ParamId::operator<(const ParamId& o) const {
    return std::tie(strip, kind, index) < std::tie(o.strip, o.kind, o.index);
}

// See Model.h.
int follow(int id, const Names& recorded, const Names& current) {
    const auto was = recorded.find(id);
    if (was == recorded.end()) return id;
    const auto& name = was->second;

    int before = 0, now = 0, found = -1;
    for (auto& entry : recorded) before += entry.second == name;
    for (auto& entry : current)
        if (entry.second == name) { ++now; found = entry.first; }
    if (before == 1 && now == 1) return found;

    const auto here = current.find(id);
    return here != current.end() && here->second == name ? id : -1;
}

// See Model.h.
Names withoutMirrors(const Names& shown, int size) {
    std::map<int, Names> groups;         // group number -> slot within it -> name
    for (auto& [id, name] : shown) groups[id / size][id % size] = name;
    std::vector<Names> seen;
    Names out;
    for (auto& [group, names] : groups) {
        if (std::find(seen.begin(), seen.end(), names) != seen.end()) continue;
        seen.push_back(names);
        for (auto& [slot, name] : names) out[group * size + slot] = name;
    }
    return out;
}

// Moves every entry to where its channel is now.
Filter Filter::followed(const Names& current) const {
    auto moved = [&](int id) {
        const int to = follow(id, names, current);
        return to < 0 ? id : to;
    };
    Filter out;
    out.kinds = kinds;
    for (int id : strips) out.strips.insert(moved(id));
    for (auto p : params) { p.strip = moved(p.strip); out.params.insert(p); }
    for (auto& entry : names) out.names[moved(entry.first)] = entry.second;
    return out;
}

// Keeps the names for exactly the strips the filter mentions.
void Filter::remember(const Names& current) {
    Names kept;
    auto keep = [&](int id) {
        if (auto old = names.find(id); old != names.end()) kept[id] = old->second;
        else if (auto now = current.find(id); now != current.end()) kept[id] = now->second;
    };
    for (int id : strips) keep(id);
    for (auto& p : params) keep(p.strip);
    names = kept;
}

// Matched by whole channel, by whole kind, or by single control.
bool Filter::matches(const ParamId& p) const {
    // A send's on/off goes with the send: safing one safes the other.
    if (p.kind == Kind::SendOn) return matches({ p.strip, Kind::Send, p.index });
    return strips.count(p.strip) || kinds.count(p.kind) || params.count(p);
}

// Ticks or clears one control, first breaking up any wider entry that covers it.
void Filter::setCell(const ParamId& p, bool on, const std::vector<int>& allStrips,
                     const std::vector<Control>& columns) {
    if (on) {
        if (!matches(p)) params.insert(p);
        return;
    }
    if (strips.erase(p.strip))
        for (auto& c : columns) params.insert({ p.strip, c.kind, c.index });
    if (kinds.erase(p.kind))
        for (int s : allStrips)
            for (auto& c : columns)
                if (c.kind == p.kind) params.insert({ s, c.kind, c.index });
    params.erase(p);
}

// Ticks or clears a whole channel.
void Filter::setStrip(int strip, bool on, const std::vector<int>& allStrips,
                      const std::vector<Control>& columns) {
    if (on) {
        strips.insert(strip);
        for (auto it = params.begin(); it != params.end();)
            it = it->strip == strip ? params.erase(it) : std::next(it);
        return;
    }
    for (auto& c : columns) setCell({ strip, c.kind, c.index }, false, allStrips, columns);
    strips.erase(strip);
}

// Ticks or clears one control on every channel.
void Filter::setColumn(const Control& column, bool on, const std::vector<int>& allStrips,
                       const std::vector<Control>& columns) {
    // A kind entry would cover every send, so sends are set channel by channel.
    if (on && column.kind != Kind::Send) {
        kinds.insert(column.kind);
        for (auto it = params.begin(); it != params.end();)
            it = it->kind == column.kind ? params.erase(it) : std::next(it);
        return;
    }
    for (int s : allStrips) setCell({ s, column.kind, column.index }, on, allStrips, columns);
}

// The chosen MIDI port name, or the default one.
std::string Show::port(const std::string& key) const {
    if (auto it = ports.find(key); it != ports.end()) return it->second;
    if (key == "control") return "Snapshots Control";
    const auto dot = key.find('.');
    return "Snapshots " + key.substr(0, dot) + (key.substr(dot + 1) == "send" ? " to DAW" : " from DAW");
}

// The scene with this id, or null.
const Scene* Show::find(int id) const {
    for (auto& s : scenes)
        if (s.id == id) return &s;
    return nullptr;
}

// One more than the highest send number seen.
int Show::sendCount(const Values& live) const {
    int count = 0;
    auto look = [&](const Values& values) {
        for (auto& entry : values)
            if (entry.first.kind == Kind::Send) count = std::max(count, entry.first.index + 1);
    };
    look(live);
    for (auto& s : scenes) look(s.values);
    return count;
}

// Replaces a scene's values and channel names with the mixer's.
void Show::capture(Scene& scene, const Values& live) const {
    scene.values = live;
    scene.names = strips;
    scene.sendsKnown = false;            // for whoever read the sends to say
}

// Overwrites the scene with this id, or creates it.
void Show::store(int id, const std::string& name, const Values& live) {
    for (auto& s : scenes)
        if (s.id == id) { s.name = name; capture(s, live); return; }
    Scene s;
    s.id = id;
    s.name = name;
    capture(s, live);
    scenes.push_back(s);
}

// Appends a scene to the cue list.
bool Show::addCue(int sceneId) {
    if (!find(sceneId)) return false;
    cues.push_back(sceneId);
    return true;
}

namespace {

// Keeps the pointers on their items when the one at `index` goes.
void removed(Show& show, int index) {
    show.cued = -1;
    // Removing the current one steps back, so GO fires the one that followed it.
    if (index <= show.position) --show.position;
}

} // namespace

// Removes one entry from the cue list; the scene is kept.
void Show::removeCue(int cue) {
    if (cue < 0 || cue >= (int) cues.size()) return;
    cues.erase(cues.begin() + cue);
    if (useCues) removed(*this, cue);
}

// Swaps a cue with its neighbour (classic view).
bool Show::moveCue(int cue, int delta) {
    const int other = cue + delta, n = (int) cues.size();
    if (cue < 0 || cue >= n || other < 0 || other >= n) return false;
    std::swap(cues[cue], cues[other]);
    if (!useCues) return true;
    cued = -1;
    if (position == cue) position = other;
    else if (position == other) position = cue;
    return true;
}

// Removes a scene and every cue that uses it.
void Show::deleteScene(int sceneId) {
    for (int i = (int) cues.size() - 1; i >= 0; --i)
        if (cues[i] == sceneId) removeCue(i);
    for (int i = 0; i < (int) scenes.size(); ++i)
        if (scenes[i].id == sceneId) {
            scenes.erase(scenes.begin() + i);
            if (!useCues) removed(*this, i);
            break;
        }
    if (lastScene == sceneId) lastScene = 0;
}

// Scene ids in the order GO steps through.
std::vector<int> Show::playlist() const {
    if (useCues) return cues;
    std::vector<int> out;
    for (auto& s : scenes) out.push_back(s.id);
    return out;
}

// Switches between the cue list and all scenes.
void Show::setUseCues(bool on) {
    if (on == useCues) return;
    const auto before = playlist();
    auto idAt = [&](int i) { return i >= 0 && i < (int) before.size() ? before[i] : 0; };
    const int live = idAt(position), next = idAt(cued);
    useCues = on;
    const auto after = playlist();
    auto find = [&](int id) {
        for (int i = 0; i < (int) after.size(); ++i)
            if (after[i] == id) return i;
        return -1;
    };
    position = find(live);
    cued = find(next);
}

// Reorders the playlist, keeping the pointers on their items.
bool Show::moveItem(int from, int to) {
    const int n = (int) playlist().size();
    if (from < 0 || from >= n || to < 0 || to >= n || from == to) return false;
    auto move = [from, to](auto& list) {
        auto item = list[from];
        list.erase(list.begin() + from);
        list.insert(list.begin() + to, item);
    };
    if (useCues) move(cues);
    else move(scenes);
    for (int* p : { &position, &cued }) {
        if (*p == from) *p = to;
        else if (from < *p && *p <= to) --*p;
        else if (to <= *p && *p < from) ++*p;
    }
    return true;
}

// Moves Next up or down, stopping at the ends.
void Show::step(int delta) {
    const int n = (int) playlist().size();
    if (n > 0) cued = std::max(0, std::min(n - 1, nextCue() + delta));
}

// Copy and Paste in the scene list.
void Show::copyContent(int fromScene, int toScene) {
    const Scene* from = find(fromScene);
    if (from == nullptr || fromScene == toScene) return;
    const Scene copy = *from;
    for (auto& s : scenes)
        if (s.id == toScene && !s.locked) {
            s.values = copy.values;
            s.names = copy.names;
            s.exclude = copy.exclude;
            s.sendsKnown = copy.sendsKnown;
            s.tempo = copy.tempo;
        }
}

// Update scenes in the scene list.
void Show::update(const std::set<int>& sceneIds, const std::set<Kind>& kinds,
                  const std::set<int>& stripIds, const Values& live) {
    for (auto& s : scenes) {
        if (!sceneIds.count(s.id) || s.locked) continue;
        for (auto& [now, value] : live) {
            if (!kinds.count(now.kind) || !stripIds.count(now.strip) || !strips.count(now.strip)) continue;
            // Under the id the scene knows this channel by, if it has it.
            ParamId id = now;
            for (auto& entry : s.names)
                if (follow(entry.first, s.names, strips) == now.strip) id.strip = entry.first;
            s.values[id] = value;
            s.names[id.strip] = strips.at(now.strip);
        }
    }
}

} // namespace snap
