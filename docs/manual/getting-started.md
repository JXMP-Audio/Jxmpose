# Getting started

## First start: choose how JXMPOSE talks to your audio interface

When JXMPOSE starts it shows the **Audio/MIDI Setup** window (later:
*Window › Audio/MIDI Setup*).

| Setting | What to choose |
|---|---|
| **Audio System** | **Linux:** **JACK/PipeWire** on a desktop with PipeWire (most current distributions): JXMPOSE then plays together with your browser and other apps. **ALSA** talks to the interface directly and alone (lowest latency, other apps are silent meanwhile). **Windows:** **PortAudio**, then under **Driver** choose **ASIO** (your interface's own driver, lowest latency; the *Control Panel* button opens its settings) or **Windows WASAPI** for the built-in sound card. MME and DirectSound work too but with more delay. |
| **Device** | your audio interface (e.g. *Scarlett 18i20*) |
| **Sample rate** | 48 kHz is a good default |
| **Buffer size** | 256 to start with; smaller = less delay when you play live, but more load on the computer. If you hear clicks and dropouts, make it bigger. |

Click **Start**. If the window says the engine is running you are ready.

![The Audio/MIDI Setup window](images/audio-setup.png)

## Your first project

1. *Session › New* (`Ctrl+N`): give it a name and a folder. A **session** is
   one song or project; everything (recordings, edits, mixer settings) is
   kept in that folder.
2. Add a track: *Track › Add Track, Bus or VCA…* (`Ctrl+Shift+N`), or
   double-click the empty area under the tracks.
   - **Audio track** for a microphone or a guitar,
   - **MIDI track** for a virtual instrument (choose the instrument in the
     same dialog, e.g. *ACE Fluid Synth* or *ACE Reasonable Synth*).
3. Choose the input of the track in the dialog (for audio: the input of your
   interface the microphone is plugged into).
4. Save often: `Ctrl+S`. *Session › Snapshot* (`Ctrl+Shift+S`) keeps a copy
   of the current state you can go back to.

**Wrong folder or name?** Click **Save As** (the folder button at the left end
of the toolbar, or *Session › Save As…*), choose the folder and the name, and
click *Move*. The whole project with its recordings and snapshots moves there
and opens again. Tick *Keep the original too* to make a copy instead. To
another disk it is copied first (a window shows how many % are done), and the
old folder then goes to the trash. Don't move the folder by hand: plugins such
as JX-SMP would lose their sounds.

To open a project later: *Session › Open* (`Ctrl+O`) or *Session › Recent*
(`Ctrl+Shift+O`).

---

[‹ Installing](install.md) · [Contents](README.md) · [The screen ›](the-screen.md)
