import CryptoKit
import Foundation
import Security

enum BackupError: Error { case invalid, keyUnavailable, damaged, persistence }

/// Keep pairing credentials out of diagnostics, shared locations and plaintext files.
/// The AES key stays in this Mac's login keychain. No network access is needed.
struct BackupVault {
    static let length = 4 * 1024 * 1024
    static let block = 128 * 1024
    static let service = "org.example.audobdtouch.demo.snapshot.v1"
    static var folder: URL {
        URL.applicationSupportDirectory.appending(path: "AudOBD Suite DIY/Backups", directoryHint: .isDirectory)
    }
    private static func key() throws -> SymmetricKey {
        let find: [CFString: Any] = [
            kSecClass: kSecClassGenericPassword,
            kSecAttrService: service,
            kSecAttrAccount: "USB backups",
            kSecAttrSynchronizable: false
        ]
        var query = find
        query[kSecReturnData] = true
        query[kSecMatchLimit] = kSecMatchLimitOne
        var result: CFTypeRef?
        let status = SecItemCopyMatching(query as CFDictionary, &result)
        if status == errSecSuccess, let raw = result as? Data, raw.count == 32 {
            return SymmetricKey(data: raw)
        }
        guard status == errSecItemNotFound else { throw BackupError.keyUnavailable }
        let fresh = SymmetricKey(size: .bits256)
        var item = find
        item[kSecValueData] = fresh.withUnsafeBytes { Data($0) }
        item[kSecAttrAccessible] = kSecAttrAccessibleWhenUnlockedThisDeviceOnly
        guard SecItemAdd(item as CFDictionary, nil) == errSecSuccess else { throw BackupError.keyUnavailable }
        // Read the key back before relying on it.
        guard SecItemCopyMatching(query as CFDictionary, &result) == errSecSuccess,
              let saved = result as? Data, SymmetricKey(data: saved) == fresh else { throw BackupError.keyUnavailable }
        return fresh
    }

    static func save(_ data: Data, id: String, digest: String) throws -> URL {
        try seal(data, id: id, digest: digest, key: key(), directory: folder)
    }

    static func digest(_ data: Data) -> String {
        SHA256.hash(data: data).map { String(format: "%02x", $0) }.joined()
    }
    static func validHex(_ text: String, length: Int) -> Bool {
        text.utf8.count == length && text.utf8.allSatisfy { (48...57).contains($0) || (97...102).contains($0) }
    }
    static func seal(_ data: Data, id: String, digest: String, key: SymmetricKey, directory: URL) throws -> URL {
        guard data.count == length, validHex(id, length: 64), Self.digest(data) == digest else { throw BackupError.invalid }
        let fm = FileManager.default
        try fm.createDirectory(at: directory, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
        let parent = try fm.attributesOfItem(atPath: directory.path)
        guard parent[.type] as? FileAttributeType == .typeDirectory,
              (parent[.ownerAccountID] as? NSNumber)?.uint32Value == getuid(),
              (parent[.posixPermissions] as? NSNumber)?.intValue == 0o700 else {
            throw BackupError.persistence
        }
        let target = directory.appendingPathComponent(id + "-" + digest + ".aobbackup")
        let aad = Data((service + "/" + id + "/" + digest).utf8)
        if !fm.fileExists(atPath: target.path) {
            guard let encrypted = try AES.GCM.seal(data, using: key, authenticating: aad).combined else {
                throw BackupError.damaged
            }
            try encrypted.write(to: target, options: [.atomic])
            try fm.setAttributes([.posixPermissions: 0o600], ofItemAtPath: target.path)
        }
        // Never overwrite the only original with a later partial installation.
        let attrs = try fm.attributesOfItem(atPath: target.path)
        guard attrs[.type] as? FileAttributeType == .typeRegular,
              (attrs[.ownerAccountID] as? NSNumber)?.uint32Value == getuid(),
              (attrs[.posixPermissions] as? NSNumber)?.intValue == 0o600,
              (attrs[.size] as? NSNumber)?.intValue == data.count + 28 else { throw BackupError.damaged }
        let file = try FileHandle(forWritingTo: target)
        defer { try? file.close() }
        try file.synchronize()
        let box = try AES.GCM.SealedBox(combined: Data(contentsOf: target))
        let copy = try AES.GCM.open(box, using: key, authenticating: aad)
        guard copy == data else { throw BackupError.damaged }
        return target
    }
}
