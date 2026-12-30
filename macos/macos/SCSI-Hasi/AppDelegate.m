
// SCSI-Hasi — Universal SCSI Bus Manager for macOS
// Copyright (C) 2026 Tom Conrads & Gemini
// Licensed under the GNU General Public License v3.0 (GPL-3.0)

#import "AppDelegate.h"
#import <IOKit/IOKitLib.h>
#import <IOKit/scsi/SCSITaskLib.h>
#import <DiskArbitration/DiskArbitration.h>
#import <ServiceManagement/ServiceManagement.h>
#import <objc/runtime.h>

@interface SCSIControllerItem : NSObject
@property (nonatomic, copy) NSString *title;
@property (nonatomic, copy) NSString *ioClass;
@property (nonatomic, assign) BOOL isParallel;
@property (nonatomic, strong) NSArray<NSDictionary *> *devices;
@end

@implementation SCSIControllerItem
@end

@interface AppDelegate () <NSOutlineViewDataSource, NSOutlineViewDelegate>
@property (nonatomic, strong) NSWindow *window;
@property (nonatomic, strong) NSPopUpButton *controllerPopup;
@property (nonatomic, strong) NSOutlineView *outlineView;
@property (nonatomic, strong) NSTextField *statusLabel;
@property (nonatomic, strong) NSProgressIndicator *progressBar;
@property (nonatomic, strong) NSButton *langDEBtn;
@property (nonatomic, strong) NSButton *langENBtn;
@property (nonatomic, strong) NSButton *mountBtn;
@property (nonatomic, strong) NSButton *unmountBtn;
@property (nonatomic, strong) NSButton *ejectBtn;
@property (nonatomic, strong) NSButton *partBtn;
@property (nonatomic, strong) NSButton *formatBtn;
@property (nonatomic, strong) NSButton *llFormatBtn;
@property (nonatomic, strong) NSButton *backupBtn;
@property (nonatomic, strong) NSButton *restoreBtn;
@property (nonatomic, strong) NSButton *speedBtn;
@property (nonatomic, strong) NSButton *resetBtn;
@property (nonatomic, strong) NSButton *scanBtn;
@property (nonatomic, strong) NSArray<SCSIControllerItem *> *controllers;
@property (nonatomic, assign) BOOL isGerman;
@property (nonatomic, assign) IONotificationPortRef notifyPort;
@property (nonatomic, assign) io_iterator_t addedIter;
@property (nonatomic, assign) io_iterator_t removedIter;
@property (nonatomic, strong) NSStatusItem *statusItem;
@property (nonatomic, strong) NSWindow *prefsWindow;
@property (nonatomic, assign) BOOL menuBarMode;
@property (nonatomic, strong) NSMutableDictionary<NSString *, NSDictionary *> *bsdCache;
@property (nonatomic, strong) NSButton *cancelJobBtn;
@property (nonatomic, assign) BOOL jobCancelRequested;
- (void)refreshControllers;
- (void)setControlsBusy:(BOOL)busy;
- (void)setControlsBusy:(BOOL)busy cancellable:(BOOL)cancellable;
@end

static void DeviceNotificationCallback(void *refCon, io_iterator_t iterator) {
    io_service_t obj = 0;
    while ((obj = IOIteratorNext(iterator)) != 0) {
        IOObjectRelease(obj);
    }
    AppDelegate *app = (__bridge AppDelegate *)refCon;
    dispatch_async(dispatch_get_main_queue(), ^{
        [app refreshControllers];
    });
}
static void DiskAppearedCallback(DADiskRef disk, void *context) {
    AppDelegate *app = (__bridge AppDelegate *)context;
    dispatch_async(dispatch_get_main_queue(), ^{
        [app refreshControllers];
    });
}


@implementation AppDelegate

- (void)applicationDidFinishLaunching:(NSNotification *)aNotification {
    self.isGerman = YES;
    self.bsdCache = [NSMutableDictionary dictionary];
    self.menuBarMode = [[NSUserDefaults standardUserDefaults] boolForKey:@"MenuBarMode"];
    [self setupUI];
    [self setupHotPlugNotifications];
    [self applyAppMode];
    if (self.menuBarMode) {
        [self.window orderOut:nil];
    }
    [self refreshControllers];
}


- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)sender {
    return !self.menuBarMode;
}

- (void)applyAppMode {
    if (self.menuBarMode) {
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        if (!self.statusItem) {
            self.statusItem = [[NSStatusBar systemStatusBar] statusItemWithLength:NSVariableStatusItemLength];
            NSImage *icon = [[NSApp applicationIconImage] copy];
            if (icon) {
                icon.size = NSMakeSize(22, 22);
                self.statusItem.button.image = icon;
            } else {
                self.statusItem.button.title = @"🐰";
            }
        }
        [self rebuildStatusBarMenu];
    } else {
        if (self.statusItem) {
            [[NSStatusBar systemStatusBar] removeStatusItem:self.statusItem];
            self.statusItem = nil;
        }
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        [NSApp activateIgnoringOtherApps:YES];
    }
}




- (void)rebuildStatusBarMenu {
    if (!self.statusItem) return;
    NSMenu *menu = [[NSMenu alloc] init];

    NSMenuItem *openItem = [[NSMenuItem alloc] initWithTitle:[self tr:@"SCSI-Hasi Fenster öffnen" en:@"Open SCSI-Hasi Window"]
                                                      action:@selector(showMainWindow:)
                                               keyEquivalent:@""];
    openItem.target = self;
    [menu addItem:openItem];
    [menu addItem:[NSMenuItem separatorItem]];

    NSMenuItem *scanItem = [[NSMenuItem alloc] initWithTitle:[self tr:@"SCSI-Bus neu scannen" en:@"Rescan SCSI Bus"]
                                                      action:@selector(rescanBusAction:)
                                               keyEquivalent:@""];
    scanItem.target = self;
    [menu addItem:scanItem];

    NSMenuItem *mountItem = [[NSMenuItem alloc] initWithTitle:@"Mount Volumes"
                                                       action:@selector(mountVolumesAction:)
                                                keyEquivalent:@""];
    mountItem.target = self;
    [menu addItem:mountItem];
    [menu addItem:[NSMenuItem separatorItem]];

    NSMenuItem *prefsItem = [[NSMenuItem alloc] initWithTitle:[self tr:@"Einstellungen..." en:@"Preferences..."]
                                                       action:@selector(showPreferencesWindow:)
                                                keyEquivalent:@""];
    prefsItem.target = self;
    [menu addItem:prefsItem];

    NSMenuItem *aboutItem = [[NSMenuItem alloc] initWithTitle:[self tr:@"Über SCSI-Hasi..." en:@"About SCSI-Hasi..."]
                                                       action:@selector(showAboutWindow:)
                                                keyEquivalent:@""];
    aboutItem.target = self;
    [menu addItem:aboutItem];
    [menu addItem:[NSMenuItem separatorItem]];

    NSMenuItem *quitItem = [[NSMenuItem alloc] initWithTitle:[self tr:@"SCSI-Hasi beenden" en:@"Quit SCSI-Hasi"]
                                                      action:@selector(terminate:)
                                               keyEquivalent:@""];
    [menu addItem:quitItem];

    self.statusItem.menu = menu;
}

- (void)showMainWindow:(id)sender {
    [NSApp activateIgnoringOtherApps:YES];
    [self.window makeKeyAndOrderFront:nil];
    [self refreshControllers];
}

- (NSString *)tr:(NSString *)de en:(NSString *)en {
    return self.isGerman ? de : en;
}

- (void)setupHotPlugNotifications {
    self.notifyPort = IONotificationPortCreate(0);
    if (!self.notifyPort) return;
    CFRunLoopSourceRef runLoopSource = IONotificationPortGetRunLoopSource(self.notifyPort);
    CFRunLoopAddSource(CFRunLoopGetCurrent(), runLoopSource, kCFRunLoopDefaultMode);
    
    IOServiceAddMatchingNotification(self.notifyPort, kIOMatchedNotification,
                                     IOServiceMatching("IOSCSIPeripheralDeviceNub"),
                                     DeviceNotificationCallback, (__bridge void *)self, &_addedIter);
    DeviceNotificationCallback((__bridge void *)self, _addedIter);
    
    IOServiceAddMatchingNotification(self.notifyPort, kIOTerminatedNotification,
                                     IOServiceMatching("IOSCSIPeripheralDeviceNub"),
                                     DeviceNotificationCallback, (__bridge void *)self, &_removedIter);
    DeviceNotificationCallback((__bridge void *)self, _removedIter);
    
    
    DASessionRef daSess = DASessionCreate(kCFAllocatorDefault);
    if (daSess) {
        DARegisterDiskAppearedCallback(daSess, NULL, DiskAppearedCallback, (__bridge void *)self);
        
        DASessionScheduleWithRunLoop(daSess, CFRunLoopGetCurrent(), kCFRunLoopDefaultMode);
        [[[NSWorkspace sharedWorkspace] notificationCenter] addObserverForName:NSWorkspaceDidMountNotification object:nil queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification *note) {
            [self refreshControllers];
        }];
        [[[NSWorkspace sharedWorkspace] notificationCenter] addObserverForName:NSWorkspaceDidUnmountNotification object:nil queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification *note) {
            [self refreshControllers];
        }];
    }

}
    
- (void)setupUI {
    NSRect frame = NSMakeRect(0, 0, 995, 575);
    self.window = [[NSWindow alloc] initWithContentRect:frame
                                              styleMask:(NSWindowStyleMaskTitled |
                                                         NSWindowStyleMaskClosable |
                                                         NSWindowStyleMaskMiniaturizable |
                                                         NSWindowStyleMaskResizable)
                                                backing:NSBackingStoreBuffered
                                                  defer:NO];
    self.window.releasedWhenClosed = NO;
    [self.window setTitle:@"SCSI-Hasi — Universal SCSI Bus Manager"];
    [self.window center];

    NSView *content = [self.window contentView];

    NSButton *iconBtn = [[NSButton alloc] initWithFrame:NSMakeRect(20, 521, 42, 42)];
    iconBtn.bordered = NO;
    iconBtn.image = [NSImage imageNamed:NSImageNameApplicationIcon] ?: [NSApp applicationIconImage];
    iconBtn.imageScaling = NSImageScaleProportionallyUpOrDown;
    iconBtn.target = self;
    iconBtn.action = @selector(showAboutWindow:);
    [content addSubview:iconBtn];

    NSTextField *titleLabel = [NSTextField labelWithString:@"SCSI-Hasi"];
    titleLabel.font = [NSFont fontWithName:@"Menlo-Bold" size:18] ?: [NSFont boldSystemFontOfSize:18];
    titleLabel.frame = NSMakeRect(70, 529, 125, 26);
    [content addSubview:titleLabel];

    self.controllerPopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(200, 528, 685, 28) pullsDown:NO];
    self.controllerPopup.target = self;
    self.controllerPopup.action = @selector(controllerChanged:);
    [content addSubview:self.controllerPopup];

    self.langDEBtn = [NSButton buttonWithTitle:@"🇩🇪" target:self action:@selector(switchToGerman:)];
    self.langDEBtn.frame = NSMakeRect(895, 526, 38, 30);
    [content addSubview:self.langDEBtn];

    self.langENBtn = [NSButton buttonWithTitle:@"🇬🇧" target:self action:@selector(switchToEnglish:)];
    self.langENBtn.frame = NSMakeRect(937, 526, 38, 30);
    [content addSubview:self.langENBtn];

    NSScrollView *scrollView = [[NSScrollView alloc] initWithFrame:NSMakeRect(20, 125, 955, 388)];
    scrollView.hasVerticalScroller = YES;
    scrollView.borderType = NSBezelBorder;

    self.outlineView = [[NSOutlineView alloc] initWithFrame:scrollView.bounds];
    self.outlineView.dataSource = self;
    self.outlineView.delegate = self;
    self.outlineView.usesAlternatingRowBackgroundColors = YES;
    self.outlineView.rowHeight = 22.0;
    self.outlineView.target = self;
    self.outlineView.doubleAction = @selector(showDeviceInspector:);

    NSArray *cols = @[
        @{@"id": @"id",     @"width": @95},
        @{@"id": @"vendor", @"width": @110},
        @{@"id": @"model",  @"width": @255},
        @{@"id": @"rev",    @"width": @55},
        @{@"id": @"type",   @"width": @150},
        @{@"id": @"bsd",    @"width": @215}
    ];
    for (NSDictionary *c in cols) {
        NSTableColumn *col = [[NSTableColumn alloc] initWithIdentifier:c[@"id"]];
        col.width = [c[@"width"] doubleValue];
        [self.outlineView addTableColumn:col];
    }
    self.outlineView.outlineTableColumn = self.outlineView.tableColumns[0];
    self.outlineView.columnAutoresizingStyle = NSTableViewUniformColumnAutoresizingStyle;
    scrollView.documentView = self.outlineView;
    [content addSubview:scrollView];

    self.mountBtn = [NSButton buttonWithTitle:@"" target:self action:@selector(mountVolumesAction:)];
    self.mountBtn.frame = NSMakeRect(20, 84, 130, 30);
    [content addSubview:self.mountBtn];

    self.unmountBtn = [NSButton buttonWithTitle:@"" target:self action:@selector(unmountSelectedAction:)];
    self.unmountBtn.frame = NSMakeRect(155, 84, 115, 30);
    [content addSubview:self.unmountBtn];

    self.ejectBtn = [NSButton buttonWithTitle:@"" target:self action:@selector(ejectSelectedAction:)];
    self.ejectBtn.frame = NSMakeRect(275, 84, 155, 30);
    [content addSubview:self.ejectBtn];

    self.resetBtn = [NSButton buttonWithTitle:@"" target:self action:@selector(resetAndScanAction:)];
    self.resetBtn.frame = NSMakeRect(740, 84, 115, 30);
    [content addSubview:self.resetBtn];

    self.scanBtn = [NSButton buttonWithTitle:@"" target:self action:@selector(rescanBusAction:)];
    self.scanBtn.frame = NSMakeRect(860, 84, 115, 30);
    self.scanBtn.keyEquivalent = @"\r";
    [content addSubview:self.scanBtn];

    self.partBtn = [NSButton buttonWithTitle:@"" target:self action:@selector(partitionSelectedAction:)];
    self.partBtn.frame = NSMakeRect(20, 48, 130, 30);
    [content addSubview:self.partBtn];

    self.formatBtn = [NSButton buttonWithTitle:@"" target:self action:@selector(formatSelectedAction:)];
    self.formatBtn.frame = NSMakeRect(155, 48, 130, 30);
    [content addSubview:self.formatBtn];

    self.llFormatBtn = [NSButton buttonWithTitle:@"" target:self action:@selector(lowLevelFormatAction:)];
    self.llFormatBtn.frame = NSMakeRect(290, 48, 150, 30);
    [content addSubview:self.llFormatBtn];

    self.backupBtn = [NSButton buttonWithTitle:@"" target:self action:@selector(backupImageAction:)];
    self.backupBtn.frame = NSMakeRect(590, 48, 115, 30);
    [content addSubview:self.backupBtn];

    self.restoreBtn = [NSButton buttonWithTitle:@"" target:self action:@selector(restoreImageAction:)];
    self.restoreBtn.frame = NSMakeRect(710, 48, 145, 30);
    [content addSubview:self.restoreBtn];

    self.speedBtn = [NSButton buttonWithTitle:@"" target:self action:@selector(speedTestAction:)];
    self.speedBtn.frame = NSMakeRect(860, 48, 115, 30);
    [content addSubview:self.speedBtn];

    self.statusLabel = [NSTextField labelWithString:@""];
    self.statusLabel.font = [NSFont systemFontOfSize:11];
    self.statusLabel.textColor = [NSColor secondaryLabelColor];
    self.statusLabel.frame = NSMakeRect(20, 16, 650, 20);
    [content addSubview:self.statusLabel];

    self.progressBar = [[NSProgressIndicator alloc] initWithFrame:NSMakeRect(680, 16, 185, 18)];
    self.progressBar.style = NSProgressIndicatorStyleBar;
    self.progressBar.indeterminate = YES;
    self.progressBar.hidden = YES;
    [content addSubview:self.progressBar];

    self.cancelJobBtn = [NSButton buttonWithTitle:[self tr:@"✕ Abbruch" en:@"✕ Cancel"] target:self action:@selector(cancelCurrentJobAction:)];
    self.cancelJobBtn.bezelStyle = NSBezelStyleRounded;
    self.cancelJobBtn.frame = NSMakeRect(872, 13, 103, 24);
    self.cancelJobBtn.hidden = YES;
    [content addSubview:self.cancelJobBtn];

    [self updateLocalization];
    [self.window makeKeyAndOrderFront:nil];
}

- (void)setControlsBusy:(BOOL)busy {
    [self setControlsBusy:busy cancellable:NO];
}

- (void)setControlsBusy:(BOOL)busy cancellable:(BOOL)cancellable {
    NSArray *btns = @[self.mountBtn, self.unmountBtn, self.ejectBtn, self.partBtn,
                      self.formatBtn, self.llFormatBtn, self.backupBtn, self.restoreBtn,
                      self.speedBtn, self.resetBtn, self.scanBtn];
    for (NSButton *b in btns) {
        b.enabled = !busy;
    }
    if (busy) {
        self.jobCancelRequested = NO;
        self.progressBar.hidden = NO;
        [self.progressBar startAnimation:nil];
        self.cancelJobBtn.hidden = NO;
        self.cancelJobBtn.enabled = cancellable;
    } else {
        [self.progressBar stopAnimation:nil];
        self.progressBar.hidden = YES;
        self.cancelJobBtn.hidden = YES;
        self.cancelJobBtn.enabled = NO;
    }
}

- (void)cancelCurrentJobAction:(id)sender {
    self.jobCancelRequested = YES;
    self.cancelJobBtn.enabled = NO;
    self.statusLabel.stringValue = [self tr:@"Breche laufenden Vorgang ab..." en:@"Cancelling running operation..."];
    [@"" writeToFile:@"/tmp/scsi_hasi_cancel" atomically:YES encoding:NSUTF8StringEncoding error:nil];
}

- (void)reprobeBSDMedia:(NSString *)bsdName {
    if (bsdName.length == 0) return;
    io_service_t media = IOServiceGetMatchingService(0, IOBSDNameMatching(0, 0, [bsdName UTF8String]));
    if (media != 0) {
        IOServiceRequestProbe(media, kIOServiceInteractionAllowed);
        IOObjectRelease(media);
    }
}

- (void)switchToGerman:(id)sender {
    self.isGerman = YES;
    [self updateLocalization];
    [self refreshControllers];
}

- (void)switchToEnglish:(id)sender {
    self.isGerman = NO;
    [self updateLocalization];
    [self refreshControllers];
}

- (void)updateLocalization {
    self.langDEBtn.bezelStyle = self.isGerman ? NSBezelStyleRounded : NSBezelStyleRecessed;
    self.langENBtn.bezelStyle = !self.isGerman ? NSBezelStyleRounded : NSBezelStyleRecessed;

    self.mountBtn.title    = [self tr:@"Mount Volumes" en:@"Mount Volumes"];
    self.unmountBtn.title  = [self tr:@"Unmount" en:@"Unmount"];
    self.ejectBtn.title    = [self tr:@"Eject / Spin-Down" en:@"Eject / Spin-Down"];
    self.partBtn.title     = [self tr:@"Partitionieren..." en:@"Partition..."];
    self.formatBtn.title   = [self tr:@"Formatieren..." en:@"Format..."];
    self.cancelJobBtn.title = [self tr:@"✕ Abbruch" en:@"✕ Cancel"];
    self.llFormatBtn.title = [self tr:@"LL-Format (00/04)..." en:@"LL-Format (00/04)..."];
    self.backupBtn.title   = [self tr:@"Backup .img" en:@"Backup .img"];
    self.restoreBtn.title  = [self tr:@"Restore .img/.hda" en:@"Restore .img/.hda"];
    self.speedBtn.title    = [self tr:@"Speed-Test" en:@"Speed Test"];
    self.resetBtn.title    = [self tr:@"Reset & Scan" en:@"Reset & Scan"];
    self.scanBtn.title     = [self tr:@"Rescan Bus" en:@"Rescan Bus"];

    NSArray *titles = self.isGerman
        ? @[@"ID", @"Hersteller", @"Modell / Gerät", @"Rev", @"Typ", @"BSD / Kapazität"]
        : @[@"ID", @"Vendor", @"Model / Device", @"Rev", @"Type", @"BSD / Capacity"];

    for (NSUInteger i = 0; i < self.outlineView.tableColumns.count && i < titles.count; i++) {
        self.outlineView.tableColumns[i].title = titles[i];
    }

    self.statusLabel.stringValue = [self tr:@"Bereit. Pfeil ▶ öffnet Partitionen · Doppelklick zeigt SCSI-Details."
                                         en:@"Ready. Arrow ▶ expands partitions · Double-click shows SCSI details."];
    [self rebuildMainMenu];
    [self rebuildStatusBarMenu];
}

