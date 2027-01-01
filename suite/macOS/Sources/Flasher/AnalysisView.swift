import SwiftUI
import UniformTypeIdentifiers

enum Channel:Int,CaseIterable,Identifiable,Sendable {
    case rpm,boost,pedal,oil,absolute
    var id:Int{rawValue}
    var title:String{["Engine speed","Boost","Pedal","Oil temperature","Absolute pressure"][id]}
    var color:Color{[.blue,.teal,.orange,.purple,.pink][id]}
    func unit(_ metric:Bool)->String{["rpm",metric ? "kPa":"psi","%",metric ? "°C":"°F",metric ? "kPa":"psi"][id]}
    func convert(_ v:Double,_ metric:Bool)->Double {
        if metric{return v}
        switch self{case .boost,.absolute:return v*0.1450377377;case .oil:return v*1.8+32;default:return v}
    }
    func label(_ v:Double?,_ metric:Bool)->String{
        guard let v else{return "—"}
        return String(format:self == .rpm ? "%.0f":"%.1f",convert(v,metric))+" "+unit(metric)
    }
}
enum Export {
    static func csv(_ drives:[Trace], channels:[Channel],metric:Bool) -> Data {
        var out=Data("run,drive_sha256,catalogue,elapsed_s,channel,unit,value,gap_before\r\n".utf8)
        for (run,drive) in drives.enumerated(){
            for ch in channels {
                let prefix="\(run+1),\(drive.meta.digest),\(drive.meta.catalogue),"
                let unit=ch.unit(metric)
                for p in drive.series[ch.id] {
                    let row=prefix+"\(p.t),\(ch.title),\(unit),\(ch.convert(p.value,metric)),\(p.gap ? 1:0)\r\n"
                    out.append(contentsOf:row.utf8)
                }
            }
        }
        return out
    }
}
struct AnalysisView: View {
    @ObservedObject var model:SuiteModel
    @State private var cursor=0.0
    @State private var zoom=1.0
    @State private var dragStart:Double?
    @State private var metric=false
    @State private var visible:Set<Channel>=[.rpm,.boost,.pedal,.oil]
    @State private var exporting=false
    private var channels:[Channel]{Channel.allCases.filter{visible.contains($0)}}
    var body:some View{
        if let active=model.active{
            ScrollView{
                VStack(alignment:.leading,spacing:13){
                    controls(active)
                    review(active)
                }.padding(.horizontal,22).padding(.vertical,16)
            }.onChange(of:active.meta.digest){_,_ in cursor=0;zoom=1}
        }else{
            ContentUnavailableView{
                Label("Review a drive",systemImage:"chart.xyaxis.line")
            } description:{Text("Open a saved drive to scrub readings together, compare runs and export samples.")}
            actions:{
                HStack{
                    Button("Drive library"){model.area = .drives}
                    Button("Open examples",action:model.examples).buttonStyle(.borderedProminent)
                }
            }
        }
    }
    @ViewBuilder func controls(_ a:Trace)->some View{
        HStack{
            Menu{
                ForEach(model.drives){m in Button(m.name){model.review(m)}}
            }label:{Text(a.meta.name).font(.title2.bold())}
            .menuStyle(.borderlessButton).fixedSize()
            Spacer()
            Menu{
                if model.compare != nil {Button("Remove comparison"){model.compare=nil}}
                ForEach(model.drives.filter{$0.id != a.meta.id}){m in Button(m.name){model.review(m,second:true)}}
            }label:{Label(model.compare == nil ? "Compare":"Change run",systemImage:"plus.slash.minus")}
            .fixedSize().disabled(model.drives.count<2)
            Menu("Readings"){
                ForEach(Channel.allCases){ch in
                    Toggle(ch.title,isOn:Binding(get:{visible.contains(ch)},set:{on in
                        if on{visible.insert(ch)}else if visible.count>1{visible.remove(ch)}
                    }))
                }
                Divider()
                Toggle("Metric units",isOn:$metric)
            }.fixedSize()
            Button(exporting ? "Exporting…":"Export CSV"){export(a)}.disabled(exporting)
        }
        HStack{
            Text("\(a.meta.timing)  ·  \(a.meta.frames.formatted()) frames  ·  \(a.meta.integrity)")
            if a.meta.lost>0 {Text("·  \(a.meta.lost) missing")}
            if a.meta.kind=="Example"{Text("·  Synthetic data")}
            Spacer()
            if !a.breaks.isEmpty{
                Button("Next gap"){cursor=(a.breaks.first(where:{$0>cursor*1000+1}) ?? a.breaks[0])/1000}.buttonStyle(.link)
            }
        }.font(.callout).foregroundStyle(.secondary)
        if let b=model.compare{
            HStack{
                Image(systemName:"line.diagonal").foregroundStyle(.secondary)
                Text("Dashed  ·  \(b.meta.name)  ·  \(b.meta.timing)  ·  Aligned by elapsed time")
                Spacer()
                Button{model.compare=nil}label:{Image(systemName:"xmark.circle.fill")}.buttonStyle(.plain)
            }.font(.callout).foregroundStyle(.secondary)
        }
    }
    @ViewBuilder func review(_ a:Trace)->some View{
        let duration=max(0.1,max(a.meta.seconds,model.compare?.meta.seconds ?? 0))
        let span=duration/zoom
        let start=dragStart ?? max(0,min(duration-span,cursor-span/2))
        VStack(spacing:6){
            HStack{
                Text(elapsed(cursor)+String(format:".%01d",Int(cursor*10)%10)).font(.system(.title3,design:.monospaced).weight(.medium))
                Slider(value:Binding(get:{min(cursor,duration)},set:{cursor=$0}),in:0...duration).accessibilityLabel("Elapsed time")
                Picker("Zoom",selection:$zoom){ForEach([1,2,5,10,25],id:\.self){v in Text("\(v)×").tag(Double(v))}}
                    .labelsHidden().frame(width:74)
            }.padding(.bottom,8)
            ForEach(channels){ch in
                HStack(spacing:8){
                    VStack(alignment:.leading,spacing:4){
                        Text(ch.title).font(.headline).foregroundStyle(ch.color)
                        Text(ch.label(a.sample(ch.id,at:cursor),metric)).font(.title3.monospacedDigit().weight(.semibold))
                        if let b=model.compare {Text(ch.label(b.sample(ch.id,at:cursor),metric)).font(.callout.monospacedDigit()).foregroundStyle(.secondary)}
                        if let peak=a.meta.peaks[ch.id]{
                            Button("Peak "+ch.label(peak,metric)){
                                if let p=a.series[ch.id].max(by:{$0.value<$1.value}){cursor=p.t}
                            }.buttonStyle(.link).font(.caption)
                        }
                    }.frame(width:135,alignment:.leading)
                    ChartLane(a:a,b:model.compare,ch:ch,start:start,span:span,metric:metric,cursor:$cursor,dragStart:$dragStart)
                        .frame(height:model.compare == nil ? 86:98)
                }
                if ch != channels.last{Divider()}
            }
            HStack{
                Spacer().frame(width:135)
                ForEach(0..<5,id:\.self){n in
                    if n != 0 {Spacer()}
                    Text(elapsed(start+span*Double(n)/4))
                }
            }.font(.caption.monospacedDigit()).foregroundStyle(.secondary)
        }.panel(16)
        Text("Drag any graph to scrub. Boost is absolute pressure minus the last valid barometer reading within 60 seconds. Gaps and stale values stay blank.").font(.callout).foregroundStyle(.secondary)
        Text("Catalogue \(String(a.meta.catalogue))  ·  \(a.meta.kind)  ·  \(a.meta.digest.prefix(10))").font(.caption).foregroundStyle(.tertiary)
    }
    private func export(_ a:Trace){
        let panel=NSSavePanel()
        panel.allowedContentTypes=[.commaSeparatedText];panel.nameFieldStringValue="AudOBD-\(a.meta.digest.prefix(8)).csv"
        guard panel.runModal() == .OK,let url=panel.url else{return}
        let runs=[a,model.compare].compactMap{$0}, selected=channels,units=metric
        exporting=true
        Task{
            defer {exporting=false}
            do {
                try await Task.detached {try Export.csv(runs,channels:selected,metric:units).write(to:url,options:.atomic)}.value
                model.notice="Exported selected readings to \(url.lastPathComponent)."
            }catch{model.problem=error.localizedDescription}
        }
    }
}

