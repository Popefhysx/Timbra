# ARCHITECTURE — Timbra

Native macOS multitrack recorder (SwiftUI + AVAudioEngine). A desktop app: no server, no database,
no network. The Windows port guide is `docs/WINDOWS-PORTING.md`.

```yaml
project: Timbra
tagline: Light multitrack recorder for one person and one audio interface
status: wip
stack: [Swift, SwiftUI, AVAudioEngine, CoreAudio, Accelerate]
host: none            # desktop app, installed to ~/Applications by build.sh
plan: free
site: app

components:
  - id: ui
    name: SwiftUI views
    kind: client
    does: Top bar, track cards, timeline, transport, inspector popovers, Denoise sheet
    status: live
  - id: session
    name: Session
    kind: service
    does: App state and every action — transport, record, edit, undo, files, devices, denoise
    status: live
    breaks: {severity: critical, effect: "App unusable", fails: [ui]}
  - id: playback
    name: Playback engine
    kind: pipeline
    does: One Strip per track (boost, gate, 9-band EQ, comp, delay, reverb, fader) to the output, through any master Audio Unit plugins (SonoBus, Waves, Apple; exports render them too, except bypassed ones and SonoBus); optional send tap copying the output to a second device (SendOutput); metronome
    status: live
    breaks: {severity: critical, effect: "No playback, monitoring or export", fails: [export]}
  - id: input
    name: Input recorder
    kind: pipeline
    does: Opens the input device only when needed (closed when the user switches the input off); writes 48 kHz 24-bit takes; meters; monitor ring
    status: live
    breaks: {severity: critical, effect: "Cannot record", degrades: [playback]}
  - id: export
    name: Exporter
    kind: pipeline
    does: Offline render of the mix to WAV or M4A, reusing Strip
    status: live
  - id: denoise
    name: Denoise
    kind: pipeline
    does: Noise-print spectral noise reduction into a new file; original kept
    status: live
  - id: recovery
    name: Recovery
    kind: worker
    does: Disk-space limits, in-progress marker, WAV header repair, restore takes after a crash
    status: live
  - id: voiceclean
    name: Voice Clean
    kind: pipeline
    does: DeepFilterNet 3 keeps the voice and removes any noise, into a new file; original kept
    status: live
    note: Runs the bundled deep-filter CLI (Contents/MacOS) as a subprocess. Missing helper = feature off, not a crash.
  - id: stems
    name: Split Stems
    kind: pipeline
    does: Demucs (htdemucs 4-source) splits a clip into Vocals + Music or 4 stems on new tracks; original track muted
    status: live
    note: Bundled recorder-stems CLI (demucs.cpp + Accelerate, built by build.sh) and htdemucs-4s.bin in Resources. 44.1 kHz in and out, resampled from/to 48 kHz. CPU only, about 2–3x real time.

dependencies:
  - {name: DeepFilterNet v0.5.6 deep-filter CLI, kind: model, tier: primary, used_by: [voiceclean]}
  - {name: Demucs htdemucs 4-source via demucs.cpp, kind: model, tier: primary, used_by: [stems]}

flows:
  - {from: input, to: session, label: takes + peaks}
  - {from: session, to: playback, label: project changes}
  - {from: playback, to: export, label: same strip code}
  - {from: session, to: denoise, label: clip file}
  - {from: session, to: voiceclean, label: clip file}
  - {from: session, to: stems, label: clip region}
  - {from: recovery, to: session, label: recovered takes on launch}
```

**Project format:** a folder with `project.json` + `Audio/*.wav`, specified in
`docs/WINDOWS-PORTING.md` §7. `masterPluginsValue` is shared: Audio Unit entries (Mac) and VST3
entries (Windows, marked `"format"`, FourCCs zero) sit in one array and each app skips the other's.

**Design tokens:** colours, sizes and shared controls are in `Sources/Timbra/Theme.swift`
(`Theme`, `Layout`, `Chip`, `RoundButton`, `LevelMeter`, `FlowPills`), with the values from the
designer's handoff (`docs/design/`). Views use those, not raw values.

**Window layout** (handoff v1.0): `TopBar` (workspace tabs, Save, Export, devices, mic, settings,
inspector toggle) → `ToolRibbon` (tools for `Session.workspace`: Record / Edit / Mix) → timeline
(track cards + lanes) beside the `Inspector` (Track / Clip / Mix tabs, follows the workspace) →
`TransportBar` → `StatusBar`. Switching workspace changes only the ribbon and inspector; starting a
recording switches to Record. Files: `Shell.swift`, `Inspector.swift`, `ContentView.swift`.

**Tests:** `Timbra --selftest <log>`. It runs the real engine end to end and must end with
`RESULT: PASS`.
