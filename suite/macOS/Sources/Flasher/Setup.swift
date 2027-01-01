import AppKit
import Foundation
import SwiftUI

enum Step: Equatable {
    case discovery, checking, touch, ready, running(Phase), done, problem(String)
}

struct InstallerCopy {
    let title: String
    let detail: String
    let status: String

    init(_ title: String, _ detail: String, status: String) {
        self.title = title
        self.detail = detail
        self.status = status
    }

    static func discovery(count: Int, scanned: Bool, repair: Bool) -> Self {
        switch count {
        case 0:
            return Self(repair ? "Connect the gauge to repair" : "Connect your display",
                        "Plug your ELEGOO E32R28T directly into this Mac with a USB‑C data cable.",
                        status: scanned ? "No display detected" : "Looking for a display…")
        case 1:
            return Self(repair ? "Repair AudOBD Touch" : "Set up AudOBD Touch",
                        "The screen check restarts your ELEGOO E32R28T. You can cancel after the test without changing the software.",
                        status: "USB device detected")
        default:
            return Self("Leave one display connected",
                        "Keep your ELEGOO E32R28T plugged in and disconnect the other USB displays or adapters.",
                        status: "Multiple USB devices")
        }
    }

    static func touch(_ hint: TouchHint, demo: Bool) -> Self {
        if demo {
            return Self("Click the blue circle",
                        "Use your mouse or press Return. On a real gauge, press the circle on its touchscreen.",
                        status: "Demo touchscreen")
        }
        switch hint {
        case .press:
            return Self("Press the blue circle on the gauge",
                        "Hold the center for about half a second. Lift your finger when the circle turns green.",
                        status: "Waiting for touch")
        case .lift:
            return Self("Lift your finger",
                        "Wait until the gauge is ready before pressing the circle again.",
                        status: "Touch detected")
        case .miss:
            return Self("Press the center of the circle",
                        "The gauge detected a touch outside the circle. Lift your finger and try again.",
                        status: "Touch detected")
        case .unstable:
            return Self("Hold your finger steady",
                        "Keep your finger on the center of the blue circle until it turns green.",
                        status: "Touch detected")
        case .signal:
            return Self("The touchscreen isn’t responding",
                        "Cancel the test, unplug the display and reconnect it. Then try the screen check again.",
                        status: "No touch signal")
        }
    }

    static func confirmation(repair: Bool, demo: Bool, suffix: String) -> Self {
        if demo {
            return Self(repair ? "Preview the repair" : "Preview the installation",
                        "The demo uses a virtual gauge. It won’t change your display or save a backup.",
                        status: "Screen check passed")
        }
        return Self(repair ? "Repair AudOBD Touch?" : "Install AudOBD Touch?",
                    "This replaces the software on display •••• \(suffix). Your Mac will save and verify an encrypted backup first.",
                    status: "Screen check passed")
    }

    static func progress(_ phase: Phase, repair: Bool, demo: Bool, hasBackup: Bool) -> Self {
        switch phase {
        case .backup:
            return Self(demo ? "Reading the demo gauge" : "Reading the display",
                        demo ? "On a real gauge, the installer backs up the existing software and settings before making changes."
                             : "Keep the USB cable connected. Your Mac may ask for Keychain access to save the encrypted backup.",
                        status: demo ? "Step 1 of 4" : "Preparing backup")
        case .write:
            return Self(repair ? "Repairing AudOBD Touch" : "Installing AudOBD Touch",
                        demo ? "With a real gauge, leave the USB cable connected even if the screen goes dark."
                             : "Keep the USB cable connected and your Mac awake. The screen may go dark for a few minutes.",
                        status: demo ? "Step 2 of 4" : hasBackup ? "Backup saved" : "Keep USB connected")
        case .verify:
            return Self("Checking software and settings",
                        "The installer checks that the gauge has the expected firmware and kept your settings.",
                        status: demo ? "Step 3 of 4" : hasBackup ? "Backup saved" : "No changes needed")
        case .boot:
            return Self(demo ? "Restarting the demo gauge" : "Restarting the gauge",
                        demo ? "The installer checks that the gauge starts with the expected firmware."
                             : "Keep the gauge plugged in while the screen and Bluetooth start up.",
                        status: demo ? "Step 4 of 4" : "Waiting for startup")
        }
    }

    static func completion(repair: Bool, demo: Bool, changed: Bool, version: String) -> Self {
        if demo {
            return Self("Demo complete",
                        "To \(repair ? "repair" : "set up") your gauge, exit the demo and connect the display with a USB‑C data cable.",
                        status: "No changes to your gauge")
        }
        let result = repair ? "Repair complete" : "AudOBD Touch is installed"
        return Self(changed ? result : "Already up to date",
                    "Check that the screen responds to touch. Unplug the gauge before inserting a microSD card or fitting the case.",
                    status: "Firmware \(version)")
    }

