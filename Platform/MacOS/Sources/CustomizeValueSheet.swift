import SwiftUI

struct CustomizeValueSheet: View {
    @ObservedObject var model: AppModel
    @Environment(\.dismiss) private var dismiss

    @State private var draft: MachineIdentity
    @State private var advancedEnabled: Bool
    @State private var customModelKinds: Set<HardwareKind> = []

    private let columns = [
        GridItem(.flexible(), spacing: 10),
        GridItem(.flexible(), spacing: 10)
    ]

    private var availableKinds: [HardwareKind] {
        HardwareKind.allCases.filter { $0 != .battery || model.hasBattery }
    }

    init(model: AppModel) {
        self.model = model
        _draft = State(initialValue: model.editableIdentity)
        _advancedEnabled = State(initialValue: model.advancedHardwareEnabled)
    }

    var body: some View {
        VStack(spacing: 0) {
            header
            Divider().overlay(Color.white.opacity(0.08))
            advancedBar
            Divider().overlay(Color.white.opacity(0.08))
            ScrollView(showsIndicators: true) {
                VStack(spacing: 10) {
                    machineCard
                    if advancedEnabled {
                        ForEach(availableKinds) { kind in
                            hardwareCard(kind)
                        }
                    } else {
                        serialNumbersCard
                    }
                }
                .padding(14)
            }
            Divider().overlay(Color.white.opacity(0.08))
            footer
        }
        .frame(width: 650, height: 590)
        .sheetSurface()
    }

    // MARK: - Header / footer

