import SwiftUI

struct ContentView: View {
    @EnvironmentObject private var session: Session
    @FocusState private var keysFocused: Bool
    @AppStorage(AppearanceMode.key) private var appearance = AppearanceMode.system.rawValue
    @ObservedObject private var shortcuts = Shortcuts.shared

    var body: some View {
        VStack(spacing: 0) {
            TopBar()
            ToolRibbon()
            HStack(spacing: 0) {
                TimelineArea(focusKeys: { keysFocused = true })
                    .overlay(alignment: .bottom) { ProblemToast() }
                if session.showInspector {
                    Inspector()
                        .transition(.move(edge: .trailing))
                }
            }
            TransportBar()
            StatusBar()
        }
        .ignoresSafeArea(.container, edges: .top)
        .background(Theme.background)
        .sheet(isPresented: Binding(get: { session.processTarget != nil }, set: { if !$0 { session.processTarget = nil } })) {
            if let ref = session.processTarget { ProcessSheet(ref: ref, current: session.clip(ref)?.processing) }
        }
        .sheet(isPresented: Binding(get: { session.silenceTarget != nil }, set: { if !$0 { session.silenceTarget = nil } })) {
            if let ref = session.silenceTarget { SilenceSheet(ref: ref) }
        }
        .foregroundStyle(Theme.text)
        .tint(Theme.purple)
        .preferredColorScheme(AppearanceMode(rawValue: appearance)?.scheme)
        .onAppear { AppearanceMode.apply(appearance) }
        .onChange(of: appearance) { _, v in AppearanceMode.apply(v) }
        .navigationTitle(session.title)
        .focusable()
        .focusEffectDisabled()
        .focused($keysFocused)
        .onAppear { keysFocused = true }
        // Keys are handled by Shortcuts' app-wide monitor; focusing the root here only keeps the
        // track-name field from grabbing the keyboard when the window opens.
        .onAppear { Shortcuts.shared.install(session) }
        .sheet(isPresented: $shortcuts.showingEditor) { ShortcutsEditor() }
    }
}

// MARK: top bar

/// Save button plus a menu for the other project actions.
struct SaveControls: View {
    @EnvironmentObject private var session: Session
    var body: some View {
        HStack(spacing: 0) {
            Button { session.saveOrAsk() } label: {
                HStack(spacing: 6) {
                    Image(systemName: session.isDirty ? "square.and.arrow.down" : "checkmark.circle")
                    Text(session.isDirty || session.folder == nil ? "Save" : "Saved")
                }
                .font(.system(size: 14, weight: .medium))
                .padding(.leading, 16).padding(.trailing, 10).frame(height: 40)
                .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .help("Save the project (⌘S): every track and edit, so you can open it and keep working. To get one audio file to share, use Export.")
            Rectangle().fill(Theme.border).frame(width: 1, height: 22)
            Menu {
                Button("New Project") { session.newProject() }
                Button("Open Project…") { session.runOpenPanel() }
                Button("Save As…") { session.runSaveAsPanel() }
                if let folder = session.folder {
                    Button("Show Project in Finder") { NSWorkspace.shared.activateFileViewerSelecting([folder]) }
                }
                Divider()
                Button("Import Audio…") { session.runImportPanel() }
                Divider()
                HStack {
                Button("Delete Unused Recordings…") { session.runCleanUp() }
                Button("Keyboard Shortcuts…") { Shortcuts.shared.showingEditor = true }
            }
            } label: {
                Image(systemName: "chevron.down").font(.system(size: 11, weight: .semibold))
                    .frame(width: 34, height: 40).contentShape(Rectangle())
            }
            .menuStyle(.button).buttonStyle(.plain).menuIndicator(.hidden).fixedSize()
        }
        .background(Capsule().fill(Theme.card)).overlay(Capsule().strokeBorder(Theme.border))
        .fixedSize()
    }
}

struct InputPicker: View {
    @EnvironmentObject private var session: Session
    var body: some View {
        Menu {
            Button { session.preferredInputUID = nil } label: {
                Text("Automatic (USB interface if connected)") + Text(session.preferredInputUID == nil ? "  ✓" : "")
            }
            Divider()
            ForEach(session.devices) { d in
                Button { session.preferredInputUID = d.id } label: {
                    Text("\(d.name) (\(d.channels) in)") + Text(session.preferredInputUID == d.id ? "  ✓" : "")
                }
            }
        } label: {
            HStack(spacing: 8) {
                Image(systemName: session.inputOff ? "mic.slash" : "mic").font(.system(size: 15))
                Text(label.count > 18 ? String(label.prefix(17)) + "…" : label).font(.system(size: 13, weight: .medium)).lineLimit(1)
                InputMeters()
                Image(systemName: "chevron.down").font(.system(size: 11, weight: .semibold))
            }
            .padding(.horizontal, 12).frame(height: 40)
            .background(Capsule().fill(Theme.card)).overlay(Capsule().strokeBorder(Theme.border))
            .contentShape(Capsule())
        }
        .menuStyle(.button).buttonStyle(.plain).menuIndicator(.hidden).fixedSize()
        .layoutPriority(1)
        .help("Input: \(label). Timbra reconnects to it if it drops out and comes back.")
    }

