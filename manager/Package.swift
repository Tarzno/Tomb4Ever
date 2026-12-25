// swift-tools-version: 5.10
// The Tomb4Ever game manager: a native macOS app that bundles the engine (`make_app.sh`).
//   T4PCore    - everything without a window: game folders, the engine launcher, later the library,
//                the importer, config.ini and the save headers. Tested with `swift test`.
//   Tomb4Ever  - the app itself (SwiftUI).
//   tomb4ever-manifest - the app's manifest generator for the command line (`ManifestCommand` in T4PCore); not in the bundle.
import PackageDescription

let package = Package(
    name: "Tomb4EverManager",
    platforms: [.macOS(.v14)],
    targets: [
        .target(name: "T4PCore"),
        .executableTarget(name: "Tomb4Ever", dependencies: ["T4PCore"], path: "Sources/Tomb4EverApp"),
        .executableTarget(name: "tomb4ever-manifest", dependencies: ["T4PCore"], path: "Sources/ManifestTool"),
        .testTarget(name: "T4PCoreTests", dependencies: ["T4PCore"]),
    ]
)
