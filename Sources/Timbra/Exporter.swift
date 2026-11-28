import AVFoundation

enum ExportFormat: String, CaseIterable { case wav, m4a }

/// Renders the mix offline through the same Strip chain the live engine uses.
enum Exporter {
    struct Stats { var frames: Int64 = 0; var peak: [Float] = [0, 0]; var sumSquares: Double = 0
        /// Master plugins that couldn't be loaded for the export (the file was made without them).
        var skipped: [String] = []
        var rms: Double { frames > 0 ? sqrt(sumSquares / Double(frames * 2)) : 0 } }

    /// Fresh instances of the project's master plugins for an offline render, with their saved
    /// settings. Bypassed and live-only plugins (SonoBus) are left out. Call off the main thread.
    static func loadPlugins(_ plugins: [MasterPlugin]) -> (units: [AVAudioUnit], skipped: [String]) {
        var units: [AVAudioUnit] = [], skipped: [String] = []
        for p in plugins where !p.bypass && !p.liveOnly {
            let done = DispatchSemaphore(value: 0)
            var unit: AVAudioUnit?
            AVAudioUnit.instantiate(with: p.description, options: []) { u, _ in unit = u; done.signal() }
            guard done.wait(timeout: .now() + 20) == .success, let unit else { skipped.append(p.name); continue }
            if let data = p.state,
               let state = try? PropertyListSerialization.propertyList(from: data, format: nil) as? [String: Any] {
                unit.auAudioUnit.fullState = state
            }
            units.append(unit)
        }
        return (units, skipped)
    }

    @discardableResult
    static func render(_ project: Project, audioFolder: URL, to url: URL, format: ExportFormat = .wav,
                       range: ClosedRange<Double>? = nil) throws -> Stats {
        let engine = AVAudioEngine()
        try engine.enableManualRenderingMode(.offline, format: Formats.stereo, maximumFrameCount: 4096)
        var strips: [(Strip, Track)] = []
        for track in project.tracks {
            let strip = Strip(engine: engine, meterTap: false)
            strip.apply(track, audible: project.isAudible(track), tempo: project.tempo)
            strips.append((strip, track))
        }
        engine.mainMixerNode.outputVolume = project.masterVolume
        // Master plugins: main mixer → plugin 1 → … → output, as in the live engine.
        let (plugins, skipped) = loadPlugins(project.masterPlugins)
        var previous: AVAudioNode = engine.mainMixerNode
        if !plugins.isEmpty {
            engine.disconnectNodeOutput(engine.mainMixerNode)
            for u in plugins {
                engine.attach(u)
                engine.connect(previous, to: u, format: Formats.stereo)
                previous = u
            }
            engine.connect(previous, to: engine.outputNode, format: Formats.stereo)
        }
        try engine.start()
        defer { engine.stop() }

        let rate = Formats.rate
        let start = range?.lowerBound ?? 0
        let reverbTail = project.tracks.contains { $0.reverb.enabled && project.isAudible($0) } ? 3.0 : 0.05
        // Plugins that look ahead (limiters) delay the sound: drop that much from the start.
        // Plugins with a tail (reverbs, delays) need extra time at the end.
        let latency = Int64((plugins.reduce(0) { $0 + $1.auAudioUnit.latency } * rate).rounded())
        let pluginTail = min(5, plugins.map { $0.auAudioUnit.tailTime }.max() ?? 0)
        let end = range?.upperBound ?? (project.duration + max(reverbTail, pluginTail))
        let from = Int64((start * rate).rounded())
        for (strip, track) in strips {
            strip.schedule(track.clips, audioFolder: audioFolder, from: from, to: nil, base: 0)
            strip.play(at: nil)
        }

        let settings: [String: Any]
        switch format {
        case .wav:
            settings = [AVFormatIDKey: kAudioFormatLinearPCM, AVSampleRateKey: rate, AVNumberOfChannelsKey: 2,
                        AVLinearPCMBitDepthKey: 24, AVLinearPCMIsFloatKey: false, AVLinearPCMIsBigEndianKey: false]
        case .m4a:
            settings = [AVFormatIDKey: kAudioFormatMPEG4AAC, AVSampleRateKey: rate, AVNumberOfChannelsKey: 2,
                        AVEncoderBitRateKey: 256_000]
        }
        try? FileManager.default.removeItem(at: url)
        let file = try AVAudioFile(forWriting: url, settings: settings, commonFormat: .pcmFormatFloat32, interleaved: false)
        let buffer = AVAudioPCMBuffer(pcmFormat: engine.manualRenderingFormat, frameCapacity: engine.manualRenderingMaximumFrameCount)!
        var remaining = max(0, Int64(((end - start) * rate).rounded()))
        var stats = Stats()
        stats.skipped = skipped
        var toSkip = latency
        while toSkip > 0 {
            let n = AVAudioFrameCount(min(Int64(buffer.frameCapacity), toSkip))
            let status = try engine.renderOffline(n, to: buffer)
            if status == .error { throw RecorderError.message("Rendering failed.") }
            if status == .success { toSkip -= Int64(buffer.frameLength) }
        }
        while remaining > 0 {
            let n = AVAudioFrameCount(min(Int64(buffer.frameCapacity), remaining))
            let status = try engine.renderOffline(n, to: buffer)
            guard status == .success else {
                if status == .error { throw RecorderError.message("Rendering failed.") }
                continue
            }
            try file.write(from: buffer)
            let data = buffer.floatChannelData!
            for c in 0..<2 {
                for i in 0..<Int(buffer.frameLength) {
                    let v = data[c][i]
                    stats.peak[c] = max(stats.peak[c], abs(v))
                    stats.sumSquares += Double(v * v)
                }
            }
            stats.frames += Int64(buffer.frameLength)
            remaining -= Int64(buffer.frameLength)
        }
        file.close()
        for (strip, _) in strips { strip.stop() }
        return stats
    }

