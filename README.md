# JXMPOSE

JXMPOSE is a free digital audio workstation (DAW) for Linux and Windows: you record,
edit and mix music in it, with audio (vocals, guitars, drums …) and MIDI
(virtual instruments). It is built on the [Ardour](https://ardour.org/)
engine and has its own interface and tools: a flat dark "studio" look, a
track Inspector, a plugin browser, a loudness meter, a MIDI editor with piano
roll, drum editor, music notation, song chords and scale with chord pads, per-note vocal editing and
ten bundled plugins.

JXMPOSE is a fork of Ardour. It is **not** affiliated with or endorsed by the
Ardour project.

## Download

- **[JXMP Center](https://github.com/JXMP-Audio/JXMP-Center/releases/latest)**
  installs and updates JXMPOSE (and the other JXMP Audio products), or
- from the [releases](https://github.com/JXMP-Audio/Jxmpose/releases/latest): on Linux the AppImage
  (make it executable and start it), on Windows the zip (extract it and start `bin\JXMPOSE.exe`).

Linux x86_64 (glibc 2.39+) and Windows 10 / 11 64-bit; see [Installing](docs/manual/install.md).

## Manual

The **[user manual](docs/manual/README.md)** covers everything from the first
start to all keyboard shortcuts:
[Installing](docs/manual/install.md) ·
[Getting started](docs/manual/getting-started.md) ·
[The screen](docs/manual/the-screen.md) ·
[Recording](docs/manual/recording.md) ·
[Editing](docs/manual/editing.md) ·
[MIDI editor](docs/manual/midi-editor.md) ·
[Edit Notes](docs/manual/edit-notes.md) ·
[Mixing](docs/manual/mixing.md) ·
[Bundled plugins](docs/manual/plugins.md) ·
[Shortcuts](docs/manual/shortcuts.md) ·
[Problems and solutions](docs/manual/troubleshooting.md)

## Reporting bugs

Please use [GitHub Issues](https://github.com/JXMP-Audio/Jxmpose/issues) for
bugs and [Discussions](https://github.com/JXMP-Audio/Jxmpose/discussions) for
questions and ideas. Do not report JXMPOSE problems to the Ardour project.

## Building from source

JXMPOSE builds exactly like Ardour, with `waf`. A **full git clone with tags**
is required, because the version is derived from `git describe` (GitHub
"Download ZIP" archives will not build).

```sh
git clone https://github.com/JXMP-Audio/Jxmpose.git
cd Jxmpose
./waf configure --cxx17          # --cxx17 is needed with GCC 16+
./waf -j$(nproc)
gtk2_ardour/ardev                # run from the build tree
./waf install                    # optional: installs as "jxmpose9"
```

If `git describe` finds no tags, fetch the upstream release tags:

```sh
git fetch --no-tags https://github.com/Ardour/ardour.git 'refs/tags/9.*:refs/tags/9.*'
```

Build dependencies are the same as Ardour's; see
<https://ardour.org/development.html>.

**Tests:** `gtk2_ardour/jxmp-tests` runs JXMPOSE's own tests (chord theory
of the Chord Pads; Edit Notes: glides, rendering, the analysis cache). They
are built with every build and need no test framework. Ardour's library
tests need `./waf configure --test` and CppUnit (`gtk2_ardour/artest`).

## License

JXMPOSE is free software under the **GNU General Public License, version 2
or (at your option) any later version** — see [`COPYING`](COPYING). It
contains code from Ardour (© Paul Davis and the Ardour contributors) and
other projects under their own GPL-compatible licenses. Builds with VST3
support include the VST3 SDK under its GPLv3 option, so such binaries are
distributed under GPLv3.

The Barlow typeface is licensed under the SIL Open Font License
([`gtk2_ardour/fonts/OFL-Barlow.txt`](gtk2_ardour/fonts/OFL-Barlow.txt)).
The Leland music font (used for notation) is © MuseScore BVBA, also under
the SIL Open Font License
([`gtk2_ardour/fonts/OFL-Leland.txt`](gtk2_ardour/fonts/OFL-Leland.txt)).

"Ardour" is a trademark of Paul Davis. JXMPOSE uses the name only to state
its origin.
