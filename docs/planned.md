# Planned features

Not built yet. Notes on how each might be done.

## Tempo in Ardour

Scene tempo is recorded and recalled in Logic only. Ardour's OSC has no tempo command, but
a Lua script running inside Ardour should be able to do it. This comes from reading its
source (current development code) and forum posts; nothing has been run.

**What the source shows**

- `Temporal.TempoMap.write_copy()`, `set_tempo(...)` and `TempoMap.update(...)` change the
  tempo; `TempoMap.read()` reads it. Wrapping the change in a reversible command makes it
  undoable.
- OSC has `/access_action`; Lua action slots are run with it as `LuaAction/script-N`.
- OSC has `/add_marker` and `/rename_marker`.
- Ardour's script environment loads OSC bindings.

**Design**

1. The user installs our script once and assigns it to an action slot.
2. GO: the plugin renames a dedicated marker to `snapshots set 96.5` and runs the slot.
3. Store: the plugin renames it to `snapshots get` and runs the slot; the script sends the
   tempo back to the plugin over OSC.

**To find out**

- Can an action script read marker names and send OSC?
- Is an empty slot or a missing script detectable, so the user can be told?
- With tempo changes in the session, edit the one at the playhead.
- Which Ardour versions have these calls.

Sources: [Lua tempo points](https://discourse.ardour.org/t/lua-add-points-tempo/112438),
[Lua class reference](https://manual.ardour.org/lua-scripting/class_reference/),
[osc.cc](https://github.com/Ardour/ardour/blob/master/libs/surfaces/osc/osc.cc),
[luabindings.cc](https://github.com/Ardour/ardour/blob/master/libs/ardour/luabindings.cc).

## Tap tempo from a controller

A hidden Tap Tempo parameter, assignable in Logic like Store and GO. Like the button, it
would set the project's tempo.

## Exact decimal tempo in Logic

Needs the tempo display's double-click editor, which Accessibility does not open. Doing it
by synthetic clicks needs screen control, which has been ruled out.
