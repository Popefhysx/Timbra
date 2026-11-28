import SwiftUI

/// The right-hand panel: settings for the selected track, the selected clip, or the mix and
/// master. It follows the workspace (Record → Track, Edit → Clip, Mix → Mix) and can be switched
/// by hand.
struct Inspector: View {
    @EnvironmentObject private var session: Session
    enum Tab: String, CaseIterable { case track = "Track", clip = "Clip", mix = "Mix" }
    @State private var tab: Tab = .track

    var body: some View {
        VStack(spacing: 0) {
            HStack(spacing: 2) {
                ForEach(Tab.allCases, id: \.self) { t in
                    Button { tab = t } label: {
                        Text(t.rawValue).font(.system(size: 13, weight: .semibold))
                            .frame(maxWidth: .infinity).frame(height: 30)
                            .foregroundStyle(tab == t ? .white : Theme.text)
                            .background(RoundedRectangle(cornerRadius: 8).fill(tab == t ? Theme.purple : .clear))
                            .contentShape(RoundedRectangle(cornerRadius: 8))
                    }
                    .buttonStyle(.plain)
                }
            }
            .padding(3)
            .background(RoundedRectangle(cornerRadius: 10).fill(Theme.muted))
            .padding(12)

            ScrollView(.vertical) {
                VStack(alignment: .leading, spacing: 12) {
                    switch tab {
                    case .track: TrackPanel(showChannel: true)
                    case .clip: ClipPanel()
                    case .mix: MixPanel()
                    }
                }
                .padding(.horizontal, 14).padding(.bottom, 16)
            }
        }
        .frame(width: Layout.inspectorWidth)
        .frame(maxHeight: .infinity)
        .background(Theme.card)
        .overlay(alignment: .leading) { Rectangle().fill(Theme.border).frame(width: 1) }
        .onAppear { tab = Self.tab(for: session.workspace) }
        .onChange(of: session.workspace) { _, w in tab = Self.tab(for: w) }
    }

    static func tab(for w: Workspace) -> Tab {
        switch w { case .record: .track; case .edit: .clip; case .mix: .mix }
    }
}

/// A titled, collapsible inspector section.
struct InspectorSection<Content: View>: View {
    let title: String
    @ViewBuilder let content: Content
    @State private var open = true
    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            Button { withAnimation(.easeOut(duration: 0.15)) { open.toggle() } } label: {
                HStack {
                    Text(title).font(.system(size: 14, weight: .semibold))
                    Spacer()
                    Image(systemName: open ? "chevron.up" : "chevron.down").font(.system(size: 11, weight: .semibold))
                        .foregroundStyle(Theme.secondary)
                }
                .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            if open { content }
        }
        .padding(.vertical, 4)
        Divider()
    }
}

struct InspectorRow<Content: View>: View {
    let label: String
    @ViewBuilder let content: Content
    var body: some View {
        HStack(spacing: 8) {
            Text(label).font(.system(size: 12)).foregroundStyle(Theme.secondary).frame(width: 64, alignment: .leading)
            content
        }
    }
}

/// A value box like "+12 dB" at the end of a slider row.
struct ValueBox: View {
    let text: String
    var body: some View {
        Text(text).font(.system(size: 11).monospacedDigit())
            .frame(width: 58, height: 24)
            .background(RoundedRectangle(cornerRadius: 6).fill(Theme.background))
            .overlay(RoundedRectangle(cornerRadius: 6).strokeBorder(Theme.border))
    }
}

// MARK: Track

struct TrackPanel: View {
    @EnvironmentObject private var session: Session
    @EnvironmentObject private var levels: Levels
    var showChannel: Bool
    @State private var openFX: TrackFX?
    @State private var confirmDelete = false

    var body: some View {
        let target = session.project.tracks.first { $0.id == session.selectedTrack } ?? session.project.tracks.first
        if let target {
            let track = session.trackBinding(target.id)
            header(track)
            if showChannel {
                InspectorSection(title: "Input & Recording") { inputSection(track) }
            }
            InspectorSection(title: "Volume & Pan") { channelSection(track) }
            InspectorSection(title: "Effects (FX)") { effectsSection(track) }
        } else {
            Text("Add a track to start.").font(.system(size: 12)).foregroundStyle(Theme.secondary)
        }
    }

