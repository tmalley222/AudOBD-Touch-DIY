import XCTest
@testable import Flasher

final class SuiteTests:XCTestCase {
    @MainActor func testLibraryRoundTripComparisonAndCSV() async throws {
        let root=FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        defer {try? FileManager.default.removeItem(at:root)}
        let helper=Engine.helper
        func call(_ c:SuiteCall)throws->SuiteReply{
            try SuiteClient.execute(c, helper:helper, root:root){_,_ in}
        }
        let connected=try call(.init(op:"device",demo:true))
        let g=try XCTUnwrap(connected.device)
        XCTAssertEqual(connected.files?.count,2)
        var config=try XCTUnwrap(g.settings)
        config.layout[0]=3;config.layout[1]=2;config.mode=2;config.picks=[0,17];config.units=0
        let changed=try call(.init(op:"settings",demo:true,session:g.session,config:config))
        XCTAssertEqual(changed.device?.settings?.picks,[0,17])
        XCTAssertThrowsError(try call(.init(op:"update",demo:true,session:g.session,confirmed:true,skip_import:false)))
        let imported=try call(.init(op:"download",demo:true,session:g.session))
        XCTAssertEqual(imported.imported,2)
        XCTAssertEqual(try call(.init(op:"download",demo:true,session:g.session)).imported,0)
        let updated=try call(.init(op:"update",demo:true,session:g.session,confirmed:true,skip_import:false))
        XCTAssertTrue(updated.updated==true)
        XCTAssertEqual(updated.device?.slot,1)
        XCTAssertEqual(updated.device?.settings?.units,0)
        let reset=try call(.init(op:"reset_demo"))
        XCTAssertEqual(reset.device?.version,g.version)
        XCTAssertEqual(reset.files?.filter{$0.saved}.count,2)
        let list=try XCTUnwrap(call(.init(op:"list")).list)
        let a=try XCTUnwrap(call(.init(op:"review",key:list[1].digest)).drive)
        let b=try XCTUnwrap(call(.init(op:"review",key:list[0].digest)).drive)
        XCTAssertEqual(a.meta.lost,50)
        XCTAssertEqual(a.breaks,[92000])
        XCTAssertNil(a.sample(0,at:90))
        XCTAssertNotNil(b.sample(0,at:90))
        let psi=Channel.boost.convert(try XCTUnwrap(a.meta.peaks[1]),false)
        XCTAssertEqual(psi,15.2,accuracy:0.06)
        let csv=String(decoding:Export.csv([a,b],channels:[.rpm,.boost],metric:false),as:UTF8.self)
        XCTAssertTrue(csv.contains("Boost,psi,"))
        XCTAssertTrue(csv.contains("2,\(b.meta.digest)"))
        XCTAssertTrue(csv.contains(",92.0,Engine speed,rpm,"))
        XCTAssertFalse(csv.contains("Oil temperature"))
        XCTAssertFalse(csv.contains("location"))
    }
    @MainActor func testRejectBadReviewKey() async throws {
        let root=FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        defer {try? FileManager.default.removeItem(at:root)}
        XCTAssertThrowsError(try SuiteClient.execute(.init(op:"review",key:"../../unknown"),helper:Engine.helper,root:root){_,_ in})
    }
}
