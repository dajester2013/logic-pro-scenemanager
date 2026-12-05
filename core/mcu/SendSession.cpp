// Reading and writing sends over Mackie, one selected channel at a time.
#include "SendSession.h"
#include <algorithm>
#include <cmath>

namespace snap::mcu {
namespace {
constexpr int kSelect = 0x18, kSend = 0x29, kPan = 0x2A, kFlip = 0x32, kTouch = 0x68;
// How long Ardour gets after each button. Generous until measured.
constexpr double kAfterPan = 0.05, kAfterSelect = 0.12, kAfterSend = 0.08,
                 kAfterFlip = 0.15, kAfterWrite = 0.12;
}

SendSession::SendSession(Output out) : output(std::move(out)) {}

// Queues channels to read.
void SendSession::read(const std::vector<int>& channels) {
    isRead = true;
    queue = channels;
    begin();
}

// Queues levels to write.
void SendSession::write(const Levels& levels) {
    isRead = false;
    wanted = levels;
    queue.clear();
    for (auto& entry : levels) queue.push_back(entry.first);
    begin();
}

// Switches the surface to its Sends view.
void SendSession::begin() {
    at = 0;
    missed = 0;
    wait = 0;
    step = queue.empty() ? -1 : 0;
}

// Presses a button on one unit.
void SendSession::press(int unit, int note) {
    output(unit, { 0x90, (std::uint8_t) note, 127 });
    output(unit, { 0x90, (std::uint8_t) note, 0 });
}

// Watches the surface's answers.
void SendSession::receive(int unit, const std::uint8_t* d, std::size_t size) {
    if (size < 3) return;
    // Select lights are followed on every unit, whether or not a session is running.
    if (d[0] == 0x90 && d[1] >= kSelect && d[1] < kSelect + kChannels) {
        const int channel = unit * kChannels + d[1] - kSelect;
        if (d[2] != 0) selected.insert(channel);
        else selected.erase(channel);
        return;
    }
    if (unit != 0) return;
    if (d[0] == 0x90 && d[1] == kSend) sendLit = d[2] != 0;
    else if (d[0] == 0x90 && d[1] == kFlip) flipLit = d[2] != 0;
    else if ((d[0] & 0xF0) == 0xE0 && (d[0] & 0x0F) < kChannels)
        fader[d[0] & 0x0F] = ((d[2] << 7) | d[1]) / 16383.0;
    else if (size > 8 && d[0] == 0xF0 && d[3] == 0x66 && d[5] == 0x12)
        for (std::size_t i = 7, pos = d[6]; i + 1 < size && pos < display.size(); ++i, ++pos)
            display[pos] = (char) d[i];
}

// Advances the session and returns what was read.
std::vector<SendSession::Reading> SendSession::tick(double seconds) {
    std::vector<Reading> out;
    if (step < 0 || (wait -= seconds) > 0) return out;
    const int channel = queue[at], unit = channel / kChannels, strip = channel % kChannels;
    // A slot with a send shows its name above and its level below. Ardour does not always
    // resend the name, so either one counts.
    auto hasSend = [&](int slot) {
        for (std::size_t row : { 0, 56 })
            if (display.substr(row + (std::size_t) slot * 7, 7).find_first_not_of(' ') != std::string::npos)
                return true;
        return false;
    };

    switch (step) {
        case 0:
            press(0, kPan);
            sendLit = flipLit = false;
            wait = kAfterPan;
            break;
        case 1: {
            // Pressing Select on the channel that is already selected would not give a fresh
            // Sends view (it can deselect it), so move the selection somewhere else first.
            if (!selected.count(channel)) {
                wait = 0;
                break;
            }
            const int other = channel == 0 ? 1 : 0;
            press(0, kSelect + other);
            wait = kAfterSelect;
            break;
        }
        case 2:
            press(unit, kSelect + strip);
            wait = kAfterSelect;
            break;
        case 3:
            display.assign(112, ' ');
            press(0, kSend);
            wait = kAfterSend;
            break;
        case 4:
            std::fill(std::begin(fader), std::end(fader), -1.0);
            press(0, kFlip);
            wait = kAfterFlip;
            break;
        case 5:
            if (!sendLit || !flipLit) {
                ++missed;
                wait = 0;
                break;
            }
            for (int slot = 0; slot < kSendSlots; ++slot) {
                if (!hasSend(slot)) continue;
                if (isRead) {
                    if (fader[slot] >= 0) out.push_back({ channel, slot, fader[slot] });
                    continue;
                }
                auto it = wanted[channel].find(slot);
                if (it == wanted[channel].end()) continue;
                const int v = (int) std::lround(std::min(1.0, std::max(0.0, it->second)) * 16383.0);
                output(0, { 0x90, (std::uint8_t) (kTouch + slot), 127 });
                output(0, { (std::uint8_t) (0xE0 + slot), (std::uint8_t) (v & 127), (std::uint8_t) (v >> 7) });
            }
            wait = isRead ? 0 : kAfterWrite;
            break;
        default:
            if (!isRead)
                for (int slot = 0; slot < kSendSlots; ++slot)
                    output(0, { 0x90, (std::uint8_t) (kTouch + slot), 0 });
            step = 0;
            wait = 0;
            if (++at >= queue.size()) {
                press(0, kPan);       // back to the normal view
                step = -1;
            }
            return out;
    }
    ++step;
    return out;
}

} // namespace snap::mcu
