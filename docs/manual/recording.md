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

## Several takes, one good performance

Record the same part several times, over itself or with the loop on (`L`):
every pass is a take. Then put the best parts together:

1. Select the track and press `Shift+T`. Its takes are shown below each other,
   the newest on top.
2. With the Grab tool (`G`), drag over the part of a take you like. It appears
   in the top row, and that is what you hear. The parts of the takes that are
   heard are bright, the rest is dark.
3. Changed your mind? Drag over another take at the same place. The takes
   themselves are never cut, and `Ctrl+Z` works as always.
4. `Shift+T` again shows the track in one row.

- Where you picked nothing, the newest take is heard. Delete a part in the top
  row to get back to that.
- The parts are joined with a short crossfade, so there are no clicks.
- With *Snap* on, the ends snap to the grid; turn it off (`4`) to pick freely.
- A new recording is heard at once: it replaces what was picked at that place.
- The parts in the top row are ordinary regions (move, trim, Edit Notes). They
  are copies: a later change to a take does not change them.
- While the takes are shown, dragging a take picks from it. To move a take,
  go back to one row first.
- This is for audio tracks.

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
