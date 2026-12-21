// Copyright 2026 The Ramosus Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "chrome/browser/ui/views/ramosus/ramosus_shields_engine.h"

#include <utility>

#include "base/apple/bundle_locations.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/logging.h"
#include "base/metrics/histogram_functions.h"
#include "base/path_service.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/task_traits.h"
#include "base/task/thread_pool.h"
#include "base/timer/elapsed_timer.h"
#include "base/values.h"
#include "chrome/browser/ui/views/ramosus/ramosus_shields_core.h"
#include "chrome/common/chrome_paths.h"
#include "third_party/rust/ramosus_shields/ffi/src/lib.rs.h"

namespace mori::shields {

namespace {

// Bump when the bridge or the engine changes how rules are compiled: a cached
// engine with another tag is rebuilt from the lists.
constexpr char kEngineTag[] = "adblock-0.13.11/ramosus-1";
constexpr char kManifestName[] = "shields.json";

base::FilePath ShieldsDataDir() {
  base::FilePath user_data;
  if (!base::PathService::Get(chrome::DIR_USER_DATA, &user_data)) {
    return {};
  }
  return user_data.Append(FILE_PATH_LITERAL("Shields"));
}

// A lists directory is usable when its manifest parses and names files that
// exist; anything else (an interrupted update) is skipped.
std::optional<base::DictValue> ReadManifest(const base::FilePath& dir) {
  std::string text;
  if (!base::ReadFileToStringWithMaxSize(dir.AppendASCII(kManifestName), &text,
                                         1024 * 1024)) {
    return std::nullopt;
  }
  std::optional<base::DictValue> manifest =
      base::JSONReader::ReadDict(text, base::JSON_PARSE_RFC);
  if (!manifest || !manifest->FindList("lists")) {
    return std::nullopt;
  }
  for (const base::Value& list : *manifest->FindList("lists")) {
    const std::string* file =
        list.is_dict() ? list.GetDict().FindString("file") : nullptr;
    if (!file || file->find('/') != std::string::npos ||
        !base::PathExists(dir.AppendASCII(*file))) {
      return std::nullopt;
    }
  }
  return manifest;
}

base::FilePath BundledListsDir() {
  return base::apple::OuterBundlePath()
      .Append(FILE_PATH_LITERAL("Contents"))
      .Append(FILE_PATH_LITERAL("Resources"))
      .Append(FILE_PATH_LITERAL("shields"));
}

std::string ManifestVersion(const base::DictValue& manifest) {
  const std::string* version = manifest.FindString("version");
  return version ? *version : std::string();
}

// A newly installed list set that has not yet run long enough to be trusted
// counts its start-ups here; past kMaxUnconfirmedStarts the previous set
// comes back (ShieldsEngine::ConfirmLists clears it after a good run).
constexpr char kTrialName[] = "trial";

void RollBackIfUnconfirmed() {
  const base::FilePath lists = ShieldsEngine::UserListsDirectory();
  if (lists.empty()) {
    return;
  }
  const base::FilePath trial = lists.AppendASCII(kTrialName);
  std::string text;
  if (!base::ReadFileToStringWithMaxSize(trial, &text, 16)) {
    return;
  }
  int starts = 0;
  base::StringToInt(text, &starts);
  if (starts < kMaxUnconfirmedStarts) {
    base::ImportantFileWriter::WriteFileAtomically(
        trial, base::NumberToString(starts + 1));
    return;
  }
  LOG(WARNING) << "Shields: updated lists never ran to confirmation; going "
                  "back to the previous set.";
  const base::FilePath previous =
      lists.DirName().Append(FILE_PATH_LITERAL("lists.prev"));
  base::DeletePathRecursively(lists);
  if (ReadManifest(previous)) {
    base::Move(previous, lists);
  }
}

// The cache key: engine tag, manifest, and each input file's size and time.
std::string CacheKey(const base::FilePath& dir,
                     const base::DictValue& manifest) {
  std::string key = kEngineTag;
  key += "\n" + dir.value();
  std::vector<std::string> files;
  for (const base::Value& list : *manifest.FindList("lists")) {
    files.push_back(*list.GetDict().FindString("file"));
  }
  if (const std::string* resources = manifest.FindString("resources")) {
    files.push_back(*resources);
  }
  files.push_back(kManifestName);
  for (const std::string& file : files) {
    base::File::Info info;
    if (base::GetFileInfo(dir.AppendASCII(file), &info)) {
      key += "\n" + file + " " + base::NumberToString(info.size) + " " +
             base::NumberToString(info.last_modified.InMillisecondsSinceUnixEpoch());
    }
  }
  return key;
}

}  // namespace

struct ShieldsEngine::Loaded {
  explicit Loaded(rust::Box<ramosus_shields::Engine> e) : engine(std::move(e)) {}
  rust::Box<ramosus_shields::Engine> engine;
  std::string version;
};

ShieldsEngine& ShieldsEngine::Get() {
  static base::NoDestructor<ShieldsEngine> engine;
  return *engine;
}

ShieldsEngine::ShieldsEngine()
    : runner_(base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
           base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN})) {}

