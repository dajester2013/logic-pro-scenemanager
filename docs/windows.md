# Windows (VST3, for trying with Ardour)

**Untested with Ardour or any other DAW.** Mackie Control is described here; Ardour OSC is in [osc.md](osc.md).
Not compiled since the Accessibility link was added.

## Build

    cmake -B build-win -DSNAP_COMPILE_CHECK=ON
    cmake --build build-win --config Release --target Snapshots_VST3

Copy the `Snapshots.vst3` folder from `build-win/Snapshots_artefacts/Release/VST3/` to
`C:\Program Files\Common Files\VST3\`, then rescan plugins in the DAW.

## MIDI ports

Create ports in loopMIDI before inserting the plugin. With these names they are picked up by
themselves; other names can be chosen with **MIDI Ports...** in the plugin (saved with the session):

- `Snapshots 1 to DAW`
- `Snapshots 1 from DAW`
- `Snapshots Control` (optional: CC 80 GO, CC 81 Previous, CC 82 fire cue)

That is 8 channels. For all 64, create the pairs for 1 to 8; they must be consecutive:

    Snapshots 1 to DAW      Snapshots 1 from DAW
    Snapshots 2 to DAW      Snapshots 2 from DAW
    Snapshots 3 to DAW      Snapshots 3 from DAW
    Snapshots 4 to DAW      Snapshots 4 from DAW
    Snapshots 5 to DAW      Snapshots 5 from DAW
    Snapshots 6 to DAW      Snapshots 6 from DAW
    Snapshots 7 to DAW      Snapshots 7 from DAW
    Snapshots 8 to DAW      Snapshots 8 from DAW
    Snapshots Control

If you add ports later, remove and reinsert the plugin.

## 64 channels in Ardour

Copy `docs/snapshots-64.device` into the `mcp` folder of your Ardour settings folder
(for Ardour 8, `%LOCALAPPDATA%\Ardour8\mcp\`; create it if needed), restart Ardour and
choose device type **Snapshots 64**. Give each of the 8 surfaces its own pair of ports,
in order, with number 1 as the main unit. This file is untested.

## Ardour

1. Preferences > Control Surfaces: enable **Mackie** and open its settings.
2. Device type **Mackie Control**.
3. For the surface's incoming MIDI choose `Snapshots 1 to DAW`; for outgoing,
   `Snapshots 1 from DAW`.
4. Insert **Snapshots** on a spare bus.

## Master fader

Stored and recalled as a channel called `Master` (level only). The device type needs a master
fader ("Mackie Control" and "Snapshots 64" have one). It appears once Ardour has sent its
position, so move it once if it is missing.

## Sends (Ardour only)

Up to 8 sends per channel, one Sends view. **Store** and **Store new** read them first: each channel
is selected in turn, so your selected track changes and saving takes a few seconds. The show is
locked until it finishes. On recall, sends jump (no crossfade) after the
faders finish. Sends changed with the mouse are not seen until the next **Store**. Sends are
matched by position, so reordering a channel's sends breaks stored scenes. A send added after a
scene was stored is turned off by that scene.

## What to check

1. The plugin says Connected and shows track names.
2. Move a fader, mute and solo, store a scene, move them again, press GO.

If nothing arrives, Ardour may be waiting for the surface to identify itself, which the
plugin does not do. Pan may well not work: it relies on Logic's display format.
There is no channel type scan.