- (void)rebuildMainMenu {
    NSMenu *mainMenu = [[NSMenu alloc] init];
    NSMenuItem *appMenuItem = [[NSMenuItem alloc] init];
    [mainMenu addItem:appMenuItem];

    NSMenu *appMenu = [[NSMenu alloc] initWithTitle:@"SCSI-Hasi"];
    NSMenuItem *aboutItem = [[NSMenuItem alloc] initWithTitle:[self tr:@"Über SCSI-Hasi..." en:@"About SCSI-Hasi..."]
                                                       action:@selector(showAboutWindow:)
                                                keyEquivalent:@""];
    aboutItem.target = self;
    [appMenu addItem:aboutItem];
    [appMenu addItem:[NSMenuItem separatorItem]];

    NSMenuItem *prefsItem = [[NSMenuItem alloc] initWithTitle:[self tr:@"Einstellungen..." en:@"Preferences..."]
                                                       action:@selector(showPreferencesWindow:)
                                                keyEquivalent:@","];
    prefsItem.target = self;
    [appMenu addItem:prefsItem];
    [appMenu addItem:[NSMenuItem separatorItem]];

    NSMenuItem *rescanItem = [[NSMenuItem alloc] initWithTitle:[self tr:@"SCSI-Bus neu scannen" en:@"Rescan SCSI Bus"]
                                                        action:@selector(rescanBusAction:)
                                                 keyEquivalent:@"r"];
    rescanItem.target = self;
    [appMenu addItem:rescanItem];
    [appMenu addItem:[NSMenuItem separatorItem]];

    NSMenuItem *quitItem = [[NSMenuItem alloc] initWithTitle:[self tr:@"SCSI-Hasi beenden" en:@"Quit SCSI-Hasi"]
                                                      action:@selector(terminate:)
                                               keyEquivalent:@"q"];
    [appMenu addItem:quitItem];

    [appMenuItem setSubmenu:appMenu];
    [NSApp setMainMenu:mainMenu];
}

- (NSDictionary *)selectedItemDict {
    NSInteger row = self.outlineView.selectedRow;
    id item = (row >= 0) ? [self.outlineView itemAtRow:row] : nil;
    if (![item isKindOfClass:[NSDictionary class]]) {
        NSInteger cIdx = self.controllerPopup.indexOfSelectedItem;
        if (cIdx >= 0 && cIdx < (NSInteger)self.controllers.count) {
            for (NSDictionary *d in self.controllers[cIdx].devices) {
                if ([d[@"present"] boolValue] && ![d[@"isInitiator"] boolValue]) { item = d; break; }
            }
        }
    }
    if (![item isKindOfClass:[NSDictionary class]]) return nil;
    NSDictionary *dict = (NSDictionary *)item;
    if (![dict[@"present"] boolValue] || [dict[@"isInitiator"] boolValue]) return nil;
    return dict;
}

- (void)controllerChanged:(id)sender {
    [self.outlineView reloadData];
}

- (void)rescanBusAction:(id)sender {
    self.statusLabel.stringValue = [self tr:@"Scanne SCSI-Busse..." en:@"Scanning SCSI buses..."];
    [self triggerProbeWithClear:NO];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.5 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        [self refreshControllers];
        self.statusLabel.stringValue = [self tr:@"Bus-Scan abgeschlossen." en:@"Bus scan completed."];
    });
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(3.5 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        [self refreshControllers];
    });
}

- (void)resetAndScanAction:(id)sender {
    self.statusLabel.stringValue = [self tr:@"Melde Volumes ab & setze SCSI-Targets zurück..." en:@"Unmounting volumes & resetting SCSI targets..."];
    [self setControlsBusy:YES];
    NSInteger cIdx = self.controllerPopup.indexOfSelectedItem;
    NSArray *devs = (cIdx >= 0 && cIdx < (NSInteger)self.controllers.count) ? [self.controllers[cIdx].devices copy] : @[];

    dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
        for (NSDictionary *d in devs) {
            NSString *bsd = d[@"wholeBSD"] ?: d[@"bsdName"];
            if ([d[@"present"] boolValue] && ![d[@"isInitiator"] boolValue] && bsd.length > 0) {
                NSTask *um = [[NSTask alloc] init];
                um.launchPath = @"/usr/sbin/diskutil";
                um.arguments = @[@"unmountDisk", @"force", [NSString stringWithFormat:@"/dev/%@", bsd]];
                [um launch];
                [um waitUntilExit];
            }
        }
        [NSThread sleepForTimeInterval:1.0];
        dispatch_async(dispatch_get_main_queue(), ^{
            [self triggerProbeWithClear:NO];
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.8 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                [self triggerProbeWithClear:NO];
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(2.5 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                    [self refreshControllers];
                    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(2.5 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                        [self refreshControllers];
                        [self setControlsBusy:NO];
                        self.statusLabel.stringValue = [self tr:@"Reset & Scan abgeschlossen." en:@"Reset & scan completed."];
                    });
                });
            });
        });
    });
}




- (void)mountVolumesAction:(id)sender {
    NSDictionary *sel = [self selectedItemDict];
    NSString *selBSD = sel[@"bsdName"];
    if (sel && [sel[@"isPartition"] boolValue] && selBSD.length > 0) {
        NSString *mName = sel[@"model"] ?: @"";
        NSString *vName = sel[@"vendor"] ?: @"";
        if ([mName localizedCaseInsensitiveContainsString:@"EFI"] || [vName localizedCaseInsensitiveContainsString:@"C12A7328"]) {
            self.statusLabel.stringValue = [NSString stringWithFormat:
                [self tr:@"%@ ist eine versteckte EFI-Systempartition (nicht für den Finder bestimmt)."
                      en:@"%@ is a hidden EFI System Partition (not meant to be mounted in Finder)."], selBSD];
            return;
        }
        [self runDiskutilArgs:@[@"mount", [NSString stringWithFormat:@"/dev/%@", selBSD]]
                   statusBusy:[NSString stringWithFormat:[self tr:@"Mounte %@..." en:@"Mounting %@..."], selBSD]
                   statusDone:[NSString stringWithFormat:[self tr:@"%@ gemountet." en:@"%@ mounted."], selBSD]];
        return;
    }

    self.statusLabel.stringValue = [self tr:@"Suche ungemountete Volumes..." en:@"Mounting unmounted volumes..."];
    DASessionRef session = DASessionCreate(kCFAllocatorDefault);
    if (!session) return;

    io_iterator_t iter = 0;
    if (IOServiceGetMatchingServices(0, IOServiceMatching("IOMedia"), &iter) == KERN_SUCCESS) {
        io_service_t media = 0;
        int count = 0;
        while ((media = IOIteratorNext(iter)) != 0) {
            CFBooleanRef leaf = IORegistryEntryCreateCFProperty(media, CFSTR("Leaf"), kCFAllocatorDefault, 0);
            CFBooleanRef whole = IORegistryEntryCreateCFProperty(media, CFSTR("Whole"), kCFAllocatorDefault, 0);
            BOOL isLeaf = (leaf && CFBooleanGetValue(leaf));
            BOOL isWhole = (whole && CFBooleanGetValue(whole));
            if (leaf) CFRelease(leaf);
            if (whole) CFRelease(whole);

            if (isLeaf && !isWhole) {
                DADiskRef disk = DADiskCreateFromIOMedia(kCFAllocatorDefault, session, media);
                if (disk) {
                    DADiskMount(disk, NULL, kDADiskMountOptionDefault, NULL, NULL);
                    CFRelease(disk);
                    count++;
                }
            }
            IOObjectRelease(media);
        }
        IOObjectRelease(iter);
        self.statusLabel.stringValue = [NSString stringWithFormat:[self tr:@"Mount-Trigger für %d Partition(en) gesendet."
                                                                        en:@"Sent mount trigger for %d partition(s)."], count];
    }
    CFRelease(session);

    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(2.5 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        [self refreshControllers];
    });
}

- (void)unmountSelectedAction:(id)sender {
    NSDictionary *dev = [self selectedItemDict];
    NSString *bsdName = dev[@"bsdName"];
    if (!dev || bsdName.length == 0) {
        self.statusLabel.stringValue = [self tr:@"Bitte zuerst ein Laufwerk oder eine Partition auswählen."
                                             en:@"Please select a drive or partition first."];
        return;
    }

    NSString *devPath = [NSString stringWithFormat:@"/dev/%@", bsdName];
    NSString *verb = [dev[@"isPartition"] boolValue] ? @"unmount" : @"unmountDisk";
    [self runDiskutilArgs:@[verb, @"force", devPath]
               statusBusy:[NSString stringWithFormat:[self tr:@"Melde %@ ab (Unmount)..." en:@"Unmounting %@..."], bsdName]
               statusDone:[NSString stringWithFormat:[self tr:@"%@ abgemeldet (bereit zum Ausschalten)." en:@"%@ unmounted (safe to power off)."], bsdName]];
}

- (void)ejectSelectedAction:(id)sender {
    NSDictionary *dev = [self selectedItemDict];
    NSString *bsdName = dev[@"bsdName"];
    if (!dev || bsdName.length == 0) {
        self.statusLabel.stringValue = [self tr:@"Bitte zuerst ein Laufwerk auswählen."
                                             en:@"Please select a drive first."];
        return;
    }

    NSString *wholeBSD = dev[@"wholeBSD"] ?: bsdName;
    NSString *typeStr = dev[@"type"] ?: @"";
    BOOL isRemovable = ([typeStr containsString:@"CD"] || [typeStr containsString:@"Optical"] || [typeStr containsString:@"Tape"]);

    [self setControlsBusy:YES];
    self.statusLabel.stringValue = [NSString stringWithFormat:[self tr:@"Sende Eject / Spin-Down an %@..." en:@"Sending Eject / Spin-Down to %@..."], wholeBSD];

    dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
        NSTask *unmount = [[NSTask alloc] init];
        unmount.launchPath = @"/usr/sbin/diskutil";
        unmount.arguments = @[@"unmountDisk", @"force", [NSString stringWithFormat:@"/dev/%@", wholeBSD]];
        [unmount launch];
        [unmount waitUntilExit];

        [self sendStartStopUnitToBSD:wholeBSD eject:isRemovable];

        if (isRemovable) {
            NSTask *eject = [[NSTask alloc] init];
            eject.launchPath = @"/usr/sbin/diskutil";
            eject.arguments = @[@"eject", [NSString stringWithFormat:@"/dev/%@", wholeBSD]];
            [eject launch];
            [eject waitUntilExit];
        }

        dispatch_async(dispatch_get_main_queue(), ^{
            [self setControlsBusy:NO];
            self.statusLabel.stringValue = [NSString stringWithFormat:[self tr:@"%@ abgemeldet & Spindel gestoppt (Spin-Down / Eject OK)."
                                                                            en:@"%@ unmounted & spun down (Spin-Down / Eject OK)."], wholeBSD];
        });
    });
}
- (NSDictionary<NSString *, NSString *> *)availableFilesystemTools {
    NSMutableDictionary *tools = [NSMutableDictionary dictionary];
    NSArray *prefixes = @[@"/opt/homebrew/sbin", @"/opt/homebrew/bin", @"/usr/local/sbin", @"/usr/local/bin"];
    NSDictionary *bins = @{
        @"ext2": @"mkfs.ext2", @"ext3": @"mkfs.ext3", @"ext4": @"mkfs.ext4",
        @"reiserfs": @"mkfs.reiserfs", @"xfs": @"mkfs.xfs", @"btrfs": @"mkfs.btrfs"
    };
    NSFileManager *fm = [NSFileManager defaultManager];
    for (NSString *key in bins) {
        for (NSString *dir in prefixes) {
            NSString *full = [dir stringByAppendingPathComponent:bins[key]];
            if ([fm isExecutableFileAtPath:full]) {
                tools[key] = full;
                break;
            }
        }
    }
    return tools;
}

- (NSArray<NSString *> *)supportedFilesystemMenuTitles {
    NSMutableArray *list = [@[
        @"HFS+ (Mac OS Extended)",
        @"JHFS+ (Mac OS Extended Journaled)",
        @"APFS",
        @"MS-DOS (FAT32)",
        @"ExFAT"
    ] mutableCopy];
    NSDictionary *linux = [self availableFilesystemTools];
    for (NSString *fs in @[@"ext2", @"ext3", @"ext4", @"reiserfs", @"xfs", @"btrfs"]) {
        if (linux[fs]) {
            [list addObject:[NSString stringWithFormat:@"Linux %@ (%@)", [fs uppercaseString], linux[fs]]];
        } else {
            [list addObject:[NSString stringWithFormat:@"Linux %@ (via Homebrew mkfs.%@)", [fs uppercaseString], fs]];
        }
    }
    return list;
}

- (NSImage *)retroHardwareIconForType:(NSInteger)type {
    NSImage *img = [[NSImage alloc] initWithSize:NSMakeSize(256, 256)];
    [img lockFocus];
    if (type == 2) { // Classic SCSI Festplatte
        [[NSColor colorWithCalibratedWhite:0.78 alpha:1.0] setFill];
        [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(28, 48, 200, 140) xRadius:16 yRadius:16] fill];
        [[NSColor colorWithCalibratedWhite:0.35 alpha:1.0] setFill];
        [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(46, 86, 164, 24) xRadius:6 yRadius:6] fill];
        [[NSColor systemGreenColor] setFill];
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(56, 62, 16, 16)] fill];
    } else if (type == 3) { // SyQuest / Zip Cartridge
        [[NSColor colorWithCalibratedRed:0.95 green:0.55 blue:0.12 alpha:1.0] setFill];
        [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(34, 34, 188, 188) xRadius:18 yRadius:18] fill];
        [[NSColor colorWithCalibratedWhite:0.92 alpha:1.0] setFill];
        [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(62, 128, 132, 74) xRadius:8 yRadius:8] fill];
        [[NSColor colorWithCalibratedWhite:0.25 alpha:1.0] setFill];
        [[NSBezierPath bezierPathWithRect:NSMakeRect(68, 34, 120, 46)] fill];
    } else { // CD-ROM / Optical Scheibe
        [[[NSGradient alloc] initWithColors:@[[NSColor colorWithCalibratedWhite:0.88 alpha:1.0],
                                              [NSColor colorWithCalibratedRed:0.65 green:0.82 blue:0.98 alpha:1.0],
                                              [NSColor colorWithCalibratedWhite:0.92 alpha:1.0]]]
         drawInBezierPath:[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(24, 24, 208, 208)] angle:45.0];
        [[NSColor windowBackgroundColor] setFill];
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(102, 102, 52, 52)] fill];
    }
    [img unlockFocus];
    return img;
}

- (void)selectCustomVolumeIconForTag:(NSInteger)tag {
    if (tag == 0) {
        [[NSUserDefaults standardUserDefaults] removeObjectForKey:@"NextVolumeIconData"];
        [[NSUserDefaults standardUserDefaults] setInteger:0 forKey:@"NextVolumeIconMode"];
    } else if (tag == 1) {
        [[NSUserDefaults standardUserDefaults] setInteger:1 forKey:@"NextVolumeIconMode"];
    } else if (tag >= 2 && tag <= 4) {
        NSImage *retro = [self retroHardwareIconForType:tag];
        [[NSUserDefaults standardUserDefaults] setObject:[retro TIFFRepresentation] forKey:@"NextVolumeIconData"];
        [[NSUserDefaults standardUserDefaults] setInteger:2 forKey:@"NextVolumeIconMode"];
    } else if (tag == 5) {
        NSOpenPanel *op = [NSOpenPanel openPanel];
        op.canChooseFiles = YES;
        op.canChooseDirectories = NO;
        op.message = [self tr:@"Wähle ein Icon (.icns / .png / .jpg) für das Volume:" en:@"Choose an icon (.icns / .png / .jpg) for the volume:"];
        if ([op runModal] == NSModalResponseOK && op.URL) {
            NSImage *img = [[NSImage alloc] initWithContentsOfURL:op.URL];
            if (img) {
                [[NSUserDefaults standardUserDefaults] setObject:[img TIFFRepresentation] forKey:@"NextVolumeIconData"];
                [[NSUserDefaults standardUserDefaults] setInteger:2 forKey:@"NextVolumeIconMode"];
            }
        }
    }
}


- (NSArray<NSString *> *)fwbIconMenuTitles {
    return @[
        [self tr:@"🐰 Desktop-Icon: SCSI-Hasi Bunny (Standard)" en:@"🐰 Desktop Icon: SCSI-Hasi Bunny (Default)"],
        [self tr:@"📁 Desktop-Icon: Standard macOS Volume" en:@"📁 Desktop Icon: Standard macOS Volume"],
        [self tr:@"💾 Desktop-Icon: Classic SCSI-Festplatte" en:@"💾 Desktop Icon: Classic SCSI Hard Disk"],
        [self tr:@"🟧 Desktop-Icon: SyQuest / Zip / Wechselmedium" en:@"🟧 Desktop Icon: SyQuest / Zip / Removable"],
        [self tr:@"💿 Desktop-Icon: CD-ROM / Optical (MO)" en:@"💿 Desktop Icon: CD-ROM / Optical (MO)"],
        [self tr:@"🖼️ Desktop-Icon: Eigenes Bild / .icns wählen..." en:@"🖼️ Desktop Icon: Choose Custom Image / .icns..."]
    ];
}

- (void)partitionSelectedAction:(id)sender {
    NSDictionary *dev = [self selectedItemDict];
    NSString *wholeBSD = dev[@"wholeBSD"] ?: dev[@"bsdName"];
    if (!dev || wholeBSD.length == 0) {
        self.statusLabel.stringValue = [self tr:@"Bitte zuerst ein Laufwerk auswählen." en:@"Please select a drive first."];
        return;
    }

    NSAlert *alert = [[NSAlert alloc] init];
    alert.alertStyle = NSAlertStyleWarning;
    alert.messageText = [NSString stringWithFormat:[self tr:@"Laufwerk partitionieren: %@ (%@)" en:@"Partition Drive: %@ (%@)"], dev[@"model"], wholeBSD];
    alert.informativeText = [self tr:@"Wähle Partitionsschema, Dateisystem und FWB-Volume-Icon:"
                                  en:@"Choose partition scheme, filesystem and FWB volume icon:"];

    NSView *acc = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 360, 160)];
    NSPopUpButton *schemePopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 130, 360, 26) pullsDown:NO];
    [schemePopup addItemsWithTitles:@[
        @"APMFormat — Apple Partition Map (Classic Mac OS 6–9)",
        @"GPTFormat — GUID Partition Table (macOS Intel / ARM)",
        @"MBRFormat — Master Boot Record (DOS / Windows / Linux)"
    ]];
    [acc addSubview:schemePopup];

    NSPopUpButton *countPopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 98, 360, 26) pullsDown:NO];
    [countPopup addItemsWithTitles:@[
        [self tr:@"1 Partition (100 %)" en:@"1 Partition (100 %)"],
        [self tr:@"2 Partitionen (50 % / 50 %)" en:@"2 Partitions (50 % / 50 %)"],
        [self tr:@"3 Partitionen (34 % / 33 % / 33 %)" en:@"3 Partitions (34 % / 33 % / 33 %)"]
    ]];
    [acc addSubview:countPopup];

    NSPopUpButton *fsPopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 66, 360, 26) pullsDown:NO];
    [fsPopup addItemsWithTitles:@[@"HFS+", @"JHFS+", @"APFS", @"MS-DOS", @"ExFAT"]];
    [acc addSubview:fsPopup];

    NSPopUpButton *iconPopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 34, 360, 26) pullsDown:NO];
    [iconPopup addItemsWithTitles:[self fwbIconMenuTitles]];
    [acc addSubview:iconPopup];

    NSTextField *nameField = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 2, 360, 24)];
    nameField.stringValue = @"SCSI_VOL";
    [acc addSubview:nameField];

    alert.accessoryView = acc;
    [alert addButtonWithTitle:[self tr:@"Partitionieren" en:@"Partition"]];
    [alert addButtonWithTitle:[self tr:@"Abbrechen" en:@"Cancel"]];

    if ([alert runModal] == NSAlertFirstButtonReturn) {
        [self selectCustomVolumeIconForTag:iconPopup.indexOfSelectedItem];
        NSString *scheme = @"APM";
        if (schemePopup.indexOfSelectedItem == 1) scheme = @"GPT";
        if (schemePopup.indexOfSelectedItem == 2) scheme = @"MBR";

        NSString *fs = fsPopup.titleOfSelectedItem ?: @"HFS+";
        NSString *base = nameField.stringValue.length > 0 ? nameField.stringValue : @"SCSI_VOL";
        NSString *devPath = [NSString stringWithFormat:@"/dev/%@", wholeBSD];

        NSMutableArray *args = [@[@"partitionDisk", devPath, scheme] mutableCopy];
        NSInteger cnt = countPopup.indexOfSelectedItem + 1;
        if (cnt == 1) {
            NSString *eraseScheme = @"APMFormat";
            if (schemePopup.indexOfSelectedItem == 1) eraseScheme = @"GPTFormat";
            if (schemePopup.indexOfSelectedItem == 2) eraseScheme = @"MBRFormat";
            args = [@[@"eraseDisk", fs, base, eraseScheme, devPath] mutableCopy];
        } else if (cnt == 2) {
            [args addObjectsFromArray:@[fs, [base stringByAppendingString:@"_1"], @"50%",
                                        fs, [base stringByAppendingString:@"_2"], @"50%"]];
        } else {
            [args addObjectsFromArray:@[fs, [base stringByAppendingString:@"_1"], @"34%",
                                        fs, [base stringByAppendingString:@"_2"], @"33%",
                                        fs, [base stringByAppendingString:@"_3"], @"33%"]];
        }

        [self runDiskutilArgs:args
                   statusBusy:[NSString stringWithFormat:[self tr:@"Partitioniere %@ (%@)..." en:@"Partitioning %@ (%@)..."], wholeBSD, scheme]
                   statusDone:[self tr:@"Partitionierung abgeschlossen." en:@"Partitioning completed."]];
    }
}

