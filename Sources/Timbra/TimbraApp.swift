import SwiftUI

@main
struct TimbraApp: App {
    @NSApplicationDelegateAdaptor(AppDelegate.self) private var delegate
    @StateObject private var session = Session()
    @AppStorage(AppearanceMode.key) private var appearance = AppearanceMode.system.rawValue

    init() {
        if let i = CommandLine.arguments.firstIndex(of: "--selftest") {
            let log = CommandLine.arguments.dropFirst(i + 1).first ?? NSTemporaryDirectory() + "recorder-selftest.txt"
            SelfTest.start(logPath: log)
        }
        if let i = CommandLine.arguments.firstIndex(of: "--inputcheck") {
            let log = CommandLine.arguments.dropFirst(i + 1).first ?? NSTemporaryDirectory() + "recorder-inputcheck.txt"
            InputCheck.start(logPath: log)
        }
    }

    var body: some Scene {
        Window("Timbra", id: "main") {
            ContentView()
                .environmentObject(session)
                .environmentObject(session.clock)
                .environmentObject(session.levels)
                .environmentObject(session.waveforms)
                .frame(minWidth: 1100, minHeight: 660)
                .onAppear {
                    delegate.session = session
                    if let i = CommandLine.arguments.firstIndex(of: "--open"), i + 1 < CommandLine.arguments.count {
                        try? session.open(URL(fileURLWithPath: CommandLine.arguments[i + 1]))
                    }
                }
        }
        .windowStyle(.hiddenTitleBar)
        .defaultSize(width: 1400, height: 820)
        .commands {
            CommandGroup(replacing: .appSettings) {
                Button("Keyboard Shortcuts…") { Shortcuts.shared.showingEditor = true }.keyboardShortcut(",")
            }
            CommandGroup(replacing: .undoRedo) {
                Button("Undo") { session.undo() }.keyboardShortcut("z").disabled(!session.canUndo)
                Button("Redo") { session.redo() }.keyboardShortcut("z", modifiers: [.command, .shift]).disabled(!session.canRedo)
            }
            CommandGroup(replacing: .newItem) {
                Button("New Project") { session.newProject() }.keyboardShortcut("n")
                Button("Open Project…") { session.runOpenPanel() }.keyboardShortcut("o")
            }
            CommandGroup(replacing: .saveItem) {
                Button("Save") { session.saveOrAsk() }.keyboardShortcut("s")
                Button("Save As…") { session.runSaveAsPanel() }.keyboardShortcut("s", modifiers: [.command, .shift])
                Divider()
                Button("Import Audio…") { session.runImportPanel() }.keyboardShortcut("i")
                Divider()
                Button("Export Mix as WAV…") { session.runExportPanel(.wav) }.keyboardShortcut("e")
                Button("Export Mix as M4A…") { session.runExportPanel(.m4a) }.keyboardShortcut("e", modifiers: [.command, .option])
                Divider()
                Button("Delete Unused Recordings…") { session.runCleanUp() }
            }
            CommandMenu("Track") {
                Button("Add Track") { session.addTrack() }.keyboardShortcut("t", modifiers: [.command, .shift])
                Button("Split at Playhead") { session.splitAtPlayhead() }.keyboardShortcut("t")
                Button("Delete Clip") { session.deleteSelectedClip() }.keyboardShortcut(.delete)
                Divider()
                Button("Clean Up Voice") { session.selection.map { session.quickFix($0, .cleanVoice) } }
                    .keyboardShortcut("v", modifiers: [.command, .option]).disabled(session.selection == nil)
                Button("Remove Hiss & Hum") { session.selection.map { session.quickFix($0, .removeHiss) } }
                    .keyboardShortcut("n", modifiers: [.command, .option]).disabled(session.selection == nil)
                Button("Make Louder") { session.selection.map { session.quickFix($0, .louder) } }
                    .keyboardShortcut("l", modifiers: [.command, .option]).disabled(session.selection == nil)
                Button("Remove Silence") { session.selection.map { session.removeSilenceAutomatically($0) } }
                    .keyboardShortcut("s", modifiers: [.command, .option]).disabled(session.selection == nil)
                Divider()
                Button("Split Stems: Vocals + Music") { session.selection.map { session.splitStems($0, .vocalsAndMusic) } }
                    .keyboardShortcut("k", modifiers: [.command, .option]).disabled(session.selection == nil)
                Button("Split Stems: Vocals, Drums, Bass, Other") { session.selection.map { session.splitStems($0, .four) } }
                    .disabled(session.selection == nil)
                Divider()
                Button("Custom Clean Up…") { session.processTarget = session.selection }
                    .keyboardShortcut("e", modifiers: [.command, .option]).disabled(session.selection == nil)
                Button("Remove Silence Options…") { session.silenceTarget = session.selection }
                    .disabled(session.selection == nil)
            }
            CommandGroup(before: .sidebar) {
                ForEach(Workspace.allCases) { w in
                    Button("\(w.rawValue) Workspace") { session.workspace = w }.keyboardShortcut(w.shortcut)
                }
                Button(session.showInspector ? "Hide Inspector" : "Show Inspector") { session.showInspector.toggle() }
                    .keyboardShortcut("i", modifiers: [.command, .option])
                Picker("Appearance", selection: $appearance) {
                    ForEach(AppearanceMode.allCases) { Text($0.rawValue).tag($0.rawValue) }
                }
                Divider()
            }
            CommandMenu("Transport") {
                Button("Play / Stop") { session.togglePlay() }.keyboardShortcut(.return, modifiers: [.command])
                Button("Record") { session.toggleRecord() }.keyboardShortcut("r")
                Button("Return to Start") { session.returnToStart() }.keyboardShortcut(.leftArrow, modifiers: [.command])
                Button("Loop") { session.toggleLoop() }.keyboardShortcut("l")
                Divider()
                Button("Set Loop Start at Playhead") { session.setLoop(start: session.clock.position) }.keyboardShortcut("[")
                Button("Set Loop End at Playhead") { session.setLoop(end: session.clock.position) }.keyboardShortcut("]")
                Divider()
                Button("Zoom In") { session.pointsPerSecond = min(800, session.pointsPerSecond * 1.5) }.keyboardShortcut("=")
                Button("Zoom Out") { session.pointsPerSecond = max(5, session.pointsPerSecond / 1.5) }.keyboardShortcut("-")
            }
        }
    }
}

final class AppDelegate: NSObject, NSApplicationDelegate {
    weak var session: Session?

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }

    /// Projects that already have a folder are saved on quit, so a take is never lost.
    func applicationWillTerminate(_ notification: Notification) {
        guard let session, session.folder != nil else { return }
        session.stop()
        if session.isDirty { try? session.save() }
    }
}
