// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SHARE_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SHARE_H_

#include <string>
#include <utility>
#include <vector>

class BrowserWindowInterface;

// Share a Scene and Recipes (docs/ramosus/NEXT_GEN_SPEC.md 10.2, 10.3).
// Links are cleaned before they leave (ramosus_share_core.h); files that come
// in are not trusted and nothing loads until the person says so.
namespace mori {

// An Activity's Scene (its split's pages, then its Kept pages), without
// its name or note.
void CopySceneAsMarkdown(BrowserWindowInterface* browser,
                         const std::string& activity_id);
void SaveSceneFile(BrowserWindowInterface* browser,
                   const std::string& activity_id,
                   bool as_html);
// New… → Open Scene File…: a preview, then "Open as New Activity".
void OpenSceneFile(BrowserWindowInterface* browser);

// Recipes (10.3): the Activity's pages and split, kept to start new ones.
void SaveAsRecipe(BrowserWindowInterface* browser,
                  const std::string& activity_id);
std::vector<std::pair<std::string, std::u16string>> RecipeNames(
    BrowserWindowInterface* browser);
void NewActivityFromRecipe(BrowserWindowInterface* browser,
                           const std::string& recipe_id);
// `.ramosus-recipe` to a file; a new name; removed (with Undo).
void ExportRecipe(BrowserWindowInterface* browser, const std::string& recipe_id);
void PromptRenameRecipe(BrowserWindowInterface* browser,
                        const std::string& recipe_id);
void RemoveRecipeWithUndo(BrowserWindowInterface* browser,
                          const std::string& recipe_id);

// The command bar's "Open Scene from Clipboard" (the clipboard is read
// when chosen; the same preview as a file).
void OpenSceneFromClipboard(BrowserWindowInterface* browser);

}  // namespace mori

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_SHARE_H_