- (void)formatSelectedAction:(id)sender {
    NSDictionary *dev = [self selectedItemDict];
    NSString *bsdName = dev[@"bsdName"];
    if (!dev || bsdName.length == 0) {
        self.statusLabel.stringValue = [self tr:@"Bitte ein Laufwerk oder eine Partition auswählen."
                                             en:@"Please select a drive or partition."];
        return;
    }

    NSAlert *alert = [[NSAlert alloc] init];
    alert.alertStyle = NSAlertStyleWarning;
    alert.messageText = [NSString stringWithFormat:[self tr:@"Formatieren: %@ (%@)" en:@"Format: %@ (%@)"], dev[@"model"], bsdName];
    alert.informativeText = [self tr:@"ALLE DATEN auf diesem Ziel werden gelöscht! Wähle Dateisystem, Volume-Icon und Namen:"
                                  en:@"ALL DATA on this target will be erased! Choose filesystem, volume icon and name:"];

    BOOL isPart = [dev[@"isPartition"] boolValue];
    NSView *accessory = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 360, 126)];
    NSPopUpButton *schemePopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 96, 360, 26) pullsDown:NO];
    [schemePopup addItemsWithTitles:@[
        @"APMFormat — Apple Partition Map (Classic Mac OS 6–9)",
        @"GPTFormat — GUID Partition Table (macOS Intel / ARM)",
        @"MBRFormat — Master Boot Record (DOS / Windows / Linux)"
    ]];
    schemePopup.enabled = !isPart;
    [accessory addSubview:schemePopup];

    NSPopUpButton *fsPopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 64, 360, 26) pullsDown:NO];
    [fsPopup addItemsWithTitles:[self supportedFilesystemMenuTitles]];
    [accessory addSubview:fsPopup];

    NSPopUpButton *iconPopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 32, 360, 26) pullsDown:NO];
    [iconPopup addItemsWithTitles:[self fwbIconMenuTitles]];
    [accessory addSubview:iconPopup];

    NSTextField *nameField = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 360, 24)];
    nameField.stringValue = @"SCSI_DISK";
    [accessory addSubview:nameField];

    alert.accessoryView = accessory;
    [alert addButtonWithTitle:[self tr:@"Formatieren" en:@"Format"]];
    [alert addButtonWithTitle:[self tr:@"Abbrechen" en:@"Cancel"]];

    if ([alert runModal] == NSAlertFirstButtonReturn) {
        [self selectCustomVolumeIconForTag:iconPopup.indexOfSelectedItem];
        NSString *volName = nameField.stringValue.length > 0 ? nameField.stringValue : @"SCSI_DISK";
        NSString *devPath = [NSString stringWithFormat:@"/dev/%@", bsdName];
        NSInteger idx = fsPopup.indexOfSelectedItem;
        NSString *eraseScheme = @"APMFormat";
        if (schemePopup.indexOfSelectedItem == 1) eraseScheme = @"GPTFormat";
        if (schemePopup.indexOfSelectedItem == 2) eraseScheme = @"MBRFormat";

        if (idx <= 4) {
            NSArray *fsCodes = @[@"HFS+", @"JHFS+", @"APFS", @"MS-DOS", @"ExFAT"];
            NSString *fsArg = fsCodes[idx];
            NSArray *args = isPart
                ? @[@"eraseVolume", fsArg, volName, devPath]
                : @[@"eraseDisk", fsArg, volName, eraseScheme, devPath];
            [self runDiskutilArgs:args
                       statusBusy:[NSString stringWithFormat:[self tr:@"Formatiere %@ (%@)..." en:@"Formatting %@ (%@)..."], bsdName, fsArg]
                       statusDone:[self tr:@"Formatierung abgeschlossen." en:@"Format completed."]];
        } else {
            NSArray *linuxKeys = @[@"ext2", @"ext3", @"ext4", @"reiserfs", @"xfs", @"btrfs"];
            NSString *key = linuxKeys[idx - 5];
            NSString *toolPath = [self availableFilesystemTools][key];
            if (!toolPath) {
                self.statusLabel.stringValue = [NSString stringWithFormat:[self tr:@"Tool mkfs.%@ nicht gefunden (bitte via Homebrew installieren)."
                                                                                en:@"Tool mkfs.%@ not found (please install via Homebrew)."], key];
                return;
            }
            [self runLinuxMkfsTool:toolPath fsKey:key label:volName bsdName:bsdName];
        }
    }
}

- (void)runLinuxMkfsTool:(NSString *)toolPath fsKey:(NSString *)fsKey label:(NSString *)label bsdName:(NSString *)bsdName {
    [self setControlsBusy:YES];
    self.statusLabel.stringValue = [NSString stringWithFormat:[self tr:@"Erstelle %@ auf %@..." en:@"Creating %@ on %@..."], [fsKey uppercaseString], bsdName];

    dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
        NSTask *unmount = [[NSTask alloc] init];
        unmount.launchPath = @"/usr/sbin/diskutil";
        unmount.arguments = @[@"unmountDisk", @"force", [NSString stringWithFormat:@"/dev/%@", bsdName]];
        [unmount launch];
        [unmount waitUntilExit];

        NSTask *mkfs = [[NSTask alloc] init];
        mkfs.launchPath = toolPath;
        NSString *devPath = [NSString stringWithFormat:@"/dev/%@", bsdName];
        if ([fsKey isEqualToString:@"reiserfs"]) {
            mkfs.arguments = @[@"-f", @"-l", label, devPath];
        } else if ([fsKey isEqualToString:@"xfs"] || [fsKey isEqualToString:@"btrfs"]) {
            mkfs.arguments = @[@"-f", @"-L", label, devPath];
        } else {
            mkfs.arguments = @[@"-F", @"-L", label, devPath];
        }
        NSPipe *pipe = [NSPipe pipe];
        mkfs.standardOutput = pipe;
        mkfs.standardError = pipe;

        @try {
            [mkfs launch];
            [mkfs waitUntilExit];
        } @catch (NSException *ex) {
            dispatch_async(dispatch_get_main_queue(), ^{
                [self setControlsBusy:NO];
                self.statusLabel.stringValue = ex.reason ?: @"Error";
            });
            return;
        }

        NSData *outData = [[pipe fileHandleForReading] readDataToEndOfFile];
        NSString *outStr = [[NSString alloc] initWithData:outData encoding:NSUTF8StringEncoding] ?: @"";
        int st = mkfs.terminationStatus;

        dispatch_async(dispatch_get_main_queue(), ^{
            [self setControlsBusy:NO];
            [self refreshControllers];
            if (st == 0) {
                self.statusLabel.stringValue = [NSString stringWithFormat:[self tr:@"Linux %@ auf %@ erstellt." en:@"Created Linux %@ on %@."], [fsKey uppercaseString], bsdName];
            } else {
                NSString *last = [[outStr componentsSeparatedByCharactersInSet:[NSCharacterSet newlineCharacterSet]] filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:@"length > 0"]].lastObject ?: @"Fehler";
                self.statusLabel.stringValue = [NSString stringWithFormat:@"mkfs.%@ (%d): %@", fsKey, st, last];
            }
        });
    });
}
- (void)runTrackedDDCommand:(NSString *)shellCmd targetBSD:(NSString *)bsdName titleBusy:(NSString *)busy titleDone:(NSString *)done {
    [[NSFileManager defaultManager] removeItemAtPath:@"/tmp/scsi_hasi_cancel" error:nil];
    [self setControlsBusy:YES cancellable:YES];
    self.statusLabel.stringValue = [NSString stringWithFormat:@"%@ — 0%%...", busy];

    dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
        NSDate *jobStart = [NSDate date];
        uint64_t totalBytes = 0;
        NSTask *info = [[NSTask alloc] init];
        info.launchPath = @"/usr/sbin/diskutil";
        info.arguments = @[@"info", @"-plist", [NSString stringWithFormat:@"/dev/%@", bsdName]];
        NSPipe *ip = [NSPipe pipe];
        info.standardOutput = ip;
        [info launch];
        [info waitUntilExit];
        NSData *plistData = [[ip fileHandleForReading] readDataToEndOfFile];
        if (plistData.length > 0) {
            NSDictionary *dict = [NSPropertyListSerialization propertyListWithData:plistData options:0 format:nil error:nil];
            totalBytes = [dict[@"TotalSize"] unsignedLongLongValue];
        }

        NSString *scriptSrc = [NSString stringWithFormat:@"with timeout of 86400 seconds\ndo shell script \"%@\" with administrator privileges\nend timeout",
                               [shellCmd stringByReplacingOccurrencesOfString:@"\"" withString:@"\\\""]];
        NSAppleScript *script = [[NSAppleScript alloc] initWithSource:scriptSrc];

        __block BOOL running = YES;
        dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_LOW, 0), ^{
            while (running) {
                [NSThread sleepForTimeInterval:1.0];
                NSString *log = [NSString stringWithContentsOfFile:@"/tmp/scsi_hasi_dd.log" encoding:NSUTF8StringEncoding error:nil];
                if (log.length > 0) {
                    NSArray *lines = [log componentsSeparatedByCharactersInSet:[NSCharacterSet newlineCharacterSet]];
                    NSString *last = nil;
                    for (NSString *l in [lines reverseObjectEnumerator]) {
                        if (l.length > 0) { last = l; break; }
                    }
                    if (last) {
                        uint64_t doneBytes = strtoull([last UTF8String], NULL, 10);
                        int pct = (totalBytes > 0) ? (int)MIN(100ULL, (doneBytes * 100ULL) / totalBytes) : 0;
                        dispatch_async(dispatch_get_main_queue(), ^{
                            if (running) {
                                self.statusLabel.stringValue = [NSString stringWithFormat:@"%@ — %d%% (%llu / %llu MB)",
                                                                busy, pct, doneBytes / 1000000ULL, totalBytes / 1000000ULL];
                            }
                        });
                    }
                }
            }
        });

        NSDictionary *err = nil;
        NSAppleEventDescriptor *res = [script executeAndReturnError:&err];
        running = NO;
        [[NSFileManager defaultManager] removeItemAtPath:@"/tmp/scsi_hasi_dd.log" error:nil];
        [[NSFileManager defaultManager] removeItemAtPath:@"/tmp/scsi_hasi_cancel" error:nil];

        [self reprobeBSDMedia:bsdName];
        [NSThread sleepForTimeInterval:0.5];
        NSTimeInterval elapsed = [[NSDate date] timeIntervalSinceDate:jobStart];
        BOOL ddOK = (res != nil && !err && !self.jobCancelRequested);
        NSString *endMsg = ddOK
            ? [NSString stringWithFormat:@"%@ — 100%%", done]
            : (self.jobCancelRequested
                ? [self tr:@"Vorgang vom Benutzer abgebrochen." en:@"Operation cancelled by user."]
                : [self tr:@"Vorgang abgebrochen oder fehlgeschlagen." en:@"Operation cancelled or failed."]);
        [self notifyJobDone:busy device:bsdName result:(ddOK ? done : endMsg) elapsed:elapsed];
        dispatch_async(dispatch_get_main_queue(), ^{
            [self.bsdCache removeAllObjects];
            [self setControlsBusy:NO];
            [self refreshControllers];
            self.statusLabel.stringValue = endMsg;
        });
    });
}

- (void)lowLevelFormatAction:(id)sender {
    NSDictionary *dev = [self selectedItemDict];
    NSString *wholeBSD = dev[@"wholeBSD"] ?: dev[@"bsdName"];
    if (!dev || wholeBSD.length == 0) {
        self.statusLabel.stringValue = [self tr:@"Bitte ein Laufwerk für Low-Level-Format auswählen."
                                             en:@"Please select a drive for Low-Level Format."];
        return;
    }

    NSAlert *alert = [[NSAlert alloc] init];
    alert.alertStyle = NSAlertStyleCritical;
    alert.messageText = [NSString stringWithFormat:[self tr:@"LOW-LEVEL FORMAT: %@ (%@)"
                                                         en:@"LOW-LEVEL FORMAT: %@ (%@)"], dev[@"model"], wholeBSD];
    alert.informativeText = [self tr:@"ACHTUNG: Überschreibt den gesamten Datenträger Sektor für Sektor mit Nullen (0x00) oder sendet ein echtes SCSI FORMAT UNIT (0x04).\n\nZum Bestätigen bitte 'NULLEN' (oder 'ZERO') eingeben:"
                                  en:@"WARNING: Overwrites the entire drive sector by sector with zeros (0x00) or sends a hardware SCSI FORMAT UNIT (0x04).\n\nType 'ZERO' (or 'NULLEN') to confirm:"];

    NSView *accessory = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 410, 62)];
    NSPopUpButton *modePopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 32, 410, 26) pullsDown:NO];
    [modePopup addItemsWithTitles:@[
        [self tr:@"Zero-Fill (Komplett mit 0x00 überschreiben)" en:@"Zero-Fill (Overwrite all sectors with 0x00)"],
        [self tr:@"Hardware SCSI FORMAT UNIT (CDB 0x04 — ca. 1–2 Min./GB, kein Abbruch)" en:@"Hardware SCSI FORMAT UNIT (CDB 0x04 — ~1–2 min/GB, non-abortable)"],
        [self tr:@"SCSI MODE SELECT: Write-Protect (SWP) löschen" en:@"SCSI MODE SELECT: Clear Write-Protect (SWP)"]
    ]];
    [accessory addSubview:modePopup];

    NSTextField *confirmField = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 410, 24)];
    confirmField.placeholderString = @"ZERO / NULLEN";
    [accessory addSubview:confirmField];

    alert.accessoryView = accessory;
    [alert addButtonWithTitle:[self tr:@"Starten" en:@"Start"]];
    [alert addButtonWithTitle:[self tr:@"Abbrechen" en:@"Cancel"]];

    if ([alert runModal] == NSAlertFirstButtonReturn) {
        NSString *check = [confirmField.stringValue uppercaseString];
        if (![check isEqualToString:@"ZERO"] && ![check isEqualToString:@"NULLEN"]) {
            self.statusLabel.stringValue = [self tr:@"Abgebrochen: Bestätigungswort stimmte nicht."
                                                 en:@"Aborted: Confirmation word did not match."];
            return;
        }

        if (modePopup.indexOfSelectedItem == 0) {
            NSString *pyCode = [NSString stringWithFormat:
                @"import os\n"
                @"f=os.open('/dev/r%@', os.O_WRONLY)\n"
                @"z=b'\\x00'*1048576\n"
                @"w=0\n"
                @"while True:\n"
                @"    try:\n"
                @"        n=os.write(f,z)\n"
                @"        if n<=0: break\n"
                @"        w+=n\n"
                @"        open('/tmp/scsi_hasi_dd.log','w').write(str(w)+'\\n')\n"
                @"        if os.path.exists('/tmp/scsi_hasi_cancel'): break\n"
                @"    except OSError:\n"
                @"        break\n"
                @"os.close(f)\n", wholeBSD];
            [pyCode writeToFile:@"/tmp/scsi_zero.py" atomically:YES encoding:NSUTF8StringEncoding error:nil];

            NSString *cmd = [NSString stringWithFormat:
                @"diskutil unmountDisk force /dev/%@ >/dev/null 2>&1; python3 /tmp/scsi_zero.py", wholeBSD];
            [self runTrackedDDCommand:cmd
                            targetBSD:wholeBSD
                            titleBusy:[NSString stringWithFormat:[self tr:@"Zero-Fill (0x00) auf %@" en:@"Zero-Fill (0x00) on %@"], wholeBSD]
                            titleDone:[self tr:@"Low-Level Zero-Fill abgeschlossen." en:@"Low-Level Zero-Fill completed."]];
        } else if (modePopup.indexOfSelectedItem == 1) {
            [self sendHardwareSCSIFormatUnitToBSD:wholeBSD];
        } else {
            [self clearSCSIWriteProtectOnBSD:wholeBSD];
        }
    }
}

- (void)clearSCSIWriteProtectOnBSD:(NSString *)bsdName {
    [self setControlsBusy:YES];
    self.statusLabel.stringValue = [self tr:@"Sende SCSI MODE SELECT (SWP=0)..." en:@"Sending SCSI MODE SELECT (SWP=0)..."];
    dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
        NSTask *unmount = [[NSTask alloc] init];
        unmount.launchPath = @"/usr/sbin/diskutil";
        unmount.arguments = @[@"unmountDisk", @"force", [NSString stringWithFormat:@"/dev/%@", bsdName]];
        [unmount launch];
        [unmount waitUntilExit];

        BOOL ok = NO;
        NSString *msg = [self tr:@"Raw Pass-Through Kext nicht aktiv (siehe Einstellungen)." en:@"Raw Pass-Through Kext not active (see Preferences)."];
        IOCFPlugInInterface **plugIn = NULL;
        SCSITaskDeviceInterface **devIf = NULL;
        if ([self openSCSITaskDeviceForBSD:bsdName outPlugIn:&plugIn outDevIf:&devIf]) {
            if ((*devIf)->ObtainExclusiveAccess(devIf) == kIOReturnSuccess) {
                SCSITaskInterface **taskIf = (*devIf)->CreateSCSITask(devIf);
                if (taskIf) {
                    uint8_t param[12] = {0x00, 0x00, 0x00, 0x00, 0x0A, 0x06, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
                    IOVirtualRange range = {(IOVirtualAddress)param, sizeof(param)};
                    SCSICommandDescriptorBlock cdb = {0x15, 0x11, 0x00, 0x00, sizeof(param), 0x00};
                    (*taskIf)->SetCommandDescriptorBlock(taskIf, cdb, kSCSICDBSize_6Byte);
                    (*taskIf)->SetScatterGatherEntries(taskIf, &range, 1, sizeof(param), kSCSIDataTransfer_FromInitiatorToTarget);
                    SCSI_Sense_Data sense = {0}; SCSITaskStatus st = kSCSITaskStatus_No_Status; UInt64 xfer = 0;
                    IOReturn kr = (*taskIf)->ExecuteTaskSync(taskIf, &sense, &st, &xfer);
                    ok = (kr == kIOReturnSuccess && st == kSCSITaskStatus_GOOD);
                    msg = [NSString stringWithFormat:@"kr=0x%x st=0x%x senseKey=0x%x ASC=0x%02x", kr, st, sense.SENSE_KEY & 0x0F, sense.ADDITIONAL_SENSE_CODE];
                    (*taskIf)->Release(taskIf);
                }
                (*devIf)->ReleaseExclusiveAccess(devIf);
            }
            (*devIf)->Release(devIf);
            (*plugIn)->Stop(plugIn);
            (*plugIn)->Release(plugIn);
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            [self setControlsBusy:NO];
            [self triggerProbeWithClear:YES];
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.0 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                [self triggerProbeWithClear:NO];
                [self refreshControllers];
            });
            self.statusLabel.stringValue = ok
                ? [self tr:@"Write-Protect (SWP) gelöscht! Platte sollte jetzt beschreibbar sein." en:@"Write-Protect (SWP) cleared! Drive should now be writable."]
                : [NSString stringWithFormat:@"MODE SELECT: %@", msg];
        });
    });
}

