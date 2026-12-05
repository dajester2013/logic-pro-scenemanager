#pragma once
#include <map>
#include <set>
#include <string>
#include <vector>

namespace snap {

// Continuous parameters crossfade; switched ones flip at the start or end of a fade.
enum class Kind { Level, Pan, Send, PluginParam, Mute, Solo, InsertBypass, InstrumentOn, SendOn };
constexpr int kNumKinds = 9;

bool isContinuous(Kind k);

struct ParamId {
    int strip = 0;               // stable strip id, not mixer position
    Kind kind = Kind::Level;
    int index = 0;               // send number, insert slot, or slot*1000+param
    bool operator<(const ParamId& other) const;
};

using Values = std::map<ParamId, double>;   // normalised 0..1

using Names = std::map<int, std::string>;   // strip id -> channel name

// Where the channel recorded as `id` is now. A name that is unique both then and now is
// followed to its new position; a duplicated name only counts if it has not moved.
// Returns `id` if nothing was recorded for it, and -1 if the channel cannot be identified.
int follow(int id, const Names& recorded, const Names& current);

// Drops every group of `size` slots that repeats an earlier group name for name: a surface
// unit mirroring another one, not more channels.
Names withoutMirrors(const Names& shown, int size);

// One column of the safe matrix.
struct Control { Kind kind; int index; };

// Used both for global safes and for per-scene recall scope.
struct Filter {
    std::set<int> strips;
    std::set<Kind> kinds;
    std::set<ParamId> params;
    Names names;                 // what each referenced strip was called
    bool matches(const ParamId& p) const;
    // The same filter in current positions. Entries that cannot be identified stay
    // where they were, so a safe is never silently dropped.
    Filter followed(const Names& current) const;
    // Record names for newly referenced strips and drop unused ones.
    void remember(const Names& current);

    // Matrix editing. `strips` and `columns` are everything the matrix can show, so that
    // clearing one cell can break up a whole-channel or whole-type entry around it.
    void setCell(const ParamId& p, bool on, const std::vector<int>& allStrips,
                 const std::vector<Control>& columns);
    void setStrip(int strip, bool on, const std::vector<int>& allStrips,
                  const std::vector<Control>& columns);
    // One column for every channel. Covers channels added later where that is possible.
    void setColumn(const Control& column, bool on, const std::vector<int>& allStrips,
                   const std::vector<Control>& columns);
};

struct Scene {
    int id = 0;
    std::string name, notes;
    double fadeSeconds = 0.0;
    Filter exclude;              // recall scope: what this scene leaves alone
    Values values;
    std::map<int, std::string> names;   // strip names when stored
    // Every send was read when stored, so one that is missing here did not exist yet.
    bool sendsKnown = false;
};

struct Show {
    std::map<int, std::string> strips;   // id -> current name
    // Ids handed out to channels by name, kept so a channel hidden for a while (in a closed
    // track stack, say) comes back as the same one. Only links that need it fill this.
    Names known;
    std::map<std::string, std::string> types;   // channel name -> type
    std::vector<Scene> scenes;           // library
    std::vector<int> cues;               // show list: scene ids, repeats allowed
    Filter safes;                        // global safes
    std::string link = "mcu";            // "mcu" (Mackie), "osc" (Logic) or "ardour" (OSC)
    int position = -1;                   // last fired cue
    int cued = -1;                       // cue picked for GO, if not simply the following one
    int nextCue() const { return cued >= 0 ? cued : position + 1; }
    bool locked = false;                 // show lock: only cue firing is allowed
    // Chosen MIDI ports (Windows), keyed "1.send", "1.receive" ... "control".
    // An empty name means none; a missing key means the default name.
    std::map<std::string, std::string> ports;
    std::string port(const std::string& key) const;

    const Scene* find(int id) const;
    // How many sends the mixer has: the highest seen live or stored in a scene.
    int sendCount(const Values& live) const;
    // Create or overwrite a scene from the current mixer values.
    void store(int id, const std::string& name, const Values& live);
    // Replace a scene's values and the names they belong to.
    void capture(Scene& scene, const Values& live) const;

    // Show list editing. `position` stays on the same cue where it can.
    bool addCue(int sceneId);
    void removeCue(int cue);
    bool moveCue(int cue, int delta);
    void deleteScene(int sceneId);       // also removes its cues
};

} // namespace snap