    private func header(_ track: Binding<Track>) -> some View {
        HStack(spacing: 8) {
            Image(systemName: track.wrappedValue.armed ? "record.circle.fill" : "mic").font(.system(size: 16))
                .foregroundStyle(track.wrappedValue.armed ? Theme.record : Theme.purple)
            TextField("Name", text: track.name).textFieldStyle(.plain).font(.system(size: 16, weight: .semibold))
            Menu {
                Button("Delete Track…", role: .destructive) { confirmDelete = true }
            } label: { Image(systemName: "ellipsis").font(.system(size: 14, weight: .bold)).frame(width: 26, height: 24) }
            .menuStyle(.button).buttonStyle(.plain).menuIndicator(.hidden).fixedSize()
            .confirmationDialog("Delete “\(track.wrappedValue.name)”?", isPresented: $confirmDelete) {
                let id = track.wrappedValue.id
                Button("Delete Track", role: .destructive) { session.removeTrack(id) }
            } message: {
                Text("Its clips are removed from the project. The recordings stay on disk until you use Delete Unused Recordings.")
            }
        }
        .padding(.bottom, 2)
    }

    @ViewBuilder private func inputSection(_ track: Binding<Track>) -> some View {
        let t = track.wrappedValue
        InspectorRow(label: "Input") {
            Menu {
                ForEach(0..<max(2, session.inputChannels), id: \.self) { c in
                    Button { track.wrappedValue.inputChannel = c; track.wrappedValue.stereo = false } label: {
                        Text("Input \(c + 1) (mono)") + Text(!t.stereo && t.inputChannel == c ? "  ✓" : "")
                    }
                }
                Button { track.wrappedValue.stereo = true } label: {
                    Text("Inputs 1 + 2 (stereo)") + Text(t.stereo ? "  ✓" : "")
                }
                .disabled(session.inputChannels < 2)
            } label: {
                HStack {
                    Text(t.stereo ? "In 1 + 2 (stereo)" : "In \(t.inputChannel + 1)").font(.system(size: 12)).lineLimit(1)
                    Spacer()
                    Image(systemName: "chevron.down").font(.system(size: 9, weight: .bold))
                }
                .padding(.horizontal, 8).frame(height: 26)
                .background(RoundedRectangle(cornerRadius: 6).fill(Theme.card)).overlay(RoundedRectangle(cornerRadius: 6).strokeBorder(Theme.border))
                .contentShape(Rectangle())
            }
            .menuStyle(.button).buttonStyle(.plain).menuIndicator(.hidden)
        }
        InspectorRow(label: "Boost") {
            Slider(value: Binding(get: { track.wrappedValue.boost }, set: { track.wrappedValue.boost = $0.rounded() }), in: 0...24)
                .controlSize(.small)
            ValueBox(text: t.boost == 0 ? "Off" : String(format: "+%.0f dB", t.boost))
        }
        .help("Raises a quiet input before the effects. Doesn't change the recording.")
        InspectorRow(label: "Level") {
            let channels = t.stereo ? [0, 1] : [t.inputChannel]
            let level = min(1, (channels.map { $0 < levels.inputs.count ? levels.inputs[$0] : 0 }.max() ?? 0) * t.boostGain)
            LevelMeter(level: level, vertical: false).frame(height: 6)
        }
        HStack(spacing: 8) {
            PanelToggle(title: t.armed ? "Armed" : "Arm", icon: "record.circle", on: t.armed, tint: Theme.record) { track.wrappedValue.armed.toggle() }
                .disabled(session.isRecording)
            PanelToggle(title: "Monitor", icon: "headphones", on: t.monitor) { track.wrappedValue.monitor.toggle() }
            PanelToggle(title: session.inputOff ? "Mic Off" : "Mic On", icon: session.inputOff ? "mic.slash" : "mic",
                        on: !session.inputOff, tint: session.inputOff ? Theme.record : Theme.purple) { session.toggleInput() }
        }
    }

    @ViewBuilder private func channelSection(_ track: Binding<Track>) -> some View {
        let t = track.wrappedValue
        InspectorRow(label: "Volume") {
            Slider(value: Gain.binding(track.volume)).controlSize(.small)
            ValueBox(text: Gain.dbText(t.volume))
        }
        InspectorRow(label: "Pan") {
            Text("L").font(.system(size: 10)).foregroundStyle(Theme.secondary)
            Slider(value: track.pan, in: -1...1).controlSize(.small)
            Text("R").font(.system(size: 10)).foregroundStyle(Theme.secondary)
            ValueBox(text: t.pan == 0 ? "C" : String(format: "%@%.0f", t.pan < 0 ? "L" : "R", abs(t.pan) * 100))
                .onTapGesture(count: 2) { track.wrappedValue.pan = 0 }
        }
        HStack(spacing: 8) {
            PanelToggle(title: "Mute", icon: "speaker.slash", on: t.mute, tint: Theme.mute) { track.wrappedValue.mute.toggle() }
            PanelToggle(title: "Solo", icon: "s.circle", on: t.solo, tint: Theme.solo) { track.wrappedValue.solo.toggle() }
        }
    }

