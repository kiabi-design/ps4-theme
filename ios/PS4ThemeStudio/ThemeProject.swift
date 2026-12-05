import Foundation
import UIKit
import CryptoKit

/// Root folder of all data. Visible in the Files app (UIFileSharingEnabled).
enum Storage {
    static var root: URL {
        FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
            .appendingPathComponent("Theme Studio Files", isDirectory: true)
    }
    static var projectsDir: URL { root.appendingPathComponent("theme files", isDirectory: true) }
    static var pkgDir: URL { root.appendingPathComponent("PKG Themes", isDirectory: true) }
    static var gp4Dir: URL { root.appendingPathComponent("GP4 Theme Files", isDirectory: true) }
    static var previewDir: URL { root.appendingPathComponent("Theme Previews", isDirectory: true) }
    static var vagRoot: URL { root.appendingPathComponent("VAG Files", isDirectory: true) }
    static var vagMusicDir: URL { vagRoot.appendingPathComponent("VAG Music Theme", isDirectory: true) }
    static var vagNavDir: URL { vagRoot.appendingPathComponent("VAG Navigation", isDirectory: true) }
    static var appSettingsDir: URL { root.appendingPathComponent(".app-settings", isDirectory: true) }

    static func ensure() {
        for u in [root, projectsDir, pkgDir, gp4Dir, previewDir, vagMusicDir, vagNavDir] {
            try? FileManager.default.createDirectory(at: u, withIntermediateDirectories: true)
        }
    }
}

enum Validation {
    static func isValidTitleId(_ v: String) -> Bool { v.range(of: "^[A-Z]{4}[0-9]{5}$", options: .regularExpression) != nil }
    static func isValidContentId(_ v: String, titleId: String) -> Bool {
        guard v.count == 36,
              v.range(of: "^[A-Z0-9]{6}-[A-Z]{4}[0-9]{5}_00-[A-Z0-9]{16}$", options: .regularExpression) != nil
        else { return false }
        let start = v.index(v.startIndex, offsetBy: 7)
        let end = v.index(start, offsetBy: 9)
        return String(v[start..<end]) == titleId
    }
    static func isValidProjectName(_ n: String) -> Bool {
        n.count >= 1 && n.count <= 64 && !n.hasPrefix(".") &&
        n.range(of: "^[A-Za-z0-9 _.-]+$", options: .regularExpression) != nil
    }
    static func suggestedContentId(titleId: String, themeName: String) -> String {
        let readable = String(themeName.uppercased().filter { $0.isASCII && ($0.isLetter || $0.isNumber) }.prefix(4))
            .padding(toLength: 4, withPad: "0", startingAt: 0)
        var data = Data(titleId.utf8); data.append(0); data.append(Data(themeName.utf8))
        let digest = SHA256.hash(data: data)
        let hash = digest.prefix(6).map { String(format: "%02X", $0) }.joined()
        return "UP0001-\(titleId)_00-\(readable)\(hash)"
    }
}

/// One theme project folder (compatible with the Android "project.json" layout).
final class ThemeProject: ObservableObject, Identifiable {
    let url: URL
    var id: URL { url }
    var name: String { url.lastPathComponent }

    @Published var title: String = ""
    @Published var titleId: String = "CUSA00000"
    @Published var contentId: String = ""
    @Published var provider: String = "PS4 Theme Studio"
    @Published var revision = 0          // bump to refresh previews
    @Published var log: String = ""
    @Published var busy = false
    @Published var lastPkg: URL?

    init(url: URL) {
        self.url = url
        loadManifest()
    }

    /// Published values must change on the main thread; native work runs on background queues.
    func bump() {
        if Thread.isMainThread { revision += 1 } else { DispatchQueue.main.async { self.revision += 1 } }
    }

    // MARK: Paths
    func file(_ rel: String) -> URL { url.appendingPathComponent(rel) }
    func exists(_ rel: String) -> Bool { FileManager.default.fileExists(atPath: file(rel).path) }

    // MARK: Manifest
    private var manifestURL: URL { file("project.json") }

