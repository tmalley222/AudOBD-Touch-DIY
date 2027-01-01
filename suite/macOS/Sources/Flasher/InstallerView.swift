import SwiftUI
import AppKit

enum Artwork: String {
    case touch = "Touch", display = "Display", cable = "Cable"
    var image: Image {
        Image(systemName: self == .cable ? "cable.connector" : "display")

    }
}
private struct DisplayCheck: View {
    let demo: Bool
    let tap: () -> Void
    var body: some View {
        ZStack {
            Artwork.display.image.resizable().interpolation(.high)
                .frame(width: 372,height: 413).offset(x: 14,y: 83).allowsHitTesting(false).accessibilityHidden(true)
            let target = Circle().fill(Color(red: 0.22, green: 0.66, blue: 1))
                .stroke(.white.opacity(0.9),lineWidth: 3)
                .frame(width: 33,height: 33)
                .background(Circle().fill(.blue.opacity(0.25)).frame(width:52,height:52))
                .shadow(color:.blue,radius:12)
                .frame(width: 72,height:72).contentShape(Circle())
            if demo {
                Button(action: tap) {target}
                    .buttonStyle(.plain)
                    .accessibilityLabel("Press the blue circle on the demo gauge")
                    .help("Click to test the demo screen")
            } else {
                target.overlay(alignment: .bottomTrailing) {
                    Image(systemName: "hand.tap.fill").font(.system(size: 32))
                        .foregroundStyle(.white).shadow(radius: 3)
                }.allowsHitTesting(false).accessibilityHidden(true)
            }
        }
        .frame(width:300,height:176)
        .clipShape(RoundedRectangle(cornerRadius:15))
        .shadow(color:.black.opacity(0.15),radius:7,y:5)
    }
}

struct InstallerView: View {
    @ObservedObject var model: Setup
    var inSheet = false
    @Environment(\.colorScheme) private var scheme
    @Environment(\.accessibilityReduceMotion) private var reduceMotion
    @Environment(\.dismiss) private var dismiss

    private var background: Color {Color(nsColor: .windowBackgroundColor)}
    private var problem: Bool {if case .problem = model.step {return true}; return false}
    private var linkColor: Color {
        if problem || (model.step == .touch && model.touchHint == .signal) {return .orange}
        if model.step == .discovery && !model.found {return .secondary}
        return .green
    }
    private var statusIcon: String {
        if problem {return "exclamationmark.triangle"}
        switch model.step {
        case .done, .ready: return "checkmark.circle.fill"
        case .running: return "lock.shield.fill"
        case .touch: return "hand.tap"
        default: return "cable.connector"
        }
    }
    var body: some View {
        VStack(spacing:0) {
            ZStack {
                Text(inSheet ? (model.repair ? "Gauge repair" : "New gauge") : "AudOBD Flasher")
                    .font(.system(size:13,weight:.semibold))
                HStack(spacing:10) {
                    if inSheet && !model.busy && !model.canCancel {
                        Button {dismiss()} label:{Image(systemName:"xmark.circle.fill")}
                            .buttonStyle(.plain).foregroundStyle(.secondary).accessibilityLabel("Close installer")
                            .padding(.leading,18)
                    }
                    Spacer()
                    if model.demo {
                        Label("Demo",systemImage:"play.circle").font(.callout.weight(.medium)).foregroundStyle(.blue)
                    }
                    Button {model.showHelp.toggle()} label:{Image(systemName:"questionmark.circle").font(.system(size:15))}
                        .buttonStyle(.plain).foregroundStyle(.secondary).help("USB, touchscreen and backup help")
                        .accessibilityLabel("Setup help")
                        .popover(isPresented:$model.showHelp,arrowEdge:.bottom) {help}
                }.padding(.trailing,18)
            }.frame(height:38)
            Divider()
            VStack(spacing:0) {
                hero.frame(height:198).padding(.top,18)
                VStack(spacing:9) {
                    Text(model.copy.title).font(.system(size:24,weight:.semibold)).tracking(-0.55)
                    Text(model.copy.detail).font(.system(size:14)).lineSpacing(3)
                        .foregroundStyle(.secondary).frame(maxWidth:460).fixedSize(horizontal:false,vertical:true)
                }
                .multilineTextAlignment(.center)
                .accessibilityElement(children:.combine)
                .padding(.top,5)
                extras.frame(height:50)
                Spacer(minLength:0)
            }
            .frame(maxWidth:.infinity)
            .background(
                RadialGradient(colors:[Color(red:0.36,green:0.51,blue:0.74).opacity(scheme == .dark ? 0.16:0.12),
                                       Color.clear],center:.top,startRadius:0,endRadius:400)
            )
            Divider()
            HStack(spacing:14) {
                Label(model.status,systemImage:statusIcon)
                    .labelStyle(FooterStyle(tint:linkColor)).foregroundStyle(.secondary)
                    .font(.system(size:13)).lineLimit(1)
                Spacer()
                actions
            }.padding(.horizontal,22).frame(height:70)
        }
        .frame(maxWidth:.infinity, maxHeight:.infinity)
        .background(background)
        .animation(reduceMotion ? nil : .easeInOut(duration:0.2),value:model.step)
        .task {
            while !Task.isCancelled {
                model.discover()
                do {try await Task.sleep(for:.seconds(2))} catch {return}
            }
        }
        .alert("Restart the display for a screen test?",isPresented:$model.confirmBoard) {
            Button("Cancel",role:.cancel){}
            Button("Check display"){model.begin(simulating:false)}
        } message: {
            Text("Use a spare ELEGOO E32R28T. This check won’t change the software on your display.")
        }
    }