ShieldsEngine::~ShieldsEngine() = default;

void ShieldsEngine::Start() {
  if (started_) {
    return;
  }
  started_ = true;
  runner_->PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&ShieldsEngine::Load),
      base::BindOnce(&ShieldsEngine::Install, base::Unretained(this)));
}

bool ShieldsEngine::ready() const {
  base::AutoLock hold(lock_);
  return !!engine_;
}

// static
std::optional<base::FilePath> ShieldsEngine::ListsDirectory() {
  // The newer of the lists Ramosus downloaded and the ones the app shipped
  // with (an app update can bring newer lists than the last download).
  const base::FilePath updated = UserListsDirectory();
  const std::optional<base::DictValue> user =
      updated.empty() ? std::nullopt : ReadManifest(updated);
  const std::optional<base::DictValue> shipped = ReadManifest(BundledListsDir());
  if (user && (!shipped || ManifestVersion(*user) >= ManifestVersion(*shipped))) {
    return updated;
  }
  if (shipped) {
    return BundledListsDir();
  }
  return std::nullopt;
}

// static
base::FilePath ShieldsEngine::UserListsDirectory() {
  const base::FilePath data = ShieldsDataDir();
  return data.empty() ? data : data.Append(FILE_PATH_LITERAL("lists"));
}

// static
base::FilePath ShieldsEngine::ShippedListsDirectory() {
  return BundledListsDir();
}

void ShieldsEngine::Reload() {
  started_ = true;
  runner_->PostTaskAndReplyWithResult(
      FROM_HERE, base::BindOnce(&ShieldsEngine::Load),
      base::BindOnce(&ShieldsEngine::Install, base::Unretained(this)));
}

// static
void ShieldsEngine::ConfirmLists() {
  const base::FilePath lists = UserListsDirectory();
  if (!lists.empty()) {
    base::DeleteFile(lists.AppendASCII(kTrialName));
  }
}

std::string ShieldsEngine::lists_version() const {
  base::AutoLock hold(lock_);
  return engine_ ? engine_->version : std::string();
}

// static
std::unique_ptr<ShieldsEngine::Loaded> ShieldsEngine::Load() {
  const base::ElapsedTimer timer;
  RollBackIfUnconfirmed();
  const std::optional<base::FilePath> dir = ListsDirectory();
  if (!dir) {
    LOG(WARNING) << "Shields: no filter lists found; nothing is blocked.";
    return nullptr;
  }
  const base::DictValue manifest = *ReadManifest(*dir);
  const std::string key = CacheKey(*dir, manifest);
  const base::FilePath data_dir = ShieldsDataDir();
  const base::FilePath cache = data_dir.Append(FILE_PATH_LITERAL("engine.dat"));
  const base::FilePath cache_key =
      data_dir.Append(FILE_PATH_LITERAL("engine.key"));

  auto loaded = std::make_unique<Loaded>(ramosus_shields::new_empty_engine());
  bool from_cache = false;
  std::string stored_key;
  std::string bytes;
  if (!data_dir.empty() && base::ReadFileToString(cache_key, &stored_key) &&
      stored_key == key && base::ReadFileToString(cache, &bytes)) {
    from_cache = loaded->engine->deserialize(rust::Slice<const uint8_t>(
        reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()));
  }
  if (!from_cache) {
    std::vector<ramosus_shields::FilterList> lists;
    for (const base::Value& entry : *manifest.FindList("lists")) {
      const base::DictValue& list = entry.GetDict();
      std::string text;
      if (!base::ReadFileToStringWithMaxSize(
              dir->AppendASCII(*list.FindString("file")), &text,
              kMaxListBytes)) {
        continue;
      }
      lists.push_back(ramosus_shields::FilterList{
          rust::String::lossy(text), list.FindBool("trusted").value_or(false)});
    }
    loaded = std::make_unique<Loaded>(ramosus_shields::new_engine(
        rust::Slice<const ramosus_shields::FilterList>(lists.data(),
                                                        lists.size())));
    if (!data_dir.empty() && base::CreateDirectory(data_dir)) {
      rust::Vec<uint8_t> out = loaded->engine->serialize();
      // Key last: a cache whose key is written is a complete cache.
      if (base::ImportantFileWriter::WriteFileAtomically(
              cache, std::string_view(reinterpret_cast<const char*>(out.data()),
                                      out.size()))) {
        base::ImportantFileWriter::WriteFileAtomically(cache_key, key);
      }
    }
  }
  loaded->version = ManifestVersion(manifest);
  // Scriptlets and stand-ins come with the app (they are code, updated with
  // it); downloaded lists bring rules only.
  base::FilePath resources_path =
      BundledListsDir().AppendASCII("resources.json");
  if (!base::PathExists(resources_path)) {
    const std::string* name = manifest.FindString("resources");
    resources_path = name && name->find('/') == std::string::npos
                         ? dir->AppendASCII(*name)
                         : base::FilePath();
  }
  {
    std::string json;
    if (!resources_path.empty() &&
        base::ReadFileToStringWithMaxSize(resources_path, &json,
                                          kMaxListBytes)) {
      // lossy: rust::Str would abort on invalid UTF-8.
      const rust::String text = rust::String::lossy(json);
      loaded->engine->use_resources_json(text);
    }
  }
  base::UmaHistogramTimes(from_cache ? "Ramosus.Shields.LoadFromCache"
                                     : "Ramosus.Shields.Compile",
                          timer.Elapsed());
  VLOG(1) << "Shields: engine " << (from_cache ? "loaded" : "compiled")
          << " in " << timer.Elapsed();
  return loaded;
}

