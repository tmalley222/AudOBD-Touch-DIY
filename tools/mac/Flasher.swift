import AppKit
import SwiftUI

private let ice = Color(red: 0.59, green: 0.83, blue: 1)
private let muted = Color(red: 0.70, green: 0.74, blue: 0.80)
private let ink = Color(red: 0.047, green: 0.056, blue: 0.072)
private let good = Color(red: 0.44, green: 0.89, blue: 0.73)

private func artwork(_ name: String, _ ext: String) -> NSImage? {
    guard let url = Bundle.main.url(forResource: name, withExtension: ext) else { return nil }
    return NSImage(contentsOf: url)
}

struct ActionStyle: ButtonStyle {
    @Environment(\.isEnabled) private var enabled
    func makeBody(configuration: Configuration) -> some View {
        configuration.label.font(.system(size: 15, weight: .semibold))
            .foregroundStyle(ink).padding(.horizontal, 23).frame(height: 44)
            .background(Capsule().fill(ice)).contentShape(Capsule())
            .opacity(enabled ? (configuration.isPressed ? 0.75 : 1) : 0.4)
    }
}

struct FlasherView: View {
    @ObservedObject var model: Installer
    private var stage: Stage { model.stage }
    private var done: Bool { stage == .done }
    private let image = artwork("Touch", "webp")
    private let icon = artwork("AppIcon", "icns")

    var body: some View {
        VStack(spacing: 0) {
            HStack(spacing: 10) {
                Image(nsImage: icon ?? NSApp.applicationIconImage).resizable().frame(width: 40, height: 40)
                Text("AudOBD Flasher").font(.system(size: 20, weight: .semibold))
                Spacer()
                Button { model.help = true } label: {
                    Label("Setup help", systemImage: "questionmark.circle")
                        .font(.system(size: 14, weight: .medium)).foregroundStyle(ice)
                }.buttonStyle(.plain)
            }.padding(.horizontal, 30).padding(.top, 19).frame(height: 85)
            Divider()
            HStack(spacing: 22) {
                ForEach(1...3, id: \.self) { number in
                    let past = number < stage.step || done
                    let active = number == stage.step
                    HStack(spacing: 8) {
                        ZStack {
                            Circle().fill(past ? good : active ? ice : Color.white.opacity(0.10))
                            if past { Image(systemName: "checkmark").foregroundStyle(ink).font(.system(size: 12, weight: .bold)) }
                            else { Text("\(number)").font(.system(size: 13, weight: .bold)).foregroundStyle(active ? ink : muted) }
                        }.frame(width: 25, height: 25)
                        Text(["Prepare", "Connect", "Install"][number - 1])
                            .font(.system(size: 14, weight: .semibold))
                            .foregroundStyle(active || past ? .white : muted)
                    }.accessibilityElement(children: .combine)
                    if number < 3 { Rectangle().fill(past ? good.opacity(0.65) : .white.opacity(0.14)).frame(height: 1) }
                }
            }.padding(.horizontal, 54).frame(height: 75)
            HStack(spacing: 30) {
                ZStack {
                    RadialGradient(colors: [Color(red: 0.044, green: 0.08, blue: 0.12), .clear],
                                   center: .center, startRadius: 10, endRadius: 170)
                    if let image {
                        Image(nsImage: image).resizable().interpolation(.high).scaledToFit()
                            .blendMode(.screen)
                            .accessibilityLabel("AudOBD Touch display and case")
                    }
                }.frame(width: 326, height: 326)
                VStack(alignment: .leading, spacing: 16) {
                    content
                }.frame(maxWidth: .infinity, alignment: .leading)
            }
            .padding(.leading, 12).padding(.trailing, 30)
            .frame(maxHeight: .infinity).padding(.bottom, 12)
            Divider()
            HStack {
                Label("ELEGOO E32R28T", systemImage: "display").fontWeight(.medium)
                Text("·").accessibilityHidden(true)
                Text("4 MB")
                Spacer()
                Text("AudOBD Touch   /   USB setup")
            }.foregroundStyle(muted).font(.system(size: 12))
                .padding(.horizontal, 31).frame(height: 44)
        }.frame(width: 800, height: 548)
            .background(ink).foregroundStyle(Color.white)
            .preferredColorScheme(.dark)
            .sheet(isPresented: $model.help) { help }
    }

