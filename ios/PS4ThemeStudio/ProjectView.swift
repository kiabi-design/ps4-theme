import SwiftUI
import PhotosUI
import UniformTypeIdentifiers

/// Theme editor (Android "openProject" page): backgrounds, colors, icons, audio, identity and build.
struct ProjectView: View {
    @EnvironmentObject var settings: ThemeSettings
    @EnvironmentObject var ps4: PS4Connection
    @StateObject private var project: ThemeProject
    @State private var message: String?
    @State private var bitrate = 144
    @State private var loop = true
    @State private var importTarget: SoundSlot?
    @State private var showAudioImporter = false
    @State private var themeColor = 0
    @State private var colors: [String: Color] = [:]
    @State private var open: Set<String> = ["backgrounds", "build"]
    @State private var iconStyle: IconStyle = .glass
    @State private var overwriteIcons = true
    @State private var customIconColor = false
    @State private var iconColor = Color(red: 0.35, green: 0.72, blue: 1.0)
    @State private var previewFile: URL?
    @State private var previewHTML: String?
    @State private var showPreview = false
    @State private var pinPreview = false
    @State private var previousColors: [(String, String)]?
    @State private var autoSummary: String?
    @State private var builtRevision = -1      // project.revision of the last PKG build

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
    private static let systemColors = SystemColors.names

