#include <ICADevices/ICADevices.h>
#include <ImageIO/ImageIO.h>
#include <CFNetwork/CFNetwork.h>
#include <netdb.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <os/log.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <sys/time.h>

/*
 * Apple-Silicon reconstruction of the C1765 ICA driver.  This port implements
 * the verified direct TCP scanner path on port 23010: open, lock/wake,
 * negotiate scan info, receive image/status frames, and abort.  The original
 * also contains a USB path keyed by IORegistry location ID, but that legacy
 * path is not ported here; its Intel-only implementation is not evidence of a
 * working native USB transport.
 */
/* The official sleep-mode capture closes the command session after a
   retryable lock response, then opens a fresh port-23010 connection for the
   next lock probe. */
enum { kDellScanPort = 23010, kConnectTimeoutMilliseconds = 500,
       /* SWLLD arms a 30-second response alarm for the command stream. */
       kHandshakeResponseTimeoutSeconds = 30, kSleepWakeRetryCount = 30,
       kIdle, kOpen, kSession, kInitialized, kWaking, kScanning };
enum { kLockScannerCommand = 0x4c, kUnlockScannerCommand = 0x55, kSetScanInfoCommand = 0x49 };
enum { kDellDataResponse = 0x44, kDellStatusResponse = 0x53, kDellFrameHeaderSize = 8, kMaximumImageBytes = 128 * 1024 * 1024,
       /* VirtualScanner defaults this when the scan dictionary omits its
          progress-notification band limit. */
       kDefaultProgressNotificationMaxBandSize = 0x80000 };
/* The supplied successful x86 session first performs the Image Capture
   overview, then the requested scan.  Both use the same RGB width but their
   captured SetScanInfo height differs. */
enum { kCapturedOverviewHeight = 3520, kCapturedScanHeight = 3328 };
typedef enum {
    kDellCommandFailed,
    kDellCommandAccepted,
    kDellCommandRetryableWake
} DellCommandResult;
/* A completed ICA page remains addressable after the next Start.  ICA can
   request its bytes asynchronously, so completed pages are released only
   when ICA closes the device. */
typedef struct ScanPage {
    ScannerObjectInfo info;
    UInt8 *bytes;
    size_t length, capacity;
    UInt32 width, height, bytesPerRow, frameCount, generation;
    char outputPath[PATH_MAX];
    struct ScanPage *next;
} ScanPage;
typedef struct {
    pthread_mutex_t lock;
    int socketFD;
    UInt32 usbLocationID, state;
    UInt16 port;
    Boolean network, cancelRequested;
    /* Image Capture frequently identifies network scanners by Bonjour rather
       than by kICAIPAddressKey.  Retain both forms so opening the ICA device
       is not incorrectly coupled to an early DNS result. */
    char address[NI_MAXHOST], bonjourName[256], bonjourType[128];
    UInt16 xResolution, yResolution;
    UInt8 colorMode, source;
    SInt32 selectedFunctionalUnit;
    Boolean callbackDeviceNameVerified, callbackFunctionalUnitVerified;
    ScannerObjectInfo deviceInfo, imageInfo;
    UInt8 *imageBytes;
    size_t imageLength, imageCapacity;
    UInt32 imageWidth, imageHeight, imageBytesPerRow, imageFrameCount, previewRowsDelivered;
    /* These track ICA preview preferences.  Explicitly supplied settings
       reset per SetParameters call; when the client omits all three modes,
       the port defaults to image-bearing progress so Image Capture gets a
       preview instead of silently receiving no image notifications. */
    Boolean progressNotificationWithData, progressNotificationWithScanData,
            progressNotificationNoData;
    UInt32 progressNotificationWithScanDataMaxBandSize;
    /* The original driver receives the requested output naming settings with
       scan parameters. Keep them for the no-data handoff, where Image Capture
       expects a completed document path in ScannerPageDone. */
    char documentFolderPath[PATH_MAX];
    char documentName[128];
    char documentExtension[32];
    char documentFormat[32];
    UInt32 documentDPI, documentOrientation;
    char colorSyncMode[64];
    /* The original request's 0x6c/0x70 fields are the requested pixel
       width/height.  Preserve them so ICA receives the same geometry the
       Dell received, rather than a geometry guessed from byte count. */
    UInt32 requestedImageWidth, requestedImageHeight;
    UInt32 overviewWidth, overviewHeight;
    Boolean pageAvailable, pageRegistrationInProgress, pagePublished, readerRunning;
    UInt32 scanGeneration;
    ScanPage *completedPages;
    /* These are lifecycle observations, not transport state.  Image Capture
       must complete its setup callbacks before a scan can touch the network. */
    Boolean initializeObserved, setParametersObserved;
    pthread_t reader;
} DellTransport;
static DellTransport gTransport = { PTHREAD_MUTEX_INITIALIZER, -1, 0, kIdle, kDellScanPort, false, false, {0}, {0}, {0}, 300, 300, 2, 0 };

static void logDiagnostic(const char *format, ...);
static void logStopReason(const char *reason, UInt32 attempts);
static Boolean writeAll(int fd, const UInt8 *bytes, size_t length);
static Boolean readAll(int fd, UInt8 *bytes, size_t length, int *failureErrno);
static void logCallback(const char *name, const ScannerObjectInfo *info, const void *pb);
static void logPropertyListSummary(const char *label, CFPropertyListRef propertyList);
static Boolean verifyGetParametersFunctionalUnit(CFDictionaryRef dictionary);
static Boolean recordSelectedFunctionalUnit(CFDictionaryRef dictionary, const char *callback);
static void addScannerCapabilities(CFMutableDictionaryRef dictionary);
static void populateScannerObjectInfo(ScannerObjectInfo *info, const char *callback);
static UInt32 littleEndian32(const UInt8 *bytes);
static Boolean addOriginalScannerProperties(CFMutableDictionaryRef dictionary);
static Boolean addSelectedFunctionalUnitParameters(CFMutableDictionaryRef dictionary);
static Boolean dictionaryBoolean(CFDictionaryRef dictionary, CFStringRef key);
static UInt32 dictionaryUnsigned32OrDefault(CFDictionaryRef dictionary, CFStringRef key,
                                            UInt32 defaultValue);
static Boolean copyDictionaryString(CFDictionaryRef dictionary, CFStringRef key,
                                    char *destination, size_t capacity);
static Boolean copyDictionaryStringWithAlias(CFDictionaryRef preferred, CFDictionaryRef fallback,
                                             CFStringRef key, CFStringRef alias,
                                             char *destination, size_t capacity);
static Boolean writeAllFile(int fd, const UInt8 *bytes, size_t length, size_t *bytesWritten);
static Boolean encodePageInFormat(const UInt8 *bytes, UInt32 width, UInt32 height,
                                  UInt32 bytesPerRow, CFStringRef imageType,
                                  const char *suffix, char *path, size_t pathCapacity,
                                  size_t *encodedLength);
static void setVerifiedDellScanPortLocked(const char *reason);
static Boolean validateRGBImageBuffer(UInt32 width, UInt32 height, UInt32 bytesPerRow);
static void savePreviewDiagnosticIfRequested(UInt32 width, UInt32 height, UInt32 bytesPerRow);
static ScanPage *findCompletedPage(UInt32 icaObject);
static ScanPage *findCompletedPageForFile(const ScannerObjectInfo *info, const char *filename);
static void resetActivePageLocked(void);
static void populateImageCreationDate(ScannerObjectInfo *info);

static size_t readPageBytes(const ScanPage *page, void *buffer, size_t offset, size_t length);
static const char *const kTemporaryLogPath = "/private/tmp/dell-c1765-apple-silicon-debug-ica.log";
/* This location survives reboots and is installed alongside the driver, so a
   failed Image Capture callback is visible without filtering the system log. */
static const char *const kPersistentLogDirectory = "/Library/Application Support/Dell C1765 Apple Silicon Debug/Logs";
static const char *const kPersistentLogPath = "/Library/Application Support/Dell C1765 Apple Silicon Debug/Logs/ica-driver.log";
/* Use a module-owned subsystem, rather than OS_LOG_DEFAULT.  The module runs
   as its own short-lived process under icdd, so filtering only Image Capture
   or icdd omits the callback and wake diagnostics. */
static const char *const kDriverLogSubsystem = "com.dell.c1765.applesilicon.debug.ica";
static os_log_t gDriverLog;
static pthread_once_t gDriverLogOnce = PTHREAD_ONCE_INIT;
static CFStringRef const kScannerPreferencesDomain = CFSTR("com.dell.c1765.applesilicon.debug.ica");
static CFStringRef const kTemporaryScannerAddressKey = CFSTR("TemporaryScannerAddress");
/* Deliberately opt-in: a scanner page is sensitive data.  When enabled from
   the setup app, keep a private raw RGB capture and a PPM rendering in /tmp
   so the handoff can be inspected without ever copying pixels into a log. */
static CFStringRef const kSavePreviewDiagnosticKey = CFSTR("SavePreviewDiagnostic");
/* The original ScannedImage initializer stores a YYYY:MM:DD HH:MM:SS creation
   date in every file child.  Image Capture receives ScannerObjectInfo by value,
   so populate the fixed-size field before asking ICA to register the child. */
static void populateImageCreationDate(ScannerObjectInfo *info) {
    if (!info) return;
    time_t now = time(NULL);
    struct tm localTime;
    if (now == (time_t)-1 || !localtime_r(&now, &localTime) ||
        strftime((char *)info->creationDate, sizeof(info->creationDate),
                 "%Y:%m:%d %H:%M:%S", &localTime) == 0) {
        strlcpy((char *)info->creationDate, "0000:00:00 00:00:00",
                sizeof(info->creationDate));
    }
}

static const char *stateName(UInt32 state) {
    switch (state) {
        case kIdle: return "idle";
        case kOpen: return "open";
        case kSession: return "session";
        case kInitialized: return "initialized";
        case kWaking: return "connecting/waking";
        case kScanning: return "scanning";
        default: return "unknown";
    }
}

static void initializeDriverLog(void) {
    gDriverLog = os_log_create(kDriverLogSubsystem, "driver");
}

static void formatAddress(const struct addrinfo *candidate, char *address, size_t capacity) {
    if (!candidate || getnameinfo(candidate->ai_addr, candidate->ai_addrlen, address,
                                  (socklen_t)capacity, NULL, 0, NI_NUMERICHOST) != 0)
        snprintf(address, capacity, "unavailable");
}
static Boolean copyTemporaryScannerAddress(char *address, size_t capacity) {
    CFPropertyListRef value = CFPreferencesCopyAppValue(kTemporaryScannerAddressKey,
                                                        kScannerPreferencesDomain);
    Boolean copied = value && CFGetTypeID(value) == CFStringGetTypeID() &&
        CFStringGetCString((CFStringRef)value, address, capacity, kCFStringEncodingUTF8) &&
        address[0] != '\0';
    if (value) CFRelease(value);
    if (copied) logDiagnostic("using explicitly saved temporary scanner address: %s", address);
    return copied;
}

static void logBytes(const char *label, const UInt8 *bytes, size_t length) {
    char text[3 * 24 + 1] = {0};
    size_t shown = length < 24 ? length : 24;
    for (size_t index = 0; index < shown; ++index)
        snprintf(text + index * 3, sizeof(text) - index * 3, "%02x ", bytes[index]);
    logDiagnostic("%s: %zu byte(s) [%s%s]", label, length, text,
                  length > shown ? "..." : "");
}

static void appendDiagnosticLine(const char *path, const char *line, size_t bytes) {
    int fd = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    if (fd >= 0) {
        (void)write(fd, line, bytes);
        (void)close(fd);
    }
}

/* Temporary field diagnostics for connection failures.  Use a low-level
   append so the first process-start message is recorded before ICA invokes a
   callback.  Mirror it to the unified log: if the host blocks file output,
   Console still shows the exact diagnostic under the Dell C1765 subsystem. */
static void logDiagnostic(const char *format, ...) {
    char message[1024];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(message, sizeof(message), format, arguments);
    va_end(arguments);

    struct timeval wallClock = {0};
    gettimeofday(&wallClock, NULL);
    struct tm localTime;
    char timestamp[40] = {0};
    if (localtime_r(&wallClock.tv_sec, &localTime)) {
        strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", &localTime);
        snprintf(timestamp + strlen(timestamp), sizeof(timestamp) - strlen(timestamp),
                 ".%03d", (int)(wallClock.tv_usec / 1000));
    }
    char line[1200];
    int length = snprintf(line, sizeof(line), "%s [Dell C1765 ICA pid=%d] %s\n",
                          timestamp[0] ? timestamp : "unknown-time", getpid(), message);
    if (length > 0) {
        size_t bytes = (size_t)length < sizeof(line) ? (size_t)length : sizeof(line) - 1;
        /* Keep the short-lived path for immediate diagnostics and a durable
           copy that the setup app/user can inspect after icdd exits. */
        appendDiagnosticLine(kTemporaryLogPath, line, bytes);
        (void)mkdir(kPersistentLogDirectory, 0755);
        appendDiagnosticLine(kPersistentLogPath, line, bytes);
    }
    (void)pthread_once(&gDriverLogOnce, initializeDriverLog);
    os_log_with_type(gDriverLog, OS_LOG_TYPE_DEFAULT, "%{public}s", line);
}

/* A stable marker makes a stopped scan unambiguous in the next module-PID or
   subsystem-filtered capture, including the number of lock replies observed. */
static void logStopReason(const char *reason, UInt32 attempts) {
    logDiagnostic("STOP reason=%s lock-attempts=%u state=%s socket=%d cancelled=%d",
                  reason, attempts, stateName(gTransport.state), gTransport.socketFD,
                  gTransport.cancelRequested);
}

/* Keep the diagnostic record at the ICA boundary.  Image Capture's scanner
   UI performs a capability negotiation before it can enable Scan, and its
   public error otherwise omits which driver callback supplied the bad value. */
static void logCallback(const char *name, const ScannerObjectInfo *info, const void *pb) {
    logDiagnostic("%s entry: object=%u type=0x%08x subtype=0x%08x uniqueID=%u deviceName=%.255s pb=%p state=%s",
                  name, info ? info->icaObject : 0,
                  info ? info->icaObjectInfo.objectType : 0,
                  info ? info->icaObjectInfo.objectSubtype : 0, info ? info->uniqueID : 0,
                  info ? (const char *)info->name : "(none)", pb, stateName(gTransport.state));
}

/* Never serialize ICA dictionaries.  ICDAddImageInfoToNotificationDictionary
   inserts the scanned pixels as CFData, so an XML plist dump both overwhelms
   live streaming and copies customer pages into the system log.  Keep the
   trace useful by recording only a capped root-level key/type inventory; data
   values are represented solely by their byte length. */
static const char *propertyListTypeName(CFTypeRef value) {
    if (!value) return "null";
    CFTypeID type = CFGetTypeID(value);
    if (type == CFStringGetTypeID()) return "string";
    if (type == CFNumberGetTypeID()) return "number";
    if (type == CFBooleanGetTypeID()) return "boolean";
    if (type == CFDataGetTypeID()) return "data";
    if (type == CFDictionaryGetTypeID()) return "dictionary";
    if (type == CFArrayGetTypeID()) return "array";
    if (type == CFDateGetTypeID()) return "date";
    return "other";
}

typedef struct {
    char *summary;
    size_t capacity;
    size_t used;
    CFIndex shown;
} PropertyListSummaryContext;

static void appendPropertyListSummaryEntry(const void *keyPointer, const void *valuePointer,
                                           void *contextPointer) {
    PropertyListSummaryContext *context = (PropertyListSummaryContext *)contextPointer;
    if (context->shown >= 16 || context->used >= context->capacity - 1) return;
    char key[96] = {0};
    CFTypeRef keyValue = (CFTypeRef)keyPointer;
    if (keyValue && CFGetTypeID(keyValue) == CFStringGetTypeID())
        (void)CFStringGetCString((CFStringRef)keyValue, key, sizeof(key), kCFStringEncodingUTF8);
    if (!key[0]) snprintf(key, sizeof(key), "<non-string-key>");
    CFTypeRef value = (CFTypeRef)valuePointer;
    char detail[64] = {0};
    if (value && CFGetTypeID(value) == CFDataGetTypeID())
        snprintf(detail, sizeof(detail), "(%ld bytes)", (long)CFDataGetLength((CFDataRef)value));
    else if (value && CFGetTypeID(value) == CFDictionaryGetTypeID())
        snprintf(detail, sizeof(detail), "(%ld keys)", (long)CFDictionaryGetCount((CFDictionaryRef)value));
    else if (value && CFGetTypeID(value) == CFArrayGetTypeID())
        snprintf(detail, sizeof(detail), "(%ld values)", (long)CFArrayGetCount((CFArrayRef)value));
    int written = snprintf(context->summary + context->used, context->capacity - context->used,
                           "%s%s:%s%s", context->shown ? ", " : "", key,
                           propertyListTypeName(value), detail);
    if (written < 0 || (size_t)written >= context->capacity - context->used)
        context->used = context->capacity - 1;
    else
        context->used += (size_t)written;
    ++context->shown;
}

static void logPropertyListSummary(const char *label, CFPropertyListRef propertyList) {
    if (!propertyList) {
        logDiagnostic("%s: (NULL property list)", label);
        return;
    }
    if (CFGetTypeID(propertyList) != CFDictionaryGetTypeID()) {
        logDiagnostic("%s: type=%s", label, propertyListTypeName(propertyList));
        return;
    }
    CFDictionaryRef dictionary = (CFDictionaryRef)propertyList;
    CFIndex count = CFDictionaryGetCount(dictionary);
    char summary[900] = {0};
    PropertyListSummaryContext context = { summary, sizeof(summary), 0, 0 };
    CFDictionaryApplyFunction(dictionary, appendPropertyListSummaryEntry, &context);
    logDiagnostic("%s: dictionary keys=%ld shown=%ld%s [%s]", label, (long)count,
                  (long)context.shown, count > context.shown ? " (capped)" : "", summary);
}

/* The legacy ScannerProperties.plist stores the selected unit at this exact
   nested path.  Verify both its location and CFNumber representation after
   GetParameters so the trace says what Image Capture was actually given. */
static Boolean verifyGetParametersFunctionalUnit(CFDictionaryRef dictionary) {
    CFTypeRef device = dictionary ? CFDictionaryGetValue(dictionary, CFSTR("device")) : NULL;
    if (!device || CFGetTypeID(device) != CFDictionaryGetTypeID()) {
        logDiagnostic("GetParameters functional-unit verification failed: top-level device is absent or not a dictionary");
        return false;
    }
    CFTypeRef units = CFDictionaryGetValue((CFDictionaryRef)device, CFSTR("functionalUnits"));
    CFTypeRef selected = units && CFGetTypeID(units) == CFDictionaryGetTypeID() ?
        CFDictionaryGetValue((CFDictionaryRef)units, CFSTR("selectedFunctionalUnitType")) : NULL;
    SInt32 selectedUnit = -1;
    Boolean numeric = selected && CFGetTypeID(selected) == CFNumberGetTypeID() &&
        CFNumberGetValue((CFNumberRef)selected, kCFNumberSInt32Type, &selectedUnit);
    logDiagnostic("GetParameters functional-unit path: device.functionalUnits.selectedFunctionalUnitType=%d (%s)",
                  (int)selectedUnit, numeric ? "CFNumber" : "missing/non-CFNumber");
    return numeric && (selectedUnit == 0 || selectedUnit == 3);
}

/* Keep the negotiated unit observable.  VirtualScanner owns that selection:
   SetParameters reads whichever scan settings are present, but does not make
   Image Capture echo selectedFunctionalUnitType after GetParameters. */
