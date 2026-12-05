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
    // Set where the mixer is not all in view, so what is believed may be out of date.
    bool resendAll = false;
    // Optional, for tracing why a fade did not finish.
    std::function<void(const std::string&)> log;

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
    // A value reported by the mixer. A real change drops that control out of the fade.
    void touched(const ParamId& id, double value);
    bool fading() const;
    // True while sending a recall that has no fade time.
    bool immediate() const { return jumping; }
    void forget(int strip);   // the strip id now means another channel
    void stop();   // abandon any fade, leaving controls where they are

    bool go(Show& show);
    bool previous(Show& show);
    bool fire(Show& show, int cue);

private:
    struct Fade { double from, to; };
    void set(const ParamId& id, double value);
    void note(const std::string& line) const { if (log) log(line); }

    Send send;
    std::map<ParamId, Fade> fades;
    double elapsed = 0, duration = 0;
    bool jumping = false;
};

} // namespace snap
