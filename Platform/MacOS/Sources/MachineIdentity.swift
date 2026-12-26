import Foundation
import Security

enum IdentityGenerator {
    static let serialAlphabet = Array("0123456789ABCDEFGHJKLMNPQRSTUVWXYZ")
    static let hostAlphabet = Array("ABCDEFGHJKLMNPQRSTUVWXYZ23456789")
    static let hexLowerAlphabet = Array("0123456789abcdef")

    static func randomBytes(_ count: Int) -> [UInt8] {
        var bytes = [UInt8](repeating: 0, count: count)
        if SecRandomCopyBytes(kSecRandomDefault, count, &bytes) != errSecSuccess {
            for i in 0..<count {
                bytes[i] = UInt8.random(in: 0...255)
            }
        }
        return bytes
    }

    static func randomString(from alphabet: [Character], count: Int) -> String {
        let bytes = randomBytes(count * 2)
        var result = ""
        var index = 0
        while result.count < count {
            let value = Int(bytes[index % bytes.count]) % alphabet.count
            result.append(alphabet[value])
            index += 1
        }
        return result
    }

    static func serialNumber() -> String {
        randomString(from: serialAlphabet, count: 10)
    }

    static func hardwareUUID() -> String {
        var bytes = randomBytes(16)
        bytes[6] = (bytes[6] & 0x0F) | 0x40 // version 4
        bytes[8] = (bytes[8] & 0x3F) | 0x80 // RFC 4122 variant
        let hex = bytes.map { String(format: "%02X", $0) }.joined()
        let chars = Array(hex)
        return "\(String(chars[0..<8]))-\(String(chars[8..<12]))-\(String(chars[12..<16]))-\(String(chars[16..<20]))-\(String(chars[20..<32]))"
    }

    static func macAddress() -> String {
        var bytes = randomBytes(6)
        bytes[0] = (bytes[0] & 0xFC) | 0x02 // locally administered, unicast
        if bytes.allSatisfy({ $0 == 0 }) {
            bytes[5] = 0x01
        }
        return bytes.map { String(format: "%02x", $0) }.joined(separator: ":")
    }

    /// Apple batteries start with "D", SSDs use a 16-character hex serial,
    /// and RAM / CPU / GPU parts get a 12-character alphanumeric serial.
    static func componentSerial(for kind: HardwareKind, company: String) -> String {
        switch kind {
        case .ssd:
            return randomString(from: hexLowerAlphabet, count: 16)
        case .battery:
            if company.trimmingCharacters(in: .whitespacesAndNewlines).lowercased() == "apple" {
                return "D" + randomString(from: serialAlphabet, count: 16)
            }
            return randomString(from: serialAlphabet, count: 12)
        case .cpu, .gpu, .ram:
            return randomString(from: serialAlphabet, count: 12)
        }
    }

    static func hostnamePrefix(forModelIdentifier identifier: String) -> String {
        HardwareCatalog.productPrefix(forModelIdentifier: identifier)
    }

    static func hostname(modelIdentifier identifier: String) -> String {
        "\(hostnamePrefix(forModelIdentifier: identifier))-\(randomString(from: hostAlphabet, count: 4))"
    }

    static func newIdentity() -> MachineIdentity {
        let apple = HardwareCatalog.appleSiliconDefault()
        return MachineIdentity(
            id: UUID().uuidString.lowercased(),
            createdAt: Date(),
            serial: serialNumber(),
            hardwareUUID: hardwareUUID(),
            macAddress: macAddress(),
            hostname: hostname(modelIdentifier: apple.modelIdentifier),
            modelIdentifier: apple.modelIdentifier,
            hardware: apple.hardware
        )
    }

