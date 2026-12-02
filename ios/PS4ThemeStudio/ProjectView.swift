import SwiftUI
import PhotosUI
import UniformTypeIdentifiers

struct ProjectView: View {
    @StateObject private var project: ThemeProject
    @State private var message: String?
    @State private var bitrate = 144
    @State private var loop = true
    @State private var importTarget: SoundSlot?
    @State private var showAudioImporter = false
    @State private var focusColor = Color(red: 0.12, green: 0.61, blue: 1.0)
    @State private var fontColor = Color.white

    init(url: URL) { _project = StateObject(wrappedValue: ThemeProject(url: url)) }

    var body: some View {
        Form {
            identitySection
            colorSection
            Section("Фоны") { ForEach(ThemeSlot.backgrounds) { slotRow($0) } }
            Section("Иконки функций") { ForEach(ThemeSlot.functionIcons) { slotRow($0) } }
            Section("Иконки содержимого") { ForEach(ThemeSlot.contentIcons) { slotRow($0) } }
            audioSection
            buildSection
        }
        .navigationTitle(project.name)
        .navigationBarTitleDisplayMode(.inline)
        .alert("Сообщение", isPresented: Binding(get: { message != nil }, set: { if !$0 { message = nil } })) {
            Button("OK", role: .cancel) {}
        } message: { Text(message ?? "") }
        .fileImporter(isPresented: $showAudioImporter, allowedContentTypes: [.audio, .mp3, .mpeg4Audio, .wav, .item]) { result in
            handleAudio(result)
        }
        .onAppear(perform: loadColors)
    }

    // MARK: Sections
    private var identitySection: some View {
        Section("Идентификатор пакета") {
            TextField("Название", text: $project.title)
            TextField("Title ID (CUSA12345)", text: $project.titleId)
                .textInputAutocapitalization(.characters).autocorrectionDisabled()
            TextField("Content ID", text: $project.contentId)
                .textInputAutocapitalization(.characters).autocorrectionDisabled()
                .font(.system(.footnote, design: .monospaced))
            TextField("Автор", text: $project.provider)
            Button("Сохранить и обновить PARAM.SFO") {
                run {
                    try project.validateIdentity()
                    try project.saveManifest()
                    try project.regenerateParamSfo().throwIfFailed()
                    return "PARAM.SFO обновлён."
                }
            }
        }
    }

    private var colorSection: some View {
        Section("Цвета") {
            ColorPicker("Цвет фокуса", selection: $focusColor)
                .onChange(of: focusColor) { _ in saveColor("focuscolor", focusColor) }
            ColorPicker("Цвет шрифта", selection: $fontColor)
                .onChange(of: fontColor) { _ in saveColor("fontcolor", fontColor) }
        }
    }

    private var audioSection: some View {
        Section("Звук") {
            Picker("Битрейт ATRAC9", selection: $bitrate) {
                ForEach([72, 96, 120, 144], id: \.self) { Text("\($0) kbps").tag($0) }
            }
            Toggle("Зациклить музыку", isOn: $loop)
            soundRow(SoundSlot.home)
            ForEach(SoundSlot.navigation) { soundRow($0) }
        }
    }

    private var buildSection: some View {
        Section("Сборка") {
            Button {
                buildPkg()
            } label: {
                HStack {
                    Text("Собрать PKG")
                    if project.busy { Spacer(); ProgressView() }
                }
            }
            .disabled(project.busy)
            if let pkg = project.lastPkg {
                Text(pkg.lastPathComponent).font(.footnote)
                ShareLink(item: pkg) { Label("Отправить / сохранить PKG", systemImage: "square.and.arrow.up") }
            }
            if !project.log.isEmpty {
                Text(project.log).font(.system(.caption2, design: .monospaced)).foregroundStyle(.secondary)
            }
            Text("Файлы также доступны в приложении «Файлы» → На iPhone → PS4 Theme Studio.")
                .font(.caption2).foregroundStyle(.secondary)
        }
    }

    // MARK: Rows
    private func slotRow(_ slot: ThemeSlot) -> some View {
        SlotRow(project: project, slot: slot, onError: { message = $0 })
            .id("\(slot.key)-\(project.revision)")
    }

    private func soundRow(_ slot: SoundSlot) -> some View {
        HStack {
            VStack(alignment: .leading) {
                Text(slot.title)
                Text(project.exists("sound/\(slot.outputName)") ? "\(slot.outputName) ✓" : "не задано")
                    .font(.caption).foregroundStyle(.secondary)
            }
            Spacer()
            Button("Выбрать") { importTarget = slot; showAudioImporter = true }
                .buttonStyle(.bordered)
            if project.exists("sound/\(slot.outputName)") {
                Button(role: .destructive) { try? project.removeSound(slot) } label: { Image(systemName: "trash") }
                    .buttonStyle(.borderless)
            }
        }
        .id("\(slot.id)-\(project.revision)")
    }