static Boolean recordSelectedFunctionalUnit(CFDictionaryRef dictionary, const char *callback) {
    CFTypeRef value = dictionary ? CFDictionaryGetValue(dictionary, CFSTR("selectedFunctionalUnitType")) : NULL;
    if (!value && dictionary) {
        CFTypeRef units = CFDictionaryGetValue(dictionary, CFSTR("functionalUnits"));
        if (units && CFGetTypeID(units) == CFDictionaryGetTypeID())
            value = CFDictionaryGetValue((CFDictionaryRef)units, CFSTR("selectedFunctionalUnitType"));
    }
    /* GetParameters returns the selected unit under the legacy top-level
       `device` key.  ICA may hand that exact value back to SetParameters. */
    if (!value && dictionary) {
        CFTypeRef device = CFDictionaryGetValue(dictionary, CFSTR("device"));
        CFTypeRef units = device && CFGetTypeID(device) == CFDictionaryGetTypeID() ?
            CFDictionaryGetValue((CFDictionaryRef)device, CFSTR("functionalUnits")) : NULL;
        if (units && CFGetTypeID(units) == CFDictionaryGetTypeID())
            value = CFDictionaryGetValue((CFDictionaryRef)units, CFSTR("selectedFunctionalUnitType"));
    }
    /* ICA may hand SetParameters the same root property-list contract it
       previously requested from GetParameters.  Its selected unit is nested
       under Scanner Properties -> functionalUnitProperties[0] ->
       unitProperties -> functionalUnits, exactly as in the legacy plist. */
    if (!value && dictionary) {
        CFTypeRef scannerProperties = CFDictionaryGetValue(dictionary, CFSTR("Scanner Properties"));
        CFTypeRef entries = scannerProperties && CFGetTypeID(scannerProperties) == CFDictionaryGetTypeID() ?
            CFDictionaryGetValue((CFDictionaryRef)scannerProperties, CFSTR("functionalUnitProperties")) : NULL;
        if (entries && CFGetTypeID(entries) == CFArrayGetTypeID() && CFArrayGetCount((CFArrayRef)entries) > 0) {
            CFTypeRef entry = CFArrayGetValueAtIndex((CFArrayRef)entries, 0);
            CFTypeRef properties = entry && CFGetTypeID(entry) == CFDictionaryGetTypeID() ?
                CFDictionaryGetValue((CFDictionaryRef)entry, CFSTR("unitProperties")) : NULL;
            CFTypeRef units = properties && CFGetTypeID(properties) == CFDictionaryGetTypeID() ?
                CFDictionaryGetValue((CFDictionaryRef)properties, CFSTR("functionalUnits")) : NULL;
            if (units && CFGetTypeID(units) == CFDictionaryGetTypeID())
                value = CFDictionaryGetValue((CFDictionaryRef)units, CFSTR("selectedFunctionalUnitType"));
        }
    }
    SInt32 unit = -1;
    if (!value) {
        if (gTransport.selectedFunctionalUnit == 0 || gTransport.selectedFunctionalUnit == 3) {
            gTransport.callbackFunctionalUnitVerified = true;
            logDiagnostic("%s retained negotiated selectedFunctionalUnitType=%d (not repeated in input)",
                          callback, (int)gTransport.selectedFunctionalUnit);
            return true;
        }
        logDiagnostic("%s did not provide selectedFunctionalUnitType and no negotiated unit is available", callback);
        return false;
    }
    if (CFGetTypeID(value) != CFNumberGetTypeID() ||
        !CFNumberGetValue((CFNumberRef)value, kCFNumberSInt32Type, &unit)) {
        logDiagnostic("%s provided a non-numeric selectedFunctionalUnitType", callback);
        return false;
    }
    if (unit != 0 && unit != 3) {
        logDiagnostic("%s rejected unsupported selectedFunctionalUnitType=%d", callback, (int)unit);
        return false;
    }
    gTransport.selectedFunctionalUnit = unit;
    gTransport.callbackFunctionalUnitVerified = true;
    logDiagnostic("%s verified callback selectedFunctionalUnitType=%d", callback, (int)unit);
    return true;
}

/* Interpret a supplied Boolean/number mode value.  SetParameters resets these
   per request so an omitted individual key cannot retain a prior scan mode. */
static Boolean dictionaryBoolean(CFDictionaryRef dictionary, CFStringRef key) {
    CFTypeRef value = dictionary ? CFDictionaryGetValue(dictionary, key) : NULL;
    if (!value) return false;
    if (CFGetTypeID(value) == CFBooleanGetTypeID()) return CFBooleanGetValue((CFBooleanRef)value);
    SInt32 numeric = 0;
    return CFGetTypeID(value) == CFNumberGetTypeID() &&
        CFNumberGetValue((CFNumberRef)value, kCFNumberSInt32Type, &numeric) && numeric != 0;
}

static UInt32 dictionaryUnsigned32OrDefault(CFDictionaryRef dictionary, CFStringRef key,
                                            UInt32 defaultValue) {
    CFTypeRef value = dictionary ? CFDictionaryGetValue(dictionary, key) : NULL;
    UInt32 numeric = 0;
    return value && CFGetTypeID(value) == CFNumberGetTypeID() &&
        CFNumberGetValue((CFNumberRef)value, kCFNumberSInt32Type, &numeric) && numeric ?
        numeric : defaultValue;
}

static Boolean copyDictionaryString(CFDictionaryRef dictionary, CFStringRef key,
                                    char *destination, size_t capacity) {
    CFTypeRef value = dictionary ? CFDictionaryGetValue(dictionary, key) : NULL;
    if (!value || CFGetTypeID(value) != CFStringGetTypeID() || !destination || capacity == 0)
        return false;
    destination[0] = '\0';
    if (!CFStringGetCString((CFStringRef)value, destination, (CFIndex)capacity,
                            kCFStringEncodingUTF8)) {
        destination[0] = '\0';
        return false;
    }
    return true;
}

static Boolean copyDictionaryStringWithAlias(CFDictionaryRef preferred, CFDictionaryRef fallback,
                                             CFStringRef key, CFStringRef alias,
                                             char *destination, size_t capacity) {
    if (copyDictionaryString(preferred, key, destination, capacity) ||
        copyDictionaryString(preferred, alias, destination, capacity)) return true;
    if (fallback != preferred &&
        (copyDictionaryString(fallback, key, destination, capacity) ||
         copyDictionaryString(fallback, alias, destination, capacity))) return true;
    return false;
}

/* ScannerProperties.plist is the legacy driver's source of truth for the
   virtual scanner identity.  Image Capture does not invent this name: the
   TCP-open callback must return it in ScannerObjectInfo as well as in the
   property dictionary it subsequently asks for. */
static void populateScannerObjectInfo(ScannerObjectInfo *info, const char *callback) {
    if (!info) {
        logDiagnostic("%s cannot populate ScannerObjectInfo: NULL", callback);
        return;
    }
    snprintf((char *)info->name, sizeof(info->name), "%s", "Dell C1765 - Apple Silicon Debug");
    logDiagnostic("%s returned device name=%s selected unit=0", callback,
                  (const char *)info->name);
}

static void setNumber(CFMutableDictionaryRef dictionary, CFStringRef key, SInt32 value) {
    CFNumberRef number = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &value);
    if (number) { CFDictionarySetValue(dictionary, key, number); CFRelease(number); }
}

static CFMutableDictionaryRef capability(SInt32 current, const SInt32 *values, CFIndex count) {
    CFMutableDictionaryRef result = CFDictionaryCreateMutable(kCFAllocatorDefault, 0,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFMutableArrayRef choices = CFArrayCreateMutable(kCFAllocatorDefault, 0, &kCFTypeArrayCallBacks);
    if (!result || !choices) { if (result) CFRelease(result); if (choices) CFRelease(choices); return NULL; }
    for (CFIndex index = 0; index < count; ++index) {
        CFNumberRef item = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &values[index]);
        if (item) { CFArrayAppendValue(choices, item); CFRelease(item); }
    }
    CFDictionarySetValue(result, CFSTR("type"), CFSTR("TWON_ENUMERATION"));
    setNumber(result, CFSTR("current"), current);
    setNumber(result, CFSTR("default"), current);
    CFDictionarySetValue(result, CFSTR("value"), choices);
    CFRelease(choices);
    return result;
}

static CFMutableDictionaryRef oneValue(SInt32 value) {
    CFMutableDictionaryRef result = CFDictionaryCreateMutable(kCFAllocatorDefault, 0,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!result) return NULL;
    CFDictionarySetValue(result, CFSTR("type"), CFSTR("TWON_ONEVALUE"));
    setNumber(result, CFSTR("value"), value);
    return result;
}

static CFMutableDictionaryRef rangeValue(double current, double minimum, double maximum, double step) {
    CFMutableDictionaryRef result = CFDictionaryCreateMutable(kCFAllocatorDefault, 0,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!result) return NULL;
    CFDictionarySetValue(result, CFSTR("type"), CFSTR("TWON_RANGE"));
    CFNumberRef number;
    number = CFNumberCreate(kCFAllocatorDefault, kCFNumberDoubleType, &current); if (number) { CFDictionarySetValue(result, CFSTR("current"), number); CFDictionarySetValue(result, CFSTR("default"), number); CFRelease(number); }
    number = CFNumberCreate(kCFAllocatorDefault, kCFNumberDoubleType, &minimum); if (number) { CFDictionarySetValue(result, CFSTR("min"), number); CFRelease(number); }
    number = CFNumberCreate(kCFAllocatorDefault, kCFNumberDoubleType, &maximum); if (number) { CFDictionarySetValue(result, CFSTR("max"), number); CFRelease(number); }
    number = CFNumberCreate(kCFAllocatorDefault, kCFNumberDoubleType, &step); if (number) { CFDictionarySetValue(result, CFSTR("stepSize"), number); CFRelease(number); }
    return result;
}

static void addCapability(CFMutableDictionaryRef dictionary, CFStringRef key, CFMutableDictionaryRef value) {
    if (value) { CFDictionarySetValue(dictionary, key, value); CFRelease(value); }
}

