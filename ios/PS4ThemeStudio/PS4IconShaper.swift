import UIKit

/// Rewrites the icons of installed apps on the console with rounded corners.
/// A theme cannot do this: the PS4 takes game icons from appmeta (icon0.png / icon0.dds).
/// Originals are kept next to each file as "*.orig".
enum IconShaper {
    static let cornerRatio: CGFloat = 0.15      // same look as the live preview

    private struct Folder {
        let dir: String
        let pngs: [String]
        let dds: [String]
    }

    private static func folders(_ ftp: FTPClient, _ id: String) -> [Folder] {
        func scan(_ dir: String) -> Folder? {
            guard let items = try? ftp.list(dir) else { return nil }
            let names = items.map { $0.name }
            // icon0.png plus the per-language copies icon0_00.png, icon0_01.png…
            let pngs = names.filter { $0.range(of: "^icon0(_[0-9]{2})?\\.png$", options: .regularExpression) != nil }
            let dds = names.filter { $0.range(of: "^icon0(_[0-9]{2})?\\.dds$", options: .regularExpression) != nil }
            return pngs.isEmpty ? nil : Folder(dir: dir, pngs: pngs, dds: dds)
        }
        let found = ["/user/appmeta/\(id)", "/user/appmeta/external/\(id)"].compactMap { scan($0) }
        if !found.isEmpty { return found }
        return ["/system_data/priv/appmeta/\(id)"].compactMap { scan($0) }
    }

    /// Returns the number of files rewritten.
    static func round(_ ftp: FTPClient, titleId: String) throws -> Int {
        var changed = 0
        for folder in folders(ftp, titleId) {
            for name in folder.pngs {
                let path = "\(folder.dir)/\(name)"
                let current = try ftp.retrieve(path)
                guard let image = UIImage(data: current)?.cgImage else { continue }
                let alreadyRounded = cornersAreClear(image)

                // Backups first, so that the original can never be lost.
                var source = image
                let pngBackup = try? ftp.retrieve(path + ".orig")
                if alreadyRounded, let data = pngBackup, let original = UIImage(data: data)?.cgImage {
                    source = original
                } else {
                    try ftp.store(path + ".orig", data: current)
                }

                let ddsName = String(name.dropLast(4)) + ".dds"
                let ddsPath = "\(folder.dir)/\(ddsName)"
                var oldDDS: Data?
                if folder.dds.contains(ddsName) {
                    let data = try ftp.retrieve(ddsPath)
                    let ddsBackup = try? ftp.retrieve(ddsPath + ".orig")
                    if !alreadyRounded || ddsBackup == nil { try ftp.store(ddsPath + ".orig", data: data) }
                    oldDDS = data
                }

                guard let png = roundedPNG(source) else { continue }
                try ftp.store(path, data: png)
                changed += 1

                if let old = oldDDS, let dds = roundedDDS(source, like: old) {
                    try ftp.store(ddsPath, data: dds)
                    changed += 1
                }
            }
        }
        return changed
    }

    /// Puts the saved originals back. Returns the number of files restored.
    static func restore(_ ftp: FTPClient, titleId: String) throws -> Int {
        var restored = 0
        for folder in folders(ftp, titleId) {
            for name in folder.pngs + folder.dds {
                let path = "\(folder.dir)/\(name)"
                guard let original = try? ftp.retrieve(path + ".orig"), !original.isEmpty else { continue }
                try ftp.store(path, data: original)
                restored += 1
            }
        }
        return restored
    }

    // MARK: Drawing

    private static func context(_ w: Int, _ h: Int, data: UnsafeMutableRawPointer?) -> CGContext? {
        CGContext(data: data, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4,
                  space: CGColorSpaceCreateDeviceRGB(),
                  bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue | CGBitmapInfo.byteOrder32Big.rawValue)
    }

    private static func drawRounded(_ image: CGImage, in ctx: CGContext, width: Int, height: Int, antialias: Bool) {
        let rect = CGRect(x: 0, y: 0, width: width, height: height)
        let radius = CGFloat(min(width, height)) * cornerRatio
        ctx.setAllowsAntialiasing(antialias)
        ctx.setShouldAntialias(antialias)
        ctx.addPath(CGPath(roundedRect: rect, cornerWidth: radius, cornerHeight: radius, transform: nil))
        ctx.clip()
        ctx.interpolationQuality = .high
        ctx.draw(image, in: rect)
    }

