import SwiftUI

/// Button on the home screen, right under "VAG converters". Shows a green dot while connected.
struct PS4HomeButton: View {
    @EnvironmentObject var settings: ThemeSettings
    @EnvironmentObject var ps4: PS4Connection
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            HStack(spacing: 8) {
                Text(settings.tr("📡  Conectar con la PS4"))
                if ps4.isConnected {
                    Circle().fill(Color.green).frame(width: 8, height: 8)
                    Text(ps4.host).font(.system(size: 11, design: .monospaced)).foregroundStyle(settings.muted)
                }
            }
        }
        .buttonStyle(StudioButtonStyle(settings: settings))
    }
}

/// "Connect to PS4": network search, manual IP and the list of installed apps.
struct PS4ConnectView: View {
    @EnvironmentObject var settings: ThemeSettings
    @EnvironmentObject var ps4: PS4Connection
    @State private var ip = ""
    @Environment(\.dismiss) private var dismiss
    @FocusState private var ipFocused: Bool

    var body: some View {
        StudioPage {
            Text(settings.tr("Conexión con la PS4")).font(.system(size: 22, weight: .heavy)).foregroundStyle(settings.text)
            Text(settings.tr("Conecta la PS4 para ver tus apps instaladas en la vista previa y enviar el tema directamente a la consola. Sin conexión, la app funciona como siempre."))
                .font(.system(size: 12)).foregroundStyle(settings.muted)

            statusCard

            if ps4.isConnected {
                connectedSection
            } else {
                connectSection
            }

            InfoCard(title: "Qué necesita la PS4",
                     text: "El servidor FTP de GoldHEN debe estar activo (puerto 2121) y el iPhone debe estar en la misma red Wi-Fi. Para instalar el tema directamente hace falta además el instalador remoto de PKG (puerto 12800); si no está, el PKG se copia a /data/pkg/.")
        }
        .navigationTitle(settings.tr("PS4"))
        .navigationBarTitleDisplayMode(.inline)
        .onAppear { if ip.isEmpty { ip = ps4.lastHost } }
        .onChange(of: ps4.state) { state in
            if state == .connected { dismiss() }      // connected: back to the main menu
        }
    }

    // MARK: Status

    private var statusCard: some View {
        Card {
            HStack(spacing: 10) {
                Circle().fill(dotColor).frame(width: 10, height: 10)
                VStack(alignment: .leading, spacing: 2) {
                    Text(settings.tr(statusTitle)).font(.system(size: 15, weight: .bold)).foregroundStyle(settings.text)
                    if ps4.isConnected {
                        Text(ps4.host).font(.system(size: 12, design: .monospaced)).foregroundStyle(settings.muted)
                    } else if !ps4.statusText.isEmpty {
                        Text(settings.tr(ps4.statusText)).font(.system(size: 12)).foregroundStyle(settings.muted)
                    }
                }
                Spacer()
                if ps4.state == .connecting { ProgressView() }
            }
        }
    }

    private var dotColor: Color {
        switch ps4.state {
        case .connected: return .green
        case .connecting: return .orange
        case .disconnected: return settings.muted
        }
    }

    private var statusTitle: String {
        switch ps4.state {
        case .connected: return "PS4 conectada"
        case .connecting: return "Conectando…"
        case .disconnected: return "Sin conexión"
        }
    }

    // MARK: Not connected

    private var connectSection: some View {
        VStack(alignment: .leading, spacing: 12) {
            ActionButton(title: "Buscar PS4 en la red", primary: true, disabled: ps4.state == .connecting) {
                ipFocused = false
                Task { await ps4.searchAndConnect() }
            }

            SectionTitle("IP MANUAL")
            HStack(spacing: 10) {
                TextField("192.168.1.50", text: $ip)
                    .keyboardType(.numbersAndPunctuation)
                    .textInputAutocapitalization(.never)
                    .autocorrectionDisabled()
                    .focused($ipFocused)
                    .font(.system(size: 16, design: .monospaced))
                    .foregroundStyle(settings.text)
                    .padding(12)
                    .background(RoundedRectangle(cornerRadius: 12).fill(settings.card))
                    .overlay(RoundedRectangle(cornerRadius: 12).stroke(settings.stroke, lineWidth: 1))
                    .submitLabel(.go)
                    .onSubmit { connectManually() }
                Button { connectManually() } label: {
                    Image(systemName: "arrow.right.circle.fill")
                        .font(.system(size: 36))
                        .foregroundStyle(settings.accent)
                }
                .disabled(ps4.state == .connecting || ip.trimmingCharacters(in: .whitespaces).isEmpty)
                .opacity(ps4.state == .connecting || ip.trimmingCharacters(in: .whitespaces).isEmpty ? 0.4 : 1)
                .accessibilityLabel(settings.tr("Conectar"))
            }
        }
    }

    private func connectManually() {
        ipFocused = false
        let value = ip
        Task { await ps4.connect(to: value) }
    }

    // MARK: Connected

    private var connectedSection: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text(settings.tr(ps4.installerAvailable
                             ? "Instalador remoto detectado: el tema se instalará directamente."
                             : "Instalador remoto no detectado: el PKG se copiará a /data/pkg/."))
                .font(.system(size: 11)).foregroundStyle(ps4.installerAvailable ? settings.accent : settings.muted)
            Text(settings.tr("Las apps de la PS4 están dentro de cada tema, en el apartado «APPS DE LA PS4»."))
                .font(.system(size: 11)).foregroundStyle(settings.muted)
            ActionButton(title: "Desconectar", destructive: true) {
                Task { await ps4.disconnect() }
            }
        }
    }
}

