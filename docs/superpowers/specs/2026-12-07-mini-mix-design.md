# Small mix in the editor's bottom panel

**Why:** set levels while editing, without leaving the editor. The full mixer stays on the Mix page.

**What**
- The editor's bottom panel shows the small mix whenever no region is selected, also when a track is
  selected. Selecting a region shows its editor as before. A MIDI region stays selected with
  the Draw and Content tools, so its editor stays. Those tools deselect an audio region: its editor then
  stays only if no marker is selected either (the rule from before), otherwise the mix shows.
- One strip per track: name in the track colour, M, S, fader, meter with a dB scale, fader value and
  highest peak. A low panel leaves out the scale labels that would overlap. Same tracks and order as the mixer,
  VCAs after them, Master fixed at the right (M only). More strips than fit: scroll sideways.
- Not in it: Quick Controls, effects, sends, pan, inputs/outputs.
- Alt+E shows the editor. Export moves to Ctrl+Alt+Shift+E. Alt+M, Alt+R, Alt+C and F1-F12 stay.

**Approaches:** own light strips (chosen) or narrowed `MixerStrip`s (rejected: they bring every plugin and
Quick Controls widget along, and `~RouteUI` deletes the track's GUI state, so they must live as long as the track).

**How:** `gtk2_ardour/mini_mixer.{h,cc}`: `MiniMixer` is filled only while it is visible and updates its
meters only then. `SelectionPropertiesBox` gets `ShowMixer`; only the editor uses it, the Cue page is unchanged.
The plugin controls of the selected track no longer show in the editor's panel; the Inspector has them.

**Check:** add / remove / reorder / hide / rename / recolour tracks, mute and solo from both mixers, deselect and
delete a region, switch tools, close the session and open another, no session at all.
