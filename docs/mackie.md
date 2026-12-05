# Mackie Control link

**Not used on macOS**, where only [Accessibility](accessibility.md) is. This is the link for
other platforms.

The plugin emulates one Mackie Control and seven extenders (64 channels).
**None of this has been tried against Logic.** The protocol was written from general
knowledge, so check these in order.

1. Insert the plugin. On Windows, set up the ports first (see [windows.md](windows.md)).
2. In Logic's Control Surfaces Setup, see whether they are detected. If not, add one
   Mackie Control on `Snapshots 1` and seven Mackie Control Extenders on 2 to 8,
   ordered left to right. The plugin does not answer Logic's device detection.
3. Switch the surface to Global View so that every channel type is shown.
4. The channel count in the plugin should match your mixer, with correct names.
5. Move a fader, pan, mute and solo, then store and recall a scene.
6. Run **Scan channels**. Check the types, and that the surface shows every type
   again afterwards. The button numbers and that last step are the least certain part.
7. Save as Template and check the setup and scenes survive in a new project.

## Limits

- Level, pan, mute and solo only.
- Pan is read from the number on the surface's lower display row and set by turning
  the V-Pot, assuming one step per unit. Leave the surface in Pan assignment.
- Scenes, safes and recall scope follow a channel to its new position if its
  7-character name is unique. A duplicated name only matches if it has not moved;
  otherwise scenes skip it and safes stay at the old position. Renaming a channel
  breaks the link.
- A channel with a blank name is treated as absent.
- Only 64 channels. `kUnits` in `core/mcu/Mcu.h` changes that.
