#include "chrome/browser/ui/views/ramosus/ramosus_little.h"

#include <algorithm>

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/auto_reset.h"
#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/values.h"
#include "build/build_config.h"
#include "cc/paint/paint_flags.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/browser_window/public/profile_browser_collection.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/ramosus/ramosus_command_bar.h"
#include "chrome/browser/ui/views/ramosus/ramosus_icons.h"
#include "chrome/browser/ui/views/ramosus/ramosus_identities.h"
#include "chrome/browser/ui/views/ramosus/ramosus_identity_links.h"
#include "chrome/browser/ui/views/ramosus/ramosus_identity_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_json_file.h"
#include "chrome/browser/ui/views/ramosus/ramosus_tab_list.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/class_property.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/window_open_disposition.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/display/screen.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/native_theme/native_theme.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/layout/layout_manager_base.h"
#include "ui/views/layout/proposed_layout.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace mori {
namespace {

// A disposable reading window, centred on the display where the user works.
constexpr int kWidth = 900;
constexpr int kHeight = 680;
constexpr int kHeaderHeight = kLittleHeaderHeight;
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kLittleWindow, false)

// Set while OpenLittle builds its window, so the toolbar knows.
bool g_building_little = false;

// Mori's settings that Chromium has no place for, in "Mori Settings.json".
class Settings {
 public:
  static Settings* For(Profile* profile) {
    static base::NoDestructor<
        std::map<base::FilePath, std::unique_ptr<Settings>>>
        all;
    const base::FilePath path = profile->GetOriginalProfile()->GetPath();
    auto& settings = (*all)[path];
    if (!settings) {
      settings =
          std::make_unique<Settings>(path.AppendASCII("Ramosus Settings.json"));
    }
    return settings.get();
  }

  explicit Settings(base::FilePath path)
      : file_(std::move(path),
              base::BindOnce(&Settings::OnLoaded, base::Unretained(this))) {}

  bool links_in_little() const { return links_in_little_; }
  void set_links_in_little(bool little) {
    links_in_little_ = little;
    Save();
  }

  int archive_after_hours() const { return archive_after_hours_; }
  void set_archive_after_hours(int hours) {
    archive_after_hours_ = hours;
    Save();
  }

  bool sort_today_by_use() const { return sort_today_by_use_; }
  void set_sort_today_by_use(bool by_use) {
    sort_today_by_use_ = by_use;
    Save();
  }

  bool syncs_workspace() const { return syncs_workspace_; }
  void set_syncs_workspace(bool on) {
    syncs_workspace_ = on;
    Save();
  }
  bool syncs_evidence() const { return syncs_evidence_; }
  void set_syncs_evidence(bool on) {
    syncs_evidence_ = on;
    Save();
  }

  bool learns() const { return learns_; }
  void set_learns(bool learns) {
    learns_ = learns;
    Save();
  }
  const std::string& learn_excluded() const { return learn_excluded_; }
  void set_learn_excluded(std::string sites) {
    learn_excluded_ = std::move(sites);
    Save();
  }

  std::optional<std::string> auto_rule(std::string_view key) const {
    auto it = auto_rules_.find(std::string(key));
    return it == auto_rules_.end() ? std::nullopt
                                   : std::optional<std::string>(it->second);
  }
  void set_auto_rule(std::string_view key, std::string mode) {
    auto_rules_[std::string(key)] = std::move(mode);
    Save();
  }

  bool spaces_ungrouped() const { return spaces_ungrouped_; }
  void set_spaces_ungrouped() {
    spaces_ungrouped_ = true;
    Save();
  }

  bool search_engines_set_up() const { return search_engines_set_up_; }
  void set_search_engines_set_up() {
    search_engines_set_up_ = true;
    Save();
  }

  std::string studio_folder(std::string_view origin) const {
    auto it = studio_folders_.find(std::string(origin));
    return it == studio_folders_.end() ? std::string() : it->second;
  }
  void set_studio_folder(std::string origin, std::string path) {
    if (path.empty()) {
      studio_folders_.erase(origin);
    } else {
      studio_folders_[std::move(origin)] = std::move(path);
    }
    Save();
  }

