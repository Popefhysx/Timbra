// swift-tools-version:5.10
import PackageDescription

let package = Package(
    name: "Timbra",
    platforms: [.macOS("15.0")],
    targets: [
        .executableTarget(name: "Timbra", path: "Sources/Timbra")
    ]
)
