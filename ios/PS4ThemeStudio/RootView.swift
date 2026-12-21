import SwiftUI
import UniformTypeIdentifiers

enum Route: Hashable {
    case project(URL)
    case settings
    case vag
    case ps4
}

/// Root navigation: Home -> project editor / settings / VAG converters (same pages as the Android app).
struct RootView: View {
    @EnvironmentObject var settings: ThemeSettings
    @EnvironmentObject var library: ProjectLibrary
    @State private var path: [Route] = []
    @State private var showCreate = false
    @State private var showImport = false
    @State private var showPhoto = false
    @State private var importing = false
    @State private var newName = ""
    @State private var errorText: String?

    var body: some View {
        NavigationStack(path: $path) {
            HomeView(path: $path, showCreate: $showCreate, showImport: $showImport, showPhoto: $showPhoto)
                .navigationDestination(for: Route.self) { route in
                    switch route {
                    case .project(let url): ProjectView(url: url).studioMenu(path: $path, showCreate: $showCreate, showImport: $showImport, showPhoto: $showPhoto)
                    case .settings: SettingsView().studioMenu(path: $path, showCreate: $showCreate, showImport: $showImport, showPhoto: $showPhoto)
                    case .vag: VagConvertersView().studioMenu(path: $path, showCreate: $showCreate, showImport: $showImport, showPhoto: $showPhoto)
                    case .ps4: PS4ConnectView().studioMenu(path: $path, showCreate: $showCreate, showImport: $showImport, showPhoto: $showPhoto)
                    }
                }
        }
        .alert(settings.tr("Crear tema nuevo"), isPresented: $showCreate) {
            TextField(settings.tr("Nombre del tema"), text: $newName)
            Button(settings.tr("Crear")) { create() }
            Button(settings.tr("Cancelar"), role: .cancel) {}
        } message: {
            Text(settings.tr("La aplicación creará una carpeta con este nombre dentro de Theme Studio Files/theme files/."))
        }
        .alert(settings.tr("Aviso"), isPresented: Binding(get: { errorText != nil }, set: { if !$0 { errorText = nil } })) {
            Button(settings.tr("Aceptar"), role: .cancel) {}
        } message: { Text(settings.tr(errorText ?? "")) }
        .onChange(of: showCreate) { shown in if shown { newName = "" } }
        .fileImporter(isPresented: $showImport, allowedContentTypes: [.item]) { importPkg($0) }
        .sheet(isPresented: $showPhoto) {
            PhotoThemeView { url in path = [.project(url)] }
                .environmentObject(settings)
                .environmentObject(library)
        }
        .overlay {
            if importing {
                ZStack {
                    Color.black.opacity(0.55).ignoresSafeArea()
                    VStack(spacing: 12) {
                        ProgressView().tint(settings.accent)
                        Text(settings.tr("Importando PKG…")).foregroundStyle(settings.text).font(.system(size: 14, weight: .semibold))
                        Text(settings.tr("No cierres la aplicación.")).foregroundStyle(settings.muted).font(.system(size: 12))
                    }
                    .padding(24)
                    .background(RoundedRectangle(cornerRadius: 18).fill(settings.card))
                }
            }
        }
    }

    private func importPkg(_ result: Result<URL, Error>) {
        switch result {
        case .failure(let e): errorText = e.localizedDescription
        case .success(let url):
            importing = true
            Task.detached(priority: .userInitiated) {
                let scoped = url.startAccessingSecurityScopedResource()
                defer { if scoped { url.stopAccessingSecurityScopedResource() } }
                do {
                    let r = try ThemeProject.importPkg(from: url)
                    await MainActor.run {
                        importing = false
                        library.reload()
                        path = [.project(r.url)]
                        errorText = "PKG importado correctamente."
                    }
                } catch {
                    await MainActor.run { importing = false; errorText = error.localizedDescription }
                }
            }
        }
    }

    private func create() {
        do {
            let url = try library.create(name: newName)
            path = [.project(url)]
        } catch { errorText = error.localizedDescription }
    }
}

/// The "☰ Menú" popup of the Android app.
struct StudioMenuModifier: ViewModifier {
    @EnvironmentObject var settings: ThemeSettings
    @Binding var path: [Route]
    @Binding var showCreate: Bool
    @Binding var showImport: Bool
    @Binding var showPhoto: Bool

    func body(content: Content) -> some View {
        content.toolbar {
            ToolbarItem(placement: .navigationBarTrailing) {
                Menu {
                    Button { path = [] } label: { Text(settings.tr("⌂  Mis temas")) }
                    Button { path = []; showCreate = true } label: { Text(settings.tr("＋  Crear tema")) }
                    Button { path = []; showPhoto = true } label: { Text(settings.tr("✨  Tema desde una foto")) }
                    Button { path = []; showImport = true } label: { Text(settings.tr("⤓  Importar PKG")) }
                    Button { path = [.vag] } label: { Text(settings.tr("♫  Convertidores VAG")) }
                    Button { path = [.ps4] } label: { Text(settings.tr("📡  Conectar con la PS4")) }
                    Button { path = [.settings] } label: { Text(settings.tr("⚙  Configuración")) }
                } label: {
                    Text(settings.tr("☰ Menú")).font(.system(size: 14, weight: .bold))
                }
            }
        }
    }
}

