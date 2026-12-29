import AppKit
import Foundation

private let scannerArchitectureStatus = "Scanning is performed only by the installed Apple-Silicon ICA driver, directly against the Dell scanner protocol. No proxy service is used."
private let scannerPreferencesDomain = "com.dell.c1765.applesilicon.debug.ica"
private let temporaryScannerAddressKey = "TemporaryScannerAddress"
private let savePreviewDiagnosticKey = "SavePreviewDiagnostic"

final class SettingsController: NSObject {
    private let status = NSTextField(labelWithString: "A4 · 600 dpi · RGB — verified C1765 defaults")
    private let preview = NSTextView()
    private let color = NSPopUpButton()
    private let duplex = NSPopUpButton()
    private let media = NSPopUpButton()
    private let copies = NSStepper()
    private let scannerAddress = NSTextField()
    private let savePreviewDiagnostic = NSButton(checkboxWithTitle: "Save next scan's raw RGB and viewable PPM diagnostic in /private/tmp", target: nil, action: nil)
    private var scannerPreferences: UserDefaults { UserDefaults(suiteName: scannerPreferencesDomain)! }

    func makeWindow() -> NSWindow {
        let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 760, height: 940), styleMask: [.titled, .closable, .miniaturizable, .resizable], backing: .buffered, defer: false)
        window.title = "Apple Silicon Dell c1765nfw"
        let root = NSStackView(); root.orientation = .vertical; root.alignment = .leading; root.spacing = 14; root.edgeInsets = NSEdgeInsets(top: 28, left: 34, bottom: 24, right: 34)
        window.contentView = root
        let brand = NSTextField(labelWithString: "APPLE SILICON DELL C1765NFW"); brand.font = .boldSystemFont(ofSize: 13); brand.textColor = .systemBlue
        let title = NSTextField(labelWithString: "Print Settings"); title.font = .boldSystemFont(ofSize: 30)
        let subtitle = NSTextField(labelWithString: "Apple Silicon reconstruction of the verified legacy print filter"); subtitle.textColor = .secondaryLabelColor
        root.addArrangedSubview(brand); root.addArrangedSubview(title); root.addArrangedSubview(subtitle)
        let scope = NSTextField(wrappingLabelWithString: "Capability scope: the print settings are reconstructed for Apple Silicon. \(scannerArchitectureStatus)")
        scope.maximumNumberOfLines = 0; scope.textColor = .secondaryLabelColor; scope.font = .systemFont(ofSize: 13)
        scope.translatesAutoresizingMaskIntoConstraints = false; scope.widthAnchor.constraint(equalToConstant: 680).isActive = true
        root.addArrangedSubview(scope)
        let deviceBox = NSBox(); deviceBox.title = "Reported printer details"; deviceBox.contentViewMargins = NSSize(width: 18, height: 14); deviceBox.translatesAutoresizingMaskIntoConstraints = false; root.addArrangedSubview(deviceBox); deviceBox.widthAnchor.constraint(equalToConstant: 680).isActive = true
        let deviceDetails = NSTextField(wrappingLabelWithString: "For hardware validation, enter and save a temporary scanner address below. When saved, the ICA driver uses it directly instead of waiting for automatic discovery. Clear it after testing; it is not a permanent device address.")
        deviceDetails.maximumNumberOfLines = 0; deviceDetails.textColor = .secondaryLabelColor; deviceDetails.font = .systemFont(ofSize: 13); deviceDetails.translatesAutoresizingMaskIntoConstraints = false; deviceDetails.widthAnchor.constraint(equalToConstant: 620).isActive = true; deviceBox.contentView = deviceDetails
        let scanBox = NSBox(); scanBox.title = "Direct Dell scanning"; scanBox.contentViewMargins = NSSize(width: 18, height: 14); scanBox.translatesAutoresizingMaskIntoConstraints = false; root.addArrangedSubview(scanBox); scanBox.widthAnchor.constraint(equalToConstant: 680).isActive = true
        let scanForm = NSStackView(); scanForm.orientation = .vertical; scanForm.alignment = .leading; scanForm.spacing = 8; scanBox.contentView = scanForm
        let scanHelp = NSTextField(wrappingLabelWithString: "Use Image Capture to scan. The ICA driver connects directly to the Dell using the recovered lifecycle: lock (0x4c), SetScanInfo (0x49), data/status packets, and abort (0x4d). The original driver identifies TCP port 23010, but its reachability could not be live-tested from this build sandbox; a real scan is required to confirm the endpoint and produce an image.")
        scanHelp.maximumNumberOfLines = 0; scanHelp.textColor = .secondaryLabelColor; scanHelp.font = .systemFont(ofSize: 13); scanHelp.translatesAutoresizingMaskIntoConstraints = false; scanHelp.widthAnchor.constraint(equalToConstant: 620).isActive = true; scanForm.addArrangedSubview(scanHelp)
        scannerAddress.placeholderString = "Temporary scanner address"
        scannerAddress.stringValue = scannerPreferences.string(forKey: temporaryScannerAddressKey) ?? ""
        scannerAddress.translatesAutoresizingMaskIntoConstraints = false; scannerAddress.widthAnchor.constraint(equalToConstant: 260).isActive = true
        let addressRow = NSStackView(); addressRow.orientation = .horizontal; addressRow.spacing = 8
        addressRow.addArrangedSubview(scannerAddress)
        let saveAddress = NSButton(title: "Save test address", target: self, action: #selector(saveScannerAddress)); saveAddress.bezelStyle = .rounded; addressRow.addArrangedSubview(saveAddress)
        let clearAddress = NSButton(title: "Clear", target: self, action: #selector(clearScannerAddress)); clearAddress.bezelStyle = .rounded; addressRow.addArrangedSubview(clearAddress)
        scanForm.addArrangedSubview(addressRow)
        savePreviewDiagnostic.state = scannerPreferences.bool(forKey: savePreviewDiagnosticKey) ? .on : .off
        savePreviewDiagnostic.target = self
        savePreviewDiagnostic.action = #selector(setPreviewDiagnostic)
        scanForm.addArrangedSubview(savePreviewDiagnostic)
        let diagnosticHelp = NSTextField(wrappingLabelWithString: "Use only for the next test scan: it writes sensitive image data outside system logs as a private raw RGB file and a PPM you can open in Preview. Turn it off after confirming the image.")
        diagnosticHelp.maximumNumberOfLines = 0; diagnosticHelp.textColor = .secondaryLabelColor; diagnosticHelp.font = .systemFont(ofSize: 12); diagnosticHelp.translatesAutoresizingMaskIntoConstraints = false; diagnosticHelp.widthAnchor.constraint(equalToConstant: 620).isActive = true; scanForm.addArrangedSubview(diagnosticHelp)
        let installerBox = NSBox(); installerBox.title = "Where is the installer?"; installerBox.contentViewMargins = NSSize(width: 18, height: 14); installerBox.translatesAutoresizingMaskIntoConstraints = false; root.addArrangedSubview(installerBox); installerBox.widthAnchor.constraint(equalToConstant: 680).isActive = true
        let installerHelp = NSTextField(wrappingLabelWithString: "Open the project’s dist folder and use the installer with the timestamp in its name (Dell-C1765-Apple-Silicon-Debug-Installer-<build>.pkg); it is a fresh build, not a cached copy. Dell C1765 Apple Silicon Debug Installer.pkg remains as the latest alias. It installs the separate debug ICA module and its uninstall helper, without changing the official Dell driver.")
        installerHelp.maximumNumberOfLines = 0; installerHelp.textColor = .secondaryLabelColor; installerHelp.font = .systemFont(ofSize: 13); installerHelp.translatesAutoresizingMaskIntoConstraints = false; installerHelp.widthAnchor.constraint(equalToConstant: 620).isActive = true; installerBox.contentView = installerHelp
        let driverBox = NSBox(); driverBox.title = "Adding your printer"; driverBox.contentViewMargins = NSSize(width: 18, height: 14); driverBox.translatesAutoresizingMaskIntoConstraints = false; root.addArrangedSubview(driverBox); driverBox.widthAnchor.constraint(equalToConstant: 680).isActive = true
        let driverHelp = NSStackView(); driverHelp.orientation = .vertical; driverHelp.alignment = .leading; driverHelp.spacing = 6; driverBox.contentView = driverHelp
        let driverName = NSTextField(labelWithString: "Installed profiles: C1765nf and C1765nfw — Print and Fax"); driverName.font = .boldSystemFont(ofSize: 14); driverHelp.addArrangedSubview(driverName)
        let driverSteps = NSTextField(wrappingLabelWithString: "The package includes the four matching PPD definitions as reference resources. Print profiles default to A4, 600 dpi, and RGB; fax profiles default to A4 and 203 × 98 dpi, with up to 406 × 392 dpi."); driverSteps.maximumNumberOfLines = 0; driverSteps.textColor = .secondaryLabelColor; driverSteps.font = .systemFont(ofSize: 13); driverSteps.translatesAutoresizingMaskIntoConstraints = false; driverSteps.widthAnchor.constraint(equalToConstant: 620).isActive = true; driverHelp.addArrangedSubview(driverSteps)
        let copyDriver = NSButton(title: "Copy driver name", target: self, action: #selector(copyDriverName)); copyDriver.bezelStyle = .rounded; driverHelp.addArrangedSubview(copyDriver)
        let box = NSBox(); box.title = "Job setup"; box.contentViewMargins = NSSize(width: 18, height: 16); box.translatesAutoresizingMaskIntoConstraints = false; root.addArrangedSubview(box); box.widthAnchor.constraint(equalToConstant: 680).isActive = true
        let form = NSStackView(); form.orientation = .vertical; form.alignment = .leading; form.spacing = 10; box.contentView = form
        form.addArrangedSubview(label("Paper     A4 (595 × 842 pt)     ·     Quality     600 dpi"))
        color.addItems(withTitles: ["Color (RGB)", "Black (grayscale)"]); form.addArrangedSubview(row("Output color", color))
        duplex.addItems(withTitles: ["One-sided", "Two-sided · long edge", "Two-sided · short edge"]); form.addArrangedSubview(row("Two-sided printing", duplex))
        copies.minValue = 1; copies.maxValue = 999; copies.integerValue = 1; media.addItems(withTitles: ["Plain", "PlainThick", "Recycled", "Label", "Envelope", "Plain-side2"])
        let controls = NSStackView(); controls.orientation = .horizontal; controls.spacing = 12; controls.addArrangedSubview(label("Copies")); controls.addArrangedSubview(copies); controls.addArrangedSubview(label("Media")); controls.addArrangedSubview(media); form.addArrangedSubview(controls)
        let button = NSButton(title: "Prepare job settings", target: self, action: #selector(prepare)); button.bezelStyle = .rounded; form.addArrangedSubview(button)
        status.textColor = .systemBlue; form.addArrangedSubview(status)
        preview.isEditable = false; preview.font = .monospacedSystemFont(ofSize: 12, weight: .regular); let scroll = NSScrollView(); scroll.documentView = preview; scroll.hasVerticalScroller = true; scroll.borderType = .bezelBorder; scroll.translatesAutoresizingMaskIntoConstraints = false; scroll.widthAnchor.constraint(equalToConstant: 620).isActive = true; scroll.heightAnchor.constraint(equalToConstant: 110).isActive = true; form.addArrangedSubview(scroll)
        let foot = NSTextField(labelWithString: "The debug ICA module installs separately and never changes the official Dell ICA bundle, printer queues, or other Dell software."); foot.font = .systemFont(ofSize: 12); foot.textColor = .secondaryLabelColor; root.addArrangedSubview(foot)
        return window
    }
    private func label(_ text: String) -> NSTextField { NSTextField(labelWithString: text) }
    private func row(_ title: String, _ control: NSView) -> NSStackView { let stack = NSStackView(); stack.orientation = .horizontal; stack.spacing = 12; let l = label(title); l.widthAnchor.constraint(equalToConstant: 145).isActive = true; stack.addArrangedSubview(l); stack.addArrangedSubview(control); return stack }
    @objc private func copyDriverName() {
        NSPasteboard.general.clearContents()
        NSPasteboard.general.setString("Dell C1765nfw Color MFP", forType: .string)
        status.stringValue = "Copied the exact C1765nfw print PPD name."
    }
    @objc private func prepare() {
        let blocked = ["Label", "Envelope", "Plain-side2", "PlainThick-side2", "Covers-side2", "Coated-side2", "Recycled-side2"]
        let selectedMedia = media.titleOfSelectedItem ?? "Plain"
        guard duplex.indexOfSelectedItem == 0 || !blocked.contains(selectedMedia) else { status.stringValue = "\(selectedMedia) cannot be used with two-sided printing."; preview.string = ""; return }
        let duplexValue = ["OFF", "LONGEDGE", "SHORTEDGE"][duplex.indexOfSelectedItem]
        let colorValue = color.indexOfSelectedItem == 0 ? "COLOR" : "GRAYSCALE"
        preview.string = "@PJL SET DUPLEX=\(duplexValue)\r\n@PJL SET MEDIASOURCE=0\r\n@PJL SET RENDERMODE=\(colorValue)\r\n@PJL SET RESOLUTION=600\r\n@PJL SET BITSPERPIXEL=2\r\n@PJL SET COPIES=\(copies.integerValue)\r\n"
        status.stringValue = "Prepared the original filter’s PJL setup sequence."
    }

    @objc private func saveScannerAddress() {
        let address = scannerAddress.stringValue.trimmingCharacters(in: .whitespacesAndNewlines)
        var rawAddress = in_addr()
        guard inet_pton(AF_INET, address, &rawAddress) == 1 else {
            status.stringValue = "Enter a valid IPv4 test address before saving."
            return
        }
        scannerPreferences.set(address, forKey: temporaryScannerAddressKey)
        status.stringValue = "Saved a temporary direct-scan test address; it overrides discovery until cleared."
    }

    @objc private func clearScannerAddress() {
        scannerPreferences.removeObject(forKey: temporaryScannerAddressKey)
        scannerAddress.stringValue = ""
        status.stringValue = "Cleared the temporary scanner test address."
    }

    @objc private func setPreviewDiagnostic() {
        let enabled = savePreviewDiagnostic.state == .on
        scannerPreferences.set(enabled, forKey: savePreviewDiagnosticKey)
        status.stringValue = enabled ? "The next scan will save private raw RGB and PPM diagnostics in /private/tmp." : "Preview diagnostic capture is off."
    }

}

let app = NSApplication.shared
let controller = SettingsController()
let window = controller.makeWindow()
app.setActivationPolicy(.regular)
app.activate(ignoringOtherApps: true)
window.makeKeyAndOrderFront(nil)
app.run()
