// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_auto_rules.h"

#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <utility>

#include "base/feature_list.h"
#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/i18n/time_formatting.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/uuid.h"
#include "chrome/browser/lifetime/browser_shutdown.h"
#include "chrome/browser/performance_manager/policies/discard_eligibility_policy.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/search_engines/template_url_service_factory.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/views/ramosus/ramosus_activities.h"
#include "chrome/browser/ui/views/ramosus/ramosus_folders.h"
#include "chrome/browser/ui/views/ramosus/ramosus_little.h"
#include "chrome/browser/ui/views/ramosus/ramosus_page_binding.h"
#include "chrome/browser/ui/views/ramosus/ramosus_ready_core.h"
#include "chrome/browser/ui/views/ramosus/ramosus_recent_order.h"
#include "chrome/browser/ui/views/ramosus/ramosus_toast.h"
#include "chrome/browser/ui/views/ramosus/ramosus_workspace.h"
#include "components/performance_manager/public/performance_manager.h"
#include "components/search_engines/template_url.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/split_tab_data.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "components/search_engines/template_url_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "ui/base/idle/idle.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"

namespace mori {

namespace {

using workspace::Container;
using workspace::Page;
using workspace::autorules::Mode;
using workspace::autorules::Rule;
namespace autorules = workspace::autorules;

constexpr base::TimeDelta kTick = base::Seconds(60);
constexpr base::TimeDelta kBusyRetry = base::Seconds(1);
constexpr int kBusyRetries = 10;
constexpr int kPresentSeconds = 60;

int64_t Now() {
  return base::Time::Now().ToDeltaSinceWindowsEpoch().InMicroseconds();
}

WorkspaceService* LoadedService(Profile* profile) {
  WorkspaceService* service = WorkspaceService::For(profile);
  return service && service->loaded() ? service : nullptr;
}

std::map<BrowserWindowInterface*, int64_t>& LastNotice() {
  static base::NoDestructor<std::map<BrowserWindowInterface*, int64_t>> last;
  return *last;
}

// "Why is this here?" (6.8.3): the last 50 placements per window, this run.
struct PlacementEntry {
  std::string page;
  Rule rule;
  base::Time at;
};
std::map<BrowserWindowInterface*, std::deque<PlacementEntry>>& Placements() {
  static base::NoDestructor<
      std::map<BrowserWindowInterface*, std::deque<PlacementEntry>>>
      placements;
  return *placements;
}

void NotePlacement(BrowserWindowInterface* browser,
                   const std::vector<std::string>& pages,
                   Rule rule) {
  std::deque<PlacementEntry>& log = Placements()[browser];
  for (const std::string& page : pages) {
    log.push_back({page, rule, base::Time::Now()});
  }
  while (log.size() > 50) {
    log.pop_front();
  }
}

// AU-01: Activities grouped automatically and still provisional (their
// title when made), and openers whose grouping the user undid. This run.
std::map<std::string, std::string>& Provisional() {
  static base::NoDestructor<std::map<std::string, std::string>> provisional;
  return *provisional;
}
std::set<std::string>& DeclinedOpeners() {
  static base::NoDestructor<std::set<std::string>> declined;
  return *declined;
}

int64_t LocalDay() {
  return (base::Time::Now().LocalMidnight() - base::Time::UnixEpoch())
      .InDays();
}

// Activities waiting for a name from their first page (AU-02); this run only.
std::set<std::string>& PendingNames() {
  static base::NoDestructor<std::set<std::string>> pending;
  return *pending;
}

// Search terms when `url` is a results page of the default search engine.
std::u16string SearchTermsOf(Profile* profile, const GURL& url) {
  TemplateURLService* templates =
      TemplateURLServiceFactory::GetForProfile(profile);
  if (!templates || !templates->loaded() || !url.is_valid()) {
    return std::u16string();
  }
  // The default engine first, then any engine registered for this host
  // (the terms as typed, not lower-cased as ExtractSearchMetadata does).
  std::u16string terms;
  const TemplateURLService* lookup = templates;
  for (const TemplateURL* engine :
       {lookup->GetDefaultSearchProvider(),
        lookup->GetTemplateURLForHost(std::string(url.host()))}) {
    if (engine && engine->ExtractSearchTermsFromURL(
                      url, templates->search_terms_data(), &terms) &&
        !terms.empty()) {
      return terms;
    }
  }
  return std::u16string();
}

std::string DomainOf(const GURL& url) {
  std::string domain = net::registry_controlled_domains::GetDomainAndRegistry(
      url, net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
  return domain.empty() ? std::string(url.host()) : domain;
}

// ---- Suggestions, promotion, demotion (6.8.4) -------------------------------

constexpr char kStatsKey[] = "auto_rule_stats";

autorules::Stats LoadStats(WorkspaceService* service) {
  if (std::optional<std::string> json = service->Meta(kStatsKey)) {
    if (std::optional<base::Value> value = base::JSONReader::Read(*json, 0);
        value && value->is_dict()) {
      return autorules::StatsFromValue(value->GetDict());
    }
  }
  return autorules::Stats();
}

void SaveStats(WorkspaceService* service, const autorules::Stats& stats) {
  service->SetMeta(kStatsKey,
                   base::WriteJson(autorules::StatsToValue(stats)).value_or("{}"));
}

std::u16string RuleDoing(Rule rule) {
  switch (rule) {
    case Rule::kGroup:
      return u"grouping tabs";
    case Rule::kResume:
      return u"bringing back paused Activities";
    case Rule::kSideBySide:
      return u"putting tabs side by side";
    default:
      return u"doing this";
  }
}

struct PendingSuggestion {
  Suggestion suggestion;
  base::OnceClosure accept;
};

std::map<BrowserWindowInterface*, PendingSuggestion>& Pending() {
  static base::NoDestructor<
      std::map<BrowserWindowInterface*, PendingSuggestion>>
      pending;
  return *pending;
}

base::RepeatingClosureList& SuggestionCallbacks() {
  static base::NoDestructor<base::RepeatingClosureList> callbacks;
  return *callbacks;
}

// Shows one suggestion in the window's chip (replacing any other), unless
// its key was turned down recently.
void Offer(BrowserWindowInterface* browser,
           Rule rule,
           const std::string& key,
           std::u16string text,
           std::u16string action,
           base::OnceClosure accept) {
  WorkspaceService* service = LoadedService(browser->GetProfile());
  if (!service) {
    return;
  }
  const autorules::Stats stats = LoadStats(service);
  if (auto it = stats.snoozes.find(autorules::SnoozeKey(rule, key));
      it != stats.snoozes.end() && autorules::Snoozed(it->second, Now())) {
    return;
  }
  Pending()[browser] = {Suggestion{rule, key, std::move(text),
                                   std::move(action)},
                        std::move(accept)};
  SuggestionCallbacks().Notify();
}

// An automatic action of `rule` was undone: twice in a week and the rule
// asks first from now on (said once).
void NoteUndone(BrowserWindowInterface* browser, Rule rule) {
  Profile* profile = browser->GetProfile();
  WorkspaceService* service = LoadedService(profile);
  // No counting while learning is off (D-06, 6.8.4).
  if (!service || !autorules::Promotable(rule) || !LearnsFromUse(profile)) {
    return;
  }
  autorules::Stats stats = LoadStats(service);
  autorules::RuleStats& rule_stats = stats.rules[rule];
  autorules::Record(rule_stats.undone, Now());
  const bool demote = AutoRuleMode(profile, rule) == Mode::kAuto &&
                      autorules::ShouldDemote(rule_stats, Now());
  if (demote) {
    rule_stats.undone.clear();
    SetAutoRuleMode(profile, rule, Mode::kSuggest);
  }
  SaveStats(service, stats);
  if (demote) {
    ShowToast(browser, u"Ramosus will ask before " + RuleDoing(rule),
              "lightbulb");
  }
}

// A page Ramosus may close for an automatic pause: Chromium's own discard
// protection (audio, capture, PiP, form input, ...; NEXT_GEN_SPEC 3.4).
// Unknown counts as protected.
bool Protected(content::WebContents* contents) {
  using performance_manager::policies::CanDiscardResult;
  using performance_manager::policies::DiscardEligibilityPolicy;
  if (!contents) {
    return false;
  }
  if (contents->IsCurrentlyAudible()) {
    return true;
  }
  auto* policy = DiscardEligibilityPolicy::GetFromGraph(
      performance_manager::PerformanceManager::GetGraph());
  base::WeakPtr<performance_manager::PageNode> node =
      performance_manager::PerformanceManager::GetPrimaryPageNodeForWebContents(
          contents);
  if (!policy || !node) {
    return true;
  }
  const CanDiscardResult result = policy->CanDiscard(
      node.get(), DiscardEligibilityPolicy::DiscardReason::PROACTIVE,
      /*ignore_recent_visibility=*/true);
  return result == CanDiscardResult::kProtected ||
         result == CanDiscardResult::kDisallowed;
}

// AU-04's action, automatic or accepted from the chip.
void ResumeNow(base::WeakPtr<BrowserWindowInterface> weak,
               tabs::TabHandle handle,
               autorules::PausedMatch match,
               bool automatic) {
  BrowserWindowInterface* browser = weak.get();
  tabs::TabInterface* tab = handle.Get();
  if (!browser || !tab || !tab->GetContents()) {
    return;
  }
  Profile* profile = browser->GetProfile();
  WorkspaceService* service = LoadedService(profile);
  content::WebContents* contents = tab->GetContents();
  std::optional<std::string> page_id = PageIdOf(contents);
  if (!service || !page_id) {
    return;
  }
  // Still as it was when the navigation finished.
  const workspace::Model& model = service->model();
  auto current = model.pages.find(*page_id);
  auto saved = model.pages.find(match.page);
  auto activity = model.activities.find(match.activity);
  if (current == model.pages.end() || saved == model.pages.end() ||
      activity == model.activities.end() ||
      current->second.container != Container::kRecent ||
      OpenActivitiesAnywhere(profile).contains(match.activity) ||
      !autorules::SamePage(GURL(saved->second.url),
                           contents->GetLastCommittedURL())) {
    return;
  }
  const Page before_tab = current->second;
  const Page before_saved = saved->second;
  const std::u16string title = base::UTF8ToUTF16(activity->second.title);
  // The tab becomes the Activity's page (no duplicate), then the Activity
  // comes back around it with the selection left alone.
  Page joined = before_saved;
  joined.url = contents->GetLastCommittedURL().spec();
  joined.title = base::UTF16ToUTF8(contents->GetTitle());
  joined.was_live = true;
  joined.last_active = joined.updated = Now();
  SetPageId(contents, joined.id);
  service->PutPage(joined);
  service->DropPage(before_tab.id);
  ResumeActivity(browser, match.activity, /*keep_selection=*/true);
  NotePlacement(browser, {joined.id}, Rule::kResume);
  ShowToastWithAction(
      browser, u"Resumed “" + title + u"”", "layers", u"Undo",
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> weak, tabs::TabHandle handle,
             Page before_tab, Page before_saved, std::string activity_id,
             bool automatic) {
            BrowserWindowInterface* browser = weak.get();
            WorkspaceService* service =
                browser ? LoadedService(browser->GetProfile()) : nullptr;
            if (!service) {
              return;
            }
            if (automatic) {
              NoteUndone(browser, Rule::kResume);
            }
            // The tab goes back to Today as its own page; the saved page and
            // the Activity go back to how they were.
            if (tabs::TabInterface* tab = handle.Get();
                tab && tab->GetContents()) {
              Page page = before_tab;
              page.url = tab->GetContents()->GetLastCommittedURL().spec();
              page.title = base::UTF16ToUTF8(tab->GetContents()->GetTitle());
              page.was_live = true;
              service->PutPage(page);
              SetPageId(tab->GetContents(), page.id);
            }
            service->PutPage(before_saved);
            PauseActivity(browser, activity_id, /*show_toast=*/false);
            RefreshSidebarRows();
          },
          weak, handle, before_tab, before_saved, match.activity, automatic));
}

void ResumeOnRevisit(base::WeakPtr<BrowserWindowInterface> weak,
                     tabs::TabHandle handle,
                     autorules::PausedMatch match,
                     int attempt) {
  BrowserWindowInterface* browser = weak.get();
  if (!browser || !handle.Get()) {
    return;
  }
  // The row moves into the Activity: not while the sidebar is in use.
  if (SidebarBusy(browser)) {
    if (attempt < kBusyRetries) {
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE,
          base::BindOnce(&ResumeOnRevisit, weak, handle, match, attempt + 1),
          kBusyRetry);
    }
    return;
  }
  Profile* profile = browser->GetProfile();
  WorkspaceService* service = LoadedService(profile);
  if (!service) {
    return;
  }
  auto activity = service->model().activities.find(match.activity);
  if (activity == service->model().activities.end()) {
    return;
  }
  if (AutoRuleSuggests(profile, Rule::kResume)) {
    Offer(browser, Rule::kResume, match.activity,
          u"This is in “" + base::UTF8ToUTF16(activity->second.title) + u"”",
          u"Resume",
          base::BindOnce(&ResumeNow, weak, handle, match,
                         /*automatic=*/false));
    return;
  }
  if (!TakeNoticeSlot(browser)) {
    return;  // Next revisit, not silently (6.8.3).
  }
  ResumeNow(weak, handle, match, /*automatic=*/true);
}