    private func readManifest() -> [String: Any] {
        guard let d = try? Data(contentsOf: manifestURL),
              let o = try? JSONSerialization.jsonObject(with: d) as? [String: Any] else { return [:] }
        return o
    }

    private func loadManifest() {
        let m = readManifest()
        let meta = m["packageMetadata"] as? [String: Any] ?? [:]
        title = meta["title"] as? String ?? (m["themeName"] as? String ?? name)
        titleId = meta["titleId"] as? String ?? "CUSA00000"
        contentId = meta["contentId"] as? String ?? Validation.suggestedContentId(titleId: titleId, themeName: name)
        provider = meta["provider"] as? String ?? "PS4 Theme Studio"
    }

    func saveManifest() throws {
        var m = readManifest()
        m["format"] = "ps4-theme-studio-project"
        m["schemaVersion"] = 3
        m["appVersion"] = "ios-0.1"
        m["themeName"] = m["themeName"] ?? name
        m["themeType"] = "static"
        m["updatedUtc"] = ISO8601DateFormatter().string(from: Date())
        m["packageMetadata"] = ["titleId": titleId, "contentId": contentId,
                                "provider": provider, "title": title]
        if m["packageImages"] == nil { m["packageImages"] = ["iconMode": "auto", "demoMode": "home"] }
        let data = try JSONSerialization.data(withJSONObject: m, options: [.prettyPrinted, .sortedKeys])
        try data.write(to: manifestURL, options: .atomic)
    }

    // MARK: Create
    static func create(name raw: String) throws -> ThemeProject {
        let name = raw.trimmingCharacters(in: .whitespaces)
            .replacingOccurrences(of: "\\s+", with: " ", options: .regularExpression)
        guard Validation.isValidProjectName(name) else {
            throw ThemeError.message("Usa de 1 a 64 caracteres: letras, números, espacios, guion, punto o guion bajo.")
        }
        Storage.ensure()
        let url = Storage.projectsDir.appendingPathComponent(name, isDirectory: true)
        guard !FileManager.default.fileExists(atPath: url.path) else {
            throw ThemeError.message("Ya existe un tema con ese nombre.")
        }
        let fm = FileManager.default
        do {
            for d in ["sce_sys", "sound", "texture/background", "texture/function_icon", "texture/content_icon"] {
                try fm.createDirectory(at: url.appendingPathComponent(d), withIntermediateDirectories: true)
            }
            try defaultThemeXml(name: name).write(to: url.appendingPathComponent("theme.xml"),
                                                 atomically: true, encoding: .utf8)
            let p = ThemeProject(url: url)
            p.title = name
            p.contentId = Validation.suggestedContentId(titleId: p.titleId, themeName: name)
            try p.saveManifest()
            _ = p.regenerateParamSfo()
            return p
        } catch {
            try? fm.removeItem(at: url)
            throw error
        }
    }

    private static func defaultThemeXml(name: String) -> String {
        var label = name.lowercased().replacingOccurrences(of: "[^a-z0-9_-]+", with: "-", options: .regularExpression)
        label = label.trimmingCharacters(in: CharacterSet(charactersIn: "-"))
        if label.isEmpty { label = "custom-theme" }
        label = String(label.prefix(64))
        return """
        <?xml version="1.0" encoding="utf-8"?>
        <theme>
            <format-version>4.0</format-version>
            <themecolor>0</themecolor>
            <label>\(label)</label>
            <fontcolor>#FFFFFFFF</fontcolor>
            <fontshadowcolor>#FF000000</fontshadowcolor>
            <focuscolor>#FF1E9BFF</focuscolor>
            <homescreen-dimmer>#00FFFFFF</homescreen-dimmer>
            <functionscreen-dimmer>#00FFFFFF</functionscreen-dimmer>
            <titlename-dimmer>#00FFFFFF</titlename-dimmer>
            <homebgm-enable>False</homebgm-enable>
        </theme>

        """
    }

