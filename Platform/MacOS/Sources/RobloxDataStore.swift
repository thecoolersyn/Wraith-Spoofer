import Foundation

struct BackupResult {
    let name: String
    let movedCount: Int
    let warnings: [String]
}

struct RestoreResult {
    let restoredCount: Int
    let displacedName: String?
    let warnings: [String]
}

enum RobloxDataStoreError: LocalizedError {
    case backupMissing(String)
    case cannotCreateBackup

    var errorDescription: String? {
        switch self {
        case .backupMissing(let name): return "The backup “\(name)” could not be found."
        case .cannotCreateBackup: return "Couldn't create a backup folder in Application Support."
        }
    }
}

/// Moves Roblox's local identity data (preferences with DeviceIdV2, cookies,
/// local storage, caches, logs) to a backup folder and can put it back later.
final class RobloxDataStore {
    static let relativePaths: [String] = [
        "Library/Roblox",
        "Library/Preferences/com.roblox.RobloxPlayer.plist",
        "Library/Preferences/com.roblox.RobloxPlayerChannel.plist",
        "Library/Caches/com.roblox.RobloxPlayer",
        "Library/HTTPStorages/com.roblox.RobloxPlayer",
        "Library/HTTPStorages/com.roblox.RobloxPlayer.binarycookies",
        "Library/WebKit/com.roblox.RobloxPlayer",
        "Library/Logs/Roblox",
        "Library/Saved Application State/com.roblox.RobloxPlayer.savedState",
        "Library/Application Support/Roblox",
        "Library/Cookies/com.roblox.RobloxPlayer.binarycookies"
    ]

    static let preferenceDomains: [(path: String, domain: String)] = [
        ("Library/Preferences/com.roblox.RobloxPlayer.plist", "com.roblox.RobloxPlayer"),
        ("Library/Preferences/com.roblox.RobloxPlayerChannel.plist", "com.roblox.RobloxPlayerChannel")
    ]

    let home: URL
    let backupsDir: URL
    private let fm = FileManager.default

    init(home: URL = FileManager.default.homeDirectoryForCurrentUser, backupsDir: URL) {
        self.home = home
        self.backupsDir = backupsDir
    }

    func backupExists(_ name: String) -> Bool {
        var isDir: ObjCBool = false
        let url = backupsDir.appendingPathComponent(name, isDirectory: true)
        return fm.fileExists(atPath: url.path, isDirectory: &isDir) && isDir.boolValue
    }

    func backupAndClear(syncPreferences: Bool = true) throws -> BackupResult {
        do {
            try fm.createDirectory(at: backupsDir, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
        } catch {
            throw RobloxDataStoreError.cannotCreateBackup
        }
        try? fm.setAttributes([.posixPermissions: 0o700], ofItemAtPath: backupsDir.path)

        let name = uniqueName(prefix: Self.timestamp())
        let backupRoot = backupsDir.appendingPathComponent(name, isDirectory: true)
        do {
            try fm.createDirectory(at: backupRoot, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
        } catch {
            throw RobloxDataStoreError.cannotCreateBackup
        }

        var moved = 0
        var warnings: [String] = []
        for relative in Self.relativePaths {
            let source = home.appendingPathComponent(relative)
            guard fm.fileExists(atPath: source.path) else { continue }
            let destination = backupRoot.appendingPathComponent(relative)
            do {
                try fm.createDirectory(at: destination.deletingLastPathComponent(), withIntermediateDirectories: true)
                try fm.moveItem(at: source, to: destination)
                moved += 1
            } catch {
                warnings.append("\(relative): \(error.localizedDescription)")
            }
        }

        // Moving the plist is not enough: cfprefsd can still serve the old
        // DeviceIdV2 from its cache, so delete the domains explicitly.
        if syncPreferences {
            for item in Self.preferenceDomains {
                _ = SystemProbe.runCommand("/usr/bin/defaults", ["delete", item.domain])
            }
        }

        return BackupResult(name: name, movedCount: moved, warnings: warnings)
    }

    func restore(name: String, syncPreferences: Bool = true) throws -> RestoreResult {
        let backupRoot = backupsDir.appendingPathComponent(name, isDirectory: true)
        guard backupExists(name) else { throw RobloxDataStoreError.backupMissing(name) }

        // Keep whatever Roblox wrote since the reset, rather than deleting it.
        var displacedName: String?
        var displacedRoot: URL?
        var hasCurrentData = false
        for relative in Self.relativePaths {
            if fm.fileExists(atPath: home.appendingPathComponent(relative).path) {
                hasCurrentData = true
                break
            }
        }
        if hasCurrentData {
            let newName = uniqueName(prefix: "displaced-\(Self.timestamp())")
            let root = backupsDir.appendingPathComponent(newName, isDirectory: true)
            do {
                try fm.createDirectory(at: root, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
                displacedName = newName
                displacedRoot = root
                for relative in Self.relativePaths {
                    let source = home.appendingPathComponent(relative)
                    guard fm.fileExists(atPath: source.path) else { continue }
                    let destination = root.appendingPathComponent(relative)
                    try fm.createDirectory(at: destination.deletingLastPathComponent(), withIntermediateDirectories: true)
                    try fm.moveItem(at: source, to: destination)
                }
            } catch {
                // Displacing is best effort; if it fails, fail the restore so
                // we don't overwrite data.
                throw error
            }
        }

        var restored = 0
        var warnings: [String] = []
        for relative in Self.relativePaths {
            let source = backupRoot.appendingPathComponent(relative)
            guard fm.fileExists(atPath: source.path) else { continue }
            let destination = home.appendingPathComponent(relative)
            do {
                try fm.createDirectory(at: destination.deletingLastPathComponent(), withIntermediateDirectories: true)
                try fm.moveItem(at: source, to: destination)
                restored += 1
            } catch {
                warnings.append("\(relative): \(error.localizedDescription)")
            }
        }

        if syncPreferences {
            for item in Self.preferenceDomains {
                let restoredPlist = home.appendingPathComponent(item.path)
                if fm.fileExists(atPath: restoredPlist.path) {
                    _ = SystemProbe.runCommand("/usr/bin/defaults", ["import", item.domain, restoredPlist.path])
                } else {
                    _ = SystemProbe.runCommand("/usr/bin/defaults", ["delete", item.domain])
                }
            }
        }

        if let displacedRoot = displacedRoot {
            let contents = (try? fm.contentsOfDirectory(atPath: displacedRoot.path)) ?? []
            if contents.isEmpty {
                try? fm.removeItem(at: displacedRoot)
                displacedName = nil
            }
        }
        if warnings.isEmpty {
            // Only empty directories are left once every file has moved back.
            try? fm.removeItem(at: backupRoot)
        } else {
            let backupContents = (try? fm.contentsOfDirectory(atPath: backupRoot.path)) ?? []
            if backupContents.isEmpty {
                try? fm.removeItem(at: backupRoot)
            }
        }

        return RestoreResult(restoredCount: restored, displacedName: displacedName, warnings: warnings)
    }

    private func uniqueName(prefix: String) -> String {
        var candidate = prefix
        var suffix = 2
        while fm.fileExists(atPath: backupsDir.appendingPathComponent(candidate).path) {
            candidate = "\(prefix)-\(suffix)"
            suffix += 1
        }
        return candidate
    }

    private static func timestamp() -> String {
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US_POSIX")
        formatter.dateFormat = "yyyyMMdd-HHmmss"
        return formatter.string(from: Date())
    }
}
