import AppKit
import Foundation

/// Dev check for the Accounts tab (`Wraith Spoofer --accounttest /path/to/cookie.txt`).
/// Uses a temporary Wraith Spoofer data folder and opens Roblox's home screen
/// with the saved account and an active spoof, then closes Roblox. It does not
@MainActor
enum AccountTest {
    static func run(cookiePath: String) async -> Int32 {
        guard let rawCookie = try? String(contentsOfFile: cookiePath, encoding: .utf8) else {
            print("ACCOUNTTEST FAIL: couldn't read cookie file")
            return 1
        }

        let temp = URL(fileURLWithPath: NSTemporaryDirectory())
            .appendingPathComponent("WraithSpooferAccountTest-\(UUID().uuidString)", isDirectory: true)
        let paths = AppPaths(root: temp.appendingPathComponent("support", isDirectory: true))
        defer { try? FileManager.default.removeItem(at: temp) }

        var failures: [String] = []
        func check(_ condition: Bool, _ name: String) {
            if condition {
                print("ACCOUNTTEST ok: \(name)")
            } else {
                failures.append(name)
                print("ACCOUNTTEST FAIL: \(name)")
            }
        }

        let model = AppModel(paths: paths)
        model.isPreview = false
        if !SystemProbe.runningRobloxApps().isEmpty {
            _ = await model.terminateRoblox()
        }

        do {
            let account = try await model.importAccount(cookieRaw: rawCookie)
            check(!account.username.isEmpty && !account.displayName.isEmpty && account.id > 0, "profile fetched from cookie")
            print("ACCOUNTTEST account: \(account.displayName) (@\(account.username)) id=\(account.id)")
            check(model.avatarURL(for: account) != nil, "avatar thumbnail cached")
            check(model.accounts.count == 1, "account saved")

            let identity = IdentityGenerator.newIdentity()
            model.activeSpoof = ActiveSpoof(
                identity: identity,
                bootUUID: SystemProbe.bootUUID(),
                startedAt: Date(),
                cleanedTraces: false,
                tracesBackupName: nil,
                interfaceName: model.realInfo.interfaceName
            )
            model.setAdvancedHardwareEnabled(true)

            await model.joinWithAccount(account)
            check(!SystemProbe.runningRobloxApps().isEmpty, "Roblox is running after account launch")
            check(model.accounts.first?.lastJoinedAt != nil, "last launched time saved")
            check(model.activeSpoof != nil, "spoof stays active after account launch")

            var sawMAC = false
            for _ in 0..<24 {
                try? await Task.sleep(nanoseconds: 500_000_000)
                model.refreshStatus()
                if let evidence = model.activeEvidence, evidence.rebindPatched != 0, evidence.readMAC {
                    sawMAC = true
                    break
                }
            }
            check(sawMAC, "account launch loaded WraithSpoofer.dylib and read the spoofed MAC")

            // Give the cookie injection constructor a moment to log, then check
            // it installed the in-memory .ROBLOSECURITY cookie storage.
            var sawCookie = false
            for _ in 0..<10 {
                if let logText = try? String(contentsOf: paths.logFile, encoding: .utf8),
                   logText.contains("kind=cookieStorage") {
                    sawCookie = true
                    break
                }
                try? await Task.sleep(nanoseconds: 300_000_000)
            }
            check(sawCookie, "cookie storage injected for Roblox home login")
            try? await Task.sleep(nanoseconds: 2_500_000_000)
            model.refreshStatus()
            if let evidence = model.activeEvidence {
                check(evidence.injectedCookie, "evidence reports cookie injection")
                check(evidence.readCPU, "spoofed CPU model read by Roblox")
                check(evidence.readRAMSize, "spoofed RAM size read by Roblox")
                check(evidence.readGPU, "spoofed GPU name read by Roblox")
                print("ACCOUNTTEST info: hits=\(evidence.hits.sorted().joined(separator: ","))")
            }
        } catch {
            failures.append("threw: \(error.localizedDescription)")
            print("ACCOUNTTEST FAIL: \(error.localizedDescription)")
        }

        _ = await model.terminateRoblox()
        try? await Task.sleep(nanoseconds: 500_000_000)

        if failures.isEmpty {
            print("ACCOUNTTEST OK")
            return 0
        }
        print("ACCOUNTTEST FAILED (\(failures.count))")
        return 1
    }
}


/// Dev check for launching a saved account from the real data folder
/// (`Wraith Spoofer --launchaccount <username-or-display-name>`). Leaves
/// Roblox running so the app's real launch/injection path can be inspected.
@MainActor
enum LaunchAccountTest {
    static func run(identifier: String) async -> Int32 {
        let model = AppModel(paths: AppPaths())
        model.isPreview = false
        guard let account = model.accounts.first(where: {
            $0.username.caseInsensitiveCompare(identifier) == .orderedSame ||
            $0.displayName.caseInsensitiveCompare(identifier) == .orderedSame
        }) else {
            print("LAUNCHACCOUNTTEST FAIL: no saved account matches \(identifier)")
            return 1
        }
        print("LAUNCHACCOUNTTEST launching \(account.displayName) (@\(account.username)) id=\(account.id)")
        await model.joinWithAccount(account)
        if let banner = model.banner {
            print("LAUNCHACCOUNTTEST banner: \(banner.text)")
        }
        var sawWraith = false
        var sawCookie = false
        for _ in 0..<24 {
            try? await Task.sleep(nanoseconds: 500_000_000)
            model.refreshStatus()
            if let logText = try? String(contentsOf: model.paths.logFile, encoding: .utf8) {
                if logText.contains("event=rebind") { sawWraith = true }
                if logText.contains("kind=cookieStorage") { sawCookie = true }
                if sawWraith && sawCookie { break }
            }
        }
        let running = !SystemProbe.robloxProcessPIDs().isEmpty
        print("LAUNCHACCOUNTTEST running=\(running) wraith=\(sawWraith) cookie=\(sawCookie)")
        if running && sawWraith && sawCookie {
            print("LAUNCHACCOUNTTEST OK")
            return 0
        }
        print("LAUNCHACCOUNTTEST FAILED")
        return 1
    }
}
