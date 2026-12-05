# OSC links

**Not used on macOS.** Only Ardour is supported.

**Not tried against a running DAW.**

## Ardour OSC

1. In Ardour: Preferences > Control Surfaces, tick **Open Sound Control (OSC)**. Leave the
   port at 3819.
2. In the plugin, choose **Ardour OSC**.

All tracks and busses plus the master. Sends are addressed directly, so they crossfade. Ardour
does not report send changes, so they are polled: allow a second or two after moving one with
the mouse. Based on Ardour 8.12's source. Sends are matched by position; the safe matrix has a
column for each one found. Send on/off is stored
and recalled; safing a send covers it. Only one OSC client per computer can be told apart by Ardour.

## Logic

Removed: OSC never worked reliably with Logic. See [accessibility.md](accessibility.md).

## Adding another DAW

One shared link (`plugin/osc/OscLink`) does the networking. Each DAW supplies a driver
(`core/osc/Driver.h`: its messages) and an `OscPlugin` (`plugin/osc/OscPlugin.h`: how to reach
it), listed in `plugin/osc/OscPlugins.cpp`. Its id must also be accepted in `core/Serialize.cpp`.
These are compiled in, not loaded separately.
