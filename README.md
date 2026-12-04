# Logic Snapshots (scaffold)

Mixer snapshots for Logic Pro: scenes, show list, global safes, crossfades.
Two ways of reaching Logic, chosen in the plugin: Mackie Control (`docs/mackie.md`) or OSC
(`docs/osc.md`). **Neither is tested in Logic.**

## Build (macOS, Xcode and CMake)

    cmake -B build -G Xcode
    cmake --build build --config Release
    ctest --test-dir build -C Release

Insert **Snapshots** on a spare track or aux in your template, then use
File > Save as Template. The show is stored in the plugin's state.

## Windows

See `docs/windows.md`.

## Core tests (any platform)

    clang++ -std=c++17 core/*.cpp core/mcu/*.cpp core/osc/*.cpp tests/tests.cpp -o core_tests && ./core_tests

## Layout

- `core/mcu/`, `core/osc/` the two protocols; `plugin/mcu/`, `plugin/osc/` their links
- `preview/` runs the editor on made-up data (build the `SnapshotsPreview` target)
- `core/` scenes, safes, show list, crossfade engine, save format
- `plugin/` JUCE Audio Unit, editor, virtual Mackie Control units
- `tests/` core tests

## Using it

- **Store new** saves the current mixer as a scene and adds a cue. GO fires the cue you click (even the live
  one), otherwise the following one. Double-click fires at once.
- **Recall** ticks choose what a scene moves; **Channels left out of this scene** does it per channel.
- **Open safe matrix**: ticked cells are never recalled. Drag to paint; click a channel or column
  heading for the whole line.
- **Apply to all** gives every scene the selected scene's fade time.
- **Preview changes** lists what firing the selected scene would move.
- **Show Lock** blocks editing; GO and Previous still work.
- **Scan channels** finds channel types, which become tabs in the matrix.
- MIDI into `Snapshots Control`: CC 80 GO, CC 81 Previous, CC 82 fire cue number.
- Only one instance connects.

## Not done

- Any testing in Logic
- Sends over Mackie; insert bypass, plugin parameters, instrument on/off
- Point cues (4.5), multiple named shows

## CI build

`.github/workflows/build-au.yml` builds, tests and validates the AU, when started by hand, on GitHub's macOS
runners. Download the `Snapshots-AU` artifact from the run, unzip it twice (GitHub's zip,
then ours), and copy `Snapshots.component` to `~/Library/Audio/Plug-Ins/Components/`.
The build is not notarised, so macOS may block it until you run:

    xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/Snapshots.component
