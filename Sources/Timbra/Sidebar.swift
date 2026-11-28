import SwiftUI

/// One track's card in the left column; its height matches the track's lane.
///   ⋮⋮ 1  Name                     ⋯
///   ●  M  S  FX  🎧   ▬▬▬▬ level
///   🎤 In 1 ▾  +12 dB   ───○── volume
/// Drag the ⋮⋮ handle onto another card to move the track there.
struct TrackCard: View {
    @EnvironmentObject private var session: Session
    @EnvironmentObject private var levels: Levels
    @Binding var track: Track
    @State private var showMore = false
    @State private var dropTarget = false

    var body: some View {
        let selected = session.selectedTrack == track.id
        let n = session.index(of: track.id) ?? 0
        let color = Theme.trackColor(n)
        let recording = session.isRecording && track.armed
        VStack(alignment: .leading, spacing: 6) {
            // Row 1: handle, number, name, more
            HStack(spacing: 6) {
                Image(systemName: "line.3.horizontal").font(.system(size: 11, weight: .semibold))
                    .foregroundStyle(Theme.secondary.opacity(0.7))
                    .frame(width: 14, height: 22).contentShape(Rectangle())
                    .draggable(track.id.uuidString) {
                        Text(track.name).font(.system(size: 13, weight: .semibold)).padding(8)
                            .background(RoundedRectangle(cornerRadius: 8).fill(Theme.card))
                    }
                    .help("Drag onto another track to move this one there")
                Text("\(n + 1)").font(.system(size: 12, weight: .bold)).foregroundStyle(color)
                    .frame(width: 22, height: 22)
                    .background(RoundedRectangle(cornerRadius: 6).fill(color.opacity(0.14)))
                TextField("Name", text: $track.name).textFieldStyle(.plain).font(.system(size: 15, weight: .semibold))
                    .foregroundStyle(track.mute ? Theme.secondary : Theme.text)
                Button { openMore() } label: {
                    Image(systemName: "ellipsis").font(.system(size: 14, weight: .bold))
                        .frame(width: 26, height: 22).contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .help("Track settings: effects, volume, pan, delete")
                .popover(isPresented: $showMore, arrowEdge: .trailing) {
                    TrackInspector(track: $track) {
                        showMore = false
                        session.removeTrack(track.id)
                    }
                }
            }
            // Row 2: arm, mute, solo, FX, monitor, level
            HStack(spacing: 5) {
                Button { track.armed.toggle() } label: {
                    ZStack {
                        Circle().strokeBorder(track.armed ? Theme.record : Theme.border, lineWidth: 1.5)
                        Circle().fill(track.armed ? Theme.record : Theme.secondary.opacity(0.35)).padding(6)
                    }
                    .frame(width: 26, height: 26)
                    .background(Circle().fill(Theme.card))
                    .contentShape(Circle())
                }
                .buttonStyle(.plain).disabled(session.isRecording)
                .help(track.armed ? "Armed for recording. Click to disarm" : "Arm for recording")
                Chip(label: "M", on: track.mute, onColor: Theme.mute, size: 26) { track.mute.toggle() }.help("Mute")
                Chip(label: "S", on: track.solo, onColor: Theme.solo, size: 26) { track.solo.toggle() }.help("Solo")
                Chip(label: "FX", on: track.anyFX, size: 26) { openMore() }
                    .help(track.anyFX ? "Effects on: " + TrackFX.allCases.filter { track.isOn($0) }.map(\.longName).joined(separator: ", ") : "Effects for this track")
                Button { track.monitor.toggle() } label: {
                    Image(systemName: "headphones")
                        .font(.system(size: 12, weight: .semibold))
                        .frame(width: 26, height: 26)
                        .foregroundStyle(track.monitor ? .white : Theme.text)
                        .background(RoundedRectangle(cornerRadius: 7).fill(track.monitor ? Theme.purple : Theme.card))
                        .overlay(RoundedRectangle(cornerRadius: 7).strokeBorder(track.monitor ? .clear : Theme.border))
                }
                .buttonStyle(.plain)
                .help(Shortcuts.shared.hint("Monitor: hear this track's input live, with its effects. Use headphones", .listen))
                let channels = track.stereo ? [0, 1] : [track.inputChannel]
                let level: Float = track.armed || track.monitor
                    ? min(1, (channels.map { $0 < levels.inputs.count ? levels.inputs[$0] : 0 }.max() ?? 0) * track.boostGain)
                    : (levels.tracks[track.id] ?? 0)
                LevelMeter(level: level, vertical: false).frame(height: 6).padding(.leading, 3)
                    .help(track.armed || track.monitor ? "Input level" : "Track level")
            }
            // Row 3: input + boost, volume
            HStack(spacing: 6) {
                let missing = !track.stereo && track.inputChannel >= session.inputChannels && session.inputChannels > 0
                Menu {
                    Section("Mono") {
                        ForEach(0..<max(2, session.inputChannels), id: \.self) { c in
                            Button { track.inputChannel = c; track.stereo = false } label: {
                                Text("Input \(c + 1)") + Text(!track.stereo && track.inputChannel == c ? "  ✓" : "")
                            }
                        }
                    }
                    Section("Stereo") {
                        Button { track.stereo = true } label: {
                            Text("Inputs 1 + 2 (left + right)") + Text(track.stereo ? "  ✓" : "")
                        }
                        .disabled(session.inputChannels < 2)
                    }
                    Section("Boost (for quiet mics)") {
                        ForEach([Float(0), 6, 12, 18, 24], id: \.self) { db in
                            Button { track.boost = db } label: {
                                Text(db == 0 ? "Off" : String(format: "+%.0f dB", db)) + Text(track.boost == db ? "  ✓" : "")
                            }
                        }
                    }
                } label: {
                    HStack(spacing: 4) {
                        Image(systemName: session.inputOff ? "mic.slash" : (track.stereo ? "music.note" : "mic"))
                            .font(.system(size: 10, weight: .semibold))
                        Text(track.stereo ? "Stereo" : "In \(track.inputChannel + 1)").font(.system(size: 11, weight: .semibold))
                        if track.boost > 0 {
                            Text(String(format: "+%.0f dB", track.boost)).font(.system(size: 11, weight: .medium)).foregroundStyle(Theme.purple)
                        }
                        Image(systemName: "chevron.down").font(.system(size: 7, weight: .bold)).opacity(0.6)
                    }
                    .foregroundStyle(missing ? Theme.mute : (session.inputOff ? Theme.secondary : Theme.text))
                    .padding(.horizontal, 7).frame(height: 22)
                    .background(Capsule().fill(Theme.background))
                    .overlay(Capsule().strokeBorder(missing ? Theme.mute : Theme.border))
                    .contentShape(Capsule())
                }
                .menuStyle(.button).buttonStyle(.plain).menuIndicator(.hidden).fixedSize()
                .help(missing ? "Input \(track.inputChannel + 1) isn't on this interface. Pick another input."
                      : session.inputOff ? "The input is switched off (mic button in the top bar)."
                      : "Which input of the interface this track records, and how much to boost it")
                Slider(value: Gain.binding($track.volume)).controlSize(.mini)
                    .help("Volume " + Gain.dbText(track.volume))
            }
        }
        .padding(.horizontal, 10).padding(.vertical, 9)
        .card(selected: selected)
        .overlay {
            if recording {
                RoundedRectangle(cornerRadius: 14).strokeBorder(Theme.record, lineWidth: 1.5)
            } else if dropTarget {
                RoundedRectangle(cornerRadius: 14).strokeBorder(Theme.purple, style: StrokeStyle(lineWidth: 2, dash: [6, 4]))
            }
        }
        .contentShape(Rectangle())
        .onTapGesture { session.selectedTrack = track.id }
        .dropDestination(for: String.self) { items, _ in
            guard let id = items.first.flatMap(UUID.init(uuidString:)), id != track.id else { return false }
            session.moveTrack(id, before: track.id)
            return true
        } isTargeted: { dropTarget = $0 }
        .padding(.vertical, 5)
        .frame(height: Layout.rowHeight)
    }

    private func openMore() {
        session.selectedTrack = track.id
        showMore = true
    }
}

/// Settings for the selected track: effects, volume, pan, mute and solo.
struct TrackInspector: View {
    @Binding var track: Track
    var onDelete: () -> Void
    @State private var editing: FX? = nil
    @State private var confirmDelete = false

