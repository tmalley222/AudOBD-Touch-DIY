import SwiftUI
import AppKit
import UniformTypeIdentifiers

enum Area: String, CaseIterable, Identifiable {
    case device = "Device", drives = "Drives", analysis = "Analysis", updates = "Updates"
    var id: Self {self}
    var icon: String {
        switch self {
        case .device: "gauge.with.dots.needle.67percent"
        case .drives: "tray.full"
        case .analysis: "chart.xyaxis.line"
        case .updates: "arrow.down.circle"
        }
    }
}
func elapsed(_ seconds: Double) -> String {
    let t = max(0,Int(seconds))
    return t >= 3600 ? String(format:"%d:%02d:%02d",t/3600,t/60%60,t%60) : String(format:"%d:%02d",t/60,t%60)
}
struct Summary: Codable, Identifiable, Sendable {
    let id, digest, kind, firmware: String
    let number, duration, catalogue, frames, gaps, lost: Int
    let started: Double?
    let incomplete: Bool
    let peaks: [Double?]
    var name: String {
        if kind == "Example" { return "Example drive \(number)" }
        if let started {return Date(timeIntervalSince1970: started/1000).formatted(date:.abbreviated,time:.shortened)}
        return "Drive \(number)  ·  \(id.suffix(4).uppercased())"
    }
    var seconds: Double {Double(duration)/1000}
    var timing: String {elapsed(seconds)}
    var integrity: String {incomplete ? "Incomplete" : gaps > 0 ? "\(gaps) gap\(gaps == 1 ? "" : "s")" : "Complete"}
}
struct ReadingPoint: Decodable, Sendable {
    let t, value: Double
    let gap: Bool
    init(from decoder: DecoderProtocol) throws {
        var a=try decoder.unkeyedContainer()
        t=try a.decode(Double.self)/1000
        value=try a.decode(Double.self)
        gap=try a.decode(Bool.self)
        guard a.isAtEnd, t.isFinite, t >= 0, value.isFinite else {throw SuiteError("invalid")}
    }
}
typealias DecoderProtocol = Swift.Decoder
struct Trace: Decodable, Sendable {
    let meta: Summary
    let series: [[ReadingPoint]]
    func sample(_ i:Int, at:Double) -> Double? {
        guard series.indices.contains(i), at <= meta.seconds else {return nil}
        let points = series[i]
        var l=0, r=points.count
        while l<r {
            let m=(l+r)/2
            if points[m].t <= at { l=m+1 } else { r=m }
        }
        guard l>0, at-points[l-1].t <= (i==3 ? 15:2) else {return nil}
        if l<points.count, points[l].gap, at-points[l-1].t > 0.2 {return nil}
        return points[l-1].value
    }
    let breaks:[Double] // elapsed milliseconds after each lost sequence, reboot or pause
}
struct GaugeSettings: Codable, Sendable, Equatable {
    var units, mode, interval, revision: Int
    var layout, picks: [Int]
    var valid:Bool {layout.count==4 && picks.count<=6 && (mode<2 || !picks.isEmpty)}
}
struct Gauge: Decodable, Sendable {
    let model, version, uid, session, card:String
    let slot,catalogue:Int
    let free,total:Int64
    let recording, desk, connected, update:Bool
    let settings: GaugeSettings?
    var capacity: String {
        if total == 0 {return card == "missing" ? "No card" : "Unavailable"}
        return ByteCountFormatter.string(fromByteCount: free,countStyle:.file) + " free"
    }
}
struct RemoteFile:Decodable,Sendable,Identifiable {
    let id:String
    let size:Int64
    let saved:Bool
}
struct SuiteReply: Decodable, Sendable {
    let list:[Summary]?
    let device:Gauge?
    let files:[RemoteFile]?
    let drive:Trace?
    let version,key,error,progress:String?
    let bytes,total,imported,skipped:Int?
    let updated,usbReady:Bool?
}
struct SuiteCall: Encodable, Sendable {
    let op:String
    var demo:Bool? = nil
    var session:String? = nil
    var config:GaugeSettings? = nil
    var path:String? = nil
    var key:String? = nil
    var confirmed:Bool? = nil
    var skip_import:Bool? = nil
}
struct SuiteError: LocalizedError {
    let code:String
    init(_ code:String){self.code=code}
    var errorDescription:String? {
        switch code {
        case "catalogue": "Unknown or mismatched signal catalogue. Use the complete drive folder with its original catalogue."
        case "conflict": "A different recording already has this drive ID. Both originals have been left in place."
        case "verify": "The data failed verification. Keep the original and retry the transfer."
        case "storage": "Cannot save the drive. Check file permissions and available space on this Mac."
        case "busy": "The library is in use. Finish the other operation and try again."
        case "device","disconnected": "No response from a Suite-enabled gauge. Check the cable and approve USB desk mode on the Touch. Reconnect to resume a drive import. For an interrupted update, check the running version first."
        case "changed": "The gauge or its session changed. Connect again and confirm the display."
        case "consent": "Stop recording, disconnect from the car and approve USB desk mode on the gauge first."
        case "unavailable": "This firmware does not support that operation. Check Updates for compatibility."
        case "newer": "The gauge already has this release or a newer one."
        case "rollback": "The gauge returned to its previous firmware. No update was confirmed."
        case "update": "Startup could not be verified. Reconnect and check the installed version before retrying."
        case "package": "The app or firmware failed verification. Open a fresh, complete copy of AudOBD Suite."
        case "settings": "The settings changed or were refused. Refresh the device and check the layout lock."
        default: "Use a supported .aod, AudOBD sample CSV or complete drive folder. The original file was left unchanged."
        }
    }
}

