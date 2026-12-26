# Song chords and scale: design

Status: approved 2026-12-24.

Items marked **(call)** were filled in by the builder and not decided by the user.

## Intent

A song has one chord progression, so it belongs to the song and not to a track.
Chords move from chord tracks to a **Chords** row beside tempo, time signature and
markers. Next to it a **Scale** row holds the song's key. A small insert, the
**Chord Player**, turns the song's chords into MIDI for the instrument after it.

## Goals

- One chord list per song, edited on a ruler row.
- One place for the key, with changes along the timeline, saved with the session.
- Any number of MIDI tracks can play the song's chords.
- Old sessions with chord tracks open with their chords intact.

## Non-goals

- Following chords: moving existing notes to fit the current chord.
- Arpeggios, rhythms and strumming in the Chord Player.
- A plugin that works in other DAWs.
- Changing the time signature row, which exists already.

## Must not happen

- Chords lost or sounding different when an old session is opened.
- Hanging notes, or memory allocation or blocking locks in the audio thread.

## Approaches

1. **Built-in insert (picked by the user).** Reuses the engine of the chord track
   (`ChordGenerator`): starting inside a chord, loops and tempo changes already work.
   Not listed with the LV2/VST plugins.
2. **Lua plugin.** In the plugin list, but with a plain window, and the note timing
   would be rewritten in a language less suited to real-time audio.
3. **LV2 plugin.** LV2 has no standard way to ask for a song's chords, so it would
   need a private link to this program. Most work, no gain.

## Screen

```
Tempo       | 120
Time Sig.   | 4/4
Scale       | C major              | A minor
Chords      | C    | Am   | F  | G | Am   | Dm  |
Markers     | Verse                | Chorus

MIDI track "Pad":   [Chord Player] -> [instrument] -> fader
```

## Behaviour

### Chords row

- Blocks with chord names. A chord ends at its own end or where the next one starts.
- Double-click empty space: a one-bar chord there, and the chord editor opens. **(call)**
- Double-click a block: the chord editor opens on it.
- Drag moves a block, dragging an edge changes its length, both on the grid. `Delete`
  removes the selected blocks. Every change is one undo step.
- The chord editor keeps its two tabs. Its chord row shows the whole song instead of
  one region. MIDI channel and velocity move to the Chord Player.
- Pads are heard through the first active Chord Player. With none in the session, the
  editor says so and offers to add a MIDI track with one. **(call)**

### Scale row

- Each entry is a root and a scale, valid until the next entry. "Signature" means the
  key signature, which follows from the scale.
- Double-click empty space adds a change, double-click an entry edits it, drag moves
  it, `Delete` removes it. Uses the existing scale dialog. **(call)**
- With no entry the song counts as C major, as now, and the score goes on guessing its
  key signature from the notes. **(call)**
- The chord pads, score, note lines and the scale rules for drawing, inserting and
  live input use the scale at the position concerned.
- A track with its own scale (*Scale...* in the track menu) keeps it. **(call)**
- The key per chord region goes away. The scale in Session Properties edits the entry
  at the start of the song. **(call)**

### Chord Player

- Added from the insert menu of MIDI tracks and MIDI busses, always placed before the
  instrument. At most one per track. **(call)**
- Can be bypassed, moved before the instrument and removed like other inserts.
- Small window: MIDI channel, velocity, octave (-3 to +3), **Render Chords to MIDI**.
- Its notes are added to those already on the track.
- **Render Chords to MIDI** makes a MIDI track under this one with the chords as plain
  notes, and bypasses the Chord Player so they do not sound twice. **(call)**
- Freeze includes its notes, and notices when the song's chords change.

### Both rows

- Shown or hidden like the other rulers. Shown by default where tempo is. **(call)**
- Positions are in bars and beats, so chords and scales follow tempo changes.
- Copy, move, insert and delete of a range section, and Insert/Remove Time, move the
  chords and scale changes along with everything else.

### Old sessions

- The first unmuted chord track (the first one, if all are muted) gives the song its
  chords. Overlapping regions are flattened as they sounded; muted ones are left out.
- That track becomes a normal MIDI track with a Chord Player using its old channel and
  velocity. Mixer settings and instrument stay.
- Every other chord track becomes a normal MIDI track with its chords as plain MIDI
  regions, mute state unchanged.
- Region keys of the first track become Scale entries where the key changes.
- A backup of the session file is kept before the converted session is first saved, and
  a message says what was converted.
- "Chord Tracks" leaves the Add Track dialog. Track templates with a chord track are
  loaded as MIDI tracks with a Chord Player.

## Technical outline

- **Song data:** new session-owned classes in `libs/ardour` for the chord list and scale
  list, stored in the session file, with change signals and memento undo. The audio
  thread reads both through RCU copies, as `ChordGenerator` does now.
- **Lookup by time:** `ScaleProvider::key_at()` exists but ignores time. The session
  overrides it, and callers of `key()` that know a position move to it.
- **Player:** `ChordGenerator` reads the song's list instead of the track's playlist and
  becomes visible and user-placed. The note engine in `run()` stays.
- **Rows:** built like the tempo and meter rulers in `editor_rulers.cc`, with toggle
  actions and visibility saved in `RulerVisibility`.
- **Section edits:** a step beside `Locations::cut_copy_section` in
  `Session::cut_copy_section`.
- **Scale names:** the chord pads have their own table of seven-note scales
  (`ChordTheory::scales`) beside `MusicalMode`. Scales are matched by their notes. For
  scales without seven notes the pads keep the nearest usable one and say so. **(call)**
- **Manual:** `chord-track.md` is rewritten for the new rows, with links and the
  screenshot updated.

## Verification

- Unit tests: chord and scale lists (add, move, overlap, save and load, undo), scale
  lookup by time, section edits, conversion of old sessions with one, several, muted
  and overlapping chord tracks.
- Player tests: start inside a chord, loop, stop, bypass while sounding, tempo change,
  two players at once; no note left hanging.
- By hand in the running program: both rows, the chord editor, render, freeze, and an
  old session compared by ear before and after.

## Order of work

1. Song data, saving and undo.
2. Chord Player and conversion of old sessions.
3. Scale row and the places that use the key.
4. Chords row and the chord editor on the whole song.
5. Section edits, removal of the chord track type, manual.

## Left to the builder

Class and file names, colours, row heights, and the exact menu wording.
