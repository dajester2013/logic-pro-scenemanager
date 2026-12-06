// The data a show is made of.
#pragma once
#include <map>
#include <set>
#include <string>
#include <vector>

namespace snap {

// Continuous parameters crossfade; switched ones flip at the start or end of a fade.
enum class Kind { Level, Pan, Send, PluginParam, Mute, Solo, InsertBypass, InstrumentOn, SendOn, Tempo, RecordArm, InputMonitor };
constexpr int kNumKinds = 12;

bool isContinuous(Kind k);

// The project tempo belongs to no channel. Its value is in BPM, not normalised.
// One control on one channel, or the tempo.
struct ParamId {
    int strip = 0;               // stable strip id, not mixer position
    Kind kind = Kind::Level;
    int index = 0;               // send number, insert slot, or slot*1000+param
    bool operator<(const ParamId& other) const;
};

using Values = std::map<ParamId, double>;   // normalised 0..1

using Names = std::map<int, std::string>;   // strip id -> channel name

const ParamId kTempo{ -1, Kind::Tempo, 0 };
constexpr double kMinTempo = 5.0, kMaxTempo = 990.0;   // what Logic accepts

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

// A stored mixer state with its name, fade time and recall scope.
struct Scene {
    int id = 0;
    std::string name, notes;
    double fadeSeconds = 0.0;
    double tempo = 0.0;          // BPM; 0 leaves the tempo alone
    Filter exclude;              // recall scope: what this scene leaves alone
    Values values;
    std::map<int, std::string> names;   // strip names when stored
    // Every send was read when stored, so one that is missing here did not exist yet.
    bool sendsKnown = false;
    bool locked = false;         // cannot be stored over, edited or deleted
};

// Preferences of the alternative view's scene list.
struct Options {
    bool confirmStore = true, confirmRecall = false;
    bool autoStore = false;      // store the last recalled scene before recalling another
    bool autoIncrement = true;   // Next moves on after a recall
    bool goOnTouch = false;      // clicking a scene recalls it
};

// Everything saved with the project.
struct Show {
    std::map<int, std::string> strips;   // id -> current name
    // Ids handed out to channels by name, kept so a channel hidden for a while (in a closed
    // track stack, say) comes back as the same one. Only links that need it fill this.
    Names known;
    // Plug-ins are told apart by name, and a channel's second of a name from its first.
    // The id (a bypass value's index) is the n-th entry with that name, shared by channels.
    Names plugins;
    std::map<std::string, std::string> types;   // channel name -> type
    std::vector<Scene> scenes;           // library
    std::vector<int> cues;               // show list: scene ids, repeats allowed
    Filter safes;                        // global safes
    std::string link = "mcu";            // "ax" (macOS), "mcu" (Mackie) or "ardour" (OSC)
    // What GO steps through, and `position` and `cued` index: the cue list, or every scene.
    bool useCues = true;
    bool altView = true;                 // which editor is showing
    Options options;
    int lastScene = 0;                   // id of the scene last recalled
    std::vector<int> playlist() const;   // scene ids
    void setUseCues(bool on);            // keeps the pointers on the same scenes
    // Drag and drop within the playlist: the item at `from` ends up at `to`.
    bool moveItem(int from, int to);
    void step(int delta);                // moves Next without recalling
    void copyContent(int fromScene, int toScene);        // not the name or notes
    // Writes the mixer's current values of these kinds and channels into those scenes.
    void update(const std::set<int>& sceneIds, const std::set<Kind>& kinds,
                const std::set<int>& stripIds, const Values& live);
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
