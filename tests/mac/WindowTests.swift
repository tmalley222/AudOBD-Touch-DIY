// Exercise the exact GUI session with an inert script. Never uses a board,
// launches the real toolchain or writes to the user's tool cache.
import Foundation

@main @MainActor struct WindowTests {
    static func waitFor(_ stage: Stage, in model: Installer) async throws {
        for _ in 0..<500 {
            if model.stage == stage { return }
            try await Task.sleep(nanoseconds: 20_000_000)
        }
        fatalError("Expected \(stage), got \(model.stage)")
    }

    static func main() async throws {
        signal(SIGPIPE, SIG_IGN)
        let fm = FileManager.default
        let root = fm.temporaryDirectory.appendingPathComponent("Window tests " + UUID().uuidString)
        defer { try? fm.removeItem(at: root) }
        let cache = root.appendingPathComponent("Cache")
        let tools = root.appendingPathComponent("AudOBD-Touch/tools")
        try fm.createDirectory(at: tools, withIntermediateDirectories: true)
        let payload = root.appendingPathComponent("test.zip")
        let model = Installer()

        func begin(_ script: String) throws {
            try script.write(to: tools.appendingPathComponent("flash_mac.sh"), atomically: true, encoding: .utf8)
            let zip = Process()
            zip.currentDirectoryURL = root
            zip.executableURL = URL(fileURLWithPath: "/usr/bin/zip")
            zip.arguments = ["-qr", "test.zip", "AudOBD-Touch"]
            try zip.run()
            zip.waitUntilExit()
            precondition(zip.terminationStatus == 0)
            model.launch(payload: payload, cache: cache)
        }

        let setup = #"""
        set -e
        test "$1" = --mac-app
        echo 'runtime.tar.gz: OK'
        echo '{"stage":"check"}'
        echo '{"stage":"package","label":"esp32","index":1,"count":2}'
        echo '{"stage":"build"}'
        echo '{"stage":"scan"}'
        echo '{"stage":"unplug","token":"11111111111111111111111111111111"}'
        read -r a
        test "$a" = 'unplug 11111111111111111111111111111111'
        echo '{"stage":"connect","token":"22222222222222222222222222222222"}'
        read -r a
        test "$a" = 'connect 22222222222222222222222222222222'
        echo '{"stage":"retry","token":"33333333333333333333333333333333"}'
        read -r a
        test "$a" = 'retry 33333333333333333333333333333333'
        echo '{"stage":"review","version":"demo","port":"/dev/cu.example","token":"44444444444444444444444444444444"}'
        read -r a
        test "$a" = 'review 44444444444444444444444444444444'
        echo '{"stage":"upload"}'
        """#
        for success in [true, false] {
            try begin(setup + (success ? "\necho '{\"stage\":\"done\"}'\n" : "\nexit 9\n"))
            for stage in [Stage.unplug, .connect, .retry] {
                try await waitFor(stage, in: model)
                model.answer()
                model.answer()
            }
            try await waitFor(.review, in: model)
            precondition(!model.acknowledged && model.version == "demo" && model.port == "/dev/cu.example")
            model.answer()
            precondition(model.stage == .review)
            model.acknowledged = true
            model.answer()
            model.stop()
            precondition(model.stage == .verifying)
            try await waitFor(success ? .done : .interrupted, in: model)
            precondition(!model.running)
        }
        try begin(setup)
        try await waitFor(.unplug, in: model)
        let duplicate = Installer()
        duplicate.launch(payload: payload, cache: cache)
        precondition(duplicate.stage == .failed)
        model.stop()
        try await waitFor(.welcome, in: model)
        try begin("echo '{\"stage\":\"check\"}'\necho '{\"stage\":\"build\"}'\nsleep 90\n")
        try await waitFor(.build, in: model)
        model.stop()
        try await waitFor(.welcome, in: model)
        try begin("echo '{\"stage\":\"done\"}'\n")
        try await waitFor(.failed, in: model)
        print("Window checks passed. Simulated USB only.")
    }
}
