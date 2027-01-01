import AppKit
import Foundation

// The download and upload logic lives in tools/flasher.py. Only the dedicated
// JSON pipe can move the UI to the next step. Diagnostics stay on this Mac.
struct Message: Decodable {
    let stage: String
    let token, label, port, version: String?
    let index, count: Int?
}

enum Stage: String {
    case welcome, prepare, check, package, build, scan
    case unplug, connect, retry, searching, review, verifying, upload, done
    case stopped, failed, interrupted
    var writing: Bool { self == .verifying || self == .upload }
    var asks: Bool { [.unplug, .connect, .retry, .review].contains(self) }
    var step: Int {
        switch self {
        case .unplug, .connect, .retry, .searching, .scan: return 2
        case .review, .verifying, .upload, .done, .interrupted: return 3
        default: return 1
        }
    }
}

@MainActor final class Installer: ObservableObject {
    @Published var stage = Stage.welcome
    @Published var acknowledged = false
    @Published var help = false
    @Published var details = ""
    @Published var port = ""
    @Published var version = ""
    @Published var started = Date()
    private var child: Process?
    private var input: FileHandle?
    private var token: String?
    private var activity: NSObjectProtocol?
    private var cancelled = false
    private var closeAfterStop = false
    private var succeeded = false
    private var busy = false
    private var problem: String?
    private var lockFD: Int32 = -1

    var running: Bool { child != nil }

    func start() {
        guard !running else { return }
        let fm = FileManager.default
        guard let payload = Bundle.main.url(forResource: "Touch", withExtension: "zip") else {
            fail("The app is incomplete. Get a fresh copy of AudOBD Flasher.")
            return
        }
        let cache = fm.homeDirectoryForCurrentUser.appendingPathComponent("Library/Caches/AudOBDFlasher")
        launch(payload: payload, cache: cache)
    }