    private var label: String {
        if let uid = session.preferredInputUID, !session.devices.contains(where: { $0.id == uid }) { return "Default (yours is missing)" }
        if let d = session.activeDevice { return d.name }
        return "Built-in / Default Input"
    }
}

/// Switches the input off (mic closed, no meters, no monitoring) and back on.
struct InputSwitch: View {
    @EnvironmentObject private var session: Session
    var body: some View {
        let off = session.inputOff
        Button { session.toggleInput() } label: {
            Image(systemName: off ? "mic.slash.fill" : "mic.fill").font(.system(size: 15))
                .foregroundStyle(off ? .white : Theme.text)
                .frame(width: 40, height: 40)
                .background(Circle().fill(off ? Theme.record : Theme.card))
                .overlay(Circle().strokeBorder(off ? .clear : Theme.border))
                .contentShape(Circle())
        }
        .buttonStyle(.plain)
        .help(Shortcuts.shared.hint(off ? "Input is off. Click to turn it back on (arming a track or Listen also does)"
                                        : "Turn the input off when you're not using it, so the interface makes no noise", .inputOnOff))
    }
}

/// Where playback, clicks and live monitoring go.
struct OutputPicker: View {
    @EnvironmentObject private var session: Session
    var body: some View {
        Menu {
            Button { session.preferredOutputUID = nil } label: {
                Text("System Output (\(session.outputs.first { $0.objectID == AudioDevices.defaultOutput() }?.name ?? "default"))")
                    + Text(session.preferredOutputUID == nil ? "  ✓" : "")
            }
            Divider()
            ForEach(session.outputs) { d in
                Button { session.preferredOutputUID = d.id } label: {
                    Text(d.name) + Text(session.preferredOutputUID == d.id ? "  ✓" : "")
                }
            }
            Divider()
            Menu("Also Send To (vMix, OBS…)") {
                Button { session.sendOutputUID = nil } label: { Text("Off") + Text(session.sendOutputUID == nil ? "  ✓" : "") }
                Divider()
                ForEach(session.outputs.filter { $0.objectID != session.playback.currentOutputDevice }) { d in
                    Button { session.sendOutputUID = d.id } label: {
                        Text(d.name) + Text(session.sendOutputUID == d.id ? "  ✓" : "")
                    }
                }
            }
        } label: {
            let sending = session.sendOutputUID != nil
            Image(systemName: "speaker.wave.2").font(.system(size: 16))
                .frame(width: 40, height: 40)
                .background(Circle().fill(Theme.card)).overlay(Circle().strokeBorder(sending ? Theme.purple : Theme.border, lineWidth: sending ? 2 : 1))
                .overlay(alignment: .topTrailing) {
                    if sending { Circle().fill(Theme.purple).frame(width: 10, height: 10).overlay(Circle().strokeBorder(.white, lineWidth: 2)) }
                }
                .contentShape(Circle())
        }
        .menuStyle(.button).buttonStyle(.plain).menuIndicator(.hidden).fixedSize()
        .help("Output: \(session.outputName). Playback, the metronome and live monitoring play here."
              + (session.sendName.map { " Also sending to \($0)." } ?? " Also Send To copies it to a second device, such as a virtual cable for vMix."))
    }
}

/// One small live meter per input channel, labelled 1, 2, …
struct InputMeters: View {
    @EnvironmentObject private var levels: Levels
    var body: some View {
        if !levels.inputs.isEmpty {
            VStack(alignment: .leading, spacing: 3) {
                ForEach(Array(levels.inputs.prefix(2).enumerated()), id: \.offset) { i, level in
                    HStack(spacing: 4) {
                        Text("\(i + 1)").font(.system(size: 9, weight: .bold)).foregroundStyle(Theme.secondary)
                        LevelMeter(level: level, vertical: false).frame(width: 40, height: 6)
                    }
                }
            }
            .help("Live level of each input. If a meter stays empty, check the cable, the gain knob and 48V for condenser mics.")
        }
    }
}

struct SettingsPopover: View {
    @EnvironmentObject private var session: Session
    @AppStorage(AppearanceMode.key) private var appearance = AppearanceMode.system.rawValue
    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("Appearance").font(.headline)
            Picker("", selection: $appearance) {
                ForEach(AppearanceMode.allCases) { Text($0.rawValue).tag($0.rawValue) }
            }
            .pickerStyle(.segmented).labelsHidden()
            Divider()
            Text("Timeline zoom").font(.headline)
            Slider(value: Binding(get: { log(session.pointsPerSecond) }, set: { session.pointsPerSecond = exp($0) }),
                   in: log(5)...log(800))
            Divider()
            Text("Loop range").font(.headline)
            HStack {
                Button("Start at Playhead") { session.setLoop(start: session.clock.position) }
                Button("End at Playhead") { session.setLoop(end: session.clock.position) }
            }
            Text(String(format: "%@ – %@", TimeDisplay.format(session.project.loopStart), TimeDisplay.format(session.project.loopEnd)))
                .font(.caption.monospacedDigit()).foregroundStyle(.secondary)
        }
        .padding(16)
        .frame(width: 330)
    }
}

