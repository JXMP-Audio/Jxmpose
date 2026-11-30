# The chord track

Write chord progressions without knowing music theory. A chord track holds
**chords**, not notes: on the timeline you see blocks named C, Am7, G/B, and
while playing the track turns them into notes for its instrument.

## Add one

*Track › Add Track, Bus or VCA…* → **Chord Tracks**. It works like a MIDI
track: put a VST instrument on it, or send its MIDI out to a bus or another
track. A chord track does not record.

Draw a region on it with the pencil (`D`), like a MIDI region. Move, copy,
split, trim and mute chord regions as any other region.

## The chord editor

Double-click a chord region: the **Chord Editor** opens in its own window, or
in the editor's bottom pane when that is open (*View › Show Editor Properties
Box*; then a click on the region is enough). On top is the **chord row** of
the region, under it the chord editor with two tabs; it opens on Chord Pads.

Above the chord row: the **MIDI channel** and the **Velocity** of the notes the
chord track plays (also used by Render Chords to MIDI). At the top of both tabs: the selected chord in big letters with its notes,
the **Length** of a written chord (1/1 … 1/8) and **Insert at Playhead**.

### Chord Pads

![The chord editor: the chord row, Chord Pads with the coloured bars after C](images/chord-track.png)

Sixteen pads: the lower row with the triads of the key (I, ii, iii …) and two
colours of the tonic, the upper row with seventh chords. Each pad shows its
degree.

1. **Pick a key and scale** (e.g. *C* and *Major (Ionian)*). The pads fill
   with the chords of that key; *Fill Pads from Key* puts them back after you
   changed some. The key is remembered per region.
2. **Hold a pad** to hear it.
3. **Write it:** double-click the pad (it goes after the last chord), drag it
   into the chord row, or click *Insert at Playhead*.
4. **The coloured bar** at the bottom of a pad shows how well it follows the
   chord you heard last: **green** best (the root moves a fourth or a fifth:
   C → F, C → G, Dm → G), **yellow** good (two shared notes, C → Am, or a whole
   step, F → G), **orange** possible (one shared note). A seventh chord such as
   G7 wants to go to C; a diminished chord a half step up (B° → C).

*Edit this chord* opens the second tab for the selected pad.

### Edit Chord

- **The keyboard** at the top shows the notes of the chord (the extra bass
  note in orange). Click it to hear the chord, double-click to add it after
  the last chord.
- **Chord:** the root, the quality (Maj, Min, Dim, Aug, Sus2, Sus4, 5) and
  added notes (6, 7, maj7, 9, 11, 13, altered …).
- **Bass & voicing:** an extra bass note (slash chord, e.g. G/B), the
  inversion and the octave.
- **Circle of fifths:** majors on the outer ring, their relative minors in
  the middle, diminished chords inside. The chord you heard last is blue
  with a white edge, the others are coloured by how well they follow it.
  Click a chord to put it on the selected pad and hear it, drag it onto a pad
  or into the chord row.

## The chord row

Each chord is a block. Drag blocks to move them, their edges to change the
length (`Shift`: finer), `Delete` removes, `←`/`→` step through the chords and
play them, `Ctrl+C`/`X`/`V` copy, cut, paste (at the mouse), `Ctrl+D`
duplicates, drag on empty space to select several, `Ctrl`+wheel zooms, a
click on the ruler moves the playhead. `Ctrl+Z` undoes.

## Render Chords to MIDI

Right-click the chord track's name › **Render Chords to MIDI**: a new MIDI
track appears under it with the same instrument and the chords as plain
notes, ready to edit note by note. The chord track is muted, so the chords
do not sound twice.

---

[‹ The MIDI editor](midi-editor.md) · [Contents](README.md) · [Edit Notes: correcting a vocal ›](edit-notes.md)
