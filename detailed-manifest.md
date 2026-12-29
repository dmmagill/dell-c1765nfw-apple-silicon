# Dell C1765 x86 Scanner Application — Fresh Technical Manifest

## Scope and method

This manifest is a fresh static inventory of the original x86_64 scanner bundle at `Originals/scanner/Dell C1765 MFP Scanner (ICA).app`. It deliberately does not rely on earlier port conclusions. The bundle contains one executable and two bundled x86_64 libraries:

| Component | SHA-256 | Defined code symbols | Static-analysis routines |
| --- | --- | ---: | ---: |
| `Contents/MacOS/Dell C1765 MFP Scanner (ICA)` | `8af63105ff6bbde081e388b3fe4ec90a69e61c7244501327d5d03e1f9f0942b1` | 389 | 630 |
| `Contents/Resources/SWLLD.dylib` | `1df52b12cc2b8b9275a93de0495be38fb309f6c5359717f2c6464ffba15b02cd` | 228 | 396 |
| `Contents/Resources/dltsm1zcl.dylib` | `f8db66bdd19fcf9842f908cc3924b8d85ce2e4021dc0aa1feea077c2985c6fc9` | 486 | 641 |

The complete machine-derived defined-code-symbol ledger follows in the appendices (1,103 named code symbols). A separate control-flow pass recovered 1,667 routine records total, including compiler-generated, unnamed, zero-size, and import-thunk functions. That analysis reports 37 unresolved indirect jumps in the main executable and one in SWLLD; therefore this is a complete **recoverable static** inventory, not a claim that runtime-dispatched code is absent.

## What the original does

- **ICA integration:** callback procedures prefixed `_ICD_Scanner…` bridge Image Capture/ICA lifecycle requests to an Objective-C `VirtualScanner`.
- **Discovery and device transports:** USB matching/location lookup, TCP/IP opening, Bonjour/DNS resolution, and FireWire/disk-image paths are present.
- **Scan orchestration:** `ScannerLLD` initializes the low-level driver, starts/stops/cancels jobs, obtains image bands, checks feeder/status, and supplies image data.
- **Protocol implementation:** SWLLD contains request/response object classes (simple command, scan info, abort, gamma, status and scan-data), scanner state/session methods, network I/O, and SNMP discovery.
- **Image/presentation:** `ScannedImage`, `VirtualScanner`, a progress-bar nib/controller, localization, temporary/file object handling, and image-color adjustment are included.
- **Color library:** `dltsm1zcl.dylib` is a broad legacy color pipeline (profiles, curves/LUTs, scaling, screening, color removal, RGB/CMYK transforms). It is bundled but dynamically loaded as an optional image-adjustment backend; it is not an ARM64-compatible component.

The original main executable is x86_64-only, minimum macOS 10.6, has 13 linked frameworks/libraries and 329 imports. Its relevant native dependencies include Cocoa, ICADevices, IOKit, CoreFoundation/CoreServices, ApplicationServices, Carbon, DiskArbitration, libobjc, libstdc++, and libSystem.

## Functional map and Apple-silicon replication plan

| Original responsibility and evidence | Native ARM64 replacement plan | Acceptance test |
| --- | --- | --- |
| ICA callback surface: `OpenUSBDevice`, `OpenTCPIPDevice`, `CloseDevice`, sessions, parameters, status, start, object-info, read-data, properties, cleanup and periodic task | Keep a small C/Objective-C ICA plug-in target compiled for arm64; implement every required callback with explicit lifecycle state and CoreFoundation ownership. Do not reuse Intel machine code. | Image Capture discovers the device, negotiates parameters, starts and cancels a scan without callback errors. |
| `VirtualScanner` object model, functional-unit values, file/image object descriptions | Recreate as an ARC-managed Objective-C (or carefully retained C/CF) state object; preserve scanner/root versus child-image metadata and all parameter conversion boundaries. | Empty enumeration before scan, then image child metadata and streamable data after scan. |
| `ScannerLLD` scan workflow and SWLLD command/session layer | Implement a native Swift/C++/C transport module using Network.framework or BSD sockets. Encode/decode from observed wire behavior; retain bounded retries, cancellation, framing, timeouts and error mapping. | Record and compare test-session command sequence, status handling and complete image bytes against a physical scanner. |
| USB discovery/open and matching | Use IOKit only if USB support is required; port DeviceMatchingInfo rules and resolve a location ID to the target interface. Keep it separate from TCP transport. | USB attachment and unplug/replug have no stale handle or resource leak. |
| Bonjour/name/IP resolution | Use `NWBrowser`/Network.framework or CFNetwork as appropriate; retain IPv4/IPv6 resolution and explicit selection rules. | A device advertised through Bonjour resolves consistently on IPv4 and IPv6 test networks. |
| Scan-band/image construction | Collect frames into validated row-aligned RGB/gray buffers, create CGImage/CFData safely, and publish ICA image information before registering the final child object. | Nonblank preview and saved file have expected dimensions, stride, colorspace and byte count. |
| Progress, cancellation, button/feed status | Replace legacy nib-driven controller with a minimal native progress/cancel state or no UI where ICA owns UI. Preserve cancellation propagation and feeder/no-paper status. | Cancelling during transfer sends one abort and leaves next scan usable. |
| Optional color adjustment | Start with native ColorSync/CoreGraphics transforms or a deliberately documented passthrough. Port only behavior demonstrably required for scans; do not load the x86 color dylib. | Color/tone regressions are measured with a scanner test target; no Intel-only dynamic load remains. |
| Localization/resources | Copy legal/resource metadata, plist schemas, localized strings and icon assets only where needed; recreate nib behavior in native code if kept. | Bundle validates, localizes strings, and exposes expected scanner properties. |
| Packaging/signing | Produce an arm64 Mach-O, package under the Image Capture Devices location, codesign and inspect before installation. | `file`/Mach-O inspection reports arm64; clean install/uninstall and launch work on Apple silicon. |

## Implementation order

1. Freeze the callback ABI and property/parameter schema with a callback harness.
2. Implement the state machine and ICA object lifecycle first; test discovery and empty object enumeration.
3. Implement TCP protocol framing and cancellation with a local fake scanner, then confirm with hardware.
4. Add USB and Bonjour discovery as separate adapters.
5. Add image conversion/publication and image-child persistence.
6. Add optional color handling only after raw scan correctness is proven.
7. Package, sign, smoke-test, and regress all paths on Apple silicon.

## Inventory notes

- Symbol spellings are preserved exactly below; leading underscores and C++ mangling identify linkage rather than a recommended new API.
- Objective-C names are the most reliable method-level semantic inventory. C++ symbols should be demangled during implementation planning, not guessed from their mangled form.
- Constructors/destructors, trivial accessors, static initializers, compiler helpers, and import thunks are included in the raw code-symbol listings because they are contained executable code. They should generally be replaced by idiomatic constructors/RAII/ARC and platform APIs rather than copied mechanically.
- The original bundle also contains `ScannerProperties.plist`, `DeviceMatchingInfo.plist`, `ProgressBarController.nib`, `DellScanner.icns`, and localized `Dell_C_StringTable.strings` resources. These are inventory items, not executable procedures.

## Appendix A — Main executable: every defined code symbol

