// Scene recall: what would change, the crossfade, Undo, and the cue pointers.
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

// True if this value takes the channel out of the mix, which a fade leaves to its end.
bool silences(Kind k, double v) {
    if (k == Kind::Mute) return v >= 0.5;
    if (k == Kind::InstrumentOn || k == Kind::SendOn) return v < 0.5;
    return false;
}

} // namespace

Engine::Engine(Send s) : send(std::move(s)) {}

// Applies safes, recall scope and channel renames to give what a recall would move.
std::vector<Engine::Change> Engine::changes(const Scene& scene, const Filter& safes,
                                            const std::map<int, std::string>& current,
                                           bool unchangedToo) const {
    std::vector<Change> out;
    const Filter safeNow = safes.followed(current), excludeNow = scene.exclude.followed(current);
    auto add = [&](const ParamId& id, double target) {
        if (safeNow.matches(id) || excludeNow.matches(id)) return;
        auto it = live.find(id);
        const bool known = it != live.end();
        // A plug-in that has been taken off the channel cannot be switched.
        if (!known && id.kind == Kind::InsertBypass) return;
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

// Starts a recall: sends what happens at once and queues the rest for tick().
void Engine::recall(const Scene& scene, const Filter& safes,
                    const std::map<int, std::string>& current) {
    // A new recall replaces any running fade, starting from where it got to.
    fades.clear();
    elapsed = 0;
    duration = std::max(0.0, scene.fadeSeconds);
    jumping = duration <= 0;
    before.clear();
    for (auto& [id, known, from, target] : changes(scene, safes, current, resendAll)) {
        if (known) before[id] = from;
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

    // The tempo changes at once, whatever the fade time.
    beforeTempo = 0;
    if (scene.tempo > 0 && tempo > 0 && (resendAll || scene.tempo != tempo)
        && !safes.matches(kTempo) && !scene.exclude.matches(kTempo)) {
        beforeTempo = tempo;
        tempo = scene.tempo;
        send(kTempo, tempo);
    }
}

// Advances the crossfade.
void Engine::tick(double seconds) {
    if (fades.empty()) return;
    elapsed += seconds;
    const double t = std::min(1.0, elapsed / duration);
    for (auto& [id, f] : fades) {
        if (isContinuous(id.kind)) set(id, f.from + (f.to - f.from) * t);
        else if (t >= 1.0) set(id, f.to);
    }
    if (t >= 1.0) {
        fades.clear();
    }
}

// Whole BPM, which is all Logic takes.
void Engine::setTempo(double bpm) {
    if (tempo <= 0) return;
    tempo = std::round(std::max(kMinTempo, std::min(kMaxTempo, bpm)));
    send(kTempo, tempo);
}

// Takes a report from the mixer, telling a user's change from our own value coming back.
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
    fades.erase(id);
    live[id] = value;
}

bool Engine::fading() const { return !fades.empty(); }

void Engine::stop() { fades.clear(); }

// Sends back what the last recall replaced. It can be used once.
bool Engine::undo(Show& show) {
    if (!canUndo()) return false;
    fades.clear();
    duration = 0;
    jumping = true;
    for (auto& [id, value] : before) {
        const auto it = live.find(id);
        if (resendAll || it == live.end() || it->second != value) set(id, value);
    }
    before.clear();
    if (beforeTempo > 0) {
        tempo = beforeTempo;
        send(kTempo, tempo);
        beforeTempo = 0;
    }
    show.position = beforePosition;
    show.cued = beforeCued;
    show.lastScene = beforeScene;
    return true;
}

// Drops everything remembered about a strip id.
void Engine::forget(int strip) {
    for (auto it = before.begin(); it != before.end();)
        it = it->first.strip == strip ? before.erase(it) : std::next(it);
    for (auto it = fades.begin(); it != fades.end();) {
        if (it->first.strip != strip) { ++it; continue; }
        it = fades.erase(it);
    }
    for (auto it = live.begin(); it != live.end();)
        it = it->first.strip == strip ? live.erase(it) : std::next(it);
}

// Drops one control that is no longer in the mixer.
void Engine::gone(const ParamId& id) {
    live.erase(id);
    fades.erase(id);
    before.erase(id);
}

bool Engine::go(Show& show) { return fire(show, show.nextCue()); }

bool Engine::previous(Show& show) { return fire(show, show.position - 1); }

// Recalls the playlist item and moves the pointers, noting where they were for Undo.
bool Engine::fire(Show& show, int cue) {
    const auto list = show.playlist();
    if (cue < 0 || cue >= (int) list.size()) return false;
    const Scene* s = show.find(list[cue]);
    if (!s) return false;
    beforePosition = show.position;
    beforeCued = show.cued;
    beforeScene = show.lastScene;
    show.position = cue;
    show.cued = show.options.autoIncrement ? -1 : cue;
    show.lastScene = s->id;
    recall(*s, show.safes, show.strips);
    return true;
}

// Sends one value and takes it as the new state.
void Engine::set(const ParamId& id, double value) {
    live[id] = value;
    send(id, value);
}

} // namespace snap
