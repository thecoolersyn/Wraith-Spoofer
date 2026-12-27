import AppKit
import Combine
import CryptoKit
import Foundation

@MainActor
final class AppModel: ObservableObject {
    let paths: AppPaths
    let dataStore: RobloxDataStore

    @Published var realInfo: RealMachineInfo
    @Published var hasBattery: Bool
    @Published var activeSpoof: ActiveSpoof?
    @Published var draftIdentity: MachineIdentity
    @Published var advancedHardwareEnabled: Bool
    @Published var extraDylibPath: String
    @Published var cleanTraces: Bool
    @Published var accounts: [RobloxAccount] = []

    @Published var status: RobloxStatus = .notRunning
    @Published var lastEvidence: InjectionEvidence?
    @Published var flow: FlowState?
    @Published var banner: Banner?
    @Published var isLaunching = false
    @Published var joiningAccountID: Int64?
    @Published var showReSpoofConfirm = false
    @Published var showSpoofWarning = false
    @Published var showLaunchAccountPicker = false

    private let fm = FileManager.default
    private var isBusy = false
    private var cookieKey: SymmetricKey?
    var isPreview = false

    private static let encoder: JSONEncoder = {
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
        encoder.dateEncodingStrategy = .iso8601
        return encoder
    }()

    private static let decoder: JSONDecoder = {
        let decoder = JSONDecoder()
        decoder.dateDecodingStrategy = .iso8601
        return decoder
    }()

    init(paths: AppPaths = AppPaths()) {
        self.paths = paths
        self.dataStore = RobloxDataStore(home: FileManager.default.homeDirectoryForCurrentUser, backupsDir: paths.backupsDir)
        let real = SystemProbe.readRealInfo()
        self.realInfo = real
        self.hasBattery = SystemProbe.hasBattery()

        let loadedState: PersistedState?
        if let data = try? Data(contentsOf: paths.stateFile),
           let state = try? Self.decoder.decode(PersistedState.self, from: data) {
            loadedState = state
        } else {
            loadedState = nil
        }

        if let state = loadedState {
            self.activeSpoof = state.activeSpoof
            self.extraDylibPath = state.extraDylibPath
            self.cleanTraces = state.cleanTraces
            let resolvedIdentity: MachineIdentity
            if let draft = state.draftIdentity {
                resolvedIdentity = draft
            } else if let active = state.activeSpoof {
                resolvedIdentity = active.identity
            } else {
                resolvedIdentity = IdentityGenerator.newIdentity()
            }
            self.draftIdentity = resolvedIdentity
            self.advancedHardwareEnabled = state.advancedHardwareEnabled ?? !HardwareCatalog.isAppleDefaultHardware(resolvedIdentity.hardware)
        } else {
            self.activeSpoof = nil
            self.extraDylibPath = Self.detectedExtraDylibPath() ?? ""
            self.cleanTraces = false
            self.draftIdentity = IdentityGenerator.newIdentity()
            self.advancedHardwareEnabled = false
        }

        self.accounts = []
        self.cookieKey = AccountCrypto.loadOrCreateKey(at: paths.cookieKeyFile)
        let loadedAccounts = Self.loadAccounts(from: paths.accountsFile, key: self.cookieKey)
        self.accounts = loadedAccounts.accounts
        let needsStateSave: Bool
        if let state = loadedState, state.advancedHardwareEnabled != nil {
            needsStateSave = false
        } else {
            needsStateSave = true
        }
        if needsStateSave {
            saveState()
        }
        if loadedAccounts.needsSave {
            saveAccounts()
        }
        if loadedAccounts.hadDecryptError {
            showBanner("Some saved account cookies couldn't be decrypted. Re-import those accounts.", kind: .error)
        }
        refreshStatus()
        checkBootRevert()
    }

    // MARK: - Persistence

    func saveState() {
        let state = PersistedState(
            activeSpoof: activeSpoof,
            extraDylibPath: extraDylibPath,
            cleanTraces: cleanTraces,
            draftIdentity: draftIdentity,
            advancedHardwareEnabled: advancedHardwareEnabled
        )
        do {
            let data = try Self.encoder.encode(state)
            try data.write(to: paths.stateFile, options: .atomic)
            try? fm.setAttributes([.posixPermissions: 0o600], ofItemAtPath: paths.stateFile.path)
        } catch {
            showBanner("Couldn't save Wraith Spoofer settings: \(error.localizedDescription)", kind: .error)
        }
    }

    private func encryptionKey() -> SymmetricKey? {
        if let key = cookieKey { return key }
        let key = AccountCrypto.loadOrCreateKey(at: paths.cookieKeyFile)
        cookieKey = key
        return key
    }

