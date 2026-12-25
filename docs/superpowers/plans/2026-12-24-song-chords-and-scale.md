# Song Chords and Scale Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Move chords from chord tracks to a song-wide Chords row with a Scale row beside it, played by a Chord Player insert.

**Architecture:** `SongHarmony` (libardour, owned by `Session`) holds the chord list and the scale changes in absolute beats, with one memento for undo and RCU copies for the audio thread. `ChordPlayer` (was `ChordGenerator`) is a normal, user-placed processor reading it. The editor draws two ruler rows from it, and the chord editor works on it directly.

**Tech Stack:** C++17, ytkmm, ArdourCanvas, waf, CppUnit.

**Spec:** `docs/superpowers/specs/2026-12-24-song-chords-and-scale-design.md`

## Global Constraints

- No allocation and no blocking lock in the audio thread.
- Positions are ticks (`Temporal::Beats::PPQN` per beat) from the start of the session.
- A chord ends at its own end or where the next one starts. At most one Chord Player per track.
- Octave -3 to +3, velocity 1 to 127, MIDI channel 1 to 16.
- With no scale entry the song counts as C major.
- Build: `./waf build`. Tests: `libs/ardour/run-tests.sh`.
- The user has not asked for commits: work stays uncommitted on branch `song-chords-and-scale`.

## Review Focus

- The scale changes while a live note is held: its note-off must match its note-on (Task 3).
- Two chord tracks share one playlist in an old session: chords are converted once, not twice (Task 2).
- An old session is opened read-only: it opens, and nothing on disk changes (Task 2).
- A range section starts or ends in the middle of a chord: the chord is split, not lost (Task 1).
- Undo after deleting the track with the only Chord Player: the chords stay in the song (Task 1).

---

### Task 1: SongHarmony

**Files:** Create `libs/ardour/ardour/song_harmony.h`, `libs/ardour/song_harmony.cc`, `libs/ardour/test/song_harmony_test.{h,cc}`. Modify `libs/ardour/wscript`, `session.{h,cc}`, `session_state.cc`, `session_command.cc`.

**Interfaces, produces:**
- `struct ScaleChange { int64_t tick; std::shared_ptr<MusicalKey const> key; }`
- `SongHarmony : PBD::StatefulDestructible`
  - `std::vector<ChordTheory::Event> chords () const` / `void set_chords (std::vector<ChordTheory::Event>)`
  - `std::vector<ScaleChange> scales () const` / `void set_scales (std::vector<ScaleChange>)`
  - `MusicalKey const* key_at (int64_t tick) const` (never null, C major default; safe in the audio thread; pointers stay valid as long as the object)
  - `bool section_edit (int64_t start, int64_t end, int64_t to, SectionOperation)`, `bool insert_time (int64_t pos, int64_t len)`, `bool remove_time (int64_t pos, int64_t len)`; true if something changed
  - signals `ChordsChanged`, `ScalesChanged`
- `SongHarmony& Session::harmony ()`

- [ ] Tests: chords are sorted, clipped at the next one and saved/loaded unchanged; `key_at` before, at and after a change; empty means C major; copy, move, insert and delete with a chord across each edge; the scale after a pasted section is the one that was there before; undo through the session's history.
- [ ] Implement, save as `<SongHarmony>` in the session file, run tests.

### Task 2: Chord Player and old sessions

**Files:** Rename `chord_generator.{h,cc}` to `chord_player.{h,cc}`. Create `libs/ardour/session_harmony.cc` (conversion), `libs/ardour/test/chord_player_test.{h,cc}`. Modify `route.{h,cc}`, `midi_track.cc`, `session_state.cc`.

