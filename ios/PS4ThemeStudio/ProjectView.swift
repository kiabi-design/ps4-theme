import SwiftUI
import PhotosUI
import UniformTypeIdentifiers

/// Theme editor (Android "openProject" page): backgrounds, colors, icons, audio, identity and build.
struct ProjectView: View {
    @EnvironmentObject var settings: ThemeSettings
    @StateObject private var project: ThemeProject
    @State private var message: String?
    @State private var bitrate = 144
    @State private var loop = true
    @State private var importTarget: SoundSlot?
    @State private var showAudioImporter = false
    @State private var themeColor = 0
    @State private var colors: [String: Color] = [:]
    @State private var open: Set<String> = ["backgrounds", "build", "preview"]
    @State private var exportFormat: ExportFormat = .pkg
    @State private var showExportSheet = false
    @State private var exportedFile: URL?

    init(url: URL) { _project = StateObject(wrappedValue: ThemeProject(url: url)) }

    // Same list as ThemeColorOption in the Android app (theme.xml ARGB fields).
    private static let colorOptions: [(tag: String, title: String, desc: String, def: String)] = [
        ("fontcolor", "Color del texto", "Texto de los elementos del sistema", "#FFFFFFFF"),
        ("fontshadowcolor", "Sombra del texto", "Sombra de las letras cuando el estilo Standard está activo", "#00000000"),
        ("focuscolor", "Color de enfoque", "Resaltado de elementos seleccionados", "#FF1E9BFF"),
        ("homescreen-dimmer", "Oscurecimiento del inicio", "Filtro de color sobre la zona superior del menú principal", "#00000000"),
        ("functionscreen-dimmer", "Oscurecimiento de funciones", "Filtro de color sobre la pantalla de funciones", "#00000000"),
        ("titlename-dimmer", "Oscurecimiento del título", "Filtro detrás del nombre de la aplicación", "#00000000"),
    ]
    private static let systemColors = [
        "Azul (predeterminado)", "Rosa", "Rojo", "Azul marino",
        "Gris oscuro", "Dorado", "Azul acero claro", "Morado",
    ]

    private enum ExportFormat: String, CaseIterable, Identifiable {
        case pkg = "PKG"
        case html = "HTML (предпросмотр)"
        var id: String { rawValue }
        var icon: String { self == .pkg ? "cube.box.fill" : "doc.richtext.fill" }
        var description: String {
            self == .pkg
                ? "Устанавливаемый пакет для PS4 (требует прошивку)"
                : "Веб-страница для просмотра в браузере телефона/ПК"
        }
    }

