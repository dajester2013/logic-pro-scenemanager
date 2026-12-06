// The save format: one line per item, so new kinds of item can be added.
#include "Serialize.h"
#include <iomanip>
#include <locale>
#include <sstream>

namespace snap {
namespace {
// Strip, kind and index.
void writeParam(std::ostream& o, const ParamId& p) {
    o << p.strip << ' ' << (int) p.kind << ' ' << p.index;
}
// The reverse of writeParam.
bool readParam(std::istream& i, ParamId& p) {
    int k = -1;
    if (!(i >> p.strip >> k >> p.index) || k < 0 || k >= kNumKinds) return false;
    p.kind = (Kind) k;
    return true;
}
// One line per filter entry, each starting with `tag`.
void writeFilter(std::ostream& o, const char* tag, const Filter& f) {
    for (auto& [id, name] : f.names) o << tag << " name " << id << ' ' << std::quoted(name) << '\n';
    for (int s : f.strips) o << tag << " strip " << s << '\n';
    for (Kind k : f.kinds) o << tag << " kind " << (int) k << '\n';
    for (auto& p : f.params) { o << tag << " param "; writeParam(o, p); o << '\n'; }
}
// Reads one such line, after its tag.
bool readFilter(std::istream& i, Filter& f) {
    std::string type;
    i >> type;
    int n = 0;
    ParamId p;
    std::string name;
    if (type == "name" && i >> n >> std::quoted(name)) f.names[n] = name;
    else if (type == "strip" && i >> n) f.strips.insert(n);
    else if (type == "kind" && i >> n && n >= 0 && n < kNumKinds) f.kinds.insert((Kind) n);
    else if (type == "param" && readParam(i, p)) f.params.insert(p);
    else return false;
    return true;
}
} // namespace

// See Serialize.h.
std::string save(const Show& show) {
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << std::setprecision(17) << "SNAP 1\n";
    for (auto& [id, name] : show.strips) o << "strip " << id << ' ' << std::quoted(name) << '\n';
    for (auto& [id, name] : show.plugins) o << "plugin " << id << ' ' << std::quoted(name) << '\n';
    for (auto& [id, name] : show.known) o << "known " << id << ' ' << std::quoted(name) << '\n';
    writeFilter(o, "safe", show.safes);
    for (auto& s : show.scenes) {
        o << "scene " << s.id << ' ' << s.fadeSeconds << ' '
          << std::quoted(s.name) << ' ' << std::quoted(s.notes) << '\n';
        if (s.sendsKnown) o << "sendsknown\n";
        if (s.locked) o << "scenelocked\n";
        if (s.tempo > 0) o << "tempo " << s.tempo << '\n';
        writeFilter(o, "exclude", s.exclude);
        for (auto& [id, name] : s.names) o << "name " << id << ' ' << std::quoted(name) << '\n';
        for (auto& [p, v] : s.values) { o << "value "; writeParam(o, p); o << ' ' << v << '\n'; }
    }
    for (auto& [name, type] : show.types)
        o << "type " << std::quoted(name) << ' ' << std::quoted(type) << '\n';
    for (int c : show.cues) o << "cue " << c << '\n';
    o << "link " << show.link << '\n';
    o << "locked " << (show.locked ? 1 : 0) << '\n';
    for (auto& [key, name] : show.ports)
        o << "port " << std::quoted(key) << ' ' << std::quoted(name) << '\n';
    o << "position " << show.position << '\n';
    const auto& p = show.options;
    o << "view " << show.altView << ' ' << show.useCues << ' ' << show.lastScene << '\n';
    o << "options " << p.confirmStore << ' ' << p.confirmRecall << ' ' << p.autoStore << ' '
      << p.autoIncrement << ' ' << p.goOnTouch << '\n';
    return o.str();
}

// Returns false and leaves `out` untouched if the data is not valid.
bool load(const std::string& text, Show& out) {
    std::istringstream i(text);
    i.imbue(std::locale::classic());
    std::string tag;
    int version = 0;
    if (!(i >> tag >> version) || tag != "SNAP" || version != 1) return false;
    Show show;
    while (i >> tag) {
        if (tag == "strip") {
            int id; std::string name;
            if (!(i >> id >> std::quoted(name))) return false;
            show.strips[id] = name;
        } else if (tag == "known") {
            int id; std::string name;
            if (!(i >> id >> std::quoted(name))) return false;
            show.known[id] = name;
        } else if (tag == "plugin") {
            int id; std::string name;
            if (!(i >> id >> std::quoted(name))) return false;
            show.plugins[id] = name;
        } else if (tag == "safe") {
            if (!readFilter(i, show.safes)) return false;
        } else if (tag == "scene") {
            Scene s;
            if (!(i >> s.id >> s.fadeSeconds >> std::quoted(s.name) >> std::quoted(s.notes))) return false;
            show.scenes.push_back(s);
        } else if (tag == "sendsknown") {
            if (show.scenes.empty()) return false;
            show.scenes.back().sendsKnown = true;
        } else if (tag == "scenelocked") {
            if (show.scenes.empty()) return false;
            show.scenes.back().locked = true;
        } else if (tag == "tempo") {
            if (show.scenes.empty() || !(i >> show.scenes.back().tempo)) return false;
        } else if (tag == "view") {
            if (!(i >> show.altView >> show.useCues >> show.lastScene)) return false;
        } else if (tag == "options") {
            auto& p = show.options;
            if (!(i >> p.confirmStore >> p.confirmRecall >> p.autoStore >> p.autoIncrement >> p.goOnTouch)) return false;
        } else if (tag == "exclude") {
            if (show.scenes.empty() || !readFilter(i, show.scenes.back().exclude)) return false;
        } else if (tag == "value") {
            ParamId p; double v;
            if (show.scenes.empty() || !readParam(i, p) || !(i >> v)) return false;
            show.scenes.back().values[p] = v;
        } else if (tag == "name") {
            int id; std::string name;
            if (show.scenes.empty() || !(i >> id >> std::quoted(name))) return false;
            show.scenes.back().names[id] = name;
        } else if (tag == "type") {
            std::string name, type;
            if (!(i >> std::quoted(name) >> std::quoted(type))) return false;
            show.types[name] = type;
        } else if (tag == "link") {
            if (!(i >> show.link) || (show.link != "mcu" && show.link != "osc" && show.link != "ardour" && show.link != "ax")) return false;
        } else if (tag == "cue") {
            int c;
            if (!(i >> c)) return false;
            show.cues.push_back(c);
        } else if (tag == "title") {
            std::string dropped;          // older saves had a show title
            if (!(i >> std::quoted(dropped))) return false;
        } else if (tag == "locked") {
            if (!(i >> show.locked)) return false;
        } else if (tag == "port") {
            std::string key, name;
            if (!(i >> std::quoted(key) >> std::quoted(name))) return false;
            show.ports[key] = name;
        } else if (tag == "position") {
            if (!(i >> show.position)) return false;
        } else return false;
    }
    out = show;
    return true;
}

} // namespace snap