    @ViewBuilder private func effectsSection(_ track: Binding<Track>) -> some View {
        VStack(spacing: 6) {
            ForEach(TrackFX.allCases, id: \.self) { fx in
                let on = track.wrappedValue.isOn(fx)
                VStack(spacing: 6) {
                    HStack(spacing: 10) {
                        Button { track.wrappedValue.setOn(fx, !on); if !on { openFX = fx } } label: {
                            Image(systemName: "power").font(.system(size: 12, weight: .bold))
                                .foregroundStyle(on ? Theme.purple : Theme.secondary)
                                .frame(width: 24, height: 24)
                                .background(Circle().fill(on ? Theme.lavender : Theme.muted))
                        }
                        .buttonStyle(.plain)
                        .help(on ? "Turn \(fx.longName) off" : "Turn \(fx.longName) on")
                        Button { openFX = openFX == fx ? nil : fx } label: {
                            HStack {
                                Text(fx.longName).font(.system(size: 13, weight: on ? .semibold : .regular))
                                Spacer()
                                Image(systemName: openFX == fx ? "chevron.down" : "chevron.right").font(.system(size: 10, weight: .semibold))
                                    .foregroundStyle(Theme.secondary)
                            }
                            .contentShape(Rectangle())
                        }
                        .buttonStyle(.plain)
                    }
                    .padding(.horizontal, 8).frame(height: 34)
                    .background(RoundedRectangle(cornerRadius: 8).fill(Theme.card))
                    .overlay(RoundedRectangle(cornerRadius: 8).strokeBorder(Theme.border))
                    if openFX == fx { EffectSettingsView(track: track, fx: fx) }
                }
            }
        }
    }
}

struct PanelToggle: View {
    let title: String
    let icon: String
    var on: Bool
    var tint: Color = Theme.purple
    let action: () -> Void
    var body: some View {
        Button(action: action) {
            Label(title, systemImage: icon).font(.system(size: 12, weight: .medium)).lineLimit(1)
                .frame(maxWidth: .infinity).frame(height: 30)
                .foregroundStyle(on ? .white : Theme.text)
                .background(RoundedRectangle(cornerRadius: 8).fill(on ? tint : Theme.card))
                .overlay(RoundedRectangle(cornerRadius: 8).strokeBorder(on ? .clear : Theme.border))
                .contentShape(RoundedRectangle(cornerRadius: 8))
        }
        .buttonStyle(.plain)
    }
}

// MARK: Clip

struct ClipPanel: View {
    @EnvironmentObject private var session: Session