- (void)backupImageAction:(id)sender {
    NSDictionary *dev = [self selectedItemDict];
    NSString *bsdName = dev[@"bsdName"];
    if (!dev || bsdName.length == 0) {
        self.statusLabel.stringValue = [self tr:@"Bitte Laufwerk oder Partition für Backup auswählen."
                                             en:@"Please select a drive or partition for backup."];
        return;
    }

    NSAlert *modeAlert = [[NSAlert alloc] init];
    modeAlert.messageText = [NSString stringWithFormat:[self tr:@"Backup-Modus für %@" en:@"Backup Mode for %@"], bsdName];
    modeAlert.informativeText = [self tr:@"Wähle zwischen schnellem 1:1-Image oder dem Rescue-Modus (liest vorwärts & rückwärts um defekte Sektoren herum):"
                                      en:@"Choose between fast 1:1 imaging or Rescue mode (reads forward & reverse around bad sectors):"];
    NSPopUpButton *modePopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 0, 390, 26) pullsDown:NO];
    [modePopup addItemsWithTitles:@[
        [self tr:@"Standard 1:1 (Schnell, 1-MB-Blöcke)" en:@"Standard 1:1 (Fast, 1 MB blocks)"],
        [self tr:@"Rescue-Modus (Vorwärts + Rückwärts bei defekten Sektoren)" en:@"Rescue Mode (Forward + Reverse on bad sectors)"]
    ]];
    modeAlert.accessoryView = modePopup;
    [modeAlert addButtonWithTitle:[self tr:@"Zieldatei wählen..." en:@"Choose Destination..."]];
    [modeAlert addButtonWithTitle:[self tr:@"Abbrechen" en:@"Cancel"]];
    if ([modeAlert runModal] != NSAlertFirstButtonReturn) return;
    BOOL rescue = (modePopup.indexOfSelectedItem == 1);

    NSSavePanel *panel = [NSSavePanel savePanel];
    panel.nameFieldStringValue = [NSString stringWithFormat:@"%@_%@.img", dev[@"vendor"] ?: @"SCSI", bsdName];
    if ([panel runModal] != NSModalResponseOK || !panel.URL) return;

    NSString *escOut = [[panel.URL.path stringByReplacingOccurrencesOfString:@"\\" withString:@"\\\\"] stringByReplacingOccurrencesOfString:@"'" withString:@"\\'"];
    NSString *pyCode = [NSString stringWithFormat:
        @"import os, subprocess, plistlib\n"
        @"dev = '/dev/r%@'\n"
        @"out = '%@'\n"
        @"rescue = %@\n"
        @"total = 0\n"
        @"try:\n"
        @"    p = subprocess.run(['diskutil', 'info', '-plist', '/dev/%@'], capture_output=True)\n"
        @"    total = int(plistlib.loads(p.stdout).get('TotalSize', 0))\n"
        @"except Exception:\n"
        @"    pass\n"
        @"fi = os.open(dev, os.O_RDONLY)\n"
        @"fo = os.open(out, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o644)\n"
        @"if not rescue or total <= 0:\n"
        @"    w = 0\n"
        @"    while True:\n"
        @"        if os.path.exists('/tmp/scsi_hasi_cancel'): break\n"
        @"        buf = os.read(fi, 1048576)\n"
        @"        if not buf: break\n"
        @"        os.write(fo, buf)\n"
        @"        w += len(buf)\n"
        @"        open('/tmp/scsi_hasi_dd.log', 'w').write(str(w) + '\\n')\n"
        @"else:\n"
        @"    os.ftruncate(fo, total)\n"
        @"    fwd, rev, rescued = 0, total, 0\n"
        @"    step_big, step_sec = 65536, 512\n"
        @"    while fwd < rev and not os.path.exists('/tmp/scsi_hasi_cancel'):\n"
        @"        ch = min(step_big, rev - fwd)\n"
        @"        try:\n"
        @"            d = os.pread(fi, ch, fwd)\n"
        @"            if not d: break\n"
        @"            os.pwrite(fo, d, fwd); fwd += len(d); rescued += len(d)\n"
        @"        except OSError:\n"
        @"            stuck = False\n"
        @"            while fwd < rev and not os.path.exists('/tmp/scsi_hasi_cancel'):\n"
        @"                sl = min(step_sec, rev - fwd)\n"
        @"                try:\n"
        @"                    sd = os.pread(fi, sl, fwd)\n"
        @"                    if not sd: stuck = True; break\n"
        @"                    os.pwrite(fo, sd, fwd); fwd += len(sd); rescued += len(sd)\n"
        @"                except OSError:\n"
        @"                    stuck = True; break\n"
        @"            if stuck: break\n"
        @"        open('/tmp/scsi_hasi_dd.log', 'w').write(str(rescued) + '\\n')\n"
        @"    while rev > fwd and not os.path.exists('/tmp/scsi_hasi_cancel'):\n"
        @"        ch = min(step_big, rev - fwd)\n"
        @"        off = rev - ch\n"
        @"        try:\n"
        @"            d = os.pread(fi, ch, off)\n"
        @"            if not d: break\n"
        @"            os.pwrite(fo, d, off); rev = off; rescued += len(d)\n"
        @"        except OSError:\n"
        @"            while rev > fwd and not os.path.exists('/tmp/scsi_hasi_cancel'):\n"
        @"                sl = min(step_sec, rev - fwd)\n"
        @"                off = rev - sl\n"
        @"                try:\n"
        @"                    sd = os.pread(fi, sl, off)\n"
        @"                    if not sd: rev = off; break\n"
        @"                    os.pwrite(fo, sd, off); rev = off; rescued += len(sd)\n"
        @"                except OSError:\n"
        @"                    rev = off\n"
        @"        open('/tmp/scsi_hasi_dd.log', 'w').write(str(rescued) + '\\n')\n"
        @"os.close(fi); os.close(fo)\n",
        bsdName, escOut, rescue ? @"True" : @"False", bsdName];
    [pyCode writeToFile:@"/tmp/scsi_backup.py" atomically:YES encoding:NSUTF8StringEncoding error:nil];

    NSString *cmd = [NSString stringWithFormat:
        @"diskutil unmountDisk force /dev/%@ >/dev/null 2>&1; python3 /tmp/scsi_backup.py", bsdName];
    [self runTrackedDDCommand:cmd
                    targetBSD:bsdName
                    titleBusy:rescue
                        ? [NSString stringWithFormat:[self tr:@"Rescue-Backup von %@" en:@"Rescue Backup of %@"], bsdName]
                        : [NSString stringWithFormat:[self tr:@"1:1 Backup von %@" en:@"1:1 Backup of %@"], bsdName]
                    titleDone:[NSString stringWithFormat:[self tr:@"Image-Backup gespeichert: %@" en:@"Image backup saved: %@"], panel.URL.lastPathComponent]];
}

- (void)restoreImageAction:(id)sender {
    NSDictionary *dev = [self selectedItemDict];
    NSString *wholeBSD = dev[@"wholeBSD"] ?: dev[@"bsdName"];
    if (!dev || wholeBSD.length == 0) {
        self.statusLabel.stringValue = [self tr:@"Bitte Ziellaufwerk für Image-Restore auswählen."
                                             en:@"Please select target drive for image restore."];
        return;
    }

    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.canChooseFiles = YES;
    panel.canChooseDirectories = NO;
    panel.message = [self tr:@"Wähle ein Raw-Image (.img / .hda / .iso) zum Zurückschreiben:"
                          en:@"Choose a raw image (.img / .hda / .iso) to write back:"];
    if ([panel runModal] != NSModalResponseOK || !panel.URL) return;

    NSAlert *confirm = [[NSAlert alloc] init];
    confirm.alertStyle = NSAlertStyleCritical;
    confirm.messageText = [NSString stringWithFormat:[self tr:@"1:1 Restore auf %@ (%@)?" en:@"1:1 Restore onto %@ (%@)?"], dev[@"model"], wholeBSD];
    confirm.informativeText = [NSString stringWithFormat:[self tr:@"WARNUNG (AUF EIGENES RISIKO): Alle Daten auf %@ werden mit '%@' überschrieben!"
                                                                  en:@"WARNING (AT YOUR OWN RISK): All data on %@ will be overwritten with '%@'!"],
                               wholeBSD, panel.URL.lastPathComponent];
    [confirm addButtonWithTitle:[self tr:@"Schreiben starten" en:@"Start Write"]];
    [confirm addButtonWithTitle:[self tr:@"Abbrechen" en:@"Cancel"]];
    if ([confirm runModal] != NSAlertFirstButtonReturn) return;

    NSString *inPath = [panel.URL.path stringByReplacingOccurrencesOfString:@"'" withString:@"'\\''"];
    NSString *cmd = [NSString stringWithFormat:
        @"diskutil unmountDisk force /dev/%@ >/dev/null 2>&1; "
        @"python3 -c 'import os; fi=os.open(\"%@\", os.O_RDONLY); fo=os.open(\"/dev/r%@\", os.O_WRONLY); w=0\n"
        @"while True:\n"
        @" buf=os.read(fi, 1048576)\n"
        @" if not buf: break\n"
        @" os.write(fo, buf); w+=len(buf); open(\"/tmp/scsi_hasi_dd.log\",\"w\").write(str(w)+\"\\n\")\n"
        @" if os.path.exists(\"/tmp/scsi_hasi_cancel\"): break\n"
        @"os.close(fi); os.close(fo)'; "
        @"diskutil mountDisk /dev/%@ >/dev/null 2>&1",
        wholeBSD, inPath, wholeBSD, wholeBSD];
    [self runTrackedDDCommand:cmd
                    targetBSD:wholeBSD
                    titleBusy:[NSString stringWithFormat:[self tr:@"1:1 Restore auf %@" en:@"1:1 Restore onto %@"], wholeBSD]
                    titleDone:[NSString stringWithFormat:[self tr:@"1:1 Restore auf %@ abgeschlossen!" en:@"1:1 Restore onto %@ completed!"], wholeBSD]];
}
- (void)speedTestAction:(id)sender {
    NSDictionary *dev = [self selectedItemDict];
    NSString *wholeBSD = dev[@"wholeBSD"] ?: dev[@"bsdName"];
    if (!dev || wholeBSD.length == 0) {
        self.statusLabel.stringValue = [self tr:@"Bitte ein Blockgerät für den Speed-Test auswählen."
                                             en:@"Please select a block device for speed test."];
        return;
    }

    [self setControlsBusy:YES];
    NSString *rawPath = [NSString stringWithFormat:@"/dev/r%@", wholeBSD];
    self.statusLabel.stringValue = [NSString stringWithFormat:[self tr:@"Messe Raw-Lesegeschwindigkeit auf %@..." en:@"Measuring raw read speed on %@..."], wholeBSD];

    dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
        NSString *cmd = [NSString stringWithFormat:@"dd if=%@ of=/dev/null bs=1m count=64 2>&1", rawPath];
        NSString *scriptSrc = [NSString stringWithFormat:@"do shell script \"%@\" with administrator privileges", cmd];
        NSDictionary *err = nil;
        NSAppleScript *script = [[NSAppleScript alloc] initWithSource:scriptSrc];
        NSAppleEventDescriptor *res = [script executeAndReturnError:&err];
        NSString *outStr = res.stringValue ?: @"";

        dispatch_async(dispatch_get_main_queue(), ^{
            [self setControlsBusy:NO];
            if (res && !err) {
                double bytesPerSec = 0.0;
                NSRegularExpression *rx = [NSRegularExpression regularExpressionWithPattern:@"\\(([0-9]+)\\s+bytes/sec\\)" options:0 error:nil];
                NSTextCheckingResult *m = [rx firstMatchInString:outStr options:0 range:NSMakeRange(0, outStr.length)];
                if (m && m.numberOfRanges > 1) {
                    bytesPerSec = [[outStr substringWithRange:[m rangeAtIndex:1]] doubleValue];
                }

                if (bytesPerSec > 0) {
                    double mbSec = bytesPerSec / 1000000.0;
                    double mibSec = bytesPerSec / 1048576.0;
                    NSString *busClass = @"SCSI-1 Async (5 MB/s)";
                    if (mbSec > 165.0)      busClass = @"Ultra320 Wide LVD (320 MB/s)";
                    else if (mbSec > 85.0)  busClass = @"Ultra160 Wide LVD (160 MB/s)";
                    else if (mbSec > 42.0)  busClass = @"Ultra2 Wide LVD (80 MB/s)";
                    else if (mbSec > 21.0)  busClass = @"Ultra-Wide (40 MB/s)";
                    else if (mbSec > 10.5)  busClass = @"Fast-Wide / Ultra Narrow (20 MB/s)";
                    else if (mbSec > 5.2)   busClass = @"Fast-SCSI Narrow (10 MB/s)";

                    self.statusLabel.stringValue = [NSString stringWithFormat:@"Speed %@: %.2f MB/s (%.2f MiB/s) — [%@]",
                                                    wholeBSD, mbSec, mibSec, busClass];
                } else {
                    NSString *lastLine = [[outStr componentsSeparatedByCharactersInSet:[NSCharacterSet newlineCharacterSet]] filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:@"length > 0"]].lastObject ?: outStr;
                    self.statusLabel.stringValue = [NSString stringWithFormat:@"Speed %@: %@", wholeBSD, lastLine];
                }
            } else {
                self.statusLabel.stringValue = [self tr:@"Speed-Test abgebrochen." en:@"Speed test cancelled."];
            }
        });
    });
}

- (void)runDiskutilArgs:(NSArray<NSString *> *)args statusBusy:(NSString *)busy statusDone:(NSString *)done {
    [self setControlsBusy:YES];
    self.statusLabel.stringValue = busy;

    dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
        NSString *verb = args.firstObject ?: @"";
        NSString *targetArg = ([verb isEqualToString:@"partitionDisk"] && args.count > 1) ? args[1] : (args.lastObject ?: @"");
        if (([verb isEqualToString:@"partitionDisk"] || [verb isEqualToString:@"eraseDisk"] || [verb isEqualToString:@"eraseVolume"]) && [targetArg hasPrefix:@"/dev/"]) {
            NSTask *um = [[NSTask alloc] init];
            um.launchPath = @"/usr/sbin/diskutil";
            um.arguments = @[@"unmountDisk", @"force", targetArg];
            [um launch];
            [um waitUntilExit];
        }

        NSTask *task = [[NSTask alloc] init];
        task.launchPath = @"/usr/sbin/diskutil";
        task.arguments = args;
        NSPipe *pipe = [NSPipe pipe];
        task.standardOutput = pipe;
        task.standardError = pipe;
        NSMutableString *output = [NSMutableString string];
        pipe.fileHandleForReading.readabilityHandler = ^(NSFileHandle *fh) {
            NSData *d = fh.availableData;
            if (d.length > 0) {
                NSString *chunk = [[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding];
                if (chunk) {
                    @synchronized(output) { [output appendString:chunk]; }
                    NSRange pctRange = [chunk rangeOfString:@"[0-9]+%" options:NSRegularExpressionSearch];
                    if (pctRange.location != NSNotFound) {
                        NSString *pctStr = [chunk substringWithRange:pctRange];
                        dispatch_async(dispatch_get_main_queue(), ^{
                            self.statusLabel.stringValue = [NSString stringWithFormat:@"%@ (%@)", busy, pctStr];
                        });
                    }
                }
            }
        };

        @try {
            [task launch];
            [task waitUntilExit];
        } @catch (NSException *ex) {
            pipe.fileHandleForReading.readabilityHandler = nil;
            dispatch_async(dispatch_get_main_queue(), ^{
                [self setControlsBusy:NO];
                self.statusLabel.stringValue = ex.reason ?: @"Error";
            });
            return;
        }
        pipe.fileHandleForReading.readabilityHandler = nil;
        int status = task.terminationStatus;

        dispatch_async(dispatch_get_main_queue(), ^{
            [self setControlsBusy:NO];
            [self refreshControllers];
            if (status == 0) {
                self.statusLabel.stringValue = done;
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.5 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                    if ([targetArg hasPrefix:@"/dev/"]) {
                        NSString *whole = [targetArg substringFromIndex:5];
                        for (NSURL *volURL in [[NSFileManager defaultManager] mountedVolumeURLsIncludingResourceValuesForKeys:nil options:0]) {
                            DASessionRef s = DASessionCreate(kCFAllocatorDefault);
                            if (s) {
                                DADiskRef d = DADiskCreateFromVolumePath(kCFAllocatorDefault, s, (__bridge CFURLRef)volURL);
                                if (d) {
                                    const char *b = DADiskGetBSDName(d);
                                    if (b && ([verb isEqualToString:@"eraseVolume"] ? [[NSString stringWithUTF8String:b] isEqualToString:whole] : [[NSString stringWithUTF8String:b] hasPrefix:whole])) {
                                        NSInteger iconMode = [[NSUserDefaults standardUserDefaults] integerForKey:@"NextVolumeIconMode"];
                                        if (iconMode == 0) {
                                            [[NSWorkspace sharedWorkspace] setIcon:[NSApp applicationIconImage] forFile:volURL.path options:0];
                                        } else if (iconMode == 2) {
                                            NSData *dIcon = [[NSUserDefaults standardUserDefaults] objectForKey:@"NextVolumeIconData"];
                                            NSImage *customImg = dIcon ? [[NSImage alloc] initWithData:dIcon] : nil;
                                            if (customImg) [[NSWorkspace sharedWorkspace] setIcon:customImg forFile:volURL.path options:0];
                                        }
                                    }
                                    CFRelease(d);
                                }
                                CFRelease(s);
                            }
                        }
                    }
                });
            } else {
                NSString *lastLine = [[output componentsSeparatedByCharactersInSet:[NSCharacterSet newlineCharacterSet]] filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:@"length > 0"]].lastObject ?: @"Fehler";
                self.statusLabel.stringValue = [NSString stringWithFormat:@"diskutil (%d): %@", status, lastLine];
            }
        });
    });
}

- (BOOL)openSCSITaskDeviceForBSD:(NSString *)bsdName outPlugIn:(IOCFPlugInInterface ***)outPlugIn outDevIf:(SCSITaskDeviceInterface ***)outDevIf {
    CFMutableDictionaryRef match = IOBSDNameMatching(0, 0, [bsdName UTF8String]);
    io_service_t media = IOServiceGetMatchingService(0, match);
    if (media == 0) return NO;

    io_registry_entry_t parent = media;
    IOObjectRetain(parent);
    io_service_t devNode = 0;
    while (parent != 0) {
        if (IOObjectConformsTo(parent, "IOSCSIPeripheralDeviceType00") || IOObjectConformsTo(parent, "IOSCSIPeripheralDeviceNub")) {
            devNode = parent;
            break;
        }
        io_registry_entry_t next = 0;
        IORegistryEntryGetParentEntry(parent, kIOServicePlane, &next);
        IOObjectRelease(parent);
        parent = next;
    }
    IOObjectRelease(media);
    if (devNode == 0) return NO;

    CFURLRef url = CFURLCreateWithFileSystemPath(NULL, CFSTR("/System/Library/Extensions/IOSCSIArchitectureModelFamily.kext/Contents/PlugIns/SCSITaskUserClient.kext/Contents/PlugIns/SCSITaskLib.plugin"), kCFURLPOSIXPathStyle, true);
    CFPlugInRef plugRef = url ? CFPlugInCreate(NULL, url) : NULL;
    if (url) CFRelease(url);
    if (!plugRef) { IOObjectRelease(devNode); return NO; }

    CFArrayRef factories = CFPlugInFindFactoriesForPlugInTypeInPlugIn(kIOSCSITaskDeviceUserClientTypeID, plugRef);
    if (!factories || CFArrayGetCount(factories) == 0) {
        if (factories) CFRelease(factories);
        CFRelease(plugRef);
        IOObjectRelease(devNode);
        return NO;
    }
    CFUUIDRef fid = (CFUUIDRef)CFArrayGetValueAtIndex(factories, 0);
    IUnknownVTbl **iunk = (IUnknownVTbl **)CFPlugInInstanceCreate(NULL, fid, kIOSCSITaskDeviceUserClientTypeID);
    CFRelease(factories);
    if (!iunk) { CFRelease(plugRef); IOObjectRelease(devNode); return NO; }

    IOCFPlugInInterface **iocf = NULL;
    (*iunk)->QueryInterface(iunk, CFUUIDGetUUIDBytes(kIOCFPlugInInterfaceID), (LPVOID *)&iocf);
    (*iunk)->Release(iunk);
    if (!iocf) { CFRelease(plugRef); IOObjectRelease(devNode); return NO; }

    (*iocf)->Start(iocf, NULL, devNode);
    IOObjectRelease(devNode);

    SCSITaskDeviceInterface **devIf = NULL;
    (*iocf)->QueryInterface(iocf, CFUUIDGetUUIDBytes(kIOSCSITaskDeviceInterfaceID), (LPVOID *)&devIf);
    if (!devIf) {
        (*iocf)->Stop(iocf);
        (*iocf)->Release(iocf);
        CFRelease(plugRef);
        return NO;
    }
    *outPlugIn = iocf;
    *outDevIf = devIf;
    return YES;
}

- (void)sendStartStopUnitToBSD:(NSString *)bsdName eject:(BOOL)eject {
    IOCFPlugInInterface **plugIn = NULL;
    SCSITaskDeviceInterface **devIf = NULL;
    if (![self openSCSITaskDeviceForBSD:bsdName outPlugIn:&plugIn outDevIf:&devIf]) return;

    if ((*devIf)->ObtainExclusiveAccess(devIf) == kIOReturnSuccess) {
        SCSITaskInterface **taskIf = (*devIf)->CreateSCSITask(devIf);
        if (taskIf) {
            SCSICommandDescriptorBlock cdb = {0x1B, 0x00, 0x00, 0x00, (UInt8)(eject ? 0x02 : 0x00), 0x00};
            (*taskIf)->SetCommandDescriptorBlock(taskIf, cdb, kSCSICDBSize_6Byte);
            (*taskIf)->SetTimeoutDuration(taskIf, 15000);
            SCSITaskStatus taskStatus = kSCSITaskStatus_No_Status;
            SCSI_Sense_Data sense = {0};
            UInt64 transferred = 0;
            (*taskIf)->ExecuteTaskSync(taskIf, &sense, &taskStatus, &transferred);
            (*taskIf)->Release(taskIf);
        }
        (*devIf)->ReleaseExclusiveAccess(devIf);
    }
    (*devIf)->Release(devIf);
    (*plugIn)->Stop(plugIn);
    (*plugIn)->Release(plugIn);
}