struct ProblemToast: View {
    @EnvironmentObject private var session: Session
    var body: some View {
        if let problem = session.problem {
            HStack(spacing: 10) {
                Image(systemName: "exclamationmark.triangle.fill").foregroundStyle(.orange)
                Text(problem).font(.callout).lineLimit(3)
                Button { session.problem = nil } label: { Image(systemName: "xmark") }.buttonStyle(.plain)
            }
            .padding(.horizontal, 14).padding(.vertical, 10)
            .card(radius: 12)
            .padding(14)
            .frame(maxWidth: 620)
        }
    }
}

// MARK: transport

struct TransportBar: View {
    @EnvironmentObject private var session: Session

    var body: some View {
        HStack(spacing: 14) {
            Spacer()
            RoundButton(size: 50, fill: Theme.record, action: { session.toggleRecord() }) {
                ZStack {
                    Circle().strokeBorder(.white.opacity(session.isRecording ? 1 : 0), lineWidth: 3).padding(5)
                    if session.isRecording {
                        RoundedRectangle(cornerRadius: 3).fill(.white).frame(width: 14, height: 14)
                    } else {
                        Circle().fill(.white).frame(width: 15, height: 15)
                    }
                }
            }
            .help(Shortcuts.shared.hint("Record armed tracks", .record))
            .padding(.trailing, 6)

            HStack(spacing: 8) {
                RoundButton(action: { session.returnToStart() }) {
                    Image(systemName: "backward.fill").font(.system(size: 16))
                }
                .help(Shortcuts.shared.hint("Back to the start", .returnToStart))
                RoundButton(size: 54, fill: Theme.purple, action: { session.togglePlay() }) {
                    Image(systemName: session.isPlaying ? "pause.fill" : "play.fill")
                        .font(.system(size: 20)).foregroundStyle(.white).offset(x: session.isPlaying ? 0 : 2)
                }
                .help(Shortcuts.shared.hint("Play / Pause", .playPause))
                RoundButton(action: { session.setPosition(session.clock.position + 5) }) {
                    Image(systemName: "forward.fill").font(.system(size: 16))
                }
                .help(Shortcuts.shared.hint("Forward 5 seconds", .forward))
                RoundButton(action: { session.stop() }) {
                    RoundedRectangle(cornerRadius: 2).fill(Theme.text).frame(width: 14, height: 14)
                }
                .help("Stop (press twice to go back to the start)")
            }
            .padding(4)
            .background(Capsule().fill(Theme.background))

            Rectangle().fill(Theme.border).frame(width: 1, height: 40).padding(.horizontal, 10)
            TimeDisplay()
            Spacer(minLength: 16)
            // Hidden when the window is too narrow; Record's tool ribbon has the same controls.
            ViewThatFits(in: .horizontal) { TempoControls(); Color.clear.frame(width: 0, height: 1) }
            Spacer(minLength: 16)

            Image(systemName: "speaker.wave.2").font(.system(size: 17)).foregroundStyle(Theme.text)
            Slider(value: Gain.binding(Binding(get: { session.project.masterVolume }, set: { session.project.masterVolume = $0 })))
                .frame(minWidth: 60, maxWidth: 130)
                .help("Master volume")
            Button { session.toggleLoop() } label: {
                Image(systemName: "repeat").font(.system(size: 17, weight: .semibold))
                    .foregroundStyle(session.project.loopEnabled ? .white : Theme.text)
                    .frame(width: 44, height: 44)
                    .background(RoundedRectangle(cornerRadius: 12).fill(session.project.loopEnabled ? Theme.purple : Theme.card))
                    .overlay(RoundedRectangle(cornerRadius: 12).strokeBorder(Theme.border))
            }
            .buttonStyle(.plain)
            .help(Shortcuts.shared.hint("Loop", .loop) + ". Set the loop range in Settings or with ⌘[ and ⌘].")
            .padding(.leading, 12)
            HStack(spacing: 4) {
                Button { session.zoom(by: 1 / 1.5) } label: { Image(systemName: "minus").frame(width: 22, height: 22).contentShape(Rectangle()) }
                    .buttonStyle(.plain).help("Zoom out (⌘-)")
                Image(systemName: "magnifyingglass").font(.system(size: 11)).foregroundStyle(Theme.secondary)
                Button { session.zoom(by: 1.5) } label: { Image(systemName: "plus").frame(width: 22, height: 22).contentShape(Rectangle()) }
                    .buttonStyle(.plain).help("Zoom in (⌘=)")
            }
            .font(.system(size: 13, weight: .semibold))
            .padding(.leading, 8)
        }
        .padding(.horizontal, 22)
        .frame(height: 78)
        .background(Theme.card)
        .overlay(alignment: .top) { Rectangle().fill(Theme.border).frame(height: 1) }
    }
}

