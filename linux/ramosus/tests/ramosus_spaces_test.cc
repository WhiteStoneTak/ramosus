#include "chrome/browser/ui/views/ramosus/ramosus_spaces_core.h"

#include <iostream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#include "base/check.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"

namespace {
using namespace mori::spaces;

Store ThreeSpaces() {
  Store store = DefaultStore("home");
  CHECK(Create(store, "work", "Work"));
  CHECK(Create(store, "play", "Play"));
  return store;
}

void NamesAreCleaned() {
  CHECK_EQ(CleanName("  Work\t\n"), "Work");
  CHECK_EQ(CleanName("a\x01\x7f" "b"), "ab");
  CHECK_EQ(CleanName("   "), "");
  CHECK_EQ(CleanName(std::string(100, 'x')).size(), kMaxNameLength);
  // Truncation never cuts a multi-byte character: 41 x U+3042 (3 bytes each).
  std::string japanese;
  for (int i = 0; i < 41; ++i) {
    japanese += "\xE3\x81\x82";
  }
  CHECK_EQ(CleanName(japanese).size(), kMaxNameLength * 3);
}

void CreateRenameAndDuplicateNames() {
  Store store = DefaultStore("home");
  CHECK_EQ(*Create(store, "a", ""), "a");  // Empty name: "Space N".
  CHECK_EQ(Find(store, "a")->name, "Space 2");
  CHECK(!Create(store, "a", "Dup id"));  // Duplicate id refused.
  CHECK(Create(store, "b", "Home"));     // Duplicate name allowed.
  CHECK_EQ(store.spaces.size(), 3u);
  CHECK(Rename(store, "b", "  Garden "));
  CHECK_EQ(Find(store, "b")->name, "Garden");
  CHECK(!Rename(store, "b", "   "));
  CHECK_EQ(Find(store, "b")->name, "Garden");
  CHECK(!Rename(store, "nope", "x"));
}

void LimitIsEnforced() {
  Store store = DefaultStore("0");
  for (size_t i = 1; i < kMaxSpaces; ++i) {
    CHECK(Create(store, std::to_string(i), "s"));
  }
  CHECK(!Create(store, "extra", "s"));
}

void RemoveRules() {
  Store store = ThreeSpaces();
  store.active = "work";
  Find(store, "work")->tabs = {{"https://w.test/", "W", "", ""}};
  std::string next;
  auto removed = Remove(store, "work", &next);
  CHECK(removed);
  CHECK_EQ(removed->tabs.size(), 1u);
  CHECK_EQ(next, "home");  // Neighbour before it.
  CHECK_EQ(store.active, "home");
  // Undo puts it back at its place with its tabs.
  CHECK(Restore(store, std::move(*removed), 1));
  CHECK_EQ(store.spaces[1].id, "work");
  CHECK_EQ(store.spaces[1].tabs.size(), 1u);
  CHECK(!Restore(store, Space{"work", "again", "", {}, -1}, 0));  // Id taken.

  // Removing the first active Space activates the next one.
  store.active = "home";
  std::string after;
  CHECK(Remove(store, "home", &after));
  CHECK_EQ(after, "work");
  // Removing an inactive Space leaves the active one alone and says nothing.
  std::string untouched = "keep";
  CHECK(Remove(store, "play", &untouched));
  CHECK_EQ(untouched, "keep");
  CHECK_EQ(store.active, "work");
  // The last Space can never be removed.
  CHECK_EQ(store.spaces.size(), 1u);
  CHECK(!Remove(store, "work"));
  CHECK(!Remove(store, "unknown"));
}

void NeighbourWraps() {
  Store store = ThreeSpaces();
  store.active = "home";
  CHECK_EQ(*Neighbour(store, 1), "work");
  CHECK_EQ(*Neighbour(store, -1), "play");
  store.active = "play";
  CHECK_EQ(*Neighbour(store, 1), "home");
  CHECK(!Neighbour(DefaultStore("only"), 1));
}

void RoundTripKeepsEverything() {
  Store store = ThreeSpaces();
  Space* work = Find(store, "work");
  work->icon = "briefcase";
  work->tabs = {
      {"https://a.test/", "A", R"({"id":"f1","name":"Docs"})", "My A"},
      {"https://b.test/", "B", "", ""},
  };
  work->selected = 1;
  store.active = "work";
  const std::string text = *base::WriteJson(ToValue(store));
  auto parsed = FromValue(*base::JSONReader::Read(text, base::JSON_PARSE_RFC));
  CHECK(parsed);
  CHECK(*parsed == store);
}

void DamagedFilesAreRepaired() {
  auto read = [](std::string_view text) {
    return FromValue(*base::JSONReader::Read(text, base::JSON_PARSE_RFC));
  };
  CHECK(!read("[]"));
  CHECK(!read(R"({"version":99,"spaces":[{"id":"a","name":"A"}]})"));
  CHECK(!read(R"({"version":1,"spaces":[]})"));
  CHECK(!read(R"({"version":1,"spaces":[{"name":"no id"}]})"));
  auto store = read(R"({"version":1,"active":"ghost","spaces":[
    {"id":"a","name":"  ","tabs":[
      {"url":"https://ok.test/","title":"ok"},
      {"url":"not a url"}, {"title":"no url"}, 7],"selected":5},
    {"id":"a","name":"duplicate id"},
    {"id":"b","name":"B","selected":0}]})");
  CHECK(store);
  CHECK_EQ(store->spaces.size(), 2u);              // Duplicate id dropped.
  CHECK_EQ(store->spaces[0].name, "Space 1");      // Blank name repaired.
  CHECK_EQ(store->spaces[0].tabs.size(), 1u);      // Bad tabs dropped.
  CHECK_EQ(store->spaces[0].selected, -1);         // Out of range.
  CHECK_EQ(store->spaces[1].selected, -1);         // No tabs to select.
  CHECK_EQ(store->active, "a");                    // Unknown active.
}
void IconsAndLights() {
  // The offered icons are distinct; Home starts as a house in the window's
  // own light.
  const std::set<std::string_view> offered(std::begin(kSpaceIcons),
                                           std::end(kSpaceIcons));
  CHECK_EQ(offered.size(), std::size(kSpaceIcons));
  Store store = DefaultStore("home");
  CHECK_EQ(Find(store, "home")->icon, "house");
  CHECK_EQ(Find(store, "home")->light, -1);
  // Each new Space takes an icon and a light no other Space has, so a fresh
  // Space is distinct at a glance (Violet, the default film, comes last).
  std::set<std::string> icons = {"house"};
  std::set<int> lights;
  for (int i = 0; i < kLightCount - 1; ++i) {
    const std::string id = "s" + std::to_string(i);
    CHECK(Create(store, id, "S"));
    const Space* space = Find(store, id);
    CHECK(offered.contains(space->icon));
    CHECK(icons.insert(space->icon).second);
    CHECK_GE(space->light, 1);
    CHECK_LT(space->light, kLightCount);
    CHECK(lights.insert(space->light).second);
  }
  // Lights survive the file; a light out of range is dropped when read.
  const std::string text = *base::WriteJson(ToValue(store));
  auto parsed = FromValue(*base::JSONReader::Read(text, base::JSON_PARSE_RFC));
  CHECK(parsed);
  CHECK(*parsed == store);
  auto read = FromValue(*base::JSONReader::Read(
      R"({"version":1,"spaces":[{"id":"a","name":"A","light":8},
          {"id":"b","name":"B","light":-3},{"id":"c","name":"C","light":2}]})",
      base::JSON_PARSE_RFC));
  CHECK(read);
  CHECK_EQ(read->spaces[0].light, -1);
  CHECK_EQ(read->spaces[1].light, -1);
  CHECK_EQ(read->spaces[2].light, 2);
}
void OneSpacePerWindow() {
  Store store = ThreeSpaces();
  store.active = store.spaces[1].id;
  const std::string first = store.spaces[0].id;
  const std::string second = store.spaces[1].id;
  const std::string third = store.spaces[2].id;
  // First window: the last shown Space, tabs as they are.
  CHECK(ChooseWindowSpace(store, {}, "", true) ==
        (WindowSpaceChoice{second, false}));
  // Remembered by session restore and free: that one.
  CHECK(ChooseWindowSpace(store, {second}, third, false) ==
        (WindowSpaceChoice{third, false}));
  // Remembered but shown elsewhere: as if new.
  CHECK(ChooseWindowSpace(store, {third}, third, true) ==
        (WindowSpaceChoice{first, true}));
  // Cmd+N: the first free Space, with its tabs.
  CHECK(ChooseWindowSpace(store, {first}, "", true) ==
        (WindowSpaceChoice{second, true}));
  // A torn-off tab: a new Space, nobody's saved tabs replaced.
  CHECK(ChooseWindowSpace(store, {first}, "", false) == WindowSpaceChoice());
  // All shown: a new Space.
  CHECK(ChooseWindowSpace(store, {first, second, third}, "", true) ==
        WindowSpaceChoice());
  CHECK(FirstUnshown(store, {first}, second) == third);
  CHECK(!FirstUnshown(store, {first, second, third}));
  // Neighbours of any Space, not only the last shown one.
  CHECK(NeighbourOf(store, third, 1) == first);
  CHECK(NeighbourOf(store, first, -1) == third);
  CHECK(Neighbour(store, 1) == NeighbourOf(store, second, 1));
}
}  // namespace