  // Identities (PROFILES_SPEC P2a): the cross-Identity Spaces bar order as
  // "profile_key/space_id" keys. Not written before the file is read, so a
  // write can never replace the settings with defaults.
  const std::vector<std::string>& identity_bar_order() const {
    return identity_bar_order_;
  }
  void set_identity_bar_order(std::vector<std::string> keys) {
    if (!loaded_) {
      return;
    }
    identity_bar_order_ = identity::SanitizeBarKeys(keys);
    Save();
  }

  // Arc import: Arc profile id -> the Ramosus profile folder (its base name)
  // a previous import put that Arc profile into, so importing again adds to
  // the same profile instead of making another. Local only.
  std::optional<std::string> arc_import_target(const std::string& arc_id) const {
    auto it = arc_import_targets_.find(arc_id);
    return it == arc_import_targets_.end() ? std::nullopt
                                           : std::optional(it->second);
  }
  void set_arc_import_target(const std::string& arc_id,
                             const std::string& profile_dir) {
    if (!loaded_ || arc_id.empty() || arc_id.size() > 1024 ||
        profile_dir.empty() || profile_dir.size() > 255) {
      return;
    }
    arc_import_targets_[arc_id] = profile_dir;
    Save();
  }

  base::CallbackListSubscription AddObserver(base::RepeatingClosure closure) {
    return observers_.Add(std::move(closure));
  }

  void WhenLoaded(base::OnceClosure closure) {
    if (loaded_) {
      std::move(closure).Run();
    } else {
      when_loaded_.push_back(std::move(closure));
    }
  }

 private:
  void OnLoaded(std::optional<base::Value> value) {
    if (value && value->is_dict()) {
      spaces_ungrouped_ =
          value->GetDict().FindBool("spaces_ungrouped").value_or(false);
      search_engines_set_up_ =
          value->GetDict().FindBool("search_engines_set_up").value_or(false);
      if (const std::string* links =
              value->GetDict().FindString("external_links")) {
        links_in_little_ = *links != "current_space";
      }
      if (std::optional<int> hours =
              value->GetDict().FindInt("archive_after_hours")) {
        archive_after_hours_ = std::max(0, *hours);
      }
      if (const std::string* sort = value->GetDict().FindString("sort_today")) {
        sort_today_by_use_ = *sort != "newest";
      }
      learns_ = value->GetDict().FindBool("learn_from_use").value_or(true);
      syncs_workspace_ =
          value->GetDict().FindBool("sync_workspace").value_or(false);
      syncs_evidence_ =
          value->GetDict().FindBool("sync_evidence").value_or(false);
      if (const std::string* sites =
              value->GetDict().FindString("learn_excluded_sites")) {
        learn_excluded_ = *sites;
      }
      if (const base::DictValue* rules =
              value->GetDict().FindDict("auto_rules")) {
        for (const auto [key, mode] : *rules) {
          if (mode.is_string()) {
            auto_rules_[key] = mode.GetString();
          }
        }
      }
      if (const base::ListValue* order =
              value->GetDict().FindList("identity_bar_order")) {
        std::vector<std::string> keys;
        for (const base::Value& key : *order) {
          if (key.is_string()) {
            keys.push_back(key.GetString());
          }
        }
        identity_bar_order_ = identity::SanitizeBarKeys(keys);
      }
      if (const base::DictValue* targets =
              value->GetDict().FindDict("arc_import_targets")) {
        for (const auto [arc_id, dir] : *targets) {
          if (dir.is_string() && !dir.GetString().empty()) {
            arc_import_targets_[arc_id] = dir.GetString();
          }
        }
      }
      if (const base::DictValue* folders =
              value->GetDict().FindDict("studio_folders")) {
        for (const auto [origin, path] : *folders) {
          if (path.is_string() && !path.GetString().empty()) {
            studio_folders_[origin] = path.GetString();
          }
        }
      }
    }
    loaded_ = true;
    std::vector<base::OnceClosure> closures;
    closures.swap(when_loaded_);
    for (base::OnceClosure& closure : closures) {
      std::move(closure).Run();
    }
  }