static CFMutableDictionaryRef scannerUnitProperties(SInt32 unit) {
    const SInt32 units[] = { 0, 3 };
    const SInt32 resolutions[] = { 75, 100, 150, 200, 300, 600, 1200, 2400, 4800 };
    const SInt32 sizes[] = { 1, 2, 3, 5, 10 };
    const SInt32 depths[] = { 1, 8 };
    const SInt32 measurementUnits[] = { 0, 1, 5 };
    CFMutableDictionaryRef properties = CFDictionaryCreateMutable(kCFAllocatorDefault, 0,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFMutableDictionaryRef functionalUnits = CFDictionaryCreateMutable(kCFAllocatorDefault, 0,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFMutableArrayRef availableUnits = CFArrayCreateMutable(kCFAllocatorDefault, 0, &kCFTypeArrayCallBacks);
    if (!properties || !functionalUnits || !availableUnits) goto done;
    for (CFIndex index = 0; index < 2; ++index) {
        CFNumberRef value = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &units[index]);
        if (value) { CFArrayAppendValue(availableUnits, value); CFRelease(value); }
    }
    CFDictionarySetValue(functionalUnits, CFSTR("availableFunctionalUnitTypes"), availableUnits);
    setNumber(functionalUnits, CFSTR("selectedFunctionalUnitType"), unit);
    CFDictionarySetValue(properties, CFSTR("functionalUnits"), functionalUnits);
    addCapability(properties, CFSTR("CAP_AUTOFEED"), oneValue(1));
    addCapability(properties, CFSTR("CAP_FEEDERENABLED"), oneValue(0));
    addCapability(properties, CFSTR("ICAP_BITDEPTH"), capability(1, depths, 2));
    addCapability(properties, CFSTR("ICAP_PHYSICALWIDTH"), oneValue(81664));
    addCapability(properties, CFSTR("ICAP_PHYSICALHEIGHT"), oneValue(112265));
    addCapability(properties, CFSTR("ICAP_SUPPORTEDSIZES"), capability(2, sizes, 5));
    addCapability(properties, CFSTR("ICAP_THRESHOLD"), rangeValue(127, 0, 255, 1));
    addCapability(properties, CFSTR("ICAP_UNITS"), capability(2, measurementUnits, 3));
    addCapability(properties, CFSTR("ICAP_XNATIVERESOLUTION"), oneValue(9600));
    addCapability(properties, CFSTR("ICAP_YNATIVERESOLUTION"), oneValue(9600));
    /* ScannerProperties uses enumeration indexes here: 4 identifies 300dpi. */
    addCapability(properties, CFSTR("ICAP_XRESOLUTION"), capability(4, resolutions, 9));
    addCapability(properties, CFSTR("ICAP_YRESOLUTION"), capability(4, resolutions, 9));
    addCapability(properties, CFSTR("ICAP_XSCALING"), rangeValue(1, .25, 4, .01));
    addCapability(properties, CFSTR("ICAP_YSCALING"), rangeValue(1, .25, 4, .01));
    setNumber(properties, CFSTR("templateMeasurementUnit"), 0);
done:
    if (availableUnits) CFRelease(availableUnits);
    if (functionalUnits) CFRelease(functionalUnits);
    if (!properties) return NULL;
    return properties;
}

/* This mirrors the legacy ScannerProperties.plist contract.  In particular,
   functionalUnits is typed data, not a display string: Image Capture rejects
   a NULL selectedFunctionalUnitType and disables Scan before Start is called. */
/* Fallback only.  The installed bundle always ships the original plist and
   addOriginalScannerProperties() below is the normal path; retain this code
   for a damaged bundle so the callback never hands ICA a NULL dictionary. */
static void addScannerCapabilities(CFMutableDictionaryRef dictionary) {
    if (!dictionary) return;
    CFMutableArrayRef unitProperties = CFArrayCreateMutable(kCFAllocatorDefault, 0,
        &kCFTypeArrayCallBacks);
    if (!unitProperties) return;
    for (SInt32 unit = 0; unit <= 3; unit += 3) {
        CFMutableDictionaryRef entry = CFDictionaryCreateMutable(kCFAllocatorDefault, 0,
            &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        CFMutableDictionaryRef properties = scannerUnitProperties(unit);
        if (entry && properties) {
            setNumber(entry, CFSTR("unitNumber"), unit);
            CFDictionarySetValue(entry, CFSTR("unitProperties"), properties);
            CFArrayAppendValue(unitProperties, entry);
        }
        if (properties) CFRelease(properties);
        if (entry) CFRelease(entry);
    }
    CFMutableDictionaryRef scannerProperties = CFDictionaryCreateMutable(kCFAllocatorDefault, 0,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (scannerProperties) {
        CFDictionarySetValue(scannerProperties, CFSTR("functionalUnitProperties"), unitProperties);
        CFDictionarySetValue(dictionary, CFSTR("Scanner Properties"), scannerProperties);
        CFRelease(scannerProperties);
    }
    CFDictionarySetValue(dictionary, CFSTR("Scanner Name"), CFSTR("Dell C1765 - Apple Silicon Debug"));
    CFRelease(unitProperties);
}

/* The legacy executable reads ScannerProperties.plist rather than synthesizing
   an approximate capability tree.  Copy its root dictionary verbatim so the
   nesting, numeric types, defaults, arrays, and selected functional unit
   remain the original ABI contract. */
static Boolean addOriginalScannerProperties(CFMutableDictionaryRef dictionary) {
    if (!dictionary) return false;
    CFBundleRef bundle = CFBundleGetMainBundle();
    CFURLRef url = bundle ? CFBundleCopyResourceURL(bundle, CFSTR("ScannerProperties"),
                                                     CFSTR("plist"), NULL) : NULL;
    if (!url) { logDiagnostic("ScannerProperties.plist not found in driver bundle"); return false; }
    CFDataRef data = NULL;
    SInt32 error = 0;
    Boolean read = CFURLCreateDataAndPropertiesFromResource(kCFAllocatorDefault, url, &data,
                                                             NULL, NULL, &error);
    CFRelease(url);
    if (!read || !data) { logDiagnostic("ScannerProperties.plist read failed: %d", (int)error); return false; }
    CFStringRef errorString = NULL;
    CFPropertyListRef plist = CFPropertyListCreateFromXMLData(kCFAllocatorDefault, data,
        kCFPropertyListImmutable, &errorString);
    CFRelease(data);
    if (!plist || CFGetTypeID(plist) != CFDictionaryGetTypeID()) {
        logDiagnostic("ScannerProperties.plist parse failed: %s", errorString ? "invalid root" : "unknown error");
        if (errorString) CFRelease(errorString);
        if (plist) CFRelease(plist);
        return false;
    }
    CFDictionaryRef source = (CFDictionaryRef)plist;
    CFTypeRef name = CFDictionaryGetValue(source, CFSTR("Scanner Name"));
    CFTypeRef properties = CFDictionaryGetValue(source, CFSTR("Scanner Properties"));
    Boolean valid = name && CFGetTypeID(name) == CFStringGetTypeID() &&
        properties && CFGetTypeID(properties) == CFDictionaryGetTypeID();
    if (valid) {
        CFDictionarySetValue(dictionary, CFSTR("Scanner Name"), name);
        CFDictionarySetValue(dictionary, CFSTR("Scanner Properties"), properties);
        logDiagnostic("returned debug ScannerProperties.plist root (name=%s)", "Dell C1765 - Apple Silicon Debug");
    } else {
        logDiagnostic("ScannerProperties.plist missing legacy root keys");
    }
    if (errorString) CFRelease(errorString);
    CFRelease(plist);
    return valid;
}

/* The original GetParameters wrapper does not return ScannerProperties.plist's
   root.  It selects the current functional-unit entry and writes only its
   unitProperties dictionary at the top-level `device` key.  That is the
   object Image Capture uses as its active functional unit. */
static Boolean addSelectedFunctionalUnitParameters(CFMutableDictionaryRef dictionary) {
    if (!dictionary) return false;
    CFBundleRef bundle = CFBundleGetMainBundle();
    CFURLRef url = bundle ? CFBundleCopyResourceURL(bundle, CFSTR("ScannerProperties"),
                                                     CFSTR("plist"), NULL) : NULL;
    if (!url) return false;
    CFDataRef data = NULL;
    SInt32 error = 0;
    Boolean read = CFURLCreateDataAndPropertiesFromResource(kCFAllocatorDefault, url, &data,
                                                             NULL, NULL, &error);
    CFRelease(url);
    if (!read || !data) return false;
    CFStringRef errorString = NULL;
    CFPropertyListRef plist = CFPropertyListCreateFromXMLData(kCFAllocatorDefault, data,
        kCFPropertyListImmutable, &errorString);
    CFRelease(data);
    if (errorString) CFRelease(errorString);
    if (!plist || CFGetTypeID(plist) != CFDictionaryGetTypeID()) { if (plist) CFRelease(plist); return false; }
    CFTypeRef scannerProperties = CFDictionaryGetValue((CFDictionaryRef)plist, CFSTR("Scanner Properties"));
    CFTypeRef entries = scannerProperties && CFGetTypeID(scannerProperties) == CFDictionaryGetTypeID() ?
        CFDictionaryGetValue((CFDictionaryRef)scannerProperties, CFSTR("functionalUnitProperties")) : NULL;
    SInt32 requestedUnit = (gTransport.selectedFunctionalUnit == 0 || gTransport.selectedFunctionalUnit == 3) ?
        gTransport.selectedFunctionalUnit : 0;
    Boolean copied = false;
    if (entries && CFGetTypeID(entries) == CFArrayGetTypeID()) {
        for (CFIndex index = 0; index < CFArrayGetCount((CFArrayRef)entries); ++index) {
            CFTypeRef entry = CFArrayGetValueAtIndex((CFArrayRef)entries, index);
            CFTypeRef number = entry && CFGetTypeID(entry) == CFDictionaryGetTypeID() ?
                CFDictionaryGetValue((CFDictionaryRef)entry, CFSTR("unitNumber")) : NULL;
            CFTypeRef properties = entry && CFGetTypeID(entry) == CFDictionaryGetTypeID() ?
                CFDictionaryGetValue((CFDictionaryRef)entry, CFSTR("unitProperties")) : NULL;
            SInt32 unit = -1;
            if (number && CFGetTypeID(number) == CFNumberGetTypeID() &&
                CFNumberGetValue((CFNumberRef)number, kCFNumberSInt32Type, &unit) &&
                unit == requestedUnit && properties && CFGetTypeID(properties) == CFDictionaryGetTypeID()) {
                CFDictionarySetValue(dictionary, CFSTR("device"), properties);
                copied = true;
                break;
            }
        }
    }
    CFRelease(plist);
    if (copied) logDiagnostic("GetParameters returned original active unit %d as top-level device", (int)requestedUnit);
    return copied;
}

/* This must run before ICD_ScannerMain.  Its presence proves that Image
   Capture selected and launched this arm64 bundle, even when it rejects the
   driver before any ICA callback is dispatched. */
__attribute__((constructor)) static void recordDriverLaunch(void) {
    logDiagnostic("driver executable loaded; waiting for Image Capture callbacks");
}

/* VirtualScanner streams RGB bands to ICA for the live preview, but its
   completed ScannedImage is an encoded file on disk.  Image Capture's save
   path reads that child through ReadFileData; handing it raw RGB bytes while
   declaring a file image leaves the host waiting for a decodable document. */
static Boolean encodePageInFormat(const UInt8 *bytes, UInt32 width, UInt32 height,
                                  UInt32 bytesPerRow, CFStringRef imageType,
                                  const char *suffix, char *path, size_t pathCapacity,
                                  size_t *encodedLength) {
    if (!bytes || !width || !height || bytesPerRow != width * 3 || !path || !encodedLength) {
        logDiagnostic("image encode rejected invalid input: pixels=%p dimensions=%ux%u rowBytes=%u path=%p length=%p",
                      bytes, width, height, bytesPerRow, path, encodedLength);
        return false;
    }
    if (!imageType || !suffix || !suffix[0] || strlen(suffix) >= 16) return false;
    char templatePath[PATH_MAX] = {0};
    if (snprintf(templatePath, sizeof(templatePath), "/private/tmp/dell-c1765-page-XXXXXX%s",
                 suffix) >= (int)sizeof(templatePath)) return false;
    int fd = mkstemps(templatePath, (int)strlen(suffix));
    if (fd < 0) {
        logDiagnostic("image encode could not create temporary file: format=%s errno=%d (%s)",
                      suffix, errno, strerror(errno));
        return false;
    }
    /* Image Capture requests this intermediate for PDF postprocessing.
       Match the original driver's version 1, 112-byte raw header. */
    if (CFEqual(imageType, CFSTR("com.apple.ica.raw"))) {
        _Static_assert(sizeof(ICARawFileHeader) == 112, "ICA raw header layout changed");
        ICARawFileHeader header = {
            .imageDataOffset = sizeof(ICARawFileHeader), .version = 1,
            .imageWidth = width, .imageHeight = height, .bytesPerRow = bytesPerRow,
            .numberOfComponents = 3, .bitsPerComponent = 8, .bitsPerPixel = 24,
            .cgColorSpaceModel = kCGColorSpaceModelRGB, .bitmapInfo = 0,
            .orientation = gTransport.documentOrientation ? gTransport.documentOrientation : 1,
            .dpi = gTransport.documentDPI ? gTransport.documentDPI : gTransport.xResolution,
        };
        strlcpy(header.colorSyncModeStr, gTransport.colorSyncMode, sizeof(header.colorSyncModeStr));
        size_t rasterSize = (size_t)bytesPerRow * height;
        Boolean saved = writeAllFile(fd, (const UInt8 *)&header, sizeof(header), NULL) &&
            writeAllFile(fd, bytes, rasterSize, NULL);
        if (close(fd) != 0) saved = false;
        if (!saved) {
            unlink(templatePath);
            return false;
        }
        strlcpy(path, templatePath, pathCapacity);
        *encodedLength = sizeof(header) + rasterSize;
        logDiagnostic("ICA raw page encoded: header=%zu raster=%zu dimensions=%ux%u dpi=%u orientation=%u",
                      sizeof(header), rasterSize, width, height, header.dpi, header.orientation);
        return true;
    }
    close(fd);
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(kCFAllocatorDefault,
        (const UInt8 *)templatePath, (CFIndex)strlen(templatePath), false);
    CGColorSpaceRef colorSpace = CGColorSpaceCreateDeviceRGB();
    CGDataProviderRef provider = CGDataProviderCreateWithData(NULL, bytes,
        (size_t)bytesPerRow * height, NULL);
    CGImageRef image = provider && colorSpace ? CGImageCreate(width, height, 8, 24, bytesPerRow,
        colorSpace, kCGBitmapByteOrderDefault, provider, NULL, false,
        kCGRenderingIntentDefault) : NULL;
    CFDictionaryRef imageProperties = NULL;
    if (CFStringCompare(imageType, CFSTR("public.jpeg"), 0) == kCFCompareEqualTo) {
        float quality = 0.92f;
        CFNumberRef qualityNumber = CFNumberCreate(kCFAllocatorDefault, kCFNumberFloatType, &quality);
        if (qualityNumber) {
            const void *keys[] = { kCGImageDestinationLossyCompressionQuality };
            const void *values[] = { qualityNumber };
            imageProperties = CFDictionaryCreate(kCFAllocatorDefault, keys, values, 1,
                &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
            CFRelease(qualityNumber);
        }
    }
    Boolean pdf = CFEqual(imageType, CFSTR("com.adobe.pdf"));
    CGImageDestinationRef destination = (!pdf && url && image) ?
        CGImageDestinationCreateWithURL(url, imageType, 1, NULL) : NULL;
    logDiagnostic("image encode setup: format=%s path=%s url=%s colorSpace=%s provider=%s image=%s destination=%s dimensions=%ux%u rowBytes=%u",
                  suffix, templatePath, url ? "ok" : "failed", colorSpace ? "ok" : "failed",
                  provider ? "ok" : "failed", image ? "ok" : "failed",
                  destination ? "ok" : "failed", width, height, bytesPerRow);
    if (destination) CGImageDestinationAddImage(destination, image, imageProperties);
    Boolean saved = destination && CGImageDestinationFinalize(destination);
    if (pdf && url && image) {
        double xDPI = gTransport.xResolution ? gTransport.xResolution : 300;
        double yDPI = gTransport.yResolution ? gTransport.yResolution : 300;
        CGRect page = CGRectMake(0, 0, width * 72.0 / xDPI, height * 72.0 / yDPI);
        CGContextRef context = CGPDFContextCreateWithURL(url, &page, NULL);
        if (context) {
            CGPDFContextBeginPage(context, NULL);
            CGContextDrawImage(context, page, image);
            CGPDFContextEndPage(context);
            CGPDFContextClose(context);
            CGContextRelease(context);
            saved = true;
        }
    }
    if (imageProperties) CFRelease(imageProperties);
    if (destination) CFRelease(destination);
    if (image) CGImageRelease(image);
    if (provider) CGDataProviderRelease(provider);
    if (colorSpace) CGColorSpaceRelease(colorSpace);
    if (url) CFRelease(url);
    int chmodResult = chmod(templatePath, S_IRUSR | S_IWUSR);
    int chmodErrno = chmodResult == 0 ? 0 : errno;
    struct stat metadata = {0};
    int statResult = stat(templatePath, &metadata);
    int statErrno = statResult == 0 ? 0 : errno;
    if (!saved || chmodResult != 0 || statResult != 0 || metadata.st_size <= 0) {
        int failureErrno = chmodErrno ? chmodErrno : statErrno;
        logDiagnostic("image encode failed: format=%s finalize=%d chmod=%d stat=%d errno=%d (%s) fileSize=%lld; removing %s",
                      suffix,
                      saved, chmodResult, statResult, failureErrno,
                      failureErrno ? strerror(failureErrno) : "none",
                      statResult == 0 ? (long long)metadata.st_size : -1LL, templatePath);
        unlink(templatePath);
        return false;
    }
    strlcpy(path, templatePath, pathCapacity);
    *encodedLength = (size_t)metadata.st_size;
    UInt8 signature[4] = {0};
    int verificationFD = open(path, O_RDONLY | O_CLOEXEC);
    ssize_t signatureLength = verificationFD >= 0 ? pread(verificationFD, signature,
                                                           sizeof(signature), 0) : -1;
    if (verificationFD >= 0) (void)close(verificationFD);
    logDiagnostic("image encode succeeded: format=%s path=%s fileSize=%zu mode=%04o signature=%02x%02x%02x%02x signatureRead=%zd",
                  suffix, path, *encodedLength, (unsigned)(metadata.st_mode & 07777),
                  signature[0], signature[1], signature[2], signature[3], signatureLength);
    return true;
}

/* The original no-data path writes the completed document into Image
   Capture's selected destination and publishes that full path with
   ScannerPageDone.  SetParameters carries the folder/name on systems that
   provide those optional keys.  Older Image Capture releases may omit them;
   in that case use the same Desktop destination seen in the successful Intel
   trace, while still reporting the chosen path in the notification. */
static Boolean copyCompletedImageToOutput(const char *sourcePath, const char *extension,
                                          char *outputPath, size_t outputPathCapacity) {
    if (!sourcePath || !sourcePath[0] || !outputPath || outputPathCapacity == 0) return false;
    char safeExtension[16] = {0};
    const char *requestedExtension = extension && extension[0] ? extension : "tiff";
    size_t extensionUsed = 0;
    while (*requestedExtension == '.') ++requestedExtension;
    for (const unsigned char *cursor = (const unsigned char *)requestedExtension;
         *cursor && extensionUsed + 1 < sizeof(safeExtension); ++cursor) {
        if ((*cursor >= 'a' && *cursor <= 'z') || (*cursor >= 'A' && *cursor <= 'Z') ||
            (*cursor >= '0' && *cursor <= '9'))
            safeExtension[extensionUsed++] = (char)*cursor;
    }
    safeExtension[extensionUsed] = '\0';
    if (!safeExtension[0]) strlcpy(safeExtension, "tiff", sizeof(safeExtension));
    char folder[PATH_MAX] = {0};
    if (gTransport.documentFolderPath[0]) {
        strlcpy(folder, gTransport.documentFolderPath, sizeof(folder));
        if (folder[0] == '~' && (folder[1] == '/' || folder[1] == '\0')) {
            const char *home = getenv("HOME");
            if (!home || !home[0]) {
                logDiagnostic("document output rejected: HOME unavailable for tilde folder %s", folder);
                return false;
            }
            char expanded[PATH_MAX] = {0};
            if (snprintf(expanded, sizeof(expanded), "%s%s", home, folder + 1) >= (int)sizeof(expanded))
                return false;
            strlcpy(folder, expanded, sizeof(folder));
        }
    } else {
        const char *home = getenv("HOME");
        if (!home || snprintf(folder, sizeof(folder), "%s/Desktop", home) >= (int)sizeof(folder)) {
            logDiagnostic("document output rejected: no requested folder and Desktop fallback unavailable");
            return false;
        }
        logDiagnostic("document output folder omitted by ICA; using observed Desktop fallback %s", folder);
    }
    if (strncmp(folder, "file://", 7) == 0) {
        CFStringRef folderURLString = CFStringCreateWithCString(kCFAllocatorDefault, folder,
                                                                kCFStringEncodingUTF8);
        CFURLRef folderURL = folderURLString ? CFURLCreateWithString(kCFAllocatorDefault,
            folderURLString, NULL) : NULL;
        CFStringRef folderPathString = folderURL ? CFURLCopyFileSystemPath(folderURL,
            kCFURLPOSIXPathStyle) : NULL;
        char decodedFolder[PATH_MAX] = {0};
        Boolean decoded = folderPathString && CFStringGetCString(folderPathString, decodedFolder,
            sizeof(decodedFolder), kCFStringEncodingUTF8);
        if (folderPathString) CFRelease(folderPathString);
        if (folderURL) CFRelease(folderURL);
        if (folderURLString) CFRelease(folderURLString);
        if (!decoded) {
            logDiagnostic("document output rejected: could not decode file URL folder");
            return false;
        }
        strlcpy(folder, decodedFolder, sizeof(folder));
    }
    struct stat directoryInfo = {0};
    if (stat(folder, &directoryInfo) != 0 || !S_ISDIR(directoryInfo.st_mode) || access(folder, W_OK) != 0) {
        logDiagnostic("document output folder unavailable or not writable: path=%s errno=%d (%s)",
                      folder, errno, strerror(errno));
        return false;
    }

    char base[128] = {0};
    const char *requestedName = gTransport.documentName[0] ? gTransport.documentName : NULL;
    if (!requestedName) snprintf(base, sizeof(base), "DellScan-%04u", gTransport.scanGeneration);
    else {
        size_t used = 0;
        for (const unsigned char *cursor = (const unsigned char *)requestedName;
             *cursor && used + 1 < sizeof(base); ++cursor) {
            if (*cursor == '/' || *cursor == '\\' || *cursor == ':') continue;
            base[used++] = (char)*cursor;
        }
        base[used] = '\0';
        if (!base[0]) snprintf(base, sizeof(base), "DellScan-%04u", gTransport.scanGeneration);
    }
    const char *dot = strrchr(base, '.');
    char extSuffix[20] = {0};
    snprintf(extSuffix, sizeof(extSuffix), ".%s", safeExtension);
    if (dot && strcasecmp(dot, extSuffix) == 0)
        base[dot - base] = '\0';

    int sourceFD = open(sourcePath, O_RDONLY | O_CLOEXEC);
    if (sourceFD < 0) {
        logDiagnostic("document output could not open encoded image: path=%s errno=%d (%s)",
                      sourcePath, errno, strerror(errno));
        return false;
    }
    for (unsigned suffix = 1; suffix <= 1000; ++suffix) {
        char candidate[PATH_MAX] = {0};
        int written = suffix == 1 ?
            snprintf(candidate, sizeof(candidate), "%s/%s%s", folder, base, extSuffix) :
            snprintf(candidate, sizeof(candidate), "%s/%s %u%s", folder, base, suffix, extSuffix);
        if (written < 0 || (size_t)written >= sizeof(candidate) || (size_t)written >= outputPathCapacity)
            break;
        int outputFD = open(candidate, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, S_IRUSR | S_IWUSR);
        if (outputFD < 0) {
            if (errno == EEXIST) continue;
            logDiagnostic("document output could not create destination: path=%s errno=%d (%s)",
                          candidate, errno, strerror(errno));
            break;
        }
        UInt8 buffer[65536];
        Boolean copied = true;
        while (true) {
            ssize_t amount = read(sourceFD, buffer, sizeof(buffer));
            if (amount == 0) break;
            if (amount < 0) {
                if (errno == EINTR) continue;
                copied = false;
                break;
            }
            if (!writeAllFile(outputFD, buffer, (size_t)amount, NULL)) {
                copied = false;
                break;
            }
        }
        int copyErrno = copied ? 0 : errno;
        if (copied && fsync(outputFD) != 0) { copied = false; copyErrno = errno; }
        if (close(outputFD) != 0 && copied) { copied = false; copyErrno = errno; }
        if (!copied) {
            unlink(candidate);
            logDiagnostic("document output copy failed: path=%s errno=%d (%s)",
                          candidate, copyErrno, strerror(copyErrno));
            break;
        }
        strlcpy(outputPath, candidate, outputPathCapacity);
        close(sourceFD);
        logDiagnostic("document scan written: source=%s destination=%s", sourcePath, outputPath);
        return true;
    }
    close(sourceFD);
    return false;
}

static size_t readPageBytes(const ScanPage *page, void *buffer, size_t offset, size_t length) {
    if (!page || !buffer || !page->outputPath[0] || offset >= page->length) {
        logDiagnostic("page read rejected: page=%p buffer=%p path=%s offset=%zu length=%zu pageLength=%zu",
                      page, buffer, page ? page->outputPath : "(no page)", offset, length,
                      page ? page->length : 0);
        return 0;
    }
    int fd = open(page->outputPath, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        int openErrno = errno;
        logDiagnostic("page read could not open retained image: path=%s errno=%d (%s)",
                      page->outputPath, openErrno, strerror(openErrno));
        return 0;
    }
    size_t wanted = length < page->length - offset ? length : page->length - offset;
    ssize_t received = pread(fd, buffer, wanted, (off_t)offset);
    int readErrno = received < 0 ? errno : 0;
    (void)close(fd);
    logDiagnostic("page read from retained image: path=%s offset=%zu requested=%zu bounded=%zu received=%zd errno=%d (%s)",
                  page->outputPath, offset, length, wanted, received, readErrno,
                  readErrno ? strerror(readErrno) : "none");
    return received > 0 ? (size_t)received : 0;
}

static void resetActivePageLocked(void) {
    free(gTransport.imageBytes);
    gTransport.imageBytes = NULL;
    gTransport.imageLength = gTransport.imageCapacity = 0;
    gTransport.imageWidth = gTransport.imageHeight = gTransport.imageBytesPerRow = 0;
    gTransport.imageFrameCount = 0;
    gTransport.previewRowsDelivered = 0;
    gTransport.pageAvailable = gTransport.pageRegistrationInProgress = gTransport.pagePublished = false;
    memset(&gTransport.imageInfo, 0, sizeof(gTransport.imageInfo));
}

static ScanPage *findCompletedPage(UInt32 icaObject) {
    for (ScanPage *page = gTransport.completedPages; page; page = page->next)
        if (page->info.icaObject == icaObject) return page;
    return NULL;
}

/* ICA's older WriteFileData entry point identifies the completed child by
   filename beneath its scanner parent, rather than by the child ICA object.
   It is a separate callback-table slot from WriteDataToFile{,Descriptor}.
   Keep the lookup narrow: a direct child object wins, otherwise only an
   exact registered child name may select a retained page. */
static ScanPage *findCompletedPageForFile(const ScannerObjectInfo *info, const char *filename) {
    if (info) {
        ScanPage *page = findCompletedPage(info->icaObject);
        if (page) return page;
    }
    if (!filename || !filename[0]) return NULL;
    for (ScanPage *page = gTransport.completedPages; page; page = page->next)
        if (strncmp((const char *)page->info.name, filename, sizeof(page->info.name)) == 0)
            return page;
    return NULL;
}

static void resetLocked(void) {
    logDiagnostic("resetting transport (network=%d state=%u socket=%d)", gTransport.network, gTransport.state, gTransport.socketFD);
    if (gTransport.socketFD >= 0) close(gTransport.socketFD);
    gTransport.socketFD = -1; gTransport.usbLocationID = 0; gTransport.state = kIdle;
    setVerifiedDellScanPortLocked("reset"); gTransport.network = false;
    gTransport.cancelRequested = false; gTransport.address[0] = '\0';
    gTransport.bonjourName[0] = '\0'; gTransport.bonjourType[0] = '\0';
    gTransport.xResolution = gTransport.yResolution = 300;
    gTransport.colorMode = 2; gTransport.source = 0;
    gTransport.selectedFunctionalUnit = -1;
    gTransport.callbackDeviceNameVerified = gTransport.callbackFunctionalUnitVerified = false;
    gTransport.progressNotificationWithData = false;
    gTransport.progressNotificationWithScanData = false;
    gTransport.progressNotificationNoData = false;
    gTransport.progressNotificationWithScanDataMaxBandSize =
        kDefaultProgressNotificationMaxBandSize;
    resetActivePageLocked();
    while (gTransport.completedPages) {
        ScanPage *page = gTransport.completedPages;
        gTransport.completedPages = page->next;
        if (page->outputPath[0]) unlink(page->outputPath);
        free(page->bytes);
        free(page);
    }
    gTransport.scanGeneration = 0;
    gTransport.requestedImageWidth = 2560;
    gTransport.requestedImageHeight = 3520;
    gTransport.readerRunning = false;
    gTransport.initializeObserved = gTransport.setParametersObserved = false;
    memset(&gTransport.deviceInfo, 0, sizeof(gTransport.deviceInfo));
}
/* Image Capture can advertise the printer's LPD service (515), but ScannerLLD
   connects only to Dell's scanner command service.  Keep each runtime write
   visible in the persistent trace so an accidental port substitution is clear. */
static void setVerifiedDellScanPortLocked(const char *reason) {
    UInt16 previous = gTransport.port;
    gTransport.port = kDellScanPort;
    logDiagnostic("TCP port assignment [%s]: %u -> %u (verified Dell scan service)",
                  reason, previous, gTransport.port);
}
static ICAError connectTCP(const char *address, UInt16 port, unsigned timeoutMilliseconds) {
    struct addrinfo hints = {0}, *answers = NULL, *candidate; char service[8]; int fd = -1;
    hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_STREAM;
    snprintf(service, sizeof(service), "%u", port);
    logDiagnostic("connectTCP endpoint passed by scan transport: %s:%s", address ? address : "(null)", service);
    if (!address || !*address) {
        logDiagnostic("TCP connect skipped: no scanner address");
        return paramErr;
    }
    int resolutionError = getaddrinfo(address, service, &hints, &answers);
    if (resolutionError != 0) {
        logDiagnostic("DNS resolution failed for %s:%s: %s", address, service, gai_strerror(resolutionError));
        return paramErr;
    }
    logDiagnostic("resolving %s:%s succeeded; attempting TCP connection", address, service);
    unsigned candidateNumber = 0;
    for (candidate = answers; candidate; candidate = candidate->ai_next) {
        char numericAddress[NI_MAXHOST] = {0};
        formatAddress(candidate, numericAddress, sizeof(numericAddress));
        ++candidateNumber;
        logDiagnostic("TCP candidate %u: host=%s family=%d socket-type=%d protocol=%d",
                      candidateNumber, numericAddress, candidate->ai_family,
                      candidate->ai_socktype, candidate->ai_protocol);
        fd = socket(candidate->ai_family, candidate->ai_socktype, candidate->ai_protocol);
        if (fd < 0) {
            logDiagnostic("TCP candidate %u socket creation failed: errno=%d (%s)",
                          candidateNumber, errno, strerror(errno));
            continue;
        }
        int originalFlags = fcntl(fd, F_GETFL, 0);
        if (originalFlags < 0 || fcntl(fd, F_SETFL, originalFlags | O_NONBLOCK) < 0) {
            logDiagnostic("TCP candidate %u could not enable nonblocking connect: errno=%d (%s)",
                          candidateNumber, errno, strerror(errno));
            close(fd); fd = -1;
            continue;
        }
        logDiagnostic("TCP candidate %u connecting socket=%d to %s:%s (timeout=%ums)", candidateNumber,
                      fd, numericAddress, service, timeoutMilliseconds);
        int connectResult = connect(fd, candidate->ai_addr, candidate->ai_addrlen);
        if (connectResult != 0 && errno == EINPROGRESS) {
            fd_set writable;
            FD_ZERO(&writable); FD_SET(fd, &writable);
            struct timeval connectDeadline = {
                .tv_sec = (time_t)(timeoutMilliseconds / 1000),
                .tv_usec = (suseconds_t)((timeoutMilliseconds % 1000) * 1000)
            };
            connectResult = select(fd + 1, NULL, &writable, NULL, &connectDeadline);
            if (connectResult > 0 && FD_ISSET(fd, &writable)) {
                int socketError = 0;
                socklen_t socketErrorLength = sizeof(socketError);
                if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &socketError, &socketErrorLength) == 0)
                    connectResult = socketError;
                else
                    connectResult = errno ? errno : ECONNREFUSED;
            } else if (connectResult == 0) {
                connectResult = ETIMEDOUT;
            } else {
                connectResult = errno;
            }
        } else if (connectResult != 0) {
            connectResult = errno;
        }
        if (connectResult == 0) {
            if (fcntl(fd, F_SETFL, originalFlags) == 0) break;
            logDiagnostic("TCP candidate %u could not restore blocking mode: errno=%d (%s)",
                          candidateNumber, errno, strerror(errno));
        }
        logDiagnostic("TCP candidate %u connect failed or timed out: errno=%d (%s)", candidateNumber,
                      connectResult, strerror(connectResult));
        close(fd); fd = -1;
    }
    freeaddrinfo(answers);
    if (fd < 0) {
        logDiagnostic("all TCP connection attempts to %s:%s failed", address, service);
        return paramErr;
    }
    /* A printer can accept TCP while its scanner service is still waking.  A
       bounded reply wait makes that transient state retryable instead of
       trapping Image Capture in its first transaction forever. */
    struct timeval deadline = { .tv_sec = kHandshakeResponseTimeoutSeconds, .tv_usec = 0 };
    (void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &deadline, sizeof(deadline));
    (void)setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &deadline, sizeof(deadline));
    logDiagnostic("TCP connection to %s:%s established (socket=%d)", address, service, fd);
    gTransport.socketFD = fd; return noErr;
}

/* A sleeping C1765 can decline the first scanner-channel transaction while it
   wakes.  dell-x86-full(3).pcap records 53 03 03 followed by FIN, and a
   later 0x4c on that socket receives RST.  SWLLD's CScanner::LockScanner
   (0x495c) conditionally closes its device before its one-second retry; keep
   the ICA session alive while this native transport opens a fresh command
   channel for the next lock probe. */
static void closeSocketLocked(void) {
    if (gTransport.socketFD >= 0) {
        logDiagnostic("closing TCP socket %d", gTransport.socketFD);
        close(gTransport.socketFD);
    }
    gTransport.socketFD = -1;
}
static void waitBeforeRetry(unsigned seconds) {
    if (!seconds) return;
    struct timeval pause = { .tv_sec = (time_t)seconds, .tv_usec = 0 };
    (void)select(0, NULL, NULL, NULL, &pause);
}
static Boolean writeAll(int fd, const UInt8 *bytes, size_t length) {
    size_t originalLength = length;
    while (length) {
        ssize_t written = send(fd, bytes, length, 0);
        if (written <= 0) {
            logDiagnostic("socket=%d send failed after %zu/%zu byte(s): errno=%d (%s)", fd,
                          originalLength - length, originalLength, errno, strerror(errno));
            return false;
        }
        logDiagnostic("socket=%d sent %zd byte(s), %zu remaining", fd, written,
                      length - (size_t)written);
        bytes += written; length -= (size_t)written;
    }
    return true;
}
static Boolean readAll(int fd, UInt8 *bytes, size_t length, int *failureErrno) {
    size_t originalLength = length;
    if (failureErrno) *failureErrno = 0;
    while (length) {
        ssize_t received = recv(fd, bytes, length, 0);
        if (received <= 0) {
            /* Logging opens and writes files, so errno must be saved before
               recording the failure.  In particular, a receive timeout is
               errno 35 on macOS; formatting it later can otherwise report a
               stale unrelated value such as EACCES. */
            int receiveErrno = received < 0 ? errno : 0;
            if (failureErrno) *failureErrno = receiveErrno;
            logDiagnostic("socket=%d receive failed after %zu/%zu byte(s): result=%zd errno=%d (%s)",
                          fd, originalLength - length, originalLength, received, receiveErrno,
                          receiveErrno ? strerror(receiveErrno) : "peer closed connection");
            return false;
        }
        logDiagnostic("socket=%d received %zd byte(s), %zu remaining", fd, received,
                      length - (size_t)received);
        bytes += received; length -= (size_t)received;
    }
    return true;
}
/* ScannerLLD's lock exchange is little-endian command 4c 00 00 00 followed
   by exactly eight bytes of CStatusRsp.  The observed ready response begins
   53 00 00: 0x53 is the status-response frame type and the status fields are
   zero.
   TCP establishment therefore cannot be treated as scanner wake success. */
static DellCommandResult exchangeSimpleCommandLocked(UInt8 command) {
    UInt8 request[4] = { command, 0, 0, 0 }, response[8] = {0};
    logDiagnostic("wire TX command=0x%02x boundary=%zu bytes", command, sizeof(request));
    logBytes("simple command request", request, sizeof(request));
    if (!writeAll(gTransport.socketFD, request, sizeof(request))) {
        logDiagnostic("simple command 0x%02x write failed: %s", command, strerror(errno));
        return kDellCommandFailed;
    }
    int receiveErrno = 0;
    if (!readAll(gTransport.socketFD, response, sizeof(response), &receiveErrno)) {
        logDiagnostic("simple command 0x%02x response read failed: errno=%d (%s)", command,
                      receiveErrno, receiveErrno ? strerror(receiveErrno) : "peer closed connection");
        return kDellCommandFailed;
    }
    logDiagnostic("wire RX command=0x%02x boundary=%zu bytes", command, sizeof(response));
    logBytes("simple command response", response, sizeof(response));
    Boolean accepted = response[0] == 0x53 && response[1] == 0 && response[2] == 0;
    logDiagnostic("simple command 0x%02x response: frame=0x%02x device-status=0x%02x (%s)",
                  command, response[0], response[1], accepted ? "accepted" : "rejected");
    /* The sleep capture identifies the retryable CStatusRsp precisely as
       53 03 03 00 00 00 00 00.  This agrees with SWLLD LockScanner's
       StatusRspToErrorCode == 2 branch, which calls sleep(1) and sends 0x4c
       again.  Other nonzero 0x53 statuses remain hard failures. */
    if (command == kLockScannerCommand && response[0] == kDellStatusResponse &&
        response[1] == 0x03 && response[2] == 0x03) {
        logDiagnostic("lock response status=53 03 03 is retryable sleeping/not-ready; peer will close this command session");
        return kDellCommandRetryableWake;
    }
    return accepted ? kDellCommandAccepted : kDellCommandFailed;
}
/*
 * The successful x86 capture establishes the complete 164-byte SetScanInfo
 * request, not merely its command byte.  Earlier versions guessed that its
 * first fields were native-endian resolutions and color/source values.  They
 * are not: the captured request has a 16-byte zero prefix followed by opaque
 * scanner settings.  Preserve the observed profile byte-for-byte until the
 * field meanings are independently recovered.
 */
static const UInt8 kCapturedSetScanInfoRequest[164] = {
    0x49, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xea, 0x07, 0x0c, 0x03, 0x07, 0x19, 0x98, 0xfe, 0x34, 0x21, 0x00, 0x00, 0xaa, 0x2d, 0x00, 0x00,
    0x81, 0xff, 0xff, 0xff, 0x7f, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x81, 0xff, 0xff, 0xff,
    0x7f, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00,
    0xec, 0x13, 0x00, 0x00, 0x4f, 0xfc, 0xff, 0xff, 0xe8, 0x03, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00,
    0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x2c, 0x01, 0x00, 0x00,
    0x2c, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0a, 0x00, 0x00,
    0xc0, 0x0d, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
};

/* The observed request is followed by an eight-byte 0x53 status response;
   only then does the printer begin emitting framed 0x44 image data. */
static Boolean exchangeScanInfoLocked(void) {
    UInt8 request[sizeof(kCapturedSetScanInfoRequest)];
    memcpy(request, kCapturedSetScanInfoRequest, sizeof(request));
    /* SWLLD copies ScanParameter.scanMethod into the first 32-bit
       tagScanInfo field, serialized at request offset 0x04. The original
       selects 0 for flatbed, 1 for simplex feeder and 2 for duplex. */
    const Boolean feeder = gTransport.selectedFunctionalUnit == 3;
    request[0x04] = feeder ? 1 : 0;
    if (feeder) {
        /* SWLLD advertises a 14-inch physical scan area for feeder mode
           (0x36b0 thousandths of an inch, little endian). */
        request[0x1c] = 0xb0;
        request[0x1d] = 0x36;
    }
    logDiagnostic("scan source selection: functionalUnit=%d source=%s wireScanMethod=%u",
                  (int)gTransport.selectedFunctionalUnit, feeder ? "ADF simplex" : "flatbed",
                  request[0x04]);
    /* The original CSetScanInfoReq copies its tagScanInfo verbatim.  Packet
       evidence identifies request offsets 0x6c and 0x70 as width and height;
       0x60 is the horizontal resolution and 0x64 is reserved.  The overview
       reference carries 2560x3520 and its following scan carries 2560x3328,
       whose RGB byte products exactly match their 0x44 payload totals.
       Offset 0x50 is 24 in both captures and maps to the
       original CGImage bits-per-pixel argument, not the scan color setting. */
    UInt32 capturedHeight = !feeder && gTransport.overviewHeight ?
        kCapturedOverviewHeight : kCapturedScanHeight;
    request[0x70] = (UInt8)(capturedHeight & 0xff);
    request[0x71] = (UInt8)((capturedHeight >> 8) & 0xff);
    request[0x72] = (UInt8)((capturedHeight >> 16) & 0xff);
    request[0x73] = (UInt8)((capturedHeight >> 24) & 0xff);
    gTransport.requestedImageWidth = littleEndian32(request + 0x6c);
    gTransport.requestedImageHeight = littleEndian32(request + 0x70);
    UInt32 bitsPerPixel = littleEndian32(request + 0x50);
    UInt8 response[8] = {0};
    logDiagnostic("wire TX SetScanInfo command=0x49 boundary=%zu bytes profile=%s format=RGB components=3 bits/component=8 bits/pixel=%u dimensions=%ux%u",
                  sizeof(request), gTransport.overviewHeight ? "overview" : "scan",
                  bitsPerPixel, gTransport.requestedImageWidth, gTransport.requestedImageHeight);
    logBytes("SetScanInfo request", request, sizeof(request));
    if (!writeAll(gTransport.socketFD, request, sizeof(request))) {
        logDiagnostic("SetScanInfo write failed: %s", strerror(errno));
        return false;
    }
    int receiveErrno = 0;
    if (!readAll(gTransport.socketFD, response, sizeof(response), &receiveErrno)) {
        logDiagnostic("SetScanInfo response read failed: errno=%d (%s)", receiveErrno,
                      receiveErrno ? strerror(receiveErrno) : "peer closed connection");
        return false;
    }
    logDiagnostic("wire RX SetScanInfo status boundary=%zu bytes", sizeof(response));
    logBytes("SetScanInfo response", response, sizeof(response));
    Boolean accepted = response[0] == 0x53 && response[1] == 0;
    logDiagnostic("SetScanInfo response: command=0x%02x status=0x%02x (%s)", response[0], response[1], accepted ? "accepted" : "rejected");
    return accepted;
}
static void abortScanLocked(void) {
    static const UInt8 abortRequest[5] = { 0x4d, 0, 0, 0, 0 };
    if (gTransport.network && gTransport.socketFD >= 0) {
        logBytes("abort request", abortRequest, sizeof(abortRequest));
        (void)writeAll(gTransport.socketFD, abortRequest, sizeof(abortRequest));
    }
}
static void unlockScannerLocked(void) {
    if (gTransport.network && gTransport.socketFD >= 0) {
        DellCommandResult result = exchangeSimpleCommandLocked(kUnlockScannerCommand);
        logDiagnostic("final 0x55/status exchange %s", result == kDellCommandAccepted ? "acknowledged" : "was not acknowledged");
    }
}
/*
 * Image Capture opens Bonjour-matched scanners with their service name and
 * type; it does not promise kICAIPAddressKey.  The original driver uses the
 * Bonjour service name to create its network scanner object.  Resolve that
 * service here before opening the recovered scanner channel.
 */
static Boolean copyBonjourHost(CFDictionaryRef params, char *address, CFIndex capacity) {
    CFStringRef name = CFDictionaryGetValue(params, kICABonjourServiceNameKey);
    CFStringRef type = CFDictionaryGetValue(params, kICABonjourServiceTypeKey);
    CFStreamError error = {0};
    if (!name || CFGetTypeID(name) != CFStringGetTypeID()) {
        logDiagnostic("Bonjour resolution skipped: no service name from Image Capture");
        return false;
    }
    if (!type || CFGetTypeID(type) != CFStringGetTypeID()) type = CFSTR("_printer._tcp.");
    CFNetServiceRef service = CFNetServiceCreate(kCFAllocatorDefault, CFSTR("local."), type, name, 0);
    if (!service) { logDiagnostic("Bonjour service creation failed"); return false; }
    Boolean resolved = CFNetServiceResolveWithTimeout(service, 5.0, &error);
    CFStringRef host = resolved ? CFNetServiceGetTargetHost(service) : NULL;
    Boolean copied = host && CFStringGetCString(host, address, capacity, kCFStringEncodingUTF8);
    logDiagnostic("Bonjour resolution %s (CF error domain=%ld code=%ld; host=%s)",
                  copied ? "succeeded" : "failed", (long)error.domain, (long)error.error,
                  copied ? address : "unavailable");
    CFRelease(service);
    return copied;
}

/* Keep a Bonjour service identity even when resolving it during the open
   callback times out.  The original driver creates its virtual scanner from
   this identity; resolution belongs to the later scan transaction. */
static Boolean copyBonjourIdentity(CFDictionaryRef params, char *name, size_t nameCapacity,
                                   char *type, size_t typeCapacity) {
    CFStringRef serviceName = CFDictionaryGetValue(params, kICABonjourServiceNameKey);
    CFStringRef serviceType = CFDictionaryGetValue(params, kICABonjourServiceTypeKey);
    Boolean copiedName = serviceName && CFGetTypeID(serviceName) == CFStringGetTypeID() &&
        CFStringGetCString(serviceName, name, nameCapacity, kCFStringEncodingUTF8);
    Boolean copiedType = serviceType && CFGetTypeID(serviceType) == CFStringGetTypeID() &&
        CFStringGetCString(serviceType, type, typeCapacity, kCFStringEncodingUTF8);
    if (!copiedType) snprintf(type, typeCapacity, "%s", "_printer._tcp.");
    logDiagnostic("Bonjour identity %s: name=%s type=%s", copiedName ? "available" : "missing",
                  copiedName ? name : "unavailable", type);
    return copiedName;
}
static ICAError openUSB(UInt32 locationID, ScannerObjectInfo *info) {
    logCallback("OpenUSB", info, NULL); logDiagnostic("OpenUSB locationID=0x%08x", locationID);
    if (!locationID) { logDiagnostic("OpenUSB return=%d (zero location ID)", paramErr); return paramErr; }
    pthread_mutex_lock(&gTransport.lock); resetLocked(); gTransport.usbLocationID = locationID;
    if (info) gTransport.deviceInfo = *info;
    gTransport.state = kOpen; logDiagnostic("OpenUSB return=%d location ID 0x%08x; state=%s", noErr, locationID, stateName(gTransport.state)); pthread_mutex_unlock(&gTransport.lock); return noErr;
}
static ICAError openUSBPath(UInt32 locationID, io_string_t path, ScannerObjectInfo *info) {
    logCallback("OpenUSBPath", info, path); logDiagnostic("OpenUSBPath locationID=0x%08x path=%s", locationID, path ? path : "NULL");
    ICAError result = openUSB(locationID, info); logDiagnostic("OpenUSBPath return=%d", result); return result;
}
static ICAError openTCP(CFDictionaryRef params, ScannerObjectInfo *info) {
    logCallback("OpenTCP", info, params); logDiagnostic("OpenTCP params=%p entries=%ld", params, params ? CFDictionaryGetCount(params) : 0L);
    /* The callback object arrives unnamed on current Image Capture builds.
       Return the legacy plist identity before IC creates the session. */
    populateScannerObjectInfo(info, "OpenTCP");
    char address[NI_MAXHOST] = {0};
    /* A user may explicitly save a temporary test address.  Otherwise use
       the address or Bonjour identity supplied by Image Capture. */
    Boolean hasManualAddress = copyTemporaryScannerAddress(address, sizeof(address));
    if (hasManualAddress)
        logDiagnostic("OpenTCP using saved direct test address %s:%u", address, kDellScanPort);
    CFStringRef ip = params ? CFDictionaryGetValue(params, kICAIPAddressKey) : NULL;
    Boolean hasAddress = hasManualAddress;
    char bonjourName[256] = {0}, bonjourType[128] = {0};
    Boolean hasBonjourIdentity = !hasManualAddress && params &&
        copyBonjourIdentity(params, bonjourName, sizeof(bonjourName), bonjourType, sizeof(bonjourType));
    if (hasManualAddress) logDiagnostic("OpenTCP bypassing automatic discovery for saved direct test address");
    else if (hasAddress) logDiagnostic("OpenTCP received kICAIPAddressKey=%s", address);
    if (!hasManualAddress && !hasAddress) hasAddress = copyBonjourHost(params, address, sizeof(address));
    if (!hasManualAddress && !hasAddress) {
        CFStringRef name = CFDictionaryGetValue(params, kICAIPNameKey);
        hasAddress = name && CFGetTypeID(name) == CFStringGetTypeID() &&
            CFStringGetCString(name, address, sizeof(address), kCFStringEncodingUTF8);
    if (hasAddress) logDiagnostic("OpenTCP selected host=%s", address);
    }
    if (!hasAddress && !hasBonjourIdentity) {
        /* Match the original driver's discovery contract: a TCP scanner must
           be identified by Image Capture's address or Bonjour metadata.  Do
           not silently redirect a newly discovered device to an address that
           belonged to a previous installation. */
        logDiagnostic("OpenTCP rejected: Image Capture supplied neither an address nor a Bonjour service identity");
        logDiagnostic("OpenTCP return=%d", paramErr); return paramErr;
    }
    /* The legacy OpenTCP callback only creates its virtual scanner object.
       It deliberately defers the socket until StartScan, after ICA has
       negotiated settings and the device has accepted the scan operation. */
    pthread_mutex_lock(&gTransport.lock); resetLocked();
    /* kICAIPPortKey identifies the discovered printer service, which is 515
       for this scanner.  It is not the recovered Dell scan protocol port. */
    CFTypeRef portValue = params ? CFDictionaryGetValue(params, kICAIPPortKey) : NULL;
    SInt32 advertisedPort = 0;
    if (portValue && CFGetTypeID(portValue) == CFNumberGetTypeID())
        CFNumberGetValue(portValue, kCFNumberSInt32Type, &advertisedPort);
    if (advertisedPort > 0)
        logDiagnostic("OpenTCP received advertised service port %d; retaining Dell scan port %u",
                      (int)advertisedPort, kDellScanPort);
    setVerifiedDellScanPortLocked("OpenTCP");
    if (hasAddress) {
        snprintf(gTransport.address, sizeof(gTransport.address), "%s", address);
    } else {
        /* A Bonjour name is often directly resolvable through mDNS.  If it
           is not, the scan-start log reports that precise DNS failure instead
           of Image Capture's unhelpful generic open-connection error. */
        snprintf(gTransport.address, sizeof(gTransport.address), "%s", bonjourName);
        logDiagnostic("OpenTCP deferred unresolved Bonjour service %s (%s) until scan start",
                      bonjourName, bonjourType);
    }
    snprintf(gTransport.bonjourName, sizeof(gTransport.bonjourName), "%s", bonjourName);
    snprintf(gTransport.bonjourType, sizeof(gTransport.bonjourType), "%s", bonjourType);
    gTransport.network = true; gTransport.state = kOpen;
    if (info) gTransport.deviceInfo = *info;
    gTransport.callbackDeviceNameVerified = info && info->name[0] != '\0';
    logDiagnostic("OpenTCP callback device name %s: %s", gTransport.callbackDeviceNameVerified ? "verified" : "missing",
                  gTransport.callbackDeviceNameVerified ? (const char *)info->name : "(none)");
    logDiagnostic("OpenTCP prepared network scanner at %s:%u (Bonjour name=%s type=%s)",
                  gTransport.address, gTransport.port,
                  gTransport.bonjourName[0] ? gTransport.bonjourName : "none",
                  gTransport.bonjourType[0] ? gTransport.bonjourType : "none");
    pthread_mutex_unlock(&gTransport.lock); logDiagnostic("OpenTCP return=%d", noErr); return noErr;
}
/* The bundled ScannerLLD reads an eight-byte response header, dispatches
   0x44 packets into its data pool, and stops when it receives a terminal
   0x53 status.  The decoder records the 0x44 payload size at byte 1 and its
   final-band flag at byte 5.  This native implementation preserves that
   framing instead of pretending that a successful settings exchange is an
   image.  It is UNVERIFIED until exercised against the physical Dell. */
static Boolean appendImageBytes(const UInt8 *bytes, size_t length) {
    if (!length) return true;
    if (length > kMaximumImageBytes - gTransport.imageLength) return false;
    size_t required = gTransport.imageLength + length;
    if (required > gTransport.imageCapacity) {
        size_t capacity = gTransport.imageCapacity ? gTransport.imageCapacity : 65536;
        while (capacity < required) capacity *= 2;
        UInt8 *expanded = realloc(gTransport.imageBytes, capacity);
        if (!expanded) return false;
        gTransport.imageBytes = expanded; gTransport.imageCapacity = capacity;
    }
    memcpy(gTransport.imageBytes + gTransport.imageLength, bytes, length);
    gTransport.imageLength += length;
    return true;
}
static UInt32 littleEndian32(const UInt8 *bytes) {
    return (UInt32)bytes[0] | ((UInt32)bytes[1] << 8) |
           ((UInt32)bytes[2] << 16) | ((UInt32)bytes[3] << 24);
}
static ICAError sendScannerNotificationWithDocumentName(CFStringRef type, ICAObject object,
                                                        const char *documentPath) {
    CFMutableDictionaryRef dictionary = CFDictionaryCreateMutable(kCFAllocatorDefault, 0,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!dictionary) {
        logDiagnostic("ICA notification dictionary allocation failed for object=%u", object);
        return memFullErr;
    }
    CFNumberRef number = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &object);
    if (number) {
        CFDictionarySetValue(dictionary, kICANotificationICAObjectKey, number);
        CFRelease(number);
    } else {
        logDiagnostic("ICA notification object-number allocation failed for object=%u", object);
        CFRelease(dictionary);
        return memFullErr;
    }
    CFDictionarySetValue(dictionary, kICANotificationTypeKey, type);
    CFStringRef documentName = NULL;
    if (documentPath && documentPath[0]) {
        documentName = CFStringCreateWithCString(kCFAllocatorDefault, documentPath,
                                                 kCFStringEncodingUTF8);
        if (!documentName) {
            logDiagnostic("ICA document-name notification allocation failed for path=%s", documentPath);
            CFRelease(dictionary);
            return memFullErr;
        }
        CFDictionarySetValue(dictionary, kICANotificationScannerDocumentNameKey, documentName);
    }
    ICASendNotificationPB notification = {0}; notification.notificationDictionary = dictionary;
    logPropertyListSummary("ICA event notification dictionary", dictionary);
    ICAError result = ICDSendNotification(&notification);
    logDiagnostic("ICA notification %s for object %u returned %d",
                  CFStringGetCStringPtr(type, kCFStringEncodingUTF8) ?: "scanner event", object, result);
    if (documentName) CFRelease(documentName);
    CFRelease(dictionary);
    return result;
}

