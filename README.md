# Logic Snapshots

Mixer snapshots for Logic Pro: scenes, a cue list, global safes, per-scene recall scope and
crossfades. It is an Audio Unit that you insert once in a project.

**State: early, and under test.** See [Status](#status).

## How it reaches the mixer

| Where | Link | Document |
|---|---|---|
| macOS (Logic) | The Mixer window, through macOS Accessibility | [docs/accessibility.md](docs/accessibility.md) |
| Windows (experimental) | Mackie Control, or Ardour's OSC | [docs/windows.md](docs/windows.md), [docs/mackie.md](docs/mackie.md), [docs/osc.md](docs/osc.md) |

Logic has no API for its mixer. Mackie Control and OSC were tried first and did not work
reliably with it, so on macOS only Accessibility is used.

## Build and install (macOS)

Needs Xcode's command line tools and CMake. Quit Logic first.

    cmake -B build
    cmake --build build --target Snapshots_AU -j8

The build copies `Snapshots.component` to `~/Library/Audio/Plug-Ins/Components/`. The first
configure downloads JUCE.

Then, in Logic:

1. Insert **Snapshots** on a spare track or aux (File > Save as Template keeps it for new projects).
2. Allow the Accessibility request in System Settings > Privacy & Security > Accessibility,
   then quit and reopen Logic.
3. Open Logic's Mixer. The plugin should say how many channels it sees.

## Using it

- **Store new** saves the current mixer as a scene and adds a cue.
- **GO** fires the cue you clicked (even the live one), otherwise the following one.
  Double-click fires at once.
- Each scene has a **fade** time. With 0 s the faders jump; otherwise they move over that time,
  as do pan and send levels. Unmuting happens at the start of a fade, muting at the end.
- **Apply to all** gives every scene the selected scene's fade time.
- **Recall** ticks choose what a scene moves (**Inserts** is plug-in bypass); **Channels left out of this scene** does it per channel.
- **Open safe matrix**: ticked cells are never recalled. Drag to paint; click a channel or column
  heading for the whole line.
- **Preview changes** lists what firing the selected scene would move.
- **Show Lock** blocks editing; GO and Previous still work.
- **From a controller:** the plugin has six parameters that Logic can assign MIDI to
  (Controller Assignments, Learn): **Store New**, **Store**, **GO**, **Previous**, **Next** and **Tap Tempo**.
  Each press acts once. **Previous** and **Next** only move the Next pointer; they recall
  nothing and have no buttons on screen. **Store** overwrites the scene selected in the plugin
  window, or the last recalled one if none is selected or the window is closed. Show Lock and
  scene locks block it. Controller presses are never asked to confirm.
- **Learning:** touching a control in Logic's Controls view also presses it. Turn on
  **Options > Learn mode** first and these presses do nothing. Turn it off afterwards; it also
  ends by itself after five minutes.
- MIDI into the `Snapshots Control` port: CC 80 GO, CC 81 Previous, CC 82 fire cue number
  (the value).
- Only one instance connects.

The show (scenes, cues, safes) is saved in the plugin's state, so it travels with the project.

## Scene list view

This is the default view, working like a desk's scene manager. **Classic view** (top right)
switches to the older one, and **Scene list** switches back. It shows **All scenes** or the **Cue list**, and GO steps
through whichever is showing. Drag rows to reorder.

- Clicking a scene selects it (highlighted) and makes it Next (tagged). Editing acts on the
  selected one; GO, on the right, recalls Next. Badges also show the last recalled scene, crossfade time, recall
  filter and lock.
- **Store** overwrites the selected scene, **Store New** adds one (to the cue list too, if that
  is showing). **Delete** always asks.
- **Apply to all** gives every unlocked scene the selected scene's crossfade time.
- **Tempo:** Store records Logic's tempo into the scene. **Tap tempo** sets Logic's tempo
  straight away (the button shows it); Store then records it. Typing in the tempo box (Return)
  changes only the scene. Blank leaves the tempo
  alone, as does ticking **Tempo** in the recall filter or global safes. Logic gets whole BPM.
- **Undo GO** puts back what the last recall changed.
- **Lock scene** protects it; **Copy** and **Paste** copy contents and filter, not name or notes.
- **Recall filter**, **Copy filter to** and **Global safes** control what recalls move.
- **Update scenes** writes the mixer's current values, for chosen parameters and channels, into
  several scenes.
- **Options:** confirm before Store or GO, Auto Store, Auto Increment, GO on touch.

## Status

Checked against a running Logic, with the link driven from a test program: reading every
channel (including those in a closed track stack), writing level, pan, solo and plug-in
bypass, switching and
restoring the Mixer view, and clearing a multiple selection.

Not yet checked in Logic: the installed plugin end to end, timed fades, writing mute and sends
through the plugin, the typed jump as built into the plugin, off-screen channels, grouped
faders, duplicated channel names. The Windows build has not been compiled since the
Accessibility work. The scene list view and the parameters have not been tried in Logic.

Tempo has been read and set in Logic from a test program. The scene's tempo box, Tap tempo
and tempo recall in the installed plugin have not been tried.

Planned work is in [docs/planned.md](docs/planned.md).

Not done: plug-in parameters and presets, input gain, point cues,
multiple named shows.

## Development

Core tests (any platform):

    clang++ -std=c++17 core/*.cpp core/mcu/*.cpp core/osc/*.cpp tests/tests.cpp -o core_tests && ./core_tests

The `SnapshotsPreview` target runs the editor on made-up data, without Logic. How the code
fits together is in [docs/architecture.md](docs/architecture.md).

## CI build

`.github/workflows/build-au.yml` builds, tests and validates the AU, when started by hand, on
GitHub's macOS runners. Download the `Snapshots-AU` artifact from the run, unzip it twice
(GitHub's zip, then ours), and copy `Snapshots.component` to
`~/Library/Audio/Plug-Ins/Components/`. The build is not notarised, so macOS may block it until
you run:

    xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/Snapshots.component

## Licences

Third-party code is listed in [THIRD_PARTY.md](THIRD_PARTY.md).