/// Metronome, tempo, time signature, count-in and snap.
struct TempoControls: View {
    @EnvironmentObject private var session: Session
    var body: some View {
        HStack(spacing: 6) {
            toggle("metronome", on: session.project.metronome, help: "Metronome click while playing and recording (only you hear it; it's never recorded or exported)") {
                session.project.metronome.toggle()
            }
            HStack(spacing: 3) {
                TextField("BPM", value: Binding(get: { session.project.tempo }, set: { session.project.tempo = $0 }),
                          format: .number.precision(.fractionLength(0...1)))
                    .textFieldStyle(.plain).multilineTextAlignment(.trailing)
                    .font(.system(size: 14, weight: .semibold).monospacedDigit()).frame(width: 38)
                Text("BPM").font(.system(size: 10, weight: .medium)).foregroundStyle(Theme.secondary)
                Menu {
                    ForEach([2, 3, 4, 5, 6, 7], id: \.self) { n in
                        Button("\(n)/4") { session.project.beatsPerBar = n }
                    }
                } label: {
                    Text("\(session.project.beatsPerBar)/4").font(.system(size: 13, weight: .semibold))
                }
                .menuStyle(.button).buttonStyle(.plain).menuIndicator(.hidden).fixedSize()
                .help("Beats per bar")
            }
            .padding(.horizontal, 10).frame(height: 36)
            .background(RoundedRectangle(cornerRadius: 10).fill(Theme.background))
            .help("Tempo")
            toggle("1.circle", on: session.project.countIn, help: "Count-in: one bar of clicks before recording starts") {
                session.project.countIn.toggle()
            }
            toggle("square.grid.3x1.below.line.grid.1x2", on: session.project.snap, help: "Snap clips to beats and show bars on the ruler") {
                session.project.snap.toggle()
            }
        }
        .fixedSize()
    }