static ICAError sendScannerNotification(CFStringRef type, ICAObject object) {
    return sendScannerNotificationWithDocumentName(type, object, NULL);
}

/* The preview notification contains the pixels directly; ICA is not required
   to call ReadFileData afterwards.  Keep an independent, cheap sanity check
   at this boundary so a successful notification result cannot be mistaken
   for proof that the capture was nonblank. */
static Boolean validateRGBImageBuffer(UInt32 width, UInt32 height, UInt32 bytesPerRow) {
    size_t expected = (size_t)bytesPerRow * height;
    if (!gTransport.imageBytes || width == 0 || height == 0 || bytesPerRow != width * 3 ||
        expected != gTransport.imageLength) {
        logDiagnostic("preview pixel validation failed: RGB dimensions=%ux%u rowBytes=%u expected=%zu actual=%zu buffer=%p",
                      width, height, bytesPerRow, expected, gTransport.imageLength, gTransport.imageBytes);
        return false;
    }
    UInt8 minimum[3] = {255, 255, 255}, maximum[3] = {0, 0, 0};
    for (size_t offset = 0; offset < gTransport.imageLength; ++offset) {
        UInt8 value = gTransport.imageBytes[offset];
        UInt32 channel = (UInt32)(offset % 3);
        if (value < minimum[channel]) minimum[channel] = value;
        if (value > maximum[channel]) maximum[channel] = value;
    }
    Boolean nonblank = minimum[0] != maximum[0] || minimum[1] != maximum[1] || minimum[2] != maximum[2];
    logDiagnostic("preview pixel validation: RGB %ux%u rowBytes=%u bytes=%zu R=%u..%u G=%u..%u B=%u..%u nonblank=%d",
                  width, height, bytesPerRow, gTransport.imageLength,
                  minimum[0], maximum[0], minimum[1], maximum[1], minimum[2], maximum[2],
                  nonblank);
    return nonblank;
}