    var body: some View {
        StudioPage {
            Text(settings.tr("Editor de temas")).font(.system(size: 22, weight: .heavy)).foregroundStyle(settings.text)
            Text(settings.tr("Los cambios se guardan dentro del tema seleccionado y permanecen disponibles sin internet. Esta vista es una recreación visual, no una emulación del firmware."))
                .font(.system(size: 12)).foregroundStyle(settings.muted)

            section("backgrounds", "FONDOS", "Fondo principal y fondo de funciones") {
                ForEach(ThemeSlot.backgrounds) { slotRow($0) }
                Text(settings.tr("El icono se generará automáticamente desde el fondo principal.")).font(.system(size: 11)).foregroundStyle(settings.muted)
                Text(settings.tr("La demostración utilizará el fondo del menú principal.")).font(.system(size: 11)).foregroundStyle(settings.muted)
            }
            section("colors", "COLORES DEL TEMA", "Paleta del sistema, texto, enfoque y filtros de pantalla") {
                HStack {
                    Text(settings.tr("Color principal de PS4")).foregroundStyle(settings.text).font(.system(size: 14, weight: .semibold))
                    Spacer()
                    Picker("", selection: $themeColor) {
                        ForEach(0..<Self.systemColors.count, id: \.self) { i in
                            Text("\(i) · " + settings.tr(Self.systemColors[i])).tag(i)
                        }
                    }
                    .pickerStyle(.menu).labelsHidden()
                    .onChange(of: themeColor) { v in saveTag("themecolor", "\(v)") }
                }
                ForEach(Self.colorOptions, id: \.tag) { opt in
                    VStack(alignment: .leading, spacing: 2) {
                        ColorPicker(selection: colorBinding(opt.tag, def: opt.def), supportsOpacity: true) {
                            Text(settings.tr(opt.title)).font(.system(size: 14, weight: .semibold)).foregroundStyle(settings.text)
                        }
                        Text(settings.tr(opt.desc)).font(.system(size: 10)).foregroundStyle(settings.muted)
                    }
                }
                Text(settings.tr("Los seis campos de color usan ARGB (#AARRGGBB): AA controla la transparencia y RR/GG/BB los canales rojo, verde y azul. Los cambios se guardan en theme.xml y se incluyen al generar el tema."))
                    .font(.system(size: 10)).foregroundStyle(settings.muted)
            }
            section("functions", "ICONOS DE FUNCIONES", "Toca directamente un icono de funciones para sustituir su imagen.") {
                ForEach(ThemeSlot.functionIcons) { slotRow($0) }
            }
            section("content", "ÁREA DE CONTENIDO", "Área de contenido · iconos PS4") {
                ForEach(ThemeSlot.contentIcons) { slotRow($0) }
            }
            section("audio", "AUDIO DEL TEMA", "Música de inicio y sonidos de navegación") {
                HStack {
                    Text(settings.tr("Bitrate ATRAC9")).foregroundStyle(settings.text).font(.system(size: 14, weight: .semibold))
                    Spacer()
                    Picker("", selection: $bitrate) {
                        ForEach([72, 96, 120, 144], id: \.self) { Text("\($0) kbps").tag($0) }
                    }
                    .pickerStyle(.menu).labelsHidden()
                }
                Toggle(settings.tr("Repetir la música automáticamente"), isOn: $loop)
                    .font(.system(size: 14, weight: .semibold)).foregroundStyle(settings.text)
                soundRow(SoundSlot.home)
                ForEach(SoundSlot.navigation) { soundRow($0) }
            }
            section("identity", "IDENTIDAD DEL TEMA", "Editar ID y nombre del creador") {
                field("Title ID · 4 letras y 5 números", text: $project.titleId, mono: true)
                field("Content ID · incluye el Title ID", text: $project.contentId, mono: true)
                field("Nombre del creador (PROVIDER)", text: $project.provider, mono: false)
                HStack(spacing: 10) {
                    ActionButton(title: "Sugerir Content ID") { project.suggestContentId() }
                    ActionButton(title: "Guardar", primary: true) {
                        run {
                            try project.validateIdentity()
                            try project.saveManifest()
                            try project.regenerateParamSfo().throwIfFailed()
                            return "Identidad guardada y PARAM.SFO actualizado."
                        }
                    }
                }
                Text(settings.tr("El nombre del creador se guarda en PROVIDER dentro de sce_sys/param.sfo. El valor inicial es PS4 Theme Studio y puedes cambiarlo."))
                    .font(.system(size: 10)).foregroundStyle(settings.muted)
            }
            section("preview", "ПРЕДВАРИТЕЛЬНЫЙ ПРОСМОТР", "Посмотрите, как тема будет выглядеть на PS4, и экспортируйте") {
                // Format picker
                VStack(alignment: .leading, spacing: 8) {
                    Text(settings.tr("Формат экспорта")).font(.system(size: 14, weight: .semibold)).foregroundStyle(settings.text)
                    Picker("", selection: $exportFormat) {
                        ForEach(ExportFormat.allCases) { fmt in
                            Label(fmt.rawValue, systemImage: fmt.icon).tag(fmt)
                        }
                    }
                    .pickerStyle(.segmented)
                    Text(settings.tr(exportFormat.description)).font(.system(size: 11)).foregroundStyle(settings.muted)
                }

                // Preview button
                ActionButton(title: "Открыть превью в браузере", disabled: project.busy) {
                    do {
                        let url = try project.exportHtmlPreview()
                        exportedFile = url
                        showExportSheet = true
                    } catch { message = error.localizedDescription }
                }

                // Export button (PKG or HTML)
                ActionButton(title: exportFormat == .pkg ? "3 · Generar PKG" : "Экспортировать HTML", primary: true, disabled: project.busy) {
                    if exportFormat == .pkg { buildPkg() }
                    else {
                        do {
                            let url = try project.exportHtmlPreview()
                            exportedFile = url
                            showExportSheet = true
                            message = "HTML-превью сохранено: \(url.lastPathComponent)"
                        } catch { message = error.localizedDescription }
                    }
                }

                if project.busy { HStack { ProgressView(); Text(settings.tr("No cierres la aplicación.")).foregroundStyle(settings.muted).font(.system(size: 12)) } }
                if let pkg = project.lastPkg, exportFormat == .pkg {
                    Text(pkg.lastPathComponent).font(.system(size: 12, weight: .bold)).foregroundStyle(settings.text)
                    ShareLink(item: pkg) {
                        Label(settings.tr("Enviar / guardar PKG"), systemImage: "square.and.arrow.up")
                    }
                    .buttonStyle(StudioButtonStyle(settings: settings))
                }
                if let html = exportedFile, exportFormat == .html {
                    Text(html.lastPathComponent).font(.system(size: 12, weight: .bold)).foregroundStyle(settings.text)
                    ShareLink(item: html) {
                        Label(settings.tr("Открыть / поделиться HTML"), systemImage: "square.and.arrow.up")
                    }
                    .buttonStyle(StudioButtonStyle(settings: settings))
                }
                if !project.log.isEmpty {
                    Text(settings.tr(project.log)).font(.system(size: 10, design: .monospaced)).foregroundStyle(settings.muted)
                }
                Text(settings.tr("Generar GP4 guarda el archivo .gp4 en GP4 Theme Files. Generar PKG construye el GP4 internamente y no conserva ese manifiesto por separado."))
                    .font(.system(size: 10)).foregroundStyle(settings.muted)
                Text(settings.tr("HTML-превью можно открыть в любом браузере (Safari, Chrome) на телефоне или ПК — оно показывает макет PS4 с вашими цветами, фонами и иконками."))
                    .font(.system(size: 10)).foregroundStyle(settings.accent)
            }
            // Icons auto-generation section
            section("icons", "АВТОГЕНЕРАЦИЯ ИКОНОК", "Создать иконки функций и контента в стиле фона") {
                ActionButton(title: "Сгенерировать иконки из фона меню", disabled: project.busy) {
                    run {
                        try project.autoGenerateIconsFromBackground()
                        return "Иконки функций и контента созданы в стиле вашего фона."
                    }
                }
                Text(settings.tr("Анализирует доминирующие цвета фона главного меню и создаёт единообразные иконки для всех слотов функций и контента. Существующие иконки будут заменены."))
                    .font(.system(size: 10)).foregroundStyle(settings.muted)
            }
        }
        .navigationTitle(project.name)
        .navigationBarTitleDisplayMode(.inline)
        .alert(settings.tr("Aviso"), isPresented: Binding(get: { message != nil }, set: { if !$0 { message = nil } })) {
            Button(settings.tr("Aceptar"), role: .cancel) {}
        } message: { Text(settings.tr(message ?? "")) }
        .fileImporter(isPresented: $showAudioImporter, allowedContentTypes: [.audio, .mp3, .mpeg4Audio, .wav, .item]) { handleAudio($0) }
        .onAppear(perform: loadValues)
    }

