import SwiftUI

/// The three task workspaces from the designer's handoff. Switching changes only the tool ribbon
/// and the inspector; the project, timeline, playhead, selection and transport stay as they are.
enum Workspace: String, CaseIterable, Identifiable {
    case record = "Record", edit = "Edit", mix = "Mix"
    var id: String { rawValue }
    var icon: String {
        switch self { case .record: "mic.fill"; case .edit: "scissors"; case .mix: "slider.horizontal.3" }
    }
    var tint: Color {
        switch self { case .record: Theme.record; case .edit: Theme.purple; case .mix: Theme.mixGreen }
    }
    var blurb: String {
        switch self {
        case .record: "Capture audio, add tracks and set up inputs."
        case .edit: "Arrange, trim and clean up clips."
        case .mix: "Balance levels, shape the sound and finish the master."
        }
    }
    var shortcut: KeyEquivalent {
        switch self { case .record: "1"; case .edit: "2"; case .mix: "3" }
    }
}

// MARK: top bar

struct TopBar: View {
    @EnvironmentObject private var session: Session
    @State private var showSettings = false
    @State private var fullScreen = NSApp.windows.contains { $0.styleMask.contains(.fullScreen) }

    var body: some View {
        ZStack {
            Theme.card.gesture(WindowDragGesture())
            HStack(spacing: 8) {
                Color.clear.frame(width: fullScreen ? 0 : 66, height: 1)   // room for the window buttons
                WorkspaceTabs()
                ViewThatFits(in: .horizontal) {
                    HStack(spacing: 10) {
                        Rectangle().fill(Theme.border).frame(width: 1, height: 26)
                        Text(session.workspace.rawValue).font(.system(size: 12, weight: .semibold))
                            + Text(" – " + session.workspace.blurb).font(.system(size: 12))
                    }
                    .foregroundStyle(Theme.secondary).lineLimit(1).fixedSize()
                    Color.clear.frame(width: 0, height: 1)
                }
                Spacer(minLength: 8)
                SaveControls()
                ExportButton()
                InputPicker()
                InputSwitch()
                OutputPicker()
                CircleIconButton(icon: "gearshape", help: "Settings: timeline zoom and loop range") { showSettings.toggle() }
                    .popover(isPresented: $showSettings, arrowEdge: .bottom) { SettingsPopover() }
                CircleIconButton(icon: "sidebar.right", on: session.showInspector,
                                 help: session.showInspector ? "Hide the inspector (⌥⌘I)" : "Show the inspector (⌥⌘I)") {
                    session.showInspector.toggle()
                }
            }
            .padding(.horizontal, 16)
        }
        .frame(height: 60)
        .onReceive(NotificationCenter.default.publisher(for: NSWindow.didEnterFullScreenNotification)) { _ in fullScreen = true }
        .onReceive(NotificationCenter.default.publisher(for: NSWindow.didExitFullScreenNotification)) { _ in fullScreen = false }
    }
}

struct WorkspaceTabs: View {
    @EnvironmentObject private var session: Session
    var body: some View {
        HStack(spacing: 6) {
            ForEach(Workspace.allCases) { w in
                let on = session.workspace == w
                Button { session.workspace = w } label: {
                    Label(w.rawValue, systemImage: w.icon)
                        .font(.system(size: 14, weight: .semibold))
                        .padding(.horizontal, 12).frame(height: 36)
                        .foregroundStyle(on ? .white : w.tint)
                        .background(RoundedRectangle(cornerRadius: 10).fill(on ? w.tint : w.tint.opacity(0.1)))
                        .contentShape(RoundedRectangle(cornerRadius: 10))
                }
                .buttonStyle(.plain)
                .help("\(w.rawValue): \(w.blurb) (⌘\(String(w.shortcut.character)))")
            }
        }
        .fixedSize()
    }
}