    private static func cornersAreClear(_ image: CGImage) -> Bool {
        let w = image.width, h = image.height
        var pixels = [UInt8](repeating: 0, count: w * h * 4)
        pixels.withUnsafeMutableBytes { raw in
            context(w, h, data: raw.baseAddress)?.draw(image, in: CGRect(x: 0, y: 0, width: w, height: h))
        }
        return pixels[3] < 16 && pixels[(w - 1) * 4 + 3] < 16 && pixels[pixels.count - 1] < 16
    }

    private static func roundedPNG(_ image: CGImage) -> Data? {
        let w = image.width, h = image.height
        guard let ctx = context(w, h, data: nil) else { return nil }
        drawRounded(image, in: ctx, width: w, height: h, antialias: true)
        guard let out = ctx.makeImage() else { return nil }
        return UIImage(cgImage: out).pngData()
    }

    // MARK: DDS (DXT1 with 1-bit alpha)

    private static func roundedDDS(_ image: CGImage, like old: Data) -> Data? {
        let head = [UInt8](old.prefix(128))
        guard head.count == 128, head[0] == 0x44, head[1] == 0x44, head[2] == 0x53 else { return nil }
        func u32(_ o: Int) -> Int {
            let b0 = Int(head[o]), b1 = Int(head[o + 1]), b2 = Int(head[o + 2]), b3 = Int(head[o + 3])
            return b0 | (b1 << 8) | (b2 << 16) | (b3 << 24)
        }
        let height = u32(12), width = u32(16), mips = max(1, min(u32(28), 12))
        guard width > 0, height > 0, width <= 2048, height <= 2048 else { return nil }

        var out = header(width: width, height: height, mips: mips)
        var w = width, h = height
        for _ in 0..<mips {
            var pixels = [UInt8](repeating: 0, count: w * h * 4)
            let levelWidth = w, levelHeight = h
            pixels.withUnsafeMutableBytes { raw in
                if let ctx = context(levelWidth, levelHeight, data: raw.baseAddress) {
                    drawRounded(image, in: ctx, width: levelWidth, height: levelHeight, antialias: false)
                }
            }
            appendDXT1(pixels, width: w, height: h, to: &out)
            w = max(1, w / 2)
            h = max(1, h / 2)
        }
        return Data(out)
    }

    private static func header(width: Int, height: Int, mips: Int) -> [UInt8] {
        var out: [UInt8] = Array("DDS ".utf8)
        func put(_ v: Int) {
            for shift in [0, 8, 16, 24] { out.append(UInt8((v >> shift) & 255)) }
        }
        put(124)
        put(mips > 1 ? 0xA1007 : 0x81007)
        put(height)
        put(width)
        put(((width + 3) / 4) * ((height + 3) / 4) * 8)
        put(0)
        put(mips)
        for _ in 0..<11 { put(0) }
        put(32)
        put(0x4)
        out.append(contentsOf: Array("DXT1".utf8))
        for _ in 0..<5 { put(0) }
        put(mips > 1 ? 0x401008 : 0x1000)
        for _ in 0..<4 { put(0) }
        return out
    }

    private static func pack(_ c: SIMD3<Float>) -> UInt16 {
        let r = UInt16((c.x * 31 / 255).rounded())
        let g = UInt16((c.y * 63 / 255).rounded())
        let b = UInt16((c.z * 31 / 255).rounded())
        return (r << 11) | (g << 5) | b
    }

    private static func unpack(_ v: UInt16) -> SIMD3<Float> {
        let r = Float((v >> 11) & 31) * 255 / 31
        let g = Float((v >> 5) & 63) * 255 / 63
        let b = Float(v & 31) * 255 / 31
        return SIMD3<Float>(r, g, b)
    }

