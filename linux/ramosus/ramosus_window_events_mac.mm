#include "chrome/browser/ui/views/ramosus/ramosus_window_events.h"

#import <Cocoa/Cocoa.h>

#include "ui/gfx/native_ui_types.h"
#include "ui/views/widget/widget.h"

namespace mori {

void SetWindowButtonsVisible(views::Widget* widget, bool visible) {
  if (!widget || widget->IsFullscreen()) {
    return;
  }
  NSWindow* window = widget->GetNativeWindow().GetNativeNSWindow();
  if (!window) {
    return;
  }
  for (NSWindowButton type :
       {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton}) {
    [[window standardWindowButton:type] setHidden:!visible];
  }
}

bool IsAppHidden() {
  return NSApp && NSApp.hidden;
}

bool IsAppActive() {
  return NSApp && NSApp.active;
}

}  // namespace mori