```text
0000000100014646  -[CustomProgress awakeFromNib]
0000000100014af0  -[CustomProgress setPresent:]
0000000100015000  -[LocalizedString getLocalizedStringForKey:]
0000000100014f9d  -[LocalizedString init]
0000000100015027  -[LocalizedString showMessage:]
000000010001281c  -[ProgressBarController awakeFromNib]
0000000100012859  -[ProgressBarController cancelAction:]
0000000100012ab1  -[ProgressBarController cancel]
00000001000127a1  -[ProgressBarController init]
0000000100012ac1  -[ProgressBarController setCancel:]
00000001000128b1  -[ProgressBarController setProgressValue:]
0000000100004f05  -[ScannedImage dealloc]
0000000100004f6e  -[ScannedImage filePath]
0000000100004f4e  -[ScannedImage icaObject]
0000000100004cf7  -[ScannedImage initWithFilePath:scannerObject:imageWidth:imageHeight:]
0000000100004f7f  -[ScannedImage objectInfo]
0000000100004f5e  -[ScannedImage setIcaObject:]
0000000100007a99  -[ScannerLLD CheckADFStatus]
0000000100007b21  -[ScannerLLD ColorAdjustStart]
0000000100007b10  -[ScannerLLD GetErrorCode]
0000000100007a4d  -[ScannerLLD cancelScan]
0000000100007a88  -[ScannerLLD closeScan]
00000001000082f9  -[ScannerLLD debugMsg:]
0000000100007c4a  -[ScannerLLD getAddressFromName:]
0000000100007dfc  -[ScannerLLD getAddressFromURL:]
00000001000080e5  -[ScannerLLD getBonjourIPAddress:serviceType:name:]
0000000100006b08  -[ScannerLLD getImageFromScanner:yOffset:ImageWidth:ImageHeight:ColorMode:XResolution:YResolution:ScanMethod:LocalID:IPAddress:IPAddress6:]
00000001000075ef  -[ScannerLLD getImageFromScannerByBand:ImageHeight:ColorMode:Colorspace:lastBand:]
0000000100006aa6  -[ScannerLLD initInsterface]
0000000100008120  -[ScannerLLD startListen:]
00000001000071f7  -[ScannerLLD startScan:yOffset:ImageWidth:ImageHeight:ColorMode:XResolution:YResolution:ScanMethod:LocalID:IPAddress:IPAddress6:]
00000001000082f1  -[ScannerLLD stopListen:]
0000000100007a75  -[ScannerLLD stopScan]
0000000100014e54  -[UsbManager CloseDevice]
0000000100014d18  -[UsbManager DeviceRemoved:]
0000000100014ea8  -[UsbManager GetDevice]
0000000100014d2b  -[UsbManager OpenDevice:]
0000000100014d0c  -[UsbManager ReleaseDeviceOpenToken:]
0000000100014ee3  -[UsbManager ReleaseDevice]
0000000100014f28  -[UsbManager dealloc]
0000000100014c53  -[UsbManager getDeviceOpenToken]
0000000100014be5  -[UsbManager initWithLocationID:]
000000010000a364  -[VirtualScanner _startScanningWithParams:]
000000010000e67d  -[VirtualScanner acquireButtonPress]
00000001000095e4  -[VirtualScanner addPropertiesToDictionary:]
000000010000d263  -[VirtualScanner bitDepth]
000000010000ecdb  -[VirtualScanner bsdName]
000000010000e769  -[VirtualScanner buttonPressed:]
000000010000e365  -[VirtualScanner closeRawFile]
00000001000097f5  -[VirtualScanner closeSessionWithParams:]
000000010000efb7  -[VirtualScanner colorSyncMode]
000000010000ec95  -[VirtualScanner createdForDiskImage]
0000000100008dca  -[VirtualScanner dealloc]
000000010000ed86  -[VirtualScanner deviceInfoPath]
000000010000ec73  -[VirtualScanner deviceObjectInfo]
000000010000eff0  -[VirtualScanner devicePollsForButtonPresses]
000000010000eea3  -[VirtualScanner documentExtension]
000000010000eedc  -[VirtualScanner documentFilePath]
000000010000edf8  -[VirtualScanner documentFolderPath]
000000010000ee31  -[VirtualScanner documentName]
000000010000ee6a  -[VirtualScanner documentUTI]
000000010000d5f9  -[VirtualScanner doneWarmUpMsg]
000000010000d2c7  -[VirtualScanner duplexEnabled]
000000010000d6e3  -[VirtualScanner feederNoPaperMsg]
000000010000ec18  -[VirtualScanner firewireGuid]
0000000100008976  -[VirtualScanner getAddressFromName:nameKey:]
000000010000e530  -[VirtualScanner getBytes:ofSize:]
0000000100009830  -[VirtualScanner getSelectedFunctionalUnitParams:]
000000010000cdb8  -[VirtualScanner getValueForKey:]
000000010000cef3  -[VirtualScanner getValueForVendorFeature:]
0000000100008386  -[VirtualScanner initWithDiskBSDName:andDASession:]
00000001000088ec  -[VirtualScanner initWithGUID:andIORegPath:]
0000000100008846  -[VirtualScanner initWithLocationID:]
0000000100008c08  -[VirtualScanner initWithParameters:]
00000001000087fa  -[VirtualScanner init]
0000000100009353  -[VirtualScanner isDocumentUTI_ICA_RAW]
000000010000f04c  -[VirtualScanner maxProgressBandSize]
0000000100009303  -[VirtualScanner name]
000000010000ec3a  -[VirtualScanner networkParams]
000000010000937a  -[VirtualScanner newColorspaceForCurrentFunctionalUnitSettings:andBitsPerPixel:]
000000010000d978  -[VirtualScanner newInvertedRect:]
0000000100009336  -[VirtualScanner numberOfScannedImages]
000000010000e2e7  -[VirtualScanner openRawFileForReading]
000000010000e228  -[VirtualScanner openRawFileForWriting]
00000001000097b6  -[VirtualScanner openSessionWithParams:]
000000010000d3f3  -[VirtualScanner physicalHeight]
000000010000d3c1  -[VirtualScanner physicalWidth]
000000010000d295  -[VirtualScanner pixelType]
000000010000ed4d  -[VirtualScanner propertyListPath]
000000010000e859  -[VirtualScanner readFileDataWithObjectInfo:intoBuffer:withOffset:andLength:]
0000000100008f48  -[VirtualScanner readProperties]
000000010000e326  -[VirtualScanner readRawFileWithBuffer:ofSize:]
000000010000e55d  -[VirtualScanner releaseProvider]
000000010000ea61  -[VirtualScanner removeObject:]
000000010000d425  -[VirtualScanner requestOverviewScanMsg]
000000010000e349  -[VirtualScanner rewindRawFile]
000000010000e54b  -[VirtualScanner rewind]
000000010000edbf  -[VirtualScanner sampleImageFilePath]
000000010000e395  -[VirtualScanner saveImageWithWidth:andHeight:]
000000010000e471  -[VirtualScanner saveImageWithWidth_BMP:andHeight:]
000000010000ef7e  -[VirtualScanner scannedImageMetadata]
000000010000ecb8  -[VirtualScanner scannerSessionOpened]
000000010000f013  -[VirtualScanner selectedFunctionalUnitTypeString]
000000010000ef15  -[VirtualScanner sendProgressNotificationsWithOverviewData]
000000010000ef38  -[VirtualScanner sendProgressNotificationsWithScanData]
000000010000ef5b  -[VirtualScanner sendProgressNotificationsWithoutData]
000000010000ecf1  -[VirtualScanner setBsdName:]
000000010000efcd  -[VirtualScanner setColorSyncMode:]
000000010000eca8  -[VirtualScanner setCreatedForDiskImage:]
000000010000ed9c  -[VirtualScanner setDeviceInfoPath:]
000000010000ec84  -[VirtualScanner setDeviceObjectInfo:]
000000010000f003  -[VirtualScanner setDevicePollsForButtonPresses:]
000000010000eeb9  -[VirtualScanner setDocumentExtension:]
000000010000eef2  -[VirtualScanner setDocumentFilePath:]
000000010000ee0e  -[VirtualScanner setDocumentFolderPath:]
000000010000ee47  -[VirtualScanner setDocumentName:]
000000010000ee80  -[VirtualScanner setDocumentUTI:]
000000010000ec29  -[VirtualScanner setFirewireGuid:]
000000010000e56e  -[VirtualScanner setLastButtonPressed:]
000000010000f05c  -[VirtualScanner setMaxProgressBandSize:]
000000010000ec50  -[VirtualScanner setNetworkParams:]
000000010000df09  -[VirtualScanner setOutputFilePath]
000000010000ed63  -[VirtualScanner setPropertyListPath:]
000000010000edd5  -[VirtualScanner setSampleImageFilePath:]
000000010000ef94  -[VirtualScanner setScannedImageMetadata:]
000000010000eccb  -[VirtualScanner setScannerSessionOpened:]
000000010000996d  -[VirtualScanner setSelectedFunctionalUnitParams:]
000000010000f029  -[VirtualScanner setSelectedFunctionalUnitTypeString:]
000000010000ef28  -[VirtualScanner setSendProgressNotificationsWithOverviewData:]
000000010000ef4b  -[VirtualScanner setSendProgressNotificationsWithScanData:]
000000010000ef6e  -[VirtualScanner setSendProgressNotificationsWithoutData:]
000000010000ec08  -[VirtualScanner setUsbLocationID:]
000000010000c33b  -[VirtualScanner setValueForKey:fromDictionary:]
000000010000c794  -[VirtualScanner setValuesForVendorFeaturesFromDictionary:]
000000010000ed2a  -[VirtualScanner setVolumePath:]
000000010000d7ca  -[VirtualScanner showErrorMsg:]
000000010000d50f  -[VirtualScanner showWarmUpMsg]
000000010000e542  -[VirtualScanner skipBytes:]
000000010000924d  -[VirtualScanner startReceivingButtonPressesFromDevice]
000000010000a163  -[VirtualScanner startScanningWithParams:]
00000001000092a8  -[VirtualScanner stopReceivingButtonPressesFromDevice]
000000010000e79c  -[VirtualScanner updateObjectInfo:forScannedImageAtIndex:]
000000010000d195  -[VirtualScanner updateScanParamsUsingValuesInDictionary:]
000000010000ebf8  -[VirtualScanner usbLocationID]
000000010000ed14  -[VirtualScanner volumePath]
000000010000e2c4  -[VirtualScanner writeRawFileWithBuffer:ofSize:]
000000010000d35d  -[VirtualScanner xNativeResolution]
000000010000d2f9  -[VirtualScanner xResolution]
000000010000d38f  -[VirtualScanner yNativeResolution]
000000010000d32b  -[VirtualScanner yResolution]
0000000100014a3b  _CAXCGColorFromNSColor
0000000100004fab  _LocationIDOfMatchingUSBDevice
0000000100008308  __GLOBAL__sub_I_ScannerLLD.mm
0000000100006196  __ICD_ScannerAddPropertiesToCFDictionary
0000000100005d3c  __ICD_ScannerCleanup
0000000100005a60  __ICD_ScannerCloseDevice
0000000100006294  __ICD_ScannerCloseSession
0000000100005ebf  __ICD_ScannerGetObjectInfo
0000000100006359  __ICD_ScannerGetParameters
00000001000055ee  __ICD_ScannerOpenFWDevice
00000001000061cf  __ICD_ScannerOpenSession
00000001000057ef  __ICD_ScannerOpenTCPIPDevice
0000000100005160  __ICD_ScannerOpenUSBDevice
0000000100005dbd  __ICD_ScannerPeriodicTask
0000000100005f34  __ICD_ScannerReadFileData
0000000100005f65  __ICD_ScannerSendMessage
000000010000641e  __ICD_ScannerSetParameters
000000010000655d  __ICD_ScannerStart
00000001000064dc  __ICD_ScannerStatus
0000000100001ccd  __Z10DS_LogTextPKcz
0000000100001666  __Z10FindStringPK10__CFStringS1_m
0000000100003c2c  __Z10LockBufferv
000000010001203d  __Z10SendNotifyll
000000010001256c  __Z10getDSTokeni
0000000100012722  __Z10putDSTokeni
0000000100001d8f  __Z11DEBUGPRINTFPcj
0000000100001de9  __Z11ReadOldTimev
00000001000101a1  __Z11find_ifnameP8ifs_infoi
0000000100003c39  __Z12UnlockBufferiiii
0000000100001da1  __Z12WriteOldTimed
0000000100010035  __Z12get_ifs_infoii
00000001000101bc  __Z13free_ifs_infoP8ifs_info
000000010001144f  __Z14ReadCompletionPviS_
00000001000145bf  __Z14UsbEventHandlejPh
000000010000f6f2  __Z14outputOidValuePhihS_i
00000001000026d1  __Z15GetAccessTockenPc
00000001000113ab  __Z15GetScanAgentCmdPci
0000000100001680  __Z16Big2LittleEndianPc
0000000100011290  __Z16CondInitFunctionP11_ThreadInfo
0000000100011e5d  __Z16NotifyReadThreadPv
00000001000015c6  __Z18CombiningTwoStringPK10__CFStringS1_
0000000100001d95  __Z18Debug_writeRAWDataPcj
000000010000165d  __Z18GetLocalizedStringP10__CFBundlePK10__CFStringS3_
000000010000137c  __Z18GetPreferencesPathPc
000000010000f7f8  __Z18outputRecvBufValuePhihS_i
00000001000123c3  __Z19PostUsbAccessNotifylj
000000010000140f  __Z19ProviderReleaseDataPvPKvm
00000001000027d8  __Z19ReleaseAccessTockeni
000000010000f78d  __Z19outputDeviceIdValuePhihS_i
0000000100011fd1  __Z20GetPreferencesFolderPc
00000001000122a4  __Z20NotificationCallbackP22__CFNotificationCenterPvPK10__CFStringPKvPK14__CFDictionary
000000010001158b  __Z20ReadPushButtonThreadPv
0000000100001434  __Z21BundleGetResourcePathP10__CFBundlePc
0000000100001686  __Z21GetIPAddressByBonjourPK10__CFStringS1_S1_Pc
000000010001224f  __Z21NotifyOberverRegisterPFvljE
0000000100012368  __Z22NotifyOberverUnegisterv
00000001000014e8  __Z23BundleDSGetResourcePathP10__CFBundlePc
0000000100001d9b  __Z23Debug_removeRAWDataFilev
00000001000112c4  __Z23WaitOnConditionFunctionP11_ThreadInfo
0000000100001b92  __Z24StartBrowsingForServicesv
0000000100012160  __Z25TerminateNotifyReadThreadv
0000000100011350  __Z26CreatePropertyListFromFilePK7__CFURL
00000001000112ff  __Z26SignalThreadUsingConditionP11_ThreadInfob
0000000100010028  __Z3maxii
00000001000124e5  __Z8isOpenDSi
000000010001309d  __ZL10WriteImageP16NSBitmapImageRepP8NSStringiii
0000000100012695  __ZL10getDSSemidPc
0000000100017238  __ZL12cxxConstructP11objc_object
0000000100017006  __ZL13demangledNamePKcb
00000001000125eb  __ZL14GetDSTokenFilePci
0000000100016e51  __ZL14initialize_impP11objc_objectP13objc_selector
0000000100001c74  __ZL15BrowserCallbackP21__CFNetServiceBrowsermPKvP13CFStreamErrorPv
000000010000188b  __ZL15ResolveCallbackP14__CFNetServiceP13CFStreamErrorPv
0000000100015281  __ZL15__ARCLite__loadv
00000001000171bd  __ZL16scanMangledFieldRPKcS0_S1_Ri
0000000100014dfd  __ZL17UsbReadCompletionPviS_
0000000100016d06  __ZL17transcribeMethodsP10objc_classP15glue_class_ro_t
00000001000117be  __ZL18UsbReadCompletion_PviS_
0000000100015b62  __ZL18add_image_hook_ARCPK11mach_headerl
0000000100016e57  __ZL18allocateMaybeSwiftP18glue_swift_class_tm
0000000100015808  __ZL19patch_lazy_pointersPK11mach_headerP7patch_tm
0000000100016d8a  __ZL19transcribeProtocolsP10objc_classP15glue_class_ro_t
0000000100017268  __ZL20fixStringForCoreDataP11objc_object
0000000100016dd5  __ZL20transcribePropertiesP10objc_classP15glue_class_ro_t
0000000100015ffa  __ZL21__arclite_objc_retainP11objc_object
0000000100015e63  __ZL21__arclite_object_copyP11objc_objectm
0000000100016016  __ZL22__arclite_objc_releaseP11objc_object
0000000100016104  __ZL22add_image_hook_swiftV1PK11mach_headerl
0000000100016ee7  __ZL22copySwiftV1MangledNamePKcb
0000000100016c77  __ZL23__arclite_class_getNameP10objc_class
0000000100016acb  __ZL23__arclite_objc_getClassPKc
0000000100015d37  __ZL24__arclite_object_setIvarP11objc_objectP9objc_ivarS0_
0000000100016028  __ZL26__arclite_objc_autoreleaseP11objc_object
0000000100016c1f  __ZL26__arclite_objc_getProtocolPKc
0000000100016bca  __ZL26__arclite_objc_lookUpClassPKc
000000010001600c  __ZL26__arclite_objc_retainBlockP11objc_object
00000001000160b4  __ZL26__arclite_objc_storeStrongPP11objc_objectS0_
0000000100016c8c  __ZL26__arclite_protocol_getNameP8Protocol
0000000100016b20  __ZL27__arclite_objc_getMetaClassPKc
00000001000163de  __ZL28__arclite_NSKKMS_indexForKeyP11objc_objectP13objc_selectorS0_
0000000100016668  __ZL28__arclite_objc_readClassPairP10objc_classPK15objc_image_info
0000000100016430  __ZL29__arclite_NSKKsD_objectForKeyP11objc_objectP13objc_selectorS0_
0000000100016329  __ZL30__arclite_NSManagedObject_initP11objc_objectP13objc_selector
0000000100015752  __ZL30add_image_hook_autoreleasepoolPK11mach_headerl
0000000100017232  __ZL30arclite_uninitialized_functionv
0000000100016b75  __ZL31__arclite_objc_getRequiredClassPKc
00000001000169d8  __ZL32__arclite_objc_allocateClassPairP10objc_classPKcm
000000010001603a  __ZL32__arclite_objc_retainAutoreleaseP11objc_object
0000000100016a77  __ZL32__arclite_object_getIndexedIvarsP11objc_object
00000001000164d6  __ZL33__arclite_NSKKsD_setObject_forKeyP11objc_objectP13objc_selectorS0_S0_
00000001000157f6  __ZL33__arclite_objc_autoreleasePoolPopPv
00000001000157dd  __ZL34__arclite_objc_autoreleasePoolPushv
0000000100016482  __ZL35__arclite_NSKKsD_removeObjectForKeyP11objc_objectP13objc_selectorS0_
000000010001634f  __ZL36__arclite_NSManagedObject_allocBatchP11objc_objectP13objc_selectorPS0_S0_j
0000000100015cde  __ZL36__arclite_object_setInstanceVariableP11objc_objectPKcPv
000000010001638c  __ZL37__arclite_NSKKMS_fastIndexForKnownKeyP11objc_objectP13objc_selectorS0_
0000000100016065  __ZL37__arclite_objc_autoreleaseReturnValueP11objc_object
0000000100016ca4  __ZL37__arclite_objc_copyClassNamesForImagePKcPj
000000010001653f  __ZL41__arclite_NSKKsD_addEntriesFromDictionaryP11objc_objectP13objc_selectorP12NSDictionary
000000010001633c  __ZL41__arclite_NSManagedObject_allocWithEntityP11objc_objectP13objc_selectorS0_
0000000100015a90  __ZL42__arclite_NSArray_objectAtIndexedSubscriptP7NSArrayP13objc_selectorm
00000001000162f0  __ZL42__arclite_NSUndoManagerProxy_isKindOfClassP11objc_objectP13objc_selectorP10objc_class
0000000100016077  __ZL43__arclite_objc_retainAutoreleaseReturnValueP11objc_object
00000001000160a2  __ZL44__arclite_objc_retainAutoreleasedReturnValueP11objc_object
0000000100015b04  __ZL46__arclite_NSDictionary_objectForKeyedSubscriptP12NSDictionaryP13objc_selectorP11objc_object
0000000100015b16  __ZL47__arclite_NSOrderedSet_objectAtIndexedSubscriptP12NSOrderedSetP13objc_selectorm
0000000100015aa2  __ZL53__arclite_NSMutableArray_setObject_atIndexedSubscriptP14NSMutableArrayP13objc_selectorP11objc_objectm
0000000100015b3a  __ZL58__arclite_NSMutableDictionary__setObject_forKeyedSubscriptP19NSMutableDictionaryP13objc_selectorP11objc_objectS4_
0000000100015b28  __ZL58__arclite_NSMutableOrderedSet_setObject_atIndexedSubscriptP19NSMutableOrderedSetP13objc_selectorP11objc_objectm
00000001000044b2  __ZN10CNTDCMSDll10InitNTDCMSEP8NTDCOLOR
0000000100003fca  __ZN10CNTDCMSDll11StartFilterEi
0000000100004498  __ZN10CNTDCMSDll11StartNTDCMSEP8NTDCOLOR
00000001000044cc  __ZN10CNTDCMSDll12CreateNTDCMSEv
0000000100003dba  __ZN10CNTDCMSDll13GetNTDCMSDataEPhi
000000010000403a  __ZN10CNTDCMSDll14CreateRGBCurveEiPiS0_S0_S0_S0_Ph
0000000100004562  __ZN10CNTDCMSDll14StartAdjustJobEP9ADJUSTSTR
0000000100003fe4  __ZN10CNTDCMSDll14StartFilterJobEi
0000000100004a8c  __ZN10CNTDCMSDll16ImageColorAdjustEPhP15ADJUSTPARAMETER
00000001000040a8  __ZN10CNTDCMSDll16InitDllInterfaceEv
0000000100004548  __ZN10CNTDCMSDll16StartColorAdjustEP9ADJUSTSTR
0000000100004080  __ZN10CNTDCMSDll19StartAdjustCurveJobEiPhP9ADJUSTSTR
0000000100004586  __ZN10CNTDCMSDll21ImageColorAdjustStartEP15ADJUSTPARAMETERfi
00000001000049ee  __ZN10CNTDCMSDll23ImageColorAdjustProcessEPhi
0000000100004bb0  __ZN10CNTDCMSDll26ImageColorAdjustForPreviewEPhS0_P15ADJUSTPARAMETERf
0000000100004474  __ZN10CNTDCMSDll6NTDCMSEPhS0_ii
00000001000044f0  __ZN10CNTDCMSDll9EndNTDCMSEv
0000000100003ee2  __ZN10CNTDCMSDllC1Ev
0000000100003e96  __ZN10CNTDCMSDllC2Ev
0000000100003f9a  __ZN10CNTDCMSDllD0Ev
0000000100003f90  __ZN10CNTDCMSDllD1Ev
0000000100003f2e  __ZN10CNTDCMSDllD2Ev
000000010001194e  __ZN10CUsbDevMgr11DeviceAddedEj
0000000100011a52  __ZN10CUsbDevMgr13DeviceRemovedEj
00000001000118cc  __ZN10CUsbDevMgr15EmptyDeviceListEv
0000000100011ba2  __ZN10CUsbDevMgr26ReadPushButtonByLocationIDEj
000000010001186c  __ZN10CUsbDevMgrC1Ev
000000010001184c  __ZN10CUsbDevMgrC2Ev
0000000100011944  __ZN10CUsbDevMgrD1Ev
000000010001188c  __ZN10CUsbDevMgrD2Ev
000000010001082e  __ZN10CUsbDevice10DeviceOpenEj
0000000100010a18  __ZN10CUsbDevice11DeviceCloseEPP17IOUSBDeviceStruct
0000000100010b3a  __ZN10CUsbDevice13InterfaceOpenEj
0000000100010cd6  __ZN10CUsbDevice14InterfaceCloseEPP20IOUSBInterfaceStruct
0000000100010a46  __ZN10CUsbDevice14QueryInterfaceEPP17IOUSBDeviceStructRjh
0000000100011100  __ZN10CUsbDevice14ReadPushButtonEPhjPFvPviS1_ES1_
00000001000111f0  __ZN10CUsbDevice18ClearEndpointStallEv
000000010001119c  __ZN10CUsbDevice18SyncReadPushButtonEPhj
0000000100010e04  __ZN10CUsbDevice4OpenERjPb
00000001000107a8  __ZN10CUsbDevice5CloseEv
00000001000110f2  __ZN10CUsbDevice6IsOpenEv
0000000100010d04  __ZN10CUsbDevice9QueryPipeEPP20IOUSBInterfaceStructhh
000000010001073e  __ZN10CUsbDeviceC1Ev
0000000100010718  __ZN10CUsbDeviceC2Ev
00000001000107fe  __ZN10CUsbDeviceD0Ev
00000001000107f4  __ZN10CUsbDeviceD1Ev
0000000100010764  __ZN10CUsbDeviceD2Ev
0000000100002826  __ZN12CLLDOperator11DevMon_OpenEbPcS0_jb
000000010000269e  __ZN12CLLDOperator11ShowMessageEi
0000000100002aea  __ZN12CLLDOperator12DevMon_CloseEv
000000010000214e  __ZN12CLLDOperator13InitInterfaceEv
000000010000329e  __ZN12CLLDOperator15DevMon_ReadDataEPhjPj
0000000100003044  __ZN12CLLDOperator15DevMon_StopScanEb
0000000100002060  __ZN12CLLDOperator15UnInitInterfaceEv
00000001000030c2  __ZN12CLLDOperator16DevMon_StartScanEb
0000000100002be6  __ZN12CLLDOperator18DevMon_CheckStatusEi
0000000100002562  __ZN12CLLDOperator20DevMon_FindScannerExEbPcjb
000000010000377c  __ZN12CLLDOperator20DevMon_ReadDataScaleEPhjPj
0000000100003ace  __ZN12CLLDOperator21DevMon_ReadData600DPIEPhjPj
0000000100002b5c  __ZN12CLLDOperator23DevMon_GetScannerStatusEbb
0000000100002cf2  __ZN12CLLDOperator23DevMon_SetScanParameterEP14_ScanParameter
0000000100003b5c  __ZN12CLLDOperator24DevMon_FindNetworkDeviceEPcS0_PFbS0_S0_PvES1_bS0_
0000000100002b50  __ZN12CLLDOperator26DevMon_GetScannerErrorCodeEv
000000010000393e  __ZN12CLLDOperator27DevMon_ReadDataScalePreviewEPhS0_jPj
0000000100001f1c  __ZN12CLLDOperatorC1Ev
0000000100001e50  __ZN12CLLDOperatorC2Ev
0000000100002030  __ZN12CLLDOperatorD0Ev
0000000100002026  __ZN12CLLDOperatorD1Ev
0000000100001fe8  __ZN12CLLDOperatorD2Ev
0000000100012bba  __ZN13PushScanEvent11GetFilePathEv
0000000100012aec  __ZN13PushScanEvent12GetEventDataEjPh
0000000100012f8c  __ZN13PushScanEvent12SavePDFImageEP9CGContextPK6CGRectP16NSBitmapImageRep
0000000100013926  __ZN13PushScanEvent14GetBitmapImageEv
00000001000137fa  __ZN13PushScanEvent16ColorAdjustStartEi
0000000100012f54  __ZN13PushScanEvent16SavePDFImageInitEPK6CGRect
00000001000135ca  __ZN13PushScanEvent16SetScanParameterEv
0000000100013340  __ZN13PushScanEvent19SavePDFImageReleaseEP9CGContext
000000010001341c  __ZN13PushScanEvent22SaveMultiPageTiffImageEP16NSBitmapImageRep
0000000100013524  __ZN13PushScanEvent9OpenImageEv
0000000100012ada  __ZN13PushScanEventC1Ev
0000000100012ad4  __ZN13PushScanEventC2Ev
0000000100012ae6  __ZN13PushScanEventD1Ev
0000000100012ae0  __ZN13PushScanEventD2Ev
000000010000f73c  __ZN6CNetIO11parseForOIDEPhiS0_i
000000010000f084  __ZN6CNetIO11parseLengthEPhPi
00000001000101e0  __ZN6CNetIO12NetSnmpGetV4EPKcPcS2_S2_i
0000000100010554  __ZN6CNetIO12NetSnmpGetV6EPKcPcS2_S2_i
000000010000f8ae  __ZN6CNetIO13FindSnmpAgentEPKcS1_S1_PFbPcS2_PvES3_b
000000010000fbec  __ZN6CNetIO15FindSnmpAgentV6EPKcS1_S1_PFbPcS2_PvES3_b
000000010000f842  __ZN6CNetIO15parseForRecvBufEPhiPc
000000010000f0d4  __ZN6CNetIO16parseGetResponseEPhiPiPcS0_S0_S0_PFbS0_ihS0_iE
0000000100010382  __ZN6CNetIO18BuildGetRequestForEiPcS0_Ph
000000010000f528  __ZN6CNetIO9oidEncodeEPKcPh
000000010000f072  __ZN6CNetIOC1Ev
000000010000f06c  __ZN6CNetIOC2Ev
000000010000f07e  __ZN6CNetIOD1Ev
000000010000f078  __ZN6CNetIOD2Ev
0000000100011da0  __ZNSt8_Rb_treeIjSt4pairIKjP11_ThreadInfoESt10_Select1stIS4_ESt4lessIjESaIS4_EE15_M_insert_equalERKS4_
0000000100011d60  __ZNSt8_Rb_treeIjSt4pairIKjP11_ThreadInfoESt10_Select1stIS4_ESt4lessIjESaIS4_EE8_M_eraseEPSt13_Rb_tree_nodeIS4_E
0000000100011dde  __ZNSt8_Rb_treeIjSt4pairIKjP11_ThreadInfoESt10_Select1stIS4_ESt4lessIjESaIS4_EE9_M_insertEPSt18_Rb_tree_node_baseSC_RKS4_
0000000100003c20  ___clang_call_terminate
0000000100000000  __mh_execute_header
000000010000c2e1  _dpGetBytes
000000010000c329  _dpReleaseProvider
000000010000c317  _dpRewind
000000010000c2ff  _dpSkipBytes
0000000100006671  _lockfile
000000010000669c  _main
0000000100008380  _virtualButtonCallback
0000000100001340  start
```