// Name a pending Activity from its page (AU-02).
void MaybeNameFromPage(content::WebContents* contents,
                       BrowserWindowInterface* browser,
                       const std::u16string& page_title) {
  if (PendingNames().empty()) {
    return;
  }
  Profile* profile = browser->GetProfile();
  WorkspaceService* service = LoadedService(profile);
  std::optional<std::string> page_id = PageIdOf(contents);
  if (!service || !page_id) {
    return;
  }
  auto page = service->model().pages.find(*page_id);
  if (page == service->model().pages.end() ||
      page->second.container != Container::kActivity ||
      !PendingNames().contains(page->second.activity_id)) {
    return;
  }
  const std::string activity_id = page->second.activity_id;
  auto activity = service->model().activities.find(activity_id);
  if (activity == service->model().activities.end() ||
      base::UTF8ToUTF16(activity->second.title) != autorules::kUntitled) {
    PendingNames().erase(activity_id);  // Renamed by hand, or gone.
    return;
  }
  const GURL url = contents->GetLastCommittedURL();
  if (!url.SchemeIsHTTPOrHTTPS() && !url.SchemeIsFile()) {
    return;  // Not the new-tab page or an internal page.
  }
  autorules::NameInput in;
  in.search_terms = SearchTermsOf(profile, url);
  in.page_titles = {page_title};
  const std::u16string name = autorules::NameForActivity(in);
  if (name == autorules::kUntitled) {
    return;  // Wait for a title.
  }
  PendingNames().erase(activity_id);
  workspace::UpdateActivity update;
  update.id = activity_id;
  update.title = base::UTF16ToUTF8(name);
  service->Apply(update, browser, "Name Activity");
  RefreshSidebarRows();
}

