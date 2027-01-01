import SwiftUI
import AppKit

extension View {
    func panel(_ inset:CGFloat=18)->some View {
        padding(inset).frame(maxWidth:.infinity,alignment:.leading)
            .background(Color(nsColor:.controlBackgroundColor),in:RoundedRectangle(cornerRadius:14))
            .overlay(RoundedRectangle(cornerRadius:14).stroke(.primary.opacity(0.075)))
    }
}
struct Stat:View{
    let name,value,symbol:String
    init(_ name:String,_ value:String,_ symbol:String){self.name=name;self.value=value;self.symbol=symbol}
    var body:some View{
        VStack(alignment:.leading,spacing:8){
            Label(name,systemImage:symbol).font(.callout).foregroundStyle(.secondary)
            Text(value).font(.title3.weight(.semibold)).lineLimit(1).minimumScaleFactor(0.7)
        }.panel(15)
    }
}
struct DeviceView:View {
    @ObservedObject var model:SuiteModel
    @State private var confirm=false
    var body:some View{
        ScrollView{
            VStack(alignment:.leading,spacing:20){
                HStack(spacing:12){
                    VStack(alignment:.leading,spacing:12){
                        Text("ELEGOO E32R28T").font(.caption.bold()).tracking(1).foregroundStyle(.secondary)
                        Text("AudOBD Touch").font(.system(size:30,weight:.bold))
                        if let g=model.gauge{
                            Text("Gauge •••• \(g.uid.suffix(4).uppercased())   ·   \(g.version)").monospacedDigit()
                            Text("USB desk mode. Disconnected from the car.").foregroundStyle(.secondary)
                            HStack{
                                Button("Refresh"){model.connect(demo:model.isDemo)}
                                Button(model.isDemo ? "Exit demo":"Disconnect",action:model.disconnect)
                            }
                        }else{
                            Text("Try a virtual gauge with two artificial drives. This build has no USB access.").foregroundStyle(.secondary).frame(maxWidth:340,alignment:.leading).fixedSize(horizontal:false,vertical:true)
                            HStack{

                                Button("Try demo gauge"){model.connect(demo:true)}
                            }.controlSize(.large)
                        }
                    }
                    Spacer(minLength:0)
                    Artwork.touch.image.resizable().scaledToFit().frame(width:365,height:414).shadow(color:.black.opacity(0.2),radius:10,y:8).frame(width:290,height:195).allowsHitTesting(false)
                }.padding(.horizontal,26).padding(.vertical,15)
                .background(LinearGradient(colors:[.blue.opacity(0.06),.indigo.opacity(0.17)],startPoint:.bottomLeading,endPoint:.topTrailing),in:RoundedRectangle(cornerRadius:18))
                if let g=model.gauge{
                    HStack{
                        Stat("Recording",g.recording ? "Recording" : g.card=="ready" ? "Paused at desk" : "Unavailable","record.circle")
                        Stat("microSD",g.capacity,"sdcard")
                        Stat("New drives","\(model.pending) of \(model.remote.count)","tray.and.arrow.down")
                    }
                    if g.card != "ready" {Label("Card \(g.card). Recording is unavailable. You can still use the gauges, review files and update.",systemImage:"exclamationmark.triangle").foregroundStyle(.orange)}
                    if let binding=Binding($model.draft){
                        GaugeEditor(config:binding,saved:g.settings,save:model.apply)
                    }else{Text("Settings need a compatible signal catalogue. You can still check for updates.").panel()}
                }else{
                    Text("Setup and recordings").font(.title2.bold())
                    VStack(spacing:0){
                        QuickAction("Practice setup or repair","Try a virtual display. No hardware will be changed.","wrench.and.screwdriver","View options"){model.area = .updates}
                        Divider().padding(.leading,48)
                        QuickAction("Review a drive","Import an AudOBD drive folder, sample CSV or .aod recording.","chart.xyaxis.line","Import files…",action:model.chooseFiles)
                        Divider().padding(.leading,48)
                        QuickAction("Compare example drives","Try the charts with two saved drives. No gauge needed.","waveform.path.ecg","Open examples",action:model.examples)
                    }.panel(15)
                    if !model.ready {
                        Label("Simulation only. Use Drives to review examples or import a local file.",systemImage:"info.circle").font(.callout).foregroundStyle(.secondary)
                    }
                }
            }.padding(26)
        }
        .alert("Connect to this gauge?",isPresented:$confirm){
            Button("Cancel",role:.cancel){}
            Button("Connect"){model.connect(demo:false)}
        } message:{Text("Use a spare E32R28T disconnected from the car. Choose USB desk mode on its screen before connecting. This won’t install software.")}
    }
}
struct QuickAction:View{
    let title,detail,icon,label:String
    let action:()->Void
    init(_ title:String,_ detail:String,_ icon:String,_ label:String,action:@escaping()->Void){
        self.title=title;self.detail=detail;self.icon=icon;self.label=label;self.action=action
    }
    var body:some View{
        HStack(spacing:14){
            Image(systemName:icon).font(.title2).foregroundStyle(.blue).frame(width:32)
            VStack(alignment:.leading,spacing:4){
                Text(title).font(.headline)
                Text(detail).foregroundStyle(.secondary).fixedSize(horizontal:false,vertical:true)
            }
            Spacer();Button(label,action:action)
        }.padding(.vertical,12)
    }
}
struct GaugeEditor:View {
    @Binding var config:GaugeSettings
    let saved:GaugeSettings?
    let save:()->Void
    let pages=["Drive","Power","Cooling","Fuel"]
    let layouts=[
        ["Vehicle Monitor","Classic","Spotlight","Strips","Corners","Duo","Grid","List","Twin","Dial + 3"],
        ["Boost history","Boost control","Throttle","Engine output","Boost by RPM"],
        ["Temp zones","Warm-up","Charge air","Cooling","Air path"],
        ["Mixture","Bank readings","Rail pressure","Tank & trip","Fuel balance"]]
    let extra=["One reading","Side by side","Six readings","Three traces","Single dial"]
    let choices=[(0,"RPM"),(17,"Pressure"),(6,"Pedal"),(66,"Oil temp"),(31,"Barometer"),
                 (1,"Speed"),(2,"Throttle"),(8,"Engine load"),(10,"Ignition"),(15,"Fuel rail"),
                 (18,"Charge air"),(21,"Coolant"),(25,"STFT B1"),(27,"STFT B2"),(30,"Voltage")]
    var body:some View{
        VStack(alignment:.leading,spacing:15){
            HStack{
                Text("Gauge settings").font(.title2.bold())
                Spacer()
                Button("Save to gauge",action:save).buttonStyle(.borderedProminent).disabled(!config.valid || config==saved)
            }
            Picker("Units",selection:$config.units){
                Text("Metric").tag(0);Text("US").tag(1);if saved?.units==2{Text("Mixed").tag(2)}
            }.pickerStyle(.segmented).frame(width:300)
            Divider()
            Grid(alignment:.leading,horizontalSpacing:18,verticalSpacing:10){
                ForEach(0..<2,id:\.self){i in
                    GridRow{
                        ForEach(0..<2,id:\.self){j in
                            let q=i*2+j
                            let names=layouts[q]+extra
                            Text(pages[q]).foregroundStyle(.secondary)
                            Picker(pages[q],selection:$config.layout[q]){
                                ForEach(names.indices,id:\.self){k in Text(names[k]).tag(k)}
                            }.labelsHidden().frame(maxWidth:.infinity)
                        }
                    }
                }
            }
            Divider()
            HStack{
                Picker("Logging priority",selection:$config.mode){
                    Text("Smart").tag(0);Text("Follow gauges").tag(1);Text("Selected first").tag(2);Text("Selected only").tag(3)
                }.frame(maxWidth:315)
                if config.mode != 0{
                    Picker("Target",selection:$config.interval){
                        ForEach([1000,500,250,100],id:\.self){v in Text("\(1000/v) Hz").tag(v)}
                    }.frame(width:155)
                }
            }
            if config.mode>=2{
                let picks=choices+config.picks.filter{id in !choices.contains(where:{$0.0==id})}.map{($0,"ID \($0)")}
                LazyVGrid(columns:[GridItem(.adaptive(minimum:110),alignment:.leading)]){
                    ForEach(picks,id:\.0){pair in
                        Toggle(pair.1,isOn:Binding(get:{config.picks.contains(pair.0)},set:{on in
                            if on && config.picks.count<6 {config.picks.append(pair.0)}
                            else if !on{config.picks.removeAll{$0==pair.0}}
                        })).disabled(config.picks.count>=6 && !config.picks.contains(pair.0))
                    }
                }
                Text("Choose up to six priorities. The gauge keeps its core readings in every mode.").font(.caption).foregroundStyle(.secondary)
            }
            Text(config.valid ? "Changes apply on the gauge. Actual sample rates depend on the adapter and ECU." : "Select one to six readings.").foregroundStyle(.secondary).font(.callout)
        }.panel()
    }
}