    static func error(_ fault: String, repair: Bool, demo: Bool, hasBackup: Bool) -> Self {
        if demo && fault == "interrupted" {
            return Self("USB connection interrupted",
                        "If this happens during setup, reconnect the same display and repeat the screen check. You can retry the demo without a cable.",
                        status: "Demo paused")
        }
        if demo && fault != "missing" && fault != "package" {
            return Self("The demo stopped", "Exit the demo and try again. The demo doesn’t use your USB connection.",
                        status: "Demo unavailable")
        }
        let stopped = hasBackup ? "Backup saved" : "Setup stopped"
        switch fault {
        case "missing":
            return Self("The installer couldn’t start",
                        "Quit this app and reopen it. If the problem continues, replace the app with a fresh copy.",
                        status: "Installer unavailable")
        case "package":
            return Self("Software verification failed",
                        "This app or its firmware may be damaged. Get a fresh copy of the app before trying again.",
                        status: "No changes made")
        case "port":
            return Self("Can’t open the USB connection",
                        "Connect one display directly to this Mac. Close any other app using the display, then try again.",
                        status: "USB unavailable")
        case "connection":
            return Self("The display isn’t responding",
                        "Reconnect the same display directly to this Mac. If the screen lights up but the check still fails, try another USB‑C data cable.",
                        status: "USB connection lost")
        case "protected":
            return Self("This display is locked",
                        "Its security settings prevent changes to the software. Use a different ELEGOO E32R28T.",
                        status: "No changes made")
        case "unsupported":
            return Self("This display isn’t supported",
                        "Check the model on the board. This installer requires an ELEGOO E32R28T with a touchscreen.",
                        status: "No changes made")
        case "layout":
            return Self("Unrecognized display software",
                        "The installer can’t safely replace the software on this display. Keep any previous backup for support.",
                        status: "No changes made")
        case "newer":
            return Self("Newer firmware already installed",
                        "This installer can’t replace a newer version. Use a newer copy of the app.",
                        status: "No changes made")
        case "different":
            return Self("The display changed",
                        "Reconnect the display you tested and run the screen check again.",
                        status: "No changes made")
        case "probe":
            return Self("The screen test didn’t start",
                        "Reconnect the display directly to this Mac with a USB‑C data cable. Then repeat the screen check.",
                        status: "No changes made")
        case "touch_timeout":
            return Self("The screen test timed out",
                        "Restart the test. Wait for the blue circle on the gauge, then press its center for half a second.",
                        status: "No changes made")
        case "touch_signal":
            return Self("No signal from the touchscreen",
                        "Reconnect the display and try once more. If this happens again, stop and check the touchscreen connection.",
                        status: "No changes made")
        case "expired":
            return Self("The screen check expired",
                        "Run the test again. When the circle turns green, confirm on this Mac within three minutes.",
                        status: "No changes made")
        case "backup":
            return Self("Couldn’t read the display",
                        "The backup was incomplete. Connect the same display directly to this Mac with a USB‑C data cable and try again.",
                        status: "No changes made")
        case "vault":
            return Self("Couldn’t save the encrypted backup",
                        "Check that your Mac has free disk space and your login keychain is unlocked. Then try again.",
                        status: "No changes made")
        case "write", "interrupted":
            return Self(repair ? "Repair interrupted" : "Installation interrupted",
                        "The gauge may not start. Reconnect the same display with a USB‑C data cable and repeat the screen check to retry.",
                        status: stopped)
        case "verify":
            return Self("Couldn’t verify the gauge",
                        "The software or settings failed the check. Try again with the same gauge and a different USB‑C data cable.",
                        status: stopped)
        case "boot":
            return Self("Couldn’t confirm startup",
                        "The software passed verification. Check the gauge now. If the screen stays dark, reconnect it and repeat the screen check.",
                        status: stopped)
        default:
            return Self("The installer stopped responding",
                        "Keep the display plugged in. If it restarts, check the screen before opening the installer again.",
                        status: stopped)
        }
    }
}

@MainActor
final class Setup: ObservableObject {
    var repair=false
    @Published private(set) var step = Step.discovery
    @Published private(set) var ports: [String] = []
    @Published private(set) var scanned = false
    @Published private(set) var demo = false
    @Published private(set) var touchHint: TouchHint = .press
    @Published private(set) var touchStarted = Date()
    @Published private(set) var version = ""
    @Published private(set) var suffix = ""
    @Published private(set) var percent = 0
    @Published private(set) var backup: URL?
    @Published private(set) var changed = false
    @Published private(set) var cancelling = false
    @Published var showHelp = false
    @Published var confirmBoard = false
    private var token: String?
    private var session: Engine?
    private var requestID = UUID()
    private var activity: NSObjectProtocol?
    private var expiry: Task<Void, Never>?

