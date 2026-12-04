# OSC link

The plugin poses as eight TouchOSC iPads (`Snapshots1` to `Snapshots8`, ports 9000 to 9007). Ported from logic-pro-mcp (see `THIRD_PARTY.md`);
the facts about Logic are that project's measurements. **This port is untested.**

1. Choose OSC in the plugin. The machine needs an active network connection.
2. Logic should ask whether "TouchOSC" may connect, possibly once per device.
3. In Control Surfaces Setup, the eight should sit in one row, ordered 1 to 8 left to
   right, so that each shows the next 8 channels. Drag them into order if not.
4. Check that the plugin lists the right channels, then level, pan, sends 1 to 3, mute and solo on one channel.

## Limits

- 64 channels depends on Logic accepting eight devices from one machine and grouping
  them. **Nobody has been shown to have done this**; if it fails, expect 8 channels
  or duplicated banks.
- After restarting the plugin with Logic open, values may not be resent until they
  change. Move the bank away and back in that case.
- No insert bypass or plug-in parameters. Those apply to the selected track only and
  are not ported into scenes.
- Pan and sends are on a second page, so the plugin alternates pages while idle.
- Send addressing (`/2/send<send><strip>`) is inferred from the address list.
- A `dns-sd` process is started and deliberately left running, because removing it
  while connected is reported to crash Logic. Stop it only when Logic is closed:
  `pkill -f "dns-sd -P Snapshots"`
- If the machine's network address changes, quit Logic, stop that process and retry.
