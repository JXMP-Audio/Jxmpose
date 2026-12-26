# Chords and scale of the song

Write chord progressions without knowing music theory. The chords and the
scale belong to the **song**, not to a track: they have two rows above the
tracks, next to *Tempo* and *Time Signature*. A **Chord Player** on a MIDI
track turns the chords into notes for the instrument after it.

## The two rows

Right-click the row names to show or hide **Scale** and **Chords**, like the
other rulers. Positions are in bars and beats: both follow tempo changes.

**Scale** – each entry is a root and a scale, valid until the next one.

- The **+** button adds a change at the playhead, a double-click on empty
  space adds one there, a double-click on an entry edits it.
- Drag moves an entry, `Delete` removes it.
- The chord pads, the key signature of the score and the scale rules of the
  MIDI tracks follow it. Without an entry the song counts as C major, and the
  score works out its key signature from the notes.
- A track with its own scale (*Scale…* in the track's menu) keeps that.
- *Session Properties › Scale & Tuning* edits the entry at the start.

**Chords** – a block for each chord, C, Am7, G/B.

- The **+** button adds a chord at the playhead, a double-click on empty space
  adds one there: the first chord of the key, one bar long. The chord editor
  opens with it. A double-click on a block opens it, too.
- Drag moves a block, its edges change the length, `Delete` removes it.

Copying, moving, inserting and deleting sections of the song takes the chords
and scale changes along. So do *Insert Time* and *Remove Time* when they move
the markers too.

## Hear the chords: the Chord Player

In the mixer, right-click the inserts of any track or bus (not the master) ›
**New Chord Player**. It goes where you clicked, like a plugin, and you can
drag, copy, bypass and remove it like one. Its notes are added to the MIDI at
that place; where there is only audio, it adds a MIDI channel.

It plays the instruments and MIDI effects **after** it, so put it above the
instrument. With nothing after it that takes MIDI, its notes go to the track's
MIDI output. A track can have several, for example with different octaves, and
as many tracks as you like can play the same chords.

Double-click it for its **MIDI channel**, **Velocity** and **Octave**, and for
**Render Chords to MIDI**.

When no track has one, the chord editor says so and offers to add a MIDI track
with an instrument and a Chord Player.

## The chord editor

Double-click the **Chords** row. On top are the chords of the whole song, under
them the chord editor with two tabs; it opens on Chord Pads. At the top of both
tabs: the selected chord in big letters with its notes, the **Length** of a
written chord (1/1 … 1/8) and **Insert at Playhead**. The pads are heard
through the first Chord Player that is not bypassed.

### Chord Pads

![The chord editor: the chords of the song, Chord Pads below](images/chord-track.png)

Sixteen pads: the lower row with the triads of the key (I, ii, iii …) and two
colours of the tonic, the upper row with seventh chords. Each pad shows its
degree.

1. **Pick a key and scale** (e.g. *C* and *Major (Ionian)*). The pads fill
   with the chords of that key; *Fill Pads from Key* puts them back after you
   changed some. This is the scale of the song at the selected chord. When the
   playhead passes a scale change, the pads take the new scale. Changing it
   here changes the Scale row.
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

## The chords in the editor

Each chord is a block. Drag blocks to move them, their edges to change the
length (`Shift`: finer), `Delete` removes, `←`/`→` step through the chords and
play them, `Ctrl+C`/`X`/`V` copy, cut, paste (at the mouse), `Ctrl+D`
duplicates, drag on empty space to select several, `Ctrl`+wheel zooms, a
click on the ruler moves the playhead. `Ctrl+Z` undoes.

## Render Chords to MIDI

In the window of the Chord Player, or right-click the track's name › **Render
Chords to MIDI**: a new MIDI track appears under it with the same instrument
and the chords as plain notes, ready to edit note by note. The Chord Player is
bypassed, so the chords do not sound twice.

## Sessions with chord tracks

Older sessions had chord tracks. When you open one, the chords of its first
chord track move to the Chords row and the track gets a Chord Player, so it
sounds as before; further chord tracks get their chords as MIDI notes. The
session as it was is kept as a snapshot, *… (with chord tracks)*, when you
save.

---

[‹ The MIDI editor](midi-editor.md) · [Contents](README.md) · [Edit Notes: correcting a vocal ›](edit-notes.md)