struct ExportButton: View {
    @EnvironmentObject private var session: Session
    var body: some View {
        Menu {
            Button("Export Mix as WAV…") { session.runExportPanel(.wav) }
            Button("Export Mix as M4A…") { session.runExportPanel(.m4a) }
        } label: {
            Label("Export", systemImage: "square.and.arrow.up").font(.system(size: 14, weight: .medium))
                .padding(.horizontal, 14).frame(height: 40)
                .background(Capsule().fill(Theme.card)).overlay(Capsule().strokeBorder(Theme.border))
                .contentShape(Capsule())
        }
        .menuStyle(.button).buttonStyle(.plain).menuIndicator(.hidden).fixedSize()
        .help("Make one finished audio file of the mix (WAV or M4A), to share or upload. Save keeps the editable project.")
    }
}

struct CircleIconButton: View {
    let icon: String
    var on = false
    let help: String
    let action: () -> Void
    var body: some View {
        Button(action: action) {
            Image(systemName: icon).font(.system(size: 16))
                .foregroundStyle(on ? Theme.purple : Theme.text)
                .frame(width: 40, height: 40)
                .background(Circle().fill(on ? Theme.lavender : Theme.card))
                .overlay(Circle().strokeBorder(Theme.border))
                .contentShape(Circle())
        }
        .buttonStyle(.plain)
        .help(help)
    }
}

// MARK: tool ribbon

/// The workspace's tools, in labelled groups. Track tools act on the selected track (or the first
/// one when none is selected), clip tools on the selected clip.
struct ToolRibbon: View {
    @EnvironmentObject private var session: Session

    var body: some View {
        ScrollView(.horizontal, showsIndicators: false) {
            HStack(alignment: .bottom, spacing: 14) {
                switch session.workspace {
                case .record: recordTools
                case .edit: editTools
                case .mix: mixTools
                }
            }
            .padding(.horizontal, 16).padding(.vertical, 8)
        }
        .frame(height: 66)
        .background(Theme.card)
        .overlay(alignment: .top) { Rectangle().fill(Theme.border).frame(height: 1) }
        .overlay(alignment: .bottom) { Rectangle().fill(Theme.border).frame(height: 1) }
    }

    private var target: (id: UUID, name: String)? {
        let t = session.project.tracks.first { $0.id == session.selectedTrack } ?? session.project.tracks.first
        return t.map { ($0.id, $0.name) }
    }
    private var track: Binding<Track>? { target.map { session.trackBinding($0.id) } }
    private var clipRef: ClipRef? { session.selection }

    // MARK: Record

    @ViewBuilder private var recordTools: some View {
        RibbonGroup(title: "Recording" + (target.map { " · \($0.name)" } ?? "")) {
            if let track {
                RibbonButton(title: track.wrappedValue.armed ? "Armed" : "Arm", icon: "record.circle", on: track.wrappedValue.armed,
                             tint: Theme.record, help: "Arm this track for recording") { track.wrappedValue.armed.toggle() }
                    .disabled(session.isRecording)
            }
            RibbonButton(title: "Disarm All", icon: "circle.slash", help: "Disarm every track") {
                for i in session.project.tracks.indices { session.project.tracks[i].armed = false }
            }
            .disabled(session.isRecording || session.armedTracks.isEmpty)
            RibbonButton(title: "Add Track", icon: "plus", help: "Add a track (⇧⌘T)") { session.addTrack() }
        }
        RibbonDivider()
        RibbonGroup(title: "Monitoring") {
            if let track {
                RibbonButton(title: "Monitor", icon: "headphones", on: track.wrappedValue.monitor,
                             help: Shortcuts.shared.hint("Hear this track's input live, with its effects. Use headphones", .listen)) {
                    track.wrappedValue.monitor.toggle()
                }
            }
            RibbonButton(title: session.inputOff ? "Mic Off" : "Mic On", icon: session.inputOff ? "mic.slash.fill" : "mic.fill",
                         on: !session.inputOff, tint: session.inputOff ? Theme.record : Theme.purple,
                         help: Shortcuts.shared.hint("Switch the input off when you're not using it, so the interface makes no noise", .inputOnOff)) {
                session.toggleInput()
            }
            if let track {
                Menu {
                    ForEach([Float(0), 6, 12, 18, 24], id: \.self) { db in
                        Button { track.wrappedValue.boost = db } label: {
                            Text(db == 0 ? "Off" : String(format: "+%.0f dB", db)) + Text(track.wrappedValue.boost == db ? "  ✓" : "")
                        }
                    }
                } label: {
                    RibbonLabel(title: "Boost " + (track.wrappedValue.boost == 0 ? "Off" : String(format: "+%.0f dB", track.wrappedValue.boost)),
                                icon: "dial.medium", on: track.wrappedValue.boost > 0, tint: Theme.purple, chevron: true)
                }
                .menuStyle(.button).buttonStyle(.plain).menuIndicator(.hidden).fixedSize()
                .help("Raises a quiet input (e.g. a dynamic mic) before the effects")
            }
        }
        RibbonDivider()
        RibbonGroup(title: "Recording Tools") {
            RibbonButton(title: "Count-in", icon: "1.circle", on: session.project.countIn, help: "One bar of clicks before recording starts") {
                session.project.countIn.toggle()
            }
            RibbonButton(title: "Metronome", icon: "metronome", on: session.project.metronome,
                         help: Shortcuts.shared.hint("Click while playing and recording (only you hear it)", .metronome)) {
                session.project.metronome.toggle()
            }
            TempoField()
        }
    }

