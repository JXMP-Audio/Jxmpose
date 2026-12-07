# The screen

![The JXMPOSE editor with a project open](images/editor.png)

```
┌ Menu: Session  Transport  Edit  Region  Track  View  Window  Help ──────────────┐
├ Toolbar: edit mode · tools (G R C T Y D E) · Snap · grid · zoom ─────────────────┤
├ Info line: name, start, end, length of the selected region (click to edit) ─────┤
│ ┌Inspector┐ ┌ Rulers: bars and beats, tempo, markers ────────────┐ ┌Right zone─┐ │
│ │ Routing │ │ Track headers │ Timeline with the regions           │ │ Plugins   │ │
│ │ Inserts │ │ M S R W name  │ ▭▭▭▭▭  ▭▭▭▭▭▭▭                    │ │ Meter     │ │
│ │ Sends   │ │               │                                     │ │ Regions   │ │
│ │ Channel │ │               │                                     │ │ ▾ more    │ │
│ └─────────┘ └───────────────┴─────────────────────────────────────┘ └───────────┘ │
├ Transport bar: punch · record mode · ◀◀ ▶ ■ ● · clocks · tempo · Rec Edit Cue Mix ┤
└───────────────────────────────────────────────────────────────────────────────────┘
```

- **Menu bar** — every command is somewhere here; the shortcut is printed
  next to it.
- **Toolbar** — Save As, undo and redo, the edit tools (see [Tools](editing.md#tools)), *Snap* on/off and the
  grid (Bar, 1/4 note …), zoom buttons.
- **Info line** — shows the selected region; click a value (start, length …)
  to type a new one.
- **Inspector** (left) — everything about the **selected track**: routing
  (inputs/outputs), inserts (plugins), the channel strip (Gate, EQ, Comp),
  sends, Quick Controls, fader and pan, notes. The *Visibility* tab next to
  it shows or hides tracks.
- **Track headers** — per track: colour strip (double-click to recolour),
  **M** mute, **S** solo, **R** read automation, **W** write automation,
  the name (double-click to rename) and the record button (red circle).
- **Timeline** — the recordings and MIDI parts (**regions**) on their tracks.
  The selected track's lane is a bit lighter.
- **Right zone** — tabs: **Plugins** (browser of all effects and
  instruments), **Meter** (master level and loudness), **Regions** (all
  recordings of the project) and **▾** for more (Tracks, Marks …). Fold it
  away with the arrow on the right edge.
- **Transport bar** (bottom) — play, stop, record, loop, the clocks
  (bars|beats and time), tempo and time signature, and the buttons
  **Rec · Edit · Cue · Mix** that switch between the recorder, the editor,
  the clip launcher and the mixer windows.

---

[‹ Getting started](getting-started.md) · [Contents](README.md) · [Words you will meet ›](words.md)
