# Mixing

## The mixer

Open it with **Mix** in the transport bar or `Alt+M` (again: back to the
editor). Every track is a vertical **strip**: input and plugins at the top,
then the channel strip, sends, pan, the **fader** with its meter, and the
name at the bottom in the track colour. Sections fold open and closed with
their headers (remembered). The mixer sidebar has tabs for *Visibility*,
*Groups*, *Plugins* and *Templates*, and *Mixer Scenes* (store and recall
whole mixer settings).

![The mixer](images/mixer.png)

### The small mix in the editor

The editor's bottom panel (*View › Show Editor Properties Box*, `Shift+P`)
shows a small mix while no region is selected: name, **M**, **S**, fader and
meter of every track, with the Master at the right. The two numbers below are
the fader and the highest peak so far (click it to reset). Select a region and the
panel shows that region's editor; click an empty place to get the mix back.

## Adding plugins (effects and instruments)

- **Plugins** tab in the right zone of the editor, or in the mixer sidebar:
  type to search (from the first letter), **double-click** a plugin to put
  it on the selected tracks, or **drag** it onto a track's insert slot.
- Double-click a plugin in a track to open its window. Right-click for
  bypass, presets and removal.
- JXMPOSE's own plugins and the bundled ACE plugins open as hardware-style
  panels: drag or scroll a knob (`Shift`: fine), double-click resets it,
  `Ctrl`+middle-click learns a MIDI controller. *Edit with generic
  controls* in the right-click menu shows plain sliders.

### Your other plugins (VST3, LV2)

JXMPOSE looks for plugins in the usual places: on Linux VST3 in `~/.vst3`,
`/usr/lib/vst3` and `/usr/local/lib/vst3`, LV2 in `~/.lv2` and `/usr/lib/lv2`;
on Windows VST3 in `C:\Program Files\Common Files\VST3`.
New or updated plugins are scanned when JXMPOSE starts (a short window shows
the progress), so a plugin you install with JXMP Center, for example
PatchCore or JX808, is there the next time you start JXMPOSE.

- Started JXMPOSE before installing the plugin? *Window › Plugin Manager ›
  Discover New/Updated* finds it without a restart.
- Plugins somewhere else: add the folder in *Preferences › Plugins*.
- A plugin that crashed or hung during the scan is skipped and marked in the
  Plugin Manager; fix it there and scan again.

## Channel strip: Gate, EQ, Comp

Every track has **Gate**, **EQ** and **Comp** buttons in the Inspector (and in
the mixer strip). The first click adds the module, later clicks switch it on
and off; right-click to edit or remove it. The EQ shows its curve
(double-click it for all bands), the compressor shows how much it
reduces the level.

**Compare EQs:** right-click the EQ curve and choose another track. Both
spectra are drawn behind the curve, and frequencies where both are loud
(e.g. kick drum and bass) are marked **red**: cut one of them there.

## Quick Controls

Eight knobs per track in the Inspector. They control the first settings of
the track's instrument; right-click a knob to assign any setting of any
plugin on the track. `Ctrl`+middle-click a knob and move a knob on your MIDI
controller to link them.

## Freeze: instruments and effects that need too much CPU

The **snowflake** button on a track plays the whole track into an audio file,
with its instrument and effects, and then plays that file instead. The
instrument and those effects stop using the CPU. It works on MIDI tracks with
an instrument and on audio tracks with effects. A window shows how many % are
done; *Cancel* leaves the track as it was.

A frozen track shows one grey waveform instead of the notes or regions. **Click
the snowflake again** (or right-click the waveform › *Unfreeze*) to get
everything back exactly as it was.

- Volume, pan, mute, solo, sends and plugins after the fader still work live.
- Notes, regions, recording and the plugin list are locked until you unfreeze.
- If the notes or regions change anyway (undo, another tempo), the track
  unfreezes by itself, so you never hear an old version. Freeze it again when
  you are done.
- Changed plugin automation is heard only after you unfreeze.
- A send, or an effect with a connected sidechain, before the fader stays live,
  and so does everything after it.
- Clips on the Cue page of a frozen track are silent.
- Frozen tracks stay frozen when you save and reopen the session.
- The audio files stay in the session after unfreezing, because an older
  snapshot may need them. *Session › Clean-up › Clean-up Unused Sources*
  removes the ones nothing uses.

There is no snowflake when there is nothing to freeze: an audio track without
effects, or a MIDI track that sends its notes to another track.

## Loudness: the Meter tab

The **Meter** tab in the right zone shows the master level (peak) and the
**loudness** (LUFS: momentary, short-term, integrated, loudness range, true
peak). Set the target loudness (*Preferences › Metering*, default
−14 LUFS for streaming). The difference from the target is shown in colour:
orange too quiet, green on target, red too loud.

---

[‹ Edit Notes: correcting a vocal](edit-notes.md) · [Contents](README.md) · [Bundled plugins ›](plugins.md)