    private func saveAccounts() {
        do {
            guard let key = encryptionKey() else {
                showBanner("Couldn't create the account encryption key.", kind: .error)
                return
            }
            var stored: [StoredRobloxAccount] = []
            for account in accounts {
                guard let encrypted = AccountCrypto.encrypt(account.cookie, key: key) else {
                    throw AccountCryptoError.encryptFailed
                }
                stored.append(StoredRobloxAccount(
                    id: account.id,
                    username: account.username,
                    displayName: account.displayName,
                    cookieEnc: encrypted,
                    cookie: nil,
                    avatarFile: account.avatarFile,
                    addedAt: account.addedAt,
                    lastJoinedAt: account.lastJoinedAt
                ))
            }
            let data = try Self.encoder.encode(stored)
            try data.write(to: paths.accountsFile, options: .atomic)
            try? fm.setAttributes([.posixPermissions: 0o600], ofItemAtPath: paths.accountsFile.path)
        } catch {
            showBanner("Couldn't save accounts: \(error.localizedDescription)", kind: .error)
        }
    }

    private static func loadAccounts(from url: URL, key: SymmetricKey?) -> (accounts: [RobloxAccount], needsSave: Bool, hadDecryptError: Bool) {
        guard let data = try? Data(contentsOf: url),
              let stored = try? decoder.decode([StoredRobloxAccount].self, from: data) else {
            return ([], false, false)
        }
        var accounts: [RobloxAccount] = []
        var needsSave = false
        var hadDecryptError = false
        for entry in stored {
            var cookie = ""
            if let encrypted = entry.cookieEnc {
                if let key = key, let plain = AccountCrypto.decrypt(encrypted, key: key) {
                    cookie = plain
                } else {
                    hadDecryptError = true
                }
            }
            if let legacyCookie = entry.cookie {
                needsSave = true
                if cookie.isEmpty { cookie = legacyCookie }
            }
            accounts.append(RobloxAccount(
                id: entry.id,
                username: entry.username,
                displayName: entry.displayName,
                cookie: cookie,
                avatarFile: entry.avatarFile,
                addedAt: entry.addedAt,
                lastJoinedAt: entry.lastJoinedAt
            ))
        }
        return (accounts, needsSave, hadDecryptError)
    }

    func setCleanTraces(_ value: Bool) {
        guard cleanTraces != value else { return }
        cleanTraces = value
        saveState()
    }

    func setExtraDylibPath(_ path: String) {
        extraDylibPath = path
        saveState()
    }

    func setAdvancedHardwareEnabled(_ value: Bool) {
        guard advancedHardwareEnabled != value else { return }
        advancedHardwareEnabled = value
        saveState()
    }

    // MARK: - Banners

    func showBanner(_ text: String, kind: Banner.Kind) {
        let item = Banner(id: UUID(), kind: kind, text: text)
        banner = item
        guard kind != .error else { return }
        Task { [weak self] in
            try? await Task.sleep(nanoseconds: 6_000_000_000)
            if self?.banner?.id == item.id {
                self?.banner = nil
            }
        }
    }

    func dismissBanner() {
        banner = nil
    }

    // MARK: - Derived state

    var hasActiveSpoof: Bool { activeSpoof != nil }

    var isJoiningAccount: Bool { joiningAccountID != nil }

    /// The identity shown and edited in the Spoof tab: the live spoof when
    /// one is active, otherwise the randomized values that Start Spoof will use.
    var editableIdentity: MachineIdentity { activeSpoof?.identity ?? draftIdentity }

    func applyIdentityEdits(_ edited: MachineIdentity) {
        var normalized = IdentityGenerator.normalized(edited)
        let current = editableIdentity
        normalized.id = current.id
        normalized.createdAt = current.createdAt
        if activeSpoof != nil {
            activeSpoof?.identity = normalized
        }
        draftIdentity = normalized
        saveState()
    }

    func applyCustomization(identity edited: MachineIdentity, advancedHardwareEnabled advanced: Bool) {
        var normalized = IdentityGenerator.normalized(edited)
        let current = editableIdentity
        normalized.id = current.id
        normalized.createdAt = current.createdAt
        if activeSpoof != nil {
            activeSpoof?.identity = normalized
        }
        draftIdentity = normalized
        advancedHardwareEnabled = advanced
        saveState()
    }

    var extraDylibExists: Bool {
        let path = extraDylibPath.trimmingCharacters(in: .whitespacesAndNewlines)
        return path.isEmpty || fm.fileExists(atPath: path)
    }

    static func detectedExtraDylibPath() -> String? {
        guard let appURL = SystemProbe.robloxAppURL() else { return nil }
        let path = appURL.appendingPathComponent("Contents/Resources/libOpiumwareNative.dylib").path
        return FileManager.default.fileExists(atPath: path) ? path : nil
    }

    var hasDetectedExtraDylib: Bool { Self.detectedExtraDylibPath() != nil }

