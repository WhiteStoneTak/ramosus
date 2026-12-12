// Ramosus has no assistant (the Codex-backed panel was removed in the 2026-11
// interface remake). Patched Chromium layout code (patch 0004) still asks for
// a docked assistant panel, so this answers that there is never one.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_ASSISTANT_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_ASSISTANT_H_

namespace views {
class View;
}

namespace mori {

// Width a docked panel would take (unused: there is no panel).
inline constexpr int kAssistantPanelWidth = 360;

// Always null: nothing docks beside the page.
inline views::View* GetVisibleAssistantPanel(views::View* browser_view) {
  return nullptr;
}

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_ASSISTANT_H_
