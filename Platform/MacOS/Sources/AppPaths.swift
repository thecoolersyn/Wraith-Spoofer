import Foundation

struct AppPaths {
    let root: URL

    var stateFile: URL { root.appendingPathComponent("state.json") }
    var accountsFile: URL { root.appendingPathComponent("accounts.json") }
    var cookieKeyFile: URL { root.appendingPathComponent("accounts.key") }
    var logFile: URL { root.appendingPathComponent("injection.log") }
    var sessionFile: URL { root.appendingPathComponent("session.json") }
    var launchErrorLog: URL { root.appendingPathComponent("launch-stderr.log") }
    var robloxEntitlementsFile: URL { root.appendingPathComponent("roblox-entitlements.plist") }
    var backupsDir: URL { root.appendingPathComponent("Backups", isDirectory: true) }
    var avatarsDir: URL { root.appendingPathComponent("Avatars", isDirectory: true) }

    init() {
        let home = FileManager.default.homeDirectoryForCurrentUser
        root = home.appendingPathComponent("Library/Application Support/Wraith Spoofer", isDirectory: true)
        ensureDirectories()
    }

    init(root: URL) {
        self.root = root
        ensureDirectories()
    }

    func ensureDirectories() {
        let fm = FileManager.default
        try? fm.createDirectory(at: root, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
        try? fm.createDirectory(at: backupsDir, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
        try? fm.createDirectory(at: avatarsDir, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
        try? fm.setAttributes([.posixPermissions: 0o700], ofItemAtPath: root.path)
        try? fm.setAttributes([.posixPermissions: 0o700], ofItemAtPath: backupsDir.path)
        try? fm.setAttributes([.posixPermissions: 0o700], ofItemAtPath: avatarsDir.path)
    }
}
