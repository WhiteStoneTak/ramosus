// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_share.h"

#include <memory>
#include <optional>
#include <set>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_features.h"
#include "chrome/browser/ui/select_file_policy/chrome_select_file_policy.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/ramosus/ramosus_activities.h"
#include "chrome/browser/ui/views/ramosus/ramosus_page_binding.h"
#include "chrome/browser/ui/views/ramosus/ramosus_share_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_spaces.h"
#include "chrome/browser/ui/views/ramosus/ramosus_toast.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace.h"
#include "components/url_formatter/elide_url.h"
#include "ui/base/clipboard/clipboard.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/base/base_window.h"
#include "ui/shell_dialogs/select_file_dialog.h"
#include "ui/shell_dialogs/selected_file_info.h"

namespace mori {

namespace {

namespace share = workspace::share;
using workspace::Container;
using workspace::Page;

int64_t Now() {
  return base::Time::Now().ToDeltaSinceWindowsEpoch().InMicroseconds();
}

WorkspaceService* ServiceOf(BrowserWindowInterface* browser) {
  WorkspaceService* service =
      browser ? WorkspaceService::For(browser->GetProfile()) : nullptr;
  return service && service->loaded() ? service : nullptr;
}

// Links that keep a query after cleaning (10.2: check before sharing).
int& WithParams() {
  static int count = 0;
  return count;
}

share::SharedPage SharedFrom(const Page& page, int* dropped) {
  share::SharedUrl clean = share::SanitizeForShare(GURL(page.url));
  if (!clean.ok) {
    ++*dropped;
    return {};
  }
  WithParams() += clean.has_params;
  return {clean.url.spec(),
          share::CleanShareTitle(page.custom_name.empty() ? page.title
                                                          : page.custom_name),
          page.kept};
}

// The Activity's current path as a Scene: the split's two pages, then
// (Recipe) every other page or (Scene) the Kept ones.
std::optional<share::SharedScene> SceneOf(BrowserWindowInterface* browser,
                                          const std::string& activity_id,
                                          bool recipe,
                                          int* dropped) {
  WithParams() = 0;
  WorkspaceService* service = ServiceOf(browser);
  if (!service) {
    return std::nullopt;
  }
  const workspace::Model& model = service->model();
  auto activity = model.activities.find(activity_id);
  if (activity == model.activities.end()) {
    return std::nullopt;
  }
  const std::string path = activity->second.current_path_id;
  share::SharedScene scene;
  scene.recipe = recipe;
  if (recipe) {
    scene.title = share::CleanShareTitle(activity->second.title);
  }
  std::set<std::string> in_panes;
  if (auto it = model.scenes.find({activity_id, path});
      it != model.scenes.end() &&
      it->second.layout != workspace::Layout::kSingle) {
    for (const std::string& id :
         {it->second.start_page_id, it->second.end_page_id}) {
      auto page = model.pages.find(id);
      if (page == model.pages.end()) {
        continue;
      }
      share::SharedPage shared = SharedFrom(page->second, dropped);
      if (!shared.url.empty()) {
        scene.panes.push_back(shared);
        in_panes.insert(id);
      }
    }
    if (scene.panes.size() == 2) {
      scene.layout = it->second.layout == workspace::Layout::kStacked
                         ? "stacked"
                         : "side_by_side";
      scene.ratio = it->second.ratio;
    }
  }
  std::vector<const Page*> members;
  for (const auto& [id, page] : model.pages) {
    if (page.container == Container::kActivity &&
        page.activity_id == activity_id && page.path_id == path &&
        !in_panes.contains(id) && (recipe || page.kept)) {
      members.push_back(&page);
    }
  }
  std::ranges::sort(members, [](const Page* a, const Page* b) {
    return a->kept != b->kept ? a->kept : a->pos < b->pos;
  });
  for (const Page* page : members) {
    if (scene.pages.size() >= share::kMaxPages) {
      break;
    }
    share::SharedPage shared = SharedFrom(*page, dropped);
    if (!shared.url.empty()) {
      scene.pages.push_back(shared);
    }
  }
  if (scene.panes.size() < 2) {
    // A lone pane is just a page.
    for (const share::SharedPage& pane : scene.panes) {
      scene.pages.insert(scene.pages.begin(), pane);
    }
    scene.panes.clear();
    scene.layout = "single";
  }
  return scene;
}

void SayDropped(BrowserWindowInterface* browser, int dropped) {
  if (WithParams() > 0) {
    ShowToast(browser,
              WithParams() == 1
                  ? std::u16string(u"A link still has parameters: check it "
                                   u"before sharing")
                  : base::NumberToString16(WithParams()) +
                        u" links still have parameters: check them before "
                        u"sharing",
              "info");
  }
  if (dropped > 0) {
    ShowToast(browser,
              dropped == 1 ? std::u16string(u"1 page stayed out: it only "
                                            u"works on this Mac or network")
                           : base::NumberToString16(dropped) +
                                 u" pages stayed out: they only work on "
                                 u"this Mac or network");
  }
}

// One file dialog; deletes itself when done.
class FileDialog : public ui::SelectFileDialog::Listener {
 public:
  using Done = base::OnceCallback<void(base::FilePath)>;

