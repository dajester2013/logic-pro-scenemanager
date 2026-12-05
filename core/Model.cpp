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

bool Filter::matches(const ParamId& p) const {
    // A send's on/off goes with the send: safing one safes the other.
    if (p.kind == Kind::SendOn) return matches({ p.strip, Kind::Send, p.index });
    return strips.count(p.strip) || kinds.count(p.kind) || params.count(p);
}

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

std::string Show::port(const std::string& key) const {
    if (auto it = ports.find(key); it != ports.end()) return it->second;
    if (key == "control") return "Snapshots Control";
    const auto dot = key.find('.');
    return "Snapshots " + key.substr(0, dot) + (key.substr(dot + 1) == "send" ? " to DAW" : " from DAW");
}

const Scene* Show::find(int id) const {
    for (auto& s : scenes)
        if (s.id == id) return &s;
    return nullptr;
}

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

void Show::capture(Scene& scene, const Values& live) const {
    scene.values = live;
    scene.names = strips;
    scene.sendsKnown = false;            // for whoever read the sends to say
}

void Show::store(int id, const std::string& name, const Values& live) {
    for (auto& s : scenes)
        if (s.id == id) { s.name = name; capture(s, live); return; }
    Scene s;
    s.id = id;
    s.name = name;
    capture(s, live);
    scenes.push_back(s);
}

bool Show::addCue(int sceneId) {
    if (!find(sceneId)) return false;
    cues.push_back(sceneId);
    return true;
}

void Show::removeCue(int cue) {
    if (cue < 0 || cue >= (int) cues.size()) return;
    cues.erase(cues.begin() + cue);
    cued = -1;
    // Removing the current cue steps back, so GO fires the one that followed it.
    if (cue <= position) --position;
}

bool Show::moveCue(int cue, int delta) {
    const int other = cue + delta, n = (int) cues.size();
    if (cue < 0 || cue >= n || other < 0 || other >= n) return false;
    std::swap(cues[cue], cues[other]);
    cued = -1;
    if (position == cue) position = other;
    else if (position == other) position = cue;
    return true;
}

void Show::deleteScene(int sceneId) {
    for (int i = (int) cues.size() - 1; i >= 0; --i)
        if (cues[i] == sceneId) removeCue(i);
    for (auto it = scenes.begin(); it != scenes.end(); ++it)
        if (it->id == sceneId) { scenes.erase(it); break; }
}

} // namespace snap