    var busy: Bool { if case .running = step { return true }; return false }
    var found: Bool { ports.count == 1 }
    var canCancel: Bool { [.ready,.touch,.checking].contains(step) }
    var copy: InstallerCopy {
        switch step {
        case .discovery:
            return InstallerCopy("Practice with a virtual display", "Choose Try demo below. This source build cannot connect to USB hardware.", status:"Simulation only")
        case .checking:
            if demo {
                return InstallerCopy("Preparing the demo", "You can use your mouse or keyboard for the screen check.", status: "Demo gauge")
            }
            return InstallerCopy("Starting the screen test",
                                 "Keep the USB cable connected. Wait for the blue circle before touching the gauge.",
                                 status: "Checking the display")
        case .touch:
            return .touch(touchHint, demo: demo)
        case .ready:
            return .confirmation(repair: repair, demo: demo, suffix: suffix)
        case .running(let phase):
            return .progress(phase, repair: repair, demo: demo, hasBackup: backup != nil)
        case .done:
            return .completion(repair: repair, demo: demo, changed: changed, version: version)
        case .problem(let code):
            return .error(code, repair: repair, demo: demo, hasBackup: backup != nil)
        }
    }
    var status: String { cancelling ? "Canceling…" : copy.status }

    func discover() {
        guard step == .discovery, session == nil else {return}
        launch(Request("scan"))
    }
    func begin(simulating: Bool, fail: Bool = false) {
        guard !busy else {return}
        if !simulating && (!found || step != .discovery) {return}
        requestID = UUID()
        session = nil // only a passive enumeration may still be exiting
        demo = simulating
        backup = nil; token = nil; suffix = ""; percent = 0
        step = .checking
        launch(simulating ? Request("demo", interrupt: fail) : Request("check", port: ports[0]))
    }
    private func launch(_ request: Request) {
        let engine = Engine()
        session = engine
        let id = UUID()
        requestID = id
        do {
            try engine.start(request) { [weak self] event in
                guard let self, self.requestID == id else {return}
                self.accept(event)
            }
        } catch { finish(.problem("missing")) }
    }
    private func send(_ request: Request) {
        guard let session else {finish(.problem("protocol"));return}
        do { try session.send(request) } catch {finish(.problem("protocol"))}
    }
    func tap() {
        guard demo, step == .touch, !cancelling else {return}
        step = .checking
        send(Request("tap"))
    }
    func confirm() {
        guard step == .ready, let token, !cancelling else {return}
        expiry?.cancel()
        self.token = nil
        activity = ProcessInfo.processInfo.beginActivity(options: [.userInitiated, .idleSystemSleepDisabled],
                                                        reason: "Verifying and installing AudOBD Touch")
        step = .running(.backup)
        send(Request("install",token:token))
    }
    func cancel() {
        guard canCancel, !cancelling else {return}
        cancelling = true
        expiry?.cancel()
        session?.cancel()
    }
    func reset() {
        guard !busy else {return}
        demo = false; cancelling = false; scanned = false
        ports = []; backup = nil; step = .discovery
        discover()
    }
    private func finish(_ newStep: Step) {
        expiry?.cancel(); expiry = nil
        if let activity {ProcessInfo.processInfo.endActivity(activity); self.activity = nil}
        session = nil; token = nil; cancelling = false; requestID = UUID()
        step = newStep
    }
    private func accept(_ event: Event) {
        switch event {
        case let .ports(names, release):
            if names != ports { ports = names }
            if version != release { version = release }
            if !scanned {scanned = true}
            session = nil
        case .checking: step = .checking
        case .touch:
            touchHint = .press
            touchStarted = Date()
            step = .touch
        case .touchFeedback(let hint):
            guard step == .touch, !demo, !cancelling else {return}
            touchHint = hint
        case let .ready(last,release,challenge):
            suffix = last; version = release; token = challenge; step = .ready
            if !demo {
                expiry = Task { [weak self] in
                    do { try await Task.sleep(for: .seconds(175)) } catch {return}
                    guard let self, self.step == .ready else {return}
                    self.session?.cancel()
                    self.finish(.problem("expired"))
                }
            }
        case let .progress(phase,n):
            guard busy else {session?.cancel(); finish(.problem("protocol"));return}
            if step != .running(phase) {step = .running(phase)}
            percent = n
        case let .secured(url): backup = url
        case let .complete(release,wrote):
            guard step == .running(.boot), release == version else { finish(.problem("protocol"));return }
            changed = wrote; finish(.done)
        case let .failure(code):
            if cancelling || code == "cancelled" {finish(.discovery); reset()}
            else {finish(.problem(code))}
        }
    }
}
