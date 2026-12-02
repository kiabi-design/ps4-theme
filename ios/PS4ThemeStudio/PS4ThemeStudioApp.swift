import SwiftUI

@main
struct PS4ThemeStudioApp: App {
    init() { Storage.ensure() }
    var body: some Scene {
        WindowGroup { ProjectListView() }
    }
}