    // MARK: Building blocks
    @ViewBuilder
    private func section(_ key: String, _ title: String, _ subtitle: String,
                         @ViewBuilder content: () -> some View) -> some View {
        let isOpen = open.contains(key)
        Card(padding: 0) {
            VStack(alignment: .leading, spacing: 0) {
                Button {
                    withAnimation(.easeInOut(duration: 0.2)) {
                        if isOpen { open.remove(key) } else { open.insert(key) }
                    }
                } label: {
                    HStack {
                        VStack(alignment: .leading, spacing: 3) {
                            Text(settings.tr(title)).font(.system(size: 13, weight: .bold)).tracking(1.2).foregroundStyle(settings.accent)
                            Text(settings.tr(subtitle)).font(.system(size: 11)).foregroundStyle(settings.muted)
                                .multilineTextAlignment(.leading)
                        }
                        Spacer()
                        Image(systemName: isOpen ? "chevron.up" : "chevron.down").foregroundStyle(settings.muted)
                    }
                    .padding(16).contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityLabel(settings.tr(isOpen ? "Contraer sección" : "Expandir sección"))
                if isOpen {
                    VStack(alignment: .leading, spacing: 12) { content() }
                        .padding(.horizontal, 16).padding(.bottom, 16)
                }
            }
        }
    }

    private func field(_ title: String, text: Binding<String>, mono: Bool) -> some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(settings.tr(title)).font(.system(size: 11, weight: .semibold)).foregroundStyle(settings.muted)
            TextField("", text: text)
                .textInputAutocapitalization(mono ? .characters : .never).autocorrectionDisabled()
                .font(mono ? .system(.footnote, design: .monospaced) : .system(size: 14))
                .foregroundStyle(settings.text)
                .padding(10)
                .background(RoundedRectangle(cornerRadius: 10).fill(settings.background.opacity(0.6)))
                .overlay(RoundedRectangle(cornerRadius: 10).stroke(settings.stroke, lineWidth: 1))
        }
    }

    private func slotRow(_ slot: ThemeSlot) -> some View {
        SlotRow(project: project, slot: slot, onError: { message = $0 })
            .id("\(slot.key)-\(project.revision)")
    }

    private func soundRow(_ slot: SoundSlot) -> some View {
        let installed = project.exists("sound/\(slot.outputName)")
        return HStack {
            VStack(alignment: .leading, spacing: 2) {
                Text(settings.tr(slot.title)).font(.system(size: 14, weight: .semibold)).foregroundStyle(settings.text)
                Text(installed ? "\(slot.outputName) ✓" : settings.tr("Este archivo todavía no está configurado."))
                    .font(.system(size: 11)).foregroundStyle(installed ? settings.accent : settings.muted)
            }
            Spacer()
            Button(settings.tr("Seleccionar")) { importTarget = slot; showAudioImporter = true }
                .buttonStyle(StudioButtonStyle(settings: settings)).fixedSize()
                .disabled(project.busy)
            if installed {
                Button(role: .destructive) { try? project.removeSound(slot) } label: { Image(systemName: "trash") }
                    .buttonStyle(.borderless)
            }
        }
        .id("\(slot.id)-\(project.revision)")
    }

    // MARK: Colors
    private func colorBinding(_ tag: String, def: String) -> Binding<Color> {
        Binding(get: { colors[tag] ?? Color(argbHex: def) ?? .white },
                set: { colors[tag] = $0; saveTag(tag, $0.argbHex) })
    }

    private func loadValues() {
        themeColor = Int(project.readTag("themecolor", fallback: "0")) ?? 0
        for opt in Self.colorOptions {
            colors[opt.tag] = Color(argbHex: project.readTag(opt.tag, fallback: opt.def))
        }
    }

    private func saveTag(_ tag: String, _ value: String) {
        do { try project.updateTag(tag, value: value) } catch { message = error.localizedDescription }
    }

    // MARK: Actions
    private func run(_ work: () throws -> String) {
        do { message = try work() } catch { message = error.localizedDescription }
    }

    private func buildPkg() {
        project.busy = true
        project.log = ""
        let p = project
        Task.detached(priority: .userInitiated) {
            do {
                let url = try p.buildPkg()
                await MainActor.run { p.lastPkg = url; p.busy = false; message = "PKG generado" }
            } catch {
                await MainActor.run { p.busy = false; message = error.localizedDescription }
            }
        }
    }

    private func buildGp4() {
        project.busy = true
        let p = project
        Task.detached(priority: .userInitiated) {
            do {
                _ = try p.generateGp4()
                await MainActor.run { p.busy = false; message = "Recurso guardado correctamente." }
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
                    await MainActor.run { p.busy = false; p.revision += 1; message = "Audio instalado correctamente." }
                } catch {
                    await MainActor.run { p.busy = false; message = error.localizedDescription }
                }
            }
        }
    }
}