    typealias FX = TrackFX

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Text(track.name).font(.system(size: 14, weight: .semibold)).lineLimit(1)
                Spacer()
                Button { confirmDelete = true } label: {
                    Image(systemName: "trash").font(.system(size: 12)).foregroundStyle(Theme.record)
                }
                .buttonStyle(.plain)
                .help("Delete track")
                .confirmationDialog("Delete “\(track.name)”?", isPresented: $confirmDelete) {
                    Button("Delete Track", role: .destructive, action: onDelete)
                } message: {
                    Text("Its clips are removed from the project. The recordings stay on disk until you use Delete Unused Recordings.")
                }
            }
            FlowPills(spacing: 4) {
                pill("None", on: !anyFX) {
                    track.eq.enabled = false; track.comp.enabled = false; track.reverb.enabled = false; track.delay.enabled = false
                    track.gate = GateSettings(); editing = nil
                }
                ForEach(FX.allCases, id: \.self) { fx in
                    pill(fx.rawValue, on: isOn(fx), editing: editing == fx) { tap(fx) }
                }
            }
            if let fx = editing { settings(fx) }
            row("Boost") {
                // Rounded to whole dB in the binding rather than with `step:`, which draws a tick mark per step.
                Slider(value: Binding(get: { track.boost }, set: { track.boost = $0.rounded() }), in: 0...24).controlSize(.small)
                Text(track.boost == 0 ? "Off" : String(format: "+%.0f dB", track.boost))
                    .font(.system(size: 11).monospacedDigit()).frame(width: 52, alignment: .trailing)
                    .onTapGesture(count: 2) { track.boost = 0 }
            }
            .help("Raises a quiet input (e.g. a dynamic mic) before the effects. Doesn't change the recording, so you can adjust it later.")
            row("Vol") {
                Slider(value: Gain.binding($track.volume)).controlSize(.small)
                Text(Gain.dbText(track.volume)).font(.system(size: 11).monospacedDigit()).frame(width: 52, alignment: .trailing)
            }
            row("Pan") {
                Slider(value: $track.pan, in: -1...1).controlSize(.small)
                Text(track.pan == 0 ? "C" : String(format: "%@%.0f", track.pan < 0 ? "L" : "R", abs(track.pan) * 100))
                    .font(.system(size: 11).monospacedDigit()).frame(width: 52, alignment: .trailing)
                    .onTapGesture(count: 2) { track.pan = 0 }
            }
        }
        .padding(12)
        .frame(width: 268)
    }

    private func row<Content: View>(_ label: String, @ViewBuilder _ content: () -> Content) -> some View {
        HStack(spacing: 6) {
            Text(label).font(.system(size: 12, weight: .medium)).lineLimit(1).fixedSize().frame(width: 40, alignment: .leading)
            content()
        }
    }

    private var anyFX: Bool { track.eq.enabled || track.comp.enabled || track.reverb.enabled || track.delay.enabled || track.gate.active }

    private func isOn(_ fx: FX) -> Bool { track.isOn(fx) }
    private func setOn(_ fx: FX, _ on: Bool) { track.setOn(fx, on) }

    /// Off → on and show its settings; on and showing → off; on but hidden → show.
    private func tap(_ fx: FX) {
        if !isOn(fx) { setOn(fx, true); editing = fx }
        else if editing == fx { setOn(fx, false); editing = nil }
        else { editing = fx }
    }

    private func pill(_ title: String, on: Bool, editing: Bool = false, action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Text(title).font(.system(size: 11, weight: .medium))
                .padding(.horizontal, 8).frame(height: 22)
                .foregroundStyle(on ? .white : Theme.text)
                .background(Capsule().fill(on ? Theme.purple : Theme.card))
                .overlay(Capsule().strokeBorder(editing ? Theme.purple.opacity(0.5) : (on ? .clear : Theme.border), lineWidth: editing ? 2 : 1))
        }
        .buttonStyle(.plain)
    }

    private func settings(_ fx: FX) -> some View { EffectSettingsView(track: $track, fx: fx) }
}

