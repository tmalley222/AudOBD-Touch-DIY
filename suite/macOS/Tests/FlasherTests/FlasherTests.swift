import XCTest
import CryptoKit
import AppKit
@testable import Flasher

final class FlasherTests: XCTestCase {
    func testEncryptedBackupRoundTripAndDamage() throws {
        let dir = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        defer { try? FileManager.default.removeItem(at:dir) }
        let key = SymmetricKey(size:.bits256)
        let content = Data(repeating:0x43, count:BackupVault.length)
        let hash = BackupVault.digest(content)
        let id = String(repeating:"a",count:64)
        func store(_ key:SymmetricKey) throws -> URL {
            try BackupVault.seal(content,id:id,digest:hash,key:key,directory:dir)
        }
        let url = try store(key)
        XCTAssertEqual(try store(key),url)
        let bits = try FileManager.default.attributesOfItem(atPath:url.path)[.posixPermissions] as? NSNumber
        XCTAssertEqual(bits?.intValue,0o600)
        var bytes = try Data(contentsOf:url)
        XCTAssertNotEqual(bytes.prefix(128),content.prefix(128))
        XCTAssertThrowsError(try store(SymmetricKey(size:.bits256)))
        bytes[32] ^= 1
        try bytes.write(to:url)
        XCTAssertThrowsError(try store(key))
        XCTAssertEqual(try Data(contentsOf:url),bytes)
    }
    func testRejectsTruncatedDataAndUnsafePaths() throws {
        let key = SymmetricKey(size:.bits256)
        let folder = FileManager.default.temporaryDirectory
        let content = Data(repeating:0,count:BackupVault.length)
        XCTAssertThrowsError(try BackupVault.seal(content,id:"../../test",digest:BackupVault.digest(content),key:key,directory:folder))
        XCTAssertThrowsError(try BackupVault.seal(Data(),id:String(repeating:"a",count:64),digest:BackupVault.digest(Data()),key:key,directory:folder))
        XCTAssertThrowsError(try BackupVault.seal(content,id:String(repeating:"a",count:64),digest:String(repeating:"b",count:64),key:key,directory:folder))
    }
    func testRejectsUnexpectedEngineEvents() {
        for input in [#"{"event":"seal"}"#, #"{"event":"block","index":0,"data":"AQ=="}"#,
                      #"{"event":"progress","stage":"write","percent":65}"#,
                      #"{"event":"complete","demo":false,"version":"fake","changed":true}"#,
                      #"{"event":"unknown"}"#] {
            var d = Decoder(demo:false, scanning:false)
            XCTAssertThrowsError(try d.handle(Data(input.utf8)) {_ in XCTFail("No authorization expected")})
        }
    }

