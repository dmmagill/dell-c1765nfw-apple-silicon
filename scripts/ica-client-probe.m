#import <Foundation/Foundation.h>
#import <ImageCaptureCore/ImageCaptureCore.h>

@interface ScannerProbe : NSObject <ICDeviceBrowserDelegate, ICScannerDeviceDelegate>
@property ICScannerDevice *scanner;
@property NSString *mode;
@property NSString *match;
@property NSURL *directory;
@property BOOL done;
@property int result;
@end

@implementation ScannerProbe
- (void)deviceBrowser:(ICDeviceBrowser *)browser didAddDevice:(ICDevice *)device moreComing:(BOOL)moreComing {
    NSLog(@"Discovered %@ (%@)", device.name, device.UUIDString);
    if (self.scanner || ![device isKindOfClass:ICScannerDevice.class] ||
        [device.name rangeOfString:self.match options:NSCaseInsensitiveSearch].location == NSNotFound) return;
    self.scanner = (ICScannerDevice *)device;
    device.delegate = self;
    [device requestOpenSession];
}
- (void)deviceBrowser:(ICDeviceBrowser *)browser didRemoveDevice:(ICDevice *)device moreGoing:(BOOL)moreGoing {
    if (device == self.scanner) { self.result = 1; self.done = YES; }
}
- (void)didRemoveDevice:(ICDevice *)device {
    if (device == self.scanner) { self.result = 1; self.done = YES; }
}
- (void)device:(ICDevice *)device didOpenSessionWithError:(NSError *)error {
    NSLog(@"Open session: %@", error ?: (id)@"OK");
    if (error) { self.result = 1; self.done = YES; }
}
- (void)device:(ICDevice *)device didCloseSessionWithError:(NSError *)error {
    if (error) NSLog(@"Close session: %@", error);
}
- (void)deviceDidBecomeReady:(ICDevice *)device {
    NSLog(@"Ready: %@", device.name);
    if ([self.mode isEqualToString:@"overview"]) {
        self.scanner.transferMode = ICScannerTransferModeMemoryBased;
        [self.scanner requestOverviewScan];
    } else {
        self.scanner.transferMode = ICScannerTransferModeFileBased;
        self.scanner.downloadsDirectory = self.directory;
        self.scanner.documentName = @"Dell ICA probe";
        self.scanner.documentUTI = @"com.adobe.pdf";
        [self.scanner requestScan];
    }
}
- (void)scannerDevice:(ICScannerDevice *)scanner didScanToBandData:(ICScannerBandData *)data {
    NSLog(@"App received band: %lux%lu stride=%lu start=%lu rows=%lu bytes=%lu",
          (unsigned long)data.fullImageWidth, (unsigned long)data.fullImageHeight,
          (unsigned long)data.bytesPerRow, (unsigned long)data.dataStartRow,
          (unsigned long)data.dataNumRows, (unsigned long)data.dataBuffer.length);
}
- (void)scannerDevice:(ICScannerDevice *)scanner didScanToURL:(NSURL *)url {
    NSNumber *size = nil;
    [url getResourceValue:&size forKey:NSURLFileSizeKey error:NULL];
    NSLog(@"App received file: %@ bytes=%@", url.path, size);
}
- (void)scannerDevice:(ICScannerDevice *)scanner didCompleteOverviewScanWithError:(NSError *)error {
    NSLog(@"Overview completed: %@", error ?: (id)@"OK");
    self.result = error ? 1 : 0; self.done = YES;
}
- (void)scannerDevice:(ICScannerDevice *)scanner didCompleteScanWithError:(NSError *)error {
    NSLog(@"Scan completed: %@", error ?: (id)@"OK");
    self.result = error ? 1 : 0; self.done = YES;
}
@end

int main(int argc, const char **argv) {
    @autoreleasepool {
        if (argc != 2 || (strcmp(argv[1], "overview") && strcmp(argv[1], "pdf"))) {
            fprintf(stderr, "Usage: ica-client-probe overview|pdf\n");
            return 2;
        }
        ScannerProbe *probe = [ScannerProbe new];
        probe.mode = @(argv[1]);
        probe.match = @"Apple Silicon Debug";
        if ([probe.mode isEqualToString:@"pdf"]) {
            probe.directory = [NSURL fileURLWithPath:[NSTemporaryDirectory()
                stringByAppendingPathComponent:NSUUID.UUID.UUIDString] isDirectory:YES];
            NSError *error = nil;
            if (![[NSFileManager defaultManager] createDirectoryAtURL:probe.directory
                withIntermediateDirectories:YES attributes:nil error:&error]) {
                NSLog(@"Could not create probe destination: %@", error);
                return 1;
            }
        }
        ICDeviceBrowser *browser = [ICDeviceBrowser new];
        browser.delegate = probe;
        browser.browsedDeviceTypeMask = ICDeviceTypeMaskScanner | ICDeviceLocationTypeMaskLocal |
            ICDeviceLocationTypeMaskShared | ICDeviceLocationTypeMaskBonjour;
        [browser start];
        NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:90];
        while (!probe.done && deadline.timeIntervalSinceNow > 0)
            [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.2]];
        if (!probe.done) {
            NSLog(@"Timed out waiting for %@", probe.scanner ? @"scan completion" : @"the Dell scanner");
            if (probe.scanner) [probe.scanner cancelScan];
        }
        [probe.scanner requestCloseSession];
        [browser stop];
        return probe.done ? probe.result : 1;
    }
}
