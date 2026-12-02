import SwiftUI
import PhotosUI

/// Mirrors the Android "Configuración" page: language, color scheme, custom colors,
/// panel transparency, app background image and storage info.
struct SettingsView: View {
    @EnvironmentObject var settings: ThemeSettings
    @State private var bgItem: PhotosPickerItem?
    @State private var message: String?

    var body: some View {
        StudioPage {
            SectionTitle("APARIENCIA")
            languageCard
            InfoCard(title: "Tema visual actual",
                     text: settings.tr(settings.base.name) + ". " + settings.tr("Los cambios se guardan en el teléfono y no necesitan internet."),
                     translateText: false)
            paletteCard
            customColorsCard
            opacityCard

            SectionTitle("FONDO DE LA APLICACIÓN")
            InfoCard(title: settings.hasBackgroundImage ? "Imagen de fondo configurada" : "Sin imagen de fondo",
                     text: settings.hasBackgroundImage
                        ? "Puedes cambiarla o quitarla cuando quieras."
                        : "Puedes elegir una imagen de tu galería o almacenamiento. Se copiará localmente en Theme Studio Files/.app-settings/ y funcionará sin conexión.")
            PhotosPicker(selection: $bgItem, matching: .images) {
                Text(settings.tr("Elegir imagen de fondo"))
            }
            .buttonStyle(StudioButtonStyle(settings: settings, primary: true))
            if settings.hasBackgroundImage {
                ActionButton(title: "Quitar imagen de fondo") {
                    settings.clearBackgroundImage()
                    message = "Imagen de fondo eliminada."
                }
            }

            SectionTitle("ALMACENAMIENTO")
            InfoCard(title: "Carpeta principal", text: Storage.root.path, translateText: false)
            Text(settings.tr("Proyectos: Theme Files/ · GP4: GP4 Theme Files/ · PKG: PKG Themes/ · Audio: VAG Files/VAG Music Theme/ (KVAG) y VAG Files/VAG Navigation/ (VAGp). Los archivos anteriores se copian sin borrar el original."))
                .font(.system(size: 12)).foregroundStyle(settings.muted)
            Text(settings.tr("Los archivos también están en la app «Archivos» → En mi iPhone → PS4 Theme Studio."))
                .font(.system(size: 12)).foregroundStyle(settings.muted)
        }
        .navigationTitle(settings.tr("Configuración"))
        .navigationBarTitleDisplayMode(.inline)
        .onChange(of: bgItem) { item in
            guard let item else { return }
            Task {
                do {
                    guard let data = try await item.loadTransferable(type: Data.self),
                          let image = UIImage(data: data) else {
                        throw ThemeError.message("El archivo seleccionado no contiene una imagen válida.")
                    }
                    try settings.setBackgroundImage(image)
                    message = "Imagen de fondo guardada. La aplicación ya puede mostrarla sin conexión."
                } catch { message = error.localizedDescription }
                bgItem = nil
            }
        }
        .alert(settings.tr("Aviso"), isPresented: Binding(get: { message != nil }, set: { if !$0 { message = nil } })) {
            Button(settings.tr("Aceptar"), role: .cancel) {}
        } message: { Text(settings.tr(message ?? "")) }
    }

    // MARK: Cards
    private var languageCard: some View {
        Card {
            HStack {
                Text(settings.tr("Idioma de la aplicación")).foregroundStyle(settings.text)
                    .font(.system(size: 15, weight: .semibold))
                Spacer()
                Picker("", selection: $settings.language) {
                    ForEach(Catalog.supported) { Text($0.name).tag($0.code) }
                }
                .pickerStyle(.menu)
                .labelsHidden()
            }
        }
    }

    private var paletteCard: some View {
        Card {
            VStack(alignment: .leading, spacing: 12) {
                Text(settings.tr("Combinación de colores")).font(.system(size: 15, weight: .semibold))
                    .foregroundStyle(settings.text)
                ScrollView(.horizontal, showsIndicators: false) {
                    HStack(spacing: 10) {
                        ForEach(AppPalette.all) { p in
                            let selected = p.key == settings.paletteKey
                            Button { settings.selectPalette(p.key) } label: {
                                VStack(spacing: 6) {
                                    ZStack {
                                        Circle().fill(Color(argb: p.background)).frame(width: 46, height: 46)
                                        Circle().fill(Color(argb: p.accent)).frame(width: 22, height: 22)
                                    }
                                    .overlay(Circle().stroke(selected ? Color(argb: p.accent) : settings.stroke, lineWidth: selected ? 3 : 1))
                                    Text(settings.tr(p.name)).font(.system(size: 11, weight: selected ? .bold : .regular))
                                        .foregroundStyle(selected ? settings.text : settings.muted)
                                }
                                .padding(.vertical, 2)
                            }
                            .buttonStyle(.plain)
                        }
                    }
                }
            }
        }
    }

    private var customColorsCard: some View {
        Card {
            VStack(alignment: .leading, spacing: 12) {
                ColorPicker(settings.tr("Color principal personalizado"), selection: Binding(
                    get: { settings.accent },
                    set: { settings.customAccent = $0.rgbHex }), supportsOpacity: false)
                ColorPicker(settings.tr("Color de fondo personalizado"), selection: Binding(
                    get: { settings.background },
                    set: { settings.customBackground = $0.rgbHex }), supportsOpacity: false)
                if settings.customAccent != nil || settings.customBackground != nil {
                    Button(settings.tr("Restablecer")) {
                        settings.customAccent = nil
                        settings.customBackground = nil
                    }
                    .font(.system(size: 13, weight: .bold))
                    .foregroundStyle(settings.accent)
                }
            }
            .font(.system(size: 15, weight: .semibold))
            .foregroundStyle(settings.text)
        }
    }

    private var opacityCard: some View {
        Card {
            VStack(alignment: .leading, spacing: 10) {
                Text(settings.tr("Opacidad de los cuadros") + ": \(settings.cardOpacity)%")
                    .font(.system(size: 15, weight: .semibold)).foregroundStyle(settings.text)
                Slider(value: Binding(get: { Double(settings.cardOpacity) },
                                      set: { settings.cardOpacity = Int($0.rounded()) }),
                       in: 45...100, step: 1)
                Text(settings.tr("100% = cuadros opacos · 45% = máxima transparencia permitida"))
                    .font(.system(size: 11)).foregroundStyle(settings.muted)
                Text(settings.tr("Ajusta cuánto se transparentan tarjetas y paneles para dejar ver más el fondo que elegiste."))
                    .font(.system(size: 11)).foregroundStyle(settings.muted)
            }
        }
    }
}