    // MARK: Edit

    @ViewBuilder private var editTools: some View {
        RibbonGroup(title: "Edit") {
            RibbonButton(title: "Split", icon: "scissors", help: Shortcuts.shared.hint("Split the selected clip (or the selected track's clips) at the playhead", .split)) {
                session.splitAtPlayhead()
            }
            RibbonButton(title: "Delete", icon: "trash", help: Shortcuts.shared.hint("Delete the selected clip", .deleteClip)) {
                session.deleteSelectedClip()
            }
            .disabled(clipRef == nil)
            RibbonButton(title: "Undo", icon: "arrow.uturn.backward", help: "Undo (⌘Z)") { session.undo() }.disabled(!session.canUndo)
            RibbonButton(title: "Redo", icon: "arrow.uturn.forward", help: "Redo (⇧⌘Z)") { session.redo() }.disabled(!session.canRedo)
        }
        RibbonDivider()
        RibbonGroup(title: clipRef == nil ? "Clean-up · select a clip" : "Clean-up") {
            ForEach([ClipProcessing.QuickFix.cleanVoice, .removeHiss, .louder], id: \.self) { fix in
                RibbonButton(title: fix.title, icon: fix.icon, help: "\(fix.title) on the selected clip") {
                    if let r = clipRef { session.quickFix(r, fix) }
                }
            }
            RibbonButton(title: "Remove Silence", icon: "waveform.path", help: "Cut the silent parts of the selected clip (⌥⌘S)") {
                if let r = clipRef { session.removeSilenceAutomatically(r) }
            }
            Menu {
                ForEach(Stems.Mode.allCases, id: \.self) { mode in
                    Button(mode.title.replacingOccurrences(of: "Split Stems: ", with: "")) { if let r = clipRef { session.splitStems(r, mode) } }
                }
            } label: {
                RibbonLabel(title: "Split Stems", icon: "square.stack.3d.up", on: false, tint: Theme.purple, chevron: true)
            }
            .menuStyle(.button).buttonStyle(.plain).menuIndicator(.hidden).fixedSize()
            .help("Separate the selected clip into vocals and instruments, on new tracks")
            RibbonButton(title: "Custom…", icon: "sparkles", help: "Custom Clean Up settings for the selected clip (⌥⌘E)") {
                session.processTarget = clipRef
            }
        }
        .disabled(clipRef == nil || session.processProgress != nil)
        RibbonDivider()
        RibbonGroup(title: "Timeline") {
            RibbonButton(title: "Snap", icon: "square.grid.3x1.below.line.grid.1x2", on: session.project.snap,
                         help: Shortcuts.shared.hint("Snap clips to beats and show bars on the ruler", .snap)) { session.project.snap.toggle() }
            RibbonButton(title: "Loop", icon: "repeat", on: session.project.loopEnabled, help: Shortcuts.shared.hint("Loop", .loop)) {
                session.toggleLoop()
            }
            RibbonButton(title: "", icon: "minus.magnifyingglass", help: "Zoom out (⌘-)") { session.zoom(by: 1 / 1.5) }
            RibbonButton(title: "", icon: "plus.magnifyingglass", help: "Zoom in (⌘=)") { session.zoom(by: 1.5) }
        }
    }

    // MARK: Mix