// Follows one tab's committed navigations and titles.
class PageWatcher : public content::WebContentsObserver,
                    public content::WebContentsUserData<PageWatcher> {
 public:
  explicit PageWatcher(content::WebContents* contents)
      : content::WebContentsObserver(contents),
        content::WebContentsUserData<PageWatcher>(*contents) {}

  // content::WebContentsObserver:
  void DidFinishNavigation(content::NavigationHandle* handle) override {
    if (!handle->IsInPrimaryMainFrame() || !handle->HasCommitted() ||
        handle->IsSameDocument() || handle->IsErrorPage()) {
      return;
    }
    tabs::TabInterface* tab =
        tabs::TabInterface::MaybeGetFromContents(web_contents());
    BrowserWindowInterface* browser =
        tab ? tab->GetBrowserWindowInterface() : nullptr;
    if (!browser) {
      return;
    }
    Profile* profile = browser->GetProfile();
    if (AutoRuleOn(profile, Rule::kName)) {
      // A results page names it at once; other pages wait for their title.
      MaybeNameFromPage(web_contents(), browser, std::u16string());
    }
    if (AutoRuleOn(profile, Rule::kResume) ||
        AutoRuleSuggests(profile, Rule::kResume)) {
      CheckRevisit(browser, tab, handle);
    }
  }

  void TitleWasSet(content::NavigationEntry* entry) override {
    if (!entry || entry != web_contents()->GetController().GetLastCommittedEntry()) {
      return;
    }
    tabs::TabInterface* tab =
        tabs::TabInterface::MaybeGetFromContents(web_contents());
    BrowserWindowInterface* browser =
        tab ? tab->GetBrowserWindowInterface() : nullptr;
    if (browser && AutoRuleOn(browser->GetProfile(), Rule::kName)) {
      MaybeNameFromPage(web_contents(), browser, entry->GetTitle());
    }
  }

 private:
  friend class content::WebContentsUserData<PageWatcher>;

  // AU-04: a page the user opened (typed, bookmark, link they clicked) that
  // a paused Activity of this Space holds.
  void CheckRevisit(BrowserWindowInterface* browser,
                    tabs::TabInterface* tab,
                    content::NavigationHandle* handle) {
    const ui::PageTransition transition = handle->GetPageTransition();
    // Back/forward and session restore are not "opening" a page.
    if (handle->IsHistory() ||
        (transition & (ui::PAGE_TRANSITION_CLIENT_REDIRECT |
                       ui::PAGE_TRANSITION_FORWARD_BACK))) {
      return;
    }
    const bool typed =
        ui::PageTransitionCoreTypeIs(transition, ui::PAGE_TRANSITION_TYPED) ||
        ui::PageTransitionCoreTypeIs(transition,
                                     ui::PAGE_TRANSITION_AUTO_BOOKMARK) ||
        (transition & ui::PAGE_TRANSITION_FROM_ADDRESS_BAR);
    const bool clicked =
        ui::PageTransitionCoreTypeIs(transition, ui::PAGE_TRANSITION_LINK) &&
        (!handle->IsRendererInitiated() ||
         handle->StartedWithTransientActivation());
    if (!typed && !clicked) {
      return;
    }
    Profile* profile = browser->GetProfile();
    WorkspaceService* service = LoadedService(profile);
    std::optional<std::string> page_id = PageIdOf(web_contents());
    if (!service || !page_id) {
      return;
    }
    auto page = service->model().pages.find(*page_id);
    if (page == service->model().pages.end() ||
        page->second.container != Container::kRecent) {
      return;
    }
    std::optional<autorules::PausedMatch> match = autorules::MatchPausedPage(
        service->model(), handle->GetURL(), WorkspaceSpaceOf(browser),
        OpenActivitiesAnywhere(profile));
    if (!match) {
      return;
    }
    // Not inside the navigation callback: the resume opens tabs.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&ResumeOnRevisit, browser->GetWeakPtr(),
                                  tab->GetHandle(), *match, 0));
  }

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(PageWatcher);

// The live pages of a window.
std::set<std::string> LivePages(BrowserWindowInterface* browser) {
  std::set<std::string> live;
  TabStripModel* model = browser->GetTabStripModel();
  for (int i = 0; i < model->count(); ++i) {
    if (std::optional<std::string> id =
            PageIdOf(model->GetTabAtIndex(i)->GetContents())) {
      live.insert(*id);
    }
  }
  return live;
}

