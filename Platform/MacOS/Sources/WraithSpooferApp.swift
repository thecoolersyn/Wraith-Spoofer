import SwiftUI

@main
enum WraithSpooferMain {
    @MainActor
    static func main() async {
        if CommandLine.arguments.contains("--selftest") {
            exit(SelfTest.run())
        }
        if CommandLine.arguments.contains("--flowtest") {
            exit(await FlowTest.run())
        }
        if CommandLine.arguments.contains("--accountstoretest") {
            exit(AccountStoreTest.run())
        }
        if let index = CommandLine.arguments.firstIndex(of: "--accounttest"), index + 1 < CommandLine.arguments.count {
            exit(await AccountTest.run(cookiePath: CommandLine.arguments[index + 1]))
        }
        if let index = CommandLine.arguments.firstIndex(of: "--launchaccount"), index + 1 < CommandLine.arguments.count {
            exit(await LaunchAccountTest.run(identifier: CommandLine.arguments[index + 1]))
        }
        if let index = CommandLine.arguments.firstIndex(of: "--snapshot"), index + 1 < CommandLine.arguments.count {
            let output = URL(fileURLWithPath: CommandLine.arguments[index + 1])
            let scenario = index + 2 < CommandLine.arguments.count ? CommandLine.arguments[index + 2] : "inactive"
            exit(Snapshot.render(to: output, scenario: scenario) ? 0 : 1)
        }
        WraithSpooferApp.main()
    }
}

@MainActor
struct WraithSpooferApp: App {
    @StateObject private var model = AppModel()

    var body: some Scene {
        WindowGroup {
            ContentView(model: model)
        }
        .windowStyle(.hiddenTitleBar)
        .windowResizability(.contentSize)
        .defaultSize(width: 880, height: 620)
        .commands {
            CommandGroup(replacing: .newItem) {}
            CommandGroup(after: .appInfo) {
                Button("Show Data Folder") { model.revealDataFolder() }
                Button("Show Backups") { model.revealBackupsFolder() }
            }
        }
    }
}