struct DrivesView:View {
    @ObservedObject var model:SuiteModel
    var body:some View{
        ScrollView{
            VStack(alignment:.leading,spacing:18){
                HStack{
                    Text("Drive library").font(.largeTitle.bold())
                    Spacer()
                    Button("Import files…",action:model.chooseFiles).controlSize(.large).buttonStyle(.borderedProminent)
                }
                if model.gauge != nil{
                    VStack(alignment:.leading,spacing:6){
                        QuickAction("On the gauge","\(model.pending) new · \(model.remote.count) on card. Partial transfers resume automatically.","sdcard","Import new drives",action:model.transfer).disabled(model.pending==0)
                        if !model.remote.isEmpty{
                            DisclosureGroup("Show recordings"){
                                ForEach(model.remote){f in
                                    HStack{Text("Drive •\(f.id.suffix(6))");Spacer();Text(ByteCountFormatter.string(fromByteCount:f.size,countStyle:.file));Text(f.saved ? "In library":"New").foregroundStyle(.secondary)}
                                }
                            }
                        }
                    }.panel()
                }
                if model.drives.isEmpty {
                    ContentUnavailableView{
                        Label("No saved drives",systemImage:"tray")
                    } description:{
                        Text("Select a drive folder or open an AudOBD sample CSV. Verified copies stay on this Mac.")
                    } actions:{
                        Button("Open example drives",action:model.examples)
                    }.frame(minHeight:285).panel()
                }else{
                    HStack{
                        Text("\(model.drives.count) saved locally").foregroundStyle(.secondary)
                        Spacer()
                        Button("Show in Finder"){NSWorkspace.shared.open(SuiteClient.root)}.buttonStyle(.link)
                    }
                    VStack(spacing:0){
                        ForEach(model.drives){m in
                            Button{model.review(m)}label:{
                                HStack(spacing:12){
                                    Image(systemName:m.kind=="Example" ? "play.circle":"road.lanes").font(.title2).foregroundStyle(.blue).frame(width:27)
                                    VStack(alignment:.leading,spacing:5){
                                        Text(m.name).font(.headline)
                                        Text("\(m.kind)  ·  \(m.timing)  ·  \(m.integrity)").foregroundStyle(m.incomplete ? Color.orange : Color.secondary)
                                    }
                                    Spacer()
                                    if let rpm=m.peaks[0]{Text("\(Int(rpm.rounded())) rpm").monospacedDigit()}
                                    if let boost=m.peaks[1]{Text(String(format:"%.1f psi",boost*0.145037738)).monospacedDigit().frame(width:88,alignment:.trailing)}
                                    Image(systemName:"chevron.right").foregroundStyle(.tertiary)
                                }.padding(.vertical,15).contentShape(Rectangle())
                            }.buttonStyle(.plain)
                            if m.id != model.drives.last?.id {Divider()}
                        }
                    }.panel(16)
                }
                Label("Files stay local. Import never removes originals from the card. Saved phone journals may contain location.",systemImage:"lock").foregroundStyle(.secondary).font(.callout)
            }.padding(26)
        }
    }
}