    var activeEvidence: InjectionEvidence? {
        if case .runningSpoofed(_, let sessionID, let evidence) = status,
           sessionID == activeSpoof?.identity.id {
            return evidence
        }
        return nil
    }

    var isSpoofedRobloxRunning: Bool { activeEvidence != nil }

    private var dylibURL: URL? {
        if let resources = Bundle.main.resourceURL {
            let candidate = resources.appendingPathComponent("WraithSpoofer.dylib")
            if fm.fileExists(atPath: candidate.path) { return candidate }
        }
        if let executable = Bundle.main.executableURL {
            let candidate = executable.deletingLastPathComponent().appendingPathComponent("WraithSpoofer.dylib")
            if fm.fileExists(atPath: candidate.path) { return candidate }
        }
        return nil
    }

    // MARK: - Boot detection

    private func checkBootRevert() {
        guard let active = activeSpoof else { return }
        let boot = SystemProbe.bootUUID()
        guard !active.bootUUID.isEmpty, !boot.isEmpty, active.bootUUID != boot else { return }

        var message = "Your previous spoof ended after the restart."
        if active.cleanedTraces, let name = active.tracesBackupName, dataStore.backupExists(name) {
            do {
                let result = try dataStore.restore(name: name)
                message = result.warnings.isEmpty
                    ? "Your previous spoof ended after the restart. Your original Roblox data is back."
                    : "Your previous spoof ended after the restart. Roblox data was restored with warnings."
            } catch {
                message = "Your previous spoof ended after the restart. The Roblox data backup is still kept."
            }
        }
        activeSpoof = nil
        draftIdentity = IdentityGenerator.reroll(draftIdentity)
        saveState()
        showBanner(message, kind: .info)
    }

    // MARK: - Spoof flow