  void Save() {
    base::DictValue rules;
    for (const auto& [key, mode] : auto_rules_) {
      rules.Set(key, mode);
    }
    base::DictValue folders;
    for (const auto& [origin, path] : studio_folders_) {
      folders.Set(origin, path);
    }
    base::ListValue bar_order;
    for (const std::string& key : identity_bar_order_) {
      bar_order.Append(key);
    }
    base::DictValue arc_targets;
    for (const auto& [arc_id, dir] : arc_import_targets_) {
      arc_targets.Set(arc_id, dir);
    }
    base::DictValue settings =
        base::DictValue()
            .Set("auto_rules", std::move(rules))
            .Set("studio_folders", std::move(folders))
            .Set("learn_from_use", learns_)
            .Set("sync_workspace", syncs_workspace_)
            .Set("sync_evidence", syncs_evidence_)
            .Set("learn_excluded_sites", learn_excluded_)
            .Set("external_links",
                 links_in_little_ ? "little_window" : "current_space")
            .Set("archive_after_hours", archive_after_hours_)
            .Set("spaces_ungrouped", spaces_ungrouped_)
            .Set("search_engines_set_up", search_engines_set_up_)
            .Set("sort_today", sort_today_by_use_ ? "recent_use" : "newest");
    // Only written once the user has reordered the bar across Identities.
    if (!identity_bar_order_.empty()) {
      settings.Set("identity_bar_order", std::move(bar_order));
    }
    if (!arc_import_targets_.empty()) {
      settings.Set("arc_import_targets", std::move(arc_targets));
    }
    file_.Write(base::Value(std::move(settings)));
    observers_.Notify();
  }

  // Mori's defaults.
  bool links_in_little_ = true;
  int archive_after_hours_ = 24;
  // Today ordered by last use (NEXT_GEN_SPEC 5.2) or newest first.
  bool sort_today_by_use_ = true;
  // Automatic rules (NEXT_GEN_SPEC 6.8): rule key -> "off"/"suggest"/"auto",
  // only the ones changed from their default.
  std::map<std::string, std::string> auto_rules_;
  // Ramosus Studio (STUDIO_SPEC 5.3): origin -> the project folder the user
  // chose for Save to Project Folder. Local only: Mori Sync sends named
  // settings, never this map.
  std::map<std::string, std::string> studio_folders_;
  // Identities (PROFILES_SPEC P2a): the merged Spaces bar order. Local only:
  // Mori Sync sends named settings (ramosus_sync_sources.cc), never this.
  std::vector<std::string> identity_bar_order_;
  // Arc import: Arc profile id -> Ramosus profile folder. Local only.
  std::map<std::string, std::string> arc_import_targets_;
  // D-06: learning from use on this Mac (Trails, suggestion counts, Keep
  // days). On by default; sites listed here are never learned from.
  bool learns_ = true;
  // Workspace Sync (10.1): off by default; Evidence separately.
  bool syncs_workspace_ = false;
  bool syncs_evidence_ = false;
  std::string learn_excluded_;
  // Mori's spaces were tab groups; their tabs came out of them.
  bool spaces_ungrouped_ = false;
  bool search_engines_set_up_ = false;
  bool loaded_ = false;
  std::vector<base::OnceClosure> when_loaded_;
  base::RepeatingClosureList observers_;
  // Last: its load callback uses the members above.
  JsonFile file_;
};

// The page of the Little Mori window `little` moves to the top of the tabs
// of the last normal window (a new one if there is none).
void OpenInMori(BrowserWindowInterface* little,
                BrowserWindowInterface* target = nullptr) {
  TabStripModel* from = little->GetTabStripModel();
  const int index = from->active_index();
  if (index == TabStripModel::kNoTab) {
    return;
  }
  if (!target || target->IsDeleteScheduled()) {
    target = ProfileBrowserCollection::GetForProfile(little->GetProfile())
                 ->FindTabbedBrowser();
  }
  if (!target) {
    target = CreateBrowserWindow(
        BrowserWindowCreateParams(little->GetProfile(), true));
  }
  TabStripModel* to = target->GetTabStripModel();
  // Detaching the only tab closes the little window.
  std::unique_ptr<tabs::TabModel> tab = from->DetachTabAtForInsertion(index);
  to->InsertDetachedTabAt(IndexForNewTab(target), std::move(tab),
                          AddTabTypes::ADD_ACTIVE);
  target->GetWindow()->Show();
  target->GetWindow()->Activate();
}

