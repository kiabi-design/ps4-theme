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
    static var vagRoot: URL { root.appendingPathComponent("VAG Files", isDirectory: true) }
    static var vagMusicDir: URL { vagRoot.appendingPathComponent("VAG Music Theme", isDirectory: true) }
    static var vagNavDir: URL { vagRoot.appendingPathComponent("VAG Navigation", isDirectory: true) }
    static var appSettingsDir: URL { root.appendingPathComponent(".app-settings", isDirectory: true) }

    static func ensure() {
        for u in [root, projectsDir, pkgDir, gp4Dir, vagMusicDir, vagNavDir] {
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
    func setImage(_ image: UIImage, slot: ThemeSlot) throws {
        let primary = try ImageRender.png(image, width: slot.width, height: slot.height, fit: slot.fit)
        try write(primary, to: slot.primaryPath, width: slot.width, height: slot.height)
        if let alt = slot.altPath {
            let data = try ImageRender.png(image, width: slot.altWidth, height: slot.altHeight, fit: slot.fit)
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

    // MARK: - HTML Preview

    /// Generates an HTML preview that mimics the PS4 theme UI.
    /// Can be opened in any browser on phone/PC to see how the theme looks.
    func generateHtmlPreview() throws -> String {
        let themeColor = readTag("themecolor", fallback: "0")
        let fontColor = readTag("fontcolor", fallback: "#FFFFFFFF")
        let fontShadowColor = readTag("fontshadowcolor", fallback: "#FF000000")
        let focusColor = readTag("focuscolor", fallback: "#FF1E9BFF")
        let homeDimmer = readTag("homescreen-dimmer", fallback: "#00FFFFFF")
        let functionDimmer = readTag("functionscreen-dimmer", fallback: "#00FFFFFF")
        let titleDimmer = readTag("titlename-dimmer", fallback: "#00FFFFFF")
        let homeBgmEnabled = readTag("homebgm-enable", fallback: "False")

        // Get background images as base64 for embedding
        let homeBgPath = file("texture/background/homescreen.png")
        let funcBgPath = file("texture/background/functionscreen.png")

        func imageBase64(_ path: URL) -> String? {
            guard let data = try? Data(contentsOf: path) else { return nil }
            return data.base64EncodedString()
        }

        let homeBgB64 = imageBase64(homeBgPath)
        let funcBgB64 = imageBase64(funcBgPath)

        // Get icon images
        func iconBase64(_ slot: ThemeSlot) -> String? {
            guard let data = try? Data(contentsOf: file(slot.primaryPath)) else { return nil }
            return data.base64EncodedString()
        }

        var functionIconsHtml = ""
        for slot in ThemeSlot.functionIcons {
            if let b64 = iconBase64(slot) {
                functionIconsHtml += """
                <div class="icon-item" data-title="\(slot.title)">
                    <img src="data:image/png;base64,\(b64)" alt="\(slot.title)">
                    <span>\(slot.title)</span>
                </div>
                """
            } else {
                functionIconsHtml += """
                <div class="icon-item empty" data-title="\(slot.title)">
                    <span class="placeholder">\(slot.title)</span>
                </div>
                """
            }
        }

        var contentIconsHtml = ""
        for slot in ThemeSlot.contentIcons {
            if let b64 = iconBase64(slot) {
                contentIconsHtml += """
                <div class="icon-item" data-title="\(slot.title)">
                    <img src="data:image/png;base64,\(b64)" alt="\(slot.title)">
                    <span>\(slot.title)</span>
                </div>
                """
            } else {
                contentIconsHtml += """
                <div class="icon-item empty" data-title="\(slot.title)">
                    <span class="placeholder">\(slot.title)</span>
                </div>
                """
            }
        }

        let html = """
        <!DOCTYPE html>
        <html lang="es">
        <head>
            <meta charset="UTF-8">
            <meta name="viewport" content="width=device-width, initial-scale=1.0, user-scalable=no">
            <title>\(title.isEmpty ? name : title) - PS4 Theme Preview</title>
            <style>
                * { box-sizing: border-box; margin: 0; padding: 0; }
                :root {
                    --font-color: \(fontColor);
                    --font-shadow: \(fontShadowColor);
                    --focus-color: \(focusColor);
                    --home-dimmer: \(homeDimmer);
                    --function-dimmer: \(functionDimmer);
                    --title-dimmer: \(titleDimmer);
                    --bg-color: #1a1a2e;
                }
                body {
                    font-family: -apple-system, BlinkMacSystemFont, 'Segoe UI', Roboto, sans-serif;
                    background: var(--bg-color);
                    color: var(--font-color);
                    min-height: 100vh;
                    overflow-x: hidden;
                }
                .preview-container {
                    max-width: 100%;
                    margin: 0 auto;
                }
                /* Home Screen */
                .home-screen {
                    position: relative;
                    width: 100%;
                    min-height: 100vh;
                    background: var(--bg-color);
                }
                .home-bg {
                    position: absolute;
                    top: 0; left: 0; right: 0; bottom: 0;
                    background-size: cover;
                    background-position: center;
                    z-index: 0;
                }
                \(homeBgB64 != nil ? """
                .home-bg::before {
                    content: '';
                    position: absolute;
                    top: 0; left: 0; right: 0; bottom: 0;
                    background-image: url('data:image/png;base64,\(homeBgB64!)');
                    background-size: cover;
                    background-position: center;
                    opacity: 0.9;
                }
                """ : """
                .home-bg::before {
                    content: '';
                    position: absolute;
                    top: 0; left: 0; right: 0; bottom: 0;
                    background: linear-gradient(135deg, #1a1a2e 0%, #16213e 50%, #0f0f23 100%);
                }
                """)}
                .home-dimmer-layer {
                    position: absolute;
                    top: 0; left: 0; right: 0; height: 40%;
                    background: var(--home-dimmer);
                    z-index: 1;
                    pointer-events: none;
                }
                .title-dimmer-layer {
                    position: absolute;
                    top: 0; left: 0; right: 0; height: 120px;
                    background: var(--title-dimmer);
                    z-index: 1;
                    pointer-events: none;
                }
                .header {
                    position: relative;
                    z-index: 2;
                    padding: 16px 20px;
                    display: flex;
                    justify-content: space-between;
                    align-items: center;
                }
                .title-text {
                    font-size: 28px;
                    font-weight: 700;
                    text-shadow: 0 2px 4px var(--font-shadow);
                    letter-spacing: 0.5px;
                }
                .status-bar {
                    display: flex;
                    gap: 12px;
                    font-size: 14px;
                    opacity: 0.8;
                }
                .content-area {
                    position: relative;
                    z-index: 2;
                    padding: 20px;
                    padding-top: 80px;
                }
                .section-title {
                    font-size: 16px;
                    font-weight: 600;
                    margin-bottom: 16px;
                    text-shadow: 0 1px 2px var(--font-shadow);
                }
                .icon-grid {
                    display: grid;
                    grid-template-columns: repeat(auto-fill, minmax(80px, 1fr));
                    gap: 16px;
                    margin-bottom: 24px;
                }
                .icon-item {
                    display: flex;
                    flex-direction: column;
                    align-items: center;
                    gap: 8px;
                    padding: 12px;
                    background: rgba(255,255,255,0.05);
                    border-radius: 12px;
                    border: 1px solid rgba(255,255,255,0.1);
                    transition: all 0.2s ease;
                    cursor: pointer;
                }
                .icon-item:not(.empty):hover,
                .icon-item:not(.empty):focus {
                    transform: scale(1.05);
                    border-color: var(--focus-color);
                    box-shadow: 0 0 20px var(--focus-color);
                    background: rgba(255,255,255,0.1);
                }
                .icon-item img {
                    width: 64px;
                    height: 64px;
                    object-fit: contain;
                    border-radius: 8px;
                }
                .icon-item .placeholder {
                    width: 64px;
                    height: 64px;
                    display: flex;
                    align-items: center;
                    justify-content: center;
                    background: rgba(255,255,255,0.1);
                    border-radius: 8px;
                    font-size: 10px;
                    color: rgba(255,255,255,0.4);
                    text-align: center;
                    padding: 4px;
                }
                .icon-item span {
                    font-size: 11px;
                    text-align: center;
                    text-shadow: 0 1px 2px var(--font-shadow);
                    max-width: 80px;
                    overflow: hidden;
                    text-overflow: ellipsis;
                    white-space: nowrap;
                }
                /* Function Screen */
                .function-screen {
                    position: relative;
                    width: 100%;
                    min-height: 100vh;
                    background: var(--bg-color);
                    margin-top: 2px;
                    border-top: 1px solid rgba(255,255,255,0.05);
                }
                .function-bg {
                    position: absolute;
                    top: 0; left: 0; right: 0; bottom: 0;
                    background-size: cover;
                    background-position: center;
                    z-index: 0;
                }
                \(funcBgB64 != nil ? """
                .function-bg::before {
                    content: '';
                    position: absolute;
                    top: 0; left: 0; right: 0; bottom: 0;
                    background-image: url('data:image/png;base64,\(funcBgB64!)');
                    background-size: cover;
                    background-position: center;
                    opacity: 0.9;
                }
                """ : """
                .function-bg::before {
                    content: '';
                    position: absolute;
                    top: 0; left: 0; right: 0; bottom: 0;
                    background: linear-gradient(135deg, #1a1a2e 0%, #16213e 50%, #0f0f23 100%);
                }
                """)}
                .function-dimmer-layer {
                    position: absolute;
                    top: 0; left: 0; right: 0; bottom: 0;
                    background: var(--function-dimmer);
                    z-index: 1;
                    pointer-events: none;
                }
                .function-content {
                    position: relative;
                    z-index: 2;
                    padding: 20px;
                    padding-top: 40px;
                }
                /* Focus indicator animation */
                @keyframes pulse {
                    0%, 100% { box-shadow: 0 0 0 0 var(--focus-color); }
                    50% { box-shadow: 0 0 0 8px transparent; }
                }
                .icon-item.focused {
                    animation: pulse 2s infinite;
                }
                /* Info panel */
                .info-panel {
                    position: fixed;
                    bottom: 0; left: 0; right: 0;
                    background: rgba(0,0,0,0.9);
                    backdrop-filter: blur(10px);
                    padding: 16px 20px;
                    border-top: 1px solid rgba(255,255,255,0.1);
                    z-index: 100;
                }
                .info-grid {
                    display: grid;
                    grid-template-columns: repeat(auto-fit, minmax(140px, 1fr));
                    gap: 12px;
                    font-size: 12px;
                }
                .info-item {
                    display: flex;
                    flex-direction: column;
                    gap: 4px;
                }
                .info-label { color: rgba(255,255,255,0.5); font-size: 10px; text-transform: uppercase; }
                .info-value { color: var(--font-color); font-weight: 500; }
                .theme-meta {
                    padding: 20px;
                    border-bottom: 1px solid rgba(255,255,255,0.1);
                }
                .theme-meta h1 { font-size: 24px; margin-bottom: 8px; }
                .theme-meta p { color: rgba(255,255,255,0.6); font-size: 14px; }
                /* Responsive */
                @media (max-width: 480px) {
                    .icon-grid { grid-template-columns: repeat(3, 1fr); gap: 10px; }
                    .icon-item { padding: 8px; }
                    .icon-item img { width: 48px; height: 48px; }
                    .icon-item .placeholder { width: 48px; height: 48px; }
                    .icon-item span { font-size: 9px; }
                    .header { padding: 12px 16px; }
                    .title-text { font-size: 22px; }
                    .content-area { padding: 16px; padding-top: 70px; }
                }
            </style>
        </head>
        <body>
            <div class="preview-container">
                <!-- Theme Meta -->
                <div class="theme-meta">
                    <h1>\(title.isEmpty ? name : title)</h1>
                    <p>Theme ID: \(titleId) · Content ID: \(contentId) · Provider: \(provider)</p>
                </div>

                <!-- Home Screen -->
                <div class="home-screen">
                    <div class="home-bg"></div>
                    <div class="home-dimmer-layer"></div>
                    <div class="title-dimmer-layer"></div>
                    <div class="header">
                        <div class="title-text">\(title.isEmpty ? name : title)</div>
                        <div class="status-bar">
                            <span>🔔</span>
                            <span>🔋 85%</span>
                            <span>📶</span>
                            <span>14:30</span>
                        </div>
                    </div>
                    <div class="content-area">
                        <div class="section-title">Juegos y Apps</div>
                        <div class="icon-grid" id="content-icons">
                            \(contentIconsHtml)
                        </div>
                        <div class="section-title">Biblioteca</div>
                        <div class="icon-grid" id="function-icons">
                            \(functionIconsHtml)
                        </div>
                    </div>
                </div>

                <!-- Function Screen -->
                <div class="function-screen">
                    <div class="function-bg"></div>
                    <div class="function-dimmer-layer"></div>
                    <div class="function-content">
                        <div class="section-title">Pantalla de Funciones</div>
                        <div class="icon-grid">
                            \(functionIconsHtml)
                        </div>
                    </div>
                </div>

                <!-- Info Panel -->
                <div class="info-panel">
                    <div class="info-grid">
                        <div class="info-item">
                            <span class="info-label">Theme Color</span>
                            <span class="info-value">Preset \(themeColor)</span>
                        </div>
                        <div class="info-item">
                            <span class="info-label">Font Color</span>
                            <span class="info-value">\(fontColor)</span>
                        </div>
                        <div class="info-item">
                            <span class="info-label">Focus Color</span>
                            <span class="info-value">\(focusColor)</span>
                        </div>
                        <div class="info-item">
                            <span class="info-label">Home BGM</span>
                            <span class="info-value">\(homeBgmEnabled == "True" ? "Enabled" : "Disabled")</span>
                        </div>
                    </div>
                </div>
            </div>

            <script>
                // Simple focus simulation for demo
                const icons = document.querySelectorAll('.icon-item:not(.empty)');
                let currentFocus = 0;
                if (icons.length > 0) {
                    icons[0].classList.add('focused');
                    setInterval(() => {
                        icons[currentFocus].classList.remove('focused');
                        currentFocus = (currentFocus + 1) % icons.length;
                        icons[currentFocus].classList.add('focused');
                    }, 3000);
                }

                // Touch/click feedback
                icons.forEach(icon => {
                    icon.addEventListener('click', () => {
                        icon.style.transform = 'scale(0.95)';
                        setTimeout(() => icon.style.transform = '', 100);
                    });
                });
            </script>
        </body>
        </html>
        """
        return html
    }

    /// Exports the HTML preview to a file that can be shared/opened in browser.
    func exportHtmlPreview() throws -> URL {
        let html = try generateHtmlPreview()
        let outDir = Storage.pkgDir.appendingPathComponent(name, isDirectory: true)
        try FileManager.default.createDirectory(at: outDir, withIntermediateDirectories: true)
        let out = outDir.appendingPathComponent("\(safeName)_preview.html")
        try html.write(to: out, atomically: true, encoding: .utf8)
        return out
    }

    // MARK: - PKG Import (basic extraction)

    /// Attempts to import a theme from an existing PKG file.
    /// Note: Full PKG extraction requires native support. This is a placeholder
    /// that reads theme.xml if the PKG was created by this app (known structure).
    func importFromPkg(_ pkgUrl: URL) throws {
        // For now, we can only import from our own PKG structure
        // Full PKG parsing would require adding ps4ts_extract_pkg to the C API
        throw ThemeError.message("Importación de PKG externo aún no implementada. Use la estructura de carpetas del proyecto.")
    }

    // MARK: - Enhanced Icon Auto-Generation

    /// Generates function and content icons based on the home background style.
    /// Creates stylized icons that match the theme's visual language.
    func autoGenerateIconsFromBackground() throws {
        guard let homeBgPath = ["texture/background/homescreen.png", "texture/background/background_home.png"]
            .first(where: { exists($0) }),
              let homeImage = UIImage(contentsOfFile: file(homeBgPath).path) else {
            throw ThemeError.message("Primero configure el fondo del menú principal.")
        }

        // Extract dominant colors from background
        let colors = homeImage.dominantColors(count: 5)
        let primaryColor = colors.first ?? UIColor.systemBlue
        let secondaryColor = colors.count > 1 ? colors[1] : primaryColor.withAlphaComponent(0.7)
        let accentColor = colors.count > 2 ? colors[2] : primaryColor.withAlphaComponent(0.5)

        // Generate function icons (128x128 with glow variant 152x152)
        for slot in ThemeSlot.functionIcons {
            let icon = generateStyledIcon(
                baseImage: homeImage,
                size: CGSize(width: slot.width, height: slot.height),
                primaryColor: primaryColor,
                secondaryColor: secondaryColor,
                accentColor: accentColor,
                style: .function,
                label: slot.title
            )
            try write(try ImageRender.png(icon, width: slot.width, height: slot.height, fit: .contain),
                      to: slot.primaryPath, width: slot.width, height: slot.height)
            if let alt = slot.altPath {
                let glowIcon = addGlowEffect(to: icon, color: accentColor)
                try write(try ImageRender.png(glowIcon, width: slot.altWidth, height: slot.altHeight, fit: .contain),
                          to: alt, width: slot.altWidth, height: slot.altHeight)
            }
        }

        // Generate content icons (512x512 with 4k variant 660x660)
        for slot in ThemeSlot.contentIcons {
            let icon = generateStyledIcon(
                baseImage: homeImage,
                size: CGSize(width: slot.width, height: slot.height),
                primaryColor: primaryColor,
                secondaryColor: secondaryColor,
                accentColor: accentColor,
                style: .content,
                label: slot.title
            )
            try write(try ImageRender.png(icon, width: slot.width, height: slot.height, fit: .contain),
                      to: slot.primaryPath, width: slot.width, height: slot.height)
            if let alt = slot.altPath {
                let glowIcon = addGlowEffect(to: icon, color: accentColor)
                try write(try ImageRender.png(glowIcon, width: slot.altWidth, height: slot.altHeight, fit: .contain),
                          to: alt, width: slot.altWidth, height: slot.altHeight)
            }
        }
        bump()
    }

    private enum IconStyle { case function, content }

    private func generateStyledIcon(
        baseImage: UIImage,
        size: CGSize,
        primaryColor: UIColor,
        secondaryColor: UIColor,
        accentColor: UIColor,
        style: IconStyle,
        label: String
    ) -> UIImage {
        let renderer = UIGraphicsImageRenderer(size: size)
        return renderer.image { ctx in
            let cgContext = ctx.cgContext
            let rect = CGRect(origin: .zero, size: size)

            // 1. Draw blurred/scaled background as base
            baseImage.draw(in: rect, blendMode: .normal, alpha: 0.3)

            // 2. Add gradient overlay based on theme colors
            let gradientColors = [
                primaryColor.withAlphaComponent(0.6).cgColor,
                secondaryColor.withAlphaComponent(0.4).cgColor,
                UIColor.clear.cgColor
            ]
            let gradient = CGGradient(colorsSpace: CGColorSpaceCreateDeviceRGB(),
                                      colors: gradientColors as CFArray,
                                      locations: [0.0, 0.5, 1.0])!
            cgContext.drawLinearGradient(gradient,
                                         start: CGPoint(x: 0, y: 0),
                                         end: CGPoint(x: size.width, y: size.height),
                                         options: [])

            // 3. Draw style-specific shape
            let center = CGPoint(x: size.width/2, y: size.height/2)
            let radius = min(size.width, size.height) * (style == .function ? 0.35 : 0.4)

            // Outer glow ring
            cgContext.setFillColor(accentColor.withAlphaComponent(0.3).cgColor)
            cgContext.fillEllipse(in: CGRect(x: center.x - radius*1.2, y: center.y - radius*1.2,
                                             width: radius*2.4, height: radius*2.4))

            // Main shape
            cgContext.setFillColor(primaryColor.withAlphaComponent(0.9).cgColor)
            cgContext.fillEllipse(in: CGRect(x: center.x - radius, y: center.y - radius,
                                             width: radius*2, height: radius*2))

            // Inner highlight
            cgContext.setFillColor(UIColor.white.withAlphaComponent(0.2).cgColor)
            cgContext.fillEllipse(in: CGRect(x: center.x - radius*0.6, y: center.y - radius*0.6,
                                             width: radius*1.2, height: radius*1.2))

            // 4. Add symbolic glyph based on label
            drawGlyph(in: cgContext, center: center, radius: radius*0.5, label: label, color: .white)

            // 5. Subtle border
            cgContext.setStrokeColor(accentColor.withAlphaComponent(0.5).cgColor)
            cgContext.setLineWidth(2)
            cgContext.strokeEllipse(in: CGRect(x: center.x - radius, y: center.y - radius,
                                               width: radius*2, height: radius*2))
        }
    }

    private func drawGlyph(in ctx: CGContext, center: CGPoint, radius: CGFloat, label: String, color: UIColor) {
        // Simple glyph based on function/content type
        let glyph: String
        switch label.lowercased() {
        case let s where s.contains("notif"): glyph = "🔔"
        case let s where s.contains("comunid") || s.contains("community"): glyph = "👥"
        case let s where s.contains("amigo") || s.contains("friend"): glyph = "👤"
        case let s where s.contains("event"): glyph = "📅"
        case let s where s.contains("mensaje") || s.contains("message"): glyph = "💬"
        case let s where s.contains("fiesta") || s.contains("party"): glyph = "🎮"
        case let s where s.contains("trofeo") || s.contains("trophy"): glyph = "🏆"
        case let s where s.contains("ajuste") || s.contains("setting"): glyph = "⚙️"
        case let s where s.contains("aliment") || s.contains("power"): glyph = "⏻"
        case let s where s.contains("navegador") || s.contains("browser"): glyph = "🌐"
        case let s where s.contains("disco") || s.contains("disc"): glyph = "💿"
        case let s where s.contains("carpeta") || s.contains("folder"): glyph = "📁"
        case let s where s.contains("galer") || s.contains("gallery"): glyph = "🖼"
        case let s where s.contains("bibliotec") || s.contains("library"): glyph = "📚"
        case let s where s.contains("live"): glyph = "📺"
        case let s where s.contains("share"): glyph = "📤"
        case let s where s.contains("tv") || s.contains("video"): glyph = "📺"
        case let s where s.contains("música") || s.contains("music") || s.contains("usb"): glyph = "🎵"
        default: glyph = "⬤"
        }

        let attrs: [NSAttributedString.Key: Any] = [
            .font: UIFont.systemFont(ofSize: radius * 1.2, weight: .medium),
            .foregroundColor: color
        ]
        let str = NSAttributedString(string: glyph, attributes: attrs)
        let size = str.size()
        str.draw(at: CGPoint(x: center.x - size.width/2, y: center.y - size.height/2))
    }

    private func addGlowEffect(to image: UIImage, color: UIColor) -> UIImage {
        let size = image.size
        let renderer = UIGraphicsImageRenderer(size: size)
        return renderer.image { ctx in
            let cgContext = ctx.cgContext
            let rect = CGRect(origin: .zero, size: size)

            // Draw glow layers
            for i in stride(from: 10, through: 2, by: -2) {
                let glowRadius = CGFloat(i)
                cgContext.setShadow(offset: .zero, blur: glowRadius, color: color.withAlphaComponent(0.15).cgColor)
                image.draw(in: rect)
            }
            // Draw original on top
            cgContext.setShadow(offset: .zero, blur: 0, color: nil)
            image.draw(in: rect)
        }
    }
}