void ShieldsEngine::Install(std::unique_ptr<Loaded> loaded) {
  if (!loaded) {
    return;
  }
  {
    base::AutoLock hold(lock_);
    engine_ = std::move(loaded);
  }
  // Lists that have served this long are trusted: stop counting start-ups.
  runner_->PostDelayedTask(FROM_HERE, base::BindOnce(&ShieldsEngine::ConfirmLists),
                           base::Minutes(1));
}

void ShieldsEngine::Check(RequestInfo request,
                          base::OnceCallback<void(Verdict)> reply) {
  runner_->PostTaskAndReplyWithResult(
      FROM_HERE,
      base::BindOnce(
          [](ShieldsEngine* engine, RequestInfo request) {
            return engine->CheckNow(request);
          },
          base::Unretained(this), std::move(request)),
      std::move(reply));
}

Verdict ShieldsEngine::CheckNow(const RequestInfo& r) {
  base::AutoLock hold(lock_);
  if (!engine_) {
    return {};
  }
  ramosus_shields::MatchResult m = engine_->engine->check(
      rust::Str(r.url), rust::Str(r.hostname), rust::Str(r.source_hostname),
      rust::Str(r.type), r.third_party, rust::Str(r.method));
  return Verdict{m.block, std::string(m.redirect), std::string(m.rewritten_url)};
}

PageResources ShieldsEngine::ResourcesFor(const std::string& url) {
  base::AutoLock hold(lock_);
  if (!engine_) {
    return {};
  }
  ramosus_shields::CosmeticResources c =
      engine_->engine->url_cosmetic_resources(rust::Str(url));
  PageResources out;
  for (const auto& s : c.hide_selectors) out.hide_selectors.emplace_back(s);
  for (const auto& s : c.procedural_actions) out.procedural_actions.emplace_back(s);
  for (const auto& s : c.exceptions) out.exceptions.emplace_back(s);
  out.injected_script = std::string(c.injected_script);
  out.generichide = c.generichide;
  return out;
}

std::vector<std::string> ShieldsEngine::GenericSelectors(
    const std::vector<std::string>& classes,
    const std::vector<std::string>& ids,
    const std::vector<std::string>& exceptions) {
  auto to_rust = [](const std::vector<std::string>& in) {
    std::vector<rust::String> out;
    out.reserve(in.size());
    for (const std::string& s : in) out.push_back(rust::String::lossy(s));
    return out;
  };
  const std::vector<rust::String> c = to_rust(classes), i = to_rust(ids),
                                  e = to_rust(exceptions);
  base::AutoLock hold(lock_);
  if (!engine_) {
    return {};
  }
  rust::Vec<rust::String> selectors = engine_->engine->hidden_class_id_selectors(
      rust::Slice<const rust::String>(c.data(), c.size()),
      rust::Slice<const rust::String>(i.data(), i.size()),
      rust::Slice<const rust::String>(e.data(), e.size()));
  std::vector<std::string> out;
  for (const auto& s : selectors) out.emplace_back(s);
  return out;
}

}  // namespace mori::shields