// Only this header participates in the popup toolbar's layout. Chromium's
// location bar remains alive for security state and command routing.
class LittleToolbarLayout : public views::LayoutManagerBase {
 public:
  explicit LittleToolbarLayout(views::View* header) : header_(header) {}
  gfx::Size GetMinimumSize(const views::View*) const override {
    return gfx::Size(560, kHeaderHeight);
  }

 protected:
  views::ProposedLayout CalculateProposedLayout(
      const views::SizeBounds& bounds) const override {
    const int width =
        bounds.width().is_bounded() ? bounds.width().value() : kWidth;
    views::ProposedLayout layout;
    layout.host_size = gfx::Size(width, kHeaderHeight);
    for (views::View* child : host_view()->children()) {
      layout.child_layouts.push_back({child, child == header_,
                                      gfx::Rect(layout.host_size),
                                      views::SizeBounds(layout.host_size)});
    }
    return layout;
  }

 private:
  raw_ptr<views::View> header_;
};

// These controls deliberately use a neutral palette, independent of the
// profile's accent color. Popup chrome must not turn into a selection-blue bar.
bool LittleDark(const views::View* view) {
  return view->GetNativeTheme()->preferred_color_scheme() ==
         ui::NativeTheme::PreferredColorScheme::kDark;
}
SkColor LittleForeground(const views::View* view) {
  return LittleDark(view) ? SkColorSetRGB(0xD7, 0xD7, 0xDA)
                          : SkColorSetRGB(0x56, 0x56, 0x59);
}

class LittleIconButton : public views::Button {
  METADATA_HEADER(LittleIconButton, views::Button)
 public:
  LittleIconButton(PressedCallback callback,
                   std::string_view icon,
                   const std::u16string& name)
      : views::Button(std::move(callback)), icon_(icon) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
    SetTooltipText(name);
    SetAccessibleName(name);
  }
  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool hover =
        GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    if (hover) {
      cc::PaintFlags fill;
      fill.setAntiAlias(true);
      fill.setColor(
          SkColorSetA(LittleDark(this) ? SK_ColorWHITE : SK_ColorBLACK, 16));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 7, fill);
    }
    const SkColor color =
        SkColorSetA(LittleForeground(this), GetEnabled() ? 255 : 75);
    const int x = (width() - 16) / 2;
    const int y = (height() - 16) / 2;
    canvas->Save();
    canvas->Translate(gfx::Vector2d(x, y));
    if (icon_ == "chevron-down") {
      cc::PaintFlags stroke;
      stroke.setAntiAlias(true);
      stroke.setColor(color);
      stroke.setStrokeWidth(1.5f);
      stroke.setStrokeCap(cc::PaintFlags::kRound_Cap);
      canvas->DrawLine(gfx::PointF(4, 6), gfx::PointF(8, 10), stroke);
      canvas->DrawLine(gfx::PointF(8, 10), gfx::PointF(12, 6), stroke);
    } else {
      gfx::PaintVectorIcon(canvas, LucideIcon(icon_), 16, color);
    }
    canvas->Restore();
  }
  void StateChanged(ButtonState) override { SchedulePaint(); }

 private:
  std::string_view icon_;
};
BEGIN_METADATA(LittleIconButton)
END_METADATA

