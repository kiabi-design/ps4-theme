import SwiftUI

@main
struct PS4ThemeStudioApp: App {
    @StateObject private var settings = ThemeSettings()
    @StateObject private var library = ProjectLibrary()

    init() { Storage.ensure() }

    var body: some Scene {
        WindowGroup {
            RootView()
                .environmentObject(settings)
                .environmentObject(library)
                .environment(\.layoutDirection, settings.isRTL ? .rightToLeft : .leftToRight)
                .preferredColorScheme(.dark)
                .tint(settings.accent)
        }
    }
}
