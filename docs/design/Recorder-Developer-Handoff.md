# RECORDER — UI / UX DEVELOPER HANDOFF
**Version 1.0 · 28 November 2026 · macOS + Windows**

## Purpose
Implement a task-based Recorder interface with three persistent workspaces: **Record**, **Edit**, and **Mix**. This is a design/interaction handoff, not a frontend implementation.

## 1. Product and interaction principles
Recorder is a focused multitrack audio recorder/editor for voice, interviews, podcasts and instruments. Borrow professional DAW workflow clarity without reproducing Studio One's complexity.

1. Record/Edit/Mix are modes within the same project, not separate documents.
2. Switching modes changes the tool ribbon and contextual inspector only. Preserve project, timeline, playhead, selection, zoom, loop range, clips, armed state and effect settings.
3. Timeline and transport remain persistent in every mode.
4. Save persists the editable project; Export renders one finished WAV or M4A.
5. Record remains red and unmistakable.
6. Preserve every existing control in the supplied UI-SPEC.md. Regroup/restyle; do not silently remove.
7. Track headers remain vertically aligned with their timeline lanes and scroll together.
8. Minimum hit target 24×24 px; aim for 28–32 px on frequent actions.
9. Keep tooltips for most icon-only controls.
10. Clip editing and clean-up remain non-destructive; preserve originals.

## 2. Global application shell
### Title/menu row
- Windows: in-window File, Edit, Track, Transport, View, Help menu beneath native title bar.
- macOS: support native system menu bar and top-left traffic-light window controls.
- Show project title and Saved / unsaved status.
- Do not require a permanent Recorder logo/wordmark in the compact toolbar.

### Global action row
- **Save** dropdown: New Project, Open Project, Save As, Show Project in Finder / Explorer, Import Audio, Delete Unused Recordings, Keyboard Shortcuts.
- **Export** is separate: WAV and M4A.
- Input selector with device name and input 1/2 activity meters; output selector.
- Global Mic On/Off; Settings; Help.
- Remove obsolete Editor/Split top buttons. Split belongs in Edit tools.

### Persistent transport
Record, Back to Start, Play/Pause, Forward 5 s, Stop; current time/total duration; Metronome, BPM, time signature, Count-in, Snap, master monitoring volume, Loop.
- While recording: Record becomes stop-square-in-ring; time and playhead turn red; live waveform grows in red.
- If Record is invoked in Edit or Mix, switch to Record without losing state, then run existing arming/input safeguards. Never silently start if setup is invalid.

## 3. Workspaces and tool clusters
### RECORD — Capture
**Tracks:** Add Track; Arm selected; Disarm All; input selection (Input 1, Input 2, Stereo 1+2); boost Off / +6 / +12 / +18 / +24 dB.  
**Monitoring:** Mic On/Off; per-track headphone monitoring; input/output device; input meters; missing-input warning.  
**Recording tools:** Count-in and length; Metronome; BPM; time signature; disk-space and recording-safety warnings.  
**Inspector:** selected track input, channel, boost, mic state, monitoring and input level. Track cards retain name, input, arm, mute, solo, FX, headphone monitor, volume and meter.

### EDIT — Arrange and clean up
**Edit tools:** Selection/Pointer; Split at Playhead; trim edges; move clips; fades; delete; Undo/Redo.  
**Timeline:** Snap to beats; Loop range; zoom; playhead navigation; time/bar ruler; track height and horizontal scroll where supported.  
**Clean-up:** Remove Silence; Clean Up Voice; Remove Hiss & Hum; Make Louder; Custom Clean Up; Undo All Clean-Up.  
**Clip context menu:** Split at Playhead; Delete Clip; Remove Fades (if present); all clean-up actions; Remove Silence Options; conditional Undo All Clean-Up.  
**Inspector:** selected clip name, start/end/duration, trim, fades, cleanup state and operations. If no clip is selected, show relevant track editing options.