    func launch(payload: URL, cache: URL) {
        guard !running else { return }
        let fm = FileManager.default
        let session = fm.temporaryDirectory.appendingPathComponent("AudOBD-" + UUID().uuidString)
        do {
            try fm.createDirectory(at: cache, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
            lockFD = open(cache.appendingPathComponent("window.lock").path, O_CREAT | O_CLOEXEC | O_RDWR, 0o600)
            guard lockFD >= 0, flock(lockFD, LOCK_EX | LOCK_NB) == 0 else {
                unlock()
                fail("Another setup may be running. Close other copies of Flasher and try again.")
                return
            }
            try fm.createDirectory(at: session, withIntermediateDirectories: false, attributes: [.posixPermissions: 0o700])
            let task = Process()
            task.executableURL = URL(fileURLWithPath: "/bin/bash")
            // Work outside the signed bundle, even when launched from a read-only disk.
            task.currentDirectoryURL = session
            task.arguments = ["-c", """
                set -eu
                umask 077
                /usr/bin/ditto -x -k "$1" .
                cd AudOBD-Touch
                exec /bin/bash tools/flash_mac.sh --mac-app
                """, "AudOBD", payload.path]
            task.environment = ["HOME": fm.homeDirectoryForCurrentUser.path, "TMPDIR": fm.temporaryDirectory.path,
                                "PATH": "/usr/bin:/bin:/usr/sbin:/sbin", "LANG": "en_US.UTF-8"]
            let replies = Pipe(), events = Pipe(), diagnostics = Pipe()
            task.standardInput = replies
            task.standardOutput = events
            task.standardError = diagnostics
            try task.run()
            input = replies.fileHandleForWriting
            child = task
            cancelled = false
            closeAfterStop = false
            acknowledged = false
            token = nil
            succeeded = false
            busy = false
            problem = nil
            port = ""
            version = ""
            details = ""
            started = Date()
            stage = .prepare
            // Consume both pipes continuously. Large compiler logs must never
            // stall the build. Nothing from a raw log goes into the window.
            let errors = diagnostics.fileHandleForReading
            DispatchQueue.global(qos: .utility).async {
                while !errors.availableData.isEmpty {}
            }
            let output = events.fileHandleForReading
            DispatchQueue.global(qos: .userInitiated).async { [weak self] in
                var buffer = Data()
                while true {
                    let chunk = output.availableData
                    if chunk.isEmpty { break }
                    buffer.append(chunk)
                    while let end = buffer.firstIndex(of: 10) {
                        let line = buffer[..<end]
                        if let event = try? JSONDecoder().decode(Message.self, from: line) {
                            DispatchQueue.main.async { [weak self] in self?.receive(event) }
                        }
                        buffer.removeSubrange(...end)
                    }
                }
                task.waitUntilExit()
                try? FileManager.default.removeItem(at: session)
                DispatchQueue.main.async { [weak self] in self?.finished(task.terminationStatus) }
            }
        } catch {
            unlock()
            try? fm.removeItem(at: session)
            fail("Couldn’t start setup. Check the free space on your Mac and reopen the app.")
        }
    }

    private func unlock() {
        if lockFD >= 0 { close(lockFD); lockFD = -1 }
    }

    private func fail(_ text: String) {
        details = text
        stage = .failed
    }

    private func receive(_ event: Message) {
        guard running, !cancelled else { return }
        if event.stage == "busy" { busy = true; return }
        if event.stage == "error" { problem = event.label; return }
        guard let next = Stage(rawValue: event.stage) else { return }
        switch (stage, next) {
        case (.prepare, .check), (.check, .build), (.package, .build), (.build, .scan),
             (.verifying, .upload): break
        case (.check, .package), (.package, .package):
            let names = ["esp-x32": "ESP32 compiler", "esp32-libs": "ESP32 libraries",
                         "esp32": "ESP32 support", "esptool_py": "USB installer",
                         "serial-monitor": "USB monitor", "serial-discovery": "USB detection",
                         "ctags": "Build utilities", "mdns-discovery": "Discovery tools",
                         "dfu-discovery": "Device tools"]
            let name = event.label ?? "Build tools"
            details = "\(names[name] ?? name)  ·  \(event.index ?? 1) of \(event.count ?? 10)"
        case (.scan, .unplug), (.scan, .connect), (.searching, .retry), (.searching, .review):
            guard let key = event.token, key.count == 32, key.allSatisfy(\.isHexDigit) else {
                stop(); return
            }
            if next == .review {
                guard let device = event.port, device.hasPrefix("/dev/cu."), let firmware = event.version else {
                    stop(); return
                }
                acknowledged = false
                port = device
                version = firmware
            }
            token = key
        case (.upload, .done):
            succeeded = true
            return // Wait for the uploader to exit successfully before showing success.
        default:
            return
        }
        stage = next
    }

    func answer() {
        guard running, stage.asks, let key = token, let pipe = input,
              stage != .review || acknowledged else { return }
        let reply = Data("\(stage.rawValue) \(key)\n".utf8)
        token = nil
        if stage == .review {
            stage = .verifying
            activity = ProcessInfo.processInfo.beginActivity(options: [.userInitiated, .idleSystemSleepDisabled],
                                                            reason: "Updating AudOBD Touch over USB")
        } else {
            stage = (stage == .unplug) ? .scan : .searching
        }
        do { try pipe.write(contentsOf: reply) }
        catch { try? pipe.close() }
    }

    func stop(close: Bool = false) {
        guard !stage.writing, let task = child, !cancelled else { return }
        closeAfterStop = close
        cancelled = true
        token = nil
        let waiting = stage.asks
        stage = .stopped
        try? input?.close()
        // EOF cancels an interactive request. A build can have children of
        // its own, so stop only our own dedicated process group.
        if !waiting && task.isRunning {
            let pid = task.processIdentifier
            if pid > 1 && getpgid(pid) == pid { killpg(pid, SIGTERM) }
            else { task.terminate() }
        }
    }

    private func finished(_ code: Int32) {
        if let activity { ProcessInfo.processInfo.endActivity(activity) }
        activity = nil
        try? input?.close()
        input = nil
        child = nil
        token = nil
        unlock()
        if closeAfterStop {
            NSApp.terminate(nil)
        } else if cancelled {
            stage = .welcome
        } else if succeeded && code == 0 {
            stage = .done
        } else if stage == .upload {
            stage = .interrupted
        } else if busy {
            fail("Another copy of Flasher is open. Close it before starting again.")
        } else if let problem {
            fail(problem)
        } else if stage.step >= 2 {
            fail("The display or build changed. Unplug all USB serial adapters, close other serial tools and try again.")
        } else if stage == .build {
            fail("The software didn’t finish building. Check free space and try again. Your display is unchanged.")
        } else {
            fail("Check your internet connection and free space, then try again. Completed downloads will be reused.")
        }
    }
}