    func startSpoofFlow() async {
        guard flow == nil, !isBusy, !isLaunching else { return }
        showSpoofWarning = false
        isBusy = true
        banner = nil
        defer { isBusy = false }

        let advancedEnabled = advancedHardwareEnabled
        let battery = hasBattery
        if let error = IdentityValidator.firstError(for: draftIdentity, advanced: advancedEnabled, hasBattery: battery) {
            flow = FlowState(
                kind: .spoof,
                title: "Spoofing this Mac",
                phase: .failed,
                progress: 0,
                logs: [],
                errorMessage: "A spoofable value is invalid. Open Customize Value and fix it: \(error)"
            )
            return
        }

        let previous = activeSpoof
        let willClean = cleanTraces
        let baseSteps = 11 + (battery ? 1 : 0) + (advancedEnabled ? (4 + (battery ? 1 : 0)) : 0)
        let totalSteps = baseSteps + (previous != nil ? 1 : 0) + (willClean ? 1 : 0)
        var completed = 0

        flow = FlowState(kind: .spoof, title: "Spoofing this Mac", phase: .running, progress: 0.03, logs: [], errorMessage: nil)

        do {
            flowBegin("Closing Roblox processes…")
            if !(await terminateRoblox()) {
                throw FlowError("Couldn't close every Roblox process. Quit Roblox and try again.")
            }
            completed += 1
            flowDone(detail: "All Roblox processes closed", progress: Double(completed) / Double(totalSteps))
            await pace()

            if let previous = previous {
                flowBegin("Clearing previous spoof…")
                await pace(160)
                var detail = "Old identity cleared"
                if previous.cleanedTraces, let backupName = previous.tracesBackupName, dataStore.backupExists(backupName) {
                    let result = try dataStore.restore(name: backupName)
                    detail = result.warnings.isEmpty ? "Previous Roblox data restored" : "Roblox data restored with warnings"
                }
                activeSpoof = nil
                saveState()
                completed += 1
                flowDone(detail: detail, progress: Double(completed) / Double(totalSteps))
                await pace()
            }

            let identity = previous != nil ? IdentityGenerator.reroll(draftIdentity) : IdentityGenerator.normalized(draftIdentity)
            let hardware = identity.hardware
            let cpuBrand = HardwareCatalog.brandString(company: hardware.cpu.company, model: hardware.cpu.model)
            let gpuBrand = HardwareCatalog.brandString(company: hardware.gpu.company, model: hardware.gpu.model)

            flowBegin("Spoofing Machine GUID…")
            await pace()
            completed += 1
            flowDone(detail: identity.hardwareUUID, progress: Double(completed) / Double(totalSteps))
            await pace()

            flowBegin("Spoofing Serial Number…")
            await pace()
            completed += 1
            flowDone(detail: identity.serial, progress: Double(completed) / Double(totalSteps))
            await pace()

            flowBegin("Spoofing MAC Address…")
            await pace()
            completed += 1
            flowDone(detail: "\(identity.macAddress) · \(realInfo.interfaceName)", progress: Double(completed) / Double(totalSteps))
            await pace()

            flowBegin("Spoofing Hostname…")
            await pace()
            completed += 1
            flowDone(detail: identity.hostname, progress: Double(completed) / Double(totalSteps))
            await pace()

            flowBegin("Spoofing Mac Model…")
            await pace()
            completed += 1
            flowDone(detail: identity.modelIdentifier, progress: Double(completed) / Double(totalSteps))
            await pace()

            if advancedEnabled {
                flowBegin("Spoofing CPU Model…")
                await pace()
                completed += 1
                flowDone(detail: cpuBrand, progress: Double(completed) / Double(totalSteps))
                await pace()
            }

            flowBegin("Spoofing CPU Serial Number…")
            await pace()
            completed += 1
            flowDone(detail: hardware.cpu.serial, progress: Double(completed) / Double(totalSteps))
            await pace()

            if advancedEnabled {
                flowBegin("Spoofing GPU Model…")
                await pace()
                completed += 1
                flowDone(detail: gpuBrand, progress: Double(completed) / Double(totalSteps))
                await pace()
            }

            flowBegin("Spoofing GPU Serial Number…")
            await pace()
            completed += 1
            flowDone(detail: hardware.gpu.serial, progress: Double(completed) / Double(totalSteps))
            await pace()

            flowBegin("Spoofing RAM Serial Number…")
            await pace()
            completed += 1
            flowDone(detail: hardware.ram.serial, progress: Double(completed) / Double(totalSteps))
            await pace()

            if advancedEnabled {
                flowBegin("Spoofing RAM Company…")
                await pace()
                completed += 1
                flowDone(detail: "\(hardware.ram.company) · \(hardware.ram.model) · \(hardware.ramSizeGB) GB", progress: Double(completed) / Double(totalSteps))
                await pace()
            }

            flowBegin("Spoofing SSD Serial Number…")
            await pace()
            completed += 1
            flowDone(detail: hardware.ssd.serial, progress: Double(completed) / Double(totalSteps))
            await pace()

            if advancedEnabled {
                flowBegin("Spoofing SSD Company…")
                await pace()
                completed += 1
                flowDone(detail: "\(hardware.ssd.company) · \(hardware.ssd.model)", progress: Double(completed) / Double(totalSteps))
                await pace()
            }

            if battery {
                flowBegin("Spoofing Battery Serial Number…")
                await pace()
                completed += 1
                flowDone(detail: hardware.battery.serial, progress: Double(completed) / Double(totalSteps))
                await pace()
            }

            if advancedEnabled && battery {
                flowBegin("Spoofing Battery Company…")
                await pace()
                completed += 1
                flowDone(detail: "\(hardware.battery.company) · \(hardware.battery.model)", progress: Double(completed) / Double(totalSteps))
                await pace()
            }

            var backupName: String?
            if willClean {
                flowBegin("Cleaning Roblox traces…")
                await pace(160)
                let result = try dataStore.backupAndClear()
                backupName = result.name
                let itemWord = result.movedCount == 1 ? "item" : "items"
                var detail = "\(result.movedCount) \(itemWord) moved to backup"
                if !result.warnings.isEmpty { detail += " (with warnings)" }
                completed += 1
                flowDone(detail: detail, progress: Double(completed) / Double(totalSteps))
                await pace()
            }

            flowBegin("Finalizing spoof profile…")
            await pace(230)
            activeSpoof = ActiveSpoof(
                identity: identity,
                bootUUID: SystemProbe.bootUUID(),
                startedAt: Date(),
                cleanedTraces: willClean,
                tracesBackupName: backupName,
                interfaceName: realInfo.interfaceName
            )
            draftIdentity = identity
            saveState()
            completed += 1
            flowDone(detail: "Active until restart or Revert", progress: 1.0)
            await pace(320)
            mutateFlow {
                $0.phase = .success
                $0.progress = 1.0
            }
        } catch {
            flowFail(error)
        }
    }