/// The five track effects, in the order they're shown.
enum TrackFX: String, CaseIterable {
    case gate = "Gate", eq = "EQ", comp = "Comp", reverb = "Verb", delay = "Delay"
    var icon: String {
        switch self { case .gate: "door.left.hand.closed"; case .eq: "number"; case .comp: "chart.line.uptrend.xyaxis"; case .reverb: "waveform"; case .delay: "repeat" }
    }
    var longName: String {
        switch self { case .gate: "Noise Gate"; case .eq: "EQ (9-Band)"; case .comp: "Compressor"; case .reverb: "Reverb"; case .delay: "Delay (Sync)" }
    }
}

extension Track {
    func isOn(_ fx: TrackFX) -> Bool {
        switch fx { case .gate: gate.active; case .eq: eq.enabled; case .comp: comp.enabled; case .reverb: reverb.enabled; case .delay: delay.enabled }
    }
    mutating func setOn(_ fx: TrackFX, _ on: Bool) {
        switch fx {
        case .gate: if on { gate.enabled = true } else { gate = GateSettings() }
        case .eq: eq.enabled = on
        case .comp: comp.enabled = on
        case .reverb: reverb.enabled = on
        case .delay: delay.enabled = on
        }
    }
    var anyFX: Bool { TrackFX.allCases.contains { isOn($0) } }
}