- (void)sendHardwareSCSIFormatUnitToBSD:(NSString *)bsdName {
    [self setControlsBusy:YES];

    self.statusLabel.stringValue = [self tr:@"Sende SCSI FORMAT UNIT (0x04)..." en:@"Sending SCSI FORMAT UNIT (0x04)..."];

    dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
        NSDate *fuStart = [NSDate date];
        NSTask *unmount = [[NSTask alloc] init];
        unmount.launchPath = @"/usr/sbin/diskutil";
        unmount.arguments = @[@"unmountDisk", @"force", [NSString stringWithFormat:@"/dev/%@", bsdName]];
        [unmount launch];
        [unmount waitUntilExit];

        BOOL ok = NO;
        NSString *msg = [self tr:@"Raw Pass-Through Kext nicht aktiv (siehe Einstellungen)." en:@"Raw Pass-Through Kext not active (see Preferences)."];
        IOCFPlugInInterface **plugIn = NULL;
        SCSITaskDeviceInterface **devIf = NULL;
        if ([self openSCSITaskDeviceForBSD:bsdName outPlugIn:&plugIn outDevIf:&devIf]) {
            if ((*devIf)->ObtainExclusiveAccess(devIf) == kIOReturnSuccess) {
                SCSITaskInterface **taskIf = (*devIf)->CreateSCSITask(devIf);
                if (taskIf) {
                    SCSICommandDescriptorBlock cdb = {0x04, 0x00, 0x00, 0x00, 0x00, 0x00};
                    (*taskIf)->SetCommandDescriptorBlock(taskIf, cdb, kSCSICDBSize_6Byte);
                    (*taskIf)->SetTimeoutDuration(taskIf, 7200000);


                    SCSITaskStatus taskStatus = kSCSITaskStatus_No_Status;
                    SCSI_Sense_Data sense = {0};
                    UInt64 transferred = 0;
                    __block BOOL hwFormatting = YES;
                    __block int hwTick = 0;
                    NSArray *spin = @[@"|", @"/", @"-", @"\\"];
                    dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_LOW, 0), ^{
                        while (hwFormatting) {
                            [NSThread sleepForTimeInterval:0.4];
                            NSString *ch = spin[hwTick % 4];
                            int secs = (hwTick * 4) / 10;
                            hwTick++;
                            dispatch_async(dispatch_get_main_queue(), ^{
                                if (hwFormatting) {
                                    self.statusLabel.stringValue = [NSString stringWithFormat:
                                        [self tr:@"[%@] SCSI FORMAT UNIT (0x04): Formatiert intern (ca. 1–2 Min./GB · Abbruch wg. Disk-FW nicht möglich)... (%ds)"
                                              en:@"[%@] SCSI FORMAT UNIT (0x04): Drive formatting internally (~1–2 min/GB · abort disabled by FW)... (%ds)"], ch, secs];
                                }
                            });
                        }
                    });
                    IOReturn kr = (*taskIf)->ExecuteTaskSync(taskIf, &sense, &taskStatus, &transferred);
                    hwFormatting = NO;

                    ok = (kr == kIOReturnSuccess && taskStatus == kSCSITaskStatus_GOOD);
                    msg = [NSString stringWithFormat:@"kr=0x%x status=0x%x senseKey=0x%x ASC=0x%02x", kr, taskStatus, sense.SENSE_KEY & 0x0F, sense.ADDITIONAL_SENSE_CODE];
                    (*taskIf)->Release(taskIf);

                    if (ok) {
                        for (int t = 0; t < 1800; t++) {
                            [NSThread sleepForTimeInterval:2.0];
                            SCSITaskInterface **pollTask = (*devIf)->CreateSCSITask(devIf);
                            if (!pollTask) break;
                            uint8_t reqSense[6] = {0x03, 0x00, 0x00, 0x00, 32, 0x00};
                            uint8_t sb[32] = {0};
                            IOVirtualRange rng = { (IOVirtualAddress)sb, sizeof(sb) };
                            SCSITaskStatus pStatus = kSCSITaskStatus_No_Status;
                            SCSI_Sense_Data pSense = {0};
                            UInt64 pTrans = 0;
                            (*pollTask)->SetCommandDescriptorBlock(pollTask, reqSense, kSCSICDBSize_6Byte);
                            (*pollTask)->SetScatterGatherEntries(pollTask, &rng, 1, sizeof(sb), kSCSIDataTransfer_FromTargetToInitiator);
                            (*pollTask)->SetTimeoutDuration(pollTask, 5000);
                            (*pollTask)->ExecuteTaskSync(pollTask, &pSense, &pStatus, &pTrans);
                            (*pollTask)->Release(pollTask);

                            if ((sb[2] & 0x0F) == 0x02 && sb[12] == 0x04 && sb[13] == 0x04) {
                                int pct = ((sb[16] << 8) | sb[17]) * 100 / 65535;
                                dispatch_async(dispatch_get_main_queue(), ^{
                                    self.statusLabel.stringValue = [NSString stringWithFormat:@"SCSI FORMAT UNIT (0x04): %d%%...", pct];
                                });
                                continue;
                            }
                            break;
                        }
                    }
                }
                (*devIf)->ReleaseExclusiveAccess(devIf);
            } else {
                msg = [self tr:@"Kein exklusiver Zugriff (Volume noch belegt)." en:@"No exclusive access (volume busy)."];
            }
            (*devIf)->Release(devIf);
            (*plugIn)->Stop(plugIn);
            (*plugIn)->Release(plugIn);
        }

        NSTimeInterval fuElapsed = [[NSDate date] timeIntervalSinceDate:fuStart];
        NSString *fuStatus = ok
            ? [self tr:@"SCSI FORMAT UNIT (0x04): 100% — erfolgreich beendet." en:@"SCSI FORMAT UNIT (0x04): 100% — finished successfully."]
            : [NSString stringWithFormat:@"SCSI FORMAT UNIT: %@", msg];
        [self notifyJobDone:@"SCSI FORMAT UNIT (0x04)" device:bsdName result:fuStatus elapsed:fuElapsed];
        [self reprobeBSDMedia:bsdName];
        [NSThread sleepForTimeInterval:0.5];
        dispatch_async(dispatch_get_main_queue(), ^{
            [self.bsdCache removeAllObjects];
            [self setControlsBusy:NO];
            [self refreshControllers];
            self.statusLabel.stringValue = ok
                ? [self tr:@"SCSI FORMAT UNIT (0x04): 100% — erfolgreich beendet." en:@"SCSI FORMAT UNIT (0x04): 100% — finished successfully."]
                : [NSString stringWithFormat:@"SCSI FORMAT UNIT: %@", msg];
        });
    });
}
#pragma mark - Double-Click Inspector

- (NSData *)sendSCSICDB10:(uint8_t *)cdb length:(uint8_t)cdbLen onDevIf:(SCSITaskDeviceInterface **)devIf {
    SCSITaskInterface **task = (*devIf)->CreateSCSITask(devIf);
    if (!task) return nil;
    uint8_t buf[256] = {0};
    IOVirtualRange rng = { (IOVirtualAddress)buf, sizeof(buf) };
    SCSITaskStatus st = kSCSITaskStatus_No_Status;
    SCSI_Sense_Data sense = {0};
    UInt64 trans = 0;
    (*task)->SetCommandDescriptorBlock(task, cdb, cdbLen);
    (*task)->SetScatterGatherEntries(task, &rng, 1, sizeof(buf), kSCSIDataTransfer_FromTargetToInitiator);
    (*task)->SetTimeoutDuration(task, 5000);
    IOReturn kr = (*task)->ExecuteTaskSync(task, &sense, &st, &trans);
    (*task)->Release(task);
    if (kr == kIOReturnSuccess && st == kSCSITaskStatus_GOOD && trans > 0) {
        return [NSData dataWithBytes:buf length:(NSUInteger)MIN(trans, (UInt64)sizeof(buf))];
    }
    return nil;
}

- (NSString *)querySCSISmartSummaryForBSD:(NSString *)wholeBSD {
    if (wholeBSD.length == 0) return @"";
    IOCFPlugInInterface **plugIn = NULL;
    SCSITaskDeviceInterface **devIf = NULL;
    if (![self openSCSITaskDeviceForBSD:wholeBSD outPlugIn:&plugIn outDevIf:&devIf]) {
        return [NSString stringWithFormat:@"\n\n── SCSI S.M.A.R.T. ──\n%@",
                [self tr:@"Nicht verfügbar (Pass-Through Kext in Einstellungen prüfen)" en:@"Unavailable (check Pass-Through Kext in Preferences)"]];
    }

    NSString *smartStatus = [self tr:@"Nicht unterstützt" en:@"Not supported"];
    NSString *tempStr = @"—";
    NSString *cyclesStr = @"—";
    NSString *powerOnStr = @"—";
    NSString *glistStr = @"—";

    if ((*devIf)->ObtainExclusiveAccess(devIf) == kIOReturnSuccess) {
        // 1) LOG SENSE Page 0x2F: Informational Exceptions (SCSI S.M.A.R.T.)
        uint8_t cdb2F[10] = {0x4D, 0x00, 0x40 | 0x2F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00};
        NSData *d2F = [self sendSCSICDB10:cdb2F length:10 onDevIf:devIf];
        if (d2F.length >= 8) {
            const uint8_t *b = d2F.bytes;
            uint16_t pageLen = (b[2] << 8) | b[3];
            if (pageLen >= 4 && d2F.length >= 8) {
                uint8_t asc = b[8];
                uint8_t ascq = (d2F.length >= 9) ? b[9] : 0;
                if (asc == 0x00 && ascq == 0x00) {
                    smartStatus = [self tr:@"✅ OK (Keine Fehler)" en:@"✅ OK (No errors)"];
                } else {
                    smartStatus = [NSString stringWithFormat:[self tr:@"⚠️ WARNUNG (ASC=0x%02X, ASCQ=0x%02X)" en:@"⚠️ WARNING (ASC=0x%02X, ASCQ=0x%02X)"], asc, ascq];
                }
                if (d2F.length >= 10 && b[9] > 0 && b[9] < 120 && asc == 0x00) {
                    tempStr = [NSString stringWithFormat:@"%u °C", b[9]];
                }
            }
        }

        // 2) LOG SENSE Page 0x0D: Temperature
        uint8_t cdb0D[10] = {0x4D, 0x00, 0x40 | 0x0D, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00};
        NSData *d0D = [self sendSCSICDB10:cdb0D length:10 onDevIf:devIf];
        if (d0D.length >= 10) {
            const uint8_t *b = d0D.bytes;
            uint16_t pageLen = (b[2] << 8) | b[3];
            NSUInteger pos = 4;
            int curT = -1, refT = -1;
            while (pos + 4 <= MIN(d0D.length, (NSUInteger)(4 + pageLen))) {
                uint16_t pCode = (b[pos] << 8) | b[pos + 1];
                uint8_t pLen = b[pos + 3];
                if (pos + 4 + pLen <= d0D.length && pLen >= 2) {
                    if (pCode == 0x0000 && b[pos + 5] < 120) curT = b[pos + 5];
                    if (pCode == 0x0001 && b[pos + 5] < 150) refT = b[pos + 5];
                }
                pos += 4 + pLen;
            }
            if (curT >= 0) {
                tempStr = (refT > 0)
                    ? [NSString stringWithFormat:@"%d °C (Max %d °C)", curT, refT]
                    : [NSString stringWithFormat:@"%d °C", curT];
            }
        }

        // 3) LOG SENSE Page 0x0E: Start-Stop Cycle Counter
        uint8_t cdb0E[10] = {0x4D, 0x00, 0x40 | 0x0E, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00};
        NSData *d0E = [self sendSCSICDB10:cdb0E length:10 onDevIf:devIf];
        if (d0E.length >= 12) {
            const uint8_t *b = d0E.bytes;
            uint16_t pageLen = (b[2] << 8) | b[3];
            NSUInteger pos = 4;
            uint32_t specCycles = 0, accCycles = 0;
            BOOL hasAcc = NO;
            while (pos + 4 <= MIN(d0E.length, (NSUInteger)(4 + pageLen))) {
                uint16_t pCode = (b[pos] << 8) | b[pos + 1];
                uint8_t pLen = b[pos + 3];
                if (pos + 4 + pLen <= d0E.length && pLen >= 4) {
                    uint32_t val = (b[pos + 4] << 24) | (b[pos + 5] << 16) | (b[pos + 6] << 8) | b[pos + 7];
                    if (pCode == 0x0003) specCycles = val;
                    if (pCode == 0x0004) { accCycles = val; hasAcc = YES; }
                }
                pos += 4 + pLen;
            }
            if (hasAcc) {
                cyclesStr = (specCycles > 0)
                    ? [NSString stringWithFormat:@"%u / %u", accCycles, specCycles]
                    : [NSString stringWithFormat:@"%u", accCycles];
            }
        }

        // 3b) LOG SENSE Page 0x15 (0x55): Background Scan / Power-On Minutes
        uint8_t cdb15[10] = {0x4D, 0x00, 0x40 | 0x15, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00};
        NSData *d15 = [self sendSCSICDB10:cdb15 length:10 onDevIf:devIf];
        if (d15.length >= 16) {
            const uint8_t *b = d15.bytes;
            uint32_t pom = ((uint32_t)b[12] << 24) | ((uint32_t)b[13] << 16) | ((uint32_t)b[14] << 8) | (uint32_t)b[15];
            if (pom > 0 && pom < 50000000) {
                powerOnStr = [NSString stringWithFormat:@"%u h (%u min)", pom / 60, pom];
            }
        }

        // 4) READ DEFECT DATA (10) CDB 0x37: Grown Defects (G-List)
        uint8_t cdb37[10] = {0x37, 0x00, 0x08 | 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00};
        NSData *d37 = [self sendSCSICDB10:cdb37 length:10 onDevIf:devIf];
        if (d37.length >= 4) {
            const uint8_t *b = d37.bytes;
            uint16_t listLen = (b[2] << 8) | b[3];
            glistStr = [NSString stringWithFormat:[self tr:@"%u Sektoren" en:@"%u sectors"], listLen / 4];
        }

        (*devIf)->ReleaseExclusiveAccess(devIf);
    } else {
        smartStatus = [self tr:@"Volume gemountet (für S.M.A.R.T. kurz Unmount klicken)" en:@"Volume mounted (click Unmount briefly for S.M.A.R.T.)"];
    }

    (*devIf)->Release(devIf);
    (*plugIn)->Stop(plugIn);
    (*plugIn)->Release(plugIn);

    return [NSString stringWithFormat:
        @"\n\n── SCSI S.M.A.R.T. & Diagnose ──\n"
        @"S.M.A.R.T. Status: %@\n"
        @"%@: %@\n"
        @"%@: %@\n"
        @"%@: %@\n"
        @"G-List (Grown Defects): %@",
        smartStatus,
        [self tr:@"Temperatur" en:@"Temperature"], tempStr,
        [self tr:@"Start/Stop-Zyklen" en:@"Start/Stop Cycles"], cyclesStr,
        [self tr:@"Betriebszeit" en:@"Power-On Time"], powerOnStr,
        glistStr];
}

- (void)showDeviceInspector:(id)sender {
    NSDictionary *dev = [self selectedItemDict];
    if (!dev) return;

    NSString *bsd = dev[@"bsdName"];
    NSString *wholeBSD = dev[@"wholeBSD"] ?: bsd;
    NSString *writableStr = @"—";
    if (bsd.length > 0) {
        DASessionRef sess = DASessionCreate(kCFAllocatorDefault);
        if (sess) {
            DADiskRef d = DADiskCreateFromBSDName(kCFAllocatorDefault, sess, [bsd UTF8String]);
            if (d) {
                NSDictionary *desc = (__bridge_transfer NSDictionary *)DADiskCopyDescription(d);
                NSNumber *w = desc[(__bridge NSString *)kDADiskDescriptionMediaWritableKey];
                if (w != nil) {
                    writableStr = [w boolValue]
                        ? [self tr:@"Ja (Beschreibbar)" en:@"Yes (Writable)"]
                        : [self tr:@"Nein (Schreibgeschützt / Read-Only)" en:@"No (Write-Protected / Read-Only)"];
                }
                CFRelease(d);
            }
            CFRelease(sess);
        }
    }

    NSString *smartInfo = (![dev[@"isInitiator"] boolValue] && ![dev[@"isPartition"] boolValue])
        ? [self querySCSISmartSummaryForBSD:wholeBSD]
        : @"";

    NSAlert *info = [[NSAlert alloc] init];
    info.messageText = [NSString stringWithFormat:@"%@ %@ (%@)", dev[@"vendor"], dev[@"model"], dev[@"id"]];
    info.informativeText = [NSString stringWithFormat:
        @"%@: %@\n"
        @"%@: %@\n"
        @"%@: %@\n"
        @"%@: %@\n"
        @"%@: %@\n"
        @"%@: %@\n"
        @"%@: %@%@",
        [self tr:@"Hersteller / Inhalt" en:@"Vendor / Content"], dev[@"vendor"],
        [self tr:@"Modell / Volume" en:@"Model / Volume"], dev[@"model"],
        [self tr:@"Revision" en:@"Revision"], dev[@"rev"],
        [self tr:@"Typ" en:@"Type"], dev[@"type"],
        [self tr:@"BSD-Gerät" en:@"BSD Device"], bsd ?: @"—",
        [self tr:@"Beschreibbar" en:@"Writable"], writableStr,
        [self tr:@"Kapazität / Details" en:@"Capacity / Details"], dev[@"detail"] ?: @"—",
        smartInfo
    ];
    [info addButtonWithTitle:@"OK"];
    [info runModal];
}

#pragma mark - IOKit Probing & Discovery

- (void)triggerProbeWithClear:(BOOL)clearFirst {
    io_iterator_t iter = 0;
    if (IOServiceGetMatchingServices(0, IOServiceMatching("IOSCSIParallelInterfaceController"), &iter) == KERN_SUCCESS) {
        io_service_t ctrl = 0;
        while ((ctrl = IOIteratorNext(iter)) != 0) {
            NSString *cls = (__bridge_transfer NSString *)IORegistryEntryCreateCFProperty(ctrl, CFSTR("IOClass"), kCFAllocatorDefault, 0);
            if ([cls hasPrefix:@"ATTOUl"]) {
                uint32_t opt = clearFirst ? 0xFF7F0002 : 0xFF7F0001;
                IOServiceRequestProbe(ctrl, opt);
            } else {
                IOServiceRequestProbe(ctrl, 0);
                io_iterator_t childIter = 0;
                if (IORegistryEntryGetChildIterator(ctrl, kIOServicePlane, &childIter) == KERN_SUCCESS) {
                    io_service_t dev = 0;
                    while ((dev = IOIteratorNext(childIter)) != 0) {
                        IOServiceRequestProbe(dev, 0);
                        IOObjectRelease(dev);
                    }
                    IOObjectRelease(childIter);
                }
            }
            IOObjectRelease(ctrl);
        }
        IOObjectRelease(iter);
    }

    if (!clearFirst && IOServiceGetMatchingServices(0, IOServiceMatching("IOSCSIPeripheralDeviceNub"), &iter) == KERN_SUCCESS) {
        io_service_t nub = 0;
        while ((nub = IOIteratorNext(iter)) != 0) {
            IOServiceRequestProbe(nub, 0);
            IOObjectRelease(nub);
        }
        IOObjectRelease(iter);
    }
}

