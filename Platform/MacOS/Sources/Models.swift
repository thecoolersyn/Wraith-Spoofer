import Foundation

struct HardwarePart: Codable, Equatable {
    var company: String
    var model: String
    var serial: String
}

struct MachineHardware: Codable, Equatable {
    var cpu: HardwarePart
    var gpu: HardwarePart
    var ram: HardwarePart
    var ssd: HardwarePart
    var battery: HardwarePart
    var ramSizeGB: Int

    enum CodingKeys: String, CodingKey {
        case cpu, gpu, ram, ssd, battery, ramSizeGB
    }

    init(cpu: HardwarePart, gpu: HardwarePart, ram: HardwarePart, ssd: HardwarePart, battery: HardwarePart, ramSizeGB: Int) {
        self.cpu = cpu
        self.gpu = gpu
        self.ram = ram
        self.ssd = ssd
        self.battery = battery
        self.ramSizeGB = ramSizeGB
    }

    init(from decoder: Decoder) throws {
        let container = try decoder.container(keyedBy: CodingKeys.self)
        let fallback = HardwareCatalog.appleSiliconDefault().hardware
        cpu = try container.decodeIfPresent(HardwarePart.self, forKey: .cpu) ?? fallback.cpu
        gpu = try container.decodeIfPresent(HardwarePart.self, forKey: .gpu) ?? fallback.gpu
        ram = try container.decodeIfPresent(HardwarePart.self, forKey: .ram) ?? fallback.ram
        ssd = try container.decodeIfPresent(HardwarePart.self, forKey: .ssd) ?? fallback.ssd
        battery = try container.decodeIfPresent(HardwarePart.self, forKey: .battery) ?? fallback.battery
        let decodedRAM = try container.decodeIfPresent(Int.self, forKey: .ramSizeGB) ?? fallback.ramSizeGB
        ramSizeGB = (4...512).contains(decodedRAM) ? decodedRAM : fallback.ramSizeGB
    }

    func part(for kind: HardwareKind) -> HardwarePart {
        switch kind {
        case .cpu: return cpu
        case .gpu: return gpu
        case .ram: return ram
        case .ssd: return ssd
        case .battery: return battery
        }
    }

    mutating func setPart(_ part: HardwarePart, for kind: HardwareKind) {
        switch kind {
        case .cpu: cpu = part
        case .gpu: gpu = part
        case .ram: ram = part
        case .ssd: ssd = part
        case .battery: battery = part
        }
    }
}

struct MachineIdentity: Codable, Equatable {
    var id: String
    var createdAt: Date
    var serial: String
    var hardwareUUID: String
    var macAddress: String
    var hostname: String
    var modelIdentifier: String
    var hardware: MachineHardware

    init(
        id: String,
        createdAt: Date,
        serial: String,
        hardwareUUID: String,
        macAddress: String,
        hostname: String,
        modelIdentifier: String,
        hardware: MachineHardware
    ) {
        self.id = id
        self.createdAt = createdAt
        self.serial = serial
        self.hardwareUUID = hardwareUUID
        self.macAddress = macAddress
        self.hostname = hostname
        self.modelIdentifier = modelIdentifier
        self.hardware = hardware
    }

    enum CodingKeys: String, CodingKey {
        case id, createdAt, serial, hardwareUUID, macAddress, hostname, modelIdentifier, hardware
    }

    init(from decoder: Decoder) throws {
        let container = try decoder.container(keyedBy: CodingKeys.self)
        id = try container.decode(String.self, forKey: .id)
        createdAt = try container.decode(Date.self, forKey: .createdAt)
        serial = try container.decode(String.self, forKey: .serial)
        hardwareUUID = try container.decode(String.self, forKey: .hardwareUUID)
        macAddress = try container.decode(String.self, forKey: .macAddress)
        hostname = try container.decode(String.self, forKey: .hostname)
        let fallback = HardwareCatalog.appleSiliconDefault()
        if let decodedHardware = try container.decodeIfPresent(MachineHardware.self, forKey: .hardware) {
            hardware = decodedHardware
        } else {
            hardware = fallback.hardware
        }
        modelIdentifier = try container.decodeIfPresent(String.self, forKey: .modelIdentifier) ?? fallback.modelIdentifier
    }
}

