import Foundation

/// Checks encrypted account storage migration (`Wraith Spoofer --accountstoretest`).
@MainActor
enum AccountStoreTest {
    static func run() -> Int32 {
        let temp = URL(fileURLWithPath: NSTemporaryDirectory())
            .appendingPathComponent("WraithSpooferAccountStoreTest-\(UUID().uuidString)", isDirectory: true)
        defer { try? FileManager.default.removeItem(at: temp) }
        let paths = AppPaths(root: temp.appendingPathComponent("support", isDirectory: true))

        var failures = 0
        func check(_ condition: Bool, _ name: String) {
            if condition {
                print("ACCOUNTSTORETEST ok: \(name)")
            } else {
                failures += 1
                print("ACCOUNTSTORETEST FAIL: \(name)")
            }
        }

        let cookie = String(repeating: "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789", count: 24)
        let legacy = """
        [{"id":42,"username":"legacy","displayName":"Legacy User","cookie":"\(cookie)","addedAt":"2026-01-01T00:00:00Z"}]
        """
        try? legacy.write(to: paths.accountsFile, atomically: true, encoding: .utf8)

        let model = AppModel(paths: paths)
        check(model.accounts.count == 1, "legacy account loaded")
        check(model.accounts.first?.cookie == cookie, "legacy plaintext cookie read")
        check(model.accounts.first?.username == "legacy" && model.accounts.first?.displayName == "Legacy User", "account metadata kept")

        let stored = (try? String(contentsOf: paths.accountsFile, encoding: .utf8)) ?? ""
        check(!stored.contains(cookie), "accounts.json no longer stores the plaintext cookie")
        check(stored.contains("cookieEnc") && stored.contains("v1:"), "accounts.json stores an AES-GCM ciphertext")
        check(!stored.contains("\"cookie\""), "legacy cookie field removed after migration")

        let reloaded = AppModel(paths: paths)
        check(reloaded.accounts.first?.cookie == cookie, "encrypted cookie decrypts after reload")
        check(reloaded.accounts.first?.id == 42, "account id survives reload")

        if let attrs = try? FileManager.default.attributesOfItem(atPath: paths.cookieKeyFile.path),
           let perms = (attrs[.posixPermissions] as? NSNumber)?.intValue {
            check(perms == 0o600, "account key file is 0600")
        } else {
            check(false, "account key file exists")
        }
        if let attrs = try? FileManager.default.attributesOfItem(atPath: paths.accountsFile.path),
           let perms = (attrs[.posixPermissions] as? NSNumber)?.intValue {
            check(perms == 0o600, "accounts.json is 0600")
        } else {
            check(false, "accounts.json exists")
        }

        print(failures == 0 ? "ACCOUNTSTORETEST OK" : "ACCOUNTSTORETEST FAILED (\(failures))")
        return failures == 0 ? 0 : 1
    }
}