    @ViewBuilder private var hero: some View {
        if model.step == .touch {
            DisplayCheck(demo:model.demo,tap:model.tap)
        } else if case .problem(let code) = model.step,
                  ["port", "connection", "probe", "backup", "interrupted", "write", "verify"].contains(code) {
            Artwork.cable.image.resizable().interpolation(.high).scaledToFill()
                .frame(width:264,height:172).clipped().clipShape(RoundedRectangle(cornerRadius:16))
                .accessibilityHidden(true)
        } else {
            Artwork.touch.image.resizable().interpolation(.high).scaledToFit()
                .frame(width:368,height:421)
                .shadow(color:.black.opacity(scheme == .dark ? 0.38 : 0.19),radius:12,y:10)
                .frame(width:390,height:198).allowsHitTesting(false)
                .accessibilityLabel("AudOBD Touch gauge")
        }
    }
    @ViewBuilder private var extras: some View {
        switch model.step {
        case .touch where !model.demo:
            TimelineView(.periodic(from: model.touchStarted, by: 1)) { time in
                let needsHelp = model.touchHint == .press && time.date.timeIntervalSince(model.touchStarted) >= 8
                if needsHelp {
                    Label("Still blue? Lift your finger and press the center again.", systemImage: "hand.tap")
                } else {
                    HStack(spacing:6) {
                        Image(systemName:"timer")
                        Text(model.touchStarted,style:.timer).monospacedDigit()
                        Text("elapsed. The test lasts about a minute.")
                    }
                }
            }.font(.callout).foregroundStyle(.secondary).fixedSize()
        case .checking, .running(.boot):
            ProgressView().controlSize(.small)
        case .running:
            HStack(spacing:10){
                ProgressView(value:Double(model.percent),total:100).progressViewStyle(.linear)
                    .accessibilityLabel(model.copy.title)
                Text("\(model.percent)%").monospacedDigit().frame(width:40,alignment:.trailing)
            }.frame(width:397).font(.callout).foregroundStyle(.secondary)
        case .ready:
            Label("Simulated version \(model.version)",systemImage:"checkmark.shield")
                .font(.callout).foregroundStyle(.secondary)
        case .done, .problem:
            if let backup = model.backup {
                Button("Show backup in Finder") {NSWorkspace.shared.activateFileViewerSelecting([backup])}
                    .buttonStyle(.link).font(.callout)
            }
        default: EmptyView()
        }
    }
    private func primary(_ label:String, prominent: Bool = true, action: @escaping ()->Void) -> some View {
        Button(label,action:action).buttonStyle(.borderedProminent).controlSize(.large)
            .keyboardShortcut(prominent ? .defaultAction : KeyboardShortcut("i",modifiers:[.command,.shift]))
    }

    @ViewBuilder private var actions: some View {
        if model.canCancel {
            Button("Cancel",action:model.cancel).keyboardShortcut(.cancelAction).disabled(model.cancelling)
        }
        switch model.step {
        case .discovery:
            Menu("Try demo") {
                Button(model.repair ? "Full repair" : "Full installation"){model.begin(simulating:true)}
                Button("USB interruption"){model.begin(simulating:true,fail:true)}
            }
            .menuStyle(.borderlessButton).fixedSize()
            if model.found {
                primary("Check display"){model.confirmBoard = true}
            } else {
                Button("Connection help"){model.showHelp = true}.controlSize(.large)
            }
        case .touch where model.demo:
            primary("Tap demo screen",action:model.tap).disabled(model.cancelling)
        case .ready:
            let button = model.repair ? "Repair gauge" : "Install AudOBD Touch"
            primary(model.demo ? "Run demo" : button,prominent:false,action:model.confirm)
                .disabled(model.cancelling)
        case .problem("interrupted") where model.demo:
            Button("Exit demo",action:model.reset)
            primary("Retry demo"){model.begin(simulating:true)}
        case .problem("package"), .problem("missing"):
            primary("Close installer"){dismiss()}
        case .problem:
            primary(model.demo ? "Exit demo":"Back to setup",action:model.reset)
        case .done:
            if model.demo {
                primary("Exit demo",action:model.reset)
            } else {
                primary("Screen works"){dismiss()}
            }
        default: EmptyView()
        }
    }
    private var help: some View {
        VStack(alignment:.leading,spacing:16){
            tip("Practice on this Mac", "display",
                "Choose Try demo, then Full installation or USB interruption. No physical display is needed.")
            tip("Blue circle", "hand.tap",
                "Click the circle in the virtual display or use the demo screen button.")
            tip("Interrupted simulation", "arrow.clockwise",
                "Choose Retry demo. This exercises the virtual setup flow. It cannot repair hardware.")
            if !model.version.isEmpty {
                Divider()
                Text("Simulated version \(model.version)").font(.callout).foregroundStyle(.secondary)
            }
        }.frame(width:336,alignment:.leading).fixedSize(horizontal:false,vertical:true).padding(20)
    }
    private func tip(_ title: String, _ icon: String, _ text: String) -> some View {
        VStack(alignment:.leading,spacing:5) {
            Label(title, systemImage:icon).font(.headline)
            Text(text).fixedSize(horizontal:false,vertical:true)
        }
    }
}

private struct FooterStyle: LabelStyle {
    let tint: Color
    func makeBody(configuration:Configuration)->some View {
        HStack(spacing:7) {configuration.icon.foregroundStyle(tint); configuration.title}
    }
}