class LittleHeader : public views::View,
                     public TabStripModelObserver,
                     public ui::SimpleMenuModel::Delegate {
  METADATA_HEADER(LittleHeader, views::View)
 public:
  explicit LittleHeader(BrowserWindowInterface* browser)
      : browser_(browser), menu_(this) {
    back_ = Navigation("arrow-left", u"Back", IDC_BACK);
    forward_ = Navigation("arrow-right", u"Forward", IDC_FORWARD);
    reload_ = Navigation("rotate-cw", u"Reload", IDC_RELOAD);
    address_ = AddChildView(std::make_unique<views::LabelButton>(
        base::BindRepeating(
            [](BrowserWindowInterface* b) {
              ShowCommandBar(b, CommandBarMode::kCurrentTab);
            },
            browser),
        u"Search or enter URL"));
    address_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    address_->SetTooltipText(u"Search or enter URL");
    address_->SetFocusBehavior(FocusBehavior::ALWAYS);
    open_ = AddChildView(std::make_unique<views::LabelButton>(
        base::BindRepeating(&LittleHeader::Promote, base::Unretained(this)),
        u"Open in Ramosus"));
    open_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    open_->SetFocusBehavior(FocusBehavior::ALWAYS);
#if BUILDFLAG(IS_MAC)
    open_->SetTooltipText(u"Move this page to Ramosus (⌘O)");
    constexpr int modifier = ui::EF_COMMAND_DOWN;
#else
    open_->SetTooltipText(u"Move this page to Ramosus (Ctrl+O)");
    constexpr int modifier = ui::EF_CONTROL_DOWN;
#endif
    choose_ = AddChildView(std::make_unique<LittleIconButton>(
        base::BindRepeating(&LittleHeader::ChooseWindow,
                            base::Unretained(this)),
        "chevron-down", u"Choose a Ramosus window"));
    AddAccelerator(ui::Accelerator(ui::VKEY_O, modifier));
    AddAccelerator(ui::Accelerator(ui::VKEY_O, modifier | ui::EF_ALT_DOWN));
    browser_->GetTabStripModel()->AddObserver(this);
    Update();
  }

  void Layout(PassKey) override {
    int left = 12;
#if BUILDFLAG(IS_MAC)
    // Native traffic lights share this row with the navigation controls.
    if (!GetWidget() || !GetWidget()->IsFullscreen())
      left = 86;
#endif
    for (views::View* button : {back_.get(), forward_.get(), reload_.get()}) {
      button->SetBounds(left, 6, 30, 32);
      left += 30;
    }
    const int right = width() - 12;
    const int open_width = 116;
    choose_->SetBounds(right - 28, 6, 28, 32);
    open_->SetBounds(right - 28 - open_width, 6, open_width, 32);
    const int start = left + 12;
    const int end = open_->x() - 12;
    const int address_width = std::max(0, std::min(420, end - start));
    const int centered = (width() - address_width) / 2;
    address_->SetBounds(
        std::clamp(centered, start, std::max(start, end - address_width)), 6,
        address_width, 32);
  }

  void OnPaintBackground(gfx::Canvas* canvas) override {
    const bool dark = LittleDark(this);
    canvas->DrawColor(dark ? SkColorSetRGB(0x25, 0x25, 0x27)
                           : SkColorSetRGB(0xF3, 0xF3, 0xF3));
    cc::PaintFlags fill;
    fill.setAntiAlias(true);
    fill.setColor(dark ? SkColorSetRGB(0x35, 0x35, 0x38) : SK_ColorWHITE);
    const gfx::RectF action(open_->x(), 6, open_->width() + choose_->width(),
                            32);
    canvas->DrawRoundRect(action, 8, fill);
    fill.setStyle(cc::PaintFlags::kStroke_Style);
    fill.setStrokeWidth(1);
    fill.setColor(SkColorSetA(dark ? SK_ColorWHITE : SK_ColorBLACK, 20));
    canvas->DrawRoundRect(action, 8, fill);
  }

  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    address_->SetEnabledTextColors(LittleForeground(this));
    open_->SetEnabledTextColors(LittleForeground(this));
  }

  bool AcceleratorPressed(const ui::Accelerator& accelerator) override {
    if (accelerator.IsAltDown())
      ChooseWindow();
    else
      Promote();
    return true;
  }

  void OnTabStripModelChanged(TabStripModel*,
                              const TabStripModelChange&,
                              const TabStripSelectionChange&) override {
    Update();
  }
  void OnTabChangedAt(tabs::TabInterface*, TabChangeType) override { Update(); }

  bool IsCommandIdEnabled(int id) const override { return true; }
  void ExecuteCommand(int id, int) override {
    base::WeakPtr<BrowserWindowInterface> target;
    if (id > 0 && id <= static_cast<int>(targets_.size()))
      target = targets_[id - 1];
    // Detaching the last tab destroys this header; wait until menu dispatch
    // ends.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<BrowserWindowInterface> little,
               base::WeakPtr<BrowserWindowInterface> target, bool new_window) {
              if (!little)
                return;
              BrowserWindowInterface* destination = target.get();
              if (new_window) {
                destination = CreateBrowserWindow(
                    BrowserWindowCreateParams(little->GetProfile(), true));
              }
              OpenInMori(little.get(), destination);
            },
            browser_->GetWeakPtr(), target, id == 0));
  }

 private:
  LittleIconButton* Navigation(const char* icon,
                               std::u16string name,
                               int command) {
    return AddChildView(std::make_unique<LittleIconButton>(
        base::BindRepeating(
            [](BrowserWindowInterface* b, int command) {
              chrome::ExecuteCommand(b, command);
            },
            browser_, command),
        icon, name));
  }
  void Update() {
    auto* contents = browser_->GetTabStripModel()->GetActiveWebContents();
    const GURL url = contents ? contents->GetVisibleURL() : GURL();
    address_->SetText(url.has_host() ? base::UTF8ToUTF16(url.host())
                                     : u"Search or enter URL");
    address_->SetTooltipText(url.is_empty() ? u"Search or enter URL"
                                            : base::UTF8ToUTF16(url.spec()));
    address_->GetViewAccessibility().SetName(u"Address and search");
    back_->SetEnabled(contents && contents->GetController().CanGoBack());
    forward_->SetEnabled(contents && contents->GetController().CanGoForward());
    open_->SetEnabled(contents != nullptr);
  }
  void Promote() { OpenInMori(browser_); }
  void ChooseWindow() {
    if (runner_ && runner_->IsRunning())
      return;
    runner_.reset();
    menu_.Clear();
    targets_.clear();
    ProfileBrowserCollection::GetForProfile(browser_->GetProfile())
        ->ForEach(
            [&](BrowserWindowInterface* b) {
              if (b->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
                  b->IsDeleteScheduled())
                return true;
              targets_.push_back(b->GetWeakPtr());
              auto* contents = b->GetTabStripModel()->GetActiveWebContents();
              std::u16string title = contents ? contents->GetTitle() : u"Ramosus";
              menu_.AddItem(static_cast<int>(targets_.size()),
                            title.empty() ? u"Ramosus" : title);
              return true;
            },
            BrowserCollection::Order::kActivation);
    if (!targets_.empty())
      menu_.AddSeparator(ui::NORMAL_SEPARATOR);
    menu_.AddItem(0, u"New Ramosus Window");
    runner_ = std::make_unique<views::MenuRunner>(
        &menu_, views::MenuRunner::HAS_MNEMONICS);
    runner_->RunMenuAt(GetWidget(), nullptr, choose_->GetBoundsInScreen(),
                       views::MenuAnchorPosition::kTopRight,
                       ui::mojom::MenuSourceType::kNone);
  }
  raw_ptr<BrowserWindowInterface> browser_;
  raw_ptr<LittleIconButton> back_;
  raw_ptr<LittleIconButton> forward_;
  raw_ptr<LittleIconButton> reload_;
  raw_ptr<views::LabelButton> address_;
  raw_ptr<views::LabelButton> open_;
  raw_ptr<LittleIconButton> choose_;
  std::vector<base::WeakPtr<BrowserWindowInterface>> targets_;
  ui::SimpleMenuModel menu_;
  std::unique_ptr<views::MenuRunner> runner_;
};
BEGIN_METADATA(LittleHeader)
END_METADATA

}  // namespace