std::vector<std::string> Ids(const Store& store) {
  std::vector<std::string> ids;
  for (const Space& space : store.spaces) {
    ids.push_back(space.id);
  }
  return ids;
}

void MoveAndOrder() {
  Store store = DefaultStore("home");
  Create(store, "a", "A");
  Create(store, "b", "B");
  Create(store, "c", "C");  // home a b c
  CHECK(Move(store, "c", "home"));
  CHECK(Ids(store) == (std::vector<std::string>{"c", "home", "a", "b"}));
  CHECK(Move(store, "c", ""));  // To the end.
  CHECK(Ids(store) == (std::vector<std::string>{"home", "a", "b", "c"}));
  CHECK(!Move(store, "a", "b"));  // Already just before b.
  CHECK(!Move(store, "b", "b"));
  CHECK(!Move(store, "nope", "a"));
  CHECK(Move(store, "a", "nope"));  // Unknown target: the end.
  CHECK(Ids(store) == (std::vector<std::string>{"home", "b", "c", "a"}));
  // An import's Spaces first, in the source's order; Home after them.
  OrderFirst(store, {"c", "a", "gone"});
  CHECK(Ids(store) == (std::vector<std::string>{"c", "a", "home", "b"}));
}

// PROFILES_SPEC 4: Developer Mode per Space.
void DeveloperMode() {
  Store store = ThreeSpaces();
  CHECK(!IsDeveloper(store, "work"));
  CHECK(SetDeveloper(store, "work", true));
  CHECK(!SetDeveloper(store, "work", true));   // Nothing changes.
  CHECK(!SetDeveloper(store, "ghost", true));  // Unknown Space.
  CHECK(IsDeveloper(store, "work"));
  CHECK(!IsDeveloper(store, "home"));
  CHECK(!IsDeveloper(store, "ghost"));

  // Written only for the developer Space, and read back.
  const base::DictValue value = ToValue(store);
  const base::ListValue* spaces = value.FindList("spaces");
  CHECK(spaces);
  int written = 0;
  for (const base::Value& item : *spaces) {
    if (item.GetDict().contains("developer")) {
      ++written;
      CHECK_EQ(*item.GetDict().FindString("id"), "work");
      CHECK(*item.GetDict().FindBool("developer"));
    }
  }
  CHECK_EQ(written, 1);
  const std::string text = *base::WriteJson(value);
  auto parsed = FromValue(*base::JSONReader::Read(text, base::JSON_PARSE_RFC));
  CHECK(parsed);
  CHECK(*parsed == store);
  CHECK(IsDeveloper(*parsed, "work"));

  // Files from before Developer Mode stay readable (off), and only a real
  // true turns it on.
  auto old_file = FromValue(*base::JSONReader::Read(
      R"({"version":1,"active":"a","spaces":[{"id":"a","name":"A"},
        {"id":"b","name":"B","developer":"yes"},
        {"id":"c","name":"C","developer":1},
        {"id":"d","name":"D","developer":false},
        {"id":"e","name":"E","developer":true}]})",
      base::JSON_PARSE_RFC));
  CHECK(old_file);
  CHECK_EQ(old_file->spaces.size(), 5u);
  CHECK(!IsDeveloper(*old_file, "a"));
  CHECK(!IsDeveloper(*old_file, "b"));
  CHECK(!IsDeveloper(*old_file, "c"));
  CHECK(!IsDeveloper(*old_file, "d"));
  CHECK(IsDeveloper(*old_file, "e"));

  // Turning it off removes the key again.
  CHECK(SetDeveloper(store, "work", false));
  const base::DictValue off = ToValue(store);
  for (const base::Value& item : *off.FindList("spaces")) {
    CHECK(!item.GetDict().contains("developer"));
  }
  // A new Space starts off.
  CHECK(Create(store, "new", "New"));
  CHECK(!IsDeveloper(store, "new"));
}