- (void)refreshControllers {
    NSInteger prevSelection = self.controllerPopup.indexOfSelectedItem;
    NSMutableArray<SCSIControllerItem *> *foundControllers = [NSMutableArray array];

    io_iterator_t iter = 0;
    if (IOServiceGetMatchingServices(0, IOServiceMatching("IOSCSIParallelInterfaceController"), &iter) == KERN_SUCCESS) {
        io_service_t ctrl = 0;
        int idx = 0;
        while ((ctrl = IOIteratorNext(iter)) != 0) {
            NSString *cls = (__bridge_transfer NSString *)IORegistryEntryCreateCFProperty(ctrl, CFSTR("IOClass"), kCFAllocatorDefault, 0) ?: @"SCSI Controller";
            NSNumber *initNum = (__bridge_transfer NSNumber *)IORegistryEntryCreateCFProperty(ctrl, CFSTR("SCSI Initiator Identifier"), kCFAllocatorDefault, 0);
            int initID = initNum ? [initNum intValue] : 7;
            NSString *hwName = [self resolveHardwareNameForService:ctrl fallback:cls];

            NSMutableDictionary<NSNumber *, NSDictionary *> *targetMap = [NSMutableDictionary dictionary];
            io_iterator_t childIter = 0;
            if (IORegistryEntryGetChildIterator(ctrl, kIOServicePlane, &childIter) == KERN_SUCCESS) {
                io_service_t target = 0;
                while ((target = IOIteratorNext(childIter)) != 0) {
                    NSNumber *unit = (__bridge_transfer NSNumber *)IORegistryEntryCreateCFProperty(target, CFSTR("IOUnit"), kCFAllocatorDefault, 0);
                    NSDictionary *inquiry = [self findInquiryUnderEntry:target];
                    if (unit && inquiry) targetMap[unit] = inquiry;
                    IOObjectRelease(target);
                }
                IOObjectRelease(childIter);
            }

            NSMutableArray *rows = [NSMutableArray array];
            for (int i = 0; i <= 15; i++) {
                if (i == initID) {
                    [rows addObject:@{@"id": [NSString stringWithFormat:@"%d", i], @"vendor": @"HOST", @"model": hwName, @"rev": @"", @"type": @"Initiator", @"bsd": @"—", @"present": @YES, @"isInitiator": @YES}];
                } else if (targetMap[@(i)]) {
                    NSMutableDictionary *row = [targetMap[@(i)] mutableCopy];
                    NSString *cacheKey = [NSString stringWithFormat:@"%d_%d", idx, i];
                    if ([row[@"bsdName"] length] > 0) {
                        NSArray *newKids = row[@"children"];
                        if (newKids.count == 0 && [self.bsdCache[cacheKey][@"children"] count] > 0) {
                            row[@"children"] = self.bsdCache[cacheKey][@"children"];
                        }
                        self.bsdCache[cacheKey] = @{@"bsdName": row[@"bsdName"], @"wholeBSD": row[@"wholeBSD"], @"bsd": row[@"bsd"], @"detail": row[@"detail"], @"children": row[@"children"] ?: @[]};
                    } else if (self.bsdCache[cacheKey]) {
                        [row addEntriesFromDictionary:self.bsdCache[cacheKey]];
                    }

                    row[@"id"] = [NSString stringWithFormat:@"%d", i];
                    row[@"present"] = @YES;
                    row[@"isInitiator"] = @NO;
                    [rows addObject:row];
                } else {
                    [self.bsdCache removeObjectForKey:[NSString stringWithFormat:@"%d_%d", idx, i]];
                    [rows addObject:@{@"id": [NSString stringWithFormat:@"%d", i], @"vendor": @"—", @"model": [self tr:@"Kein Gerät" en:@"No Device"], @"rev": @"", @"type": @"", @"bsd": @"", @"present": @NO, @"isInitiator": @NO}];
                }
            }

            SCSIControllerItem *item = [SCSIControllerItem new];
            item.title = [NSString stringWithFormat:@"Channel %d — %@", idx, hwName];
            item.ioClass = cls;
            item.isParallel = YES;
            item.devices = rows;
            [foundControllers addObject:item];
            IOObjectRelease(ctrl);
            idx++;
        }
        IOObjectRelease(iter);
    }

    NSMutableArray *bridgeDevices = [NSMutableArray array];
    if (IOServiceGetMatchingServices(0, IOServiceMatching("IOSCSIPeripheralDeviceNub"), &iter) == KERN_SUCCESS) {
        io_service_t nub = 0;
        int usbIdx = 0;
        while ((nub = IOIteratorNext(iter)) != 0) {
            NSString *interconnect = (__bridge_transfer NSString *)IORegistryEntrySearchCFProperty(nub, kIOServicePlane, CFSTR("Physical Interconnect"), kCFAllocatorDefault, kIORegistryIterateRecursively | kIORegistryIterateParents);
            if (interconnect && ![interconnect isEqualToString:@"SCSI Parallel Interface"]) {
                NSMutableDictionary *info = [[self findInquiryUnderEntry:nub] mutableCopy];
                if (info) {
                    info[@"id"] = [NSString stringWithFormat:@"#%d", usbIdx++];
                    info[@"type"] = [NSString stringWithFormat:@"%@ (%@)", info[@"type"], interconnect];
                    info[@"present"] = @YES;
                    info[@"isInitiator"] = @NO;
                    [bridgeDevices addObject:info];
                }
            }
            IOObjectRelease(nub);
        }
        IOObjectRelease(iter);
    }

    if (bridgeDevices.count > 0) {
        SCSIControllerItem *usbItem = [SCSIControllerItem new];
        usbItem.title = @"USB / FireWire / SAS Bridges";
        usbItem.isParallel = NO;
        usbItem.devices = bridgeDevices;
        [foundControllers addObject:usbItem];
    }

    self.controllers = foundControllers;
    [self.controllerPopup removeAllItems];
    if (self.controllers.count == 0) {
        [self.controllerPopup addItemWithTitle:[self tr:@"Kein SCSI-Controller gefunden" en:@"No SCSI controller found"]];
    } else {
        for (SCSIControllerItem *item in self.controllers) [self.controllerPopup addItemWithTitle:item.title];
        if (prevSelection >= 0 && prevSelection < (NSInteger)self.controllers.count) [self.controllerPopup selectItemAtIndex:prevSelection];
    }
    NSInteger prevRow = self.outlineView.selectedRow;
    [self.outlineView reloadData];
    if (prevRow >= 0 && prevRow < self.outlineView.numberOfRows) {
        [self.outlineView selectRowIndexes:[NSIndexSet indexSetWithIndex:prevRow] byExtendingSelection:NO];
    }
}

- (NSString *)resolveHardwareNameForService:(io_service_t)service fallback:(NSString *)fallback {
    io_registry_entry_t parent = 0;
    if (IORegistryEntryGetParentEntry(service, kIOServicePlane, &parent) == KERN_SUCCESS) {
        NSData *vData = (__bridge_transfer NSData *)IORegistryEntryCreateCFProperty(parent, CFSTR("vendor-id"), kCFAllocatorDefault, 0);
        NSData *dData = (__bridge_transfer NSData *)IORegistryEntryCreateCFProperty(parent, CFSTR("device-id"), kCFAllocatorDefault, 0);
        uint32_t vid = 0, did = 0;
        if ([vData isKindOfClass:[NSData class]] && vData.length >= 2) memcpy(&vid, vData.bytes, MIN(4, vData.length));
        if ([dData isKindOfClass:[NSData class]] && dData.length >= 2) memcpy(&did, dData.bytes, MIN(4, dData.length));
        IOObjectRelease(parent);

        if (vid == 0x117c) {
            if (did == 0x8027 || did == 0x0030) return @"ATTO ExpressPCI UL5D (Ultra320 Dual)";
            if (did == 0x8013 || did == 0x8014) return @"ATTO ExpressPCI UL4D / UL4S";
            return [NSString stringWithFormat:@"ATTO SCSI HBA (0x%04x)", did];
        }
        if (vid == 0x9004 || vid == 0x9005) return [NSString stringWithFormat:@"Adaptec SCSI HBA (0x%04x)", did];
        if (vid == 0x1000) return [NSString stringWithFormat:@"LSI Logic / Symbios SCSI (0x%04x)", did];
        if (vid != 0) return [NSString stringWithFormat:@"PCI SCSI HBA (%04x:%04x)", vid, did];
    }
    return fallback;
}

- (NSDictionary *)findInquiryUnderEntry:(io_registry_entry_t)root {
    NSMutableDictionary *result = nil;
    NSString *wholeBSD = nil;
    uint64_t totalBytes = 0, blockSize = 0;
    NSMutableArray *parts = [NSMutableArray array];
    DASessionRef daSession = DASessionCreate(kCFAllocatorDefault);

    io_iterator_t subIter = 0;
    if (IORegistryEntryCreateIterator(root, kIOServicePlane, kIORegistryIterateRecursively, &subIter) == KERN_SUCCESS) {
        io_service_t sub = 0;
        while ((sub = IOIteratorNext(subIter)) != 0) {
            NSString *vendor = (__bridge_transfer NSString *)IORegistryEntryCreateCFProperty(sub, CFSTR("Vendor Identification"), kCFAllocatorDefault, 0);
            if (vendor && !result) {
                NSString *model = (__bridge_transfer NSString *)IORegistryEntryCreateCFProperty(sub, CFSTR("Product Identification"), kCFAllocatorDefault, 0) ?: @"";
                NSString *rev = (__bridge_transfer NSString *)IORegistryEntryCreateCFProperty(sub, CFSTR("Product Revision Level"), kCFAllocatorDefault, 0) ?: @"";
                NSNumber *tNum = (__bridge_transfer NSNumber *)IORegistryEntryCreateCFProperty(sub, CFSTR("Peripheral Device Type"), kCFAllocatorDefault, 0);
                result = [@{@"vendor": [vendor stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]],
                            @"model":  [model stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]],
                            @"rev":    [rev stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]],
                            @"type":   [self deviceTypeName:(tNum ? [tNum intValue] : -1)]} mutableCopy];
            }

            if (IOObjectConformsTo(sub, "IOMedia")) {
                CFBooleanRef whole = IORegistryEntryCreateCFProperty(sub, CFSTR("Whole"), kCFAllocatorDefault, 0);
                BOOL isWhole = (whole && CFBooleanGetValue(whole));
                if (whole) CFRelease(whole);
                NSString *bName = (__bridge_transfer NSString *)IORegistryEntryCreateCFProperty(sub, CFSTR("BSD Name"), kCFAllocatorDefault, 0);
                NSNumber *sz = (__bridge_transfer NSNumber *)IORegistryEntryCreateCFProperty(sub, CFSTR("Size"), kCFAllocatorDefault, 0);
                NSNumber *bs = (__bridge_transfer NSNumber *)IORegistryEntryCreateCFProperty(sub, CFSTR("Preferred Block Size"), kCFAllocatorDefault, 0);
                NSString *contentHint = (__bridge_transfer NSString *)IORegistryEntryCreateCFProperty(sub, CFSTR("Content"), kCFAllocatorDefault, 0) ?: @"";

                if (isWhole && bName.length > 0) {
                    wholeBSD = bName;
                    totalBytes = [sz unsignedLongLongValue];
                    blockSize = [bs unsignedLongLongValue];
                } else if (!isWhole && bName.length > 0) {
                    NSString *volName = @"";
                    NSString *mountState = @"";
                    if (daSession) {
                        DADiskRef disk = DADiskCreateFromIOMedia(kCFAllocatorDefault, daSession, sub);
                        if (disk) {
                            NSDictionary *desc = (__bridge_transfer NSDictionary *)DADiskCopyDescription(disk);
                            volName = desc[(__bridge NSString *)kDADiskDescriptionVolumeNameKey] ?: @"";
                            NSURL *mp = desc[(__bridge NSString *)kDADiskDescriptionVolumePathKey];
                            mountState = mp ? @"●" : @"○";
                            CFRelease(disk);
                        }
                    }
                    NSString *pSize = [NSByteCountFormatter stringFromByteCount:[sz unsignedLongLongValue] countStyle:NSByteCountFormatterCountStyleDecimal];
                    if (!wholeBSD && bName.length > 4) {
                        NSRange sRange = [bName rangeOfString:@"s" options:NSBackwardsSearch range:NSMakeRange(4, bName.length - 4)];
                        if (sRange.location != NSNotFound) wholeBSD = [bName substringToIndex:sRange.location];
                    }

                    [parts addObject:@{
                        @"id": [NSString stringWithFormat:@"↳ %@", bName],
                        @"vendor": contentHint,
                        @"model": volName.length > 0 ? [NSString stringWithFormat:@"%@ %@", mountState, volName] : [NSString stringWithFormat:@"%@ (%@)", mountState, contentHint],
                        @"rev": @"",
                        @"type": [self tr:@"Partition" en:@"Partition"],
                        @"bsd": [NSString stringWithFormat:@"%@ (%@)", bName, pSize],
                        @"bsdName": bName,
                        @"wholeBSD": wholeBSD ?: bName,
                        @"detail": [NSString stringWithFormat:@"%@ · %@ · %@", bName, contentHint, pSize],
                        @"present": @YES,
                        @"isInitiator": @NO,
                        @"isPartition": @YES
                    }];
                }
            }
            IOObjectRelease(sub);
        }
        IOObjectRelease(subIter);
    }
    if (daSession) CFRelease(daSession);
    
    if (result && wholeBSD.length == 0) {
        NSDictionary *proto = (__bridge_transfer NSDictionary *)IORegistryEntrySearchCFProperty(root, kIOServicePlane, CFSTR("Protocol Characteristics"), kCFAllocatorDefault, kIORegistryIterateRecursively);
        NSNumber *wantTarget = proto[@"SCSI Target Identifier"];
        if (wantTarget) {
            io_iterator_t mIter = 0;
            if (IOServiceGetMatchingServices(0, IOServiceMatching("IOMedia"), &mIter) == KERN_SUCCESS) {
                io_service_t med = 0;
                while ((med = IOIteratorNext(mIter)) != 0) {
                    CFBooleanRef wRef = IORegistryEntryCreateCFProperty(med, CFSTR("Whole"), kCFAllocatorDefault, 0);
                    BOOL isW = (wRef && CFBooleanGetValue(wRef));
                    if (wRef) CFRelease(wRef);
                    if (isW) {
                        NSDictionary *mProto = (__bridge_transfer NSDictionary *)IORegistryEntrySearchCFProperty(med, kIOServicePlane, CFSTR("Protocol Characteristics"), kCFAllocatorDefault, kIORegistryIterateRecursively | kIORegistryIterateParents);
                        if ([mProto[@"Physical Interconnect"] isEqualToString:@"SCSI Parallel Interface"] &&
                            [mProto[@"SCSI Target Identifier"] isEqualToNumber:wantTarget]) {
                            wholeBSD = (__bridge_transfer NSString *)IORegistryEntryCreateCFProperty(med, CFSTR("BSD Name"), kCFAllocatorDefault, 0);
                            NSNumber *sz = (__bridge_transfer NSNumber *)IORegistryEntryCreateCFProperty(med, CFSTR("Size"), kCFAllocatorDefault, 0);
                            NSNumber *bs = (__bridge_transfer NSNumber *)IORegistryEntryCreateCFProperty(med, CFSTR("Preferred Block Size"), kCFAllocatorDefault, 0);
                            totalBytes = [sz unsignedLongLongValue];
                            blockSize = [bs unsignedLongLongValue];
                        }
                    }
                    IOObjectRelease(med);
                }
                IOObjectRelease(mIter);
            }
        }
    }




    if (result) {
        if (wholeBSD.length > 0) {
            [parts removeAllObjects];
            NSString *prefix = [wholeBSD stringByAppendingString:@"s"];
            io_iterator_t pIter = 0;
            if (IOServiceGetMatchingServices(0, IOServiceMatching("IOMedia"), &pIter) == KERN_SUCCESS) {
                DASessionRef daP = DASessionCreate(kCFAllocatorDefault);
                io_service_t pMed = 0;
                while ((pMed = IOIteratorNext(pIter)) != 0) {
                    CFBooleanRef wRef = IORegistryEntryCreateCFProperty(pMed, CFSTR("Whole"), kCFAllocatorDefault, 0);
                    BOOL isW = (wRef && CFBooleanGetValue(wRef));
                    if (wRef) CFRelease(wRef);
                    NSString *pBSD = (__bridge_transfer NSString *)IORegistryEntryCreateCFProperty(pMed, CFSTR("BSD Name"), kCFAllocatorDefault, 0);
                    if (!isW && [pBSD hasPrefix:prefix]) {
                        NSNumber *sz = (__bridge_transfer NSNumber *)IORegistryEntryCreateCFProperty(pMed, CFSTR("Size"), kCFAllocatorDefault, 0);
                        NSString *cHint = (__bridge_transfer NSString *)IORegistryEntryCreateCFProperty(pMed, CFSTR("Content"), kCFAllocatorDefault, 0) ?: @"Partition";
                        NSString *vName = @"", *mState = @"○";
                        if (daP) {
                            DADiskRef dRef = DADiskCreateFromIOMedia(kCFAllocatorDefault, daP, pMed);
                            if (dRef) {
                                NSDictionary *desc = (__bridge_transfer NSDictionary *)DADiskCopyDescription(dRef);
                                NSURL *mp = desc[(__bridge NSString *)kDADiskDescriptionVolumePathKey];
                                vName = desc[(__bridge NSString *)kDADiskDescriptionVolumeNameKey] ?: (mp ? [mp.path lastPathComponent] : @"");
                                mState = mp ? @"●" : @"○";
                                CFRelease(dRef);
                            }
                        }
                        if ([mState isEqualToString:@"○"]) {
                            for (NSURL *u in [[NSFileManager defaultManager] mountedVolumeURLsIncludingResourceValuesForKeys:nil options:0]) {
                                DASessionRef s2 = DASessionCreate(kCFAllocatorDefault);
                                if (s2) {
                                    DADiskRef d2 = DADiskCreateFromVolumePath(kCFAllocatorDefault, s2, (__bridge CFURLRef)u);
                                    if (d2) {
                                        const char *bn = DADiskGetBSDName(d2);
                                        if (bn && [[NSString stringWithUTF8String:bn] isEqualToString:pBSD]) {
                                            mState = @"●";
                                            if (vName.length == 0) vName = [u.path lastPathComponent];
                                        }
                                        CFRelease(d2);
                                    }
                                    CFRelease(s2);
                                }
                            }
                        }

                        NSString *pSz = [NSByteCountFormatter stringFromByteCount:[sz unsignedLongLongValue] countStyle:NSByteCountFormatterCountStyleDecimal];
                        [parts addObject:@{
                            @"id": [NSString stringWithFormat:@"↳ %@", pBSD],
                            @"vendor": cHint,
                            @"model": vName.length > 0 ? [NSString stringWithFormat:@"%@ %@", mState, vName] : [NSString stringWithFormat:@"%@ (%@)", mState, cHint],
                            @"rev": @"",
                            @"type": [self tr:@"Partition" en:@"Partition"],
                            @"bsd": [NSString stringWithFormat:@"%@ (%@)", pBSD, pSz],
                            @"bsdName": pBSD,
                            @"wholeBSD": wholeBSD,
                            @"detail": [NSString stringWithFormat:@"%@ · %@ · %@", pBSD, cHint, pSz],
                            @"present": @YES,
                            @"isInitiator": @NO,
                            @"isPartition": @YES
                        }];
                    }
                    IOObjectRelease(pMed);
                }
                
                if (daP) CFRelease(daP);
                IOObjectRelease(pIter);
            }

            [parts sortUsingComparator:^NSComparisonResult(NSDictionary *a, NSDictionary *b) {
                return [a[@"bsdName"] compare:b[@"bsdName"] options:NSNumericSearch];
            }];

            NSString *sizeStr = [NSByteCountFormatter stringFromByteCount:totalBytes countStyle:NSByteCountFormatterCountStyleDecimal];
            result[@"bsdName"] = wholeBSD;
            result[@"wholeBSD"] = wholeBSD;
            result[@"bsd"] = [NSString stringWithFormat:@"%@ (%@)", wholeBSD, sizeStr];
            result[@"detail"] = [NSString stringWithFormat:@"%@ (%llu Bytes @ %llu B/Block)", sizeStr, totalBytes, blockSize ?: 512ULL];
            result[@"children"] = parts;
        } else {
            result[@"bsdName"] = @"";
            result[@"bsd"] = @"—";
            result[@"detail"] = [self tr:@"Kein Block-Medium" en:@"No block media"];
            result[@"children"] = @[];
        }
    }
    return result;
}



- (NSString *)deviceTypeName:(int)code {
    switch (code) {
        case 0: return [self tr:@"Festplatte / Disk" en:@"Disk Drive"];
        case 1: return [self tr:@"Bandlaufwerk / Tape" en:@"Tape Drive"];
        case 2: return @"Printer";
        case 3: return @"Processor";
        case 4: return @"WORM";
        case 5: return @"CD-ROM / DVD";
        case 6: return @"Scanner";
        case 7: return @"Optical (MO)";
        case 8: return @"Media Changer";
        default: return code >= 0 ? [NSString stringWithFormat:@"Typ %d", code] : @"";
    }
}
- (NSInteger)outlineView:(NSOutlineView *)outlineView numberOfChildrenOfItem:(id)item {
    if (!item) {
        NSInteger idx = self.controllerPopup.indexOfSelectedItem;
        if (idx < 0 || idx >= (NSInteger)self.controllers.count) return 0;
        return self.controllers[idx].devices.count;
    }
    if ([item isKindOfClass:[NSDictionary class]]) return [item[@"children"] count];
    return 0;
}

- (id)outlineView:(NSOutlineView *)outlineView child:(NSInteger)index ofItem:(id)item {
    if (!item) {
        NSInteger idx = self.controllerPopup.indexOfSelectedItem;
        return self.controllers[idx].devices[index];
    }
    return item[@"children"][index];
}

- (BOOL)outlineView:(NSOutlineView *)outlineView isItemExpandable:(id)item {
    if ([item isKindOfClass:[NSDictionary class]]) return [item[@"children"] count] > 0;
    return NO;
}

- (NSView *)outlineView:(NSOutlineView *)outlineView viewForTableColumn:(NSTableColumn *)tableColumn item:(id)item {
    NSDictionary *dev = (NSDictionary *)item;
    NSString *colID = tableColumn.identifier;

    NSTableCellView *cell = [outlineView makeViewWithIdentifier:colID owner:self];
    if (!cell) {
        cell = [[NSTableCellView alloc] initWithFrame:NSMakeRect(0, 0, tableColumn.width, 22)];
        cell.identifier = colID;
        NSTextField *tf = [NSTextField labelWithString:@""];
        tf.font = [NSFont fontWithName:@"Menlo" size:12] ?: [NSFont systemFontOfSize:12];
        tf.frame = cell.bounds;
        tf.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        [cell addSubview:tf];
        cell.textField = tf;
    }

    cell.textField.stringValue = dev[colID] ?: @"";
    BOOL present = [dev[@"present"] boolValue];
    BOOL isPart = [dev[@"isPartition"] boolValue];
    cell.textField.textColor = !present ? [NSColor tertiaryLabelColor] : (isPart ? [NSColor secondaryLabelColor] : [NSColor labelColor]);
    return cell;
}

