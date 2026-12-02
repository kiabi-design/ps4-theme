import SwiftUI

/// Page background: palette color, optionally with the user's own image underneath a dimming layer.
struct StudioBackground: View {
    @EnvironmentObject var settings: ThemeSettings
    var body: some View {
        GeometryReader { geo in
            ZStack {
                settings.background
                if let img = settings.backgroundImage {
                    Image(uiImage: img).resizable().scaledToFill()
                        .frame(width: geo.size.width, height: geo.size.height).clipped()
                    settings.background.opacity(0.55)
                }
            }
        }
        .ignoresSafeArea()
    }
}

struct StudioPage<Content: View>: View {
    @EnvironmentObject var settings: ThemeSettings
    let content: Content
    init(@ViewBuilder content: () -> Content) { self.content = content() }
    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 12) { content }
                .padding(.horizontal, 16).padding(.vertical, 14)
                .frame(maxWidth: 640)
                .frame(maxWidth: .infinity)
        }
        .background(StudioBackground())
        .scrollDismissesKeyboard(.interactively)
        .toolbarBackground(settings.background, for: .navigationBar)
        .toolbarBackground(.visible, for: .navigationBar)
        .toolbarColorScheme(.dark, for: .navigationBar)
    }
}

struct Card<Content: View>: View {
    @EnvironmentObject var settings: ThemeSettings
    var padding: CGFloat = 16
    let content: Content
    init(padding: CGFloat = 16, @ViewBuilder content: () -> Content) { self.padding = padding; self.content = content() }
    var body: some View {
        content
            .padding(padding)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(RoundedRectangle(cornerRadius: 18, style: .continuous).fill(settings.card))
            .overlay(RoundedRectangle(cornerRadius: 18, style: .continuous).stroke(settings.stroke, lineWidth: 1))
    }
}

struct SectionTitle: View {
    @EnvironmentObject var settings: ThemeSettings
    let key: String
    init(_ key: String) { self.key = key }
    var body: some View {
        Text(settings.tr(key))
            .font(.system(size: 12, weight: .bold)).tracking(1.6)
            .foregroundStyle(settings.accent)
            .padding(.top, 14)
    }
}

struct InfoCard: View {
    @EnvironmentObject var settings: ThemeSettings
    let title: String
    let text: String
    var translateText = true
    var body: some View {
        Card {
            VStack(alignment: .leading, spacing: 6) {
                Text(settings.tr(title)).font(.system(size: 16, weight: .bold)).foregroundStyle(settings.text)
                Text(translateText ? settings.tr(text) : text).font(.system(size: 12)).foregroundStyle(settings.muted)
            }
        }
    }
}

struct StudioButtonStyle: ButtonStyle {
    let settings: ThemeSettings
    var primary = false
    var destructive = false
    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.system(size: 14, weight: .bold))
            .multilineTextAlignment(.center)
            .foregroundStyle(primary ? settings.background : (destructive ? Color.red : settings.text))
            .frame(maxWidth: .infinity, minHeight: 44)
            .padding(.horizontal, 12)
            .background(
                RoundedRectangle(cornerRadius: 14, style: .continuous)
                    .fill(primary ? settings.accent : settings.card))
            .overlay(RoundedRectangle(cornerRadius: 14, style: .continuous)
                .stroke(primary ? Color.clear : settings.stroke, lineWidth: 1))
            .opacity(configuration.isPressed ? 0.75 : 1)
    }
}

/// Button with a translated title.
struct ActionButton: View {
    @EnvironmentObject var settings: ThemeSettings
    let title: String
    var primary = false
    var destructive = false
    var disabled = false
    let action: () -> Void
    var body: some View {
        Button(action: action) { Text(settings.tr(title)) }
            .buttonStyle(StudioButtonStyle(settings: settings, primary: primary, destructive: destructive))
            .disabled(disabled)
            .opacity(disabled ? 0.5 : 1)
    }
}

/// Header of the home screen, following the selected palette.
struct StudioHero: View {
    @EnvironmentObject var settings: ThemeSettings
    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            Text(settings.tr("CREADOR MÓVIL · TEMAS ESTÁTICOS"))
                .font(.system(size: 11, weight: .bold)).tracking(1.4).foregroundStyle(settings.accent)
            Text(settings.tr("Tu menú PS4,\ntu estilo."))
                .font(.system(size: 30, weight: .heavy)).foregroundStyle(settings.text)
            Text(settings.tr("Diseña y prepara temas estáticos para tu PS4."))
                .font(.system(size: 13)).foregroundStyle(settings.muted)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding(20)
        .background(
            RoundedRectangle(cornerRadius: 22, style: .continuous)
                .fill(LinearGradient(colors: [settings.card.opacity(1), settings.background], startPoint: .topLeading, endPoint: .bottomTrailing)))
        .overlay(RoundedRectangle(cornerRadius: 22, style: .continuous).stroke(settings.stroke, lineWidth: 1))
    }
}