## Appendix B — SWLLD transport library: every defined code symbol

```text
00000000000015a0  _CancelScan
00000000000015c5  _CheckScannerReady
0000000000001493  _FindScannerByLocation
00000000000014ab  _FindScannerByLocation_pull
00000000000014c0  _FindScannerEx
00000000000014db  _FindScannerEx_Scopeid
00000000000015d9  _FindSnmpAgent
00000000000015f4  _FindSnmpAgentCOMM
0000000000001526  _GetADFMode
000000000000154e  _GetScanParameter
00000000000015b1  _GetScannerStatus
00000000000014f3  _InitializeDriver
0000000000001504  _InitializeScanner
0000000000001573  _ReadScan
000000000000153a  _SetScanParameter
0000000000001562  _StartScan
000000000000158f  _StopScan
0000000000001515  _TerminateDriver
0000000000001a59  __GLOBAL__sub_I_SWLLD.cpp
00000000000078ea  __Z10SendNotifyll
0000000000000f70  __Z11DecodeValuePhiRiRhS0_PS_
0000000000003872  __Z11tcp_connectPKcS0_i
0000000000003242  __Z13GetLocationIDj
00000000000071ba  __Z14SWLLD_WriteLogPcS_
0000000000003d20  __Z15GetAccessTockenPc
00000000000022e9  __Z16CreateScannerCmdhPP11CScannerCmd
0000000000007776  __Z16NotifyReadThreadPv
0000000000001012  __Z16ParseGetResponsePhiPS_R8_RspTypeRi
00000000000075b1  __Z16WriteBufferToLogPciS_
000000000000250c  __Z17ReleaseScannerCmdP11CScannerCmd
00000000000073b1  __Z17WriteRequestToLogP11CScannerCmd
0000000000007c18  __Z19PostUsbAccessNotifylj
0000000000003e34  __Z19ReleaseAccessTockeni
0000000000007205  __Z19SWLLD_MainThreadLogPKcz
00000000000072db  __Z19SWLLD_ScanThreadLogPKcz
00000000000042a7  __Z20GetPreferencesFolderPc
0000000000007b2e  __Z20NotificationCallbackP22__CFNotificationCenterPvPK10__CFStringPKvPK14__CFDictionary
00000000000025dc  __Z20StatusRspToErrorCodeP10CStatusRsp
0000000000007afc  __Z21NotifyOberverRegisterPFvljE
0000000000007bef  __Z22NotifyOberverUnegisterv
000000000000347b  __Z23DeviceStatusToErrorCode10_DevStatus
00000000000033ca  __Z23FindUsbDeviceByLocationj
0000000000007a0d  __Z25TerminateNotifyReadThreadv
00000000000039da  __Z6SignaliPFviE
00000000000012bb  __Z9oidEncodePcPPh
0000000000003754  __Z9sock_ntopPK8sockaddrj
0000000000003bdd  __ZL10read_alarmi
0000000000003a20  __ZN10CNetDevice16ReadDataToBufferEPhPj
00000000000035d6  __ZN10CNetDevice17WaitForConnectionEP15__CFWriteStream
0000000000003be4  __ZN10CNetDevice19WriteDataWithBufferEPhj
0000000000003cc2  __ZN10CNetDevice21ReadInterruptToBufferEPhPj
0000000000003cce  __ZN10CNetDevice24WriteInterruptWithBufferEPhj
000000000000360a  __ZN10CNetDevice4OpenE9_DEVICEID
0000000000003978  __ZN10CNetDevice5CloseEv
000000000000363e  __ZN10CNetDevice6OpenExEPcii
0000000000003cda  __ZN10CNetDevice7GetTypeEv
00000000000034d8  __ZN10CNetDeviceC1Ev
00000000000034a0  __ZN10CNetDeviceC2Ev
00000000000035a6  __ZN10CNetDeviceD0Ev
000000000000359c  __ZN10CNetDeviceD1Ev
0000000000003510  __ZN10CNetDeviceD2Ev
00000000000021a8  __ZN10CStatusRsp6DecodeEPci
00000000000021a0  __ZN10CStatusRsp6EncodeEPci
0000000000002194  __ZN10CStatusRsp9GetLengthEv
000000000000216c  __ZN10CStatusRspC1Ev
0000000000002150  __ZN10CStatusRspC2Ev
000000000000218e  __ZN10CStatusRspD1Ev
0000000000002188  __ZN10CStatusRspD2Ev
0000000000006ad0  __ZN10CUsbDevice13DealWithPipesEPP23IOUSBInterfaceStruct182h
000000000000715c  __ZN10CUsbDevice13GetLocationIDEv
000000000000712e  __ZN10CUsbDevice16AbortInterruptRWEv
000000000000668e  __ZN10CUsbDevice16GetUsbHardwareIDEjRtS0_Rh
0000000000006db0  __ZN10CUsbDevice16ReadDataToBufferEPhPj
0000000000006c52  __ZN10CUsbDevice18ClearEndpointStallEh
000000000000685c  __ZN10CUsbDevice18OpenByInterfaceRefEj
0000000000006faa  __ZN10CUsbDevice19WriteDataWithBufferEPhj
0000000000007084  __ZN10CUsbDevice21ReadInterruptToBufferEPhPj
0000000000006464  __ZN10CUsbDevice23CreateInterfaceIteratorEjPj
0000000000007090  __ZN10CUsbDevice24WriteInterruptWithBufferEPhj
000000000000709c  __ZN10CUsbDevice26ReadInterruptToBufferAsyncEPhjPFvPviS1_ES1_
00000000000063b6  __ZN10CUsbDevice4OpenE9_DEVICEID
0000000000006cfa  __ZN10CUsbDevice5CloseEv
0000000000007196  __ZN10CUsbDevice7GetTypeEv
00000000000062a2  __ZN10CUsbDeviceC1Ev
0000000000006250  __ZN10CUsbDeviceC2Ev
0000000000006386  __ZN10CUsbDeviceD0Ev
000000000000637c  __ZN10CUsbDeviceD1Ev
00000000000062f4  __ZN10CUsbDeviceD2Ev
0000000000002620  __ZN11CScannerCmd13GetDataBufferEv
0000000000002610  __ZN11CScannerCmd13GetDataLengthEv
0000000000002618  __ZN11CScannerCmd16CreateDataBufferEv
0000000000001b04  __ZN11CScannerCmd9GetLengthEv
0000000000001a8c  __ZN11CScannerCmdC2Ev
0000000000001aaa  __ZN11CScannerCmdD1Ev
0000000000001aa4  __ZN11CScannerCmdD2Ev
0000000000001b70  __ZN11CSimpCmdReq6DecodeEPci
0000000000001b10  __ZN11CSimpCmdReq6EncodeEPci
0000000000001af8  __ZN11CSimpCmdReq9GetLengthEv
0000000000001ace  __ZN11CSimpCmdReqC1Ev
0000000000001ab0  __ZN11CSimpCmdReqC2Ev
0000000000001af2  __ZN11CSimpCmdReqD1Ev
0000000000001aec  __ZN11CSimpCmdReqD2Ev
000000000000269c  __ZN12CScanDataRsp13GetDataBufferEv
0000000000002632  __ZN12CScanDataRsp13GetDataLengthEv
000000000000263c  __ZN12CScanDataRsp16CreateDataBufferEv
00000000000022a2  __ZN12CScanDataRsp6DecodeEPci
000000000000229a  __ZN12CScanDataRsp6EncodeEPci
000000000000228e  __ZN12CScanDataRsp9GetLengthEv
0000000000002212  __ZN12CScanDataRspC1Ev
00000000000021f6  __ZN12CScanDataRspC2Ev
000000000000225e  __ZN12CScanDataRspD1Ev
000000000000222e  __ZN12CScanDataRspD2Ev
00000000000020a2  __ZN13CAbortScanReq12SetAbortTypeEh
000000000000209a  __ZN13CAbortScanReq6DecodeEPci
0000000000002050  __ZN13CAbortScanReq6EncodeEPci
0000000000002044  __ZN13CAbortScanReq9GetLengthEv
0000000000002020  __ZN13CAbortScanReqC1Ev
0000000000002008  __ZN13CAbortScanReqC2Ev
000000000000203e  __ZN13CAbortScanReqD1Ev
0000000000002038  __ZN13CAbortScanReqD2Ev
0000000000002fdc  __ZN14CEnumUsbDevice10CreateEnumEii
00000000000031bc  __ZN14CEnumUsbDevice4NextEjPvPj
000000000000313e  __ZN14CEnumUsbDevice4SkipEj
0000000000003124  __ZN14CEnumUsbDevice5ResetEv
0000000000002f7c  __ZN14CEnumUsbDeviceC1Ev
0000000000002f70  __ZN14CEnumUsbDeviceC2Ev
0000000000002fb2  __ZN14CEnumUsbDeviceD1Ev
0000000000002f88  __ZN14CEnumUsbDeviceD2Ev
0000000000002628  __ZN15CScanVersionRsp13GetDataLengthEv
0000000000002104  __ZN15CScanVersionRsp6DecodeEPci
00000000000020fc  __ZN15CScanVersionRsp6EncodeEPci
00000000000020f0  __ZN15CScanVersionRsp9GetLengthEv
00000000000020c8  __ZN15CScanVersionRspC1Ev
00000000000020ac  __ZN15CScanVersionRspC2Ev
00000000000020ea  __ZN15CScanVersionRspD1Ev
00000000000020e4  __ZN15CScanVersionRspD2Ev
0000000000001ff0  __ZN15CSetScanInfoReq11SetScanInfoE11tagScanInfo
0000000000001fe8  __ZN15CSetScanInfoReq6DecodeEPci
0000000000001e2c  __ZN15CSetScanInfoReq6EncodeEPci
0000000000001e20  __ZN15CSetScanInfoReq9GetLengthEv
0000000000001db4  __ZN15CSetScanInfoReqC1E11tagScanInfo
0000000000001d36  __ZN15CSetScanInfoReqC1Ev
0000000000001d54  __ZN15CSetScanInfoReqC2E11tagScanInfo
0000000000001d18  __ZN15CSetScanInfoReqC2Ev
0000000000001e1a  __ZN15CSetScanInfoReqD1Ev
0000000000001e14  __ZN15CSetScanInfoReqD2Ev
0000000000001cb4  __ZN17CDownloadGammaReq13SetGammaTableEPvi
0000000000001ca8  __ZN17CDownloadGammaReq18SetGammaTableUsageEh
0000000000001ca0  __ZN17CDownloadGammaReq6DecodeEPci
0000000000001c26  __ZN17CDownloadGammaReq6EncodeEPci
0000000000001c18  __ZN17CDownloadGammaReq9GetLengthEv
0000000000001b98  __ZN17CDownloadGammaReqC1Ev
0000000000001b78  __ZN17CDownloadGammaReqC2Ev
0000000000001be8  __ZN17CDownloadGammaReqD1Ev
0000000000001bb8  __ZN17CDownloadGammaReqD2Ev
0000000000006ee2  __ZN7CDevice10StartTimerEi
0000000000006e9e  __ZN7CDevice15AsyncRWCallbackEPviS0_
00000000000071a6  __ZN7CDevice15TimeOutCallBackEP16__CFRunLoopTimerPv
0000000000006f78  __ZN7CDevice15WaitOnConditionEv
0000000000003cf2  __ZN7CDevice9StopTimerERP16__CFRunLoopTimer
0000000000003cec  __ZN7CDeviceD0Ev
0000000000003ce6  __ZN7CDeviceD1Ev
0000000000005cf2  __ZN7CSocket4OpenEiii
00000000000060b2  __ZN7CSocket4ReadEPvmPm
0000000000005c88  __ZN7CSocket5CloseEv
0000000000005e1a  __ZN7CSocket5ValidEv
000000000000617a  __ZN7CSocket5WriteEPKvmPm
0000000000005c46  __ZN7CSocket6CancelEv
0000000000005e54  __ZN7CSocket6SelectE16SOCKETSELECTMODEPb
0000000000005fe6  __ZN7CSocket7ConnectEPK8sockaddri
0000000000005c12  __ZN7CSocketC1Ev
0000000000005bfa  __ZN7CSocketC2Ev
0000000000005cd6  __ZN7CSocketD1Ev
0000000000005c2a  __ZN7CSocketD2Ev
000000000000505e  __ZN8CScanner10CancelScanEv
00000000000047d6  __ZN8CScanner10GetADFModeEP13_ADFParameter
000000000000495c  __ZN8CScanner11LockScannerEv
000000000000563a  __ZN8CScanner11SendRequestEP11CScannerCmd
0000000000005718  __ZN8CScanner11SetScanInfoEv
00000000000043b2  __ZN8CScanner13FindScannerExEbPvi
0000000000003fd0  __ZN8CScanner13UnLockScannerEv
0000000000005b78  __ZN8CScanner14GetScanVersionERt
00000000000057f6  __ZN8CScanner14ReceiveRespondEPP11CScannerCmd
00000000000047ce  __ZN8CScanner14SetSecondGammaEPthj
0000000000004a4c  __ZN8CScanner15GetDeviceStatusER10_DevStatusR10_ADFStatus
0000000000004314  __ZN8CScanner15TerminateDriverEv
0000000000004efa  __ZN8CScanner16CondInitFunctionEv
0000000000004d96  __ZN8CScanner16GetScanParameterEP14_ScanParameter
00000000000050f8  __ZN8CScanner16GetScannerStatusEPh
000000000000478e  __ZN8CScanner16InitializeDriverEv
0000000000004ae8  __ZN8CScanner16SetScanParameterEP14_ScanParameter
000000000000517a  __ZN8CScanner17CheckScannerReadyEPh
00000000000047ae  __ZN8CScanner17InitializeScannerEv
00000000000059fc  __ZN8CScanner17SendSimpleRequestEh
0000000000004f28  __ZN8CScanner18ReadScanDataThreadEPv
0000000000005bd0  __ZN8CScanner19CondDestroyFunctionEv
0000000000004090  __ZN8CScanner21FindScannerByLocationEjb
00000000000056e0  __ZN8CScanner23WaitOnConditionFunctionEv
0000000000004ec6  __ZN8CScanner26SignalThreadUsingConditionEv
00000000000052ac  __ZN8CScanner4ScanEv
0000000000004f4a  __ZN8CScanner8ReadScanEPhS0_jPj
0000000000005006  __ZN8CScanner8StopScanEv
0000000000005a8a  __ZN8CScanner9AbortScanEv
0000000000004df6  __ZN8CScanner9StartScanEv
0000000000003efc  __ZN8CScannerC1Ev
0000000000003e70  __ZN8CScannerC2Ev
0000000000004086  __ZN8CScannerD1Ev
0000000000003f7a  __ZN8CScannerD2Ev
0000000000002874  __ZN9CDataPool10ReadPacketEPcjPj
0000000000002862  __ZN9CDataPool11GetPageSizeEv
000000000000284a  __ZN9CDataPool11SetPageSizeEjj
0000000000002bc2  __ZN9CDataPool11WritePacketEPcjPj
000000000000276a  __ZN9CDataPool13ClearDataPoolEv
000000000000286a  __ZN9CDataPool13GetPacketSizeEv
00000000000029e4  __ZN9CDataPool14GetMaxPageSizeEv
0000000000002a0e  __ZN9CDataPool15CreateNewReaderEv
0000000000002cec  __ZN9CDataPool15CreateNewWriterEv
00000000000026a6  __ZN9CDataPool15GetAccessTockenEv
0000000000002ad4  __ZN9CDataPool18CloseCurrentReaderEv
00000000000026ba  __ZN9CDataPool19ReleaseAccessTockenEv
000000000000270e  __ZN9CDataPoolC1Ev
00000000000026c8  __ZN9CDataPoolC2Ev
0000000000002840  __ZN9CDataPoolD1Ev
0000000000002718  __ZN9CDataPoolD2Ev
0000000000002f40  __ZNSt12length_errorC1EPKc
0000000000002de4  __ZNSt3__16vectorIPK10__CFStringNS_9allocatorIS3_EEE21__push_back_slow_pathIKS3_EEvRT_
0000000000002ef8  __ZNSt3__1L20__throw_length_errorEPKc
0000000000003470  ___clang_call_terminate
```