  static void Run(BrowserWindowInterface* browser,
                  ui::SelectFileDialog::Type type,
                  std::u16string title,
                  base::FilePath suggested,
                  base::FilePath::StringType extension,
                  Done done) {
    auto* self = new FileDialog(std::move(done));
    content::WebContents* contents =
        browser->GetTabStripModel()->GetActiveWebContents();
    self->dialog_ = ui::SelectFileDialog::Create(
        self, std::make_unique<ChromeSelectFilePolicy>(contents));
    ui::SelectFileDialog::FileTypeInfo types;
    types.extensions.push_back({extension});
    self->dialog_->SelectFile(type, title, suggested, &types, 1, extension,
                              browser->GetWindow()->GetNativeWindow());
  }

  void FileSelected(const ui::SelectedFileInfo& file, int index) override {
    std::move(done_).Run(file.file_path);
    Finish();
  }
  void FileSelectionCanceled() override { Finish(); }

 private:
  explicit FileDialog(Done done) : done_(std::move(done)) {}
  ~FileDialog() override = default;

  void Finish() {
    if (dialog_) {
      dialog_->ListenerDestroyed();
    }
    delete this;
  }

  Done done_;
  scoped_refptr<ui::SelectFileDialog> dialog_;
};

// Makes the Activity: its pages Saved (one-entry navigation each), the
// split's two pages opened as the Scene. Nothing else loads.
void CreateFromShared(BrowserWindowInterface* browser,
                      share::SharedScene scene) {
  WorkspaceService* service = ServiceOf(browser);
  const std::string space = WorkspaceSpaceOf(browser);
  if (!service || space.empty()) {
    return;
  }
  const std::string id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  workspace::CreateActivity create;
  create.id = id;
  create.space = space;
  create.title = scene.title.empty() ? std::string("Shared Scene") : scene.title;
  create.icon = "layers";
  workspace::RestoreRecords pages;
  std::vector<std::string> pane_ids;
  int pos = 0;
  auto add = [&](const share::SharedPage& shared, bool pane) {
    Page page;
    page.id = base::Uuid::GenerateRandomV4().AsLowercaseString();
    page.space_id = space;
    page.container = Container::kActivity;
    page.activity_id = id;
    page.path_id = id + ".main";
    page.kept = pane || shared.kept;
    page.pos = pos++;
    page.url = shared.url;
    page.title = shared.title;
    page.nav_hash = service->SaveNavigation(WorkspaceService::SingleEntry(
        shared.url, base::UTF8ToUTF16(shared.title)));
    page.was_live = pane;
    page.created = page.updated = page.last_active = Now();
    if (pane) {
      pane_ids.push_back(page.id);
    }
    pages.pages.push_back(std::move(page));
  };
  for (const share::SharedPage& pane : scene.panes) {
    add(pane, true);
  }
  for (const share::SharedPage& page : scene.pages) {
    add(page, false);
  }
  std::vector<workspace::Op> ops = {create, pages};
  if (pane_ids.size() == 2 && scene.layout != "single") {
    workspace::SetScene set;
    set.activity = id;
    set.path = id + ".main";
    set.scene.layout = scene.layout == "stacked" ? workspace::Layout::kStacked
                                                 : workspace::Layout::kSideBySide;
    set.scene.ratio = scene.ratio;
    set.scene.start_page_id = pane_ids[0];
    set.scene.end_page_id = pane_ids[1];
    ops.push_back(set);
  } else if (pane_ids.empty() && !pages.pages.empty()) {
    pages.pages.front().was_live = true;  // Something to look at.
    ops[1] = pages;
  }
  if (!service->ApplyAll(ops, browser, "Open Scene")) {
    ShowToast(browser, u"Couldn't open that");
    return;
  }
  ResumeActivity(browser, id);
}

std::string ScenePreview(const share::SharedScene& scene);

// A Scene from outside: a preview, and nothing loads until "Open as New
// Activity".
void OfferSharedScene(BrowserWindowInterface* browser,
                      std::optional<share::SharedScene> scene) {
  if (!scene || (scene->panes.empty() && scene->pages.empty())) {
    ShowToast(browser, u"That isn't a Scene Ramosus can open", "x");
    return;
  }
  const std::u16string title = base::UTF8ToUTF16(
      scene->title.empty() ? "Shared Scene" : scene->title);
  ShowConfirmDialog(
      browser, u"Open “" + title + u"”?",
      u"These pages will be in a new Activity. Only the side-by-side pages "
      u"load now." +
          base::UTF8ToUTF16(ScenePreview(*scene)),
      u"Open as New Activity",
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> weak,
             share::SharedScene scene) {
            if (BrowserWindowInterface* browser = weak.get()) {
              CreateFromShared(browser, std::move(scene));
            }
          },
          browser->GetWeakPtr(), std::move(*scene)));
}