    func startRevertFlow() async {
        guard flow == nil, !isBusy, !isLaunching, let active = activeSpoof else { return }
        isBusy = true
        banner = nil
        defer { isBusy = false }

        let hasCleanupStep = active.cleanedTraces && active.tracesBackupName != nil
        let totalSteps = 2 + (hasCleanupStep ? 1 : 0)
        var completed = 0

        flow = FlowState(kind: .revert, title: "Reverting changes", phase: .running, progress: 0.05, logs: [], errorMessage: nil)

        do {
            flowBegin("Closing Roblox processes…")
            if !(await terminateRoblox()) {
                throw FlowError("Couldn't close every Roblox process. Quit Roblox and try again.")
            }
            completed += 1
            flowDone(detail: "All Roblox processes closed", progress: Double(completed) / Double(totalSteps))
            await pace()

            if hasCleanupStep, let name = active.tracesBackupName {
                flowBegin("Restoring Roblox data…")
                await pace(160)
                var detail = "No backup found; skipped"
                if dataStore.backupExists(name) {
                    let result = try dataStore.restore(name: name)
                    detail = result.warnings.isEmpty ? "Pre-spoof data restored" : "Restored with warnings"
                }
                completed += 1
                flowDone(detail: detail, progress: Double(completed) / Double(totalSteps))
                await pace()
            }

            flowBegin("Restoring real machine values…")
            await pace(200)
            activeSpoof = nil
            draftIdentity = IdentityGenerator.reroll(draftIdentity)
            saveState()
            completed += 1
            flowDone(detail: "Original values are active", progress: 1.0)
            await pace(320)
            flow = nil
            showBanner(
                hasCleanupStep ? "Spoof reverted. Your real values and Roblox data are back." : "Spoof reverted. Your real machine values are back.",
                kind: .success
            )
        } catch {
            flowFail(error)
        }
    }

    func dismissFlow() {
        guard let current = flow else { return }
        if current.phase == .failed || (current.kind == .spoof && current.phase == .success) {
            flow = nil
        }
    }

    private func mutateFlow(_ body: (inout FlowState) -> Void) {
        guard var current = flow else { return }
        body(&current)
        flow = current
    }

    private func flowBegin(_ text: String) {
        mutateFlow {
            $0.logs.append(FlowLogItem(id: UUID(), text: text, detail: nil, state: .running))
        }
    }

    private func flowDone(detail: String? = nil, progress: Double) {
        mutateFlow {
            if let index = $0.logs.indices.last {
                $0.logs[index].state = .done
                if let detail = detail { $0.logs[index].detail = detail }
            }
            $0.progress = progress
        }
    }

    private func flowFail(_ error: Error) {
        let message = (error as? LocalizedError)?.errorDescription ?? error.localizedDescription
        mutateFlow {
            if let index = $0.logs.indices.last, $0.logs[index].state == .running {
                $0.logs[index].state = .failed
                if $0.logs[index].detail == nil { $0.logs[index].detail = message }
            }
            $0.phase = .failed
            $0.errorMessage = message
        }
    }

    private func pace(_ milliseconds: UInt64 = 150) async {
        try? await Task.sleep(nanoseconds: milliseconds * 1_000_000)
    }

    // MARK: - Launching Roblox

    /// Force-kills every Roblox process (player, tray/menu bar helper, crash
    /// handler, installer) and waits for them to be gone before a launch.
    func terminateRoblox() async -> Bool {
        if SystemProbe.runningRobloxApps().isEmpty && SystemProbe.robloxProcessPIDs().isEmpty { return true }
        SystemProbe.forceKillRobloxProcesses()
        for _ in 0..<40 {
            if SystemProbe.runningRobloxApps().isEmpty && SystemProbe.robloxProcessPIDs().isEmpty { return true }
            await pace(50)
        }
        SystemProbe.forceKillRobloxProcesses()
        for _ in 0..<20 {
            if SystemProbe.runningRobloxApps().isEmpty && SystemProbe.robloxProcessPIDs().isEmpty { return true }
            await pace(50)
        }
        return SystemProbe.runningRobloxApps().isEmpty && SystemProbe.robloxProcessPIDs().isEmpty
    }