struct RealMachineInfo: Equatable {
    var modelIdentifier: String
    var modelName: String
    var serial: String
    var hardwareUUID: String
    var macAddress: String
    var hostname: String
    var interfaceName: String
}

struct ActiveSpoof: Codable, Equatable {
    var identity: MachineIdentity
    var bootUUID: String
    var startedAt: Date
    var cleanedTraces: Bool
    var tracesBackupName: String?
    var interfaceName: String
}

struct PersistedState: Codable {
    var activeSpoof: ActiveSpoof?
    var extraDylibPath: String
    var cleanTraces: Bool
    var draftIdentity: MachineIdentity?
    var advancedHardwareEnabled: Bool?
}

struct RobloxAccount: Codable, Identifiable, Equatable {
    var id: Int64
    var username: String
    var displayName: String
    var cookie: String
    var avatarFile: String?
    var addedAt: Date
    var lastJoinedAt: Date?

    var initials: String {
        let source = displayName.isEmpty ? username : displayName
        let letters = source.split(separator: " ").prefix(2).compactMap { $0.first }
        let text = String(letters).uppercased()
        return text.isEmpty ? "?" : text
    }
}

/// Persisted account row: the session cookie is stored only as AES-GCM
/// ciphertext (`cookieEnc`). `cookie` is read for legacy plaintext files and
/// dropped on the next save.
struct StoredRobloxAccount: Codable {
    var id: Int64
    var username: String
    var displayName: String
    var cookieEnc: String?
    var cookie: String?
    var avatarFile: String?
    var addedAt: Date
    var lastJoinedAt: Date?
}

struct ActiveSession: Codable, Equatable {
    var pid: Int32
    var started: String
    var id: String
    var uuid: String
    var serial: String
    var mac: String
    var hostname: String
    var iface: String
}

struct InjectionEvidence: Equatable {
    var rebindPatched: Int?
    var hits: Set<String> = []
    var macFrom: String?
    var macTo: String?
    var macInterface: String?

    var hasAnyHit: Bool { !hits.isEmpty }
    var readUUID: Bool { hits.contains("IOPlatformUUID") }
    var readMAC: Bool { hits.contains("getifaddrs") }
    var readHostUUID: Bool { hits.contains("gethostuuid") }
    var readModel: Bool { hits.contains("hwModel") }
    var readCPU: Bool { hits.contains("cpuBrand") }
    var readRAMSize: Bool { hits.contains("ramSize") || hits.contains("physicalMemory") }
    var readGPU: Bool { hits.contains("gpuName") }
    var readSSD: Bool { hits.contains("ssdSerial") }
    var readBattery: Bool { hits.contains("batterySerial") }
    var injectedCookie: Bool { hits.contains("cookieStorage") }
}

enum RobloxStatus: Equatable {
    case notRunning
    case runningUnspoofed
    case runningSpoofed(pid: Int32, sessionID: String, evidence: InjectionEvidence)
}

// MARK: - Spoof / revert flow

enum FlowKind: Equatable {
    case spoof
    case revert
}

enum FlowPhase: Equatable {
    case running
    case success
    case failed
}

enum FlowLogState: Equatable {
    case running
    case done
    case failed
}

struct FlowLogItem: Identifiable, Equatable {
    let id: UUID
    var text: String
    var detail: String?
    var state: FlowLogState
}

struct FlowState: Equatable {
    var kind: FlowKind
    var title: String
    var phase: FlowPhase = .running
    var progress: Double = 0
    var logs: [FlowLogItem] = []
    var errorMessage: String?
}

struct FlowError: LocalizedError {
    let message: String
    init(_ message: String) { self.message = message }
    var errorDescription: String? { message }
}

// MARK: - Banner

struct Banner: Identifiable, Equatable {
    enum Kind: Equatable {
        case info
        case success
        case error
    }

    let id: UUID
    let kind: Kind
    let text: String
}
