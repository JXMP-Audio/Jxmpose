# Installing

## What you need

- **Linux**, 64-bit (x86_64), a distribution from 2024 or newer (Ubuntu 24.04,
  Fedora 40, Debian 13, Arch, openSUSE Tumbleweed …; glibc 2.39 or newer).
- An audio interface or the computer's sound card. JXMPOSE plays through
  **PipeWire** (most current distributions) or **ALSA** directly; JACK works
  too.
- A Windows version is planned; it is not available yet.

## With JXMP Center (recommended)

[JXMP Center](https://github.com/JXMP-Audio/JXMP-Center/releases/latest)
installs, updates and uninstalls all JXMP Audio products.

1. Start JXMP Center and open **Programs**.
2. On the **Jxmpose** card click **Install**. You can choose the folder;
   the default is `~/.local/share/JXMP Audio/Jxmpose`.
3. JXMPOSE appears in your applications menu (*JXMPOSE*), or click
   **Launch** on the card.

When a new version is out, the card shows **Update**. Updates go to the
same folder and keep your settings and sessions.

## By hand

1. Download `Jxmpose-<version>-x86_64.AppImage` from the
   [releases](https://github.com/JXMP-Audio/Jxmpose/releases/latest).
2. Make it executable: right-click › *Properties* › *Allow executing as a
   program*, or in a terminal `chmod +x Jxmpose-*.AppImage`.
3. Double-click it to start.

To update, download the new AppImage and replace the old file. JXMP Center
finds an AppImage you downloaded by hand (in `~/Applications`,
`~/AppImages` or `~/.local/bin`) and can take it over, so later updates come
from there.

## The first start

JXMPOSE opens the **Audio/MIDI Setup** window; see
[Getting started](getting-started.md).

For the lowest latency your user should be allowed to run audio in real time.
Most distributions do this already (PipeWire with *rtkit*, or the `audio` /
`realtime` group). If the Audio/MIDI Setup window warns that real-time
scheduling is not allowed, add your user to that group and log in again.

## Where your things are

| What | Where |
|---|---|
| Your projects (sessions) | the folder you choose when creating a session; each session is one folder |
| Settings, shortcuts, the window layout | `~/.config/jxmpose9` |
| The program | the AppImage file (JXMP Center: `~/.local/share/JXMP Audio/Jxmpose`) |

## Uninstalling

- **JXMP Center:** **Uninstall…** on the card. With *Keep user data* (on by
  default) your settings stay; your sessions are never touched.
- **By hand:** delete the AppImage. To reset or remove the settings, delete
  `~/.config/jxmpose9`.

---

[Contents](README.md) · [Getting started ›](getting-started.md)