tabs::TabInterface* TabOfPage(BrowserWindowInterface* browser,
                              const std::string& page_id) {
  TabStripModel* model = browser->GetTabStripModel();
  for (int i = 0; i < model->count(); ++i) {
    tabs::TabInterface* tab = model->GetTabAtIndex(i);
    if (PageIdOf(tab->GetContents()) == page_id) {
      return tab;
    }
  }
  return nullptr;
}

void GroupNow(base::WeakPtr<BrowserWindowInterface> weak,
              autorules::GroupPlan plan_value,
              bool automatic);

// AU-01: after a tab is added, its opener's recent Today children may make
// an Activity.
void CheckGroup(base::WeakPtr<BrowserWindowInterface> weak,
                tabs::TabHandle handle,
                int attempt) {
  BrowserWindowInterface* browser = weak.get();
  tabs::TabInterface* tab = handle.Get();
  if (!browser || !tab ||
      !(AutoRuleOn(browser->GetProfile(), Rule::kGroup) ||
        AutoRuleSuggests(browser->GetProfile(), Rule::kGroup))) {
    return;
  }
  WorkspaceService* service = LoadedService(browser->GetProfile());
  std::optional<std::string> page_id = PageIdOf(tab->GetContents());
  if (!service || !page_id) {
    return;
  }
  auto page = service->model().pages.find(*page_id);
  if (page == service->model().pages.end()) {
    return;
  }
  std::optional<autorules::GroupPlan> plan = autorules::GroupToMake(
      service->model(), LivePages(browser), page->second.opener_id,
      DeclinedOpeners(), Now());
  if (!plan) {
    return;
  }
  if (SidebarBusy(browser)) {
    if (attempt < kBusyRetries) {
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
          FROM_HERE, base::BindOnce(&CheckGroup, weak, handle, attempt + 1),
          kBusyRetry);
    }
    return;
  }
  if (AutoRuleSuggests(browser->GetProfile(), Rule::kGroup)) {
    Offer(browser, Rule::kGroup, plan->opener,
          u"Make an Activity from these " +
              base::NumberToString16(plan->pages.size()) + u" tabs?",
          u"Group",
          base::BindOnce(&GroupNow, weak, *plan, /*automatic=*/false));
    return;
  }
  if (!TakeNoticeSlot(browser)) {
    return;  // The next new tab from the same page tries again.
  }
  GroupNow(weak, *plan, /*automatic=*/true);
}

// AU-01's action, automatic or accepted from the chip.
void GroupNow(base::WeakPtr<BrowserWindowInterface> weak,
              autorules::GroupPlan plan_value,
              bool automatic) {
  BrowserWindowInterface* browser = weak.get();
  WorkspaceService* service =
      browser ? LoadedService(browser->GetProfile()) : nullptr;
  if (!service) {
    return;
  }
  // Still Today pages of this window.
  const std::set<std::string> live = LivePages(browser);
  for (const std::string& id : plan_value.pages) {
    auto page = service->model().pages.find(id);
    if (!live.contains(id) || page == service->model().pages.end() ||
        page->second.container != Container::kRecent) {
      return;
    }
  }
  const autorules::GroupPlan* plan = &plan_value;
  // Named from the opened pages (their shared opener's search or title).
  std::vector<tabs::TabInterface*> children;
  for (const std::string& id : plan->pages) {
    if (id != plan->opener) {
      if (tabs::TabInterface* child = TabOfPage(browser, id)) {
        children.push_back(child);
      }
    }
  }
  const std::u16string name = AutoActivityName(browser, children);
  const std::string id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  if (!service->ApplyAll(autorules::GroupOps(*plan, id,
                                             WorkspaceSpaceOf(browser), name),
                         browser, "Grouped tabs")) {
    return;
  }
  Provisional()[id] = base::UTF16ToUTF8(name);
  NoteActivityOpenIn(browser, id);
  NotePlacement(browser, plan->pages, Rule::kGroup);
  RefreshSidebarRows();
  ShowToastWithAction(
      browser,
      u"Grouped " + base::NumberToString16(plan->pages.size()) +
          u" tabs as “" + name + u"”",
      "layers", u"Undo",
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> weak, std::string id,
             std::string opener, bool automatic) {
            BrowserWindowInterface* browser = weak.get();
            WorkspaceService* service =
                browser ? LoadedService(browser->GetProfile()) : nullptr;
            if (!service) {
              return;
            }
            if (automatic) {
              NoteUndone(browser, Rule::kGroup);
            }
            DeclinedOpeners().insert(opener);
            Provisional().erase(id);
            std::vector<workspace::Op> ops =
                autorules::DissolveOps(service->model(), id);
            if (!ops.empty()) {
              service->ApplyAll(ops, nullptr, std::string());
            }
            RefreshSidebarRows();
          },
          weak, id, plan->opener, automatic));
}

// A provisional Activity down to one live tab goes back to Today; renamed
// or with a Kept page, it is the user's now.
void CheckProvisional(base::WeakPtr<BrowserWindowInterface> weak) {
  BrowserWindowInterface* browser = weak.get();
  WorkspaceService* service =
      browser ? LoadedService(browser->GetProfile()) : nullptr;
  if (!service || Provisional().empty()) {
    return;
  }
  const std::vector<std::string> open = OpenActivities(browser);
  std::vector<std::string> done;
  for (const auto& [id, title] : Provisional()) {
    auto activity = service->model().activities.find(id);
    if (activity == service->model().activities.end() ||
        activity->second.title != title) {
      done.push_back(id);
      continue;
    }
    if (std::ranges::find(open, id) == open.end()) {
      continue;  // Paused or in another window.
    }
    size_t live = 0;
    bool kept = false;
    TabStripModel* model = browser->GetTabStripModel();
    for (int i = 0; i < model->count(); ++i) {
      std::optional<ActivitySlot> slot =
          ActivitySlotOf(browser, model->GetTabAtIndex(i));
      if (slot && slot->id == id) {
        ++live;
        kept |= slot->kept;
      }
    }
    if (kept) {
      done.push_back(id);
    } else if (live <= 1) {
      std::vector<workspace::Op> ops =
          autorules::DissolveOps(service->model(), id);
      if (!ops.empty()) {
        service->ApplyAll(ops, nullptr, std::string());
      }
      done.push_back(id);
    }
  }
  for (const std::string& id : done) {
    Provisional().erase(id);
  }
  if (!done.empty()) {
    RefreshSidebarRows();
  }
}

