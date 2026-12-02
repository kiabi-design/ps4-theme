import Foundation

enum FitMode { case contain, cover }

/// Image slots of a static PS4 theme (same map as the Android app).
struct ThemeSlot: Identifiable, Hashable {
    let key: String
    let title: String
    let dir: String
    let fileName: String
    let width: Int
    let height: Int
    let fit: FitMode
    let altSuffix: String?
    let altWidth: Int
    let altHeight: Int

    var id: String { key }
    var primaryPath: String { "\(dir)/\(fileName).png" }
    var altPath: String? { altSuffix.map { "\(dir)/\(fileName)\($0).png" } }
    var sizeLabel: String {
        var s = "\(width)×\(height)"
        if let suf = altSuffix { s += " + \(suf) \(altWidth)×\(altHeight)" }
        return s
    }

    private static func background(_ key: String, _ title: String, _ file: String) -> ThemeSlot {
        ThemeSlot(key: key, title: title, dir: "texture/background", fileName: file,
                  width: 1920, height: 1080, fit: .cover, altSuffix: nil, altWidth: 0, altHeight: 0)
    }
    private static func content(_ name: String, _ title: String) -> ThemeSlot {
        ThemeSlot(key: "content_\(name)", title: title, dir: "texture/content_icon", fileName: name,
                  width: 512, height: 512, fit: .contain, altSuffix: "_4k", altWidth: 660, altHeight: 660)
    }
    private static func function(_ name: String, _ title: String) -> ThemeSlot {
        ThemeSlot(key: "function_\(name)", title: title, dir: "texture/function_icon", fileName: name,
                  width: 128, height: 128, fit: .contain, altSuffix: "_glow", altWidth: 152, altHeight: 152)
    }

    static let backgrounds: [ThemeSlot] = [
        background("background_home", "Фон главного экрана", "homescreen"),
        background("background_functions", "Фон экрана функций", "functionscreen"),
    ]
    static let contentIcons: [ThemeSlot] = [
        content("browser", "Браузер"), content("disc", "Диск"), content("discoverlay", "Слой диска"),
        content("folder", "Папка"), content("gallery", "Галерея"), content("library", "Библиотека"),
        content("livefromps", "Live from PlayStation"), content("shareplay", "Share Play"),
        content("tvvideo", "ТВ и видео"), content("usbmusic", "USB-музыка"),
    ]
    static let functionIcons: [ThemeSlot] = [
        function("notification", "Уведомления"), function("community", "Сообщества"),
        function("friend", "Друзья"), function("event", "События"), function("message", "Сообщения"),
        function("party", "Вечеринка"), function("trophy", "Трофеи"), function("setting", "Настройки"),
        function("power", "Питание"),
    ]
}

struct SoundSlot: Identifiable, Hashable {
    let id: String
    let title: String
    let outputName: String
    let isHomeMusic: Bool

    static let home = SoundSlot(id: "home", title: "Музыка главного экрана", outputName: "bgm_home.at9", isHomeMusic: true)
    static let navigation: [SoundSlot] = [
        SoundSlot(id: "cursor", title: "Курсор", outputName: "se_cursor.vag", isHomeMusic: false),
        SoundSlot(id: "decide", title: "Подтвердить", outputName: "se_decide.vag", isHomeMusic: false),
        SoundSlot(id: "cancel", title: "Отмена", outputName: "se_cancel.vag", isHomeMusic: false),
    ]
}