private struct ChartLane:View {
    let a:Trace,b:Trace?,ch:Channel,start:Double,span:Double,metric:Bool
    @Binding var cursor:Double
    @Binding var dragStart:Double?
    var body:some View{
        GeometryReader{geo in
            Canvas {ctx,size in
                let left=a.series[ch.id],right=b?.series[ch.id] ?? []
                let pressure=ch == .boost
                let floor=pressure ? -100.0:0.0
                let lo=min(floor,min(left.lazy.map(\.value).min() ?? 0,right.lazy.map(\.value).min() ?? 0))
                let hi=max(ch == .pedal ? 100:1,max(a.meta.peaks[ch.id] ?? 0,b?.meta.peaks[ch.id] ?? 0))
                func x(_ time:Double)->Double{(time-start)/span*size.width}
                func y(_ value:Double)->Double{5+(hi-value)/(hi-lo)*(size.height-10)}
                for n in 0...4{
                    let k=Double(n)/4
                    var p=Path();p.move(to:.init(x:k*size.width,y:0));p.addLine(to:.init(x:k*size.width,y:size.height))
                    p.move(to:.init(x:0,y:k*size.height));p.addLine(to:.init(x:size.width,y:k*size.height))
                    ctx.stroke(p,with:.color(.secondary.opacity(0.15)),lineWidth:0.6)
                }
                if pressure{
                    var zero=Path();zero.move(to:.init(x:0,y:y(0)));zero.addLine(to:.init(x:size.width,y:y(0)))
                    ctx.stroke(zero,with:.color(.secondary.opacity(0.4)),lineWidth:1)
                }
                for (index,pts) in [right,left].enumerated() where !pts.isEmpty {
                    var p=Path(),last = -1, low=0.0,high=0.0,pen=false
                    func flush(){
                        if last<0{return}
                        let from=CGPoint(x:Double(last),y:y(low))
                        if pen{p.addLine(to:from)}else{p.move(to:from)}
                        p.addLine(to:CGPoint(x:Double(last),y:y(high)+0.2));pen=true
                    }
                    for pt in pts where pt.t>=start && pt.t<=start+span{
                        let col=Int(x(pt.t))
                        if col != last || pt.gap{
                            flush()
                            if pt.gap{pen=false}
                            last=col;low=pt.value;high=pt.value
                        }else{low=min(low,pt.value);high=max(high,pt.value)}
                    }
                    flush()
                    let stroke=StrokeStyle(lineWidth:index==0 ? 1.5:1.6,lineCap:.round,lineJoin:.round,dash:index==0 ? [5,4]:[])
                    ctx.stroke(p,with:.color(index==0 ? .secondary:ch.color),style:stroke)
                }
                if left.isEmpty{ctx.draw(Text("No samples").font(.caption).foregroundColor(.secondary),at:.init(x:size.width/2,y:size.height/2))}
                if cursor>=start && cursor<=start+span{
                    let cx=x(cursor)
                    var line=Path();line.move(to:.init(x:cx,y:0));line.addLine(to:.init(x:cx,y:size.height))
                    ctx.stroke(line,with:.color(.primary.opacity(0.7)),lineWidth:1)
                    if let v=a.sample(ch.id,at:cursor){ctx.fill(Path(ellipseIn:CGRect(x:cx-3.5,y:y(v)-3.5,width:7,height:7)),with:.color(ch.color))}
                }
            }.contentShape(Rectangle())
            .gesture(DragGesture(minimumDistance:0).onChanged{v in
                if dragStart==nil {dragStart=start}
                cursor=start+span*max(0,min(1,v.location.x/max(1,geo.size.width)))
            }.onEnded{_ in dragStart=nil})
            .accessibilityLabel(ch.title+" "+ch.label(a.sample(ch.id,at:cursor),metric))
        }
    }
}
