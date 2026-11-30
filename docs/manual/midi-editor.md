# The MIDI editor

**Open it:** double-click a MIDI region. It opens in its own window, or in
the editor's bottom pane (*View › Show Editor Properties Box*). At the top
you switch between four views of the same notes:

## Key (piano roll)

Notes are bars on a keyboard grid: higher = higher pitch, longer = longer
note. Draw notes with `D`, select and move them with `G`/`E`.

| Do this | How |
|---|---|
| Transpose the selected notes | `↑` / `↓` (semitone), `Alt+↑` / `Alt+↓` (octave) |
| Move earlier / later | `←` / `→` (`Alt`: finer) |
| Louder / softer (velocity) | `Ctrl+↑` / `Ctrl+↓` |
| Make longer / shorter | `.` / `Ctrl+.` (end), `,` / `Ctrl+,` (start) |
| Quantize to the grid | `Q` |
| Split / join notes | `S` / `J` |
| Duplicate | `Ctrl+D` |
| Select next / previous note | `Tab` / `Ctrl+Tab` |
| Edit velocities / channels in a dialog | `V` / `C` |
| Stop all stuck notes | ``Ctrl+` `` |

## Drum

One row per drum sound, named after the General MIDI drum map (Kick,
Snare, Hi-Hat …). It shows the sounds the region uses, or the whole drum map
with *All Drums*. `Alt`+mouse wheel changes the row height. Hits are
diamonds; draw them with the Draw tool (`D`).

![The Drum view](images/drum-editor.png)

## Score

Music notation, styled like MuseScore: A4 pages (or one continuous sheet),
the region name as the title, an input bar above and a status bar below.
Triplets, two voices, key signature, chord symbols, dynamics (pp–ff),
hairpins, accents and staccato are worked out from the MIDI.
Drum regions are shown as drum notation.

**Writing notes:** press `N` (note input; a cursor shows where notes go),
pick a value with `3`–`7` (16th … whole note, `.` dotted, `Ctrl+3`
triplet, `Ctrl+5` quintuplet), then type the letter `A`–`G`. `Shift+A`–`G`
adds a note to the chord, `0` writes a rest, `Alt+2`–`9` adds an interval
above, `T` ties. A click puts a note there; `Esc` leaves note input.

**Changing notes:** click to select (`Ctrl` adds, `Shift` selects a range,
drag lassoes), `↑`/`↓` transpose (`Ctrl`: octave, `Alt+Shift`: diatonic),
`+` / `-` / `=` sharp / flat / natural, a value key `3`–`7` changes the
length, `Q`/`W` halve/double, `R` repeats, `Delete` removes. See the
[shortcut list](shortcuts.md#score-notation) for all keys.

## Chord Pads

Sixteen pads with chords, a circle of fifths and a chord lane: write chord
progressions without knowing music theory.

![Chord Pads: pads, the keyboard and the circle of fifths](images/chord-pads.png)

1. **Pick a key and scale** (e.g. *C* and *Major*, or *A* and *Minor*). The
   pads fill with the chords of that key: the bottom row with the basic
   triads (I, ii, iii …) and two colours of the tonic, the top row with
   seventh chords. Each pad shows its degree.
2. **Hold a pad** to hear it on the track's instrument.
3. **Write it:** drag the pad into the notes or onto the chord lane, or
   select it and click *Insert at Playhead*. The chord length is chosen
   above the pads (1/1 … 1/8).
4. **The circle of fifths** turns to the chord you heard last and colours
   the chords that fit next: **green** best, **yellow** good, **orange**
   possible. Click a chord on the circle to hear it, drag it onto a pad or
   into the notes.
5. **Edit a pad:** select it and click *Edit Chord*: root, type (Maj, Min,
   Dim, Aug, Sus2, Sus4, 5), tension (6, 7, maj7, 9, 11, 13, 6/9 …),
   bass note, inversion and octave.

In this view the piano roll becomes a **chord lane**: notes that start
together show as one block named by their chord. Drag blocks to move them,
their edges to change the length (`Shift`: finer), `Delete` removes,
`←`/`→` step through the chords and play them, `Ctrl+C`/`X`/`V` copy, cut,
paste (at the mouse), `Ctrl+D` duplicates, drag on empty space to select
several, `Ctrl`+wheel zooms. The key you set is remembered per region.

---

[‹ Editing in the timeline](editing.md) · [Contents](README.md) · [Edit Notes: correcting a vocal ›](edit-notes.md)