## Appendix C — dltsm1zcl color library: every defined code symbol

```text
000000000002f0e1  _ApplyRGBProfile
000000000002fc25  _AutoCrop
00000000000060be  _ChannelNumber
00000000000051a4  _CheckAdjustInput
000000000000561a  _CheckAdjustOutput
0000000000001ed0  _CheckCisInfo
000000000003c86f  _CheckColorRemove
000000000001ff30  _CheckFilter
000000000002c366  _ColorAdjustment
000000000002c0b2  _ColorAdjustmentN
000000000002c693  _ColorAdjustmentScan
000000000002c90d  _ColorAdjustmentScan48
000000000002c3c8  _ColorAdjustmentStyle
000000000003b55c  _ColorRemoveRange
0000000000028c32  _CreateLogFile
00000000000293b9  _CreateNTDCMS
000000000002ad6e  _CreateNTDCMS_A
00000000000058f8  _CreateRGBCurve
0000000000005cd8  _CreateRGBCurve16
0000000000028d2e  _CreateTRCLogFile
0000000000031a65  _Draw_CropArea
0000000000031f5d  _Draw_CropLine
000000000000580e  _EndAdjustInOut
000000000000414f  _EndCisInfo
00000000000084b4  _EndColorConvert
000000000003da85  _EndColorRemove
000000000001b3ad  _EndDscrnScale
0000000000022932  _EndFilter
0000000000023cf7  _EndHalftone
000000000002473f  _EndLineAlloc
0000000000024db9  _EndLineOutput
000000000002a303  _EndNTDCMS
000000000002b14f  _EndNTDCMS_IN
000000000002b23e  _EndNTDCMS_OUT
000000000002ea01  _EndPixelToLine
000000000002f10b  _EndRGBProfile
0000000000034eb6  _EndScaleOutput
000000000000ee18  _FaxLAB2sRGB
00000000000310d3  _Film_Crop
00000000000215a3  _Filter24Adj3x3
0000000000021381  _Filter24Adj3x3Y
0000000000020c97  _Filter24Adj5x5
00000000000209ae  _Filter24Adj5x5Y
000000000001e833  _Filter24Convolute
0000000000020f6e  _Filter24DupAdj3x3
0000000000020523  _Filter24DupAdj5x5
000000000001f9ba  _Filter24Founder
000000000001f72e  _Filter24Jade
000000000001ecd0  _Filter24Standard
000000000001efe0  _Filter24Std1Layer
000000000001f317  _Filter24StdClamp
0000000000021b05  _Filter48Founder
00000000000217dc  _Filter48Jade
000000000002224c  _Filter48Standard
0000000000021e15  _Filter48StdClamp
000000000003b4b5  _GetTablePathName
000000000002cb79  _GrayAdjustmentScan
000000000002cbd0  _GrayAdjustmentScan16
000000000002c637  _GrayAdjustmentStyle
000000000002f051  _IccProfileSetting
000000000003ad5f  _IccTranslate
0000000000028f72  _InitNTDCMS
000000000002ad2d  _InitNTDCMS_A
000000000003a2ba  _InitialICMForm
000000000003b531  _IsCorrectICCProfile
000000000000e7e9  _LAB2sRGB
0000000000024857  _LineAllocFunction
000000000003a503  _LutTableInfo
000000000002cc39  _MatrixGammaSetting
0000000000029dbf  _NTDCMS
000000000002aee9  _NTDCMS_IN
000000000002affd  _NTDCMS_OUT
000000000000f8bd  _RGB2CMYK
000000000000f25b  _RGB2YIQ
000000000000f305  _RGB2YIQ_E
000000000000f398  _RGB2YUV
000000000000f6d3  _RGB2YUVFloat
0000000000030e62  _RGB_Crop
000000000003ace5  _ReleaseICMForm
0000000000004300  _StartAdjustCurveJob
00000000000042d6  _StartAdjustJob
00000000000015f5  _StartCisInfoJob
000000000000429e  _StartColorAdjust
0000000000006368  _StartColorConvert
000000000003c7ac  _StartColorRemoveJob
0000000000015bbc  _StartDscrnScale
000000000001fdf1  _StartFilter
000000000001fc37  _StartFilterArray
000000000001e3f1  _StartFilterJob
000000000001fcd0  _StartFilterQuick
000000000001e394  _StartFilterSetting
000000000001fda7  _StartFilterThermal
0000000000023832  _StartHalftone
0000000000023e2c  _StartLineAlloc
0000000000024a17  _StartLineOutput
00000000000251ae  _StartLineOutput_A
0000000000028f4c  _StartNTDCMS
000000000002d5b0  _StartPixelToLine
000000000002ed9b  _StartRGBProfile
0000000000032440  _StartScaleOutput
00000000000055cd  _StartThermalAdjust
0000000000003f62  _UpdataCisInfoStatus
000000000003d892  _UpdataColorRemoveStatus
000000000001aedb  _UpdataDscrnScaleStatus
0000000000022745  _UpdataFilterStatus
0000000000034958  _UpdataScaleOutputStatus
00000000000060ec  _UpdateMatrixConvert
00000000000062eb  _UpdatePerryTonerSave
0000000000035fd1  _UpdateScreenTRC
0000000000035fe3  _UpdateScreenThread
000000000003558c  _UpdateScreenTonerTRC
0000000000029534  _VerifySettingFile
00000000000302ac  _WeightMinWithinGroup
00000000000248a1  _WhiteAllocFunction
000000000002a98a  _WriteIntLogFile
000000000002aa4c  _WriteIntLogFile4
000000000002ab37  _WriteIntLogFile8
0000000000028e66  _WriteStrLogFile
000000000002a8cf  _WriteTrcLogFile
000000000002ac49  _WriteTrcLogFile4
000000000000f442  _YIQ2RGB
000000000000f4ee  _YIQ2RGB_E
000000000000f5a0  _YUV2RGB
000000000000f7dc  _YUV2RGBFloat
0000000000004298  __Z10AdjustSkipPhS_iPiS0_S0_
000000000002e4ce  __Z10Buffer2Keyi
0000000000009bc3  __Z10DEFLab2RGBi
0000000000008b9b  __Z10DEFRGB2Keyi
0000000000009af3  __Z10DEFRGB2Labi
000000000000a26c  __Z10DEFRGB2RGBi
0000000000009550  __Z10ICMLab2RGBi
000000000002f1ab  __Z10ICMProfilePhiPiS0_S_Pv
0000000000009406  __Z10ICMRGB2Labi
00000000000090ac  __Z10ICMRGB2RGBi
0000000000008574  __Z10LUTSPC2PSCi
00000000000088f6  __Z10LUTSPC2SPCi
000000000000cb40  __Z10SPCRGB2Keyi
000000000000bf3b  __Z10SPCRGB2RGBi
000000000000cce2  __Z10SPCRGB2YUVi
000000000000cdcd  __Z10SPCYUV2RGBi
0000000000039672  __Z10ScreenBit1i
0000000000039e1a  __Z10ScreenBit2i
0000000000037ae4  __Z10ScreenBit8i
000000000003793c  __Z10ScreenBitNi
000000000003812b  __Z10ScreenCMYKi
0000000000026e88  __Z10deletePROFP11LTDCMS_PROF
000000000000553c  __Z11AdjustGammai
0000000000030507  __Z11BinaryImagePhiii5CRecti
0000000000024c11  __Z11BitToDevicei
000000000000f68e  __Z11CMYK2Bufferi
000000000002a133  __Z11CloseNTDCMSii
000000000002e48d  __Z11Color2Colori
0000000000008c7f  __Z11DEFGray2Keyi
000000000000a67c  __Z11DEFGray2RGBi
000000000000af93  __Z11DEFRGB2CMYKi
000000000000a81f  __Z11DEFRGB2Grayi
0000000000028f28  __Z11Dll_Releasev
0000000000009683  __Z11ICMCMYK2Labi
000000000000927d  __Z11ICMGray2RGBi
00000000000097da  __Z11ICMLab2CMYKi
000000000000dc85  __Z11ICMMono2RGBi
00000000000099dc  __Z11ICMRGB2CMYKi
0000000000009339  __Z11ICMRGB2Grayi
0000000000008a79  __Z11LUTGray2RGBi
0000000000008d81  __Z11LUTRGB2CMYKi
0000000000008b04  __Z11LUTRGB2Grayi
00000000000086c2  __Z11LUTRGB2Monoi
0000000000032191  __Z11ObjectPointiiiPhii
000000000001587d  __Z11OrderDitheri
000000000002f5d9  __Z11RETLastLoopi
000000000002d2bd  __Z11RawGammaRGBPhiPiS0_S_Pv
000000000000cc3a  __Z11SPCGray2Keyi
000000000000c963  __Z11SPCGray2RGBi
000000000000cf51  __Z11SPCRGB2CMYKi
000000000000ca99  __Z11SPCRGB2Grayi
000000000000b510  __Z11SPCRGB2Monoi
000000000002ed95  __Z11SkipProfilePhiPiS0_S_Pv
00000000000153be  __Z11StartDitheri
000000000003604e  __Z11StartScreeni
000000000003b280  __Z11TriRGB2RGB8PvPhS0_i
0000000000033703  __Z11UpScaleXInti
0000000000005431  __Z12AdjustTemperi
0000000000024c7a  __Z12BitToMonitori
000000000002e533  __Z12Buffer2CMYcmi
000000000002e9b1  __Z12Buffer2Colori
0000000000024d4c  __Z12ByteToDevicei
000000000003a280  __Z12CloseProfileP11LTDCMS_PROFS0_Pc
000000000000a8a7  __Z12DEFGray2CMYKi
000000000000a1e4  __Z12DEFGray2Grayi
000000000000a177  __Z12DEFRGB16RGB8i
0000000000009d17  __Z12DEFRGB2RGB16i
0000000000009f45  __Z12DEFRGB8RGB16i
0000000000016496  __Z12DscrnRGB2YCCi
000000000001ae6e  __Z12DscrnYCC2RGBi
0000000000012b20  __Z12EndDiffusioni
0000000000009917  __Z12ICMGray2CMYKi
0000000000008f90  __Z12ICMGray2Grayi
000000000000db4a  __Z12ICMMono2Monoi
000000000002f188  __Z12ICMProfile16PhiPiS0_S_Pv
0000000000008f2f  __Z12ICMRGB2RGB16i
000000000000d023  __Z12Initial1DLUTPciii
000000000000d360  __Z12Initial3DLUTPciii
000000000000de61  __Z12LUTCubicCMYKiiiPhS_i
0000000000008cf1  __Z12LUTGray2CMYKi
0000000000008899  __Z12LUTGray2Grayi
0000000000008748  __Z12LUTRGB2Greeni
000000000000880e  __Z12LUTSPC2SPC16i
000000000002f3a3  __Z12RETFirstLoopi
000000000000ceb8  __Z12SPCGray2CMYKi
000000000000bedf  __Z12SPCGray2Grayi
000000000000b646  __Z12SPCGray2Monoi
000000000000c6b2  __Z12SPCRGB16Key8i
000000000000ba22  __Z12SPCRGB16RGB8i
000000000000b584  __Z12SPCRGB2Greeni
000000000000b725  __Z12SPCRGB2RGB16i
000000000000bd2f  __Z12SPCRGB8RGB16i
0000000000037f71  __Z12ScreenPlaneNi
0000000000012c3b  __Z12SpreadWeightsPsPS_i
0000000000015a08  __Z12Thresholdingi
000000000003ad8d  __Z12TriRGB2CMYK8PvPhS0_i
000000000003b012  __Z12TriRGB2RGB16PvPtS0_i
0000000000028a51  __Z12lookup_curveP11CMS_curve_tdi
0000000000025500  __Z12main_stanleyiPPc
000000000000548d  __Z13AdjustProfilei
00000000000054e9  __Z13AdjustRGB2HSLi
00000000000253af  __Z13BitToDevice_Ai
0000000000024e03  __Z13BitToFileBytePhiP7__sFILE
0000000000024f99  __Z13BitToLineBytePhi
000000000002e664  __Z13Buffer2CMYKcmi
000000000002ec27  __Z13Buffer2CMYcmyi
00000000000308e9  __Z13CheckCropSizeP5CRectii
000000000002f938  __Z13CropAreaCheckiiP13_FILTER_IMAGEP5CRectS2_
0000000000009c2b  __Z13DEFFaxLab2RGBi
000000000000a45e  __Z13DEFGray2RGB16i
0000000000009b5b  __Z13DEFRGB2FaxLabi
000000000000a5f8  __Z13DEFRGB2Gray16i
000000000001268b  __Z13DiffusionBit1i
0000000000012c8c  __Z13DiffusionBitNi
0000000000011cbd  __Z13DiffusionCMYKi
0000000000033f2a  __Z13DownScaleXInti
00000000000317b1  __Z13FilmMultyCropPhiiP5CRect
00000000000313f9  __Z13FilmThresholdPlliPiS0_
0000000000031330  __Z13FilmTypeCheckPhiiPi
000000000000910e  __Z13ICMGray2RGB16i
000000000000dbf1  __Z13ICMMono2RGB16i
00000000000091b4  __Z13ICMRGB2Gray16i
0000000000008980  __Z13LUTGray2RGB16i
00000000000089ef  __Z13LUTRGB2Gray16i
0000000000008658  __Z13LUTRGB2Mono16i
000000000002f515  __Z13RETMiddleLoopi
000000000002d27a  __Z13RawGammaRGB16PhiPiS0_S_Pv
0000000000022571  __Z13Rgb2YccFilteri
000000000000c0bc  __Z13SPCGray2RGB16i
000000000000c4cd  __Z13SPCRGB16Gray8i
000000000000c1fd  __Z13SPCRGB2Gray16i
000000000000b4b4  __Z13SPCRGB2Mono16i
000000000000c41a  __Z13SPCRGB8Gray16i
0000000000039b50  __Z13ScreenBit2Keyi
0000000000037c6f  __Z13ScreenCMYK_CMi
00000000000383fa  __Z13ScreenFixCMYKi
0000000000039966  __Z13ScreenObjBit1i
0000000000038625  __Z13ScreenObjCMYKi
00000000000337a2  __Z13UpScaleInXInti
000000000003316d  __Z13UpScaleXFloati
000000000000dd22  __Z13UpdateCMYKUcrPhii
00000000000226dd  __Z13Ycc2RGBFilteri
00000000000253fb  __Z14BitToMonitor_Ai
000000000000ffdb  __Z14BlackOnlyPhotoi
000000000002e7c3  __Z14Buffer2CMYKcmyi
000000000002e960  __Z14Buffer2Color16i
000000000002ddc7  __Z14Buffer2LineCMYi
000000000002dd5e  __Z14Buffer2LineKeyi
00000000000254b8  __Z14ByteToDevice_Ai
00000000000030cc  __Z14CisGap24Normali
0000000000002a81  __Z14CisGap24Quick1i
0000000000002b7c  __Z14CisGap24Quick3i
0000000000002d2f  __Z14CisGap24Quick4i
0000000000002f61  __Z14CisGap24QuickNi
00000000000034b4  __Z14CisGap48Normali
00000000000038c2  __Z14CisGap48Quick1i
00000000000039c4  __Z14CisGap48Quick3i
0000000000003b97  __Z14CisGap48Quick4i
0000000000003dea  __Z14CisGap48QuickNi
0000000000009c93  __Z14DEFGray2Gray16i
000000000000f119  __Z14DEFICMRGB2CMYKi
0000000000013566  __Z14DiffusionCMYKki
0000000000012974  __Z14DiffusionThresi
000000000001495f  __Z14DiffusionTigeri
0000000000034605  __Z14DownScaleYLoopi
00000000000179aa  __Z14Dscrn24PcCopy3iiPhi
0000000000017db5  __Z14Dscrn24PcCopy5iiPhi
0000000000019492  __Z14Dscrn24Smooth3iiPhi
000000000001a0ca  __Z14Dscrn24Smooth5iiPhi
000000000001a570  __Z14Dscrn48Smooth3iiPhi
000000000001a8b6  __Z14Dscrn48Smooth5iiPhi
0000000000022861  __Z14FilterLastLoopi
000000000001e377  __Z14GetProfilePathPc
0000000000008e2d  __Z14ICMGray2Gray16i
000000000000da9d  __Z14ICMMono2Mono16i
0000000000024969  __Z14ImageLineAllocPPhS0_i
0000000000023703  __Z14InputBoundary8i
000000000002c029  __Z14KeyAdjustmentNPhiccc
00000000000087b7  __Z14LUTGray2Gray16i
000000000000e14f  __Z14LUTRGB2Green16i
000000000002d45a  __Z14MatrixGammaRGBPhiPiS0_S_Pv
000000000000407e  __Z14RegistLastLoopi
000000000000b6cf  __Z14SPCGray2Gray16i
000000000000b5e0  __Z14SPCGray2Mono16i
000000000000f630  __Z14SPCRGB2Green16i
0000000000038f3e  __Z14ScreenBit2CMYKi
00000000000397ff  __Z14ScreenShiftKeyi
000000000001023c  __Z14StartDiffusioni
000000000001691e  __Z14UpDscrnXFloat8i
0000000000029b14  __Z14WriteInputFileiPhS_i
0000000000028221  __Z14matrix_rgb2xyzP11LTDCMS_PROFP9CMS_pixelS2_
0000000000028950  __Z14matrix_xyz2rgbP11LTDCMS_PROFP9CMS_pixelS2_
000000000002de6f  __Z15Buffer2LineCMYKi
00000000000280fd  __Z15CMS_device_linkP13CMS_transform18Color_device_spaceS1_Ph
000000000000327d  __Z15CisGap24NormalNi
000000000000367d  __Z15CisGap48NormalNi
000000000002b72e  __Z15CloseNTDCMS_OUTiiPhPi
000000000002dccf  __Z15Color2LineColori
00000000000305e0  __Z15CropOneBoundaryPhiiP5CRect
000000000000f19f  __Z15DEFICMGray2CMYKi
0000000000012285  __Z15DiffusionBitDepi
0000000000013067  __Z15DiffusionBitIndi
0000000000014dde  __Z15DiffusionCMYK_Di
0000000000010a0e  __Z15DiffusionInkjeti
0000000000011935  __Z15DiffusionPlaneNi
000000000000154c  __Z15Distance2FiltersPc
0000000000016aa2  __Z15DownDscrnYLoop8i
0000000000033fb6  __Z15DownScaleInXInti
0000000000033af8  __Z15DownScaleXFloati
000000000001709a  __Z15Dscrn24DspCopy5iiPhi
00000000000233f8  __Z15EndGroundRemovei
00000000000237e8  __Z15EndGroundSearchi
00000000000229f5  __Z15Filter24Adj5x5ammmPhi
00000000000225d9  __Z15FilterFirstLoopi
000000000002bfa9  __Z15GrayAdjustmentNPhiccc
0000000000023632  __Z15InputBoundary16i
000000000002d2a0  __Z15MatrixGammaGrayPhiPiS0_S_Pv
00000000000248f8  __Z15ObjectLineAllocPPhS0_i
0000000000002808  __Z15RegistFirstLoopi
000000000003a0de  __Z15ScreenBit2Drafti
0000000000038c27  __Z15ScreenShiftCMYKi
0000000000024632  __Z15SelectLineAllocPPhS0_i
0000000000016bb0  __Z15UpDscrnXFloat16i
00000000000332fa  __Z15UpScaleInDupXFti
000000000003353e  __Z15UpScaleInXFloati
0000000000033a36  __Z15UpScaleInXInt16i
000000000002f498  __Z15UpdataRETStatusii
0000000000028bc2  __Z15WriteInputEnptyiPhS_i
0000000000029cbe  __Z15WriteOutputFilei
000000000000fc5c  __Z16BlackOnlyGraphici
000000000002df11  __Z16Buffer2LineCMYcmi
000000000002e3fe  __Z16Buffer2LineColori
000000000003d11c  __Z16ColorRemoveGray8mmmPhi
000000000003d2c0  __Z16ColorRemoveRGB24mmmPhi
000000000003cc1a  __Z16ColorRemoveRGB48mmmPhi
00000000000322a8  __Z16CropSideBoundaryPhiiP5CRect
000000000000aa88  __Z16DEFRGB2CMYK_Grayi
00000000000112e1  __Z16DiffusionCMYK_CMi
000000000001b4f5  __Z16DownDscrnXFloat8i
0000000000016e68  __Z16DownDscrnYLoop16i
0000000000034863  __Z16DownScaleInYLoopi
0000000000018743  __Z16Dscrn24Sharp3YCCiiPhi
000000000001895a  __Z16Dscrn24Sharp5YCCiiPhi
00000000000227c8  __Z16FilterMiddleLoopi
000000000001da34  __Z16GetColorFileNamePcS_S_iii
00000000000249c0  __Z16GraphicLineAllocPPhS0_i
0000000000030041  __Z16HistogramConvertPhS_iiiPl
0000000000008156  __Z16InportColorTableii
000000000003acf6  __Z16IsCorrectProfilePci
000000000002bcfc  __Z16KeyAdjustmentTRCPhiiiii
000000000002d2e1  __Z16MatrixGammaRGB16PhiPiS0_S_Pv
0000000000001c73  __Z16Regist24ArrayCCDmmmPhi
0000000000001d75  __Z16Regist24ArrayCISmmmPhi
0000000000001b9e  __Z16Regist24QuickCCDmmmPhi
00000000000026f8  __Z16Regist48ArrayCCDmmmPhi
00000000000025a6  __Z16Regist48ArrayCISmmmPhi
00000000000024de  __Z16Regist48QuickCCDmmmPhi
0000000000003fe5  __Z16RegistMiddleLoopi
0000000000030947  __Z16SeparateBoundaryPhiiiP5CRectS1_
000000000001fc85  __Z16StartConvolutioniiPc
000000000001b35c  __Z16UpDscrnYLastLoopi
0000000000034b77  __Z16UpScaleYLastLoopi
0000000000028bbc  __Z16WriteOutputEnptyi
000000000000576f  __Z17AdjustBalanceMntri
00000000000056e6  __Z17AdjustBalancePrnti
000000000002e059  __Z17Buffer2LineCMYKcmi
000000000002ea99  __Z17Buffer2LineCMYcmyi
000000000002dc48  __Z17Color2LineColor16i
000000000003ca31  __Z17ColorRemoveGray16mmmPhi
000000000001b79e  __Z17DownDscrnXFloat16i
0000000000033c4e  __Z17DownScaleInDupXFti
0000000000033dd4  __Z17DownScaleInXFloati
00000000000341bc  __Z17DownScaleInXInt16i
0000000000018eef  __Z17Dscrn24DupSmooth3iiPhi
0000000000019783  __Z17Dscrn24DupSmooth5iiPhi
000000000001bdc9  __Z17Dscrn24Gradin5RGBiiPhi
000000000001c6bc  __Z17Dscrn24Gradin5YCCiiPhi
000000000001cfad  __Z17Dscrn24PcCopy_lutiiPhi
000000000001b974  __Z17Dscrn24Smooth5YCCiiPhi
000000000001e330  __Z17GetOutputCMcmFilePci
000000000002ba3d  __Z17GrayAdjustmentTRCPhiiiii
0000000000007b5c  __Z17InportDefFunctioni
0000000000006aa1  __Z17InportIcmFunctioni
00000000000064e9  __Z17InportLutFunctioni
0000000000006f37  __Z17InportSpcFunctioni
000000000002d25a  __Z17MatrixGammaGray16PhiPiS0_S_Pv
0000000000024508  __Z17RGBA2RGBLineAllocPPhS0_i
0000000000022e95  __Z17StartGroundRemovei
0000000000023513  __Z17StartGroundSearchi
0000000000016503  __Z17UpDscrnDupXFloat8i
000000000001ade0  __Z17UpDscrnYFirstLoopi
0000000000033862  __Z17UpScaleInXFloat16i
0000000000034256  __Z17UpScaleYFirstLoopi
000000000003434e  __Z17UpScaleYQuickLoopi
000000000000f900  __Z18BlackOnlyTextPhotoi
000000000002e1c5  __Z18Buffer2LineCMYKcmyi
000000000002e377  __Z18Buffer2LineColor16i
0000000000013f40  __Z18DiffusionTiger_Stdi
0000000000016810  __Z18DownDscrnDupYLoop8i
00000000000347ab  __Z18DownScaleInYLoop16i
000000000000290c  __Z18Regist24DefaultCISmmmPhi
0000000000039c91  __Z18ScreenBit2ShiftKeyi
000000000001b1d9  __Z18UpDscrnYMiddleLoopi
0000000000034c74  __Z18UpScaleInYLastLoopi
0000000000034cd9  __Z18UpScaleYMiddleLoopi
0000000000035223  __Z18UpScaleYRepeatLoopi
0000000000026958  __Z19CMS_transform_pixelP13CMS_transformPhS1_18Color_device_spaceS2_18CMSRenderingIntent
000000000003d9b4  __Z19ColorRemoveLastLoopi
000000000001b63c  __Z19DownDscrnDupXFloat8i
0000000000034050  __Z19DownScaleInXFloat16i
0000000000034743  __Z19DownScaleYQuickLoopi
000000000001b249  __Z19DscrnFilterLastLoopi
000000000001b0df  __Z19DscrnPcCopyLastLoopi
0000000000023270  __Z19GroundRemoveRGBLoopi
0000000000025702  __Z19LTDCMS_read_profilePc
0000000000039274  __Z19ScreenBit2ShiftCMYKi
00000000000166dc  __Z19UpDscrnYRepeatLoop8i
00000000000344cf  __Z19UpScaleInYFirstLoopi
0000000000034579  __Z19UpScaleInYQuickLoopi
000000000003d78e  __Z20ColorRemoveFirstLoopi
000000000000e1b6  __Z20DEFRGB2CMYK_Originali
0000000000018dee  __Z20DscrnFilterFirstLoopi
0000000000016f70  __Z20DscrnPcCopyFirstLoopi
000000000002312e  __Z20GroundRemoveGrayLoopi
000000000003b53d  __Z20IsCorrectMntrProfilePc
000000000003b54c  __Z20IsCorrectScnrProfilePc
000000000003db24  __Z20MinWithinGroup_OTUS1PllPi
000000000003dcda  __Z20MinWithinGroup_OTUS2PllPi
0000000000016d4b  __Z20UpDscrnYRepeatLoop16i
0000000000034c0f  __Z20UpScaleInYLastLoop16i
0000000000034e2e  __Z20UpScaleInYMiddleLoopi
00000000000353ad  __Z20UpScaleInYRepeatLoopi
000000000003d91b  __Z21ColorRemoveMiddleLoopi
0000000000014411  __Z21DiffusionBitInd_Tigeri
0000000000034915  __Z21DownScaleInYQuickLoopi
000000000001b8ed  __Z21DscrnFilterMiddleLoopi
000000000001b02b  __Z21DscrnPcCopyMiddleLoopi
0000000000034425  __Z21UpScaleInYFirstLoop16i
0000000000034da6  __Z22UpScaleInYMiddleLoop16i
000000000003549b  __Z22UpScaleInYRepeatLoop16i
00000000000350dc  __Z23UpScaleYQuickRepeatLoopi
000000000003ddc7  __Z25MinWithinGroup_OTUS_JerryPllPi
000000000003c524  __Z25MinWithinGroup_OTUS_RangePllPiS0_
0000000000035198  __Z25UpScaleInYQuickRepeatLoopi
000000000003e01e  __Z26MinWithinGroup_OTUS_WeightPllPi
000000000002f6c0  __Z6EndRETi
000000000002f79c  __Z6RETechiiPhi
0000000000028bc8  __Z7GetTimev
0000000000028b19  __Z7freeMFT9CMS_mft_t
0000000000028c06  __Z8Dll_Loadv
00000000000314c9  __Z8FilmClipPhiiPiii
000000000002f1ce  __Z8StartRETi
0000000000015ac5  __Z9EndDitheri
0000000000039fd5  __Z9EndScreeni
000000000002832e  __ZL10lookup_mftP9CMS_mft_tP9CMS_pixelS2_
0000000000027dd4  __ZL10read_curveiP7__sFILEm
00000000000272b1  __ZL8read_mftiP7__sFILEm
0000000000027b07  __ZL8read_xyziP7__sFILEm
00000000000060e0  _endian_swip
000000000000ead4  _sRGB2FaxLAB
000000000000e4d5  _sRGB2LAB
0000000000032116  _withingroup

```
