# ChannelStrip

`Source/UI/ChannelStrip.{h,cpp}` — the per-channel vertical strip rendered in the MIXER view. One per logical strip (stereo pairs collapse to one).

## Description

A `juce::Component` that paints the strip background wash, header (colour swatch, name, REC/MON/MUTE/SOLO toggles), routing combos, fader + dB ruler, pan knob(s), peak meter and the Edit Group badge. Mutates `TrackState` directly for fast state, and uses callbacks for actions that need engine-level effects (rename, colour, gain, pan, routing).

## When to use

Always one per logical strip in the MIXER view. Stereo pairs use a single `ChannelStrip` with `pairState` set to the R channel's `TrackState`.

## Variants

| Variant | How it's distinguished | Visual |
|---|---|---|
| Mono | `pairState == nullptr` | Single pan knob centred under fader |
| Stereo pair | `pairState != nullptr` | Two pan knobs (L + R), independent; they are the pair's image and never reach or follow an edit group |
| Edit-group member | `state.editGroup.load() >= 0` | "EG N" warm-amber chip |

## Constructor

```cpp
ChannelStrip (int index, TrackState& state,
              ColourCallback onColourPicked  = {},
              NameCallback   onRename        = {},
              FloatCallback  onGainDb        = {},
              FloatCallback  onPan           = {},
              IntCallback    onInputRouted   = {},
              IntCallback    onOutputRouted  = {},
              TrackState*    stereoPartner   = nullptr,
              FloatCallback  onPanR          = {});
```

| Param | Type | Required | Notes |
|---|---|---|---|
| `index` | `int` | yes | 0-based physical strip index (matches `Track_NN.wav` numbering minus 1) |
| `state` | `TrackState&` | yes | Strip's mutable state. Atomics read/written by both UI and audio thread |
| `onColourPicked` | `std::function<void(Colour)>` | no | Fires when the engineer picks a colour in the swatch popup. The host colours every selected strip only when this strip is part of a multi-selection; otherwise this strip alone |
| `onRename` | `std::function<void(String)>` | no | Fires when the inline name editor commits |
| `onGainDb` | `std::function<void(float dB)>` | no | Fires on fader move. Host typically broadcasts to edit-group peers |
| `onPan` / `onPanR` | `std::function<void(float)>` | no | Pan -1..+1. The host sends a mono strip's pan to the group's mono strips only; a stereo strip's knobs move that strip alone |
| `onInputRouted` / `onOutputRouted` | `std::function<void(int)>` | no | Hardware channel index, or -1: no signal on an input, the master on an output |
| `stereoPartner` | `TrackState*` | no | When set, treats this as a stereo pair |

## Public methods

| Method | Purpose |
|---|---|
| `setMenuCallbacks(...)` | Wires delete / add / link-stereo handlers for the right-click menu |
| `setAvailableInputs(int n)` / `setAvailableOutputs(int n)` | Populates the routing combo entries when the device topology changes |
| `refreshRoutingSelection()` | Re-reads `TrackState`'s routing atomics; called on the 10 Hz timer to mirror PATCH-view changes |
| `refreshAppearance()` | Re-reads name + colour; cached against `lastAppliedColour` so repeat ticks are no-ops |
| `setSelected(bool)` / `isSelected()` | Multi-select highlight. Engineer toggles via shift/cmd-click |
| `onAfterArmedToggle` etc. | Optional callbacks fired AFTER local state mutation. Host uses them to broadcast to edit-group peers |

## States

The host wires `canOpenColourPicker` the same way: the swatch picker is modal and would stand in front of STOP, so it refuses during a take ("Colours wait until the take has stopped"), and a picker already open closes for a take keeping the colour already applied. The host wires `canChangeArm` to recording eligibility. If a take is active (local or daemon), an arm click is refused and the toggle is restored to the actual state, and the status line says "Stop recording before changing record arms", as the EDIT row's R does (2026-12-05); `onAfterArmedToggle` is not a way to bypass this guard. The recorder independently freezes capture participation at take start. Before a track-count shrink, the host condemns strips, edit rows and floating meters before releasing `TrackState` references. A condemned strip never comes back: `condemnAllStrips` sets `lastTrackCount = -1`, so the next tick rebuilds the strips even when a refused session open left the count unchanged.

