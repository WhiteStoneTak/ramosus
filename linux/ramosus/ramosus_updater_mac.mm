// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Sparkle 2 (MIT), embedded at Contents/Frameworks/Sparkle.framework by
// mac/tools/embed_sparkle.py and loaded here at run time: the browser builds
// and runs without it, and nothing about updates happens unless the app's
// Info.plist names a feed and its public EdDSA key. Sparkle verifies each
// update's EdDSA signature against that key before installing it.
//
// The selectors below are Sparkle 2.10's public API
// (SPUStandardUpdaterController.h, SPUUpdater.h); they are called through
// protocols because the headers are not part of the build.

#include "chrome/browser/ui/views/ramosus/ramosus_updater.h"

#import <AppKit/AppKit.h>

#include "base/command_line.h"

// Test only: installs without relaunching. A relaunch drops the command
// line, so a test instance would come back on the default profile
// (mac/tests/updater/check_updater.py passes this).
constexpr char kNoRelaunchForTests[] = "ramosus-updater-test-no-relaunch";

// SPUUpdaterDelegate's -updaterShouldRelaunchApplication: (Sparkle 2.10).
@interface RamosusUpdaterDelegate : NSObject
@end

@implementation RamosusUpdaterDelegate
- (BOOL)updaterShouldRelaunchApplication:(id)updater {
  return !base::CommandLine::ForCurrentProcess()->HasSwitch(kNoRelaunchForTests);
}
@end

@protocol RamosusSparkleUpdater <NSObject>
@property(nonatomic) BOOL automaticallyChecksForUpdates;
@property(nonatomic, readonly) BOOL canCheckForUpdates;
@end

@protocol RamosusSparkleController <NSObject>
- (instancetype)initWithStartingUpdater:(BOOL)startUpdater
                        updaterDelegate:(id)updaterDelegate
                     userDriverDelegate:(id)userDriverDelegate;
@property(nonatomic, readonly) id<RamosusSparkleUpdater> updater;
- (void)checkForUpdates:(id)sender;
@end

namespace mori {

namespace {

// The standard controller and its delegate (held weakly by Sparkle), for
// the life of the app.
id<RamosusSparkleController> __strong& Controller() {
  static id<RamosusSparkleController> __strong controller;
  return controller;
}

RamosusUpdaterDelegate* Delegate() {
  static RamosusUpdaterDelegate* __strong delegate =
      [[RamosusUpdaterDelegate alloc] init];
  return delegate;
}

NSString* InfoString(NSString* key) {
  id value = [NSBundle.mainBundle objectForInfoDictionaryKey:key];
  return [value isKindOfClass:NSString.class] ? value : nil;
}

// Both are needed: without the key Sparkle would accept unsigned updates
// served over HTTPS.
bool Configured() {
  return InfoString(@"SUFeedURL").length > 0 &&
         InfoString(@"SUPublicEDKey").length > 0;
}

Class ControllerClass() {
  NSString* path = [NSBundle.mainBundle.privateFrameworksPath
      stringByAppendingPathComponent:@"Sparkle.framework"];
  NSBundle* sparkle = [NSBundle bundleWithPath:path];
  if (!sparkle || ![sparkle load]) {
    return nil;
  }
  return NSClassFromString(@"SPUStandardUpdaterController");
}

// "Check for Updates…" under "About Ramosus" in the app menu; Sparkle's
// controller enables it only when a check can start.
void AddMenuItem(id<RamosusSparkleController> controller) {
  NSMenu* app_menu = NSApp.mainMenu.itemArray.firstObject.submenu;
  if (!app_menu ||
      [app_menu indexOfItemWithTarget:controller
                            andAction:@selector(checkForUpdates:)] >= 0) {
    return;
  }
  NSInteger about =
      [app_menu indexOfItemWithTarget:nil
                            andAction:@selector(orderFrontStandardAboutPanel:)];
  NSMenuItem* item =
      [[NSMenuItem alloc] initWithTitle:@"Check for Updates…"
                                 action:@selector(checkForUpdates:)
                          keyEquivalent:@""];
  item.target = controller;
  [app_menu insertItem:item atIndex:about >= 0 ? about + 1 : 1];
}

}  // namespace

bool UpdaterAvailable() {
  return Controller() != nil;
}

void StartUpdater() {
  static bool started = false;
  if (started) {
    return;
  }
  started = true;
  if (!Configured()) {
    return;
  }
  Class controller_class = ControllerClass();
  if (!controller_class) {
    return;
  }
  Controller() = [(id<RamosusSparkleController>)[controller_class alloc]
      initWithStartingUpdater:YES
              updaterDelegate:Delegate()
           userDriverDelegate:nil];
  AddMenuItem(Controller());
}

void CheckForUpdates() {
  if (Controller() && Controller().updater.canCheckForUpdates) {
    [Controller() checkForUpdates:nil];
  }
}

bool UpdatesCheckedAutomatically() {
  return Controller() && Controller().updater.automaticallyChecksForUpdates;
}

void SetUpdatesCheckedAutomatically(bool on) {
  if (Controller()) {
    Controller().updater.automaticallyChecksForUpdates = on;
  }
}

}  // namespace mori
