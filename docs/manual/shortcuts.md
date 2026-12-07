# Keyboard shortcuts

Modifier keys: `Ctrl`, `Alt`, `Shift`. Single letters work when the mouse
is over the editor (not while typing in a text field). Shortcuts marked **★**
are JXMPOSE's own.

## Project and windows

| Key | Action |
|---|---|
| `Ctrl+N` / `Ctrl+O` / `Ctrl+Shift+O` | new session / open / recent sessions |
| `Ctrl+S` / `Ctrl+Shift+S` | save / save a snapshot |
| `Ctrl+Shift+N` | add tracks, busses or VCAs |
| `Ctrl+I` | import audio files |
| **★** `Ctrl+Alt+Shift+E` / `Ctrl+E` / `Alt+Shift+E` | export / quick export / stem export |
| **★** `Alt+E` | editor |
| `Alt+M` | switch between editor and mixer |
| `Alt+R` | recorder window |
| `Alt+C` | cue grid (clip launcher) |
| `Alt+B` | meterbridge |
| `Alt+K` | virtual MIDI keyboard |
| `Alt+Shift+A` / `Alt+Shift+M` | audio / MIDI connections |
| `Ctrl+Alt+F` / `Ctrl+Shift+F` | maximise editor / mixer |
| `Ctrl+Q` | quit |

## Transport

| Key | Action |
|---|---|
| `Space` | play / stop |
| `Shift+Space` | record and play |
| `Shift+R` | arm recording |
| **★** Numpad `*` | arm the selected tracks and record (again: stop) |
| **★** `Shift+C` | metronome on / off |
| `Shift+>` / `Shift+<` | record with count-in / with pre-roll |
| `Home` / `End` / `Return` | go to start / end / start |
| `Shift+←` / `Shift+→` | rewind / fast forward |
| `←` / `→` | playhead to the previous / next grid line |
| `P` | playhead to the mouse |
| `L` | loop on / off |
| `7` | auto return on / off |
| `8` | punch on / off |
| `A` | solo the selected tracks |
| `Ctrl+F` | follow the playhead |
| ``Ctrl+` `` | MIDI panic (stop all notes) |

## Tools

| Key | Tool |
|---|---|
| `G` | Grab |
| `R` | Range |
| `C` | Cut |
| `T` | Warp (stretch) |
| `Y` | Grid |
| `D` | Draw |
| `E` | Content (edit inside regions) |
| `3` | Smart mode on / off |
| `1` / `2` | cycle edit mode / edit point |
| `4` / `5` / `6` | snap on/off, finer / coarser grid |

## Editing

| Key | Action |
|---|---|
| `Ctrl+Z` / `Ctrl+R` (`Ctrl+Y`) | undo / redo |
| `Ctrl+C` / `Ctrl+X` / `Ctrl+V` | copy / cut / paste |
| `Delete`, `Backspace` | delete |
| `Ctrl+D` / `Alt+D` | duplicate / duplicate several times |
| `S` | split |
| `J` / `K` | trim start / end to the edit point |
| `Ctrl+J` / `Ctrl+K` | trim to the previous / next region |
| `H` | play the selected region |
| **★** `Shift+T` | show the [takes](recording.md#several-takes-one-good-performance) of the selected tracks |
| `Ctrl+A` / `Ctrl+Shift+I` | select all / invert the selection |
| `U` / `Ctrl+U` | select within / between the cursors |
| `Alt+0` / `Alt+3` / `Alt+4` / `Alt+5` / `Alt+6` | opaque, normalize, reverse, quantize, boost gain |
| `M` | add a cue marker to the region |
| **★** `Shift+Delete` | remove the selected tracks |

## View and markers

| Key | Action |
|---|---|
| `=` / `-` | zoom in / out |
| `Z` / `Shift+Z` | zoom to the selection / back |
| `Ctrl+Shift+_` | zoom to the whole session |
| `F` | fit the selected tracks |
| `Tab` / `Ctrl+Tab` | add / remove a marker at the playhead |
| `Q` / `W` | jump to the previous / next marker |
| `,` / `.` | start / end a range |
| `Alt+,` / `Alt+.` | start / end the loop range |
| `Ctrl+,` / `Ctrl+.` | start / end the punch range |

## MIDI notes (Key and Drum views)

| Key | Action |
|---|---|
| `↑` / `↓` | transpose a semitone |
| `Alt+↑` / `Alt+↓` | transpose an octave |
| `←` / `→` (`Alt`: fine) | move earlier / later |
| `Ctrl+↑` / `Ctrl+↓` (`Ctrl+Alt`: fine) | velocity up / down |
| `.` / `Ctrl+.` | end later / earlier |
| `,` / `Ctrl+,` | start earlier / later |
| `Q` | quantize |
| `S` / `Shift+S` / `J` | split (more / fewer parts) / join |
| `Ctrl+D` / `Shift+D` | duplicate the notes / the selection |
| `Tab` / `Ctrl+Tab` | select the next / previous note (`Shift`: add) |
| `Ctrl+A` / `Shift+I` / `Esc` | select all / invert / deselect |
| `V` | edit velocities |
| `C` | edit note channels |

## Score (notation)

| Key | Action |
|---|---|
| `N` / `Esc` | note input on / off (`Esc` again: deselect) |
| `3`–`7`, `.` | note value 16th … whole, dotted |
| `Ctrl+3` / `Ctrl+5` | triplet / quintuplet |
| `A`–`G` | write a note |
| `Shift+A`–`G` | add a note to the chord |
| `0` | rest |
| `Alt+2`–`9` | add an interval above |
| `T` | tie |
| `←` / `→` | previous / next chord (note input: move the cursor) |
| `Shift+←` / `Shift+→` | extend the selection |
| `Ctrl+←` / `Ctrl+→` | previous / next bar |
| `Alt+↑` / `Alt+↓` | note within the chord |
| `↑` / `↓`, `Ctrl+↑` / `Ctrl+↓`, `Alt+Shift+↑` / `Alt+Shift+↓` | transpose a semitone, an octave, a scale step |
| `+` / `-` / `=` | sharp / flat / natural |
| `R` | repeat |
| `Q` / `W` | halve / double the length |
| `Delete` | delete |
| `Ctrl+A` / `Ctrl+C` / `Ctrl+X` / `Ctrl+V` | select all, copy, cut, paste |
| `Ctrl+Z` / `Ctrl+Y` | undo / redo |

## Chord row (chord track)

| Key | Action |
|---|---|
| `←` / `→` | previous / next chord (and play it) |
| `Ctrl+A` | select all |
| `Ctrl+C` / `Ctrl+X` / `Ctrl+V` | copy / cut / paste at the mouse |
| `Ctrl+D` | duplicate |
| `Delete` | delete |
| `Esc` | deselect |
| `Ctrl+Z` | undo |
| `Ctrl`+wheel | zoom |

## Edit Notes

| Key | Action |
|---|---|
| `S` | split the note under the mouse |
| `M` | merge the selected notes |
| `←` / `→` | nudge 10 ms |
| `Ctrl+Z` | undo |
| `Alt` while dragging | free pitch (not whole semitones) |

---

[‹ Customising](customising.md) · [Contents](README.md) · [Problems and solutions ›](troubleshooting.md)
