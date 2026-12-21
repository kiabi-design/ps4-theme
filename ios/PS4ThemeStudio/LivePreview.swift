import SwiftUI

/// In-app live approximation of the PS4 menu: wallpapers, icons, focus/text colors and dimmers.
/// Re-reads the project whenever `project.revision` changes, so every edit shows up immediately.
struct LivePreview: View {
    @EnvironmentObject var settings: ThemeSettings
    @EnvironmentObject var ps4: PS4Connection
    @ObservedObject var project: ThemeProject
    var compact = false

    @State private var tab = 0
    @State private var focus = 0
    @State private var assets = Assets()
    @State private var colors = Colors()

    /// One tile of the content row: a themed system icon or an app installed on the connected PS4.
    private enum Tile {
        case system(ThemeSlot)
        case app(PS4App)

        var id: String {
            switch self {
            case .system(let s): return "s_" + s.key
            case .app(let a): return "a_" + a.titleId
            }
        }
    }

    /// Installed PS4 apps first (like the real home screen), then the system tiles that the theme changes.
    private var tiles: [Tile] {
        var t: [Tile] = []
        if ps4.isConnected && ps4.showInPreview { t += ps4.apps.map { Tile.app($0) } }
        t += ThemeSlot.contentIcons.map { Tile.system($0) }
        return t
    }

    struct Assets {
        var home: UIImage?
        var functions: UIImage?
        var functionIcons: [String: UIImage] = [:]
        var contentIcons: [String: UIImage] = [:]
    }

    struct Colors {
        var font = Color.white
        var shadow = Color.black.opacity(0.6)
        var focus = Color(red: 0.12, green: 0.61, blue: 1.0)
        var homeDim = Color.clear
        var functionDim = Color.clear
        var titleDim = Color.clear
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            Picker("", selection: $tab) {
                Text(settings.tr("Pantalla principal")).tag(0)
                Text(settings.tr("Pantalla de funciones")).tag(1)
            }
            .pickerStyle(.segmented)

            if ps4.isConnected && !ps4.apps.isEmpty && !compact {
                Toggle(settings.tr("Mostrar las apps de la PS4"), isOn: $ps4.showInPreview)
                    .font(.system(size: 12, weight: .semibold)).foregroundStyle(settings.text)
            }