- (BOOL)isRawPassthroughInstalled {
    return [[NSFileManager defaultManager] fileExistsAtPath:@"/Library/Extensions/SCSI-Hasi-UniversalSCSI.kext/Contents/Info.plist"];
}

- (void)showPreferencesWindow:(id)sender {
    if (self.prefsWindow) { [self.prefsWindow close]; self.prefsWindow = nil; }

    NSUserDefaults *ud = [NSUserDefaults standardUserDefaults];
    BOOL useSMTP = [ud boolForKey:@"MailUseSMTP"];
    CGFloat winH = useSMTP ? 600 : 485;

    self.prefsWindow = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 480, winH)
                                                   styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable)
                                                     backing:NSBackingStoreBuffered defer:NO];
    self.prefsWindow.releasedWhenClosed = NO;
    self.prefsWindow.title = [self tr:@"Einstellungen — SCSI-Hasi" en:@"Preferences — SCSI-Hasi"];
    [self.prefsWindow center];
    NSView *v = self.prefsWindow.contentView;
    CGFloat dy = winH - 325.0;

    NSTextField *hdr = [NSTextField labelWithString:[self tr:@"Start- & Anzeigemodus:" en:@"Startup & Display Mode:"]];
    hdr.font = [NSFont boldSystemFontOfSize:13];
    hdr.frame = NSMakeRect(20, 282 + dy, 440, 22);
    [v addSubview:hdr];

    NSButton *dockRadio = [NSButton radioButtonWithTitle:[self tr:@"Eigenständige App (Dock & Hauptfenster)" en:@"Standalone App (Dock & Main Window)"]
                                                  target:self action:@selector(modeRadioChanged:)];
    dockRadio.tag = 0; dockRadio.frame = NSMakeRect(24, 250 + dy, 430, 22);
    dockRadio.state = !self.menuBarMode ? NSControlStateValueOn : NSControlStateValueOff;
    [v addSubview:dockRadio];

    NSButton *menuRadio = [NSButton radioButtonWithTitle:[self tr:@"Menüleisten-App (Oben in der Finder-Leiste einnisten)" en:@"Menu Bar App (Reside in top macOS Menu Bar)"]
                                                  target:self action:@selector(modeRadioChanged:)];
    menuRadio.tag = 1; menuRadio.frame = NSMakeRect(24, 222 + dy, 430, 22);
    menuRadio.state = self.menuBarMode ? NSControlStateValueOn : NSControlStateValueOff;
    [v addSubview:menuRadio];

    NSButton *loginCheck = [NSButton checkboxWithTitle:[self tr:@"SCSI-Hasi automatisch bei der Anmeldung starten" en:@"Launch SCSI-Hasi automatically at login"]
                                                target:self action:@selector(loginItemChanged:)];
    loginCheck.frame = NSMakeRect(24, 188 + dy, 430, 22);
    loginCheck.state = [[NSUserDefaults standardUserDefaults] boolForKey:@"LaunchAtLogin"] ? NSControlStateValueOn : NSControlStateValueOff;
    [v addSubview:loginCheck];

    NSTextField *ptHdr = [NSTextField labelWithString:[self tr:@"Raw SCSI Pass-Through (Direct CDB auf Festplatten/SyQuest):" en:@"Raw SCSI Pass-Through (Direct CDB on Disks/SyQuest):"]];
    ptHdr.font = [NSFont boldSystemFontOfSize:13];
    ptHdr.frame = NSMakeRect(20, 146 + dy, 440, 22);
    [v addSubview:ptHdr];

    BOOL installed = [self isRawPassthroughInstalled];
    NSButton *ptBtn = [NSButton buttonWithTitle:installed
        ? [self tr:@"✅ Raw Pass-Through Kext aktiv (Neu installieren)" en:@"✅ Raw Pass-Through Kext Active (Reinstall)"]
        : [self tr:@"🔓 Raw SCSI Pass-Through aktivieren (Codeless Kext)" en:@"🔓 Enable Raw SCSI Pass-Through (Codeless Kext)"]
                                         target:self action:@selector(installRawPassthroughKext:)];
    ptBtn.frame = NSMakeRect(22, 112 + dy, 436, 30);
    [v addSubview:ptBtn];

    NSTextField *mailHdr = [NSTextField labelWithString:[self tr:@"E-Mail-Report bei Abschluss (LL-Format / Backup / Restore):" en:@"Email Report on Completion (LL-Format / Backup / Restore):"]];
    mailHdr.font = [NSFont boldSystemFontOfSize:13];
    mailHdr.frame = NSMakeRect(20, 74 + dy, 440, 22);
    [v addSubview:mailHdr];

    NSButton *mailEnableChk = [NSButton checkboxWithTitle:[self tr:@"E-Mail-Benachrichtigung aktivieren" en:@"Enable email notification"]
                                                   target:self action:@selector(mailPrefChanged:)];
    mailEnableChk.tag = 200;
    mailEnableChk.frame = NSMakeRect(24, 48 + dy, 430, 22);
    mailEnableChk.state = [ud boolForKey:@"MailEnabled"] ? NSControlStateValueOn : NSControlStateValueOff;
    [v addSubview:mailEnableChk];

    NSTextField *toLbl = [NSTextField labelWithString:[self tr:@"Empfänger-Adresse:" en:@"Recipient Address:"]];
    toLbl.frame = NSMakeRect(24, 20 + dy, 135, 20);
    [v addSubview:toLbl];

    NSTextField *toFld = [[NSTextField alloc] initWithFrame:NSMakeRect(162, 18 + dy, 294, 22)];
    toFld.tag = 201;
    toFld.placeholderString = @"name@beispiel.de";
    toFld.stringValue = [ud stringForKey:@"MailTo"] ?: @"";
    [v addSubview:toFld];

    NSButton *smtpChk = [NSButton checkboxWithTitle:[self tr:@"Eigener SMTP-Server (ohne Apple Mail — Passwort optional aus Schlüsselbund)" en:@"Custom SMTP Server (without Apple Mail — password optional from Keychain)"]
                                             target:self action:@selector(toggleSMTPFields:)];
    smtpChk.tag = 202;
    smtpChk.frame = NSMakeRect(24, -10 + dy, 436, 22);
    smtpChk.state = useSMTP ? NSControlStateValueOn : NSControlStateValueOff;
    [v addSubview:smtpChk];

    if (useSMTP) {
        NSTextField *hLbl = [NSTextField labelWithString:@"SMTP Host:"];
        hLbl.frame = NSMakeRect(24, 124, 135, 20);
        [v addSubview:hLbl];
        NSTextField *hFld = [[NSTextField alloc] initWithFrame:NSMakeRect(162, 122, 294, 22)];
        hFld.tag = 203; hFld.placeholderString = @"smtp.web.de";
        hFld.stringValue = [ud stringForKey:@"MailHost"] ?: @"";
        [v addSubview:hFld];

        NSTextField *pLbl = [NSTextField labelWithString:@"SMTP Port (587/465):"];
        pLbl.frame = NSMakeRect(24, 96, 135, 20);
        [v addSubview:pLbl];
        NSTextField *pFld = [[NSTextField alloc] initWithFrame:NSMakeRect(162, 94, 294, 22)];
        pFld.tag = 204; pFld.placeholderString = @"587";
        NSInteger sp = [ud integerForKey:@"MailPort"];
        pFld.stringValue = sp > 0 ? [NSString stringWithFormat:@"%ld", (long)sp] : @"587";
        [v addSubview:pFld];

        NSTextField *uLbl = [NSTextField labelWithString:[self tr:@"SMTP Benutzer:" en:@"SMTP User:"]];
        uLbl.frame = NSMakeRect(24, 68, 135, 20);
        [v addSubview:uLbl];
        NSTextField *uFld = [[NSTextField alloc] initWithFrame:NSMakeRect(162, 66, 294, 22)];
        uFld.tag = 205; uFld.placeholderString = @"name@beispiel.de";
        uFld.stringValue = [ud stringForKey:@"MailUser"] ?: @"";
        [v addSubview:uFld];

        NSTextField *pwLbl = [NSTextField labelWithString:[self tr:@"SMTP Passwort (leer=Keychain):" en:@"SMTP Password (empty=Keychain):"]];
        pwLbl.frame = NSMakeRect(24, 40, 185, 20);
        [v addSubview:pwLbl];
        NSSecureTextField *pwFld = [[NSSecureTextField alloc] initWithFrame:NSMakeRect(212, 38, 244, 22)];
        pwFld.tag = 206;
        pwFld.stringValue = [ud stringForKey:@"MailPass"] ?: @"";
        [v addSubview:pwFld];
    }

    NSButton *testBtn = [NSButton buttonWithTitle:[self tr:@"✉️ Test-E-Mail senden" en:@"✉️ Send Test Email"]
                                           target:self action:@selector(testMailSettingsAction:)];
    testBtn.frame = NSMakeRect(24, 10, 190, 26);
    [v addSubview:testBtn];

    NSButton *saveBtn = [NSButton buttonWithTitle:[self tr:@"💾 Speichern" en:@"💾 Save"]
                                           target:self action:@selector(saveMailSettingsAction:)];
    saveBtn.frame = NSMakeRect(316, 10, 140, 26);
    saveBtn.keyEquivalent = @"\r";
    [v addSubview:saveBtn];

    [self.prefsWindow makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

- (void)collectMailFieldsFromPrefs {
    if (!self.prefsWindow) return;
    NSUserDefaults *ud = [NSUserDefaults standardUserDefaults];
    for (NSView *sub in self.prefsWindow.contentView.subviews) {
        if (sub.tag == 200 && [sub isKindOfClass:[NSButton class]]) {
            [ud setBool:(((NSButton *)sub).state == NSControlStateValueOn) forKey:@"MailEnabled"];
        } else if (sub.tag == 202 && [sub isKindOfClass:[NSButton class]]) {
            [ud setBool:(((NSButton *)sub).state == NSControlStateValueOn) forKey:@"MailUseSMTP"];
        } else if (sub.tag == 201 && [sub isKindOfClass:[NSTextField class]]) {
            [ud setObject:((NSTextField *)sub).stringValue forKey:@"MailTo"];
        } else if (sub.tag == 203 && [sub isKindOfClass:[NSTextField class]]) {
            [ud setObject:((NSTextField *)sub).stringValue forKey:@"MailHost"];
        } else if (sub.tag == 204 && [sub isKindOfClass:[NSTextField class]]) {
            [ud setInteger:[((NSTextField *)sub).stringValue integerValue] forKey:@"MailPort"];
        } else if (sub.tag == 205 && [sub isKindOfClass:[NSTextField class]]) {
            [ud setObject:((NSTextField *)sub).stringValue forKey:@"MailUser"];
        } else if (sub.tag == 206 && [sub isKindOfClass:[NSTextField class]]) {
            [ud setObject:((NSTextField *)sub).stringValue forKey:@"MailPass"];
        }
    }
    [ud synchronize];
}

- (void)mailPrefChanged:(NSButton *)sender {
    [self collectMailFieldsFromPrefs];
}

- (void)toggleSMTPFields:(NSButton *)sender {
    [self collectMailFieldsFromPrefs];
    [self showPreferencesWindow:nil];
}

- (void)saveMailSettingsAction:(id)sender {
    [self collectMailFieldsFromPrefs];
    self.statusLabel.stringValue = [self tr:@"E-Mail-Einstellungen gespeichert." en:@"Email settings saved."];
}

- (void)testMailSettingsAction:(NSButton *)sender {
    [self collectMailFieldsFromPrefs];
    sender.enabled = NO;
    NSString *hostName = [[NSHost currentHost] localizedName] ?: @"Mac";
    NSString *body = [NSString stringWithFormat:
        @"Hallo Tom, dies ist eine Test-Nachricht von SCSI-Hasi (macOS — %@)!\n"
        @"Wenn du diese Mail liest, funktioniert der E-Mail-Report einwandfrei.", hostName];
    [self sendReportEmailWithSubject:[NSString stringWithFormat:@"[SCSI-Hasi] Test-Report (%@)", hostName]
                                body:body
                          completion:^(BOOL ok, NSString *info) {
        sender.enabled = YES;
        NSAlert *a = [[NSAlert alloc] init];
        a.messageText = ok ? [self tr:@"Test-E-Mail erfolgreich gesendet!" en:@"Test email sent successfully!"]
                           : [self tr:@"E-Mail-Versand fehlgeschlagen" en:@"Email sending failed"];
        a.informativeText = ok ? [self tr:@"Prüfe gleich deinen Posteingang." en:@"Check your inbox shortly."] : info;
        [a addButtonWithTitle:@"OK"];
        [a runModal];
    }];
}

- (void)notifyJobDone:(NSString *)jobName device:(NSString *)devInfo result:(NSString *)resText elapsed:(NSTimeInterval)sec {
    NSUserDefaults *ud = [NSUserDefaults standardUserDefaults];
    if (![ud boolForKey:@"MailEnabled"]) return;
    NSString *hostName = [[NSHost currentHost] localizedName] ?: @"Mac";
    NSString *subj = [NSString stringWithFormat:@"[SCSI-Hasi] %@: %@", jobName, devInfo];
    NSString *body = [NSString stringWithFormat:
        @"SCSI-Hasi Report (macOS — %@)\n"
        @"========================================\n"
        @"Aufgabe / Task : %@\n"
        @"Gerät / Device : %@\n"
        @"Dauer / Time   : %.0f s (%.1f min)\n"
        @"Ergebnis       : %@\n",
        hostName, jobName, devInfo, sec, sec / 60.0, resText];
    [self sendReportEmailWithSubject:subj body:body completion:nil];
}

- (void)sendReportEmailWithSubject:(NSString *)subject body:(NSString *)body completion:(void (^)(BOOL ok, NSString *info))completion {
    NSUserDefaults *ud = [NSUserDefaults standardUserDefaults];
    NSString *toAddr = [[ud stringForKey:@"MailTo"] ?: @"" stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    if (toAddr.length == 0) {
        if (completion) completion(NO, [self tr:@"Keine Empfänger-Adresse eingetragen." en:@"No recipient email configured."]);
        return;
    }

    BOOL useSMTP = [ud boolForKey:@"MailUseSMTP"];
    NSString *host = [[ud stringForKey:@"MailHost"] ?: @"" stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    NSInteger port = [ud integerForKey:@"MailPort"] ?: 587;
    NSString *user = [[ud stringForKey:@"MailUser"] ?: @"" stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    NSString *pass = [ud stringForKey:@"MailPass"] ?: @"";

    dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
        if (!useSMTP || host.length == 0) {
            NSString *escSubj = [[subject stringByReplacingOccurrencesOfString:@"\\" withString:@"\\\\"] stringByReplacingOccurrencesOfString:@"\"" withString:@"\\\""];
            NSString *escBody = [[body stringByReplacingOccurrencesOfString:@"\\" withString:@"\\\\"] stringByReplacingOccurrencesOfString:@"\"" withString:@"\\\""];
            NSString *escTo   = [[toAddr stringByReplacingOccurrencesOfString:@"\\" withString:@"\\\\"] stringByReplacingOccurrencesOfString:@"\"" withString:@"\\\""];

            NSString *asSrc = [NSString stringWithFormat:
                @"tell application \"Mail\"\n"
                @"    set newMsg to make new outgoing message with properties {subject:\"%@\", content:\"%@\" & return, visible:false}\n"
                @"    tell newMsg\n"
                @"        make new to recipient at end of to recipients with properties {address:\"%@\"}\n"
                @"        send\n"
                @"    end tell\n"
                @"end tell", escSubj, escBody, escTo];

            NSDictionary *err = nil;
            NSAppleScript *as = [[NSAppleScript alloc] initWithSource:asSrc];
            NSAppleEventDescriptor *res = [as executeAndReturnError:&err];
            BOOL ok = (res != nil && !err);
            NSInteger errCode = [err[NSAppleScriptErrorNumber] integerValue];
            __block NSString *errMsg = err[NSAppleScriptErrorMessage] ?: @"OK";

            dispatch_async(dispatch_get_main_queue(), ^{
                if (!ok && errCode == -1743) {
                    [[NSWorkspace sharedWorkspace] openURL:[NSURL URLWithString:@"x-apple.systempreferences:com.apple.preference.security?Privacy_Automation"]];
                    errMsg = [self tr:@"Bitte in Systemeinstellungen → Datenschutz & Sicherheit → Automation den Haken bei SCSI-Hasi → Mail setzen!"
                                      en:@"Please enable SCSI-Hasi → Mail in System Settings → Privacy & Security → Automation!"];
                }
                if (completion) completion(ok, ok ? @"OK" : errMsg);
            });
            return;
        }

        NSDictionary *payload = @{
            @"to": toAddr, @"host": host, @"port": @(port),
            @"user": user, @"pass": pass, @"subject": subject, @"body": body
        };
        NSData *jsonData = [NSJSONSerialization dataWithJSONObject:payload options:0 error:nil];
        [jsonData writeToFile:@"/tmp/scsi_hasi_mail.json" atomically:YES];

        NSString *py =
            @"import json, smtplib, ssl, socket, subprocess\n"
            @"from email.message import EmailMessage\n"
            @"cfg = json.load(open('/tmp/scsi_hasi_mail.json'))\n"
            @"host = cfg['host'].strip()\n"
            @"port = int(cfg['port'] or 587)\n"
            @"user = cfg['user'].strip() or cfg['to'].strip()\n"
            @"pw = cfg['pass']\n"
            @"if not pw and host:\n"
            @"    r = subprocess.run(['security', 'find-internet-password', '-s', host, '-w'], capture_output=True, text=True)\n"
            @"    if r.returncode == 0: pw = r.stdout.strip()\n"
            @"msg = EmailMessage()\n"
            @"msg['Subject'] = cfg['subject']\n"
            @"msg['From'] = user or f'scsi-hasi@{socket.gethostname()}'\n"
            @"msg['To'] = cfg['to']\n"
            @"msg.set_content(cfg['body'])\n"
            @"ctx = ssl.create_default_context()\n"
            @"if port == 465:\n"
            @"    with smtplib.SMTP_SSL(host, port, timeout=20, context=ctx) as s:\n"
            @"        if user and pw: s.login(user, pw)\n"
            @"        s.send_message(msg)\n"
            @"else:\n"
            @"    with smtplib.SMTP(host, port, timeout=20) as s:\n"
            @"        s.ehlo(); s.starttls(context=ctx); s.ehlo()\n"
            @"        if user and pw: s.login(user, pw)\n"
            @"        s.send_message(msg)\n"
            @"print('OK')\n";
        [py writeToFile:@"/tmp/scsi_hasi_mail.py" atomically:YES encoding:NSUTF8StringEncoding error:nil];

        NSTask *t = [[NSTask alloc] init];
        t.launchPath = @"/usr/bin/python3";
        t.arguments = @[@"/tmp/scsi_hasi_mail.py"];
        NSPipe *p = [NSPipe pipe];
        t.standardOutput = p;
        t.standardError = p;
        [t launch];
        [t waitUntilExit];
        NSString *out = [[NSString alloc] initWithData:[[p fileHandleForReading] readDataToEndOfFile] encoding:NSUTF8StringEncoding] ?: @"";
        [[NSFileManager defaultManager] removeItemAtPath:@"/tmp/scsi_hasi_mail.json" error:nil];
        [[NSFileManager defaultManager] removeItemAtPath:@"/tmp/scsi_hasi_mail.py" error:nil];

        BOOL ok = (t.terminationStatus == 0);
        NSString *lastLine = [[out componentsSeparatedByCharactersInSet:[NSCharacterSet newlineCharacterSet]] filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:@"length > 0"]].lastObject ?: @"OK";
        dispatch_async(dispatch_get_main_queue(), ^{
            if (completion) completion(ok, ok ? @"OK" : lastLine);
        });
    });
}

- (void)installRawPassthroughKext:(id)sender {
    NSString *plist =
@"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
@"<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://apple.com\">\n"
@"<plist version=\"1.0\">\n<dict>\n"
@"  <key>CFBundleDevelopmentRegion</key><string>English</string>\n"
@"  <key>CFBundleIdentifier</key><string>org.scasihasi.universal-passthrough</string>\n"
@"  <key>CFBundleInfoDictionaryVersion</key><string>6.0</string>\n"
@"  <key>CFBundleName</key><string>SCSI-Hasi-UniversalSCSI</string>\n"
@"  <key>CFBundlePackageType</key><string>KEXT</string>\n"
@"  <key>CFBundleShortVersionString</key><string>1.0</string>\n"
@"  <key>CFBundleVersion</key><string>1</string>\n"
@"  <key>IOKitPersonalities</key><dict>\n"
@"    <key>UniversalSCSIBlockPassthrough</key><dict>\n"
@"      <key>CFBundleIdentifier</key><string>com.apple.iokit.IOSCSIBlockCommandsDevice</string>\n"
@"      <key>IOClass</key><string>IOSCSIPeripheralDeviceType00</string>\n"
@"      <key>IOProviderClass</key><string>IOSCSIPeripheralDeviceNub</string>\n"
@"      <key>Peripheral Device Type</key><integer>0</integer>\n"
@"      <key>IOProbeScore</key><integer>50000</integer>\n"
@"      <key>IOUserClientClass</key><string>SCSITaskUserClient</string>\n"
@"      <key>IOMediaIcon</key><dict>\n"
@"        <key>CFBundleIdentifier</key><string>com.apple.iokit.IOStorageFamily</string>\n"
@"        <key>IOBundleResourceFile</key><string>External.icns</string>\n"
@"      </dict>\n"
@"    </dict>\n"
@"    <key>UniversalSCSINubPassthrough</key><dict>\n"
@"      <key>CFBundleIdentifier</key><string>com.apple.iokit.IOSCSIArchitectureModelFamily</string>\n"
@"      <key>IOClass</key><string>IOSCSIPeripheralDeviceNub</string>\n"
@"      <key>IOProviderClass</key><string>IOSCSIProtocolServices</string>\n"
@"      <key>IOProbeScore</key><integer>50000</integer>\n"
@"      <key>IOUserClientClass</key><string>SCSITaskUserClient</string>\n"
@"    </dict>\n"
@"  </dict>\n"
@"  <key>OSBundleLibraries</key><dict>\n"
@"    <key>com.apple.iokit.IOSCSIArchitectureModelFamily</key><string>2.0.0</string>\n"
@"    <key>com.apple.iokit.IOSCSIBlockCommandsDevice</key><string>2.0.0</string>\n"
@"  </dict>\n"
@"</dict>\n</plist>\n";

    NSString *tmpPlist = @"/tmp/scsi_hasi_universal.plist";
    [plist writeToFile:tmpPlist atomically:YES encoding:NSUTF8StringEncoding error:nil];

    NSString *cmd = @"rm -rf /Library/Extensions/SCSI-Hasi-Passthrough.kext /Library/Extensions/SCSI-Hasi-UniversalSCSI.kext && "
                    @"mkdir -p /Library/Extensions/SCSI-Hasi-UniversalSCSI.kext/Contents && "
                    @"cp /tmp/scsi_hasi_universal.plist /Library/Extensions/SCSI-Hasi-UniversalSCSI.kext/Contents/Info.plist && "
                    @"chown -R root:wheel /Library/Extensions/SCSI-Hasi-UniversalSCSI.kext && "
                    @"chmod -R 755 /Library/Extensions/SCSI-Hasi-UniversalSCSI.kext && "
                    @"kextcache -i / >/dev/null 2>&1 || true; "
                    @"kmutil load -p /Library/Extensions/SCSI-Hasi-UniversalSCSI.kext 2>&1 || true";
    NSString *scriptSrc = [NSString stringWithFormat:@"do shell script \"%@\" with administrator privileges", cmd];
    NSDictionary *err = nil;
    NSAppleScript *script = [[NSAppleScript alloc] initWithSource:scriptSrc];
    NSAppleEventDescriptor *res = [script executeAndReturnError:&err];
    NSString *outMsg = res.stringValue ?: @"";

    [self triggerProbeWithClear:YES];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.8 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        [self triggerProbeWithClear:NO];
        [self refreshControllers];
    });

    [self showPreferencesWindow:nil];
    if ([outMsg containsString:@"System Policy"] || [outMsg containsString:@"not approved"] || [outMsg containsString:@"Extension"]) {
        self.statusLabel.stringValue = [self tr:
            @"Kext installiert — bitte in Systemeinstellungen → Datenschutz & Sicherheit erlauben & neu starten!"
            en:
            @"Kext installed — please allow in System Settings → Privacy & Security and reboot!"];
    } else {
        self.statusLabel.stringValue = [self tr:
            @"Raw Pass-Through Kext geladen & Bus neu gescannt! (Falls noch gesperrt: 1x Mac neu starten)"
            en:
            @"Raw Pass-Through Kext loaded & bus rescanned! (If still locked: reboot Mac once)"];
    }
}