static Boolean previewDiagnosticRequested(void) {
    CFPropertyListRef value = CFPreferencesCopyAppValue(kSavePreviewDiagnosticKey,
                                                        kScannerPreferencesDomain);
    Boolean requested = value && CFGetTypeID(value) == CFBooleanGetTypeID() &&
        CFBooleanGetValue((CFBooleanRef)value);
    if (value) CFRelease(value);
    return requested;
}

static Boolean writeAllFile(int fd, const UInt8 *bytes, size_t length, size_t *bytesWritten) {
    size_t total = 0;
    while (total < length) {
        ssize_t count = write(fd, bytes + total, length - total);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) {
            if (bytesWritten) *bytesWritten = total;
            if (count == 0) errno = EIO;
            return false;
        }
        total += (size_t)count;
    }
    if (bytesWritten) *bytesWritten = total;
    return true;
}

static Boolean writeDiagnosticFile(const char *path, const UInt8 *bytes, size_t length) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) {
        int openErrno = errno;
        logDiagnostic("preview diagnostic open failed: path=%s errno=%d (%s)",
                      path, openErrno, strerror(openErrno));
        return false;
    }
    size_t total = 0;
    Boolean written = writeAllFile(fd, bytes, length, &total);
    int writeErrno = written ? 0 : errno;
    if (!written)
        logDiagnostic("preview diagnostic write failed: path=%s after=%zu/%zu errno=%d (%s)",
                      path, total, length, writeErrno, strerror(writeErrno));
    int savedErrno = errno;
    (void)close(fd);
    errno = savedErrno;
    if (written)
        logDiagnostic("preview diagnostic file written: path=%s bytes=%zu mode=0600", path, total);
    return written;
}

/* PPM is intentionally used instead of a codec: the header describes the
   exact 8-bit RGB buffer passed to ICA, making it both a real decoded image
   and a zero-dependency diagnostic.  Paths and outcome only are logged. */
static void savePreviewDiagnosticIfRequested(UInt32 width, UInt32 height, UInt32 bytesPerRow) {
    if (!previewDiagnosticRequested()) return;
    char rawPath[PATH_MAX] = {0}, ppmPath[PATH_MAX] = {0}, header[96] = {0};
    unsigned long stamp = (unsigned long)time(NULL);
    snprintf(rawPath, sizeof(rawPath), "/private/tmp/dell-c1765-preview-%d-%lu.rgb", getpid(), stamp);
    snprintf(ppmPath, sizeof(ppmPath), "/private/tmp/dell-c1765-preview-%d-%lu.ppm", getpid(), stamp);
    int headerLength = snprintf(header, sizeof(header), "P6\n%u %u\n255\n", width, height);
    if (headerLength <= 0 || (size_t)headerLength >= sizeof(header)) {
        logDiagnostic("preview diagnostic header creation failed");
        return;
    }
    Boolean rawSaved = writeDiagnosticFile(rawPath, gTransport.imageBytes, gTransport.imageLength);
    int ppmFD = open(ppmPath, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    Boolean ppmSaved = false;
    if (ppmFD >= 0) {
        size_t headerBytes = 0, imageBytes = 0;
        ppmSaved = writeAllFile(ppmFD, (const UInt8 *)header, (size_t)headerLength,
                                &headerBytes) &&
            writeAllFile(ppmFD, gTransport.imageBytes, gTransport.imageLength,
                         &imageBytes);
        int writeErrno = ppmSaved ? 0 : errno;
        (void)close(ppmFD);
        logDiagnostic("PPM diagnostic payload write: path=%s header=%zu/%d image=%zu/%zu success=%d errno=%d (%s)",
                      ppmPath, headerBytes, headerLength, imageBytes,
                      gTransport.imageLength, ppmSaved, writeErrno,
                      writeErrno ? strerror(writeErrno) : "none");
    } else {
        int openErrno = errno;
        logDiagnostic("PPM diagnostic open failed: path=%s errno=%d (%s)",
                      ppmPath, openErrno, strerror(openErrno));
    }
    if (!rawSaved || !ppmSaved) {
        logDiagnostic("preview diagnostic save failed: raw=%d ppm=%d errno=%d", rawSaved, ppmSaved, errno);
        return;
    }
    logDiagnostic("preview diagnostic saved outside logs: raw=%s ppm=%s RGB=%ux%u rowBytes=%u bytes=%zu",
                  rawPath, ppmPath, width, height, bytesPerRow, gTransport.imageLength);
}

/* The original x86 path imports ICDAddImageInfoToNotificationDictionary for
   both data-bearing progress modes.  Keep the RGB allocation owned by the
   scan until ICA's synchronous reply returns.  The no-data mode carries only
   ScanProgressStatus. */
static ICAError sendImageBandNotification(UInt32 width, UInt32 height, UInt32 bytesPerRow,
                                          UInt32 startRow, UInt32 rows, const UInt8 *bytes) {
    UInt64 dataSize64 = (UInt64)rows * bytesPerRow;
    logDiagnostic("preview notification prepare: mode-data=%d mode-scan-data=%d no-data=%d target=%u format=RGB dimensions=%ux%u rowBytes=%u startRow=%u rows=%u payloadBytes=%llu buffer=%p",
                  gTransport.progressNotificationWithData,
                  gTransport.progressNotificationWithScanData,
                  gTransport.progressNotificationNoData,
                  gTransport.deviceInfo.icaObject, width, height, bytesPerRow,
                  startRow, rows, (unsigned long long)dataSize64, bytes);
    if (!width || !height || !rows || startRow >= height || rows > height - startRow ||
        dataSize64 > UINT32_MAX || !bytes || bytesPerRow != width * 3) {
        logDiagnostic("preview notification rejected invalid band geometry or buffer");
        return paramErr;
    }
    CFMutableDictionaryRef dictionary = CFDictionaryCreateMutable(kCFAllocatorDefault, 0,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!dictionary) {
        logDiagnostic("preview notification dictionary allocation failed");
        return memFullErr;
    }
    CFNumberRef object = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type,
                                        &gTransport.deviceInfo.icaObject);
    if (object) { CFDictionarySetValue(dictionary, kICANotificationICAObjectKey, object); CFRelease(object); }
    else logDiagnostic("preview notification object-number allocation failed: target=%u",
                       gTransport.deviceInfo.icaObject);
    CFDictionarySetValue(dictionary, kICANotificationTypeKey, kICANotificationTypeScanProgressStatus);
    const UInt32 dataSize = rows * bytesPerRow;
    UInt32 mode = 0;
    ICAError helper = noErr;
    if (gTransport.progressNotificationWithData) {
        mode = 1;
    } else if (gTransport.progressNotificationWithScanData) {
        mode = 2;
    } else if (gTransport.progressNotificationNoData) {
        mode = 3;
    }
    const char *helperName = "none";
    if (mode == 1 || mode == 2) {
        helperName = "ICDAddImageInfoToNotificationDictionary";
        helper = ICDAddImageInfoToNotificationDictionary(dictionary, width, height,
            bytesPerRow, startRow, rows, dataSize, (void *)bytes);
    } else if (mode == 3) {
        /* The original reports row geometry for raw-file delivery, with
           zero bytes and a null raster pointer in the progress event. */
        helperName = "ICDAddImageInfoToNotificationDictionary (geometry only)";
        helper = ICDAddImageInfoToNotificationDictionary(dictionary, width, height,
            bytesPerRow, startRow, rows, 0, NULL);
    }
    logDiagnostic("preview helper complete: mode=%u helper=%s return=%d dataSize=%u",
                  mode, helperName, helper, mode == 3 ? 0 : dataSize);
    logPropertyListSummary("preview notification dictionary after helper", dictionary);
    CFTypeRef imageInfo = CFDictionaryGetValue(dictionary, kICANotificationImageKey);
    if (imageInfo)
        logPropertyListSummary("preview image-info dictionary after helper", imageInfo);
    if (mode == 1 && helper == noErr) {
        CFDictionaryRef image = imageInfo && CFGetTypeID(imageInfo) == CFDictionaryGetTypeID()
            ? (CFDictionaryRef)imageInfo : NULL;
        const CFStringRef keys[] = {
            kICANotificationImageWidthKey, kICANotificationImageHeightKey,
            kICANotificationImageBytesPerRowKey, kICANotificationImageStartRowKey,
            kICANotificationImageNumberOfRowsKey, kICANotificationImageDataSizeKey
        };
        const UInt32 expected[] = { width, height, bytesPerRow, startRow, rows, dataSize };
        UInt32 actual[6];
        Boolean matches = image != NULL;
        for (size_t i = 0; i < sizeof(expected) / sizeof(expected[0]); ++i) {
            CFTypeRef value = image ? CFDictionaryGetValue(image, keys[i]) : NULL;
            SInt64 number = -1;
            Boolean numeric = value && CFGetTypeID(value) == CFNumberGetTypeID() &&
                CFNumberGetValue((CFNumberRef)value, kCFNumberSInt64Type, &number);
            actual[i] = numeric && number >= 0 && number < UINT32_MAX ? (UInt32)number : UINT32_MAX;
            if (actual[i] != expected[i]) matches = false;
        }
        CFTypeRef payload = image ? CFDictionaryGetValue(image, kICANotificationImageDataKey) : NULL;
        CFIndex length = payload && CFGetTypeID(payload) == CFDataGetTypeID()
            ? CFDataGetLength((CFDataRef)payload) : -1;
        matches = matches && length == (CFIndex)dataSize;
        logDiagnostic("overview ICA payload: generation=%u metadataMatches=%d actual=%ux%u stride=%u start=%u rows=%u declaredBytes=%u payloadBytes=%ld missingValue=%u",
                      gTransport.scanGeneration, matches, actual[0], actual[1], actual[2],
                      actual[3], actual[4], actual[5], (long)length, UINT32_MAX);
    }
    ICAError result = helper;
    if (helper == noErr && mode != 0) {
        ICASendNotificationPB pb = {0};
        pb.notificationDictionary = dictionary;
        logDiagnostic("preview notification sending: type=ScanProgressStatus target=%u mode=%u",
                      gTransport.deviceInfo.icaObject, mode);
        uint64_t sentAt = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        result = ICDSendNotificationAndWaitForReply(&pb);
        double replyMs = (clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - sentAt) / 1000000.0;
        logDiagnostic("preview notification reply received: target=%u mode=%u return=%d replyCode=%d elapsedMs=%.2f",
                      gTransport.deviceInfo.icaObject, mode, result, (SInt32)pb.replyCode, replyMs);
        if (result == noErr && (SInt32)pb.replyCode == userCanceledErr) {
            gTransport.cancelRequested = true;
            result = userCanceledErr;
        }
    } else if (helper != noErr) {
        logDiagnostic("preview notification not sent because image-info helper failed: mode=%u return=%d",
                      mode, helper);
    } else if (mode == 0) {
        logDiagnostic("preview notification not sent: no progress mode was negotiated");
    }
    logDiagnostic("progress delivered: mode=%u type=ScanProgressStatus target=scanner format=RGB dimensions=%ux%u stride=%u start-row=%u row-count=%u byte-count=%u payload=%s helper-return=%d notification-return=%d",
                  mode, width, height, bytesPerRow, startRow, rows,
                  mode == 3 ? 0 : dataSize, mode == 3 ? "none" : "RGB",
                  helper, result);
    CFRelease(dictionary);
    return result;
}

/* The original's maximum-band key defaults to 0x80000; use only complete
   rows and send one final short band when the terminal status arrives. */
