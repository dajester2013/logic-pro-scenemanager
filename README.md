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

## Core tests (any platform)

    clang++ -std=c++17 core/*.cpp core/mcu/*.cpp core/osc/*.cpp tests/tests.cpp -o core_tests && ./core_tests

## Layout

- `core/mcu/`, `core/osc/` the two protocols; `plugin/mcu/`, `plugin/osc/` their links
- `core/` scenes, safes, show list, crossfade engine, save format
- `plugin/` JUCE Audio Unit, editor, virtual Mackie Control units
- `tests/` core tests

## Using it

- **Store new** saves the current mixer as a scene and adds a cue. Double-click a cue to fire it.
- **Global safes** and **Scene recall scope** work by type, channel or single parameter.
- **Scan channels** finds channel types, which can then be safed as a group.
- MIDI into `Snapshots Control`: CC 80 GO, CC 81 Previous, CC 82 fire cue number.
- Only one instance connects.

## Not done

- Any testing in Logic
- Sends, insert bypass, plugin parameters, instrument on/off

## CI build

`.github/workflows/build-au.yml` builds, tests and validates the AU, when started by hand, on GitHub's macOS
runners. Download the `Snapshots-AU` artifact from the run, unzip it twice (GitHub's zip,
then ours), and copy `Snapshots.component` to `~/Library/Audio/Plug-Ins/Components/`.
The build is not notarised, so macOS may block it until you run:

    xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/Snapshots.component