    func launchEnvironmentPairs(identity: MachineIdentity?, interface: String, dylib: URL, cookie: String?) -> [(String, String)] {
        var injected = [dylib.path]
        let extra = extraDylibPath.trimmingCharacters(in: .whitespacesAndNewlines)
        if !extra.isEmpty, fm.fileExists(atPath: extra) {
            injected.append(extra)
        }

        var pairs: [(String, String)] = [
            ("DYLD_INSERT_LIBRARIES", injected.joined(separator: ":")),
            ("WRAITH_LOG", paths.logFile.path),
            ("WRAITH_SESSION", paths.sessionFile.path)
        ]

        if let identity = identity {
            let hardware = identity.hardware
            pairs.append(contentsOf: [
                ("WRAITH_UUID", identity.hardwareUUID),
                ("WRAITH_SERIAL", identity.serial),
                ("WRAITH_MODEL", identity.modelIdentifier),
                ("WRAITH_MAC", identity.macAddress),
                ("WRAITH_IF", interface),
                ("WRAITH_HOSTNAME", identity.hostname),
                ("WRAITH_ID", identity.id),
                ("WRAITH_CPU_SERIAL", hardware.cpu.serial),
                ("WRAITH_GPU_SERIAL", hardware.gpu.serial),
                ("WRAITH_RAM_SERIAL", hardware.ram.serial),
                ("WRAITH_SSD_SERIAL", hardware.ssd.serial)
            ])
            if hasBattery {
                pairs.append(("WRAITH_BATTERY_SERIAL", hardware.battery.serial))
            }
            if advancedHardwareEnabled {
                let ramBytes = UInt64(max(0, hardware.ramSizeGB)) * 1024 * 1024 * 1024
                pairs.append(contentsOf: [
                    ("WRAITH_CPU_MODEL", HardwareCatalog.brandString(company: hardware.cpu.company, model: hardware.cpu.model)),
                    ("WRAITH_CPU_COMPANY", hardware.cpu.company),
                    ("WRAITH_GPU_MODEL", HardwareCatalog.brandString(company: hardware.gpu.company, model: hardware.gpu.model)),
                    ("WRAITH_GPU_COMPANY", hardware.gpu.company),
                    ("WRAITH_RAM_BYTES", String(ramBytes)),
                    ("WRAITH_RAM_MODEL", hardware.ram.model),
                    ("WRAITH_RAM_COMPANY", hardware.ram.company),
                    ("WRAITH_SSD_MODEL", hardware.ssd.model),
                    ("WRAITH_SSD_COMPANY", hardware.ssd.company)
                ])
                if hasBattery {
                    pairs.append(contentsOf: [
                        ("WRAITH_BATTERY_MODEL", hardware.battery.model),
                        ("WRAITH_BATTERY_COMPANY", hardware.battery.company)
                    ])
                }
            }
        }

        if let cookie = cookie, !cookie.isEmpty {
            pairs.append(("WRAITH_COOKIE", cookie))
        }
        return pairs
    }

    /// Roblox ships with the hardened runtime. dyld ignores DYLD_INSERT_LIBRARIES
    /// in such a process unless the executable carries the dyld-environment and
    /// library-validation entitlements, and a Roblox install/update replaces any
    /// signature Wraith applied. Re-sign Roblox in place when they are missing
    /// so the injected dylib (spoof values and account cookie) actually loads.
    private func prepareRobloxForInjection(appURL: URL) throws {
        if !SystemProbe.robloxNeedsInjectionResign(appURL) { return }
        let appName = appURL.lastPathComponent

        let plist = """
        <?xml version="1.0" encoding="UTF-8"?>
        <!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
        <plist version="1.0"><dict>
        <key>com.apple.security.cs.allow-jit</key><true/>
        <key>com.apple.security.cs.allow-unsigned-executable-memory</key><true/>
        <key>com.apple.security.cs.allow-dyld-environment-variables</key><true/>
        <key>com.apple.security.cs.disable-library-validation</key><true/>
        <key>com.apple.security.cs.disable-executable-page-protection</key><true/>
        <key>com.apple.security.device.audio-input</key><true/>
        <key>com.apple.security.device.camera</key><true/>
        </dict></plist>
        """
        let plistURL = paths.robloxEntitlementsFile
        do {
            try plist.write(to: plistURL, atomically: true, encoding: .utf8)
            try fm.setAttributes([.posixPermissions: 0o600], ofItemAtPath: plistURL.path)
        } catch {
            throw FlowError("Couldn't write the Roblox signing entitlements: \(error.localizedDescription)")
        }

        func sign(deep: Bool) -> SystemProbe.CommandResult? {
            var args = ["--force", "--sign", "-", "--options", "runtime",
                        "--entitlements", plistURL.path]
            if deep { args.append("--deep") }
            args.append(appURL.path)
            return SystemProbe.runCommandResult("/usr/bin/codesign", args)
        }

        var result = sign(deep: false)
        if result?.status != 0 || !SystemProbe.robloxHasInjectionEntitlements(appURL) {
            result = sign(deep: true)
        }
        guard result?.status == 0, SystemProbe.robloxHasInjectionEntitlements(appURL) else {
            let detail = (result?.error ?? result?.output ?? "").trimmingCharacters(in: .whitespacesAndNewlines)
            let permissionHint = detail.localizedCaseInsensitiveContains("not permitted")
                ? " macOS blocked the change — allow Wraith Spoofer in System Settings → Privacy & Security → App Management, then try again."
                : ""
            throw FlowError("Wraith needs to re-sign \(appName) once so it can inject its dylib, but codesign failed" +
                            (detail.isEmpty ? "." : ": \(detail)") + permissionHint)
        }
    }

