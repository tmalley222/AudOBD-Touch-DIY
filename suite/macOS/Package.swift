// swift-tools-version: 6.0
import PackageDescription
let package = Package(
    name: "AudOBDFlasher",
    platforms: [.macOS(.v14)],
    products: [.executable(name: "AudOBDFlasher", targets: ["Flasher"])],
    targets: [
        .executableTarget(name: "Flasher"),
        .testTarget(name: "FlasherTests", dependencies: ["Flasher"])
    ])