/// One effect's settings, in a lavender panel (track popover and inspector).
struct EffectSettingsView: View {
    @Binding var track: Track
    let fx: TrackFX
    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            switch fx {
            case .gate:
                Toggle("Noise gate", isOn: $track.gate.enabled).font(.system(size: 12, weight: .medium))
                knob("Threshold", $track.gate.threshold, -80...(-10), "dB")
                Picker("Hum filter", selection: $track.gate.humHz) {
                    Text("Off").tag(0); Text("50 Hz").tag(50); Text("60 Hz").tag(60)
                }
                .pickerStyle(.segmented).controlSize(.small).font(.system(size: 12))
                Toggle("Low cut (below 80 Hz)", isOn: $track.gate.lowCut).font(.system(size: 12))
            case .eq:
                GraphicEQ(gains: $track.eq.gains)
            case .comp:
                knob("Threshold", $track.comp.threshold, -40...0, "dB")
                knob("Headroom", $track.comp.headroom, 0.5...20, "dB")
                knob("Makeup", $track.comp.makeup, 0...20, "dB")
            case .reverb:
                Picker("Room", selection: $track.reverb.preset) {
                    ForEach(ReverbSettings.presets.indices, id: \.self) { i in Text(ReverbSettings.presets[i]).tag(i) }
                }
                .controlSize(.small)
                knob("Mix", $track.reverb.mix, 0...100, "%")
            case .delay:
                Picker("Time", selection: $track.delay.note) {
                    ForEach(DelaySettings.notes.indices, id: \.self) { i in Text(DelaySettings.notes[i]).tag(i) }
                }
                .controlSize(.small)
                .help("Echo time in beats, following the project tempo")
                knob("Repeats", $track.delay.feedback, 0...90, "%")
                knob("Mix", $track.delay.mix, 0...100, "%")
                HStack(spacing: 6) {
                    Text("Tone").font(.system(size: 11)).frame(width: 58, alignment: .leading)
                    Slider(value: $track.delay.tone, in: 1000...16000).controlSize(.mini)
                    Text(String(format: "%.0fk", track.delay.tone / 1000)).font(.system(size: 10).monospacedDigit())
                        .frame(width: 40, alignment: .trailing)
                }
                .help("Darker repeats sit behind the voice")
            }
        }
        .padding(8)
        .background(RoundedRectangle(cornerRadius: 8).fill(Theme.lavender.opacity(0.6)))
    }

    private func knob(_ label: String, _ value: Binding<Float>, _ range: ClosedRange<Float>, _ unit: String) -> some View {
        HStack(spacing: 6) {
            Text(label).font(.system(size: 11)).frame(width: 58, alignment: .leading)
            Slider(value: value, in: range).controlSize(.mini)
            Text(String(format: "%.0f %@", value.wrappedValue, unit)).font(.system(size: 10).monospacedDigit())
                .frame(width: 40, alignment: .trailing)
        }
    }
}

