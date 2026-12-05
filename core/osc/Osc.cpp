// OSC encoding and decoding.
#include "Osc.h"
#include <algorithm>
#include <cstring>

namespace snap::osc {
namespace {

// OSC strings: at least one NUL, then padding to a 4-byte boundary.
void putString(Bytes& out, const std::string& s) {
    out.insert(out.end(), s.begin(), s.end());
    out.insert(out.end(), 4 - s.size() % 4, 0);
}

// A zero-terminated string padded to four bytes.
bool getString(const std::uint8_t* d, std::size_t size, std::size_t& i, std::string& out) {
    std::size_t end = i;
    while (end < size && d[end] != 0) ++end;
    if (end >= size) return false;
    out.assign((const char*) d + i, end - i);
    i += ((end - i) / 4 + 1) * 4;
    return true;
}

// Four bytes, big end first.
bool getWord(const std::uint8_t* d, std::size_t size, std::size_t& i, std::uint32_t& out) {
    if (i + 4 > size) return false;
    out = ((std::uint32_t) d[i] << 24) | ((std::uint32_t) d[i + 1] << 16)
        | ((std::uint32_t) d[i + 2] << 8) | d[i + 3];
    i += 4;
    return true;
}

// One message, or each message of a bundle.
void decodeInto(const std::uint8_t* d, std::size_t size, std::vector<Message>& out, int depth) {
    if (size >= 16 && std::memcmp(d, "#bundle", 8) == 0) {
        std::size_t i = 16;
        std::uint32_t n = 0;
        while (depth < 4 && getWord(d, size, i, n) && n <= size - i) {
            decodeInto(d + i, n, out, depth + 1);
            i += n;
        }
        return;
    }
    std::size_t i = 0;
    Message m;
    std::string tags;
    if (!getString(d, size, i, m.address) || m.address.empty()
        || (m.address[0] != '/' && m.address != "#reply")) return;
    if (i < size && getString(d, size, i, tags) && !tags.empty() && tags[0] == ',') {
        for (std::size_t t = 1; t < tags.size(); ++t) {
            Message::Arg a;
            std::uint32_t word = 0;
            if (tags[t] == 'f' && getWord(d, size, i, word)) std::memcpy(&a.number, &word, 4);
            else if (tags[t] == 'i' && getWord(d, size, i, word)) a.number = (float) (std::int32_t) word;
            else if (tags[t] == 'h' && i + 8 <= size) {
                i += 4;
                getWord(d, size, i, word);
                a.number = (float) word;
            }
            else if (tags[t] == 's' && getString(d, size, i, a.text)) a.isText = true;
            else if (tags[t] == 'T' || tags[t] == 'F') a.number = tags[t] == 'T' ? 1.0f : 0.0f;
            else break;
            m.args.push_back(a);
        }
        if (!m.args.empty()) {
            m.hasText = m.args[0].isText;
            m.hasNumber = !m.hasText;
            m.number = m.args[0].number;
            m.text = m.args[0].text;
        }
    }
    out.push_back(m);
}

} // namespace

// A message with no argument.
Bytes encode(const std::string& address) {
    Bytes out;
    putString(out, address);
    putString(out, ",");
    return out;
}

// A message with one float.
Bytes encode(const std::string& address, float value) {
    Bytes out;
    putString(out, address);
    putString(out, ",f");
    std::uint32_t word = 0;
    std::memcpy(&word, &value, 4);
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back((std::uint8_t) (word >> shift));
    return out;
}

// A message with several arguments.
Bytes encodeList(const std::string& address, const std::vector<Value>& values) {
    Bytes out;
    putString(out, address);
    std::string tags = ",";
    for (auto& v : values) tags += v.isInt ? 'i' : 'f';
    putString(out, tags);
    for (auto& v : values) {
        std::uint32_t word = 0;
        if (v.isInt) word = (std::uint32_t) (std::int32_t) v.number;
        else std::memcpy(&word, &v.number, 4);
        for (int shift = 24; shift >= 0; shift -= 8) out.push_back((std::uint8_t) (word >> shift));
    }
    return out;
}

// Every message in a packet.
std::vector<Message> decode(const std::uint8_t* data, std::size_t size) {
    std::vector<Message> out;
    decodeInto(data, size, out, 0);
    return out;
}

} // namespace snap::osc
