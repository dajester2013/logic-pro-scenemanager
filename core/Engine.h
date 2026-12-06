// The crossfade engine.
#pragma once
#include <functional>
#include <string>
#include <vector>
#include "Model.h"

namespace snap {

// Recalls scenes and runs crossfades. Drive tick() from one timer thread.
class Engine {
public:
    using Send = std::function<void(const ParamId&, double)>;
    explicit Engine(Send s);

    Values live;   // last known mixer state
    double tempo = 0;   // last known project tempo; 0 if it cannot be seen
    // Set where the mixer is not all in view, so what is believed may be out of date.
    bool resendAll = false;

    // Channels are followed by name to their current position (see follow()); one that
    // cannot be identified is left alone. Safes and recall scope follow too.
    struct Change { ParamId id; bool known; double from, to; };
    // What recalling the scene would move, in current positions.
    std::vector<Change> changes(const Scene& scene, const Filter& safes,
                                const std::map<int, std::string>& current = {},
                                bool unchangedToo = false) const;
    void recall(const Scene& scene, const Filter& safes,
                const std::map<int, std::string>& current = {});
    void tick(double seconds);
    // Changes the project tempo now (tap tempo). Nothing if it cannot be seen.
    void setTempo(double bpm);
    // A value reported by the mixer. A real change drops that control out of the fade.
    void touched(const ParamId& id, double value);
    bool fading() const;
    // True while sending a recall that has no fade time.
    bool immediate() const { return jumping; }
    void forget(int strip);   // the strip id now means another channel
    void gone(const ParamId& id);     // a send or plug-in taken off its channel
    void stop();   // abandon any fade, leaving controls where they are

    bool go(Show& show);
    bool previous(Show& show);
    bool fire(Show& show, int cue);
    // Puts back what the last recall changed, and the pointers.
    bool canUndo() const { return !before.empty() || beforeTempo > 0; }
    bool undo(Show& show);

private:
    struct Fade { double from, to; };
    void set(const ParamId& id, double value);

    Send send;
    std::map<ParamId, Fade> fades;
    double elapsed = 0, duration = 0;
    bool jumping = false;
    Values before;                       // what the last recall replaced
    double beforeTempo = 0;              // likewise; 0 if it left the tempo alone
    int beforePosition = -1, beforeCued = -1, beforeScene = 0;
};

} // namespace snap
