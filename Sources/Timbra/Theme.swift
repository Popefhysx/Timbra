import SwiftUI

/// Colours from the designer's handoff (Recorder Developer Handoff v1.0), light and dark. Each one
/// follows the window's appearance (Settings › Appearance: System, Light or Dark).
enum Theme {
    static func hex(_ v: UInt32) -> Color { Color(nsColor: ns(v)) }
    private static func ns(_ v: UInt32) -> NSColor {
        NSColor(srgbRed: CGFloat((v >> 16) & 0xFF) / 255, green: CGFloat((v >> 8) & 0xFF) / 255, blue: CGFloat(v & 0xFF) / 255, alpha: 1)
    }
    /// `light` normally, `dark` in dark mode.
    static func dynamic(_ light: UInt32, _ dark: UInt32) -> Color {
        let l = ns(light), d = ns(dark)
        return Color(nsColor: NSColor(name: nil) { appearance in
            appearance.bestMatch(from: [.aqua, .darkAqua]) == .darkAqua ? d : l
        })
    }
    static let purple = dynamic(0x5E45F5, 0x9A87FF)             // accent
    static let purpleHover = dynamic(0x4E37E6, 0xB0A2FF)
    static let purpleSoft = purple.opacity(0.12)
    static let lavender = dynamic(0xF0EDFF, 0x302A4D)           // accent soft
    static let background = dynamic(0xF9F9FB, 0x17181D)
    static let muted = dynamic(0xF3F3F7, 0x30333D)
    static let card = dynamic(0xFFFFFF, 0x22242B)               // surface
    static let border = dynamic(0xE5E5EB, 0x3A3D48)
    static let text = dynamic(0x1C1C29, 0xF3F3F7)
    static let secondary = dynamic(0x737385, 0xA5A8B6)
    static let record = dynamic(0xF2292E, 0xFF4650)
    static let mute = dynamic(0xFF9500, 0xF2A83B)
    static let solo = dynamic(0xF2B31A, 0xE9BD43)
    static let meterGreen = dynamic(0x33CC59, 0x38C981)
    static let meterYellow = dynamic(0xFAD91A, 0xF2D34D)
    static let meterRed = dynamic(0xF2292E, 0xFF5962)
    static let mixGreen = dynamic(0x35A879, 0x4CC38F)
    /// Clip and waveform colours, by track (cycling); a little brighter in dark mode.
    static let waveforms = [dynamic(0x7358F6, 0x8F79FF), dynamic(0x5488E8, 0x6FA0F2), dynamic(0x35A879, 0x4CC38F), dynamic(0xD58B43, 0xE6A25E)]
    static func trackColor(_ index: Int) -> Color { waveforms[((index % waveforms.count) + waveforms.count) % waveforms.count] }
}

/// Settings › Appearance.
enum AppearanceMode: String, CaseIterable, Identifiable {
    case system = "System", light = "Light", dark = "Dark"
    var id: String { rawValue }
    var scheme: ColorScheme? { switch self { case .system: nil; case .light: .light; case .dark: .dark } }
    static let key = "appearance"

    /// Sets the whole app's appearance, so menus, popovers and sheets match the window.
    static func apply(_ raw: String) {
        switch AppearanceMode(rawValue: raw) ?? .system {
        case .system: NSApp.appearance = nil
        case .light: NSApp.appearance = NSAppearance(named: .aqua)
        case .dark: NSApp.appearance = NSAppearance(named: .darkAqua)
        }
    }
}

enum Layout {
    static let sidebarWidth: CGFloat = 250
    static let rulerHeight: CGFloat = 64
    static let rowHeight: CGFloat = 112          // one track: card on the left, lane on the right
    static let masterWidth: CGFloat = 132
    static let inspectorWidth: CGFloat = 300
}

extension View {
    /// White rounded card with a hairline border; purple border when selected.
    func card(selected: Bool = false, radius: CGFloat = 14) -> some View {
        background(RoundedRectangle(cornerRadius: radius).fill(Theme.card)
            .shadow(color: .black.opacity(0.04), radius: 6, y: 2))
        .overlay(RoundedRectangle(cornerRadius: radius)
            .strokeBorder(selected ? Theme.purple : Theme.border, lineWidth: selected ? 1.5 : 1))
    }
}