extension View {
    func studioMenu(path: Binding<[Route]>, showCreate: Binding<Bool>, showImport: Binding<Bool>, showPhoto: Binding<Bool>) -> some View {
        modifier(StudioMenuModifier(path: path, showCreate: showCreate, showImport: showImport, showPhoto: showPhoto))
    }
}

struct HomeView: View {
    @EnvironmentObject var settings: ThemeSettings
    @EnvironmentObject var library: ProjectLibrary
    @Binding var path: [Route]
    @Binding var showCreate: Bool
    @Binding var showImport: Bool
    @Binding var showPhoto: Bool
    @State private var renameTarget: ProjectLibrary.Entry?
    @State private var renameText = ""
    @State private var deleteTarget: ProjectLibrary.Entry?
    @State private var errorText: String?

    var body: some View {
        StudioPage {
            StudioHero()

            if library.entries.isEmpty {
                SectionTitle("COMIENZA AQUÍ")
                ActionButton(title: "✨  Tema desde una foto", primary: true) { showPhoto = true }
                ActionButton(title: "＋  Crear tema") { showCreate = true }
                ActionButton(title: "⤓  Importar PKG") { showImport = true }
                ActionButton(title: "♫  Convertidores VAG") { path.append(.vag) }
                PS4HomeButton { path.append(.ps4) }
                ActionButton(title: "↻  Recargar temas") { library.reload() }
                InfoCard(title: "Tu galería está vacía",
                         text: "Crea tu primer tema estático o prepara archivos de audio para tus temas.")
            } else {
                ActionButton(title: "✨  Tema desde una foto", primary: true) { showPhoto = true }
                HStack(spacing: 10) {
                    ActionButton(title: "＋ Crear tema") { showCreate = true }
                    ActionButton(title: "⤓ Importar PKG") { showImport = true }
                }
                ActionButton(title: "♫  Convertidores VAG") { path.append(.vag) }
                PS4HomeButton { path.append(.ps4) }
                SectionTitle("MIS TEMAS")
                Text("\(library.entries.count) " + settings.tr(library.entries.count == 1 ? "tema guardado" : "temas guardados"))
                    .font(.system(size: 12)).foregroundStyle(settings.muted)
                ActionButton(title: "↻  Recargar temas") { library.reload() }
                ForEach(library.entries) { entry in
                    projectCard(entry)
                }
            }

            InfoCard(title: "Biblioteca local", text: Storage.projectsDir.path, translateText: false)
                .padding(.top, 8)
            Text(settings.tr("Almacenamiento listo") + " · " + settings.tr(settings.base.name))
                .font(.system(size: 11)).foregroundStyle(settings.accent)
        }
        .navigationTitle("PS4 Theme Studio")
        .navigationBarTitleDisplayMode(.inline)
        .studioMenu(path: $path, showCreate: $showCreate, showImport: $showImport, showPhoto: $showPhoto)
        .onAppear { library.reload() }
        .alert(settings.tr("Cambiar nombre del tema"), isPresented: Binding(get: { renameTarget != nil }, set: { if !$0 { renameTarget = nil } })) {
            TextField(settings.tr("Nombre del tema"), text: $renameText)
            Button(settings.tr("Guardar")) {
                if let t = renameTarget {
                    do { try library.rename(t.url, to: renameText) } catch { errorText = error.localizedDescription }
                }
            }
            Button(settings.tr("Cancelar"), role: .cancel) {}
        }
        .alert(settings.tr("Eliminar tema"), isPresented: Binding(get: { deleteTarget != nil }, set: { if !$0 { deleteTarget = nil } })) {
            Button(settings.tr("Eliminar"), role: .destructive) {
                if let t = deleteTarget {
                    do { try library.delete(t.url) } catch { errorText = "No se pudo eliminar el tema completo." }
                }
            }
            Button(settings.tr("Cancelar"), role: .cancel) {}
        } message: { Text(deleteTarget?.name ?? "") }
        .alert(settings.tr("Aviso"), isPresented: Binding(get: { errorText != nil }, set: { if !$0 { errorText = nil } })) {
            Button(settings.tr("Aceptar"), role: .cancel) {}
        } message: { Text(settings.tr(errorText ?? "")) }
    }

    private func projectCard(_ entry: ProjectLibrary.Entry) -> some View {
        Button { path.append(.project(entry.url)) } label: {
            Card {
                HStack(spacing: 12) {
                    Image(systemName: "paintpalette.fill").font(.system(size: 22)).foregroundStyle(settings.accent)
                    VStack(alignment: .leading, spacing: 3) {
                        Text(entry.name).font(.system(size: 16, weight: .bold)).foregroundStyle(settings.text)
                        Text(entry.updated.isEmpty ? settings.tr("Abrir tema") : String(entry.updated.prefix(10)))
                            .font(.system(size: 11)).foregroundStyle(settings.muted)
                    }
                    Spacer()
                    Image(systemName: settings.isRTL ? "chevron.left" : "chevron.right").foregroundStyle(settings.muted)
                }
            }
        }
        .buttonStyle(.plain)
        .contextMenu {
            Button { renameText = entry.name; renameTarget = entry } label: { Text(settings.tr("Cambiar nombre del tema")) }
            Button(role: .destructive) { deleteTarget = entry } label: { Text(settings.tr("Eliminar tema")) }
        }
    }
}
