import SwiftUI

struct SpoofTabView: View {
    @ObservedObject var model: AppModel
    @State private var acknowledged = false
    @State private var showCustomize = false

    var body: some View {
        ScrollView(showsIndicators: false) {
            VStack(alignment: .leading, spacing: 8) {
                header
                valuesCard
                if model.hasActiveSpoof {
                    activeCard
                } else {
                    warningCard
                }
                optionsCard
                actionsRow
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(.bottom, 1)
        }
        .onChange(of: model.hasActiveSpoof) { _, active in
            if !active { acknowledged = false }
        }
        .sheet(isPresented: $showCustomize) {
            CustomizeValueSheet(model: model)
        }
    }

    // MARK: - Header

    private var header: some View {
        HStack(alignment: .center, spacing: 12) {
            VStack(alignment: .leading, spacing: 1) {
                Text("Spoof")
                    .font(.system(size: 22, weight: .bold, design: .rounded))
                Text("Change what Roblox sees on this Mac. Your real hardware stays untouched.")
                    .font(.system(size: 11))
                    .foregroundStyle(.secondary)
            }
            Spacer(minLength: 8)
            if model.hasActiveSpoof {
                PillBadge(text: "Already Spoofed", systemImage: "checkmark.seal.fill", color: .successGreen)
            } else {
                PillBadge(text: "Not Spoofed", systemImage: "circle.dashed", color: .secondary)
            }
        }
    }

    // MARK: - Values

    private func valueItems(identity: MachineIdentity, interface: String, advanced: Bool) -> [SpoofValueItem] {
        let hardware = identity.hardware
        let battery = model.hasBattery
        let base: [SpoofValueItem] = [
            SpoofValueItem(
                id: "mac",
                icon: "wifi",
                label: "MAC Address · \(interface.uppercased())",
                value: identity.macAddress,
                help: "Spoofed MAC, real value: \(model.realInfo.macAddress)"
            ),
            SpoofValueItem(
                id: "uuid",
                icon: "number",
                label: "Machine GUID",
                value: identity.hardwareUUID,
                help: "IOPlatformUUID · real value: \(model.realInfo.hardwareUUID)"
            ),
            SpoofValueItem(
                id: "serial",
                icon: "barcode",
                label: "Serial Number",
                value: identity.serial,
                help: "IOPlatformSerialNumber · real value: \(model.realInfo.serial)"
            ),
            SpoofValueItem(
                id: "hostname",
                icon: "desktopcomputer",
                label: "Hostname",
                value: identity.hostname,
                help: "gethostname / uname · real value: \(model.realInfo.hostname)"
            ),
            SpoofValueItem(
                id: "model",
                icon: "laptopcomputer",
                label: "Mac Model",
                value: identity.modelIdentifier,
                help: "hw.model · real value: \(model.realInfo.modelIdentifier)"
            )
        ]

        if !advanced {
            var items = base + [
                SpoofValueItem(
                    id: "cpu-serial",
                    icon: "cpu",
                    label: "CPU Serial Number",
                    value: hardware.cpu.serial,
                    help: "Company: \(hardware.cpu.company) · Model: \(hardware.cpu.model)"
                ),
                SpoofValueItem(
                    id: "gpu-serial",
                    icon: "display",
                    label: "GPU Serial Number",
                    value: hardware.gpu.serial,
                    help: "Company: \(hardware.gpu.company) · Model: \(hardware.gpu.model)"
                ),
                SpoofValueItem(
                    id: "ram-serial",
                    icon: "memorychip",
                    label: "RAM Serial Number",
                    value: hardware.ram.serial,
                    help: "Company: \(hardware.ram.company) · Model: \(hardware.ram.model) · \(hardware.ramSizeGB) GB"
                ),
                SpoofValueItem(
                    id: "ssd-serial",
                    icon: "internaldrive",
                    label: "SSD Serial Number",
                    value: hardware.ssd.serial,
                    help: "Company: \(hardware.ssd.company) · Model: \(hardware.ssd.model)"
                )
            ]
            if battery {
                items.append(SpoofValueItem(
                    id: "battery-serial",
                    icon: "battery.75",
                    label: "Battery Serial Number",
                    value: hardware.battery.serial,
                    help: "Company: \(hardware.battery.company) · Model: \(hardware.battery.model)"
                ))
            }
            return items
        }

        let cpuBrand = HardwareCatalog.brandString(company: hardware.cpu.company, model: hardware.cpu.model)
        let gpuBrand = HardwareCatalog.brandString(company: hardware.gpu.company, model: hardware.gpu.model)
        var items = base + [
            SpoofValueItem(
                id: "cpu",
                icon: "cpu",
                label: "CPU Model",
                value: cpuBrand,
                help: "Company: \(hardware.cpu.company) · Serial: \(hardware.cpu.serial)"
            ),
            SpoofValueItem(
                id: "gpu",
                icon: "display",
                label: "GPU Model",
                value: gpuBrand,
                help: "Company: \(hardware.gpu.company) · Serial: \(hardware.gpu.serial)"
            ),
            SpoofValueItem(
                id: "ram-serial",
                icon: "memorychip",
                label: "RAM Serial Number",
                value: hardware.ram.serial,
                help: "Company: \(hardware.ram.company) · Model: \(hardware.ram.model) · \(hardware.ramSizeGB) GB"
            ),
            SpoofValueItem(
                id: "ram-company",
                icon: "building.2",
                label: "RAM Company",
                value: "\(hardware.ram.company) · \(hardware.ram.model)",
                help: "\(hardware.ramSizeGB) GB · Serial: \(hardware.ram.serial)"
            ),
            SpoofValueItem(
                id: "ssd-serial",
                icon: "internaldrive",
                label: "SSD Serial Number",
                value: hardware.ssd.serial,
                help: "Company: \(hardware.ssd.company) · Model: \(hardware.ssd.model)"
            ),
            SpoofValueItem(
                id: "ssd-company",
                icon: "building.2",
                label: "SSD Company",
                value: "\(hardware.ssd.company) · \(hardware.ssd.model)",
                help: "Serial: \(hardware.ssd.serial)"
            )
        ]
        if battery {
            items.append(contentsOf: [
                SpoofValueItem(
                    id: "battery-serial",
                    icon: "battery.75",
                    label: "Battery Serial Number",
                    value: hardware.battery.serial,
                    help: "Company: \(hardware.battery.company) · Model: \(hardware.battery.model)"
                ),
                SpoofValueItem(
                    id: "battery-company",
                    icon: "building.2",
                    label: "Battery Company",
                    value: "\(hardware.battery.company) · \(hardware.battery.model)",
                    help: "Serial: \(hardware.battery.serial)"
                )
            ])
        }
        return items
    }

    private var valuesCard: some View {
        let active = model.hasActiveSpoof
        let advanced = model.advancedHardwareEnabled
        let identity = model.editableIdentity
        let iface = model.activeSpoof?.interfaceName ?? model.realInfo.interfaceName
        let items = valueItems(identity: identity, interface: iface, advanced: advanced)
        let columns = [
            GridItem(.flexible(), spacing: 8),
            GridItem(.flexible(), spacing: 8)
        ]

        return VStack(alignment: .leading, spacing: 6) {
            HStack(alignment: .center, spacing: 8) {
                VStack(alignment: .leading, spacing: 1) {
                    Text("Spoofable values")
                        .font(.system(size: 13, weight: .semibold))
                    Text(active
                         ? (advanced ? "Values Roblox sees while this spoof is active" : "Basic spoof active — MAC, GUID and serial numbers")
                         : (advanced ? "Randomized Apple Silicon values — applied when you Start Spoof" : "Default spoof — MAC, GUID, hostname, Mac model and serial numbers"))
                        .font(.system(size: 10))
                        .foregroundStyle(.secondary)
                        .lineLimit(1)
                }
                Spacer(minLength: 6)
                PillBadge(
                    text: active ? "Spoofed" : "Ready",
                    systemImage: active ? "checkmark.shield.fill" : "wand.and.stars",
                    color: active ? .successGreen : .brand2
                )
            }

            Divider().overlay(Color.white.opacity(0.08))

            LazyVGrid(columns: columns, alignment: .leading, spacing: 2) {
                ForEach(items) { item in
                    ValueRow(item: item)
                }
            }

            Button {
                showCustomize = true
            } label: {
                HStack(spacing: 7) {
                    Image(systemName: "slider.horizontal.3")
                        .font(.system(size: 11, weight: .semibold))
                        .foregroundStyle(Color.brand2)
                    Text("Customize Value")
                        .font(.system(size: 11.5, weight: .semibold))
                        .foregroundStyle(.primary.opacity(0.95))
                    Spacer(minLength: 4)
                    Text(active ? "Edit live values" : (advanced ? "Company · Model · Serial" : "Machine · Serial numbers"))
                        .font(.system(size: 10))
                        .foregroundStyle(.secondary)
                    Image(systemName: "chevron.right")
                        .font(.system(size: 8.5, weight: .bold))
                        .foregroundStyle(.secondary)
                }
                .padding(.horizontal, 10)
                .padding(.vertical, 7)
                .background(RoundedRectangle(cornerRadius: 9, style: .continuous).fill(Color.white.opacity(0.06)))
                .overlay(RoundedRectangle(cornerRadius: 9, style: .continuous).strokeBorder(Color.white.opacity(0.11), lineWidth: 1))
                .contentShape(RoundedRectangle(cornerRadius: 9, style: .continuous))
            }
            .buttonStyle(.plain)
            .help("Customize the machine identity and serial numbers. Enable Advanced Settings to edit CPU, GPU, RAM, SSD and battery.")
        }
        .glassCard(padding: 12)
    }

    // MARK: - Warning (not spoofed)

    private var warningCard: some View {
        VStack(alignment: .leading, spacing: 6) {
            HStack(alignment: .top, spacing: 8) {
                Image(systemName: "exclamationmark.triangle.fill")
                    .font(.system(size: 12, weight: .semibold))
                    .foregroundStyle(Color.warningAmber)
                    .padding(.top, 1)
                VStack(alignment: .leading, spacing: 1) {
                    Text("Before you spoof")
                        .font(.system(size: 12, weight: .semibold))
                    Text("Roblox will see the new values above. A hard restart reverts every change until you spoof again.")
                        .font(.system(size: 10.5))
                        .foregroundStyle(.secondary)
                        .fixedSize(horizontal: false, vertical: true)
                }
            }
            CheckboxToggle(
                isOn: acknowledged,
                title: "I know that a hard restart will revert every changes"
            ) {
                acknowledged.toggle()
            }
        }
        .padding(9)
        .background(
            RoundedRectangle(cornerRadius: 14, style: .continuous)
                .fill(.ultraThinMaterial)
                .overlay(RoundedRectangle(cornerRadius: 14, style: .continuous).fill(Color.warningAmber.opacity(0.085)))
        )
        .overlay(
            RoundedRectangle(cornerRadius: 14, style: .continuous)
                .strokeBorder(Color.warningAmber.opacity(0.32), lineWidth: 1)
        )
    }

    // MARK: - Active spoof

    private var activeCard: some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack(spacing: 10) {
                ZStack {
                    Circle().fill(Color.successGreen.opacity(0.15)).frame(width: 32, height: 32)
                    Image(systemName: "checkmark.shield.fill")
                        .font(.system(size: 14, weight: .semibold))
                        .foregroundStyle(Color.successGreen)
                }
                VStack(alignment: .leading, spacing: 1) {
                    Text("Already Spoofed")
                        .font(.system(size: 13, weight: .semibold))
                    Text("Roblox sees this identity when launched from Wraith Spoofer.")
                        .font(.system(size: 10.5))
                        .foregroundStyle(.secondary)
                        .lineLimit(1)
                }
                Spacer(minLength: 8)
                Button {
                    Task { await model.launchSpoofedRoblox() }
                } label: {
                    HStack(spacing: 6) {
                        if model.isLaunching {
                            ProgressView().controlSize(.small)
                        } else {
                            Image(systemName: "play.fill").font(.system(size: 10, weight: .bold))
                        }
                        Text(model.isLaunching ? "Launching…" : "Launch Roblox")
                            .font(.system(size: 12, weight: .semibold))
                    }
                    .padding(.vertical, 2)
                    .padding(.horizontal, 2)
                }
                .buttonStyle(.borderedProminent)
                .tint(.brand)
                .controlSize(.regular)
                .disabled(model.isLaunching)
            }

            sessionInline
        }
        .glassCard(padding: 11)
    }

    @ViewBuilder
    private var sessionInline: some View {
        if let evidence = model.activeEvidence {
            HStack(spacing: 7) {
                Circle()
                    .fill(evidence.rebindPatched == 0 ? Color.dangerRed : Color.successGreen)
                    .frame(width: 6, height: 6)
                Text(evidence.rebindPatched == 0 ? "Injection failed — check the app bundle" : "Spoofed Roblox is running")
                    .font(.system(size: 10.5, weight: .medium))
                    .foregroundStyle(evidence.rebindPatched == 0 ? Color.dangerRed : Color.secondary)
                Spacer(minLength: 4)
                if evidence.rebindPatched != 0 {
                    statusChip(evidence.readMAC ? "MAC verified" : "MAC armed", ok: evidence.readMAC)
                    statusChip(evidence.readUUID ? "UUID verified" : "UUID armed", ok: evidence.readUUID)
                    if evidence.readCPU {
                        statusChip("CPU verified", ok: true)
                    }
                }
            }
        } else if case .runningUnspoofed = model.status {
            HStack(spacing: 7) {
                Circle().fill(Color.warningAmber).frame(width: 6, height: 6)
                Text("Roblox is open without the spoof — relaunch it from here.")
                    .font(.system(size: 10.5, weight: .medium))
                    .foregroundStyle(.secondary)
                Spacer(minLength: 0)
            }
        } else {
            HStack(spacing: 7) {
                Circle().fill(Color.white.opacity(0.28)).frame(width: 6, height: 6)
                Text("Roblox is not running")
                    .font(.system(size: 10.5, weight: .medium))
                    .foregroundStyle(.secondary)
                Spacer(minLength: 4)
                if let evidence = model.lastEvidence, evidence.readMAC {
                    Image(systemName: "checkmark.circle.fill")
                        .font(.system(size: 10, weight: .semibold))
                        .foregroundStyle(Color.successGreen)
                    Text("Last launch: MAC read by Roblox")
                        .font(.system(size: 10, weight: .medium))
                        .foregroundStyle(.secondary)
                }
            }
        }
    }

    private func statusChip(_ title: String, ok: Bool) -> some View {
        HStack(spacing: 4) {
            Image(systemName: ok ? "checkmark.circle.fill" : "circle.dashed")
                .font(.system(size: 9, weight: .semibold))
            Text(title)
                .font(.system(size: 9, weight: .semibold))
        }
        .foregroundStyle(ok ? Color.successGreen : Color.secondary)
        .padding(.horizontal, 6)
        .padding(.vertical, 3)
        .background(Capsule().fill((ok ? Color.successGreen : Color.white).opacity(ok ? 0.13 : 0.06)))
    }

    // MARK: - Options

    private var optionsCard: some View {
        HStack(spacing: 10) {
            Image(systemName: "sparkles")
                .font(.system(size: 11.5, weight: .semibold))
                .foregroundStyle(model.cleanTraces ? Color.warningAmber : Color.secondary)
                .frame(width: 24, height: 24)
                .background(Circle().fill(Color.white.opacity(0.07)))
            VStack(alignment: .leading, spacing: 1) {
                Text("Clean Roblox traces")
                    .font(.system(size: 12, weight: .semibold))
                HStack(alignment: .top, spacing: 4) {
                    Image(systemName: "exclamationmark.triangle.fill")
                        .font(.system(size: 7.5, weight: .semibold))
                        .foregroundStyle(Color.warningAmber)
                        .padding(.top, 1.5)
                    Text("This will delete Roblox data — cookies, caches, logs and local storage. A backup is kept and restored when you Revert.")
                        .font(.system(size: 10))
                        .foregroundStyle(.secondary)
                        .fixedSize(horizontal: false, vertical: true)
                }
            }
            Spacer(minLength: 8)
            Toggle("", isOn: Binding(
                get: { model.cleanTraces },
                set: { model.setCleanTraces($0) }
            ))
            .labelsHidden()
            .toggleStyle(.switch)
            .tint(.brand)
        }
        .glassCard(padding: 9)
    }

    // MARK: - Actions

    private var actionsRow: some View {
        HStack(spacing: 10) {
            if model.hasActiveSpoof {
                AccentActionButton(
                    title: "Start Spoof",
                    subtitle: "Spoof again with a new identity",
                    systemImage: "arrow.triangle.2.circlepath"
                ) {
                    model.showReSpoofConfirm = true
                }
            } else {
                HoldButton(
                    title: "Start Spoof",
                    subtitle: acknowledged ? "Press and hold for 3 seconds" : "Confirm the warning above first",
                    systemImage: "wand.and.stars",
                    enabled: acknowledged,
                    duration: 3
                ) {
                    acknowledged = false
                    Task { await model.startSpoofFlow() }
                }
            }

            RevertButton(enabled: model.hasActiveSpoof && model.flow == nil) {
                Task { await model.startRevertFlow() }
            }
        }
    }
}

private struct SpoofValueItem: Identifiable {
    let id: String
    let icon: String
    let label: String
    let value: String
    let help: String
}

private struct ValueRow: View {
    let item: SpoofValueItem

    var body: some View {
        HStack(spacing: 7) {
            Image(systemName: item.icon)
                .font(.system(size: 10, weight: .semibold))
                .foregroundStyle(Color.brand2)
                .frame(width: 21, height: 21)
                .background(Circle().fill(Color.white.opacity(0.065)))

            VStack(alignment: .leading, spacing: 0) {
                Text(item.label.uppercased())
                    .font(.system(size: 8, weight: .semibold))
                    .tracking(0.55)
                    .foregroundStyle(.secondary)
                    .lineLimit(1)
                Text(item.value)
                    .font(.system(size: 10.5, weight: .semibold, design: .monospaced))
                    .foregroundStyle(.primary.opacity(0.95))
                    .lineLimit(1)
                    .minimumScaleFactor(0.55)
            }
            Spacer(minLength: 0)
        }
        .padding(.vertical, 2)
        .contentShape(Rectangle())
        .help(item.help)
    }
}
