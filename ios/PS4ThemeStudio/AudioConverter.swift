import Foundation
import AVFoundation

/// Decodes any AVFoundation-readable audio (MP3, M4A, WAV, ...) to raw PCM16 LE and feeds the native encoders.
enum AudioConverter {
    struct Decoded { let rate: Int; let channels: Int }

    static func decodeToPCM16(source: URL, output: URL) throws -> Decoded {
        let file = try AVAudioFile(forReading: source)
        let inFormat = file.processingFormat
        let channels = min(Int(inFormat.channelCount), 2)
        guard channels >= 1,
              let outFormat = AVAudioFormat(commonFormat: .pcmFormatInt16, sampleRate: inFormat.sampleRate,
                                            channels: AVAudioChannelCount(channels), interleaved: true),
              let converter = AVAudioConverter(from: inFormat, to: outFormat) else {
            throw ThemeError.message("Неподдерживаемый формат аудио.")
        }
        FileManager.default.createFile(atPath: output.path, contents: nil)
        let handle = try FileHandle(forWritingTo: output)
        defer { try? handle.close() }

        let capacity: AVAudioFrameCount = 16384
        guard let inBuf = AVAudioPCMBuffer(pcmFormat: inFormat, frameCapacity: capacity),
              let outBuf = AVAudioPCMBuffer(pcmFormat: outFormat, frameCapacity: capacity) else {
            throw ThemeError.message("Не удалось выделить буфер аудио.")
        }
        var total = 0
        while file.framePosition < file.length {
            try file.read(into: inBuf, frameCount: capacity)
            if inBuf.frameLength == 0 { break }
            outBuf.frameLength = 0
            var consumed = false
            var convError: NSError?
            let status = converter.convert(to: outBuf, error: &convError) { _, inStatus in
                if consumed { inStatus.pointee = .noDataNow; return nil }
                consumed = true
                inStatus.pointee = .haveData
                return inBuf
            }
            if status == .error { throw convError ?? ThemeError.message("Ошибка декодирования аудио.") }
            let bytes = Int(outBuf.frameLength) * channels * 2
            if bytes > 0, let p = outBuf.int16ChannelData?[0] {
                handle.write(Data(bytes: p, count: bytes))
                total += bytes
            }
            if total > 256 * 1024 * 1024 { throw ThemeError.message("Аудио слишком длинное (лимит 256 МБ PCM).") }
        }
        guard total > 0 else { throw ThemeError.message("Файл не содержит аудио.") }
        return Decoded(rate: Int(inFormat.sampleRate), channels: channels)
    }

    /// Music theme profile: PCM -> KVAG (IMA SSI), 44.1 kHz stereo.
    static func toKvag(source: URL, output: URL, workDir: URL) throws {
        let pcm = workDir.appendingPathComponent("decoded.pcm")
        let d = try decodeToPCM16(source: source, output: pcm)
        try Native.encodeKvag(pcm: pcm.path, output: output.path, inRate: d.rate, inChannels: d.channels,
                              outRate: 44100, outChannels: 2).throwIfFailed()
    }

    /// Navigation sounds: PCM -> VAGp/HEVAG 48 kHz stereo.
    static func toVagp(source: URL, output: URL, name: String, workDir: URL) throws {
        let pcm = workDir.appendingPathComponent("decoded.pcm")
        let d = try decodeToPCM16(source: source, output: pcm)
        try Native.encodeVagp(pcm: pcm.path, output: output.path, inRate: d.rate,
                              inChannels: d.channels, name: name).throwIfFailed()
    }
}