// AU-08's action: the two tabs side by side, the one in front first.
void SplitNow(base::WeakPtr<BrowserWindowInterface> weak,
              tabs::TabHandle first,
              tabs::TabHandle second,
              bool automatic) {
  BrowserWindowInterface* browser = weak.get();
  if (!browser) {
    return;
  }
  // The very tabs gone back and forth between: a page can be open in more
  // than one tab, and its page id would find any of them.
  tabs::TabInterface* a = first.Get();
  tabs::TabInterface* b = second.Get();
  if (!a || !b || a == b || a->IsSplit() || b->IsSplit() ||
      browser->GetTabStripModel()->GetIndexOfTab(a) == TabStripModel::kNoTab ||
      browser->GetTabStripModel()->GetIndexOfTab(b) == TabStripModel::kNoTab) {
    return;
  }
  TabStripModel* model = browser->GetTabStripModel();
  if (model->GetActiveTab() == b) {
    std::swap(a, b);
  }
  const split_tabs::SplitTabId split = model->AddToNewSplit(
      {model->GetIndexOfTab(a), model->GetIndexOfTab(b)},
      split_tabs::SplitTabVisualData(split_tabs::SplitTabLayout::kSideBySide),
      split_tabs::SplitTabCreatedSource::kTabContextMenu);
  // Accepted from the chip while on a third tab: show the split.
  if (tabs::TabInterface* active = model->GetActiveTab();
      active != a && active != b) {
    model->ActivateTabAt(model->GetIndexOfTab(a));
  }
  if (!automatic) {
    return;
  }
  ShowToastWithAction(
      browser, u"Side by side", "columns-2", u"Undo",
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> weak,
             split_tabs::SplitTabId split) {
            BrowserWindowInterface* browser = weak.get();
            if (!browser) {
              return;
            }
            NoteUndone(browser, Rule::kSideBySide);
            TabStripModel* model = browser->GetTabStripModel();
            if (model->ContainsSplit(split)) {
              model->RemoveSplit(split);
            }
          },
          weak, split));
}

// One window: the idle check (AU-03) and the tabs' watchers.
class WindowRules : public TabStripModelObserver {
 public:
  explicit WindowRules(BrowserWindowInterface* browser) : browser_(browser) {
    TabStripModel* model = browser->GetTabStripModel();
    for (int i = 0; i < model->count(); ++i) {
      Watch(model->GetTabAtIndex(i)->GetContents());
    }
    model->AddObserver(this);
    timer_.Start(FROM_HERE, kTick,
                 base::BindRepeating(&WindowRules::CheckIdle,
                                     base::Unretained(this)));
  }
  ~WindowRules() override = default;

  // The window closed: stop the tick and stop watching its tabs.
  void Shutdown() {
    timer_.Stop();
    if (browser_) {
      browser_->GetTabStripModel()->RemoveObserver(this);
    }
    browser_ = nullptr;
  }