**Interfaces, produces:**
- `ChordPlayer (Session&)`; `channel`, `velocity`, `octave` with setters; `fingerprint ()`, `Changed`; saved as type `chordplayer`
- `static std::shared_ptr<Region> ChordPlayer::render (Session&, std::vector<ChordTheory::Event> const&, std::string const& name, uint8_t channel, uint8_t velocity, int octave)`
- `std::shared_ptr<ChordPlayer> Route::chord_player () const`, `int Route::add_chord_player ()` (before the instrument; does nothing if there is one)
- `void Session::convert_chord_tracks ()`

- [ ] Player tests: chase into a chord, loop back, stop, bypass while sounding, octave, two players; every note-on has its note-off.
- [ ] Conversion tests on session XML with one, two, muted, overlapping and playlist-sharing chord tracks, and region keys.
- [ ] Implement: type `chordgenerator` loads as a player and marks the route; the conversion runs once everything is loaded, backs up the session file first, and skips writing when read-only.

### Task 3: One key for everything

**Files:** `scale_provider.{h,cc}`, `session.{h,cc}`, `midi_port.{h,cc}`, `gtk2_ardour/midi_view.cc`, `midi_view_background.cc`, `score_view.cc`, `midi_editor_panel.cc`, `session_option_editor.cc`.

**Interfaces, produces:** `virtual ScaleProvider::key_at (timepos_t const&)` asks the parent when it has no own key; `virtual ScaleProvider::current_key ()` is the key at the transport position; `virtual set_key`, on the session, edits the entry at tick 0.

- [ ] Tests: a track without a scale follows the song at each position, one with its own keeps it; a track scale survives save and load; note-off follows the note-on across a scale change.
- [ ] Implement and move the callers that know a position to `key_at`.

### Task 4: Scale and Chords rows

**Files:** Create `gtk2_ardour/harmony_rows.{h,cc}`. Modify `editor.{h,cc}`, `editor_canvas.cc`, `editor_rulers.cc`, `editor_actions.cc`, `ruler_dialog.{h,cc}`, `ardour.menus.in`, `gtk2_ardour/wscript`.

**Interfaces, produces:** `HarmonyRows (Editor&, ArdourCanvas::Container* scale_group, ArdourCanvas::Container* chord_group)` with `set_session`, `redisplay`, `set_height`, `handle_key`.

- [ ] Rows with labels, toggles `toggle-scale-ruler` and `toggle-chord-ruler`, visibility saved as `scale` and `chords` in `RulerVisibility`.
- [ ] Add, select, move, resize, delete and edit as in the spec, one undo step each.

### Task 5: Chord editor on the whole song

**Files:** `chord_lane.{h,cc}`, `chord_editor_panel.{h,cc}`, `chord_pads.{h,cc}`, `selection_properties_box.{h,cc}`, `editor_mouse.cc`, `midi_region_view.{h,cc}`.

**Interfaces, produces:** `static void ChordEditorWindow::open (ARDOUR::Session*, int64_t tick)`.

- [ ] The lane shows the song; the pads' key edits the scale entry in force at the selected chord; pads sound through the first active Chord Player, else the offer to add one.

### Task 6: Chord Player in the mixer

**Files:** Create `gtk2_ardour/chord_player_window.{h,cc}`. Modify `processor_box.{h,cc}`, `ardour.menus.in`, `midi_time_axis.{h,cc}`.

- [ ] Menu item *New Chord Player* (MIDI tracks and busses without one), window with channel, velocity, octave and Render Chords to MIDI; copy, cut, delete and bypass work.

### Task 7: Section edits, clean-up, manual

**Files:** `libs/ardour/session.cc`, `gtk2_ardour/editor_ops.cc`, `add_route_dialog.{h,cc}`, `ardour_ui.{h,cc}`, `enums.cc`, `docs/manual/*.md`.

- [ ] Section edits and Insert/Remove Time call `SongHarmony`, in the same undo step.
- [ ] Remove "Chord Tracks" from Add Track, and code nothing uses any more.
- [ ] Rewrite `chord-track.md`, retake the screenshot, run all tests, then check everything in the running program.
