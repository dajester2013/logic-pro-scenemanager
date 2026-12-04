# OSC links

**Neither has been tried against a running DAW.** The plugin offers the ones that fit the DAW
that loaded it.

## Ardour OSC

1. In Ardour: Preferences > Control Surfaces, tick **Open Sound Control (OSC)**. Leave the
   port at 3819.
2. In the plugin, choose **Ardour OSC**.

All tracks and busses plus the master. Sends are addressed directly, so they crossfade. Ardour
does not report send changes, so they are polled: allow a second or two after moving one with
the mouse. Based on Ardour 8.12's source. Sends are matched by position; the safe matrix has a
column for each one found. Send on/off is stored
and recalled; safing a send covers it. Only one OSC client per computer can be told apart by Ardour.

## Logic OSC

The plugin poses as one TouchOSC iPad (port 9000). Ported in part from logic-pro-mcp (see
`THIRD_PARTY.md`); the facts about Logic are that project's measurements and old forum posts.

1. Choose **Logic OSC**. The machine needs an active network connection.
2. Logic should ask whether "TouchOSC" may connect.

Logic shows 8 channels at a time, so the plugin steps the bank along the mixer to learn the
channels, and to reach each one it changes.

- **Store** walks the whole mixer first. Allow about a second for every 8 channels.
- Changes made in Logic outside the visible bank are not seen until the plugin goes there.
- Before writing, the channel name in that slot is checked. If it differs, the mixer is walked
  again and the current cue is fired again, so a fade starts over. Channels that share a name
  cannot be told apart. A moved channel is only noticed if the recall writes to a changed slot.
- Crossfades are smooth within one bank and step badly across several.
- Walking stops at the first bank with an empty slot. Waits are guesses.
- Pan and sends are on a second page. Sends 1 to 3 only: that is all the TouchOSC layout has.
  No send on/off.
- Master: level only. Its address has never been tried, and it only appears if Logic reports it.
- Where each bank starts is taken from `/1/track#1` when it is a sensible number, which also
  copes with a last bank that overlaps. Otherwise banks are assumed 8 apart, ending in blanks.
  What Logic really sends there is not known.
- A `dns-sd` process is started and deliberately left running, because removing it while
  connected is reported to crash Logic. Stop it only when Logic is closed:
  `pkill -f "dns-sd -P Snapshots"`

## Adding another DAW

One shared link (`plugin/osc/OscLink`) does the networking. Each DAW supplies a driver
(`core/osc/Driver.h`: its messages) and an `OscPlugin` (`plugin/osc/OscPlugin.h`: how to reach
it), listed in `plugin/osc/OscPlugins.cpp`. Its id must also be accepted in `core/Serialize.cpp`.
These are compiled in, not loaded separately.
