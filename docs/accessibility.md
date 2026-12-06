# Logic through Accessibility (macOS)

On macOS this is the only link. It reads and operates Logic's Mixer window the way a screen
reader does.

## Setup

1. Open the plugin. Allow the Accessibility request in System Settings > Privacy &
   Security > Accessibility, then quit and reopen Logic. The permission belongs to the
   process that hosts the plugin.
2. Keep Logic's Mixer open.

## What it recalls

Level, pan, mute, solo, record arm, input monitoring, send level, send on/off and plug-in bypass, for every strip in the
Mixer, and the project tempo.

## Tempo

- Read from and set on the tempo display in the control bar of Logic's window, so the
  control bar has to show it. No clicking or screen access is involved.
- **Logic gets whole BPM.** The display can only be stepped, so 96.5 is set as 97.
- It is set at once on GO, whatever the crossfade time.
- Projects with tempo changes have not been tried: what Logic edits then is untested.

## What you will see

- **The view changes briefly.** For Store and recall the Mixer is switched to **All** with
  every type filter on, so channels in closed track stacks are included. Your view is put
  back afterwards.
- **Sends on Faders is switched off** if it is on (the power button in the Mixer toolbar), as
  the faders then show send levels, and switched back on afterwards.
- **The selection is reduced to one channel** before writing, because Logic moves selected
  channels together. The others are not reselected.
- **0 s recall:** a long volume move is made by typing into the dB box under the fader, so it
  jumps. The selection flickers while this happens, and Logic may come to the front.
- **Everything else travels.** Logic moves a slider only one step per write, about 0.8 ms
  each. Timed fades, pan and sends are all done this way.
- **Taking hold of a control** during a fade drops it out of the fade.

## Matching

- Channels are matched by full name. Renaming one breaks its link to scenes. Duplicated names
  can only be told apart by their order.
- Sends are matched by bus, not by slot.
- Plug-ins are matched by the name on their slot, not by slot position. Two of the same name
  on one channel are told apart by their order. The instrument on an instrument channel
  counts as a plug-in. The Snapshots slot is never touched.
- A plug-in that has been removed is left alone, and so is one added after a scene was stored.
- A channel the scene has that is no longer in the mixer is left alone.
- Channel types (for the safe matrix tabs) are worked out from the controls on each strip.

## Limits

- It depends on how Logic labels its controls, so a Logic update can break it. Written
  against Logic Pro Creator Studio with its interface in English.
- Plug-in parameters and presets are not recalled, only bypass. Plug-ins are not inserted or
  removed.
- Input gain is not recalled.
- Grouped faders have not been tried.
- Scenes stored over Mackie or OSC should be stored again.

## If it does not connect

The plugin's status line says why: Accessibility not allowed, Logic not found, or the Mixer
not open. After a rebuild macOS may need the permission switched off and on again.
