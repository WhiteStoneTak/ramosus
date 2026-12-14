// Importing tabs from other browsers (Mori's, Arc's onboarding): Zen's
// workspaces and essentials, Firefox's windows, and Arc's sidebar (a copy
// of StorableSidebar.json in the home or Downloads folder, as Arc has no
// Linux build). The tabs of every workspace or window join Mori's tabs;
// essentials and Arc's favorites become favorites. Tabs come in unloaded,
// as restored tabs do. Safari bookmarks import through Chromium's native
// importer; Chrome bookmarks use its read-only Bookmarks JSON parser.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_IMPORT_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_IMPORT_H_

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "ui/gfx/image/image_skia.h"

class BrowserWindowInterface;

namespace mori {

enum class ImportSource { kZen, kFirefox, kArc, kChrome, kSafari };

// Whether a source's data can be read (checked in the background).
enum class SourceStatus { kAvailable, kNotFound, kBlocked };
struct SourceStatuses {
  SourceStatus arc = SourceStatus::kNotFound;
  SourceStatus zen = SourceStatus::kNotFound;
  SourceStatus firefox = SourceStatus::kNotFound;
  SourceStatus chrome = SourceStatus::kNotFound;
  SourceStatus safari = SourceStatus::kNotFound;
};
void ProbeImportSources(base::OnceCallback<void(SourceStatuses)> done);

// LaunchServices' installed application and its real icon on macOS. Other
// platforms use their session/profile probes and may not have a bundle icon.
base::FilePath ImportApplicationPath(ImportSource source);
gfx::ImageSkia ImportSourceIcon(ImportSource source);

// Ramosus's own app icon (empty where there is none to read).
gfx::ImageSkia RamosusAppIcon();

// Reads the source in the background, previews it, then imports its tabs or
// browser data into `browser`. Chrome bookmarks and native Safari settings
// have their own paths; Arc, Zen and Firefox keep the session import above.
// When Arc exposes several profiles, each selected profile instead becomes a
// separate Ramosus browser profile and window, preserving its source isolation.
void ImportTabs(BrowserWindowInterface* browser, ImportSource source);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_IMPORT_H_
