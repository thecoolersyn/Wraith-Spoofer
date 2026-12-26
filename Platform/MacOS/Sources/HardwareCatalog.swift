import Foundation

enum HardwareKind: String, CaseIterable, Identifiable {
    case cpu
    case gpu
    case ram
    case ssd
    case battery

    var id: String { rawValue }

    var title: String {
        switch self {
        case .cpu: return "CPU"
        case .gpu: return "GPU"
        case .ram: return "RAM"
        case .ssd: return "SSD"
        case .battery: return "Battery"
        }
    }

    var icon: String {
        switch self {
        case .cpu: return "cpu"
        case .gpu: return "display"
        case .ram: return "memorychip"
        case .ssd: return "internaldrive"
        case .battery: return "battery.75"
        }
    }

    var subtitle: String {
        switch self {
        case .cpu: return "Processor model, company and serial"
        case .gpu: return "Graphics model, company and serial"
        case .ram: return "Memory serial, company, model and size"
        case .ssd: return "Storage serial, company and model"
        case .battery: return "Battery serial, company and model"
        }
    }

    var presets: [HardwareCompanyPreset] {
        HardwareCatalog.presets(for: self)
    }
}

struct HardwareCompanyPreset: Identifiable {
    let label: String
    let company: String
    let models: [String]

    var id: String { label }
}

struct AppleSiliconModel {
    let chip: String
    let identifiers: [(id: String, prefix: String)]
    let ramGB: [Int]
}

enum HardwareCatalog {
    static let appleSiliconModels: [AppleSiliconModel] = [
        AppleSiliconModel(chip: "Apple M1", identifiers: [("MacBookAir10,1", "MacBook-Air"), ("MacBookPro17,1", "MacBook-Pro")], ramGB: [8, 16]),
        AppleSiliconModel(chip: "Apple M1 Pro", identifiers: [("MacBookPro18,3", "MacBook-Pro")], ramGB: [16, 32]),
        AppleSiliconModel(chip: "Apple M1 Max", identifiers: [("MacBookPro18,4", "MacBook-Pro"), ("Mac13,1", "Mac-Studio")], ramGB: [32, 64]),
        AppleSiliconModel(chip: "Apple M1 Ultra", identifiers: [("Mac13,2", "Mac-Studio")], ramGB: [64, 128]),
        AppleSiliconModel(chip: "Apple M2", identifiers: [("Mac14,2", "MacBook-Air"), ("Mac14,7", "MacBook-Pro"), ("Mac14,3", "Mac-mini")], ramGB: [8, 16, 24]),
        AppleSiliconModel(chip: "Apple M2 Pro", identifiers: [("Mac14,9", "MacBook-Pro"), ("Mac14,12", "Mac-mini")], ramGB: [16, 32]),
        AppleSiliconModel(chip: "Apple M2 Max", identifiers: [("Mac14,10", "MacBook-Pro"), ("Mac14,13", "Mac-Studio")], ramGB: [32, 64, 96]),
        AppleSiliconModel(chip: "Apple M2 Ultra", identifiers: [("Mac14,14", "Mac-Studio"), ("Mac14,8", "Mac-Pro")], ramGB: [64, 128, 192]),
        AppleSiliconModel(chip: "Apple M3", identifiers: [("Mac15,12", "MacBook-Air"), ("Mac15,13", "MacBook-Air"), ("Mac15,3", "MacBook-Pro"), ("Mac15,4", "iMac")], ramGB: [8, 16, 24]),
        AppleSiliconModel(chip: "Apple M3 Pro", identifiers: [("Mac15,6", "MacBook-Pro")], ramGB: [18, 36]),
        AppleSiliconModel(chip: "Apple M3 Max", identifiers: [("Mac15,7", "MacBook-Pro"), ("Mac15,8", "MacBook-Pro"), ("Mac15,9", "MacBook-Pro"), ("Mac15,10", "MacBook-Pro")], ramGB: [36, 48, 64, 128]),
        AppleSiliconModel(chip: "Apple M4", identifiers: [("Mac16,1", "MacBook-Pro"), ("Mac16,12", "MacBook-Air"), ("Mac16,10", "Mac-mini"), ("Mac16,2", "iMac")], ramGB: [16, 24, 32]),
        AppleSiliconModel(chip: "Apple M4 Pro", identifiers: [("Mac16,5", "MacBook-Pro"), ("Mac16,11", "Mac-mini")], ramGB: [24, 48, 64]),
        AppleSiliconModel(chip: "Apple M4 Max", identifiers: [("Mac16,6", "MacBook-Pro"), ("Mac16,7", "MacBook-Pro"), ("Mac16,8", "Mac-Studio")], ramGB: [36, 48, 64, 128]),
    ]

