// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The import sheet: one glass sheet over the page for a whole import of
// Spaces (Arc, Zen, Firefox), from choosing what comes over, through the
// work itself, to the result. It replaces the chain of system dialogs and
// toasts the import used before (owner: "the import UI is ugly from start
// to finish").
//
//   Choose    the source's profiles as cards (its Spaces with their icons
//             and colours, what each holds, where it goes); a click toggles
//             a card; "Import" starts.
//   Working   the same cards show their progress one after another.
//   Finished  a summary; "Done" closes. Show All Spaces opens the list.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_IMPORT_SHEET_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_IMPORT_SHEET_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "ui/gfx/image/image_skia.h"

class BrowserWindowInterface;

namespace mori {

struct ImportSheetSpace {
  std::u16string name;
  // A Lucide name or an emoji ("" for none).
  std::string icon;
  // Up to two colours as 0xRRGGBB (none: a tint from the name).
  std::vector<uint32_t> colors;
};

struct ImportSheetCard {
  // Where the card's data goes.
  enum class Destination { kCurrent, kExisting, kNew };

  std::u16string title;
  Destination destination = Destination::kCurrent;
  // The Ramosus profile's name (kNew: the name it will get).
  std::u16string destination_name;
  size_t tabs = 0;
  size_t folders = 0;
  size_t favorites = 0;
  // Bookmarks (Chrome): shown instead of Spaces and tabs when there are no
  // Spaces.
  size_t bookmarks = 0;
  std::vector<ImportSheetSpace> spaces;
};

enum class ImportCardState { kWaiting, kWorking, kDone, kFailed };

// Drives an open sheet while the import runs. Calls on a closed sheet are
// dropped (the WeakPtr is gone).
class ImportSheetController {
 public:
  virtual void SetCardState(size_t index,
                            ImportCardState state,
                            const std::u16string& detail) = 0;
  // The import is over: `title` and `message` replace the header, and the
  // footer offers Done (and Show All Spaces when `show_spaces`).
  virtual void ShowFinished(const std::u16string& title,
                            const std::u16string& message,
                            bool success,
                            bool show_spaces) = 0;
  virtual base::WeakPtr<ImportSheetController> AsWeakPtr() = 0;

 protected:
  virtual ~ImportSheetController() = default;
};

struct ImportSheetSpec {
  std::u16string source_name;    // "Arc"
  gfx::ImageSkia source_icon;    // May be empty (a lettered badge instead).
  std::u16string title;          // "Import from Arc"
  std::u16string subtitle;
  std::u16string start_label;    // "Import" (the count is added for several)
  std::vector<ImportSheetCard> cards;
};

// Shows the sheet over `browser`'s page. `start` runs once, with the chosen
// cards' indices (in order) and the controller to report progress to;
// Cancel, Esc or a click outside the panel before that closes the sheet and
// runs nothing. While the import works the sheet cannot be dismissed.
void ShowImportSheet(
    BrowserWindowInterface* browser,
    ImportSheetSpec spec,
    base::OnceCallback<void(std::vector<size_t>,
                            base::WeakPtr<ImportSheetController>)> start);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_IMPORT_SHEET_H_