    private static func appendDXT1(_ px: [UInt8], width: Int, height: Int, to out: inout [UInt8]) {
        for by in stride(from: 0, to: height, by: 4) {
            for bx in stride(from: 0, to: width, by: 4) {
                var colors = [SIMD3<Float>](repeating: SIMD3<Float>(0, 0, 0), count: 16)
                var opaque = [Bool](repeating: false, count: 16)
                var solid: [SIMD3<Float>] = []
                for i in 0..<16 {
                    let x = min(bx + i % 4, width - 1), y = min(by + i / 4, height - 1)
                    let o = (y * width + x) * 4
                    colors[i] = SIMD3<Float>(Float(px[o]), Float(px[o + 1]), Float(px[o + 2]))
                    opaque[i] = px[o + 3] >= 128
                    if opaque[i] { solid.append(colors[i]) }
                }
                if solid.isEmpty {
                    out.append(contentsOf: [0, 0, 0, 0, 255, 255, 255, 255])
                    continue
                }
                var mean = SIMD3<Float>(0, 0, 0)
                for c in solid { mean += c }
                mean /= Float(solid.count)
                var axis = SIMD3<Float>(0.577, 0.577, 0.577)
                for _ in 0..<4 {
                    var next = SIMD3<Float>(0, 0, 0)
                    for c in solid {
                        let d = c - mean
                        next += d * (d * axis).sum()
                    }
                    let length = (next * next).sum().squareRoot()
                    if length < 0.001 { break }
                    axis = next / length
                }
                var low = solid[0], high = solid[0]
                var lowP = (solid[0] * axis).sum(), highP = lowP
                for c in solid {
                    let p = (c * axis).sum()
                    if p < lowP { lowP = p; low = c }
                    if p > highP { highP = p; high = c }
                }
                var c0 = pack(high), c1 = pack(low)
                let hasHole = solid.count < 16
                // c0 <= c1 selects the mode with a transparent index, c0 > c1 the four-colour mode.
                if (hasHole && c0 > c1) || (!hasHole && c0 < c1) { swap(&c0, &c1) }
                let a = unpack(c0), b = unpack(c1)
                let palette: [SIMD3<Float>] = c0 > c1
                    ? [a, b, (a * 2 + b) / 3, (a + b * 2) / 3]
                    : [a, b, (a + b) / 2]
                var bits: UInt32 = 0
                for i in 0..<16 {
                    var best = 3
                    if opaque[i] {
                        var bestDistance = Float.greatestFiniteMagnitude
                        for (index, p) in palette.enumerated() {
                            let d = colors[i] - p
                            let distance = (d * d).sum()
                            if distance < bestDistance { bestDistance = distance; best = index }
                        }
                    }
                    bits |= UInt32(best) << UInt32(2 * i)
                }
                out.append(UInt8(c0 & 255)); out.append(UInt8(c0 >> 8))
                out.append(UInt8(c1 & 255)); out.append(UInt8(c1 >> 8))
                for shift in [0, 8, 16, 24] { out.append(UInt8((bits >> UInt32(shift)) & 255)) }
            }
        }
    }
}

extension PS4Connection {
    /// Rounds (or restores) the icons of the given apps directly on the console.
    func changeIcons(ids: [String], restore: Bool) async {
        guard isConnected, !shaping, !ids.isEmpty else { return }
        let host = self.host, port = ftpPort
        await MainActor.run {
            self.shaping = true
            self.shapeStatus = ""
            UIApplication.shared.isIdleTimerDisabled = true
        }
        let summary = await Task.detached(priority: .userInitiated) { () -> String in
            var ftp = FTPClient(host: host, port: port)
            do { try ftp.connect() } catch { return "✗ " + error.localizedDescription }
            defer { ftp.quit() }
            var done = 0, failed = 0
            var lastError = ""
            for (n, id) in ids.enumerated() {
                DispatchQueue.main.async { self.shapeStatus = "\(n + 1)/\(ids.count)  \(id)" }
                do {
                    let files = try restore ? IconShaper.restore(ftp, titleId: id) : IconShaper.round(ftp, titleId: id)
                    if files > 0 { done += 1 } else { failed += 1 }
                } catch {
                    failed += 1
                    lastError = "\(id): \(error.localizedDescription) " + ftp.trace.suffix(2).joined(separator: " // ")
                    ftp.close()
                    ftp = FTPClient(host: host, port: port)
                    try? ftp.connect()
                }
            }
            return "✓ \(done)   ✗ \(failed)" + (lastError.isEmpty ? "" : "\n" + lastError)
        }.value
        await MainActor.run {
            self.shaping = false
            self.shapeStatus = summary
            UIApplication.shared.isIdleTimerDisabled = false
        }
    }
}