    // MARK: Actions
    private func run(_ work: @escaping () throws -> String) {
        do { message = try work() } catch { message = error.localizedDescription }
    }

    private func buildPkg() {
        project.busy = true
        project.log = ""
        let p = project
        Task.detached(priority: .userInitiated) {
            do {
                let url = try p.buildPkg()
                await MainActor.run { p.lastPkg = url; p.busy = false; message = "PKG создан: \(url.lastPathComponent)" }
            } catch {
                await MainActor.run { p.busy = false; message = error.localizedDescription }
            }
        }
    }

    private func handleAudio(_ result: Result<URL, Error>) {
        guard let slot = importTarget else { return }
        switch result {
        case .failure(let e): message = e.localizedDescription
        case .success(let url):
            let scoped = url.startAccessingSecurityScopedResource()
            let p = project, br = bitrate, lp = loop
            project.busy = true
            Task.detached(priority: .userInitiated) {
                defer { if scoped { url.stopAccessingSecurityScopedResource() } }
                do {
                    if slot.isHomeMusic { try p.installHomeMusic(from: url, bitrate: br, loop: lp) }
                    else { try p.installNavigationSound(from: url, slot: slot) }
                    await MainActor.run { p.busy = false; p.revision += 1; message = "Звук установлен." }
                } catch {
                    await MainActor.run { p.busy = false; message = error.localizedDescription }
                }
            }
        }
    }

    private func loadColors() {
        focusColor = Color(argbHex: project.readTag("focuscolor", fallback: "#FF1E9BFF")) ?? focusColor
        fontColor = Color(argbHex: project.readTag("fontcolor", fallback: "#FFFFFFFF")) ?? fontColor
    }

    private func saveColor(_ tag: String, _ color: Color) {
        do { try project.updateTag(tag, value: color.argbHex) } catch { message = error.localizedDescription }
    }
}

struct SlotRow: View {
    @ObservedObject var project: ThemeProject
    let slot: ThemeSlot
    let onError: (String) -> Void
    @State private var item: PhotosPickerItem?

    var body: some View {
        HStack(spacing: 12) {
            if let img = project.thumbnail(slot: slot) {
                Image(uiImage: img).resizable().scaledToFit().frame(width: 56, height: 56)
                    .background(Color.gray.opacity(0.2)).clipShape(RoundedRectangle(cornerRadius: 6))
            } else {
                RoundedRectangle(cornerRadius: 6).fill(Color.gray.opacity(0.2)).frame(width: 56, height: 56)
            }
            VStack(alignment: .leading) {
                Text(slot.title)
                Text(slot.sizeLabel).font(.caption).foregroundStyle(.secondary)
            }
            Spacer()
            PhotosPicker(selection: $item, matching: .images) { Text("Фото") }
                .buttonStyle(.bordered)
            if project.exists(slot.primaryPath) {
                Button(role: .destructive) { project.removeImage(slot: slot) } label: { Image(systemName: "trash") }
                    .buttonStyle(.borderless)
            }
        }
        .onChange(of: item) { newItem in
            guard let newItem else { return }
            Task {
                do {
                    guard let data = try await newItem.loadTransferable(type: Data.self),
                          let image = UIImage(data: data) else {
                        throw ThemeError.message("Не удалось прочитать изображение.")
                    }
                    try project.setImage(image, slot: slot)
                } catch { onError(error.localizedDescription) }
                item = nil
            }
        }
    }
}

// MARK: - Color helpers (#AARRGGBB, as used in theme.xml)
extension Color {
    init?(argbHex: String) {
        var s = argbHex.trimmingCharacters(in: .whitespaces)
        if s.hasPrefix("#") { s.removeFirst() }
        guard s.count == 8, let v = UInt32(s, radix: 16) else { return nil }
        self.init(.sRGB,
                  red: Double((v >> 16) & 0xff) / 255, green: Double((v >> 8) & 0xff) / 255,
                  blue: Double(v & 0xff) / 255, opacity: Double((v >> 24) & 0xff) / 255)
    }

    var argbHex: String {
        let ui = UIColor(self)
        var r: CGFloat = 0, g: CGFloat = 0, b: CGFloat = 0, a: CGFloat = 0
        ui.getRed(&r, green: &g, blue: &b, alpha: &a)
        func c(_ x: CGFloat) -> Int { Int((max(0, min(1, x)) * 255).rounded()) }
        return String(format: "#%02X%02X%02X%02X", c(a), c(r), c(g), c(b))
    }
}