enum SuiteClient {
    static var root:URL {URL.applicationSupportDirectory.appending(path:"AudOBD Suite DIY/Drives",directoryHint:.isDirectory)}
    static func execute(_ call:SuiteCall, helper:URL, root:URL, progress:@Sendable (String,Double)->Void) throws -> SuiteReply {
        let process=Process(), input=Pipe(), output=Pipe()
        process.executableURL=helper
        process.arguments=["--suite",root.path]
        process.standardInput=input;process.standardOutput=output
        process.standardError=FileHandle.nullDevice
        process.environment=[:]
        var data=try JSONEncoder().encode(call)
        data.append(10)
        guard data.count<=16384 else {throw SuiteError("invalid")}
        try process.run()
        let reader=output.fileHandleForReading
        defer {try? reader.close();try? input.fileHandleForWriting.close()}
        try input.fileHandleForWriting.write(contentsOf:data)
        try input.fileHandleForWriting.close()
        var buf=Data(), result:SuiteReply?
        var search=0
        while true {
            let part=reader.availableData
            if part.isEmpty {break}
            buf.append(part)
            guard buf.count<=192*1024*1024 else {throw SuiteError("invalid")}
            while let end=buf[search...].firstIndex(of:10) {
                let reply=try JSONDecoder().decode(SuiteReply.self,from:buf[..<end])
                buf.removeSubrange(...end)
                search=buf.startIndex
                if let code=reply.error {throw SuiteError(code)}
                if let stage=reply.progress, let n=reply.bytes,let total=reply.total,total>0 {
                    progress(stage,Double(n)/Double(total))
                } else {result=reply}
            }
            search=buf.endIndex
        }
        process.waitUntilExit()
        guard process.terminationStatus==0,let result,buf.isEmpty else {throw SuiteError("disconnected")}
        return result
    }
}
@MainActor final class SuiteModel: ObservableObject {
    @Published var area:Area? = .device
    @Published var gauge:Gauge?
    @Published var draft:GaugeSettings?
    @Published var remote:[RemoteFile]=[]
    @Published var drives:[Summary]=[]
    @Published var active:Trace?
    @Published var compare:Trace?
    @Published var isDemo=false
    @Published var available=""
    @Published var ready=false
    @Published var progress:Double?
    @Published var operation:String?
    @Published var notice:String?
    @Published var problem:String?
    @Published var install:Setup?
    @Published var repair=false
    @Published var showGuide=false
    var busy:Bool {operation != nil}
    var pending:Int {remote.filter{!$0.saved}.count}
    var needsImportDecision:Bool {pending>0 || gauge?.card=="error"}
    var canUpdate:Bool {
        guard let g=gauge,g.update,isDemo || ready else{return false}
        return g.version.compare(available,options:.numeric) == .orderedAscending
    }
    private func run(_ title:String,_ work:@escaping @MainActor () async throws->Void) {
        guard !busy && install == nil else {return}
        operation=title;notice=nil;progress=nil
        Task {
            let activity=ProcessInfo.processInfo.beginActivity(options:[.userInitiated,.idleSystemSleepDisabled],reason:title)
            defer {operation=nil;progress=nil;ProcessInfo.processInfo.endActivity(activity)}
            do {try await work()} catch {
                if let issue=error as? SuiteError,["disconnected","changed","update","device","rollback"].contains(issue.code){disconnect()}
                problem=error.localizedDescription
            }
        }
    }
    private func call(_ request:SuiteCall) async throws -> SuiteReply {
        #if !SWIFT_PACKAGE
        guard Engine.checkBundle() else {throw SuiteError("package")}
        #endif
        let app=Engine.helper
        let notify: @Sendable (String,Double)->Void = { [weak self] text,value in
            Task { @MainActor in if self?.busy==true {self?.operation=text;self?.progress=value} }
        }
        return try await Task.detached(priority:.userInitiated) {
            try SuiteClient.execute(request,helper:app,root:SuiteClient.root,progress:notify)
        }.value
    }
    private func reload() async throws {
        let r=try await call(.init(op:"list"))
        drives=r.list ?? [];available=r.version ?? "";ready=r.usbReady ?? false
    }
    func start(){run("Opening library"){try await self.reload()}}
    private func receive(_ r:SuiteReply)throws {
        guard let g=r.device,let entries=r.files else {throw SuiteError("device")}
        gauge=g;draft=g.settings;remote=entries
    }
    func disconnect(){gauge=nil;draft=nil;remote=[];isDemo=false;notice=nil}
    func connect(demo:Bool){
        run(demo ? "Opening demo gauge":"Checking USB desk mode"){
            self.disconnect()
            let r=try await self.call(.init(op:"device",demo:demo))
            try self.receive(r)
            self.isDemo=demo
        }
    }
    func resetDemo(){
        guard isDemo else{return}
        run("Resetting demo"){
            try self.receive(try await self.call(.init(op:"reset_demo")))
            self.notice="Demo settings and firmware reset. Saved drives are unchanged."
        }
    }
    func apply(){
        guard let g=gauge,let s=draft,s.valid else{return}
        run("Saving settings"){
            try self.receive(try await self.call(.init(op:"settings",demo:self.isDemo,session:g.session,config:s)))
            self.notice="Settings saved and checked."
        }
    }
    func transfer(){
        guard let g=gauge else{return}
        run("Checking drives"){
            do {
                let r=try await self.call(.init(op:"download",demo:self.isDemo,session:g.session))
                try self.receive(r)
                try await self.reload()
                self.area = .drives
                let n=r.imported ?? 0
                self.notice="Verified \(n) new \(n == 1 ? "drive" : "drives"). The originals are still on the gauge."
                if let count=r.skipped, count>0 {
                    self.problem="Couldn’t verify \(count) of the recordings. Other verified drives are saved. Keep the card and retry the remaining imports."
                }
            } catch {try? await self.reload();throw error}
        }
    }
    func update(skip:Bool){
        guard let g=gauge,canUpdate else{return}
        run("Verifying firmware"){
            let r=try await self.call(.init(op:"update",demo:self.isDemo,session:g.session,confirmed:true,skip_import:skip))
            guard r.updated==true,r.device?.version==self.available else {throw SuiteError("update")}
            if self.isDemo {try self.receive(r);self.notice="The demo gauge restarted with firmware \(self.available)."}
            else {self.disconnect();self.notice="Update complete. Reconnect in USB desk mode to change settings or import drives."}
        }
    }
    func examples(){
        run("Reading sample drives"){
            _ = try await self.call(.init(op:"examples"))
            try await self.reload()
            guard let m=self.drives.first(where:{$0.kind=="Example" && $0.number==1}) else {return}
            self.active=try await self.call(.init(op:"review",key:m.digest)).drive
            self.compare=nil;self.area = .analysis
        }
    }
    func review(_ m:Summary,second:Bool=false){
        run("Opening \(m.name)"){
            let r=try await self.call(.init(op:"review",key:m.digest))
            guard let drive=r.drive,drive.meta.digest==m.digest,drive.series.count==5 else {throw SuiteError("verify")}
            if second {self.compare=drive}
            else {self.active=drive;if self.compare?.meta.id==drive.meta.id{self.compare=nil}}
            self.area = .analysis
        }
    }
    func chooseFiles(){
        let panel=NSOpenPanel()
        panel.canChooseDirectories=true;panel.canChooseFiles=true;panel.allowsMultipleSelection=true
        panel.message="Choose an AudOBD drive folder, a Drives library, a sample CSV or an .aod card file. Local copies may include private route data."
        panel.prompt="Import"
        guard panel.runModal() == .OK else {return}
        importURLs(panel.urls)
    }
    func importURLs(_ urls:[URL]){
        run("Reading recordings"){
            let files=FileManager.default
            var paths:[URL]=[]
            for u in urls {
                if u.hasDirectoryPath && !files.fileExists(atPath:u.appendingPathComponent("recording.jsonl").path){
                    let subs=try files.contentsOfDirectory(at:u,includingPropertiesForKeys:[.isDirectoryKey],options:.skipsHiddenFiles)
                    paths += subs.filter{ $0.pathExtension.lowercased()=="aod" || files.fileExists(atPath:$0.appendingPathComponent("recording.jsonl").path) }
                }else{paths.append(u)}
            }
            guard !paths.isEmpty else {throw SuiteError("invalid")}
            var saved=0,failed=0,firstError:String?
            for (i,url) in paths.enumerated(){
                self.operation="Importing \(i+1) of \(paths.count)";self.progress=Double(i)/Double(paths.count)
                do {
                    let result=try await self.call(.init(op:"import",path:url.path))
                    saved+=result.imported ?? 0
                }catch{failed+=1;if firstError==nil{firstError=error.localizedDescription}}
            }
            try await self.reload()
            self.area = .drives
            self.notice="\(saved) imported  ·  \(paths.count-saved-failed) already saved  ·  \(failed) skipped"
            if let firstError {self.problem=firstError}
        }
    }
    func openInstaller(repair:Bool){
        guard !busy else{return}
        disconnect()
        self.repair=repair
        let setup=Setup();setup.repair=repair;install=setup
    }
}