static Boolean deliverAvailablePreviewBands(Boolean flushFinalPartialBand) {
    const UInt32 sourceWidth = gTransport.requestedImageWidth;
    const UInt32 sourceHeight = gTransport.requestedImageHeight;
    if (gTransport.progressNotificationWithData && gTransport.overviewWidth &&
        gTransport.overviewHeight && sourceWidth && sourceHeight && gTransport.imageBytes) {
        const UInt32 width = gTransport.overviewWidth, height = gTransport.overviewHeight;
        const size_t sourceStride = (size_t)sourceWidth * 3;
        const UInt32 stride = width * 3;
        UInt32 readyRows = (UInt32)(gTransport.imageLength / sourceStride);
        if (readyRows > sourceHeight) readyRows = sourceHeight;
        readyRows = (UInt32)((uint64_t)readyRows * height / sourceHeight);
        UInt32 rowsPerBand = gTransport.progressNotificationWithScanDataMaxBandSize / stride;
        if (!rowsPerBand) rowsPerBand = 1;
        /* Overview uses the image notification rather than the scan-data band
           contract. Try one complete raster to isolate receiver-side assembly.
           Bound the message and retain the band path for larger overviews. */
        if ((uint64_t)stride * height <= 2 * 1024 * 1024) {
            if (!flushFinalPartialBand) return true;
            rowsPerBand = height;
            logDiagnostic("overview single image: dimensions=%ux%u availableRows=%u bytes=%u",
                          width, height, readyRows, readyRows * stride);
        }
        while (gTransport.previewRowsDelivered < readyRows) {
            UInt32 start = gTransport.previewRowsDelivered;
            UInt32 rows = readyRows - start;
            if (rows < rowsPerBand && !flushFinalPartialBand) break;
            if (rows > rowsPerBand) rows = rowsPerBand;
            UInt8 *band = malloc((size_t)rows * stride);
            if (!band) return false;
            for (UInt32 row = 0; row < rows; ++row) {
                size_t y = (uint64_t)(start + row) * sourceHeight / height;
                const UInt8 *source = gTransport.imageBytes + y * sourceStride;
                for (UInt32 x = 0; x < width; ++x) {
                    size_t sx = (uint64_t)x * sourceWidth / width;
                    memcpy(band + (size_t)row * stride + x * 3, source + sx * 3, 3);
                }
            }
            ICAError result = sendImageBandNotification(width, height, stride, start, rows, band);
            free(band);
            if (result != noErr) return false;
            gTransport.previewRowsDelivered += rows;
        }
        return true;
    }
    const UInt32 width = sourceWidth, height = sourceHeight;
    const UInt32 bytesPerRow = width * 3;
    if (!width || !height || !bytesPerRow || !gTransport.imageBytes) return false;
    UInt32 readyRows = (UInt32)(gTransport.imageLength / bytesPerRow);
    if (readyRows > height) readyRows = height;
    UInt32 maxBandSize = gTransport.progressNotificationWithScanDataMaxBandSize ?
        gTransport.progressNotificationWithScanDataMaxBandSize :
        kDefaultProgressNotificationMaxBandSize;
    UInt32 rowsPerBand = maxBandSize / bytesPerRow;
    if (!rowsPerBand) rowsPerBand = 1;
    while (gTransport.previewRowsDelivered + rowsPerBand <= readyRows) {
        const UInt8 *band = gTransport.imageBytes +
            (size_t)gTransport.previewRowsDelivered * bytesPerRow;
        if (sendImageBandNotification(width, height, bytesPerRow,
                                      gTransport.previewRowsDelivered,
                                      rowsPerBand, band) != noErr) return false;
        gTransport.previewRowsDelivered += rowsPerBand;
    }
    if (flushFinalPartialBand && gTransport.previewRowsDelivered < readyRows) {
        UInt32 rows = readyRows - gTransport.previewRowsDelivered;
        const UInt8 *band = gTransport.imageBytes + (size_t)gTransport.previewRowsDelivered * bytesPerRow;
        if (sendImageBandNotification(width, height, bytesPerRow, gTransport.previewRowsDelivered,
                                      rows, band) != noErr) return false;
        gTransport.previewRowsDelivered += rows;
    }
    return true;
}
static void publishCompletedPage(void) {
    if (!gTransport.imageLength || gTransport.pagePublished) {
        logDiagnostic("page publication skipped: generation=%u pagePublished=%d frames=%u bytes=%zu",
                      gTransport.scanGeneration, gTransport.pagePublished,
                      gTransport.imageFrameCount, gTransport.imageLength);
        return;
    }
    const UInt32 components = 3, bitsPerComponent = 8, bitsPerPixel = 24;
    UInt32 width = gTransport.requestedImageWidth;
    UInt32 height = gTransport.requestedImageHeight;
    UInt32 bytesPerRow = width * components;
    size_t expectedLength = (size_t)bytesPerRow * height;
    if (!width || !height || expectedLength != gTransport.imageLength) {
        logDiagnostic("scan image geometry mismatch: format=RGB bpc=%u bpp=%u requested=%ux%u bytes/row=%u expected=%zu received=%zu frames=%u; page not published",
                      bitsPerComponent, bitsPerPixel, width, height, bytesPerRow, expectedLength,
                      gTransport.imageLength, gTransport.imageFrameCount);
        return;
    }
    gTransport.imageWidth = width; gTransport.imageHeight = height; gTransport.imageBytesPerRow = bytesPerRow;
    if (!validateRGBImageBuffer(width, height, bytesPerRow)) return;
    savePreviewDiagnosticIfRequested(width, height, bytesPerRow);
    if (!deliverAvailablePreviewBands(true)) {
        logDiagnostic("page publication skipped: final preview band delivery failed");
        return;
    }
    UInt32 previewHeight = gTransport.progressNotificationWithData && gTransport.overviewWidth &&
        gTransport.overviewHeight ? gTransport.overviewHeight : height;
    if (gTransport.previewRowsDelivered != previewHeight) {
        logDiagnostic("page publication skipped: preview bands incomplete: deliveredRows=%u expectedRows=%u",
                      gTransport.previewRowsDelivered, previewHeight);
        return;
    }
    /* The Intel driver skips child registration when neither a document
       folder nor no-data delivery was requested (0x10000bc69–0x10000bda3).
       A preview-only request ends with PageDone followed by ScanDone. */
    if (gTransport.progressNotificationWithData && !gTransport.progressNotificationNoData &&
        gTransport.overviewWidth && !gTransport.documentFolderPath[0]) {
        ICAError pageDone = sendScannerNotification(kICANotificationTypeScannerPageDone,
                                                   gTransport.deviceInfo.icaObject);
        gTransport.pagePublished = true;
        logDiagnostic("overview completed without file child: rows=%u pageDone=%d",
                      gTransport.previewRowsDelivered, pageDone);
        return;
    }
    CFStringRef imageType = CFSTR("public.tiff");
    const char *suffix = ".tiff";
    if (gTransport.progressNotificationNoData) {
        const struct {
            CFStringRef type;
            const char *suffix, *alias, *label, *identifier;
        } formats[] = {
            { CFSTR("public.jpeg"), ".jpg", "jpeg", "JPEG", "public.jpeg" },
            { CFSTR("public.heic"), ".heic", "heif", "HEIC", "public.heic" },
            { CFSTR("public.tiff"), ".tiff", "tif", "TIFF", "public.tiff" },
            { CFSTR("public.png"), ".png", "png", "PNG", "public.png" },
            { CFSTR("public.jpeg-2000"), ".jp2", "j2k", "JPEG 2000", "public.jpeg-2000" },
            { CFSTR("com.compuserve.gif"), ".gif", "gif", "GIF", "com.compuserve.gif" },
            { CFSTR("com.microsoft.bmp"), ".bmp", "bmp", "BMP", "com.microsoft.bmp" },
            { CFSTR("com.adobe.pdf"), ".pdf", "pdf", "PDF", "com.adobe.pdf" },
            { CFSTR("com.apple.ica.raw"), ".ica", "ica", "ICA RAW", "com.apple.ica.raw" },
        };
        const char *extension = gTransport.documentExtension;
        while (*extension == '.') ++extension;
        const char *format = gTransport.documentFormat;
        Boolean found = !*extension && !*format;
        for (size_t i = 0; i < sizeof(formats) / sizeof(formats[0]); ++i) {
            if (!strcasecmp(format, formats[i].identifier) || !strcasecmp(format, formats[i].label) ||
                !strcasecmp(extension, formats[i].suffix + 1) || !strcasecmp(extension, formats[i].alias) ||
                (!strcasecmp(format, "public.heif") && !strcmp(formats[i].suffix, ".heic"))) {
                imageType = formats[i].type;
                suffix = formats[i].suffix;
                found = true;
                break;
            }
        }
        logDiagnostic("document format selection: format=%s extension=%s selected=%s supported=%d",
                      format, extension, suffix, found);
        if (!found) {
            return;
        }
    }
    char encodedPath[PATH_MAX] = {0};
    size_t encodedLength = 0;
    if (!encodePageInFormat(gTransport.imageBytes, width, height, bytesPerRow, imageType,
                            suffix, encodedPath, sizeof(encodedPath), &encodedLength)) {
        logDiagnostic("page publication skipped: could not encode %s", suffix);
        return;
    }
    char documentPath[PATH_MAX] = {0};
    const char *documentName = NULL;
    if (gTransport.progressNotificationNoData) {
        if (!copyCompletedImageToOutput(encodedPath, suffix + 1,
                                        documentPath, sizeof(documentPath))) {
            /* Still publish the encoded temporary document path so Image
               Capture has an importable file handoff if its destination is
               unavailable; the diagnostic states that no destination copy
               was made. */
            strlcpy(documentPath, encodedPath, sizeof(documentPath));
            logDiagnostic("document scan destination write failed; handing off encoded image path=%s",
                          documentPath);
        }
        documentName = documentPath;
    }
    /* Original Image Capture no-data scans identify the completed document in
       ScannerPageDone. Image-bearing preview scans retain the bare event. */
    ICAError pageDoneResult = sendScannerNotificationWithDocumentName(
        kICANotificationTypeScannerPageDone, gTransport.deviceInfo.icaObject, documentName);
    logDiagnostic("page completion event result: object=%u document=%s return=%d",
                  gTransport.deviceInfo.icaObject, documentName ? "attached" : "none",
                  pageDoneResult);
    ScannerObjectInfo image = {0};
    /* ICA accepts the GetObjectInfo callback itself for an untyped child, but
       it will only allocate an ICAObject for a concrete file/image child.
       VirtualScanner hands ICDScannerNewObjectInfoCreated an image object;
       mirror its kICAFile/kICAFileImage descriptor rather than returning a
       geometry-only ScannerObjectInfo. */
    image.icaObjectInfo.objectType = kICAFile;
    image.icaObjectInfo.objectSubtype = kICAFileImage;
    /* ScannedImage's original initializer zero-initializes uniqueID and
       relies on the assigned ICA object ID to identify the child.  Keep the
       vendor uniqueID at zero; scanGeneration is only our internal lifetime
       key and belongs in ScanPage, not the ICA descriptor. */
    image.uniqueID = 0; image.dataSize = (UInt32)encodedLength;
    image.dataWidth = width; image.dataHeight = height;
    snprintf((char *)image.name, sizeof(image.name), "DellScan-%04u%s", gTransport.scanGeneration, suffix);
    populateImageCreationDate(&image);
    image.privateData = (Ptr)&gTransport;
    gTransport.imageInfo = image;
    /* ICDScannerNewObjectInfoCreated does not merely allocate an ID.  As the
       original VirtualScanner path shows, it synchronously calls our
       GetObjectInfo(parent, index, child) to obtain the child being
       registered, then writes the assigned ID through newICAObject.  The old
       code advertised an empty enumeration until pagePublished was true,
       which made this lookup return a zeroed child and therefore an object
       ID of zero. */
    gTransport.pageAvailable = true;
    gTransport.pageRegistrationInProgress = true;
    logDiagnostic("ICA registration child descriptor: object=%u type=0x%08x subtype=0x%08x uniqueID=%u name=%.31s creationDate=%.19s flags=0x%08x dataSize=%u dimensions=%ux%u privateData=%p",
                  gTransport.imageInfo.icaObject,
                  gTransport.imageInfo.icaObjectInfo.objectType,
                  gTransport.imageInfo.icaObjectInfo.objectSubtype,
                  gTransport.imageInfo.uniqueID, gTransport.imageInfo.name,
                  gTransport.imageInfo.creationDate, gTransport.imageInfo.flags,
                  gTransport.imageInfo.dataSize, gTransport.imageInfo.dataWidth,
                  gTransport.imageInfo.dataHeight, gTransport.imageInfo.privateData);
    ICAError created = ICDScannerNewObjectInfoCreated(&gTransport.deviceInfo, 0,
                                                       &gTransport.imageInfo.icaObject);
    gTransport.pageRegistrationInProgress = false;
    logDiagnostic("ICA registration assigned object: return=%d object=%u", created,
                  gTransport.imageInfo.icaObject);
    if (created != noErr || !gTransport.imageInfo.icaObject) {
        logDiagnostic("ICDScannerNewObjectInfoCreated did not register image: return=%d object=%u; page not published",
                      created, gTransport.imageInfo.icaObject);
        gTransport.pageAvailable = false;
        unlink(encodedPath);
        return;
    }
    logDiagnostic("object registered: ICA image object=%u after preview data delivery", gTransport.imageInfo.icaObject);
    gTransport.pagePublished = true;
    /* ObjectAdded may synchronously cause ICA to fetch the child.  Retain and
       publish the buffer before sending that notification so every data
       callback can resolve the exact registered object during the call. */
    ScanPage *page = calloc(1, sizeof(*page));
    if (!page) {
        logDiagnostic("published page could not be retained: generation=%u object=%u", gTransport.scanGeneration,
                      gTransport.imageInfo.icaObject);
        return;
    }
    page->info = gTransport.imageInfo;
    page->length = encodedLength;
    strlcpy(page->outputPath, encodedPath, sizeof(page->outputPath));
    page->width = width; page->height = height; page->bytesPerRow = bytesPerRow;
    page->frameCount = gTransport.imageFrameCount;
    page->generation = gTransport.scanGeneration;
    page->next = gTransport.completedPages;
    gTransport.completedPages = page;
    free(gTransport.imageBytes);
    gTransport.imageBytes = NULL;
    gTransport.imageLength = gTransport.imageCapacity = 0;
    logDiagnostic("image handoff retained before ObjectAdded: generation=%u object=%u type=0x%08x subtype=0x%08x uniqueID=%u dataSize=%u bytes=%zu",
                  page->generation, page->info.icaObject, page->info.icaObjectInfo.objectType,
                  page->info.icaObjectInfo.objectSubtype, page->info.uniqueID,
                  page->info.dataSize, page->length);
    ICAError objectAddedResult = sendScannerNotification(kICANotificationTypeObjectAdded,
                                                          page->info.icaObject);
    logDiagnostic("child ObjectAdded result: scanner=%u child=%u return=%d",
                  gTransport.deviceInfo.icaObject, page->info.icaObject, objectAddedResult);
    logDiagnostic("published RGB scan page: generation=%u object=%u %ux%u, %u bytes/row, %zu bytes, %u frame(s)",
                  page->generation, page->info.icaObject, width, height, bytesPerRow, page->length, page->frameCount);
}
static void *receiveScanFrames(void *unused) {
    (void)unused; UInt8 header[kDellFrameHeaderSize];
    Boolean completed = false;
    while (!gTransport.cancelRequested && readAll(gTransport.socketFD, header, sizeof(header), NULL)) {
        logDiagnostic("wire RX scan-frame header boundary=%zu bytes", sizeof(header));
        logBytes("Dell scan response header", header, sizeof(header));
        if (header[0] == kDellDataResponse) {
            UInt32 length = littleEndian32(header + 1);
            if (!length || length > kMaximumImageBytes - gTransport.imageLength) { logDiagnostic("invalid Dell data-frame length %u", length); break; }
            UInt8 *frame = malloc(length);
            if (!frame || !readAll(gTransport.socketFD, frame, length, NULL) || !appendImageBytes(frame, length)) {
                free(frame); logDiagnostic("failed to receive Dell data frame (%u bytes)", length); break;
            }
            ++gTransport.imageFrameCount;
            logDiagnostic("received Dell 0x44 image-data frame: header=8 payload=%u reserved=0x%02x frame=%u total=%zu", length, header[5], gTransport.imageFrameCount, gTransport.imageLength);
            free(frame);
            if (!deliverAvailablePreviewBands(false)) {
                logDiagnostic("failed to deliver an incremental RGB preview band; stopping scan transport");
                break;
            }
        } else if (header[0] == kDellStatusResponse) {
            logDiagnostic("received Dell terminal/status response: status=%u", header[1]);
            completed = header[1] == 0; break;
        } else { logDiagnostic("unexpected Dell response type 0x%02x", header[0]); break; }
    }
    if (completed && !gTransport.cancelRequested) publishCompletedPage();
    else if (!gTransport.cancelRequested)
        logDiagnostic("scan transport ended before a successful terminal status; no page published");
    pthread_mutex_lock(&gTransport.lock);
    ICAObject scannerObject = gTransport.deviceInfo.icaObject;
    Boolean pageComplete = completed && gTransport.pagePublished && !gTransport.cancelRequested;
    unlockScannerLocked();
    logDiagnostic("cleanly closing Dell TCP session after final 0x55/status exchange");
    closeSocketLocked();
    gTransport.readerRunning = false;
    if (gTransport.state == kScanning) gTransport.state = kInitialized;
    pthread_mutex_unlock(&gTransport.lock);
    if (scannerObject) {
        ICAError result = sendScannerNotification(pageComplete ? kICANotificationTypeScannerScanDone :
            kICANotificationTypeTransactionCanceled, scannerObject);
        logDiagnostic("scan terminal notification after transport cleanup: scanner=%u pageComplete=%d return=%d",
                      scannerObject, pageComplete, result);
    }
#ifdef DELL_REWRITE_CANDIDATE
    return pageComplete ? (void *)1 : NULL;
#else
    return NULL;
#endif
}
static ICAError closeDevice(ScannerObjectInfo *info) {
    logCallback("CloseDevice", info, NULL);
    /* ICADevices also dispatches CloseDevice for registered file children.
       Those closes release an image object; they do not end the scanner
       session.  Resetting here used to unlink every retained TIFF before the
       scanner itself closed, so preserve the backing page until the actual
       scanner/device teardown arrives. */
    if (info && info->icaObjectInfo.objectType == kICAFile) {
        logDiagnostic("CloseDevice ignored for file child: object=%u subtype=0x%08x; retaining completed scan pages",
                      info->icaObject, info->icaObjectInfo.objectSubtype);
        return noErr;
    }
    pthread_mutex_lock(&gTransport.lock);
    gTransport.cancelRequested = true;
    logStopReason("CloseDevice callback", 0);
    abortScanLocked();
    closeSocketLocked();
    resetLocked();
    pthread_mutex_unlock(&gTransport.lock);
    logDiagnostic("CloseDevice return=%d", noErr);
    return noErr;
}
static ICAError periodic(ScannerObjectInfo *info) { logCallback("PeriodicTask", info, NULL); logDiagnostic("PeriodicTask return=%d", noErr); return noErr; }

/* OpenTCP creates the virtual scanner.  It is the parent object used while
   Image Capture negotiates a session; it is not a scanned page.  The legacy
   callback delegates this early request to that virtual scanner and succeeds
   even before Scan has produced an image. */
static Boolean isVirtualScannerObject(const ScannerObjectInfo *info) {
    return info && info->icaObject != 0 &&
        info->icaObject == gTransport.deviceInfo.icaObject;
}

static Boolean isScannedImageObject(const ScannerObjectInfo *info) {
    return info && info->icaObject != 0 && findCompletedPage(info->icaObject) != NULL;
}

/* OpenTCP is called before ICA assigns its nonzero object number.  The first
   GetObjectInfo supplies that number (33554433 in the observed callback), so
   attach it to the virtual scanner instead of rejecting it as an image. */
static Boolean bindVirtualScannerObject(const ScannerObjectInfo *info) {
    if (!info || !info->icaObject) return false;
    pthread_mutex_lock(&gTransport.lock);
    Boolean bindable = gTransport.state >= kOpen &&
        gTransport.deviceInfo.icaObject == 0 && !gTransport.pagePublished;
    if (bindable) {
        gTransport.deviceInfo.icaObject = info->icaObject;
        gTransport.deviceInfo.icaObjectInfo = info->icaObjectInfo;
        logDiagnostic("GetObjectInfo bound ICA object=%u to OpenTCP virtual scanner", info->icaObject);
    }
    pthread_mutex_unlock(&gTransport.lock);
    return bindable;
}

/* GetObjectInfo's third argument is output-only, but log its address with all
   of the actual input fields.  In particular, index distinguishes an initial
   scanner enumeration from a later child/page request. */
static void logObjectInfoInputs(const ScannerObjectInfo *parent, UInt32 index,
                                const ScannerObjectInfo *child) {
    logDiagnostic("GetObjectInfo inputs: parent=%p object=%u type=0x%08x subtype=0x%08x uniqueID=%u deviceName=%.255s index=%u child=%p state=%s virtualObject=%u imageObject=%u pageAvailable=%d pagePublished=%d",
                  parent, parent ? parent->icaObject : 0,
                  parent ? parent->icaObjectInfo.objectType : 0,
                  parent ? parent->icaObjectInfo.objectSubtype : 0,
                  parent ? parent->uniqueID : 0,
                  parent ? (const char *)parent->name : "(none)", index, child,
                  stateName(gTransport.state), gTransport.deviceInfo.icaObject,
                  gTransport.imageInfo.icaObject, gTransport.pageAvailable,
                  gTransport.pagePublished);
}