std::string ScenePreview(const share::SharedScene& scene) {
  std::u16string text;
  size_t shown = 0;
  auto line = [&](const share::SharedPage& page) {
    if (shown++ < 10) {
      // As the address bar shows it, so a look-alike domain stands out.
      text += u"\n" + url_formatter::FormatUrlForSecurityDisplay(GURL(page.url));
    }
  };
  for (const auto& page : scene.panes) {
    line(page);
  }
  for (const auto& page : scene.pages) {
    line(page);
  }
  if (shown > 10) {
    text += u"\nand " + base::NumberToString16(shown - 10) + u" more";
  }
  return base::UTF16ToUTF8(text);
}

}  // namespace

void CopySceneAsMarkdown(BrowserWindowInterface* browser,
                         const std::string& activity_id) {
  int dropped = 0;
  std::optional<share::SharedScene> scene =
      SceneOf(browser, activity_id, /*recipe=*/false, &dropped);
  if (!scene) {
    return;
  }
  ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste)
      .WriteText(base::UTF8ToUTF16(share::ShareMarkdown(*scene)));
  ShowToast(browser, u"Copied the Scene", "copy");
  SayDropped(browser, dropped);
}

void SaveSceneFile(BrowserWindowInterface* browser,
                   const std::string& activity_id,
                   bool as_html) {
  int dropped = 0;
  std::optional<share::SharedScene> scene =
      SceneOf(browser, activity_id, /*recipe=*/false, &dropped);
  if (!scene) {
    return;
  }
  const std::string content =
      as_html ? share::ShareHtml(*scene) : share::ToJson(*scene);
  const base::FilePath::StringType extension =
      as_html ? FILE_PATH_LITERAL("html") : FILE_PATH_LITERAL("ramosus-scene");
  FileDialog::Run(
      browser, ui::SelectFileDialog::SELECT_SAVEAS_FILE,
      as_html ? u"Save Scene as HTML" : u"Save Scene",
      base::FilePath(FILE_PATH_LITERAL("Scene")).AddExtension(extension),
      extension,
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> weak, std::string content,
             int dropped, base::FilePath path) {
            base::ThreadPool::PostTaskAndReplyWithResult(
                FROM_HERE, {base::MayBlock()},
                base::BindOnce(
                    [](base::FilePath path, std::string content) {
                      return base::WriteFile(path, content);
                    },
                    path, std::move(content)),
                base::BindOnce(
                    [](base::WeakPtr<BrowserWindowInterface> weak, int dropped,
                       bool ok) {
                      if (BrowserWindowInterface* browser = weak.get()) {
                        ShowToast(browser,
                                  ok ? u"Saved the Scene"
                                     : u"Couldn't save the Scene",
                                  ok ? "check" : "x");
                        SayDropped(browser, dropped);
                      }
                    },
                    weak, dropped));
          },
          browser->GetWeakPtr(), content, dropped));
}