void CopyFromAnotherProfile() {
  Store here = DefaultStore("home");  // "Home"
  CHECK(Create(here, "read", "Reading"));
  Store there = DefaultStore("t-home");
  CHECK(Create(there, "t-work", "Work"));
  Find(there, "t-work")->tabs = {{"https://a.test/", "A", "", ""},
                                 {"https://b.test/", "B", "", ""}};
  Find(there, "t-work")->selected = 1;
  Find(there, "t-work")->light = 3;
  CHECK(SetDeveloper(there, "t-work", true));
  std::vector<std::string> copied;
  CHECK_EQ(CopySpacesFrom(here, there.spaces, "Work profile", {"n1", "n2"}, {},
                          &copied),
           2u);
  CHECK((copied == std::vector<std::string>{"t-home", "t-work"}));
  // "Home" was taken: the copy is named after its profile.
  CHECK(Find(here, "n1"));
  CHECK_EQ(Find(here, "n1")->name, "Home (Work profile)");
  const Space* work = Find(here, "n2");
  CHECK(work);
  CHECK_EQ(work->name, "Work");
  CHECK_EQ(work->tabs.size(), 2u);
  CHECK_EQ(work->selected, 1);
  CHECK_EQ(work->light, 3);
  CHECK(!work->developer);  // Not carried.
  CHECK_EQ(here.spaces.back().id, "n2");  // After this store's own Spaces.
  CHECK_EQ(here.active, "home");          // What is shown does not change.
  // Again, with what was copied remembered: nothing is added.
  const std::set<std::string> before(copied.begin(), copied.end());
  CHECK_EQ(CopySpacesFrom(here, there.spaces, "Work profile", {"m1", "m2"},
                          before),
           0u);
  // Without the record, a name taken twice is skipped too.
  Store again = here;
  CHECK_EQ(CopySpacesFrom(again, {*Find(there, "t-home")}, "Work profile",
                          {"k1"}),
           0u);
  CHECK_EQ(here.spaces.size(), 4u);
  // Missing ids and the limit.
  CHECK_EQ(CopySpacesFrom(here, there.spaces, "X", {}), 0u);
  Store full = DefaultStore("f");
  for (size_t i = 1; i < kMaxSpaces; ++i) {
    CHECK(Create(full, "f" + std::to_string(i), "S" + std::to_string(i)));
  }
  CHECK_EQ(CopySpacesFrom(full, there.spaces, "X", {"z1", "z2"}), 0u);
}

int main() {
  NamesAreCleaned();
  MoveAndOrder();
  CreateRenameAndDuplicateNames();
  LimitIsEnforced();
  RemoveRules();
  NeighbourWraps();
  RoundTripKeepsEverything();
  DamagedFilesAreRepaired();
  IconsAndLights();
  OneSpacePerWindow();
  DeveloperMode();
  CopyFromAnotherProfile();
  std::cout << "Spaces regressions passed\n";
}