    static let appleChipNames: [String] = appleSiliconModels.map(\.chip)

    private static let modelPrefixes: [String: String] = {
        var map: [String: String] = [:]
        for model in appleSiliconModels {
            for entry in model.identifiers {
                map[entry.id] = entry.prefix
            }
        }
        return map
    }()

    static let allModelIdentifiers: [String] = {
        var seen = Set<String>()
        var result: [String] = []
        for model in appleSiliconModels {
            for entry in model.identifiers where !seen.contains(entry.id) {
                seen.insert(entry.id)
                result.append(entry.id)
            }
        }
        return result
    }()

    // MARK: - Presets

    private static let cpuPresets: [HardwareCompanyPreset] = [
        HardwareCompanyPreset(label: "Apple Silicon", company: "Apple", models: appleChipNames),
        HardwareCompanyPreset(label: "Intel", company: "Intel", models: [
            "Intel(R) Core(TM) i5-14600K",
            "Intel(R) Core(TM) i7-14700K",
            "Intel(R) Core(TM) i9-14900K",
            "Intel(R) Core(TM) Ultra 9 285K",
            "Intel(R) Xeon(R) W-3245"
        ]),
        HardwareCompanyPreset(label: "AMD", company: "AMD", models: [
            "AMD Ryzen 5 7600X",
            "AMD Ryzen 7 7800X3D",
            "AMD Ryzen 9 7950X",
            "AMD Ryzen 9 9950X",
            "AMD EPYC 7763"
        ]),
        HardwareCompanyPreset(label: "Qualcomm", company: "Qualcomm", models: [
            "Qualcomm Snapdragon X Elite X1E-80-100",
            "Qualcomm Snapdragon X Plus X1P-64-100"
        ])
    ]

    private static let gpuPresets: [HardwareCompanyPreset] = [
        HardwareCompanyPreset(label: "Apple Silicon", company: "Apple", models: appleChipNames),
        HardwareCompanyPreset(label: "NVIDIA", company: "NVIDIA", models: [
            "NVIDIA GeForce RTX 5090",
            "NVIDIA GeForce RTX 5080",
            "NVIDIA GeForce RTX 5070 Ti",
            "NVIDIA GeForce RTX 4090",
            "NVIDIA GeForce RTX 4080 SUPER",
            "NVIDIA GeForce RTX 4070 Ti",
            "NVIDIA RTX 6000 Ada Generation"
        ]),
        HardwareCompanyPreset(label: "AMD", company: "AMD", models: [
            "AMD Radeon RX 7900 XTX",
            "AMD Radeon RX 7900 XT",
            "AMD Radeon RX 7800 XT",
            "AMD Radeon Pro W7900"
        ]),
        HardwareCompanyPreset(label: "Intel", company: "Intel", models: [
            "Intel(R) Arc(TM) A770 Graphics",
            "Intel(R) Arc(TM) B580 Graphics",
            "Intel(R) Iris(TM) Plus Graphics"
        ])
    ]

    private static let ramPresets: [HardwareCompanyPreset] = [
        HardwareCompanyPreset(label: "Apple", company: "Apple", models: ["Unified Memory"]),
        HardwareCompanyPreset(label: "Samsung", company: "Samsung", models: ["LPDDR5X SDRAM", "DDR5 SDRAM"]),
        HardwareCompanyPreset(label: "Micron", company: "Micron", models: ["LPDDR5X SDRAM", "DDR5 SDRAM"]),
        HardwareCompanyPreset(label: "SK hynix", company: "SK hynix", models: ["LPDDR5 SDRAM", "LPDDR5T SDRAM", "DDR5 SDRAM"]),
        HardwareCompanyPreset(label: "Corsair", company: "Corsair", models: ["Vengeance DDR5"]),
        HardwareCompanyPreset(label: "Kingston", company: "Kingston", models: ["FURY Impact DDR5"]),
        HardwareCompanyPreset(label: "Crucial", company: "Crucial", models: ["Crucial DDR5"])
    ]