void OpenSceneFile(BrowserWindowInterface* browser) {
  if (!ServiceOf(browser)) {
    return;
  }
  FileDialog::Run(
      browser, ui::SelectFileDialog::SELECT_OPEN_FILE, u"Open Scene File",
      base::FilePath(), FILE_PATH_LITERAL("ramosus-scene"),
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> weak, base::FilePath path) {
            base::ThreadPool::PostTaskAndReplyWithResult(
                FROM_HERE, {base::MayBlock()},
                base::BindOnce(
                    [](base::FilePath path) -> std::optional<std::string> {
                      std::string text;
                      // 64 KiB at most: anything bigger is not a Scene.
                      if (!base::ReadFileToStringWithMaxSize(
                              path, &text, share::kMaxFileBytes)) {
                        return std::nullopt;
                      }
                      return text;
                    },
                    path),
                base::BindOnce(
                    [](base::WeakPtr<BrowserWindowInterface> weak,
                       std::optional<std::string> text) {
                      BrowserWindowInterface* browser = weak.get();
                      if (!browser) {
                        return;
                      }
                      OfferSharedScene(
                          browser,
                          text ? share::ParseShared(*text,
                                                    /*allow_recipe=*/true)
                               : std::nullopt);
                    },
                    weak));
          },
          browser->GetWeakPtr()));
}

void SaveAsRecipe(BrowserWindowInterface* browser,
                  const std::string& activity_id) {
  WorkspaceService* service = ServiceOf(browser);
  int dropped = 0;
  std::optional<share::SharedScene> scene =
      SceneOf(browser, activity_id, /*recipe=*/true, &dropped);
  if (!service || !scene) {
    return;
  }
  auto activity = service->model().activities.find(activity_id);
  if (activity == service->model().activities.end()) {
    return;
  }
  workspace::Recipe recipe;
  recipe.id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  recipe.name = scene->title.empty() ? std::string("Recipe") : scene->title;
  recipe.icon = activity->second.icon;
  recipe.body = share::ToJson(*scene);
  recipe.created = recipe.updated = Now();
  service->PutRecipe(recipe);
  ShowToastWithAction(
      browser, u"Saved Recipe “" + base::UTF8ToUTF16(recipe.name) + u"”",
      "bookmark", u"Undo",
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> weak, std::string id) {
            if (WorkspaceService* service = ServiceOf(weak.get())) {
              service->RemoveRecipe(id);
            }
          },
          browser->GetWeakPtr(), recipe.id));
  SayDropped(browser, dropped);
}

std::vector<std::pair<std::string, std::u16string>> RecipeNames(
    BrowserWindowInterface* browser) {
  std::vector<std::pair<std::string, std::u16string>> names;
  if (WorkspaceService* service = ServiceOf(browser)) {
    for (const workspace::Recipe& recipe : service->Recipes()) {
      names.emplace_back(recipe.id, base::UTF8ToUTF16(recipe.name));
    }
  }
  return names;
}

void NewActivityFromRecipe(BrowserWindowInterface* browser,
                           const std::string& recipe_id) {
  WorkspaceService* service = ServiceOf(browser);
  if (!service) {
    return;
  }
  for (const workspace::Recipe& recipe : service->Recipes()) {
    if (recipe.id != recipe_id) {
      continue;
    }
    // Stored here, but read as carefully as a file from elsewhere.
    if (std::optional<share::SharedScene> scene =
            share::ParseShared(recipe.body, /*allow_recipe=*/true)) {
      CreateFromShared(browser, std::move(*scene));
    }
    return;
  }
}