/// Installed games of the connected PS4 and their icons. Shown inside the theme editor.
struct PS4AppsPanel: View {
    @EnvironmentObject var settings: ThemeSettings
    @EnvironmentObject var ps4: PS4Connection
    @State private var chosen: PS4App?          // app tapped in the grid
    @State private var confirmAll = false

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            ActionButton(title: "Actualizar lista", disabled: ps4.loadingApps || ps4.shaping) {
                Task { await ps4.loadApps(force: true) }
            }

            iconSection

            SectionTitle("APLICACIONES INSTALADAS")
            if ps4.loadingApps {
                HStack(spacing: 8) {
                    ProgressView()
                    Text(settings.tr("Cargando aplicaciones…")).font(.system(size: 12)).foregroundStyle(settings.muted)
                }
            }
            if !ps4.apps.isEmpty {
                Text("\(ps4.apps.count)").font(.system(size: 12)).foregroundStyle(settings.muted)
                LazyVGrid(columns: [GridItem(.adaptive(minimum: 84), spacing: 12, alignment: .top)], spacing: 14) {
                    ForEach(ps4.apps) { app in
                        Button { chosen = app } label: { appCell(app) }
                            .buttonStyle(.plain)
                            .disabled(ps4.shaping)
                    }
                }
                .confirmationDialog(chosen?.title ?? "", isPresented: Binding(get: { chosen != nil }, set: { if !$0 { chosen = nil } }),
                                    titleVisibility: .visible, presenting: chosen) { app in
                    Button(settings.tr("Redondear este icono")) {
                        Task { await ps4.changeIcons(ids: [app.titleId], restore: false) }
                    }
                    Button(settings.tr("Restaurar este icono")) {
                        Task { await ps4.changeIcons(ids: [app.titleId], restore: true) }
                    }
                }
                Text(settings.tr("Estas apps aparecen en la vista previa del editor de temas. Su icono no cambia con el tema; solo se les aplican los mismos bordes."))
                    .font(.system(size: 10)).foregroundStyle(settings.muted)
            } else if !ps4.loadingApps {
                Text(settings.tr("No se encontraron aplicaciones."))
                    .font(.system(size: 12)).foregroundStyle(settings.muted)
            }
            if ps4.apps.isEmpty && !ps4.appsInfo.isEmpty {
                Text(ps4.appsInfo).font(.system(size: 10, design: .monospaced)).foregroundStyle(settings.muted)
                    .textSelection(.enabled)
            }
        }
    }

    // MARK: Icons on the console

    private var iconSection: some View {
        VStack(alignment: .leading, spacing: 10) {
            SectionTitle("ICONOS EN LA PS4")
            Text(settings.tr("Redondea los iconos de los juegos en la propia consola. Los originales se guardan en la PS4. Prueba primero con un juego (tócalo en la lista) y reinicia la PS4."))
                .font(.system(size: 11)).foregroundStyle(settings.muted)
            ActionButton(title: "Redondear todos los iconos", primary: true,
                         disabled: ps4.shaping || ps4.loadingApps || ps4.apps.isEmpty) { confirmAll = true }
            ActionButton(title: "Restaurar iconos originales",
                         disabled: ps4.shaping || ps4.loadingApps || ps4.apps.isEmpty) {
                let ids = ps4.apps.map { $0.titleId }
                Task { await ps4.changeIcons(ids: ids, restore: true) }
            }
            if ps4.shaping {
                HStack(spacing: 8) {
                    ProgressView()
                    Text(settings.tr("Cambiando iconos… no cierres la app.")).font(.system(size: 12)).foregroundStyle(settings.muted)
                }
            }
            if !ps4.shapeStatus.isEmpty {
                Text(ps4.shapeStatus).font(.system(size: 11, design: .monospaced)).foregroundStyle(settings.text)
                    .textSelection(.enabled)
                if !ps4.shaping {
                    Text(settings.tr("Reinicia la PS4 para ver los cambios.")).font(.system(size: 11)).foregroundStyle(settings.accent)
                }
            }
        }
        .confirmationDialog(settings.tr("Redondear todos los iconos"), isPresented: $confirmAll, titleVisibility: .visible) {
            Button(settings.tr("Redondear todos los iconos")) {
                let ids = ps4.apps.map { $0.titleId }
                Task { await ps4.changeIcons(ids: ids, restore: false) }
            }
        }
    }

    private func appCell(_ app: PS4App) -> some View {
        VStack(spacing: 6) {
            Group {
                if let icon = app.icon {
                    Image(uiImage: icon).resizable().scaledToFill()
                } else {
                    Color.white.opacity(0.12)
                }
            }
            .frame(width: 72, height: 72)
            .clipShape(RoundedRectangle(cornerRadius: 72 * 0.15))
            .overlay(RoundedRectangle(cornerRadius: 72 * 0.15).stroke(settings.stroke, lineWidth: 1))
            Text(app.title).font(.system(size: 11)).foregroundStyle(settings.text)
                .lineLimit(2).multilineTextAlignment(.center)
        }
        .frame(maxWidth: .infinity)
    }
}
