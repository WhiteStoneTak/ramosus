// Toasts: a short note in a pill of glass at the top right of the page,
// such as "Copied current URL" or "Imported 3 spaces from Zen", with an
// optional Lucide icon. It glides in, and goes away after a few seconds or
// when clicked.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_TOAST_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_TOAST_H_

#include <string>
#include <string_view>

#include "base/functional/callback.h"

class BrowserWindowInterface;

namespace mori {

void ShowToast(BrowserWindowInterface* browser,
               const std::u16string& text,
               std::string_view icon = {});

// The same with an action at its end ("Undo"), run if it is clicked while the
// toast shows; the toast stays a little longer.
void ShowToastWithAction(BrowserWindowInterface* browser,
                         const std::u16string& text,
                         std::string_view icon,
                         const std::u16string& action,
                         base::OnceClosure on_action);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_TOAST_H_