    /// Peak and RMS of an audio file, for checking exports and takes.
    static func analyze(_ url: URL) throws -> (frames: Int64, channels: Int, peak: Float, rms: Double) {
        let file = try AVAudioFile(forReading: url)
        let buf = AVAudioPCMBuffer(pcmFormat: file.processingFormat, frameCapacity: 65536)!
        var peak: Float = 0, sum = 0.0, count = 0.0
        while file.framePosition < file.length {
            try file.read(into: buf)
            if buf.frameLength == 0 { break }
            for c in 0..<Int(buf.format.channelCount) {
                let d = buf.floatChannelData![c]
                for i in 0..<Int(buf.frameLength) { peak = max(peak, abs(d[i])); sum += Double(d[i] * d[i]); count += 1 }
            }
        }
        return (file.length, Int(file.processingFormat.channelCount), peak, count > 0 ? sqrt(sum / count) : 0)
    }
}

/// Waveform overviews: one peak per 256 frames, kept in memory per audio file.
final class Waveforms: ObservableObject {
    @Published private(set) var peaks: [String: [Float]] = [:]
    private var loading: Set<String> = []

    func set(_ name: String, _ values: [Float]) { peaks[name] = values }
    func clear() { peaks = [:]; loading = [] }

    func load(_ name: String, folder: URL) {
        guard peaks[name] == nil, !loading.contains(name) else { return }
        loading.insert(name)
        let url = folder.appendingPathComponent(name)
        DispatchQueue.global(qos: .utility).async {
            let values = Self.compute(url)
            DispatchQueue.main.async {
                self.loading.remove(name)
                self.peaks[name] = values
            }
        }
    }

    static func compute(_ url: URL) -> [Float] {
        guard let file = try? AVAudioFile(forReading: url) else { return [] }
        let block = InputRecorder.peakBlock
        let buf = AVAudioPCMBuffer(pcmFormat: file.processingFormat, frameCapacity: AVAudioFrameCount(block * 256))!
        var out: [Float] = []
        out.reserveCapacity(Int(file.length) / block + 1)
        while file.framePosition < file.length {
            guard (try? file.read(into: buf)) != nil, buf.frameLength > 0 else { break }
            var i = 0
            let n = Int(buf.frameLength)
            let channels = Int(buf.format.channelCount)
            while i < n {
                var p: Float = 0
                for c in 0..<channels {
                    let d = buf.floatChannelData![c]
                    for j in i..<min(n, i + block) { p = max(p, abs(d[j])) }
                }
                out.append(p)
                i += block
            }
        }
        return out
    }
}
