import SwiftUI
import UniformTypeIdentifiers

/// "Convertidores VAG": MP3 -> KVAG (music profile) and MP3 -> VAGp (navigation sounds),
/// saved to Theme Studio Files/VAG Files/ like in the Android app.
struct VagConvertersView: View {
    enum Kind { case music, navigation }

    @EnvironmentObject var settings: ThemeSettings
    @State private var importing: Kind?
    @State private var busy = false
    @State private var message: String?
    @State private var refresh = 0

    var body: some View {
        StudioPage {
            InfoCard(title: "¿Qué convertidor quieres usar?",
                     text: "Música: KVAG/IMA SSI en VAG Music Theme → VAG → AT9 → bgm_home.at9. Navegación: VAGp/HEVAG desde VAG Navigation → se_cursor.vag, se_decide.vag y se_cancel.vag. Son formatos distintos y no se intercambian.")
            if busy {
                Card { HStack { ProgressView(); Text(settings.tr("Convirtiendo MP3 a KVAG") + "…").foregroundStyle(settings.text) } }
            }

            SectionTitle("BIBLIOTECA VAG MUSIC THEME")
            Text(settings.tr("MP3 → KVAG / IMA SSI · 44.1 kHz estéreo")).font(.system(size: 12)).foregroundStyle(settings.muted)
            ActionButton(title: "Seleccionar música MP3 para convertir a KVAG", primary: true, disabled: busy) { importing = .music }
            fileList(Storage.vagMusicDir, empty: "Todavía no hay música KVAG", delete: "Eliminar KVAG", icon: "music.note")

            SectionTitle("BIBLIOTECA VAG NAVIGATION")
            Text(settings.tr("VAGp · HEVAG · 48 kHz · estéreo")).font(.system(size: 12)).foregroundStyle(settings.muted)
            ActionButton(title: "Seleccionar MP3 para efectos de navegación", primary: true, disabled: busy) { importing = .navigation }
            fileList(Storage.vagNavDir, empty: "Todavía no hay sonidos VAGp", delete: "Eliminar VAGp", icon: "waveform")
        }
        .navigationTitle(settings.tr("Convertidores VAG"))
        .navigationBarTitleDisplayMode(.inline)
        .fileImporter(isPresented: Binding(get: { importing != nil }, set: { if !$0 { importing = nil } }),
                      allowedContentTypes: [.audio, .mp3, .mpeg4Audio, .wav, .item],
                      allowsMultipleSelection: true) { result in
            guard let kind = importing else { return }
            importing = nil
            handle(result, kind: kind)
        }
        .alert(settings.tr("Aviso"), isPresented: Binding(get: { message != nil }, set: { if !$0 { message = nil } })) {
            Button(settings.tr("Aceptar"), role: .cancel) {}
        } message: { Text(settings.tr(message ?? "")) }
    }

    private func files(in dir: URL) -> [URL] {
        _ = refresh
        let items = (try? FileManager.default.contentsOfDirectory(
            at: dir, includingPropertiesForKeys: [.contentModificationDateKey, .fileSizeKey])) ?? []
        return items.sorted {
            let a = (try? $0.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate) ?? .distantPast
            let b = (try? $1.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate) ?? .distantPast
            return a > b
        }
    }

    @ViewBuilder
    private func fileList(_ dir: URL, empty: String, delete: String, icon: String) -> some View {
        let list = files(in: dir)
        if list.isEmpty {
            InfoCard(title: empty, text: dir.lastPathComponent + "/", translateText: false)
        } else {
            ForEach(list, id: \.self) { url in
                Card {
                    HStack(spacing: 10) {
                        Image(systemName: icon).foregroundStyle(settings.accent)
                        VStack(alignment: .leading, spacing: 2) {
                            Text(url.lastPathComponent).font(.system(size: 13, weight: .bold)).foregroundStyle(settings.text)
                            let size = (try? url.resourceValues(forKeys: [.fileSizeKey]).fileSize) ?? 0
                            Text("\(size) bytes").font(.system(size: 11)).foregroundStyle(settings.muted)
                        }
                        Spacer()
                        ShareLink(item: url) { Image(systemName: "square.and.arrow.up") }
                        Button(role: .destructive) {
                            try? FileManager.default.removeItem(at: url); refresh += 1
                        } label: { Image(systemName: "trash") }
                        .accessibilityLabel(settings.tr(delete))
                    }
                }
            }
        }
    }

    private func handle(_ result: Result<[URL], Error>, kind: Kind) {
        switch result {
        case .failure(let e): message = e.localizedDescription
        case .success(let urls):
            guard !urls.isEmpty else { message = "Selecciona uno o varios archivos MP3."; return }
            busy = true
            Task.detached(priority: .userInitiated) {
                var failure: String?
                for url in urls {
                    let scoped = url.startAccessingSecurityScopedResource()
                    defer { if scoped { url.stopAccessingSecurityScopedResource() } }
                    do {
                        try convert(url, kind: kind)
                    } catch { failure = error.localizedDescription }
                }
                await MainActor.run {
                    busy = false; refresh += 1
                    message = failure ?? (kind == .music ? "Archivo KVAG creado correctamente." : "Conversión terminada")
                }
            }
        }
    }

    private func convert(_ source: URL, kind: Kind) throws {
        Storage.ensure()
        let base = source.deletingPathExtension().lastPathComponent
            .replacingOccurrences(of: "[^A-Za-z0-9_-]+", with: "_", options: .regularExpression)
        let safe = base.isEmpty ? "audio" : String(base.prefix(48))
        let tmp = FileManager.default.temporaryDirectory.appendingPathComponent("ps4ts-\(UUID().uuidString)")
        try FileManager.default.createDirectory(at: tmp, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: tmp) }
        let dir = kind == .music ? Storage.vagMusicDir : Storage.vagNavDir
        let ext = kind == .music ? "kvag" : "vag"
        var dest = dir.appendingPathComponent("\(safe).\(ext)")
        var n = 2
        while FileManager.default.fileExists(atPath: dest.path) {
            dest = dir.appendingPathComponent("\(safe)_\(n).\(ext)"); n += 1
        }
        let staged = tmp.appendingPathComponent("out.\(ext)")
        if kind == .music { try AudioConverter.toKvag(source: source, output: staged, workDir: tmp) }
        else { try AudioConverter.toVagp(source: source, output: staged, name: safe, workDir: tmp) }
        try FileManager.default.moveItem(at: staged, to: dest)
    }
}