    /// Opens Roblox on its normal home screen through LaunchServices so macOS
    /// keeps Roblox's own privacy permissions (microphone/camera) instead of
    /// attributing them to Wraith Spoofer. With an identity it runs with the
    /// spoofed machine values; with a cookie the injected dylib signs Roblox
    /// in as that saved account. No join link is used.
    private func launchRobloxHome(identity: MachineIdentity?, cookie: String?) async throws {
        guard let appURL = SystemProbe.robloxAppURL() else {
            throw FlowError("Roblox isn't installed. Install Roblox Player first.")
        }
        let executable = appURL.appendingPathComponent("Contents/MacOS/RobloxPlayer")
        guard fm.isExecutableFile(atPath: executable.path) else {
            throw FlowError("The Roblox app is missing its RobloxPlayer executable.")
        }
        guard let dylib = dylibURL else {
            throw FlowError("WraithSpoofer.dylib is missing from the app bundle. Rebuild with build.sh.")
        }
        if !SystemProbe.runningRobloxApps().isEmpty || !SystemProbe.robloxProcessPIDs().isEmpty {
            if !(await terminateRoblox()) {
                throw FlowError("Couldn't close the running copy of Roblox. Quit it manually and try again.")
            }
        }
        try prepareRobloxForInjection(appURL: appURL)

        try? fm.removeItem(at: paths.sessionFile)
        try? fm.removeItem(at: paths.logFile)

        let interface = activeSpoof?.interfaceName ?? realInfo.interfaceName
        let pairs = launchEnvironmentPairs(identity: identity, interface: interface, dylib: dylib, cookie: cookie)

        var arguments = ["-n"]
        for (key, value) in pairs {
            arguments.append(contentsOf: ["--env", "\(key)=\(value)"])
        }
        arguments.append(contentsOf: ["-a", appURL.path])

        fm.createFile(atPath: paths.launchErrorLog.path, contents: nil, attributes: [.posixPermissions: 0o600])
        let errorHandle = try? FileHandle(forWritingTo: paths.launchErrorLog)
        let open = Process()
        open.executableURL = URL(fileURLWithPath: "/usr/bin/open")
        open.arguments = arguments
        open.standardOutput = FileHandle.nullDevice
        open.standardError = errorHandle ?? FileHandle.nullDevice
        do {
            try open.run()
        } catch {
            try? errorHandle?.close()
            throw FlowError("Couldn't launch Roblox: \(error.localizedDescription)")
        }
        open.waitUntilExit()
        try? errorHandle?.close()
        if open.terminationStatus != 0 {
            let details = (try? String(contentsOf: paths.launchErrorLog, encoding: .utf8))?
                .split(separator: "\n")
                .suffix(4)
                .joined(separator: "\n") ?? ""
            throw FlowError("Couldn't launch Roblox." + (details.isEmpty ? "" : "\n\n\(details)"))
        }

        var launchedApp: NSRunningApplication?
        for _ in 0..<30 {
            if let candidate = SystemProbe.runningRobloxApps().first(where: { !$0.isTerminated }) {
                launchedApp = candidate
                break
            }
            try? await Task.sleep(nanoseconds: 200_000_000)
        }
        guard let app = launchedApp else {
            let details = (try? String(contentsOf: paths.launchErrorLog, encoding: .utf8))?
                .split(separator: "\n")
                .suffix(4)
                .joined(separator: "\n") ?? ""
            throw FlowError("Roblox didn't start." + (details.isEmpty ? "" : "\n\n\(details)"))
        }

        try? await Task.sleep(nanoseconds: 1_000_000_000)
        if app.isTerminated || SystemProbe.runningRobloxApps().isEmpty {
            let details = (try? String(contentsOf: paths.launchErrorLog, encoding: .utf8))?
                .split(separator: "\n")
                .suffix(4)
                .joined(separator: "\n") ?? ""
            throw FlowError("Roblox exited right after launch." + (details.isEmpty ? "" : "\n\n\(details)"))
        }
        if let running = NSRunningApplication(processIdentifier: app.processIdentifier), !running.isTerminated {
            running.activate(options: [.activateAllWindows])
        }
        refreshStatus()
    }

    /// Launch buttons after a spoof ask which saved account to open Roblox as;
    /// with no saved accounts they launch straight away.
    func requestSpoofedLaunch() {
        guard !isLaunching, !isBusy, joiningAccountID == nil else { return }
        if accounts.isEmpty {
            Task { await launchSpoofedRoblox() }
        } else {
            showLaunchAccountPicker = true
        }
    }

    func launchSpoofedRoblox() async {
        guard let active = activeSpoof, !isLaunching, !isBusy else { return }
        banner = nil
        isLaunching = true
        defer { isLaunching = false }
        do {
            try await launchRobloxHome(identity: active.identity, cookie: nil)
            if flow?.kind == .spoof { flow = nil }
        } catch {
            if flow?.kind == .spoof { flow = nil }
            showBanner((error as? LocalizedError)?.errorDescription ?? error.localizedDescription, kind: .error)
        }
    }

    // MARK: - Accounts

