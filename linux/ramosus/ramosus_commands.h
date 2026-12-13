// Actions offered by name in the command bar (Arc and Mori's commands):
// typing "settings", "new space" or "move tab" lists them.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_COMMANDS_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_COMMANDS_H_

#include <string>
#include <string_view>
#include <vector>

#include "base/functional/callback.h"

class BrowserWindowInterface;

namespace gfx {
struct VectorIcon;
}

namespace mori {

struct CommandItem {
  std::u16string title;
  const gfx::VectorIcon* icon = nullptr;
  // Its keyboard shortcut, shown at the end of the row ("Ctrl+S").
  std::u16string shortcut;
  base::RepeatingClosure run;
};

// Commands matching `query` right now, best first, at most `limit`. Every
// word of the query has to start a word of the command's title or keywords.
std::vector<CommandItem> MatchCommands(BrowserWindowInterface* browser,
                                       std::u16string_view query,
                                       size_t limit);

// Identities (PROFILES_SPEC P2b, kRamosusIdentities): the Spaces of every
// loaded Identity matching `query` (identity::SearchSpaces), as "Go to
// <Space> — <Identity>" rows (the Identity only when it is not this
// window's), merged with `commands`: Space-name prefix and word-start matches
// first, then `commands`, then weaker Space matches. At most `space_limit`
// Space rows; the Space this window shows is left out. Returns `commands`
// unchanged when the flag is off or the window has no Space search.
std::vector<CommandItem> WithSpaceMatches(BrowserWindowInterface* browser,
                                          std::u16string_view query,
                                          std::vector<CommandItem> commands,
                                          size_t space_limit);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_COMMANDS_H_
