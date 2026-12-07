# Recording

## Audio (voice, guitar …)

1. Select the track's input: when adding one mono or stereo track, with
   *Input* in the dialog (*Automatic* picks one for you); later, or when
   adding several tracks at once, in the Inspector (*Routing*).
2. **Arm** the track: its red record button in the track header.
3. Play and check the level in the track's meter: loud, but never touching
   the top.
4. Start recording: `Shift+R` (arm the transport) and `Space`, or
   `Shift+Space` (record and play at once). **Numpad `*`** arms the
   selected tracks and records in one press; press it again to stop.
5. Stop with `Space`. The new recording appears as a region.

Recording over an existing recording keeps both (*Layered* in the transport
bar): the newest is on top, older takes stay underneath.

## MIDI (keyboard, virtual instrument)

Plug in a MIDI keyboard, create a MIDI track with an instrument and arm it;
what you play is heard right away and recorded like audio. Without a
keyboard, *Window › Virtual Keyboard* (`Alt+K`) plays notes from the
computer, or draw them in the [MIDI editor](midi-editor.md).

## Metronome (click)

- `Shift+C` turns the click on and off (also the metronome button in the
  transport bar).
- Right-click the metronome button for its settings (sound, level, count-in).
- `Shift+>` records with a count-in, `Shift+<` with pre-roll.
- **Where does the click play?** It follows the Master output: whatever
  output Master plays to, the click plays there too, unless you route it
  yourself. To route it yourself: *Window › Audio Connections*
  (`Alt+Shift+A`), tab *JXMPOSE Misc*, row **Click**: click
  the squares of the outputs you want. Your choice is remembered.

## Punch in / out

Re-record only a part: set the punch range (`Ctrl+,` start, `Ctrl+.` end),
turn on **Punch** (`8` or *In*/*Out* in the transport bar) and record;
only the part inside the range is replaced.

---

[‹ Playing and moving around](playing.md) · [Contents](README.md) · [Editing in the timeline ›](editing.md)
