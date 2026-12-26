# Problems and solutions

| Problem | Try this |
|---|---|
| **No sound at all** | *Window › Audio/MIDI Setup*: is the engine running and the right device chosen? Is Master connected to your outputs (*Window › Audio Connections*)? Is a track muted (**M**) or another soloed (**S**)? |
| **Crackles, dropouts** | make the buffer size bigger in *Audio/MIDI Setup*; close heavy plugins; the DSP value at the top right shows the load |
| **I hear myself late while recording** | make the buffer smaller; avoid plugins with latency on the track you record |
| **No metronome** | `Shift+C`; check the click's output in *Window › Audio Connections* (row *Click*) |
| **A recording is too quiet / distorted** | set the input gain on your audio interface, not in JXMPOSE; the meter should stay below the top |
| **The MIDI keyboard does nothing** | arm the MIDI track; check *Window › MIDI Connections*; `Alt+I` toggles MIDI input of the selected track |
| **Notes keep sounding** | ``Ctrl+` `` (MIDI panic) |
| **I deleted something** | `Ctrl+Z` |
| **JXMPOSE crashed** | start it again and open the session: it offers to recover the unsaved work (*Crash Recovery*) |
| **A plugin is missing** (e.g. PatchCore) | *Window › Plugin Manager › Discover New/Updated*; see [Your other plugins](mixing.md#your-other-plugins-vst3-lv2) |
| **Windows: no sound or the ASIO device is missing** | in *Audio/MIDI Setup* choose the driver **ASIO** and your interface; install the interface's ASIO driver from its maker. Without one, use **Windows WASAPI**. Another program holding the ASIO driver (a second DAW) blocks it |
| **Windows: SmartScreen says "Windows protected your PC"** | *More info › Run anyway*; JXMPOSE is not signed. If you extracted the zip by hand, *Unblock* it first (zip › *Properties*) |
| **Edit Notes shows only grey parts** | it finds the pitch of one voice at a time (vocal, bass, solo instrument); drums and chords are cut at their attacks instead |

## Known issues

- The chord lane is made for chords: on a drum region every hit becomes
  its own narrow block.
- *Keep Formants* (JX-PIT, JX-HRM, JX-TUN) follows one voice; turn it off for
  chords or full mixes. JX-TUN corrects one voice at a time.
- Without *Keep Formants*, JX-PIT and JX-HRM shift granularly: large shifts
  sound grainy on sustained sounds.

---

[‹ Keyboard shortcuts](shortcuts.md) · [Contents](README.md)
