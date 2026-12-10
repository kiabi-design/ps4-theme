import UIKit
import CoreImage

enum IconStyle: String, CaseIterable, Identifiable {
    case glass, solid
    var id: String { rawValue }
    var title: String { self == .glass ? "Cristal" : "Color sólido" }
}

enum IconScope { case functions, content, all }

/// Colors derived from the wallpaper.
struct WallpaperColors {
    let accent: UIColor     // vivid color used for tiles and glow
    let deep: UIColor       // darker companion for gradients
    var neutral = false     // true for black / white / gray wallpapers (no reliable hue)
}

/// Generates function/content icons that match the wallpaper (SF Symbols over wallpaper-derived tiles).
enum IconGenerator {
    // SF Symbol for every slot (keys are the slot file names).
    private static let symbols: [String: String] = [
        "notification": "bell.fill", "community": "person.3.fill", "friend": "person.2.fill",
        "event": "calendar", "message": "bubble.left.fill", "party": "headphones",
        "trophy": "trophy.fill", "setting": "gearshape.fill", "power": "power",
        "browser": "safari.fill", "disc": "opticaldisc.fill", "discoverlay": "opticaldisc",
        "folder": "folder.fill", "gallery": "photo.on.rectangle.angled", "library": "books.vertical.fill",
        "livefromps": "dot.radiowaves.left.and.right", "shareplay": "gamecontroller.fill",
        "tvvideo": "play.tv.fill", "usbmusic": "music.note",
    ]

    // MARK: Wallpaper analysis
    static let neutralAccent = UIColor(red: 0.80, green: 0.84, blue: 0.92, alpha: 1)

    static func analyze(_ image: UIImage) -> WallpaperColors {
        let side = 24
        var px = [UInt8](repeating: 0, count: side * side * 4)
        if let cg = image.cgImage,
           let ctx = CGContext(data: &px, width: side, height: side, bitsPerComponent: 8, bytesPerRow: side * 4,
                               space: CGColorSpaceCreateDeviceRGB(),
                               bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) {
            ctx.interpolationQuality = .medium
            ctx.draw(cg, in: CGRect(x: 0, y: 0, width: side, height: side))
        }
        var wSum: CGFloat = 0, hx: CGFloat = 0, hy: CGFloat = 0, sSum: CGFloat = 0, bSum: CGFloat = 0
        var avgB: CGFloat = 0
        for i in 0..<(side * side) {
            let c = UIColor(red: CGFloat(px[i * 4]) / 255, green: CGFloat(px[i * 4 + 1]) / 255,
                            blue: CGFloat(px[i * 4 + 2]) / 255, alpha: 1)
            var h: CGFloat = 0, s: CGFloat = 0, b: CGFloat = 0, a: CGFloat = 0
            c.getHue(&h, saturation: &s, brightness: &b, alpha: &a)
            avgB += b
            // Near-black and grayish pixels have a meaningless hue (noise): skip them.
            guard s > 0.28, b > 0.30 else { continue }
            let w = s * s * b * b
            wSum += w; sSum += s * w; bSum += b * w
            hx += cos(h * 2 * .pi) * w; hy += sin(h * 2 * .pi) * w
        }
        avgB /= CGFloat(side * side)
        // Fewer than ~3% clearly colored pixels -> treat the wallpaper as neutral.
        guard wSum > 5 else {
            return WallpaperColors(accent: neutralAccent, deep: UIColor(white: 0.12, alpha: 1), neutral: true)
        }
        var hue = atan2(hy, hx) / (2 * .pi); if hue < 0 { hue += 1 }
        let accent = UIColor(hue: hue, saturation: min(1, max(0.5, sSum / wSum)),
                             brightness: min(1, max(0.8, bSum / wSum + 0.2)), alpha: 1)
        var h: CGFloat = 0, s: CGFloat = 0, b: CGFloat = 0, a: CGFloat = 0
        accent.getHue(&h, saturation: &s, brightness: &b, alpha: &a)
        let deep = UIColor(hue: h, saturation: min(1, s + 0.1), brightness: max(0.18, min(0.45, avgB * 0.7)), alpha: 1)
        return WallpaperColors(accent: accent, deep: deep)
    }