/// Small square toggle chip (M, S, FX).
struct Chip: View {
    let label: String
    var on: Bool
    var onColor: Color = Theme.purple
    var size: CGFloat = 28
    let action: () -> Void
    var body: some View {
        Button(action: action) {
            Text(label)
                .font(.system(size: size * 0.46, weight: .semibold))
                .frame(minWidth: size, minHeight: size)
                .padding(.horizontal, label.count > 1 ? 4 : 0)
                .foregroundStyle(on ? .white : Theme.text)
                .background(RoundedRectangle(cornerRadius: size * 0.28).fill(on ? onColor : Theme.card))
                .overlay(RoundedRectangle(cornerRadius: size * 0.28).strokeBorder(on ? .clear : Theme.border))
        }
        .buttonStyle(.plain)
    }
}

/// Round transport button.
struct RoundButton<Label: View>: View {
    var size: CGFloat = 46
    /// nil = a plain surface-coloured button with a border.
    var fill: Color? = nil
    let action: () -> Void
    @ViewBuilder let label: Label
    var body: some View {
        Button(action: action) {
            label
                .frame(width: size, height: size)
                .background(Circle().fill(fill ?? Theme.card).shadow(color: .black.opacity(fill == nil ? 0.12 : 0.25), radius: 5, y: 2))
                .overlay(Circle().strokeBorder(fill == nil ? Theme.border : .clear))
                .contentShape(Circle())
        }
        .buttonStyle(.plain)
    }
}

/// Volume slider positions are squared so most of the travel is the useful range;
/// the right end is +6 dB and unity sits at about 70 %.
enum Gain {
    static let max: Float = 2
    static func position(_ gain: Float) -> Double { Double(sqrt(Swift.max(0, gain) / max)) }
    static func gain(_ position: Double) -> Float { Float(position * position) * max }
    static func dbText(_ g: Float) -> String { g < 0.0001 ? "-∞ dB" : String(format: "%.1f dB", 20 * log10(g)) }
    static func binding(_ gain: Binding<Float>) -> Binding<Double> {
        Binding(get: { position(gain.wrappedValue) }, set: { gain.wrappedValue = Gain.gain($0) })
    }
}

/// Level meter on a -60…0 dB scale.
struct LevelMeter: View {
    var level: Float
    var vertical = true
    var body: some View {
        GeometryReader { geo in
            let db = 20 * log10(max(Double(level), 1e-6))
            let frac = max(0, min(1, (db + 60) / 60))
            let gradient = LinearGradient(colors: [Theme.meterGreen, Theme.meterGreen, Theme.meterYellow, Theme.meterRed],
                                          startPoint: vertical ? .bottom : .leading, endPoint: vertical ? .top : .trailing)
            ZStack(alignment: vertical ? .bottom : .leading) {
                Capsule().fill(Theme.text.opacity(0.08))
                Capsule().fill(gradient)
                    .mask(alignment: vertical ? .bottom : .leading) {
                        Rectangle().frame(width: vertical ? nil : geo.size.width * frac,
                                          height: vertical ? geo.size.height * frac : nil)
                    }
            }
        }
    }
}

/// Lays children out left to right, wrapping onto new lines.
struct FlowPills: SwiftUI.Layout {
    var spacing: CGFloat = 5
    func sizeThatFits(proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) -> CGSize {
        arrange(width: proposal.width ?? .infinity, subviews).size
    }
    func placeSubviews(in bounds: CGRect, proposal: ProposedViewSize, subviews: Subviews, cache: inout ()) {
        for (view, point) in zip(subviews, arrange(width: bounds.width, subviews).points) {
            view.place(at: CGPoint(x: bounds.minX + point.x, y: bounds.minY + point.y), proposal: .unspecified)
        }
    }
    private func arrange(width: CGFloat, _ subviews: Subviews) -> (points: [CGPoint], size: CGSize) {
        var points: [CGPoint] = [], x: CGFloat = 0, y: CGFloat = 0, row: CGFloat = 0, widest: CGFloat = 0
        for view in subviews {
            let size = view.sizeThatFits(.unspecified)
            if x > 0, x + size.width > width { x = 0; y += row + spacing; row = 0 }
            points.append(CGPoint(x: x, y: y))
            x += size.width + spacing
            row = max(row, size.height)
            widest = max(widest, x - spacing)
        }
        return (points, CGSize(width: widest, height: y + row))
    }
}