    // MARK: theme.xml tags
    func readTag(_ tag: String, fallback: String) -> String {
        guard let text = try? String(contentsOf: file("theme.xml"), encoding: .utf8),
              let r = text.range(of: "<\(tag)>(.*?)</\(tag)>", options: [.regularExpression, .caseInsensitive])
        else { return fallback }
        let inner = text[r]
            .replacingOccurrences(of: "<\(tag)>", with: "", options: .caseInsensitive)
            .replacingOccurrences(of: "</\(tag)>", with: "", options: .caseInsensitive)
        return inner.trimmingCharacters(in: .whitespacesAndNewlines)
    }

    func updateTag(_ tag: String, value: String) throws {
        let xmlURL = file("theme.xml")
        var text = try String(contentsOf: xmlURL, encoding: .utf8)
        let pattern = "<\(tag)>.*?</\(tag)>"
        if let r = text.range(of: pattern, options: [.regularExpression, .caseInsensitive]) {
            text.replaceSubrange(r, with: "<\(tag)>\(value)</\(tag)>")
        } else if let r = text.range(of: "</theme>") {
            text.replaceSubrange(r, with: "    <\(tag)>\(value)</\(tag)>\n</theme>")
        } else {
            throw ThemeError.message("El archivo theme.xml está dañado.")
        }
        try text.write(to: xmlURL, atomically: true, encoding: .utf8)
        bump()
    }

    // MARK: PARAM.SFO / identity
    @discardableResult
    func regenerateParamSfo() -> NativeResult {
        Native.generateParamSfo(root: url.path, title: title.isEmpty ? name : title,
                                titleId: titleId, contentId: contentId, provider: provider)
    }

    func validateIdentity() throws {
        titleId = titleId.trimmingCharacters(in: .whitespaces).uppercased()
        contentId = contentId.trimmingCharacters(in: .whitespaces).uppercased()
        provider = provider.trimmingCharacters(in: .whitespaces)
        guard Validation.isValidTitleId(titleId) else {
            throw ThemeError.message("Title ID no válido. Usa 4 letras y 5 números, por ejemplo CUSA12345.")
        }
        guard contentId.range(of: "^[A-Z0-9]{6}-[A-Z]{4}[0-9]{5}_00-[A-Z0-9]{16}$", options: .regularExpression) != nil else {
            throw ThemeError.message("Content ID no válido. Revisa su formato de 36 caracteres.")
        }
        guard Validation.isValidContentId(contentId, titleId: titleId) else {
            throw ThemeError.message("El Title ID dentro del Content ID debe coincidir exactamente.")
        }
        guard (1...127).contains(provider.utf8.count) else {
            throw ThemeError.message("El nombre del creador debe ocupar entre 1 y 127 bytes UTF-8.")
        }
    }

    func suggestContentId() {
        contentId = Validation.suggestedContentId(titleId: titleId.uppercased(), themeName: name)
    }

    // MARK: Images
    func setImage(_ image: UIImage, altImage: UIImage? = nil, slot: ThemeSlot) throws {
        let primary = try ImageRender.png(image, width: slot.width, height: slot.height, fit: slot.fit)
        try write(primary, to: slot.primaryPath, width: slot.width, height: slot.height)
        if let alt = slot.altPath {
            let data = try ImageRender.png(altImage ?? image, width: slot.altWidth, height: slot.altHeight, fit: slot.fit)
            try write(data, to: alt, width: slot.altWidth, height: slot.altHeight)
        }
        bump()
    }

    func removeImage(slot: ThemeSlot) {
        try? FileManager.default.removeItem(at: file(slot.primaryPath))
        if let alt = slot.altPath { try? FileManager.default.removeItem(at: file(alt)) }
        bump()
    }

    private func write(_ data: Data, to rel: String, width: Int, height: Int) throws {
        let dest = file(rel)
        try FileManager.default.createDirectory(at: dest.deletingLastPathComponent(), withIntermediateDirectories: true)
        try data.write(to: dest, options: .atomic)
        guard let size = ImageRender.pixelSize(of: dest), Int(size.width) == width, Int(size.height) == height else {
            try? FileManager.default.removeItem(at: dest)
            throw ThemeError.message("La imagen procesada tiene dimensiones inválidas.")
        }
    }

    func thumbnail(slot: ThemeSlot) -> UIImage? {
        UIImage(contentsOfFile: file(slot.primaryPath).path)
    }

