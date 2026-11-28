# Timbra

A light multitrack recorder for macOS: record several tracks from an audio interface, edit and mix
them, and export a WAV or M4A. A smaller Studio One, built for one person with one interface.

- **Record:** per-track input (mono or stereo pair), arm, count-in, metronome, live monitoring,
  per-track input Boost for quiet mics, an input on/off switch (closes the mic so the interface stays quiet), and a warning when an armed track hears nothing.
- **Edit:** move, trim, split, fades, delete, snap to beats, undo/redo, import audio files, and
  Remove Silence (cuts quiet stretches, optionally closing the gaps; non-destructive).
- **Mix:** volume, pan, mute, solo, master. Per track: noise gate + hum filter + low cut, a 9-band EQ
  (20 Hz – 20 kHz), compressor, delay (tempo-synced) and reverb. Master plugins: up to 6 Audio Unit effects
  (Waves, SonoBus, Apple's, any AU) on the live output, each with its own window, bypass and saved
  settings. SonoBus there sends everything you hear to a phone. Exports go through them too (with their current settings, latency-corrected), except switched-off plugins and SonoBus.
- **Also Send To:** a second output gets a copy of everything Timbra plays (after the master
  plugins), for example a virtual cable (BlackHole, Loopback) that vMix, OBS or a call app uses as
  its input, while you keep listening on headphones.
- **Clean up:** Denoise learns a noise print (automatically, or from the loop region) and removes
  steady hiss and hum. Voice Clean uses DeepFilterNet (a neural model) to keep the voice and remove
  any noise behind it. Enhance voice (EQ polish, compression, leveling) and clip volume (normalize or
  gain through a limiter) follow in the same Clean Up & Enhance window. All of it works from the
  original recording, which is always kept.
- **Split Stems:** right-click a clip › Split Stems separates it with Meta's Demucs model, offline,
  into Vocals + Music or Vocals, Drums, Bass and Other, each on a new track lined up with the clip
  (the original track is muted). About 2–3 minutes per minute of audio on an M-series Mac.
- **Looks:** light and dark themes (Settings › Appearance: System, Light or Dark), with the
  designer's colours for both.
- **Keys:** Space play/pause, Return back to the start (also mid-take), ⇧Return to the end, ← / → 5 s,
  R record, I listen (the headphones button: hear your input live), ⇧I input on/off, L loop, K metronome, G snap, S split, Delete. All changeable in
  Keyboard Shortcuts (⌘,).
- **Safe:** refuses to record without disk space, stops cleanly when the disk fills, and recovers a
  take cut off by a crash or power loss on the next launch.

## Build and run

Needs macOS 15+ on Apple silicon and Xcode's command-line tools (Swift 5.10+). The first build
downloads DeepFilterNet's `deep-filter` tool (28 MB, checked by SHA-256) into `Vendor/` for Voice
Clean, plus demucs.cpp, Eigen and the Demucs model (84 MB, SHA-256 checked) for Split Stems, and
builds the stem separator with clang. Offline, the app still builds without them. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

```sh
./build.sh              # builds build.noindex/Timbra.app
./build.sh --install    # and copies it to ~/Applications
```

The app is signed with the local "Pope Local Code Signing" certificate when it exists (so macOS keeps
the microphone permission across rebuilds), otherwise ad-hoc.

## Tests

```sh
build.noindex/Timbra.app/Contents/MacOS/Timbra --selftest /tmp/selftest.txt
build.noindex/Timbra.app/Contents/MacOS/Timbra --inputcheck /tmp/inputcheck.txt
```

`--selftest` runs the real engine end to end (recording from the current input, live playback,
offline renders of every effect, denoise, recovery, undo, import, export, save/reopen) and ends the
log with `RESULT: PASS`. `--inputcheck` logs each input channel's level for a few seconds.

## Projects on disk

A project is a folder: `project.json` plus an `Audio/` folder of 48 kHz 24-bit WAVs. The format is
described in [docs/WINDOWS-PORTING.md](docs/WINDOWS-PORTING.md#project-format), so a port can open the
same projects.

## Redesigning the interface

The interface follows the designer's handoff in [docs/design/](docs/design/Recorder-Developer-Handoff.md):
three workspaces (Record, Edit, Mix) that change only the tool ribbon and the inspector, a persistent
timeline and transport, and a status bar. Its SVG icons are in `docs/design/icons` for the Windows
port. [docs/UI-SPEC.md](docs/UI-SPEC.md) is the brief the designer worked from.

## Windows

The Windows version lives in [windows/](windows/README.md) (C++ with JUCE 8). Windows users download
`Timbra-Setup-<version>.exe` from the **Releases** page; GitHub builds it from each `v*` tag. It opens
the same projects as the Mac app. [docs/WINDOWS-PORTING.md](docs/WINDOWS-PORTING.md) is the
reference for the parts still being ported.

## Licence

GNU AGPLv3 (see [LICENSE](LICENSE)). Third-party components are listed in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
