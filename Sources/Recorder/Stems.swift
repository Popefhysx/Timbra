import AVFoundation

/// Splits a clip into stems (vocals, drums, bass, other) with Meta's Demucs model, run offline
/// through the bundled `recorder-stems` tool (demucs.cpp). The model works at 44.1 kHz stereo,
/// so the clip is converted there and back; stems come out as 48 kHz 24-bit stereo WAVs the
/// exact length of the clip.
enum Stems {
    enum Mode: CaseIterable {
        case vocalsAndMusic, four
        var title: String {
            switch self {
            case .vocalsAndMusic: "Split Stems: Vocals + Music"
            case .four: "Split Stems: Vocals, Drums, Bass, Other"
            }
        }
        /// Output stems, each the sum of these model sources.
        var outputs: [(name: String, sources: [String])] {
            switch self {
            case .vocalsAndMusic: [("Vocals", ["vocals"]), ("Music", ["drums", "bass", "other"])]
            case .four: [("Vocals", ["vocals"]), ("Drums", ["drums"]), ("Bass", ["bass"]), ("Other", ["other"])]
            }
        }
    }

    static let modelRate: Double = 44100

    /// Half the performance cores (at least 1).
    static var workers: Int {
        var cores: Int32 = 0
        var size = MemoryLayout<Int32>.size
        if sysctlbyname("hw.perflevel0.physicalcpu", &cores, &size, nil, 0) != 0 || cores <= 0 {
            cores = Int32(ProcessInfo.processInfo.activeProcessorCount / 2)
        }
        return max(1, Int(cores) / 2)
    }
    static let sources = ["drums", "bass", "other", "vocals"]

    static var tool: URL? {
        guard let url = Bundle.main.url(forAuxiliaryExecutable: "recorder-stems"),
              FileManager.default.isExecutableFile(atPath: url.path) else { return nil }
        return url
    }
    static var model: URL? { Bundle.main.url(forResource: "htdemucs-4s", withExtension: "bin") }

    enum Failure: LocalizedError {
        case notInstalled, failed(String)
        var errorDescription: String? {
            switch self {
            case .notInstalled: "Split Stems isn't installed in this copy of Recorder. Rebuild it with build.sh while online."
            case .failed(let why): "Couldn't split the stems. \(why)"
            }
        }
    }

    /// Separates `seconds` of `source` starting at `offset` and writes one WAV per output of
    /// `mode` to `dest(name)`. Runs on the calling (background) thread.
    static func split(source: URL, offset: Double, seconds: Double, mode: Mode, dest: (String) -> URL,
                      progress: @escaping (Double) -> Void) throws -> [(name: String, url: URL)] {
        guard let tool, let model else { throw Failure.notInstalled }
        let work = FileManager.default.temporaryDirectory.appendingPathComponent("stems-\(UUID().uuidString)")
        try FileManager.default.createDirectory(at: work, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: work) }

        // 1. The clip's audio as 44.1 kHz stereo float, interleaved.
        let file = try AVAudioFile(forReading: source)
        let rate = file.processingFormat.sampleRate
        let start = AVAudioFramePosition((offset * rate).rounded())
        let frames = AVAudioFrameCount(min(Double(file.length - start), (seconds * rate).rounded()))
        guard start >= 0, frames > 0 else { throw Failure.failed("The clip is empty.") }
        file.framePosition = start
        let read = AVAudioPCMBuffer(pcmFormat: file.processingFormat, frameCapacity: frames)!
        try file.read(into: read, frameCount: frames)
        let stereo = toStereo(read)
        let input = try resample(stereo, to: modelRate)
        let inputURL = work.appendingPathComponent("in.f32")
        try writeInterleaved(input, to: inputURL)
        progress(0.03)