    func importAccount(cookieRaw: String) async throws -> RobloxAccount {
        guard let cookie = AccountService.normalizeCookie(cookieRaw) else {
            throw AccountServiceError.invalidCookie
        }
        let profile = try await AccountService.fetchProfile(cookie: cookie)
        let avatarData = await AccountService.fetchAvatarData(userId: profile.id)

        var savedAvatarFile: String?
        if let avatarData = avatarData {
            paths.ensureDirectories()
            let filename = "\(profile.id).png"
            let destination = paths.avatarsDir.appendingPathComponent(filename)
            do {
                try avatarData.write(to: destination, options: .atomic)
                savedAvatarFile = filename
            } catch {
                savedAvatarFile = nil
            }
        }

        if let index = accounts.firstIndex(where: { $0.id == profile.id }) {
            accounts[index].username = profile.username
            accounts[index].displayName = profile.displayName
            accounts[index].cookie = cookie
            if let file = savedAvatarFile { accounts[index].avatarFile = file }
        } else {
            accounts.append(RobloxAccount(
                id: profile.id,
                username: profile.username,
                displayName: profile.displayName,
                cookie: cookie,
                avatarFile: savedAvatarFile,
                addedAt: Date(),
                lastJoinedAt: nil
            ))
        }
        saveAccounts()
        guard let account = accounts.first(where: { $0.id == profile.id }) else {
            throw AccountServiceError.api("The account could not be saved.")
        }
        return account
    }

    func removeAccount(_ account: RobloxAccount) {
        accounts.removeAll { $0.id == account.id }
        if let file = account.avatarFile {
            try? fm.removeItem(at: paths.avatarsDir.appendingPathComponent(file))
        }
        saveAccounts()
    }

    func avatarURL(for account: RobloxAccount) -> URL? {
        guard let file = account.avatarFile else { return nil }
        let url = paths.avatarsDir.appendingPathComponent(file)
        return fm.fileExists(atPath: url.path) ? url : nil
    }

    /// Opens Roblox on its normal home screen already signed in as the saved
    /// account (cookie injected by the dylib), using the active spoof when one
    /// is running. Never uses a roblox-player join link.
    func joinWithAccount(_ account: RobloxAccount) async {
        guard !isLaunching, !isBusy, joiningAccountID == nil else { return }
        banner = nil
        guard !account.cookie.isEmpty else {
            showBanner("This account has no saved cookie. Re-import it and try again.", kind: .error)
            return
        }
        isLaunching = true
        joiningAccountID = account.id
        defer {
            isLaunching = false
            joiningAccountID = nil
        }
        do {
            try await launchRobloxHome(identity: activeSpoof?.identity, cookie: account.cookie)
            if let index = accounts.firstIndex(where: { $0.id == account.id }) {
                accounts[index].lastJoinedAt = Date()
                saveAccounts()
            }
            if flow?.kind == .spoof { flow = nil }
            if activeSpoof != nil {
                showBanner("Roblox opened as \(account.displayName) — home screen with your spoofed identity.", kind: .success)
            } else {
                showBanner("Roblox opened as \(account.displayName). Start a spoof first to launch with a new identity.", kind: .info)
            }
        } catch {
            if flow?.kind == .spoof { flow = nil }
            showBanner((error as? LocalizedError)?.errorDescription ?? error.localizedDescription, kind: .error)
        }
    }

    // MARK: - Status

    func refreshStatus() {
        let runningPids = Set(SystemProbe.runningRobloxApps().map { $0.processIdentifier })

        let newStatus: RobloxStatus
        let evidence: InjectionEvidence
        if let session = readSession(), runningPids.contains(session.pid) {
            evidence = SessionLog.evidence(pid: session.pid, logURL: paths.logFile)
            newStatus = .runningSpoofed(pid: session.pid, sessionID: session.id, evidence: evidence)
        } else {
            evidence = SessionLog.evidence(pid: nil, logURL: paths.logFile)
            newStatus = runningPids.isEmpty ? .notRunning : .runningUnspoofed
        }
        let newEvidence = (evidence.hasAnyHit || evidence.rebindPatched != nil) ? evidence : nil

        if newStatus != status { status = newStatus }
        if newEvidence != lastEvidence { lastEvidence = newEvidence }
    }

    func monitor() async {
        while !Task.isCancelled {
            if !isPreview { refreshStatus() }
            try? await Task.sleep(nanoseconds: 900_000_000)
        }
    }

    private func readSession() -> ActiveSession? {
        guard let data = try? Data(contentsOf: paths.sessionFile) else { return nil }
        return try? JSONDecoder().decode(ActiveSession.self, from: data)
    }

    // MARK: - Files

    func revealDataFolder() {
        NSWorkspace.shared.activateFileViewerSelecting([paths.root])
    }

    func revealBackupsFolder() {
        paths.ensureDirectories()
        NSWorkspace.shared.open(paths.backupsDir)
    }
}
