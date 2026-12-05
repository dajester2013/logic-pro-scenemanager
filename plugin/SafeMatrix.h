// The matrix window and helpers the views share.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "Processor.h"

namespace colours {
const juce::Colour live{0xff2e7d4f}, next{0xff9a6a1f}, safe{0xff8a5fc0};
}

inline juce::String utf8(const std::string& s) { return juce::String::fromUTF8(s.c_str()); }

// The columns this link can recall.
inline bool hasSends(const std::string& link) {
   #if JUCE_MAC
    return link != "mcu";
   #else
    juce::ignoreUnused(link);
    return true;
   #endif
}
// Through Accessibility a send's index is its bus number less one.
inline juce::String sendName(const std::string& link, int index) {
    return (link == "ax" ? "Bus " : "") + juce::String(index + 1);
}
// Only the Accessibility link can see plug-ins.
inline bool hasInserts(const std::string& link) { return link == "ax"; }
// "Channel EQ", or "Channel EQ 2" for a channel's second one. Call with proc.lock held.
juce::String pluginName(const snap::Names& plugins, int id);
// One column per send found. Call with proc.lock held.
std::vector<snap::Control> matrixColumns(const Processor& proc);

// A separate window: channels down, controls across. sceneId 0 edits the global safes,
// otherwise what that scene leaves alone.
class SafeWindow : public juce::DocumentWindow {
public:
    SafeWindow(Processor& p, int sceneId, std::function<void()> onClose);
    void closeButtonPressed() override;

private:
    std::function<void()> close;
};
