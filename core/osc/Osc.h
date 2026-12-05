// OSC packets.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Plain OSC messages, shared by the Ardour and TouchOSC links.
namespace snap::osc {

using Bytes = std::vector<std::uint8_t>;

// A decoded message.
struct Message {
    std::string address;
    bool hasNumber = false, hasText = false;
    float number = 0;
    std::string text;
    struct Arg { bool isText = false; float number = 0; std::string text; };
    std::vector<Arg> args;          // all of them; the fields above are the first
};

// One argument to encode.
struct Value { bool isInt; float number; };
inline Value i32(int v) { return { true, (float) v }; }
inline Value f32(double v) { return { false, (float) v }; }

Bytes encode(const std::string& address);                   // no argument
Bytes encode(const std::string& address, float value);
Bytes encodeList(const std::string& address, const std::vector<Value>& values);
// Bundles are flattened. Malformed input yields nothing for the bad part.
std::vector<Message> decode(const std::uint8_t* data, std::size_t size);

} // namespace snap::osc
