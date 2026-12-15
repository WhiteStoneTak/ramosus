#include <iostream>
#include <string>
#include <vector>

#include "base/check.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/json/json_reader.h"
#include "chrome/browser/ui/views/ramosus/ramosus_folder_session.h"
#include "chrome/browser/ui/views/ramosus/ramosus_import_parser.h"

namespace {
base::Value Json(std::string_view text) {
  auto json = base::JSONReader::Read(text, base::JSON_PARSE_RFC);
  CHECK(json);
  return std::move(*json);
}

void ZenFolders() {
  const auto imported = mori::importer::ParseMozillaSession(Json(R"({
    "spaces": [{"uuid":"s1","name":"Work"},{"uuid":"s2","name":"Home"}],
    "folders": [
      {"id":"a","name":"Research","collapsed":true},
      {"id":"b","name":"Research"},
      {"id":"c","name":"Child","parentId":"a"}
    ],
    "tabs": [
      {"entries":[{"url":"https://fav.test/"}],"zenEssential":true},
      {"entries":[{"url":"https://a.test/1"}],"zenWorkspace":"s1","groupId":"a"},
      {"entries":[{"url":"https://b.test/"}],"zenWorkspace":"s1","groupId":"b"},
      {"entries":[{"url":"https://a.test/2"}],"zenWorkspace":"s1","groupId":"a"},
      {"entries":[{"url":"https://child.test/"}],"zenWorkspace":"s1","groupId":"c"},
      {"entries":[{"url":"about:blank"}],"zenIsEmpty":true,"groupId":"a"},
      {"entries":[{"url":"https://loose.test/"}],"zenWorkspace":"s1"},
      {"entries":[{"url":"https://pin.test/"}],"zenWorkspace":"s1","pinned":true},
      {"entries":[{"url":"https://home.test/"}],"zenWorkspace":"s2","groupId":"a"}
    ]
  })"));
  CHECK_EQ(imported.favorites.size(), 1u);
  CHECK(!imported.favorites[0].folder);
  CHECK_EQ(imported.spaces.size(), 2u);
  const auto& tabs = imported.spaces[0].tabs;
  CHECK_EQ(tabs.size(), 6u);
  CHECK_EQ(tabs[0].folder->id, "a");
  CHECK_EQ(tabs[1].folder->id, "a");
  CHECK_EQ(tabs[1].url, "https://a.test/2");
  CHECK(!tabs[0].folder->open);
  CHECK_EQ(tabs[2].folder->id, "c");
  CHECK_EQ(tabs[2].folder->name, "Child");
  CHECK_EQ(tabs[2].folder->ancestors.size(), 1u);
  CHECK_EQ(tabs[2].folder->ancestors[0].id, "a");
  CHECK_EQ(tabs[2].folder->ancestors[0].name, "Research");
  CHECK_EQ(tabs[3].folder->id, "b");
  CHECK_EQ(tabs[0].folder->name, tabs[3].folder->name);
  CHECK_EQ(tabs[5].url, "https://pin.test/");
  CHECK(!tabs[4].folder);
  CHECK(!tabs[5].folder);
  CHECK_EQ(imported.spaces[1].tabs[0].folder->id, "a");
}

void ZenMissingMetadataAndCycles() {
  const auto imported = mori::importer::ParseMozillaSession(Json(R"({
    "spaces":[{"uuid":"s"}],
    "groups":[{"id":"a","name":"A","parentId":"b"},
              {"id":"b","name":"B","parentId":"a"}],
    "tabs":[
      {"entries":[{"url":"https://missing.test/"}],"groupId":"missing"},
      {"entries":[{"url":"https://cycle.test/"}],"groupId":"a"}
    ]
  })"));
  CHECK_EQ(imported.spaces[0].tabs.size(), 2u);
  CHECK_EQ(imported.spaces[0].tabs[0].folder->name, "Folder");
  CHECK_EQ(imported.spaces[0].tabs[1].folder->name, "A");
  CHECK_EQ(imported.spaces[0].tabs[1].folder->ancestors[0].name, "B");
}

void ArcFolders() {
  const auto imported = mori::importer::ParseArcSidebar(Json(R"({
    "sidebar":{"containers":[{"items":[
      "P",{"id":"P","childrenIds":["F","G"]},
      "F",{"id":"F","title":"Reading","data":{"list":{}},"childrenIds":["t1","C","t2","F"]},
      "C",{"id":"C","title":"Deep","data":{"list":{}},"childrenIds":["t3"]},
      "G",{"id":"G","title":"Reading","data":{"list":{}},"childrenIds":["t4"]},
      "t1",{"id":"t1","title":"Custom","data":{"tab":{"savedURL":"https://a.test/1"}}},
      "t2",{"id":"t2","data":{"tab":{"savedURL":"https://a.test/2"}}},
      "t3",{"id":"t3","data":{"tab":{"savedURL":"https://deep.test/"}}},
      "t4",{"id":"t4","data":{"tab":{"savedURL":"https://b.test/"}}},
      "U",{"id":"U","childrenIds":["u"]},
      "u",{"id":"u","data":{"tab":{"savedURL":"https://loose.test/"}}}
    ],"spaces":["S",{"title":"Work","containerIDs":["pinned","P","unpinned","U"]}]}]}
  })"));
  CHECK(imported.found);
  CHECK_EQ(imported.profiles.size(), 1u);
  CHECK(imported.profiles[0].is_default);
  CHECK_EQ(imported.profiles[0].spaces.size(), 1u);
  const auto& tabs = imported.profiles[0].spaces[0].tabs;
  CHECK_EQ(tabs.size(), 5u);
  CHECK_EQ(tabs[0].title, "Custom");
  CHECK_EQ(tabs[0].folder->id, "F");
  CHECK_EQ(tabs[1].folder->id, "C");
  CHECK_EQ(tabs[1].folder->name, "Deep");
  CHECK_EQ(tabs[1].folder->ancestors.size(), 1u);
  CHECK_EQ(tabs[1].folder->ancestors[0].id, "F");
  CHECK_EQ(tabs[2].folder->id, "F");
  CHECK_EQ(tabs[3].folder->id, "G");
  CHECK_EQ(tabs[0].folder->name, tabs[3].folder->name);
  CHECK(!tabs[4].folder);
}

void ChromeBookmarks() {
  const auto imported = mori::importer::ParseChromeBookmarks(Json(R"json({
    "roots": {
      "bookmark_bar": {"name":"Bookmarks bar","children":[
        {"type":"url","name":"One","url":"https://one.test/","date_added":"13300000000000000"},
        {"type":"folder","name":"Reading","children":[
          {"type":"url","name":"Two","url":"https://two.test/"}
        ]},
        {"type":"folder","name":"Empty","children":[]},
        {"type":"url","name":"Unsafe","url":"javascript:alert(1)"}
      ]},
      "other": {"name":"Other bookmarks","children":[
        {"type":"url","name":"Three","url":"https://three.test/"}
      ]}
    }
  })json"));
  CHECK(imported.found);
  CHECK_EQ(imported.entries.size(), 4u);
  CHECK(imported.entries[0].in_toolbar);
  CHECK_EQ(imported.entries[0].path.size(), 1u);
  CHECK_EQ(imported.entries[0].path[0], "Bookmarks bar");
  CHECK_EQ(imported.entries[0].creation_time_us, 13300000000000000);
  CHECK_EQ(imported.entries[1].path.size(), 2u);
  CHECK_EQ(imported.entries[1].path[0], "Bookmarks bar");
  CHECK_EQ(imported.entries[1].path[1], "Reading");
  CHECK(imported.entries[2].is_folder);
  CHECK_EQ(imported.entries[2].path.size(), 1u);
  CHECK_EQ(imported.entries[2].title, "Empty");
  CHECK(!imported.entries[3].in_toolbar);
  CHECK_EQ(imported.entries[3].url, "https://three.test/");
  CHECK(!mori::importer::ParseChromeBookmarks(Json(R"({"roots":null})")).found);
}

void ArcProfilesAndTopTabs() {
  const auto imported = mori::importer::ParseArcSidebar(Json(R"({
    "sidebar":{"containers":[{"items":[
      "P1",{"id":"P1","childrenIds":["t1"]},
      "P1b",{"id":"P1b","childrenIds":["t1b"]},
      "P2",{"id":"P2","childrenIds":["t2"]},
      "T1",{"id":"T1","childrenIds":["f1"]},
      "T2",{"id":"T2","childrenIds":["f2"]},
      "t1",{"id":"t1","data":{"tab":{"savedURL":"https://one-space-a.test/"}}},
      "t1b",{"id":"t1b","data":{"tab":{"savedURL":"https://one-space-b.test/"}}},
      "t2",{"id":"t2","data":{"tab":{"savedURL":"https://two-space.test/"}}},
      "f1",{"id":"f1","data":{"tab":{"savedURL":"https://one-top.test/"}}},
      "f2",{"id":"f2","data":{"tab":{"savedURL":"https://two-top.test/"}}}
    ],"spaces":[
      "S1",{"title":"Work","profile":{"custom":{"_0":{
        "directoryBasename":"Personal","machineID":"machine-one"}}},
        "containerIDs":["pinned","P1"]},
      "S1b",{"title":"Second","profile":{"custom":{"_0":{
        "directoryBasename":"Personal","machineID":"machine-two"}}},
        "containerIDs":["pinned","P1b"]},
      "S2",{"title":"Default Work","profile":{"default":true},
        "containerIDs":["pinned","P2"]}
    ],"topAppsContainerIDs":[
      {"custom":{"_0":{"directoryBasename":"Personal","machineID":"machine-one"}}},"T1",
      {"default":true},"T2"
    ]}]}
  })"));
  CHECK(imported.found);
  // A Space synced from another Mac (machine-two) is still the same Arc
  // profile: one profile per folder (owner report: one Arc profile became
  // several). Arc's main profile comes first.
  CHECK_EQ(imported.profiles.size(), 2u);
  const auto& standard = imported.profiles[0];
  CHECK_EQ(standard.name, "Default");
  CHECK(standard.is_default);
  CHECK_EQ(standard.spaces.size(), 1u);
  CHECK_EQ(standard.spaces[0].tabs[0].url, "https://two-space.test/");
  CHECK_EQ(standard.favorites.size(), 1u);
  CHECK_EQ(standard.favorites[0].url, "https://two-top.test/");
  const auto& custom = imported.profiles[1];
  CHECK_EQ(custom.name, "Personal");
  CHECK_EQ(custom.id, "dir:Personal");
  CHECK(!custom.is_default);
  CHECK_EQ(custom.spaces.size(), 2u);
  CHECK_EQ(custom.spaces[0].tabs[0].url, "https://one-space-a.test/");
  CHECK_EQ(custom.spaces[1].tabs[0].url, "https://one-space-b.test/");
  CHECK_EQ(custom.favorites.size(), 1u);
  CHECK_EQ(custom.favorites[0].url, "https://one-top.test/");
}

void ArcNamesOrderIconsAndContainers() {
  // Arc's own names for its profiles, from its Local State.
  const auto names = mori::importer::ParseArcProfileNames(Json(R"({
    "profile":{"info_cache":{
      "Default":{"name":"Personal"},
      "Profile 1":{"name":"Work"},
      "Profile 2":{"name":"  "}}}})"));
  CHECK_EQ(names.size(), 2u);
  CHECK_EQ(names.at("Profile 1"), "Work");
  CHECK(mori::importer::ParseArcProfileNames(Json("[]")).empty());

  const auto imported = mori::importer::ParseArcSidebar(Json(R"({
    "firebaseSyncState":{"syncData":{"orderedSpaceIDs":{"value":["S3","S1"]}}},
    "sidebar":{"containers":[
      {"littleBrowser":{}},{"items":[
        "L",{"id":"L","childrenIds":["lt"]},
        "lt",{"id":"lt","data":{"tab":{"savedURL":"https://little.test/"}}}
      ]},
      {"global":{}},{"items":[
        "A",{"id":"A","childrenIds":["a1"]},
        "B",{"id":"B","childrenIds":["b1"]},
        "C",{"id":"C","childrenIds":["c1"]},
        "a1",{"id":"a1","data":{"tab":{"savedURL":"https://a.test/"}}},
        "b1",{"id":"b1","data":{"tab":{"savedURL":"https://b.test/"}}},
        "c1",{"id":"c1","data":{"tab":{"savedURL":"https://c.test/"}}}
      ],"spaces":[
        "S1",{"id":"S1","title":"One","profile":{"default":{}},
          "containerIDs":["pinned","A"],
          "customInfo":{"iconType":{"emoji_v2":"🏡","emoji":127969},
            "windowTheme":{"background":{"single":{"_0":{"style":{"color":{"_0":{
              "blendedSingleColor":{"_0":{"color":{
                "red":1.2,"green":0.5,"blue":0,"alpha":1}}}}}}}}}}}},
        "S2",{"id":"S2","title":"Two","profile":{"custom":{"_0":{
          "directoryBasename":"Profile 1","machineID":"m"}}},
          "containerIDs":["pinned","B"],
          "customInfo":{"iconType":{"icon":"planet"},
            "windowTheme":{"background":{"single":{"_0":{"style":{"color":{"_0":{
              "blendedGradient":{"_0":{"baseColors":[
                {"red":0,"green":0,"blue":1},{"red":0,"green":1,"blue":0},
                {"red":1,"green":1,"blue":1}]}}}}}}}}}}},
        "S3",{"id":"S3","title":"Three","profile":{"default":true},
          "containerIDs":["pinned","C"],
          "customInfo":{"iconType":{"emoji":128512}}}
      ]}
    ]}
  })"), names);
  CHECK(imported.found);
  CHECK_EQ(imported.profiles.size(), 2u);
  // The main window's payload (after {"global":{}}), not Little Arc's.
  const auto& main = imported.profiles[0];
  CHECK(main.is_default);
  CHECK_EQ(main.name, "Personal");
  // Arc's order: S3 before S1.
  CHECK_EQ(main.spaces.size(), 2u);
  CHECK_EQ(main.spaces[0].name, "Three");
  CHECK_EQ(main.spaces[1].name, "One");
  CHECK_EQ(main.spaces[1].icon, "🏡");             // emoji_v2 wins.
  CHECK_EQ(main.spaces[0].icon, "\xF0\x9F\x98\x80");  // U+1F600 from a number.
  CHECK_EQ(main.spaces[1].colors.size(), 1u);
  CHECK_EQ(main.spaces[1].colors[0], 0xFF8000u);    // Clamped extended sRGB.
  const auto& work = imported.profiles[1];
  CHECK_EQ(work.name, "Work");
  CHECK_EQ(work.spaces[0].icon, "globe");            // Arc's "planet".
  CHECK_EQ(work.spaces[0].colors.size(), 2u);        // First two stops.
  CHECK_EQ(work.spaces[0].colors[0], 0x0000FFu);
  CHECK_EQ(work.spaces[0].colors[1], 0x00FF00u);
  CHECK(mori::importer::ArcIconToLucide("nonexistent").empty());
  CHECK(mori::importer::Utf8FromCodePoint(0xD800).empty());
}

void ArcProfileWithoutSpacesIsSkipped() {
  // "Profile 9" only appears in the favorites list: Arc does not show it, and
  // importing it made a profile holding only an empty Home (owner report).
  const auto imported = mori::importer::ParseArcSidebar(Json(R"({
    "sidebar":{"containers":[{"global":{}},{"items":[
      "C",{"id":"C","childrenIds":["t"]},
      "T9",{"id":"T9","childrenIds":["f9"]},
      "t",{"id":"t","data":{"tab":{"savedURL":"https://kept.test/"}}},
      "f9",{"id":"f9","data":{"tab":{"savedURL":"https://orphan.test/"}}}
    ],"spaces":[
      "S",{"id":"S","title":"Main","profile":{"default":true},
        "containerIDs":["pinned","C"]}
    ],"topAppsContainerIDs":[
      {"custom":{"_0":{"directoryBasename":"Profile 9","machineID":"m"}}},"T9"
    ]}]}
  })"));
  CHECK(imported.found);
  CHECK_EQ(imported.profiles.size(), 1u);
  CHECK(imported.profiles[0].is_default);
}

void ChromeProfilesIntoOne() {
  using mori::importer::ImportedBookmarks;
  auto profile = [](std::string name, std::string url) {
    ImportedBookmarks out;
    out.found = true;
    out.profile_name = std::move(name);
    out.entries.push_back({false, true, "Bar", url, {}, 0});
    out.entries.push_back({false, false, "Deep", url + "deep", {"Folder"}, 0});
    return out;
  };
  const std::vector<ImportedBookmarks> profiles = {
      profile("Personal", "https://p.test/"), profile("Work", "https://w.test/")};
  // One: as it is.
  const ImportedBookmarks one = mori::importer::MergeChromeProfiles(profiles, {1});
  CHECK(one.found);
  CHECK_EQ(one.entries.size(), 2u);
  CHECK(one.entries[0].in_toolbar);
  CHECK(one.entries[1].path == std::vector<std::string>{"Folder"});
  // Two: the first keeps its bar, the second goes into a folder of its name.
  const ImportedBookmarks both =
      mori::importer::MergeChromeProfiles(profiles, {0, 1, 1, 7});
  CHECK_EQ(both.entries.size(), 4u);
  CHECK(both.entries[0].in_toolbar);
  CHECK(both.entries[0].path.empty());
  CHECK(!both.entries[2].in_toolbar);
  CHECK(both.entries[2].path == std::vector<std::string>{"Work"});
  CHECK((both.entries[3].path == std::vector<std::string>{"Work", "Folder"}));
  // Nothing chosen: nothing found.
  CHECK(!mori::importer::MergeChromeProfiles(profiles, {}).found);
}

void ArcImportIntoOneProfile() {
  using mori::importer::ArcDestination;
  mori::importer::Imported imported;
  imported.found = true;
  auto add = [&](std::string id, std::string name, bool is_default,
                 std::vector<std::string> spaces) {
    mori::importer::ImportedProfile profile;
    profile.id = std::move(id);
    profile.name = std::move(name);
    profile.is_default = is_default;
    for (const std::string& space : spaces) {
      profile.spaces.push_back({space, {}});
    }
    imported.profiles.push_back(std::move(profile));
  };
  add("default", "Personal", true, {"Home", "Reading"});
  add("dir:Profile 1", "Work", false, {"Home", "Projects"});
  add("dir:Profile 2", "", false, {"Reading", "Clients"});
  const mori::importer::ExistingProfile current = {"Default", "Your Ramosus"};
  // Every profile into this window's profile, in the order chosen; a name
  // another chosen profile also uses gets its Arc profile's name, Arc's
  // Default keeps the plain one; a duplicate or unknown index is dropped.
  const std::vector<mori::importer::ArcProfileImport> plan =
      mori::importer::PlanArcImportIntoOneProfile(imported, {2, 0, 1, 1, 9},
                                                  current);
  CHECK_EQ(plan.size(), 3u);
  for (const auto& entry : plan) {
    CHECK(entry.destination == ArcDestination::kCurrent);
    CHECK_EQ(entry.destination_dir, "Default");
  }
  CHECK_EQ(plan[0].source.id, "dir:Profile 2");
  CHECK_EQ(plan[0].source.spaces[0].name, "Reading (Arc)");
  CHECK_EQ(plan[0].source.spaces[1].name, "Clients");
  CHECK_EQ(plan[1].source.spaces[0].name, "Home");
  CHECK_EQ(plan[1].source.spaces[1].name, "Reading");
  CHECK_EQ(plan[2].source.spaces[0].name, "Home (Work)");
  CHECK_EQ(plan[2].source.spaces[1].name, "Projects");
  // Names depend on what is chosen, not on the order: Work alone keeps "Home".
  const auto alone =
      mori::importer::PlanArcImportIntoOneProfile(imported, {1}, current);
  CHECK_EQ(alone.size(), 1u);
  CHECK_EQ(alone[0].source.spaces[0].name, "Home");
}

void ArcMultiProfileImportPlan() {
  using mori::importer::ArcDestination;
  auto profiles = [] {
    mori::importer::Imported imported;
    imported.found = true;
    const char* ids[] = {"default", "dir:Profile 1", "dir:Profile 2",
                         "dir:Profile 3"};
    const char* names[] = {"Personal", "Work", "Client", "Work"};
    for (size_t i = 0; i < 4; ++i) {
      mori::importer::ImportedProfile profile;
      profile.id = ids[i];
      profile.name = names[i];
      profile.is_default = i == 0;
      profile.favorites.push_back(
          {"https://top-" + std::to_string(i) + ".test/", "Top", std::nullopt});
      profile.spaces.push_back(
          {"Space", {{"https://space-" + std::to_string(i) + ".test/", "S",
                      std::nullopt}}});
      imported.profiles.push_back(std::move(profile));
    }
    return imported;
  };
  const std::vector<mori::importer::ExistingProfile> existing = {
      {"Default", "Your Ramosus"},
      {"Profile 4", "Arc — Client"},  // Made by an earlier version.
      {"Profile 7", "Renamed by the user"},
  };
  const mori::importer::ExistingProfile current = {"Default", "Your Ramosus"};
  // Arc's Default goes into this window's profile; a remembered target is
  // reused even after a rename; an old "Arc — <name>" profile is reused; the
  // rest are new, two "Work"s getting distinct names. Selection order is
  // kept; repeats and invalid rows are ignored.
  auto plans = mori::importer::PlanArcProfileImports(
      profiles(), {0, 1, 2, 3, 1, 99}, existing, current,
      {{"dir:Profile 1", "Profile 7"}, {"dir:Gone", "Profile 99"}});
  CHECK_EQ(plans.size(), 4u);
  CHECK(plans[0].destination == ArcDestination::kCurrent);
  CHECK_EQ(plans[0].destination_dir, "Default");
  CHECK_EQ(plans[0].source.favorites[0].url, "https://top-0.test/");
  CHECK(plans[1].destination == ArcDestination::kExisting);
  CHECK_EQ(plans[1].destination_dir, "Profile 7");
  CHECK_EQ(plans[1].destination_name, "Renamed by the user");
  CHECK(plans[2].destination == ArcDestination::kExisting);
  CHECK_EQ(plans[2].destination_dir, "Profile 4");
  CHECK(plans[3].destination == ArcDestination::kNew);
  CHECK_EQ(plans[3].destination_name, "Work");
  CHECK_EQ(plans[3].source.spaces[0].tabs[0].url, "https://space-3.test/");

  // Importing the same Arc again with nothing remembered and no earlier
  // profiles: Default still goes to this profile, a same-named profile is
  // reused instead of making "Work 2" (owner report: re-imports doubled).
  plans = mori::importer::PlanArcProfileImports(
      profiles(), {1, 3}, {{"Default", "Me"}, {"Profile 5", "Work"}},
      {"Default", "Me"});
  CHECK_EQ(plans.size(), 2u);
  CHECK(plans[0].destination == ArcDestination::kExisting);
  CHECK_EQ(plans[0].destination_dir, "Profile 5");
  // The second "Work" cannot share it: a new profile, named apart.
  CHECK(plans[1].destination == ArcDestination::kNew);
  CHECK_EQ(plans[1].destination_name, "Work 2");

  // No current profile (e.g. a Guest window): Default becomes a new profile.
  plans = mori::importer::PlanArcProfileImports(profiles(), {0});
  CHECK(plans[0].destination == ArcDestination::kNew);
  CHECK_EQ(plans[0].destination_name, "Personal");
  CHECK(mori::importer::PlanArcProfileImports({}, {}).empty());
}

void EmptyFolders() {
  auto zen = mori::importer::ParseMozillaSession(Json(R"({
    "spaces":[{"uuid":"s1"},{"uuid":"s2"}],
    "folders":[{"id":"empty","name":"Empty","workspaceId":"s2"}],
    "tabs":[]
  })"));
  CHECK(zen.spaces[0].tabs.empty());
  CHECK_EQ(zen.spaces[1].tabs.size(), 1u);
  CHECK_EQ(zen.spaces[1].tabs[0].folder->name, "Empty");
  CHECK_EQ(zen.spaces[1].tabs[0].url, "chrome://newtab/");
  auto arc = mori::importer::ParseArcSidebar(Json(R"({
    "sidebar":{"containers":[{"items":[
      {"id":"p","childrenIds":["f"]},
      {"id":"f","title":"Empty","data":{"list":{}},"childrenIds":[]}
    ],"spaces":[{"containerIDs":["pinned","p"]}]}]}
  })"));
  CHECK_EQ(arc.profiles.size(), 1u);
  CHECK_EQ(arc.profiles[0].spaces[0].tabs.size(), 1u);
  CHECK_EQ(arc.profiles[0].spaces[0].tabs[0].folder->name, "Empty");
  CHECK_EQ(arc.profiles[0].spaces[0].tabs[0].url, "chrome://newtab/");
}

void NestedTreeLayout() {
  // A loose tab that used to precede folders moves below the Add Tab divider.
  const auto rows = mori::FolderTreeRows({{},
                                          {"root"},
                                          {"root", "child", "grandchild"},
                                          {"root", "sibling"},
                                          {"other"},
                                          {}});
  CHECK_EQ(rows.size(), 11u);
  CHECK_EQ(rows[0].folder, "root");
  CHECK_EQ(rows[0].depth, 0u);
  CHECK_EQ(rows[1].tab.value(), 1u);
  CHECK_EQ(rows[1].depth, 1u);
  CHECK_EQ(rows[2].folder, "child");
  CHECK_EQ(rows[2].depth, 1u);
  CHECK_EQ(rows[3].folder, "grandchild");
  CHECK_EQ(rows[4].tab.value(), 2u);
  CHECK_EQ(rows[4].depth, 3u);
  CHECK_EQ(rows[5].folder, "sibling");
  CHECK_EQ(rows[7].folder, "other");
  CHECK_EQ(rows[9].tab.value(), 0u);
  CHECK_EQ(rows[9].depth, 0u);
  CHECK_EQ(rows[10].tab.value(), 5u);
  const std::vector<std::string> path{"root", "child", "grandchild"};
  auto all_open = [](const std::string&) { return true; };
  auto root_closed = [](const std::string& id) { return id != "root"; };
  auto leaf_closed = [](const std::string& id) { return id != "grandchild"; };
  CHECK(mori::FolderPathVisible(path, true, all_open));
  CHECK(!mori::FolderPathVisible(path, false, root_closed));
  CHECK(!mori::FolderPathVisible(path, true, root_closed));
  CHECK(mori::FolderPathVisible(path, false, leaf_closed));
  CHECK(!mori::FolderPathVisible(path, true, leaf_closed));
  CHECK(!mori::FolderCanContain(path, "root"));
  CHECK(!mori::FolderCanContain(path, "grandchild"));
  CHECK(mori::FolderCanContain(path, "sibling"));
  CHECK(mori::FolderCanContain({}, "root"));
  CHECK(mori::FolderTreeRows({}).empty());
  // Malformed paths terminate and retain the tab exactly once.
  const auto cycle = mori::FolderTreeRows({{"a", "b", "a"}});
  CHECK_EQ(cycle.size(), 3u);
  CHECK_EQ(cycle.back().tab.value(), 0u);
}

void ParentWithoutDirectTabs() {
  const auto imported = mori::importer::ParseMozillaSession(Json(R"({
    "spaces":[{"uuid":"s"}],
    "folders":[{"id":"p","name":"Parent"},
               {"id":"c","name":"Child","parentId":"p"}],
    "tabs":[{"groupId":"c","entries":[{"url":"https://child.test/"}]}]
  })"));
  CHECK_EQ(imported.spaces[0].tabs.size(), 1u);
  const auto& folder = *imported.spaces[0].tabs[0].folder;
  CHECK_EQ(folder.name, "Child");
  CHECK_EQ(folder.ancestors[0].id, "p");
  CHECK_EQ(folder.ancestors[0].name, "Parent");
}

void FolderSessionRoundTrip() {
  const std::vector<mori::FolderSessionNode> original = {
      {"root", "仕事", "briefcase", false},
      {"child", "Research", "book", true},
      {"leaf", "Notes", "", false}};
  const auto restored =
      mori::DecodeFolderSession(mori::EncodeFolderSession(original));
  CHECK_EQ(restored.size(), 3u);
  for (size_t i = 0; i < original.size(); ++i) {
    CHECK_EQ(restored[i].id, original[i].id);
    CHECK_EQ(restored[i].name, original[i].name);
    CHECK_EQ(restored[i].icon, original[i].icon);
    CHECK_EQ(restored[i].open, original[i].open);
  }
  // Existing single-level folders still load without ancestor metadata.
  const auto legacy = mori::DecodeFolderSession(
      R"({"id":"old","name":"Reading","open":false})");
  CHECK_EQ(legacy.size(), 1u);
  CHECK_EQ(legacy[0].name, "Reading");
  CHECK(!legacy[0].open);
  CHECK(mori::DecodeFolderSession("invalid").empty());
  CHECK(mori::DecodeFolderSession(R"({"name":"missing id"})").empty());
  const auto cycle = mori::DecodeFolderSession(R"({"id":"leaf","ancestors":[
    {"id":"root","name":"Root"},{"id":"root"},{"id":"leaf"}]})");
  CHECK_EQ(cycle.size(), 2u);
  CHECK_EQ(cycle[0].id, "root");
  CHECK_EQ(cycle[1].id, "leaf");
}

