// Tempo from taps.
#pragma once
#include <cmath>
#include <vector>

namespace snap {

// Averages the gaps between the last few taps. A pause starts again.
class TapTempo {
public:
    // `now` in seconds. Returns the BPM to one decimal, or 0 until there are two taps.
    double tap(double now) {
        if (!times.empty() && now - times.back() > 2.0) times.clear();
        times.push_back(now);
        if (times.size() > 8) times.erase(times.begin());
        const double span = times.back() - times.front();
        if (times.size() < 2 || span <= 0) return 0;
        return std::round(600.0 * (double) (times.size() - 1) / span) / 10.0;
    }
    void reset() { times.clear(); }

private:
    std::vector<double> times;
};

} // namespace snap