| State | Visual | Behaviour |
|---|---|---|
| Default | Strip wash in personality colour, neutral chrome | Hover lift on `mouseEnter` |
| Hovered | ~6 % brightness lift on the wash + brighter edge | `mouseEnter` flips `hovered = true` and repaints; `mouseExit` reverts |
| Selected | 2 px `accentSolo` outline overlay | Set via `setSelected(true)`; host manages the selection set |
| Armed (REC on) | "R" fills `armFill`; while a take rolls it lifts to `armRollFill` (`setTakeRolling`). Nothing else on the strip lights or moves, and the spine keeps the channel colour (2026-11-17) | Audio-thread signal-arm path is independent of paint state |
| Monitoring | "I" button glows `accentPlay` | Drives meter when not playing/recording |
| Muted | "M" button glows `brandOrange`; lane content dimmed | |
| Soloed | "S" button glows `accentSolo` | Other strips' mute behaviour controlled by engine |
| Input lost | Red outline, red header band, INPUT LOST under the input (`setInputAlarm (stripalarm::Level::Lost)`) | Static and repaints only on a change; clears on recovery or at the end of the take |
| No signal yet | Amber NO SIGNAL tag (`stripalarm::Level::NoSignal`) | A lost input on the same strip outranks it |

## Tokens used

- **Colours**: `brand::stripColour(index)` for personality wash, `brand::accentRecord` / `accentPlay` / `accentSolo` / `brandOrange` for signal state, `brand::accentVS` for Edit Group chip
- **Typography**: `brand::type::caption()` for label text, `brand::type::channelName()` for the strip name
- **Spacing**: `brand::space::xs` / `sm` / `md` between buttons and groups; some literal pixels still in the layout (audit TODO)
- **Radius**: `brand::radius::sm` for chips, `brand::radius::md` for the swatch
- **Alpha**: `brand::alpha::dimmed` for the swatch outline sheen

## Level readouts

The value label under the fader opens on a double-click (`FineFader::editOnDoubleClick`); Return applies, a click elsewhere cancels, and text with no number keeps the level (see [FineFader](FineFader.md)). On a stereo strip the dB readout shows the louder half and `CLIP xN` adds both halves' counts, as the meter does: a clip on R is a clip on the strip.

## Stereo and input detection

Stereo-link requests go through the host/engine, which refuses overlapping pairs. Explicit input None (`-1`) survives session restore. Auto-arm uses `TrackState::inputPeak`, not the display meter's mixed input/playback peak; a signal on either stereo half arms both when capture and LOCK permit it. Fader changes, including MCU changes addressed to the right half, must use engine gain setters to keep linked behavior consistent.


## Undo and FFT ownership

The host coalesces completed mixer gestures into undo snapshots. Registering the
initial action records the already-applied state without replaying every strip's
persistent setters; real undo/redo still applies the snapshot. This is distinct
from the strip's immediate value update.

The strip's 10 Hz timer releases `fftBlockReady` so the audio thread can publish
its next snapshot. The soundcheck report reads that snapshot on the same thread,
through `SpectrumBands.h`; reading the producer-owned buffer while false is invalid.

## Right-click menu

Surfaces the per-strip actions that don't fit in the strip header: Rename, Add channel, Delete channel, Link/Unlink stereo pair, Change/Reset colour, Reset name, Send to STREAM bus, Mute physical output, Assign to Edit Group submenu. Link and Unlink are refused, on the status line, when either strip already has audio, unless the change puts the strips back on their take files' layout (`AudioEngine::stereoLinkRefusal`, 2026-12-05).

The strip hears presses on its controls because it listens to each CHILD (`child->addMouseListener (this, true)` in the constructor), never to itself: JUCE hands a component's own listeners every event it just had, so a self-listener ran `mouseDown` twice for a press on the strip's own area (a Shift/Cmd-click toggled the selection back; a right-click opened two menus, 2026-12-05). A child added after the constructor must be registered the same way. One press on the strip background toggles the selection once, and one right-click opens one menu. STREAM-send and physical-output-mute state are session-authoritative: they persist in `session_mix.json`, reset on session replacement, and participate in mixer undo like the visible fader/pan/mute controls.

## Accessibility

- **Keyboard**: not yet wired; strips are mouse-driven for now. Multi-select via shift/cmd-click; deselect with Esc.
- **Tooltips**: every button + combo has a `setTooltip` call; engineers see hover help for `R`/`I`/`M`/`S`/routing combos/pan/dB readout.

## Do's and Don'ts

| ✅ Do | ❌ Don't |
|---|---|
| Read `TrackState` atomics for fast UI mirroring | Block the audio thread by holding a UI lock while audio reads |
| Wire `on*Toggle` callbacks for edit-group broadcast | Mutate `state.editGroup` from inside ChannelStrip (host owns persistence) |
| Listen to `onToggleSelection (additive)` for shift/cmd-click | Implement multi-select inside the strip — host owns the selection set |
