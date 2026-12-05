// Helpers for moving Logic's sliders.
#pragma once
#include <cstdio>
#include <cstdlib>
#include <string>

namespace snap::ax {

// Logic moves a slider one step toward whatever value it is given, and step sizes vary, so
// an exact match may be impossible. One call makes one step and says whether to go on:
// not once the value stops getting closer, which also ends a bounce either side of it.
// `read` returns the raw value, `write` asks for one. `stalls` counts steps that did nothing.
template <class Read, class Write>
bool stepToward(long long target, Read read, Write write, int& stalls) {
    const long long before = read();
    if (before == target) return false;
    write(target);
    const long long after = read();
    if (after == before) return ++stalls < 3;
    stalls = 0;
    return after != target && std::llabs(after - target) < std::llabs(before - target);
}

// Typing into the dB box under a fader jumps straight there. This is the text for a raw
// position of Logic's volume fader (0..233), from readings of its taper. It only has to be
// close: stepping finishes the move.
inline std::string faderText(long long raw) {
    static const struct { int raw; double db; } taper[] = {
        { 0, -96 }, { 1, -95 }, { 4, -80 }, { 8, -60 }, { 13, -50 }, { 19, -40 }, { 29, -30 },
        { 49, -20 }, { 83, -12 }, { 93, -10 }, { 113, -6 }, { 143, -3 }, { 173, 0 }, { 203, 3 }, { 233, 6 }
    };
    double db = raw <= 0 ? -96 : 6;
    for (int i = 1; i < (int) (sizeof(taper) / sizeof(taper[0])); ++i)
        if (raw > taper[i - 1].raw && raw <= taper[i].raw) {
            const auto &a = taper[i - 1], &b = taper[i];
            db = a.db + (b.db - a.db) * (double) (raw - a.raw) / (b.raw - a.raw);
        }
    char text[16];
    std::snprintf(text, sizeof(text), "%.1f", db);
    return text;
}

} // namespace snap::ax