### MIX — Balance and process
**Channel:** track volume (dB); pan (L100–C–R100); Mute; Solo.  
**Track processing:** Noise Gate; Hum Filter (Off/50/60 Hz); Low Cut; 9-band EQ (20 Hz–20 kHz); Compressor; tempo-synced Delay; Reverb.  
**Master:** master volume/readout; L/R meters; Master Plugins; up to 6 Audio Unit plugins.  
**Inspector:** selected track channel/effect parameters, plus a Master section for master level, meters and plugins.

## 4. Shared timeline and track cards
- Timeline stays visible and structurally consistent in all modes.
- Time ruler; bar numbers when Snap or Metronome is active.
- Playhead purple normally, red while recording.
- Selected lane has subtle tint; clips show readable waveform, selected state and fade handles.
- Loop range on ruler; grid lines when Snap/Metronome is active.
- Dragged-file target uses dashed outline; live take grows in red on light-red clip.
- Track card retains editable name, input chip/boost, arm, mute, solo, FX, headphone monitor, volume and meter.
- States: normal, selected, armed, recording, muted, soloed, monitoring, FX active, input missing/using default, mic off.
- Track settings popover: track name/delete confirmation; effect pills None/Gate/EQ/Comp/Verb/Delay; effect parameters; boost, volume and pan.
- Preserve vertical alignment through scroll, add, delete and reorder.

## 5. Dialogs and popovers
1. **Custom Clean Up (~420 px):** Noise None/Denoise/Voice Clean; learn-from options; Reduction/Strength; Enhance Voice; Volume Unchanged/Normalize/Gain (−12…+24 dB); progress; Remove All, Cancel, Apply.
2. **Remove Silence (~400 px):** threshold, shortest pause, keep-around-sound sliders; Close gaps; All clips on this track; live summary; Cancel and Remove Silence.
3. **Master Plugins (~340 px):** enable, name, maker/loading, Open, reorder/remove menu, empty state, Add Plugin grouped by maker.
4. **Keyboard Shortcuts:** action list, key assignment, Change/Clear, key-capture state, Restore Defaults, Done.
5. **Delete Track:** track-specific confirmation, consequence explanation, red Delete Track.
6. **Track settings:** effect selection and parameters.
7. **Open/Save/Export:** native system dialogs.

Provide disabled, loading/processing and error states where relevant.

## 6. Design tokens
### Light theme
| Token | Value |
|---|---|
| Accent / hover / soft | `#5E45F5` / `#4E37E6` / `#F0EDFF` |
| Background / surface / muted | `#F9F9FB` / `#FFFFFF` / `#F3F3F7` |
| Border | `#E5E5EB` |
| Text / secondary | `#1C1C29` / `#737385` |
| Record / destructive | `#F2292E` |
| Mute / Solo | `#FF9500` / `#F2B31A` |
| Meter green / yellow / red | `#33CC59` / `#FAD91A` / `#F2292E` |
| Waveforms 1–4 | `#7358F6` / `#5488E8` / `#35A879` / `#D58B43` |

### Optional dark theme
| Token | Value |
|---|---|
| Accent / hover / soft | `#9A87FF` / `#B0A2FF` / `#302A4D` |
| Background / surface / muted | `#17181D` / `#22242B` / `#30333D` |
| Border | `#3A3D48` |
| Text / secondary | `#F3F3F7` / `#A5A8B6` |
| Record | `#FF4650` |
| Mute / Solo | `#F2A83B` / `#E9BD43` |
| Meter green / yellow / red | `#38C981` / `#F2D34D` / `#FF5962` |

### Typography and geometry
- macOS SF Pro; Windows Segoe UI; use platform system font stack.
- Section heading 18 px semibold; track name 15–17 px semibold; controls 13–14 px; labels 11–12 px; hints 10 px; time 20 px tabular numerals.
- 4 px spacing base; top/action row 56–64 px; track row 112 px; transport 76–84 px.
- Track column 248–280 px; inspector 280–320 px; minimum window 1100×650 px.
- Cards 12–14 px radius; clips 10–12 px; controls 8–10 px; pills fully rounded.
- Subtle borders over heavy shadows; visible 2 px focus ring.
- Meters −60 to 0 dB with red zone; waveforms readable in compact lanes and long clips.