struct SlotRow: View {
    @EnvironmentObject var settings: ThemeSettings
    @ObservedObject var project: ThemeProject
    let slot: ThemeSlot
    let onError: (String) -> Void
    @State private var item: PhotosPickerItem?

    var body: some View {
        HStack(spacing: 12) {
            Group {
                if let img = project.thumbnail(slot: slot) {
                    Image(uiImage: img).resizable().scaledToFit()
                } else {
                    Image(systemName: "photo").foregroundStyle(settings.muted)
                }
            }
            .frame(width: 56, height: 56)
            .background(settings.background.opacity(0.6))
            .clipShape(RoundedRectangle(cornerRadius: 8))
            .overlay(RoundedRectangle(cornerRadius: 8).stroke(settings.stroke, lineWidth: 1))

            VStack(alignment: .leading, spacing: 2) {
                Text(settings.tr(slot.title)).font(.system(size: 14, weight: .semibold)).foregroundStyle(settings.text)
                Text(slot.sizeLabel).font(.system(size: 11)).foregroundStyle(settings.muted)
            }
            Spacer()
            PhotosPicker(selection: $item, matching: .images) {
                Text(settings.tr("Elegir imagen")).font(.system(size: 12, weight: .bold))
                    .foregroundStyle(settings.accent)
            }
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
                        throw ThemeError.message("El archivo seleccionado no contiene una imagen válida.")
                    }
                    try project.setImage(image, slot: slot)
                } catch { onError(error.localizedDescription) }
                item = nil
            }
        }
    }
}