    private static let ssdPresets: [HardwareCompanyPreset] = [
        HardwareCompanyPreset(label: "Apple", company: "Apple", models: [
            "APPLE SSD AP0256Z",
            "APPLE SSD AP0512Z",
            "APPLE SSD AP1024Z",
            "APPLE SSD AP2048Z",
            "APPLE SSD AP4096Z",
            "APPLE SSD AP8192Z"
        ]),
        HardwareCompanyPreset(label: "Samsung", company: "Samsung", models: [
            "Samsung SSD 990 PRO 2TB",
            "Samsung SSD 990 EVO Plus 1TB",
            "Samsung SSD 9100 PRO 2TB"
        ]),
        HardwareCompanyPreset(label: "Western Digital", company: "Western Digital", models: [
            "WD_BLACK SN850X 2TB",
            "WD_BLACK SN7100 1TB",
            "WD Blue SN5000 4TB"
        ]),
        HardwareCompanyPreset(label: "Crucial", company: "Crucial", models: [
            "Crucial T705 2TB",
            "Crucial P5 Plus 1TB"
        ]),
        HardwareCompanyPreset(label: "Kingston", company: "Kingston", models: [
            "Kingston FURY Renegade 2TB",
            "Kingston KC3000 1TB"
        ]),
        HardwareCompanyPreset(label: "SK hynix", company: "SK hynix", models: [
            "SK hynix Platinum P41 2TB"
        ])
    ]

    private static let batteryPresets: [HardwareCompanyPreset] = [
        HardwareCompanyPreset(label: "Apple", company: "Apple", models: ["Apple Smart Battery"]),
        HardwareCompanyPreset(label: "Simplo", company: "Simplo", models: ["Simplo Li-ion Battery"]),
        HardwareCompanyPreset(label: "Dynapack", company: "Dynapack", models: ["Dynapack Li-ion Battery"]),
        HardwareCompanyPreset(label: "Sunwoda", company: "Sunwoda", models: ["Sunwoda Li-ion Battery"]),
        HardwareCompanyPreset(label: "Desay", company: "Desay", models: ["Desay Li-ion Battery"]),
        HardwareCompanyPreset(label: "LG", company: "LG", models: ["LG Li-ion Battery"]),
        HardwareCompanyPreset(label: "Panasonic", company: "Panasonic", models: ["Panasonic Li-ion Battery"])
    ]

    static func presets(for kind: HardwareKind) -> [HardwareCompanyPreset] {
        switch kind {
        case .cpu: return cpuPresets
        case .gpu: return gpuPresets
        case .ram: return ramPresets
        case .ssd: return ssdPresets
        case .battery: return batteryPresets
        }
    }

    static func preset(for kind: HardwareKind, company: String) -> HardwareCompanyPreset? {
        presets(for: kind).first { $0.company.caseInsensitiveCompare(company) == .orderedSame }
    }

    // MARK: - Defaults

    /// Default hardware profile: a randomized Apple Silicon Mac with Apple
    /// parts and freshly generated serial numbers.
    static func appleSiliconDefault() -> (hardware: MachineHardware, modelIdentifier: String) {
        let model = appleSiliconModels.randomElement() ?? appleSiliconModels[0]
        let identifier = model.identifiers.randomElement()?.id ?? "Mac14,7"
        let chip = model.chip
        let ssdModel = ssdPresets.first(where: { $0.company == "Apple" })?.models.randomElement() ?? "APPLE SSD AP1024Z"
        let ramGB = model.ramGB.randomElement() ?? 16

        let hardware = MachineHardware(
            cpu: HardwarePart(company: "Apple", model: chip, serial: IdentityGenerator.componentSerial(for: .cpu, company: "Apple")),
            gpu: HardwarePart(company: "Apple", model: chip, serial: IdentityGenerator.componentSerial(for: .gpu, company: "Apple")),
            ram: HardwarePart(company: "Apple", model: "Unified Memory", serial: IdentityGenerator.componentSerial(for: .ram, company: "Apple")),
            ssd: HardwarePart(company: "Apple", model: ssdModel, serial: IdentityGenerator.componentSerial(for: .ssd, company: "Apple")),
            battery: HardwarePart(company: "Apple", model: "Apple Smart Battery", serial: IdentityGenerator.componentSerial(for: .battery, company: "Apple")),
            ramSizeGB: ramGB
        )
        return (hardware, identifier)
    }