struct UpdatesView:View {
    @ObservedObject var model:SuiteModel
    @State private var prompt=false
    var body:some View{
        ScrollView{
            VStack(alignment:.leading,spacing:20){
                Text("Gauge software").font(.largeTitle.bold())
                HStack{
                    Stat("On the gauge",model.gauge?.version ?? "No gauge connected","gauge.with.dots.needle.67percent")
                    Stat("Simulated version",model.available.isEmpty ? "Unavailable" : model.available,"checkmark.shield")
                }
                VStack(alignment:.leading,spacing:12){
                    Label("Simulated update",systemImage:"arrow.triangle.2.circlepath").font(.title2.bold())
                    if model.gauge?.card=="error" {Label("The gauge can’t read the card. Check the card before importing drives.",systemImage:"exclamationmark.triangle").foregroundStyle(.orange)}
                    if model.pending>0{Button("Import \(model.pending) new \(model.pending == 1 ? "drive" : "drives") first",action:model.transfer)}
                    if model.isDemo{
                        Text(model.canUpdate ? "Try updating the demo gauge. Its settings and recordings will stay in place." : "The demo gauge is up to date.").foregroundStyle(.secondary)
                    }else if !model.ready{
                        Label("This build can only simulate updates. Choose Try demo gauge on the Device page.",systemImage:"info.circle").foregroundStyle(.secondary).fixedSize(horizontal:false,vertical:true)
                    }else if !model.canUpdate{
                        Text(model.gauge == nil ? "Open Device and connect your gauge to check for updates." : "No compatible update is available.").foregroundStyle(.secondary)
                    }else{
                        Text("The update keeps your settings and recordings. You don’t need a microSD card.").foregroundStyle(.secondary)
                    }
                    HStack{
                        Button(model.isDemo ? "Simulate update":"Update gauge"){prompt=true}.buttonStyle(.borderedProminent).controlSize(.large).disabled(!model.canUpdate)
                        if model.isDemo && !model.canUpdate {Button("Reset demo gauge",action:model.resetDemo)}
                    }
                }.panel()
                Text("Setup and repair simulations").font(.title2.bold())
                if model.isDemo {
                    Text("Opening the installer ends this demo. Choose Try demo in the installer to practice without a display.").foregroundStyle(.secondary)
                }
                VStack(spacing:0){
                    QuickAction("Practice setup","Run the initial setup simulation.","square.and.arrow.down","Install…"){model.openInstaller(repair:false)}
                    Divider()
                    QuickAction("Practice repair","Practice an interrupted installation in memory.","wrench.and.screwdriver","Repair…"){model.openInstaller(repair:true)}
                }.panel()
                Label("Use a spare ELEGOO E32R28T. Your Mac checks the screen and saves an encrypted backup before making changes.",systemImage:"info.circle").font(.callout).foregroundStyle(.secondary)
            }.padding(26)
        }
        .alert(model.isDemo ? "Update the demo gauge?" : "Update the connected gauge?",isPresented:$prompt){
            Button("Cancel",role:.cancel){}
            if model.pending>0 {Button("Import drives first",action:model.transfer)}
            Button(model.needsImportDecision ? "Update without importing" : model.isDemo ? "Simulate update" : "Update gauge"){model.update(skip:model.needsImportDecision)}
        } message:{
            if model.isDemo {Text("The demo gauge will restart with firmware \(model.available). Your connected devices won’t change.")}
            else {Text("Install \(model.available) on gauge •••• \(model.gauge?.uid.suffix(4) ?? "")? Keep the cable connected until Suite confirms the restart.")}
        }
    }
}
