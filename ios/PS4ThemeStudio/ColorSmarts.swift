import UIKit

/// Suggested theme.xml colors computed from the wallpaper, checked against WCAG contrast.
struct ColorSuggestion {
    var font = "#FFFFFFFF"
    var shadow = "#99000000"
    var focus = "#FF1E9BFF"
    var homeDimmer = "#00000000"
    var functionDimmer = "#00000000"
    var titleDimmer = "#00000000"
    var systemColor = 0
    var textContrast = 0.0
    var focusContrast = 0.0

    var tags: [(String, String)] {
        [("fontcolor", font), ("fontshadowcolor", shadow), ("focuscolor", focus),
         ("homescreen-dimmer", homeDimmer), ("functionscreen-dimmer", functionDimmer),
         ("titlename-dimmer", titleDimmer), ("themecolor", String(systemColor))]
    }
}

enum ColorSmarts {
    // MARK: WCAG helpers
    static func linear(_ c: Double) -> Double { c <= 0.03928 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4) }
    static func luminance(r: Double, g: Double, b: Double) -> Double {
        0.2126 * linear(r) + 0.7152 * linear(g) + 0.0722 * linear(b)
    }
    static func contrast(_ a: Double, _ b: Double) -> Double { (max(a, b) + 0.05) / (min(a, b) + 0.05) }
    private static func luminance(_ c: UIColor) -> Double {
        var r: CGFloat = 0, g: CGFloat = 0, b: CGFloat = 0, a: CGFloat = 0
        c.getRed(&r, green: &g, blue: &b, alpha: &a)
        return luminance(r: Double(r), g: Double(g), b: Double(b))
    }

    /// Luminance samples of the wallpaper on a coarse grid (row-major, 0...1 coordinates).
    private struct Grid {
        let w = 48, h = 27
        var lum: [Double]
        init(_ image: UIImage) {
            var px = [UInt8](repeating: 0, count: 48 * 27 * 4)
            if let cg = image.cgImage,
               let ctx = CGContext(data: &px, width: 48, height: 27, bitsPerComponent: 8, bytesPerRow: 48 * 4,
                                   space: CGColorSpaceCreateDeviceRGB(),
                                   bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) {
                ctx.interpolationQuality = .medium
                ctx.draw(cg, in: CGRect(x: 0, y: 0, width: 48, height: 27))
            }
            lum = (0..<(48 * 27)).map { i in
                ColorSmarts.luminance(r: Double(px[i * 4]) / 255, g: Double(px[i * 4 + 1]) / 255, b: Double(px[i * 4 + 2]) / 255)
            }
        }
        /// Mean luminance in a normalized rectangle.
        func mean(x0: Double, x1: Double, y0: Double, y1: Double) -> Double {
            var s = 0.0, n = 0.0
            for y in Int(y0 * Double(h))..<max(Int(y0 * Double(h)) + 1, Int(y1 * Double(h))) {
                for x in Int(x0 * Double(w))..<max(Int(x0 * Double(w)) + 1, Int(x1 * Double(w))) {
                    s += lum[min(h - 1, y) * w + min(w - 1, x)]; n += 1
                }
            }
            return n > 0 ? s / n : 0
        }
    }

    private static func argb(alpha: Double, rgb: UInt32) -> String {
        String(format: "#%02X%06X", Int((max(0, min(1, alpha)) * 255).rounded()), rgb & 0xFFFFFF)
    }

    /// Alpha of a black layer needed to bring white text to `target` contrast over a background of luminance `L`.
    private static func blackAlpha(forWhiteTextOver L: Double, target: Double) -> Double {
        let allowed = 1.05 / target - 0.05          // max background luminance
        guard L > allowed, L > 0 else { return 0 }
        return min(0.6, 1 - allowed / L)
    }

    static func suggest(for image: UIImage) -> ColorSuggestion {
        let grid = Grid(image)
        let top = grid.mean(x0: 0, x1: 1, y0: 0, y1: 0.12)           // function icons + clock
        let tiles = grid.mean(x0: 0, x1: 0.8, y0: 0.28, y1: 0.58)    // content row
        let title = grid.mean(x0: 0, x1: 0.6, y0: 0.55, y1: 0.72)    // selected title
        let whole = grid.mean(x0: 0, x1: 1, y0: 0, y1: 1)
        let textBG = (top + title + tiles) / 3

        var s = ColorSuggestion()
        let darkText = textBG > 0.45                                  // very bright wallpaper -> dark text
        let textLum = darkText ? luminance(r: 0.1, g: 0.1, b: 0.1) : 1.0
        s.font = darkText ? "#FF1A1A1A" : "#FFFFFFFF"
        s.shadow = darkText ? "#99FFFFFF" : "#99000000"

        // Dimmers: only as strong as needed for 4.5:1 text contrast.
        if darkText {
            s.homeDimmer = "#00000000"; s.titleDimmer = "#00000000"; s.functionDimmer = "#00000000"
        } else {
            s.homeDimmer = argb(alpha: blackAlpha(forWhiteTextOver: top, target: 4.5), rgb: 0)
            s.titleDimmer = argb(alpha: blackAlpha(forWhiteTextOver: title, target: 4.5), rgb: 0)
            s.functionDimmer = argb(alpha: blackAlpha(forWhiteTextOver: whole, target: 4.5), rgb: 0)
        }
        let aTop = darkText ? 0 : blackAlpha(forWhiteTextOver: top, target: 4.5)
        s.textContrast = contrast(textLum, darkText ? textBG : top * (1 - aTop))

        // Focus color: wallpaper accent, pushed away from the tile-row background until 3:1.
        let analysis = IconGenerator.analyze(image)
        let accent = analysis.neutral ? UIColor(red: 0.35, green: 0.72, blue: 1.0, alpha: 1) : analysis.accent
        var h: CGFloat = 0, sat: CGFloat = 0, br: CGFloat = 0, al: CGFloat = 0
        accent.getHue(&h, saturation: &sat, brightness: &br, alpha: &al)
        var focus = accent
        let brighten = tiles < 0.35
        var steps = 0
        while contrast(luminance(focus), tiles) < 3.0 && steps < 12 {
            br = brighten ? min(1, br + 0.06) : max(0.05, br - 0.06)
            if brighten && br >= 1 { sat = max(0.3, sat - 0.05) }
            focus = UIColor(hue: h, saturation: sat, brightness: br, alpha: 1)
            steps += 1
        }
        var r: CGFloat = 0, g: CGFloat = 0, b: CGFloat = 0
        focus.getRed(&r, green: &g, blue: &b, alpha: &al)
        let rgb = (UInt32((r * 255).rounded()) << 16) | (UInt32((g * 255).rounded()) << 8) | UInt32((b * 255).rounded())
        s.focus = argb(alpha: 1, rgb: rgb)
        s.focusContrast = contrast(luminance(focus), tiles)

        s.systemColor = systemColorIndex(hue: Double(h) * 360, saturation: Double(sat), brightness: Double(br), source: accent)
        return s
    }

    /// Nearest of the 8 PS4 system colors (0 blue, 1 pink, 2 red, 3 navy, 4 dark gray, 5 gold, 6 steel blue, 7 purple).
    static func systemColorIndex(hue: Double, saturation: Double, brightness: Double, source: UIColor) -> Int {
        var h: CGFloat = 0, s: CGFloat = 0, b: CGFloat = 0, a: CGFloat = 0
        source.getHue(&h, saturation: &s, brightness: &b, alpha: &a)
        if s < 0.22 { return b > 0.7 ? 6 : 4 }
        let centers: [(Int, Double)] = [(0, 210), (1, 330), (2, 0), (5, 45), (7, 275), (3, 228)]
        func dist(_ x: Double, _ y: Double) -> Double { let d = abs(x - y).truncatingRemainder(dividingBy: 360); return min(d, 360 - d) }
        let hueDeg = Double(h) * 360
        var best = centers[0]
        for c in centers where dist(hueDeg, c.1) < dist(hueDeg, best.1) { best = c }
        if best.0 == 0 || best.0 == 3 {
            if Double(b) < 0.55 { return 3 }
            if Double(s) < 0.4 { return 6 }
            return 0
        }
        return best.0
    }

    /// Writes all suggested values into theme.xml. Returns the previous values for "undo".
    @discardableResult
    static func apply(_ s: ColorSuggestion, to project: ThemeProject) throws -> [(String, String)] {
        var previous: [(String, String)] = []
        for (tag, value) in s.tags {
            previous.append((tag, project.readTag(tag, fallback: "")))
            try project.updateTag(tag, value: value)
        }
        return previous
    }

    static func restore(_ values: [(String, String)], to project: ThemeProject) throws {
        for (tag, value) in values where !value.isEmpty { try project.updateTag(tag, value: value) }
    }
}
