import Foundation

enum SelfTest {
    static func run() -> Int32 {
        var failures: [String] = []
        func check(_ condition: Bool, _ name: String) {
            if !condition {
                failures.append(name)
                print("FAIL: \(name)")
            }
        }

        let sampleReal = RealMachineInfo(
            modelIdentifier: "Mac14,7",
            modelName: "MacBook Pro",
            serial: "YJ3PX2FVMQ",
            hardwareUUID: "1748C27A-6B17-5E89-B31F-04FA86984678",
            macAddress: "b6:7d:00:52:ba:ac",
            hostname: "sample-mac.local",
            interfaceName: "en0"
        )

        for _ in 0..<100 {
            let identity = IdentityGenerator.newIdentity()
            check(IdentityGenerator.isValidUUID(identity.hardwareUUID), "UUID is valid")
            let groups = identity.hardwareUUID.split(separator: "-")
            if groups.count == 5 {
                check(groups[2].hasPrefix("4"), "UUID is version 4")
                check(["8", "9", "A", "B"].contains(String(groups[3].prefix(1))), "UUID variant bits")
            }
            check(IdentityGenerator.isValidMAC(identity.macAddress), "MAC is locally administered unicast")
            check(IdentityGenerator.isValidSerial(identity.serial), "Serial format")
            check(IdentityGenerator.isValidHostname(identity.hostname), "Hostname format")
            check(identity.hostname.hasPrefix(IdentityGenerator.hostnamePrefix(forModelIdentifier: identity.modelIdentifier) + "-"), "Hostname prefix matches Mac model")
            check(identity.modelIdentifier.hasPrefix("Mac"), "Mac model identifier is a Mac")
            check(identity.hardwareUUID != sampleReal.hardwareUUID, "UUID differs from real")
            check(identity.serial != sampleReal.serial, "Serial differs from real")
            check(identity.macAddress != sampleReal.macAddress, "MAC differs from real")

            let hardware = identity.hardware
            check(hardware.cpu.company == "Apple" && hardware.gpu.company == "Apple" && hardware.ram.company == "Apple" && hardware.ssd.company == "Apple" && hardware.battery.company == "Apple", "Default hardware is all Apple Silicon")
            check(HardwareCatalog.appleChipNames.contains(hardware.cpu.model), "Default CPU model is an Apple Silicon chip")
            check(hardware.cpu.model == hardware.gpu.model, "Default GPU matches the Apple Silicon chip")
            check(hardware.ssd.model.hasPrefix("APPLE SSD"), "Default SSD is an Apple SSD")
            check(hardware.cpu.serial != hardware.gpu.serial && hardware.ram.serial != hardware.ssd.serial, "Component serials are unique")
            check(IdentityGenerator.isValidComponentSerial(hardware.cpu.serial) && IdentityGenerator.isValidComponentSerial(hardware.gpu.serial) && IdentityGenerator.isValidComponentSerial(hardware.ram.serial) && IdentityGenerator.isValidComponentSerial(hardware.ssd.serial) && IdentityGenerator.isValidComponentSerial(hardware.battery.serial), "Component serial formats")
            check(hardware.ssd.serial.count == 16 && hardware.ssd.serial.allSatisfy { "0123456789abcdef".contains($0) }, "SSD serial is 16-char hex")
            check(hardware.battery.serial.hasPrefix("D") && hardware.battery.serial.count == 17, "Apple battery serial shape")
            check((4...512).contains(hardware.ramSizeGB), "RAM size in range")
            check(IdentityValidator.firstError(for: identity) == nil, "Generated identity validates")
        }

        // Reroll keeps companies/models but replaces every serial and identifier.
        let beforeReroll = IdentityGenerator.newIdentity()
        var customized = beforeReroll
        customized.hardware.cpu = HardwarePart(company: "AMD", model: "Ryzen 9 9950X", serial: "CPU123456789")
        customized.hardware.gpu = HardwarePart(company: "NVIDIA", model: "GeForce RTX 4090", serial: "GPU123456789")
        customized.hardware.ram = HardwarePart(company: "Samsung", model: "DDR5 SDRAM", serial: "RAM123456789")
        customized.hardware.ssd = HardwarePart(company: "Samsung", model: "Samsung SSD 990 PRO 2TB", serial: "0123456789abcdef")
        customized.hardware.battery = HardwarePart(company: "Simplo", model: "Simplo Li-ion Battery", serial: "BAT123456789")
        customized.hardware.ramSizeGB = 32
        let afterReroll = IdentityGenerator.reroll(customized)
        check(afterReroll.id != customized.id, "Reroll creates a new identity id")
        check(afterReroll.hardwareUUID != customized.hardwareUUID, "Reroll changes UUID")
        check(afterReroll.macAddress != customized.macAddress, "Reroll changes MAC")
        check(afterReroll.serial != customized.serial, "Reroll changes serial")
        check(afterReroll.hardware.cpu.company == "AMD" && afterReroll.hardware.cpu.model == "Ryzen 9 9950X", "Reroll keeps custom CPU company/model")
        check(afterReroll.hardware.gpu.company == "NVIDIA" && afterReroll.hardware.gpu.model == "GeForce RTX 4090", "Reroll keeps custom GPU company/model")
        check(afterReroll.hardware.ram.company == "Samsung" && afterReroll.hardware.ramSizeGB == 32, "Reroll keeps custom RAM company and size")
        check(afterReroll.hardware.battery.company == "Simplo", "Reroll keeps custom battery company")
        check(!afterReroll.hardware.cpu.serial.isEmpty && afterReroll.hardware.cpu.serial != customized.hardware.cpu.serial, "Reroll changes CPU serial")
        check(IdentityValidator.firstError(for: afterReroll) == nil, "Customized identity validates")

        // Brand string composition and presets.
        check(HardwareCatalog.brandString(company: "Apple", model: "M3 Pro") == "Apple M3 Pro", "Apple brand string")
        check(HardwareCatalog.brandString(company: "Apple Silicon", model: "M4 Max") == "Apple M4 Max", "Apple Silicon alias brand string")
        check(HardwareCatalog.brandString(company: "AMD", model: "Ryzen 9 9950X") == "AMD Ryzen 9 9950X", "AMD brand string")
        check(HardwareCatalog.brandString(company: "NVIDIA", model: "NVIDIA GeForce RTX 4090") == "NVIDIA GeForce RTX 4090", "Brand string avoids duplicate company")
        check(HardwareCatalog.brandString(company: "Intel", model: "Core i9-14900K") == "Intel Core i9-14900K", "Intel brand string")
        check(HardwareKind.cpu.presets.contains(where: { $0.company == "AMD" }), "CPU preset includes AMD")
        check(HardwareKind.cpu.presets.contains(where: { $0.company == "Intel" }), "CPU preset includes Intel")
        check(HardwareKind.gpu.presets.contains(where: { $0.company == "NVIDIA" }), "GPU preset includes NVIDIA")
        check(HardwareKind.gpu.presets.first(where: { $0.company == "NVIDIA" })?.models.contains("NVIDIA GeForce RTX 5090") == true, "GPU preset includes RTX 5090")
        check(HardwareKind.ssd.presets.contains(where: { $0.company == "Samsung" }), "SSD presets include manufacturers")
        check(HardwareKind.ram.presets.contains(where: { $0.company == "Samsung" }), "RAM presets include manufacturers")
        check(HardwareKind.battery.presets.contains(where: { $0.company == "Simplo" }), "Battery presets include manufacturers")

        // Customization validation.
        var invalidIdentity = IdentityGenerator.newIdentity()
        invalidIdentity.hardwareUUID = "not-a-uuid"
        check(IdentityValidator.firstError(for: invalidIdentity) != nil, "Invalid UUID rejected")
        invalidIdentity = IdentityGenerator.newIdentity()
        invalidIdentity.hardware.ram.company = "   "
        check(IdentityValidator.firstError(for: invalidIdentity) != nil, "Empty RAM company rejected")
        invalidIdentity = IdentityGenerator.newIdentity()
        invalidIdentity.hardware.ssd.serial = ""
        check(IdentityValidator.firstError(for: invalidIdentity) != nil, "Empty SSD serial rejected")
        invalidIdentity = IdentityGenerator.newIdentity()
        invalidIdentity.hardware.ramSizeGB = 900
        check(IdentityValidator.firstError(for: invalidIdentity) != nil, "Huge RAM size rejected")
        invalidIdentity = IdentityGenerator.newIdentity()
        invalidIdentity.hardware.ram.company = "   "
        invalidIdentity.hardware.ramSizeGB = 900
        check(IdentityValidator.firstError(for: invalidIdentity, advanced: false) == nil, "Advanced off ignores hidden hardware fields")
        invalidIdentity.hardware.cpu.serial = ""
        check(IdentityValidator.firstError(for: invalidIdentity, advanced: false) != nil, "Advanced off still validates serial numbers")
        invalidIdentity = IdentityGenerator.newIdentity()
        invalidIdentity.macAddress = "zz:11:22:33:44:55"
        check(IdentityValidator.firstError(for: invalidIdentity) != nil, "Invalid MAC rejected")

        // State round-trip, including an active spoof and the draft identity.
        var sampleIdentity = IdentityGenerator.newIdentity()
        sampleIdentity.createdAt = Date(timeIntervalSince1970: 1_700_000_000)
        let sampleActive = ActiveSpoof(
            identity: sampleIdentity,
            bootUUID: "014C0BA5-936D-3894-81D9-270BB9CD2798",
            startedAt: Date(timeIntervalSince1970: 1_700_000_000),
            cleanedTraces: true,
            tracesBackupName: "20260101-000000",
            interfaceName: "en0"
        )
        let state = PersistedState(activeSpoof: sampleActive, extraDylibPath: "/tmp/extra.dylib", cleanTraces: true, draftIdentity: sampleIdentity, advancedHardwareEnabled: true)
        let encoder = JSONEncoder()
        encoder.dateEncodingStrategy = .iso8601
        let decoder = JSONDecoder()
        decoder.dateDecodingStrategy = .iso8601
        if let data = try? encoder.encode(state), let decoded = try? decoder.decode(PersistedState.self, from: data) {
            check(decoded.activeSpoof?.identity == sampleIdentity, "Active spoof state round-trip")
            check(decoded.draftIdentity == sampleIdentity, "Draft identity round-trip")
            check(decoded.advancedHardwareEnabled == true, "Advanced hardware setting round-trip")
            check(decoded.cleanTraces && decoded.extraDylibPath == "/tmp/extra.dylib", "Settings state round-trip")
        } else {
            check(false, "State encode/decode")
        }

        // Old state files without hardware/draft fields still decode.
        let legacyJSON = """
        {"activeSpoof":null,"extraDylibPath":"","cleanTraces":false,"lastJoinTarget":"1818"}
        """
        if let legacyData = legacyJSON.data(using: .utf8), let decodedLegacy = try? decoder.decode(PersistedState.self, from: legacyData) {
            check(decodedLegacy.activeSpoof == nil && decodedLegacy.draftIdentity == nil && decodedLegacy.advancedHardwareEnabled == nil, "Legacy state decodes")
        } else {
            check(false, "Legacy state decode")
        }
        let legacyIdentityJSON = """
        {"id":"old-id","createdAt":"2026-01-01T00:00:00Z","serial":"H7K2M9QX4T","hardwareUUID":"9F3C2B7A-5D41-4E86-B0A2-7C1D5E9F4A63","macAddress":"3a:7f:22:19:c4:8b","hostname":"MacBook-Pro-7A3F"}
        """
        if let legacyIdentityData = legacyIdentityJSON.data(using: .utf8), let decodedIdentity = try? decoder.decode(MachineIdentity.self, from: legacyIdentityData) {
            check(!decodedIdentity.modelIdentifier.isEmpty && decodedIdentity.hardware.cpu.company == "Apple", "Legacy identity gets Apple Silicon hardware defaults")
            check(IdentityValidator.firstError(for: decodedIdentity) == nil, "Legacy identity upgrade validates")
        } else {
            check(false, "Legacy identity decode")
        }

        // Account helpers.
        check(AccountService.normalizeCookie(".ROBLOSECURITY=ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789; path=/") == "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789", "Normalize full cookie header")
        check(AccountService.normalizeCookie("  \"abcdefghijklmnopqrstuvwxyz0123456789\"  ") == "abcdefghijklmnopqrstuvwxyz0123456789", "Normalize quoted cookie")
        check(AccountService.normalizeCookie("short") == nil, "Reject short cookie")
        check(AccountService.normalizeCookie("Cookie: .ROBLOSECURITY=ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789; other=1") == "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789", "Normalize Cookie: prefix")

        // Backup / restore round-trip in an isolated fake home.
        let tempRoot = URL(fileURLWithPath: NSTemporaryDirectory())
            .appendingPathComponent("WraithSpooferSelfTest-\(UUID().uuidString)", isDirectory: true)
        let fakeHome = tempRoot.appendingPathComponent("home", isDirectory: true)
        let backups = tempRoot.appendingPathComponent("backups", isDirectory: true)
        defer { try? FileManager.default.removeItem(at: tempRoot) }

        do {
            let fm = FileManager.default
            let robloxDir = fakeHome.appendingPathComponent("Library/Roblox", isDirectory: true)
            try fm.createDirectory(at: robloxDir, withIntermediateDirectories: true)
            try Data("storage-id".utf8).write(to: robloxDir.appendingPathComponent("rbx-storage.id"))
            let prefsDir = fakeHome.appendingPathComponent("Library/Preferences", isDirectory: true)
            try fm.createDirectory(at: prefsDir, withIntermediateDirectories: true)
            try Data("prefs".utf8).write(to: prefsDir.appendingPathComponent("com.roblox.RobloxPlayer.plist"))
            let webkitDir = fakeHome.appendingPathComponent("Library/WebKit/com.roblox.RobloxPlayer", isDirectory: true)
            try fm.createDirectory(at: webkitDir, withIntermediateDirectories: true)
            try Data("cache".utf8).write(to: webkitDir.appendingPathComponent("data"))

            let store = RobloxDataStore(home: fakeHome, backupsDir: backups)
            let backup = try store.backupAndClear(syncPreferences: false)
            check(backup.movedCount == 3, "Backup moves all three test paths")
            check(backup.warnings.isEmpty, "Backup has no warnings")
            check(store.backupExists(backup.name), "Backup exists")
            check(!fm.fileExists(atPath: robloxDir.path), "Roblox directory moved out")
            check(!fm.fileExists(atPath: prefsDir.appendingPathComponent("com.roblox.RobloxPlayer.plist").path), "Preference plist moved out")

            try fm.createDirectory(at: robloxDir, withIntermediateDirectories: true)
            try Data("fresh".utf8).write(to: robloxDir.appendingPathComponent("fresh.id"))

            let restore = try store.restore(name: backup.name, syncPreferences: false)
            check(restore.restoredCount == 3, "Restore moves all three test paths back")
            check((try? Data(contentsOf: robloxDir.appendingPathComponent("rbx-storage.id"))) == Data("storage-id".utf8), "Original storage restored")
            check((try? Data(contentsOf: prefsDir.appendingPathComponent("com.roblox.RobloxPlayer.plist"))) == Data("prefs".utf8), "Original plist restored")
            check(!fm.fileExists(atPath: robloxDir.appendingPathComponent("fresh.id").path), "Fresh data was displaced")
            check(restore.displacedName != nil, "Displaced backup kept")
            check(!store.backupExists(backup.name), "Consumed backup folder cleaned up")
        } catch {
            failures.append("DataStore threw: \(error)")
            print("FAIL: DataStore threw: \(error)")
        }

        // Saved account cookie encryption (AES-GCM, key file 0600).
        do {
            let keyURL = tempRoot.appendingPathComponent("support/accounts.key")
            let key = AccountCrypto.loadOrCreateKey(at: keyURL)
            check(key != nil, "Account encryption key created")
            if let key = key {
                let sample = String(repeating: "ROBLOX-COOKIE-0123456789-", count: 8)
                let encrypted = AccountCrypto.encrypt(sample, key: key)
                check(encrypted != nil && !(encrypted ?? "").contains("ROBLOX-COOKIE-0123456789"), "Cookie ciphertext hides plaintext")
                check(AccountCrypto.decrypt(encrypted ?? "", key: key) == sample, "Cookie decrypts to the original")
                let otherKey = AccountCrypto.loadOrCreateKey(at: tempRoot.appendingPathComponent("support/other.key"))
                if let otherKey = otherKey {
                    check(AccountCrypto.decrypt(encrypted ?? "", key: otherKey) != sample, "Wrong key fails to decrypt")
                }
                check(AccountCrypto.decrypt("v2:AAAA", key: key) == nil, "Unknown cookie format rejected")
                if let second = AccountCrypto.loadOrCreateKey(at: keyURL) {
                    let again = AccountCrypto.encrypt(sample, key: second)
                    check(AccountCrypto.decrypt(again ?? "", key: key) == sample, "Key file is reused across loads")
                }
            }
            if let attrs = try? FileManager.default.attributesOfItem(atPath: keyURL.path),
               let perms = (attrs[.posixPermissions] as? NSNumber)?.intValue {
                check(perms == 0o600, "Account key file is 0600")
            }
        }

        // Session log parsing, including hardware and cookie hits.
        let logURL = tempRoot.appendingPathComponent("injection.log")
        let logText = """
        2026-01-01T00:00:00Z pid=123 event=loaded id=x uuid=u
        2026-01-01T00:00:00Z pid=123 event=rebind patched=10 missing=_a,_b
        2026-01-01T00:00:00Z pid=123 event=hit kind=getifaddrs if=en0 value=3a:11:22:33:44:55 orig=b6:7d:00:52:ba:ac count=13
        2026-01-01T00:00:00Z pid=123 event=hit kind=IOPlatformUUID value=12345678-9ABC-4DEF-8123-456789ABCDEF
        2026-01-01T00:00:00Z pid=123 event=hit kind=cpuBrand value=Apple M3 Pro
        2026-01-01T00:00:00Z pid=123 event=hit kind=ramSize value=25769803776
        2026-01-01T00:00:00Z pid=123 event=hit kind=gpuName value=AMD Radeon RX 7900 XTX
        2026-01-01T00:00:00Z pid=123 event=hit kind=ssdSerial value=testssd
        2026-01-01T00:00:00Z pid=123 event=hit kind=batterySerial value=D86TEST
        2026-01-01T00:00:00Z pid=123 event=hit kind=cookieStorage value=injected
        """
        try? FileManager.default.createDirectory(at: tempRoot, withIntermediateDirectories: true)
        try? logText.write(to: logURL, atomically: true, encoding: .utf8)
        let evidence = SessionLog.evidence(pid: 123, logURL: logURL)
        check(evidence.rebindPatched == 10, "Log rebind count")
        check(evidence.readMAC, "Log MAC hit")
        check(evidence.readUUID, "Log UUID hit")
        check(evidence.readCPU, "Log CPU hit")
        check(evidence.readRAMSize, "Log RAM size hit")
        check(evidence.readGPU, "Log GPU hit")
        check(evidence.readSSD, "Log SSD hit")
        check(evidence.readBattery, "Log battery hit")
        check(evidence.injectedCookie, "Log cookie injection hit")
        check(evidence.macFrom == "b6:7d:00:52:ba:ac", "Log original MAC")
        check(evidence.macTo == "3a:11:22:33:44:55", "Log spoofed MAC")
        let filtered = SessionLog.evidence(pid: 999, logURL: logURL)
        check(!filtered.hasAnyHit && filtered.rebindPatched == nil, "Log PID filter")

        // Display name initials for account avatars.
        let account = RobloxAccount(id: 1, username: "synth", displayName: "Synth User", cookie: "x", avatarFile: nil, addedAt: Date(), lastJoinedAt: nil)
        check(account.initials == "SU", "Account initials")

        // Roblox signature requirements: plain ad-hoc signatures load the dylib
        // without re-signing; hardened runtime or library validation needs it.
        let adhocDump = "Executable=/Applications/Roblox.app/Contents/MacOS/RobloxPlayer\nCodeDirectory v=20400 size=229232 flags=0x2(adhoc) hashes=1+1"
        check(SystemProbe.signatureFlags(from: adhocDump) == 0x2, "Parse ad-hoc signature flags")
        check(!SystemProbe.signatureNeedsInjectionEntitlements(0x2), "Ad-hoc signature does not need entitlements")
        let runtimeDump = "CodeDirectory v=20500 size=6259 flags=0x10002(adhoc,runtime) hashes=1+1"
        check(SystemProbe.signatureFlags(from: runtimeDump) == 0x10002, "Parse hardened runtime flags")
        check(SystemProbe.signatureNeedsInjectionEntitlements(0x10002), "Hardened runtime needs entitlements")
        check(SystemProbe.signatureNeedsInjectionEntitlements(0x2002), "Library validation needs entitlements")
        check(SystemProbe.signatureNeedsInjectionEntitlements(0x802), "Restricted signature needs entitlements")
        check(SystemProbe.signatureNeedsInjectionEntitlements(0x12), "Forced library validation needs entitlements")
        check(SystemProbe.signatureFlags(from: "no flags here") == nil, "Missing signature flags returns nil")
        let entText = "[Key] com.apple.security.cs.allow-dyld-environment-variables\n[Key] com.apple.security.cs.disable-library-validation"
        check(SystemProbe.hasInjectionEntitlements(in: entText), "Injection entitlements detected")
        check(!SystemProbe.hasInjectionEntitlements(in: "[Key] com.apple.security.cs.allow-dyld-environment-variables"), "Missing entitlement detected")

        // Roblox process matching: the force-kill covers the player and tray helpers.
        check(SystemProbe.isRobloxProcessPath("/Applications/Roblox.app/Contents/MacOS/RobloxPlayer"), "Roblox player process matched")
        check(SystemProbe.isRobloxProcessPath("/Applications/Roblox.app/Contents/MacOS/RobloxMenuBar.app/Contents/MacOS/RobloxMenuBar"), "Roblox menu bar helper matched")
        check(SystemProbe.isRobloxProcessPath("/Users/x/Applications/RobloxPlayer.app/Contents/MacOS/RobloxCrashHandler"), "Roblox crash handler matched")
        check(!SystemProbe.isRobloxProcessPath("/Applications/Wraith Spoofer.app/Contents/MacOS/WraithSpoofer"), "Wraith process not matched")
        check(!SystemProbe.isRobloxProcessPath("/Applications/Roblox Studio.app/Contents/MacOS/RobloxStudio"), "Roblox Studio not matched")

        if failures.isEmpty {
            print("SELFTEST OK")
            return 0
        }
        print("SELFTEST FAILED (\(failures.count))")
        return 1
    }
}
