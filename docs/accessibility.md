# Logic through Accessibility (macOS)

On macOS this is the only link; Mackie and OSC are switched off. It reads and writes the
Mixer window the way a screen reader does.

Volume jumps: in a recall with a 0 s fade, a long move is made by typing into the dB box under the fader. Timed fades move the faders. Pan and sends have no such box, and Logic moves a slider only one step per write, so they are seen to travel.

Logic moves selected channels together, so before writing, Snapshots cuts the selection down to one channel. It does not reselect the others afterwards.

## Setup

1. Open the plugin. Allow the Accessibility request in System Settings > Privacy &
   Security > Accessibility, then quit and reopen Logic.
2. Keep Logic's Mixer open. Channels may be scrolled out of view. For Store and recall the
   plugin switches the Mixer to All, with every type filter on, so
   channels in closed track stacks are included, then puts your view back.

## What it does

- Level, pan, mute, solo, send level and send on/off, for every strip in the Mixer.
- Sends are matched by bus, not by slot.
- Channels are matched by full name. Renaming one breaks its link to scenes; duplicated
  names can only be told apart by their order.
- A channel the scene has that is no longer in the mixer is left alone.

## Limits

- Depends on how Logic labels its controls, so a Logic update can break it.
- A slider moves one step per write, so large moves travel, taking about 0.1 s.
- Input gain, EQ and plug-ins are not recalled.
- Grouped faders have not been tried.
- Scenes stored over Mackie or OSC should be stored again.
