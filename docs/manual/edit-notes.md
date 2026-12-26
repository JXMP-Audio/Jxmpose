# Edit Notes: correcting a vocal

Correct the pitch and timing of single notes of a vocal, bass or any other
single voice, without changing the original recording.

**Open it:** double-click an audio region (or *Region › Edit › Edit
Notes…*). The first time the recording is analysed (a ring shows the
progress); after that the result is remembered and the window opens at once.

With several takes below each other (`Shift+T`), double-click a take to open
all of it; the parts you picked from it get the changes, too. Double-click a
picked part to open only that part.

Every sung or played note is a blue blob on a keyboard grid with its pitch
line inside it. Sound without one clear pitch (drums, chords, consonants) is
grey and cut at its attacks: move, stretch or shift these parts like notes.
*Snap to Semitone* and *Correct Pitch* leave them alone.

| Do this | How |
|---|---|
| Change a note's pitch | drag it up or down (whole semitones; `Alt` = free) |
| Put it exactly on the semitone | double-click it, or *Snap to Semitone* for the selection or all notes |
| Move it in time | drag it sideways |
| Make it longer / shorter | drag its left or right edge |
| Split / merge | `S` splits the note under the mouse, `M` merges the selected notes |
| Nudge | `←` / `→` by 10 ms |
| Straighten wobbly pitch | *Correct Pitch…*: how much to pull to the semitone and how much drift to remove (vibrato stays) |
| Louder / softer, voice character | *Level* and *Formant* for the selected notes |
| How fast it slides into the next note | drag the round handle between two notes (left = quicker); double-click = as sung |
| Undo everything on a note | *Reset Pitch*, *Reset Timing* |
| Undo the last change | `Ctrl+Z` |

Every change is rendered in the background (a small ring in the corner) and
is one undo step. The notes are saved with the session. The analyses are
kept in the session's `analysis` folder; *Session › Clean-up › Clean-up
Unused Sources* moves the ones no region uses any more to the wastebasket.

---

[‹ Chords and scale](chord-track.md) · [Contents](README.md) · [Mixing ›](mixing.md)
