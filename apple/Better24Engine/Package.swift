// swift-tools-version: 6.0
import PackageDescription

let package = Package(
    name: "Better24Engine",
    platforms: [
        .iOS(.v17),
        .macOS(.v14),
    ],
    products: [
        .library(
            name: "Better24Engine",
            targets: ["Better24Engine"]
        ),
        .executable(
            name: "Better24ParityCLI",
            targets: ["Better24ParityCLI"]
        ),
    ],
    targets: [
        .target(
            name: "Better24Engine",
            swiftSettings: [
                .swiftLanguageMode(.v6),
            ]
        ),
        .executableTarget(
            name: "Better24ParityCLI",
            dependencies: ["Better24Engine"],
            swiftSettings: [
                .swiftLanguageMode(.v6),
            ]
        ),
        .testTarget(
            name: "Better24EngineTests",
            dependencies: ["Better24Engine"],
            swiftSettings: [
                .swiftLanguageMode(.v6),
            ]
        ),
    ]
)
