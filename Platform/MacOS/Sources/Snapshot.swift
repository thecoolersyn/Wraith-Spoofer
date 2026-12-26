import AppKit
import SwiftUI

/// Offscreen preview render used to check the layout:
/// `Wraith Spoofer --snapshot out.png [inactive|spoofed|spoofedRunning|confirm|running|success|revert|accounts|accountsEmpty|customize|customizeAdvanced|banner]`
@MainActor
enum Snapshot {
    static func render(to url: URL, scenario: String) -> Bool {
        let app = NSApplication.shared
        app.setActivationPolicy(.prohibited)
        app.appearance = NSAppearance(named: .darkAqua)

        let root = URL(fileURLWithPath: NSTemporaryDirectory())
            .appendingPathComponent("WraithSpooferSnapshot-\(UUID().uuidString)", isDirectory: true)
        let paths = AppPaths(root: root)
        defer { try? FileManager.default.removeItem(at: root) }

        let model = AppModel(paths: paths)
        model.isPreview = true
        var tab: SidebarTab = .spoof

        let demoHardware = HardwareCatalog.exampleHardware()
        let demoIdentity = MachineIdentity(
            id: "demo-identity",
            createdAt: Date(),
            serial: "H7K2M9QX4T",
            hardwareUUID: "9F3C2B7A-5D41-4E86-B0A2-7C1D5E9F4A63",
            macAddress: "3a:7f:22:19:c4:8b",
            hostname: "MacBook-Pro-7A3F",
            modelIdentifier: "Mac15,6",
            hardware: demoHardware
        )
        model.draftIdentity = demoIdentity
        let demoActive = ActiveSpoof(
            identity: demoIdentity,
            bootUUID: SystemProbe.bootUUID(),
            startedAt: Date(),
            cleanedTraces: true,
            tracesBackupName: nil,
            interfaceName: model.realInfo.interfaceName
        )
        let runningLogs: [FlowLogItem] = [
            FlowLogItem(id: UUID(), text: "Closing Roblox processes…", detail: "All Roblox processes closed", state: .done),
            FlowLogItem(id: UUID(), text: "Spoofing Machine GUID…", detail: demoIdentity.hardwareUUID, state: .done),
            FlowLogItem(id: UUID(), text: "Spoofing Serial Number…", detail: demoIdentity.serial, state: .done),
            FlowLogItem(id: UUID(), text: "Spoofing MAC Address…", detail: "\(demoIdentity.macAddress) · \(model.realInfo.interfaceName)", state: .done),
            FlowLogItem(id: UUID(), text: "Spoofing Hostname…", detail: demoIdentity.hostname, state: .done),
            FlowLogItem(id: UUID(), text: "Spoofing Mac Model…", detail: demoIdentity.modelIdentifier, state: .done),
            FlowLogItem(id: UUID(), text: "Spoofing CPU Model…", detail: "Apple M3 Pro", state: .done),
            FlowLogItem(id: UUID(), text: "Spoofing GPU Model…", detail: "Apple M3 Pro", state: .running)
        ]
        let revertLogs: [FlowLogItem] = [
            FlowLogItem(id: UUID(), text: "Closing Roblox processes…", detail: "All Roblox processes closed", state: .done),
            FlowLogItem(id: UUID(), text: "Restoring Roblox data…", detail: "Pre-spoof data restored", state: .done),
            FlowLogItem(id: UUID(), text: "Restoring real machine values…", detail: nil, state: .running)
        ]

        switch scenario {
        case "spoofed":
            model.advancedHardwareEnabled = true
            model.activeSpoof = demoActive
            model.cleanTraces = true
        case "spoofedRunning":
            model.advancedHardwareEnabled = true
            model.activeSpoof = demoActive
            model.cleanTraces = true
            model.status = .runningSpoofed(
                pid: 4242,
                sessionID: demoIdentity.id,
                evidence: InjectionEvidence(
                    rebindPatched: 10,
                    hits: ["getifaddrs", "IOPlatformUUID", "cpuBrand"],
                    macFrom: model.realInfo.macAddress,
                    macTo: demoIdentity.macAddress,
                    macInterface: model.realInfo.interfaceName
                )
            )
        case "confirm":
            model.advancedHardwareEnabled = true
            model.activeSpoof = demoActive
            model.showReSpoofConfirm = true
        case "running":
            model.advancedHardwareEnabled = true
            model.flow = FlowState(kind: .spoof, title: "Spoofing this Mac", phase: .running, progress: 0.56, logs: runningLogs)
        case "success":
            model.advancedHardwareEnabled = true
            model.activeSpoof = demoActive
            model.flow = FlowState(kind: .spoof, title: "Spoofing this Mac", phase: .success, progress: 1.0, logs: [])
        case "revert":
            model.advancedHardwareEnabled = true
            model.activeSpoof = demoActive
            model.flow = FlowState(kind: .revert, title: "Reverting changes", phase: .running, progress: 0.66, logs: revertLogs)
        case "banner":
            model.advancedHardwareEnabled = true
            model.activeSpoof = demoActive
            model.banner = Banner(id: UUID(), kind: .success, text: "Spoof reverted. Your real values and Roblox data are back.")
        case "accounts":
            tab = .accounts
            model.accounts = [
                RobloxAccount(id: 100001, username: "DemoUser", displayName: "Demo User", cookie: "demo-cookie", avatarFile: nil, addedAt: Date(), lastJoinedAt: nil),
                RobloxAccount(id: 100002, username: "Builder", displayName: "Builder", cookie: "demo-cookie", avatarFile: nil, addedAt: Date(), lastJoinedAt: nil),
                RobloxAccount(id: 100003, username: "Guest", displayName: "Guest", cookie: "demo-cookie", avatarFile: nil, addedAt: Date(), lastJoinedAt: nil)
            ]
        case "accountsEmpty":
            tab = .accounts
        case "customize":
            model.draftIdentity = demoIdentity
            model.advancedHardwareEnabled = false
        case "customizeAdvanced":
            model.draftIdentity = demoIdentity
            model.advancedHardwareEnabled = true
        default:
            break
        }

        let isCustomize = scenario == "customize" || scenario == "customizeAdvanced"
        let rootView: AnyView = isCustomize
            ? AnyView(CustomizeValueSheet(model: model))
            : AnyView(ContentView(model: model, initialTab: tab))
        let size = isCustomize ? NSSize(width: 650, height: 590) : NSSize(width: 880, height: 620)
        let hosting = NSHostingView(rootView: rootView)
        hosting.frame = NSRect(origin: .zero, size: size)

        let window = NSWindow(
            contentRect: NSRect(x: -3000, y: -3000, width: size.width, height: size.height),
            styleMask: [.borderless],
            backing: .buffered,
            defer: false
        )
        window.appearance = NSAppearance(named: .darkAqua)
        window.isOpaque = false
        window.backgroundColor = .clear
        window.contentView = hosting
        window.orderFrontRegardless()
        hosting.layoutSubtreeIfNeeded()

        RunLoop.main.run(until: Date().addingTimeInterval(0.8))
        hosting.layoutSubtreeIfNeeded()
        hosting.displayIfNeeded()

        guard let rep = hosting.bitmapImageRepForCachingDisplay(in: hosting.bounds) else {
            fputs("snapshot: could not create bitmap\n", stderr)
            return false
        }
        hosting.cacheDisplay(in: hosting.bounds, to: rep)
        window.close()

        guard let png = rep.representation(using: .png, properties: [:]) else {
            fputs("snapshot: could not encode png\n", stderr)
            return false
        }
        do {
            try png.write(to: url)
            print("snapshot: [\(scenario)] \(Int(hosting.bounds.width))x\(Int(hosting.bounds.height)) -> \(url.path)")
            return true
        } catch {
            fputs("snapshot: \(error)\n", stderr)
            return false
        }
    }
}