    private var header: some View {
        HStack(spacing: 11) {
            ZStack {
                Circle().fill(Color.brand.opacity(0.18)).frame(width: 34, height: 34)
                Image(systemName: "slider.horizontal.3")
                    .font(.system(size: 14, weight: .semibold))
                    .foregroundStyle(Color.brand2)
            }
            VStack(alignment: .leading, spacing: 2) {
                Text("Customize Value")
                    .font(.system(size: 18, weight: .bold, design: .rounded))
                Text(model.hasActiveSpoof
                     ? "Spoof is active — saved changes update the live identity and next launch."
                     : "Choose what Roblox sees. Defaults spoof the machine identity and serial numbers.")
                    .font(.system(size: 10.5))
                    .foregroundStyle(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
            }
            Spacer(minLength: 8)
            Button {
                randomizeAll()
            } label: {
                Label("Randomize All", systemImage: "dice.fill")
                    .font(.system(size: 11.5, weight: .semibold))
                    .padding(.vertical, 2)
            }
            .buttonStyle(.bordered)
            .controlSize(.regular)
            .help("Generate a brand-new randomized Apple Silicon identity")

            Button {
                dismiss()
            } label: {
                Image(systemName: "xmark")
                    .font(.system(size: 10, weight: .bold))
                    .frame(width: 24, height: 24)
                    .background(Circle().fill(Color.white.opacity(0.08)))
            }
            .buttonStyle(.plain)
        }
        .padding(.horizontal, 16)
        .padding(.vertical, 12)
    }

    private var advancedBar: some View {
        HStack(spacing: 9) {
            Toggle("", isOn: $advancedEnabled)
                .labelsHidden()
                .toggleStyle(.switch)
                .tint(.brand)
                .controlSize(.small)
            Text("Enable Advanced Settings")
                .font(.system(size: 12, weight: .semibold))
                .foregroundStyle(.primary.opacity(0.95))
            Image(systemName: "questionmark.circle.fill")
                .font(.system(size: 12, weight: .semibold))
                .foregroundStyle(.secondary)
                .contentShape(Circle())
                .help("Enabling these values may break your game rendering.")
            Spacer(minLength: 8)
            Text(advancedEnabled ? "CPU · GPU · RAM · SSD · Battery" : "MAC · GUID · Serial numbers")
                .font(.system(size: 10.5))
                .foregroundStyle(.secondary)
                .lineLimit(1)
        }
        .padding(.horizontal, 16)
        .padding(.vertical, 7)
    }

    private var footer: some View {
        let error = IdentityValidator.firstError(for: draft, advanced: advancedEnabled, hasBattery: model.hasBattery)
        return HStack(spacing: 10) {
            if let error = error {
                HStack(alignment: .top, spacing: 6) {
                    Image(systemName: "exclamationmark.triangle.fill")
                        .font(.system(size: 10.5, weight: .semibold))
                        .foregroundStyle(Color.warningAmber)
                        .padding(.top, 1)
                    Text(error)
                        .font(.system(size: 11, weight: .medium))
                        .foregroundStyle(Color.warningAmber)
                        .lineLimit(2)
                        .fixedSize(horizontal: false, vertical: true)
                }
            } else if model.hasActiveSpoof {
                HStack(spacing: 6) {
                    Image(systemName: "checkmark.shield.fill")
                        .font(.system(size: 11, weight: .semibold))
                        .foregroundStyle(Color.successGreen)
                    Text("Live spoof values — next launch uses them")
                        .font(.system(size: 11))
                        .foregroundStyle(.secondary)
                }
            } else {
                HStack(spacing: 6) {
                    Image(systemName: "wand.and.stars")
                        .font(.system(size: 11, weight: .semibold))
                        .foregroundStyle(Color.brand2)
                    Text("Ready for the next Start Spoof")
                        .font(.system(size: 11))
                        .foregroundStyle(.secondary)
                }
            }
            Spacer(minLength: 8)
            Button("Cancel") { dismiss() }
                .buttonStyle(.bordered)
                .controlSize(.large)
            Button {
                model.applyCustomization(identity: draft, advancedHardwareEnabled: advancedEnabled)
                dismiss()
            } label: {
                Text("Save Changes")
                    .font(.system(size: 12.5, weight: .semibold))
                    .padding(.horizontal, 6)
                    .padding(.vertical, 3)
            }
            .buttonStyle(.borderedProminent)
            .tint(.brand)
            .controlSize(.large)
            .disabled(error != nil)
            .keyboardShortcut(.defaultAction)
        }
        .padding(.horizontal, 16)
        .padding(.vertical, 11)
    }

    // MARK: - Machine

    private var machineCard: some View {
        card {
            VStack(alignment: .leading, spacing: 8) {
                sectionHeader(icon: "desktopcomputer", title: "Machine", subtitle: "System identifiers Roblox reads from macOS")
                editorField(
                    icon: "number",
                    label: "Machine GUID",
                    placeholder: "9F3C2B7A-5D41-4E86-B0A2-7C1D5E9F4A63",
                    text: $draft.hardwareUUID,
                    actionIcon: "arrow.clockwise",
                    actionTitle: "Randomize Machine GUID"
                ) {
                    draft.hardwareUUID = IdentityGenerator.hardwareUUID()
                }
                LazyVGrid(columns: columns, spacing: 7) {
                    editorField(
                        icon: "barcode",
                        label: "Serial Number",
                        placeholder: "H7K2M9QX4T",
                        text: $draft.serial,
                        actionIcon: "arrow.clockwise",
                        actionTitle: "Randomize Serial Number"
                    ) {
                        draft.serial = IdentityGenerator.serialNumber()
                    }
                    editorField(
                        icon: "wifi",
                        label: "MAC Address",
                        placeholder: "3a:7f:22:19:c4:8b",
                        text: $draft.macAddress,
                        actionIcon: "arrow.clockwise",
                        actionTitle: "Randomize MAC Address"
                    ) {
                        draft.macAddress = IdentityGenerator.macAddress()
                    }
                    editorField(
                        icon: "desktopcomputer",
                        label: "Hostname",
                        placeholder: "MacBook-Pro-7A3F",
                        text: $draft.hostname,
                        actionIcon: "arrow.clockwise",
                        actionTitle: "Randomize Hostname"
                    ) {
                        draft.hostname = IdentityGenerator.hostname(modelIdentifier: draft.modelIdentifier)
                    }
                    editorField(
                        icon: "laptopcomputer",
                        label: "Mac Model",
                        placeholder: "Mac15,6",
                        text: $draft.modelIdentifier,
                        actionIcon: "arrow.clockwise",
                        actionTitle: "Pick a random Mac model"
                    ) {
                        draft.modelIdentifier = HardwareCatalog.allModelIdentifiers.randomElement() ?? draft.modelIdentifier
                    }
                }
            }
        }
    }

    // MARK: - Hardware parts

    private var serialNumbersCard: some View {
        card {
            VStack(alignment: .leading, spacing: 8) {
                sectionHeader(
                    icon: "barcode",
                    title: "Serial Numbers",
                    subtitle: "All serial numbers stay randomized with Advanced Settings off"
                )
                LazyVGrid(columns: columns, spacing: 7) {
                    ForEach(availableKinds) { kind in
                        editorField(
                            icon: kind.icon,
                            label: "\(kind.title) Serial Number",
                            placeholder: "Serial number",
                            text: serialBinding(kind),
                            actionIcon: "arrow.clockwise",
                            actionTitle: "Randomize \(kind.title) Serial Number"
                        ) {
                            var hardware = draft.hardware
                            var updated = hardware.part(for: kind)
                            updated.serial = IdentityGenerator.componentSerial(for: kind, company: updated.company)
                            hardware.setPart(updated, for: kind)
                            draft.hardware = hardware
                        }
                    }
                }
            }
        }
    }

    private func hardwareCard(_ kind: HardwareKind) -> some View {
        let part = draft.hardware.part(for: kind)
        return card {
            VStack(alignment: .leading, spacing: 9) {
                HStack(spacing: 9) {
                    ZStack {
                        Circle().fill(Color.white.opacity(0.075)).frame(width: 28, height: 28)
                        Image(systemName: kind.icon)
                            .font(.system(size: 12.5, weight: .semibold))
                            .foregroundStyle(Color.brand2)
                    }
                    VStack(alignment: .leading, spacing: 1) {
                        Text(kind.title)
                            .font(.system(size: 13, weight: .bold, design: .rounded))
                        Text(kind.subtitle)
                            .font(.system(size: 10))
                            .foregroundStyle(.secondary)
                    }
                    Spacer(minLength: 6)
                }

                ScrollView(.horizontal, showsIndicators: false) {
                    HStack(spacing: 6) {
                        ForEach(kind.presets) { preset in
                            let selected = preset.company.caseInsensitiveCompare(part.company) == .orderedSame
                            Button {
                                applyPreset(preset, kind: kind)
                            } label: {
                                Text(preset.label)
                                    .font(.system(size: 10.5, weight: .semibold))
                                    .foregroundStyle(selected ? Color.white : Color.secondary)
                                    .padding(.horizontal, 9)
                                    .padding(.vertical, 4)
                                    .background(
                                        Capsule().fill(selected ? Color.brand.opacity(0.34) : Color.white.opacity(0.065))
                                    )
                                    .overlay(
                                        Capsule().strokeBorder(selected ? Color.brand2.opacity(0.65) : Color.white.opacity(0.09), lineWidth: 1)
                                    )
                            }
                            .buttonStyle(.plain)
                            .help("Use \(preset.company) \(kind.title) presets")
                        }
                    }
                }

                LazyVGrid(columns: columns, spacing: 9) {
                    editorField(
                        icon: "building.2.fill",
                        label: "\(kind.title) Company",
                        placeholder: "Apple, Intel, AMD, NVIDIA…",
                        text: companyBinding(kind),
                        mono: false
                    )
                    modelSelector(kind)
                    editorField(
                        icon: "barcode",
                        label: "\(kind.title) Serial Number",
                        placeholder: "Serial number",
                        text: serialBinding(kind),
                        actionIcon: "arrow.clockwise",
                        actionTitle: "Randomize \(kind.title) Serial Number"
                    ) {
                        var hardware = draft.hardware
                        var updated = hardware.part(for: kind)
                        updated.serial = IdentityGenerator.componentSerial(for: kind, company: updated.company)
                        hardware.setPart(updated, for: kind)
                        draft.hardware = hardware
                    }
                    if kind == .ram {
                        ramSizeField
                    }
                }
            }
        }
    }

    @ViewBuilder
    private func modelSelector(_ kind: HardwareKind) -> some View {
        let part = draft.hardware.part(for: kind)
        VStack(alignment: .leading, spacing: 4) {
            fieldHeader(kind.icon, "\(kind.title) Model")
            if customModelKinds.contains(kind) {
                HStack(spacing: 6) {
                    TextField("Type any model name", text: modelBinding(kind))
                        .textFieldStyle(.plain)
                        .font(.system(size: 12, weight: .medium))
                        .padding(.horizontal, 9)
                        .padding(.vertical, 6)
                        .background(RoundedRectangle(cornerRadius: 8, style: .continuous).fill(Color.white.opacity(0.06)))
                        .overlay(RoundedRectangle(cornerRadius: 8, style: .continuous).strokeBorder(Color.white.opacity(0.12), lineWidth: 1))
                    Menu {
                        modelMenuContent(kind)
                    } label: {
                        Image(systemName: "chevron.up.chevron.down")
                            .font(.system(size: 9.5, weight: .bold))
                            .foregroundStyle(.secondary)
                            .frame(width: 26, height: 26)
                            .contentShape(Rectangle())
                    }
                    .menuStyle(.borderlessButton)
                    .menuIndicator(.hidden)
                    .frame(width: 26, height: 26)
                    .background(RoundedRectangle(cornerRadius: 8, style: .continuous).fill(Color.white.opacity(0.07)))
                    .overlay(RoundedRectangle(cornerRadius: 8, style: .continuous).strokeBorder(Color.white.opacity(0.11), lineWidth: 1))
                    .help("Choose a preset model instead")
                }
            } else {
                Menu {
                    modelMenuContent(kind)
                } label: {
                    HStack(spacing: 6) {
                        Text(part.model.isEmpty ? "Choose a model" : part.model)
                            .font(.system(size: 12, weight: .medium))
                            .foregroundStyle(part.model.isEmpty ? Color.secondary : Color.primary.opacity(0.95))
                            .lineLimit(1)
                            .minimumScaleFactor(0.72)
                        Spacer(minLength: 4)
                        Image(systemName: "chevron.down")
                            .font(.system(size: 9.5, weight: .bold))
                            .foregroundStyle(Color.brand2)
                    }
                    .padding(.horizontal, 9)
                    .padding(.vertical, 6)
                    .frame(maxWidth: .infinity, minHeight: 27, alignment: .leading)
                    .contentShape(Rectangle())
                }
                .menuStyle(.borderlessButton)
                .menuIndicator(.hidden)
                .frame(maxWidth: .infinity, minHeight: 27, alignment: .leading)
                .background(RoundedRectangle(cornerRadius: 8, style: .continuous).fill(Color.white.opacity(0.06)))
                .overlay(RoundedRectangle(cornerRadius: 8, style: .continuous).strokeBorder(Color.white.opacity(0.12), lineWidth: 1))
            }
        }
    }

    @ViewBuilder
    private func modelMenuContent(_ kind: HardwareKind) -> some View {
        let part = draft.hardware.part(for: kind)
        let matched = HardwareCatalog.preset(for: kind, company: part.company)
        if let matched = matched {
            ForEach(matched.models, id: \.self) { model in
                Button {
                    setPresetModel(model, preset: matched, kind: kind)
                } label: {
                    if model.caseInsensitiveCompare(part.model) == .orderedSame {
                        Label(model, systemImage: "checkmark")
                    } else {
                        Text(model)
                    }
                }
            }
            Divider()
            ForEach(kind.presets.filter { $0.company.caseInsensitiveCompare(matched.company) != .orderedSame }) { preset in
                Menu(preset.label) {
                    ForEach(preset.models, id: \.self) { model in
                        Button(model) { setPresetModel(model, preset: preset, kind: kind) }
                    }
                }
            }
        } else {
            ForEach(kind.presets) { preset in
                Menu(preset.label) {
                    ForEach(preset.models, id: \.self) { model in
                        Button(model) { setPresetModel(model, preset: preset, kind: kind) }
                    }
                }
            }
        }
        Divider()
        Button(customModelKinds.contains(kind) ? "Done Custom Model" : "Custom Model…") {
            if customModelKinds.contains(kind) {
                customModelKinds.remove(kind)
            } else {
                customModelKinds.insert(kind)
            }
        }
    }

    private func setPresetModel(_ model: String, preset: HardwareCompanyPreset, kind: HardwareKind) {
        var hardware = draft.hardware
        var part = hardware.part(for: kind)
        if part.company.caseInsensitiveCompare(preset.company) != .orderedSame {
            part.company = preset.company
            part.serial = IdentityGenerator.componentSerial(for: kind, company: preset.company)
        }
        part.model = model
        hardware.setPart(part, for: kind)
        draft.hardware = hardware
        customModelKinds.remove(kind)
    }

    private var ramSizeField: some View {
        VStack(alignment: .leading, spacing: 4) {
            fieldHeader("memorychip", "RAM Size (GB)")
            HStack(spacing: 6) {
                TextField("16", value: $draft.hardware.ramSizeGB, format: .number)
                    .textFieldStyle(.plain)
                    .font(.system(size: 12, weight: .medium, design: .monospaced))
                    .padding(.horizontal, 9)
                    .padding(.vertical, 6)
                    .background(RoundedRectangle(cornerRadius: 8, style: .continuous).fill(Color.white.opacity(0.06)))
                    .overlay(RoundedRectangle(cornerRadius: 8, style: .continuous).strokeBorder(Color.white.opacity(0.12), lineWidth: 1))
                Menu {
                    ForEach([8, 16, 18, 24, 32, 36, 48, 64, 96, 128, 192], id: \.self) { size in
                        Button("\(size) GB") { draft.hardware.ramSizeGB = size }
                    }
                } label: {
                    Image(systemName: "chevron.up.chevron.down")
                        .font(.system(size: 9.5, weight: .bold))
                        .foregroundStyle(.secondary)
                        .frame(width: 26, height: 26)
                        .background(RoundedRectangle(cornerRadius: 8, style: .continuous).fill(Color.white.opacity(0.07)))
                        .overlay(RoundedRectangle(cornerRadius: 8, style: .continuous).strokeBorder(Color.white.opacity(0.11), lineWidth: 1))
                }
                .menuStyle(.borderlessButton)
                .menuIndicator(.hidden)
                .fixedSize()
                .help("Pick a RAM size")
            }
        }
    }

    // MARK: - Building blocks

    private func card<Content: View>(@ViewBuilder _ content: () -> Content) -> some View {
        content()
            .padding(12)
            .background(
                RoundedRectangle(cornerRadius: 14, style: .continuous)
                    .fill(.ultraThinMaterial)
                    .overlay(RoundedRectangle(cornerRadius: 14, style: .continuous).fill(Color.white.opacity(0.035)))
            )
            .overlay(
                RoundedRectangle(cornerRadius: 14, style: .continuous)
                    .strokeBorder(Color.white.opacity(0.11), lineWidth: 1)
            )
    }

    private func sectionHeader(icon: String, title: String, subtitle: String) -> some View {
        HStack(spacing: 9) {
            ZStack {
                Circle().fill(Color.white.opacity(0.075)).frame(width: 28, height: 28)
                Image(systemName: icon)
                    .font(.system(size: 12.5, weight: .semibold))
                    .foregroundStyle(Color.brand2)
            }
            VStack(alignment: .leading, spacing: 1) {
                Text(title)
                    .font(.system(size: 13, weight: .bold, design: .rounded))
                Text(subtitle)
                    .font(.system(size: 10))
                    .foregroundStyle(.secondary)
            }
            Spacer(minLength: 0)
        }
    }

    private func fieldHeader(_ icon: String, _ title: String) -> some View {
        HStack(spacing: 5) {
            Image(systemName: icon)
                .font(.system(size: 9, weight: .semibold))
                .foregroundStyle(Color.brand2)
                .frame(width: 12)
            Text(title)
                .font(.system(size: 10, weight: .semibold))
                .foregroundStyle(.secondary)
                .lineLimit(1)
        }
    }

    private func editorField(
        icon: String,
        label: String,
        placeholder: String,
        text: Binding<String>,
        mono: Bool = true,
        actionIcon: String? = nil,
        actionTitle: String? = nil,
        action: (() -> Void)? = nil
    ) -> some View {
        VStack(alignment: .leading, spacing: 3) {
            fieldHeader(icon, label)
            HStack(spacing: 6) {
                TextField(placeholder, text: text)
                    .textFieldStyle(.plain)
                    .font(.system(size: 12, weight: .medium, design: mono ? .monospaced : .default))
                    .padding(.horizontal, 9)
                    .padding(.vertical, 5)
                    .background(RoundedRectangle(cornerRadius: 8, style: .continuous).fill(Color.white.opacity(0.06)))
                    .overlay(RoundedRectangle(cornerRadius: 8, style: .continuous).strokeBorder(Color.white.opacity(0.12), lineWidth: 1))
                if let actionIcon = actionIcon, let action = action {
                    Button(action: action) {
                        Image(systemName: actionIcon)
                            .font(.system(size: 10, weight: .bold))
                            .foregroundStyle(.secondary)
                            .frame(width: 26, height: 26)
                            .background(RoundedRectangle(cornerRadius: 8, style: .continuous).fill(Color.white.opacity(0.07)))
                            .overlay(RoundedRectangle(cornerRadius: 8, style: .continuous).strokeBorder(Color.white.opacity(0.11), lineWidth: 1))
                    }
                    .buttonStyle(.plain)
                    .help(actionTitle ?? "Randomize")
                }
            }
        }
    }

    // MARK: - Bindings / actions

    private func companyBinding(_ kind: HardwareKind) -> Binding<String> {
        Binding(
            get: { draft.hardware.part(for: kind).company },
            set: { value in
                var hardware = draft.hardware
                var part = hardware.part(for: kind)
                part.company = value
                hardware.setPart(part, for: kind)
                draft.hardware = hardware
            }
        )
    }

    private func modelBinding(_ kind: HardwareKind) -> Binding<String> {
        Binding(
            get: { draft.hardware.part(for: kind).model },
            set: { value in
                var hardware = draft.hardware
                var part = hardware.part(for: kind)
                part.model = value
                hardware.setPart(part, for: kind)
                draft.hardware = hardware
            }
        )
    }

    private func serialBinding(_ kind: HardwareKind) -> Binding<String> {
        Binding(
            get: { draft.hardware.part(for: kind).serial },
            set: { value in
                var hardware = draft.hardware
                var part = hardware.part(for: kind)
                part.serial = value
                hardware.setPart(part, for: kind)
                draft.hardware = hardware
            }
        )
    }

    private func applyPreset(_ preset: HardwareCompanyPreset, kind: HardwareKind) {
        var hardware = draft.hardware
        let current = hardware.part(for: kind)
        let keepModel = current.company.caseInsensitiveCompare(preset.company) == .orderedSame ? current.model : nil
        hardware.setPart(HardwareCatalog.part(from: preset, kind: kind, currentModel: keepModel), for: kind)
        draft.hardware = hardware
        customModelKinds.remove(kind)
    }

    private func randomizeAll() {
        var fresh = IdentityGenerator.newIdentity()
        fresh.id = draft.id
        fresh.createdAt = draft.createdAt
        draft = fresh
        customModelKinds.removeAll()
    }
}