    /// Wallpaper colors, or the user's own icon color (with a darker companion) when `override` is set.
    static func colors(for wallpaper: UIImage, override: UIColor?) -> WallpaperColors {
        guard let override else { return analyze(wallpaper) }
        var h: CGFloat = 0, s: CGFloat = 0, b: CGFloat = 0, a: CGFloat = 0
        override.getHue(&h, saturation: &s, brightness: &b, alpha: &a)
        let deep = UIColor(hue: h, saturation: s, brightness: max(0.08, b * 0.3), alpha: 1)
        return WallpaperColors(accent: override, deep: deep)
    }

    private static func blurred(_ image: UIImage) -> UIImage {
        let small = ImageRenderSimple.scale(image, maxSide: 160)
        guard let ci = CIImage(image: small),
              let f = CIFilter(name: "CIGaussianBlur", parameters: [kCIInputImageKey: ci, kCIInputRadiusKey: 8]),
              let out = f.outputImage,
              let cg = CIContext().createCGImage(out, from: ci.extent) else { return small }
        return UIImage(cgImage: cg)
    }

    // MARK: Rendering
    private static func glyph(_ name: String, box: CGFloat) -> UIImage? {
        let cfg = UIImage.SymbolConfiguration(pointSize: box, weight: .semibold)
        return UIImage(systemName: name, withConfiguration: cfg)?.withTintColor(.white, renderingMode: .alwaysOriginal)
    }

    private static func drawGlyph(_ img: UIImage?, in rect: CGRect, ctx: CGContext, shadow: UIColor, blur: CGFloat) {
        guard let img, img.size.width > 0, img.size.height > 0 else { return }
        let k = min(rect.width / img.size.width, rect.height / img.size.height)
        let w = img.size.width * k, h = img.size.height * k
        ctx.saveGState()
        ctx.setShadow(offset: .zero, blur: blur, color: shadow.cgColor)
        img.draw(in: CGRect(x: rect.midX - w / 2, y: rect.midY - h / 2, width: w, height: h))
        ctx.restoreGState()
    }

    private static func renderer(_ size: CGFloat) -> UIGraphicsImageRenderer {
        let f = UIGraphicsImageRendererFormat(); f.scale = 1; f.opaque = false
        return UIGraphicsImageRenderer(size: CGSize(width: size, height: size), format: f)
    }

    /// Square tile (content icon) with a glyph.
    static func contentIcon(key: String, wallpaper: UIImage, colors: WallpaperColors,
                            style: IconStyle, index: Int, size: CGFloat) -> UIImage {
        let blurredWall = style == .glass ? blurred(wallpaper) : nil
        return renderer(size).image { r in
            let ctx = r.cgContext
            let rect = CGRect(x: 0, y: 0, width: size, height: size)
            let radius = size * 0.2
            let path = UIBezierPath(roundedRect: rect, cornerRadius: radius)
            ctx.saveGState(); path.addClip()
            if let bw = blurredWall {
                // each tile samples a different part of the blurred wallpaper
                let scale: CGFloat = 3
                let w = size * scale, h = w * bw.size.height / max(bw.size.width, 1)
                let ox = -((CGFloat(index % 5) / 5) * (w - size)), oy = -((CGFloat(index % 3) / 3) * max(0, h - size))
                bw.draw(in: CGRect(x: ox, y: oy, width: w, height: max(h, size)))
                UIColor.black.withAlphaComponent(0.28).setFill(); ctx.fill(rect)
                let g = CGGradient(colorsSpace: CGColorSpaceCreateDeviceRGB(),
                                   colors: [colors.accent.withAlphaComponent(0.55).cgColor,
                                            colors.deep.withAlphaComponent(0.65).cgColor] as CFArray, locations: [0, 1])!
                ctx.drawLinearGradient(g, start: .zero, end: CGPoint(x: size, y: size), options: [])
            } else {
                let g = CGGradient(colorsSpace: CGColorSpaceCreateDeviceRGB(),
                                   colors: [colors.accent.cgColor, colors.deep.cgColor] as CFArray, locations: [0, 1])!
                ctx.drawLinearGradient(g, start: .zero, end: CGPoint(x: size, y: size), options: [])
            }
            // top highlight
            let hl = CGGradient(colorsSpace: CGColorSpaceCreateDeviceRGB(),
                                colors: [UIColor.white.withAlphaComponent(0.22).cgColor, UIColor.white.withAlphaComponent(0).cgColor] as CFArray,
                                locations: [0, 1])!
            ctx.drawLinearGradient(hl, start: .zero, end: CGPoint(x: 0, y: size * 0.55), options: [])
            ctx.restoreGState()
            // border
            UIColor.white.withAlphaComponent(0.28).setStroke()
            let border = UIBezierPath(roundedRect: rect.insetBy(dx: size * 0.01, dy: size * 0.01), cornerRadius: radius)
            border.lineWidth = size * 0.012; border.stroke()
            // glyph
            let box = size * 0.5
            drawGlyph(glyph(symbols[key] ?? "square.grid.2x2.fill", box: box),
                      in: rect.insetBy(dx: size * 0.25, dy: size * 0.25), ctx: ctx,
                      shadow: UIColor.black.withAlphaComponent(0.45), blur: size * 0.04)
        }
    }