    private func heading(_ value: String) -> some View {
        Text(value).font(.system(size: 31, weight: .bold)).tracking(-0.75)
            .fixedSize(horizontal: false, vertical: true).accessibilityAddTraits(.isHeader)
    }
    private func bodyText(_ value: String) -> some View {
        Text(value).font(.system(size: 16)).foregroundStyle(muted).lineSpacing(4)
            .fixedSize(horizontal: false, vertical: true)
    }
    private func note(_ symbol: String, _ value: String, color: Color = ice) -> some View {
        HStack(alignment: .top, spacing: 9) {
            Image(systemName: symbol).foregroundStyle(color).frame(width: 18)
            Text(value).fixedSize(horizontal: false, vertical: true)
        }.font(.system(size: 14, weight: .medium)).lineSpacing(3)
    }

    private func action(_ title: String, icon: String = "arrow.right", cancel: Bool = false,
                        _ perform: @escaping () -> Void) -> some View {
        HStack(spacing: 23) {
            Button(action: perform) {
                HStack(spacing: 13) { Text(title); Image(systemName: icon).font(.system(size: 13, weight: .bold)) }
            }.buttonStyle(ActionStyle()).disabled(stage == .review && !model.acknowledged)
            if cancel { cancelButton }
        }.padding(.top, 6)
    }
    private var cancelButton: some View {
        Button("Cancel") { model.stop() }.buttonStyle(.plain).foregroundStyle(muted)
            .font(.system(size: 14, weight: .medium)).keyboardShortcut(.cancelAction)
    }
    @ViewBuilder private var content: some View {
        switch stage {
        case .welcome:
            heading("Set up your display")
            bodyText("Leave the display unplugged. Flasher installs the tools and builds AudOBD Touch for you.")
            note("arrow.down.circle", "About 550 MB on the first run")
            note("cable.connector", "Have a USB-C data cable ready")
            action("Start setup", model.start)
        case .prepare, .check, .package, .build, .scan, .searching, .verifying, .upload, .stopped:
            progress
        case .unplug:
            heading("Unplug the display")
            bodyText("Disconnect the display and any other CH340 USB adapters so we can tell which one you connect next.")
            action("Scan again", cancel: true, model.answer)
        case .connect, .retry:
            if stage == .connect { note("checkmark.circle.fill", "Build complete", color: good) }
            heading(stage == .retry ? "No display found" : "Connect your display")
            bodyText(stage == .retry
                ? "Try a different USB data cable or port. Plug just one display straight into this Mac."
                : "Check for E32R28T on the back of your spare display. Connect it directly to this Mac with a USB-C data cable.")
            note("info.circle", "You’ll confirm before anything is installed.")
            action(stage == .retry ? "Try again" : "Find display", cancel: true, model.answer)
        case .review:
            heading("Ready to install?")
            VStack(alignment: .leading, spacing: 5) {
                Text("AudOBD Touch  \(model.version)").font(.system(size: 14, weight: .semibold))
                Text(model.port).font(.system(size: 13, design: .monospaced)).foregroundStyle(muted).lineLimit(1).truncationMode(.middle)
            }
            note("exclamationmark.triangle.fill", "This replaces the display’s software without a backup. Recovery is experimental.", color: .orange)
            Toggle("I checked that this is my spare 4 MB ELEGOO E32R28T.", isOn: $model.acknowledged)
                .toggleStyle(.checkbox).font(.system(size: 14)).fixedSize(horizontal: false, vertical: true)
            action("Install", icon: "arrow.down.to.line", cancel: true, model.answer)
        case .done:
            note("checkmark.circle.fill", "Upload complete", color: good)
            heading("You’re all set")
            bodyText("Wait for the display to restart. Check touch and Simulation on the bench before connecting it to the car.")
            action("Done", icon: "checkmark") { NSApp.terminate(nil) }
        case .failed:
            heading("Setup paused")
            bodyText(model.details)
            action("Try again", icon: "arrow.clockwise", model.start)
        case .interrupted:
            heading("Installation interrupted")
            bodyText("Keep the display on the bench. Its software may be incomplete. Read the recovery steps before trying again.")
            action("Recovery guide", icon: "arrow.up.right") {
                NSWorkspace.shared.open(URL(string: "https://github.com/tmalley222/AudOBD-Touch-DIY/blob/main/docs/recovery.md")!)
            }
        }
    }

