# Dell C1765 ICA reconstruction findings

## Fresh-source inventory (2026-12-03)

The requested `Originals/scan` path is absent.  The preserved scanner source
actually present is `Originals/scanner/Dell C1765 MFP Scanner (ICA).app`; no
file under `Originals/` was modified.  Its three native Mach-O components are
x86_64-only: the ICA executable (298,752 bytes,
`8af63105ff6bbde081e388b3fe4ec90a69e61c7244501327d5d03e1f9f0942b1`),
`SWLLD.dylib` (823,984 bytes,
`f8db66bdd19fcf9842f908cc3924b8d85ce2e4021dc0aa1feea077c2985c6fc9`),
and `dltsm1zcl.dylib` (90,496 bytes,
`1df52b12cc2b8b9275a93de0495be38fb309f6c5359717f2c6464ffba15b02cd`).
The bundle additionally contains its Info.plist, PkgInfo, DeviceMatchingInfo
and ScannerProperties plists, localized UTF-16 string tables, an icon, and a
nib. `SWLLD.dylib` imports Carbon, IOKit, CoreFoundation, and CoreServices;
the ICA executable imports ICADevices callbacks.  The current ARM64 source is
`Sources/DellICAScanner/main.c`; its package stages a new executable while
retaining original non-native resources and excludes both original x86
dylibs.  No decompiler result establishes a usable USB transport on this
host; the clean implementation therefore uses only the verified direct Dell
TCP path on port 23010.

## Direct observations

- `Originals/scanner/Dell C1765 MFP Scanner (ICA).app` contains an x86_64 ICA executable, `SWLLD.dylib`, `dltsm1zcl.dylib`, `ScannerProperties.plist`, `DeviceMatchingInfo.plist`, localized strings, an icon, and a nib. The scanner executable imports `ICD_ScannerMain`, `ICDScannerNewObjectInfoCreated`, and `ICDSendNotification`.
- The ICA executable's exported/decompiled callbacks include `OpenTCPIPDevice`, `OpenSession`, `CloseSession`, `GetParameters`, `SetParameters`, and `Start`. `OpenTCPIPDevice` makes a virtual-scanner object keyed by `kICABonjourServiceNameKey`; the later callbacks forward to that object.
- The exact plist root is `Scanner Name` = `Dell C1765 MFP Scanner` and `Scanner Properties` = `{ functionalUnitProperties: [...] }`. The first unit has `unitNumber` 0 and its nested `functionalUnits.selectedFunctionalUnitType` is numeric `0`; the second is unit 3.
- `SWLLD.dylib` is x86_64 and contains the literal TCP service `23010`. Its `CNetDevice::OpenEx` calls `tcp_connect(host, "23010", ...)` before opening CF streams.
- The protocol encoders establish: simple requests are four bytes (`command`, two native-endian parameter bytes, byte flag); scan-info is 164 bytes (`0x49`, three zero header bytes, then a 160-byte native-endian scan-info struct); abort is five bytes (`0x4d`, abort type, three zero bytes). Response decoding reads an 8-byte header; `0x53` is status, and `0x44` supplies a little-endian payload length at byte 1 plus a flag at byte 5.

## Lifecycle map

`OpenTCPIPDevice` -> create virtual scanner only -> `OpenSession` -> `GetParameters` -> `SetParameters` -> `Start` -> worker: lock (`0x4c`) -> SetScanInfo (`0x49`) -> receive `0x44` data / terminal `0x53` -> unlock (`0x55`). Cancellation sets a shared flag and emits abort (`0x4d`) from the scan worker; the original buffers data in a pool before ICA reads it.

The original does not prove an arm64 packet can be accepted without a real-device trace. In particular, the exact mapping from ICA parameters to all 160 scan-info payload bytes needs live protocol capture/response validation; package/build checks cannot establish this.

## Capture comparison status (2026-12-03)

`dell-x86-full(3).pcap` shows the debug-driver failure precisely: after `4c 00 00 00`, the Dell replies `53 03 03 00 00 00 00 00` and sends FIN; the old retry sent another `0x4c` one second later on that closed connection and received RST. The successful `dell-x86-full.pcap` remains on proprietary TCP port 23010: a `53 00` lock response is followed by the 164-byte `0x49` setup request, its status response, and `0x44` image frames before the ICA scan completes. The driver now closes after every retryable `53 03 03`, waits one second, opens a fresh port-23010 TCP connection, and retries `0x4c` up to 30 times. Its millisecond logs record every status, close, reconnect, eventual `53 00` readiness, `0x49` setup, `0x44` frame, and ICA page publication; hardware execution remains required to verify this rebuilt binary's live scan.

The debug port remains **unverified**. It must not be called successful until a capture records that same exchange from this arm64 module and Image Capture reads the published image object. When both PCAPs are supplied, compare TCP stream reassembly rather than TCP packet count (one TCP packet can contain partial or multiple protocol frames), then verify the logged boundaries, elapsed times, scan-info bytes, statuses, total `0x44` payload length, and FIN/RST sequence.

## ICA coexistence

The installer adds only `Dell C1765 - Apple Silicon Debug.app` at `/Library/Image Capture/Devices/`, with bundle identifier and preferences domain `com.dell.c1765.applesilicon.debug.ica`; its log is `/Library/Application Support/Dell C1765 Apple Silicon Debug/Logs/ica-driver.log`. It neither installs nor changes the official Dell bundle. Both modules retain the same scanner matching metadata, while ICA selects a module for a device match instead of exposing a reliable per-driver chooser; Image Capture therefore cannot be claimed to enumerate both for one scanner. To switch reversibly, quit Image Capture and temporarily move only the debug bundle out of `/Library/Image Capture/Devices/` to test the official module, then move it back and reopen Image Capture to test the debug module; never alter the official bundle.

## This build

The arm64 callback now returns the installed original `ScannerProperties.plist` root verbatim instead of manufacturing a flattened capability dictionary. The packager no longer overwrites the original scanner name. The package was inspected after expansion: its ICA executable is arm64, its plist scanner name is `Dell C1765 MFP Scanner`, and selected functional unit is numeric `0`.

## ICA executable comparison with the `-15` build (2026-12-03)

The current source and the `-15` runtime trace show no functional scanner
difference that warrants a corrective source change.  The `-15` executable
registered the complete ICA callback table, including `WriteFileData`, and
completed two distinct `Start` generations.  Generation 1 sent the recovered
2560x3520 RGB overview (27,033,600 bytes in 1,760 Dell `0x44` frames);
generation 2 sent the 2560x3328 RGB scan (25,559,040 bytes in 1,664 frames).
Both received terminal `0x53 00`, published a nonblank RGB buffer through
`ScanProgressStatus` plus image information and an ICA reply, then emitted
exactly one scanner-targeted `ScannerPageDone`, registered a distinct file
child, sent `ObjectAdded`, and sent `ScannerScanDone`.

That is the same scanner publication path implemented in
`Sources/DellICAScanner/main.c`: preserved per-Start pages, overview-then-scan
geometry, direct Dell TCP/23010 transport, `ScanProgressStatus` image handoff,
one bare `ScannerPageDone` before child registration, and the file-data
callback.  The current installer is rebuilt from that unchanged scanner source;
any executable-byte difference is expected build/package metadata rather than
a demonstrated scanner-function change.  Corrective action was therefore
limited to rebuilding and revalidating—no scanner behavior was changed.  This
comparison proves the driver-side transaction and ICA acknowledgements only;
it does not prove Image Capture visibly rendered or saved either page without
a fresh observed hardware run.
