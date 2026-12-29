// swift-tools-version: 5.10
import PackageDescription

let package = Package(
    name: "ColorLaserSetup",
    platforms: [.macOS(.v13)],
    products: [
        .executable(name: "color-laser-setup", targets: ["ColorLaserSetup"]),
        .executable(name: "dell-c1765-ica-scanner", targets: ["DellICAScanner"]),
        .executable(name: "dell-c1765-ica-rewrite", targets: ["DellICAScannerRewrite"]),
        .executable(name: "dell-c1765-print-filter", targets: ["DellCUPSPrintFilter"]),
        .executable(name: "dell-c1765-fax-filter", targets: ["DellCUPSFaxFilter"]),
        // Offline diagnostic only.  It is not referenced by packaging or either CUPS filter.
        .executable(name: "dell-c1765-raster-pipeline-diagnostic", targets: ["DellCUPSRasterPipelineDiagnostic"]),
        // Offline Gray/Standard reference diagnostic only; it cannot emit HBPL or printer bytes.
        .executable(name: "dell-c1765-gray-key-diagnostic", targets: ["DellCUPSGrayKeyDiagnostic"]),
        // Explicitly enabled, review-only CUPS filter experiment. It is neither
        // packaged nor referenced by the production filter or any queue.
        .executable(name: "dell-c1765-gray-experimental-filter", targets: ["DellCUPSGrayExperimentalFilter"]),
        // Separate, uninstalled RGB experiment: fixed A4/Letter profiles only.
        .executable(name: "dell-c1765-rgb-experimental-filter", targets: ["DellCUPSRGBExperimentalFilter"]),
        .executable(name: "dell-c1765-experimental-dispatch", targets: ["DellCUPSExperimentalDispatch"]),
    ],
    targets: [
        .executableTarget(name: "ColorLaserSetup"),
        .executableTarget(
            name: "DellICAScannerRewrite",
            linkerSettings: [.linkedFramework("ICADevices"), .linkedFramework("CFNetwork"), .linkedFramework("ImageIO")]
        ),
        .executableTarget(
            name: "DellICAScanner",
            linkerSettings: [.linkedFramework("ICADevices"), .linkedFramework("CFNetwork"), .linkedFramework("ImageIO")]
        ),
        .executableTarget(name: "DellCUPSPrintFilter", linkerSettings: [.linkedLibrary("cups")]),
        .executableTarget(name: "DellCUPSFaxFilter", linkerSettings: [.linkedLibrary("cups")]),
        .executableTarget(name: "DellCUPSRasterPipelineDiagnostic", linkerSettings: [.linkedLibrary("cups")]),
        .executableTarget(name: "DellCUPSGrayKeyDiagnostic", linkerSettings: [.linkedLibrary("cups")]),
        .executableTarget(name: "DellCUPSGrayExperimentalFilter", linkerSettings: [.linkedLibrary("cups")]),
        .executableTarget(name: "DellCUPSRGBExperimentalFilter", linkerSettings: [.linkedLibrary("cups")]),
        .executableTarget(name: "DellCUPSExperimentalDispatch"),
    ]
)