    /// White glyph on transparent background; `glow` adds a halo in the wallpaper accent color.
    static func functionIcon(key: String, colors: WallpaperColors, size: CGFloat, glow: Bool) -> UIImage {
        renderer(size).image { r in
            let ctx = r.cgContext
            let rect = CGRect(x: 0, y: 0, width: size, height: size).insetBy(dx: size * 0.16, dy: size * 0.16)
            let g = glyph(symbols[key] ?? "circle.fill", box: size * 0.6)
            if glow {
                drawGlyph(g, in: rect, ctx: ctx, shadow: colors.accent, blur: size * 0.16)
                drawGlyph(g, in: rect, ctx: ctx, shadow: colors.accent.withAlphaComponent(0.8), blur: size * 0.06)
            } else {
                drawGlyph(g, in: rect, ctx: ctx, shadow: UIColor.black.withAlphaComponent(0.4), blur: size * 0.03)
            }
        }
    }

    // MARK: Project integration
    /// Returns the number of icons written.
    @discardableResult
    static func generate(for project: ThemeProject, scope: IconScope, style: IconStyle, overwrite: Bool,
                         accent: UIColor? = nil) throws -> Int {
        guard let wallpaper = project.homeWallpaper() else {
            throw ThemeError.message("Configura primero el fondo del menú principal.")
        }
        let colors = colors(for: wallpaper, override: accent)
        var count = 0
        if scope == .functions || scope == .all {
            for slot in ThemeSlot.functionIcons where overwrite || !project.exists(slot.primaryPath) {
                let primary = functionIcon(key: slot.fileName, colors: colors, size: CGFloat(slot.width), glow: false)
                let glow = functionIcon(key: slot.fileName, colors: colors, size: CGFloat(slot.altWidth), glow: true)
                try project.setImage(primary, altImage: glow, slot: slot)
                count += 1
            }
        }
        if scope == .content || scope == .all {
            for (i, slot) in ThemeSlot.contentIcons.enumerated() where overwrite || !project.exists(slot.primaryPath) {
                let img = contentIcon(key: slot.fileName, wallpaper: wallpaper, colors: colors,
                                      style: style, index: i, size: CGFloat(slot.altWidth))
                try project.setImage(img, slot: slot)
                count += 1
            }
        }
        return count
    }
}

/// Small helper kept private to this file.
private enum ImageRenderSimple {
    static func scale(_ image: UIImage, maxSide: CGFloat) -> UIImage {
        let k = min(1, maxSide / max(image.size.width, image.size.height))
        let size = CGSize(width: max(1, image.size.width * k), height: max(1, image.size.height * k))
        let f = UIGraphicsImageRendererFormat(); f.scale = 1; f.opaque = true
        return UIGraphicsImageRenderer(size: size, format: f).image { _ in image.draw(in: CGRect(origin: .zero, size: size)) }
    }
}
