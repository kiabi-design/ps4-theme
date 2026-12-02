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
}
