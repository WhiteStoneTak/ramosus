#include <iostream>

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
        "directoryBasename":"Personal","machineID":"machine-one"}}},
        "containerIDs":["pinned","P1b"]},
      "S2",{"title":"Default Work","profile":{"default":true},
        "containerIDs":["pinned","P2"]}
    ],"topAppsContainerIDs":[
      {"custom":{"_0":{"directoryBasename":"Personal","machineID":"machine-one"}}},"T1",
      {"default":true},"T2"
    ]}]}
  })"));
  CHECK(imported.found);
  CHECK_EQ(imported.profiles.size(), 2u);
  const auto& custom = imported.profiles[0];
  CHECK_EQ(custom.name, "Personal");
  CHECK(!custom.is_default);
  CHECK_EQ(custom.spaces.size(), 2u);
  CHECK_EQ(custom.spaces[0].tabs[0].url, "https://one-space-a.test/");
  CHECK_EQ(custom.spaces[1].tabs[0].url, "https://one-space-b.test/");
  CHECK_EQ(custom.favorites.size(), 1u);
  CHECK_EQ(custom.favorites[0].url, "https://one-top.test/");
  const auto& standard = imported.profiles[1];
  CHECK_EQ(standard.name, "Default");
  CHECK(standard.is_default);
  CHECK_EQ(standard.spaces.size(), 1u);
  CHECK_EQ(standard.spaces[0].tabs[0].url, "https://two-space.test/");
  CHECK_EQ(standard.favorites.size(), 1u);
  CHECK_EQ(standard.favorites[0].url, "https://two-top.test/");
}

void ArcMultiProfileImportPlan() {
  mori::importer::Imported imported;
  imported.found = true;
  for (size_t i = 0; i < 2; ++i) {
    mori::importer::ImportedProfile profile;
    profile.id = i == 0 ? "work" : "personal";
    profile.name = i == 0 ? "Work" : "Work";
    profile.favorites.push_back(
        {i == 0 ? "https://work-top.test/" : "https://personal-top.test/",
         "Top", std::nullopt});
    profile.spaces.push_back(
        {"Shared",
         {{i == 0 ? "https://work-space.test/" : "https://personal-space.test/",
           "Space", std::nullopt}}});
    imported.profiles.push_back(std::move(profile));
  }

  // Selection order is retained, repeated or invalid rows are ignored, and
  // both source and existing Ramosus names get deterministic suffixes.
  auto plans = mori::importer::PlanArcProfileImports(
      std::move(imported), {1, 0, 1, 99}, {"Arc — Work"});
  CHECK_EQ(plans.size(), 2u);
  CHECK_EQ(plans[0].source.id, "personal");
  CHECK_EQ(plans[0].destination_name, "Arc — Work 2");
  CHECK_EQ(plans[0].source.favorites[0].url, "https://personal-top.test/");
  CHECK_EQ(plans[0].source.spaces[0].tabs[0].url,
           "https://personal-space.test/");
  CHECK_EQ(plans[1].source.id, "work");
  CHECK_EQ(plans[1].destination_name, "Arc — Work 3");
  CHECK_EQ(plans[1].source.favorites[0].url, "https://work-top.test/");
  CHECK_EQ(plans[1].source.spaces[0].tabs[0].url, "https://work-space.test/");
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
  ArcMultiProfileImportPlan();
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
