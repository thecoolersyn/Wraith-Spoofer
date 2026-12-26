import CryptoKit
import Foundation
import Security

enum AccountCryptoError: LocalizedError {
    case encryptFailed

    var errorDescription: String? {
        "Couldn't encrypt an account cookie."
    }
}

/// Encrypts saved Roblox session cookies at rest with AES-256-GCM. The random
/// key lives in the app's private data folder (0600 inside a 0700 folder).
enum AccountCrypto {
    static let keySize = 32
    private static let prefix = "v1:"

    static func loadOrCreateKey(at url: URL) -> SymmetricKey? {
        let fm = FileManager.default
        if let data = try? Data(contentsOf: url), data.count == keySize {
            return SymmetricKey(data: data)
        }
        var bytes = [UInt8](repeating: 0, count: keySize)
        if SecRandomCopyBytes(kSecRandomDefault, bytes.count, &bytes) != errSecSuccess {
            for index in bytes.indices {
                bytes[index] = UInt8.random(in: 0...255)
            }
        }
        let keyData = Data(bytes)
        do {
            try fm.createDirectory(at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
            try keyData.write(to: url, options: .atomic)
            try? fm.setAttributes([.posixPermissions: 0o600], ofItemAtPath: url.path)
            return SymmetricKey(data: keyData)
        } catch {
            return nil
        }
    }

    static func encrypt(_ plaintext: String, key: SymmetricKey) -> String? {
        guard let data = plaintext.data(using: .utf8),
              let sealed = try? AES.GCM.seal(data, using: key),
              let combined = sealed.combined else {
            return nil
        }
        return prefix + combined.base64EncodedString()
    }

    static func decrypt(_ encoded: String, key: SymmetricKey) -> String? {
        guard encoded.hasPrefix(prefix) else { return nil }
        let payload = String(encoded.dropFirst(prefix.count))
        guard let combined = Data(base64Encoded: payload),
              let box = try? AES.GCM.SealedBox(combined: combined),
              let opened = try? AES.GCM.open(box, using: key),
              let text = String(data: opened, encoding: .utf8) else {
            return nil
        }
        return text
    }
}