  // TabStripModelObserver:
  void OnTabStripModelChanged(TabStripModel* model,
                              const TabStripModelChange& change,
                              const TabStripSelectionChange& selection) override {
    if (change.type() == TabStripModelChange::kInserted) {
      for (const auto& inserted : change.GetInsert()->contents) {
        Watch(inserted.contents);
        // After the page binding has given it a page.
        base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
            FROM_HERE, base::BindOnce(&CheckGroup, browser_->GetWeakPtr(),
                                      inserted.tab->GetHandle(), 0));
      }
    } else if (change.type() == TabStripModelChange::kRemoved ||
               change.type() == TabStripModelChange::kMoved) {
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(&CheckProvisional, browser_->GetWeakPtr()));
    } else if (change.type() == TabStripModelChange::kReplaced) {
      Watch(change.GetReplace()->new_contents);
    }
    if (selection.active_tab_changed() && selection.new_tab) {
      CheckAlternation(selection.new_tab, selection.old_tab);
    }
  }

  // AU-03 on close: a window closed (not the app quitting, which session
  // restore brings back) leaves its Activities paused, on the shelf.
  // Sent while the tabs are still in the model.
  void WillCloseAllTabs(TabStripModel* model) override {
    if (!AutoRuleOn(browser_->GetProfile(), Rule::kPause) ||
        browser_shutdown::IsTryingToQuit()) {
      return;
    }
    paused_on_close_ = PauseActivitiesForClosingWindow(browser_);
  }

  void CloseAllTabsStopped(TabStripModel* model,
                           CloseAllStoppedReason reason) override {
    if (reason == kCloseAllCanceled && !paused_on_close_.empty()) {
      ReopenActivitiesAfterCancelledClose(browser_, paused_on_close_);
    }
    paused_on_close_.clear();
  }

 private:
  static void Watch(content::WebContents* contents) {
    if (contents) {
      PageWatcher::CreateForWebContents(contents);
    }
  }

  // AU-03: one idle Activity per tick, only while the window is in front
  // and the sidebar is not in use.
  // Reflex R4 (11.3, with RamosusReflex): a crowded Today with idle tabs
  // offers to save them for Later. Only a suggestion; never replaces one.
  void CheckTidyToday() {
    Profile* profile = browser_->GetProfile();
    if (!base::FeatureList::IsEnabled(kRamosusReflex) ||
        !AutoRuleSuggests(profile, Rule::kTidyToday) || !browser_->IsActive() ||
        Pending().contains(browser_)) {
      return;
    }
    TabStripModel* model = browser_->GetTabStripModel();
    std::vector<tabs::TabHandle> today;
    std::vector<int64_t> last_active;
    for (int i = 0; i < model->count(); ++i) {
      tabs::TabInterface* tab = model->GetTabAtIndex(i);
      content::WebContents* contents = tab->GetContents();
      if (tab == model->GetActiveTab() || tab->IsPinned() || tab->IsSplit() ||
          GetTabFolder(tab) || ActivitySlotOf(browser_, tab) || !contents ||
          contents->IsCurrentlyAudible() ||
          !contents->GetLastCommittedURL().SchemeIsHTTPOrHTTPS()) {
        continue;
      }
      today.push_back(tab->GetHandle());
      last_active.push_back(contents->GetLastActiveTime()
                                .ToDeltaSinceWindowsEpoch()
                                .InMicroseconds());
    }
    const std::vector<size_t> idle =
        workspace::ready::CrowdedTodayIdle(last_active, Now());
    if (idle.empty()) {
      return;
    }
    std::vector<tabs::TabHandle> handles;
    for (size_t i : idle) {
      handles.push_back(today[i]);
    }
    Offer(browser_, Rule::kTidyToday, "today",
          base::NumberToString16(handles.size()) +
              u" idle tabs · Save for Later?",
          u"Save",
          base::BindOnce(
              [](base::WeakPtr<BrowserWindowInterface> weak,
                 std::vector<tabs::TabHandle> handles) {
                BrowserWindowInterface* browser = weak.get();
                if (!browser) {
                  return;
                }
                std::vector<tabs::TabInterface*> tabs;
                for (const tabs::TabHandle& handle : handles) {
                  if (tabs::TabInterface* tab = handle.Get()) {
                    tabs.push_back(tab);
                  }
                }
                SaveTabsForLater(browser, tabs);
              },
              browser_->GetWeakPtr(), std::move(handles)));
  }

  void CheckIdle() {
    CheckFocus();
    CheckTidyToday();
    Profile* profile = browser_->GetProfile();
    // In front, someone at the Mac in the last minute (so they see the
    // toast), the sidebar not in use. Time is wall-clock: a night of sleep
    // counts (TimeTicks would not).
    if (!AutoRuleOn(profile, Rule::kPause) || !browser_->IsActive() ||
        ui::CalculateIdleTime() > kPresentSeconds || SidebarBusy(browser_)) {
      return;
    }
    WorkspaceService* service = LoadedService(profile);
    if (!service) {
      return;
    }
    TabStripModel* model = browser_->GetTabStripModel();
    std::string selected;
    if (tabs::TabInterface* active = model->GetActiveTab()) {
      if (std::optional<ActivitySlot> slot = ActivitySlotOf(browser_, active)) {
        selected = slot->id;
      }
    }
    const std::optional<std::string> focused = FocusedActivity(browser_);
    for (const std::string& id : autorules::IdleActivities(
             service->model(), OpenActivities(browser_), selected, Now())) {
      if (focused == id || HasProtectedTab(id)) {
        continue;
      }
      if (TakeNoticeSlot(browser_)) {
        PauseActivity(browser_, id);  // Shows "Paused · Undo".
      }
      return;
    }
  }

 public:
  // AU-08: going back and forth between two tabs of one section (Today, or
  // one Activity) that are not in a split.
  void CheckAlternation(tabs::TabInterface* tab, tabs::TabInterface* before) {
    Profile* profile = browser_->GetProfile();
    const bool automatic = AutoRuleOn(profile, Rule::kSideBySide);
    if (!automatic && !AutoRuleSuggests(profile, Rule::kSideBySide)) {
      return;
    }
    const std::string key = AlternationKey(tab);
    std::optional<std::pair<std::string, std::string>> pair =
        alternation_.Note(key, Now());
    // The pair is this tab and the one just left (the run alternates).
    if (!pair || !before || AlternationKey(before).empty() ||
        AlternationKey(before) == key) {
      return;
    }
    const size_t cut_a = pair->first.find('\n');
    const size_t cut_b = pair->second.find('\n');
    if (pair->first.substr(0, cut_a) != pair->second.substr(0, cut_b)) {
      return;  // Different sections: a split would pull one across.
    }
    const std::string a = pair->first.substr(cut_a + 1);
    const std::string b = pair->second.substr(cut_b + 1);
    if (!automatic) {
      Offer(browser_, Rule::kSideBySide, a + "|" + b,
            u"Compare side by side?", u"Compare",
            base::BindOnce(&SplitNow, browser_->GetWeakPtr(),
                           before->GetHandle(), tab->GetHandle(),
                           /*automatic=*/false));
      return;
    }
    if (!SidebarBusy(browser_) && TakeNoticeSlot(browser_)) {
      // Not from inside this observer call: the tab strip forbids changing
      // it while it notifies (a CHECK in TabStripModel's reentrancy guard).
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(&SplitNow, browser_->GetWeakPtr(),
                         before->GetHandle(), tab->GetHandle(),
                         /*automatic=*/true));
    }
  }

  // "section\npage id" for a tab AU-08 may split, else empty.
  std::string AlternationKey(tabs::TabInterface* tab) {
    std::optional<std::string> page_id =
        tab->GetContents() ? PageIdOf(tab->GetContents()) : std::nullopt;
    if (!page_id || tab->IsSplit() || tab->IsPinned() || GetTabFolder(tab)) {
      return std::string();
    }
    std::optional<ActivitySlot> slot = ActivitySlotOf(browser_, tab);
    return (slot ? slot->id : std::string("today")) + "\n" + *page_id;
  }

  // AU-06 and AU-07, from the page binding's one-second dwell.
  void TabUsed(tabs::TabInterface* tab) {
    Profile* profile = browser_->GetProfile();
    WorkspaceService* service = LoadedService(profile);
    std::optional<std::string> page_id =
        tab && tab->GetContents() ? PageIdOf(tab->GetContents())
                                  : std::nullopt;
    if (!service || !page_id) {
      return;
    }
    std::optional<ActivitySlot> slot = ActivitySlotOf(browser_, tab);
    focus_.Note(slot ? slot->id : std::string(), Now());
    // AU-06 counts days only while learning is on (D-06).
    if (AutoRuleOn(profile, Rule::kKeep) && LearnsFromUse(profile)) {
      auto page = service->model().pages.find(*page_id);
      if (page != service->model().pages.end()) {
        Page used = autorules::WithUse(page->second, LocalDay());
        if (!(used == page->second)) {
          service->PutPage(used);
        }
        if (autorules::KeepDue(used) && !SidebarBusy(browser_) &&
            TakeNoticeSlot(browser_)) {
          SetTabKept(browser_, tab, true);
          NotePlacement(browser_, {used.id}, Rule::kKeep);
          ShowToastWithAction(
              browser_,
              u"Kept “" + base::UTF8ToUTF16(used.title) +
                  u"” — you keep coming back to it",
              "pin", u"Undo",
              base::BindOnce(
                  [](base::WeakPtr<BrowserWindowInterface> weak,
                     tabs::TabHandle handle) {
                    if (weak && handle.Get()) {
                      SetTabKept(weak.get(), handle.Get(), false);
                    }
                  },
                  browser_->GetWeakPtr(), tab->GetHandle()));
        }
      }
    }
    CheckFocus();
  }

  // AU-07: visual only (nothing moves), so no notice slot; the summary row
  // says it and ends it.
  void CheckFocus() {
    const std::optional<std::string> focused = FocusedActivity(browser_);
    if (auto_focused_ && focused != auto_focused_) {
      user_ended_[*auto_focused_] = Now();  // Ended or left: respect it.
      auto_focused_.reset();
    }
    if (focused || !AutoRuleOn(browser_->GetProfile(), Rule::kFocus)) {
      return;
    }
    size_t tabs = 0;
    TabStripModel* model = browser_->GetTabStripModel();
    for (int i = 0; i < model->count(); ++i) {
      std::optional<ActivitySlot> slot =
          ActivitySlotOf(browser_, model->GetTabAtIndex(i));
      tabs += slot && slot->id == focus_.activity;
    }
    std::optional<int64_t> ended;
    if (auto it = user_ended_.find(focus_.activity); it != user_ended_.end()) {
      ended = it->second;
    }
    if (autorules::FocusDue(focus_, tabs, ended, Now())) {
      SetFocusedActivity(browser_, focus_.activity);
      auto_focused_ = focus_.activity;
    }
  }

 private:
  bool HasProtectedTab(const std::string& activity_id) {
    TabStripModel* model = browser_->GetTabStripModel();
    for (int i = 0; i < model->count(); ++i) {
      tabs::TabInterface* tab = model->GetTabAtIndex(i);
      std::optional<ActivitySlot> slot = ActivitySlotOf(browser_, tab);
      if (slot && slot->id == activity_id && Protected(tab->GetContents())) {
        return true;
      }
    }
    return false;
  }

  raw_ptr<BrowserWindowInterface> browser_;
  base::RepeatingTimer timer_;
  std::vector<std::string> paused_on_close_;
  autorules::FocusRun focus_;
  autorules::Alternation alternation_;
  std::optional<std::string> auto_focused_;
  std::map<std::string, int64_t> user_ended_;

};

