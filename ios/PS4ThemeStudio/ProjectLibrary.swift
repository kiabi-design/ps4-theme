import Foundation

/// List of theme projects stored in Documents/Theme Studio Files/theme files.
final class ProjectLibrary: ObservableObject {
    struct Entry: Identifiable, Hashable {
        let url: URL
        let name: String
        let updated: String
        var id: URL { url }
    }

    @Published private(set) var entries: [Entry] = []

    init() { reload() }

    func reload() {
        Storage.ensure()
        let items = (try? FileManager.default.contentsOfDirectory(
            at: Storage.projectsDir, includingPropertiesForKeys: [.isDirectoryKey])) ?? []
        entries = items
            .filter { (try? $0.resourceValues(forKeys: [.isDirectoryKey]).isDirectory) == true }
            .map { url -> Entry in
                var name = url.lastPathComponent
                var updated = ""
                if let data = try? Data(contentsOf: url.appendingPathComponent("project.json")),
                   let o = try? JSONSerialization.jsonObject(with: data) as? [String: Any] {
                    name = o["themeName"] as? String ?? name
                    updated = o["updatedUtc"] as? String ?? ""
                }
                return Entry(url: url, name: name, updated: updated)
            }
            .sorted { $0.name.localizedCaseInsensitiveCompare($1.name) == .orderedAscending }
    }

    @discardableResult
    func create(name: String) throws -> URL {
        let p = try ThemeProject.create(name: name)
        reload()
        return p.url
    }

    func delete(_ url: URL) throws {
        try FileManager.default.removeItem(at: url)
        reload()
    }

    func rename(_ url: URL, to raw: String) throws {
        let name = raw.trimmingCharacters(in: .whitespaces)
        guard Validation.isValidProjectName(name) else {
            throw ThemeError.message("Usa de 1 a 64 caracteres: letras, números, espacios, guion, punto o guion bajo.")
        }
        let dest = Storage.projectsDir.appendingPathComponent(name, isDirectory: true)
        guard !FileManager.default.fileExists(atPath: dest.path) else {
            throw ThemeError.message("Ya existe un tema con ese nombre.")
        }
        try FileManager.default.moveItem(at: url, to: dest)
        let manifest = dest.appendingPathComponent("project.json")
        if let data = try? Data(contentsOf: manifest),
           var o = try? JSONSerialization.jsonObject(with: data) as? [String: Any] {
            o["themeName"] = name
            o["updatedUtc"] = ISO8601DateFormatter().string(from: Date())
            if let out = try? JSONSerialization.data(withJSONObject: o, options: [.prettyPrinted, .sortedKeys]) {
                try? out.write(to: manifest, options: .atomic)
            }
        }
        reload()
    }

    /// Imports a theme from a PKG file or project folder.
    /// For PKG: attempts to extract theme.xml and assets (limited support).
    /// For folder: copies the project structure to theme files.
    @discardableResult
    func importTheme(from sourceUrl: URL) throws -> URL {
        let isPkg = sourceUrl.pathExtension.lowercased() == "pkg"
        let isDirectory = (try? sourceUrl.resourceValues(forKeys: [.isDirectoryKey]).isDirectory) == true

        guard isPkg || isDirectory else {
            throw ThemeError.message("Выберите .pkg файл или папку проекта.")
        }

        Storage.ensure()

        if isDirectory {
            // Import from project folder - copy to theme files
            let name = sourceUrl.lastPathComponent
            let dest = Storage.projectsDir.appendingPathComponent(name, isDirectory: true)

            // Handle name conflicts
            var finalName = name
            var finalDest = dest
            var counter = 2
            while FileManager.default.fileExists(atPath: finalDest.path) {
                finalName = "\(name)_\(counter)"
                finalDest = Storage.projectsDir.appendingPathComponent(finalName, isDirectory: true)
                counter += 1
            }

            try FileManager.default.copyItem(at: sourceUrl, to: finalDest)

            // Update project.json with new name
            let manifest = finalDest.appendingPathComponent("project.json")
            if let data = try? Data(contentsOf: manifest),
               var o = try? JSONSerialization.jsonObject(with: data) as? [String: Any] {
                o["themeName"] = finalName
                o["updatedUtc"] = ISO8601DateFormatter().string(from: Date())
                if let out = try? JSONSerialization.data(withJSONObject: o, options: [.prettyPrinted, .sortedKeys]) {
                    try? out.write(to: manifest, options: .atomic)
                }
            }

            reload()
            return finalDest
        } else {
            // PKG import - placeholder for now
            // Full PKG extraction would require native support (ps4ts_extract_pkg in C API)
            throw ThemeError.message("Импорт из PKG пока не поддерживается. Импортируйте папку проекта (theme files).")
        }
    }
}
}
