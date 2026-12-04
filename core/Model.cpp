#include "Model.h"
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
    return strips.count(p.strip) || kinds.count(p.kind) || params.count(p);
}

const Scene* Show::find(int id) const {
    for (auto& s : scenes)
        if (s.id == id) return &s;
    return nullptr;
}

void Show::capture(Scene& scene, const Values& live) const {
    scene.values = live;
    scene.names = strips;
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
    // Removing the current cue steps back, so GO fires the one that followed it.
    if (cue <= position) --position;
}

bool Show::moveCue(int cue, int delta) {
    const int other = cue + delta, n = (int) cues.size();
    if (cue < 0 || cue >= n || other < 0 || other >= n) return false;
    std::swap(cues[cue], cues[other]);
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
