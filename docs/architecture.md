# Architecture

## Layout

| Path | What is in it |
|---|---|
| `core/` | Plain C++17, no JUCE: the show model, crossfade engine and save format |
| `core/ax/` | The parts of the Accessibility link that can be tested without Logic |
| `core/mcu/`, `core/osc/` | Mackie Control and OSC protocols |
| `plugin/` | The JUCE plugin: processor, editor, safe matrix, control MIDI port |
| `plugin/ax/`, `plugin/mcu/`, `plugin/osc/` | One link each |
| `preview/` | The editor on made-up data |
| `tests/` | Tests for `core/` |

## Pieces

- **Show** (`core/Model.h`): scenes, cue list, safes, channel names and types. Values are
  normalised to 0..1 and keyed by `ParamId` (strip, kind, index).
- **Engine** (`core/Engine.h`): recalls a scene and runs its crossfade, sending each value
  through a callback. `immediate()` says the recall has no fade time. A value the user
  changes during a fade drops that control out of it.
- **Link** (`plugin/Link.h`): a way of reaching the mixer. It takes values (`send`, or
  `sendJump` for a recall with no fade) and reports what it sees as `LinkEvent`s.
- **Processor** (`plugin/Processor.cpp`): owns the show, engine and link, and runs them from
  one timer.
- **Save format** (`core/Serialize.cpp`): versioned text, stored as the plugin state.

## Channel identity

Scenes remember each channel's name. `follow()` finds where it is now, and a channel that
cannot be identified is left alone. The Accessibility link gives each name a permanent strip
id (`Show::known`), so hiding and showing channels does not renumber them.

## The Accessibility link

`plugin/ax/AxLink.cpp`. Every Accessibility call waits for Logic, so all of them happen on the
link's own thread, never while the processor's lock is held. The processor hands over wanted
values; the thread works through them and queues events for the next timer tick.

Its loop does one of these each time round:

1. Switch the Mixer to All (before a Store, a write, or the first reading).
2. Put the user's view back once there is nothing left to do.
3. Read every strip (about once a second when idle, and for a Store).
4. Move each waiting control one step, so that they travel together.

`core/ax/Step.h` holds the stepping rule and the fader's position-to-dB table.

## Adding a link

Derive from `Link` and create it in `Processor::selectLink`. For another DAW over OSC, see
[osc.md](osc.md).