        // 2. Demucs, reporting each worker thread's progress.
        let run = Process()
        run.executableURL = tool
        // Measured on an M-series Mac: two workers, each with single-threaded Accelerate, beat
        // more workers (which fight over the performance cores and memory) by 25–75 %.
        run.arguments = [model.path, inputURL.path, work.appendingPathComponent("out").path, String(workers)]
        run.environment = ProcessInfo.processInfo.environment.merging(["VECLIB_MAXIMUM_THREADS": "1"]) { $1 }
        let out = Pipe(), errors = Pipe()
        run.standardOutput = out
        run.standardError = errors
        let lock = NSLock()
        var threadProgress: [Int: Double] = [:], threads = 1, pending = ""
        out.fileHandleForReading.readabilityHandler = { handle in
            let text = String(decoding: handle.availableData, as: UTF8.self)
            lock.lock(); defer { lock.unlock() }
            pending += text
            var lines = pending.components(separatedBy: "\n")
            pending = lines.removeLast()
            for line in lines {
                if line.hasPrefix("STARTING"), let n = line.split(separator: " ").dropFirst(3).first.flatMap({ Int($0) }) { threads = max(1, n) }
                // "[THREAD 3] ( 42.000%) …"
                guard line.hasPrefix("[THREAD "), let close = line.firstIndex(of: "]"),
                      let id = Int(line[line.index(line.startIndex, offsetBy: 8)..<close]),
                      let open = line.firstIndex(of: "("), let pct = line.firstIndex(of: "%"), open < pct,
                      let value = Double(line[line.index(after: open)..<pct].trimmingCharacters(in: .whitespaces)) else { continue }
                threadProgress[id] = max(threadProgress[id] ?? 0, value / 100)
                let overall = threadProgress.values.reduce(0, +) / Double(threads)
                progress(0.03 + 0.87 * min(1, overall))
            }
        }
        try run.run()
        let log = errors.fileHandleForReading.readDataToEndOfFile()
        run.waitUntilExit()
        out.fileHandleForReading.readabilityHandler = nil
        guard run.terminationStatus == 0 else {
            let line = String(decoding: log, as: UTF8.self).split(separator: "\n").last.map(String.init) ?? "The separator stopped (\(run.terminationStatus))."
            throw Failure.failed(line)
        }

        // 3. Sum each output's sources, back to 48 kHz, exact length, 24-bit stereo WAV.
        var stems: [String: AVAudioPCMBuffer] = [:]
        for s in sources {
            stems[s] = try readInterleaved(work.appendingPathComponent("out.\(s).f32"), rate: modelRate)
        }
        var results: [(name: String, url: URL)] = []
        let target = AVAudioFrameCount((Double(frames) * Formats.rate / rate).rounded())
        for (i, output) in mode.outputs.enumerated() {
            let parts = output.sources.compactMap { stems[$0] }
            guard let first = parts.first else { throw Failure.failed("The separator didn't write \(output.name).") }
            let sum = AVAudioPCMBuffer(pcmFormat: first.format, frameCapacity: first.frameLength)!
            sum.frameLength = first.frameLength
            for c in 0..<2 {
                let d = sum.floatChannelData![c]
                for k in 0..<Int(sum.frameLength) { d[k] = parts.reduce(0) { $0 + $1.floatChannelData![c][k] } }
            }
            let back = try resample(sum, to: Formats.rate)
            let url = dest(output.name)
            try write(back, frames: target, to: url)
            results.append((output.name, url))
            progress(0.9 + 0.1 * Double(i + 1) / Double(mode.outputs.count))
        }
        return results
    }

    // MARK: audio helpers

    private static func toStereo(_ b: AVAudioPCMBuffer) -> AVAudioPCMBuffer {
        let fmt = AVAudioFormat(standardFormatWithSampleRate: b.format.sampleRate, channels: 2)!
        let out = AVAudioPCMBuffer(pcmFormat: fmt, frameCapacity: b.frameLength)!
        out.frameLength = b.frameLength
        let channels = Int(b.format.channelCount)
        for c in 0..<2 {
            memcpy(out.floatChannelData![c], b.floatChannelData![min(c, channels - 1)], Int(b.frameLength) * 4)
        }
        return out
    }

    static func resample(_ b: AVAudioPCMBuffer, to rate: Double) throws -> AVAudioPCMBuffer {
        if b.format.sampleRate == rate { return b }
        let fmt = AVAudioFormat(standardFormatWithSampleRate: rate, channels: b.format.channelCount)!
        guard let conv = AVAudioConverter(from: b.format, to: fmt) else { throw Failure.failed("Can't convert the sample rate.") }
        conv.sampleRateConverterQuality = AVAudioQuality.max.rawValue
        let capacity = AVAudioFrameCount(Double(b.frameLength) * rate / b.format.sampleRate) + 4096
        let out = AVAudioPCMBuffer(pcmFormat: fmt, frameCapacity: capacity)!
        var given = false
        var error: NSError?
        let status = conv.convert(to: out, error: &error) { _, state in
            if given { state.pointee = .endOfStream; return nil }
            given = true; state.pointee = .haveData; return b
        }
        if status == .error { throw error ?? Failure.failed("Sample-rate conversion failed.") }
        return out
    }

    private static func writeInterleaved(_ b: AVAudioPCMBuffer, to url: URL) throws {
        let n = Int(b.frameLength)
        var data = [Float](repeating: 0, count: n * 2)
        let l = b.floatChannelData![0], r = b.floatChannelData![1]
        for i in 0..<n { data[2 * i] = l[i]; data[2 * i + 1] = r[i] }
        try data.withUnsafeBytes { try Data($0).write(to: url) }
    }

    private static func readInterleaved(_ url: URL, rate: Double) throws -> AVAudioPCMBuffer {
        let data = try Data(contentsOf: url)
        let n = data.count / 8
        let fmt = AVAudioFormat(standardFormatWithSampleRate: rate, channels: 2)!
        let b = AVAudioPCMBuffer(pcmFormat: fmt, frameCapacity: AVAudioFrameCount(max(1, n)))!
        b.frameLength = AVAudioFrameCount(n)
        data.withUnsafeBytes { raw in
            let f = raw.bindMemory(to: Float.self)
            let l = b.floatChannelData![0], r = b.floatChannelData![1]
            for i in 0..<n { l[i] = f[2 * i]; r[i] = f[2 * i + 1] }
        }
        return b
    }

    private static func write(_ b: AVAudioPCMBuffer, frames: AVAudioFrameCount, to url: URL) throws {
        let settings: [String: Any] = [AVFormatIDKey: kAudioFormatLinearPCM, AVSampleRateKey: Formats.rate, AVNumberOfChannelsKey: 2,
                                       AVLinearPCMBitDepthKey: 24, AVLinearPCMIsFloatKey: false, AVLinearPCMIsBigEndianKey: false]
        let file = try AVAudioFile(forWriting: url, settings: settings, commonFormat: .pcmFormatFloat32, interleaved: false)
        let exact = AVAudioPCMBuffer(pcmFormat: b.format, frameCapacity: frames)!
        exact.frameLength = frames
        let copy = Int(min(frames, b.frameLength))
        for c in 0..<2 {
            let d = exact.floatChannelData![c]
            memcpy(d, b.floatChannelData![c], copy * 4)
            if copy < Int(frames) { (copy..<Int(frames)).forEach { d[$0] = 0 } }
        }
        try file.write(from: exact)
    }
}

