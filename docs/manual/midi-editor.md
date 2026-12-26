# The MIDI editor

**Open it:** double-click a MIDI region. It opens in its own window, or in
the editor's bottom pane (*View › Show Editor Properties Box*). At the top
you switch between three views of the same notes:

## Key (piano roll)

Notes are bars on a keyboard grid: higher = higher pitch, longer = longer
note. Draw notes with `D`, select and move them with `G`/`E`.

The two sliders on the right set the **height** of the rows (↕, also
`Alt`+mouse wheel) and the **length**, the zoom in time (↔, also `Ctrl`+mouse
wheel). The button below them shows the whole region.

Settings you need less often are in the **⋯** menu at the top right: MIDI
channel, length and velocity of new notes, which region(s) to edit, note
colours, zoom focus and *Follow Playhead*. **A** shows automation lanes.

With *Key Enforcement › Show notes-in-scale in MIDI backgrounds* in the track's
menu, rows outside the scale are darker. When the scale of the song changes
inside the region, the rows change there, too.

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
with *All Drums*; sounds without a hit are greyed out. Hits are diamonds, the
harder the more solid; draw them with the Draw tool (`D`). Every other beat is
shaded.

![The Drum view](images/drum-editor.png)

## Score

Music notation, styled like MuseScore: A4 pages (or one continuous sheet),
the region name as the title, an input bar above and a status bar below.
Triplets, two voices, dynamics (pp–ff), hairpins, accents and staccato are
worked out from the MIDI. Drum regions are shown as drum notation.

**Chord symbols** above the staff are the chords of the song, from the
[Chords row](chord-track.md), whatever the notes of the region are. A chord
that sounds already when the region starts is written at its start.

**Key signature:** when the song has scales, the score follows them, also when
the scale changes inside the region: a double bar line, naturals for what no
longer counts, then the new signature. When that falls on a new line, it is
announced at the end of the line before. A signature changes at a bar line, so
a scale that starts inside a bar shows from the next bar on. Relative keys such
as C major and A minor have the same signature. Without a scale the key is
worked out from the notes.

**Playback:** a red line shows the playhead, and during playback the notes at it
are red. The score scrolls along when *Follow Playhead* is on (in the **⋯** menu
of the Key view).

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

The chords and the scale belong to the song: see [Chords and scale](chord-track.md).

---

[‹ Editing in the timeline](editing.md) · [Contents](README.md) · [Chords and scale ›](chord-track.md)