    var body: some View {
        StudioPage {
            Text(settings.tr("Editor de temas")).font(.system(size: 22, weight: .heavy)).foregroundStyle(settings.text)
            Text(settings.tr("Los cambios se guardan dentro del tema seleccionado y permanecen disponibles sin internet. Esta vista es una recreación visual, no una emulación del firmware."))
                .font(.system(size: 12)).foregroundStyle(settings.muted)

            if !pinPreview {
                Card {
                    VStack(alignment: .leading, spacing: 8) {
                        HStack {
                            Text(settings.tr("VISTA PREVIA EN VIVO")).font(.system(size: 12, weight: .bold)).tracking(1.4)
                                .foregroundStyle(settings.accent)
                            Spacer()
                            Button(settings.tr("Fijar arriba")) { withAnimation { pinPreview = true } }
                                .font(.system(size: 12, weight: .bold)).foregroundStyle(settings.accent)
                        }
                        LivePreview(project: project)
                    }
                }
            }

            if ps4.isConnected {
                section("ps4apps", "APPS DE LA PS4", "Juegos instalados en la consola y sus iconos") {
                    PS4AppsPanel()
                }
            }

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
                ActionButton(title: "Colores automáticos desde el fondo", primary: true, disabled: project.busy) { autoColors() }
                if previousColors != nil {
                    ActionButton(title: "Deshacer colores automáticos") { undoAutoColors() }
                }
                if let autoSummary {
                    Text(settings.tr(autoSummary)).font(.system(size: 11)).foregroundStyle(settings.accent)
                }
                Text(settings.tr("Los seis campos de color usan ARGB (#AARRGGBB): AA controla la transparencia y RR/GG/BB los canales rojo, verde y azul. Los cambios se guardan en theme.xml y se incluyen al generar el tema."))
                    .font(.system(size: 10)).foregroundStyle(settings.muted)
            }
            section("autoicons", "ICONOS AUTOMÁTICOS", "Genera iconos que combinan con el fondo principal") {
                Picker("", selection: $iconStyle) {
                    ForEach(IconStyle.allCases) { Text(settings.tr($0.title)).tag($0) }
                }
                .pickerStyle(.segmented)
                Toggle(settings.tr("Color propio para los iconos"), isOn: $customIconColor)
                    .font(.system(size: 14, weight: .semibold)).foregroundStyle(settings.text)
                if customIconColor {
                    ColorPicker(settings.tr("Color de los iconos"), selection: $iconColor, supportsOpacity: false)
                        .font(.system(size: 14, weight: .semibold)).foregroundStyle(settings.text)
                }
                Toggle(settings.tr("Reemplazar iconos existentes"), isOn: $overwriteIcons)
                    .font(.system(size: 14, weight: .semibold)).foregroundStyle(settings.text)
                HStack(spacing: 10) {
                    ActionButton(title: "Iconos de funciones", disabled: project.busy) { generateIcons(.functions) }
                    ActionButton(title: "Iconos de contenido", disabled: project.busy) { generateIcons(.content) }
                }
                ActionButton(title: "Generar todos los iconos", primary: true, disabled: project.busy) { generateIcons(.all) }
                Text(settings.tr("Los colores se calculan a partir del fondo principal. Los iconos se guardan en los tamaños que exige el tema (incluidas las variantes 4K y glow)."))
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
            section("build", "COMPILACIÓN", "Genera los metadatos, el manifiesto GP4 o el paquete PKG del tema.") {
                ActionButton(title: "1 · Generar PARAM.SFO", disabled: project.busy) {
                    run {
                        try project.validateIdentity()
                        try project.saveManifest()
                        try project.regenerateParamSfo().throwIfFailed()
                        return "Identidad guardada y PARAM.SFO actualizado."
                    }
                }
                ActionButton(title: "2 · Generar GP4 (opcional)", disabled: project.busy) { buildGp4() }
                ActionButton(title: "3 · Generar PKG", primary: true, disabled: project.busy) { buildPkg() }
                ActionButton(title: "4 · Vista previa HTML", disabled: project.busy) { buildPreview() }
                if ps4.isConnected {
                    ActionButton(title: "5 · Instalar en la PS4", primary: true, disabled: project.busy || ps4.installing) { installOnPS4() }
                    Text(settings.tr("PS4 conectada") + " · " + ps4.host)
                        .font(.system(size: 11)).foregroundStyle(settings.accent)
                }
                if let file = previewFile, previewHTML != nil {
                    HStack(spacing: 10) {
                        ActionButton(title: "Ver vista previa") { showPreview = true }
                        ShareLink(item: file) { Label(settings.tr("Enviar HTML"), systemImage: "square.and.arrow.up") }
                            .buttonStyle(StudioButtonStyle(settings: settings))
                    }
                }
                if project.busy { HStack { ProgressView(); Text(settings.tr("No cierres la aplicación.")).foregroundStyle(settings.muted).font(.system(size: 12)) } }
                if let pkg = project.lastPkg {
                    Text(pkg.lastPathComponent).font(.system(size: 12, weight: .bold)).foregroundStyle(settings.text)
                    ShareLink(item: pkg) {
                        Label(settings.tr("Enviar / guardar PKG"), systemImage: "square.and.arrow.up")
                    }
                    .buttonStyle(StudioButtonStyle(settings: settings))
                }
                if !project.log.isEmpty {
                    Text(settings.tr(project.log)).font(.system(size: 10, design: .monospaced)).foregroundStyle(settings.muted)
                }
                Text(settings.tr("Generar GP4 guarda el archivo .gp4 en GP4 Theme Files. Generar PKG construye el GP4 internamente y no conserva ese manifiesto por separado."))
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
        .safeAreaInset(edge: .top, spacing: 0) {
            if pinPreview {
                VStack(spacing: 4) {
                    LivePreview(project: project, compact: true).frame(maxWidth: 420)
                    Button(settings.tr("Soltar vista previa")) { withAnimation { pinPreview = false } }
                        .font(.system(size: 11, weight: .bold)).foregroundStyle(settings.accent)
                }
                .padding(.horizontal, 16).padding(.vertical, 8)
                .frame(maxWidth: .infinity)
                .background(settings.background.opacity(0.96))
            }
        }
        .sheet(isPresented: $showPreview) {
            if let file = previewFile, let html = previewHTML {
                PreviewSheet(html: html, file: file).environmentObject(settings)
            }
        }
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
        let p = project, rev = project.revision
        Task.detached(priority: .userInitiated) {
            do {
                let url = try p.buildPkg()
                await MainActor.run { p.lastPkg = url; builtRevision = rev; p.busy = false; message = "PKG generado" }
            } catch {
                await MainActor.run { p.busy = false; message = error.localizedDescription }
            }
        }
    }

    /// Builds the PKG if the theme changed since the last build, then sends it to the connected PS4.
    private func installOnPS4() {
        project.busy = true
        project.log = ""
        let p = project, rev = project.revision, connection = ps4
        let reusable = builtRevision == rev ? p.lastPkg : nil
        Task {
            do {
                let pkg: URL
                if let r = reusable, FileManager.default.fileExists(atPath: r.path) {
                    pkg = r
                } else {
                    let fresh = try await Task.detached(priority: .userInitiated) { try p.buildPkg() }.value
                    await MainActor.run { p.lastPkg = fresh; builtRevision = rev }
                    pkg = fresh
                }
                let text = try await connection.install(pkg: pkg)
                await MainActor.run { p.busy = false; message = text }
            } catch {
                await MainActor.run { p.busy = false; message = error.localizedDescription }
            }
        }
    }

    private func autoColors() {
        guard let wallpaper = project.homeWallpaper() else {
            message = "Configura primero el fondo del menú principal."; return
        }
        project.busy = true
        let p = project
        Task.detached(priority: .userInitiated) {
            do {
                let s = ColorSmarts.suggest(for: wallpaper)
                let before = try ColorSmarts.apply(s, to: p)
                let summary = String(format: "Contraste del texto %.1f:1 · Color de enfoque %.1f:1", s.textContrast, s.focusContrast)
                await MainActor.run {
                    p.busy = false; previousColors = before; autoSummary = summary; loadValues()
                }
            } catch {
                await MainActor.run { p.busy = false; message = error.localizedDescription }
            }
        }
    }

    private func undoAutoColors() {
        guard let prev = previousColors else { return }
        do { try ColorSmarts.restore(prev, to: project); previousColors = nil; autoSummary = nil; loadValues() }
        catch { message = error.localizedDescription }
    }

    private func generateIcons(_ scope: IconScope) {
        project.busy = true
        let p = project, style = iconStyle, overwrite = overwriteIcons
        let tint: UIColor? = customIconColor ? UIColor(iconColor) : nil
        Task.detached(priority: .userInitiated) {
            do {
                let n = try IconGenerator.generate(for: p, scope: scope, style: style, overwrite: overwrite, accent: tint)
                await MainActor.run {
                    p.busy = false
                    message = n == 0 ? "No hay iconos nuevos que generar. Activa «Reemplazar iconos existentes»." : "Iconos generados: \(n)"
                }
            } catch {
                await MainActor.run { p.busy = false; message = error.localizedDescription }
            }
        }
    }

    private func buildPreview() {
        project.busy = true
        let p = project, s = settings
        Task.detached(priority: .userInitiated) {
            do {
                let (file, html) = try PreviewBuilder.write(project: p, settings: s)
                await MainActor.run {
                    p.busy = false; previewFile = file; previewHTML = html; showPreview = true
                }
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
    @State private var pending: UIImage?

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
                    pending = CropMath.prepared(image)
                } catch { onError(error.localizedDescription) }
                item = nil
            }
        }
        .fullScreenCover(isPresented: Binding(get: { pending != nil }, set: { if !$0 { pending = nil } })) {
            if let img = pending {
                CropEditor(image: img,
                           aspect: CGFloat(slot.width) / CGFloat(slot.height),
                           outW: max(slot.width, slot.altWidth), outH: max(slot.height, slot.altHeight),
                           allowFit: slot.fit == .contain,
                           onDone: { store($0) },
                           onFit: { store(img) },
                           onCancel: { pending = nil })
                    .environmentObject(settings)
            }
        }
    }

    private func store(_ image: UIImage) {
        do { try project.setImage(image, slot: slot) } catch { onError(error.localizedDescription) }
        pending = nil
    }
}
