# Bundled plugins

Ten JX plugins come with JXMPOSE. Find them in the plugin browser (the
**Plugins** tab) under *JX-…*; double-click one to put it on the selected
track.

| Plugin | What it is for |
|---|---|
| [**JX-MBC** Multiband Compressor](#jx-mbc-multiband-compressor) | compress lows, low-mids, high-mids and highs separately (mastering, taming a boomy bass) |
| [**JX-VOC** Vocoder](#jx-voc-vocoder) | the "robot voice": your voice shapes a synth (or noise) |
| [**JX-PIT** Pitch Shifter](#jx-pit-pitch-shifter) | two shifted copies of the sound (octaves, harmonies, doubling) mixed with the original |
| [**JX-TUN** Tuner](#jx-tun-tuner) | shows the note and how far off it is; *Correct* mode pulls a voice to the notes of a key (automatic pitch correction) |
| [**JX-DNR** Noise Reduction](#jx-dnr-noise-reduction) | removes steady noise (hiss, hum) |
| [**JX-FRZ** Spectral Freeze](#jx-frz-spectral-freeze) | freezes the current sound into an endless drone |
| [**JX-HRM** Harmonizer](#jx-hrm-harmonizer) | play MIDI notes and your voice sings them as extra harmony voices (up to 8) |
| [**JX-SPA** Spectrum Analyzer](#jx-spa-spectrum-analyzer) | shows which frequencies are loud |
| [**JX-LOOP** Looper](#jx-loop-looper) | eight loop slots that record in sync and overdub |
| [**JX-SMP** Sampler](#jx-smp-sampler) | plays one sound file from MIDI notes (drum hits, one-shots, simple instruments) |

## The panels

The JX plugins and the bundled ACE plugins (Compressor, Expander, EQ, Delay,
Reverb, Fluid Synth) open as hardware-style panels:

- **Knobs:** drag up/down or scroll; hold `Shift` for fine steps;
  double-click resets to the default.
- **Buttons** (ON, SOLO, HOLD …) switch on and off; **NEW** and **CLEAR** act
  once when pressed.
- **Steppers** (SEMITONES, KEY, VOICES …): click the arrows or scroll.
- `Ctrl`+middle-click a control, then move a knob on your MIDI controller to
  link them (MIDI learn).
- Right-click the plugin in the track › *Edit with generic controls* shows
  plain sliders with every control's full name.

Every control can be automated like the fader (see
[Automation](editing.md#automation)).

## JX-MBC Multiband Compressor

Splits the sound into four bands and compresses each on its own. The bands
add up flat: with no compression the sound passes unchanged.

| Section | Control | What it does |
|---|---|---|
| CROSSOVER | **LOW · LO MID**, **LO MID · HI MID**, **HI MID · HIGH** | where the bands split (default 120 Hz, 1 kHz, 6 kHz) |
| OUTPUT | **KNEE** | how gently compression starts around the threshold (0 = hard) |
| | **OUTPUT** | overall level after the compressor |
| BAND 1 … 4 | **THRESHOLD** | level above which the band is compressed |
| | **RATIO** | how strongly (3 = 3 dB over the threshold come out as 1 dB) |
| | **ATTACK** / **RELEASE** | how fast the compression starts / lets go |
| | **MAKEUP** | gain to make up for the reduction |
| | **ON** | the band is compressed (off: it passes unchanged) |
| | **SOLO** | hear only this band, to set it up |

Each band shows how much it is reduced right now.

**Try:** for a boomy bass raise RATIO and lower THRESHOLD only in
*BAND 1 · LOW* until the boom calms down.

## JX-VOC Vocoder

The classic "robot voice": the voice (main input) shapes another sound, the
**carrier**: a synth on the sidechain, or built-in noise.

**Set it up:** put JX-VOC on the vocal track. For a synth carrier add a
sidechain to the plugin (right-click it › *Pin Connections…* › add a
sidechain input and connect the synth track to it) and set SOURCE to
**SC**. Without a sidechain choose **NOISE** for a whispering robot.

| Section | Control | What it does |
|---|---|---|
| FILTER BANK | **BANDS** | number of bands, 4–32: few = rough and robotic, many = clearer words |
| | **FORMANT** | moves the voice character up or down (−12…+12 semitones) |
| | **ATTACK** / **RELEASE** | how fast the bands follow the voice |
| CARRIER | **SOURCE** | **SC** (sidechain) or **NOISE** |
| | **SWAP** | swaps the voice and carrier inputs |
| MIX | **WET** | level of the vocoded sound |
| | **VOICE DRY** / **CARRIER DRY** | mix in the plain voice / the plain carrier |
| | **SIBILANCE** | lets the "s" and "t" sounds of the voice through, for clearer words |

## JX-PIT Pitch Shifter

Two pitch-shifted copies (A and B) mixed with the original: an octave up,
a fifth, or a thicker sound from copies a few cents off.

![The JX-PIT panel](images/jx-pit.png)

| Section | Control | What it does |
|---|---|---|
| SHIFTER A / B | **ON** | the shifter plays (A is on at +12 semitones, B is off at +7) |
| | **SEMITONES** | shift, −24…+24 |
| | **CENTS** | fine shift, −100…+100 (a few cents up on A and down on B = doubling) |
| | **LEVEL**, **PAN** | its level and position |
| MIX | **WET** / **DRY** | the shifted copies / the original |
| | **WINDOW** | grain length (20–120 ms): shorter for fast sounds, longer for smooth ones |
| | **FORMANTS** | [Keep Formants](#keep-formants) |

## JX-TUN Tuner

A tuner, and automatic pitch correction.

| Section | Control | What it does |
|---|---|---|
| TUNER | **MODE** | **TUNE**: shows the note, how many cents off and the frequency. **CORRECT**: pulls the pitch to the notes of the key |
| | **A REF** | the tuning reference (440 Hz) |
| | **MUTE** | mutes the output while you tune |
| CORRECTION | **KEY**, **SCALE** | the allowed notes (Chromatic = all twelve, Major, Minor, the modes, pentatonics …) |
| | **SPEED** | how fast the pitch is pulled: 0 ms = hard, robotic effect; 20–100 ms = natural |
| | **AMOUNT** | how far: 100 % = all the way to the note |
| | **FORMANTS** | [Keep Formants](#keep-formants), on by default |

JX-TUN corrects one voice at a time. To correct single notes by hand use
[Edit Notes](edit-notes.md).

## JX-DNR Noise Reduction

Removes steady noise (hiss, hum, a fan) that runs under the whole
recording.

1. Play a part where only the noise is heard (before the singer starts),
   turn on **LEARN** for a second or two, then turn it off.
2. Set **REDUCTION**: how much the noise is lowered.

| Section | Control | What it does |
|---|---|---|
| PROFILE | **LEARN** | while on, learns what the noise sounds like |
| REDUCTION | **REDUCTION** | how much the noise is lowered (dB) |
| | **THRESHOLD** | how far above the learned noise a sound must be to stay untouched; higher removes more |
| | **SMOOTHING** | smooths the reduction over time, against "watery" artefacts |
| OUTPUT | **OUTPUT** | level |
| | **LISTEN** | hear only what is removed: it should be noise, not the voice |

The learned noise is saved with the session.

## JX-FRZ Spectral Freeze

Press **HOLD** and the sound playing right now is frozen and sustained as an
endless drone until you release HOLD.

| Section | Control | What it does |
|---|---|---|
| FREEZE | **HOLD** | freeze / release |
| | **NEW** | takes a new snapshot while holding |
| HELD SOUND | **LEVEL** | level of the frozen sound |
| | **DRIFT** | how much the drone moves and breathes (0 = static) |
| | **FADE** | how fast the frozen sound fades in and out |
| DRY | **HOLDING** | level of the live sound while frozen |
| | **NOT HOLDING** | level of the live sound otherwise |

Automate HOLD to freeze at exact moments.

## JX-HRM Harmonizer

Every MIDI note you hold adds a copy of the voice shifted to that note:
sing one line, play chords on a keyboard, hear a choir.

**Set it up:** put JX-HRM on the vocal track and give it MIDI notes: connect
a MIDI keyboard to the track's MIDI input, or feed it a MIDI track through a
sidechain (right-click the plugin › *Pin Connections…*).

| Section | Control | What it does |
|---|---|---|
| VOICES | **CENTER** | the note that means "no shift" (C4): a note an octave above it sings an octave higher |
| | **VOICES** | how many notes at once, 1–8 |
| | **MIDI CH** | the MIDI channel it listens to (0 = all) |
| | **SPREAD** | spreads the voices across the stereo field |
| MIX | **INPUT** | level into the plugin |
| | **WET** / **DRY** | the harmony voices / the original |
| ENVELOPE | **ATTACK** / **RELEASE** | how voices fade in when a key is pressed and out after it is released |
| | **GLIDE** | slide between notes |
| | **WINDOW** | grain length (20–100 ms) |
| VOICE | **FORMANTS** | [Keep Formants](#keep-formants) |

## JX-SPA Spectrum Analyzer

Shows which frequencies are loud; the sound passes unchanged. To compare two
tracks see also *Compare EQs* in
[Mixing](mixing.md#channel-strip-gate-eq-comp).

| Section | Control | What it does |
|---|---|---|
| ANALYSIS | **FFT SIZE** | 1K–8K: bigger = finer in frequency, slower to react |
| | **WINDOW** | analysis window (Blackman-Harris is a good default) |
| | **CHANNEL** | L+R, L, R, or L−R (what differs between left and right) |
| DISPLAY | **INTEGRATE** | averaging time: 0 = jumpy, longer = steadier |
| | **FLOOR** | the bottom of the display (dB) |
| | **SLOPE** | tilts the display around 1 kHz (dB per octave); a positive slope shows a mix closer to how the ear hears it |
| | **PEAK** | keeps the highest level shown |

## JX-LOOP Looper

Eight loop slots for live looping, up to 30 seconds per loop.

1. Turn on **REC** on slot 1, play a phrase, turn REC off: this first loop
   sets the length of all loops and starts playing.
2. REC on another slot records in time with it: the first pass is
   recorded, later passes are layered on top (overdub). REC on a slot that
   already has a loop overdubs it.

| Section | Control | What it does |
|---|---|---|
| LOOPER | **INPUT MONITOR** | hear the input: **AUTO** (while recording), **ON**, **OFF** |
| | **LOOPS** | level of all loops |
| SLOT 1 … 8 | **REC** | record / overdub |
| | **PLAY** | the slot is heard (on by default) |
| | **REV** | plays the slot backwards |
| | **LEVEL** | the slot's level |
| | **CLEAR** | empties the slot |

## JX-SMP Sampler

Plays one sound file from MIDI notes: drum hits, one-shots, simple
instruments, or a loop cut into its hits.

**The quick way:** *Add Track › Sampler Tracks*, then drop a sound file on the
track (or on the sampler's window, or click **LOAD**) and play it from the
keyboard. To play something you recorded, right-click its region and choose
*Edit › Sampler Track from Region*. The sound is saved with the session.

Drag the two handles in the waveform to choose the part that is played.

| Section | Control | What it does |
|---|---|---|
| SAMPLE | **LOAD** | choose the sound file |
| | **PLAY** | **NOTE**: the sample is transposed with the keys; **FIXED**: every key plays it at its own pitch (drums); **SLICE**: the sample is cut at its hits and every hit gets its own key |
| | **START** / **END** | the part that is played (%), the same as the handles in the waveform |
| | **LOOP**, **LOOP START** | repeats the sample while the key is held, from this point (%) |
| SLICES | **SENS** | higher: softer hits are cut too |
| | **FIRST KEY** | the key of the first hit, the others follow upwards |
| KEYS | **LOW** / **HIGH** | the keys it answers to |
| | **ROOT** | the key that plays the sample at its own pitch |
| | **TUNE** | tuning in semitones |
| | **BEND** | pitch bend range |
| ENVELOPE | **ATTACK**, **DECAY**, **SUSTAIN**, **RELEASE** | the volume shape of each note |
| | **NOTE OFF** | off: the whole sample plays even after the key is released (one-shots) |
| PLAY | **VOLUME** | level of the hardest-hit notes |
| | **MIN VOL** | level of the softest notes (the velocity range) |
| | **PAN** | position |
| | **VOICES** | notes at once, 1–32 |
| | **CHANCE** | the probability that a note plays (variation in drum patterns) |
| | **MIDI CH** | MIDI channel (0 = all) |

## Keep Formants

JX-PIT, JX-HRM and JX-TUN have a **FORMANTS** button. Shifted voices
normally sound like a chipmunk (up) or a giant (down), because the shift
also moves the resonances that make a voice sound like itself (formants).
With **FORMANTS** on only the pitch moves and the voice keeps its character.

It is made for a single voice (vocal, solo instrument) and adds 15 ms of
latency, which JXMPOSE compensates automatically. In JX-PIT and JX-HRM it is
off by default, in JX-TUN (only in *Correct* mode) on. Turn it off for
chords or full mixes.

---

[‹ Mixing](mixing.md) · [Contents](README.md) · [Exporting your song ›](export.md)