int ArchiveAfterHours(Profile* profile) {
  return Settings::For(profile)->archive_after_hours();
}

void SetArchiveAfterHours(Profile* profile, int hours) {
  Settings::For(profile)->set_archive_after_hours(hours);
}

bool SortTodayByRecentUse(Profile* profile) {
  return Settings::For(profile)->sort_today_by_use();
}

void SetSortTodayByRecentUse(Profile* profile, bool by_use) {
  Settings::For(profile)->set_sort_today_by_use(by_use);
}

bool SyncsWorkspace(Profile* profile) {
  return Settings::For(profile)->syncs_workspace();
}

void SetSyncsWorkspace(Profile* profile, bool on) {
  Settings::For(profile)->set_syncs_workspace(on);
}

bool SyncsEvidence(Profile* profile) {
  return Settings::For(profile)->syncs_evidence();
}

void SetSyncsEvidence(Profile* profile, bool on) {
  Settings::For(profile)->set_syncs_evidence(on);
}

bool LearnsFromUse(Profile* profile) {
  return Settings::For(profile)->learns();
}

void SetLearnsFromUse(Profile* profile, bool learns) {
  Settings::For(profile)->set_learns(learns);
}

std::string LearningExcludedSites(Profile* profile) {
  return Settings::For(profile)->learn_excluded();
}