    /// Home-screen wallpaper of the project, if configured.
    func homeWallpaper() -> UIImage? {
        for rel in ["texture/background/homescreen.png", "texture/background/background_home.png"] where exists(rel) {
            if let img = UIImage(contentsOfFile: file(rel).path) { return img }
        }
        return nil
    }

    /// icon0.png (512x512) and pic1.png (1920x1080) are derived from the home background.
    private func ensurePackageImages() throws {
        let candidates = ["texture/background/homescreen.png", "texture/background/background_home.png"]
        guard let src = candidates.first(where: { exists($0) }),
              let image = UIImage(contentsOfFile: file(src).path) else {
            throw ThemeError.message("Configura primero el fondo del menú principal.")
        }
        try write(try ImageRender.png(image, width: 1920, height: 1080, fit: .cover),
                  to: "sce_sys/pic1.png", width: 1920, height: 1080)
        try write(try ImageRender.png(image, width: 512, height: 512, fit: .cover),
                  to: "sce_sys/icon0.png", width: 512, height: 512)
    }

    // MARK: Audio
    func installHomeMusic(from source: URL, bitrate: Int, loop: Bool) throws {
        let tmp = FileManager.default.temporaryDirectory.appendingPathComponent("ps4ts-\(UUID().uuidString)")
        try FileManager.default.createDirectory(at: tmp, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: tmp) }
        let kvag = tmp.appendingPathComponent("music.kvag")
        let staged = tmp.appendingPathComponent("bgm_home.at9")
        try AudioConverter.toKvag(source: source, output: kvag, workDir: tmp)
        try Native.convertKvagToAt9(input: kvag.path, output: staged.path, bitrate: bitrate, loop: loop).throwIfFailed()
        try replaceFile(staged, with: "sound/bgm_home.at9")
        try updateTag("homebgm-enable", value: "True")
    }

    func installNavigationSound(from source: URL, slot: SoundSlot) throws {
        let tmp = FileManager.default.temporaryDirectory.appendingPathComponent("ps4ts-\(UUID().uuidString)")
        try FileManager.default.createDirectory(at: tmp, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: tmp) }
        let staged = tmp.appendingPathComponent(slot.outputName)
        try AudioConverter.toVagp(source: source, output: staged, name: String(slot.outputName.dropLast(4)), workDir: tmp)
        try replaceFile(staged, with: "sound/\(slot.outputName)")
        bump()
    }

    func removeSound(_ slot: SoundSlot) throws {
        try? FileManager.default.removeItem(at: file("sound/\(slot.outputName)"))
        if slot.isHomeMusic { try updateTag("homebgm-enable", value: "False") }
        bump()
    }

    private func replaceFile(_ staged: URL, with rel: String) throws {
        let dest = file(rel)
        try FileManager.default.createDirectory(at: dest.deletingLastPathComponent(), withIntermediateDirectories: true)
        if FileManager.default.fileExists(atPath: dest.path) {
            _ = try FileManager.default.replaceItemAt(dest, withItemAt: staged)
        } else {
            try FileManager.default.moveItem(at: staged, to: dest)
        }
    }

    // MARK: Build
    private var safeName: String {
        let s = name.replacingOccurrences(of: "[^A-Za-z0-9_-]+", with: "_", options: .regularExpression)
            .trimmingCharacters(in: CharacterSet(charactersIn: "_"))
        return s.isEmpty ? "Theme" : s
    }

    /// Writes the .gp4 manifest to Theme Studio Files/GP4 Theme Files/<theme>/.
    func generateGp4() throws -> URL {
        try validateIdentity()
        try saveManifest()
        try regenerateParamSfo().throwIfFailed()
        try ensurePackageImages()
        let dir = Storage.gp4Dir.appendingPathComponent(name, isDirectory: true)
        try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        let out = dir.appendingPathComponent("\(safeName).gp4")
        try? FileManager.default.removeItem(at: out)
        try Native.generateGp4(root: url.path, output: out.path, contentId: contentId).throwIfFailed()
        return out
    }

    /// Same sequence as the Android app: SFO -> package images -> GP4 -> outer PFS -> PKG.
    func buildPkg() throws -> URL {
        try validateIdentity()
        try saveManifest()
        try regenerateParamSfo().throwIfFailed()
        try ensurePackageImages()

        let tmp = FileManager.default.temporaryDirectory.appendingPathComponent("pkg_build_\(UUID().uuidString)")
        try FileManager.default.createDirectory(at: tmp, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: tmp) }

        let gp4 = tmp.appendingPathComponent("\(safeName).gp4")
        try Native.generateGp4(root: url.path, output: gp4.path, contentId: contentId).throwIfFailed()
        let outer = tmp.appendingPathComponent("\(safeName)_outer.pfs")
        try Native.buildOuterPfs(root: url.path, output: outer.path, contentId: contentId).throwIfFailed()

        let outDir = Storage.pkgDir.appendingPathComponent(name, isDirectory: true)
        try FileManager.default.createDirectory(at: outDir, withIntermediateDirectories: true)
        var out = outDir.appendingPathComponent("\(safeName).pkg")
        var n = 2
        while FileManager.default.fileExists(atPath: out.path) {
            out = outDir.appendingPathComponent("\(safeName)_\(n).pkg"); n += 1
        }
        let r = Native.buildPkg(root: url.path, outerPfs: outer.path, output: out.path, contentId: contentId)
        if !r.ok { try? FileManager.default.removeItem(at: out); throw ThemeError.native(r.message) }
        let report = r.message
        DispatchQueue.main.async { self.log = report }
        return out
    }

    // MARK: Import PKG
    struct ImportResult { let url: URL; let name: String; let files: Int }

    /// Extracts a fake/debug theme PKG into a new project folder.
    static func importPkg(from pkg: URL) throws -> ImportResult {
        Storage.ensure()
        let fm = FileManager.default
        let tmp = fm.temporaryDirectory.appendingPathComponent("pkg_import_\(UUID().uuidString)", isDirectory: true)
        defer { try? fm.removeItem(at: tmp) }
        let raw = Native.importPkg(pkg: pkg.path, dest: tmp.path)
        try raw.throwIfFailed()

        var info: [String: String] = [:]
        for part in raw.message.split(separator: "|") {
            if let eq = part.firstIndex(of: "=") { info[String(part[..<eq])] = String(part[part.index(after: eq)...]) }
        }
        guard info["themexml"] == "1" else {
            throw ThemeError.message("El PKG no contiene theme.xml: no parece un tema estático.")
        }

        var base = (info["title"]?.isEmpty == false ? info["title"]! : pkg.deletingPathExtension().lastPathComponent)
        base = base.replacingOccurrences(of: "[^A-Za-z0-9 _.-]+", with: "-", options: .regularExpression)
            .replacingOccurrences(of: "\\s+", with: " ", options: .regularExpression)
            .trimmingCharacters(in: CharacterSet(charactersIn: " .-"))
        if base.isEmpty { base = "Imported theme" }
        base = String(base.prefix(56))
        var name = base, n = 2
        while fm.fileExists(atPath: Storage.projectsDir.appendingPathComponent(name).path) { name = "\(base) \(n)"; n += 1 }

        let dest = Storage.projectsDir.appendingPathComponent(name, isDirectory: true)
        try fm.moveItem(at: tmp, to: dest)
        do {
            for d in ["sce_sys", "sound", "texture/background", "texture/function_icon", "texture/content_icon"] {
                try fm.createDirectory(at: dest.appendingPathComponent(d), withIntermediateDirectories: true)
            }
            let p = ThemeProject(url: dest)
            p.title = info["title"]?.isEmpty == false ? info["title"]! : name
            let tid = info["titleId"] ?? ""
            p.titleId = Validation.isValidTitleId(tid) ? tid : "CUSA00000"
            let cid = info["contentId"] ?? ""
            p.contentId = Validation.isValidContentId(cid, titleId: p.titleId)
                ? cid : Validation.suggestedContentId(titleId: p.titleId, themeName: name)
            try p.saveManifest()
            return ImportResult(url: dest, name: name, files: Int(info["files"] ?? "") ?? 0)
        } catch {
            try? fm.removeItem(at: dest)
            throw error
        }
    }
}