static ICAError objectInfo(const ScannerObjectInfo *parent, UInt32 index, ScannerObjectInfo *child) {
    logObjectInfoInputs(parent, index, child);
    if (!parent || !child) {
        logDiagnostic("GetObjectInfo branch=invalid-input reason=%s return=%d",
                      !parent ? "NULL parent" : "NULL child output", paramErr);
        return paramErr;
    }
    if (index != 0) {
        /* Index 1 follows the successful index-0 enumeration in the current
           trace.  Keep the existing sentinel unchanged until the original
           VirtualScanner's enumeration behavior is compared directly. */
        logDiagnostic("GetObjectInfo branch=unsupported-index reason=index=%u after index-0 enumeration; preserving return=%d pending original-enumeration comparison",
                      index, paramErr);
        return paramErr;
    }

    /* The original callback delegates every scanner-object query to its
       VirtualScanner.  Before a page exists, that delegation is a successful
       empty enumeration--including Image Capture's repeated query for the
       same ICA object.  Do not turn a no-page condition into paramErr. */
    Boolean boundNow = bindVirtualScannerObject(parent);
    pthread_mutex_lock(&gTransport.lock);
    Boolean virtualScanner = isVirtualScannerObject(parent);
    Boolean registrationInProgress = gTransport.pageRegistrationInProgress;
    Boolean beforePage = gTransport.state >= kOpen && !gTransport.pagePublished &&
        !registrationInProgress;
    Boolean imageObject = isScannedImageObject(parent);
    /* During ICDScannerNewObjectInfoCreated, ICA asks for the child before it
       can assign an ICA object ID.  Return the prepared image object now;
       returning an empty child is interpreted as "no object" and yields ID 0. */
    if (registrationInProgress && virtualScanner && index == 0) {
        *child = gTransport.imageInfo;
        logDiagnostic("GetObjectInfo registration child: object=%u type=0x%08x subtype=0x%08x uniqueID=%u name=%.31s creationDate=%.19s flags=0x%08x dataSize=%u dimensions=%ux%u privateData=%p return=%d",
                      child->icaObject, child->icaObjectInfo.objectType,
                      child->icaObjectInfo.objectSubtype, child->uniqueID, child->name,
                      child->creationDate, child->flags, child->dataSize, child->dataWidth,
                      child->dataHeight, child->privateData, noErr);
        pthread_mutex_unlock(&gTransport.lock);
        return noErr;
    }
    if (boundNow || virtualScanner || (beforePage && !imageObject)) {
        memset(child, 0, sizeof(*child));
        if (gTransport.completedPages) {
            *child = gTransport.completedPages->info;
            logDiagnostic("GetObjectInfo branch=virtual-scanner-enumeration reason=published page object=%u return=%d",
                          child->icaObject, noErr);
        } else {
            const char *reason = boundNow ? "bound OpenTCP virtual scanner object" :
                virtualScanner ? "known virtual scanner object" :
                "pre-page repeated scanner-object query delegated to virtual scanner";
            logDiagnostic("GetObjectInfo branch=empty-scanner-enumeration reason=%s object=%u index=%u return=%d",
                          reason, parent->icaObject, index, noErr);
        }
        pthread_mutex_unlock(&gTransport.lock);
        return noErr;
    }

    /* A page object exists only after the reader publishes a completed image.
       This is the only object-query path where page availability is relevant. */
    if (imageObject) {
        ScanPage *page = findCompletedPage(parent->icaObject);
        if (!page) {
            logDiagnostic("GetObjectInfo branch=image-object reason=image requested before page publication return=%d", paramErr);
            pthread_mutex_unlock(&gTransport.lock);
            return paramErr;
        }
        *child = page->info;
        logDiagnostic("Image Capture follow-up object query: object=%u type=0x%08x subtype=0x%08x uniqueID=%u name=%.31s dataSize=%u dimensions=%ux%u privateData=%p return=%d",
                      child->icaObject, child->icaObjectInfo.objectType,
                      child->icaObjectInfo.objectSubtype, child->uniqueID, child->name,
                      child->dataSize, child->dataWidth, child->dataHeight,
                      child->privateData, noErr);
        pthread_mutex_unlock(&gTransport.lock);
        return noErr;
    }

    logDiagnostic("GetObjectInfo branch=unknown-object reason=object=%u virtualObject=%u imageObject=%u pagePublished=%d return=%d",
                  parent->icaObject, gTransport.deviceInfo.icaObject,
                  gTransport.imageInfo.icaObject, gTransport.pagePublished, paramErr);
    pthread_mutex_unlock(&gTransport.lock);
    return paramErr;
}
static ICAError properties(const ScannerObjectInfo *info, void *pb) { logCallback("GetPropertyData", info, pb); ICAError result = (!info || !pb) ? paramErr : ICDScannerGetStandardPropertyData(info, pb); logDiagnostic("GetPropertyData return=%d", result); return result; }
static ICAError setProperty(const ScannerObjectInfo *info, const void *pb) { logCallback("SetPropertyData", info, pb); logDiagnostic("SetPropertyData return=%d (read-only capabilities)", paramErr); return paramErr; }
static ICAError readFile(const ScannerObjectInfo *info, UInt32 type, Ptr buffer, UInt32 offset, UInt32 *length) {
    logDiagnostic("image data requested: ReadFileData object=%u type=0x%08x offset=%u requested=%u available=%d",
                  info ? info->icaObject : 0, type, offset, length ? *length : 0, gTransport.pageAvailable);
    /* ObjectAdded can synchronously trigger this callback, while CloseDevice
       can arrive on another ICA thread.  The original ScannedImage collection
       remains owned by VirtualScanner for the duration of a read; retain the
       native equivalent under the transport lock so resetLocked cannot unlink
       the temporary file or free its descriptor midway through fseek/fread. */
    pthread_mutex_lock(&gTransport.lock);
    ScanPage *page = info ? findCompletedPage(info->icaObject) : NULL;
    if (!info || !buffer || !length || type != kICS_FileData || !page) {
        logDiagnostic("ReadFileData rejected: object=%u type=0x%08x buffer=%p length=%p page=%p return=%d",
                      info ? info->icaObject : 0, type, buffer, length, page, paramErr);
        pthread_mutex_unlock(&gTransport.lock);
        return paramErr;
    }
    if (offset >= page->length) {
        *length = 0;
        logDiagnostic("ReadFileData EOF: object=%u offset=%u return=%d", info->icaObject, offset, noErr);
        pthread_mutex_unlock(&gTransport.lock);
        return noErr;
    }
    UInt32 copied = (UInt32)readPageBytes(page, buffer, offset, *length);
    *length = copied;
    if (!copied) {
        logDiagnostic("ReadFileData failed reading encoded TIFF: %s", strerror(errno));
        pthread_mutex_unlock(&gTransport.lock);
        return paramErr;
    }
    logDiagnostic("Image Capture image-data callback ReadFileData: object=%u type=0x%08x subtype=0x%08x delivered=%u offset=%u return=%d",
                  info->icaObject, info->icaObjectInfo.objectType, info->icaObjectInfo.objectSubtype,
                  copied, offset, noErr);
    pthread_mutex_unlock(&gTransport.lock);
    return noErr;
}
/* This is the pre-10.6 file callback in the ICA header, not an alias for the
   later WriteDataToFile variants.  The -11 binary registered only the later
   slots, so Image Capture had no callable legacy file-data entry point for a
   kICAFile/kICAFileImage child. */
static ICAError writeFileData(const ScannerObjectInfo *parent, const char *filename,
                              UInt32 type, Ptr buffer, UInt32 offset, UInt32 *length) {
    ScanPage *page = findCompletedPageForFile(parent, filename);
    logDiagnostic("image data requested: WriteFileData parent=%u type=0x%08x subtype=0x%08x filename=%s dataType=0x%08x offset=%u requested=%u pageObject=%u available=%d",
                  parent ? parent->icaObject : 0,
                  parent ? parent->icaObjectInfo.objectType : 0,
                  parent ? parent->icaObjectInfo.objectSubtype : 0,
                  filename ? filename : "(null)", type, offset, length ? *length : 0,
                  page ? page->info.icaObject : 0, page != NULL);
    if (!parent || !filename || !buffer || !length || type != kICS_FileData || !page) {
        logDiagnostic("WriteFileData rejected: parent=%u filename=%s buffer=%p length=%p page=%p return=%d",
                      parent ? parent->icaObject : 0, filename ? filename : "(null)",
                      buffer, length, page, paramErr);
        return paramErr;
    }
    if (offset >= page->length) {
        *length = 0;
        logDiagnostic("WriteFileData EOF: pageObject=%u offset=%u return=%d", page->info.icaObject, offset, noErr);
        return noErr;
    }
    UInt32 copied = (UInt32)readPageBytes(page, buffer, offset, *length);
    *length = copied;
    if (!copied) { logDiagnostic("WriteFileData failed reading encoded TIFF: %s", strerror(errno)); return paramErr; }
    logDiagnostic("Image Capture image-data callback WriteFileData: parent=%u pageObject=%u delivered=%u offset=%u return=%d",
                  parent->icaObject, page->info.icaObject, copied, offset, noErr);
    return noErr;
}
/* Newer Image Capture clients request scanner data through a file or file
   descriptor callback instead of repeatedly calling ReadFileData.  Serve the
   same completed frame buffer through every ICA data path. */
