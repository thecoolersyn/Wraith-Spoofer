import AppKit
import Darwin
import Foundation
import IOKit
import SystemConfiguration

enum SystemProbe {
    static func ioPlatformString(_ key: String) -> String? {
        let service = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("IOPlatformExpertDevice"))
        guard service != 0 else { return nil }
        defer { IOObjectRelease(service) }
        guard let value = IORegistryEntryCreateCFProperty(service, key as CFString, kCFAllocatorDefault, 0)?.takeRetainedValue() else {
            return nil
        }
        if let string = value as? String { return string }
        if let data = value as? Data {
            return String(data: data, encoding: .utf8)?.trimmingCharacters(in: .controlCharacters)
        }
        return nil
    }

    static func sysctlString(_ name: String) -> String? {
        var size = 0
        guard sysctlbyname(name, nil, &size, nil, 0) == 0, size > 0 else { return nil }
        var buffer = [CChar](repeating: 0, count: size)
        guard sysctlbyname(name, &buffer, &size, nil, 0) == 0 else { return nil }
        return String(cString: buffer)
    }

    static func bootUUID() -> String {
        sysctlString("kern.uuid") ?? ""
    }

    static func hasBattery() -> Bool {
        let classes = ["AppleSmartBattery", "AppleARMBattery", "ApplePMUBattery"]
        for className in classes {
            let service = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching(className))
            if service != 0 {
                IOObjectRelease(service)
                return true
            }
        }
        return false
    }

    static func primaryInterface() -> String {
        if let store = SCDynamicStoreCreate(nil, "WraithSpoofer" as CFString, nil, nil),
           let value = SCDynamicStoreCopyValue(store, "State:/Network/Global/IPv4" as CFString) as? [String: Any],
           let interface = value["PrimaryInterface"] as? String,
           !interface.isEmpty {
            return interface
        }
        if let output = runCommand("/sbin/route", ["-n", "get", "default"]) {
            for line in output.split(separator: "\n") {
                let trimmed = line.trimmingCharacters(in: .whitespaces)
                if trimmed.hasPrefix("interface:") {
                    let name = trimmed.replacingOccurrences(of: "interface:", with: "").trimmingCharacters(in: .whitespaces)
                    if !name.isEmpty { return name }
                }
            }
        }
        return "en0"
    }

    static func macAddress(forInterface name: String) -> String? {
        if let mac = getifaddrsMAC(name), mac != "02:00:00:00:00:00", mac != "00:00:00:00:00:00" {
            return mac
        }
        return ifconfigMAC(name)
    }

    static func getifaddrsMAC(_ name: String) -> String? {
        var list: UnsafeMutablePointer<ifaddrs>?
        guard getifaddrs(&list) == 0, let first = list else { return nil }
        defer { freeifaddrs(list) }

        var cursor: UnsafeMutablePointer<ifaddrs>? = first
        while let current = cursor {
            let entry = current.pointee
            cursor = entry.ifa_next
            guard let addr = entry.ifa_addr, let namePtr = entry.ifa_name else { continue }
            guard String(cString: namePtr) == name else { continue }
            guard addr.pointee.sa_family == UInt8(AF_LINK) else { continue }
            let sdlPtr = UnsafeRawPointer(addr).assumingMemoryBound(to: sockaddr_dl.self)
            let sdl = sdlPtr.pointee
            guard sdl.sdl_type == 6, sdl.sdl_alen >= 6 else { continue } // 6 == IFT_ETHER
            var data = sdl.sdl_data
            let bytes: [UInt8] = withUnsafeBytes(of: &data) { raw in
                let start = Int(sdl.sdl_nlen)
                guard start + 6 <= raw.count else { return [] }
                return Array(raw[start..<(start + 6)])
            }
            guard bytes.count == 6 else { continue }
            return bytes.map { String(format: "%02x", $0) }.joined(separator: ":")
        }
        return nil
    }

    static func ifconfigMAC(_ name: String) -> String? {
        guard let output = runCommand("/sbin/ifconfig", [name]) else { return nil }
        for line in output.split(separator: "\n") {
            let parts = line.split(whereSeparator: { $0 == " " || $0 == "\t" })
            if parts.count >= 2, parts[0] == "ether" {
                return String(parts[1]).lowercased()
            }
        }
        return nil
    }

    static func hostName() -> String {
        var buffer = [CChar](repeating: 0, count: 256)
        if gethostname(&buffer, buffer.count) == 0 {
            return String(cString: buffer)
        }
        return ProcessInfo.processInfo.hostName
    }

    static func productName(modelIdentifier: String) -> String {
        if let output = runCommand("/usr/sbin/system_profiler", ["SPHardwareDataType"]) {
            for line in output.split(separator: "\n") {
                let trimmed = line.trimmingCharacters(in: .whitespaces)
                if trimmed.hasPrefix("Model Name:") {
                    let name = trimmed.replacingOccurrences(of: "Model Name:", with: "").trimmingCharacters(in: .whitespaces)
                    if !name.isEmpty { return name }
                }
            }
        }
        // Fallback for identifiers that spell out the family (Intel Macs).
        let lower = modelIdentifier.lowercased()
        if lower.contains("macbookpro") { return "MacBook Pro" }
        if lower.contains("macbookair") { return "MacBook Air" }
        if lower.contains("macbook") { return "MacBook" }
        if lower.contains("imac") { return "iMac" }
        if lower.contains("macmini") { return "Mac mini" }
        if lower.contains("macstudio") { return "Mac Studio" }
        if lower.contains("macpro") { return "Mac Pro" }
        return "Mac"
    }

    static func readRealInfo() -> RealMachineInfo {
        let model = sysctlString("hw.model") ?? "Mac"
        let interface = primaryInterface()
        return RealMachineInfo(
            modelIdentifier: model,
            modelName: productName(modelIdentifier: model),
            serial: ioPlatformString("IOPlatformSerialNumber") ?? "Unavailable",
            hardwareUUID: ioPlatformString("IOPlatformUUID") ?? "Unavailable",
            macAddress: macAddress(forInterface: interface) ?? "Unavailable",
            hostname: hostName(),
            interfaceName: interface
        )
    }

    static func robloxAppURL() -> URL? {
        if let url = NSWorkspace.shared.urlForApplication(withBundleIdentifier: "com.roblox.RobloxPlayer") {
            return url
        }
        let fm = FileManager.default
        let directories = [
            "/Applications",
            fm.homeDirectoryForCurrentUser.appendingPathComponent("Applications").path
        ]
        var candidates: [String] = []
        for dir in directories {
            candidates.append(dir + "/Roblox.app")
            candidates.append(dir + "/RobloxPlayer.app")
            if let entries = try? fm.contentsOfDirectory(atPath: dir) {
                for name in entries where name.hasSuffix(".app") && name.lowercased().contains("roblox") {
                    candidates.append(dir + "/" + name)
                }
            }
        }
        for path in candidates {
            if fm.isExecutableFile(atPath: path + "/Contents/MacOS/RobloxPlayer") {
                return URL(fileURLWithPath: path)
            }
        }
        return nil
    }

    /// Matches every helper inside a Roblox install (player, menu bar, crash
    /// handler, installer) so a launch can clear the whole app first.
    static func isRobloxProcessPath(_ path: String) -> Bool {
        let lower = path.lowercased()
        if lower.contains("/roblox.app/contents/") || lower.contains("/robloxplayer.app/contents/") {
            return true
        }
        let name = (path as NSString).lastPathComponent
        let names = ["RobloxPlayer", "RobloxMenuBar", "RobloxCrashHandler", "RobloxPlayerInstaller"]
        return names.contains(name) && lower.contains("/roblox")
    }

    /// PIDs of every running process that belongs to the Roblox app bundle.
    static func robloxProcessPIDs() -> [pid_t] {
        let estimate = proc_listallpids(nil, 0)
        guard estimate > 0 else { return [] }
        var pids = [pid_t](repeating: 0, count: Int(estimate) + 64)
        let count = pids.withUnsafeMutableBufferPointer { buffer -> Int32 in
            proc_listallpids(buffer.baseAddress, Int32(buffer.count * MemoryLayout<pid_t>.stride))
        }
        guard count > 0 else { return [] }
        let myPid = getpid()
        var result: [pid_t] = []
        var pathBuffer = [CChar](repeating: 0, count: 4096)
        for index in 0..<min(Int(count), pids.count) {
            let pid = pids[index]
            if pid <= 0 || pid == myPid { continue }
            let length = pathBuffer.withUnsafeMutableBufferPointer { buffer in
                proc_pidpath(pid, buffer.baseAddress, UInt32(buffer.count))
            }
            if length <= 0 { continue }
            if isRobloxProcessPath(String(cString: pathBuffer)) {
                result.append(pid)
            }
        }
        return result
    }

    /// Force-kills (SIGKILL) every Roblox process so a new launch starts clean
    /// with the injection environment instead of reusing a tray/background app.
    @discardableResult
    static func forceKillRobloxProcesses() -> Int {
        var killed = 0
        for pid in robloxProcessPIDs() where kill(pid, SIGKILL) == 0 {
            killed += 1
        }
        for app in NSWorkspace.shared.runningApplications where !app.isTerminated {
            if let bundleID = app.bundleIdentifier,
               bundleID.hasPrefix("com.roblox."),
               !bundleID.lowercased().contains("studio") {
                _ = app.forceTerminate()
            }
        }
        return killed
    }

    static func runningRobloxApps() -> [NSRunningApplication] {
        NSWorkspace.shared.runningApplications.filter { app in
            guard !app.isTerminated else { return false }
            if app.bundleIdentifier == "com.roblox.RobloxPlayer" { return true }
            if let path = app.executableURL?.path {
                return path.hasSuffix("/Contents/MacOS/RobloxPlayer")
            }
            return false
        }
    }

    static func runCommand(_ executable: String, _ arguments: [String], environment: [String: String]? = nil) -> String? {
        let process = Process()
        process.executableURL = URL(fileURLWithPath: executable)
        process.arguments = arguments
        if let environment = environment {
            process.environment = environment
        }
        let outPipe = Pipe()
        let errPipe = Pipe()
        process.standardOutput = outPipe
        process.standardError = errPipe
        do {
            try process.run()
        } catch {
            return nil
        }
        let data = outPipe.fileHandleForReading.readDataToEndOfFile()
        process.waitUntilExit()
        return String(data: data, encoding: .utf8)
    }

    struct CommandResult {
        let status: Int32
        let output: String
        let error: String
    }

    static func runCommandResult(_ executable: String, _ arguments: [String]) -> CommandResult? {
        let process = Process()
        process.executableURL = URL(fileURLWithPath: executable)
        process.arguments = arguments
        let outPipe = Pipe()
        let errPipe = Pipe()
        process.standardOutput = outPipe
        process.standardError = errPipe
        do {
            try process.run()
        } catch {
            return nil
        }
        let outData = outPipe.fileHandleForReading.readDataToEndOfFile()
        let errData = errPipe.fileHandleForReading.readDataToEndOfFile()
        process.waitUntilExit()
        return CommandResult(status: process.terminationStatus,
                             output: String(data: outData, encoding: .utf8) ?? "",
                             error: String(data: errData, encoding: .utf8) ?? "")
    }

    /// dyld ignores DYLD_INSERT_LIBRARIES in a hardened-runtime app unless the
    /// main executable carries these, and it refuses an ad-hoc dylib unless
    /// library validation is relaxed.
    static let robloxInjectionEntitlements = [
        "com.apple.security.cs.allow-dyld-environment-variables",
        "com.apple.security.cs.disable-library-validation"
    ]

    /// CodeDirectory flag bits (cs_blobs.h): forced/library-validation flags,
    /// restricted processes and the hardened runtime (CS_RUNTIME) all make
    /// dyld enforce the injection entitlements.
    private static let csForcedLibraryValidation: UInt32 = 0x10
    private static let csRestricted: UInt32 = 0x800
    private static let csRequireLibraryValidation: UInt32 = 0x2000
    private static let csRuntime: UInt32 = 0x10000

    /// Parses the `flags=0x...` value from `codesign -d --verbose=4` output.
    static func signatureFlags(from text: String) -> UInt32? {
        for rawLine in text.components(separatedBy: .newlines) {
            guard let range = rawLine.range(of: "flags=0x") else { continue }
            let hex = rawLine[range.upperBound...].prefix(while: { $0.isHexDigit })
            if !hex.isEmpty, let value = UInt32(hex, radix: 16) { return value }
        }
        return nil
    }

    static func signatureNeedsInjectionEntitlements(_ flags: UInt32) -> Bool {
        (flags & (csForcedLibraryValidation | csRestricted | csRequireLibraryValidation | csRuntime)) != 0
    }

    static func robloxSignatureFlags(_ appURL: URL) -> UInt32? {
        guard let result = runCommandResult("/usr/bin/codesign", ["-d", "--verbose=4", appURL.path]) else {
            return nil
        }
        return signatureFlags(from: result.output + "\n" + result.error)
    }

    static func hasInjectionEntitlements(in text: String) -> Bool {
        robloxInjectionEntitlements.allSatisfy { text.contains($0) }
    }

    static func robloxEntitlementsText(_ appURL: URL) -> String {
        guard let result = runCommandResult("/usr/bin/codesign", ["-d", "--entitlements", "-", appURL.path]) else {
            return ""
        }
        return result.output + "\n" + result.error
    }

    static func robloxHasInjectionEntitlements(_ appURL: URL) -> Bool {
        hasInjectionEntitlements(in: robloxEntitlementsText(appURL))
    }

    /// Roblox's updater writes an ad-hoc signature without the hardened runtime,
    /// which loads the dylib as-is: re-signing is only needed when the
    /// signature actually enforces library validation or the hardened runtime
    /// and the injection entitlements are missing. (Re-signing needs macOS App
    /// Management permission, so avoid it whenever it is not required.)
    static func robloxNeedsInjectionResign(_ appURL: URL) -> Bool {
        if robloxHasInjectionEntitlements(appURL) { return false }
        if let flags = robloxSignatureFlags(appURL), !signatureNeedsInjectionEntitlements(flags) {
            return false
        }
        return true
    }
}