            Color.clear
                .aspectRatio(16.0 / 9.0, contentMode: .fit)
                .overlay(
                    GeometryReader { geo in
                        stage(u: geo.size.width / 100)
                            .frame(width: geo.size.width, height: geo.size.height, alignment: .topLeading)
                            .clipShape(RoundedRectangle(cornerRadius: 10))
                            .overlay(RoundedRectangle(cornerRadius: 10).stroke(settings.stroke, lineWidth: 1))
                    }
                )
            if !compact {
                Text(settings.tr("Vista previa aproximada: no emula el firmware de PS4."))
                    .font(.system(size: 10)).foregroundStyle(settings.muted)
            }
        }
        .onAppear(perform: reload)
        .onChange(of: project.revision) { _ in reload() }
        .onChange(of: ps4.apps.count) { _ in focus = 0 }
        .onChange(of: ps4.isConnected) { _ in focus = 0 }
        .onChange(of: ps4.showInPreview) { _ in focus = 0 }
    }

    // MARK: Stage
    @ViewBuilder
    private func stage(u: CGFloat) -> some View {
        if tab == 0 { home(u) } else { functions(u) }
    }

    private func wallpaperView(_ image: UIImage?, fallback: [Color]) -> some View {
        ZStack {
            LinearGradient(colors: fallback, startPoint: .topLeading, endPoint: .bottomTrailing)
            if let image { Image(uiImage: image).resizable().scaledToFill() }
        }
        .clipped()
    }

    private func home(_ u: CGFloat) -> some View {
        let list = tiles
        let current = list[min(focus, list.count - 1)]
        let name: String
        switch current {
        case .system(let slot): name = settings.tr(slot.title)
        case .app(let app): name = app.title
        }
        return ZStack(alignment: .topLeading) {
            wallpaperView(assets.home, fallback: [Color(argb: 0xFF10162B), Color(argb: 0xFF05060C)])
            Rectangle().fill(colors.homeDim).frame(height: 56.25 * u * 0.46)

            Text("12:34").font(.system(size: 1.9 * u, weight: .semibold)).foregroundColor(colors.font)
                .shadow(color: colors.shadow, radius: 0.4 * u, x: 0, y: 0.1 * u)
                .frame(maxWidth: .infinity, alignment: .trailing)
                .padding(.trailing, 3 * u).padding(.top, 2.2 * u)

            HStack(spacing: 1.6 * u) {
                ForEach(ThemeSlot.functionIcons) { slot in
                    iconView(assets.functionIcons[slot.key], size: 3.8 * u, radius: 0.8 * u, fit: true)
                }
            }
            .padding(.leading, 4 * u).padding(.top, 2.2 * u)

            ScrollViewReader { proxy in
                ScrollView(.horizontal, showsIndicators: false) {
                    HStack(alignment: .bottom, spacing: 1.1 * u) {
                        ForEach(Array(list.enumerated()), id: \.element.id) { i, tile in
                            let focused = i == focus
                            tileIcon(tile, size: focused ? 11.8 * u : 8.6 * u, u: u)
                                .overlay(
                                    RoundedRectangle(cornerRadius: 1.3 * u)
                                        .stroke(focused ? colors.focus : .clear, lineWidth: 0.35 * u))
                                .shadow(color: focused ? colors.focus.opacity(0.9) : .clear, radius: 2.4 * u)
                                .opacity(focused ? 1 : 0.92)
                                .id(tile.id)
                                .onTapGesture { withAnimation(.easeOut(duration: 0.12)) { focus = i } }
                        }
                    }
                    .padding(.horizontal, 4 * u).padding(.vertical, 3 * u)
                }
                .onChange(of: focus) { f in
                    guard f < list.count else { return }
                    withAnimation(.easeOut(duration: 0.2)) { proxy.scrollTo(list[f].id, anchor: .center) }
                }
            }
            .frame(height: 17.8 * u)
            .padding(.top, 14 * u)

            ZStack(alignment: .leading) {
                Rectangle().fill(colors.titleDim)
                Text(name).font(.system(size: 2.6 * u, weight: .bold)).foregroundColor(colors.font)
                    .shadow(color: colors.shadow, radius: 0.5 * u, x: 0, y: 0.15 * u)
                    .padding(.leading, 4 * u)
            }
            .frame(height: 4.6 * u).padding(.top, 31 * u)
        }
    }

    private func functions(_ u: CGFloat) -> some View {
        ZStack(alignment: .topLeading) {
            wallpaperView(assets.functions, fallback: [Color(argb: 0xFF1B1030), Color(argb: 0xFF05060C)])
            Rectangle().fill(colors.functionDim)
            LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 2 * u), count: 5), spacing: 2.2 * u) {
                ForEach(ThemeSlot.functionIcons) { slot in
                    VStack(spacing: 0.6 * u) {
                        iconView(assets.functionIcons[slot.key], size: 7 * u, radius: 1.2 * u, fit: true)
                        Text(settings.tr(slot.title)).font(.system(size: 1.4 * u)).foregroundColor(colors.font)
                            .shadow(color: colors.shadow, radius: 0.4 * u).lineLimit(1).minimumScaleFactor(0.6)
                    }
                }
            }
            .padding(.horizontal, 8 * u).padding(.top, 5 * u)
        }
    }

    /// Installed apps get exactly the same rounded corners as the themed system icons.
    @ViewBuilder
    private func tileIcon(_ tile: Tile, size: CGFloat, u: CGFloat) -> some View {
        switch tile {
        case .system(let slot): iconView(assets.contentIcons[slot.key], size: size, radius: 1.3 * u, fit: false)
        case .app(let app): iconView(app.icon, size: size, radius: 1.3 * u, fit: false)
        }
    }

    @ViewBuilder
    private func iconView(_ image: UIImage?, size: CGFloat, radius: CGFloat, fit: Bool) -> some View {
        if let image {
            if fit {
                Image(uiImage: image).resizable().scaledToFit().frame(width: size, height: size)
            } else {
                Image(uiImage: image).resizable().scaledToFill().frame(width: size, height: size)
                    .clipShape(RoundedRectangle(cornerRadius: radius))
            }
        } else {
            RoundedRectangle(cornerRadius: radius).fill(Color.white.opacity(0.12))
                .overlay(RoundedRectangle(cornerRadius: radius)
                    .stroke(Color.white.opacity(0.4), style: StrokeStyle(lineWidth: 1, dash: [3, 3])))
                .frame(width: size, height: size)
        }
    }

    // MARK: Loading
    private func reload() {
        var a = Assets()
        let homeRel = project.exists("texture/background/homescreen.png") ? "texture/background/homescreen.png" : "texture/background/background_home.png"
        a.home = ImageRender.thumbnail(project.file(homeRel), maxPixel: 960)
        a.functions = ImageRender.thumbnail(project.file("texture/background/functionscreen.png"), maxPixel: 960)
        for slot in ThemeSlot.functionIcons { a.functionIcons[slot.key] = ImageRender.thumbnail(project.file(slot.primaryPath), maxPixel: 128) }
        for slot in ThemeSlot.contentIcons { a.contentIcons[slot.key] = ImageRender.thumbnail(project.file(slot.primaryPath), maxPixel: 256) }
        assets = a

        func color(_ tag: String, _ def: String) -> Color { Color(argbHex: project.readTag(tag, fallback: def)) ?? .clear }
        colors = Colors(font: color("fontcolor", "#FFFFFFFF"), shadow: color("fontshadowcolor", "#00000000"),
                        focus: color("focuscolor", "#FF1E9BFF"), homeDim: color("homescreen-dimmer", "#00000000"),
                        functionDim: color("functionscreen-dimmer", "#00000000"), titleDim: color("titlename-dimmer", "#00000000"))
    }
}
