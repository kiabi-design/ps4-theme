import SwiftUI

struct ProjectListView: View {
    @State private var projects: [URL] = []
    @State private var showCreate = false
    @State private var newName = ""
    @State private var errorText: String?

    var body: some View {
        NavigationStack {
            List {
                if projects.isEmpty {
                    Text("Проектов пока нет. Нажмите «+», чтобы создать тему.")
                        .foregroundStyle(.secondary)
                }
                ForEach(projects, id: \.self) { url in
                    NavigationLink(url.lastPathComponent) { ProjectView(url: url) }
                }
                .onDelete { idx in
                    for i in idx { try? FileManager.default.removeItem(at: projects[i]) }
                    reload()
                }
            }
            .navigationTitle("PS4 Theme Studio")
            .toolbar {
                Button { newName = ""; showCreate = true } label: { Image(systemName: "plus") }
            }
            .alert("Новая тема", isPresented: $showCreate) {
                TextField("Название", text: $newName)
                Button("Создать") { create() }
                Button("Отмена", role: .cancel) {}
            }
            .alert("Ошибка", isPresented: Binding(get: { errorText != nil }, set: { if !$0 { errorText = nil } })) {
                Button("OK", role: .cancel) {}
            } message: { Text(errorText ?? "") }
            .onAppear(perform: reload)
        }
    }

    private func reload() {
        Storage.ensure()
        let items = (try? FileManager.default.contentsOfDirectory(
            at: Storage.projectsDir, includingPropertiesForKeys: [.isDirectoryKey])) ?? []
        projects = items.filter { (try? $0.resourceValues(forKeys: [.isDirectoryKey]).isDirectory) == true }
            .sorted { $0.lastPathComponent.localizedCaseInsensitiveCompare($1.lastPathComponent) == .orderedAscending }
    }

    private func create() {
        do { _ = try ThemeProject.create(name: newName); reload() }
        catch { errorText = error.localizedDescription }
    }
}