    private var progress: some View {
        let text: (String, String) = {
            switch stage {
            case .build: return ("Building AudOBD Touch", "Keep the display unplugged. The first build can take several minutes.")
            case .package: return ("Getting the tools", "Leave the display unplugged while Flasher downloads and checks each package.")
            case .check: return ("Checking files", "Verifying the display software and the tools saved on your Mac.")
            case .scan: return ("Checking USB", "Keep the display unplugged for a moment.")
            case .searching: return ("Finding your display", "Checking for one new USB adapter.")
            case .verifying: return ("Checking the USB port", "Rechecking the connection and software before installation. Keep the cable connected.")
            case .upload: return ("Installing AudOBD Touch", "Keep the cable connected and your Mac awake until the upload finishes.")
            case .stopped: return ("Stopping setup", "Waiting for setup to close safely.")
            default: return ("Preparing your Mac", "Checking for Python and downloading it if needed. Leave the display unplugged.")
            }
        }()
        return VStack(alignment: .leading, spacing: 19) {
            heading(text.0)
            bodyText(text.1)
            HStack(spacing: 10) {
                ProgressView().controlSize(.small)
                Text(stage == .package ? model.details : "Time elapsed").foregroundStyle(ice)
                Text(model.started, style: .timer).monospacedDigit().foregroundStyle(muted)
            }.font(.system(size: 14, weight: .medium))
            if !stage.writing && stage != .stopped { cancelButton }
        }
    }

    private var help: some View {
        VStack(alignment: .leading, spacing: 18) {
            heading("Setup help")
            bodyText("Start with the display unplugged. On first use, allow about 550 MB of downloads and several minutes to build. The tools stay in your Mac’s cache.")
            bodyText("Use a spare 4 MB ELEGOO E32R28T and a data cable. Close serial tools. If the display isn’t found, try another cable or USB port.")
            bodyText("A CH340 adapter alone can’t identify the screen. Check the board marking. Installation and recovery still need physical testing.")
            HStack {
                Link("Pairing guide ↗", destination: URL(string: "https://audobd.pages.dev/setup#pair")!)
                Spacer()
                Button("Close") { model.help = false }.keyboardShortcut(.defaultAction)
            }
        }.padding(30).frame(width: 465).background(ink).foregroundStyle(.white)
    }
}

@MainActor final class AppDelegate: NSObject, NSApplicationDelegate, NSWindowDelegate {
    let model = Installer()
    var window: NSWindow!

    func applicationDidFinishLaunching(_ notification: Notification) {
        let main = NSMenu()
        let menu = NSMenu()
        let item = main.addItem(withTitle: "AudOBD Flasher", action: nil, keyEquivalent: "")
        menu.addItem(withTitle: "About AudOBD Flasher", action: #selector(NSApplication.orderFrontStandardAboutPanel(_:)), keyEquivalent: "")
        menu.addItem(.separator())
        menu.addItem(withTitle: "Hide AudOBD Flasher", action: #selector(NSApplication.hide(_:)), keyEquivalent: "h")
        menu.addItem(withTitle: "Close Window", action: #selector(NSWindow.performClose(_:)), keyEquivalent: "w")
        menu.addItem(withTitle: "Quit AudOBD Flasher", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q")
        main.setSubmenu(menu, for: item)
        NSApp.mainMenu = main
        let host = NSHostingView(rootView: FlasherView(model: model))
        host.safeAreaRegions = []
        window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 800, height: 548),
                          styleMask: [.titled, .closable, .miniaturizable, .fullSizeContentView],
                          backing: .buffered, defer: false)
        window.title = "AudOBD Flasher"
        window.titlebarAppearsTransparent = true
        window.titleVisibility = .hidden
        window.appearance = NSAppearance(named: .darkAqua)
        window.backgroundColor = NSColor(ink)
        window.contentView = host
        window.isReleasedWhenClosed = false
        window.delegate = self
        window.center()
        window.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }
    func windowShouldClose(_ sender: NSWindow) -> Bool { canExit() }
    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        canExit() ? .terminateNow : .terminateCancel
    }
    private func canExit() -> Bool {
        if model.stage.writing { NSSound.beep(); return false }
        if model.running { model.stop(close: true); return false }
        return true
    }
}

@main enum Flasher {
    @MainActor static func main() {
        signal(SIGPIPE, SIG_IGN)
        let app = NSApplication.shared
        let delegate = AppDelegate()
        app.setActivationPolicy(.regular)
        app.delegate = delegate
        withExtendedLifetime(delegate) { app.run() }
    }
}
