# Timbra for Windows

The Windows version of Timbra, in C++ with JUCE 8. It follows `docs/WINDOWS-PORTING.md` and the
designer's handoff in `docs/design/`, and opens the same projects as the Mac app (both ways).

## Download

Windows users get the installer from the repository's **Releases** page:
`Timbra-Setup-<version>.exe`. Until the app is code-signed, Windows may say it protected your PC:
click **More info**, then **Run anyway**.

## What works

- Record / Edit / Mix workspaces with their tool ribbons, the inspector, transport and status
  bar, in the designer's light and dark colours.
- Multitrack recording (any input, mono or stereo pair, Boost, count-in, metronome), saved as 48 kHz
  24-bit WAV with latency compensation; live monitoring through the track's effects.
- Playback with the full track chain: Boost, noise gate, hum filter, low cut, 9-band EQ,
  compressor, tempo-synced delay, reverb, volume, pan, mute and solo; master volume; loop.
- Editing: move, trim, fades, split, delete, snap, undo/redo, drag tracks into order, import audio.
- Projects: new, open, save, save as (same `project.json` as the Mac); export WAV or M4A (AAC, 192 kbit/s).
- Audio device choice (WASAPI and DirectSound; any device Windows offers).
- Clean-up, from the clip menu, the Edit ribbon or the inspector: Clean Up Voice (Voice Clean +
  Enhance), Remove Hiss & Hum (Denoise), Make Louder, Custom Clean Up, Undo All Clean-Up. Always
  from the original recording.
- Remove Silence (automatic, or with options) and Split Stems (Vocals + Music, or 4 stems).
- Master VST3 plugins (Mix ribbon, Master, Plugins): add from the scanned list (cached, with Rescan),
  bypass, show the plugin's window, reorder, remove. They run after the master volume and the
  exports go through fresh copies (latency compensated, tail added; bypassed ones and SonoBus are
  left out). Saved in `project.json`; the Mac's Audio Unit entries are kept untouched.
- Also Send To (Mix ribbon, Master): a copy of the output goes to a second device such as a virtual
  cable for vMix or OBS. Remembered and reopened at launch.
- Keyboard shortcuts you can change (File > Keyboard Shortcuts), the same 13 actions and keys as the Mac.
- Safe recording: it refuses to start without room for 2 minutes + 300 MB, warns under 30 minutes
  left, and stops a take cleanly (keeping it) below 150 MB. If Timbra is closed or crashes mid-take,
  the take is repaired and put back on its track at the next start.
- ASIO drivers, when the build was given the Steinberg ASIO SDK (`-DTIMBRA_ASIO_SDK_DIR=...`; the
  release workflow does this).

## Still to port

Nothing from the Mac version is left to port. Not yet code-signed.

## Build

Needs Visual Studio 2022 or newer (Desktop development with C++) and CMake 3.22+.

```bat
cmake -S windows -B windows\build -A x64
cmake --build windows\build --config Release
windows\build\Timbra_artefacts\Release\Timbra.exe
```

It also builds on macOS for development (`cmake -S windows -B windows/build`), using a local JUCE
checkout with `-DTIMBRA_JUCE_DIR=/path/to/JUCE` if you have one.

## Tests

`Timbra.exe --selftest selftest.txt` runs the checks that don't need audio hardware (mixer levels,
every effect, fades, edits, undo, save/reopen, export, Mac project compatibility, shortcuts, disk
limits, take recovery) and exits 0 when
all pass. `Timbra.exe --screenshot shot.png [dark]` draws the main window to an image.

## Releases

`.github/workflows/windows-release.yml` builds on GitHub's Windows machines, runs the self-test,
makes screenshots and the installer (Inno Setup), and attaches them to the run. Pushing a tag such
as `v0.2.0` also publishes the installer on that tag's GitHub Release. Code signing runs only once
the `WINDOWS_SIGNING_CERT_BASE64` and `WINDOWS_SIGNING_CERT_PASSWORD` secrets are set.

## Licence

Timbra is licensed under the GNU AGPLv3 (see `LICENSE`), as JUCE requires for open-source use.
