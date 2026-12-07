# Editing in the timeline

## Tools

The tool decides what the mouse does in the timeline. Each one has its own
single key (no Ctrl or Alt needed), and the toolbar shows which is active.

| Key | Tool | What the mouse does |
|---|---|---|
| `G` | **Grab** (hand) | select and move regions; drag a region's edge to shorten or lengthen it |
| `R` | **Range** | select a stretch of time over one or more tracks (then copy, cut, loop or export it) |
| `C` | **Cut** (scissors) | click a region to split it there |
| `T` | **Warp** | grab a region and pull: its sound gets longer or shorter, the pitch stays. The end nearer to the mouse moves (it snaps to the grid). A click without pulling lets you type the length and choose the kind of sound |
| `Y` | **Grid** | drag bar lines to adjust the tempo to a recording |
| `D` | **Draw** (pencil) | draw MIDI notes, automation lines and new MIDI regions |
| `E` | **Content** | edit inside regions: MIDI notes, automation points |
| `3` | **Smart** mode on/off | in Grab mode the upper half of a track selects ranges, the lower half grabs regions |

## Everyday editing

| Do this | How |
|---|---|
| Select a region | click it with Grab (`G`); `Ctrl`+click adds more; `Ctrl+A` selects all |
| Move it | drag it (it snaps to the grid while *Snap* is on) |
| Copy / cut / paste | `Ctrl+C` / `Ctrl+X` / `Ctrl+V` (paste goes to the playhead or edit point) |
| Duplicate right after itself | `Ctrl+D` (`Alt+D` several times) |
| Split at the mouse or playhead | `S` (or the Cut tool `C`) |
| Trim the start / end to the mouse | `J` / `K` |
| Delete | `Delete` (`Backspace` too) |
| Undo / redo | the arrows at the left end of the toolbar, or `Ctrl+Z` / `Ctrl+R` (also `Ctrl+Y`) |
| Hear just the selected region | `H` |
| Choose the best parts of several takes | `Shift+T`, then drag over them ([how](recording.md#several-takes-one-good-performance)) |
| Make doubles and harmonies sing exactly with the lead | select them all, *Region › Edit › Line Up Vocals* ([how](#doubles-and-harmonies-in-time-with-the-lead)) |
| Normalize (make it as loud as possible without clipping) | `Alt+3` |
| Reverse | `Alt+4` |
| Quantize MIDI to the grid | `Alt+5` |
| Snap on/off, grid smaller/bigger | `4` · `5` / `6` |
| Edit mode (Slide / Ripple / Lock) | `1` cycles through them |
| Where edits happen (mouse / playhead / marker) | `2` cycles through them |
| Remove the selected tracks | `Shift+Delete` |

## Doubles and harmonies in time with the lead

1. Put the lead on the uppermost of the vocal tracks, every double or harmony
   on its own track below it.
2. Select the regions (`Ctrl`+click), the lead too.
3. *Region › Edit › Line Up Vocals* (also with the right mouse button).

The lead stays as it is. The others are stretched a little here and there so
that their words come at the same time; their pitch does not change. Three
minutes of singing take a few seconds.

- Words may be up to 0.4 s off. If a whole take is further away, move it
  roughly into place first.
- A region that does not sing the same words is left alone, and you are told.
- Locked regions are left alone, too.
- A double you [picked from several takes](recording.md#several-takes-one-good-performance)
  is lined up as it is heard: the result lies on top as a new take, the takes
  stay below it.
- It is made for one voice per track, without music in the background.
- `Ctrl+Z` brings the original back. The recordings themselves are never
  changed. *Edit Notes* starts anew on the lined up region: what you changed
  there before is already in its sound.

## Tracks, colours and folders

- **Rename** — double-click the track name (also while it is armed for
  recording).
- **Colour** — new tracks start neutral grey; double-click the colour strip
  at the left of the header to choose a colour. Regions use the track colour.
- **Folders** — *Track › Sort into Folders by Type* puts tracks into
  *Audio / MIDI / Instruments / FX* folders; with *Preferences › Editor ›
  Put new tracks and busses into folders by type* new tracks go there by
  themselves. Click the folder tab to collapse it; a collapsed folder still
  shows its instrument bus. Folders can contain folders.
- **Hide** a track — *Visibility* tab in the left zone.

## Automation

Click **W** on a track, play, and move the fader or a knob: the movement is
recorded. **R** plays it back. With the Draw tool (`D`) you can draw the line
by hand in the track's automation lane (the *A* button of the track opens
the lanes).

---

[‹ Recording](recording.md) · [Contents](README.md) · [The MIDI editor ›](midi-editor.md)