    @ViewBuilder private var mixTools: some View {
        if let track {
            RibbonGroup(title: "Channel · \(track.wrappedValue.name)") {
                RibbonButton(title: "Mute", icon: "speaker.slash", on: track.wrappedValue.mute, tint: Theme.mute, help: "Mute this track") {
                    track.wrappedValue.mute.toggle()
                }
                RibbonButton(title: "Solo", icon: "s.circle", on: track.wrappedValue.solo, tint: Theme.solo, help: "Solo this track") {
                    track.wrappedValue.solo.toggle()
                }
            }
            RibbonDivider()
            RibbonGroup(title: "Track Effects") {
                ForEach(TrackFX.allCases, id: \.self) { fx in
                    RibbonButton(title: fx.longName, icon: fx.icon, on: track.wrappedValue.isOn(fx), help: "\(fx.longName) on or off. Settings are in the inspector.") {
                        track.wrappedValue.setOn(fx, !track.wrappedValue.isOn(fx))
                        session.showInspector = true
                    }
                }
            }
            RibbonDivider()
        }
        RibbonGroup(title: "Master") {
            PluginsRibbonButton()
            if let name = session.sendName {
                RibbonLabel(title: "Sending to \(name)", icon: "arrow.triangle.branch", on: true, tint: Theme.purple, chevron: false)
                    .help("Also Send To is on (speaker button in the top bar)")
            }
        }
    }
}

struct PluginsRibbonButton: View {
    @EnvironmentObject private var session: Session
    @State private var show = false
    var body: some View {
        let on = session.project.masterPlugins.filter { !$0.bypass }.count
        RibbonButton(title: on == 0 ? "Plugins" : "Plugins \(on)", icon: "puzzlepiece.extension", on: on > 0,
                     help: "Audio Unit plugins on the master output (Waves, SonoBus, …)") { show.toggle() }
            .popover(isPresented: $show, arrowEdge: .bottom) { MasterPluginsView().environmentObject(session) }
    }
}

/// BPM and time signature, compact.
struct TempoField: View {
    @EnvironmentObject private var session: Session
    var body: some View {
        HStack(spacing: 4) {
            TextField("BPM", value: Binding(get: { session.project.tempo }, set: { session.project.tempo = $0 }),
                      format: .number.precision(.fractionLength(0...1)))
                .textFieldStyle(.plain).multilineTextAlignment(.trailing)
                .font(.system(size: 13, weight: .semibold).monospacedDigit()).frame(width: 36)
            Text("BPM").font(.system(size: 10, weight: .medium)).foregroundStyle(Theme.secondary).fixedSize()
            Rectangle().fill(Theme.border).frame(width: 1, height: 16).padding(.horizontal, 2)
            Menu {
                ForEach([2, 3, 4, 5, 6, 7], id: \.self) { n in Button("\(n)/4") { session.project.beatsPerBar = n } }
            } label: {
                Text("\(session.project.beatsPerBar)/4").font(.system(size: 13, weight: .semibold))
            }
            .menuStyle(.button).buttonStyle(.plain).menuIndicator(.hidden).fixedSize()
        }
        .padding(.horizontal, 10).frame(height: 30)
        .background(RoundedRectangle(cornerRadius: 8).fill(Theme.card)).overlay(RoundedRectangle(cornerRadius: 8).strokeBorder(Theme.border))
        .help("Tempo and beats per bar")
    }
}

struct RibbonGroup<Content: View>: View {
    let title: String
    @ViewBuilder let content: Content
    var body: some View {
        VStack(alignment: .leading, spacing: 5) {
            Text(title).font(.system(size: 11, weight: .medium)).foregroundStyle(Theme.secondary).lineLimit(1)
            HStack(spacing: 6) { content }
        }
        .fixedSize()
    }
}

struct RibbonDivider: View {
    var body: some View { Rectangle().fill(Theme.border).frame(width: 1, height: 34).padding(.bottom, 0) }
}