std::map<BrowserWindowInterface*, std::unique_ptr<WindowRules>>& Windows() {
  static base::NoDestructor<
      std::map<BrowserWindowInterface*, std::unique_ptr<WindowRules>>>
      windows;
  return *windows;
}

std::map<BrowserWindowInterface*, base::CallbackListSubscription>&
CloseSubscriptions() {
  static base::NoDestructor<
      std::map<BrowserWindowInterface*, base::CallbackListSubscription>>
      subscriptions;
  return *subscriptions;
}

}  // namespace

Mode AutoRuleMode(Profile* profile, Rule rule) {
  if (std::optional<std::string> name =
          GetAutoRuleSetting(profile, autorules::KeyOf(rule))) {
    if (std::optional<Mode> mode = autorules::ParseMode(*name)) {
      return *mode;
    }
  }
  return autorules::DefaultMode(rule);
}

void SetAutoRuleMode(Profile* profile, Rule rule, Mode mode) {
  SetAutoRuleSetting(profile, autorules::KeyOf(rule),
                     std::string(autorules::ModeName(mode)));
}

bool AutoRuleSuggests(Profile* profile, Rule rule) {
  return profile &&
         (autorules::Promotable(rule) || autorules::SuggestOnly(rule)) &&
         base::FeatureList::IsEnabled(kRamosusAutoRules) &&
         WorkspaceService::IsEnabledFor(profile) &&
         AutoRuleMode(profile, rule) == Mode::kSuggest;
}

std::optional<Suggestion> CurrentSuggestion(BrowserWindowInterface* browser) {
  auto it = Pending().find(browser);
  if (it == Pending().end()) {
    return std::nullopt;
  }
  return it->second.suggestion;
}

void AcceptSuggestion(BrowserWindowInterface* browser) {
  auto it = Pending().find(browser);
  if (it == Pending().end()) {
    return;
  }
  PendingSuggestion pending = std::move(it->second);
  Pending().erase(it);
  SuggestionCallbacks().Notify();
  std::move(pending.accept).Run();
  Profile* profile = browser->GetProfile();
  WorkspaceService* service = LoadedService(profile);
  if (!service || !LearnsFromUse(profile)) {
    return;  // No counting while learning is off (D-06, 6.8.4).
  }
  const Rule rule = pending.suggestion.rule;
  autorules::Stats stats = LoadStats(service);
  autorules::Record(stats.rules[rule].accepted, Now());
  const bool promote = autorules::Promotable(rule) &&
                       AutoRuleMode(profile, rule) == Mode::kSuggest &&
                       autorules::ShouldPromote(stats.rules[rule], Now());
  if (promote) {
    stats.rules[rule].accepted.clear();
    SetAutoRuleMode(profile, rule, Mode::kAuto);
  }
  SaveStats(service, stats);
  if (promote) {
    ShowToastWithAction(
        browser, u"From now on Ramosus does this on its own", "lightbulb",
        u"Keep Asking",
        base::BindOnce(
            [](base::WeakPtr<BrowserWindowInterface> weak, Rule rule) {
              if (BrowserWindowInterface* browser = weak.get()) {
                SetAutoRuleMode(browser->GetProfile(), rule, Mode::kSuggest);
              }
            },
            browser->GetWeakPtr(), rule));
  }
}

void DismissSuggestion(BrowserWindowInterface* browser) {
  auto it = Pending().find(browser);
  if (it == Pending().end()) {
    return;
  }
  const Suggestion suggestion = it->second.suggestion;
  Pending().erase(it);
  SuggestionCallbacks().Notify();
  if (WorkspaceService* service = LoadedService(browser->GetProfile())) {
    autorules::Stats stats = LoadStats(service);
    if (LearnsFromUse(browser->GetProfile())) {
      autorules::Record(stats.rules[suggestion.rule].dismissed, Now());
    }
    const std::string key =
        autorules::SnoozeKey(suggestion.rule, suggestion.key);
    stats.snoozes[key] = autorules::AfterDismiss(stats.snoozes[key], Now());
    // Expired snoozes go, so the record stays small.
    std::erase_if(stats.snoozes, [](const auto& entry) {
      return !autorules::Snoozed(entry.second, Now());
    });
    SaveStats(service, stats);
  }
}

base::CallbackListSubscription AddSuggestionChangedCallback(
    base::RepeatingClosure callback) {
  return SuggestionCallbacks().Add(std::move(callback));
}

bool AutoRuleOn(Profile* profile, Rule rule) {
  return profile && !autorules::SuggestOnly(rule) &&
         base::FeatureList::IsEnabled(kRamosusAutoRules) &&
         WorkspaceService::IsEnabledFor(profile) &&
         AutoRuleMode(profile, rule) == Mode::kAuto;
}

