import AppKit
import Foundation

/// End-to-end check of the production spoof → launch → revert flow against
/// Wraith Spoofer state files are restored before it exits.
@MainActor
enum FlowTest {
    static func run() async -> Int32 {
        let fm = FileManager.default
        let paths = AppPaths()
        let temp = URL(fileURLWithPath: NSTemporaryDirectory())
            .appendingPathComponent("WraithSpooferFlowTest-\(UUID().uuidString)", isDirectory: true)
        try? fm.createDirectory(at: temp, withIntermediateDirectories: true)
        defer { try? fm.removeItem(at: temp) }

        var savedState: URL?
        var savedAccounts: URL?
        if fm.fileExists(atPath: paths.stateFile.path) {
            let destination = temp.appendingPathComponent("state.json")
            try? fm.copyItem(at: paths.stateFile, to: destination)
            savedState = destination
        }
        if fm.fileExists(atPath: paths.accountsFile.path) {
            let destination = temp.appendingPathComponent("accounts.json")
            try? fm.copyItem(at: paths.accountsFile, to: destination)
            savedAccounts = destination
        }

        let backupsBefore = Set((try? fm.contentsOfDirectory(atPath: paths.backupsDir.path)) ?? [])
        let storageURL = fm.homeDirectoryForCurrentUser.appendingPathComponent("Library/Roblox/rbx-storage.id")
        let oldDeviceID = readDefaults("com.roblox.RobloxPlayer", "DeviceIdV2")
        let oldStorageID = (try? Data(contentsOf: storageURL))?.map { String(format: "%02x", $0) }.joined()

        // Start from a clean state file regardless of any existing active spoof.
        try? fm.removeItem(at: paths.stateFile)

        var failures: [String] = []
        func check(_ condition: Bool, _ name: String) {
            if condition {
                print("FLOWTEST ok: \(name)")
            } else {
                failures.append(name)
                print("FLOWTEST FAIL: \(name)")
            }
        }

        let model = AppModel(paths: paths)
        model.isPreview = false
        if !SystemProbe.runningRobloxApps().isEmpty {
            _ = await model.terminateRoblox()
        }

        // Default mode: Advanced Settings is off, so hardware models, RAM size
        // and component companies are left untouched.
        check(model.advancedHardwareEnabled == false, "advanced hardware is off by default")
        let basicPairs = Dictionary(uniqueKeysWithValues: model.launchEnvironmentPairs(
            identity: model.draftIdentity,
            interface: "en0",
            dylib: URL(fileURLWithPath: "/tmp/WraithSpoofer.dylib"),
            cookie: nil
        ))
        check(basicPairs["WRAITH_UUID"] == model.draftIdentity.hardwareUUID, "basic env carries UUID")
        check(basicPairs["WRAITH_SERIAL"] == model.draftIdentity.serial, "basic env carries machine serial")
        check(basicPairs["WRAITH_MAC"] == model.draftIdentity.macAddress, "basic env carries MAC")
        check(basicPairs["WRAITH_MODEL"] == model.draftIdentity.modelIdentifier, "basic env carries Mac model")
        check(basicPairs["WRAITH_CPU_SERIAL"] == model.draftIdentity.hardware.cpu.serial, "basic env carries CPU serial")
        check(basicPairs["WRAITH_GPU_SERIAL"] == model.draftIdentity.hardware.gpu.serial, "basic env carries GPU serial")
        check(basicPairs["WRAITH_RAM_SERIAL"] == model.draftIdentity.hardware.ram.serial, "basic env carries RAM serial")
        check(basicPairs["WRAITH_SSD_SERIAL"] == model.draftIdentity.hardware.ssd.serial, "basic env carries SSD serial")
        check(basicPairs["WRAITH_BATTERY_SERIAL"] == model.draftIdentity.hardware.battery.serial, "basic env carries battery serial")
        check(basicPairs["WRAITH_CPU_MODEL"] == nil, "basic env leaves CPU model untouched")
        check(basicPairs["WRAITH_GPU_MODEL"] == nil, "basic env leaves GPU name untouched")
        check(basicPairs["WRAITH_RAM_BYTES"] == nil, "basic env leaves RAM size untouched")
        check(basicPairs["WRAITH_SSD_COMPANY"] == nil && basicPairs["WRAITH_BATTERY_COMPANY"] == nil, "basic env leaves component companies untouched")

        // Machines without a battery skip battery values and validation.
        model.hasBattery = false
        let noBatteryPairs = Dictionary(uniqueKeysWithValues: model.launchEnvironmentPairs(
            identity: model.draftIdentity,
            interface: "en0",
            dylib: URL(fileURLWithPath: "/tmp/WraithSpoofer.dylib"),
            cookie: nil
        ))
        check(noBatteryPairs["WRAITH_BATTERY_SERIAL"] == nil && noBatteryPairs["WRAITH_BATTERY_COMPANY"] == nil, "no battery omits battery env")
        var noBatteryIdentity = model.draftIdentity
        noBatteryIdentity.hardware.battery.serial = ""
        noBatteryIdentity.hardware.battery.company = ""
        check(IdentityValidator.firstError(for: noBatteryIdentity, advanced: true, hasBattery: false) == nil, "no battery skips battery validation")
        check(IdentityValidator.firstError(for: noBatteryIdentity, advanced: true, hasBattery: true) != nil, "battery present validates battery")
        model.hasBattery = true

        // Customize every hardware value with Advanced Settings on, then make
        // sure Spoof applies them and does not overwrite the customization.
        var custom = model.editableIdentity
        custom.hardwareUUID = IdentityGenerator.hardwareUUID()
        custom.serial = IdentityGenerator.serialNumber()
        custom.macAddress = IdentityGenerator.macAddress()
        custom.hostname = "MacBook-Pro-CUSTOM"
        custom.modelIdentifier = "Mac15,6"
        custom.hardware.cpu = HardwarePart(company: "AMD", model: "Ryzen 9 9950X", serial: "CPUTEST12345")
        custom.hardware.gpu = HardwarePart(company: "NVIDIA", model: "GeForce RTX 4090", serial: "GPUTEST12345")
        custom.hardware.ram = HardwarePart(company: "Samsung", model: "DDR5 SDRAM", serial: "RAMTEST12345")
        custom.hardware.ssd = HardwarePart(company: "Western Digital", model: "WD_BLACK SN850X 2TB", serial: "0123456789abcdef")
        custom.hardware.battery = HardwarePart(company: "Simplo", model: "Simplo Li-ion Battery", serial: "BATTEST12345")
        custom.hardware.ramSizeGB = 24
        model.applyCustomization(identity: custom, advancedHardwareEnabled: true)
        check(model.advancedHardwareEnabled, "advanced hardware enabled and saved")
        check(model.draftIdentity.hardware.cpu.company == "AMD", "custom CPU company saved to draft")
        check(model.draftIdentity.hardware.ramSizeGB == 24, "custom RAM size saved to draft")

        // Environment passed to WraithSpoofer.dylib carries every hardware value.
        let pairs = Dictionary(uniqueKeysWithValues: model.launchEnvironmentPairs(
            identity: model.draftIdentity,
            interface: "en0",
            dylib: URL(fileURLWithPath: "/tmp/WraithSpoofer.dylib"),
            cookie: "ROBLOSECURITY-TEST-COOKIE-0123456789"
        ))
        check(pairs["WRAITH_MODEL"] == "Mac15,6", "env carries Mac model")
        check(pairs["WRAITH_CPU_MODEL"] == "AMD Ryzen 9 9950X", "env carries CPU brand string")
        check(pairs["WRAITH_GPU_MODEL"] == "NVIDIA GeForce RTX 4090", "env carries GPU brand string")
        check(pairs["WRAITH_RAM_BYTES"] == String(UInt64(24) * 1024 * 1024 * 1024), "env carries RAM bytes")
        check(pairs["WRAITH_RAM_SERIAL"] == "RAMTEST12345", "env carries RAM serial")
        check(pairs["WRAITH_SSD_COMPANY"] == "Western Digital", "env carries SSD company")
        check(pairs["WRAITH_SSD_MODEL"] == "WD_BLACK SN850X 2TB", "env carries SSD model")
        check(pairs["WRAITH_BATTERY_SERIAL"] == "BATTEST12345", "env carries battery serial")
        check(pairs["WRAITH_BATTERY_COMPANY"] == "Simplo", "env carries battery company")
        check(pairs["WRAITH_COOKIE"] == "ROBLOSECURITY-TEST-COOKIE-0123456789", "env carries account cookie")

        model.setCleanTraces(true)
        await model.startSpoofFlow()
        check(model.activeSpoof != nil, "spoof became active")
        check(model.flow?.phase == .success, "spoof flow reached success")
        let logs = model.flow?.logs ?? []
        func hasDone(_ text: String) -> Bool {
            logs.contains(where: { $0.text.contains(text) && $0.state == .done })
        }
        check(hasDone("Spoofing MAC Address"), "MAC spoof step logged")
        check(hasDone("Spoofing Machine GUID"), "Machine GUID spoof step logged")
        check(hasDone("Spoofing Mac Model"), "Mac model spoof step logged")
        check(hasDone("Spoofing CPU Model"), "CPU model spoof step logged")
        check(hasDone("Spoofing CPU Serial Number"), "CPU serial spoof step logged")
        check(hasDone("Spoofing GPU Model"), "GPU model spoof step logged")
        check(hasDone("Spoofing GPU Serial Number"), "GPU serial spoof step logged")
        check(hasDone("Spoofing RAM Serial Number"), "RAM serial spoof step logged")
        check(hasDone("Spoofing RAM Company"), "RAM company spoof step logged")
        check(hasDone("Spoofing SSD Serial Number"), "SSD serial spoof step logged")
        check(hasDone("Spoofing SSD Company"), "SSD company spoof step logged")
        check(hasDone("Spoofing Battery Serial Number"), "battery serial spoof step logged")
        check(hasDone("Spoofing Battery Company"), "battery company spoof step logged")
        check(hasDone("Cleaning Roblox traces"), "clean traces step logged")
        check(logs.contains(where: { $0.text.contains("Spoofing CPU Model") && $0.detail == "AMD Ryzen 9 9950X" }), "flow log shows custom CPU brand")
        check(logs.contains(where: { $0.text.contains("Spoofing GPU Model") && $0.detail == "NVIDIA GeForce RTX 4090" }), "flow log shows custom GPU brand")
        check(logs.contains(where: { $0.text.contains("Spoofing RAM Company") && ($0.detail ?? "").contains("Samsung") }), "flow log shows custom RAM company")

        if let active = model.activeSpoof {
            check(active.identity.hardware.cpu == custom.hardware.cpu, "active identity uses customized CPU")
            check(active.identity.hardware.gpu == custom.hardware.gpu, "active identity uses customized GPU")
            check(active.identity.hardware.ram == custom.hardware.ram, "active identity uses customized RAM")
            check(active.identity.hardware.ssd == custom.hardware.ssd, "active identity uses customized SSD")
            check(active.identity.hardware.battery == custom.hardware.battery, "active identity uses customized battery")
            check(active.identity.modelIdentifier == "Mac15,6", "active identity uses customized Mac model")
            check(active.identity.hostname == "MacBook-Pro-CUSTOM", "active identity uses customized hostname")
            check(active.cleanedTraces && active.tracesBackupName != nil, "traces flagged as cleaned")
            check(model.dataStore.backupExists(active.tracesBackupName ?? ""), "traces backup exists")
        }
        let cleanDeviceID = readDefaults("com.roblox.RobloxPlayer", "DeviceIdV2")
        check(cleanDeviceID == nil || cleanDeviceID != oldDeviceID, "Roblox preference traces cleaned")

        await model.launchSpoofedRoblox()
        check(model.activeSpoof != nil, "spoof still active after launch")
        var sawMAC = false
        for _ in 0..<30 {
            try? await Task.sleep(nanoseconds: 500_000_000)
            model.refreshStatus()
            if let evidence = model.activeEvidence, evidence.rebindPatched != 0, evidence.readMAC {
                sawMAC = true
                break
            }
        }
        check(sawMAC, "Roblox read the spoofed MAC")
        check(model.isSpoofedRobloxRunning, "status shows a spoofed Roblox session")
        // Metal device creation and a few sysctl reads happen a moment after
        // the first network/MAC queries; give Roblox time to reach them.
        try? await Task.sleep(nanoseconds: 2_500_000_000)
        model.refreshStatus()
        if let evidence = model.activeEvidence {
            check(evidence.readCPU, "Roblox read the spoofed CPU model")
            check(evidence.readRAMSize, "Roblox read the spoofed RAM size")
            check(evidence.readModel, "Roblox read the spoofed Mac model")
            check(evidence.readGPU, "Roblox read the spoofed GPU name")
            print("FLOWTEST info: hits=\(evidence.hits.sorted().joined(separator: ","))")
        }
        if let logText = try? String(contentsOf: paths.logFile, encoding: .utf8) {
            check(logText.contains("event=rebind patched="), "dylib rebind event logged")
            let hardwareKinds = ["cpuBrand", "gpuName", "ramSize", "hwModel", "physicalMemory"]
            let seen = hardwareKinds.filter { logText.contains("kind=\($0)") }
            print("FLOWTEST info: hardware hits seen=\(seen.isEmpty ? "none" : seen.joined(separator: ","))")
        }

        _ = await model.terminateRoblox()
        try? await Task.sleep(nanoseconds: 600_000_000)

        let backupBeforeRevert = model.activeSpoof?.tracesBackupName
        let spoofedIdentityBeforeRevert = model.activeSpoof?.identity
        if let name = backupBeforeRevert {
            check(model.dataStore.backupExists(name), "traces backup exists before revert")
        }

        await model.startRevertFlow()
        let reverted = model.activeSpoof == nil && model.flow == nil
        check(reverted, "revert cleared the active spoof")
        if let old = spoofedIdentityBeforeRevert {
            check(model.draftIdentity.id != old.id, "revert prepares a fresh draft identity")
            check(model.draftIdentity.hardware.cpu.company == "AMD", "revert keeps customized CPU company")
            check(model.draftIdentity.modelIdentifier == "Mac15,6", "revert keeps customized Mac model")
        }
        let restoredDeviceID = readDefaults("com.roblox.RobloxPlayer", "DeviceIdV2")
        check(restoredDeviceID == oldDeviceID, "DeviceIdV2 restored after revert")
        let restoredStorageID = (try? Data(contentsOf: storageURL))?.map { String(format: "%02x", $0) }.joined()
        check(restoredStorageID == oldStorageID, "rbx-storage.id restored after revert")

        _ = await model.terminateRoblox()
        if reverted {
            let backupsAfter = Set((try? fm.contentsOfDirectory(atPath: paths.backupsDir.path)) ?? [])
            for name in backupsAfter.subtracting(backupsBefore) {
                try? fm.removeItem(at: paths.backupsDir.appendingPathComponent(name))
            }
        } else if let name = backupBeforeRevert {
            print("FLOWTEST note: backup kept at \(paths.backupsDir.appendingPathComponent(name).path)")
        }

        // Restore the original Wraith Spoofer state files and remove test logs.
        try? fm.removeItem(at: paths.stateFile)
        if let savedState = savedState { try? fm.copyItem(at: savedState, to: paths.stateFile) }
        try? fm.removeItem(at: paths.accountsFile)
        if let savedAccounts = savedAccounts { try? fm.copyItem(at: savedAccounts, to: paths.accountsFile) }
        for url in [paths.logFile, paths.sessionFile, paths.launchErrorLog] {
            try? fm.removeItem(at: url)
        }

        if failures.isEmpty {
            print("FLOWTEST OK")
            return 0
        }
        print("FLOWTEST FAILED (\(failures.count))")
        return 1
    }

    private static func readDefaults(_ domain: String, _ key: String) -> String? {
        guard let output = SystemProbe.runCommand("/usr/bin/defaults", ["read", domain, key])?
            .trimmingCharacters(in: .whitespacesAndNewlines), !output.isEmpty else {
            return nil
        }
        return output
    }
}