    static func exampleHardware() -> MachineHardware {
        MachineHardware(
            cpu: HardwarePart(company: "Apple", model: "Apple M3 Pro", serial: "C8K2M9QX4T"),
            gpu: HardwarePart(company: "Apple", model: "Apple M3 Pro", serial: "G7P3N8RV2X"),
            ram: HardwarePart(company: "Apple", model: "Unified Memory", serial: "R4T8Y2KM6P"),
            ssd: HardwarePart(company: "Apple", model: "APPLE SSD AP1024Z", serial: "0a1b2c3d4e5f6789"),
            battery: HardwarePart(company: "Apple", model: "Apple Smart Battery", serial: "D86DEMO7A3F9K2M1"),
            ramSizeGB: 36
        )
    }

    /// True when every hardware part uses an Apple preset company and model.
    static func isAppleDefaultHardware(_ hardware: MachineHardware) -> Bool {
        for kind in HardwareKind.allCases {
            let part = hardware.part(for: kind)
            guard part.company.caseInsensitiveCompare("Apple") == .orderedSame,
                  let preset = preset(for: kind, company: "Apple"),
                  preset.models.contains(where: { $0.caseInsensitiveCompare(part.model) == .orderedSame }) else {
                return false
            }
        }
        return true
    }

    // MARK: - Helpers

    static func productPrefix(forModelIdentifier identifier: String) -> String {
        let trimmed = identifier.trimmingCharacters(in: .whitespacesAndNewlines)
        if let prefix = modelPrefixes[trimmed] {
            return prefix
        }
        let lower = trimmed.lowercased()
        if lower.hasPrefix("macbookair") { return "MacBook-Air" }
        if lower.hasPrefix("macbookpro") { return "MacBook-Pro" }
        if lower.hasPrefix("macmini") { return "Mac-mini" }
        if lower.hasPrefix("macstudio") { return "Mac-Studio" }
        if lower.hasPrefix("imac") { return "iMac" }
        if lower.hasPrefix("macpro") { return "Mac-Pro" }
        return "Mac"
    }

    /// Full CPU/GPU brand string as the system reports it (for example
    /// "Apple M3 Pro" or "AMD Ryzen 9 9950X").
    static func brandString(company: String, model: String) -> String {
        let trimmedCompany = company.trimmingCharacters(in: .whitespacesAndNewlines)
        let trimmedModel = model.trimmingCharacters(in: .whitespacesAndNewlines)
        if trimmedModel.isEmpty { return trimmedCompany }
        if trimmedCompany.isEmpty { return trimmedModel }

        let normalizedCompany: String
        if trimmedCompany.lowercased() == "apple silicon" {
            normalizedCompany = "Apple"
        } else {
            normalizedCompany = trimmedCompany
        }
        if trimmedModel.range(of: normalizedCompany, options: .caseInsensitive) != nil {
            return trimmedModel
        }
        if trimmedModel.range(of: trimmedCompany, options: .caseInsensitive) != nil {
            return trimmedModel
        }
        return "\(normalizedCompany) \(trimmedModel)"
    }

    static func part(from preset: HardwareCompanyPreset, kind: HardwareKind, currentModel: String? = nil) -> HardwarePart {
        var chosenModel = preset.models.randomElement() ?? ""
        if let current = currentModel?.trimmingCharacters(in: .whitespacesAndNewlines), !current.isEmpty {
            if let match = preset.models.first(where: { $0.caseInsensitiveCompare(current) == .orderedSame }) {
                chosenModel = match
            }
        }
        return HardwarePart(
            company: preset.company,
            model: chosenModel,
            serial: IdentityGenerator.componentSerial(for: kind, company: preset.company)
        )
    }

    static func randomPart(for kind: HardwareKind) -> HardwarePart {
        let preset = presets(for: kind).randomElement() ?? HardwareCompanyPreset(label: "Apple", company: "Apple", models: ["Apple"])
        return part(from: preset, kind: kind)
    }
}