void AttachAutoRules(BrowserWindowInterface* browser) {
  if (!base::FeatureList::IsEnabled(kRamosusAutoRules) ||
      Windows().contains(browser)) {
    return;
  }
  Windows()[browser] = std::make_unique<WindowRules>(browser);
  CloseSubscriptions()[browser] =
      browser->RegisterBrowserDidClose(base::BindRepeating(
          [](BrowserWindowInterface* browser) {
            LastNotice().erase(browser);
            Placements().erase(browser);
            if (Pending().erase(browser)) {
              SuggestionCallbacks().Notify();
            }
            auto it = Windows().find(browser);
            if (it != Windows().end()) {
              std::unique_ptr<WindowRules> rules = std::move(it->second);
              Windows().erase(it);
              rules->Shutdown();  // No tick may reach the closed window.
              base::SingleThreadTaskRunner::GetCurrentDefault()->DeleteSoon(
                  FROM_HERE, std::move(rules));
            }
            // Not erased here: this callback is owned by the subscription.
            // The window is gone by the time this runs, so only its address
            // is kept, as a key (a bound raw pointer would dangle).
            const uintptr_t key = reinterpret_cast<uintptr_t>(browser);
            base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
                FROM_HERE, base::BindOnce(
                               [](uintptr_t key) {
                                 std::erase_if(
                                     CloseSubscriptions(),
                                     [key](const auto& entry) {
                                       return reinterpret_cast<uintptr_t>(
                                                  entry.first) == key;
                                     });
                               },
                               key));
          }));
}

bool TakeNoticeSlot(BrowserWindowInterface* browser) {
  const int64_t now = Now();
  auto it = LastNotice().find(browser);
  if (!autorules::MayNotify(
          it == LastNotice().end() ? std::nullopt
                                   : std::optional<int64_t>(it->second),
          now)) {
    return false;
  }
  LastNotice()[browser] = now;
  return true;
}

std::u16string AutoActivityName(BrowserWindowInterface* browser,
                                const std::vector<tabs::TabInterface*>& tabs) {
  Profile* profile = browser->GetProfile();
  WorkspaceService* service = LoadedService(profile);
  TabStripModel* model = browser->GetTabStripModel();
  autorules::NameInput in;
  std::optional<std::string> common_opener;
  bool openers_agree = true;
  std::u16string opener_title;
  for (tabs::TabInterface* tab : tabs) {
    content::WebContents* contents = tab ? tab->GetContents() : nullptr;
    if (!contents) {
      continue;
    }
    const GURL url = contents->GetLastCommittedURL();
    in.page_titles.push_back(contents->GetTitle());
    in.hosts.push_back(DomainOf(url));
    // The opener: a live tab, or the page recorded as its opener.
    GURL opener_url;
    std::u16string this_opener_title;
    std::string opener_key;
    const int index = model->GetIndexOfTab(tab);
    if (tabs::TabInterface* opener =
            index == TabStripModel::kNoTab ? nullptr
                                           : model->GetOpenerOfTabAt(index);
        opener && opener->GetContents()) {
      opener_url = opener->GetContents()->GetLastCommittedURL();
      this_opener_title = opener->GetContents()->GetTitle();
      opener_key = PageIdOf(opener->GetContents()).value_or(opener_url.spec());
    } else if (std::optional<std::string> id = PageIdOf(contents);
               id && service) {
      auto page = service->model().pages.find(*id);
      if (page != service->model().pages.end()) {
        auto recorded = service->model().pages.find(page->second.opener_id);
        if (recorded != service->model().pages.end()) {
          opener_url = GURL(recorded->second.url);
          this_opener_title = base::UTF8ToUTF16(recorded->second.title);
          opener_key = recorded->first;
        }
      }
    }
    if (in.search_terms.empty()) {
      in.search_terms = SearchTermsOf(profile, opener_url);
    }
    if (in.search_terms.empty()) {
      in.search_terms = SearchTermsOf(profile, url);
    }
    if (!common_opener) {
      common_opener = opener_key;
      opener_title = this_opener_title;
    } else if (*common_opener != opener_key) {
      openers_agree = false;
    }
  }
  if (openers_agree && common_opener && !common_opener->empty()) {
    in.opener_title = opener_title;
  }
  return autorules::NameForActivity(in);
}

void MarkActivityNamePending(BrowserWindowInterface* browser,
                             const std::string& activity_id) {
  if (AutoRuleOn(browser->GetProfile(), Rule::kName)) {
    PendingNames().insert(activity_id);
  }
}

bool IsRestingActivity(BrowserWindowInterface* browser,
                       const std::string& activity_id) {
  Profile* profile = browser->GetProfile();
  WorkspaceService* service = LoadedService(profile);
  if (!service || !AutoRuleOn(profile, Rule::kResting)) {
    return false;
  }
  return autorules::RestingActivities(service->model(),
                                      WorkspaceSpaceOf(browser),
                                      OpenActivitiesAnywhere(profile), Now())
      .contains(activity_id);
}

void NoteTabUsed(BrowserWindowInterface* browser, tabs::TabInterface* tab) {
  auto it = Windows().find(browser);
  if (it != Windows().end()) {
    it->second->TabUsed(tab);
  }
}

std::optional<PlacementReason> ExplainPlacement(BrowserWindowInterface* browser,
                                          const std::string& page_id) {
  auto it = Placements().find(browser);
  if (it == Placements().end()) {
    return std::nullopt;
  }
  for (auto entry = it->second.rbegin(); entry != it->second.rend(); ++entry) {
    if (entry->page != page_id) {
      continue;
    }
    std::u16string what;
    switch (entry->rule) {
      case Rule::kGroup:
        what = u"Grouped automatically";
        break;
      case Rule::kResume:
        what = u"Brought back when you opened it again";
        break;
      case Rule::kKeep:
        what = u"Kept because you came back on three days";
        break;
      default:
        what = u"Placed automatically";
        break;
    }
    return PlacementReason{
        what + u" · " + base::TimeFormatTimeOfDay(entry->at), entry->rule};
  }
  return std::nullopt;
}

std::set<std::string> OpenActivitiesAnywhere(Profile* profile) {
  std::set<std::string> open;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* browser) {
        if (browser->GetProfile() == profile) {
          for (const std::string& id : OpenActivities(browser)) {
            open.insert(id);
          }
        }
        return true;
      });
  return open;
}

}  // namespace mori