- (void)modeRadioChanged:(NSButton *)sender {
    self.menuBarMode = (sender.tag == 1);
    [[NSUserDefaults standardUserDefaults] setBool:self.menuBarMode forKey:@"MenuBarMode"];
    [[NSUserDefaults standardUserDefaults] synchronize];
    [self applyAppMode];
    [self.prefsWindow makeKeyAndOrderFront:nil];
}

- (void)loginItemChanged:(NSButton *)sender {
    BOOL enable = (sender.state == NSControlStateValueOn);
    [[NSUserDefaults standardUserDefaults] setBool:enable forKey:@"LaunchAtLogin"];
    [[NSUserDefaults standardUserDefaults] synchronize];

    NSString *dir = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/LaunchAgents"];
    NSString *plistPath = [dir stringByAppendingPathComponent:@"de.thomasconrads.SCSI-Hasi.plist"];

    if (enable) {
        [[NSFileManager defaultManager] createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];
        NSDictionary *plist = @{
            @"Label": @"de.thomasconrads.SCSI-Hasi",
            @"ProgramArguments": @[@"/usr/bin/open", @"-a", @"/Applications/SCSI-Hasi.app"],
            @"RunAtLoad": @YES
        };
        [plist writeToFile:plistPath atomically:YES];
        self.statusLabel.stringValue = [self tr:@"Autostart (LaunchAgent) aktiviert." en:@"Launch at login (LaunchAgent) enabled."];
    } else {
        [[NSFileManager defaultManager] removeItemAtPath:plistPath error:nil];
        self.statusLabel.stringValue = [self tr:@"Autostart deaktiviert." en:@"Launch at login disabled."];
    }
}

- (void)showAboutWindow:(id)sender {
    static NSWindow *aboutWin = nil;
    if (aboutWin) { [aboutWin close]; aboutWin = nil; }

    aboutWin = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 420, 315)
                                           styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable)
                                             backing:NSBackingStoreBuffered defer:NO];
    aboutWin.releasedWhenClosed = NO;
    aboutWin.title = [self tr:@"Über SCSI-Hasi" en:@"About SCSI-Hasi"];
    [aboutWin center];
    NSView *v = aboutWin.contentView;

    NSButton *bigBunny = [[NSButton alloc] initWithFrame:NSMakeRect(146, 170, 128, 128)];
    bigBunny.bordered = NO;
    bigBunny.image = [NSImage imageNamed:NSImageNameApplicationIcon] ?: [NSApp applicationIconImage];
    bigBunny.imageScaling = NSImageScaleProportionallyUpOrDown;
    [v addSubview:bigBunny];

    NSTextField *nameLbl = [NSTextField labelWithString:@"SCSI-Hasi"];
    nameLbl.font = [NSFont fontWithName:@"Menlo-Bold" size:20] ?: [NSFont boldSystemFontOfSize:20];
    nameLbl.alignment = NSTextAlignmentCenter;
    nameLbl.frame = NSMakeRect(20, 138, 380, 26);
    [v addSubview:nameLbl];

    NSTextField *verLbl = [NSTextField labelWithString:@"Version 1.0 (Universal x86_64 / arm64)"];
    verLbl.font = [NSFont systemFontOfSize:11];
    verLbl.textColor = [NSColor secondaryLabelColor];
    verLbl.alignment = NSTextAlignmentCenter;
    verLbl.frame = NSMakeRect(20, 118, 380, 18);
    [v addSubview:verLbl];

    NSTextField *descLbl = [NSTextField labelWithString:[self tr:
        @"Universal SCSI Bus Manager für macOS.\n© 2026 Tom Conrads & Gemini · GNU GPL v3\nHAFTUNGSAUSSCHLUSS: Nutzung auf eigenes Risiko!"
        en:
        @"Universal SCSI Bus Manager for macOS.\n© 2026 Tom Conrads & Gemini · GNU GPL v3\nDISCLAIMER: Use at your own risk!"]];
    descLbl.font = [NSFont systemFontOfSize:11.5];
    descLbl.alignment = NSTextAlignmentCenter;
    descLbl.frame = NSMakeRect(20, 44, 380, 66);
    [v addSubview:descLbl];

    bigBunny.target = self;
    bigBunny.action = @selector(handleBunnyClick:);
    objc_setAssociatedObject(bigBunny, "descLbl", descLbl, OBJC_ASSOCIATION_ASSIGN);
    objc_setAssociatedObject(bigBunny, "clicks", @(0), OBJC_ASSOCIATION_RETAIN);

    [aboutWin makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

- (void)handleBunnyClick:(NSButton *)sender {
    NSNumber *c = objc_getAssociatedObject(sender, "clicks");
    int count = [c intValue] + 1;
    objc_setAssociatedObject(sender, "clicks", @(count), OBJC_ASSOCIATION_RETAIN);

    NSRect orig = sender.frame;
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext *ctx) {
        ctx.duration = 0.10; sender.animator.frame = NSOffsetRect(orig, 0, 14);
    } completionHandler:^{
        [NSAnimationContext runAnimationGroup:^(NSAnimationContext *ctx) {
            ctx.duration = 0.10; sender.animator.frame = orig;
        } completionHandler:nil];
    }];

    if (count >= 3) {
        [[NSSound soundNamed:@"Sosumi"] ?: [NSSound soundNamed:@"Basso"] play];
        NSTextField *desc = objc_getAssociatedObject(sender, "descLbl");
        desc.textColor = [NSColor systemRedColor];
        desc.font = [NSFont fontWithName:@"Menlo-Bold" size:11] ?: [NSFont boldSystemFontOfSize:11];
        desc.stringValue = [self tr:
            @"⚠️ DAS IST KEIN GEWÖHNLICHES KARNICKEL! ⚠️\nDas ist ein KILLER! Mit riesigen, spitzen... ZÄHNEN!\nZücke die Heilige Handgranate von Antiochia!"
            en:
            @"⚠️ THAT'S NO ORDINARY RABBIT! ⚠️\nIt's a KILLER! With huge, sharp... TEETH!\nBring forth the Holy Hand Grenade of Antioch!"];
        self.statusLabel.stringValue = [self tr:@"⚠️ ALARM: Killer-Karnickel auf dem SCSI-Bus gesichtet!" en:@"⚠️ ALERT: Killer Rabbit spotted on the SCSI bus!"];

        NSView *container = sender.superview;
        if (!objc_getAssociatedObject(sender, "grenadeBtn")) {
            NSButton *grenadeBtn = [NSButton buttonWithTitle:[self tr:@"💣 Heilige Handgranate zünden" en:@"💣 Throw Holy Hand Grenade"]
                                                      target:self action:@selector(throwHolyHandGrenade:)];
            grenadeBtn.frame = NSMakeRect(95, 10, 230, 30);
            [container addSubview:grenadeBtn];
            objc_setAssociatedObject(grenadeBtn, "descLbl", desc, OBJC_ASSOCIATION_ASSIGN);
            objc_setAssociatedObject(grenadeBtn, "bunnyBtn", sender, OBJC_ASSOCIATION_ASSIGN);
            objc_setAssociatedObject(sender, "grenadeBtn", grenadeBtn, OBJC_ASSOCIATION_RETAIN);
        }
        objc_setAssociatedObject(sender, "clicks", @(0), OBJC_ASSOCIATION_RETAIN);
    }
}

- (void)playExplosionSound {
    int sampleRate = 44100, numSamples = (int)(sampleRate * 1.4), dataSize = numSamples * 2;
    NSMutableData *wav = [NSMutableData dataWithLength:44 + dataSize];
    uint8_t *b = (uint8_t *)wav.mutableBytes;
    memcpy(b, "RIFF", 4); *(uint32_t *)(b + 4) = 36 + dataSize; memcpy(b + 8, "WAVEfmt ", 8);
    *(uint32_t *)(b + 16) = 16; *(uint16_t *)(b + 20) = 1; *(uint16_t *)(b + 22) = 1;
    *(uint32_t *)(b + 24) = sampleRate; *(uint32_t *)(b + 28) = sampleRate * 2;
    *(uint16_t *)(b + 32) = 2; *(uint16_t *)(b + 34) = 16;
    memcpy(b + 36, "data", 4); *(uint32_t *)(b + 40) = dataSize;

    int16_t *samples = (int16_t *)(b + 44);
    uint32_t seed = 0x1337BEEF; double phase = 0.0;
    for (int i = 0; i < numSamples; i++) {
        double t = (double)i / sampleRate;
        seed = seed * 1664525 + 1013904223;
        double noise = ((double)(seed >> 16) / 32768.0) - 1.0;
        double freq = 95.0 * exp(-t * 3.5) + 32.0;
        phase += 2.0 * M_PI * freq / sampleRate;
        double val = (noise * exp(-t * 42.0) * 0.95) + (sin(phase) * exp(-t * 2.8) * 0.85) + (noise * exp(-t * 2.8) * 0.25);
        samples[i] = (int16_t)(fmax(-1.0, fmin(1.0, val)) * 32000.0);
    }
    static NSSound *explosionSound = nil;
    explosionSound = [[NSSound alloc] initWithData:wav];
    [explosionSound play];
}

- (void)throwHolyHandGrenade:(NSButton *)sender {
    sender.enabled = NO;
    NSTextField *desc = objc_getAssociatedObject(sender, "descLbl");
    NSButton *bunny = objc_getAssociatedObject(sender, "bunnyBtn");
    NSWindow *win = sender.window;
    NSView *content = win.contentView;

    NSArray *steps = self.isGerman ? @[
        @"📜 „Zähle bis Drei! Nicht bis Vier, nicht bis Zwei...“",
        @"1️⃣ „Eins!...“", @"2️⃣ „Zwei!...“", @"5️⃣ „Fünf!“ — („Drei, Herr!“)",
        @"3️⃣ „DREI!“ 💥",
        @"✨ „Amen.“ Das Killer-Karnickel ist besänftigt.\n50-Pol Centronics Terminierung sitzt bombenfest!"
    ] : @[
        @"📜 \"Count to Three! No more, no less...\"",
        @"1️⃣ \"One!...\"", @"2️⃣ \"Two!...\"", @"5️⃣ \"Five!\" — (\"Three, sir!\")",
        @"3️⃣ \"THREE!\" 💥",
        @"✨ \"Amen.\" The Killer Rabbit is appeased.\n50-pin Centronics termination is rock solid!"
    ];

    for (NSUInteger i = 0; i < steps.count; i++) {
        double delay = (i == 5) ? (i * 1.65 + 1.4) : (i * 1.65);
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(delay * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
            desc.stringValue = steps[i];
            self.statusLabel.stringValue = steps[i];
            if (i < 4) { [[NSSound soundNamed:@"Tink"] play]; }
            else if (i == 4) {
                [self playExplosionSound];
                NSRect bounds = content.bounds;
                NSImage *mushroomImg = [[NSImage alloc] initWithSize:bounds.size];
                [mushroomImg lockFocus];
                [[[NSGradient alloc] initWithColors:@[[NSColor colorWithCalibratedRed:0.04 green:0.02 blue:0.02 alpha:0.97],
                                                      [NSColor colorWithCalibratedRed:0.22 green:0.06 blue:0.02 alpha:0.97],
                                                      [NSColor colorWithCalibratedRed:0.45 green:0.14 blue:0.03 alpha:0.97]]] drawInRect:bounds angle:-90.0];
                CGFloat cx = bounds.size.width * 0.5;
                [[[NSGradient alloc] initWithStartingColor:[NSColor colorWithCalibratedRed:1.0 green:0.85 blue:0.4 alpha:0.9]
                                               endingColor:[NSColor colorWithCalibratedRed:0.8 green:0.25 blue:0.05 alpha:0.0]]
                 drawInBezierPath:[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(cx - 175, 8, 350, 42)] relativeCenterPosition:NSZeroPoint];
                [[NSColor colorWithCalibratedRed:0.35 green:0.22 blue:0.16 alpha:0.85] setFill];
                [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(cx - 125, 16, 250, 22)] fill];

                NSBezierPath *stem = [NSBezierPath bezierPath];
                [stem moveToPoint:NSMakePoint(cx - 42, 24)];
                [stem curveToPoint:NSMakePoint(cx - 22, 160) controlPoint1:NSMakePoint(cx - 24, 65) controlPoint2:NSMakePoint(cx - 28, 120)];
                [stem lineToPoint:NSMakePoint(cx + 22, 160)];
                [stem curveToPoint:NSMakePoint(cx + 42, 24) controlPoint1:NSMakePoint(cx + 28, 120) controlPoint2:NSMakePoint(cx + 24, 65)];
                [stem closePath];
                [[[NSGradient alloc] initWithColors:@[[NSColor colorWithCalibratedRed:0.30 green:0.14 blue:0.08 alpha:0.95],
                                                      [NSColor colorWithCalibratedRed:0.95 green:0.45 blue:0.10 alpha:0.98],
                                                      [NSColor colorWithCalibratedRed:1.00 green:0.85 blue:0.35 alpha:0.98],
                                                      [NSColor colorWithCalibratedRed:0.95 green:0.45 blue:0.10 alpha:0.98],
                                                      [NSColor colorWithCalibratedRed:0.30 green:0.14 blue:0.08 alpha:0.95]]] drawInBezierPath:stem angle:0.0];

                [[NSColor colorWithCalibratedRed:0.95 green:0.90 blue:0.85 alpha:0.45] setFill];
                [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(cx - 72, 102, 144, 16)] fill];
                [[NSColor colorWithCalibratedRed:0.26 green:0.15 blue:0.11 alpha:0.96] setFill];
                for (NSValue *val in @[[NSValue valueWithRect:NSMakeRect(cx - 132, 142, 95, 62)], [NSValue valueWithRect:NSMakeRect(cx + 37, 142, 95, 62)],
                                       [NSValue valueWithRect:NSMakeRect(cx - 115, 165, 110, 78)], [NSValue valueWithRect:NSMakeRect(cx + 5, 165, 110, 78)],
                                       [NSValue valueWithRect:NSMakeRect(cx - 82, 188, 164, 82)]])
                    [[NSBezierPath bezierPathWithOvalInRect:[val rectValue]] fill];

                [[[NSGradient alloc] initWithStartingColor:[NSColor colorWithCalibratedRed:1.0 green:0.96 blue:0.75 alpha:1.0]
                                               endingColor:[NSColor colorWithCalibratedRed:0.95 green:0.32 blue:0.04 alpha:0.95]]
                 drawInBezierPath:[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(cx - 108, 152, 216, 102)] relativeCenterPosition:NSZeroPoint];
                [[NSColor colorWithCalibratedRed:1.0 green:0.88 blue:0.45 alpha:0.85] setFill];
                for (NSValue *val in @[[NSValue valueWithRect:NSMakeRect(cx - 88, 164, 76, 48)], [NSValue valueWithRect:NSMakeRect(cx + 12, 164, 76, 48)],
                                       [NSValue valueWithRect:NSMakeRect(cx - 56, 182, 112, 56)]])
                    [[NSBezierPath bezierPathWithOvalInRect:[val rectValue]] fill];
                [mushroomImg unlockFocus];

                NSImageView *mushroomView = [[NSImageView alloc] initWithFrame:bounds];
                mushroomView.image = mushroomImg; mushroomView.alphaValue = 0.0;
                [content addSubview:mushroomView];

                NSView *flashView = [[NSView alloc] initWithFrame:bounds];
                flashView.wantsLayer = YES; flashView.layer.backgroundColor = [[NSColor whiteColor] CGColor];
                [content addSubview:flashView];

                [NSAnimationContext runAnimationGroup:^(NSAnimationContext *ctx) {
                    ctx.duration = 0.65; flashView.animator.alphaValue = 0.0; mushroomView.animator.alphaValue = 1.0;
                } completionHandler:^{
                    [flashView removeFromSuperview];
                    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.1 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
                        [NSAnimationContext runAnimationGroup:^(NSAnimationContext *ctx) {
                            ctx.duration = 0.8; mushroomView.animator.alphaValue = 0.0;
                        } completionHandler:^{ [mushroomView removeFromSuperview]; }];
                    });
                }];

                NSRect wf = win.frame;
                [NSAnimationContext runAnimationGroup:^(NSAnimationContext *ctx) {
                    ctx.duration = 0.06; [win.animator setFrame:NSOffsetRect(wf, 16, -10) display:YES];
                } completionHandler:^{
                    [NSAnimationContext runAnimationGroup:^(NSAnimationContext *ctx) {
                        ctx.duration = 0.06; [win.animator setFrame:NSOffsetRect(wf, -16, 10) display:YES];
                    } completionHandler:^{ [win setFrame:wf display:YES]; }];
                }];
            } else {
                [[NSSound soundNamed:@"Glass"] play];
                desc.textColor = [NSColor systemGreenColor];
                bunny.alphaValue = 1.0;
                [sender removeFromSuperview];
                objc_setAssociatedObject(bunny, "grenadeBtn", nil, OBJC_ASSOCIATION_RETAIN);
            }
        });
    }
}

@end