struct RibbonLabel: View {
    let title: String
    let icon: String
    var on = false
    var tint: Color = Theme.purple
    var chevron = false
    @Environment(\.isEnabled) private var enabled
    var body: some View {
        HStack(spacing: 6) {
            Image(systemName: icon).font(.system(size: 13, weight: .medium))
            if !title.isEmpty { Text(title).font(.system(size: 13, weight: .medium)).lineLimit(1) }
            if chevron { Image(systemName: "chevron.down").font(.system(size: 9, weight: .bold)).opacity(0.6) }
        }
        .foregroundStyle(on ? tint : Theme.text)
        .padding(.horizontal, title.isEmpty ? 8 : 11).frame(height: 30)
        .background(RoundedRectangle(cornerRadius: 8).fill(on ? tint.opacity(0.12) : Theme.card))
        .overlay(RoundedRectangle(cornerRadius: 8).strokeBorder(on ? tint.opacity(0.35) : Theme.border))
        .opacity(enabled ? 1 : 0.4)
        .contentShape(RoundedRectangle(cornerRadius: 8))
    }
}

struct RibbonButton: View {
    let title: String
    let icon: String
    var on = false
    var tint: Color = Theme.purple
    let help: String
    let action: () -> Void
    var body: some View {
        Button(action: action) { RibbonLabel(title: title, icon: icon, on: on, tint: tint) }
            .buttonStyle(.plain)
            .help(help)
    }
}

// MARK: status bar

/// Device, format and free disk space, along the bottom.
struct StatusBar: View {
    @EnvironmentObject private var session: Session
    @State private var disk: (free: Int64, total: Int64) = (0, 0)
    private let refresh = Timer.publish(every: 15, on: .main, in: .common).autoconnect()

    var body: some View {
        HStack(spacing: 8) {
            Circle().fill(dotColor).frame(width: 8, height: 8)
            Text(session.inputOff ? "Input off" : session.inputName).lineLimit(1)
            Text("·").foregroundStyle(Theme.secondary)
            Text("48 kHz · 24-bit").foregroundStyle(Theme.secondary)
            if let send = session.sendName {
                Text("·").foregroundStyle(Theme.secondary)
                Text("Sending to \(send)").foregroundStyle(Theme.secondary).lineLimit(1)
            }
            Spacer(minLength: 12)
            if disk.total > 0 {
                Image(systemName: "internaldrive").foregroundStyle(Theme.secondary)
                Text("Disk: " + ByteCountFormatter.string(fromByteCount: disk.free, countStyle: .file) + " free")
                    .foregroundStyle(disk.free < 5_000_000_000 ? Theme.record : Theme.text)
                GeometryReader { geo in
                    ZStack(alignment: .leading) {
                        Capsule().fill(Theme.muted)
                        Capsule().fill(disk.free < 5_000_000_000 ? Theme.record : Theme.meterGreen)
                            .frame(width: geo.size.width * CGFloat(disk.free) / CGFloat(max(1, disk.total)))
                    }
                }
                .frame(width: 90, height: 6)
                .help("Free space where projects are saved")
            }
        }
        .font(.system(size: 11))
        .padding(.horizontal, 16)
        .frame(height: 28)
        .background(Theme.card)
        .overlay(alignment: .top) { Rectangle().fill(Theme.border).frame(height: 1) }
        .onAppear(perform: measure)
        .onReceive(refresh) { _ in measure() }
    }

    private var dotColor: Color {
        if session.inputOff { return Theme.secondary }
        if session.preferredInputUID != nil && session.selectedDevice == nil { return Theme.mute }
        return Theme.meterGreen
    }

    private func measure() {
        let url = session.folder ?? Session.projectsRoot
        let free = DiskSpace.free(at: url)
        let total = (try? url.deletingLastPathComponent().resourceValues(forKeys: [.volumeTotalCapacityKey]).volumeTotalCapacity).flatMap { $0 }
            ?? (try? Session.projectsRoot.resourceValues(forKeys: [.volumeTotalCapacityKey]).volumeTotalCapacity).flatMap { $0 } ?? 0
        disk = (free, Int64(total))
    }
}

extension ClipProcessing.QuickFix {
    var icon: String {
        switch self { case .cleanVoice: "person.wave.2"; case .removeHiss: "wind"; case .louder: "speaker.wave.3" }
    }
}

extension Session {
    func zoom(by factor: Double) { pointsPerSecond = min(800, max(5, pointsPerSecond * factor)) }
}
