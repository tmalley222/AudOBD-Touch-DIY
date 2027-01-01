import SwiftUI
import AppKit

@main
struct SuiteApp: App {
    @NSApplicationDelegateAdaptor(Delegate.self) var delegate
    @StateObject private var suite = SuiteModel()
    init() {signal(SIGPIPE, SIG_IGN)}
    var body: some Scene {
        Window("AudOBD Suite", id:"suite") {
            SuiteView(model:suite)
                .frame(minWidth:966,minHeight:680)
                .onAppear {
                    delegate.model=suite
                    NSApp.setActivationPolicy(.regular)
                    NSApp.activate(ignoringOtherApps:true)
                    suite.start()
                }
        }
        .defaultSize(width:1130,height:788)
        .windowResizability(.contentMinSize)
        .commands {
            CommandGroup(replacing:.newItem) {
                Button("Import Recordings…",action:suite.chooseFiles).keyboardShortcut("o")
                    .disabled(suite.busy || suite.install != nil)
                Button("Open Example Drives",action:suite.examples).disabled(suite.busy || suite.install != nil)
            }
            CommandGroup(replacing:.help) {
                Button("AudOBD Suite Help"){
                    if let installer = suite.install { installer.showHelp = true }
                    else { suite.showGuide = true }
                }.keyboardShortcut("?",modifiers:.command)
            }
        }
    }
}

@MainActor final class Delegate:NSObject,NSApplicationDelegate{
    weak var model:SuiteModel?
    func applicationShouldTerminateAfterLastWindowClosed(_ sender:NSApplication)->Bool {true}
    func applicationShouldTerminate(_ sender:NSApplication)->NSApplication.TerminateReply{
        if model?.busy==true || model?.install?.busy==true {NSSound.beep();return .terminateCancel}
        model?.install?.cancel()
        return .terminateNow
    }
}
struct WindowGuard:NSViewRepresentable {
    let busy:Bool
    func makeNSView(context:Context)->NSView{NSView()}
    func updateNSView(_ view:NSView,context:Context){
        DispatchQueue.main.async {
            guard let window=view.window else{return}
            if busy && window.styleMask.contains(.closable){window.styleMask.remove(.closable)}
            else if !busy && !window.styleMask.contains(.closable){window.styleMask.insert(.closable)}
        }
    }
}
struct SuiteView:View {
    @ObservedObject var model:SuiteModel
    var body:some View {
        NavigationSplitView {
            List(selection:$model.area){
                Section("AudOBD Suite"){
                    ForEach(Area.allCases){item in
                        Label(item.rawValue,systemImage:item.icon).tag(item).padding(.vertical,5)
                            .badge(item == .drives ? model.drives.count:0)
                    }
                }
            }.listStyle(.sidebar)
            .safeAreaInset(edge:.bottom){
                VStack(alignment:.leading,spacing:10){
                    Label(model.isDemo ? "Demo gauge" : model.gauge == nil ? "Offline" : "USB desk mode",systemImage:model.isDemo ? "play.circle":"cable.connector")
                        .foregroundStyle(model.gauge == nil ? Color.secondary:Color.accentColor)
                        .font(.headline)
                    Text(model.gauge?.version ?? "Local library available").font(.caption).foregroundStyle(.secondary)
                    Divider()
                    Button {model.showGuide=true} label:{Label("Setup guide",systemImage:"questionmark.circle")}
                        .buttonStyle(.plain)
                }.padding(17)
            }.navigationSplitViewColumnWidth(min:165,ideal:192,max:225)
        } detail: {
            VStack(spacing:0){
                if model.isDemo {
                    HStack{
                        Label("Demo mode. Your connected gauge won’t change.",systemImage:"play.circle.fill")
                        Spacer()
                        Button("Exit demo",action:model.disconnect).disabled(model.busy)
                    }.padding(.horizontal,24).padding(.vertical,8).background(.blue.opacity(0.09))
                }
                if let text=model.notice{
                    HStack{
                        Label(text,systemImage:"checkmark.circle.fill")
                        Spacer()
                        Button{model.notice=nil}label:{Image(systemName:"xmark")}.buttonStyle(.plain)
                    }.padding(.horizontal,24).padding(.vertical,10).background(.green.opacity(0.10))
                }
                Group {
                    switch model.area ?? .device{
                    case .device: DeviceView(model:model)
                    case .drives: DrivesView(model:model)
                    case .analysis: AnalysisView(model:model)
                    case .updates: UpdatesView(model:model)
                    }
                }.frame(maxWidth:.infinity,maxHeight:.infinity)
                .disabled(model.busy)
                if let title=model.operation {
                    Divider()
                    HStack(spacing:14){
                        if let p=model.progress {ProgressView(value:p).frame(width:170);Text("\(Int(p*100))%").monospacedDigit()}
                        else{ ProgressView().controlSize(.small) }
                        Text(title);Spacer()
                    }.padding(16)
                }
            }
            .navigationTitle((model.area ?? .device).rawValue)
            .toolbar{
                ToolbarItemGroup {
                    Button(action:model.chooseFiles){Label("Import files",systemImage:"square.and.arrow.down")}.help("Import local recordings").disabled(model.busy)
                    Button {model.showGuide=true} label:{Label("Setup guide",systemImage:"questionmark.circle")}
                }
            }
            .toolbarRole(.automatic)
        }
        .background(WindowGuard(busy:model.busy))
        .sheet(isPresented:$model.showGuide){GuideView()}
        .sheet(isPresented:Binding(get:{model.install != nil},set:{if !$0{model.install=nil}})){
            if let installer=model.install {
                InstallerView(model:installer, inSheet:true).frame(width:646,height:494)
                    .interactiveDismissDisabled()
            }
        }
        .alert("AudOBD Suite",isPresented:Binding(get:{model.problem != nil},set:{if !$0{model.problem=nil}})){
            Button("OK"){model.problem=nil}
        } message:{Text(model.problem ?? "")}
    }
}
struct GuideView: View {
    @Environment(\.dismiss) var dismiss
    private let rows=[
        ("cpu","Try a demo gauge","Choose Device, then Try demo gauge. The desktop uses a virtual gauge only."),
        ("chart.xyaxis.line","Review examples","Open Drives and choose Open examples. Select a drive to inspect the readings."),
        ("wrench.and.screwdriver","Simulate an installation","Choose Updates, then Install and Try demo. No USB device is used."),
        ("lock","Keep recordings private","Imported files are stored on this Mac and may include location.")
    ]
    var body:some View{
        VStack(alignment:.leading,spacing:16){
            Text("Set up AudOBD Touch").font(.title.bold())
            ForEach(rows.indices,id:\.self){i in
                HStack(alignment:.top,spacing:12){
                    Image(systemName:rows[i].0).foregroundStyle(.blue).frame(width:24)
                    VStack(alignment:.leading,spacing:4){Text(rows[i].1).font(.headline);Text(rows[i].2).foregroundStyle(.secondary).fixedSize(horizontal:false,vertical:true)}
                }
            }
            HStack{Spacer();Button("Done"){dismiss()}.keyboardShortcut(.defaultAction)}
        }.padding(26).frame(width:520)
    }
}