void InvalidAndFirefox() {
  CHECK(!mori::importer::ParseArcSidebar(
             Json(R"({"sidebar":{"containers":[{"items":true}]}})"))
             .found);
  CHECK(mori::importer::ParseArcSidebar(Json("null")).spaces.empty());
  CHECK(mori::importer::ParseMozillaSession(Json("null")).spaces.empty());
  const auto imported =
      mori::importer::ParseMozillaSession(Json(R"({"windows":[{"tabs":[
    {"pinned":true,"entries":[{"url":"https://pin.test/"}]},
    {"hidden":true,"entries":[{"url":"https://hidden.test/"}]},
    {"entries":[{"url":"https://open.test/"}]}
  ]}]})"));
  CHECK_EQ(imported.spaces[0].tabs.size(), 2u);
  CHECK_EQ(imported.spaces[0].tabs[0].url, "https://pin.test/");
  CHECK(!imported.spaces[0].tabs[1].folder);
}
}  // namespace

int main() {
  ZenFolders();
  ZenMissingMetadataAndCycles();
  ArcFolders();
  ChromeBookmarks();
  ArcProfilesAndTopTabs();
  ArcNamesOrderIconsAndContainers();
  ArcProfileWithoutSpacesIsSkipped();
  ArcMultiProfileImportPlan();
  ArcImportIntoOneProfile();
  ChromeProfilesIntoOne();
  EmptyFolders();
  NestedTreeLayout();
  ParentWithoutDirectTabs();
  FolderSessionRoundTrip();
  InvalidAndFirefox();
  // Developer aid: RAMOSUS_ARC_FILE=<StorableSidebar.json> prints only counts
  // (never titles or addresses) for a real Arc file.
  if (const char* path = getenv("RAMOSUS_ARC_FILE")) {
    std::string text;
    CHECK(base::ReadFileToString(base::FilePath(path), &text));
    const auto json = base::JSONReader::Read(text, base::JSON_PARSE_RFC);
    CHECK(json) << "not JSON";
    const auto imported = mori::importer::ParseArcSidebar(*json);
    size_t tabs = 0;
    size_t spaces = 0;
    size_t favorites = 0;
    for (const auto& profile : imported.profiles) {
      spaces += profile.spaces.size();
      favorites += profile.favorites.size();
      for (const auto& space : profile.spaces) {
        tabs += space.tabs.size();
      }
    }
    std::cout << "real Arc file: found=" << imported.found
              << " profiles=" << imported.profiles.size()
              << " spaces=" << spaces << " tabs=" << tabs
              << " favorites=" << favorites << "\n";
  }
  std::cout << "Mori import regressions passed\n";
}