    /// Regenerates every serial / UUID / MAC / hostname while keeping the
    /// chosen companies and models. Used when spoofing again or after Revert
    /// so the next spoof is a fresh machine identity.
    static func reroll(_ identity: MachineIdentity) -> MachineIdentity {
        var updated = identity
        updated.id = UUID().uuidString.lowercased()
        updated.createdAt = Date()
        updated.serial = serialNumber()
        updated.hardwareUUID = hardwareUUID()
        updated.macAddress = macAddress()
        updated.hostname = hostname(modelIdentifier: identity.modelIdentifier)
        updated.hardware.cpu.serial = componentSerial(for: .cpu, company: updated.hardware.cpu.company)
        updated.hardware.gpu.serial = componentSerial(for: .gpu, company: updated.hardware.gpu.company)
        updated.hardware.ram.serial = componentSerial(for: .ram, company: updated.hardware.ram.company)
        updated.hardware.ssd.serial = componentSerial(for: .ssd, company: updated.hardware.ssd.company)
        updated.hardware.battery.serial = componentSerial(for: .battery, company: updated.hardware.battery.company)
        return updated
    }

    /// Trims whitespace and normalizes the MAC address to lowercase.
    static func normalized(_ identity: MachineIdentity) -> MachineIdentity {
        var copy = identity
        copy.id = copy.id.trimmingCharacters(in: .whitespacesAndNewlines)
        copy.serial = copy.serial.trimmingCharacters(in: .whitespacesAndNewlines)
        copy.hardwareUUID = copy.hardwareUUID.trimmingCharacters(in: .whitespacesAndNewlines)
        copy.macAddress = copy.macAddress.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
        copy.hostname = copy.hostname.trimmingCharacters(in: .whitespacesAndNewlines)
        copy.modelIdentifier = copy.modelIdentifier.trimmingCharacters(in: .whitespacesAndNewlines)

        func clean(_ part: HardwarePart) -> HardwarePart {
            HardwarePart(
                company: part.company.trimmingCharacters(in: .whitespacesAndNewlines),
                model: part.model.trimmingCharacters(in: .whitespacesAndNewlines),
                serial: part.serial.trimmingCharacters(in: .whitespacesAndNewlines)
            )
        }
        copy.hardware.cpu = clean(copy.hardware.cpu)
        copy.hardware.gpu = clean(copy.hardware.gpu)
        copy.hardware.ram = clean(copy.hardware.ram)
        copy.hardware.ssd = clean(copy.hardware.ssd)
        copy.hardware.battery = clean(copy.hardware.battery)
        return copy
    }

    static func isValidUUID(_ value: String) -> Bool {
        let parts = value.split(separator: "-", omittingEmptySubsequences: false)
        guard parts.count == 5, parts.map(\.count) == [8, 4, 4, 4, 12] else { return false }
        let hex = CharacterSet(charactersIn: "0123456789ABCDEFabcdef")
        return parts.allSatisfy { $0.unicodeScalars.allSatisfy { hex.contains($0) } }
    }

    static func isValidMAC(_ value: String) -> Bool {
        let parts = value.split(separator: ":", omittingEmptySubsequences: false)
        guard parts.count == 6, parts.allSatisfy({ $0.count == 2 }) else { return false }
        let hex = CharacterSet(charactersIn: "0123456789abcdefABCDEF")
        guard parts.allSatisfy({ $0.unicodeScalars.allSatisfy { hex.contains($0) } }) else { return false }
        guard let first = UInt8(parts[0], radix: 16) else { return false }
        let locallyAdministered = (first & 0x02) != 0
        let unicast = (first & 0x01) == 0
        return locallyAdministered && unicast
    }

    static func isValidMACAddress(_ value: String) -> Bool {
        let parts = value.split(separator: ":", omittingEmptySubsequences: false)
        guard parts.count == 6, parts.allSatisfy({ $0.count == 2 }) else { return false }
        let hex = CharacterSet(charactersIn: "0123456789abcdefABCDEF")
        return parts.allSatisfy { $0.unicodeScalars.allSatisfy { hex.contains($0) } }
    }

