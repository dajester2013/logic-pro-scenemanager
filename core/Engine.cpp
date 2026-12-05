#include "Engine.h"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <set>

namespace snap {
namespace {

// Allows for the mixer rounding a fader value more coarsely than we sent it.
constexpr double kEcho = 1.0 / 500.0;

// Pan only has 128 positions.
double echoTolerance(Kind k) { return k == Kind::Pan ? 1.0 / 127.0 : kEcho; }

std::string describe(const ParamId& id) {
    return "strip " + std::to_string(id.strip) + " kind " + std::to_string((int) id.kind)
         + " index " + std::to_string(id.index);
}

bool silences(Kind k, double v) {
    if (k == Kind::Mute) return v >= 0.5;
    if (k == Kind::InstrumentOn || k == Kind::SendOn) return v < 0.5;
    return false;
}

} // namespace

Engine::Engine(Send s) : send(std::move(s)) {}

std::vector<Engine::Change> Engine::changes(const Scene& scene, const Filter& safes,
                                            const std::map<int, std::string>& current,
                                           bool unchangedToo) const {
    std::vector<Change> out;
    const Filter safeNow = safes.followed(current), excludeNow = scene.exclude.followed(current);
    auto add = [&](const ParamId& id, double target) {
        if (safeNow.matches(id) || excludeNow.matches(id)) return;
        auto it = live.find(id);
        const bool known = it != live.end();
        if (known && it->second == target && !unchangedToo) return;
        out.push_back({ id, known, known ? it->second : 0.0, target });
    };

    std::set<ParamId> stored;            // in current positions
    bool anySend = false;
    for (auto& [was, target] : scene.values) {
        const int strip = follow(was.strip, scene.names, current);
        anySend = anySend || was.kind == Kind::Send;
        if (strip < 0) continue;
        ParamId id = was;
        id.strip = strip;
        stored.insert(id);
        add(id, target);
    }

    // A send added since the scene was stored is turned off, on channels the scene knew.
    // Without any sends to go by, they were probably never read.
    if (scene.sendsKnown || anySend) {
        std::set<int> channels;
        for (auto& entry : scene.names)
            if (const int strip = follow(entry.first, scene.names, current); strip >= 0)
                channels.insert(strip);
        for (auto& [id, value] : live) {
            // Switched off where the mixer can do that, otherwise turned right down.
            if ((id.kind != Kind::Send && id.kind != Kind::SendOn) || !channels.count(id.strip)) continue;
            if (stored.count({ id.strip, Kind::Send, id.index })) continue;
            if (id.kind == Kind::SendOn || !live.count({ id.strip, Kind::SendOn, id.index }))
                add(id, 0.0);
        }
    }
    return out;
}

void Engine::recall(const Scene& scene, const Filter& safes,
                    const std::map<int, std::string>& current) {
    // A new recall replaces any running fade, starting from where it got to.
    note("recall \"" + scene.name + "\" over " + std::to_string(scene.fadeSeconds) + " s, replacing "
         + std::to_string(fades.size()) + " running fades");
    fades.clear();
    elapsed = 0;
    duration = std::max(0.0, scene.fadeSeconds);
    jumping = duration <= 0;
    for (auto& [id, known, from, target] : changes(scene, safes, current, resendAll)) {
        note("  " + describe(id) + ": " + (known ? std::to_string(from) : std::string("?"))
             + " -> " + std::to_string(target));
        if (duration > 0 && known && isContinuous(id.kind) && from != target)
            fades[id] = { from, target };
        // Unmute/activate happens at the start so a fade-in is audible;
        // mute/deactivate waits until the fade has finished.
        else if (duration > 0 && !isContinuous(id.kind) && silences(id.kind, target) && !(known && from == target))
            fades[id] = { target, target };
        else
            set(id, target);
    }
    if (fades.empty()) duration = 0;
}

void Engine::tick(double seconds) {
    if (fades.empty()) return;
    elapsed += seconds;
    const double t = std::min(1.0, elapsed / duration);
    for (auto& [id, f] : fades) {
        if (isContinuous(id.kind)) set(id, f.from + (f.to - f.from) * t);
        else if (t >= 1.0) set(id, f.to);
    }
    if (t >= 1.0) {
        note("fade finished, " + std::to_string(fades.size()) + " controls");
        fades.clear();
    }
}

void Engine::touched(const ParamId& id, double value) {
    // Ignore our own value coming back.
    const double tolerance = echoTolerance(id.kind);
    auto it = live.find(id);
    if (it != live.end() && std::abs(it->second - value) <= tolerance) return;
    // A late echo of an earlier fade step lies between the start and where we are now.
    auto fade = fades.find(id);
    if (fade != fades.end() && isContinuous(id.kind) && it != live.end()) {
        if (value >= std::min(fade->second.from, it->second) - tolerance &&
            value <= std::max(fade->second.from, it->second) + tolerance)
            return;
    }
    if (fade != fades.end())
        note("DROPPED by report: " + describe(id) + " reported " + std::to_string(value)
             + ", sent " + (it != live.end() ? std::to_string(it->second) : std::string("?"))
             + ", fading " + std::to_string(fade->second.from) + " -> " + std::to_string(fade->second.to)
             + " at " + std::to_string(elapsed) + " s");
    fades.erase(id);
    live[id] = value;
}

bool Engine::fading() const { return !fades.empty(); }

void Engine::stop() { fades.clear(); }

void Engine::forget(int strip) {
    for (auto it = fades.begin(); it != fades.end();) {
        if (it->first.strip != strip) { ++it; continue; }
        note("DROPPED by name change: " + describe(it->first));
        it = fades.erase(it);
    }
    for (auto it = live.begin(); it != live.end();)
        it = it->first.strip == strip ? live.erase(it) : std::next(it);
}

bool Engine::go(Show& show) { return fire(show, show.nextCue()); }

bool Engine::previous(Show& show) { return fire(show, show.position - 1); }

bool Engine::fire(Show& show, int cue) {
    if (cue < 0 || cue >= (int) show.cues.size()) return false;
    const Scene* s = show.find(show.cues[cue]);
    if (!s) return false;
    show.position = cue;
    show.cued = -1;
    recall(*s, show.safes, show.strips);
    return true;
}

void Engine::set(const ParamId& id, double value) {
    live[id] = value;
    send(id, value);
}

} // namespace snap
