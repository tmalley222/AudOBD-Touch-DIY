import Foundation
import Security

struct Request: Encodable, Sendable {
    let op: String
    var port: String?
    var interrupt: Bool?
    var token: String?
    var digest: String?
    init(_ op: String, port: String? = nil, interrupt: Bool? = nil, token: String? = nil, digest: String? = nil) {
        self.op = op
        self.port = port
        self.interrupt = interrupt
        self.token = token
        self.digest = digest
    }
    func send(to file: FileHandle) throws {
        var bytes = try JSONEncoder().encode(self)
        bytes.append(10)
        try file.write(contentsOf: bytes)
    }
}

struct Message: Decodable {
    let event: String
    let ports: [String]?
    let version, id, suffix, token, stage, code, data, digest: String?
    let percent, index: Int?
    let demo, changed: Bool?
    let hint: TouchHint?
}

enum TouchHint: String, Decodable, Sendable {
    case press, lift, miss, unstable, signal
}

enum Event: Sendable {
    case ports([String], String)
    case checking, touch
    case touchFeedback(TouchHint)
    case ready(suffix: String, version: String, token: String)
    case progress(Phase, Int)
    case secured(URL)
    case complete(version: String, changed: Bool)
    case failure(String)
}
enum Phase: String, Sendable { case backup, write, verify, boot }

/// Validate the wire format on a dedicated reader. No raw engine output reaches the UI.
struct Decoder {
    var demo: Bool
    var scanning: Bool
    private(set) var ended = false
    private var device: String?
    private var buffer = Data()
    private var sealed = false
    private var touched = false
    private var phase: Phase?
    private let store: (Data, String, String) throws -> URL

    init(demo: Bool, scanning: Bool, store: @escaping (Data, String, String) throws -> URL = BackupVault.save) {
        self.demo = demo
        self.scanning = scanning
        self.store = store
    }

    mutating func handle(_ line: Data, reply: (Request) throws -> Void) throws -> Event? {
        guard !ended, line.count <= 180_000 else { throw BackupError.invalid }
        let m = try JSONDecoder().decode(Message.self, from: line)
        if m.event == "error", let code = m.code {
            ended = true
            return .failure(code)
        }
        if scanning {
            guard m.event == "devices", let ports = m.ports, let version = m.version else { throw BackupError.invalid }
            ended = true
            return .ports(ports, version)
        }
        switch m.event {
        case "checking": return .checking
        case "touch":
            guard !touched, device == nil else {throw BackupError.invalid}
            touched = true
            return .touch
        case "touch_feedback":
            guard touched, !demo, device == nil, let hint=m.hint else {throw BackupError.invalid}
            return .touchFeedback(hint)
        case "ready":
            guard touched, device == nil, m.demo == demo, let id = m.id, BackupVault.validHex(id, length: 64),
                  let token = m.token, BackupVault.validHex(token, length: 32),
                  let suffix = m.suffix, suffix.count == 4, let version = m.version else { throw BackupError.invalid }
            device = id
            return .ready(suffix: suffix, version: version, token: token)
        case "progress":
            guard device != nil, let stage = Phase(rawValue: m.stage ?? ""), let n = m.percent,
                  (0...100).contains(n), stage != .write || demo || sealed else { throw BackupError.invalid }
            if stage != phase {
                switch (phase, stage) {
                case (nil, .backup), (.backup, .write), (.backup, .verify), (.write, .verify), (.verify, .boot): break
                default: throw BackupError.invalid
                }
                phase = stage
            }
            return .progress(stage, n)
        case "block":
            guard !demo, !sealed, phase == .backup, device != nil, m.index == buffer.count / BackupVault.block,
                  buffer.count < BackupVault.length, let b64 = m.data,
                  let block = Data(base64Encoded: b64), block.count == BackupVault.block else { throw BackupError.invalid }
            buffer.append(block)
            return nil
        case "seal":
            guard !demo, !sealed, phase == .backup, let device, let token = m.token, BackupVault.validHex(token, length: 32),
                  let digest = m.digest, buffer.count == BackupVault.length, BackupVault.digest(buffer) == digest else { throw BackupError.invalid }
            let url: URL
            do {
                url = try store(buffer, device, digest)
            } catch { throw BackupError.persistence }
            buffer.resetBytes(in: 0..<buffer.count)
            sealed = true
            try reply(Request("saved", token: token, digest: digest))
            return .secured(url)
        case "complete":
            guard device != nil, phase == .boot, m.demo == demo, let version = m.version, let changed = m.changed,
                  demo || !changed || sealed else { throw BackupError.invalid }
            ended = true
            return .complete(version: version, changed: changed)
        default: throw BackupError.invalid
        }
    }
}

@MainActor
final class Engine {
    typealias Callback = @MainActor @Sendable (Event) -> Void
    private let process = Process()
    private let input = Pipe()
    private let output = Pipe()
    static var helper: URL {
        #if SWIFT_PACKAGE
        // Development only. Packaged apps always use the helper inside their own signed bundle.
        let file = URL(fileURLWithPath: #filePath)
        return (0..<4).reduce(file) { u, _ in u.deletingLastPathComponent() }
            .appendingPathComponent("build/engine-host")
        #else
        return Bundle.main.bundleURL.appendingPathComponent("Contents/Helpers/audobd-engine")
        #endif
    }
    #if !SWIFT_PACKAGE
    // The app signature seals both the helper and the embedded release.
    // Validate before opening a port even when an earlier scan succeeded.
    static func checkBundle() -> Bool {
        var code: SecStaticCode?
        guard SecStaticCodeCreateWithPath(Bundle.main.bundleURL as CFURL, [], &code) == errSecSuccess,
              let code else { return false }
        return SecStaticCodeCheckValidity(code, SecCSFlags(rawValue: kSecCSCheckNestedCode).union(.noNetworkAccess), nil) == errSecSuccess
    }
    private static let intactAtLaunch = checkBundle()
    #endif

    func start(_ request: Request, callback: @escaping Callback) throws {
        #if !SWIFT_PACKAGE
        guard Self.intactAtLaunch, request.op != "check" || Self.checkBundle() else {
            callback(.failure("package"))
            return
        }
        #endif
        process.executableURL = Self.helper
        process.standardInput = input
        process.standardOutput = output
        process.standardError = FileHandle.nullDevice
        process.environment = [:]
        try process.run()
        try send(request)
        let source = output.fileHandleForReading
        let reply = input.fileHandleForWriting
        DispatchQueue.global(qos: .userInitiated).async {
            var decoder = Decoder(demo: request.op == "demo", scanning: request.op == "scan")
            var pending = Data()
            defer { try? reply.close(); try? source.close() }
            func emit(_ event: Event) { DispatchQueue.main.async { callback(event) } }
            do {
                while !decoder.ended {
                    let chunk = source.availableData
                    if chunk.isEmpty { throw BackupError.invalid }
                    pending.append(chunk)
                    while let newline = pending.firstIndex(of: 10) {
                        let line = Data(pending[..<newline])
                        pending.removeSubrange(...newline)
                        if let event = try decoder.handle(line, reply: { try $0.send(to: reply) }) {
                            emit(event)
                        }
                    }
                    guard pending.count <= 180_000 else { throw BackupError.invalid }
                }
            } catch BackupError.persistence { emit(.failure("vault")) }
              catch { emit(.failure("protocol")) }
        }
    }
    func send(_ request: Request) throws { try request.send(to: input.fileHandleForWriting) }
    func cancel() { try? send(Request("cancel")) }
}