void SetLearningExcludedSites(Profile* profile, std::string sites) {
  Settings::For(profile)->set_learn_excluded(std::move(sites));
}

std::optional<std::string> GetAutoRuleSetting(Profile* profile,
                                              std::string_view key) {
  return Settings::For(profile)->auto_rule(key);
}

void SetAutoRuleSetting(Profile* profile,
                        std::string_view key,
                        std::string mode) {
  Settings::For(profile)->set_auto_rule(key, std::move(mode));
}

std::string StudioProjectFolder(Profile* profile, std::string_view origin) {
  return Settings::For(profile)->studio_folder(origin);
}

void SetStudioProjectFolder(Profile* profile,
                            std::string origin,
                            std::string path) {
  Settings::For(profile)->set_studio_folder(std::move(origin), std::move(path));
}

std::vector<std::string> IdentityBarOrder(Profile* profile) {
  return Settings::For(profile)->identity_bar_order();
}

void SetIdentityBarOrder(Profile* profile, std::vector<std::string> keys) {
  Settings::For(profile)->set_identity_bar_order(std::move(keys));
}

std::optional<std::string> ArcImportTarget(Profile* profile,
                                           const std::string& arc_id) {
  return Settings::For(profile)->arc_import_target(arc_id);
}

void SetArcImportTarget(Profile* profile,
                        const std::string& arc_id,
                        const std::string& profile_dir) {
  Settings::For(profile)->set_arc_import_target(arc_id, profile_dir);
}

// Kept in the same local map as the Arc targets, under keys no Arc profile
// id has ("copied-space:<folder>/<space id>"): the planner only looks keys
// up by Arc id, so the two never meet.
std::string CopiedSpaceKey(const std::string& profile_dir,
                           const std::string& space_id) {
  return "copied-space:" + profile_dir + "/" + space_id;
}

bool WasSpaceCopied(Profile* profile,
                    const std::string& profile_dir,
                    const std::string& space_id) {
  return Settings::For(profile)
      ->arc_import_target(CopiedSpaceKey(profile_dir, space_id))
      .has_value();
}

void MarkSpaceCopied(Profile* profile,
                     const std::string& profile_dir,
                     const std::string& space_id) {
  Settings::For(profile)->set_arc_import_target(
      CopiedSpaceKey(profile_dir, space_id), profile_dir);
}

void WhenMoriSettingsLoaded(Profile* profile, base::OnceClosure closure) {
  Settings::For(profile)->WhenLoaded(std::move(closure));
}

base::CallbackListSubscription AddMoriSettingsCallback(
    Profile* profile,
    base::RepeatingClosure changed) {
  return Settings::For(profile)->AddObserver(std::move(changed));
}

bool SpacesUngrouped(Profile* profile) {
  return Settings::For(profile)->spaces_ungrouped();
}

void SetSpacesUngrouped(Profile* profile) {
  Settings::For(profile)->set_spaces_ungrouped();
}