    func testFeedbackOnlyDuringPhysicalScreenTest() throws {
        var hardware=Decoder(demo:false,scanning:false)
        let touch=Data(#"{"event":"touch"}"#.utf8)
        let feedback=Data(#"{"event":"touch_feedback","hint":"miss"}"#.utf8)
        let reject: (Request)throws->Void = {_ in XCTFail("Feedback should never authorize anything")}
        XCTAssertThrowsError(try hardware.handle(feedback,reply:reject))
        _=try hardware.handle(touch,reply:reject)
        for name in ["press","lift","miss","unstable","signal"] {
            let msg=Data("{\"event\":\"touch_feedback\",\"hint\":\"\(name)\"}".utf8)
            guard case .touchFeedback(let hint) = try hardware.handle(msg,reply:reject) else {return XCTFail("Missing touch hint")}
            XCTAssertEqual(hint.rawValue,name)
        }
        XCTAssertThrowsError(try hardware.handle(Data(#"{"event":"touch_feedback","hint":"confirmed"}"#.utf8),reply:reject))
        let ready=try JSONSerialization.data(withJSONObject:[
            "event":"ready", "id":String(repeating:"1",count:64),
            "token":String(repeating:"2",count:32),"suffix":"1234","version":"test","demo":false])
        guard case .ready = try hardware.handle(ready,reply:reject) else{return XCTFail("No separate confirmation")}
        XCTAssertThrowsError(try hardware.handle(feedback,reply:reject))
        var demo=Decoder(demo:true,scanning:false)
        _=try demo.handle(touch,reply:reject)
        XCTAssertThrowsError(try demo.handle(feedback,reply:reject))
    }

    func testSnapshotHandshakeWithSyntheticData() throws {
        let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        defer { try? FileManager.default.removeItem(at: directory) }
        let key = SymmetricKey(size: .bits256)
        let device = String(repeating: "1", count: 64)
        let challenge = String(repeating: "2", count: 32)
        let ack = String(repeating: "3", count: 32)
        let block = Data(repeating: 85, count: BackupVault.block)
        let digest = BackupVault.digest(Data(repeating: 85, count: BackupVault.length))
        var saved: URL?
        var acknowledgments: [Request] = []
        var decoder = Decoder(demo: false, scanning: false) { bytes, id, hash in
            XCTAssertTrue(acknowledgments.isEmpty)
            let url = try BackupVault.seal(bytes, id: id, digest: hash, key: key, directory: directory)
            saved = url
            return url
        }
        func feed(_ fields: [String:Any]) throws {
            let data = try JSONSerialization.data(withJSONObject: fields)
            _ = try decoder.handle(data) { acknowledgments.append($0) }
        }
        try feed(["event":"checking"])
        try feed(["event":"touch"])
        try feed(["event":"ready", "version":"release", "id":device, "suffix":"1A2B", "token":challenge, "demo":false])
        try feed(["event":"progress","stage":"backup","percent":100])
        let writing = ["event":"progress","stage":"write","percent":0] as [String:Any]
        let seal = ["event":"seal","token":ack,"digest":digest]
        XCTAssertThrowsError(try feed(writing))
        XCTAssertThrowsError(try feed(seal))
        XCTAssertThrowsError(try feed(["event":"block","index":1,"data":block.base64EncodedString()]))
        for i in 0..<(BackupVault.length / BackupVault.block) {
            try feed(["event":"block", "index":i, "data":block.base64EncodedString()])
        }
        XCTAssertThrowsError(try feed(["event":"seal","token":ack,"digest":"damaged"]))
        XCTAssertNil(saved)
        try feed(seal)
        XCTAssertTrue(FileManager.default.fileExists(atPath: try XCTUnwrap(saved).path))
        XCTAssertEqual(acknowledgments.count,1)
        XCTAssertEqual(acknowledgments.first?.op,"saved")
        XCTAssertEqual(acknowledgments.first?.token,ack)
        XCTAssertEqual(acknowledgments.first?.digest,digest)
        XCTAssertThrowsError(try feed(seal))
        try feed(writing)
        XCTAssertThrowsError(try feed(["event":"progress","stage":"boot","percent":0]))
    }

    @MainActor private func wait(_ setup:Setup, for expected: Step) async throws {
        for _ in 0..<360 {
            if setup.step == expected {return}
            try await Task.sleep(for:.milliseconds(50))
        }
        XCTFail("Expected \(expected), got \(setup.step)")
        throw BackupError.invalid
    }
    @MainActor func testEngineDemoAndRecovery() async throws {
        let setup = Setup()
        setup.begin(simulating:true, fail:true)
        try await wait(setup,for:.touch)
        XCTAssertTrue(setup.copy.title.contains("Click"))
        XCTAssertTrue(setup.copy.detail.contains("Return"))
        setup.tap()
        try await wait(setup,for:.ready)
        XCTAssertTrue(setup.demo)
        XCTAssertFalse(setup.copy.detail.contains(setup.suffix))
        XCTAssertTrue(setup.copy.detail.contains("demo"))
        setup.confirm()
        try await wait(setup,for:.problem("interrupted"))
        XCTAssertFalse(setup.busy)
        XCTAssertNil(setup.backup)
        XCTAssertTrue(setup.copy.detail.contains("without a cable"))
        setup.begin(simulating:true)
        try await wait(setup,for:.touch)
        setup.tap()
        try await wait(setup,for:.ready)
        setup.confirm()
        try await wait(setup,for:.done)
        XCTAssertTrue(setup.changed)
        XCTAssertNil(setup.backup)
        XCTAssertFalse(setup.version.isEmpty)
        XCTAssertTrue(setup.copy.title.contains("Demo"))
    }
    @MainActor func testCancelDemoAndRescan() async throws {
        let setup=Setup()
        setup.begin(simulating:true)
        try await wait(setup,for:.touch)
        setup.cancel()
        try await wait(setup,for:.discovery)
        XCTAssertFalse(setup.demo)
        for _ in 0..<100 {
            if setup.scanned {break}
            try await Task.sleep(for:.milliseconds(50))
        }
        XCTAssertTrue(setup.scanned)
        XCTAssertFalse(setup.busy)
    }

    func testPhysicalSetupInstructions() {
        let cable = InstallerCopy.discovery(count: 0, scanned: true, repair: false)
        XCTAssertTrue(cable.detail.contains("data cable"))
        XCTAssertTrue(InstallerCopy.discovery(count: 2, scanned: true, repair: false).title.contains("one display"))
        let touch = InstallerCopy.touch(.press, demo: false)
        XCTAssertTrue(touch.title.contains("on the gauge"))
        XCTAssertTrue(touch.detail.contains("green"))
        for hint in [TouchHint.press, .miss, .lift, .unstable, .signal] {
            let instruction = InstallerCopy.touch(hint, demo: false)
            XCTAssertFalse((instruction.title + instruction.detail).localizedCaseInsensitiveContains("click"))
            XCTAssertFalse(instruction.detail.contains("Return"))
        }
        for repair in [true, false] {
            let ready = InstallerCopy.confirmation(repair: repair, demo: false, suffix: "9DA4")
            XCTAssertTrue(ready.title.contains(repair ? "Repair" : "Install"))
            XCTAssertTrue(ready.detail.contains("9DA4"))
            XCTAssertTrue(ready.detail.contains("encrypted backup"))
            let running = InstallerCopy.progress(.write, repair: repair, demo: false, hasBackup: true)
            XCTAssertTrue(running.title.contains(repair ? "Repair" : "Install"))
            XCTAssertTrue(running.detail.contains("USB"))
        }
    }

    func testRecoveryOnlyPromisesAnExistingBackup() {
        for code in ["write", "verify", "boot", "interrupted", "protocol"] {
            let saved = InstallerCopy.error(code, repair: true, demo: false, hasBackup: true)
            let none = InstallerCopy.error(code, repair: true, demo: false, hasBackup: false)
            XCTAssertTrue(saved.status.contains("Backup saved"))
            XCTAssertFalse(none.status.contains("Backup saved"))
            XCTAssertFalse(none.status.contains("No changes"))
        }
        for code in ["probe", "touch_timeout", "touch_signal", "expired", "backup", "vault", "layout", "newer"] {
            XCTAssertEqual(InstallerCopy.error(code, repair: false, demo: false, hasBackup: false).status, "No changes made")
        }
        let unchanged = InstallerCopy.completion(repair: true, demo: false, changed: false, version: "r4")
        XCTAssertTrue(unchanged.title.contains("up to date"))
    }

    @MainActor func testInstallerTextFitsTheFixedWindow() async {
        // Exercise physical-only states without creating a USB session.
        var screens: [InstallerCopy] = []
        for repair in [false, true] {
            for count in 0...2 {
                screens.append(.discovery(count: count, scanned: true, repair: repair))
            }
            for demo in [false, true] {
                for hint in [TouchHint.press, .miss, .lift, .unstable, .signal] {
                    screens.append(.touch(hint, demo: demo))
                }
                screens.append(.confirmation(repair: repair, demo: demo, suffix: "FFFF"))
                for phase in [Phase.backup, .write, .verify, .boot] {
                    screens.append(.progress(phase, repair: repair, demo: demo, hasBackup: !demo))
                }
                for changed in [true, false] {
                    screens.append(.completion(repair: repair, demo: demo, changed: changed, version: "2026.12.30-r4"))
                }
                for fault in ["missing","package","port","connection","protected","unsupported","layout","newer",
                              "different","probe","touch_timeout","touch_signal","expired","backup","vault",
                              "write","interrupted","verify","boot","protocol"] {
                    screens.append(.error(fault, repair: repair, demo: demo, hasBackup: false))
                }
            }
        }
        let bodyFont = NSFont.systemFont(ofSize: 14)
        let lineHeight = NSLayoutManager().defaultLineHeight(for: bodyFont)
        for screen in screens {
            let title = (screen.title as NSString).size(withAttributes: [.font: NSFont.systemFont(ofSize: 24, weight: .semibold)])
            XCTAssertLessThanOrEqual(title.width, 600, screen.title)
            let body = (screen.detail as NSString).boundingRect(with: NSSize(width: 460, height: 500),
                options: [.usesLineFragmentOrigin, .usesFontLeading], attributes: [.font: bodyFont])
            XCTAssertLessThanOrEqual(body.height, 3 * lineHeight + 1, screen.detail)
            let footer = (screen.status as NSString).size(withAttributes: [.font: NSFont.systemFont(ofSize: 13)])
            XCTAssertLessThanOrEqual(footer.width, 220, screen.status)
        }
    }
}