void ExportRecipe(BrowserWindowInterface* browser,
                  const std::string& recipe_id) {
  WorkspaceService* service = ServiceOf(browser);
  if (!service) {
    return;
  }
  for (const workspace::Recipe& recipe : service->Recipes()) {
    if (recipe.id != recipe_id) {
      continue;
    }
    // Written from the stored text read back, so only clean links leave.
    std::optional<share::SharedScene> scene =
        share::ParseShared(recipe.body, /*allow_recipe=*/true);
    if (!scene) {
      return;
    }
    scene->recipe = true;
    const std::string content = share::ToJson(*scene);
    FileDialog::Run(
        browser, ui::SelectFileDialog::SELECT_SAVEAS_FILE, u"Export Recipe",
        base::FilePath::FromUTF8Unsafe(
            recipe.name.empty() ? std::string("Recipe") : recipe.name)
            .AddExtension(FILE_PATH_LITERAL("ramosus-recipe")),
        FILE_PATH_LITERAL("ramosus-recipe"),
        base::BindOnce(
            [](base::WeakPtr<BrowserWindowInterface> weak, std::string content,
               base::FilePath path) {
              base::ThreadPool::PostTaskAndReplyWithResult(
                  FROM_HERE, {base::MayBlock()},
                  base::BindOnce(
                      [](base::FilePath path, std::string content) {
                        return base::WriteFile(path, content);
                      },
                      path, std::move(content)),
                  base::BindOnce(
                      [](base::WeakPtr<BrowserWindowInterface> weak, bool ok) {
                        if (BrowserWindowInterface* browser = weak.get()) {
                          ShowToast(browser,
                                    ok ? u"Exported the Recipe"
                                       : u"Couldn't export the Recipe",
                                    ok ? "check" : "x");
                        }
                      },
                      weak));
            },
            browser->GetWeakPtr(), content));
    return;
  }
}

void PromptRenameRecipe(BrowserWindowInterface* browser,
                        const std::string& recipe_id) {
  WorkspaceService* service = ServiceOf(browser);
  if (!service) {
    return;
  }
  for (const workspace::Recipe& recipe : service->Recipes()) {
    if (recipe.id != recipe_id) {
      continue;
    }
    PromptForName(
        browser, u"Rename Recipe", u"Rename", base::UTF8ToUTF16(recipe.name),
        base::BindOnce(
            [](base::WeakPtr<BrowserWindowInterface> weak,
               workspace::Recipe recipe, std::u16string name) {
              WorkspaceService* service = ServiceOf(weak.get());
              const std::string clean =
                  share::CleanShareTitle(base::UTF16ToUTF8(name));
              if (!service || clean.empty()) {
                return;
              }
              recipe.name = clean;
              recipe.updated = Now();
              service->PutRecipe(recipe);
            },
            browser->GetWeakPtr(), recipe));
    return;
  }
}

void RemoveRecipeWithUndo(BrowserWindowInterface* browser,
                          const std::string& recipe_id) {
  WorkspaceService* service = ServiceOf(browser);
  if (!service) {
    return;
  }
  for (const workspace::Recipe& recipe : service->Recipes()) {
    if (recipe.id != recipe_id) {
      continue;
    }
    service->RemoveRecipe(recipe_id);
    ShowToastWithAction(
        browser, u"Removed Recipe “" + base::UTF8ToUTF16(recipe.name) + u"”",
        "trash", u"Undo",
        base::BindOnce(
            [](base::WeakPtr<BrowserWindowInterface> weak,
               workspace::Recipe recipe) {
              if (WorkspaceService* service = ServiceOf(weak.get())) {
                service->PutRecipe(recipe);
              }
            },
            browser->GetWeakPtr(), recipe));
    return;
  }
}

void OpenSceneFromClipboard(BrowserWindowInterface* browser) {
  ui::Clipboard* clipboard = ui::Clipboard::GetForCurrentThread();
  if (!clipboard || !ServiceOf(browser)) {
    return;
  }
  clipboard->ReadText(
      ui::ClipboardBuffer::kCopyPaste, std::nullopt,
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> weak, std::u16string text) {
            BrowserWindowInterface* browser = weak.get();
            if (!browser) {
              return;
            }
            // Untrusted, like a file: the same size limit and reader.
            OfferSharedScene(browser,
                             text.size() <= share::kMaxFileBytes
                                 ? share::ParseShared(base::UTF16ToUTF8(text),
                                                      /*allow_recipe=*/true)
                                 : std::nullopt);
          },
          browser->GetWeakPtr()));
}

}  // namespace mori