    static func isValidSerial(_ value: String) -> Bool {
        value.count == 10 && value.unicodeScalars.allSatisfy { serialAlphabet.contains(Character($0)) }
    }

    static func isValidCustomSerial(_ value: String) -> Bool {
        let trimmed = value.trimmingCharacters(in: .whitespacesAndNewlines)
        guard (4...24).contains(trimmed.count) else { return false }
        return trimmed.unicodeScalars.allSatisfy { scalar in
            (scalar >= "A" && scalar <= "Z") || (scalar >= "a" && scalar <= "z") || (scalar >= "0" && scalar <= "9")
        }
    }

    static func isValidHostname(_ value: String) -> Bool {
        guard !value.isEmpty, value.count <= 63 else { return false }
        return value.unicodeScalars.allSatisfy { scalar in
            scalar == "-" || (scalar >= "A" && scalar <= "Z") || (scalar >= "a" && scalar <= "z") || (scalar >= "0" && scalar <= "9")
        }
    }

    static func isValidModelIdentifier(_ value: String) -> Bool {
        let trimmed = value.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty, trimmed.count <= 48 else { return false }
        return trimmed.unicodeScalars.allSatisfy { scalar in
            scalar.value >= 0x21 && scalar.value <= 0x7E
        }
    }

    static func isValidCompany(_ value: String) -> Bool {
        let trimmed = value.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty, trimmed.count <= 48 else { return false }
        return trimmed.unicodeScalars.allSatisfy { $0.value >= 0x20 && $0.value <= 0x7E }
    }

    static func isValidModelName(_ value: String) -> Bool {
        let trimmed = value.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty, trimmed.count <= 64 else { return false }
        return trimmed.unicodeScalars.allSatisfy { $0.value >= 0x20 && $0.value <= 0x7E }
    }

    static func isValidComponentSerial(_ value: String) -> Bool {
        let trimmed = value.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty, trimmed.count <= 48 else { return false }
        return trimmed.unicodeScalars.allSatisfy { $0.value >= 0x21 && $0.value <= 0x7E }
    }
}

enum IdentityValidator {
    static func firstError(for identity: MachineIdentity, advanced: Bool = true, hasBattery: Bool = true) -> String? {
        let value = IdentityGenerator.normalized(identity)
        if !IdentityGenerator.isValidUUID(value.hardwareUUID) {
            return "Machine GUID must be a UUID like 9F3C2B7A-5D41-4E86-B0A2-7C1D5E9F4A63."
        }
        if !IdentityGenerator.isValidCustomSerial(value.serial) {
            return "Serial Number must be 4–24 letters or numbers."
        }
        if !IdentityGenerator.isValidMACAddress(value.macAddress) {
            return "MAC Address must be 6 hex pairs, like 3a:7f:22:19:c4:8b."
        }
        if !IdentityGenerator.isValidHostname(value.hostname) {
            return "Hostname can only use letters, numbers and dashes (max 63 characters)."
        }
        if !IdentityGenerator.isValidModelIdentifier(value.modelIdentifier) {
            return "Mac Model must be a short identifier like Mac15,6 (no spaces)."
        }
        for kind in HardwareKind.allCases {
            if kind == .battery && !hasBattery { continue }
            let part = value.hardware.part(for: kind)
            if !IdentityGenerator.isValidComponentSerial(part.serial) {
                return "\(kind.title) Serial Number can't be empty or contain spaces (max 48 characters)."
            }
            if advanced {
                if !IdentityGenerator.isValidCompany(part.company) {
                    return "\(kind.title) Company can't be empty (max 48 characters)."
                }
                if !IdentityGenerator.isValidModelName(part.model) {
                    return "\(kind.title) Model can't be empty (max 64 characters)."
                }
            }
        }
        if advanced && !(4...512).contains(value.hardware.ramSizeGB) {
            return "RAM Size must be between 4 and 512 GB."
        }
        return nil
    }
}