static ICAError writeDataToFile(const ScannerObjectInfo *info, FILE *file, UInt32 offset, long *length) {
    logDiagnostic("image data requested: WriteDataToFile object=%u type=0x%08x subtype=0x%08x offset=%u requested=%ld available=%d",
                  info ? info->icaObject : 0, info ? info->icaObjectInfo.objectType : 0,
                  info ? info->icaObjectInfo.objectSubtype : 0, offset, length ? *length : 0, gTransport.pageAvailable);
    ScanPage *page = info ? findCompletedPage(info->icaObject) : NULL;
    if (!info || !file || !length || !page || offset >= page->length) {
        logDiagnostic("WriteDataToFile rejected: object=%u page=%p return=%d", info ? info->icaObject : 0, page, paramErr);
        return paramErr;
    }
    size_t available = page->length - offset;
    size_t wanted = *length > 0 ? (size_t)*length : available;
    UInt8 *chunk = malloc(wanted < available ? wanted : available);
    size_t read = chunk ? readPageBytes(page, chunk, offset, wanted < available ? wanted : available) : 0;
    size_t written = read ? fwrite(chunk, 1, read, file) : 0;
    free(chunk);
    *length = (long)written;
    ICAError result = written ? noErr : paramErr;
    logDiagnostic("Image Capture image-data callback WriteDataToFile: object=%u delivered=%zu offset=%u return=%d",
                  info->icaObject, written, offset, result);
    return result;
}
static ICAError writeDataToFileDescriptor(const ScannerObjectInfo *info, int fd, UInt32 offset, long *length) {
    logDiagnostic("image data requested: WriteDataToFileDescriptor object=%u type=0x%08x subtype=0x%08x fd=%d offset=%u requested=%ld available=%d",
                  info ? info->icaObject : 0, info ? info->icaObjectInfo.objectType : 0,
                  info ? info->icaObjectInfo.objectSubtype : 0, fd, offset, length ? *length : 0, gTransport.pageAvailable);
    ScanPage *page = info ? findCompletedPage(info->icaObject) : NULL;
    if (!info || fd < 0 || !length || !page || offset >= page->length) {
        logDiagnostic("WriteDataToFileDescriptor rejected: object=%u page=%p return=%d", info ? info->icaObject : 0, page, paramErr);
        return paramErr;
    }
    size_t available = page->length - offset;
    size_t wanted = *length > 0 ? (size_t)*length : available;
    size_t count = wanted < available ? wanted : available;
    UInt8 *chunk = malloc(count);
    size_t read = chunk ? readPageBytes(page, chunk, offset, count) : 0;
    ssize_t written = read ? write(fd, chunk, read) : -1;
    free(chunk);
    if (written < 0) { logDiagnostic("WriteDataToFileDescriptor failed: %s", strerror(errno)); return paramErr; }
    *length = (long)written;
    logDiagnostic("Image Capture image-data callback WriteDataToFileDescriptor: object=%u delivered=%zd offset=%u return=%d",
                  info->icaObject, written, offset, noErr);
    return noErr;
}
static ICAError writeDataToFileDescriptor64(const ScannerObjectInfo *info, int fd) {
    logDiagnostic("image data requested: WriteDataToFileDescriptor64 object=%u type=0x%08x subtype=0x%08x fd=%d requested=complete available=%d",
                  info ? info->icaObject : 0, info ? info->icaObjectInfo.objectType : 0,
                  info ? info->icaObjectInfo.objectSubtype : 0, fd, gTransport.pageAvailable);
    ScanPage *page = info ? findCompletedPage(info->icaObject) : NULL;
    if (!info || fd < 0 || !page) {
        logDiagnostic("WriteDataToFileDescriptor64 rejected: object=%u page=%p return=%d", info ? info->icaObject : 0, page, paramErr);
        return paramErr;
    }
    int source = open(page->outputPath, O_RDONLY | O_CLOEXEC);
    if (source < 0) { logDiagnostic("WriteDataToFileDescriptor64 could not open TIFF: %s", strerror(errno)); return paramErr; }
    UInt8 chunk[64 * 1024];
    size_t offset = 0;
    for (;;) {
        ssize_t received = read(source, chunk, sizeof(chunk));
        if (received == 0) break;
        if (received < 0) { (void)close(source); return paramErr; }
        size_t sent = 0;
        while (sent < (size_t)received) {
            ssize_t written = write(fd, chunk + sent, (size_t)received - sent);
            if (written <= 0) { (void)close(source); logDiagnostic("WriteDataToFileDescriptor64 failed after %zu byte(s): %s", offset + sent, strerror(errno)); return paramErr; }
            sent += (size_t)written;
        }
        offset += (size_t)received;
    }
    (void)close(source);
    logDiagnostic("Image Capture image-data callback WriteDataToFileDescriptor64: object=%u delivered=%zu offset=0 return=%d",
                  info->icaObject, offset, noErr);
    return noErr;
}
static ICAError message(const ScannerObjectInfo *info, ICD_ScannerObjectSendMessagePB *pb, ICDCompletion completion) { logCallback("SendMessage", info, pb); logDiagnostic("SendMessage type=0x%08x connection=%u completion=%p", pb ? pb->message.messageType : 0, pb ? pb->connectionID : 0, completion); if (pb) pb->result = 0; logDiagnostic("SendMessage return=%d", noErr); return noErr; }
static ICAError addProperties(ScannerObjectInfo *info, CFMutableDictionaryRef dict) {
    logCallback("AddPropertiesToCFDictionary", info, dict); if (!info || !dict) { logDiagnostic("AddPropertiesToCFDictionary return=%d", paramErr); return paramErr; }
    /* ICA invokes this for a newly-added child as well as the virtual scanner.
       The original only adds auxiliary properties here; overwriting a child
       name with the device name corrupts the descriptor it just registered
       and prevents Image Capture from treating it as a fetchable image. */
    if (isScannedImageObject(info)) {
        logDiagnostic("AddPropertiesToCFDictionary preserving child descriptor: object=%u type=0x%08x subtype=0x%08x uniqueID=%u name=%.31s creationDate=%.19s dataSize=%u dimensions=%ux%u privateData=%p",
                      info->icaObject, info->icaObjectInfo.objectType,
                      info->icaObjectInfo.objectSubtype, info->uniqueID, info->name,
                      info->creationDate, info->dataSize, info->dataWidth,
                      info->dataHeight, info->privateData);
        /* kICAUserAssignedDeviceNameKey is a scanner property, despite its
           friendly name.  Adding it while ICA is constructing a kICAFile
           child makes the host replace the registered filename with the
           scanner name.  The original leaves a ScannedImage descriptor
           untouched in this callback, so return it unchanged. */
        logDiagnostic("AddPropertiesToCFDictionary returned child descriptor unchanged; entries=%ld",
                      CFDictionaryGetCount(dict));
        return noErr;
    } else {
        populateScannerObjectInfo(info, "AddPropertiesToCFDictionary");
    }
    /* VirtualScanner's AddProperties callback supplies auxiliary ICA
       properties; it does not inject ScannerProperties.plist or select a
       functional unit.  Keep the active-unit response exclusively in
       GetParameters, as the original wrapper does. */
    CFDictionarySetValue(dict, kICAUserAssignedDeviceNameKey, CFSTR("Dell C1765 - Apple Silicon Debug"));
    CFDictionarySetValue(dict, CFSTR("supportsICARawFileFormat"), kCFBooleanTrue);
    logDiagnostic("AddPropertiesToCFDictionary returned ICA auxiliary properties only; entries=%ld", CFDictionaryGetCount(dict)); return noErr;
}
static ICAError openSession(const ScannerObjectInfo *info, ICD_ScannerOpenSessionPB *pb) {
    logCallback("OpenSession", info, pb); logDiagnostic("OpenSession session=%u connection=%u", pb ? pb->sessionID : 0, pb ? pb->connectionID : 0); pthread_mutex_lock(&gTransport.lock);
    if (gTransport.state != kOpen) { logDiagnostic("OpenSession return=%d rejected state=%s", paramErr, stateName(gTransport.state)); pthread_mutex_unlock(&gTransport.lock); return paramErr; }
    gTransport.state = kSession; logDiagnostic("OpenSession return=%d state=%s", noErr, stateName(gTransport.state)); pthread_mutex_unlock(&gTransport.lock); return noErr;
}
static ICAError closeSession(const ScannerObjectInfo *info, ICD_ScannerCloseSessionPB *pb) {
    logCallback("CloseSession", info, pb); logDiagnostic("CloseSession session=%u connection=%u", pb ? pb->sessionID : 0, pb ? pb->connectionID : 0); pthread_mutex_lock(&gTransport.lock);
    if (gTransport.state == kScanning) { abortScanLocked(); unlockScannerLocked(); }
    if (gTransport.state == kWaking) {
        /* Start releases this mutex while it waits between wake probes.  A
           close at that point is cancellation, not a failed wake attempt. */
        logDiagnostic("CloseSession cancels connecting/waking scan");
        closeSocketLocked();
    }
    if (gTransport.state >= kSession) gTransport.state = kOpen;
    gTransport.cancelRequested = true; logStopReason("CloseSession callback", 0); pthread_mutex_unlock(&gTransport.lock); logDiagnostic("CloseSession return=%d", noErr); return noErr;
}
static ICAError initialize(const ScannerObjectInfo *info, ICD_ScannerInitializePB *pb) {
    logCallback("Initialize", info, pb); logDiagnostic("Initialize session=%u connection=%u", pb ? pb->sessionID : 0, pb ? pb->connectionID : 0); pthread_mutex_lock(&gTransport.lock);
    if (gTransport.state != kSession) { logDiagnostic("Initialize return=%d rejected state=%s", paramErr, stateName(gTransport.state)); pthread_mutex_unlock(&gTransport.lock); return paramErr; }
    gTransport.state = kInitialized; gTransport.initializeObserved = true;
    logDiagnostic("Initialize return=%d state=%s (callback sequence observed)", noErr, stateName(gTransport.state)); pthread_mutex_unlock(&gTransport.lock); return noErr;
}
static ICAError getParameters(const ScannerObjectInfo *info, ICD_ScannerGetParametersPB *pb) {
    logCallback("GetParameters", info, pb); logDiagnostic("GetParameters session=%u connection=%u dictionary=%p", pb ? pb->sessionID : 0, pb ? pb->connectionID : 0, pb ? pb->theDict : NULL);
    if (!pb || !pb->theDict) { logDiagnostic("GetParameters return=%d (NULL dictionary)", paramErr); return paramErr; }
    logPropertyListSummary("GetParameters input", pb->theDict);
    Boolean copiedOriginal = addSelectedFunctionalUnitParameters(pb->theDict);
    if (!copiedOriginal) {
        CFMutableDictionaryRef fallback = scannerUnitProperties(0);
        if (fallback) { CFDictionarySetValue(pb->theDict, CFSTR("device"), fallback); CFRelease(fallback); }
    }
    logPropertyListSummary("GetParameters output", pb->theDict);
    Boolean selectedUnitVisible = verifyGetParametersFunctionalUnit(pb->theDict);
    /* The original virtual scanner keeps this selection from its capability
       response; the following SetParameters request commonly contains only
       changed scan settings. */
    Boolean selectedUnitRetained = recordSelectedFunctionalUnit(pb->theDict, "GetParameters");
    logDiagnostic("GetParameters original-callback comparison: original delegates to VirtualScanner which returns the selected unit as top-level device; port source=%s selected-unit-visible=%d output-top-level-entries=%ld",
                  copiedOriginal ? "original selected ScannerProperties.plist unit" : "fallback selected-unit dictionary",
                  selectedUnitVisible, CFDictionaryGetCount(pb->theDict));
    logDiagnostic("GetParameters return=%d", noErr); return noErr;
}
static ICAError setParameters(const ScannerObjectInfo *info, ICD_ScannerSetParametersPB *pb) {
    logCallback("SetParameters", info, pb); logDiagnostic("SetParameters session=%u connection=%u dictionary=%p", pb ? pb->sessionID : 0, pb ? pb->connectionID : 0, pb ? pb->theDict : NULL); if (!pb) { logDiagnostic("SetParameters return=%d (NULL parameter block)", paramErr); return paramErr; }
    /* The original wrapper delegates this request to VirtualScanner, whose
       setter treats the scan dictionary as optional and returns success after
       applying only the keys it received.  An overview negotiation can send
       an empty update after GetParameters; do not turn that into paramErr. */
    if (pb->theDict) logPropertyListSummary("SetParameters input", pb->theDict);
    else logDiagnostic("SetParameters input has no dictionary; retaining negotiated functional unit and current scan settings");
    pthread_mutex_lock(&gTransport.lock);
    /* A second request arrived before the overview worker published its
       image. Its PDF settings must not change the running page's format. */
    if (gTransport.state == kWaking || gTransport.state == kScanning) {
        logDiagnostic("SetParameters rejected while scan generation=%u is active", gTransport.scanGeneration);
        pthread_mutex_unlock(&gTransport.lock);
        return fBsyErr;
    }
    Boolean ready = gTransport.state == kSession || gTransport.state == kInitialized;
    CFTypeRef selectionArea = pb->theDict
        ? CFDictionaryGetValue(pb->theDict, CFSTR("userScanArea")) : NULL;
    CFDictionaryRef area = selectionArea && CFGetTypeID(selectionArea) == CFDictionaryGetTypeID()
        ? (CFDictionaryRef)selectionArea : NULL;
    Boolean nestedSelection = area && CFDictionaryContainsKey(area, CFSTR("selectedFunctionalUnitType"));
    Boolean selectedUnit = recordSelectedFunctionalUnit(nestedSelection ? area : pb->theDict,
                                                         "SetParameters");
    if (nestedSelection && CFDictionaryGetCount(area) == 1) {
        /* Image Capture switches source independently of scan settings. */
        gTransport.setParametersObserved = false;
        pthread_mutex_unlock(&gTransport.lock);
        return selectedUnit ? noErr : paramErr;
    }
    CFTypeRef x = pb->theDict ? CFDictionaryGetValue(pb->theDict, CFSTR("XResolution")) : NULL;
    CFTypeRef y = pb->theDict ? CFDictionaryGetValue(pb->theDict, CFSTR("YResolution")) : NULL;
    CFTypeRef color = pb->theDict ? CFDictionaryGetValue(pb->theDict, CFSTR("ColorMode")) : NULL;
    if (x && CFGetTypeID(x) == CFNumberGetTypeID()) CFNumberGetValue(x, kCFNumberSInt16Type, &gTransport.xResolution);
    if (y && CFGetTypeID(y) == CFNumberGetTypeID()) CFNumberGetValue(y, kCFNumberSInt16Type, &gTransport.yResolution);
    if (color && CFGetTypeID(color) == CFStringGetTypeID()) {
        gTransport.colorMode = CFStringCompare(color, CFSTR("RGB"), 0) == kCFCompareEqualTo ? 2 : 0;
    }
    /* Image Capture nests its scan-mode switches inside userScanArea.  The
       original driver receives progressNotificationWithData there (for an
       overview); looking only at the SetParameters root silently missed it
       and made both overview and document scans use the same mode.  Prefer
       that nested scan dictionary, while retaining support for clients that
       send these keys at the root. */
    CFDictionaryRef progressOptions = pb->theDict;
    CFTypeRef scanAreaValue = pb->theDict ?
        CFDictionaryGetValue(pb->theDict, CFSTR("userScanArea")) : NULL;
    if (scanAreaValue && CFGetTypeID(scanAreaValue) == CFDictionaryGetTypeID()) {
        CFDictionaryRef scanArea = (CFDictionaryRef)scanAreaValue;
        logPropertyListSummary("SetParameters userScanArea", scanArea);
        Boolean nestedModesSupplied =
            CFDictionaryContainsKey(scanArea, CFSTR("progressNotificationWithData")) ||
            CFDictionaryContainsKey(scanArea, CFSTR("progressNotificationWithScanData")) ||
            CFDictionaryContainsKey(scanArea, CFSTR("progressNotificationNoData"));
        if (nestedModesSupplied) {
            progressOptions = scanArea;
        }
    }
    gTransport.overviewWidth = gTransport.overviewHeight = 0;
    if (scanAreaValue && CFGetTypeID(scanAreaValue) == CFDictionaryGetTypeID()) {
        CFDictionaryRef area = (CFDictionaryRef)scanAreaValue;
        CFTypeRef mode = CFDictionaryGetValue(area, CFSTR("scan mode"));
        if (mode && CFGetTypeID(mode) == CFStringGetTypeID() && CFEqual(mode, CFSTR("overview"))) {
            UInt32 width = dictionaryUnsigned32OrDefault(area, CFSTR("width"), 0);
            UInt32 height = dictionaryUnsigned32OrDefault(area, CFSTR("height"), 0);
            if (width && height && width <= 4096 && height <= 4096) {
                gTransport.overviewWidth = width;
                gTransport.overviewHeight = height;
                logDiagnostic("Image Capture requested overview dimensions=%ux%u", width, height);
            }
        }
    }
    CFDictionaryRef outputOptions = pb->theDict;
    if (scanAreaValue && CFGetTypeID(scanAreaValue) == CFDictionaryGetTypeID())
        outputOptions = (CFDictionaryRef)scanAreaValue;
    if (outputOptions) {
        CFTypeRef metadata = CFDictionaryGetValue(outputOptions, CFSTR("metadata"));
        if (metadata) logPropertyListSummary("SetParameters document metadata keys", metadata);
        CFDictionaryRef properties = metadata && CFGetTypeID(metadata) == CFDictionaryGetTypeID()
            ? (CFDictionaryRef)metadata : NULL;
        gTransport.documentDPI = dictionaryUnsigned32OrDefault(properties, CFSTR("DPIWidth"), 0);
        gTransport.documentOrientation = dictionaryUnsigned32OrDefault(properties, CFSTR("Orientation"), 1);
    }
    if (scanAreaValue) {
        gTransport.documentFolderPath[0] = '\0';
        gTransport.documentName[0] = '\0';
        gTransport.documentExtension[0] = '\0';
        gTransport.documentFormat[0] = '\0';
    }
    gTransport.colorSyncMode[0] = '\0';
    if (!copyDictionaryString(outputOptions, CFSTR("ColorSyncMode"), gTransport.colorSyncMode,
                              sizeof(gTransport.colorSyncMode)))
        copyDictionaryString(pb->theDict, CFSTR("ColorSyncMode"), gTransport.colorSyncMode,
                             sizeof(gTransport.colorSyncMode));
    Boolean folderUpdated = copyDictionaryStringWithAlias(outputOptions, pb->theDict,
        CFSTR("documentFolderPath"), CFSTR("document folder"),
        gTransport.documentFolderPath, sizeof(gTransport.documentFolderPath));
    Boolean nameUpdated = copyDictionaryStringWithAlias(outputOptions, pb->theDict,
        CFSTR("documentName"), CFSTR("document name"),
        gTransport.documentName, sizeof(gTransport.documentName));
    Boolean extensionUpdated = copyDictionaryStringWithAlias(outputOptions, pb->theDict,
        CFSTR("documentExtension"), CFSTR("document extension"),
        gTransport.documentExtension, sizeof(gTransport.documentExtension));
    Boolean formatUpdated = copyDictionaryStringWithAlias(outputOptions, pb->theDict,
        CFSTR("documentFormat"), CFSTR("document format"),
        gTransport.documentFormat, sizeof(gTransport.documentFormat));
    logDiagnostic("SetParameters output destination settings: folder=%s name=%s extension=%s format=%s updated=%d/%d/%d/%d",
        gTransport.documentFolderPath[0] ? "present" : "missing",
        gTransport.documentName[0] ? "present" : "missing",
        gTransport.documentExtension[0] ? "present" : "missing",
        gTransport.documentFormat[0] ? "present" : "missing",
        folderUpdated, nameUpdated, extensionUpdated, formatUpdated);
    /* These switches describe ICA progress delivery only; they must not
       affect Dell TCP framing or completed-page registration. */
    gTransport.progressNotificationWithData = dictionaryBoolean(progressOptions,
        CFSTR("progressNotificationWithData"));
    gTransport.progressNotificationWithScanData = dictionaryBoolean(progressOptions,
        CFSTR("progressNotificationWithScanData"));
    gTransport.progressNotificationNoData = dictionaryBoolean(progressOptions,
        CFSTR("progressNotificationNoData"));
    Boolean progressModeWasSupplied = progressOptions &&
        (CFDictionaryContainsKey(progressOptions, CFSTR("progressNotificationWithData")) ||
         CFDictionaryContainsKey(progressOptions, CFSTR("progressNotificationWithScanData")) ||
         CFDictionaryContainsKey(progressOptions, CFSTR("progressNotificationNoData")));
    if (!progressModeWasSupplied) {
        /* Current Image Capture sends only userScanArea in SetParameters.
           Treat absent progress-mode keys as an unspecified client preference
           and provide the expected live preview. Explicitly supplied false
           values still disable the corresponding progress mode. */
        gTransport.progressNotificationWithData = true;
        logDiagnostic("SetParameters omitted all progress-mode keys; defaulting to image-bearing ScanProgressStatus notifications");
    }
    gTransport.progressNotificationWithScanDataMaxBandSize =
        dictionaryUnsigned32OrDefault(progressOptions,
            CFSTR("progressNotificationWithScanDataMaxBandSize"),
            kDefaultProgressNotificationMaxBandSize);
    ICAError result = noErr;
    if (result == noErr) gTransport.setParametersObserved = true;
    logDiagnostic("SetParameters: state=%s ready=%d selected-unit=%d progress-options=%s x=%u y=%u color=%u source=%u progressNotificationWithData=%d progressNotificationWithScanData=%d progressNotificationNoData=%d progressNotificationWithScanDataMaxBandSize=%u", stateName(gTransport.state), ready, selectedUnit, progressOptions == scanAreaValue ? "userScanArea" : "root", gTransport.xResolution, gTransport.yResolution, gTransport.colorMode, gTransport.source, gTransport.progressNotificationWithData, gTransport.progressNotificationWithScanData, gTransport.progressNotificationNoData, gTransport.progressNotificationWithScanDataMaxBandSize);
    pthread_mutex_unlock(&gTransport.lock);
    logDiagnostic("SetParameters return=%d (optional settings accepted)", result); return result;
}
static ICAError status(const ScannerObjectInfo *info, ICD_ScannerStatusPB *pb) {
    logCallback("Status", info, pb); if (!pb) { logDiagnostic("Status return=%d (NULL pb)", paramErr); return paramErr; } pthread_mutex_lock(&gTransport.lock);
    pb->status = (gTransport.state == kWaking || gTransport.state == kScanning) ? 1 : 0; pthread_mutex_unlock(&gTransport.lock); logDiagnostic("Status return=%d status=%u", noErr, pb->status); return noErr;
}
static ICAError start(const ScannerObjectInfo *info, ICD_ScannerStartPB *pb) {
    logCallback("Start", info, pb); logDiagnostic("Start session=%u connection=%u", pb ? pb->sessionID : 0, pb ? pb->connectionID : 0); pthread_mutex_lock(&gTransport.lock);
    if ((gTransport.state != kSession && gTransport.state != kInitialized) || !gTransport.setParametersObserved) {
        logDiagnostic("StartScan rejected: callback sequence incomplete (state=%s Initialize=%d SetParameters=%d)",
                      stateName(gTransport.state), gTransport.initializeObserved, gTransport.setParametersObserved);
        logStopReason("Start rejected: incomplete callback sequence", 0); pthread_mutex_unlock(&gTransport.lock); return paramErr;
    }
    if (!gTransport.callbackDeviceNameVerified || !gTransport.callbackFunctionalUnitVerified) {
        logDiagnostic("StartScan rejected before network: callback trace incomplete (deviceName=%d functionalUnit=%d)",
                      gTransport.callbackDeviceNameVerified, gTransport.callbackFunctionalUnitVerified);
        logStopReason("Start rejected: incomplete callback trace", 0); pthread_mutex_unlock(&gTransport.lock); return paramErr;
    }
    /* A Start is a new ICA page lifecycle, even when it follows an overview.
       Completed pages live in completedPages until CloseDevice; only the
       active scan storage and its completion flags are reset here. */
    resetActivePageLocked();
    ++gTransport.scanGeneration;
    logDiagnostic("starting fresh scan page lifecycle: generation=%u frames=%u bytes=%zu pagePublished=%d",
                  gTransport.scanGeneration, gTransport.imageFrameCount,
                  gTransport.imageLength, gTransport.pagePublished);
    logDiagnostic("StartScan callback trace verified: GetParameters -> SetParameters -> %sStart; deviceName=%.255s functionalUnit=%d; proceeding to network",
                  gTransport.initializeObserved ? "Initialize -> " : "",
                  (const char *)gTransport.deviceInfo.name, (int)gTransport.selectedFunctionalUnit);
    /* Official sleep-mode order: connect on port 23010, lock (0x4c), then
       SetScanInfo (0x49) and image frames.  A 53 03 03 lock status closes
       the current TCP session.  The successful original-driver initialize
       trace has a further one-second quiet interval after the third TCP
       connection is established and before its successful 0x4c; preserve
       that observed wake-settling boundary rather than hammering the device
       with immediate reconnect/lock pairs. */
    if (gTransport.network) {
        Boolean started = false;
        Boolean cancelled = false;
        UInt32 attemptsMade = 0;
        closeSocketLocked();
        setVerifiedDellScanPortLocked("StartScan");
        gTransport.cancelRequested = false;
        gTransport.state = kWaking;
        logDiagnostic("scan state is connecting/waking; retrying 53 03 03 with close/reconnect for up to %u attempt(s)",
                      kSleepWakeRetryCount);
        for (UInt32 attempt = 0; attempt < kSleepWakeRetryCount; ++attempt) {
            if (gTransport.cancelRequested || gTransport.state != kWaking) { cancelled = true; break; }
            ++attemptsMade;
            logDiagnostic("Dell reconnect attempt %u/%u: opening fresh TCP connection to %s:%u",
                          attempt + 1, kSleepWakeRetryCount, gTransport.address, gTransport.port);
            if (connectTCP(gTransport.address, gTransport.port, kConnectTimeoutMilliseconds) != noErr) {
                logDiagnostic("Dell reconnect attempt %u/%u failed before lock", attempt + 1, kSleepWakeRetryCount);
                /* ScannerLLD retries the entire open/lock transaction, not
                   only a lock reply on an already-connected socket.  The
                   arm64-8 capture ends after the ninth SYN receives no
                   response; stopping here converts that transient wake
                   condition into Image Capture's overview-scan failure. */
                if (attempt + 1 < kSleepWakeRetryCount) {
                    logDiagnostic("Dell TCP open failed; waiting 1s before retrying the full transaction");
                    pthread_mutex_unlock(&gTransport.lock);
                    waitBeforeRetry(1);
                    pthread_mutex_lock(&gTransport.lock);
                    if (gTransport.cancelRequested || gTransport.state != kWaking) { cancelled = true; break; }
                    continue;
                }
                break;
            }
            if (attempt >= 2) {
                logDiagnostic("Dell reconnect attempt %u/%u: original trace settles this fresh TCP session for 1s before 0x4c",
                              attempt + 1, kSleepWakeRetryCount);
                pthread_mutex_unlock(&gTransport.lock);
                waitBeforeRetry(1);
                pthread_mutex_lock(&gTransport.lock);
                if (gTransport.cancelRequested || gTransport.state != kWaking) { cancelled = true; break; }
            }
            logDiagnostic("network lock attempt %u/%u for %s on fresh socket %d",
                          attempt + 1, kSleepWakeRetryCount, gTransport.address, gTransport.socketFD);
            DellCommandResult lockResult = exchangeSimpleCommandLocked(kLockScannerCommand);
            if (lockResult == kDellCommandAccepted) {
                logDiagnostic("Dell lock status=53 00: scanner ready; sending SetScanInfo 0x49");
                if (exchangeScanInfoLocked()) {
                    started = true;
                    logDiagnostic("Dell readiness confirmed; 0x49 accepted and awaiting 0x44 image frames through ICA");
                    break;
                }
                logDiagnostic("Dell returned 53 00 for lock but rejected or closed during 0x49 setup");
                break;
            }
            if (lockResult != kDellCommandRetryableWake) {
                logDiagnostic("Dell lock failed with non-retryable status; not reconnecting");
                break;
            }
            logDiagnostic("Dell status=53 03 03; closing socket %d before wake retry", gTransport.socketFD);
            closeSocketLocked();
            if (attempt + 1 < kSleepWakeRetryCount) {
                logDiagnostic("Dell socket closed; waiting 1s before fresh reconnect");
                /* Do not hold the ICA transport mutex during the delay:
                   Status can report connecting/waking and CloseSession can
                   cancel the wake operation promptly. */
                pthread_mutex_unlock(&gTransport.lock);
                waitBeforeRetry(1);
                pthread_mutex_lock(&gTransport.lock);
            }
        }
        if (!started) {
            if (gTransport.cancelRequested || cancelled || gTransport.state != kWaking) {
                logDiagnostic("network scan start cancelled while connecting/waking after %u lock attempt(s)", attemptsMade);
                logStopReason("wake retry cancelled by ICA", attemptsMade);
                pthread_mutex_unlock(&gTransport.lock); return noErr;
            }
            /* Preserve the ICA session so Image Capture can issue a fresh
               scan request after the printer has finished waking. */
            gTransport.cancelRequested = false;
            gTransport.state = kInitialized;
            closeSocketLocked();
            logDiagnostic("network scan start failed after %u lock attempt(s); keeping ICA session ready",
                          attemptsMade);
            logStopReason("wake retry exhausted or non-retryable lock response", attemptsMade);
            pthread_mutex_unlock(&gTransport.lock); return paramErr;
        }
    }
    gTransport.cancelRequested = false; gTransport.state = kScanning;
#ifdef DELL_REWRITE_CANDIDATE
    if (gTransport.network) {
        gTransport.readerRunning = true;
        pthread_mutex_unlock(&gTransport.lock);
        logDiagnostic("rewrite Start awaits acquisition and terminal notification using baseline Dell transport");
        Boolean complete = receiveScanFrames(NULL) != NULL;
        logDiagnostic("rewrite Start returning after acquisition: complete=%d", complete);
        return complete ? noErr : paramErr;
    }
#endif
    if (gTransport.network) {
        int readerError = pthread_create(&gTransport.reader, NULL, receiveScanFrames, NULL);
        if (readerError != 0) {
            logDiagnostic("could not start Dell data-packet reader: %d (%s)", readerError, strerror(readerError));
            abortScanLocked(); unlockScannerLocked(); closeSocketLocked();
            gTransport.state = kInitialized;
            logStopReason("data-packet reader creation failed", 0);
            pthread_mutex_unlock(&gTransport.lock); return paramErr;
        }
        pthread_detach(gTransport.reader);
        gTransport.readerRunning = true;
        logDiagnostic("direct Dell data-packet reader started");
    }
    logDiagnostic("scan state is now active (network=%d)", gTransport.network);
    pthread_mutex_unlock(&gTransport.lock); return noErr;
}
/* gICDScannerCallbackFunctions is storage owned by ICADevices.framework, not
   by the driver executable.  The legacy Dell module imports that symbol and
   populates it immediately before ICD_ScannerMain.  Defining a second copy in
   this binary leaves ICADevices' copy empty, so ICD_ScannerMain returns before
   it can dispatch OpenTCPIPDevice or any registration callback. */
static const ICD_scanner_callback_functions kDellScannerCallbackFunctions = {
    .f_ICD_ScannerOpenUSBDevice = openUSB, .f_ICD_ScannerOpenUSBDeviceWithIORegPath = openUSBPath,
    .f_ICD_ScannerCloseDevice = closeDevice, .f_ICD_ScannerPeriodicTask = periodic,
    .f_ICD_ScannerGetObjectInfo = objectInfo, .f_ICD_ScannerCleanup = closeDevice,
    .f_ICD_ScannerGetPropertyData = properties, .f_ICD_ScannerSetPropertyData = setProperty,
    /* The recovered x86 callback-table stores only ReadFileData at its
       file-data slot; WriteFileData and every later WriteDataToFile variant
       are explicitly NULL.  Advertising those later ABI entries changes the
       Image Capture handoff despite the same registered child descriptor. */
    .f_ICD_ScannerReadFileData = readFile,
    .f_ICD_ScannerSendMessage = message,
    .f_ICD_ScannerAddPropertiesToCFDictionary = addProperties, .f_ICD_ScannerOpenSession = openSession,
    .f_ICD_ScannerCloseSession = closeSession, .f_ICD_ScannerInitialize = initialize,
    .f_ICD_ScannerGetParameters = getParameters, .f_ICD_ScannerSetParameters = setParameters,
    .f_ICD_ScannerStatus = status, .f_ICD_ScannerStart = start, .f_ICD_ScannerOpenTCPIPDevice = openTCP,
};
int main(int argc, const char *argv[]) {
    gICDScannerCallbackFunctions = kDellScannerCallbackFunctions;
    logDiagnostic("registered ICA callback table with ICADevices: ReadFileData=%s WriteFileData=%s WriteDataToFile=%s WriteDataToFileDescriptor=%s WriteDataToFileDescriptor64=%s (original x86 ABI); entering ICD_ScannerMain (argc=%d)",
                  kDellScannerCallbackFunctions.f_ICD_ScannerReadFileData ? "set" : "NULL",
                  "NULL", "NULL", "NULL", "NULL", argc);
    int result = ICD_ScannerMain(argc, argv);
    logDiagnostic("ICD_ScannerMain returned: %d", result);
    logStopReason("ICD_ScannerMain returned", 0);
    return result;
}
