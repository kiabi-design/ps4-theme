import SwiftUI
import UIKit

// MARK: - Palettes (same five presets as the Android app)

struct AppPalette: Identifiable, Equatable {
    let key: String
    let name: String          // Spanish source name, translated through the catalog
    let background: UInt32
    let card: UInt32
    let stroke: UInt32
    let accent: UInt32
    let text: UInt32
    let muted: UInt32
    var id: String { key }

    static let all: [AppPalette] = [
        AppPalette(key: "ocean", name: "Océano", background: 0xFF080916, card: 0xFF151A30, stroke: 0xFF303A5D,
                   accent: 0xFF58D6FF, text: 0xFFF3F6FF, muted: 0xFF9AA8C7),
        AppPalette(key: "violet", name: "Violeta", background: 0xFF10091B, card: 0xFF21152F, stroke: 0xFF48315F,
                   accent: 0xFFC69BFF, text: 0xFFFFF7FF, muted: 0xFFC0AECF),
        AppPalette(key: "emerald", name: "Esmeralda", background: 0xFF071610, card: 0xFF10251C, stroke: 0xFF28513B,
                   accent: 0xFF65E6A2, text: 0xFFF0FFF6, muted: 0xFFA2CDB4),
        AppPalette(key: "crimson", name: "Carmesí", background: 0xFF19090E, card: 0xFF2A141C, stroke: 0xFF5A2A3A,
                   accent: 0xFFFF829F, text: 0xFFFFF3F6, muted: 0xFFD4AAB7),
        AppPalette(key: "amber", name: "Ámbar", background: 0xFF171107, card: 0xFF29200F, stroke: 0xFF59451F,
                   accent: 0xFFFFC857, text: 0xFFFFF9EA, muted: 0xFFD0BC91),
    ]
}

// MARK: - Color helpers

extension Color {
    init(argb v: UInt32) {
        self.init(.sRGB,
                  red: Double((v >> 16) & 0xff) / 255, green: Double((v >> 8) & 0xff) / 255,
                  blue: Double(v & 0xff) / 255, opacity: Double((v >> 24) & 0xff) / 255)
    }

    /// Accepts #RRGGBB or #AARRGGBB (the formats used by the Android app and theme.xml).
    init?(argbHex: String) {
        guard let v = Color.parseHex(argbHex) else { return nil }
        self.init(argb: v)
    }

    static func parseHex(_ raw: String) -> UInt32? {
        var s = raw.trimmingCharacters(in: .whitespaces)
        if s.hasPrefix("#") { s.removeFirst() }
        guard s.count == 6 || s.count == 8, let v = UInt32(s, radix: 16) else { return nil }
        return s.count == 6 ? (0xFF000000 | v) : v
    }

    /// #AARRGGBB
    var argbHex: String {
        let ui = UIColor(self)
        var r: CGFloat = 0, g: CGFloat = 0, b: CGFloat = 0, a: CGFloat = 0
        ui.getRed(&r, green: &g, blue: &b, alpha: &a)
        func c(_ x: CGFloat) -> Int { Int((max(0, min(1, x)) * 255).rounded()) }
        return String(format: "#%02X%02X%02X%02X", c(a), c(r), c(g), c(b))
    }

    /// #RRGGBB (opaque), used for the app's own custom colors.
    var rgbHex: String { "#" + String(argbHex.dropFirst(3)) }
}

// MARK: - Settings store (same keys/meaning as the Android SharedPreferences)

final class ThemeSettings: ObservableObject {
    private let d = UserDefaults.standard
    private enum K {
        static let palette = "palette"
        static let accent = "custom_accent"
        static let bg = "custom_bg"
        static let opacity = "card_opacity_percent"
        static let language = "app_language"
        static let bgFile = "background_file"
    }

    @Published var paletteKey: String { didSet { d.set(paletteKey, forKey: K.palette) } }
    @Published var customAccent: String? { didSet { store(K.accent, customAccent) } }
    @Published var customBackground: String? { didSet { store(K.bg, customBackground) } }
    @Published var cardOpacity: Int { didSet { d.set(cardOpacity, forKey: K.opacity) } }
    @Published var language: String { didSet { d.set(language, forKey: K.language) } }
    @Published var backgroundImage: UIImage?

    init() {
        paletteKey = d.string(forKey: K.palette) ?? "ocean"
        customAccent = d.string(forKey: K.accent)
        customBackground = d.string(forKey: K.bg)
        let op = d.object(forKey: K.opacity) as? Int ?? 90
        cardOpacity = min(100, max(45, op))
        language = d.string(forKey: K.language) ?? Catalog.defaultLanguage()
        backgroundImage = nil
        loadBackgroundImage()
    }

    private func store(_ key: String, _ value: String?) {
        if let value { d.set(value, forKey: key) } else { d.removeObject(forKey: key) }
    }

    // MARK: Colors
    var base: AppPalette { AppPalette.all.first { $0.key == paletteKey } ?? AppPalette.all[0] }
    var background: Color { Color(argb: customBackground.flatMap(Color.parseHex) ?? base.background) }
    var accent: Color { Color(argb: customAccent.flatMap(Color.parseHex) ?? base.accent) }
    var card: Color { Color(argb: base.card).opacity(Double(cardOpacity) / 100) }
    var stroke: Color { Color(argb: base.stroke) }
    var text: Color { Color(argb: base.text) }
    var muted: Color { Color(argb: base.muted) }
    var isRTL: Bool { language == "ar" }

    func selectPalette(_ key: String) {
        paletteKey = key
        customAccent = nil
        customBackground = nil
    }

    // MARK: Translation
    func tr(_ text: String) -> String { Catalog.shared.tr(text, lang: language) }

    // MARK: App background image
    private var backgroundURL: URL { Storage.appSettingsDir.appendingPathComponent("app_background.jpg") }

    private func loadBackgroundImage() {
        guard let name = d.string(forKey: K.bgFile), !name.isEmpty else { backgroundImage = nil; return }
        backgroundImage = UIImage(contentsOfFile: Storage.appSettingsDir.appendingPathComponent(name).path)
    }

    var hasBackgroundImage: Bool { backgroundImage != nil }

    func setBackgroundImage(_ image: UIImage) throws {
        try FileManager.default.createDirectory(at: Storage.appSettingsDir, withIntermediateDirectories: true)
        let maxSide: CGFloat = 1800
        let k = min(1, maxSide / max(image.size.width, image.size.height))
        let size = CGSize(width: image.size.width * k, height: image.size.height * k)
        let format = UIGraphicsImageRendererFormat(); format.scale = 1; format.opaque = true
        let scaled = UIGraphicsImageRenderer(size: size, format: format).image { _ in image.draw(in: CGRect(origin: .zero, size: size)) }
        guard let data = scaled.jpegData(compressionQuality: 0.85) else {
            throw ThemeError.message("El archivo seleccionado no contiene una imagen válida.")
        }
        try data.write(to: backgroundURL, options: .atomic)
        d.set("app_background.jpg", forKey: K.bgFile)
        backgroundImage = scaled
    }

    func clearBackgroundImage() {
        try? FileManager.default.removeItem(at: backgroundURL)
        d.removeObject(forKey: K.bgFile)
        backgroundImage = nil
    }
}