/// Nine vertical band sliders, 20 Hz – 20 kHz. The band being touched (or hovered) is named above
/// them with its range and what it does to the sound.
struct GraphicEQ: View {
    @Binding var gains: [Float]
    @State private var focus: Int?

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            HStack(alignment: .firstTextBaseline) {
                if let i = focus {
                    let b = EQSettings.bands[i]
                    VStack(alignment: .leading, spacing: 1) {
                        Text("\(b.name) · \(Self.hz(b.low))–\(Self.hz(b.high)) · \(String(format: "%+.1f dB", gains[i]))")
                            .font(.system(size: 11, weight: .semibold))
                        Text(b.sound).font(.system(size: 10)).foregroundStyle(Theme.secondary)
                    }
                } else {
                    Text("20 Hz – 20 kHz · hover a band").font(.system(size: 11)).foregroundStyle(Theme.secondary)
                }
                Spacer(minLength: 4)
                Button("Flat") { gains = Array(repeating: 0, count: gains.count) }
                    .buttonStyle(.plain).font(.system(size: 10, weight: .medium)).foregroundStyle(Theme.purple)
                    .disabled(gains.allSatisfy { $0 == 0 })
            }
            .frame(height: 28, alignment: .top)
            HStack(spacing: 0) {
                ForEach(EQSettings.bands.indices, id: \.self) { i in
                    VStack(spacing: 3) {
                        BandSlider(gain: Binding(get: { gains[i] }, set: { gains[i] = $0 }),
                                   onActive: { focus = $0 ? i : focus })
                            .frame(height: 84)
                        Text(EQSettings.bands[i].short).font(.system(size: 8).monospacedDigit()).foregroundStyle(Theme.secondary)
                    }
                    .frame(maxWidth: .infinity)
                    .contentShape(Rectangle())
                    .onHover { if $0 { focus = i } }
                    .help("\(EQSettings.bands[i].name) (\(Self.hz(EQSettings.bands[i].low))–\(Self.hz(EQSettings.bands[i].high))): \(EQSettings.bands[i].sound). Double-click to reset.")
                }
            }
        }
    }

    static func hz(_ f: Float) -> String { f >= 1000 ? String(format: f.truncatingRemainder(dividingBy: 1000) == 0 ? "%.0f kHz" : "%.1f kHz", f / 1000) : String(format: "%.0f Hz", f) }
}

/// A small vertical ±12 dB slider: the bar grows up or down from the 0 dB line.
struct BandSlider: View {
    @Binding var gain: Float
    var onActive: (Bool) -> Void = { _ in }

    var body: some View {
        GeometryReader { geo in
            let h = geo.size.height, r = EQSettings.range
            let y = { (g: Float) in CGFloat((r.upperBound - g) / (r.upperBound - r.lowerBound)) * (h - 10) + 5 }
            let mid = y(0), pos = y(gain)
            ZStack(alignment: .top) {
                Capsule().fill(Theme.text.opacity(0.1)).frame(width: 3)
                Rectangle().fill(Theme.border).frame(width: 9, height: 1).offset(y: mid)
                Rectangle().fill(Theme.purple.opacity(0.55)).frame(width: 3, height: abs(pos - mid)).offset(y: min(pos, mid))
                Circle().fill(gain == 0 ? .white : Theme.purple).frame(width: 10, height: 10)
                    .overlay(Circle().strokeBorder(Theme.purple, lineWidth: 1.5))
                    .offset(y: pos - 5)
            }
            .frame(maxWidth: .infinity)
            .contentShape(Rectangle())
            .gesture(DragGesture(minimumDistance: 0)
                .onChanged { v in
                    onActive(true)
                    let t = Float((v.location.y - 5) / (h - 10))
                    let g = r.upperBound - t * (r.upperBound - r.lowerBound)
                    gain = (min(r.upperBound, max(r.lowerBound, g)) * 2).rounded() / 2   // 0.5 dB steps
                })
            .onTapGesture(count: 2) { gain = 0 }
        }
    }
}