    private func toggle(_ icon: String, on: Bool, help: String, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Image(systemName: icon).font(.system(size: 15, weight: .semibold))
                .foregroundStyle(on ? .white : Theme.text)
                .frame(width: 36, height: 36)
                .background(RoundedRectangle(cornerRadius: 10).fill(on ? Theme.purple : Theme.card))
                .overlay(RoundedRectangle(cornerRadius: 10).strokeBorder(on ? .clear : Theme.border))
        }
        .buttonStyle(.plain)
        .help(help)
    }
}

struct TimeDisplay: View {
    @EnvironmentObject private var clock: Clock
    @EnvironmentObject private var session: Session
    var body: some View {
        // Drops the total length when the window is too narrow, rather than wrapping.
        ViewThatFits(in: .horizontal) {
            HStack(spacing: 6) {
                now
                Text("/").foregroundStyle(Theme.secondary)
                Text(Self.format(session.project.duration)).foregroundStyle(Theme.secondary)
            }
            now
        }
        .font(.system(size: 20, weight: .medium).monospacedDigit())
        .lineLimit(1)
        .layoutPriority(1)
    }

    private var now: some View {
        Text(Self.format(clock.position))
            .foregroundStyle(session.isRecording ? Theme.record : Theme.text)
            .fixedSize()
    }
    static func format(_ time: Double) -> String {
        let t = abs(time)
        let m = Int(t) / 60, s = Int(t) % 60, ms = Int((t - floor(t)) * 1000)
        return String(format: "%@%d:%02d.%03d", time < -0.0005 ? "-" : "", m, s, ms)
    }
}

/// Thin vertical fader with a round thumb. Double-click resets to 0 dB.
struct VerticalFader: View {
    @Binding var gain: Float
    var body: some View {
        GeometryReader { geo in
            let h = geo.size.height
            let pos = CGFloat(Gain.position(gain))
            ZStack(alignment: .bottom) {
                Capsule().fill(Theme.text.opacity(0.1)).frame(width: 4)
                Capsule().fill(Theme.purple.opacity(0.5)).frame(width: 4, height: max(0, (h - 22) * pos + 11))
                Circle().fill(.white).frame(width: 22, height: 22)
                    .shadow(color: .black.opacity(0.25), radius: 2, y: 1)
                    .offset(y: -(h - 22) * pos)
            }
            .frame(maxWidth: .infinity)
            .contentShape(Rectangle())
            .gesture(DragGesture(minimumDistance: 0).onChanged { v in
                gain = Gain.gain(Double(min(1, max(0, 1 - (v.location.y - 11) / (h - 22)))))
            })
            .onTapGesture(count: 2) { gain = 1 }
        }
        .frame(width: 26)
    }
}
