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
        background("background_home", "Cambiar fondo principal", "homescreen"),
        background("background_functions", "Cambiar fondo funciones", "functionscreen"),
    ]
    static let contentIcons: [ThemeSlot] = [
        content("browser", "Navegador"), content("disc", "Disco"), content("discoverlay", "Capa del disco"),
        content("folder", "Carpeta"), content("gallery", "Galería"), content("library", "Biblioteca"),
        content("livefromps", "Live from PlayStation"), content("shareplay", "Share Play"),
        content("tvvideo", "TV y vídeo"), content("usbmusic", "Música USB"),
    ]
    static let functionIcons: [ThemeSlot] = [
        function("notification", "Notificaciones"), function("community", "Comunidades"),
        function("friend", "Amigos"), function("event", "Eventos"), function("message", "Mensajes"),
        function("party", "Fiesta"), function("trophy", "Trofeos"), function("setting", "Ajustes"),
        function("power", "Alimentación"),
    ]
}

struct SoundSlot: Identifiable, Hashable {
    let id: String
    let title: String
    let outputName: String
    let isHomeMusic: Bool

    static let home = SoundSlot(id: "home", title: "Música de inicio", outputName: "bgm_home.at9", isHomeMusic: true)
    static let navigation: [SoundSlot] = [
        SoundSlot(id: "cursor", title: "Mover el cursor", outputName: "se_cursor.vag", isHomeMusic: false),
        SoundSlot(id: "decide", title: "Aceptar / confirmar", outputName: "se_decide.vag", isHomeMusic: false),
        SoundSlot(id: "cancel", title: "Cancelar / regresar", outputName: "se_cancel.vag", isHomeMusic: false),
    ]
}

/// Names of the 8 PS4 system colors (<themecolor>0..7</themecolor>); Spanish source strings.
enum SystemColors {
    static let names = [
        "Azul (predeterminado)", "Rosa", "Rojo", "Azul marino",
        "Gris oscuro", "Dorado", "Azul acero claro", "Morado",
    ]
}