extension Session {
    /// Splits the clip into stems on new tracks under its track, lined up with it, and mutes the
    /// original track so nothing plays twice. One undo step.
    func splitStems(_ ref: ClipRef, _ mode: Stems.Mode) {
        guard !isRecording, let audio = audioFolder, let c = clip(ref), let t = index(of: ref.track) else { return }
        guard processProgress == nil else { problem = "Still working on the last job. Try again in a moment."; return }
        guard Stems.tool != nil, Stems.model != nil else { problem = Stems.Failure.notInstalled.localizedDescription; return }
        let trackName = project.tracks[t].name
        let base = Self.safe(trackName) + " " + ((c.file as NSString).deletingPathExtension)
        let src = audio.appendingPathComponent(c.file)
        let dest: (String) -> URL = { name in
            var file = "\(base) \(name.lowercased()).wav", n = 2
            while FileManager.default.fileExists(atPath: audio.appendingPathComponent(file).path) { file = "\(base) \(name.lowercased()) \(n).wav"; n += 1 }
            return audio.appendingPathComponent(file)
        }
        processProgress = 0
        problem = String(format: "Splitting stems… about %.0f min for this %.0f s clip.", max(1, (c.duration * 2.5 / 60).rounded()), c.duration)
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            var shown = -1
            let report: (Double) -> Void = { p in
                DispatchQueue.main.async {
                    guard let self else { return }
                    self.processProgress = p
                    let pct = Int(p * 100)
                    if pct / 5 != shown / 5 { shown = pct; self.problem = "Splitting stems… \(pct)%" }
                }
            }
            let result = Result { try Stems.split(source: src, offset: c.offset, seconds: c.duration, mode: mode, dest: dest, progress: report) }
            DispatchQueue.main.async {
                guard let self else { return }
                self.processProgress = nil
                switch result {
                case .success(let stems):
                    guard let t = self.index(of: ref.track) else { return }
                    var p = self.project
                    var new: [Track] = []
                    for stem in stems {
                        var track = Track(name: "\(trackName) \(stem.name)")
                        track.volume = p.tracks[t].volume
                        track.pan = p.tracks[t].pan
                        var clip = Clip(file: stem.url.lastPathComponent, fileLength: c.duration, start: c.start, duration: c.duration)
                        clip.fadeIn = c.fadeIn; clip.fadeOut = c.fadeOut
                        track.clips = [clip]
                        new.append(track)
                        self.waveforms.load(clip.file, folder: audio)
                    }
                    p.tracks[t].mute = true
                    p.tracks.insert(contentsOf: new, at: t + 1)
                    self.asOneUndoStep { self.project = p }
                    try? self.save()
                    self.problem = "Split into \(stems.map(\.name).joined(separator: ", ")) on new tracks. The original track is muted; ⌘Z undoes it."
                case .failure(let error):
                    self.problem = error.localizedDescription
                }
            }
        }
    }
}