bool SearchEnginesSetUp(Profile* profile) {
  return Settings::For(profile)->search_engines_set_up();
}

void SetSearchEnginesSetUp(Profile* profile) {
  Settings::For(profile)->set_search_engines_set_up();
}

bool LinksOpenInLittle(Profile* profile) {
  return Settings::For(profile)->links_in_little();
}

void SetLinksOpenInLittle(Profile* profile, bool little) {
  Settings::For(profile)->set_links_in_little(little);
}

bool ShouldOpenInLittle(BrowserWindowInterface* browser, const GURL& url) {
  if (!browser || !url.SchemeIsHTTPOrHTTPS() ||
      browser->GetProfile()->IsOffTheRecord()) {
    return false;
  }
  // Identities P3: a link rule takes the link wherever it says (flag on
  // only; RouteLinkFrom is nullopt with the flag off).
  if (IdentitiesEnabled() && RouteLinkFrom(browser->GetProfile(), url)) {
    return true;
  }
  return LinksOpenInLittle(browser->GetProfile());
}

void OpenLittle(Profile* profile, const GURL& url) {
  if (IdentitiesEnabled()) {
    if (std::optional<routing::Destination> destination =
            RouteLinkFrom(profile, url)) {
      OpenRoutedLink(profile, url, *destination);
      return;
    }
  }
  OpenLittleWindow(profile, url);
}

void OpenLittleWindow(Profile* profile, const GURL& url) {
  BrowserWindowCreateParams params(BrowserWindowInterface::TYPE_POPUP, *profile,
                                   /*from_user_gesture=*/true);
  // Centred on the screen.
  const gfx::Rect work_area =
      display::Screen::Get()
          ->GetDisplayNearestPoint(
              display::Screen::Get()->GetCursorScreenPoint())
          .work_area();
  const int width = std::min(kWidth, work_area.width());
  const int height = std::min(kHeight, work_area.height());
  params.initial_bounds = gfx::Rect(
      work_area.x() + (work_area.width() - width) / 2,
      work_area.y() + (work_area.height() - height) / 2, width, height);
  params.initial_show_state = ui::mojom::WindowShowState::kNormal;
  BrowserWindowInterface* little;
  {
    base::AutoReset<bool> building(&g_building_little, true);
    little = CreateBrowserWindow(std::move(params));
  }
  NavigateParams nav(little, url, ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
  nav.disposition = WindowOpenDisposition::NEW_FOREGROUND_TAB;
  Navigate(&nav);
  little->GetWindow()->Show();
}

bool IsLittleWindow(BrowserWindowInterface* browser) {
  if (!browser || browser->GetType() != BrowserWindowInterface::TYPE_POPUP)
    return false;
  if (g_building_little)
    return true;
  auto* view = BrowserView::GetBrowserViewForBrowser(browser);
  return view && view->GetProperty(kLittleWindow);
}

bool IsLittleHeaderCaption(BrowserView* browser_view, const gfx::Point& point) {
  if (!IsLittleWindow(browser_view->browser()) || !browser_view->toolbar())
    return false;
  auto* toolbar = browser_view->toolbar();
  for (views::View* child : toolbar->children()) {
    if (std::string_view(child->GetClassName()) != "LittleHeader")
      continue;
    gfx::Point local(point);
    views::View::ConvertPointToTarget(browser_view->parent(), child, &local);
    return child->HitTestPoint(local) &&
           child->GetEventHandlerForPoint(local) == child;
  }
  return false;
}

bool OpenLittleInMori(BrowserWindowInterface* browser) {
  if (!IsLittleWindow(browser))
    return false;
  OpenInMori(browser);
  return true;
}

void MaybeAddLittleHeader(ToolbarView* toolbar, BrowserView* browser_view) {
  if (!g_building_little)
    return;
  browser_view->SetProperty(kLittleWindow, true);
  toolbar->SetBackground(nullptr);
  auto* header = toolbar->AddChildView(
      std::make_unique<LittleHeader>(browser_view->browser()));
  toolbar->SetLayoutManager(std::make_unique<LittleToolbarLayout>(header));
}

}  // namespace mori
