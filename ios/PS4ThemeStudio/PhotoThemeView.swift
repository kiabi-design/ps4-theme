import SwiftUI
import PhotosUI

/// "Tema desde una foto": pick photo -> crop 16:9 -> name -> a complete project
/// (both wallpapers, matching icons, smart colors, PARAM.SFO) ready to preview and build.
enum PhotoTheme {
    static func create(name: String, wallpaper: UIImage, style: IconStyle, autoColors: Bool) throws -> URL {
        let p = try ThemeProject.create(name: name)
        do {
            for slot in ThemeSlot.backgrounds { try p.setImage(wallpaper, slot: slot) }
            try IconGenerator.generate(for: p, scope: .all, style: style, overwrite: true)
            if autoColors { try ColorSmarts.apply(ColorSmarts.suggest(for: wallpaper), to: p) }
            try p.saveManifest()
            try p.regenerateParamSfo().throwIfFailed()
            return p.url
        } catch {
            try? FileManager.default.removeItem(at: p.url)
            throw error
        }
    }
}

struct PhotoThemeView: View {
    @EnvironmentObject var settings: ThemeSettings
    @EnvironmentObject var library: ProjectLibrary
    @Environment(\.dismiss) private var dismiss
    let onCreated: (URL) -> Void

    enum Step { case pick, crop, details }
    @State private var step: Step = .pick
    @State private var item: PhotosPickerItem?
    @State private var photo: UIImage?
    @State private var cropped: UIImage?
    @State private var name = ""
    @State private var style: IconStyle = .glass
    @State private var autoColors = true
    @State private var busy = false
    @State private var errorText: String?

    var body: some View {
        NavigationStack {
            Group {
                switch step {
                case .pick: pickStep
                case .crop:
                    if let photo {
                        CropEditor(image: photo, aspect: 16.0 / 9.0, outW: 1920, outH: 1080,
                                   onDone: { cropped = $0; step = .details },
                                   onCancel: { step = .pick })
                    }
                case .details: detailsStep
                }
            }
            .navigationTitle(settings.tr("Tema desde una foto"))
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .navigationBarLeading) { Button(settings.tr("Cerrar")) { dismiss() } }
            }
            .toolbarBackground(settings.background, for: .navigationBar)
            .toolbarBackground(.visible, for: .navigationBar)
            .toolbarColorScheme(.dark, for: .navigationBar)
        }
        .alert(settings.tr("Aviso"), isPresented: Binding(get: { errorText != nil }, set: { if !$0 { errorText = nil } })) {
            Button(settings.tr("Aceptar"), role: .cancel) {}
        } message: { Text(settings.tr(errorText ?? "")) }
        .onChange(of: item) { newItem in
            guard let newItem else { return }
            Task {
                do {
                    guard let data = try await newItem.loadTransferable(type: Data.self), let img = UIImage(data: data) else {
                        throw ThemeError.message("El archivo seleccionado no contiene una imagen válida.")
                    }
                    photo = CropMath.prepared(img)
                    step = .crop
                } catch { errorText = error.localizedDescription }
                item = nil
            }
        }
    }

    private var pickStep: some View {
        StudioPage {
            InfoCard(title: "Crea un tema completo con una sola foto",
                     text: "Elige una imagen, recórtala en 16:9 y la aplicación generará los dos fondos, todos los iconos con los colores de la foto, los colores del tema y el PARAM.SFO.")
            PhotosPicker(selection: $item, matching: .images) { Text(settings.tr("Elegir foto")) }
                .buttonStyle(StudioButtonStyle(settings: settings, primary: true))
        }
    }

    private var detailsStep: some View {
        StudioPage {
            if let cropped {
                Image(uiImage: cropped).resizable().scaledToFit()
                    .clipShape(RoundedRectangle(cornerRadius: 12))
                    .overlay(RoundedRectangle(cornerRadius: 12).stroke(settings.stroke, lineWidth: 1))
            }
            Card {
                VStack(alignment: .leading, spacing: 12) {
                    Text(settings.tr("Nombre del tema")).font(.system(size: 11, weight: .semibold)).foregroundStyle(settings.muted)
                    TextField("", text: $name)
                        .textInputAutocapitalization(.words).autocorrectionDisabled()
                        .foregroundStyle(settings.text).padding(10)
                        .background(RoundedRectangle(cornerRadius: 10).fill(settings.background.opacity(0.6)))
                        .overlay(RoundedRectangle(cornerRadius: 10).stroke(settings.stroke, lineWidth: 1))
                    Picker("", selection: $style) {
                        ForEach(IconStyle.allCases) { Text(settings.tr($0.title)).tag($0) }
                    }
                    .pickerStyle(.segmented)
                    Toggle(settings.tr("Colores automáticos desde el fondo"), isOn: $autoColors)
                        .font(.system(size: 14, weight: .semibold)).foregroundStyle(settings.text)
                }
            }
            HStack(spacing: 10) {
                ActionButton(title: "Recortar de nuevo") { step = .crop }
                ActionButton(title: "Crear tema", primary: true, disabled: busy || name.trimmingCharacters(in: .whitespaces).isEmpty) { create() }
            }
            if busy { HStack { ProgressView(); Text(settings.tr("No cierres la aplicación.")).font(.system(size: 12)).foregroundStyle(settings.muted) } }
        }
    }

    private func create() {
        guard let wallpaper = cropped else { return }
        busy = true
        let nm = name, st = style, ac = autoColors
        Task.detached(priority: .userInitiated) {
            do {
                let url = try PhotoTheme.create(name: nm, wallpaper: wallpaper, style: st, autoColors: ac)
                await MainActor.run { busy = false; library.reload(); dismiss(); onCreated(url) }
            } catch {
                await MainActor.run { busy = false; errorText = error.localizedDescription }
            }
        }
    }
}