## 7. Responsive and platform behaviour
At 1100×650: keep mode tabs visible; compact tool ribbon into grouped icon+label controls; inspector may collapse; master controls live in Mix inspector; hide total duration if required. Never hide Record, Play/Pause, Stop, Save, Export or active mode identity. At full-screen, expand timeline first.
- macOS native top-left controls/system menu; Windows native top-right controls/in-window menu.
- Supply SVG icons for both platforms.
- Adapt shortcut labels: ⌘/⌥/⇧ on Mac; Ctrl/Alt/Shift on Windows.

## 8. State inventory / QA
Test: idle; empty project; 8+ tracks; narrow/full screen; armed; recording; playing; monitoring; mic off; input missing; mute; solo; FX; selected track/clip; fades; cleanup badge; processing; loop; snap; metronome; message banner; disk-space warning; input warning; crash/power-loss recovery; dialogs in normal/disabled/processing/error states.
Recording QA: record control changes to stop-square-in-ring; time/playhead red; live waveform grows red; armed state is clear; existing input/disk safeguards remain; device reconnect and interrupted-take recovery continue working.

## 9. Existing features vs proposed enhancements
### Existing functionality to preserve
Multitrack recording from Input 1/Input 2/stereo 1+2; multiple armed tracks; inherited input on new track; count-in/metronome/tempo/time signature; boost to +24 dB; mic on/off; per-track monitoring; device reconnect; meters/no-signal warning; disk checks and interrupted-take recovery; clip move/trim/split/fades/delete; snap/loop/undo/redo; import audio; Remove Silence; Delete Unused Recordings; all clean-up tools; track volume/pan/mute/solo/effects; master volume/meters; up to 6 Audio Unit plugins; New/Open/Save/Save As; WAV/M4A export; SonoBus phone listening; remappable shortcuts.

### Proposed enhancements — confirm with engineering
Three task workspaces and contextual ribbons/inspectors; Welcome Centre with recent projects/templates; multiple take lanes and comping; track height adjustment; expanded zoom; dark theme. Do not present a proposed enhancement as an existing capability until the engine supports it.

## 10. Known product notes
- Current exports do not include master plugins. Keep UI copy accurate until rendering supports them.
- Editor and Split top buttons are redundant; replace with Record/Edit/Mix and place Split in Edit.
- Trim semantics beyond existing clip-edge drag trim were unresolved. Do not invent destructive trim behaviour without confirmation.
- Take comping is proposed, not confirmed.
- Welcome Centre is proposed and not required for the three-mode redesign.

## 11. Developer acceptance criteria
1. Mode switching changes only tool cluster/inspector; project and timeline state persist.
2. Every existing UI-SPEC control remains reachable in the appropriate workspace/context.
3. Transport, Save and Export remain global.
4. Recording is unmistakably red; safety safeguards remain.
5. Track headers and lanes stay aligned.
6. Clip operations remain non-destructive.
7. All track/master effects and settings remain accessible.
8. Dialogs, popovers, warnings, loading and disabled states are implemented.
9. Works at 1100×650 and full-screen on macOS and Windows.
10. SVG icon set, shortcuts and tooltips are used consistently.
11. Regression tests cover record, edit, cleanup, mix, save, export, device reconnect and recovery.

## 12. Suggested implementation sequence
- **Sprint 1 — Shell:** global shell, mode selector, persistent transport, shared timeline, state-preserving mode switching, Save/Export/device controls.
- **Sprint 2 — Record:** track cards, input/monitoring clusters, recording states and warnings.
- **Sprint 3 — Edit:** editing ribbon, clip inspector, clean-up actions and dialogs.
- **Sprint 4 — Mix:** channel controls, effects inspector, master section and plugin popover.
- **Sprint 5 — QA:** narrow/full-screen layouts, macOS/Windows behaviour, regression and recovery tests.

**Package note:** this is a design and interaction handoff, not frontend code. Proposed engine capabilities are explicitly separated from existing functionality.
