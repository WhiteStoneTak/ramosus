#include "chrome/browser/ui/views/ramosus/ramosus_import.h"

#import <AppKit/AppKit.h>

#include "base/files/file_path.h"
#include "ui/gfx/image/image_skia_util_mac.h"

namespace mori {

base::FilePath ImportApplicationPath(ImportSource source) {
  NSString* bundle_id = nil;
  switch (source) {
    case ImportSource::kArc:
      bundle_id = @"company.thebrowser.Browser";
      break;
    case ImportSource::kZen:
      bundle_id = @"app.zen-browser.zen";
      break;
    case ImportSource::kFirefox:
      bundle_id = @"org.mozilla.firefox";
      break;
    case ImportSource::kChrome:
      bundle_id = @"com.google.Chrome";
      break;
    case ImportSource::kSafari:
      bundle_id = @"com.apple.Safari";
      break;
  }
  NSURL* url = [[NSWorkspace sharedWorkspace]
      URLForApplicationWithBundleIdentifier:bundle_id];
  return url ? base::FilePath(url.path.UTF8String) : base::FilePath();
}

gfx::ImageSkia ImportSourceIcon(ImportSource source) {
  const base::FilePath path = ImportApplicationPath(source);
  if (path.empty()) {
    return {};
  }
  NSImage* icon = [[NSWorkspace sharedWorkspace]
      iconForFile:[NSString stringWithUTF8String:path.value().c_str()]];
  return icon ? gfx::ImageSkiaFromResizedNSImage(icon, NSMakeSize(64, 64))
              : gfx::ImageSkia();
}

gfx::ImageSkia RamosusAppIcon() {
  NSImage* icon = [NSApp applicationIconImage];
  return icon ? gfx::ImageSkiaFromResizedNSImage(icon, NSMakeSize(64, 64))
              : gfx::ImageSkia();
}

}  // namespace mori