    var body: some View {
        if let ref = session.selection, let clip = session.clip(ref) {
            let name = (clip.file as NSString).deletingPathExtension
            HStack(spacing: 8) {
                Image(systemName: "waveform").font(.system(size: 16)).foregroundStyle(Theme.purple)
                Text(name).font(.system(size: 15, weight: .semibold)).lineLimit(2)
            }
            InspectorSection(title: "Position") {
                InspectorRow(label: "Start") { Text(TimeDisplay.format(clip.start)).font(.system(size: 12).monospacedDigit()) }
                InspectorRow(label: "End") { Text(TimeDisplay.format(clip.end)).font(.system(size: 12).monospacedDigit()) }
                InspectorRow(label: "Length") { Text(TimeDisplay.format(clip.duration)).font(.system(size: 12).monospacedDigit()) }
                Text("Drag the clip to move it, and its edges to trim.").font(.system(size: 11)).foregroundStyle(Theme.secondary)
            }
            InspectorSection(title: "Fades") {
                let maxFade = max(0.01, min(10, clip.duration / 2))
                InspectorRow(label: "Fade in") {
                    Slider(value: Binding(get: { min(clip.fadeIn, maxFade) }, set: { v in session.updateClip(ref) { $0.fadeIn = v } }), in: 0...maxFade)
                        .controlSize(.small)
                    ValueBox(text: String(format: "%.2f s", clip.fadeIn))
                }
                InspectorRow(label: "Fade out") {
                    Slider(value: Binding(get: { min(clip.fadeOut, maxFade) }, set: { v in session.updateClip(ref) { $0.fadeOut = v } }), in: 0...maxFade)
                        .controlSize(.small)
                    ValueBox(text: String(format: "%.2f s", clip.fadeOut))
                }
                if clip.fadeIn > 0 || clip.fadeOut > 0 {
                    Button("Remove Fades") { session.updateClip(ref) { $0.fadeIn = 0; $0.fadeOut = 0 } }.controlSize(.small)
                }
            }
            InspectorSection(title: "Clean-up") {
                if let p = clip.processing, !p.isEmpty {
                    Label(p.summary, systemImage: "sparkles").font(.system(size: 12, weight: .medium)).foregroundStyle(Theme.purple)
                } else {
                    Text("Original recording").font(.system(size: 12)).foregroundStyle(Theme.secondary)
                }
                if let progress = session.processProgress {
                    ProgressView(value: progress).controlSize(.small)
                }
                VStack(spacing: 6) {
                    ForEach([ClipProcessing.QuickFix.cleanVoice, .removeHiss, .louder], id: \.self) { fix in
                        PanelAction(title: fix.title, icon: fix.icon) { session.quickFix(ref, fix) }
                    }
                    PanelAction(title: "Remove Silence", icon: "waveform.path") { session.removeSilenceAutomatically(ref) }
                    PanelAction(title: "Custom Clean Up…", icon: "sparkles") { session.processTarget = ref }
                    PanelAction(title: "Remove Silence Options…", icon: "slider.horizontal.3") { session.silenceTarget = ref }
                    if clip.originalFile != nil {
                        PanelAction(title: "Undo All Clean-Up", icon: "arrow.uturn.backward") { session.removeProcessing(ref) }
                    }
                }
                .disabled(session.processProgress != nil)
            }
            InspectorSection(title: "Split Stems") {
                VStack(spacing: 6) {
                    PanelAction(title: "Vocals + Music", icon: "person.and.background.dotted") { session.splitStems(ref, .vocalsAndMusic) }
                    PanelAction(title: "Vocals, Drums, Bass, Other", icon: "square.stack.3d.up") { session.splitStems(ref, .four) }
                }
                .disabled(session.processProgress != nil)
                Text("Each stem goes on a new track under this one; this track is muted.").font(.system(size: 11)).foregroundStyle(Theme.secondary)
            }
            HStack(spacing: 8) {
                PanelToggle(title: "Split", icon: "scissors", on: false) { session.splitAtPlayhead() }
                PanelToggle(title: "Delete", icon: "trash", on: false) { session.deleteSelectedClip() }
            }
        } else {
            VStack(alignment: .leading, spacing: 8) {
                Image(systemName: "rectangle.dashed").font(.system(size: 22)).foregroundStyle(Theme.secondary)
                Text("No clip selected").font(.system(size: 14, weight: .semibold))
                Text("Click a clip on the timeline to see its position, fades and clean-up here.")
                    .font(.system(size: 12)).foregroundStyle(Theme.secondary).fixedSize(horizontal: false, vertical: true)
            }
            .padding(.top, 8)
            Divider()
            TrackPanel(showChannel: false)
        }
    }
}

struct PanelAction: View {
    let title: String
    let icon: String
    let action: () -> Void
    @Environment(\.isEnabled) private var enabled
    var body: some View {
        Button(action: action) {
            HStack(spacing: 8) {
                Image(systemName: icon).font(.system(size: 12)).foregroundStyle(Theme.purple).frame(width: 18)
                Text(title).font(.system(size: 12, weight: .medium))
                Spacer()
            }
            .padding(.horizontal, 10).frame(height: 30)
            .background(RoundedRectangle(cornerRadius: 8).fill(Theme.card))
            .overlay(RoundedRectangle(cornerRadius: 8).strokeBorder(Theme.border))
            .opacity(enabled ? 1 : 0.45)
            .contentShape(RoundedRectangle(cornerRadius: 8))
        }
        .buttonStyle(.plain)
    }
}

// MARK: Mix

struct MixPanel: View {
    @EnvironmentObject private var session: Session
    @EnvironmentObject private var levels: Levels

    var body: some View {
        InspectorSection(title: "Master") {
            InspectorRow(label: "Volume") {
                Slider(value: Gain.binding(Binding(get: { session.project.masterVolume }, set: { session.project.masterVolume = $0 })))
                    .controlSize(.small)
                ValueBox(text: Gain.dbText(session.project.masterVolume))
            }
            InspectorRow(label: "L") { LevelMeter(level: levels.master.0, vertical: false).frame(height: 6) }
            InspectorRow(label: "R") { LevelMeter(level: levels.master.1, vertical: false).frame(height: 6) }
            if let send = session.sendName {
                Label("Also sending to \(send)", systemImage: "arrow.triangle.branch").font(.system(size: 11)).foregroundStyle(Theme.secondary)
            }
        }
        MasterPluginsView(embedded: true)
        Divider()
        TrackPanel(showChannel: false)
    }
}
